#include "../../../src/game/host_time_source50ra.h"
#include "../../../src/game/original_options_mutation_interlock50kg.h"
#include "original_ui_garage_draw_contribution50kg.h"
#include "original_ui_garage_session50kg.h"
#include "original_ui_shared_dialogs50kg.h"
#include "original_ui_win_session50pd.h"
#include "original_ui_unlock_session50pd.h"
#include "../../../src/game/original_ui_unlock_models50pd.h"
#include "../../../tests/native/original_ui_main_entry50kg.h"
#include "../../../tests/native/original_race_display_lifetime50la.h"
// Source-reviewed bounded Course/Tournament integration; runtime acceptance is pending.
#include "original_ui_frontend50kg.h"
#include "original_ui_pause_course_origin50la.h"
#include "original_ui_overlay_text_storage50kg.h"
#include "original_ui_memory_card_constructor50kg.h"
#include "original_save_profile_owner50kg.h"
#include "original_save_native_read_stage50kg.h"
#include "../../../src/game/original_ui_controls_controller50kg.h"
#include <thread>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <algorithm>
#include "../../../src/assets/original_ui_course_background50kg.h"
#include <new>
#include <limits>
#include <utility>

namespace rr::platform {
namespace {
bool riderCanConfirm(const OriginalUiRiderProfileOwner50KG& profile,std::uint32_t rider) noexcept {
    OriginalUiRiderProfileOwner50KG::RiderSelectionFacts facts;
    return profile.riderSelectionFacts(rider,facts)&&facts.unlock10FAC!=0;
}
using Status=OriginalUiFrontendStatus50KG;
using Diagnostic=OriginalUiFrontendDiagnostic50KG;
using Route=game::OriginalUiTransitionRoute50KG;
using Life=game::OriginalUiTransitionLifecycle50KG;
using Phase=game::OriginalUiTransitionPhase50KG;
using Transition=game::OriginalUiTransitionStatus50KG;
using Admission=game::OriginalUiTransitionAdmission50KG;
using MainStatus=OriginalUiMainSessionStatus50KG;
using OptionsStatus=OriginalUiOptionsSessionStatus50KG;
using HallStatus=OriginalUiHallSessionStatus50KG;
using RiderStatus=OriginalUiRiderSessionStatus50KG;
using CourseStatus=OriginalUiCourseSessionStatus50KG;
using TournamentStatus=OriginalUiTournamentSessionStatus50KG;
using WinStatus=OriginalUiWinSessionStatus50PD;
using UnlockStatus=OriginalUiUnlockSessionStatus50PD;
using UnlockNext=game::OriginalUiUnlockNext50PD;
// UIWin's menu-audio leaves on the frontend's sole Main transport. Each
// method forwards to exactly one OriginalUiMainAudio50KG operation.
class WinAudioAdapter50PD final : public OriginalUiWinAudio50PD {
public:
    explicit WinAudioAdapter50PD(std::shared_ptr<OriginalUiMainAudio50KG> a) noexcept:audio_(std::move(a)){}
    bool winMenuReady() const noexcept override {return audio_&&audio_->winMenuReady();}
    bool canStartSong234880(std::uint32_t song) const noexcept override {return audio_&&audio_->canStartWinSong234880(song);}
    bool startSong234880(std::uint32_t song) noexcept override {return audio_&&audio_->startWinSong234880(song);}
    bool canFadeMusic234440() const noexcept override {return audio_&&audio_->canFadeWinMusic234440();}
    bool fadeMusic234440(float seconds) noexcept override {return seconds==1.f&&audio_&&audio_->fadeWinMusic234440();}
    // 292360(UImgr+40,1,1,0): UIEVENTS select (event1), then 267BE0.
    bool canPlaySelect292360() const noexcept override {return audio_&&audio_->canPlayMenuEffect(1);}
    bool playSelect292360() noexcept override {return audio_&&audio_->playMenuEffect(1);}
    void pause(bool value) noexcept override {if(audio_)audio_->pause(value);}
    bool update(float seconds) noexcept override {return audio_&&audio_->update(seconds);}
    const OriginalUiMainAudio50KG* transport() const noexcept {return audio_.get();}
private:
    std::shared_ptr<OriginalUiMainAudio50KG> audio_;
};
// Default-unlocked Rider -> Course -> Back, with the shared audio owner.
// Native race requests admit only the independently owned 2/4/10/11/12/15/19/20 domain.
// Real archive, profile, popup visibility and resource predicates remain required.
constexpr bool boundedCourseAdmissionEnabled=true;
Status result(Diagnostic& d,Status s,std::uint32_t pc=0) noexcept {d.status=s;d.sourcePC=pc;return s;}
bool same(Route a,Route b) noexcept {return a.screen==b.screen&&a.page==b.page;}
bool archive(const std::shared_ptr<const assets::OriginalUiArchive50KG>& a,assets::OriginalUiArchiveId50KG id) noexcept {
    return a&&a->loaded()&&a->identity()==assets::originalUiArchiveIdentity50KG(id);
}
bool sameProfile(const OriginalUiMainProfile50KG& a,const OriginalUiMainProfile50KG& b) noexcept {
    return a.known==b.known&&a.mode34==b.mode34&&a.previousMode38==b.previousMode38&&a.savedSlot6E0==b.savedSlot6E0&&
        a.availability11018==b.availability11018&&a.flags11054==b.flags11054&&a.playerBits1125C==b.playerBits1125C;
}
bool sameMainDecision(const game::OriginalUiMainDecision50KG& a,const game::OriginalUiMainDecision50KG& b) noexcept {
    return a.action==b.action&&a.selectedSlot==b.selectedSlot&&a.originalGameMode==b.originalGameMode&&
        a.originalPlayerBits==b.originalPlayerBits&&a.routeArgument==b.routeArgument&&a.targetScreen==b.targetScreen&&a.sourcePC==b.sourcePC;
}
bool sameRouteProposal(const game::OriginalUiRouteDecision50KG& a,const game::OriginalUiRouteDecision50KG& b) noexcept {
    const auto& x=a.request;const auto& y=b.request;
    if(a.profileProposalComplete!=b.profileProposalComplete||a.selectedSlot!=b.selectedSlot||a.selectedRider!=b.selectedRider||
       a.inputPC!=b.inputPC||x.kind!=y.kind||x.sourceScreen!=y.sourceScreen||x.sourcePage!=y.sourcePage||
       x.targetScreen!=y.targetScreen||x.targetPage!=y.targetPage||x.sourcePC!=y.sourcePC||
       a.profileChanges.count!=b.profileChanges.count||a.profileChanges.count>a.profileChanges.values.size())return false;
    for(std::size_t i=0;i<a.profileChanges.count;++i){const auto& p=a.profileChanges.values[i];const auto& q=b.profileChanges.values[i];
        if(p.field!=q.field||p.operation!=q.operation||p.value!=q.value||p.replaceMask!=q.replaceMask||p.sourcePC!=q.sourcePC)return false;}
    return true;
}
struct Operation {
    bool& flag;explicit Operation(bool& f) noexcept:flag(f){flag=true;}
    ~Operation(){flag=false;}
};
bool optionsBackShape(const game::OriginalUiRouteDecision50KG& d) noexcept {
    const auto& r=d.request;
    if(r.kind!=game::OriginalUiRouteKind50KG::changeScreen||r.sourceScreen!=12||r.sourcePage!=1||
        r.targetScreen!=4||r.targetPage!=1||r.sourcePC!=0x1F99A4||d.inputPC!=0x1F9640||
        !d.profileProposalComplete||d.selectedSlot<1||d.selectedSlot>6||d.selectedRider!=-1||d.profileChanges.count!=1)return false;
    const auto& p=d.profileChanges.values[0];
    return p.field==game::OriginalUiProfileField50KG::optionsSlot6E4&&p.operation==game::OriginalUiProfileWrite50KG::word&&
        p.value==d.selectedSlot&&p.replaceMask==0xFFFFFFFFu&&p.sourcePC==0x1F9994;
}
bool optionsHallShape(const game::OriginalUiRouteDecision50KG& d,std::uint32_t mode) noexcept {
    const auto& r=d.request;using F=game::OriginalUiProfileField50KG;
    if(r.kind!=game::OriginalUiRouteKind50KG::changeScreen||r.sourceScreen!=12||r.sourcePage!=1||
       r.targetScreen!=11||r.targetPage!=1||r.sourcePC!=0x1F98C8||d.inputPC!=0x1F9640||
       !d.profileProposalComplete||d.selectedSlot!=4||d.selectedRider!=-1||d.profileChanges.count!=(mode==5?1u:3u))return false;
    const auto word=[&](std::size_t i,F field,std::uint32_t value,std::uint32_t pc){const auto& w=d.profileChanges.values[i];
        return w.operation==game::OriginalUiProfileWrite50KG::word&&w.field==field&&w.value==value&&w.replaceMask==0xffffffffu&&w.sourcePC==pc;};
    return (mode==5||(word(0,F::previousMode38,mode,0x17DE64)&&word(1,F::mode34,5,0x17DE6C)))&&
        word(mode==5?0:2,F::optionsSlot6E4,4,0x1F9940);
}
bool optionsPageShape(const game::OriginalUiRouteDecision50KG& d) noexcept {
    if(game::originalUiGameOptionsAcceptShape50KG(d)||game::originalUiControlsReturnShape50KG(d)||game::originalUiMemoryCardReturnShape50KG(d)||game::originalUiCreditsReturnShape50KG(d))return true;
    const auto& r=d.request;
    if(r.kind!=game::OriginalUiRouteKind50KG::changePage||r.sourceScreen!=12||r.targetScreen!=12||
        !d.profileProposalComplete||d.selectedRider!=-1||d.profileChanges.count!=1)return false;
    const auto& p=d.profileChanges.values[0];
    if(p.operation!=game::OriginalUiProfileWrite50KG::word||p.value!=d.selectedSlot||p.replaceMask!=0xFFFFFFFFu)return false;
    if(r.sourcePage==1&&(r.targetPage>=2&&r.targetPage<=6))
        return d.inputPC==0x1F9640&&d.selectedSlot==(r.targetPage>=5?r.targetPage:r.targetPage-1)&&
            r.sourcePC==(r.targetPage==2?0x1F96FCu:r.targetPage==3?0x1F9744u:r.targetPage==5?0x1F98F4u:r.targetPage==6?0x1F9910u:0x1F9898u)&&
            p.field==game::OriginalUiProfileField50KG::optionsSlot6E4&&p.sourcePC==0x1F9940;
    // Cancel's one store remains distinct from the source Accept transaction.
    return r.sourcePage==4&&r.targetPage==1&&d.inputPC==0x1F50F0&&d.selectedSlot>=1&&d.selectedSlot<=8&&
        r.sourcePC==0x1F51D8&&p.field==game::OriginalUiProfileField50KG::optionsGroup6E8&&p.sourcePC==0x1F51C8;
}
}
bool OriginalUiPauseCourseOrigin50LA::bindSession(const OriginalUiCourseSession50KG& session)noexcept {
    if(session_||entryCommitted_||!root_||!frontend_||preimage_.mode34!=0||
       preimage_.generation==std::numeric_limits<std::uint64_t>::max())return false;
    // Bind once even if a subsequent resource step fails. A failed receiver
    // cannot donate this origin to another Course or manufacture a retry.
    session_=&session;return current(session);
}
bool OriginalUiPauseCourseOrigin50LA::current(const OriginalUiCourseSession50KG& session)const noexcept {
    return root_&&frontend_&&session_==&session&&!entryCommitted_&&preimage_.mode34==0&&
        frontend_->materialApplicationOwner==root_&&frontend_->coordinator.courseSession()==&session&&
        root_->nativePauseCourseOriginCurrent50LA(*this,session);
}
bool OriginalUiPauseCourseOrigin50LA::commitEntry(const OriginalUiCourseSession50KG& session,
    OriginalUiRiderProfileStamp50KG before,OriginalUiRiderProfileStamp50KG after)noexcept {
    if(session_!=&session||entryCommitted_||before.mode34!=0||after.mode34!=0||
       before.mode34!=preimage_.mode34||before.generation!=preimage_.generation||
       before.generation==std::numeric_limits<std::uint64_t>::max()||after.generation!=before.generation+1)
        return false;
    entryCommitted_=true;return true;
}
struct OriginalUiFrontend50KG::Storage {
    // Private genuine Pause origin applies only to this initial Course owner.
    // It is never consulted after entry commit or after request retirement.
    std::shared_ptr<OriginalUiPauseCourseOrigin50LA> nativePauseCourseOrigin;
    // Retired race's 17DE10(App,6,13,1) receiver: Garage13 is this lifetime's
    // FIRST manager. garageRestoration then holds a session-less Main bank
    // (renderer creation bank, 1B7BD0 popup source and Garage-exit restore).
    const ::original_main_entry50KG::Application* nativeGarageRoot=nullptr;
    OriginalUiRiderProfileStamp50KG nativeGarageStamp{};
    // Retired race's 17DE10(App,6,11|7|10,1) receiver: Hall (tournament mode),
    // Win or Unlock is this lifetime's FIRST manager. raceReturnBoot is the
    // session-less Main bank that boots the shared dialogs/dispatcher
    // (1B7BD0) exactly as the Garage-first lifetime does; it is released once
    // the first screen's own bank is bound. A later Garage13 keeps the
    // retiring screen's bank as garageRestoration, as Tournament->Garage does.
    const ::original_main_entry50KG::Application* nativeRaceReturnRoot=nullptr;
    Route nativeRaceReturnRoute{};
    OriginalUiRiderProfileStamp50KG nativeRaceReturnStamp{};
    std::uint32_t nativeRaceReturnMode=2; // P+34 at the 1AB5BC request: 2 Tournament, 0 Free Play.
    struct Manager;
    std::unique_ptr<Manager> raceReturnBoot;
    std::shared_ptr<WinAudioAdapter50PD> winAudio;
    struct Manager {
        Storage* owner=nullptr;
        // Cold screen identity, never used as a replacement for the manager's
        // authoritative current/requested page after initial activation.
        Route initialRoute{};
        std::shared_ptr<OriginalUiMainDrawResources50KG> mainResources;
        std::shared_ptr<OriginalUiOptionsDrawResources50KG> optionsResources;
        std::shared_ptr<OriginalUiHallDrawResources50KG> hallResources;
        std::shared_ptr<OriginalUiRiderDrawResources50KG> riderResources;
        std::shared_ptr<OriginalUiCourseDrawResources50KG> courseResources;
        std::shared_ptr<OriginalUiCourseHologramDraw50KG> courseHolograms;
        std::shared_ptr<OriginalUiTournamentCareerResources50KG> tournamentResources;
        std::shared_ptr<OriginalUiTournamentWidgetResources50KG> tournamentWidgets;
        std::shared_ptr<const assets::OriginalUiImageBank50KG> publishedTournamentBank;
        std::shared_ptr<const game::OriginalUiTournamentPredecessorInventory50KG> tournamentPredecessor;
        std::shared_ptr<const assets::OriginalUiImageBank50KG> publishedCourseBank;
        std::shared_ptr<const OriginalUiTournamentRouteProposal50KG> tournamentCourseOrigin;
        std::shared_ptr<assets::OriginalUiRiderStatAssets50KG> riderStats;
        std::shared_ptr<assets::OriginalUiRiderBinderAssets50KG> riderBinder;
        std::shared_ptr<const assets::OriginalUiImageBank50KG> publishedRiderBank;
        std::vector<MaterialTextureSampler50EB> gpuSamplers;
        std::shared_ptr<MaterialTextureGl50EB> gpu;
        std::shared_ptr<MaterialTextureGl50EB> riderStagedGpu,riderRetiredGpu;
        std::shared_ptr<OriginalUiRiderResidentPool50KG> riderPool;
        OriginalUiRiderTextureValidation50KG riderValidation;
        std::uint64_t publication=0;
        std::shared_ptr<game::OriginalUiTransitionOwner50KG> transition;
        std::unique_ptr<OriginalUiMainSession50KG> main;
        std::unique_ptr<OriginalUiOptionsSession50KG> options;
        std::unique_ptr<OriginalUiHallOfFameSession50KG> hall;
        std::unique_ptr<OriginalUiRiderSession50KG> rider;
        std::unique_ptr<OriginalUiCourseSession50KG> course;
        std::unique_ptr<OriginalUiTournamentSession50KG> tournament;
        std::shared_ptr<OriginalUiWinDrawResources50PD> winResources;
        std::unique_ptr<OriginalUiWinSession50PD> win;
        std::shared_ptr<OriginalUiUnlockDrawResources50PD> unlockResources;
        std::unique_ptr<OriginalUiUnlockSession50PD> unlock;
        bool winRetired=false,unlockRetired=false;
        // Garage13 requested by Hall/Win/Unlock (not Tournament): the exact
        // source session and its proposal serial, as garageOrigin is for 9/1.
        const void* garageOriginSource=nullptr;std::uint64_t garageOriginSerial=0;
        // Manager13 is the actual counted Root Session, not a synthetic
        // Transition owner or an immutable SourceFrame recipe.
        std::shared_ptr<OriginalUiGarageSession50KG> garage;
        OriginalUiTournamentRouteProposal50KG garageOrigin{};
        bool garageResourcesPrepared=false,garageEntryAttempted=false,garageRetired=false;
        // Session-less Main CPU/GPU bank for a Garage-first lifetime. Never
        // active, never bound to a Transition; only a renderer/popup owner.
        bool garageBoot=false;
        std::shared_ptr<const OriginalUiGarageSession50KG> garageReturnOrigin;
        bool riderRetired=false,optionsRetired=false,hallRetired=false,mainRetired=false,tournamentRetired=false;
        // Owned by this SAME logical Manager, never a parallel source manager.
        // Only host preparation: the parsed DAT is the controller's existing
        // preserveInOrder object, pinned by these exact resources/archive.
        struct OptionsNativeInputs {
            const ::original_main_entry50KG::Application* issuer=nullptr;
            Manager* manager=nullptr;Storage* frontend=nullptr;
            const OriginalUiOptionsSession50KG* session=nullptr;
            const game::OriginalUiOptionsMenuWidgets50KG* widgets=nullptr;
            const assets::OriginalUiDat50KG* dat=nullptr;
            game::OriginalApplicationAnimationClockView50KG lifetime;
            std::shared_ptr<game::OriginalUiEntityScope50KG> scope;
            std::shared_ptr<game::OriginalApplicationEntities50LA> entities;
            std::shared_ptr<::original_main_entry50KG::Video> video;
            std::shared_ptr<assets::OriginalStandardMaterialDomain50LA> domain;
            std::shared_ptr<const assets::OriginalStandardMaterialContext50LA> context;
            std::shared_ptr<assets::OriginalApplicationFonts50LA> fonts;
            std::shared_ptr<assets::OriginalApplicationLocalization50KG> localization;
            std::shared_ptr<const assets::OriginalUiArchive50KG> archive;
            std::shared_ptr<OriginalUiOptionsDrawResources50KG> resources;
            // Actual owner storage, still before any source manager/Camera or
            // bank effect. Neither is published to Entity or provider tables.
            std::shared_ptr<game::OriginalFrontendCameraCold50LA> cameraStorage;
            std::shared_ptr<assets::OriginalStandardArchiveProvider50LA> provider;
            std::unique_ptr<assets::OriginalStandardArchiveProvider50LA::Mount> bankStorage;
            std::unique_ptr<game::OriginalUiEntityScope50KG::OptionsConstruction> construction;
            // Declared later: its native rollback precedes construction release.
            std::unique_ptr<::original_main_entry50KG::Video::OptionsModeEffect> videoEffect;
            std::unique_ptr<OriginalOptionsMutationInterlock50KG> viewportReservation;
            std::shared_ptr<::original_main_entry50KG::RaceDisplayLifetime50LA> viewportDisplay;
            // Actual prior selection from this SAME Display/App330, never a
            // caller-selected Camera or a copied scene. Null remains genuine null.
            std::shared_ptr<game::OriginalFrontendCameraCold50LA> viewportPriorCamera;
            bool viewportZoomAttempted=false,viewportZoomCompleted=false;
            std::uint8_t viewportDrainPhase=0,viewportCallbackCount=0;
            bool viewportSelected=false,viewportSelectionRetired=false;
            bool viewportDrainFailed=false;
            std::uint64_t viewportDrainGeneration=0;
            bool viewportReservationCurrent()const noexcept {
                return viewportReservation&&viewportDisplay&&viewportReservation->current(&video->host)&&
                    viewportDisplay->video_==video&&viewportDisplay->optionsViewportPinnedCurrent50KG(
                        viewportSelected?cameraStorage:viewportPriorCamera)&&
                    (!viewportPriorCamera||viewportDisplay->frontendLoadingCameraLifetime50LA(viewportPriorCamera))&&
                    (viewportSelected||viewportDisplay->frontendPriorViewportCurrent50LA(viewportPriorCamera));
            }
            bool constructionAbortCurrent()const noexcept {
                if(!overlayStorageAbortCurrent())return false;
                if(viewportReservation&&!viewportReservationCurrent())return false;
                if(construction&&construction->cameraAcquired_&&
                   (!cameraStorage||construction->cameraOwner_!=cameraStorage.get()||
                    construction->camera2B0_!=&cameraStorage->entity_||
                    !cameraStorage->unpublishedAbortCurrent(issuer,entities,viewportSelected)))return false;
                if(viewportSelected&&!viewportSelectionRetired&&
                   (!viewportReservation||viewportCallbackCount!=2||viewportDrainPhase!=2||!viewportZoomCompleted))return false;
                if(videoEffect&&videoEffect->pending())return construction&&
                    construction->registrationCurrent()&&videoEffect->effectCurrent();
                return !construction||!construction->pending()||construction->acquiredCurrent();
            }
            bool abortConstructionNative()noexcept {
                if(!constructionAbortCurrent())return false;
                if(!abortOverlayStorageNative())return false;
                std::shared_ptr<::original_main_entry50KG::RaceDisplayLifetime50LA> retiredViewport;
                if(viewportReservation){
                    // Native cancellation drops only this reservation/pin. Drain
                    // generations, poison and Camera counters remain history.
                    if(!viewportReservation->release(&video->host))return false;
                    // Native rollback restores the exact preflighted App330
                    // prior owner (or genuine null) only if Options replaced it.
                    // This is NOT source115690; its reached zoom writes survive.
                    if(viewportSelected){viewportDisplay->selectFrontendCamera26F940(viewportPriorCamera);viewportSelectionRetired=true;}
                    viewportDisplay->unpin();retiredViewport=std::move(viewportDisplay);viewportReservation.reset();
                    viewportPriorCamera.reset(); //Restored Display/process330 own it; closed Options keeps no borrower.
                    // Keep the old Display alive outside the entire native store interval.
                }
                if(construction&&construction->cameraAcquired_){
                    if(!cameraStorage->abortUnpublished236180(issuer,entities,viewportSelected).okay())return false;
                    construction->cameraAcquired_=false;
                    // Preserve the historical source2B0 pointer and owner.
                    construction->phase_=game::OriginalUiEntityScope50KG::OptionsConstruction::Phase::nativeCameraAborted;
                }
                if(videoEffect&&!videoEffect->abortNative())return false;
                return !construction||construction->abortNative().okay();
            }
            ~OptionsNativeInputs()noexcept {
                // Aggregate native abort must run before member destruction:
                // acquired Camera, then Video effect, then manager registration.
                if(!abortConstructionNative())std::terminate();
            }
            // Native pre-counted source owners, not copies of Widgets' rendering
            // projection. Only this SAME OptionsNativeInputs may allocate/use them.
            static bool inertComponent(const game::OriginalWreckComponent50LA& c)noexcept {
                return !c.reference00&&!c.sessionGeneration&&!c.objectKey&&!c.nativeEffectControlId&&
                    c.kind==game::OriginalWreckComponentKind50LA::unbound&&!c.previous10&&!c.next14&&
                    !c.firstChild18&&!c.parent1C&&!c.mask20&&!c.descendants24&&!c.category28&&!c.flags29;
            }
            struct Row;
            struct OptionsTextOverlayStorage {
                const OptionsNativeInputs* const inputs;
                const Row* const row;
                const std::thread::id thread=std::this_thread::get_id();
                game::OriginalWreckComponent50LA entity;
                OriginalUiTextOverlayFields50KG fields;
                // No ScreenText30 or Font34 acquisition occurs in storage prep.
                // Later29CA40 must own those actual payloads before publishing them.
                bool sourceConstructed=false,sourcePublished=false;
                OptionsTextOverlayStorage(const OptionsNativeInputs* i,const Row* r)noexcept:inputs(i),row(r){}
                bool inert()const noexcept {
                    return thread==std::this_thread::get_id()&&!sourceConstructed&&!sourcePublished&&inertComponent(entity);
                }
                ~OptionsTextOverlayStorage()noexcept {if(!inert())std::terminate();}
            };
            struct OptionsOverlayTextStorage {
                const OptionsNativeInputs* const inputs;
                const Row* const row;
                const std::thread::id thread=std::this_thread::get_id();
                OriginalUiOverlayTextFields50KG fields;
                std::unique_ptr<OptionsTextOverlayStorage> firstLine;
                bool sourceConstructed=false,sourcePublished=false;
                OptionsOverlayTextStorage(const OptionsNativeInputs* i,const Row* r)noexcept:inputs(i),row(r){}
                bool inert()const noexcept {
                    return thread==std::this_thread::get_id()&&!sourceConstructed&&!sourcePublished&&
                        inertComponent(fields.entity)&&!fields.manager30&&!fields.lines60&&!fields.lineCount168&&
                        (!firstLine||(firstLine->inputs==inputs&&firstLine->row==row&&firstLine->inert()));
                }
                ~OptionsOverlayTextStorage()noexcept {if(!inert())std::terminate();}
            };
            struct Row {
                std::string sectionName;
                std::uint16_t authoredId=0;
                const assets::OriginalUiDatSection50KG* source=nullptr;
                // Raw authored presence/value/order stays in the retained DAT.
                // Missing sections/keys remain missing, not invented defaults.
                std::array<const assets::OriginalUiDatValue50KG*,5> fields{};
                // Safe backing is NOT a source-null entry or constructed Widget.
                const game::OriginalWreckComponent50LA* publishedWidget=nullptr;
                bool sourceSlotKnown=false;
                std::unique_ptr<OptionsOverlayTextStorage> overlayStorage;
            };
            const std::array<std::string,5> fieldNames{{"Type","TextID","FontName","MaterialName","OnTop"}};
            std::array<Row,357> orderedRows{};
            std::int32_t authoredWidgetCount=0; // Input, NOT source count158.
            std::size_t overlayStorageCursor=0; // Input scan cursor, NEVER source count158.
            bool overlayStorageAttempted=false,overlayStorageRetired=false;
            bool overlayStorageAbortCurrent()const noexcept {
                for(const auto& row:orderedRows){
                    if(!row.overlayStorage)continue;
                    if(row.sourceSlotKnown||row.publishedWidget||row.overlayStorage->inputs!=this||
                       row.overlayStorage->row!=&row||!row.overlayStorage->inert())return false;
                }
                return true;
            }
            bool abortOverlayStorageNative()noexcept {
                if(!overlayStorageAbortCurrent())return false;
                // Preflight every owned row before changing any. Release native
                // line candidate before outer, reverse input order, no1413E0.
                for(std::size_t i=orderedRows.size();i>0;--i){
                    auto& owner=orderedRows[i-1].overlayStorage;
                    if(owner){owner->firstLine.reset();owner.reset();}
                }
                if(overlayStorageAttempted)overlayStorageRetired=true;
                return true; // Preserve scan/attempt history; no source table exists.
            }
            // Constructor and Camera acquisition are represented by their
            // actual owners, never duplicate readiness flags. Bank, tables
            // and containing-page publication are still unimplemented.
            bool bankAdmitted=false;
            bool name194Known=false,lights29CKnown=false,widgets154Known=false,pages144Known=false;
            bool sourceCount158Known=false,caller394Stored=false;
            bool disposable()const noexcept {
                if(!overlayStorageAbortCurrent())return false;
                if(bankAdmitted||name194Known||lights29CKnown||
                   widgets154Known||pages144Known||sourceCount158Known||caller394Stored)return false;
                if((construction&&construction->pending())||(videoEffect&&videoEffect->pending()))return false;
                if(cameraStorage&&!cameraStorage->nativeStorageDisposable(issuer,entities))return false;
                if(bankStorage&&(!provider||!provider->preparedUiMountCurrent(*bankStorage,archive)))return false;
                for(const auto& row:orderedRows)if(row.sourceSlotKnown||row.publishedWidget)return false;
                return true;
            }
        };
        std::unique_ptr<OptionsNativeInputs> optionsNativeInputs;
        Route currentRoute() const noexcept {
            return transition&&transition->snapshot().bound?transition->snapshot().current:initialRoute;
        }
        bool ownsRoute(Route route) const noexcept {
            if(garage)return same(route,{13,1})&&same(initialRoute,{13,1});
            if(win)return route.screen==initialRoute.screen&&win->ownsPreparedPage(route.page);
            if(unlock)return route.screen==initialRoute.screen&&unlock->ownsPreparedPage(route.page);
            return route.screen==initialRoute.screen&&
                (main?same(route,{4,1}):options?options->ownsPreparedPage(route.page):hall?hall->ownsPreparedPage(route.page):rider?rider->ownsPreparedPage(route.page):course?course->ownsPreparedPage(route.page):tournament&&tournament->ownsPreparedPage(route.page));
        }
        const assets::MaterialTextureAssets50EA* textures() const noexcept {
            if(tournament){const auto bank=publishedTournamentBank?publishedTournamentBank:tournament->bank();return bank&&bank->images()?bank->images()->textures():nullptr;}
            if(course){const auto bank=publishedCourseBank?publishedCourseBank:course->bank();return bank&&bank->images()?bank->images()->textures():nullptr;}
            if(rider){const auto bank=publishedRiderBank?publishedRiderBank:rider->bank();return bank&&bank->images()?bank->images()->textures():nullptr;}
            if(hallResources)return hallResources->textures();
            if(winResources)return winResources->textures();
            if(unlockResources)return unlockResources->textures();
            return mainResources?mainResources->textures():(optionsResources?optionsResources->textures():nullptr);
        }
        bool prepared() const noexcept {
            if(garageBoot)return owner&&!transition&&!main&&!options&&!hall&&!rider&&!course&&!tournament&&!garage&&
                mainResources&&mainResources->loaded()&&gpu&&publication&&textures()&&gpu->initialized()&&
                gpu->validBorrow(owner->cold.textureRequest.context,owner->cold.textureRequest.isCurrent,publication);
            if(garage){
                const auto* frontend=owner?owner->garageDestinationFrontend:nullptr;
                return frontend&&frontend->materialApplicationOwner&&same(initialRoute,{13,1})&&
                    !garageRetired&&!transition&&!gpu&&!main&&!options&&!hall&&!rider&&!course&&!tournament&&
                    frontend->materialApplicationOwner->garageManagerLoadedCurrent(*frontend,*garage);
            }
            if(!owner||!transition||!gpu||!publication||!textures()||!gpu->initialized()||
                !gpu->validBorrow(owner->cold.textureRequest.context,owner->cold.textureRequest.isCurrent,publication))return false;
            if(same(initialRoute,{4,1})&&main&&mainResources&&!options&&!optionsResources){
                const auto s=main->snapshot();return s.bound&&!s.faulted&&!s.quitRequested&&mainResources->loaded()&&
                    main->externalLifecycleOwner()==transition.get()&&mainResources->exitText()&&mainResources->exitText()->prepared();
            }
            if(same(initialRoute,{12,1})&&options&&optionsResources&&!main&&!mainResources){
                const auto s=options->snapshot();return s.bound&&!s.faulted&&!s.quitRequested&&optionsResources->loaded()&&
                    options->externalLifecycleOwner()==transition.get()&&options->ownsPreparedPage(1)&&
                    optionsResources->exitText()&&optionsResources->exitText()->prepared();
            }
            if(same(initialRoute,{11,1})&&hall&&hallResources&&!main&&!options&&!rider&&!course){
                const auto v=hall->snapshot();return v.bound&&!v.faulted&&!v.quitRequested&&hallResources->loaded()&&
                    hall->externalLifecycleOwner()==transition.get()&&hall->ownsPreparedPage(1)&&
                    hallResources->exitText()&&hallResources->exitText()->prepared();
            }
            if(same(initialRoute,{5,1})&&rider&&riderResources&&riderStats&&riderBinder&&!main&&!options){
                const auto s=rider->snapshot();return s.bound&&!s.faulted&&!s.quitRequested&&riderResources->loaded()&&publishedRiderBank&&
                    rider->externalLifecycleOwner()==transition.get()&&rider->ownsPreparedPage(1)&&
                    rider->canEnterMode(rider->intendedMode())&&riderResources->exitText(0)&&riderResources->exitText(0)->prepared();
            }
            if(same(initialRoute,{6,1})&&course&&courseResources&&courseHolograms&&!main&&!options&&!rider){
                const auto s=course->snapshot();return s.bound&&!s.faulted&&!s.quitRequested&&publishedCourseBank&&
                    courseResources->loaded()&&courseHolograms->loaded()&&course->externalLifecycleOwner()==transition.get()&&
                    course->ownsPreparedPage(1)&&course->canEnterMode(course->intendedMode())&&
                    courseResources->exitText()&&courseResources->exitText()->prepared();
            }
            if(same(initialRoute,{9,1})&&tournament&&tournamentResources&&tournamentWidgets&&!main&&!options&&!hall&&!rider&&!course){
                const auto v=tournament->snapshot();return v.bound&&!v.faulted&&!v.quitRequested&&publishedTournamentBank&&
                    tournamentResources->current()&&tournamentWidgets->loaded()&&tournament->externalLifecycleOwner()==transition.get()&&
                    tournament->ownsPreparedPage(1)&&tournamentWidgets->exitText()&&tournamentWidgets->exitText()->prepared();
            }
            if(same(initialRoute,{7,1})&&win&&winResources&&!main&&!options&&!hall&&!rider&&!course&&!tournament&&!unlock){
                const auto v=win->snapshot();return v.bound&&!v.faulted&&!v.quitRequested&&winResources->loaded()&&
                    win->externalLifecycleOwner()==transition.get()&&win->ownsPreparedPage(1)&&
                    winResources->exitText()&&winResources->exitText()->prepared();
            }
            if(same(initialRoute,{10,1})&&unlock&&unlockResources&&!main&&!options&&!hall&&!rider&&!course&&!tournament&&!win){
                const auto v=unlock->snapshot();return v.bound&&!v.faulted&&!v.quitRequested&&unlockResources->loaded()&&
                    unlock->externalLifecycleOwner()==transition.get()&&unlock->ownsPreparedPage(1)&&
                    unlockResources->exitText()&&unlockResources->exitText()->prepared();
            }
            return false;
        }
        game::OriginalUiApertureSnapshot50KG aperture() const noexcept {
            if(win)return win->snapshot().aperture;if(unlock)return unlock->snapshot().aperture;
            return main?main->snapshot().aperture:options?options->snapshot().aperture:hall?hall->snapshot().aperture:rider?rider->snapshot().aperture:course?course->snapshot().aperture:tournament?tournament->snapshot().aperture:game::OriginalUiApertureSnapshot50KG{};}
        const OriginalUiNativeDraw50KG* draw() const noexcept {if(win)return win->draw();if(unlock)return unlock->draw();return main?main->draw():(options?options->draw():hall?hall->draw():course?course->draw():tournament?tournament->draw():nullptr);}
    };
    OriginalUiFrontendCold50KG cold;
    // The containing native Frontend outlives this coordinator. The actual
    // Application clock is checked before dereferencing its borrowed context.
    ::original_main_entry50KG::Frontend* garageDestinationFrontend=nullptr;
    // Failure text borrows this same retained coordinator, never a local cache
    // diagnostic string. Failed entry retains the coordinator and its custody.
    std::array<char,1024> garageSourceImageFailure{};
    //Native reservation only. It never changes source manager/page state.
    std::shared_ptr<const assets::OriginalNativeTextureUploadBinding50LA> transferResetRequest;

    assets::OriginalUiEnglish50KG english;
    // Callback contexts are Manager objects at stable addresses, not snapshots.
    // Manager owns no parent shared_ptr, so no cross-session ownership cycle.
    std::unique_ptr<Manager> active,pending,retiring;
    // The outgoing Tournament's source objects retire normally. Its immutable
    // bank/GPU stay alive solely for exact renderer restoration on Garage close.
    std::unique_ptr<Manager> garageRestoration;
    enum class GarageOperation : std::uint8_t {none,entry,input,update,submit,retire};
    GarageOperation garageOperation=GarageOperation::none;
    struct GarageCall {
        Storage& s;
        explicit GarageCall(Storage& value,GarageOperation kind)noexcept:s(value){s.inOperation=true;s.garageOperation=kind;}
        ~GarageCall(){s.garageOperation=GarageOperation::none;s.inOperation=false;}
    };
    bool transferResetOuterOperation=false;
    Manager* activating=nullptr;
    Manager* bank=nullptr;
    VehicleWindowGl50DS* renderer=nullptr;
    bool prepared=false,activated=false,faulted=false,quit=false,inOperation=false,closing=false;
    //An actual exclusive native bank borrow, not a source manager-ready flag.
    //The owning Draw restores THIS retained manager bank before release.
    OriginalUiGarageDrawContribution50KG* garageTextureDraw=nullptr;
    std::uint64_t garageTexturePublication=0;bool garageTextureBound=false;
    bool queued=false,frameRendered=false,frameSubmitted=false;
    bool courseLaunchReady=false,courseLaunchTaken=false;
    const std::thread::id courseRetirementThread=std::this_thread::get_id();
    bool riderMoving=false;
    OriginalUiRetainedSource50KN riderOldImage;
    std::int32_t riderWidth=0,riderHeight=0;

    OriginalUiRiderProfileOwner50KG::CourseRaceSelection launchSelection{};
    // This coordinator's current UI-manager lease on the shared APPLICATION
    // object. Cold/pending resource owners never enter or release it.
    bool lightManagerEntered=false;
    const assets::OriginalUiArchiveIdentity50KG* lightManagerUi=nullptr;
    std::uint64_t lightManagerGeneration=0;
    game::OriginalUiApplicationRequest50KG queue{};
    OriginalUiMainRouteProposal50KG mainProposal{};
    OriginalUiOptionsRouteProposal50KG optionsProposal{};
    OriginalUiHallRouteProposal50KG hallProposal{};
    OriginalUiRiderRouteProposal50KG riderProposal{};
    OriginalUiCourseRouteProposal50KG courseProposal{};
    OriginalUiTournamentRouteProposal50KG tournamentProposal{};
    // hallProposal carries a Cross (1E3FC0) request when hallConfirm is set.
    bool hallConfirm=false;
    OriginalUiWinRouteProposal50PD winProposal{};
    OriginalUiUnlockRouteProposal50PD unlockProposal{};
    OriginalUiMainProfile50KG mainProfileProposal{};
    std::uint64_t updates=0,renders=0,submissions=0,switches=0,renderedUpdate=0,submittedUpdate=0;
    Diagnostic failure{};
    Status fault(Diagnostic& d,Status s,std::uint32_t pc=0) noexcept {
        if(!faulted){result(d,s,pc);failure=d;faulted=true;}
        frameRendered=false;frameSubmitted=false;d=failure;return d.status;
    }
    bool ownsLightManager() const noexcept {
        return lightManagerEntered&&cold.lightManager&&lightManagerUi&&lightManagerGeneration&&
            cold.lightManager->activeUiIdentity()==lightManagerUi&&
            cold.lightManager->managerGeneration()==lightManagerGeneration;
    }
    bool enterLightManager(const assets::OriginalUiArchive50KG& source,Diagnostic& d) noexcept {
        if(lightManagerEntered||!cold.lightManager){
            d.lightManager={game::OriginalUiLightManagerLifetimeError50KG::phase,0x1CCD88};return false;
        }
        if(!cold.lightManager->beginUiManager(source,d.lightManager))return false;
        lightManagerUi=source.identity();lightManagerGeneration=cold.lightManager->managerGeneration();
        lightManagerEntered=true;return true;
    }
    bool releaseLightManager(Diagnostic& d) noexcept {
        if(!lightManagerEntered)return true;
        const bool owned=ownsLightManager();
        const bool released=owned&&cold.lightManager->releaseUiManager();
        // If external work broke the lease, do not release another owner's
        // manager or turn unknown history into a fresh absent-cache claim.
        // Native consumers have already drained before this helper is reached.
        if(!released&&cold.lightManager)cold.lightManager->invalidateForUntrackedScene();
        lightManagerEntered=false;lightManagerUi=nullptr;lightManagerGeneration=0;
        if(!released){d.lightManager={game::OriginalUiLightManagerLifetimeError50KG::phase,0x148110};return false;}
        return true;
    }
    bool processReady() const noexcept {
        return cold.lightManager&&cold.lightManager->cacheState()==game::OriginalUiLightCacheState50KG::absentSinceApplicationConstruction&&
            (!lightManagerEntered||ownsLightManager())&&
            cold.profile&&cold.profile->known&&cold.profile->savedSlot6E0>=1&&cold.profile->savedSlot6E0<=5&&
            cold.optionsProfile&&cold.optionsProfile->known&&cold.optionsProfile->savedSlot6E4>=1&&cold.optionsProfile->savedSlot6E4<=6&&
            (!cold.gameSettingsProfile||game::validOriginalUiGameSettingsProfile50KG(*cold.gameSettingsProfile))&&
            cold.application&&cold.application->known&&!(cold.application->globalFlags228&4u)&&cold.application->transportE00==-1&&
            (cold.audioMode==OriginalUiMainAudioMode50KG::muted?!cold.audio:(cold.audio&&cold.audio->ready()));
    }
    bool finishRiderMovement(Diagnostic& d) noexcept {
        if(!riderMoving||!active||(!active->rider&&!active->hall)||(active->rider?bool(active->rider->snapshot().deferred4EC):bool(active->hall->snapshot().deferred1460))||
           !renderer||!cold.riderPresentation||!cold.riderPresentation->available()||!cold.application->clock101A50)return false;
        // Third update1EB534 resumes video,244D60(1)/245090 drains the
        // preceding queued render;25A9C0 runs the effect BEFORE the next draw.
        // Therefore use the previous hidden source, not a newly rendered third
        // frame or a speculative re-render that would advance material state.
        OriginalUiSourceSubmission50KN incoming,completed;
        if(!renderer->originalUiSourceSubmission(incoming,d.renderer)||
           !renderer->completeOriginalUiSource(incoming,completed,d.renderer))return false;
        OriginalUiByteBlend50KO blend;
        if(!renderer->beginOriginalUiByteBlend(riderOldImage,completed,blend,d.renderer))return false;
        auto& clock=*cold.application->clock101A50;
        std::uint32_t alpha=0,step=1;
        for(;;){
            std::uint32_t begin=0,end=0;
            if(!game::sampleHostTimestamp50ID(clock,begin)||!cold.riderPresentation->available()||
               !cold.riderPresentation->waitBeforeSample())return false;
            OriginalUiByteBlendSample50KO sample,done;
            OriginalUiPrivatePublication50KP publication,published;
            if(!renderer->renderOriginalUiByteBlendSample(blend,alpha,sample,d.renderer)||
               !renderer->completeOriginalUiByteBlendSample(sample,done,d.renderer)||
               !renderer->publishOriginalUiByteBlendSample(blend,done,riderWidth,riderHeight,publication,d.renderer)||
               !renderer->completeOriginalUiPrivatePublication(publication,published,d.renderer)||
               !cold.riderPresentation->present(*renderer,published,d.renderer))return false;
            // Genuine alpha128 draw precedes whole-incoming promotion. Borders
            // remain old during samples, including128, exactly as the source.
            const bool finalSample=alpha==128;
            if(!finalSample)alpha=std::min(128u,alpha+step);
            if(!game::sampleHostTimestamp50ID(clock,end))return false;
            const auto elapsed=static_cast<std::uint32_t>(end-begin);
            if(elapsed>2)++step; //261F00(250):cvt.w.s(0.5+250/128)=2
            else while(static_cast<std::uint32_t>(end-begin)<2){
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                if(!cold.riderPresentation->checkpointAudio()||!game::sampleHostTimestamp50ID(clock,end))return false;
            }
            //25D8B4..25DA70 also measures/waits after the actual alpha128 draw.
            if(finalSample)break;
        }
        // Source final restoration/promotion has no extra display-event wait.
        OriginalUiPrivatePublication50KP publication,published;OriginalUiPromotedIncoming50KP promoted;
        if(!renderer->promoteOriginalUiByteBlendIncoming(blend,riderWidth,riderHeight,publication,promoted,d.renderer)||
           !renderer->completeOriginalUiPrivatePublication(publication,published,d.renderer)||
           !cold.riderPresentation->present(*renderer,published,d.renderer)||
           !renderer->releaseOriginalUiByteBlend(d.renderer)||!renderer->releaseRetainedOriginalUiSource(d.renderer)||
           !renderer->releasePromotedOriginalUiIncoming(d.renderer))return false;
        if(!cold.riderPresentation->end())return false;
        if(active->hall&&!active->hall->completeMovementPresentation())return false;
        riderOldImage={};riderMoving=false;return true;
    }
    bool hallInputsReady() const noexcept {
        return archive(cold.hall,assets::OriginalUiArchiveId50KG::hallOfFame)&&cold.riderProfile&&
            cold.riderProfile->initialized()&&cold.riderProfile->hallRecordsReady()&&
            cold.riderProfile->commonProfile()==cold.profile.get()&&
            (cold.audioMode==OriginalUiMainAudioMode50KG::muted?!cold.audio:
             cold.audio&&cold.audio->hallOfFameMenuReady());
    }
    bool riderInputsReady() const noexcept {
        using Id=assets::OriginalUiArchiveId50KG;
        return (cold.audioMode==OriginalUiMainAudioMode50KG::muted?!cold.audio:
                cold.audioMode==OriginalUiMainAudioMode50KG::enabled&&cold.audio&&cold.audio->riderMenuReady())&&
            archive(cold.rider,Id::rider)&&archive(cold.backgrounds,Id::backgrounds)&&archive(cold.podTextures,Id::podTextures)&&
            cold.riderIpumCache&&cold.riderIpumCache->loaded()&&cold.riderProfile&&cold.riderProfile->initialized()&&
            cold.riderProfile->commonProfile()==cold.profile.get();
    }
    bool courseInputsReady(std::uint32_t mode=0) const noexcept {
        using Id=assets::OriginalUiArchiveId50KG;
        if(!boundedCourseAdmissionEnabled||
           (cold.audioMode==OriginalUiMainAudioMode50KG::muted?bool(cold.audio):
            cold.audioMode!=OriginalUiMainAudioMode50KG::enabled||!cold.audio||!cold.audio->courseMenuReady())||
           !archive(cold.course,Id::course)||!archive(cold.backgrounds,Id::backgrounds)||!cold.riderProfile||
           !cold.riderProfile->initialized()||cold.riderProfile->commonProfile()!=cold.profile.get()||
           !cold.profile||!cold.profile->known||cold.profile->mode34!=mode||mode>2||
           (cold.profile->playerBits1125C&0x60)!=(mode==1?0x40:0x20))return false;
        game::OriginalUiCourseRememberedProfile50KG p;
        if(mode==2){
            // Native capability envelope only, not an original unlock rule.
            // Require the actual unlocked selected rider and resumable next-course
            // data before cold preparation. No career is substituted or unlocked.
            OriginalUiRiderProfileOwner50KG::TournamentCareerSnapshot career;
            OriginalUiRiderProfileOwner50KG::RiderSelectionFacts rider;
            return cold.riderProfile->selectedTournamentCourseSnapshot(career,p)&&p.ownerReady&&p.mode34==2&&
                cold.riderProfile->courseRiderSelectionSnapshot(rider)&&rider.rider==career.career100C0&&
                (career.progress219C&31u)<13u&&
                ((!p.cardFlag100BC&&!career.cardFlag100BC)||career.nativeBetaStorage)&&
                std::all_of(career.medals1938.begin(),career.medals1938.end(),[](auto value){return value<=8;})&&
                p.planet0Primary79C==0xC2A684&&p.planet0Secondary7A0==0x80674A;
        }
        return cold.riderProfile->courseSnapshot(p)&&p.ownerReady&&p.mode34==mode&&
            (p.availability11018&31u)>=1&&(p.availability11018&31u)<=13&&
            ((mode==1)?(p.course710>=1&&p.course710<=13&&p.laps718>=1&&p.laps718<=25&&p.entrants714>=2&&p.entrants714<=8):
            (p.course700>=1&&p.course700<=13&&p.subtype70C>=1&&p.subtype70C<=3&&p.laps704>=1&&p.laps704<=25&&p.entrants708>=1&&p.entrants708<=8))&&(!p.cardFlag100BC||p.nativeBetaStorage)&&assets::originalUiCourseBackgroundName50KG(p.packed1125E>>5)&&
            p.planet0Primary79C==0xC2A684&&p.planet0Secondary7A0==0x80674A;
    }
    bool tournamentInputsReady(std::uint32_t selected) const noexcept {
        using Id=assets::OriginalUiArchiveId50KG;
        if(!riderInputsReady()||!archive(cold.tournament,Id::tournament)||!cold.profile||cold.profile->mode34!=2||
           (cold.profile->playerBits1125C&0x60)!=0x20||
           (cold.audioMode==OriginalUiMainAudioMode50KG::enabled&&!cold.audio->courseMenuReady()))return false;
        OriginalUiRiderProfileOwner50KG::TournamentCareerSnapshot career;
        return cold.riderProfile->tournamentCareerSnapshot(selected,career)&&
            // Standings has a genuine completed-career branch. This does not
            // widen courseInputsReady(): no next race is invented at progress13.
            (!career.cardFlag100BC||career.nativeBetaStorage)&&(career.progress219C&31u)<=13u;
    }
    // Native Root owning this lifetime (race-return receiver before activation,
    // the bound Garage destination Frontend's Root afterwards).
    const ::original_main_entry50KG::Application* rootApplication()const noexcept {
        if(garageDestinationFrontend&&garageDestinationFrontend->materialApplicationOwner)
            return garageDestinationFrontend->materialApplicationOwner;
        return nativeRaceReturnRoot;
    }
    bool winInputsReady() const noexcept {
        using Id=assets::OriginalUiArchiveId50KG;
        return archive(cold.win,Id::win)&&archive(cold.backgrounds,Id::backgrounds)&&cold.riderProfile&&
            cold.riderProfile->initialized()&&cold.riderProfile->commonProfile()==cold.profile.get()&&
            cold.profile&&cold.profile->known&&cold.profile->mode34==2&&
            (cold.audioMode==OriginalUiMainAudioMode50KG::muted?!cold.audio:
             cold.audioMode==OriginalUiMainAudioMode50KG::enabled&&cold.audio&&cold.audio->winMenuReady());
    }
    bool unlockInputsReady() const noexcept {
        using Id=assets::OriginalUiArchiveId50KG;
        return archive(cold.unlock,Id::unlock)&&archive(cold.backgrounds,Id::backgrounds)&&
            archive(cold.podTextures,Id::podTextures)&&cold.riderIpumCache&&cold.riderIpumCache->loaded()&&
            cold.riderProfile&&cold.riderProfile->initialized()&&cold.riderProfile->hallRecordsReady()&&
            cold.riderProfile->commonProfile()==cold.profile.get()&&cold.profile&&cold.profile->known&&
            (cold.audioMode==OriginalUiMainAudioMode50KG::muted?!cold.audio:
             cold.audioMode==OriginalUiMainAudioMode50KG::enabled&&cold.audio&&cold.audio->riderMenuReady());
    }
    const void* garageRequestSource(const Manager& m)const noexcept {
        return m.hall?static_cast<const void*>(m.hall.get()):m.win?static_cast<const void*>(m.win.get()):
            m.unlock?static_cast<const void*>(m.unlock.get()):nullptr;
    }
    bool garageActive()const noexcept {return active&&active->garage&&same(active->initialRoute,{13,1});}
    bool garageBankCurrent()const noexcept {
        const auto* m=garageRestoration.get();
        // Tournament->Garage keeps the retired Tournament bank; a Garage-first
        // race return keeps its session-less Main boot bank; Hall/Win/Unlock->
        // Garage keep that retired screen's bank. Each is the exact renderer
        // bank the Garage Draw restores on release.
        const bool tournamentBank=m&&m->tournament&&m->tournamentRetired&&m->publishedTournamentBank;
        const bool bootBank=m&&m->garageBoot&&m->mainResources&&!m->main&&!m->transition;
        const bool screenBank=m&&((m->hall&&m->hallRetired&&m->hallResources)||(m->win&&m->winRetired&&m->winResources)||
            (m->unlock&&m->unlockRetired&&m->unlockResources));
        return (tournamentBank||bootBank||screenBank)&&m->textures()&&m->gpu&&
            m->publication&&m->gpu->initialized()&&m->gpu->validBorrow(cold.textureRequest.context,
                cold.textureRequest.isCurrent,m->publication)&&bank==m;
    }
    bool garageServiceCall(GarageOperation expected)const noexcept {
        return inOperation&&garageOperation==expected&&garageDestinationFrontend&&
            garageDestinationFrontend->materialApplicationOwner&&garageBankCurrent();
    }
    bool sourceCurrent() const noexcept {
        if(garageActive())return activated&&!faulted&&!closing&&processReady()&&renderer&&renderer->initialized()&&
            garageBankCurrent()&&active->prepared();
        return activated&&ownsLightManager()&&processReady()&&renderer&&renderer->initialized()&&bank==active.get()&&active&&active->prepared()&&
            active->transition->snapshot().bound&&active->ownsRoute(active->transition->snapshot().current);
    }
    bool destination(Route route) const noexcept {
        if(same(route,{13,1})){
            if(!pending||!same(pending->initialRoute,route)||!pending->garageResourcesPrepared||pending->garage||
               pending->transition||!active||!processReady())return false;
            if(active->tournament)return pending->garageOrigin.source==active->tournament.get()&&pending->garageOrigin.serial;
            const void* source=garageRequestSource(*active);
            return source&&pending->garageOriginSource==source&&pending->garageOriginSerial;
        }
        return pending&&same(pending->initialRoute,route)&&pending->prepared()&&!pending->transition->snapshot().bound&&processReady();
    }
    bool sourceProposalCurrent() const noexcept {
        if(active&&active->win)return active->win->routeProposalCurrent(winProposal);
        if(active&&active->unlock)return active->unlock->routeProposalCurrent(unlockProposal);
        return active&&(active->main?active->main->routeProposalCurrent(mainProposal):active->options?
            active->options->routeProposalCurrent(optionsProposal):active->hall?(hallConfirm?active->hall->confirmProposalCurrent(hallProposal):
            active->hall->routeProposalCurrent(hallProposal)):active->rider?active->rider->routeProposalCurrent(riderProposal):
            active->course?active->course->routeProposalCurrent(courseProposal):active->tournament&&active->tournament->routeProposalCurrent(tournamentProposal));
    }
    static bool admit(void* p,const game::OriginalUiScreenFactory50KG& screen,
        const game::OriginalUiPageFactory50KG& page,Admission kind) noexcept {
        auto& m=*static_cast<Manager*>(p);auto& s=*m.owner;
        if(s.faulted||s.quit||s.closing||!s.processReady())return false;
        if(kind==Admission::initialPage)
            return (&m==s.activating)&&m.prepared()&&!m.transition->snapshot().bound&&
                &screen==game::findOriginalUiScreenFactory50KG(m.initialRoute.screen)&&
                &page==game::findOriginalUiBoundedPageFactory50KG(m.initialRoute.screen,m.initialRoute.page);
        if(&m!=s.active.get()||!s.sourceCurrent()||!s.sourceProposalCurrent())return false;
        if(kind==Admission::page){
            if(m.unlock){
                // 20B654 re-show: vtable+A4 page request 10/1 -> 10/1 in this same manager.
                const auto& r=s.unlockProposal.decision.request;
                return !s.pending&&s.unlockProposal.next==UnlockNext::reshow&&
                    r.kind==game::OriginalUiRouteKind50KG::changePage&&same(m.currentRoute(),{10,1})&&
                    r.targetScreen==10&&r.targetPage==1&&m.ownsRoute({10,1})&&
                    &screen==game::findOriginalUiScreenFactory50KG(10)&&&page==game::findOriginalUiBoundedPageFactory50KG(10,1);
            }
            if(m.rider){
                const auto& r=s.riderProposal.decision.request;
                return !s.pending&&s.cold.profile->mode34==1&&r.kind==game::OriginalUiRouteKind50KG::changePage&&
                    same(m.currentRoute(),{r.sourceScreen,r.sourcePage})&&m.ownsRoute({r.targetScreen,r.targetPage})&&
                    &screen==game::findOriginalUiScreenFactory50KG(5)&&&page==game::findOriginalUiBoundedPageFactory50KG(5,r.targetPage);
            }
            if(!m.options||s.pending||!optionsPageShape(s.optionsProposal.decision))return false;
            const auto& r=s.optionsProposal.decision.request;
            return same(m.currentRoute(),{r.sourceScreen,r.sourcePage})&&m.ownsRoute({r.targetScreen,r.targetPage})&&
                &screen==game::findOriginalUiScreenFactory50KG(r.targetScreen)&&
                &page==game::findOriginalUiBoundedPageFactory50KG(r.targetScreen,r.targetPage);
        }
        if(kind!=Admission::screen)return false;
        const Route target=m.main?Route{static_cast<std::uint8_t>(s.mainProposal.decision.targetScreen),
            static_cast<std::uint8_t>(s.mainProposal.decision.routeArgument)}:m.rider?
            Route{s.riderProposal.decision.request.targetScreen,s.riderProposal.decision.request.targetPage}:m.course?
            Route{s.courseProposal.decision.request.targetScreen,s.courseProposal.decision.request.targetPage}:m.tournament?
            Route{s.tournamentProposal.decision.request.targetScreen,s.tournamentProposal.decision.request.targetPage}:
            m.hall?(s.hallConfirm?Route{s.hallProposal.decision.request.targetScreen,s.hallProposal.decision.request.targetPage}:Route{12,1}):
            m.win?Route{s.winProposal.decision.request.targetScreen,s.winProposal.decision.request.targetPage}:
            m.unlock?Route{s.unlockProposal.decision.request.targetScreen,s.unlockProposal.decision.request.targetPage}:
            Route{s.optionsProposal.decision.request.targetScreen,s.optionsProposal.decision.request.targetPage};
        return s.destination(target)&& &screen==game::findOriginalUiScreenFactory50KG(target.screen)&&
            &page==game::findOriginalUiBoundedPageFactory50KG(target.screen,target.page);
    }
    static void notify(void* p,const game::OriginalUiTransitionNotification50KG& event) noexcept {
        auto& m=*static_cast<Manager*>(p);auto& s=*m.owner;
        if(s.faulted)return;
        Diagnostic d;
        const auto t=m.transition->snapshot();
        // requestedPage90 is delivered BEFORE current-page publication. Every
        // other notice belongs to the actual current page, including previous94.
        const auto expected=event.kind==game::OriginalUiTransitionNotificationKind50KG::requestedPage90?t.requested:t.current;
        if((&m!=s.active.get()&& &m!=s.activating)||!t.bound||!same(event.route,expected)||
            event.lifecycle!=t.lifecycle||event.phase!=t.phase||!m.ownsRoute(event.route)){
            s.fault(d,Status::transition,event.sourcePC);return;
        }
        if(m.win||m.unlock){
            OriginalUiWinSessionDiagnostic50PD wd;OriginalUiUnlockSessionDiagnostic50PD ud;
            const bool done=m.win?m.win->notifyTransition(event,wd)==WinStatus::ok:m.unlock->notifyTransition(event,ud)==UnlockStatus::ok;
            if(!done)s.fault(d,Status::session,m.win?(wd.sourcePC?wd.sourcePC:event.sourcePC):(ud.sourcePC?ud.sourcePC:event.sourcePC));
            return;
        }
        const bool okay=m.main?m.main->notifyTransition(event,d.main)==MainStatus::ok:m.options?
            m.options->notifyTransition(event,d.options)==OptionsStatus::ok:m.hall?m.hall->notifyTransition(event,d.hall)==HallStatus::ok:m.rider?m.rider->notifyTransition(event,d.rider)==RiderStatus::ok:
            m.course?m.course->notifyTransition(event,d.course)==CourseStatus::ok:m.tournament&&m.tournament->notifyTransition(event,d.tournament)==TournamentStatus::ok;
        if(!okay)s.fault(d,Status::session,event.sourcePC);
    }
    static game::OriginalUiTransitionCompletion50KG poll(void* p,Route route,Phase phase) noexcept {
        auto& m=*static_cast<Manager*>(p);auto& s=*m.owner;
        const auto t=m.transition->snapshot();
        if(s.faulted||s.quit||&m!=s.active.get()||!s.sourceCurrent()||!same(route,t.current)||phase!=t.phase)
            return game::OriginalUiTransitionCompletion50KG::unavailable;
        if(m.win)return m.win->pollCompletion(route,phase);
        if(m.unlock)return m.unlock->pollCompletion(route,phase);
        return m.main?m.main->pollCompletion(route,phase):m.options?m.options->pollCompletion(route,phase):m.hall?m.hall->pollCompletion(route,phase):m.rider?m.rider->pollCompletion(route,phase):m.course?m.course->pollCompletion(route,phase):m.tournament->pollCompletion(route,phase);
    }
    static bool commitMain(void* p,const game::OriginalUiMainDecision50KG& decision) noexcept {
        auto& m=*static_cast<Manager*>(p);auto& s=*m.owner;
        if(s.faulted||s.quit||&m!=s.active.get()||!m.main||!s.sourceCurrent()||!s.processReady()||
           !s.riderInputsReady()||!s.destination({5,1})||!s.pending->rider||
           !m.main->routeProposalCurrent(s.mainProposal)||!sameMainDecision(decision,s.mainProposal.decision)||
           !sameProfile(*s.cold.profile,s.mainProfileProposal)||decision.selectedSlot<1||decision.selectedSlot>3||
           decision.action!=game::OriginalUiMainAction50KG::changeScreen||decision.targetScreen!=5||decision.routeArgument!=1||
           decision.originalGameMode!=static_cast<std::int8_t>(decision.selectedSlot-1)||
           decision.originalPlayerBits!=(decision.selectedSlot==2?0x40:0x20)||
           !s.pending->rider->canEnterMode(static_cast<std::uint32_t>(decision.originalGameMode))||
           s.pending->rider->intendedMode()!=static_cast<std::uint32_t>(decision.originalGameMode))return false;
        const auto* demand=s.pending->rider->residencyDemand();
        if(!demand||!s.pending->rider->residencyProposalCurrent(*demand))return false;
        const auto before=s.cold.riderProfile->stamp();
        auto& profile=*s.cold.profile;const auto mode=static_cast<std::uint32_t>(decision.originalGameMode);
        auto expected=profile;
        if(expected.mode34!=mode){expected.previousMode38=expected.mode34;expected.mode34=mode;}
        expected.playerBits1125C=static_cast<std::uint8_t>((expected.playerBits1125C&~0x60u)|decision.originalPlayerBits);
        if(profile.mode34!=mode){profile.previousMode38=profile.mode34;profile.mode34=mode;}
        profile.playerBits1125C=static_cast<std::uint8_t>((profile.playerBits1125C&~0x60u)|decision.originalPlayerBits);
        return s.pending->rider->acceptEntryProfileCommit(before,expected,OriginalUiRiderSession50KG::EntryOrigin::main);
    }
    bool courseLaunchProposal(OriginalUiRiderProfileOwner50KG::CourseRaceSelection& selection,
        game::OriginalCourseLoadAvailability50KG* reason=nullptr)const noexcept {
        using A=game::OriginalCourseLoadAvailability50KG;
        const auto reject=[&](A why){if(reason)*reason=why;return false;};
        if(!cold.courseRaceDestination||!active||!active->course||pending)return reject(A::hostNotReady);
        if(!active->course->routeProposalCurrent(courseProposal)||
           courseProposal.decision.request.kind!=game::OriginalUiRouteKind50KG::courseLaunch)return reject(A::invalidSelection);
        game::OriginalUiCourseContext50KG c;
        OriginalUiRiderProfileOwner50KG::RiderSelectionFacts rider;
        if(!active->course->routeContext(courseProposal,c)||
           !cold.riderProfile->courseRiderSelectionSnapshot(rider))return reject(A::invalidSelection);
        const auto actual=active->course->snapshot();
        if(actual.selectedCourse44!=c.selectedControlWord44)return reject(A::invalidSelection);
        // Original control data and retained profile determine identities. Native
        // mode/resource capability is checked separately, never as an unlock.
        const bool tournament=c.mode34==2;
        const bool versus=c.mode34==1;
        const auto subtype=tournament||versus?1u:c.subtypeSlot14F4;
        const auto laps=tournament?3u:c.laps14EC;
        // Only subtype2 consumes the remembered entrant selector. Other
        // source types retain that menu preference but construct eight racers.
        const auto entrants=versus||(!tournament&&subtype==2)?c.entrants14F0:8u;
        selection={c.selectedControlWord44,actual.selectedPlanet40,rider.rider,subtype,
            laps,entrants,game::originalCourseLaunchPacked50KG(
                c.packed1125C,subtype,laps,entrants,versus),c.mode34};
        if(!game::originalCourseSelectionEncoding50KG(selection))return reject(A::invalidSelection);
        if(!game::nativeCourseMode50KG(selection))return reject(A::unsupportedNativeMode);
        const auto availability=cold.courseRaceDestination->availability(selection);
        if(reason)*reason=availability;
        return availability==A::ready;
    }
    static bool admitCourse(void* p) noexcept {
        auto& m=*static_cast<Manager*>(p);auto& s=*m.owner;
        OriginalUiRiderProfileOwner50KG::CourseRaceSelection selection;
        return !s.faulted&&!s.quit&&!s.closing&& &m==s.active.get()&&s.sourceCurrent()&&s.courseLaunchProposal(selection);
    }
    static bool commitOptions(void* p,const game::OriginalUiRouteDecision50KG& decision) noexcept {
        auto& m=*static_cast<Manager*>(p);auto& s=*m.owner;
        const auto admittedRequest=[&](const game::OriginalUiRouteDecision50KG& proposed)noexcept {
            return decision.admitted&&!decision.blockers&&decision.action==game::OriginalUiRouteAction50KG::request&&
                sameRouteProposal(decision,proposed);
        };
        if(m.hall&&s.hallConfirm){
            // Tournament Cross 1E3FC0: Win7/Unlock10/Garage13 with no profile write.
            const auto& proposed=s.hallProposal.decision;const Route target{proposed.request.targetScreen,proposed.request.targetPage};
            if(s.faulted||s.quit||&m!=s.active.get()||!s.sourceCurrent()||!s.processReady()||!s.destination(target)||
               !m.hall->confirmProposalCurrent(s.hallProposal)||!game::originalUiHallConfirmShape50KG(decision)||
               !admittedRequest(proposed)||(same(target,{13,1})&&s.pending->garageOriginSerial!=s.hallProposal.serial))return false;
            return m.hall->commitConfirm(s.hallProposal,decision);
        }
        if(m.win){
            // 2089D0 Cross: 10/1 (208A28) or 13/1 (208A48). The page writes no profile field.
            const auto& proposed=s.winProposal.decision;const auto& r=decision.request;
            const Route target{r.targetScreen,r.targetPage};
            return !s.faulted&&!s.quit&&&m==s.active.get()&&s.sourceCurrent()&&s.processReady()&&
                m.win->routeProposalCurrent(s.winProposal)&&admittedRequest(proposed)&&
                r.kind==game::OriginalUiRouteKind50KG::changeScreen&&r.sourceScreen==7&&r.sourcePage==1&&
                (same(target,{10,1})||same(target,{13,1}))&&decision.inputPC==0x2089D0&&!decision.profileChanges.count&&
                s.destination(target)&&(!same(target,{13,1})||s.pending->garageOriginSerial==s.winProposal.serial);
        }
        if(m.unlock){
            // 20B480 Cross: the admitted commit performs the 20B4B0 grant.
            const auto& proposed=s.unlockProposal.decision;const auto& r=decision.request;
            const bool reshow=s.unlockProposal.next==UnlockNext::reshow;
            if(s.faulted||s.quit||&m!=s.active.get()||!s.sourceCurrent()||!s.processReady()||
               !m.unlock->routeProposalCurrent(s.unlockProposal)||!admittedRequest(proposed)||
               !game::originalUiUnlockRouteShape50PD(decision,s.unlockProposal.next))return false;
            if(reshow){if(s.pending||!m.ownsRoute({r.targetScreen,r.targetPage}))return false;}
            else if(same({r.targetScreen,r.targetPage},{6,1})){
                // 20B6B0: Free Play (P+34 == 0) exit to Course.
                if(!s.cold.profile||s.cold.profile->mode34!=0||!s.destination({6,1})||!s.pending->course||
                   !s.pending->course->canEnterMode(0))return false;
            }else if(!same({r.targetScreen,r.targetPage},{13,1})||!s.destination({13,1})||
                s.pending->garageOriginSerial!=s.unlockProposal.serial)return false;
            return m.unlock->commitRoute(s.unlockProposal,decision);
        }
        if(m.hall){
            return !s.faulted&&!s.quit&&&m==s.active.get()&&s.sourceCurrent()&&s.processReady()&&
                s.destination({12,1})&&m.hall->routeProposalCurrent(s.hallProposal)&&
                game::originalUiHallBackShape50KG(decision)&&sameRouteProposal(decision,s.hallProposal.decision)&&
                decision.admitted&&!decision.blockers&&decision.action==game::OriginalUiRouteAction50KG::request&&
                m.hall->commitBack(s.hallProposal,decision);
        }
        if(m.tournament){
            const auto& proposed=s.tournamentProposal.decision;
            if(proposed.request.targetScreen==13){
                return !s.faulted&&!s.quit&&&m==s.active.get()&&s.sourceCurrent()&&s.destination({13,1})&&
                    m.tournament->routeProposalCurrent(s.tournamentProposal)&&
                    s.pending->garageOrigin.serial==s.tournamentProposal.serial&&
                    decision.admitted&&!decision.blockers&&decision.action==game::OriginalUiRouteAction50KG::request&&
                    sameRouteProposal(decision,proposed)&&decision.request.sourceScreen==9&&decision.request.sourcePage==1&&
                    decision.request.targetScreen==13&&decision.request.targetPage==1&&decision.request.sourcePC==0x1F241C&&
                    decision.inputPC==0x1F2310&&!decision.profileChanges.count&&m.tournament->commitRoute(s.tournamentProposal,decision);
            }
            if(proposed.request.targetScreen==6){
                if(s.faulted||s.quit||&m!=s.active.get()||!s.sourceCurrent()||!s.courseInputsReady(2)||
                   !m.tournament->routeProposalCurrent(s.tournamentProposal)||!s.destination({6,1})||!s.pending->course||
                   !s.pending->course->canEnterMode(2)||s.pending->course->intendedMode()!=2||!s.pending->tournamentCourseOrigin||
                   !decision.admitted||decision.blockers||decision.action!=game::OriginalUiRouteAction50KG::request||
                   proposed.admitted||proposed.action!=game::OriginalUiRouteAction50KG::unavailable||
                   proposed.blockers!=static_cast<std::uint32_t>(game::OriginalUiRouteBlocker50KG::destinationOwner)||
                   !sameRouteProposal(decision,proposed)||decision.request.sourceScreen!=9||decision.request.sourcePage!=1||
                   decision.request.targetScreen!=6||decision.request.targetPage!=1||decision.request.sourcePC!=0x1F2374||
                   decision.inputPC!=0x1F2310||decision.profileChanges.count)return false;
                // Source Continue writes nothing. Course entry's later single
                // planet-mask write belongs to the actual incoming callback.
                return m.tournament->commitRoute(s.tournamentProposal,decision);
            }
            if(s.faulted||s.quit||&m!=s.active.get()||!s.sourceCurrent()||!s.riderInputsReady()||
               !m.tournament->routeProposalCurrent(s.tournamentProposal)||!s.destination({5,1})||!s.pending->rider||
               !s.pending->rider->canEnterMode(2)||s.pending->rider->intendedMode()!=2||
               !decision.admitted||decision.blockers||decision.action!=game::OriginalUiRouteAction50KG::request||
               proposed.admitted||proposed.action!=game::OriginalUiRouteAction50KG::unavailable||
               proposed.blockers!=static_cast<std::uint32_t>(game::OriginalUiRouteBlocker50KG::destinationOwner)||
               !sameRouteProposal(decision,proposed)||decision.request.sourceScreen!=9||decision.request.sourcePage!=1||
               decision.request.targetScreen!=5||decision.request.targetPage!=1||decision.request.sourcePC!=0x1F23C8||
               decision.inputPC!=0x1F2310||decision.profileChanges.count)return false;
            const auto* demand=s.pending->rider->residencyDemand();
            if(!demand||!s.pending->rider->residencyProposalCurrent(*demand))return false;
            const auto before=s.cold.riderProfile->stamp();const auto expected=*s.cold.profile;
            return m.tournament->commitRoute(s.tournamentProposal,decision)&&
                s.pending->rider->acceptEntryProfileCommit(before,expected,OriginalUiRiderSession50KG::EntryOrigin::tournament);
        }
        if(m.course){
            const auto& proposed=s.courseProposal.decision;
            if(proposed.request.kind==game::OriginalUiRouteKind50KG::courseLaunch){
                OriginalUiRiderProfileOwner50KG::CourseRaceSelection selection;
                game::OriginalUiCourseContext50KG context;
                if(s.faulted||s.quit||&m!=s.active.get()||!s.sourceCurrent()||!s.courseLaunchProposal(selection)||
                   proposed.admitted||proposed.blockers!=static_cast<std::uint32_t>(game::OriginalUiRouteBlocker50KG::courseLaunchOwner)||
                   !decision.admitted||decision.blockers||decision.action!=game::OriginalUiRouteAction50KG::request||
                   !sameRouteProposal(decision,proposed)||!m.course->routeContext(s.courseProposal,context)||
                   !s.cold.riderProfile->commitCourseLaunch(decision,context,s.courseProposal.profileStamp))return false;
                s.cold.application->courseUi474=0;s.cold.application->courseUi478=0;
                s.launchSelection=selection;return true;
            }
            if(proposed.request.targetScreen==9){
                game::OriginalUiCourseContext50KG context;
                OriginalUiRiderProfileOwner50KG::TournamentCareerSnapshot career;game::OriginalUiCourseRememberedProfile50KG remembered;
                if(s.faulted||s.quit||&m!=s.active.get()||!s.sourceCurrent()||!s.courseInputsReady(2)||
                   !m.course->routeProposalCurrent(s.courseProposal)||!m.course->routeContext(s.courseProposal,context)||context.mode34!=2||
                   !s.destination({9,1})||!s.pending->tournament||!s.pending->tournamentResources||
                   !s.cold.riderProfile->selectedTournamentCourseSnapshot(career,remembered)||!s.tournamentInputsReady(career.career100C0)||
                   !s.pending->tournamentResources->courseBackPreparationCurrent(s.courseProposal)||
                   !decision.admitted||decision.blockers||decision.action!=game::OriginalUiRouteAction50KG::request||
                   proposed.admitted||proposed.action!=game::OriginalUiRouteAction50KG::unavailable||
                   proposed.blockers!=static_cast<std::uint32_t>(game::OriginalUiRouteBlocker50KG::destinationOwner)||
                   !sameRouteProposal(decision,proposed)||decision.request.sourceScreen!=6||decision.request.sourcePage!=1||
                   decision.request.targetScreen!=9||decision.request.targetPage!=1||decision.request.sourcePC!=0x1DF0B4||
                   decision.inputPC!=0x1DEB90||decision.profileChanges.count)return false;
                return s.pending->tournament->acceptEntryProfileCommit(s.courseProposal);
            }
            const auto mode=m.course->intendedMode();
            const std::uint8_t page=mode==1?2:1;
            if(mode>1||s.faulted||s.quit||&m!=s.active.get()||!s.sourceCurrent()||!s.courseInputsReady(mode)||!s.riderInputsReady()||
               !m.course->routeProposalCurrent(s.courseProposal)||!s.destination({5,page})||!s.pending->rider||
               !s.pending->rider->canEnterMode(mode)||s.pending->rider->intendedMode()!=mode||
               !decision.admitted||decision.blockers||decision.action!=game::OriginalUiRouteAction50KG::request||
               proposed.admitted||proposed.action!=game::OriginalUiRouteAction50KG::unavailable||
               proposed.blockers!=static_cast<std::uint32_t>(game::OriginalUiRouteBlocker50KG::destinationOwner)||
               !sameRouteProposal(decision,proposed)||decision.request.sourceScreen!=6||decision.request.sourcePage!=1||
               decision.request.targetScreen!=5||decision.request.targetPage!=page||decision.profileChanges.count!=(mode==1?3u:4u))return false;
            game::OriginalUiCourseContext50KG context;
            const auto* demand=s.pending->rider->residencyDemand();
            if(!demand||!s.pending->rider->residencyProposalCurrent(*demand))return false;
            const auto before=s.cold.riderProfile->stamp();const auto expected=*s.cold.profile;
            return m.course->routeContext(s.courseProposal,context)&&
                s.cold.riderProfile->commitCourseBack(decision,context,s.courseProposal.profileStamp)&&
                s.pending->rider->acceptEntryProfileCommit(before,expected,OriginalUiRiderSession50KG::EntryOrigin::course);
        }
        if(m.rider){
            const auto& proposed=s.riderProposal.decision;
            if(s.faulted||s.quit||&m!=s.active.get()||!s.sourceCurrent()||!s.processReady()||!s.riderInputsReady()||
               !m.rider->routeProposalCurrent(s.riderProposal)||
               !decision.admitted||decision.blockers||decision.action!=game::OriginalUiRouteAction50KG::request||
               proposed.admitted||proposed.action!=game::OriginalUiRouteAction50KG::unavailable||
               proposed.blockers!=static_cast<std::uint32_t>(game::OriginalUiRouteBlocker50KG::destinationOwner)||
               !sameRouteProposal(decision,proposed)||decision.request.sourceScreen!=5||
               !same(m.currentRoute(),{5,decision.request.sourcePage}))return false;
            if(decision.request.kind==game::OriginalUiRouteKind50KG::changePage){
                if(s.pending||s.cold.profile->mode34!=1||decision.request.targetScreen!=5||!m.ownsRoute({5,decision.request.targetPage}))return false;
                if(decision.request.sourcePC==0x1EADC0)return s.cold.riderProfile->commitBack(decision,s.riderProposal.profileStamp);
                return decision.request.sourcePC==0x1EA630&&s.cold.riderProfile->commitRiderConfirmToCourse(decision,s.riderProposal.profileStamp);
            }
            if(decision.request.targetPage!=1)return false;
            if(decision.request.targetScreen==4&&s.destination({4,1}))
                return s.cold.riderProfile->commitBack(decision,s.riderProposal.profileStamp);
            if(decision.request.targetScreen==9){
                if(!s.tournamentInputsReady(decision.selectedRider)||!s.destination({9,1})||!s.pending->tournament||
                   !s.pending->tournamentResources||!s.pending->tournamentResources->riderConfirmPreparationCurrent(s.riderProposal)||
                   !riderCanConfirm(*s.cold.riderProfile,decision.selectedRider)||decision.profileChanges.count!=3||
                   decision.request.sourcePC!=0x1EA5E4)return false;
                return s.cold.riderProfile->commitRiderConfirmToTournament(decision,s.riderProposal.profileStamp)&&
                    s.pending->tournament->acceptEntryProfileCommit(s.riderProposal);
            }
            if(decision.request.targetScreen!=6||!s.courseInputsReady(s.cold.profile->mode34)||!s.destination({6,1})||!s.pending->course||
               !s.pending->course->canEnterMode(s.cold.profile->mode34)||!riderCanConfirm(*s.cold.riderProfile,decision.selectedRider)||
               decision.request.sourcePC!=(s.cold.profile->mode34==1?0x1EAD60u:0x1EA604u))return false;
            return s.cold.riderProfile->commitRiderConfirmToCourse(decision,s.riderProposal.profileStamp);
        }
        // Exact private typed proposal was revalidated after destination admission.
        // No generic profile patch interpreter and no arbitrary admitted flags.
        if(s.faulted||s.quit||&m!=s.active.get()||!m.options||!s.sourceCurrent()||!s.processReady()||
            !m.options->routeProposalCurrent(s.optionsProposal)||
            !decision.admitted||decision.blockers||decision.action!=game::OriginalUiRouteAction50KG::request||
            decision.selectedSlot!=s.optionsProposal.decision.selectedSlot)return false;
        const auto& proposed=s.optionsProposal.decision;
        if(optionsHallShape(proposed,s.cold.profile->mode34)){
            if(!optionsHallShape(decision,s.cold.profile->mode34)||!sameRouteProposal(decision,proposed)||
               !sameProfile(*s.cold.profile,s.mainProfileProposal)||!s.hallInputsReady()||!s.destination({11,1})||!s.pending->hall)return false;
            auto& common=*s.cold.profile;
            if(common.mode34!=5){common.previousMode38=common.mode34;common.mode34=5;}
            if(!s.pending->hall->acceptEntryProfileCommit())return false;
            // Source1F9940 remembers Options slot after mode/request preparation.
            s.cold.optionsProfile->savedSlot6E4=4;return true;
        }

        if(optionsBackShape(decision)){
            if(!optionsBackShape(proposed)||!s.destination({4,1}))return false;
            s.cold.optionsProfile->savedSlot6E4=decision.profileChanges.values[0].value;
        }else if(optionsPageShape(decision)){
            if(!optionsPageShape(proposed)||s.pending||
                decision.request.sourcePage!=proposed.request.sourcePage||decision.request.targetPage!=proposed.request.targetPage||
                decision.request.sourcePC!=proposed.request.sourcePC||
                !m.ownsRoute({decision.request.targetScreen,decision.request.targetPage}))return false;
            if(game::originalUiMemoryCardReturnShape50KG(decision)||game::originalUiCreditsReturnShape50KG(decision))return true; // No original profile writes.
            if(game::originalUiControlsReturnShape50KG(decision))
                return m.options->commitControlsReturn(s.optionsProposal,decision);
            if(game::originalUiGameOptionsAcceptShape50KG(decision))
                return m.options->commitGameOptionsAccept(s.optionsProposal,decision);
            if(decision.request.sourcePage==4){
                if(!s.cold.gameSettingsProfile)return false;
                s.cold.gameSettingsProfile->savedGroup6E8=decision.profileChanges.values[0].value;
            }else s.cold.optionsProfile->savedSlot6E4=decision.profileChanges.values[0].value;
        }else return false;
        return true;
    }
    static bool enqueue(void* p,const game::OriginalUiApplicationRequest50KG& q) noexcept {
        auto& m=*static_cast<Manager*>(p);auto& s=*m.owner;
        if(q.flags==9){
            const auto t=m.transition->snapshot();const auto a=m.aperture();
            OriginalUiRiderProfileOwner50KG::CourseRaceSelection actual;
            if(s.faulted||s.quit||s.queued||&m!=s.active.get()||!s.sourceCurrent()||!m.course||s.pending||
               !m.course->snapshot().launchAccepted||q.screen||q.page||q.sourcePC!=0x2A3F98||
               t.lifecycle!=Life::queueCourse||t.phase!=Phase::none||t.applicationRequestQueued||
               a.state!=game::OriginalUiApertureState50KG::closed||a.inputEnabled268||
               !s.cold.riderProfile->courseRaceSnapshot(actual)||!s.cold.courseRaceDestination||
               !s.cold.courseRaceDestination->admits(actual))return false;
            s.queue=q;s.queued=true;return true;
        }
        if(s.faulted||s.quit||s.queued||&m!=s.active.get()||!s.sourceCurrent()||q.flags!=2||q.sourcePC!=0x2A3F70||
            q.screen>255||q.page!=1||!s.destination({static_cast<std::uint8_t>(q.screen),1}))return false;
        const auto t=m.transition->snapshot();const auto a=m.aperture();
        if(t.lifecycle!=Life::queueScreen||t.phase!=Phase::none||t.applicationRequestQueued||
            t.requested.screen!=q.screen||t.requested.page!=q.page||a.state!=game::OriginalUiApertureState50KG::closed||a.inputEnabled268)return false;
        s.queue=q;s.queued=true;return true; // No switch, binding, teardown or GL.
    }
    game::OriginalUiTransitionCallbacks50KG callbacks(Manager& m) noexcept {
        game::OriginalUiTransitionCallbacks50KG c;c.context=&m;c.admitDestination=&admit;c.notify=&notify;
        c.pollCompletion=&poll;c.admitCourseLaunch=&admitCourse;c.commitMainSelection=&commitMain;c.commitRouteSelection=&commitOptions;c.queueApplication=&enqueue;return c;
    }
    // Garage-first lifetime: the authentic Main resource bank WITHOUT a Main
    // session/Transition. It supplies the renderer's creation bank, the
    // 1B7BD0 controller-popup/history source, and the Garage-exit restore.
    bool buildGarageBoot(std::unique_ptr<Manager>& out,Diagnostic& d) noexcept {
        if(out||!cold.application||cold.application->controllerPopupResources||cold.application->sharedDialogs){
            result(d,Status::invalidInput);return false;}
        try {
            out=std::make_unique<Manager>();auto& m=*out;m.owner=this;m.initialRoute={0,0};m.garageBoot=true;
            OriginalUiMainColdInput50KG input;input.appStart=cold.appStart;input.mainMenu=cold.mainMenu;
            input.fonts=cold.fonts;input.controllerPopup=cold.controllerPopup;input.overlays=cold.overlays;
            input.english=&english;input.runtime=cold.runtime;input.video=cold.video;
            m.mainResources=std::make_shared<OriginalUiMainDrawResources50KG>();
            if(!m.mainResources->load(input,d.main.draw)){result(d,Status::resource);return false;}
            const auto* samplers=m.mainResources->samplers();
            if(!samplers||!m.textures()){result(d,Status::resource);return false;}
            m.gpuSamplers=*samplers;
            m.gpu=std::make_shared<MaterialTextureGl50EB>();auto request=cold.textureRequest;
            request.samplers=samplers->data();request.samplerCount=static_cast<std::uint32_t>(samplers->size());
            if(!m.gpu->create(request,*m.textures(),d.gpu)){result(d,Status::gpu);return false;}
            m.publication=m.gpu->publicationToken();
            if(!m.prepared()){result(d,Status::resource);return false;}return true;
        }catch(const std::bad_alloc&){result(d,Status::allocation);return false;}
        catch(...){result(d,Status::resource);return false;}
    }
    bool build(std::unique_ptr<Manager>& out,Route route,Diagnostic& d,std::uint32_t prospectiveMode=0) noexcept {
        if(out){result(d,Status::invalidInput);return false;}
        const bool initialNativePauseCourse=nativePauseCourseOrigin && &out==&active &&
            !active&&!activated&&!renderer;
        // 1AB5BC receiver's FIRST manager: built before any renderer exists.
        const bool initialRaceReturn=nativeRaceReturnRoot && &out==&active && !active&&!activated&&!renderer&&
            same(route,nativeRaceReturnRoute)&&!nativePauseCourseOrigin;
        const bool rgbaReady=renderer&&renderer->originalUiSourceRgbaAvailable();
        try {
            out=std::make_unique<Manager>();auto& m=*out;m.owner=this;m.initialRoute=route;
            m.transition=std::make_shared<game::OriginalUiTransitionOwner50KG>();
            const std::vector<MaterialTextureSampler50EB>* samplers=nullptr;
            if(same(route,{4,1})){
                OriginalUiMainColdInput50KG input;input.appStart=cold.appStart;input.mainMenu=cold.mainMenu;
                input.fonts=cold.fonts;input.controllerPopup=cold.controllerPopup;input.overlays=cold.overlays;
                input.retainedControllerPopup=cold.application->controllerPopupResources;
                input.english=&english;input.runtime=cold.runtime;input.video=cold.video;
                m.mainResources=std::make_shared<OriginalUiMainDrawResources50KG>();
                if(!m.mainResources->load(input,d.main.draw)){result(d,Status::resource);return false;}
                samplers=m.mainResources->samplers();
            }else if(same(route,{12,1})){
                if(!renderer||!renderer->originalUiSourceRgbaAvailable()){result(d,Status::unavailableDestination);return false;}
                OriginalUiOptionsColdInput50KG input;input.appStart=cold.appStart;input.options=cold.options;
                input.retainedControllerPopup=cold.application->controllerPopupResources;
                input.application=cold.application;input.lightManager=cold.lightManager;
                input.fonts=cold.fonts;input.controllerPopup=cold.controllerPopup;input.overlays=cold.overlays;
                input.english=&english;input.runtime=cold.runtime;
                input.video={cold.video.lifetime,cold.video.width,cold.video.height,cold.video.colorBits,cold.video.packetZMaximum,cold.video.zBufferFormat};
                // A missing capability keeps only MemoryCard page5 unavailable;
                // other authenticated Options pages retain their existing owner.
                VehicleWindowDiagnostic50DS directDiagnostic;
                renderer->prepareOriginalUiDirectVideo(input.video.directVideoCapability,directDiagnostic);
                m.optionsResources=std::make_shared<OriginalUiOptionsDrawResources50KG>();
                if(!m.optionsResources->load(input,d.optionsResources)){result(d,Status::resource);return false;}
                samplers=m.optionsResources->samplers();
            }else if(same(route,{11,1})){
                // Options Hall is mode5; the 1AB5BC tournament Hall keeps mode2.
                // Free Play (mode0) race-return Hall: 1AB884 leaves P+34 at 0.
                const bool raceReturnHall=initialRaceReturn&&(prospectiveMode==2||prospectiveMode==0)&&
                    cold.profile&&cold.profile->mode34==prospectiveMode;
                if(!hallInputsReady()||(!raceReturnHall&&prospectiveMode!=5)||
                   (!raceReturnHall&&!rgbaReady)){
                    result(d,Status::unavailableDestination);return false;}
                OriginalUiHallColdInput50KG input;input.appStart=cold.appStart;input.hall=cold.hall;input.fonts=cold.fonts;
                input.controllerPopup=cold.controllerPopup;input.overlays=cold.overlays;input.english=&english;input.runtime=cold.runtime;
                input.video={cold.video.lifetime,cold.video.width,cold.video.height,cold.video.colorBits,cold.video.packetZMaximum,cold.video.zBufferFormat};
                m.hallResources=std::make_shared<OriginalUiHallDrawResources50KG>();
                if(!m.hallResources->load(input,d.hallResources)){result(d,Status::resource);return false;}
                samplers=m.hallResources->samplers();
            }else if(same(route,{5,1})||(prospectiveMode==1&&same(route,{5,2}))){
                if(!riderInputsReady()||prospectiveMode>2){result(d,Status::unavailableDestination);return false;}
                OriginalUiRiderColdInput50KG input;input.appStart=cold.appStart;input.rider=cold.rider;input.fonts=cold.fonts;
                input.backgrounds=cold.backgrounds;input.overlays=cold.overlays;input.english=&english;input.runtime=cold.runtime;
                if(cold.application->sharedDialogs){
                    input.controllerPopup=cold.controllerPopup;
                    input.retainedControllerPopup=cold.application->controllerPopupResources;
                    if(!input.retainedControllerPopup){result(d,Status::resource);return false;}
                }
                input.video={cold.video.lifetime,cold.video.width,cold.video.height,cold.video.colorBits,cold.video.packetZMaximum,cold.video.zBufferFormat};
                m.riderResources=std::make_shared<OriginalUiRiderDrawResources50KG>();
                m.riderStats=std::make_shared<assets::OriginalUiRiderStatAssets50KG>();
                m.riderBinder=std::make_shared<assets::OriginalUiRiderBinderAssets50KG>();
                if(!m.riderResources->load(input,d.riderResources)||
                   !m.riderStats->load(cold.rider,cold.fonts,cold.appStart,english,cold.runtime,d.riderStats)||
                   !m.riderBinder->load(cold.rider,cold.appStart,cold.runtime,d.riderBinder)){result(d,Status::resource);return false;}
                OriginalUiRiderSessionCold50KG session;session.resources=m.riderResources;session.statAssets=m.riderStats;
                session.binderAssets=m.riderBinder;session.riderArchive=cold.rider;session.appStart=cold.appStart;
                session.podTextures=cold.podTextures;session.ipumCache=cold.riderIpumCache;session.materialRuntime=cold.runtime;
                session.prepareCleggLockedPreview=cold.prepareCleggLockedPreview;
                session.requestedPreviewRiders=cold.requestedPreviewRiders;
                session.english=&english;session.profile=cold.riderProfile;session.commonProfile=cold.profile;session.application=cold.application;
                session.lightManager=cold.lightManager;session.externalTransition=m.transition;session.audioMode=cold.audioMode;session.audio=cold.audio;
                const bool fromCourse=active&&active->course&&same(active->currentRoute(),{6,1});
                if(fromCourse&&(prospectiveMode>1||!courseInputsReady(prospectiveMode)||active->course->intendedMode()!=prospectiveMode)){result(d,Status::unavailableDestination);return false;}
                const bool fromTournament=active&&active->tournament&&same(active->currentRoute(),{9,1});
                if(fromTournament){
                    if(prospectiveMode!=2||!active->tournament->routeProposalCurrent(tournamentProposal)){result(d,Status::unavailableDestination);return false;}
                    m.tournamentPredecessor=active->tournament->predecessorInventory(d.tournament);
                    if(!m.tournamentPredecessor){result(d,Status::resource);return false;}
                    session.predecessorTournament=m.tournamentPredecessor;
                }
                session.prospectiveMode=prospectiveMode;session.previousScreen=fromCourse?6:fromTournament?9:4;
                session.predecessorResources=active&&active->main?active->mainResources.get():nullptr;
                session.predecessorCourseResources=fromCourse?active->courseResources.get():nullptr;
                session.predecessorCourseHolograms=fromCourse?active->courseHolograms.get():nullptr;
                m.rider=std::make_unique<OriginalUiRiderSession50KG>();
                if(m.rider->bind(session,d.rider)!=RiderStatus::ok||!m.rider->canEnterMode(prospectiveMode)||
                   m.rider->prepareBank(d.rider)!=RiderStatus::ok){result(d,Status::session);return false;}
                samplers=m.rider->samplers();
                m.publishedRiderBank=m.rider->bank();
            }else if(same(route,{6,1})){
                const bool fromRider=active&&active->rider&&((same(active->currentRoute(),{5,1})&&prospectiveMode==0)||(same(active->currentRoute(),{5,2})&&prospectiveMode==1));
                const bool fromTournament=active&&active->tournament&&same(active->currentRoute(),{9,1})&&prospectiveMode==2&&
                    active->tournament->routeProposalCurrent(tournamentProposal)&&tournamentProposal.decision.request.targetScreen==6;
                const bool fromPause=initialNativePauseCourse&&prospectiveMode==0;
                // Free Play: the race's own 1AB908 Course row, or Hall Cross 1E41C4 (mode0 -> Course6).
                const bool fromRaceReturn=initialRaceReturn&&prospectiveMode==0;
                const bool fromHall=active&&active->hall&&same(active->currentRoute(),{11,1})&&hallConfirm&&prospectiveMode==0&&
                    active->hall->confirmProposalCurrent(hallProposal)&&hallProposal.decision.request.targetScreen==6;
                // Free Play Unlock Cross 20B6B0 (P+34 != 2 -> Course 6/1).
                const bool fromUnlock=active&&active->unlock&&same(active->currentRoute(),{10,1})&&prospectiveMode==0&&
                    active->unlock->routeProposalCurrent(unlockProposal)&&unlockProposal.decision.request.targetScreen==6;
                if(!courseInputsReady(prospectiveMode)||(!fromRider&&!fromTournament&&!fromPause&&!fromRaceReturn&&!fromHall&&!fromUnlock)){
                    result(d,Status::unavailableDestination);return false;}
                OriginalUiCourseColdInput50KG input;input.appStart=cold.appStart;input.course=cold.course;
                input.prepareRylothBackground=true; // Original background resource, independent of test-pair provenance.
                input.prepareTournamentFresh=fromTournament; // Bounded authentic mode 2 embedded resources only.
                input.fonts=cold.fonts;input.backgrounds=cold.backgrounds;input.controllerPopup=cold.controllerPopup;
                input.overlays=cold.overlays;input.english=&english;input.runtime=cold.runtime;
                input.video={cold.video.lifetime,cold.video.width,cold.video.height,cold.video.colorBits,cold.video.packetZMaximum,cold.video.zBufferFormat};
                m.courseResources=std::make_shared<OriginalUiCourseDrawResources50KG>();
                m.courseHolograms=std::make_shared<OriginalUiCourseHologramDraw50KG>();
                if(!m.courseResources->load(input,d.courseResources)||
                   !m.courseHolograms->load(cold.appStart,cold.course,cold.runtime,d.courseHolograms)){result(d,Status::resource);return false;}
                OriginalUiCourseSessionCold50KG session;session.resources=m.courseResources;session.holograms=m.courseHolograms;
                session.courseArchive=cold.course;session.english=&english;session.profile=cold.riderProfile;
                session.commonProfile=cold.profile;session.application=cold.application;session.lightManager=cold.lightManager;
                session.externalTransition=m.transition;session.audioMode=cold.audioMode;session.audio=cold.audio;session.previousScreen=fromPause?0:fromTournament?9:fromHall?11:fromUnlock?10:fromRaceReturn?6:5;
                if(fromPause)session.pauseCourseOrigin=nativePauseCourseOrigin;
                if(fromTournament){
                    session.applicationAnimation=cold.applicationAnimation;
                    m.tournamentCourseOrigin=std::make_shared<const OriginalUiTournamentRouteProposal50KG>(tournamentProposal);
                    session.tournamentProposal=m.tournamentCourseOrigin;
                }
                m.course=std::make_unique<OriginalUiCourseSession50KG>();
                // bind prepares this immutable combined bank exactly once.
                if(m.course->bind(session,d.course)!=CourseStatus::ok||!m.course->bank()){result(d,Status::session);return false;}
                m.publishedCourseBank=m.course->bank();samplers=m.course->samplers();
            }else if(same(route,{9,1})){
                const bool fromRider=active&&active->rider&&same(active->currentRoute(),{5,1})&&
                    active->rider->routeProposalCurrent(riderProposal);
                const bool fromCourse=active&&active->course&&same(active->currentRoute(),{6,1})&&active->course->intendedMode()==2&&
                    active->course->routeProposalCurrent(courseProposal)&&courseProposal.decision.request.targetScreen==9;
                const bool fromGarage=garageActive()&&active->garageRetired&&
                    active->garage->profileOwnerForReturn17DE10()==cold.riderProfile;
                std::uint32_t selected=0;
                if(fromRider)selected=riderProposal.decision.selectedRider;
                else if(fromCourse||fromGarage){
                    OriginalUiRiderProfileOwner50KG::TournamentCareerSnapshot career;game::OriginalUiCourseRememberedProfile50KG remembered;
                    if(!cold.riderProfile->selectedTournamentCourseSnapshot(career,remembered)){result(d,Status::unavailableDestination);return false;}
                    selected=career.career100C0;
                }
                if(prospectiveMode!=2||(!fromRider&&!fromCourse&&!fromGarage)||!tournamentInputsReady(selected)){
                    result(d,Status::unavailableDestination);return false;}
                // A new owner each time, never the retired Tournament pod or
                // its material/search state from the preceding visit.
                m.tournamentResources=std::make_shared<OriginalUiTournamentCareerResources50KG>();
                if(!m.tournamentResources->load(cold.riderProfile,selected,cold.tournament,cold.fonts,
                   cold.appStart,cold.backgrounds,cold.runtime,d.tournamentResources)||
                   !(fromRider?m.tournamentResources->prepareRiderConfirm(riderProposal,d.tournamentResources):fromCourse?
                       m.tournamentResources->prepareCourseBack(courseProposal,d.tournamentResources):
                       m.tournamentResources->prepareGarageBack(active->garage,d.tournamentResources))){
                    result(d,Status::resource);return false;}
                OriginalUiTournamentWidgetColdInput50KG input;input.appStart=cold.appStart;input.tournament=cold.tournament;
                input.fonts=cold.fonts;input.controllerPopup=cold.controllerPopup;input.overlays=cold.overlays;
                input.english=&english;input.runtime=cold.runtime;
                input.video={cold.video.lifetime,cold.video.width,cold.video.height,cold.video.colorBits,cold.video.packetZMaximum,cold.video.zBufferFormat};
                m.tournamentWidgets=std::make_shared<OriginalUiTournamentWidgetResources50KG>();
                if(!m.tournamentWidgets->load(input,d.tournamentWidgets)){result(d,Status::resource);return false;}
                OriginalUiTournamentSessionCold50KG session;session.resources=m.tournamentResources;session.widgets=m.tournamentWidgets;
                session.tournamentArchive=cold.tournament;session.appStart=cold.appStart;session.podTextures=cold.podTextures;
                session.ipumCache=cold.riderIpumCache;session.materialRuntime=cold.runtime;session.english=&english;
                session.lightManager=cold.lightManager;session.profile=cold.riderProfile;session.commonProfile=cold.profile;
                session.application=cold.application;session.applicationAnimation=cold.applicationAnimation;
                session.audioMode=cold.audioMode;session.audio=cold.audio;session.externalTransition=m.transition;
                if(fromRider)session.sourceProposal=riderProposal;else if(fromCourse)session.sourceProposal=courseProposal;
                else{m.garageReturnOrigin=active->garage;session.sourceProposal=m.garageReturnOrigin;}
                m.tournament=std::make_unique<OriginalUiTournamentSession50KG>();
                if(m.tournament->bind(session,d.tournament)!=TournamentStatus::ok||
                   m.tournament->prepareBank(d.tournament)!=TournamentStatus::ok||!m.tournament->bank()){
                    result(d,Status::session);return false;}
                m.publishedTournamentBank=m.tournament->bank();samplers=m.tournament->samplers();
            }else if(same(route,{7,1})){
                // Win: 1AB5BC first screen, or Hall Cross (1E4048/1E40EC).
                const bool fromHall=active&&active->hall&&same(active->currentRoute(),{11,1})&&hallConfirm&&
                    active->hall->confirmProposalCurrent(hallProposal)&&hallProposal.decision.request.targetScreen==7;
                if(!winInputsReady()||prospectiveMode!=2||(!initialRaceReturn&&!fromHall)||(!initialRaceReturn&&!rgbaReady)){
                    result(d,Status::unavailableDestination);return false;}
                OriginalUiWinColdInput50PD input;input.appStart=cold.appStart;input.win=cold.win;input.fonts=cold.fonts;
                input.controllerPopup=cold.controllerPopup;input.overlays=cold.overlays;input.backgrounds=cold.backgrounds;
                input.english=&english;input.runtime=cold.runtime;
                input.video={cold.video.lifetime,cold.video.width,cold.video.height,cold.video.colorBits,cold.video.packetZMaximum,cold.video.zBufferFormat};
                m.winResources=std::make_shared<OriginalUiWinDrawResources50PD>();
                OriginalUiWinDrawDiagnostic50PD wd;
                if(!m.winResources->load(input,wd)){result(d,Status::resource,wd.sourcePC);return false;}
                samplers=m.winResources->samplers();
            }else if(same(route,{10,1})){
                // Unlock: 1AB5BC first screen, Hall Cross (1E418C) or Win Cross (208A28).
                const bool fromHall=active&&active->hall&&same(active->currentRoute(),{11,1})&&hallConfirm&&
                    active->hall->confirmProposalCurrent(hallProposal)&&hallProposal.decision.request.targetScreen==10;
                const bool fromWin=active&&active->win&&same(active->currentRoute(),{7,1})&&
                    active->win->routeProposalCurrent(winProposal)&&winProposal.decision.request.targetScreen==10;
                game::OriginalUnlockFacts50PD facts;std::uint32_t spritePods=0;
                // Free Play: only the race's own 1AB8E8 row (P+34 stays 0); the
                // Hall and Win sources are tournament screens.
                const bool freePlayRaceReturn=initialRaceReturn&&prospectiveMode==0;
                if(!unlockInputsReady()||(prospectiveMode!=2&&!freePlayRaceReturn)||!cold.profile||cold.profile->mode34!=prospectiveMode||
                   (!initialRaceReturn&&!fromHall&&!fromWin)||(!initialRaceReturn&&!rgbaReady)||
                   !cold.riderProfile->unlockFacts187E30(facts)||!cold.riderProfile->unlockSpritePods209BE0(spritePods)){
                    result(d,Status::unavailableDestination);return false;}
                // UIUNLOCK's own copies of the IPUM pilot PSTs (byte-identical
                // to UIRIDER's), decoded in process before the 20A850 population.
                {assets::OriginalUiIpumCacheDiagnostic50KG cacheDiagnostic;
                 if(!cold.riderIpumCache||!cold.riderIpumCache->appendUnlockArchive20A850(cold.unlock,cacheDiagnostic)){
                    std::fprintf(stderr,"unlock_ipum_append failed error=%u source=%zu mip=%zu detail=%s\n",
                        static_cast<unsigned>(cacheDiagnostic.error),cacheDiagnostic.sourceIndex,cacheDiagnostic.mip,
                        cacheDiagnostic.detail.c_str());
                    result(d,Status::resource,0x20A850);return false;}}
                OriginalUiUnlockColdInput50PD input;input.appStart=cold.appStart;input.unlock=cold.unlock;input.fonts=cold.fonts;
                input.backgrounds=cold.backgrounds;input.controllerPopup=cold.controllerPopup;input.overlays=cold.overlays;
                input.english=&english;input.runtime=cold.runtime;
                input.video={cold.video.lifetime,cold.video.width,cold.video.height,cold.video.colorBits,cold.video.packetZMaximum,cold.video.zBufferFormat};
                input.podTextures=cold.podTextures;input.ipumCache=cold.riderIpumCache.get();
                input.candidatePods=game::originalUiUnlockCandidatePods50PD(facts);input.spritePods=spritePods;
                m.unlockResources=std::make_shared<OriginalUiUnlockDrawResources50PD>();
                OriginalUiUnlockDrawDiagnostic50PD ud;
                if(!m.unlockResources->load(input,ud)){result(d,Status::resource,ud.sourcePC);return false;}
                samplers=m.unlockResources->samplers();
            }else {result(d,Status::unavailableDestination);return false;}
            if(!samplers||!m.textures()){result(d,Status::resource);return false;}
            m.gpuSamplers=*samplers;
            m.gpu=std::make_shared<MaterialTextureGl50EB>();auto request=cold.textureRequest;
            request.samplers=samplers->data();request.samplerCount=static_cast<std::uint32_t>(samplers->size());
            // PORT EXTENSION, NOT ORIGINAL (DLC): as in the Rider pool, the add-on courses' previews and
            // backgrounds get their own allowance (exactly their bytes) on top of the unchanged stock
            // budget. Without it the Course screen stopped opening at the 17th add-on course.
            if(m.course)request.maximumGpuBytes+=m.course->addonImageBytes();
            if(m.rider){
                OriginalUiRiderResidencyDemand50KG demand;
                if(!renderer||m.rider->prepareEntryResidency(demand,d.rider)!=RiderStatus::ok){result(d,Status::session);return false;}
                m.riderPool=m.rider->residentPool();
                if(!m.riderPool||!m.riderPool->stage(m.riderPool,demand,request,*m.gpu,d.gpu)){result(d,Status::gpu);return false;}
                if(!renderer->prevalidateRiderTextures(demand,*m.gpu,m.riderValidation,d.renderer)){result(d,Status::renderer);return false;}
            }else if(!m.gpu->create(request,*m.textures(),d.gpu)){result(d,Status::gpu);return false;}
            m.publication=m.gpu->publicationToken();
            if(m.mainResources){
                OriginalUiMainSessionCold50KG input;input.resources=m.mainResources;input.gpu=m.gpu;input.mainArchive=cold.mainMenu;
                input.profile=cold.profile;input.application=cold.application;input.audioMode=cold.audioMode;input.audio=cold.audio;
                input.externalTransition=m.transition;m.main=std::make_unique<OriginalUiMainSession50KG>();
                if(m.main->bind(input,d.main)!=MainStatus::ok){result(d,Status::session);return false;}
            }else if(m.optionsResources){
                OriginalUiOptionsSessionCold50KG input;input.resources=m.optionsResources;input.gpu=m.gpu;input.optionsArchive=cold.options;
                input.profile=cold.optionsProfile;input.commonProfile=cold.profile;input.application=cold.application;
                input.gameSettingsProfile=cold.gameSettingsProfile;input.soundMode=cold.soundMode;
                input.controlsProfile=cold.controlsProfile;
                input.audioMode=cold.audioMode;input.audio=cold.audio;input.externalTransition=m.transition;
                m.options=std::make_unique<OriginalUiOptionsSession50KG>();
                if(m.options->bind(input,d.options)!=OptionsStatus::ok){result(d,Status::session);return false;}
            }else if(m.hallResources){
                OriginalUiHallSessionCold50KG input;input.resources=m.hallResources;input.gpu=m.gpu;input.hallArchive=cold.hall;
                input.profile=cold.riderProfile;input.commonProfile=cold.profile;input.application=cold.application;
                input.audioMode=cold.audioMode;input.audio=cold.audio;input.externalTransition=m.transition;
                input.origin=initialRaceReturn&&(prospectiveMode==2||prospectiveMode==0)?OriginalUiHallEntryOrigin50KG::tournamentRaceReturn:
                    OriginalUiHallEntryOrigin50KG::options;
                m.hall=std::make_unique<OriginalUiHallOfFameSession50KG>();
                if(m.hall->bind(input,d.hall)!=HallStatus::ok){result(d,Status::session);return false;}
            }else if(m.winResources){
                if(cold.audioMode==OriginalUiMainAudioMode50KG::enabled&&
                   (!winAudio||winAudio->transport()!=cold.audio.get()))
                    winAudio=std::make_shared<WinAudioAdapter50PD>(cold.audio);
                OriginalUiWinSessionCold50PD input;input.resources=m.winResources;input.gpu=m.gpu;input.winArchive=cold.win;
                input.profile=cold.riderProfile;input.commonProfile=cold.profile;input.application=cold.application;
                input.audioMode=cold.audioMode;
                if(cold.audioMode==OriginalUiMainAudioMode50KG::enabled)input.audio=winAudio;
                input.externalTransition=m.transition;
                m.win=std::make_unique<OriginalUiWinSession50PD>();OriginalUiWinSessionDiagnostic50PD wd;
                if(m.win->bind(input,wd)!=WinStatus::ok){std::fprintf(stderr,"win_session bind failed status=%u pc=%x\n",unsigned(wd.status),wd.sourcePC);result(d,Status::session,wd.sourcePC);return false;}
            }else if(m.unlockResources){
                // Actual Application+344 (constructor-initialized normal-UI scalar,
                // the same producer the Garage loader borrows); nonzero is refused.
                const auto* root=rootApplication();
                if(!root||root->garageAudioOwnerThread_!=std::this_thread::get_id()||root->state!=cold.application){
                    result(d,Status::invalidInput,0x20AE68);return false;}
                OriginalUiUnlockSessionCold50PD input;input.resources=m.unlockResources;input.gpu=m.gpu;input.unlockArchive=cold.unlock;
                input.english=&english;input.profile=cold.riderProfile;input.commonProfile=cold.profile;input.application=cold.application;
                input.application344=root->sourceBuildUiResFiles344_;
                input.audioMode=cold.audioMode;input.audio=cold.audio;input.externalTransition=m.transition;
                m.unlock=std::make_unique<OriginalUiUnlockSession50PD>();OriginalUiUnlockSessionDiagnostic50PD ud;
                if(m.unlock->bind(input,ud)!=UnlockStatus::ok){std::fprintf(stderr,"unlock_session bind failed status=%u pc=%x models=%u/%x aperture=%u\n",unsigned(ud.status),ud.sourcePC,unsigned(ud.resource.models.error),ud.resource.models.sourcePC,unsigned(ud.aperture.status));result(d,Status::session,ud.sourcePC);return false;}
            }else if(m.tournament){
                if(m.tournament->bindPublishedBank(m.gpu,d.tournament)!=TournamentStatus::ok){result(d,Status::session);return false;}
            }else if(m.course){
                if(m.course->bindPublishedBank(m.gpu,d.course)!=CourseStatus::ok){result(d,Status::session);return false;}
            }else if(!m.rider||m.rider->bindPublishedBank(m.gpu,d.rider)!=RiderStatus::ok){
                result(d,Status::session);return false;
            }
            if(!m.prepared()){result(d,Status::resource);return false;}return true;
        }catch(const std::bad_alloc&){result(d,Status::allocation);return false;}
        catch(...){result(d,Status::resource);return false;}
    }
    bool retireSource(Manager& m,Diagnostic& d) noexcept {
        // Abort any acquired unpublished base prefix first. The remaining
        // v44/v45 input/Camera/bank storage has no source refs or mounts.
        // This is native acquired-owner abort, never retail manager teardown.
        if(m.optionsNativeInputs&&!m.optionsNativeInputs->abortConstructionNative()){
            result(d,Status::cleanup);return false;
        }
        if(m.optionsNativeInputs&&!m.optionsNativeInputs->disposable()){
            result(d,Status::cleanup,0x1D04E0);return false;
        }
        m.optionsNativeInputs.reset();
        if(same(m.initialRoute,{13,1})&&m.garageEntryAttempted&&!m.garageRetired){
            if(!m.garage||!garageDestinationFrontend||!garageDestinationFrontend->materialApplicationOwner){
                result(d,Status::cleanup,0x1D1CD0);return false;
            }
            const auto& root=*garageDestinationFrontend->materialApplicationOwner;
            const bool failedEnrollment=m.garage->hasUnenrolledSelectedFailure();
            const bool failedPending=m.garage->failed_&&m.garage->pendingRetainFailed98A4_;
            const bool retired=m.garage->hasUnsealedRenderFailure()?
                root.retireGarageUnsealedRenderFailure(*garageDestinationFrontend,d.garageRuntime,d.garageDetail):
                m.garage->hasActorSampleFailure()?
                root.retireGarageActorSampleFailure(*garageDestinationFrontend,d.garageRuntime,d.garageDetail):
                m.garage->hasPublishedObservationFailure()?
                root.retireGaragePublishedObservationFailure(*garageDestinationFrontend,d.garageRuntime,d.garageDetail):
                m.garage->hasWattoBindingFailure()?
                root.retireGarageWattoBindingFailure(*garageDestinationFrontend,d.garageRuntime,d.garageDetail):
            m.garage->hasLoadedPageHideFailure()?
                root.retireGarageLoadedPageHideFailure(*garageDestinationFrontend,d.garageRuntime,d.garageDetail):
                m.garage->hasLateSceneBorrowFailure()?
                root.retireGarageLateSceneBorrowFailure(*garageDestinationFrontend,d.garageRuntime,d.garageDetail):
                m.garage->hasPartialSceneAttachmentFailure()?
                root.retireGaragePartialSceneAttachmentFailure(*garageDestinationFrontend,d.garageRuntime,d.garageDetail):
                m.garage->hasSharedPromptFailure()?
                root.retireGarageSharedLoaderFailure(*garageDestinationFrontend,d.garageRuntime,d.garageDetail):
                failedPending?
                root.retireGaragePendingRetainFailure(*garageDestinationFrontend,d.garageRuntime,d.garageDetail):
                failedEnrollment?
                root.retireGarageUnenrolledSelectedEntry(*garageDestinationFrontend,d.garageRuntime,d.garageDetail):
                m.garage->failed_?
                (m.garage->managerBaseImagesFailed12CEA0_||m.garage->managerBaseCorpusBeforeAppendFailed_?
                    root.retireGarageEntryBeforeDat(*garageDestinationFrontend,d.garageRuntime,d.garageDetail):
                    root.retireGarageEntryBeforeSelected(*garageDestinationFrontend,d.garageRuntime,d.garageDetail)):
                root.retireGarageManagerNormal2A3510(*garageDestinationFrontend,d.garageRuntime,d.garageDetail);
            if(!retired){result(d,Status::cleanup,d.garageRuntime.sourcePC);return false;}
            m.garageRetired=true;
        }
        if(m.main&&!m.mainRetired){
            if(m.main->teardownSource(renderer,d.main)!=MainStatus::ok){result(d,Status::cleanup);return false;}
            m.mainRetired=true;
        }
        if(m.hall&&!m.hallRetired){
            if(m.hall->teardownSource(renderer,d.hall)!=HallStatus::ok){result(d,Status::cleanup);return false;}
            m.hallRetired=true;
        }
        if(m.options&&!m.optionsRetired){
            if(m.options->teardownSource(renderer,d.options)!=OptionsStatus::ok){result(d,Status::cleanup);return false;}
            m.optionsRetired=true;
        }
        if(m.tournament&&!m.tournamentRetired){
            if(m.tournament->teardownSource(renderer,d.tournament)!=TournamentStatus::ok){result(d,Status::cleanup);return false;}
            m.tournamentRetired=true;
        }
        if(m.win&&!m.winRetired){OriginalUiWinSessionDiagnostic50PD wd;
            if(m.win->teardownSource(renderer,wd)!=WinStatus::ok){result(d,Status::cleanup,wd.sourcePC);return false;}
            m.winRetired=true;
        }
        if(m.unlock&&!m.unlockRetired){OriginalUiUnlockSessionDiagnostic50PD ud;
            if(m.unlock->teardownSource(renderer,ud)!=UnlockStatus::ok){result(d,Status::cleanup,ud.sourcePC);return false;}
            m.unlockRetired=true;
        }
        if(!m.rider||m.riderRetired)return true;
        // The private session path obtains actual renderer retirement and
        // binds it to this collector's attempted generation/event frontier.
        // All dynamic releases and retirement consumption precede reset().
        if(m.rider->teardownSource(renderer,d.renderer,d.rider)!=RiderStatus::ok){result(d,Status::cleanup);return false;}
        m.riderRetired=true;return true;
    }
    bool drainBankWork(Diagnostic& d,OriginalUiFrontendWorkObservation50KG& observation) noexcept {
        // Observation only. Keep genuine completion waits in the active stall
        // budget; they are never merged into the bank-publication receipt.
        observation.measured=true;observation.begin=rr::game::HostTimeSource50RA::now();
        const bool okay=renderer&&renderer->finishSubmittedWork(d.renderer)&&d.renderer.submittedWorkCompleted;
        observation.end=rr::game::HostTimeSource50RA::now();
        observation.nanoseconds=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
            observation.end-observation.begin).count());
        return okay;
    }
    bool publishResidentBank(const assets::MaterialTextureAssets50EA& textures,const MaterialTextureGl50EB& gpu,
        Diagnostic& d,OriginalUiFrontendColdInterval50KG& coldInterval) noexcept {
        if(!renderer||coldInterval.measured){result(d,Status::invalidInput);return false;}
        // The renderer performs its cold immutable-bank alpha scan here.
        // Prerequisite checks, GPU completion, source callbacks, ordinary
        // update/render/swap and logging are outside this exact interval.
        coldInterval.measured=true;coldInterval.begin=rr::game::HostTimeSource50RA::now();
        const bool okay=renderer->bindOriginalUiTextures(textures,gpu,d.renderer);
        coldInterval.end=rr::game::HostTimeSource50RA::now();
        coldInterval.nanoseconds=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
            coldInterval.end-coldInterval.begin).count());
        return okay;
    }
    bool discardRiderStage(Manager& m,Diagnostic& d) noexcept {
        if(m.riderStagedGpu&&!m.riderStagedGpu->close(d.gpu))return false;
        m.riderStagedGpu.reset();m.riderValidation={};
        return m.riderPool&&m.riderPool->collect(d.gpu)&&!m.riderPool->faulted();
    }
    bool stageRiderMove(Manager& m,const OriginalUiRiderSessionInputReceipt50KG& input,Diagnostic& d) noexcept {
        if(!m.rider||!renderer||!m.riderPool||m.riderStagedGpu||m.riderRetiredGpu){result(d,Status::invalidInput);return false;}
        try{
            OriginalUiRiderResidencyDemand50KG demand;
            if(m.rider->prepareMoveResidency(input,demand,d.rider)!=RiderStatus::ok){result(d,Status::session);return false;}
            m.riderStagedGpu=std::make_shared<MaterialTextureGl50EB>();auto request=cold.textureRequest;
            request.samplers=m.gpuSamplers.data();request.samplerCount=static_cast<std::uint32_t>(m.gpuSamplers.size());
            if(!m.riderPool->stage(m.riderPool,demand,request,*m.riderStagedGpu,d.gpu)){result(d,Status::gpu);return false;}
            if(!renderer->prevalidateRiderTextures(demand,*m.riderStagedGpu,m.riderValidation,d.renderer)||
               !m.rider->residencyProposalCurrent(demand)){result(d,Status::renderer);return false;}
            return true;
        }catch(...){result(d,Status::allocation);return false;}
    }
    bool publishRiderMove(Manager& m,Diagnostic& d) noexcept {
        const auto* demand=m.rider?m.rider->residencyDemand():nullptr;
        if(!demand||!m.riderStagedGpu||m.riderRetiredGpu||
           m.rider->bindPublishedBank(m.riderStagedGpu,d.rider)!=RiderStatus::ok||
           !renderer->commitRiderTextures(*demand,m.riderValidation,d.renderer))return false;
        m.riderRetiredGpu=std::move(m.gpu);m.gpu=std::move(m.riderStagedGpu);m.publication=m.gpu->publicationToken();
        if(!m.riderRetiredGpu->close(d.gpu)||!m.riderPool->collect(d.gpu))return false;
        m.riderRetiredGpu.reset();return true;
    }
    bool refreshRiderBank(Manager& m,Diagnostic& d,OriginalUiFrontendUpdateReceipt50KG& receipt) noexcept {
        if(!m.rider)return true;
        if(m.rider->prepareBank(d.rider)!=RiderStatus::ok){result(d,Status::session);return false;}
        const auto next=m.rider->bank();const auto* samplers=m.rider->samplers();
        const auto* textures=next&&next->images()?next->images()->textures():nullptr;
        if(!textures||!samplers||!m.gpu||!m.gpu->initialized()||m.gpu->publicationToken()!=m.publication||
           textures->textureCount()!=m.gpu->textureCount()||samplers->size()!=m.gpuSamplers.size()||samplers->size()!=m.gpu->textureCount()){
            result(d,Status::resource);return false;
        }
        if(next!=m.publishedRiderBank||!m.riderPool||m.riderPool->faulted()||m.gpu->riderSession()!=m.rider.get()||
           m.gpu->riderBank()!=next.get()){result(d,Status::resource);return false;}
        for(std::uint32_t i=0;i<m.gpu->textureCount();++i){const auto* gpu=m.gpu->asset(i);const auto* cpu=textures->texture(i);
            if(!cpu||(gpu&&gpu->identity!=cpu->identity)){result(d,Status::resource);return false;}
            const auto& a=(*samplers)[i];const auto& b=m.gpuSamplers[i];
            if(a.minification!=b.minification||a.magnification!=b.magnification||a.s!=b.s||a.t!=b.t){result(d,Status::resource);return false;}
        }
        m.publishedRiderBank=next;return true;
    }
    bool verifyCourseBank(const Manager& m,Diagnostic& d) const noexcept {
        if(!m.course)return true;
        const auto current=m.course->bank();const auto* samplers=m.course->samplers();
        const auto* textures=current&&current->images()?current->images()->textures():nullptr;
        if(!current||current!=m.publishedCourseBank||!textures||!samplers||!m.gpu||!m.gpu->initialized()||
           m.gpu->publicationToken()!=m.publication||textures->textureCount()!=m.gpu->textureCount()||
           samplers->size()!=m.gpuSamplers.size()||samplers->size()!=m.gpu->textureCount()){result(d,Status::resource);return false;}
        for(std::uint32_t i=0;i<m.gpu->textureCount();++i){const auto* a=m.gpu->asset(i);const auto* b=textures->texture(i);
            if(!a||!b||a->identity!=b->identity){result(d,Status::resource);return false;}
            const auto& x=(*samplers)[i];const auto& y=m.gpuSamplers[i];
            if(x.minification!=y.minification||x.magnification!=y.magnification||x.s!=y.s||x.t!=y.t){result(d,Status::resource);return false;}}
        return true;
    }
    bool release(std::unique_ptr<Manager>& m,Diagnostic& d) noexcept {
        if(!m)return true;
        if(!retireSource(*m,d))return false;
        if(m->garage){
            OriginalUiGarageNativeState50KG actual;
            if(!m->garageRetired||!garageDestinationFrontend||!garageDestinationFrontend->materialApplicationOwner){
                result(d,Status::cleanup,0x2A3B04);return false;
            }
            const bool aborted=m->garage->failed_&&m->garage->closed_&&
                ((m->garage->entryAbortPhase_==OriginalUiGarageSession50KG::EntryAbortPhase::closed&&
                  m->garage->entryAbortFrontend_==garageDestinationFrontend)||
                 (m->garage->baseEntryAbortPhase_==OriginalUiGarageSession50KG::BaseEntryAbortPhase::closed&&
                  m->garage->baseEntryAbortFrontend_==garageDestinationFrontend))&&
                m->garage->issuer_==garageDestinationFrontend->materialApplicationOwner;
            const bool abortedUnenrolled=m->garage->failed_&&m->garage->closed_&&
                m->garage->unenrolledSelectedAbortPhase_==OriginalUiGarageSession50KG::UnenrolledSelectedAbortPhase::closed&&
                m->garage->unenrolledSelectedAbortFrontend_==garageDestinationFrontend&&
                m->garage->issuer_==garageDestinationFrontend->materialApplicationOwner;
            const bool abortedPending=m->garage->failed_&&m->garage->closed_&&
                m->garage->pendingRetainAbortPhase_==OriginalUiGarageSession50KG::PendingRetainAbortPhase::closed&&
                m->garage->pendingRetainAbortFrontend_==garageDestinationFrontend&&
                m->garage->issuer_==garageDestinationFrontend->materialApplicationOwner;
            const bool abortedShared=m->garage->failed_&&m->garage->closed_&&
                m->garage->sharedPageAbortPhase_==OriginalUiGarageSession50KG::SharedPageAbortPhase::closed&&
                m->garage->sharedPageAbortFrontend_==garageDestinationFrontend&&
                m->garage->issuer_==garageDestinationFrontend->materialApplicationOwner;
            const bool abortedWattoBinding=m->garage->failed_&&m->garage->closed_&&
                m->garage->wattoBindingAbortPhase_==OriginalUiGarageSession50KG::WattoBindingAbortPhase::closed&&
                m->garage->wattoBindingAbortFrontend_==garageDestinationFrontend&&
                m->garage->issuer_==garageDestinationFrontend->materialApplicationOwner;
            const bool abortedLoadedPage=m->garage->failed_&&m->garage->closed_&&
                m->garage->loadedPageAbortPhase_==OriginalUiGarageSession50KG::LoadedPageAbortPhase::closed&&
                m->garage->loadedPageAbortFrontend_==garageDestinationFrontend&&
                m->garage->issuer_==garageDestinationFrontend->materialApplicationOwner;
            const bool abortedLateBorrow=m->garage->failed_&&m->garage->closed_&&
                m->garage->lateBorrowAbortPhase_==OriginalUiGarageSession50KG::LateBorrowAbortPhase::closed&&
                m->garage->lateBorrowAbortFrontend_==garageDestinationFrontend&&
                m->garage->issuer_==garageDestinationFrontend->materialApplicationOwner;
            const bool abortedPartial=m->garage->failed_&&m->garage->closed_&&
                m->garage->partialSceneAbortPhase_==OriginalUiGarageSession50KG::PartialSceneAbortPhase::closed&&
                m->garage->partialSceneAbortFrontend_==garageDestinationFrontend&&
                m->garage->issuer_==garageDestinationFrontend->materialApplicationOwner;
            if(!aborted&&!abortedUnenrolled&&!abortedPending&&!abortedShared&&!abortedPartial&&!abortedLateBorrow&&!abortedLoadedPage&&!abortedWattoBinding&&(!garageDestinationFrontend->materialApplicationOwner->observeGarageRuntime50KG(
                    *garageDestinationFrontend,*m->garage,actual)||!actual.retired)){
                result(d,Status::cleanup,0x2A3B04);return false;
            }
            m->garage.reset();
        }
        m->main.reset();m->options.reset();m->hall.reset();m->rider.reset();m->course.reset();m->tournament.reset(); // No further callback can reach them.
        m->win.reset();m->unlock.reset();
        if(m->gpu&&!m->gpu->close(d.gpu))return false;
        if(m->riderStagedGpu&&!m->riderStagedGpu->close(d.gpu))return false;
        if(m->riderRetiredGpu&&!m->riderRetiredGpu->close(d.gpu))return false;
        if(m->riderPool&&(!m->riderPool->collect(d.gpu)||!m->riderPool->close(d.gpu)))return false;
        m.reset();return true;
    }
    bool prepareDestination(Route target,OriginalUiFrontendInputReceipt50KG& receipt,Diagnostic& d,std::uint32_t prospectiveMode=0) noexcept {
        receipt.coldInterval.measured=true;receipt.coldInterval.begin=rr::game::HostTimeSource50RA::now();
        const bool okay=build(pending,target,d,prospectiveMode);
        if(!okay){
            d.preparationStatus=d.status; // Preserve actual failed cold stage before public unavailable mapping.
            Diagnostic cleanup;
            if(!release(pending,cleanup)){d.gpu=cleanup.gpu;fault(d,Status::cleanup);}
        }
        receipt.coldInterval.end=rr::game::HostTimeSource50RA::now();
        const auto elapsed=std::chrono::duration_cast<std::chrono::nanoseconds>(receipt.coldInterval.end-receipt.coldInterval.begin).count();
        receipt.coldInterval.nanoseconds=elapsed>0?static_cast<std::uint64_t>(elapsed):0;
        return okay;
    }
    // Hall/Win/Unlock screen request 13/1: the same selected-career resource
    // admission the race-return Garage uses (1D1950), then a placeholder that
    // names its exact source session/proposal. The counted Garage manager is
    // loaded only in commitDeferred, after this source has retired.
    bool prepareGarageFromScreen(std::uint64_t serial,std::uint32_t sourcePC,
        OriginalUiFrontendInputReceipt50KG& receipt,Diagnostic& d) noexcept {
        receipt.requested={13,1};d.garage={};d.garage.proposalSerial=serial;d.garage.requestSourcePC=sourcePC;
        const void* source=active?garageRequestSource(*active):nullptr;std::uint32_t pause=0;
        if(pending||!source||!serial||!cold.profile||cold.profile->mode34!=2||!cold.application->sharedDialogs||
           !cold.application->sharedDialogs->loadedCurrent()||!cold.applicationAnimation.readPause11C(pause)||
           !garageDestinationFrontend||!garageDestinationFrontend->materialApplicationOwner){
            d.garage.status=OriginalUiGarageDestinationStatus50KG::rootOwner;d.garage.pendingSourcePC=0x1B823C;return false;
        }
        auto& frontend=*garageDestinationFrontend;
        frontend.materialApplicationOwner->prepareGarageCareerResources1D1950(frontend,d.garage,receipt.coldInterval);
        if(d.garage.status!=OriginalUiGarageDestinationStatus50KG::resourcesPrepared)return false;
        try{
            pending=std::make_unique<Manager>();pending->owner=this;pending->initialRoute={13,1};
            pending->garageResourcesPrepared=true;pending->garageOriginSource=source;pending->garageOriginSerial=serial;
        }catch(...){pending.reset();return false;}
        return true;
    }
};
OriginalUiFrontend50KG::OriginalUiFrontend50KG() noexcept=default;
OriginalUiFrontend50KG::~OriginalUiFrontend50KG() noexcept {
    // Explicit close is still required for GPU cleanup. Destruction without a
    // completed close cannot certify a reusable process light lifetime.
    if(storage_&&storage_->lightManagerEntered&&storage_->cold.lightManager)
        storage_->cold.lightManager->invalidateForUntrackedScene();
    if(storage_)for(const auto* manager:{storage_->retiring.get(),storage_->pending.get(),storage_->active.get(),storage_->garageRestoration.get()})
        if(manager&&((manager->optionsNativeInputs&&manager->optionsNativeInputs->construction&&
                       manager->optionsNativeInputs->construction->pending())||
            (manager->garageEntryAttempted&&!manager->garageRetired)||
            (manager->main&&manager->main->sourceTeardownPending())||
            (manager->rider&&manager->rider->sourceTeardownPending())||
            (manager->tournament&&manager->tournament->sourceTeardownPending())||
            (manager->win&&manager->win->sourceTeardownPending())||
            (manager->unlock&&manager->unlock->sourceTeardownPending())||
            (manager->options&&manager->options->sourceTeardownPending()))){
            // Terminal misuse after omitted/failed explicit close. Keep the
            // Manager callback context, session, ledger and every cold/GPU/
            // application owner together. This leaks deliberately; it does
            // not report cleanup success and cannot replace a close retry.
            storage_.release();break;
        }
}
Status OriginalUiFrontend50KG::prepare(const OriginalUiFrontendCold50KG& cold,Diagnostic& d) noexcept {
    return prepareInitialNative(cold,nullptr,{},d);
}
// The former separate 1CA6F0 Results Hall receiver (prepareNativeResultsHall: Hall entered
// as Options mode5 with no shared-dialog boot) is deleted. The Time Trial records-page
// Hall uses the one race-return entrance (prepareNativeRaceReturn, screen 11) since cr-27.
Status OriginalUiFrontend50KG::prepareNativeRaceReturn(const OriginalUiFrontendCold50KG& cold,
    const ::original_main_entry50KG::Application& root,std::uint8_t screen,std::uint8_t page,Diagnostic& d)noexcept {
    d={};
    const auto reject=[&](Status status,std::uint32_t pc,const char* detail)noexcept {
        result(d,status,pc);d.raceReturnSourcePC=pc;d.raceReturnDetail=detail;return status;
    };
    // The caller's route must be the retained transfer's own route, read now.
    std::uint32_t actualScreen=0,actualPage=0;
    if(!root.nativeRaceReturnRoute50PD(actualScreen,actualPage)||actualScreen!=screen||actualPage!=page)
        return reject(Status::invalidInput,0x17DE10,"race return route is not the retained 1AB5BC request");
    // Common receiver identity: same Root/profile/Video/light owners, race retired.
    if(root.garageAudioOwnerThread_!=std::this_thread::get_id()||root.sourceRace28COwner_||
       root.resultsInputContinuation50LA_||cold.profile!=root.profile||cold.application!=root.state||
       !cold.riderProfile||!cold.riderProfile->initialized()||cold.riderProfile!=root.riderProfile||
       cold.riderProfile->commonProfile()!=cold.profile.get()||cold.lightManager!=root.lightManager||!root.videoOwner_||
       cold.video.lifetime.get()!=root.videoOwner_.get()||!root.videoOwner_->originalMain||
       !root.videoOwner_->host.created()||!cold.profile)
        return reject(Status::invalidInput,0x17DE10,"race return requires the same retired Root receiver owners");
    switch((std::uint32_t(screen)<<8)|page){
    case (13u<<8)|1u: {
        // UIGarage page1 as the FIRST screen (tournament mode only). Its only
        // exit is Continue -> Tournament9/1; a failed earlier Garage source
        // prefix is never replayed, so refuse before any owner is built.
        if(cold.profile->mode34!=2u)
            return reject(Status::invalidInput,0x1D1CD0,"Garage race return requires tournament mode34==2");
        if(root.garageCustodyOwner_||root.garageCustodyAttempted_)
            return reject(Status::unavailableDestination,0x1D1950,"Garage race return: retained Garage source prefix");
        if(cold.audioMode!=OriginalUiMainAudioMode50KG::enabled||!root.garageAudioBackingOwner_)
            return reject(Status::unavailableDestination,0x1B823C,"Garage race return requires the Root Garage audio backing");
        if(cold.application&&cold.application->controllerPopupResources)
            return reject(Status::unavailableDestination,0x1B7BD0,"Garage race return: legacy controller popup owner blocks the shared UI boot");
        const auto status=prepareInitialNative(cold,&root,{},d);
        if(status!=Status::ok&&!d.raceReturnDetail){d.raceReturnSourcePC=d.sourcePC;d.raceReturnDetail="Garage race return preparation failed";}
        return status;
    }
    case (11u<<8)|1u: case (7u<<8)|1u: case (10u<<8)|1u: {
        // Tournament Hall (1AB698), Win (1AB6FC/1AB758) or Unlock (1AB7F8) as
        // the FIRST screen. Each can later request Garage13, whose entry needs
        // the shared dialogs/dispatcher this lifetime boots like Garage-first.
        // Free Play (mode0): the record row 1AB884 opens the Hall and the
        // 187E30 row 1AB8E8 the Unlock screen, both with P+34 unchanged
        // (1E4718 opens on P+700; 20B6B0 then exits to Course). Win7 is a
        // tournament row only.
        if(cold.profile->mode34!=2u&&!(cold.profile->mode34==0u&&(screen==11||screen==10)))
            return reject(Status::unavailableDestination,0x17DE10,
                screen==7?"Win race return is native only in tournament mode34==2":
                "Hall/Unlock race return requires mode34 0 or 2");
        if(cold.application&&cold.application->controllerPopupResources)
            return reject(Status::unavailableDestination,0x1B7BD0,"race return: legacy controller popup owner blocks the shared UI boot");
        const auto status=prepareInitialNative(cold,&root,{},d);
        if(status!=Status::ok&&!d.raceReturnDetail){d.raceReturnSourcePC=d.sourcePC;
            d.raceReturnDetail=screen==11?"Hall race return preparation failed":screen==7?"Win race return preparation failed":
                "Unlock race return preparation failed";}
        return status;
    }
    case (6u<<8)|1u: {
        // Free Play 1AB908: 17DE10(App,6,6,1), Course first with P+34 = 0.
        if(cold.profile->mode34!=0u)
            return reject(Status::unavailableDestination,0x17DE10,"Course race return is the Free Play (mode34==0) row only");
        if(cold.application&&cold.application->controllerPopupResources)
            return reject(Status::unavailableDestination,0x1B7BD0,"race return: legacy controller popup owner blocks the shared UI boot");
        const auto status=prepareInitialNative(cold,&root,{},d);
        if(status!=Status::ok&&!d.raceReturnDetail){d.raceReturnSourcePC=d.sourcePC;d.raceReturnDetail="Course race return preparation failed";}
        return status;
    }
    // Ending (17DE10 App,0x24,3,0) and the Free Play Unlock row have no receiver.
    default:return reject(Status::unavailableDestination,0x17DE10,"race return route has no native receiver yet");
    }
}
Status OriginalUiFrontend50KG::prepareNativePauseCourse(const OriginalUiFrontendCold50KG& cold,
    const std::shared_ptr<OriginalUiPauseCourseOrigin50LA>& origin,Diagnostic& d)noexcept {
    d={};
    if(!origin||!origin->root_||!origin->frontend_||origin->session_||origin->entryCommitted_||
       &origin->frontend_->coordinator!=this||origin->frontend_->materialApplicationOwner!=origin->root_)
        return result(d,Status::invalidInput);
    const auto& root=*origin->root_;
    if(root.garageAudioOwnerThread_!=std::this_thread::get_id()||!root.nativePauseCourseReceiverCurrent50LA()||
       root.sourceRace28COwner_||root.resultsInputContinuation50LA_||
       cold.profile!=root.profile||cold.application!=root.state||!cold.profile||cold.profile->mode34!=0||
       !cold.riderProfile||!cold.riderProfile->initialized()||cold.riderProfile!=root.riderProfile||
       cold.riderProfile->commonProfile()!=cold.profile.get()||cold.lightManager!=root.lightManager||
       !root.videoOwner_||cold.video.lifetime.get()!=root.videoOwner_.get()||!root.videoOwner_->originalMain||
       !root.videoOwner_->host.created()||
       !cold.application||cold.application->sharedDialogs||cold.application->controllerPopupState.active3CC||
       cold.application->controllerPopupState.closing3C8||
       cold.riderProfile->stamp().generation!=origin->preimage_.generation||origin->preimage_.mode34!=0)
        return result(d,Status::invalidInput);
    // Global470/47C are deliberately unjoined for this bounded native route.
    // Course still builds its own real438 popup. No Main-only1B7BD0 boot,
    // retired-dialog adoption or original dispatcher completion is implied.
    return prepareInitialNative(cold,nullptr,origin,d);
}
Status OriginalUiFrontend50KG::prepareInitialNative(const OriginalUiFrontendCold50KG& cold,
    const ::original_main_entry50KG::Application* nativeHall,
    const std::shared_ptr<OriginalUiPauseCourseOrigin50LA>& pauseOrigin,Diagnostic& d)noexcept {
    d={};if(storage_)return result(d,Status::alreadyPrepared);
    if(nativeHall&&pauseOrigin)return result(d,Status::invalidInput);
    // Every retained race departure (1AB5BC rows and the 1CA6F0 Results Hall) reports its
    // race-return route; a Root without one has no receiver here. Route 13/1 = Garage-first.
    std::uint32_t raceScreen=0,racePage=0;
    const bool raceReturn=nativeHall&&nativeHall->nativeRaceReturnRoute50PD(raceScreen,racePage);
    if(nativeHall&&!raceReturn)return result(d,Status::unavailableDestination,0x17DE10);
    const bool garageFirst=raceReturn&&raceScreen==13&&racePage==1;
    // Hall11 (tournament), Win7, Unlock10 first screens; see prepareNativeRaceReturn.
    // Free Play's 1AB908 row (17DE10(App,6,6,1)) opens Course first (mode0 only).
    const bool screenFirst=raceReturn&&racePage==1&&(raceScreen==11||raceScreen==7||raceScreen==10||
        (raceScreen==6&&cold.profile&&cold.profile->mode34==0));
    if(raceReturn&&!garageFirst&&!screenFirst)return result(d,Status::unavailableDestination,0x17DE10);
    using Id=assets::OriginalUiArchiveId50KG;
    if(!archive(cold.appStart,Id::appStart)||!archive(cold.mainMenu,Id::mainMenu)||!archive(cold.options,Id::options)||
        !archive(cold.fonts,Id::fonts)||!archive(cold.controllerPopup,Id::controllerPopup)||!archive(cold.overlays,Id::overlays)||
        !archive(cold.localization,Id::localization))return result(d,Status::resource);
    if(cold.requestedPreviewRiders&~game::originalUiRiderPreviewMask50KG)
        return result(d,Status::invalidInput);
    if(cold.requestedPreviewRiders){
        // Resource opt-in needs genuine inputs, never a catalog-count readiness
        // shortcut. The actual Rider session/backend must prepare every pair
        // and reject missing or unsupported owners before publication.
        if(!archive(cold.rider,Id::rider)||!archive(cold.backgrounds,Id::backgrounds)||
           !archive(cold.podTextures,Id::podTextures)||!cold.riderIpumCache||
           !cold.riderIpumCache->loaded())return result(d,Status::resource);
    }
    if(cold.prepareCleggLockedPreview||game::originalUiRiderRequested50KG(cold.requestedPreviewRiders,3)){
        if(!archive(cold.rider,Id::rider)||!cold.riderIpumCache)return result(d,Status::resource);
        // Names locate exact members in an authenticated archive; readiness comes
        // only from the cache's identity/data/range-bound authenticated owners.
        // Catalog counts, filenames on disk and a remembered rider are insufficient.
        for(const auto* name:{"ui/textures/03c_1.pst","ui/textures/03c_2.pst"}){
            const auto member=cold.rider->find(name);
            if(!member.identity||!member.data||member.size!=member.identity->bytes)
                return result(d,Status::resource);
            const auto* texture=cold.riderIpumCache->textureFor(member,0,member.size);
            const auto* evidence=cold.riderIpumCache->provenanceFor(member,0,member.size);
            if(!texture||!evidence||
               evidence->colorPolicyKind!=assets::OriginalUiIpumColorPolicy50KG::original50FcRgb5Texa255Aem1||
               evidence->sourcePstSha256!=member.identity->sha256||
               evidence->sourceArchiveSha256!=cold.rider->identity()->sha256)
                return result(d,Status::resource);
        }
    }
    if(!cold.lightManager||
        cold.lightManager->cacheState()!=game::OriginalUiLightCacheState50KG::absentSinceApplicationConstruction||
        cold.lightManager->activeUiIdentity()||
        !cold.video.lifetime||!cold.textureRequest.context||!cold.textureRequest.isCurrent||
        !cold.textureRequest.isCurrent(cold.textureRequest.context)||!cold.textureRequest.maximumGpuBytes||
        cold.textureRequest.samplers||cold.textureRequest.samplerCount||
        (cold.audioMode!=OriginalUiMainAudioMode50KG::enabled&&cold.audioMode!=OriginalUiMainAudioMode50KG::muted))return result(d,Status::invalidInput);
    try {
        storage_=std::make_unique<Storage>();auto& s=*storage_;Operation operation(s.inOperation);s.cold=cold;
        if(!s.processReady())return s.fault(d,Status::invalidInput);
        s.nativePauseCourseOrigin=pauseOrigin;
        if(garageFirst){
            if(!cold.profile||cold.profile->mode34!=2)return s.fault(d,Status::invalidInput,0x1D1CD0);
            s.nativeGarageRoot=nativeHall;s.nativeGarageStamp=cold.riderProfile->stamp();
            if(!assets::readOriginalUiEnglish50KG(*cold.localization,s.english,d.localization))return s.fault(d,Status::localization);
            // Continue's only destination is Tournament9/1: prove it can build
            // before committing to a first screen with no other exit.
            OriginalUiRiderProfileOwner50KG::TournamentCareerSnapshot career;game::OriginalUiCourseRememberedProfile50KG remembered;
            if(!cold.riderProfile->selectedTournamentCourseSnapshot(career,remembered)||!s.tournamentInputsReady(career.career100C0))
                return s.fault(d,Status::unavailableDestination,0x17DE10);
            if(!s.buildGarageBoot(s.garageRestoration,d))return s.fault(d,d.status);
            // Garage placeholder: resources and the real 1D1950 load follow at
            // activate, after the renderer/shared UI exist (as at commitDeferred).
            s.active=std::make_unique<Storage::Manager>();s.active->owner=&s;s.active->initialRoute={13,1};
            s.prepared=true;return result(d,Status::ok);
        }
        if(screenFirst){
            // Tournament rows (mode2) or the Free Play rows 1AB884/1AB8E8/1AB908 (mode0, Hall/Unlock/Course).
            if(!cold.profile||(cold.profile->mode34!=2&&cold.profile->mode34!=0)||
               (cold.profile->mode34==0&&raceScreen==7))return s.fault(d,Status::invalidInput,0x17DE10);
            const Route first{static_cast<std::uint8_t>(raceScreen),1};
            s.nativeRaceReturnRoot=nativeHall;s.nativeRaceReturnRoute=first;s.nativeRaceReturnStamp=cold.riderProfile->stamp();
            s.nativeRaceReturnMode=cold.profile->mode34;
            if(!assets::readOriginalUiEnglish50KG(*cold.localization,s.english,d.localization))return s.fault(d,Status::localization);
            // Shared-dialog boot bank (same session-less Main bank as Garage-first).
            if(!s.buildGarageBoot(s.raceReturnBoot,d))return s.fault(d,d.status);
            if(!s.build(s.active,first,d,cold.profile->mode34))return s.fault(d,d.status==Status::ok?Status::session:d.status,d.sourcePC);
            // Cold preparation writes no profile field (Unlock grants only on Cross).
            // 17DB80/ld_ui writes no mode: P+34 stays the race's (2 or 0).
            if(cold.riderProfile->stamp().generation!=s.nativeRaceReturnStamp.generation||
               cold.profile->mode34!=s.nativeRaceReturnMode)
                return s.fault(d,Status::invalidInput,0x17DE10);
            s.prepared=true;return result(d,Status::ok);
        }
        if(!assets::readOriginalUiEnglish50KG(*cold.localization,s.english,d.localization))return s.fault(d,Status::localization);
        if(!s.build(s.active,pauseOrigin?Route{6,1}:Route{4,1},d,0u))return s.fault(d,d.status);
        if(pauseOrigin&&(!s.active->course||!pauseOrigin->current(*s.active->course)))
            return s.fault(d,Status::invalidInput);
        s.prepared=true;return result(d,Status::ok);
    }catch(const std::bad_alloc&){if(storage_)return storage_->fault(d,Status::allocation);return result(d,Status::allocation);}
    catch(...){if(storage_)return storage_->fault(d,Status::resource);return result(d,Status::resource);}
}

bool OriginalUiFrontend50KG::prepareGarageSourceImages12CEA0(
    const OriginalUiGarageSession50KG& session,
    const std::shared_ptr<const assets::OriginalUiArchive50KG>& archive,
    std::shared_ptr<const assets::OriginalUiIpumTextureCache50KG>& out,
    assets::OriginalStandardMaterialDiagnostic50LA& d)noexcept {
    d={};auto* s=storage_.get();
    using EP=OriginalUiGarageSession50KG::ManagerEntryPhase;
    const auto reject=[&](assets::OriginalStandardMaterialStatus50LA status,std::uint32_t pc,const char* field){
        d.status=status;d.sourcePC=pc;d.field=field;return false;
    };
    if(out||!s||!s->prepared||!s->activated||s->faulted||s->closing||s->transferResetRequest||
       s->garageTextureDraw||!s->garageServiceCall(Storage::GarageOperation::entry)||
       !s->active||!same(s->active->initialRoute,{13,1})||!s->active->garageEntryAttempted||
       s->pending||s->retiring||!s->cold.riderIpumCache||!s->cold.riderIpumCache->loaded()||
       session.entryFrontend_!=s->garageDestinationFrontend||
       session.issuer_!=s->garageDestinationFrontend->materialApplicationOwner||
       !session.sceneAssets_||session.issuer_->garageCustodyOwner_.get()!=&session||
       !OriginalUiGarageSession50KG::constructionInputsCurrent(*session.issuer_,session.grant_,session.resources_,session.sceneAssets_)||
       //published_ is Root cleanup custody, established BEFORE1D1860.
       //The separate source dispatcher publication must still be absent here.
       session.failed_||!session.published_||session.managerPublished1B8274_||!archive||!archive->loaded())
        return reject(assets::OriginalStandardMaterialStatus50LA::phase,0x12CEA0,"same live Garage manager entry/cache required");
    const bool selected=archive==session.sceneAssets_->selectedArchive()&&
        session.managerEntryPhase_==EP::selectedBankOpened1D1D68&&
        session.selectedBankLease_&&session.selectedArchiveOnlyScope1D1D88_;
    const bool garage=archive==session.sceneAssets_->archive()&&
        session.managerEntryPhase_==EP::selectedReturned1D1CD0&&
        session.managerArchiveOnlyScope170_;
    if(!selected&&!garage)return reject(assets::OriginalStandardMaterialStatus50LA::phase,
        0x12CEA0,"actual selected/base source bank predecessor required");
    assets::OriginalUiIpumCacheDiagnostic50KG cacheDiagnostic;
    if((selected&&archive->addon()&&!s->cold.riderIpumCache->appendGarageArchive12CEA0(session.sceneAssets_->archive(),cacheDiagnostic))||
       !s->cold.riderIpumCache->appendGarageArchive12CEA0(archive,cacheDiagnostic)){
        d.slot=cacheDiagnostic.mip;
        d.texture.status=assets::OriginalStandardTextureStatus50LA::source;
        d.texture.sourcePC=0x24F178;
        std::snprintf(s->garageSourceImageFailure.data(),s->garageSourceImageFailure.size(),
            "authenticated fixed Garage IPUM append failed: cache_error=%u source=%zu mip=%zu "
            "retained_bytes=%zu requested_bytes=%zu decoded_limit=%zu input_bytes=%zu input_limit=%zu detail=%s",
            static_cast<unsigned>(cacheDiagnostic.error),cacheDiagnostic.sourceIndex,cacheDiagnostic.mip,
            cacheDiagnostic.retainedBytes,cacheDiagnostic.requestedBytes,cacheDiagnostic.decodedByteLimit,
            cacheDiagnostic.inputBytes,cacheDiagnostic.inputByteLimit,cacheDiagnostic.detail.c_str());
        return reject(assets::OriginalStandardMaterialStatus50LA::texture,0x24F178,
            s->garageSourceImageFailure.data());
    }
    out=s->cold.riderIpumCache;return true;
}
bool OriginalUiFrontend50KG::borrowGarageTextureServices50KG(
    OriginalUiGarageDrawContribution50KG& draw,MaterialTextureGlRequest50EB& request,
    std::shared_ptr<const assets::OriginalUiArchive50KG>& appStart,
    std::shared_ptr<const assets::OriginalUiIpumTextureCache50KG>& ipum,
    VehicleWindowDiagnostic50DS& d)noexcept {
    d={};auto* s=storage_.get();
    if(!s||!s->prepared||!s->activated||s->faulted||s->closing||s->transferResetRequest||
       (s->inOperation&&!s->garageServiceCall(Storage::GarageOperation::update))||
       !s->active||s->pending||s->retiring||
       (s->garageActive()?(!s->garageBankCurrent()||!s->active->prepared()):!s->active->prepared())||!s->renderer||
       !draw.frontendTextureServicesCurrent(*this)||!draw.frontendTextureRendererCurrent(*s->renderer)||
       (s->garageTextureDraw&&(s->garageTextureDraw!=&draw||s->garageTexturePublication!=draw.publication_))||
       !s->cold.textureRequest.originalUploadBinding||!s->cold.appStart){
        d.error=VehicleWindowError50DS::material;d.operation="exact live Frontend Garage texture borrow required";return false;
    }
    //The real manager and its GPU bank cannot mutate/retire while this borrow
    //is present. No replacement request, stale transfer generation or menu recipe.
    s->garageTextureDraw=&draw;s->garageTexturePublication=draw.publication_;
    request=s->cold.textureRequest;appStart=s->cold.appStart;ipum=s->cold.riderIpumCache;
    return true;
}
bool OriginalUiFrontend50KG::bindGarageTextureBank50KG(OriginalUiGarageDrawContribution50KG& draw,
    const assets::MaterialTextureAssets50EA& cpu,const MaterialTextureGl50EB& gpu,VehicleWindowDiagnostic50DS& d)noexcept {
    d={};auto* s=storage_.get();
    if(!s||s->garageTextureDraw!=&draw||s->garageTexturePublication!=draw.publication_||s->garageTextureBound||
       !s->renderer||!draw.frontendTextureServicesCurrent(*this)||!draw.frontendTextureRendererCurrent(*s->renderer)){
        d.error=VehicleWindowError50DS::material;d.operation="actual pending Garage bank binding required";return false;}
    if(!s->renderer->bindOriginalUiTextures(cpu,gpu,d))return false;
    s->garageTextureBound=true;return true;
}
bool OriginalUiFrontend50KG::canRearmGarageTextureServices50KG(const OriginalUiGarageDrawContribution50KG& draw)const noexcept {
    const auto* s=storage_.get();
    return s&&s->prepared&&s->activated&&!s->faulted&&!s->closing&&!s->transferResetRequest&&
        (!s->inOperation||s->garageServiceCall(Storage::GarageOperation::update))&&
        s->active&&s->active->prepared()&&(!s->garageActive()||s->garageBankCurrent())&&!s->pending&&!s->retiring&&s->renderer&&
        s->garageTextureDraw==&draw&&s->garageTexturePublication==draw.publication_&&s->garageTextureBound&&
        draw.textureCoordinator_==this&&draw.frontendTextureRendererCurrent(*s->renderer)&&
        draw.targetCompleted140A38_&&draw.targetPublished140A68_&&draw.terminalQueue105990Current();
}
bool OriginalUiFrontend50KG::renewGarageTexturePublication140230(
    OriginalUiGarageDrawContribution50KG& draw,std::uint64_t next)noexcept {
    if(!canRearmGarageTextureServices50KG(draw)||next<=draw.publication_)return false;
    //Same owner-thread, same actual bound GPU bank. This changes only the
    //native frame lease identity; no upload, native/source cache reset or
    //ordinary menu history is performed.
    storage_->garageTexturePublication=next;return true;
}
bool OriginalUiFrontend50KG::releaseGarageTextureServices50KG(
    OriginalUiGarageDrawContribution50KG& draw,VehicleWindowDiagnostic50DS& d)noexcept {
    d={};auto* s=storage_.get();
    if(!s||s->garageTextureDraw!=&draw||s->garageTexturePublication!=draw.publication_||
       !s->active||!s->renderer||s->closing||
       (s->garageActive()?(!s->garageBankCurrent()||!s->garageServiceCall(Storage::GarageOperation::retire)):
            (!s->active->prepared()||s->inOperation))||
       !draw.frontendTextureRendererCurrent(*s->renderer)){
        d.error=VehicleWindowError50DS::cleanup;d.operation="retained Garage bank restoration owner mismatch";return false;}
    //Draw calls only after the real queue is discharged and its native source
    //prelude has completed. Restore the exact still-retained prior GPU owner.
    const auto* restoration=s->garageActive()?s->garageRestoration.get():s->active.get();
    if(!restoration||!restoration->textures()||!restoration->gpu)return false;
    if(s->garageTextureBound&&!s->renderer->bindOriginalUiTextures(*restoration->textures(),*restoration->gpu,d))return false;
    s->garageTextureBound=false;s->garageTextureDraw=nullptr;s->garageTexturePublication=0;return true;
}
bool OriginalUiFrontend50KG::frontendTransferRequestCurrent50KG(
 const std::shared_ptr<const assets::OriginalNativeTextureUploadBinding50LA>& expected)const noexcept {
    const auto* s=storage_.get();
    if(!expected||!s||!s->prepared||!s->activated||!s->renderer||!s->active||s->closing||s->transferResetRequest||
       s->riderMoving||s->cold.textureRequest.originalUploadBinding!=expected)return false;
    const bool entry=s->garageServiceCall(Storage::GarageOperation::entry)&&same(s->active->initialRoute,{13,1});
    const bool retirement=s->garageServiceCall(Storage::GarageOperation::retire)&&s->garageActive();
    const bool runtime=(s->garageServiceCall(Storage::GarageOperation::input)||
        s->garageServiceCall(Storage::GarageOperation::update)||s->garageServiceCall(Storage::GarageOperation::submit))&&
        s->garageActive()&&!s->faulted&&!s->quit&&s->active->garage->entryFrontend_==s->garageDestinationFrontend&&
        s->active->garage->issuer_==s->garageDestinationFrontend->materialApplicationOwner&&
        !s->active->garage->closed_&&!s->active->garage->failed_;
    if(runtime)return !s->retiring&&!s->activating&&
        (!(s->frameRendered&&!s->frameSubmitted)||s->garageOperation==Storage::GarageOperation::submit);
    if(entry||retirement){
        // Exact same-root loader/ref0 continuation. Retirement preflight can
        // still observe its own completed Draw lease; beginReset below cannot.
        return !s->retiring&&!s->activating&&!(s->frameRendered&&!s->frameSubmitted);
    }
    return !s->faulted&&!s->quit&&!s->inOperation&&!s->garageTextureDraw&&!s->pending&&!s->retiring&&
        !s->activating&&!s->queued&&s->active->prepared()&&!(s->frameRendered&&!s->frameSubmitted);
}
bool OriginalUiFrontend50KG::beginFrontendTransferReset50KG(
 std::shared_ptr<const assets::OriginalNativeTextureUploadBinding50LA>& out,Diagnostic& d)noexcept {
    d={};auto* s=storage_.get();
    if(out||!s||s->garageTextureDraw||
       (s->garageActive()&&s->garageOperation!=Storage::GarageOperation::entry&&s->garageOperation!=Storage::GarageOperation::retire)||
       !frontendTransferRequestCurrent50KG(s->cold.textureRequest.originalUploadBinding)){
        result(d,Status::busy);d.sourcePC=0x2543A4;return false;
    }
    //Committed images are allowed. This is not source queue completion or a
    //blank-image requirement; the actual display performs its own drain gate.
    s->transferResetRequest=s->cold.textureRequest.originalUploadBinding;
    out=s->transferResetRequest;s->transferResetOuterOperation=s->inOperation;s->inOperation=true;return true;
}
bool OriginalUiFrontend50KG::finishFrontendTransferReset50KG(
 const std::shared_ptr<const assets::OriginalNativeTextureUploadBinding50LA>& expected,
 std::shared_ptr<const assets::OriginalNativeTextureUploadBinding50LA> replacement,Diagnostic& d)noexcept {
    d={};auto* s=storage_.get();
    if(!s||!expected||!s->inOperation||s->transferResetRequest!=expected||
       s->cold.textureRequest.originalUploadBinding!=expected||replacement==expected){
        result(d,Status::invalidInput);d.sourcePC=0x2543CC;return false;
    }
    //Only the owning Frontend can construct replacement. No context, callback,
    //sampler, budget, decoded asset, image publication or renderer is replaced.
    if(replacement)s->cold.textureRequest.originalUploadBinding=std::move(replacement);
    s->transferResetRequest.reset();s->inOperation=s->transferResetOuterOperation;s->transferResetOuterOperation=false;return true;
}
bool OriginalUiFrontend50KG::queueGarageScreen17DE10(const OriginalUiGarageSession50KG& source,
    std::int32_t screen,std::int32_t page)noexcept {
    auto* s=storage_.get();using Session=OriginalUiGarageSession50KG;
    if(!s||!s->garageServiceCall(Storage::GarageOperation::update)||s->faulted||s->quit||s->closing||
       !s->garageActive()||s->active->garage.get()!=&source||s->queued||s->pending||s->retiring||
       screen!=9||page!=1||source.entryFrontend_!=s->garageDestinationFrontend||
       source.issuer_!=s->garageDestinationFrontend->materialApplicationOwner||
       source.runtimePhase_!=Session::RuntimePhase::manager||!source.runtimeFrame_||
       source.managerLifecycle16C_!=9||source.managerTransition170_||source.managerField15C_||
       source.managerLifecycleCallbackPending_||source.managerQueued17DE10_||
       !source.managerPendingScreen164_||*source.managerPendingScreen164_!=screen||
       !source.managerPendingPage168_||*source.managerPendingPage168_!=page||
       !source.page_||!source.canRequestPage1D6130(*source.page_))return false;
    s->queue={2,9,1,0x2A3F70};s->queued=true;return true;
}
Status OriginalUiFrontend50KG::configureRendererRequest(VehicleWindowRequest50DS& request,Diagnostic& d) noexcept {
    d={};auto* s=storage_.get();if(!s)return result(d,Status::notPrepared);
    if(s->inOperation||s->garageTextureDraw)return result(d,Status::busy);if(s->faulted){d=s->failure;return d.status;}
    if(!s->prepared)return result(d,Status::notPrepared);
    if(s->activated||s->closing||s->quit)return result(d,Status::busy);
    // Garage-first: the Garage loads only after activation, so the renderer is
    // created with the session-less Main boot bank it later restores.
    const auto* bankOwner=s->nativeGarageRoot?s->garageRestoration.get():s->active.get();
    if(request.context!=s->cold.textureRequest.context||request.isCurrent!=s->cold.textureRequest.isCurrent||
       !bankOwner||!bankOwner->prepared())return result(d,Status::invalidInput);
    request.enableOriginalUi=true;request.originalUiCpuTextures=bankOwner->textures();request.originalUiTextures=bankOwner->gpu.get();
    //Main and Options each submit a complete sealed source-RGBA bank, so
    //shared popup joins preserve destination-alpha and material history.
    //Allocating its target is capability preparation, not page admission.
    request.enableOriginalUiSourceRgba=bool(s->cold.options)||s->riderInputsReady();
    return result(d,Status::ok);
}
bool OriginalUiFrontend50KG::bindGarageDestinationRoot50KG(
    ::original_main_entry50KG::Frontend& frontend)noexcept {
    auto* s=storage_.get();
    if(!s||!s->prepared||s->activated||s->inOperation||s->closing||s->quit||
       s->garageDestinationFrontend||&frontend.coordinator!=this||!frontend.materialApplicationOwner)
        return false;
    const auto& root=*frontend.materialApplicationOwner;
    if(s->cold.application!=root.state||s->cold.profile!=root.profile)return false;
    std::uint32_t pause=0;
    if(!s->cold.applicationAnimation.readPause11C(pause))return false;
    s->garageDestinationFrontend=&frontend;return true;
}
bool OriginalUiFrontend50KG::prepareSharedDialogsInitial(const ::original_main_entry50KG::Application& root,
 VehicleWindowGl50DS& renderer,Diagnostic& d)noexcept {
 d={};auto* s=storage_.get();if(!s||!s->prepared||s->activated||s->renderer||s->inOperation||s->faulted||s->closing||s->quit||
    s->cold.application!=root.state){result(d,Status::notPrepared);return false;}
 // Garage-first: the session-less Main boot bank supplies the popup/history
 // source; no Main session exists to bind the shared menu.
 // Every race-return first screen (Garage13, Hall11, Win7, Unlock10) has no
 // Main manager: its session-less Main boot bank is the 1B7BD0 source.
 const bool garageFirst=s->nativeGarageRoot!=nullptr;
 const bool screenFirst=s->nativeRaceReturnRoot!=nullptr;
 const bool bootFirst=garageFirst||screenFirst;
 const auto* boot=garageFirst?s->garageRestoration.get():s->raceReturnBoot.get();
 if(bootFirst?((garageFirst?s->nativeGarageRoot:s->nativeRaceReturnRoot)!=&root||(garageFirst&&screenFirst)||
               !boot||!boot->garageBoot||!boot->mainResources||!boot->prepared()||(screenFirst&&(!s->active||!s->active->prepared()))):
    (!s->active||!s->active->main||!s->active->mainResources||!s->active->prepared())){
  result(d,Status::notPrepared);return false;}
 if(s->cold.application->sharedDialogs){result(d,Status::busy);return false;}
 std::string error;
 // No Main1D7CF4 reorder/enable pair for a non-Main first manager. Garage's
 // Page1FB648 performs the 1B86D0 reorder itself; Hall/Win/Unlock perform none.
 const auto resultValue=root.prepareSharedDialogsInitial1B7BD0(bootFirst?*boot->mainResources:*s->active->mainResources,
  s->cold.controllerPopup,renderer,error,bootFirst);
 if(resultValue==::original_main_entry50KG::Application::SharedUiBootResult::failed||
    (bootFirst&&resultValue!=::original_main_entry50KG::Application::SharedUiBootResult::complete)){
  // Garage has no dialog-less mode: its manager entry requires the dispatcher,
  // and every tournament race-return screen can reach the Garage.
  std::fprintf(stderr,"original_shared_ui_initialization_failed detail=%s\n",error.c_str());
  s->fault(d,Status::cleanup,0x1B7BD0);return false;}
 if(bootFirst){result(d,Status::ok);return true;}
 if(resultValue==::original_main_entry50KG::Application::SharedUiBootResult::complete){
  const auto shared=s->cold.application->sharedDialogs;
  if(!shared||shared->inputs_.root!=&root||
     !s->active->main->bindInitialSharedMenu470(*shared,d.main)){
   s->fault(d,Status::session,0x1B7BD0);return false;
  }
 }
 // Missing genuine Root services leave only the new Garage/global-dialog
 // join unopened. Existing Main/Options behavior is unchanged, not replaced
 // by fake32C,328,renderer or controller history.
 result(d,resultValue==::original_main_entry50KG::Application::SharedUiBootResult::complete?Status::ok:Status::noChange);
 return true;
}
Status OriginalUiFrontend50KG::activate(VehicleWindowGl50DS& renderer,Diagnostic& d) noexcept {
    d={};auto* s=storage_.get();if(!s)return result(d,Status::notPrepared);
    if(s->inOperation||s->garageTextureDraw)return result(d,Status::busy);if(s->faulted){d=s->failure;return d.status;}
    if(!s->prepared)return result(d,Status::notPrepared);
    if(s->activated||s->renderer||s->closing||s->quit)return result(d,Status::busy);
    Operation operation(s->inOperation);
    if(s->nativeGarageRoot){
        // Same order as Tournament->Garage commitDeferred: bank bound, NO UI
        // light lease (the Garage's own426F60 owner requires it absent), then
        // the real resource admission and1D1950 load with entry custody.
        const auto& root=*s->nativeGarageRoot;const auto display=root.raceDisplayOwner50LA_.lock();
        std::uint32_t screen=0,page=0;
        if(root.garageAudioOwnerThread_!=std::this_thread::get_id()||root.sourceRace28COwner_||
           root.resultsInputContinuation50LA_||!root.nativeRaceReturnRoute50PD(screen,page)||screen!=13||page!=1||
           !root.videoOwner_||s->cold.video.lifetime.get()!=root.videoOwner_.get()||
           s->cold.lightManager!=root.lightManager||root.profile!=s->cold.profile||root.state!=s->cold.application||
           root.riderProfile!=s->cold.riderProfile||s->cold.profile->mode34!=2||
           s->cold.riderProfile->stamp().generation!=s->nativeGarageStamp.generation||
           !display||!display->frontendOwnerCurrent50KG()||&display->renderer_!=&renderer||
           !s->cold.application->sharedDialogs||!s->cold.application->sharedDialogs->loadedCurrent()||
           !s->garageRestoration||!s->garageRestoration->garageBoot||s->pending||s->retiring||!s->active||
           !same(s->active->initialRoute,{13,1})||s->active->garage||s->active->garageEntryAttempted||
           !s->garageDestinationFrontend||s->garageDestinationFrontend->materialApplicationOwner!=&root||s->lightManagerEntered)
            return s->fault(d,Status::invalidInput,0x17DE10);
        s->renderer=&renderer; // Cleanup target before any renderer/source effect.
        auto& boot=*s->garageRestoration;
        if(!boot.prepared()||!renderer.originalUiSourceRgbaAvailable()||
           !renderer.bindOriginalUiTextures(*boot.textures(),*boot.gpu,d.renderer))return s->fault(d,Status::renderer);
        s->bank=&boot;
        auto& frontend=*s->garageDestinationFrontend;
        OriginalUiFrontendColdInterval50KG cold; // Activation is already host cold time.
        d.garage.requestSourcePC=0x17DE10;
        frontend.materialApplicationOwner->prepareGarageCareerResources1D1950(frontend,d.garage,cold);
        if(d.garage.status!=OriginalUiGarageDestinationStatus50KG::resourcesPrepared)
            return s->fault(d,Status::unavailableDestination,d.garage.pendingSourcePC);
        s->active->garageResourcesPrepared=true;
        // Transfer/source-image/texture services require an activated owner.
        s->activated=true;
        s->active->garageEntryAttempted=true;s->garageOperation=Storage::GarageOperation::entry;
        const bool loaded=frontend.materialApplicationOwner->loadPreparedGarageManager1D1950(
            frontend,s->cold.fonts,s->active->garage,d.garageRuntime,d.garageDetail);
        s->garageOperation=Storage::GarageOperation::none;
        if(!loaded||!s->active->prepared())return s->fault(d,Status::session,d.garageRuntime.sourcePC);
        return result(d,Status::ok);
    }
    if(s->nativeRaceReturnRoot){
        // Same receiver identity as Garage-first; the shared dialogs were booted
        // from raceReturnBoot. The first screen enters its own light manager.
        const auto& root=*s->nativeRaceReturnRoot;const auto display=root.raceDisplayOwner50LA_.lock();
        std::uint32_t screen=0,page=0;
        if(root.garageAudioOwnerThread_!=std::this_thread::get_id()||root.sourceRace28COwner_||
           root.resultsInputContinuation50LA_||!root.nativeRaceReturnRoute50PD(screen,page)||
           screen!=s->nativeRaceReturnRoute.screen||page!=s->nativeRaceReturnRoute.page||
           !root.videoOwner_||s->cold.video.lifetime.get()!=root.videoOwner_.get()||
           s->cold.lightManager!=root.lightManager||root.profile!=s->cold.profile||root.state!=s->cold.application||
           root.riderProfile!=s->cold.riderProfile||s->cold.profile->mode34!=s->nativeRaceReturnMode||
           (s->nativeRaceReturnMode!=2&&s->nativeRaceReturnMode!=0)||
           s->cold.riderProfile->stamp().generation!=s->nativeRaceReturnStamp.generation||
           !display||!display->frontendOwnerCurrent50KG()||&display->renderer_!=&renderer||
           !s->cold.application->sharedDialogs||!s->cold.application->sharedDialogs->loadedCurrent()||
           !s->raceReturnBoot||!s->raceReturnBoot->garageBoot||s->garageRestoration||s->pending||s->retiring||
           !s->active||!same(s->active->initialRoute,s->nativeRaceReturnRoute)||
           !(s->active->hall||s->active->win||s->active->unlock||(s->active->course&&s->nativeRaceReturnMode==0))||
           !s->garageDestinationFrontend||s->garageDestinationFrontend->materialApplicationOwner!=&root||s->lightManagerEntered)
            return s->fault(d,Status::invalidInput,0x17DE10);
    }
    if(s->nativePauseCourseOrigin){
        const auto& origin=*s->nativePauseCourseOrigin;const auto& root=*origin.root_;
        const auto display=root.raceDisplayOwner50LA_.lock();
        if(!s->active->course||!origin.current(*s->active->course)||
           !root.videoOwner_||s->cold.video.lifetime.get()!=root.videoOwner_.get()||
           s->cold.lightManager!=root.lightManager||root.profile!=s->cold.profile||
           root.state!=s->cold.application||root.riderProfile!=s->cold.riderProfile||
           s->cold.application->sharedDialogs||s->cold.application->controllerPopupState.active3CC||
           s->cold.application->controllerPopupState.closing3C8||
           !display||!display->frontendOwnerCurrent50KG()||&display->renderer_!=&renderer)
            return s->fault(d,Status::invalidInput);
    }
    s->renderer=&renderer; // Native receiver custody precedes retaining this cleanup target.
    if(!s->active->prepared()||!renderer.originalUiSourceRgbaAvailable()||!renderer.bindOriginalUiTextures(*s->active->textures(),*s->active->gpu,d.renderer))return s->fault(d,Status::renderer);
    const auto& firstArchive=s->nativeRaceReturnRoot?(s->active->hall?s->cold.hall:s->active->win?s->cold.win:
        s->active->course?s->cold.course:s->cold.unlock):
        s->nativePauseCourseOrigin?s->cold.course:s->cold.mainMenu;
    if(!firstArchive||!s->enterLightManager(*firstArchive,d))return s->fault(d,Status::session,d.lightManager.sourcePC);
    if(s->nativeRaceReturnRoot&&s->active->hall&&!s->active->hall->acceptEntryProfileCommit())
        return s->fault(d,Status::session,0x17DE10); // Mode2: 17DB80/ld_ui writes no mode.
    s->bank=s->active.get();s->activating=s->active.get();
    const auto initial=s->nativeRaceReturnRoot?s->nativeRaceReturnRoute:
        s->nativePauseCourseOrigin?Route{6,1}:Route{4,1};
    d.transition=s->active->transition->bindInitialPage(initial.screen,initial.page,s->callbacks(*s->active));s->activating=nullptr;
    if(d.transition!=Transition::ok||s->faulted)return s->fault(d,Status::transition,0x2A3C10);
    s->activated=true;
    // The boot bank was never bound to the renderer; the shared dialogs own
    // their popup resources. Retire its CPU/GPU owner now.
    if(s->raceReturnBoot&&!s->release(s->raceReturnBoot,d))return s->fault(d,Status::cleanup);
    return result(d,Status::ok);
}
Status OriginalUiFrontend50KG::input(const OriginalUiMainSessionInput50KG& input,
    OriginalUiFrontendInputReceipt50KG& receipt,Diagnostic& d) noexcept {
    d={};receipt={};auto* s=storage_.get();if(!s)return result(d,Status::notActive);
    if(s->garageActive()){
        if(s->inOperation)return result(d,Status::busy);if(s->faulted){d=s->failure;return d.status;}
        if(!s->activated||s->quit||s->closing)return result(d,Status::notActive);
        if(s->queued||s->updates!=s->submittedUpdate)return result(d,Status::busy);
        receipt.source={13,1};
        if(input.popupActive||input.sourceInputBlocked)return result(d,receipt.status=Status::noChange);
        Storage::GarageCall operation(*s,Storage::GarageOperation::input);
        if(!s->sourceCurrent())return s->fault(d,Status::session,0x1FDE70);
        receipt.source={13,1};OriginalUiGarageNativeInput50KG actual;
        auto& frontend=*s->garageDestinationFrontend;
        const bool returned=frontend.materialApplicationOwner->inputGaragePage1FDE70(
            frontend,input.originalInput,input.controller,actual,d.garageRuntime,d.garageDetail);
        receipt.garageInputReached=actual.serial!=0;receipt.garageInputCompleted=actual.status==OriginalUiGarageNativeInput50KG::Status::completed;
        receipt.garageInputSerial=actual.serial;receipt.garageInputSourcePC=actual.sourcePC;receipt.garageRequestWritten=actual.requestWritten;
        if(!returned)return s->fault(d,Status::session,actual.sourcePC?actual.sourcePC:d.garageRuntime.sourcePC);
        // Writing Page+16C is not source17DE10 and creates no destination yet.
        return result(d,receipt.status=receipt.garageInputCompleted?Status::ok:Status::noChange,actual.sourcePC);
    }
    if(s->inOperation||s->garageTextureDraw)return result(d,Status::busy);if(s->faulted){d=s->failure;return d.status;}
    if(!s->activated)return result(d,Status::notActive);
    if(s->quit||s->closing)return result(d,Status::quit);
    // Do not discard an accepted source frame, especially the unique +440
    // endpoint. Its actual renderer submission precedes any next source tick.
    if(s->riderMoving)return result(d,receipt.status=Status::noChange);
    if(s->queued||s->updates!=s->submittedUpdate)return result(d,Status::busy);
    Operation operation(s->inOperation);s->frameRendered=false;s->frameSubmitted=false;
    if(!s->sourceCurrent()||!s->processReady())return s->fault(d,Status::session);
    receipt.source=s->active->currentRoute();s->mainProposal={};s->optionsProposal={};s->hallProposal={};s->riderProposal={};s->courseProposal={};s->tournamentProposal={};s->hallConfirm=false;s->winProposal={};s->unlockProposal={};
    if(s->active->main){
        const auto status=s->active->main->input(input,receipt.main,d.main);
        if(status==MainStatus::routeProposed){
            s->mainProposal=receipt.main.routeProposal;const auto& decision=s->mainProposal.decision;
            const bool options=decision.selectedSlot==4&&decision.targetScreen==12&&decision.originalGameMode==-1&&!decision.originalPlayerBits;
            const bool rider=decision.selectedSlot>=1&&decision.selectedSlot<=3&&decision.targetScreen==5&&
                decision.originalGameMode==static_cast<std::int8_t>(decision.selectedSlot-1)&&
                decision.originalPlayerBits==(decision.selectedSlot==2?0x40:0x20)&&s->riderInputsReady()&&
                s->renderer->originalUiSourceRgbaAvailable();
            if(decision.action!=game::OriginalUiMainAction50KG::changeScreen||decision.routeArgument!=1||(!options&&!rider))
                return result(d,receipt.status=Status::unavailableDestination);
            if(s->pending||!s->active->main->routeProposalCurrent(s->mainProposal))return s->fault(d,Status::transition);
            s->mainProfileProposal=*s->cold.profile;
            if(!s->prepareDestination({static_cast<std::uint8_t>(decision.targetScreen),1},receipt,d,
                rider?static_cast<std::uint32_t>(decision.originalGameMode):0))return s->faulted?d.status:result(d,receipt.status=Status::unavailableDestination);
            if(!s->active->main->routeProposalCurrent(s->mainProposal))return s->fault(d,Status::transition);
            d.transition=s->active->transition->requestMain(decision);
            if(d.transition!=Transition::ok)return s->fault(d,Status::transition,0x1E6160);
            s->cold.profile->savedSlot6E0=decision.selectedSlot;
            // requestMain commits mode/player first; source1E61A4 then writes
            // remembered Main slot. Reconcile this exact owned write only.
            if(rider&&!s->pending->rider->acceptMainRememberedSlotCommit(
                s->mainProfileProposal.savedSlot6E0,decision.selectedSlot))return s->fault(d,Status::session,0x1E61A4);
            if(s->active->main->notifyRouteAccepted(s->mainProposal,d.main)!=MainStatus::ok)return s->fault(d,Status::session,0x1E61B4);
        }else {
            const auto mapped=status==MainStatus::ok?Status::ok:status==MainStatus::noChange?Status::noChange:
                status==MainStatus::unavailableDestination?Status::unavailableDestination:status==MainStatus::secondControllerRequired?Status::secondControllerRequired:Status::session;
            if(mapped==Status::session)return s->fault(d,mapped);return result(d,receipt.status=mapped);
        }
    }else if(s->active->options){
        const auto status=s->active->options->input(input,receipt.options,d.options);
        if(status==OptionsStatus::backProposed||status==OptionsStatus::pageProposed||status==OptionsStatus::screenProposed){
            s->optionsProposal=receipt.options.routeProposal;
            const auto& proposal=s->optionsProposal.decision;
            const bool hallChange=status==OptionsStatus::screenProposed&&optionsHallShape(proposal,s->cold.profile->mode34);
            const bool pageChange=status==OptionsStatus::pageProposed&&!hallChange;
            if(!(hallChange|| (pageChange?optionsPageShape(proposal):optionsBackShape(proposal)))||s->pending||
                !s->active->options->routeProposalCurrent(s->optionsProposal))return s->fault(d,Status::transition);
            if(pageChange){
                if(!s->active->ownsRoute({proposal.request.targetScreen,proposal.request.targetPage}))
                    return result(d,receipt.status=Status::unavailableDestination);
            }else {
                if(hallChange){if(!s->hallInputsReady())return result(d,receipt.status=Status::unavailableDestination);
                    s->mainProfileProposal=*s->cold.profile;}
                if(!s->prepareDestination(hallChange?Route{11,1}:Route{4,1},receipt,d,hallChange?5:0))
                    return s->faulted?d.status:result(d,receipt.status=Status::unavailableDestination);
            }
            if(!s->active->options->routeProposalCurrent(s->optionsProposal))return s->fault(d,Status::transition);
            auto admitted=s->optionsProposal.decision;
            // Concrete destination now exists. Only its previously missing
            // destinationOwner blocker is discharged; no other flag is ignored.
            if(admitted.blockers!=static_cast<std::uint32_t>(game::OriginalUiRouteBlocker50KG::destinationOwner)||admitted.admitted||
                admitted.action!=game::OriginalUiRouteAction50KG::unavailable)return s->fault(d,Status::transition);
            admitted.blockers=0;admitted.admitted=true;admitted.action=game::OriginalUiRouteAction50KG::request;
            d.transition=s->active->transition->requestRouteDecision(admitted);
            if(d.transition!=Transition::ok)return s->fault(d,Status::transition,proposal.request.sourcePC);
            if(s->active->options->notifyRouteAccepted(s->optionsProposal,d.options)!=OptionsStatus::ok)return s->fault(d,Status::session,d.options.sourcePC);
        }else {
            const auto mapped=status==OptionsStatus::ok?Status::ok:status==OptionsStatus::noChange?Status::noChange:
                status==OptionsStatus::unavailableDestination?Status::unavailableDestination:status==OptionsStatus::secondControllerRequired?Status::secondControllerRequired:Status::session;
            if(mapped==Status::session)return s->fault(d,mapped);return result(d,receipt.status=mapped);
        }
    }else if(s->active->hall){
        const bool direction=input.controller==0&&(input.originalInput==0||input.originalInput==1)&&s->active->hall->canBeginMovement();
        bool retained=false;
        if(direction){
            if(!s->cold.riderPresentation||!s->cold.riderPresentation->available()||!s->cold.application->clock101A50||
               !s->riderWidth||!s->riderHeight)return result(d,receipt.status=Status::unavailableDestination);
            if(!s->cold.riderPresentation->begin()){
                if(!s->cold.riderPresentation->end())return s->fault(d,Status::cleanup);
                return result(d,receipt.status=Status::unavailableDestination);
            }
            if(!s->renderer->retainPublishedOriginalUiSource(s->riderOldImage,d.renderer))return s->fault(d,Status::renderer);
            retained=true;
        }
        const auto status=s->active->hall->input(input,receipt.hall,d.hall);
        if(receipt.hall.movementAccepted){
            if(!retained||!s->active->hall->movementInProgress())return s->fault(d,Status::session);
            s->riderMoving=true;return result(d,receipt.status=Status::ok);
        }
        if(retained){
            if(!s->renderer->releaseRetainedOriginalUiSource(d.renderer)||!s->cold.riderPresentation->end())return s->fault(d,Status::cleanup);
            s->riderOldImage={};
        }
        if(status==HallStatus::confirmProposed){
            // Tournament Cross 1E3FC0: Win7 / Unlock10 / Garage13 screen request.
            s->hallProposal=receipt.hall.routeProposal;s->hallConfirm=true;const auto& proposal=s->hallProposal.decision;
            const Route target{proposal.request.targetScreen,proposal.request.targetPage};
            if(s->pending||!game::originalUiHallConfirmShape50KG(proposal)||!s->active->hall->confirmProposalCurrent(s->hallProposal))
                return s->fault(d,Status::transition,0x1E3FC0);
            const bool ready=same(target,{13,1})?s->prepareGarageFromScreen(s->hallProposal.serial,proposal.request.sourcePC,receipt,d):
                same(target,{7,1})?s->winInputsReady()&&s->prepareDestination(target,receipt,d,2):
                same(target,{10,1})?s->unlockInputsReady()&&s->prepareDestination(target,receipt,d,2):
                // 1E41C4: the non-tournament Hall (Free Play race return, P+34 = 0) -> Course 6/1.
                same(target,{6,1})?s->cold.profile&&s->cold.profile->mode34==0&&s->courseInputsReady(0)&&
                    s->prepareDestination(target,receipt,d,0):
                false;
            if(!ready){s->hallConfirm=false;s->hallProposal={};
                return s->faulted?d.status:result(d,receipt.status=Status::unavailableDestination,proposal.request.sourcePC);}
            if(!s->active->hall->confirmProposalCurrent(s->hallProposal))return s->fault(d,Status::transition,0x1E3FC0);
            auto admitted=proposal;
            if(admitted.admitted||admitted.action!=game::OriginalUiRouteAction50KG::unavailable||
               admitted.blockers!=static_cast<std::uint32_t>(game::OriginalUiRouteBlocker50KG::destinationOwner))return s->fault(d,Status::transition);
            admitted.admitted=true;admitted.blockers=0;admitted.action=game::OriginalUiRouteAction50KG::request;
            d.transition=s->active->transition->requestRouteDecision(admitted);
            if(d.transition!=Transition::ok||s->active->hall->notifyConfirmAccepted(s->hallProposal,d.hall)!=HallStatus::ok)
                return s->fault(d,Status::transition,proposal.request.sourcePC);
        }else if(status==HallStatus::unavailableDestination&&receipt.hall.confirmRoute==game::OriginalUiHallConfirmRoute50KG::ending){
            // STAND-IN (session side): 1E40A0 end scene 17DE10(App,0x28,3,0) has
            // no native receiver; nothing is committed and the page stays open.
            d.raceReturnSourcePC=0x1E40A0;d.raceReturnDetail="Hall Cross end scene has no native receiver";
            return result(d,receipt.status=Status::unavailableDestination,0x1E40A0);
        }else if(status==HallStatus::backProposed){
            s->hallProposal=receipt.hall.routeProposal;const auto& proposal=s->hallProposal.decision;
            if(s->pending||!game::originalUiHallBackShape50KG(proposal)||!s->active->hall->routeProposalCurrent(s->hallProposal))
                return s->fault(d,Status::transition);
            if(!s->prepareDestination({12,1},receipt,d))return s->faulted?d.status:result(d,receipt.status=Status::unavailableDestination);
            if(!s->active->hall->routeProposalCurrent(s->hallProposal))return s->fault(d,Status::transition);
            auto admitted=proposal;
            if(admitted.admitted||admitted.action!=game::OriginalUiRouteAction50KG::unavailable||
               admitted.blockers!=static_cast<std::uint32_t>(game::OriginalUiRouteBlocker50KG::destinationOwner))return s->fault(d,Status::transition);
            admitted.admitted=true;admitted.blockers=0;admitted.action=game::OriginalUiRouteAction50KG::request;
            d.transition=s->active->transition->requestRouteDecision(admitted);
            if(d.transition!=Transition::ok||s->active->hall->notifyRouteAccepted(s->hallProposal,d.hall)!=HallStatus::ok)
                return s->fault(d,Status::transition,proposal.request.sourcePC);
        }else if(status!=HallStatus::ok&&status!=HallStatus::noChange&&status!=HallStatus::unavailableDestination)
            return s->fault(d,Status::session,d.hall.sourcePC);
        else return result(d,receipt.status=status==HallStatus::ok?Status::ok:status==HallStatus::noChange?Status::noChange:Status::unavailableDestination);
    }else if(s->active->win){
        OriginalUiWinSessionInputReceipt50PD wr;OriginalUiWinSessionDiagnostic50PD wd;
        const auto status=s->active->win->input(input,wr,wd);
        if(status==WinStatus::routeProposed){
            // 2089D0 Cross: Unlock10 (208A28) when 187E30 is pending, else Garage13 (208A48).
            s->winProposal=wr.routeProposal;const auto& proposal=s->winProposal.decision;const auto& r=proposal.request;
            const Route target{r.targetScreen,r.targetPage};
            if(s->pending||!s->active->win->routeProposalCurrent(s->winProposal)||
               r.kind!=game::OriginalUiRouteKind50KG::changeScreen||r.sourceScreen!=7||r.sourcePage!=1||
               (!same(target,{10,1})&&!same(target,{13,1}))||proposal.inputPC!=0x2089D0||proposal.profileChanges.count)
                return s->fault(d,Status::transition,0x2089D0);
            const bool ready=same(target,{13,1})?s->prepareGarageFromScreen(s->winProposal.serial,r.sourcePC,receipt,d):
                s->unlockInputsReady()&&s->prepareDestination(target,receipt,d,2);
            if(!ready){s->winProposal={};return s->faulted?d.status:result(d,receipt.status=Status::unavailableDestination,r.sourcePC);}
            if(!s->active->win->routeProposalCurrent(s->winProposal))return s->fault(d,Status::transition,0x2089D0);
            auto admitted=proposal;
            if(admitted.admitted||admitted.blockers!=static_cast<std::uint32_t>(game::OriginalUiRouteBlocker50KG::destinationOwner))
                return s->fault(d,Status::transition,0x2089D0);
            admitted.admitted=true;admitted.blockers=0;admitted.action=game::OriginalUiRouteAction50KG::request;
            d.transition=s->active->transition->requestRouteDecision(admitted);
            if(d.transition!=Transition::ok||s->active->win->notifyRouteAccepted(s->winProposal,wd)!=WinStatus::ok)
                return s->fault(d,Status::transition,r.sourcePC);
        }else{
            const auto mapped=status==WinStatus::ok?Status::ok:status==WinStatus::noChange?Status::noChange:
                status==WinStatus::unavailableDestination?Status::unavailableDestination:Status::session;
            if(mapped==Status::session)return s->fault(d,mapped,wd.sourcePC);return result(d,receipt.status=mapped,wd.sourcePC);
        }
    }else if(s->active->unlock){
        OriginalUiUnlockSessionInputReceipt50PD ur;OriginalUiUnlockSessionDiagnostic50PD ud;
        const auto status=s->active->unlock->input(input,ur,ud);
        if(status==UnlockStatus::routeProposed){
            s->unlockProposal=ur.routeProposal;const auto& proposal=s->unlockProposal.decision;const auto& r=proposal.request;
            const bool reshow=s->unlockProposal.next==UnlockNext::reshow;
            if(s->pending||!s->active->unlock->routeProposalCurrent(s->unlockProposal)||
               !game::originalUiUnlockRouteShape50PD(proposal,s->unlockProposal.next))
                return s->fault(d,Status::transition,0x20B480);
            bool ready=false;
            if(reshow)ready=s->active->ownsRoute({10,1}); // Same manager, page vtable+A4 (20B654).
            else if(r.targetScreen==13)ready=s->prepareGarageFromScreen(s->unlockProposal.serial,r.sourcePC,receipt,d);
            // 20B6B0 (P+34 != 2, the Free Play race-return Unlock): Course 6/1.
            else if(r.targetScreen==6)ready=s->cold.profile&&s->cold.profile->mode34==0&&s->courseInputsReady(0)&&
                s->prepareDestination({6,1},receipt,d,0);
            if(!ready){s->unlockProposal={};return s->faulted?d.status:result(d,receipt.status=Status::unavailableDestination,r.sourcePC);}
            if(!s->active->unlock->routeProposalCurrent(s->unlockProposal))return s->fault(d,Status::transition,0x20B480);
            auto admitted=proposal;
            if(admitted.admitted||admitted.action!=game::OriginalUiRouteAction50KG::unavailable||
               admitted.blockers!=static_cast<std::uint32_t>(game::OriginalUiRouteBlocker50KG::destinationOwner))
                return s->fault(d,Status::transition,0x20B480);
            admitted.admitted=true;admitted.blockers=0;admitted.action=game::OriginalUiRouteAction50KG::request;
            d.transition=s->active->transition->requestRouteDecision(admitted);
            if(d.transition!=Transition::ok||s->active->unlock->notifyRouteAccepted(s->unlockProposal,ud)!=UnlockStatus::ok)
                return s->fault(d,Status::transition,r.sourcePC);
        }else{
            const auto mapped=status==UnlockStatus::ok?Status::ok:status==UnlockStatus::noChange?Status::noChange:
                status==UnlockStatus::unavailableDestination?Status::unavailableDestination:Status::session;
            if(mapped==Status::session)return s->fault(d,mapped,ud.sourcePC);return result(d,receipt.status=mapped,ud.sourcePC);
        }
    }else if(s->active->rider){
        const auto status=s->active->rider->input(input,receipt.rider,d.rider);
        if(status==RiderStatus::moveProposed){
            if(!s->cold.riderPresentation||!s->cold.riderPresentation->available()||!s->renderer||
               !s->cold.application->clock101A50||!s->riderWidth||!s->riderHeight)
                return result(d,receipt.status=Status::unavailableDestination);
            if(!s->stageRiderMove(*s->active,receipt.rider,d)){
                Diagnostic cleanup;
                if(!s->discardRiderStage(*s->active,cleanup)){d.gpu=cleanup.gpu;return s->fault(d,Status::cleanup);}
                return result(d,receipt.status=Status::unavailableDestination);
            }
            if(!s->cold.riderPresentation->begin()){
                Diagnostic cleanup;
                if(!s->discardRiderStage(*s->active,cleanup)){d.gpu=cleanup.gpu;return s->fault(d,Status::cleanup);}
                if(!s->cold.riderPresentation->end())return s->fault(d,Status::cleanup);
                return result(d,receipt.status=Status::unavailableDestination);
            }
            // Preserve exactly the prior published RGBA image before native
            // hidden incoming submissions reuse the source render target.
            if(!s->renderer->retainPublishedOriginalUiSource(s->riderOldImage,d.renderer))
                return s->fault(d,Status::renderer);
            const auto moved=s->active->rider->commitMove(receipt.rider,*s->renderer,d.renderer,d.rider);
            if(moved!=RiderStatus::ok){
                if(!s->renderer->releaseRetainedOriginalUiSource(d.renderer))return s->fault(d,Status::cleanup);
                s->riderOldImage={};
                if(!s->cold.riderPresentation->end())return s->fault(d,Status::cleanup);
                if(moved==RiderStatus::unavailableDestination){
                    Diagnostic cleanup;
                    if(!s->discardRiderStage(*s->active,cleanup)){d.gpu=cleanup.gpu;return s->fault(d,Status::cleanup);}
                    return result(d,receipt.status=Status::unavailableDestination);
                }
                return s->fault(d,Status::session,d.rider.sourcePC);
            }
            if(!s->publishRiderMove(*s->active,d))return s->fault(d,Status::cleanup);
            s->riderMoving=true;
            return result(d,receipt.status=Status::ok);
        }
        if(status==RiderStatus::backProposed||status==RiderStatus::confirmProposed){
            const bool confirm=status==RiderStatus::confirmProposed;
            s->riderProposal=receipt.rider.routeProposal;const auto& proposal=s->riderProposal.decision;
            const auto& request=proposal.request;
            const auto mode=s->cold.profile->mode34;
            const bool pageChange=request.kind==game::OriginalUiRouteKind50KG::changePage;
            const Route target{request.targetScreen,request.targetPage};
            if(s->pending||!s->active->rider->routeProposalCurrent(s->riderProposal)||
               !same(s->active->currentRoute(),{5,request.sourcePage})||request.sourceScreen!=5)return s->fault(d,Status::transition);
            if(pageChange){
                if(mode!=1||!s->active->ownsRoute(target)||!(confirm?same(target,{5,2}):same(target,{5,1})))
                    return result(d,receipt.status=Status::unavailableDestination);
            }else{
                const bool tournament=confirm&&mode==2;
                if(request.kind!=game::OriginalUiRouteKind50KG::changeScreen||!same(target,{static_cast<std::uint8_t>(confirm?(tournament?9:6):4),1}))
                    return s->fault(d,Status::transition);
                if(confirm&&(!(tournament?s->tournamentInputsReady(proposal.selectedRider):s->courseInputsReady(mode))||
                    !riderCanConfirm(*s->cold.riderProfile,proposal.selectedRider)))return result(d,receipt.status=Status::unavailableDestination);
                if(!s->prepareDestination(target,receipt,d,mode))return s->faulted?d.status:result(d,receipt.status=Status::unavailableDestination);
            }
            if(!s->active->rider->routeProposalCurrent(s->riderProposal))return s->fault(d,Status::transition);
            auto admitted=proposal;
            if(admitted.admitted||admitted.action!=game::OriginalUiRouteAction50KG::unavailable||
               admitted.blockers!=static_cast<std::uint32_t>(game::OriginalUiRouteBlocker50KG::destinationOwner))return s->fault(d,Status::transition);
            admitted.blockers=0;admitted.admitted=true;admitted.action=game::OriginalUiRouteAction50KG::request;
            d.transition=s->active->transition->requestRouteDecision(admitted);
            if(d.transition!=Transition::ok||s->active->rider->notifyRouteAccepted(s->riderProposal,d.rider)!=RiderStatus::ok)
                return s->fault(d,Status::transition,proposal.request.sourcePC);
        }else{
            const auto mapped=status==RiderStatus::ok?Status::ok:status==RiderStatus::noChange?Status::noChange:
                status==RiderStatus::unavailableDestination?Status::unavailableDestination:Status::session;
            if(mapped==Status::session)return s->fault(d,mapped);return result(d,receipt.status=mapped);
        }
    }else if(s->active->tournament){
        const auto status=s->active->tournament->input(input,receipt.tournament,d.tournament);
        if(status==TournamentStatus::garageProposed){
            const auto& proposal=receipt.tournament.routeProposal;
            const auto& decision=proposal.decision;const auto& request=decision.request;
            if(s->pending||!s->active->tournament->routeProposalCurrent(proposal)||
               request.kind!=game::OriginalUiRouteKind50KG::changeScreen||request.sourceScreen!=9||
               request.sourcePage!=1||request.targetScreen!=13||request.targetPage!=1||
               request.sourcePC!=0x1F241C||decision.inputPC!=0x1F2310||decision.profileChanges.count||
               decision.admitted||decision.action!=game::OriginalUiRouteAction50KG::unavailable||
               decision.blockers!=static_cast<std::uint32_t>(game::OriginalUiRouteBlocker50KG::destinationOwner))
                return s->fault(d,Status::transition,0x1F241C);
            receipt.requested={13,1};
            d.garage.proposalSerial=proposal.serial;d.garage.requestSourcePC=0x1F241C;
            std::uint32_t pause=0;
            if(!s->cold.applicationAnimation.readPause11C(pause)||!s->garageDestinationFrontend||
               !s->garageDestinationFrontend->materialApplicationOwner){
                d.garage.status=OriginalUiGarageDestinationStatus50KG::rootOwner;
                d.garage.pendingSourcePC=0x1B823C;
            }else{
                auto& frontend=*s->garageDestinationFrontend;
                frontend.materialApplicationOwner->prepareGarageDestinationResources1F241C(
                    frontend,proposal,d.garage,receipt.coldInterval);
            }
            if(d.garage.status!=OriginalUiGarageDestinationStatus50KG::resourcesPrepared)
                return result(d,receipt.status=Status::unavailableDestination,d.garage.pendingSourcePC);
            try{
                s->pending=std::make_unique<Storage::Manager>();s->pending->owner=s;s->pending->initialRoute={13,1};
                s->pending->garageResourcesPrepared=true;s->pending->garageOrigin=proposal;
            }catch(...){return result(d,receipt.status=Status::allocation,0x1F241C);}
            s->tournamentProposal=proposal;
            auto admitted=decision;admitted.admitted=true;admitted.blockers=0;admitted.action=game::OriginalUiRouteAction50KG::request;
            d.transition=s->active->transition->requestRouteDecision(admitted);
            if(d.transition!=Transition::ok||s->active->tournament->notifyRouteAccepted(proposal,d.tournament)!=TournamentStatus::ok)
                return s->fault(d,Status::transition,0x1F241C);
            // Actual constructor/loader is deferred until the outgoing source
            // frame is submitted and Tournament's real source owner retires.
        }else if(status==TournamentStatus::backProposed||status==TournamentStatus::continueProposed){
            s->tournamentProposal=receipt.tournament.routeProposal;const auto& proposal=s->tournamentProposal.decision;
            const bool continuing=status==TournamentStatus::continueProposed;
            const std::uint8_t target=continuing?6:5;const std::uint32_t routePC=continuing?0x1F2374:0x1F23C8;
            if(s->pending||!s->active->tournament->routeProposalCurrent(s->tournamentProposal)||
               proposal.request.kind!=game::OriginalUiRouteKind50KG::changeScreen||proposal.request.sourceScreen!=9||
               proposal.request.sourcePage!=1||proposal.request.targetScreen!=target||proposal.request.targetPage!=1||
               proposal.request.sourcePC!=routePC||proposal.inputPC!=0x1F2310||proposal.profileChanges.count)
                return s->fault(d,Status::transition);
            if(!(continuing?s->courseInputsReady(2):s->riderInputsReady())||!s->renderer->originalUiSourceRgbaAvailable())return result(d,receipt.status=Status::unavailableDestination);
            if(!s->prepareDestination({target,1},receipt,d,2))return s->faulted?d.status:result(d,receipt.status=Status::unavailableDestination);
            if(!s->active->tournament->routeProposalCurrent(s->tournamentProposal))return s->fault(d,Status::transition);
            auto admitted=proposal;
            if(admitted.admitted||admitted.action!=game::OriginalUiRouteAction50KG::unavailable||
               admitted.blockers!=static_cast<std::uint32_t>(game::OriginalUiRouteBlocker50KG::destinationOwner))return s->fault(d,Status::transition);
            admitted.blockers=0;admitted.admitted=true;admitted.action=game::OriginalUiRouteAction50KG::request;
            d.transition=s->active->transition->requestRouteDecision(admitted);
            if(d.transition!=Transition::ok||s->active->tournament->notifyRouteAccepted(s->tournamentProposal,d.tournament)!=TournamentStatus::ok)
                return s->fault(d,Status::transition,proposal.request.sourcePC);
        }else{
            const auto mapped=status==TournamentStatus::ok?Status::ok:status==TournamentStatus::noChange?Status::noChange:
                status==TournamentStatus::unavailableDestination?Status::unavailableDestination:Status::session;
            if(mapped==Status::session)return s->fault(d,mapped,d.tournament.sourcePC);return result(d,receipt.status=mapped);
        }
    }else if(s->active->course){
        const auto status=s->active->course->input(input,receipt.course,d.course);
        if(status==CourseStatus::confirmProposed){
            s->courseProposal=receipt.course.routeProposal;
            OriginalUiRiderProfileOwner50KG::CourseRaceSelection selection;
            if(!s->courseLaunchProposal(selection,&d.courseLoad))return result(d,receipt.status=Status::unavailableDestination,0x1DED58);
            auto admitted=s->courseProposal.decision;
            if(admitted.admitted||admitted.action!=game::OriginalUiRouteAction50KG::unavailable||
               admitted.blockers!=static_cast<std::uint32_t>(game::OriginalUiRouteBlocker50KG::courseLaunchOwner))
                return s->fault(d,Status::transition);
            admitted.blockers=0;admitted.admitted=true;admitted.action=game::OriginalUiRouteAction50KG::request;
            d.transition=s->active->transition->requestRouteDecision(admitted);
            if(d.transition!=Transition::ok||s->active->course->notifyRouteAccepted(s->courseProposal,d.course)!=CourseStatus::ok)
                return s->fault(d,Status::transition,0x1DED58);
        }else if(status==CourseStatus::backProposed){
            s->courseProposal=receipt.course.routeProposal;const auto& proposal=s->courseProposal.decision;
            const auto mode=s->active->course->intendedMode();
            const bool toTournament=mode==2;
            const std::uint8_t page=mode==1?2:1;
            const std::uint8_t target=toTournament?9:5;
            if(s->pending||!s->active->course->routeProposalCurrent(s->courseProposal)||
               proposal.request.kind!=game::OriginalUiRouteKind50KG::changeScreen||proposal.request.sourceScreen!=6||
               proposal.request.sourcePage!=1||proposal.request.targetScreen!=target||proposal.request.targetPage!=page||
               proposal.profileChanges.count!=(toTournament?0u:mode==1?3u:4u)||(toTournament&&proposal.request.sourcePC!=0x1DF0B4))return s->fault(d,Status::transition);
            if(!s->courseInputsReady(mode)||!s->riderInputsReady()||!s->renderer->originalUiSourceRgbaAvailable())
                return result(d,receipt.status=Status::unavailableDestination);
            if(!s->prepareDestination({target,page},receipt,d,mode))return s->faulted?d.status:result(d,receipt.status=Status::unavailableDestination);
            if(!s->active->course->routeProposalCurrent(s->courseProposal))return s->fault(d,Status::transition);
            auto admitted=proposal;
            if(admitted.admitted||admitted.action!=game::OriginalUiRouteAction50KG::unavailable||
               admitted.blockers!=static_cast<std::uint32_t>(game::OriginalUiRouteBlocker50KG::destinationOwner))return s->fault(d,Status::transition);
            admitted.blockers=0;admitted.admitted=true;admitted.action=game::OriginalUiRouteAction50KG::request;
            d.transition=s->active->transition->requestRouteDecision(admitted);
            if(d.transition!=Transition::ok||s->active->course->notifyRouteAccepted(s->courseProposal,d.course)!=CourseStatus::ok)
                return s->fault(d,Status::transition,proposal.request.sourcePC);
        }else{
            const auto mapped=status==CourseStatus::ok?Status::ok:status==CourseStatus::noChange?Status::noChange:
                status==CourseStatus::unavailableDestination?Status::unavailableDestination:Status::session;
            if(mapped==Status::session)return s->fault(d,mapped);return result(d,receipt.status=mapped);
        }
    }else return s->fault(d,Status::session);
    receipt.routeAccepted=true;receipt.requested=s->active->transition->snapshot().requested;
    s->mainProposal={};s->optionsProposal={};s->hallProposal={};s->riderProposal={};s->courseProposal={};s->tournamentProposal={};s->hallConfirm=false;s->winProposal={};s->unlockProposal={};return result(d,receipt.status=Status::routeAccepted);
}
Status OriginalUiFrontend50KG::update(const OriginalUiMainSessionUpdate50KG& input,
    OriginalUiFrontendUpdateReceipt50KG& receipt,Diagnostic& d) noexcept {
    d={};receipt={};auto* s=storage_.get();if(!s)return result(d,Status::notActive);
    if(s->garageActive()){
        if(s->inOperation)return result(d,Status::busy);if(s->faulted){d=s->failure;return d.status;}
        if(!s->activated||s->quit||s->closing)return result(d,Status::notActive);
        if(s->queued||s->updates!=s->submittedUpdate)return result(d,Status::busy);
        Storage::GarageCall operation(*s,Storage::GarageOperation::update);
        if(!s->sourceCurrent())return s->fault(d,Status::session,0x140CE0);
        auto& frontend=*s->garageDestinationFrontend;const auto& root=*frontend.materialApplicationOwner;
        // Actual Frontend SourceTiming is the sole dt producer. Never tick the
        // detached Transition/immutable menu render or prepare audio again.
        if(!root.prepareNextGarageFrame140CE0(frontend,d.garageRuntime,d.garageDetail)||
           !root.continueGarageRootUpdate140CE0(frontend,d.garageRuntime,d.garageDetail))
            return s->fault(d,Status::session,d.garageRuntime.sourcePC);
        OriginalUiGarageNativeState50KG actual;
        if(!root.observeGarageRuntime50KG(frontend,*s->active->garage,actual)||!actual.loaded||
           !actual.rootReturned||!actual.timingCommitted||actual.targetPublished||!actual.publication)
            return s->fault(d,Status::session,0x140D60);
        s->frameRendered=false;s->frameSubmitted=false;++s->updates;
        receipt.accepted=true;receipt.sequence=s->updates;receipt.source={13,1};
        receipt.update.elapsedSeconds=static_cast<float>(actual.updateSeconds);receipt.update.paused=actual.paused;
        receipt.sourceTimingCommitted=true;receipt.sourcePublication=actual.publication;
        return result(d,Status::ok,0x140D60);
    }
    if(s->inOperation||s->garageTextureDraw)return result(d,Status::busy);if(s->faulted){d=s->failure;return d.status;}
    if(!s->activated)return result(d,Status::notActive);
    if(s->quit||s->closing)return result(d,Status::quit);
    // Do not discard an accepted source frame, especially the unique +440
    // endpoint. Its actual renderer submission precedes any next source tick.
    if(s->queued||s->updates!=s->submittedUpdate)return result(d,Status::busy);
    Operation operation(s->inOperation);s->frameRendered=false;s->frameSubmitted=false;
    if(!s->sourceCurrent()||!s->processReady())return s->fault(d,Status::session);
    auto& m=*s->active;
    if(m.course&&m.course->snapshot().deferred14D0==1){
        // Native equivalent of1DFE18..1DFE78: all Course images/materials are
        // already resident in the exact immutable bank. Retire submitted GPU
        // work and rebind that real bank; do not fake original DMA completion,
        // replace images, reconstruct the manager or emulate video registers.
        if(!s->renderer||s->bank!=&m||!s->verifyCourseBank(m,d)||
           !s->drainBankWork(d,receipt.bankDrain)||
           !s->publishResidentBank(*m.textures(),*m.gpu,d,receipt.coldInterval))return s->fault(d,Status::renderer,0x1DFE18);
        if(m.course->completeSelectionRefresh(d.course)!=CourseStatus::ok)return s->fault(d,Status::session,0x1DFE58);
    }
    OriginalUiWinSessionDiagnostic50PD wd;OriginalUiUnlockSessionDiagnostic50PD ud;
    const bool prepared=m.win?m.win->prepareUpdateAudio(input,wd)==WinStatus::ok:
        m.unlock?m.unlock->prepareUpdateAudio(input,ud)==UnlockStatus::ok:m.main?m.main->prepareUpdateAudio(input,d.main)==MainStatus::ok:m.options?
        m.options->prepareUpdateAudio(input,d.options)==OptionsStatus::ok:m.hall?m.hall->prepareUpdateAudio(input,d.hall)==HallStatus::ok:m.rider?m.rider->prepareUpdateAudio(input,d.rider)==RiderStatus::ok:
        m.course?m.course->prepareUpdateAudio(input,d.course)==CourseStatus::ok:m.tournament&&m.tournament->prepareUpdateAudio(input,d.tournament)==TournamentStatus::ok;
    if(!prepared)return s->fault(d,Status::session,0x234440);
    if(m.rider&&m.transition->snapshot().lifecycle==Life::selectRequestedPage&&
       m.rider->retirePageSubmission(*s->renderer,d.renderer,d.rider)!=RiderStatus::ok)return s->fault(d,Status::renderer);
    d.transition=m.transition->tick();
    if(s->faulted)return s->fault(d,Status::session);
    if(d.transition!=Transition::ok&&d.transition!=Transition::noChange&&d.transition!=Transition::pending&&d.transition!=Transition::queued)
        return s->fault(d,Status::transition,0x2A3C80);
    const bool updated=m.win?m.win->update(input,wd)==WinStatus::ok:
        m.unlock?m.unlock->update(input,ud)==UnlockStatus::ok:m.main?m.main->update(input,d.main)==MainStatus::ok:m.options?
        m.options->update(input,d.options)==OptionsStatus::ok:m.hall?m.hall->update(input,d.hall)==HallStatus::ok:m.rider?m.rider->update(input,d.rider)==RiderStatus::ok:
        m.course?m.course->update(input,d.course)==CourseStatus::ok:m.tournament&&m.tournament->update(input,d.tournament)==TournamentStatus::ok;
    if(!updated)return s->fault(d,Status::session,m.win?wd.sourcePC:m.unlock?ud.sourcePC:0);
    if(const auto shared=s->cold.application->sharedDialogs;shared&&!m.main&&!m.options&&!m.rider){
        // Main/Options/Rider already run the same470 call immediately before their
        // real47C update. Other native managers must not freeze global state.
        OriginalUiSharedDialogs50KG::Diagnostic sd;
        if(!shared->advance4702048F0(input.elapsedSeconds,sd)){
            std::fprintf(stderr,"shared_dialog_470_update failed status=%u pc=%x screen=%u\n",unsigned(sd.status),sd.sourcePC,unsigned(m.currentRoute().screen));
            return s->fault(d,Status::session,sd.sourcePC);}
        game::OriginalUiControllerPopupPlan50KG plan;
        if(game::OriginalUiControllerPopup50KG::update(s->cold.application->controllerPopupState,input.elapsedSeconds,plan)!=
           game::OriginalUiControllerPopupStatus50KG::ok)return s->fault(d,Status::session,0x206420);
        s->cold.application->controllerPopupState=plan.state;
    }
    if(m.options&&(m.options->pendingAutomaticMemoryCardReturn(s->optionsProposal)||m.options->pendingAutomaticCreditsReturn(s->optionsProposal))){
        const auto& proposal=s->optionsProposal.decision;
        if((!game::originalUiMemoryCardReturnShape50KG(proposal)&&!game::originalUiCreditsReturnShape50KG(proposal))||proposal.admitted||
           proposal.action!=game::OriginalUiRouteAction50KG::unavailable||
           proposal.blockers!=static_cast<std::uint32_t>(game::OriginalUiRouteBlocker50KG::destinationOwner)||
           !m.ownsRoute({12,1})||s->pending||
           !m.options->routeProposalCurrent(s->optionsProposal))return s->fault(d,Status::transition,proposal.request.sourcePC);
        auto admitted=proposal;admitted.blockers=0;admitted.admitted=true;
        admitted.action=game::OriginalUiRouteAction50KG::request;
        d.transition=m.transition->requestRouteDecision(admitted);
        if(d.transition!=Transition::ok||m.options->notifyRouteAccepted(s->optionsProposal,d.options)!=OptionsStatus::ok)
            return s->fault(d,Status::transition,proposal.request.sourcePC);
        s->optionsProposal={};
    }
    if(!s->refreshRiderBank(m,d,receipt)||!s->verifyCourseBank(m,d))return s->fault(d,d.status);
    ++s->updates;receipt.accepted=true;receipt.sequence=s->updates;receipt.update=input;receipt.source=m.currentRoute();
    return result(d,Status::ok);
}
Status OriginalUiFrontend50KG::render(const OriginalUiMainFrameClock50KG& clock,Diagnostic& d) noexcept {
    d={};auto* s=storage_.get();if(!s)return result(d,Status::notActive);
    if(s->garageActive()){
        if(s->inOperation)return result(d,Status::busy);if(s->faulted){d=s->failure;return d.status;}
        if(!s->activated||s->quit||s->closing)return result(d,Status::notActive);
        if(!s->updates||s->renderedUpdate==s->updates)return result(d,Status::invalidInput);
        Operation operation(s->inOperation);OriginalUiGarageNativeState50KG actual;
        const auto* frontend=s->garageDestinationFrontend;
        if(!s->sourceCurrent()||!frontend->materialApplicationOwner->observeGarageRuntime50KG(*frontend,*s->active->garage,actual)||
           !actual.rootReturned||!actual.timingCommitted||actual.targetPublished)
            return s->fault(d,Status::renderer,0x140844);
        // Root already performed the complete actual render callback chain.
        // This observes that target; it does not manufacture a SourceFrame.
        s->renderedUpdate=s->updates;++s->renders;s->frameRendered=true;return result(d,Status::ok);
    }
    if(s->inOperation||s->garageTextureDraw)return result(d,Status::busy);if(s->faulted){d=s->failure;return d.status;}
    if(!s->activated)return result(d,Status::notActive);
    if(s->quit||s->closing)return result(d,Status::quit);
    if(!s->updates||s->renderedUpdate==s->updates)return result(d,Status::invalidInput);
    Operation operation(s->inOperation);s->frameRendered=false;s->frameSubmitted=false;
    if(!s->sourceCurrent())return s->fault(d,Status::session);
    auto& m=*s->active;auto renderClock=clock;
    if(s->riderMoving&&((m.rider&&!m.rider->snapshot().deferred4EC)||(m.hall&&!m.hall->snapshot().deferred1460))){
        if(!s->finishRiderMovement(d))return s->fault(d,Status::renderer,0x25D2F0);
        // The source samples material time only after the blocking video
        // effect returns. Keep the application's active/cold exclusions rather
        // than copying raw wall time or advancing the page a second time.
        if(!s->cold.riderPresentation->materialClock(renderClock))return s->fault(d,Status::session);
    }
    if(const auto shared=s->cold.application->sharedDialogs){OriginalUiSharedDialogs50KG::Diagnostic sd;
        if(!shared->invisible470204AC0(sd)&&
           (!m.options||!m.options->admitSharedMenu470(*shared)))
            return s->fault(d,Status::session,sd.sourcePC);
        if(!m.main&&!m.options&&!m.rider&&s->cold.application->controllerPopupState.active3CC)
            return s->fault(d,Status::session,0x206420);
    }
    if(m.win||m.unlock){
        OriginalUiWinSessionDiagnostic50PD wd;OriginalUiUnlockSessionDiagnostic50PD ud;
        const bool done=m.win?m.win->render(clock,wd)==WinStatus::ok&&m.win->sourceFrame():
            m.unlock->render(clock,ud)==UnlockStatus::ok&&m.unlock->sourceFrame();
        if(!done)return s->fault(d,Status::session,m.win?wd.sourcePC:ud.sourcePC);
        s->renderedUpdate=s->updates;++s->renders;s->frameRendered=true;return result(d,Status::ok);
    }
    const bool rendered=m.main?m.main->render(clock,d.main)==MainStatus::ok:m.options?
        m.options->render({clock.known,clock.advanceAnimations,clock.milliseconds,clock.applicationAnimation},d.options)==OptionsStatus::ok:
        m.hall?m.hall->render(renderClock,d.hall)==HallStatus::ok:m.rider?m.rider->render({renderClock.known,renderClock.advanceAnimations,renderClock.milliseconds,renderClock.applicationAnimation},d.rider)==RiderStatus::ok:
        m.course?m.course->render({clock.known,clock.advanceAnimations,clock.milliseconds,clock.applicationAnimation},d.course)==CourseStatus::ok:
        m.tournament&&m.tournament->render(clock,d.tournament)==TournamentStatus::ok;
    if(!rendered||(m.main?!m.main->sourceFrame():m.rider?!m.rider->sourceFrame():m.options?!m.options->sourceFrame():m.hall?!m.hall->sourceFrame():m.tournament?!m.tournament->sourceFrame():!m.draw()))return s->fault(d,Status::session);
    s->renderedUpdate=s->updates;++s->renders;s->frameRendered=true;return result(d,Status::ok);
}
Status OriginalUiFrontend50KG::submit(VehicleWindowGl50DS& renderer,std::int32_t width,std::int32_t height,Diagnostic& d) noexcept {
    d={};auto* s=storage_.get();if(!s)return result(d,Status::notActive);
    if(s->garageActive()){
        if(s->inOperation)return result(d,Status::busy);if(s->faulted){d=s->failure;return d.status;}
        if(!s->activated||s->quit||s->closing)return result(d,Status::notActive);
        if(&renderer!=s->renderer||!s->frameRendered||s->frameSubmitted||s->renderedUpdate!=s->updates)
            return result(d,Status::invalidInput);
        Storage::GarageCall operation(*s,Storage::GarageOperation::submit);
        if(!s->sourceCurrent())return s->fault(d,Status::session,0x140A68);
        auto& frontend=*s->garageDestinationFrontend;
        if(!frontend.materialApplicationOwner->publishGarageTarget140A68(frontend,width,height,d.renderer,d.garageDetail))
            return s->fault(d,Status::renderer,0x140A68);
        s->frameSubmitted=true;s->submittedUpdate=s->updates;++s->submissions;return result(d,Status::ok);
    }
    if(s->inOperation||s->garageTextureDraw)return result(d,Status::busy);if(s->faulted){d=s->failure;return d.status;}
    if(!s->activated)return result(d,Status::notActive);
    if(s->quit||s->closing)return result(d,Status::quit);
    if(&renderer!=s->renderer||s->bank!=s->active.get()||!s->frameRendered||s->frameSubmitted||s->renderedUpdate!=s->updates)
        return result(d,Status::invalidInput);
    Operation operation(s->inOperation);
    if(!s->sourceCurrent())return s->fault(d,Status::session);
    if(s->active->rider||s->active->hall){const auto* frame=s->active->rider?s->active->rider->sourceFrame():s->active->hall->sourceFrame();
        if(!frame)return s->fault(d,Status::renderer);
        if(s->riderMoving){OriginalUiSourceSubmission50KN hidden;
            if(!renderer.submitOriginalUiSourceUnpublished(*frame,width,height,hidden,d.renderer)||!d.renderer.originalUiSourceAccepted)
                return s->fault(d,Status::renderer);
        }else if(!renderer.submitOriginalUiSourceRgba(*frame,width,height,d.renderer)||!d.renderer.originalUiAccepted)
            return s->fault(d,Status::renderer);
        s->riderWidth=width;s->riderHeight=height;
    }else if(s->active->options||s->active->main||s->active->tournament||s->active->win||s->active->unlock){
        const auto* frame=s->active->options?s->active->options->sourceFrame():s->active->main?s->active->main->sourceFrame():
            s->active->win?s->active->win->sourceFrame():s->active->unlock?s->active->unlock->sourceFrame():s->active->tournament->sourceFrame();
        if(!frame||!renderer.submitOriginalUiSourceRgba(*frame,width,height,d.renderer)||!d.renderer.originalUiAccepted)
            return s->fault(d,Status::renderer);
    }else{const auto* draw=s->active->draw();
        if(!draw||!renderer.submitOriginalUi(*draw,width,height,d.renderer)||!d.renderer.originalUiAccepted)return s->fault(d,Status::renderer);
    }
    s->frameSubmitted=true;s->submittedUpdate=s->updates;++s->submissions;return result(d,Status::ok);
}
Status OriginalUiFrontend50KG::commitDeferred(VehicleWindowGl50DS& renderer,Diagnostic& d) noexcept {
    OriginalUiFrontendDeferredReceipt50KG receipt;
    return commitDeferred(renderer,receipt,d);
}
Status OriginalUiFrontend50KG::commitDeferred(VehicleWindowGl50DS& renderer,
    OriginalUiFrontendDeferredReceipt50KG& receipt,Diagnostic& d) noexcept {
    d={};receipt={};auto* s=storage_.get();if(!s)return result(d,Status::notActive);
    if(s->garageActive()){
        if(s->inOperation)return result(d,Status::busy);if(s->faulted){d=s->failure;return d.status;}
        if(!s->activated||s->quit||s->closing)return result(d,Status::notActive);
        if(!s->queued)return result(d,Status::noChange);
        if(&renderer!=s->renderer||!s->frameSubmitted||s->submittedUpdate!=s->updates||s->pending||s->retiring||
           s->queue.flags!=2||s->queue.screen!=9||s->queue.page!=1||s->queue.sourcePC!=0x2A3F70||
           s->active->garage->profileOwnerForReturn17DE10()!=s->cold.riderProfile)
            return result(d,Status::invalidInput,0x2A3F70);
        Storage::GarageCall operation(*s,Storage::GarageOperation::retire);
        if(!s->sourceCurrent()||!s->drainBankWork(d,receipt.bankDrain)||!s->retireSource(*s->active,d))
            return s->fault(d,Status::cleanup,d.garageRuntime.sourcePC);
        // Root2A3510 has retired actual source children and released its native
        // capsule. Only the genuine unchanged profile receipt remains.
        if(s->garageTextureDraw||!s->garageBankCurrent()||s->ownsLightManager())
            return s->fault(d,Status::cleanup,0x2A3B04);
        s->garageOperation=Storage::GarageOperation::none;
        receipt.coldInterval.measured=true;receipt.coldInterval.begin=rr::game::HostTimeSource50RA::now();
        const bool prepared=s->build(s->pending,{9,1},d,2)&&s->pending->tournament&&
            s->pending->garageReturnOrigin==s->active->garage&&s->pending->prepared()&&
            renderer.bindOriginalUiTextures(*s->pending->textures(),*s->pending->gpu,d.renderer);
        receipt.coldInterval.end=rr::game::HostTimeSource50RA::now();
        receipt.coldInterval.nanoseconds=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
            receipt.coldInterval.end-receipt.coldInterval.begin).count());
        if(!prepared)return s->fault(d,d.status==Status::ok?Status::session:d.status,d.sourcePC);
        if(!s->pending->tournament->acceptEntryProfileCommit(s->pending->garageReturnOrigin))
            return s->fault(d,Status::session,0x17DE10);
        s->pending->garageReturnOrigin.reset();
        if(!s->enterLightManager(*s->cold.tournament,d))return s->fault(d,Status::session,d.lightManager.sourcePC);
        s->bank=s->pending.get();s->activating=s->pending.get();
        d.transition=s->pending->transition->bindInitialPage(9,1,s->callbacks(*s->pending));s->activating=nullptr;
        if(d.transition!=Transition::ok||s->faulted)return s->fault(d,Status::transition,0x2A3C10);
        s->retiring=std::move(s->active);s->active=std::move(s->pending);
        s->queued=false;s->queue={};s->frameRendered=false;s->frameSubmitted=false;s->renderedUpdate=s->updates;
        ++s->switches;
        if(!s->release(s->retiring,d)||!s->release(s->garageRestoration,d))return s->fault(d,Status::cleanup);
        s->nativeGarageRoot=nullptr; // Its boot bank has retired with the Garage.
        return result(d,Status::ok);
    }
    if(s->inOperation||s->garageTextureDraw)return result(d,Status::busy);if(s->faulted){d=s->failure;return d.status;}
    if(!s->activated)return result(d,Status::notActive);
    if(s->quit||s->closing)return result(d,Status::quit);if(!s->queued)return result(d,Status::noChange);
    if(&renderer!=s->renderer||s->bank!=s->active.get()||!s->frameSubmitted||s->submittedUpdate!=s->updates||s->retiring)
        return result(d,Status::invalidInput);
    Operation operation(s->inOperation);
    const auto old=s->active->transition->snapshot();const Route target{static_cast<std::uint8_t>(s->queue.screen),static_cast<std::uint8_t>(s->queue.page)};
    if(s->queue.flags==9){
        OriginalUiRiderProfileOwner50KG::CourseRaceSelection actual;
        if(!old.applicationRequestQueued||old.lifecycle!=Life::queueCourse||!s->active->course||s->pending||
           !s->active->course->snapshot().launchAccepted||!s->ownsLightManager()||
           !s->cold.riderProfile->courseRaceSnapshot(actual)||!s->cold.courseRaceDestination||
           !s->cold.courseRaceDestination->admits(actual))return s->fault(d,Status::transition,0x2A3F98);
        if(!renderer.finishSubmittedWork(d.renderer)||!d.renderer.submittedWorkCompleted)return s->fault(d,Status::renderer);
        s->active->course->drain();
        if(!s->releaseLightManager(d))return s->fault(d,Status::cleanup,d.lightManager.sourcePC);
        // Keep immutable texture/model owners pinned because the same renderer
        // retains their bank pointers. close() retires them after the race.
        s->launchSelection=actual;s->courseLaunchReady=true;s->activated=false;
        s->queued=false;s->frameRendered=false;s->frameSubmitted=false;
        return result(d,Status::courseLaunchReady,0x2A3F98);
    }
    if(!old.applicationRequestQueued||old.lifecycle!=Life::queueScreen||!same(old.requested,target)||!s->destination(target))return s->fault(d,Status::transition);
    if(!s->ownsLightManager())return s->fault(d,Status::session,0x148110);
    if(same(target,{13,1})){
        // Source screen: Tournament9 (1F241C) or Hall11/Win7/Unlock10 (1D1950
        // resources prepared at their Cross). Each retires the same way.
        const bool screenSource=s->active->hall||s->active->win||s->active->unlock;
        if(!s->pending->garageResourcesPrepared||s->pending->garage||s->garageRestoration||
           !(s->active->tournament||screenSource)||(screenSource&&!s->cold.application->sharedDialogs)||
           !s->garageDestinationFrontend||!s->garageDestinationFrontend->materialApplicationOwner)
            return s->fault(d,Status::transition,0x1B823C);
        if(!s->drainBankWork(d,receipt.bankDrain)||!s->retireSource(*s->active,d)||!s->releaseLightManager(d))
            return s->fault(d,Status::cleanup,0x2A3510);
        // Immutable bank survives source teardown. It is NOT a second live
        // source Session and never supplies Garage geometry or history.
        s->garageRestoration=std::move(s->active);s->active=std::move(s->pending);s->bank=s->garageRestoration.get();
        s->queued=false;s->queue={};s->frameRendered=false;s->frameSubmitted=false;s->renderedUpdate=s->updates;
        s->active->garageEntryAttempted=true;s->garageOperation=Storage::GarageOperation::entry;
        receipt.coldInterval.measured=true;receipt.coldInterval.begin=rr::game::HostTimeSource50RA::now();
        auto& frontend=*s->garageDestinationFrontend;
        const bool loaded=frontend.materialApplicationOwner->loadPreparedGarageManager1D1950(
            frontend,s->cold.fonts,s->active->garage,d.garageRuntime,d.garageDetail);
        receipt.coldInterval.end=rr::game::HostTimeSource50RA::now();
        receipt.coldInterval.nanoseconds=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
            receipt.coldInterval.end-receipt.coldInterval.begin).count());
        s->garageOperation=Storage::GarageOperation::none;
        if(!loaded||!s->active->prepared())return s->fault(d,Status::session,d.garageRuntime.sourcePC);
        ++s->switches;return result(d,Status::ok);
    }
    const auto* destinationArchive=s->pending->main?s->cold.mainMenu.get():
        (s->pending->options?s->cold.options.get():s->pending->hall?s->cold.hall.get():
         s->pending->win?s->cold.win.get():s->pending->unlock?s->cold.unlock.get():s->pending->rider?s->cold.rider.get():s->pending->course?s->cold.course.get():s->pending->tournament?s->cold.tournament.get():nullptr);
    if(!destinationArchive)return s->fault(d,Status::unavailableDestination,0x1CCD88);
    if(s->pending->rider){
        const auto* demand=s->pending->rider->residencyDemand();
        if(!demand||!s->pending->rider->residencyProposalCurrent(*demand)||
           !s->renderer->prevalidateRiderTextures(*demand,*s->pending->gpu,s->pending->riderValidation,d.renderer))
            return s->fault(d,Status::renderer);
    }
    if(!s->drainBankWork(d,receipt.bankDrain))return s->fault(d,Status::renderer);
    if(s->pending->rider&&!s->pending->rider->consumeEntryResidency())return s->fault(d,Status::session);
    if(!s->retireSource(*s->active,d))return s->fault(d,Status::cleanup);
    if(s->active->tournament&&s->pending->course){
        if(!s->pending->tournamentCourseOrigin||
           !s->pending->course->acceptTournamentContinueCommit(*s->pending->tournamentCourseOrigin))return s->fault(d,Status::session,0x1F2374);
        s->pending->tournamentCourseOrigin.reset();
    }
    if(s->active->course&&s->pending->tournament)s->active->course->drain();
    if(s->active->tournament&&s->pending->rider){
        game::OriginalUiTournamentPredecessorRetirement50KG retirement;
        if(!s->pending->tournamentPredecessor||
           !s->active->tournament->retirePredecessorInventory(s->pending->tournamentPredecessor,retirement,d.tournament)||
           !s->pending->rider->acceptTournamentPredecessorRetirement(retirement,d.rider))return s->fault(d,Status::cleanup);
    }
    if(s->pending->rider){
        const auto* demand=s->pending->rider->residencyDemand();
        if(!demand||!s->renderer->commitRiderTextures(*demand,s->pending->riderValidation,d.renderer))return s->fault(d,Status::renderer);
    }else if(!s->publishResidentBank(*s->pending->textures(),*s->pending->gpu,d,receipt.coldInterval))return s->fault(d,Status::renderer);
    // All outgoing source submissions have completed. Switch the shared light
    // manager BEFORE incoming page callbacks, while retaining old cold/GPU
    // resources for the existing retirement boundary. Page-only Options
    // changes never call this function and keep the same manager generation.
    if(!s->releaseLightManager(d))return s->fault(d,Status::cleanup,d.lightManager.sourcePC);
    if(!s->enterLightManager(*destinationArchive,d))return s->fault(d,Status::session,d.lightManager.sourcePC);
    s->bank=s->pending.get();s->activating=s->pending.get();
    d.transition=s->pending->transition->bindInitialPage(target.screen,target.page,s->callbacks(*s->pending));s->activating=nullptr;
    if(d.transition!=Transition::ok||s->faulted)return s->fault(d,Status::transition,0x2A3C10);
    s->retiring=std::move(s->active);s->active=std::move(s->pending);
    s->queued=false;s->queue={};s->frameRendered=false;s->frameSubmitted=false;
    s->renderedUpdate=s->updates; // Fresh destination needs its own real update.
    ++s->switches;
    if(!s->release(s->retiring,d))return s->fault(d,Status::cleanup);
    return result(d,Status::ok);
}
Status OriginalUiFrontend50KG::retireGarageBeforeClose(Diagnostic& d) noexcept {
    d={};auto* s=storage_.get();if(!s)return result(d,Status::noChange);
    if(s->inOperation)return result(d,Status::busy);
    Storage::GarageCall operation(*s,Storage::GarageOperation::retire);bool retired=false;
    for(auto* m:{s->active.get(),s->pending.get(),s->retiring.get()}){
        if(!m||!same(m->initialRoute,{13,1})||!m->garageEntryAttempted||m->garageRetired)continue;
        // Source manager custody is transferred only into active. A later
        // native handle may remain in retiring, but only after this exact
        // Root retirement has already created garageRetired.
        if(m!=s->active.get()||!m->garage||!s->retireSource(*m,d))
            return result(d,Status::cleanup,d.garageRuntime.sourcePC);
        retired=true;
    }
    if(s->garageTextureDraw)return result(d,Status::cleanup,0x105990);
    return result(d,retired?Status::ok:Status::noChange);
}
bool OriginalUiFrontend50KG::observeCourseRaHandoff50LA(
    const ::original_main_entry50KG::Application& root,
    const ::original_main_entry50KG::Frontend& frontend,
    OriginalUiRiderProfileOwner50KG::CourseRaceSelection& selected,
    std::shared_ptr<::original_main_entry50KG::RaceDisplayLifetime50LA>& display)const noexcept {
    selected={};display.reset();const auto* s=storage_.get();
    if(!s||s->courseRetirementThread!=std::this_thread::get_id())return false;
    const auto sameOwner=[](const auto& a,const auto& b)noexcept {
        return a.get()==b.get()&&!a.owner_before(b)&&!b.owner_before(a);
    };
    if(root.garageAudioOwnerThread_!=std::this_thread::get_id()||
       &frontend.coordinator!=this||frontend.materialApplicationOwner!=&root||
       s->garageDestinationFrontend!=&frontend||s->cold.application!=root.state||
       !sameOwner(s->cold.profile,root.profile)||!sameOwner(s->cold.riderProfile,root.riderProfile)||
       !root.riderProfile||!root.videoOwner_||!root.nativeCollectorFifoOwner_||
       !sameOwner(s->cold.video.lifetime,root.videoOwner_)||
       !s->courseLaunchReady||!s->courseLaunchTaken||s->activated||s->faulted||s->quit||
       s->inOperation||s->pending||s->retiring||s->garageRestoration||s->queued||s->garageTextureDraw||
       !s->active||!s->active->course||!same(s->active->initialRoute,{6,1})||
       !s->active->course->snapshot().launchAccepted||s->bank!=s->active.get()||
       !s->renderer||!s->renderer->initialized()||s->lightManagerEntered||
       s->closing)return false;
    OriginalUiRiderProfileOwner50KG::CourseRaceSelection current;
    if(!root.riderProfile->courseRaceSnapshot(current))return false;
    const auto& accepted=s->launchSelection;
    if(accepted.course!=7||accepted.planet!=2||current.course!=accepted.course||
       current.planet!=accepted.planet||current.rider!=accepted.rider||current.subtype!=accepted.subtype||
       current.laps!=accepted.laps||current.entrants!=accepted.entrants||
       current.packed1125C!=accepted.packed1125C||current.mode34!=accepted.mode34)return false;
    const auto actual=root.raceDisplayOwner50LA_.lock();
    if(!actual||actual->application_!=&root||actual->video_!=root.videoOwner_||
       actual->generation_!=root.raceDisplayGeneration50LA_||
       &actual->renderer_!=s->renderer||!actual->frontendOwnerCurrent50KG()||!actual->canRetain())return false;
    selected=accepted;display=actual;return true;
}
Status OriginalUiFrontend50KG::close(Diagnostic& d) noexcept {
    // Diagnostic only: name the first refusal so an unresolved close is not
    // silent. It changes no owner, order or result.
    const auto refuse=[&d](const char* step,Status status,std::uint32_t pc=0)noexcept {
        result(d,status,pc);
        std::fprintf(stderr,"frontend_close_refused owner=coordinator step=%s status=%u pc=%x renderer_operation=%s"
            " renderer_cleanup_incomplete=%d light_pc=%x gpu_error=%u\n",step,unsigned(status),unsigned(d.sourcePC),
            d.renderer.operation?d.renderer.operation:"",int(d.renderer.cleanupIncomplete),
            unsigned(d.lightManager.sourcePC),unsigned(d.gpu.error));
        return status;
    };
    d={};auto* s=storage_.get();if(!s)return result(d,Status::noChange);
    if(ownsGarageCustody()||(s->active&&same(s->active->initialRoute,{13,1})&&s->active->garageEntryAttempted)){
        const auto retired=retireGarageBeforeClose(d);
        if(retired!=Status::ok&&retired!=Status::noChange)return refuse("garage_retire_before_close",retired,d.sourcePC);
    }
    if(s->inOperation||s->garageTextureDraw)return refuse("busy_in_operation",Status::busy);
    // Cancel only acquired unpublished native prefixes before ordinary Scope
    // consumers (including Shared470 pre-close). Validate all before mutation.
    {
        Operation operation(s->inOperation);
        for(auto* manager:{s->retiring.get(),s->pending.get(),s->active.get(),s->garageRestoration.get()})
            if(manager&&manager->optionsNativeInputs&&manager->optionsNativeInputs->construction&&
               !manager->optionsNativeInputs->constructionAbortCurrent())return refuse("options_native_abort_current",Status::cleanup);
        for(auto* manager:{s->retiring.get(),s->pending.get(),s->active.get(),s->garageRestoration.get()})
            if(manager&&manager->optionsNativeInputs&&manager->optionsNativeInputs->construction&&
               !manager->optionsNativeInputs->abortConstructionNative())return refuse("options_native_abort",Status::cleanup);
    }
    // A failed/unsubmitted bounded Main/Options/Rider callback owns its own real
    // Display pin. Retire only that authenticated Session before the general
    // dependent gate, otherwise close would wait for the pin it must release.
    // This does not retire any unrelated manager, primitive, Garage or FIFO.
    if(s->renderer){if(const auto shared=s->cold.application->sharedDialogs){
        Operation operation(s->inOperation);
        decltype(s->active.get()) ownMenu=nullptr;std::uint8_t ownKind=0;
        for(auto* manager:{s->retiring.get(),s->pending.get(),s->active.get(),s->garageRestoration.get()}){
            if(!manager)continue;
            const bool mainMatch=manager->main&&!manager->mainRetired&&shared->menu470CloseOwnerCurrent(*manager->main,*s->renderer);
            const bool optionsMatch=manager->options&&!manager->optionsRetired&&shared->menu470CloseOwnerCurrent(*manager->options,*s->renderer);
            const bool riderMatch=manager->rider&&!manager->riderRetired&&shared->menu470CloseOwnerCurrent(*manager->rider,*s->renderer);
            const auto matches=unsigned(mainMatch)+unsigned(optionsMatch)+unsigned(riderMatch);
            if(matches>1u||(matches&&ownMenu))return refuse("shared_menu470_owner_ambiguous",Status::cleanup,0x204A00);
            if(matches){ownMenu=manager;ownKind=mainMatch?1u:optionsMatch?2u:3u;}
        }
        if(shared->menu470Owner()||shared->menuUpdateFailedOwner_){
            if(!ownMenu)return refuse("shared_menu470_owner_unmatched",Status::cleanup,0x204A00);
            if(ownKind==1u){
                if(ownMenu->main->teardownSource(s->renderer,d.main)!=MainStatus::ok)return refuse("shared_menu470_main_teardown",Status::cleanup);
                ownMenu->mainRetired=true;
            }else if(ownKind==2u){
                if(ownMenu->options->teardownSource(s->renderer,d.options)!=OptionsStatus::ok)return refuse("shared_menu470_options_teardown",Status::cleanup);
                ownMenu->optionsRetired=true;
            }else{
                if(ownMenu->rider->teardownSource(s->renderer,d.renderer,d.rider)!=RiderStatus::ok)return refuse("shared_menu470_rider_teardown",Status::cleanup);
                ownMenu->riderRetired=true;
            }
        }
    }}
    // Unrelated dependent pins still reject before closing/frame flags, Rider
    // end, or any other source-owner retirement. Keep every backing intact.
    if(s->renderer&&s->renderer->hasSessionDependents50LA()) {
        d.renderer.error=VehicleWindowError50DS::request;
        d.renderer.operation="dependent primitive retirement must precede frontend close";
        d.renderer.cleanupIncomplete=true;
        return refuse("renderer_session_dependents",Status::cleanup);
    }
    {
        Operation operation(s->inOperation);s->closing=true;s->frameRendered=false;s->frameSubmitted=false;
        if(s->cold.riderPresentation&&!s->cold.riderPresentation->end())return refuse("rider_presentation_end",Status::cleanup);
        if(s->renderer){
            // Source owner retirement must occur while the exact live renderer
            // context exists. Failed retirement retains every owner for retry.
            for(auto* manager:{s->retiring.get(),s->pending.get(),s->active.get(),s->garageRestoration.get()})
                if(manager&&!s->retireSource(*manager,d))return refuse("manager_retire_source",Status::cleanup,d.sourcePC);
            if(const auto shared=s->cold.application->sharedDialogs){OriginalUiSharedDialogs50KG::Diagnostic sd;
                if(!shared->retireAttached142590(sd))return refuse("shared_dialogs_retire_142590",Status::cleanup,sd.sourcePC);}
            // Retain the exact borrowed object even if failed close ended
            // resource ownership. An idempotent successful retry clears it.
            if(!s->renderer->close(d.renderer))return refuse("renderer_close",Status::cleanup);
            s->renderer=nullptr;s->bank=nullptr;
        }
        if(!s->release(s->retiring,d))return refuse("release_retiring",Status::cleanup,d.sourcePC);
        if(!s->release(s->pending,d))return refuse("release_pending",Status::cleanup,d.sourcePC);
        if(!s->release(s->active,d))return refuse("release_active",Status::cleanup,d.sourcePC);
        if(!s->release(s->garageRestoration,d))return refuse("release_garage_restoration",Status::cleanup,d.sourcePC);
        if(!s->release(s->raceReturnBoot,d))return refuse("release_race_return_boot",Status::cleanup,d.sourcePC);
        // Cleanup retries retain this lease until every renderer/session/GPU
        // consumer is gone. Per-manager release above must not touch it.
        if(!s->releaseLightManager(d))return refuse("release_light_manager",Status::cleanup,d.lightManager.sourcePC);
        if(const auto shared=s->cold.application->sharedDialogs){std::string error;
            if(!shared->inputs_.root||!shared->inputs_.root->finishSharedUiDispatcherAfterBanks1B7140(error))
                return refuse("shared_dispatcher_finish_1B7140",Status::cleanup,0x1B7140);
        }
    }
    storage_.reset();return result(d,Status::ok);
}
bool OriginalUiFrontend50KG::takeCourseLaunch(OriginalUiRiderProfileOwner50KG::CourseRaceSelection& out)noexcept{
    auto* s=storage_.get();if(!s||s->faulted||s->quit||s->closing||s->inOperation||s->garageTextureDraw||!s->courseLaunchReady||s->courseLaunchTaken)return false;
    out=s->launchSelection;s->courseLaunchTaken=true;return true;
}
bool OriginalUiFrontend50KG::borrowsRenderer(const VehicleWindowGl50DS& renderer) const noexcept {
    return storage_&&storage_->renderer==&renderer;
}
bool OriginalUiFrontend50KG::ownsGarageCustody() const noexcept {
    const auto* s=storage_.get();if(!s)return false;
    for(const auto* m:{s->active.get(),s->pending.get(),s->retiring.get()})if(m&&m->garage)return true;
    return false;
}
void OriginalUiFrontend50KG::requestQuit() noexcept {
    auto* s=storage_.get();if(!s||s->inOperation||(s->garageTextureDraw&&!s->garageActive()))return;
    s->quit=true;s->frameRendered=false;s->frameSubmitted=false;
    if(s->active){if(s->active->main)s->active->main->requestQuit();if(s->active->options)s->active->options->requestQuit();if(s->active->hall)s->active->hall->requestQuit();
        if(s->active->rider)s->active->rider->requestQuit();if(s->active->course)s->active->course->requestQuit();if(s->active->tournament)s->active->tournament->requestQuit();
        if(s->active->win)s->active->win->requestQuit();if(s->active->unlock)s->active->unlock->requestQuit();}
}
namespace {
// Off by default (RR_GARAGE_PROOF_SHADOW=1): every Garage-free snapshot/route
// read is also taken through the full snapshot() and must agree field by field.
bool frontendSnapshotShadow50KG()noexcept{
    static const bool on=[]{const char* v=std::getenv("RR_GARAGE_PROOF_SHADOW");return v&&v[0]=='1'&&!v[1];}();
    return on;
}
thread_local bool frontendFullSnapshot50KG=false;
bool sameRoute50KG(game::OriginalUiTransitionRoute50KG a,game::OriginalUiTransitionRoute50KG b)noexcept{
    return a.screen==b.screen&&a.page==b.page;
}
void requireSameGarageFreeSnapshot50KG(const OriginalUiFrontendSnapshot50KG& a,const OriginalUiFrontendSnapshot50KG& b)noexcept{
    const auto& t=a.transition;const auto& u=b.transition;
    const bool same=a.prepared==b.prepared&&a.active==b.active&&a.faulted==b.faulted&&a.quitRequested==b.quitRequested&&
        a.deferredQueue==b.deferredQueue&&a.frameSubmitted==b.frameSubmitted&&a.courseLaunchReady==b.courseLaunchReady&&
        sameRoute50KG(a.route,b.route)&&sameRoute50KG(a.preparedDestination,b.preparedDestination)&&
        t.bound==u.bound&&sameRoute50KG(t.current,u.current)&&sameRoute50KG(t.requested,u.requested)&&
        t.lifecycle==u.lifecycle&&t.phase==u.phase&&t.applicationRequestQueued==u.applicationRequestQueued&&
        t.initialRestartPending==u.initialRestartPending&&
        a.updates==b.updates&&a.renders==b.renders&&a.submissions==b.submissions&&a.switches==b.switches&&
        a.lightCacheState==b.lightCacheState&&a.lightManagerGeneration==b.lightManagerGeneration&&
        a.lightManagerEntered==b.lightManagerEntered&&
        a.rider.deferred4EC==b.rider.deferred4EC&&a.rider.rider4C4==b.rider.rider4C4&&a.rider.slot4C8==b.rider.slot4C8&&
        a.course.selectedCourse44==b.course.selectedCourse44&&a.course.selectedPlanet40==b.course.selectedPlanet40;
    if(!same){std::fprintf(stderr,"garage_proof_shadow_mismatch site=frontend_snapshot_without_garage\n");std::fflush(stderr);std::terminate();}
}
}
OriginalUiFrontendSnapshot50KG OriginalUiFrontend50KG::snapshot() const noexcept {rr::game::EntityForestReadScope50LA forestReadScope50LA;
    const bool outer=frontendFullSnapshot50KG;frontendFullSnapshot50KG=true;
    auto out=snapshotWithoutGarageRuntime();frontendFullSnapshot50KG=outer;
    const auto* s=storage_.get();if(!s)return out;
    if(s->garageActive()&&s->garageDestinationFrontend&&s->garageDestinationFrontend->materialApplicationOwner){
        OriginalUiGarageNativeState50KG actual;
        if(s->garageDestinationFrontend->materialApplicationOwner->observeGarageRuntime50KG(*s->garageDestinationFrontend,*s->active->garage,actual)){
            out.garageLoaded=actual.loaded;out.garageRootReturned=actual.rootReturned;out.garageTimingCommitted=actual.timingCommitted;
            out.garageTargetPublished=actual.targetPublished;out.garagePublication=actual.publication;
            out.garageManagerLifecycle=actual.managerLifecycle;out.garageManagerTransition=actual.managerTransition;
            out.garageSelectedStat=actual.selectedStat;out.garageAperture=actual.aperture;
        }
    }
    return out;
}
game::OriginalUiTransitionRoute50KG OriginalUiFrontend50KG::route() const noexcept {
    const auto* s=storage_.get();
    const auto out=s&&s->active?s->active->currentRoute():game::OriginalUiTransitionRoute50KG{};
    if(frontendSnapshotShadow50KG()&&!frontendFullSnapshot50KG&&!sameRoute50KG(out,snapshot().route)){
        std::fprintf(stderr,"garage_proof_shadow_mismatch site=frontend_route\n");std::fflush(stderr);std::terminate();}
    return out;
}
OriginalUiFrontendSnapshot50KG OriginalUiFrontend50KG::snapshotWithoutGarageRuntime() const noexcept {rr::game::EntityForestReadScope50LA forestReadScope50LA;
    if(frontendSnapshotShadow50KG()&&!frontendFullSnapshot50KG){
        frontendFullSnapshot50KG=true;const auto light=snapshotWithoutGarageRuntime();frontendFullSnapshot50KG=false;
        requireSameGarageFreeSnapshot50KG(light,snapshot());return light;
    }
    OriginalUiFrontendSnapshot50KG out;const auto* s=storage_.get();if(!s)return out;
    out.prepared=s->prepared;out.active=s->activated;out.faulted=s->faulted;out.quitRequested=s->quit;
    out.courseLaunchReady=s->courseLaunchReady;out.deferredQueue=s->queued;out.frameSubmitted=s->frameSubmitted;out.queuedRequest=s->queue;
    out.updates=s->updates;out.renders=s->renders;out.submissions=s->submissions;out.switches=s->switches;
    if(s->cold.lightManager){out.lightCacheState=s->cold.lightManager->cacheState();
        out.lightManagerGeneration=s->cold.lightManager->managerGeneration();}
    out.lightManagerEntered=s->ownsLightManager();
    if(s->active){out.route=s->active->currentRoute();if(s->active->transition)out.transition=s->active->transition->snapshot();
        if(s->active->main)out.main=s->active->main->snapshot();if(s->active->options)out.options=s->active->options->snapshot();if(s->active->hall)out.hall=s->active->hall->snapshot();
        if(s->active->rider)out.rider=s->active->rider->snapshot();if(s->active->course)out.course=s->active->course->snapshot();if(s->active->tournament)out.tournament=s->active->tournament->snapshot();
        if(s->active->win){const auto w=s->active->win->snapshot();out.winBound=w.bound;out.screenPageShown=w.pageShown;
            out.screenInputShown=w.inputContainerShown;out.screenFramePublished=w.framePublished;out.screenAperture=w.aperture;
            out.winCircuit=w.circuit.circuit;out.winPlace=w.circuit.place;out.winCareer=w.career;}
        if(s->active->unlock){const auto u=s->active->unlock->snapshot();out.unlockBound=u.bound;out.screenPageShown=u.pageShown;
            out.screenInputShown=u.inputContainerShown;out.screenFramePublished=u.framePublished;out.screenAperture=u.aperture;
            out.unlockPod2D40=u.pod2D40;out.unlockActivations=u.activations;out.unlockGrants=u.grants;out.unlockFirstPending=u.pending.first();}}
    if(s->pending)out.preparedDestination=s->pending->initialRoute;return out;
}
const OriginalUiMainSession50KG* OriginalUiFrontend50KG::mainSession() const noexcept {return storage_&&storage_->active?storage_->active->main.get():nullptr;}
const OriginalUiOptionsSession50KG* OriginalUiFrontend50KG::optionsSession() const noexcept {return storage_&&storage_->active?storage_->active->options.get():nullptr;}
const OriginalUiRiderSession50KG* OriginalUiFrontend50KG::riderSession() const noexcept {return storage_&&storage_->active?storage_->active->rider.get():nullptr;}
const OriginalUiCourseSession50KG* OriginalUiFrontend50KG::courseSession() const noexcept {return storage_&&storage_->active?storage_->active->course.get():nullptr;}
const OriginalUiTournamentSession50KG* OriginalUiFrontend50KG::tournamentSession() const noexcept {return storage_&&storage_->active?storage_->active->tournament.get():nullptr;}
const OriginalUiHallOfFameSession50KG* OriginalUiFrontend50KG::hallSession() const noexcept {return storage_&&storage_->active?storage_->active->hall.get():nullptr;}
const OriginalUiCourseDrawResources50KG* OriginalUiFrontend50KG::courseResources() const noexcept {return storage_&&storage_->active?storage_->active->courseResources.get():nullptr;}
const OriginalUiMainDrawResources50KG* OriginalUiFrontend50KG::mainResources() const noexcept {return storage_&&storage_->active?storage_->active->mainResources.get():nullptr;}
const OriginalUiOptionsDrawResources50KG* OriginalUiFrontend50KG::optionsResources() const noexcept {return storage_&&storage_->active?storage_->active->optionsResources.get():nullptr;}
const assets::MaterialTextureAssets50EA* OriginalUiFrontend50KG::textures() const noexcept {return storage_&&storage_->active?storage_->active->textures():nullptr;}
const MaterialTextureGl50EB* OriginalUiFrontend50KG::gpu() const noexcept {return storage_&&storage_->active?storage_->active->gpu.get():nullptr;}
const OriginalUiNativeDraw50KG* OriginalUiFrontend50KG::draw() const noexcept {
    const auto* s=storage_.get();return s&&!s->inOperation&&!s->garageTextureDraw&&!s->faulted&&!s->quit&&!s->closing&&s->frameRendered&&s->active?s->active->draw():nullptr;
}
bool OriginalUiFrontend50KG::beginOptionsManagerPrefix50KG(
    const ::original_main_entry50KG::Application& root)noexcept {
    auto* s=storage_.get();
    if(!s||!s->prepared||!s->activated||s->inOperation||s->faulted||s->quit||s->closing||s->retiring||
       s->garageTextureDraw||s->courseLaunchReady||s->courseLaunchTaken||
       s->updates!=s->submittedUpdate||(s->frameRendered&&!s->frameSubmitted)||
       !s->garageDestinationFrontend||&s->garageDestinationFrontend->coordinator!=this||
       s->garageDestinationFrontend->materialApplicationOwner!=&root)return false;
    auto* m=s->pending?s->pending.get():s->active.get();
    if(!m||!m->optionsNativeInputs||m->owner!=s||!m->options||m->optionsRetired||
       m->initialRoute.screen!=12||!m->prepared())return false;
    auto& n=*m->optionsNativeInputs;
    if(n.issuer!=&root||n.manager!=m||n.frontend!=s||n.session!=m->options.get()||
       n.resources!=m->optionsResources||n.scope!=root.sharedUiScopeOwner_||n.entities!=root.entities()||
       n.video!=root.videoOwner_||n.domain!=root.standardMaterialDomainOwner_||
       !n.lifetime.sameOwner(root.animationClock()))return false;
    if(n.construction)return n.construction->current(this,m);
    if(!n.disposable()||!n.cameraStorage||!n.bankStorage||!s->sourceCurrent()||
       !m->publication||n.archive!=s->cold.options)return false;
    const assets::OriginalUiDat50KG* dat=nullptr;
    if(!n.widgets||!n.widgets->nativeManagerSourceCurrent(n.archive,dat)||dat!=n.dat)return false;
    Operation operation(s->inOperation);
    return n.scope->beginOptionsConstructorPrefix(&root,n.scope,this,m,m->publication,n.construction).okay();
}
bool OriginalUiFrontend50KG::abortOptionsManagerPrefix50KG()noexcept {
    auto* s=storage_.get();if(!s||s->inOperation)return false;
    auto* m=s->pending?s->pending.get():s->active.get();
    if(!m||!m->optionsNativeInputs||!m->optionsNativeInputs->construction)return false;
    Operation operation(s->inOperation);
    return m->optionsNativeInputs->abortConstructionNative();
}
bool OriginalUiFrontend50KG::writeOptionsVideo44Prefix50KG(
    const ::original_main_entry50KG::Application& root)noexcept {
    if(!beginOptionsManagerPrefix50KG(root))return false;
    auto* s=storage_.get();auto* m=s->pending?s->pending.get():s->active.get();
    auto& n=*m->optionsNativeInputs;
    Operation operation(s->inOperation);
    if(n.videoEffect)return n.videoEffect->current(root,n.video,*n.construction,this,m);
    return n.video->acquireOptionsMode2A3A90(root,n.video,*n.construction,this,m,n.videoEffect);
}
bool OriginalUiFrontend50KG::adoptOptionsCameraPrefix50KG(
    const ::original_main_entry50KG::Application& root)noexcept {
    if(!writeOptionsVideo44Prefix50KG(root))return false;
    auto* s=storage_.get();auto* m=s->pending?s->pending.get():s->active.get();
    auto& n=*m->optionsNativeInputs;auto& construction=*n.construction;
    using Phase=game::OriginalUiEntityScope50KG::OptionsConstruction::Phase;
    Operation operation(s->inOperation);
    if(!n.cameraStorage||!n.videoEffect->current(root,n.video,construction,this,m))return false;
    if(construction.phase_==Phase::cameraCold1D05C8||
       construction.phase_==Phase::cameraViewportPrefix1149D4)
        return construction.cameraAcquired_&&construction.cameraOwner_==n.cameraStorage.get()&&
            construction.camera2B0_==&n.cameraStorage->entity_&&
            ((construction.phase_==Phase::cameraCold1D05C8&&
              n.cameraStorage->phase_==game::OriginalFrontendCameraCold50LA::Phase::constructedCold)||
             (construction.phase_==Phase::cameraViewportPrefix1149D4&&
              n.cameraStorage->phase_==game::OriginalFrontendCameraCold50LA::Phase::beforeViewport114A00))&&
            n.cameraStorage->unpublishedAbortCurrent(&root,n.entities);
    if(!construction.completeDerived1D0470())return false;
    // Source1D05C0 reuses the exact v45 allocated Camera owner. Registry
    // capacity failure leaves the completed constructor and Video effect held.
    const auto adopted=game::OriginalFrontendCameraCold50LA::adoptPrepared236180(&root,n.entities,n.cameraStorage);
    if(!adopted.okay())return false;
    // No allocation, callback or failing validation after Camera acquisition.
    construction.cameraOwner_=n.cameraStorage.get();
    construction.camera2B0_=&n.cameraStorage->entity_; // Actual1D05C8 publication.
    construction.cameraAcquired_=true;construction.phase_=Phase::cameraCold1D05C8;
    return true; // Stop before2361C0; no observer, viewport, bank or child grant.
}
bool OriginalUiFrontend50KG::stageOptionsCameraViewportPrefix50KG(
    const ::original_main_entry50KG::Application& root)noexcept {
    if(!adoptOptionsCameraPrefix50KG(root))return false;
    auto* s=storage_.get();auto* m=s->pending?s->pending.get():s->active.get();
    auto& n=*m->optionsNativeInputs;auto& construction=*n.construction;
    using Phase=game::OriginalUiEntityScope50KG::OptionsConstruction::Phase;
    using Camera=game::OriginalFrontendCameraCold50LA;
    Operation operation(s->inOperation);
    if(!n.videoEffect->current(root,n.video,construction,this,m)||
       !n.constructionAbortCurrent())return false;
    if(construction.phase_==Phase::cameraViewportPrefix1149D4)
        return n.cameraStorage->phase_==Camera::Phase::beforeViewport114A00;
    if(construction.phase_!=Phase::cameraCold1D05C8||
       n.cameraStorage->phase_!=Camera::Phase::constructedCold)return false;
    // Actual Options1D05E0 supplies640/448/3FAAAAAB. Reuse the canonical
    // Camera's ordered scalar stores, not Garage's renderer/page authority.
    const auto staged=n.cameraStorage->stageViewportPrefix1149D4(&root,n.entities);
    if(!staged.okay())return false; // Arithmetic rejection precedes all stores.
    construction.phase_=Phase::cameraViewportPrefix1149D4;
    return true; // Stop BEFORE114A00;2361C0 has not returned. No observer/bank.
}
bool OriginalUiFrontend50KG::continueOptionsViewportDrains50KG(
    const ::original_main_entry50KG::Application& root)noexcept {
    auto* s=storage_.get();if(!s||s->inOperation)return false;
    auto* m=s->pending?s->pending.get():s->active.get();
    if(!m||!m->optionsNativeInputs)return false;
    if(!m->optionsNativeInputs->viewportReservation&&!stageOptionsCameraViewportPrefix50KG(root))return false;
    auto& n=*m->optionsNativeInputs;
    Operation operation(s->inOperation);
    if(n.issuer!=&root||!n.construction||!n.videoEffect||
       !n.videoEffect->current(root,n.video,*n.construction,this,m))return false;
    using Camera=game::OriginalFrontendCameraCold50LA;
    if(!n.viewportReservation){
        const auto display=root.raceDisplayOwner50LA_.lock();
        VehicleWindowDiagnostic50DS d;
        if(!display||display->application_!=&root||display->video_!=n.video||
           !display->optionsViewportInitialCurrent50KG(d)||
           n.cameraStorage->phase_!=Camera::Phase::beforeViewport114A00||!n.constructionAbortCurrent())return false;
        const auto prior=display->loadingPriorViewportCamera50LA();
        if(!display->frontendPriorViewportCurrent50LA(prior))return false;
        std::unique_ptr<OriginalOptionsMutationInterlock50KG> next(new(std::nothrow) OriginalOptionsMutationInterlock50KG);
        if(!next||!display->frontendPriorViewportCurrent50LA(prior)||
           display->sourceBufferCount0C_!=2u||display->dispatch_.pendingCallbackDC||
           display->dispatch_.count54||display->dispatch_.count60||
           !next->acquire(&n.video->host))return false;
        if(!display->optionsViewportReservedCurrent50KG(*next)||
           !display->frontendPriorViewportCurrent50LA(prior)||
           display->application_!=&root||display->video_!=n.video||
           !n.videoEffect->current(root,n.video,*n.construction,this,m)||
           n.cameraStorage->phase_!=Camera::Phase::beforeViewport114A00||!n.constructionAbortCurrent()){
            if(!next->release(&n.video->host))std::terminate();return false;
        }
        // No callback/allocation after acquisition and before publication.
        display->pin();n.viewportDisplay=display;n.viewportPriorCamera=prior;n.viewportReservation=std::move(next);
        n.cameraStorage->fields_.count210=display->sourceBufferCount0C_+1u; //114A24
        n.cameraStorage->fields_.count20C=n.cameraStorage->fields_.count210; //114A28
        n.cameraStorage->phase_=Camera::Phase::insideViewport114A00;
    }
    if(!n.viewportReservationCurrent()||n.viewportDrainFailed)return false;
    auto& display=*n.viewportDisplay;
    if(!display.optionsViewportAdvanceCurrent50KG(*n.viewportReservation,n.viewportPriorCamera))return false;
    if(display.dispatch_.pendingCallbackDC||display.dispatch_.count54||display.dispatch_.count60)return false;
    if(n.viewportZoomAttempted)return n.viewportZoomCompleted&&
        n.viewportDrainPhase==2&&n.cameraStorage->phase_==Camera::Phase::afterViewport114A00;
    if(n.cameraStorage->phase_!=Camera::Phase::insideViewport114A00)return false;
    while(n.viewportDrainPhase<2){
        if(!display.optionsViewportAdvanceCurrent50KG(*n.viewportReservation,n.viewportPriorCamera))return false;
        //244D60's D8-disabled branch skips its drain, never245910's second.
        if(n.viewportDrainPhase==0&&!(display.dispatch_.flagsD8&1u)){++n.viewportDrainPhase;continue;}
        VehicleWindowDiagnostic50DS d;
        if(!display.renderer_.finishOptionsViewportWork50KG(*n.viewportReservation,d)||!d.contextWorkCompleted){
            n.viewportDrainFailed=true;return false; // May have issued GL: never blind retry.
        }
        n.viewportDrainGeneration=d.contextDrainGeneration;++n.viewportDrainPhase;
    }
    //245918 observes the genuine prior selection after BOTH drains. a2=0
    // excludes packet/scissor work, but a real App330 prior Camera still owns
    // the reached zoom328/32C writes. Failed reached work is never replayed.
    if(!display.optionsViewportAdvanceCurrent50KG(*n.viewportReservation,n.viewportPriorCamera)||
       !display.frontendPriorViewportCurrent50LA(n.viewportPriorCamera))return false;
    n.viewportZoomAttempted=true;
    if(!display.applyLoadingPriorViewportZoom2458C0(*n.cameraStorage,n.viewportPriorCamera)){
        n.viewportDrainFailed=true;return false;
    }
    n.viewportZoomCompleted=true;
    n.cameraStorage->phase_=Camera::Phase::afterViewport114A00;return true;
}
bool OriginalUiFrontend50KG::continueOptionsCameraSuffix2361C0(
    const ::original_main_entry50KG::Application& root)noexcept {
    auto* s=storage_.get();if(!s||s->inOperation)return false;
    auto* m=s->pending?s->pending.get():s->active.get();
    if(!m||!m->optionsNativeInputs)return false;
    auto& n=*m->optionsNativeInputs;
    // A selected retry must not re-enter either completed drain.
    if(!n.viewportSelected&&!continueOptionsViewportDrains50KG(root))return false;
    Operation operation(s->inOperation);
    using Camera=game::OriginalFrontendCameraCold50LA;
    using Phase=game::OriginalUiEntityScope50KG::OptionsConstruction::Phase;
    if(n.issuer!=&root||!n.construction||!n.videoEffect||!n.cameraStorage||
       !n.videoEffect->current(root,n.video,*n.construction,this,m)||
       !n.viewportReservationCurrent()||n.viewportDrainFailed||n.viewportDrainPhase!=2||!n.viewportZoomCompleted||
       !n.constructionAbortCurrent())return false;
    auto& display=*n.viewportDisplay;auto& camera=*n.cameraStorage;auto& f=camera.fields_;
    if(!display.optionsViewportAdvanceCurrent50KG(*n.viewportReservation,
           n.viewportSelected?n.cameraStorage:n.viewportPriorCamera))return false;
    if(camera.phase_==Camera::Phase::viewportInitialized2361C0)
        return n.viewportSelected&&n.viewportCallbackCount==2&&n.construction->phase_==Phase::cameraViewportComplete2361C0;
    const auto fp=[](std::uint32_t word)noexcept{return Camera::floatFromBits(word);};
    const auto words=[](const std::array<float,16>& input)noexcept {
        Camera::Words16 output{};for(std::size_t i=0;i<16;++i)output[i]=Camera::floatBits(input[i]);return output;
    };
    const auto vector=[&](const Camera::Words4& v)noexcept {
        return assets::TVCameraVector49E{fp(v[0]),fp(v[1]),fp(v[2]),fp(v[3])};
    };
    game::CameraSceneState49F scene;
    scene.look=vector(f.look190);scene.up=vector(f.up1A0);scene.fovDegrees=fp(f.fov1D0);
    scene.rollRadians=fp(f.roll1D4);scene.aspect1F8=fp(f.aspect1F8);
    scene.nearPlane=fp(f.near1FC);scene.farPlane=fp(f.far200);
    while(n.viewportCallbackCount<2){
        if(n.viewportSelected||camera.phase_!=Camera::Phase::afterViewport114A00)return false;
        // Each source virtual+78 invocation is the actual236DD0 target for this
        // canonical Camera type. Precompute the independent known arithmetic;
        // never read the source-unwritten bounds or claim their dependent caches.
        game::CameraViewOutput49F core;float focal=0,angle=0;
        const auto rebuilt=game::rebuildOriginalSceneCore115350(scene,vector(f.position180),
            static_cast<std::int32_t>(f.viewport1E0[2]),core,focal);
        if(rebuilt.status!=game::OriginalCameraStartStatus::complete)return false;
        if(game::computeOriginalGuardAngle2371D0(focal,angle).status!=game::OriginalCameraStartStatus::complete)return false;
        f.viewC0=words(core.view);f.projection80=words(core.projection);
        f.combined100=words(core.combined);f.focal1D8=Camera::floatBits(focal);f.coreKnown=true;
        f.screen140Known=false;f.combinedScreen250Known=false;
        f.guardProjection290Known=false;f.guardCombined2D0Known=false;
        f.guardAngle330=Camera::floatBits(angle);
        ++n.viewportCallbackCount; //1149E0 first,11471C second; no replay.
    }
    if(!n.viewportSelected){
        if(camera.phase_!=Camera::Phase::afterViewport114A00||!(camera.entity_.flags29&1u)||
           !display.optionsViewportAdvanceCurrent50KG(*n.viewportReservation,n.viewportPriorCamera))return false;
        //26F948 selects before its dimension comparison. The reservation owns
        // the exact retained prior selection, not an arbitrary caller owner.
        display.selectFrontendCamera26F940(n.cameraStorage);n.viewportSelected=true;
        camera.phase_=Camera::Phase::selectedBeforeBounds236214;
    }
    if(camera.phase_!=Camera::Phase::selectedBeforeBounds236214||
       !display.optionsViewportPinnedCurrent50KG(n.cameraStorage)||
       display.sourceWidth4_!=static_cast<std::int32_t>(f.fullWidth204)||
       display.sourceHeight8_!=static_cast<std::int32_t>(f.fullHeight208))return false;
    game::OriginalCameraViewportFields numeric;
    const auto prepared=game::prepareOriginalRaceViewport2361C0(numeric,camera.generation_,camera.key_,scene);
    if(prepared.status!=game::OriginalCameraStartStatus::complete)return false;
    //236214 suffix: canonical source fields only, not another Camera owner.
    f.depth310=Camera::floatBits(numeric.depth310);f.depth314=Camera::floatBits(numeric.depth314);
    f.left318=Camera::floatBits(numeric.left318);f.right31C=Camera::floatBits(numeric.right31C);
    f.top320=Camera::floatBits(numeric.top320);f.bottom324=Camera::floatBits(numeric.bottom324);
    f.aspect1F8=Camera::floatBits(scene.aspect1F8);f.matrix140=words(numeric.screen140);f.screen140Known=true;
    f.combinedScreen250=words(numeric.combinedScreen250);f.combinedScreen250Known=true;
    f.guardCombined2D0=words(numeric.guardCombined2D0);f.guardCombined2D0Known=true;
    f.guardX334=Camera::floatBits(numeric.guardX334);f.guardY338=Camera::floatBits(numeric.guardY338);
    //290 stays unknown: later authored pose/rebuild must produce it.
    camera.phase_=Camera::Phase::viewportInitialized2361C0;
    n.construction->phase_=Phase::cameraViewportComplete2361C0;
    return true; // Stop before Options1D05E8 bank/loader; reservation stays held.
}
bool OriginalUiFrontend50KG::prepareOptionsNativeInputs50KG(
    const ::original_main_entry50KG::Application& root)noexcept {
    auto* s=storage_.get();
    if(!s||!s->prepared||!s->activated||s->inOperation||s->faulted||s->quit||s->closing||s->retiring||
       s->garageTextureDraw||s->courseLaunchReady||s->courseLaunchTaken||
       s->updates!=s->submittedUpdate||(s->frameRendered&&!s->frameSubmitted)||
       !s->garageDestinationFrontend||&s->garageDestinationFrontend->coordinator!=this||
       s->garageDestinationFrontend->materialApplicationOwner!=&root||
       s->cold.application!=root.state||s->cold.profile!=root.profile||!s->sourceCurrent())return false;
    // Input preparation may coexist with the outgoing manager. It neither
    // reserves the shared native manager slot nor asserts outgoing retirement.
    auto* m=s->pending?s->pending.get():s->active.get();
    if(!m||m->owner!=s||!m->options||m->optionsRetired||!m->optionsResources||
       !m->optionsResources->loaded()||m->initialRoute.screen!=12||!m->prepared())return false;
    const auto scope=root.sharedUiScopeOwner_;
    const auto entities=root.entities();const auto video=root.videoOwner_;
    const auto domain=root.standardMaterialDomainOwner_;const auto context=root.materialContextOwner_;
    const auto fonts=root.fonts328Owner_;const auto localization=root.sourceLocalization32COwner_;
    std::uint32_t pause=0;
    if(!root.animationClock().readPause11C(pause)||!scope||scope->issuer_!=&root||scope->application_!=entities||
       !scope->live().okay()||!scope->dispatcherLive_||!entities||!video||!video->originalMain||
       !domain||!domain->prepared()||!context||!context->live()||context->videoIdentity()!=video.get()||
       !context->applicationAnimationClock().sameOwner(root.animationClock())||
       context->materialApplication()!=root.materialApplication||!fonts||!localization)return false;
    const auto provider=domain->archiveProvider3E1A70();
    if(!provider)return false;
    const auto* widgets=m->optionsResources->widgets();const assets::OriginalUiDat50KG* dat=nullptr;
    if(!widgets||!widgets->nativeManagerSourceCurrent(s->cold.options,dat)||!dat)return false;
    Operation operation(s->inOperation);
    if(m->optionsNativeInputs){const auto& n=*m->optionsNativeInputs;
        if(n.manager!=m||n.frontend!=s||n.session!=m->options.get()||n.widgets!=widgets||n.dat!=dat||n.issuer!=&root||
           n.scope!=scope||n.entities!=entities||n.video!=video||n.domain!=domain||n.context!=context||
           n.fonts!=fonts||n.localization!=localization||n.resources!=m->optionsResources||n.archive!=s->cold.options||
           !n.lifetime.sameOwner(root.animationClock())||n.authoredWidgetCount!=357||
           n.provider!=provider||!n.cameraStorage||!n.bankStorage||!n.disposable()||
           n.bankAdmitted||n.name194Known||n.lights29CKnown||
           n.widgets154Known||n.pages144Known||n.sourceCount158Known||n.caller394Stored)return false;
        for(std::size_t i=0;i<n.orderedRows.size();++i){const auto& row=n.orderedRows[i];
            if(row.authoredId!=i+1||row.source!=dat->section(row.sectionName)||row.sourceSlotKnown||row.publishedWidget)return false;
            for(std::size_t k=0;k<n.fieldNames.size();++k)
                if(row.fields[k]!=(row.source?row.source->find(n.fieldNames[k]):nullptr))return false;
            if(row.overlayStorage&&(!row.fields[0]||row.fields[0]->text!="Overlay_Text"||
               row.overlayStorage->inputs!=&n||row.overlayStorage->row!=&row||!row.overlayStorage->inert()))return false;
        }
        return true;
    }
    try {
        auto n=std::make_unique<Storage::Manager::OptionsNativeInputs>();
        n->issuer=&root;n->manager=m;n->frontend=s;n->session=m->options.get();n->widgets=widgets;n->dat=dat;
        n->lifetime=root.animationClock();n->scope=scope;n->entities=entities;n->video=video;
        n->domain=domain;n->context=context;n->fonts=fonts;n->localization=localization;
        n->archive=s->cold.options;n->resources=m->optionsResources;
        const auto* general=dat->section("General");assets::OriginalUiPageDiagnostic50KG parse;
        if(!general||!assets::originalUiInteger50KG(*general,"NumberOfWidgets",0,n->authoredWidgetCount,parse,0x1CD83C)||
           n->authoredWidgetCount!=357)return false;
        for(std::size_t i=0;i<n->orderedRows.size();++i){auto& row=n->orderedRows[i];
            row.authoredId=static_cast<std::uint16_t>(i+1);row.sectionName="Widget "+std::to_string(i+1);
            row.source=dat->section(row.sectionName);
            for(std::size_t k=0;k<n->fieldNames.size();++k)row.fields[k]=row.source?row.source->find(n->fieldNames[k]):nullptr;
        }
        // Allocate actual reusable owner storage only. No Camera141300,
        // manager constructor, source field or provider commit is permitted.
        if(!game::OriginalFrontendCameraCold50LA::prepareStorage(&root,entities,n->cameraStorage).okay())return false;
        n->provider=provider;assets::OriginalStandardArchiveProvider50LA::Diagnostic bankDiagnostic;
        if(!assets::OriginalStandardArchiveProvider50LA::prepareUiMount(n->archive,n->bankStorage,bankDiagnostic)||
           !n->disposable())return false;
        // Final actual-owner check. This publishes only disposable native
        // input custody; no source count158/table154 or manager Entity exists.
        const assets::OriginalUiDat50KG* current=nullptr;
        if(m!=(s->pending?s->pending.get():s->active.get())||m->optionsNativeInputs||
           m->options.get()!=n->session||m->optionsResources!=n->resources||
           !widgets->nativeManagerSourceCurrent(n->archive,current)||current!=dat||
           !scope->live().okay()||root.sharedUiScopeOwner_!=scope||
           domain->archiveProvider3E1A70()!=provider)return false;
        m->optionsNativeInputs=std::move(n);return true;
    }catch(...){return false;}
}
bool OriginalUiFrontend50KG::prepareOptionsOverlayTextStorage50KG(
    const ::original_main_entry50KG::Application& root)noexcept {
    // Existing actual Controller/DAT custody, never a replacement parsed DAT.
    // Storage preparation stays before counted construction and bank effects.
    if(!prepareOptionsNativeInputs50KG(root))return false;
    auto* s=storage_.get();auto* m=s->pending?s->pending.get():s->active.get();
    auto& n=*m->optionsNativeInputs;Operation operation(s->inOperation);
    if(n.overlayStorageRetired||n.construction||n.videoEffect||!n.cameraStorage||
       !n.cameraStorage->inertStorageCurrent(n.issuer,n.entities)||!n.disposable()||n.authoredWidgetCount!=357)return false;
    const auto inputsCurrent=[&]()noexcept {
        const assets::OriginalUiDat50KG* current=nullptr;
        return n.issuer==&root&&n.manager==m&&n.frontend==s&&n.session==m->options.get()&&
            n.resources==m->optionsResources&&n.archive==s->cold.options&&n.widgets&&
            n.widgets->nativeManagerSourceCurrent(n.archive,current)&&current==n.dat&&
            n.scope==root.sharedUiScopeOwner_&&n.entities==root.entities()&&!n.construction&&!n.videoEffect&&
            n.cameraStorage->inertStorageCurrent(n.issuer,n.entities)&&n.disposable();
    };
    if(!inputsCurrent())return false;n.overlayStorageAttempted=true;
    try {
        while(n.overlayStorageCursor<n.orderedRows.size()){
            auto& row=n.orderedRows[n.overlayStorageCursor];
            if(!inputsCurrent()||row.authoredId!=n.overlayStorageCursor+1||
               row.source!=n.dat->section(row.sectionName)||row.sourceSlotKnown||row.publishedWidget)return false;
            for(std::size_t k=0;k<n.fieldNames.size();++k)
                if(row.fields[k]!=(row.source?row.source->find(n.fieldNames[k]):nullptr))return false;
            // No row is omitted from source order. Non-text/missing types stay
            // unconstructed and are NOT certified as successful native slots.
            if(row.fields[0]&&row.fields[0]->text=="Overlay_Text"){
                if(!row.overlayStorage){
                    auto outer=std::make_unique<Storage::Manager::OptionsNativeInputs::OptionsOverlayTextStorage>(&n,&row);
                    if(!inputsCurrent())return false;
                    row.overlayStorage=std::move(outer);
                }
                if(!row.overlayStorage->inert())return false;
                if(!row.overlayStorage->firstLine){
                    auto line=std::make_unique<Storage::Manager::OptionsNativeInputs::OptionsTextOverlayStorage>(&n,&row);
                    if(!inputsCurrent())return false;
                    row.overlayStorage->firstLine=std::move(line);
                }
                // One reusable FIRST-line allocation candidate only. Source
                // lineCount168/array60/selected text/capacity remain unknown.
            }
            ++n.overlayStorageCursor;
        }
        return inputsCurrent();
    }catch(...){return false;} // Retain exact prepared prefix for retry/abort.
}
bool OriginalUiFrontend50KG::retainMemoryCardOptionsSources50KG(
    const ::original_main_entry50KG::Application& root,OriginalUiMemoryCardConstructor50KG& owner)noexcept {
    auto* s=storage_.get();
    if(!s||!s->prepared||!s->activated||s->inOperation||s->faulted||s->quit||s->closing||
       s->pending||s->retiring||s->queued||s->garageTextureDraw||s->courseLaunchReady||s->courseLaunchTaken||
       s->updates!=s->submittedUpdate||(s->frameRendered&&!s->frameSubmitted)||
       !s->garageDestinationFrontend||&s->garageDestinationFrontend->coordinator!=this||
       s->garageDestinationFrontend->materialApplicationOwner!=&root||
       s->cold.application!=root.state||s->cold.profile!=root.profile||
       root.memoryCardConstructorOwner_.get()!=&owner||owner.root_!=&root||
       !s->active||!s->active->options||s->active->optionsRetired||
       !s->active->optionsResources||!s->active->optionsResources->loaded()||!s->sourceCurrent())return false;
    Operation operation(s->inOperation);
    // This is the actual retained Cold.options owner used to construct the
    // current Options session/resources. No archive caller or page scalar is accepted.
    return owner.retainOptionsSources(s->cold.options);
}
bool OriginalUiFrontend50KG::installNativeReadProfile50KG(
    const std::shared_ptr<const OriginalSaveNativeReadStage50KG>& read)noexcept {
    auto* s=storage_.get();
    if(!s||s->updates!=s->submittedUpdate||s->garageTextureDraw||
       (s->frameRendered&&!s->frameSubmitted)||!s->cold.riderProfile)return false;
    const auto retainedRead=read; //Own the argument independently of any displaced ancestry.
    const auto expectedStamp=s->cold.riderProfile->stamp();
    // All allocation/retention precedes Session exclusion and live stores.
    // This object later retains displaced envelope/read ownership until AFTER
    // both exclusions end, so final-reference destruction is outside commit.
    std::unique_ptr<OriginalSaveProfileOwner50KG> prepared;
    if(!prepareNativeReadProfileMetadata50KG(retainedRead,prepared))return false;
    auto& c=s->cold;auto& manager=*s->active;
    OriginalUiOptionsSessionCold50KG expected;
    expected.resources=manager.optionsResources;expected.gpu=manager.gpu;expected.optionsArchive=c.options;
    expected.profile=c.optionsProfile;expected.commonProfile=c.profile;expected.application=c.application;
    expected.gameSettingsProfile=c.gameSettingsProfile;expected.controlsProfile=c.controlsProfile;
    expected.soundMode=c.soundMode;expected.audio=c.audio;expected.audioMode=c.audioMode;
    expected.externalTransition=manager.transition;
    bool committed=false;
    {
        Operation operation(s->inOperation);
        // Same actual source/bank/light/application eligibility as normal
        // scheduling. Check while Options is not yet inOperation: its real
        // ownsPreparedPage participates in sourceCurrent().
        if(!s->sourceCurrent()||s->updates!=s->submittedUpdate||
           (s->frameRendered&&!s->frameSubmitted)||
           !manager.options->beginNativeLoadInstall(expected))return false;
        committed=c.riderProfile->installNativeReadOwners(retainedRead,*prepared,*c.profile,expectedStamp,
            *c.gameSettingsProfile,*c.controlsProfile,*c.audio,*c.soundMode);
        if(committed){s->frameRendered=false;s->frameSubmitted=false;}
        manager.options->endNativeLoadInstall(committed);
    }
    return committed;
}
bool OriginalUiFrontend50KG::prepareNativeReadProfileMetadata50KG(
    const std::shared_ptr<const OriginalSaveNativeReadStage50KG>& read,
    std::unique_ptr<OriginalSaveProfileOwner50KG>& out)const noexcept {
    const auto* s=storage_.get();
    if(!read||!s||!s->prepared||!s->activated||s->faulted||s->quit||s->inOperation||
       s->closing||s->pending||s->retiring||s->queued||s->courseLaunchReady||s->courseLaunchTaken||
       !s->active||!s->active->transition||!s->active->transition->snapshot().bound||
       !same(s->active->currentRoute(),{12,5})||!s->active->options||s->active->optionsRetired)return false;
    const auto& c=s->cold;
    if(!c.profile||!c.riderProfile||c.riderProfile->commonProfile()!=c.profile.get()||
       !c.gameSettingsProfile||!c.controlsProfile||!c.audio||!c.soundMode||
       c.audio->soundModeOwner50KG()!=c.soundMode.get())return false;
    const auto& stage=read->projection();
    const auto& before=stage.settingsBefore();const auto& actual=*c.gameSettingsProfile;
    if(actual.known!=before.known||actual.savedGroup6E8!=before.savedGroup6E8||
       actual.soundMode1101C!=before.soundMode1101C||actual.volume11020!=before.volume11020||
       actual.flags11050!=before.flags11050||
       !game::sameOriginalUiControlsPresets50KG(*c.controlsProfile,stage.controlsBefore())||
       c.profile->flags11054!=stage.flags11054Before()||
       !c.audio->canApplySoundMode18874050KG(stage.settingsAfter().soundMode1101C))return false;
    // Actual retained frontend owners, not independently supplied snapshots.
    // This checks audio NOW only. No lock/lease survives return; a future final
    // single-producer commit must repeat these conditions immediately before
    // its first mutation and must still establish complete semantic admission.
    return c.riderProfile->prepareNativeReadMetadata(read,*c.profile,c.riderProfile->stamp(),out);
}

}

namespace original_main_entry50KG {
//Native equivalent of the reached UIGarage transfer setup/reset pair. The
//source's fixed transfer rows are not GPU resources on this backend: real GL
//uploads are synchronous, sealed scopes. Retire their generation only after
//one real2450A0 drain, then renew the same Frontend's stored upload request.
bool Frontend::garageTransferIdentityCurrent(
 const std::shared_ptr<GarageTransferGrant>& grant)const noexcept {
    const auto display=garageTransferDisplay_.lock();
    return grant&&grant==garageTransferGrant_&&garageTransferManager_&&
        grant->generation_==garageTransferGeneration_&&grant->epoch_==garageTransferEpoch_&&
        garageTransferApplication_==materialApplicationOwner&&display&&
        display->application_==garageTransferApplication_&&
        display->frontendOwnerCurrent50KG()&&uploadLifetime_&&
        uploadLifetime_->frontend_==this&&!uploadLifetime_->retired_&&!uploadLifetime_->active_&&
        uploadLifetime_->thread_==std::this_thread::get_id()&&uploadLifetimeLive(*uploadLifetime_);
}
bool Frontend::garageTransferOwnerCurrent(
 const std::shared_ptr<GarageTransferGrant>& grant)const noexcept {
    const auto display=garageTransferDisplay_.lock();
    return grant&&grant->current()&&garageTransferPhase_==GarageTransferPhase::ready&&
        garageTransferIdentityCurrent(grant)&&display&&garageTransferActive_&&
        display->frontendTransferBindingCurrent50KG(*garageTransferActive_,uploadLifetime_)&&
        coordinator.borrowsRenderer(display->renderer_)&&
        coordinator.frontendTransferRequestCurrent50KG(garageTransferActive_);
}
bool Frontend::prepareGarageTransfers2542F0(
 const std::shared_ptr<GarageTransferGrant>& grant,GarageTransferDiagnostic& d)noexcept {
    d={};
    const bool same=grant&&grant==garageTransferGrant_&&
        grant->generation_==garageTransferGeneration_&&grant->epoch_==garageTransferEpoch_;
    if(same&&garageTransferPhase_==GarageTransferPhase::failed){d=garageTransferFailure_;return false;}
    if(same&&garageTransferPhase_==GarageTransferPhase::ready){
        if(!garageTransferOwnerCurrent(grant)){
            d.status=Status::invalidInput;d.sourcePC=0x2543CC;return false;
        }
        d.sourcePC=0x2543CC;return true; //Historical exact entry; never repeat its drain.
    }
    //1D1980 precedes manager load and dispatcher1B8268 publication. A later
    //manager may replace the ledger only after an actual prior exit and a new
    //authentic constructor epoch, never merely a Back input or pointer reuse.
    if(!grant||!grant->current()||!materialApplicationOwner||
       grant->issuer()!=materialApplicationOwner||
       grant->application()!=materialApplicationOwner->entitiesOwner_||
       !grant->borrowManagerName194()||grant->scope_->garageManagerPublished()||
       (garageTransferGrant_&&(same||garageTransferPhase_!=GarageTransferPhase::retired||
         garageTransferGrant_->current()||grant->scope_!=garageTransferGrant_->scope_||
         grant->epoch_<=garageTransferEpoch_))){
        d.status=Status::invalidInput;d.sourcePC=0x1D1980;return false;
    }
    const auto* manager=grant->manager();
    auto display=materialApplicationOwner->raceDisplayOwner50LA_.lock();
    if(!manager||manager->reference00!=1||manager->kind!=rr::game::OriginalWreckComponentKind50LA::uiGarageManager1D1860||
       manager->sessionGeneration!=grant->generation_||manager->parent1C||manager->previous10||
       manager->next14||manager->firstChild18||!display||display->application_!=materialApplicationOwner||
       !display->frontendOwnerCurrent50KG()||!uploadLifetime_||uploadLifetime_->retired_||
       uploadLifetime_->active_||uploadLifetime_->thread_!=std::this_thread::get_id()||
       !uploadLifetimeLive(*uploadLifetime_)||!coordinator.borrowsRenderer(display->renderer_)){
        d.status=Status::invalidInput;d.sourcePC=0x1D1980;return false;
    }
    std::shared_ptr<const GarageTransferBinding> previous;
    if(!coordinator.beginFrontendTransferReset50KG(previous,d))return false;
    if(!display->frontendTransferBindingCurrent50KG(*previous,uploadLifetime_)){
        GarageTransferDiagnostic release;
        if(!coordinator.finishFrontendTransferReset50KG(previous,{},release)){d=release;return false;}
        d.status=Status::invalidInput;d.sourcePC=0x2543A4;return false;
    }
    garageTransferGrant_=grant;garageTransferDisplay_=display;
    garageTransferApplication_=materialApplicationOwner;garageTransferManager_=manager;
    garageTransferGeneration_=grant->generation_;garageTransferEpoch_=grant->epoch_;
    garageTransferBefore_=previous;garageTransferActive_.reset();garageTransferAfter_.reset();garageTransferFailure_={};
    garageTransferEntryDrain_={};garageTransferExitDrain_={};
    garageTransferEntryResetStatus_=255;garageTransferExitResetStatus_=255;
    garageTransferPhase_=GarageTransferPhase::entryDrainAttempted;
    const auto reset=display->retireDirectUploadBindings2543F0(d.renderer);
    garageTransferEntryResetStatus_=static_cast<std::uint8_t>(reset.status);
    garageTransferEntryDrain_.renderer=d.renderer;garageTransferEntryDrain_.sourcePC=reset.sourcePC;
    garageTransferEntryDrain_.status=reset.status==rr::game::OriginalCameraStartStatus::complete?Status::ok:Status::renderer;
    if(reset.status!=rr::game::OriginalCameraStartStatus::complete){
        d.status=Status::renderer;d.sourcePC=reset.sourcePC;
        GarageTransferDiagnostic release;
        if(!coordinator.finishFrontendTransferReset50KG(previous,{},release)){
            d.status=release.status;d.sourcePC=release.sourcePC;
        }
        garageTransferFailure_=d;garageTransferPhase_=GarageTransferPhase::failed;return false;
    }
    garageTransferPhase_=GarageTransferPhase::entryDrained;
    std::shared_ptr<const GarageTransferBinding> replacement;
    try{replacement=std::shared_ptr<const GarageTransferBinding>(new GarageTransferBinding(
        uploadLifetime_,previous->manager_,previous->context_,previous->current_));}
    catch(...){
        d.status=Status::allocation;d.sourcePC=0x2543AC;
        GarageTransferDiagnostic release;
        if(!coordinator.finishFrontendTransferReset50KG(previous,{},release)){
            d.status=release.status;d.sourcePC=release.sourcePC;
        }
        garageTransferFailure_=d;garageTransferPhase_=GarageTransferPhase::failed;return false;
    }
    //Old sealed request remains stored until this exact, nonallocating replace.
    GarageTransferDiagnostic publication;
    if(!display->frontendTransferBindingCurrent50KG(*replacement,uploadLifetime_)||
       !coordinator.finishFrontendTransferReset50KG(previous,replacement,publication)){
        d.status=publication.status==Status::ok?Status::invalidInput:publication.status;
        d.sourcePC=0x2543CC;
        //If publication failed before replacement, discharge only our exact
        //reservation. Never overwrite an unexpected request or unlock another.
        GarageTransferDiagnostic release;
        coordinator.finishFrontendTransferReset50KG(previous,{},release);
        garageTransferFailure_=d;garageTransferPhase_=GarageTransferPhase::failed;return false;
    }
    garageTransferActive_=std::move(replacement);garageTransferPhase_=GarageTransferPhase::ready;
    d.sourcePC=0x2543CC;return true;
}
bool Frontend::retireFailedSharedPageTransfers(
 const std::shared_ptr<rr::platform::OriginalUiGarageSession50KG>& owner,GarageTransferDiagnostic& d)noexcept {
    using Session=rr::platform::OriginalUiGarageSession50KG;
    d={};
    if(!materialApplicationOwner||!owner||materialApplicationOwner->garageCustodyOwner_!=owner||
       owner->entryFrontend_!=this||owner->sharedPageAbortFrontend_!=this||
       owner->sharedPageAbortPhase_!=Session::SharedPageAbortPhase::managerRefReleased||
       !owner->sharedPageFailurePrefixCurrent(*materialApplicationOwner)||
       !owner->grant_->garageFailedSharedLoaderPayloadCurrent(owner.get())){
        d.status=Status::invalidInput;d.sourcePC=0x1D18FC;return false;
    }
    return retireGarageTransfersAtPayload(owner->grant_,owner.get(),d);
}
bool Frontend::retireFailedPartialSceneTransfers(
 const std::shared_ptr<rr::platform::OriginalUiGarageSession50KG>& owner,GarageTransferDiagnostic& d)noexcept {
    using Session=rr::platform::OriginalUiGarageSession50KG;d={};
    if(!materialApplicationOwner||!owner||materialApplicationOwner->garageCustodyOwner_!=owner||
       owner->entryFrontend_!=this||owner->partialSceneAbortFrontend_!=this||
       owner->partialSceneAbortPhase_!=Session::PartialSceneAbortPhase::managerRefReleased||
       !owner->partialSceneFailurePrefixCurrent(*materialApplicationOwner)||
       !owner->grant_->garageFailedPartialScenePayloadCurrent(owner.get())){
        d.status=Status::invalidInput;d.sourcePC=0x1D18FC;return false;
    }
    return retireGarageTransfersAtPayload(owner->grant_,owner.get(),d,true);
}
bool Frontend::retireFailedWattoBindingTransfers(
 const std::shared_ptr<rr::platform::OriginalUiGarageSession50KG>& owner,GarageTransferDiagnostic& d)noexcept {
    using Session=rr::platform::OriginalUiGarageSession50KG;d={};
    if(!materialApplicationOwner||!owner||materialApplicationOwner->garageCustodyOwner_!=owner||
       owner->entryFrontend_!=this||owner->wattoBindingAbortFrontend_!=this||
       owner->wattoBindingAbortPhase_!=Session::WattoBindingAbortPhase::managerRefReleased||
       !owner->wattoBindingFailurePrefixCurrent(*materialApplicationOwner)||
       !owner->grant_->garageFailedWattoBindingPayloadCurrent(owner.get())){
        d.status=Status::invalidInput;d.sourcePC=0x1D18FC;return false;
    }
    return retireGarageTransfersAtPayload(owner->grant_,owner.get(),d,false,false,false,true);
}
bool Frontend::retireFailedLoadedHideTransfers(
 const std::shared_ptr<rr::platform::OriginalUiGarageSession50KG>& owner,GarageTransferDiagnostic& d)noexcept {
    using Session=rr::platform::OriginalUiGarageSession50KG;d={};
    if(!materialApplicationOwner||!owner||materialApplicationOwner->garageCustodyOwner_!=owner||
       owner->entryFrontend_!=this||owner->loadedPageAbortFrontend_!=this||
       owner->loadedPageAbortPhase_!=Session::LoadedPageAbortPhase::managerRefReleased||
       !owner->loadedPageFailurePrefixCurrent(*materialApplicationOwner)||
       !owner->grant_->garageFailedLoadedHidePayloadCurrent(owner.get())){
        d.status=Status::invalidInput;d.sourcePC=0x1D18FC;return false;
    }
    return retireGarageTransfersAtPayload(owner->grant_,owner.get(),d,false,false,true);
}
bool Frontend::retireFailedLateBorrowTransfers(
 const std::shared_ptr<rr::platform::OriginalUiGarageSession50KG>& owner,GarageTransferDiagnostic& d)noexcept {
    using Session=rr::platform::OriginalUiGarageSession50KG;d={};
    if(!materialApplicationOwner||!owner||materialApplicationOwner->garageCustodyOwner_!=owner||
       owner->entryFrontend_!=this||owner->lateBorrowAbortFrontend_!=this||
       owner->lateBorrowAbortPhase_!=Session::LateBorrowAbortPhase::managerRefReleased||
       !owner->lateBorrowFailurePrefixCurrent(*materialApplicationOwner)||
       !owner->grant_->garageFailedLateBorrowPayloadCurrent(owner.get())){
        d.status=Status::invalidInput;d.sourcePC=0x1D18FC;return false;
    }
    return retireGarageTransfersAtPayload(owner->grant_,owner.get(),d,false,true);
}
bool Frontend::retireGarageTransfers2543F0(
 const std::shared_ptr<GarageTransferGrant>& grant,GarageTransferDiagnostic& d)noexcept {
    return retireGarageTransfersAtPayload(grant,nullptr,d);
}
bool Frontend::retireGarageTransfersAtPayload(
 const std::shared_ptr<GarageTransferGrant>& grant,const rr::platform::OriginalUiGarageSession50KG* failedPage,
 GarageTransferDiagnostic& d,bool failedPartial,bool failedLateBorrow,bool failedLoadedHide,bool failedWattoBinding)noexcept {
    d={};const auto display=garageTransferDisplay_.lock();
    const bool same=grant&&grant==garageTransferGrant_&&
        grant->generation_==garageTransferGeneration_&&grant->epoch_==garageTransferEpoch_&&
        garageTransferApplication_==materialApplicationOwner;
    if(same&&garageTransferPhase_==GarageTransferPhase::failed){d=garageTransferFailure_;return false;}
    if(same&&garageTransferPhase_==GarageTransferPhase::retired){d.sourcePC=0x254420;return true;}
    //current()/manager()/issuer() are intentionally NOT used here: genuine
    //1D18FC is after manager ref0. Scope authenticates that exact payload point.
    if(!same||!display||garageTransferPhase_!=GarageTransferPhase::ready||
       (static_cast<unsigned>(failedPartial)+static_cast<unsigned>(failedLateBorrow)+
        static_cast<unsigned>(failedLoadedHide)+static_cast<unsigned>(failedWattoBinding)>1)||
       !(failedPage?(failedWattoBinding?grant->garageFailedWattoBindingPayloadCurrent(failedPage):
         (failedLoadedHide?grant->garageFailedLoadedHidePayloadCurrent(failedPage):
          (failedLateBorrow?grant->garageFailedLateBorrowPayloadCurrent(failedPage):
           (failedPartial?grant->garageFailedPartialScenePayloadCurrent(failedPage):
            grant->garageFailedSharedLoaderPayloadCurrent(failedPage))))):grant->garageTransferRetirement1D18FCCurrent())||!garageTransferIdentityCurrent(grant)||
       !garageTransferActive_||
       !display->frontendTransferBindingCurrent50KG(*garageTransferActive_,uploadLifetime_)||
       !coordinator.borrowsRenderer(display->renderer_)){
        d.status=Status::invalidInput;d.sourcePC=0x1D18FC;return false;
    }
    std::shared_ptr<const GarageTransferBinding> current;
    if(!coordinator.beginFrontendTransferReset50KG(current,d))return false;
    if(current!=garageTransferActive_){
        GarageTransferDiagnostic release;
        if(!coordinator.finishFrontendTransferReset50KG(current,{},release)){d=release;return false;}
        d.status=Status::invalidInput;d.sourcePC=0x1D18FC;return false;
    }
    garageTransferPhase_=GarageTransferPhase::exitDrainAttempted;
    const auto reset=display->retireDirectUploadBindings2543F0(d.renderer);
    garageTransferExitResetStatus_=static_cast<std::uint8_t>(reset.status);
    garageTransferExitDrain_.renderer=d.renderer;garageTransferExitDrain_.sourcePC=reset.sourcePC;
    garageTransferExitDrain_.status=reset.status==rr::game::OriginalCameraStartStatus::complete?Status::ok:Status::renderer;
    if(reset.status!=rr::game::OriginalCameraStartStatus::complete){
        d.status=Status::renderer;d.sourcePC=reset.sourcePC;
        GarageTransferDiagnostic release;
        if(!coordinator.finishFrontendTransferReset50KG(current,{},release)){
            d.status=release.status;d.sourcePC=release.sourcePC;
        }
        garageTransferFailure_=d;garageTransferPhase_=GarageTransferPhase::failed;return false;
    }
    garageTransferPhase_=GarageTransferPhase::exitDrained;
    std::shared_ptr<const GarageTransferBinding> replacement;
    try{replacement=std::shared_ptr<const GarageTransferBinding>(new GarageTransferBinding(
        uploadLifetime_,current->manager_,current->context_,current->current_));}
    catch(...){
        d.status=Status::allocation;d.sourcePC=0x254420;
        GarageTransferDiagnostic release;
        if(!coordinator.finishFrontendTransferReset50KG(current,{},release)){
            d.status=release.status;d.sourcePC=release.sourcePC;
        }
        garageTransferFailure_=d;garageTransferPhase_=GarageTransferPhase::failed;return false;
    }
    GarageTransferDiagnostic publication;
    if(!display->frontendTransferBindingCurrent50KG(*replacement,uploadLifetime_)||
       !coordinator.finishFrontendTransferReset50KG(current,replacement,publication)){
        d.status=publication.status==Status::ok?Status::invalidInput:publication.status;
        d.sourcePC=0x254420;
        GarageTransferDiagnostic release;
        coordinator.finishFrontendTransferReset50KG(current,{},release);
        garageTransferFailure_=d;garageTransferPhase_=GarageTransferPhase::failed;return false;
    }
    //2543F0 retires optional transfer storage, not global texture/direct-upload
    //authority. Retain the old expired binding and renew only the Frontend's
    //native request, so subsequent ordinary UI uploads use a real current
    //generation. This is NOT construction of source13C at destructor return.
    garageTransferAfter_=std::move(replacement);
    garageTransferPhase_=GarageTransferPhase::retired;d.sourcePC=0x254420;return true;
}

bool Frontend::retireFailedGarageEntryTransfers(
 const std::shared_ptr<GarageTransferGrant>& grant,GarageTransferDiagnostic& d)noexcept {
    d={};const auto display=garageTransferDisplay_.lock();
    const bool same=grant&&grant==garageTransferGrant_&&
        grant->generation_==garageTransferGeneration_&&grant->epoch_==garageTransferEpoch_&&
        garageTransferApplication_==materialApplicationOwner;
    if(same&&garageTransferPhase_==GarageTransferPhase::failed){d=garageTransferFailure_;return false;}
    if(same&&garageTransferPhase_==GarageTransferPhase::failedEntryRetired){d.sourcePC=0x254420;return true;}
    const auto* manager=grant&&grant->current()?grant->manager():nullptr;
    // Application checks the failed Session, bank and absent/retired model consumers
    // before this private call. Independently enforce the actual empty manager
    // and its own ready transfer owner; no normal source receipt is fabricated.
    if(!same||!manager||grant->scope_->garageManagerPublished()||
       manager!=garageTransferManager_||manager->reference00!=1||manager->parent1C||
       manager->previous10||manager->next14||manager->firstChild18||
       !display||garageTransferPhase_!=GarageTransferPhase::ready||
       !garageTransferOwnerCurrent(grant)||!garageTransferActive_||
       !display->frontendTransferBindingCurrent50KG(*garageTransferActive_,uploadLifetime_)){
        d.status=Status::invalidInput;d.sourcePC=0x1D1CD0;return false;
    }
    std::shared_ptr<const GarageTransferBinding> current;
    if(!coordinator.beginFrontendTransferReset50KG(current,d))return false;
    if(current!=garageTransferActive_){
        GarageTransferDiagnostic release;
        if(!coordinator.finishFrontendTransferReset50KG(current,{},release)){d=release;return false;}
        d.status=Status::invalidInput;d.sourcePC=0x1D1CD0;return false;
    }
    garageTransferPhase_=GarageTransferPhase::exitDrainAttempted;
    const auto reset=display->retireDirectUploadBindings2543F0(d.renderer);
    garageTransferExitResetStatus_=static_cast<std::uint8_t>(reset.status);
    garageTransferExitDrain_.renderer=d.renderer;garageTransferExitDrain_.sourcePC=reset.sourcePC;
    garageTransferExitDrain_.status=reset.status==rr::game::OriginalCameraStartStatus::complete?Status::ok:Status::renderer;
    if(reset.status!=rr::game::OriginalCameraStartStatus::complete){
        d.status=Status::renderer;d.sourcePC=reset.sourcePC;
        GarageTransferDiagnostic release;
        if(!coordinator.finishFrontendTransferReset50KG(current,{},release)){
            d.status=release.status;d.sourcePC=release.sourcePC;
        }
        garageTransferFailure_=d;garageTransferPhase_=GarageTransferPhase::failed;return false;
    }
    garageTransferPhase_=GarageTransferPhase::exitDrained;
    std::shared_ptr<const GarageTransferBinding> replacement;
    try{replacement=std::shared_ptr<const GarageTransferBinding>(new GarageTransferBinding(
        uploadLifetime_,current->manager_,current->context_,current->current_));}
    catch(...){
        d.status=Status::allocation;d.sourcePC=0x254420;
        GarageTransferDiagnostic release;
        if(!coordinator.finishFrontendTransferReset50KG(current,{},release)){
            d.status=release.status;d.sourcePC=release.sourcePC;
        }
        garageTransferFailure_=d;garageTransferPhase_=GarageTransferPhase::failed;return false;
    }
    GarageTransferDiagnostic publication;
    if(!display->frontendTransferBindingCurrent50KG(*replacement,uploadLifetime_)||
       !coordinator.finishFrontendTransferReset50KG(current,replacement,publication)){
        d.status=publication.status==Status::ok?Status::invalidInput:publication.status;
        d.sourcePC=0x254420;
        GarageTransferDiagnostic release;
        coordinator.finishFrontendTransferReset50KG(current,{},release);
        garageTransferFailure_=d;garageTransferPhase_=GarageTransferPhase::failed;return false;
    }
    // Native failed-constructor cleanup of the same real request generation.
    // Preserve old sealed identities and the real replacement; this is NOT
    // normal1D18FC/Page retirement and cannot authorize a failed-entry replay.
    garageTransferAfter_=std::move(replacement);
    garageTransferPhase_=GarageTransferPhase::failedEntryRetired;d.sourcePC=0x254420;return true;
}

}
