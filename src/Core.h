#pragma once
#include <atomic>
#include <chrono>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace sl {
struct Sample {
    std::string id, name, library, relative, file, type, key, instrument;
    std::optional<int> note;
    std::optional<double> bpm, duration;
    std::optional<int> rate, bits, channels;
    bool favourite = false;
    bool detectedBpm = false, detectedKey = false;  // measured by analysis, not named
    // A slice of the file in seconds (from the slicer); unset plays the whole file.
    std::optional<double> sliceStart, sliceEnd;
    // A slice's fade in and fade out in seconds, ending at sliceEnd; unset leaves the sampler's own.
    std::optional<double> attack, fade;
    // A slice's decay after the fade in (seconds) to a sustain level (0–1): set to tighten a hit.
    std::optional<double> decay, sustain;
};
struct Candidate {
    std::string id, name, library, mode, confidence;
    std::vector<Sample> samples;
    int available = 0, patchCount = 0;
    std::string layout = "keys";  // "pads": one sample per key, no ranges
    std::vector<std::string> notes;  // what the conversion could not carry over
};
struct Region {
    std::string path;
    int root = 60, low = 0, high = 127, lowVelocity = 1, highVelocity = 127;
    bool roundRobin = false, loop = false;
    double start = 0, end = 1;  // the part of the file to play, as fractions of its length
    std::string label;          // names its track and RS5K instead of the file, e.g. a slice
    double attack = -1, release = -1;  // RS5K attack and release in seconds; negative leaves its own
    double tune = 0;                   // semitones added to bring the sample to its root, e.g. -0.12
    double decay = -1, sustain = 0;    // RS5K decay in seconds (negative leaves its own) to sustain in dB
    double gain = 0;                   // dB
    int choke = 0;                     // choke group: a note in a group stops the others in it; 0 for none
};
// A note of a MIDI pattern: at and length in beats when the plan's pattern is in beats, else seconds.
struct PatternNote { double at = 0, length = 0; int note = 60, velocity = 100; };
// kit: no pitch shift and one-shot playback. layers: overlapping regions are intended.
// gate: note-off stops the sample even without pitch shift (loops).
struct Plan {
    std::string name;
    std::vector<Region> regions;
    bool kit = false, layers = false, gate = false;
    std::vector<std::string> notes;
    // Optional MIDI item that plays the instrument, e.g. a sliced loop's original rhythm.
    std::vector<PatternNote> pattern;
    bool patternInBeats = false;
    double patternLength = 0;
};
// Suggested samples by role, for random kits and jams.
struct Pool {
    std::string scope, key;
    double low = 0, high = 0;
    std::map<std::string, std::vector<Sample>> roles;
};
// A folder of drum hits, or a parent of such folders, in display order for a tree.
struct KitFolder {
    std::string library, path, name;
    int hits = 0, local = 0, depth = 0;  // hits under this folder, and how many are on this machine
    bool complete = false, branch = false;  // complete: a whole kit in one folder; branch: has subfolders
};
std::vector<KitFolder> parseFolders(const std::string&);
// A value to filter on: group (sound, type, key, bpm, pack), its label and the search token selecting it.
struct Facet { std::string group, label, token; int count = 0; };
std::vector<Facet> parseFacets(const std::string&);
// Facets matching what follows "@": "kic" finds sound kick, "bpm" lists tempos, "key:a" keys starting with A.
std::vector<Facet> matchFacets(const std::vector<Facet>&, const std::string& typed, size_t limit = 300);
// Jam rules, as SampleLib applies them: a loop's role from its sound; keys fit when the same or
// relative major/minor; a tempo box holds "120" or a range "118-124" / "118..124".
std::string jamRole(const std::string& instrument);
bool jamTonal(const std::string& instrument);
bool keysFit(const std::string& a, const std::string& b);
std::optional<std::pair<double, double>> parseTempo(const std::string&);
// Why a loop would not fit a jam at this tempo and key ("98 BPM", "D major", "no key"), or "" when it fits.
std::string jamMisfit(const Sample&, double low, double high, const std::string& key);
// A loop cut into slices by SampleLib: where each starts and ends, what it sounds like, its pitch
// when it has one clear note, the note it sits on (none when another slice of its kind or pitch is
// used instead) and the note that replays it. Layouts: "order" (every slice on its own note),
// "kit" (General MIDI drums), "notes" (each pitch on its own note, played as an instrument) and
// "sounds" (each distinct sound on its own note from C2, pads named by the user).
// Tonal loops' slices are "note" or "other" outside a kit; a drum loop's are kinds of hit.
constexpr double sliceAttack = .001, sliceFade = .005;  // a slice's fades unless changed: no clicks
struct Slicing {
    struct Slice {
        int index = 0;
        double start = 0, end = 0, level = 0;
        std::optional<double> beat, hz;
        std::optional<int> pitch;
        std::string kind;
        std::optional<int> note;
        int plays = 60;  // -1: left out of the pattern
        std::optional<int> suggestedNote;  // what SampleLib chose, for Put back and Reset
        int suggestedPlays = 60;
        // Where the slice stops sounding (at or before end, so it can stop short without moving the
        // next slice), and its fades in seconds: the fade out ends at stop.
        double stop = 0, attack = sliceAttack, fade = sliceFade;
        bool pitchSet = false;  // its note chosen by ear rather than detected
        std::optional<double> detectedHz;
        std::optional<int> detectedPitch;
        double tail = 0;  // where its sound ends: silence from there to the end
        // After the fade in, the level falls over decay seconds to sustain (0–1); 1 leaves it whole.
        double decay = -1, sustain = 1;
    };
    std::string id, name, file, mode, layout;
    double duration = 0;
    std::optional<double> bpm, beats;
    bool truncated = false, tonal = false;
    std::vector<Slice> slices;
    std::map<int, std::string> names;  // pads named by the user, by note
    // By pad note: choke groups (1–4; hats choke each other unless changed), gain in dB, and pads
    // whose takes become velocity layers, softest first.
    std::map<int, int> chokes, suggestedChokes;
    std::map<int, double> gains;
    std::set<int> layered;
    bool tuned = true;  // notes tuned to the nearest key; off keeps the loop's own tuning
    std::vector<double> cuts;  // the user's own cuts, when they moved any
};
Slicing parseSlicing(const std::string&);
// A slice as a sample of its own, for pads and previews.
Sample sliceSample(const Sample& loop, const Slicing&, const Slicing::Slice&);
// Changing which slices a kit uses. A pad's source is the slice on that note; every other slice
// plays one of the pads, or none (-1) to leave it out of the pattern.
// Make a slice the pad on this note. The slice that was there now plays it; if this slice was
// another pad's source, the next slice playing that pad takes over, so pads are not lost.
void assignSlice(Slicing&, int index, int note);
// Play a slice with this pad in the pattern (-1 leaves it out). A pad's own source always plays it.
void playSliceWith(Slicing&, int index, int note);
// Take the pad off: the slices that played it are left out of the pattern.
void removePad(Slicing&, int note);
// SampleLib's own choice for one slice (when its note is free) or for all of them.
void restoreSlice(Slicing&, int index);
void restoreSlices(Slicing&);
bool slicesEdited(const Slicing&);
// After the loop is sliced again with the same layout, keep the pads and choices from before for
// the slices that still start in the same place (within 3 ms).
void carryEdits(Slicing& fresh, const Slicing& before);
// A slice's stop and fades, kept within it: stop at least 10 ms after its start and no later than
// its end, the fades no longer than what is left.
void shapeSlice(Slicing&, int index, double stop, double attack, double fade);
bool shaped(const Slicing::Slice&);  // stopped short or with its own fades
// Stops, fades and notes set by ear stay with the slices that still start in the same place,
// whatever the layout.
void carryShapes(Slicing& fresh, const Slicing& before);
// The note a slice really is, chosen by ear (none: it has no clear pitch). It is not tuned. In
// the notes layout it moves to that key: onto a new key of its own, or playing the key already
// there, its old key handed to a slice that played it; with no note it leaves the keys.
void setPitch(Slicing&, int index, std::optional<int> pitch);
void restorePitch(Slicing&, int index);  // back to the detected note
// A pad moves to another note, with its name; a pad already there swaps places with it.
void movePad(Slicing&, int from, int to);
void namePad(Slicing&, int note, const std::string& name);  // empty: back to its default name
int freeNote(const Slicing&, int from = 36);  // the first note from `from` with no pad, or -1
// A short reference tone at a note (an electric-piano-like sine with a few harmonics), written
// once to the temporary folder; its path.
std::string referenceTone(int note);
// The slice's name on a pad or track: "3 Kick", or for a tonal loop's note "3 C3".
std::string sliceLabel(const Slicing::Slice&);
// Semitones that bring a slice's measured pitch to its nearest note (0 without one).
double sliceTune(const Slicing::Slice&);
// A slice's decay (seconds after its fade in) and sustain level (0–1, 1 for none), kept within it.
void envelopeSlice(Slicing&, int index, double decay, double sustain);
// Stops a slice (every slice for -1) shortly after its sound ends, with a fade over that end;
// how many changed.
int trimSilence(Slicing&, int index);
// Hats choke each other: in a kit, the open hat (46) with the closed and pedal hats (42, 44); in
// other layouts, the pads whose sound is an open hat with those that are closed hats.
void suggestChokes(Slicing&);
void setChoke(Slicing&, int note, int group);  // 0 takes it out of its group
void setGain(Slicing&, int note, double db);
void setLayered(Slicing&, int note, bool);
int takesOf(const Slicing&, int note);  // slices that play a pad, its own included
// A slicing with every choice made in it, to reopen the loop as it was left.
std::string saveSlicing(const Slicing&);
Slicing loadSlicing(const std::string&);
// The pads as an SFZ instrument: each region plays its slice of the loop (offsets in samples at
// rate), with its fades, envelope, tuning, gain, layers and choke groups. Sample paths are
// relative to the SFZ's folder where they can be.
std::string sliceSfz(const Slicing&, double rate, const std::string& sfzFolder);
// One RS5K per slice on a pad, each playing its part of the file; with pattern, a MIDI item that
// replays the loop from them (in beats when the loop has a tempo, so it follows the project's).
// In the notes layout the slices are an instrument: each covers the keys halfway to the next,
// repitched from its note and tuned to it, and the pattern's notes last as long as the slices.
Plan makeSliceKit(const Slicing&, const std::string& name, bool pattern);
// One slice played across the keyboard, two octaves either side of its pitch (or of C4 without one).
Plan makeSliceInstrument(const Slicing&, int index, const std::string& name);
// Slices chosen by hand as one instrument. byPitch: each note found on its own key, spread across
// the keys like the Notes layout, and repeats of a note as velocity layers (softest lowest, at
// most 8); every slice needs a note. Otherwise one slice per key from firstNote, in loop order,
// each at its own pitch.
Plan makeChosenInstrument(const Slicing&, const std::vector<int>& indices, bool byPitch, const std::string& name, int firstNote = 36);
// Samples that sound like a given one, closest first.
struct Match { Sample sample; double similarity = 0; };
struct Similar { std::string id, name, error; std::vector<Match> matches; };
std::vector<Similar> parseSimilar(const std::string&);
// A sound and its neighbours on a plane (-1..1, the seed at 0,0): sounds alike sit close.
struct MapPoint { Sample sample; double x = 0, y = 0, similarity = 1; };
struct SoundMap { MapPoint seed; std::vector<MapPoint> points; };
SoundMap parseMap(const std::string&);
// The points a drawn path passes within reach of, in the order the path reaches them, each once;
// when more than count are near it, count of them spread evenly along it.
std::vector<int> alongPath(const std::vector<std::pair<double, double>>& points,
                           const std::vector<std::pair<double, double>>& path, double reach, size_t count);
// Progress of the library's audio analysis.
struct AnalysisStatus { int analysed = 0, failed = 0, remaining = 0, offline = 0, total = 0; };
AnalysisStatus parseAnalysis(const std::string&);
struct SavedSearch { std::string name, query; };
std::vector<SavedSearch> parseSaved(const std::string&);
Sample parseSample(const std::string&);
struct Configuration { std::string executable = "samplib", home; };
struct Result { int exitCode = -1; std::string output, error; };
Result runProcess(const std::vector<std::string>& argv, const std::atomic_bool& cancel,
                  std::chrono::milliseconds timeout = std::chrono::seconds(30));
std::vector<std::string> command(const Configuration&, const std::vector<std::string>&);
std::vector<Sample> parseSamples(const std::string&);
std::vector<Candidate> parseCandidates(const std::string&);
Plan parsePlan(const std::string&, std::string name, bool kit);
Pool parsePool(const std::string&);
Plan makeKit(const std::vector<std::pair<int, Sample>>&, std::string name, bool gate = false);
// A known root, or an explicit one, plays chromatically over two octaves either side.
Plan makeSingle(const Sample&, bool pitched, std::optional<int> root = {});
// Whether a sample can sensibly be played chromatically.
bool tonal(const Sample&);
constexpr int maxRegions = 256;
constexpr int gmFirstNote = 35, gmLastNote = 81;
const char* gmDrumName(int note);
// The General MIDI drum notes in groups, as the Kits page lays them out.
struct GmSection { const char* title; std::vector<int> notes; };
const std::vector<GmSection>& gmSections();
std::optional<int> gmDrumNote(const Sample&);
void validatePlan(const Plan&);
// The notes in choke groups, note -> group, and the JSFX that applies them: slot i is slider
// 2i+1 (a note, -1 for none) and slider 2i+2 (its group, 0 for none).
std::map<int, int> chokeGroups(const Plan&);
std::string chokeEffect(int slots);
// Copies of sample files made by SampleLib (into a project's folder or the shared pool): where
// each came from, where the copy is, and "copied", "existing", "inside" or "missing".
struct Copied { std::string source, copy, status; };
std::vector<Copied> parseCopies(const std::string&);
std::vector<std::string> planFiles(const Plan&);  // each file a plan plays, once
// Points a plan at the copies of its files; throws naming any file that could not be copied.
void relinkPlan(Plan&, const std::vector<Copied>&);
}
