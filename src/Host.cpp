#include "Host.h"
#include "ReaperApi.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <functional>
#include <fstream>
#include <iterator>
#include <cstring>
#include <map>
#include <stdexcept>
#include <vector>
#include <cstdlib>

namespace sl {
namespace {
// Plays part of a file the way RS5K would: a fade in, a fade out ending at the slice's end, and
// silence after it, so a slice neither clicks nor lets the next hit through before the UI timer
// stops the preview.
class SliceSource final : public PCM_source {
public:
    SliceSource(PCM_source* inner, double start, double end, double attack, double fade) : src(inner), from(start), to(end),
        fadeIn((std::max)(0., attack)), fadeOut((std::max)(0., fade)) {}
    ~SliceSource() override { delete src; }
    PCM_source* Duplicate() override { auto* d = src->Duplicate(); return d ? new SliceSource(d, from, to, fadeIn, fadeOut) : nullptr; }
    bool IsAvailable() override { return src->IsAvailable(); }
    void SetAvailable(bool a) override { src->SetAvailable(a); }
    const char* GetType() override { return src->GetType(); }
    const char* GetFileName() override { return src->GetFileName(); }
    bool SetFileName(const char* f) override { return src->SetFileName(f); }
    PCM_source* GetSource() override { return src; }
    int GetNumChannels() override { return src->GetNumChannels(); }
    double GetSampleRate() override { return src->GetSampleRate(); }
    double GetLength() override { return src->GetLength(); }
    int GetBitsPerSample() override { return src->GetBitsPerSample(); }
    int PropertiesWindow(HWND parent) override { return src->PropertiesWindow(parent); }
    void GetPeakInfo(PCM_source_peaktransfer_t* b) override { src->GetPeakInfo(b); }
    void SaveState(ProjectStateContext* c) override { src->SaveState(c); }
    int LoadState(const char* line, ProjectStateContext* c) override { return src->LoadState(line, c); }
    void Peaks_Clear(bool d) override { src->Peaks_Clear(d); }
    int PeaksBuild_Begin() override { return src->PeaksBuild_Begin(); }
    int PeaksBuild_Run() override { return src->PeaksBuild_Run(); }
    void PeaksBuild_Finish() override { src->PeaksBuild_Finish(); }
    int Extended(int call, void* a, void* b, void* c) override { return src->Extended(call, a, b, c); }
    void GetSamples(PCM_source_transfer_t* block) override {
        src->GetSamples(block);
        if (block->samples_out <= 0 || block->samplerate <= 0 || !block->samples) return;
        const int channels = (std::max)(1, block->nch);
        for (int i = 0; i < block->samples_out; ++i) {
            const double t = block->time_s + i / block->samplerate;
            double gain = fadeIn > 0 ? std::clamp((t - from) / fadeIn, 0., 1.) : t >= from ? 1. : 0.;
            gain = (std::min)(gain, fadeOut > 0 ? std::clamp((to - t) / fadeOut, 0., 1.) : t < to ? 1. : 0.);
            if (gain < 1.)
                for (int c = 0; c < channels; ++c) block->samples[i * channels + c] *= gain;
        }
    }
private:
    PCM_source* src;
    double from, to, fadeIn, fadeOut;
};
}
struct Host::Impl {
    preview_register_t preview{};
    bool active=false;
    double end=-1;
    Impl() { pthread_mutex_init(&preview.mutex,nullptr); }
    ~Impl() { pthread_mutex_destroy(&preview.mutex); }
};
Host::Host():impl(std::make_unique<Impl>()) {}
Host::~Host(){stop();}
void Host::stop() {
    if(impl->active){StopPreview(&impl->preview);impl->active=false;}
    delete impl->preview.src;impl->preview.src=nullptr;
}
bool Host::preview(const std::string& file,double volume,bool loop,std::string& error,double start,double end,double attack,double fade) {
    stop();
    impl->end=end>start?end:-1;
    std::error_code ec;
    if(file.empty()||!std::filesystem::is_regular_file(file,ec)){error="Sample is not available locally";return false;}
    auto& p=impl->preview;
    p.src=PCM_Source_CreateFromFile(file.c_str()); if(!p.src){error="REAPER could not decode the sample";return false;}
    if(impl->end>0)p.src=new SliceSource(p.src,(std::max)(0.0,start),impl->end,attack,fade);
    p.curpos=(std::max)(0.0,start);p.loop=loop&&impl->end<0;p.volume=std::clamp(volume,0.,1.);p.m_out_chan=0;p.preview_track=nullptr;
    impl->active=PlayPreview(&p)!=0;
    if(!impl->active){delete p.src;p.src=nullptr;error="REAPER could not start preview";return false;}
    return true;
}
double Host::previewPosition() {
    auto& p=impl->preview;
    if(!impl->active||!p.src)return -1;
    pthread_mutex_lock(&p.mutex);
    const double position=p.curpos;const bool loop=p.loop;
    pthread_mutex_unlock(&p.mutex);
    const double length=p.src->GetLength();
    if(length<=0)return -1;
    if(impl->end>0&&position>=impl->end){stop();return -1;}
    if(loop)return std::fmod(position,length);
    if(position>=length){stop();return -1;}
    return position;
}
void Host::setPreviewVolume(double v) {
    pthread_mutex_lock(&impl->preview.mutex);
    impl->preview.volume=std::clamp(v,0.,1.);
    pthread_mutex_unlock(&impl->preview.mutex);
}
bool Host::insertAudio(const std::string& file,std::string& error) {
    std::error_code ec;
    if(file.empty()||!std::filesystem::is_regular_file(file,ec)){error="Sample is not available locally";return false;}
    if(InsertMedia(file.c_str(),GetSelectedTrack(nullptr,0)?0:1)==0){error="REAPER rejected audio insertion";return false;}
    return true;
}
namespace {
std::string normalized(std::string s) {
    std::string out;
    for(unsigned char c:s) if(std::isalnum(c)) out+=static_cast<char>(std::tolower(c));
    return out;
}
int parameter(MediaTrack* t,int fx,std::initializer_list<const char*> aliases) {
    for(int i=0;i<TrackFX_GetNumParams(t,fx);++i){
        char name[256]{};
        if(!TrackFX_GetParamName(t,fx,i,name,sizeof name))continue;
        auto n=normalized(name);
        for(auto* alias:aliases) if(n==alias)return i;
    }
    return -1;
}
void setNorm(MediaTrack* t,int fx,int i,double value,const char* label) {
    if(i<0||!TrackFX_SetParamNormalized(t,fx,i,std::clamp(value,0.,1.)))
        throw std::runtime_error(std::string("RS5K parameter unavailable: ")+label);
}
// The value REAPER shows for a normalized parameter value; "-inf" (a level of nothing) is -150.
double shown(MediaTrack* t,int fx,int param,double v) {
    char buf[128]{};
    if(!TrackFX_FormatParamValueNormalized(t,fx,param,v,buf,sizeof buf))throw std::runtime_error("RS5K parameter formatting unavailable");
    if(std::strstr(buf,"inf"))return buf[0]=='-'?-150.0:150.0;
    char* end=nullptr;const double result=std::strtod(buf,&end);
    if(end==buf||!std::isfinite(result))throw std::runtime_error(std::string("Unexpected parameter format: ")+buf);
    return result;
}
double formatted(MediaTrack* t,int fx,int param,double v) {
    char buf[128]{};
    if(!TrackFX_FormatParamValueNormalized(t,fx,param,v,buf,sizeof buf))throw std::runtime_error("RS5K pitch formatting unavailable");
    char* end=nullptr;const double result=std::strtod(buf,&end);
    if(end==buf||!std::isfinite(result))throw std::runtime_error(std::string("Unexpected pitch format: ")+buf);
    return result;
}
void pitch(MediaTrack* t,int fx,int param,int semitones,const char* label) {
    if(param<0)throw std::runtime_error(std::string("RS5K parameter unavailable: ")+label);
    // RS5K's pitch endpoints are linear. The display rounds to whole semitones,
    // so finding the first matching display value would detune the sample.
    const double lo=formatted(t,fx,param,0),hi=formatted(t,fx,param,1);
    if(semitones<lo||semitones>hi||hi<=lo)throw std::runtime_error("Requested pitch exceeds RS5K's supported range");
    const double n=(semitones-lo)/(hi-lo);
    if(formatted(t,fx,param,n)!=semitones)throw std::runtime_error("Cannot represent requested pitch accurately");
    setNorm(t,fx,param,n,label);
}
// Sets a parameter to the value REAPER displays for it (ms for RS5K's attack and release,
// semitones for pitch adjust), found by halving its normalized range; clamped to what it allows.
void displayed(MediaTrack* t,int fx,int param,double value,const char* label) {
    if(param<0)throw std::runtime_error(std::string("RS5K parameter unavailable: ")+label);
    double lo=0,hi=1;
    const double low=shown(t,fx,param,0),high=shown(t,fx,param,1);
    if(high<=low)throw std::runtime_error(std::string("Unexpected RS5K range for ")+label);
    value=std::clamp(value,low,high);
    for(int i=0;i<48;++i){const double m=(lo+hi)/2;(shown(t,fx,param,m)<value?lo:hi)=m;}
    setNorm(t,fx,param,hi,label);
}
}
namespace {
// One RS5K at fx index fx on track, playing region r of plan.
void configureSampler(MediaTrack* track,int fx,const Region& r,const Plan& plan) {
    TrackFX_Show(track,fx,2); // Hide the floating FX window.
    if(!TrackFX_SetNamedConfigParm(track,fx,"FILE0",r.path.c_str())||
       !TrackFX_SetNamedConfigParm(track,fx,"DONE",""))throw std::runtime_error("RS5K failed to load sample");
    // Freely configurable shifted mode (0); explicit pitch at both ends.
    if(!TrackFX_SetNamedConfigParm(track,fx,"MODE","0"))throw std::runtime_error("Cannot configure RS5K mode");
    auto noteStart=parameter(track,fx,{"noterangestart","notestart"});
    auto noteEnd=parameter(track,fx,{"noterangeend","noteend"});
    setNorm(track,fx,noteStart,r.low/127.0,"note range start");
    setNorm(track,fx,noteEnd,r.high/127.0,"note range end");
    pitch(track,fx,parameter(track,fx,{"pitchforstartnote","pitchforstart","pitchstart","pitchatstart","pitchstartsemitones","pitchrangestart"}),plan.kit?0:r.low-r.root,"pitch at start");
    // MODE 0 interpolates over the inclusive note count. Its pitch
    // endpoint is reached one note past the last playable note.
    pitch(track,fx,parameter(track,fx,{"pitchforendnote","pitchforend","pitchend","pitchatend","pitchendsemitones","pitchrangeend"}),plan.kit?0:r.high-r.root+1,"pitch at end");
    int minV=parameter(track,fx,{"minimumvelocity","velocityminimum","minvelocity","velocitymin","velocityrangestart"});
    int maxV=parameter(track,fx,{"maximumvelocity","velocitymaximum","maxvelocity","velocitymax","velocityrangeend"});
    setNorm(track,fx,minV,r.lowVelocity/127.0,"minimum velocity");
    setNorm(track,fx,maxV,r.highVelocity/127.0,"maximum velocity");
    int consume=parameter(track,fx,{"filterplayednotes","removeplayednotesfromfxchainmidistream","removeplayednotes","removemidi","removemidionplayednotes"});
    setNorm(track,fx,consume,0,"MIDI consumption");
    int obey=parameter(track,fx,{"obeynoteoffs","obeynoteoff"});
    // A pad in a choke group stops on the note-off the choke sends (its own note-offs are held back).
    setNorm(track,fx,obey,plan.kit&&!plan.gate&&r.choke==0?0:1,"obey note offs");
    // A slice plays only its part of the file: RS5K's offsets are fractions of the sample's length.
    if(r.start>0||r.end<1) {
        setNorm(track,fx,parameter(track,fx,{"samplestartoffset"}),r.start,"sample start offset");
        setNorm(track,fx,parameter(track,fx,{"sampleendoffset"}),r.end,"sample end offset");
    }
    // A slice's fades. RS5K's attack and release are in ms.
    if(r.attack>=0)displayed(track,fx,parameter(track,fx,{"attack"}),r.attack*1000,"attack");
    if(r.release>=0)displayed(track,fx,parameter(track,fx,{"release"}),r.release*1000,"release");
    if(std::abs(r.tune)>1e-4)displayed(track,fx,parameter(track,fx,{"pitchadjust"}),r.tune,"pitch adjust");
    if(std::abs(r.gain)>1e-3)displayed(track,fx,parameter(track,fx,{"volume","gain"}),r.gain,"volume");
    // A tightened hit: decay in ms to a sustain level in dB.
    if(r.decay>=0) {
        displayed(track,fx,parameter(track,fx,{"decay"}),r.decay*1000,"decay");
        displayed(track,fx,parameter(track,fx,{"sustain"}),r.sustain,"sustain");
    }
    std::string fxName=r.label.empty()?std::filesystem::path(r.path).stem().string():r.label;
    TrackFX_SetNamedConfigParm(track,fx,"renamed_name",fxName.c_str());
}
int addSampler(MediaTrack* track) {
    int fx=TrackFX_AddByName(track,"ReaSamplOmatic5000",false,-1);
    if(fx<0)throw std::runtime_error("Cannot create ReaSamplOmatic5000");
    return fx;
}
void armForMidi(MediaTrack* track) {
    constexpr int allMidiInputs = 4096 | (63 << 5); // Channel bits are zero for all channels.
    if(!SetMediaTrackInfo_Value(track,"I_RECINPUT",allMidiInputs)||
       !SetMediaTrackInfo_Value(track,"I_RECMON",1)||
       !SetMediaTrackInfo_Value(track,"I_RECARM",1))
        throw std::runtime_error("Cannot configure the instrument track's MIDI input");
}
// The plan's pattern as a MIDI item at the edit cursor: in beats when it has them, so it follows
// the project tempo, otherwise in seconds.
void addPattern(MediaTrack* track,const Plan& plan) {
    if(plan.pattern.empty())return;
    const double start=GetCursorPosition(),startQN=TimeMap2_timeToQN(nullptr,start);
    bool inQN=plan.patternInBeats;
    MediaItem* item=inQN?CreateNewMIDIItemInProj(track,startQN,startQN+plan.patternLength,&inQN)
                        :CreateNewMIDIItemInProj(track,start,start+plan.patternLength,nullptr);
    MediaItem_Take* take=item?GetActiveTake(item):nullptr;
    if(!take)throw std::runtime_error("Cannot create the pattern's MIDI item");
    auto ppq=[&](double at){return plan.patternInBeats?MIDI_GetPPQPosFromProjQN(take,startQN+at):MIDI_GetPPQPosFromProjTime(take,start+at);};
    for(auto& n:plan.pattern) {
        bool noSort=true;
        const double from=ppq(n.at),to=(std::max)(ppq(n.at+n.length),from+1);
        if(!MIDI_InsertNote(take,false,false,from,to,0,n.note,std::clamp(n.velocity,1,127),&noSort))throw std::runtime_error("Cannot write the pattern's notes");
    }
    MIDI_Sort(take);
    std::string name=plan.name+" pattern";
    GetSetMediaItemTakeInfo_String(take,"P_NAME",name.data(),true);
}
// Choke groups as a JSFX ahead of the samplers: a note-on in a group sends note-offs to the others
// in it, and holds back the group's own note-offs so its pads play to their end unless choked.
// Slot i is slider 2i+1 (a note, -1 for none) and 2i+2 (its group, 0 for none).
constexpr int chokeSlots=32;
const char* chokeName="JS:SampleLib/choke";
void ensureChokeEffect() {
    const auto path=std::filesystem::path(GetResourcePath())/"Effects"/"SampleLib"/"choke";
    std::string code=chokeEffect(chokeSlots);
    std::error_code ec;
    if(std::filesystem::is_regular_file(path,ec)) {
        std::ifstream in(path,std::ios::binary);
        std::string existing((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>());
        if(existing==code)return;
    }
    std::filesystem::create_directories(path.parent_path(),ec);
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    out<<code;
    if(!out)throw std::runtime_error("Cannot write the choke effect to REAPER's Effects folder");
}
// The choke effect at the start of a track's chain, set to the plan's groups; none without groups.
void addChokes(MediaTrack* track,const Plan& plan) {
    const auto groups=chokeGroups(plan);
    if(groups.empty())return;
    if((int)groups.size()>chokeSlots)throw std::runtime_error("Too many pads in choke groups");
    ensureChokeEffect();
    const int fx=TrackFX_AddByName(track,chokeName,false,-1000);  // first in the chain
    if(fx<0)throw std::runtime_error("REAPER could not load the choke effect");
    TrackFX_Show(track,fx,2);
    int slot=0;
    for(auto& [note,group]:groups) {
        if(!TrackFX_SetParam(track,fx,2*slot,note)||!TrackFX_SetParam(track,fx,2*slot+1,group))
            throw std::runtime_error("Cannot set the choke groups");
        ++slot;
    }
}
MediaTrack* newTrack(const std::string& name) {
    int idx=CountTracks(nullptr);
    InsertTrackAtIndex(idx,true);
    auto* track=GetTrack(nullptr,idx);
    if(!track)throw std::runtime_error("Cannot create track");
    std::string label=name;
    GetSetMediaTrackInfo_String(track,"P_NAME",label.data(),true);
    return track;
}
void selectOnly(MediaTrack* track) {
    for(int i=0;i<CountTracks(nullptr);++i)SetTrackSelected(GetTrack(nullptr,i),false);
    SetTrackSelected(track,true);
}
// Builds inside one undo block; on failure removes every track it made.
template<class F> bool transaction(const char* label,std::string& error,std::vector<MediaTrack*>& made,F&& build) {
    bool undo=false;
    try {
        Undo_BeginBlock2(nullptr);undo=true;
        build();
        TrackList_AdjustWindows(false);UpdateArrange();Undo_EndBlock2(nullptr,label,-1);return true;
    } catch(const std::exception& e) {
        error=e.what();
        for(auto it=made.rbegin();it!=made.rend();++it)DeleteTrack(*it);
        if(undo)Undo_EndBlock2(nullptr,"SampleLib: failed instrument (rolled back)",-1);
        TrackList_AdjustWindows(false);UpdateArrange();return false;
    }
}
}
bool Host::createInstrument(const Plan& plan,std::string& error) {
    std::vector<MediaTrack*> made;
    return transaction(plan.kit?"SampleLib: create kit track":"SampleLib: create instrument",error,made,[&] {
        validatePlan(plan);
        auto* track=newTrack(plan.name.empty()?"SampleLib instrument":plan.name);made.push_back(track);
        addChokes(track,plan);
        // Several samplers sit in one container so the chain reads as one instrument (REAPER 7+).
        int container=plan.regions.size()>1?TrackFX_AddByName(track,"Container",false,-1):-1;
        if(container>=0) {
            TrackFX_Show(track,container,2);
            TrackFX_SetNamedConfigParm(track,container,"renamed_name",(plan.name.empty()?std::string("Instrument"):plan.name).c_str());
        }
        int inside=0;
        for(auto& r:plan.regions) {
            int fx=addSampler(track);
            configureSampler(track,fx,r,plan);
            if(container<0)continue;
            // Move to the end of the container: 1-based item times (top-level count + 1) plus 1-based container.
            const int top=TrackFX_GetCount(track);
            TrackFX_CopyToTrack(track,fx,track,0x2000000+(inside+1)*(top+1)+(container+1),true);
            char count[32]{};
            if(!TrackFX_GetNamedConfigParm(track,container,"container_count",count,sizeof count)||std::atoi(count)!=inside+1)
                throw std::runtime_error("Cannot place the sampler in its FX container");
            ++inside;
        }
        TrackFX_Show(track,0,0); // Hide the new track's FX chain window.
        armForMidi(track);
        addPattern(track,plan);
        selectOnly(track);
    });
}
bool Host::createKitTracks(const Plan& plan,std::string& error) {
    std::vector<MediaTrack*> made;
    return transaction("SampleLib: create kit tracks",error,made,[&] {
        validatePlan(plan);
        const std::string name=plan.name.empty()?"SampleLib kit":plan.name;
        // Folder bus, a MIDI track that plays the kit, then one track per pad.
        auto* folder=newTrack(name);made.push_back(folder);
        SetMediaTrackInfo_Value(folder,"I_FOLDERDEPTH",1);
        auto* midi=newTrack(name+" MIDI");made.push_back(midi);
        armForMidi(midi);
        addChokes(midi,plan);
        MediaTrack* last=midi;
        for(auto& r:plan.regions) {
            auto* pad=newTrack(r.label.empty()?std::filesystem::path(r.path).stem().string():r.label);made.push_back(pad);
            configureSampler(pad,addSampler(pad),r,plan);
            TrackFX_Show(pad,0,0);
            const int send=CreateTrackSend(midi,pad);
            if(send<0)throw std::runtime_error("Cannot route MIDI to the pad tracks");
            SetTrackSendInfo_Value(midi,0,send,"I_SRCCHAN",-1); // MIDI only, no audio
            last=pad;
        }
        SetMediaTrackInfo_Value(last,"I_FOLDERDEPTH",-1);
        addPattern(midi,plan);
        selectOnly(midi);
    });
}
std::string Host::projectAudioFolder(std::string& error) {
    char project[4096]{};
    if(!EnumProjects(-1,project,sizeof project)||!project[0]){error="Save the project first, so its audio has a folder to go in";return "";}
    char media[4096]{};
    GetProjectPathEx(nullptr,media,sizeof media);
    if(!media[0]){error="REAPER gave no media folder for this project";return "";}
    return (std::filesystem::path(media)/"SampleLib").string();
}
namespace {
// Each FX on a track that holds sample files, inside containers too, by its TrackFX address.
template<class F> void eachFX(MediaTrack* track,F&& visit) {
    const int top=TrackFX_GetCount(track);
    // A container's items: address 0x2000000 + offset + (i+1)*stride, nesting as REAPER documents.
    std::function<void(int,int,int,int)> inside=[&](int address,int offset,int stride,int)->void {
        char text[32]{};
        if(!TrackFX_GetNamedConfigParm(track,address,"container_count",text,sizeof text))return;
        const int count=std::atoi(text);
        for(int i=0;i<count;++i) {
            const int child=0x2000000+offset+(i+1)*stride;
            visit(child);
            inside(child,offset+(i+1)*stride,stride*(count+1),0);
        }
    };
    for(int fx=0;fx<top;++fx){visit(fx);inside(fx,fx+1,top+1,0);}
}
std::vector<std::pair<int,std::string>> samplerFiles(MediaTrack* track,int fx) {
    std::vector<std::pair<int,std::string>> out;
    for(int i=0;i<128;++i) {
        char file[4096]{};
        const auto key="FILE"+std::to_string(i);
        if(!TrackFX_GetNamedConfigParm(track,fx,key.c_str(),file,sizeof file)||!file[0])break;
        out.emplace_back(i,file);
    }
    return out;
}
std::string sourceFile(PCM_source* source) {
    if(!source)return "";
    char type[64]{};GetMediaSourceType(source,type,sizeof type);
    // Sections, reversed and MIDI sources are left alone.
    const std::string t=type;
    if(t!="WAVE"&&t!="FLAC"&&t!="MP3"&&t!="VORBIS"&&t!="OPUS"&&t!="AIFF")return "";
    char file[4096]{};GetMediaSourceFileName(source,file,sizeof file);
    return file;
}
}
std::vector<std::string> Host::projectAudio() {
    std::vector<std::string> out;
    auto add=[&](const std::string& f){if(!f.empty()&&std::find(out.begin(),out.end(),f)==out.end())out.push_back(f);};
    for(int t=0;t<CountTracks(nullptr);++t) {
        auto* track=GetTrack(nullptr,t);
        eachFX(track,[&](int fx){for(auto& [i,f]:samplerFiles(track,fx))add(f);});
    }
    for(int i=0;i<CountMediaItems(nullptr);++i) {
        auto* item=GetMediaItem(nullptr,i);
        for(int k=0;k<CountTakes(item);++k)if(auto* take=GetTake(item,k))add(sourceFile(GetMediaItemTake_Source(take)));
    }
    return out;
}
int Host::relinkProject(const std::map<std::string,std::string>& copies,std::string& error) {
    int changed=0;
    Undo_BeginBlock2(nullptr);
    try {
        for(int t=0;t<CountTracks(nullptr);++t) {
            auto* track=GetTrack(nullptr,t);
            eachFX(track,[&](int fx) {
                auto files=samplerFiles(track,fx);
                bool any=false;
                for(auto& [i,f]:files)any|=copies.contains(f)&&copies.at(f)!=f;
                if(!any)return;
                // Loading a file can reset a sampler's settings: keep every parameter as it was.
                std::vector<double> kept((size_t)(std::max)(0,TrackFX_GetNumParams(track,fx)));
                for(size_t p=0;p<kept.size();++p)kept[p]=TrackFX_GetParamNormalized(track,fx,(int)p);
                for(auto& [i,f]:files) {
                    auto it=copies.find(f);
                    if(it==copies.end()||it->second==f)continue;
                    const auto key="FILE"+std::to_string(i);
                    if(!TrackFX_SetNamedConfigParm(track,fx,key.c_str(),it->second.c_str()))throw std::runtime_error("A sampler would not take its copied file");
                }
                TrackFX_SetNamedConfigParm(track,fx,"DONE","");
                for(size_t p=0;p<kept.size();++p)TrackFX_SetParamNormalized(track,fx,(int)p,kept[p]);
                ++changed;
            });
        }
        for(int i=0;i<CountMediaItems(nullptr);++i) {
            auto* item=GetMediaItem(nullptr,i);
            for(int k=0;k<CountTakes(item);++k) {
                auto* take=GetTake(item,k);
                auto* old=take?GetMediaItemTake_Source(take):nullptr;
                auto it=copies.find(sourceFile(old));
                if(it==copies.end()||it->second==it->first)continue;
                auto* fresh=PCM_Source_CreateFromFile(it->second.c_str());
                if(!fresh)throw std::runtime_error("REAPER could not open a copied file");
                SetMediaItemTake_Source(take,fresh);
                PCM_Source_Destroy(old);
                ++changed;
            }
        }
    } catch(const std::exception& e) {
        error=e.what();
        Undo_EndBlock2(nullptr,"SampleLib: use copied audio (incomplete)",-1);
        UpdateArrange();
        return -1;
    }
    Undo_EndBlock2(nullptr,"SampleLib: use copied audio",-1);
    UpdateArrange();
    return changed;
}
std::string Host::dataFolder() {
    const auto folder=std::filesystem::path(GetResourcePath())/"Data"/"SampleLib";
    std::error_code ec;
    std::filesystem::create_directories(folder,ec);
    return folder.string();
}
std::string Host::setting(const char* key) const {const char* v=GetExtState("SampleLibExtension",key);return v?v:"";}
void Host::setting(const char* key,const std::string& v){SetExtState("SampleLibExtension",key,v.c_str(),true);}
}
