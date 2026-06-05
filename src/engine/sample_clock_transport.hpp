#pragma once

#include "domain/musicgraph.hpp"
#include "engine/realtime_events.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace musicgraph::engine {

struct SampleClockTransport {
    double sampleRate = 44100.0;
    std::int64_t absoluteSample = 0;
    double absoluteBeat = 0.0;
    bool running = false;
};

struct SampleClockAdvance {
    int sampleCount = 0;
    std::int64_t previousSample = 0;
    std::int64_t currentSample = 0;
    double previousBeat = 0.0;
    double currentBeat = 0.0;
    double elapsedBeats = 0.0;
    double activeBpm = 120.0;
    bool crossedTempoChange = false;
};

inline double tempoBpmAtBeat(const ProjectState& project, double beat) {
    double result = 120.0;
    double resultBeat = -std::numeric_limits<double>::infinity();
    for (const auto& entry : project.tempoMap) {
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

inline double nextTempoChangeBeatAfter(const ProjectState& project, double beat) {
    double result = std::numeric_limits<double>::infinity();
    for (const auto& entry : project.tempoMap) {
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

inline double secondsForBeatPosition(const ProjectState& project, double beat) {
    if (!std::isfinite(beat) || beat < 0.0) {
        throw std::invalid_argument("beat position must be non-negative");
    }
    double seconds = 0.0;
    double cursorBeat = 0.0;
    while (cursorBeat < beat - kBeatEpsilon) {
        const double bpm = tempoBpmAtBeat(project, cursorBeat);
        const double nextChangeBeat = std::min(nextTempoChangeBeatAfter(project, cursorBeat), beat);
        const double segmentBeats = std::max(0.0, nextChangeBeat - cursorBeat);
        seconds += segmentBeats * 60.0 / bpm;
        cursorBeat = nextChangeBeat;
    }
    return seconds;
}

inline int samplePositionForBeat(const ProjectState& project, double beat, double sampleRate) {
    if (!std::isfinite(sampleRate) || sampleRate <= 0.0) {
        throw std::invalid_argument("sample rate must be positive");
    }
    const auto samples = std::llround(secondsForBeatPosition(project, beat) * sampleRate);
    if (samples > static_cast<long long>(std::numeric_limits<int>::max())) {
        throw std::invalid_argument("beat position maps beyond supported sample range");
    }
    return std::max(0, static_cast<int>(samples));
}

inline void prepareSampleClockTransport(
    SampleClockTransport& transport,
    double sampleRate,
    double startBeat = 0.0) {
    if (!std::isfinite(sampleRate) || sampleRate <= 0.0) {
        throw std::invalid_argument("sample clock sample rate must be positive");
    }
    if (!std::isfinite(startBeat) || startBeat < 0.0) {
        throw std::invalid_argument("sample clock start beat must be non-negative");
    }
    transport.sampleRate = sampleRate;
    transport.absoluteSample = 0;
    transport.absoluteBeat = startBeat;
    transport.running = false;
}

inline void startSampleClockTransport(SampleClockTransport& transport) noexcept {
    transport.running = true;
}

inline void stopSampleClockTransport(SampleClockTransport& transport) noexcept {
    transport.running = false;
}

inline SampleClockAdvance advanceSampleClockTransport(
    const ProjectState& project,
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
    advance.activeBpm = tempoBpmAtBeat(project, transport.absoluteBeat);

    transport.absoluteSample += sampleCount;
    if (!transport.running || sampleCount == 0) {
        return advance;
    }

    int remainingSamples = sampleCount;
    double beat = transport.absoluteBeat;
    while (remainingSamples > 0) {
        const double bpm = tempoBpmAtBeat(project, beat);
        const double beatsPerSample = bpm / (60.0 * transport.sampleRate);
        const double nextChangeBeat = nextTempoChangeBeatAfter(project, beat);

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
    advance.activeBpm = tempoBpmAtBeat(project, transport.absoluteBeat);
    return advance;
}

inline RealtimeEvent makeTransportTickRealtimeEvent(
    std::uint32_t routeId,
    const SampleClockAdvance& advance) noexcept {
    RealtimeEvent event;
    event.type = RealtimeEventType::TransportTick;
    event.routeId = routeId;
    event.timestampBeats = advance.previousBeat;
    event.durationBeats = advance.elapsedBeats;
    return event;
}

template <std::size_t Capacity>
bool tryPushTransportTick(
    BoundedRealtimeQueue<Capacity>& queue,
    std::uint32_t routeId,
    const SampleClockAdvance& advance) noexcept {
    return queue.tryPush(makeTransportTickRealtimeEvent(routeId, advance));
}

} // namespace musicgraph::engine
