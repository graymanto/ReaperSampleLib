#pragma once
#include "Host.h"
#include "SlicePage.h"
#include "Theme.h"
#include "Widgets.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <set>
#include <thread>
#include <variant>

namespace sl {
class Browser final : public juce::Component,
                      public juce::DragAndDropContainer,
                      private juce::TableListBoxModel,
                      private juce::Timer,
                      private juce::AsyncUpdater {
public:
    explicit Browser(Host&, std::function<void()> toggleDock);
    ~Browser() override;
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
    void stopPreview();
    void setDocked(bool);
    void applySettings(const juce::String& executable, const juce::String& home);
    // Where new tracks' audio comes from: "original" files, copies in the "project" or in the shared "pool".
    std::string audioCopies() const { auto v = host.setting("audioCopies");return v.empty() ? "original" : v; }
    std::string poolFolder() const { return host.setting("poolFolder"); }
    void setAudioCopies(const std::string& where, const std::string& pool);
    void copyProjectAudio(const std::string& where);  // copies what the open project already uses, then relinks it
    enum class Page { browse, instruments, kits, jam, slice, map };
    void showPage(Page p) { changePage(p); }
    // Random kit from one pack (or the search results) and a jam from the loop filters.
    void suggestKit(bool fromSearch = false);
    void generateJam();
    void search(const juce::String& text) { query.setText(text, false);searchNow(true); }
    void showKitSide(const juce::String& name) {
        if (page == Page::jam) {setJamSide(name == "folders" ? JamSide::folders : JamSide::loops);return;}
        setSide(name == "folders" ? Side::folders : name == "unplaced" ? Side::unplaced : Side::samples);
    }
    // For the preview app: "similar" or "slice" on the first result, or "vary" the kit.
    void actOnFirst(const juce::String& action) {
        if (action == "vary") {varyKit();return;}
        if (samples.empty()) return;
        if (action == "similar") findSimilar(samples.front());
        if (action == "slice") sliceLoop(samples.front());
        if (action == "map") {mapTrail.clear();mapAround(samples.front());}
    }
    void typeInSearch(const juce::String& text) { query.grabKeyboardFocus();query.moveCaretToEnd();query.insertTextAtCaret(text); }
private:
    // Channels let a mapping preview run without cancelling a search, and vice versa.
    enum class Task { search, discover, mapping, build, loadKit, kitFolders, kitRandom, jam, kitTree, facets,
                      slice, similar, padSimilar, analyze, saved, favourite, copy, map };
    struct Work { Task task; unsigned generation; Configuration cfg; std::vector<std::string> args; std::string name, candidate; bool kit = false; std::vector<Sample> kitSamples; };
    struct Reply { Work work; std::vector<Sample> samples; std::vector<Candidate> candidates; std::optional<Plan> plan; Pool pool;
                   std::vector<KitFolder> folders; std::vector<Facet> facets; std::string error;
                   std::optional<Slicing> slicing; std::vector<Similar> similar; AnalysisStatus analysis;
                   std::vector<SavedSearch> saved; std::optional<Sample> one; std::vector<Copied> copies; std::optional<SoundMap> soundMap; };
    static constexpr int channels = 14;
    static int channel(Task t) {
        switch (t) {
        case Task::search: case Task::discover: return 0;
        case Task::mapping: return 1;
        case Task::build: case Task::loadKit: return 2;
        case Task::kitFolders: return 3;
        case Task::kitTree: return 5;
        case Task::facets: return 6;
        case Task::slice: return 7;
        case Task::similar: return 0;  // its results replace the search's
        case Task::padSimilar: return 8;
        case Task::analyze: return 9;
        case Task::saved: return 10;
        case Task::favourite: return 11;
        case Task::copy: return 12;
        case Task::map: return 13;
        default: return 4;
        }
    }

    Host& host;
    std::function<void()> dockToggle;
    Configuration config;
    ui::Theme theme;
    Page page = Page::browse;
    bool docked = false;

    // Header
    juce::TextButton browseTab{"Browse"}, instrumentsTab{"Instruments"}, kitsTab{"Kits"}, jamTab{"Jam"}, sliceTab{"Slice"}, mapTab{"Map"};
    ui::IconButton dockButton{"Float window", ui::Icon::undock}, settingsButton{"Settings", ui::Icon::gear};
    // Search
    juce::TextEditor query;
    // "@" in the search box offers the catalogue's sounds, types, keys, tempos and packs.
    juce::TextButton tagButton{"@"};
    juce::ListBox tagList;
    ui::ListModel tagModel;
    ui::KeyHook queryKeys;
    std::vector<Facet> facets, tagMatches;
    std::string facetsKey;
    juce::Range<int> tagRange;
    juce::TextButton localChip{"Local only"}, allChip{"All"}, oneShotChip{"One-shots"}, loopChip{"Loops"}, soundChip{"Any sound"},
        savedChip{"Saved"}, similarChip;
    std::vector<SavedSearch> savedSearches;
    // "Find similar": the results are the sounds closest to this sample, with how close each is.
    std::optional<Sample> similarTo;
    std::map<std::string, double> similarity;
    std::string typeFilter, soundFilter;
    // Browse
    juce::TableListBox table;
    ui::Waveform waveform;
    ui::IconButton playButton{"Preview (Space)", ui::Icon::play, true};
    juce::TextButton loopToggle{"Loop"}, autoToggle{"Auto-play"};
    juce::Slider volume;
    juce::TextButton similarButton{"Similar"}, sliceButton{"Slice"};
    juce::TextButton addPadButton{"Add to pad"}, buildButton{"Build RS5K"}, insertButton{"Insert on track"};
    // Instruments
    juce::ListBox candidateList, regionList;
    ui::ListModel candidateModel, regionModel;
    ui::KeyMap keyMap;
    juce::ToggleButton gmSwitch{"GM layout"};
    juce::TextButton loadPadsButton{"Load into pads"}, buildInstrumentButton{"Build RS5K track"};
    // Kits
    juce::ListBox kitSampleList;
    ui::ListModel kitSampleModel;
    juce::TextEditor kitName;
    juce::TextButton padsLayout{"16 pads"}, gmLayout{"General MIDI"};
    ui::IconButton bankDown{"Lower notes", ui::Icon::left}, bankUp{"Higher notes", ui::Icon::right};
    juce::Viewport padView;
    ui::PadGrid padGrid;
    // Kits sidebar: search results, the library's drum folders, or samples a load could not place.
    enum class Side { samples, folders, unplaced };
    Side side = Side::samples;
    juce::TextButton sideSamples{"Samples"}, sideFolders{"Folders"}, sideUnplaced{"Unplaced"};
    juce::TextButton loadFolderButton{"Load kit"}, randomHereButton{"Random kit from here"}, fillEmptyButton{"Fill empty pads"},
        unplacedButton{"Unplaced"};
    std::vector<KitFolder> folders;
    std::vector<int> folderRows;  // indices into folders that are not hidden by a collapsed parent
    std::set<std::string> expanded;
    std::string foldersKey, selectedFolder;
    juce::TextButton exportButton{"\xe2\x96\xbe"};
    ui::IconButton padPlay{"Preview pad (Space)", ui::Icon::play};
    juce::TextButton padMove{"Move"}, padClear{"Clear"}, clearAll{"Clear all"}, createKit{"Create kit track"};
    juce::TextButton suggestButton{"Suggest"}, rerollKit{"Reroll"};
    // Jam
    juce::TextEditor jamBpm;
    juce::ComboBox jamKey;
    juce::TextButton generateButton{"Generate"}, rerollJam{"Reroll"}, createJam{"Create jam track"};
    ui::PadGrid jamGrid;
    // Jam sidebar: loops matching the search, tempo, key and source folder, or the loop folders.
    // A loop placed by hand is locked.
    enum class JamSide { loops, folders };
    JamSide jamSide = JamSide::loops;
    juce::TextButton jamSideLoops{"Loops"}, jamSideFolders{"Folders"}, jamHereButton{"Jam from this folder"}, jamSourceChip;
    std::optional<KitFolder> jamSource;  // where Generate takes loops from; none is the whole catalogue
    std::vector<int> jamRows;  // search results shown in the loop list, after the key filter
    juce::ListBox jamList;
    ui::ListModel jamListModel;
    // Slice: loops from the search beside the slicer.
    juce::ListBox sliceList;
    ui::ListModel sliceListModel;
    std::unique_ptr<SlicePage> slicer;
    // Map: a sound and its neighbours on a plane; wander by moving to a neighbour, and pick sounds
    // for pads by drawing across them.
    juce::ListBox mapList;
    ui::ListModel mapListModel;
    ui::SoundMapView mapView;
    juce::TextButton mapBack{"Back"}, mapPads{"Put on kit pads"};
    std::vector<Sample> mapTrail;  // where the map has been, for Back
    juce::Rectangle<int> mapInfoArea;
    void mapAround(const Sample&, bool remember = true);
    void mapToPads();
    // Similar sounds per sample, for "Similar sound" on pads: each use takes the next one.
    std::map<std::string, std::pair<std::vector<Sample>, size_t>> padMatches;
    std::string effectiveQuery() const;  // the words with the type and sound chips, as a search
    bool analysisStarted = false;
    int analysisDone = 0;

    juce::AudioFormatManager formats;
    juce::AudioThumbnailCache thumbnailCache{64};
    juce::TooltipWindow tooltips{this, 600};

    std::vector<Sample> samples;
    std::vector<Candidate> candidates;
    std::array<std::optional<Sample>, 128> pads;
    // Suggested pads remember their role so they can be rerolled; locked pads are kept.
    std::array<std::string, 128> padRole;
    std::array<bool, 128> padLocked{};
    Pool kitPool;
    std::map<std::string, size_t> kitCursor;
    std::vector<Candidate> folderKits;
    std::string folderKitsKey;
    static constexpr int jamSlots = 16, jamFirstNote = 48;
    std::array<std::optional<Sample>, jamSlots> jam;
    std::array<bool, jamSlots> jamLocked{};
    Pool jamPool;
    std::map<std::string, size_t> jamCursor;
    int jamSelected = 0;
    std::vector<Sample> unassigned;
    int selectedPad = 36, bankStart = 36;
    std::optional<Plan> mapping;
    std::string mappingFor, playingFile, waveFile, searchKey, discoverKey;
    juce::String status;
    bool statusError = false;
    juce::Rectangle<int> headerArea, tabsArea, infoArea, statusArea, listHeaderArea, detailArea, kitToolbarArea,
        padBarArea, kitFooterArea, instrumentFooterArea, emptyArea, mappingArea, sidebarHintArea, notesArea,
        jamToolbarArea, jamInfoArea, jamBarArea, jamFooterArea;

    // Background CLI worker
    std::mutex mutex;
    std::condition_variable cv;
    std::deque<Work> queue;
    std::vector<Reply> replies;
    std::array<unsigned, channels> generations{};
    std::array<bool, channels> busy{};
    int running = -1;
    std::atomic_bool cancel{false};
    bool shuttingDown = false;
    std::thread worker;
    std::chrono::steady_clock::time_point searchAt{};

    // Tracks wait for their audio to be copied when copies are on.
    struct PendingCopy {
        enum class Kind { create, insert, project } kind = Kind::create;
        Plan plan;
        bool tracks = false;
        juce::String done;
        std::string file;
    };
    std::optional<PendingCopy> pendingCopy;
    // Makes tracks for a plan (copying its audio first when copies are on), then says done.
    void create(Plan plan, bool tracks, const juce::String& done);
    void finishCreate(const Plan& plan, bool tracks, const juce::String& done);
    // copy's arguments for these files to "project" or "pool", or empty with the reason.
    std::vector<std::string> copyArgs(const std::vector<std::string>& files, const std::string& where, std::string& error);
    void finishCopy(const std::vector<Copied>&);
    void workerLoop();
    void schedule(Task, std::vector<std::string>, std::string name = "", std::string candidate = "", bool kit = false,
                  std::vector<Sample> kitSamples = {});
    void timerCallback() override;
    void handleAsyncUpdate() override { deliver(); }
    void deliver();
    void handle(Reply&);
    void searchNow(bool force = false);
    // Similar sounds, sliced loops, favourites and saved searches.
    void findSimilar(const Sample&);
    void clearSimilar();
    void startAnalysis();
    void similarForPad(bool jamPad, int index);
    void varyKit();
    void applyPadMatch(const std::string& target);  // "kit:N", "jam:N" or "vary"
    void sliceLoop(const Sample&);
    void toggleFavourite(const Sample&);
    void showSavedMenu();
    void saveSearch();
    bool padSimilarAllowed(const std::optional<Sample>&) const;
    void changePage(Page);
    void setStatus(const juce::String&, bool error = false);
    bool narrow() const { return getWidth() < 640; }

    // Selection and actions
    std::optional<Sample> selection() const;
    const Candidate* selectedCandidate() const;
    void updateSelection(bool audition = false);
    void audition(const std::optional<Sample>&);
    void togglePreview();
    void insertSelection();
    void buildSelection();
    void showRootMenu(const Sample&);
    void createSingle(const Sample&, bool pitched, std::optional<int> root = {});
    void buildCandidate();
    void loadCandidateIntoPads();
    void requestMapping();
    void updateMapping();
    void showSoundMenu();
    void setSoundFilter(const std::string&);
    void showSettings();
    void setTypeFilter(const std::string&);

    // Kits
    std::vector<int> visibleNotes() const;
    void updatePads();
    void selectPad(int note, bool audition = false);
    void assignPad(int note, Sample, const juce::String& verb = "Assigned");
    void dropOnPad(int note, const juce::String& description);
    void showPadMenu(const Sample&, juce::Component* target, int source = -1);
    void showPadContextMenu(int note);
    bool loadKitPads(const Plan&, const std::vector<Sample>&, const std::string& name, bool gm);
    void loadFolderKit(const Candidate&);
    void showSuggestMenu();
    void setSide(Side);
    void requestFolders();
    void rebuildFolderRows();
    const KitFolder* currentFolder() const;
    void randomFromFolder(const KitFolder&);
    void activateFolder(const KitFolder&);
    void placeUnplaced(int index);
    void fillEmptyPads();
    void showUnplacedMenu();
    void createKitNow();
    void showExportMenu();
    // Tag autocomplete
    void requestFacets();
    void updateTagPopup();
    void acceptTag(int row);
    void hideTagPopup();
    void requestFolderKits();
    void applyKitPool(bool fresh);
    void rerollPad(int note);
    void toggleLock(int note);
    std::string roleOf(int note) const;
    std::set<std::string> padFiles() const;
    // Jam
    std::string jamRole(int slot) const;
    void applyJamPool(bool fresh);
    std::optional<Sample> spareJamLoop(const std::set<std::string>& used);
    void rerollSlot(int slot);
    void selectSlot(int slot, bool audition = false);
    void dropOnSlot(int slot, const juce::String& description);
    void createJamTrack();
    std::optional<std::pair<double, double>> jamTempo() const;  // from the BPM box only
    std::string jamKeyText() const;
    juce::String jamMisfitFor(const Sample&) const;  // why a loop would not fit the jam on the pads
    void setJamSide(JamSide);
    void setJamSource(std::optional<KitFolder>);
    void refreshJamRows();
    const Sample* jamRowSample(int row) const;
    bool foldersShown() const;
    juce::ListBox& folderList();
    void paintFolderRow(juce::Graphics&, int row, int w, int h);
    bool toggleFolderAt(int row, int x);
    void placeOnSlot(int row);
    juce::PopupMenu jamPadMenu(const Sample&) const;
    void assignSlot(int slot, const Sample&);
    void updateJam();
    std::optional<Sample> sampleForFile(const juce::String& file) const;
    juce::String padLabel(int note) const;
    int assignedCount() const;

    // Table model
    int getNumRows() override;
    void paintRowBackground(juce::Graphics&, int, int, int, bool) override;
    void paintCell(juce::Graphics&, int, int, int, int, bool) override;
    void cellDoubleClicked(int, int, const juce::MouseEvent&) override;
    void cellClicked(int, int, const juce::MouseEvent&) override;
    void selectedRowsChanged(int) override;
    void sortOrderChanged(int, bool) override;
    void returnKeyPressed(int) override { insertSelection(); }
    juce::var getDragSourceDescription(const juce::SparseSet<int>&) override;
    bool shouldDropFilesWhenDraggedExternally(const juce::DragAndDropTarget::SourceDetails&, juce::StringArray&, bool&) override;
};
}
