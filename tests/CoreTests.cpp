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
        // Map: a seed and its neighbours; a drawn line picks the sounds near it, in its order.
        {
            auto map=parseMap(R"({"seed":{"sample":{"id":"s","name":"Seed"},"x":0,"y":0},
                "points":[{"sample":{"id":"a","name":"A"},"x":0.5,"y":0.1,"similarity":0.9},{"sample":{"id":"b","name":"B"},"x":-2,"y":0.5,"similarity":0.4}]})");
            check(map.seed.sample.id=="s"&&map.points.size()==2&&map.points[0].similarity==.9&&map.points[1].x==-1,"map, kept within -1..1");
            bool threw=false;try{parseMap(R"({"points":[]})");}catch(const std::exception&){threw=true;}
            check(threw,"a map needs its seed");
            std::vector<std::pair<double,double>> points{{0,0},{10,1},{5,-1},{5,20},{10,10}};
            std::vector<std::pair<double,double>> line{{10,0},{0,0}};
            check(alongPath(points,line,2,16)==std::vector<int>{1,2,0},"in the order the line reaches them");
            check(alongPath(points,line,2,2)==std::vector<int>{1,0},"spread along it when there are more");
            check(alongPath(points,{{4,-5}},2,16).empty()&&alongPath(points,{},2,16).empty(),"nothing near, or no line");
            check(alongPath(points,{{10,10}},.5,16)==std::vector<int>{4},"a click-sized line");
        }
        // Copies: a plan follows its files to their copies, and a missing one stops it.
        {
            auto copies=parseCopies(R"([{"source":"/a/k.wav","copy":"/p/SampleLib/k.wav","status":"copied","id":"x"},
                                        {"source":"/a/h.wav","copy":"/p/SampleLib/h.wav","status":"existing"},
                                        {"source":"/a/gone.wav","copy":null,"status":"missing"}])");
            check(copies.size()==3&&copies[1].status=="existing"&&copies[2].copy.empty(),"copy reply");
            Plan plan;plan.regions={Region{"/a/k.wav"},Region{"/a/h.wav"},Region{"/a/k.wav"}};
            check(planFiles(plan)==std::vector<std::string>{"/a/k.wav","/a/h.wav"},"each file once");
            relinkPlan(plan,copies);
            check(plan.regions[0].path=="/p/SampleLib/k.wav"&&plan.regions[2].path=="/p/SampleLib/k.wav"&&plan.regions[1].path=="/p/SampleLib/h.wav","relinked");
            Plan gone;gone.regions={Region{"/a/gone.wav"}};
            bool threw=false;try{relinkPlan(gone,copies);}catch(const std::exception&){threw=true;}
            check(threw&&gone.regions[0].path=="/a/gone.wav","a missing copy stops the plan");
            threw=false;try{parseCopies(R"([{"source":"/a","copy":null,"status":"copied"}])");}catch(const std::exception&){threw=true;}
            check(threw,"a copy with no path is rejected");
        }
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
        // Favourites and detected values.
        auto marked=item;marked["favourite"]=true;marked["detected"]={"bpm"};
        auto one=parseSample(marked.dump());
        check(one.favourite&&one.detectedBpm&&!one.detectedKey,"favourite and detected tempo");
        // Slices: pads play their part of the file; a pattern replays the loop in beats.
        auto sliced=nlohmann::json{{"id","loop"},{"name","Beat"},{"file",file.string()},{"duration",4.0},{"bpm",120},{"beats",8},
            {"mode","transients"},{"layout","kit"},{"truncated",false},{"slices",nlohmann::json::array({
                {{"index",0},{"start",0.0},{"end",0.5},{"beat",0.0},{"kind","kick"},{"note",36},{"plays",36},{"level",0}},
                {{"index",1},{"start",0.5},{"end",1.0},{"beat",1.0},{"kind","snare"},{"note",38},{"plays",38},{"level",-1}},
                {{"index",2},{"start",1.0},{"end",4.0},{"beat",2.0},{"kind","kick"},{"note",nullptr},{"plays",36},{"level",-2}}})}};
        auto slicing=parseSlicing(sliced.dump());
        check(slicing.slices.size()==3&&slicing.bpm==120&&!slicing.slices[2].note&&slicing.slices[2].plays==36,"parse slices");
        auto sliceKit=makeSliceKit(slicing,"Beat kit",true);
        check(sliceKit.regions.size()==2&&sliceKit.kit,"only slices on pads become regions");
        check(sliceKit.regions[1].start==0.125&&sliceKit.regions[1].end==0.25&&sliceKit.regions[1].low==38,"slice bounds as fractions of the file");
        check(sliceKit.patternInBeats&&sliceKit.patternLength==8&&sliceKit.pattern.size()==3,"pattern in beats");
        check(sliceKit.pattern[2].note==36&&sliceKit.pattern[2].at==2&&sliceKit.pattern[2].length==6,"a slice off the pads plays its kind's pad");
        check(makeSliceKit(slicing,"Beat kit",false).pattern.empty(),"pattern only on request");
        auto timed=sliced;timed["bpm"]=nullptr;timed["beats"]=nullptr;for(auto& x:timed["slices"])x["beat"]=nullptr;
        auto seconds=makeSliceKit(parseSlicing(timed.dump()),"Beat",true);
        check(!seconds.patternInBeats&&seconds.patternLength==4&&seconds.pattern[1].at==0.5,"pattern in seconds without a tempo");
        auto piece=sliceSample(rows[0],slicing,slicing.slices[1]);
        check(piece.sliceStart==0.5&&piece.sliceEnd==1.0&&piece.duration==4.0&&piece.instrument=="snare"&&piece.id!=rows[0].id,"slice as a sample");
        check(piece.name.rfind("2 Snare",0)==0&&sliceKit.regions[1].label.rfind("2 Snare",0)==0,"slices are named by number and kind");
        // Choosing the kit's slices by hand.
        {
            auto kit=slicing;  // pads: slice 0 on 36, slice 1 on 38; slice 2 plays 36
            assignSlice(kit,2,36);
            check(kit.slices[2].note==36&&!kit.slices[0].note&&kit.slices[0].plays==36,"a slice takes over a pad; the old one plays it");
            {auto regions=makeSliceKit(kit,"K",false).regions;
            check(std::any_of(regions.begin(),regions.end(),[](auto& r){return r.low==36&&r.start==0.25;}),"the pad plays the chosen slice");}
            assignSlice(kit,2,39);
            check(kit.slices[2].note==39&&kit.slices[0].note==36,"moving a pad's slice hands its pad to a slice that played it");
            assignSlice(kit,1,40);removePad(kit,40);
            check(!kit.slices[1].note&&kit.slices[1].plays==-1,"removing a pad leaves its slices out");
            playSliceWith(kit,1,36);
            check(kit.slices[1].plays==36,"a slice can play another pad");
            rejects([&]{playSliceWith(kit,1,50);});
            rejects([&]{playSliceWith(kit,0,-1);});
            playSliceWith(kit,1,-1);
            auto pattern=makeSliceKit(kit,"K",true).pattern;
            check(pattern.size()==2&&std::none_of(pattern.begin(),pattern.end(),[](auto& n){return n.note==40;}),"left-out slices are not in the pattern");
            check(slicesEdited(kit),"edits are noticed");
            // Sliced again with one cut moved: the slices that kept their start keep their pads.
            auto fresh=slicing;fresh.slices[1].start=0.51;
            carryEdits(fresh,kit);
            check(fresh.slices[2].note==39&&fresh.slices[0].note==36&&!fresh.slices[1].note&&fresh.slices[1].plays==-1,"edits survive slicing again");
            auto other=slicing;other.layout="order";carryEdits(other,kit);
            check(!slicesEdited(other),"edits stay with their layout");
            restoreSlice(kit,1);
            check(kit.slices[1].note==38,"put back SampleLib's choice");
            restoreSlices(kit);
            check(!slicesEdited(kit),"reset all");
        }
        // Stopping a slice short and its fades: kept within the slice, used by pads and previews,
        // and kept when the loop is sliced again.
        {
            auto shapedKit=slicing;
            check(!shaped(shapedKit.slices[1])&&shapedKit.slices[1].stop==1.0&&shapedKit.slices[1].attack==sliceAttack,"slices start unshaped");
            shapeSlice(shapedKit,1,0.8,0.01,0.05);
            check(shaped(shapedKit.slices[1])&&shapedKit.slices[1].stop==0.8&&shapedKit.slices[2].start==1.0,"stopping short leaves the next slice alone");
            shapeSlice(shapedKit,1,2.0,0.5,0.5);
            check(shapedKit.slices[1].stop==1.0&&shapedKit.slices[1].attack==0.5&&shapedKit.slices[1].fade==0.0,"stop and fades stay within the slice");
            shapeSlice(shapedKit,1,0.75,0.01,0.05);
            Sample loop;loop.file=file.string();loop.name="Beat";loop.id="loop";
            auto piece=sliceSample(loop,shapedKit,shapedKit.slices[1]);
            check(piece.sliceEnd==0.75&&piece.attack==0.01&&piece.fade==0.05,"a slice sample stops and fades as shaped");
            auto region=makeSliceKit(shapedKit,"K",false).regions[1];
            check(region.end==0.75/4&&region.attack==0.01&&region.release==0.05&&region.tune==0,"the sampler stops and fades as shaped");
            auto fresh=slicing;fresh.slices[2].start=1.2;
            carryShapes(fresh,shapedKit);
            check(fresh.slices[1].stop==0.75&&fresh.slices[1].fade==0.05,"shapes survive slicing again");
            auto shorter=slicing;shorter.slices[1].end=0.7;shorter.slices[2].start=0.7;
            carryShapes(shorter,shapedKit);
            check(shorter.slices[1].stop==0.7,"a stop past the new end moves to it");
        }
        // A tonal loop: notes with their pitch, on their own keys as an instrument.
        {
            auto melody=sliced;melody["layout"]="notes";melody["tonal"]=true;
            melody["slices"]=nlohmann::json::array({
                {{"index",0},{"start",0.0},{"end",0.5},{"beat",0.0},{"kind","note"},{"note",57},{"plays",57},{"level",0},{"hz",222.0},{"pitch",57}},
                {{"index",1},{"start",0.5},{"end",1.0},{"beat",1.0},{"kind","note"},{"note",64},{"plays",64},{"level",0},{"hz",329.63},{"pitch",64}},
                {{"index",2},{"start",1.0},{"end",2.0},{"beat",2.0},{"kind","other"},{"note",nullptr},{"plays",-1},{"level",0}},
                {{"index",3},{"start",2.0},{"end",4.0},{"beat",4.0},{"kind","note"},{"note",nullptr},{"plays",57},{"level",0},{"hz",220.0},{"pitch",57}}});
            auto notes=parseSlicing(melody.dump());
            check(notes.tonal&&notes.slices[0].pitch==57&&*notes.slices[0].hz==222.0&&!notes.slices[2].pitch,"parse pitches");
            check(sliceLabel(notes.slices[1])=="2 E4"&&sliceLabel(notes.slices[2])=="3 Other","notes are named by pitch");
            check(std::abs(sliceTune(notes.slices[0])+0.1566)<0.001&&sliceTune(notes.slices[2])==0,"tuned to the nearest note");
            auto plan=makeSliceKit(notes,"Melody",true);
            check(!plan.kit&&plan.regions.size()==2,"notes are an instrument");
            check(plan.regions[0].root==57&&plan.regions[0].low==33&&plan.regions[0].high==60
                  &&plan.regions[1].root==64&&plan.regions[1].low==61&&plan.regions[1].high==88,"keys split halfway between notes");
            check(plan.regions[0].tune==sliceTune(notes.slices[0]),"each note is tuned");
            check(plan.pattern.size()==3&&plan.pattern[2].note==57&&plan.pattern[2].length==4,"the melody's notes last as long as their slices");
            assignSlice(notes,1,62);
            check(makeSliceKit(notes,"M",false).regions[1].tune==0,"a note moved to another key plays as it is");
            auto single=makeSliceInstrument(notes,1,"One");
            check(single.regions.size()==1&&single.regions[0].root==64&&single.regions[0].low==40&&single.regions[0].high==88&&!single.kit,"one slice across the keys");
            check(makeSliceInstrument(notes,2,"Other").regions[0].root==60,"no clear pitch plays from C4");
            Sample loop;loop.file=file.string();loop.name="Melody";loop.id="loop";loop.instrument="bass";
            auto note=sliceSample(loop,notes,notes.slices[0]);
            check(note.instrument=="bass"&&note.note==57,"a note keeps its loop's sound and its pitch");
            // The tuning switch: off, every note keeps the loop's own tuning.
            auto untuned=parseSlicing(melody.dump());untuned.tuned=false;
            auto loose=makeSliceKit(untuned,"Loose",false);
            check(std::all_of(loose.regions.begin(),loose.regions.end(),[](auto& r){return r.tune==0;}),"untuned notes");
            check(makeSliceInstrument(untuned,0,"One").regions[0].tune==0,"an untuned single slice");
            // Slices chosen by hand: by pitch, a repeated note as layers; or one per key in order.
            {
                auto chosen=parseSlicing(melody.dump());
                chosen.slices[0].level=-6;chosen.slices[3].level=-20;
                auto byPitch=makeChosenInstrument(chosen,{3,1,0},true,"Chosen");
                check(!byPitch.kit&&byPitch.layers&&byPitch.regions.size()==3,"chosen by pitch: three regions, layered");
                check(byPitch.regions[0].root==57&&byPitch.regions[0].low==33&&byPitch.regions[0].high==60
                      &&byPitch.regions[0].start==2.0/4&&byPitch.regions[0].lowVelocity==1&&byPitch.regions[0].highVelocity==63
                      &&byPitch.regions[1].start==0&&byPitch.regions[1].lowVelocity==64&&byPitch.regions[1].highVelocity==127
                      &&byPitch.regions[1].low==33&&byPitch.regions[1].high==60,"the softer take of A3 below the louder");
                check(byPitch.regions[2].root==64&&byPitch.regions[2].low==61&&byPitch.regions[2].lowVelocity==1&&byPitch.regions[2].highVelocity==127,"E4 on its own");
                check(byPitch.regions[1].tune==sliceTune(chosen.slices[0])&&byPitch.regions[0].tune==0,"each take tuned to its note");
                bool threw=false;try{makeChosenInstrument(chosen,{0,2},true,"X");}catch(const std::exception& e){threw=std::string(e.what()).find("Slice 3")!=std::string::npos;}
                check(threw,"by pitch needs every slice to have a note");
                auto inOrder=makeChosenInstrument(chosen,{2,0,2},false,"Order");
                check(inOrder.kit&&inOrder.regions.size()==2&&inOrder.regions[0].root==36&&inOrder.regions[0].low==36&&inOrder.regions[0].high==36
                      &&inOrder.regions[0].start==0&&inOrder.regions[1].root==37&&inOrder.regions[1].start==1.0/4&&inOrder.regions[1].tune==0,"one per key in loop order");
                check(makeChosenInstrument(chosen,{0},false,"O",60).regions[0].root==60,"from another key");
                threw=false;try{makeChosenInstrument(chosen,{},false,"X");}catch(const std::exception&){threw=true;}
                check(threw,"nothing chosen");
                threw=false;try{makeChosenInstrument(chosen,{0,1},false,"X",127);}catch(const std::exception&){threw=true;}
                check(threw,"no keys left");
                auto loose2=chosen;loose2.tuned=false;
                check(makeChosenInstrument(loose2,{0,1},true,"L").regions[0].tune==0,"the tuning switch");
            }
            // A note chosen by ear: played as it is, on its own key, and back again.
            auto byEar=parseSlicing(melody.dump());
            setPitch(byEar,1,66);
            check(byEar.slices[1].pitch==66&&byEar.slices[1].pitchSet&&byEar.slices[1].note==66&&sliceTune(byEar.slices[1])==0,"a note by ear moves to its key untuned");
            setPitch(byEar,0,66);
            check(!byEar.slices[0].note&&byEar.slices[0].plays==66&&byEar.slices[3].note==57,"a note onto a key already there plays it; its old key passes on");
            restorePitch(byEar,0);
            check(byEar.slices[0].pitch==57&&!byEar.slices[0].pitchSet&&byEar.slices[0].plays==57&&sliceTune(byEar.slices[0])!=0,"back to the detected note");
            setPitch(byEar,2,64);
            check(byEar.slices[2].kind=="note"&&byEar.slices[2].note==64,"a slice with no clear pitch can be given one");
            setPitch(byEar,1,std::nullopt);
            check(byEar.slices[1].kind=="other"&&!byEar.slices[1].note&&byEar.slices[1].plays==-1,"no note leaves the keys");
            auto again=parseSlicing(melody.dump());
            carryShapes(again,byEar);
            check(again.slices[2].pitch==64&&again.slices[2].note==64&&!again.slices[1].pitch,"notes by ear survive slicing again");
        }
        // Named pads that move; a free note for a new one; a reference tone.
        {
            auto pads=slicing;pads.layout="sounds";  // slice 0 on 36, slice 1 on 38, slice 2 plays 36
            namePad(pads,36,"Dha");
            check(slicesEdited(pads)&&freeNote(pads)==37&&freeNote(pads,38)==39,"names and free notes");
            Sample loop;loop.file=file.string();loop.name="Tabla";loop.id="loop";
            check(sliceSample(loop,pads,pads.slices[0]).name=="Dha \xc2\xb7 Tabla","a named pad is called by its name");
            movePad(pads,36,38);
            check(pads.slices[0].note==38&&pads.slices[1].note==36&&pads.slices[2].plays==38&&pads.names.at(38)=="Dha"&&!pads.names.contains(36),"moving a pad swaps it with the one there, name and all");
            assignSlice(pads,2,freeNote(pads));
            check(pads.slices[2].note==37,"a slice gets its own pad");
            auto fresh=slicing;fresh.layout="sounds";
            carryEdits(fresh,pads);
            check(fresh.names.at(38)=="Dha","names survive slicing again");
            namePad(pads,38,"");check(!pads.names.contains(38),"an empty name clears it");
            auto tone=referenceTone(69);
            std::ifstream wav(tone,std::ios::binary);std::string head(12,'\0');wav.read(head.data(),12);
            check(head.substr(0,4)=="RIFF"&&head.substr(8,4)=="WAVE"&&std::filesystem::file_size(tone)==44+44100*3/2*2&&referenceTone(69)==tone,"reference tone");
            rejects([&]{referenceTone(128);});
        }
        // Hats choke each other; pads take gain and choke groups; repeats become velocity layers.
        {
            auto hats=sliced;hats["layout"]="kit";
            hats["slices"]=nlohmann::json::array({
                {{"index",0},{"start",0.0},{"end",0.5},{"beat",0.0},{"kind","hat"},{"note",42},{"plays",42},{"level",-3},{"tail",0.2}},
                {{"index",1},{"start",0.5},{"end",1.0},{"beat",1.0},{"kind","open hat"},{"note",46},{"plays",46},{"level",-1}},
                {{"index",2},{"start",1.0},{"end",2.0},{"beat",2.0},{"kind","hat"},{"note",nullptr},{"plays",42},{"level",-9}},
                {{"index",3},{"start",2.0},{"end",4.0},{"beat",4.0},{"kind","kick"},{"note",36},{"plays",36},{"level",0}}});
            auto kit=parseSlicing(hats.dump());
            check(kit.chokes==std::map<int,int>{{42,1},{46,1}}&&!slicesEdited(kit),"hats choke each other");
            check(kit.slices[0].tail==0.2&&kit.slices[1].tail==1.0,"tails, or the end without one");
            setGain(kit,36,-6);setChoke(kit,36,2);setLayered(kit,42,true);
            check(slicesEdited(kit)&&takesOf(kit,42)==2&&takesOf(kit,36)==1,"pad choices");
            auto plan=makeSliceKit(kit,"Hats",true);
            check(plan.layers&&plan.regions.size()==4,"a layered pad has a region per take");
            check(chokeGroups(plan)==std::map<int,int>{{36,2},{42,1},{46,1}},"choke groups by note");
            const Region* soft=nullptr;const Region* loud=nullptr;const Region* kick=nullptr;
            for(auto& r:plan.regions){if(r.low==42&&r.lowVelocity==1)soft=&r;if(r.low==42&&r.highVelocity==127)loud=&r;if(r.low==36)kick=&r;}
            check(soft&&loud&&soft!=loud&&soft->highVelocity==63&&loud->lowVelocity==64,"softest take on the low velocities");
            check(std::abs(soft->start-.25)<1e-9&&std::abs(loud->start-0)<1e-9,"each layer plays its own take");
            check(kick&&kick->gain==-6&&kick->choke==2,"gain and choke on the region");
            int quiet=0,hard=0;
            for(auto& n:plan.pattern){if(n.note==42&&n.velocity<=63)++quiet;if(n.note==42&&n.velocity>=64)++hard;}
            check(quiet==1&&hard==1,"the pattern plays each take at its own velocity");
            movePad(kit,36,37);
            check(kit.gains.at(37)==-6&&kit.chokes.at(37)==2&&!kit.gains.contains(36),"pad choices move with the pad");
            removePad(kit,37);check(!kit.gains.contains(37)&&!kit.chokes.contains(37),"and go with it");
            restoreSlices(kit);check(kit.layered.empty()&&!slicesEdited(kit),"reset");
            // Saved and reopened: every choice survives.
            envelopeSlice(kit,1,.05,.25);shapeSlice(kit,0,.3,.002,.01);setPitch(kit,1,70);setLayered(kit,42,true);namePad(kit,46,"Open");
            kit.cuts={0.5,1.0};kit.tuned=false;
            auto again=loadSlicing(saveSlicing(kit));
            check(saveSlicing(again)==saveSlicing(kit),"a saved slicing reopens as it was");
            rejects([&]{loadSlicing("{\"version\":2}");});
            // Decay: a level to dB on the sampler, kept within the slice; a level of 1 is none.
            Sample loop;loop.file=file.string();loop.name="Hats";loop.id="loop";
            auto tight=sliceSample(loop,kit,kit.slices[1]);
            check(tight.decay==.05&&tight.sustain==.25,"a tightened slice");
            auto shaped=makeSliceKit(kit,"Hats",false);
            for(auto& r:shaped.regions)if(r.low==46)check(r.decay==.05&&std::abs(r.sustain+12.04)<.01,"decay and sustain in dB");
            envelopeSlice(kit,1,9,1);check(kit.slices[1].decay<0,"no decay at full level");
            envelopeSlice(kit,1,9,.5);check(kit.slices[1].decay<=.5,"a decay within the slice");
            // Silence: a slice stops just after its sound ends.
            check(trimSilence(kit,-1)==1&&std::abs(kit.slices[0].stop-.21)<1e-9,"only slice 0 ends in silence");
            check(trimSilence(kit,-1)==0,"trimmed already");
            shapeSlice(kit,0,.5,.001,.005);
            check(trimSilence(kit,0)==1&&std::abs(kit.slices[0].stop-.21)<1e-9&&kit.slices[0].fade>=.01,"trimmed after its tail");
            // SFZ: offsets in samples, layers, choke groups.
            auto sfz=sliceSfz(kit,1000,file.parent_path().string());
            check(sfz.find("sample="+file.filename().string())!=std::string::npos,"a sample path beside the SFZ");
            check(sfz.find("offset=500 end=999 key=46")!=std::string::npos&&sfz.find("group=1 off_by=1")!=std::string::npos,"sfz regions");
            check(sfz.find("lovel=1 hivel=63")!=std::string::npos&&sfz.find("loop_mode=one_shot")!=std::string::npos,"sfz layers");
            rejects([&]{sliceSfz(kit,0,"");});
            auto effect=chokeEffect(2);
            check(effect.find("slider4:0<0,4,1>-Group 2")!=std::string::npos&&effect.find("midisend")!=std::string::npos,"choke effect");
            // The Kits page chokes an open hat with the closed hat too, but not a jam.
            std::vector<std::pair<int,Sample>> pads{{42,loop},{46,loop},{36,loop}};
            check(chokeGroups(makeKit(pads,"Kit")).size()==2&&chokeGroups(makeKit(pads,"Jam",true)).empty(),"kit hats choke");
        }
        auto bad=sliced;bad["slices"][0]["end"]=0.0;rejects([&]{parseSlicing(bad.dump());});
        Plan wrong=sliceKit;wrong.regions[0].end=1.5;rejects([&]{validatePlan(wrong);});
        // Similar sounds, analysis progress and saved searches.
        auto similar=parseSimilar(nlohmann::json::array({{{"id","seed"},{"name","Kick"},{"error",nullptr},{"matches",nlohmann::json::array({{{"sample",item},{"similarity",0.8},{"distance",1.2}}})}},
            {{"id","off"},{"name","Gone"},{"error","not on this machine"},{"matches",nlohmann::json::array()}}}).dump());
        check(similar.size()==2&&similar[0].matches[0].similarity==0.8&&similar[0].matches[0].sample.name=="Flute"&&similar[1].error=="not on this machine","similar results");
        auto progress=parseAnalysis(R"({"analysed":200,"failed":1,"remaining":40,"offline":3,"total":244})");
        check(progress.analysed==200&&progress.remaining==40&&progress.total==244,"analysis progress");
        auto saved=parseSaved(R"([{"name":"Dark kicks","query":"kick dark"}])");
        check(saved.size()==1&&saved[0].query=="kick dark","saved searches");
        check(parseFacets(R"({"favourite":[{"label":"Favourites","token":"fav:yes","count":2}]})").front().group=="favourite","favourite facet");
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
