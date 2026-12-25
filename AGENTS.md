# Codex handoff

The user is an experienced developer. Keep this a lightweight native extension, not a VST and not a new application framework. The first target is macOS; validate docking in REAPER before expanding platform coverage. Use a separate SampleLib CLI checkout and executable; do not duplicate the index, schema, discovery, classification or conversion logic. Avoid unnecessary abstractions, DI, services and dependency additions.

## First tasks
1. Build on the user's Mac matching REAPER architecture; resolve Objective-C++/SWELL/JUCE linking issues if present. Confirm the plugin loads and action is registered.
2. Test floating mode first if docking crashes; validate SWELL's native NSView lifecycle, close/reopen/resize/undock, and keyboard focus. Don't directly hand an arbitrary JUCE peer to DockWindowAddEx.
3. Point Settings at the actual SampleLib CLI. Check JSON contracts against the current CLI (it is being developed separately).
4. Use the REAPER checklist; inspect the actual RS5K parameter names, MODE values, pitch formatting, velocity range and MIDI pass-through. Report unsupported plans rather than silently inventing mappings. Test undo/rollback.
5. Iterate UI on the Mac: dark restrained design, fast browse, keyboard access, readable metadata columns and waveform, no redundant chrome. 
6. Only then move to similarity, intelligent kit generation and other roadmap items.

## Constraints
- The CLI is the source of truth, JSON stdout / stderr errors, launch program and argv without shell interpolation.
- Keep scanning and heavy analysis outside REAPER. All REAPER calls and JUCE widget changes on host UI thread; background worker for CLI. No long work on the audio thread.
- Preserve the user's original WAV files and logical offline catalogue. No automatic copy or rename.
- Native track changes should be undoable, and fail cleanly with no half-created track.
- Build and test core without REAPER; host integration needs actual REAPER.
- Don't claim macOS runtime verification until it is observed.
