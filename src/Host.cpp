#include "Host.h"
#include "ReaperApi.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <vector>
#include <cstdlib>

namespace sl {
struct Host::Impl {
    preview_register_t preview{};
    bool active=false;
    Impl() { pthread_mutex_init(&preview.mutex,nullptr); }
    ~Impl() { pthread_mutex_destroy(&preview.mutex); }
};
Host::Host():impl(std::make_unique<Impl>()) {}
Host::~Host(){stop();}
void Host::stop() {
    if(impl->active){StopPreview(&impl->preview);impl->active=false;}
    delete impl->preview.src;impl->preview.src=nullptr;
}
bool Host::preview(const std::string& file,double volume,bool loop,std::string& error) {
    stop();
    std::error_code ec;
    if(file.empty()||!std::filesystem::is_regular_file(file,ec)){error="Sample is not available locally";return false;}
    auto& p=impl->preview;
    p.src=PCM_Source_CreateFromFile(file.c_str()); if(!p.src){error="REAPER could not decode the sample";return false;}
    p.curpos=0;p.loop=loop;p.volume=std::clamp(volume,0.,1.);p.m_out_chan=0;p.preview_track=nullptr;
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
    setNorm(track,fx,obey,plan.kit&&!plan.gate?0:1,"obey note offs");
    std::string fxName=std::filesystem::path(r.path).stem().string();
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
        MediaTrack* last=midi;
        for(auto& r:plan.regions) {
            auto* pad=newTrack(std::filesystem::path(r.path).stem().string());made.push_back(pad);
            configureSampler(pad,addSampler(pad),r,plan);
            TrackFX_Show(pad,0,0);
            const int send=CreateTrackSend(midi,pad);
            if(send<0)throw std::runtime_error("Cannot route MIDI to the pad tracks");
            SetTrackSendInfo_Value(midi,0,send,"I_SRCCHAN",-1); // MIDI only, no audio
            last=pad;
        }
        SetMediaTrackInfo_Value(last,"I_FOLDERDEPTH",-1);
        selectOnly(midi);
    });
}
std::string Host::setting(const char* key) const {const char* v=GetExtState("SampleLibExtension",key);return v?v:"";}
void Host::setting(const char* key,const std::string& v){SetExtState("SampleLibExtension",key,v.c_str(),true);}
}
