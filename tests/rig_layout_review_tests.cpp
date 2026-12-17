// The review report of a composite made with the cameras placed another way (#463): report v14 (rigLayout, provisionalCondition,
// parentConditionSha256, rigLayoutRecordUnreadable) written by the real writer and read back by the real reader, the readers' refusals of a v14 report
// that says more or less than one state allows, the composite that follows the placement (the left of the picture is the body on the left), the originals
// that stay in alias order, and the confirmed position that names its roles by the placement.
//
// Everything is synthetic and camera free, and no window is opened. The frames are flat JPEGs of the full sensor size with a different grey per body
// (CAM-A 40, CAM-B 220), so that the picture says which body is the one on the left: the fixed seam render matches the colour of the body on the
// right to the body on the left (a gain per channel measured over the paper pixels of the overlap, kept over the whole of the right body), so the whole
// picture is drawn in the grey of the body on the left, whichever body that is. The rig is the synthetic one of
// tests/registered_review_fixture.hpp (10 pixels per mm); the B-left rig is the same two cameras with their matrices traded, written as profile 2.1.0.
// Argument 1 is the shared rig profile v2 fixture folder. Every size, value and tolerance below is a value of this test.
#include "a0/m2/experimental/rig_placement.hpp"
#include "a0/m2/experimental/still_review.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "registered_review_fixture.hpp"
#include <Windows.h>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace rr=registered_review_fixture;
namespace fs=std::filesystem;
namespace render=a0::m2::render;
using namespace a0::m2::experimental;

namespace {
int checks=0,failures=0;
void Check(bool value,const char* what,int line){++checks;if(!value){++failures;std::cerr<<"FAILED (line "<<line<<"): "<<what<<'\n';}}
#define CHECK(expr) Check((expr),#expr,__LINE__)

bool Has(const std::string& text,const std::string& part){return text.find(part)!=std::string::npos;}
// Replaces the first occurrence of `from` and fails the check when it is absent, so that a test that edits a text never edits nothing.
std::string Once(std::string text,const std::string& from,const std::string& to,int line){
    const auto at=text.find(from);
    if(at==std::string::npos){Check(false,("test token absent: "+from).c_str(),line);return text;}
    text.replace(at,from.size(),to);return text;
}
#define ONCE(text,from,to) Once((text),(from),(to),__LINE__)

fs::path TempParent(){
    char* value=nullptr;size_t length=0;
    if(_dupenv_s(&value,&length,"A0_TEST_TMPDIR")==0 && value!=nullptr){
        const std::string text(value);std::free(value);
        if(!text.empty())return fs::path(text);
    }
    return fs::temp_directory_path();
}
void WriteText(const fs::path& path,const std::string& text){std::ofstream out(path,std::ios::binary|std::ios::trunc);out<<text;}
fs::path root;
std::string base_profile;

RigPlacement PlacedBoth(RigBody left,int turns){
    return RigPlacement{PlacedCamera{left,QuarterTurns::Check(turns)},PlacedCamera{OtherBody(left),QuarterTurns::Check(turns)}};
}

// ---- The rig with B on the left -----------------------------------------------------------------------------------------------------
// The synthetic rig of the fixture has CAM-A on the left (the smaller document X). The B-left rig has the matrices traded: CAM-B takes the left
// matrix and CAM-A the right one, and the profile is 2.1.0 with the order CAM-B-left-CAM-A-right (the only pair the reader takes). `turned` is the
// same rig mounted a half turn.
std::string BLeftProfile(const std::string& base,bool turned){
    auto text=rr::ProfileText(base,turned);
    if(turned){text=rr::WithMatrix(text,0,{-10,0,7359+5660.0,0,-10,4911-100.0});text=rr::WithMatrix(text,1,{-10,0,7359-100.0,0,-10,4911-100.0});}
    else{text=rr::WithMatrix(text,0,{10,0,-5660,0,10,100});text=rr::WithMatrix(text,1,{10,0,100,0,10,100});}
    text=ONCE(text,"\"schemaVersion\": \"2.0.0\"","\"schemaVersion\": \"2.1.0\"");
    return ONCE(text,"\"cameraOrder\": \"CAM-A-left-CAM-B-right\"","\"cameraOrder\": \"CAM-B-left-CAM-A-right\"");
}
// The same settings folder as registered_review_fixture::MakeSettings (the sample ranges of that fixture), with the placement of the condition set.
// A placement that the older records can say is left out (absent: condition v3).
rr::Settings MakePlacedSettings(const fs::path& folder,const std::string& profile,MountOrientation orientation,const render::OutputRaster& raster,
    const std::optional<RigPlacement>& placement){
    fs::create_directories(folder);
    FixedCompositeConditionV3 c;
    c.created_utc="2026-11-04T12:00:00Z";c.revision.sequence=1;c.revision.change.kind=FixedCompositeRevisionKind::created;
    c.source.profile_file=CopyFixedCompositeProfile(folder,profile,rr::kHash);
    c.source.profile_file_sha256=rr::kHash(std::vector<unsigned char>(profile.begin(),profile.end()));
    c.source.profile_fingerprint_sha256=a0::m2::RigProfileV2::Parse(profile).FingerprintSha256();
    c.source.policy_sha256=std::string(64,'c');
    c.orientation=orientation;c.placement=placement;c.raster=raster;c.seam.column=rr::kSeam;c.seam.origin=FixedSeamOrigin::operator_set;
    auto& g=c.registration;
    g.envelope={10,2,1,5};
    g.limits.brown_lowe_alpha=8;g.limits.brown_lowe_beta=0.3;g.limits.minimum_unique_blocks=2;g.limits.maximum_prediction_sigma_px=1.0;
    g.limits.maximum_residual_rms_px=0.5;g.limits.maximum_residual_p95_px=1.0;g.limits.maximum_bin_bias_px=0.5;g.limits.convergence_px=0.02;g.limits.start_agreement_px=0.3;
    g.geometry={8,72,256};g.surface_envelope=SurfaceEnvelope{40,8};g.apply_beyond_envelope=true;g.parallax=FixedCompositeConditionV3::Registration::Parallax{1.0};
    c.seam_gate={1.0,0.25};
    ValidateFixedCompositeConditionV3(c);
    const auto revisions=folder/std::string(kFixedCompositeRevisionFolderName);
    fs::create_directories(revisions);
    WriteFixedCompositeConditionV3(revisions,c);
    auto loaded=LoadActiveFixedCompositeRevisionV3(revisions,rr::kHash);
    if(!loaded)throw std::runtime_error("the written revision did not come back");
    return {folder,std::move(*loaded),profile};
}

// ---- One run of the writer and the reader ---------------------------------------------------------------------------------------------
struct Outcome {StillReviewResult result;SavedStillReview saved;std::string text;};
Outcome Run(const StillReviewRequest& request){
    Outcome o;
    o.result=WriteUncalibratedStillReview(request);
    o.text=rr::ReadText(o.result.report);
    o.saved=LoadSavedStillReview(o.result.report);
    return o;
}
// The grey of the picture's middle row at `fraction` of its width. The thumbnail of the result is the saved composite, reduced.
int GreyAt(const Outcome& o,double fraction){
    const auto& t=o.result.thumbnail;
    if(t.width==0 || t.height==0 || t.bgr.size()<static_cast<size_t>(t.width)*t.height*3){Check(false,"the thumbnail of the composite is there",__LINE__);return -1;}
    const unsigned x=static_cast<unsigned>(t.width*fraction),y=t.height/2;
    return t.bgr[(static_cast<size_t>(y)*t.width+x)*3+1];
}
bool Near(int value,int want){return std::abs(value-want)<=8;}   // a flat grey through JPEG

constexpr int kGreyA=40,kGreyB=220;
const std::string kLayoutKeys="\"provisionalCondition\":false,\"parentConditionSha256\":null,\"rigLayoutRecordUnreadable\":false,\"sourceDimensions\":";

// ---- 1. The report v14 of a swapped rig, written and read back ----------------------------------------------------------------------------
// Today's placement (A on the left) keeps v13 and its bytes; B on the left is v14; the originals stay in alias order; the composite shows the body on
// the left on the left.
void RoundTrip(const rr::Frames& frames,const rr::Settings& a_left,const rr::Settings& b_left){
    std::cout<<"report v14 round trip\n";
    const auto b_placement=PlacedBoth(RigBody::cam_b,0);
    // The control: today's placement, no placement given.
    const auto control=Run(rr::RequestFor(frames,"control",a_left,4));
    CHECK(Has(control.text,"\"a0.uncalibrated-still-review.v13\"") && !Has(control.text,"rigLayout") && !Has(control.text,"provisionalCondition") && !Has(control.text,"mountOrientation"));
    CHECK(!control.saved.placement.has_value());
    // The writer's report of today's placement does not change when the placement is given as the default: one state, one form, the same bytes.
    {
        auto q=rr::RequestFor(frames,"control-default-given",a_left,4);
        q.placement=CompositePlacement{};
        const auto given=Run(q);
        CHECK(given.text==control.text && given.saved.jpeg_sha256==control.saved.jpeg_sha256);
    }
    // The picture of today's placement: A (grey 40) on the left, and B (grey 220) matched to it on the right.
    CHECK(Near(GreyAt(control,0.125),kGreyA) && Near(GreyAt(control,0.875),kGreyA));

    // B on the left, the placement given.
    auto q=rr::RequestFor(frames,"b-left",b_left,4);
    q.placement=CompositePlacement{b_placement};
    const auto b=Run(q);
    CHECK(Has(b.text,"\"a0.uncalibrated-still-review.v14\"") && !Has(b.text,"\"a0.uncalibrated-still-review.v13\""));
    CHECK(Has(b.text,"},\"rigLayout\":"+RigPlacementJson(b_placement)+","+kLayoutKeys));
    CHECK(!Has(b.text,"mountOrientation"));
    // The inputs stay in alias order (CAM-A first) whichever side each body is on, with the hash of its own original.
    {
        const auto at_a=b.text.find("\"alias\":\"CAM-A\""),at_b=b.text.find("\"alias\":\"CAM-B\"");
        CHECK(at_a!=std::string::npos && at_b!=std::string::npos && at_a<at_b);
        CHECK(Has(b.text,"\"alias\":\"CAM-A\",\"path\":") && Has(b.text,"\"sha256\":\""+rr::Sha(frames.a)+"\""));
        CHECK(b.saved.camera_a_sha256==rr::Sha(frames.a) && b.saved.camera_b_sha256==rr::Sha(frames.b) && b.saved.camera_a_sha256!=b.saved.camera_b_sha256);
        CHECK(b.saved.camera_a_original.parent_path().filename()=="CAM-A" && b.saved.camera_b_original.parent_path().filename()=="CAM-B");
    }
    // The reader gives back what the writer said.
    CHECK(b.saved.placement.has_value() && *b.saved.placement==CompositePlacement{b_placement});
    CHECK(b.saved.geometry.orientation==MountOrientation::normal);
    CHECK(b.saved.fixed_composite_registration.has_value() && b.saved.fixed_composite_registration->condition_sha256==b_left.loaded.file_sha256);
    // The composite follows the placement: the left of the picture is body B (grey 220), and body A (grey 40) is matched to it on the right.
    CHECK(Near(GreyAt(b,0.125),kGreyB) && Near(GreyAt(b,0.875),kGreyB));
    // The same frames and the same condition without the placement in the request: the writer says the condition's own placement, the same bytes.
    {
        const auto implicit=Run(rr::RequestFor(frames,"b-left-implicit",b_left,4));
        CHECK(implicit.text==b.text && implicit.saved.jpeg_sha256==b.saved.jpeg_sha256);
    }
    // Threads do not change a byte of it (the report is deterministic for any placement).
    {
        const auto one=Run([&]{auto r=rr::RequestFor(frames,"b-left-1",b_left,1);r.placement=CompositePlacement{b_placement};return r;}());
        CHECK(one.text==b.text && one.saved.jpeg_sha256==b.saved.jpeg_sha256);
    }
    // A request that names another placement than the condition's is refused before anything is made.
    {
        auto wrong=rr::RequestFor(frames,"b-left-wrong",b_left,4);
        wrong.placement=CompositePlacement{RigPlacement{}};
        bool refused=false;
        try{(void)WriteUncalibratedStillReview(wrong);}catch(const std::exception&){refused=true;}
        CHECK(refused && !fs::exists(frames.root/"b-left-wrong"/"uncalibrated-review.json"));
    }
}

// The layout members of the other states of v14: a start from a provisional condition (its parent named), a layout record that could not be read (A on
// the left, which is v14 only for that), and the half-turn rigs.
void OtherStates(const rr::Frames& frames,const rr::Settings& a_left,const rr::Settings& b_left,const rr::Settings& a_turned,const rr::Settings& b_turned){
    std::cout<<"the other states of v14\n";
    const auto b_placement=PlacedBoth(RigBody::cam_b,0);
    // A provisional condition: the parent is named, and read back.
    {
        const std::string parent(64,'e');
        auto q=rr::RequestFor(frames,"b-left-provisional",b_left,4);
        q.placement=CompositePlacement{b_placement,true,parent,false};
        const auto o=Run(q);
        CHECK(Has(o.text,"\"a0.uncalibrated-still-review.v14\"") && Has(o.text,"\"provisionalCondition\":true,\"parentConditionSha256\":\""+parent+"\",\"rigLayoutRecordUnreadable\":false,"));
        CHECK(o.saved.placement && o.saved.placement->provisional && o.saved.placement->parent_condition_sha256==parent && o.saved.placement->placement==b_placement);
    }
    // The layout record could not be read, B on the left: both flags are said.
    {
        auto q=rr::RequestFor(frames,"b-left-unreadable",b_left,4);
        q.placement=CompositePlacement{b_placement,false,std::nullopt,true};
        const auto o=Run(q);
        CHECK(Has(o.text,"\"provisionalCondition\":false,\"parentConditionSha256\":null,\"rigLayoutRecordUnreadable\":true,"));
        CHECK(o.saved.placement && o.saved.placement->layout_record_unreadable && !o.saved.placement->provisional);
    }
    // Today's placement whose layout record could not be read: v14 only because of that, with A on the left in the layout.
    {
        auto q=rr::RequestFor(frames,"a-left-unreadable",a_left,4);
        q.placement=CompositePlacement{RigPlacement{},false,std::nullopt,true};
        const auto o=Run(q);
        CHECK(Has(o.text,"\"a0.uncalibrated-still-review.v14\"") && Has(o.text,"\"rigLayout\":"+RigPlacementJson(RigPlacement{})) && !Has(o.text,"mountOrientation"));
        CHECK(o.saved.placement && o.saved.placement->layout_record_unreadable && o.saved.placement->placement==RigPlacement{});
        CHECK(o.saved.geometry.orientation==MountOrientation::normal);
        CHECK(Near(GreyAt(o,0.125),kGreyA) && Near(GreyAt(o,0.875),kGreyA));   // the picture is today's
    }
    // The rig mounted a half turn, A on the left: v13 with mountOrientation as before, whether or not the placement is given (the default one).
    {
        const auto plain=Run(rr::RequestFor(frames,"a-turned",a_turned,4));
        CHECK(Has(plain.text,"\"a0.uncalibrated-still-review.v13\"") && Has(plain.text,"\"mountOrientation\":\"rotated-180\"") && !Has(plain.text,"rigLayout"));
        auto q=rr::RequestFor(frames,"a-turned-given",a_turned,4);
        q.placement=CompositePlacement{PlacedBoth(RigBody::cam_a,2)};
        const auto given=Run(q);
        CHECK(given.text==plain.text && given.saved.jpeg_sha256==plain.saved.jpeg_sha256 && !given.saved.placement.has_value());
        CHECK(given.saved.geometry.orientation==MountOrientation::rotated_180);
    }
    // The half-turn rig with its layout record unreadable: v14, no mountOrientation, and the reader gives the orientation back from the layout.
    {
        auto q=rr::RequestFor(frames,"a-turned-unreadable",a_turned,4);
        q.placement=CompositePlacement{PlacedBoth(RigBody::cam_a,2),false,std::nullopt,true};
        const auto o=Run(q);
        CHECK(Has(o.text,"\"a0.uncalibrated-still-review.v14\"") && !Has(o.text,"mountOrientation") && Has(o.text,"\"rigLayout\":"+RigPlacementJson(PlacedBoth(RigBody::cam_a,2))));
        CHECK(o.saved.geometry.orientation==MountOrientation::rotated_180 && o.saved.placement && o.saved.placement->placement==PlacedBoth(RigBody::cam_a,2));
    }
    // B on the left and the rig mounted a half turn: v14 with both counts 2, the orientation read back, the originals in alias order.
    {
        const auto placement=PlacedBoth(RigBody::cam_b,2);
        auto q=rr::RequestFor(frames,"b-turned",b_turned,4);
        q.placement=CompositePlacement{placement};
        const auto o=Run(q);
        CHECK(Has(o.text,"\"a0.uncalibrated-still-review.v14\"") && Has(o.text,"\"rigLayout\":"+RigPlacementJson(placement)) && !Has(o.text,"mountOrientation"));
        CHECK(o.saved.geometry.orientation==MountOrientation::rotated_180 && o.saved.placement && o.saved.placement->placement==placement);
        CHECK(o.saved.camera_a_sha256==rr::Sha(frames.a) && o.saved.camera_b_sha256==rr::Sha(frames.b));
    }
}

// ---- 2. What a reader refuses of a v14 report ---------------------------------------------------------------------------------------------
// The report of B on the left, edited one way at a time, in a folder of its own with the same composite JPEG; the reader either takes it or refuses.
void Refusals(const rr::Frames& frames,const rr::Settings& a_left,const rr::Settings& b_left){
    std::cout<<"what the reader refuses of v14\n";
    const auto b_placement=PlacedBoth(RigBody::cam_b,0);
    auto q=rr::RequestFor(frames,"refusal-base",b_left,4);
    q.placement=CompositePlacement{b_placement};
    const auto base=Run(q);
    const auto a_control=Run(rr::RequestFor(frames,"refusal-a-control",a_left,4));
    const auto damaged=root/"damaged";fs::create_directories(damaged);
    fs::copy_file(base.saved.jpeg,damaged/"uncalibrated-review.jpg",fs::copy_options::overwrite_existing);
    const auto report=damaged/"uncalibrated-review.json";
    const auto loads=[&](const std::string& text){
        WriteText(report,text);
        try{(void)LoadSavedStillReview(report);}catch(const std::exception&){return false;}
        return true;
    };
    CHECK(loads(base.text));
    const std::string layout=RigPlacementJson(b_placement);
    const std::string hash(64,'e');

    // What is taken.
    CHECK(loads(ONCE(base.text,"\"provisionalCondition\":false,\"parentConditionSha256\":null","\"provisionalCondition\":true,\"parentConditionSha256\":\""+hash+"\"")));
    CHECK(loads(ONCE(base.text,"\"rigLayoutRecordUnreadable\":false","\"rigLayoutRecordUnreadable\":true")));

    // The alias that is not a permutation of the inputs: both sides one body, a body that is not one of the two, the two inputs traded.
    CHECK(!loads(ONCE(base.text,layout,ONCE(layout,"\"camera\":\"CAM-B\"","\"camera\":\"CAM-A\""))));
    CHECK(!loads(ONCE(base.text,layout,ONCE(layout,"\"camera\":\"CAM-A\"","\"camera\":\"CAM-B\""))));
    CHECK(!loads(ONCE(base.text,layout,ONCE(layout,"\"camera\":\"CAM-B\"","\"camera\":\"CAM-C\""))));
    CHECK(!loads(ONCE(base.text,layout,ONCE(layout,"\"camera\":\"CAM-A\"","\"camera\":\"cam-a\""))));
    {
        auto traded=ONCE(base.text,"\"alias\":\"CAM-A\"","\"alias\":\"CAM-X\"");
        traded=ONCE(traded,"\"alias\":\"CAM-B\"","\"alias\":\"CAM-A\"");
        traded=ONCE(traded,"\"alias\":\"CAM-X\"","\"alias\":\"CAM-B\"");
        CHECK(!loads(traded));
    }
    // mountOrientation does not belong to v14: the layout says it.
    CHECK(!loads(ONCE(base.text,"\"sourceDimensions\":","\"mountOrientation\":\"rotated-180\",\"sourceDimensions\":")));
    CHECK(!loads(ONCE(base.text,"\"sourceDimensions\":","\"mountOrientation\":\"normal\",\"sourceDimensions\":")));
    // The parent is named exactly when the condition is provisional.
    CHECK(!loads(ONCE(base.text,"\"provisionalCondition\":false","\"provisionalCondition\":true")));                               // provisional, no parent
    CHECK(!loads(ONCE(base.text,"\"parentConditionSha256\":null","\"parentConditionSha256\":\""+hash+"\"")));                         // a parent, not provisional
    CHECK(!loads(ONCE(base.text,"\"provisionalCondition\":false,\"parentConditionSha256\":null","\"provisionalCondition\":true,\"parentConditionSha256\":\"abc\"")));
    CHECK(!loads(ONCE(base.text,"\"provisionalCondition\":false,\"parentConditionSha256\":null","\"provisionalCondition\":true,\"parentConditionSha256\":\""+std::string(64,'E')+"\"")));
    // The flags are booleans, nothing else.
    CHECK(!loads(ONCE(base.text,"\"rigLayoutRecordUnreadable\":false","\"rigLayoutRecordUnreadable\":0")));
    CHECK(!loads(ONCE(base.text,"\"rigLayoutRecordUnreadable\":false","\"rigLayoutRecordUnreadable\":\"false\"")));
    CHECK(!loads(ONCE(base.text,"\"provisionalCondition\":false","\"provisionalCondition\":\"false\"")));
    CHECK(!loads(ONCE(base.text,"\"provisionalCondition\":false","\"provisionalCondition\":null")));
    // One state, one form: v14 only when the layout needs saying. Today's placement with nothing else to say is v13, never v14.
    CHECK(!loads(ONCE(base.text,layout,RigPlacementJson(RigPlacement{}))));                       // A on the left, both 0
    CHECK(!loads(ONCE(base.text,layout,RigPlacementJson(PlacedBoth(RigBody::cam_a,2)))));         // A on the left, both 2 (mountOrientation says that)
    // A placement that stage 1 does not draw: one quarter turn, unequal counts.
    CHECK(!loads(ONCE(base.text,"\"quarterTurns\":0}","\"quarterTurns\":1}")));
    CHECK(!loads(ONCE(base.text,"\"quarterTurns\":0}}","\"quarterTurns\":2}}")));
    CHECK(!loads(ONCE(base.text,layout,"{\"left\":{\"camera\":\"CAM-B\",\"quarterTurns\":0},\"right\":{\"camera\":\"CAM-A\",\"quarterTurns\":0},\"extra\":1}")));
    // The members are exactly the v14 ones, and the schema says v14.
    CHECK(!loads(ONCE(base.text,"\"rigLayoutRecordUnreadable\":false,","")));
    CHECK(!loads(ONCE(base.text,"\"rigLayout\":"+layout+",","")));
    CHECK(!loads(ONCE(base.text,"\"a0.uncalibrated-still-review.v14\"","\"a0.uncalibrated-still-review.v13\"")));   // v13 with the v14 members
    CHECK(!loads(ONCE(a_control.text,"\"a0.uncalibrated-still-review.v13\"","\"a0.uncalibrated-still-review.v14\"")));   // v14 without them
    CHECK(!loads(ONCE(base.text,"\"a0.uncalibrated-still-review.v14\"","\"a0.uncalibrated-still-review.v15\"")));
    // The edits above are the only ones that matter: the written report is still taken.
    CHECK(loads(base.text));
}

// ---- 3. The confirmed position names its roles by the placement -----------------------------------------------------------------------------
// A hand position (report v9 and later) says which camera is the reference and which the target. With B on the left the reference is CAM-B (the body on
// the left), as every other record of a swapped rig says; with A on the left the text is what it was.
void ConfirmedPositionRoles(const rr::Frames& frames,const rr::Settings& a_left,const rr::Settings& b_left){
    std::cout<<"the confirmed position names its roles by the placement\n";
    {
        auto q=rr::RequestFor(frames,"hand-a-left",a_left,4);
        q.fixed_composite_registration->confirmed_position=rr::HandPosition(a_left);
        const auto o=Run(q);
        CHECK(Has(o.text,"\"confirmedPosition\":{\"referenceCamera\":\"CAM-A\",\"targetCamera\":\"CAM-B\",\"serial\":4,"));
        CHECK(o.saved.fixed_composite_registration && o.saved.fixed_composite_registration->registration.confirmed_position.has_value());
    }
    {
        auto q=rr::RequestFor(frames,"hand-b-left",b_left,4);
        q.placement=CompositePlacement{PlacedBoth(RigBody::cam_b,0)};
        q.fixed_composite_registration->confirmed_position=rr::HandPosition(b_left);
        const auto o=Run(q);
        CHECK(Has(o.text,"\"confirmedPosition\":{\"referenceCamera\":\"CAM-B\",\"targetCamera\":\"CAM-A\",\"serial\":4,"));
        CHECK(!Has(o.text,"\"referenceCamera\":\"CAM-A\"") && !Has(o.text,"\"targetCamera\":\"CAM-B\""));
        CHECK(o.saved.fixed_composite_registration && o.saved.fixed_composite_registration->registration.confirmed_position.has_value());
    }
}

void Guard(const char* name,const std::function<void()>& section){
    try{section();}
    catch(const std::exception& error){++checks;++failures;std::cerr<<"FAILED: "<<name<<" threw: "<<error.what()<<'\n';}
}
}

int main(int argc,char** argv){
    try{
        if(argc<2)throw std::invalid_argument("usage: rig_layout_review_tests <rig-profile-v2 fixture folder>");
        rr::Hr(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
        base_profile=rr::ReadText(fs::path(argv[1])/"calibrated-draft.json");
        if(base_profile.empty())throw std::invalid_argument("the fixture is missing");
        root=TempParent()/("rig-layout-review-test-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
        fs::create_directories(root);
        const auto raster=rr::TallRaster();
        const auto b_placement=PlacedBoth(RigBody::cam_b,0);
        const auto a_left=rr::MakeSettings(root/"settings-a-left",rr::ProfileText(base_profile,false),MountOrientation::normal,raster);
        const auto b_left=MakePlacedSettings(root/"settings-b-left",BLeftProfile(base_profile,false),MountOrientation::normal,raster,b_placement);
        const auto a_turned=rr::MakeSettings(root/"settings-a-turned",rr::ProfileText(base_profile,true),MountOrientation::rotated_180,raster);
        const auto b_turned=MakePlacedSettings(root/"settings-b-turned",BLeftProfile(base_profile,true),MountOrientation::rotated_180,raster,PlacedBoth(RigBody::cam_b,2));
        CHECK(b_left.loaded.condition.placement.has_value() && PlacementOfCondition(b_left.loaded.condition)==b_placement);
        CHECK(!a_left.loaded.condition.placement && PlacementOfCondition(a_left.loaded.condition)==RigPlacement{});
        // Per-body greys: CAM-A 40, CAM-B 220.
        const auto frames=rr::MakeFrames(root,"flat-ab",rr::Flat(kGreyA),rr::Flat(kGreyB));
        Guard("round trip",[&]{RoundTrip(frames,a_left,b_left);});
        Guard("other states",[&]{OtherStates(frames,a_left,b_left,a_turned,b_turned);});
        Guard("refusals",[&]{Refusals(frames,a_left,b_left);});
        Guard("confirmed position roles",[&]{ConfirmedPositionRoles(frames,a_left,b_left);});
        std::cout<<"checks="<<checks<<" failures="<<failures<<"\n";
        std::error_code ignored;fs::remove_all(root,ignored);
        return failures?1:0;
    }catch(const std::exception& error){
        std::cerr<<"exception: "<<error.what()<<"\n";
        return 2;
    }
}
