#include "agent_bridge50ra.h"
#include "../../../src/game/host_time_source50ra.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace rr::platform::agent_bridge50RA {
namespace {
namespace fs=std::filesystem;
using Clock=std::chrono::steady_clock;
using rr::game::HostTimeSource50RA;
using namespace std::chrono_literals;

constexpr std::size_t commandBytes=8192,eventCapacity=64,aheadNodes=12;
constexpr std::uint64_t stepLimit=1000000;
constexpr std::int32_t padIdentity=5000; // an SDL instance id far above any real one in a session
constexpr auto oneTick=std::chrono::nanoseconds(16000000);
constexpr float degrees=57.2957795f;
constexpr float reportedHit=.05f;                         // damage on one side worth an event
constexpr std::int64_t settledPlace=500000000;            // a new place counts once it has lasted half a second

// ------------------------------------------------------------------- the clock
// run: the steady clock plus an offset. hold and step: a time of our own, which
// only a step moves. The offset is chosen on every change of mode, so the game
// sees one continuous, never decreasing time.
std::atomic<bool> clockRuns{true};
std::atomic<std::int64_t> clockOffset{0},clockHeld{0};
// The game seeds its random numbers from the milliseconds its clock shows when
// it starts. Held, that is always the same moment, so a session can name another
// one: the first reader (the application clock's own start) sees the clock before
// it, every later one after it. The same seed and the same input, the same race.
std::atomic<std::int64_t> clockSeed{0};
std::int64_t count(Clock::time_point t) noexcept {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(t.time_since_epoch()).count();
}
Clock::time_point point(std::int64_t ns) noexcept {
    return Clock::time_point(std::chrono::duration_cast<Clock::duration>(std::chrono::nanoseconds(ns)));
}
std::int64_t gameNow() noexcept {
    return clockRuns.load(std::memory_order_relaxed)?count(Clock::now())+clockOffset.load(std::memory_order_relaxed):
        clockHeld.load(std::memory_order_relaxed);
}
Clock::time_point gameClock() noexcept {
    const auto now=gameNow();
    if(const auto seed=clockSeed.exchange(0,std::memory_order_relaxed))clockHeld.fetch_add(seed,std::memory_order_relaxed);
    return point(now);
}

// -------------------------------------------------------------------- the text
class Json final {
public:
    std::string text;
    Json& open(char c){separate();text+=c;first_=true;return *this;}
    Json& close(char c){text+=c;first_=false;return *this;}
    Json& key(const char* name){separate();quote(name);text+=':';first_=true;return *this;}
    Json& string(std::string_view v){separate();quote(v);return *this;}
    Json& flag(bool v){separate();text+=v?"true":"false";return *this;}
    Json& whole(long long v){separate();text+=std::to_string(v);return *this;}
    Json& real(double v,int places){
        separate();
        if(!std::isfinite(v)){text+="null";return *this;}
        char buffer[64];const int n=std::snprintf(buffer,sizeof(buffer),"%.*f",places,v);
        if(n>0&&n<int(sizeof(buffer)))text.append(buffer,std::size_t(n));else text+="null";
        return *this;
    }
    Json& raw(std::string_view v){separate();text+=v;return *this;}
private:
    bool first_=true;
    void separate(){if(!first_)text+=',';first_=false;}
    void quote(std::string_view v){
        text+='"';
        for(const char c:v){
            const auto u=static_cast<unsigned char>(c);
            if(c=='"'||c=='\\'){text+='\\';text+=c;}
            else if(u<0x20u||u>0x7eu){char b[8];std::snprintf(b,sizeof(b),"\\u%04x",unsigned(u));text+=b;}
            else text+=c;
        }
        text+='"';
    }
};
std::string_view bounded(const char* text,std::size_t capacity) noexcept {
    std::size_t n=0;while(n<capacity&&text[n])++n;return {text,n};
}
std::vector<std::string_view> words(std::string_view line){
    std::vector<std::string_view> out;std::size_t at=0;
    while(at<line.size()){
        while(at<line.size()&&(line[at]==' '||line[at]=='\t'))++at;
        const auto begin=at;while(at<line.size()&&line[at]!=' '&&line[at]!='\t')++at;
        if(at>begin)out.push_back(line.substr(begin,at-begin));
    }
    return out;
}
bool number(std::string_view text,long long& out) noexcept {
    if(text.empty()||text.size()>19)return false;
    std::size_t i=0;const bool minus=text[0]=='-';if(minus)i=1;
    if(i==text.size())return false;
    long long value=0;
    for(;i<text.size();++i){if(text[i]<'0'||text[i]>'9')return false;value=value*10+(text[i]-'0');}
    out=minus?-value:value;return true;
}
bool numbers(std::string_view text,std::vector<long long>& out){
    out.clear();std::size_t at=0;
    while(at<=text.size()&&!text.empty()){
        const auto comma=text.find(',',at);const auto end=comma==std::string_view::npos?text.size():comma;
        long long value=0;if(!number(text.substr(at,end-at),value))return false;
        out.push_back(value);if(comma==std::string_view::npos)break;at=comma+1;
    }
    return true;
}

// --------------------------------------------------------------------- the GL
// A private copy of the last finished picture. Every binding and switch used
// here is read first and put back, so the renderer never sees a difference.
struct Gl {
    using U=unsigned int;using I=int;
    void (*getInteger)(U,I*)=nullptr;
    unsigned char (*isEnabled)(U)=nullptr;
    void (*enable)(U)=nullptr;void (*disable)(U)=nullptr;
    void (*genFramebuffers)(I,U*)=nullptr;void (*bindFramebuffer)(U,U)=nullptr;
    void (*genRenderbuffers)(I,U*)=nullptr;void (*bindRenderbuffer)(U,U)=nullptr;
    void (*renderbufferStorage)(U,U,I,I)=nullptr;
    void (*framebufferRenderbuffer)(U,U,U,U)=nullptr;
    U (*checkFramebufferStatus)(U)=nullptr;
    void (*blitFramebuffer)(I,I,I,I,I,I,I,I,U,U)=nullptr;
    void (*readBuffer)(U)=nullptr;
    void (*readPixels)(I,I,I,I,U,U,void*)=nullptr;
    void (*pixelStore)(U,I)=nullptr;void (*bindBuffer)(U,U)=nullptr;
    U (*getError)()=nullptr;
    bool loaded=false,failed=false;
    U framebuffer=0,renderbuffer=0;
    I width=0,height=0;bool picture=false;
};
constexpr unsigned glReadFb=0x8CA8,glDrawFb=0x8CA9,glRenderbuffer=0x8D41,glColor0=0x8CE0,glRgba8=0x8058,
    glComplete=0x8CD5,glColorBit=0x4000,glNearest=0x2600,glBack=0x0405,glRgba=0x1908,glByte=0x1401,
    glPackBuffer=0x88EB,glScissor=0x0C11,glSrgb=0x8DB9;
template<class F> bool find(F& out,FindGl get,const void* owner,const char* name) noexcept {
    out=reinterpret_cast<F>(get(owner,name));return out!=nullptr;
}

// --------------------------------------------------------------- the session
int loadPumps=0; // PumpingLoad scopes open now
enum class Mode : std::uint8_t {run,hold,step};
enum class Screen : std::uint8_t {starting,loading,menu,race};
enum Until : std::uint32_t {
    untilSettled=1u<<0,untilMenu=1u<<1,untilRace=1u<<2,untilCountdown=1u<<3,untilRacing=1u<<4,
    untilFinished=1u<<5,untilResults=1u<<6,
    eventLap=1u<<7,eventWreck=1u<<8,eventKnockout=1u<<9,eventPlace=1u<<10,eventHit=1u<<11,eventFinish=1u<<12
};
constexpr std::pair<std::string_view,std::uint32_t> untilWords[]={
    {"settled",untilSettled},{"menu",untilMenu},{"race",untilRace},{"countdown",untilCountdown},
    {"racing",untilRacing},{"finished",untilFinished},{"results",untilResults},{"lap",eventLap},
    {"wreck",eventWreck},{"knockout",eventKnockout},{"place",eventPlace},{"hit",eventHit},{"finish",eventFinish}};
struct Event {
    const char* kind="";int racer=-1,other=-1,from=0,to=0;double value=0.0;const char* side=nullptr;double at=0.0;
};
struct Command {
    bool open=false,okay=true;
    std::uint64_t id=0;
    std::vector<std::string> lines;std::size_t line=0;
    std::string error,extra;
};
class Session final {
public:
    explicit Session(fs::path folder,bool hold,std::chrono::seconds idle):folder_(std::move(folder)),idle_(idle){
        clockHeld=count(Clock::now());clockOffset=0;
        if(hold){clockRuns=false;mode_=Mode::hold;}
        // The game refuses any allocation inside a racer's physics frame, where
        // the pod records arrive, so their storage exists before the first one.
        events_.reserve(eventCapacity);
    }
    Mode mode()const noexcept {return mode_;}
    bool quickly()const noexcept {return mode_==Mode::step&&!stepPaced_;}
    void ready(){
        Json j;j.open('{');
        j.key("protocol").string(protocol).key("next").whole(1).key("held").flag(mode_==Mode::hold);
#if defined(_WIN32)
        j.key("pid").whole(static_cast<long long>(GetCurrentProcessId()));
#else
        j.key("pid").whole(static_cast<long long>(getpid()));
#endif
        j.close('}');
        writeWhole("ready.json",j.text+"\n");
    }
    void advance(PumpWindow pump,void* owner){
        if(!polls_++)born_=gameNow(); // game_seconds count from here, after the seed
        auto pumped=Clock::time_point{};auto heard=Clock::now();
        for(;;){
            if(mode_==Mode::step){
                const auto met=stepDone_>=stepMinimum_?untilMet():std::string_view{};
                if(!stepLeft_||!met.empty()){endStep(met.empty()?std::string_view("ticks"):met);continue;}
                tick();
                stopFile(false);
                if(quit_)go();
                return;
            }
            const bool served=serve();
            stopFile(served);
            if(quit_){go();return;}
            if(mode_==Mode::step)continue;
            if(mode_==Mode::run)return;
            // Held: nothing moves until the next command. Keep the window alive.
            const auto now=Clock::now();
            if(served)heard=now;
            if(now-pumped>=15ms){pumped=now;if(pump&&pump(owner)){go();return;}}
            if(idle_.count()&&now-heard>idle_){
                std::fprintf(stderr,"agent_bridge idle_seconds=%lld closing=1 (held with no command)\n",static_cast<long long>(idle_.count()));
                quit_=true;go();return;
            }
            if(!served)std::this_thread::sleep_for(1ms);
        }
    }
    void addInput(WindowInput50DQ& input){
        const auto real=Clock::now();const auto game=gameNow();
        if(mode_==Mode::run&&leaseLive_&&real-lastInput_>lease_){letGo();leaseLive_=false;++leasesExpired_;}
        const bool tap=game<=tapUntil_;
        for(std::size_t key=1;key<input.down.size();++key){
            const std::uint8_t want=(held_[key]||(tap&&tapped_[key]))?1:0;
            if(want&&!applied_[key]&&!input.down[key])input.pressed[key]=1;
            if(!want&&applied_[key]&&!input.down[key])input.released[key]=1;
            if(want)input.down[key]=1;
            applied_[key]=want;
        }
        if(padPlugged_){
            auto& pad=input.controllers[0];
            if(!pad.connected){pad={};pad.connected=true;pad.instanceId=padIdentity;}
            input.gameControllersEnabled=true;
            const std::uint32_t want=padHeld_|(tap?padTapped_:0u);
            for(std::size_t i=0;i<pad.axes.size();++i)pad.axes[i]=padAxes_[i];
            for(std::size_t i=0;i<pad.buttons.size();++i){
                const bool now=(want>>i)&1u,before=(padApplied_>>i)&1u;
                pad.buttons[i]=now?1:0;pad.pressed[i]=now&&!before?1:0;pad.released[i]=!now&&before?1:0;
            }
            padApplied_=want;
        }
        if(quit_)input.quitRequested=true;
    }
    void loadingPoll(bool& quitRequested){
        if(loadPumps)screen_=Screen::loading;
        else if(mode_!=Mode::run)tick();
        stopFile(false);
        if(quit_){go();quitRequested=true;}
    }
    void publish(std::size_t slot,const Pod& pod){
        if(slot>=podCapacity)return;
        const auto& old=pods_[slot];
        if(podsSeen_[slot]){
            for(auto lap=old.laps;lap<pod.laps&&pod.laps-old.laps<4;++lap)
                note({.kind="lap",.racer=int(slot),.to=int(lap+1),.value=lap<pod.lapTimeCount?double(pod.lapTimes[lap]):-1.0},slot==0?eventLap:0u);
            if(slot==0){
                hit(0,pod.damageLeft);hit(1,pod.damageRight);
                if(pod.wrongWay&&!old.wrongWay)note({.kind="wrong_way",.racer=0},0u);
                if(pod.boost==2&&old.boost!=2)note({.kind="overheated",.racer=0},0u);
            }
        }
        pods_[slot]=pod;podsSeen_[slot]=true;
    }
    void publish(const Race& race){
        if(race.serial!=race_.serial){
            podsSeen_.fill(false);race_=Race{};race_.serial=race.serial;
            damageTold_={};placeTold_=placeSeen_=0;
            note({.kind="race_loaded",.racer=-1},0u);
        }
        screen_=Screen::race;
        if(race_.phase==Phase::countdown&&race.phase==Phase::racing)note({.kind="go",.racer=-1},0u);
        for(std::size_t r=0;r<race.racerCount&&r<podCapacity;++r){
            const auto& now=race.rows[r];const auto& old=race_.rows[r];
            if(now.wrecked&&!old.wrecked)note({.kind="wreck",.racer=int(r),.other=now.wreckedBy<podCapacity?int(now.wreckedBy):-1},r==0?eventWreck:eventKnockout);
            if(now.limping&&!old.limping)note({.kind="engine_lost",.racer=int(r)},0u);
            if(now.finished&&!old.finished)note({.kind="finish",.racer=int(r),.to=int(now.finishPlace),.value=now.finishSeconds},r==0?eventFinish:0u);
        }
        race_=race;
        if(race.phase!=Phase::racing||race.racerCount<2)return;
        // Pods side by side swap places many times a second; report where it settles.
        const auto place=race.rows[0].place;const auto now=gameNow();
        if(!placeTold_)placeTold_=place;
        if(place!=placeSeen_){placeSeen_=place;placeSince_=now;}
        else if(place!=placeTold_&&now-placeSince_>=settledPlace){
            note({.kind="place",.racer=0,.from=int(placeTold_),.to=int(place)},eventPlace);placeTold_=place;}
    }
    void publish(const Menu& menu){screen_=Screen::menu;menu_=menu;}
    std::uint64_t lineSerial()const noexcept {return lineSerial_;}
    void publishLine(std::uint64_t serial,const LineNode* nodes,std::size_t n,float length){
        line_.assign(nodes,nodes+n);lineLength_=length;lineSerial_=serial;
    }
    void keepPicture(FindGl get,const void* owner,std::int32_t width,std::int32_t height);
    void forgetGl() noexcept {gl_={};}
private:
    void tick(){
        if(stepLeft_)--stepLeft_;
        ++stepDone_;++ticks_;
        clockHeld.fetch_add(oneTick.count(),std::memory_order_relaxed);
        if(stepPaced_)std::this_thread::sleep_until(stepStarted_+oneTick*static_cast<std::int64_t>(stepDone_));
    }
    // --------------------------------------------------------------- commands
    bool serve(){
        bool any=false;
        for(;;){
            if(!command_.open&&!read())return any;
            any=true;
            while(command_.okay&&command_.line<command_.lines.size()){
                if(run(command_.lines[command_.line]))return true; // a step: go on when it ends
                ++command_.line;
            }
            respond();
            if(quit_)return true;
        }
    }
    bool read(){
        const auto path=folder_/("command-"+std::to_string(nextId_)+".txt");
        std::string bytes;
        {
            std::ifstream in(path,std::ios::binary);if(!in)return false;
            bytes.resize(commandBytes+1);in.read(bytes.data(),std::streamsize(bytes.size()));
            bytes.resize(std::size_t(std::max<std::streamsize>(0,in.gcount())));
        }
        std::error_code ignored;fs::remove(path,ignored); // the number, not the file, says it is done
        command_={};command_.open=true;command_.id=nextId_++;
        if(bytes.size()>commandBytes){refuse("the command file is too long");return true;}
        std::size_t at=0;bool first=true;
        while(at<bytes.size()){
            auto end=bytes.find('\n',at);if(end==std::string::npos)end=bytes.size();
            std::string line=bytes.substr(at,end-at);at=end+1;
            while(!line.empty()&&(line.back()=='\r'||line.back()==' '||line.back()=='\t'))line.pop_back();
            if(line.empty()||line[0]=='#')continue;
            if(first){
                first=false;const auto w=words(line);long long id=0;
                if(w.size()!=2||w[0]!=protocol||!number(w[1],id)||id!=static_cast<long long>(command_.id)){
                    refuse("the first line must be: "+std::string(protocol)+" "+std::to_string(command_.id));return true;}
                continue;
            }
            command_.lines.push_back(std::move(line));
        }
        if(first)refuse("the command file is empty");
        return true;
    }
    void refuse(std::string why){command_.okay=false;if(command_.error.empty())command_.error=std::move(why);}
    // Runs one line. True only when it started a step, which ends later.
    bool run(const std::string& line){
        const auto w=words(line);const auto verb=w[0];
        std::vector<long long> list;
        const auto one=[&](std::size_t index){return index<w.size()?w[index]:std::string_view{};};
        if(verb=="state")return false;
        if(verb=="hold"){hold();return false;}
        if(verb=="run"){go();return false;}
        if(verb=="step")return startStep(w);
        if(verb=="keys"||verb=="tap"){
            if(w.size()>2||!numbers(one(1),list)){refuse(std::string(verb)+" takes one comma-separated list of SDL scancodes");return false;}
            std::array<std::uint8_t,windowScancodeCount50DQ> next{};
            for(const auto key:list){
                if(key<1||key>=static_cast<long long>(next.size())){refuse("a scancode must be 1..511");return false;}
                next[std::size_t(key)]=1;
            }
            if(verb=="keys")held_=next;else {tapped_=next;padTapped_=0;tapUntil_=gameNow()+2*oneTick.count();}
            touched();return false;
        }
        if(verb=="pad"||verb=="padtap"){
            std::uint32_t buttons=0;std::array<std::int16_t,6> axes{};
            const auto listAt=verb=="pad"?std::size_t(7):std::size_t(1);
            if(verb=="pad"){
                if(w.size()<7||w.size()>8){refuse("pad takes six axes (sticks -32768..32767, triggers 0..32767) and an optional button list");return false;}
                for(std::size_t i=0;i<6;++i){long long v=0;
                    if(!number(w[i+1],v)||v>32767||v<(i<4?-32768:0)){refuse("a pad axis is out of range");return false;}
                    axes[i]=static_cast<std::int16_t>(v);}
            }
            if(w.size()>listAt+1||!numbers(one(listAt),list)){refuse("pad buttons are one comma-separated list");return false;}
            for(const auto b:list){if(b<0||b>14){refuse("a pad button must be 0..14");return false;}buttons|=1u<<b;}
            padPlugged_=true;
            if(verb=="pad"){padAxes_=axes;padHeld_=buttons;}
            else {padTapped_=buttons;tapped_={};tapUntil_=gameNow()+2*oneTick.count();}
            touched();return false;
        }
        if(verb=="release"){letGo();touched();return false;}
        if(verb=="lease"){
            long long ms=0;if(w.size()!=2||!number(w[1],ms)||ms<100||ms>600000){refuse("lease takes 100..600000 milliseconds");return false;}
            lease_=std::chrono::milliseconds(ms);return false;
        }
        if(verb=="capture"){
            long long width=640;if(w.size()>2||(w.size()==2&&(!number(w[1],width)||width<64||width>3840))){refuse("capture takes a largest width, 64..3840");return false;}
            capture(static_cast<int>(width));return false;
        }
        if(verb=="line"){dumpLine();return false;}
        if(verb=="quit"){quit_=true;return false;}
        refuse("unknown command: "+std::string(verb));return false;
    }
    bool startStep(const std::vector<std::string_view>& w){
        long long ticks=0,least=1;std::uint32_t until=0;bool paced=false;
        if(w.size()<2||!number(w[1],ticks)||ticks<0||ticks>static_cast<long long>(stepLimit)){
            refuse("step takes a number of 16 ms ticks, 0..1000000");return false;}
        for(std::size_t i=2;i<w.size();++i){
            if(w[i]=="real")paced=true;
            else if(w[i].substr(0,4)=="min="){if(!number(w[i].substr(4),least)||least<0){refuse("min= takes a number of ticks");return false;}}
            else if(w[i].substr(0,6)=="until="){
                auto rest=w[i].substr(6);
                while(!rest.empty()){
                    const auto comma=rest.find(',');const auto word=rest.substr(0,comma);
                    const auto* known=std::find_if(std::begin(untilWords),std::end(untilWords),[&](const auto& u){return u.first==word;});
                    if(known==std::end(untilWords)){refuse("unknown until word: "+std::string(word));return false;}
                    until|=known->second;
                    if(comma==std::string_view::npos)break;
                    rest=rest.substr(comma+1);
                }
            }else {refuse("unknown step option: "+std::string(w[i]));return false;}
        }
        hold();
        stepLeft_=static_cast<std::uint64_t>(ticks);stepDone_=0;stepMinimum_=static_cast<std::uint64_t>(least);
        stepUntil_=until;stepSeen_=0;stepPaced_=paced;stepStarted_=Clock::now();mode_=Mode::step;
        return true;
    }
    void endStep(std::string_view why){
        mode_=Mode::hold;stepWhy_=why;stepRan_=stepDone_;++command_.line;
        // Time spent holding is not time an input was held; start the lease again.
        lastInput_=Clock::now();
    }
    void hold(){
        if(mode_!=Mode::run)return;
        clockHeld=gameNow();clockRuns=false;mode_=Mode::hold;
    }
    void go(){
        if(mode_==Mode::run)return;
        clockOffset=clockHeld.load()-count(Clock::now());clockRuns=true;mode_=Mode::run;lastInput_=Clock::now();
    }
    std::string_view untilMet()const noexcept {
        if(!stepUntil_)return {};
        const bool race=screen_==Screen::race,menu=screen_==Screen::menu;
        std::uint32_t now=stepSeen_;
        if(menu)now|=untilMenu|(menu_.settled?untilSettled:0u);
        if(race){
            now|=untilRace;
            if(race_.phase==Phase::countdown)now|=untilCountdown;
            if(race_.phase==Phase::racing)now|=untilRacing;
            if(race_.playerFinished||race_.rows[0].retired||race_.rows[0].wrecked)now|=untilFinished;
            if(race_.resultsReady)now|=untilResults;
        }
        for(const auto& [word,bit]:untilWords)if(now&stepUntil_&bit)return word;
        return {};
    }
    // ------------------------------------------------------------------ input
    void letGo(){held_={};tapped_={};padHeld_=padTapped_=0;padAxes_={};tapUntil_=std::numeric_limits<std::int64_t>::min();}
    void touched(){lastInput_=Clock::now();leaseLive_=true;}
    void stopFile(bool force){
        const auto now=Clock::now();if(!force&&now-stopLooked_<100ms)return;
        stopLooked_=now;std::error_code e;
        if(!quit_&&fs::exists(folder_/"stop",e)){quit_=true;std::fprintf(stderr,"agent_bridge stop_file=1 closing=1\n");}
    }
    // ----------------------------------------------------------------- events
    void note(Event event,std::uint32_t bit){
        stepSeen_|=bit;event.at=race_.raceSeconds;
        if(events_.size()>=eventCapacity){++eventsDropped_;return;}
        events_.push_back(event);
    }
    void hit(unsigned side,float damage){
        auto& told=damageTold_[side];
        if(damage<told)told=damage; // repaired
        if(damage-told<reportedHit)return;
        note({.kind="hit",.racer=0,.value=double(damage)-told,.side=side?"right":"left"},eventHit);told=damage;
    }
    // -------------------------------------------------------------- responses
    bool writeWhole(const std::string& name,const std::string& text){
        const auto part=folder_/(name+".part"),whole=folder_/name;
        {std::ofstream out(part,std::ios::binary|std::ios::trunc);out.write(text.data(),std::streamsize(text.size()));
         out.close();if(!out)return false;}
        // A scanner may hold a new file for a moment on Windows.
        for(int attempt=0;attempt<100;++attempt){
            std::error_code e;fs::rename(part,whole,e);if(!e)return true;
            std::this_thread::sleep_for(2ms);
        }
        return false;
    }
    void respond(){
        Json j;j.open('{');
        j.key("protocol").string(protocol).key("id").whole(static_cast<long long>(command_.id)).key("ok").flag(command_.okay);
        if(!command_.okay)j.key("error").string(command_.error);
        j.key("clock").open('{').key("mode").string(mode_==Mode::run?"run":"hold").key("ticks").whole(static_cast<long long>(ticks_))
            .key("game_seconds").real(double(gameNow()-born_)/1e9,3).key("stepped").whole(static_cast<long long>(stepRan_));
        if(!stepWhy_.empty())j.key("stopped_by").string(stepWhy_);
        j.close('}');
        stepRan_=0;stepWhy_={};
        j.key("screen").string(screen_==Screen::starting?"starting":screen_==Screen::loading?"loading":screen_==Screen::menu?"menu":"race");
        if(screen_==Screen::menu)describeMenu(j);
        if(screen_==Screen::race)describeRace(j);
        j.key("events").open('[');
        for(const auto& e:events_)describe(j,e);
        j.close(']');
        if(eventsDropped_)j.key("events_dropped").whole(static_cast<long long>(eventsDropped_));
        if(leasesExpired_)j.key("inputs_expired").whole(leasesExpired_);
        events_.clear();eventsDropped_=0;leasesExpired_=0;
        if(!command_.extra.empty())j.raw(command_.extra);
        if(quit_)j.key("closing").flag(true);
        j.close('}');
        if(!writeWhole("response-"+std::to_string(command_.id)+".json",j.text+"\n"))
            std::fprintf(stderr,"agent_bridge response_write_failed id=%llu\n",static_cast<unsigned long long>(command_.id));
        command_={};
    }
    void describe(Json& j,const Event& e)const{
        j.open('{').key("event").string(e.kind).key("race_seconds").real(e.at,2);
        if(e.racer>=0)j.key("racer").whole(e.racer).key("name").string(name(e.racer));
        if(e.other>=0)j.key("by").whole(e.other).key("by_name").string(name(e.other));
        if(e.from||e.to){if(e.from)j.key("from").whole(e.from);
            j.key(!std::strcmp(e.kind,"lap")?"lap":!std::strcmp(e.kind,"finish")?"place":"to").whole(e.to);}
        if(!std::strcmp(e.kind,"lap")||!std::strcmp(e.kind,"finish"))j.key("seconds").real(e.value,3);
        if(e.side)j.key("side").string(e.side).key("damage").real(e.value,3);
        j.close('}');
    }
    std::string_view name(int racer)const noexcept {
        return racer>=0&&racer<int(podCapacity)?bounded(race_.rows[std::size_t(racer)].name,nameCapacity):std::string_view{};
    }
    static const char* screenName(std::uint32_t screen) noexcept {
        switch(screen){case 4:return "main";case 5:return "rider";case 6:return "course";case 7:return "win";
        case 9:return "tournament";case 10:return "unlock";case 11:return "hall";case 12:return "options";
        case 13:return "garage";default:return "other";}
    }
    void describeMenu(Json& j)const{
        const auto& m=menu_;
        j.key("menu").open('{').key("name").string(screenName(m.screen)).key("screen").whole(m.screen).key("page").whole(m.page)
            .key("settled").flag(m.settled).key("mode").whole(m.mode);
        if(m.dialog)j.key("dialog").flag(true);
        if(m.screen==4)j.key("row").whole(m.row).key("slot").whole(m.slot);
        if(m.screen==5){j.key("rider").whole(m.rider);
            if(m.addonRider)j.key("addon_rider").string(bounded(m.addonRiderKey,sizeof(m.addonRiderKey)));}
        if(m.screen==6){j.key("row").whole(m.courseRow).key("course").string(bounded(m.courseCode,sizeof(m.courseCode)))
            .key("course_number").whole(m.course);
            if(m.addonCourse)j.key("addon_course").string(bounded(m.addonCourseKey,sizeof(m.addonCourseKey)));
            j.key("laps").whole(m.laps).key("entrants").whole(m.entrants).key("race_type").whole(m.raceType);}
        j.close('}');
    }
    static double wrap(double angle) noexcept {
        while(angle>180.0)angle-=360.0;
        while(angle<-180.0)angle+=360.0;
        return angle;
    }
    double toFinish(const Pod& pod)const noexcept {
        if(pod.lineNode>=line_.size())return 0.0;
        const auto& n=line_[pod.lineNode];
        return double(n.toFinish)+std::hypot(double(n.position[0])-pod.position[0],double(n.position[2])-pod.position[2]);
    }
    void describeRace(Json& j)const{
        const auto& r=race_;const auto& me=pods_[0];const auto& row=r.rows[0];
        const double fx=me.forward[0],fz=me.forward[2],flat=std::max(1e-6,std::hypot(fx,fz));
        const double nx=fx/flat,nz=fz/flat;                    // nose, on the ground plane
        const auto side=[&](double dx,double dz){return nz*dx-nx*dz;}; // to the right of the nose: +x when it points along +z
        const auto along=[&](double dx,double dz){return nx*dx+nz*dz;};
        const auto mph=[](double feet){return feet/feetPerSecondPerMph;};
        const auto racers=std::min<std::size_t>(r.racerCount,podCapacity);
        const bool lineHeld=lineSerial_==r.serial&&!line_.empty();
        j.key("race").open('{').key("course").string(bounded(r.course,sizeof(r.course)))
            .key("phase").string(r.phase==Phase::countdown?"countdown":r.phase==Phase::racing?"racing":r.phase==Phase::complete?"complete":"none")
            .key("countdown").real(r.countdownSeconds,2).key("seconds").real(r.raceSeconds,3)
            .key("laps").whole(r.lapTarget).key("racers").whole(static_cast<long long>(racers))
            .key("paused").flag(r.paused).key("results").flag(r.resultsReady);
        if(r.resultsReplay)j.key("replay").flag(true);
        j.close('}');
        if(r.resultsReady){
            j.key("standings").open('[');
            for(std::uint32_t place=1;place<=racers;++place)for(std::size_t i=0;i<racers;++i)if(r.rows[i].place==place){
                j.open('{').key("place").whole(place).key("name").string(name(int(i)));
                if(r.rows[i].retired||r.rows[i].wrecked)j.key("out").flag(true);
                else j.key("seconds").real(r.rows[i].resultSeconds,2);
                j.close('}');
            }
            j.close(']');
        }
        if(!podsSeen_[0])return;
        j.key("player").open('{').key("name").string(name(0)).key("place").whole(row.place)
            .key("laps_done").whole(me.laps).key("speed_mph").real(mph(me.speed),1)
            .key("damage").open('{').key("left").real(me.damageLeft,3).key("right").real(me.damageRight,3).close('}')
            .key("heat").real(me.heat,3).key("boost").string(me.boost==1?"on":me.boost==2?"overheated":"off")
            .key("wrecked").flag(row.wrecked).key("engine_lost").flag(row.limping).key("wrong_way").flag(me.wrongWay)
            .key("finished").flag(row.finished);
        if(row.finished)j.key("finish_place").whole(row.finishPlace).key("finish_seconds").real(row.finishSeconds,3);
        j.key("lap_seconds").real(me.lapSeconds,3).key("race_seconds").real(me.raceSeconds,3);
        if(me.lapTimeCount){j.key("lap_times").open('[');
            for(std::uint32_t i=0;i<me.lapTimeCount&&i<lapCapacity;++i)j.real(me.lapTimes[i],3);
            j.close(']');}
        j.key("steering").real(me.steer,3)
            .key("position").open('[').real(me.position[0],1).real(me.position[1],1).real(me.position[2],1).close(']')
            .key("forward").open('[').real(me.forward[0],4).real(me.forward[1],4).real(me.forward[2],4).close(']')
            .key("bank_deg").real(std::atan2(side(me.up[0],me.up[2]),double(me.up[1]))*degrees,1)
            .key("pitch_deg").real(std::atan2(double(me.forward[1]),flat)*degrees,1).close('}');
        if(lineHeld&&me.lineNode<line_.size()&&me.linePrevious<line_.size()){
            const auto& from=line_[me.linePrevious];const auto& to=line_[me.lineNode];
            double sx=double(to.position[0])-from.position[0],sz=double(to.position[2])-from.position[2];
            const double span=std::max(1e-6,std::hypot(sx,sz));sx/=span;sz/=span;
            const double px=double(me.position[0])-from.position[0],pz=double(me.position[2])-from.position[2];
            j.key("line").open('{').key("node").whole(me.lineNode).key("of").whole(static_cast<long long>(line_.size()))
                .key("right_of_line_ft").real(sz*px-sx*pz,1)
                .key("line_bearing_deg").real(std::atan2(side(sx,sz),along(sx,sz))*degrees,1)
                .key("lap_ft").real(lineLength_,0).key("to_finish_ft").real(toFinish(me),0)
                .key("ahead").open('[');
            double way=0.0,x=me.position[0],z=me.position[2],heading=std::atan2(side(sx,sz),along(sx,sz))*degrees;
            auto node=me.lineNode;
            for(std::size_t step=0;step<aheadNodes&&node<line_.size();++step){
                const auto& n=line_[node];
                const double dx=double(n.position[0])-me.position[0],dz=double(n.position[2])-me.position[2];
                way+=std::hypot(double(n.position[0])-x,double(n.position[2])-z);x=n.position[0];z=n.position[2];
                double bend=0.0;const bool more=n.nextCount&&n.next[0]<line_.size();
                if(more){const auto& after=line_[n.next[0]];
                    const double ax=double(after.position[0])-x,az=double(after.position[2])-z;
                    const double turned=std::atan2(side(ax,az),along(ax,az))*degrees;bend=wrap(turned-heading);heading=turned;}
                j.open('{').key("node").whole(node).key("ft").real(way,0).key("ahead_ft").real(along(dx,dz),0).key("right_ft").real(side(dx,dz),0)
                    .key("rise_ft").real(double(n.position[1])-me.position[1],0)
                    .key("bearing_deg").real(std::atan2(side(dx,dz),along(dx,dz))*degrees,1).key("bend_deg").real(bend,1)
                    .key("limit_mph").real(mph(n.speedLimit),0)
                    .key("room_left_ft").real(n.left,0).key("room_right_ft").real(n.right,0);
                if(n.nextCount>1)j.key("fork").whole(n.nextCount);
                j.close('}');
                if(!more)break;
                node=n.next[0];
            }
            j.close(']').close('}');
        }
        if(racers<2)return;
        const double mine=double(me.laps)*lineLength_-toFinish(me);
        j.key("rivals").open('[');
        for(std::size_t i=1;i<racers;++i){
            if(!podsSeen_[i])continue;
            const auto& p=pods_[i];const auto& other=r.rows[i];
            const double dx=double(p.position[0])-me.position[0],dz=double(p.position[2])-me.position[2];
            j.open('{').key("name").string(name(int(i))).key("place").whole(other.place).key("laps_done").whole(p.laps);
            if(lineHeld)j.key("gap_ft").real(double(p.laps)*lineLength_-toFinish(p)-mine,0);
            j.key("ahead_ft").real(along(dx,dz),0).key("right_ft").real(side(dx,dz),0).key("speed_mph").real(mph(p.speed),0)
                .key("damage").real(std::max(p.damageLeft,p.damageRight),2)
                .key("position").open('[').real(p.position[0],0).real(p.position[1],0).real(p.position[2],0).close(']')
                .key("forward").open('[').real(p.forward[0],2).real(p.forward[1],2).real(p.forward[2],2).close(']')
                .key("node").whole(p.lineNode);
            if(other.wrecked)j.key("wrecked").flag(true);
            if(other.finished)j.key("finished").flag(true);
            j.close('}');
        }
        j.close(']');
    }
    void dumpLine(){
        if(lineSerial_!=race_.serial||line_.empty()||screen_!=Screen::race){refuse("the racing line is known only during a race");return;}
        Json j;j.open('{').key("course").string(bounded(race_.course,sizeof(race_.course))).key("lap_ft").real(lineLength_,1).key("nodes").open('[');
        for(const auto& n:line_){
            j.open('[').real(n.position[0],1).real(n.position[1],1).real(n.position[2],1).real(n.left,1).real(n.right,1)
                .real(n.speedLimit/feetPerSecondPerMph,0).real(n.toFinish,0).open('[');
            for(std::uint32_t i=0;i<n.nextCount&&i<nextCapacity;++i)j.whole(n.next[i]);
            j.close(']').close(']');
        }
        j.close(']').key("columns").raw("[\"x\",\"y\",\"z\",\"room_left_ft\",\"room_right_ft\",\"limit_mph\",\"to_finish_ft\",\"next\"]").close('}');
        const auto file="line-"+std::to_string(command_.id)+".json";
        if(!writeWhole(file,j.text+"\n")){refuse("the racing line could not be written");return;}
        command_.extra+=(command_.extra.empty()?"":",")+std::string("\"line_file\":\"")+file+"\"";
    }
    void capture(int widest);

    fs::path folder_;
    std::chrono::seconds idle_;
    Mode mode_=Mode::run;
    Screen screen_=Screen::starting;
    std::uint64_t nextId_=1,ticks_=0,polls_=0;
    std::int64_t born_=0;
    Command command_;
    std::uint64_t stepLeft_=0,stepDone_=0,stepRan_=0,stepMinimum_=1;std::uint32_t stepUntil_=0,stepSeen_=0;
    bool stepPaced_=false;Clock::time_point stepStarted_{};std::string_view stepWhy_{};
    std::array<std::uint8_t,windowScancodeCount50DQ> held_{},tapped_{},applied_{};
    std::array<std::int16_t,6> padAxes_{};std::uint32_t padHeld_=0,padTapped_=0,padApplied_=0;bool padPlugged_=false;
    std::int64_t tapUntil_=std::numeric_limits<std::int64_t>::min();
    Clock::time_point lastInput_{},stopLooked_{};std::chrono::milliseconds lease_{2000};bool leaseLive_=false;long long leasesExpired_=0;
    bool quit_=false;
    std::vector<Event> events_;std::uint64_t eventsDropped_=0;
    std::array<float,2> damageTold_{};std::uint32_t placeTold_=0,placeSeen_=0;std::int64_t placeSince_=0;
    std::array<Pod,podCapacity> pods_{};std::array<bool,podCapacity> podsSeen_{};
    Race race_{};Menu menu_{};
    std::vector<LineNode> line_;float lineLength_=0.f;std::uint64_t lineSerial_=0;
    Gl gl_{};
};
void Session::keepPicture(FindGl get,const void* owner,std::int32_t width,std::int32_t height){
    auto& g=gl_;
    if(g.failed||!get||width<=0||height<=0)return;
    if(!g.loaded){
        g.loaded=find(g.getInteger,get,owner,"glGetIntegerv")&&find(g.isEnabled,get,owner,"glIsEnabled")&&
            find(g.enable,get,owner,"glEnable")&&find(g.disable,get,owner,"glDisable")&&
            find(g.genFramebuffers,get,owner,"glGenFramebuffers")&&find(g.bindFramebuffer,get,owner,"glBindFramebuffer")&&
            find(g.genRenderbuffers,get,owner,"glGenRenderbuffers")&&find(g.bindRenderbuffer,get,owner,"glBindRenderbuffer")&&
            find(g.renderbufferStorage,get,owner,"glRenderbufferStorage")&&
            find(g.framebufferRenderbuffer,get,owner,"glFramebufferRenderbuffer")&&
            find(g.checkFramebufferStatus,get,owner,"glCheckFramebufferStatus")&&
            find(g.blitFramebuffer,get,owner,"glBlitFramebuffer")&&find(g.readBuffer,get,owner,"glReadBuffer")&&
            find(g.readPixels,get,owner,"glReadPixels")&&find(g.pixelStore,get,owner,"glPixelStorei")&&
            find(g.bindBuffer,get,owner,"glBindBuffer")&&find(g.getError,get,owner,"glGetError");
        if(!g.loaded){g.failed=true;std::fprintf(stderr,"agent_bridge capture=unavailable (a GL entry point is missing)\n");return;}
    }
    int oldRead=0,oldDraw=0,oldRenderbuffer=0;
    g.getInteger(0x8CAA,&oldRead);g.getInteger(0x8CA6,&oldDraw);g.getInteger(0x8CA7,&oldRenderbuffer);
    const bool scissor=g.isEnabled(glScissor)!=0,srgb=g.isEnabled(glSrgb)!=0;
    if(!g.framebuffer){g.genFramebuffers(1,&g.framebuffer);g.genRenderbuffers(1,&g.renderbuffer);}
    g.bindFramebuffer(glDrawFb,g.framebuffer);
    if(g.width!=width||g.height!=height){
        g.picture=false;g.bindRenderbuffer(glRenderbuffer,g.renderbuffer);
        g.renderbufferStorage(glRenderbuffer,glRgba8,width,height);
        g.framebufferRenderbuffer(glDrawFb,glColor0,glRenderbuffer,g.renderbuffer);
        g.bindRenderbuffer(glRenderbuffer,static_cast<unsigned>(oldRenderbuffer));
        g.width=width;g.height=height;
        if(g.checkFramebufferStatus(glDrawFb)!=glComplete)g.failed=true;
    }
    if(!g.failed){
        g.bindFramebuffer(glReadFb,0);
        int oldBuffer=0;g.getInteger(0x0C02,&oldBuffer);g.readBuffer(glBack);
        if(scissor)g.disable(glScissor);
        if(srgb)g.disable(glSrgb);
        g.blitFramebuffer(0,0,width,height,0,0,width,height,glColorBit,glNearest);
        if(scissor)g.enable(glScissor);
        if(srgb)g.enable(glSrgb);
        g.readBuffer(static_cast<unsigned>(oldBuffer));
        g.picture=true;
    }
    g.bindFramebuffer(glReadFb,static_cast<unsigned>(oldRead));g.bindFramebuffer(glDrawFb,static_cast<unsigned>(oldDraw));
    if(const auto error=g.getError()){g.failed=true;g.picture=false;
        std::fprintf(stderr,"agent_bridge capture=off gl_error=0x%x\n",error);}
}
void Session::capture(int widest){
    auto& g=gl_;
    if(!g.picture||g.failed){refuse(g.failed?"pictures are not available on this GL driver":"no picture has been drawn yet");return;}
    const std::size_t w=std::size_t(g.width),h=std::size_t(g.height);
    std::vector<std::uint8_t> rgba(w*h*4u);
    int oldRead=0,oldPack=0,alignment=4,rowLength=0,skipRows=0,skipPixels=0;
    g.getInteger(0x8CAA,&oldRead);g.getInteger(0x88ED,&oldPack);
    g.getInteger(0x0D05,&alignment);g.getInteger(0x0D02,&rowLength);g.getInteger(0x0D03,&skipRows);g.getInteger(0x0D04,&skipPixels);
    g.bindFramebuffer(glReadFb,g.framebuffer);
    if(oldPack)g.bindBuffer(glPackBuffer,0);
    g.pixelStore(0x0D05,4);g.pixelStore(0x0D02,0);g.pixelStore(0x0D03,0);g.pixelStore(0x0D04,0);
    g.readPixels(0,0,g.width,g.height,glRgba,glByte,rgba.data());
    g.pixelStore(0x0D05,alignment);g.pixelStore(0x0D02,rowLength);g.pixelStore(0x0D03,skipRows);g.pixelStore(0x0D04,skipPixels);
    if(oldPack)g.bindBuffer(glPackBuffer,static_cast<unsigned>(oldPack));
    g.bindFramebuffer(glReadFb,static_cast<unsigned>(oldRead));
    if(const auto error=g.getError()){g.failed=true;refuse("the picture could not be read (GL error "+std::to_string(error)+")");return;}
    // Top row first, averaged down to the asked width (never enlarged).
    const std::size_t ow=std::min<std::size_t>(w,std::size_t(widest)),oh=std::max<std::size_t>(1,(h*ow+w/2)/w);
    std::string out="P6\n"+std::to_string(ow)+" "+std::to_string(oh)+"\n255\n";
    out.reserve(out.size()+ow*oh*3u);
    for(std::size_t y=0;y<oh;++y){
        const auto y0=y*h/oh,y1=std::max(y0+1,(y+1)*h/oh);
        for(std::size_t x=0;x<ow;++x){
            const auto x0=x*w/ow,x1=std::max(x0+1,(x+1)*w/ow);
            unsigned long long sum[3]{};
            for(auto sy=y0;sy<y1;++sy){const auto* row=rgba.data()+(h-1-sy)*w*4u;
                for(auto sx=x0;sx<x1;++sx)for(unsigned c=0;c<3;++c)sum[c]+=row[sx*4u+c];}
            const auto area=(y1-y0)*(x1-x0);
            for(const auto value:sum)out+=static_cast<char>((value+area/2)/area);
        }
    }
    const auto file="frame-"+std::to_string(command_.id)+".ppm";
    if(!writeWhole(file,out)){refuse("the picture could not be written");return;}
    command_.extra+=(command_.extra.empty()?"":",")+std::string("\"frame\":{\"file\":\"")+file+"\",\"width\":"+std::to_string(ow)+",\"height\":"+std::to_string(oh)+
        ",\"window_width\":"+std::to_string(w)+",\"window_height\":"+std::to_string(h)+"}";
}

Session* session=nullptr; // one per process, kept until it ends
// Every hook below goes through here: a failure in the bridge must never stop
// the game or leave it held. It is reported once and the bridge goes away.
template<class Work> void guarded(const char* where,Work work) noexcept {
    if(!session)return;
    try {work(*session);return;}
    catch(const std::exception& e){std::fprintf(stderr,"agent_bridge failed at=%s error=%s disabled=1\n",where,e.what());}
    catch(...){std::fprintf(stderr,"agent_bridge failed at=%s disabled=1\n",where);}
    if(!clockRuns.load()){clockOffset=clockHeld.load()-count(Clock::now());clockRuns=true;}
    session=nullptr; // deliberately not destroyed: its GL names belong to the live context
}
} // namespace

void start() noexcept {
    static bool started=false;if(started)return;started=true;
    try {
#if defined(_WIN32)
        const auto* named=_wgetenv(L"RR_AGENT_DIR");
#else
        const auto* named=std::getenv("RR_AGENT_DIR");
#endif
        if(!named||!*named)return;
        const fs::path folder(named);std::error_code e;
        if(!folder.is_absolute()||!fs::is_directory(folder,e)){
            std::fprintf(stderr,"agent_bridge refused=1 reason=RR_AGENT_DIR must be an existing absolute folder\n");return;}
        // The marker says this folder was made for this, by someone who knows the
        // protocol. Its other lines are the few start options.
        std::ifstream marker(folder/"agent-session.txt",std::ios::binary);std::string line;
        if(!marker||!std::getline(marker,line)||line.substr(0,line.find('\r'))!=protocol){
            std::fprintf(stderr,"agent_bridge refused=1 reason=agent-session.txt does not start with %s\n",protocol);return;}
        bool hold=false;long long idle=1800,seed=0;
        while(std::getline(marker,line)){
            const auto w=words(std::string_view(line).substr(0,line.find('\r')));
            if(w.size()==1&&w[0]=="hold")hold=true;
            else if(w.size()==2&&w[0]=="idle"&&number(w[1],idle)&&idle>=0&&idle<=86400)continue;
            else if(w.size()==2&&w[0]=="seed"&&number(w[1],seed)&&seed>=0&&seed<=86400000)continue;
            else if(!w.empty()){std::fprintf(stderr,"agent_bridge refused=1 reason=unknown line in agent-session.txt\n");return;}
        }
        HostTimeSource50RA::installed=&gameClock;
        session=new Session(folder,hold,std::chrono::seconds(idle));
        if(hold)clockSeed=seed*1000000;
        session->ready();
        std::fprintf(stderr,"agent_bridge active=1 protocol=%s held=%d idle_seconds=%lld seed=%lld\n",protocol,int(hold),idle,hold?seed:0);
    }catch(const std::exception& e){std::fprintf(stderr,"agent_bridge refused=1 reason=%s\n",e.what());
    }catch(...){std::fprintf(stderr,"agent_bridge refused=1\n");}
}
bool active() noexcept {return session!=nullptr;}
bool stepping() noexcept {return session&&session->quickly();}
void beforePoll(PumpWindow pump,void* owner) noexcept {guarded("before_poll",[&](Session& s){s.advance(pump,owner);});}
void afterPoll(WindowInput50DQ& input) noexcept {guarded("after_poll",[&](Session& s){s.addInput(input);});}
PumpingLoad::PumpingLoad() noexcept {++loadPumps;}
PumpingLoad::~PumpingLoad() noexcept {--loadPumps;}
void loadingPoll(bool& quitRequested) noexcept {guarded("loading_poll",[&](Session& s){s.loadingPoll(quitRequested);});}
void beforeSwap(FindGl get,const void* owner,std::int32_t width,std::int32_t height) noexcept {
    guarded("before_swap",[&](Session& s){s.keepPicture(get,owner,width,height);});
}
void contextClosed() noexcept {if(session)session->forgetGl();}
void publish(std::size_t slot,const Pod& pod) noexcept {guarded("pod",[&](Session& s){s.publish(slot,pod);});}
void publish(const Race& race) noexcept {guarded("race",[&](Session& s){s.publish(race);});}
void publish(const Menu& menu) noexcept {guarded("menu",[&](Session& s){s.publish(menu);});}
std::uint64_t lineSerial() noexcept {return session?session->lineSerial():0;}
void publishLine(std::uint64_t serial,const LineNode* nodes,std::size_t n,float length) noexcept {
    guarded("line",[&](Session& s){s.publishLine(serial,nodes,n,length);});
}
}
