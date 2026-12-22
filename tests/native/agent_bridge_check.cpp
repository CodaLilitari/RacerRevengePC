// The agent hooks' bridge on its own, without the game: a mailbox client on
// this thread and a stand-in for the game loop on another. No window, no GL, no
// game data.   agent_bridge_check EMPTY_FOLDER
#include "../../platform/linux/native/agent_bridge50ra.h"
#include "../../src/game/host_time_source50ra.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
namespace fs=std::filesystem;
namespace agent=rr::platform::agent_bridge50RA;
using rr::game::HostTimeSource50RA;
using Input=rr::platform::WindowInput50DQ;
using namespace std::chrono_literals;
unsigned checks=0;
void need(bool value,const std::string& what){++checks;if(!value)throw std::runtime_error("check failed: "+what);}
double seconds(HostTimeSource50RA::Clock::time_point a,HostTimeSource50RA::Clock::time_point b){return std::chrono::duration<double>(b-a).count();}

fs::path folder;
int number=0;
std::string ask(const std::string& lines){
    const auto name="command-"+std::to_string(++number);
    {std::ofstream out(folder/(name+".part"),std::ios::binary);out<<"rr-agent-1 "<<number<<'\n'<<lines<<'\n';}
    fs::rename(folder/(name+".part"),folder/(name+".txt"));
    const auto file=folder/("response-"+std::to_string(number)+".json");
    for(int i=0;i<10000&&!fs::exists(file);++i)std::this_thread::sleep_for(1ms);
    std::ifstream in(file,std::ios::binary);need(bool(in),"an answer to: "+lines);
    return {std::istreambuf_iterator<char>(in),{}};
}
bool has(const std::string& text,const std::string& part){return text.find(part)!=std::string::npos;}

// The stand-in: hands over its state, polls, looks at the clock, and notes what it saw.
struct Turn {Input input;double moved=0;bool stepping=false;};
struct Game {
    agent::Race race{};
    agent::Pod pod{};
    std::mutex guard;                       // the client reads and writes only through these two
    std::vector<Turn> turns;
    std::vector<std::function<void(Game&)>> soon; // one is run before each turn
    std::string wrong;bool closed=false;
    void run() noexcept {
        try{
            auto before=HostTimeSource50RA::now();
            for(;;){
                {const std::lock_guard lock(guard);if(!soon.empty()){auto next=std::move(soon.front());soon.erase(soon.begin());next(*this);}
                 agent::publish(0,pod);agent::publish(race);}
                agent::beforePoll([](void*)noexcept{return false;},nullptr);
                auto turn=std::make_unique<Turn>();turn->input.focused=true;agent::afterPoll(turn->input);
                const auto now=HostTimeSource50RA::now();
                if(now<before)throw std::runtime_error("the clock went back");
                turn->moved=seconds(before,now);turn->stepping=agent::stepping();before=now;
                const std::lock_guard lock(guard);
                if(race.phase==agent::Phase::racing)race.raceSeconds+=turn->moved;
                turns.push_back(*turn);
                if(turn->input.quitRequested){closed=true;return;}
                if(!turn->stepping)std::this_thread::sleep_for(2ms);
            }
        }catch(const std::exception& e){const std::lock_guard lock(guard);wrong=e.what();}
    }
    void at(int turnsFromNow,std::function<void(Game&)> work){
        const std::lock_guard lock(guard);
        if(int(soon.size())<=turnsFromNow)soon.resize(std::size_t(turnsFromNow)+1,[](Game&){});
        soon[std::size_t(turnsFromNow)]=std::move(work);
    }
    std::vector<Turn> take(){const std::lock_guard lock(guard);need(wrong.empty(),"the game loop: "+wrong);auto out=std::move(turns);turns.clear();return out;}
};
}

int main(int argc,char** argv){
    try{
        need(argc==2&&fs::is_directory(argv[1])&&fs::is_empty(argv[1]),"usage: agent_bridge_check EMPTY_FOLDER");
        folder=fs::absolute(argv[1]);
        // Off means off.
        need(!agent::active()&&!agent::stepping()&&!HostTimeSource50RA::installed,"nothing is installed before start");
        {auto input=std::make_unique<Input>();agent::afterPoll(*input);bool quit=false;agent::loadingPoll(quit);agent::publish(agent::Race{});
         need(input->down==Input{}.down&&!input->controllers[0].connected&&!quit,"the hooks do nothing while off");}
        {std::ofstream(folder/"agent-session.txt")<<"rr-agent-1\nhold\nidle 60\nseed 1234\n";}
#if defined(_WIN32)
        _putenv_s("RR_AGENT_DIR",folder.string().c_str());
#else
        setenv("RR_AGENT_DIR",folder.c_str(),1);
#endif
        agent::start();
        need(agent::active()&&fs::exists(folder/"ready.json"),"a prepared folder opens the hooks");
        const auto epoch=HostTimeSource50RA::now();
        need(std::abs(seconds(epoch,HostTimeSource50RA::now())-1.234)<1e-9,"the seed moves the clock after its first reader");

        Game game;auto& race=game.race;race.serial=1;race.racerCount=2;race.lapTarget=3;race.phase=agent::Phase::countdown;
        std::snprintf(race.course,sizeof(race.course),"ta");
        std::snprintf(race.rows[0].name,sizeof(race.rows[0].name),"Tester \"One\"");std::snprintf(race.rows[1].name,sizeof(race.rows[1].name),"Rival");
        race.rows[0].place=2;race.rows[1].place=1;
        std::thread loop([&]{game.run();});
        struct Join {std::thread& t;~Join(){std::ofstream(folder/"stop")<<"stop\n";t.join();}} join{loop};

        // Held from the first poll: nothing moves until asked.
        auto text=ask("state");
        need(has(text,"\"ok\":true")&&has(text,"\"mode\":\"hold\"")&&has(text,"\"ticks\":0")&&has(text,"\"screen\":\"race\"")&&has(text,"\"event\":\"race_loaded\""),"the first answer: "+text);
        need(game.take().empty(),"no turn has run");
        std::this_thread::sleep_for(50ms);need(has(ask("state"),"\"game_seconds\":0.000")&&game.take().empty(),"held means held");

        // A step is exactly that many ticks of 16 ms, and the input lasts through it.
        text=ask("keys 26,80\npad 16000 0 0 0 0 32767 0,10\nstep 5");auto seen=game.take();
        need(has(text,"\"stepped\":5,\"stopped_by\":\"ticks\"")&&seen.size()==5,"five ticks, five turns: "+text);
        need(has(text,"Tester \\\"One\\\""),"names are quoted");
        for(std::size_t i=0;i<seen.size();++i){
            const auto& in=seen[i].input;const auto& pad=in.controllers[0];
            need(std::abs(seen[i].moved-.016)<1e-9&&seen[i].stepping,"one tick is 16 ms");
            need(in.down[26]&&in.down[80]&&in.pressed[26]==(i==0)&&!in.released[26],"held keys, pressed once");
            need(pad.connected&&pad.axes[0]==16000&&pad.axes[5]==32767&&pad.buttons[0]&&pad.buttons[10]&&!pad.buttons[2]&&pad.pressed[0]==(i==0),"the pad state");
        }
        text=ask("tap 40\nstep 4");seen=game.take();need(seen.size()==4,"four more turns");
        need(seen[0].input.pressed[40]&&seen[0].input.down[40]&&seen[1].input.down[40]&&!seen[1].input.pressed[40]&&
             seen[2].input.released[40]&&!seen[2].input.down[40]&&!seen[3].input.released[40],"a tap lasts two ticks");
        need(seen[3].input.down[26],"held keys stay held between steps");
        (void)ask("release\npadtap 3\nstep 3");seen=game.take();
        need(seen[0].input.released[26]&&!seen[0].input.down[26]&&seen[0].input.controllers[0].released[0]&&seen[0].input.controllers[0].axes[0]==0,"release lets everything go");
        need(seen[0].input.controllers[0].pressed[3]&&seen[1].input.controllers[0].buttons[3]&&seen[2].input.controllers[0].released[3],"a pad tap");

        // Mistakes are named, and nothing after them runs.
        const auto refused=[&](const char* lines,const char* why){const auto t=ask(lines);need(has(t,"\"ok\":false")&&has(t,why),std::string("refuses ")+lines+": "+t);need(game.take().empty(),"a refused command moves nothing");};
        refused("fly 5\nstep 100","unknown command: fly");refused("keys 900","1..511");refused("keys 1 2","comma-separated");refused("pad 1 2 3","six axes");
        refused("pad 0 0 0 0 -1 0","out of range");refused("step 10 until=nonsense","unknown until word");refused("step","16 ms ticks");refused("lease 5","milliseconds");
        refused("capture","no picture has been drawn yet");refused("capture 10","64..3840");refused("line","known only during a race");
        need(has(ask("state"),"\"ok\":true"),"and it goes on");

        // until: states and events.
        game.at(9,[](Game& g){g.race.phase=agent::Phase::racing;});
        text=ask("step 1000 until=racing,lap");need(has(text,"\"stopped_by\":\"racing\"")&&has(text,"\"event\":\"go\"")&&game.take().size()<20,"until=racing: "+text);
        game.at(3,[](Game& g){g.pod.damageLeft=.03f;});game.at(6,[](Game& g){g.pod.damageLeft=.07f;});
        text=ask("step 1000 until=lap,hit");need(has(text,"\"stopped_by\":\"hit\"")&&has(text,"\"side\":\"left\",\"damage\":0.070")&&game.take().size()<20,"two scrapes, one hit: "+text);
        for(int i=1;i<40;++i)game.at(i*4,[i](Game& g){g.race.rows[0].place=i%2?1:2;g.race.rows[1].place=i%2?2:1;}); // side by side, then ahead
        text=ask("step 1000 until=place,wreck");const auto swaps=game.take().size();
        need(has(text,"\"stopped_by\":\"place\"")&&has(text,"\"from\":2,\"to\":1")&&swaps>39*4+30&&swaps<39*4+45,"a place counts once it lasts: "+std::to_string(swaps)+" "+text);
        game.at(2,[](Game& g){g.pod.laps=1;g.pod.lapTimeCount=1;g.pod.lapTimes[0]=61.5f;});
        text=ask("step 1000 until=lap");need(has(text,"\"event\":\"lap\"")&&has(text,"\"lap\":1,\"seconds\":61.500"),"a lap: "+text);(void)game.take();
        need(has(ask("step 5 min=3 until=racing"),"\"stepped\":3"),"min= lets some ticks pass first");(void)game.take();

        // Running: real time, and input nobody renews is let go.
        text=ask("lease 100\nkeys 44\nrun");need(has(text,"\"mode\":\"run\""),"run answers at once: "+text);
        std::this_thread::sleep_for(400ms);seen=game.take();double ran=0;bool held=false;
        for(const auto& t:seen){ran+=t.moved;held=held||t.input.down[44];}
        need(ran>.2&&ran<5&&!seen.back().stepping,"real time passes while running: "+std::to_string(ran));
        need(held&&!seen.back().input.down[44],"the lease lets a key go");
        text=ask("hold");need(has(text,"\"mode\":\"hold\"")&&has(text,"\"inputs_expired\":1"),"hold: "+text);(void)game.take();
        std::this_thread::sleep_for(30ms);need(game.take().size()<=1,"held again");
        const auto paced=std::chrono::steady_clock::now();(void)ask("step 20 real");
        need(std::chrono::steady_clock::now()-paced>=300ms,"a real step takes its time");

        // The stop file closes the game, from a hold too.
        std::ofstream(folder/"stop")<<"stop\n";
        for(int i=0;i<3000;++i){{const std::lock_guard lock(game.guard);if(game.closed)break;}std::this_thread::sleep_for(1ms);}
        {const std::lock_guard lock(game.guard);need(game.closed&&game.wrong.empty(),"the stop file asks the game to close");}
        std::printf("agent bridge checks=%u passed\n",checks);return 0;
    }catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}
}
