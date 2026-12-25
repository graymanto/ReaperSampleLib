# First host test: macOS

## macOS test record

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
