#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <string>

// Palette and drawing shared with the other Grayman REAPER plugins
// (see reaper-plugins/compiled/CurveShaper): dark ground, one teal accent.
namespace sl::ui {
// UTF-8 string literal: plain const char* literals are read as ASCII/Latin-1 by juce::String.
inline juce::String operator""_u(const char* s, size_t n) { return juce::String::fromUTF8(s, (int)n); }
namespace colour {
// Close to the CurveSuite Dark REAPER theme (../reaperthemes/palette.json), not bound to it:
// plugins may tweak these, they only need to feel cohesive with the theme.
inline const juce::Colour bg{0xff15171e}, panel{0xff1c2029}, raised{0xff252b36}, well{0xff191d25},
    line{0xff394351}, hairline{0xff232831}, muted{0xffa5afbf}, faint{0xff778496}, ink{0xffdee3eb},
    accent{0xff62e6cf}, accentInk{0xff0c2a25}, warn{0xffe8bd69}, error{0xfff16d83},
    pianoWhite{0xffc3cad3}, pianoBlack{0xff181b21};
}
juce::Font font(float height, bool bold = false);
juce::String text(const std::string&);
juce::String noteName(int note);
juce::String noteName(const std::optional<int>&);
// Colour for SampleLib's canonical instrument names; neutral for anything else.
juce::Colour soundColour(const std::string& instrument);
juce::String soundLabel(const std::string& instrument);

// Button styles are chosen with button.getProperties().set("style", ...):
// "primary", "chip" (toggle pill), "tab", "ghost"; anything else is a plain button.
void setStyle(juce::Component&, const char* style);

class Theme final : public juce::LookAndFeel_V4 {
public:
    Theme();
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    juce::Font getTextButtonFont(juce::TextButton&, int height) override;
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
    void drawTableHeaderBackground(juce::Graphics&, juce::TableHeaderComponent&) override;
    void drawTableHeaderColumn(juce::Graphics&, juce::TableHeaderComponent&, const juce::String&, int, int, int,
                               bool, bool, int) override;
    void drawScrollbar(juce::Graphics&, juce::ScrollBar&, int, int, int, int, bool, int, int, bool, bool) override;
    int getDefaultScrollbarWidth() override { return 9; }
    void drawLinearSlider(juce::Graphics&, int, int, int, int, float, float, float, juce::Slider::SliderStyle,
                          juce::Slider&) override;
    void fillTextEditorBackground(juce::Graphics&, int, int, juce::TextEditor&) override;
    void drawTextEditorOutline(juce::Graphics&, int, int, juce::TextEditor&) override;
    void drawPopupMenuBackground(juce::Graphics&, int, int) override;
    void drawCallOutBoxBackground(juce::CallOutBox&, juce::Graphics&, const juce::Path&, juce::Image&) override;
    juce::Font getPopupMenuFont() override { return font(13.f); }
    juce::Font getComboBoxFont(juce::ComboBox&) override { return font(13.f); }
    void drawComboBox(juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override {
        label.setBounds(4, 0, box.getWidth() - 28, box.getHeight());label.setFont(getComboBoxFont(box));
    }
};

enum class Icon { play, stop, gear, dock, undock, search, chevron, speaker, left, right, lock };
void drawIcon(juce::Graphics&, Icon, juce::Rectangle<float>, juce::Colour);

// Square icon-only button; "round" draws the accent-filled transport button.
class IconButton final : public juce::Button {
public:
    IconButton(const juce::String& name, Icon, bool round = false);
    void setIcon(Icon i) { icon = i; repaint(); }
    void paintButton(juce::Graphics&, bool over, bool down) override;
private:
    Icon icon;
    bool round;
};
}
