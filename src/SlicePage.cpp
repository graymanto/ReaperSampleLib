#include "SlicePage.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>

namespace sl {
using namespace ui;
using namespace ui::colour;
namespace {
std::string ss(const juce::String& s) { return s.toStdString(); }
juce::String kindLabel(const std::string& kind) {
    if (kind == "open hat") return "Open hat";
    if (kind == "percussion") return "Perc";
    if (kind == "note") return "Note";
    return kind.empty() ? juce::String() : text(kind).substring(0, 1).toUpperCase() + text(kind).substring(1);
}
juce::Colour kindColour(const std::string& kind) { return soundColour(kind == "open hat" ? "hat" : kind); }
// Short names for the General MIDI drum notes a sliced kit is likely to use.
juce::String shortDrum(int note) {
    switch (note) {
        case 35: case 36: return "Kick";
        case 37: return "Stick";
        case 38: case 40: return "Snare";
        case 39: return "Clap";
        case 42: return "Hat";
        case 44: return "Pedal hat";
        case 46: return "Open hat";
        case 41: case 43: case 45: case 47: case 48: case 50: return "Tom";
        case 49: case 57: return "Crash";
        case 51: case 59: return "Ride";
        default: return text(gmDrumName(note));
    }
}
juce::String number(double v, int places) {
    return std::abs(v - std::round(v)) < .005 ? juce::String((int)std::round(v)) : juce::String(v, places);
}
juce::String ms(double seconds) {
    return (seconds < .01 ? juce::String(seconds * 1000, 1) : juce::String(juce::roundToInt(seconds * 1000))) + " ms";
}
}
juce::String SlicePage::whatOf(const Slicing::Slice& s) const {
    return s.kind == "note" && s.pitch ? noteName(*s.pitch) : kindLabel(s.kind);
}
juce::Colour SlicePage::colourOf(const Slicing::Slice& s) const {
    // A tonal loop's notes take its sound's colour; what has no clear pitch stays grey.
    if (s.kind == "note") {
        const auto c = soundColour(source ? source->instrument : "");
        return c == faint ? accent : c;
    }
    if (s.kind == "other") return muted;
    return kindColour(s.kind);
}

SlicePage::SlicePage(Host& h, juce::AudioFormatManager& f, juce::AudioThumbnailCache& cache) : host(h), formats(f), view(f, cache) {
    addAndMakeVisible(view);
    view.onSelect = [this](int i) { play(i);repaint(); };
    view.onMenu = [this](int i) { showSliceMenu(i); };
    view.onChosen = [this](const std::set<int>&) { chosenChanged(); };
    view.onCutsChanged = [this](std::vector<double> cuts) {
        manualCuts = std::move(cuts);
        request(manualCuts);
    };
    view.onShape = [this](int i, double stop, double attack, double fade, double decay, double sustain) {
        edit([&](Slicing& s) { shapeSlice(s, i, stop, attack, fade);envelopeSlice(s, i, decay, sustain); });
        play(i);
    };
    setStyle(tuneToggle, "chip");
    tuneToggle.setClickingTogglesState(true);
    tuneToggle.setToggleState(host.setting("sliceTune") != "0", juce::dontSendNotification);
    tuneToggle.setTooltip("On: each note is tuned to its key. Off: the notes keep the loop's own tuning, for a loop that is not at A440");
    tuneToggle.onClick = [this] {
        host.setting("sliceTune", tuneToggle.getToggleState() ? "1" : "0");
        edit([&](Slicing& s) { s.tuned = tuneToggle.getToggleState(); });
    };
    addChildComponent(tuneToggle);
    for (auto* b : {&hitsMode, &gridMode}) {setStyle(*b, "tab");b->setRadioGroupId(31);addAndMakeVisible(*b);}
    for (auto* b : {&everyLayout, &soundsLayout, &notesLayout, &kitLayout}) {setStyle(*b, "tab");b->setRadioGroupId(32);addAndMakeVisible(*b);}
    for (auto* b : {&hitsMode, &gridMode, &everyLayout, &soundsLayout, &notesLayout, &kitLayout}) b->setClickingTogglesState(true);
    const bool grid = host.setting("sliceMode") == "grid";
    const auto layout = host.setting("sliceLayout");
    (grid ? gridMode : hitsMode).setToggleState(true, juce::dontSendNotification);
    (layout == "kit" ? kitLayout : layout == "notes" ? notesLayout : layout == "sounds" ? soundsLayout : everyLayout)
        .setToggleState(true, juce::dontSendNotification);
    hitsMode.setTooltip("Cut at each hit the loop's audio shows");
    gridMode.setTooltip("Cut at even steps of the loop's tempo");
    everyLayout.setTooltip("Every slice on its own pad, in order: the pattern replays the loop exactly");
    notesLayout.setTooltip("Each note found on its own key, played as an instrument across the keyboard; the pattern plays the melody");
    kitLayout.setTooltip("One or two of each kind of hit on General MIDI drum notes; the pattern plays the loop with them");
    auto modeChanged = [this](const char* mode) { host.setting("sliceMode", mode);manualCuts.clear();updateControls();request(); };
    hitsMode.onClick = [modeChanged] { modeChanged("hits"); };
    gridMode.onClick = [modeChanged] { modeChanged("grid"); };
    everyLayout.onClick = [this] { host.setting("sliceLayout", "order");request(manualCuts); };
    kitLayout.onClick = [this] { host.setting("sliceLayout", "kit");request(manualCuts); };
    notesLayout.onClick = [this] { host.setting("sliceLayout", "notes");request(manualCuts); };
    soundsLayout.onClick = [this] { host.setting("sliceLayout", "sounds");request(manualCuts); };
    soundsLayout.setTooltip("Each distinct sound on its own pad from C2, for percussion General MIDI has no place for; name and move the pads");
    addChildComponent(distinct);
    distinct.setRange(0.0, 1.0, .05);
    distinct.setSliderStyle(juce::Slider::LinearHorizontal);
    distinct.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    distinct.setValue(host.setting("sliceDistinct").empty() ? .5 : juce::String(host.setting("sliceDistinct")).getDoubleValue(),
                      juce::dontSendNotification);
    distinct.setTooltip("Right for more sounds (slices must sound more alike to share a pad), left for fewer");
    distinct.onValueChange = [this] {
        host.setting("sliceDistinct", ss(juce::String(distinct.getValue(), 2)));
        startTimer(350);
    };

    addAndMakeVisible(sensitivity);
    sensitivity.setRange(0.0, 1.0, .05);
    sensitivity.setSliderStyle(juce::Slider::LinearHorizontal);
    sensitivity.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    sensitivity.setValue(host.setting("sliceSensitivity").empty() ? .5 : juce::String(host.setting("sliceSensitivity")).getDoubleValue(),
                         juce::dontSendNotification);
    sensitivity.setTooltip("Higher finds quieter hits, such as ghost notes");
    sensitivity.onValueChange = [this] {
        host.setting("sliceSensitivity", ss(juce::String(sensitivity.getValue(), 2)));
        manualCuts.clear();
        startTimer(350);
    };
    addAndMakeVisible(division);
    for (auto [label, id] : {std::pair{"1/4 notes", 4}, {"1/8 notes", 8}, {"1/16 notes", 16}, {"1/32 notes", 32}}) division.addItem(label, id);
    const int saved = juce::String(host.setting("sliceDivision")).getIntValue();
    division.setSelectedId(saved > 0 ? saved : 16, juce::dontSendNotification);
    division.setTooltip("Cut at every note of this length, at the loop's tempo");
    division.onChange = [this] { host.setting("sliceDivision", std::to_string(division.getSelectedId()));manualCuts.clear();request(); };

    setStyle(patternToggle, "chip");
    patternToggle.setClickingTogglesState(true);
    patternToggle.setToggleState(host.setting("slicePattern") != "0", juce::dontSendNotification);
    patternToggle.setTooltip("Also write a MIDI item at the edit cursor that plays the loop's rhythm with the pads");
    patternToggle.onClick = [this] { host.setting("slicePattern", patternToggle.getToggleState() ? "1" : "0");repaint(); };
    loadPadsButton.setTooltip("Put the pads on the Kits page, to mix them with other sounds");
    loadPadsButton.onClick = [this] { loadPads(); };
    setStyle(createButton, "primary");setStyle(exportButton, "primary");
    createButton.setConnectedEdges(juce::Button::ConnectedOnRight);
    exportButton.setConnectedEdges(juce::Button::ConnectedOnLeft);
    exportButton.setButtonText("\xe2\x96\xbe"_u);
    exportButton.setTooltip("One track, or a folder with a track per pad");
    exportButton.onClick = [this] { showExportMenu(); };
    createButton.onClick = [this] { create(); };
    for (auto* b : {&patternToggle, &loadPadsButton, &createButton, &exportButton}) addAndMakeVisible(*b);
    updateControls();
}

void SlicePage::setLoop(const Sample& s) {
    if (source && source->id == s.id && (slicing || waiting)) return;
    source = s;slicing.reset();manualCuts.clear();problem.clear();remembered.clear();focusedPad = -1;
    view.setFile(s.file, s.duration.value_or(0), "");
    view.setParts({});
    if (!restore()) request();
}
std::string SlicePage::savedPath(const std::string& id) {
    // Catalogue IDs are hex; anything else (a file sliced directly) is kept by a hash of its ID.
    const bool hex = !id.empty() && std::all_of(id.begin(), id.end(), [](char c) { return std::isxdigit((unsigned char)c); });
    const auto name = hex ? id : ss(juce::String::toHexString(juce::String(id).hashCode64()));
    return (std::filesystem::path(host.dataFolder()) / "Slices" / (name + ".json")).string();
}
void SlicePage::save() {
    if (!slicing || slicing->id.empty()) return;
    slicing->cuts = manualCuts;
    const auto path = std::filesystem::path(savedPath(slicing->id));
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    const auto temporary = path.string() + ".part";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out << saveSlicing(*slicing);
        if (!out) return;
    }
    std::filesystem::rename(temporary, path, ec);
}
bool SlicePage::restore() {
    if (!source) return false;
    std::ifstream in(savedPath(source->id), std::ios::binary);
    if (!in) return false;
    try {
        std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        auto s = loadSlicing(raw);
        if (s.id != source->id) return false;
        s.file = source->file;  // where the loop is now
        manualCuts = s.cuts;
        // The controls as they were left.
        (s.mode == "grid" ? gridMode : hitsMode).setToggleState(true, juce::dontSendNotification);
        (s.layout == "kit" ? kitLayout : s.layout == "notes" ? notesLayout : s.layout == "sounds" ? soundsLayout : everyLayout)
            .setToggleState(true, juce::dontSendNotification);
        tuneToggle.setToggleState(s.tuned, juce::dontSendNotification);
        slicing = std::move(s);
        remembered[slicing->layout] = *slicing;
        view.setFile(slicing->file, slicing->duration, "");
        updateView();
        view.setSelected(0);
        updateControls();repaint();
        if (onStatus) onStatus("Reopened " + text(slicing->name) + " as you left it  \xc2\xb7  right-click a slice to start over"_u, false);
        return true;
    } catch (const std::exception&) {
        return false;  // an unreadable save is sliced afresh
    }
}
void SlicePage::startOver() {
    if (!source) return;
    std::error_code ec;
    std::filesystem::remove(savedPath(source->id), ec);
    slicing.reset();manualCuts.clear();remembered.clear();focusedPad = -1;
    request();
}
void SlicePage::trim(int index) {
    if (!slicing) return;
    int changed = 0;
    edit([&](Slicing& s) { changed = trimSilence(s, index); });
    if (onStatus)
        onStatus(changed == 0 ? juce::String("No silence to trim") : "Trimmed the silence after " + juce::String(changed) + (changed == 1 ? " slice" : " slices"), false);
    if (index >= 0) play(index);
}
void SlicePage::saveSfz() {
    if (!slicing || !source) return;
    // The loop's sample rate, for offsets in samples.
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(juce::File(text(slicing->file))));
    if (!reader) {if (onStatus) onStatus("Cannot read the loop to find its sample rate", true);return;}
    const double rate = reader->sampleRate;
    const auto start = juce::File(text(slicing->file)).getSiblingFile(kitName() + ".sfz");
    chooser = std::make_unique<juce::FileChooser>("Save the pads as an SFZ instrument", start, "*.sfz");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe = juce::Component::SafePointer<SlicePage>(this), rate](const juce::FileChooser& c) {
            if (!safe || !safe->slicing) return;
            const auto file = c.getResult();
            if (file == juce::File()) return;
            try {
                const auto sfz = sliceSfz(*safe->slicing, rate, ss(file.getParentDirectory().getFullPathName()));
                if (!file.replaceWithText(text(sfz)))
                    throw std::runtime_error("Cannot write " + ss(file.getFullPathName()));
                if (safe->onStatus) safe->onStatus("Saved " + file.getFileName() + ": it plays the original loop, which stays where it is", false);
            } catch (const std::exception& e) {
                if (safe->onStatus) safe->onStatus(text(e.what()), true);
            }
        });
}
void SlicePage::timerCallback() { stopTimer();request(); }
void SlicePage::request(std::vector<double> cuts) {
    if (!source || !onRequest) return;
    if (source->file.empty()) {problem = "This loop is not on this machine";repaint();return;}
    std::vector<std::string> args{"slice", source->id, "--mode", gridMode.getToggleState() ? "grid" : "transients",
                                  "--layout", kitLayout.getToggleState() ? "kit" : notesLayout.getToggleState() ? "notes"
                                              : soundsLayout.getToggleState() ? "sounds" : "order",
                                  "--distinct", ss(juce::String(distinct.getValue(), 2)),
                                  "--sensitivity", ss(juce::String(sensitivity.getValue(), 2)),
                                  "--division", std::to_string(division.getSelectedId())};
    if (!cuts.empty()) {
        juce::StringArray at;
        for (double c : cuts) at.add(juce::String(c, 4));
        args.push_back("--at");args.push_back(ss(at.joinIntoString(",")));
    }
    waiting = true;problem.clear();
    view.setBusy(true);
    onRequest(std::move(args));
    updateControls();repaint();
}
void SlicePage::setSlicing(Slicing s) {
    if (!source || s.id != source->id) return;
    waiting = false;problem.clear();
    const int keep = view.getSelected();
    // Choices made by hand stay with the slices that still start where they did: pads per layout,
    // stops and fades whatever the layout.
    // Notes set by ear first, as they can move a slice to another key.
    if (slicing) carryShapes(s, *slicing);
    if (auto old = remembered.find(s.layout); old != remembered.end()) carryEdits(s, old->second);
    slicing = std::move(s);
    slicing->tuned = tuneToggle.getToggleState();
    remembered[slicing->layout] = *slicing;
    save();
    view.setFile(slicing->file, slicing->duration, "");
    view.setBusy(false);
    updateView();
    view.setSelected(std::clamp(keep, 0, (int)slicing->slices.size() - 1));
    updateControls();repaint();
}
void SlicePage::sliceFailed(const juce::String& message) {
    waiting = false;problem = message;
    view.setBusy(false);
    updateControls();repaint();
}
juce::String SlicePage::padName(int note) const {
    if (slicing)
        if (auto named = slicing->names.find(note); named != slicing->names.end())
            return (kitLayoutShown() ? juce::String(note) : noteName(note)) + " " + text(named->second);
    if (kitLayoutShown()) return juce::String(note) + " " + shortDrum(note);
    if (soundsLayoutShown() && slicing)
        for (auto& s : slicing->slices)
            if (s.note == note) return noteName(note) + " " + whatOf(s);
    return noteName(note);
}
void SlicePage::updateView() {
    std::vector<SliceView::Part> parts;
    if (slicing) {
        bool focusFound = false;
        for (auto& s : slicing->slices) focusFound |= s.note == focusedPad;
        if (!focusFound) focusedPad = -1;
        for (auto& s : slicing->slices) {
            const bool silent = !s.note && s.plays < 0;
            const juce::String pad = s.note ? padName(*s.note)
                                   : silent ? juce::String()
                                   : "\xe2\x86\x92 "_u + (kitLayoutShown() ? juce::String(s.plays) : noteName(s.plays));
            parts.push_back({s.start, s.end, juce::String(s.index + 1) + " " + whatOf(s), pad, colourOf(s),
                             s.note.has_value(), silent, focusedPad >= 0 && s.plays == focusedPad, s.stop, s.attack, s.fade, s.decay, s.sustain});
        }
    }
    view.setParts(std::move(parts));
}
void SlicePage::edit(const std::function<void(Slicing&)>& change) {
    if (!slicing) return;
    try {
        change(*slicing);
    } catch (const std::exception& e) {
        if (onStatus) onStatus(text(e.what()), true);
        return;
    }
    remembered[slicing->layout] = *slicing;
    save();
    updateView();repaint();
}
void SlicePage::focusPad(int note) {
    if (!slicing) return;
    focusedPad = note;
    for (auto& s : slicing->slices)
        if (s.note == note) {view.setSelected(s.index);view.reveal(s.index);play(s.index);}
    updateView();repaint();
}
void SlicePage::showSliceMenu(int index) {
    if (!slicing || index < 0 || index >= (int)slicing->slices.size()) return;
    const auto slice = slicing->slices[(size_t)index];
    const bool kit = kitLayoutShown();
    juce::PopupMenu menu;
    menu.addSectionHeader("Slice " + juce::String(index + 1) + "  \xc2\xb7  "_u + whatOf(slice) + "  \xc2\xb7  "_u + ms(slice.stop - slice.start));
    // Several slices chosen with ⌘-click: one instrument from them.
    if (const auto& chosen = view.getChosen(); chosen.size() >= 2) {
        std::set<int> notes;
        int unpitched = -1, takes = 0;
        for (int i : chosen) {
            const auto& s = slicing->slices[(size_t)i];
            if (s.pitch) {notes.insert(*s.pitch);++takes;} else if (unpitched < 0) unpitched = i;
        }
        const juce::String n(chosen.size());
        menu.addSectionHeader(n + " chosen slices");
        menu.addItem("Make an instrument from them by pitch" + (unpitched >= 0 ? "  (slice " + juce::String(unpitched + 1) + " has no note)"
                         : "  (" + juce::String((int)notes.size()) + (notes.size() == 1 ? " note" : " notes")
                           + (takes > (int)notes.size() ? juce::String(", repeats as velocity layers") : juce::String()) + ")"),
                     unpitched < 0, false, [this] { makeChosen(true); });
        menu.addItem("Make an instrument from them, one per key from " + noteName(36), [this] { makeChosen(false); });
        menu.addItem("Let them go  (Esc)", [this] { view.setChosen({}); });
        menu.addSeparator();
    }
    menu.addItem("Hear it", [this, index] { play(index); });
    menu.addItem("Zoom to it", [this, index] { view.zoomTo(index); });
    menu.addSeparator();
    std::vector<int> pads;
    for (auto& s : slicing->slices) if (s.note) pads.push_back(*s.note);
    std::sort(pads.begin(), pads.end());
    auto sourceOf = [this](int note) {
        for (auto& s : slicing->slices) if (s.note == note) return s.index;
        return -1;
    };
    auto assign = [this, index](int note) { return [this, index, note] { edit([&](Slicing& s) { assignSlice(s, index, note); }); }; };
    if (soundsLayoutShown() && !slice.note)
        if (const int free = freeNote(*slicing); free >= 0)
            menu.addItem("Give it its own pad (" + noteName(free) + ")  P", [this, index] { ownPad(index); });
    if (padsShown()) {
        if (!slice.note && slice.plays >= 0)
            menu.addItem("Use for " + juce::String(kit ? "pad " : "") + padName(slice.plays) + " instead of slice " + juce::String(sourceOf(slice.plays) + 1),
                         assign(slice.plays));
        juce::PopupMenu use;
        for (int note : pads)
            use.addItem(padName(note) + "  (now slice " + juce::String(sourceOf(note) + 1) + ")", note != slice.note, note == slice.note, assign(note));
        if (!pads.empty()) use.addSeparator();
        if (kit) {
            for (auto& section : gmSections()) {
                juce::PopupMenu notes;
                for (int note : section.notes) {
                    if (std::find(pads.begin(), pads.end(), note) != pads.end()) continue;
                    notes.addItem(juce::String(note) + "  " + text(gmDrumName(note)), assign(note));
                }
                use.addSubMenu(section.title, notes);
            }
        } else {
            // Any key, an octave at a time; its own pitch first when it has one.
            if (slice.pitch && slice.note != slice.pitch)
                use.addItem(noteName(*slice.pitch) + "  (its own pitch)", assign(*slice.pitch));
            for (int octave = 0; octave <= 9; ++octave) {
                juce::PopupMenu keys;
                for (int note = octave * 12; note < std::min(128, octave * 12 + 12); ++note)
                    keys.addItem(noteName(note), note != slice.note, note == slice.note, assign(note));
                use.addSubMenu("Octave " + juce::String(octave - 1), keys);
            }
        }
        menu.addSubMenu(slice.note ? (kit ? "Move to another pad" : "Move to another key") : (kit ? "Put on a pad" : "Put on a key"), use);
        if (!slice.note) {
            juce::PopupMenu with;
            for (int note : pads)
                with.addItem(padName(note), true, slice.plays == note, [this, index, note] { edit([&](Slicing& s) { playSliceWith(s, index, note); }); });
            with.addSeparator();
            with.addItem("Nothing: leave it out of the pattern", true, slice.plays < 0, [this, index] { edit([&](Slicing& s) { playSliceWith(s, index, -1); }); });
            menu.addSubMenu("In the pattern, play", with);
        } else {
            menu.addItem("Remove " + juce::String(kit ? "pad " : "") + padName(*slice.note), [this, note = *slice.note] { edit([&](Slicing& s) { removePad(s, note); }); });
        }
    } else if (slice.note) {
        menu.addItem("Leave out of the kit", [this, note = *slice.note] { edit([&](Slicing& s) { removePad(s, note); }); });
    }
    if (slice.note != slice.suggestedNote || slice.plays != slice.suggestedPlays)
        menu.addItem("Put back SampleLib's choice", [this, index] { edit([&](Slicing& s) { restoreSlice(s, index); }); });
    if (slicesEdited(*slicing))
        menu.addItem("Reset every slice to SampleLib's choice", [this] { edit([](Slicing& s) { restoreSlices(s); }); });
    menu.addSeparator();
    addNoteMenu(menu, index);
    // A track that plays this one slice across the keyboard, from its own pitch.
    menu.addItem("Make an instrument track from it  (" + (slice.pitch ? "root " + noteName(*slice.pitch) : juce::String("no clear pitch: root C4")) + ")",
                 [this, index] { makeInstrument(index); });
    if (slice.tail < slice.stop - .015)
        menu.addItem("Trim the silence after it  (" + ms(slice.stop - slice.tail) + ")", [this, index] { trim(index); });
    if (shaped(slice))
        menu.addItem("Reset its length, fades and decay", [this, index] {
            edit([&](Slicing& s) {
                auto& x = s.slices[(size_t)index];
                shapeSlice(s, index, x.end, sliceAttack, sliceFade);envelopeSlice(s, index, -1, 1);
            });
            play(index);
        });
    menu.addSeparator();
    menu.addItem("Trim the silence after every slice", [this] { trim(-1); });
    menu.addItem("Start this loop over: forget its cuts and choices", [this] { startOver(); });
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition());
}
void SlicePage::addNoteMenu(juce::PopupMenu& menu, int index) {
    const auto slice = slicing->slices[(size_t)index];
    // Hear the note it is said to be, and choose another by ear: the nearest notes first.
    if (slice.pitch)
        menu.addItem("Hear " + noteName(*slice.pitch) + " as a reference tone  T", [this, index] { playTone(index); });
    juce::PopupMenu notes;
    const int around = slice.pitch.value_or(60);
    for (int n = std::min(127, around + 7); n >= std::max(0, around - 7); --n)
        notes.addItem(noteName(n) + (n == slice.detectedPitch ? "  (detected)" : ""), true, slice.pitch == n,
                      [this, index, n] { edit([&](Slicing& s) { setPitch(s, index, n); });playTone(index); });
    notes.addSeparator();
    for (int octave = 0; octave <= 9; ++octave) {
        juce::PopupMenu keys;
        for (int n = octave * 12; n < std::min(128, octave * 12 + 12); ++n)
            keys.addItem(noteName(n), true, slice.pitch == n, [this, index, n] { edit([&](Slicing& s) { setPitch(s, index, n); });playTone(index); });
        notes.addSubMenu("Octave " + juce::String(octave - 1), keys);
    }
    if (slice.pitchSet)
        notes.addItem(slice.detectedPitch ? "Back to the detected " + noteName(*slice.detectedPitch) : juce::String("Back to no note"),
                      [this, index] { edit([&](Slicing& s) { restorePitch(s, index); }); });
    if (slice.pitch)
        notes.addItem("No note: it has no clear pitch", [this, index] { edit([&](Slicing& s) { setPitch(s, index, std::nullopt); }); });
    menu.addSubMenu("Its note is " + (slice.pitch ? noteName(*slice.pitch) + (slice.pitchSet ? " (by ear)" : "") : juce::String("not known"))
                        + "   \xe2\x86\x91\xe2\x86\x93"_u,
                    notes);
}
void SlicePage::playTone(int index) {
    if (!slicing || index < 0 || index >= (int)slicing->slices.size() || !onTone) return;
    const auto& s = slicing->slices[(size_t)index];
    if (!s.pitch) {if (onStatus) onStatus("Slice " + juce::String(index + 1) + " has no note yet: \xe2\x86\x91 or \xe2\x86\x93 gives it one"_u, false);return;}
    try {
        onTone(referenceTone(*s.pitch));
        if (onStatus) onStatus("Reference tone " + noteName(*s.pitch) + " for slice " + juce::String(index + 1) + "  \xc2\xb7  Space plays the slice"_u, false);
    } catch (const std::exception& e) {
        if (onStatus) onStatus(text(e.what()), true);
    }
}
void SlicePage::nudgePitch(int index, int semitones) {
    if (!slicing || index < 0 || index >= (int)slicing->slices.size()) return;
    const auto& s = slicing->slices[(size_t)index];
    const int from = s.pitch.value_or(s.detectedPitch.value_or(60) - semitones);
    const int to = std::clamp(from + semitones, 0, 127);
    edit([&](Slicing& x) { setPitch(x, index, to); });
    playTone(index);
}
void SlicePage::ownPad(int index) {
    if (!slicing) return;
    const int free = freeNote(*slicing);
    if (free < 0) return;
    edit([&](Slicing& s) { assignSlice(s, index, free); });
    if (onStatus) onStatus("Slice " + juce::String(index + 1) + " is now pad " + padName(free), false);
}
void SlicePage::renamePad(int note) {
    if (!slicing) return;
    auto* window = new juce::AlertWindow("Name pad " + noteName(note), "What is this sound? (empty for the default)", juce::MessageBoxIconType::NoIcon, this);
    auto named = slicing->names.find(note);
    window->addTextEditor("name", named != slicing->names.end() ? text(named->second) : juce::String());
    window->addButton("Name", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    window->enterModalState(true, juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<SlicePage>(this), window, note](int result) {
        if (!safe || result != 1) return;
        const auto name = ss(window->getTextEditorContents("name").trim());
        safe->edit([&](Slicing& s) { namePad(s, note, name); });
    }), true);
}
void SlicePage::makeInstrument(int index) {
    if (!slicing || !onCreate) return;
    try {
        const auto& slice = slicing->slices[(size_t)index];
        onCreate(makeSliceInstrument(*slicing, index, ss(text(slicing->name) + " " + juce::String(sliceLabel(slice)))), false);
    } catch (const std::exception& e) {
        if (onStatus) onStatus(text(e.what()), true);
    }
}
void SlicePage::makeChosen(bool byPitch) {
    if (!slicing || !onCreate) return;
    const auto& chosen = view.getChosen();
    try {
        onCreate(makeChosenInstrument(*slicing, {chosen.begin(), chosen.end()}, byPitch, ss(text(slicing->name) + " chosen")), false);
    } catch (const std::exception& e) {
        if (onStatus) onStatus(text(e.what()), true);
    }
}
void SlicePage::chosenChanged() {
    const auto n = (int)view.getChosen().size();
    if (onStatus && n > 0)
        onStatus(juce::String(n) + (n == 1 ? " slice" : " slices") + " chosen  \xc2\xb7  right-click one to make an instrument from them"_u, false);
    repaint();
}
void SlicePage::showPadMenu(int note) {
    if (!slicing) return;
    int current = -1;
    std::string kind;
    std::optional<int> pitch;
    for (auto& s : slicing->slices) if (s.note == note) {current = s.index;kind = s.kind;pitch = s.pitch;}
    juce::PopupMenu menu;
    menu.addSectionHeader((kitLayoutShown() ? "Pad " : "Key ") + padName(note) + ": use slice");
    // The slices it already plays, then the others of the same kind (or pitch), in loop order.
    int shown = 0;
    for (auto& s : slicing->slices) {
        const bool alike = notesLayoutShown() ? pitch && s.pitch == pitch : s.kind == kind;
        if (s.plays != note && !alike) continue;
        if (++shown > 32) break;
        juce::String label = "Slice " + juce::String(s.index + 1) + "  \xc2\xb7  "_u + whatOf(s) + "  \xc2\xb7  "_u
                             + ms(s.stop - s.start) + "  \xc2\xb7  "_u + juce::String(s.level, 1) + " dB";
        if (s.note && s.note != note) label << "  (pad " << padName(*s.note) << ")";
        menu.addItem(label, true, s.index == current, [this, index = s.index, note] {
            edit([&](Slicing& x) { assignSlice(x, index, note); });
            focusPad(note);
        });
    }
    menu.addSeparator();
    menu.addItem("Name this pad\xe2\x80\xa6"_u, [this, note] { renamePad(note); });
    juce::PopupMenu move;
    if (kitLayoutShown()) {
        for (auto& section : gmSections()) {
            juce::PopupMenu notes;
            for (int n : section.notes)
                notes.addItem(juce::String(n) + "  " + text(gmDrumName(n)), n != note, n == note, [this, note, n] { edit([&](Slicing& s) { movePad(s, note, n); });focusPad(n); });
            move.addSubMenu(section.title, notes);
        }
    } else {
        for (int octave = 0; octave <= 9; ++octave) {
            juce::PopupMenu keys;
            for (int n = octave * 12; n < std::min(128, octave * 12 + 12); ++n)
                keys.addItem(noteName(n), n != note, n == note, [this, note, n] { edit([&](Slicing& s) { movePad(s, note, n); });focusPad(n); });
            move.addSubMenu("Octave " + juce::String(octave - 1), keys);
        }
    }
    menu.addSubMenu("Move to another note (swaps with a pad there)", move);
    // Hats choke each other; any pads can share a group.
    juce::PopupMenu choke;
    const int group = slicing->chokes.contains(note) ? slicing->chokes.at(note) : 0;
    choke.addItem("None", true, group == 0, [this, note] { edit([&](Slicing& s) { setChoke(s, note, 0); }); });
    for (int g = 1; g <= 4; ++g) {
        juce::StringArray members;
        for (auto& [n, x] : slicing->chokes) if (x == g && n != note) members.add(padName(n));
        choke.addItem("Group " + juce::String(g) + (members.isEmpty() ? juce::String() : "  (with " + members.joinIntoString(", ") + ")"), true, group == g,
                      [this, note, g] { edit([&](Slicing& s) { setChoke(s, note, g); }); });
    }
    menu.addSubMenu("Choke group" + (group ? ": " + juce::String(group) : juce::String()) + "  (a pad in a group stops the others)", choke);
    juce::PopupMenu gain;
    const double db = slicing->gains.contains(note) ? slicing->gains.at(note) : 0.0;
    for (double v : {6.0, 3.0, 0.0, -3.0, -6.0, -9.0, -12.0, -18.0})
        gain.addItem((v > 0 ? "+" : "") + juce::String((int)v) + " dB", true, std::abs(db - v) < .01, [this, note, v] { edit([&](Slicing& s) { setGain(s, note, v); }); });
    menu.addSubMenu("Gain: " + (std::abs(db) < .01 ? juce::String("0 dB") : (db > 0 ? "+" : "") + juce::String(db, 1) + " dB"), gain);
    if (const int takes = takesOf(*slicing, note); takes >= 2)
        menu.addItem("Its " + juce::String(std::min(takes, 8)) + " takes as velocity layers, softest to loudest", true, slicing->layered.contains(note),
                     [this, note] { edit([&](Slicing& s) { setLayered(s, note, !s.layered.contains(note)); }); });
    menu.addItem(kitLayoutShown() ? "Remove this pad" : "Remove this key", [this, note] { edit([&](Slicing& s) { removePad(s, note); }); });
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition());
}
void SlicePage::mouseDoubleClick(const juce::MouseEvent& e) {
    for (auto& [area, note] : padChips)
        if (area.contains(e.getPosition())) {renamePad(note);return;}
}
void SlicePage::mouseDown(const juce::MouseEvent& e) {
    for (auto& [area, note] : padChips)
        if (area.contains(e.getPosition())) {
            if (e.mods.isPopupMenu() || focusedPad == note) {focusPad(note);showPadMenu(note);}
            else focusPad(note);
            return;
        }
}
void SlicePage::updateControls() {
    const bool grid = gridMode.getToggleState();
    sensitivity.setVisible(!grid);division.setVisible(grid);
    const bool ready = slicing && !waiting && !slicing->slices.empty();
    loadPadsButton.setEnabled(ready);createButton.setEnabled(ready);exportButton.setEnabled(ready);
    // Grid cuts need a tempo; say so instead of failing.
    gridMode.setEnabled(!source || source->bpm.has_value());
    createButton.setButtonText(notesLayout.getToggleState() ? (host.setting("kitExport") == "tracks" ? "Create tracks" : "Create instrument")
                               : host.setting("kitExport") == "tracks" ? "Create kit tracks" : "Create kit track");
    resized();
}
void SlicePage::play(int index) {
    if (!slicing || index < 0 || index >= (int)slicing->slices.size() || !onAudition || !source) return;
    onAudition(sliceSample(*source, *slicing, slicing->slices[(size_t)index]));
}
bool SlicePage::handleKey(const juce::KeyPress& key) {
    if (!slicing || slicing->slices.empty()) return false;
    const int count = (int)slicing->slices.size(), i = view.getSelected();
    // Shift with ← →: choose the slices stepped over. ⌘A chooses every slice, Esc lets them go.
    if ((key.getKeyCode() == juce::KeyPress::leftKey || key.getKeyCode() == juce::KeyPress::rightKey) && key.getModifiers().isShiftDown()) {
        const int next = std::clamp(i + (key.getKeyCode() == juce::KeyPress::rightKey ? 1 : -1), 0, count - 1);
        auto c = view.getChosen();
        if (i >= 0) c.insert(i);
        c.insert(next);
        view.setSelected(next);view.reveal(next);view.setChosen(c);play(next);
        return true;
    }
    if (key == juce::KeyPress('a', juce::ModifierKeys::commandModifier, 0)) {
        std::set<int> all;
        for (int k = 0; k < count; ++k) all.insert(k);
        view.setChosen(all);
        return true;
    }
    if (key == juce::KeyPress::escapeKey && !view.getChosen().empty()) {view.setChosen({});return false;}  // and stop the preview
    if (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey) {
        const int next = std::clamp(i + (key == juce::KeyPress::rightKey ? 1 : -1), 0, count - 1);
        view.setSelected(next);view.reveal(next);play(next);repaint();
        return true;
    }
    if (key == juce::KeyPress::spaceKey) {play(std::max(0, i));return true;}
    // The note by ear: T plays the reference tone, ↑ ↓ move the note a semitone (with Shift an octave).
    if (i >= 0 && (key.getKeyCode() == juce::KeyPress::upKey || key.getKeyCode() == juce::KeyPress::downKey)) {
        nudgePitch(i, (key.getKeyCode() == juce::KeyPress::upKey ? 1 : -1) * (key.getModifiers().isShiftDown() ? 12 : 1));
        return true;
    }
    if (i >= 0 && (key.getTextCharacter() == 't' || key.getTextCharacter() == 'T')) {playTone(i);return true;}
    if (i >= 0 && soundsLayoutShown() && (key.getTextCharacter() == 'p' || key.getTextCharacter() == 'P')) {
        if (!slicing->slices[(size_t)i].note) ownPad(i);
        return true;
    }
    // Return: this slice becomes the sound of the pad it plays. Step with the arrows, listen, choose.
    if (key == juce::KeyPress::returnKey && padsShown() && i >= 0) {
        const auto& s = slicing->slices[(size_t)i];
        if (!s.note && s.plays >= 0) {
            const int note = s.plays;
            edit([&](Slicing& x) { assignSlice(x, i, note); });
            if (onStatus) onStatus("Slice " + juce::String(i + 1) + " is now " + (kitLayoutShown() ? "pad " : "") + padName(note), false);
        }
        return true;
    }
    const auto c = key.getTextCharacter();
    if (c == '+' || c == '=') {view.zoom(2.0, i >= 0 ? slicing->slices[(size_t)i].start : -1.0);return true;}
    if (c == '-') {view.zoom(.5);return true;}
    if (c == '0') {view.showAll();return true;}
    if (c == 'z' || c == 'Z') {if (i >= 0) view.zoomTo(i);return true;}
    // Delete joins the selected slice to the one before it.
    if ((key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) && i > 0) {
        std::vector<double> cuts;
        for (auto& s : slicing->slices) if (s.index != i) cuts.push_back(s.start);
        manualCuts = cuts;view.setSelected(i - 1);
        request(manualCuts);
        return true;
    }
    return false;
}
juce::String SlicePage::kitName() const {
    const juce::String what = notesLayoutShown() ? " notes" : " kit";
    return source ? text(source->name) + what : "Sliced" + what;
}
void SlicePage::create() {
    if (!slicing || !onCreate) return;
    try {
        onCreate(makeSliceKit(*slicing, ss(kitName()), patternToggle.getToggleState()), host.setting("kitExport") == "tracks");
    } catch (const std::exception& e) {
        if (onStatus) onStatus(text(e.what()), true);
    }
}
void SlicePage::loadPads() {
    if (!slicing || !source || !onLoadPads) return;
    std::vector<std::pair<int, Sample>> pads;
    for (auto& s : slicing->slices)
        if (s.note) pads.emplace_back(*s.note, sliceSample(*source, *slicing, s));
    onLoadPads(std::move(pads), ss(kitName()));
}
void SlicePage::showExportMenu() {
    juce::PopupMenu menu;
    const bool tracks = host.setting("kitExport") == "tracks";
    menu.addItem(1, "One track, pads in an FX container", true, !tracks);
    menu.addItem(2, "Folder with a track per pad", true, tracks);
    menu.addSeparator();
    menu.addItem(3, "Save as an SFZ instrument\xe2\x80\xa6"_u, slicing.has_value());
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&exportButton), [safe = juce::Component::SafePointer<SlicePage>(this)](int choice) {
        if (!safe || choice == 0) return;
        if (choice == 3) {safe->saveSfz();return;}
        safe->host.setting("kitExport", choice == 2 ? "tracks" : "track");
        safe->updateControls();safe->repaint();
    });
}

void SlicePage::resized() {
    auto area = getLocalBounds();
    // The loop's name and facts, then a row of controls: how to cut on the left, how to lay out on the right.
    titleArea = area.removeFromTop(28);
    area.removeFromTop(8);
    auto row = area.removeFromTop(32);
    auto mode = row.removeFromLeft(124);
    hitsMode.setBounds(mode.removeFromLeft(62).reduced(2));
    gridMode.setBounds(mode.reduced(2));
    row.removeFromLeft(16);
    sensitivityLabel = row.removeFromLeft(sensitivity.isVisible() ? 74 : 0);
    auto control = row.removeFromLeft(std::min(180, std::max(0, row.getWidth() - 220)));
    sensitivity.setBounds(control.withSizeKeepingCentre(control.getWidth(), 20));
    division.setBounds(control.withSizeKeepingCentre(std::min(control.getWidth(), 130), 28));
    auto layout = row.removeFromRight(318);
    kitLayout.setBounds(layout.removeFromRight(56).reduced(2));
    notesLayout.setBounds(layout.removeFromRight(68).reduced(2));
    soundsLayout.setBounds(layout.removeFromRight(76).reduced(2));
    everyLayout.setBounds(layout.reduced(2));
    area.removeFromTop(12);
    footerArea = area.removeFromBottom(32);
    auto f = footerArea;
    exportButton.setBounds(f.removeFromRight(34));
    createButton.setBounds(f.removeFromRight(144));f.removeFromRight(8);
    loadPadsButton.setBounds(f.removeFromRight(144));f.removeFromRight(12);
    patternToggle.setBounds(f.removeFromLeft(120).withSizeKeepingCentre(120, 28));
    footerArea = f.withTrimmedLeft(12);
    area.removeFromBottom(12);
    infoArea = area.removeFromBottom(22);
    area.removeFromBottom(6);
    // The kit's pads, under the view: pick one to see and change which slice it plays.
    padArea = padsShown() ? area.removeFromBottom(30) : juce::Rectangle<int>();
    if (!padArea.isEmpty()) area.removeFromBottom(8);
    tuneToggle.setVisible(notesLayoutShown());
    if (tuneToggle.isVisible()) tuneToggle.setBounds(titleArea.removeFromRight(110).withSizeKeepingCentre(110, 26));
    // In Sounds, how readily slices are told apart: on the right of the title row.
    distinct.setVisible(soundsLayoutShown());
    distinctLabel = {};
    if (distinct.isVisible()) {
        auto d = titleArea.removeFromRight(264);
        distinctLabel = d.removeFromLeft(86);
        d.removeFromRight(40);  // "more"
        distinct.setBounds(d.withSizeKeepingCentre(d.getWidth(), 20));
    }
    view.setBounds(area);
}
void SlicePage::paint(juce::Graphics& g) {
    // Each segmented control sits on its own panel, like the page tabs.
    g.setColour(panel);
    g.fillRoundedRectangle(hitsMode.getBounds().getUnion(gridMode.getBounds()).expanded(2).toFloat(), 8.f);
    g.fillRoundedRectangle(everyLayout.getBounds().getUnion(kitLayout.getBounds()).expanded(2).toFloat(), 8.f);
    // Title: the loop and what is known about it.
    auto t = titleArea;
    if (source) {
        g.setColour(ink);g.setFont(font(16.f, true));
        const auto name = text(source->name);
        const int w = std::min(t.getWidth(), juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), name) + 12);
        g.drawText(name, t.removeFromLeft(w), juce::Justification::centredLeft, true);
        juce::String facts;
        if (source->bpm) facts << number(*source->bpm, 1) << " BPM";
        if (slicing && slicing->beats) facts << (facts.isEmpty() ? "" : "  \xc2\xb7  "_u) << number(*slicing->beats, 1) << " beats";
        g.setColour(faint);g.setFont(font(12.f));
        g.drawText(facts, t, juce::Justification::centredLeft, true);
    } else {
        g.setColour(faint);g.setFont(font(14.f, true));
        g.drawText("Slice a loop into a kit or an instrument", t, juce::Justification::centredLeft, true);
    }
    if (!distinctLabel.isEmpty()) {
        g.setColour(faint);g.setFont(font(11.5f));
        g.drawText("Fewer sounds", distinctLabel.withTrimmedRight(6), juce::Justification::centredRight);
        g.drawText("more", distinct.getRight() + 6, distinctLabel.getY(), 34, distinctLabel.getHeight(), juce::Justification::centredLeft);
    }
    if (sensitivity.isVisible()) {
        g.setColour(faint);g.setFont(font(11.5f));
        g.drawText("Sensitivity", sensitivityLabel.withTrimmedRight(8), juce::Justification::centredRight);
    }
    if (!source) {
        g.setColour(muted);g.setFont(font(13.f));
        g.drawText("Choose a loop from the list, or press Slice on a loop in Browse.", view.getBounds().reduced(20), juce::Justification::centred, true);
    }
    // The pad strip: each pad, the slice it plays, and how many slices play it.
    padChips.clear();
    if (!padArea.isEmpty() && slicing) {
        std::map<int, std::pair<int, juce::Colour>> pads;  // note -> source slice, its colour
        for (auto& s : slicing->slices)
            if (s.note) pads[*s.note] = {s.index, colourOf(s)};
        const int n = (int)pads.size();
        const int gap = 6, w = n ? std::clamp((padArea.getWidth() - gap * (n - 1)) / n, 44, 150) : 0;
        int x = padArea.getX();
        g.setFont(font(11.5f, true));
        for (auto& [note, source] : pads) {
            if (x + w > padArea.getRight() + 1) break;
            auto chip = juce::Rectangle<int>(x, padArea.getY(), w, padArea.getHeight());
            padChips.push_back({chip, note});
            const auto colour = source.second;
            const bool focused = note == focusedPad;
            g.setColour(focused ? colour.withAlpha(.25f) : panel);g.fillRoundedRectangle(chip.toFloat(), 7.f);
            if (focused) {g.setColour(colour);g.drawRoundedRectangle(chip.toFloat().reduced(.5f), 7.f, 1.f);}
            g.setColour(colour);g.fillEllipse((float)chip.getX() + 9.f, chip.getCentreY() - 3.5f, 7.f, 7.f);
            auto inner = chip.withTrimmedLeft(22).withTrimmedRight(6);
            juce::String extra = "  slice " + juce::String(source.first + 1);
            if (slicing->chokes.contains(note)) extra << "  \xc2\xb7 choke "_u << slicing->chokes.at(note);
            if (slicing->layered.contains(note)) extra << "  \xc2\xb7 layers"_u;
            if (slicing->gains.contains(note)) {const double v = slicing->gains.at(note);extra << "  " << (v > 0 ? "+" : "") << juce::String(v, 0) << " dB";}
            const juce::String main = padName(note);
            g.setColour(ink);
            const int mainWidth = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), main);
            g.drawText(mainWidth <= inner.getWidth() ? main : kitLayoutShown() ? juce::String(note) : noteName(note), inner,
                       juce::Justification::centredLeft, false);
            g.setFont(font(10.5f));
            if (mainWidth + juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), extra) <= inner.getWidth()) {
                g.setColour(faint);g.drawText(extra, inner.withTrimmedLeft(mainWidth), juce::Justification::centredLeft, false);
            }
            g.setFont(font(11.5f, true));
            x += w + gap;
        }
    }
    // Under the view: the result, or what went wrong.
    auto info = infoArea;
    g.setFont(font(12.f));
    if (problem.isNotEmpty()) {
        g.setColour(error);g.drawText(problem, info, juce::Justification::centredLeft, true);
    } else if (slicing) {
        int pads = 0;
        for (auto& s : slicing->slices) pads += s.note.has_value();
        const int n = (int)slicing->slices.size();
        juce::String summary = juce::String(n) + (n == 1 ? " slice" : " slices");
        if (notesLayoutShown() && pads == 0) summary << "  \xc2\xb7  "_u << "no slice has one clear pitch: try Every slice";
        else if (pads != n) summary << "  \xc2\xb7  "_u << pads << (notesLayoutShown() ? (pads == 1 ? " note" : " notes") : " pads");
        if (slicing->truncated) summary << "  \xc2\xb7  "_u << "only the first " << n;
        if (!manualCuts.empty()) summary << "  \xc2\xb7  "_u << "your cuts";
        if (slicesEdited(*slicing)) summary << "  \xc2\xb7  "_u << "your pads";
        g.setColour(slicing->truncated || (notesLayoutShown() && pads == 0) ? warn : ink.withAlpha(.85f));
        g.drawText(summary, info, juce::Justification::centredLeft, true);
        int detailWidth = 0;
        if (const int i = view.getSelected(); i >= 0 && i < n) {
            const auto& s = slicing->slices[(size_t)i];
            // What it is (a note says how far off it is), where it plays, and how long it sounds.
            juce::String what = whatOf(s);
            if (s.pitch && s.kind != "note") what << "  " << noteName(*s.pitch);
            if (s.pitchSet) what << " by ear";
            if (const int cents = (int)std::round(-sliceTune(s) * 100); s.kind == "note" && std::abs(cents) >= 5)
                what << " " << (cents > 0 ? "+" : "\xe2\x88\x92"_u) << std::abs(cents) << "\xc2\xa2"_u;
            juce::String detail = "Slice " + juce::String(i + 1) + "  \xc2\xb7  "_u + what + "  \xc2\xb7  "_u
                                  + (s.note ? (kitLayoutShown() ? "pad " : notesLayoutShown() ? "key " : "pad ") + padName(*s.note)
                                     : s.plays < 0 ? juce::String("left out")
                                     : padsShown() ? "plays " + padName(s.plays) + " \xc2\xb7 Return to use it"_u
                                     : "plays " + noteName(s.plays))
                                  + "  \xc2\xb7  "_u + ms(s.stop - s.start);
            if (s.stop < s.end - 1e-6) detail << " of " << ms(s.end - s.start);
            if (shaped(s)) detail << "  \xc2\xb7  "_u << "fades " << ms(s.attack) << " / " << ms(s.fade);
            if (s.sustain < .999)
                detail << "  \xc2\xb7  "_u << "decays over " << ms(s.decay) << " to "
                       << (s.sustain <= 1e-3 ? juce::String("silence") : juce::String(juce::roundToInt(20 * std::log10(s.sustain))) + " dB");
            g.setColour(muted);
            g.setFont(font(12.f));
            g.drawText(detail, info, juce::Justification::centredRight, true);
            detailWidth = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), detail);
        }
        // What each colour is, and how many of each.
        int x = info.getX() + juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), summary) + 22;
        std::map<std::string, int> kinds;
        std::map<std::string, juce::Colour> colours;
        for (auto& s : slicing->slices) {kinds[s.kind]++;colours[s.kind] = colourOf(s);}
        g.setFont(font(11.5f));
        for (const char* kind : {"kick", "snare", "hat", "open hat", "percussion", "note", "other"}) {
            if (!kinds.contains(kind)) continue;
            const auto label = (std::string(kind) == "note" ? juce::String("Notes") : kindLabel(kind)) + " " + juce::String(kinds[kind]);
            const int w = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), label) + 14;
            if (x + w > info.getRight() - detailWidth - 16) break;
            g.setColour(colours[kind]);
            g.fillEllipse((float)x, info.getCentreY() - 3.5f, 7.f, 7.f);
            g.setColour(muted);
            g.drawText(label, x + 11, info.getY(), w, info.getHeight(), juce::Justification::centredLeft);
            x += w + 12;
        }
        g.setFont(font(12.f));
    } else if (waiting) {
        g.setColour(faint);g.drawText("Finding the hits\xe2\x80\xa6"_u, info, juce::Justification::centredLeft, true);
    }
    g.setColour(faint);g.setFont(font(11.5f));
    juce::String where = host.setting("kitExport") == "tracks" ? "Folder, a track per pad"_u
                         : notesLayout.getToggleState() ? "One track, an RS5K per note across the keys"_u : "One track, an RS5K per pad"_u;
    if (patternToggle.getToggleState()) where << " \xc2\xb7 pattern at the edit cursor"_u;
    // Only where it fits whole: a clipped hint says nothing.
    const auto hint = footerArea.withRight(loadPadsButton.getX() - 12);
    if (juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), where) <= hint.getWidth())
        g.drawText(where, hint, juce::Justification::centredLeft, false);
}
}
