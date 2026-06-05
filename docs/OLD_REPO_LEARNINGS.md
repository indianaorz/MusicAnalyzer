# Old Repo Learnings

The old repo is read-only research for the new MusicGraphDAW architecture.

## Keep

- Structure-first corpus thinking.
- Pattern versus pattern-instance separation.
- Recursive decomposition from `complete_song` to leaf material.
- Section purpose, subsection function, loop policy, and reduction lineage.
- Pattern collections and variation families as first-class concepts.
- Raw source provenance before normalization.
- Browser/catalog inspection as a useful read-only workflow.

## Do Not Keep

- Flask as the owner of realtime audio/MIDI.
- Monolithic JavaScript piano roll as project truth.
- Flat-file schema drift without versioned contracts.
- Training-pair exports as the source model.
- Any UI that hides graph edges or provenance.

## Corpus Snapshot

From `heuristic_exports/index.json`:

- 11 songs
- 44 section pattern entries
- 834 patterns
- 834 pattern instances
- 1,274 relationships
- 177 collections

The importer now also preserves queryable catalog facets from the old index:

- relationship types, including parent-child, repetition, variation, rhythmic variation, section family, and call-response
- collection types
- material roles
- primitive types
- section purposes
- subsection functions
- loop policies
- container kinds
- section family modes
- label variant groups

Per-song catalog rows preserve section counts, source paths, relationship counts, collection counts, section-purpose counts, subsection-function counts, and loop-policy counts. This is still read-only catalog metadata, not a full graph migration.
