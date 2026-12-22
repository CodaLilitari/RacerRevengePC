#pragma once
#include "window_host50dq.h"
#include <array>
#include <cstddef>
#include <cstdint>

// AGENT HOOKS (CodaLilitari fork only; nothing here comes from the original game).
//
// A program outside the game -- the MCP server in tools/agent, a test, a shell
// script -- can run the game, see it, drive it and read it. docs/agent-hooks.md
// has the file formats and the commands.
//
// Off by default, and off means off: without RR_AGENT_DIR naming a prepared
// private session folder, start() leaves everything untouched, active() stays
// false and the game runs exactly as before. A normal double-click start on
// Windows clears every inherited RR_ variable first, so it can never turn these
// on by accident.
//
// Rules the bridge keeps:
//  * It talks through files in that one folder. No network port, no other folder.
//  * It drives only through the ordinary input snapshot (keyboard scancodes and
//    one gamepad), at the place where a real key press arrives. It never writes a
//    racer, a lap, a menu or any other game state.
//  * What it reports, the game hands to it by value; it keeps no game pointers.
//  * It may hold the game still, or let it move by exact 16 ms steps, by standing
//    in for the one host time source (src/game/host_time_source50ra.h).
//  * One owner thread: the game's main thread.
namespace rr::platform::agent_bridge50RA {
inline constexpr const char* protocol="rr-agent-1";
inline constexpr std::size_t podCapacity=8,lapCapacity=25,nameCapacity=32,nextCapacity=8;
inline constexpr float feetPerSecondPerMph=1.46667f; // the game's own mph constant, 0x3FBBBB84

// One racer after its completed 16 ms step. World units are feet; speed is ft/s.
struct Pod {
    bool human=false,wrongWay=false,finished=false;
    float position[3]{},forward[3]{},up[3]{};
    float speed=0.f,speedRatio=0.f,heat=0.f;
    float damageLeft=0.f,damageRight=0.f;   // worse of the two engines on that side, 1 = lost
    std::uint32_t boost=0;                  // 0 off, 1 boosting, 2 overheated
    std::uint32_t laps=0;                   // completed laps
    std::uint32_t lineNode=0,linePrevious=0;// target and previous node on the AI racing line
    float steer=0.f;                        // the game's own steering channel for this step
    float lapSeconds=0.f,raceSeconds=0.f,bestLapSeconds=0.f;
    std::uint32_t lapTimeCount=0;
    float lapTimes[lapCapacity]{};
};
// One node of the course's AI racing line (feet; speedLimit in ft/s).
struct LineNode {
    float position[3]{};
    float left=0.f,right=0.f;               // authored half widths of the gate
    float speedLimit=0.f,toFinish=0.f;
    std::uint32_t next[nextCapacity]{},nextCount=0;
};
enum class Phase : std::uint8_t {none,countdown,racing,complete};
struct RaceRow {
    char name[nameCapacity]{};
    std::uint32_t place=0,finishPlace=0,retired=0;
    bool finished=false,wrecked=false,limping=false;
    std::uint32_t wreckedBy=0xffffffffu;
    double finishSeconds=0.0;
    double resultSeconds=0.0;               // while the Results are up: the time their table shows
};
struct Race {
    std::uint64_t serial=0;                 // changes when another race is loaded or restarted
    char course[8]{};                       // course code, as in the disc's TRACKS folder
    Phase phase=Phase::none;
    double countdownSeconds=0.0,raceSeconds=0.0;
    std::uint32_t lapTarget=0,racerCount=0;
    bool paused=false,resultsReady=false,resultsReplay=false,playerFinished=false;
    std::array<RaceRow,podCapacity> rows{};
};
struct Menu {
    std::uint32_t screen=0,page=0;          // the original's own screen and page numbers
    bool settled=false;                     // open, idle and taking input
    std::int32_t row=0,slot=0;              // selected input group and slot on Main
    std::uint32_t rider=0,addonRider=0;     // stock racer id; add-on number or 0
    char addonRiderKey[64]{};
    std::uint32_t course=0,addonCourse=0;   // stock descriptor row 0..12; add-on number or 0
    char courseCode[8]{},addonCourseKey[64]{};
    std::uint32_t laps=0,entrants=0,raceType=0;
    std::int32_t courseRow=0;               // selected input group on the Course screen
    std::uint32_t mode=0;                   // 0 free play, 1 versus, 2 tournament
    bool dialog=false;
};

// Call once on the main thread, before anything reads the host clock.
void start() noexcept;
bool active() noexcept;
// True while the game is being moved step by step as fast as it can go: the
// loops then skip the idle rest that paces them in real time.
bool stepping() noexcept;

// GameHost50ER only. beforePoll may hold the game here until the agent lets it
// go on; the pump keeps the window alive meanwhile and returns true when the
// window has been asked to close.
using PumpWindow=bool(*)(void* owner) noexcept;
void beforePoll(PumpWindow,void* owner) noexcept;
// Adds the agent's held keys and gamepad to the snapshot the window just filled.
void afterPoll(WindowInput50DQ&) noexcept;
// Every GameHost50ER::pollLoading50DU. The game calls it from two kinds of
// place: a loading screen's own pump, which PumpingLoad marks and which takes no
// game time, and timed waits inside one frame (the blocking fades), which would
// never end while the clock is held, so each of those polls is one tick.
void loadingPoll(bool& quitRequested) noexcept;
class PumpingLoad final {
public:
    PumpingLoad() noexcept;
    ~PumpingLoad() noexcept;
    PumpingLoad(const PumpingLoad&)=delete;
    PumpingLoad& operator=(const PumpingLoad&)=delete;
};
using GlEntry=void(*)();
using FindGl=GlEntry(*)(const void* owner,const char* name) noexcept;
// Keeps a private copy of the finished picture, for a later capture command.
void beforeSwap(FindGl,const void* owner,std::int32_t width,std::int32_t height) noexcept;
void contextClosed() noexcept;

// The loops hand over what they show. By value; ignored while inactive.
void publish(std::size_t slot,const Pod&) noexcept;
void publish(const Race&) noexcept;
void publish(const Menu&) noexcept;
// The whole racing line, once per race. lineSerial() says which one is held.
std::uint64_t lineSerial() noexcept;
void publishLine(std::uint64_t serial,const LineNode*,std::size_t count,float lengthFeet) noexcept;
}
