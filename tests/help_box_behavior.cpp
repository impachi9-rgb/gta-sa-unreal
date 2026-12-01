#include "HelpBox.h"
#include "ScriptVm.h"
#include "ScmAssembler.h"
#include <bit>
#include <fstream>
#include <iostream>
#include <sstream>
#include <iomanip>
using namespace sa::ui;
namespace {
int failures{};unsigned record{};
void Check(bool ok,const char* what) { if(!ok && failures++<30) std::cerr<<record<<": "<<what<<'\n'; }
float F(std::istream& f) { unsigned x{};f>>x;return std::bit_cast<float>(x); }
std::string Unhex(const std::string& s) { std::string out;for(std::size_t i=0;i<s.size();i+=2) out.push_back(char(std::stoi(s.substr(i,2),nullptr,16)));return out; }
std::string Fonts() {
    std::string out="[TOTAL_FONTS]\n2\n";
    for(int i=0;i<2;++i) { out+="[FONT_ID]\n"+std::to_string(i)+"\n[PROP]\n";
        for(int ch=0;ch<208;++ch) out+=std::to_string(10+ch%21)+(ch%8==7 ? "\n" : " ");
        out+="[UNPROP]\n30\n[REPLACEMENT_SPACE_CHAR]\n10\n"; }
    return out;
}
void Behaviour() {
    HelpBox help;Font font;Screen screen;screen.width=640;screen.height=448;
    font.Initialise(screen);font.LoadFontValues(Fonts());DrawList list;HelpBoxInputs in;in.timeStep=1.f;
    const auto a=AsciiToGxt("Help"),b=AsciiToGxt("Replacement"),prefix=AsciiToGxt("Hel");
    help.SetHelpMessage(a.data(),true);
    Check(help.TakeAudioEvents().empty(),"setter does not play audio");
    help.DrawHelpText(list,font,screen,in);font.DrawFonts(list);
    Check(help.data.state==1 && help.data.fadeTimer==0,"first positive timestep finishes native appearance phase");
    Check(help.TakeAudioEvents()==std::vector<std::int32_t>{0x20},"new nonpermanent help emits exactly event 0x20");
    Check(help.IsThisHelpMessageDisplayed(prefix.data()),"script query matches a displayed prefix");
    help.data.timer=3000;in.timeStep=0.f;help.DrawHelpText(list,font,screen,in);
    Check(help.data.state==1,"quick display threshold is strict");
    help.data.timer=3001;help.DrawHelpText(list,font,screen,in);
    Check(help.data.state==3 && help.data.fadeTimer==600,"quick help starts departure after 3000 ms");
    in.timeStep=100.f;help.DrawHelpText(list,font,screen,in);
    Check(help.data.state==0 && help.data.fadeTimer==0,"departure clamps signed timer at zero");
    Check(help.TakeAudioEvents().empty(),"departure is silent");
    help.SetHelpMessage(a.data(),false,true);help.DrawHelpText(list,font,screen,in);
    Check(help.data.state==1 && help.TakeAudioEvents().empty(),"permanent setter bypasses appearance audio");
    help.data.state=1;help.data.quick=true;help.data.statId=10;
    help.SetHelpMessageStatUpdate(false,42,5.f,1000.f);
    Check(help.data.state==1 && help.data.statId==10 && help.data.quick && !help.data.message[0],"active stat setter clears strings and returns before changing flags");
    help.SetHelpMessage(b.data());const auto saved=help.data.message;
    for(int i=0;i<4;++i) {
        HelpBoxBlockers blocked;blocked.bigMessage=i==0;blocked.garageMessage=i==1;
        blocked.replayPlayback=i==2;blocked.cutsceneRunning=i==3;
        help.SetHelpMessage(a.data(),false,true,false,blocked);Check(help.data.message==saved,"setter blocker preserves state");
    }
    HelpBoxBlockers cut;cut.cutsceneProcessing=true;
    help.SetHelpMessage(a.data(),false,true,false,cut);Check(help.data.message[0]=='H',"normal setter checks running, not processing");
    help.SetHelpMessageWithNumber(b.data(),1,false,false,cut);Check(help.data.message[0]=='H',"number setter checks processing");
    help.SetHelpMessage(nullptr);help.DrawHelpText(list,font,screen,in);Check(!help.HelpMessageDisplayed(),"clear reaches idle");
    help.controlKeyLabel=[](std::string_view) { return "SPACE"; };
    auto keys=AsciiToGxt("Use ~k~~PED_SPRINT~");help.SetHelpMessage(keys.data());
    Check(std::string(reinterpret_cast<const char*>(help.data.message.data()))=="Use SPACE","controller labels expand before layout");
    auto numbers=AsciiToGxt("~1~ / ~1~ / ~1~");help.SetHelpMessageWithNumber(numbers.data(),-123,false,false);
    Check(std::string(reinterpret_cast<const char*>(help.data.message.data()))=="-123 / -1 / -1","number slots after the first retain native -1 defaults");
}
void ScriptCommands() {
    struct Text final:sa::scm::ScriptText {
        unsigned normal{},forever{},number{},clear{},briefs{},queries{};int width{};
        void PrintHelp(std::string_view key) override { Check(key=="HELP","script help key");++normal; }
        void PrintHelpForever(std::string_view) override { ++forever; }
        void PrintHelpWithNumber(std::string_view,std::int32_t value,bool permanent) override { Check(value==123 && permanent,"script number help parameters");++number; }
        void ClearHelp() override { ++clear; }
        void AddHelpToBriefHistory(std::string_view) override { ++briefs; }
        void SetHelpBoxSize(int value) override { width=value; }
        bool IsHelpDisplayed() override { ++queries;return true; }
        bool IsThisHelpDisplayed(std::string_view) override { ++queries;return true; }
    } text;
    sa::scm::ScriptVm vm;vm.world.text=&text;scmtest::Code code{{},0x1000};
    code.Op(0x03E5).Short("HELP").Op(0x09C1).I8(0).Op(0x0512).Short("HELP");
    code.Op(0x0513).Short("HELP").I32(123).Op(0x0989).I32(125).Op(0x03E6);
    code.Op(0x08FE).Op(0x0A2A).Short("HELP").Op(0x0A44).I8(0);
    code.Op(0x0001).I8(0);
    std::copy(code.bytes.begin(),code.bytes.end(),vm.scriptSpace.begin()+code.origin);
    auto* script=vm.StartNewScript(code.origin);vm.Process();
    Check(text.normal==1 && text.forever==1 && text.number==1 && text.clear==1,"help commands reach text service");
    Check(text.briefs==1 && vm.addNextMessageToPreviousBriefs,"09C1 suppresses exactly the next brief");
    Check(text.width==125 && text.queries==2 && script->condResult,"width and help queries");
    Check(!vm.displayNonMiniGameHelpMessages,"0A44 stores minigame help flag");
    vm.miniGameInProgress=true;vm.addNextMessageToPreviousBriefs=false;
    scmtest::Code filtered{{},0x2000};filtered.Op(0x03E5).Short("HELP").Op(0x0001).I8(0);
    std::copy(filtered.bytes.begin(),filtered.bytes.end(),vm.scriptSpace.begin()+filtered.origin);
    vm.StartNewScript(filtered.origin);vm.Process();
    Check(text.normal==1 && vm.addNextMessageToPreviousBriefs,"filtered help still resets the next-brief flag");
}
void State(std::istream& f,const HelpBoxState& s) {
    const unsigned values[]={std::bit_cast<unsigned>(s.displayTime),unsigned(s.permanent),std::bit_cast<unsigned>(s.statUpdate),
        s.maxStatValue,s.statId,unsigned(s.quick),std::bit_cast<unsigned>(s.state),s.fadeTimer,s.timer};
    int field=0;for(auto actual:values) { unsigned expected{};f>>expected;
        if(actual!=expected && failures++<30) std::cerr<<record<<" state "<<field<<" expected "<<expected<<" actual "<<actual<<'\n';++field; }
    for(const auto* text:{&s.message,&s.last,&s.toPrint}) { std::string hex;f>>hex;
        Check(Unhex(hex)==std::string(reinterpret_cast<const char*>(text->data()),400),"message state"); }
}
void Quads(std::istream& file,const DrawList& list,unsigned expectedCount) {
    Check(list.Primitives().size()==expectedCount,"draw count");
    for(unsigned i=0;i<expectedCount;++i) {
        char tag{};int texture{};unsigned words[13]{};file>>tag>>texture;
        for(auto& word:words) file>>word;
        if(texture==-1 && std::bit_cast<float>(words[1])>std::bit_cast<float>(words[3])) std::swap(words[1],words[3]);
        Check(tag=='Q',"quad record");if(i>=list.Primitives().size()) continue;
        const auto& p=list.Primitives()[i];const auto& v=p.vertices;
        const auto c=p.colour();const unsigned colour=c.r|(unsigned(c.g)<<8)|(unsigned(c.b)<<16)|(unsigned(c.a)<<24);
        const unsigned actual[]={std::bit_cast<unsigned>(v[0].x),std::bit_cast<unsigned>(v[0].y),
            std::bit_cast<unsigned>(v[2].x),std::bit_cast<unsigned>(v[2].y),colour,
            std::bit_cast<unsigned>(v[0].u),std::bit_cast<unsigned>(v[0].v),std::bit_cast<unsigned>(v[1].u),std::bit_cast<unsigned>(v[1].v),
            std::bit_cast<unsigned>(v[3].u),std::bit_cast<unsigned>(v[3].v),std::bit_cast<unsigned>(v[2].u),std::bit_cast<unsigned>(v[2].v)};
        Check(p.texture==texture,"texture");
        for(int k=0;k<13;++k) if(actual[k]!=words[k] && failures++<30)
            std::cerr<<record<<" quad "<<i<<" field "<<k<<" expected "<<words[k]<<" actual "<<actual[k]<<'\n';
    }
}
}
int main(int argc,char** argv) {
    if(argc==1) {
        Behaviour();ScriptCommands();return failures ? 1 : 0;
    }
    std::ifstream file(argv[1]);Check(bool(file),"fixture opens");
    HelpBox help;Font font;Screen screen;HelpBoxBlockers blockers;unsigned briefCalls{},sets{},draws{};
    char tag{};
    while(file>>tag) {
        ++record;
        if(tag=='S') {
            unsigned id,mode,quick,permanent,blocked;std::string hex;
            file>>id>>screen.width>>screen.height>>mode>>quick>>permanent>>blocked>>hex;
            help=HelpBox{};font=Font{};font.Initialise(screen);font.LoadFontValues(Fonts());
            help.controlKeyLabel=[](std::string_view action) { return action=="GO_FORWARD" ? "W" : action=="PED_SPRINT" ? "SPACE" : "KEY"; };
            blockers={};blockers.bigMessage=blocked==1;blockers.garageMessage=blocked==2;blockers.replayPlayback=blocked==3;
            blockers.cutsceneRunning=blocked==4;blockers.cutsceneProcessing=blocked==5;
            briefCalls=0;help.addPreviousBrief=[&](const GxtChar*) { ++briefCalls; };
            auto text=AsciiToGxt(Unhex(hex));
            if(mode==0) help.SetHelpMessageStatUpdate(true,42,5.f,1000.f,blockers);
            else if(mode==1) help.SetHelpMessageWithNumber(text.data(),123,quick!=0,permanent!=0,blockers);
            else help.SetHelpMessage(text.data(),quick!=0,permanent!=0,true,blockers);
            State(file,help.data);unsigned expectedBrief;file>>expectedBrief;Check(briefCalls==expectedBrief,"brief event");++sets;
        } else if(tag=='T') {
            unsigned mode,quick,permanent,blocked,increase,stat;std::string hex;
            file>>mode>>quick>>permanent>>blocked>>hex>>increase>>stat;const float diff=F(file),maximum=F(file);
            std::int32_t number;file>>number;
            blockers={};blockers.bigMessage=blocked==1;blockers.garageMessage=blocked==2;blockers.replayPlayback=blocked==3;
            blockers.cutsceneRunning=blocked==4;blockers.cutsceneProcessing=blocked==5;
            briefCalls=0;const std::string decoded=hex=="-" ? "" : Unhex(hex);auto text=AsciiToGxt(decoded);
            const auto ptr=decoded=="<null>" ? nullptr : text.data();
            if(mode==0) help.SetHelpMessageStatUpdate(increase!=0,static_cast<std::uint16_t>(stat),diff,maximum,blockers);
            else if(mode==1) help.SetHelpMessageWithNumber(ptr,number,quick!=0,permanent!=0,blockers);
            else help.SetHelpMessage(ptr,quick!=0,permanent!=0,true,blockers);
            State(file,help.data);unsigned expectedBrief;file>>expectedBrief;Check(briefCalls==expectedBrief,"brief event");++sets;
        } else if(tag=='U') {
            std::string hex;file>>hex;const auto text=Unhex(hex);
            std::copy(text.begin(),text.end(),help.data.message.begin());help.data.message[text.size()]=0;
        } else if(tag=='D') {
            HelpBoxInputs in;in.timeStep=F(file);unsigned wide,cut;file>>wide>>cut;
            in.boxWidth=F(file);in.verticalOffset=F(file);unsigned menu,primary;file>>menu>>primary;
            in.menuInUse=menu!=0;in.primaryBigMessage=primary!=0;in.statValue=F(file);
            in.wideScreen=wide!=0;in.cutsceneRunning=cut!=0;in.bigMessage=blockers.bigMessage;in.garageMessage=blockers.garageMessage;
            const auto name=AsciiToGxt("Statistic");in.statName=name.data();
            DrawList list;help.DrawHelpText(list,font,screen,in);font.DrawFonts(list);
            State(file,help.data);const auto events=help.TakeAudioEvents();unsigned count;file>>count;
            Check(events.size()==count,"audio count");for(unsigned i=0;i<count;++i) { int e;file>>e;Check(i<events.size() && events[i]==e,"audio event"); }
            unsigned quads;file>>quads;Quads(file,list,quads);++draws;
        } else { Check(false,"unknown record");break; }
        Check(bool(file),"complete row");
    }
    Check(sets==1260 && draws==6480,"fixture counts");
    std::cout<<sets<<" setters, "<<draws<<" frames, "<<failures<<" failures\n";
    return failures ? 1 : 0;
}
