# SampleLib for REAPER

A sample browser that lives inside REAPER. Find a sound, hear it, and drop it
into your project, or turn it into a playable instrument, a drum kit or a jam
of loops, without leaving the arrange view.

It is the REAPER front end for [SampleLib](../SampleLib), the catalogue that
knows your sample packs: what each file is, where it lives on this machine, and
what it sounds like. Your original files are never moved, renamed or edited.

The extension is a native REAPER plugin for macOS (Apple Silicon and Intel), tested with REAPER 7.86.

## A quick tour

Open it from the Actions list (**SampleLib: Open sample browser**). It can float
or dock like any REAPER window. There are five pages along the top; ⌘1 to ⌘5 jump
between them.

### Browse: find a sound

Type what you are after: `kick`, `warm pad`, `bass loop`. Words match the start
of words, so `hindustan` finds "Hindustani" and `XRC string` finds
`XRC_Ab_Dilruba_String_01`. Type `@` (or press **@**) to pick from the sounds,
types, keys, tempos and packs in your library, each with a count.

The chips beside the search narrow things down: **Local only** hides samples on
drives that are not connected, **One-shots / Loops** and the sound menu filter
by kind. Select a sample to see its waveform and facts; Space plays it, and
**Auto-play** plays each one as you move through the list.

From there:

- **Insert on track** (Return) puts it on the selected track at the edit cursor,
  or drag the row straight into the arrange view.
- **Build RS5K** makes a track with a sampler playing it. Tonal one-shots play
  across the keyboard from their root note.
- **Add to pad** puts it on a kit or jam pad.
- **Similar** (S) lists the sounds in your library closest to this one, with a
  meter showing how close. The type and sound chips still apply, so you can ask
  for "snares that sound like this kick's snap". Click × on the
  *Like …* chip, or press ⌘F, to go back to searching.
- **Slice** opens a loop on the Slice page.
- **M** (or right-click › **Map the sounds around it**) opens the Map page
  around a sound.
- **F** marks a favourite (★). **Saved ▾** brings back your favourites and any
  search you have saved, chips included.

A tempo or key that SampleLib measured from the audio, rather than read from the
name, is shown faintly with ≈. Treat those as good guesses.

### Instruments: play a multisample

SampleLib groups samples that belong together, such as a flute recorded note by
note or a sampler patch, into instruments. Pick one to see how it would map
across the keyboard, then **Build RS5K track**. A one-shot bank can instead go
onto the Kits pads with **Load into pads**.

### Kits: build a drum kit

Sixteen pads, or every General MIDI drum note grouped into kicks and snares,
hats, toms, cymbals and percussion. Fill them however suits you:

- drag samples from the sidebar or Browse onto pads;
- **Folders** lists the drum folders in your library; load a whole kit, or ask
  for a **Random kit from here**;
- **Random kit** picks a kick, snare, hats and more from one pack, your search
  or that folder. **Reroll** (Shift+R) changes every unlocked pad, R changes one,
  and L locks a pad you want to keep;
- **Similar sound** (S, or right-click a pad) swaps a pad for the next closest
  sound of the same kind. **Random kit ▾ › Vary unlocked pads** does that to the
  whole kit at once, so you can keep a kit's character while trying new sounds.

**Create kit track** makes one track with a sampler per pad inside an FX
container. Choose ▾ for a folder instead: a MIDI track feeding one track per pad,
so every sound gets its own effects and pan.

### Jam: loops that fit together

Set a tempo (or a range) and, if you like, a key, then **Generate**. Sixteen
pads fill with loops that share that tempo and key: drums and percussion, bass,
music, vocals and effects. Lock what you like, reroll the rest, and use
**Similar loop** (S) on a pad to swap in something close that still fits the
tempo and key. The sidebar lists every matching loop and dims the ones that would
not fit. **Create jam track** gives you a track where each pad plays its loop
while the key is held.

### Slice: turn a loop into a kit or an instrument

Pick a loop from the sidebar, or press **Slice** on one in Browse. SampleLib finds
the hits and colours each slice by what it sounds like. A drum loop's slices are
kick, snare, hat, open hat or percussion. A bass, keys or other tonal loop's slices
are named by their note (**D#2**), or **Other** when they have no single clear
pitch, such as chords and noise.

- **Hits** cuts at each hit; raise **Sensitivity** to catch ghost notes.
  **Grid** cuts at even steps of the loop's tempo instead.
- Click a slice to hear it, or use ← → to step through. Drag a line to move a
  cut, double-click to add one, and Alt-click a line (or Delete) to remove one.
- Scroll (or pinch) to zoom around the pointer, right down to single samples;
  scroll sideways, Shift-scroll or drag the bar underneath to move along. Z zooms
  to the selected slice, + and − zoom, 0 shows the whole loop.
- **Every slice** puts each slice on its own pad, in order, so the pattern
  replays the loop exactly. **Notes** puts each note found on its own key and
  plays them as an instrument: each one covers the keys up to halfway to the
  next, repitched, and is tuned to the nearest note (the info line shows how far
  off it was, such as −30¢). A note heard more than once uses its longest take,
  and slices with no clear pitch are left out. **Sounds** puts each distinct
  sound on its own pad from C2, for percussion that General MIDI has no place
  for (tabla, body percussion): the **Fewer sounds / more** slider sets how
  alike slices must be to share a pad. **Kit** keeps one or two of each kind of hit on
  General MIDI notes and plays the rest from those, which gives a compact kit
  you can play by hand. SampleLib picks the cleanest hit of each kind, not the
  loudest, since in a loop the loudest kick usually has a clap on top.
- In Kit, the slice each pad uses carries a filled tag (**36 Kick**) and the
  others show which pad plays them (→ 36). The pads are listed under the
  waveform: click one to hear it and mark every slice it plays, click again for
  the other slices you could use instead.
- To choose for yourself, step through with the arrows and press Return on the
  hit you like: it becomes the sound of the pad it plays. Or right-click any
  slice to put it on any General MIDI note (a shaker on 70, a clap on 39), choose
  which pad plays it in the pattern, leave it out, or put back SampleLib's choice.
  In Notes and Sounds the same menu puts a slice on any key, and in Sounds
  **Give it its own pad** (or P) puts it on the next free note. Right-click a pad
  in the strip (or double-click it) to name it, such as **Dha** or **Na**; the name
  goes on the RS5K and track. **Move to another note** swaps it with any pad there.
  Your choices stay when you move cuts.
- When the detected note is wrong (two notes at once, a drone under a melody),
  set it by ear: **T** plays a reference tone at the slice's note to compare with
  Space, and ↑ ↓ move the note a semitone (Shift: an octave) and play the tone
  again. The right-click menu has **Its note is…** with the notes nearby, every
  octave, **No note**, and **Back to the detected** note. A note set by ear moves
  to its key in Notes and is played as it is, not tuned.
- The selected slice shows its envelope. Drag the tab at its end to stop it short
  without moving the next cut, and the dots at the top to set its fade in and
  fade out (they appear once the slice is wide enough; Z zooms to it).
  Double-click a handle to reset it. The diamond sets a decay: drag it down to the
  level the sound settles at and sideways for how long it takes, to tighten a
  ringing hit. The waveform is drawn through the envelope, previews play it, and
  RS5K gets the stop, attack, release, decay and sustain.
- **Trim the silence after it** (right-click a slice), or after every slice, stops
  each slice just after its sound ends, with a short fade.
- Right-click a pad in the strip for its **Choke group** (an open hat stops when a
  closed hat plays; hats are grouped for you), its **Gain**, and, when several
  slices play it, **its takes as velocity layers**: the softest take on the lowest
  velocities, and the pattern plays each take at its own velocity.
- In Notes, **Tune notes** tunes each note to its key; turn it off to keep the
  loop's own tuning, for a loop that is not at A440. A legato line, where notes
  change with no new attack, is cut where the pitch moves to a new held note.
- Right-click a slice and choose **Make an instrument track from it** to play that
  one slice across the keyboard from its detected note (C4 without one).
- To make one instrument from slices you pick, ⌘-click them (Shift-click, or
  Shift+← →, for a run; ⌘A for all; Esc or a plain click lets them go), then
  right-click one. **By pitch** puts each note on its key, spread across the
  keyboard as in Notes, and repeats of a note become velocity layers, softest
  lowest; every slice needs a note. **One per key** puts them on consecutive keys
  from C2 in loop order, each at its own pitch, for chops to play by hand.
- With **MIDI pattern** on, creating the kit also writes a MIDI item at the edit
  cursor that plays the loop's rhythm on the new pads. It is written in beats,
  so it follows your project's tempo.

**Create kit track** (**Create instrument** in Notes) works as on the Kits page, and **Load into kit pads** puts
the slices on the Kits page to mix with other sounds. Nothing is cut out of the
file: each pad plays its part of the original. **▾ › Save as an SFZ
instrument…** writes the pads as an SFZ file that plays the original loop, with
the fades, decay, tuning, gain, layers and choke groups.

Each loop is kept as you left it: open it again and its cuts, pads, names, notes
and envelopes are back. Right-click a slice › **Start this loop over** to forget
them.

### Map: wander through similar sounds

Choose a sound from the sidebar (or press M on one in Browse). The Map places it
in the middle and the 120 sounds most like it around it, coloured by sound:
the closer two dots are, the more alike they sound.

- Click a dot to hear it; the arrow keys step to the nearest sound that way.
- Double-click a sound (or press Return) to move the map to it, and wander from
  there. **Back** (or Backspace) returns to where you were.
- Draw a line across the sounds you want: up to 16 along it are numbered in
  order, and **Put on kit pads** (P) puts them on the empty kit pads from the
  selected one up, locked so a reroll keeps them.
- Right-click a sound to map around it, put it on the selected pad, insert it on a
  track or make it a favourite.

### Things worth knowing

- Every change to your project is one undo step, and a failure leaves nothing
  half made.
- Similar sounds, measured tempos and keys come from a short analysis of each
  sample. The first time you ask for similar sounds, SampleLib starts measuring
  the rest of your library in the background and the status line shows how far
  it has got. A library of about 5,000 samples takes around a minute.
- Offline samples (on a disconnected drive) still show in searches with Local
  only off, so you know they exist, but cannot be played or used.
- Tracks play your original files unless you choose otherwise in Settings (the
  gear): **New tracks play** copies in the project's folder (a SampleLib folder
  in its media folder; save the project first) or in a shared pool that every
  project can use. Identical audio is copied once. **Copy this project's audio**
  copies what an existing project's samplers and audio items use and points
  them at the copies, in one undo step, including audio you dragged in.
  Originals are never moved or changed, and SampleLib remembers which sample
  each copy came from.

## Keyboard

| Key | Where | Does |
| --- | --- | --- |
| ⌘1 to ⌘6 | anywhere | Browse, Instruments, Kits, Jam, Slice, Map |
| ⌘F or / | anywhere | search |
| Space / Esc | anywhere | preview / stop |
| Return | Browse | insert on the selected track |
| P | Browse | add to a pad |
| M | Browse | map the sounds around it |
| S | Browse, Kits, Jam | similar sounds |
| F | Browse | favourite |
| Arrows | Kits, Jam, Slice | move between pads or slices |
| R / Shift+R | Kits, Jam | reroll a pad / all unlocked pads |
| L | Kits, Jam | lock a pad |
| G | Jam | generate |
| Delete | Kits, Jam, Slice | clear a pad / remove a cut |
| Return | Slice (Kit, Sounds, Notes) | use the selected slice for the pad or key it plays |
| T | Slice | a reference tone at the selected slice's note |
| ↑ ↓ (Shift) | Slice | the slice's note a semitone (an octave) up or down, by ear |
| P | Slice (Sounds) | give the selected slice its own pad |
| Z, +, −, 0 | Slice | zoom to the slice, in, out, whole loop |
| ⌘-click, Shift-click, Shift+← →, ⌘A | Slice | choose several slices for one instrument (Esc lets them go) |
| Arrows | Map | step to the nearest sound that way |
| Return / Backspace | Map | move the map to the selected sound / go back |
| P | Map | put the sounds along the drawn line on kit pads |

## Install

You need REAPER 7, and SampleLib built and set up with your libraries (see its
README). The browser looks for the SampleLib executable at `~/bin/samplib`, then
on REAPER's PATH; choose another in **Settings** (⚙).

To build and install from source, you need Xcode's command line tools and
CMake 3.24 or later. Then run:

```sh
./dev.sh deploy
```

Restart REAPER, open the Actions list, find **SampleLib: Open sample browser**
and run it. Give it a shortcut or toolbar button if you like.

`deploy` installs into `~/Library/Application Support/REAPER/UserPlugins`. Set
`REAPER_USER_PLUGINS_DIR` for another REAPER profile, and `REAPER_ARCH=x86_64`
for an Intel REAPER on Apple Silicon.

If REAPER ever fails to start after an update, quit it and remove
`reaper_samplelib.dylib` from that folder. If only docking misbehaves, press
**Float window** in the browser, or set `dock=0` under `[SampleLibExtension]` in
`reaper-extstate.ini` while REAPER is closed.

## Development

```sh
./dev.sh build     # Release build of the extension
./dev.sh test      # core tests, no REAPER needed
./dev.sh deploy    # build and install
./dev.sh preview [--size 1120x720] [--page slice] [--query "kick"] [--then similar] [--snapshot out.png]
```

The preview app runs the real browser in a plain window with a stand-in host.
Preview plays through JUCE, and track changes are written to stderr after the
same checks. It is the quickest way to work on the interface. `--then` can run
`suggest`, `generate`, `similar`, `slice` or `vary` once the window is up, and
`--snapshot` saves a PNG and quits.

CMake fetches JUCE 8.0.8, nlohmann/json 3.11.3 and pinned REAPER SDK and WDL
revisions on the first build. Point `SAMPLELIB_JUCE_DIR`,
`SAMPLELIB_REAPER_SDK_DIR` or `SAMPLELIB_JSON_INCLUDE` at local checkouts to
avoid the download.

### How it fits together

The extension owns no catalogue logic. Every search, suggestion, slice and
similarity query is a run of the SampleLib command line in the background. The
program and its arguments are passed directly, with no shell, and the extension
reads JSON from stdout and errors from stderr. Only REAPER calls and drawing
happen on REAPER's UI thread. Preview and track creation use REAPER's own APIs,
and instruments are ReaSamplOmatic5000 (RS5K) instances, so no VST or AU is
involved.

| Path | What |
| --- | --- |
| `src/Core.*` | CLI runner, JSON parsing, sample, plan, slice and pattern models, validation |
| `src/Browser.*` | the pages, background worker, layout and interaction |
| `src/SlicePage.*` | the Slice page |
| `src/Widgets.*` | waveform, slice view, pad grid, key map |
| `src/Theme.*` | colours, fonts, look and feel, icons |
| `src/Host.*` | REAPER adapter: preview, inserting audio, RS5K tracks, MIDI patterns, undo |
| `src/Extension_mac.mm` | entry point, action, docking and window management |
| `preview/` | the standalone preview app and its stand-in host |
| `tests/CoreTests.cpp` | core tests |

How RS5K is set up:

- **Pitched samples:** a pitched sample spans up to two octaves either side of its root.
- **Kit pads and slices:** these play at their own pitch on one note, and keep ringing after note-off. A slice sets RS5K's sample start and end offsets, its attack and its release (from the slice's fades).
- **Sliced notes:** each covers the keys halfway to its neighbours, stops on note-off, and is tuned with RS5K's pitch adjust.
- **Jam pads:** these play while the key is held.
- **Choke groups:** RS5K has none, so a small JSFX (`SampleLib/choke`, written to
  REAPER's Effects folder) sits first on the kit's track. A note in a group sends
  note-offs to the others in it and holds back the group's own note-offs, and
  those pads obey note-offs, so they ring to their end unless choked.
- **Velocity layers:** one RS5K per take, each on its velocity range.
- **What is refused:** round robins are reduced to the first variation: RS5K
  cannot alternate between samplers on one note. Overlapping regions, loops and offline files are refused before anything is created.

See [docs/TESTING.md](docs/TESTING.md) for what has been checked in REAPER, and
[docs/ROADMAP.md](docs/ROADMAP.md) for what comes next.
