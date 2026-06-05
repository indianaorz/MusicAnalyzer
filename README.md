# MusicGraphDAW

MusicGraphDAW is a native Windows-first, Codex-assisted MIDI composition DAW. Its core promise is that composition, labeling, catalog retrieval, and reviewable proposal JSON operate on the same structure-aware song graph.

The durable project goal is not a generic piano roll with an embedded model text box. A song must be represented as:

```text
complete_song -> sections -> subsection/role skeletons -> instruments -> canonical patterns -> repetitions/variations -> notes
```

The first implementation target is a validation checkpoint. It proves the stack, domain contract, timing policy, proposal lifecycle, old-corpus import shape, and native shell before expanding into full DAW features.

## Current Checkpoint

Implemented scaffold:

- CMake C++20 project.
- Pure domain library in `src/domain`.
- Realtime boundary utilities in `src/engine`, including a fixed-capacity event queue for callback-to-safe-thread handoff, a sample-clock transport that advances project beats from audio callback sample counts and project tempo maps, a MIDI short-message capture bridge that drains callback events into raw project provenance off the callback, a safe-thread monitor scheduler that turns note-ons into next-grid audition notes, a safe-thread note committer that pairs raw note-on/off events and invokes the domain next-grid recording policy, and an instrument-backend resolution contract that maps catalog instruments and project track assignments onto preview/JUCE/VST3/SF2 paths with project-wide readiness counts.
- Domain and engine tests for next-grid timing, explicit project tempo/time-signature/key maps, quantized monitor scheduling, immediate raw MIDI capture before note commit, selected-grid transport recording, loop split/wrap, selected-track loop transport advancement, immutable loop playback snapshots, sample-clock loop playback scheduling with block-relative sample offsets, loop-transport overdub across wrap, loop playback-window scheduling, proposal audition-window scheduling, drawn committed notes, selected-note piano-roll edit commands, section duplication as a variation with family and pattern-variation lineage, clip-to-canonical-pattern promotion, active clip take lanes, Standard MIDI File export, relationship validation, rooted recursive `contains` paths, project-state persistence, command-log entries, proposal lifecycle commands, proposal acceptance provenance, project graph inspection summaries, catalog preview parsing, first-class section/variation/call-response families, pattern collections, and import summary shape including sections.
- Engine tests for bounded realtime event queue ordering, wraparound, overflow rejection, drop telemetry, sample-clock beat advancement from project tempo maps, MIDI short-message decoding, raw-performance-event draining, off-callback next-grid monitor scheduling, off-callback raw note-on/off pairing into quantized committed notes, instrument-backend resolution behavior, and project-wide backend readiness summaries.
- A hand-authored checkpoint graph fixture with a `complete_song` root, section, subsection skeleton, instrument-role track, clip, canonical pattern, canonical/repetition/variation/rhythmic-variation/simplification pattern instances, pattern collection, section family, variation family, call-response group, catalog source provenance, and typed relationship edges.
- Native Win32 app shell in `src/app` for Windows builds. It seeds a one-section loop project, displays committed notes and yellow proposal notes for the selected role track, can add an ordered section with its own bass role track and clip, select the current section, add/select a lead role track in the current section, cycle the active quantize grid, update current loop bounds, edit the Codex proposal prompt used for context export, load a read-only catalog preview from `catalog.json` or `heuristic_exports/index.json`, load an `instrument-catalog.json` inventory for built-in/VST3/SF2 candidates without loading plugins, assign the selected role track to an available inventory instrument slot, render built-in sine/square slots with distinct preview waveforms while external slots remain metadata-only, browse imported song/section/skeleton/role-asset details plus catalog pattern/instance/edge/source-setting counts and harmonic pitch-class summaries, import a validated `musicgraph-project/v1` graph JSON into the same in-memory project state used for new songs, display project/section/track/lineage inspection counts from the loaded graph, include catalog summary/facet/hint/detail evidence in `proposal-context.json`, enumerate/select WinMM MIDI input and waveOut audio output devices, arm a selected WinMM MIDI input device, capture raw note-on events immediately, schedule live monitor tones at the next selected grid boundary, commit note-on/off pairs through the selected next-grid domain command, fall back to one simulated checkpoint note when no input is available, select/highlight a committed note on the selected role track, edit/delete that selected committed note through domain commands, move/resize/transpose the selected committed note with keyboard commands, start/stop selected-track loop transport through the selected audio output, overdub MIDI notes against the active transport, create an active take lane from the selected clip, load `proposal.pending.json`, select/edit an active proposal note, audition the active pending proposal through the built-in tone preview, accept/partially accept/reject the active pending proposal, promote the current role-track clip into a canonical pattern plus pattern instance, export committed notes to `MusicGraphDAW.export.mid`, support undo/redo for checkpoint mutations, validate the project graph, and save/load a versioned checkpoint project file.
- Read-only old-corpus importer contract in `tools/import_old_corpus`, including summary counts, query facets, per-song section plans, section asset manifests, role-asset indexes, relationship-type summaries, family/collection summaries, detailed catalog patterns, pattern instances, relationship edges, source `user_settings` references, and harmonic pitch-class plus rhythmic duration/onset fingerprints when source notes are available.
- Catalog query boundary in `tools/query_catalog` for ranking old-corpus sections and patterns by style text, section purpose, instrument role assets, subsection function, loop policy, relationship evidence, skeleton/family ids, harmonic pitch class, rhythmic duration ticks, and rhythmic onset-interval ticks.
- Catalog-song migration boundary in `tools/migrate_catalog_song` that converts one normalized old-corpus song into a reviewable `musicgraph-project/v1` graph with `complete_song -> sections -> subsection skeletons -> role tracks -> clips/pattern instances`, canonical patterns, lineage relationships, families, collections, source counts, skipped uncontained instance ids, and provenance edges.
- Corpus migration boundary in `tools/migrate_catalog_corpus` plus `tools/validate_corpus_migration` that migrates and validates every catalog song, optionally materializes available source `s_notes`, writes one project JSON per song for reviewable artifacts, verifies the aggregate lineage/migration manifest against those generated project graphs, and drives JUCE app import/proposal-context/Codex-bundle/proposal-load/proposal-accept/persist/MIDI-export smokes from generated old-corpus graph output.
- Standard MIDI import boundary in `tools/import_midi_project` that converts an SMF into a minimal `musicgraph-project/v1` graph with an imported section, skeleton, role tracks, clips, note events, normalized beat-0 timing-map defaults when MIDI meta events start later, raw note-on/off provenance, source digest metadata, and validation against the project graph contract; the generated graph can drive arrangement projection and JUCE app graph/context/save-load/MIDI-export smokes.
- Project graph validator in `tools/validate_project_graph` for offline checks on core section/track/clip/note fields, endpoint references, timing maps, containment reachability, duplicate sibling order, recursive order paths, relationship edge-family semantics, exact pattern-instance instantiation, canonical-pattern provenance, raw performance event provenance, proposal provenance endpoints, and authoritative root child edges.
- Project graph summary boundary in `tools/summarize_project_graph` that validates a migrated/checkpoint project and emits human/app-facing counts, section summaries, lineage counts, primitive inventories, ordered generation-pipeline steps, recursive decomposition trees, materialized-note totals, and proposal target candidates.
- Arrangement projection boundary in `tools/project_arrangement_projection` that validates a project graph, emits `musicgraph-arrangement-projection/v1` sections/tracks/clips/note events with contiguous arrangement beats, top-level role/instrument lanes, derived ordered MIDI note-on/note-off event streams, section markers, timing events, and local/source beat ranges for future JUCE/Tracktion sequencer adapters, records the source graph digest plus `canonicalSourceOfTruth` so the projection cannot replace graph truth, and can generate a corpus-wide projection manifest for every migrated old-corpus project graph.
- Sequencer projection smoke boundary in `tools/sequencer_projection_smoke` that consumes validated arrangement projections and emits `musicgraph-sequencer-projection-smoke/v1` edit/track/clip/marker/timing/MIDI create operations with source projection digests, plus a corpus manifest for every generated old-corpus projection, proving the future JUCE/Tracktion adapter input can be checked before adding a licensed engine dependency.
- Sequencer capture smoke boundary in `tools/sequencer_capture_smoke` that consumes a validated arrangement projection and emits `musicgraph-sequencer-capture-smoke/v1` raw capture and loop-record command drafts, proving a future sequencer can return recorded MIDI provenance and committed-note commands without becoming graph truth; corpus mode writes explicit valid no-capture reports for empty projections.
- Proposal-context exporter in `tools/export_proposal_context` for the current section, recursive graph decomposition, primitive/pipeline evidence, and old-corpus evidence ranked by section-purpose, target role-asset matches, and optional current-track musical fingerprint hints.
- Deterministic proposal-service placeholder in `tools/proposal_service` that converts proposal context into schema-valid pending proposal JSON with structure-aware rationale without committing notes to the project.
- Codex proposal workflow tool in `tools/codex_proposal_workflow` that packages a validated `proposal-context.json` with a structure-aware Codex-facing prompt, locks the exact context by digest, and checks the returned `proposal.pending.json` against the original request, graph/catalog source references, and catalog-evidence song/section ids.
- Instrument inventory scanner in `tools/scan_instruments` that emits `musicgraph-instrument-catalog/v1` records for built-in preview instruments, VST3 candidates, and SF2 SoundFonts without loading plugin code, including SF2 preset-directory metadata when available.
- Offline SF2 preview renderers in `tools/render_sf2_preview` and `musicgraph_sf2_offline_render` that can follow a simple SF2 preset/instrument/sample path and write a non-silent WAV from real `smpl` sample data. The native path is shared through `musicgraph_sf2_renderer`, so the JUCE app can render finite selected-track/proposal previews and preloaded selected-track snapshot loop playback for SF2-assigned tracks without catalog or file work in the callback. This validates the sample-based instrument direction in both Python tooling and the native C++ app stack; it is not a full sampler.
- C++ parser/app preview for `musicgraph-instrument-catalog/v1`, so the native shell can inspect instrument candidates and SF2 preset counts before real JUCE plugin hosting or sampler playback is introduced.
- C++ `musicgraph_backend_readiness` tool that emits `musicgraph-backend-readiness/v1` JSON for project track instrument assignments against preview/JUCE/VST3/SF2/Tracktion backend modes, including input provenance digests and explicit backend capability flags.
- Dependency-free `tools/validate_backend_readiness` checker for `musicgraph-backend-readiness/v1` artifacts, including input provenance shape, backend capability consistency, summary arithmetic, and per-track render-mode consistency.
- Optional JUCE integration gate. `MUSICGRAPHDAW_ENABLE_JUCE=ON` builds `musicgraph_juce_smoke`, a real JUCE audio/MIDI/plugin-host smoke target that validates the next native app/audio dependency path without replacing the current Win32 checkpoint shell.
- Optional JUCE app shell. `musicgraph_juce_app` opens an actual DAW workspace with transport, section lane, current-section track list, piano roll, graph summary, and catalog/proposal panel backed by the existing `ProjectState`, old-corpus catalog, instrument catalog, and proposal JSON contracts. It can create a new titled song project with a valid `complete_song -> section -> skeleton -> role track -> clip` graph and default tempo/time-signature/key maps, select active sections/tracks, render the selected section as an ordered graph tree from `complete_song` through section, subsection skeleton, role track, clip, note, and pattern-instance material, add a new ordered section with its own bass role track, duplicate the active section as a later ordered variation with cloned role tracks, notes, section-family membership, and pattern-variation lineage, add/select a lead role track in the active section, display clickable mute/solo/record-arm flags for role tracks, apply mute/solo to section playback, and require record-arm for app recording paths, tighten the active section loop to a two-beat range, cycle the selected section purpose and selected-section loop policy, update selected-section family identity, update selected-track canonical-pattern variation-family and pattern-collection identity, update selected-track subsection call-response identity, author a selected-section asset manifest from role tracks, and cycle the selected-track subsection skeleton function through authored labels used by graph inspection and proposal-context export, update the beat-0 project tempo-map entry through a transport control, select an available JUCE audio output before preview or loop playback attaches the audio callback, toggle audible metronome clicks for section-loop preview/playback, draw visible loop start/end boundaries and an active playhead in the piano roll while selected-section transport runs, select the quantize grid used for next-grid recording, record a deterministic next-grid note into the active track with raw note-on/off provenance, draw committed notes into the selected role-track clip from empty piano-roll grid positions without raw MIDI provenance, start an active selected-section loop transport from Play and stop it from Stop, cycle/select available JUCE MIDI inputs, schedule note-on monitor playback at the next selected grid through a separate safe-thread monitor queue and built-in/VST3 preview render paths, and drain callback-queued note events into the active track or active loop transport off the callback, including cross-wrap overdub that refreshes the immutable playback snapshot for subsequent built-in loop playback, load `heuristic_exports/index.json` or normalized catalog JSON as read-only song/section/pattern evidence and carry that evidence into exported proposal context, load `instrument-catalog.json` metadata for built-in/VST3/SF2 candidates and assign the selected track to an available catalog instrument without loading plugin code, create an active take lane from the selected clip, promote the selected clip into a canonical pattern plus in-song pattern instance, undo/redo project mutations through the versioned project-state history, save/open the current project through the versioned `musicgraph-project-state/v5` artifact while still reading `v1`/`v2`/`v3`/`v4`, export committed notes to `MusicGraphDAW.export.mid` with project tempo/time/key metadata, export the active section/track as `musicgraph-proposal-context/v1` with primitive inventory, generation-pipeline steps, and recursive decomposition, and write a matching `codex_request` bundle for the external Codex workflow using the editable prompt plus optional `proposal.prompt.txt`/`proposal.style.txt` file overrides, load checked `proposal.pending.json` material either from `codex_request/proposal.pending.json` with bundle-manifest, pending-status, loop-range, and graph-source checks or from the top-level fallback path, show proposal rationale and first catalog evidence in the proposal panel, audition all pending proposal notes, mute a selected proposal note during full-proposal audition, or solo-audition the selected pending proposal note without committing them, accept/reject loaded proposals, select and edit pending proposal notes, partially accept a selected proposal note, select committed piano-roll notes, move/resize/transpose/delete selected material through domain commands, move and resize committed or pending proposal notes by direct piano-roll drag, refresh active built-in/VST3/SF2 loop playback snapshots after committed-material mutations, render the selected built-in preview track to a project-tempo-map-scheduled JUCE audio buffer, render the selected SF2-assigned track or pending proposal notes to a finite preview buffer with the shared native SF2 renderer, render a multi-track built-in mix for the active section loop, render selected catalog-assigned VST3 committed notes and finite repeated selected-section VST3 loop material through a hosted plugin preview path using the same project timing helper, run catalog-assigned VST3 and SF2 Play through immutable selected-track loop playback snapshots plus hosted-plugin/preloaded-SoundFont JUCE AudioSources, hand those buffers to a JUCE `AudioSourcePlayer` through the app's preview/play/audition buttons, and run built-in Play through an immutable selected-section loop playback snapshot plus sample-clock-driven JUCE `AudioSource` while Stop clears that playback and active loop transport. Its `--smoke` mode validates that graph/proposal fixtures can populate the view model and exercise those new-song/selection/catalog-context/graph-structure-panel/section-variation/structure-authoring/section-family-authoring/variation-family-authoring/pattern-collection-authoring/call-response-authoring/track-controls/audio-output-selection/metronome/playhead/tempo-update/grid-update/record/draw-note/MIDI-input-selection/MIDI-input-drain/MIDI-monitor/VST3-MIDI-monitor/loop-transport-overdub/snapshot-refresh/proposal-accept-snapshot-refresh/proposal-partial-accept-snapshot-refresh/instrument-assignment/VST3-catalog-preview/VST3-catalog-loop/take-lane/promotion/undo-redo/save-open/MIDI-export/export/prompt-style-export/Codex-bundle-export/load/Codex-bundle-load/Codex-bundle-reject/review-panel/review/audition/mute-audition/solo-audition/edit/piano-roll-drag-edit/project-tempo-map-preview/SF2-preview/SF2-snapshot-continuous-loop/section-mix/snapshot-continuous-built-in-loop/VST3-preview/VST3-loop-preview/VST3-snapshot-continuous-loop/loop callback paths without opening long-running UI or depending on audio hardware.
- The JUCE app smoke suite also validates catalog-assigned VST3 monitor preview and catalog-assigned VST3 proposal audition, so committed notes, queued monitor notes, and pending proposal notes can all reach a hosted plugin through the selected track's instrument catalog slot.
- Optional JUCE offline render gate. `musicgraph_juce_offline_render` reads a validated `musicgraph-project/v1` graph, schedules committed notes with the project tempo map, and writes a WAV from notes assigned to built-in sine/square instrument slots. This proves project graph data can drive JUCE audio output before production device/plugin hosting is introduced.
- Optional VST3 host/render gate. The JUCE build creates `MusicGraph Test Synth.vst3` and `musicgraph_vst3_offline_render`; the host loads the VST3, feeds tempo-map-scheduled MIDI note events from a validated project graph, renders through the plugin, and writes a non-silent WAV.
- Optional JUCE device smoke gate. `musicgraph_juce_device_smoke` opens JUCE's default audio output, runs a short callback-generated tone, enumerates MIDI inputs, enables the first available MIDI input, queues short MIDI callback messages through the engine realtime handoff, and can inject a deterministic test note that drains off-callback into both next-grid monitor scheduling and raw project provenance plus a next-grid committed note without touching catalog/proposal work.
- Optional VST3 device smoke gate. `musicgraph_vst3_device_smoke` loads `MusicGraph Test Synth.vst3` and a validated `musicgraph-project/v1` fixture before opening the audio device, precomputes section-loop MIDI from graph notes using project tempo maps unless an explicit smoke-test tempo override is supplied, can load pending proposal JSON only after pending-status, target, loop-range, and graph-source validation, then audition it or accept it into scratch-project graph notes with preserved proposal provenance, can inject a domain-scheduled next-grid monitor note, sends those events from a JUCE `AudioIODeviceCallback`, and verifies non-silent plugin output through the realtime device path.
- Proposal JSON validator in `tools/proposal_validator`.
- JSON schema drafts in `schemas`.
- Current JUCE/Tracktion dependency decision and licensing notes in `docs/TECH_STACK_DECISION.md`, with the detailed Tracktion fit/risk/adoption gate in `docs/TRACKTION_EVALUATION.md`.

## Build

From Windows PowerShell:

```powershell
cd C:\Users\leeor\FFCO\MusicAnalyzerDAW
cmake -S . -B build\vs2022 -G "Visual Studio 17 2022" -A x64
cmake --build build\vs2022 --config Debug
ctest --test-dir build\vs2022 -C Debug --output-on-failure
```

The app binary is produced at:

```text
build\vs2022\Debug\musicgraph_app.exe
```

Optional JUCE dependency gate:

```powershell
cmake -S . -B build\juce-vs2022 -G "Visual Studio 17 2022" -A x64 -DMUSICGRAPHDAW_ENABLE_JUCE=ON -DMUSICGRAPHDAW_FETCH_JUCE=ON
cmake --build build\juce-vs2022 --config Debug --target musicgraph_juce_smoke
ctest --test-dir build\juce-vs2022 -C Debug -R musicgraph_juce_smoke --output-on-failure
```

Use `-DMUSICGRAPHDAW_JUCE_SOURCE_DIR=C:\path\to\JUCE` instead of `MUSICGRAPHDAW_FETCH_JUCE=ON` when working from a local JUCE checkout.

Render a graph fixture through the JUCE offline path:

```powershell
cmake --build build\juce-vs2022 --config Debug --target musicgraph_juce_offline_render
build\juce-vs2022\musicgraph_juce_offline_render_artefacts\Debug\musicgraph_juce_offline_render.exe --project examples\project-render-smoke.graph.json --output build\juce-vs2022\render-smoke.wav
```

Render a graph fixture through an actual VST3 plugin:

```powershell
cmake --build build\juce-vs2022 --config Debug --target musicgraph_vst3_offline_render
ctest --test-dir build\juce-vs2022 -C Debug -R musicgraph_vst3_offline_render --output-on-failure
```

Open the JUCE audio/MIDI device boundary:

```powershell
cmake --build build\juce-vs2022 --config Debug --target musicgraph_juce_device_smoke
build\juce-vs2022\musicgraph_juce_device_smoke_artefacts\Debug\musicgraph_juce_device_smoke.exe --duration-ms 120
```

Open the first JUCE DAW workspace shell:

```powershell
cmake --build build\juce-vs2022 --config Debug --target musicgraph_juce_app
build\juce-vs2022\musicgraph_juce_app_artefacts\Debug\MusicGraphDAW.exe --project examples\project-vst3-render-smoke.graph.json --proposal examples\proposal-vst3-audition.pending.json
ctest --test-dir build\juce-vs2022 -C Debug -R musicgraph_juce_app_smoke --output-on-failure
ctest --test-dir build\juce-vs2022 -C Debug -R "musicgraph_juce_app_.*smoke" --output-on-failure
```

Open the JUCE audio device boundary with a hosted VST3 instrument:

```powershell
cmake --build build\juce-vs2022 --config Debug --target musicgraph_vst3_device_smoke
ctest --test-dir build\juce-vs2022 -C Debug -R musicgraph_vst3_device_smoke --output-on-failure
```

## Architecture

The system is divided into:

- `src/domain`: pure project, timing, graph, proposal, and import contracts.
- `src/engine`: realtime audio/MIDI boundary utilities.
- `src/app`: native UI shell.
- `src/catalog`: imported read-only corpus boundary placeholder.
- `src/proposal`: file-based Codex/proposal boundary placeholder.
- `tools`: offline import/validation utilities.

Realtime audio/MIDI must not call model APIs or launch Codex, block on disk, scan catalogs, scan plugins, or perform database work. Codex-assisted composition is a file workflow: the app exports structured data, the user runs Codex over those files, Codex reads/writes proposal artifacts, and the app validates/imports those artifacts. The app should not embed a chat surface, model client, Codex launcher, or autonomous agent loop for the core product path.

Discover instrument candidates without loading plugins:

```powershell
python tools/scan_instruments/scan_instruments.py scan > instrument-catalog.json
python tools/scan_instruments/scan_instruments.py validate instrument-catalog.json
```

Render an offline SoundFont preset preview:

```powershell
python tools/render_sf2_preview/render_sf2_preview.py --sf2 assets\FluidR3_GM.sf2 --bank 0 --preset 33 --midi-note 40 --output build\sf2-bass-preview.wav
build\vs2022\Release\musicgraph_sf2_offline_render.exe --sf2 assets\FluidR3_GM.sf2 --bank 0 --preset 33 --midi-note 40 --output build\sf2-native-bass-preview.wav
```

Inspect backend readiness for a project graph:

```powershell
build\vs2022\Debug\musicgraph_backend_readiness.exe --project examples\project-checkpoint.graph.json --instrument-catalog instrument-catalog.json --backend win32-preview
build\vs2022\Debug\musicgraph_backend_readiness.exe --project examples\project-checkpoint.graph.json --backend win32-preview --require-all-audible --require-no-fallback
build\vs2022\Debug\musicgraph_backend_readiness.exe --project examples\project-native-production-readiness.graph.json --instrument-catalog examples\instrument-catalog-smoke.json --backend native-production --output build\backend-readiness.json --require-all-audible --require-no-fallback
python tools\validate_backend_readiness\validate_backend_readiness.py --verify-input-digests --verify-project-graph --input-root . build\backend-readiness.json
```

## Source Corpus

The old repo assets remain the research source:

- `NORTH_STAR.md`
- `heuristic_exports/index.json`
- `heuristic_exports/songs/*.json`
- `user_settings/*.json`
- `project planning/heuristic generation/*.md`

The first importer preserves counts and warnings before normalization. Later importer passes should preserve full source provenance and map collections, families, pattern instances, and relationship edges into the typed graph model.

Generate a reviewable proposal from the current checkpoint context:

```powershell
python tools/import_old_corpus/import_old_corpus.py heuristic_exports/index.json > catalog.json
python tools/query_catalog/query_catalog.py catalog.json --style mmx --section-purpose main_theme --instrument-role bass --relationship-type variation --pitch-class 8 --duration-tick 96 --limit 5
python tools/migrate_catalog_song/migrate_catalog_song.py catalog.json --song-id launch_octopus --source-settings-dir user_settings > launch_octopus.project.json
python tools/validate_project_graph/validate_project_graph.py launch_octopus.project.json
python tools/migrate_catalog_corpus/migrate_catalog_corpus.py catalog.json --source-settings-dir user_settings --output-dir migrated_projects --output-manifest corpus-migration.json
python tools/validate_corpus_migration/validate_corpus_migration.py --verify-output-projects corpus-migration.json
python tools/summarize_project_graph/summarize_project_graph.py migrated_projects/mmx_flame_mammoth_stage.project.json > flame-mammoth.summary.json
python tools/export_proposal_context/export_proposal_context.py --catalog-index catalog.json --migrated-project migrated_projects/mmx_flame_mammoth_stage.project.json > proposal-context.json
python tools/proposal_context_validator/validate_proposal_context.py proposal-context.json
python tools/codex_proposal_workflow/codex_proposal_workflow.py prepare proposal-context.json --out-dir codex_request
python tools/proposal_service/generate_proposal.py proposal-context.json > proposal.pending.json
python tools/proposal_validator/validate_proposal.py proposal.pending.json
cp proposal.pending.json codex_request/proposal.pending.json
python tools/codex_proposal_workflow/codex_proposal_workflow.py check codex_request
```

The native checkpoint app can also import a migrated project graph with `ImportG`; it looks for `import.project.json`, then `launch_octopus.project.json`, then `migrated_projects/mmx_flame_mammoth_stage.project.json`. It validates the imported graph before replacing the in-memory project. The app can write its current section, selected role track, and prompt to `proposal-context.json` with `Export Ctx`, and the JUCE Export action also writes `codex_request/proposal-context.json`, `codex_request/CODEX_PROMPT.md`, and `codex_request/workflow.manifest.json` for the external Codex workflow. The request bundle records a digest of the exact context and the prompt names the primitive inventory, generation pipeline, recursive decomposition, current-track musical query, ranked catalog query, detail evidence, and note evidence fields Codex should use. Native proposal import paths, including the Win32 Load button plus JUCE startup `--proposal` and Load actions, reject non-pending proposals, target mismatches, notes outside the active loop, and missing graph clip/note source references before generated material can appear as pending notes. The JUCE Load action prefers `codex_request/proposal.pending.json` when present, requires the returned bundle manifest to include the current workflow sections, verifies it against the active section/track/role and proposal prompt, rejects mismatched context digests when the manifest provides one, attaches the verified digest as proposal-note provenance so accepted notes retain the exact request-context link, and rejects catalog song/section/pattern/tick claims that are absent from the bundled context before falling back to top-level `proposal.pending.json`. The prompt field is Codex-facing request text; a non-empty `proposal.prompt.txt` in the app working directory overrides the field for deterministic prompt-export runs, and `proposal.style.txt` can fill a `{style}` placeholder or append a style clause.
