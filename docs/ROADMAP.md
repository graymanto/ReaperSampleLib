# Roadmap

## 0.1 — Mac host proof
- Validate extension lifecycle, docking/floating/remembered placement, focus, preview routing, drag onto arrange, native instrument creation, error handling.
- Improve sizing and keyboard interaction based on the real dock.
- Establish versioned CLI JSON protocol with contract fixtures and structured errors.
- Add diagnostic action to dump RS5K parameter IDs, names, formatted values and MODE for reliable mapping.

## 0.2 — Browser polish
- Faceted metadata filters (source/category, type, note/key, tempo range, tags, availability, format, length), saved searches, favorites, recent history, multi-select and paging; CLI implements query features, frontend renders them.
- Inspect candidate groups, individual regions and provenance; preview selected sample, original patch or alternate mapping, and provide SFZ export / MSoundFactory workflow.
- Audition transport sync, pitch/tempo matching, output routing and keyboard shortcuts.
- Project references: optional REAPER project media copy on explicit request, and a report of missing linked sample files.

## 0.3 — Similarity
- SampleLib computes versioned features/embeddings as an offline batch job; persist descriptors and indexing status, not audio duplicates. Compare timbre, transient shape, tonal content, rhythmic content, and user-selectable distance weights.
- Add Find similar from selection, similarity-ranked results combined with metadata filters and local availability, a/b audition and replace within pad or instrument.
- Inspiration mapping: seed from one sample or candidate, choose similar but distinct sounds per note, reproducible random seed, distance bounds, optional root constraints, range, diversity and reroll individual keys. Preview and inspect before committing. Output standard mapping plan usable by RS5K, SFZ and other exporters.

## 0.4 — Kit workflow
- In SampleLib, infer categories (kick, snare, clap, closed/open hat, percussion, etc.) using folder/tag/name rules first; preserve unclassified and allow manual override. Add acoustic classification later.
- Generate coherent kits by source, genre or acoustic match; lock pads, randomize remaining, replace with similar, audition and adjust gain/pan/choke/MIDI note. Standardize GM and custom layouts.
- Detect transients in loops, preview/edit slices; represent source file plus offsets, not destructive edits. Add slicing support to RS5K mappings only after reliable host offset verification.
- Save portable logical kit plans referencing sample IDs. Support track templates, multi-output routing, choke groups, and optional MIDI patterns. Reopen kit with offline pads visible and relink when files return.

## 0.5 — Cross-platform / performance
- Windows native docking adapter and process launcher; later Linux SWELL window adapter. Test each independently.
- Keep short-lived CLI first; if interactive search latency warrants it, add optional long-running local stdio JSON session (not a network server). No direct SQLite coupling.
- Catalogue portability and sync remain SampleLib responsibilities. Add stable IDs, root mappings, robust incremental indexing and optional SSH synchronization on the CLI side.
- Instrument limits/paging, batch preloads only as needed; avoid scanning/analysis inside REAPER.
