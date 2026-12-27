#include <map>
// Stand-in for the REAPER Host so the Browser UI can be iterated on without
// restarting REAPER. Preview plays through JUCE; track mutations are logged.
#include "Host.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <filesystem>
#include <iostream>

namespace sl {
struct Host::Impl {
    juce::AudioDeviceManager devices;
    juce::AudioFormatManager formats;
    juce::AudioSourcePlayer player;
    juce::AudioTransportSource transport;
    std::unique_ptr<juce::AudioFormatReaderSource> source;
    std::unique_ptr<juce::PropertiesFile> settings;
    double end=-1;
    Impl() {
        formats.registerBasicFormats();
        devices.initialiseWithDefaultDevices(0,2);
        player.setSource(&transport);
        devices.addAudioCallback(&player);
        juce::PropertiesFile::Options o;
        o.applicationName="SampleLibPreview";o.folderName="SampleLibPreview";
        o.filenameSuffix=".settings";o.osxLibrarySubFolder="Application Support";
        settings=std::make_unique<juce::PropertiesFile>(o);
    }
    ~Impl() { transport.setSource(nullptr);player.setSource(nullptr);devices.removeAudioCallback(&player); }
    // Seed unset keys from REAPER's own ExtState so the preview uses the same CLI path.
    std::string reaperSetting(const char* key) const {
        auto ini=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("Application Support/REAPER/reaper-extstate.ini");
        bool inSection=false;
        juce::StringArray lines;lines.addLines(ini.loadFileAsString());
        for(auto& line:lines){
            if(line.startsWith("["))inSection=line.trim()=="[SampleLibExtension]";
            else if(inSection&&line.upToFirstOccurrenceOf("=",false,false)==key)
                return line.fromFirstOccurrenceOf("=",false,false).toStdString();
        }
        return {};
    }
};
Host::Host():impl(std::make_unique<Impl>()) {}
Host::~Host(){stop();}
void Host::stop(){impl->transport.stop();impl->transport.setSource(nullptr);impl->source.reset();}
bool Host::preview(const std::string& file,double volume,bool loop,std::string& error,double start,double end,double,double){
    stop();
    impl->end=end>start?end:-1;
    std::error_code ec;
    if(file.empty()||!std::filesystem::is_regular_file(file,ec)){error="Sample is not available locally";return false;}
    auto* reader=impl->formats.createReaderFor(juce::File(juce::String::fromUTF8(file.c_str())));
    if(!reader){error="Could not decode the sample";return false;}
    const double rate=reader->sampleRate;
    impl->source=std::make_unique<juce::AudioFormatReaderSource>(reader,true);
    impl->source->setLooping(loop&&impl->end<0);
    impl->transport.setSource(impl->source.get(),0,nullptr,rate);
    impl->transport.setGain((float)volume);
    impl->transport.setPosition(std::max(0.0,start));
    impl->transport.start();
    return true;
}
double Host::previewPosition(){
    if(!impl->source||!impl->transport.isPlaying())return -1;
    const double length=impl->transport.getLengthInSeconds();
    const double position=impl->transport.getCurrentPosition();
    if(impl->end>0&&position>=impl->end){stop();return -1;}
    return length>0?std::fmod(position,length):-1;
}
void Host::setPreviewVolume(double v){impl->transport.setGain((float)v);}
bool Host::insertAudio(const std::string& file,std::string&){
    std::cerr<<"[preview] insert audio: "<<file<<"\n";return true;
}
bool Host::createKitTracks(const Plan& plan,std::string& error){
    std::cerr<<"[preview] kit as separate tracks\n";return createInstrument(plan,error);
}
bool Host::createInstrument(const Plan& plan,std::string& error){
    try{validatePlan(plan);}catch(const std::exception& e){error=e.what();return false;}
    std::cerr<<"[preview] create instrument '"<<plan.name<<"' ("<<plan.regions.size()<<" regions, kit="<<plan.kit<<")\n";
    for(auto& r:plan.regions)std::cerr<<"  "<<r.low<<"-"<<r.high<<" root "<<r.root<<" vel "<<r.lowVelocity<<"-"<<r.highVelocity<<" "<<r.path<<" ["<<r.start<<"-"<<r.end<<"]\n";
    if(!plan.pattern.empty())std::cerr<<"  pattern: "<<plan.pattern.size()<<" notes over "<<plan.patternLength<<(plan.patternInBeats?" beats\n":" s\n");
    return true;
}
// The preview app stands in for a saved project in a temporary folder.
std::string Host::projectAudioFolder(std::string&){
    return (std::filesystem::temp_directory_path()/"SampleLib preview project"/"SampleLib").string();
}
std::vector<std::string> Host::projectAudio(){return {};}
std::string Host::dataFolder(){
    auto folder=std::filesystem::temp_directory_path()/"SampleLib preview data";
    std::error_code ec;std::filesystem::create_directories(folder,ec);
    return folder.string();
}
int Host::relinkProject(const std::map<std::string,std::string>& copies,std::string&){
    for(auto& [from,to]:copies)std::cerr<<"[preview] relink "<<from<<" -> "<<to<<"\n";
    return (int)copies.size();
}
std::string Host::setting(const char* key) const {
    if(impl->settings->containsKey(key))return impl->settings->getValue(key).toStdString();
    return impl->reaperSetting(key);
}
void Host::setting(const char* key,const std::string& v){impl->settings->setValue(key,juce::String::fromUTF8(v.c_str()));impl->settings->saveIfNeeded();}
}
