// The placement of the two cameras (#463, rig_placement.hpp): the algebra of bodies, sides and quarter turns over all 32 placements, the JSON
// of a placement, rig profile 2.1.0, condition v4, the provisional condition and the calibration's profile text per body. Camera free; files go
// to a temporary folder only. Argument 1 is the shared rig profile v2 fixture folder.
// Every size, position and tolerance below is a value of this test; the rig is synthetic (two cameras side by side, 10 pixels per mm).
#include "a0/common/protocol_json.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/fixed_composite_recalibration.hpp"
#include "a0/m2/experimental/rig_placement.hpp"
#include "a0/m2/rig_profile_v2.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

using namespace a0::m2::experimental;
namespace rc=a0::m2::experimental::recalibration;
namespace render=a0::m2::render;
namespace ps=a0::phase0::experimental::pair_synthetic;
namespace json=a0::common::protocol_json;
namespace fs=std::filesystem;
using a0::m2::RigProfileV2;
using namespace std::chrono_literals;

namespace {
int checks=0,failures=0;
void Check(bool value,const char* what){++checks;if(!value){++failures;std::cerr<<"FAILED: "<<what<<'\n';}}
#define CHECK(expr) Check((expr),#expr)
template<class Call> bool Throws(Call call){
    try{call();}catch(const std::exception&){return true;}
    return false;
}
#define REJECT(expr) Check(Throws([&]{(void)(expr);}),"rejects: " #expr)

const FixedCompositeSha256 kHash=ps::Hash();
const auto kCreated=std::chrono::system_clock::time_point{std::chrono::sys_days{std::chrono::year{2026}/11/4}+12h+34min+56s};
const FixedCompositeCreationCheckV3 kAccept=[](const FixedCompositeConditionV3&,const FixedCompositeProfileBinding&){};

std::string ReadAll(const fs::path& path){std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
std::string Replace(std::string text,const std::string& from,const std::string& to){
    const auto at=text.find(from);
    if(at==std::string::npos){Check(false,("test token absent: "+from).c_str());return text;}
    text.replace(at,from.size(),to);return text;
}
bool Contains(const std::string& text,const std::string& part){return text.find(part)!=std::string::npos;}
std::string Trimmed(std::string text){while(!text.empty() && (text.back()=='\n' || text.back()=='\r' || text.back()==' '))text.pop_back();return text;}
std::string HashOf(const std::string& text){return kHash(std::vector<unsigned char>(text.begin(),text.end()));}
fs::path TempParent(){
    char* value=nullptr;size_t length=0;
    if(_dupenv_s(&value,&length,"A0_TEST_TMPDIR")==0 && value!=nullptr){
        const std::string text(value);std::free(value);
        if(!text.empty())return fs::path(text);
    }
    return fs::temp_directory_path();
}
fs::path NewFolder(const std::string& name){
    const auto root=TempParent()/("a0-rig-placement-"+name+"-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);return root;
}

std::string draft,blank;

std::vector<RigPlacement> AllPlacements(){
    std::vector<RigPlacement> all;
    for(const auto left:{RigBody::cam_a,RigBody::cam_b})
        for(int l=0;l<4;++l)for(int r=0;r<4;++r)
            all.push_back(RigPlacement{PlacedCamera{left,QuarterTurns::Check(l)},PlacedCamera{OtherBody(left),QuarterTurns::Check(r)}});
    return all;
}
RigPlacement PlacedBoth(RigBody left,int turns){
    return RigPlacement{PlacedCamera{left,QuarterTurns::Check(turns)},PlacedCamera{OtherBody(left),QuarterTurns::Check(turns)}};
}
bool CountIsZeroOrTwo(QuarterTurns t){return t.Count()==0 || t.Count()==2;}

// ---- Section 1. Bodies, sides and turns ---------------------------------------------------------------------------------------
void Algebra(){
    const auto all=AllPlacements();
    CHECK(all.size()==32);
    int supported=0,mount=0;
    for(const auto& p:all){
        CHECK(IsValidPlacement(p));
        const bool a_left=p.left.body==RigBody::cam_a;
        // A value of each body goes to its slot and comes back.
        const std::array<int,2> registered{10,20};
        const auto sides=ToSides(p,registered);
        CHECK(sides[0]==(a_left?10:20) && sides[1]==(a_left?20:10));
        CHECK(ToRegistered(p,sides)==registered);
        const std::array<int,2> slots{3,4};
        CHECK(ToSides(p,ToRegistered(p,slots))==slots);
        // The record's pairs are keyed by the body, in alias order, whatever the sides.
        const auto keyed=AliasValuesOfSlots(p,std::array<int,2>{111,222});
        CHECK(keyed[0].body==RigBody::cam_a && keyed[1].body==RigBody::cam_b);
        CHECK(RigBodyAlias(keyed[0].body)=="CAM-A" && RigBodyAlias(keyed[1].body)=="CAM-B");
        CHECK(keyed[0].value==(a_left?111:222) && keyed[1].value==(a_left?222:111));
        const auto by_alias=AliasValuesOfRegistered(std::array<int,2>{5,6});
        CHECK(by_alias[0].body==RigBody::cam_a && by_alias[0].value==5 && by_alias[1].body==RigBody::cam_b && by_alias[1].value==6);
        // The one tie of a side to a body.
        CHECK(RegisteredIndexAt(p,RigSide::left)==(a_left?0u:1u) && RegisteredIndexAt(p,RigSide::right)==(a_left?1u:0u));
        CHECK(AliasAt(p,RigSide::left)==(a_left?"CAM-A":"CAM-B") && AliasAt(p,RigSide::right)==(a_left?"CAM-B":"CAM-A"));
        CHECK(SideOf(p,RigBody::cam_a)==(a_left?RigSide::left:RigSide::right) && SideOf(p,RigBody::cam_b)==(a_left?RigSide::right:RigSide::left));
        CHECK(TurnsOf(p,RigBody::cam_a)==(a_left?p.left.turns:p.right.turns) && TurnsOf(p,RigBody::cam_b)==(a_left?p.right.turns:p.left.turns));
        // Which placements the older forms and stage 1 carry.
        const bool uniform=p.left.turns==p.right.turns && CountIsZeroOrTwo(p.left.turns);
        CHECK(IsSupportedPlacement(p)==uniform);
        CHECK(IsMountOrientationPlacement(p)==(uniform && a_left));
        CHECK(UniformMountOrientation(p).has_value()==uniform);
        supported+=IsSupportedPlacement(p)?1:0;mount+=IsMountOrientationPlacement(p)?1:0;
        // The two aliases are the inputs' two aliases, in either order.
        CHECK(IsAliasPermutation(p,"CAM-A","CAM-B") && IsAliasPermutation(p,"CAM-B","CAM-A"));
        CHECK(!IsAliasPermutation(p,"CAM-A","CAM-A") && !IsAliasPermutation(p,"CAM-B","CAM-B") && !IsAliasPermutation(p,"CAM-A","CAM-C"));
        CHECK(!IsAliasPermutation(p,"","") && !IsAliasPermutation(p,"cam-a","cam-b") && !IsAliasPermutation(p,"CAM-A ","CAM-B"));
        // The swap carries each body's turns with it, and nothing is sent to a body.
        const auto swapped=SwapSides(p);
        CHECK(IsValidPlacement(swapped) && BodyAt(swapped,RigSide::left)==BodyAt(p,RigSide::right) && BodyAt(swapped,RigSide::right)==BodyAt(p,RigSide::left));
        CHECK(TurnsOf(swapped,RigBody::cam_a)==TurnsOf(p,RigBody::cam_a) && TurnsOf(swapped,RigBody::cam_b)==TurnsOf(p,RigBody::cam_b));
        CHECK(SwapSides(swapped)==p);
        CHECK(RegisteredIndexAt(swapped,RigSide::left)==RegisteredIndexAt(p,RigSide::right));
        // The turn of one camera changes that camera only; the opposite step undoes it.
        for(const auto body:{RigBody::cam_a,RigBody::cam_b}){
            const auto turned=TurnCamera(p,body,TurnDirection::clockwise);
            CHECK(TurnsOf(turned,body)==TurnsOf(p,body)+QuarterTurns::Check(1));
            CHECK(TurnsOf(turned,OtherBody(body))==TurnsOf(p,OtherBody(body)));
            CHECK(BodyAt(turned,RigSide::left)==BodyAt(p,RigSide::left));
            CHECK(TurnCamera(turned,body,TurnDirection::counterclockwise)==p);
        }
        const auto both=TurnBoth(p,TurnDirection::clockwise);
        CHECK(both.left.turns==p.left.turns+QuarterTurns::Check(1) && both.right.turns==p.right.turns+QuarterTurns::Check(1) && both.left.body==p.left.body);
        CHECK(TurnBoth(both,TurnDirection::counterclockwise)==p);
        // Four turns of one camera are no turn.
        auto four=p;for(int i=0;i<4;++i)four=TurnCamera(four,RigBody::cam_b,TurnDirection::clockwise);
        CHECK(four==p);
    }
    CHECK(supported==4 && mount==2);
    // The default value is today's placement with no turn, and it is the one MountOrientation::normal says.
    CHECK(RigPlacement{}==PlacementOfMountOrientation(MountOrientation::normal) && RigPlacement{}==PlacedBoth(RigBody::cam_a,0));
    CHECK(PlacementOfMountOrientation(MountOrientation::rotated_180)==PlacedBoth(RigBody::cam_a,2));
    CHECK(IsMountOrientationPlacement(RigPlacement{}) && IsSupportedPlacement(RigPlacement{}));
    // A placement with one camera on both sides is refused everywhere.
    const RigPlacement twice{PlacedCamera{RigBody::cam_a,QuarterTurns{}},PlacedCamera{RigBody::cam_a,QuarterTurns{}}};
    CHECK(!IsValidPlacement(twice) && !IsSupportedPlacement(twice) && !IsMountOrientationPlacement(twice) && !IsAliasPermutation(twice,"CAM-A","CAM-B"));
    REJECT(RegisteredIndexAt(twice,RigSide::left));
    REJECT(SwapSides(twice));
    REJECT(RigPlacementJson(twice));
    REJECT(RigLayoutLogFields(twice));
    // Names.
    CHECK(RigBodyAlias(RigBody::cam_a)=="CAM-A" && RigBodyAlias(RigBody::cam_b)=="CAM-B");
    CHECK(RigBodyOfAlias("CAM-A")==RigBody::cam_a && RigBodyOfAlias("CAM-B")==RigBody::cam_b);
    CHECK(!RigBodyOfAlias("") && !RigBodyOfAlias("CAM-C") && !RigBodyOfAlias("cam-a") && !RigBodyOfAlias("CAM-A "));
    CHECK(RigSideName(RigSide::left)=="left" && RigSideName(RigSide::right)=="right");
    CHECK(SlotOf(RigSide::left)==0u && SlotOf(RigSide::right)==1u && SideOfSlot(0)==RigSide::left && SideOfSlot(1)==RigSide::right);
    REJECT(SideOfSlot(2));
    REJECT(RigBodyAtRegisteredIndex(2));
    CHECK(!kQuarterTurnPlacementsSupported);
}

// ---- Section 2. The placement as JSON and in logs -------------------------------------------------------------------------------
struct JsonFailure {[[noreturn]] static void Fail(std::string_view,std::string_view){throw std::invalid_argument("test json");}};
RigPlacement ReadPlacement(const std::string& text){
    const auto value=json::BasicJsonParser<JsonFailure>(text).Parse();
    return RigPlacementOfJson(value);
}
void Json(){
    const auto b_left=PlacedBoth(RigBody::cam_b,0);
    CHECK(RigPlacementJson(b_left)=="{\"left\":{\"camera\":\"CAM-B\",\"quarterTurns\":0},\"right\":{\"camera\":\"CAM-A\",\"quarterTurns\":0}}");
    CHECK(RigPlacementJson(RigPlacement{})=="{\"left\":{\"camera\":\"CAM-A\",\"quarterTurns\":0},\"right\":{\"camera\":\"CAM-B\",\"quarterTurns\":0}}");
    CHECK(RigLayoutLogFields(b_left)=="rig_left=CAM-B rig_left_turns=0 rig_right=CAM-A rig_right_turns=0");
    CHECK(RigLayoutLogFields(PlacedBoth(RigBody::cam_a,2))=="rig_left=CAM-A rig_left_turns=2 rig_right=CAM-B rig_right_turns=2");
    // Every placement reads back as it was written, the unsupported ones included (the reader does not apply IsSupportedPlacement).
    for(const auto& p:AllPlacements())CHECK(ReadPlacement(RigPlacementJson(p))==p);
    // Strict: the lexeme of a count is one digit 0..3.
    const std::string good="{\"left\":{\"camera\":\"CAM-A\",\"quarterTurns\":2},\"right\":{\"camera\":\"CAM-B\",\"quarterTurns\":2}}";
    CHECK(ReadPlacement(good)==PlacedBoth(RigBody::cam_a,2));
    for(const char* count:{"2.0","02","2e0","-0","-1","4","10","\"2\"","null","true","0x2","+2"})REJECT(ReadPlacement(Replace(good,"\"quarterTurns\":2},\"right\"","\"quarterTurns\":"+std::string(count)+"},\"right\"")));
    // The members are exactly the expected ones.
    REJECT(ReadPlacement(Replace(good,"\"right\":","\"extra\":1,\"right\":")));
    REJECT(ReadPlacement(Replace(good,"\"left\":{\"camera\":\"CAM-A\",\"quarterTurns\":2},","")));
    REJECT(ReadPlacement(Replace(good,"\"right\"","\"middle\"")));
    REJECT(ReadPlacement(Replace(good,"\"camera\":\"CAM-A\",\"quarterTurns\":2},\"right\"","\"camera\":\"CAM-A\",\"quarterTurns\":2,\"extra\":0},\"right\"")));
    REJECT(ReadPlacement(Replace(good,"\"camera\":\"CAM-A\",","")));
    // The two bodies, each once.
    REJECT(ReadPlacement(Replace(good,"\"camera\":\"CAM-B\"","\"camera\":\"CAM-A\"")));
    REJECT(ReadPlacement(Replace(good,"\"camera\":\"CAM-A\"","\"camera\":\"CAM-B\"")));
    REJECT(ReadPlacement(Replace(good,"\"camera\":\"CAM-B\"","\"camera\":\"CAM-C\"")));
    REJECT(ReadPlacement(Replace(good,"\"camera\":\"CAM-B\"","\"camera\":\"cam-b\"")));
    REJECT(ReadPlacement(Replace(good,"\"camera\":\"CAM-B\"","\"camera\":1")));
    REJECT(ReadPlacement("[]"));
    REJECT(ReadPlacement("{}"));
    REJECT(ReadPlacement("\"left\""));
}

// ---- Section 3. Rig profile 2.0.0 and 2.1.0 ---------------------------------------------------------------------------------------
std::string BLeftOf(std::string text){
    text=Replace(text,"\"schemaVersion\": \"2.0.0\"","\"schemaVersion\": \"2.1.0\"");
    return Replace(text,"\"cameraOrder\": \"CAM-A-left-CAM-B-right\"","\"cameraOrder\": \"CAM-B-left-CAM-A-right\"");
}
render::OutputRaster SmallRaster(){return render::OutputRaster{render::DocumentRegionUm{100000,100000,110000,108000},254,100,80};}
bool SameParameters(const render::DocumentRenderParameters& a,const render::DocumentRenderParameters& b){
    return a.camera_a.document_to_image==b.camera_a.document_to_image && a.camera_b.document_to_image==b.camera_b.document_to_image &&
        a.layout==b.layout && a.resampling==b.resampling && a.raster.width_pixels==b.raster.width_pixels && a.raster.height_pixels==b.raster.height_pixels;
}
void Profiles(const fs::path& fixtures){
    CHECK(ProfileCameraOrderFor(RigPlacement{})=="CAM-A-left-CAM-B-right" && ProfileCameraOrderFor(PlacedBoth(RigBody::cam_b,0))=="CAM-B-left-CAM-A-right");
    CHECK(ProfileSchemaVersionFor("CAM-A-left-CAM-B-right")=="2.0.0" && ProfileSchemaVersionFor("CAM-A-top-CAM-B-bottom")=="2.0.0");
    CHECK(ProfileSchemaVersionFor("CAM-B-left-CAM-A-right")=="2.1.0");
    CHECK(!ProfileSchemaVersionFor("") && !ProfileSchemaVersionFor("CAM-B-top-CAM-A-bottom") && !ProfileSchemaVersionFor("cam-b-left-cam-a-right"));
    CHECK(LeftBodyOfProfileCameraOrder("CAM-A-left-CAM-B-right")==RigBody::cam_a && LeftBodyOfProfileCameraOrder("CAM-B-left-CAM-A-right")==RigBody::cam_b);
    CHECK(!LeftBodyOfProfileCameraOrder("CAM-A-top-CAM-B-bottom") && !LeftBodyOfProfileCameraOrder("x"));

    // 2.0.0 is read as before: the same fingerprint as the shared fixture's own (computed apart from the product reader).
    const auto a=RigProfileV2::Parse(draft);
    CHECK(!a.CameraBLeft());
    CHECK(a.FingerprintSha256()==Trimmed(ReadAll(fixtures/"calibrated-draft.sha256")));
    // 2.1.0 pairs with the order CAM-B-left-CAM-A-right and only with it.
    const auto b_text=BLeftOf(draft);
    const auto b=RigProfileV2::Parse(b_text);
    CHECK(b.CameraBLeft() && b.FingerprintSha256()!=a.FingerprintSha256());
    REJECT(RigProfileV2::Parse(Replace(draft,"\"schemaVersion\": \"2.0.0\"","\"schemaVersion\": \"2.1.0\"")));                          // 2.1.0 with an A-left order
    REJECT(RigProfileV2::Parse(Replace(b_text,"\"schemaVersion\": \"2.1.0\"","\"schemaVersion\": \"2.0.0\"")));                           // 2.0.0 with the B-left order
    REJECT(RigProfileV2::Parse(Replace(draft,"\"cameraOrder\": \"CAM-A-left-CAM-B-right\"","\"cameraOrder\": \"CAM-B-left-CAM-A-right\"")));   // the order alone
    REJECT(RigProfileV2::Parse(Replace(b_text,"\"schemaVersion\": \"2.1.0\"","\"schemaVersion\": \"2.2.0\"")));
    REJECT(RigProfileV2::Parse(Replace(blank,"\"schemaVersion\": \"2.0.0\"","\"schemaVersion\": \"2.1.0\"")));                              // 2.1.0 needs a document plane
    CHECK(!RigProfileV2::Parse(blank).CameraBLeft());
    // The old gates read camera_a as CAM-A and so refuse a B-left profile; the gate in sides reads it.
    const auto raster=SmallRaster();
    REJECT(b.ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear));
    const auto old_way=a.ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
    const auto in_sides=a.ValidateCalibrationForEvaluationInSides(raster,render::Resampling::bilinear);
    CHECK(SameParameters(old_way,in_sides));       // A on the left: exactly the old gate
    const auto swapped=b.ValidateCalibrationForEvaluationInSides(raster,render::Resampling::bilinear);
    // The same two matrices under the same aliases (the text edit changed the order only), so the slots trade places.
    CHECK(swapped.camera_a.document_to_image==old_way.camera_b.document_to_image && swapped.camera_b.document_to_image==old_way.camera_a.document_to_image);
    CHECK(swapped.layout==old_way.layout);
}

// ---- Section 4. Condition v3 and v4 ----------------------------------------------------------------------------------------------
content_registration::RegistrationLimits Limits(){
    content_registration::RegistrationLimits l;
    l.brown_lowe_alpha=8;l.brown_lowe_beta=0.3;l.minimum_unique_blocks=3;l.maximum_prediction_sigma_px=0.5;l.maximum_residual_rms_px=0.75;
    l.maximum_residual_p95_px=1.5;l.maximum_bin_bias_px=0.4;l.convergence_px=0.05;l.start_agreement_px=0.25;
    return l;
}
FixedCompositeV3Request Request(const std::string& profile){
    FixedCompositeV3Request r;
    r.profile_file="wpd-fixed-composite-profile-test.json";r.profile_bytes=profile;r.policy_sha256=std::string(64,'d');
    r.sequence=1;r.change.kind=FixedCompositeRevisionKind::created;
    r.raster=SmallRaster();r.seam_column=50;r.seam_origin=FixedSeamOrigin::band_center_provisional;
    r.registration.envelope.position_mm=5;r.registration.envelope.rotation_deg=1.5;r.registration.envelope.tilt_deg=2.5;r.registration.envelope.height_percent=3;
    r.registration.limits=Limits();
    r.registration.geometry={2,72,96};
    r.registration.surface_envelope=SurfaceEnvelope{40,8};
    r.registration.apply_beyond_envelope=true;
    r.registration.surface_scale_warn_percent=std::nullopt;
    r.registration.parallax=FixedCompositeConditionV3::Registration::Parallax{1.0};
    r.seam_gate={1.0,8.0};
    r.revision_rules.manual_adjustment_max_seam_px=std::nullopt;
    return r;
}
FixedCompositeConditionV3 Make(const FixedCompositeV3Request& r){return MakeFixedCompositeConditionV3(r,kCreated,kHash,kAccept);}
FixedCompositeV3Request PlacedRequest(const RigPlacement& p){
    auto r=Request(BodyAt(p,RigSide::left)==RigBody::cam_a?draft:BLeftOf(draft));
    r.placement=p;
    r.orientation=UniformMountOrientation(p).value_or(MountOrientation::normal);
    return r;
}

void Conditions(){
    // No placement member: the record is v3 and says the placement with mountOrientation, exactly as before.
    const auto v3=Make(Request(draft));
    const auto v3_text=FormatFixedCompositeConditionV3(v3);
    CHECK(!v3.placement && PlacementOfCondition(v3)==PlacementOfMountOrientation(MountOrientation::normal));
    CHECK(Contains(v3_text,"\"schema\":\"a0.fixed-composite-condition.v3\"") && Contains(v3_text,"\"mountOrientation\":\"normal\"") && !Contains(v3_text,"referenceCamera"));
    CHECK(FormatFixedCompositeConditionV3(ParseFixedCompositeConditionV3(v3_text))==v3_text);
    {
        auto turned=Request(draft);turned.orientation=MountOrientation::rotated_180;
        const auto c=Make(turned);
        CHECK(!c.placement && PlacementOfCondition(c)==PlacementOfMountOrientation(MountOrientation::rotated_180));
        CHECK(Contains(FormatFixedCompositeConditionV3(c),"\"mountOrientation\":\"rotated-180\""));
    }
    // One form per placement: a placement that mountOrientation can say is never written as v4.
    for(const auto& p:AllPlacements())if(IsMountOrientationPlacement(p)){
        auto r=Request(draft);r.placement=p;r.orientation=*UniformMountOrientation(p);
        REJECT(Make(r));
    }
    // B on the left, both cameras turned 0 or 2: v4, with the cameras named by alias.
    for(const int turns:{0,2}){
        const auto p=PlacedBoth(RigBody::cam_b,turns);
        const auto c=Make(PlacedRequest(p));
        CHECK(c.placement && *c.placement==p && PlacementOfCondition(c)==p && c.orientation==*UniformMountOrientation(p));
        const auto text=FormatFixedCompositeConditionV3(c);
        CHECK(FixedCompositeConditionSchemaOf(text)=="a0.fixed-composite-condition.v4");
        CHECK(Contains(text,"\"referenceCamera\":\"CAM-B\",\"targetCamera\":\"CAM-A\",\"mountQuarterTurns\":{\"CAM-A\":"+std::to_string(turns)+",\"CAM-B\":"+std::to_string(turns)+"}"));
        CHECK(!Contains(text,"mountOrientation"));
        const auto back=ParseFixedCompositeConditionV3(text);
        CHECK(back.placement && *back.placement==p && back.orientation==c.orientation && FormatFixedCompositeConditionV3(back)==text);
        // The same record, except for its placement members, as the v3 record of the same request.
        CHECK(Contains(text,"\"seam\":{\"column\":50,\"origin\":\"band-center-provisional\"}"));
        // The reader refuses what the writer refuses.
        REJECT(ParseFixedCompositeConditionV3(Replace(text,"\"mountQuarterTurns\":{\"CAM-A\":"+std::to_string(turns),"\"mountQuarterTurns\":{\"CAM-A\":"+std::to_string(turns)+".0")));
        REJECT(ParseFixedCompositeConditionV3(Replace(text,"\"mountQuarterTurns\":{\"CAM-A\":"+std::to_string(turns),"\"mountQuarterTurns\":{\"CAM-A\":0"+std::to_string(turns))));
        REJECT(ParseFixedCompositeConditionV3(Replace(text,"\"mountQuarterTurns\":{\"CAM-A\":"+std::to_string(turns),"\"mountQuarterTurns\":{\"CAM-A\":-0")));
        REJECT(ParseFixedCompositeConditionV3(Replace(text,"\"mountQuarterTurns\":{\"CAM-A\":"+std::to_string(turns),"\"mountQuarterTurns\":{\"CAM-A\":4")));
        REJECT(ParseFixedCompositeConditionV3(Replace(text,"\"targetCamera\":\"CAM-A\"","\"targetCamera\":\"CAM-B\"")));      // one camera on both sides
        REJECT(ParseFixedCompositeConditionV3(Replace(text,"\"targetCamera\":\"CAM-A\"","\"targetCamera\":\"CAM-C\"")));
        REJECT(ParseFixedCompositeConditionV3(Replace(text,"\"mountQuarterTurns\":{\"CAM-A\":","\"mountQuarterTurns\":{\"CAM-C\":")));
        REJECT(ParseFixedCompositeConditionV3(Replace(text,"\"approval\":\"unapproved\",","\"approval\":\"unapproved\",\"mountOrientation\":\"normal\",")));   // both forms
        REJECT(ParseFixedCompositeConditionV3(Replace(text,"\"referenceCamera\":\"CAM-B\",\"targetCamera\":\"CAM-A\"","\"referenceCamera\":\"CAM-A\",\"targetCamera\":\"CAM-B\"")));   // A left: v3 says it
        REJECT(ParseFixedCompositeConditionV3(Replace(text,"a0.fixed-composite-condition.v4","a0.fixed-composite-condition.v3")));
        // The writer: one turn that is not carried yet, turns that differ, an orientation that is not the placement's, a profile of the other order.
        auto bad_orientation=PlacedRequest(p);bad_orientation.orientation=turns==0?MountOrientation::rotated_180:MountOrientation::normal;
        REJECT(Make(bad_orientation));
        auto a_profile=PlacedRequest(p);a_profile.profile_bytes=draft;
        REJECT(Make(a_profile));
    }
    {
        auto unequal=PlacedRequest(PlacedBoth(RigBody::cam_b,0));
        unequal.placement=RigPlacement{PlacedCamera{RigBody::cam_b,QuarterTurns::Check(0)},PlacedCamera{RigBody::cam_a,QuarterTurns::Check(2)}};
        REJECT(Make(unequal));
        for(const int turns:{1,3}){
            auto odd=PlacedRequest(PlacedBoth(RigBody::cam_b,0));
            odd.placement=PlacedBoth(RigBody::cam_b,turns);
            REJECT(Make(odd));
        }
        // A v3 request (no placement) with the profile of the other order.
        auto crossed=Request(BLeftOf(draft));
        REJECT(Make(crossed));
    }
    // The v4 file is read through the selection and the chain on disk too: a revision folder with a B-left revision.
    {
        const auto settings=NewFolder("v4-chain");
        const auto profile=ps::ProfileText(draft,false);
        const auto b_profile=BLeftOf(profile);
        auto condition=ps::SampleCondition(settings,b_profile,MountOrientation::normal,ps::TallRaster());
        condition.placement=PlacedBoth(RigBody::cam_b,0);
        ValidateFixedCompositeConditionV3(condition);
        const auto revisions=settings/std::string(kFixedCompositeRevisionFolderName);
        fs::create_directories(revisions);
        WriteFixedCompositeConditionV3(revisions,condition);
        const auto loaded=LoadActiveFixedCompositeRevisionV3(revisions,kHash);
        CHECK(loaded && loaded->condition.placement && *loaded->condition.placement==PlacedBoth(RigBody::cam_b,0) && loaded->profile.parameters.layout==a0::m2::StitchLayout::camera_a_left_camera_b_right);
        std::error_code ignored;fs::remove_all(settings,ignored);
    }
}

// ---- Section 5. The provisional condition ----------------------------------------------------------------------------------------
std::array<render::Matrix3,2> NormalisedMatrices(const std::string& profile_text,const render::OutputRaster& raster){
    const auto p=RigProfileV2::Parse(profile_text).ValidateCalibrationForEvaluationInSides(raster,render::Resampling::bilinear);
    auto norm=[](render::Matrix3 m){const double s=m[8];for(auto& v:m)v/=s;return m;};
    return {norm(p.camera_a.document_to_image),norm(p.camera_b.document_to_image)};
}
bool NearlyEqual(const render::Matrix3& a,const render::Matrix3& b,double relative){
    for(size_t i=0;i<9;++i)if(!(std::abs(a[i]-b[i])<=relative*std::max(1.0,std::max(std::abs(a[i]),std::abs(b[i])))))return false;
    return true;
}
void Provisional(const fs::path&){
    const auto settings=NewFolder("provisional");
    const auto profile=ps::ProfileText(draft,false);
    const auto made=ps::MakeSettings(settings,profile,MountOrientation::normal,ps::TallRaster());
    const auto& n=made.loaded;
    CHECK(n.condition.revision.sequence==1 && PlacementOfCondition(n.condition)==RigPlacement{});
    const auto b_left=PlacedBoth(RigBody::cam_b,0);
    const auto outcome=MakeProvisionalCondition(n,profile,b_left,rc::RasterPlacement::keep,rc::SeamPlacement::keep_previous,kHash);
    CHECK(outcome.condition.has_value() && !outcome.refusal.has_value());
    if(outcome.condition){
        const auto& p=*outcome.condition;
        const auto& c=p.loaded->condition;
        CHECK(c.placement && *c.placement==b_left && PlacementOfCondition(c)==b_left && c.orientation==MountOrientation::normal);
        // Never a revision: N is its parent on disk, and its identity is the hash of its own text.
        CHECK(p.parent_sha256==n.file_sha256 && p.provisional_sha256!=n.file_sha256 && p.loaded->file_sha256==p.provisional_sha256);
        CHECK(p.provisional_sha256==HashOf(FormatFixedCompositeConditionV3(c)+"\n"));
        CHECK(c.base_pose.IsZero() && c.registration.limits.convergence_px==n.condition.registration.limits.convergence_px);
        // The raster and the seam of N are kept when they are asked to be.
        CHECK(c.raster.width_pixels==n.condition.raster.width_pixels && c.raster.height_pixels==n.condition.raster.height_pixels && c.seam.column==n.condition.seam.column);
        // The profile: B on the left, written as 2.1.0 and bound to the record.
        const auto parsed=RigProfileV2::Parse(p.profile_bytes);
        CHECK(parsed.CameraBLeft() && c.source.profile_file_sha256==HashOf(p.profile_bytes) && c.source.profile_fingerprint_sha256==parsed.FingerprintSha256());
        // The profile is written by the compact JSON writer (no space after the colon).
        CHECK(Contains(p.profile_bytes,"\"schemaVersion\":\"2.1.0\"") && Contains(p.profile_bytes,"\"cameraOrder\":\"CAM-B-left-CAM-A-right\""));
        // Each body keeps its own lens and takes the pose of the side it is on: with equal intrinsics the matrix of a side is the one N had there.
        const auto before=NormalisedMatrices(profile,n.condition.raster);
        const auto after=NormalisedMatrices(p.profile_bytes,c.raster);
        CHECK(NearlyEqual(after[0],before[0],1e-9) && NearlyEqual(after[1],before[1],1e-9));
        // Deterministic: the same inputs give the same bytes.
        const auto again=MakeProvisionalCondition(n,profile,b_left,rc::RasterPlacement::keep,rc::SeamPlacement::keep_previous,kHash);
        CHECK(again.condition && again.condition->profile_bytes==p.profile_bytes && again.condition->provisional_sha256==p.provisional_sha256 &&
            FormatFixedCompositeConditionV3(again.condition->loaded->condition)==FormatFixedCompositeConditionV3(c));
        // Swapping twice is no change: the cameras go back to N's sides and N's matrices come back.
        const auto back=MakeProvisionalCondition(*p.loaded,p.profile_bytes,PlacementOfCondition(n.condition),rc::RasterPlacement::keep,rc::SeamPlacement::keep_previous,kHash);
        CHECK(back.condition.has_value());
        if(back.condition){
            const auto& q=back.condition->loaded->condition;
            CHECK(PlacementOfCondition(q)==PlacementOfCondition(n.condition) && !q.placement);
            const auto round=NormalisedMatrices(back.condition->profile_bytes,q.raster);
            CHECK(NearlyEqual(round[0],before[0],1e-9) && NearlyEqual(round[1],before[1],1e-9));
            CHECK(back.condition->parent_sha256==p.loaded->file_sha256);
        }
    }
    // A programming error throws: the placement of N itself, an invalid one, no hash provider.
    REJECT(MakeProvisionalCondition(n,profile,RigPlacement{},rc::RasterPlacement::keep,rc::SeamPlacement::keep_previous,kHash));
    REJECT(MakeProvisionalCondition(n,profile,RigPlacement{PlacedCamera{RigBody::cam_a,QuarterTurns{}},PlacedCamera{RigBody::cam_a,QuarterTurns{}}},
        rc::RasterPlacement::keep,rc::SeamPlacement::keep_previous,kHash));
    REJECT(MakeProvisionalCondition(n,profile,b_left,rc::RasterPlacement::keep,rc::SeamPlacement::keep_previous,FixedCompositeSha256{}));
    // Stage 1 carries no turn: a placement whose count differs from N's is a refusal, not an exception, and says why.
    for(const auto& placement:AllPlacements()){
        if(placement==RigPlacement{} || placement==b_left)continue;
        const auto refused=MakeProvisionalCondition(n,profile,placement,rc::RasterPlacement::keep,rc::SeamPlacement::keep_previous,kHash);
        CHECK(!refused.condition && refused.refusal==ProvisionalRefusal::turn_not_supported);
        CHECK(refused.detail.find('\\')==std::string::npos && refused.detail.find(":/")==std::string::npos);   // no path in the detail
    }
    CHECK(ProvisionalRefusalCode(ProvisionalRefusal::turn_not_supported)=="turn-not-supported" && ProvisionalRefusalCode(ProvisionalRefusal::uncovered)=="uncovered" &&
        ProvisionalRefusalCode(ProvisionalRefusal::invalid)=="invalid");
    std::error_code ignored;fs::remove_all(settings,ignored);

    // A condition turned a half turn: the same body on the other side keeps the count of the side (both are 2), and the provisional is B-left, 2.
    {
        const auto turned_settings=NewFolder("provisional-turned");
        const auto turned_profile=ps::ProfileText(draft,true);
        const auto turned=ps::MakeSettings(turned_settings,turned_profile,MountOrientation::rotated_180,ps::TallRaster());
        const auto swapped=MakeProvisionalCondition(turned.loaded,turned_profile,PlacedBoth(RigBody::cam_b,2),rc::RasterPlacement::keep,rc::SeamPlacement::keep_previous,kHash);
        CHECK(swapped.condition.has_value());
        if(swapped.condition){
            const auto& c=swapped.condition->loaded->condition;
            CHECK(c.placement && *c.placement==PlacedBoth(RigBody::cam_b,2) && c.orientation==MountOrientation::rotated_180);
            CHECK(Contains(FormatFixedCompositeConditionV3(c),"\"mountQuarterTurns\":{\"CAM-A\":2,\"CAM-B\":2}"));
        }
        const auto unturned=MakeProvisionalCondition(turned.loaded,turned_profile,PlacedBoth(RigBody::cam_b,0),rc::RasterPlacement::keep,rc::SeamPlacement::keep_previous,kHash);
        CHECK(!unturned.condition && unturned.refusal==ProvisionalRefusal::turn_not_supported);
        fs::remove_all(turned_settings,ignored);
    }
}

// ---- Section 6. What the calibration writes per body --------------------------------------------------------------------------------
json::JsonValue Tree(const std::string& text){return json::BasicJsonParser<JsonFailure>(text).Parse();}
const json::JsonValue& At(const json::JsonValue& v,const char* key){return v.object.at(key);}
render::Matrix3 MatrixOfProfile(const json::JsonValue& profile,const char* alias){
    const auto& rows=At(At(At(At(profile,"cameras"),alias),"projection"),"documentToImage").array;
    render::Matrix3 m{};
    for(size_t r=0;r<3;++r)for(size_t c=0;c<3;++c)m[r*3+c]=std::stod(rows[r].array[c].string);
    return m;
}
void ProfileTextPerBody(){
    const auto parent=ps::ProfileText(draft,false);
    // Two different matrices, in slots: the reference's first. Each must land under the alias of the body on that side.
    const render::Matrix3 first{10,0,-5660,0,10,100,0,0,1},second{10,0,100,0,10,100,0,0,1};
    rc::MatProvenance provenance;
    provenance.provenance_id="pair-0007";provenance.measured_at_utc="2000-01-01T00:00:00Z";
    provenance.input_sha256={std::string(64,'1'),std::string(64,'2')};
    provenance.fit={rc::ProfileFit{0.25,0.5,10},rc::ProfileFit{0.75,1.5,20}};
    for(const bool b_left:{false,true}){
        const auto placement=b_left?PlacedBoth(RigBody::cam_b,0):RigPlacement{};
        const auto text=rc::MatProfileText(parent,{first,second},provenance,placement);
        const auto profile=Tree(text);
        const char* first_alias=b_left?"CAM-B":"CAM-A";
        const char* second_alias=b_left?"CAM-A":"CAM-B";
        CHECK(MatrixOfProfile(profile,first_alias)==first && MatrixOfProfile(profile,second_alias)==second);
        const auto& calibration=At(profile,"calibration");
        CHECK(At(At(calibration,"inputSha256"),first_alias).string==std::string(64,'1') && At(At(calibration,"inputSha256"),second_alias).string==std::string(64,'2'));
        CHECK(std::stod(At(At(At(calibration,"fitResidualPixels"),first_alias),"rms").string)==0.25 && std::stod(At(At(At(calibration,"fitResidualPixels"),second_alias),"rms").string)==0.75);
        CHECK(At(At(profile,"documentPlane"),"cameraOrder").string==(b_left?"CAM-B-left-CAM-A-right":"CAM-A-left-CAM-B-right"));
        CHECK(At(profile,"schemaVersion").string==(b_left?"2.1.0":"2.0.0"));
        CHECK(RigProfileV2::Parse(text).CameraBLeft()==b_left);
    }
    // The default placement is today's call: the same bytes as without the argument.
    CHECK(rc::MatProfileText(parent,{first,second},provenance)==rc::MatProfileText(parent,{first,second},provenance,RigPlacement{}));
    // The provisional profile's text takes its matrices in alias order and sets the order and the version, nothing else.
    {
        const auto text=rc::ProvisionalProfileText(parent,{second,first},PlacedBoth(RigBody::cam_b,0));
        const auto profile=Tree(text);
        CHECK(MatrixOfProfile(profile,"CAM-A")==second && MatrixOfProfile(profile,"CAM-B")==first);
        CHECK(At(profile,"schemaVersion").string=="2.1.0" && At(At(profile,"documentPlane"),"cameraOrder").string=="CAM-B-left-CAM-A-right");
        CHECK(At(profile,"calibration").object.size()==Tree(parent).object.at("calibration").object.size());
        CHECK(rc::ProvisionalProfileText(parent,{second,first},PlacedBoth(RigBody::cam_b,0))==text);
        // Back to A on the left: the version and the order of today, and the parent's text but for the matrices.
        const auto again=rc::ProvisionalProfileText(parent,{second,first},RigPlacement{});
        const auto again_tree=Tree(again);
        CHECK(At(again_tree,"schemaVersion").string=="2.0.0" && At(At(again_tree,"documentPlane"),"cameraOrder").string=="CAM-A-left-CAM-B-right");
    }
}

// ---- Section 7. What a composite was made with ----------------------------------------------------------------------------------------
void CompositePlacements(){
    // A report is v13 as today unless the layout needs saying.
    CHECK(!NeedsPlacementInReport(std::nullopt));
    CompositePlacement today;
    CHECK(!NeedsPlacementInReport(today));
    CompositePlacement turned_today;turned_today.placement=PlacedBoth(RigBody::cam_a,2);
    CHECK(!NeedsPlacementInReport(turned_today));
    CompositePlacement swapped;swapped.placement=PlacedBoth(RigBody::cam_b,0);
    CHECK(NeedsPlacementInReport(swapped));
    CompositePlacement provisional;provisional.provisional=true;provisional.parent_condition_sha256=std::string(64,'e');
    CHECK(NeedsPlacementInReport(provisional));
    CompositePlacement unreadable;unreadable.layout_record_unreadable=true;
    CHECK(NeedsPlacementInReport(unreadable));
    // The path of one pair runs for the condition's own placement and only for the placements that the older formats say.
    for(const auto& in_force:AllPlacements())for(const auto& of_condition:AllPlacements()){
        const bool expected=in_force==of_condition && IsMountOrientationPlacement(in_force);
        CHECK(OnePairRecalibrationAllowed(in_force,of_condition)==expected);
        CHECK(IsCalibratedPlacement(in_force,of_condition)==(in_force==of_condition));
    }
    CHECK(kPlacementChangedCode=="placement-changed");
}
}

int main(int argc,char* argv[]){
    try{
        if(argc!=2)throw std::invalid_argument("expected the shared rig profile v2 fixture folder");
        const fs::path fixtures=argv[1];
        draft=ReadAll(fixtures/"calibrated-draft.json");blank=ReadAll(fixtures/"template.json");
        if(draft.empty() || blank.empty())throw std::runtime_error("fixture profiles are missing");
        Algebra();Json();Profiles(fixtures);Conditions();Provisional(fixtures);ProfileTextPerBody();CompositePlacements();
    }catch(const std::exception& e){++failures;std::cerr<<"unexpected exception: "<<e.what()<<'\n';}
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures?1:0;
}
