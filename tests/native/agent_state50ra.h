#pragma once
// AGENT HOOKS (CodaLilitari fork only): copies what the race and the menus
// already show into the plain records of agent_bridge50ra.h. Reads only; one
// path for every course and every pod. Called only while the bridge is active.
#include "../../platform/linux/native/agent_bridge50ra.h"
#include "../../src/game/native_destroyed_racers50pd.h"
#include "common_track50cr.h"
#include "race_session50hm_fixture.h"
#include <algorithm>
#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

namespace agent_state50RA {
namespace agent=rr::platform::agent_bridge50RA;

template<std::size_t N> inline void copyText(char (&out)[N],const char* text) noexcept {
    std::snprintf(out,N,"%s",text?text:"");
}

// After one racer's completed 16 ms step.
template<class Frame,class Bindings,class Boost,class Lap,class Navigation>
inline void publishPod(std::size_t slot,const Frame& s,const Bindings& bindings,const Boost& boost,
    const Lap& lap,const Navigation& navigation) noexcept {
    agent::Pod pod;
    pod.human=s.fields.vehicle58==0u;
    pod.wrongWay=(lap.prefix.flags10CC&2u)!=0u;
    pod.finished=(s.fields.impactFlagsCD8&1u)!=0u;
    const auto main190=static_cast<std::uint32_t>(bindings.lifecycle.main190);
    for(unsigned i=0;i<3;++i)pod.position[i]=s.bodies.main.components.root.body.position.v[i];
    if(main190<s.sceneNodeCount){
        const auto& w=s.nodes[main190].world100.v; // rows: wing, up, nose, place
        for(unsigned i=0;i<3;++i){pod.up[i]=w[4+i];pod.forward[i]=w[8+i];}
    }
    pod.speed=s.bodies.main.cachedSpeed34;pod.speedRatio=boost.speedRatio70;
    pod.heat=boost.heat7C;pod.boost=boost.vehicle64;
    // 7D4/7DC are the left side, 7D0/7D8 the right (227370 and 227A40).
    pod.damageLeft=std::clamp(std::max(s.fields.damage7D4,s.fields.damage7DC),0.f,1.f);
    pod.damageRight=std::clamp(std::max(s.fields.damage7D0,s.fields.damage7D8),0.f,1.f);
    pod.laps=lap.state.vehicleCC8;
    pod.lineNode=navigation.reset.vehicleC80;pod.linePrevious=navigation.vehicleC84;
    pod.steer=s.bodies.main.controls.player.raw.values[0];
    if(lap.timingInitialized){
        pod.lapSeconds=lap.timing.timeCB0;pod.raceSeconds=lap.timing.timeCB8;pod.bestLapSeconds=lap.timing.bestLapCB4;
        pod.lapTimeCount=std::min<std::uint32_t>({pod.laps,agent::lapCapacity,static_cast<std::uint32_t>(std::size(lap.timing.lapTimesCC0))});
        for(std::uint32_t i=0;i<pod.lapTimeCount;++i)pod.lapTimes[i]=lap.timing.lapTimesCC0[i];
    }
    agent::publish(slot,pod);
}

struct RaceView {bool paused=false,resultsReady=false,resultsReplay=false;};

// Before each poll of the race loop. serial changes with every loaded or
// restarted race; the racing line is copied once for each.
template<class Names>
inline void publishRace(std::uint64_t serial,const char* course,const race_session50HM::SessionRows& race,
    const Names& names,const common_track50CR::NavigationStorage* navigation,const RaceView& view) {
    using P=race_session50HM::Phase;
    agent::Race out;
    out.serial=serial;copyText(out.course,course);
    out.phase=race.phase==P::Countdown?agent::Phase::countdown:race.phase==P::Racing?agent::Phase::racing:
        race.phase==P::Complete?agent::Phase::complete:agent::Phase::none;
    out.countdownSeconds=race.countdownRemaining;out.raceSeconds=race.raceSeconds;
    out.lapTarget=race.config.lapTarget;
    out.racerCount=std::min<std::uint32_t>(race.racerCount,static_cast<std::uint32_t>(agent::podCapacity));
    out.paused=view.paused;out.resultsReady=view.resultsReady;out.resultsReplay=view.resultsReplay;
    out.playerFinished=race.racers[0].finished;
    for(std::uint32_t r=0;r<out.racerCount;++r){
        const auto& from=race.racers[r];auto& row=out.rows[r];
        if(r<names.size())copyText(row.name,names[r].c_str());
        row.place=from.place;row.finished=from.finished;row.finishPlace=from.finishPlace;row.finishSeconds=from.finishSeconds;
        row.retired=from.retirementCD4;
        if(r<rr::game::nativeDestroyedRacers50PD.size()){
            const auto& wreck=rr::game::nativeDestroyedRacers50PD[r];
            row.wrecked=wreck.destroyed;row.limping=wreck.limping;row.wreckedBy=wreck.attackerD30;
        }
    }
    if(agent::lineSerial()!=serial&&navigation&&navigation->ai.count&&navigation->ai.nodes.data()){
        const auto& graph=navigation->ai;
        const auto* gates=graph.gatesPrepared?graph.gates.data():nullptr;
        const auto* metadata=graph.metadataBound?graph.metadata.data():nullptr;
        std::vector<agent::LineNode> line(graph.count);
        for(std::uint32_t n=0;n<graph.count;++n){
            const auto& node=graph.nodes.data()[n];auto& to=line[n];
            for(unsigned i=0;i<3;++i)to.position[i]=node.position[i];
            to.nextCount=std::min<std::uint32_t>(node.nextCount,static_cast<std::uint32_t>(agent::nextCapacity));
            for(std::uint32_t i=0;i<to.nextCount;++i)to.next[i]=node.next[i];
            if(gates){to.left=gates[n].left54;to.right=gates[n].right58;}
            if(metadata){to.speedLimit=metadata[n].speedLimit5C;to.toFinish=metadata[n].distanceToFinish60;}
        }
        agent::publishLine(serial,line.data(),line.size(),graph.trackLength3C);
    }
    agent::publish(out);
}
}
