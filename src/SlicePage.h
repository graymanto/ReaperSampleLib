#pragma once
#include "Host.h"
#include "Theme.h"
#include "Widgets.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>

namespace sl {
// Cuts a loop into slices with SampleLib and turns them into a kit or an instrument: every slice on
// its own pad, one pad per kind of hit (Kit), or each note found on its own key (Notes), with an
// optional MIDI pattern that replays the loop. Each slice can stop short and has its own fades.
// The Browser runs the CLI and the host actions; this page holds the controls and the result.
class SlicePage final : public juce::Component, private juce::Timer {
public:
    SlicePage(Host&, juce::AudioFormatManager&, juce::AudioThumbnailCache&);
    void setLoop(const Sample&);
    const std::optional<Sample>& loop() const { return source; }
    void setSlicing(Slicing);
    void sliceFailed(const juce::String& message);
    void setPosition(double seconds) { view.setPosition(seconds); }
    // Selection and playback from the keyboard; true when handled.
    bool handleKey(const juce::KeyPress&);

    std::function<void(std::vector<std::string>)> onRequest;  // CLI arguments for `slice`
    std::function<void(const Sample&)> onAudition;  // a slice, with its bounds and fades
    std::function<void(const std::string& file)> onTone;  // a reference tone to compare a note with
    std::function<void(const Plan&, bool tracks)> onCreate;
    std::function<void(std::vector<std::pair<int, Sample>>, const std::string& name)> onLoadPads;
    std::function<void(const juce::String&, bool error)> onStatus;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    void request(std::vector<double> cuts = {});
    void updateControls();
    void updateView();
    void play(int index);
    void create();
    void loadPads();
    void showExportMenu();
    void showSliceMenu(int index);
    void showPadMenu(int note);
    void edit(const std::function<void(Slicing&)>&);  // change the kit's slices, then redraw
    void focusPad(int note);
    bool kitLayoutShown() const { return slicing && slicing->layout == "kit"; }
    bool notesLayoutShown() const { return slicing && slicing->layout == "notes"; }
    bool soundsLayoutShown() const { return slicing && slicing->layout == "sounds"; }
    bool padsShown() const { return kitLayoutShown() || notesLayoutShown() || soundsLayoutShown(); }  // one sound per pad, chosen
    void playTone(int index);                       // the slice's note as a reference tone
    void nudgePitch(int index, int semitones);      // its note up or down by ear, then the tone
    void addNoteMenu(juce::PopupMenu&, int index);  // hear and set a slice's note
    void renamePad(int note);
    void ownPad(int index);                         // a new pad for this slice, on the first free note
    juce::String whatOf(const Slicing::Slice&) const;  // "Kick", or a note's name "C3"
    juce::Colour colourOf(const Slicing::Slice&) const;
    void makeInstrument(int index);
    void makeChosen(bool byPitch);  // the slices chosen with ⌘-click as one instrument
    void chosenChanged();
    // Each loop's slicing is kept as it was left, and reopened with the loop.
    std::string savedPath(const std::string& id);
    void save();
    bool restore();
    void startOver();
    void saveSfz();
    void trim(int index);  // -1: every slice
    juce::String padName(int note) const;
    juce::String kitName() const;

    Host& host;
    juce::AudioFormatManager& formats;
    ui::SliceView view;
    juce::TextButton tuneToggle{"Tune notes"};  // Notes: tune each note to its key, or keep the loop's tuning
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TextButton hitsMode{"Hits"}, gridMode{"Grid"}, everyLayout{"Every slice"}, soundsLayout{"Sounds"}, notesLayout{"Notes"},
        kitLayout{"Kit"};
    juce::Slider sensitivity, distinct;  // distinct: how readily slices count as different sounds
    juce::ComboBox division;
    juce::TextButton patternToggle{"MIDI pattern"}, loadPadsButton{"Load into kit pads"}, createButton, exportButton;
    std::optional<Sample> source;
    std::optional<Slicing> slicing;
    std::vector<double> manualCuts;  // the user's own cuts, kept until the mode or loop changes
    bool waiting = false;
    juce::String problem;
    std::map<std::string, Slicing> remembered;  // the last result per layout, to keep hand-made choices
    int focusedPad = -1;  // picked in the pad strip: its slices are marked in the view
    std::vector<std::pair<juce::Rectangle<int>, int>> padChips;
    juce::Rectangle<int> titleArea, infoArea, footerArea, sensitivityLabel, padArea, distinctLabel;
};
}
