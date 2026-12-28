#pragma once
// The picture of C for one pair of live frames, without a window: reduce the two frames, turn them like the rig is mounted, choose how C is
// drawn for that size, take the plan that is in force, draw, and hand back the pixels or the reason that nothing was drawn. The development
// preview calls these functions from its merge loop and keeps the locks, the timing and the published state to itself; any other host that
// draws C calls the same functions, so that a picture of C is made in one place of C++.
//
// What this header does not hold: a window, a device context, a message, a timer, a lock, a clock, a log, a camera, a file or an environment
// variable (a time that a rule reads is given by the caller). Text is returned as UTF-8 (a window widens it). Nothing here changes how C is drawn:
// the reduction is the one that the preview had (the longer side to 640 pixels at most, by whole-pixel steps), and the drawing is RenderFixedPreview
// of the plan that was chosen.
#include "a0/m2/experimental/mount_orientation.hpp"
#include "a0/m2/experimental/rig_placement.hpp"
#include "a0/m2/render.hpp"
#include "a0/phase0/experimental/fixed_composite_preview.hpp"
#include "a0/phase0/experimental/live_composite_point.hpp"
#include "a0/phase0/experimental/preview_pair_fresh.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

// The longest side of a reduced live frame (kLiveFrameReducedDimension, in live_composite_point.hpp with the step of the reduction, which the
// way back from a point of C to the frame reads as well). The same bound as the plan of C accepts (kFixedPreviewMaximumDimension).
static_assert(kLiveFrameReducedDimension==kFixedPreviewMaximumDimension,"a reduced live frame must be a size that the plan of C accepts");

// A frame as it is held for display: four bytes per pixel in the order blue, green, red and one byte that is not read (it is written as 0).
struct LiveFramePixels {
    std::uint32_t width{},height{};
    std::vector<std::uint8_t> bytes;
};

// The frame with every divisor-th pixel in each direction, so that its longer side is at most kLiveFrameReducedDimension. `Frame` is any
// type with width, height and bytes in the layout of LiveFramePixels. Bounds the CPU work of C independently of how the frames are acquired
// and displayed. A frame whose bytes are fewer than its size says is refused.
template<class Frame>
a0::m2::render::BgrImage ReduceLiveFrame(const Frame& frame){
    const unsigned width=static_cast<unsigned>(frame.width),height=static_cast<unsigned>(frame.height);
    if(frame.bytes.size()<static_cast<std::size_t>(width)*height*4)throw std::invalid_argument("live frame is smaller than its size says");
    const unsigned divisor=LiveReducedDivisor(width,height);
    a0::m2::render::BgrImage result{width/divisor,height/divisor,{}};
    result.bgr.resize(static_cast<std::size_t>(result.width)*result.height*3);
    for(unsigned y=0;y<result.height;++y)for(unsigned x=0;x<result.width;++x){
        const auto source=(static_cast<std::size_t>(y*divisor)*width+x*divisor)*4;
        const auto target=(static_cast<std::size_t>(y)*result.width+x)*3;
        std::copy_n(frame.bytes.data()+source,3,result.bgr.data()+target);
    }
    return result;
}

// The display form of a picture of C (or of any BGR image): the fourth byte of every pixel is 0.
inline LiveFramePixels LiveFramePixelsOf(const a0::m2::render::BgrImage& image){
    LiveFramePixels next{image.width,image.height,{}};
    next.bytes.resize(static_cast<std::size_t>(next.width)*next.height*4);
    for(std::size_t i=0,j=0;i<image.bgr.size();i+=3,j+=4)std::copy_n(image.bgr.data()+i,3,next.bytes.data()+j);
    return next;
}

// The two frames of a pair as C and the estimate of the live registration both read them: reduced, then each turned by the quarter turns
// of its side (proposal, manual shifts and render all share the oriented frame). `a` is the left frame, `b` the right one.
// view_width x view_height is the size of the two reduced frames in their stored order (before the turn), which the plan of C is made
// for; 0 x 0 when the two stored sizes differ, so that the plan refuses the pair as size_differs (nothing is thrown: the frames of each
// camera are still shown, only the joined picture is not drawn).
struct LiveReducedPair {
    a0::m2::render::BgrImage a,b;
    unsigned view_width{},view_height{};
};
template<class Frame>
LiveReducedPair ReduceLivePair(const Frame& a,const Frame& b,a0::m2::experimental::SideTurns turns){
    LiveReducedPair pair{ReduceLiveFrame(a),ReduceLiveFrame(b)};
    if(pair.a.width==pair.b.width && pair.a.height==pair.b.height){pair.view_width=pair.a.width;pair.view_height=pair.a.height;}
    a0::m2::experimental::OrientRenderInput(pair.a,turns.left);
    a0::m2::experimental::OrientRenderInput(pair.b,turns.right);
    return pair;
}
// Both frames turned by one mount orientation (both counts QuarterTurnsOf(orientation)).
template<class Frame>
LiveReducedPair ReduceLivePair(const Frame& a,const Frame& b,a0::m2::experimental::MountOrientation orientation){
    return ReduceLivePair(a,b,a0::m2::experimental::SideTurnsOfMount(orientation));
}

// The frames that the worker of the live registration estimates from (#417 LC, #437): the same reduced and oriented pair that C is drawn from. The
// host copies the newest frame of each camera and its time under that camera's own lock (one lock at a time, never inside another and never held
// longer than a copy) and gives them here with the time now; nothing here takes a lock or reads a clock.
// Ready: a fresh pair of frames exists (cheap: the times only; `present_a` and `present_b` say that each camera holds a frame).
[[nodiscard]] inline bool LiveEstimatePairReady(bool present_a,bool present_b,std::chrono::steady_clock::time_point time_a,
    std::chrono::steady_clock::time_point time_b,std::chrono::steady_clock::time_point now){
    return present_a && present_b && PreviewPairFresh(now,time_a,time_b);
}
// The snapshot: false (and `out_a`, `out_b` untouched) when a frame is empty or the pair is not fresh (PreviewPairFresh, two seconds), otherwise the
// pair reduced and turned by the quarter turns of each side (ReduceLivePair). `Frame` is any type with width, height and bytes in the layout of
// LiveFramePixels.
template<class Frame>
bool SnapshotReducedLivePair(const Frame& a,const Frame& b,std::chrono::steady_clock::time_point time_a,std::chrono::steady_clock::time_point time_b,
    std::chrono::steady_clock::time_point now,a0::m2::experimental::SideTurns turns,a0::m2::render::BgrImage& out_a,a0::m2::render::BgrImage& out_b){
    if(a.bytes.empty() || b.bytes.empty() || !PreviewPairFresh(now,time_a,time_b))return false;
    auto pair=ReduceLivePair(a,b,turns);
    out_a=std::move(pair.a);out_b=std::move(pair.b);
    return true;
}
// Both frames turned by one mount orientation.
template<class Frame>
bool SnapshotReducedLivePair(const Frame& a,const Frame& b,std::chrono::steady_clock::time_point time_a,std::chrono::steady_clock::time_point time_b,
    std::chrono::steady_clock::time_point now,a0::m2::experimental::MountOrientation orientation,a0::m2::render::BgrImage& out_a,a0::m2::render::BgrImage& out_b){
    if(a.bytes.empty() || b.bytes.empty() || !PreviewPairFresh(now,time_a,time_b))return false;
    return SnapshotReducedLivePair(a,b,time_a,time_b,now,a0::m2::experimental::SideTurnsOfMount(orientation),out_a,out_b);
}

// How a host gives the two frames of C (#464 H-2): the placement that the frames are put in by side (the frame of the camera at the left first)
// and that is given to LiveCompositeChoice::Refresh with them, and the quarter turns by side that each frame is turned by. The operator app's
// camera agent gives the placement of the condition it read and that condition's counts (AgentCompositeLane::Config, whose frames its session
// gives in the placement's order). The development window gives the same placement and counts for a condition v3 that it read with the
// Agent's reader, and the counts of its own mount orientation only without one (wpd_window_rig_read.hpp, WindowDrawingOf, #464 M-12). The
// default is camera A at the left with no turn.
struct LiveCompositeArrangement {
    a0::m2::experimental::RigPlacement placement{};
    a0::m2::experimental::SideTurns turns{};
};
// The arrangement for the condition `source` and the counts `turns`: the placement of a condition v3 (PlacementOfCondition: the placement of a
// v4 record, camera A at the left with the record's orientation otherwise), camera A at the left for every other source. A placement that does
// not put each camera on one side is not taken: camera A at the left stands for it, and a condition that puts camera B at the left is then
// refused by the choice (LiveCompositePlacementRefusal, below), as for a caller that gives no placement.
[[nodiscard]] inline LiveCompositeArrangement LiveCompositeArrangementOf(const FixedPreviewSource& source,a0::m2::experimental::SideTurns turns){
    LiveCompositeArrangement arrangement;
    arrangement.turns=turns;
    if(source.loaded_v3){
        const auto placement=a0::m2::experimental::PlacementOfCondition(source.loaded_v3->condition);
        if(a0::m2::experimental::IsValidPlacement(placement))arrangement.placement=placement;
    }
    return arrangement;
}
// The two frames of a pair in the order of the picture (the first the frame of the camera at the left), from the frames in registered order
// (`camera_a` the frame of CAM-A, `camera_b` the frame of CAM-B), by RegisteredIndexAt (ToSides): the order in which the camera agent's session
// gives its frames to the lane. With camera A at the left it is (camera_a, camera_b).
template<class Frame>
[[nodiscard]] std::array<const Frame*,2> LiveFramesInSlots(const a0::m2::experimental::RigPlacement& placement,const Frame& camera_a,const Frame& camera_b){
    return a0::m2::experimental::ToSides(placement,std::array<const Frame*,2>{&camera_a,&camera_b});
}
// ReduceLivePair of the frames in registered order: put in the order of the arrangement's placement, then reduced and turned by its counts by
// side. With camera A at the left and both counts of one mount orientation it is ReduceLivePair(camera_a, camera_b, that orientation).
template<class Frame>
LiveReducedPair ReduceLivePairInSlots(const Frame& camera_a,const Frame& camera_b,const LiveCompositeArrangement& arrangement){
    const auto sides=LiveFramesInSlots(arrangement.placement,camera_a,camera_b);
    return ReduceLivePair(*sides[0],*sides[1],arrangement.turns);
}
// SnapshotReducedLivePair of the frames in registered order (`time_a` and `time_b` the times of CAM-A's and CAM-B's frame), in the order of the
// arrangement's placement: `out_left` is the frame of the camera at the left. The pair that the estimate reads is then the pair that C is drawn
// from (ReduceLivePairInSlots).
template<class Frame>
bool SnapshotReducedLivePairInSlots(const Frame& camera_a,const Frame& camera_b,std::chrono::steady_clock::time_point time_a,
    std::chrono::steady_clock::time_point time_b,std::chrono::steady_clock::time_point now,const LiveCompositeArrangement& arrangement,
    a0::m2::render::BgrImage& out_left,a0::m2::render::BgrImage& out_right){
    const auto sides=LiveFramesInSlots(arrangement.placement,camera_a,camera_b);
    const auto times=a0::m2::experimental::ToSides(arrangement.placement,std::array<std::chrono::steady_clock::time_point,2>{time_a,time_b});
    return SnapshotReducedLivePair(*sides[0],*sides[1],times[0],times[1],now,arrangement.turns,out_left,out_right);
}

// The detail of the refusal below, for the log (#464 H-2). The skip is orientation_differs, the nearest of FixedCompositeSkip; the detail names
// the placement.
inline constexpr std::string_view kLiveCompositePlacementDetail=
    "placement: the condition puts CAM-B at the left, and the frames are given with CAM-A at the left";

// True when the condition that C would be drawn with puts camera B at the left (a v4 record of such a placement). A v3 record, which says no
// placement, and a v4 record with camera A at the left are false; so is every source without a condition v3 or v4.
[[nodiscard]] inline bool LiveConditionPutsCameraBLeft(const FixedPreviewSource& source){
    if(!source.loaded_v3 || !source.loaded_v3->condition.placement)return false;
    return a0::m2::experimental::BodyAt(*source.loaded_v3->condition.placement,a0::m2::experimental::RigSide::left)==a0::m2::experimental::RigBody::cam_b;
}

// The choice of a caller that gives the frames with camera A at the left (it gives no placement) for a condition that puts camera B at the left
// (#464 H-2): C is not drawn, and nothing is planned, so no table is baked and no estimate has a plan to run on. The frames of each camera are
// still shown by the caller, and a capture is not stopped by it. Neither the camera agent nor the development window is such a caller: both
// give the placement of the condition they read (LiveCompositeArrangement); the refusal stays for every caller that gives none.
[[nodiscard]] inline FixedPreviewChoice LiveCompositePlacementRefusal(unsigned view_width,unsigned view_height,a0::m2::experimental::SideTurns turns={}){
    FixedPreviewChoice choice;
    choice.mode=PreviewCMode::unavailable;
    choice.plan.view_width=view_width;choice.plan.view_height=view_height;choice.plan.turns=turns;
    choice.plan.skip=a0::m2::experimental::FixedCompositeSkip::orientation_differs;
    choice.plan.detail=std::string(kLiveCompositePlacementDetail);
    return choice;
}
// True when `choice` is the refusal above.
[[nodiscard]] inline bool IsLiveCompositePlacementRefusal(const FixedPreviewChoice& choice){
    return choice.mode==PreviewCMode::unavailable && choice.plan.skip==a0::m2::experimental::FixedCompositeSkip::orientation_differs &&
        choice.plan.detail==kLiveCompositePlacementDetail;
}

// ChoosePreviewC, with S (the correspondence of the live frame and the photograph) given by the caller when it is not the one that the build
// has. Without `maps` it is ChoosePreviewC itself, which takes S from LiveViewMapsFor, the one place that says where S comes from; this header
// holds no value of S and no condition on where S comes from. Only a condition v2 or v3 is drawn through S; every other case is
// ChoosePreviewC's.
// Without `maps` the caller has not put S in the slots of a placement, so the frames are taken to be given with camera A at the left: a
// condition that puts camera B at the left is refused (LiveCompositePlacementRefusal). A caller that gives S in the slots of its placement
// (LiveViewMapsInSlots, through LiveCompositeChoice::Refresh with the placement) gives the frames in that placement's order and is not refused.
inline FixedPreviewChoice ChooseLiveComposite(const FixedPreviewSource& source,a0::m2::experimental::MountOrientation orientation,
    unsigned view_width,unsigned view_height,const LiveViewMaps* maps=nullptr){
    if(!maps && LiveConditionPutsCameraBLeft(source))return LiveCompositePlacementRefusal(view_width,view_height);
    if(!maps || (!source.loaded_v2 && !source.loaded_v3))return ChoosePreviewC(source,orientation,view_width,view_height);
    FixedPreviewChoice choice;
    choice.plan.view_width=view_width;choice.plan.view_height=view_height;
    choice.plan=source.loaded_v2?PlanFixedPreviewV2(*source.loaded_v2,orientation,view_width,view_height,maps)
        :PlanFixedPreviewV3(*source.loaded_v3,orientation,view_width,view_height,maps);
    choice.mode=choice.plan.skip?PreviewCMode::unavailable:PreviewCMode::fixed_composite;
    return choice;
}
// The same with the quarter turns by side; view_width x view_height is the stored order of the reduced frames (LiveReducedPair).
inline FixedPreviewChoice ChooseLiveComposite(const FixedPreviewSource& source,a0::m2::experimental::SideTurns turns,
    unsigned view_width,unsigned view_height,const LiveViewMaps* maps=nullptr){
    if(!maps && LiveConditionPutsCameraBLeft(source))return LiveCompositePlacementRefusal(view_width,view_height,turns);
    if(!maps || (!source.loaded_v2 && !source.loaded_v3))return ChoosePreviewC(source,turns,view_width,view_height);
    FixedPreviewChoice choice;
    choice.plan.view_width=view_width;choice.plan.view_height=view_height;
    choice.plan=source.loaded_v2?PlanFixedPreviewV2(*source.loaded_v2,turns,view_width,view_height,maps)
        :PlanFixedPreviewV3(*source.loaded_v3,turns,view_width,view_height,maps);
    choice.mode=choice.plan.skip?PreviewCMode::unavailable:PreviewCMode::fixed_composite;
    return choice;
}

// S of the two frames of C in the order of the picture (the first the left frame, the second the right one), as the plan takes it: the S of
// the camera that took each frame, whichever side it stands on. `given` is S of the registered cameras (a test's synthetic S); without it S
// is LiveViewMapsFor. With the placement that has the camera A at the left this is S as it is; otherwise the two are exchanged.
[[nodiscard]] inline LiveViewMaps LiveViewMapsInSlots(const a0::m2::experimental::RigPlacement& placement,unsigned view_width,
    unsigned view_height,const LiveViewMaps* given){
    LiveViewMaps maps=given?*given:LiveViewMapsFor(view_width,view_height);
    if(a0::m2::experimental::BodyAt(placement,a0::m2::experimental::RigSide::left)==a0::m2::experimental::RigBody::cam_b)
        std::swap(maps.camera_a,maps.camera_b);
    return maps;
}

// How C is drawn depends on the condition and on the size of the reduced frames, not on what the frames show, so it is chosen when the size
// is first seen or changes and kept while it stays. `maps` (see ChooseLiveComposite) must be the same for every call of one object.
// `placement` is the placement that the frames are given in (the camera agent and the development window give the placement of their
// LiveCompositeArrangement). A caller that gives none gives the frames with camera A at the left, and a condition that puts camera B at the
// left is refused (LiveCompositePlacementRefusal, #464 H-2).
struct LiveCompositeChoice {
    std::optional<FixedPreviewChoice> choice;
    unsigned width{},height{};
    // Chooses again when nothing was chosen or the size differs. True when a choice was made now (the caller logs it and tells whoever bakes
    // plans). When ChoosePreviewC throws, the earlier choice and size are kept.
    bool Refresh(const FixedPreviewSource& source,a0::m2::experimental::MountOrientation orientation,unsigned view_width,unsigned view_height,
        const LiveViewMaps* maps=nullptr,const a0::m2::experimental::RigPlacement* placement=nullptr){
        if(choice && width==view_width && height==view_height)return false;
        if(placement && a0::m2::experimental::BodyAt(*placement,a0::m2::experimental::RigSide::left)==a0::m2::experimental::RigBody::cam_b){
            const LiveViewMaps in_slots=LiveViewMapsInSlots(*placement,view_width,view_height,maps);
            choice=ChooseLiveComposite(source,orientation,view_width,view_height,&in_slots);
        }else if(!placement && LiveConditionPutsCameraBLeft(source)){
            choice=LiveCompositePlacementRefusal(view_width,view_height);
        }else{
            choice=ChooseLiveComposite(source,orientation,view_width,view_height,maps);
        }
        width=view_width;height=view_height;turns=a0::m2::experimental::SideTurnsOfMount(orientation);
        return true;
    }
    // The same with the quarter turns by side: chooses again also when the counts differ from the ones of the choice in force.
    // view_width x view_height is the stored order of the reduced frames.
    bool Refresh(const FixedPreviewSource& source,a0::m2::experimental::SideTurns side_turns,unsigned view_width,unsigned view_height,
        const LiveViewMaps* maps=nullptr,const a0::m2::experimental::RigPlacement* placement=nullptr){
        if(choice && width==view_width && height==view_height && turns==side_turns)return false;
        if(placement && a0::m2::experimental::BodyAt(*placement,a0::m2::experimental::RigSide::left)==a0::m2::experimental::RigBody::cam_b){
            const LiveViewMaps in_slots=LiveViewMapsInSlots(*placement,view_width,view_height,maps);
            choice=ChooseLiveComposite(source,side_turns,view_width,view_height,&in_slots);
        }else if(!placement && LiveConditionPutsCameraBLeft(source)){
            choice=LiveCompositePlacementRefusal(view_width,view_height,side_turns);
        }else{
            choice=ChooseLiveComposite(source,side_turns,view_width,view_height,maps);
        }
        width=view_width;height=view_height;turns=side_turns;
        return true;
    }
    // The counts of the choice in force. Both forms keep them (the form with one MountOrientation keeps SideTurnsOfMount of it), so a call of
    // one form after a call of the other form with the same counts keeps the choice.
    a0::m2::experimental::SideTurns turns{};
};

// One pass of a host over a pair of live frames (#304): the frames put in the order of the arrangement, reduced and turned
// (ReduceLivePairInSlots), the choice of how C is drawn for their stored size and the placement (LiveCompositeChoice::Refresh), and the size and
// the overlap that a pair capture is given with the picture. The development window calls this one function from its merge loop (it keeps the
// locks, the timing and what it publishes), and the tests that hold the window to the camera agent call it too, so that the choice and the
// geometry of a capture are made in one place of C++.
//  - With a fixed composite condition (a mode that is not uncalibrated) the capture is given the stored size of the reduced frames
//    (view_width x view_height), the size that the camera agent's capture takes from the plan it froze: a frame turned a quarter has its sides
//    exchanged, so its own size is not that one (#464 M-12). With the two stored sizes different (0 x 0) it is given the size of the left frame, so
//    that a capture is not stopped for it.
//  - Without one (the uncalibrated C) the frames are drawn as they are turned, and the capture is given the size of the left frame.
struct LivePairPass {
    LiveReducedPair reduced;
    // True when the choice was made in this pass (the first pass, or a size or counts that differ from the choice in force).
    bool chosen_now{false};
    PreviewCMode mode{PreviewCMode::uncalibrated};
    unsigned capture_width{},capture_height{};
    // The overlap that the capture is given, from the one that the host holds (0 when it holds none). The overlap is part of the geometry that a
    // pair capture is validated with (it must be below the width). Without a condition a held overlap is kept; with one it is not used to draw, so
    // one left from an earlier session on frames of another width is not kept when it no longer fits either size, and none held is 30% of the width.
    [[nodiscard]] unsigned OverlapFor(unsigned held) const{
        if(mode==PreviewCMode::uncalibrated)return held?held:capture_width*30/100;
        return (!held || held>=capture_width || held>=reduced.a.width)?capture_width*30/100:held;
    }
};
template<class Frame>
LivePairPass TakeLivePairPass(LiveCompositeChoice& selection,const FixedPreviewSource& source,const LiveCompositeArrangement& arrangement,
    const Frame& camera_a,const Frame& camera_b,const LiveViewMaps* maps=nullptr){
    LivePairPass pass;
    pass.reduced=ReduceLivePairInSlots(camera_a,camera_b,arrangement);
    pass.chosen_now=selection.Refresh(source,arrangement.turns,pass.reduced.view_width,pass.reduced.view_height,maps,&arrangement.placement);
    if(selection.choice)pass.mode=selection.choice->mode;
    pass.capture_width=pass.reduced.a.width;pass.capture_height=pass.reduced.a.height;
    if(pass.mode!=PreviewCMode::uncalibrated && pass.reduced.view_width && pass.reduced.view_height){
        pass.capture_width=pass.reduced.view_width;pass.capture_height=pass.reduced.view_height;
    }
    return pass;
}

// The choice that a picture is drawn with when a live registration has baked the plan for the position in force: the plan that it holds, in
// a choice of the same mode. Empty when the base choice is the one in force (no runtime, a mode other than the registered fixed
// composite, a plan that is not a registered one, or no plan baked yet). `Runtime` is a pointer to anything with CurrentPlan() that
// returns a pointer to the baked plan or a null one (the preview's live registration runtime).
template<class Runtime>
std::optional<FixedPreviewChoice> BakedChoiceInForce(const FixedPreviewChoice& base,const Runtime& runtime){
    if(runtime && base.mode==PreviewCMode::fixed_composite && base.plan.live){
        if(const auto current=runtime->CurrentPlan()){
            FixedPreviewChoice baked;
            baked.mode=base.mode;baked.plan=*current;
            return baked;
        }
    }
    return std::nullopt;
}

// UTF-8 of a wide text (the sentences of FixedPreviewUnavailableText are wide). Pairs of surrogates are one code point; a lone surrogate is
// the replacement character.
inline std::string LiveCompositeUtf8Of(std::wstring_view text){
    std::string utf8;
    const auto append=[&](std::uint32_t code){
        if(code<0x80)utf8+=static_cast<char>(code);
        else if(code<0x800){utf8+=static_cast<char>(0xC0|(code>>6));utf8+=static_cast<char>(0x80|(code&0x3F));}
        else if(code<0x10000){utf8+=static_cast<char>(0xE0|(code>>12));utf8+=static_cast<char>(0x80|((code>>6)&0x3F));utf8+=static_cast<char>(0x80|(code&0x3F));}
        else{utf8+=static_cast<char>(0xF0|(code>>18));utf8+=static_cast<char>(0x80|((code>>12)&0x3F));utf8+=static_cast<char>(0x80|((code>>6)&0x3F));utf8+=static_cast<char>(0x80|(code&0x3F));}
    };
    for(std::size_t i=0;i<text.size();++i){
        std::uint32_t code=static_cast<std::uint32_t>(text[i]);
        if(code>=0xD800 && code<=0xDBFF && i+1<text.size() && static_cast<std::uint32_t>(text[i+1])>=0xDC00 && static_cast<std::uint32_t>(text[i+1])<=0xDFFF){
            code=0x10000+((code-0xD800)<<10)+(static_cast<std::uint32_t>(text[i+1])-0xDC00);++i;
        }else if(code>=0xD800 && code<=0xDFFF)code=0xFFFD;
        append(code);
    }
    return utf8;
}

// The sentence for a picture that could not be drawn although the plan said it could (the frames did not fit the plan, or memory ran out).
inline std::string LiveCompositeDrawFailedText(){
    return LiveCompositeUtf8Of(L"固定の合成条件でCを描けませんでした。A/Bのフレームの大きさを確認してください");
}

// Draft wording; to be confirmed by the owner. The sentence for a pair whose two live view frames differ in size: the plan is then made for
// 0 x 0 and refuses with size_differs. The approved sentence of that refusal (FixedPreviewUnavailableText) points at the condition, which does
// not fit this case, so it is kept for the refusals that come from the condition and this one is used for the frames. It does not say what
// happens at the capture.
inline std::string LiveCompositeSizesDifferDraftText(){
    return LiveCompositeUtf8Of(L"左右のカメラのライブビューの画像の大きさが違うため、Cを描きません");
}

enum class LiveCompositeOutcome {
    drawn,        // pixels, the brightness ratios and the seam column are set
    unavailable,  // a condition exists but C is not drawn with it: skip says why, text is the sentence
    failed,       // the plan could not draw these frames: text is the sentence
    not_fixed     // no condition (the uncalibrated C): this function draws nothing
};
struct LiveCompositeFrame {
    LiveCompositeOutcome outcome{LiveCompositeOutcome::not_fixed};
    LiveFramePixels pixels;
    // Measured from the two frames of this call (the range of the brightness ratio along the seam) and the seam column in the pixels of `pixels`.
    double ratio_minimum{1},ratio_maximum{1};
    std::uint32_t seam_column{};
    std::optional<a0::m2::experimental::FixedCompositeSkip> skip;
    std::string text;   // UTF-8; empty when drawn or not_fixed
};

// One picture of C with the choice in force. `a` and `b` are the reduced, oriented frames of the size that the plan was made for. A
// refusal of the condition is an outcome, not an exception; so is a frame that does not fit the plan.
inline LiveCompositeFrame DrawLiveComposite(const FixedPreviewChoice& choice,const a0::m2::render::BgrImage& a,const a0::m2::render::BgrImage& b){
    LiveCompositeFrame frame;
    if(choice.mode==PreviewCMode::uncalibrated)return frame;
    if(choice.mode==PreviewCMode::unavailable){
        if(!choice.plan.skip){frame.outcome=LiveCompositeOutcome::failed;frame.text=LiveCompositeDrawFailedText();return frame;}
        frame.outcome=LiveCompositeOutcome::unavailable;
        frame.skip=choice.plan.skip;
        const bool frames_differ=*choice.plan.skip==a0::m2::experimental::FixedCompositeSkip::size_differs &&
            choice.plan.view_width==0 && choice.plan.view_height==0;
        frame.text=frames_differ?LiveCompositeSizesDifferDraftText():LiveCompositeUtf8Of(FixedPreviewUnavailableText(*choice.plan.skip));
        return frame;
    }
    try{
        auto drawn=RenderFixedPreview(choice.plan,a,b);
        frame.pixels=LiveFramePixelsOf(drawn.image);
        frame.ratio_minimum=drawn.record.ratio_minimum;frame.ratio_maximum=drawn.record.ratio_maximum;
        frame.seam_column=choice.plan.view.seam_column;
        frame.outcome=LiveCompositeOutcome::drawn;
    }catch(const std::exception&){
        frame=LiveCompositeFrame{};
        frame.outcome=LiveCompositeOutcome::failed;
        frame.text=LiveCompositeDrawFailedText();
    }
    return frame;
}
}
