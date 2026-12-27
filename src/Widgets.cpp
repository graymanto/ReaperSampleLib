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
                // A slice shows only its part of the loop.
                const double from = s->sliceStart.value_or(0.0), to = s->sliceEnd.value_or(t->getTotalLength());
                t->drawChannel(g, wave, from, std::max(from + .001, to), 0, 1.f);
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

SliceView::SliceView(juce::AudioFormatManager& f, juce::AudioThumbnailCache&) : formats(f) {}
void SliceView::setFile(const std::string& f, double length, const juce::String& emptyMessage) {
    message = emptyMessage;
    if (f != file) {
        file = f;position = -1;selected = -1;samples.clear();chosen.clear();
        // Loops are short: read the whole file once (up to two minutes) so any zoom draws real samples.
        if (!file.empty())
            if (std::unique_ptr<juce::AudioFormatReader> reader{formats.createReaderFor(juce::File(text(file)))}) {
                rate = reader->sampleRate > 0 ? reader->sampleRate : 44100;
                const int count = (int)std::min<juce::int64>(reader->lengthInSamples, (juce::int64)(rate * 120));
                const int channels = (int)std::max(1u, reader->numChannels);
                juce::AudioBuffer<float> buffer(channels, count);
                reader->read(&buffer, 0, count, 0, true, true);
                samples.assign((size_t)count, 0.f);
                for (int c = 0; c < channels; ++c) {
                    const float* x = buffer.getReadPointer(c);
                    for (int i = 0; i < count; ++i) samples[(size_t)i] += x[i] / (float)channels;
                }
            }
        duration = length;from = 0;span = length;columns.clear();
    } else if (std::abs(length - duration) > 1e-6) {
        const bool all = span <= 0 || span >= duration - 1e-9;
        duration = length;
        if (all) setView(0, length);
        else setView(from, span);
    }
    repaint();
}
void SliceView::setChosen(std::set<int> c) {
    std::erase_if(c, [&](int i) { return i < 0 || i >= (int)parts.size(); });
    if (c == chosen) return;
    chosen = std::move(c);repaint();
    if (onChosen) onChosen(chosen);
}
void SliceView::setParts(std::vector<Part> p) {
    // New cuts number the slices afresh: what was chosen no longer means the same slices.
    if (p.size() != parts.size() && !chosen.empty()) {chosen.clear();if (onChosen) onChosen(chosen);}
    parts = std::move(p);
    if (selected >= (int)parts.size()) selected = parts.empty() ? -1 : (int)parts.size() - 1;
    dragging = -1;
    repaint();
}
void SliceView::setPosition(double s) {
    if (std::abs(s - position) < 1e-4) return;
    position = s;
    // Follow the playhead when zoomed in, a page at a time.
    if (s >= 0 && zoomed() && (s > from + span || s < from)) setView(s - span * .05, span);
    repaint();
}
juce::Rectangle<float> SliceView::waveArea() const { return getLocalBounds().toFloat().reduced(8.f, 0).withTrimmedTop(26.f).withTrimmedBottom(32.f); }
juce::Rectangle<float> SliceView::scrollArea() const {
    auto w = waveArea();
    return {w.getX(), (float)getHeight() - 9.f, w.getWidth(), 6.f};
}
float SliceView::xOf(double t) const {
    auto a = waveArea();
    return a.getX() + a.getWidth() * (float)(span > 0 ? (t - from) / span : 0.0);
}
double SliceView::timeAt(float x) const {
    auto a = waveArea();
    return std::clamp(from + span * (double)(x - a.getX()) / std::max(1.f, a.getWidth()), 0.0, duration);
}
void SliceView::setView(double start, double length) {
    if (duration <= 0) return;
    span = std::clamp(length, std::min(duration, .01), duration);
    from = std::clamp(start, 0.0, duration - span);
    columns.clear();repaint();
}
void SliceView::zoom(double factor, double around) {
    if (duration <= 0 || factor <= 0) return;
    if (around < 0) around = from + span / 2;
    const double rel = span > 0 ? (around - from) / span : .5, next = std::clamp(span / factor, std::min(duration, .01), duration);
    setView(around - rel * next, next);
}
void SliceView::showAll() { setView(0, duration); }
void SliceView::reveal(int index) {
    if (index < 0 || index >= (int)parts.size() || duration <= 0) return;
    const auto& p = parts[(size_t)index];
    const double length = p.end - p.start;
    if (length > span * .9) setView(p.start - length * .1, length * 1.25);
    else if (p.start < from || p.end > from + span) setView(p.start - (span - length) / 2, span);
}
void SliceView::zoomTo(int index) {
    if (index < 0 || index >= (int)parts.size()) return;
    const auto& p = parts[(size_t)index];
    const double length = p.end - p.start;
    setView(p.start - length * .15, length * 1.3);
}
int SliceView::cutNear(float x) const {
    for (int i = 1; i < (int)parts.size(); ++i)
        if (std::abs(xOf(parts[(size_t)i].start) - x) <= 4.f) return i;
    return -1;
}
int SliceView::partAt(float x) const {
    const double t = timeAt(x);
    for (int i = 0; i < (int)parts.size(); ++i)
        if (t >= parts[(size_t)i].start && t < parts[(size_t)i].end) return i;
    return parts.empty() ? -1 : (int)parts.size() - 1;
}
std::vector<double> SliceView::cuts() const {
    std::vector<double> out;
    for (auto& p : parts) out.push_back(p.start);
    return out;
}
double SliceView::decayOf(const Part& p) const {
    const double body = std::max(0.0, stopOf(p) - p.start - p.attack - p.fade);
    return p.decay >= 0 && p.sustain < .999 ? std::min(p.decay, body) : body * .35;
}
float SliceView::gainAt(const Part& p, double t) const {
    const double stop = stopOf(p);
    if (t < p.start || t >= stop) return 1.f;
    double gain = p.attack > 0 ? std::min(1.0, (t - p.start) / p.attack) : 1.0;
    // Down to the sustain level over the decay, in a straight line, as RS5K draws it.
    if (p.sustain < .999 && t > p.start + p.attack) {
        const double d = std::max(1e-4, decayOf(p)), into = t - p.start - p.attack;
        gain = std::min(gain, into >= d ? p.sustain : 1.0 - (1.0 - p.sustain) * into / d);
    }
    if (p.fade > 0) gain = std::min(gain, (stop - t) / p.fade);
    return (float)std::clamp(gain, 0.0, 1.0);
}
juce::Point<float> SliceView::gripPoint(Grip which) const {
    if (selected < 0 || selected >= (int)parts.size()) return {};
    const auto& p = parts[(size_t)selected];
    const auto wave = waveArea();
    const float x0 = xOf(p.start), xs = xOf(stopOf(p));
    // Short fades still get handles a few pixels in from the slice's edges, to grab.
    switch (which) {
        case Grip::attack: return {std::max(xOf(p.start + p.attack), x0 + 6.f), wave.getY() + 6.f};
        case Grip::fade: return {std::min(xOf(stopOf(p) - p.fade), xs - 15.f), wave.getY() + 6.f};
        case Grip::stop: return {xs - 4.5f, wave.getCentreY()};
        case Grip::decay: {
            const float top = wave.getY() + 6.f, bottom = wave.getBottom() - 2.f;
            return {xOf(p.start + p.attack + decayOf(p)), top + (bottom - top) * (1.f - (float)p.sustain)};
        }
        default: return {};
    }
}
SliceView::Grip SliceView::gripAt(juce::Point<float> at) const {
    if (selected < 0 || selected >= (int)parts.size() || duration <= 0) return Grip::none;
    const auto stop = gripPoint(Grip::stop);
    if (juce::Rectangle<float>(stop.x - 5.f, stop.y - 14.f, 10.f, 28.f).contains(at)) return Grip::stop;
    if (!fadesShown()) return Grip::none;
    if (gripPoint(Grip::fade).getDistanceFrom(at) <= 7.f) return Grip::fade;
    if (gripPoint(Grip::decay).getDistanceFrom(at) <= 7.f) return Grip::decay;
    if (gripPoint(Grip::attack).getDistanceFrom(at) <= 7.f) return Grip::attack;
    return Grip::none;
}
void SliceView::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(well);g.fillRoundedRectangle(r, 10.f);
    const auto wave = waveArea();
    if (file.empty() || samples.empty() || duration <= 0 || span <= 0) {
        g.setColour(faint);g.setFont(font(12.5f));
        g.drawText(file.empty() ? message : juce::String("Could not read this loop's audio"), getLocalBounds(), juce::Justification::centred);
        return;
    }
    const int width = std::max(1, (int)wave.getWidth());
    const double perPixel = span * rate / width;
    // Min and max of the samples under each pixel, kept until the view changes.
    if ((int)columns.size() != width && perPixel >= 1.0) {
        columns.assign((size_t)width, {0.f, 0.f});
        for (int c = 0; c < width; ++c) {
            const auto a = (size_t)std::clamp((juce::int64)((from + span * c / width) * rate), (juce::int64)0, (juce::int64)samples.size() - 1);
            const auto b = (size_t)std::clamp((juce::int64)((from + span * (c + 1) / width) * rate), (juce::int64)a + 1, (juce::int64)samples.size());
            auto [lo, hi] = std::minmax_element(samples.begin() + (long)a, samples.begin() + (long)b);
            columns[(size_t)c] = {*lo, *hi};
        }
    }
    auto alphaOf = [&](int i) {
        const auto& p = parts[(size_t)i];
        return i == selected || p.onPad ? .92f : p.focus ? .75f : p.silent ? .16f : .38f;
    };
    {
        juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(wave.withTop(r.getY()).withBottom(r.getBottom()).toNearestInt());
        // The selected slice's band, then the waveform in each slice's colour.
        if (selected >= 0 && selected < (int)parts.size()) {
            const auto& p = parts[(size_t)selected];
            g.setColour(p.colour.withAlpha(.13f));
            g.fillRect(juce::Rectangle<float>(xOf(p.start), r.getY() + 2.f, std::max(1.f, xOf(p.end) - xOf(p.start)), wave.getBottom() + 22.f - r.getY()));
        }
        const float mid = wave.getCentreY(), half = wave.getHeight() / 2.f * .95f;
        auto partOf = [&, k = 0](double t) mutable {
            while (k + 1 < (int)parts.size() && t >= parts[(size_t)k + 1].start) ++k;
            while (k > 0 && t < parts[(size_t)k].start) --k;
            return parts.empty() ? -1 : k;
        };
        if (perPixel >= 1.0) {
            // Drawn through each slice's envelope; what it stops short of, faintly.
            for (int c = 0; c < width; ++c) {
                const double t = from + span * (c + .5) / width;
                const int i = partOf(t);
                float gain = 1.f, alpha = .6f;
                if (i >= 0) {
                    const auto& p = parts[(size_t)i];
                    gain = gainAt(p, t);alpha = alphaOf(i) * (t >= stopOf(p) ? .3f : 1.f);
                }
                g.setColour(i < 0 ? faint.withAlpha(alpha) : parts[(size_t)i].colour.withAlpha(alpha));
                const auto [lo, hi] = columns[(size_t)c];
                g.fillRect(wave.getX() + (float)c, mid - hi * gain * half, 1.f, std::max(1.f, (hi - lo) * gain * half));
            }
        } else {
            // Zoomed past one sample a pixel: draw the samples themselves, joined, as a dot each.
            const auto first = (juce::int64)std::floor(from * rate), last = (juce::int64)std::ceil((from + span) * rate);
            for (auto k = std::max<juce::int64>(0, first); k < std::min<juce::int64>((juce::int64)samples.size() - 1, last + 1); ++k) {
                const double t = (double)k / rate, t2 = (double)(k + 1) / rate;
                const int i = partOf(t);
                float g1 = 1.f, g2 = 1.f, alpha = 1.f;
                if (i >= 0) {
                    const auto& p = parts[(size_t)i];
                    g1 = gainAt(p, t);g2 = gainAt(p, t2);alpha = alphaOf(i) * (t >= stopOf(p) ? .3f : 1.f);
                }
                g.setColour(i < 0 ? faint : parts[(size_t)i].colour.withAlpha(alpha));
                const float x1 = xOf(t), x2 = xOf(t2);
                const float y1 = mid - samples[(size_t)k] * g1 * half, y2 = mid - samples[(size_t)k + 1] * g2 * half;
                g.drawLine(x1, y1, x2, y2, 1.2f);
                if (x2 - x1 > 6.f) g.fillEllipse(x1 - 1.5f, y1 - 1.5f, 3.f, 3.f);
            }
        }
        g.setColour(ink.withAlpha(.08f));g.fillRect(wave.getX(), mid, wave.getWidth(), 1.f);
        // Chosen slices: tinted, with a bar along the top of the waveform.
        for (int i : chosen) {
            if (i >= (int)parts.size()) continue;
            const float x1 = std::max(wave.getX(), xOf(parts[(size_t)i].start)), x2 = std::min(wave.getRight(), xOf(parts[(size_t)i].end));
            if (x2 <= x1) continue;
            g.setColour(accent.withAlpha(.09f));g.fillRect(x1, wave.getY(), x2 - x1, wave.getHeight());
            g.setColour(accent);g.fillRect(x1 + 1.f, wave.getY(), std::max(1.f, x2 - x1 - 2.f), 3.f);
        }
        g.setFont(font(10.5f, true));
        for (int i = 0; i < (int)parts.size(); ++i) {
            const auto& p = parts[(size_t)i];
            const float x = xOf(i == dragging ? dragTime : p.start), w = xOf(p.end) - xOf(p.start);
            if (xOf(p.end) < wave.getX() || x > wave.getRight()) continue;
            if (i > 0) {
                const bool held = i == dragging;
                g.setColour(held ? (dragOut ? error : accent) : ink.withAlpha(.35f));
                g.fillRect(juce::Rectangle<float>(x - (held ? 1.f : .5f), r.getY() + 4.f, held ? 2.f : 1.f, r.getHeight() - 14.f));
                juce::Path handle;
                handle.addTriangle(x - 4.f, r.getY() + 4.f, x + 4.f, r.getY() + 4.f, x, r.getY() + 10.f);
                g.fillPath(handle);
            }
            // Labels stay in view while their slice is: from the left edge when it starts off screen.
            const float left = std::max(x, wave.getX()), room = std::min(x + w, wave.getRight()) - left;
            auto fits = [&](const juce::String& t) { return juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), t) <= room - 7.f; };
            const auto number = p.label.upToFirstOccurrenceOf(" ", false, false);
            const auto top = fits(p.label) ? p.label : fits(number) ? number : juce::String();
            g.setColour(i == selected ? ink : p.colour.withAlpha(p.silent ? .5f : .9f));
            g.drawText(top, juce::Rectangle<float>(left + 4.f, r.getY() + 6.f, room - 6.f, 16.f).toNearestInt(), juce::Justification::centredLeft, false);
            // Underneath: a filled tag on the slice each pad plays, what the others play, a bar under the picked pad's slices.
            const float base = wave.getBottom() + 3.f;
            if (p.focus) {g.setColour(p.colour);g.fillRect(left + 1.f, wave.getBottom() - 2.f, std::max(1.f, room - 2.f), 2.f);}
            if (p.onPad) {
                const auto number2 = p.pad.upToFirstOccurrenceOf(" ", false, false);
                const auto tag = fits(p.pad + "  ") ? p.pad : fits(number2 + "  ") ? number2 : juce::String();
                if (tag.isNotEmpty()) {
                    const float tw = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), tag) + 10.f;
                    g.setColour(p.colour);g.fillRoundedRectangle(left + 3.f, base, tw, 17.f, 4.f);
                    g.setColour(bg);g.drawText(tag, juce::Rectangle<float>(left + 3.f, base, tw, 17.f).toNearestInt(), juce::Justification::centred, false);
                } else {
                    g.setColour(p.colour);g.fillRoundedRectangle(left + 2.f, base + 6.f, std::max(2.f, room - 4.f), 5.f, 2.f);
                }
            } else if (p.pad.isNotEmpty() && fits(p.pad)) {
                g.setColour(p.colour.withAlpha(p.focus ? .95f : .6f));
                g.drawText(p.pad, juce::Rectangle<float>(left + 4.f, base, room - 6.f, 17.f).toNearestInt(), juce::Justification::centredLeft, false);
            }
        }
        // Where shortened slices stop: a dashed line.
        for (auto& p : parts)
            if (stopOf(p) < p.end - 1e-6) {
                const float x = xOf(stopOf(p));
                g.setColour(p.colour.withAlpha(.8f));
                for (float y = wave.getY(); y < wave.getBottom(); y += 6.f) g.fillRect(x - .5f, y, 1.f, std::min(3.f, wave.getBottom() - y));
            }
        // The selected slice's envelope, with its handles.
        if (selected >= 0 && selected < (int)parts.size() && dragging < 0) {
            const auto& p = parts[(size_t)selected];
            const double stop = stopOf(p);
            const float top = wave.getY() + 6.f, bottom = wave.getBottom() - 2.f;
            juce::Path env;
            const float level = top + (bottom - top) * (1.f - (float)p.sustain);
            env.startNewSubPath(xOf(p.start), bottom);
            env.lineTo(xOf(p.start + p.attack), top);
            if (p.sustain < .999) env.lineTo(xOf(p.start + p.attack + decayOf(p)), level);
            env.lineTo(xOf(stop - p.fade), p.sustain < .999 ? level : top);
            env.lineTo(xOf(stop), bottom);
            g.setColour(ink.withAlpha(.5f));g.strokePath(env, juce::PathStrokeType(1.f));
            for (auto which : {Grip::attack, Grip::decay, Grip::fade}) {
                if (!fadesShown()) break;
                const auto c = gripPoint(which);
                // The decay handle is a diamond, so it reads as its own control.
                g.setColour(which == grip ? accent : ink);
                if (which == Grip::decay) {
                    juce::Path d;d.addPolygon(c, 4, 5.5f, juce::MathConstants<float>::pi / 4);
                    g.fillPath(d);g.setColour(well);g.strokePath(d, juce::PathStrokeType(1.5f));
                    continue;
                }
                g.fillEllipse(c.x - 4.5f, c.y - 4.5f, 9.f, 9.f);
                g.setColour(well);g.drawEllipse(c.x - 4.5f, c.y - 4.5f, 9.f, 9.f, 1.5f);
            }
            const auto c = gripPoint(Grip::stop);
            const auto tab = juce::Rectangle<float>(c.x - 4.5f, c.y - 13.f, 9.f, 26.f);
            g.setColour(grip == Grip::stop ? accent : ink);g.fillRoundedRectangle(tab, 3.f);
            g.setColour(well);
            for (float y : {-4.f, 0.f, 4.f}) g.fillRect(tab.getX() + 2.5f, c.y + y - .5f, 4.f, 1.f);
        }
        if (position >= 0) {
            g.setColour(ink);g.fillRect(juce::Rectangle<float>(xOf(position) - .75f, wave.getY(), 1.5f, wave.getHeight()));
        }
    }
    if (zoomed()) {
        const auto bar = scrollArea();
        g.setColour(ink.withAlpha(.07f));g.fillRoundedRectangle(bar, 3.f);
        const float x = bar.getX() + bar.getWidth() * (float)(from / duration), w = std::max(18.f, bar.getWidth() * (float)(span / duration));
        g.setColour(ink.withAlpha(scrollGrab >= 0 ? .45f : .28f));g.fillRoundedRectangle(x, bar.getY(), std::min(w, bar.getRight() - x), bar.getHeight(), 3.f);
    }
    if (busy) {g.setColour(bg.withAlpha(.35f));g.fillRoundedRectangle(r, 10.f);}
    if (dragOut) {
        g.setColour(error);g.setFont(font(11.5f, true));
        g.drawText("Release to remove this cut", getLocalBounds().removeFromBottom(22), juce::Justification::centred);
    }
}
void SliceView::mouseMove(const juce::MouseEvent& e) {
    setMouseCursor(gripAt(e.position) != Grip::none || cutNear(e.position.x) > 0 ? juce::MouseCursor::LeftRightResizeCursor
                                                                                : juce::MouseCursor::PointingHandCursor);
}
void SliceView::mouseDown(const juce::MouseEvent& e) {
    if (parts.empty()) return;
    if (zoomed() && scrollArea().expanded(0, 4).contains(e.position)) {
        const auto bar = scrollArea();
        const double t = duration * (e.position.x - bar.getX()) / std::max(1.f, bar.getWidth());
        // Grab the thumb where it was clicked; a click beside it centres the view there.
        scrollGrab = t >= from && t <= from + span ? t - from : span / 2;
        setView(t - scrollGrab, span);
        return;
    }
    if (e.mods.isPopupMenu()) {
        selected = partAt(e.position.x);repaint();
        if (onMenu) onMenu(selected);
        return;
    }
    // The selected slice's envelope handles come before the cut lines they may sit on.
    if (auto which = gripAt(e.position); which != Grip::none) {
        const auto& p = parts[(size_t)selected];
        const double at = which == Grip::attack ? p.start + p.attack : which == Grip::fade ? stopOf(p) - p.fade
                          : which == Grip::decay ? p.start + p.attack + decayOf(p) : stopOf(p);
        grip = which;gripOffset = xOf(at) - e.position.x;
        repaint();
        return;
    }
    const int cut = cutNear(e.position.x);
    if (cut > 0 && e.mods.isAltDown()) {
        auto c = cuts();c.erase(c.begin() + cut);
        if (onCutsChanged) onCutsChanged(c);
        return;
    }
    if (cut > 0) {dragging = cut;dragTime = parts[(size_t)cut].start;dragOut = false;return;}
    const int clicked = partAt(e.position.x);
    // ⌘-click adds or removes a slice from those chosen (with the selected one, when starting);
    // Shift-click chooses the run from the selected one; a plain click lets them go.
    if (clicked >= 0 && (e.mods.isCommandDown() || e.mods.isShiftDown())) {
        auto c = chosen;
        if (e.mods.isShiftDown() && selected >= 0) {
            for (int i = std::min(selected, clicked); i <= std::max(selected, clicked); ++i) c.insert(i);
        } else {
            if (c.empty() && selected >= 0 && selected != clicked) c.insert(selected);
            if (!c.erase(clicked)) c.insert(clicked);
        }
        selected = clicked;
        setChosen(c);
    } else if (!chosen.empty()) {
        setChosen({});
    }
    selected = clicked;repaint();
    if (onSelect) onSelect(selected);
}
void SliceView::mouseDrag(const juce::MouseEvent& e) {
    if (scrollGrab >= 0) {
        const auto bar = scrollArea();
        setView(duration * (e.position.x - bar.getX()) / std::max(1.f, bar.getWidth()) - scrollGrab, span);
        return;
    }
    if (grip != Grip::none) {
        auto& p = parts[(size_t)selected];
        const double t = timeAt(e.position.x + gripOffset), stop = stopOf(p);
        if (grip == Grip::attack) p.attack = std::clamp(t - p.start, 0.0, std::max(0.0, stop - p.start - p.fade));
        else if (grip == Grip::fade) p.fade = std::clamp(stop - t, 0.0, std::max(0.0, stop - p.start - p.attack));
        else if (grip == Grip::decay) {
            // Sideways: how long it takes; up and down: the level it settles at.
            const auto wave = waveArea();
            const float top = wave.getY() + 6.f, bottom = wave.getBottom() - 2.f;
            p.decay = std::clamp(t - p.start - p.attack, .001, std::max(.001, stop - p.start - p.attack - p.fade));
            p.sustain = std::clamp(1.0 - (e.position.y - top) / std::max(1.f, bottom - top), 0.0, 1.0);
            if (p.sustain > .97) p.sustain = 1.0;  // near the top: no decay
        }
        else {
            // Stopping earlier shortens the fades first, the fade out before the fade in.
            p.stop = std::clamp(t, std::min(p.end, p.start + .01), p.end);
            const double length = p.stop - p.start;
            p.attack = std::min(p.attack, length);
            p.fade = std::min(p.fade, length - p.attack);
        }
        repaint();
        return;
    }
    if (dragging <= 0) return;
    // Between its neighbours, leaving each at least 10 ms.
    const double low = parts[(size_t)dragging - 1].start + .01, high = parts[(size_t)dragging].end - .01;
    dragTime = std::clamp(timeAt(e.position.x), low, std::max(low, high));
    dragOut = e.position.y < -24.f || e.position.y > getHeight() + 24.f;
    repaint();
}
void SliceView::mouseUp(const juce::MouseEvent&) {
    if (scrollGrab >= 0) {scrollGrab = -1;repaint();return;}
    if (grip != Grip::none) {
        grip = Grip::none;repaint();
        const auto& p = parts[(size_t)selected];
        if (onShape) onShape(selected, stopOf(p), p.attack, p.fade, p.decay, p.sustain);
        return;
    }
    if (dragging <= 0) return;
    auto c = cuts();
    if (dragOut) c.erase(c.begin() + dragging);
    else c[(size_t)dragging] = dragTime;
    const bool changed = dragOut || std::abs(dragTime - parts[(size_t)dragging].start) > 1e-4;
    dragging = -1;dragOut = false;repaint();
    if (changed && onCutsChanged) onCutsChanged(c);
}
void SliceView::mouseDoubleClick(const juce::MouseEvent& e) {
    // On a handle: back to how SampleLib cut it.
    if (auto which = gripAt(e.position); which != Grip::none) {
        const auto& p = parts[(size_t)selected];
        if (onShape)
            onShape(selected, which == Grip::stop ? p.end : stopOf(p), which == Grip::attack ? sliceAttack : p.attack,
                    which == Grip::fade ? sliceFade : p.fade, which == Grip::decay ? -1.0 : p.decay, which == Grip::decay ? 1.0 : p.sustain);
        return;
    }
    if (parts.empty() || cutNear(e.position.x) > 0 || !waveArea().withTop(0).contains(e.position) || e.mods.isPopupMenu()) return;
    const double t = timeAt(e.position.x);
    auto c = cuts();
    for (double existing : c) if (std::abs(existing - t) < .01) return;
    c.push_back(t);
    std::sort(c.begin(), c.end());
    if (onCutsChanged) onCutsChanged(c);
}
// As in REAPER's arrange view: the wheel zooms around the pointer; sideways (or with Shift) scrolls.
void SliceView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    if (duration <= 0) return;
    const bool sideways = std::abs(w.deltaX) > std::abs(w.deltaY) || e.mods.isShiftDown();
    if (sideways) {
        const float d = std::abs(w.deltaX) > std::abs(w.deltaY) ? w.deltaX : w.deltaY;
        setView(from - d * span * .8, span);
    } else {
        zoom(std::exp(w.deltaY * 1.6), timeAt(e.position.x));
    }
}
void SliceView::mouseMagnify(const juce::MouseEvent& e, float scale) { zoom(scale, timeAt(e.position.x)); }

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


void SoundMapView::setMap(std::optional<SoundMap> m) {
    current = std::move(m);picked.clear();path.clear();selected = -1;hovered = -2;busy = false;
    repaint();
}
const Sample* SoundMapView::selectedSample() const {
    if (!current) return nullptr;
    return selected < (int)current->points.size() ? &sampleOf(selected) : nullptr;
}
void SoundMapView::select(int index) {
    if (!current || index < -1 || index >= (int)current->points.size()) return;
    selected = index;repaint();
    if (onPlay) onPlay(sampleOf(index));
}
void SoundMapView::step(int dx, int dy) {
    if (!current || current->points.empty()) return;
    // The nearest sound in that direction, favouring ones straight ahead.
    const auto from = where(selected);
    int best = -2;
    float score = 1e9f;
    for (int i = -1; i < (int)current->points.size(); ++i) {
        if (i == selected) continue;
        const auto d = where(i) - from;
        const float ahead = d.x * (float)dx + d.y * (float)dy;
        if (ahead <= 1.f) continue;
        const float aside = std::abs(d.x * (float)dy - d.y * (float)dx);
        if (const float s = ahead + 2.5f * aside; s < score) {score = s;best = i;}
    }
    if (best >= -1) select(best);
}
juce::Rectangle<float> SoundMapView::plot() const {
    auto area = getLocalBounds().toFloat().reduced(28.f, 24.f);
    const float side = std::min(area.getWidth(), area.getHeight());
    // Wider than tall: use the width too, so the sounds spread out.
    return area.withSizeKeepingCentre(std::min(area.getWidth(), side * 1.6f), side);
}
juce::Point<float> SoundMapView::where(double x, double y) const {
    const auto p = plot();
    return {p.getCentreX() + (float)x * p.getWidth() / 2.f, p.getCentreY() - (float)y * p.getHeight() / 2.f};
}
juce::Point<float> SoundMapView::where(int index) const {
    if (!current) return {};
    const auto& m = index < 0 ? current->seed : current->points[(size_t)index];
    return where(m.x, m.y);
}
int SoundMapView::at(juce::Point<float> p) const {
    if (!current) return -2;
    int best = -2;
    float distance = 9.f;
    for (int i = -1; i < (int)current->points.size(); ++i)
        if (const float d = where(i).getDistanceFrom(p); d < distance) {distance = d;best = i;}
    return best;
}
void SoundMapView::paint(juce::Graphics& g) {
    using namespace colour;
    g.setColour(well);g.fillRoundedRectangle(getLocalBounds().toFloat(), 10.f);
    const auto p = plot();
    // Rings around the seed: how far from it a sound is.
    g.setColour(hairline);
    for (float r : {.33f, .66f, 1.f})
        g.drawEllipse(juce::Rectangle<float>(p.getWidth() * r, p.getHeight() * r).withCentre(p.getCentre()), 1.f);
    if (!current) {
        g.setColour(busy ? faint : muted);g.setFont(font(13.f));
        g.drawText(busy ? "Placing the sounds\xe2\x80\xa6"_u : message.isNotEmpty() ? message : juce::String("Choose a sound to map the sounds around it"),
                   getLocalBounds().reduced(20), juce::Justification::centred, true);
        return;
    }
    const float alpha = busy ? .35f : 1.f;
    // The drawn line, then the sounds, the picked ones numbered in order.
    if (path.size() > 1) {
        juce::Path line;line.startNewSubPath(path.front());
        for (auto& q : path) line.lineTo(q);
        g.setColour(accent.withAlpha(.5f));g.strokePath(line, juce::PathStrokeType(2.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    for (int i = (int)current->points.size() - 1; i >= -1; --i) {
        const auto c = where(i);
        const auto& s = sampleOf(i);
        const auto colour = soundColour(s.instrument) == faint ? muted : soundColour(s.instrument);
        const float r = i < 0 ? 8.f : 4.5f;
        g.setColour(colour.withAlpha(alpha * (s.file.empty() ? .35f : .9f)));
        g.fillEllipse(c.x - r, c.y - r, r * 2, r * 2);
        if (i < 0) {g.setColour(ink.withAlpha(alpha));g.drawEllipse(c.x - r - 3.f, c.y - r - 3.f, r * 2 + 6.f, r * 2 + 6.f, 1.5f);}
        if (i == selected) {g.setColour(ink);g.drawEllipse(c.x - r - 2.5f, c.y - r - 2.5f, r * 2 + 5.f, r * 2 + 5.f, 1.5f);}
    }
    g.setFont(font(10.f, true));
    for (size_t k = 0; k < picked.size(); ++k) {
        const auto c = where(picked[k]);
        const auto badge = juce::Rectangle<float>(16.f, 14.f).withCentre(c.translated(0, -12.f));
        g.setColour(accent);g.fillRoundedRectangle(badge, 4.f);
        g.setColour(well);g.drawText(juce::String((int)k + 1), badge, juce::Justification::centred, false);
    }
    // The name of the sound under the pointer, or of the selected one.
    const int labelled = hovered >= -1 ? hovered : selected;
    if (labelled >= -1 && labelled < (int)current->points.size()) {
        const auto c = where(labelled);
        const auto& s = sampleOf(labelled);
        juce::String label = text(s.name);
        if (labelled >= 0) label << "  " << juce::roundToInt(current->points[(size_t)labelled].similarity * 100) << "%";
        g.setFont(font(12.f, true));
        const float w = (float)juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), label) + 16.f;
        auto box = juce::Rectangle<float>(w, 22.f).withCentre(c.translated(0, 20.f));
        box = box.constrainedWithin(getLocalBounds().toFloat().reduced(4.f));
        g.setColour(panel.withAlpha(.95f));g.fillRoundedRectangle(box, 6.f);
        g.setColour(ink);g.drawText(label, box, juce::Justification::centred, false);
    }
}
void SoundMapView::mouseMove(const juce::MouseEvent& e) {
    const int h = at(e.position);
    setMouseCursor(h >= -1 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::CrosshairCursor);
    if (h != hovered) {hovered = h;repaint();}
}
void SoundMapView::mouseDown(const juce::MouseEvent& e) {
    if (!current || busy) return;
    const int h = at(e.position);
    if (e.mods.isPopupMenu()) {
        if (h >= -1) {selected = h;repaint();if (onMenu) onMenu(sampleOf(h));}
        return;
    }
    drawing = false;path = {e.position};
    if (h >= -1) select(h);
}
void SoundMapView::mouseDrag(const juce::MouseEvent& e) {
    if (!current || busy || path.empty()) return;
    if (!drawing && e.getDistanceFromDragStart() < 8) return;
    drawing = true;
    if (path.back().getDistanceFrom(e.position) >= 3.f) path.push_back(e.position);
    repaint();
}
void SoundMapView::mouseUp(const juce::MouseEvent&) {
    if (!current || !drawing) {path.clear();return;}
    drawing = false;
    // Sounds within 14 pixels of the line, at most 16 (a bank of pads).
    std::vector<std::pair<double, double>> points, line;
    for (int i = 0; i < (int)current->points.size(); ++i) {const auto c = where(i);points.emplace_back(c.x, c.y);}
    for (auto& q : path) line.emplace_back(q.x, q.y);
    picked = alongPath(points, line, 14.0, 16);
    repaint();
    if (onPicked) onPicked(picked);
}
void SoundMapView::mouseDoubleClick(const juce::MouseEvent& e) {
    if (!current || busy) return;
    if (const int h = at(e.position); h >= 0 && onSeed) onSeed(sampleOf(h));
}
}
