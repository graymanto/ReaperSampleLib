# Roadmap

What the REAPER browser does today, and what is planned. Catalogue features
(analysis, similarity, slicing) are built in SampleLib first; this extension
then gives them a place in REAPER. See SampleLib's roadmap for the catalogue side.

## Done

- **In REAPER:** a native extension with floating and docked windows, keyboard access, preview through REAPER, and dragging samples into the arrange view.
- **Browse:** fuzzy search, `@` suggestions for sounds, types, keys, tempos and packs, chips for availability, type and sound, sortable columns, and a waveform with playhead.
- **Instruments:** SampleLib's instrument suggestions, with a mapping preview, as RS5K tracks.
- **Kits:** 16 pads or a General MIDI layout, drum folders, random kits with reroll and lock, and unplaced samples. Output is one track with an FX container, or a folder with a track per pad.
- **Jam:** 16 pads of loops at one tempo and key, from the whole library or one folder, with reroll, lock, and a sidebar showing which loops fit.
- **Slice:** cut loops by hits or grid, edit the cuts, and zoom down to the sample. A drum loop's slices are classified as kick, snare, hat, open hat or percussion; a tonal loop's are named by their detected note. Notes can be set by ear against a reference tone. Output is every slice in order, each distinct sound on named pads from C2, a compact GM kit, or the notes as a tuned instrument across the keys, with an optional MIDI pattern in beats at the edit cursor. Choose any slice for any pad or key and what each slice plays. Each slice can stop short of the next cut and has its own fade in, fade out and decay, written to RS5K, and silence after a slice can be trimmed. Pads have choke groups (hats choke each other), gain, and velocity layers from repeated takes. Legato lines are cut where the pitch changes; notes can keep the loop's own tuning. A sliced loop reopens as it was left, and saves as SFZ. One slice can become an instrument track on its own.
- **Map:** a sound and its 120 nearest neighbours on a 2-D map, to wander by moving to a neighbour and to fill kit pads by drawing across sounds.
- **Copies:** new tracks can play copies in the project's folder or a shared pool, and an existing project's audio can be copied and relinked in one undo step. Originals stay where they are.
- **Similar sounds:** in Browse, with a closeness meter, on kit and jam pads (keeping the instrument, or the jam's tempo and key), and Vary unlocked pads.
- **Favourites and saved searches.** Tempos and keys measured from the audio are marked with ≈.
- **Changes to the project:** every change is one undo step, and nothing half-made is left on failure.

## Next

- **Copies, further:** collect a project's audio automatically when it is saved or
  archived, and copy what is used inside instruments made from SFZ patches.
- **Map, further:** zoom and pan, a filter by sound or type on the map, and
  dragging a sound straight onto a pad or the arrange view.
- **Audition in time:** preview loops at the project's tempo and in sync with the
  transport, and preview a slice pattern before creating it.
- **Slicing extras:**
  - several chosen slices (picked by hand, not by pitch) into one instrument;
  - round robins for repeated takes: RS5K cannot alternate between samplers on
    one note, so this needs a JSFX that cycles notes or the takes rendered to
    files; SFZ export could carry them as `seq_position` meanwhile.
- **Saved kits and jams:** reopen a kit by sample IDs, with offline pads shown
  and relinked when the drive returns.
- **Ratings,** if favourites turn out not to be enough.

## Later

- Windows support: docking, the process launcher and preview. Each needs testing on its own.
- A long-running SampleLib session instead of one process per request, if search latency calls for it.
- Paging past 500 results, multi-select, and recent history.
