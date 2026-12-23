#pragma once
// PORT EXTENSION, NOT ORIGINAL REVENGE. A pilot who is held on a course from the N64 is put back on the route.
//
// Revenge does that when he has been below 10 mph for 1.5 s (172380: timer +1090, state 5 -> 2255B0). In front of a door
// that the N64 shuts (trigger 307), or behind a post, a pod bounces to and fro faster than that: on Aquilaris Classic
// four of eight stood at the door for half a minute. On the N64 nobody stands there, because a computer pod more than
// about 1,000 units from every camera rides its line and touches nothing (n64-gravity.md, 4).
//
// So here the 10 mph are judged by the way a pilot makes good in 3 s. He is put back by the same 2255B0 as before, on the
// route node he was heading for. That can be a node right at the door; then he goes to the next one a second later, and
// so on until he is through. As in 172380, nothing counts on the start line.
//
// Keyed on the course's own data ([Environment] AirborneGravity, n64_airborne_gravity50ag.h): inert on every stock
// course. Host memory only.
#include <algorithm>
#include <array>
#include <cstddef>

namespace rr::game {
class N64HeldPilot50HP {
public:
    static constexpr float seconds=3.f,again=1.f,way=10.f*22.f/15.f*seconds; // s; s; ft at 10 mph
    // After a racer's completed step. pilot: a racer the game drives, in one piece and off the start line.
    // -> true when he has to be put back
    bool step(std::size_t slot,bool pilot,const float* at,float frameSeconds) noexcept {
        if(slot>=held_.size())return false;
        auto& h=held_[slot];
        if(!pilot||!h.valid||!within(at,h.from,way)){
            h.valid=pilot;h.time=0.f;std::copy_n(at,3,h.from);
            return false;
        }
        h.time+=frameSeconds;
        if(!(h.time>(within(h.from,h.last,2.f*way)?again:seconds)))return false;
        h.valid=false;std::copy_n(at,3,h.last);
        return true;
    }
private:
    struct Held {bool valid=false;float time=0.f,from[3]{},last[3]{};}; // last: where he was held before he was put back
    static bool within(const float* a,const float* b,float ft) noexcept {
        float d=0.f;
        for(unsigned i=0;i<3;++i)d+=(a[i]-b[i])*(a[i]-b[i]);
        return d<=ft*ft;
    }
    std::array<Held,8> held_{};
};
inline N64HeldPilot50HP n64HeldPilot50HP;
}
