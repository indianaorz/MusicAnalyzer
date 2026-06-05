# Tech Stack Decision

Date checked: 2026-05-16

## Current Decision

Keep the repo on a native Windows-first C++20/CMake path. The checkpoint Win32 shell remains the default build, and JUCE is now introduced only as an opt-in integration gate. Tracktion Engine remains deferred until licensing/distribution direction is explicit.

The current implementation uses:

- C++20 domain library for project, graph, timing, proposal, and serialization logic.
- Win32/WinMM shell for the first native checkpoint.
- Optional JUCE CMake target for audio/MIDI/plugin-host smoke validation.
- Python-only offline tools for corpus import and proposal-context export.

Codex remains an external file collaborator, not an app dependency. The app should read/write validated project, catalog, context, and proposal artifacts; the user runs Codex against those artifacts outside the app. This keeps model credentials, chat UI, agent orchestration, and network/API failure modes out of the DAW runtime and out of realtime audio/MIDI paths.

## JUCE Status

JUCE remains the likely app/audio/plugin foundation for the full product. It is the right direction for cross-platform audio/MIDI devices, VST3 hosting, and mature UI/audio abstractions.

The project now has optional JUCE targets behind `MUSICGRAPHDAW_ENABLE_JUCE=ON`:

- `musicgraph_juce_smoke` compiles/runs real JUCE audio basics, audio device, event, and audio processor modules with VST3 plugin-host support enabled.
- `musicgraph_juce_app` builds the first JUCE GUI shell for the actual DAW workspace, using existing graph/catalog/proposal contracts and a CTest-friendly `--smoke` mode that also exercises new-song initialization, active section/track selection, ordered current-section graph tree rendering from `contains` edges, old-corpus catalog-context loading and export, section/role-track/loop/purpose/loop-policy/section-family/variation-family/pattern-collection/call-response/asset-manifest/skeleton-function structure authoring, active-section duplication as an ordered variation with family and pattern-variation lineage, next-grid recording with raw provenance, drawn committed-note insertion without raw MIDI provenance, MIDI input callback handoff into off-callback note commit, built-in and VST3 next-grid monitor preview, JUCE audio-output selection before callback attachment, instrument-catalog load and selected-track assignment for built-in/VST3/SF2 candidates, clickable track mute/solo/record-arm controls with mute/solo section-playback filtering and record-arm recording gates, metronome transport toggle with finite and continuous built-in loop click rendering, piano-roll loop-boundary/playhead rendering, active take-lane creation, clip promotion into canonical pattern and pattern instance graph material, undo/redo of project mutations, versioned `musicgraph-project-state/v5` save/open with proposal review metadata, track control state, section loop policy, section asset manifests, and `v1`/`v2`/`v3`/`v4` read compatibility, Standard MIDI export, proposal-context export with prompt/style file overrides and request-bundle files for the external Codex workflow, checked proposal JSON load from top-level or bundle-return paths, proposal review with rationale/evidence display, proposal-note full audition, selected-note mute for full audition, selected-note solo audition/edit/partial-accept, selected committed-note move/resize/transpose/delete command routing, direct piano-roll drag move/resize for committed notes and pending proposal notes, selected built-in preview rendering, selected SF2-assigned finite preview and preloaded snapshot loop playback through the shared native renderer, multi-track built-in section-loop preview, catalog-assigned selected VST3 track preview, finite repeated VST3 loop preview through a hosted plugin on the UI/smoke path, and continuous built-in/catalog-assigned VST3 loop playback through JUCE `AudioSource` snapshot paths.
- Catalog-assigned VST3 app smokes now cover committed-note preview, delayed monitor-note preview from callback-drained MIDI, pending proposal audition, and continuous selected-track loop playback through the same instrument slot contract.
- `musicgraph_juce_offline_render` reads a validated project graph and renders built-in sine/square committed notes to a WAV file through JUCE audio buffers and WAV writing.
- `musicgraph_test_synth` plus `musicgraph_vst3_offline_render` build and load a real VST3 instrument, feed project MIDI into it, and render plugin output to WAV.
- `musicgraph_juce_device_smoke` opens JUCE's default audio output, runs a short `AudioIODeviceCallback`, enumerates MIDI inputs, and enables the first available input with a `MidiInputCallback`.
- `musicgraph_vst3_device_smoke` validates a project graph fixture, rejects drifted pending proposal JSON before scratch-project mutation, loads valid proposal material as audition-only material or accepted scratch-project graph material with proposal provenance, expands a selected section loop into sample-timed MIDI before device start, injects a domain-scheduled next-grid monitor note, loads the test VST3, processes graph/proposal-derived scheduled MIDI through the plugin inside a JUCE audio callback, and verifies non-silent output.

These are dependency, UI, and bridge gates, not a completed production engine migration. The backend readiness contract now separates the validation slices from the production target: `juce-vst3` proves plugin-host capability, `sf2-sampler` proves the sample/SoundFont path, `native-production` represents the MusicGraphDAW backend shape that can render built-in, VST3, and SF2/sample tracks without preview fallback, and `tracktion` remains the arrangement/plugin-host candidate gated by licensing. The new `musicgraph-arrangement-projection/v1` and corpus manifest tools give future JUCE/Tracktion sequencing work a tested source-graph-to-arrangement adapter input with role/instrument lanes, section markers, timing events, contiguous section timeline spans, source/local/arrangement note ranges, and derived ordered MIDI event pairs for both hand-authored fixtures and generated old-corpus project graphs while keeping the recursive MusicGraphDAW graph canonical. The `musicgraph-sequencer-projection-smoke/v1` and corpus smoke reports are the dependency-free consumer gates for that projection: they verify edit, track, clip, marker, timing, and MIDI insert operations before a licensed engine is added. The `musicgraph-sequencer-capture-smoke/v1` report covers the reverse handoff: raw recorded MIDI events and loop-record command drafts must return to the domain with provenance instead of letting a sequencer edit mutate graph truth.

The default build does not fetch or require JUCE. To test the JUCE path, configure with either a local JUCE checkout or explicit FetchContent:

```powershell
cmake -S . -B build\juce-vs2022 -G "Visual Studio 17 2022" -A x64 -DMUSICGRAPHDAW_ENABLE_JUCE=ON -DMUSICGRAPHDAW_FETCH_JUCE=ON
```

The current FetchContent tag is JUCE `8.0.12`, checked against upstream GitHub tags on 2026-05-16.

Current official licensing note: JUCE describes JUCE 8 as dual licensed under the JUCE licence and AGPLv3, and says a JUCE licence is required if not using the AGPLv3 path for closed-source distribution.

Source: https://juce.com/get-juce/

## Why Not Add Tracktion Engine Yet

Tracktion Engine is a strong candidate for sequencer/arrangement behavior. It directly targets time-based sequenced audio applications and covers DAW-relevant features such as audio/MIDI editing, quantisation, plugins, recording, overdub, and loop modes.

Do not add it until the distribution/license direction is explicit. Tracktion Engine is not just a technical dependency; it materially affects project licensing and commercial distribution choices.

The detailed evaluation lives in `docs/TRACKTION_EVALUATION.md`. The short version is: keep Tracktion as the leading production sequencer/arrangement candidate, but require an opt-in spike and an explicit GPL/commercial licensing decision before making it a build dependency.

Current official notes:

- Tracktion Engine is a JUCE module.
- Tracktion Engine is GPL/commercial licensed.
- Tracktion Engine is separate from JUCE and requires an appropriate JUCE licence when distributing Tracktion Engine based products.
- Tracktion Engine Personal has a revenue limit; above that, the project must upgrade, stop distributing, or release under GPL terms.

Sources:

- https://github.com/Tracktion/tracktion_engine
- https://www.tracktion.com/develop/tracktion-engine
- https://engine.tracktion.com/agreement

## Trigger To Revisit

Revisit Tracktion and the production JUCE migration when the next milestone needs one of:

- real audio callback ownership
- device/sample-rate/buffer management
- plugin scanning/loading
- VST3 instrument hosting
- loop transport driven by an audio clock
- editable multi-track arrangement clips

At that point, choose one of:

- JUCE app/audio foundation only, keeping custom graph/domain/persistence.
- JUCE plus Tracktion Engine if GPL/commercial implications are acceptable.
- A smaller direct Win32/ASIO/WASAPI path only if the product intentionally avoids Tracktion/JUCE scope.

Until then, the checkpoint keeps proving MusicGraphDAW-specific contracts without locking the repo into a licensing path.
