# Data Model

## Project Root

`song` owns metadata. `complete_song` is the first structural graph node and is the source of recursive decomposition.

```json
{
  "schemaVersion": "musicgraph-project/v1",
  "projectId": "uuid",
  "title": "New Song",
  "tempoMap": [{"beat": 0, "bpm": 120}],
  "timeSignatureMap": [{"beat": 0, "numerator": 4, "denominator": 4}],
  "keyMap": [{"beat": 0, "root": "C", "mode": "major"}],
  "songStructure": {
    "rootNode": {
      "id": "song-root:new-song",
      "kind": "complete_song",
      "childEdgeIds": ["edge:contains:root:a"]
    }
  }
}
```

Flat section lists may exist as caches, but ordered `contains` edges are the source of truth. `songStructure.rootNode.childEdgeIds` must enumerate the root `complete_song -> section` `contains` edges; every listed edge must target a section from the active root, and every root section edge must be listed there.

Project graph artifacts must be valid before the app consumes them. The offline validator checks the core section, subsection skeleton, instrument-role track, clip, and note fields; verifies that section loops and note timing are finite and positive where required; and confirms clips/tracks/skeletons/notes are connected by typed `contains` edges instead of orphaned flat arrays.

Relationship validation is also semantic, not just syntactic. Edge type names must be from the versioned contract; `belongs_to_family`, `imported_from`, `derived_from_proposal`, lineage, and `instantiates` edges must use endpoint kinds that match their meaning. If a graph artifact carries explicit proposal endpoints, accepted material can use `derived_from_proposal` provenance, but generated notes still remain non-committed proposal material until an app/domain accept command copies them into a clip.

Proposal acceptance is append-only. Accepting all or selected pending proposal notes copies those notes into the target clip as committed `accepted_proposal` notes, creates ordered `contains` edges and `derived_from_proposal` provenance edges, and preserves all pre-existing committed note ids, timing, musical fields, raw-event provenance, and containment order. Replacing existing user material must remain a separate explicit edit command, not a side effect of proposal acceptance.

Project timing maps are first-class project state. New-song and checkpoint projects default to 120 BPM, 4/4, and C major at beat 0; imported graph JSON can override those maps; project-state persistence round-trips them; the project tempo command can update or insert validated tempo-map entries; proposal-context export includes them as `projectTiming`; and MIDI export uses them for tempo, time-signature, and key-signature meta events.

New-song creation initializes a valid minimal project rather than an empty invalid shell: metadata, a `complete_song` root, an intro section, a subsection skeleton, a bass role track, and an empty clip. From there, normal section and role-track commands extend the same graph used by imported catalog songs.

Section commands add root-level `complete_song -> section` edges with stable sibling order and reject overlapping authored loop ranges. Section purpose, loop policy, section-family membership, and section asset manifests are also editable through domain commands; they persist in project state and feed graph inspection plus proposal-context export so retrieval/generation can target the authored structural role, playback intent, family identity, and required role assets. Imported old-corpus project graphs may preserve section-local loop ranges where multiple sections start at beat 0; graph validation still requires each loop to be finite and non-empty, but command-time overlap checks remain the guard for newly authored absolute section ranges.

Role-track commands can add a subsection skeleton, instrument-role track, and empty clip to an existing section. The command creates the `section -> subsection_skeleton -> instrument_role -> clip` containment chain so the section is immediately recordable. A subsection skeleton function is editable through a domain command, persists in project state, and is exported in the current-track proposal context as `subsectionSkeletonFunction`. Proposal context also carries the selected `targetTrack` and `graph.instrumentRoleTracks` with instrument slot, mute, solo, and record-arm state, and validation requires the target track to appear in that track list. This keeps the file boundary aligned with the DAW track list Codex is reasoning over.

Subsection-skeleton call-response membership is also graph truth. The selected-track authoring command upserts a `call_response_group` record, rewrites the selected track skeleton's `subsection_skeleton -> call_response_group` `belongs_to_family` edge, logs the command, and exposes the group id/name in graph inspection and proposal context.

Canonical-pattern family and collection membership is graph truth, not a flat tag on a clip. The selected-track authoring commands upsert `variation_family` or `pattern_collection` records, rewrite the selected canonical pattern's corresponding `belongs_to_family` edge, log the command, and expose the selected track's family or collection id/name/type in graph inspection and proposal context. This gives Codex the current pattern-variation and collection intent from files while generated notes remain pending proposals until accepted.

Undo/redo history is kept outside persisted `ProjectState` as serialized snapshots. This gives the checkpoint reversible commands without polluting saved project files with editor-local history.

## Checkpoint Fixture Shape

The current native checkpoint seeds one minimal graph that exercises the recursive contract:

```text
complete_song song-root:checkpoint
  section section:a
    subsection_skeleton skeleton:a:loop
      instrument_role track:bass
        clip clip:bass:a
        pattern_instance pattern-instance:bass:a:1
        pattern_instance pattern-instance:bass:a:repeat
        pattern_instance pattern-instance:bass:a:variation
        pattern_instance pattern-instance:bass:a:rhythmic
        pattern_instance pattern-instance:bass:a:simplified
```

Each pattern instance has an `instantiates` edge to `pattern:bass:a`. The related instances also exercise `repetition_of`, `variation_of`, `rhythmic_variation_of`, and `simplification_of` lineage edges. The canonical pattern has `belongs_to_family` edges to both `collection:mmx:bass` and `variation-family:bass:a`, plus an `imported_from` edge to `catalog:heuristic_exports`.

Section, variation, collection, and call-response families are first-class project records, not only edge labels. The checkpoint links `section:a` to `section-family:main-theme`, `pattern:bass:a` to both `collection:mmx:bass` and `variation-family:bass:a`, and `skeleton:a:loop` to `call-response:checkpoint:a` with `belongs_to_family` edges.

The domain validator requires represented structural entities to be reachable by `contains` edges from `complete_song`, and it requires nested `orderPath` values to extend the parent path.

See `examples/project-checkpoint.graph.json` for the JSON form of this fixture.

## Endpoint Kinds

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

## Edge Types

Required edge types:

- `contains`
- `instantiates`
- `repetition_of`
- `variation_of`
- `simplification_of`
- `rhythmic_variation_of`
- `belongs_to_family`
- `derived_from_proposal`
- `imported_from`

`contains` edges must carry `orderIndex` and `orderPath`. Non-`contains` edges set those fields to `null` unless a future schema version explicitly gives that edge type ordering.

## Timing Policy

The default recording policy is:

- preserve raw note-on/off beats
- active loop range is `[loopStartBeat, loopEndBeat)`
- `next_grid` returns the smallest grid-aligned beat greater than or equal to the raw note-on inside the active loop
- on-grid notes stay on-grid
- just-after-grid notes advance
- near-loop-end notes wrap to `loopStartBeat` on the next pass if the next grid reaches loop end
- committed note start equals monitored start
- committed duration is a grid-quantized duration
- recorded MIDI commits require the target role track to be record-armed; raw event capture can exist before commit, but disarmed tracks cannot receive recorded note events

## MIDI Export

Committed clip notes can be exported as a Standard MIDI File. The export is intentionally derived from committed project notes only; pending proposals stay review material and are excluded until accepted into clips.

The checkpoint exporter writes:

- format 1 SMF data
- one tempo/meta track from project tempo, time-signature, and key maps, defaulting to 120 BPM, 4/4, and C major when a new/checkpoint project is created
- one MIDI track per instrument-role track
- note-on/note-off events from clip notes at the project beat positions
- track names from instrument-role metadata

## MIDI Import

Standard MIDI Files can be imported offline into a minimal `musicgraph-project/v1` graph. The importer creates one `imported_midi` section and skeleton, one role track and clip per MIDI track/channel containing notes, explicit timing maps, and top-level raw note-on/off performance events linked from each imported note. If the MIDI file's first tempo or time-signature meta event appears after beat 0, the importer prepends the project defaults at beat 0 and preserves the later change so app playback/export has a stable starting contract. The imported graph preserves the source file digest and MIDI tick positions, but it does not invent canonical patterns, variation families, or authored section labels; those remain later graph-authoring steps.

## Instrument Catalog

Instrument discovery is represented as `musicgraph-instrument-catalog/v1`. It is an inventory format, not a plugin-hosting result:

```json
{
  "schemaVersion": "musicgraph-instrument-catalog/v1",
  "summary": {"total": 3, "builtin": 1, "vst3": 1, "sf2": 1},
  "sourceRoots": {
    "vst3": ["C:/Program Files/Common Files/VST3"],
    "sf2": ["soundfonts"]
  },
  "instruments": [
    {"id": "instrument:builtin:sine", "kind": "builtin", "name": "Sine", "pluginFormat": "built_in", "available": true, "warnings": []},
    {"id": "instrument:vst3:chip-synth", "kind": "vst3", "name": "Chip Synth", "pluginFormat": "VST3", "path": "C:/Program Files/Common Files/VST3/Chip Synth.vst3", "available": true, "warnings": []},
    {
      "id": "instrument:sf2:snes-bass",
      "kind": "sf2",
      "name": "SNES Bass",
      "pluginFormat": "SoundFont2",
      "path": "soundfonts/SNES Bass.sf2",
      "available": true,
      "sf2PresetCount": 2,
      "sf2Presets": [
        {"name": "Bass", "bank": 0, "preset": 33},
        {"name": "Lead", "bank": 0, "preset": 80}
      ],
      "warnings": []
    }
  ]
}
```

The Win32 checkpoint still uses built-in tones. `instrument:builtin:sine` and `instrument:builtin:square` map to distinct generated preview waveforms for tone, loop, monitor, and proposal audition playback. External VST3/SF2 slots are inventory metadata in the Win32 path and use a built-in preview fallback until real hosting/sampling is implemented. The scanner may parse SF2 RIFF preset headers into `sf2PresetCount` and `sf2Presets`; the shared native SF2 renderer can additionally decode a simple preset/instrument/sample path into a WAV, finite JUCE app preview buffer, or preloaded selected-track snapshot loop source for validation. That path is not a full sampler and does not perform catalog or file work in the callback. The catalog gives later JUCE/Tracktion work a stable data contract for VST3/SF2 candidates before any plugin is loaded.

The C++ domain can parse this catalog, including optional SF2 preset metadata, and the native shell can display its counts from `instrument-catalog.json`. Track `instrumentSlotId` values remain stable ids. The JUCE app preview path can resolve an assigned VST3 catalog slot to a hosted plugin instance and an assigned SF2 catalog slot to the shared native SoundFont renderer; production realtime VST3/SF2 hosting remains later engine work.

Role tracks can be assigned to instrument slots through a domain command. When an instrument catalog is provided, assignment requires an available catalog instrument id; missing or unavailable VST3/SF2 candidates are rejected before the track is changed.

## Take Lanes

Clips can hold take lanes as alternate note sets. A take lane copies the current playable clip notes into a named lane and marks that lane active. While a take lane is active, loop playback, MIDI export, overdub recording, and clip-to-pattern promotion use the active take notes instead of the base clip notes.

Take-lane notes remain normal project notes for validation and provenance: they have stable note ids, `clip -> note` containment edges, and are persisted with the project state. A clip may have at most one active take lane.

## Piano Roll Editing Commands

The domain supports production piano-roll style note edits as selected-note commands:

- draw a committed note into the selected section/track clip
- update one note by id
- move selected notes by a beat delta
- resize selected notes by a duration delta
- transpose selected notes by semitones
- delete selected notes

Drawn notes use `source: "drawn"`, carry no raw MIDI event ids, and still receive normal `clip -> note` containment plus a command-log entry. The draw command requires the note start and duration to fit inside the selected section loop; recorded MIDI remains the path that preserves raw note-on/off provenance.

Batch edits validate the whole selection before mutating any note. Invalid pitches, negative starts, non-positive durations, duplicate ids, missing ids, or non-finite deltas reject the command without partially editing the selection. Deleted notes also remove note relationships so graph validation does not retain dangling note edges.

The Win32 checkpoint exposes this path for one selected committed note at a time: the selected note is highlighted in the timeline, `Edit` transposes it by an octave, `Del` deletes it, and keyboard commands move, resize, or transpose it through the same selected-note domain commands. The JUCE checkpoint also maps empty piano-roll clicks to drawn committed notes, and maps direct piano-roll drag movement/resizing of committed notes to the selected-note commands. Drag edits for pending proposal notes update the pending proposal note set through the proposal lifecycle contract instead of committing notes. This is still a checkpoint editor, not the final piano-roll UI.

## Proposal Lifecycle

```text
draft request -> pending proposal -> auditioned -> accepted/rejected/partially accepted -> committed notes
```

Supported domain commands:

- add pending proposal
- mark proposal auditioned
- replace pending/auditioned proposal notes after user editing
- reject proposal
- accept all proposal notes
- accept selected proposal notes, leaving the proposal `partially_accepted`

Accepted notes are copied into the target clip with project-owned note ids, `clip -> note` containment edges, and `derived_from_proposal` provenance edges.

Audition is a review state, not a commit path. The app may render every pending proposal note, a review-session muted-note-filtered view for full-proposal audition, or a temporary one-note view of the selected pending proposal note for solo audition, but the proposal notes remain pending project data until an accept command copies them into the target clip.

Proposal JSON may also carry:

- the original text `prompt`
- `catalogEvidence` used to ground the proposal, including source song, matching section, role assets, family metadata, relationship-type counts, and compact detail-evidence counts
- a short `rationale`, ideally naming the structural basis used from section purpose, subsection function, generation pipeline, recursive decomposition, or family/collection context

Those fields are review context. They do not make the proposal committed material.

The native domain parser keeps the proposal `prompt`, `rationale`, and compact `catalogEvidence` summaries on the in-memory `Proposal` so review UI can show why the yellow notes were proposed. `musicgraph-project-state/v5` persists that review metadata, track mute/solo/record-arm state, section loop policy, and section asset manifests across checkpoint save/open; the parser still accepts earlier `v1`, `v2`, `v3`, and `v4` project-state artifacts.

The domain can parse `musicgraph-proposal/v1` JSON into a pending `Proposal`. Project insertion still goes through `addPendingProposal`, which requires an existing section and target track, rejects already accepted/rejected proposal states, rejects notes outside the target section loop, and verifies graph clip/note source references before proposal material can enter project state. Proposal-note replacement, audition/scheduling, acceptance, and project-state validation re-run the same graph validation so pending or persisted review material cannot drift outside the target loop, cite missing graph sources after import, or reach preview/commit paths from stale invalid state.

Proposal-note source fields are preserved as note provenance before insertion and through acceptance:

- `sourceGraphClipId`
- `sourceGraphNoteId`
- `sourceCatalogPatternId`
- `sourceCatalogStartTick`

This lets Codex seed proposals from either app-exported graph notes or old-corpus catalog evidence without losing the source trail when the user accepts the material.

When a returned proposal includes catalog source provenance, `tools/codex_proposal_workflow check` and the JUCE returned-bundle loader verify that `sourceCatalogPatternId` and any non-null `sourceCatalogStartTick` resolve to the original `catalog.noteEvidence` in the request bundle. This keeps external Codex output tied to evidence the app exported instead of allowing fabricated catalog references.

The workflow checker and JUCE returned-bundle loader also verify returned `catalogEvidence` review metadata against the same request context. A proposal may cite catalog songs and section pattern ids only when those ids were present in `catalog.queryEvidence`, `catalog.detailEvidence`, or `catalog.relevanceHints` in the original bundle, and a section id must belong to the cited song when both are present.

When the JUCE returned-bundle loader verifies a manifest `contextDigest`, it adds `proposal-context-digest:<sha1>` to every pending proposal note. Acceptance copies that note-level provenance before adding the proposal id, so committed Codex-authored notes retain both the proposal link and the exact request-context digest across save/load.

## Codex Proposal Workflow Manifest

`tools/codex_proposal_workflow` packages proposal work as `musicgraph-codex-proposal-workflow/v1`. The manifest is deliberately small because the source of truth remains `proposal-context.json`:

```json
{
  "schemaVersion": "musicgraph-codex-proposal-workflow/v1",
  "requestId": "codex-proposal:section-a:track-bass:digest",
  "contextDigest": "sha1-of-exact-proposal-context-json-file",
  "contextFile": "proposal-context.json",
  "promptFile": "CODEX_PROMPT.md",
  "expectedProposalFile": "proposal.pending.json",
  "request": {
    "prompt": "write a variation of this bassline",
    "sectionId": "section:a",
    "trackId": "track:bass",
    "instrumentRole": "bass"
  },
  "structureContext": {
    "pipelineFunctions": ["instantiate_complete_song", "decompose_song_root", "resolve_role_layer"],
    "recursiveRoot": {"kind": "complete_song", "id": "song-root:project"},
    "hasPrimitiveInventory": true,
    "hasRecursiveDecomposition": true
  },
  "catalogContext": {
    "hasMusicalQuery": true,
    "hasQueryEvidence": true,
    "hasDetailEvidence": true,
    "hasNoteEvidence": false
  },
  "rules": [
    "Read proposal-context.json as the source of truth.",
    "Use graph.primitiveInventory, graph.generationPipeline, graph.recursiveDecomposition, catalog.musicalQuery, catalog.queryEvidence, catalog.detailEvidence, and catalog.noteEvidence when choosing material.",
    "Write reviewable proposal JSON only."
  ]
}
```

The workflow checker rejects malformed workflow manifests, manifest/context drift through `contextDigest`, proposal target drift, non-pending proposal status, notes outside the current loop, and source graph/catalog references that do not exist in the original context. The JUCE returned-bundle loader also requires the schema-level workflow manifest sections, enforces the same digest when the manifest provides it, records that digest as proposal-note provenance, and rejects ungrounded `catalogEvidence` or note-level catalog source provenance when the returned proposal cites catalog songs, sections, patterns, or ticks, while still accepting older test bundles that predate the digest field. `CODEX_PROMPT.md` also names `graph.primitiveInventory`, `graph.generationPipeline`, `graph.recursiveDecomposition`, `catalog.musicalQuery`, `catalog.queryEvidence`, `catalog.detailEvidence`, and `catalog.noteEvidence` so the external Codex session sees the structural graph, current musical material, and old-corpus evidence as the composition source of truth.

## Read-Only Catalog

The old heuristic export is normalized into a read-only `musicgraph-catalog/v1` document before proposal context is assembled. The catalog keeps aggregate counts, but it also preserves per-song structural evidence that later generation needs:

- ordered `sectionPlans` from the old `songPlan.sectionPatternIds`
- detailed `patternDetails` for old source patterns
- detailed `patternInstanceDetails` for in-song occurrences and recursive order paths
- normalized `relationshipEdges` that retain the old relationship type and map it to catalog edge semantics
- `harmonicFingerprint` and `rhythmicFingerprint` on pattern details when source note arrays are available
- section purpose, loop policy, section family, section skeleton, range, and ordered child pattern ids
- section `assetManifest` data for the role/layer patterns that realize the section
- `roleAssets` indexed by normalized asset label, e.g. bass, drums, brass, pad
- `relationshipsByType` for repetition, variation, rhythmic variation, section family, and call-response evidence
- `families` containing section families, variation families, call-response groups, and pattern collections
- `sourceSettingsRefs` for the authored `user_settings/*.json` files that fed the old export

Proposal context ranking uses this structure to prefer prior songs that both match the current section purpose and contain assets for the requested instrument role.

The native checkpoint can also serialize its in-memory project graph into `musicgraph-proposal-context/v1`. That app-exported context contains the current section, target role track, resolved prompt, rooted graph edges, clips/notes, graph inspection counts, primitive inventory, ordered generation-pipeline steps, recursive decomposition, catalog source declarations, current-track `catalog.musicalQuery` hints, loaded catalog preview summary/facet/hint evidence, and bounded `catalog.detailEvidence` for the top catalog songs when `catalog.json` or `heuristic_exports/index.json` is available. `detailEvidence` carries matching section plans, compact pattern details including harmonic and rhythmic fingerprints, pattern instances, relationship edges, and source settings references so external Codex can inspect old-corpus structure from the same request file instead of relying only on aggregate counts. The JUCE app can resolve that prompt from `proposal.prompt.txt`, optionally apply `proposal.style.txt` by replacing `{style}` or appending a style clause, write a matching `musicgraph-codex-proposal-workflow/v1` request bundle with `proposal-context.json`, `CODEX_PROMPT.md`, and `workflow.manifest.json`, and load returned `codex_request/proposal.pending.json` files after manifest target, pending-status, loop-range, and graph source-reference checks. The richer Python context exporter remains the path that ranks old-corpus evidence from full per-song section plans and role assets; it now includes the derived primitive/pipeline/decomposition graph context plus the `musicgraph-catalog-query/v1` output under `catalog.queryEvidence` so proposal generation can consume the same ranked query contract. When the selected target track already has committed notes, both native and Python context exporters record `catalog.musicalQuery` from those notes using the catalog tick convention; the Python exporter also feeds pitch-class, duration, and onset-interval hints into ranked query evidence.

The Python context exporter can also accept migrated project JSON files via `--migrated-project`. When those projects contain materialized source notes, matching section/role clips are summarized under `catalog.noteEvidence`. The deterministic proposal service uses that note evidence as an optional rhythmic/pitch seed while still emitting reviewable pending proposal notes. Accepted notes still require the normal proposal lifecycle; source evidence never commits directly.

When `catalog.noteEvidence` is absent, the deterministic proposal service can also seed from the current graph clips in `musicgraph-proposal-context/v1`. Those generated notes carry `sourceGraphClipId` and `sourceGraphNoteId` review metadata, still remain pending proposal material, and still require acceptance before becoming committed notes.

The C++ catalog preview parser also carries old-corpus pattern details, pattern-instance details, relationship edges, and source settings references into the native shell. The current app presents those as compact browseable song-detail counts and representative edge/pattern/source fields; later catalog UI can expand the same parsed data into a full old-song detail browser.

The first musical fingerprints are intentionally conservative. For patterns with source note arrays, the importer records a harmonic fingerprint with note count, pitch range, bass pitch class, strongest duration-weighted pitch class, unique pitch classes, raw pitch-class counts, and duration-weighted pitch-class counts. It also records a rhythmic fingerprint with note count, span ticks, total duration ticks, smallest observed timing grid, unique duration ticks, duration-count summaries, and unique adjacent onset intervals. Patterns without available source notes omit those fields instead of guessing.

## Catalog Query Result

`tools/query_catalog/query_catalog.py` emits `musicgraph-catalog-query/v1`. This is the first explicit query artifact between the read-only old corpus and future proposal generation.

The result keeps the query parameters, source catalog summary, and ranked evidence records:

```json
{
  "schemaVersion": "musicgraph-catalog-query/v1",
  "query": {
    "style": "mmx",
    "sectionPurpose": "main_theme",
    "instrumentRole": "bass",
    "relationshipType": "variation",
    "pitchClasses": [],
    "durationTicks": [],
    "onsetIntervalTicks": []
  },
  "catalogSummary": {
    "songs": 11,
    "sections": 44,
    "patterns": 834,
    "patternInstances": 834,
    "relationships": 1274,
    "collections": 177
  },
  "resultCount": 1,
  "results": [
    {
      "resultType": "section",
      "score": 22,
      "evidence": ["style_text", "section_purpose", "role_asset", "relationship_type"],
      "songId": "mmx_storm_eagle",
      "sectionPatternId": "45ec0d41-35b9-4e33-a1bc-e0b1835ebe14",
      "sectionPurpose": "main_theme",
      "roleAssetLabels": ["slap bass 2"]
    }
  ]
}
```

Section results are the preferred proposal-grounding evidence because they preserve song, section purpose, loop policy, role assets, section family, skeleton id, and relationship-type counts together. Pattern results are used when a query targets lower-level material, especially harmonic pitch-class fingerprints or rhythmic duration/onset fingerprints.

## Catalog Song Migration

`tools/migrate_catalog_song/migrate_catalog_song.py` converts one normalized catalog song into a reviewable `musicgraph-project/v1` graph artifact. It is the first bridge from read-only old-corpus evidence into the new project graph contract.

The migrated artifact preserves:

- a `complete_song` root with ordered section child edges
- section records with source pattern ids, source tick ranges, loop policy, family metadata, and beat-range loops derived from source ranges
- subsection skeleton records inside sections
- instrument-role tracks and empty clips for each section asset manifest entry
- canonical patterns for old source patterns
- non-root pattern instances from the old corpus, including section-container instances and role-layer instances
- `instantiates` edges from migrated instances to canonical patterns
- `repetition_of`, `variation_of`, `rhythmic_variation_of`, and `simplification_of` lineage edges from old catalog relationships when both endpoints resolve to migrated canonical patterns
- `imported_from` provenance edges from canonical patterns to the catalog source
- section family, variation family, call-response group, and pattern collection records when present
- `belongs_to_family` membership edges for migrated sections and canonical patterns
- migration metadata with source counts and migrated counts
- skipped uncontained source pattern-instance ids when the old instance cannot yet be placed on a valid new containment path

The tool intentionally does not synthesize notes where the catalog has only structure. It keeps source ranges and fingerprints as provenance so later passes can decide how to materialize editable notes or audio/MIDI assets.

When `--source-settings-dir` is provided, migration also looks for source `s_notes` arrays in the referenced `user_settings/*.json` files. Note-bearing source patterns that are not already section asset-manifest entries are placed under a dedicated `materialized_notes` subsection skeleton with generated role tracks and clips. Migrated note `startBeat` values are local to the containing section/clip, while `sourceStartTick` and `sourceDurationTicks` preserve the absolute source timing. The current source corpus exposes 30 such notes, all from `mmx_flame_mammoth_stage`; songs without source `s_notes` remain structure-only rather than receiving guessed notes.

Migrated project graphs should pass `tools/validate_project_graph/validate_project_graph.py` before being used as proposal context or imported into the native app. The validator is stricter than JSON shape validation: it checks that references resolve, root child edge ids enumerate the root `complete_song -> section` edges, containment paths are reachable from `complete_song`, siblings under a parent do not reuse the same `orderIndex`, child `orderPath` values extend parent paths, pattern instances match their `contains` edge paths, pattern instances instantiate canonical patterns, and canonical patterns retain `imported_from` provenance.

`tools/summarize_project_graph/summarize_project_graph.py` emits `musicgraph-project-summary/v1` for a checkpoint or migrated project. The summary keeps validator issues next to counts for sections, subsection skeletons, role tracks, clips, notes, canonical patterns, pattern instances, families, collections, and relationship types. It also produces ordered section summaries and proposal target candidates keyed by section, role track, clip, source pattern, note count, and canonical-pattern evidence. To support North Star audits, the same summary now derives a primitive inventory, ordered generation-pipeline steps such as `instantiate_complete_song`, `decompose_song_root`, `expand_section_container`, `expand_subsection_skeleton`, `resolve_role_layer`, and `resolve_leaf_material`, plus a recursive decomposition tree from ordered `contains` edges. This gives the native app, Codex file workflow, and manual audits a compact handoff without treating the summary as the source of truth.

The native/domain boundary can import the same `musicgraph-project/v1` JSON with `parseProjectGraphJson`. The importer maps catalog sources, sections, subsection skeletons, instrument-role tracks, clips and notes, canonical patterns, pattern instances, families, collections, and typed relationships into `ProjectState`, then relies on `validateProjectState` before the app uses it. This is the current bridge that makes imported songs and newly created checkpoint songs share one graph model.

`inspectProjectGraph` is the native-side read model for graph browsing. It summarizes project entity counts, current section/track structure, canonical-pattern references for the selected track, and lineage/provenance edge counts. The Win32 graph panel renders that summary, and the JUCE graph panel additionally walks ordered `contains` edges from `complete_song` into the selected section to show section, subsection skeleton, role track, clip, note, and pattern-instance material. Imported and newly authored material are inspected through the same domain interpretation.

`tools/migrate_catalog_corpus/migrate_catalog_corpus.py` emits `musicgraph-corpus-migration/v1`, a manifest for the whole old corpus. The current corpus migration validates all 11 songs and preserves aggregate lineage totals from the source catalog:

- `repetition_of`: 233
- `variation_of`: 159
- `rhythmic_variation_of`: 31
- migrated canonical patterns: 834
- materialized notes with `--source-settings-dir user_settings`: 30

The manifest also records skipped uncontained pattern-instance counts. Those skipped instances mark the remaining normalization work needed before every old nested occurrence can become a reachable new-project node.
