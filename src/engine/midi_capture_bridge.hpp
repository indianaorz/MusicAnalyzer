#pragma once

#include "domain/musicgraph.hpp"
#include "engine/realtime_events.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace musicgraph::engine {

struct MidiShortMessage {
    int status = 0;
    int channel = 0;
    int data1 = 0;
    int data2 = 0;
    bool noteOn = false;
    bool noteOff = false;
};

struct MidiCaptureDrainResult {
    int consumedEvents = 0;
    int capturedRawEvents = 0;
    int ignoredEvents = 0;
    std::size_t droppedEvents = 0;
    std::vector<std::string> rawEventIds;
};

struct MidiNoteCommitDrainResult {
    int consumedEvents = 0;
    int capturedRawEvents = 0;
    int committedNotes = 0;
    int ignoredEvents = 0;
    int orphanedNoteOffs = 0;
    int replacedActiveNoteOns = 0;
    int pendingNoteOns = 0;
    std::size_t droppedEvents = 0;
    std::vector<std::string> rawEventIds;
    std::vector<std::string> committedNoteIds;
};

struct MidiMonitorDrainResult {
    int consumedEvents = 0;
    int scheduledMonitorNotes = 0;
    int ignoredEvents = 0;
    std::size_t droppedEvents = 0;
    std::vector<QuantizedMonitorNote> monitorNotes;
};

struct PendingRawNoteOn {
    bool active = false;
    std::string rawEventId;
    int pitch = 0;
    int velocity = 0;
};

struct PendingLoopTransportNoteOn {
    bool active = false;
    double rawBeat = 0.0;
    int pitch = 0;
    int velocity = 0;
};

inline std::uint32_t packMidiShortMessage(int status, int data1, int data2) noexcept {
    return static_cast<std::uint32_t>(status & 0xff)
        | (static_cast<std::uint32_t>(data1 & 0xff) << 8)
        | (static_cast<std::uint32_t>(data2 & 0xff) << 16);
}

inline MidiShortMessage decodeMidiShortMessage(std::uint32_t packedMessage) noexcept {
    MidiShortMessage message;
    message.status = static_cast<int>(packedMessage & 0xff);
    message.channel = message.status & 0x0f;
    message.data1 = static_cast<int>((packedMessage >> 8) & 0xff);
    message.data2 = static_cast<int>((packedMessage >> 16) & 0xff);

    const int type = message.status & 0xf0;
    message.noteOn = type == 0x90 && message.data2 > 0;
    message.noteOff = type == 0x80 || (type == 0x90 && message.data2 == 0);
    return message;
}

inline RealtimeEvent makeMidiShortRealtimeEvent(
    std::uint32_t routeId,
    std::uint32_t packedMessage,
    double timestampBeats) noexcept {
    RealtimeEvent event;
    event.type = RealtimeEventType::MidiShortMessage;
    event.routeId = routeId;
    event.packedMidiMessage = packedMessage;
    event.timestampBeats = timestampBeats;
    const auto message = decodeMidiShortMessage(packedMessage);
    event.pitch = message.data1;
    event.velocity = message.data2;
    return event;
}

template <std::size_t Capacity>
MidiCaptureDrainResult drainMidiRealtimeEventsToProject(
    BoundedRealtimeQueue<Capacity>& queue,
    ProjectState& project) {
    MidiCaptureDrainResult result;
    result.droppedEvents = queue.droppedCount();

    RealtimeEvent event;
    while (queue.tryPop(event)) {
        ++result.consumedEvents;
        if (event.type != RealtimeEventType::MidiShortMessage) {
            ++result.ignoredEvents;
            continue;
        }

        const auto message = decodeMidiShortMessage(event.packedMidiMessage);
        if (!message.noteOn && !message.noteOff) {
            ++result.ignoredEvents;
            continue;
        }

        auto raw = captureRawPerformanceEvent(
            project,
            message.noteOn ? "note_on" : "note_off",
            event.timestampBeats,
            message.data1,
            message.noteOn ? message.data2 : 0);
        result.rawEventIds.push_back(raw.id);
        ++result.capturedRawEvents;
    }

    return result;
}

template <std::size_t Capacity>
MidiMonitorDrainResult drainMidiNoteOnsToMonitorNotes(
    BoundedRealtimeQueue<Capacity>& queue,
    const ProjectState& project,
    const LoopTransport& transport) {
    MidiMonitorDrainResult result;
    result.droppedEvents = queue.droppedCount();

    RealtimeEvent event;
    while (queue.tryPop(event)) {
        ++result.consumedEvents;
        if (event.type != RealtimeEventType::MidiShortMessage) {
            ++result.ignoredEvents;
            continue;
        }

        const auto message = decodeMidiShortMessage(event.packedMidiMessage);
        if (!message.noteOn) {
            ++result.ignoredEvents;
            continue;
        }

        result.monitorNotes.push_back(scheduleQuantizedMonitorNote(
            project,
            transport,
            message.data1,
            message.data2,
            event.timestampBeats));
        ++result.scheduledMonitorNotes;
    }

    return result;
}

class MidiRawNoteCommitter {
public:
    template <std::size_t Capacity>
    MidiNoteCommitDrainResult drainQueuedMidiNotesIntoProject(
        BoundedRealtimeQueue<Capacity>& queue,
        ProjectState& project,
        const std::string& sectionId,
        const std::string& trackId,
        double gridSize) {
        MidiNoteCommitDrainResult result;
        result.droppedEvents = queue.droppedCount();

        RealtimeEvent event;
        while (queue.tryPop(event)) {
            ++result.consumedEvents;
            if (event.type != RealtimeEventType::MidiShortMessage) {
                ++result.ignoredEvents;
                continue;
            }

            const auto message = decodeMidiShortMessage(event.packedMidiMessage);
            if (!message.noteOn && !message.noteOff) {
                ++result.ignoredEvents;
                continue;
            }

            auto raw = captureRawPerformanceEvent(
                project,
                message.noteOn ? "note_on" : "note_off",
                event.timestampBeats,
                message.data1,
                message.noteOn ? message.data2 : 0);
            result.rawEventIds.push_back(raw.id);
            ++result.capturedRawEvents;

            auto& pending = pending_[pendingIndex(message)];
            if (message.noteOn) {
                if (pending.active) {
                    ++result.replacedActiveNoteOns;
                }
                pending = {true, raw.id, message.data1, message.data2};
                continue;
            }

            if (!pending.active) {
                ++result.orphanedNoteOffs;
                continue;
            }

            auto committed = recordQuantizedMidiNoteFromRawEvents(
                project,
                sectionId,
                trackId,
                pending.pitch,
                pending.velocity,
                pending.rawEventId,
                raw.id,
                gridSize);
            result.committedNoteIds.push_back(committed.id);
            ++result.committedNotes;
            pending = {};
        }

        for (const auto& pending : pending_) {
            if (pending.active) {
                ++result.pendingNoteOns;
            }
        }
        return result;
    }

    template <std::size_t Capacity>
    MidiNoteCommitDrainResult drainQueuedMidiNotesIntoLoopTransport(
        BoundedRealtimeQueue<Capacity>& queue,
        ProjectState& project,
        const LoopTransport& transport) {
        MidiNoteCommitDrainResult result;
        result.droppedEvents = queue.droppedCount();

        RealtimeEvent event;
        while (queue.tryPop(event)) {
            ++result.consumedEvents;
            if (event.type != RealtimeEventType::MidiShortMessage) {
                ++result.ignoredEvents;
                continue;
            }

            const auto message = decodeMidiShortMessage(event.packedMidiMessage);
            if (!message.noteOn && !message.noteOff) {
                ++result.ignoredEvents;
                continue;
            }

            auto& pending = pendingLoop_[pendingIndex(message)];
            if (message.noteOn) {
                if (pending.active) {
                    ++result.replacedActiveNoteOns;
                }
                pending = {true, event.timestampBeats, message.data1, message.data2};
                continue;
            }

            if (!pending.active) {
                ++result.orphanedNoteOffs;
                continue;
            }

            auto committed = recordLoopTransportMidiNote(
                project,
                transport,
                pending.pitch,
                pending.velocity,
                pending.rawBeat,
                event.timestampBeats);
            result.rawEventIds.insert(result.rawEventIds.end(), committed.rawPerformanceEventIds.begin(), committed.rawPerformanceEventIds.end());
            result.capturedRawEvents += static_cast<int>(committed.rawPerformanceEventIds.size());
            result.committedNoteIds.push_back(committed.id);
            ++result.committedNotes;
            pending = {};
        }

        for (const auto& pending : pendingLoop_) {
            if (pending.active) {
                ++result.pendingNoteOns;
            }
        }
        return result;
    }

private:
    static std::size_t pendingIndex(const MidiShortMessage& message) noexcept {
        return static_cast<std::size_t>(message.channel * 128 + message.data1);
    }

    std::array<PendingRawNoteOn, 16 * 128> pending_{};
    std::array<PendingLoopTransportNoteOn, 16 * 128> pendingLoop_{};
};

} // namespace musicgraph::engine
