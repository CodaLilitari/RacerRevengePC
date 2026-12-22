#pragma once
// AGENT HOOKS (CodaLilitari fork only): the menu half of agent_state50ra.h.
// Copies what the current menu screen shows; presses nothing, changes nothing.
#include "../../platform/linux/native/agent_bridge50ra.h"
#include "../../platform/linux/native/original_ui_frontend50kg.h"
#include "../../src/assets/dlc_registry50dl.h"
#include "../../src/game/dlc_course_entries50dl.h"
#include "../../src/game/dlc_rider_entries50dl.h"
#include "agent_state50ra.h"
#include "original_ui_capture_navigation50la.h"

namespace agent_state50RA {
// The same open-and-idle tests the unattended routes use, for every screen.
inline bool settledScreen(const rr::platform::OriginalUiFrontendSnapshot50KG& s) noexcept {
    if(original_ui_capture_navigation50LA::Route::settled(s)||original_ui_capture_navigation50LA::HallRoute::settled(s)||
       original_ui_capture_navigation50LA::TournamentRoute::settledPublic(s))return true;
    const auto& t=s.transition;
    const bool idle=s.prepared&&s.active&&!s.faulted&&!s.quitRequested&&s.frameSubmitted&&!s.deferredQueue&&t.bound&&
        !t.initialRestartPending&&!t.applicationRequestQueued&&
        t.lifecycle==rr::game::OriginalUiTransitionLifecycle50KG::idle&&t.phase==rr::game::OriginalUiTransitionPhase50KG::none&&
        s.route.screen==t.current.screen&&s.route.page==t.current.page;
    if(!idle)return false;
    const auto open=[](const rr::game::OriginalUiApertureSnapshot50KG& a){
        return a.bound&&a.inputEnabled268&&a.state==rr::game::OriginalUiApertureState50KG::open;};
    if(s.route.screen==12)return s.options.pageShown&&s.options.inputContainerShown&&open(s.options.aperture); // pages 2..5
    if(s.route.screen==7||s.route.screen==10)
        return (s.winBound||s.unlockBound)&&s.screenPageShown&&s.screenInputShown&&open(s.screenAperture);
    if(s.route.screen==13)return s.garageLoaded&&s.garageTargetPublished&&s.garageRootReturned&&open(s.garageAperture);
    return false;
}
inline void publishMenu(const rr::platform::OriginalUiFrontendSnapshot50KG& s,std::int32_t row,std::int32_t slot,
    std::uint32_t mode,bool dialog) {
    agent::Menu out;
    out.screen=s.route.screen;out.page=s.route.page;out.settled=settledScreen(s);
    out.row=row;out.slot=slot;out.mode=mode;out.dialog=dialog||s.course.popupEnabled438;
    out.rider=s.rider.rider4C4;out.addonRider=rr::game::dlc50DL::highlightedAddonRider();
    if(out.addonRider)for(std::size_t i=0;i<rr::game::dlc50DL::addonRiderCount();++i)
        if(const auto* pod=rr::game::dlc50DL::addonRiderAt(i);pod&&pod->number==out.addonRider)copyText(out.addonRiderKey,pod->key.c_str());
    out.course=s.course.selectedCourse44;out.addonCourse=rr::game::dlc50DL::highlightedAddonCourse();
    if(rr::assets::dlc50DL::CourseRow stock;rr::assets::dlc50DL::courseRow(out.course,stock)&&!stock.addon)
        copyText(out.courseCode,stock.code.c_str());
    if(out.addonCourse)for(std::size_t i=0;i<rr::game::dlc50DL::addonCourseCount();++i)
        if(const auto* c=rr::game::dlc50DL::addonCourseAt(i);c&&c->number==out.addonCourse){
            copyText(out.addonCourseKey,c->key.c_str());copyText(out.courseCode,c->code.c_str());}
    out.laps=s.course.laps14EC;out.entrants=s.course.entrants14F0;out.raceType=s.course.subtypeSlot14F4;
    out.courseRow=s.course.controllerGroup;
    agent::publish(out);
}
}
