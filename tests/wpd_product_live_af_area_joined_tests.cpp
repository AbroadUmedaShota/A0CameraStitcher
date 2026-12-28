// The move of both AF frames from one point of the merged picture (#442), without a camera. The AF that a double click once added
// (the second press) was withdrawn in #444 and removed in #456: a move is never followed by an AF press.
//  - the reservation of one press (ReserveProductLiveAfAreaJoinedCore): the same place that a click on each camera's own picture makes, one
//    reservation for each camera, the nearest shown place of the row for a camera that does not show the pixel, no move for a row it does not
//    show, a press that names a picture that is not the one shown, one camera that cannot take it, and both;
//  - the turn after a move: it goes idle after every end of the move, and no AF press is reserved or sent after it (a second press of a
//    double click is taken by the screen and sends nothing);
//  - the answer to `afAreaJoined`: the green outlines written back into the merged picture, the focus mark of the body for each (and nothing
//    for a header that is not usable), the red outline, the reasons;
//  - the answer to `afAreaMarks` (#442): the focus mark of each camera's newest header with the number of its frame, and nothing for a camera
//    that has no usable header or is not in a running session.
// The cameras are fakes with a real focus turn each; nothing is sent (the AF count is the number of times the focus turn reaches the send).
#include "a0/phase0/experimental/wpd_product_live_af_area.hpp"
#include "a0/phase0/experimental/wpd_product_live_af_area_joined_session.hpp"
#include "rig_turn_cases.hpp"
#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

using namespace a0::phase0::experimental;
namespace m2=a0::m2::experimental;
namespace render=a0::m2::render;
namespace {
int failures=0,checks=0;
void check(bool value,const char* what=""){
    ++checks;
    if(!value){++failures;std::cerr<<"FAILED check "<<checks<<" "<<what<<"\n";}
}
using Clock=ProductLiveFocusTurn::Clock;
using Time=Clock::time_point;
using Ms=std::chrono::milliseconds;
using Outcome=ProductLiveAfAreaJoinedOutcome;

// The made-up picture of the merged view: 300 x 100 with A at the columns 0..199 and B at 100..299 (the seam is at 150), from the reduced
// frames of 640 x 400 of JPEGs of 1280 x 800. Neither shows a row from 95 on.
constexpr std::uint32_t kOutW=300,kOutH=100;
constexpr unsigned kJpegW=1280,kJpegH=800;
LiveCompositeGeometry MakeGeometry(bool turned=false){
    auto mapped=std::make_shared<m2::MappedFixedSeamInput>();
    mapped->width=kOutW;mapped->height=kOutH;
    mapped->camera_a=[](render::Point p,render::Point& out){
        if(p.x>=200.0 || p.y>=95.0)return false;
        out={p.x*3.0+0.5,p.y*4.0};return true;
    };
    mapped->camera_b=[](render::Point p,render::Point& out){
        if(p.x<100.0 || p.y>=95.0)return false;
        out={(p.x-100.0)*3.0,p.y*4.0};return true;
    };
    LiveCompositeGeometry geometry;
    geometry.output_width=kOutW;geometry.output_height=kOutH;geometry.view_width=640;geometry.view_height=400;
    geometry.seam_column=150;geometry.turned=turned;geometry.tables=mapped;
    return geometry;
}
ProductLiveAfAreaJoinedShown MakeShown(bool turned=false){
    return ProductLiveAfAreaJoinedShown{7,42,kOutW,kOutH,MakeGeometry(turned)};
}

// The header of the newest frame of a camera: the picture 1280 x 800 in the space of the header (the JPEG's own size), the frame 160 x 120.
D810AfHeader Header(unsigned focus_mark=0){
    D810AfHeader header;
    header.image_width=1280;header.image_height=800;
    header.frame_width=160;header.frame_height=120;
    header.center_x=640;header.center_y=400;
    header.focus_mark=focus_mark;
    return header;
}

// A camera of a running session without a body: the surface that the entrances read, a real focus turn, and what a worker gives the turn.
struct Cam{
    explicit Cam(std::string name):alias(std::move(name)){
        newest=ProductLiveAfAreaFrame{5,kJpegW,kJpegH,Header(),Clock::now()};
        turn.FrameDecoded(Clock::now());
    }
    std::string alias;
    std::mutex mutex;
    std::uint64_t frames{1};
    DWORD focus_mode{0};
    WpdProductLiveGate gate;
    ProductLiveFocusTurn turn{gate};
    std::optional<ProductLiveAfAreaFrame> newest;
    ProductLiveAfAreaRecord record;
    bool stopped{};
    unsigned stops{},drives{};
    ProductLiveFocusTurn& FocusTurn(){return turn;}
    ProductLiveAfAreaKept AfAreaView(){
        ProductLiveAfAreaKept kept;
        kept.newest=newest;
        if(newest){kept.frame=newest->header;kept.frame_at=newest->at;}
        kept.request=record.request;kept.result=record.result;kept.end=record.end;kept.notice=record.notice;kept.notice_at=record.notice_at;
        return kept;
    }
    ProductLiveAfAreaMarked AfAreaMark(const LiveAfPoint& point,Time now){return record.Mark(point,now);}
    void AfAreaUnmark(const ProductLiveAfAreaMarked& marked){record.Unmark(marked);}
    void AfAreaNotice(const std::wstring& text,bool forget_request){record.Notice(text,forget_request);}
};

// The worker's side: the move that was reserved runs and ends as `end` (the place that it was given is kept in `spot`), then the reserved AF
// press runs; `drives` counts the times the focus turn reached the send, which is the number of AF presses.
std::optional<ProductLiveAfAreaEnd> RunMove(Cam& cam,ProductLiveAfAreaEnd end,ProductLiveAfAreaSpot* spot=nullptr,std::function<void()> stop={}){
    return cam.turn.RunAfAreaReservation(
        [&](const ProductLiveAfAreaSpot& given,Time,auto arm)->ProductLiveAfAreaEnd{
            if(spot)*spot=given;
            (void)arm();
            return end;
        },
        [&]{++cam.stops;if(stop)stop();});
}
unsigned RunAf(Cam& cam){
    unsigned ready_calls=0;
    (void)cam.turn.RunReserved(
        [&](Time)->std::optional<DWORD>{++ready_calls;if(cam.stopped)return std::nullopt;return DWORD{0x2001};},
        [&](Time)->DWORD{return 0;},
        [&](WpdValues,Time)->std::optional<WpdLiveViewCommandResult>{++cam.drives;return std::nullopt;},
        [&]{++cam.stops;});
    return ready_calls;
}

auto VisitorOf(std::array<std::unique_ptr<Cam>,2>& cams,bool second_missing=false){
    return [&cams,second_missing](std::size_t index,auto&& fn)->bool{
        if(index>=cams.size() || !cams[index] || (second_missing && index==1))return false;
        fn(*cams[index],cams[index]->focus_mode);
        return true;
    };
}
std::array<std::unique_ptr<Cam>,2> MakeCams(){
    return {std::make_unique<Cam>("first"),std::make_unique<Cam>("second")};
}
ProductLiveAfAreaJoinedClick ClickAt(std::uint32_t x,std::uint32_t y,std::uint64_t serial=42){
    return ProductLiveAfAreaJoinedClick{7,serial,kOutW,kOutH,x,y};
}

// ---- The turn: no AF follows a move ------------------------------------------------------------------------------------------------
void NoAfAfterPlacedMove(){
    Cam cam("c");
    const Time t=Clock::now();
    check(cam.turn.ReserveAfArea(ProductLiveAfAreaSpot{600,400,1280,800},false,false,t),"the move is reserved");
    check(!cam.turn.ReserveAfArea(ProductLiveAfAreaSpot{600,400,1280,800},false,false,t+Ms(100)),"a second press of a double click is not reserved over a reserved move");
    check(!cam.turn.Reserve(LiveFocusAction::AutoFocus,false,false,Clock::now()),"nor a focus press");
    check(RunAf(cam)==0 && cam.drives==0,"the AF is not run before the move is placed");
    check(RunMove(cam,ProductLiveAfAreaEnd::Placed)==ProductLiveAfAreaEnd::Placed,"the move is placed");
    check(!cam.turn.View(Clock::now()).running,"the turn goes idle: no AF press is reserved after the move");
    check(RunAf(cam)==0 && cam.drives==0,"and no AF reaches the send");
    // The turn takes the next move as it takes the first.
    check(cam.turn.ReserveAfArea(ProductLiveAfAreaSpot{600,400,1280,800},false,false,Clock::now()),"a new move is reserved");
    check(RunMove(cam,ProductLiveAfAreaEnd::Placed)==ProductLiveAfAreaEnd::Placed && !cam.turn.View(Clock::now()).running,"it goes idle when placed");
    check(RunAf(cam)==0 && cam.drives==0,"with no AF");
}

void NoAfAfterOtherEnds(){
    const ProductLiveAfAreaEnd ends[]{ProductLiveAfAreaEnd::NotSent,ProductLiveAfAreaEnd::Refused,ProductLiveAfAreaEnd::Uncertain};
    for(const auto end:ends){
        Cam cam("c");
        const Time t=Clock::now();
        check(cam.turn.ReserveAfArea(ProductLiveAfAreaSpot{600,400,1280,800},false,false,t),"reserved");
        check(RunMove(cam,end)==end,"the move ends as told");
        check(RunAf(cam)==0 && cam.drives==0,"no AF after a move that was not placed");
        check(cam.turn.View(Clock::now()).running==false,"nothing is left reserved");
        check(cam.turn.Retired()==(end==ProductLiveAfAreaEnd::Uncertain),"only an unknown result retires the turn");
        check(cam.turn.AfAreaRefused()==(end==ProductLiveAfAreaEnd::Refused),"and the refusal of the body is kept");
    }
}

void NoAfInOtherTurns(){
    const ProductLiveAfAreaSpot spot{600,400,1280,800};
    {   // a move that waits for the end of a frame, and the frame fails: the move is dropped
        Cam cam("c");
        check(cam.turn.BeginFrame(),"a frame is being transferred");
        const Time t=Clock::now();
        check(cam.turn.ReserveAfArea(spot,false,false,t),"the move waits for the frame");
        cam.turn.EndFrame(std::nullopt);
        check(!cam.turn.View(Clock::now()).running,"the move was dropped");
        check(cam.turn.ReserveAfArea(spot,false,false,Clock::now()),"a new move is reserved");
        check(RunMove(cam,ProductLiveAfAreaEnd::Placed)==ProductLiveAfAreaEnd::Placed && !cam.turn.View(Clock::now()).running,"it is not followed");
        check(RunAf(cam)==0 && cam.drives==0,"no AF");
    }
    {   // a retired turn
        Cam cam("c");
        const Time t=Clock::now();
        check(cam.turn.ReserveAfArea(spot,false,false,t),"reserved");
        cam.turn.Retire();
        check(!RunMove(cam,ProductLiveAfAreaEnd::Placed).has_value(),"a retired turn runs nothing");
        check(RunAf(cam)==0 && cam.drives==0,"and sends nothing");
    }
}

// ---- The reservation of one press on the merged picture -----------------------------------------------------------------------------
void ReserveBothFramesLikeTheirOwnClicks(){
    const auto shown=MakeShown();
    const struct{std::uint32_t x,y;}places[]{{150,30},{120,60},{100,10},{199,94}};
    for(const auto& place:places){
        auto cams=MakeCams();
        ProductLiveAfAreaJoinedRecord record;
        const Time now=Clock::now();
        const auto press=ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(place.x,place.y),true,now,record);
        check(press==ProductLiveAfAreaPress::Reserved,"a place that both show is reserved");
        check(record.valid && !record.moved && record.at==now,"the record keeps the time of the press");
        check(record.cameras[0].outcome==Outcome::Reserved && record.cameras[1].outcome==Outcome::Reserved,"both cameras are reserved");
        check(record.cameras[0].point==LiveCompositePointKind::Shown && record.cameras[1].point==LiveCompositePointKind::Shown,"both show the pixel itself");
        check(cams[0]->turn.View(Clock::now()).af_area && cams[1]->turn.View(Clock::now()).af_area,"one move is reserved in each turn");
        ProductLiveAfAreaSpot got[2];
        unsigned runs[2]{};
        for(int i=0;i<2;++i){
            check(RunMove(*cams[i],ProductLiveAfAreaEnd::Placed,&got[i])==ProductLiveAfAreaEnd::Placed,"each camera's move is run");
            ++runs[i];
            check(!RunMove(*cams[i],ProductLiveAfAreaEnd::Placed).has_value(),"and only once");
        }
        // The same pixel of the JPEG pressed on the camera's own picture makes the same reservation.
        for(int i=0;i<2;++i){
            const auto point=LiveCompositeToJpeg(shown.geometry,i==0?LiveCompositeSide::First:LiveCompositeSide::Second,place.x,place.y,kJpegW,kJpegH);
            Cam own("own");
            check(ReserveProductLiveAfAreaOn(own,0,ProductLiveAfAreaClick{5,kJpegW,kJpegH,point.x,point.y},true,Clock::now())==ProductLiveAfAreaPress::Reserved,
                "the camera's own click is reserved");
            ProductLiveAfAreaSpot own_spot;
            (void)RunMove(own,ProductLiveAfAreaEnd::Placed,&own_spot);
            check(own_spot.x==got[i].x && own_spot.y==got[i].y && own_spot.width==got[i].width && own_spot.height==got[i].height,
                "the place is the one of the camera's own click on the same pixel");
        }
        check(runs[0]==1 && runs[1]==1,"one move for each camera");
    }
}

void ReserveEdgeAndNotShown(){
    const auto shown=MakeShown();
    {   // A does not show column 250 and B does: A takes the nearest column of the row that it shows
        auto cams=MakeCams();
        ProductLiveAfAreaJoinedRecord record;
        check(ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(250,20),true,Clock::now(),record)==ProductLiveAfAreaPress::Reserved,"reserved");
        check(record.cameras[0].outcome==Outcome::Reserved && record.cameras[0].point==LiveCompositePointKind::Edge,"the left camera is given the edge of its row");
        check(record.cameras[1].outcome==Outcome::Reserved && record.cameras[1].point==LiveCompositePointKind::Shown,"the right camera shows the place");
        check(ProductLiveAfAreaJoinedNote(record.cameras[0],0)==LiveAfJoinedEdgeText(false),"the sentence says so (left)");
        check(ProductLiveAfAreaJoinedNote(record.cameras[1],1).empty(),"and says nothing of the camera that shows it");
        ProductLiveAfAreaSpot spot;
        (void)RunMove(*cams[0],ProductLiveAfAreaEnd::Placed,&spot);
        const auto edge=LiveCompositeToJpeg(shown.geometry,LiveCompositeSide::First,250,20,kJpegW,kJpegH);
        check(edge.kind==LiveCompositePointKind::Edge && edge.column==199,"the edge is the last column of A");
        Cam own("own");
        check(ReserveProductLiveAfAreaOn(own,0,ProductLiveAfAreaClick{5,kJpegW,kJpegH,edge.x,edge.y},true,Clock::now())==ProductLiveAfAreaPress::Reserved,"reserved");
        ProductLiveAfAreaSpot own_spot;
        (void)RunMove(own,ProductLiveAfAreaEnd::Placed,&own_spot);
        check(own_spot.x==spot.x && own_spot.y==spot.y,"the frame is where a click on that edge pixel puts it");
    }
    {   // the right camera at the left of the picture
        auto cams=MakeCams();
        ProductLiveAfAreaJoinedRecord record;
        check(ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(20,20),true,Clock::now(),record)==ProductLiveAfAreaPress::Reserved,"reserved");
        check(record.cameras[1].point==LiveCompositePointKind::Edge && ProductLiveAfAreaJoinedNote(record.cameras[1],1)==LiveAfJoinedEdgeText(true),"the right camera");
    }
    {   // a row that neither shows: nothing is reserved, the press is answered by the sentence
        auto cams=MakeCams();
        ProductLiveAfAreaJoinedRecord record;
        check(ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(250,97),true,Clock::now(),record)==ProductLiveAfAreaPress::NotSent,"taken, nothing sent");
        check(record.cameras[0].outcome==Outcome::NotShown && record.cameras[1].outcome==Outcome::NotShown,"neither shows the row");
        check(!cams[0]->turn.View(Clock::now()).busy && !cams[1]->turn.View(Clock::now()).busy,"no turn is busy");
        check(ProductLiveAfAreaJoinedNote(record.cameras[0],0)==LiveAfJoinedNotShownText(false),"the sentence");
    }
    {   // one shows only the edge of its row, the other is refused: the first is still reserved
        auto cams=MakeCams();
        check(cams[1]->turn.Reserve(LiveFocusAction::Near,false,false,Clock::now()),"the right camera is busy");
        ProductLiveAfAreaJoinedRecord record;
        check(ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(50,10),true,Clock::now(),record)==ProductLiveAfAreaPress::Reserved,"the left is reserved");
        check(record.cameras[0].outcome==Outcome::Reserved && record.cameras[1].outcome==Outcome::Refused,"the right is refused");
        check(cams[0]->turn.View(Clock::now()).af_area,"and the left is not undone");
    }
}

void ReserveRefusals(){
    const auto shown=MakeShown();
    {   // both busy: the press is refused, and the record is not the caller's to keep
        auto cams=MakeCams();
        check(cams[0]->turn.Reserve(LiveFocusAction::Near,false,false,Clock::now()) && cams[1]->turn.Reserve(LiveFocusAction::Far,false,false,Clock::now()),"busy");
        ProductLiveAfAreaJoinedRecord record;
        check(ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(150,30),true,Clock::now(),record)==ProductLiveAfAreaPress::Refused,"refused");
    }
    {   // manual focus on one camera
        auto cams=MakeCams();
        cams[0]->focus_mode=0xffffffff;
        ProductLiveAfAreaJoinedRecord record;
        const auto press=ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(150,30),true,Clock::now(),record);
        check(press==ProductLiveAfAreaPress::Reserved && record.cameras[0].outcome==Outcome::Refused && record.cameras[1].outcome==Outcome::Reserved,
            "a mode that takes no move refuses that camera only");
    }
    {   // a camera that is not in the running session
        auto cams=MakeCams();
        ProductLiveAfAreaJoinedRecord record;
        const auto press=ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams,true),shown,ClickAt(150,30),true,Clock::now(),record);
        check(press==ProductLiveAfAreaPress::Reserved && record.cameras[0].outcome==Outcome::Reserved && record.cameras[1].outcome==Outcome::Refused,"the other is reserved");
    }
    {   // the lease word, and a pixel outside the picture the press names
        auto cams=MakeCams();
        ProductLiveAfAreaJoinedRecord record;
        check(ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(150,30),false,Clock::now(),record)==ProductLiveAfAreaPress::Refused,"no lease");
        check(ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(kOutW,30),true,Clock::now(),record)==ProductLiveAfAreaPress::Refused,"x outside");
        check(ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(10,kOutH),true,Clock::now(),record)==ProductLiveAfAreaPress::Refused,"y outside");
        ProductLiveAfAreaJoinedClick empty{7,42,0,0,0,0};
        check(ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,empty,true,Clock::now(),record)==ProductLiveAfAreaPress::Refused,"an empty picture");
        check(!cams[0]->turn.View(Clock::now()).busy && !cams[1]->turn.View(Clock::now()).busy,"nothing was reserved by any of them");
    }
    {   // the picture that was pressed is not the one that is shown: taken, nothing is sent, and the record says so
        auto cams=MakeCams();
        ProductLiveAfAreaJoinedRecord record;
        check(ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(150,30,41),true,Clock::now(),record)==ProductLiveAfAreaPress::NotSent,"another serial");
        check(record.valid && record.moved,"the record says the picture moved");
        ProductLiveAfAreaJoinedClick other_size{7,42,kOutW/2,kOutH,10,10};
        check(ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,other_size,true,Clock::now(),record)==ProductLiveAfAreaPress::NotSent,"another size");
        check(!cams[0]->turn.View(Clock::now()).busy && !cams[1]->turn.View(Clock::now()).busy,"nothing was reserved");
    }
    {   // a camera whose picture is not the size that the merged picture was drawn from
        auto cams=MakeCams();
        cams[0]->newest->width=1000;
        ProductLiveAfAreaJoinedRecord record;
        const auto press=ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(150,30),true,Clock::now(),record);
        check(press==ProductLiveAfAreaPress::Reserved && record.cameras[0].outcome==Outcome::Changed && record.cameras[1].outcome==Outcome::Reserved,"that camera only");
        check(ProductLiveAfAreaJoinedNote(record.cameras[0],0)==LiveAfJoinedMovedText(),"the picture moved");
    }
    {   // a camera without a newest frame
        auto cams=MakeCams();
        cams[1]->newest.reset();
        ProductLiveAfAreaJoinedRecord record;
        const auto press=ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(150,30),true,Clock::now(),record);
        check(press==ProductLiveAfAreaPress::Reserved && record.cameras[1].outcome==Outcome::Refused,"that camera only");
    }
}

// ---- No AF after the move of both cameras --------------------------------------------------------------------------------------------
void NoAfAfterTheMoveOfBothCameras(){
    const auto shown=MakeShown();
    {   // placed on both: no AF for either, whatever comes after the press
        auto cams=MakeCams();
        ProductLiveAfAreaJoinedRecord record;
        const Time now=Clock::now();
        check(ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(150,30),true,now,record)==ProductLiveAfAreaPress::Reserved,"reserved");
        for(int i=0;i<2;++i){
            check(RunMove(*cams[i],ProductLiveAfAreaEnd::Placed)==ProductLiveAfAreaEnd::Placed,"placed");
            check(!cams[i]->turn.View(Clock::now()).running,"the camera is free when the move ends");
            check(RunAf(*cams[i])==0 && cams[i]->drives==0,"no AF for either camera");
        }
    }
    {   // one result is not known: the other camera sends no AF either
        auto cams=MakeCams();
        ProductLiveAfAreaJoinedRecord record;
        const Time now=Clock::now();
        check(ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(150,30),true,now,record)==ProductLiveAfAreaPress::Reserved,"reserved");
        const auto stop_both=[&]{cams[0]->stopped=true;cams[1]->stopped=true;};
        check(RunMove(*cams[0],ProductLiveAfAreaEnd::Uncertain,nullptr,stop_both)==ProductLiveAfAreaEnd::Uncertain,"the first is not known");
        check(RunMove(*cams[1],ProductLiveAfAreaEnd::Placed)==ProductLiveAfAreaEnd::Placed,"the second was placed");
        (void)RunAf(*cams[0]);
        (void)RunAf(*cams[1]);
        check(cams[0]->drives==0 && cams[1]->drives==0,"no AF reaches the send on either camera");
    }
    {   // one refused by the body: no AF for the other either
        auto cams=MakeCams();
        ProductLiveAfAreaJoinedRecord record;
        const Time now=Clock::now();
        check(ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(150,30),true,now,record)==ProductLiveAfAreaPress::Reserved,"reserved");
        check(RunMove(*cams[0],ProductLiveAfAreaEnd::Refused)==ProductLiveAfAreaEnd::Refused,"the first is refused");
        check(RunMove(*cams[1],ProductLiveAfAreaEnd::Placed)==ProductLiveAfAreaEnd::Placed,"the second is placed");
        (void)RunAf(*cams[0]);
        (void)RunAf(*cams[1]);
        check(cams[0]->drives==0 && cams[1]->drives==0,"no AF for either camera");
    }
    {   // nothing reserved: a press on a picture that moved
        auto cams=MakeCams();
        ProductLiveAfAreaJoinedRecord moved;
        const Time now=Clock::now();
        check(ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(150,30,1),true,now,moved)==ProductLiveAfAreaPress::NotSent,"a picture that moved");
        check(RunAf(*cams[0])==0 && RunAf(*cams[1])==0 && cams[0]->drives==0 && cams[1]->drives==0,"nothing is sent");
    }
}

// ---- The answer -----------------------------------------------------------------------------------------------------------------------
WpdAgentV3AfAreaCamera RowOf(const std::string& alias,std::optional<WpdAgentV3AfRect> reported,bool allowed,const std::string& reason){
    WpdAgentV3AfAreaCamera row;
    row.alias=alias;
    row.frame_number=5;row.frame_width=kJpegW;row.frame_height=kJpegH;
    row.reported=reported;
    row.click_allowed=allowed;row.click_reason=reason;
    return row;
}

void FocusMarkOfHeader(){
    const Time now=Clock::now();
    ProductLiveAfAreaKept kept;
    check(!ProductLiveAfAreaFocusMarkOf(kept,now).has_value(),"no header: no mark");
    kept.frame=Header(0);kept.frame_at=now;
    check(ProductLiveAfAreaFocusMarkOf(kept,now+Ms(10))==std::optional<bool>(true),"the body reports the mark (byte 48 is not 1)");
    kept.frame=Header(1);
    check(ProductLiveAfAreaFocusMarkOf(kept,now+Ms(10))==std::optional<bool>(false),"the body does not report it (byte 48 is 1)");
    check(!ProductLiveAfAreaFocusMarkOf(kept,now+LiveAfBoundsMaxAge+Ms(1)).has_value(),"an old header gives no mark");
    check(!ProductLiveAfAreaFocusMarkOf(kept,now-Ms(1)).has_value(),"nor a header from the future");
    // The mark is carried with the camera's row when the row is made from a camera.
    Cam cam("c");
    cam.newest->header=Header(1);cam.newest->at=Clock::now();
    const auto kept_cam=cam.AfAreaView();
    check(ProductLiveAfAreaFocusMarkOf(kept_cam,Clock::now())==std::optional<bool>(false),"a camera's own header");
}

// ---- The marks of the cameras (afAreaMarks) -------------------------------------------------------------------------------------------
// The session's visit of the running cameras, over the fake cameras: a camera that is not there is not visited.
struct MarksStage{
    std::array<std::unique_ptr<Cam>,2>* cams;
    template<class Fn> bool VisitRunningCameras(Fn&& fn){
        for(std::size_t index=0;index<cams->size();++index)if((*cams)[index])fn(index,*(*cams)[index]);
        return true;
    }
};

void MarksOfTheCameras(){
    // The frames of a live view are within kWpdAgentMaxFrameDimension (the answer to afArea names no other); the merged picture's 1280 x 800 JPEG
    // above is the geometry's made-up size and is not a size that a frame of the answer can have.
    constexpr unsigned kFrameW=1024,kFrameH=768;
    static_assert(kFrameW<=kWpdAgentMaxFrameDimension && kFrameH<=kWpdAgentMaxFrameDimension,"a frame of the answer");
    const Time now=Clock::now();
    ProductLiveAfAreaKept kept;
    auto entry=ProductLiveAfAreaMarksOf("CAM-A",kept,now);
    check(entry.alias=="CAM-A" && entry.frame_number==0 && !entry.focus_mark.has_value(),"no frame and no header: nothing");
    kept.newest=ProductLiveAfAreaFrame{5,kFrameW,kFrameH,Header(0),now};
    kept.frame=Header(0);kept.frame_at=now;
    entry=ProductLiveAfAreaMarksOf("CAM-A",kept,now+Ms(10));
    check(entry.frame_number==5 && entry.focus_mark==std::optional<bool>(true),"the frame number and the mark of the header that the body reported");
    kept.frame=Header(1);
    entry=ProductLiveAfAreaMarksOf("CAM-A",kept,now+Ms(10));
    check(entry.frame_number==5 && entry.focus_mark==std::optional<bool>(false),"the mark the body did not report is false, with the frame number");
    entry=ProductLiveAfAreaMarksOf("CAM-A",kept,now+LiveAfBoundsMaxAge+Ms(1));
    check(entry.frame_number==0 && !entry.focus_mark.has_value(),"an old header gives neither a number nor a mark");
    entry=ProductLiveAfAreaMarksOf("CAM-A",kept,now-Ms(1));
    check(entry.frame_number==0 && !entry.focus_mark.has_value(),"nor does a header from the future");
    auto no_header=kept;
    no_header.frame.reset();
    entry=ProductLiveAfAreaMarksOf("CAM-A",no_header,now+Ms(10));
    check(entry.frame_number==0 && !entry.focus_mark.has_value(),"a newest frame whose header is not usable gives nothing");
    auto out_of_range=kept;
    out_of_range.newest->width=0;
    entry=ProductLiveAfAreaMarksOf("CAM-A",out_of_range,now+Ms(10));
    check(entry.frame_number==0 && !entry.focus_mark.has_value(),"a newest frame that the answer to afArea does not name gives nothing");
    // The number is the one that the row of `afArea` gives for the same frame, and the mark is the one that the joined answer carries.
    entry=ProductLiveAfAreaMarksOf("CAM-A",kept,now+Ms(10));
    check(entry.frame_number==DescribeProductLiveAfArea("CAM-A",std::nullopt,kept,0,true,now+Ms(10)).frame_number,"the number is the one of the row of afArea");
    check(entry.focus_mark==ProductLiveAfAreaFocusMarkOf(kept,now+Ms(10)),"the mark is the one that the joined answer carries");

    // The whole answer: both cameras in the order given, each from its own newest header; a camera that is not running has none.
    std::array<std::unique_ptr<Cam>,2> cams{std::make_unique<Cam>("CAM-A"),std::make_unique<Cam>("CAM-B")};
    cams[0]->newest=ProductLiveAfAreaFrame{21,kFrameW,kFrameH,Header(0),Clock::now()};
    cams[1]->newest=ProductLiveAfAreaFrame{34,kFrameW,kFrameH,Header(1),Clock::now()};
    MarksStage stage{&cams};
    const std::vector<std::string> aliases{"CAM-A","CAM-B"};
    const auto both=BuildProductLiveAfAreaMarksAnswer(stage,"wd-8401",aliases);
    check(both.find("\"payload\":{\"cameras\":[{\"alias\":\"CAM-A\",\"frameNumber\":21,\"focusMark\":true},"
        "{\"alias\":\"CAM-B\",\"frameNumber\":34,\"focusMark\":false}]}")!=std::string::npos,"the answer has the number and the mark of each camera");
    check(both.find("\"resultCode\":\"AfAreaMarks\"")!=std::string::npos && both.find("\"requestId\":\"wd-8401\"")!=std::string::npos,"the name of the answer and the request id");
    check(both.find("\"x\"")==std::string::npos && both.find("\"width\"")==std::string::npos && both.find("center")==std::string::npos,
        "the answer carries no position and no size");
    cams[1].reset();
    const auto one=BuildProductLiveAfAreaMarksAnswer(stage,"wd-8401",aliases);
    check(one.find("{\"alias\":\"CAM-B\",\"frameNumber\":0,\"focusMark\":null}")!=std::string::npos &&
        one.find("{\"alias\":\"CAM-A\",\"frameNumber\":21,\"focusMark\":true}")!=std::string::npos,"a camera that is not running has no number and no mark");
}

void AnswerOfTheJoinedMove(){
    const auto shown=MakeShown();
    // The cameras are made first: a press is taken only when its time is not before the camera's newest decoded frame.
    auto cams=MakeCams();
    const Time now=Clock::now();
    ProductLiveAfAreaJoinedRecord record;
    check(ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(50,10),true,now,record)==ProductLiveAfAreaPress::Reserved,"reserved");
    // A's own frame is reported around the JPEG pixel of the place; B's header is not usable.
    const auto point=LiveCompositeToJpeg(shown.geometry,LiveCompositeSide::First,50,10,kJpegW,kJpegH);
    const std::vector<WpdAgentV3AfAreaCamera> rows{
        RowOf("first",WpdAgentV3AfRect{point.x-20,point.y-10,41,21},true,{}),
        RowOf("second",std::nullopt,false,"waiting")};
    const std::vector<std::optional<bool>> marks{true,std::nullopt};
    const auto answer=BuildProductLiveAfAreaJoinedAnswer(rows,marks,shown,{},record,now+Ms(500));
    check(answer.frame_number==7 && answer.placement_serial==42 && answer.frame_width==kOutW && answer.frame_height==kOutH,"the picture of the answer");
    check(answer.cameras.size()==2 && answer.cameras[0].alias=="first" && answer.cameras[1].alias=="second","one row for each camera, in order");
    check(answer.cameras[0].reported.has_value(),"the green outline is written back into the merged picture");
    if(answer.cameras[0].reported){
        const auto& g=*answer.cameras[0].reported;
        check(g.x<=50 && 50<g.x+g.width && g.y<=10 && 10<g.y+g.height && g.x+g.width<=kOutW && g.y+g.height<=kOutH,"it holds the pixel and lies in the picture");
    }
    check(answer.cameras[0].focus_mark==std::optional<bool>(true),"the mark of the body, true");
    check(!answer.cameras[1].reported && !answer.cameras[1].focus_mark.has_value(),"no outline and no mark for a header that is not usable");
    check(answer.cameras[0].reason.empty() && answer.cameras[1].reason=="waiting","the reason of a camera that cannot take it");
    check(answer.click.allowed && answer.click.reason.empty(),"a press can be taken when one camera can");
    check(!answer.focus.allowed && !answer.focus.reason.empty() && answer.focus.reason==ProductLiveAfAreaSentence(LiveAfJoinedNoFollowText()),"and the second press says why not");
    check(answer.requested.has_value(),"the outline of the press is shown for ten seconds");
    if(answer.requested){
        const auto& r=*answer.requested;
        check(r.x<=50 && 50<r.x+r.width && r.y<=10 && 10<r.y+r.height,"around the pixel that was pressed");
    }
    const auto late=BuildProductLiveAfAreaJoinedAnswer(rows,marks,shown,{},record,now+std::chrono::seconds(11));
    check(!late.requested.has_value(),"and it goes after that time");
    const std::vector<std::optional<bool>> false_marks{false,false};
    const auto not_reported=BuildProductLiveAfAreaJoinedAnswer(rows,false_marks,shown,{},record,now);
    check(not_reported.cameras[0].focus_mark==std::optional<bool>(false),"the mark of the body, false");
    // The reason that holds every camera back.
    const auto held=BuildProductLiveAfAreaJoinedAnswer(rows,marks,shown,"held",record,now);
    check(!held.click.allowed && held.click.reason=="held" && held.cameras[0].reason=="held" && held.cameras[1].reason=="held","a hold");
    // No picture is shown.
    const auto none=BuildProductLiveAfAreaJoinedAnswer(rows,marks,std::nullopt,{},record,now);
    check(none.frame_width==0 && !none.click.allowed && !none.click.reason.empty() && !none.cameras[0].reported.has_value() && !none.requested.has_value(),"no picture");
    // The picture moved after the press: no red outline, and the sentence.
    auto moved_shown=shown;moved_shown.placement_serial=43;
    check(!BuildProductLiveAfAreaJoinedAnswer(rows,marks,moved_shown,{},record,now).requested.has_value(),"a press on another picture shows no outline");
    ProductLiveAfAreaJoinedRecord moved;
    check(ReserveProductLiveAfAreaJoinedCore(VisitorOf(cams),shown,ClickAt(50,10,1),true,now,moved)==ProductLiveAfAreaPress::NotSent,"a press on a picture that moved");
    const auto sentence=BuildProductLiveAfAreaJoinedAnswer(rows,marks,shown,{},moved,now);
    check(sentence.line==ProductLiveAfAreaSentence(LiveAfJoinedMovedText()) && !sentence.requested.has_value(),"it says the picture moved");
    check(!sentence.focus.allowed && !sentence.focus.reason.empty(),"the second press is never allowed");
    // The sentences of the answer all pass the rules of the pipe.
    for(const auto& text:{LiveAfJoinedEdgeText(false),LiveAfJoinedEdgeText(true),LiveAfJoinedNotShownText(false),LiveAfJoinedNotShownText(true),
            LiveAfJoinedMovedText(),LiveAfJoinedNoFollowText(),LiveAfJoinedHintText()})
        check(!ProductLiveAfAreaSentence(text).empty(),"a sentence of the merged picture passes the pipe's rules");
    check(!ProductLiveAfAreaJoinedMergedHint().empty(),"the hint");
}

// The picture with B on the left (#463): the rows come in the order of hello (CAM-A, CAM-B), and each camera's own frame is written back on the
// side where that camera stands, not on the side of its row.
void BLeftPicture(){
    const m2::RigPlacement today;
    const auto b_left=m2::SwapSides(today);
    check(ProductLiveAfAreaJoinedSideIndex(today,"CAM-A",0)==0 && ProductLiveAfAreaJoinedSideIndex(today,"CAM-B",1)==1,"today: A is the left, B the right");
    check(ProductLiveAfAreaJoinedSideIndex(b_left,"CAM-A",0)==1 && ProductLiveAfAreaJoinedSideIndex(b_left,"CAM-B",1)==0,"B left: the sides are exchanged");
    check(ProductLiveAfAreaJoinedSideIndex(b_left,"first",0)==0 && ProductLiveAfAreaJoinedSideIndex(b_left,"second",1)==1,"a name that is not a rig camera keeps its row");
    auto shown=MakeShown();
    shown.geometry.placement=b_left;
    const auto left_point=LiveCompositeToJpeg(shown.geometry,LiveCompositeSide::First,50,10,kJpegW,kJpegH);
    const auto right_point=LiveCompositeToJpeg(shown.geometry,LiveCompositeSide::Second,250,10,kJpegW,kJpegH);
    // CAM-A (row 0) stands on the right, CAM-B (row 1) on the left.
    const std::vector<WpdAgentV3AfAreaCamera> rows{
        RowOf("CAM-A",WpdAgentV3AfRect{right_point.x-20,right_point.y-10,41,21},true,{}),
        RowOf("CAM-B",WpdAgentV3AfRect{left_point.x-20,left_point.y-10,41,21},true,{})};
    const std::vector<std::optional<bool>> marks{true,true};
    ProductLiveAfAreaJoinedRecord record;
    const auto answer=BuildProductLiveAfAreaJoinedAnswer(rows,marks,shown,{},record,Clock::now());
    check(answer.cameras.size()==2 && answer.cameras[0].alias=="CAM-A" && answer.cameras[1].alias=="CAM-B","the rows keep the order of hello");
    check(answer.cameras[0].reported.has_value() && answer.cameras[1].reported.has_value(),"both outlines are written back");
    if(answer.cameras[0].reported && answer.cameras[1].reported){
        const auto& a=*answer.cameras[0].reported;
        const auto& b=*answer.cameras[1].reported;
        check(a.x<=250 && 250<a.x+a.width,"CAM-A's frame lies around the pixel of the right side");
        check(b.x<=50 && 50<b.x+b.width,"CAM-B's frame lies around the pixel of the left side");
    }
    // The same rows with today's placement: A is the left, so its frame is written back with the left source's table, the one that holds the columns
    // 0..199, and not around the pixel 250 of the right side where the same rows put it when A stands on the right.
    auto today_shown=MakeShown();
    today_shown.geometry.placement=today;
    const auto mixed=BuildProductLiveAfAreaJoinedAnswer(rows,marks,today_shown,{},record,Clock::now());
    check(mixed.cameras[0].reported.has_value() && mixed.cameras[0].reported->x+mixed.cameras[0].reported->width<=200,
        "with A on the left, its frame is written back in the columns of the left source, not on the right side");
}

// The press on the merged picture with B on the left (#463, M2): the camera of each side comes from the placement of the picture, so a click on
// the left half goes to CAM-B (the second row of hello) and a click on the right half to CAM-A, and each is given the place of the side it stands on.
// The same click gives the same place to the camera that stands on that side, whichever body that is, and a press on a picture that is no longer
// the one shown reserves nothing for either body.
struct JoinedPressOfBodies{
    ProductLiveAfAreaPress press{};
    ProductLiveAfAreaJoinedRecord record;
    std::array<bool,2> reserved{};                       // by body (the order of hello: CAM-A, CAM-B)
    std::array<ProductLiveAfAreaSpot,2> spot{};          // by body
};

// A stage 2 that runs the two cameras of the registration, in the order of hello.
struct JoinedStage{
    std::array<std::unique_ptr<Cam>,2>& cams;
    template<class Fn> bool VisitRunningCameras(Fn&& fn){
        for(std::size_t i=0;i<cams.size();++i)fn(i,*cams[i]);
        return true;
    }
};

JoinedPressOfBodies JoinedPressOn(const m2::RigPlacement& placement,std::uint32_t x,std::uint32_t y,std::uint64_t serial=42){
    const std::vector<std::string> aliases{"CAM-A","CAM-B"};
    std::array<std::unique_ptr<Cam>,2> cams{std::make_unique<Cam>("CAM-A"),std::make_unique<Cam>("CAM-B")};
    JoinedStage stage{cams};
    auto shown=MakeShown();
    shown.geometry.placement=placement;
    JoinedPressOfBodies out;
    out.press=ReserveProductLiveAfAreaJoinedCore(ProductLiveAfAreaJoinedVisitor(stage,aliases,placement),shown,ClickAt(x,y,serial),true,Clock::now(),out.record);
    for(std::size_t body=0;body<2;++body){
        out.reserved[body]=cams[body]->turn.View(Clock::now()).af_area;
        if(out.reserved[body])(void)RunMove(*cams[body],ProductLiveAfAreaEnd::Placed,&out.spot[body]);
    }
    return out;
}

bool SameSpot(const ProductLiveAfAreaSpot& a,const ProductLiveAfAreaSpot& b){
    return a.x==b.x && a.y==b.y && a.width==b.width && a.height==b.height;
}

void BLeftPressGoesToTheCameraOfThatSide(){
    const m2::RigPlacement today;
    const auto b_left=m2::SwapSides(today);
    const struct{std::uint32_t x,y;}places[]{{20,20},{50,10},{100,10},{120,60},{150,30},{199,94},{250,20}};
    for(const auto& place:places){
        const auto a_press=JoinedPressOn(today,place.x,place.y);
        const auto b_press=JoinedPressOn(b_left,place.x,place.y);
        check(a_press.press==ProductLiveAfAreaPress::Reserved && b_press.press==ProductLiveAfAreaPress::Reserved,"the press is reserved in both placements");
        // The side that shows the pixel itself (a click at the left half is the left picture's pixel; at the right half the right picture's).
        const auto side_shown=[&](const JoinedPressOfBodies& press,std::size_t side){
            return press.record.cameras[side].point==LiveCompositePointKind::Shown;
        };
        const std::size_t left_body_today=0,left_body_b_left=1;   // the body at the left of the picture
        if(place.x<100){
            // Only the left picture shows the pixel: the camera at the left is moved, whichever body it is.
            check(side_shown(a_press,0) && side_shown(b_press,0) && a_press.reserved[left_body_today] && b_press.reserved[left_body_b_left],
                "a click on the left half moves the camera that stands at the left");
            check(!side_shown(a_press,1) && !side_shown(b_press,1),"and the right picture does not show the pixel itself");
            check(SameSpot(a_press.spot[left_body_today],b_press.spot[left_body_b_left]),"the camera at the left is given the same place whichever body it is");
        } else if(place.x>=200){
            // Only the right picture shows the pixel.
            check(side_shown(a_press,1) && side_shown(b_press,1) && a_press.reserved[1] && b_press.reserved[0],
                "a click on the right half moves the camera that stands at the right");
            check(!side_shown(a_press,0) && !side_shown(b_press,0),"and the left picture does not show the pixel itself");
            check(SameSpot(a_press.spot[1],b_press.spot[0]),"the camera at the right is given the same place whichever body it is");
        } else {
            // Both show it: each body is given the place of the side it stands on.
            check(a_press.reserved[0] && a_press.reserved[1] && b_press.reserved[0] && b_press.reserved[1] &&
                side_shown(a_press,0) && side_shown(a_press,1) && side_shown(b_press,0) && side_shown(b_press,1),"both cameras show the pixel and both are moved");
            check(SameSpot(a_press.spot[0],b_press.spot[1]) && SameSpot(a_press.spot[1],b_press.spot[0]),
                "with B at the left, CAM-B is given the place that CAM-A had at the left, and CAM-A the place that CAM-B had");
        }
        // What the frames of each body are: the body at a side is the one that its own click on that side's picture would move.
        const auto left_point=LiveCompositeToJpeg(MakeShown().geometry,LiveCompositeSide::First,place.x,place.y,kJpegW,kJpegH);
        if(left_point.kind==LiveCompositePointKind::Shown){
            Cam own("own");
            check(ReserveProductLiveAfAreaOn(own,0,ProductLiveAfAreaClick{5,kJpegW,kJpegH,left_point.x,left_point.y},true,Clock::now())==ProductLiveAfAreaPress::Reserved,
                "the camera's own click on the left picture is reserved");
            ProductLiveAfAreaSpot own_spot;
            (void)RunMove(own,ProductLiveAfAreaEnd::Placed,&own_spot);
            check(SameSpot(b_press.spot[1],own_spot),"CAM-B, at the left, is given the place of its own click on the left picture");
        }
    }
    // A press on a picture that is not the one shown (another serial) reserves nothing for either body, in either placement.
    for(const auto& placement:{today,b_left}){
        const auto stale=JoinedPressOn(placement,50,10,41);
        check(stale.press==ProductLiveAfAreaPress::NotSent && stale.record.moved && !stale.reserved[0] && !stale.reserved[1],
            "a press on another picture is taken, reserves no move for any body and sends nothing");
    }
}

// ---- Quarter turns by side (#463 stage 2) ----
// T-B7: the picture above with each side's frame turned by the count of its side (the table value of MakeGeometry turned by TurnPoint over the
// stored size 640 x 400). A press on it gives each body the place that the same press gives on the picture of the same bodies with no turn: the
// pixel of that body's JPEG in the stored order, and the alias of the side it stands on.
LiveCompositeGeometry MakeTurnedGeometry(const m2::RigPlacement& placement){
    auto geometry=MakeGeometry();
    const auto turns=m2::SideTurnsOf(placement);
    auto mapped=std::make_shared<m2::MappedFixedSeamInput>(*geometry.tables);
    mapped->camera_a=[k=turns.left](render::Point p,render::Point& out){
        if(p.x>=200.0 || p.y>=95.0)return false;
        out=m2::TurnPoint({p.x*3.0+0.5,p.y*4.0},640,400,k);return true;
    };
    mapped->camera_b=[k=turns.right](render::Point p,render::Point& out){
        if(p.x<100.0 || p.y>=95.0)return false;
        out=m2::TurnPoint({(p.x-100.0)*3.0,p.y*4.0},640,400,k);return true;
    };
    geometry.tables=mapped;geometry.placement=placement;geometry.turns=turns;
    return geometry;
}
JoinedPressOfBodies JoinedPressOnGeometry(const LiveCompositeGeometry& geometry,std::uint32_t x,std::uint32_t y){
    const std::vector<std::string> aliases{"CAM-A","CAM-B"};
    std::array<std::unique_ptr<Cam>,2> cams{std::make_unique<Cam>("CAM-A"),std::make_unique<Cam>("CAM-B")};
    JoinedStage stage{cams};
    auto shown=MakeShown();
    shown.geometry=geometry;
    JoinedPressOfBodies out;
    out.press=ReserveProductLiveAfAreaJoinedCore(ProductLiveAfAreaJoinedVisitor(stage,aliases,geometry.placement),shown,ClickAt(x,y),true,Clock::now(),out.record);
    for(std::size_t body=0;body<2;++body){
        out.reserved[body]=cams[body]->turn.View(Clock::now()).af_area;
        if(out.reserved[body])(void)RunMove(*cams[body],ProductLiveAfAreaEnd::Placed,&out.spot[body]);
    }
    return out;
}
void TurnedPressGoesToTheStoredPixel(){
    const struct{std::uint32_t x,y;}places[]{{20,20},{50,10},{100,10},{120,60},{150,30},{199,94},{250,20}};
    for(const std::size_t index:{std::size_t{2},std::size_t{10}}){
        const auto& placement=kTwelvePlacements[index];
        const std::string label="#"+std::to_string(index)+": ";
        // The same bodies on the same sides with no turn.
        const m2::RigPlacement unturned{m2::PlacedCamera{placement.left.body,m2::QuarterTurns{}},m2::PlacedCamera{placement.right.body,m2::QuarterTurns{}}};
        auto upright=MakeGeometry();upright.placement=unturned;
        const auto turned=MakeTurnedGeometry(placement);
        check(LiveCompositeAliasAt(turned,LiveCompositeSide::First)==m2::RigBodyAlias(placement.left.body) &&
            LiveCompositeAliasAt(turned,LiveCompositeSide::Second)==m2::RigBodyAlias(placement.right.body),(label+"the alias of each side").c_str());
        for(const auto& place:places){
            for(const auto side:{LiveCompositeSide::First,LiveCompositeSide::Second}){
                const auto want=LiveCompositeToJpeg(upright,side,place.x,place.y,kJpegW,kJpegH);
                const auto got=LiveCompositeToJpeg(turned,side,place.x,place.y,kJpegW,kJpegH);
                check(got.kind==want.kind && got.x==want.x && got.y==want.y && got.column==want.column,(label+"the pixel of the JPEG in the stored order").c_str());
            }
            const auto want=JoinedPressOnGeometry(upright,place.x,place.y);
            const auto got=JoinedPressOnGeometry(turned,place.x,place.y);
            check(got.press==want.press && got.press==ProductLiveAfAreaPress::Reserved && got.reserved==want.reserved,(label+"the same bodies are moved").c_str());
            for(std::size_t body=0;body<2;++body)
                if(want.reserved[body])check(SameSpot(got.spot[body],want.spot[body]),(label+"each body is given the place of the picture with no turn").c_str());
            for(std::size_t side=0;side<2;++side)
                check(got.record.cameras[side].point==want.record.cameras[side].point,(label+"what each side shows").c_str());
        }
    }
}
}

int main(){
    // The AF press builds the request of the focus drive, which makes COM objects (as in the gate tests).
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return 2;
    NoAfAfterPlacedMove();
    NoAfAfterOtherEnds();
    NoAfInOtherTurns();
    ReserveBothFramesLikeTheirOwnClicks();
    ReserveEdgeAndNotShown();
    ReserveRefusals();
    NoAfAfterTheMoveOfBothCameras();
    FocusMarkOfHeader();
    MarksOfTheCameras();
    AnswerOfTheJoinedMove();
    BLeftPicture();
    BLeftPressGoesToTheCameraOfThatSide();
    TurnedPressGoesToTheStoredPixel();
    std::cout<<"live af area joined: "<<checks<<" checks, "<<failures<<" failures\n";
    return failures==0?0:1;
}
