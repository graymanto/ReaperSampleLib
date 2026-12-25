# ReaperSampleLib 0.1.0

Mac-first native REAPER extension for the separate SampleLib C# CLI. The Apple Silicon build has been tested in REAPER 7.86.

## What it does

- A dark JUCE browser window launched from REAPER's Actions list; attempts native REAPER docking through a SWELL dialog hosting a JUCE NSView. Toggle **Dock / Float**. If a compatible SWELL container cannot be created, it uses a standalone JUCE floating window.
- **Search:** words match prefixes and stems ("hindustan", "strings"), and underscore-separated names match word by word ("XRC string"). Type `@` (or press the @ button) for the catalogue's sounds, types, keys, tempos and packs with counts; `@min` narrows to minor keys, `@bpm` lists tempos, `@key:f` keys starting with F. On Browse a sound or type pick sets its chip; elsewhere it inserts the filter (`key:"F minor"`, `bpm:123.5..124.5`, `pack:"…"`).
- **Browse:** one search field with Local only, One-shot/Loop and sound filter chips. Sortable columns: sound, type, key, root, BPM, length and format; the table hides columns as the panel narrows, and a stacked two-line list is used below 640 px. The preview strip shows the sample's facts and a waveform with a live playhead, plus play/stop, loop, auto-play, volume, Add to pad, Build RS5K and Insert on track. Rows drag into REAPER's arrange view or onto kit pads. Right-click for the same actions and Reveal in Finder.
- **Instruments:** SampleLib's suggestions with mode, folder, availability and confidence. Shows a keyboard mapping preview (from the CLI dry run) and the per-region sample list. Build RS5K track creates the mapped instrument; Load into pads opens a one-shot bank in Kits, optionally placing recognised drums on General MIDI notes.
- **Kits:** a named kit over all 128 notes. Use either 16 pads with bank paging or a General MIDI layout grouped by kicks/snares, hats, toms, cymbals and percussion. The sidebar has three lists. **Samples** shows the search results. **Folders** shows the library's drum folders as a tree, filtered by the search; whole-kit folders are marked KIT and load with Return or double-click. Any folder or pack can be the source for **Random kit from here**. **Unplaced** lists samples a load could not give a note: click to hear one, double-click to put it on the selected pad (selection moves to the next empty pad), drag it onto any pad, or use Fill empty pads. Footer **Random kit** uses the chosen folder, else the search on Samples, else a random pack; Reroll and L lock as before. **Create kit track** has two outputs, chosen with ▾: one track with every RS5K inside one FX container, or a folder holding a MIDI track plus one track per pad. The MIDI track is armed and has MIDI-only sends to the pad tracks, so each sound gets its own FX and pan. Either way it is one undo step.
- **Jam:** sixteen pads on C3–D#4 filled with loops that share a tempo (and a key, or its relative, for tonal loops): rows for drums and percussion, bass, music, then vocals and effects. Roles are where loops go first, not limits: when a role runs out, its pads take loops from the roles with the most to spare, and a filled pad names what it holds. The search, BPM and key boxes are the criteria, and empty means any: a BPM range such as 118-124 picks one tempo inside it, since loops play at their own speed. **Folders** in the sidebar lists the folders holding loops (at the BPM asked for); Jam from this folder makes it the source for every Generate until you clear the "From …" chip. **Loops** lists exactly what matches the boxes and folder; after a Generate, loops that would not fit the pads (another tempo or key) are dimmed, and the header counts how many fit. Double-click a loop to put it on the selected pad, or drag it to any pad. From Browse, **Add to pad ▾** also lists the jam pads, grouped as Empty, Replace (with the loop each holds) and Locked, and warns when the loop is off the jam's tempo. While dragging, the pad under the pointer says Drop here, Replace <name>, Swap, or Locked; a locked jam pad refuses a drop until unlocked, and the sidebar names what a double-click would replace. A hand-placed loop is locked; with the boxes empty, locked loops set the tempo and key the next Generate fills around (the status line says so). R rerolls a pad, Shift+R the unlocked ones, L locks. Create jam track makes one RS5K per loop that plays while the key is held.
- Keyboard: ⌘F or / search, ⌘1–4 pages, Space preview, Esc stop, Return insert, P add to pad; on Kits the arrows select pads and Delete clears.
- No copying, renaming, indexing or editing original samples. The existing SampleLib database, rules and cross-machine path configuration remain authoritative.

The browser does not require a server, .NET embedding, or knowledge of SQLite. It invokes the existing CLI off the UI thread. Native preview, track creation and docking are implemented by REAPER itself. No VST/AU is involved.

## Build on macOS

Prerequisites: REAPER 7 (native architecture), Xcode command line tools, CMake 3.24+, network access for first build, and the working SampleLib CLI. Use the architecture of the actual REAPER process, not necessarily the hardware.

```sh
./dev.sh build   # Build the Release extension
./dev.sh test    # Build and run the standalone core tests
./dev.sh deploy  # Build and install into REAPER's UserPlugins
./dev.sh preview [--size 1120x720] [--page kits] [--snapshot out.png]
                 # Standalone JUCE app hosting the same UI, no REAPER needed
```

The preview app hosts the real `sl::Browser` with a stub host: JUCE audio preview, and insert/build calls logged to stderr after the same plan validation. It takes its settings from REAPER's `SampleLibExtension` section on first run. `--snapshot` renders a 2× PNG after the CLI answers, then quits.

`deploy` defaults to `~/Library/Application Support/REAPER/UserPlugins`. Set `REAPER_USER_PLUGINS_DIR` to another profile's `UserPlugins` directory if needed. Restart REAPER after deploying. For Intel REAPER on Apple Silicon, run `REAPER_ARCH=x86_64 ./dev.sh deploy`.

The scripts require the same native build dependencies as the direct CMake commands below.

```sh
xcode-select --install        # only if not already installed
brew install cmake           # if needed
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

On Intel REAPER substitute `x86_64` for `arm64` (use a separate build directory when switching). CMake fetches JUCE 8.0.8, nlohmann/json 3.11.3, and pinned REAPER SDK/WDL revisions. No dependency code is included in this archive. Respect upstream licenses when redistributing. Local checkouts can be provided via `SAMPLELIB_JUCE_DIR`, `SAMPLELIB_REAPER_SDK_DIR` (root containing sdk/ and WDL/swell/), and `SAMPLELIB_JSON_INCLUDE` (directory containing nlohmann/json.hpp).

1. In REAPER, use **Options > Show REAPER resource path in explorer/finder**.
2. Quit REAPER. Run `./dev.sh deploy` or copy `build/reaper_samplelib.dylib` into the resource directory's `UserPlugins` folder manually.
3. Restart REAPER, open Actions, find **SampleLib: Open sample browser**, then Run. Assign a keyboard shortcut or toolbar action if desired.
4. The browser looks for `~/bin/samplib` by default, then uses REAPER's PATH. To choose a different executable or catalogue home, use **Settings**. Executable paths can be absolute or start with `~/`. GUI-launched REAPER may not inherit your shell PATH. Use an executable apphost or wrapper that accepts argv and writes JSON.
5. Search for a familiar local sample; try Preview and Insert. Try switching between Dock and Float.

Before testing mutations, use a disposable REAPER project. Use the QA checklist in [docs/TESTING.md](docs/TESTING.md). If REAPER fails to open after installation, quit it and remove the dylib. If only docking is problematic, set `dock=0` under the `SampleLibExtension` section of reaper-extstate.ini while REAPER is closed, or use Float inside the browser.

## CLI integration

The adapter was written against the initial SampleLib CLI source. Commands are invoked as individually escaped arguments (no shell):

```sh
samplib --json search --limit 500 --local -- "flute"
samplib --json discover --limit 500 --local -- "flute"
samplib --json instrument build --candidate CANDIDATE_ID --dry-run
```

An optional global `--home /path/to/catalogue` is added before the command. Results are parsed from stdout and errors from stderr. The extension never opens or modifies the index itself. The query syntax and applicable metadata filters are owned by the CLI; no separate competing search implementation. Results are limited to 500; improve pagination on both sides later. Offline results remain visible when Local only is disabled, but they cannot be played/inserted.

## RS5K mapping policy

In **Browse**, right-click a local sample and choose **Assign to pad**, or select the sample and use the **Assign to pad** button. The menu shows each MIDI note and its current assignment. In **Kits**, select a pad to audition, clear, or move it. Moving to an occupied pad swaps the two samples. **Create kit** builds an RS5K track from the assigned pads.

The **General MIDI** switch in **Instruments** and **Kits** shows the standard drum names on notes 35–81. The compact layout covers notes 36–51. Switching layouts preserves existing assignments.

In **Instruments**, SampleLib's `kit` candidates appear as **One-shot bank**. These are unpitched one-shots grouped by library folder. Choose **Load kit into pads** to open a bank in **Kits**, or **Replace pads** to replace an existing draft. With General MIDI enabled, the extension suggests drum positions from sample names and SampleLib's instrument metadata. Unknown sounds and extra samples for an occupied GM note appear under **Assign unplaced**. Select a pad to assign one manually. With General MIDI off, loading uses the CLI's sequential mapping.

A single sample with a known root is spread across a limited range (up to 24 semitones in either direction); a single unknown-root sample can be triggered at MIDI 60 without pitch shifting. Instrument candidates use dry-run WAV mappings rather than converting patch files. A kit uses explicit note assignments with no pitch shift. Each region becomes a native RS5K FX on a new track, inside one undo block, and errors roll back the new track. The track is armed with input monitoring enabled for all MIDI inputs and channels. Its FX windows stay closed.

This is intentionally a quick sketch instrument, not a replacement for SFZ or MSoundFactory. Round-robin, loops and overlapping layers are rejected. Simple disjoint velocity regions are supported. The REAPER 7.86 test covers pitch, note and velocity boundaries, MIDI pass-through, and note-off behavior. No audition tempo-sync, automatic drum classification, similarity, sample export, or saved kits yet.

## Source layout

- `src/Core.*`: process runner and CLI JSON adapter, sample/region/kit models and mapping validation.
- `src/Browser.*`: the three pages, background CLI worker, layout and interaction.
- `src/Theme.*`: palette, fonts, look-and-feel, icons.
- `src/Widgets.*`: waveform, pad grid, key map, unplaced tray and list model helpers.
- `preview/`: standalone preview app and stub host.
- `src/Host.*`: thin REAPER API adapter and native preview/instrument actions.
- `src/ReaperApi.h`: selected API imports.
- `src/Extension_mac.mm`: entry point, REAPER action registration, Mac SWELL/JUCE window management.
- `tests/CoreTests.cpp`: independent CLI, JSON and mapping tests.
- `docs/ROADMAP.md`: staged development; `docs/TESTING.md`: first Mac host checks.

## Verification performed

The arm64 extension builds and links on macOS, and the standalone core tests pass. An isolated REAPER 7.86 instance exercised native floating and docked windows, search and discovery through the separate SampleLib CLI, and creation and offline rendering of RS5K tracks. See [the macOS test record](docs/TESTING.md) for the cases exercised and the remaining manual checks.

References: [REAPER SDK](https://github.com/justinfrankel/reaper-sdk), [WDL](https://github.com/justinfrankel/WDL), [REAPER API](https://www.reaper.fm/sdk/reascript/reascripthelp.html), [ReaEffects guide](https://www.reaper.fm/userguide/REAPEREffectsGuide2021.pdf), [JUCE](https://github.com/juce-framework/JUCE).
