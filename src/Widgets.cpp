#include "Widgets.h"

namespace sl::ui {
using namespace colour;
namespace {
juce::String seconds(double s) { return juce::String(s, s < 10 ? 2 : 1); }
void dashed(juce::Graphics& g, juce::Rectangle<float> r, float radius, juce::Colour c) {
    juce::Path outline, dashes;
    outline.addRoundedRectangle(r, radius);
    const float pattern[] = {4.f, 3.f};
    juce::PathStrokeType(1.f).createDashedStroke(dashes, outline, pattern, 2);
    g.setColour(c);g.fillPath(dashes);
}
}

Waveform::Waveform(juce::AudioFormatManager& f, juce::AudioThumbnailCache& cache)
    : formats(f), thumbnail(512, f, cache) {
    thumbnail.addChangeListener(this);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}
Waveform::~Waveform() { thumbnail.removeChangeListener(this); }
void Waveform::setFile(const std::string& f, const juce::String& emptyMessage) {
    message = emptyMessage;
    if (f != file) {
        file = f;position = -1;
        thumbnail.clear();
        if (!file.empty()) thumbnail.setSource(new juce::FileInputSource(juce::File(text(file))));
    }
    repaint();
}
void Waveform::setPosition(double s) {
    if (std::abs(s - position) < 1e-4) return;
    position = s;repaint();
}
void Waveform::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(well);g.fillRoundedRectangle(r, 8.f);
    auto inner = r.reduced(6.f, 6.f);
    g.setColour(hairline);g.drawHorizontalLine((int)inner.getCentreY(), inner.getX(), inner.getRight());
    const double length = thumbnail.getTotalLength();
    if (file.empty() || length <= 0) {
        g.setColour(faint);g.setFont(font(12.f));
        g.drawText(file.empty() ? message : juce::String("Loading waveform…"_u), getLocalBounds(), juce::Justification::centred);
        return;
    }
    const auto area = inner.toNearestInt();
    g.setColour(colour.withAlpha(.32f));
    thumbnail.drawChannel(g, area, 0, length, 0, .95f);
    if (position >= 0) {
        const float x = inner.getX() + inner.getWidth() * (float)std::clamp(position / length, 0.0, 1.0);
        {
            juce::Graphics::ScopedSaveState save(g);
            g.reduceClipRegion(area.withRight((int)x));
            g.setColour(colour);thumbnail.drawChannel(g, area, 0, length, 0, .95f);
        }
        g.setColour(ink);g.fillRect(juce::Rectangle<float>(x - .75f, r.getY() + 3, 1.5f, r.getHeight() - 6));
    } else {
        g.setColour(colour.withAlpha(.85f));
        thumbnail.drawChannel(g, area, 0, length, 0, .95f);
    }
    const auto label = (position >= 0 ? seconds(position) + " / " : juce::String()) + seconds(length) + " s";
    g.setFont(font(10.5f));
    const int w = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), label) + 10;
    auto box = getLocalBounds().removeFromBottom(20).removeFromRight(w + 6).reduced(3, 3);
    g.setColour(bg.withAlpha(.75f));g.fillRoundedRectangle(box.toFloat(), 3.f);
    g.setColour(muted);g.drawText(label, box, juce::Justification::centred);
}

PadGrid::PadGrid(juce::AudioFormatManager& f, juce::AudioThumbnailCache& c) : formats(f), cache(c) {}
void PadGrid::setSections(std::vector<Section> s, bool f) {
    sections = std::move(s);fill = f;layout();repaint();
}
int PadGrid::idealHeight(int width, int available) const {
    if (fill) {
        // Short dockers lay pads out in rows of eight and scroll rather than squash.
        const int count = sections.empty() ? 16 : (int)sections[0].notes.size();
        const int columns = columnsFor(width, available), rows = std::max(1, (count + columns - 1) / columns);
        return std::max(available, rows * 44 + (rows - 1) * 8);
    }
    const int columns = width < 560 ? 4 : 6;
    int h = 0;
    for (auto& s : sections) h += 24 + ((int)s.notes.size() + columns - 1) / columns * 58 + 10;
    return std::max(available, h);
}
void PadGrid::layout() {
    cells.clear();headings.clear();
    auto area = getLocalBounds();
    constexpr int gap = 8;
    if (fill && sections.size() == 1) {
        const auto& notes = sections[0].notes;
        const int columns = fillColumns();
        const int rows = std::max(1, ((int)notes.size() + columns - 1) / columns);
        const int w = (area.getWidth() - gap * (columns - 1)) / columns;
        const int h = (area.getHeight() - gap * (rows - 1)) / rows;
        for (size_t i = 0; i < notes.size(); ++i) {
            const int col = (int)i % columns, row = rows - 1 - (int)i / columns;  // lowest notes bottom-left
            cells.push_back({notes[i], {area.getX() + col * (w + gap), area.getY() + row * (h + gap), w, h}});
        }
        return;
    }
    const int columns = area.getWidth() < 560 ? 4 : 6;
    const int w = (area.getWidth() - 6 * (columns - 1)) / columns;
    int y = 0;
    for (auto& s : sections) {
        headings.push_back({s.title, {0, y, area.getWidth(), 20}});
        y += 24;
        for (size_t i = 0; i < s.notes.size(); ++i)
            cells.push_back({s.notes[i], {(int)(i % columns) * (w + 6), y + (int)(i / columns) * 58, w, 52}});
        y += ((int)s.notes.size() + columns - 1) / columns * 58 + 10;
    }
}
juce::Rectangle<int> PadGrid::boundsOf(int note) const {
    for (auto& [n, r] : cells) if (n == note) return r;
    return {};
}
int PadGrid::noteAt(juce::Point<int> p) const {
    for (auto& [n, r] : cells) if (r.contains(p)) return n;
    return -1;
}
void PadGrid::setHover(int n) { if (n != hover) {hover = n;repaint();} }
void PadGrid::refresh() {
    for (auto it = thumbnails.begin(); it != thumbnails.end();) {
        auto* s = sampleAt ? sampleAt(it->first) : nullptr;
        if (!s || s->file != it->second.first) it = thumbnails.erase(it);
        else ++it;
    }
    repaint();
}
juce::AudioThumbnail* PadGrid::thumbnailFor(int note, const Sample& s) {
    if (s.file.empty()) return nullptr;
    auto& slot = thumbnails[note];
    if (!slot.second || slot.first != s.file) {
        slot.first = s.file;
        slot.second = std::make_unique<juce::AudioThumbnail>(256, formats, cache);
        slot.second->addChangeListener(this);
        slot.second->setSource(new juce::FileInputSource(juce::File(text(s.file))));
    }
    return slot.second.get();
}
void PadGrid::paint(juce::Graphics& g) {
    for (auto& [title, r] : headings) {
        g.setColour(faint);g.setFont(font(10.5f, true));
        g.drawText(title.toUpperCase(), r, juce::Justification::bottomLeft);
    }
    for (auto& [note, cell] : cells) {
        const auto* s = sampleAt ? sampleAt(note) : nullptr;
        auto r = cell.toFloat();
        const bool on = note == selected, target = note == hover;
        const auto c = s ? soundColour(s->instrument) : faint;
        if (s) {
            g.setColour(target ? raised : panel);g.fillRoundedRectangle(r, 9.f);
            g.setColour(hairline.brighter(.15f));g.drawRoundedRectangle(r.reduced(.5f), 9.f, 1.f);
        } else {
            if (target) {g.setColour(accent.withAlpha(.07f));g.fillRoundedRectangle(r, 9.f);}
            dashed(g, r.reduced(.5f), 9.f, target ? accent.withAlpha(.7f) : line);
        }
        if (on) {g.setColour(accent);g.drawRoundedRectangle(r.reduced(1.f), 9.f, 2.f);}
        auto inner = cell.reduced(10, cell.getHeight() > 60 ? 9 : 7);
        auto top = inner.removeFromTop(14);
        g.setFont(font(10.5f, true));g.setColour(s ? c : faint);
        const auto number = juce::String(note);
        g.drawText(number, top, juce::Justification::centredLeft);
        top.removeFromLeft(juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), number) + 6);
        g.setFont(font(10.5f));g.setColour(faint);
        g.drawText(labelFor ? labelFor(note) : noteName(note), top, juce::Justification::centredLeft, true);
        inner.removeFromTop(3);
        g.setFont(font(cell.getHeight() > 60 ? 12.5f : 11.5f, s != nullptr));
        g.setColour(s ? ink : faint.withAlpha(.8f));
        if (lockedAt && lockedAt(note))
            drawIcon(g, Icon::lock, cell.toFloat().removeFromTop(26.f).removeFromRight(26.f).reduced(7.f), s ? ink.withAlpha(.75f) : faint);
        g.drawText(s ? text(s->name) : juce::String(cell.getHeight() > 60 ? emptyText : "Empty"),
                   inner.removeFromTop(16), juce::Justification::centredLeft, true);
        if (s && inner.getHeight() >= 18)
            if (auto* t = thumbnailFor(note, *s); t && t->getTotalLength() > 0) {
                auto wave = inner.removeFromBottom(std::min(30, inner.getHeight()));
                g.setColour(c.withAlpha(.85f));
                t->drawChannel(g, wave, 0, t->getTotalLength(), 0, 1.f);
            }
        if (target && dragKind.isNotEmpty()) {
            // Say what letting go here will do, so nothing is replaced by surprise.
            const bool locked = s && lockedAt && lockedAt(note);
            juce::String what;juce::Colour tone = accent;
            if (dragKind == "move") what = s ? "Swap" : "Move here";
            else if (!s) what = "Drop here";
            else if (locked && lockRefusesDrop) {what = "Locked \xe2\x80\x94 unlock to replace"_u;tone = error;}
            else {what = "Replace " + text(s->name);tone = warn;}
            auto band = cell.toFloat().removeFromBottom(std::min(26.f, cell.getHeight() * .4f)).reduced(1.f, 1.f);
            g.setColour(bg.withAlpha(.92f));g.fillRoundedRectangle(band, 7.f);
            g.setColour(tone.withAlpha(.18f));g.fillRoundedRectangle(band, 7.f);
            g.setColour(tone);g.setFont(font(11.5f, true));
            g.drawText(what, band.toNearestInt().reduced(8, 0), juce::Justification::centredLeft, true);
            g.drawRoundedRectangle(r.reduced(1.f), 9.f, 2.f);
        }
    }
}
void PadGrid::mouseDown(const juce::MouseEvent& e) {
    dragStarted = false;
    const int n = noteAt(e.getPosition());
    if (n < 0) return;
    if (onSelect) onSelect(n);
    if (e.mods.isPopupMenu() && onMenu) onMenu(n);
}
void PadGrid::mouseDrag(const juce::MouseEvent& e) {
    if (dragStarted || e.mods.isPopupMenu() || e.getDistanceFromDragStart() < 6) return;
    const int n = noteAt(e.getMouseDownPosition());
    if (n < 0 || !sampleAt || !sampleAt(n)) return;
    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this)) {
        dragStarted = true;
        auto image = createComponentSnapshot(boundsOf(n), true, 1.f);
        image.multiplyAllAlphas(.8f);
        container->startDragging(dragPrefix + juce::String(n), this, juce::ScaledImage(image), true);
    }
}
void PadGrid::mouseDoubleClick(const juce::MouseEvent& e) {
    if (const int n = noteAt(e.getPosition()); n >= 0 && onActivate) onActivate(n);
}
bool PadGrid::isInterestedInDragSource(const SourceDetails& d) { return d.description.toString().isNotEmpty(); }
void PadGrid::itemDragMove(const SourceDetails& d) {
    dragKind = d.description.toString().startsWith(dragPrefix) ? "move" : "sample";
    setHover(noteAt(d.localPosition.toInt()));
}
void PadGrid::itemDropped(const SourceDetails& d) {
    const int n = noteAt(d.localPosition.toInt());
    const bool move = d.description.toString().startsWith(dragPrefix);
    setHover(-1);dragKind = {};
    if (n < 0 || !onDrop) return;
    if (!move && lockRefusesDrop && lockedAt && lockedAt(n) && sampleAt && sampleAt(n)) return;
    onDrop(n, d.description.toString());
}
bool PadGrid::isInterestedInFileDrag(const juce::StringArray& files) {
    for (auto& f : files)
        if (formats.findFormatForFileExtension(juce::File(f).getFileExtension())) return true;
    return false;
}
void PadGrid::filesDropped(const juce::StringArray& files, int x, int y) {
    const int n = noteAt({x, y});
    setHover(-1);dragKind = {};
    if (n < 0 || !onDrop || files.isEmpty()) return;
    if (lockRefusesDrop && lockedAt && lockedAt(n) && sampleAt && sampleAt(n)) return;
    onDrop(n, files[0]);
}

void KeyMap::setRanges(std::vector<Range> r, const juce::String& emptyMessage) {
    ranges = std::move(r);message = emptyMessage;repaint();
}
void KeyMap::paint(juce::Graphics& g) {
    auto area = getLocalBounds().toFloat();
    int low = 36, high = 59;
    for (auto& r : ranges) {low = std::min(low, r.low);high = std::max(high, r.high);}
    low -= low % 12;high += 11 - high % 12;
    while (high - low + 1 > 12 * 6) {  // cap at six octaves around the mapped area
        if (ranges.empty() || low < ranges.front().low - 12) low += 12;
        else high -= 12;
    }
    auto colourOf = [&](int note) -> std::optional<juce::Colour> {
        for (auto& r : ranges) if (note >= r.low && note <= r.high) return r.colour;
        return {};
    };
    auto isBlack = [](int n) { const int pc = n % 12; return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; };
    int whites = 0;
    for (int n = low; n <= high; ++n) whites += !isBlack(n);
    const float kw = area.getWidth() / (float)whites;
    float x = area.getX();
    std::vector<std::pair<int, float>> blacks;
    for (int n = low; n <= high; ++n) {
        if (isBlack(n)) {blacks.push_back({n, x});continue;}
        auto key = juce::Rectangle<float>(x, area.getY(), kw - 1.f, area.getHeight());
        const auto c = colourOf(n);
        g.setColour(c ? *c : juce::Colour(0xffd9dde3));
        g.fillRoundedRectangle(key.withTrimmedTop(-4), 3.5f);
        if (n >= highlight.first && n <= highlight.second) {
            g.setColour(accentInk);g.fillRoundedRectangle(key.withTop(key.getBottom() - 6).reduced(2.f, 1.f), 2.f);
        }
        for (auto& r : ranges)
            if (r.root == n && r.low != r.high) {
                g.setColour(accentInk);
                g.fillEllipse(juce::Rectangle<float>(5, 5).withCentre({key.getCentreX(), key.getBottom() - 22}));
            }
        if (n % 12 == 0) {
            g.setColour(c ? accentInk.withAlpha(.8f) : juce::Colour(0xff5b636d));
            g.setFont(font(std::min(10.f, kw * .55f), true));
            g.drawText(noteName(n), key.withTrimmedBottom(3).toNearestInt(), juce::Justification::centredBottom);
        }
        x += kw;
    }
    for (auto& [n, left] : blacks) {
        auto key = juce::Rectangle<float>(left - kw * .32f, area.getY(), kw * .62f, area.getHeight() * .6f);
        const auto c = colourOf(n);
        g.setColour(bg);g.fillRoundedRectangle(key.expanded(1.f, 0), 3.f);
        g.setColour(c ? c->darker(.15f) : juce::Colour(0xff1e2129));
        g.fillRoundedRectangle(key.withTrimmedTop(-4).reduced(.5f, 0), 2.5f);
        if (n >= highlight.first && n <= highlight.second) {
            g.setColour(ink);g.fillRoundedRectangle(key.withTop(key.getBottom() - 5).reduced(2.f, 1.f), 1.5f);
        }
    }
    if (ranges.empty() && message.isNotEmpty()) {
        g.setColour(bg.withAlpha(.82f));g.fillRect(area);
        g.setColour(muted);g.setFont(font(12.f));
        g.drawText(message, getLocalBounds(), juce::Justification::centred);
    }
}

}
