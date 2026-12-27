#include "Theme.h"
#include <map>

namespace sl::ui {
using namespace colour;
// Funnel Sans (OFL), when installed; otherwise the system font. Its lowercase is shorter than
// the system font's at the same height, so it is scaled to keep the layout's text sizes.
juce::Font font(float height, bool bold) {
    static const bool funnel = juce::Font::findAllTypefaceNames().contains("Funnel Sans");
    if (!funnel) return juce::Font(juce::FontOptions(height, bold ? juce::Font::bold : juce::Font::plain));
    return juce::Font(juce::FontOptions("Funnel Sans", bold ? "SemiBold" : "Regular", height * 1.09f));
}
juce::String text(const std::string& s) { return juce::String::fromUTF8(s.c_str()); }
juce::String noteName(int n) {
    if (n < 0 || n > 127) return "–"_u;
    static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return juce::String(names[n % 12]) + juce::String(n / 12 - 1);
}
juce::String noteName(const std::optional<int>& n) { return n ? noteName(*n) : juce::String("–"_u); }

namespace {
struct Sound { juce::Colour colour; const char* label; };
const std::map<std::string, Sound>& sounds() {
    static const std::map<std::string, Sound> map{
        {"kick", {juce::Colour(0xffe8875e), "Kick"}},     {"snare", {juce::Colour(0xffe3c46a), "Snare"}},
        {"clap", {juce::Colour(0xffc79bea), "Clap"}},     {"hat", {juce::Colour(0xff6fb7f0), "Hat"}},
        {"cymbal", {juce::Colour(0xff8fd0e8), "Cymbal"}}, {"tom", {juce::Colour(0xffefa77d), "Tom"}},
        {"percussion", {juce::Colour(0xff7fd79a), "Perc"}}, {"drum", {juce::Colour(0xffb3bccb), "Drums"}},
        {"bass", {juce::Colour(0xffa391f2), "Bass"}},     {"synth", {juce::Colour(0xffee8fb8), "Synth"}},
        {"lead", {juce::Colour(0xffee8fb8), "Lead"}},     {"pad", {juce::Colour(0xffd59fe6), "Pad"}},
        {"pluck", {juce::Colour(0xffee8fb8), "Pluck"}},   {"keys", {juce::Colour(0xfff2c97e), "Keys"}},
        {"piano", {juce::Colour(0xfff2c97e), "Piano"}},   {"organ", {juce::Colour(0xfff2c97e), "Organ"}},
        {"guitar", {juce::Colour(0xffe8a87c), "Guitar"}}, {"strings", {juce::Colour(0xffd9a0e8), "Strings"}},
        {"violin", {juce::Colour(0xffd9a0e8), "Violin"}}, {"cello", {juce::Colour(0xffd9a0e8), "Cello"}},
        {"brass", {juce::Colour(0xfff0b860), "Brass"}},   {"trumpet", {juce::Colour(0xfff0b860), "Trumpet"}},
        {"sax", {juce::Colour(0xfff0b860), "Sax"}},       {"flute", {juce::Colour(0xff9fe0c8), "Flute"}},
        {"vocal", {juce::Colour(0xff8fc4f5), "Vocal"}},   {"fx", {juce::Colour(0xff9aa5b5), "FX"}},
    };
    return map;
}
}
juce::Colour soundColour(const std::string& instrument) {
    auto it = sounds().find(instrument);
    return it == sounds().end() ? faint : it->second.colour;
}
juce::String soundLabel(const std::string& instrument) {
    if (instrument.empty()) return "–"_u;
    auto it = sounds().find(instrument);
    return it == sounds().end() ? text(instrument).substring(0, 1).toUpperCase() + text(instrument).substring(1)
                                : juce::String(it->second.label);
}
void setStyle(juce::Component& c, const char* style) { c.getProperties().set("style", style); }

Theme::Theme() {
    setColour(juce::ResizableWindow::backgroundColourId, bg);
    setColour(juce::DocumentWindow::backgroundColourId, bg);
    setColour(juce::TextButton::buttonColourId, panel);
    setColour(juce::TextButton::textColourOffId, ink);
    setColour(juce::TextEditor::backgroundColourId, panel);
    setColour(juce::TextEditor::textColourId, ink);
    setColour(juce::TextEditor::highlightColourId, accent.withAlpha(.28f));
    setColour(juce::TextEditor::highlightedTextColourId, ink);
    setColour(juce::TextEditor::outlineColourId, line);
    setColour(juce::TextEditor::focusedOutlineColourId, accent);
    setColour(juce::CaretComponent::caretColourId, accent);
    setColour(juce::Label::textColourId, ink);
    setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
    setColour(juce::ScrollBar::thumbColourId, line);
    setColour(juce::TableHeaderComponent::textColourId, faint);
    setColour(juce::PopupMenu::backgroundColourId, panel);
    setColour(juce::PopupMenu::textColourId, ink);
    setColour(juce::PopupMenu::headerTextColourId, faint);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha(.18f));
    setColour(juce::PopupMenu::highlightedTextColourId, ink);
    setColour(juce::TooltipWindow::backgroundColourId, raised);
    setColour(juce::TooltipWindow::textColourId, ink);
    setColour(juce::TooltipWindow::outlineColourId, line);
    setColour(juce::Slider::thumbColourId, ink);
    setColour(juce::Slider::trackColourId, accent);
    setColour(juce::Slider::backgroundColourId, line);
}

void Theme::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) {
    const auto style = b.getProperties()["style"].toString();
    auto r = b.getLocalBounds().toFloat().reduced(.5f);
    const bool on = b.getToggleState(), enabled = b.isEnabled();
    if (style == "primary") {
        g.setColour(enabled ? (down ? accent.darker(.15f) : over ? accent.brighter(.12f) : accent) : raised);
        g.fillRoundedRectangle(r, 7.f);
    } else if (style == "chip") {
        const float radius = r.getHeight() / 2;
        if (on) {
            g.setColour(accent.withAlpha(.12f));g.fillRoundedRectangle(r, radius);
            g.setColour(accent.withAlpha(.45f));g.drawRoundedRectangle(r, radius, 1.f);
        } else {
            if (over) {g.setColour(raised.withAlpha(.6f));g.fillRoundedRectangle(r, radius);}
            g.setColour(line);g.drawRoundedRectangle(r, radius, 1.f);
        }
    } else if (style == "tab") {
        if (on || over) {g.setColour(on ? raised : raised.withAlpha(.5f));g.fillRoundedRectangle(r, 6.f);}
    } else if (style == "ghost") {
        if (over) {g.setColour(raised.withAlpha(.7f));g.fillRoundedRectangle(r, 6.f);}
    } else {
        g.setColour(down ? raised.darker(.1f) : over && enabled ? raised : panel);
        g.fillRoundedRectangle(r, 7.f);
        g.setColour(line);g.drawRoundedRectangle(r, 7.f, 1.f);
    }
}
juce::Font Theme::getTextButtonFont(juce::TextButton& b, int) {
    const auto style = b.getProperties()["style"].toString();
    return font(style == "chip" ? 12.f : 12.5f, style == "primary");
}
void Theme::drawButtonText(juce::Graphics& g, juce::TextButton& b, bool over, bool) {
    const auto style = b.getProperties()["style"].toString();
    const bool on = b.getToggleState();
    juce::Colour c = style == "primary" ? accentInk
                   : style == "chip"    ? (on ? accent.brighter(.25f) : over ? ink : muted)
                   : style == "tab"     ? (on || over ? ink : muted)
                                        : ink;
    if (!b.isEnabled()) c = style == "primary" ? faint : c.withAlpha(.38f);
    g.setColour(c);
    g.setFont(getTextButtonFont(b, b.getHeight()));
    g.drawFittedText(b.getButtonText(), b.getLocalBounds().reduced(8, 0), juce::Justification::centred, 1);
}
// ToggleButtons are drawn as small switches with a label to the right.
void Theme::drawToggleButton(juce::Graphics& g, juce::ToggleButton& b, bool over, bool) {
    const bool on = b.getToggleState();
    auto r = b.getLocalBounds().toFloat();
    auto track = r.removeFromLeft(28).withSizeKeepingCentre(28, 16);
    g.setColour(on ? accent : (over ? line.brighter(.15f) : line));
    g.fillRoundedRectangle(track, 8.f);
    g.setColour(on ? accentInk : ink);
    g.fillEllipse(juce::Rectangle<float>(12, 12).withCentre({on ? track.getRight() - 8 : track.getX() + 8, track.getCentreY()}));
    g.setColour(b.isEnabled() ? (over ? ink : muted.brighter(.2f)) : faint);
    g.setFont(font(12.5f));
    g.drawFittedText(b.getButtonText(), r.toNearestInt().withTrimmedLeft(8), juce::Justification::centredLeft, 1);
}
void Theme::drawTableHeaderBackground(juce::Graphics& g, juce::TableHeaderComponent& h) {
    g.fillAll(bg);
    g.setColour(hairline);g.fillRect(0, h.getHeight() - 1, h.getWidth(), 1);
}
void Theme::drawTableHeaderColumn(juce::Graphics& g, juce::TableHeaderComponent&, const juce::String& name, int, int w,
                                  int h, bool over, bool, int flags) {
    g.setColour(over ? muted : faint);
    g.setFont(font(10.5f, true));
    auto label = name.toUpperCase();
    if (flags & juce::TableHeaderComponent::sortedForwards) label << "  \xe2\x86\x91"_u;
    if (flags & juce::TableHeaderComponent::sortedBackwards) label << "  \xe2\x86\x93"_u;
    g.drawFittedText(label, 10, 0, w - 14, h, juce::Justification::centredLeft, 1);
}
void Theme::drawScrollbar(juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int pos,
                          int size, bool over, bool) {
    auto thumb = vertical ? juce::Rectangle<int>(x, y + pos, w, size) : juce::Rectangle<int>(x + pos, y, size, h);
    g.setColour(over ? line.brighter(.2f) : line);
    g.fillRoundedRectangle(thumb.toFloat().reduced(2.5f, 2.f), 2.5f);
}
void Theme::drawLinearSlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                             juce::Slider::SliderStyle, juce::Slider& s) {
    const float cy = y + h * .5f;
    g.setColour(line);g.fillRoundedRectangle((float)x, cy - 1.5f, (float)w, 3.f, 1.5f);
    g.setColour(accent);g.fillRoundedRectangle((float)x, cy - 1.5f, pos - x, 3.f, 1.5f);
    g.setColour(s.isMouseOverOrDragging() ? juce::Colours::white : ink);
    g.fillEllipse(juce::Rectangle<float>(11, 11).withCentre({pos, cy}));
}
void Theme::fillTextEditorBackground(juce::Graphics& g, int w, int h, juce::TextEditor& e) {
    if (e.getProperties()["style"] == "bare") return;
    g.setColour(e.findColour(juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle(juce::Rectangle<float>(0, 0, (float)w, (float)h).reduced(.5f), 7.f);
}
void Theme::drawTextEditorOutline(juce::Graphics& g, int w, int h, juce::TextEditor& e) {
    auto r = juce::Rectangle<float>(0, 0, (float)w, (float)h).reduced(.5f);
    const bool focused = e.hasKeyboardFocus(true) && !e.isReadOnly();
    if (e.getProperties()["style"] == "bare") {
        if (focused || e.isMouseOver()) {g.setColour(focused ? accent.withAlpha(.6f) : line);g.drawRoundedRectangle(r, 6.f, 1.f);}
        return;
    }
    g.setColour(focused ? accent : line);
    g.drawRoundedRectangle(r, 7.f, 1.f);
}
void Theme::drawPopupMenuBackground(juce::Graphics& g, int w, int h) {
    g.fillAll(panel);
    g.setColour(line);g.drawRect(0, 0, w, h);
}
void Theme::drawCallOutBoxBackground(juce::CallOutBox&, juce::Graphics& g, const juce::Path& path, juce::Image&) {
    g.setColour(panel);g.fillPath(path);
    g.setColour(line);g.strokePath(path, juce::PathStrokeType(1.f));
}

void Theme::drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) {
    auto r = juce::Rectangle<float>(0, 0, (float)w, (float)h).reduced(.5f);
    g.setColour(well);g.fillRoundedRectangle(r, 7.f);
    g.setColour(box.hasKeyboardFocus(true) ? accent.withAlpha(.6f) : line);g.drawRoundedRectangle(r, 7.f, 1.f);
    drawIcon(g, Icon::chevron, {(float)w - 24, (h - 12) / 2.f, 12.f, 12.f}, muted);
}
void drawIcon(juce::Graphics& g, Icon icon, juce::Rectangle<float> r, juce::Colour c) {
    const float s = std::min(r.getWidth(), r.getHeight());
    auto box = r.withSizeKeepingCentre(s, s);
    auto at = [&](float x, float y) { return juce::Point<float>(box.getX() + x * s, box.getY() + y * s); };
    juce::Path p;
    const juce::PathStrokeType stroke(std::max(1.3f, s * .09f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour(c);
    switch (icon) {
    case Icon::play:
        p.addTriangle(at(.28f, .18f), at(.28f, .82f), at(.84f, .5f));g.fillPath(p);break;
    case Icon::stop:
        g.fillRoundedRectangle(juce::Rectangle<float>(at(.24f, .24f), at(.76f, .76f)), s * .06f);break;
    case Icon::search:
        p.addEllipse(juce::Rectangle<float>(at(.14f, .14f), at(.66f, .66f)));
        p.startNewSubPath(at(.6f, .6f));p.lineTo(at(.86f, .86f));g.strokePath(p, stroke);break;
    case Icon::chevron:
        p.startNewSubPath(at(.25f, .38f));p.lineTo(at(.5f, .63f));p.lineTo(at(.75f, .38f));g.strokePath(p, stroke);break;
    case Icon::left:
        p.startNewSubPath(at(.6f, .25f));p.lineTo(at(.35f, .5f));p.lineTo(at(.6f, .75f));g.strokePath(p, stroke);break;
    case Icon::right:
        p.startNewSubPath(at(.4f, .25f));p.lineTo(at(.65f, .5f));p.lineTo(at(.4f, .75f));g.strokePath(p, stroke);break;
    case Icon::dock:
    case Icon::undock: {
        auto frame = juce::Rectangle<float>(at(.12f, .2f), at(.88f, .8f));
        p.addRoundedRectangle(frame, s * .07f);g.strokePath(p, stroke);
        if (icon == Icon::dock) g.fillRect(frame.withTop(frame.getBottom() - s * .2f));
        else g.fillRect(juce::Rectangle<float>(at(.5f, .2f), at(.88f, .48f)));
        break;
    }
    case Icon::speaker:
        p.startNewSubPath(at(.14f, .38f));p.lineTo(at(.3f, .38f));p.lineTo(at(.5f, .2f));p.lineTo(at(.5f, .8f));
        p.lineTo(at(.3f, .62f));p.lineTo(at(.14f, .62f));p.closeSubPath();g.fillPath(p);
        p.clear();p.addCentredArc(box.getX() + .52f * s, box.getCentreY(), s * .3f, s * .3f, 0, .7f, 2.45f, true);
        g.strokePath(p, stroke);break;
    case Icon::gear: {
        const auto centre = box.getCentre();
        for (int i = 0; i < 8; ++i) {
            const float a = juce::MathConstants<float>::twoPi * i / 8;
            p.startNewSubPath(centre + juce::Point<float>(std::sin(a), -std::cos(a)) * s * .3f);
            p.lineTo(centre + juce::Point<float>(std::sin(a), -std::cos(a)) * s * .42f);
        }
        p.addEllipse(box.withSizeKeepingCentre(s * .5f, s * .5f));
        p.addEllipse(box.withSizeKeepingCentre(s * .18f, s * .18f));
        g.strokePath(p, stroke);break;
    }
    case Icon::lock:
        g.fillRoundedRectangle(juce::Rectangle<float>(at(.2f, .46f), at(.8f, .9f)), s * .08f);
        p.startNewSubPath(at(.33f, .48f));p.lineTo(at(.33f, .32f));
        p.cubicTo(at(.33f, .08f), at(.67f, .08f), at(.67f, .32f));p.lineTo(at(.67f, .48f));
        g.strokePath(p, stroke);break;
    }
}

IconButton::IconButton(const juce::String& name, Icon i, bool r) : juce::Button(name), icon(i), round(r) {
    setTooltip(name);
    setTitle(name);
}
void IconButton::paintButton(juce::Graphics& g, bool over, bool down) {
    auto r = getLocalBounds().toFloat();
    if (round) {
        g.setColour(!isEnabled() ? colour::raised : down ? colour::accent.darker(.15f) : over ? colour::accent.brighter(.12f) : colour::accent);
        g.fillEllipse(r.reduced(1));
        drawIcon(g, icon, r.withSizeKeepingCentre(r.getWidth() * .38f, r.getHeight() * .38f),
                 isEnabled() ? colour::accentInk : colour::faint);
        return;
    }
    if (over || getToggleState()) {
        g.setColour(colour::raised.withAlpha(getToggleState() ? 1.f : .7f));
        g.fillRoundedRectangle(r.reduced(1), 6.f);
    }
    drawIcon(g, icon, r.withSizeKeepingCentre(16, 16),
             !isEnabled() ? colour::faint.withAlpha(.5f) : over || getToggleState() ? colour::ink : colour::muted);
}
}
