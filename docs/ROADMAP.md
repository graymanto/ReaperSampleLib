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
- **Slice:** cut loops by hits or grid, edit the cuts, and zoom down to the sample. A drum loop's slices are classified as kick, snare, hat, open hat or percussion; a tonal loop's are named by their detected note. Notes can be set by ear against a reference tone. Output is every slice in order, each distinct sound on named pads from C2, a compact GM kit, or the notes as a tuned instrument across the keys, with an optional MIDI pattern in beats at the edit cursor. Choose any slice for any pad or key and what each slice plays. Each slice can stop short of the next cut and has its own fade in and fade out, written to RS5K. One slice can become an instrument track on its own.
- **Similar sounds:** in Browse, with a closeness meter, on kit and jam pads (keeping the instrument, or the jam's tempo and key), and Vary unlocked pads.
- **Favourites and saved searches.** Tempos and keys measured from the audio are marked with ≈.
- **Changes to the project:** every change is one undo step, and nothing half-made is left on failure.

## Next

- **Copy audio into the project.** Today pads and tracks refer to the original
  files, which is what you want while browsing but fragile when a project moves
  or a drive is disconnected. Options to explore:
  - copy the files a project uses into its own media folder on request;
  - collect them when saving or archiving the project;
  - a shared "audio pool" on this machine that SampleLib knows about, so any
    project can rely on a sound staying available.

  The originals stay untouched either way.
- **A map of nearby sounds,** inspired by the XO-style space of samples. Place a
  seed and its neighbours on a 2-D map so a kit can be built by wandering, and
  fill pads by drawing across it.
- **Audition in time:** preview loops at the project's tempo and in sync with the
  transport, and preview a slice pattern before creating it.
- **Slicing extras:**
  - several chosen slices into one instrument, and repeats of a note as
    round robins or velocity layers;
  - cutting where the pitch changes, for legato lines with no new attack;
  - decay and sustain per slice, beyond the fades;
  - a switch to keep a loop's own tuning instead of tuning each note;
  - choke groups for open and closed hats, and per-pad gain;
  - saving a sliced kit to reopen later.
- **Saved kits and jams:** reopen a kit by sample IDs, with offline pads shown
  and relinked when the drive returns.
- **Ratings,** if favourites turn out not to be enough.

## Later

- Windows support: docking, the process launcher and preview. Each needs testing on its own.
- A long-running SampleLib session instead of one process per request, if search latency calls for it.
- Paging past 500 results, multi-select, and recent history.
