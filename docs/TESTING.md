# Testing in REAPER

## Slicing, similar sounds and patterns (REAPER 7.86, arm64, December 2026)

Tested in a disposable project against the real catalogue, with SampleLib at its working tree after `9c03ff1`:

- A ReaScript probe listed RS5K's parameters. 13 and 14 are **Sample start offset** and **Sample end offset**, as fractions 0–1 of the sample's length. `CreateNewMIDIItemInProj` and the `MIDI_*` note functions are available.
- **Slicing "HL USH2 TOP LOOP 125 023" (Every slice, folder export):** 36 hats gave a folder, a MIDI track and 36 pad tracks. Slice 2 had start 0.03101 and end 0.06226, matching 0.240 s and 0.482 s of 7.742 s. The MIDI item at the edit cursor held 36 notes named "… kit pattern", on the beats SampleLib reported (0, 0.50, 1.004, …). Edit › Undo removed every track and the item in one step.
- **Slicing "STCR2 90DH 124 Drum Loop 01 Connect Full" (Kit, one-track export):** one track held an FX container with six RS5Ks named by slice and kind ("16 Kick · …"), on GM notes 35, 36, 37, 38, 40 and 42, each with its own offsets. The 34-note pattern played only those six notes.
- **Similar in Browse:** this was checked in the preview app against the real catalogue. "HE Kick 01 E" listed 100 one-shots, kicks first, from 84% down. Vary on a random kit kept each pad's instrument.
- **Not yet checked by ear in REAPER:** slice audition stopping at the slice's end, and the favourite and saved-search menus.

## Slices chosen by hand (not yet run in REAPER)

Tested without REAPER: by pitch (key ranges as in Notes, a repeated note as velocity layers with
the softer take lower, each take tuned, the tuning switch, refused when a slice has no note) and
one per key (consecutive keys in loop order, untuned, refused past key 127), in the core tests.
Chosen slices were rendered in the preview app.

To check in REAPER: ⌘-click and Shift-click choose slices (a plain click lets them go, new cuts
clear them); right-click › by pitch makes one track whose soft and hard hits on a repeated note
play different takes; one per key plays the chops from C2 up.

## Copies, slicing extras and the Map (not yet run in REAPER)

Tested without REAPER: SampleLib's `copy` and `origin` (copied, reused when the audio is the
same, a renamed copy beside another file of the same name, inside, missing, the pool's library
layout, a copy of a copy still knowing its sample), `map` (seed at the centre, the other kick
nearer than the hat, everything within -1..1) and slice tails and pitch cuts (smoke tests); and
in the core tests: copy replies and plans relinked to them, choke groups suggested for hats and
carried with pads, gain, velocity layers (regions per take and the pattern's velocities), decay
and sustain in dB, trimming silence, the tuning switch, saving and reopening a slicing, the SFZ
text, the choke JSFX text, map replies and picking along a drawn line. The Map page and a kit's
pad strip were rendered in the preview app.

Pitch cuts on real loops: one extra cut on "STCR2 90DH 124 Bass Loop 01" and one on a Carnatic
vocal; none on harmonium, santoor, sitar or bowed loops. Synthetic legato tones are cut by the
hit detector already, so no synthetic test isolates the pitch cut.

To check in REAPER:
- Settings › New tracks play › copies in the project's folder: with an unsaved project the
  status asks to save; saved, a kit's pads play files in `<media folder>/SampleLib`.
- Copy this project's audio: RS5K instances (inside FX containers too) and audio items now play
  the copies; their sample offsets, fades and pitch are unchanged; one Undo restores the originals.
- Choke: a kit with closed and open hats gets the `SampleLib/choke` JSFX first in the chain; the
  open hat rings past its note-off and stops when the closed hat plays. Folder export: the JSFX is
  on the MIDI track.
- Gain, decay and sustain reach RS5K's Volume, Decay and Sustain (whether RS5K applies decay when
  note-offs are ignored is not known yet).
- Velocity layers: soft and hard hits play different takes; the pattern's velocities differ.
- A sliced loop reopens as left after closing and reopening the window, and after a REAPER restart.
- SFZ: the saved file loads in an SFZ player (sforzando) and plays the same slices.
- Map: drawing across sounds numbers them; Put on kit pads fills empty pads from the selected one.

## Notes by ear, reference tones and the Sounds layout (not yet run in REAPER)

On "XRC 140 D Santoor Gtr 1" every slice YIN measured had been D2: a D4 drone and an F#4
melody repeat together at D2's period. With the spectrum check the slices read D4, F#4, E5
and A4, matching their strongest partials; a smoke test (a louder F#4 over a D4 drone) fails
with YIN alone and passes now. Bass loops are unchanged. Sounds on "XRC 125 Tabla Perc 1"
gave 9 pads from C2, rendered in the preview app with the slider and pad names. Core tests
cover setting, clearing and restoring a note by ear (and moving keys in Notes), notes kept
across re-slicing, named pads that move and swap, a free note for a new pad, and the
reference tone file. Still to check in REAPER: T, ↑ ↓ and the tone playing through the
preview, the note menu, naming a pad in the dialog, and pad names on RS5K and tracks.

## Tonal slicing, the Notes layout and slice envelopes (not yet run in REAPER)

SampleLib's smoke tests slice a synthetic melody (A3 C4 E4 A3) to pitches 57, 60, 64 and 57,
and check the notes layout and that a drum loop stays drums. On the real catalogue the
"Oddy Bass D#min" loop came out as D#2, F#2, G2 and G#2 notes; chord loops (brass stabs,
harmonium) have no clear pitch per slice and are still tonal through their catalogued sound.
Core tests cover stopping a slice short, fades kept within the slice and carried across
re-slicing, key ranges split halfway between notes, per-note tuning, and one slice as an
instrument. The preview app rendered the Notes layout with note names, the note strip and
the envelope handles. Still to check in REAPER:

- dragging the stop tab and fade dots, and hearing the fades in the preview;
- that RS5K's **Release** shapes the end of a slice that plays to its sample end
  offset with note-offs ignored (kit pads). RS5K may apply Release only on note-off;
  if so the slice still stops at its end offset with RS5K's own short fade;
- **Attack**, **Release** and **Pitch adjust** being set by their displayed values (ms and
  semitones), and a Notes instrument playing in tune across its key ranges;
- Make an instrument track from a slice.

## Choosing kit slices, zoom and preview fades (not yet run in REAPER)

Core tests cover assigning a slice to a pad, moving and removing pads, leaving slices out of
the pattern, and keeping choices when the loop is sliced again. The preview app rendered the
pad tags, the pad strip and zoom down to single samples. Still to check in REAPER: the right-click
menus, Return, the pad strip's alternatives menu, and that a slice preview now fades out instead
of clicking.

## First host test (REAPER 7.86, arm64)

Tested an arm64 Release build with REAPER 7.86 arm64 and the separate SampleLib checkout at `089a5ed`. Host tests used an alternate REAPER resource directory, a disposable catalogue, and generated WAVs.

- The extension loaded and registered **SampleLib: Open sample browser**. In-host instrumentation exercised the SWELL floating window, close/reopen, resize, docking into the main window and a floating docker, and returning to floating mode. It checked JUCE search focus in floating and docked states and browser dimensions after native resize events.
- Search, discovery and candidate dry-run returned the expected JSON. Browse showed three local samples and exposed a fourth, offline sample with Local only disabled. The offline sample could not be auditioned or inserted. Instruments built all three candidate regions. An empty search returned `[]`, and an invalid candidate returned a nonzero exit code with stderr. Native preview reported a successful start and stop. Audio insertion succeeded on a selected track and created a track when none was selected.
- ReaSamplOmatic5000 exposed **Minimum velocity**, **Maximum velocity**, **Obey note-offs**, and **Filter played notes**. In MODE 0, RS5K interpolates pitch across the inclusive note count. For MIDI 36–84 rooted at 60, the endpoints are −24 and +25 semitones. A render measured the original pitch at 60, the expected octaves at 48 and 72, the expected pitch at both boundaries, and silence at 35 and 85.
- An offline render verified a velocity split at 63/64, including the endpoints 1 and 127, and MIDI delivery to a downstream RS5K instance. A three-pad kit triggered at 36–38 at the samples’ original pitches, preserved tails after note-off, and stayed silent on adjacent notes. The pitched region stopped on note-off.
- Native Undo removed an entire three-region candidate track. A pitch-range failure after the first region had been added removed the partial track, and an overlapping plan was rejected before track creation.
- A new three-region instrument had its FX chain and all three floating FX windows closed. An existing track's floating FX window stayed open. The instrument track was armed and monitored on all MIDI inputs and channels, and a note from REAPER's virtual MIDI input produced audio.
- A two-sample kit discovered by SampleLib loaded into pads 36 and 37. The browser showed labels such as `36 - Kick` and `38 - Empty`. Create kit built two RS5K instances on the expected notes, and Replace pads restored the discovered assignments after clearing one pad.
- A five-sample one-shot bank placed kick, snare and open hi-hat on GM notes 36, 38 and 46. A second kick and an unknown texture stayed unplaced. The pad menus assigned a sample to a chosen note, moved a snare from 38 to 37, and placed the texture manually on 56. Creating a track after disabling GM labels preserved note 56.

## Manual checklist

Use an empty project with a small local sample library and a few catalogued offline files. Keep the project's originals intact.

- [x] Build native dylib; verify architecture with `file build/reaper_samplelib.dylib`.
- [ ] Install and restart REAPER; action appears once. Open, close, reopen, dock, float, move docker, resize, restart REAPER. Check keyboard focus in search, no stuck keys, no audio after closing. Test both main window and floating docker.
- [ ] If SWELL unavailable, check floating JUCE fallback. If docking itself is unstable, disable it while debugging. Avoid restarting a crash loop: remove extension from UserPlugins.
- [ ] Configure full CLI executable path including spaces and optional home. Search known terms; compare to direct CLI output. Rapidly type and verify latest results only. Check no-match, CLI not found, process timeout and malformed JSON status.
- [ ] Browse offline results with Local only off; ensure offline playback/insert is blocked. Toggle on. Check sorting, waveform, play/stop, double click, auto and loop; volume and transport interactions. Verify host preview routing.
- [ ] Insert sample on selected track, and with no tracks selected. Drag sample into arrange; ensure copy only, not moving original. Check paths with spaces and Unicode.
- [ ] Build pitched single sample: verify root note plays original pitch and +/- octave is correct. Inspect MODE and pitch ranges. Confirm unpitched single only triggers its assigned note, and that note-offs behave as intended.
- [ ] Discover a simple multi-sample candidate; compare each RS5K region against CLI plan. Verify note boundaries, velocity splits, no missing or wrong notes, check MIDI consumption. Confirm native undo removes the whole new track. If mapping fails verify no half-created track remains.
- [ ] Build 3–4 pad kit; verify exact pitches 36–51, correct sounds, natural pitch and tails. Clear/change a pad and build again. Verify all pads trigger, no cross-trigger. Undo.
- [ ] Test unsupported overlapping / looping / round-robin plans and missing files. Error should be visible, no partial project mutation.
- [ ] Close while CLI command running, restart, check clean shutdown and no orphan CLI process, test open/close during audio playback.
- [ ] Test dock dimensions and Retina scaling; adjust UI min sizes and keyboard workflow accordingly.

## Standalone tests

```sh
cmake -S . -B build-core -DSAMPLELIB_BUILD_EXTENSION=OFF
cmake --build build-core --parallel
ctest --test-dir build-core --output-on-failure
```

Tests exercise the original CLI-shaped JSON fixtures, plan validation, kit mapping, argv construction and POSIX subprocess execution/cancellation/timeout. They do not simulate audio, Cocoa, SWELL or REAPER.
