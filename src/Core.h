#pragma once
#include <atomic>
#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace sl {
struct Sample {
    std::string id, name, library, relative, file, type, key, instrument;
    std::optional<int> note;
    std::optional<double> bpm, duration;
    std::optional<int> rate, bits, channels;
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
};
// kit: no pitch shift and one-shot playback. layers: overlapping regions are intended.
// gate: note-off stops the sample even without pitch shift (loops).
struct Plan {
    std::string name;
    std::vector<Region> regions;
    bool kit = false, layers = false, gate = false;
    std::vector<std::string> notes;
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
std::optional<int> gmDrumNote(const Sample&);
void validatePlan(const Plan&);
}
