#include <regex>
#include "Core.h"
#include <algorithm>
#include <map>
#include <cerrno>
#include <cctype>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <set>
#include <cmath>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <sys/stat.h>
#ifdef __APPLE__
#include <crt_externs.h>
#else
extern char** environ;
#endif
namespace sl {
using json = nlohmann::json;
namespace {
struct Temp {
    int fd = -1;
    Temp() {
        char name[] = "/tmp/reaper-samplelib-XXXXXX";
        fd = mkstemp(name);
        if (fd < 0) throw std::runtime_error("Cannot create temporary process stream");
        unlink(name);
        fcntl(fd, F_SETFD, FD_CLOEXEC);
    }
    ~Temp() { if (fd >= 0) close(fd); }
    Temp(const Temp&) = delete;
    Temp& operator=(const Temp&) = delete;
    std::string read() {
        lseek(fd, 0, SEEK_SET);
        std::string result; char buf[8192];
        for (;;) {
            auto n = ::read(fd, buf, sizeof buf);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            if (result.size() + static_cast<size_t>(n) > 32 * 1024 * 1024)
                throw std::runtime_error("CLI output exceeds 32 MiB");
            result.append(buf, static_cast<size_t>(n));
        }
        return result;
    }
    bool oversized() const {
        struct stat st {};
        return fstat(fd, &st) == 0 && st.st_size > 32 * 1024 * 1024;
    }
};
std::string str(const json& j, const char* key) {
    auto it=j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : "";
}
template<class T> std::optional<T> number(const json& j, const char* key) {
    auto it=j.find(key);
    if (it == j.end() || !it->is_number()) return {};
    return it->get<T>();
}
Sample sample(const json& j) {
    Sample s;
    s.id=str(j,"id"); s.name=str(j,"name"); s.library=str(j,"library");
    s.relative=str(j,"relative"); s.file=str(j,"resolved"); s.type=str(j,"type");
    s.key=str(j,"key"); s.instrument=str(j,"instrument"); s.note=number<int>(j,"note"); s.bpm=number<double>(j,"bpm");
    if(j.contains("audio") && j["audio"].is_object()) {
        const auto& a=j["audio"];
        s.duration=number<double>(a,"duration");
        s.rate=number<int>(a,"rate"); s.bits=number<int>(a,"bits"); s.channels=number<int>(a,"channels");
    }
    if(s.id.empty() || s.name.empty()) throw std::runtime_error("SampleLib returned a sample without ID/name");
    return s;
}
bool valuePresent(const json& j, const char* key) { return j.contains(key) && !j[key].is_null(); }
}
Result runProcess(const std::vector<std::string>& argv, const std::atomic_bool& cancel,
                  std::chrono::milliseconds timeout) {
    if (argv.empty() || argv[0].empty()) return {-1,{}, "Configure the SampleLib executable"};
    if(cancel) return {-1,{}, "Cancelled"};
    Temp out, err;
    posix_spawn_file_actions_t actions;
    if(posix_spawn_file_actions_init(&actions)!=0) return {-1,{},"Cannot initialize child process"};
    posix_spawn_file_actions_addopen(&actions,STDIN_FILENO,"/dev/null",O_RDONLY,0);
    posix_spawn_file_actions_adddup2(&actions,out.fd,STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions,err.fd,STDERR_FILENO);
    std::vector<char*> args;
    for (auto& arg : argv) args.push_back(const_cast<char*>(arg.c_str()));
    args.push_back(nullptr);
    pid_t pid;
#ifdef __APPLE__
    auto env = *_NSGetEnviron();
#else
    auto env = environ;
#endif
    auto rc=posix_spawnp(&pid,args[0],&actions,nullptr,args.data(),env);
    posix_spawn_file_actions_destroy(&actions);
    if(rc!=0) return {-1,{},std::string("Cannot launch SampleLib: ")+std::strerror(rc)};
    auto deadline=std::chrono::steady_clock::now()+timeout;
    int status=0;
    for (;;) {
        auto waited=waitpid(pid,&status,WNOHANG);
        if(waited==pid) break;
        if(waited<0 && errno!=EINTR) return {-1,{},"Child process wait failed"};
        if(cancel||std::chrono::steady_clock::now()>deadline||out.oversized()||err.oversized()) {
            kill(pid,SIGKILL);
            while(waitpid(pid,&status,0)<0 && errno==EINTR) {}
            return {-1,{},cancel?"Cancelled":"SampleLib timed out or output limit exceeded"};
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    return {WIFEXITED(status)?WEXITSTATUS(status):-1,out.read(),err.read()};
}
std::vector<std::string> command(const Configuration& cfg,const std::vector<std::string>& args) {
    auto executable=cfg.executable;
    if(const char* home=std::getenv("HOME");home&&*home) {
        if(executable.starts_with("~/")) {
            executable=(std::filesystem::path(home)/executable.substr(2)).string();
        } else if(executable=="samplib") {
            auto local=std::filesystem::path(home)/"bin"/"samplib";
            std::error_code ec;
            if(std::filesystem::is_regular_file(local,ec)&&access(local.c_str(),X_OK)==0)
                executable=local.string();
        }
    }
    std::vector<std::string> result{std::move(executable),"--json"};
    if(!cfg.home.empty()) { result.push_back("--home"); result.push_back(cfg.home); }
    result.insert(result.end(),args.begin(),args.end());
    return result;
}
std::vector<Sample> parseSamples(const std::string& raw) {
    auto j=json::parse(raw);
    if(!j.is_array()) throw std::runtime_error("Expected SampleLib search array");
    std::vector<Sample> result;
    for(auto& s:j) result.push_back(sample(s));
    return result;
}
std::vector<Candidate> parseCandidates(const std::string& raw) {
    auto j=json::parse(raw);
    if(!j.is_array()) throw std::runtime_error("Expected SampleLib discovery array");
    std::vector<Candidate> result;
    for(auto& c:j) {
        Candidate item;
        item.id=str(c,"id"); item.name=str(c,"name"); item.library=str(c,"library");
        item.mode=str(c,"mode"); item.confidence=str(c,"confidence");
        for(auto& s:c.at("samples")) item.samples.push_back(sample(s));
        item.available=static_cast<int>(std::count_if(item.samples.begin(),item.samples.end(),[](auto& s){return !s.file.empty();}));
        item.patchCount=static_cast<int>(c.at("patches").size());
        if(auto layout=str(c,"layout");!layout.empty())item.layout=layout;
        if(c.contains("notes")&&c["notes"].is_array())for(auto& n:c["notes"])if(n.is_string())item.notes.push_back(n.get<std::string>());
        if(item.id.empty()) throw std::runtime_error("Candidate without ID");
        result.push_back(std::move(item));
    }
    return result;
}
Plan parsePlan(const std::string& raw,std::string name,bool kit) {
    auto j=json::parse(raw);
    Plan p{std::move(name),{},kit};
    p.layers=j.value("layers",false);
    if(j.contains("notes")&&j["notes"].is_array())for(auto& n:j["notes"])if(n.is_string())p.notes.push_back(n.get<std::string>());
    bool reduced=false;
    for(auto& r:j.at("regions")) {
        // RS5K has no round-robin: keep the first variation of each.
        if(valuePresent(r,"sequence")&&r["sequence"].get<int>()>1){reduced=true;continue;}
        Region v{str(r,"path"),r.at("root").get<int>(),r.at("low").get<int>(),r.at("high").get<int>(),
                 r.at("lowVelocity").get<int>(),r.at("highVelocity").get<int>(),
                 false,valuePresent(r,"loopStart")||valuePresent(r,"loopEnd")};
        p.regions.push_back(std::move(v));
    }
    if(reduced)p.notes.push_back("Round robins reduced to the first variation");
    validatePlan(p); return p;
}
Pool parsePool(const std::string& raw) {
    auto j=json::parse(raw);
    if(!j.is_object()||!j.contains("roles")||!j["roles"].is_object())throw std::runtime_error("Expected SampleLib suggestions");
    Pool p;
    p.scope=str(j,"scope");p.key=str(j,"key");
    p.low=number<double>(j,"low").value_or(0);p.high=number<double>(j,"high").value_or(0);
    for(auto& [role,items]:j["roles"].items())
        for(auto& s:items)p.roles[role].push_back(sample(s));
    return p;
}
namespace {
std::string lower(std::string v) {
    std::transform(v.begin(),v.end(),v.begin(),[](unsigned char c){return (char)std::tolower(c);});
    return v;
}
std::vector<std::string> split(const std::string& path) {
    std::vector<std::string> parts;size_t start=0;
    for(size_t i=0;i<=path.size();++i)
        if(i==path.size()||path[i]=='/'){if(i>start)parts.push_back(path.substr(start,i-start));start=i+1;}
    return parts;
}
// Catalogue folders carry a hash after the pack name: "Pack (59e6c96fbcc6)".
std::string packName(const std::string& folder) {
    auto open=folder.rfind(" (");
    if(open==std::string::npos||folder.back()!=')'||folder.size()-open<10)return folder;
    for(size_t i=open+2;i+1<folder.size();++i)if(!std::isxdigit((unsigned char)folder[i]))return folder;
    return folder.substr(0,open);
}
struct FolderNode {
    KitFolder folder;bool listed=false;
    std::map<std::string,FolderNode> children;
};
void flatten(FolderNode& node,int depth,std::string prefix,std::vector<KitFolder>& out) {
    // A folder holding only one subfolder and no hits of its own joins its child: "WAV › Drum Hits".
    if(depth>0&&!node.listed&&node.children.size()==1) {
        auto& child=node.children.begin()->second;
        flatten(child,depth,prefix+node.folder.name+" \xe2\x80\xba ",out);
        return;
    }
    auto f=node.folder;f.name=prefix+f.name;f.depth=depth;f.branch=!node.children.empty();
    out.push_back(f);
    for(auto& [key,child]:node.children)flatten(child,depth+1,"",out);
}
}
std::vector<KitFolder> parseFolders(const std::string& raw) {
    auto j=json::parse(raw);
    if(!j.is_array())throw std::runtime_error("Expected SampleLib folders");
    std::map<std::string,FolderNode> roots;  // by library + top folder
    for(auto& item:j) {
        const auto library=str(item,"library"),path=str(item,"path");
        const auto parts=split(path);
        if(parts.empty())continue;
        const int hits=number<int>(item,"hits").value_or(0),local=number<int>(item,"local").value_or(0);
        auto* level=&roots;FolderNode* node=nullptr;std::string at;
        for(size_t i=0;i<parts.size();++i) {
            at+=(i?"/":"")+parts[i];
            node=&(*level)[i==0?library+'\x1f'+parts[i]:parts[i]];
            node->folder.library=library;node->folder.path=at;
            node->folder.name=i==0?packName(parts[i]):parts[i];
            node->folder.hits+=hits;node->folder.local+=local;
            level=&node->children;
        }
        node->listed=true;
        node->folder.complete=item.value("complete",false);
    }
    std::vector<KitFolder> out;
    for(auto& [key,root]:roots)flatten(root,0,"",out);
    return out;
}
std::vector<Facet> parseFacets(const std::string& raw) {
    auto j=json::parse(raw);
    if(!j.is_object())throw std::runtime_error("Expected SampleLib facets");
    std::vector<Facet> out;
    for(const char* group:{"sound","type","key","bpm","pack"}) {
        if(!j.contains(group)||!j[group].is_array())continue;
        for(auto& v:j[group])
            out.push_back({group,str(v,"label"),str(v,"token"),number<int>(v,"count").value_or(0)});
    }
    return out;
}
std::vector<Facet> matchFacets(const std::vector<Facet>& facets,const std::string& typed,size_t limit) {
    auto t=lower(typed);
    std::string group;
    if(auto colon=t.find(':');colon!=std::string::npos){group=t.substr(0,colon);t=t.substr(colon+1);}
    // 0: a word of the label starts with it; 1: the group's name does; 2: the label contains it.
    std::vector<std::pair<int,size_t>> ranked;
    for(size_t i=0;i<facets.size();++i) {
        const auto& f=facets[i];
        if(!group.empty()&&f.group.rfind(group,0)!=0)continue;
        const auto label=lower(f.label);
        int rank=-1;
        if(t.empty())rank=0;
        else if(label.rfind(t,0)==0)rank=0;
        else if(auto at=label.find(t);at!=std::string::npos)rank=std::isalnum((unsigned char)label[at-1])?2:0;
        else if(group.empty()&&f.group.rfind(t,0)==0)rank=1;
        if(rank>=0)ranked.emplace_back(rank,i);
    }
    std::stable_sort(ranked.begin(),ranked.end(),[](auto& a,auto& b){return a.first<b.first;});
    std::vector<Facet> out;
    for(auto& [rank,i]:ranked){if(out.size()>=limit)break;out.push_back(facets[i]);}
    return out;
}
Plan makeKit(const std::vector<std::pair<int,Sample>>& pads,std::string name,bool gate) {
    Plan p{std::move(name),{},true}; std::set<int> notes;
    p.gate=gate;
    for(const auto& [note,s]:pads) {
        if(!notes.insert(note).second) throw std::runtime_error("Duplicate kit MIDI note");
        p.regions.push_back({s.file,note,note,note});
    }
    validatePlan(p); return p;
}
const char* gmDrumName(int note) {
    static constexpr const char* names[]={
        "Acoustic Bass Drum","Bass Drum 1","Side Stick","Acoustic Snare","Hand Clap","Electric Snare",
        "Low Floor Tom","Closed Hi-Hat","High Floor Tom","Pedal Hi-Hat","Low Tom","Open Hi-Hat",
        "Low-Mid Tom","Hi-Mid Tom","Crash Cymbal 1","High Tom","Ride Cymbal 1","Chinese Cymbal",
        "Ride Bell","Tambourine","Splash Cymbal","Cowbell","Crash Cymbal 2","Vibraslap","Ride Cymbal 2",
        "Hi Bongo","Low Bongo","Mute Hi Conga","Open Hi Conga","Low Conga","High Timbale","Low Timbale",
        "High Agogo","Low Agogo","Cabasa","Maracas","Short Whistle","Long Whistle","Short Guiro","Long Guiro",
        "Claves","Hi Wood Block","Low Wood Block","Mute Cuica","Open Cuica","Mute Triangle","Open Triangle"
    };
    static_assert(std::size(names)==gmLastNote-gmFirstNote+1);
    return note>=gmFirstNote&&note<=gmLastNote?names[note-gmFirstNote]:"";
}
std::optional<int> gmDrumNote(const Sample& sample) {
    auto words=[](std::string_view text) {
        std::string result=" ";
        unsigned char previous=' ';
        for(unsigned char c:text) {
            if(std::isupper(c)&&std::islower(previous))result+=' ';
            if(std::isdigit(c)&&result.back()!=' '&&!std::isdigit(static_cast<unsigned char>(result.back())))result+=' ';
            if(std::isalpha(c)&&std::isdigit(static_cast<unsigned char>(result.back())))result+=' ';
            if(std::isalnum(c))result+=static_cast<char>(std::tolower(c));
            else if(result.back()!=' ')result+=' ';
            previous=c;
        }
        if(result.back()!=' ')result+=' ';
        return result;
    };
    const auto name=words(sample.name);
    const auto instrument=words(sample.instrument);
    auto matches=[&](const std::string& term){return name.find(term)!=std::string::npos||instrument==term;};
    // Prefer the detailed GM descriptions to generic metadata such as "snare".
    for(int note=gmFirstNote;note<=gmLastNote;++note)
        if(matches(words(gmDrumName(note))))return note;
    const std::pair<const char*,int> aliases[]={
        {"side stick",37},{"rimshot",37},{"rim shot",37},{"cross stick",37},
        {"open hihat",46},{"open hat",46},{"hihat open",46},{"hi hat open",46},{"ohat",46},
        {"pedal hihat",44},{"pedal hat",44},{"hihat pedal",44},{"hi hat pedal",44},
        {"closed hihat",42},{"closed hat",42},{"hihat",42},{"hi hat",42},{"chat",42},
        {"kick",36},{"bass drum",36},{"snare",38},{"clap",39},
        {"floor tom",41},{"mid tom",47},{"crash",49},{"ride",51},
        // SampleLib's canonical instrument names.
        {"hat",42},{"tom",45},{"cymbal",49}
    };
    for(const auto& [alias,note]:aliases)
        if(matches(words(alias)))return note;
    return {};
}
bool tonal(const Sample& s) {
    static const std::set<std::string> unpitched{"kick","snare","clap","hat","cymbal","tom","percussion","drum","fx"};
    return s.type!="loop"&&!unpitched.contains(s.instrument)&&!gmDrumNote(s);
}
Plan makeSingle(const Sample& s,bool pitched,std::optional<int> chosen) {
    if(chosen)pitched=true;
    if(pitched&&!s.note&&!chosen) throw std::runtime_error("Choose the sample's root note to play it chromatically");
    int root=chosen.value_or(s.note.value_or(60));
    Plan p{s.name,{{s.file,root,pitched?std::max(0,root-24):root,pitched?std::min(127,root+24):root}},!pitched};
    validatePlan(p);return p;
}
void validatePlan(const Plan& p) {
    if(p.regions.empty()||p.regions.size()>maxRegions) throw std::runtime_error("Choose 1–256 playable regions");
    for(const auto& r:p.regions) {
        std::error_code ec;
        if(r.path.empty()||!std::filesystem::is_regular_file(r.path,ec)) throw std::runtime_error("Sample is offline: "+r.path);
        if(r.root<0||r.root>127||r.low<0||r.high>127||r.low>r.high||
           r.lowVelocity<0||r.highVelocity>127||r.lowVelocity>r.highVelocity) throw std::runtime_error("Invalid MIDI range");
        if(r.roundRobin||r.loop) throw std::runtime_error("Round-robin/loop translation is not yet supported; use SFZ");
    }
    if(p.layers)return;
    // Overlapping regions could require intentional layering. Do not silently discard MIDI.
    for(size_t i=0;i<p.regions.size();++i) for(size_t k=i+1;k<p.regions.size();++k) {
        const auto &a=p.regions[i],&b=p.regions[k];
        if(a.low<=b.high&&b.low<=a.high&&a.lowVelocity<=b.highVelocity&&b.lowVelocity<=a.highVelocity)
            throw std::runtime_error("Overlapping regions require layering support");
    }
}

std::string jamRole(const std::string& i) {
    for (auto* d : {"kick", "snare", "clap", "hat", "cymbal", "tom", "drum"}) if (i == d) return "drums";
    if (i == "percussion" || i == "bass" || i == "vocal" || i == "fx") return i;
    return "music";
}
bool jamTonal(const std::string& i) { const auto r = jamRole(i); return r == "bass" || r == "music" || r == "vocal"; }
namespace {
std::optional<std::pair<int, bool>> keyOf(const std::string& key) {
    static const std::regex pattern(R"(^\s*([A-Ga-g])([#b]?)\s*(m|min|minor|maj|major)?\s*$)");
    std::smatch m;
    if (!std::regex_match(key, m, pattern)) return {};
    static const std::string letters = "C D EF G A B";
    int pitch = (int)letters.find((char)std::toupper((unsigned char)m[1].str()[0]));
    if (m[2] == "#") ++pitch;
    if (m[2] == "b") --pitch;
    const auto mode = m[3].str();
    return std::make_pair((pitch + 12) % 12, mode == "m" || mode == "min" || mode == "minor");
}
}
bool keysFit(const std::string& a, const std::string& b) {
    auto x = keyOf(a), y = keyOf(b);
    if (!x || !y) return false;
    if (*x == *y) return true;
    if (x->second == y->second) return false;
    return (x->second ? (x->first + 3) % 12 : (x->first + 9) % 12) == y->first;
}
std::optional<std::pair<double, double>> parseTempo(const std::string& text) {
    static const std::regex pattern(R"(^\s*(\d{2,3}(?:\.\d+)?)\s*(?:(?:-|\.\.|to)\s*(\d{2,3}(?:\.\d+)?))?\s*$)");
    std::smatch m;
    if (!std::regex_match(text, m, pattern)) return {};
    const double a = std::stod(m[1].str());
    if (!m[2].matched) return std::make_pair(std::round(a) - .5, std::round(a) + .5);
    const double b = std::stod(m[2].str());
    return std::make_pair(std::min(a, b) - .5, std::max(a, b) + .5);
}
std::string jamMisfit(const Sample& s, double low, double high, const std::string& key) {
    if (high > 0) {
        if (!s.bpm) return "no tempo";
        if (*s.bpm < low || *s.bpm > high) {
            auto b = std::to_string(*s.bpm);
            b = b.substr(0, b.find('.') + 2);
            if (b.size() > 2 && b.substr(b.size() - 2) == ".0") b.resize(b.size() - 2);
            return b + " BPM";
        }
    }
    if (!key.empty() && jamTonal(s.instrument)) {
        if (s.key.empty()) return "no key";
        if (!keysFit(key, s.key)) return s.key;
    }
    return {};
}
}
