// Original x86 transcription; identity, instruction ranges and explicit boundaries: help-box.ru.md.
#include "HelpBox.h"
#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstring>
#include <cmath>

namespace sa::ui {
namespace {
bool Blocked(const HelpBoxBlockers& b, bool processing) {
    return b.bigMessage || b.garageMessage || b.replayPlayback || (processing ? b.cutsceneProcessing : b.cutsceneRunning);
}
void Copy(std::array<GxtChar,400>& dest, const GxtChar* text) {
    // 0x69DB70: a non-null source leaves bytes after the terminator untouched.
    if(!text) { dest.fill(0);return; }
    std::size_t i=0;for(;i+1<dest.size() && text[i];++i) dest[i]=text[i];
    dest[i]=0;
}
bool Equal(const std::array<GxtChar,400>& a,const std::array<GxtChar,400>& b) {
    // 0x69DBD0 also compares string lengths before the bounded byte loop.
    return std::strncmp(reinterpret_cast<const char*>(a.data()),reinterpret_cast<const char*>(b.data()),a.size())==0;
}
std::int32_t NativeFtol(float value) {
    // 0x821B40 converts to a qword, and the caller keeps EAX.
    if(!(std::fabs(value)<9223372036854775808.f)) return 0;
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::int64_t>(value)));
}
std::int32_t Milliseconds(float ts) { return NativeFtol((ts*.02f)*1000.f); }
}
void HelpBox::InsertPlayerControlKeys(std::array<GxtChar,400>& text) const {
    // Nonempty names in the 59 slots initialized by 0x52D260; empty native slots are deliberate.
    static constexpr std::string_view actions[]={"PED_FIREWEAPON","PED_FIREWEAPON_ALT","PED_CYCLE_WEAPON_RIGHT","PED_CYCLE_WEAPON_LEFT",
        "GO_FORWARD","GO_BACK","GO_LEFT","GO_RIGHT","PED_SNIPER_ZOOM_IN","PED_SNIPER_ZOOM_OUT","VEHICLE_ENTER_EXIT",
        "CAMERA_CHANGE_VIEW_ALL_SITUATIONS","PED_JUMPING","PED_SPRINT","PED_LOOKBEHIND","PED_DUCK","PED_ANSWER_PHONE","SNEAK_ABOUT",
        "VEHICLE_FIREWEAPON","VEHICLE_FIREWEAPON_ALT","VEHICLE_STEERLEFT","VEHICLE_STEERRIGHT","VEHICLE_STEERUP","VEHICLE_STEERDOWN",
        "VEHICLE_ACCELERATE","VEHICLE_BRAKE","VEHICLE_RADIO_STATION_UP","VEHICLE_RADIO_STATION_DOWN","VEHICLE_HORN","TOGGLE_SUBMISSIONS",
        "VEHICLE_HANDBRAKE","PED_1RST_PERSON_LOOK_LEFT","PED_1RST_PERSON_LOOK_RIGHT","VEHICLE_LOOKLEFT","VEHICLE_LOOKRIGHT","VEHICLE_LOOKBEHIND",
        "VEHICLE_MOUSELOOK","VEHICLE_TURRETLEFT","VEHICLE_TURRETRIGHT","VEHICLE_TURRETUP","VEHICLE_TURRETDOWN","PED_CYCLE_TARGET_LEFT",
        "PED_CYCLE_TARGET_RIGHT","PED_CENTER_CAMERA_BEHIND_PLAYER","PED_LOCK_TARGET","NETWORK_TALK","CONVERSATION_YES","CONVERSATION_NO",
        "GROUP_CONTROL_FWD","GROUP_CONTROL_BWD","PED_1RST_PERSON_LOOK_UP","PED_1RST_PERSON_LOOK_DOWN","TOGGLE_DPAD","SWITCH_DEBUG_CAM_ON",
        "TAKE_SCREEN_SHOT","SHOW_MOUSE_POINTER_TOGGLE"};
    const std::string input(reinterpret_cast<const char*>(text.data()),std::find(text.begin(),text.end(),0)-text.begin());
    std::string result;
    for(std::size_t i=0;i<input.size();) {
        if(input.compare(i,3,"~k~")==0) {
            i+=4;
            for(const auto action:actions) if(input.compare(i,action.size(),action)==0 && i+action.size()<input.size() && input[i+action.size()]=='~') {
                if(controlKeyLabel) result+=controlKeyLabel(action);
                i+=action.size()+1;break;
            }
        } else result+=input[i++];
    }
    // The original stack output is 400 bytes; invalid overlong expansions are bounded in the portable core.
    text.fill(0);std::copy_n(reinterpret_cast<const GxtChar*>(result.data()),std::min(result.size(),text.size()-1),text.data());
}
bool HelpBox::IsThisHelpMessageDisplayed(const GxtChar* text) const {
    if(!HelpMessageDisplayed()) return false;
    std::array<GxtChar,400> query{};Copy(query,text);InsertPlayerControlKeys(query);
    const auto length=std::find(query.begin(),query.end(),0)-query.begin();
    // 0x479E75 compares only the query's length, so a shorter prefix can match.
    return std::equal(query.begin(),query.begin()+length,data.toPrint.begin());
}
std::vector<std::int32_t> HelpBox::TakeAudioEvents() { auto events=std::move(audioEvents_);audioEvents_.clear();return events; }
void HelpBox::SetHelpMessage(const GxtChar* text, bool quick, bool permanent, bool brief, const HelpBoxBlockers& b) {
    if (Blocked(b,false)) return;
    auto& s=data;
    s.toPrint.fill(0);s.last.fill(0);s.message.fill(0);Copy(s.message,text);
    InsertPlayerControlKeys(s.message);
    if (s.state && Equal(s.message,s.toPrint)) return;
    s.last.fill(0);
    if (!text) s.message[0]=s.toPrint[0]=0;
    s.state=permanent ? 1 : 0;
    if (permanent) { Copy(s.toPrint,s.message.data());Copy(s.last,s.message.data()); }
    if (brief && addPreviousBrief) addPreviousBrief(text);
    s.permanent=permanent;s.quick=quick;s.statId=0;s.maxStatValue=1000;s.statUpdate=0.f;
}
void HelpBox::SetHelpMessageWithNumber(const GxtChar* text, std::int32_t number, bool quick, bool permanent,
                                      const HelpBoxBlockers& b) {
    if (Blocked(b,true)) return;
    std::array<GxtChar,400> formatted{};
    char value[32];std::snprintf(value,sizeof(value),"%d",number);
    std::size_t n=0;unsigned slot=0;
    if (text) for(std::size_t i=0;text[i] && n<formatted.size();++i) {
        if(text[i]=='~' && text[i+1]=='1' && text[i+2]=='~') {
            if(slot++==1) std::snprintf(value,sizeof(value),"%d",-1);
            for(const char* p=value;*p && n<formatted.size();++p) formatted[n++]=static_cast<GxtChar>(*p);
            i+=2;
        } else formatted[n++]=text[i];
    }
    auto& s=data;Copy(s.message,formatted.data());
    InsertPlayerControlKeys(s.message);
    s.last.fill(0);s.state=permanent ? 1 : 0;
    if(permanent) { Copy(s.toPrint,s.message.data());Copy(s.last,s.message.data()); }
    s.permanent=permanent;s.quick=quick;s.statId=0;s.maxStatValue=1000;s.statUpdate=0.f;
}
void HelpBox::SetHelpMessageStatUpdate(bool increase,std::uint16_t stat,float diff,float maximum,const HelpBoxBlockers& b) {
    if(Blocked(b,true)) return;
    auto& s=data;s.toPrint.fill(0);s.last.fill(0);s.message.fill(0);
    if(s.state && Equal(s.message,s.toPrint)) return;
    s.state=0;s.quick=s.permanent=false;s.statId=stat;s.statUpdate=diff;
    s.maxStatValue=static_cast<std::uint16_t>(NativeFtol(maximum));
    s.message[0]=increase ? '+' : '-';
}
void HelpBox::DrawHelpText(DrawList& list,Font& font,const Screen& screen,const HelpBoxInputs& in) {
    auto& s=data;
    const float sx=float(screen.width)*Screen::kInv640, sy=float(screen.height)*Screen::kInv448;
    const auto X=[&](float x) { return sx*x; };
    const auto Y=[&](float y) { return sy*y; };
    if (!s.message[0]) { s.state=0;return; }
    if (!Equal(s.message,s.last)) {
        if (s.state==0) {
            s.state=2;s.timer=s.fadeTimer=0;Copy(s.toPrint,s.message.data());
            font.SetOrientation(FontAlign::Left);font.SetJustify(false);
            font.SetWrapx(X(34.f)+X(200.f)-X(4.f));
            font.SetFontStyle(FontStyle::Subtitles);font.SetProportional(true);font.SetBackground(true,true);font.SetDropShadowPosition(0);
            s.displayTime=float(font.GetNumberLines(X(34.f),Y(28.f),s.toPrint.data())+3);
            font.SetWrapx(screen.Width());audioEvents_.push_back(0x20);
        } else if(s.state>=1 && s.state<=4) { s.state=4;s.timer=5; }
        Copy(s.last,s.message.data());
    }
    if(!s.state) return;
    float alpha=200.f;
    const auto signedFade=[&] { return std::bit_cast<std::int32_t>(s.fadeTimer); };
    switch(s.state) {
    case 1:
        s.fadeTimer=600;
        if(!s.permanent && (float(std::bit_cast<std::int32_t>(s.timer))>s.displayTime*1000.f ||
            (s.quick && std::bit_cast<std::int32_t>(s.timer)>3000))) s.state=3;
        break;
    case 2:
        if(!in.wideScreen) { s.fadeTimer+=static_cast<std::uint32_t>(Milliseconds(in.timeStep))*2u;
            if(signedFade()>0) { s.fadeTimer=0;s.state=1; }
            alpha=float(signedFade())*.001f*200.f; }
        break;
    case 3:
        s.fadeTimer-=static_cast<std::uint32_t>(Milliseconds(in.timeStep))*2u;
        if(signedFade()<=0 || in.wideScreen) { s.fadeTimer=0;s.state=0; }
        alpha=float(signedFade())*.001f*200.f;break;
    case 4:
        s.fadeTimer-=static_cast<std::uint32_t>(Milliseconds(in.timeStep))*2u;
        if(signedFade()<0) { s.fadeTimer=0;s.state=2;Copy(s.toPrint,s.last.data()); }
        alpha=float(signedFade())*.001f*200.f;break;
    default:break;
    }
    if(in.cutsceneRunning) return;
    s.timer+=static_cast<std::uint32_t>(Milliseconds(in.timeStep));
    font.SetAlphaFade(alpha);font.SetProportional(true);
    font.SetScaleForCurrentLanguage(X(.52f),Y(1.1f));
    if(!s.statId) {
        if(!in.primaryBigMessage && !in.bigMessage && !in.garageMessage) {
            font.SetOrientation(FontAlign::Left);font.SetJustify(false);
            font.SetWrapx(X(in.boxWidth)==X(200.f) ? X(34.f)+X(200.f)-X(4.f) : X(34.f)+X(in.boxWidth-4.f));
            font.SetFontStyle(FontStyle::Subtitles);font.SetProportional(true);font.SetBackground(true,true);font.SetDropShadowPosition(0);
            font.SetBackgroundColor({0,0,0,static_cast<std::uint8_t>(Ftol(alpha))});
            font.SetColor(HudRgb(kHudLightGray));
            const float offset=in.wideScreen && !in.menuInUse ? 56.f : 0.f;
            font.PrintString(list,X(34.f),Y(28.f)+((150.f+offset-in.verticalOffset)*.6f)*sy,s.toPrint.data());
            font.SetWrapx(screen.Width());
        }
    } else if(!in.wideScreen) {
        font.SetOrientation(FontAlign::Left);font.SetJustify(false);font.SetWrapx(screen.Width());
        font.SetFontStyle(FontStyle::Subtitles);font.SetProportional(true);font.SetBackground(true,true);font.SetDropShadowPosition(0);
        const auto a=static_cast<std::uint8_t>(Ftol(alpha));
        font.SetBackgroundColor({0,0,0,a});font.SetColor(HudRgb(kHudLightGray));
        const GxtChar empty[]={0};const GxtChar* name=in.statName ? in.statName : empty;
        const float x=font.GetStringWidth(name,true)+X(34.f)+X(10.f);
        font.SetWrapx(x+X(75.f));
        font.PrintString(list,X(34.f),Y(28.f)+((150.f-in.verticalOffset)*.6f)*sy,name);
        const float inverse=1.f/s.maxStatValue;
        const float percent=std::max(2.f,in.statValue*inverse*100.f);
        const auto added=static_cast<std::int8_t>(NativeFtol(std::max(3.f,inverse*s.statUpdate*100.f)));
        // The full added-progress form is implemented beside the existing DrawList bar.
        list.BarChartWithProgress(screen,x,Y(28.f)+((155.f-in.verticalOffset)*.6f),
            static_cast<std::uint16_t>(Ftol(X(62.f))),static_cast<std::uint8_t>(Ftol(Y(12.f))),
            percent,added,s.toPrint[0]=='+',a);
        font.PrintString(list,x+X(65.f),Y(28.f)+((150.f-in.verticalOffset)*.6f)*sy,s.toPrint.data());
        font.SetWrapx(screen.Width());
    }
    font.SetAlphaFade(255.f);
}
}
