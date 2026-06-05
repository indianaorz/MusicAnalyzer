#include "engine/instrument_backend.hpp"
#include "engine/loop_playback_bridge.hpp"
#include "engine/midi_capture_bridge.hpp"
#include "engine/realtime_events.hpp"
#include "engine/sample_clock_transport.hpp"

#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

using musicgraph::InstrumentCatalogItem;
using musicgraph::InstrumentCatalogPreview;
using musicgraph::ProjectState;
using namespace musicgraph::engine;

namespace {

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        throw std::runtime_error("check failed at line " + std::to_string(line) + ": " + expression);
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

bool near(double left, double right) {
    return std::abs(left - right) < 0.0001;
}

RealtimeEvent midiEvent(std::uint32_t packedMessage, double beat) {
    RealtimeEvent event;
    event.type = RealtimeEventType::MidiShortMessage;
    event.packedMidiMessage = packedMessage;
    event.timestampBeats = beat;
    return event;
}

void testBoundedRealtimeQueuePreservesOrder() {
    BoundedRealtimeQueue<4> queue;
    CHECK(queue.capacity() == 4);
    CHECK(queue.empty());

    CHECK(queue.tryPush(midiEvent(0x00403c90, 1.0)));
    CHECK(queue.tryPush(midiEvent(0x00003c80, 1.5)));
    CHECK(queue.size() == 2);

    RealtimeEvent first;
    CHECK(queue.tryPop(first));
    CHECK(first.packedMidiMessage == 0x00403c90);
    CHECK(first.timestampBeats == 1.0);

    RealtimeEvent second;
    CHECK(queue.tryPop(second));
    CHECK(second.packedMidiMessage == 0x00003c80);
    CHECK(queue.empty());
}

void testBoundedRealtimeQueueRejectsOverflowWithoutGrowing() {
    BoundedRealtimeQueue<2> queue;
    CHECK(queue.tryPush(midiEvent(1, 0.0)));
    CHECK(queue.tryPush(midiEvent(2, 0.25)));
    CHECK(queue.full());
    CHECK(!queue.tryPush(midiEvent(3, 0.5)));
    CHECK(queue.droppedCount() == 1);
    CHECK(queue.size() == 2);
}

void testBoundedRealtimeQueueWrapsRingBuffer() {
    BoundedRealtimeQueue<3> queue;
    CHECK(queue.tryPush(midiEvent(1, 0.0)));
    CHECK(queue.tryPush(midiEvent(2, 0.25)));

    RealtimeEvent popped;
    CHECK(queue.tryPop(popped));
    CHECK(popped.packedMidiMessage == 1);

    CHECK(queue.tryPush(midiEvent(3, 0.5)));
    CHECK(queue.tryPush(midiEvent(4, 0.75)));
    CHECK(queue.full());

    CHECK(queue.tryPop(popped));
    CHECK(popped.packedMidiMessage == 2);
    CHECK(queue.tryPop(popped));
    CHECK(popped.packedMidiMessage == 3);
    CHECK(queue.tryPop(popped));
    CHECK(popped.packedMidiMessage == 4);
    CHECK(queue.empty());
}

void testBoundedRealtimeQueueClearDoesNotResetDropTelemetry() {
    BoundedRealtimeQueue<1> queue;
    CHECK(queue.tryPush(midiEvent(1, 0.0)));
    CHECK(!queue.tryPush(midiEvent(2, 0.25)));
    queue.clear();
    CHECK(queue.empty());
    CHECK(queue.droppedCount() == 1);
    CHECK(queue.tryPush(midiEvent(3, 0.5)));
}

void testMidiCaptureBridgeDecodesNoteMessages() {
    const auto noteOn = decodeMidiShortMessage(packMidiShortMessage(0x90, 60, 96));
    CHECK(noteOn.noteOn);
    CHECK(!noteOn.noteOff);
    CHECK(noteOn.channel == 0);
    CHECK(noteOn.data1 == 60);
    CHECK(noteOn.data2 == 96);

    const auto noteOff = decodeMidiShortMessage(packMidiShortMessage(0x80, 60, 64));
    CHECK(!noteOff.noteOn);
    CHECK(noteOff.noteOff);

    const auto zeroVelocityNoteOn = decodeMidiShortMessage(packMidiShortMessage(0x90, 61, 0));
    CHECK(!zeroVelocityNoteOn.noteOn);
    CHECK(zeroVelocityNoteOn.noteOff);
}

void testMidiCaptureBridgeDrainsRawPerformanceEventsOnSafeThread() {
    BoundedRealtimeQueue<4> queue;
    CHECK(queue.tryPush(makeMidiShortRealtimeEvent(7, packMidiShortMessage(0x90, 60, 96), 1.25)));
    CHECK(queue.tryPush(makeMidiShortRealtimeEvent(7, packMidiShortMessage(0xb0, 1, 64), 1.30)));
    CHECK(queue.tryPush(makeMidiShortRealtimeEvent(7, packMidiShortMessage(0x90, 60, 0), 1.75)));

    ProjectState project;
    const auto result = drainMidiRealtimeEventsToProject(queue, project);
    CHECK(result.consumedEvents == 3);
    CHECK(result.capturedRawEvents == 2);
    CHECK(result.ignoredEvents == 1);
    CHECK(result.rawEventIds.size() == 2);
    CHECK(queue.empty());
    CHECK(project.rawPerformanceEvents.size() == 2);
    CHECK(project.rawPerformanceEvents[0].type == "note_on");
    CHECK(project.rawPerformanceEvents[0].pitch == 60);
    CHECK(project.rawPerformanceEvents[0].velocity == 96);
    CHECK(project.rawPerformanceEvents[0].beat == 1.25);
    CHECK(project.rawPerformanceEvents[1].type == "note_off");
    CHECK(project.rawPerformanceEvents[1].velocity == 0);
}

void testMidiCaptureBridgeReportsDroppedCallbackEvents() {
    BoundedRealtimeQueue<1> queue;
    CHECK(queue.tryPush(makeMidiShortRealtimeEvent(0, packMidiShortMessage(0x90, 64, 80), 0.0)));
    CHECK(!queue.tryPush(makeMidiShortRealtimeEvent(0, packMidiShortMessage(0x80, 64, 0), 0.5)));

    ProjectState project;
    const auto result = drainMidiRealtimeEventsToProject(queue, project);
    CHECK(result.droppedEvents == 1);
    CHECK(result.consumedEvents == 1);
    CHECK(result.capturedRawEvents == 1);
}

void testMidiRawNoteCommitterRecordsQuantizedNotesOffCallback() {
    BoundedRealtimeQueue<8> queue;
    CHECK(queue.tryPush(makeMidiShortRealtimeEvent(0, packMidiShortMessage(0x90, 40, 92), 1.01)));
    CHECK(queue.tryPush(makeMidiShortRealtimeEvent(0, packMidiShortMessage(0xb0, 1, 64), 1.10)));
    CHECK(queue.tryPush(makeMidiShortRealtimeEvent(0, packMidiShortMessage(0x80, 40, 0), 1.37)));

    ProjectState project = musicgraph::createCheckpointProject();
    MidiRawNoteCommitter committer;
    const auto result = committer.drainQueuedMidiNotesIntoProject(queue, project, "section:a", "track:bass", 0.25);

    CHECK(result.consumedEvents == 3);
    CHECK(result.capturedRawEvents == 2);
    CHECK(result.ignoredEvents == 1);
    CHECK(result.committedNotes == 1);
    CHECK(result.pendingNoteOns == 0);
    CHECK(result.committedNoteIds.size() == 1);
    CHECK(project.rawPerformanceEvents.size() == 2);
    CHECK(project.clips[0].notes.size() == 1);
    CHECK(project.clips[0].notes[0].pitch == 40);
    CHECK(project.clips[0].notes[0].velocity == 92);
    CHECK(project.clips[0].notes[0].startBeat == 1.25);
    CHECK(project.clips[0].notes[0].rawPerformanceEventIds == result.rawEventIds);
    CHECK(musicgraph::validateProjectState(project).empty());
}

void testMidiRawNoteCommitterKeepsHeldNotesPendingAcrossDrains() {
    ProjectState project = musicgraph::createCheckpointProject();
    MidiRawNoteCommitter committer;

    BoundedRealtimeQueue<4> firstDrain;
    CHECK(firstDrain.tryPush(makeMidiShortRealtimeEvent(0, packMidiShortMessage(0x90, 43, 88), 3.70)));
    auto first = committer.drainQueuedMidiNotesIntoProject(firstDrain, project, "section:a", "track:bass", 0.25);
    CHECK(first.capturedRawEvents == 1);
    CHECK(first.committedNotes == 0);
    CHECK(first.pendingNoteOns == 1);
    CHECK(project.clips[0].notes.empty());

    BoundedRealtimeQueue<4> secondDrain;
    CHECK(secondDrain.tryPush(makeMidiShortRealtimeEvent(0, packMidiShortMessage(0x80, 43, 0), 4.35)));
    auto second = committer.drainQueuedMidiNotesIntoProject(secondDrain, project, "section:a", "track:bass", 0.25);
    CHECK(second.capturedRawEvents == 1);
    CHECK(second.committedNotes == 1);
    CHECK(second.pendingNoteOns == 0);
    CHECK(project.rawPerformanceEvents.size() == 2);
    CHECK(project.clips[0].notes.size() == 2);
    CHECK(project.clips[0].notes[0].startBeat == 3.75);
    CHECK(project.clips[0].notes[1].startBeat == 0.0);
    CHECK(musicgraph::validateProjectState(project).empty());
}

void testMidiRawNoteCommitterReportsOrphanedNoteOffs() {
    BoundedRealtimeQueue<4> queue;
    CHECK(queue.tryPush(makeMidiShortRealtimeEvent(0, packMidiShortMessage(0x80, 45, 0), 1.0)));

    ProjectState project = musicgraph::createCheckpointProject();
    MidiRawNoteCommitter committer;
    const auto result = committer.drainQueuedMidiNotesIntoProject(queue, project, "section:a", "track:bass", 0.25);
    CHECK(result.capturedRawEvents == 1);
    CHECK(result.committedNotes == 0);
    CHECK(result.orphanedNoteOffs == 1);
    CHECK(project.rawPerformanceEvents.size() == 1);
    CHECK(project.clips[0].notes.empty());
}

void testMidiRawNoteCommitterRecordsLoopTransportOverdubAcrossWrap() {
    BoundedRealtimeQueue<4> queue;
    CHECK(queue.tryPush(makeMidiShortRealtimeEvent(0, packMidiShortMessage(0x90, 40, 92), 3.70)));
    CHECK(queue.tryPush(makeMidiShortRealtimeEvent(0, packMidiShortMessage(0x80, 40, 0), 4.35)));

    ProjectState project = musicgraph::createCheckpointProject();
    auto transport = musicgraph::createLoopTransport(project, "section:a", "track:bass", 0.25);
    transport.cursorBeat = 3.5;
    transport.absoluteBeat = 3.5;

    MidiRawNoteCommitter committer;
    const auto result = committer.drainQueuedMidiNotesIntoLoopTransport(queue, project, transport);

    CHECK(result.consumedEvents == 2);
    CHECK(result.capturedRawEvents == 2);
    CHECK(result.committedNotes == 1);
    CHECK(result.pendingNoteOns == 0);
    CHECK(result.rawEventIds.size() == 2);
    CHECK(project.rawPerformanceEvents.size() == 2);
    CHECK(project.rawPerformanceEvents[0].beat == 3.70);
    CHECK(project.rawPerformanceEvents[1].beat == 4.35);
    CHECK(project.clips[0].notes.size() == 2);
    CHECK(project.clips[0].notes[0].startBeat == 3.75);
    CHECK(project.clips[0].notes[1].startBeat == 0.0);
    CHECK(musicgraph::validateProjectState(project).empty());
}

void testMidiMonitorDrainSchedulesNextGridAuditionOffCallback() {
    BoundedRealtimeQueue<4> queue;
    CHECK(queue.tryPush(makeMidiShortRealtimeEvent(0, packMidiShortMessage(0x90, 40, 92), 1.01)));
    CHECK(queue.tryPush(makeMidiShortRealtimeEvent(0, packMidiShortMessage(0xb0, 1, 64), 1.10)));
    CHECK(queue.tryPush(makeMidiShortRealtimeEvent(0, packMidiShortMessage(0x90, 43, 0), 1.20)));

    auto project = musicgraph::createCheckpointProject();
    auto transport = musicgraph::createLoopTransport(project, "section:a", "track:bass", 0.25);
    transport.absoluteBeat = 1.01;

    const auto result = drainMidiNoteOnsToMonitorNotes(queue, project, transport);
    CHECK(result.consumedEvents == 3);
    CHECK(result.scheduledMonitorNotes == 1);
    CHECK(result.ignoredEvents == 2);
    CHECK(result.monitorNotes.size() == 1);
    CHECK(result.monitorNotes[0].trackId == "track:bass");
    CHECK(result.monitorNotes[0].pitch == 40);
    CHECK(result.monitorNotes[0].velocity == 92);
    CHECK(result.monitorNotes[0].rawAbsoluteBeat == 1.01);
    CHECK(result.monitorNotes[0].scheduledBeat == 1.25);
    CHECK(result.monitorNotes[0].scheduledAbsoluteBeat == 1.25);
    CHECK(result.monitorNotes[0].triggerOffsetBeats > 0.23 && result.monitorNotes[0].triggerOffsetBeats < 0.25);
}

void testMidiMonitorDrainWrapsToNextLoopBoundary() {
    BoundedRealtimeQueue<4> queue;
    CHECK(queue.tryPush(makeMidiShortRealtimeEvent(0, packMidiShortMessage(0x90, 45, 80), 3.99)));

    auto project = musicgraph::createCheckpointProject();
    auto transport = musicgraph::createLoopTransport(project, "section:a", "track:bass", 0.25);
    transport.absoluteBeat = 3.99;

    const auto result = drainMidiNoteOnsToMonitorNotes(queue, project, transport);
    CHECK(result.scheduledMonitorNotes == 1);
    CHECK(result.monitorNotes[0].scheduledBeat == 0.0);
    CHECK(result.monitorNotes[0].scheduledAbsoluteBeat == 4.0);
    CHECK(result.monitorNotes[0].triggerOffsetBeats > 0.009 && result.monitorNotes[0].triggerOffsetBeats < 0.011);
}

void testSampleClockTransportAdvancesRunningBeatFromTempoMap() {
    auto project = musicgraph::createCheckpointProject();
    project.tempoMap = {{0.0, 120.0}};

    SampleClockTransport transport;
    prepareSampleClockTransport(transport, 48000.0);
    startSampleClockTransport(transport);

    const auto first = advanceSampleClockTransport(project, transport, 24000);
    CHECK(first.previousSample == 0);
    CHECK(first.currentSample == 24000);
    CHECK(first.previousBeat == 0.0);
    CHECK(first.currentBeat > 0.999 && first.currentBeat < 1.001);
    CHECK(first.elapsedBeats > 0.999 && first.elapsedBeats < 1.001);
    CHECK(first.activeBpm == 120.0);
    CHECK(transport.absoluteSample == 24000);
    CHECK(transport.absoluteBeat > 0.999 && transport.absoluteBeat < 1.001);
}

void testSampleClockTransportTracksSamplesButNotBeatsWhenStopped() {
    auto project = musicgraph::createCheckpointProject();

    SampleClockTransport transport;
    prepareSampleClockTransport(transport, 48000.0, 2.0);

    const auto advance = advanceSampleClockTransport(project, transport, 48000);
    CHECK(advance.previousBeat == 2.0);
    CHECK(advance.currentBeat == 2.0);
    CHECK(advance.elapsedBeats == 0.0);
    CHECK(transport.absoluteSample == 48000);
    CHECK(transport.absoluteBeat == 2.0);
}

void testSampleClockTransportCrossesTempoChangesInsideBlock() {
    auto project = musicgraph::createCheckpointProject();
    project.tempoMap = {{0.0, 120.0}, {1.0, 60.0}};

    SampleClockTransport transport;
    prepareSampleClockTransport(transport, 48000.0);
    startSampleClockTransport(transport);

    const auto advance = advanceSampleClockTransport(project, transport, 72000);
    CHECK(advance.crossedTempoChange);
    CHECK(advance.previousBeat == 0.0);
    CHECK(advance.currentBeat > 1.999 && advance.currentBeat < 2.001);
    CHECK(advance.elapsedBeats > 1.999 && advance.elapsedBeats < 2.001);
    CHECK(advance.activeBpm == 60.0);
    CHECK(transport.absoluteSample == 72000);
}

void testSampleClockTransportPushesRealtimeTickEvent() {
    auto project = musicgraph::createCheckpointProject();
    BoundedRealtimeQueue<2> queue;

    SampleClockTransport transport;
    prepareSampleClockTransport(transport, 48000.0);
    startSampleClockTransport(transport);

    const auto advance = advanceSampleClockTransport(project, transport, 12000);
    CHECK(tryPushTransportTick(queue, 42, advance));

    RealtimeEvent event;
    CHECK(queue.tryPop(event));
    CHECK(event.type == RealtimeEventType::TransportTick);
    CHECK(event.routeId == 42);
    CHECK(event.timestampBeats == 0.0);
    CHECK(event.durationBeats > 0.499 && event.durationBeats < 0.501);
}

void testSamplePositionForBeatUsesTempoMapSegments() {
    auto project = musicgraph::createCheckpointProject();
    project.tempoMap = {{0.0, 120.0}, {1.0, 60.0}};

    CHECK(samplePositionForBeat(project, 0.0, 48000.0) == 0);
    CHECK(samplePositionForBeat(project, 1.0, 48000.0) == 24000);
    CHECK(samplePositionForBeat(project, 2.0, 48000.0) == 72000);
}

void testSampleClockLoopPlaybackSchedulesDueNotesWithSampleOffsets() {
    auto project = musicgraph::createCheckpointProject();
    musicgraph::recordQuantizedMidiNote(project, "section:a", "track:bass", 40, 92, 3.70, 4.35, 0.25);

    SampleClockTransport transport;
    prepareSampleClockTransport(transport, 48000.0, 3.5);
    startSampleClockTransport(transport);

    const auto advance = advanceSampleClockLoopPlayback(project, transport, "section:a", "track:bass", 30000);
    CHECK(near(advance.clock.previousBeat, 3.5));
    CHECK(near(advance.clock.currentBeat, 4.75));
    CHECK(advance.scheduledNotes.size() == 2);
    CHECK(advance.scheduledNotes[0].note.trackId == "track:bass");
    CHECK(advance.scheduledNotes[0].instrumentSlotId == "instrument:builtin:sine");
    CHECK(advance.scheduledNotes[0].note.pitch == 40);
    CHECK(near(advance.scheduledNotes[0].note.startBeat, 3.75));
    CHECK(near(advance.scheduledNotes[0].absoluteTriggerBeat, 3.75));
    CHECK(advance.scheduledNotes[0].triggerSampleOffset == 6000);
    CHECK(advance.scheduledNotes[0].durationSamples == 6000);
    CHECK(near(advance.scheduledNotes[1].note.startBeat, 0.0));
    CHECK(near(advance.scheduledNotes[1].absoluteTriggerBeat, 4.0));
    CHECK(advance.scheduledNotes[1].triggerSampleOffset == 12000);
}

void testSampleClockLoopPlaybackSnapshotIsIndependentOfProjectMutation() {
    auto project = musicgraph::createCheckpointProject();
    musicgraph::recordQuantizedMidiNote(project, "section:a", "track:bass", 40, 92, 0.10, 0.40, 0.25);
    const auto snapshot = createLoopPlaybackSnapshot(project, "section:a", "track:bass");

    musicgraph::recordQuantizedMidiNote(project, "section:a", "track:bass", 43, 88, 1.10, 1.40, 0.25);

    SampleClockTransport transport;
    prepareSampleClockTransport(transport, 48000.0, 0.0);
    startSampleClockTransport(transport);

    const auto advance = advanceSampleClockLoopPlayback(snapshot, transport, 48000);
    CHECK(near(advance.clock.currentBeat, 2.0));
    CHECK(advance.scheduledNotes.size() == 1);
    CHECK(advance.scheduledNotes[0].instrumentSlotId == "instrument:builtin:sine");
    CHECK(advance.scheduledNotes[0].note.pitch == 40);
    CHECK(near(advance.scheduledNotes[0].note.startBeat, 0.25));
    CHECK(advance.scheduledNotes[0].triggerSampleOffset == 6000);
}

void testSectionLoopPlaybackSnapshotCapturesAudibleTrackMix() {
    auto project = musicgraph::createCheckpointProject();
    musicgraph::addRoleTrackToSection(project, "section:a", "skeleton:a:lead", "response",
        {"track:lead:a", "section:a", "lead", "instrument:builtin:square"},
        {"clip:lead:a", "section:a", "track:lead:a", {}});

    musicgraph::recordQuantizedMidiNote(project, "section:a", "track:bass", 40, 92, 0.10, 0.40, 0.25);
    musicgraph::recordQuantizedMidiNote(project, "section:a", "track:lead:a", 64, 90, 0.10, 0.40, 0.25);
    musicgraph::setTrackMuted(project, "track:bass", true);

    const auto snapshot = createLoopPlaybackSnapshot(project, "section:a");
    CHECK(snapshot.trackId.empty());
    CHECK(snapshot.notes.size() == 1);
    CHECK(snapshot.notes[0].note.trackId == "track:lead:a");
    CHECK(snapshot.notes[0].instrumentSlotId == "instrument:builtin:square");

    musicgraph::setTrackMuted(project, "track:bass", false);
    musicgraph::setTrackSoloed(project, "track:bass", true);
    musicgraph::setTrackMuted(project, "track:lead:a", true);

    const auto freshSnapshot = createLoopPlaybackSnapshot(project, "section:a");
    CHECK(freshSnapshot.notes.size() == 1);
    CHECK(freshSnapshot.notes[0].note.trackId == "track:bass");
    CHECK(freshSnapshot.notes[0].instrumentSlotId == "instrument:builtin:sine");

    SampleClockTransport transport;
    prepareSampleClockTransport(transport, 48000.0, 0.0);
    startSampleClockTransport(transport);

    const auto advance = advanceSampleClockLoopPlayback(snapshot, transport, 24000);
    CHECK(near(advance.clock.currentBeat, 1.0));
    CHECK(advance.scheduledNotes.size() == 1);
    CHECK(advance.scheduledNotes[0].note.trackId == "track:lead:a");
    CHECK(advance.scheduledNotes[0].instrumentSlotId == "instrument:builtin:square");
    CHECK(advance.scheduledNotes[0].note.pitch == 64);
    CHECK(advance.scheduledNotes[0].triggerSampleOffset == 6000);
}

void testSampleClockLoopPlaybackDoesNotScheduleWhileStopped() {
    auto project = musicgraph::createCheckpointProject();
    musicgraph::recordQuantizedMidiNote(project, "section:a", "track:bass", 40, 92, 0.10, 0.40, 0.25);

    SampleClockTransport transport;
    prepareSampleClockTransport(transport, 48000.0, 0.0);

    const auto advance = advanceSampleClockLoopPlayback(project, transport, "section:a", "track:bass", 24000);
    CHECK(advance.clock.elapsedBeats == 0.0);
    CHECK(advance.scheduledNotes.empty());
    CHECK(transport.absoluteSample == 24000);
    CHECK(transport.absoluteBeat == 0.0);
}

InstrumentCatalogItem instrument(std::string id, std::string kind, bool available = true) {
    InstrumentCatalogItem item;
    item.id = std::move(id);
    item.kind = std::move(kind);
    item.available = available;
    if (item.kind == "vst3") {
        item.pluginFormat = "VST3";
        item.path = "C:/Program Files/Common Files/VST3/Test.vst3";
    } else if (item.kind == "sf2") {
        item.pluginFormat = "SoundFont2";
        item.path = "soundfonts/test.sf2";
    } else {
        item.pluginFormat = "built_in";
    }
    return item;
}

void testInstrumentBackendResolvesPreviewAndFutureHostPaths() {
    auto sine = instrument("instrument:builtin:sine", "builtin");
    auto vst3 = instrument("instrument:vst3:chip-synth", "vst3");
    auto sf2 = instrument("instrument:sf2:snes-bass", "sf2");

    auto sinePreview = resolveInstrumentForBackend(sine, AudioBackendKind::Win32Preview);
    CHECK(sinePreview.canRenderAudibly);
    CHECK(sinePreview.renderMode == InstrumentRenderMode::BuiltinPreview);
    CHECK(!sinePreview.usesPreviewFallback);

    auto vst3Preview = resolveInstrumentForBackend(vst3, AudioBackendKind::Win32Preview);
    CHECK(vst3Preview.canRenderAudibly);
    CHECK(vst3Preview.renderMode == InstrumentRenderMode::PreviewFallback);
    CHECK(vst3Preview.usesPreviewFallback);

    auto vst3Juce = resolveInstrumentForBackend(vst3, AudioBackendKind::JuceVst3Host);
    CHECK(vst3Juce.canRenderAudibly);
    CHECK(vst3Juce.renderMode == InstrumentRenderMode::Vst3Plugin);
    CHECK(!vst3Juce.usesPreviewFallback);

    auto sf2Sampler = resolveInstrumentForBackend(sf2, AudioBackendKind::Sf2Sampler);
    CHECK(sf2Sampler.canRenderAudibly);
    CHECK(sf2Sampler.renderMode == InstrumentRenderMode::SoundFont);

    auto nativeVst3 = resolveInstrumentForBackend(vst3, AudioBackendKind::NativeProduction);
    CHECK(nativeVst3.canRenderAudibly);
    CHECK(nativeVst3.renderMode == InstrumentRenderMode::Vst3Plugin);
    CHECK(!nativeVst3.usesPreviewFallback);

    auto nativeSf2 = resolveInstrumentForBackend(sf2, AudioBackendKind::NativeProduction);
    CHECK(nativeSf2.canRenderAudibly);
    CHECK(nativeSf2.renderMode == InstrumentRenderMode::SoundFont);
    CHECK(!nativeSf2.usesPreviewFallback);

    auto sf2Tracktion = resolveInstrumentForBackend(sf2, AudioBackendKind::TracktionEngine);
    CHECK(sf2Tracktion.canRenderAudibly);
    CHECK(sf2Tracktion.renderMode == InstrumentRenderMode::PreviewFallback);
    CHECK(sf2Tracktion.usesPreviewFallback);
}

void testInstrumentBackendRejectsUnavailableOrMissingCatalogSlots() {
    InstrumentCatalogPreview catalog;
    catalog.instruments.push_back(instrument("instrument:builtin:sine", "builtin"));
    catalog.instruments.push_back(instrument("instrument:vst3:offline", "vst3", false));

    auto missing = resolveInstrumentSlotForBackend(catalog, "instrument:vst3:missing", AudioBackendKind::JuceVst3Host);
    CHECK(!missing.canRenderAudibly);
    CHECK(missing.renderMode == InstrumentRenderMode::Unavailable);

    auto offline = resolveInstrumentSlotForBackend(catalog, "instrument:vst3:offline", AudioBackendKind::JuceVst3Host);
    CHECK(!offline.canRenderAudibly);
    CHECK(offline.renderMode == InstrumentRenderMode::Unavailable);

    auto capabilities = capabilitiesForBackend(AudioBackendKind::TracktionEngine);
    CHECK(capabilities.builtinPreview);
    CHECK(capabilities.vst3PluginHosting);
    CHECK(capabilities.arrangementEngine);
    CHECK(!capabilities.sf2Sampling);

    auto nativeProduction = capabilitiesForBackend(AudioBackendKind::NativeProduction);
    CHECK(nativeProduction.builtinPreview);
    CHECK(nativeProduction.vst3PluginHosting);
    CHECK(nativeProduction.sf2Sampling);
    CHECK(!nativeProduction.arrangementEngine);
}

void testTrackInstrumentBackendResolutionUsesProjectAssignment() {
    ProjectState project;
    project.tracks.push_back({"track:bass", "section:a", "bass", "instrument:builtin:square"});
    project.tracks.push_back({"track:lead", "section:a", "lead", "instrument:vst3:chip-synth"});

    InstrumentCatalogPreview catalog;
    catalog.instruments.push_back(instrument("instrument:vst3:chip-synth", "vst3"));

    auto builtinWithoutCatalogEntry = resolveTrackInstrumentForBackend(project, "track:bass", catalog, AudioBackendKind::Win32Preview);
    CHECK(builtinWithoutCatalogEntry.trackId == "track:bass");
    CHECK(builtinWithoutCatalogEntry.instrumentSlotId == "instrument:builtin:square");
    CHECK(builtinWithoutCatalogEntry.canRenderAudibly);
    CHECK(builtinWithoutCatalogEntry.renderMode == InstrumentRenderMode::BuiltinPreview);

    auto leadPreview = resolveTrackInstrumentForBackend(project, "track:lead", catalog, AudioBackendKind::Win32Preview);
    CHECK(leadPreview.trackId == "track:lead");
    CHECK(leadPreview.renderMode == InstrumentRenderMode::PreviewFallback);
    CHECK(leadPreview.usesPreviewFallback);

    auto leadJuce = resolveTrackInstrumentForBackend(project, "track:lead", catalog, AudioBackendKind::JuceVst3Host);
    CHECK(leadJuce.trackId == "track:lead");
    CHECK(leadJuce.renderMode == InstrumentRenderMode::Vst3Plugin);
    CHECK(!leadJuce.usesPreviewFallback);
}

void testTrackInstrumentBackendResolutionRejectsMissingTrackOrSlot() {
    ProjectState project;
    project.tracks.push_back({"track:empty", "section:a", "lead", ""});
    InstrumentCatalogPreview catalog;

    auto missingTrack = resolveTrackInstrumentForBackend(project, "track:missing", catalog, AudioBackendKind::Win32Preview);
    CHECK(!missingTrack.canRenderAudibly);
    CHECK(missingTrack.renderMode == InstrumentRenderMode::Unavailable);

    auto emptySlot = resolveTrackInstrumentForBackend(project, "track:empty", catalog, AudioBackendKind::Win32Preview);
    CHECK(!emptySlot.canRenderAudibly);
    CHECK(emptySlot.renderMode == InstrumentRenderMode::Unavailable);
}

void testProjectInstrumentBackendSummaryCountsReadiness() {
    ProjectState project;
    project.tracks.push_back({"track:bass", "section:a", "bass", "instrument:builtin:sine"});
    project.tracks.push_back({"track:lead", "section:a", "lead", "instrument:vst3:chip-synth"});
    project.tracks.push_back({"track:pad", "section:a", "pad", "instrument:sf2:snes-bass"});
    project.tracks.push_back({"track:missing", "section:a", "accent", "instrument:vst3:missing"});

    InstrumentCatalogPreview catalog;
    catalog.instruments.push_back(instrument("instrument:vst3:chip-synth", "vst3"));
    catalog.instruments.push_back(instrument("instrument:sf2:snes-bass", "sf2"));

    auto previewResolutions = resolveProjectInstrumentsForBackend(project, catalog, AudioBackendKind::Win32Preview);
    CHECK(previewResolutions.size() == 4);
    auto preview = summarizeInstrumentBackendResolutions(previewResolutions);
    CHECK(preview.totalTracks == 4);
    CHECK(preview.audibleTracks == 3);
    CHECK(preview.fallbackTracks == 2);
    CHECK(preview.unavailableTracks == 1);
    CHECK(preview.builtinPreviewTracks == 1);
    CHECK(preview.vst3PluginTracks == 0);
    CHECK(preview.soundFontTracks == 0);

    auto sf2Sampler = summarizeProjectInstrumentsForBackend(project, catalog, AudioBackendKind::Sf2Sampler);
    CHECK(sf2Sampler.totalTracks == 4);
    CHECK(sf2Sampler.audibleTracks == 3);
    CHECK(sf2Sampler.fallbackTracks == 1);
    CHECK(sf2Sampler.builtinPreviewTracks == 1);
    CHECK(sf2Sampler.soundFontTracks == 1);

    auto juce = summarizeProjectInstrumentsForBackend(project, catalog, AudioBackendKind::JuceVst3Host);
    CHECK(juce.totalTracks == 4);
    CHECK(juce.audibleTracks == 3);
    CHECK(juce.fallbackTracks == 1);
    CHECK(juce.vst3PluginTracks == 1);
    CHECK(juce.soundFontTracks == 0);

    auto nativeProduction = summarizeProjectInstrumentsForBackend(project, catalog, AudioBackendKind::NativeProduction);
    CHECK(nativeProduction.totalTracks == 4);
    CHECK(nativeProduction.audibleTracks == 3);
    CHECK(nativeProduction.fallbackTracks == 0);
    CHECK(nativeProduction.unavailableTracks == 1);
    CHECK(nativeProduction.vst3PluginTracks == 1);
    CHECK(nativeProduction.soundFontTracks == 1);
}

} // namespace

int main() {
    try {
        testBoundedRealtimeQueuePreservesOrder();
        testBoundedRealtimeQueueRejectsOverflowWithoutGrowing();
        testBoundedRealtimeQueueWrapsRingBuffer();
        testBoundedRealtimeQueueClearDoesNotResetDropTelemetry();
        testMidiCaptureBridgeDecodesNoteMessages();
        testMidiCaptureBridgeDrainsRawPerformanceEventsOnSafeThread();
        testMidiCaptureBridgeReportsDroppedCallbackEvents();
        testMidiRawNoteCommitterRecordsQuantizedNotesOffCallback();
        testMidiRawNoteCommitterKeepsHeldNotesPendingAcrossDrains();
        testMidiRawNoteCommitterReportsOrphanedNoteOffs();
        testMidiRawNoteCommitterRecordsLoopTransportOverdubAcrossWrap();
        testMidiMonitorDrainSchedulesNextGridAuditionOffCallback();
        testMidiMonitorDrainWrapsToNextLoopBoundary();
        testSampleClockTransportAdvancesRunningBeatFromTempoMap();
        testSampleClockTransportTracksSamplesButNotBeatsWhenStopped();
        testSampleClockTransportCrossesTempoChangesInsideBlock();
        testSampleClockTransportPushesRealtimeTickEvent();
        testSamplePositionForBeatUsesTempoMapSegments();
        testSampleClockLoopPlaybackSchedulesDueNotesWithSampleOffsets();
        testSampleClockLoopPlaybackSnapshotIsIndependentOfProjectMutation();
        testSectionLoopPlaybackSnapshotCapturesAudibleTrackMix();
        testSampleClockLoopPlaybackDoesNotScheduleWhileStopped();
        testInstrumentBackendResolvesPreviewAndFutureHostPaths();
        testInstrumentBackendRejectsUnavailableOrMissingCatalogSlots();
        testTrackInstrumentBackendResolutionUsesProjectAssignment();
        testTrackInstrumentBackendResolutionRejectsMissingTrackOrSlot();
        testProjectInstrumentBackendSummaryCountsReadiness();
    } catch (const std::exception& error) {
        throw std::runtime_error(std::string("musicgraph_engine_tests failed: ") + error.what());
    }
    return 0;
}
