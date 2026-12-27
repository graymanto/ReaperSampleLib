#pragma once
#include "Core.h"
#include "Theme.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <functional>
#include <map>

namespace sl::ui {
// ListBoxModel whose behaviour is supplied by the owner, to avoid one class per list.
struct ListModel final : juce::ListBoxModel {
    std::function<int()> rows;
    std::function<void(juce::Graphics&, int, int, int, bool)> paint;
    std::function<void(int, const juce::MouseEvent&)> clicked, doubleClicked;
    std::function<void(int)> selected, returnKey;
    std::function<juce::var(int)> drag;
    int getNumRows() override { return rows ? rows() : 0; }
    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool on) override { if (paint) paint(g, row, w, h, on); }
    void listBoxItemClicked(int row, const juce::MouseEvent& e) override { if (clicked) clicked(row, e); }
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent& e) override { if (doubleClicked) doubleClicked(row, e); }
    void selectedRowsChanged(int row) override { if (selected) selected(row); }
    void returnKeyPressed(int row) override { if (returnKey) returnKey(row); }
    juce::var getDragSourceDescription(const juce::SparseSet<int>& rows) override {
        return drag && rows.size() > 0 ? drag(rows[0]) : juce::var();
    }
};

class Waveform final : public juce::Component, private juce::ChangeListener {
public:
    Waveform(juce::AudioFormatManager&, juce::AudioThumbnailCache&);
    ~Waveform() override;
    void setFile(const std::string& file, const juce::String& emptyMessage);
    void setPosition(double seconds);
    void setColour(juce::Colour c) { colour = c; repaint(); }
    std::function<void()> onClick;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override { if (onClick) onClick(); }
private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); }
    juce::AudioFormatManager& formats;
    juce::AudioThumbnail thumbnail;
    std::string file;
    juce::String message;
    juce::Colour colour = colour::accent;
    double position = -1;
};

// Drum-pad style grid of MIDI notes. Notes are shown in sections; a single untitled
// section is laid out to fill the area (4 columns, rows bottom-up like a pad controller).
class PadGrid final : public juce::Component, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget,
                      private juce::ChangeListener {
public:
    struct Section { juce::String title; std::vector<int> notes; };
    PadGrid(juce::AudioFormatManager&, juce::AudioThumbnailCache&);
    void setSections(std::vector<Section>, bool fill);
    int idealHeight(int width, int available) const;
    int fillColumns() const { return columnsFor(getWidth(), getHeight()); }
    void refresh();  // sample assignments or labels changed
    std::function<const Sample*(int)> sampleAt;
    std::function<bool(int)> lockedAt;
    juce::String dragPrefix = "pad:", emptyText = "Drop a sample";
    // A locked pad refuses samples dropped on it (it can still swap places with another pad).
    bool lockRefusesDrop = false;
    std::function<juce::String(int)> labelFor;
    std::function<void(int)> onSelect, onActivate, onMenu;
    std::function<void(int, const juce::String&)> onDrop;
    int selected = -1;
    void paint(juce::Graphics&) override;
    void resized() override { layout(); }
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragMove(const SourceDetails&) override;
    void itemDragExit(const SourceDetails&) override { setHover(-1);dragKind = {}; }
    void itemDropped(const SourceDetails&) override;
    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void fileDragMove(const juce::StringArray&, int x, int y) override { dragKind = "file";setHover(noteAt({x, y})); }
    void fileDragExit(const juce::StringArray&) override { setHover(-1);dragKind = {}; }
    void filesDropped(const juce::StringArray&, int x, int y) override;
    juce::Rectangle<int> boundsOf(int note) const;
private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); }
    static int columnsFor(int width, int height) { return height < 260 && width >= 700 ? 8 : 4; }
    void layout();
    void setHover(int);
    int noteAt(juce::Point<int>) const;
    juce::AudioThumbnail* thumbnailFor(int note, const Sample&);
    juce::AudioFormatManager& formats;
    juce::AudioThumbnailCache& cache;
    std::vector<Section> sections;
    bool fill = true;
    std::vector<std::pair<int, juce::Rectangle<int>>> cells;
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> headings;
    std::map<int, std::pair<std::string, std::unique_ptr<juce::AudioThumbnail>>> thumbnails;
    int hover = -1;
    juce::String dragKind;  // what is being dragged over, for the drop label
    bool dragStarted = false;
};

// A loop's waveform cut into slices. Click a slice to hear it, drag a line to move a cut,
// double-click to add one, Alt-click a line (or drag it out of the view) to remove it. The
// selected slice shows its envelope: drag the tab at its end to stop it short without moving the
// next cut, and the dots at the top to change its fade in and fade out (double-click resets one).
// ⌘-click chooses several slices (Shift-click a run of them), for one instrument made from them.
class SliceView final : public juce::Component {
public:
    // pad: the pad this slice is the sound of ("36 Kick"), else what it plays ("→ 36"), else empty
    // when it is left out. focus: it plays the pad picked in the pad strip. stop, attack, fade: where
    // it stops sounding and its fades, in seconds (stop at end when not cut short).
    struct Part {
        double start, end;
        juce::String label, pad;
        juce::Colour colour;
        bool onPad, silent = false, focus = false;
        double stop = -1, attack = 0, fade = 0;
        double decay = -1, sustain = 1;  // after the fade in, down to sustain (0–1) over decay seconds
    };
    SliceView(juce::AudioFormatManager&, juce::AudioThumbnailCache&);
    void setFile(const std::string& file, double duration, const juce::String& emptyMessage);
    void setParts(std::vector<Part>);
    void setSelected(int index) { selected = index; repaint(); }
    void setPosition(double seconds);
    void setBusy(bool b) { busy = b; repaint(); }
    int getSelected() const { return selected; }
    const std::set<int>& getChosen() const { return chosen; }
    void setChosen(std::set<int>);
    std::function<void(const std::set<int>&)> onChosen;  // the slices chosen changed
    // Zoom: factor > 1 in, < 1 out, around a time (the middle of the view when negative).
    void zoom(double factor, double around = -1);
    void showAll();
    void reveal(int index);  // scroll so a slice is in view, zooming out if it does not fit
    void zoomTo(int index);  // fit the view around one slice
    bool zoomed() const { return span < duration - 1e-9; }
    std::function<void(int)> onSelect;                        // a slice clicked: select and hear it
    std::function<void(int)> onMenu;                          // a slice right-clicked
    std::function<void(std::vector<double>)> onCutsChanged;   // the slice starts after an edit
    // A slice's stop, fades or decay dragged, or one reset by a double-click (seconds; sustain 0–1).
    std::function<void(int, double stop, double attack, double fade, double decay, double sustain)> onShape;
    void paint(juce::Graphics&) override;
    void resized() override { columns.clear(); }
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify(const juce::MouseEvent&, float scale) override;
private:
    juce::Rectangle<float> waveArea() const;
    juce::Rectangle<float> scrollArea() const;
    float xOf(double seconds) const;
    double timeAt(float x) const;
    void setView(double start, double length);
    int cutNear(float x) const;  // index of the slice whose start line is under x (never the first)
    enum class Grip { none, attack, fade, stop, decay };
    Grip gripAt(juce::Point<float>) const;  // a handle of the selected slice's envelope under the pointer
    juce::Point<float> gripPoint(Grip) const;
    // Fade handles need room: on a narrow slice only the stop tab shows (Z zooms to the slice).
    bool fadesShown() const {
        if (selected < 0 || selected >= (int)parts.size()) return false;
        const auto& p = parts[(size_t)selected];
        return xOf(stopOf(p)) - xOf(p.start) >= 44.f;
    }
    double stopOf(const Part& p) const { return p.stop > p.start ? std::min(p.stop, p.end) : p.end; }
    float gainAt(const Part&, double t) const;  // the envelope's level at t
    double decayOf(const Part& p) const;          // its decay, or where the handle waits before one is set
    int partAt(float x) const;
    std::vector<double> cuts() const;
    juce::AudioFormatManager& formats;
    std::vector<float> samples;  // the file mixed to mono, for drawing at any zoom
    double rate = 44100;
    std::vector<std::pair<float, float>> columns;  // min and max per pixel for the current view
    std::string file;
    double duration = 0, position = -1, from = 0, span = 0;
    std::vector<Part> parts;
    juce::String message;
    int selected = -1, dragging = -1;
    std::set<int> chosen;
    double dragTime = 0, scrollGrab = -1;
    Grip grip = Grip::none;
    float gripOffset = 0;
    bool dragOut = false, busy = false;
};

// Piano keyboard showing which notes an instrument mapping covers.
class KeyMap final : public juce::Component {
public:
    struct Range { int low, high, root; juce::Colour colour; };
    void setRanges(std::vector<Range>, const juce::String& emptyMessage);
    // Outline the notes of the selected list row so rows and keys can be matched.
    void setHighlight(int low, int high) { highlight = {low, high}; repaint(); }
    void paint(juce::Graphics&) override;
private:
    std::vector<Range> ranges;
    juce::String message;
    std::pair<int, int> highlight{-1, -2};
};

// Sees keys before the component it listens to, e.g. arrows for a popup above a text field.
// A sound and its neighbours on a plane, coloured by sound: the seed in the middle, sounds alike
// close together. Click a sound to hear it, double-click to move the map to it, and draw a line
// across sounds to pick them, in order, for pads.
class SoundMapView final : public juce::Component {
public:
    void setMap(std::optional<SoundMap>);
    const std::optional<SoundMap>& map() const { return current; }
    void setBusy(bool b) { busy = b; repaint(); }
    void setMessage(const juce::String& m) { message = m; repaint(); }
    void setPicked(std::vector<int> indices) { picked = std::move(indices); repaint(); }
    const std::vector<int>& getPicked() const { return picked; }
    int getSelected() const { return selected; }  // -1: the seed, else a point
    const Sample* selectedSample() const;
    void select(int index);
    void step(int dx, int dy);  // to the nearest sound in that direction (arrow keys)
    std::function<void(const Sample&)> onPlay, onSeed, onMenu;
    std::function<void(std::vector<int>)> onPicked;  // sounds along a drawn line, in order
    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override { hovered = -2; repaint(); }
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
private:
    juce::Rectangle<float> plot() const;
    juce::Point<float> where(double x, double y) const;
    juce::Point<float> where(int index) const;   // -1 is the seed
    int at(juce::Point<float>) const;            // the sound under the pointer: -1 the seed, -2 none
    const Sample& sampleOf(int index) const { return index < 0 ? current->seed.sample : current->points[(size_t)index].sample; }
    std::optional<SoundMap> current;
    std::vector<int> picked;
    std::vector<juce::Point<float>> path;
    int selected = -1, hovered = -2;
    bool busy = false, drawing = false;
    juce::String message;
};

struct KeyHook final : juce::KeyListener {
    std::function<bool(const juce::KeyPress&)> handle;
    bool keyPressed(const juce::KeyPress& k, juce::Component*) override { return handle && handle(k); }
};
}
