#include "Browser.h"
#include <algorithm>
#include <climits>
#include <filesystem>
#include <map>
#include <set>
#include <stdexcept>

namespace sl {
using namespace ui;
using namespace ui::colour;
namespace {
std::string ss(const juce::String& s) { return s.toStdString(); }
// The search without an unfinished "@" word, which is still being chosen from the suggestions.
juce::String searchWords(const juce::String& query) {
    juce::StringArray words;
    words.addTokens(query, " ", "\"");
    words.removeEmptyStrings();
    for (int i = words.size(); --i >= 0;) if (words[i].startsWithChar('@')) words.remove(i);
    return words.joinIntoString(" ");
}
juce::String typeLabel(const std::string& t) {
    return t == "oneshot" ? "One-shot" : t == "loop" ? "Loop" : t == "patch" ? "Patch" : "–"_u;
}
juce::String lengthLabel(const std::optional<double>& d) {
    if (!d) return "–"_u;
    if (*d >= 60) return juce::String((int)*d / 60) + ":" + juce::String((int)*d % 60).paddedLeft('0', 2);
    return juce::String(*d, *d < 10 ? 2 : 1) + " s";
}
juce::String bpmLabel(const std::optional<double>& b) {
    if (!b) return "–"_u;
    return std::abs(*b - std::round(*b)) < .01 ? juce::String((int)std::round(*b)) : juce::String(*b, 1);
}
juce::String formatLabel(const Sample& s, bool longForm = false) {
    if (!s.rate) return "–"_u;
    const double k = *s.rate / 1000.0;
    auto rate = std::abs(k - std::round(k)) < .05 ? juce::String((int)std::round(k)) : juce::String(k, 1);
    juce::String out = rate + (longForm ? " kHz" : "k");
    if (s.bits) out << (longForm ? " · "_u : " · "_u) << *s.bits << (longForm ? "-bit" : "");
    if (longForm && s.channels) out << (*s.channels == 1 ? " · Mono"_u : *s.channels == 2 ? " · Stereo"_u : " · "_u + juce::String(*s.channels) + " ch");
    return out;
}
juce::String modeLabel(const std::string& mode) {
    if (mode == "kit") return "One-shot bank";
    if (mode == "patch") return "Sampler patch";
    if (mode == "pitched" || mode == "chromatic") return "Chromatic";
    if (mode == "multisample") return "Multisample";
    return mode.empty() ? juce::String("Instrument") : text(mode).substring(0, 1).toUpperCase() + text(mode).substring(1);
}
juce::String folderOf(const Candidate& c) {
    if (c.samples.empty()) return text(c.library);
    auto common = std::filesystem::path(c.samples.front().relative).parent_path().string();
    for (auto& s : c.samples)
        while (!common.empty() && s.relative.rfind(common + "/", 0) != 0) common = std::filesystem::path(common).parent_path().string();
    return text(c.library) + " \xe2\x80\xba "_u + text(common);
}
void dot(juce::Graphics& g, float x, float cy, juce::Colour c, float d = 7.f) {
    g.setColour(c);g.fillEllipse(x, cy - d / 2, d, d);
}
// Small rounded tag used for sample facts; returns the x after it.
int tag(juce::Graphics& g, int x, int y, const juce::String& label, std::optional<juce::Colour> c = {}) {
    g.setFont(font(11.f));
    const int w = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), label) + (c ? 26 : 14);
    g.setColour(raised);g.fillRoundedRectangle((float)x, (float)y, (float)w, 20.f, 4.f);
    if (c) dot(g, x + 8.f, y + 10.f, *c, 6.f);
    g.setColour(ink.withAlpha(.85f));
    g.drawText(label, x + (c ? 19 : 7), y, w - (c ? 19 : 7), 20, juce::Justification::centredLeft);
    return x + w + 5;
}
// Where a suggested kit puts each role: General MIDI notes, all within the first 16 pads.
const std::vector<std::pair<std::string, int>>& kitSlots() {
    static const std::vector<std::pair<std::string, int>> s{
        {"kick", 36}, {"percussion", 37}, {"snare", 38}, {"clap", 39}, {"hat", 42}, {"tom", 45}, {"open hat", 46}, {"cymbal", 49}};
    return s;
}
juce::String roleLabel(const std::string& role) {
    if (role == "open hat") return "Open hat";
    if (role == "hat") return "Closed hat";
    if (role == "music") return "Music";
    return role.empty() ? juce::String() : text(role).substring(0, 1).toUpperCase() + text(role).substring(1);
}
// Next sample of a role from a suggestion pool that is not already in use, cycling through it.
std::optional<Sample> nextFrom(const Pool& pool, std::map<std::string, size_t>& cursor, const std::string& role,
                               const std::set<std::string>& used) {
    auto it = pool.roles.find(role);
    if (it == pool.roles.end() || it->second.empty()) return {};
    const auto& list = it->second;
    auto& i = cursor[role];
    for (size_t k = 0; k < list.size(); ++k) {
        const auto& s = list[(i + k) % list.size()];
        if (s.file.empty() || used.contains(s.file)) continue;
        i = (i + k + 1) % list.size();
        return s;
    }
    return {};
}
const juce::StringArray& keyNames() {
    static const juce::StringArray names = [] {
        juce::StringArray out;
        for (auto* n : {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"}) {
            out.add(juce::String(n) + " minor");out.add(juce::String(n) + " major");
        }
        return out;
    }();
    return names;
}

class SettingsPanel final : public juce::Component {
public:
    SettingsPanel(Browser& b, const Configuration& cfg) : owner(b) {
        for (auto* e : {&executable, &home, &pool}) {addAndMakeVisible(*e);e->setFont(font(13.f));e->setIndents(8, 6);}
        executable.setText(text(cfg.executable), false);
        home.setText(text(cfg.home), false);
        home.setTextToShowWhenEmpty("Default catalogue", faint);
        // Where new tracks' audio comes from.
        addAndMakeVisible(copies);
        copies.addItem("The original files", 1);
        copies.addItem("Copies in the project\xe2\x80\x99s folder"_u, 2);
        copies.addItem("Copies in the shared pool", 3);
        const auto where = owner.audioCopies();
        copies.setSelectedId(where == "project" ? 2 : where == "pool" ? 3 : 1, juce::dontSendNotification);
        copies.onChange = [this] { resized();repaint(); };
        pool.setText(text(owner.poolFolder()), false);
        pool.setTextToShowWhenEmpty("SampleLib\xe2\x80\x99s pool folder"_u, faint);
        addAndMakeVisible(copyNow);
        copyNow.setTooltip("Copies every file this project's samplers and audio items use, and points them at the copies (one undo step)");
        copyNow.onClick = [this] {
            store();
            owner.copyProjectAudio(copies.getSelectedId() == 3 ? "pool" : "project");
            if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
        };
        addAndMakeVisible(save);setStyle(save, "primary");
        save.onClick = [this] {
            store();
            owner.applySettings(executable.getText(), home.getText());
            if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
        };
        executable.onReturnKey = home.onReturnKey = pool.onReturnKey = [this] { save.triggerClick(); };
        setSize(400, 336);
    }
    void paint(juce::Graphics& g) override {
        g.setColour(ink);g.setFont(font(14.f, true));g.drawText("Settings", 16, 12, 200, 20, juce::Justification::centredLeft);
        g.setColour(muted);g.setFont(font(11.5f));
        g.drawText("SampleLib executable", 16, 40, 300, 16, juce::Justification::centredLeft);
        g.drawText("Catalogue home (optional)", 16, 96, 300, 16, juce::Justification::centredLeft);
        g.drawText("New tracks play", 16, 152, 300, 16, juce::Justification::centredLeft);
        g.drawText("Shared pool folder (optional)", 16, 208, 300, 16, juce::Justification::centredLeft);
        g.setColour(faint);
        g.drawText("Originals are never moved or changed", 16, 264, 260, 16, juce::Justification::centredLeft);
    }
    void resized() override {
        executable.setBounds(16, 58, getWidth() - 32, 30);
        home.setBounds(16, 114, getWidth() - 32, 30);
        copies.setBounds(16, 170, getWidth() - 32, 28);
        pool.setBounds(16, 226, getWidth() - 32, 30);
        copyNow.setButtonText(copies.getSelectedId() == 3 ? "Copy this project\xe2\x80\x99s audio to the pool"_u : "Copy this project\xe2\x80\x99s audio into it"_u);
        copyNow.setBounds(16, 292, getWidth() - 128, 28);
        save.setBounds(getWidth() - 96, 292, 80, 28);
    }
private:
    void store() {
        const int id = copies.getSelectedId();
        owner.setAudioCopies(id == 2 ? "project" : id == 3 ? "pool" : "original", ss(pool.getText().trim()));
    }
    Browser& owner;
    juce::TextEditor executable, home, pool;
    juce::ComboBox copies;
    juce::TextButton copyNow, save{"Save"};
};
}

Browser::Browser(Host& h, std::function<void()> toggleDock)
    : host(h), dockToggle(std::move(toggleDock)), waveform(formats, thumbnailCache), padGrid(formats, thumbnailCache),
      jamGrid(formats, thumbnailCache) {
    setLookAndFeel(&theme);
    setWantsKeyboardFocus(true);
    formats.registerBasicFormats();
    config.executable = host.setting("executable");
    if (config.executable.empty()) config.executable = "samplib";
    config.home = host.setting("home");

    // Header
    for (auto* tab : {&browseTab, &instrumentsTab, &kitsTab, &jamTab, &sliceTab, &mapTab}) {
        setStyle(*tab, "tab");tab->setRadioGroupId(1);addAndMakeVisible(*tab);
    }
    browseTab.onClick = [this] { changePage(Page::browse); };
    instrumentsTab.onClick = [this] { changePage(Page::instruments); };
    kitsTab.onClick = [this] { changePage(Page::kits); };
    jamTab.onClick = [this] { changePage(Page::jam); };
    sliceTab.onClick = [this] { changePage(Page::slice); };
    mapTab.onClick = [this] { changePage(Page::map); };
    mapTab.setTooltip("A sound and the sounds like it, on a map to wander and pick pads from (\xe2\x8c\x98" "6)"_u);
    sliceTab.setTooltip("Cut a loop into a kit, with its rhythm as MIDI (\xe2\x8c\x98" "5)"_u);
    browseTab.setTooltip("Browse samples (⌘1)"_u);instrumentsTab.setTooltip("Sampler patches and multisampled instruments (⌘2)"_u);
    kitsTab.setTooltip("Kit pads (⌘3)"_u);jamTab.setTooltip("Loops that fit together, on pads (⌘4)"_u);
    for (auto* b : {&dockButton, &settingsButton}) addAndMakeVisible(*b);
    dockButton.onClick = [this] { if (dockToggle) dockToggle(); };
    settingsButton.onClick = [this] { showSettings(); };

    // Search
    addAndMakeVisible(query);
    query.setFont(font(13.5f));
    query.setIndents(32, 8);
    query.setTextToShowWhenEmpty("Search samples  \xe2\x80\x94  kick, bass loop, bpm:120..128, key:\"A minor\""_u, faint);
    query.setText(searchWords(text(host.setting("query"))), false);
    query.onTextChange = [this] {
        // Typing leaves "find similar" for an ordinary search.
        if (similarTo && page == Page::browse) {similarTo.reset();similarity.clear();resized();}
        searchAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(280);
        updateTagPopup();
    };
    query.onFocusLost = [this] {
        // Later, so a click on a suggestion lands before the list closes.
        juce::Timer::callAfterDelay(200, [safe = juce::Component::SafePointer<Browser>(this)] {
            if (safe && !safe->query.hasKeyboardFocus(true)) safe->hideTagPopup();
        });
    };
    query.addKeyListener(&queryKeys);
    queryKeys.handle = [this](const juce::KeyPress& k) {
        if (!tagList.isVisible()) return false;
        const int row = tagList.getSelectedRow(), last = (int)tagMatches.size() - 1;
        if (k == juce::KeyPress::downKey) {tagList.selectRow(std::min(last, row + 1));return true;}
        if (k == juce::KeyPress::upKey) {tagList.selectRow(std::max(0, row - 1));return true;}
        if (k == juce::KeyPress::pageDownKey) {tagList.selectRow(std::min(last, row + 10));return true;}
        if (k == juce::KeyPress::pageUpKey) {tagList.selectRow(std::max(0, row - 10));return true;}
        if (k == juce::KeyPress::returnKey || k == juce::KeyPress::tabKey) {acceptTag(std::max(0, row));return true;}
        if (k == juce::KeyPress::escapeKey) {hideTagPopup();return true;}
        return false;
    };
    addAndMakeVisible(tagButton);
    setStyle(tagButton, "chip");
    tagButton.setTooltip("Filter by sound, type, key, tempo or pack \xe2\x80\x94 or type @ in the search"_u);
    tagButton.onClick = [this] {
        query.grabKeyboardFocus();
        query.moveCaretToEnd();
        const auto current = query.getText();
        query.insertTextAtCaret(current.isEmpty() || current.endsWithChar(' ') ? "@" : " @");
    };
    addChildComponent(tagList);
    tagList.setModel(&tagModel);
    tagList.setRowHeight(26);
    tagList.setWantsKeyboardFocus(false);
    tagList.setMouseClickGrabsKeyboardFocus(false);
    tagList.setOutlineThickness(1);
    tagList.setColour(juce::ListBox::backgroundColourId, panel);
    tagList.setColour(juce::ListBox::outlineColourId, hairline);
    tagModel.rows = [this] { return (int)tagMatches.size(); };
    tagModel.clicked = [this](int row, const juce::MouseEvent&) { acceptTag(row); };
    tagModel.paint = [this](juce::Graphics& g, int row, int w, int h, bool on) {
        if (row < 0 || row >= (int)tagMatches.size()) return;
        const auto& f = tagMatches[(size_t)row];
        if (on) g.fillAll(accent.withAlpha(.18f));
        // Group name only where it changes, so the list reads as sections.
        const bool first = row == 0 || tagMatches[(size_t)row - 1].group != f.group;
        if (first) {
            g.setColour(faint);g.setFont(font(10.5f, true));
            g.drawText(text(f.group).toUpperCase(), 10, 0, 52, h, juce::Justification::centredLeft);
        }
        if (f.group == "sound") dot(g, 70.f, h / 2.f, soundColour(f.label));
        g.setColour(ink.withAlpha(.92f));g.setFont(font(12.5f));
        g.drawText(text(f.label), 80, 0, w - 80 - 56, h, juce::Justification::centredLeft, true);
        g.setColour(faint);g.setFont(font(11.f));
        g.drawText(juce::String(f.count), w - 60, 0, 50, h, juce::Justification::centredRight);
    };
    query.onReturnKey = [this] { if (page == Page::jam) generateJam(); else searchNow(true); };
    query.onEscapeKey = [this] { if (page == Page::browse) table.grabKeyboardFocus(); else grabKeyboardFocus(); };
    for (auto* c : {&localChip, &allChip, &oneShotChip, &loopChip, &soundChip, &loopToggle, &autoToggle}) {
        setStyle(*c, "chip");addAndMakeVisible(*c);
    }
    for (auto* c : {&allChip, &oneShotChip, &loopChip}) c->setRadioGroupId(2);
    for (auto* c : {&localChip, &loopToggle, &autoToggle}) c->setClickingTogglesState(true);
    localChip.setToggleState(host.setting("local") != "0", juce::dontSendNotification);
    localChip.setTooltip("Only show samples available on this machine");
    localChip.onClick = [this] { host.setting("local", localChip.getToggleState() ? "1" : "0");searchNow(true); };
    allChip.onClick = [this] { setTypeFilter(""); };
    oneShotChip.onClick = [this] { setTypeFilter("oneshot"); };
    loopChip.onClick = [this] { setTypeFilter("loop"); };
    typeFilter = host.setting("type");
    soundFilter = host.setting("sound");
    (typeFilter == "oneshot" ? oneShotChip : typeFilter == "loop" ? loopChip : allChip).setToggleState(true, juce::dontSendNotification);
    soundChip.onClick = [this] { showSoundMenu(); };
    soundChip.setButtonText((soundFilter.empty() ? juce::String("Any sound") : soundLabel(soundFilter)) + "  \xe2\x96\xbe"_u);
    soundChip.setToggleState(!soundFilter.empty(), juce::dontSendNotification);
    for (auto* c : {&savedChip, &similarChip}) {setStyle(*c, "chip");addChildComponent(*c);}
    savedChip.setButtonText("Saved  \xe2\x96\xbe"_u);
    savedChip.setTooltip("Favourites and saved searches");
    savedChip.onClick = [this] { showSavedMenu(); };
    similarChip.setToggleState(true, juce::dontSendNotification);
    similarChip.setTooltip("Showing the closest sounds first; click to go back to your search");
    similarChip.onClick = [this] { clearSimilar(); };

    // Browse table
    addAndMakeVisible(table);
    table.setModel(this);
    table.setRowHeight(30);
    table.setHeaderHeight(28);
    table.setOutlineThickness(0);
    table.setMultipleSelectionEnabled(false);
    table.getViewport()->setScrollBarsShown(true, false);
    auto& header = table.getHeader();
    header.addColumn("", 9, 30, 30, 30, juce::TableHeaderComponent::visible);
    header.addColumn("Name", 1, 300, 120);
    header.addColumn("Sound", 2, 96, 60);
    header.addColumn("Type", 3, 80, 50);
    header.addColumn("Key", 4, 88, 50);
    header.addColumn("Root", 5, 54, 40);
    header.addColumn("BPM", 6, 54, 40);
    header.addColumn("Length", 7, 68, 50);
    header.addColumn("Format", 8, 96, 60);

    // Preview strip
    for (juce::Component* c : {(juce::Component*)&waveform, (juce::Component*)&playButton, (juce::Component*)&volume,
                               (juce::Component*)&addPadButton, (juce::Component*)&buildButton, (juce::Component*)&insertButton})
        addAndMakeVisible(c);
    waveform.onClick = [this] { audition(selection()); };
    playButton.onClick = [this] { togglePreview(); };
    loopToggle.setToggleState(host.setting("loop") == "1", juce::dontSendNotification);
    loopToggle.setTooltip("Loop the preview");
    loopToggle.onClick = [this] {
        host.setting("loop", loopToggle.getToggleState() ? "1" : "0");
        if (!playingFile.empty()) audition(selection());
    };
    autoToggle.setToggleState(host.setting("autoPlay") != "0", juce::dontSendNotification);
    autoToggle.setTooltip("Preview each sample as it is selected");
    autoToggle.onClick = [this] { host.setting("autoPlay", autoToggle.getToggleState() ? "1" : "0"); };
    volume.setRange(0.0, 1.0, .01);
    volume.setSliderStyle(juce::Slider::LinearHorizontal);
    volume.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    volume.setValue(host.setting("volume").empty() ? .75 : juce::String(host.setting("volume")).getDoubleValue(), juce::dontSendNotification);
    volume.setTooltip("Preview level");
    volume.onValueChange = [this] { host.setPreviewVolume(volume.getValue()); };
    volume.onDragEnd = [this] { host.setting("volume", ss(juce::String(volume.getValue(), 2))); };
    for (auto* b : {&similarButton, &sliceButton}) addAndMakeVisible(*b);
    similarButton.setTooltip("Sounds like this one, closest first (S)");
    similarButton.onClick = [this] { if (auto s = selection()) findSimilar(*s); };
    sliceButton.setTooltip("Cut this loop into a kit on the Slice page");
    sliceButton.onClick = [this] { if (auto s = selection()) sliceLoop(*s); };
    addPadButton.setButtonText("Add to pad  \xe2\x96\xbe"_u);
    addPadButton.setTooltip("Put on a kit or jam pad; the menu shows what each pad holds (P)");
    addPadButton.onClick = [this] { if (auto s = selection(); s && !s->file.empty()) showPadMenu(*s, &addPadButton); };
    buildButton.setTooltip("New track with one RS5K playing this sample");
    buildButton.onClick = [this] { buildSelection(); };
    setStyle(insertButton, "primary");
    insertButton.setTooltip("Insert at the edit cursor on the selected track (Return)");
    insertButton.onClick = [this] { insertSelection(); };

    // Instruments
    addAndMakeVisible(candidateList);
    candidateList.setModel(&candidateModel);
    candidateList.setRowHeight(52);
    candidateModel.rows = [this] { return (int)candidates.size(); };
    candidateModel.selected = [this](int) { mapping.reset();mappingFor.clear();requestMapping();updateMapping();updateSelection(); };
    candidateModel.returnKey = [this](int) { buildCandidate(); };
    candidateModel.paint = [this](juce::Graphics& g, int row, int w, int h, bool on) {
        if (row < 0 || row >= (int)candidates.size()) return;
        const auto& c = candidates[(size_t)row];
        if (on) g.fillAll(accent.withAlpha(.13f));
        g.setColour(hairline);g.fillRect(0, h - 1, w, 1);
        auto icon = juce::Rectangle<float>(16.f, (h - 30) / 2.f, 30.f, 30.f);
        g.setColour(well);g.fillRoundedRectangle(icon, 7.f);
        g.setColour(on ? accent : faint);
        for (int i = 0; i < 4; ++i)
            g.drawRoundedRectangle(juce::Rectangle<float>(icon.getX() + 8 + (i % 2) * 8, icon.getY() + 8 + (i / 2) * 8, 6, 6), 1.5f, 1.2f);
        const bool complete = !c.samples.empty() && c.available == (int)c.samples.size();
        auto countText = complete ? juce::String((int)c.samples.size())
                                  : juce::String(c.available) + "/" + juce::String((int)c.samples.size());
        g.setFont(font(12.5f));g.setColour(complete ? ink.withAlpha(.85f) : warn);
        g.drawText(countText, w - 74, 0, 60, h, juce::Justification::centredRight);
        const auto badge = modeLabel(c.mode);
        g.setFont(font(10.5f));
        const int bw = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), badge) + 14;
        const int narrowList = w < 340;
        if (!narrowList) {
            g.setColour(raised);g.fillRoundedRectangle((float)(w - 82 - bw), (h - 20) / 2.f, (float)bw, 20.f, 4.f);
            g.setColour(muted);g.drawText(badge, w - 82 - bw, (h - 20) / 2, bw, 20, juce::Justification::centred);
        }
        const int textRight = w - 90 - (narrowList ? 0 : bw);
        g.setColour(ink);g.setFont(font(13.f, true));
        g.drawText(text(c.name), 58, 9, textRight - 58, 18, juce::Justification::centredLeft, true);
        g.setColour(faint);g.setFont(font(11.5f));
        g.drawText(folderOf(c), 58, 27, textRight - 58, 16, juce::Justification::centredLeft, true);
    };
    addAndMakeVisible(regionList);
    regionList.setModel(&regionModel);
    regionList.setRowHeight(28);
    regionModel.rows = [this] { auto* c = selectedCandidate(); return c ? (int)c->samples.size() : 0; };
    regionModel.selected = [this](int row) {
        int low = -1, high = -2;
        if (auto* c = selectedCandidate(); c && mapping && mappingFor == c->id && row >= 0 && row < (int)c->samples.size())
            for (auto& r : mapping->regions)
                if (r.path == c->samples[(size_t)row].file) {low = low < 0 ? r.low : std::min(low, r.low);high = std::max(high, r.high);}
        keyMap.setHighlight(low, high);
        updateSelection(autoToggle.getToggleState());
    };
    regionModel.doubleClicked = [this](int, const juce::MouseEvent&) { audition(selection()); };
    regionModel.paint = [this](juce::Graphics& g, int row, int w, int h, bool on) {
        auto* c = selectedCandidate();
        if (!c || row < 0 || row >= (int)c->samples.size()) return;
        const auto& s = c->samples[(size_t)row];
        if (on) g.fillAll(accent.withAlpha(.13f));
        g.setColour(hairline);g.fillRect(0, h - 1, w, 1);
        if (!playingFile.empty() && s.file == playingFile) drawIcon(g, Icon::play, {6.f, (h - 10) / 2.f, 10.f, 10.f}, accent);
        juce::String note = "–"_u;
        if (mapping && mappingFor == c->id)
            for (auto& r : mapping->regions)
                if (r.path == s.file)
                    note = r.low == r.high ? juce::String(r.low) + "  " + noteName(r.low) : noteName(r.low) + "–"_u + noteName(r.high);
        g.setFont(font(12.f));
        g.setColour(muted);g.drawText(note, 24, 0, 74, h, juce::Justification::centredLeft);
        g.setColour(s.file.empty() ? faint : ink.withAlpha(.9f));
        g.drawText(text(s.name), 100, 0, w - 100 - 170, h, juce::Justification::centredLeft, true);
        dot(g, (float)w - 166, h / 2.f, soundColour(s.instrument));
        g.setColour(muted);g.drawText(soundLabel(s.instrument), w - 154, 0, 80, h, juce::Justification::centredLeft);
        g.drawText(s.file.empty() ? juce::String("Offline") : lengthLabel(s.duration), w - 70, 0, 60, h, juce::Justification::centredRight);
    };
    addAndMakeVisible(keyMap);
    addAndMakeVisible(gmSwitch);
    gmSwitch.setToggleState(host.setting("generalMidi") == "1", juce::dontSendNotification);
    gmSwitch.setTooltip("Load into pads places recognised drums on General MIDI notes");
    loadPadsButton.setTooltip("Open this patch's sounds on the Kits pads");
    gmSwitch.onClick = [this] { host.setting("generalMidi", gmSwitch.getToggleState() ? "1" : "0"); };
    addAndMakeVisible(loadPadsButton);
    loadPadsButton.onClick = [this] { loadCandidateIntoPads(); };
    setStyle(buildInstrumentButton, "primary");
    addAndMakeVisible(buildInstrumentButton);
    buildInstrumentButton.onClick = [this] { buildCandidate(); };

    // Kits
    addAndMakeVisible(kitSampleList);
    kitSampleList.setModel(&kitSampleModel);
    kitSampleList.setRowHeight(30);
    kitSampleModel.rows = [this] {
        return side == Side::folders ? (int)folderRows.size() : side == Side::unplaced ? (int)unassigned.size() : (int)samples.size();
    };
    kitSampleModel.drag = [this](int row) -> juce::var {
        if (side == Side::unplaced) return row >= 0 && row < (int)unassigned.size() ? juce::var("unplaced:" + juce::String(row)) : juce::var();
        if (side == Side::folders) return {};
        return row >= 0 && row < (int)samples.size() && !samples[(size_t)row].file.empty() ? juce::var(text(samples[(size_t)row].file)) : juce::var();
    };
    kitSampleModel.selected = [this](int row) {
        if (side == Side::folders) {
            if (row >= 0 && row < (int)folderRows.size()) {
                const auto& f = folders[(size_t)folderRows[(size_t)row]];
                selectedFolder = f.library + '\x1f' + f.path;
            }
            const auto* f = currentFolder();
            loadFolderButton.setEnabled(f && f->complete && f->local > 0);
            randomHereButton.setEnabled(f && f->local > 0);
            return;
        }
        // Unplaced samples always play on selection: finding where each belongs is the point of the list.
        if (side == Side::unplaced) {if (row >= 0 && row < (int)unassigned.size()) audition(unassigned[(size_t)row]);return;}
        if (autoToggle.getToggleState() && row >= 0 && row < (int)samples.size()) audition(samples[(size_t)row]);
    };
    kitSampleModel.returnKey = [this](int row) {
        if (side == Side::folders) {if (auto* f = currentFolder()) activateFolder(*f);return;}
        if (side == Side::unplaced) {placeUnplaced(row);return;}
        if (row >= 0 && row < (int)samples.size() && !samples[(size_t)row].file.empty())
            assignPad(selectedPad, samples[(size_t)row], pads[(size_t)selectedPad] ? "Replaced pad with" : "Assigned");
    };
    kitSampleModel.doubleClicked = [this](int row, const juce::MouseEvent&) { kitSampleModel.returnKey(row); };
    kitSampleModel.clicked = [this](int row, const juce::MouseEvent& e) { if (side == Side::folders) toggleFolderAt(row, e.x); };
    kitSampleModel.paint = [this](juce::Graphics& g, int row, int w, int h, bool on) {
        if (on) g.fillAll(accent.withAlpha(.13f));
        g.setColour(hairline);g.fillRect(0, h - 1, w, 1);
        if (side == Side::folders) {paintFolderRow(g, row, w, h);return;}
        const bool loose = side == Side::unplaced;
        const auto& list = loose ? unassigned : samples;
        if (row < 0 || row >= (int)list.size()) return;
        const auto& s = list[(size_t)row];
        dot(g, 14.f, h / 2.f, soundColour(s.instrument));
        int right = w - 10;
        if (loose) {
            g.setFont(font(11.f));g.setColour(faint);
            juce::String detail = soundLabel(s.instrument);
            if (s.duration) detail << "  \xc2\xb7  "_u << juce::String(*s.duration, *s.duration < 10 ? 2 : 1) << " s";
            g.drawText(detail, right - 120, 0, 120, h, juce::Justification::centredRight, true);
            right -= 126;
        } else {
            int onPad = -1;
            for (int n = 0; n < 128; ++n) if (pads[(size_t)n] && pads[(size_t)n]->file == s.file && !s.file.empty()) {onPad = n;break;}
            g.setFont(font(11.f));g.setColour(accent);
            if (onPad >= 0) {g.drawText("pad " + juce::String(onPad), right - 46, 0, 46, h, juce::Justification::centredRight);right -= 50;}
        }
        g.setFont(font(12.5f));g.setColour(s.file.empty() ? faint : ink.withAlpha(.9f));
        g.drawText(text(s.name), 28, 0, right - 28, h, juce::Justification::centredLeft, true);
    };
    for (auto* b : {&sideSamples, &sideFolders, &sideUnplaced}) {setStyle(*b, "tab");b->setRadioGroupId(5);addAndMakeVisible(*b);}
    sideSamples.setToggleState(true, juce::dontSendNotification);
    sideSamples.onClick = [this] { setSide(Side::samples); };
    sideFolders.onClick = [this] { setSide(Side::folders); };
    sideUnplaced.onClick = [this] { setSide(Side::unplaced); };
    sideSamples.setTooltip("Your search results");
    sideFolders.setTooltip("Folders of drum hits in your library; the search box filters them");
    sideUnplaced.setTooltip("Samples a kit load could not give a note");
    for (auto* b : {&loadFolderButton, &randomHereButton, &fillEmptyButton, &unplacedButton}) addChildComponent(*b);
    loadFolderButton.setTooltip("Load this folder's hits onto the pads (Return)");
    loadFolderButton.onClick = [this] { if (auto* f = currentFolder()) activateFolder(*f); };
    randomHereButton.setTooltip("Pick a kick, snare, hats and more from this folder and everything below it");
    randomHereButton.onClick = [this] { if (auto* f = currentFolder()) randomFromFolder(*f); };
    fillEmptyButton.setTooltip("Put the unplaced samples on empty pads, in order");
    fillEmptyButton.onClick = [this] { fillEmptyPads(); };
    unplacedButton.onClick = [this] { showUnplacedMenu(); };
    addAndMakeVisible(kitName);
    setStyle(kitName, "bare");
    kitName.setFont(font(17.f, true));
    kitName.setIndents(6, 4);
    kitName.setTextToShowWhenEmpty("Kit name", faint);
    kitName.setText(host.setting("kitName").empty() ? juce::String("New kit") : text(host.setting("kitName")), false);
    kitName.onTextChange = [this] { host.setting("kitName", ss(kitName.getText()));resized();repaint(); };
    kitName.onReturnKey = kitName.onEscapeKey = [this] { grabKeyboardFocus(); };
    for (auto* b : {&padsLayout, &gmLayout}) {setStyle(*b, "tab");b->setRadioGroupId(3);addAndMakeVisible(*b);}
    (host.setting("kitLayout") == "gm" ? gmLayout : padsLayout).setToggleState(true, juce::dontSendNotification);
    padsLayout.onClick = [this] { host.setting("kitLayout", "pads");updatePads();resized(); };
    gmLayout.onClick = [this] { host.setting("kitLayout", "gm");updatePads();resized(); };
    padsLayout.setTooltip("Sixteen pads; page through the MIDI range with the arrows");
    gmLayout.setTooltip("All General MIDI drum notes, grouped by kind");
    for (auto* b : {&bankDown, &bankUp}) addAndMakeVisible(*b);
    bankDown.onClick = [this] { bankStart = std::max(0, bankStart - 16);updatePads(); };
    bankUp.onClick = [this] { bankStart = std::min(112, bankStart + 16);updatePads(); };
    addAndMakeVisible(padView);
    padView.setViewedComponent(&padGrid, false);
    padView.setScrollBarsShown(true, false);
    padGrid.sampleAt = [this](int n) -> const Sample* { return n >= 0 && n < 128 && pads[(size_t)n] ? &*pads[(size_t)n] : nullptr; };
    padGrid.labelFor = [this](int n) { return padLabel(n); };
    padGrid.onSelect = [this](int n) { selectPad(n, autoToggle.getToggleState()); };
    padGrid.onActivate = [this](int n) { selectPad(n);audition(pads[(size_t)n]); };
    padGrid.onMenu = [this](int n) { showPadContextMenu(n); };
    padGrid.onDrop = [this](int n, const juce::String& d) { dropOnPad(n, d); };
    padGrid.lockedAt = [this](int n) { return n >= 0 && n < 128 && padLocked[(size_t)n]; };
    for (juce::Component* c : {(juce::Component*)&padPlay, (juce::Component*)&padMove, (juce::Component*)&padClear,
                               (juce::Component*)&clearAll, (juce::Component*)&createKit})
        addAndMakeVisible(c);
    padPlay.onClick = [this] { if (!playingFile.empty()) stopPreview(); else audition(pads[(size_t)selectedPad]); };
    padMove.setButtonText("Move…"_u);
    padMove.onClick = [this] { if (auto& p = pads[(size_t)selectedPad]) showPadMenu(*p, &padMove, selectedPad); };
    padClear.onClick = [this] {
        if (!pads[(size_t)selectedPad]) return;
        auto name = text(pads[(size_t)selectedPad]->name);
        pads[(size_t)selectedPad].reset();padLocked[(size_t)selectedPad] = false;padRole[(size_t)selectedPad].clear();updatePads();setStatus("Cleared pad " + juce::String(selectedPad) + " (" + name + ")");
    };
    padClear.setTooltip("Clear the selected pad (Delete)");
    clearAll.onClick = [this] {
        for (auto& p : pads) p.reset();
        padLocked = {};padRole = {};
        unassigned.clear();updatePads();setStatus("Cleared all pads");
    };
    for (auto* b : {&suggestButton, &rerollKit}) addAndMakeVisible(*b);
    suggestButton.setButtonText("Random kit");
    suggestButton.setTooltip("A kick, snare, hats and more: from the folder chosen under Folders, your search under Samples, or a random pack (Shift+R rerolls)");
    suggestButton.onClick = [this] {
        if (!kitSampleList.isVisible()) {showSuggestMenu();return;}
        if (side == Side::folders)
            if (auto* f = currentFolder()) {randomFromFolder(*f);return;}
        // With a search on the Samples list, from the results; otherwise from a random pack.
        suggestKit(side == Side::samples && searchWords(query.getText()).isNotEmpty());
    };
    rerollKit.setTooltip("New samples on every unlocked pad from the same suggestions (Shift+R). L locks a pad.");
    rerollKit.onClick = [this] {
        if (kitPool.roles.empty()) {suggestKit();return;}
        applyKitPool(false);
    };
    setStyle(createKit, "primary");
    setStyle(exportButton, "primary");
    addAndMakeVisible(exportButton);
    createKit.setConnectedEdges(juce::Button::ConnectedOnRight);
    exportButton.setConnectedEdges(juce::Button::ConnectedOnLeft);
    exportButton.setButtonText("\xe2\x96\xbe"_u);
    exportButton.setTooltip("One track, or a folder with a track per pad");
    exportButton.onClick = [this] { showExportMenu(); };
    createKit.onClick = [this] { createKitNow(); };
    createKit.setButtonText(host.setting("kitExport") == "tracks" ? "Create kit tracks" : "Create kit track");

    // Jam
    addAndMakeVisible(jamBpm);
    jamBpm.setFont(font(13.5f));jamBpm.setIndents(10, 8);
    jamBpm.setInputRestrictions(14, "0123456789.- ");
    jamBpm.setTextToShowWhenEmpty("Any tempo", faint);
    jamBpm.setTooltip("BPM, e.g. 120, or a range such as 118-124 to pick one tempo inside it. Empty picks one at random.");
    jamBpm.setText(text(host.setting("jamBpm")), false);
    jamBpm.onTextChange = [this] {
        host.setting("jamBpm", ss(jamBpm.getText()));
        searchAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
    };
    jamBpm.onReturnKey = [this] { generateJam(); };
    addAndMakeVisible(jamKey);
    jamKey.addItem("Any key", 1);
    jamKey.addItemList(keyNames(), 2);
    jamKey.setSelectedItemIndex(std::max(0, keyNames().indexOf(text(host.setting("jamKey"))) + 1), juce::dontSendNotification);
    jamKey.setTooltip("Tonal loops are in this key or its relative major or minor");
    jamKey.onChange = [this] {
        host.setting("jamKey", jamKeyText());
        refreshJamRows();repaint();
    };
    for (auto* b : {&generateButton, &rerollJam, &createJam}) addAndMakeVisible(*b);
    generateButton.setTooltip("Choose loops for every unlocked pad (G)");
    generateButton.onClick = [this] { generateJam(); };
    rerollJam.setTooltip("Other loops on unlocked pads at the same tempo and key (Shift+R). L locks a pad.");
    rerollJam.onClick = [this] { if (jamPool.roles.empty()) generateJam(); else applyJamPool(false); };
    setStyle(createJam, "primary");
    createJam.setTooltip("New track with one RS5K per loop, in one undo step");
    createJam.onClick = [this] { createJamTrack(); };
    addChildComponent(jamList);
    jamList.setModel(&jamListModel);
    jamList.setRowHeight(30);
    jamListModel.rows = [this] { return jamSide == JamSide::folders ? (int)folderRows.size() : (int)jamRows.size(); };
    jamListModel.drag = [this](int row) -> juce::var {
        const auto* s = jamSide == JamSide::loops ? jamRowSample(row) : nullptr;
        return s && !s->file.empty() ? juce::var(text(s->file)) : juce::var();
    };
    jamListModel.selected = [this](int row) {
        if (jamSide == JamSide::folders) {
            if (row >= 0 && row < (int)folderRows.size()) {
                const auto& f = folders[(size_t)folderRows[(size_t)row]];
                selectedFolder = f.library + '\x1f' + f.path;
            }
            const auto* f = currentFolder();
            jamHereButton.setEnabled(f && f->local > 0);
            return;
        }
        if (auto* s = jamRowSample(row); s && autoToggle.getToggleState()) audition(*s);
    };
    jamListModel.returnKey = [this](int row) {
        if (jamSide == JamSide::folders) {if (auto* f = currentFolder()) setJamSource(*f), generateJam();return;}
        placeOnSlot(row);
    };
    jamListModel.doubleClicked = [this](int row, const juce::MouseEvent&) { jamListModel.returnKey(row); };
    jamListModel.clicked = [this](int row, const juce::MouseEvent& e) { if (jamSide == JamSide::folders) toggleFolderAt(row, e.x); };
    jamListModel.paint = [this](juce::Graphics& g, int row, int w, int h, bool on) {
        if (on) g.fillAll(accent.withAlpha(.13f));
        g.setColour(hairline);g.fillRect(0, h - 1, w, 1);
        if (jamSide == JamSide::folders) {paintFolderRow(g, row, w, h);return;}
        const auto* s = jamRowSample(row);
        if (!s) return;
        // Loops that would not play in time or in key with the pads say why, dimmed.
        const auto misfit = jamMisfitFor(*s);
        dot(g, 14.f, h / 2.f, soundColour(s->instrument).withAlpha(misfit.isEmpty() ? 1.f : .45f));
        juce::String detail = bpmLabel(s->bpm);
        if (!s->key.empty()) detail << "  \xc2\xb7  "_u << text(s->key);
        g.setFont(font(11.f));g.setColour(faint);
        g.drawText(detail, w - 104, 0, 96, h, juce::Justification::centredRight, true);
        g.setFont(font(12.5f));
        g.setColour(s->file.empty() ? faint : misfit.isEmpty() ? ink.withAlpha(.9f) : muted.withAlpha(.75f));
        g.drawText(text(s->name), 28, 0, w - 28 - 110, h, juce::Justification::centredLeft, true);
    };
    for (auto* b : {&jamSideLoops, &jamSideFolders}) {setStyle(*b, "tab");b->setRadioGroupId(6);addChildComponent(*b);}
    jamSideLoops.setToggleState(true, juce::dontSendNotification);
    jamSideLoops.onClick = [this] { setJamSide(JamSide::loops); };
    jamSideFolders.onClick = [this] { setJamSide(JamSide::folders); };
    jamSideLoops.setTooltip("Loops matching the search, tempo, key and folder; double-click or drag one onto a pad");
    jamSideFolders.setTooltip("Folders of loops; choose one to generate jams from it");
    addChildComponent(jamHereButton);
    setStyle(jamHereButton, "primary");
    jamHereButton.setTooltip("Generate jams from this folder and everything below it (Return)");
    jamHereButton.onClick = [this] { if (auto* f = currentFolder()) {setJamSource(*f);generateJam();} };
    addChildComponent(jamSourceChip);
    jamSourceChip.setTooltip("Jams come from this folder; click to use the whole catalogue again");
    jamSourceChip.onClick = [this] { setJamSource(std::nullopt); };
    addAndMakeVisible(jamGrid);
    jamGrid.dragPrefix = "slot:";
    jamGrid.lockRefusesDrop = true;
    jamGrid.emptyText = "Empty";
    jamGrid.sampleAt = [this](int n) -> const Sample* {
        const int i = n - jamFirstNote;
        return i >= 0 && i < jamSlots && jam[(size_t)i] ? &*jam[(size_t)i] : nullptr;
    };
    jamGrid.labelFor = [this](int n) {
        // A filled pad names what it holds, which may be another role when its own ran out.
        const int i = n - jamFirstNote;
        if (i >= 0 && i < jamSlots && jam[(size_t)i]) return roleLabel(sl::jamRole(jam[(size_t)i]->instrument));
        return roleLabel(jamRole(i));
    };
    jamGrid.lockedAt = [this](int n) { const int i = n - jamFirstNote; return i >= 0 && i < jamSlots && jamLocked[(size_t)i]; };
    jamGrid.onSelect = [this](int n) { selectSlot(n - jamFirstNote, autoToggle.getToggleState()); };
    jamGrid.onActivate = [this](int n) { selectSlot(n - jamFirstNote);audition(jam[(size_t)jamSelected]); };
    jamGrid.onDrop = [this](int n, const juce::String& d) { dropOnSlot(n - jamFirstNote, d); };
    jamGrid.onMenu = [this](int n) {
        const int i = n - jamFirstNote;
        juce::PopupMenu menu;
        menu.addItem(1, "Preview", jam[(size_t)i].has_value());
        menu.addItem(2, "Reroll", !jamPool.roles.empty() && !jamLocked[(size_t)i]);
        menu.addItem(5, "Similar loop (S)", padSimilarAllowed(jam[(size_t)i]) && !jamLocked[(size_t)i]);
        menu.addItem(3, jamLocked[(size_t)i] ? "Unlock" : "Lock", jam[(size_t)i].has_value());
        menu.addItem(4, "Clear", jam[(size_t)i].has_value());
        menu.showMenuAsync(juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<Browser>(this), i](int choice) {
            if (!safe) return;
            if (choice == 1) safe->audition(safe->jam[(size_t)i]);
            if (choice == 2) safe->rerollSlot(i);
            if (choice == 3) {safe->jamLocked[(size_t)i] = !safe->jamLocked[(size_t)i];safe->updateJam();}
            if (choice == 5) safe->similarForPad(true, i);
            if (choice == 4) {safe->jam[(size_t)i].reset();safe->jamLocked[(size_t)i] = false;safe->updateJam();}
        });
    };
    {
        std::vector<int> notes;
        for (int i = 0; i < jamSlots; ++i) notes.push_back(jamFirstNote + i);
        jamGrid.setSections({{"", notes}}, true);
    }

    // Slice
    slicer = std::make_unique<SlicePage>(host, formats, thumbnailCache);
    addChildComponent(*slicer);
    slicer->onRequest = [this](std::vector<std::string> args) { schedule(Task::slice, std::move(args)); };
    slicer->onAudition = [this](const Sample& slice) { audition(slice); };
    slicer->onTone = [this](const std::string& file) {
        std::string error;
        if (!host.preview(file, volume.getValue(), false, error)) {setStatus(text(error), true);return;}
        playingFile = file;
    };
    slicer->onCreate = [this](const Plan& plan, bool tracks) {
        create(plan, tracks, "Created \xe2\x80\x9c"_u + text(plan.name) + "\xe2\x80\x9d ("_u + juce::String((int)plan.regions.size()) + " pads"
                                 + (plan.pattern.empty() ? juce::String(")") : ", " + juce::String((int)plan.pattern.size()) + "-note pattern at the edit cursor)"));
    };
    slicer->onLoadPads = [this](std::vector<std::pair<int, Sample>> loaded, const std::string& name) {
        for (auto& p : pads) p.reset();
        padLocked = {};padRole = {};unassigned.clear();kitPool = {};kitCursor.clear();
        for (auto& [note, sample] : loaded) pads[(size_t)note] = sample;
        kitName.setText(text(name), true);
        selectedPad = loaded.empty() ? 36 : loaded.front().first;
        bankStart = std::clamp(36 + (int)std::floor((selectedPad - 36) / 16.0) * 16, 0, 112);
        changePage(Page::kits);
        setStatus("Loaded " + juce::String((int)loaded.size()) + " slices onto the pads");
    };
    slicer->onStatus = [this](const juce::String& message, bool isError) { setStatus(message, isError); };
    addChildComponent(sliceList);
    sliceList.setModel(&sliceListModel);
    sliceList.setRowHeight(30);
    sliceListModel.rows = [this] { return (int)samples.size(); };
    sliceListModel.selected = [this](int row) {
        if (row >= 0 && row < (int)samples.size() && !samples[(size_t)row].file.empty()) {
            stopPreview();
            slicer->setLoop(samples[(size_t)row]);
            sliceList.repaint();
        }
    };
    sliceListModel.paint = [this](juce::Graphics& g, int row, int w, int h, bool on) {
        if (row < 0 || row >= (int)samples.size()) return;
        const auto& s = samples[(size_t)row];
        const bool current = slicer->loop() && slicer->loop()->id == s.id;
        if (on || current) g.fillAll(accent.withAlpha(.13f));
        g.setColour(hairline);g.fillRect(0, h - 1, w, 1);
        dot(g, 14.f, h / 2.f, soundColour(s.instrument));
        g.setFont(font(11.f));g.setColour(faint);
        g.drawText(bpmLabel(s.bpm), w - 52, 0, 44, h, juce::Justification::centredRight, true);
        g.setFont(font(12.5f));g.setColour(s.file.empty() ? faint : ink.withAlpha(.9f));
        g.drawText(text(s.name), 28, 0, w - 28 - 58, h, juce::Justification::centredLeft, true);
    };

    // Map
    addChildComponent(mapList);
    mapList.setModel(&mapListModel);
    mapList.setRowHeight(30);
    mapListModel.rows = [this] { return (int)samples.size(); };
    mapListModel.selected = [this](int row) {
        if (row >= 0 && row < (int)samples.size()) {mapTrail.clear();mapAround(samples[(size_t)row]);}
    };
    mapListModel.paint = [this](juce::Graphics& g, int row, int w, int h, bool on) {
        if (row < 0 || row >= (int)samples.size()) return;
        const auto& s = samples[(size_t)row];
        const bool current = mapView.map() && mapView.map()->seed.sample.id == s.id;
        if (on || current) g.fillAll(accent.withAlpha(.13f));
        g.setColour(hairline);g.fillRect(0, h - 1, w, 1);
        dot(g, 14.f, h / 2.f, soundColour(s.instrument));
        g.setFont(font(11.f));g.setColour(faint);
        g.drawText(s.type == "loop" ? bpmLabel(s.bpm) : juce::String(), w - 52, 0, 44, h, juce::Justification::centredRight, true);
        g.setFont(font(12.5f));g.setColour(s.file.empty() ? faint : ink.withAlpha(.9f));
        g.drawText(text(s.name), 28, 0, w - 28 - 58, h, juce::Justification::centredLeft, true);
    };
    addChildComponent(mapView);
    mapView.onPlay = [this](const Sample& s) { audition(s);repaint(mapInfoArea); };
    mapView.onSeed = [this](const Sample& s) { mapAround(s); };
    mapView.onPicked = [this](std::vector<int> picked) {
        mapPads.setEnabled(!picked.empty());
        setStatus(picked.empty() ? juce::String("No sounds along that line: draw closer to them")
                                 : "Picked " + juce::String((int)picked.size()) + (picked.size() == 1 ? " sound" : " sounds") + " in order  \xc2\xb7  Put on kit pads to use them"_u);
        repaint(mapInfoArea);
    };
    mapView.onMenu = [this](const Sample& s) {
        juce::PopupMenu menu;
        const bool local = !s.file.empty();
        menu.addItem(1, "Hear it", local);
        menu.addItem(2, "Map the sounds around it", true);
        menu.addItem(3, "Put on kit pad " + juce::String(selectedPad) + (pads[(size_t)selectedPad] ? " (replacing it)" : ""), local);
        menu.addItem(4, "Insert on track", local);
        menu.addItem(5, s.favourite ? "Remove from favourites" : "Add to favourites");
        menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe = juce::Component::SafePointer<Browser>(this), s](int choice) {
            if (!safe) return;
            if (choice == 1) safe->audition(s);
            if (choice == 2) safe->mapAround(s);
            if (choice == 3) {
                safe->pads[(size_t)safe->selectedPad] = s;safe->padLocked[(size_t)safe->selectedPad] = true;safe->updatePads();
                safe->setStatus("Put " + text(s.name) + " on pad " + juce::String(safe->selectedPad));
            }
            if (choice == 4) {
                std::string error;
                if (safe->host.insertAudio(s.file, error)) safe->setStatus("Inserted " + text(s.name));
                else safe->setStatus(text(error), true);
            }
            if (choice == 5) safe->toggleFavourite(s);
        });
    };
    for (auto* b : {&mapBack, &mapPads}) addChildComponent(*b);
    setStyle(mapPads, "primary");
    mapPads.setEnabled(false);
    mapPads.setTooltip("The sounds you drew across, in order, onto the empty kit pads");
    mapPads.onClick = [this] { mapToPads(); };
    mapBack.setTooltip("Back to the sound the map was around before (Backspace)");
    mapBack.onClick = [this] {
        if (mapTrail.size() < 2) return;
        mapTrail.pop_back();
        mapAround(mapTrail.back(), false);
    };

    worker = std::thread([this] { workerLoop(); });
    schedule(Task::saved, {"saved", "list"});
    setSize(1120, 720);
    updatePads();
    changePage(Page::browse);
    startTimerHz(30);
}
Browser::~Browser() {
    stopTimer();
    jamGrid.sampleAt = nullptr;padGrid.sampleAt = nullptr;
    table.setModel(nullptr);candidateList.setModel(nullptr);regionList.setModel(nullptr);kitSampleList.setModel(nullptr);jamList.setModel(nullptr);
    sliceList.setModel(nullptr);mapList.setModel(nullptr);
    host.stop();
    {
        std::lock_guard lock(mutex);
        shuttingDown = true;cancel = true;queue.clear();
    }
    cv.notify_all();
    if (worker.joinable()) worker.join();
    cancelPendingUpdate();
    query.removeKeyListener(&queryKeys);
    tagList.setModel(nullptr);
    setLookAndFeel(nullptr);
}

// ----- Worker -------------------------------------------------------------------
void Browser::schedule(Task task, std::vector<std::string> args, std::string name, std::string candidate, bool kit,
                       std::vector<Sample> kitSamples) {
    const int ch = channel(task);
    Work work{task, ++generations[(size_t)ch], config, std::move(args), std::move(name), std::move(candidate), kit, std::move(kitSamples)};
    {
        std::lock_guard lock(mutex);
        std::erase_if(queue, [&](const Work& w) { return channel(w.task) == ch; });
        if (running == ch) cancel = true;
        queue.push_back(std::move(work));
    }
    busy[(size_t)ch] = true;
    if (task == Task::build) setStatus("Preparing instrument…"_u);
    if (task == Task::loadKit) setStatus("Loading kit…"_u);
    if (task == Task::kitRandom) setStatus("Choosing a kit…"_u);
    if (task == Task::jam) setStatus("Choosing loops…"_u);
    cv.notify_one();
    repaint();
}
void Browser::workerLoop() {
    for (;;) {
        Work work;
        {
            std::unique_lock lock(mutex);
            cv.wait(lock, [this] { return shuttingDown || !queue.empty(); });
            if (shuttingDown) return;
            work = std::move(queue.front());queue.pop_front();
            running = channel(work.task);cancel = false;
        }
        Reply result;
        result.work = work;
        try {
            const bool slow = work.task == Task::build || work.task == Task::loadKit || work.task == Task::mapping || work.task == Task::kitFolders
                              || work.task == Task::slice || work.task == Task::similar || work.task == Task::padSimilar;
            auto proc = runProcess(command(work.cfg, work.args), cancel,
                                   work.task == Task::analyze || work.task == Task::copy ? std::chrono::seconds(300)
                                   : slow ? std::chrono::seconds(60) : std::chrono::seconds(30));
            // copy exits 2 when some files were missing, and still says what it copied.
            if (work.task == Task::copy && proc.exitCode == 2 && !proc.output.empty()) proc.exitCode = 0;
            if (proc.exitCode != 0) throw std::runtime_error(proc.error.empty() ? "SampleLib returned an error" : proc.error);
            if (work.task == Task::search) result.samples = parseSamples(proc.output);
            else if (work.task == Task::discover || work.task == Task::kitFolders) result.candidates = parseCandidates(proc.output);
            else if (work.task == Task::kitRandom || work.task == Task::jam) result.pool = parsePool(proc.output);
            else if (work.task == Task::kitTree) result.folders = parseFolders(proc.output);
            else if (work.task == Task::facets) result.facets = parseFacets(proc.output);
            else if (work.task == Task::slice) result.slicing = parseSlicing(proc.output);
            else if (work.task == Task::similar || work.task == Task::padSimilar) result.similar = parseSimilar(proc.output);
            else if (work.task == Task::analyze) result.analysis = parseAnalysis(proc.output);
            else if (work.task == Task::saved) result.saved = parseSaved(proc.output);
            else if (work.task == Task::favourite) result.one = parseSample(proc.output);
            else if (work.task == Task::copy) result.copies = parseCopies(proc.output);
            else if (work.task == Task::map) result.soundMap = parseMap(proc.output);
            else result.plan = parsePlan(proc.output, work.name, work.kit);
        } catch (const std::exception& e) {result.error = e.what();}
        std::lock_guard lock(mutex);
        running = -1;
        if (shuttingDown) return;
        replies.push_back(std::move(result));
        // Wake the UI now: the timer runs slowly while REAPER is in the background.
        triggerAsyncUpdate();
    }
}
void Browser::timerCallback() {
    if (searchAt.time_since_epoch().count() != 0 && std::chrono::steady_clock::now() >= searchAt) searchNow();
    deliver();
    if (!playingFile.empty()) {
        const double position = host.previewPosition();
        if (page == Page::slice) slicer->setPosition(position);
        if (position < 0) {
            playingFile.clear();
            startTimerHz(30);
            playButton.setIcon(Icon::play);padPlay.setIcon(Icon::play);
            waveform.setPosition(-1);table.repaint();regionList.repaint();padGrid.repaint();jamGrid.repaint();
        } else waveform.setPosition(waveFile == playingFile ? position : -1);
    }
}
void Browser::deliver() {
    std::vector<Reply> items;
    {
        std::lock_guard lock(mutex);
        items.swap(replies);
    }
    for (auto& r : items) {
        const int ch = channel(r.work.task);
        if (r.work.generation != generations[(size_t)ch]) continue;
        busy[(size_t)ch] = false;
        handle(r);
    }
}
void Browser::handle(Reply& r) {
    if (!r.error.empty()) {
        auto message = text(r.error).trim();
        if (r.work.task == Task::mapping) {updateMapping();return;}
        if (r.work.task == Task::kitFolders) {folderKitsKey.clear();return;}
        if (r.work.task == Task::facets) {facetsKey.clear();return;}
        if (r.work.task == Task::kitTree) foldersKey.clear();
        if (r.work.task == Task::slice) {slicer->sliceFailed(message.upToFirstOccurrenceOf("\n", false, false));return;}
        if (r.work.task == Task::analyze) analysisStarted = false;
        if (r.work.task == Task::map) {
            mapView.setBusy(false);
            if (!mapView.map()) mapView.setMessage(message.upToFirstOccurrenceOf("\n", false, false));
        }
        if (r.work.task == Task::copy) {
            pendingCopy.reset();
            setStatus("Copying failed: " + message.upToFirstOccurrenceOf("\n", false, false), true);
            return;
        }
        setStatus(message.upToFirstOccurrenceOf("\n", false, false), true);
        repaint();
        return;
    }
    switch (r.work.task) {
    case Task::search:
        samples = std::move(r.samples);
        refreshJamRows();
        table.deselectAllRows();table.updateContent();table.getVerticalScrollBar().setCurrentRangeStart(0);
        kitSampleList.deselectAllRows();kitSampleList.updateContent();
        sliceList.updateContent();sliceList.repaint();mapList.updateContent();mapList.repaint();
        similarity.clear();
        setStatus("Ready");updateSelection();repaint();
        break;
    case Task::discover:
        candidates = std::move(r.candidates);
        candidateList.updateContent();
        if (!candidates.empty()) candidateList.selectRow(0);
        else {mapping.reset();updateMapping();}
        setStatus("Ready");updateSelection();repaint();
        break;
    case Task::mapping:
        if (auto* c = selectedCandidate(); c && c->id == r.work.candidate) {
            mapping = std::move(r.plan);mappingFor = r.work.candidate;
            updateMapping();regionList.repaint();
        }
        break;
    case Task::build: {
        create(*r.plan, false, "Created \xe2\x80\x9c"_u + text(r.plan->name) + "\xe2\x80\x9d ("_u + juce::String((int)r.plan->regions.size()) + " RS5K instances)");
        updateSelection();
        break;
    }
    case Task::loadKit:
        if (!loadKitPads(*r.plan, r.work.kitSamples, r.work.name, gmSwitch.getToggleState())) setStatus("This mapping has ranges or shared notes, so it cannot be loaded as pads", true);
        break;
    case Task::kitFolders:
        folderKits = std::move(r.candidates);
        break;
    case Task::kitRandom:
        if (r.pool.roles.empty()) {
            setStatus(r.work.candidate == "folder" ? "No drum hits under \xe2\x80\x9c"_u + text(r.work.name) + "\xe2\x80\x9d on this machine"_u
                      : r.work.name.empty() ? "No pack has enough drum hits for a kit" : "Your search has no drum hits to build a kit from", true);
            break;
        }
        kitPool = std::move(r.pool);kitCursor.clear();
        applyKitPool(true);
        break;
    case Task::kitTree: {
        folders = std::move(r.folders);
        // While searching, open every folder so the matches show.
        if (query.getText().trim().isNotEmpty())
            for (auto& f : folders) if (f.branch) expanded.insert(f.library + '\x1f' + f.path);
        if (folders.size() > 0 && std::count_if(folders.begin(), folders.end(), [](auto& f) { return f.depth == 0; }) == 1)
            expanded.insert(folders.front().library + '\x1f' + folders.front().path);
        rebuildFolderRows();
        repaint();
        break;
    }
    case Task::facets:
        facets = std::move(r.facets);
        updateTagPopup();
        break;
    case Task::slice:
        slicer->setSlicing(std::move(*r.slicing));
        break;
    case Task::similar: {
        if (!similarTo || r.similar.empty() || r.similar.front().id != similarTo->id) break;
        auto& group = r.similar.front();
        if (!group.error.empty()) {setStatus(text(group.error), true);break;}
        samples.clear();similarity.clear();
        for (auto& m : group.matches) {similarity[m.sample.id] = m.similarity;samples.push_back(std::move(m.sample));}
        table.deselectAllRows();table.updateContent();table.getVerticalScrollBar().setCurrentRangeStart(0);
        setStatus(samples.empty() ? "Nothing measured sounds like it yet" : "Closest first to " + text(similarTo->name));
        updateSelection();repaint();
        break;
    }
    case Task::padSimilar: {
        const bool vary = r.work.candidate == "vary";
        for (auto& group : r.similar) {
            std::vector<Sample> list;
            for (auto& m : group.matches) if (!m.sample.file.empty()) list.push_back(m.sample);
            padMatches[group.id] = {list, 0};
        }
        applyPadMatch(r.work.candidate);
        break;
    }
    case Task::analyze: {
        auto& a = r.analysis;
        analysisDone += a.analysed + a.failed;
        if (a.remaining > 0) {
            setStatus("Listening to your library for similar sounds\xe2\x80\xa6 "_u + juce::String(a.total - a.remaining - a.offline)
                      + " of " + juce::String(a.total - a.offline));
            schedule(Task::analyze, {"analyze", "--limit", "300"});
            break;
        }
        // Done: show results that now include everything.
        if (analysisDone > 0 && similarTo) {setStatus("Every sample is measured");findSimilar(*similarTo);}
        break;
    }
    case Task::saved:
        savedSearches = std::move(r.saved);
        break;
    case Task::copy:
        finishCopy(r.copies);
        break;
    case Task::map:
        if (r.soundMap) {
            const auto n = r.soundMap->points.size();
            mapView.setMap(std::move(r.soundMap));
            mapPads.setEnabled(false);
            mapBack.setEnabled(mapTrail.size() > 1);
            mapList.repaint();
            setStatus(n == 0 ? juce::String("No other analysed sounds near this one") : juce::String((int)n) + " sounds around "
                      + text(mapView.map()->seed.sample.name) + "  \xc2\xb7  click to hear, double-click to move there, draw across sounds to pick pads"_u);
            repaint(mapInfoArea);
        }
        break;
    case Task::favourite:
        if (r.one) {
            for (auto* list : {&samples, &unassigned})
                for (auto& x : *list) if (x.id == r.one->id) x.favourite = r.one->favourite;
            for (auto& p : pads) if (p && p->id == r.one->id) p->favourite = r.one->favourite;
            setStatus(r.one->favourite ? "\xe2\x98\x85 Favourite: "_u + text(r.one->name) : "No longer a favourite: " + text(r.one->name));
            facetsKey.clear();requestFacets();
            table.repaint();repaint();
        }
        break;
    case Task::jam:
        if (r.pool.roles.empty()) {
            setStatus("No loops " + (jamSource ? "in " + text(jamSource->name) + " " : juce::String())
                          + "match \xe2\x80\x94 try another tempo, key or search"_u, true);
            break;
        }
        jamPool = std::move(r.pool);jamCursor.clear();
        applyJamPool(true);
        refreshJamRows();
        break;
    }
}
void Browser::searchNow(bool force) {
    searchAt = {};
    if (page == Page::browse && similarTo) {
        if (force) findSimilar(*similarTo);
        return;
    }
    host.setting("query", ss(query.getText()));
    const bool discover = page == Page::instruments;
    if (foldersShown()) requestFolders();
    auto text = ss(searchWords(query.getText()));
    std::vector<std::string> args{discover ? "discover" : "search", "--limit", "500"};
    if (localChip.getToggleState()) args.push_back("--local");
    if (page == Page::slice) text += (text.empty() ? "" : " ") + std::string("type:loop");
    if (page == Page::jam) {
        // Exactly what is in the boxes; the key is applied to the results (it allows relative keys).
        text += (text.empty() ? "" : " ") + std::string("type:loop");
        if (auto tempo = jamTempo())
            text += " bpm:" + juce::String(tempo->first, 1).toStdString() + ".." + juce::String(tempo->second, 1).toStdString();
        if (jamSource && !jamSource->path.empty()) text += " pack:\"" + jamSource->path + "\"";
    }
    if (page == Page::browse) {  // the chips are only shown, so only apply, on Browse
        if (!typeFilter.empty()) text += (text.empty() ? "" : " ") + std::string("type:") + typeFilter;
        if (!soundFilter.empty()) text += (text.empty() ? "" : " ") + std::string("instrument:") + soundFilter;
    }
    args.push_back("--");
    args.push_back(text);
    std::string key;
    for (auto& a : args) key += a + '\x1f';
    auto& last = discover ? discoverKey : searchKey;
    if (!force && key == last) return;
    last = key;
    schedule(discover ? Task::discover : Task::search, std::move(args));
}

// ----- Similar sounds, slices, favourites and saved searches -------------------------
std::string Browser::effectiveQuery() const {
    auto text = ss(searchWords(query.getText()));
    if (!typeFilter.empty()) text += (text.empty() ? "" : " ") + std::string("type:") + typeFilter;
    if (!soundFilter.empty()) text += (text.empty() ? "" : " ") + std::string("instrument:") + soundFilter;
    return text;
}
void Browser::findSimilar(const Sample& s) {
    if (s.id.empty() || s.id.find('#') != std::string::npos) {setStatus("Only catalogue samples can be compared", true);return;}
    similarTo = s;
    if (page != Page::browse) changePage(Page::browse);
    // The chips narrow the results; the typed words are about the old search, so they are left out.
    std::vector<std::string> args{"similar", "--to", s.id, "--limit", "100"};
    if (localChip.getToggleState()) args.push_back("--local");
    std::string chips;
    if (!typeFilter.empty()) chips += "type:" + typeFilter;
    if (!soundFilter.empty()) chips += (chips.empty() ? "" : " ") + std::string("instrument:") + soundFilter;
    if (!chips.empty()) {args.push_back("--");args.push_back(chips);}
    searchKey.clear();
    schedule(Task::similar, std::move(args));
    similarChip.setButtonText("Like " + text(s.name) + "  \xc3\x97"_u);
    setStatus("Finding sounds like " + text(s.name) + "\xe2\x80\xa6"_u);
    resized();
    startAnalysis();
}
void Browser::clearSimilar() {
    similarTo.reset();similarity.clear();
    resized();
    searchNow(true);
}
void Browser::startAnalysis() {
    // Measure the rest of the library in the background, a batch at a time, the first time it is needed.
    if (analysisStarted) return;
    analysisStarted = true;
    schedule(Task::analyze, {"analyze", "--limit", "300"});
}
bool Browser::padSimilarAllowed(const std::optional<Sample>& s) const {
    return s && !s->id.empty() && s->id.find('#') == std::string::npos;
}
void Browser::similarForPad(bool jamPad, int index) {
    const auto& s = jamPad ? jam[(size_t)index] : pads[(size_t)index];
    if (!s) return;
    if (!padSimilarAllowed(s)) {setStatus("Slices are not in the catalogue, so they have no similar sounds", true);return;}
    if (jamPad ? jamLocked[(size_t)index] : padLocked[(size_t)index]) {setStatus("This pad is locked \xe2\x80\x94 unlock it (L) to swap its sound"_u, true);return;}
    const auto target = (jamPad ? "jam:" : "kit:") + std::to_string(index);
    if (padMatches.contains(s->id)) {applyPadMatch(target);return;}
    schedule(Task::padSimilar, {"similar", "--to", s->id, "--local", "--limit", "24"}, "", target);
    setStatus("Finding a sound like " + text(s->name) + "\xe2\x80\xa6"_u);
    startAnalysis();
}
void Browser::varyKit() {
    std::vector<int> notes;
    std::vector<std::string> missing;
    for (int n = 0; n < 128; ++n)
        if (padSimilarAllowed(pads[(size_t)n]) && !padLocked[(size_t)n]) {
            notes.push_back(n);
            if (!padMatches.contains(pads[(size_t)n]->id)) missing.push_back(pads[(size_t)n]->id);
        }
    if (notes.empty()) {setStatus("No unlocked pads to vary", true);return;}
    if (missing.empty()) {applyPadMatch("vary");return;}
    juce::StringArray ids;
    for (auto& id : missing) ids.add(text(id));
    schedule(Task::padSimilar, {"similar", "--to", ss(ids.joinIntoString(",")), "--local", "--limit", "30"}, "", "vary");
    setStatus("Finding similar sounds for " + juce::String((int)notes.size()) + " pads\xe2\x80\xa6"_u);
    startAnalysis();
}
void Browser::applyPadMatch(const std::string& target) {
    std::set<std::string> used;
    for (auto& p : pads) if (p) used.insert(p->file);
    for (auto& p : jam) if (p) used.insert(p->file);
    if (target == "vary") {
        // A close cousin on every unlocked pad: one of the few nearest, by chance.
        int varied = 0;
        for (int n = 0; n < 128; ++n) {
            auto& p = pads[(size_t)n];
            if (!padSimilarAllowed(p) || padLocked[(size_t)n] || !padMatches.contains(p->id)) continue;
            const auto list = padMatches[p->id].first;
            std::vector<const Sample*> choices;
            // Same kind of sound only: a crash stays a cymbal.
            for (auto& m : list)
                if (!used.contains(m.file) && (p->instrument.empty() || m.instrument == p->instrument) && choices.size() < 5) choices.push_back(&m);
            if (choices.empty()) continue;
            const auto& pick = *choices[(size_t)juce::Random::getSystemRandom().nextInt((int)choices.size())];
            padMatches[pick.id] = {list, 0};
            used.insert(pick.file);
            p = pick;++varied;
        }
        updatePads();updateSelection();
        setStatus(varied ? "Varied " + juce::String(varied) + (varied == 1 ? " pad" : " pads") + " with similar sounds"
                         : juce::String("No similar sounds to vary with yet"), varied == 0);
        return;
    }
    const bool jamPad = target.starts_with("jam:");
    const int index = std::stoi(target.substr(4));
    auto& slot = jamPad ? jam[(size_t)index] : pads[(size_t)index];
    if (!slot || !padMatches.contains(slot->id)) return;
    // Walk the first sample's list, so repeated use goes further from it rather than drifting.
    auto [list, cursor] = padMatches[slot->id];
    // The same kind of sound first; others only when it has run out.
    for (size_t step = 0; step < list.size() * 2; ++step) {
        const auto& m = list[(cursor + step) % list.size()];
        if (used.contains(m.file)) continue;
        if (step < list.size() && !slot->instrument.empty() && m.instrument != slot->instrument) continue;
        if (jamPad && jamMisfitFor(m).isNotEmpty()) continue;
        const auto was = text(slot->name);
        padMatches[m.id] = {list, (cursor + step + 1) % list.size()};
        slot = m;
        if (jamPad) {updateJam();selectSlot(index, true);}
        else {updatePads();selectPad(index, true);}
        setStatus("Swapped " + was + " for " + text(m.name));
        return;
    }
    setStatus(jamPad ? "No other similar loop fits the jam's tempo and key" : "No other similar sound on this machine", true);
}
void Browser::mapAround(const Sample& s, bool remember) {
    if (s.id.empty() || s.id.find('#') != std::string::npos) {setStatus("Only catalogued sounds can be mapped", true);return;}
    if (page != Page::map) changePage(Page::map);
    if (remember && (mapTrail.empty() || mapTrail.back().id != s.id)) mapTrail.push_back(s);
    mapView.setBusy(true);
    schedule(Task::map, {"map", s.id, "--limit", "120"});
    setStatus("Placing the sounds around " + text(s.name) + "\xe2\x80\xa6"_u);
}
void Browser::mapToPads() {
    const auto& picked = mapView.getPicked();
    if (!mapView.map() || picked.empty()) return;
    // Onto the empty pads, from the selected one up; nothing that is there is replaced.
    int placed = 0, first = -1;
    int note = selectedPad;
    for (int i : picked) {
        const auto& s = mapView.map()->points[(size_t)i].sample;
        if (s.file.empty()) continue;
        while (note < 128 && pads[(size_t)note]) ++note;
        if (note >= 128) break;
        pads[(size_t)note] = s;padLocked[(size_t)note] = true;
        if (first < 0) first = note;
        ++placed;++note;
    }
    if (placed == 0) {setStatus("No empty pads from pad " + juce::String(selectedPad) + " up", true);return;}
    selectedPad = first;
    bankStart = std::clamp(36 + (int)std::floor((first - 36) / 16.0) * 16, 0, 112);
    changePage(Page::kits);
    updatePads();
    setStatus("Put " + juce::String(placed) + (placed == 1 ? " sound" : " sounds") + " from the map on pads " + juce::String(first) + "\xe2\x80\x93"_u
              + juce::String(note - 1) + ", locked");
}
void Browser::sliceLoop(const Sample& s) {
    if (s.type != "loop" || s.file.empty()) {setStatus("Only loops on this machine can be sliced", true);return;}
    changePage(Page::slice);
    slicer->setLoop(s);
    sliceList.repaint();
}
void Browser::toggleFavourite(const Sample& s) {
    if (s.id.empty() || s.id.find('#') != std::string::npos) return;
    schedule(Task::favourite, s.favourite ? std::vector<std::string>{"sample", "set", s.id, "favourite", "--clear"}
                                          : std::vector<std::string>{"sample", "set", s.id, "favourite", "yes"});
}
void Browser::showSavedMenu() {
    juce::PopupMenu menu, remove;
    const auto current = effectiveQuery();
    menu.addItem(1, "\xe2\x98\x85  Favourites"_u, true, current == "fav:yes");
    if (!savedSearches.empty()) menu.addSectionHeader("Saved searches");
    for (size_t i = 0; i < savedSearches.size(); ++i) {
        menu.addItem(100 + (int)i, text(savedSearches[i].name), true, savedSearches[i].query == current);
        remove.addItem(500 + (int)i, text(savedSearches[i].name));
    }
    menu.addSeparator();
    menu.addItem(2, "Save this search\xe2\x80\xa6"_u, !current.empty() && !similarTo);
    if (!savedSearches.empty()) menu.addSubMenu("Remove", remove);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&savedChip), [safe = juce::Component::SafePointer<Browser>(this)](int choice) {
        if (!safe || choice <= 0) return;
        auto apply = [&](const std::string& q) {
            // The saved words carry their own type and sound, so the chips start clear.
            safe->similarTo.reset();safe->similarity.clear();
            safe->typeFilter.clear();safe->host.setting("type", "");
            safe->allChip.setToggleState(true, juce::dontSendNotification);
            safe->setSoundFilter("");
            safe->query.setText(text(q), false);
            safe->searchNow(true);
        };
        if (choice == 1) apply("fav:yes");
        if (choice == 2) safe->saveSearch();
        if (choice >= 100 && choice < 500 && choice - 100 < (int)safe->savedSearches.size()) apply(safe->savedSearches[(size_t)choice - 100].query);
        if (choice >= 500 && choice - 500 < (int)safe->savedSearches.size())
            safe->schedule(Task::saved, {"saved", "remove", safe->savedSearches[(size_t)choice - 500].name});
    });
}
void Browser::saveSearch() {
    const auto current = effectiveQuery();
    auto* w = new juce::AlertWindow("Save search", "Name this search to find it again under Saved.", juce::MessageBoxIconType::NoIcon, this);
    w->setLookAndFeel(&theme);
    w->addTextEditor("name", searchWords(query.getText()).isNotEmpty() ? searchWords(query.getText()) : soundLabel(soundFilter));
    w->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    w->enterModalState(true, juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<Browser>(this), w, current](int result) {
        if (!safe || result != 1) return;
        const auto name = w->getTextEditorContents("name").trim();
        if (name.isEmpty()) return;
        safe->schedule(Task::saved, {"saved", "add", ss(name), current});
        safe->setStatus("Saved \xe2\x80\x9c"_u + name + "\xe2\x80\x9d under Saved"_u);
    }), true);
}

// ----- Pages, status and settings ------------------------------------------------
void Browser::changePage(Page p) {
    // From Browse, the Slice page opens on the selected loop.
    if (p == Page::slice && page == Page::browse)
        if (auto s = selection(); s && s->type == "loop" && !s->file.empty()) slicer->setLoop(*s);
    // From another page, the Map opens around the selected sound, unless it already shows a map.
    if (p == Page::map && page != Page::map && !mapView.map())
        if (auto s = selection(); s && !s->id.empty() && s->id.find('#') == std::string::npos) {
            mapTrail.clear();mapTrail.push_back(*s);mapView.setBusy(true);
            schedule(Task::map, {"map", s->id, "--limit", "120"});
        }
    page = p;
    sliceTab.setToggleState(p == Page::slice, juce::dontSendNotification);
    mapTab.setToggleState(p == Page::map, juce::dontSendNotification);
    browseTab.setToggleState(p == Page::browse, juce::dontSendNotification);
    instrumentsTab.setToggleState(p == Page::instruments, juce::dontSendNotification);
    kitsTab.setToggleState(p == Page::kits, juce::dontSendNotification);
    jamTab.setToggleState(p == Page::jam, juce::dontSendNotification);
    query.setTextToShowWhenEmpty(p == Page::instruments ? "Filter instruments" :
        p == Page::jam ? "Pack or style, e.g. house, or leave empty for anything"_u :
        p == Page::slice ? "Find a loop to slice"_u :
        p == Page::map ? "Find a sound to map the sounds around"_u :
        "Search samples  \xe2\x80\x94  kick, bass loop, bpm:120..128, key:\"A minor\""_u, faint);
    if (p == Page::kits) requestFolderKits();
    if (foldersShown()) {requestFolders();rebuildFolderRows();}
    if (p == Page::jam) refreshJamRows();
    requestFacets();
    hideTagPopup();
    stopPreview();
    searchNow();
    updatePads();
    updateSelection();
    resized();
    repaint();
}
void Browser::setStatus(const juce::String& message, bool error) {
    status = message;statusError = error;
    repaint(statusArea);
}
void Browser::setDocked(bool v) {
    docked = v;
    dockButton.setIcon(v ? Icon::undock : Icon::dock);
    dockButton.setButtonText(v ? "Float window" : "Dock in REAPER");
    dockButton.setTooltip(dockButton.getButtonText());
}
void Browser::applySettings(const juce::String& executable, const juce::String& home) {
    if (executable.trim().isEmpty()) {setStatus("Enter the SampleLib executable path", true);return;}
    config.executable = ss(executable.trim());config.home = ss(home.trim());
    host.setting("executable", config.executable);host.setting("home", config.home);
    searchKey.clear();discoverKey.clear();
    setStatus("Settings saved");
    searchNow(true);
}
void Browser::showSettings() {
    juce::CallOutBox::launchAsynchronously(std::make_unique<SettingsPanel>(*this, config), settingsButton.getScreenBounds(), nullptr);
}
void Browser::setTypeFilter(const std::string& t) {
    typeFilter = t;host.setting("type", t);
    (t == "oneshot" ? oneShotChip : t == "loop" ? loopChip : allChip).setToggleState(true, juce::dontSendNotification);
    searchNow(true);
}
void Browser::setSoundFilter(const std::string& sound) {
    soundFilter = sound;
    host.setting("sound", soundFilter);
    soundChip.setButtonText((soundFilter.empty() ? juce::String("Any sound") : soundLabel(soundFilter)) + "  \xe2\x96\xbe"_u);
    soundChip.setToggleState(!soundFilter.empty(), juce::dontSendNotification);
    resized();
}
void Browser::showSoundMenu() {
    static const std::vector<std::string> drums{"kick", "snare", "clap", "hat", "cymbal", "tom", "percussion", "drum"};
    static const std::vector<std::string> tonal{"bass", "synth", "lead", "pad", "pluck", "keys", "piano", "organ", "guitar",
                                                "strings", "brass", "sax", "flute", "vocal", "fx"};
    juce::PopupMenu menu;
    menu.addItem(1, "Any sound", true, soundFilter.empty());
    std::vector<std::string> all;
    auto section = [&](const char* title, const std::vector<std::string>& items) {
        menu.addSectionHeader(title);
        for (auto& i : items) {all.push_back(i);menu.addItem((int)all.size() + 1, soundLabel(i), true, soundFilter == i);}
    };
    section("Drums", drums);
    section("Tonal", tonal);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&soundChip),
        [safe = juce::Component::SafePointer<Browser>(this), all](int choice) {
            if (!safe || choice <= 0) return;
            safe->setSoundFilter(choice == 1 ? std::string() : all[(size_t)choice - 2]);
            safe->searchNow(true);
        });
}

// ----- Selection and actions ------------------------------------------------------
const Candidate* Browser::selectedCandidate() const {
    const int row = candidateList.getSelectedRow();
    return row >= 0 && row < (int)candidates.size() ? &candidates[(size_t)row] : nullptr;
}
std::optional<Sample> Browser::selection() const {
    if (page == Page::slice) return slicer->loop();
    if (page == Page::map) {
        if (auto* s = mapView.selectedSample()) return *s;
        return {};
    }
    if (page == Page::kits) return pads[(size_t)selectedPad];
    if (page == Page::jam) return jam[(size_t)jamSelected];
    if (page == Page::instruments) {
        auto* c = selectedCandidate();
        if (!c) return {};
        const int row = regionList.getSelectedRow();
        if (row >= 0 && row < (int)c->samples.size()) return c->samples[(size_t)row];
        auto it = std::find_if(c->samples.begin(), c->samples.end(), [](auto& s) { return !s.file.empty(); });
        return it == c->samples.end() ? std::optional<Sample>() : *it;
    }
    const int row = table.getSelectedRow();
    return row >= 0 && row < (int)samples.size() ? std::optional<Sample>(samples[(size_t)row]) : std::nullopt;
}
void Browser::updateSelection(bool doAudition) {
    auto s = selection();
    const bool ok = s && !s->file.empty();
    if (page == Page::browse) {
        waveFile = s ? s->file : "";
        waveform.setFile(waveFile, s ? "Offline \xe2\x80\x94 this sample is not on this machine"_u : "Select a sample to preview it");
        waveform.setColour(s ? soundColour(s->instrument) : accent);
        if (s && soundColour(s->instrument) == faint) waveform.setColour(accent);
    }
    for (auto* b : {(juce::Component*)&playButton, (juce::Component*)&insertButton, (juce::Component*)&addPadButton,
                    (juce::Component*)&buildButton})
        b->setEnabled(ok);
    similarButton.setEnabled(s.has_value());
    sliceButton.setEnabled(ok && s->type == "loop");
    sliceButton.setTooltip(ok && s->type != "loop" ? "Only loops can be sliced" : "Cut this loop into a kit on the Slice page");
    auto* c = selectedCandidate();
    const bool complete = c && !c->samples.empty() && c->available == (int)c->samples.size();
    buildInstrumentButton.setEnabled(complete && !busy[2]);
    loadPadsButton.setEnabled(complete && c->layout == "pads" && !busy[2]);
    loadPadsButton.setTooltip(c && c->layout != "pads" ? "Only patches with one sound per key can be loaded as pads" : "Open this patch's sounds on the Kits pads");
    rerollKit.setEnabled(!kitPool.roles.empty());
    const bool anyJam = std::any_of(jam.begin(), jam.end(), [](auto& s) { return s.has_value(); });
    createJam.setEnabled(anyJam);
    rerollJam.setEnabled(!jamPool.roles.empty());
    padPlay.setEnabled(pads[(size_t)selectedPad].has_value());
    padMove.setEnabled(padPlay.isEnabled());
    padClear.setEnabled(padPlay.isEnabled());
    createKit.setEnabled(assignedCount() > 0);
    clearAll.setEnabled(assignedCount() > 0 || !unassigned.empty());
    if (doAudition && ok) audition(s);
    repaint();
}
void Browser::audition(const std::optional<Sample>& s) {
    if (!s || s->file.empty()) return;
    std::string error;
    const bool slice = s->sliceStart && s->sliceEnd;
    if (!host.preview(s->file, volume.getValue(), loopToggle.getToggleState() && !slice, error, s->sliceStart.value_or(0), s->sliceEnd.value_or(-1),
                      s->attack.value_or(sliceAttack), s->fade.value_or(sliceFade))) {
        setStatus(text(error), true);return;
    }
    playingFile = s->file;
    if (slice) startTimerHz(120);
    playButton.setIcon(Icon::stop);padPlay.setIcon(Icon::stop);
    table.repaint();regionList.repaint();padGrid.repaint();jamGrid.repaint();
    setStatus("Previewing " + text(s->name));
}
void Browser::togglePreview() {
    if (!playingFile.empty()) stopPreview();
    else audition(selection());
}
void Browser::stopPreview() {
    host.stop();
    playingFile.clear();
    playButton.setIcon(Icon::play);padPlay.setIcon(Icon::play);
    waveform.setPosition(-1);
    if (slicer) slicer->setPosition(-1);
    table.repaint();regionList.repaint();
}
void Browser::insertSelection() {
    auto s = selection();
    if (page != Page::browse || !s || s->file.empty()) return;
    std::string error;stopPreview();
    if (audioCopies() != "original") {
        auto args = copyArgs({s->file}, audioCopies(), error);
        if (args.empty()) {setStatus(text(error), true);return;}
        pendingCopy = PendingCopy{PendingCopy::Kind::insert, {}, false, "Inserted a copy of " + text(s->name), s->file};
        schedule(Task::copy, std::move(args));
        setStatus("Copying " + text(s->name) + "\xe2\x80\xa6"_u);
        return;
    }
    if (host.insertAudio(s->file, error)) setStatus("Inserted " + text(s->name));
    else setStatus(text(error), true);
}
void Browser::create(Plan plan, bool tracks, const juce::String& done) {
    stopPreview();
    if (audioCopies() == "original") {finishCreate(plan, tracks, done);return;}
    std::string error;
    auto args = copyArgs(planFiles(plan), audioCopies(), error);
    if (args.empty()) {setStatus(text(error), true);return;}
    const auto count = planFiles(plan).size();
    pendingCopy = PendingCopy{PendingCopy::Kind::create, std::move(plan), tracks, done, {}};
    schedule(Task::copy, std::move(args));
    setStatus("Copying " + juce::String((int)count) + (count == 1 ? " file" : " files") + (audioCopies() == "pool" ? " into the pool" : " into the project")
              + "\xe2\x80\xa6"_u);
}
void Browser::finishCreate(const Plan& plan, bool tracks, const juce::String& done) {
    std::string error;
    if (tracks ? host.createKitTracks(plan, error) : host.createInstrument(plan, error)) setStatus(done);
    else setStatus(text(error), true);
}
std::vector<std::string> Browser::copyArgs(const std::vector<std::string>& files, const std::string& where, std::string& error) {
    if (files.empty()) {error = "There is no audio to copy";return {};}
    std::vector<std::string> args{"copy"};
    args.insert(args.end(), files.begin(), files.end());
    if (where == "pool") {
        args.push_back("--pool");
        if (!poolFolder().empty()) {args.push_back("--to");args.push_back(poolFolder());}
        return args;
    }
    const auto folder = host.projectAudioFolder(error);
    if (folder.empty()) return {};
    args.push_back("--to");args.push_back(folder);
    return args;
}
void Browser::finishCopy(const std::vector<Copied>& copies) {
    if (!pendingCopy) return;
    auto pending = std::move(*pendingCopy);
    pendingCopy.reset();
    int fresh = 0, missing = 0;
    for (auto& c : copies) {fresh += c.status == "copied";missing += c.status == "missing";}
    const juce::String copied = fresh == 0 ? juce::String() : "  \xc2\xb7  copied "_u + juce::String(fresh) + (fresh == 1 ? " file" : " files");
    try {
        switch (pending.kind) {
        case PendingCopy::Kind::create:
            relinkPlan(pending.plan, copies);
            finishCreate(pending.plan, pending.tracks, pending.done + copied);
            break;
        case PendingCopy::Kind::insert: {
            Plan one;one.regions.push_back(Region{pending.file});
            relinkPlan(one, copies);
            std::string error;
            if (host.insertAudio(one.regions[0].path, error)) setStatus(pending.done + copied);
            else setStatus(text(error), true);
            break;
        }
        case PendingCopy::Kind::project: {
            std::map<std::string, std::string> map;
            for (auto& c : copies) if (c.status != "missing") map[c.source] = c.copy;
            std::string error;
            const int changed = host.relinkProject(map, error);
            if (changed < 0) {setStatus(text(error) + " (Undo puts it back)", true);break;}
            juce::String message = "Copied " + juce::String(fresh) + (fresh == 1 ? " file" : " files") + "; " + juce::String(changed)
                                   + (changed == 1 ? " sampler or item now uses its copy" : " samplers and items now use their copies");
            if (missing) message << "  \xc2\xb7  "_u << missing << " missing, left as they were";
            setStatus(message, missing > 0);
            break;
        }
        }
    } catch (const std::exception& e) {setStatus(text(e.what()), true);}
}
void Browser::setAudioCopies(const std::string& where, const std::string& pool) {
    host.setting("audioCopies", where);
    host.setting("poolFolder", pool);
}
void Browser::copyProjectAudio(const std::string& where) {
    if (busy[(size_t)channel(Task::copy)]) {setStatus("Wait for the current copy", true);return;}
    std::vector<std::string> files;
    for (auto& f : host.projectAudio()) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(f, ec)) files.push_back(f);
    }
    if (files.empty()) {setStatus("This project uses no audio files that can be copied");return;}
    std::string error;
    auto args = copyArgs(files, where == "pool" ? "pool" : "project", error);
    if (args.empty()) {setStatus(text(error), true);return;}
    pendingCopy = PendingCopy{PendingCopy::Kind::project, {}, false, {}, {}};
    schedule(Task::copy, std::move(args));
    setStatus("Copying the project\xe2\x80\x99s "_u + juce::String((int)files.size()) + " audio files\xe2\x80\xa6"_u);
}
void Browser::buildSelection() {
    auto s = selection();
    if (!s || s->file.empty()) return;
    // Tonal one-shots play chromatically; without a known root the user names it.
    if (!s->note && tonal(*s)) showRootMenu(*s);
    else createSingle(*s, s->note.has_value() && tonal(*s));
}
void Browser::createSingle(const Sample& s, bool pitched, std::optional<int> root) {
    try {
        auto plan = makeSingle(s, pitched, root);
        const auto played = plan.kit ? juce::String(" on MIDI 60") : ", root " + noteName(plan.regions[0].root) + ", "
                                        + noteName(plan.regions[0].low) + "\xe2\x80\x93"_u + noteName(plan.regions[0].high);
        create(plan, false, "Created RS5K track \xe2\x80\x9c"_u + text(plan.name) + "\xe2\x80\x9d"_u + played);
    } catch (const std::exception& e) {setStatus(text(e.what()), true);}
}
void Browser::showRootMenu(const Sample& s) {
    juce::PopupMenu menu;
    menu.addSectionHeader("Root note unknown \xe2\x80\x94 play chromatically from"_u);
    for (int octave = 1; octave <= 6; ++octave) {
        juce::PopupMenu sub;
        for (int n = 12 * (octave + 1); n < 12 * (octave + 2); ++n) sub.addItem(n + 1, noteName(n), true, n == 60);
        menu.addSubMenu("Octave " + juce::String(octave), sub);
    }
    menu.addSeparator();
    menu.addItem(1000, "One note, no pitch shift");
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(page == Page::browse ? (juce::Component*)&buildButton : this),
        [safe = juce::Component::SafePointer<Browser>(this), s](int choice) {
            if (!safe || choice <= 0) return;
            if (choice == 1000) safe->createSingle(s, false);
            else safe->createSingle(s, true, choice - 1);
        });
}
void Browser::buildCandidate() {
    auto* c = selectedCandidate();
    if (!c) return;
    if (busy[2]) {setStatus("Wait for the current request", true);return;}
    if (c->samples.empty() || c->available != (int)c->samples.size()) {setStatus("Some of this instrument's samples are offline", true);return;}
    if (mapping && mappingFor == c->id) {
        auto plan = *mapping;
        create(plan, false, "Created \xe2\x80\x9c"_u + text(plan.name) + "\xe2\x80\x9d ("_u + juce::String((int)plan.regions.size()) + " RS5K instances)");
        return;
    }
    schedule(Task::build, {"instrument", "build", "--candidate", c->id, "--dry-run"}, c->name, c->id, c->layout == "pads");
}
void Browser::loadCandidateIntoPads() {
    auto* c = selectedCandidate();
    if (!c || c->layout != "pads" || busy[2]) return;
    if (c->available != (int)c->samples.size()) {setStatus("Restore the missing samples before loading the pads", true);return;}
    schedule(Task::loadKit, {"instrument", "build", "--candidate", c->id, "--start-note", "36", "--dry-run"}, c->name, c->id, true, c->samples);
}
void Browser::requestMapping() {
    auto* c = selectedCandidate();
    if (!c || c->samples.empty() || c->available != (int)c->samples.size()) return;
    schedule(Task::mapping, {"instrument", "build", "--candidate", c->id, "--dry-run"}, c->name, c->id, c->layout == "pads");
}
void Browser::updateMapping() {
    auto* c = selectedCandidate();
    std::vector<KeyMap::Range> ranges;
    juce::String message;
    if (!c) message = candidates.empty() ? juce::String() : juce::String("Select an instrument");
    else if (c->samples.empty()) message = "No samples";
    else if (c->available != (int)c->samples.size()) message = "Some samples are offline on this machine";
    else if (mapping && mappingFor == c->id) {
        for (auto& r : mapping->regions) {
            auto it = std::find_if(c->samples.begin(), c->samples.end(), [&](auto& s) { return s.file == r.path; });
            auto colour = it == c->samples.end() ? accent : soundColour(it->instrument);
            if (colour == faint) colour = accent;
            ranges.push_back({r.low, r.high, r.root, colour});
        }
    } else message = busy[1] ? "Preparing mapping…"_u : "No mapping available";
    keyMap.setRanges(std::move(ranges), message);
    keyMap.setHighlight(-1, -2);
    keyMap.setVisible(page == Page::instruments && c && !mappingArea.isEmpty());
    regionList.updateContent();regionList.deselectAllRows();
    repaint(detailArea);
}

// ----- Kits -----------------------------------------------------------------------
int Browser::assignedCount() const {
    return (int)std::count_if(pads.begin(), pads.end(), [](auto& p) { return p.has_value(); });
}
juce::String Browser::padLabel(int n) const {
    if (gmLayout.getToggleState() && *gmDrumName(n)) return gmDrumName(n);
    return noteName(n);
}
std::vector<int> Browser::visibleNotes() const {
    std::vector<int> notes;
    if (gmLayout.getToggleState()) {
        for (auto& s : gmSections()) notes.insert(notes.end(), s.notes.begin(), s.notes.end());
        for (int n = 0; n < 128; ++n) if (pads[(size_t)n] && (n < gmFirstNote || n > gmLastNote)) notes.push_back(n);
    } else
        for (int n = bankStart; n < bankStart + 16; ++n) notes.push_back(n);
    return notes;
}
void Browser::updatePads() {
    std::vector<PadGrid::Section> sections;
    if (gmLayout.getToggleState()) {
        for (auto& s : gmSections()) sections.push_back({s.title, s.notes});
        std::vector<int> other;
        for (int n = 0; n < 128; ++n) if (pads[(size_t)n] && (n < gmFirstNote || n > gmLastNote)) other.push_back(n);
        if (!other.empty()) sections.push_back({"Other notes", other});
    } else {
        std::vector<int> notes;
        for (int n = bankStart; n < bankStart + 16; ++n) notes.push_back(n);
        sections.push_back({"", notes});
    }
    const int loose = (int)unassigned.size();
    sideUnplaced.setButtonText(loose > 0 ? "Unplaced " + juce::String(loose) : juce::String("Unplaced"));
    unplacedButton.setButtonText(juce::String(loose) + " unplaced  \xe2\x96\xbe"_u);
    fillEmptyButton.setEnabled(loose > 0);
    if (side == Side::unplaced) kitSampleList.updateContent();
    padGrid.selected = selectedPad;
    padGrid.setSections(std::move(sections), !gmLayout.getToggleState());
    padGrid.refresh();
    bankDown.setEnabled(bankStart > 0);
    bankUp.setEnabled(bankStart < 112);
    kitSampleList.repaint();
    updateSelection();
    resized();
}
void Browser::selectPad(int n, bool doAudition) {
    selectedPad = std::clamp(n, 0, 127);
    if (!gmLayout.getToggleState() && (selectedPad < bankStart || selectedPad >= bankStart + 16)) {
        bankStart = std::clamp(36 + (int)std::floor((selectedPad - 36) / 16.0) * 16, 0, 112);
        updatePads();
    }
    padGrid.selected = selectedPad;
    padGrid.repaint();
    if (auto r = padGrid.boundsOf(selectedPad); !r.isEmpty() && !padView.getViewArea().contains(r))
        padView.setViewPosition(0, std::max(0, r.getY() - 30));
    updateSelection(doAudition);
}
void Browser::assignPad(int n, Sample s, const juce::String& verb) {
    const auto name = text(s.name);
    pads[(size_t)n] = std::move(s);
    // A sample placed by hand is kept when a kit is suggested or rerolled.
    padLocked[(size_t)n] = true;padRole[(size_t)n].clear();
    selectPad(n);
    updatePads();
    const auto where = juce::String(n) + " (" + padLabel(n) + ")";
    setStatus(verb == "Replaced pad with" ? "Replaced pad " + where + " with " + name : verb + " " + name + " to pad " + where);
}
std::optional<Sample> Browser::sampleForFile(const juce::String& file) const {
    const auto f = ss(file);
    for (auto& s : samples) if (s.file == f) return s;
    for (auto& c : candidates) for (auto& s : c.samples) if (s.file == f) return s;
    for (auto& s : unassigned) if (s.file == f) return s;
    for (auto& p : pads) if (p && p->file == f) return p;
    if (juce::File(file).existsAsFile()) {
        Sample s;
        s.id = f;s.file = f;s.name = ss(juce::File(file).getFileNameWithoutExtension());s.relative = s.name;
        return s;
    }
    return {};
}
void Browser::dropOnPad(int n, const juce::String& description) {
    if (n < 0 || n > 127) return;
    if (description.startsWith("pad:")) {
        const int source = description.fromFirstOccurrenceOf(":", false, false).getIntValue();
        if (source == n || source < 0 || source > 127) return;
        const bool swap = pads[(size_t)n].has_value();
        std::swap(pads[(size_t)source], pads[(size_t)n]);
        std::swap(padLocked[(size_t)source], padLocked[(size_t)n]);
        std::swap(padRole[(size_t)source], padRole[(size_t)n]);
        selectPad(n);updatePads();
        setStatus((swap ? "Swapped pads " : "Moved pad ") + juce::String(source) + (swap ? " and " : " to ") + juce::String(n));
        return;
    }
    if (description.startsWith("unplaced:")) {
        const int i = description.fromFirstOccurrenceOf(":", false, false).getIntValue();
        if (i < 0 || i >= (int)unassigned.size()) return;
        Sample s = unassigned[(size_t)i];
        unassigned.erase(unassigned.begin() + i);
        if (pads[(size_t)n]) unassigned.push_back(*pads[(size_t)n]);
        assignPad(n, std::move(s));
        return;
    }
    auto s = sampleForFile(description);
    if (!s || s->file.empty()) {setStatus("Only samples available on this machine can go on a pad", true);return;}
    assignPad(n, *s, pads[(size_t)n] ? "Replaced pad with" : "Assigned");
}
void Browser::showPadMenu(const Sample& sample, juce::Component* target, int source) {
    juce::PopupMenu top, kitMenu;
    // Moving within the kit lists the pads directly; adding from Browse offers kit and jam pads.
    auto& menu = source < 0 ? kitMenu : top;
    auto item = [&](juce::PopupMenu& m, int n) {
        m.addItem(n + 1, juce::String(n) + "  " + padLabel(n) + "  \xe2\x80\x94  "_u
                             + (pads[(size_t)n] ? "replaces " + text(pads[(size_t)n]->name) : juce::String("Empty")),
                  n != source, n == selectedPad);
    };
    if (source < 0) {
        const bool jamRoom = std::any_of(jam.begin(), jam.end(), [](auto& s) { return !s.has_value(); });
        top.addItem(1000, "Next empty kit pad");
        top.addItem(1001, "Next empty jam pad", jamRoom);
        top.addSeparator();
        top.addSubMenu("Kit pads", kitMenu);
        top.addSubMenu("Jam pads", jamPadMenu(sample));
    }
    if (gmLayout.getToggleState()) {
        for (auto& s : gmSections()) {
            juce::PopupMenu sub;
            for (int n : s.notes) item(sub, n);
            menu.addSubMenu(s.title, sub);
        }
    } else {
        menu.addSectionHeader("Pads " + juce::String(bankStart) + "\xe2\x80\x93"_u + juce::String(bankStart + 15));
        for (int n = bankStart; n < bankStart + 16; ++n) item(menu, n);
        juce::PopupMenu other;
        for (int start = 0; start < 128; start += 16) {
            if (start == bankStart) continue;
            juce::PopupMenu sub;
            for (int n = start; n < std::min(128, start + 16); ++n) item(sub, n);
            other.addSubMenu(juce::String(start) + "\xe2\x80\x93"_u + juce::String(std::min(127, start + 15)), sub);
        }
        menu.addSubMenu("Other notes", other);
    }
    top.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(target),
        [safe = juce::Component::SafePointer<Browser>(this), sample, source](int choice) {
            if (!safe || choice <= 0) return;
            if (choice == 1001) {
                for (int i = 0; i < jamSlots; ++i)
                    if (!safe->jam[(size_t)i]) {safe->assignSlot(i, sample);return;}
                return;
            }
            if (choice >= 3000 && choice < 3000 + jamSlots) {safe->assignSlot(choice - 3000, sample);return;}
            if (choice == 1000) {
                for (int n : safe->visibleNotes())
                    if (!safe->pads[(size_t)n]) {safe->assignPad(n, sample);return;}
                safe->setStatus("No empty pad in this layout", true);
                return;
            }
            const int n = choice - 1;
            if (source >= 0) safe->dropOnPad(n, "pad:" + juce::String(source));
            else safe->assignPad(n, sample, safe->pads[(size_t)n] ? "Replaced pad with" : "Assigned");
        });
}
juce::PopupMenu Browser::jamPadMenu(const Sample& sample) const {
    juce::PopupMenu m;
    // Loops play at their own speed, so say when this one is off the jam's tempo.
    if (auto tempo = jamTempo(); tempo && std::any_of(jam.begin(), jam.end(), [](auto& s) { return s.has_value(); })) {
        const int jamBpm = (int)std::round((tempo->first + tempo->second) / 2);
        if (!sample.bpm) m.addSectionHeader("No tempo known \xe2\x80\x94 the jam is "_u + juce::String(jamBpm) + " BPM");
        else if (*sample.bpm < tempo->first || *sample.bpm > tempo->second)
            m.addSectionHeader(bpmLabel(sample.bpm) + " BPM \xe2\x80\x94 the jam is "_u + juce::String(jamBpm) + " BPM and loops keep their speed");
    }
    auto label = [&](int i) { return juce::String(jamFirstNote + i) + "  " + roleLabel(jamRole(i)); };
    std::vector<int> empty, filled, locked;
    for (int i = 0; i < jamSlots; ++i) (!jam[(size_t)i] ? empty : jamLocked[(size_t)i] ? locked : filled).push_back(i);
    if (!empty.empty()) {
        m.addSectionHeader("Empty");
        for (int i : empty) m.addItem(3000 + i, label(i));
    }
    if (!filled.empty()) {
        m.addSectionHeader("Replace");
        for (int i : filled) m.addItem(3000 + i, label(i) + "  \xe2\x80\x94  replaces "_u + text(jam[(size_t)i]->name));
    }
    if (!locked.empty()) {
        m.addSectionHeader("Locked \xe2\x80\x94 unlock on the Jam page to replace"_u);
        for (int i : locked) m.addItem(3000 + i, label(i) + "  \xe2\x80\x94  "_u + text(jam[(size_t)i]->name), false);
    }
    return m;
}
void Browser::assignSlot(int i, const Sample& sample) {
    if (i < 0 || i >= jamSlots || sample.file.empty()) return;
    if (jamLocked[(size_t)i] && jam[(size_t)i]) {setStatus("Jam pad " + juce::String(jamFirstNote + i) + " is locked \xe2\x80\x94 unlock it (L) to replace it"_u, true);return;}
    const auto replaced = jam[(size_t)i] ? text(jam[(size_t)i]->name) : juce::String();
    jam[(size_t)i] = sample;jamLocked[(size_t)i] = true;
    jamSelected = i;
    updateJam();
    setStatus("Locked " + text(sample.name) + " on jam pad " + juce::String(jamFirstNote + i) + " (" + roleLabel(jamRole(i)) + ")"
              + (replaced.isEmpty() ? juce::String() : ", replacing " + replaced));
}
void Browser::showPadContextMenu(int n) {
    juce::PopupMenu menu;
    const bool filled = pads[(size_t)n].has_value();
    menu.addItem(1, "Preview", filled);
    menu.addItem(4, "Reroll", !kitPool.roles.empty() && !roleOf(n).empty() && !padLocked[(size_t)n]);
    menu.addItem(5, padLocked[(size_t)n] ? "Unlock" : "Lock", filled);
    menu.addItem(6, "Similar sound (S)", padSimilarAllowed(pads[(size_t)n]) && !padLocked[(size_t)n]);
    menu.addItem(2, "Move to…"_u, filled);
    menu.addItem(3, "Clear", filled);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(juce::Rectangle<int>(juce::Desktop::getMousePosition(), juce::Desktop::getMousePosition()).expanded(1)),
        [safe = juce::Component::SafePointer<Browser>(this), n](int choice) {
            if (!safe) return;
            if (choice == 4) safe->rerollPad(n);
            if (choice == 5) safe->toggleLock(n);
            if (choice == 6) safe->similarForPad(false, n);
            if (!safe->pads[(size_t)n]) return;
            if (choice == 1) safe->audition(safe->pads[(size_t)n]);
            if (choice == 2) safe->showPadMenu(*safe->pads[(size_t)n], &safe->padMove, n);
            if (choice == 3) {safe->selectPad(n);safe->padClear.triggerClick();}
        });
}
bool Browser::loadKitPads(const Plan& plan, const std::vector<Sample>& kitSamples, const std::string& name, bool gm) {
    decltype(pads) loaded;
    std::vector<Sample> pending;
    for (const auto& region : plan.regions) {
        if (region.low != region.high || region.lowVelocity != 1 || region.highVelocity != 127) return false;
        auto sample = std::find_if(kitSamples.begin(), kitSamples.end(), [&](const auto& s) { return s.file == region.path; });
        if (sample == kitSamples.end()) return false;
        if (gm) {
            auto note = gmDrumNote(*sample);
            if (!note || loaded[(size_t)*note]) pending.push_back(*sample);
            else loaded[(size_t)*note] = *sample;
        } else {
            if (region.low < 0 || region.low > 127 || loaded[(size_t)region.low]) return false;
            loaded[(size_t)region.low] = *sample;
        }
    }
    pads = std::move(loaded);
    unassigned = std::move(pending);
    padLocked = {};padRole = {};
    kitName.setText(text(name), true);
    kitName.setCaretPosition(0);
    if (gm) {gmLayout.setToggleState(true, juce::dontSendNotification);host.setting("kitLayout", "gm");}
    const auto first = std::find_if(pads.begin(), pads.end(), [](const auto& p) { return p.has_value(); });
    selectedPad = first == pads.end() ? 36 : (int)(first - pads.begin());
    bankStart = std::clamp(36 + (int)std::floor((selectedPad - 36) / 16.0) * 16, 0, 112);
    changePage(Page::kits);
    padView.setViewPosition(0, 0);
    if (!unassigned.empty() && getWidth() >= 820) setSide(Side::unplaced);
    setStatus("Loaded " + text(plan.name) + (unassigned.empty() ? juce::String() : " \xe2\x80\x94 "_u + juce::String((int)unassigned.size()) + " to place by hand"));
    return true;
}

void Browser::loadFolderKit(const Candidate& c) {
    std::vector<Sample> list;
    for (auto& s : c.samples) if (!s.file.empty()) list.push_back(s);
    if (list.empty()) {setStatus("This kit's samples are not on this machine", true);return;}
    // Kick, snare and hats first so the first sixteen pads hold a playable kit.
    static const std::vector<std::string> order{"kick", "snare", "clap", "hat", "tom", "cymbal", "percussion"};
    auto rank = [&](const Sample& s) { return std::find(order.begin(), order.end(), s.instrument) - order.begin(); };
    std::stable_sort(list.begin(), list.end(), [&](auto& a, auto& b) { return rank(a) < rank(b); });
    Plan plan{c.name, {}, true};
    for (int i = 0; i < (int)list.size() && 36 + i < 128; ++i) plan.regions.push_back({list[(size_t)i].file, 36 + i, 36 + i, 36 + i});
    kitPool = {};kitCursor.clear();
    loadKitPads(plan, list, c.name, gmLayout.getToggleState());
}
void Browser::requestFolderKits() {
    std::vector<std::string> args{"kit", "folders", "--limit", "500"};
    if (localChip.getToggleState()) args.push_back("--local");
    std::string key;
    for (auto& a : args) key += a + '\x1f';
    if (key == folderKitsKey) return;
    folderKitsKey = key;
    schedule(Task::kitFolders, std::move(args));
}
void Browser::suggestKit(bool fromSearch) {
    const auto words = ss(searchWords(query.getText()));
    std::vector<std::string> args{"kit", "random", "--seed", std::to_string(juce::Random::getSystemRandom().nextInt(1 << 30))};
    if (localChip.getToggleState()) args.push_back("--local");
    args.push_back("--");
    args.push_back(fromSearch ? words : std::string());
    schedule(Task::kitRandom, std::move(args), fromSearch ? words : std::string());
}
void Browser::showSuggestMenu() {
    juce::PopupMenu menu;
    const auto words = query.getText().trim();
    menu.addItem(1, "Random kit from one pack");
    menu.addItem(2, words.isEmpty() ? juce::String("Random kit from your search") : "Random kit from \xe2\x80\x9c"_u + words + "\xe2\x80\x9d"_u, words.isNotEmpty());
    menu.addItem(4, "Vary unlocked pads with similar sounds", std::any_of(pads.begin(), pads.end(), [](auto& p) { return p.has_value(); }));
    menu.addSeparator();
    menu.addSectionHeader("Complete kits in your library");
    if (folderKits.empty()) menu.addItem(3, busy[3] ? "Finding kits\xe2\x80\xa6"_u : juce::String("None found"), false);
    // Group by pack so long libraries stay navigable.
    std::map<juce::String, juce::PopupMenu> packs;
    for (size_t i = 0; i < folderKits.size(); ++i) {
        const auto& c = folderKits[i];
        auto pack = c.samples.empty() ? text(c.library) : text(c.samples.front().relative).upToFirstOccurrenceOf("/", false, false);
        pack = pack.upToLastOccurrenceOf(" (", false, false).trim();
        const bool offline = c.available == 0;
        packs[pack].addItem(100 + (int)i, text(c.name) + "  \xc2\xb7  "_u + juce::String((int)c.samples.size()) + " hits", !offline);
    }
    if (folderKits.size() <= 14) {
        for (auto& [pack, sub] : packs) {
            juce::ignoreUnused(pack);
            for (juce::PopupMenu::MenuItemIterator it(sub); it.next();) menu.addItem(it.getItem());
        }
    } else
        for (auto& [pack, sub] : packs) menu.addSubMenu(pack, sub);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&suggestButton),
        [safe = juce::Component::SafePointer<Browser>(this)](int choice) {
            if (!safe || choice <= 0) return;
            if (choice == 1) safe->suggestKit(false);
            if (choice == 2) safe->suggestKit(true);
            if (choice == 4) safe->varyKit();
            if (choice >= 100 && choice - 100 < (int)safe->folderKits.size()) safe->loadFolderKit(safe->folderKits[(size_t)choice - 100]);
        });
}
// ----- Kits sidebar: folders and unplaced samples ----------------------------------------
void Browser::setSide(Side s) {
    side = s;
    sideSamples.setToggleState(s == Side::samples, juce::dontSendNotification);
    sideFolders.setToggleState(s == Side::folders, juce::dontSendNotification);
    sideUnplaced.setToggleState(s == Side::unplaced, juce::dontSendNotification);
    if (s == Side::folders) requestFolders();
    kitSampleList.deselectAllRows();
    kitSampleList.updateContent();
    kitSampleList.getVerticalScrollBar().setCurrentRangeStart(0);
    if (s == Side::folders) {
        for (size_t i = 0; i < folderRows.size(); ++i) {
            const auto& f = folders[(size_t)folderRows[i]];
            if (f.library + '\x1f' + f.path == selectedFolder) {kitSampleList.selectRow((int)i);break;}
        }
        kitSampleModel.selected(kitSampleList.getSelectedRow());
    }
    resized();repaint();
}
void Browser::requestFolders() {
    // Kits list folders of drum hits; Jam lists folders of loops at the tempo asked for.
    std::vector<std::string> args{page == Page::jam ? "folders" : "kit"};
    if (page != Page::jam) args.push_back("tree");
    if (localChip.getToggleState()) args.push_back("--local");
    args.push_back("--");
    auto words = ss(searchWords(query.getText()));
    if (page == Page::jam) {
        words += (words.empty() ? "" : " ") + std::string("type:loop");
        if (auto tempo = jamTempo())
            words += " bpm:" + juce::String(tempo->first, 1).toStdString() + ".." + juce::String(tempo->second, 1).toStdString();
    }
    args.push_back(words);
    std::string key;
    for (auto& a : args) key += a + '\x1f';
    if (key == foldersKey) return;
    foldersKey = key;
    schedule(Task::kitTree, std::move(args));
}
void Browser::rebuildFolderRows() {
    folderRows.clear();
    int hiddenBelow = INT_MAX;
    for (int i = 0; i < (int)folders.size(); ++i) {
        const auto& f = folders[(size_t)i];
        if (f.depth > hiddenBelow) continue;
        hiddenBelow = INT_MAX;
        folderRows.push_back(i);
        if (f.branch && !expanded.count(f.library + '\x1f' + f.path)) hiddenBelow = f.depth;
    }
    auto& list = folderList();
    list.updateContent();
    int selectedRow = -1;
    for (size_t i = 0; i < folderRows.size(); ++i) {
        const auto& f = folders[(size_t)folderRows[i]];
        if (f.library + '\x1f' + f.path == selectedFolder) selectedRow = (int)i;
    }
    if (foldersShown()) {
        if (selectedRow >= 0) list.selectRow(selectedRow, true);
        else list.deselectAllRows();
        (page == Page::jam ? jamListModel : kitSampleModel).selected(selectedRow);
    }
    list.repaint();
}
bool Browser::foldersShown() const {
    return (page == Page::kits && side == Side::folders) || (page == Page::jam && jamSide == JamSide::folders);
}
juce::ListBox& Browser::folderList() { return page == Page::jam ? jamList : kitSampleList; }
bool Browser::toggleFolderAt(int row, int x) {
    if (row < 0 || row >= (int)folderRows.size()) return false;
    const auto& f = folders[(size_t)folderRows[(size_t)row]];
    if (!f.branch || x > 10 + f.depth * 14 + 16) return false;
    const auto key = f.library + '\x1f' + f.path;
    if (!expanded.erase(key)) expanded.insert(key);
    rebuildFolderRows();
    return true;
}
void Browser::paintFolderRow(juce::Graphics& g, int row, int w, int h) {
    if (row < 0 || row >= (int)folderRows.size()) return;
    const auto& f = folders[(size_t)folderRows[(size_t)row]];
    const float x = 10.f + f.depth * 14.f, cy = h / 2.f;
    if (f.branch) {
        const bool open = expanded.count(f.library + '\x1f' + f.path) > 0;
        juce::Path arrow;
        if (open) arrow.addTriangle(x + 2, cy - 2.5f, x + 10, cy - 2.5f, x + 6, cy + 2.5f);
        else arrow.addTriangle(x + 3.5f, cy - 4, x + 3.5f, cy + 4, x + 8.5f, cy);
        g.setColour(muted);g.fillPath(arrow);
    }
    int right = w - 10;
    g.setFont(font(11.f));g.setColour(faint);
    g.drawText(juce::String(f.hits), right - 40, 0, 40, h, juce::Justification::centredRight);
    right -= 46;
    const bool source = page == Page::jam && jamSource && jamSource->library == f.library && jamSource->path == f.path;
    if (f.complete || source) {
        const juce::String tag = source ? "SOURCE" : "KIT";
        const float width = source ? 52.f : 30.f;
        auto pill = juce::Rectangle<float>((float)right - width, cy - 8, width, 16);
        g.setColour(accent.withAlpha(.18f));g.fillRoundedRectangle(pill, 8.f);
        g.setColour(accent);g.setFont(font(10.f, true));
        g.drawText(tag, pill, juce::Justification::centred);
        right -= (int)width + 8;
    }
    g.setFont(font(12.5f, f.depth == 0));
    g.setColour(f.local == 0 ? faint : ink.withAlpha(.9f));
    g.drawText(text(f.name), (int)x + 16, 0, right - (int)x - 18, h, juce::Justification::centredLeft, true);
}
const KitFolder* Browser::currentFolder() const {
    for (auto& f : folders) if (f.library + '\x1f' + f.path == selectedFolder) return &f;
    return nullptr;
}
void Browser::randomFromFolder(const KitFolder& f) {
    std::vector<std::string> args{"kit", "random", "--seed", std::to_string(juce::Random::getSystemRandom().nextInt(1 << 30)),
                                  "--library", f.library, "--folder", f.path};
    if (localChip.getToggleState()) args.push_back("--local");
    schedule(Task::kitRandom, std::move(args), f.name, "folder");
}
void Browser::activateFolder(const KitFolder& f) {
    if (f.complete) {
        // The folder's own hits, in a sensible pad order, from the complete kits SampleLib found.
        for (auto& c : folderKits) {
            if (c.library != f.library || c.samples.empty()) continue;
            const auto& rel = c.samples.front().relative;
            if (rel.rfind(f.path + "/", 0) == 0 && rel.find('/', f.path.size() + 1) == std::string::npos) {loadFolderKit(c);return;}
        }
    }
    randomFromFolder(f);
}
void Browser::placeUnplaced(int i) {
    if (i < 0 || i >= (int)unassigned.size()) return;
    const int pad = selectedPad;
    dropOnPad(pad, "unplaced:" + juce::String(i));
    // Move on to the next empty pad so a run of double-clicks fills the kit in order.
    auto notes = visibleNotes();
    auto it = std::find(notes.begin(), notes.end(), pad);
    for (auto n = it == notes.end() ? notes.begin() : std::next(it); n != notes.end(); ++n)
        if (!pads[(size_t)*n]) {selectPad(*n);break;}
    kitSampleList.updateContent();
    if (!unassigned.empty()) kitSampleList.selectRow(std::min(i, (int)unassigned.size() - 1), true, true);
}
void Browser::fillEmptyPads() {
    std::vector<int> order = visibleNotes();
    for (int n = 36; n < 128; ++n) order.push_back(n);
    for (int n = 0; n < 36; ++n) order.push_back(n);
    std::set<int> seen;
    int placed = 0;
    for (int n : order) {
        if (unassigned.empty()) break;
        if (!seen.insert(n).second || pads[(size_t)n]) continue;
        pads[(size_t)n] = unassigned.front();padRole[(size_t)n].clear();padLocked[(size_t)n] = false;
        unassigned.erase(unassigned.begin());
        ++placed;
    }
    updatePads();
    kitSampleList.updateContent();
    setStatus("Placed " + juce::String(placed) + (placed == 1 ? " sample" : " samples") + " on empty pads");
}
void Browser::showUnplacedMenu() {
    juce::PopupMenu menu;
    menu.addSectionHeader("Put on pad " + juce::String(selectedPad) + " (" + padLabel(selectedPad) + ")");
    for (size_t i = 0; i < unassigned.size(); ++i)
        menu.addItem((int)i + 1, text(unassigned[i].name) + "  \xc2\xb7  "_u + soundLabel(unassigned[i].instrument));
    menu.addSeparator();
    menu.addItem(100000, "Fill empty pads", !unassigned.empty());
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&unplacedButton),
        [safe = juce::Component::SafePointer<Browser>(this)](int choice) {
            if (!safe || choice <= 0) return;
            if (choice == 100000) safe->fillEmptyPads();
            else safe->placeUnplaced(choice - 1);
        });
}
void Browser::createKitNow() {
    try {
        std::vector<std::pair<int, Sample>> slots;
        for (int n = 0; n < 128; ++n) if (pads[(size_t)n]) slots.emplace_back(n, *pads[(size_t)n]);
        auto name = ss(kitName.getText().trim());
        auto plan = makeKit(slots, name.empty() ? "SampleLib kit" : name);
        const bool tracks = host.setting("kitExport") == "tracks";
        create(plan, tracks, (tracks ? "Created folder \xe2\x80\x9c"_u : "Created kit track \xe2\x80\x9c"_u) + text(plan.name) + "\xe2\x80\x9d with "_u
                                 + juce::String((int)slots.size()) + (tracks ? " pad tracks" : " pads"));
    } catch (const std::exception& e) {setStatus(text(e.what()), true);}
}
void Browser::showExportMenu() {
    const bool tracks = host.setting("kitExport") == "tracks";
    juce::PopupMenu menu;
    menu.addItem(1, "One track \xe2\x80\x94 samplers in one FX container"_u, true, !tracks);
    menu.addItem(2, "Folder \xe2\x80\x94 MIDI track and a track per pad, for separate FX and pan"_u, true, tracks);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&exportButton),
        [safe = juce::Component::SafePointer<Browser>(this)](int choice) {
            if (!safe || choice <= 0) return;
            safe->host.setting("kitExport", choice == 2 ? "tracks" : "track");
            safe->createKit.setButtonText(choice == 2 ? "Create kit tracks" : "Create kit track");
            safe->repaint();
        });
}

// ----- Tag suggestions in the search box --------------------------------------------------
void Browser::requestFacets() {
    std::vector<std::string> args{"facets"};
    if (localChip.getToggleState()) args.push_back("--local");
    if (page == Page::jam) {args.push_back("--");args.push_back("type:loop");}  // packs and tempos that have loops
    std::string key;
    for (auto& a : args) key += a + '\x1f';
    if (key == facetsKey) return;
    facetsKey = key;
    schedule(Task::facets, std::move(args));
}
void Browser::updateTagPopup() {
    const auto value = query.getText();
    const int caret = query.getCaretPosition();
    int start = caret;
    while (start > 0 && !juce::CharacterFunctions::isWhitespace(value[start - 1])) --start;
    if (start >= value.length() || value[start] != '@') {hideTagPopup();return;}
    int end = caret;
    while (end < value.length() && !juce::CharacterFunctions::isWhitespace(value[end])) ++end;
    tagRange = {start, end};
    tagMatches = matchFacets(facets, ss(value.substring(start, caret).trimCharactersAtStart("@")));
    if (tagMatches.empty()) {hideTagPopup();return;}
    auto q = query.getBounds();
    const int width = std::clamp(q.getWidth(), 300, 420), height = std::min((int)tagMatches.size() * 26 + 2, std::max(120, getHeight() - q.getBottom() - 40));
    tagList.setBounds(std::clamp(q.getX() + 32 + juce::GlyphArrangement::getStringWidthInt(font(13.5f), value.substring(0, start)) - 24,
                                 q.getX(), std::max(q.getX(), getWidth() - width - 8)), q.getBottom() + 4, width, std::min(height, 26 * 12 + 2));
    tagList.updateContent();
    tagList.selectRow(0);
    tagList.setVisible(true);
    tagList.toFront(false);
}
void Browser::acceptTag(int row) {
    if (row < 0 || row >= (int)tagMatches.size()) return;
    const auto chosen = tagMatches[(size_t)row];
    hideTagPopup();
    query.setHighlightedRegion(tagRange);
    // On Browse, sounds and types are the chips' filters: set the chip rather than add a second, conflicting filter.
    if (page == Page::browse && (chosen.group == "sound" || chosen.group == "type")) {
        query.insertTextAtCaret({});
        if (chosen.group == "sound") setSoundFilter(chosen.label);
        else setTypeFilter(chosen.token.substr(5));
    } else query.insertTextAtCaret(text(chosen.token) + " ");
    query.grabKeyboardFocus();
    searchNow(true);
}
void Browser::hideTagPopup() {
    if (!tagList.isVisible()) return;
    tagList.setVisible(false);
    tagMatches.clear();
}

std::set<std::string> Browser::padFiles() const {
    std::set<std::string> used;
    for (auto& p : pads) if (p) used.insert(p->file);
    return used;
}
std::string Browser::roleOf(int n) const {
    if (!padRole[(size_t)n].empty()) return padRole[(size_t)n];
    for (auto& [role, note] : kitSlots()) if (note == n) return role;
    return {};
}
void Browser::applyKitPool(bool fresh) {
    if (fresh)
        for (int n = 0; n < 128; ++n)
            if (!padLocked[(size_t)n]) {pads[(size_t)n].reset();padRole[(size_t)n].clear();}
    auto used = padFiles();
    int changed = 0;
    for (auto& [role, note] : kitSlots()) {
        if (padLocked[(size_t)note] || (!fresh && pads[(size_t)note] && padRole[(size_t)note].empty())) continue;
        auto pick = nextFrom(kitPool, kitCursor, role, used);
        // Packs without open hats or claps still fill the pad with the nearest sound.
        if (!pick && role == "open hat") pick = nextFrom(kitPool, kitCursor, "hat", used);
        if (!pick && role == "clap") pick = nextFrom(kitPool, kitCursor, "snare", used);
        if (!pick) continue;
        used.insert(pick->file);
        pads[(size_t)note] = std::move(*pick);padRole[(size_t)note] = role;
        ++changed;
    }
    if (fresh) {
        unassigned.clear();
        kitName.setText(kitPool.scope == "Search results" ? juce::String("Random kit") : text(kitPool.scope) + " kit", true);
        kitName.setCaretPosition(0);
        if (!pads[(size_t)selectedPad]) selectedPad = 36;
    }
    updatePads();
    setStatus(fresh ? "Suggested " + juce::String(changed) + " pads from " + (kitPool.scope == "Search results" ? juce::String("your search") : text(kitPool.scope))
                          + " \xe2\x80\x94 Shift+R rerolls, L locks a pad"_u
                    : "Rerolled " + juce::String(changed) + (changed == 1 ? " pad" : " pads"));
}
void Browser::rerollPad(int n) {
    const auto role = roleOf(n);
    if (role.empty() || kitPool.roles.empty() || padLocked[(size_t)n]) return;
    auto used = padFiles();
    auto pick = nextFrom(kitPool, kitCursor, role, used);
    if (!pick) {setStatus("No other " + roleLabel(role).toLowerCase() + " in these suggestions", true);return;}
    pads[(size_t)n] = std::move(*pick);padRole[(size_t)n] = role;
    selectPad(n);updatePads();
    audition(pads[(size_t)n]);
}
void Browser::toggleLock(int n) {
    if (!pads[(size_t)n]) return;
    padLocked[(size_t)n] = !padLocked[(size_t)n];
    padGrid.repaint();
    setStatus((padLocked[(size_t)n] ? "Locked pad " : "Unlocked pad ") + juce::String(n));
}

// ----- Jam ------------------------------------------------------------------------
std::string Browser::jamRole(int slot) const {
    // Four rows of four, lowest notes bottom-left: rhythm, bass, music, then vocals and effects.
    static const std::array<const char*, jamSlots> roles{"drums", "drums", "drums", "percussion",
                                                         "bass", "bass", "percussion", "music",
                                                         "music", "music", "music", "music",
                                                         "vocal", "vocal", "fx", "fx"};
    return slot >= 0 && slot < jamSlots ? roles[(size_t)slot] : "";
}
void Browser::generateJam() {
    if (page != Page::jam) changePage(Page::jam);
    std::string bpm;
    if (auto tempo = jamTempo()) bpm = juce::String(tempo->first + .5, 1).toStdString() + ".." + juce::String(tempo->second - .5, 1).toStdString();
    auto key = jamKeyText();
    // With the boxes empty, locked loops fix the tempo and key that the rest must match.
    juce::StringArray kept;
    for (int i = 0; i < jamSlots; ++i) {
        if (!jamLocked[(size_t)i] || !jam[(size_t)i]) continue;
        const auto& s = *jam[(size_t)i];
        if (bpm.empty() && s.bpm) {bpm = std::to_string((int)std::round(*s.bpm));kept.add(juce::String(bpm) + " BPM");}
        if (key.empty() && !s.key.empty() && jamTonal(s.instrument)) {key = s.key;kept.add(text(key));}
    }
    if (!kept.isEmpty()) setStatus("Keeping " + kept.joinIntoString(", ") + " from locked pads \xe2\x80\x94 unlock them or set the boxes for another"_u);
    std::vector<std::string> args{"jam", "--seed", std::to_string(juce::Random::getSystemRandom().nextInt(1 << 30))};
    if (localChip.getToggleState()) args.push_back("--local");
    if (jamSource) {args.push_back("--library");args.push_back(jamSource->library);args.push_back("--folder");args.push_back(jamSource->path);}
    if (!bpm.empty()) {args.push_back("--bpm");args.push_back(bpm);}
    if (!key.empty()) {args.push_back("--key");args.push_back(key);}
    args.push_back("--");
    args.push_back(ss(searchWords(query.getText())));
    schedule(Task::jam, std::move(args));
}
std::optional<std::pair<double, double>> Browser::jamTempo() const { return parseTempo(ss(jamBpm.getText())); }
std::string Browser::jamKeyText() const { return jamKey.getSelectedId() > 1 ? ss(jamKey.getText()) : std::string(); }
juce::String Browser::jamMisfitFor(const Sample& s) const {
    if (jamPool.roles.empty() || !std::any_of(jam.begin(), jam.end(), [](auto& x) { return x.has_value(); })) return {};
    return text(jamMisfit(s, jamPool.low, jamPool.high, jamPool.key));
}
const Sample* Browser::jamRowSample(int row) const {
    return row >= 0 && row < (int)jamRows.size() && jamRows[(size_t)row] < (int)samples.size() ? &samples[(size_t)jamRows[(size_t)row]] : nullptr;
}
void Browser::refreshJamRows() {
    // The key box keeps loops in that key or its relative; drums and effects have none to match.
    const auto key = jamKeyText();
    jamRows.clear();
    for (int i = 0; i < (int)samples.size(); ++i)
        if (key.empty() || !jamTonal(samples[(size_t)i].instrument) || keysFit(key, samples[(size_t)i].key)) jamRows.push_back(i);
    if (jamSide == JamSide::loops) {jamList.deselectAllRows();jamList.updateContent();jamList.repaint();}
    repaint(sidebarHintArea.expanded(0, 8));
}
void Browser::setJamSide(JamSide s) {
    jamSide = s;
    jamSideLoops.setToggleState(s == JamSide::loops, juce::dontSendNotification);
    jamSideFolders.setToggleState(s == JamSide::folders, juce::dontSendNotification);
    jamList.deselectAllRows();
    jamList.updateContent();
    jamList.getVerticalScrollBar().setCurrentRangeStart(0);
    if (s == JamSide::folders) {
        requestFolders();
        rebuildFolderRows();
    }
    resized();repaint();
}
void Browser::setJamSource(std::optional<KitFolder> f) {
    jamSource = std::move(f);
    jamSourceChip.setButtonText(jamSource ? "From " + text(jamSource->name) + "  \xc3\x97"_u : juce::String());
    searchNow(true);
    resized();repaint();
}
void Browser::placeOnSlot(int row) {
    const auto* picked = jamRowSample(row);
    if (!picked || picked->file.empty()) return;
    const int slot = jamSelected;
    const bool blocked = jamLocked[(size_t)slot] && jam[(size_t)slot];
    assignSlot(slot, *picked);
    if (blocked) return;
    // Next empty pad, so several picks go down in a row.
    for (int i = 1; i < jamSlots; ++i)
        if (const int next = (slot + i) % jamSlots; !jam[(size_t)next]) {selectSlot(next);break;}
}
void Browser::applyJamPool(bool fresh) {
    std::set<std::string> used;
    for (auto& s : jam) if (s) used.insert(s->file);
    int changed = 0;
    for (int i = 0; i < jamSlots; ++i) {
        if (jamLocked[(size_t)i]) continue;
        if (fresh && jam[(size_t)i]) {used.erase(jam[(size_t)i]->file);jam[(size_t)i].reset();}
        auto pick = nextFrom(jamPool, jamCursor, jamRole(i), used);
        if (!pick) continue;
        used.insert(pick->file);
        jam[(size_t)i] = std::move(*pick);
        ++changed;
    }
    // Roles are where loops go first, not limits: pads whose role has nothing left take loops
    // from the roles with the most to spare, so a pack of only drums and vocals still fills 16 pads.
    int borrowed = 0;
    for (int i = 0; i < jamSlots; ++i) {
        if (jamLocked[(size_t)i] || jam[(size_t)i]) continue;
        auto pick = spareJamLoop(used);
        if (!pick) break;
        used.insert(pick->file);
        jam[(size_t)i] = std::move(*pick);
        ++changed;++borrowed;
    }
    updateJam();
    const auto mid = (jamPool.low + jamPool.high) / 2;
    setStatus((fresh ? "Chose " : "Rerolled ") + juce::String(changed) + (changed == 1 ? " loop" : " loops") + " at "
              + juce::String((int)std::round(mid)) + " BPM" + (jamPool.key.empty() ? juce::String() : ", " + text(jamPool.key))
              + (jamSource ? " from " + text(jamSource->name) : juce::String())
              + (borrowed > 0 ? " \xe2\x80\x94 "_u + juce::String(borrowed) + (borrowed == 1 ? " pad" : " pads") + " filled from other roles" : juce::String()));
}
std::optional<Sample> Browser::spareJamLoop(const std::set<std::string>& used) {
    std::string best;
    size_t most = 0;
    for (auto& [role, list] : jamPool.roles) {
        const auto left = (size_t)std::count_if(list.begin(), list.end(), [&](auto& s) { return !s.file.empty() && !used.contains(s.file); });
        if (left > most) {most = left;best = role;}
    }
    if (best.empty()) return {};
    return nextFrom(jamPool, jamCursor, best, used);
}
void Browser::rerollSlot(int i) {
    if (i < 0 || i >= jamSlots || jamLocked[(size_t)i] || jamPool.roles.empty()) return;
    std::set<std::string> used;
    for (auto& s : jam) if (s) used.insert(s->file);
    // A pad keeps the kind of loop it holds when rerolled; an empty one tries its own role, then any spare loop.
    const auto role = jam[(size_t)i] ? sl::jamRole(jam[(size_t)i]->instrument) : jamRole(i);
    auto pick = nextFrom(jamPool, jamCursor, role, used);
    if (!pick) pick = spareJamLoop(used);
    if (!pick) {setStatus("No other loops at this tempo and key", true);return;}
    jam[(size_t)i] = std::move(*pick);
    selectSlot(i);updateJam();
    audition(jam[(size_t)i]);
}
void Browser::selectSlot(int i, bool doAudition) {
    jamSelected = std::clamp(i, 0, jamSlots - 1);
    jamGrid.selected = jamFirstNote + jamSelected;
    jamGrid.repaint();
    repaint(sidebarHintArea.expanded(0, 8));  // the double-click target follows the selection
    updateSelection(doAudition);
}
void Browser::dropOnSlot(int i, const juce::String& description) {
    if (i < 0 || i >= jamSlots) return;
    if (description.startsWith("slot:")) {
        const int source = description.fromFirstOccurrenceOf(":", false, false).getIntValue() - jamFirstNote;
        if (source < 0 || source >= jamSlots || source == i) return;
        std::swap(jam[(size_t)source], jam[(size_t)i]);
        std::swap(jamLocked[(size_t)source], jamLocked[(size_t)i]);
    } else {
        auto s = sampleForFile(description);
        if (!s || s->file.empty()) {setStatus("Only samples available on this machine can go on a pad", true);return;}
        assignSlot(i, *s);
    }
    selectSlot(i);updateJam();
}
void Browser::updateJam() {
    jamGrid.selected = jamFirstNote + jamSelected;
    jamGrid.refresh();
    repaint(sidebarHintArea.expanded(0, 8));
    updateSelection();
    repaint();
}
void Browser::createJamTrack() {
    try {
        std::vector<std::pair<int, Sample>> slots;
        for (int i = 0; i < jamSlots; ++i) if (jam[(size_t)i]) slots.emplace_back(jamFirstNote + i, *jam[(size_t)i]);
        const auto mid = (int)std::round((jamPool.low + jamPool.high) / 2);
        juce::String name = "Jam";
        if (mid > 0) name << " " << mid << " BPM";
        if (!jamPool.key.empty()) name << " " << text(jamPool.key);
        auto plan = makeKit(slots, ss(name), true);
        create(plan, false, "Created jam track \xe2\x80\x9c"_u + name + "\xe2\x80\x9d \xe2\x80\x94 "_u + noteName(jamFirstNote) + "\xe2\x80\x93"_u
                                + noteName(jamFirstNote + jamSlots - 1));
    } catch (const std::exception& e) {setStatus(text(e.what()), true);}
}

// ----- Table ----------------------------------------------------------------------
int Browser::getNumRows() { return (int)samples.size(); }
void Browser::paintRowBackground(juce::Graphics& g, int, int w, int h, bool on) {
    if (on) g.fillAll(accent.withAlpha(.13f));
    g.setColour(hairline);g.fillRect(0, h - 1, w, 1);
}
void Browser::paintCell(juce::Graphics& g, int row, int col, int w, int h, bool on) {
    if (row < 0 || row >= (int)samples.size()) return;
    const auto& s = samples[(size_t)row];
    const bool offline = s.file.empty();
    g.setFont(font(12.5f));
    g.setColour(muted);
    auto cell = juce::Rectangle<int>(10, 0, w - 14, h);
    switch (col) {
    case 9:
        if (!playingFile.empty() && s.file == playingFile) drawIcon(g, Icon::play, {11.f, (h - 11) / 2.f, 11.f, 11.f}, accent);
        else if (on) drawIcon(g, Icon::play, {11.f, (h - 11) / 2.f, 11.f, 11.f}, muted.withAlpha(.6f));
        return;
    case 1: {
        auto area = juce::Rectangle<int>(2, 0, w - 8, h);
        if (s.favourite) {
            g.setColour(warn);g.setFont(font(11.f));
            g.drawText("\xe2\x98\x85"_u, area.removeFromLeft(14), juce::Justification::centredLeft);
            area.removeFromLeft(2);
        }
        // In similar results, how close each is.
        if (auto it = similarity.find(s.id); it != similarity.end() && !narrow()) {
            auto meter = area.removeFromRight(70);
            area.removeFromRight(8);
            auto bar = meter.removeFromLeft(34).withSizeKeepingCentre(34, 4).toFloat();
            g.setColour(line);g.fillRoundedRectangle(bar, 2.f);
            g.setColour(accent.withAlpha(.85f));g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * (float)std::clamp(it->second, 0.0, 1.0)), 2.f);
            g.setColour(muted);g.setFont(font(11.f));
            g.drawText(juce::String((int)std::round(it->second * 100)) + "%", meter, juce::Justification::centredRight);
        }
        if (offline) {
            g.setFont(font(10.5f));
            const int tw = 50;
            auto badge = area.removeFromRight(tw).withSizeKeepingCentre(tw, 18);
            g.setColour(line);g.drawRoundedRectangle(badge.toFloat(), 4.f, 1.f);
            g.setColour(faint);g.drawText("Offline", badge, juce::Justification::centred);
        }
        if (narrow()) {
            g.setFont(font(12.5f, false));g.setColour(offline ? faint : on ? ink : ink.withAlpha(.9f));
            g.drawText(text(s.name), area.withHeight(h / 2 + 2).withTrimmedTop(4), juce::Justification::centredLeft, true);
            juce::String meta = soundLabel(s.instrument) + " · "_u + typeLabel(s.type);
            if (s.bpm) meta << " · "_u << bpmLabel(s.bpm) << " BPM";
            if (!s.key.empty()) meta << " · "_u << text(s.key);
            meta << " · "_u << lengthLabel(s.duration);
            g.setFont(font(11.f));g.setColour(faint);
            g.drawText(meta, area.withTrimmedTop(h / 2), juce::Justification::centredLeft, true);
            return;
        }
        g.setFont(font(12.5f));g.setColour(offline ? faint : on ? ink : ink.withAlpha(.9f));
        g.drawText(text(s.name), area, juce::Justification::centredLeft, true);
        return;
    }
    case 2:
        if (!s.instrument.empty()) dot(g, 10.f, h / 2.f, soundColour(s.instrument));
        g.drawText(soundLabel(s.instrument), cell.withTrimmedLeft(s.instrument.empty() ? 0 : 13), juce::Justification::centredLeft, true);
        return;
    case 3: g.drawText(typeLabel(s.type), cell, juce::Justification::centredLeft, true);return;
    case 4:
        // Measured rather than named: faint, with "≈".
        if (s.detectedKey) g.setColour(faint);
        g.drawText(s.key.empty() ? juce::String("–"_u) : (s.detectedKey ? "\xe2\x89\x88 "_u : juce::String()) + text(s.key), cell, juce::Justification::centredLeft, true);
        return;
    case 5: g.drawText(noteName(s.note), cell, juce::Justification::centredLeft, true);return;
    case 6:
        if (s.detectedBpm) g.setColour(faint);
        g.drawText((s.detectedBpm ? "\xe2\x89\x88 "_u : juce::String()) + bpmLabel(s.bpm), cell, juce::Justification::centredLeft, true);
        return;
    case 7: g.drawText(lengthLabel(s.duration), cell, juce::Justification::centredLeft, true);return;
    case 8: g.setColour(faint);g.drawText(formatLabel(s), cell, juce::Justification::centredLeft, true);return;
    default: return;
    }
}
void Browser::sortOrderChanged(int col, bool forwards) {
    auto rank = [&](const Sample& s) -> std::pair<bool, std::variant<std::string, double>> {
        switch (col) {
        case 2: return {s.instrument.empty(), s.instrument};
        case 3: return {s.type == "unknown", s.type};
        case 4: return {s.key.empty(), s.key};
        case 5: return {!s.note, (double)s.note.value_or(0)};
        case 6: return {!s.bpm, s.bpm.value_or(0)};
        case 7: return {!s.duration, s.duration.value_or(0)};
        case 8: return {!s.rate, (double)s.rate.value_or(0) * 100 + s.bits.value_or(0)};
        default: return {false, juce::String(s.name).toLowerCase().toStdString()};
        }
    };
    std::stable_sort(samples.begin(), samples.end(), [&](const Sample& a, const Sample& b) {
        auto ra = rank(a), rb = rank(b);
        if (ra.first != rb.first) return rb.first;  // missing values last either way
        return forwards ? ra.second < rb.second : rb.second < ra.second;
    });
    table.deselectAllRows();table.updateContent();table.repaint();kitSampleList.updateContent();
    updateSelection();
}
void Browser::selectedRowsChanged(int) { updateSelection(autoToggle.getToggleState()); }
void Browser::cellDoubleClicked(int row, int, const juce::MouseEvent& e) {
    if (!e.mods.isPopupMenu() && row >= 0 && row < (int)samples.size()) audition(samples[(size_t)row]);
}
void Browser::cellClicked(int row, int, const juce::MouseEvent& e) {
    if (!e.mods.isPopupMenu() || row < 0 || row >= (int)samples.size()) return;
    const auto s = samples[(size_t)row];
    const bool local = !s.file.empty();
    juce::PopupMenu menu;
    menu.addItem(1, "Preview", local);
    menu.addItem(2, "Insert on track", local);
    menu.addItem(3, "Add to pad…"_u, local);
    menu.addItem(4, "Build RS5K track", local);
    menu.addSeparator();
    menu.addItem(6, "Find similar sounds (S)");
    menu.addItem(7, "Slice into a kit\xe2\x80\xa6"_u, local && s.type == "loop");
    menu.addItem(9, "Map the sounds around it (M)");
    menu.addItem(8, s.favourite ? "Remove from favourites (F)" : "Add to favourites (F)");
    menu.addSeparator();
    menu.addItem(5, "Reveal in Finder", local);
    menu.showMenuAsync(juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<Browser>(this), s](int choice) {
        if (!safe) return;
        if (choice == 1) safe->audition(s);
        if (choice == 2) safe->insertSelection();
        if (choice == 3) safe->showPadMenu(s, &safe->addPadButton);
        if (choice == 4) safe->buildSelection();
        if (choice == 5) juce::File(text(s.file)).revealToUser();
        if (choice == 6) safe->findSimilar(s);
        if (choice == 7) safe->sliceLoop(s);
        if (choice == 8) safe->toggleFavourite(s);
        if (choice == 9) {safe->mapTrail.clear();safe->mapAround(s);}
    });
}
juce::var Browser::getDragSourceDescription(const juce::SparseSet<int>& rows) {
    if (rows.size() == 0) return {};
    const int row = rows[0];
    return row >= 0 && row < (int)samples.size() && !samples[(size_t)row].file.empty() ? juce::var(text(samples[(size_t)row].file)) : juce::var();
}
bool Browser::shouldDropFilesWhenDraggedExternally(const juce::DragAndDropTarget::SourceDetails& source, juce::StringArray& files, bool& canMove) {
    auto file = source.description.toString();
    if (file.startsWith("pad:")) {
        const int n = file.fromFirstOccurrenceOf(":", false, false).getIntValue();
        file = n >= 0 && n < 128 && pads[(size_t)n] ? text(pads[(size_t)n]->file) : juce::String();
    } else if (file.startsWith("slot:")) {
        const int i = file.fromFirstOccurrenceOf(":", false, false).getIntValue() - jamFirstNote;
        file = i >= 0 && i < jamSlots && jam[(size_t)i] ? text(jam[(size_t)i]->file) : juce::String();
    } else if (file.startsWith("unplaced:")) {
        const int i = file.fromFirstOccurrenceOf(":", false, false).getIntValue();
        file = i >= 0 && i < (int)unassigned.size() ? text(unassigned[(size_t)i].file) : juce::String();
    }
    if (source.sourceComponent == nullptr || file.isEmpty() || !juce::File(file).existsAsFile()) return false;
    files.add(file);canMove = false;
    return true;
}

// ----- Keyboard ---------------------------------------------------------------------
bool Browser::keyPressed(const juce::KeyPress& key) {
    const auto cmd = juce::ModifierKeys::commandModifier;
    if (key == juce::KeyPress('f', cmd, 0) || (key.getTextCharacter() == '/' && !query.hasKeyboardFocus(true))) {
        if (similarTo && page == Page::browse) clearSimilar();
        query.grabKeyboardFocus();query.selectAll();return true;
    }
    if (key == juce::KeyPress('1', cmd, 0)) {changePage(Page::browse);return true;}
    if (key == juce::KeyPress('2', cmd, 0)) {changePage(Page::instruments);return true;}
    if (key == juce::KeyPress('3', cmd, 0)) {changePage(Page::kits);return true;}
    if (key == juce::KeyPress('4', cmd, 0)) {changePage(Page::jam);return true;}
    if (key == juce::KeyPress('5', cmd, 0)) {changePage(Page::slice);return true;}
    if (key == juce::KeyPress('6', cmd, 0)) {changePage(Page::map);return true;}
    if (page == Page::map && mapView.map()) {
        // Arrows step to the nearest sound that way; Return moves the map there; Backspace goes back.
        const int code = key.getKeyCode();
        if (code == juce::KeyPress::leftKey) {mapView.step(-1, 0);return true;}
        if (code == juce::KeyPress::rightKey) {mapView.step(1, 0);return true;}
        if (code == juce::KeyPress::upKey) {mapView.step(0, -1);return true;}
        if (code == juce::KeyPress::downKey) {mapView.step(0, 1);return true;}
        if (key == juce::KeyPress::returnKey) {if (auto* s = mapView.selectedSample()) mapAround(*s);return true;}
        if (key == juce::KeyPress::backspaceKey) {mapBack.triggerClick();return true;}
        if (key.getTextCharacter() == 'p' || key.getTextCharacter() == 'P') {mapToPads();return true;}
    }
    if (page == Page::slice && slicer->handleKey(key)) return true;
    if (key == juce::KeyPress::escapeKey) {stopPreview();return true;}
    if (key == juce::KeyPress::spaceKey) {togglePreview();return true;}
    if (page == Page::browse) {
        if (key == juce::KeyPress::returnKey) {insertSelection();return true;}
        if (key.getTextCharacter() == 'p' || key.getTextCharacter() == 'P') {addPadButton.triggerClick();return true;}
        if (key.getTextCharacter() == 'm' || key.getTextCharacter() == 'M') {
            if (auto s = selection()) {mapTrail.clear();mapAround(*s);}
            return true;
        }
        if (auto letter = juce::CharacterFunctions::toLowerCase(key.getTextCharacter()); letter == 's' || letter == 'f') {
            if (auto s = selection()) letter == 's' ? findSimilar(*s) : toggleFavourite(*s);
            return true;
        }
    }
    const auto letter = juce::CharacterFunctions::toLowerCase(key.getTextCharacter());
    if (page == Page::jam) {
        if (letter == 'g') {generateJam();return true;}
        if (letter == 's') {similarForPad(true, jamSelected);return true;}
        if (letter == 'r') {key.getModifiers().isShiftDown() ? rerollJam.triggerClick() : rerollSlot(jamSelected);return true;}
        if (letter == 'l' && jam[(size_t)jamSelected]) {jamLocked[(size_t)jamSelected] = !jamLocked[(size_t)jamSelected];updateJam();return true;}
        if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) {
            jam[(size_t)jamSelected].reset();jamLocked[(size_t)jamSelected] = false;updateJam();return true;
        }
        const int columns = jamGrid.fillColumns();
        int next = -1;
        if (key == juce::KeyPress::leftKey) next = jamSelected - 1;
        if (key == juce::KeyPress::rightKey) next = jamSelected + 1;
        if (key == juce::KeyPress::upKey) next = jamSelected + columns;
        if (key == juce::KeyPress::downKey) next = jamSelected - columns;
        if (next != -1) {
            if (next >= 0 && next < jamSlots) selectSlot(next, autoToggle.getToggleState());
            return true;
        }
    }
    if (foldersShown() && folderList().hasKeyboardFocus(true)
        && (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)) {
        if (auto* f = currentFolder(); f && f->branch) {
            const auto id = f->library + '\x1f' + f->path;
            if (key == juce::KeyPress::rightKey) expanded.insert(id); else expanded.erase(id);
            rebuildFolderRows();
        }
        return true;
    }
    if (page == Page::kits) {
        if (letter == 'r') {key.getModifiers().isShiftDown() ? rerollKit.triggerClick() : rerollPad(selectedPad);return true;}
        if (letter == 'l') {toggleLock(selectedPad);return true;}
        if (letter == 's') {similarForPad(false, selectedPad);return true;}
        if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) {padClear.triggerClick();return true;}
        auto notes = visibleNotes();
        auto it = std::find(notes.begin(), notes.end(), selectedPad);
        if (it != notes.end()) {
            const int i = (int)(it - notes.begin()), columns = gmLayout.getToggleState() ? (padGrid.getWidth() < 560 ? 4 : 6) : padGrid.fillColumns();
            int next = -1;
            if (key == juce::KeyPress::leftKey) next = i - 1;
            if (key == juce::KeyPress::rightKey) next = i + 1;
            // In the 16-pad grid higher rows hold higher notes.
            if (key == juce::KeyPress::upKey) next = gmLayout.getToggleState() ? i - columns : i + columns;
            if (key == juce::KeyPress::downKey) next = gmLayout.getToggleState() ? i + columns : i - columns;
            if (next != -1) {
                if (next >= 0 && next < (int)notes.size()) selectPad(notes[(size_t)next], autoToggle.getToggleState());
                return true;
            }
        }
    }
    return false;
}

// ----- Layout and painting ------------------------------------------------------------
void Browser::resized() {
    auto area = getLocalBounds();
    const bool thin = narrow();
    headerArea = area.removeFromTop(48);
    {
        auto h = headerArea.reduced(thin ? 8 : 12, 9);
        settingsButton.setBounds(h.removeFromRight(30));
        h.removeFromRight(2);
        dockButton.setBounds(h.removeFromRight(30));
        h.removeFromLeft(thin ? 22 : 104);
        const int kitsWidth = 48, browseWidth = thin ? 66 : 74, instrumentsWidth = thin ? 92 : 104,
                  jamWidth = 48, sliceWidth = 54, mapWidth = 52,
                  tabsWidth = browseWidth + instrumentsWidth + kitsWidth + jamWidth + sliceWidth + mapWidth + 6;
        tabsArea = h.removeFromLeft(tabsWidth).withSizeKeepingCentre(tabsWidth, 32);
        auto t = tabsArea.reduced(3);
        browseTab.setBounds(t.removeFromLeft(browseWidth));
        instrumentsTab.setBounds(t.removeFromLeft(instrumentsWidth));
        kitsTab.setBounds(t.removeFromLeft(kitsWidth));
        jamTab.setBounds(t.removeFromLeft(jamWidth));
        sliceTab.setBounds(t.removeFromLeft(sliceWidth));
        mapTab.setBounds(t.removeFromLeft(mapWidth));
    }
    statusArea = area.removeFromBottom(26);

    const bool browse = page == Page::browse, instruments = page == Page::instruments, kits = page == Page::kits, jamPage = page == Page::jam,
               slicePage = page == Page::slice, mapPage = page == Page::map;
    for (juce::Component* c : {(juce::Component*)&table, (juce::Component*)&waveform, (juce::Component*)&playButton,
                               (juce::Component*)&loopToggle, (juce::Component*)&autoToggle, (juce::Component*)&volume,
                               (juce::Component*)&addPadButton, (juce::Component*)&buildButton, (juce::Component*)&insertButton,
                               (juce::Component*)&allChip, (juce::Component*)&oneShotChip, (juce::Component*)&loopChip,
                               (juce::Component*)&soundChip, (juce::Component*)&savedChip, (juce::Component*)&similarButton,
                               (juce::Component*)&sliceButton})
        c->setVisible(browse);
    similarChip.setVisible(browse && similarTo.has_value());
    slicer->setVisible(slicePage);
    sliceList.setVisible(false);
    for (juce::Component* c : {(juce::Component*)&mapView, (juce::Component*)&mapBack, (juce::Component*)&mapPads}) c->setVisible(mapPage);
    mapList.setVisible(false);
    mapInfoArea = {};
    for (juce::Component* c : {(juce::Component*)&candidateList, (juce::Component*)&regionList, (juce::Component*)&keyMap,
                               (juce::Component*)&gmSwitch, (juce::Component*)&loadPadsButton, (juce::Component*)&buildInstrumentButton})
        c->setVisible(instruments);
    for (juce::Component* c : {(juce::Component*)&kitName, (juce::Component*)&padsLayout, (juce::Component*)&gmLayout,
                               (juce::Component*)&padView, (juce::Component*)&exportButton, (juce::Component*)&padPlay,
                               (juce::Component*)&padMove, (juce::Component*)&padClear, (juce::Component*)&clearAll,
                               (juce::Component*)&createKit, (juce::Component*)&suggestButton, (juce::Component*)&rerollKit})
        c->setVisible(kits);
    for (juce::Component* c : {(juce::Component*)&sideSamples, (juce::Component*)&sideFolders, (juce::Component*)&sideUnplaced,
                               (juce::Component*)&loadFolderButton, (juce::Component*)&randomHereButton, (juce::Component*)&fillEmptyButton,
                               (juce::Component*)&unplacedButton})
        c->setVisible(false);
    for (juce::Component* c : {(juce::Component*)&jamBpm, (juce::Component*)&jamKey, (juce::Component*)&generateButton,
                               (juce::Component*)&rerollJam, (juce::Component*)&createJam, (juce::Component*)&jamGrid})
        c->setVisible(jamPage);
    bankDown.setVisible(kits && !gmLayout.getToggleState());
    bankUp.setVisible(bankDown.isVisible());
    localChip.setVisible(browse || instruments);
    emptyArea = {};infoArea = {};listHeaderArea = {};detailArea = {};mappingArea = {};kitToolbarArea = {};
    padBarArea = {};kitFooterArea = {};instrumentFooterArea = {};sidebarHintArea = {};notesArea = {};
    jamToolbarArea = {};jamInfoArea = {};jamBarArea = {};jamFooterArea = {};

    if (browse) {
        auto search = area.removeFromTop(thin ? 86 : 56).reduced(thin ? 10 : 16, 0);
        if (thin) {
            query.setBounds(search.removeFromTop(44).withSizeKeepingCentre(search.getWidth(), 32));
            auto chips = search.removeFromTop(30);
            for (auto* c : {&localChip, &allChip, &oneShotChip, &loopChip, &soundChip, &savedChip}) {
                const int w = juce::GlyphArrangement::getStringWidthInt(font(12.f), c->getButtonText()) + 22;
                c->setBounds(chips.removeFromLeft(w).withSizeKeepingCentre(w, 26));chips.removeFromLeft(5);
            }
            if (similarTo) {
                // Over the search box: the words are not part of a similar search.
                auto q = query.getBounds().reduced(36, 3);
                similarChip.setBounds(q.removeFromLeft(std::min(q.getWidth(), juce::GlyphArrangement::getStringWidthInt(font(12.f), similarChip.getButtonText()) + 26)));
            }
        } else {
            search = search.withSizeKeepingCentre(search.getWidth(), 34);
            auto chips = search.removeFromRight(0);
            const int countWidth = 92;
            auto row = search;
            row.removeFromRight(countWidth);
            for (auto* c : {&soundChip, &loopChip, &oneShotChip, &allChip, &localChip, &savedChip}) {
                const int w = juce::GlyphArrangement::getStringWidthInt(font(12.f), c->getButtonText()) + 24;
                c->setBounds(row.removeFromRight(w).withSizeKeepingCentre(w, 28));
                row.removeFromRight(c == &allChip || c == &localChip ? 12 : 6);
            }
            juce::ignoreUnused(chips);
            query.setBounds(row.withTrimmedRight(4));
            if (similarTo) {
                auto q = row.reduced(36, 3);
                similarChip.setBounds(q.removeFromLeft(std::min(q.getWidth() - 40, juce::GlyphArrangement::getStringWidthInt(font(12.f), similarChip.getButtonText()) + 26)));
            }
        }
        const bool shortPanel = !thin && getHeight() < 480;
        const int previewHeight = thin ? 206 : shortPanel ? 56 : 156;
        auto preview = area.removeFromBottom(previewHeight).reduced(thin ? 10 : 16, 12);
        if (thin) {
            infoArea = preview.removeFromTop(20);
            preview.removeFromTop(6);
            waveform.setBounds(preview.removeFromTop(64));
            preview.removeFromTop(8);
            auto transport = preview.removeFromTop(32);
            playButton.setBounds(transport.removeFromLeft(32));transport.removeFromLeft(8);
            loopToggle.setBounds(transport.removeFromLeft(56).withSizeKeepingCentre(56, 26));transport.removeFromLeft(5);
            autoToggle.setBounds(transport.removeFromLeft(80).withSizeKeepingCentre(80, 26));transport.removeFromLeft(10);
            similarButton.setBounds(transport.removeFromRight(72));transport.removeFromRight(8);
            sliceButton.setVisible(false);
            volume.setBounds(transport.withSizeKeepingCentre(transport.getWidth(), 20));
            preview.removeFromTop(10);
            auto actions = preview.removeFromTop(30);
            const int w = (actions.getWidth() - 12) / 3;
            addPadButton.setBounds(actions.removeFromLeft(w));actions.removeFromLeft(6);
            buildButton.setBounds(actions.removeFromLeft(w));actions.removeFromLeft(6);
            insertButton.setBounds(actions);
            insertButton.setButtonText("Insert");addPadButton.setButtonText("Pad  \xe2\x96\xbe"_u);buildButton.setButtonText("RS5K");
        } else if (shortPanel) {
            // Short docker: one row with transport, an inline waveform and the actions.
            auto row = preview.withSizeKeepingCentre(preview.getWidth(), 32);
            playButton.setBounds(row.removeFromLeft(32));row.removeFromLeft(8);
            loopToggle.setBounds(row.removeFromLeft(58).withSizeKeepingCentre(58, 28));row.removeFromLeft(6);
            autoToggle.setBounds(row.removeFromLeft(84).withSizeKeepingCentre(84, 28));row.removeFromLeft(30);
            volume.setBounds(row.removeFromLeft(80).withSizeKeepingCentre(80, 20));row.removeFromLeft(12);
            insertButton.setButtonText("Insert");addPadButton.setButtonText("Pad  \xe2\x96\xbe"_u);buildButton.setButtonText("RS5K");
            insertButton.setBounds(row.removeFromRight(80));row.removeFromRight(6);
            buildButton.setBounds(row.removeFromRight(64));row.removeFromRight(6);
            addPadButton.setBounds(row.removeFromRight(70));row.removeFromRight(8);
            sliceButton.setBounds(row.removeFromRight(56));row.removeFromRight(6);
            similarButton.setBounds(row.removeFromRight(70));row.removeFromRight(12);
            waveform.setBounds(row);
            waveform.setVisible(row.getWidth() > 60);
        } else {
            auto actions = preview.removeFromBottom(32);
            preview.removeFromBottom(10);
            infoArea = preview.removeFromLeft(std::min(320, preview.getWidth() / 3));
            preview.removeFromLeft(16);
            waveform.setBounds(preview);
            playButton.setBounds(actions.removeFromLeft(32));actions.removeFromLeft(10);
            loopToggle.setBounds(actions.removeFromLeft(58).withSizeKeepingCentre(58, 28));actions.removeFromLeft(6);
            autoToggle.setBounds(actions.removeFromLeft(84).withSizeKeepingCentre(84, 28));actions.removeFromLeft(34);
            volume.setBounds(actions.removeFromLeft(100).withSizeKeepingCentre(100, 20));
            insertButton.setButtonText("Insert on track");addPadButton.setButtonText("Add to pad  \xe2\x96\xbe"_u);buildButton.setButtonText("Build RS5K");
            insertButton.setBounds(actions.removeFromRight(128));actions.removeFromRight(8);
            buildButton.setBounds(actions.removeFromRight(100));actions.removeFromRight(8);
            addPadButton.setBounds(actions.removeFromRight(112));actions.removeFromRight(16);
            sliceButton.setBounds(actions.removeFromRight(64));actions.removeFromRight(6);
            similarButton.setBounds(actions.removeFromRight(80));
        }
        table.setBounds(area);
        emptyArea = area.withTrimmedTop(28);
        auto& header = table.getHeader();
        const int w = area.getWidth() - table.getVerticalScrollBar().getWidth();
        table.setRowHeight(thin ? 42 : 30);
        table.setHeaderHeight(thin ? 0 : 28);
        header.setColumnVisible(2, !thin);header.setColumnVisible(3, !thin);
        header.setColumnVisible(4, w >= 940);header.setColumnVisible(5, w >= 720);
        header.setColumnVisible(6, !thin);header.setColumnVisible(7, !thin);header.setColumnVisible(8, w >= 820);
        int fixed = 0;
        for (int id = 2; id <= 9; ++id) if (header.isColumnVisible(id)) fixed += header.getColumnWidth(id);
        header.setColumnWidth(1, std::max(120, w - fixed));
    }
    if (instruments) {
        auto left = thin ? area.removeFromTop(area.getHeight() * 45 / 100) : area.removeFromLeft(std::min(420, area.getWidth() * 2 / 5));
        auto search = left.removeFromTop(56).reduced(thin ? 10 : 16, 11);
        localChip.setBounds(search.removeFromRight(92).withSizeKeepingCentre(92, 28));
        search.removeFromRight(8);
        query.setBounds(search);
        listHeaderArea = left.removeFromTop(26);
        candidateList.setBounds(left);
        emptyArea = left;
        detailArea = area.reduced(thin ? 10 : 22, thin ? 10 : 16);
        auto d = detailArea;
        // Footer first so Build stays reachable in a short docker; mapping and regions take what is left.
        instrumentFooterArea = d.removeFromBottom(32);
        auto f = instrumentFooterArea;
        buildInstrumentButton.setBounds(f.removeFromRight(144));f.removeFromRight(8);
        loadPadsButton.setBounds(f.removeFromRight(116));f.removeFromRight(14);
        gmSwitch.setBounds(f.removeFromRight(110));
        d.removeFromBottom(12);
        d.removeFromTop(thin ? 50 : 66);
        if (auto* c = selectedCandidate(); c && !c->notes.empty() && d.getHeight() > 60) notesArea = d.removeFromTop(22);
        d.removeFromTop(12);
        const int mappingHeight = thin ? 112 : 136;
        if (d.getHeight() >= mappingHeight) {
            mappingArea = d.removeFromTop(mappingHeight);
            keyMap.setBounds(mappingArea.reduced(14, 0).withTrimmedTop(38).withTrimmedBottom(26));
        }
        keyMap.setVisible(!mappingArea.isEmpty() && selectedCandidate());
        d.removeFromTop(12);
        regionList.setVisible(!thin && d.getHeight() > 60);
        regionList.setBounds(d.withTrimmedTop(24));
    }
    if (kits) {
        const bool sidebar = getWidth() >= 820;
        kitSampleList.setVisible(sidebar);
        if (sidebar) {
            auto column = area.removeFromLeft(300);
            auto s = column.removeFromTop(56).reduced(12, 10);
            query.setBounds(s.withTrimmedLeft(2));
            auto tabs = column.removeFromTop(30).reduced(12, 0);
            const int third = tabs.getWidth() / 3;
            sideSamples.setBounds(tabs.removeFromLeft(third - 6).reduced(0, 1));
            sideFolders.setBounds(tabs.removeFromLeft(third - 6).reduced(0, 1));
            sideUnplaced.setBounds(tabs.reduced(0, 1));
            for (auto* b : {&sideSamples, &sideFolders, &sideUnplaced}) b->setVisible(true);
            sidebarHintArea = column.removeFromTop(26).withTrimmedLeft(16).withTrimmedTop(4);
            if (side != Side::samples) {
                auto actions = column.removeFromBottom(46).reduced(12, 8);
                if (side == Side::folders) {
                    loadFolderButton.setBounds(actions.removeFromLeft(86));actions.removeFromLeft(6);
                    randomHereButton.setBounds(actions);
                    loadFolderButton.setVisible(true);randomHereButton.setVisible(true);
                } else {
                    fillEmptyButton.setBounds(actions);fillEmptyButton.setVisible(true);
                }
            }
            kitSampleList.setBounds(column.withTrimmedTop(2));
        }
        query.setVisible(sidebar);
        auto main = area.reduced(thin ? 10 : 18, 14);
        kitToolbarArea = main.removeFromTop(32);
        const bool compactKit = !thin && getHeight() < 480;
        auto t = kitToolbarArea;
        // Wide enough for the name, leaving room for the pad count and layout switch.
        const int nameWidth = juce::GlyphArrangement::getStringWidthInt(font(17.f, true), kitName.getText()) + 24;
        kitName.setBounds(t.removeFromLeft(std::clamp(nameWidth, 140, std::max(140, t.getWidth() - (thin ? 290 : 340)))));
        auto seg = t.removeFromRight(thin ? 186 : 204).withSizeKeepingCentre(thin ? 186 : 204, 30);
        gmLayout.setBounds(seg.removeFromRight(seg.getWidth() * 56 / 100).reduced(3));
        padsLayout.setBounds(seg.reduced(3));
        t.removeFromRight(12);
        bankUp.setBounds(t.removeFromRight(28).withSizeKeepingCentre(28, 28));
        t.removeFromRight(58);
        bankDown.setBounds(t.removeFromRight(28).withSizeKeepingCentre(28, 28));
        main.removeFromTop(compactKit ? 8 : 12);
        const bool shortPanel = !thin && getHeight() < 480;
        if (!shortPanel) {
            kitFooterArea = main.removeFromBottom(32);
            auto f = kitFooterArea;
            suggestButton.setBounds(f.removeFromLeft(thin ? 118 : 128));f.removeFromLeft(6);
            rerollKit.setBounds(f.removeFromLeft(72));f.removeFromLeft(12);
            exportButton.setBounds(f.removeFromRight(34));
            createKit.setBounds(f.removeFromRight(thin ? 124 : 140));f.removeFromRight(8);
            clearAll.setBounds(f.removeFromRight(thin ? 72 : 86));
            kitFooterArea = kitFooterArea.withLeft(rerollKit.getRight() + 12);
            main.removeFromBottom(12);
        }
        padBarArea = main.removeFromBottom(thin && !unassigned.empty() ? 84 : 44);
        auto bar = padBarArea.reduced(8, 7);
        if (shortPanel) {
            // Short docker: kit actions share the selected-pad bar.
            suggestButton.setBounds(bar.removeFromLeft(118));bar.removeFromLeft(6);
            rerollKit.setBounds(bar.removeFromLeft(68));bar.removeFromLeft(12);
            exportButton.setBounds(bar.removeFromRight(32));
            createKit.setBounds(bar.removeFromRight(130));bar.removeFromRight(6);
            clearAll.setBounds(bar.removeFromRight(80));bar.removeFromRight(14);
            padClear.setBounds(bar.removeFromRight(64));bar.removeFromRight(6);
            padMove.setBounds(bar.removeFromRight(70));bar.removeFromRight(6);
            padPlay.setBounds(bar.removeFromRight(30));bar.removeFromRight(190);
            if (!sidebar && !unassigned.empty()) {
                unplacedButton.setBounds(bar.withTrimmedLeft(4).removeFromLeft(140).withSizeKeepingCentre(140, 28));
                unplacedButton.setVisible(true);
            }
        } else if (thin) {
            auto top = bar.removeFromTop(30);
            padClear.setBounds(top.removeFromRight(64));top.removeFromRight(6);
            padMove.setBounds(top.removeFromRight(70));top.removeFromRight(6);
            padPlay.setBounds(top.removeFromRight(30));
            bar.removeFromTop(6);
            if (!sidebar && !unassigned.empty()) {
                unplacedButton.setBounds(bar.withTrimmedLeft(4).removeFromLeft(140).withSizeKeepingCentre(140, 28));
                unplacedButton.setVisible(true);
            }
        } else {
            padClear.setBounds(bar.removeFromRight(64));bar.removeFromRight(6);
            padMove.setBounds(bar.removeFromRight(70));bar.removeFromRight(6);
            padPlay.setBounds(bar.removeFromRight(30));bar.removeFromRight(190);
            if (!sidebar && !unassigned.empty()) {
                unplacedButton.setBounds(bar.withTrimmedLeft(4).removeFromLeft(140).withSizeKeepingCentre(140, 28));
                unplacedButton.setVisible(true);
            }
        }
        main.removeFromBottom(shortPanel ? 8 : 12);
        padView.setBounds(main);
        const int width = main.getWidth() - (gmLayout.getToggleState() ? padView.getScrollBarThickness() + 4 : 0);
        padGrid.setSize(width, padGrid.idealHeight(width, main.getHeight()));
    } else kitSampleList.setVisible(false);
    // The Jam sidebar is hidden first, so it never lingers over another page's search box.
    jamList.setVisible(false);
    for (auto* b : {&jamSideLoops, &jamSideFolders, &jamHereButton}) b->setVisible(false);
    if (jamPage) {
        const bool shortPanel = !thin && getHeight() < 480;
        const bool sidebar = getWidth() >= 820;
        for (auto* b : {&jamSideLoops, &jamSideFolders}) b->setVisible(sidebar);
        jamHereButton.setVisible(sidebar && jamSide == JamSide::folders);
        if (sidebar) {
            auto column = area.removeFromLeft(300);
            auto tabs = column.removeFromTop(44).reduced(12, 8);
            jamSideLoops.setBounds(tabs.removeFromLeft(tabs.getWidth() / 2 - 3).reduced(0, 1));
            tabs.removeFromLeft(6);
            jamSideFolders.setBounds(tabs.reduced(0, 1));
            sidebarHintArea = column.removeFromTop(jamSide == JamSide::loops ? 40 : 24).withTrimmedLeft(16).withTrimmedRight(10);
            if (jamSide == JamSide::folders) jamHereButton.setBounds(column.removeFromBottom(46).reduced(12, 8));
            jamList.setBounds(column);
            jamList.setVisible(true);
        }
        auto main = area.reduced(thin ? 10 : 18, 12);
        jamToolbarArea = main.removeFromTop(thin ? 72 : 34);
        auto t = jamToolbarArea;
        if (thin) {
            query.setBounds(t.removeFromTop(32));
            t.removeFromTop(8);
            generateButton.setBounds(t.removeFromRight(88));t.removeFromRight(6);
            jamBpm.setBounds(t.removeFromLeft(90));t.removeFromLeft(6);
            jamKey.setBounds(t);
        } else {
            if (shortPanel) {
                // Short docker: the footer actions join the toolbar.
                createJam.setBounds(t.removeFromRight(136));t.removeFromRight(6);
                rerollJam.setBounds(t.removeFromRight(70));t.removeFromRight(14);
            }
            generateButton.setBounds(t.removeFromRight(96));t.removeFromRight(10);
            jamKey.setBounds(t.removeFromRight(124));t.removeFromRight(6);
            jamBpm.setBounds(t.removeFromRight(96));t.removeFromRight(10);
            query.setBounds(t);
        }
        main.removeFromTop(6);
        if (!shortPanel) {
            jamFooterArea = main.removeFromBottom(32);
            auto f = jamFooterArea;
            createJam.setBounds(f.removeFromRight(thin ? 124 : 144));f.removeFromRight(8);
            rerollJam.setBounds(f.removeFromRight(72));
            jamFooterArea = jamFooterArea.withRight(rerollJam.getX() - 12);
            main.removeFromBottom(12);
        }
        jamInfoArea = main.removeFromTop(24);
        jamSourceChip.setVisible(jamSource.has_value());
        if (jamSource) {
            const int w = std::min(jamInfoArea.getWidth() / 2,
                                   juce::GlyphArrangement::getStringWidthInt(font(12.f), jamSourceChip.getButtonText()) + 28);
            jamSourceChip.setBounds(jamInfoArea.removeFromLeft(w).withSizeKeepingCentre(w, 24));
            jamInfoArea.removeFromLeft(10);
        }
        main.removeFromTop(6);
        jamGrid.setBounds(main.withHeight(std::max(main.getHeight(), 44)));
    }
    if (slicePage) {
        const bool sidebar = getWidth() >= 820;
        if (sidebar) {
            auto column = area.removeFromLeft(300);
            query.setBounds(column.removeFromTop(56).reduced(12, 10).withTrimmedLeft(2));
            sidebarHintArea = column.removeFromTop(24).withTrimmedLeft(16).withTrimmedRight(10);
            sliceList.setBounds(column);
            sliceList.setVisible(true);
        }
        query.setVisible(sidebar);
        slicer->setBounds(area.reduced(thin ? 10 : 18, 14));
    }
    if (mapPage) {
        const bool sidebar = getWidth() >= 820;
        if (sidebar) {
            auto column = area.removeFromLeft(300);
            query.setBounds(column.removeFromTop(56).reduced(12, 10).withTrimmedLeft(2));
            sidebarHintArea = column.removeFromTop(24).withTrimmedLeft(16).withTrimmedRight(10);
            mapList.setBounds(column);
            mapList.setVisible(true);
        }
        query.setVisible(sidebar);
        auto main = area.reduced(thin ? 10 : 18, 14);
        auto footer = main.removeFromBottom(32);
        mapPads.setBounds(footer.removeFromRight(150));footer.removeFromRight(8);
        mapBack.setBounds(footer.removeFromRight(72));footer.removeFromRight(12);
        mapInfoArea = footer;
        main.removeFromBottom(10);
        mapView.setBounds(main);
    }
    if (!kits && !slicePage && !mapPage) query.setVisible(!(browse && similarTo));
    const bool tags = query.isVisible() && page != Page::instruments;
    tagButton.setVisible(tags);
    if (tags) {
        auto q = query.getBounds();
        tagButton.setBounds(q.removeFromRight(30).withSizeKeepingCentre(30, std::min(28, q.getHeight())));
        query.setBounds(q.withTrimmedRight(6));
    }
    if (tagList.isVisible()) updateTagPopup();
    // A long restored name otherwise shows its end, e.g. "y2rogen \xe2\x80\xa6 kit".
    if (kits && !kitName.hasKeyboardFocus(false)) kitName.setCaretPosition(0);
}

void Browser::paint(juce::Graphics& g) {
    g.fillAll(bg);
    // Header
    {
        auto h = headerArea;
        g.setColour(accent);
        const float x = h.getX() + (narrow() ? 10.f : 16.f), cy = (float)h.getCentreY();
        const float heights[] = {4.f, 12.f, 7.f, 2.f};
        for (int i = 0; i < 4; ++i)
            g.fillRoundedRectangle(x + i * 4.2f, cy - heights[i] / 2 - 2, 2.2f, heights[i] + 4, 1.1f);
        if (!narrow()) {
            g.setColour(ink);g.setFont(font(14.f, true));
            g.drawText("SampleLib", (int)x + 22, h.getY(), 90, h.getHeight(), juce::Justification::centredLeft);
        }
        g.setColour(panel);g.fillRoundedRectangle(tabsArea.toFloat(), 9.f);
        g.setColour(hairline);g.fillRect(h.getX(), h.getBottom() - 1, h.getWidth(), 1);
    }
    // Status bar
    {
        g.setColour(hairline);g.fillRect(statusArea.getX(), statusArea.getY(), statusArea.getWidth(), 1);
        auto s = statusArea.reduced(narrow() ? 10 : 16, 0);
        const bool working = busy[0] || busy[2] || busy[4] || busy[8] || busy[9];
        dot(g, (float)s.getX(), (float)s.getCentreY(), statusError ? error : working ? warn : accent, 6.f);
        g.setFont(font(11.f));g.setColour(statusError ? error : muted);
        auto message = working && !statusError ? (busy[0] && !similarTo ? juce::String("Searching…"_u) : status) : status;
        if (!narrow()) {
            juce::String hints = page == Page::browse ? "Space preview    \xe2\x86\xa9 insert    P add to pad    S similar    F favourite"_u
                               : page == Page::kits   ? "Arrows select    Space preview    R reroll    S similar    L lock"
                               : page == Page::jam    ? "G generate    Space preview    R reroll    S similar    L lock"
                               : page == Page::map    ? "Click to hear    Double-click or \xe2\x86\xa9 to move there    Draw across sounds to pick pads    Arrows step    \xe2\x8c\xab back"_u
                               : page == Page::slice  ? "Right-click a slice for its pad    Drag its end tab to stop it short    Scroll to zoom    Drag a line to move it    Double-click adds    \xe2\x8c\xa5-click removes"_u
                                                      : "Space preview    \xe2\x86\xa9 build"_u;
            const int hw = juce::GlyphArrangement::getStringWidthInt(font(11.f), hints);
            g.setColour(faint);g.drawText(hints, s.removeFromRight(hw), juce::Justification::centredRight);
            s.removeFromRight(20);
        }
        g.setColour(statusError ? error : muted);
        g.drawText(message, s.withTrimmedLeft(12), juce::Justification::centredLeft, true);
    }
    if (page == Page::browse) {
        // Similar mode: the search box holds only what the results are like.
        if (similarTo) {
            g.setColour(well);g.fillRoundedRectangle(query.getBounds().toFloat(), 8.f);
            g.setColour(line);g.drawRoundedRectangle(query.getBounds().toFloat().reduced(.5f), 8.f, 1.f);
            auto q = query.getBounds();
            drawIcon(g, Icon::search, juce::Rectangle<float>((float)q.getX() + 11, (float)q.getCentreY() - 7.5f, 15, 15), faint);
            g.setColour(faint);g.setFont(font(12.f));
            g.drawText("Closest first"_u, q.withTrimmedLeft(similarChip.getRight() - q.getX() + 12).withTrimmedRight(10),
                       juce::Justification::centredLeft, true);
        }
        // Count next to the chips
        if (!narrow()) {
            auto r = query.getBounds().withX(getWidth() - 16 - 92).withWidth(92);
            g.setColour(faint);g.setFont(font(12.f));
            const int n = (int)samples.size();
            g.drawText(busy[0] ? juce::String() : similarTo ? juce::String(n) + " similar"
                       : juce::String(n) + (n == 500 ? "+ samples" : n == 1 ? " sample" : " samples"), r, juce::Justification::centredRight);
        }
        // Preview strip background and sample facts
        auto strip = juce::Rectangle<int>(0, narrow() ? waveform.getY() - 44 : std::min(waveform.getY(), playButton.getY()) - 12, getWidth(), 0).withBottom(statusArea.getY());
        g.setColour(well.brighter(.02f));g.fillRect(strip);
        g.setColour(hairline);g.fillRect(strip.getX(), strip.getY(), strip.getWidth(), 1);
        if (auto s = selection()) {
            auto r = infoArea;
            g.setColour(ink);g.setFont(font(15.f, true));
            g.drawText(text(s->name), r.removeFromTop(20), juce::Justification::centredLeft, true);
            if (!narrow()) {
                r.removeFromTop(4);
                g.setColour(faint);g.setFont(font(11.5f));
                g.drawText(text(s->library) + " \xe2\x80\xba "_u + text(s->relative), r.removeFromTop(16), juce::Justification::centredLeft, true);
                int x = r.getX();
                const int y = r.getBottom() - 20;
                if (s->favourite) x = tag(g, x, y, "\xe2\x98\x85 Favourite"_u);
                if (!s->instrument.empty()) x = tag(g, x, y, soundLabel(s->instrument), soundColour(s->instrument));
                if (s->bpm) x = tag(g, x, y, (s->detectedBpm ? "\xe2\x89\x88 "_u : juce::String()) + bpmLabel(s->bpm) + " BPM");
                if (!s->key.empty()) x = tag(g, x, y, (s->detectedKey ? "\xe2\x89\x88 "_u : juce::String()) + text(s->key));
                else if (s->note) x = tag(g, x, y, "Root " + noteName(s->note));
                x = tag(g, x, y, lengthLabel(s->duration));
                if (x < r.getRight() - 90 && s->rate) tag(g, x, y, formatLabel(*s, true));
            }
        } else if (!narrow()) {
            g.setColour(faint);g.setFont(font(12.5f));
            g.drawText("Nothing selected", infoArea.removeFromTop(20), juce::Justification::centredLeft);
        }
        if (!narrow()) {
            auto speaker = volume.getBounds().withWidth(16).translated(-24, 0).toFloat();
            drawIcon(g, Icon::speaker, speaker.withSizeKeepingCentre(15, 15), faint);
        }
    }
    if (page == Page::instruments) {
        const bool thin = narrow();
        if (!thin) {
            g.setColour(hairline);g.fillRect(candidateList.getRight(), headerArea.getBottom(), 1, statusArea.getY() - headerArea.getBottom());
        }
        g.setColour(hairline);
        g.fillRect(listHeaderArea.getX(), listHeaderArea.getY(), listHeaderArea.getWidth(), 1);
        g.fillRect(listHeaderArea.getX(), listHeaderArea.getBottom() - 1, listHeaderArea.getWidth(), 1);
        g.setColour(faint);g.setFont(font(10.5f, true));
        g.drawText(juce::String((int)candidates.size()) + " SUGGESTIONS", listHeaderArea.reduced(16, 0), juce::Justification::centredLeft);
        g.drawText("SAMPLES", listHeaderArea.reduced(16, 0), juce::Justification::centredRight);
        if (auto* c = selectedCandidate()) {
            auto r = detailArea;
            auto head = r.removeFromTop(thin ? 50 : 66);
            auto stats = head.removeFromRight(thin ? 0 : 190);
            g.setColour(accent);g.setFont(font(10.5f, true));
            g.drawText(modeLabel(c->mode).toUpperCase(), head.removeFromTop(14), juce::Justification::centredLeft);
            g.setColour(ink);g.setFont(font(thin ? 16.f : 20.f, true));
            g.drawText(text(c->name), head.removeFromTop(thin ? 22 : 30), juce::Justification::centredLeft, true);
            g.setColour(faint);g.setFont(font(11.5f));
            g.drawText(folderOf(*c), head, juce::Justification::topLeft, true);
            if (!thin) {
                auto col = stats.removeFromRight(90);
                g.setFont(font(10.5f, true));g.setColour(faint);
                g.drawText("CONFIDENCE", col.removeFromTop(16), juce::Justification::centredLeft);
                const int level = c->confidence == "high" ? 3 : c->confidence == "medium" ? 2 : c->confidence == "low" ? 1 : 0;
                for (int i = 0; i < 3; ++i) {
                    g.setColour(i < level ? accent : line);
                    g.fillRoundedRectangle((float)col.getX() + i * 17, (float)col.getY() + 8, 14.f, 5.f, 2.f);
                }
                g.setColour(muted);g.setFont(font(12.f));
                g.drawText(text(c->confidence), col.getX(), col.getY() + 16, 90, 18, juce::Justification::centredLeft);
                g.setFont(font(10.5f, true));g.setColour(faint);
                g.drawText("SAMPLES", stats.removeFromTop(16), juce::Justification::centredLeft);
                const bool complete = c->available == (int)c->samples.size();
                g.setColour(complete ? ink : warn);g.setFont(font(15.f, true));
                g.drawText(c->samples.empty() ? juce::String(c->patchCount) + " patch" : juce::String(c->available) + " / " + juce::String((int)c->samples.size()),
                           stats.removeFromTop(24), juce::Justification::centredLeft);
            }
            // Mapping panel
            if (!mappingArea.isEmpty()) {
            g.setColour(well);g.fillRoundedRectangle(mappingArea.toFloat(), 10.f);
            g.setColour(hairline);g.drawRoundedRectangle(mappingArea.toFloat().reduced(.5f), 10.f, 1.f);
            auto m = mappingArea.reduced(14, 0);
            g.setColour(ink);g.setFont(font(12.5f, true));
            g.drawText("Mapping preview", m.withHeight(38), juce::Justification::centredLeft);
            g.setColour(faint);g.setFont(font(11.5f));
            juce::String note;
            if (mapping && mappingFor == c->id) {
                int low = 127, high = 0;
                for (auto& reg : mapping->regions) {low = std::min(low, reg.low);high = std::max(high, reg.high);}
                note = juce::String((int)mapping->regions.size()) + " regions · "_u + noteName(low) + "–"_u + noteName(high) + (mapping->kit ? " · no pitch shift"_u : "");
            }
            g.drawText(note, m.withHeight(38).withTrimmedLeft(124), juce::Justification::centredLeft, true);
            // Legend
            std::map<std::string, int> counts;
            for (auto& s : c->samples) counts[s.instrument]++;
            int x = m.getX();
            const int y = mappingArea.getBottom() - 19;
            for (auto& [instrument, count] : counts) {
                if (x > m.getRight() - 80) break;
                dot(g, (float)x + 4, (float)y + 6, soundColour(instrument), 8.f);
                auto label = soundLabel(instrument) + " \xc3\x97"_u + juce::String(count);
                g.setColour(muted);g.setFont(font(11.5f));
                g.drawText(label, x + 13, y - 1, 90, 14, juce::Justification::centredLeft);
                x += juce::GlyphArrangement::getStringWidthInt(font(11.5f), label) + 28;
            }
            }
            if (!notesArea.isEmpty()) {
                juce::StringArray lines;
                for (auto& n : c->notes) lines.add(text(n));
                if (mapping && mappingFor == c->id) for (auto& n : mapping->notes) lines.addIfNotAlreadyThere(text(n));
                g.setColour(muted);g.setFont(font(11.5f));
                g.drawText(lines.joinIntoString("  \xc2\xb7  "_u), notesArea, juce::Justification::centredLeft, true);
            }
            if (regionList.isVisible()) {
                auto rh = regionList.getBounds().withHeight(24).translated(0, -24);
                g.setColour(faint);g.setFont(font(10.5f, true));
                g.drawText("NOTE", rh.withTrimmedLeft(24), juce::Justification::centredLeft);
                g.drawText("SAMPLE", rh.withTrimmedLeft(100), juce::Justification::centredLeft);
                g.drawText("SOUND", rh.withTrimmedLeft(rh.getWidth() - 166), juce::Justification::centredLeft);
                g.drawText("LENGTH", rh.withTrimmedRight(10), juce::Justification::centredRight);
                g.setColour(hairline);g.fillRect(rh.getX(), rh.getBottom() - 1, rh.getWidth(), 1);
            }
            if (!thin) {
                g.setColour(faint);g.setFont(font(11.5f));
                g.drawText("New track · one RS5K per region · one undo step"_u,
                           instrumentFooterArea.withRight(gmSwitch.getX() - 12), juce::Justification::centredLeft, true);
            }
        }
    }
    if (page == Page::jam) {
        g.setFont(font(12.f));
        auto info = jamInfoArea;
        if (auto& s = jam[(size_t)jamSelected]) {
            juce::String detail = noteName(jamFirstNote + jamSelected) + "  \xc2\xb7  "_u + text(s->name);
            if (s->bpm) detail << "  \xc2\xb7  "_u << bpmLabel(s->bpm) << " BPM";
            if (!s->key.empty()) detail << "  \xc2\xb7  "_u << text(s->key);
            g.setColour(muted);
            g.drawText(detail, info.removeFromRight(info.getWidth() / 2), juce::Justification::centredRight, true);
        }
        g.setColour(jamPool.roles.empty() ? faint : ink.withAlpha(.85f));
        if (jamPool.roles.empty())
            g.drawText("Set the tempo to your project's, pick a key or leave it to chance, then Generate", info, juce::Justification::centredLeft, true);
        else {
            size_t loops = 0;
            for (auto& [role, list] : jamPool.roles) loops += list.size();
            juce::String summary = juce::String((int)std::round((jamPool.low + jamPool.high) / 2)) + " BPM";
            if (!jamPool.key.empty()) summary << "  \xc2\xb7  "_u << text(jamPool.key);
            summary << "  \xc2\xb7  "_u << (int)loops << (loops == 1 ? " loop" : " loops") << " to choose from";
            g.drawText(summary, info, juce::Justification::centredLeft, true);
        }
        if (jamList.isVisible()) {
            g.setColour(hairline);
            g.fillRect(jamList.getRight(), headerArea.getBottom(), 1, statusArea.getY() - headerArea.getBottom());
            g.fillRect(jamList.getX(), jamList.getY() - 1, jamList.getWidth(), 1);
            g.setColour(faint);g.setFont(font(11.f));
            if (jamSide == JamSide::folders) {
                g.drawText(jamSource ? "Jams come from " + text(jamSource->name) : juce::String("Choose a folder to jam from"),
                           sidebarHintArea, juce::Justification::centredLeft, true);
            } else {
                // How the list relates to the pads: how many of these loops would fit the current jam.
                juce::String hint = juce::String((int)jamRows.size()) + ((int)jamRows.size() == 1 ? " loop" : " loops");
                if (!jamPool.roles.empty() && std::any_of(jam.begin(), jam.end(), [](auto& x) { return x.has_value(); })) {
                    int fit = 0;
                    for (int i = 0; i < (int)jamRows.size(); ++i) if (jamMisfitFor(*jamRowSample(i)).isEmpty()) ++fit;
                    hint << " \xc2\xb7 "_u << fit << " fit the pads";
                }
                hint << " \xc2\xb7 drag to a pad"_u;
                // What a double-click will do, so a filled pad is never replaced by surprise.
                const auto& target = jam[(size_t)jamSelected];
                juce::String into = "Double-click: pad " + juce::String(jamFirstNote + jamSelected) + " " + roleLabel(jamRole(jamSelected)) + " \xe2\x80\x94 "_u;
                if (!target) into << "empty";
                else if (jamLocked[(size_t)jamSelected]) into << "locked, unlock to replace";
                else into << "replaces " << text(target->name);
                auto area = sidebarHintArea;
                g.drawText(hint, area.removeFromTop(area.getHeight() / 2), juce::Justification::centredLeft, true);
                g.setColour(target && !jamLocked[(size_t)jamSelected] ? warn : faint);
                g.drawText(into, area, juce::Justification::centredLeft, true);
            }
        }
        if (!jamFooterArea.isEmpty() && !narrow()) {
            g.setColour(faint);g.setFont(font(11.5f));
            g.drawText("New track \xc2\xb7 one RS5K per loop on "_u + noteName(jamFirstNote) + "\xe2\x80\x93"_u + noteName(jamFirstNote + jamSlots - 1)
                           + " \xc2\xb7 original speed \xc2\xb7 one undo step"_u,
                       jamFooterArea, juce::Justification::centredLeft, true);
        }
    }
    if (page == Page::map) {
        if (mapList.isVisible()) {
            g.setColour(hairline);
            g.fillRect(mapList.getRight(), headerArea.getBottom(), 1, statusArea.getY() - headerArea.getBottom());
            g.fillRect(mapList.getX(), mapList.getY() - 1, mapList.getWidth(), 1);
            g.setColour(faint);g.setFont(font(11.f));
            const int n = (int)samples.size();
            g.drawText(busy[0] ? "Searching\xe2\x80\xa6"_u : n == 0 ? juce::String("No sounds match") : juce::String(n) + (n == 1 ? " sound" : " sounds") + " \xc2\xb7 choose one to map around"_u,
                       sidebarHintArea, juce::Justification::centredLeft, true);
        }
        if (!mapInfoArea.isEmpty() && mapView.map()) {
            // Where the map is, and the colours of the sounds on it.
            const auto& m = *mapView.map();
            auto info = mapInfoArea;
            g.setFont(font(12.f, true));g.setColour(ink);
            const auto seed = text(m.seed.sample.name);
            const int w = std::min(info.getWidth() / 2, juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), seed) + 14);
            g.drawText(seed, info.removeFromLeft(w), juce::Justification::centredLeft, true);
            std::map<std::string, int> sounds;
            for (auto& p : m.points) sounds[p.sample.instrument]++;
            std::vector<std::pair<int, std::string>> order;
            for (auto& [sound, n] : sounds) order.emplace_back(-n, sound);
            std::sort(order.begin(), order.end());
            g.setFont(font(11.5f));
            int x = info.getX() + 8;
            for (auto& [n, sound] : order) {
                const auto label = (sound.empty() ? juce::String("Other") : soundLabel(sound)) + " " + juce::String(-n);
                const int lw = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), label) + 14;
                if (x + lw > info.getRight()) break;
                g.setColour(soundColour(sound) == faint ? muted : soundColour(sound));
                g.fillEllipse((float)x, info.getCentreY() - 3.5f, 7.f, 7.f);
                g.setColour(muted);g.drawText(label, x + 11, info.getY(), lw, info.getHeight(), juce::Justification::centredLeft);
                x += lw + 10;
            }
        }
    }
    if (page == Page::slice && sliceList.isVisible()) {
        g.setColour(hairline);
        g.fillRect(sliceList.getRight(), headerArea.getBottom(), 1, statusArea.getY() - headerArea.getBottom());
        g.fillRect(sliceList.getX(), sliceList.getY() - 1, sliceList.getWidth(), 1);
        g.setColour(faint);g.setFont(font(11.f));
        const int n = (int)samples.size();
        g.drawText(busy[0] ? "Searching\xe2\x80\xa6"_u : n == 0 ? juce::String("No loops match") : juce::String(n) + (n == 1 ? " loop" : " loops") + " \xc2\xb7 choose one to slice"_u,
                   sidebarHintArea, juce::Justification::centredLeft, true);
    }
    if (page == Page::kits) {
        if (kitSampleList.isVisible()) {
            g.setColour(hairline);g.fillRect(kitSampleList.getRight(), headerArea.getBottom(), 1, statusArea.getY() - headerArea.getBottom());
            g.setColour(faint);g.setFont(font(11.f));
            juce::String hint = side == Side::folders ? (busy[5] && folders.empty() ? "Finding drum folders\xe2\x80\xa6"_u
                                    : folders.empty() ? juce::String("No folders of drum hits match")
                                    : "Choose a folder for random kits \xc2\xb7 KIT loads whole"_u)
                              : side == Side::unplaced ? (unassigned.empty() ? juce::String("Every loaded sample has a pad")
                                    : "Click to hear \xc2\xb7 double-click puts it on pad "_u + juce::String(selectedPad))
                              : juce::String("Drag onto a pad, or double-click to fill the selected pad");
            g.drawText(hint, sidebarHintArea, juce::Justification::centredLeft, true);
            g.setColour(hairline);g.fillRect(kitSampleList.getX(), kitSampleList.getY() - 1, kitSampleList.getWidth(), 1);
        }
        const int count = assignedCount();
        g.setColour(faint);g.setFont(font(12.f));
        auto countArea = kitToolbarArea.withLeft(kitName.getRight() + 10).withRight(bankDown.isVisible() ? bankDown.getX() - 8 : padsLayout.getX() - 8);
        g.drawText(juce::String(count) + (count == 1 ? " pad" : " pads") + (unassigned.empty() ? juce::String() : " · "_u + juce::String((int)unassigned.size()) + " unplaced"),
                   countArea, juce::Justification::centredLeft, true);
        if (bankDown.isVisible()) {
            g.setColour(muted);g.setFont(font(12.f));
            g.drawText(juce::String(bankStart) + "\xe2\x80\x93"_u + juce::String(bankStart + 15), bankDown.getRight(), bankDown.getY(), bankUp.getX() - bankDown.getRight(), bankDown.getHeight(), juce::Justification::centred);
        }
        g.setColour(panel.withAlpha(.6f));g.fillRoundedRectangle(padBarArea.toFloat(), 9.f);
        g.setColour(hairline);g.drawRoundedRectangle(padBarArea.toFloat().reduced(.5f), 9.f, 1.f);
        if (!narrow()) {
            auto info = juce::Rectangle<int>(padPlay.getX() - 186, padBarArea.getY(), 180, padBarArea.getHeight());
            g.setFont(font(11.5f));g.setColour(muted);
            auto& p = pads[(size_t)selectedPad];
            g.drawText(juce::String(selectedPad) + " · "_u + padLabel(selectedPad) + " · "_u + (p ? text(p->name) : juce::String("Empty")),
                       info, juce::Justification::centredRight, true);
            g.setColour(faint);g.setFont(font(11.5f));
            g.drawText(host.setting("kitExport") == "tracks" ? "Folder \xc2\xb7 MIDI track and a track per pad \xc2\xb7 one undo step"_u
                                                             : "New track \xc2\xb7 one RS5K per pad in an FX container \xc2\xb7 one undo step"_u,
                       kitFooterArea.withRight(clearAll.getX() - 12), juce::Justification::centredLeft, true);
        }
    }
}
void Browser::paintOverChildren(juce::Graphics& g) {
    if (query.isVisible()) {
        auto q = query.getBounds();
        drawIcon(g, Icon::search, juce::Rectangle<float>((float)q.getX() + 11, (float)q.getCentreY() - 7.5f, 15, 15), faint);
    }
    if (!emptyArea.isEmpty()) {
        const bool browse = page == Page::browse;
        const bool empty = browse ? samples.empty() : candidates.empty();
        if (empty) {
            juce::String title, detail;
            if (busy[0]) title = browse ? "Searching…"_u : "Finding instruments…"_u;
            else if (statusError) {title = "SampleLib did not answer";detail = "Check the executable in Settings";}
            else if (query.getText().trim().isEmpty() && browse && typeFilter.empty() && soundFilter.empty()) title = "No samples in the catalogue";
            else {
                title = browse ? "No samples match" : "No instrument suggestions";
                detail = localChip.getToggleState() ? "Try fewer words, or turn off Local only" : "Try fewer words";
            }
            auto r = emptyArea.withSizeKeepingCentre(std::min(emptyArea.getWidth(), 360), 60);
            g.setColour(muted);g.setFont(font(14.f, true));
            g.drawText(title, r.removeFromTop(24), juce::Justification::centred);
            g.setColour(faint);g.setFont(font(12.f));
            g.drawText(detail, r.removeFromTop(20), juce::Justification::centred);
        }
    }
    if (page == Page::instruments && !selectedCandidate() && !candidates.empty()) {
        g.setColour(faint);g.setFont(font(13.f));
        g.drawText("Select an instrument suggestion", detailArea, juce::Justification::centred);
    }
}
}
