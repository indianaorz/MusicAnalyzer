#pragma once

#include "domain/musicgraph.hpp"
#include "engine/sample_clock_transport.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace musicgraph::engine {

struct SampleClockScheduledNote {
    ScheduledNote note;
    std::string instrumentSlotId;
    double absoluteTriggerBeat = 0.0;
    int triggerSampleOffset = 0;
    int durationSamples = 0;
};

struct SampleClockLoopPlaybackAdvance {
    SampleClockAdvance clock;
    std::vector<SampleClockScheduledNote> scheduledNotes;
};

struct LoopPlaybackSnapshot {
    std::string sectionId;
    std::string trackId;
    LoopRange loop;
    std::vector<TempoMapEntry> tempoMap;
    std::vector<SampleClockScheduledNote> notes;
};

inline double tempoBpmAtBeat(const std::vector<TempoMapEntry>& tempoMap, double beat) {
    double result = 120.0;
    double resultBeat = -std::numeric_limits<double>::infinity();
    for (const auto& entry : tempoMap) {
        if (std::isfinite(entry.beat)
                && std::isfinite(entry.bpm)
                && entry.bpm > 0.0
                && entry.beat <= beat + kBeatEpsilon
                && entry.beat >= resultBeat) {
            result = entry.bpm;
            resultBeat = entry.beat;
        }
    }
    return result;
}

inline double nextTempoChangeBeatAfter(const std::vector<TempoMapEntry>& tempoMap, double beat) {
    double result = std::numeric_limits<double>::infinity();
    for (const auto& entry : tempoMap) {
        if (std::isfinite(entry.beat)
                && std::isfinite(entry.bpm)
                && entry.bpm > 0.0
                && entry.beat > beat + kBeatEpsilon
                && entry.beat < result) {
            result = entry.beat;
        }
    }
    return result;
}

inline double secondsForBeatPosition(const std::vector<TempoMapEntry>& tempoMap, double beat) {
    if (!std::isfinite(beat) || beat < 0.0) {
        throw std::invalid_argument("beat position must be non-negative");
    }
    double seconds = 0.0;
    double cursorBeat = 0.0;
    while (cursorBeat < beat - kBeatEpsilon) {
        const double bpm = tempoBpmAtBeat(tempoMap, cursorBeat);
        const double nextChangeBeat = std::min(nextTempoChangeBeatAfter(tempoMap, cursorBeat), beat);
        const double segmentBeats = std::max(0.0, nextChangeBeat - cursorBeat);
        seconds += segmentBeats * 60.0 / bpm;
        cursorBeat = nextChangeBeat;
    }
    return seconds;
}

inline int samplePositionForBeat(const std::vector<TempoMapEntry>& tempoMap, double beat, double sampleRate) {
    if (!std::isfinite(sampleRate) || sampleRate <= 0.0) {
        throw std::invalid_argument("sample rate must be positive");
    }
    const auto samples = std::llround(secondsForBeatPosition(tempoMap, beat) * sampleRate);
    if (samples > static_cast<long long>(std::numeric_limits<int>::max())) {
        throw std::invalid_argument("beat position maps beyond supported sample range");
    }
    return std::max(0, static_cast<int>(samples));
}

inline double normalizeBeatToLoop(double beat, LoopRange loop) {
    const double length = loop.endBeat - loop.startBeat;
    if (length <= 0.0) {
        throw std::invalid_argument("loop end must be greater than start");
    }
    double offset = std::fmod(beat - loop.startBeat, length);
    if (offset < 0.0) {
        offset += length;
    }
    return loop.startBeat + offset;
}

inline bool beatInHalfOpenWindow(double beat, double start, double end) {
    return beat >= start - kBeatEpsilon && beat < end - kBeatEpsilon;
}

inline void scheduledNotesForSnapshotWindow(
    const LoopPlaybackSnapshot& snapshot,
    double windowStartBeat,
    double windowEndBeat,
    std::vector<SampleClockScheduledNote>& scheduled) {
    if (snapshot.loop.endBeat <= snapshot.loop.startBeat) {
        throw std::invalid_argument("snapshot loop end must be greater than start");
    }

    scheduled.clear();
    const double start = normalizeBeatToLoop(windowStartBeat, snapshot.loop);
    const double end = normalizeBeatToLoop(windowEndBeat, snapshot.loop);
    const bool wraps = end <= start + kBeatEpsilon;
    const double loopLength = snapshot.loop.endBeat - snapshot.loop.startBeat;

    for (const auto& sourceNote : snapshot.notes) {
        auto note = sourceNote;
        if (!snapshot.trackId.empty() && note.note.trackId != snapshot.trackId) {
            continue;
        }
        const double noteStart = normalizeBeatToLoop(note.note.startBeat, snapshot.loop);
        bool inWindow = false;
        double triggerOffset = 0.0;
        if (wraps) {
            if (beatInHalfOpenWindow(noteStart, start, snapshot.loop.endBeat)) {
                inWindow = true;
                triggerOffset = noteStart - start;
            } else if (beatInHalfOpenWindow(noteStart, snapshot.loop.startBeat, end)) {
                inWindow = true;
                triggerOffset = (snapshot.loop.endBeat - start) + (noteStart - snapshot.loop.startBeat);
            }
        } else if (beatInHalfOpenWindow(noteStart, start, end)) {
            inWindow = true;
            triggerOffset = noteStart - start;
        }
        if (!inWindow) {
            continue;
        }
        note.note.startBeat = noteStart;
        note.note.triggerOffsetBeats = std::min(triggerOffset, loopLength);
        scheduled.push_back(note);
    }

    std::sort(scheduled.begin(), scheduled.end(), [](const SampleClockScheduledNote& left, const SampleClockScheduledNote& right) {
        if (std::abs(left.note.triggerOffsetBeats - right.note.triggerOffsetBeats) > kBeatEpsilon) {
            return left.note.triggerOffsetBeats < right.note.triggerOffsetBeats;
        }
        return left.note.noteId < right.note.noteId;
    });
}

inline std::vector<SampleClockScheduledNote> scheduledNotesForSnapshotWindow(
    const LoopPlaybackSnapshot& snapshot,
    double windowStartBeat,
    double windowEndBeat) {
    std::vector<SampleClockScheduledNote> scheduled;
    scheduled.reserve(snapshot.notes.size());
    scheduledNotesForSnapshotWindow(snapshot, windowStartBeat, windowEndBeat, scheduled);
    return scheduled;
}

inline LoopPlaybackSnapshot createLoopPlaybackSnapshot(
    const ProjectState& project,
    const std::string& sectionId,
    const std::string& trackId = "") {
    const auto section = std::find_if(project.sections.begin(), project.sections.end(), [&](const Section& candidate) {
        return candidate.id == sectionId;
    });
    if (section == project.sections.end()) {
        throw std::invalid_argument("playback snapshot section not found");
    }
    if (section->loop.endBeat <= section->loop.startBeat) {
        throw std::invalid_argument("playback snapshot loop end must be greater than start");
    }

    auto scheduled = scheduledNotesForLoopWindow(project, sectionId, section->loop.startBeat, section->loop.startBeat);
    if (!trackId.empty()) {
        scheduled.erase(std::remove_if(scheduled.begin(), scheduled.end(), [&](const ScheduledNote& note) {
            return note.trackId != trackId;
        }), scheduled.end());
    }

    std::vector<SampleClockScheduledNote> snapshotNotes;
    snapshotNotes.reserve(scheduled.size());
    for (auto& note : scheduled) {
        note.startBeat = normalizeBeatToLoop(note.startBeat, section->loop);
        note.triggerOffsetBeats = note.startBeat - section->loop.startBeat;
        std::string instrumentSlotId;
        const auto track = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const InstrumentRoleTrack& candidate) {
            return candidate.id == note.trackId;
        });
        if (track != project.tracks.end()) {
            instrumentSlotId = track->instrumentSlotId;
        }
        snapshotNotes.push_back({
            note,
            instrumentSlotId,
            0.0,
            0,
            0
        });
    }

    return LoopPlaybackSnapshot{
        sectionId,
        trackId,
        section->loop,
        project.tempoMap,
        snapshotNotes
    };
}

inline SampleClockAdvance advanceSampleClockTransport(
    const std::vector<TempoMapEntry>& tempoMap,
    SampleClockTransport& transport,
    int sampleCount) {
    if (sampleCount < 0) {
        throw std::invalid_argument("sample clock advance sample count must not be negative");
    }
    if (!std::isfinite(transport.sampleRate) || transport.sampleRate <= 0.0) {
        throw std::invalid_argument("sample clock sample rate must be positive");
    }
    if (!std::isfinite(transport.absoluteBeat) || transport.absoluteBeat < 0.0) {
        throw std::invalid_argument("sample clock absolute beat must be non-negative");
    }

    SampleClockAdvance advance;
    advance.sampleCount = sampleCount;
    advance.previousSample = transport.absoluteSample;
    advance.currentSample = transport.absoluteSample + sampleCount;
    advance.previousBeat = transport.absoluteBeat;
    advance.currentBeat = transport.absoluteBeat;
    advance.activeBpm = tempoBpmAtBeat(tempoMap, transport.absoluteBeat);

    transport.absoluteSample += sampleCount;
    if (!transport.running || sampleCount == 0) {
        return advance;
    }

    int remainingSamples = sampleCount;
    double beat = transport.absoluteBeat;
    while (remainingSamples > 0) {
        const double bpm = tempoBpmAtBeat(tempoMap, beat);
        const double beatsPerSample = bpm / (60.0 * transport.sampleRate);
        const double nextChangeBeat = nextTempoChangeBeatAfter(tempoMap, beat);

        if (std::isfinite(nextChangeBeat)) {
            const double beatsToChange = nextChangeBeat - beat;
            const double samplesToChange = beatsToChange / beatsPerSample;
            if (samplesToChange > 0.0 && samplesToChange <= static_cast<double>(remainingSamples) + kBeatEpsilon) {
                const int segmentSamples = std::max(1, static_cast<int>(std::llround(samplesToChange)));
                if (segmentSamples <= remainingSamples) {
                    beat = nextChangeBeat;
                    remainingSamples -= segmentSamples;
                    advance.crossedTempoChange = true;
                    continue;
                }
            }
        }

        beat += static_cast<double>(remainingSamples) * beatsPerSample;
        remainingSamples = 0;
    }

    transport.absoluteBeat = beat;
    advance.currentBeat = transport.absoluteBeat;
    advance.elapsedBeats = advance.currentBeat - advance.previousBeat;
    advance.activeBpm = tempoBpmAtBeat(tempoMap, transport.absoluteBeat);
    return advance;
}

inline int beatOffsetToSamples(
    const std::vector<TempoMapEntry>& tempoMap,
    double originBeat,
    double targetBeat,
    double sampleRate) {
    const int originSample = samplePositionForBeat(tempoMap, originBeat, sampleRate);
    const int targetSample = samplePositionForBeat(tempoMap, targetBeat, sampleRate);
    return std::max(0, targetSample - originSample);
}

inline SampleClockLoopPlaybackAdvance advanceSampleClockLoopPlayback(
    const LoopPlaybackSnapshot& snapshot,
    SampleClockTransport& transport,
    int sampleCount) {
    SampleClockLoopPlaybackAdvance result;
    result.clock = advanceSampleClockTransport(snapshot.tempoMap, transport, sampleCount);
    if (result.clock.elapsedBeats <= kBeatEpsilon) {
        return result;
    }

    auto scheduled = scheduledNotesForSnapshotWindow(snapshot, result.clock.previousBeat, result.clock.currentBeat);

    result.scheduledNotes.reserve(scheduled.size());
    for (const auto& note : scheduled) {
        const double absoluteTriggerBeat = result.clock.previousBeat + note.note.triggerOffsetBeats;
        const int triggerSampleOffset = std::clamp(
            beatOffsetToSamples(snapshot.tempoMap, result.clock.previousBeat, absoluteTriggerBeat, transport.sampleRate),
            0,
            sampleCount);
        const int durationSamples = std::max(
            1,
            beatOffsetToSamples(snapshot.tempoMap, absoluteTriggerBeat, absoluteTriggerBeat + note.note.durationBeats, transport.sampleRate));
        result.scheduledNotes.push_back({
            note.note,
            note.instrumentSlotId,
            absoluteTriggerBeat,
            triggerSampleOffset,
            durationSamples
        });
    }
    return result;
}

inline SampleClockAdvance advanceSampleClockLoopPlaybackInto(
    const LoopPlaybackSnapshot& snapshot,
    SampleClockTransport& transport,
    int sampleCount,
    std::vector<SampleClockScheduledNote>& scheduledNotes) {
    scheduledNotes.clear();
    auto clock = advanceSampleClockTransport(snapshot.tempoMap, transport, sampleCount);
    if (clock.elapsedBeats <= kBeatEpsilon) {
        return clock;
    }

    scheduledNotesForSnapshotWindow(snapshot, clock.previousBeat, clock.currentBeat, scheduledNotes);
    for (auto& note : scheduledNotes) {
        note.absoluteTriggerBeat = clock.previousBeat + note.note.triggerOffsetBeats;
        note.triggerSampleOffset = std::clamp(
            beatOffsetToSamples(snapshot.tempoMap, clock.previousBeat, note.absoluteTriggerBeat, transport.sampleRate),
            0,
            sampleCount);
        note.durationSamples = std::max(
            1,
            beatOffsetToSamples(snapshot.tempoMap, note.absoluteTriggerBeat, note.absoluteTriggerBeat + note.note.durationBeats, transport.sampleRate));
    }
    return clock;
}

inline SampleClockLoopPlaybackAdvance advanceSampleClockLoopPlayback(
    const ProjectState& project,
    SampleClockTransport& transport,
    const std::string& sectionId,
    const std::string& trackId,
    int sampleCount) {
    return advanceSampleClockLoopPlayback(
        createLoopPlaybackSnapshot(project, sectionId, trackId),
        transport,
        sampleCount);
}

inline SampleClockLoopPlaybackAdvance advanceSampleClockLoopPlayback(
    const ProjectState& project,
    SampleClockTransport& transport,
    const std::string& sectionId,
    int sampleCount) {
    return advanceSampleClockLoopPlayback(project, transport, sectionId, "", sampleCount);
}

} // namespace musicgraph::engine
