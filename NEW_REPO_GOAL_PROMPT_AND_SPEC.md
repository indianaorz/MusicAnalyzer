# Clean-Slate Goal Prompt And Product Spec

Date: 2026-05-03

## One-Line Recommendation

Build the new project as a native Windows-first DAW in C++20 using JUCE for app/audio/MIDI/plugin foundations and seriously evaluate Tracktion Engine for sequencer/arrangement behavior. Keep the Codex/catalog proposal layer as a separate data boundary so Codex can reason over clean project and corpus files without being inside the realtime audio thread or embedded in the app.

Reasoning:

- The old repo's durable value is the structure-aware corpus, not the Flask/browser implementation.
- The new app needs realtime MIDI capture, quantized monitoring, loop recording, quantized playback, VST3 hosting, and future audio-device reliability. Those are native-app strengths.
- A browser UI can still be useful later for corpus browsing, but it should not own the clock, MIDI capture, audio callback, VST hosting, or project truth.

## Starter Prompt For Codex Goal Mode

Paste this into a new clean repo:

```text
Goal: Build a clean-slate native Windows-first AI-assisted MIDI composition DAW called MusicGraphDAW.

North Star:
Create a usable DAW for recording MIDI from a physical keyboard, hearing instrument playback delayed/scheduled to the next declared quantize boundary, looping within a declared song section, and organizing all created or imported material as a structure-aware song graph. The app must support both analysis of existing songs and creation of new songs at the same structural level: song -> sections -> subsection/role skeletons -> instruments -> canonical patterns -> repetitions/variations -> notes.

Important source repo:
The prior prototype is at:
C:\Users\leeor\FFCO\MusicAnalyzerDAW

Treat it as read-only research. Do not port the Flask app. Extract lessons from these files first:
- NORTH_STAR.md
- roadmap.json
- project planning/heuristic generation/schema_draft.md
- project planning/heuristic generation/complete_generation_pipeline_analysis.md
- project planning/heuristic generation/decomposition_semantics_review.md
- project planning/heuristic generation/raw_midi_to_labeled_workflow.md
- heuristic_exports/index.json
- user_settings/IntroductionStage.mid.json

Technical direction:
- Prefer a native C++20 app, Windows-first, CMake-based.
- Use JUCE for MIDI/audio/device/plugin/UI foundations unless a better current native stack is discovered.
- Evaluate Tracktion Engine for arrangement, looping, recording, plugin hosting, clips, and quantization, but check license implications before hard dependency.
- Support VST3 instruments as the primary plugin target. SoundFont support can be first delivered through a built-in sampler or an SF2-compatible plugin/instrument path.
- Do not force a browser or Electron app unless the native stack proves unworkable.

Product requirements:
1. A user can create a song, declare sections, choose a current section, set loop bounds, and record MIDI from a keyboard.
2. Incoming MIDI is captured immediately as raw performance events, but audible instrument playback is delayed/scheduled to the next selected grid boundary for section-loop playback.
3. The loop repeats inside the active section while recording and overdubbing.
4. Notes are stored as editable events on instrument-role tracks.
5. The app stores song structure as first-class data: sections, section families, subsection skeletons, instrument-role layers, canonical patterns, pattern instances, repetitions, variations, rhythmic variations, simplifications, and source provenance.
6. The app imports the old corpus/export JSON into a read-only catalog that Codex can reason over through exported context files.
7. A user can prompt Codex outside the app, for example: "write a bassline for the current section in the style of MMX." The app exports current-section context plus relevant catalog context to files that Codex can read, and Codex answers by writing proposal JSON.
8. Codex-generated proposal notes appear in the piano roll as yellow proposals. They are not real notes until accepted.
9. Proposals can be auditioned, edited, accepted, rejected, or partially accepted. Accepted proposal notes become normal DAW notes with provenance linking them back to the proposal and source context.
10. The UI must expose current song structure and the catalog of previous songs/sections/variations clearly enough that future Codex prompts can operate with minimal ambiguity.

First implementation checkpoint:
Create the repo architecture, schemas, and a narrow validation slice. This checkpoint exists to prove the stack and core contracts; it is not the full product goal.
- native app opens
- MIDI input device can be selected
- simple built-in instrument or sampler can sound notes
- user can define one section and loop range
- recording captures MIDI notes, commits starts with the next-grid policy, quantizes durations to the grid, and loops them back
- notes persist to a versioned project file
- a hardcoded proposal JSON can render as yellow notes and be accepted into the track
- a read-only importer can load the old heuristic export index and expose at least song/section/pattern counts
- one hand-authored graph fixture can round-trip ordered sections, role/subsection children, canonical patterns, pattern instances, relationship edges, and source provenance

Engineering rules:
- Keep realtime audio/MIDI separate from Codex/proposal generation, disk I/O, database writes, and catalog search.
- Use an event log or command model for undo/redo from the beginning.
- Version every persisted schema.
- Keep canonical pattern identity separate from in-song pattern instances.
- Preserve source provenance before normalization.
- Do not let generated material bypass review. Proposal -> accept -> committed note is mandatory.
- Add tests for quantization, loop wrapping, graph relationships, proposal acceptance, and import of old corpus shape.

Deliverables for the first Goal Mode cycle:
1. README.md with product goal, setup, and first validation checkpoint.
2. AGENTS.md with NIMBLE-style workflow and anti-drift rules.
3. docs/ARCHITECTURE.md.
4. docs/DATA_MODEL.md with JSON examples.
5. docs/VALIDATION_CHECKPOINT.md with acceptance criteria.
6. CMake project scaffold.
7. src/domain with pure domain model and tests.
8. src/app native shell stub.
9. tools/import_old_corpus script or placeholder with contract.
10. tests covering the domain model before complex UI work.
11. tools/codex_proposal_workflow script that prepares validated context bundles for Codex and checks returned proposal JSON before app import.

After scaffolding, stop and summarize the architecture, tradeoffs, and next build step before expanding scope.
```

## Product North Star

MusicGraphDAW should be a DAW where composition, labeling, retrieval, and Codex-authored proposals all operate on the same project truth.

The app is not just a piano roll with an embedded model text box. It is a structure-aware music workbench:

- record playable MIDI ideas in time
- declare song sections and loops
- organize material into instrument roles and pattern families
- analyze existing songs at the same level as new songs
- retrieve relevant prior material by style, section function, instrument role, and variation lineage
- let Codex propose notes as reviewable, audible, editable musical material through structured context and proposal files

## Transferable Learnings From The Current Repo

### Keep

- Structure-first corpus thinking from `NORTH_STAR.md`.
- Pattern vs pattern-instance separation from `schema_draft.md`.
- Recursive shape: `complete_song -> sections -> subsection skeletons -> variation families -> leaves`.
- Explicit relationships: parent-child, repetition, variation, rhythmic variation, simplification, section family, call-response.
- Source provenance and raw authored structure before normalization.
- Section asset manifests: which instrument-role layers realize a section.
- Strong labeling workflow: section skeleton first, role containers second, canonical source patterns third, lineage fourth.
- Heuristic export summary and corpus browser as a read-only catalog seed.

### Do Not Keep

- Monolithic Flask backend.
- Monolithic JavaScript piano roll.
- Flat-file schema drift without migrations.
- Browser ownership of realtime audio/MIDI timing.
- Synchronous rendering and heavyweight work in interaction paths.
- Training-pair export as the primary source model.
- UI that displays examples while hiding the graph contract.

### Important Corpus Facts To Carry Forward

Current heuristic export snapshot:

- 11 songs
- 834 patterns
- 834 pattern instances
- 1,274 relationships
- 177 collections
- relationship types include parent-child, repetition, variation, rhythmic variation, section family, and call-response

Most important pipeline correction:

- variation usually happens below section level
- sections often preserve or modify subsection/instrument skeletons
- generation should model section skeletons and variation families, not just sections and leaf notes

## Architecture Recommendation

### Primary Stack

- Language: C++20.
- Build: CMake.
- App/audio foundation: JUCE.
- Sequencer/DAW engine candidate: Tracktion Engine.
- Plugin format: VST3 first.
- Persistence: SQLite plus project folder assets, or a single project package containing SQLite and media.
- Offline/catalog tools: Python is acceptable for import, analysis, embedding, and migration tools.
- Codex/proposal integration: file-based data boundary first. The app writes structured context and receives structured proposal JSON; the real AI interaction is the user running Codex over those files, not an embedded model/API call inside the app.
- AI runtime rule: MusicGraphDAW should not embed a chat surface, model client, Codex launcher, or autonomous agent loop. The application is responsible for project truth, context export, proposal import, validation, audition, and user acceptance. Codex remains an external collaborator operating on files the app and tools produce.

### Why Native Windows First

The requirements are fundamentally realtime and host-like:

- low-latency MIDI input
- audio callback scheduling
- quantized monitoring
- loop recording
- plugin scanning/loading
- VST instrument UI hosting
- device/sample-rate/buffer management

A browser can draw a piano roll, but it is a poor owner for plugin hosting and reliable live MIDI/audio behavior. A native app can still expose JSON context files for Codex and can still use an embedded web view later if a browser UI becomes useful.

### License Checkpoint

Before committing to Tracktion Engine, decide whether this repo is personal/GPL-compatible or may become closed-source/commercial. Tracktion Engine is GPL/commercial, and it also requires the appropriate JUCE license for distribution. VST3 is now MIT as of SDK 3.8, but trademark usage still has rules.

## System Boundaries

### Realtime Engine

Owns:

- audio device callback
- MIDI input timestamping
- quantized MIDI note monitoring
- plugin/instrument rendering
- loop scheduler
- sample clock and transport
- safe event queues

Must not:

- call AI/model APIs or launch Codex
- block on disk
- block on database
- scan catalog
- allocate unpredictably in the audio callback

### Domain Model

Owns:

- songs
- sections
- loop regions
- tracks and instrument roles
- notes and clips
- canonical patterns
- pattern instances
- relationships
- proposal lifecycle
- undoable commands
- schema versions

This should be testable without launching the GUI or audio device.

### Catalog

Owns:

- imported source songs
- section summaries
- section skeletons
- variation families
- instrument-role manifests
- pattern fingerprints
- text/metadata embeddings
- provenance links

The catalog should be queryable by:

- style tag, e.g. `MMX`
- song family
- section purpose
- instrument role
- subsection skeleton
- loop policy
- relationship type
- rhythmic/melodic fingerprint

### Codex Proposal Workflow

Owns:

- assembling prompt context
- retrieving relevant catalog entries
- handing structured context to the user/Codex workflow
- validating proposal JSON
- returning proposal notes and rationale

The DAW remains the source of truth. Codex never commits musical material directly; it writes reviewable proposal JSON that the app validates and the user accepts, edits, partially accepts, or rejects.

This is a file workflow, not an embedded model integration. The application should not call a model API, launch Codex, host a chat/agent loop, or require model credentials for the core product loop; it only writes/reads validated artifacts:

1. App/tool exports `proposal-context.json`.
2. Workflow tool validates the context and writes a Codex request bundle.
3. The user runs Codex over the bundle, and Codex writes `proposal.pending.json`.
4. Workflow tool validates proposal target, loop range, and source references against the original context.
5. App loads the checked proposal as pending review material.

This boundary is intentional product scope, not just a first-slice shortcut. Future AI improvements should enrich the exported context, schema validation, provenance, retrieval ranking, and proposal review UX before adding any in-app model integration.

## Core Data Model

### Song Project

```json
{
  "schemaVersion": "musicgraph-project/v1",
  "projectId": "uuid",
  "title": "New Song",
  "tempoMap": [{"beat": 0, "bpm": 150}],
  "timeSignatureMap": [{"beat": 0, "numerator": 4, "denominator": 4}],
  "keyMap": [{"beat": 0, "root": "E", "mode": "minor"}],
  "songStructure": {
    "rootNode": {
      "id": "song-root:new-song",
      "kind": "complete_song",
      "childEdgeIds": ["edge:contains:root:intro", "edge:contains:root:a", "edge:contains:root:b"]
    }
  }
}
```

### Section

```json
{
  "id": "section:a",
  "name": "Part A",
  "purpose": "main_theme",
  "range": {"startBeat": 8, "endBeat": 24},
  "loopPolicy": "loop",
  "sectionFamilyId": "section-family:a",
  "subsectionSkeletonId": "skeleton:a",
  "instrumentRoleIds": ["role:drums:a", "role:bass:a", "role:lead:a"]
}
```

### Instrument Role Track

```json
{
  "id": "role:bass:a",
  "sectionId": "section:a",
  "role": "bass",
  "trackId": "track:bass",
  "instrumentSlotId": "instrument:vst3:chipsynth",
  "clipIds": ["clip:bass:a:take1"]
}
```

### Note Event

```json
{
  "id": "note:1",
  "pitch": 40,
  "velocity": 92,
  "startBeat": 8.0,
  "durationBeats": 0.25,
  "channel": 1,
  "source": "recorded",
  "rawPerformanceEventIds": ["raw:note-on:1", "raw:note-off:1"]
}
```

### Pattern And Instance

```json
{
  "canonicalPattern": {
    "id": "pattern:bass-motif-a",
    "name": "Bass Motif A",
    "role": "bass",
    "primitiveType": "leaf_pattern"
  },
  "patternInstance": {
    "id": "instance:bass-motif-a:part-a:1",
    "canonicalPatternId": "pattern:bass-motif-a",
    "sectionId": "section:a",
    "clipId": "clip:bass:a:take1",
    "materialRole": "new_material",
    "orderPath": [1, 0, 0]
  }
}
```

### Relationship Edge

```json
{
  "id": "edge:variation-of:1",
  "type": "variation_of",
  "sourceKind": "canonical_pattern",
  "sourceId": "pattern:bass-motif-a-prime",
  "targetKind": "canonical_pattern",
  "targetId": "pattern:bass-motif-a",
  "scope": "pattern",
  "evidence": "accepted_user_label",
  "transformTags": ["rhythmic_variation", "register_shift"],
  "orderIndex": null,
  "orderPath": null
}
```

### Relationship Endpoint Semantics

Relationship endpoints must be typed. The app must not infer endpoint kind from id prefixes alone.

Required endpoint kinds:

- `song`
- `complete_song`
- `section`
- `subsection_skeleton`
- `instrument_role`
- `clip`
- `canonical_pattern`
- `pattern_instance`
- `section_family`
- `variation_family`
- `call_response_group`
- `pattern_collection`
- `note`
- `proposal`
- `catalog_source`

Required edge families:

- `contains`: parent container to ordered child container or instance. Contains edges must include `orderIndex` and `orderPath`.
- `instantiates`: pattern instance to canonical pattern.
- `repetition_of`: pattern instance to prior pattern instance or canonical pattern.
- `variation_of`: pattern instance or canonical pattern to source instance or canonical pattern.
- `simplification_of`: simplified instance or pattern to source instance or pattern.
- `rhythmic_variation_of`: rhythmic variant to source instance or pattern.
- `belongs_to_family`: section, skeleton, pattern, or instance to a first-class family/group endpoint such as `section_family`, `variation_family`, `call_response_group`, or `pattern_collection`.
- `derived_from_proposal`: committed note, clip, pattern instance, or canonical pattern to accepted proposal.
- `imported_from`: catalog entity to source file/object provenance.

Containment and ordering are instance-level by default. Canonical-to-canonical edges describe reusable identity or family relationships; instance-to-instance edges describe in-song occurrences and local lineage. Cross-level edges are allowed only when the edge type makes the boundary explicit, such as `instantiates`, `derived_from_proposal`, or `imported_from`.

For every parent container, authored child order is stored on `contains` edges:

- `orderIndex` is the zero-based sibling index under the parent.
- `orderPath` is the full recursive path from the `complete_song` root to the child.
- siblings with the same parent must have unique `orderIndex` values.
- graph reconstruction must sort child edges by `orderIndex`, not by id, name, file order, or creation time.
- non-`contains` edges set `orderIndex` and `orderPath` to `null` unless a future schema version defines ordering for that edge type.

`complete_song` is the explicit recursive graph root endpoint for a song project or catalog song. The `song` entity owns project-level metadata; the `complete_song` node is the first structural container under that metadata and is represented by `songStructure.rootNode`. Flat section id arrays may exist only as derived caches, not as the source of truth.

### Structural Graph Acceptance Criteria

The ultimate product must prove that song structure is not stored as a flat list. A valid project or imported catalog song must be able to round-trip and display:

- one `complete_song` root with ordered child sections
- section purpose and section family identity
- subsection or instrument-role skeletons inside each section
- ordered child instances for each container
- canonical pattern identity separate from every in-song pattern instance
- explicit material role for each child: `new_material`, `canonical_reuse`, `repetition`, `variation`, `rhythmic_variation`, `simplification`, or `linked_derivation`
- provenance from source file, imported catalog object, recorded raw event, or accepted proposal
- relationship edges whose endpoint kinds and edge semantics are valid according to the schema
- pattern collections imported or authored as `pattern_collection` endpoints, with membership and family relationships preserved
- a graph/browser view that can show raw source structure, normalized structure, and lineage without hiding the edge types

The first validation checkpoint only needs one small fixture that exercises this contract. The full product goal is for every sufficiently labeled imported song and every created song to satisfy it.

### Proposal

```json
{
  "schemaVersion": "musicgraph-proposal/v1",
  "proposalId": "proposal:2026-05-03T12-00-00Z",
  "status": "pending",
  "target": {
    "sectionId": "section:a",
    "instrumentRole": "bass",
    "trackId": "track:bass"
  },
  "prompt": "Write a bassline for the current section in the style of MMX.",
  "notes": [
    {
      "pitch": 40,
      "velocity": 86,
      "startBeat": 8.0,
      "durationBeats": 0.25
    }
  ],
  "catalogEvidence": [
    {
      "songId": "mmx_boomer_kuwanger_stage",
      "sectionPurpose": "main_theme",
      "role": "synth bass",
      "reason": "similar loop policy and persistent subsection skeleton"
    }
  ],
  "rationale": "Uses short repeated bass cells and small rhythmic turns without copying a source pattern."
}
```

## Realtime Recording Behavior

### Active Section Loop

The transport has:

- active section id
- loop start beat
- loop end beat
- current playhead beat
- grid size, e.g. 1/16
- overdub enabled/disabled

When recording:

1. MIDI note-on is timestamped against the transport.
2. The raw input event is never used for direct-through sound.
3. The engine computes the next quantized trigger beat and schedules audible playback through the selected instrument at that grid position.
4. Raw note-on/note-off events are recorded unchanged for provenance and future re-quantization.
5. The committed note start uses the same scheduled trigger beat that the user heard during quantized monitoring.
6. If the note crosses loop end, it is either split or wrapped according to a documented policy.
7. The quantized note is added to the active clip.
8. The loop scheduler plays committed notes on the next pass.

Default quantized timing policy:

- `rawNoteOnBeat` and `rawNoteOffBeat` are always preserved.
- active loop ranges are half-open: `[loopStartBeat, loopEndBeat)`.
- `next_grid(rawNoteOnBeat, gridSize)` means the smallest grid-aligned beat greater than or equal to `rawNoteOnBeat` inside the active loop.
- if `rawNoteOnBeat` is already on a grid boundary, `next_grid` returns that same beat.
- if `next_grid` would equal or exceed `loopEndBeat`, it wraps to `loopStartBeat` on the next loop pass.
- `monitoredStartBeat = next_grid(rawNoteOnBeat, gridSize)`.
- `committedStartBeat = monitoredStartBeat`, not nearest grid.
- `rawDurationBeat = rawNoteOffBeat - rawNoteOnBeat`.
- `committedDurationBeat = max(gridSize, nearest_grid_duration(rawDurationBeat, gridSize))`.
- `committedEndBeat = committedStartBeat + committedDurationBeat` before loop-boundary handling.
- playback on later loop passes uses committed timing, so the stored note matches what the user heard while recording.
- alternate quantization policies may be added later, but they must be explicit project settings and must not destroy raw performance provenance.

Default loop-crossing policy:

- split at loop end if a held note crosses the boundary
- create a wrapped continuation at loop start only if sustain is still active
- preserve raw event provenance so the policy can be changed later

## Proposal Lifecycle

Codex-authored proposal notes must move through this state machine:

```text
draft request -> pending proposal -> auditioned -> accepted/rejected/partially accepted -> committed notes
```

Rules:

- Pending proposal notes render yellow.
- Pending notes can be moved/resized before acceptance.
- Pending notes can be muted or soloed for audition.
- Accepted notes adopt normal track color.
- Accepted notes retain proposal provenance.
- Rejected proposals remain in history but do not render by default.
- The proposal workflow cannot overwrite committed user notes unless the user explicitly selects a replace operation.

## UI Specification

First screen should be the actual DAW, not a landing page.

Required regions:

- Transport bar: play, stop, record, metronome, tempo, grid, quantize, active loop.
- Section lane: high-level song structure with named sections and loop bounds.
- Track list: instrument role, plugin/instrument slot, mute, solo, record arm.
- Piano roll: notes, grid, loop boundary, playhead, selected track.
- Pattern graph/sidebar: current section tree, canonical patterns, instances, variations.
- Catalog/proposal panel: current context, retrieval results, proposal request, pending proposals.

Proposal visuals:

- yellow note fill
- dashed outline or proposal badge
- accept/reject controls near proposal group
- evidence/rationale visible in the side panel, not over the piano roll

## Existing Song Labeling Workflow

The new app must support imported songs and created songs with the same structure model.

For existing MIDI:

1. Import MIDI into raw tracks and notes.
2. Preserve raw notes and source file provenance.
3. Declare top-level sections.
4. Add instrument-role containers inside sections.
5. Identify canonical motifs/loops.
6. Mark repetitions and variations.
7. Add optional rationale notes.
8. Export to catalog.

For new songs:

1. Create song structure.
2. Declare sections and loop regions.
3. Record or draw notes into role tracks.
4. Promote useful clips to canonical patterns.
5. Create repetitions/variations intentionally.
6. Ask Codex for proposals against current structure by exporting context files and importing proposal JSON.
7. Accept proposals into the same graph model.

## Import From Old Repo

Initial importer should read:

- `heuristic_exports/index.json`
- `heuristic_exports/songs/*.json`
- `user_settings/*.json`

It should map:

- old `song` to `CatalogSong`
- old `pattern` to `CatalogPattern`
- old `patternInstance` to `CatalogPatternInstance`
- old `relationships` to catalog edges
- old collections or collection candidates to `PatternCollection` / `pattern_collection`
- old `sectionAssetManifests` to `SectionAssetManifest`
- old `variationFamilies`, `sectionFamilies`, `callResponseGroups` to first-class catalog groups

Do not require old data to be perfect. Preserve import warnings and unresolved semantics.

## Ultimate Product Scope

This section describes the full MusicGraphDAW goal, not the first implementation checkpoint. The first checkpoint is intentionally smaller and exists only to validate the architecture, realtime path, persistence contract, proposal lifecycle, and structural graph model.

### Core Capabilities

- Builds on Windows.
- Native app opens.
- Audio/MIDI device selection works.
- MIDI keyboard quantized monitoring works through one simple built-in instrument.
- User can create one section and set loop bounds.
- User can record while looping.
- Committed note starts use the next-grid monitored trigger; durations quantize to grid duration.
- Recorded notes play back on subsequent loops.
- Project saves and reloads.
- Pending proposal JSON renders as yellow notes.
- Accept proposal commits notes into the track.
- Selected-note piano-roll edit commands can move, resize, transpose, and delete notes with all-or-nothing validation.
- Import old catalog index and display counts.
- Undo/redo for note edits and proposal acceptance.
- Section/track/pattern graph browser.

### Full DAW And Catalog Capabilities

- VST3 instrument scan and load.
- SF2 or sample-based instrument path.
- Versioned instrument inventory for built-in, VST3, and SF2 candidates exists before plugin hosting is introduced.
- MIDI export.
- Old corpus song detail browser.
- Advanced harmonic analysis.
- Multi-take lanes.

### Ultimate Acceptance Criteria

The full product is successful when:

- a user can create a song, declare sections, loop inside a section, record MIDI from a physical keyboard, and hear quantized monitored playback
- recorded raw performance events, committed notes, clips, sections, role tracks, pattern instances, canonical patterns, proposals, and provenance all persist to a versioned project file
- every committed Codex-authored note enters through proposal review and remains linked to proposal context after acceptance
- imported songs and newly created songs use the same graph model
- the graph can distinguish canonical pattern identity from in-song occurrence identity
- ordered section and subsection decomposition can be inspected recursively from `complete_song` to leaf material
- repetition, variation, rhythmic variation, simplification, family membership, containment, proposal provenance, and source provenance are explicit edge semantics
- catalog retrieval can select relevant prior material by style tag, section purpose, instrument role, subsection skeleton, loop policy, relationship type, and musical fingerprint
- realtime audio/MIDI remains isolated from AI, disk I/O, catalog search, and blocking plugin scans
- VST3/SF2 support works without becoming a prerequisite for validating the simpler built-in-instrument recording loop

## Test Plan

Pure domain tests:

- next-grid committed note starts plus grid-quantized durations
- `next_grid` boundary cases: on-grid stays on-grid, just-after-grid advances, near-loop-end wraps to loop start on the next pass
- loop wrap and split
- section range validation
- proposal accept/reject/partial accept
- pattern vs instance identity
- variation edge creation
- imported old export summary counts
- schema migration round trip

Realtime/manual smoke:

- MIDI input latency feels playable
- loop does not drift over several minutes
- overdub does not duplicate note-off events
- plugin load failure does not crash app
- audio thread keeps running when catalog search or Codex/proposal work is active

## Anti-Drift Rules

- Do not build a generic DAW first and hope structure comes later.
- Do not build an AI chat app with a piano roll attached.
- Do not treat accepted and proposed notes as the same state.
- Do not collapse canonical pattern identity into note clips.
- Do not infer style solely from song name. Use section skeletons, instrument roles, and variation families.
- Do not put Codex/proposal generation, disk I/O, plugin scanning, or catalog search on the audio thread.
- Do not overbuild VST support before the simple MIDI loop recording validation checkpoint works.

## Suggested Repo Layout

```text
MusicGraphDAW/
  AGENTS.md
  README.md
  CMakeLists.txt
  docs/
    ARCHITECTURE.md
    DATA_MODEL.md
    VALIDATION_CHECKPOINT.md
    OLD_REPO_LEARNINGS.md
  src/
    app/
    engine/
    domain/
    catalog/
    proposal/
  tools/
    import_old_corpus/
    export_proposal_context/
    codex_proposal_workflow/
    scan_instruments/
    proposal_validator/
  tests/
    domain/
    catalog/
  schemas/
    musicgraph-project-v1.schema.json
    musicgraph-proposal-v1.schema.json
    musicgraph-proposal-context-v1.schema.json
    musicgraph-codex-proposal-workflow-v1.schema.json
    musicgraph-catalog-v1.schema.json
    musicgraph-instrument-catalog-v1.schema.json
  examples/
    proposal-bassline.pending.json
```

## Sources Used

Local repo:

- `NORTH_STAR.md`
- `roadmap.json`
- `project planning/heuristic generation/schema_draft.md`
- `project planning/heuristic generation/complete_generation_pipeline_analysis.md`
- `project planning/heuristic generation/decomposition_semantics_review.md`
- `project planning/heuristic generation/raw_midi_to_labeled_workflow.md`
- `heuristic_exports/index.json`
- `user_settings/IntroductionStage.mid.json`

External current references:

- Tracktion Engine overview: https://www.tracktion.com/develop/tracktion-engine
- Tracktion Engine GitHub README/license notes: https://github.com/Tracktion/tracktion_engine
- JUCE AudioDeviceManager docs: https://docs.juce.com/master/classjuce_1_1AudioDeviceManager.html
- JUCE AudioPluginFormatManager docs: https://docs.juce.com/master/classjuce_1_1AudioPluginFormatManager.html
- JUCE module overview: https://docs.juce.com/master/index.html
- Steinberg VST3 licensing: https://steinbergmedia.github.io/vst3_dev_portal/pages/VST%2B3%2BLicensing/VST3%2BLicense.html
- Steinberg VST3 SDK README: https://github.com/steinbergmedia/vst3sdk
