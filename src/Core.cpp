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
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <set>
#include <cmath>
#include <fstream>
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
    s.favourite=j.value("favourite",false);
    if(j.contains("detected")&&j["detected"].is_array())
        for(auto& d:j["detected"]) {
            if(d=="bpm")s.detectedBpm=true;
            if(d=="key")s.detectedKey=true;
        }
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
std::map<int,int> chokeGroups(const Plan& plan) {
    std::map<int,int> groups;
    for(auto& r:plan.regions)if(r.choke>0)for(int n=r.low;n<=r.high;++n)groups[n]=r.choke;
    return groups;
}
std::string chokeEffect(int slots) {
    // A note-on in a group sends note-offs to the group's other notes; the group's own note-offs
    // are held back, so its pads play to their end unless choked.
    std::string code="desc:SampleLib choke groups\n//tags: MIDI processing drums\n";
    for(int i=0;i<slots;++i) {
        code+="slider"+std::to_string(2*i+1)+":-1<-1,127,1>-Note "+std::to_string(i+1)+"\n";
        code+="slider"+std::to_string(2*i+2)+":0<0,4,1>-Group "+std::to_string(i+1)+"\n";
    }
    code+="in_pin:none\nout_pin:none\n"
          "@init\nmemset(0,0,128);\n"
          "@slider\nmemset(0,0,128);\ni=0;\nloop("+std::to_string(slots)+",\n"
          "  n=slider(1+i*2); g=slider(2+i*2);\n"
          "  n>=0 && n<128 && g>0 ? 0[n]=g;\n"
          "  i+=1;\n);\n"
          "@block\n"
          "while(midirecv(ofs,m1,m2,m3)) (\n"
          "  s=m1&0xF0; c=m1&0x0F; g=(s==0x80||s==0x90) ? 0[m2] : 0;\n"
          "  s==0x90 && m3>0 && g>0 ? (\n"
          "    n=0; loop(128, n!=m2 && 0[n]==g ? midisend(ofs,0x80|c,n,0); n+=1;);\n"
          "    midisend(ofs,m1,m2,m3);\n"
          "  ) : g==0 ? midisend(ofs,m1,m2,m3);\n"
          ");\n";
    return code;
}
std::vector<Copied> parseCopies(const std::string& raw) {
    auto j=json::parse(raw);
    if(!j.is_array())throw std::runtime_error("Unexpected reply to copy");
    std::vector<Copied> out;
    for(auto& x:j) {
        Copied c{x.at("source").get<std::string>(),x.value("copy",json()).is_string()?x["copy"].get<std::string>():"",x.at("status").get<std::string>()};
        if(c.status!="missing"&&c.copy.empty())throw std::runtime_error("Unexpected reply to copy");
        out.push_back(std::move(c));
    }
    return out;
}
std::vector<std::string> planFiles(const Plan& plan) {
    std::vector<std::string> out;
    for(auto& r:plan.regions)if(!r.path.empty()&&std::find(out.begin(),out.end(),r.path)==out.end())out.push_back(r.path);
    return out;
}
void relinkPlan(Plan& plan,const std::vector<Copied>& copies) {
    for(auto& r:plan.regions) {
        auto it=std::find_if(copies.begin(),copies.end(),[&](const Copied& c){return c.source==r.path;});
        if(it==copies.end()||it->status=="missing")
            throw std::runtime_error("Could not copy "+std::filesystem::path(r.path).filename().string());
        r.path=it->copy;
    }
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
    for(const char* group:{"sound","type","key","bpm","pack","favourite"}) {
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
namespace {
// A sample's fades and envelope on its region; sustain from a level to dB.
void shapeRegion(Region& r,const Sample& s) {
    if(s.attack)r.attack=*s.attack;
    if(s.fade)r.release=*s.fade;
    if(s.decay&&s.sustain&&*s.sustain<.999) {
        r.decay=*s.decay;
        r.sustain=*s.sustain<=1e-6?-120.0:20*std::log10(*s.sustain);
    }
}
}
Plan makeKit(const std::vector<std::pair<int,Sample>>& pads,std::string name,bool gate) {
    Plan p{std::move(name),{},true}; std::set<int> notes;
    p.gate=gate;
    for(const auto& [note,s]:pads) {
        if(!notes.insert(note).second) throw std::runtime_error("Duplicate kit MIDI note");
        Region r{s.file,note,note,note};
        if(s.sliceStart&&s.sliceEnd&&s.duration&&*s.duration>0) {
            r.start=std::clamp(*s.sliceStart / *s.duration,0.0,1.0);
            r.end=std::clamp(*s.sliceEnd / *s.duration,0.0,1.0);
            r.label=s.name;
        }
        shapeRegion(r,s);
        p.regions.push_back(r);
    }
    // Hats choke each other: an open hat stops when a closed or pedal hat plays.
    if(!gate&&notes.contains(46)&&(notes.contains(42)||notes.contains(44)))
        for(auto& r:p.regions)if(r.low==42||r.low==44||r.low==46)r.choke=1;
    validatePlan(p); return p;
}
Slicing parseSlicing(const std::string& raw) {
    auto j=json::parse(raw);
    if(!j.is_object()||!j.contains("slices")||!j["slices"].is_array())throw std::runtime_error("Expected SampleLib slices");
    Slicing out;
    out.id=str(j,"id");out.name=str(j,"name");out.file=str(j,"file");out.mode=str(j,"mode");out.layout=str(j,"layout");
    out.duration=number<double>(j,"duration").value_or(0);
    out.bpm=number<double>(j,"bpm");out.beats=number<double>(j,"beats");
    out.truncated=j.value("truncated",false);
    out.tonal=j.value("tonal",false);
    for(auto& x:j["slices"]) {
        Slicing::Slice s;
        s.index=number<int>(x,"index").value_or((int)out.slices.size());
        s.start=number<double>(x,"start").value_or(0);s.end=number<double>(x,"end").value_or(0);
        s.level=number<double>(x,"level").value_or(0);
        s.beat=number<double>(x,"beat");s.kind=str(x,"kind");s.note=number<int>(x,"note");
        s.hz=number<double>(x,"hz");s.pitch=number<int>(x,"pitch");
        if(s.pitch&&(*s.pitch<0||*s.pitch>127))s.pitch.reset();
        s.detectedHz=s.hz;s.detectedPitch=s.pitch;
        s.plays=number<int>(x,"plays").value_or(s.note.value_or(60));
        s.suggestedNote=s.note;s.suggestedPlays=s.plays;
        if(s.end<=s.start)throw std::runtime_error("SampleLib returned an empty slice");
        // Short slices: the default fades take no more than the slice.
        s.stop=s.end;s.attack=std::min(sliceAttack,(s.end-s.start)/4);s.fade=std::min(sliceFade,(s.end-s.start)/4);
        s.tail=std::clamp(number<double>(x,"tail").value_or(s.end),s.start,s.end);
        out.slices.push_back(std::move(s));
    }
    if(out.duration<=0)throw std::runtime_error("SampleLib returned slices without the loop's length");
    suggestChokes(out);
    return out;
}
std::string sliceLabel(const Slicing::Slice& slice) {
    static const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    std::string what;
    if(slice.kind=="note"&&slice.pitch)what=std::string(names[*slice.pitch%12])+std::to_string(*slice.pitch/12-1);
    else {
        what=slice.kind.empty()?std::string("slice"):slice.kind;
        what[0]=(char)std::toupper((unsigned char)what[0]);
    }
    return std::to_string(slice.index+1)+" "+what;
}
double sliceTune(const Slicing::Slice& slice) {
    if(!slice.hz||!slice.pitch||*slice.hz<=0)return 0;
    const double measured=69+12*std::log2(*slice.hz/440.0);
    return std::clamp(*slice.pitch-measured,-.5,.5);
}
Sample sliceSample(const Sample& loop,const Slicing& slicing,const Slicing::Slice& slice) {
    Sample s=loop;
    s.id=loop.id+"#"+std::to_string(slice.index);
    // Number and kind (or note) first, so a pad or track shows them before the loop's name is cut short.
    // A pad the user named is called that.
    const auto named=slice.note?slicing.names.find(*slice.note):slicing.names.end();
    s.name=(named!=slicing.names.end()?named->second:sliceLabel(slice))+" \xc2\xb7 "+loop.name;
    s.type="oneshot";
    // A tonal loop's slices keep its sound (bass, piano…); a drum loop's are kinds of hit.
    s.instrument=slice.kind=="note"||slice.kind=="other"?loop.instrument:slice.kind=="open hat"?"hat":slice.kind;
    s.bpm.reset();s.key.clear();s.note.reset();s.favourite=false;
    if(slice.kind=="note")s.note=slice.pitch;
    s.duration=slicing.duration;  // of the file: slice bounds are fractions of it
    s.sliceStart=slice.start;s.sliceEnd=slice.stop>slice.start?slice.stop:slice.end;
    s.attack=slice.attack;s.fade=slice.fade;
    if(slice.sustain<.999&&slice.decay>=0){s.decay=slice.decay;s.sustain=slice.sustain;}
    return s;
}
namespace {
Slicing::Slice& sliceAt(Slicing& s,int index) {
    if(index<0||index>=(int)s.slices.size())throw std::runtime_error("No such slice");
    return s.slices[(size_t)index];
}
bool hasPad(const Slicing& s,int note) {
    return std::any_of(s.slices.begin(),s.slices.end(),[&](auto& x){return x.note==note;});
}
}
void assignSlice(Slicing& s,int index,int note) {
    if(note<0||note>127)throw std::runtime_error("Notes are 0–127");
    auto& slice=sliceAt(s,index);
    const auto before=slice.note;
    if(before==note)return;
    for(auto& x:s.slices)if(x.note==note){x.note.reset();x.plays=note;}
    slice.note=note;slice.plays=note;
    if(!before)return;
    // Another slice that played the old pad takes it over.
    for(auto& x:s.slices)if(x.plays==*before&&!x.note){x.note=*before;return;}
}
void playSliceWith(Slicing& s,int index,int note) {
    auto& slice=sliceAt(s,index);
    if(slice.note)throw std::runtime_error("A pad's own slice always plays it");
    if(note>=0&&!hasPad(s,note))throw std::runtime_error("No pad on that note");
    slice.plays=note<0?-1:note;
}
void removePad(Slicing& s,int note) {
    for(auto& x:s.slices) {
        if(x.note==note)x.note.reset();
        if(x.plays==note)x.plays=-1;
    }
    s.names.erase(note);s.chokes.erase(note);s.gains.erase(note);s.layered.erase(note);
}
void restoreSlice(Slicing& s,int index) {
    auto& slice=sliceAt(s,index);
    if(slice.suggestedNote&&slice.note!=slice.suggestedNote){assignSlice(s,index,*slice.suggestedNote);return;}
    if(!slice.note)slice.plays=hasPad(s,slice.suggestedPlays)?slice.suggestedPlays:-1;
}
void restoreSlices(Slicing& s) {
    for(auto& x:s.slices){x.note=x.suggestedNote;x.plays=x.suggestedPlays;}
    s.names.clear();s.gains.clear();s.layered.clear();
    suggestChokes(s);
}
bool slicesEdited(const Slicing& s) {
    return !s.names.empty()||!s.gains.empty()||!s.layered.empty()||s.chokes!=s.suggestedChokes||std::any_of(s.slices.begin(),s.slices.end(),[](auto& x){return x.note!=x.suggestedNote||x.plays!=x.suggestedPlays;});
}
void carryEdits(Slicing& fresh,const Slicing& before) {
    if(fresh.layout!=before.layout||fresh.id!=before.id||!slicesEdited(before))return;
    auto match=[&](const Slicing::Slice& old)->Slicing::Slice*{
        for(auto& x:fresh.slices)if(std::abs(x.start-old.start)<=.003)return &x;
        return nullptr;
    };
    // Pads: the same slice where it still exists, else SampleLib's new choice for that note.
    std::map<int,Slicing::Slice*> pads;
    for(auto& old:before.slices)
        if(old.note)
            if(auto* m=match(old))pads[*old.note]=m;
    for(auto& old:before.slices)
        if(old.note&&!pads.contains(*old.note))
            for(auto& x:fresh.slices)
                if(x.suggestedNote==old.note&&std::none_of(pads.begin(),pads.end(),[&](auto& p){return p.second==&x;}))pads[*old.note]=&x;
    for(auto& x:fresh.slices)x.note.reset();
    for(auto& [note,x]:pads)x->note=note;
    auto pad=[&](int note){return pads.contains(note)?note:-1;};
    for(auto& x:fresh.slices)x.plays=x.note?*x.note:pad(x.suggestedPlays);
    for(auto& old:before.slices)
        if(auto* m=match(old);m&&!m->note)m->plays=pad(old.plays);
    for(auto& [note,name]:before.names)if(pads.contains(note))fresh.names[note]=name;
    for(auto& [note,db]:before.gains)if(pads.contains(note))fresh.gains[note]=db;
    for(int note:before.layered)if(pads.contains(note))fresh.layered.insert(note);
    if(before.chokes!=before.suggestedChokes) {
        fresh.chokes.clear();
        for(auto& [note,group]:before.chokes)if(pads.contains(note))fresh.chokes[note]=group;
    }
}
void shapeSlice(Slicing& s,int index,double stop,double attack,double fade) {
    auto& x=sliceAt(s,index);
    x.stop=std::clamp(stop,std::min(x.end,x.start+.01),x.end);
    const double length=x.stop-x.start;
    x.attack=std::clamp(attack,0.0,length);
    x.fade=std::clamp(fade,0.0,length-x.attack);
}
bool shaped(const Slicing::Slice& x) {
    const double length=x.end-x.start;
    return x.stop<x.end-1e-6||x.sustain<.999||std::abs(x.attack-std::min(sliceAttack,length/4))>1e-6||std::abs(x.fade-std::min(sliceFade,length/4))>1e-6;
}
void carryShapes(Slicing& fresh,const Slicing& before) {
    if(fresh.id!=before.id)return;
    for(auto& old:before.slices) {
        if(!shaped(old)&&!old.pitchSet)continue;
        for(auto& x:fresh.slices) {
            if(std::abs(x.start-old.start)>.003)continue;
            // Stopped short: the same stop when the slice still reaches it. Otherwise to its new end.
            if(shaped(old)) {
                shapeSlice(fresh,x.index,old.stop<old.end-1e-6?old.stop:x.end,old.attack,old.fade);
                envelopeSlice(fresh,x.index,old.decay,old.sustain);
            }
            if(old.pitchSet)setPitch(fresh,x.index,old.pitch);
            break;
        }
    }
}
namespace {
void placePitch(Slicing& s,int index);
}
void setPitch(Slicing& s,int index,std::optional<int> pitch) {
    auto& x=sliceAt(s,index);
    if(pitch&&(*pitch<0||*pitch>127))throw std::runtime_error("Notes are 0–127");
    x.pitch=pitch;
    x.pitchSet=x.pitch!=x.detectedPitch;
    x.hz=x.pitchSet?std::nullopt:x.detectedHz;  // a note chosen by ear is played as it is
    placePitch(s,index);
}
void restorePitch(Slicing& s,int index) {
    auto& x=sliceAt(s,index);
    x.pitch=x.detectedPitch;x.hz=x.detectedHz;x.pitchSet=false;
    placePitch(s,index);
}
namespace {
void placePitch(Slicing& s,int index) {
    auto& x=sliceAt(s,index);
    if(s.tonal&&(x.kind=="note"||x.kind=="other"))x.kind=x.pitch?"note":"other";
    if(s.layout!="notes")return;
    if(!x.pitch) {
        // No note: off the keys, and out of the melody.
        if(x.note){const int old=*x.note;x.note.reset();x.plays=-1;for(auto& y:s.slices)if(y.plays==old&&!y.note){y.note=old;break;}}
        else x.plays=-1;
        return;
    }
    const int note=*x.pitch;
    if(x.note==note)return;
    if(hasPad(s,note)) {
        if(x.note) {
            // Its old key goes to a slice that played it.
            const int old=*x.note;x.note.reset();
            for(auto& y:s.slices)if(y.plays==old&&!y.note&&y.index!=x.index){y.note=old;break;}
            if(!hasPad(s,old))for(auto& y:s.slices)if(y.plays==old)y.plays=-1;
        }
        x.plays=note;
        return;
    }
    assignSlice(s,index,note);
}
}
void movePad(Slicing& s,int from,int to) {
    if(to<0||to>127)throw std::runtime_error("Notes are 0–127");
    if(from==to||!hasPad(s,from))return;
    // Swap the two notes everywhere: the pads, what plays them, their names.
    auto swap=[&](int n){return n==from?to:n==to?from:n;};
    for(auto& x:s.slices){if(x.note)x.note=swap(*x.note);if(x.plays>=0)x.plays=swap(x.plays);}
    auto moved=[&](auto& map){std::decay_t<decltype(map)> out;for(auto& [n,v]:map)out[swap(n)]=v;map=std::move(out);};
    moved(s.names);moved(s.chokes);moved(s.gains);
    std::set<int> layered;
    for(int n:s.layered)layered.insert(swap(n));
    s.layered=std::move(layered);
}
void namePad(Slicing& s,int note,const std::string& name) {
    if(name.empty())s.names.erase(note);else s.names[note]=name;
}
int freeNote(const Slicing& s,int from) {
    for(int n=std::max(0,from);n<128;++n)if(!hasPad(s,n))return n;
    return -1;
}
std::string referenceTone(int note) {
    if(note<0||note>127)throw std::runtime_error("Notes are 0–127");
    const auto folder=std::filesystem::temp_directory_path()/"SampleLib tones";
    const auto path=folder/("tone "+std::to_string(note)+".wav");
    std::error_code ec;
    if(std::filesystem::is_regular_file(path,ec))return path.string();
    std::filesystem::create_directories(folder,ec);
    constexpr int rate=44100,length=rate*3/2;
    const double hz=440.0*std::pow(2.0,(note-69)/12.0);
    std::string data;data.reserve(length*2);
    for(int i=0;i<length;++i) {
        const double t=(double)i/rate;
        double v=0;
        // The fundamental and a few harmonics (none past 18 kHz), a 5 ms attack and a slow decay.
        const double weights[]={1,.3,.12,.05};
        for(int h=1;h<=4;++h)if(hz*h<18000)v+=weights[h-1]*std::sin(2*M_PI*hz*h*t)*std::exp(-t*(1.5+h));
        v*=.45*std::min(1.0,t/.005)*std::min(1.0,(length-i)/(rate*.02));
        const auto sample=(int16_t)std::lround(std::clamp(v,-1.0,1.0)*32000);
        data.push_back((char)(sample&0xff));data.push_back((char)((sample>>8)&0xff));
    }
    auto u32=[](uint32_t v){return std::string{(char)(v&0xff),(char)((v>>8)&0xff),(char)((v>>16)&0xff),(char)((v>>24)&0xff)};};
    auto u16=[](uint16_t v){return std::string{(char)(v&0xff),(char)((v>>8)&0xff)};};
    std::string wav="RIFF"+u32(36+(uint32_t)data.size())+"WAVEfmt "+u32(16)+u16(1)+u16(1)+u32(rate)+u32(rate*2)+u16(2)+u16(16)
                    +"data"+u32((uint32_t)data.size())+data;
    const auto temporary=path.string()+".part";
    {
        std::ofstream out(temporary,std::ios::binary);
        out.write(wav.data(),(std::streamsize)wav.size());
        if(!out)throw std::runtime_error("Cannot write the reference tone");
    }
    std::filesystem::rename(temporary,path,ec);
    if(ec)throw std::runtime_error("Cannot write the reference tone");
    return path.string();
}
namespace {
// Each slice on a note sounds from its own key up to halfway to the next one's, repitched, and the
// lowest and highest reach two octaves past their own notes.
Plan sliceInstrument(const std::vector<std::pair<int,Sample>>& pads,const std::vector<double>& tunes,const std::string& name) {
    Plan p{name,{},false};
    for(size_t i=0;i<pads.size();++i) {
        const auto& [note,s]=pads[i];
        Region r{s.file,note,
                 i==0?std::max(0,note-24):(pads[i-1].first+note)/2+1,
                 i+1==pads.size()?std::min(127,note+24):(note+pads[i+1].first)/2};
        r.start=std::clamp(*s.sliceStart / *s.duration,0.0,1.0);
        r.end=std::clamp(*s.sliceEnd / *s.duration,0.0,1.0);
        r.label=s.name;
        shapeRegion(r,s);
        r.tune=tunes[i];
        p.regions.push_back(r);
    }
    validatePlan(p);return p;
}
}
Plan makeSliceInstrument(const Slicing& slicing,int index,const std::string& name) {
    if(index<0||index>=(int)slicing.slices.size())throw std::runtime_error("No such slice");
    Sample loop;loop.file=slicing.file;loop.name=slicing.name;loop.id=slicing.id;
    const auto& slice=slicing.slices[(size_t)index];
    const int root=slice.pitch.value_or(60);
    return sliceInstrument({{root,sliceSample(loop,slicing,slice)}},{slice.pitch&&slicing.tuned?sliceTune(slice):0.0},name);
}
Plan makeChosenInstrument(const Slicing& slicing,const std::vector<int>& indices,bool byPitch,const std::string& name,int firstNote) {
    std::vector<int> chosen(indices);
    std::sort(chosen.begin(),chosen.end());
    chosen.erase(std::unique(chosen.begin(),chosen.end()),chosen.end());
    if(chosen.empty())throw std::runtime_error("Choose the slices first");
    for(int i:chosen)if(i<0||i>=(int)slicing.slices.size())throw std::runtime_error("No such slice");
    Sample loop;loop.file=slicing.file;loop.name=slicing.name;loop.id=slicing.id;
    auto tuneOf=[&](const Slicing::Slice& s){return slicing.tuned&&!s.pitchSet?sliceTune(s):0.0;};
    if(!byPitch) {
        if(firstNote<0||firstNote+(int)chosen.size()>128)throw std::runtime_error("Too many slices for the keys from "+std::to_string(firstNote));
        Plan p{name,{},true};
        int note=firstNote;
        for(int i:chosen) {
            const auto sample=sliceSample(loop,slicing,slicing.slices[(size_t)i]);
            Region r{sample.file,note,note,note};
            r.start=std::clamp(*sample.sliceStart/slicing.duration,0.0,1.0);
            r.end=std::clamp(*sample.sliceEnd/slicing.duration,0.0,1.0);
            r.label=sample.name;
            shapeRegion(r,sample);
            p.regions.push_back(r);++note;
        }
        validatePlan(p);return p;
    }
    std::map<int,std::vector<const Slicing::Slice*>> byNote;
    for(int i:chosen) {
        const auto& s=slicing.slices[(size_t)i];
        if(!s.pitch)throw std::runtime_error("Slice "+std::to_string(i+1)+" has no note: give it one, or put the slices one per key");
        byNote[*s.pitch].push_back(&s);
    }
    // One sample per note for the key ranges (the loudest take), then its takes as layers.
    std::vector<std::pair<int,Sample>> pads;
    std::vector<double> tunes;
    for(auto& [note,takes]:byNote) {
        std::stable_sort(takes.begin(),takes.end(),[](auto* a,auto* b){return a->level<b->level;});
        if(takes.size()>8)takes.erase(takes.begin(),takes.end()-8);
        pads.emplace_back(note,sliceSample(loop,slicing,*takes.back()));
        tunes.push_back(tuneOf(*takes.back()));
    }
    auto plan=sliceInstrument(pads,tunes,name);
    std::vector<Region> regions;
    size_t i=0;
    for(auto& [note,takes]:byNote) {
        const auto& r=plan.regions[i++];
        const int k=(int)takes.size();
        if(k==1){regions.push_back(r);continue;}
        for(int b=0;b<k;++b) {
            auto layer=r;
            const auto sample=sliceSample(loop,slicing,*takes[(size_t)b]);
            layer.start=std::clamp(*sample.sliceStart/slicing.duration,0.0,1.0);
            layer.end=std::clamp(*sample.sliceEnd/slicing.duration,0.0,1.0);
            layer.label=sample.name;
            layer.attack=-1;layer.release=-1;layer.decay=-1;layer.sustain=0;
            shapeRegion(layer,sample);
            layer.tune=tuneOf(*takes[(size_t)b]);
            layer.lowVelocity=1+b*127/k;layer.highVelocity=(b+1)*127/k;
            regions.push_back(layer);
        }
        plan.layers=true;
    }
    plan.regions=std::move(regions);
    validatePlan(plan);
    return plan;
}
Plan makeSliceKit(const Slicing& slicing,const std::string& name,bool pattern) {
    Sample loop;loop.file=slicing.file;loop.name=slicing.name;loop.id=slicing.id;
    std::vector<std::pair<int,Sample>> pads;
    std::vector<double> tunes;
    std::vector<const Slicing::Slice*> sources;
    for(auto& slice:slicing.slices)
        if(slice.note)sources.push_back(&slice);
    std::sort(sources.begin(),sources.end(),[](auto* a,auto* b){return *a->note<*b->note;});
    for(auto* slice:sources) {
        pads.emplace_back(*slice->note,sliceSample(loop,slicing,*slice));
        // Tuned only where it sits on its own pitch: moved by hand to another note, it plays as it is.
        tunes.push_back(slicing.tuned&&slice->pitch==slice->note?sliceTune(*slice):0.0);
    }
    if(pads.empty())throw std::runtime_error("No slices are on pads");
    const bool instrument=slicing.layout=="notes";
    auto plan=instrument?sliceInstrument(pads,tunes,name):makeKit(pads,name);
    // Regions follow the pads in note order: each takes its pad's choke group and gain, and a
    // layered pad becomes one region per take, softest on the lowest velocities.
    std::map<int,int> velocity;  // slice index -> the velocity that plays its layer
    std::vector<Region> regions;
    for(size_t i=0;i<sources.size();++i) {
        const int note=*sources[i]->note;
        auto r=plan.regions[i];
        r.choke=slicing.chokes.contains(note)?slicing.chokes.at(note):0;
        r.gain=slicing.gains.contains(note)?slicing.gains.at(note):0;
        std::vector<const Slicing::Slice*> takes;
        if(slicing.layered.contains(note))
            for(auto& x:slicing.slices)if(x.plays==note||x.note==note)takes.push_back(&x);
        if(takes.size()<2){regions.push_back(r);continue;}
        std::stable_sort(takes.begin(),takes.end(),[](auto* a,auto* b){return a->level<b->level;});
        if(takes.size()>8)takes.erase(takes.begin(),takes.end()-8);  // the loudest eight
        const int k=(int)takes.size();
        for(int b=0;b<k;++b) {
            auto layer=r;
            const auto sample=sliceSample(loop,slicing,*takes[(size_t)b]);
            layer.start=std::clamp(*sample.sliceStart/slicing.duration,0.0,1.0);
            layer.end=std::clamp(*sample.sliceEnd/slicing.duration,0.0,1.0);
            layer.label=sample.name;
            layer.attack=-1;layer.release=-1;layer.decay=-1;layer.sustain=0;
            shapeRegion(layer,sample);
            layer.tune=instrument&&slicing.tuned&&takes[(size_t)b]->pitch==note?sliceTune(*takes[(size_t)b]):0.0;
            layer.lowVelocity=1+b*127/k;layer.highVelocity=(b+1)*127/k;
            velocity[takes[(size_t)b]->index]=(layer.lowVelocity+layer.highVelocity+1)/2;
            regions.push_back(layer);
        }
        plan.layers=true;
    }
    plan.regions=std::move(regions);
    validatePlan(plan);
    if(!pattern)return plan;
    // In beats when the loop has a tempo, so the pattern follows the project's; else in seconds.
    const bool beats=slicing.bpm&&*slicing.bpm>0&&std::all_of(slicing.slices.begin(),slicing.slices.end(),[](auto& s){return s.beat.has_value();});
    const double scale=beats?*slicing.bpm/60.0:1.0;
    plan.patternInBeats=beats;
    plan.patternLength=beats&&slicing.beats?*slicing.beats:slicing.duration*scale;
    std::set<int> notes;
    for(auto& [note,sample]:pads)notes.insert(note);
    for(auto& slice:slicing.slices) {
        if(!notes.contains(slice.plays))continue;  // left out of the pattern
        const double at=beats?*slice.beat:slice.start;
        // An instrument stops on note-off, so its notes last as long as the slice sounds.
        const double length=(instrument?slice.stop:slice.end)-slice.start;
        plan.pattern.push_back({at,std::max(0.01,length*scale),slice.plays,velocity.contains(slice.index)?velocity.at(slice.index):100});
    }
    return plan;
}
void envelopeSlice(Slicing& s,int index,double decay,double sustain) {
    auto& x=sliceAt(s,index);
    x.sustain=std::clamp(sustain,0.0,1.0);
    x.decay=x.sustain>=.999?-1:std::clamp(decay,.001,std::max(.001,x.stop-x.start-x.attack));
}
int trimSilence(Slicing& s,int index) {
    int changed=0;
    for(auto& x:s.slices) {
        if(index>=0&&x.index!=index)continue;
        // A little past the end of its sound, so the tail's last ring is kept; a fade over it.
        const double stop=std::min(x.end,x.tail+.01);
        if(stop>=x.stop-.005)continue;
        const double fade=std::max(x.fade,std::min(.01,(stop-x.start)/4));
        shapeSlice(s,x.index,stop,x.attack,fade);
        ++changed;
    }
    return changed;
}
void suggestChokes(Slicing& s) {
    std::map<int,int> chokes;
    std::set<int> closed,open;
    for(auto& x:s.slices) {
        if(!x.note)continue;
        if(s.layout=="kit") {
            if(*x.note==46)open.insert(46);
            if(*x.note==42||*x.note==44)closed.insert(*x.note);
        } else if(x.kind=="open hat")open.insert(*x.note);
        else if(x.kind=="hat")closed.insert(*x.note);
    }
    if(!open.empty()&&!closed.empty()) {
        for(int n:open)chokes[n]=1;
        for(int n:closed)chokes[n]=1;
    }
    s.chokes=s.suggestedChokes=chokes;
}
void setChoke(Slicing& s,int note,int group) {
    if(group<0||group>4)throw std::runtime_error("Choke groups are 1–4");
    if(group==0)s.chokes.erase(note);else s.chokes[note]=group;
}
void setGain(Slicing& s,int note,double db) {
    if(std::abs(db)<1e-3)s.gains.erase(note);else s.gains[note]=std::clamp(db,-60.0,12.0);
}
void setLayered(Slicing& s,int note,bool on) {
    if(on)s.layered.insert(note);else s.layered.erase(note);
}
int takesOf(const Slicing& s,int note) {
    return (int)std::count_if(s.slices.begin(),s.slices.end(),[&](auto& x){return x.note==note||(!x.note&&x.plays==note);});
}
std::string saveSlicing(const Slicing& s) {
    json slices=json::array();
    auto opt=[](const auto& v)->json{return v?json(*v):json();};
    for(auto& x:s.slices)
        slices.push_back({{"index",x.index},{"start",x.start},{"end",x.end},{"level",x.level},{"beat",opt(x.beat)},{"hz",opt(x.hz)},
                          {"pitch",opt(x.pitch)},{"kind",x.kind},{"note",opt(x.note)},{"plays",x.plays},{"suggestedNote",opt(x.suggestedNote)},
                          {"suggestedPlays",x.suggestedPlays},{"stop",x.stop},{"attack",x.attack},{"fade",x.fade},{"pitchSet",x.pitchSet},
                          {"detectedHz",opt(x.detectedHz)},{"detectedPitch",opt(x.detectedPitch)},{"tail",x.tail},{"decay",x.decay},{"sustain",x.sustain}});
    auto byNote=[](const auto& map){json out=json::object();for(auto& [n,v]:map)out[std::to_string(n)]=v;return out;};
    return json{{"version",1},{"id",s.id},{"name",s.name},{"file",s.file},{"mode",s.mode},{"layout",s.layout},{"duration",s.duration},
                {"bpm",opt(s.bpm)},{"beats",opt(s.beats)},{"truncated",s.truncated},{"tonal",s.tonal},{"slices",slices},
                {"names",byNote(s.names)},{"chokes",byNote(s.chokes)},{"suggestedChokes",byNote(s.suggestedChokes)},{"gains",byNote(s.gains)},
                {"layered",s.layered},{"tuned",s.tuned},{"cuts",s.cuts}}.dump();
}
Slicing loadSlicing(const std::string& raw) {
    auto j=json::parse(raw);
    if(!j.is_object()||j.value("version",0)!=1||!j.contains("slices")||!j["slices"].is_array())throw std::runtime_error("Not a saved slicing");
    Slicing s;
    s.id=str(j,"id");s.name=str(j,"name");s.file=str(j,"file");s.mode=str(j,"mode");s.layout=str(j,"layout");
    s.duration=number<double>(j,"duration").value_or(0);s.bpm=number<double>(j,"bpm");s.beats=number<double>(j,"beats");
    s.truncated=j.value("truncated",false);s.tonal=j.value("tonal",false);s.tuned=j.value("tuned",true);
    for(auto& x:j["slices"]) {
        Slicing::Slice c;
        c.index=x.at("index").get<int>();c.start=x.at("start").get<double>();c.end=x.at("end").get<double>();
        c.level=number<double>(x,"level").value_or(0);c.beat=number<double>(x,"beat");c.hz=number<double>(x,"hz");
        c.pitch=number<int>(x,"pitch");c.kind=str(x,"kind");c.note=number<int>(x,"note");c.plays=number<int>(x,"plays").value_or(-1);
        c.suggestedNote=number<int>(x,"suggestedNote");c.suggestedPlays=number<int>(x,"suggestedPlays").value_or(-1);
        c.stop=number<double>(x,"stop").value_or(c.end);c.attack=number<double>(x,"attack").value_or(sliceAttack);
        c.fade=number<double>(x,"fade").value_or(sliceFade);c.pitchSet=x.value("pitchSet",false);
        c.detectedHz=number<double>(x,"detectedHz");c.detectedPitch=number<int>(x,"detectedPitch");
        c.tail=number<double>(x,"tail").value_or(c.end);c.decay=number<double>(x,"decay").value_or(-1);c.sustain=number<double>(x,"sustain").value_or(1);
        if(c.end<=c.start||c.index!=(int)s.slices.size())throw std::runtime_error("Not a saved slicing");
        s.slices.push_back(c);
    }
    auto notes=[&](const char* key,auto& map) {
        if(!j.contains(key)||!j[key].is_object())return;
        for(auto& [n,v]:j[key].items())map[std::stoi(n)]=v.get<typename std::decay_t<decltype(map)>::mapped_type>();
    };
    notes("names",s.names);notes("chokes",s.chokes);notes("suggestedChokes",s.suggestedChokes);notes("gains",s.gains);
    if(j.contains("layered")&&j["layered"].is_array())for(auto& n:j["layered"])s.layered.insert(n.get<int>());
    if(j.contains("cuts")&&j["cuts"].is_array())for(auto& c:j["cuts"])s.cuts.push_back(c.get<double>());
    if(s.duration<=0||s.slices.empty())throw std::runtime_error("Not a saved slicing");
    return s;
}
std::string sliceSfz(const Slicing& slicing,double rate,const std::string& sfzFolder) {
    if(rate<=0)throw std::runtime_error("The loop's sample rate is not known");
    const auto plan=makeSliceKit(slicing,slicing.name,false);
    std::error_code ec;
    auto path=std::filesystem::path(slicing.file);
    auto relative=std::filesystem::relative(path,sfzFolder,ec);
    std::string sample=(ec||relative.empty()?path:relative).generic_string();
    auto fixed=[](double v,int places){std::ostringstream o;o.setf(std::ios::fixed);o.precision(places);o<<v;return o.str();};
    std::ostringstream out;
    out<<"// "<<slicing.name<<", sliced by SampleLib\n";
    out<<"<control>\n<global> "<<(plan.kit?"loop_mode=one_shot":"loop_mode=no_loop")<<"\n";
    for(auto& r:plan.regions) {
        const auto frames=(long long)std::llround(slicing.duration*rate);
        out<<"<region> sample="<<sample<<" offset="<<std::llround(r.start*frames)<<" end="<<std::max(0LL,std::llround(r.end*frames)-1);
        if(r.low==r.high)out<<" key="<<r.low;
        else out<<" lokey="<<r.low<<" hikey="<<r.high<<" pitch_keycenter="<<r.root;
        if(r.lowVelocity>1||r.highVelocity<127)out<<" lovel="<<r.lowVelocity<<" hivel="<<r.highVelocity;
        if(std::abs(r.tune)>1e-4)out<<" tune="<<std::lround(r.tune*100);
        if(r.attack>=0)out<<" ampeg_attack="<<fixed(r.attack,4);
        if(r.release>=0)out<<" ampeg_release="<<fixed(r.release,4);
        if(r.decay>=0)out<<" ampeg_decay="<<fixed(r.decay,4)<<" ampeg_sustain="<<fixed(100*std::pow(10.0,r.sustain/20),2);
        if(std::abs(r.gain)>1e-3)out<<" volume="<<fixed(r.gain,1);
        if(r.choke>0)out<<" group="<<r.choke<<" off_by="<<r.choke;
        out<<"\n";
    }
    return out.str();
}
std::vector<Similar> parseSimilar(const std::string& raw) {
    auto j=json::parse(raw);
    if(!j.is_array())throw std::runtime_error("Expected SampleLib similar results");
    std::vector<Similar> out;
    for(auto& group:j) {
        Similar s{str(group,"id"),str(group,"name"),str(group,"error"),{}};
        if(group.contains("matches")&&group["matches"].is_array())
            for(auto& m:group["matches"])
                if(m.contains("sample"))s.matches.push_back({sample(m["sample"]),number<double>(m,"similarity").value_or(0)});
        out.push_back(std::move(s));
    }
    return out;
}
SoundMap parseMap(const std::string& raw) {
    auto j=json::parse(raw);
    if(!j.is_object()||!j.contains("seed")||!j.contains("points")||!j["points"].is_array())throw std::runtime_error("Expected a SampleLib map");
    auto point=[](const json& p){
        if(!p.contains("sample"))throw std::runtime_error("Expected a SampleLib map");
        return MapPoint{sample(p["sample"]),std::clamp(number<double>(p,"x").value_or(0),-1.0,1.0),
                        std::clamp(number<double>(p,"y").value_or(0),-1.0,1.0),number<double>(p,"similarity").value_or(1)};
    };
    SoundMap m{point(j["seed"]),{}};
    for(auto& p:j["points"])m.points.push_back(point(p));
    return m;
}
std::vector<int> alongPath(const std::vector<std::pair<double,double>>& points,const std::vector<std::pair<double,double>>& path,double reach,size_t count) {
    if(path.empty()||count==0)return {};
    // Each point's nearest place on the path, as a distance along it.
    std::vector<std::pair<double,int>> near;
    for(size_t i=0;i<points.size();++i) {
        const auto [px,py]=points[i];
        double best=std::hypot(px-path[0].first,py-path[0].second),at=0,walked=0;
        for(size_t k=1;k<path.size();++k) {
            const auto [ax,ay]=path[k-1];const auto [bx,by]=path[k];
            const double dx=bx-ax,dy=by-ay,length=std::hypot(dx,dy);
            const double t=length>0?std::clamp(((px-ax)*dx+(py-ay)*dy)/(length*length),0.0,1.0):0.0;
            const double d=std::hypot(px-(ax+t*dx),py-(ay+t*dy));
            if(d<best){best=d;at=walked+t*length;}
            walked+=length;
        }
        if(best<=reach)near.emplace_back(at,(int)i);
    }
    std::stable_sort(near.begin(),near.end());
    std::vector<int> out;
    if(near.size()<=count){for(auto& [at,i]:near)out.push_back(i);return out;}
    for(size_t k=0;k<count;++k)out.push_back(near[k*(near.size()-1)/std::max<size_t>(1,count-1)].second);
    return out;
}
AnalysisStatus parseAnalysis(const std::string& raw) {
    auto j=json::parse(raw);
    if(!j.is_object())throw std::runtime_error("Expected SampleLib analysis progress");
    return {number<int>(j,"analysed").value_or(0),number<int>(j,"failed").value_or(0),number<int>(j,"remaining").value_or(0),
            number<int>(j,"offline").value_or(0),number<int>(j,"total").value_or(0)};
}
std::vector<SavedSearch> parseSaved(const std::string& raw) {
    auto j=json::parse(raw);
    if(!j.is_array())throw std::runtime_error("Expected SampleLib saved searches");
    std::vector<SavedSearch> out;
    for(auto& x:j)out.push_back({str(x,"name"),str(x,"query")});
    return out;
}
Sample parseSample(const std::string& raw) { return sample(json::parse(raw)); }
const std::vector<GmSection>& gmSections() {
    static const std::vector<GmSection> s{
        {"Kicks & snares", {35, 36, 37, 38, 39, 40}},
        {"Hi-hats", {42, 44, 46}},
        {"Toms", {41, 43, 45, 47, 48, 50}},
        {"Cymbals", {49, 51, 52, 53, 55, 57, 59}},
        {"Percussion", {54, 56, 58, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81}},
    };
    return s;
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
        if(!(r.start>=0&&r.end<=1&&r.start<r.end)) throw std::runtime_error("Invalid sample start and end");
    }
    for(const auto& n:p.pattern)
        if(n.note<0||n.note>127||!(n.at>=0)||!(n.length>0)) throw std::runtime_error("Invalid pattern note");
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
