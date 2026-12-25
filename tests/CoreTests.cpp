#include "Core.h"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <unistd.h>
using namespace sl;
static void check(bool v,const char* message){if(!v)throw std::runtime_error(message);}
template<class F> void rejects(F&& f){bool rejected=false;try{f();}catch(...){rejected=true;}check(rejected,"Expected rejection");}
int main(){
    try{
        auto file=std::filesystem::temp_directory_path()/("sl-test-"+std::to_string(getpid())+".wav");
        {std::ofstream f(file);f<<"synthetic fixture";}
        nlohmann::json item={{"id","one"},{"name","Flute"},{"library","test"},{"relative","Flute C4.wav"},{"resolved",file.string()},{"type","oneshot"},{"note",60},{"bpm",nullptr},{"audio",{{"duration",1.2},{"rate",44100},{"bits",24},{"channels",2}}}};
        auto offline=item;offline["id"]="two";offline["resolved"]=nullptr;offline["note"]=nullptr;
        auto rows=parseSamples(nlohmann::json::array({item,offline}).dump());
        check(rows.size()==2&&rows[0].note==60&&rows[1].file.empty()&&!rows[1].note,"JSON sample/availability");
        check(rows[0].duration==1.2&&rows[0].rate==44100&&rows[0].bits==24&&rows[0].channels==2,"audio format");
        auto candidates=parseCandidates(nlohmann::json::array({{{"id","c1"},{"name","Flute"},{"samples",nlohmann::json::array({item,offline})},{"patches",nlohmann::json::array()}}}).dump());
        check(candidates[0].available==1,"candidate availability");
        auto map=makeSingle(rows[0],true);check(map.regions[0].low==36&&map.regions[0].high==84&&!map.kit,"pitched");
        auto kit=makeKit({{36,rows[0]},{40,rows[0]}},"kit");check(kit.regions[1].root==40&&kit.kit,"kit");
        Sample drum;
        drum.name="909_OpenHiHat_03";drum.instrument="hihat";
        check(gmDrumNote(drum)==46,"open hi-hat takes precedence over general hi-hat");
        drum.name="909_Kick01";drum.instrument.clear();
        check(gmDrumNote(drum)==36,"kick filename maps to the GM bass drum");
        drum.name="02 ATH Loose";drum.instrument="hat";
        check(gmDrumNote(drum)==42,"SampleLib's canonical hat maps to the closed hi-hat");
        drum.name="Noisy Atmosphere";drum.instrument.clear();
        check(!gmDrumNote(drum),"leave unrecognized samples unplaced");
        check(std::string(gmDrumName(81))=="Open Triangle","upper GM note name");
        rejects([&]{makeKit({{36,rows[0]},{36,rows[0]}},"kit");});
        rejects([&]{makeSingle(rows[1],true);});
        auto raw=nlohmann::json{{"regions",nlohmann::json::array({{{"path",file.string()},{"root",60},{"low",50},{"high",70},{"lowVelocity",1},{"highVelocity",127},{"sequence",nullptr},{"loopStart",nullptr}}})}};
        check(parsePlan(raw.dump(),"Native",false).regions.size()==1,"dry-run mapping");
        // Round robins keep the first variation; layered patches may overlap.
        auto second=raw["regions"][0];second["sequence"]=2;
        raw["regions"][0]["sequence"]=1;raw["regions"].push_back(second);
        auto rr=parsePlan(raw.dump(),"RR",false);
        check(rr.regions.size()==1&&rr.notes.size()==1,"round robins reduced to the first variation");
        raw["regions"][0]["sequence"]=nullptr;second["sequence"]=nullptr;raw["regions"][1]=second;
        rejects([&]{parsePlan(raw.dump(),"overlap",false);});
        raw["layers"]=true;raw["notes"]={"Not carried over: amp envelope"};
        auto layered=parsePlan(raw.dump(),"layers",false);
        check(layered.layers&&layered.regions.size()==2&&layered.notes.front()=="Not carried over: amp envelope","layered patch");
        raw.erase("layers");raw["regions"].erase(1);
        auto chosen=makeSingle(rows[1].file.empty()?rows[0]:rows[1],false,48);
        check(chosen.regions[0].root==48&&chosen.regions[0].low==24&&!chosen.kit,"chosen root plays chromatically");
        Sample lead=rows[0];lead.instrument="synth";check(tonal(lead),"synth is tonal");
        lead.instrument="snare";check(!tonal(lead),"snare is not tonal");
        lead.instrument="synth";lead.type="loop";check(!tonal(lead),"loops are not played chromatically");
        auto pool=parsePool(nlohmann::json{{"scope","Pack"},{"key","A minor"},{"low",119.5},{"high",120.5},{"roles",{{"bass",nlohmann::json::array({item})}}}}.dump());
        check(pool.scope=="Pack"&&pool.key=="A minor"&&pool.low==119.5&&pool.roles["bass"].size()==1,"suggestion pool");
        auto jam=makeKit({{48,rows[0]}},"jam",true);check(jam.kit&&jam.gate,"jam gates loops");
        auto candidatesWithNotes=parseCandidates(nlohmann::json::array({{{"id","p"},{"name","Pads"},{"layout","pads"},{"notes",{"x"}},{"samples",nlohmann::json::array({item})},{"patches",nlohmann::json::array({item})}}}).dump());
        check(candidatesWithNotes[0].layout=="pads"&&candidatesWithNotes[0].notes.size()==1,"candidate layout and notes");
        raw["regions"][0]["sequence"]=nullptr;raw["regions"][0]["loopStart"]=1;rejects([&]{parsePlan(raw.dump(),"loop",false);});
        std::atomic_bool cancel{false};
        auto proc=runProcess({"/bin/sh","-c","printf '%s' \"$1\"; printf diagnostic >&2","script","a ; \"quote\""},cancel);
        check(proc.exitCode==0&&proc.output=="a ; \"quote\""&&proc.error=="diagnostic","argument safety and separate streams");
        check(runProcess({"/bin/sh","-c","exit 7"},cancel).exitCode==7,"exit code");
        check(runProcess({"/definitely/missing"},cancel).exitCode==-1,"missing executable");
        check(runProcess({"/bin/sleep","3"},cancel,std::chrono::milliseconds(70)).exitCode==-1,"timeout");
        cancel=true;check(runProcess({"/bin/echo","x"},cancel).exitCode==-1,"cancelled");
        auto argv=command({"/path with spaces/samplib","/catalogue path"},{"search","--","flute type:oneshot"});
        check(argv.size()==7&&argv[0]=="/path with spaces/samplib"&&argv.back()=="flute type:oneshot","command arguments");
        auto home=file.parent_path()/("sl home "+std::to_string(getpid()));
        std::filesystem::create_directories(home/"bin");
        check(setenv("HOME",home.c_str(),1)==0&&setenv("PATH","/usr/bin:/bin",1)==0,"simulate GUI environment");
        check(command({},{}).front()=="samplib","fall back to host PATH");
        auto installed=home/"bin"/"samplib";
        std::filesystem::create_symlink("/bin/echo",installed);
        check(command({"~/bin/samplib",{}},{}).front()==installed.string(),"expand executable tilde");
        cancel=false;
        auto local=runProcess(command({},{"search"}),cancel);
        check(local.exitCode==0&&local.output=="--json search\n","launch from home bin outside host PATH");
        {
            auto tree=parseFolders(R"([
              {"library":"l","path":"Pack (59e6c96fbcc6)/WAV/Drums/Kit 1","name":"Kit 1","hits":8,"local":8,"complete":true},
              {"library":"l","path":"Pack (59e6c96fbcc6)/WAV/Drums/Kicks","name":"Kicks","hits":20,"local":0,"complete":false},
              {"library":"l","path":"Other/Hits","name":"Hits","hits":5,"local":5,"complete":false}])");
            check(tree.size()==6,"folder tree rows");
            check(tree[0].name=="Other"&&tree[0].depth==0&&tree[0].branch&&tree[1].name=="Hits"&&tree[1].depth==1,"folder tree order");
            check(tree[2].name=="Pack"&&tree[2].hits==28&&tree[2].local==8&&tree[2].path=="Pack (59e6c96fbcc6)","pack root strips hash and sums hits");
            check(tree[3].name=="WAV \xe2\x80\xba Drums"&&tree[3].depth==1,"single-child folders join");
            check(tree[4].name=="Kicks"&&tree[4].depth==2&&!tree[4].complete,"leaf depth");
            check(tree[5].name=="Kit 1"&&tree[5].complete&&!tree[5].branch&&tree[5].path=="Pack (59e6c96fbcc6)/WAV/Drums/Kit 1","complete kit row");
        }
        {
            auto facets=parseFacets(R"({"sound":[{"label":"kick","token":"sound:kick","count":9},{"label":"hat","token":"sound:hat","count":4}],
              "key":[{"label":"A minor","token":"key:\"A minor\"","count":3},{"label":"F minor","token":"key:\"F minor\"","count":2}],
              "bpm":[{"label":"120","token":"bpm:119.5..120.5","count":7}],"pack":[{"label":"Skankin Breaks","token":"pack:\"Skankin Breaks\"","count":1}]})");
            check(facets.size()==6&&facets[0].group=="sound","parse facets");
            check(matchFacets(facets,"").size()==6,"@ alone lists all");
            auto kick=matchFacets(facets,"kic");
            check(kick.size()==1&&kick[0].token=="sound:kick","match facet prefix");
            auto bpm=matchFacets(facets,"bpm");
            check(bpm.size()==1&&bpm[0].group=="bpm","group name lists its values");
            auto minor=matchFacets(facets,"minor");
            check(minor.size()==2,"word inside label");
            check(matchFacets(facets,"key:f").size()==1,"group-qualified filter");
            check(matchFacets(facets,"break").size()==1,"pack words");
        }
        {
            check(jamRole("kick")=="drums"&&jamRole("violin")=="music"&&jamRole("percussion")=="percussion","jam roles");
            check(keysFit("A minor","C major")&&keysFit("C major","A minor")&&keysFit("F# minor","F#m")&&!keysFit("A minor","A major"),"relative keys");
            check(keysFit("Eb major","D# major")&&!keysFit("","C major"),"enharmonic and missing keys");
            auto t=parseTempo("120");check(t&&t->first==119.5&&t->second==120.5,"single tempo");
            t=parseTempo("138 - 120");check(t&&t->first==119.5&&t->second==138.5,"tempo range");
            check(parseTempo("120..124")&&!parseTempo("")&&!parseTempo("fast"),"range forms");
            Sample violin;violin.instrument="violin";violin.bpm=120;violin.key="C minor";
            check(jamMisfit(violin,119.5,120.5,"Eb major").empty(),"fits relative key");
            check(jamMisfit(violin,119.5,120.5,"G major")=="C minor","off key names the key");
            violin.bpm=98;check(jamMisfit(violin,119.5,120.5,"")=="98 BPM","off tempo");
            Sample drums;drums.instrument="drum";drums.bpm=120;
            check(jamMisfit(drums,119.5,120.5,"G major").empty(),"drums have no key");
            violin.key.clear();violin.bpm=120;check(jamMisfit(violin,119.5,120.5,"G major")=="no key","keyless tonal");
        }
        std::filesystem::remove_all(home);
        std::filesystem::remove(file);
        std::cout<<"All core tests passed\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
