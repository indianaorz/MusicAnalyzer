# Tracktion Engine Evaluation

Date checked: 2026-05-16

## Decision

Do not add Tracktion Engine as a repository dependency yet.

Tracktion Engine is technically aligned with the DAW parts of MusicGraphDAW, especially arrangement, recording, loop modes, plugin hosting, clip editing, automation, and quantization. It should remain the leading candidate for the production sequencer/arrangement engine once the project licensing direction is explicit.

For the current repo state, the correct move is to keep proving MusicGraphDAW-specific contracts on top of the domain model and optional JUCE gates:

- graph-first song structure
- raw MIDI provenance and next-grid recording semantics
- proposal review and provenance
- catalog import/query boundaries
- realtime-safe callback handoff
- JUCE device/VST3 smoke paths

Adding Tracktion before those contracts stabilize would increase dependency and licensing surface before the app knows exactly what must be delegated to an engine.

## Sources Checked

- Tracktion Engine product page: https://www.tracktion.com/develop/tracktion-engine
- Tracktion Engine GitHub README and license notes: https://github.com/Tracktion/tracktion_engine
- Tracktion Engine licence/agreement page: https://engine.tracktion.com/agreement
- Tracktion Engine licence FAQ: https://engine.tracktion.com/
- Tracktion Engine generated API docs: https://tracktion.github.io/tracktion_engine/namespacetracktion_1_1engine.html

## Technical Fit

Tracktion Engine is a strong fit for the DAW mechanics that are not unique to MusicGraphDAW:

| Requirement | Tracktion Fit | Notes |
| --- | --- | --- |
| Arrangement timeline | Strong | Tracktion's product page describes customizable arrangement rendering and a mature DAW-style engine. |
| MIDI clips | Strong | API docs include `insertMIDIClip`, which maps naturally to role-track clip material. |
| Recording | Strong | Product and API docs cover recording, punch, overdub, loop modes, and recording state helpers. |
| Looping | Strong | Product docs explicitly include loop modes; API docs include launch quantisation helpers. |
| Quantization | Strong | Product docs list MIDI quantisation, groove, MPE, and pattern generation. |
| Plugin hosting | Strong | Product docs list built-in and external plugin support; API docs include plugin insertion helpers. |
| Automation | Strong | Product docs mention automation curves and algorithmic modifiers. |
| Project graph ownership | Mixed | MusicGraphDAW's recursive song graph must remain canonical; Tracktion should be an execution/arrangement projection, not the source of truth. |
| Codex proposal workflow | Indirect | Tracktion should not know about Codex. Proposals stay JSON/domain artifacts until accepted. |
| Realtime constraints | Strong but still needs adapter discipline | Tracktion can own audio processing, but catalog search, proposal validation, and graph parsing must remain outside callbacks. |

## Licensing And Distribution Risk

Tracktion Engine is not a neutral implementation detail.

Current official source checks show:

- Tracktion Engine is provided as a JUCE module.
- Tracktion Engine is GPL/commercial licensed.
- Tracktion Engine is separate from JUCE and requires appropriate Tracktion and JUCE licensing for distributed products.
- Revenue/funding limits are based on the whole organization or individual that owns the licence, not only revenue from the Tracktion-based product.
- Exceeding a tier's revenue limit requires changing licence tier, ceasing distribution, or using GPL terms as applicable.

This means Tracktion should not become a hard dependency until one of these is true:

- the repo/product is explicitly GPL-compatible, including linked application code, or
- the project has a commercial Tracktion/JUCE licensing plan, or
- Tracktion is used only in a private local spike that is not distributed or merged as a required build path.

## MusicGraphDAW Boundary Decision

If Tracktion is added later, it should be behind an adapter boundary:

```text
ProjectState graph
  -> arrangement projection
  -> Tracktion edit/tracks/clips/plugins
  -> audio/MIDI device playback/recording
  -> committed capture events back into domain commands
```

Tracktion should not own:

- canonical pattern identity
- pattern instance relationships
- section family and variation lineage
- proposal lifecycle
- Codex request/response files
- catalog import/query data
- source provenance normalization

Tracktion may own:

- low-level audio/MIDI device integration
- plugin scan/load/instantiate paths
- timeline playback
- clip playback and arrangement execution
- recording take capture
- automation and edit playback internals

`tools/project_arrangement_projection/project_arrangement_projection.py` now provides the intended handoff shape for that future adapter: validated graph input becomes `musicgraph-arrangement-projection/v1` sections, section markers, timing events, role/instrument lanes, tracks, clips, note events, and lane-ordered MIDI note-on/note-off event pairs with source graph ids, a source graph digest, contiguous section arrangement spans, and note ranges in source, local-section, and arrangement coordinates. It can also validate a corpus-wide projection manifest from generated old-corpus project graphs. Tracktion can consume those projections later, but successful projection validation is not permission for Tracktion's edit model to become canonical project state.

`tools/sequencer_projection_smoke/sequencer_projection_smoke.py` is the current no-Tracktion consumer proof. It consumes single-project and corpus-wide arrangement projections and emits `musicgraph-sequencer-projection-smoke/v1` create operations for the edit, markers, timing events, tracks, clips, and MIDI inserts a future Tracktion adapter would create. This is not a substitute for a real Tracktion spike, but it gives the spike a stable input/output contract and CTest gates before licensing and dependency decisions are made.

`tools/sequencer_capture_smoke/sequencer_capture_smoke.py` is the matching no-Tracktion capture proof. It consumes a validated projection and emits `musicgraph-sequencer-capture-smoke/v1` raw capture commands plus a loop-transport record command with quantized, split committed-note segments. Corpus mode covers every generated old-corpus projection and writes explicit valid no-capture reports when a projection has no section/lane/clip target. A future `musicgraph_tracktion_loop_record_smoke` should prove the same shape with real Tracktion recording: Tracktion may capture and schedule, but the returned artifact must preserve raw MIDI provenance and route graph mutation through MusicGraphDAW domain commands.

## Revisit Gates

Revisit Tracktion when at least one of these becomes the next blocking milestone:

1. The JUCE app needs production multi-track recording beyond checkpoint smoke behavior.
2. The app needs robust VST3 instrument hosting inside the interactive workspace.
3. Loop transport must be driven by the production audio clock rather than preview buffers.
4. The app needs arrangement clip editing, take comping, automation, or punch/overdub behavior that would duplicate mature DAW engine work.
5. The licensing direction is known.

## Required Spike Before Adoption

Before merging Tracktion as an opt-in dependency, run a bounded spike with these artifacts:

- `MUSICGRAPHDAW_ENABLE_TRACKTION=ON` CMake option that defaults off.
- A local-source checkout path, not automatic fetching by default.
- `musicgraph_tracktion_smoke` target that creates an engine/edit without touching project files from the callback.
- `musicgraph_tracktion_project_projection_smoke` that consumes a validated `musicgraph-arrangement-projection/v1` artifact, creates Tracktion tracks/clips, then reports counts back to JSON compatible with the dependency-free `musicgraph-sequencer-projection-smoke/v1` create-operation shape.
- `musicgraph_tracktion_loop_record_smoke` that proves looped MIDI recording can return raw event provenance and committed note commands compatible with `musicgraph-sequencer-capture-smoke/v1` without making Tracktion the graph source of truth.
- `docs/TRACKTION_ADOPTION_DECISION.md` updated with the actual spike results and licensing choice.

Do not accept a Tracktion spike as successful unless it proves both technical fit and boundary fit. The main failure mode to avoid is letting Tracktion's edit model replace the recursive MusicGraphDAW song graph.
