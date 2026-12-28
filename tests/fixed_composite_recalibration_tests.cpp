// Recalibration of camera B from one pair (#434, docs/design/recalibration-from-pair.md): the revision kind `recalibrated` of the condition v3
// (format, strict reader, the chain on disk, what the old readers do with a kind they do not know), the pose baked into a new draft rig
// profile, the raster and the seam of the new revision, the creation check, and the whole path on rendered synthetic pairs.
// Camera free; files go to a temporary folder only. Argument 1 is the shared rig profile v2 fixture folder.
// Every range, line, limit and tolerance below is a value of this test; the product code has no default for any of them. The rig is
// synthetic (two cameras side by side, 10 pixels per mm) and the paper is a generated texture: nothing here is a measurement.
//
// The cases that render pairs can be narrowed while working on them: A0_RECAL_CASES holds a comma-separated list of case names, and
// A0_RECAL_SECTIONS the sections that run (the names are in main; all of them when it is empty or absent).
#include "a0/common/protocol_json.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v2.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/fixed_composite_creation.hpp"
#include "a0/m2/experimental/fixed_composite_maps.hpp"
#include "a0/m2/experimental/fixed_composite_recalibration.hpp"
#include "a0/m2/experimental/fixed_composite_selection.hpp"
#include "a0/m2/rig_profile_v2.hpp"
#include "a0/phase0/experimental/fixed_composite_cli_v3.hpp"
#include "a0/phase0/experimental/fixed_composite_preview.hpp"
#include "a0/phase0/experimental/fixed_composite_tool_v3.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "registration_fixtures.hpp"
#include "synthetic_live_view_maps.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <numbers>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

using namespace a0::m2::experimental;
namespace rc=a0::m2::experimental::recalibration;
namespace mat=a0::m2::experimental::recalibration::mat;
namespace cr=a0::m2::experimental::content_registration;
namespace render=a0::m2::render;
namespace ps=a0::phase0::experimental::pair_synthetic;
namespace px=a0::phase0::experimental;
namespace fx=a0::tests::registration_fixtures;
namespace fs=std::filesystem;
namespace json=a0::common::protocol_json;
using namespace std::chrono_literals;
using a0::m2::RigProfileV2;

namespace {
int checks=0,failures=0;
void Check(bool value,const char* what){++checks;if(!value){++failures;std::cerr<<"FAILED: "<<what<<'\n';}}
#define CHECK(expr) Check((expr),#expr)
template<class Call> bool Throws(Call call){
    try{call();}catch(const std::invalid_argument&){return true;}catch(const std::runtime_error&){return true;}
    return false;
}
#define REJECT(expr) Check(Throws([&]{(void)(expr);}),"rejects: " #expr)
void CheckNear(double value,double expected,double tolerance,const std::string& what){
    ++checks;
    if(!(std::abs(value-expected)<=tolerance)){++failures;std::cerr<<"FAILED: "<<what<<": "<<value<<" expected "<<expected<<" +/- "<<tolerance<<'\n';}
}

const auto kNow=std::chrono::system_clock::time_point{std::chrono::sys_days{std::chrono::year{2000}/1/1}+12h};
const FixedCompositeSha256 kHash=ps::Hash();
std::string HashOf(const std::string& text){return kHash(std::vector<unsigned char>(text.begin(),text.end()));}
std::string ReadAll(const fs::path& path){std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
void WriteAll(const fs::path& path,const std::string& text){std::ofstream out(path,std::ios::binary|std::ios::trunc);out<<text;}
std::string Replace(std::string text,const std::string& from,const std::string& to){
    const auto at=text.find(from);
    if(at==std::string::npos){Check(false,("test token absent: "+from).c_str());return text;}
    text.replace(at,from.size(),to);return text;
}
bool Contains(const std::string& text,const std::string& part){return text.find(part)!=std::string::npos;}
std::set<std::string> Listing(const fs::path& folder){
    std::set<std::string> names;
    if(fs::exists(folder))for(const auto& e:fs::directory_iterator(folder))names.insert(e.path().filename().string());
    return names;
}
fs::path TempParent(){
    char* value=nullptr;size_t length=0;
    if(_dupenv_s(&value,&length,"A0_TEST_TMPDIR")==0 && value!=nullptr){
        const std::string text(value);std::free(value);
        if(!text.empty())return fs::path(text);
    }
    return fs::temp_directory_path();
}
fs::path NewFolder(const std::string& name){
    const auto root=TempParent()/("a0-recal-"+name+"-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);return root;
}
bool SameBits(double a,double b){return std::memcmp(&a,&b,sizeof a)==0;}
std::string fixture;   // the calibrated draft of the shared rig profile fixtures

// ---- Section 1. The revision kind ------------------------------------------------------------------------------------------
void Kinds(){
    CHECK(FixedCompositeRevisionKindText(FixedCompositeRevisionKind::recalibrated)=="recalibrated");
    CHECK(ParseFixedCompositeRevisionKind("recalibrated")==FixedCompositeRevisionKind::recalibrated);
    for(const auto k:{FixedCompositeRevisionKind::created,FixedCompositeRevisionKind::migrated_from_v2,FixedCompositeRevisionKind::saved_estimate,
        FixedCompositeRevisionKind::manual_adjustment,FixedCompositeRevisionKind::rollback,FixedCompositeRevisionKind::values,FixedCompositeRevisionKind::recalibrated})
        CHECK(ParseFixedCompositeRevisionKind(FixedCompositeRevisionKindText(k))==k);
    // The kinds before it mean what they meant.
    CHECK(FixedCompositeRevisionKindText(FixedCompositeRevisionKind::created)=="created" && FixedCompositeRevisionKindText(FixedCompositeRevisionKind::saved_estimate)=="saved-estimate");
    CHECK(!ParseFixedCompositeRevisionKind("Recalibrated") && !ParseFixedCompositeRevisionKind("recalibrated-x") && !ParseFixedCompositeRevisionKind("re-calibrated"));
}

// A recalibrated revision through the shared fixture builder: the text the builder makes is the text the writer writes, byte for byte.
fx::ConditionV3Options RecalibratedOptions(){
    fx::ConditionV3Options o;
    o.sequence=2;o.parent_sha256=fx::Hex64('d');o.change.kind="recalibrated";o.change.report_sha256=fx::Hex64('e');o.change.pair_id="pair-0007";
    return o;
}
void FormatAndReader(){
    const auto o=RecalibratedOptions();
    const auto text=fx::ConditionV3Text(o);
    const auto c=ParseFixedCompositeConditionV3(text);
    CHECK(c.revision.sequence==2 && c.revision.change.kind==FixedCompositeRevisionKind::recalibrated);
    CHECK(c.revision.change.report_sha256==fx::Hex64('e') && c.revision.change.pair_id=="pair-0007");
    CHECK(!c.revision.change.v2_sha256 && !c.revision.change.entered && !c.revision.change.restored_sha256 && !c.revision.change.maximum_seam_displacement_px);
    CHECK(c.base_pose.IsZero());
    CHECK(FormatFixedCompositeConditionV3(c)==text);                                   // the builder's text is the writer's text
    CHECK(text.find("\"change\":{\"kind\":\"recalibrated\",\"reportSha256\":\""+fx::Hex64('e')+"\",\"pairId\":\"pair-0007\"}")!=std::string::npos);   // the order of the members
    // Rejections.
    {auto bad=o;bad.sequence=1;bad.parent_sha256=std::nullopt;REJECT(ParseFixedCompositeConditionV3(fx::ConditionV3Text(bad)));}   // revision 1 is created or migrated-from-v2
    {auto bad=o;bad.base_pose.tx_mm=1;REJECT(ParseFixedCompositeConditionV3(fx::ConditionV3Text(bad)));}                              // the pose is in the profile
    {auto bad=o;bad.base_pose.rz_deg=0.001;REJECT(ParseFixedCompositeConditionV3(fx::ConditionV3Text(bad)));}
    {auto bad=o;bad.change.report_sha256="abc";REJECT(ParseFixedCompositeConditionV3(fx::ConditionV3Text(bad)));}
    {auto bad=o;bad.change.pair_id="not a pair";REJECT(ParseFixedCompositeConditionV3(fx::ConditionV3Text(bad)));}
    REJECT(ParseFixedCompositeConditionV3(Replace(text,",\"pairId\":\"pair-0007\"","")));                                     // a member missing
    REJECT(ParseFixedCompositeConditionV3(Replace(text,"\"pairId\":\"pair-0007\"}","\"pairId\":\"pair-0007\",\"v2Sha256\":\""+fx::Hex64('1')+"\"}")));   // a member of another kind
    REJECT(ParseFixedCompositeConditionV3(Replace(text,"\"reportSha256\":","\"reportSha257\":")));
    REJECT(ParseFixedCompositeConditionV3(Replace(text,"\"kind\":\"recalibrated\"","\"kind\":\"recalibrated-x\"")));          // a kind that no reader knows
    // The writer refuses what the reader refuses.
    {auto bad=c;bad.base_pose.tx_mm=1;REJECT(FormatFixedCompositeConditionV3(bad));}
    {auto bad=c;bad.revision.sequence=1;bad.revision.parent_sha256=std::nullopt;REJECT(FormatFixedCompositeConditionV3(bad));}
    {auto bad=c;bad.revision.change.pair_id=std::nullopt;REJECT(FormatFixedCompositeConditionV3(bad));}
    {auto bad=c;bad.revision.change.v2_sha256=fx::Hex64('1');REJECT(FormatFixedCompositeConditionV3(bad));}
    // A first revision is still created or migrated-from-v2 only, and the kinds' members are unchanged.
    {auto bad=fx::ConditionV3Options{};bad.change.kind="recalibrated";REJECT(ParseFixedCompositeConditionV3(fx::ConditionV3Text(bad)));}
    {auto saved=o;saved.change.kind="saved-estimate";CHECK(ParseFixedCompositeConditionV3(fx::ConditionV3Text(saved)).revision.change.kind==FixedCompositeRevisionKind::saved_estimate);}
}

// ---- A settings folder with a chain whose second revision recalibrates ---------------------------------------------------------
std::string Draft(){return fixture;}
// 18 mm x 8 mm of the sheet at 254 DPI (0.1 mm per pixel), inside the 39 mm overlap of the fixture cameras: 180 x 80 pixels.
render::OutputRaster SmallRaster(){return render::OutputRaster{render::DocumentRegionUm{580000,100000,598000,108000},254,180,80};}
std::uint32_t SeamOf(const std::string& profile){
    return FixedCompositeProvisionalSeamColumn(RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(SmallRaster(),render::Resampling::bilinear));
}
FixedCompositeV3Request ChainRequest(const std::string& profile){
    FixedCompositeV3Request r;
    r.profile_bytes=profile;r.profile_file=FixedCompositeProfileFileName(HashOf(profile));r.policy_sha256=std::string(64,'d');
    r.sequence=1;r.change.kind=FixedCompositeRevisionKind::created;
    r.raster=SmallRaster();r.seam_column=SeamOf(profile);r.seam_origin=FixedSeamOrigin::band_center_provisional;
    r.registration.envelope.position_mm=5;r.registration.envelope.rotation_deg=1.5;r.registration.envelope.tilt_deg=2.5;r.registration.envelope.height_percent=3;
    r.registration.limits.brown_lowe_alpha=8;r.registration.limits.brown_lowe_beta=0.3;r.registration.limits.minimum_unique_blocks=3;
    r.registration.limits.maximum_prediction_sigma_px=0.5;r.registration.limits.maximum_residual_rms_px=0.75;r.registration.limits.maximum_residual_p95_px=1.5;
    r.registration.limits.maximum_bin_bias_px=0.4;r.registration.limits.convergence_px=0.05;r.registration.limits.start_agreement_px=0.25;
    r.registration.geometry={2,72,96};
    r.registration.surface_envelope=SurfaceEnvelope{10,4};r.registration.apply_beyond_envelope=true;
    r.registration.parallax=FixedCompositeConditionV3::Registration::Parallax{1.0};
    r.seam_gate={1.0,8.0};
    return r;
}
const FixedCompositeCreationCheckV3 kAccept=[](const FixedCompositeConditionV3&,const FixedCompositeProfileBinding&){};

rc::Provenance SampleProvenance(const std::string& name){
    return rc::Provenance{"pair-reanchor-"+name,"2000-01-01T00:00:00Z",std::string(64,'b'),rc::ProfileFit{0.25,0.75,40}};
}

struct Chain {
    fs::path settings,revisions;
    std::string profile_one,profile_two;
    std::vector<std::string> texts;
    std::vector<FixedCompositeConditionV3> records;
};
FixedCompositeConditionV3 AppendRecord(Chain& chain,FixedCompositeV3Request request){
    request.sequence=static_cast<std::uint32_t>(chain.texts.size()+1);
    request.parent_sha256=chain.texts.empty()?std::nullopt:std::optional<std::string>(HashOf(chain.texts.back()));
    const auto c=MakeFixedCompositeConditionV3(request,kNow,kHash,kAccept);
    CopyFixedCompositeProfile(chain.settings,request.profile_bytes,kHash);
    WriteFixedCompositeConditionV3(chain.revisions,c);
    chain.texts.push_back(ReadAll(chain.revisions/FixedCompositeRevisionFileName(c.revision.sequence)));
    chain.records.push_back(c);
    return c;
}
// r1 created with the draft, r2 recalibrated with the re-anchored draft (a changed profile, the same raster and seam), r3 values.
Chain MakeRecalibratedChain(const std::string& name,bool with_values){
    Chain chain;
    chain.settings=NewFolder(name);chain.revisions=chain.settings/std::string(kFixedCompositeRevisionFolderName);
    fs::create_directories(chain.revisions);
    chain.profile_one=Draft();
    chain.profile_two=rc::ReanchoredProfileText(chain.profile_one,cr::PoseParameters{0,0,0.2,0.5,0,0},SampleProvenance("chain"));
    AppendRecord(chain,ChainRequest(chain.profile_one));
    auto second=ChainRequest(chain.profile_two);
    second.change.kind=FixedCompositeRevisionKind::recalibrated;second.change.report_sha256=std::string(64,'e');second.change.pair_id="pair-0007";
    AppendRecord(chain,second);
    if(with_values){
        auto third=ChainRequest(chain.profile_two);
        third.change.kind=FixedCompositeRevisionKind::values;third.policy_sha256=std::string(64,'f');third.registration.envelope.position_mm=6;
        AppendRecord(chain,third);
    }
    return chain;
}

void ChainOnDisk(){
    auto chain=MakeRecalibratedChain("chain",true);
    const auto& one=chain.records[0];const auto& two=chain.records[1];const auto& three=chain.records[2];
    CHECK(one.source.profile_file!=two.source.profile_file && one.source.profile_file_sha256!=two.source.profile_file_sha256 &&
        one.source.profile_fingerprint_sha256!=two.source.profile_fingerprint_sha256);
    // The chain is read through; the revision in force is the last, with its own profile (values carries the profile of the recalibration on).
    const auto active=LoadActiveFixedCompositeRevisionV3(chain.revisions,kHash);
    CHECK(active && active->condition.revision.sequence==3 && active->condition.revision.change.kind==FixedCompositeRevisionKind::values);
    CHECK(active && active->condition.source.profile_file==two.source.profile_file && active->profile.profile_file_sha256==two.source.profile_file_sha256);
    CHECK(three.raster.width_pixels==two.raster.width_pixels && three.seam.column==two.seam.column);
    // The recalibrated revision itself is read with the new profile, the first with the old: neither file was touched.
    const auto second=LoadFixedCompositeConditionV3(chain.revisions/"r000002.json",kHash);
    CHECK(second.condition.revision.change.kind==FixedCompositeRevisionKind::recalibrated && second.profile.profile_file_sha256==two.source.profile_file_sha256);
    const auto first=LoadFixedCompositeConditionV3(chain.revisions/"r000001.json",kHash);
    CHECK(first.profile.profile_file_sha256==one.source.profile_file_sha256 && ReadAll(chain.revisions/"r000001.json")==chain.texts[0]);
    // Both profiles stay beside the revisions; the old one is not replaced or removed.
    CHECK(fs::exists(chain.settings/one.source.profile_file) && fs::exists(chain.settings/two.source.profile_file));
    // The version-aware entrance reads the chain too.
    const auto selection=SelectFixedComposite(chain.settings/"wpd-fixed-composite-condition.json",kHash);
    CHECK(selection.IsV3());

    // A rollback cannot cross the profile: the tool refuses to restore revision 1 (the profile of r1 is not the one in force).
    {
        auto folder=MakeRecalibratedChain("rollback",false);
        const auto before=Listing(folder.revisions);
        px::FixedConditionV3Request request;
        request.settings_folder=folder.settings;request.kind=FixedCompositeRevisionKind::rollback;request.restore_sequence=1;
        const auto r=px::MakeFixedCompositeConditionV3File(request,kHash,kNow);
        CHECK(!r.made && Contains(r.message,"別の rig"));
        CHECK(Listing(folder.revisions)==before);
        // The tool does not make the recalibrated kind, and writes nothing for it.
        px::FixedConditionV3Request own;
        own.settings_folder=folder.settings;own.kind=FixedCompositeRevisionKind::recalibrated;
        const auto made=px::MakeFixedCompositeConditionV3File(own,kHash,kNow);
        CHECK(!made.made && Contains(made.message,"recalibrated") && Listing(folder.revisions)==before);
        const auto parsed=px::ParseFixedConditionV3Arguments({L"recalibrated",L"--settings-folder",folder.settings.wstring()});
        CHECK(!parsed.request && Contains(parsed.error,"recalibrated"));
        // Restoring a revision of the same profile still works: r3 values restored from r2 would be a rollback within the profile; here the
        // chain has r1 and r2 only, so restoring r2 is refused as "not earlier than the one in force"; the point is the message above.
        std::error_code ignored;fs::remove_all(folder.settings,ignored);
    }
    // Rollback within one profile: r3 (values) to r2 (recalibrated) is allowed and carries r2's content, profile and raster.
    {
        auto folder=MakeRecalibratedChain("rollback-within",true);
        px::FixedConditionV3Request request;
        request.settings_folder=folder.settings;request.kind=FixedCompositeRevisionKind::rollback;request.restore_sequence=2;
        request.layer_two=LayerTwoStrainDesignV3{64.0,0.5};
        const auto r=px::MakeFixedCompositeConditionV3File(request,kHash,kNow);
        CHECK(r.made);
        const auto active_after=LoadActiveFixedCompositeRevisionV3(folder.revisions,kHash);
        CHECK(active_after && active_after->condition.revision.sequence==4 && active_after->condition.revision.change.kind==FixedCompositeRevisionKind::rollback &&
            active_after->condition.source.profile_file==folder.records[1].source.profile_file && active_after->condition.registration.envelope.position_mm==5);
        std::error_code ignored;fs::remove_all(folder.settings,ignored);
    }

    // What a reader that does not know the kind does: the whole chain is refused, never the revision before it. (The old reader is
    // stood for by a kind that this reader does not know either.)
    {
        auto unknown=MakeRecalibratedChain("unknown",false);
        const auto path=unknown.revisions/"r000002.json";
        WriteAll(path,Replace(ReadAll(path),"\"kind\":\"recalibrated\"","\"kind\":\"recalibrated-x\""));
        REJECT(LoadActiveFixedCompositeRevisionV3(unknown.revisions,kHash));
        REJECT(LoadFixedCompositeConditionV3(path,kHash));
        const auto picked=SelectFixedComposite(unknown.settings/"wpd-fixed-composite-condition.json",kHash);
        CHECK(!picked.loaded && picked.reason==FixedCompositeSkip::condition_invalid);   // no condition: no composite, the originals stay
        CHECK(!picked.IsV3());
        // The revision before it is still a good one on its own: the refusal is of the chain, and nothing fell back to it.
        CHECK(LoadFixedCompositeConditionV3(unknown.revisions/"r000001.json",kHash).condition.revision.sequence==1);
        std::error_code ignored;fs::remove_all(unknown.settings,ignored);
    }
    // A chain whose recalibrated revision is the only thing wrong with the profile: the file named by the revision is missing.
    {
        auto missing=MakeRecalibratedChain("missing",false);
        fs::remove(missing.settings/missing.records[1].source.profile_file);
        const auto picked=SelectFixedComposite(missing.settings/"wpd-fixed-composite-condition.json",kHash);
        CHECK(!picked.loaded && picked.reason==FixedCompositeSkip::profile_absent);
        std::error_code ignored;fs::remove_all(missing.settings,ignored);
    }
    std::error_code ignored;fs::remove_all(chain.settings,ignored);
}

// ---- Section 2. The profile with B's pose baked in -----------------------------------------------------------------------
// The side-by-side rig without a lens: A is 10 px/mm over X from -10 to 726 mm, B 10 px/mm over X from 566 to 1302 mm.
std::string RigText(bool turned){
    using ps::detail::WithMatrix;
    if(turned)return WithMatrix(WithMatrix(fixture,0,{-10,0,7359-100.0,0,-10,4911-100.0}),1,{-10,0,7359+5660.0,0,-10,4911-100.0});
    return WithMatrix(WithMatrix(fixture,0,{10,0,100,0,10,100}),1,{10,0,-5660,0,10,100});
}
// The same rig with B moved `left_mm` to the left on the drawing, so that its right side lies on the sheet (at 1302 - left_mm).
std::string RigTextMovedLeft(bool turned,double left_mm){
    using ps::detail::WithMatrix;
    if(turned)return WithMatrix(WithMatrix(fixture,0,{-10,0,7359-100.0,0,-10,4911-100.0}),1,{-10,0,7359+5660.0-10*left_mm,0,-10,4911-100.0});
    return WithMatrix(WithMatrix(fixture,0,{10,0,100,0,10,100}),1,{10,0,-5660+10*left_mm,0,10,100});
}
render::Matrix3 MatrixOf(const render::CameraProjection& c){return c.document_to_image;}
render::Point Project(const render::Matrix3& h,render::Point x){render::Point p{};if(!render::TryTransform(h,x,p))throw std::runtime_error("projection failed");return p;}

// The pose of B for a camera moved by `shift_mm` along the sheet's x (the plane appears shifted the other way), found on the model.
cr::PoseParameters PoseForShift(const render::CameraProjection& camera_b,double shift_mm,bool turned){
    const cr::PoseModel model(camera_b);
    const render::Point x0{934,236};
    const auto target=Project(MatrixOf(camera_b),{x0.x-shift_mm,x0.y});
    const auto at=[&](double tx){return Project(model.CameraHomography(cr::PoseParameters{0,0,0,tx,0,0}),x0).x-target.x;};
    double a=0,b=turned?-1:1;
    for(int i=0;i<6;++i){
        const double fa=at(a),fb=at(b);
        if(fa==fb)break;
        const double c=b-fb*(b-a)/(fb-fa);a=b;b=c;
    }
    return cr::PoseParameters{0,0,0,b,0,0};
}

const json::JsonValue& At(const json::JsonValue& v,const char* key){return v.object.at(key);}
struct JsonFailure {[[noreturn]] static void Fail(std::string_view code,std::string_view){throw std::invalid_argument("test json "+std::string(code));}};
json::JsonValue Tree(const std::string& text){return json::BasicJsonParser<JsonFailure>(text).Parse();}
std::string Dump(const json::JsonValue& v){return json::SerializeJsonWith<JsonFailure>(v);}

void ProfileBake(){
    // A parent with values in the places the new profile must copy or clear.
    std::string parent=RigText(false);
    parent=Replace(parent,"\"profileId\": \"synthetic-fingerprint-draft\"","\"profileId\": \"parent-profile\"");
    const auto parent_tree=Tree(parent);
    const render::OutputRaster raster=ps::Raster(560000,100000,740000,260000,254);
    const auto parent_parameters=RigProfileV2::Parse(parent).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
    const cr::PoseParameters pose=PoseForShift(parent_parameters.camera_b,30.0,false);
    const auto provenance=SampleProvenance("bake");
    const auto text=rc::ReanchoredProfileText(parent,pose,provenance);
    const auto parsed=RigProfileV2::Parse(text);
    CHECK(parsed.IsCalibrated() && !parsed.IsApproved() && !parsed.ProfileId());                  // a draft with no profileId
    CHECK(parsed.FingerprintSha256()!=RigProfileV2::Parse(parent).FingerprintSha256());
    const auto child=parsed.ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);

    // A is the parent's, bit for bit; B's lens is the parent's; B's matrix is the pose's homography.
    const auto same_camera=[](const render::CameraProjection& a,const render::CameraProjection& b){
        bool same=SameBits(a.intrinsics.fx_pixels,b.intrinsics.fx_pixels) && SameBits(a.intrinsics.fy_pixels,b.intrinsics.fy_pixels) &&
            SameBits(a.intrinsics.cx_pixels,b.intrinsics.cx_pixels) && SameBits(a.intrinsics.cy_pixels,b.intrinsics.cy_pixels) &&
            SameBits(a.distortion.k1,b.distortion.k1) && SameBits(a.distortion.k2,b.distortion.k2) && SameBits(a.distortion.k3,b.distortion.k3) &&
            SameBits(a.distortion.p1,b.distortion.p1) && SameBits(a.distortion.p2,b.distortion.p2);
        for(int i=0;i<9;++i)same=same && SameBits(a.document_to_image[static_cast<std::size_t>(i)],b.document_to_image[static_cast<std::size_t>(i)]);
        return same;
    };
    CHECK(same_camera(child.camera_a,parent_parameters.camera_a));
    CHECK(child.layout==parent_parameters.layout);
    const cr::PoseModel model(parent_parameters.camera_b);
    const auto expected=model.CameraHomography(pose);
    double worst=0;
    for(int i=0;i<9;++i)worst=std::max(worst,std::abs(child.camera_b.document_to_image[static_cast<std::size_t>(i)]-expected[static_cast<std::size_t>(i)])/std::max(1.0,std::abs(expected[static_cast<std::size_t>(i)])));
    CHECK(worst<=1e-9 && child.camera_b.document_to_image[8]==1);
    const render::CameraProjection same_lens_b(parent_parameters.camera_b.intrinsics,parent_parameters.camera_b.distortion,child.camera_b.document_to_image);
    CHECK(same_camera(child.camera_b,same_lens_b));
    // The matrix is that of B moved by 30 mm along the baseline: a point of the sheet is seen 300 px to the left of where it was.
    CheckNear(Project(child.camera_b.document_to_image,{700,200}).x,Project(parent_parameters.camera_b.document_to_image,{700-30,200}).x,0.05,"the baked matrix is B moved along the baseline");
    CHECK(Project(child.camera_b.document_to_image,{700,200}).x<Project(parent_parameters.camera_b.document_to_image,{700,200}).x-200);

    // The calibration block: the parent's where B did not change, the pair's where it did, null where it was measured by hand.
    const auto tree=Tree(text);
    const auto& cal=At(tree,"calibration");const auto& old=At(parent_tree,"calibration");
    CHECK(At(cal,"method").string=="chart-fiducial-planar" && At(cal,"chartId").string==At(old,"chartId").string);
    CHECK(At(At(cal,"tool"),"toolId").string==std::string(rc::kToolId) && At(At(cal,"tool"),"version").string==std::string(rc::kToolVersion));
    CHECK(At(cal,"provenanceId").string==provenance.provenance_id && At(cal,"measuredAt").string==provenance.measured_at_utc);
    CHECK(At(At(cal,"inputSha256"),"CAM-A").string==At(At(old,"inputSha256"),"CAM-A").string && At(At(cal,"inputSha256"),"CAM-B").string==provenance.input_sha256_camera_b);
    const auto& fit=At(cal,"fitResidualPixels");const auto& old_fit=At(old,"fitResidualPixels");
    CHECK(Dump(At(fit,"CAM-A"))==Dump(At(old_fit,"CAM-A")));
    CHECK(At(At(fit,"CAM-B"),"rms").string==fx::detail::Num(0.25) && At(At(fit,"CAM-B"),"max").string==fx::detail::Num(0.75));
    const auto& rig=At(cal,"rigMeasurements");const auto& old_rig=At(old,"rigMeasurements");
    CHECK(At(rig,"baselineMm").kind==json::JsonKind::null_value && At(rig,"overlapMm").kind==json::JsonKind::null_value);
    CHECK(At(At(rig,"cameraToDocumentMm"),"CAM-B").kind==json::JsonKind::null_value);
    CHECK(Dump(At(At(rig,"cameraToDocumentMm"),"CAM-A"))==Dump(At(At(old_rig,"cameraToDocumentMm"),"CAM-A")) && Dump(At(rig,"lensFocalLengthMm"))==Dump(At(old_rig,"lensFocalLengthMm")));
    CHECK(At(tree,"status").string=="draft" && At(tree,"profileId").kind==json::JsonKind::null_value);                      // the parent's id is not carried
    CHECK(Dump(At(tree,"documentPlane"))==Dump(At(parent_tree,"documentPlane")) && Dump(At(tree,"conventions"))==Dump(At(parent_tree,"conventions")));

    // A parent with values in the hand-measured places: they are the parent's and are cleared for B only.
    {
        auto measured=Replace(parent,"\"baselineMm\": null","\"baselineMm\": 576.5");
        measured=Replace(measured,"\"overlapMm\": null","\"overlapMm\": 160.25");
        const auto t=Tree(rc::ReanchoredProfileText(measured,pose,provenance));
        CHECK(At(At(At(t,"calibration"),"rigMeasurements"),"baselineMm").kind==json::JsonKind::null_value && At(At(At(t,"calibration"),"rigMeasurements"),"overlapMm").kind==json::JsonKind::null_value);
    }
    // Re-anchoring twice composes through the profile: the second child of the first child is a pose of the first child.
    {
        const auto grand=rc::ReanchoredProfileText(text,cr::PoseParameters{0,0,0,5,0,0},SampleProvenance("again"));
        const auto g=RigProfileV2::Parse(grand).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
        const auto expected_grand=cr::PoseModel(child.camera_b).CameraHomography(cr::PoseParameters{0,0,0,5,0,0});
        double w=0;
        for(int i=0;i<9;++i)w=std::max(w,std::abs(g.camera_b.document_to_image[static_cast<std::size_t>(i)]-expected_grand[static_cast<std::size_t>(i)])/std::max(1.0,std::abs(expected_grand[static_cast<std::size_t>(i)])));
        CHECK(w<=1e-9 && Dump(At(At(Tree(grand),"calibration"),"tool"))==Dump(At(cal,"tool")));
    }
    // Refusals.
    REJECT(rc::ReanchoredProfileText(Replace(parent,"\"status\": \"draft\"","\"status\": \"approved\""),pose,provenance));
    REJECT(rc::ReanchoredProfileText(parent,cr::PoseParameters{0,0,std::nan(""),0,0,0},provenance));
    {auto bad=provenance;bad.provenance_id="bad id";REJECT(rc::ReanchoredProfileText(parent,pose,bad));}
    {auto bad=provenance;bad.input_sha256_camera_b="abc";REJECT(rc::ReanchoredProfileText(parent,pose,bad));}
    {auto bad=provenance;bad.fit.rms_px=-1;REJECT(rc::ReanchoredProfileText(parent,pose,bad));}
    REJECT(rc::ReanchoredProfileText("{}",pose,provenance));
    REJECT(rc::ReanchoredProfileText(Replace(parent,"\"calibration\": {","\"calibration\": null, \"ignored\": {"),pose,provenance));
}

// The fit of the new mapping in camera B's pixels: one output pixel is two camera pixels at 127 DPI on this rig (10 px/mm, 0.2 mm per pixel).
void FitUnits(){
    const render::OutputRaster raster=ps::Raster(560000,100000,740000,260000,127);
    const auto parameters=RigProfileV2::Parse(RigText(false)).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
    cr::RegistrationResult estimate;
    const auto observation=[](double x,double y,bool one,double residual,double weight){
        cr::ObservationReport o;o.x=x;o.y=y;o.one_directional=one;o.normal={one?1.0:0.0,one?0.0:0.0};o.residual_px=residual;o.weight=weight;return o;
    };
    estimate.diagnostics.observations={observation(300,200,false,1.0,1),observation(310,210,true,0.5,1),observation(320,220,false,9.0,0),observation(330,230,false,2.0,0.5)};
    const auto fit=rc::FitInCameraPixels(estimate,raster,parameters.camera_b);
    // Counted: the points with weight above 0. Scale 2 camera px per output px, whichever way the residual points.
    CHECK(fit.points==3);
    CheckNear(fit.max_px,4.0,1e-6,"the largest residual is 2 output px = 4 camera px");
    CheckNear(fit.rms_px,std::sqrt((2.0*2.0+1.0*1.0+4.0*4.0)/3.0),1e-6,"the rms is in camera pixels");
    CHECK(rc::FitInCameraPixels(cr::RegistrationResult{},raster,parameters.camera_b).points==0);
}

// ---- Section 3. The raster, the seam and the candidate, from a pose (no images) ----------------------------------------------
struct Active {
    fs::path settings;
    FixedCompositeConditionV3 condition;
    std::string sha256,profile;
};
// The revision r000001 of a settings folder for the rig, with this test's ranges (the values `edit` leaves are SampleCondition's).
Active MakeActive(const std::string& name,const std::string& profile,MountOrientation orientation,const render::OutputRaster& raster,
    const std::function<void(FixedCompositeConditionV3&)>& edit={}){
    Active a;
    a.settings=NewFolder(name);a.profile=profile;
    auto c=ps::SampleCondition(a.settings,profile,orientation,raster);
    if(edit)edit(c);
    ValidateFixedCompositeConditionV3(c);
    const auto revisions=a.settings/std::string(kFixedCompositeRevisionFolderName);
    fs::create_directories(revisions);
    WriteFixedCompositeConditionV3(revisions,c);
    const auto loaded=LoadActiveFixedCompositeRevisionV3(revisions,kHash);
    if(!loaded)throw std::runtime_error("the written revision did not come back");
    a.condition=loaded->condition;a.sha256=loaded->file_sha256;
    return a;
}
rc::Inputs MakeInputs(const Active& a,const render::BgrImage* image_a,const render::BgrImage* image_b){
    rc::Inputs in;
    in.camera_a=image_a;in.camera_b=image_b;in.active=a.condition;in.active_sha256=a.sha256;in.profile_bytes=a.profile;
    in.layer_two=LayerTwoStrainDesignV3{192.0,0.1};   // this test's design constants of layer 2's strain bound
    in.pair_id="pair-0042";in.original_a_sha256=std::string(64,'1');in.original_b_sha256=std::string(64,'2');in.measured_at_utc="2000-01-01T00:00:00Z";
    in.hash=kHash;in.design=cr::kRegistrationDesignDraft;in.thread_count=4;in.now=kNow;
    return in;
}

// This test's ranges: B may move 5 mm, turn 1 degree, tilt 0.5 degree, change height by 2 percent; the paper may be 10 mm up.
void TestRanges(FixedCompositeConditionV3& c){
    c.registration.envelope={5,1,0.5,2};
    c.registration.surface_envelope=SurfaceEnvelope{10,2};
    c.registration.limits.convergence_px=0.05;
    c.registration.limits.minimum_unique_blocks=2;
}

void GeometryFromPose(){
    const auto profile=RigText(false);
    const render::OutputRaster raster=ps::Raster(560000,100000,740000,260000,254);   // 180 mm x 160 mm, 1800 x 1600 px
    const auto parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
    auto active=MakeActive("geometry",profile,MountOrientation::normal,raster,TestRanges);
    const auto parent=BindFixedCompositeProfileV3(active.condition,profile,kHash);
    const rc::ProfileFit fit{0.1,0.3,50};
    const std::string record="{\"schema\":\"test-record\"}";

    // The raster follows B's cover: the right edge moves by the shift, in whole pixels; the other edges and the DPI stay.
    for(const double shift:{5.0,30.0,60.0,-30.0}){
        const auto pose=PoseForShift(parameters.camera_b,shift,false);
        const auto grown=rc::ProposeRaster(active.condition,parent,pose,rc::RasterPlacement::follow_camera_b,rc::SeamPlacement::band_center);
        CHECK(grown.dpi==raster.dpi && grown.height_pixels==raster.height_pixels && grown.region_um.left==raster.region_um.left &&
            grown.region_um.top==raster.region_um.top && grown.region_um.bottom==raster.region_um.bottom);
        CHECK(std::abs(static_cast<long long>(grown.width_pixels)-static_cast<long long>(raster.width_pixels)-std::llround(shift*10))<=1);
        CHECK(Throws([&]{render::ValidateOutputRaster(grown);})==false);
        const auto kept=rc::ProposeRaster(active.condition,parent,pose,rc::RasterPlacement::keep,rc::SeamPlacement::band_center);
        CHECK(kept.width_pixels==raster.width_pixels && kept.region_um.right==raster.region_um.right);
    }
    CHECK(rc::ProposeRaster(active.condition,parent,cr::PoseParameters{},rc::RasterPlacement::follow_camera_b,rc::SeamPlacement::band_center).width_pixels==raster.width_pixels);

    // A hand adjustment beyond the range (pose_outside_envelope, #434): the raster is counted from the profile's own placement, not from that
    // base pose. Beyond the range by a little, and by so much that camera B covers no row of the raster at that pose (the old measure threw).
    {
        const auto pose=PoseForShift(parameters.camera_b,30.0,false);
        const auto from_profile=rc::ProposeRaster(active.condition,parent,pose,rc::RasterPlacement::follow_camera_b,rc::SeamPlacement::band_center);
        for(const double tx:{12.0,3000.0}){
            auto beyond=active.condition;
            beyond.base_pose=cr::PoseParameters{0,0,0,tx,0,0};
            CHECK(std::hypot(beyond.base_pose.tx_mm,beyond.base_pose.ty_mm)>beyond.registration.envelope.position_mm);
            std::optional<render::OutputRaster> counted;
            CHECK(!Throws([&]{counted=rc::ProposeRaster(beyond,parent,pose,rc::RasterPlacement::follow_camera_b,rc::SeamPlacement::band_center);}));
            CHECK(counted && counted->width_pixels==from_profile.width_pixels && counted->region_um.right==from_profile.region_um.right);
            CHECK(rc::ProposeRaster(beyond,parent,pose,rc::RasterPlacement::keep,rc::SeamPlacement::band_center).width_pixels==raster.width_pixels);
        }
        // Inside the range the base pose still counts: the same pose from another base pose gives another raster.
        auto inside=active.condition;
        inside.base_pose=cr::PoseParameters{0,0,0,3.0,0,0};
        CHECK(rc::ProposeRaster(inside,parent,pose,rc::RasterPlacement::follow_camera_b,rc::SeamPlacement::band_center).width_pixels!=from_profile.width_pixels);
    }

    for(const double shift:{5.0,30.0,60.0}){
        const auto pose=PoseForShift(parameters.camera_b,shift,false);
        const auto proposal=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),pose,fit,record);
        CHECK(proposal.refusals.empty() && proposal.candidate && !proposal.ready);   // not ready: nothing has verified it against the pair
        if(!proposal.candidate)continue;
        const auto& cand=*proposal.candidate;const auto& c=cand.condition;
        // The revision: recalibrated, one on, the parent named by the hash of its file, the pose in the profile.
        CHECK(c.revision.sequence==2 && c.revision.parent_sha256==active.sha256 && c.revision.change.kind==FixedCompositeRevisionKind::recalibrated);
        CHECK(c.revision.change.pair_id=="pair-0042" && c.revision.change.report_sha256==HashOf(record) && proposal.estimate_record_sha256==HashOf(record));
        CHECK(c.base_pose.IsZero());
        // What a recalibrated revision may change is changed (profile, raster, seam); every other member is the parent's, as the format says.
        auto expected=active.condition;
        expected.created_utc=c.created_utc;expected.revision=c.revision;expected.source=c.source;expected.raster=c.raster;expected.seam=c.seam;
        CHECK(FormatFixedCompositeConditionV3(expected)==FormatFixedCompositeConditionV3(c));
        CHECK(c.source.policy_sha256==active.condition.source.policy_sha256 && c.orientation==active.condition.orientation);
        CHECK(c.source.profile_file!=active.condition.source.profile_file && c.source.profile_file==cand.profile_name &&
            c.source.profile_file_sha256==HashOf(cand.profile_bytes) && c.source.profile_file_sha256!=active.condition.source.profile_file_sha256);
        // The default placements: the right edge follows B, the seam is the middle of the new band.
        CHECK(std::abs(static_cast<long long>(c.raster.width_pixels)-static_cast<long long>(raster.width_pixels)-std::llround(shift*10))<=1);
        CHECK(c.seam.origin==FixedSeamOrigin::band_center_provisional && c.seam.column==FixedCompositeProvisionalSeamColumn(cand.binding.parameters));
        // The text is what the writer would write, and the reader takes it with its profile.
        CHECK(cand.text==FormatFixedCompositeConditionV3(c)+"\n" && cand.sha256==HashOf(cand.text));
        CHECK(FormatFixedCompositeConditionV3(ParseFixedCompositeConditionV3(cand.text.substr(0,cand.text.size()-1)))+"\n"==cand.text);
        CHECK(cand.binding.profile_file_sha256==c.source.profile_file_sha256 && cand.binding.profile_fingerprint_sha256==c.source.profile_fingerprint_sha256);
        // B's mapping in the new profile is the pose's homography; A's block is the parent's.
        const cr::PoseModel model(parent.parameters.camera_b);
        const auto homography=model.CameraHomography(pose);
        double worst=0;
        for(int i=0;i<9;++i)worst=std::max(worst,std::abs(cand.binding.parameters.camera_b.document_to_image[static_cast<std::size_t>(i)]-homography[static_cast<std::size_t>(i)])/std::max(1.0,std::abs(homography[static_cast<std::size_t>(i)])));
        CHECK(worst<=1e-9);
        for(int i=0;i<9;++i)CHECK(SameBits(cand.binding.parameters.camera_a.document_to_image[static_cast<std::size_t>(i)],parent.parameters.camera_a.document_to_image[static_cast<std::size_t>(i)]));
        // B's sheet point under a pixel moved by `shift`: the pixel that showed X now shows X + shift.
        CheckNear(Project(cand.binding.parameters.camera_b.document_to_image,{700,200}).x,Project(parent.parameters.camera_b.document_to_image,{700-shift,200}).x,0.05,"B's mapping follows the shift");
        // The screen's numbers: the overlap is what is left of the 160 mm, the seam moves by half the shift, B's motion is to the right.
        const auto& d=proposal.display;
        CHECK(d.has_motion && d.has_overlap && d.has_edge_distance);
        CheckNear(d.narrowest_overlap_mm,160.0-shift,0.3,"the narrowest overlap");
        CheckNear(d.seam_x_new_mm-d.seam_x_previous_mm,(646.0+shift/2)-650.05,0.3,"the seam moved to the middle of the new band");
        CheckNear(d.motion.camera_motion_mm.x,shift,0.2,"B moved to the right of the drawing");
        CheckNear(d.motion.camera_motion_mm.y,0.0,0.2,"B did not move up or down");
        CheckNear(d.pose.position_mm,shift,0.2,"the size of the move");
        CHECK(d.width_new_px==c.raster.width_pixels && d.width_previous_px==raster.width_pixels && d.right_new_mm>d.right_previous_mm);
        CHECK(d.has_new && d.height_new_px==c.raster.height_pixels);
        CheckNear(d.edge_distance_a_px,7359-(10*(646.0+shift/2)+100),3.0,"the seam's distance to the right edge of A");
        CheckNear(d.edge_distance_b_px,10*(646.0+shift/2)-5660-10*shift,3.0,"the seam's distance to the left edge of B");
        CheckNear(d.edge_share_a,d.edge_distance_a_px/7360,1e-9,"the share of the width");
        // The selection a sample is composed with is the candidate itself, read as v3 (the thin step R5).
        const auto selection=rc::SelectionOfCandidate(cand);
        CHECK(selection.IsV3());
        const auto* v3=selection.loaded?std::get_if<LoadedFixedCompositeConditionV3>(&*selection.loaded):nullptr;
        CHECK(v3 && v3->file_sha256==cand.sha256 && v3->condition.revision.sequence==2 && v3->profile.profile_file_sha256==cand.binding.profile_file_sha256);
        // The check ran and its facts are kept.
        CHECK(!cand.check.details.empty());
    }

    // The text of the estimate's record is not an input of the registration: two records that differ only in their text give the same
    // mappings, raster, seam and base pose to the bit. What follows the text is the hashes (the condition's report hash, the profile's
    // provenance identifier, and so the profile's and the revision's hashes).
    {
        const auto pose=PoseForShift(parameters.camera_b,30.0,false);
        const auto first=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),pose,fit,record);
        const auto second=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),pose,fit,"{\"schema\":\"another-test-record\",\"referenceCamera\":\"CAM-X\"}");
        CHECK(first.candidate && second.candidate);
        if(first.candidate && second.candidate){
            const auto& a=*first.candidate;const auto& b=*second.candidate;
            for(int i=0;i<9;++i){
                const auto k=static_cast<std::size_t>(i);
                CHECK(SameBits(a.binding.parameters.camera_a.document_to_image[k],b.binding.parameters.camera_a.document_to_image[k]));
                CHECK(SameBits(a.binding.parameters.camera_b.document_to_image[k],b.binding.parameters.camera_b.document_to_image[k]));
            }
            const auto& ra=a.condition.raster;const auto& rb=b.condition.raster;
            CHECK(ra.width_pixels==rb.width_pixels && ra.height_pixels==rb.height_pixels && ra.dpi==rb.dpi &&
                ra.region_um.left==rb.region_um.left && ra.region_um.top==rb.region_um.top && ra.region_um.right==rb.region_um.right && ra.region_um.bottom==rb.region_um.bottom);
            CHECK(a.condition.seam.column==b.condition.seam.column && a.condition.seam.origin==b.condition.seam.origin);
            CHECK(a.condition.base_pose.IsZero() && b.condition.base_pose.IsZero());
            CHECK(first.estimate_record_sha256!=second.estimate_record_sha256 && a.condition.revision.change.report_sha256!=b.condition.revision.change.report_sha256);
            CHECK(a.profile_bytes!=b.profile_bytes && a.profile_name!=b.profile_name && a.sha256!=b.sha256);
        }
    }

    // A rig mounted a half turn stores the photographs the other way round: the same physical move gives the same distances of the seam to
    // the photographs' edges on the drawing's right (A) and left (B) as for the normal mounting (the stored x runs backwards).
    {
        const auto turned_profile=RigText(true);
        const auto turned_parameters=RigProfileV2::Parse(turned_profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
        auto turned=MakeActive("geometry-turned",turned_profile,MountOrientation::rotated_180,raster,TestRanges);
        for(const double shift:{5.0,30.0,60.0}){
            const auto pose=PoseForShift(turned_parameters.camera_b,shift,true);
            const auto proposal=rc::ProposeFromPose(MakeInputs(turned,nullptr,nullptr),pose,fit,record);
            CHECK(proposal.refusals.empty() && proposal.candidate);
            const auto& d=proposal.display;
            CHECK(d.has_edge_distance);
            CheckNear(d.edge_distance_a_px,7359-(10*(646.0+shift/2)+100),3.0,"half turn: the seam's distance to the drawing-right edge of A");
            CheckNear(d.edge_distance_b_px,10*(646.0+shift/2)-5660-10*shift,3.0,"half turn: the seam's distance to the drawing-left edge of B");
            CheckNear(d.motion.camera_motion_mm.x,shift,0.2,"half turn: B moved to the right of the drawing");
        }
        std::error_code ignored_turned;fs::remove_all(turned.settings,ignored_turned);
    }

    // Where the seam goes and how big the raster is are two choices, each way.
    {
        const auto pose=PoseForShift(parameters.camera_b,30.0,false);
        for(const auto seam:{rc::SeamPlacement::band_center,rc::SeamPlacement::keep_previous})
            for(const auto placement:{rc::RasterPlacement::follow_camera_b,rc::RasterPlacement::keep}){
                auto in=MakeInputs(active,nullptr,nullptr);in.seam=seam;in.raster=placement;
                const auto proposal=rc::ProposeFromPose(in,pose,fit,record);
                // B's cover moves right by 30 mm: with the raster kept, B's right edge is still beyond it.
                const std::string which=std::string(seam==rc::SeamPlacement::band_center?"band-center":"keep-previous")+"/"+(placement==rc::RasterPlacement::follow_camera_b?"follow":"keep");
                CHECK(proposal.display.has_motion);
                if(!proposal.candidate){
                    // A refusal names its reason and keeps the numbers for the screen; it never leaves a candidate.
                    CHECK(!proposal.refusals.empty() && !proposal.ready && !proposal.detail.empty());
                    std::cerr<<"note: "<<which<<" refused: "<<proposal.detail<<'\n';
                    continue;
                }
                const auto& c=proposal.candidate->condition;
                if(seam==rc::SeamPlacement::keep_previous){CHECK(c.seam.column==active.condition.seam.column && c.seam.origin==FixedSeamOrigin::operator_set);}
                else CHECK(c.seam.origin==FixedSeamOrigin::band_center_provisional);
                if(placement==rc::RasterPlacement::keep){CHECK(c.raster.width_pixels==raster.width_pixels && c.raster.region_um.right==raster.region_um.right);}
                else CHECK(c.raster.width_pixels>raster.width_pixels);
            }
    }
    std::error_code ignored;fs::remove_all(active.settings,ignored);
}

// ---- Section 3b. The raster of a recalibration, worked out from the sides of the sensors ------------------------------------------
// A second working of what ProposeRaster gives with RasterPlacement::follow_camera_b (docs/design/recalibration-from-pair.md 3.2), for the
// synthetic rig, whose lens coefficients are all 0, and for poses without a paper surface. Without a lens, the stored position of the output
// sample (x, y) is a ratio of linear forms of (x, y): the samples that a camera sees are those on the inner side of the lines that its
// sensor's four sides make on the output raster. An end of a camera's cover on a column or on a row is where that column or row crosses one
// of the lines, and is solved here in closed form. The steps are those of the design's text: gate 1, the rows that every vertex of the
// creation check's range keeps on the columns the seam can take, the last column, the bring-back to what B's move allows, and the right
// edge that follows B's right side. From the code under test this takes the mappings (the pose model, the paper's homography and its
// origin, the camera matrices), the range's vertices and axis ends, and the answer it is compared with (ProposeRaster); none of its
// searches for an end.
namespace sides {
constexpr double kInf=std::numeric_limits<double>::infinity();
constexpr double kSensorWidth=ps::kWidth,kSensorHeight=ps::kHeight;
using Form=std::array<double,3>;   // a x + b y + c over the output sample (x, y)
double Eval(const Form& f,double x,double y){return f[0]*x+f[1]*y+f[2];}
Form Sum(double a,const Form& p,double b,const Form& q,double c,const Form& r){
    return {a*p[0]+b*q[0]+c*r[0],a*p[1]+b*q[1]+c*r[1],a*p[2]+b*q[2]+c*r[2]};
}
// One camera over one raster: the stored position of the sample (x, y) is (u / w, v / w), where the denominator g of the document
// homography (when there is one) and w are both positive.
struct Cover {Form u,v,w,g;};
Cover CoverOf(const render::OutputRaster& raster,const render::Matrix3& camera,const std::optional<render::Matrix3>& document=std::nullopt){
    const double p=25.4/raster.dpi,left=static_cast<double>(raster.region_um.left)/1000.0,top=static_cast<double>(raster.region_um.top)/1000.0;
    const Form x{p,0,left+0.5*p},y{0,p,top+0.5*p},one{0,0,1};
    Form gx=x,gy=y,gw=one;
    if(document){
        const auto& d=*document;
        gx=Sum(d[0],x,d[1],y,d[2],one);gy=Sum(d[3],x,d[4],y,d[5],one);gw=Sum(d[6],x,d[7],y,d[8],one);
    }
    const auto& h=camera;
    return {Sum(h[0],gx,h[1],gy,h[2],gw),Sum(h[3],gx,h[4],gy,h[5],gw),Sum(h[6],gx,h[7],gy,h[8],gw),gw};
}
// The half planes of the cover: g > 0, w > 0, u >= 0, u < W w and, for the whole sensor, v >= 0, v < H w. `whole` false is the stored x
// only (the two sides that run across the rows in both mountings of the rig).
std::vector<Form> HalfPlanes(const Cover& c,bool whole){
    std::vector<Form> s{c.g,c.w,c.u,Sum(kSensorWidth,c.w,-1,c.u,0,c.u)};
    if(whole){s.push_back(c.v);s.push_back(Sum(kSensorHeight,c.w,-1,c.v,0,c.v));}
    return s;
}
bool Sees(const Cover& c,double x,double y,bool whole){
    const double g=Eval(c.g,x,y),w=Eval(c.w,x,y);
    if(!(g>0) || !(w>0))return false;
    const double u=Eval(c.u,x,y)/w,v=Eval(c.v,x,y)/w;
    return u>=0 && u<kSensorWidth && (!whole || (v>=0 && v<kSensorHeight));
}
// The samples of a column (x = fixed) or of a row (y = fixed) that the camera sees: one interval of the other coordinate.
struct Line {bool any{};double first{},last{};};
Line On(const Cover& c,bool whole,bool column,double fixed){
    double first=-kInf,last=kInf;
    for(const auto& f:HalfPlanes(c,whole)){
        const double a=column?f[1]:f[0],b=(column?f[0]:f[1])*fixed+f[2];
        if(a>0)first=std::max(first,-b/a);
        else if(a<0)last=std::min(last,-b/a);
        else if(!(b>0))return {};
    }
    return {first<=last,first,last};
}
// The whole numbers of that interval inside [low, high]. The closed form and the sample's own arithmetic can differ in the last bit at a
// side; the ends are settled on the samples themselves.
using Span=std::pair<long long,long long>;
std::optional<Span> Integers(const Cover& c,bool whole,bool column,double fixed,long long low,long long high){
    const auto line=On(c,whole,column,fixed);
    if(!line.any || low>high)return std::nullopt;
    const auto sees=[&](long long n){return column?Sees(c,fixed,static_cast<double>(n),whole):Sees(c,static_cast<double>(n),fixed,whole);};
    long long first=std::max(low,static_cast<long long>(std::ceil(std::max(line.first,static_cast<double>(low)-1.0))));
    long long last=std::min(high,static_cast<long long>(std::floor(std::min(line.last,static_cast<double>(high)+1.0))));
    for(int i=0;i<2 && first<=last && !sees(first);++i)++first;
    for(int i=0;i<2 && last>=first && !sees(last);++i)--last;
    for(int i=0;i<2 && first>low && sees(first-1);++i)--first;
    for(int i=0;i<2 && last<high && sees(last+1);++i)++last;
    if(first>last || !sees(first) || !sees(last))return std::nullopt;
    return Span{first,last};
}

// The raster with the rows first..last of `old`: both edges move inwards to a whole micrometre (design 3.2), the height is the ceiling.
render::OutputRaster OfRows(const render::OutputRaster& old,long long first,long long last){
    const long long dpi=old.dpi,top0=old.region_um.top;
    const long long top=top0+(first*25400+dpi-1)/dpi;
    const long long bottom=std::min<long long>(old.region_um.bottom,top0+((last+1)*25400)/dpi);
    return render::OutputRaster{render::DocumentRegionUm{old.region_um.left,top,old.region_um.right,bottom},old.dpi,old.width_pixels,
        static_cast<std::uint32_t>(((bottom-top)*dpi+25399)/25400)};
}
// The raster with `width` pixels from the same left edge: the right edge is the largest whole micrometre whose ceiling is that width.
render::OutputRaster OfWidth(const render::OutputRaster& old,long long width){
    return render::OutputRaster{render::DocumentRegionUm{old.region_um.left,old.region_um.top,old.region_um.left+width*25400/static_cast<long long>(old.dpi),
        old.region_um.bottom},old.dpi,static_cast<std::uint32_t>(width),old.height_pixels};
}
bool SameRegion(const render::OutputRaster& a,const render::OutputRaster& b){
    return a.region_um.left==b.region_um.left && a.region_um.top==b.region_um.top && a.region_um.right==b.region_um.right && a.region_um.bottom==b.region_um.bottom &&
        a.dpi==b.dpi && a.width_pixels==b.width_pixels && a.height_pixels==b.height_pixels;
}
std::string Text(const render::OutputRaster& r){
    return std::to_string(r.region_um.left)+","+std::to_string(r.region_um.top)+","+std::to_string(r.region_um.right)+","+std::to_string(r.region_um.bottom)+" "+
        std::to_string(r.width_pixels)+"x"+std::to_string(r.height_pixels);
}

struct Answer {
    // False when the scene's numbers sit on a rounding boundary of the code's own searches, or on a rule that is not worked out here
    // (then the scene does not decide anything and has to be changed).
    bool decisive{true};
    std::string undecided;
    render::OutputRaster raster{render::DocumentRegionUm{0,0,0,0},0,0,0};   // what ProposeRaster has to give (set first thing)
    // What decided each end of the rows: gate (nothing given up, gate 1 holds), none (nothing given up otherwise), edge (the raster's own
    // edge), seam vertices, overlap, last column, move (brought back to what B's move allows).
    std::string top_by,bottom_by;
    long long first{},last{};        // the rows kept (the whole raster when nothing is given up)
    // B's ends on the seam columns: before at the parent's column, after at the leftmost column the new seam can take (rows, unclamped).
    bool has_ends{};
    double column_before{},column_after{};
    Line ends_before,ends_after;
    long long allowed_top{},allowed_bottom{};
    double right_moved{};            // how far the smallest of B's right side moved over the rows that decide the width (pixels)
    std::optional<std::size_t> top_vertex,bottom_vertex;   // the vertex that last narrowed each end in the seam columns' step
    std::string stopped;             // why no row is given up after gate 1 (for the messages)
    long long low{-1},high{-1};      // the leftmost and the rightmost column the new seam can take (for the messages)
};
void Undecided(Answer& a,const std::string& why){a.decisive=false;a.undecided+=(a.undecided.empty()?"":"; ")+why;}
// Whether a value that the code rounds is far enough from the rounding's boundary that its own search (doubling and bisection, a few
// thousandths of a pixel) cannot land on the other side.
bool FarFromHalf(double v){const double f=v-std::floor(v);return std::abs(f-0.5)>=0.05;}
bool FarFromWhole(double v){const double f=v-std::floor(v);return f>=0.02 && f<=0.98;}

Answer RasterBySides(const FixedCompositeConditionV3& active,const FixedCompositeProfileBinding& parent,const cr::PoseParameters& pose,rc::SeamPlacement seam,
    const std::vector<CreationOffsetV3>& vertices,const std::vector<CreationOffsetV3>& pose_vertices){
    Answer out;
    const auto& old=active.raster;
    const long long height=old.height_pixels,width=old.width_pixels,last_row=height-1,middle=last_row/2;
    out.raster=old;out.first=0;out.last=last_row;
    // The scenes' parents are at the profile's own placement and have no paper lift (no layer 2): what follows takes the parent's
    // placement as the calibrated mapping and the columns the seam can take without a lift cap.
    if(!active.base_pose.IsZero() || active.registration.parallax){Undecided(out,"a base pose or layer 2 in the parent");return out;}
    const bool keep=seam==rc::SeamPlacement::keep_previous;
    const auto& camera_a=parent.parameters.camera_a;const auto& camera_b=parent.parameters.camera_b;
    const cr::PoseModel model_b(camera_b);
    const Cover a=CoverOf(old,camera_a.document_to_image);
    const Cover before=CoverOf(old,camera_b.document_to_image);
    const Cover after=pose.IsZero()?before:CoverOf(old,camera_b.document_to_image,model_b.Homography(pose));
    // The moved B as the new profile names it, and the range's offsets around it.
    const render::CameraProjection moved_b(camera_b.intrinsics,camera_b.distortion,model_b.CameraHomography(pose));
    const cr::PoseModel model_moved(moved_b);
    const Cover moved=CoverOf(old,moved_b.document_to_image);
    const auto centre_a=cr::PoseModel(camera_a).Centre({});
    const auto at_offset=[&](const render::OutputRaster& raster,const CreationOffsetV3& o,std::uint32_t origin_column){
        const auto p=CreationOffsetPoseV3(cr::PoseParameters{},o);
        const auto s=CreationOffsetSurfaceV3(o);
        if(!s.IsZero())return CoverOf(raster,moved_b.document_to_image,cr::RegisteredHomography(model_moved,centre_a,cr::SurfaceOriginMm(raster,origin_column),p,s));
        if(!p.IsZero())return CoverOf(raster,moved_b.document_to_image,model_moved.Homography(p));
        return CoverOf(raster,moved_b.document_to_image);
    };
    // Half the blend width, as the creation check counts it: the columns of the blend beyond the seam column.
    const long long half=(static_cast<long long>(kSeamBlendDesign.width_pixels)+1)/2-1;

    // ---- The right edge: by B's right side alone, when on the parent's middle row the whole cover ends there ----
    const auto right_side=[&](const Cover& c,long long y,bool whole){const auto l=On(c,whole,false,static_cast<double>(y));return l.any && l.last>=0?l.last:kInf;};
    const auto smallest=[&](const Cover& c,long long first,long long last,bool whole){double s=kInf;for(long long y=first;y<=last;++y)s=std::min(s,right_side(c,y,whole));return s;};
    bool by_sides{};
    {
        const auto whole=On(before,true,false,static_cast<double>(middle)),across=On(before,false,false,static_cast<double>(middle));
        by_sides=whole.any && across.any && whole.last==across.last;
        if(whole.any && across.any && whole.last<across.last && across.last-whole.last<1)Undecided(out,"the parent's middle row ends near a corner of B");
    }
    const auto right_move=[&](long long first,long long last,bool whole)->std::optional<long long>{
        const double moved_by=smallest(after,first,last,whole)-smallest(before,first,last,whole);
        if(!std::isfinite(moved_by))return std::nullopt;
        out.right_moved=moved_by;
        if(!FarFromHalf(moved_by))Undecided(out,"the right edge moves by half a pixel off a whole one");
        return std::llround(moved_by);
    };
    const auto delta=by_sides?right_move(0,last_row,false):right_move(0,last_row,true);
    if(!delta){Undecided(out,"B has no right side on the raster");return out;}
    const auto by_width=OfWidth(old,width+*delta);
    out.raster=by_width;out.top_by=out.bottom_by="none";

    // ---- Gate 1: the creation check's named conditions on the raster that the right edge alone gives ----
    {
        auto points=CreationRangeAxisEndsV3(active);
        points.insert(points.begin(),CreationOffsetV3{});
        const Cover a_wide=CoverOf(by_width,camera_a.document_to_image);
        if(keep){
            const auto column=active.seam.column;
            bool holds=column<by_width.width_pixels;
            for(const auto& o:points){
                if(!holds)break;
                const auto b=at_offset(by_width,o,column);
                const double x=static_cast<double>(column);
                for(long long y=0;y<height && holds;++y){
                    const double r=static_cast<double>(y);
                    holds=Sees(b,x,r,true) && Sees(a_wide,x,r,true) && Sees(a_wide,x+static_cast<double>(half),r,true);
                }
            }
            if(holds){out.top_by=out.bottom_by="gate";return out;}
        }else{
            // The candidate's seam column is the middle of its band. Gate 1 is taken here only where it fails for every column of the raster at
            // the ends of the pose's own axes (without a paper surface B's cover does not depend on the seam column).
            long long low=0,high=static_cast<long long>(by_width.width_pixels)-1;
            for(const auto& o:points){
                if(!CreationOffsetSurfaceV3(o).IsZero())continue;
                const auto b=at_offset(by_width,o,0);
                for(long long y=0;y<height && low<=high;++y){
                    const auto rb=Integers(b,true,false,static_cast<double>(y),0,static_cast<long long>(by_width.width_pixels)-1);
                    const auto ra=Integers(a_wide,true,false,static_cast<double>(y),0,static_cast<long long>(by_width.width_pixels)-1+half);
                    if(!rb || !ra){low=high+1;break;}
                    low=std::max({low,rb->first,ra->first});high=std::min({high,rb->second,ra->second-half});
                }
                if(low>high)break;
            }
            if(low<=high){Undecided(out,"gate 1 is not decided by the ends of the pose's axes alone");return out;}
        }
    }

    // ---- The rows: the overlap of A and B on every row, then the range's vertices on the columns the seam can take ----
    // A row "has an overlap" in the code when its search finds the run; that search is not worked out here, so the rows are taken both
    // ways the search can end (a run of any length, a run of at least 8 columns), and the scene decides only when both give the same.
    std::vector<char> any(static_cast<std::size_t>(height)),eight(static_cast<std::size_t>(height));
    std::vector<long long> run_first(static_cast<std::size_t>(height)),run_end(static_cast<std::size_t>(height));
    for(long long y=0;y<height;++y){
        const auto ra=Integers(a,true,false,static_cast<double>(y),0,width-1),rb=Integers(moved,true,false,static_cast<double>(y),0,width-1);
        if(!ra || !rb)continue;
        const long long f=std::max(ra->first,rb->first),l=std::min(ra->second,rb->second);
        if(f>l)continue;
        const auto k=static_cast<std::size_t>(y);
        any[k]=1;eight[k]=l-f+1>=8;run_first[k]=f;run_end[k]=l+1;
    }
    const auto clamp_column=[&](long long c){return static_cast<std::uint32_t>(std::clamp<long long>(c,0,width-1));};
    const auto rows_with=[&](const std::vector<char>& ok)->Answer{
        Answer r=out;
        long long smallest_first=std::numeric_limits<long long>::max(),smallest_end=smallest_first;
        bool any_row=false;
        for(long long y=0;y<height;++y){
            const auto k=static_cast<std::size_t>(y);
            if(!ok[k])continue;
            any_row=true;smallest_first=std::min(smallest_first,run_first[k]);smallest_end=std::min(smallest_end,run_end[k]);
        }
        if(!any_row){r.stopped="no row has an overlap";return r;}
        const long long low=keep?static_cast<long long>(active.seam.column):(smallest_first+smallest_end)/2;
        r.low=low;
        long long f=0,l=last_row;
        std::string top_by="edge",bottom_by="edge";
        // The rows in which B covers `column` at every one of `offsets`, from the middle row; false when one of them does not cover the
        // column on the middle row (then nothing is given up).
        const auto narrow=[&](const std::vector<CreationOffsetV3>& offsets,std::uint32_t origin_column,double column,const char* name,bool record)->bool{
            if(middle<f || middle>l)return false;
            long long nf=f,nl=l;
            std::optional<std::size_t> top_i,bottom_i;
            for(std::size_t i=0;i<offsets.size();++i){
                const auto c=at_offset(old,offsets[i],origin_column);
                if(!Sees(c,column,static_cast<double>(middle),true))return false;
                const auto s=Integers(c,true,true,column,nf,nl);
                if(!s)return false;
                if(s->first>nf){nf=s->first;top_i=i;}
                if(s->second<nl){nl=s->second;bottom_i=i;}
            }
            if(nf>f){f=nf;top_by=name;if(record)r.top_vertex=top_i;}
            if(nl<l){l=nl;bottom_by=name;if(record)r.bottom_vertex=bottom_i;}
            return true;
        };
        if(!narrow(vertices,clamp_column(low),static_cast<double>(low-half),"seam vertices",true)){r.stopped="a vertex misses the left seam column on the middle row";return r;}
        if(!ok[static_cast<std::size_t>(middle)]){r.stopped="the middle row has no overlap";return r;}
        {
            long long cf=middle,cl=middle;
            while(cf>f && ok[static_cast<std::size_t>(cf-1)])--cf;
            while(cl<l && ok[static_cast<std::size_t>(cl+1)])++cl;
            if(cf>f){f=cf;top_by="overlap";}
            if(cl<l){l=cl;bottom_by="overlap";}
        }
        long long high=low;
        if(!keep){
            long long largest_first=0,largest_end=0;
            for(long long y=f;y<=l;++y){largest_first=std::max(largest_first,run_first[static_cast<std::size_t>(y)]);largest_end=std::max(largest_end,run_end[static_cast<std::size_t>(y)]);}
            high=(largest_first+largest_end)/2;
        }
        r.high=high;
        if(!narrow(vertices,clamp_column(high),static_cast<double>(high+half),"seam vertices",true)){r.stopped="a vertex misses the right seam column on the middle row";return r;}
        if(!by_sides){r.stopped="B's sides do not end the parent's middle row";return r;}
        // The last column of the new raster: when A does not see it on every row kept, the rows in which B sees it at every vertex of the
        // pose's range (once; when B does not see it on the middle row at one of them, the rows stay).
        const auto first_move=right_move(f,l,false);
        if(!first_move){r.stopped="no right side over the rows";return r;}
        {
            const double last_column=static_cast<double>(width+*first_move)-1.0;
            bool a_all=true;
            for(long long y=f;y<=l && a_all;++y)a_all=Sees(a,last_column,static_cast<double>(y),true);
            if(!a_all){
                const long long keep_f=f,keep_l=l;const std::string keep_top=top_by,keep_bottom=bottom_by;
                if(!narrow(pose_vertices,clamp_column(high),last_column,"last column",false)){f=keep_f;l=keep_l;top_by=keep_top;bottom_by=keep_bottom;}
            }
        }
        // What B's move allows: how far B's upper and lower ends on the seam column moved, the parent's at its column and the new one at
        // the leftmost column the new seam can take, each looked for up to one raster height beyond the raster.
        r.column_before=static_cast<double>(active.seam.column);r.column_after=static_cast<double>(low);
        if(!Sees(before,r.column_before,static_cast<double>(middle),true) || !Sees(after,r.column_after,static_cast<double>(middle),true)){r.stopped="B misses a seam column on the middle row";return r;}
        r.ends_before=On(before,true,true,r.column_before);r.ends_after=On(after,true,true,r.column_after);r.has_ends=true;
        const auto top_of=[&](const Line& e){return std::max(e.first,-static_cast<double>(height));};
        const auto bottom_of=[&](const Line& e){return std::min(e.last,2.0*static_cast<double>(height)-1.0);};
        const double up=top_of(r.ends_after)-top_of(r.ends_before),down=bottom_of(r.ends_before)-bottom_of(r.ends_after);
        r.allowed_top=static_cast<long long>(std::floor(std::max(0.0,up)));r.allowed_bottom=static_cast<long long>(std::floor(std::max(0.0,down)));
        const long long kf=std::min(f,r.allowed_top),kl=std::max(l,last_row-r.allowed_bottom);
        if(kf<f){top_by="move";if(!FarFromWhole(up))Undecided(r,"B's upper end moved by a whole number of rows");}
        if(kl>l){bottom_by="move";if(!FarFromWhole(down))Undecided(r,"B's lower end moved by a whole number of rows");}
        if(kf==0 && kl==last_row){r.stopped="the move allows no row to be given up";return r;}
        const auto move=right_move(kf,kl,false);
        if(!move){r.stopped="no right side over the rows kept";return r;}
        r.right_moved=out.right_moved;
        r.first=kf;r.last=kl;r.top_by=top_by;r.bottom_by=bottom_by;
        const auto rows=OfRows(old,kf,kl);
        r.raster=*move==0?rows:OfWidth(rows,static_cast<long long>(rows.width_pixels)+*move);
        return r;
    };
    const auto by_any=rows_with(any),by_eight=rows_with(eight);
    auto answer=by_any;
    if(!SameRegion(by_any.raster,by_eight.raster) || by_any.top_by!=by_eight.top_by || by_any.bottom_by!=by_eight.bottom_by)
        Undecided(answer,"the rows that have an overlap decide by the rule of the code's search");
    if(!out.decisive)Undecided(answer,out.undecided);
    return answer;
}

// The product's own mapping, at a point: whether the sample is inside the sensor (the whole sensor, or the stored x only).
bool MappingSees(const render::OutputToCamera& map,double x,double y,bool whole){
    render::Point raw{};
    try{if(!map({x,y},raw))return false;}
    catch(const std::invalid_argument&){return false;}
    return std::isfinite(raw.x) && std::isfinite(raw.y) && raw.x>=0 && raw.x<kSensorWidth && (!whole || (raw.y>=0 && raw.y<kSensorHeight));
}
}

void RasterFromSensorSides(){
    // Six scenes of the synthetic rig: B moved along the baseline and up or down, turned, in both mountings, with the paper range of the
    // condition and without it, and with the seam in the middle of the band and at the previous column. Each is meant for one rule of the
    // design: what decides an end of the rows kept is named, and the working above has to agree with it before the code is compared.
    const auto ranges=[](bool surface){
        return std::function<void(FixedCompositeConditionV3&)>([surface](FixedCompositeConditionV3& c){
            TestRanges(c);c.registration.parallax.reset();
            if(!surface)c.registration.surface_envelope.reset();
        });
    };
    struct Scene {
        const char* name;bool turned;double moved_left_mm;render::OutputRaster raster;cr::PoseParameters pose;rc::SeamPlacement seam;bool surface;
        const char* top_by;const char* bottom_by;
    };
    const auto band=rc::SeamPlacement::band_center,previous=rc::SeamPlacement::keep_previous;
    const Scene scenes[]{
        // Up by 12 mm, to the left by 15 mm, turned 0.3 degree: the vertices reach past what the move allows at the bottom.
        {"up-left-turned",false,0,ps::Raster(560000,300000,740000,470000,254),{0,0,0.3,15,12,0},band,true,"edge","move"},
        // Down by 30 mm, apart by 10 mm, turned: the same at the top. (Turned the other way, B's upper side would cross the rows just under it
        // near A's right edge, a row there would have an overlap of a few columns, and the leftmost column the seam can take would fall near
        // B's left side, where a vertex does not cover it: no row is given up then.)
        {"down-apart-turned",false,0,ps::Raster(560000,5000,740000,165000,254),{0,0,0.5,-10,-30,0},band,true,"move","edge"},
        // Up by 20 mm, tilted, on a raster that ends far above B's lower edge: the vertices keep more rows than the move would give up.
        {"up-tilted-vertices",false,0,ps::Raster(560000,290000,740000,460000,254),{0.2,0,0.4,8,20,0},band,false,"edge","seam vertices"},
        // Half turn, to the right by 20 mm, up by 3 mm, turned: gate 1 holds at the previous seam column and only the right edge moves.
        {"half-turn-gate",true,0,ps::Raster(560000,100000,740000,260000,254),{0,0,0.6,20,-3,0},previous,true,"gate","gate"},
        // Half turn, up by 10 mm, to the left by 25 mm, turned: the move decides at the bottom.
        {"half-turn-up-left",true,0,ps::Raster(560000,300000,740000,470000,254),{0,0,-0.4,-25,-10,0},band,true,"edge","move"},
        // B moved left on the drawing so that the raster reaches near its right side, A not seeing the last column: up by 29 mm and turned so
        // that B's lower side rises towards the right, B's lower side at the last column decides the bottom.
        {"near-right-last-column",false,152.0,ps::Raster(560000,280000,1127000,450000,254),{0,0,0.8,0,29,0},previous,true,"edge","last column"},
    };
    for(const auto& scene:scenes){
        const std::string name=std::string("sides ")+scene.name;
        const auto profile=scene.moved_left_mm>0?RigTextMovedLeft(scene.turned,scene.moved_left_mm):RigText(scene.turned);
        auto active=MakeActive(std::string("sides-")+scene.name,profile,scene.turned?MountOrientation::rotated_180:MountOrientation::normal,scene.raster,ranges(scene.surface));
        const auto parent=BindFixedCompositeProfileV3(active.condition,profile,kHash);
        const auto vertices=CreationRangeVerticesV3(active.condition,true),pose_vertices=CreationRangeVerticesV3(active.condition,false);
        const auto want=sides::RasterBySides(active.condition,parent,scene.pose,scene.seam,vertices,pose_vertices);
        std::optional<render::OutputRaster> got;
        try{got=rc::ProposeRaster(active.condition,parent,scene.pose,rc::RasterPlacement::follow_camera_b,scene.seam);}
        catch(const std::exception& e){std::cerr<<name<<": ProposeRaster threw: "<<e.what()<<'\n';}
        std::cerr<<name<<": rows "<<want.first<<".."<<want.last<<" (top "<<want.top_by<<", bottom "<<want.bottom_by<<"), allowed "<<want.allowed_top<<"/"<<want.allowed_bottom<<
            ", right "<<want.right_moved<<" px, seam columns "<<want.low<<".."<<want.high<<", vertex "<<(want.top_vertex?std::to_string(*want.top_vertex):"-")<<"/"<<(want.bottom_vertex?std::to_string(*want.bottom_vertex):"-")<<
            ", worked out "<<sides::Text(want.raster)<<", code "<<(got?sides::Text(*got):std::string("none"))<<(want.stopped.empty()?"":", stopped: "+want.stopped)<<(want.decisive?"":" (not decided: "+want.undecided+")")<<'\n';
        Check(want.decisive,(name+": the scene's numbers are away from every rounding boundary of the code's searches").c_str());
        Check(want.top_by==scene.top_by && want.bottom_by==scene.bottom_by,(name+": the rule the scene is for decides the rows").c_str());
        Check(got.has_value() && sides::SameRegion(*got,want.raster),(name+": ProposeRaster gives the raster worked out from the sides").c_str());

        // The lines are the product's own mappings to 1e-6 mm on the drawing: just inside an end of B's cover the mapping sees the sample,
        // just outside it does not. B's upper and lower ends on the seam columns (where they are inside what is looked at), and B's right
        // side on the first, the middle and the last row kept.
        const double probe=1e-6/(25.4/scene.raster.dpi);
        const cr::PoseModel model_b(parent.parameters.camera_b);
        const auto map_before=PoseCorrectedDocumentOutputToCamera(scene.raster,parent.parameters.camera_b,model_b,cr::PoseParameters{});
        const auto map_after=PoseCorrectedDocumentOutputToCamera(scene.raster,parent.parameters.camera_b,model_b,scene.pose);
        const double h=static_cast<double>(scene.raster.height_pixels);
        const sides::Cover cover_before=sides::CoverOf(scene.raster,parent.parameters.camera_b.document_to_image);
        const sides::Cover cover_after=sides::CoverOf(scene.raster,parent.parameters.camera_b.document_to_image,model_b.Homography(scene.pose));
        struct Placement {const render::OutputToCamera* map;const sides::Cover* cover;double column;sides::Line ends;};
        const Placement placements[]{{&map_before,&cover_before,want.column_before,want.ends_before},{&map_after,&cover_after,want.column_after,want.ends_after}};
        for(const auto& at:placements){
            if(want.has_ends){
                if(at.ends.first>-h)
                    Check(sides::MappingSees(*at.map,at.column,at.ends.first+probe,true) && !sides::MappingSees(*at.map,at.column,at.ends.first-probe,true),(name+": B's upper end on the seam column").c_str());
                if(at.ends.last<2*h-1)
                    Check(sides::MappingSees(*at.map,at.column,at.ends.last-probe,true) && !sides::MappingSees(*at.map,at.column,at.ends.last+probe,true),(name+": B's lower end on the seam column").c_str());
            }
            for(const long long y:{want.first,(want.first+want.last)/2,want.last}){
                const auto side=sides::On(*at.cover,false,false,static_cast<double>(y));
                Check(side.any && sides::MappingSees(*at.map,side.last-probe,static_cast<double>(y),false) && !sides::MappingSees(*at.map,side.last+probe,static_cast<double>(y),false),
                    (name+": B's right side on a row").c_str());
            }
        }
        // In the scene of the vertices, the end is decided by one vertex alone: without it the working gives another raster (a vertex that
        // the code dropped would be seen).
        if(std::string(scene.bottom_by)=="seam vertices"){
            Check(want.bottom_vertex.has_value(),(name+": a vertex decides the bottom").c_str());
            if(want.bottom_vertex){
                auto fewer=vertices;fewer.erase(fewer.begin()+static_cast<std::ptrdiff_t>(*want.bottom_vertex));
                const auto without=sides::RasterBySides(active.condition,parent,scene.pose,scene.seam,fewer,pose_vertices);
                std::cerr<<name<<": without vertex "<<*want.bottom_vertex<<" "<<sides::Text(without.raster)<<'\n';
                Check(!sides::SameRegion(without.raster,want.raster),(name+": the vertex that decides the bottom is the only one").c_str());
            }
        }
        std::error_code ignored;fs::remove_all(active.settings,ignored);
    }
}

// ---- Frozen results of the scenes that move B along the baseline only ----------------------------------------------------------
// What a recalibration of a pose that moves B along the sheet's x makes: the raster, the seam column, B's matrix (the bits of the nine
// numbers), and the hashes of the candidate revision and of its profile. The strings below were taken from the code as it stood before
// the vertical placement of the raster and the separate reasons of a refusal were added; any later change that moves one of them is a
// change of what a left-right recalibration makes. A different compiler or math library can move the last bit of a matrix and with it
// the hashes: a mismatch is then to be looked at, not simply replaced.
std::string BitsOf(double value){return std::format("{:016x}",std::bit_cast<std::uint64_t>(value));}
std::string FrozenOf(const rc::Candidate& candidate){
    const auto& r=candidate.condition.raster;
    std::string text="raster_um="+std::to_string(r.region_um.left)+","+std::to_string(r.region_um.top)+","+std::to_string(r.region_um.right)+","+std::to_string(r.region_um.bottom)+
        " px="+std::to_string(r.width_pixels)+"x"+std::to_string(r.height_pixels)+" dpi="+std::to_string(r.dpi)+" seam="+std::to_string(candidate.condition.seam.column)+" b=";
    const auto& h=candidate.binding.parameters.camera_b.document_to_image;
    for(std::size_t i=0;i<h.size();++i)text+=(i?",":"")+BitsOf(h[i]);
    return text+" revision="+HashOf(candidate.text)+" profile="+HashOf(candidate.profile_bytes);
}

void FrozenLeftRight(){
    struct Scene {const char* name;bool turned;double shift;const char* frozen;};
    const Scene scenes[]{
        {"normal-5",false,5,"raster_um=560000,100000,745000,260000 px=1850x1600 dpi=254 seam=885 b=4024000000000000,0000000000000000,c0b64e0000000000,0000000000000000,4024000000000000,4059000000000000,0000000000000000,0000000000000000,3ff0000000000000 revision=c362750b13475bd27d8bf95c41f2c7f07f40720c8ff5cdfa50a1531076466326 profile=044e75dc2a3f7683461c614bfc21d25fb3ff98194c5730a46015577c5ab3bd9c"},
        {"normal-30",false,30,"raster_um=560000,100000,770000,260000 px=2100x1600 dpi=254 seam=1010 b=4024000000000000,0000000000000000,c0b7480000000000,0000000000000000,4024000000000000,4059000000000000,0000000000000000,0000000000000000,3ff0000000000000 revision=1ec1147cbd6aa49e7d2e28745bced2e47aeaab64d29d3e4038c9008d2c15951c profile=d3338e5ba9fbdcee07c4e5fea4b36c4eb6175d5c78f045db00fc4637edfbf790"},
        {"normal-60",false,60,"raster_um=560000,100000,800000,260000 px=2400x1600 dpi=254 seam=1160 b=4024000000000000,0000000000000000,c0b8740000000000,0000000000000000,4024000000000000,4059000000000000,0000000000000000,0000000000000000,3ff0000000000000 revision=e52a73ec03fd58d3a7724d47577020d1060c282255dda77b715ed98c8a884aa5 profile=4d2631cca824431b7f95b8026f3356bf3919446596c29f897c691d922179f02e"},
        {"normal-minus-30",false,-30,"raster_um=560000,100000,710000,260000 px=1500x1600 dpi=254 seam=750 b=4024000000000000,0000000000000000,c0b4f00000000000,0000000000000000,4024000000000000,4059000000000000,0000000000000000,0000000000000000,3ff0000000000000 revision=68507a534286fb7444f1d3d56e0e7c933f4d334f900c3211c813967e474d183b profile=1e0ee1f6070850574e85529ef8299f1f82667b9d61fe9977ab25f9df350a0c65"},
        {"half-turn-5",true,5,"raster_um=560000,100000,745000,260000 px=1850x1600 dpi=254 seam=884 b=c024000000000000,0000000000000000,40c9868000000000,0000000000000000,c024000000000000,40b2cb0000000000,0000000000000000,0000000000000000,3ff0000000000000 revision=836106830bbc29aaf4e97f7cce2c53dd863405d460bd7931d48d64d96545c117 profile=98d5f46a97795b241873c3bc38ae37d93e2554677e04c9b73ed5c3d8eee26563"},
        {"half-turn-30",true,30,"raster_um=560000,100000,770000,260000 px=2100x1600 dpi=254 seam=1009 b=c024000000000000,0000000000000000,40ca038000000000,0000000000000000,c024000000000000,40b2cb0000000000,0000000000000000,0000000000000000,3ff0000000000000 revision=7b9b21d5c211dae3559e78ffe35999c88b3ff804ef25042eec10d26e37d7349b profile=0a4980a352483d8127e2d5a53f9a4eedec5cd4390072c42915005def52c7e884"},
        {"half-turn-60",true,60,"raster_um=560000,100000,800000,260000 px=2400x1600 dpi=254 seam=1159 b=c024000000000000,0000000000000000,40ca998000000000,0000000000000000,c024000000000000,40b2cb0000000000,0000000000000000,0000000000000000,3ff0000000000000 revision=faadee3eab906ef8a4ebaaabfc2127037af99bcbb4aa07762d10f3845cbd987d profile=5de6f03e766e6c91dd510ed05166cf00396e1694b39d75ceafdd84c27c92b928"},
    };
    const render::OutputRaster raster=ps::Raster(560000,100000,740000,260000,254);
    const rc::ProfileFit fit{0.1,0.3,50};
    for(const auto& scene:scenes){
        const auto profile=RigText(scene.turned);
        const auto parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
        auto active=MakeActive(std::string("frozen-")+scene.name,profile,scene.turned?MountOrientation::rotated_180:MountOrientation::normal,raster,TestRanges);
        const auto pose=PoseForShift(parameters.camera_b,scene.shift,scene.turned);
        const auto proposal=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),pose,fit,"{\"schema\":\"test-record\"}");
        CHECK(proposal.refusals.empty() && proposal.candidate);
        if(proposal.candidate){
            const auto actual=FrozenOf(*proposal.candidate);
            if(actual!=scene.frozen)std::cerr<<"FROZEN "<<scene.name<<" "<<actual<<'\n';
            CHECK(actual==scene.frozen);
        }
        std::error_code ignored;fs::remove_all(active.settings,ignored);
    }
    // Too far apart along the baseline (only 30 mm of the 160 are left): the creation check refuses, with its own sentence, and no other
    // reason comes with it.
    {
        const auto profile=RigText(false);
        const auto parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
        auto active=MakeActive("frozen-apart",profile,MountOrientation::normal,raster,TestRanges);
        const auto proposal=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),PoseForShift(parameters.camera_b,130.0,false),fit,"{}");
        CHECK(!proposal.candidate && proposal.refusals.size()==1 && proposal.refusals.front()==rc::Refusal::creation_check_failed && proposal.refusal_reason.empty());
        CHECK(proposal.detail.rfind("fixed composite creation v3: row 0: the seam and half the blend width inside B's cover (left) does not hold over the range",0)==0);
        CHECK(!proposal.display.target_cover_shortfall.present && proposal.display.has_new);   // the plan was whole; the check refused it
        std::error_code ignored;fs::remove_all(active.settings,ignored);
    }
}

// ---- Up and down: the rows that the target camera does not see ------------------------------------------------------------------
// The pose of B for a camera moved by `move_mm` along the sheet's y (positive is down on the drawing), found on the model.
cr::PoseParameters PoseForVertical(const render::CameraProjection& camera_b,double move_mm,bool turned){
    const cr::PoseModel model(camera_b);
    const render::Point x0{934,236};
    const auto target=Project(MatrixOf(camera_b),{x0.x,x0.y-move_mm});
    const auto at=[&](double ty){return Project(model.CameraHomography(cr::PoseParameters{0,0,0,0,ty,0}),x0).y-target.y;};
    double a=0,b=turned?-1:1;
    for(int i=0;i<6;++i){
        const double fa=at(a),fb=at(b);
        if(fa==fb)break;
        const double c=b-fb*(b-a)/(fb-fa);a=b;b=c;
    }
    return cr::PoseParameters{0,0,0,0,b,0};
}
std::string ReasonOf(const rc::Proposal& p,rc::Refusal r){return rc::RefusalReasonOf(p,r);}
bool HasRefusal(const rc::Proposal& p,rc::Refusal r){return std::find(p.refusals.begin(),p.refusals.end(),r)!=p.refusals.end();}

// The synthetic rig sees 10 px per mm and its sensors end at 481.2 mm of the sheet's y (4912 px, the first at 10 mm); the pixel pitch of the
// 254 DPI rasters below is 0.1 mm. The rows that B does not see below a raster that ends at `raster_bottom_mm` are what lies beyond B's
// edge once B has moved by `move_mm`: the expectation is this arithmetic, not a run of the code under test.
constexpr double kRigBottomMm=(4912.0-100.0)/10.0,kRigTopMm=-10.0,kPitchMm=0.1;
// The sensor of the synthetic rig in pixels (the D810's): the live view's scale against the stored frame is the view's size over these.
constexpr double kSensorWidthPx=7360.0,kSensorHeightPx=4912.0;
// The rig with B moved to the left so that B's right side is on the sheet, that right side (the normal mounting's; the half turn's is
// 0.1 mm short of it), and how far the creation check's range reaches beyond the
// last column of a raster near it: the smallest margin at which the parent passes the check, found once by running it (a value of this test).
constexpr double kRigMovedLeftMm=152.0,kRigRightMm=1302.0-kRigMovedLeftMm,kRightSideReachMm=2.25;
// How far apart the columns on which an end of B is measured can be, in mm of the drawing's y, at a turn of 1 degree.
constexpr double kColumnSlackMm=0.05;
// The answers around gate 1, up by 4 to 8 mm in steps of 0.5 mm, the same in both mountings (run once and written down; see VerticalFromPose).
constexpr const char* kGateOne="full,full,full,refused,refused,cut 65,cut 70,cut 75,cut 80";
// The smallest move to the right, in whole mm, at which the turn of the range loses the seam column at the top and the bottom rows of the
// tall raster below (run once and written down; see VerticalFromPose).
constexpr double kSpreadShiftMm=139.0;
// The rows at the bottom of the kept raster that B does not see at the wide search's pose of the pair moved up by 12 mm, in each mounting
// (run once and written down; see VerticalPair).
constexpr std::uint32_t kKeptRowsNormal=8,kKeptRowsHalfTurn=9;

// Where B's sensor ends on the drawing for a document-to-image matrix of the synthetic rig (a plane without a lens), worked out from the
// matrix and the sensor's size alone (not by the search of the code under test): the lowest y of the drawing at x whose image is inside the
// sensor's height, and the rightmost x at y whose image is inside its width. Either side of the sensor can be the one on the drawing's
// bottom (right) depending on the mounting: the larger of the two is.
double LowestY(const render::Matrix3& h,double x){
    const auto at=[&](double r){return (r*(h[6]*x+h[8])-h[3]*x-h[5])/(h[4]-r*h[7]);};
    return std::max(at(0.0),at(static_cast<double>(ps::kHeight)));
}
double RightmostX(const render::Matrix3& h,double y){
    const auto at=[&](double r){return (r*(h[7]*y+h[8])-h[1]*y-h[2])/(h[0]-r*h[6]);};
    return std::max(at(0.0),at(static_cast<double>(ps::kWidth)));
}
// How far B's lower (upper) end on the drawing's column x moved up (down) between two placements, in mm: what may be given up at the bottom
// (top) of the raster, the owner's decision 1.
double LowerEndMovedUpMm(const render::CameraProjection& camera_b,const cr::PoseParameters& pose,double x){
    const cr::PoseModel model(camera_b);
    return LowestY(model.CameraHomography(cr::PoseParameters{}),x)-LowestY(model.CameraHomography(pose),x);
}
// The new width of a raster whose kept rows span the drawing's y from top_mm to bottom_mm (the row centres at the ends): the right edge moves
// by how far the smallest of B's right side over those rows moved, in whole pixels of 0.1 mm.
long long WidthFollowingRightSide(const render::CameraProjection& camera_b,const cr::PoseParameters& pose,long long width,double top_mm,double bottom_mm){
    const cr::PoseModel model(camera_b);
    const auto before=model.CameraHomography(cr::PoseParameters{}),after=model.CameraHomography(pose);
    const double y0=top_mm+kPitchMm/2,y1=bottom_mm-kPitchMm/2;
    const double moved=std::min(RightmostX(after,y0),RightmostX(after,y1))-std::min(RightmostX(before,y0),RightmostX(before,y1));
    return width+std::llround(moved/kPitchMm);
}
bool SameRaster(const render::OutputRaster& a,const render::OutputRaster& b){
    return a.region_um.left==b.region_um.left && a.region_um.top==b.region_um.top && a.region_um.right==b.region_um.right && a.region_um.bottom==b.region_um.bottom &&
        a.dpi==b.dpi && a.width_pixels==b.width_pixels && a.height_pixels==b.height_pixels;
}
// The seam column of a raster on the drawing (mm), from its left edge and its pixel pitch.
double SeamXMm(const FixedCompositeConditionV3& c){return static_cast<double>(c.raster.region_um.left)/1000.0+(static_cast<double>(c.seam.column)+0.5)*(25.4/c.raster.dpi);}

void VerticalFromPose(){
    const rc::ProfileFit fit{0.1,0.3,50};
    for(const bool turned:{false,true}){
        const auto profile=RigText(turned);
        const auto orientation=turned?MountOrientation::rotated_180:MountOrientation::normal;
        // A raster near the lower edge of what the cameras see: it passes the creation check at the profile's own placement.
        const render::OutputRaster raster=ps::Raster(560000,300000,740000,470000,254);
        const auto parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
        auto active=MakeActive("vertical",profile,orientation,raster,TestRanges);
        const auto parent=BindFixedCompositeProfileV3(active.condition,profile,kHash);
        CHECK(rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),cr::PoseParameters{},fit,"{}").candidate.has_value());
        const auto from=[&](double move){return rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),PoseForVertical(parameters.camera_b,move,turned),fit,"{}");};

        // Up by a few mm, and by more: the rows at the bottom that B no longer sees are given up, by what B moved and no more (the owner's
        // decision 1). The parent's raster ends 11.2 mm above B's lower edge, less than the vertices of the check's range reach (about 16.5 mm),
        // so what B's move allows is what decides: the bottom edge moves up by the move, to within one row and never by more, and the new
        // raster keeps the parent's 11.2 mm below it. The top edge, the left, the width and the DPI stay, and the new raster is inside the old
        // one. The candidate's condition and its profile name the same raster.
        for(const double move:{-8.0,-12.0,-16.0,-24.0,-40.0}){
            const auto p=from(move);
            CHECK(p.candidate && p.refusals.empty() && !p.ready && p.display.has_new && !p.display.target_cover_shortfall.present);
            if(!p.candidate)continue;
            const auto& r=p.candidate->condition.raster;
            CHECK(r.region_um.top==raster.region_um.top && r.region_um.left==raster.region_um.left && r.region_um.right==raster.region_um.right && r.dpi==raster.dpi &&
                r.width_pixels==raster.width_pixels);
            CHECK(r.region_um.bottom<raster.region_um.bottom && r.height_pixels<raster.height_pixels && r.region_um.bottom>r.region_um.top);
            CHECK(!Throws([&]{render::ValidateOutputRaster(r);}));
            CHECK(SameRaster(r,p.candidate->binding.parameters.raster));
            const double bottom_mm=static_cast<double>(r.region_um.bottom)/1000.0;
            const double given_up=470.0-bottom_mm;
            CHECK(given_up<=-move+1e-9 && given_up>=-move-kPitchMm-1e-9);
            // What the screen and the report say: the height before and after, the bottom edge before and after, the top edge unchanged.
            const auto& d=p.display;
            CHECK(d.height_previous_px==raster.height_pixels && d.height_new_px==r.height_pixels && d.top_new_mm==d.top_previous_mm && d.bottom_new_mm<d.bottom_previous_mm);
            CheckNear(d.bottom_new_mm,bottom_mm,1e-9,"the bottom edge on the screen");
            CheckNear(d.motion.camera_motion_mm.y,move,0.2,"the move up is shown");
        }
        // Around gate 1: up by 0.5 mm at a time. While the check's own named conditions hold on the raster as it is, nothing is given up and the
        // check decides; past that, the rows are given up by the move. The sequence of answers is pinned (`full` = a candidate on the whole
        // raster, `refused` = creation-check-failed on the whole raster, `cut N` = a candidate N rows shorter).
        {
            std::string answers;
            for(int step=8;step<=16;++step){
                const double move=-0.5*step;
                const auto p=from(move);
                std::string answer;
                if(p.candidate && p.refusals.empty()){
                    const auto rows=static_cast<long long>(raster.height_pixels)-static_cast<long long>(p.candidate->condition.raster.height_pixels);
                    answer=rows==0?"full":"cut "+std::to_string(rows);
                    if(rows>0)CHECK(static_cast<double>(rows)*kPitchMm<=-move+1e-9 && static_cast<double>(rows)*kPitchMm>=-move-kPitchMm-1e-9);
                }else if(p.refusals.size()==1 && p.refusals.front()==rc::Refusal::creation_check_failed && p.display.has_new && p.display.height_new_px==raster.height_pixels)answer="refused";
                else answer="other";
                answers+=(answers.empty()?"":",")+answer;
            }
            const std::string expected=kGateOne;
            if(answers!=expected)std::cerr<<"GATE1 "<<(turned?"half-turn":"normal")<<" "<<answers<<'\n';
            Check(answers==expected,"the answers around gate 1");
        }
        // Moved to the left as well as up (the overlap grows): the rows are given up by the move up and the right edge follows the move to
        // the left. The seam column of the new raster lies left of the parent's, so nothing about the parent's column holds this back.
        {
            auto pose=PoseForShift(parameters.camera_b,-30.0,turned);pose.ty_mm=PoseForVertical(parameters.camera_b,-12.0,turned).ty_mm;
            const auto p=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),pose,fit,"{}");
            CHECK(p.candidate && p.refusals.empty());
            if(p.candidate){
                const auto& r=p.candidate->condition.raster;
                const double given_up=470.0-static_cast<double>(r.region_um.bottom)/1000.0;
                CHECK(r.region_um.top==raster.region_um.top && r.region_um.left==raster.region_um.left && given_up<=12.0+1e-9 && given_up>=12.0-kPitchMm-1e-9);
                CHECK(std::llabs(static_cast<long long>(r.width_pixels)-(static_cast<long long>(raster.width_pixels)-300))<=1);
                CHECK(SameRaster(r,p.candidate->binding.parameters.raster));
                CHECK(SeamXMm(p.candidate->condition)<SeamXMm(active.condition));
            }
        }
        // The rows are given up for B's move up or down and not for a position that is out of range: the seam that cannot be held at the edge
        // of the range is still refused by the check, with the check's own sentence, whether or not B also moved up.
        {
            auto pose=PoseForShift(parameters.camera_b,130.0,turned);pose.ty_mm=PoseForVertical(parameters.camera_b,-8.0,turned).ty_mm;
            const auto p=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),pose,fit,"{}");
            CHECK(!p.candidate && p.refusals.size()==1 && p.refusals.front()==rc::Refusal::creation_check_failed && !p.display.target_cover_shortfall.present);
            // Moved 100 mm apart and 8 mm up: the rows are given up by the 8 mm and no more, so the new raster keeps the parent's 11.2 mm below it
            // on the seam column. The seam is now 50 mm further from B's centre, where the turn and the height of the range move B's lower edge
            // further than at the parent's seam: the check refuses near the bottom, and the height is not traded for it.
            auto closer=PoseForShift(parameters.camera_b,100.0,turned);closer.ty_mm=PoseForVertical(parameters.camera_b,-8.0,turned).ty_mm;
            const auto q=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),closer,fit,"{}");
            if(q.candidate || q.refusals.size()!=1)std::cerr<<"apart and up: "<<q.detail<<'\n';
            CHECK(!q.candidate && q.refusals.size()==1 && q.refusals.front()==rc::Refusal::creation_check_failed && !q.display.target_cover_shortfall.present);
            CHECK(Contains(q.detail,"the seam and half the blend width inside B's cover (left) does not hold over the range"));
            CHECK(q.display.has_new && q.display.top_new_mm==q.display.top_previous_mm);
            const double given_up=470.0-q.display.bottom_new_mm;
            CHECK(given_up<=8.0+1e-9 && given_up>=8.0-kPitchMm-1e-9 && std::llabs(static_cast<long long>(q.display.width_new_px)-static_cast<long long>(raster.width_pixels)-1000)<=1);
        }
        // A turn of B by 1 degree and a move up, in both mountings the same answer: a candidate, its width what B's right side over the rows
        // that are kept gives (worked out from the matrices; B's turned lower side, which crosses those rows far right of the raster, does not
        // decide it, and it used to leave no width), its bottom edge moved up by how far B's lower end moved on the seam column (the move and
        // the turn's part of it), no more. Up by 8 mm the turn brings B's lower end on the seam column back down to 3 mm above where it was,
        // the check's named conditions hold and nothing is given up; up by 12 mm (7 mm on the seam column) the rows are given up by that.
        const auto turned_up=[&](const Active& on,const render::CameraProjection& camera_b,const render::OutputRaster& grid,double move,bool cut,const char* what){
            auto pose=PoseForVertical(camera_b,move,turned);pose.rz_deg=1.0;
            const auto p=rc::ProposeFromPose(MakeInputs(on,nullptr,nullptr),pose,fit,"{}");
            Check(p.candidate.has_value() && p.refusals.empty(),what);
            if(!p.candidate){std::cerr<<what<<": "<<p.detail<<'\n';return;}
            const auto& r=p.candidate->condition.raster;
            const double grid_bottom=static_cast<double>(grid.region_um.bottom)/1000.0,bottom_mm=static_cast<double>(r.region_um.bottom)/1000.0;
            const double allowed=LowerEndMovedUpMm(camera_b,pose,SeamXMm(on.condition));
            const double given_up=grid_bottom-bottom_mm;
            const auto width=WidthFollowingRightSide(camera_b,pose,grid.width_pixels,static_cast<double>(grid.region_um.top)/1000.0,bottom_mm);
            // The code measures the new end on the leftmost column the new seam can take, a few mm from the parent's: at a turn of 1 degree
            // that is a few hundredths of a mm, inside kColumnSlackMm.
            std::cerr<<what<<": given up "<<given_up<<" mm (allowed "<<allowed<<"), width "<<r.width_pixels<<" (expected "<<width<<")\n";
            Check(r.region_um.top==grid.region_um.top && r.region_um.left==grid.region_um.left && r.dpi==grid.dpi,what);
            if(cut)Check(given_up<=allowed+kColumnSlackMm && given_up>=allowed-kPitchMm-kColumnSlackMm,what);
            else Check(given_up==0 && allowed>0,what);
            Check(std::llabs(static_cast<long long>(r.width_pixels)-width)<=1,what);
            Check(SameRaster(r,p.candidate->binding.parameters.raster),what);
        };
        turned_up(active,parameters.camera_b,raster,-8.0,false,turned?"a turn and a move up by 8 mm, half turn":"a turn and a move up by 8 mm, normal");
        turned_up(active,parameters.camera_b,raster,-12.0,true,turned?"a turn and a move up by 12 mm, half turn":"a turn and a move up by 12 mm, normal");
        // The same with the parent's right edge near B's right side, so that B's right side is what the right edge follows: B is moved to
        // the left on the drawing (its right side has to be on the sheet), and the raster ends the check's reach and 1 mm short of it.
        {
            const auto moved_profile=RigTextMovedLeft(turned,kRigMovedLeftMm);
            const render::OutputRaster near_right=ps::Raster(560000,300000,static_cast<long long>(std::llround((kRigRightMm-kRightSideReachMm-1.0)*1000.0)),470000,254);
            const auto moved_parameters=RigProfileV2::Parse(moved_profile).ValidateCalibrationForEvaluation(near_right,render::Resampling::bilinear);
            auto close=MakeActive("vertical-near-right",moved_profile,orientation,near_right,TestRanges);
            CHECK(rc::ProposeFromPose(MakeInputs(close,nullptr,nullptr),cr::PoseParameters{},fit,"{}").candidate.has_value());   // the parent passes the check
            const char* what=turned?"a turn and a move up near B's right side, half turn":"a turn and a move up near B's right side, normal";
            auto pose=PoseForVertical(moved_parameters.camera_b,-12.0,turned);pose.rz_deg=1.0;   // past gate 1 on this raster
            const auto close_parent=BindFixedCompositeProfileV3(close.condition,moved_profile,kHash);
            const auto r=rc::ProposeRaster(close.condition,close_parent,pose,rc::RasterPlacement::follow_camera_b,rc::SeamPlacement::band_center);
            const double bottom_mm=static_cast<double>(r.region_um.bottom)/1000.0,given_up=470.0-bottom_mm;
            const double allowed=LowerEndMovedUpMm(moved_parameters.camera_b,pose,SeamXMm(close.condition));
            const auto width=WidthFollowingRightSide(moved_parameters.camera_b,pose,near_right.width_pixels,300.0,bottom_mm);
            std::cerr<<what<<": given up "<<given_up<<" mm (allowed "<<allowed<<"), width "<<near_right.width_pixels<<" -> "<<r.width_pixels<<" (expected "<<width<<")\n";
            // On this rig B's centre is nearer the seam and the vertices of the range reach less far there: the rows they hold (95 rows, 9.5 mm)
            // are fewer than B's move allows (9.66 mm), so they decide. Never more than the move.
            Check(r.region_um.top==near_right.region_um.top && given_up<=allowed+kColumnSlackMm && std::abs(given_up-9.5)<1e-9,what);
            Check(std::llabs(static_cast<long long>(r.width_pixels)-width)<=1,what);
            // The whole proposal: the check, which places the paper surface's origin on the new raster's middle row and holds the seam on the
            // candidate's own profile, finds a point of its range at which B's turned lower side ends B's cover right of the seam on a bottom
            // row. It refuses, and no more rows are given up for it (the vertices and the check differ by this; the check decides last).
            const auto p=rc::ProposeFromPose(MakeInputs(close,nullptr,nullptr),pose,fit,"{}");
            if(p.candidate || p.refusals.size()!=1)std::cerr<<what<<": "<<p.detail<<'\n';
            Check(!p.candidate && p.refusals.size()==1 && p.refusals.front()==rc::Refusal::creation_check_failed && p.display.has_new &&
                p.display.height_new_px==r.height_pixels && p.display.width_new_px==r.width_pixels,what);
            // Moved to the left by 30 mm and up by 40 mm, no turn: the right edge follows B's right side to the left (300 px), and the rows are
            // given up by the move up (40 mm on the seam column) to within one row and no more. The last column of the new raster, which A does
            // not see, is inside B's right side on the rows that are kept (worked out from B's matrix).
            {
                const char* named=turned?"left and far up near B's right side, half turn":"left and far up near B's right side, normal";
                auto left_up=PoseForShift(moved_parameters.camera_b,-30.0,turned);left_up.ty_mm=PoseForVertical(moved_parameters.camera_b,-40.0,turned).ty_mm;
                const auto q=rc::ProposeFromPose(MakeInputs(close,nullptr,nullptr),left_up,fit,"{}");
                if(!q.candidate || !q.refusals.empty())std::cerr<<named<<": "<<q.detail<<'\n';
                Check(q.candidate.has_value() && q.refusals.empty(),named);
                if(q.candidate){
                    const auto& got=q.candidate->condition.raster;
                    const double got_bottom=static_cast<double>(got.region_um.bottom)/1000.0,got_given_up=470.0-got_bottom;
                    const double got_allowed=LowerEndMovedUpMm(moved_parameters.camera_b,left_up,SeamXMm(close.condition));
                    const auto got_width=WidthFollowingRightSide(moved_parameters.camera_b,left_up,near_right.width_pixels,300.0,got_bottom);
                    std::cerr<<named<<": given up "<<got_given_up<<" mm (allowed "<<got_allowed<<"), width "<<near_right.width_pixels<<" -> "<<got.width_pixels<<" (expected "<<got_width<<")\n";
                    Check(got.region_um.top==near_right.region_um.top && got.region_um.left==near_right.region_um.left && got.dpi==near_right.dpi,named);
                    Check(got_given_up<=got_allowed+kColumnSlackMm && got_given_up>=got_allowed-kPitchMm-kColumnSlackMm && std::abs(got_allowed-40.0)<0.2,named);
                    Check(std::llabs(static_cast<long long>(got.width_pixels)-got_width)<=1 &&
                        std::llabs(static_cast<long long>(got.width_pixels)-(static_cast<long long>(near_right.width_pixels)-300))<=1,named);
                    const auto b_after=cr::PoseModel(moved_parameters.camera_b).CameraHomography(left_up);
                    const double last_column_mm=static_cast<double>(got.region_um.left)/1000.0+(static_cast<double>(got.width_pixels)-0.5)*kPitchMm;
                    Check(last_column_mm<RightmostX(b_after,300.0+kPitchMm/2) && last_column_mm<RightmostX(b_after,got_bottom-kPitchMm/2),named);
                    Check(SameRaster(got,q.candidate->binding.parameters.raster),named);
                }
            }
            std::error_code ignored_close;fs::remove_all(close.settings,ignored_close);
        }
        // Far away: no row at all.
        {
            const auto p=from(-200.0);
            const auto& s=p.display.target_cover_shortfall;
            CHECK(!p.candidate && p.refusals.size()==1 && p.refusals.front()==rc::Refusal::band_uncovered && ReasonOf(p,rc::Refusal::band_uncovered)=="all-rows");
            CHECK(s.present && s.all_rows && s.rows_top==raster.height_pixels && s.rows_bottom==raster.height_pixels);
            CheckNear(s.top_mm,static_cast<double>(raster.height_pixels)*kPitchMm,1e-9,"all rows in mm");
        }
        // Down is away from the lower edge: nothing is missing there.
        CHECK(from(8.0).candidate.has_value() && from(40.0).candidate.has_value());
        // `keep` does not change the raster, so the rows are missing in the same way.
        {
            auto in=MakeInputs(active,nullptr,nullptr);in.raster=rc::RasterPlacement::keep;
            const auto p=rc::ProposeFromPose(in,PoseForVertical(parameters.camera_b,-16.0,turned),fit,"{}");
            CHECK(!p.candidate && p.refusals.size()==1 && p.refusals.front()==rc::Refusal::band_uncovered && ReasonOf(p,rc::Refusal::band_uncovered)=="bottom" &&
                p.display.target_cover_shortfall.present && p.display.target_cover_shortfall.at_estimate);
        }
        std::error_code ignored;fs::remove_all(active.settings,ignored);
    }
    const auto profile=RigText(false);
    // The top edge: a raster whose first rows B stops seeing when it moves down. Both mountings: the bound on what is given up holds at the
    // top as it does at the bottom.
    for(const bool turned:{false,true}){
        const auto top_profile=RigText(turned);
        const render::OutputRaster raster=ps::Raster(560000,5000,740000,165000,254);
        const auto parameters=RigProfileV2::Parse(top_profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
        auto active=MakeActive("vertical-top",top_profile,turned?MountOrientation::rotated_180:MountOrientation::normal,raster,TestRanges);
        CHECK(rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),cr::PoseParameters{},fit,"{}").candidate.has_value());
        const auto p=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),PoseForVertical(parameters.camera_b,30.0,turned),fit,"{}");
        if(!p.candidate)std::cerr<<"top edge "<<(turned?"half turn":"normal")<<": "<<p.detail<<'\n';
        CHECK(p.candidate && p.refusals.empty() && !p.display.target_cover_shortfall.present);
        if(p.candidate){
            // The top edge moves down past the rows above B's upper edge and the reach of the range; the bottom edge stays.
            const auto& r=p.candidate->condition.raster;
            const double top_mm=static_cast<double>(r.region_um.top)/1000.0;
            CHECK(r.region_um.bottom==raster.region_um.bottom && r.region_um.left==raster.region_um.left && r.region_um.right==raster.region_um.right && r.width_pixels==raster.width_pixels);
            CHECK(r.region_um.top>raster.region_um.top && r.height_pixels<raster.height_pixels && !Throws([&]{render::ValidateOutputRaster(r);}));
            // B's upper edge moved down by 30 mm, past the parent's 15 mm above the raster: the top edge moves down by the move, to within one
            // row and never by more.
            const double given_up=top_mm-5.0;
            CHECK(given_up<=30.0+1e-9 && given_up>=30.0-kPitchMm-1e-9);
            CHECK(SameRaster(r,p.candidate->binding.parameters.raster));
            CHECK(p.display.top_new_mm>p.display.top_previous_mm && p.display.bottom_new_mm==p.display.bottom_previous_mm && p.display.height_new_px==r.height_pixels);
        }
        std::error_code ignored;fs::remove_all(active.settings,ignored);
    }
    // Spread too far apart on a tall raster with a wide range of turns: at the top and the bottom rows the turn of the range moves B's left side
    // further than its position does, so the seam column is lost there first while the middle row is still held at every vertex. B did not
    // move up or down, so no row is given up (the height is not traded for the spread): the check refuses on the whole raster, naming the turn.
    {
        const render::OutputRaster tall=ps::Raster(560000,20000,740000,450000,254);
        const auto parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(tall,render::Resampling::bilinear);
        const auto wide_turns=[](FixedCompositeConditionV3& c){TestRanges(c);c.registration.envelope.rotation_deg=3;};
        auto active=MakeActive("spread-tall",profile,MountOrientation::normal,tall,wide_turns);
        CHECK(rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),cr::PoseParameters{},fit,"{}").candidate.has_value());
        const auto p=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),PoseForShift(parameters.camera_b,kSpreadShiftMm,false),fit,"{}");
        if(p.candidate || p.refusals.size()!=1 || !Contains(p.detail,"the rotation is at the"))std::cerr<<"SPREAD "<<p.detail<<'\n';
        CHECK(!p.candidate && p.refusals.size()==1 && p.refusals.front()==rc::Refusal::creation_check_failed);
        CHECK(p.display.has_new && p.display.height_new_px==tall.height_pixels && p.display.top_new_mm==p.display.top_previous_mm && p.display.bottom_new_mm==p.display.bottom_previous_mm);
        CHECK(Contains(p.detail,"the seam column is not covered by both cameras when the rotation is at the"));
        std::error_code ignored;fs::remove_all(active.settings,ignored);
    }
    // Both edges: a raster taller than what the cameras see (it never passed the creation check; a pose is all this needs), B moved down by
    // 12 mm. Kept as it is, B misses the rows at the top and A and B the rows at the bottom. Following B, the top edge moves down by B's move
    // (the 10 mm above the raster that B saw before are kept above it), and the rows at the bottom, which B's move did not cost, are not given
    // up: the band is refused there alone.
    {
        const render::OutputRaster raster=ps::Raster(560000,0,740000,500000,254);
        const auto parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
        auto active=MakeActive("vertical-both",profile,MountOrientation::normal,raster,TestRanges);
        const auto pose=PoseForVertical(parameters.camera_b,12.0,false);
        {
            auto in=MakeInputs(active,nullptr,nullptr);in.raster=rc::RasterPlacement::keep;
            const auto p=rc::ProposeFromPose(in,pose,fit,"{}");
            const auto& s=p.display.target_cover_shortfall;
            CHECK(!p.candidate && p.refusals.size()==1 && p.refusals.front()==rc::Refusal::band_uncovered && ReasonOf(p,rc::Refusal::band_uncovered)=="top-and-bottom");
            CHECK(s.present && !s.all_rows);
            CheckNear(static_cast<double>(s.rows_top),(kRigTopMm+12.0)/kPitchMm,1.5,"the rows above what B sees");
            CheckNear(static_cast<double>(s.rows_bottom),(500.0-kRigBottomMm)/kPitchMm,1.5,"the rows below what A and B see");
        }
        {
            const auto parent=BindFixedCompositeProfileV3(active.condition,profile,kHash);
            const auto r=rc::ProposeRaster(active.condition,parent,pose,rc::RasterPlacement::follow_camera_b,rc::SeamPlacement::band_center);
            const double given_up=static_cast<double>(r.region_um.top)/1000.0;
            CHECK(given_up<=12.0+1e-9 && given_up>=12.0-kPitchMm-1e-9 && r.region_um.bottom==raster.region_um.bottom);
            const auto p=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),pose,fit,"{}");
            const auto& s=p.display.target_cover_shortfall;
            CHECK(!p.candidate && p.refusals.size()==1 && p.refusals.front()==rc::Refusal::band_uncovered && ReasonOf(p,rc::Refusal::band_uncovered)=="bottom");
            CHECK(s.present && !s.all_rows && s.rows_top==0);
            CheckNear(static_cast<double>(s.rows_bottom),(500.0-kRigBottomMm)/kPitchMm,1.5,"the rows below what A and B see, following B");
        }
        std::error_code ignored;fs::remove_all(active.settings,ignored);
    }
    // The edges are whole micrometres that are not outside the rows that are kept: the top is the ceiling and the bottom the floor of the rows'
    // extent (a DPI whose pixel is not a whole number of micrometres), and the height is the exact ceiling of what is left.
    {
        const render::OutputRaster raster=ps::Raster(560000,300000,740000,470000,180);
        const auto parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
        auto active=MakeActive("vertical-dpi",profile,MountOrientation::normal,raster,TestRanges);
        const auto parent=BindFixedCompositeProfileV3(active.condition,profile,kHash);
        const auto bottom_cut=rc::ProposeRaster(active.condition,parent,PoseForVertical(parameters.camera_b,-16.0,false),rc::RasterPlacement::follow_camera_b,rc::SeamPlacement::band_center);
        const auto top_cut=[&]{
            const render::OutputRaster tall=ps::Raster(560000,5000,740000,165000,180);
            auto upper=MakeActive("vertical-dpi-top",profile,MountOrientation::normal,tall,TestRanges);
            const auto upper_parent=BindFixedCompositeProfileV3(upper.condition,profile,kHash);
            const auto cut=rc::ProposeRaster(upper.condition,upper_parent,PoseForVertical(parameters.camera_b,30.0,false),rc::RasterPlacement::follow_camera_b,rc::SeamPlacement::band_center);
            std::error_code ignored_upper;fs::remove_all(upper.settings,ignored_upper);
            return cut;
        }();
        CHECK(bottom_cut.region_um.top==raster.region_um.top && bottom_cut.region_um.bottom<raster.region_um.bottom && !Throws([&]{render::ValidateOutputRaster(bottom_cut);}));
        {
            // The bottom is the floor of j rows, j being the new height.
            const std::int64_t extent=bottom_cut.region_um.bottom-bottom_cut.region_um.top;
            CHECK(extent==static_cast<std::int64_t>(bottom_cut.height_pixels)*25400/180);
        }
        CHECK(top_cut.region_um.top>5000 && top_cut.region_um.bottom==165000 && !Throws([&]{render::ValidateOutputRaster(top_cut);}));
        {
            // The top is the ceiling of k rows for the k that is just below it: k = floor(shift / pitch), shift = ceil(k pitch).
            const std::int64_t shift=top_cut.region_um.top-5000;
            const std::int64_t k=shift*180/25400;
            CHECK(k>0 && (k*25400+179)/180==shift);
        }
        std::error_code ignored;fs::remove_all(active.settings,ignored);
    }
    // The width that follows B's cover is gone: a different refusal, with no rows to count.
    {
        const render::OutputRaster raster=ps::Raster(560000,100000,740000,260000,254);
        const auto parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
        auto active=MakeActive("collapsed",profile,MountOrientation::normal,raster,TestRanges);
        const auto p=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),PoseForShift(parameters.camera_b,-190.0,false),fit,"{}");
        CHECK(!p.candidate && !p.ready && p.refusals.size()==1 && p.refusals.front()==rc::Refusal::range_collapsed && ReasonOf(p,rc::Refusal::range_collapsed)=="no-width");
        CHECK(!p.display.target_cover_shortfall.present && !p.display.has_new && p.display.has_motion);
        CHECK(!HasRefusal(p,rc::Refusal::no_overlap) && !HasRefusal(p,rc::Refusal::band_uncovered));
        // The first reason given for a refusal stays, and a refusal without one has none.
        CHECK(ReasonOf(p,rc::Refusal::no_overlap).empty() && ReasonOf(p,rc::Refusal::creation_check_failed).empty());
        std::error_code ignored;fs::remove_all(active.settings,ignored);
    }
    // The codes of the two new refusals, and that the old one is not one of them.
    CHECK(rc::RefusalCode(rc::Refusal::band_uncovered)=="band-uncovered" && rc::RefusalCode(rc::Refusal::range_collapsed)=="range-collapsed" && rc::RefusalCode(rc::Refusal::no_overlap)=="no-overlap");
}

// ---- The live view and the JPEG on a recalibration's own candidate ---------------------------------------------------------------
// The candidate of a pose moved up (its raster gave up rows at the bottom), read the way a sample composite reads it (SelectionOfCandidate),
// through the live C and through the JPEG's maker. At the capture's scale C's mapping of camera B is the maker's, bit for bit; at the live
// view's scale every point of C's grid is the JPEG's output at the same point of the drawing. The drawing's point of a grid pixel is worked
// out here from the candidate's raster (its edges and DPI) and the view's scale, not from the grid that the code under test made.
void CandidateLiveAndJpeg(){
    const rc::ProfileFit fit{0.1,0.3,50};
    // 1800 x 1100 samples: within the live grid's bound at the capture's scale (px::kFixedPreviewMaximumOutputPixels).
    const render::OutputRaster raster=ps::Raster(560000,360000,740000,470000,254);
    const std::vector<RegisteredMapping> mappings{
        RegisteredMapping{cr::PoseParameters{},{},std::nullopt},
        RegisteredMapping{cr::PoseParameters{0.15,-0.1,0.3,2.0,-1.5,0.4},{},std::nullopt},
        RegisteredMapping{cr::PoseParameters{},SurfacePlane{6.0,0.004,-0.002},std::nullopt},
        RegisteredMapping{cr::PoseParameters{0.15,-0.1,0.3,2.0,-1.5,0.4},SurfacePlane{9.0,0.005,-0.003},std::nullopt},
        RegisteredMapping{cr::PoseParameters{0,0,0.3,3.0,-2.0,0},{},std::nullopt}};   // a hand step: in the plane only (a turn, a move across, a move along)
    const std::vector<std::pair<unsigned,unsigned>> views{{640,427},{400,267},{640,400}};
    for(const bool turned:{false,true}){
        const char* what=turned?"the live view and the JPEG on a candidate, half turn":"the live view and the JPEG on a candidate, normal";
        const auto profile=RigText(turned);
        const auto orientation=turned?MountOrientation::rotated_180:MountOrientation::normal;
        const auto parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
        auto active=MakeActive("live-jpeg",profile,orientation,raster,TestRanges);
        const auto p=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),PoseForVertical(parameters.camera_b,-12.0,turned),fit,"{}");
        if(!p.candidate)std::cerr<<what<<": "<<p.detail<<'\n';
        Check(p.candidate.has_value() && p.refusals.empty(),what);
        const auto selection=p.candidate?rc::SelectionOfCandidate(*p.candidate):FixedCompositeSelection{};
        const auto* v3=selection.loaded?std::get_if<LoadedFixedCompositeConditionV3>(&*selection.loaded):nullptr;
        Check(v3!=nullptr,what);
        if(!v3){std::error_code ignored;fs::remove_all(active.settings,ignored);continue;}
        const auto& r=v3->condition.raster;
        const auto& rendered=v3->profile.parameters;
        const auto seam=v3->condition.seam.column;
        // The candidate gave up rows at the bottom only; its edges are whole rows of 0.1 mm.
        Check(r.region_um.top==raster.region_um.top && r.region_um.bottom<raster.region_um.bottom && r.height_pixels<raster.height_pixels &&
            (r.region_um.bottom-r.region_um.top)%100==0 && SameRaster(r,rendered.raster),what);
        const cr::PoseModel model(rendered.camera_b);
        // At the capture's scale: every row, every fifth column.
        {
            const auto grid=px::MakeFixedPreviewGrid(r,1.0);
            Check(grid.width==r.width_pixels && grid.height==r.height_pixels,what);
            const RegisteredMapping fixed{cr::PoseParameters{},{},std::nullopt};
            const px::LiveRegistrationContext context(rendered,r,seam,grid,synthetic_live_view_maps::NominalD810Maps(7360,4912).camera_b,7360,4912,false,fixed);
            for(const auto& mapping:mappings){
                const auto mine=px::LiveViewRegisteredOutputToCamera(context,mapping);
                const auto theirs=RegisteredDocumentOutputToCamera(r,rendered.camera_a,rendered.camera_b,model,mapping,seam);
                bool same=true;long long n=0;
                for(std::uint32_t y=0;y<grid.height;++y)for(std::uint32_t x=0;x<grid.width;x+=5){
                    render::Point a{},b{};
                    const bool oa=mine({double(x),double(y)},a),ob=theirs({double(x),double(y)},b);
                    same=same && oa==ob && (!oa || (a.x==b.x && a.y==b.y));++n;
                }
                Check(same && n==static_cast<long long>(grid.height)*((grid.width+4)/5),what);
            }
        }
        // At the live view's scale: every point of C's grid, none passed over.
        for(const auto& view:views){
            const auto plan=px::PlanFixedPreviewV3(*v3,orientation,view.first,view.second);
            Check(!plan.skip && plan.live!=nullptr,what);
            if(plan.skip || !plan.live)continue;
            // The scale of the live view against the stored frame is the view's size over the sensor's, worked out here and not read from the plan.
            Check(plan.scale_x==static_cast<double>(view.first)/kSensorWidthPx && plan.scale_y==static_cast<double>(view.second)/kSensorHeightPx,what);
            const double s=plan.scale_x,pitch_jpeg=25.4/static_cast<double>(r.dpi),pitch_live=pitch_jpeg/s;
            const double left=static_cast<double>(r.region_um.left)/1000.0,top=static_cast<double>(r.region_um.top)/1000.0;
            for(const auto& mapping:{mappings[1],mappings[3]}){
                const auto mine=px::LiveViewRegisteredOutputToCamera(*plan.live,mapping);
                const auto jpeg=RegisteredDocumentOutputToCamera(r,rendered.camera_a,rendered.camera_b,model,mapping,seam);
                double worst=0;long long n=0,picked=0;
                for(std::uint32_t y=0;y<plan.output_height;++y)for(std::uint32_t x=0;x<plan.output_width;++x){
                    ++picked;
                    const render::Point drawing{left+(x+.5)*pitch_live,top+(y+.5)*pitch_live};
                    const render::Point at{(drawing.x-left)/pitch_jpeg-.5,(drawing.y-top)/pitch_jpeg-.5};
                    render::Point raw{},live{};
                    if(!jpeg(at,raw) || !mine({double(x),double(y)},live))continue;
                    render::Point want{raw.x*s,raw.y*plan.scale_y};
                    if(turned)want={(view.first-1.0)-want.x,(view.second-1.0)-want.y};
                    worst=std::max(worst,std::hypot(want.x-live.x,want.y-live.y));++n;
                }
                if(worst>=1e-6 || n!=picked)std::cerr<<what<<": view "<<view.first<<"x"<<view.second<<" worst "<<worst<<" px, compared "<<n<<" of "<<picked<<'\n';
                Check(n==picked && picked==static_cast<long long>(plan.output_width)*plan.output_height && picked>0 && worst<1e-6,what);
            }
        }
        std::error_code ignored;fs::remove_all(active.settings,ignored);
    }
}

// ---- Section 4. The whole path on rendered pairs -------------------------------------------------------------------------------
// The paper is a generated texture over the sheet (value noise of three scales, no repeat), seen by both cameras through their true
// mappings; the stored frames are the full sensor size (7360 x 4912) that the profile fixes. Nothing here uses the code under test.
struct Texture {
    static constexpr double kLeft=-30,kTop=-30;
    struct Octave {double spacing,amplitude;int columns,rows;std::vector<float> nodes;};
    std::vector<Octave> octaves;
    explicit Texture(std::uint64_t seed){
        const double widths[]{10.0,4.0,1.6};const double amplitudes[]{70.0,55.0,45.0};
        std::uint64_t state=seed;
        const auto next=[&]{state+=0x9e3779b97f4a7c15ull;std::uint64_t z=state;z=(z^(z>>30))*0xbf58476d1ce4e5b9ull;z=(z^(z>>27))*0x94d049bb133111ebull;z^=z>>31;return z;};
        for(int k=0;k<3;++k){
            Octave o{widths[k],amplitudes[k],static_cast<int>(1400/widths[k])+3,static_cast<int>(560/widths[k])+3,{}};
            o.nodes.resize(static_cast<std::size_t>(o.columns)*static_cast<std::size_t>(o.rows));
            for(auto& v:o.nodes)v=static_cast<float>(static_cast<double>(next()>>11)/9007199254740992.0*2.0-1.0);
            octaves.push_back(std::move(o));
        }
    }
    [[nodiscard]] double operator()(double x,double y) const {
        double value=128;
        for(const auto& o:octaves){
            const double gx=(x-kLeft)/o.spacing,gy=(y-kTop)/o.spacing;
            const double fx=std::floor(gx),fy=std::floor(gy);
            const int ix=std::clamp(static_cast<int>(fx),0,o.columns-2),iy=std::clamp(static_cast<int>(fy),0,o.rows-2);
            const double tx=std::clamp(gx-ix,0.0,1.0),ty=std::clamp(gy-iy,0.0,1.0);
            const double sx=tx*tx*(3-2*tx),sy=ty*ty*(3-2*ty);
            const auto node=[&](int cx,int cy){return static_cast<double>(o.nodes[static_cast<std::size_t>(cy)*static_cast<std::size_t>(o.columns)+static_cast<std::size_t>(cx)]);};
            const double top=node(ix,iy)*(1-sx)+node(ix+1,iy)*sx,bottom=node(ix,iy+1)*(1-sx)+node(ix+1,iy+1)*sx;
            value+=o.amplitude*(top*(1-sy)+bottom*sy);
        }
        return value;
    }
};

// The stored frame of a camera whose true document-to-image matrix is h, over the paper.
render::BgrImage RenderFrame(const render::Matrix3& h,const std::function<double(double,double)>& paper){
    render::BgrImage image{ps::kWidth,ps::kHeight,std::vector<std::uint8_t>(static_cast<std::size_t>(ps::kWidth)*ps::kHeight*3)};
    const auto inverse=render::Invert(h);
    const unsigned workers=4;
    std::vector<std::thread> threads;
    for(unsigned w=0;w<workers;++w)threads.emplace_back([&,w]{
        for(unsigned v=w;v<ps::kHeight;v+=workers)
            for(unsigned u=0;u<ps::kWidth;++u){
                render::Point sheet{};
                const auto value=render::TryTransform(inverse,{static_cast<double>(u),static_cast<double>(v)},sheet)?paper(sheet.x,sheet.y):128.0;
                const auto byte=static_cast<std::uint8_t>(std::clamp(std::lround(value),0L,255L));
                auto* at=&image.bgr[(static_cast<std::size_t>(v)*ps::kWidth+u)*3];
                at[0]=at[1]=at[2]=byte;
            }
    });
    for(auto& t:threads)t.join();
    return image;
}
render::Matrix3 Multiply(const render::Matrix3& a,const render::Matrix3& b){
    render::Matrix3 r{};
    for(int i=0;i<3;++i)for(int j=0;j<3;++j)for(int k=0;k<3;++k)r[static_cast<std::size_t>(3*i+j)]+=a[static_cast<std::size_t>(3*i+k)]*b[static_cast<std::size_t>(3*k+j)];
    return r;
}

struct Case {
    std::string name;
    double shift_mm;          // B moved apart along the sheet's x
    double rotation_deg;      // B turned about its optical axis
    double scale_error;       // the true lens against the profile's nominal one: the image scale about the principal point
    bool turned;              // the rig mounted a half turn
    double shift_y_mm{};      // B moved along the sheet's y (positive is down on the drawing)
};
// The true document-to-image matrices of the two cameras for a case. The profile has the nominal ones.
struct Truth {render::Matrix3 a,b;};
Truth TruthOf(const Case& c){
    const render::Matrix3 a0=c.turned?render::Matrix3{-10,0,7359-100.0,0,-10,4911-100.0,0,0,1}:render::Matrix3{10,0,100,0,10,100,0,0,1};
    const render::Matrix3 b0=c.turned?render::Matrix3{-10,0,7359+5660.0,0,-10,4911-100.0,0,0,1}:render::Matrix3{10,0,-5660,0,10,100,0,0,1};
    // B moved by `shift`: the feature at X is seen where X - shift was seen; turned about the axis by the angle: about the middle of its view.
    const double t=c.rotation_deg*std::numbers::pi/180,cx=934.0,cy=236.0;
    const render::Matrix3 move{1,0,-c.shift_mm,0,1,-c.shift_y_mm,0,0,1};
    const render::Matrix3 to{1,0,-cx,0,1,-cy,0,0,1},from{1,0,cx,0,1,cy,0,0,1},turn{std::cos(t),-std::sin(t),0,std::sin(t),std::cos(t),0,0,0,1};
    const auto document=Multiply(from,Multiply(turn,Multiply(to,move)));
    Truth truth{a0,Multiply(b0,document)};
    if(c.scale_error!=0){
        const double s=1+c.scale_error,px=3679.5,py=2455.5;
        const render::Matrix3 lens{s,0,px*(1-s),0,s,py*(1-s),0,0,1};
        truth.a=Multiply(lens,truth.a);truth.b=Multiply(lens,truth.b);
    }
    return truth;
}
// How far B's pixel for an output point is from the pixel that truly shows what A shows there (camera B's pixels): the seam's misalignment
// if the composite were made with `b_baked` and no per-capture estimate.
double AlignmentError(const render::Matrix3& a_nominal,const render::Matrix3& b_baked,const Truth& truth,render::Point x){
    const auto pixel_a=Project(a_nominal,x);
    const auto scene=Project(render::Invert(truth.a),pixel_a);
    const auto want=Project(truth.b,scene),have=Project(b_baked,x);
    return std::hypot(have.x-want.x,have.y-want.y);
}
double WorstAlignment(const render::Matrix3& a_nominal,const render::Matrix3& b_baked,const Truth& truth,double left_mm,double right_mm){
    double worst=0;
    for(double x=left_mm;x<=right_mm;x+=(right_mm-left_mm)/12)for(const double y:{110.0,160.0,210.0,255.0})worst=std::max(worst,AlignmentError(a_nominal,b_baked,truth,{x,y}));
    return worst;
}
bool SectionWanted(const std::string& name){
    char* value=nullptr;size_t length=0;
    if(_dupenv_s(&value,&length,"A0_RECAL_SECTIONS")!=0 || value==nullptr)return true;
    const std::string list(value);std::free(value);
    return list.empty() || ("," + list + ",").find("," + name + ",")!=std::string::npos;
}
bool CaseWanted(const std::string& name){
    char* value=nullptr;size_t length=0;
    if(_dupenv_s(&value,&length,"A0_RECAL_CASES")!=0 || value==nullptr)return true;
    const std::string list(value);std::free(value);
    return list.empty() || ("," + list + ",").find("," + name + ",")!=std::string::npos;
}
// Says on stderr when a variable narrows the run: sections or cases that are left out are otherwise skipped without a word.
void NoteNarrowedRun(){
    for(const char* variable:{"A0_RECAL_SECTIONS","A0_RECAL_CASES"}){
        char* value=nullptr;size_t length=0;
        if(_dupenv_s(&value,&length,variable)!=0 || value==nullptr)continue;
        const std::string list(value);std::free(value);
        if(!list.empty())std::cerr<<"narrowed run: "<<variable<<"="<<list<<"\n";
    }
}

void Pipeline(){
    const Texture texture(7919317);
    const std::function<double(double,double)> paper=[&](double x,double y){return texture(x,y);};
    const render::OutputRaster raster=ps::Raster(560000,100000,740000,260000,254);
    const Case cases[]{
        {"shift-5",5,0,0,false},
        {"shift-30",30,0,0,false},
        {"shift-60",60,0,0,false},
        {"shift-30-turn",30,0.5,0,false},
        {"shift-30-nominal-k",30,0,0.003,false},
        {"shift-30-mount-half-turn",30,0,0,true},
    };
    for(const auto& c:cases){
        if(!CaseWanted(c.name))continue;
        const auto began=std::chrono::steady_clock::now();
        const auto profile=RigText(c.turned);
        const auto orientation=c.turned?MountOrientation::rotated_180:MountOrientation::normal;
        auto active=MakeActive("pipeline-"+c.name,profile,orientation,raster,TestRanges);
        const auto truth=TruthOf(c);
        const auto image_a=RenderFrame(truth.a,paper);
        const auto image_b=RenderFrame(truth.b,paper);
        const double rendered=std::chrono::duration<double>(std::chrono::steady_clock::now()-began).count();
        auto in=MakeInputs(active,&image_a,&image_b);
        std::vector<std::string> stages;
        in.progress=[&](rc::Stage s){stages.emplace_back(rc::StageCode(s));};
        const auto proposal=rc::ProposeRecalibration(in);
        const double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-began).count();
        std::cerr<<c.name<<": ready="<<proposal.ready<<" rendered "<<rendered<<" s, whole "<<seconds<<" s; wide "<<proposal.wide.determined<<" ["<<proposal.wide.reason<<"] rms "
            <<proposal.wide.residual_rms_mm<<" mm; estimate "<<cr::RegistrationStateCode(proposal.estimate.state)<<"; verification seam "<<proposal.verification.seam_displacement_px
            <<" px (line "<<proposal.verification.limit_px<<"), pose-only "<<proposal.verification.seam_displacement_pose_only_px<<"; refusals";
        for(const auto r:proposal.refusals)std::cerr<<' '<<rc::RefusalCode(r);
        std::cerr<<" detail: "<<proposal.detail<<'\n';
        {
            const auto& d=proposal.estimate.diagnostics;
            std::cerr<<c.name<<": wide pose tx "<<proposal.wide.pose.tx_mm<<" ty "<<proposal.wide.pose.ty_mm<<" rz "<<proposal.wide.pose.rz_deg<<" correspondences "<<proposal.wide.correspondences
                <<"; coarse blocks "<<d.coarse_blocks.size()<<" unique "<<d.unique_blocks<<" consistent "<<d.consistent_blocks<<" gate points "<<d.gate_points<<" points "<<d.points
                <<" outer "<<d.outer_iterations<<" radius "<<d.coarse_radius_x_px<<","<<d.coarse_radius_y_px<<" has_coarse_pose "<<d.coarse_pose.has_value()<<'\n';
        }
        CHECK(proposal.wide.determined);
        CHECK(proposal.ready && proposal.refusals.empty() && proposal.candidate);
        CHECK(stages.size()==5 && stages.front()=="wide-search" && stages.back()=="verify");
        if(!proposal.candidate){std::error_code ignored;fs::remove_all(active.settings,ignored);continue;}
        const auto& cand=*proposal.candidate;
        // The new profile puts B where the pair says it is: the seam is aligned where the pair shows both cameras.
        const auto parent_parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
        const auto a_nominal=MatrixOf(parent_parameters.camera_a);
        const auto baked=MatrixOf(cand.binding.parameters.camera_b);
        const auto parent_b=MatrixOf(parent_parameters.camera_b);
        const double left_edge=626.0;
        const double before=WorstAlignment(a_nominal,parent_b,truth,left_edge,700.0);
        const double after=WorstAlignment(a_nominal,baked,truth,left_edge,700.0);
        std::cerr<<c.name<<": seam misalignment before "<<before<<" px, after "<<after<<" px; pose "<<proposal.pose.tx_mm<<" "<<proposal.pose.ty_mm<<" "<<proposal.pose.rz_deg<<" ("
            <<proposal.pose.rx_deg<<" "<<proposal.pose.ry_deg<<" "<<proposal.pose.tz_percent<<"); fit "<<proposal.fit.rms_px<<" px; overlap "<<proposal.display.narrowest_overlap_mm
            <<" mm; edge distance "<<proposal.display.edge_share_a<<" / "<<proposal.display.edge_share_b<<'\n';
        CHECK(after<=0.5);
        CHECK(before>after);
        CHECK(cand.condition.revision.change.kind==FixedCompositeRevisionKind::recalibrated && cand.condition.revision.change.report_sha256==proposal.estimate_record_sha256);
        // The record of the estimate: the schema, the pair, the parent, what the fit left, and no path.
        const auto record=Tree(proposal.estimate_record_text);
        CHECK(At(record,"schema").string==std::string(rc::kEstimateRecordSchema) && At(record,"pairId").string=="pair-0042");
        CHECK(At(At(record,"parent"),"revisionSha256").string==active.sha256 && At(At(record,"parent"),"reanchoredBefore").boolean==false);
        CHECK(At(At(record,"estimate"),"state").string=="verified" && At(At(record,"estimate"),"informationConditionNumber").kind==json::JsonKind::number);
        // No path in any form: a drive letter with either slash, the head of a UNC path (two backslashes, which a JSON text keeps escaped),
        // a home folder, and the file name of an original.
        for(const char* path_form:{":\\",":/","\\\\","/Users","original.jpg"})CHECK(proposal.estimate_record_text.find(path_form)==std::string::npos);
        {
            // The cameras are named by their roles and by their aliases; the writer takes the aliases from the roles' constants.
            const std::string reference(rc::kReferenceCamera),target(rc::kTargetCamera);
            CHECK(At(record,"referenceCamera").string==reference && At(record,"targetCamera").string==target);
            CHECK(reference=="CAM-A" && target=="CAM-B");
            const auto& originals=At(record,"originalSha256");
            CHECK(originals.kind==json::JsonKind::object && originals.object.size()==2 && originals.object.count(reference)==1 && originals.object.count(target)==1);
            CHECK(At(originals,reference.c_str()).string==in.original_a_sha256 && At(originals,target.c_str()).string==in.original_b_sha256);
            const auto& residual=At(At(record,"estimate"),"targetResidualPx");
            CHECK(residual.kind==json::JsonKind::object && residual.object.count("rms")==1 && residual.object.count("max")==1 && residual.object.count("points")==1);
            // The shape as written: the roles after the time, the hashes in the alias order, and no field that names a camera by a letter.
            const auto& text=proposal.estimate_record_text;
            CHECK(text.find("\"measuredAt\":\"2000-01-01T00:00:00Z\",\"referenceCamera\":\"CAM-A\",\"targetCamera\":\"CAM-B\",\"originalSha256\":{\"CAM-A\":\""+std::string(64,'1')+
                "\",\"CAM-B\":\""+std::string(64,'2')+"\"},\"parent\":")!=std::string::npos);
            for(const char* old:{"\"inputs\"","cameraASha256","cameraBSha256","cameraBResidualPx"})CHECK(text.find(old)==std::string::npos);
            // What the record says is what the computation did: the target's input hash is the one the new profile names, the reference's block is the parent's.
            const auto new_profile=Tree(cand.profile_bytes);
            const auto old_profile=Tree(profile);
            const auto& new_inputs=At(At(new_profile,"calibration"),"inputSha256");
            const auto& old_inputs=At(At(old_profile,"calibration"),"inputSha256");
            CHECK(At(new_inputs,target.c_str()).string==At(originals,target.c_str()).string);
            CHECK(At(new_inputs,reference.c_str()).string==At(old_inputs,reference.c_str()).string);
            // The residual that the record gives for the target camera is the fit that the new profile keeps for it (both are written in the same notation).
            const auto& kept=At(At(At(new_profile,"calibration"),"fitResidualPixels"),target.c_str());
            const auto number=[](const json::JsonValue& v){return std::strtod(v.string.c_str(),nullptr);};
            CHECK(At(residual,"rms").kind==json::JsonKind::number && At(kept,"rms").kind==json::JsonKind::number && number(At(residual,"rms"))==number(At(kept,"rms")));
            CHECK(At(residual,"max").kind==json::JsonKind::number && At(kept,"max").kind==json::JsonKind::number && number(At(residual,"max"))==number(At(kept,"max")));
        }
        CHECK(proposal.verification.performed && proposal.verification.passed && proposal.verification.seam_displacement_px<=proposal.verification.limit_px);
        // What the writer would do: the profile copy, then the revision; the chain reads, and the revision in force is the candidate.
        CHECK(CopyFixedCompositeProfile(active.settings,cand.profile_bytes,kHash)==cand.profile_name);
        WriteFixedCompositeConditionV3(active.settings/std::string(kFixedCompositeRevisionFolderName),cand.condition);
        const auto now_active=LoadActiveFixedCompositeRevisionV3(active.settings/std::string(kFixedCompositeRevisionFolderName),kHash);
        CHECK(now_active && now_active->file_sha256==cand.sha256 && now_active->condition.revision.sequence==2);
        CHECK(ReadAll(active.settings/active.condition.source.profile_file)==profile);   // the old profile is where it was
        // The result does not depend on the thread count: one thread gives the same bytes.
        if(c.name=="shift-30"){
            auto single=in;single.thread_count=1;single.progress=nullptr;
            const auto again=rc::ProposeRecalibration(single);
            CHECK(again.ready && again.candidate && again.candidate->text==cand.text && again.candidate->profile_bytes==cand.profile_bytes &&
                again.estimate_record_text==proposal.estimate_record_text);
        }
        // The verification sees a profile that does not fit the pair: the same candidate against a pair whose B is 3 mm elsewhere (inside the
        // range, so the estimate is trusted) leaves the seam far from nothing, and does not pass.
        if(c.name=="shift-30"){
            const Truth elsewhere=TruthOf(Case{"elsewhere",33,0,0,false});
            const auto other_b=RenderFrame(elsewhere.b,paper);
            auto other=in;other.camera_b=&other_b;other.progress=nullptr;
            const auto verification=rc::VerifyCandidate(other,cand);
            std::cerr<<"mismatched pair: state "<<cr::RegistrationStateCode(verification.state)<<" displacement "<<verification.seam_displacement_px<<" px (line "<<verification.limit_px<<")\n";
            CHECK(verification.performed && !verification.passed);
            CHECK(verification.state!=cr::RegistrationState::verified || verification.seam_displacement_px>verification.limit_px);
        }
        std::error_code ignored;fs::remove_all(active.settings,ignored);
    }
}

// A pair on which B moved up, with a raster near the lower edge of what the cameras see. The wide search finds the move; the raster that
// follows B's cover gives up the rows at the bottom that B no longer sees (it used to stop at "no overlap"), the fine stage runs on the rows
// that are left, and the candidate is made, checked and verified on them. Both mountings: the same physical move up is up on the drawing.
void VerticalPair(){
    const Texture texture(7919317);
    const std::function<double(double,double)> paper=[&](double x,double y){return texture(x,y);};
    const render::OutputRaster raster=ps::Raster(560000,300000,740000,470000,254);
    for(const bool turned:{false,true}){
        const Case c{turned?"vertical-up-12-turn":"vertical-up-12",0,0,0,turned,-12.0};
        if(!CaseWanted(c.name))continue;
        const auto profile=RigText(turned);
        auto active=MakeActive("pipeline-"+c.name,profile,turned?MountOrientation::rotated_180:MountOrientation::normal,raster,TestRanges);
        const auto truth=TruthOf(c);
        const auto image_a=RenderFrame(truth.a,paper);
        const auto image_b=RenderFrame(truth.b,paper);
        auto in=MakeInputs(active,&image_a,&image_b);
        std::vector<std::string> stages;
        in.progress=[&](rc::Stage s){stages.emplace_back(rc::StageCode(s));};
        const auto p=rc::ProposeRecalibration(in);
        CHECK(p.wide_performed && p.wide.determined && p.wide.reason.empty() && p.wide.tiles_agreed>0 && p.wide.correspondences>0);
        CHECK(p.ready && p.refusals.empty() && p.candidate && p.verification.performed && p.verification.passed);
        CHECK(stages.size()==5 && stages.front()=="wide-search" && stages.back()=="verify");
        // The raster of the fine stage and the candidate's both gave up rows at the bottom and kept the top, the left and the DPI.
        // Each gives up no more than B's lower end on the seam column moved at the pose it was chosen at (the wide search's, the fine stage's),
        // to within one row: B moved up by 12 mm, so about 12 mm (it used to be about 17 mm, the reach of the range's vertices).
        const auto parent_parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
        const auto given_up_within=[&](const render::OutputRaster& r,const cr::PoseParameters& pose,const char* what){
            const double given_up=470.0-static_cast<double>(r.region_um.bottom)/1000.0;
            const double allowed=LowerEndMovedUpMm(parent_parameters.camera_b,pose,SeamXMm(active.condition));
            std::cerr<<c.name<<": "<<what<<" gives up "<<given_up<<" mm, B's lower end moved up "<<allowed<<" mm, height "<<r.height_pixels<<" rows\n";
            Check(given_up<=allowed+kColumnSlackMm && given_up>=allowed-kPitchMm-kColumnSlackMm,what);
        };
        CHECK(p.fine_raster.has_value());
        if(p.fine_raster){
            CHECK(p.fine_raster->region_um.top==raster.region_um.top && p.fine_raster->region_um.bottom<raster.region_um.bottom && p.fine_raster->height_pixels<raster.height_pixels);
            CHECK(p.fine_raster->region_um.left==raster.region_um.left && p.fine_raster->dpi==raster.dpi);
            given_up_within(*p.fine_raster,p.wide.pose,"the fine stage's raster");
        }
        const auto& d=p.display;
        CHECK(d.has_new && d.has_start_motion && d.has_motion && !d.target_cover_shortfall.present);
        CHECK(d.height_previous_px==raster.height_pixels && d.height_new_px<d.height_previous_px && d.bottom_new_mm<d.bottom_previous_mm && d.top_new_mm==d.top_previous_mm);
        CheckNear(d.top_previous_mm,300.0,1e-9,"the raster's top edge");
        CheckNear(d.bottom_previous_mm,470.0,1e-9,"the raster's bottom edge");
        CheckNear(d.start_motion.camera_motion_mm.y,-12.0,2.0,"the wide search saw B up");
        CheckNear(d.motion.camera_motion_mm.y,-12.0,1.0,"the fine stage saw B up");
        CheckNear(d.motion.camera_motion_mm.x,0.0,1.0,"and not to the side");
        if(p.candidate){
            const auto& cand=*p.candidate;const auto& r=cand.condition.raster;
            CHECK(r.region_um.top==raster.region_um.top && r.region_um.bottom<raster.region_um.bottom && r.height_pixels==d.height_new_px && r.width_pixels==raster.width_pixels);
            given_up_within(r,p.pose,"the candidate's raster");
            CheckNear(470.0-static_cast<double>(r.region_um.bottom)/1000.0,12.0,0.2,"the candidate gives up about the 12 mm that B moved up");
            CHECK(SameRaster(r,cand.binding.parameters.raster));
            // The new profile puts B where the pair says it is: the seam is aligned over the rows that are kept.
            const auto a_nominal=MatrixOf(parent_parameters.camera_a);
            const auto baked=MatrixOf(cand.binding.parameters.camera_b);
            const double bottom_mm=static_cast<double>(r.region_um.bottom)/1000.0;
            double after=0,before=0;
            for(double x=626.0;x<=700.0;x+=74.0/12)for(const double y:{320.0,380.0,bottom_mm-10.0}){
                after=std::max(after,AlignmentError(a_nominal,baked,truth,{x,y}));
                before=std::max(before,AlignmentError(a_nominal,MatrixOf(parent_parameters.camera_b),truth,{x,y}));
            }
            CHECK(after<=0.5 && before>after);
            // The condition says what the screen says: the log line of the raster's change would carry these four numbers.
            CHECK(cand.condition.seam.column==FixedCompositeProvisionalSeamColumn(cand.binding.parameters));
        }
        // The same pair with the raster kept (`keep`): at the wide search's pose the rows at the bottom of the parent's raster are below B's
        // lower edge, so the band is refused at the start pose, before the fine stage runs. The number of rows is pinned (run once and written
        // down); it is what B's lower edge at the wide search's pose, worked out from B's matrix, leaves above the bottom edge.
        {
            auto kept=MakeInputs(active,&image_a,&image_b);kept.raster=rc::RasterPlacement::keep;
            std::vector<std::string> kept_stages;
            kept.progress=[&](rc::Stage s){kept_stages.emplace_back(rc::StageCode(s));};
            const auto q=rc::ProposeRecalibration(kept);
            const auto& s=q.display.target_cover_shortfall;
            const std::uint32_t pinned=turned?kKeptRowsHalfTurn:kKeptRowsNormal;
            const cr::PoseModel model_b(parent_parameters.camera_b);
            const auto at_start=model_b.CameraHomography(q.wide.pose);
            // A row is seen by B on the band when B's lower edge is below it on at least one column of the band (566 to 726 mm on this rig).
            const double lowest=std::max(LowestY(at_start,566.0),LowestY(at_start,726.0));
            std::cerr<<c.name<<" kept: refusals";
            for(const auto r:q.refusals)std::cerr<<' '<<rc::RefusalCode(r);
            std::cerr<<" reason "<<ReasonOf(q,rc::Refusal::band_uncovered)<<" rows_bottom "<<s.rows_bottom<<" bottom_mm "<<s.bottom_mm<<" B's lower edge "<<lowest<<" mm\n";
            if(s.rows_bottom!=pinned)std::cerr<<"KEPT "<<c.name<<" rows_bottom="<<s.rows_bottom<<'\n';
            CHECK(!q.candidate && !q.ready && q.refusals.size()==1 && q.refusals.front()==rc::Refusal::band_uncovered && ReasonOf(q,rc::Refusal::band_uncovered)=="bottom");
            CHECK(q.wide.determined && kept_stages.size()==1 && kept_stages.front()=="wide-search" && !q.fine_raster && !q.verification.performed);
            CHECK(s.present && !s.at_estimate && !s.all_rows && s.rows_top==0 && s.rows_bottom==pinned);
            CheckNear(s.bottom_mm,static_cast<double>(pinned)*kPitchMm,1e-9,"the rows B does not see below the kept raster, in mm");
            CheckNear(s.top_mm,0.0,1e-12,"no row is missing at the top");
            CheckNear(static_cast<double>(pinned),(470.0-lowest)/kPitchMm,1.5,"the rows below B's lower edge at the wide search's pose");
            CHECK(!q.display.has_new && q.display.has_start_motion && q.display.height_previous_px==raster.height_pixels);
        }
        std::error_code ignored;fs::remove_all(active.settings,ignored);
    }
    // The seam placement that the caller names decides where the fine stage's raster ends. B moved up by more than the range's vertices
    // reach below the raster's bottom: the rows that are given up are then the ones the vertices hold, which depend on the seam column. With the
    // seam kept at a column that is not the middle of the band the raster differs from the one that the middle of the band gives, so a fine
    // stage that took another placement than the caller's would be seen here. The fine stage is stopped as it starts: only its raster is read.
    {
        const render::OutputRaster higher=ps::Raster(560000,300000,740000,450000,254);
        for(const bool turned:{false,true}){
            const Case c{turned?"vertical-up-30-keep-turn":"vertical-up-30-keep",0,0,0,turned,-30.0};
            if(!CaseWanted(c.name))continue;
            const auto profile=RigText(turned);
            const auto orientation=turned?MountOrientation::rotated_180:MountOrientation::normal;
            auto active=MakeActive("pipeline-"+c.name,profile,orientation,higher,[](FixedCompositeConditionV3& condition){TestRanges(condition);condition.seam.column=1500;});
            const auto truth=TruthOf(c);
            const auto image_a=RenderFrame(truth.a,paper);
            const auto image_b=RenderFrame(truth.b,paper);
            auto in=MakeInputs(active,&image_a,&image_b);
            in.seam=rc::SeamPlacement::keep_previous;
            std::atomic<bool> fine_stage_started{false};
            in.progress=[&](rc::Stage stage){if(stage==rc::Stage::fine_fit)fine_stage_started=true;};
            in.control.stop=[&]{return fine_stage_started.load();};
            const auto p=rc::ProposeRecalibration(in);
            CHECK(p.wide_performed && p.wide.determined && fine_stage_started.load() && HasRefusal(p,rc::Refusal::stopped));
            const auto parent=BindFixedCompositeProfileV3(active.condition,profile,kHash);
            const auto by_keep=rc::ProposeRaster(active.condition,parent,p.wide.pose,rc::RasterPlacement::follow_camera_b,rc::SeamPlacement::keep_previous);
            const auto by_band=rc::ProposeRaster(active.condition,parent,p.wide.pose,rc::RasterPlacement::follow_camera_b,rc::SeamPlacement::band_center);
            std::cerr<<c.name<<": rows "<<by_keep.height_pixels<<" with the seam kept, "<<by_band.height_pixels<<" with the middle of the band, of "<<higher.height_pixels<<"\n";
            CHECK(by_keep.region_um.bottom<higher.region_um.bottom && by_band.region_um.bottom<higher.region_um.bottom);
            CHECK(!SameRaster(by_keep,by_band));
            CHECK(p.fine_raster.has_value());
            if(p.fine_raster){
                CHECK(SameRaster(*p.fine_raster,by_keep));
                CHECK(!SameRaster(*p.fine_raster,by_band));
            }
            std::error_code ignored;fs::remove_all(active.settings,ignored);
        }
    }
}

// What is refused, and why. The pairs are rendered like the ones above; only the paper or the pose of B is made to fail.
void Refusals(){
    const Texture texture(7919317);
    const render::OutputRaster raster=ps::Raster(560000,100000,740000,260000,254);
    const auto profile=RigText(false);
    const auto parent=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
    const cr::PoseModel model(parent.camera_b);
    const std::function<double(double,double)> paper=[&](double x,double y){return texture(x,y);};
    const std::function<double(double,double)> white=[](double,double){return 255.0;};
    const std::function<double(double,double)> periodic=[](double x,double y){return 150+45*std::cos(2*std::numbers::pi*x/20.0)+45*std::cos(2*std::numbers::pi*y/20.0);};
    const auto has=[](const rc::Proposal& p,rc::Refusal r){return std::find(p.refusals.begin(),p.refusals.end(),r)!=p.refusals.end();};
    const auto describe=[](const std::string& name,const rc::Proposal& p){
        std::cerr<<name<<": ready="<<p.ready<<" refusals";
        for(const auto r:p.refusals)std::cerr<<' '<<rc::RefusalCode(r);
        std::cerr<<" detail: "<<p.detail<<'\n';
    };
    const Truth moved=TruthOf(Case{"x",30,0,0,false});

    // A white sheet and a sheet that is only a repeat: nothing is found, nothing is made. Each sheet has one answer (run once and written
    // down): the wide search finds too few tiles that agree, so it stops there with `no-overlap` alone, its reason the wide search's own, and
    // the fine stage does not run.
    if(CaseWanted("refuse-paper")){
        struct Sheet {const char* name;const std::function<double(double,double)>* paper;const char* reason;};
        const Sheet sheets[]{{"white",&white,"insufficient-tiles"},{"periodic",&periodic,"insufficient-tiles"}};
        for(const auto& sheet:sheets){
            auto active=MakeActive(std::string("refuse-")+sheet.name,profile,MountOrientation::normal,raster,TestRanges);
            const auto a=RenderFrame(moved.a,*sheet.paper),b=RenderFrame(moved.b,*sheet.paper);
            auto in=MakeInputs(active,&a,&b);
            std::vector<std::string> stages;
            in.progress=[&](rc::Stage s){stages.emplace_back(rc::StageCode(s));};
            const auto proposal=rc::ProposeRecalibration(in);
            describe(sheet.name,proposal);
            const auto reason=rc::RefusalReasonOf(proposal,rc::Refusal::no_overlap);
            if(proposal.refusals.size()!=1 || reason!=sheet.reason)std::cerr<<"PAPER "<<sheet.name<<" reason "<<reason<<'\n';
            CHECK(!proposal.ready && !proposal.candidate && !proposal.verification.performed);
            CHECK(proposal.refusals.size()==1 && proposal.refusals.front()==rc::Refusal::no_overlap && reason==sheet.reason);
            CHECK(proposal.wide_performed && !proposal.wide.determined && proposal.wide.reason==sheet.reason);
            CHECK(!proposal.fine_raster && !proposal.display.has_start_motion && !proposal.display.target_cover_shortfall.present);
            CHECK(stages.size()==1 && stages.front()=="wide-search");
            std::error_code ignored;fs::remove_all(active.settings,ignored);
        }
    }
    // A camera that was turned or raised, not moved: the lines on the pose are the condition's own (tilt 1 degree here, height 3 percent).
    if(CaseWanted("refuse-pose")){
        struct PoseCase {const char* name;cr::PoseParameters pose;rc::Refusal reason;};
        const PoseCase pose_cases[]{{"tilt",{1.5,0,0,-30,0,0},rc::Refusal::tilt_exceeded},{"height",{0,0,0,-30,0,4.0},rc::Refusal::height_exceeded}};
        for(const auto& c:pose_cases){
            auto active=MakeActive(std::string("refuse-")+c.name,profile,MountOrientation::normal,raster,[](FixedCompositeConditionV3& e){
                TestRanges(e);
                e.registration.envelope={5,1,1.0,3};   // the estimate itself has room (the lines on p-hat - p_b); the lines on the pose are these
            });
            const Truth truth{MatrixOf(parent.camera_a),model.CameraHomography(c.pose)};
            const auto a=RenderFrame(truth.a,paper),b=RenderFrame(truth.b,paper);
            const auto proposal=rc::ProposeRecalibration(MakeInputs(active,&a,&b));
            describe(c.name,proposal);
            CHECK(!proposal.ready && !proposal.candidate && has(proposal,c.reason) && has(proposal,rc::Refusal::estimate_not_verified));
            std::error_code ignored;fs::remove_all(active.settings,ignored);
        }
    }
    // The estimate on the new profile must leave the seam alone to within the line: a line below what any estimate reaches refuses.
    if(CaseWanted("refuse-verify")){
        auto active=MakeActive("refuse-verify",profile,MountOrientation::normal,raster,[](FixedCompositeConditionV3& c){TestRanges(c);c.registration.limits.convergence_px=1e-4;});
        const auto a=RenderFrame(moved.a,paper),b=RenderFrame(moved.b,paper);
        const auto proposal=rc::ProposeRecalibration(MakeInputs(active,&a,&b));
        describe("verify",proposal);
        // A line below what the estimate reaches is refused at the fine stage or by the verification; never made.
        CHECK(!proposal.ready && !proposal.candidate && !proposal.refusals.empty());
        CHECK(has(proposal,rc::Refusal::estimate_not_verified) || has(proposal,rc::Refusal::reestimate_displacement) || has(proposal,rc::Refusal::reestimate_not_verified));
        // The caller's stop: nothing is estimated after it.
        auto stopping=MakeInputs(active,&a,&b);
        stopping.control.stop=[]{return true;};
        const auto stopped=rc::ProposeRecalibration(stopping);
        CHECK(!stopped.ready && has(stopped,rc::Refusal::stopped) && !stopped.candidate);
        std::error_code ignored;fs::remove_all(active.settings,ignored);
    }
}

// Too far apart, beyond the sheet, beyond the render limit: refused from a pose alone (no images).
void RefusalsFromPose(){
    const auto profile=RigText(false);
    const render::OutputRaster raster=ps::Raster(560000,100000,740000,260000,254);
    const auto parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
    auto active=MakeActive("refusals-pose",profile,MountOrientation::normal,raster,TestRanges);
    const rc::ProfileFit fit{0.1,0.3,50};
    const auto has=[](const rc::Proposal& p,rc::Refusal r){return std::find(p.refusals.begin(),p.refusals.end(),r)!=p.refusals.end();};
    // Apart by 130 mm: 30 mm of the 160 are left, less than the ranges need.
    {
        const auto proposal=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),PoseForShift(parameters.camera_b,130.0,false),fit,"{}");
        CHECK(!proposal.candidate && !proposal.ready && has(proposal,rc::Refusal::creation_check_failed) && !proposal.detail.empty());
        CHECK(proposal.display.has_overlap);
        CheckNear(proposal.display.narrowest_overlap_mm,30.0,0.3,"the overlap that is left is still reported");
        std::cerr<<"too far apart: "<<proposal.detail<<'\n';
    }
    // 60 mm: the middle of the new band passes; the old seam place and the old raster do not (the owner's two choices, each way).
    {
        const auto pose=PoseForShift(parameters.camera_b,60.0,false);
        auto keep=MakeInputs(active,nullptr,nullptr);keep.seam=rc::SeamPlacement::keep_previous;keep.raster=rc::RasterPlacement::keep;
        const auto old_place=rc::ProposeFromPose(keep,pose,fit,"{}");
        std::cerr<<"old seam place at 60 mm: candidate="<<old_place.candidate.has_value()<<" "<<old_place.detail<<'\n';
        CHECK(!old_place.candidate && has(old_place,rc::Refusal::creation_check_failed));
        const auto middle=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),pose,fit,"{}");
        CHECK(middle.candidate && middle.refusals.empty());
    }
    // Beyond the sheet: the range is held inside the sheet and nothing is refused for it (#468); what was given up is reported. Beyond what the render
    // accepts there is no candidate, and the refusal is not the sheet's.
    {
        const auto proposal=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),PoseForShift(parameters.camera_b,500.0,false),fit,"{}");
        CHECK(!has(proposal,rc::Refusal::raster_outside_sheet));
        CHECK(proposal.display.sheet_cut_right_mm>0 && proposal.display.right_new_mm>0);
        std::cerr<<"beyond the sheet: candidate="<<proposal.candidate.has_value()<<" cut_right_mm="<<proposal.display.sheet_cut_right_mm<<" right_mm="<<proposal.display.right_new_mm<<" "<<proposal.detail<<'\n';
        const auto huge=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),PoseForShift(parameters.camera_b,3500.0,false),fit,"{}");
        CHECK(!huge.candidate && !has(huge,rc::Refusal::raster_outside_sheet));
    }
    // Inputs that are wrong are the caller's error, not a refusal.
    {
        auto bad=MakeInputs(active,nullptr,nullptr);bad.pair_id="not a pair";
        REJECT(rc::ProposeFromPose(bad,cr::PoseParameters{},fit,"{}"));
        auto no_hash=MakeInputs(active,nullptr,nullptr);no_hash.hash=nullptr;
        REJECT(rc::ProposeFromPose(no_hash,cr::PoseParameters{},fit,"{}"));
        auto wrong_profile=MakeInputs(active,nullptr,nullptr);wrong_profile.profile_bytes=RigText(true);
        REJECT(rc::ProposeFromPose(wrong_profile,cr::PoseParameters{},fit,"{}"));
        REJECT(rc::ProposeRecalibration(MakeInputs(active,nullptr,nullptr)));   // images are required
        // The time of the new revision and, when the condition enables layer two, its strain-bound constants are the caller's to give.
        auto no_time=MakeInputs(active,nullptr,nullptr);no_time.now={};
        REJECT(rc::ProposeFromPose(no_time,cr::PoseParameters{},fit,"{}"));
        auto no_layer=MakeInputs(active,nullptr,nullptr);no_layer.layer_two.reset();
        CHECK(active.condition.registration.parallax.has_value());
        REJECT(rc::ProposeFromPose(no_layer,cr::PoseParameters{},fit,"{}"));
    }
    std::error_code ignored;fs::remove_all(active.settings,ignored);
}


// ---- The diagnostics that the check on the new profile leaves -------------------------------------------------------------------
// The check copies the estimator's diagnostics of its own estimate. The candidate of a move along the baseline is checked against its pair, and
// the same estimate is run here with the settings that the check takes from the candidate: each copied field is compared with the field it was
// copied from, and none of them is a default.
void VerificationDiagnostics(){
    if(!CaseWanted("verification-diagnostics"))return;
    const Texture texture(7919317);
    const std::function<double(double,double)> paper=[&](double x,double y){return texture(x,y);};
    const render::OutputRaster raster=ps::Raster(560000,100000,740000,260000,254);
    const Case c{"verification-diagnostics",30,0,0,false};
    const auto profile=RigText(false);
    auto active=MakeActive("verification-diagnostics",profile,MountOrientation::normal,raster,TestRanges);
    const auto parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
    const auto truth=TruthOf(c);
    const auto image_a=RenderFrame(truth.a,paper);
    const auto image_b=RenderFrame(truth.b,paper);
    const auto in=MakeInputs(active,&image_a,&image_b);
    const auto made=rc::ProposeFromPose(in,PoseForShift(parameters.camera_b,30.0,false),rc::ProfileFit{0.1,0.3,50},"{}");
    CHECK(made.candidate.has_value());
    if(made.candidate){
        const auto& candidate=*made.candidate;
        const auto v=rc::VerifyCandidate(in,candidate);
        const auto& condition=candidate.condition;
        cr::RegistrationSettings settings;
        settings.geometry={condition.seam.column,kSeamBlendDesign.width_pixels,condition.registration.geometry.omega_margin_px,condition.registration.geometry.guard_px,
            condition.registration.geometry.band_half_width_px};
        settings.envelope=condition.registration.envelope;settings.limits=condition.registration.limits;settings.design=in.design;
        settings.surface_envelope=condition.registration.surface_envelope;settings.base_pose=condition.base_pose;
        const auto r=cr::EstimateRegistration(image_a,image_b,candidate.binding.parameters,settings,in.thread_count,in.control);
        const auto& d=r.diagnostics;
        CHECK(v.performed && v.state==r.state);
        // The fields are not left at their defaults here, so that a copy that is missing cannot pass for one that is equal.
        CHECK(d.outer_iterations>0 && d.outer_iterations!=cr::EvidenceCounts{}.outer_iterations && !d.change_history_px.empty());
        CHECK(v.evidence.outer_iterations==d.outer_iterations);
        CHECK(v.converged==d.converged && v.last_change_px==d.last_change_px && v.change_history_px==d.change_history_px);
        CHECK(v.second_start==d.second_start && v.second_start_difference_px==d.second_start_difference_px);
        const auto& a=v.fit_window;const auto& b=d.fit_window;
        CHECK(a.grown==b.grown && a.left_px==b.left_px && a.right_px==b.right_px && a.left_available_px==b.left_available_px && a.right_available_px==b.right_available_px &&
            a.left_cut==b.left_cut && a.right_cut==b.right_cut && a.core_points==b.core_points && a.refused_points==b.refused_points);
        CHECK(b.core_points>0 && v.fit_window.core_points>0);
        std::cerr<<"verification diagnostics: "<<d.outer_iterations<<" iterations, converged "<<d.converged<<", last change "<<d.last_change_px<<" px, second start "
            <<cr::SecondStartCode(d.second_start)<<", fit window "<<b.core_points<<" points\n";
    }
    std::error_code ignored;fs::remove_all(active.settings,ignored);
}

// ---- A candidate read back from its text ------------------------------------------------------------------------------------------
// The capture path does not hold the candidate in memory: it reads the revision file that a confirmation wrote. The text of a candidate, written
// beside its profile and read by the condition's reader, gives the range and the seam column of the candidate, and the live view and the JPEG
// agree on what is read back as they do on the candidate in memory: at the capture's scale bit for bit, at the live view's scales to 1e-6
// live pixels.
LoadedFixedCompositeConditionV3 ReadBack(const rc::Candidate& candidate,const std::string& name){
    const auto settings=NewFolder(name);
    const auto revisions=settings/std::string(kFixedCompositeRevisionFolderName);
    fs::create_directories(revisions);
    CopyFixedCompositeProfile(settings,candidate.profile_bytes,kHash);
    const auto file=revisions/FixedCompositeRevisionFileName(candidate.condition.revision.sequence);
    WriteAll(file,candidate.text);
    auto loaded=LoadFixedCompositeConditionV3(file,kHash);
    std::error_code ignored;fs::remove_all(settings,ignored);
    return loaded;
}
// Which edges of the parent's raster the candidate's raster moved in.
enum class EdgesMoved {bottom,right_and_bottom,top,right,right_changed};
void LiveAndJpegOnReadBack(const rc::Candidate& candidate,const render::OutputRaster& parent,EdgesMoved moved,const std::string& name){
    const char* what=name.c_str();
    const auto read=ReadBack(candidate,"read-back-files");
    const auto& r=read.condition.raster;
    const auto& rendered=read.profile.parameters;
    const auto seam=read.condition.seam.column;
    const auto orientation=read.condition.orientation;
    const bool turned=orientation==MountOrientation::rotated_180;
    // What was written is what is read: the revision's hash, the range, the seam column and the raster that the profile is bound to.
    CHECK(read.file_sha256==candidate.sha256 && SameRaster(r,candidate.condition.raster) && seam==candidate.condition.seam.column && SameRaster(r,rendered.raster));
    // The scene is one in which the range's top, bottom or right edge differs from the parent's.
    CHECK(r.region_um.left==parent.region_um.left && r.dpi==parent.dpi);
    switch(moved){
    case EdgesMoved::bottom:CHECK(r.region_um.top==parent.region_um.top && r.region_um.bottom<parent.region_um.bottom && r.region_um.right==parent.region_um.right);break;
    case EdgesMoved::right_and_bottom:CHECK(r.region_um.top==parent.region_um.top && r.region_um.bottom<parent.region_um.bottom && r.region_um.right<parent.region_um.right);break;
    case EdgesMoved::top:CHECK(r.region_um.top>parent.region_um.top && r.region_um.bottom==parent.region_um.bottom && r.region_um.right==parent.region_um.right);break;
    case EdgesMoved::right_changed:CHECK(r.region_um.top==parent.region_um.top && r.region_um.bottom==parent.region_um.bottom && r.region_um.right!=parent.region_um.right);break;
    case EdgesMoved::right:CHECK(r.region_um.top==parent.region_um.top && r.region_um.bottom==parent.region_um.bottom && r.region_um.right<parent.region_um.right);break;
    }
    const cr::PoseModel model(rendered.camera_b);
    const std::vector<RegisteredMapping> mappings{
        RegisteredMapping{cr::PoseParameters{},{},std::nullopt},
        RegisteredMapping{cr::PoseParameters{0.15,-0.1,0.3,2.0,-1.5,0.4},{},std::nullopt},
        RegisteredMapping{cr::PoseParameters{},SurfacePlane{6.0,0.004,-0.002},std::nullopt},
        RegisteredMapping{cr::PoseParameters{0.15,-0.1,0.3,2.0,-1.5,0.4},SurfacePlane{9.0,0.005,-0.003},std::nullopt},
        RegisteredMapping{cr::PoseParameters{0,0,0.3,3.0,-2.0,0},{},std::nullopt}};   // a hand step: in the plane only (a turn, a move across, a move along)
    // At the capture's scale: every row, every fifth column.
    {
        const auto grid=px::MakeFixedPreviewGrid(r,1.0);
        CHECK(grid.width==r.width_pixels && grid.height==r.height_pixels);
        const RegisteredMapping fixed{cr::PoseParameters{},{},std::nullopt};
        const px::LiveRegistrationContext context(rendered,r,seam,grid,synthetic_live_view_maps::NominalD810Maps(7360,4912).camera_b,7360,4912,false,fixed);
        for(const auto& mapping:mappings){
            const auto mine=px::LiveViewRegisteredOutputToCamera(context,mapping);
            const auto theirs=RegisteredDocumentOutputToCamera(r,rendered.camera_a,rendered.camera_b,model,mapping,seam);
            bool same=true;long long n=0;
            for(std::uint32_t y=0;y<grid.height;++y)for(std::uint32_t x=0;x<grid.width;x+=5){
                render::Point a{},b{};
                const bool oa=mine({double(x),double(y)},a),ob=theirs({double(x),double(y)},b);
                same=same && oa==ob && (!oa || (a.x==b.x && a.y==b.y));++n;
            }
            CHECK(same && n==static_cast<long long>(grid.height)*((grid.width+4)/5));
        }
    }
    // Camera A at the capture's scale: no mapping moves it, and what the live view draws for it is what the JPEG draws, bit for bit (a candidate that
    // changes A's matrix changes both).
    {
        const auto grid=px::MakeFixedPreviewGrid(r,1.0);
        const auto mine=px::LiveViewOutputToCamera(rendered.camera_a,grid,synthetic_live_view_maps::NominalD810Maps(7360,4912).camera_a,7360,4912,false);
        const auto theirs=render::DocumentOutputToCamera(r,rendered.camera_a);
        bool same=true;long long n=0;
        for(std::uint32_t y=0;y<grid.height;++y)for(std::uint32_t x=0;x<grid.width;x+=5){
            render::Point a{},b{};
            const bool oa=mine({double(x),double(y)},a),ob=theirs({double(x),double(y)},b);
            same=same && oa==ob && (!oa || (a.x==b.x && a.y==b.y));++n;
        }
        CHECK(same && n==static_cast<long long>(grid.height)*((grid.width+4)/5));
    }
    // At the live view's scales: every point of C's grid, none passed over.
    const std::vector<std::pair<unsigned,unsigned>> views{{640,427},{400,267},{640,400}};
    for(const auto& view:views){
        const auto plan=px::PlanFixedPreviewV3(read,orientation,view.first,view.second);
        if(plan.skip)std::cerr<<what<<": view "<<view.first<<"x"<<view.second<<" skipped: "<<plan.detail<<'\n';
        CHECK(!plan.skip && plan.live!=nullptr);
        if(plan.skip || !plan.live)continue;
        const double s=static_cast<double>(view.first)/kSensorWidthPx,sy=static_cast<double>(view.second)/kSensorHeightPx;
        CHECK(plan.scale_x==s && plan.scale_y==sy);
        const double pitch_jpeg=25.4/static_cast<double>(r.dpi),pitch_live=pitch_jpeg/s;
        const double left=static_cast<double>(r.region_um.left)/1000.0,top=static_cast<double>(r.region_um.top)/1000.0;
        {
            // Camera A: the plan's table of A (made once for the live view) and the JPEG's mapping of A, at the same point.
            const auto jpeg_a=render::DocumentOutputToCamera(r,rendered.camera_a);
            double worst=0;long long n=0,picked=0;
            for(std::uint32_t y=0;y<plan.output_height;++y)for(std::uint32_t x=0;x<plan.output_width;++x){
                ++picked;
                const render::Point drawing{left+(x+.5)*pitch_live,top+(y+.5)*pitch_live};
                const render::Point at{(drawing.x-left)/pitch_jpeg-.5,(drawing.y-top)/pitch_jpeg-.5};
                render::Point raw{},live{};
                if(!jpeg_a(at,raw) || !plan.mapped->camera_a({double(x),double(y)},live))continue;
                render::Point want{raw.x*s,raw.y*sy};
                if(turned)want={(view.first-1.0)-want.x,(view.second-1.0)-want.y};
                worst=std::max(worst,std::hypot(want.x-live.x,want.y-live.y));++n;
            }
            if(worst>=1e-6 || n!=picked)std::cerr<<what<<": camera A, view "<<view.first<<"x"<<view.second<<" worst "<<worst<<" px, compared "<<n<<" of "<<picked<<'\n';
            CHECK(n==picked && picked>0 && worst<1e-6);
        }
        for(const auto& mapping:{mappings[1],mappings[3]}){
            const auto mine=px::LiveViewRegisteredOutputToCamera(*plan.live,mapping);
            const auto jpeg=RegisteredDocumentOutputToCamera(r,rendered.camera_a,rendered.camera_b,model,mapping,seam);
            double worst=0;long long n=0,picked=0;
            for(std::uint32_t y=0;y<plan.output_height;++y)for(std::uint32_t x=0;x<plan.output_width;++x){
                ++picked;
                const render::Point drawing{left+(x+.5)*pitch_live,top+(y+.5)*pitch_live};
                const render::Point at{(drawing.x-left)/pitch_jpeg-.5,(drawing.y-top)/pitch_jpeg-.5};
                render::Point raw{},live{};
                if(!jpeg(at,raw) || !mine({double(x),double(y)},live))continue;
                render::Point want{raw.x*s,raw.y*sy};
                if(turned)want={(view.first-1.0)-want.x,(view.second-1.0)-want.y};
                worst=std::max(worst,std::hypot(want.x-live.x,want.y-live.y));++n;
            }
            if(worst>=1e-6 || n!=picked)std::cerr<<what<<": view "<<view.first<<"x"<<view.second<<" worst "<<worst<<" px, compared "<<n<<" of "<<picked<<'\n';
            CHECK(n==picked && picked==static_cast<long long>(plan.output_width)*plan.output_height && picked>0 && worst<1e-6);
        }
    }
}
void ReadBackOf(const std::string& name,const std::string& profile,MountOrientation orientation,const render::OutputRaster& raster,const cr::PoseParameters& pose,EdgesMoved moved){
    const rc::ProfileFit fit{0.1,0.3,50};
    auto active=MakeActive("read-back-"+name,profile,orientation,raster,TestRanges);
    const auto p=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),pose,fit,"{}");
    if(!p.candidate)std::cerr<<name<<": "<<p.detail<<'\n';
    Check(p.candidate.has_value() && p.refusals.empty(),name.c_str());
    if(p.candidate)LiveAndJpegOnReadBack(*p.candidate,raster,moved,name);
    std::error_code ignored;fs::remove_all(active.settings,ignored);
}
void CandidateReadBack(){
    for(const bool turned:{false,true}){
        const std::string mount=turned?"half turn":"normal";
        const auto orientation=turned?MountOrientation::rotated_180:MountOrientation::normal;
        // B moved up: the rows at the bottom are given up.
        {
            const auto profile=RigText(turned);
            const render::OutputRaster raster=ps::Raster(560000,360000,740000,470000,254);
            const auto parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
            ReadBackOf("up, "+mount,profile,orientation,raster,PoseForVertical(parameters.camera_b,-12.0,turned),EdgesMoved::bottom);
        }
        // B moved to the left and up, the raster's right edge near B's right side: the right edge follows B's right side and the rows at the
        // bottom are given up. A coarse raster keeps the grid of the capture's scale small.
        {
            const auto profile=RigTextMovedLeft(turned,kRigMovedLeftMm);
            const render::OutputRaster raster=ps::Raster(560000,300000,static_cast<long long>(std::llround((kRigRightMm-kRightSideReachMm-1.0)*1000.0)),470000,100);
            const auto parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
            auto pose=PoseForShift(parameters.camera_b,-30.0,turned);
            pose.ty_mm=PoseForVertical(parameters.camera_b,-40.0,turned).ty_mm;
            ReadBackOf("left and up near the right side, "+mount,profile,orientation,raster,pose,EdgesMoved::right_and_bottom);
        }
        // B moved down, the raster near the top of what B sees: the rows at the top are given up. The raster is short, so that what is left keeps
        // the grid of the capture's scale within its bound.
        {
            const auto profile=RigText(turned);
            const render::OutputRaster raster=ps::Raster(560000,5000,740000,125000,254);
            const auto parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
            ReadBackOf("down near the top, "+mount,profile,orientation,raster,PoseForVertical(parameters.camera_b,30.0,turned),EdgesMoved::top);
        }
    }
}

// ---- The path of one camera does not change when the path of the mat is added ------------------------------------------------------
// The profile and the revision text that the pose path makes for a few poses, and the profile text of the baking, hashed. The digests were taken
// from the code as it was before the mat path was added; a change of a byte of either path changes them. Only the pose path (ProposeFromPose,
// ReanchoredProfileText) is held here: the path that estimates from images shares no line with the mat path.
std::string OldPathDigest(bool turned,int kind){
    const rc::ProfileFit fit{0.1,0.3,50};
    const auto profile=RigText(turned);
    const auto orientation=turned?MountOrientation::rotated_180:MountOrientation::normal;
    const render::OutputRaster raster=ps::Raster(560000,300000,740000,470000,254);
    const auto parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
    cr::PoseParameters pose{};
    if(kind==1)pose=PoseForVertical(parameters.camera_b,-12.0,turned);
    if(kind==2){pose=PoseForShift(parameters.camera_b,-30.0,turned);pose.ty_mm=PoseForVertical(parameters.camera_b,-12.0,turned).ty_mm;}
    auto active=MakeActive("old-path-bytes",profile,orientation,raster,TestRanges);
    const auto p=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),pose,fit,"{}");
    std::error_code ignored;fs::remove_all(active.settings,ignored);
    if(!p.candidate)return "refused: "+p.detail;
    return HashOf(p.candidate->profile_bytes)+" "+HashOf(p.candidate->text);
}
void OnePathIsUnchanged(){
    struct Scene {const char* name;bool turned;int kind;const char* frozen;};
    const Scene scenes[]{
        {"no move",false,0,"67f75ce27214d7a618083d8e70e2ffb1ded8283d9aabfd402d84548d93c2587a 1f0a816386de713da0e483fa68ea0207161d70e203aa499c657005c5e28e78bf"},
        {"up 12 mm",false,1,"d715985addd9457a42782d7f914373815b1ad8843e5f3a01a761bc2947c451bd 5c5ac5b0a863b9ce5a5debe9f2b5fa8d30db902e308bf48c041c5ff99599e31c"},
        {"up 12 mm, half turn",true,1,"94da9a55add3d96c412b2a4be69e0b7735448aadf7cce5d9eaf974dfaf8043f2 8c8f5b87c2aa1ea057b2c69c4d72a2a02bc895b7d3e94aa28f70f6eb811457bd"},
        {"left 30 mm and up 12 mm",false,2,"c16c0c22b941f9991935c5925df209c4cd8ea364240d6ce6c427a1f41b315e29 42935784ffae9a860dd1c5b17fbd1e3f733dae3b48418bd343b7e0ca31f2c3e6"},
        {"left 30 mm and up 12 mm, half turn",true,2,"5481fe5438a423626b420699ecc1a25492bcfdebe05599be6bdee62b9a1b4527 f864ff6ebc469bc19e656adc52d2e4d0ce875c6fac5647b0e12909514fc14583"},
    };
    for(const auto& scene:scenes){
        const auto digest=OldPathDigest(scene.turned,scene.kind);
        Check(digest==OldPathDigest(scene.turned,scene.kind),"the same input gives the same digest twice");
        if(!std::string(scene.frozen).empty())Check(digest==scene.frozen,(std::string("the pose path is unchanged: ")+scene.name).c_str());
        else{Check(false,(std::string("the digest of the pose path is not frozen: ")+scene.name).c_str());std::cerr<<"OLD-PATH-DIGEST "<<scene.name<<": "<<digest<<'\n';}
    }
    const std::string baked=HashOf(rc::ReanchoredProfileText(Draft(),cr::PoseParameters{0,0,0.2,0.5,0,0},SampleProvenance("frozen")));
    const std::string frozen_baked="fc356dac6a28e1a2ed3a73c5458775b2963114dbeb30b15d5effe9c84214e4ad";
    if(!frozen_baked.empty())Check(baked==frozen_baked,"the baked profile text is unchanged");
    else{Check(false,"the digest of the baked profile text is not frozen");std::cerr<<"OLD-PATH-DIGEST baked: "<<baked<<'\n';}
}

// ---- The path of the mat ---------------------------------------------------------------------------------------------------------------------------
// The scenes are made from a true mapping of each camera (what the camera really sees of the mat), independently of the code under test: the cameras of the
// rig above, moved or turned on the drawing, look at a mat whose cells are 10.2 mm; the mat stage reads the grid as the grid measurement would
// (lattice_to_plane), and the path takes the two new matrices to a candidate. What is expected is worked out from the matrices (the closed forms above),
// from the mat's own lattice and from the scene's own moves, not from a run of the code.
using Mat=render::Matrix3;
Mat Mul3(const Mat& a,const Mat& b){
    Mat r{};
    for(int i=0;i<3;++i)for(int j=0;j<3;++j)for(int k=0;k<3;++k)r[static_cast<std::size_t>(i*3+j)]+=a[static_cast<std::size_t>(i*3+k)]*b[static_cast<std::size_t>(k*3+j)];
    return r;
}
Mat Normalised3(Mat m){const double s=m[8];for(auto& v:m)v/=s;return m;}
Mat KOfProjection(const render::CameraProjection& c){const auto& k=c.intrinsics;return {k.fx_pixels,0,k.cx_pixels,0,k.fy_pixels,k.cy_pixels,0,0,1};}
Mat TranslateOnDrawing(double dx,double dy){return {1,0,dx,0,1,dy,0,0,1};}
Mat TurnOnDrawing(double degrees,double px,double py){
    const double a=degrees*std::numbers::pi/180.0,c=std::cos(a),s=std::sin(a);
    return {c,-s,px-c*px+s*py,s,c,py-s*px-c*py,0,0,1};
}
// A camera turned by `degrees` about the y axis (a pan): its picture changes by K R K^-1.
Mat PanOfCamera(const Mat& k,double degrees){
    const double a=degrees*std::numbers::pi/180.0,c=std::cos(a),s=std::sin(a);
    const Mat r{c,0,s,0,1,0,-s,0,c};
    return Mul3(k,Mul3(r,render::Invert(k)));
}
double HighestY(const Mat& h,double x){
    const auto at=[&](double r){return (r*(h[6]*x+h[8])-h[3]*x-h[5])/(h[4]-r*h[7]);};
    return std::min(at(0.0),at(static_cast<double>(ps::kHeight)));
}
// Where the true mat's lattice is on the drawing: the cell and the turn of the scenes, a square mat.
constexpr double kMatCellMm=10.2,kMatTurnDeg=0.3;
Mat LatticeToDrawing(){
    const double a=kMatTurnDeg*std::numbers::pi/180.0,c=kMatCellMm*std::cos(a),s=kMatCellMm*std::sin(a);
    return {c,-s,-95.3,s,c,12.7,0,0,1};
}
// A camera's own grid numbering to the grid of the mat: l_mat = Rot(turns) l_own + shift.
Mat OwnToMat(int turns,int sx,int sy){
    static constexpr int cs[4][2]={{1,0},{0,1},{-1,0},{0,-1}};
    const double c=cs[turns][0],s=cs[turns][1];
    return {c,-s,static_cast<double>(sx),s,c,static_cast<double>(sy),0,0,1};
}

double MmOf(std::int64_t um){return static_cast<double>(um)/1000.0;}
// A scene's name as the name of a folder: letters and digits, the rest a dash.
std::string FolderNameOf(std::string name){
    for(auto& c:name)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')))c='-';
    return name;
}
struct MatRig {
    bool turned{};
    std::string profile;
    render::OutputRaster raster;
    Active active;
    FixedCompositeProfileBinding parent;
    std::array<Mat,2> before{};
    // `convergence_px` above 0 sets the condition's line for the check of the new profile (the tests' own is 0.05 px, tighter than what the estimator keeps against an exact geometry).
    // `photo_correction_px` puts the condition's optional photo-correction member in the parent.
    MatRig(const std::string& name,bool turned_,const std::string& profile_,const render::OutputRaster& raster_,double convergence_px=0,
        std::optional<double> photo_correction_px=std::nullopt)
        :turned(turned_),profile(profile_),raster(raster_),
         active(MakeActive(FolderNameOf(name),profile_,turned_?MountOrientation::rotated_180:MountOrientation::normal,raster_,
             [convergence_px,photo_correction_px](FixedCompositeConditionV3& c){
                 TestRanges(c);if(convergence_px>0)c.registration.limits.convergence_px=convergence_px;
                 if(photo_correction_px)c.registration.photo_correction=FixedCompositeConditionV3::Registration::PhotoCorrection{*photo_correction_px};})),
         parent(BindFixedCompositeProfileV3(active.condition,profile_,kHash)),before(rc::CurrentMatricesOf(active.condition,parent)){}
    ~MatRig(){std::error_code ignored;fs::remove_all(active.settings,ignored);}
    MatRig(const MatRig&)=delete;
    MatRig& operator=(const MatRig&)=delete;
};
// The inputs of the mat path for the cameras' true mappings: the stage reads each camera's own grid (the mat as the camera sees it) and the grid's
// intersections that each picture shows. `choice` is the numbering when it is given.
rc::MatCandidateInputs MatInputsOf(const MatRig& rig,const std::array<Mat,2>& truth,std::optional<mat::NumberChoice> choice,double spread_deg=0.1){
    rc::MatCandidateInputs mi;
    const std::array<Mat,2> labels{OwnToMat(0,3,-2),OwnToMat(1,13,-21)};
    const std::array<const render::CameraProjection*,2> cameras{&rig.parent.parameters.camera_a,&rig.parent.parameters.camera_b};
    for(std::size_t c=0;c<2;++c){
        const Mat k=KOfProjection(*cameras[c]);
        mi.stage.camera[c].lattice_to_plane=Mul3(render::Invert(k),Mul3(Normalised3(truth[c]),Mul3(LatticeToDrawing(),labels[c])));
        mi.stage.camera[c].method_spread_deg=spread_deg;
        const Mat to_plane=mi.stage.camera[c].lattice_to_plane;
        for(int i=-140;i<=140;++i)for(int j=-140;j<=140;++j){
            const auto plane=Project(to_plane,{static_cast<double>(i),static_cast<double>(j)});
            const double px=k[0]*plane.x+k[2],py=k[4]*plane.y+k[5];
            if(px<5 || py<5 || px>static_cast<double>(ps::kWidth)-6 || py>static_cast<double>(ps::kHeight)-6)continue;
            mi.intersections[c].push_back({i,j,mat::Point{plane.x,plane.y}});
        }
    }
    for(double x=580;x<=710.01;x+=30)for(double y=60;y<=460.01;y+=50)mi.stage.numbering_band.push_back({x,y});
    for(double x=30;x<=1290.01;x+=30)for(double y=30;y<=470.01;y+=30){
        const int c=x<640?0:1;
        const auto at=Project(rig.before[static_cast<std::size_t>(c)],{x,y});
        if(at.x>100 && at.x<static_cast<double>(ps::kWidth)-101 && at.y>100 && at.y<static_cast<double>(ps::kHeight)-101)mi.stage.frame_samples.push_back({x,y,c});
    }
    mi.stage.nominal_cell_mm=kMatCellMm;
    mi.stage.choice=choice;
    mi.root_bottom_um=rig.raster.region_um.bottom;
    mi.fit={rc::ProfileFit{0.3,0.6,500},rc::ProfileFit{0.4,0.7,400}};
    return mi;
}
rc::Proposal ProposeMat(const MatRig& rig,const rc::MatCandidateInputs& mi){
    return rc::ProposeFromMat(MakeInputs(rig.active,nullptr,nullptr),mi,"{}");
}
bool SameBitsOfMatrix(const Mat& a,const Mat& b){for(std::size_t i=0;i<9;++i)if(!SameBits(a[i],b[i]))return false;return true;}
double RelativeDifference(const Mat& a,const Mat& b){
    double worst=0;
    for(std::size_t i=0;i<9;++i)worst=std::max(worst,std::abs(a[i]-b[i])/std::max(1.0,std::abs(b[i])));
    return worst;
}

// Where a node of the true mat is drawn by a candidate's matrix: the picture's point of the node (the true mapping), taken back to the drawing.
render::Point DrawnBy(const Mat& candidate,const Mat& truth,render::Point mat_cells){
    const auto on_drawing=Project(LatticeToDrawing(),mat_cells);
    return Project(render::Invert(candidate),Project(Normalised3(truth),on_drawing));
}

// A new revision copies the registration members of its parent whole, so the optional photo-correction member goes to the child on both paths
// (the pose path and the mat path): bit for bit when the parent has it, and absent from the text when it does not.
bool SameBitsOfDouble(double a,double b){return std::bit_cast<std::uint64_t>(a)==std::bit_cast<std::uint64_t>(b);}
void CheckPhotoCorrectionOfChild(const rc::Candidate& cand,const std::optional<double>& parent_value,const std::string& name){
    const auto& c=cand.condition;
    Check(c.registration.photo_correction.has_value()==parent_value.has_value(),(name+": the member is the parent's (present or absent)").c_str());
    if(parent_value && c.registration.photo_correction)
        Check(SameBitsOfDouble(c.registration.photo_correction->minimum_seam_difference_px,*parent_value),(name+": the member's value is the parent's, bit for bit").c_str());
    Check((cand.text.find("\"photoCorrection\"")!=std::string::npos)==parent_value.has_value(),(name+": the text of the revision has the member exactly when the parent has it").c_str());
    // What was written is what the reader gives back.
    const auto back=ParseFixedCompositeConditionV3(cand.text.substr(0,cand.text.size()-1));
    Check(back.registration.photo_correction.has_value()==parent_value.has_value() &&
        (!parent_value || SameBitsOfDouble(back.registration.photo_correction->minimum_seam_difference_px,*parent_value)),(name+": the text is read back with the member").c_str());
    Check(FormatFixedCompositeConditionV3(back)+"\n"==cand.text,(name+": the text is the writer's").c_str());
}
void PhotoCorrectionCarried(){
    const std::vector<std::optional<double>> values{std::nullopt,3.25,0.0};
    {   // the pose path
        const auto profile=RigText(false);
        const render::OutputRaster raster=ps::Raster(560000,100000,740000,260000,254);
        const auto parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
        const rc::ProfileFit fit{0.1,0.3,50};
        for(const auto& value:values){
            const std::string name=std::string("pose path, parent ")+(value?"with the member "+std::to_string(*value):std::string("without it"));
            auto active=MakeActive("photo-correction-pose",profile,MountOrientation::normal,raster,[&](FixedCompositeConditionV3& c){
                TestRanges(c);
                if(value)c.registration.photo_correction=FixedCompositeConditionV3::Registration::PhotoCorrection{*value};
            });
            Check(active.condition.registration.photo_correction.has_value()==value.has_value(),(name+": the parent was read back from its file").c_str());
            const auto proposal=rc::ProposeFromPose(MakeInputs(active,nullptr,nullptr),PoseForShift(parameters.camera_b,30.0,false),fit,"{\"schema\":\"test-record\"}");
            Check(proposal.candidate.has_value(),(name+": a candidate is made").c_str());
            if(proposal.candidate)CheckPhotoCorrectionOfChild(*proposal.candidate,value,name);
            std::error_code ignored;fs::remove_all(active.settings,ignored);
        }
    }
    {   // the mat path
        const render::OutputRaster raster=ps::Raster(560000,400000,740000,470000,254);
        for(const auto& value:values){
            const std::string name=std::string("mat path, parent ")+(value?"with the member "+std::to_string(*value):std::string("without it"));
            const MatRig rig(name,false,RigText(false),raster,0,value);
            Check(rig.active.condition.registration.photo_correction.has_value()==value.has_value(),(name+": the parent was read back from its file").c_str());
            const auto proposal=ProposeMat(rig,MatInputsOf(rig,rig.before,std::nullopt));
            Check(proposal.candidate.has_value(),(name+": a candidate is made").c_str());
            if(proposal.candidate)CheckPhotoCorrectionOfChild(*proposal.candidate,value,name);
        }
    }
}

// The differences of two JSON trees, as paths.
void DifferencesOf(const json::JsonValue& a,const json::JsonValue& b,const std::string& path,std::vector<std::string>& out){
    if(a.kind!=b.kind){out.push_back(path);return;}
    switch(a.kind){
    case json::JsonKind::object:{
        std::set<std::string> keys;
        for(const auto& [k,v]:a.object){(void)v;keys.insert(k);}
        for(const auto& [k,v]:b.object){(void)v;keys.insert(k);}
        for(const auto& k:keys){
            const auto ia=a.object.find(k),ib=b.object.find(k);
            if(ia==a.object.end() || ib==b.object.end())out.push_back(path+"/"+k);
            else DifferencesOf(ia->second,ib->second,path+"/"+k,out);
        }
        break;
    }
    case json::JsonKind::array:
        if(a.array.size()!=b.array.size()){out.push_back(path);break;}
        for(std::size_t i=0;i<a.array.size();++i)DifferencesOf(a.array[i],b.array[i],path+"/"+std::to_string(i),out);
        break;
    default:
        if(a.string!=b.string || a.boolean!=b.boolean)out.push_back(path);
    }
}
double NumberOf(const json::JsonValue& v){return std::strtod(v.string.c_str(),nullptr);}

// The new profile is the parent's but for the fields that the mat path writes.
void CheckProfileAgainstParent(const std::string& parent,const std::string& child,const rc::Proposal& p,const MatRig& rig,const std::string& what){
    const auto a=Tree(parent),b=Tree(child);
    std::vector<std::string> differences;
    DifferencesOf(a,b,"",differences);
    const std::vector<std::string> written{"/profileId","/cameras/CAM-A/projection/documentToImage","/cameras/CAM-B/projection/documentToImage","/calibration/tool","/calibration/provenanceId","/calibration/measuredAt",
        "/calibration/inputSha256","/calibration/fitResidualPixels","/calibration/rigMeasurements"};
    bool only_written=true;
    for(const auto& d:differences){
        bool allowed=false;
        for(const auto& w:written)allowed=allowed || d.rfind(w,0)==0;
        if(!allowed){only_written=false;std::cerr<<what<<": a field that the mat path does not write differs: "<<d<<'\n';}
    }
    Check(only_written,(what+": the new profile is the parent's but for the fields that the mat path writes").c_str());
    const auto& calibration=At(b,"calibration");
    Check(At(At(calibration,"tool"),"toolId").string==rc::kToolId && At(At(calibration,"tool"),"version").string==rc::kMatToolVersion,(what+": the tool").c_str());
    Check(At(calibration,"provenanceId").string=="pair-mat-"+p.estimate_record_sha256.substr(0,16),(what+": the provenance id").c_str());
    Check(At(At(calibration,"inputSha256"),"CAM-A").string==std::string(64,'1') && At(At(calibration,"inputSha256"),"CAM-B").string==std::string(64,'2'),(what+": the originals").c_str());
    CheckNear(NumberOf(At(At(At(calibration,"fitResidualPixels"),"CAM-A"),"rms")),0.3,0,what+": the fit of A");
    CheckNear(NumberOf(At(At(At(calibration,"fitResidualPixels"),"CAM-B"),"max")),0.7,0,what+": the fit of B");
    Check(At(b,"status").string=="draft" && At(b,"profileId").kind==json::JsonKind::null_value,(what+": a draft without an id").c_str());
    (void)rig;
}

// The right side of B's cover, the smallest over the rows of a span, in mm: the closed form of the matrix (no search).
double SmallestRightSide(const Mat& h,double top_mm,double bottom_mm,double pitch_mm){
    return std::min(RightmostX(h,top_mm+pitch_mm/2),RightmostX(h,bottom_mm-pitch_mm/2));
}
// The width that a raster of `width` pixels has once its right edge has followed B's right side from `before` to `after` over the rows between the two edges.
long long WidthAfterRightSideMoved(const Mat& before,const Mat& after,long long width,double top_mm,double bottom_mm,double pitch_mm){
    return width+std::llround((SmallestRightSide(after,top_mm,bottom_mm,pitch_mm)-SmallestRightSide(before,top_mm,bottom_mm,pitch_mm))/pitch_mm);
}

void MatNothingMoved(){
    for(const bool turned:{false,true}){
        const std::string name=turned?"mat: nothing moved, half turn":"mat: nothing moved, normal";
        const render::OutputRaster raster=ps::Raster(560000,400000,740000,470000,254);
        const MatRig rig(name,turned,RigText(turned),raster);
        const auto mi=MatInputsOf(rig,rig.before,std::nullopt);
        const auto p=ProposeMat(rig,mi);
        if(!p.candidate)std::cerr<<name<<": "<<p.detail<<'\n';
        Check(p.candidate.has_value() && p.refusals.empty() && !p.ready && p.mat.has_value() && p.display.has_new && p.display.has_mat,name.c_str());
        if(!p.candidate || !p.mat)continue;
        const auto& stage=p.mat->stage;
        Check(stage.ok && stage.numbering.decided && !stage.numbering.forced && p.mat->findings.empty(),(name+": the numbering is found").c_str());
        for(std::size_t c=0;c<2;++c)
            CheckNear(RelativeDifference(stage.matrices->document_to_image[c],Normalised3(rig.before[c])),0,1e-9,name+": the new matrix is the one the revision draws with");
        // the range is the parent's, to the bit
        Check(SameRaster(p.candidate->condition.raster,raster) && SameRaster(p.candidate->binding.parameters.raster,raster),(name+": the range is the parent's").c_str());
        // the new profile read back: both matrices are the stage's, bit for bit; the rest is the parent's but for what the path writes
        const auto read=RigProfileV2::Parse(p.candidate->profile_bytes).ValidateCalibrationForEvaluation(raster,render::Resampling::bilinear);
        Check(SameBitsOfMatrix(read.camera_a.document_to_image,stage.matrices->document_to_image[0]) && SameBitsOfMatrix(read.camera_b.document_to_image,stage.matrices->document_to_image[1]),
            (name+": the matrices of the profile are the stage's, bit for bit").c_str());
        CheckProfileAgainstParent(rig.profile,p.candidate->profile_bytes,p,rig,name);
        Check(p.mat->before[0]==rig.before[0] && p.mat->before[1]==rig.before[1],(name+": the matrices before are CurrentMatricesOf").c_str());
        Check(p.mat->range_looked && p.mat->bottom_cut_looked && p.mat->profile_looked && p.mat->creation_looked && p.mat->right_edge_looked,(name+": every step was looked at").c_str());
        Check(p.mat->right_edge.measured && p.mat->right_edge.findings.empty(),(name+": the right edge was measured").c_str());
        CheckNear(p.mat->right_edge.value_mm,0,1e-6,name+": nothing is left at the right edge");
        CheckNear(p.mat->bottom_cut_mm,0,1e-9,name+": nothing is given up at the bottom");
        // the lines on the screen are the constant's
        const auto& lines=p.display.mat_lines;
        Check(lines.lines.tilt_deg==mat::kRecalibrationStopLines.tilt_deg && lines.lines.bottom_cut_mm==mat::kRecalibrationStopLines.bottom_cut_mm &&
            lines.lines.right_edge_mm==mat::kRecalibrationStopLines.right_edge_mm && lines.lines.right_edge_error_mm==mat::kRecalibrationStopLines.right_edge_error_mm,(name+": the lines shown are the constant's").c_str());
        Check(lines.right_edge_state==rc::MatLineShown::inside && lines.bottom_cut_state==rc::MatLineShown::inside &&
            lines.tilt_state[0]==rc::MatLineShown::inside && lines.tilt_state[1]==rc::MatLineShown::inside,(name+": the states of the lines").c_str());
    }
}

// Camera A turned by 0.5 degrees and camera B moved by 4 mm and turned by 0.2 degrees on the drawing. The numbering is given (4 mm is 0.39 of a cell).
void MatBothMoved(){
    for(const bool turned:{false,true}){
        const std::string name=turned?"mat: both moved, half turn":"mat: both moved, normal";
        const render::OutputRaster raster=ps::Raster(560000,400000,740000,470000,254);
        const MatRig rig(name,turned,RigText(turned),raster);
        const Mat k=KOfProjection(rig.parent.parameters.camera_a);
        const std::array<Mat,2> truth{Mul3(PanOfCamera(k,0.5),rig.before[0]),Mul3(rig.before[1],Mul3(TranslateOnDrawing(4,0),TurnOnDrawing(0.2,650,280)))};
        const auto mi=MatInputsOf(rig,truth,mat::NumberChoice{1,10,-19});
        const auto p=ProposeMat(rig,mi);
        if(!p.candidate)std::cerr<<name<<": "<<p.detail<<'\n';
        Check(p.candidate.has_value() && p.refusals.empty() && p.mat.has_value(),name.c_str());
        if(!p.candidate || !p.mat)continue;
        const auto& stage=p.mat->stage;
        Check(stage.numbering.forced,(name+": the numbering is the given one").c_str());
        CheckNear(stage.camera[0].tilt_deg,0.5,1e-7,name+": camera A's tilt is the turn that it was given");
        CheckNear(stage.camera[1].tilt_deg,0.0,1e-7,name+": camera B is level");
        CheckNear(stage.camera[0].remainder_deg,0.5,1e-7,name+": what A's current calibration leaves");
        // the profile read back: both matrices are the stage's, bit for bit, and they are not the parent's
        const auto read=RigProfileV2::Parse(p.candidate->profile_bytes).ValidateCalibrationForEvaluation(p.candidate->condition.raster,render::Resampling::bilinear);
        Check(SameBitsOfMatrix(read.camera_a.document_to_image,stage.matrices->document_to_image[0]) && SameBitsOfMatrix(read.camera_b.document_to_image,stage.matrices->document_to_image[1]),
            (name+": the matrices of the profile are the stage's, bit for bit").c_str());
        Check(RelativeDifference(read.camera_a.document_to_image,rig.before[0])>1e-6 && RelativeDifference(read.camera_b.document_to_image,rig.before[1])>1e-6,(name+": both matrices are new").c_str());
        CheckProfileAgainstParent(rig.profile,p.candidate->profile_bytes,p,rig,name);
        // The mat's own nodes, drawn by the two new matrices, lie on one square grid: both cameras draw a node at the same place, and the cells are square.
        {
            const Mat a=stage.matrices->document_to_image[0],b=stage.matrices->document_to_image[1];
            double worst_between=0,worst_square=0,worst_right_angle=0;
            for(const int i:{66,70,74})for(const int j:{10,20,30}){
                const auto at=[&](int ii,int jj,std::size_t c){return DrawnBy(c==0?a:b,truth[c],{static_cast<double>(ii),static_cast<double>(jj)});};
                const auto p0=at(i,j,0),q0=at(i,j,1),p1=at(i+1,j,0),p2=at(i,j+1,0),q1=at(i+1,j,1),q2=at(i,j+1,1);
                worst_between=std::max({worst_between,std::hypot(p0.x-q0.x,p0.y-q0.y),std::hypot(p1.x-q1.x,p1.y-q1.y),std::hypot(p2.x-q2.x,p2.y-q2.y)});
                const double l1=std::hypot(p1.x-p0.x,p1.y-p0.y),l2=std::hypot(p2.x-p0.x,p2.y-p0.y);
                worst_square=std::max(worst_square,std::abs(l1-l2));
                worst_right_angle=std::max(worst_right_angle,std::abs((p1.x-p0.x)*(p2.x-p0.x)+(p1.y-p0.y)*(p2.y-p0.y)));
            }
            CheckNear(worst_between,0,1e-6,name+": both cameras draw a node at the same place (mm)");
            CheckNear(worst_square,0,1e-6,name+": the cells of the mat are square (mm)");
            CheckNear(worst_right_angle,0,1e-4,name+": the cells' sides are at a right angle (mm squared)");
        }
        // the range: the top, the bottom and the left are the parent's; the right edge has followed B's right side (the closed form of the matrices)
        const auto& r=p.candidate->condition.raster;
        Check(r.region_um.top==raster.region_um.top && r.region_um.bottom==raster.region_um.bottom && r.region_um.left==raster.region_um.left && r.dpi==raster.dpi,(name+": the rows are all kept").c_str());
        const long long expected=WidthAfterRightSideMoved(rig.before[1],stage.matrices->document_to_image[1],raster.width_pixels,MmOf(raster.region_um.top),MmOf(raster.region_um.bottom),25.4/raster.dpi);
        Check(std::llabs(static_cast<long long>(r.width_pixels)-expected)<=1,(name+": the right edge follows B's right side").c_str());
        if(std::llabs(static_cast<long long>(r.width_pixels)-expected)>1)std::cerr<<name<<": width "<<r.width_pixels<<", expected "<<expected<<'\n';
        Check(r.region_um.right!=raster.region_um.right,(name+": the right edge moved").c_str());
        Check(SameRaster(r,p.candidate->binding.parameters.raster),(name+": the candidate and its profile name one range").c_str());
        // the live view and the JPEG draw both cameras the same way
        LiveAndJpegOnReadBack(*p.candidate,raster,EdgesMoved::right_changed,name);
    }
}

// Camera A turned and B not: the tilt and what is left of it are the true ones, and the left edge of the range is the parent's.
void MatCameraATilted(){
    const std::string name="mat: only A is turned";
    const render::OutputRaster raster=ps::Raster(560000,400000,740000,470000,254);
    const MatRig rig(name,false,RigText(false),raster);
    const Mat k=KOfProjection(rig.parent.parameters.camera_a);
    const std::array<Mat,2> truth{Mul3(PanOfCamera(k,0.5),rig.before[0]),rig.before[1]};
    const auto p=ProposeMat(rig,MatInputsOf(rig,truth,mat::NumberChoice{1,10,-19}));
    Check(p.candidate.has_value() && p.refusals.empty() && p.mat.has_value(),name.c_str());
    if(!p.candidate || !p.mat)return;
    const auto& stage=p.mat->stage;
    CheckNear(stage.camera[0].tilt_deg,0.5,1e-7,name+": A's tilt");
    CheckNear(stage.camera[0].remainder_deg,0.5,1e-7,name+": what is left of it");
    CheckNear(stage.camera[0].current_tilt_deg,0.0,1e-7,name+": what A's calibration corrected");
    CheckNear(stage.camera[1].tilt_deg,0.0,1e-7,name+": B is level");
    CheckNear(stage.camera[1].remainder_deg,0.0,1e-7,name+": nothing is left for B");
    const auto& r=p.candidate->condition.raster;
    Check(r.region_um.left==raster.region_um.left && r.dpi==raster.dpi,(name+": the left edge and the DPI are the parent's").c_str());
}

// Camera B moved by 5 mm and nothing else: camera A's matrix is its own (the mat is drawn on A's drawing), and the right edge follows B. B's right side is
// near the raster's right edge in this rig.
void MatCameraBMoved(){
    for(const bool turned:{false,true}){
        const std::string name=turned?"mat: only B moved by 5 mm near its right side, half turn":"mat: only B moved by 5 mm near its right side, normal";
        // A whole number of pixels each way (0.1 mm), so that the live view's grid has the raster's size; 34 mm tall keeps the grid under its limit.
        const long long width_px=static_cast<long long>(std::floor((kRigRightMm-kRightSideReachMm-1.0-560.0)/0.1)),height_px=340;
        const render::OutputRaster raster{render::DocumentRegionUm{560000,436000,560000+width_px*100,436000+height_px*100},254,static_cast<std::uint32_t>(width_px),static_cast<std::uint32_t>(height_px)};
        const MatRig rig(name,turned,RigTextMovedLeft(turned,kRigMovedLeftMm),raster);
        const std::array<Mat,2> truth{rig.before[0],Mul3(rig.before[1],TranslateOnDrawing(5,0))};
        const auto p=ProposeMat(rig,MatInputsOf(rig,truth,mat::NumberChoice{1,10,-19}));
        if(!p.candidate)std::cerr<<name<<": "<<p.detail<<'\n';
        Check(p.candidate.has_value() && p.refusals.empty() && p.mat.has_value(),name.c_str());
        if(!p.candidate || !p.mat)continue;
        const auto& stage=p.mat->stage;
        CheckNear(RelativeDifference(stage.matrices->document_to_image[0],Normalised3(rig.before[0])),0,1e-9,name+": A's matrix is the one that it had");
        for(std::size_t i=0;i<4;++i){
            CheckNear(stage.camera[0].corners.length_mm[i],0.0,1e-6,name+": A's corner does not move");
            CheckNear(stage.camera[1].corners.length_mm[i],5.0,1e-6,name+": B's corner moves by 5 mm");
        }
        CheckNear(stage.frame.residual_max_mm[1],5.0,1e-6,name+": B's move from the current calibration");
        const auto& r=p.candidate->condition.raster;
        Check(r.region_um.top==raster.region_um.top && r.region_um.bottom==raster.region_um.bottom && r.region_um.left==raster.region_um.left,(name+": the rows and the left edge stay").c_str());
        const long long expected=WidthAfterRightSideMoved(rig.before[1],stage.matrices->document_to_image[1],raster.width_pixels,MmOf(raster.region_um.top),MmOf(raster.region_um.bottom),25.4/raster.dpi);
        Check(std::llabs(static_cast<long long>(r.width_pixels)-expected)<=1 && r.width_pixels+15<raster.width_pixels,(name+": the right edge moves with B's right side").c_str());
        LiveAndJpegOnReadBack(*p.candidate,raster,EdgesMoved::right,name);
    }
}

// Camera B moved up (and to the left): the rows at the bottom that B no longer sees are given up, by what B moved and no more, and the range stays inside
// the parent's. The bottom cut is counted from the root of the chain.
void MatCameraBUp(){
    for(const bool turned:{false,true}){
        const std::string name=turned?"mat: B moved up by 12 mm, half turn":"mat: B moved up by 12 mm, normal";
        const render::OutputRaster raster=ps::Raster(560000,400000,740000,470000,254);
        const MatRig rig(name,turned,RigText(turned),raster);
        const std::array<Mat,2> truth{rig.before[0],Mul3(rig.before[1],TranslateOnDrawing(0,12))};
        const auto p=ProposeMat(rig,MatInputsOf(rig,truth,mat::NumberChoice{1,10,-19}));
        if(!p.candidate)std::cerr<<name<<": "<<p.detail<<'\n';
        Check(p.candidate.has_value() && p.refusals.empty() && p.mat.has_value(),name.c_str());
        if(!p.candidate || !p.mat)continue;
        const auto& r=p.candidate->condition.raster;
        const double pitch=25.4/raster.dpi,seam_x=SeamXMm(rig.active.condition);
        const Mat b_new=p.mat->stage.matrices->document_to_image[1];
        const double allowed=LowestY(rig.before[1],seam_x)-LowestY(b_new,SeamXMm(p.candidate->condition));
        const double given_up=MmOf(raster.region_um.bottom)-MmOf(r.region_um.bottom);
        std::cerr<<name<<": given up "<<given_up<<" mm (B's lower end moved up by "<<allowed<<")\n";
        Check(allowed>11.9 && allowed<12.1,(name+": B's lower end moved up by what it was moved by").c_str());
        Check(given_up<=allowed+kColumnSlackMm && given_up>=allowed-pitch-kColumnSlackMm,(name+": the rows given up are what B moved, and no more").c_str());
        Check(r.region_um.top==raster.region_um.top && r.region_um.left==raster.region_um.left && r.region_um.right==raster.region_um.right && r.dpi==raster.dpi && r.region_um.bottom<raster.region_um.bottom,
            (name+": only the bottom edge moved, inwards").c_str());
        Check(p.mat->bottom_cut_looked && std::abs(p.mat->bottom_cut_mm-given_up)<1e-9 && p.mat->given_up_top==0 && std::llabs(p.mat->given_up_bottom-std::llround(given_up/pitch))<=1,(name+": the report says what was given up").c_str());
        Check(p.mat->has_allowed_rows && std::llabs(p.mat->allowed_bottom[1]-std::llround(allowed/pitch))<=2 && p.mat->allowed_bottom[0]==0,(name+": B's move is what allowed it, A's is not").c_str());
        Check(SameRaster(r,p.candidate->binding.parameters.raster),(name+": the candidate and its profile name one range").c_str());
        LiveAndJpegOnReadBack(*p.candidate,raster,EdgesMoved::bottom,name);
        if(turned)continue;

        // The bottom cut is counted from the root of the chain, and not from the parent. The root ends 25 mm below the parent, so the parent was already cut by
        // 25 mm; cutting 12 mm more is over the line (35 mm), whatever either cut was alone.
        {
            auto from_root=MatInputsOf(rig,truth,mat::NumberChoice{1,10,-19});
            from_root.root_bottom_um=raster.region_um.bottom+25000;
            const auto q=ProposeMat(rig,from_root);
            Check(!q.candidate && q.refusals.size()==1 && q.refusals.front()==rc::Refusal::mat_refused && ReasonOf(q,rc::Refusal::mat_refused)=="mat-bottom-cut-exceeded",(name+": cut again, it is over the line").c_str());
            Check(q.mat.has_value() && q.mat->bottom_cut_looked && !q.mat->profile_looked && !q.mat->creation_looked && !q.mat->right_edge_looked,(name+": what comes after the bottom cut is not looked at").c_str());
            if(q.mat)CheckNear(q.mat->bottom_cut_mm,25.0+given_up,1e-9,name+": the cut is counted from the root");
            Check(q.mat.has_value() && q.mat->bottom_cut_mm>36.5 && q.mat->bottom_cut_mm<37.5,(name+": 37 mm in all").c_str());
        }
        // the line: 35.000 mm is inside and 35.001 mm is over it
        {
            const std::int64_t new_bottom=r.region_um.bottom;
            auto inside=MatInputsOf(rig,truth,mat::NumberChoice{1,10,-19});
            inside.root_bottom_um=new_bottom+35000;
            const auto a=ProposeMat(rig,inside);
            Check(a.candidate.has_value() && a.refusals.empty() && a.mat.has_value() && a.mat->bottom_cut_mm==35.0,(name+": 35.000 mm is inside the line").c_str());
            auto over=inside;
            over.root_bottom_um=new_bottom+35001;
            const auto b=ProposeMat(rig,over);
            Check(!b.candidate && b.refusals.size()==1 && ReasonOf(b,rc::Refusal::mat_refused)=="mat-bottom-cut-exceeded" && b.mat.has_value() && b.mat->bottom_cut_mm==35.001,(name+": 35.001 mm is over the line").c_str());
            Check(b.display.mat_lines.bottom_cut_state==rc::MatLineShown::exceeded && b.display.mat_lines.bottom_cut_mm==35.001,(name+": the line is shown").c_str());
            Check(a.display.mat_lines.bottom_cut_state==rc::MatLineShown::inside && a.display.mat_lines.bottom_cut_mm==35.0,(name+": 35.000 mm is shown as inside").c_str());
        }
        // A root that ends above the parent's range is not an error (#470: a range decided anew for a camera turned a quarter may end below the root's,
        // and so may every revision that follows it). The cut is still counted from the root; once the new range ends below the root it is 0, never negative.
        {
            auto above_parent=MatInputsOf(rig,truth,mat::NumberChoice{1,10,-19});
            above_parent.root_bottom_um=raster.region_um.bottom-1;
            const auto a=ProposeMat(rig,above_parent);
            Check(a.candidate.has_value() && a.refusals.empty() && a.mat.has_value() && a.mat->bottom_cut_looked,(name+": a root above the parent's range still gives a candidate").c_str());
            if(a.mat)CheckNear(a.mat->bottom_cut_mm,given_up-0.001,1e-9,name+": the cut is what lies between the root's bottom and the new one");
            auto above_new=MatInputsOf(rig,truth,mat::NumberChoice{1,10,-19});
            above_new.root_bottom_um=r.region_um.bottom-1000;
            const auto b=ProposeMat(rig,above_new);
            Check(b.candidate.has_value() && b.refusals.empty() && b.mat.has_value() && b.mat->bottom_cut_looked && b.mat->bottom_cut_mm==0.0 &&
                b.mat->root_bottom_um==r.region_um.bottom-1000,(name+": a root that ends above the new range cuts nothing").c_str());
            Check(b.display.mat_lines.bottom_cut_state==rc::MatLineShown::inside && b.display.mat_lines.bottom_cut_mm==0.0,(name+": and the line shows 0").c_str());
        }
    }
}

// The rows of two cameras that moved: camera A's upper end and camera B's lower end moved, by 12 mm each; both are given up, by what each moved. The raster stays
// inside the parent's, and the left edge and the DPI are the parent's.
void MatRowsOfBoth(){
    for(const bool turned:{false,true}){
        const std::string name=turned?"mat range: A's top and B's bottom, half turn":"mat range: A's top and B's bottom, normal";
        const render::OutputRaster raster=ps::Raster(560000,5000,740000,470000,254);
        const MatRig rig(name,turned,RigText(turned),raster);
        const Mat a_old=rig.before[0],b_old=rig.before[1];
        const Mat a_new=Mul3(a_old,TranslateOnDrawing(0,-20)),b_new=Mul3(b_old,TranslateOnDrawing(0,12));
        auto a_after=rig.parent.parameters.camera_a;a_after.document_to_image=a_new;
        auto b_after=rig.parent.parameters.camera_b;b_after.document_to_image=b_new;
        render::OutputRaster r=raster;
        try{r=rc::ProposeRasterForCameras(rig.active.condition,rig.parent,a_after,b_after,rc::RasterPlacement::follow_camera_b,rc::SeamPlacement::band_center);}
        catch(const std::exception& e){std::cerr<<name<<": "<<e.what()<<'\n';Check(false,name.c_str());continue;}
        const double pitch=25.4/raster.dpi,x=SeamXMm(rig.active.condition);
        const double a_top=HighestY(a_new,x)-HighestY(a_old,x),b_bottom=LowestY(b_old,x)-LowestY(b_new,x);
        Check(a_top>19.9 && a_top<20.1 && b_bottom>11.9 && b_bottom<12.1,(name+": A's upper end moved by 20 mm and B's lower end by 12 mm").c_str());
        // A's upper end is now below the raster's top: the rows above it are the ones that A no longer sees.
        const double a_missing=HighestY(a_new,x)-MmOf(raster.region_um.top);
        Check(a_missing>4.5 && a_missing<5.5,(name+": A no longer sees the top 5 mm of the raster").c_str());
        const double top_given=MmOf(r.region_um.top)-MmOf(raster.region_um.top),bottom_given=MmOf(raster.region_um.bottom)-MmOf(r.region_um.bottom);
        std::cerr<<name<<": given up "<<top_given<<" mm at the top and "<<bottom_given<<" mm at the bottom\n";
        Check(top_given<=a_top+kColumnSlackMm && top_given>=a_missing-pitch-kColumnSlackMm,(name+": the rows at the top that A does not see are given up, by no more than A moved").c_str());
        Check(bottom_given<=b_bottom+kColumnSlackMm && bottom_given>=b_bottom-pitch-kColumnSlackMm,(name+": the rows at the bottom are given up by what B moved").c_str());
        Check(r.region_um.left==raster.region_um.left && r.dpi==raster.dpi && r.region_um.top>=raster.region_um.top && r.region_um.bottom<=raster.region_um.bottom && r.region_um.right<=raster.region_um.right+0,
            (name+": the range is inside the parent's, the left edge and the DPI stay").c_str());
        // only B moved: nothing at the top is given up
        {
            auto a_same=rig.parent.parameters.camera_a;a_same.document_to_image=a_old;
            const auto s=rc::ProposeRasterForCameras(rig.active.condition,rig.parent,a_same,b_after,rc::RasterPlacement::follow_camera_b,rc::SeamPlacement::band_center);
            Check(s.region_um.top==raster.region_um.top && s.region_um.bottom<raster.region_um.bottom,(name+": with A unmoved the top is the parent's").c_str());
        }
        // a camera A that does not see the left edge of the raster: it is refused, and no rows are given up for it
        {
            auto a_gone=rig.parent.parameters.camera_a;a_gone.document_to_image=Mul3(a_old,TranslateOnDrawing(600,0));
            bool refused=false;std::string sub;
            try{(void)rc::ProposeRasterForCameras(rig.active.condition,rig.parent,a_gone,b_after,rc::RasterPlacement::follow_camera_b,rc::SeamPlacement::band_center);}
            catch(const rc::RecalibrationRefused& e){refused=e.GetReason()==rc::Refusal::creation_check_failed;sub=e.GetSubReason();}
            Check(refused && sub=="left-edge-uncovered",(name+": a camera A that does not see the left edge is refused by name").c_str());
            bool kept_refused=false;
            try{(void)rc::ProposeRasterForCameras(rig.active.condition,rig.parent,a_gone,b_after,rc::RasterPlacement::keep,rc::SeamPlacement::band_center);}
            catch(const rc::RecalibrationRefused& e){kept_refused=e.GetSubReason()=="left-edge-uncovered";}
            Check(kept_refused,(name+": the same when the range is kept").c_str());
        }
    }
}

// The stop lines, the refusals that name the mat, and what is not looked at after a refusal.
void MatRefusals(){
    const render::OutputRaster raster=ps::Raster(560000,400000,740000,470000,254);
    const MatRig rig("mat: refusals",false,RigText(false),raster);
    const Mat k=KOfProjection(rig.parent.parameters.camera_a);
    const auto refused_by=[&](const rc::Proposal& p,const char* code,const std::string& what){
        Check(!p.candidate && !p.ready && p.refusals.size()==1 && p.refusals.front()==rc::Refusal::mat_refused && ReasonOf(p,rc::Refusal::mat_refused)==code,(what+": refused by "+code).c_str());
        Check(p.mat.has_value() && !p.mat->findings.empty() && std::string(mat::RefusalCode(p.mat->findings.front().refusal))==code,(what+": the report names it").c_str());
        Check(p.detail.find(code)!=std::string::npos,(what+": the log names it").c_str());
    };
    // #468: a right edge that the mat could not measure does not refuse the candidate. The candidate stays, nothing is refused, and the finding is kept in the
    // report of the right edge (the job offers the candidate with it). A right edge that was measured and is over its line stops, as before.
    const auto kept_with_edge=[&](const rc::Proposal& p,const char* code,const std::string& what){
        Check(p.candidate.has_value() && p.refusals.empty(),(what+": the candidate is kept and nothing is refused").c_str());
        Check(p.mat.has_value() && p.mat->findings.empty() && p.mat->right_edge_looked && !p.mat->right_edge.findings.empty() &&
            std::string(mat::RefusalCode(p.mat->right_edge.findings.front().refusal))==code,(what+": the report of the right edge names "+code).c_str());
    };
    // the tilt
    for(const auto& line:{std::pair<double,const char*>{3.70,"mat-tilt-exceeded"},std::pair<double,const char*>{3.40,"mat-tilt-boundary"}}){
        const std::string what="mat: A turned by "+std::to_string(line.first);
        const std::array<Mat,2> truth{Mul3(PanOfCamera(k,line.first),rig.before[0]),rig.before[1]};
        const auto p=ProposeMat(rig,MatInputsOf(rig,truth,mat::NumberChoice{1,10,-19},0.15));
        refused_by(p,line.second,what);
        if(!p.mat)continue;
        Check(!p.mat->range_looked && !p.mat->bottom_cut_looked && !p.mat->profile_looked && !p.mat->creation_looked && !p.mat->right_edge_looked,(what+": nothing after the stage is looked at").c_str());
        CheckNear(p.mat->stage.camera[0].tilt_deg,line.first,1e-7,what+": the tilt is reported");
        const auto& shown=p.display.mat_lines;
        Check(p.display.has_mat && shown.tilt_state[0]==(line.first>3.6?rc::MatLineShown::exceeded:rc::MatLineShown::boundary) && shown.tilt_state[1]==rc::MatLineShown::inside &&
            shown.lines.tilt_deg==mat::kRecalibrationStopLines.tilt_deg && shown.tilt_uncertainty_deg[0]==0.15,(what+": the line is shown").c_str());
        Check(shown.bottom_cut_state==rc::MatLineShown::not_looked && shown.right_edge_state==rc::MatLineShown::not_looked && shown.bottom_cut_mm==0 && shown.right_edge_mm==0 && shown.right_edge_error_mm==0,
            (what+": the lines of the steps that were not reached are not looked at").c_str());
        Check(!p.display.has_new,(what+": no new range is shown").c_str());
    }
    // a numbering that is found and does not decide: named by its own code, with the tilt in front of it when the tilt is over
    {
        const std::array<Mat,2> truth{rig.before[0],Mul3(rig.before[1],TranslateOnDrawing(3,4))};
        const auto p=ProposeMat(rig,MatInputsOf(rig,truth,std::nullopt));
        refused_by(p,"mat-alignment-fraction-over-line",std::string("mat: B moved by 5 mm, the numbering not given"));
        const std::array<Mat,2> both{Mul3(PanOfCamera(k,3.70),rig.before[0]),Mul3(rig.before[1],TranslateOnDrawing(3,4))};
        const auto q=ProposeMat(rig,MatInputsOf(rig,both,std::nullopt,0.15));
        refused_by(q,"mat-tilt-exceeded","mat: both over");
    }
    // the right edge, on the candidate itself: a camera B that is 3.2 mm off, one whose rows disagree by 1.2 mm, and none that can be measured
    {
        const auto base=MatInputsOf(rig,rig.before,std::nullopt);
        auto off=base;
        for(auto& node:off.intersections[1])node.normalised.x+=0.0032;
        const auto p=ProposeMat(rig,off);
        refused_by(p,"mat-right-edge-exceeded","mat: right edge 3.2 mm");
        if(p.mat){
            Check(p.mat->creation_looked && p.mat->right_edge_looked && p.mat->right_edge.measured,"mat: the right edge was measured");
            CheckNear(p.mat->right_edge.value_mm,3.2,0.02,"mat: the right edge's value");
            Check(p.display.mat_lines.right_edge_state==rc::MatLineShown::exceeded && p.display.has_new,"mat: the right edge's line is shown");
            CheckNear(p.display.mat_lines.right_edge_mm,3.2,0.02,"mat: the right edge's value is shown");
        }
        auto wobbly=base;
        for(auto& node:wobbly.intersections[1])node.normalised.x+=(node.i%2?0.0016:0.0004);   // 1.6 and 0.4 mm: 1.2 mm apart
        const auto q=ProposeMat(rig,wobbly);
        if(q.mat)std::cerr<<"rows 1.2 mm apart: "<<q.mat->right_edge.rows<<" rows, value "<<q.mat->right_edge.value_mm<<", spread "<<q.mat->right_edge.row_spread_mm<<", error "<<q.mat->right_edge.error_mm<<", "<<q.detail<<'\n';
        kept_with_edge(q,"mat-right-edge-unmeasurable","mat: right edge rows 1.2 mm apart");
        // An error over its line is a measurement that cannot be trusted, not a value over the line of 3 mm: the screen is told "unmeasurable".
        Check(q.display.mat_lines.right_edge_state==rc::MatLineShown::unmeasurable && q.display.mat_lines.right_edge_error_mm>1.0 &&
            q.display.mat_lines.right_edge_state!=rc::MatLineShown::exceeded,"mat: rows 1.2 mm apart are shown as unmeasurable, not as over the line");
        auto few=base;
        few.intersections[1].clear();
        const auto f=ProposeMat(rig,few);
        kept_with_edge(f,"mat-right-edge-too-few-nodes","mat: no nodes of B");
        Check(f.display.mat_lines.right_edge_state==rc::MatLineShown::unmeasurable && f.display.mat_lines.right_edge_mm==0,"mat: no nodes of B are shown as unmeasurable");
        // 2.8 mm is inside the line
        auto inside_line=base;
        for(auto& node:inside_line.intersections[1])node.normalised.x+=0.0028;
        const auto s=ProposeMat(rig,inside_line);
        Check(s.candidate.has_value() && s.refusals.empty() && s.mat.has_value() && s.mat->right_edge.measured,"mat: a right edge 2.8 mm off is inside the line");
        if(s.mat)CheckNear(s.mat->right_edge.value_mm,2.8,0.02,"mat: the right edge's value, inside");
        Check(s.display.mat_lines.right_edge_state==rc::MatLineShown::inside,"mat: a right edge 2.8 mm off is shown as inside");
    }
    // A stage that returned early did not measure the tilt: the screen is not told that the tilt is inside.
    {
        Check(rc::MatLines{}.tilt_state[0]==rc::MatLineShown::not_looked && rc::MatLines{}.tilt_state[1]==rc::MatLineShown::not_looked &&
            rc::MatLines{}.bottom_cut_state==rc::MatLineShown::not_looked && rc::MatLines{}.right_edge_state==rc::MatLineShown::not_looked,"mat: a line that nothing filled is not looked at");
        Check(rc::Display{}.mat_lines.tilt_state[1]==rc::MatLineShown::not_looked && rc::Display{}.mat_lines.right_edge_state==rc::MatLineShown::not_looked,"mat: a display that nothing filled is not looked at");
        const auto base=MatInputsOf(rig,rig.before,std::nullopt);
        const auto not_looked_at_all=[&](const rc::Proposal& p,const std::string& what){
            const auto& shown=p.display.mat_lines;
            Check(p.display.has_mat && p.mat.has_value() && !p.candidate,(what+": refused").c_str());
            Check(shown.tilt_state[0]==rc::MatLineShown::not_looked && shown.tilt_state[1]==rc::MatLineShown::not_looked && shown.bottom_cut_state==rc::MatLineShown::not_looked &&
                shown.right_edge_state==rc::MatLineShown::not_looked,(what+": no line is said to be inside or over").c_str());
            Check(shown.tilt_deg[0]==0 && shown.tilt_deg[1]==0 && shown.tilt_uncertainty_deg[0]==0 && shown.tilt_uncertainty_deg[1]==0,(what+": no number of the tilt is shown").c_str());
            Check(shown.lines.tilt_deg==mat::kRecalibrationStopLines.tilt_deg && shown.lines.right_edge_mm==mat::kRecalibrationStopLines.right_edge_mm,(what+": the lines themselves are shown").c_str());
        };
        auto broken=base;
        broken.stage.camera[0].lattice_to_plane[0]=std::numeric_limits<double>::quiet_NaN();
        const auto b=ProposeMat(rig,broken);
        refused_by(b,"mat-invalid-input","mat: a grid that is not finite");
        not_looked_at_all(b,"mat: a grid that is not finite");
        auto mirrored=base;
        for(std::size_t r=0;r<3;++r)mirrored.stage.camera[1].lattice_to_plane[r*3]=-mirrored.stage.camera[1].lattice_to_plane[r*3];
        const auto m=ProposeMat(rig,mirrored);
        refused_by(m,"mat-not-positively-oriented","mat: a mirrored grid");
        not_looked_at_all(m,"mat: a mirrored grid");
        auto small_band=base;
        small_band.stage.numbering_band.resize(3);
        const auto n=ProposeMat(rig,small_band);
        refused_by(n,"mat-invalid-input","mat: a band of three points");
        not_looked_at_all(n,"mat: a band of three points");
        // A refusal that comes after the tilt was read still says what the tilt is.
        auto no_frame=base;
        no_frame.stage.frame_samples.clear();
        const auto t=ProposeMat(rig,no_frame);
        refused_by(t,"mat-frame-degenerate","mat: no samples for the frame");
        Check(t.display.mat_lines.tilt_state[0]==rc::MatLineShown::inside && t.display.mat_lines.tilt_state[1]==rc::MatLineShown::inside &&
            t.display.mat_lines.bottom_cut_state==rc::MatLineShown::not_looked && t.display.mat_lines.right_edge_state==rc::MatLineShown::not_looked,
            "mat: a refusal after the tilt was read shows the tilt and nothing after it");
    }
    // the codes of the mat path and the codes of the path of one camera are two sets that have nothing in common
    {
        std::set<std::string> rc_codes,mat_codes;
        for(int v=static_cast<int>(rc::Refusal::no_overlap);v<=static_cast<int>(rc::Refusal::mat_refused);++v)rc_codes.insert(std::string(rc::RefusalCode(static_cast<rc::Refusal>(v))));
        for(const auto refusal:{mat::Refusal::invalid_input,mat::Refusal::not_positively_oriented,mat::Refusal::alignment_spread_over_line,mat::Refusal::alignment_fraction_over_line,
                mat::Refusal::alignment_second_close,mat::Refusal::shape_degenerate,mat::Refusal::frame_degenerate,mat::Refusal::tilt_exceeded,mat::Refusal::tilt_boundary,
                mat::Refusal::bottom_cut_exceeded,mat::Refusal::right_edge_unmeasurable,mat::Refusal::right_edge_exceeded,mat::Refusal::right_edge_too_few_nodes})
            mat_codes.insert(std::string(mat::RefusalCode(refusal)));
        bool shared=false;
        for(const auto& c:mat_codes)shared=shared || rc_codes.count(c)!=0;
        Check(!shared && rc_codes.size()==15 && mat_codes.size()==13,"the codes of the mat path and of the path of one camera are different strings");
        Check(rc::RefusalCode(rc::Refusal::mat_refused)=="mat-refused" && rc::RefusalCode(rc::Refusal::tilt_exceeded)=="tilt-exceeded","the codes of the path of one camera are what they were");
    }
}

// Where camera A has not moved, the raster of the two cameras is the raster of the path of camera B alone for the same move of B: two readings of one rule.
// The moves go up and to the left and turn B, over what the rows need and over what B's move allows, so that a change in how either reads the check's range
// (the columns that the seam and the lift of the paper can reach) shows as two rasters that differ.
void MatRasterAgreesWithPoseRaster(){
    for(const bool turned:{false,true}){
        const std::string name=turned?"mat range: the same raster as the path of one camera, half turn":"mat range: the same raster as the path of one camera, normal";
        const render::OutputRaster raster=ps::Raster(560000,300000,740000,470000,254);
        const MatRig rig(name,turned,RigText(turned),raster);
        const auto& camera_b=rig.parent.parameters.camera_b;
        const cr::PoseModel model(camera_b);
        std::vector<cr::PoseParameters> poses;
        for(const double move:{-6.0,-8.0,-10.0,-12.0,-16.0,-24.0})
            for(const double turn:{0.0,0.5,1.0,2.0,3.0,4.0,6.0}){
                auto pose=PoseForVertical(camera_b,move,turned);
                pose.rz_deg=turn;
                poses.push_back(pose);
            }
        {
            auto pose=PoseForShift(camera_b,-30.0,turned);
            pose.ty_mm=PoseForVertical(camera_b,-12.0,turned).ty_mm;
            poses.push_back(pose);
        }
        const auto why=[](const std::exception& e){
            const auto* refused=dynamic_cast<const rc::RecalibrationRefused*>(&e);
            return refused?std::string(rc::RefusalCode(refused->GetReason()))+"/"+refused->GetSubReason():std::string("invalid");
        };
        unsigned same=0,both_refused=0,different=0;
        for(const auto& pose:poses){
            std::optional<render::OutputRaster> by_pose,by_cameras;
            std::string refused_by_pose,refused_by_cameras;
            try{by_pose=rc::ProposeRaster(rig.active.condition,rig.parent,pose,rc::RasterPlacement::follow_camera_b,rc::SeamPlacement::band_center);}
            catch(const std::invalid_argument& e){refused_by_pose=why(e);}
            auto b_after=camera_b;
            b_after.document_to_image=model.CameraHomography(pose);
            try{by_cameras=rc::ProposeRasterForCameras(rig.active.condition,rig.parent,rig.parent.parameters.camera_a,b_after,rc::RasterPlacement::follow_camera_b,rc::SeamPlacement::band_center);}
            catch(const std::invalid_argument& e){refused_by_cameras=why(e);}
            if(by_pose && by_cameras && SameRaster(*by_pose,*by_cameras))++same;
            else if(!by_pose && !by_cameras && refused_by_pose==refused_by_cameras)++both_refused;
            else{
                ++different;
                std::cerr<<name<<": ty "<<pose.ty_mm<<" tx "<<pose.tx_mm<<" rz "<<pose.rz_deg<<": by the pose "<<(by_pose?std::to_string(by_pose->height_pixels)+"x"+std::to_string(by_pose->width_pixels):refused_by_pose)
                    <<", by the cameras "<<(by_cameras?std::to_string(by_cameras->height_pixels)+"x"+std::to_string(by_cameras->width_pixels):refused_by_cameras)<<'\n';
            }
        }
        std::cerr<<name<<": "<<same<<" the same, "<<both_refused<<" refused alike, "<<different<<" different\n";
        Check(different==0,(name+": no move gives another raster").c_str());
        Check(same>=15,(name+": most of the moves give a raster").c_str());
    }
}

// The range that the path of the mat returns is the one made with camera A's new matrix (the stage's), not with the matrix that A had. A is turned by 1 degree (the
// other way in the half turn, whose camera looks the other way), which lifts its lower end on the seam column a little, and the raster's bottom is set a few mm above
// the lower end that A had: with the new A rows at the bottom are given up, with the old A fewer. The candidate's range is then the range of the two new matrices to
// the bit, and it is not the range of the old A with the new B.
void MatRangeReadsNewCameraA(){
    for(const bool turned:{false,true}){
        const std::string name=turned?"mat range through the path: A's new matrix, half turn":"mat range through the path: A's new matrix, normal";
        const render::OutputRaster raster=ps::Raster(560000,400000,740000,476000,254);
        const MatRig rig(name,turned,RigText(turned),raster);
        const Mat k=KOfProjection(rig.parent.parameters.camera_a);
        const std::array<Mat,2> truth{Mul3(PanOfCamera(k,turned?-1.0:1.0),rig.before[0]),rig.before[1]};
        const auto in=MakeInputs(rig.active,nullptr,nullptr);
        const auto p=rc::ProposeFromMat(in,MatInputsOf(rig,truth,mat::NumberChoice{1,10,-19}),"{}");
        if(!p.candidate)std::cerr<<name<<": "<<p.detail<<'\n';
        Check(p.candidate.has_value() && p.refusals.empty() && p.mat.has_value() && p.mat->stage.matrices.has_value(),name.c_str());
        if(!p.candidate || !p.mat || !p.mat->stage.matrices)continue;
        const auto& matrices=*p.mat->stage.matrices;
        auto a_new=rig.parent.parameters.camera_a,a_old=rig.parent.parameters.camera_a;
        auto b_new=rig.parent.parameters.camera_b;
        a_new.document_to_image=matrices.document_to_image[0];a_old.document_to_image=rig.before[0];b_new.document_to_image=matrices.document_to_image[1];
        Check(RelativeDifference(a_new.document_to_image,a_old.document_to_image)>1e-6,(name+": the stage's A is not the A that the revision draws with").c_str());
        const auto with_new=rc::ProposeRasterForCameras(rig.active.condition,rig.parent,a_new,b_new,in.raster,in.seam);
        const auto with_old=rc::ProposeRasterForCameras(rig.active.condition,rig.parent,a_old,b_new,in.raster,in.seam);
        std::cerr<<name<<": new A "<<with_new.height_pixels<<" rows, old A "<<with_old.height_pixels<<" rows, candidate "<<p.candidate->condition.raster.height_pixels<<" rows\n";
        Check(!SameRaster(with_new,with_old),(name+": the scene tells the new A from the old one (the premise)").c_str());
        Check(SameRaster(p.candidate->condition.raster,with_new) && SameRaster(p.candidate->binding.parameters.raster,with_new),(name+": the candidate's range is the range of the new A, to the bit").c_str());
        Check(!SameRaster(p.candidate->condition.raster,with_old),(name+": it is not the range of the old A").c_str());
    }
}

// The stage reads the profile's own intrinsics, the sensor's size and the matrices that the revision draws with: what the caller puts in `MatCandidateInputs::stage`
// for them is overwritten, so that the stage, the raster and the screen cannot read different "before"s. Each of the three is made wild alone and the proposal is the
// same one to the bit.
void MatStageInputsAreTheProfilesOwn(){
    const render::OutputRaster raster=ps::Raster(560000,400000,740000,470000,254);
    const MatRig rig("mat: the stage's own inputs",false,RigText(false),raster);
    // Both cameras moved and turned, so that the corners of a picture move by different amounts and the size of the picture shows in the numbers.
    const Mat k=KOfProjection(rig.parent.parameters.camera_a);
    const std::array<Mat,2> truth{Mul3(PanOfCamera(k,0.5),rig.before[0]),Mul3(rig.before[1],Mul3(TranslateOnDrawing(4,0),TurnOnDrawing(0.2,650,280)))};
    const auto base=MatInputsOf(rig,truth,mat::NumberChoice{1,10,-19});
    const auto reference=ProposeMat(rig,base);
    Check(reference.candidate.has_value() && reference.refusals.empty() && reference.mat.has_value() && reference.mat->stage.matrices.has_value(),"mat: the stage's own inputs: the reference proposal");
    if(!reference.candidate || !reference.mat || !reference.mat->stage.matrices)return;
    const Mat wild_matrix{2.0,0.1,3.0,-0.1,2.0,4.0,0.0001,0.0002,1.0};
    for(const std::string field:{"intrinsics","size","matrix before"}){
        auto wild=base;
        for(std::size_t c=0;c<2;++c){
            auto& camera=wild.stage.camera[c];
            if(field=="intrinsics")camera.intrinsics={1234.5,987.25,17.5,23.75};
            else if(field=="size"){camera.image_width=100+static_cast<std::uint32_t>(c);camera.image_height=200+static_cast<std::uint32_t>(c);}
            else camera.current_document_to_image=wild_matrix;
        }
        const std::string what="mat: the stage's own inputs, "+field+" given wild";
        const auto q=ProposeMat(rig,wild);
        Check(q.candidate.has_value() && q.refusals.empty() && q.mat.has_value() && q.mat->stage.matrices.has_value(),(what+": the same candidate is made").c_str());
        if(!q.candidate || !q.mat || !q.mat->stage.matrices)continue;
        Check(q.candidate->text==reference.candidate->text && q.candidate->sha256==reference.candidate->sha256 && q.candidate->profile_bytes==reference.candidate->profile_bytes,(what+": the candidate is the same to the byte").c_str());
        Check(q.mat->before==reference.mat->before && q.mat->before[0]==rig.before[0] && q.mat->before[1]==rig.before[1],(what+": the matrices before are CurrentMatricesOf").c_str());
        bool same_numbers=true;
        for(std::size_t c=0;c<2;++c){
            const auto& x=q.mat->stage.camera[c];const auto& y=reference.mat->stage.camera[c];
            same_numbers=same_numbers && SameBitsOfMatrix(q.mat->stage.matrices->document_to_image[c],reference.mat->stage.matrices->document_to_image[c]) &&
                SameBits(x.tilt_deg,y.tilt_deg) && SameBits(x.current_tilt_deg,y.current_tilt_deg) && SameBits(x.remainder_deg,y.remainder_deg) &&
                SameBits(x.corners.max_mm,y.corners.max_mm) && SameBits(q.mat->stage.frame.residual_max_mm[c],reference.mat->stage.frame.residual_max_mm[c]);
        }
        Check(same_numbers && SameBits(q.mat->stage.frame.cell_mm,reference.mat->stage.frame.cell_mm) && SameBits(q.mat->right_edge.value_mm,reference.mat->right_edge.value_mm),(what+": the numbers of the stage are the same to the bit").c_str());
    }
}

// The readings of the two cameras' mat photographs become the inputs of the stage that they decide, number for number, and a reading that was refused becomes nothing.
void MatReadingsTurnIntoInputs(){
    std::array<rc::MatGridReading,2> readings;
    for(std::size_t c=0;c<2;++c){
        auto& r=readings[c];
        const double d=static_cast<double>(c)+1.0;
        r.measured=true;
        r.lattice_to_plane={0.0101*d,0.00031*d,-0.2127*d, -0.00027*d,0.0099*d,-0.1043*d, 0.000001*d,-0.0000007*d,1.0};
        r.tilt_deg_by_method={1.25*d,1.3*d,1.21*d};r.tilt_deg=1.25*d;r.method_spread_deg=0.0937*d;
        r.fit=rc::ProfileFit{0.41*d,1.73*d,static_cast<unsigned>(2000+c)};
        r.visible_fraction=0.7*d/2;r.lines={static_cast<unsigned>(21+c),static_cast<unsigned>(17+c)};r.settle_step_px=0.0123*d;
        for(int k=0;k<5+static_cast<int>(c);++k)r.nodes.push_back(mat::IntersectionNode{k-2,3*k-1,mat::Point{0.01*k*d-0.07,-0.02*k*d+0.031}});
    }
    const auto in=rc::MatInputsFromReadings(readings);
    bool same=true;
    for(std::size_t c=0;c<2;++c){
        for(std::size_t i=0;i<9;++i)same=same && SameBits(in.stage.camera[c].lattice_to_plane[i],readings[c].lattice_to_plane[i]);
        same=same && SameBits(in.stage.camera[c].method_spread_deg,readings[c].method_spread_deg);
        same=same && SameBits(in.fit[c].rms_px,readings[c].fit.rms_px) && SameBits(in.fit[c].max_px,readings[c].fit.max_px) && in.fit[c].points==readings[c].fit.points;
        same=same && in.intersections[c].size()==readings[c].nodes.size();
        for(std::size_t k=0;same && k<readings[c].nodes.size();++k){
            const auto& x=in.intersections[c][k];const auto& y=readings[c].nodes[k];
            same=same && x.i==y.i && x.j==y.j && SameBits(x.normalised.x,y.normalised.x) && SameBits(x.normalised.y,y.normalised.y);
        }
    }
    Check(same,"mat readings: the matrix, the spread, the fit and the intersections of each camera are the reading's, to the bit");
    // Each camera has its own: camera 0's reading is not given to camera 1 (and the other way round).
    Check(!SameBits(in.stage.camera[0].lattice_to_plane[0],in.stage.camera[1].lattice_to_plane[0]) && in.intersections[0].size()!=in.intersections[1].size(),"mat readings: the cameras are not swapped");
    // What the readings do not decide is left for the caller.
    bool untouched=in.root_bottom_um==0 && in.stage.numbering_band.empty() && in.stage.frame_samples.empty() && !in.stage.choice.has_value() && in.stage.nominal_cell_mm==0;
    for(std::size_t c=0;c<2;++c)untouched=untouched && in.stage.camera[c].image_width==0 && in.stage.camera[c].image_height==0 && in.stage.camera[c].intrinsics.fx_pixels==0;
    Check(untouched,"mat readings: the band, the samples, the numbering, the sizes and the root's edge are left to the caller");
    // A reading that was not measured is not turned into inputs, whichever camera it is, however many numbers it carries.
    for(const int refused:{0,1,2}){
        auto refusals=readings;
        for(std::size_t c=0;c<2;++c)
            if(refused==2 || static_cast<int>(c)==refused){refusals[c].measured=false;refusals[c].refusal="methods-disagree";}
        bool threw=false;
        try{(void)rc::MatInputsFromReadings(refusals);}catch(const std::invalid_argument&){threw=true;}
        Check(threw,("mat readings: a refused reading is not turned into inputs (case "+std::to_string(refused)+")").c_str());
    }
}

// The samples that the stage reads from the range: the band is centred on the middle of the seam column (not on the middle of the range), and the frame's samples are
// the range's 10 mm grid, split at that middle, each kept where the active revision's own matrix of that camera draws it inside the picture.
void MatSamplesFromTheRange(){
    const render::OutputRaster raster=ps::Raster(560000,400000,740000,470000,254);
    const auto active=MakeActive(FolderNameOf("mat: the samples"),RigText(false),MountOrientation::normal,raster,[](FixedCompositeConditionV3& c){TestRanges(c);c.seam.column=520;});
    const auto parent=BindFixedCompositeProfileV3(active.condition,RigText(false),kHash);
    const auto samples=rc::MatSamplesOf(active.condition,parent);
    const auto centre=cr::SurfaceOriginMm(active.condition.raster,active.condition.seam.column);
    const double middle_of_range_x=(MmOf(raster.region_um.left)+MmOf(raster.region_um.right))/2;
    Check(samples.numbering_band.size()==25,"mat samples: the band has 5 x 5 points");
    bool band_ok=samples.numbering_band.size()==25;
    for(std::size_t k=0;band_ok && k<25;++k){
        const int i=static_cast<int>(k/5)-2,j=static_cast<int>(k%5)-2;
        band_ok=std::abs(samples.numbering_band[k].x-(centre.x+10.0*i))<1e-9 && std::abs(samples.numbering_band[k].y-(centre.y+10.0*j))<1e-9;
    }
    Check(band_ok,"mat samples: the band is centred on the middle of the seam column, 10 mm apart");
    Check(std::abs(centre.x-middle_of_range_x)>5,"mat samples: the scene's seam is not at the middle of the range, so the two centres differ");
    const auto before=rc::CurrentMatricesOf(active.condition,parent);
    std::size_t expected=0,found_a=0,found_b=0;
    bool ok=true;
    const double left=MmOf(raster.region_um.left),right=MmOf(raster.region_um.right),top=MmOf(raster.region_um.top),bottom=MmOf(raster.region_um.bottom);
    for(int j=0;top+10.0*j<=bottom;++j)for(int i=0;left+10.0*i<=right;++i){
        const double x=left+10.0*i,y=top+10.0*j;
        const std::size_t camera=x<centre.x?0:1;
        render::Point at{};
        if(render::TryTransform(before[camera],{x,y},at) && at.x>=0 && at.x<=static_cast<double>(ps::kWidth)-1 && at.y>=0 && at.y<=static_cast<double>(ps::kHeight)-1)++expected;
    }
    for(const auto& s:samples.frame_samples){
        (s.camera==0?found_a:found_b)++;
        ok=ok && (s.camera==0)==(s.x_mm<centre.x) && std::abs(std::remainder(s.x_mm-left,10.0))<1e-9 && std::abs(std::remainder(s.y_mm-top,10.0))<1e-9;
        render::Point at{};
        ok=ok && render::TryTransform(before[static_cast<std::size_t>(s.camera)],{s.x_mm,s.y_mm},at) && at.x>=0 && at.x<=static_cast<double>(ps::kWidth)-1 && at.y>=0 && at.y<=static_cast<double>(ps::kHeight)-1;
    }
    Check(ok,"mat samples: every frame sample is on the 10 mm grid, on its camera's side of the seam's middle and inside that camera's picture");
    Check(samples.frame_samples.size()==expected && found_a>=3 && found_b>=1,"mat samples: no grid point that the picture shows is left out, and each camera has some");
}

// The numbering from the paper's content: the pose that R1 found replaces camera B's matrix before, so a calibration that is 4.5 cells off still gives the true
// numbering, and the numbering that the current calibration alone gives is not the true one.
void MatNumberingFromThePaper(){
    const render::OutputRaster raster=ps::Raster(560000,400000,740000,470000,254);
    const MatRig rig("mat: the numbering from the paper",false,RigText(false),raster);
    const cr::PoseModel model_b(rig.parent.parameters.camera_b);
    cr::PoseParameters pose{};
    pose.tx_mm=4.5*kMatCellMm;
    const std::array<Mat,2> truth{rig.before[0],Normalised3(model_b.CameraHomography(pose))};
    auto mi=MatInputsOf(rig,truth,std::nullopt);
    const auto in=MakeInputs(rig.active,nullptr,nullptr);
    const auto found=rc::PaperNumberingOf(in,mi,pose);
    const auto is_true=[](const mat::NumberChoice& c){return c.turns==1 && c.shift_x==10 && c.shift_y==-19;};
    Check(found.decided && found.findings.empty() && is_true(found.candidates[0].choice),"mat numbering: the true pose gives the true turn and integer");
    Check(found.decided && found.candidates[0].spread_cells<1e-6 && std::abs(found.candidates[0].fraction.x)<1e-6 && std::abs(found.candidates[0].fraction.y)<1e-6,"mat numbering: nothing is left of the fraction");
    // The current calibration alone (camera B 4.5 cells away from where it is): not the true integer, or no decision at all.
    const auto alone=ProposeMat(rig,mi);
    const bool alone_true=alone.mat.has_value() && alone.mat->stage.numbering.decided && is_true(alone.mat->stage.numbering.candidates[0].choice);
    Check(!alone_true,"mat numbering: the current calibration alone does not find the true integer");
    // With the paper's numbering the path makes the candidate, and camera B's matrix is where B truly is: it has moved 4.5 cells from the current calibration.
    if(!found.decided)return;
    mi.stage.choice=found.candidates[0].choice;
    mi.choice_from_paper=true;
    const auto p=ProposeMat(rig,mi);
    if(!p.candidate)std::cerr<<"mat numbering: "<<p.detail<<'\n';
    Check(p.candidate.has_value() && p.refusals.empty() && p.mat.has_value() && p.mat->stage.matrices.has_value(),"mat numbering: the path makes the candidate with the paper's numbering");
    if(!p.mat || !p.mat->stage.matrices)return;
    CheckNear(p.mat->stage.frame.residual_max_mm[1],4.5*kMatCellMm,1e-4,"mat numbering: camera B's move from the current calibration is what the pose says");
    CheckNear(p.mat->stage.camera[1].corners.max_mm,4.5*kMatCellMm,1e-4,"mat numbering: camera B's corners moved by that much");
    CheckNear(RelativeDifference(p.mat->stage.matrices->document_to_image[1],Normalised3(truth[1])),0,1e-6,"mat numbering: camera B's matrix is the true one");
    // A paper turn that is not the current calibration's own: the path refuses, and the refusal is the turn's.
    auto turned=mi;
    turned.stage.choice=mat::NumberChoice{(found.candidates[0].choice.turns+1)%4,found.candidates[0].choice.shift_x,found.candidates[0].choice.shift_y};
    const auto q=ProposeMat(rig,turned);
    Check(!q.candidate.has_value() && q.refusals==std::vector<rc::Refusal>{rc::Refusal::mat_refused} && rc::RefusalReasonOf(q,rc::Refusal::mat_refused)=="mat-turn-differs","mat numbering: a turn that is not the current calibration's is refused as mat-turn-differs");
    // The same choice taken as given (not from the paper) is not judged.
    turned.choice_from_paper=false;
    const auto r=ProposeMat(rig,turned);
    Check(rc::RefusalReasonOf(r,rc::Refusal::mat_refused)!="mat-turn-differs" && rc::RefusalReasonOf(r,rc::Refusal::mat_refused)!="mat-turn-undecided","mat numbering: a given choice that is not from the paper is not judged for its turn");
}

// The judgements of the turn and of the paper's shift, and the state of a shift from an estimate.
void MatPaperJudgements(){
    mat::NumberingResult n;
    n.decided=true;n.forced=true;n.current_turn_decided=true;n.forced_turn_differs_from_current=false;
    Check(!mat::JudgePaperTurn(n).has_value(),"mat paper: a turn that is the search's and clear passes");
    auto differs=n;differs.forced_turn_differs_from_current=true;
    Check(mat::JudgePaperTurn(differs)==mat::Refusal::turn_differs,"mat paper: a turn that is not the search's is refused");
    auto unclear=n;unclear.current_turn_decided=false;
    Check(mat::JudgePaperTurn(unclear)==mat::Refusal::turn_undecided,"mat paper: a search that cannot tell its best turn from the second is refused");
    unclear.forced_turn_differs_from_current=true;
    Check(mat::JudgePaperTurn(unclear)==mat::Refusal::turn_undecided,"mat paper: the unclear search is told first");
    auto found_not_given=n;found_not_given.forced=false;found_not_given.forced_turn_differs_from_current=true;
    Check(!mat::JudgePaperTurn(found_not_given).has_value(),"mat paper: a numbering that was found, not given, has no turn to compare");
    for(const auto code:{mat::Refusal::turn_undecided,mat::Refusal::turn_differs,mat::Refusal::paper_shift_over_line,mat::Refusal::paper_shift_doubtful,mat::Refusal::paper_shift_not_measured})
        Check(std::string(mat::RefusalCode(code)).rfind("mat-",0)==0,"mat paper: the codes of the paper's steps begin with mat-");
    // The line is the fraction of a cell that kAlignmentLines gives, along the length of the shift (not along each axis).
    const double cell=10.2,line=mat::kAlignmentLines.fraction_cells;
    Check(!mat::JudgePaperShift(0.24*cell,0,cell).has_value() && !mat::JudgePaperShift(0,-0.24*cell,cell).has_value(),"mat paper: 0.24 of a cell passes");
    Check(!mat::JudgePaperShift(line*cell,0,cell).has_value(),"mat paper: the line itself passes");
    Check(mat::JudgePaperShift(0.26*cell,0,cell)==mat::Refusal::paper_shift_over_line,"mat paper: 0.26 of a cell is over");
    Check(mat::JudgePaperShift(0.2*cell,0.2*cell,cell)==mat::Refusal::paper_shift_over_line,"mat paper: 0.2 of a cell on each axis (0.28 in all) is over");
    Check(mat::JudgePaperShift(0.1*cell,0.1*cell,cell)==std::nullopt,"mat paper: 0.14 of a cell in all passes");
    const double nan=std::numeric_limits<double>::quiet_NaN();
    Check(mat::JudgePaperShift(nan,0,cell).has_value() && mat::JudgePaperShift(0,0,0).has_value() && mat::JudgePaperShift(0,0,nan).has_value(),"mat paper: a value that is not a number or a cell that is not there is over");
    // The state of a shift from an estimate.
    cr::RegistrationLimits limits;
    limits.minimum_unique_blocks=3;
    cr::RegistrationResult determined;
    determined.diagnostics.coarse_shift.determined=true;
    determined.diagnostics.coarse_shift.pose.tx_mm=1.5;determined.diagnostics.coarse_shift.pose.ty_mm=-0.25;determined.diagnostics.coarse_shift.pose.rz_deg=0.3;
    const auto measured=rc::PaperShiftOf(determined,limits);
    Check(measured.state==rc::PaperShiftState::measured && measured.pose.tx_mm==1.5 && measured.pose.ty_mm==-0.25 && measured.pose.rz_deg==0,"mat paper: a coarse shift that was determined is measured, with its two translations only");
    cr::RegistrationResult shortage;
    shortage.state=cr::RegistrationState::undetermined;shortage.reasons={"too-few-points"};
    shortage.diagnostics.outer_iterations=1;shortage.diagnostics.coarse_vote.rival_anchor_support=0;
    const auto not_measured=rc::PaperShiftOf(shortage,limits);
    Check(not_measured.state==rc::PaperShiftState::not_measured && not_measured.reason=="too-few-points","mat paper: a lack of marks alone is not measured");
    cr::RegistrationResult doubt=shortage;
    doubt.reasons={"too-few-points","residual-shape"};
    const auto doubtful=rc::PaperShiftOf(doubt,limits);
    Check(doubtful.state==rc::PaperShiftState::doubtful && doubtful.reason=="residual-shape","mat paper: a reason that is not a lack of marks is doubtful");
    cr::RegistrationResult silent;
    Check(rc::PaperShiftOf(silent,limits).state==rc::PaperShiftState::doubtful,"mat paper: an estimate that says nothing is doubtful");
}

// The paper's shift in the mat path: without it the path is what it was, to the byte; with it, camera B's matrix is the stage's moved by its translations, the range
// and the profile read that matrix, and a shift that is over its line, or doubtful, is left out and reported (the candidate is the one of the mat alone).
void MatPaperShiftInThePath(){
    const render::OutputRaster raster=ps::Raster(560000,400000,740000,470000,254);
    const MatRig rig("mat: the paper's shift",false,RigText(false),raster);
    const Mat k=KOfProjection(rig.parent.parameters.camera_a);
    const std::array<Mat,2> truth{Mul3(PanOfCamera(k,0.5),rig.before[0]),Mul3(rig.before[1],TranslateOnDrawing(4,0))};
    auto mi=MatInputsOf(rig,truth,mat::NumberChoice{1,10,-19});
    const auto plain=ProposeMat(rig,mi);
    Check(plain.candidate.has_value() && plain.mat.has_value() && plain.mat->stage.matrices.has_value() && !plain.mat->paper_shift.has_value(),"mat shift: the path without a shift makes the candidate");
    if(!plain.candidate || !plain.mat || !plain.mat->stage.matrices)return;
    // An absent shift and a shift that was not measured are the same path, to the byte.
    auto none=mi;
    none.paper_shift=rc::PaperShift{};
    const auto not_measured=ProposeMat(rig,none);
    Check(not_measured.candidate.has_value() && not_measured.candidate->text==plain.candidate->text && not_measured.candidate->profile_bytes==plain.candidate->profile_bytes &&
        not_measured.mat->paper_shift.has_value() && not_measured.mat->paper_shift->state==rc::PaperShiftState::not_measured,"mat shift: a shift that was not measured changes nothing");
    // A shift of 0.1 of a cell: camera B's matrix is the stage's moved, camera A's is the stage's own.
    auto shifted=mi;
    rc::PaperShift shift;
    shift.state=rc::PaperShiftState::measured;shift.pose.tx_mm=0.7;shift.pose.ty_mm=-0.4;shift.pose.rz_deg=0.5;
    shifted.paper_shift=shift;
    const auto p=ProposeMat(rig,shifted);
    if(!p.candidate)std::cerr<<"mat shift: "<<p.detail<<'\n';
    Check(p.candidate.has_value() && p.refusals.empty() && p.mat.has_value() && p.mat->stage.matrices.has_value(),"mat shift: a shift inside its line makes the candidate");
    if(!p.mat || !p.mat->stage.matrices || !p.candidate)return;
    const auto& stage_b=plain.mat->stage.matrices->document_to_image[1];
    auto camera_b=rig.parent.parameters.camera_b;camera_b.document_to_image=stage_b;
    cr::PoseParameters translation{};translation.tx_mm=0.7;translation.ty_mm=-0.4;
    const Mat want=Normalised3(cr::PoseModel(camera_b).CameraHomography(translation));
    Check(SameBitsOfMatrix(p.mat->stage.matrices->document_to_image[1],want),"mat shift: camera B's matrix is the stage's, moved by the two translations (the rotation is only recorded)");
    Check(SameBitsOfMatrix(p.mat->stage.matrices->document_to_image[0],plain.mat->stage.matrices->document_to_image[0]),"mat shift: camera A's matrix is the stage's");
    const auto read=RigProfileV2::Parse(p.candidate->profile_bytes).ValidateCalibrationForEvaluation(p.candidate->condition.raster,render::Resampling::bilinear);
    Check(SameBitsOfMatrix(read.camera_b.document_to_image,want) && SameBitsOfMatrix(read.camera_a.document_to_image,plain.mat->stage.matrices->document_to_image[0]),"mat shift: the profile holds the shifted matrix of B and A's own");
    Check(p.mat->paper_shift.has_value() && p.mat->paper_shift->state==rc::PaperShiftState::measured && p.mat->paper_shift->pose.rz_deg==0.5,"mat shift: the report holds the shift that was given, rotation included");
    LiveAndJpegOnReadBack(*p.candidate,raster,EdgesMoved::right_changed,"mat shift");
    // The right edge is measured on the shifted matrices: a camera B that is moved by 0.7 mm to the right by the shift has its right side, and so the range, move with it.
    const long long expected=WidthAfterRightSideMoved(rig.before[1],p.mat->stage.matrices->document_to_image[1],raster.width_pixels,MmOf(raster.region_um.top),MmOf(raster.region_um.bottom),25.4/raster.dpi);
    Check(std::llabs(static_cast<long long>(p.candidate->condition.raster.width_pixels)-expected)<=1,"mat shift: the range follows the shifted matrix");
    // Over its line (0.3 of a cell), doubtful: the calibration is not stopped (#470). The shift is left out, so the candidate is the one of the mat alone
    // (the same as with no shift), and the report says which of the two it was, with the stage's own code.
    Check(!p.mat->paper_shift_left_out.has_value() && !not_measured.mat->paper_shift_left_out.has_value(),"mat shift: a shift inside its line, or not measured, is not left out");
    for(const auto& c:std::vector<std::pair<rc::PaperShift,const char*>>{
            {[]{rc::PaperShift s;s.state=rc::PaperShiftState::measured;s.pose.tx_mm=0.3*kMatCellMm;return s;}(),"mat-paper-shift-over-line"},
            {[]{rc::PaperShift s;s.state=rc::PaperShiftState::measured;s.pose.tx_mm=0.2*kMatCellMm;s.pose.ty_mm=0.2*kMatCellMm;return s;}(),"mat-paper-shift-over-line"},
            {[]{rc::PaperShift s;s.state=rc::PaperShiftState::doubtful;s.reason="residual-shape";return s;}(),"mat-paper-shift-doubtful"}}){
        auto left_out=mi;
        left_out.paper_shift=c.first;
        const auto q=ProposeMat(rig,left_out);
        Check(q.candidate.has_value() && q.refusals.empty() && q.mat.has_value() && q.mat->paper_shift_left_out.has_value() &&
            std::string(mat::RefusalCode(*q.mat->paper_shift_left_out))==c.second,(std::string("mat shift: left out as ")+c.second).c_str());
        if(!q.candidate || !q.mat)continue;
        Check(q.candidate->text==plain.candidate->text && q.candidate->profile_bytes==plain.candidate->profile_bytes,(std::string("mat shift: the candidate is the one of the mat alone, ")+c.second).c_str());
        Check(q.mat->paper_shift.has_value() && q.mat->paper_shift->state==c.first.state,(std::string("mat shift: the report holds the shift that was given, ")+c.second).c_str());
    }
}

// What the check of the new profile does to a candidate of the mat path, by the state of the paper's shift. The scene: the numbering that R1's pose gave is one cell
// off (the integer shift 11 where the true one is 10), a fraction of a cell that every judgement of the stage lets through. A calibration is not stopped here (#470): a
// check that did not pass keeps the candidate with the refusal that says what the check found, whatever the state of the paper's shift, and whether the candidate is
// offered is the job's decision (its finding numbering-not-confirmed, its policy for a check that looked wrong).
void MatCheckDecision(){
    const render::OutputRaster raster=ps::Raster(560000,400000,740000,470000,254);
    const MatRig rig("mat: the decision on the check",false,RigText(false),raster);
    const Mat k=KOfProjection(rig.parent.parameters.camera_a);
    const std::array<Mat,2> truth{Mul3(PanOfCamera(k,0.5),rig.before[0]),Mul3(rig.before[1],TranslateOnDrawing(4,0))};
    const auto base=ProposeMat(rig,MatInputsOf(rig,truth,mat::NumberChoice{1,11,-19}));
    Check(base.candidate.has_value() && base.refusals.empty(),"mat check: a numbering that is one cell off still makes a candidate to be judged");
    if(!base.candidate)return;
    cr::RegistrationLimits limits;
    limits.minimum_unique_blocks=3;
    const auto shift_of=[](rc::PaperShiftState state){rc::PaperShift s;s.state=state;if(state==rc::PaperShiftState::measured){s.pose.tx_mm=0.1;s.pose.ty_mm=0.1;}else s.reason="too-few-points";return s;};
    enum class CheckKind{verified,over_line,no_marks,doubt,out_of_range};
    const auto verification_of=[](CheckKind c){
        rc::Verification v;
        v.performed=true;
        v.limit_px=1.0;
        switch(c){
        case CheckKind::verified:v.state=cr::RegistrationState::verified;v.passed=true;break;
        case CheckKind::over_line:v.state=cr::RegistrationState::verified;v.passed=false;v.seam_displacement_px=2.0;break;
        case CheckKind::no_marks:v.state=cr::RegistrationState::undetermined;v.reasons={"too-few-points"};v.evidence.rival_anchor_support=0;v.evidence.outer_iterations=1;break;
        case CheckKind::doubt:v.state=cr::RegistrationState::undetermined;v.reasons={"too-few-points","residual-shape"};v.evidence.rival_anchor_support=0;v.evidence.outer_iterations=1;break;
        case CheckKind::out_of_range:v.state=cr::RegistrationState::out_of_envelope;v.reasons={"pose-out-of-range"};break;
        }
        return v;
    };
    // `kept`: the candidate is one that the rule before #470 dropped (Proposal::kept_despite_check); the whole path takes a candidate without the mark
    // from a later run before one with it.
    struct Row{rc::PaperShiftState shift;CheckKind check;bool ready;bool candidate;std::vector<rc::Refusal> refusals;const char* mat_reason;bool kept;};
    using S=rc::PaperShiftState;
    using R=rc::Refusal;
    const std::vector<Row> rows{
        {S::measured,CheckKind::verified,true,true,{},"",false},
        {S::not_measured,CheckKind::verified,true,true,{},"",false},
        {S::measured,CheckKind::no_marks,false,true,{R::reestimate_not_verified},"",false},
        {S::not_measured,CheckKind::no_marks,false,true,{R::reestimate_not_verified},"",true},
        {S::measured,CheckKind::doubt,false,true,{R::reestimate_not_verified},"",true},
        {S::not_measured,CheckKind::doubt,false,true,{R::reestimate_not_verified},"",true},
        {S::measured,CheckKind::out_of_range,false,true,{R::reestimate_not_verified},"",true},
        {S::not_measured,CheckKind::out_of_range,false,true,{R::reestimate_not_verified},"",true},
        // #468: a check that held and found a displacement over its line keeps the candidate (the job offers it with the number).
        {S::measured,CheckKind::over_line,false,true,{R::reestimate_displacement},"",false},
        {S::not_measured,CheckKind::over_line,false,true,{R::reestimate_displacement},"",false},
    };
    int index=0;
    for(const auto& row:rows){
        auto p=base;
        p.verification=verification_of(row.check);
        rc::JudgeMatCheck(p,shift_of(row.shift),limits);
        const std::string name="mat check: row "+std::to_string(index++);
        Check(p.ready==row.ready,(name+": ready").c_str());
        Check(p.candidate.has_value()==row.candidate,(name+": candidate").c_str());
        Check(p.refusals==row.refusals,(name+": refusals").c_str());
        Check(p.kept_despite_check==row.kept,(name+": the mark of a candidate that used to be dropped").c_str());
        Check(rc::RefusalReasonOf(p,R::mat_refused)==row.mat_reason,(name+": the mat path's reason").c_str());
        if(row.candidate && !row.ready)Check(p.candidate->text==base.candidate->text && p.candidate->profile_bytes==base.candidate->profile_bytes,(name+": the candidate is the one that was made").c_str());
        if(std::string(row.mat_reason).size())Check(p.mat.has_value() && !p.mat->findings.empty() && p.mat->findings.back().refusal==mat::Refusal::paper_shift_not_measured,(name+": the report holds the finding").c_str());
    }
    // A shift that was measured and left out (past its line) confirms the numbering no more than one that was not measured.
    {
        auto p=base;
        p.mat->paper_shift_left_out=mat::Refusal::paper_shift_over_line;
        p.verification=verification_of(CheckKind::no_marks);
        rc::JudgeMatCheck(p,shift_of(S::measured),limits);
        Check(p.candidate.has_value() && p.kept_despite_check,"mat check: with the shift left out, a check not made for want of marks is marked");
    }
    // The code is the mat stage's own, and is not the code of another refusal.
    Check(std::string(mat::RefusalCode(mat::Refusal::paper_shift_not_measured))=="mat-paper-shift-not-measured","mat check: the code of a shift that was not measured");
}

// #470: the numbering that the paper's content agrees with. The scene of MatCheckDecision: the numbering is whole cells off the true one. The paper's shift
// is told by a measurement that is exact here (the point of the paper that camera A shows at a place of the drawing, and the place of the drawing where the
// stage's matrix of camera B puts that same point), so that only the search is under test: it moves the numbering by the whole cells of the shift, each way
// round, and takes the one that the shift agrees with.
void MatNumberingByPaper(){
    const render::OutputRaster raster=ps::Raster(560000,400000,740000,470000,254);
    const MatRig rig("mat: the numbering by the paper",false,RigText(false),raster);
    const Mat k=KOfProjection(rig.parent.parameters.camera_a);
    const std::array<Mat,2> truth{Mul3(PanOfCamera(k,0.5),rig.before[0]),Mul3(rig.before[1],TranslateOnDrawing(4,0))};
    const mat::NumberChoice right{1,10,-19};
    const auto in=MakeInputs(rig.active,nullptr,nullptr);
    const render::Point at{650.0,435.0};
    int measured=0;
    // The paper's shift of camera B against `matrices`: the point of the paper that camera A shows at `at`, and how far from `at` the stage's matrix of camera B puts it.
    const auto exact=[&](const mat::NumberChoice&,const std::array<Mat,2>& matrices){
        ++measured;
        const auto on_paper=Project(render::Invert(Normalised3(truth[0])),Project(Normalised3(matrices[0]),at));
        const auto seen=Project(render::Invert(Normalised3(matrices[1])),Project(Normalised3(truth[1]),on_paper));
        rc::PaperShift s;
        s.state=rc::PaperShiftState::measured;s.pose.tx_mm=seen.x-at.x;s.pose.ty_mm=seen.y-at.y;
        return s;
    };
    const auto shift_of=[&](const rc::MatCandidateInputs& mi){
        const auto plain=ProposeMat(rig,mi);
        if(!plain.mat || !plain.mat->stage.matrices)throw std::runtime_error("the stage of the scene was not built");
        return std::pair<rc::PaperShift,double>{exact(*mi.stage.choice,plain.mat->stage.matrices->document_to_image),plain.mat->stage.frame.cell_mm};
    };
    // The true numbering: the shift is far under half a cell, and nothing is moved.
    {
        const auto mi=MatInputsOf(rig,truth,right);
        const auto [shift,cell]=shift_of(mi);
        measured=0;
        const auto found=rc::FindNumberingByPaper(in,mi,shift,cell,exact);
        std::cerr<<"mat numbering: the true numbering, shift "<<shift.pose.tx_mm<<" "<<shift.pose.ty_mm<<" mm, cell "<<cell<<" mm\n";
        Check(std::hypot(shift.pose.tx_mm,shift.pose.ty_mm)<0.25*cell,"mat numbering: the true numbering has a shift inside its line");
        Check(!found.has_value() && measured==0,"mat numbering: a shift under half a cell moves nothing and measures nothing");
    }
    // Whole cells off on one axis, on the other, and on both: the search comes back to the true numbering.
    for(const auto& off:std::vector<std::array<int,2>>{{1,0},{0,-2},{-1,5},{3,3}}){
        const mat::NumberChoice wrong{right.turns,right.shift_x+off[0],right.shift_y+off[1]};
        const auto mi=MatInputsOf(rig,truth,wrong);
        const auto [shift,cell]=shift_of(mi);
        const std::string name="mat numbering: off by ("+std::to_string(off[0])+","+std::to_string(off[1])+")";
        std::cerr<<name<<", shift "<<shift.pose.tx_mm<<" "<<shift.pose.ty_mm<<" mm, cell "<<cell<<" mm\n";
        Check(std::hypot(shift.pose.tx_mm,shift.pose.ty_mm)>0.5*cell,(name+": the shift is whole cells").c_str());
        measured=0;
        const auto found=rc::FindNumberingByPaper(in,mi,shift,cell,exact);
        Check(found.has_value(),(name+": a numbering is found").c_str());
        if(!found)continue;
        Check(found->choice.turns==right.turns && found->choice.shift_x==right.shift_x && found->choice.shift_y==right.shift_y,(name+": it is the true numbering").c_str());
        Check(found->moved_cells[0]==-off[0] && found->moved_cells[1]==-off[1],(name+": the cells that it was moved by").c_str());
        Check(found->shift.state==rc::PaperShiftState::measured && std::hypot(found->shift.pose.tx_mm,found->shift.pose.ty_mm)<0.25*cell,(name+": its shift is inside the line").c_str());
        Check(measured>=1 && measured<=8,(name+": at most the eight ways round are measured").c_str());
    }
    // Nothing to go by: a shift that was not measured or is doubtful, a shift past the most cells, and a measurement that never agrees.
    {
        const mat::NumberChoice wrong{right.turns,right.shift_x+1,right.shift_y};
        const auto mi=MatInputsOf(rig,truth,wrong);
        const auto [shift,cell]=shift_of(mi);
        for(const auto state:{rc::PaperShiftState::not_measured,rc::PaperShiftState::doubtful}){
            auto other=shift;other.state=state;
            Check(!rc::FindNumberingByPaper(in,mi,other,cell,exact).has_value(),"mat numbering: a shift that was not measured moves nothing");
        }
        auto beyond=shift;beyond.pose.tx_mm=(rc::kMatNumberingMoveMostCells+1)*cell;
        Check(!rc::FindNumberingByPaper(in,mi,beyond,cell,exact).has_value(),"mat numbering: a shift past the most cells moves nothing");
        const auto never=[&](const mat::NumberChoice&,const std::array<Mat,2>&){rc::PaperShift s;s.state=rc::PaperShiftState::measured;s.pose.tx_mm=0.9*cell;return s;};
        Check(!rc::FindNumberingByPaper(in,mi,shift,cell,never).has_value(),"mat numbering: no numbering is taken when none agrees");
        const auto unmeasured=[&](const mat::NumberChoice&,const std::array<Mat,2>&){return rc::PaperShift{};};
        Check(!rc::FindNumberingByPaper(in,mi,shift,cell,unmeasured).has_value(),"mat numbering: no numbering is taken when the shift cannot be measured again");
        // A stop that is asked for during the search ends it with nothing.
        auto stopped=MakeInputs(rig.active,nullptr,nullptr);
        bool stop=false;
        stopped.control.stop=[&]{return stop;};
        const auto stopping=[&](const mat::NumberChoice& c,const std::array<Mat,2>& m){stop=true;return exact(c,m);};
        Check(!rc::FindNumberingByPaper(stopped,mi,shift,cell,stopping).has_value(),"mat numbering: a stop ends the search with nothing");
    }
}

// The grid readings of two cameras whose true document-to-image matrices are `truth`, over a mat whose cell and turn are the scenes' (the camera's own numbering is
// MatInputsOf's): what a measurement of the mat photographs would report if it were exact.
std::array<rc::MatGridReading,2> ReadingsOfTruth(const MatRig& rig,const std::array<Mat,2>& truth){
    const auto mi=MatInputsOf(rig,truth,std::nullopt);
    std::array<rc::MatGridReading,2> readings;
    for(std::size_t c=0;c<2;++c){
        auto& r=readings[c];
        r.measured=true;
        r.lattice_to_plane=mi.stage.camera[c].lattice_to_plane;
        r.method_spread_deg=0.1;
        r.tilt_deg=1.0;
        r.tilt_deg_by_method={1.0,1.0,1.0};
        r.fit=mi.fit[c];
        r.visible_fraction=0.7;
        r.lines={20,20};
        r.nodes=mi.intersections[c];
    }
    return readings;
}

// How many cells further out camera B's grid is numbered in the scene of MatNarrowedRange: far enough for the seam not to hold over the ranges whole,
// near enough for it to hold over a share of them.
constexpr int kNarrowOverlapCells=3;
// How far camera B is moved apart in the scene of MatLastStageAnew: far enough for the range that follows the revision to collapse.
constexpr double kLastStageAnewShiftMm=85.0;

// The whole of the mat path on rendered pictures: the paper is a texture seen by both cameras, camera B has moved 30 mm, and the mat's grid is read exactly. The path finds
// the true numbering from the paper, makes a candidate that puts camera B where it is, and checks it.
void MatWholePath(){
    const Texture texture(7919317);
    const std::function<double(double,double)> paper=[&](double x,double y){return texture(x,y);};
    const render::OutputRaster raster=ps::Raster(560000,100000,740000,260000,254);
    // The check's line is 0.5 px here: on an exact geometry the estimator keeps about a tenth of a pixel of its own bias on these textures, which the tests' 0.05 px does not allow.
    const MatRig rig("mat: the whole path",false,RigText(false),raster,0.5);
    const Case c{"mat-whole-shift-30",30,0,0,false};
    const auto truth=TruthOf(c);
    const auto image_a=RenderFrame(truth.a,paper),image_b=RenderFrame(truth.b,paper);
    const auto readings=ReadingsOfTruth(rig,{truth.a,truth.b});
    const std::array<std::string,2> mat_sha{std::string(64,'3'),std::string(64,'4')};
    auto in=MakeInputs(rig.active,&image_a,&image_b);
    std::vector<std::string> stages;
    in.progress=[&](rc::Stage s){stages.emplace_back(rc::StageCode(s));};
    const auto p=rc::ProposeRecalibrationFromMat(in,readings,mat_sha,raster.region_um.bottom);
    std::cerr<<"mat whole: ready="<<p.ready<<" refusals";
    for(const auto r:p.refusals)std::cerr<<' '<<rc::RefusalCode(r);
    std::cerr<<" detail: "<<p.detail<<"; wide "<<p.wide.determined<<" tx "<<p.wide.pose.tx_mm<<"; verification "<<cr::RegistrationStateCode(p.verification.state)<<" seam "
        <<p.verification.seam_displacement_px<<" px (line "<<p.verification.limit_px<<")";
    if(p.mat&&p.mat->paper_shift)std::cerr<<"; shift state "<<static_cast<int>(p.mat->paper_shift->state)<<" tx "<<p.mat->paper_shift->pose.tx_mm<<" ty "<<p.mat->paper_shift->pose.ty_mm<<" ["<<p.mat->paper_shift->reason<<"]";
    std::cerr<<'\n';
    Check(p.wide_performed && p.wide.determined,"mat whole: R1 found camera B");
    Check(!stages.empty() && stages.front()=="wide-search" && stages.back()=="verify","mat whole: the stages are the wide search first and the check last");
    Check(p.mat.has_value() && p.mat->stage.numbering.forced && p.mat->stage.numbering.candidates[0].choice.turns==1 && p.mat->stage.numbering.candidates[0].choice.shift_x==10 &&
        p.mat->stage.numbering.candidates[0].choice.shift_y==-19,"mat whole: the numbering is the true one, found from the paper");
    Check(p.mat.has_value() && p.mat->paper_shift.has_value() && p.mat->paper_shift->state!=rc::PaperShiftState::doubtful,"mat whole: the paper's shift is not doubtful");
    Check(p.candidate.has_value() && p.refusals.empty() && p.ready && p.verification.performed && p.verification.passed,"mat whole: a candidate that the check passes");
    if(!p.candidate || !p.mat)return;
    const auto& cand=*p.candidate;
    const double after=WorstAlignment(MatrixOf(cand.binding.parameters.camera_a),MatrixOf(cand.binding.parameters.camera_b),truth,626.0,700.0);
    std::cerr<<"mat whole: seam misalignment after "<<after<<" px\n";
    Check(after<=0.5,"mat whole: the candidate puts camera B where the pair shows it");
    // The profile names the photographs on the mat alone as its inputs; the revision names the record and the pair with the drawing.
    {
        const auto profile=Tree(cand.profile_bytes);
        const auto& inputs=At(At(profile,"calibration"),"inputSha256");
        Check(At(inputs,"CAM-A").string==mat_sha[0] && At(inputs,"CAM-B").string==mat_sha[1],"mat whole: the profile's inputs are the photographs on the mat");
        Check(cand.condition.revision.change.report_sha256==p.estimate_record_sha256 && cand.condition.revision.change.pair_id==in.pair_id,"mat whole: the revision names the record and the pair with the drawing");
    }
    // The record: its schema, both numberings with four candidates, R1, the shift, the grid evidence; and no path.
    {
        const auto& text=p.estimate_record_text;
        const auto record=Tree(text);
        Check(At(record,"schema").string==std::string(rc::kMatEstimateRecordSchema) && At(record,"pairId").string==in.pair_id,"mat whole: the record's schema and pair");
        Check(At(At(record,"numberingFromPaper"),"candidates").array.size()==4 && At(At(record,"numberingFromCurrent"),"candidates").array.size()==4,"mat whole: four candidates of each numbering");
        const auto& shift=At(record,"paperShift");
        Check(shift.kind==json::JsonKind::object && At(shift,"state").string==(p.mat->paper_shift->state==rc::PaperShiftState::measured?"measured":"not-measured"),"mat whole: the shift in the record");
        Check(At(At(record,"wideSearch"),"correspondences").kind==json::JsonKind::number && At(At(At(record,"grid"),"CAM-B"),"latticeToPlane").array.size()==9,"mat whole: R1 and the grid evidence in the record");
        Check(At(At(record,"matOriginalSha256"),"CAM-A").string==mat_sha[0] && At(At(record,"originalSha256"),"CAM-A").string==in.original_a_sha256,"mat whole: both pairs' hashes in the record");
        Check(text.find(":\\")==std::string::npos && text.find("/Users")==std::string::npos && text.find("original.jpg")==std::string::npos,"mat whole: no path in the record");
        Check(kHash(std::vector<unsigned char>(text.begin(),text.end()))==p.estimate_record_sha256,"mat whole: the record's hash is the one that was computed");
    }
    // (The live view's against the JPEG's mapping of a candidate with the paper's shift is compared on a small range in MatPaperShiftInThePath: the live view's grid of this
    // range, 1800 x 1600 pixels at 254 dpi, is over its limit.)
}

// #470: two cameras whose covers overlap by little. Over the registration's whole ranges the seam cannot stay inside the overlap, and the path used to end
// there with no candidate. The range and the creation check can be made with the ranges held to a share of themselves (Inputs::alignment_range_share), and
// the candidate of a share keeps the ranges whole in its record. The scene is the one of the paper's shift with camera B's grid numbered whole cells
// further out, which is where the grid would put a camera B that stands that much further away (no picture is read on this path).
void MatNarrowedRange(){
    const render::OutputRaster raster=ps::Raster(560000,400000,740000,470000,254);
    const MatRig rig("mat: a narrow overlap",false,RigText(false),raster);
    const Mat k=KOfProjection(rig.parent.parameters.camera_a);
    const std::array<Mat,2> truth{Mul3(PanOfCamera(k,0.5),rig.before[0]),Mul3(rig.before[1],TranslateOnDrawing(4,0))};
    const auto at=[&](int cells,double share){
        auto in=MakeInputs(rig.active,nullptr,nullptr);
        in.alignment_range_share=share;
        return rc::ProposeFromMat(in,MatInputsOf(rig,truth,mat::NumberChoice{1,10+cells,-19}),"{}");
    };
    const auto code=[](const rc::Proposal& p){
        if(p.candidate)return std::string("candidate ")+std::to_string(p.candidate->condition.raster.width_pixels)+"x"+std::to_string(p.candidate->condition.raster.height_pixels);
        std::string text;
        for(const auto r:p.refusals)text+=std::string(text.empty()?"":" ")+std::string(rc::RefusalCode(r));
        return text+" ["+(p.refusals.empty()?std::string():rc::RefusalReasonOf(p,p.refusals.front()))+"]";
    };
    const int cells=kNarrowOverlapCells;
    const auto whole=at(cells,1.0);
    std::cerr<<"mat narrowed: ranges whole: "<<code(whole)<<'\n';
    const bool on_the_ranges=!whole.candidate && !whole.refusals.empty() && (whole.refusals.front()==rc::Refusal::creation_check_failed ||
        whole.refusals.front()==rc::Refusal::band_uncovered || whole.refusals.front()==rc::Refusal::range_collapsed);
    Check(on_the_ranges,"mat narrowed: over the ranges whole the path ends on the range or the creation check");
    // The largest share of the list that gives a candidate.
    std::optional<rc::Proposal> held;double share_held=0;
    for(const double share:rc::kNarrowedAlignmentShares){
        auto p=at(cells,share);
        std::cerr<<"mat narrowed: share "<<share<<": "<<code(p)<<'\n';
        if(p.candidate && !held){held=std::move(p);share_held=share;}
    }
    Check(held.has_value(),"mat narrowed: a share of the list gives a candidate");
    if(!held)return;
    Check(held->refusals.empty() && held->mat.has_value(),"mat narrowed: the candidate of a share has no refusal");
    // Its record keeps the ranges whole: the share is how the range and the check were made, not what the revision allows.
    const auto& made=held->candidate->condition.registration;
    const auto& active=rig.active.condition.registration;
    Check(made.envelope.position_mm==active.envelope.position_mm && made.envelope.rotation_deg==active.envelope.rotation_deg && made.envelope.tilt_deg==active.envelope.tilt_deg &&
        made.envelope.height_percent==active.envelope.height_percent,"mat narrowed: the candidate's record keeps the pose ranges whole");
    Check(made.surface_envelope.has_value()==active.surface_envelope.has_value() && (!made.surface_envelope || (made.surface_envelope->height_mm==active.surface_envelope->height_mm &&
        made.surface_envelope->tilt_deg==active.surface_envelope->tilt_deg)),"mat narrowed: the candidate's record keeps the paper's ranges whole");
    // It is of the narrowed kind: the creation check over the ranges whole does not hold for it.
    {
        const auto in=MakeInputs(rig.active,nullptr,nullptr);
        bool refused=false;
        try{MakeFixedCompositeCreationCheckV3(nullptr,CreationCheckOptionsV3{in.layer_two})(held->candidate->condition,held->candidate->binding);}
        catch(const std::invalid_argument&){refused=true;}
        Check(refused,"mat narrowed: over the ranges whole the candidate's creation check does not hold");
    }
    // Read back from its text, it is the same revision.
    Check(FormatFixedCompositeConditionV3(ParseFixedCompositeConditionV3(held->candidate->text))+"\n"==held->candidate->text,"mat narrowed: the candidate reads back from its text");
    // A share just under the whole is not the whole: it ends where the whole ends; and the same share twice gives the same bytes.
    Check(!at(cells,0.999999).candidate.has_value(),"mat narrowed: the ranges all but whole end as the whole");
    const auto again=at(cells,share_held);
    Check(again.candidate.has_value() && again.candidate->text==held->candidate->text && again.candidate->profile_bytes==held->candidate->profile_bytes,"mat narrowed: the same share gives the same candidate");
    // Where the whole ranges hold, the share changes nothing of a candidate but is not needed: the true numbering gives its candidate at the whole.
    Check(at(0,1.0).candidate.has_value(),"mat narrowed: the scene with the true numbering holds over the ranges whole");
    // A share that is not in (0, 1] is a mistake of the caller, on the whole path.
    {
        const std::array<std::string,2> mat_sha{std::string(64,'3'),std::string(64,'4')};
        const auto readings=ReadingsOfTruth(rig,truth);
        for(const double bad:{0.0,-0.5,1.5,std::numeric_limits<double>::quiet_NaN()}){
            auto wrong=MakeInputs(rig.active,nullptr,nullptr);
            wrong.alignment_range_share=bad;
            bool threw=false;
            try{(void)rc::ProposeRecalibrationFromMat(wrong,readings,mat_sha,raster.region_um.bottom);}catch(const std::invalid_argument&){threw=true;}
            Check(threw,"mat narrowed: a share outside (0, 1] is refused as a mistake");
            bool threw_at_the_stage=false;
            try{(void)at(cells,bad);}catch(const std::invalid_argument&){threw_at_the_stage=true;}
            Check(threw_at_the_stage,"mat narrowed: a share outside (0, 1] is refused as a mistake by the path without pictures too");
        }
    }
}

// #470: the choice among the shares of the registration's ranges (ChooseAmongShares), with runs that are told what to answer. The candidates are a
// real one of the mat path with the raster's height and rows set, so that only the choice is under test.
void MatShareChoice(){
    const render::OutputRaster raster=ps::Raster(560000,400000,740000,470000,254);
    const MatRig rig("mat: the choice among the shares",false,RigText(false),raster);
    const auto real=ProposeMat(rig,MatInputsOf(rig,rig.before,std::nullopt));
    Check(real.candidate.has_value(),"mat shares: the scene gives a candidate to copy");
    if(!real.candidate)return;
    // A candidate whose range decided anew is `rows_mm` tall out of 100 mm that both cameras see; `held_back`: the rule before #470 dropped it.
    const auto candidate=[&](double rows_mm,bool held_back){
        rc::Proposal p=real;
        p.kept_despite_check=held_back;
        auto& made=p.candidate->condition.raster;
        made.region_um.top=0;made.region_um.bottom=static_cast<std::int64_t>(rows_mm*1000.0);
        made.height_pixels=static_cast<unsigned>(rows_mm*10.0);
        if(!p.mat)p.mat.emplace();
        p.mat->range_anew=true;p.mat->range_anew_seen=rc::RangeAnewSeen{0.0,100.0};
        return p;
    };
    const auto refused=[](rc::Refusal r){rc::Proposal p;p.refusals={r};return p;};
    const auto on_ranges=[&]{return refused(rc::Refusal::creation_check_failed);};
    const auto rows_of=[](const rc::Proposal& p){return p.candidate?p.candidate->condition.raster.height_pixels/10.0:-1.0;};
    // One scene: what each share answers (a share that is not listed ends on the ranges), which share moves the numbering (0: none), what the ranges
    // whole answer when asked again, and at which call a stop is asked for (0: never).
    struct Scene {
        std::vector<std::pair<double,rc::Proposal>> answers;
        double numbering_moves_at{};
        std::optional<rc::Proposal> whole_again;
        int stop_at_call{};
        bool moved_from_the_start{};
        // The shares whose call says that a run inside it ended on the ranges although its answer ended on something else (a later run of the same call).
        std::vector<double> ended_inside;
    };
    struct Ran {rc::Proposal answer;std::vector<double> shares;};
    const auto choose=[&](const Scene& scene,double asked=1.0){
        Ran ran;
        bool moved=scene.moved_from_the_start,ended=false,stop=false;
        int whole_calls=0;
        rc::ShareRuns runs;
        runs.run=[&](double share){
            ran.shares.push_back(share);
            if(scene.stop_at_call>0 && static_cast<int>(ran.shares.size())>=scene.stop_at_call){stop=true;return refused(rc::Refusal::stopped);}
            if(scene.numbering_moves_at>0 && share==scene.numbering_moves_at)moved=true;
            rc::Proposal p=on_ranges();
            if(share==1.0 && ++whole_calls>1 && scene.whole_again)p=*scene.whole_again;
            else for(const auto& answer:scene.answers)if(answer.first==share)p=answer.second;
            // The flag is the call's own: an answer that ends elsewhere does not set it, unless the scene says that a run inside the call ended on the ranges.
            ended=std::find(scene.ended_inside.begin(),scene.ended_inside.end(),share)!=scene.ended_inside.end();
            return p;
        };
        runs.ended_on_the_ranges=[&]{return ended;};
        runs.numbering_moved=[&]{return moved;};
        runs.stop_asked=[&]{return stop;};
        ran.answer=rc::ChooseAmongShares(runs,asked);
        return ran;
    };
    const std::vector<double> all{1.0,0.7,0.5,0.35,0.25,0.15};
    {   // The ranges whole hold: the answer is theirs, no share is tried, and it carries no share.
        const auto r=choose({{{1.0,candidate(95,false)}}});
        Check(r.shares==std::vector<double>{1.0} && r.answer.candidate.has_value() && r.answer.alignment_range_share==1.0,"mat shares: the ranges whole hold, no share is tried");
    }
    {   // The ranges whole end on something else than the ranges: no share is tried.
        const auto r=choose({{{1.0,refused(rc::Refusal::mat_refused)}}});
        Check(r.shares==std::vector<double>{1.0} && !r.answer.candidate && r.answer.refusals==std::vector<rc::Refusal>{rc::Refusal::mat_refused},"mat shares: another refusal of the ranges whole is the answer");
    }
    {   // A share given by the caller is the only one tried.
        const auto r=choose({},0.5);
        Check(r.shares==std::vector<double>{0.5} && !r.answer.candidate,"mat shares: a share given by the caller is the only one tried");
    }
    {   // The largest share that holds most of the rows is taken at once, and the candidate carries the share.
        const auto r=choose({{{0.5,candidate(95,false)},{0.35,candidate(99,false)}}});
        Check(r.shares==std::vector<double>({1.0,0.7,0.5}) && r.answer.candidate.has_value() && r.answer.alignment_range_share==0.5 && rows_of(r.answer)==95,
            "mat shares: the largest share that holds most rows is taken at once and says its share");
    }
    {   // No share holds most of the rows: every share is tried, and the tallest candidate is the answer.
        const auto r=choose({{{0.7,candidate(40,false)},{0.35,candidate(70,false)},{0.15,candidate(60,false)}}});
        Check(r.shares==all && r.answer.alignment_range_share==0.35 && rows_of(r.answer)==70,"mat shares: without a share that holds most rows, the tallest candidate is the answer");
    }
    {   // A candidate that used to be dropped goes behind a checked one, however tall; alone, it is the answer.
        const auto r=choose({{{0.7,candidate(80,true)},{0.35,candidate(50,false)}}});
        Check(r.shares==all && r.answer.alignment_range_share==0.35 && !r.answer.kept_despite_check,"mat shares: a held-back candidate goes behind a checked one");
        const auto alone=choose({{{0.7,candidate(80,true)},{0.25,candidate(60,true)}}});
        Check(alone.answer.alignment_range_share==0.7 && alone.answer.kept_despite_check,"mat shares: held-back candidates alone, the tallest is the answer");
        const auto most=choose({{{0.7,candidate(95,true)},{0.35,candidate(99,false)}}});
        Check(most.shares==std::vector<double>({1.0,0.7}) && most.answer.alignment_range_share==0.7,"mat shares: a held-back candidate that holds most rows is taken at once");
    }
    {   // No candidate at any share: a run that ended on something else is the answer (with its share); when every run ended on the ranges, the whole's.
        const auto r=choose({{{0.5,refused(rc::Refusal::mat_refused)},{0.25,refused(rc::Refusal::no_overlap)}}});
        Check(r.shares==all && !r.answer.candidate && r.answer.refusals==std::vector<rc::Refusal>{rc::Refusal::mat_refused} && r.answer.alignment_range_share==0.5,
            "mat shares: without a candidate, the first run that ended elsewhere is the answer");
        const auto none=choose({});
        Check(none.shares==all && !none.answer.candidate && none.answer.refusals==std::vector<rc::Refusal>{rc::Refusal::creation_check_failed} && none.answer.alignment_range_share==1.0,
            "mat shares: every run on the ranges, the answer is the one of the ranges whole");
    }
    {   // Each of the three ways of ending on the ranges sends the path to the shares, by the answer alone (the flag is not set in these scenes).
        for(const auto way:{rc::Refusal::creation_check_failed,rc::Refusal::band_uncovered,rc::Refusal::range_collapsed}){
            const auto r=choose({{{1.0,refused(way)},{0.7,candidate(95,false)}}});
            Check(r.shares==std::vector<double>({1.0,0.7}) && r.answer.alignment_range_share==0.7,"mat shares: an answer that ends on the ranges sends the path to the shares");
        }
        // The ranges whole answer with something else, but a run inside that call ended on the ranges: the shares are tried all the same.
        Scene inside{{{1.0,refused(rc::Refusal::mat_refused)},{0.5,candidate(95,false)}}};
        inside.ended_inside={1.0};
        const auto i=choose(inside);
        Check(i.shares==std::vector<double>({1.0,0.7,0.5}) && i.answer.alignment_range_share==0.5,"mat shares: a run inside the call that ended on the ranges sends the path to the shares");
        // The same for a share: its answer ends elsewhere, a run inside it ended on the ranges, so it is not the answer of last resort.
        Scene share_inside{{{0.7,refused(rc::Refusal::mat_refused)},{0.35,refused(rc::Refusal::no_overlap)}}};
        share_inside.ended_inside={0.7};
        const auto s=choose(share_inside);
        Check(s.shares==all && s.answer.refusals==std::vector<rc::Refusal>{rc::Refusal::no_overlap} && s.answer.alignment_range_share==0.35,
            "mat shares: a share whose call ended on the ranges inside is passed over");
    }
    {   // The flag that is read for a share is the one of its own call, not the one of the ranges whole asked again after it.
        Scene scene{{{0.7,refused(rc::Refusal::mat_refused)}}};
        scene.numbering_moves_at=0.7;scene.ended_inside={1.0};
        const auto r=choose(scene);
        Check(r.shares==std::vector<double>({1.0,0.7,1.0,0.5,0.35,0.25,0.15}) && r.answer.refusals==std::vector<rc::Refusal>{rc::Refusal::mat_refused} && r.answer.alignment_range_share==0.7,
            "mat shares: asking the ranges whole again does not change what the share's own call said");
        // A stop while the ranges whole are asked again ends as stopped.
        Scene stopped{{{0.7,candidate(95,false)}}};
        stopped.numbering_moves_at=0.7;stopped.stop_at_call=3;
        const auto q=choose(stopped);
        Check(q.shares==std::vector<double>({1.0,0.7,1.0}) && !q.answer.candidate && std::find(q.answer.refusals.begin(),q.answer.refusals.end(),rc::Refusal::stopped)!=q.answer.refusals.end(),
            "mat shares: a stop while the ranges whole are asked again ends as stopped");
    }
    {   // A stop while the shares are tried ends at once as stopped.
        Scene scene{{{0.35,candidate(95,false)}}};
        scene.stop_at_call=3;
        const auto r=choose(scene);
        Check(r.shares.size()==3 && !r.answer.candidate && std::find(r.answer.refusals.begin(),r.answer.refusals.end(),rc::Refusal::stopped)!=r.answer.refusals.end(),
            "mat shares: a stop while the shares are tried ends as stopped");
    }
    {   // The numbering is moved by a run of a share: the ranges whole are asked once more, and a checked candidate of them is the answer, without a share.
        Scene scene{{{0.7,candidate(95,false)}}};
        scene.numbering_moves_at=0.7;scene.whole_again=candidate(98,false);
        const auto r=choose(scene);
        Check(r.shares==std::vector<double>({1.0,0.7,1.0}) && r.answer.alignment_range_share==1.0 && rows_of(r.answer)==98,"mat shares: after the numbering moved, the ranges whole are asked again and taken");
        // They still do not hold: the share's candidate is the answer, and they are not asked a third time.
        Scene still{{{0.7,candidate(40,false)},{0.5,candidate(95,false)}}};
        still.numbering_moves_at=0.7;
        const auto s=choose(still);
        Check(s.shares==std::vector<double>({1.0,0.7,1.0,0.5}) && s.answer.alignment_range_share==0.5,"mat shares: the ranges whole are asked again once only");
        // A held-back candidate of the ranges whole goes behind a checked candidate of a share, and before a held-back one of a share.
        Scene behind{{{0.7,candidate(95,false)}}};
        behind.numbering_moves_at=0.7;behind.whole_again=candidate(98,true);
        const auto b=choose(behind);
        Check(b.answer.alignment_range_share==0.7 && !b.answer.kept_despite_check,"mat shares: a held-back candidate of the ranges whole goes behind a checked one of a share");
        Scene before{{{0.7,candidate(95,true)}}};
        before.numbering_moves_at=0.7;before.whole_again=candidate(98,true);
        const auto f=choose(before);
        Check(f.answer.alignment_range_share==1.0 && f.answer.kept_despite_check && rows_of(f.answer)==98,"mat shares: a held-back candidate of the ranges whole goes before a held-back one of a share");
        // The numbering was moved before the shares: the ranges whole were already asked with it.
        Scene early{{{0.7,candidate(95,false)}}};
        early.moved_from_the_start=true;early.whole_again=candidate(98,false);
        const auto e=choose(early);
        Check(e.shares==std::vector<double>({1.0,0.7}) && e.answer.alignment_range_share==0.7,"mat shares: a numbering moved before the shares does not ask the ranges whole again");
    }
}

// #470: a calibration in a placement whose range follows the revision, with the right camera moved so far that the range it follows no longer holds
// (it collapses). The range is then decided anew as the last stage, from what the two cameras see, and the candidate says where the follow run ended
// (Proposal::range_anew_fallback begins with "follow:"). The ranges of the registration stay whole: no share is needed.
void MatLastStageAnew(){
    const Texture texture(7919317);
    const std::function<double(double,double)> paper=[&](double x,double y){return texture(x,y);};
    const render::OutputRaster raster=ps::Raster(560000,100000,740000,260000,254);
    const MatRig rig("mat: the last stage anew",false,RigText(false),raster,0.5);
    const Case c{"mat-last-stage-anew",kLastStageAnewShiftMm,0,0,false};
    const auto truth=TruthOf(c);
    const auto image_a=RenderFrame(truth.a,paper),image_b=RenderFrame(truth.b,paper);
    const auto readings=ReadingsOfTruth(rig,{truth.a,truth.b});
    const std::array<std::string,2> mat_sha{std::string(64,'3'),std::string(64,'4')};
    const auto in=MakeInputs(rig.active,&image_a,&image_b);
    const auto p=rc::ProposeRecalibrationFromMat(in,readings,mat_sha,raster.region_um.bottom);
    std::cerr<<"mat last stage: candidate="<<p.candidate.has_value()<<" share="<<p.alignment_range_share<<" fallback=["<<p.range_anew_fallback<<"] refusals";
    for(const auto r:p.refusals)std::cerr<<' '<<rc::RefusalCode(r);
    if(p.candidate)std::cerr<<" width "<<p.candidate->condition.raster.width_pixels<<" height "<<p.candidate->condition.raster.height_pixels;
    std::cerr<<'\n';
    Check(p.candidate.has_value(),"mat last stage: a candidate is made");
    Check(p.range_anew_fallback.rfind("follow:",0)==0,"mat last stage: the candidate says that the follow run ended on the range");
    Check(p.mat.has_value() && p.mat->range_anew,"mat last stage: the range was decided anew");
    Check(p.alignment_range_share==1.0,"mat last stage: the ranges of the registration stay whole");
    if(p.candidate){
        // The range decided anew is not the one of the revision it follows, and the candidate reads back from its text.
        const auto& made=p.candidate->condition.raster;
        Check(made.width_pixels!=raster.width_pixels || made.height_pixels!=raster.height_pixels,"mat last stage: the range is not the revision's");
        Check(FormatFixedCompositeConditionV3(ParseFixedCompositeConditionV3(p.candidate->text))+"\n"==p.candidate->text,"mat last stage: the candidate reads back from its text");
    }
}

// #470: how the range is decided for one share (ChooseAmongRanges), with runs that are told what to answer, and the measure that holds a range decided
// anew against the range that follows the revision (EdgesGivenUpMm, Inputs::raster_anew_keeps_rows; the owner, 2026-12-27: the range is decided anew in
// every placement, and that never costs a calibration what following the revision would have kept).
void MatRangeChoice(){
    using Region=render::DocumentRegionUm;
    // The measure: how far an edge of the range lies inside the other range's edge, both held to the range of the revision; the largest of the four edges.
    {
        const Region within{560000,400000,740000,470000};
        const auto at=[](std::int64_t left,std::int64_t top,std::int64_t right,std::int64_t bottom){return Region{left,top,right,bottom};};
        CheckNear(rc::EdgesGivenUpMm(within,within,within),0.0,0,"edges given up: the same range gives nothing up");
        CheckNear(rc::EdgesGivenUpMm(at(560000,420000,740000,470000),within,within),20.0,0,"edges given up: 20 mm at the top");
        CheckNear(rc::EdgesGivenUpMm(at(560000,400000,740000,460000),within,within),10.0,0,"edges given up: 10 mm at the bottom");
        CheckNear(rc::EdgesGivenUpMm(at(567000,400000,740000,470000),within,within),7.0,0,"edges given up: 7 mm at the left");
        CheckNear(rc::EdgesGivenUpMm(at(560000,400000,731000,470000),within,within),9.0,0,"edges given up: 9 mm at the right");
        CheckNear(rc::EdgesGivenUpMm(at(567000,420000,731000,460000),within,within),20.0,0,"edges given up: the largest of the four edges");
        CheckNear(rc::EdgesGivenUpMm(at(500000,300000,800000,600000),within,within),0.0,0,"edges given up: a range that holds more gives nothing up");
        // What either range holds outside the revision's range does not count.
        CheckNear(rc::EdgesGivenUpMm(at(560000,410000,740000,470000),at(560000,380000,740000,470000),within),10.0,0,"edges given up: the other range is held to the revision's range");
        CheckNear(rc::EdgesGivenUpMm(at(560000,380000,740000,470000),at(560000,390000,740000,470000),within),0.0,0,"edges given up: both above the revision's top give nothing up");
        // The other range holding less at one edge does not take away what is given up at another.
        CheckNear(rc::EdgesGivenUpMm(at(560000,420000,740000,470000),at(560000,400000,740000,440000),within),20.0,0,"edges given up: the other range's own loss elsewhere does not count");
        Check(rc::kRangeAnewGivesUpToleranceMm==5.0,"edges given up: the tolerance is 5 mm");
    }
    const render::OutputRaster raster=ps::Raster(560000,400000,740000,470000,254);
    const MatRig rig("mat: the choice among the ranges",false,RigText(false),raster);
    const auto real=ProposeMat(rig,MatInputsOf(rig,rig.before,std::nullopt));
    Check(real.candidate.has_value(),"mat ranges: the scene gives a candidate to copy");
    if(!real.candidate)return;
    using Base=rc::AnewBase;
    // A candidate over the rows from `top_mm` to `bottom_mm`. `anew`: of a run that decided the range anew, with the path's own measure `gives_up_mm`.
    const auto candidate=[&](double top_mm,double bottom_mm,bool held_back,bool anew,double gives_up_mm=0.0){
        rc::Proposal p=real;
        p.kept_despite_check=held_back;
        auto& made=p.candidate->condition.raster;
        made.region_um.top=static_cast<std::int64_t>(top_mm*1000.0);made.region_um.bottom=static_cast<std::int64_t>(bottom_mm*1000.0);
        if(!p.mat)p.mat.emplace();
        p.mat->range_anew=anew;p.mat->range_anew_gives_up_mm=gives_up_mm;
        return p;
    };
    const auto ended=[](rc::Refusal r,bool anew){rc::Proposal p;p.refusals={r};p.mat.emplace();p.mat->range_anew=anew;return p;};
    struct Call {bool anew;Base base;};
    struct Answer {bool anew;Base base;rc::Proposal answer;};
    struct Ran {rc::Proposal answer;std::vector<Call> calls;};
    // The answers by how the range is decided (the base is read only for a range decided anew); a run that is not listed ends on the creation check.
    const auto choose=[&](bool asked_anew,bool keeps_rows,const std::vector<Answer>& answers,int stop_at_call=0){
        Ran ran;
        bool stop=false;
        rc::RangeRuns runs;
        runs.run=[&](const rc::Inputs& run){
            ran.calls.push_back({run.raster_anew,run.raster_anew_base});
            if(stop_at_call>0 && static_cast<int>(ran.calls.size())>=stop_at_call){stop=true;return ended(rc::Refusal::stopped,run.raster_anew);}
            for(const auto& a:answers)if(a.anew==run.raster_anew && (!a.anew || a.base==run.raster_anew_base))return a.answer;
            return ended(rc::Refusal::creation_check_failed,run.raster_anew);
        };
        runs.stop_asked=[&]{return stop;};
        auto held=MakeInputs(rig.active,nullptr,nullptr);
        held.raster_anew=asked_anew;held.raster_anew_keeps_rows=keeps_rows;
        ran.answer=rc::ChooseAmongRanges(runs,held);
        return ran;
    };
    const auto calls_are=[](const Ran& ran,const std::vector<Call>& expected){
        if(ran.calls.size()!=expected.size())return false;
        for(std::size_t i=0;i<expected.size();++i)
            if(ran.calls[i].anew!=expected[i].anew || (expected[i].anew && ran.calls[i].base!=expected[i].base))return false;
        return true;
    };
    const auto top_of=[](const rc::Proposal& p){return p.candidate?static_cast<double>(p.candidate->condition.raster.region_um.top)/1000.0:-1.0;};
    const Call anew_cameras{true,Base::cameras},anew_narrow{true,Base::right_in_sheet},following{false,Base::cameras};
    // The revision's rows are 400 to 470 mm. "whole": a range over all of them; "short": one that begins 20 mm lower.
    const auto whole=[&](bool held_back,bool anew,double gives_up=0.0){return candidate(400,470,held_back,anew,gives_up);};
    const auto short_top=[&](bool held_back,bool anew,double gives_up=0.0){return candidate(420,470,held_back,anew,gives_up);};
    {   // A checked range decided anew that gives nothing up answers at once, with the flag and without it.
        for(const bool keeps:{true,false}){
            const auto r=choose(true,keeps,{{true,Base::cameras,whole(false,true)}});
            Check(calls_are(r,{anew_cameras}) && r.answer.candidate.has_value() && r.answer.range_anew_fallback.empty(),"mat ranges: a checked range decided anew that gives nothing up answers at once");
        }
    }
    {   // Over the tolerance by the path's measure: the following run is asked, and answers when it is checked and really keeps more.
        const auto r=choose(true,true,{{true,Base::cameras,short_top(false,true,20.0)},{false,Base::cameras,whole(false,false)}});
        Check(calls_are(r,{anew_cameras,following}) && top_of(r.answer)==400.0 && r.answer.range_anew_fallback=="rows" && !r.answer.mat->range_anew,
            "mat ranges: the following range answers when the range decided anew gives up 20 mm of the revision's rows");
    }
    {   // The same without the flag: the runs are those of before (the range decided anew answers at once).
        const auto r=choose(true,false,{{true,Base::cameras,short_top(false,true,20.0)},{false,Base::cameras,whole(false,false)}});
        Check(calls_are(r,{anew_cameras}) && top_of(r.answer)==420.0 && r.answer.range_anew_fallback.empty(),"mat ranges: without the flag the range decided anew answers at once, as before");
    }
    {   // Exactly at the tolerance: the following run is not asked.
        const auto r=choose(true,true,{{true,Base::cameras,candidate(405,470,false,true,5.0)},{false,Base::cameras,whole(false,false)}});
        Check(calls_are(r,{anew_cameras}) && top_of(r.answer)==405.0,"mat ranges: 5 mm given up is inside the tolerance, and no following run is made");
    }
    {   // The following run is asked, and does not answer: not checked, no candidate, or its own range keeps no more than the tolerance.
        const auto held_back=choose(true,true,{{true,Base::cameras,short_top(false,true,20.0)},{false,Base::cameras,whole(true,false)}});
        Check(calls_are(held_back,{anew_cameras,following}) && top_of(held_back.answer)==420.0 && held_back.answer.range_anew_fallback.empty() && !held_back.answer.kept_despite_check,
            "mat ranges: a held-back following candidate does not go before a checked range decided anew");
        const auto none=choose(true,true,{{true,Base::cameras,short_top(false,true,20.0)}});
        Check(calls_are(none,{anew_cameras,following}) && top_of(none.answer)==420.0,"mat ranges: a following run without a candidate leaves the range decided anew as the answer");
        const auto no_better=choose(true,true,{{true,Base::cameras,short_top(false,true,20.0)},{false,Base::cameras,candidate(417,470,false,false)}});
        Check(calls_are(no_better,{anew_cameras,following}) && top_of(no_better.answer)==420.0,"mat ranges: a following range that keeps 3 mm more does not answer");
        const auto stopped=choose(true,true,{{true,Base::cameras,short_top(false,true,20.0)},{false,Base::cameras,whole(false,false)}},2);
        Check(calls_are(stopped,{anew_cameras,following}) && !stopped.answer.candidate && stopped.answer.refusals==std::vector<rc::Refusal>{rc::Refusal::stopped},"mat ranges: a stop during the following run is the answer");
    }
    {   // The narrower base is held to the same measure: its checked candidate that gives up 20 mm does not answer before a checked following one.
        const std::vector<Answer> narrow_short{{true,Base::right_in_sheet,short_top(false,true,20.0)},{false,Base::cameras,whole(false,false)}};
        const auto r=choose(true,true,narrow_short);
        Check(calls_are(r,{anew_cameras,anew_narrow,following}) && top_of(r.answer)==400.0 && r.answer.range_anew_fallback=="rows" && !r.answer.mat->range_anew,
            "mat ranges: the following range answers when the range decided anew from the narrower base gives up 20 mm");
        const auto before=choose(true,false,narrow_short);
        Check(calls_are(before,{anew_cameras,anew_narrow}) && top_of(before.answer)==420.0 && before.answer.range_anew_fallback.rfind("creation-check-failed",0)==0,
            "mat ranges: without the flag the narrower base's candidate answers at once, as before");
        const auto inside=choose(true,true,{{true,Base::right_in_sheet,whole(false,true)},{false,Base::cameras,whole(false,false)}});
        Check(calls_are(inside,{anew_cameras,anew_narrow}) && inside.answer.mat->range_anew,"mat ranges: the narrower base's candidate that gives nothing up answers without a following run");
    }
    {   // Held-back candidates: the one of the range decided anew answers, unless it gives up more than the tolerance against a held-back following one.
        const std::vector<Answer> loses{{true,Base::cameras,short_top(true,true,20.0)},{false,Base::cameras,whole(true,false)}};
        const auto r=choose(true,true,loses);
        Check(calls_are(r,{anew_cameras,anew_narrow,following}) && top_of(r.answer)==400.0 && r.answer.range_anew_fallback=="rows" && r.answer.kept_despite_check,
            "mat ranges: of two held-back candidates the following one answers when the range decided anew gives up 20 mm");
        const auto before=choose(true,false,loses);
        Check(calls_are(before,{anew_cameras,anew_narrow,following}) && top_of(before.answer)==420.0 && before.answer.range_anew_fallback.empty(),
            "mat ranges: without the flag the held-back range decided anew answers, as before");
        const auto same=choose(true,true,{{true,Base::cameras,whole(true,true)},{false,Base::cameras,whole(true,false)}});
        Check(calls_are(same,{anew_cameras,anew_narrow,following}) && same.answer.mat->range_anew && same.answer.range_anew_fallback.empty(),
            "mat ranges: of two held-back candidates over the same rows the range decided anew answers");
        // A checked following candidate answers after a held-back range decided anew, as before, and says what the runs before it ended on.
        const auto checked=choose(true,true,{{true,Base::cameras,whole(true,true)},{false,Base::cameras,whole(false,false)}});
        Check(calls_are(checked,{anew_cameras,anew_narrow,following}) && !checked.answer.kept_despite_check && !checked.answer.mat->range_anew &&
            checked.answer.range_anew_fallback.rfind("no-candidate|",0)==0,"mat ranges: a checked following candidate answers after a held-back range decided anew");
    }
    {   // Not asked anew: the following range, and the range decided anew as the last stage only when the following run ends on the range.
        const auto follows=choose(false,false,{{false,Base::cameras,whole(false,false)}});
        Check(calls_are(follows,{following}) && follows.answer.candidate.has_value() && follows.answer.range_anew_fallback.empty(),"mat ranges: not asked anew, the following range answers");
        const auto last=choose(false,false,{{true,Base::right_in_sheet,whole(false,true)}});
        Check(calls_are(last,{following,anew_cameras,anew_narrow}) && last.answer.candidate.has_value() && last.answer.range_anew_fallback.rfind("follow:creation-check-failed",0)==0,
            "mat ranges: not asked anew, the range is decided anew as the last stage after the following run ended on the range");
        const auto other=choose(false,false,{{false,Base::cameras,ended(rc::Refusal::mat_refused,false)}});
        Check(calls_are(other,{following}) && !other.answer.candidate,"mat ranges: not asked anew, another refusal of the following run is the answer");
    }
    // The path's own measure is the one of the two ranges: a run with the flag says what its range decided anew gives up against the following range.
    {
        const auto base=MatInputsOf(rig,rig.before,std::nullopt);
        auto in=MakeInputs(rig.active,nullptr,nullptr);
        const auto follow=rc::ProposeFromMat(in,base,"{}");
        in.raster_anew=true;
        const auto plain=rc::ProposeFromMat(in,base,"{}");
        in.raster_anew_keeps_rows=true;
        const auto measured=rc::ProposeFromMat(in,base,"{}");
        Check(plain.mat.has_value() && plain.mat->range_anew && plain.mat->range_anew_gives_up_mm==0.0,"mat ranges: without the flag the path measures nothing against the following range");
        Check(measured.mat.has_value() && measured.mat->range_anew,"mat ranges: with the flag the range is still asked anew");
        std::cerr<<"mat ranges: anew candidate="<<measured.candidate.has_value()<<" follow candidate="<<follow.candidate.has_value()<<" gives up "
            <<(measured.mat?measured.mat->range_anew_gives_up_mm:-1.0)<<" mm; "<<measured.detail<<'\n';
        if(measured.candidate && follow.candidate && measured.mat)
            CheckNear(measured.mat->range_anew_gives_up_mm,rc::EdgesGivenUpMm(measured.candidate->condition.raster.region_um,follow.candidate->condition.raster.region_um,
                rig.active.condition.raster.region_um),1e-9,"mat ranges: the path's measure is the one of the two candidates' ranges");
        if(measured.candidate && plain.candidate)
            Check(measured.candidate->text==plain.candidate->text,"mat ranges: the flag does not change the candidate of a run");
    }
    // A revision whose bottom row lies 0.2 mm inside the cameras' cover (they see down to 481.2 mm): a range decided anew cannot hold that row over
    // the registration's ranges (the right camera may move 5 mm), the range that follows the revision keeps it, and the path says how much is given up.
    {
        const render::OutputRaster low=ps::Raster(560000,400000,740000,481000,254);
        const MatRig low_rig("mat: a revision down to the cameras' edge",false,RigText(false),low);
        const auto base=MatInputsOf(low_rig,low_rig.before,std::nullopt);
        auto in=MakeInputs(low_rig.active,nullptr,nullptr);
        in.raster_anew=true;
        const auto plain=rc::ProposeFromMat(in,base,"{}");
        in.raster_anew_keeps_rows=true;
        const auto measured=rc::ProposeFromMat(in,base,"{}");
        std::cerr<<"mat ranges, low: candidate="<<measured.candidate.has_value()<<" range looked="<<(measured.mat && measured.mat->range_looked)<<" gives up "
            <<(measured.mat?measured.mat->range_anew_gives_up_mm:-1.0)<<" mm; "<<measured.detail<<'\n';
        Check(plain.mat.has_value() && plain.mat->range_anew_gives_up_mm==0.0,"mat ranges, low: without the flag nothing is measured");
        Check(measured.mat.has_value() && measured.mat->range_anew && measured.mat->range_anew_gives_up_mm>0.0,"mat ranges, low: the path says that the range decided anew gives up rows");
        if(measured.candidate && measured.mat){
            const auto& made=measured.candidate->condition.raster.region_um;
            CheckNear(measured.mat->range_anew_gives_up_mm,static_cast<double>(low.region_um.bottom-made.bottom)/1000.0,1e-9,"mat ranges, low: what is given up is the rows below the range decided anew");
        }
    }
}

// The three lines of the mat path offered (rc::MatLinePolicy; the owner, 2026-12-27): past a line a run goes on and its report says so. Under `stop`,
// the default, a run ends as it always did (MatRefusals and MatCameraBUp hold that side). The scenes are those of MatRefusals.
void MatLinesOffered(){
    const render::OutputRaster raster=ps::Raster(560000,400000,740000,470000,254);
    const MatRig rig("mat: the lines offered",false,RigText(false),raster);
    const Mat k=KOfProjection(rig.parent.parameters.camera_a);
    const auto propose=[&](const rc::MatCandidateInputs& mi,rc::MatLinePolicy lines){
        auto in=MakeInputs(rig.active,nullptr,nullptr);
        in.mat_line_policy=lines;
        return rc::ProposeFromMat(in,mi,"{}");
    };
    const auto codes_of=[](const std::vector<mat::Finding>& findings){
        std::string text;
        for(const auto& f:findings)text+=(text.empty()?"":",")+std::string(mat::RefusalCode(f.refusal))+"@"+std::to_string(f.camera);
        return text;
    };
    const auto refused_by=[&](const rc::Proposal& p,const char* code,const std::string& what){
        Check(!p.candidate && p.refusals.size()==1 && p.refusals.front()==rc::Refusal::mat_refused && ReasonOf(p,rc::Refusal::mat_refused)==code,(what+": refused by "+code).c_str());
        Check(p.mat.has_value() && p.mat->over_line.empty(),(what+": nothing is listed as offered past a line").c_str());
    };
    Check(rc::Inputs{}.mat_line_policy==rc::MatLinePolicy::stop && mat::Inputs{}.tilt_line_refuses,"mat lines: the default stops at the lines");
    // The tilt: under offer_tilt and offer the stage gives its matrices, lists the tilt apart from its refusals, and the path goes on past the stage.
    for(const auto& line:{std::pair<double,mat::Refusal>{3.70,mat::Refusal::tilt_exceeded},std::pair<double,mat::Refusal>{3.40,mat::Refusal::tilt_boundary}}){
        const std::array<Mat,2> truth{Mul3(PanOfCamera(k,line.first),rig.before[0]),rig.before[1]};
        const auto mi=MatInputsOf(rig,truth,mat::NumberChoice{1,10,-19},0.15);
        const auto stopped=propose(mi,rc::MatLinePolicy::stop);
        const std::string code(mat::RefusalCode(line.second));
        refused_by(stopped,code.c_str(),"mat lines: A turned by "+std::to_string(line.first)+", stop");
        for(const auto lines:{rc::MatLinePolicy::offer_tilt,rc::MatLinePolicy::offer}){
            const std::string what="mat lines: A turned by "+std::to_string(line.first)+(lines==rc::MatLinePolicy::offer?", offer":", offer_tilt");
            const auto p=propose(mi,lines);
            Check(p.mat.has_value(),(what+": a report").c_str());
            if(!p.mat)continue;
            std::cerr<<what<<": candidate="<<p.candidate.has_value()<<" over ["<<codes_of(p.mat->over_line)<<"] "<<p.detail<<'\n';
            // Whether this one run gives a candidate is the range's business (with camera A turned this far, the rows of this revision do not hold
            // over the registration's ranges whole); MatLinesInTheSearch holds that the search gives one past the tilt.
            Check(ReasonOf(p,rc::Refusal::mat_refused).empty(),(what+": the mat stage refuses nothing").c_str());
            Check(p.mat->stage.ok && p.mat->stage.matrices.has_value() && p.mat->stage.findings.empty(),(what+": the stage gives its matrices and refuses nothing").c_str());
            Check(codes_of(p.mat->stage.over_line)==code+"@0",(what+": the stage lists the tilt of camera A apart").c_str());
            Check(!p.mat->over_line.empty() && codes_of({p.mat->over_line.front()})==code+"@0",(what+": the report lists it first").c_str());
            Check(p.mat->range_looked,(what+": the path goes on to the range").c_str());
            Check(ReasonOf(p,rc::Refusal::mat_refused)!=code,(what+": no refusal names the tilt").c_str());
            CheckNear(p.mat->stage.camera[0].tilt_deg,line.first,1e-7,what+": the tilt is reported");
            // The screen is told the same numbers and states whatever the policy.
            const auto& shown=p.display.mat_lines;const auto& before=stopped.display.mat_lines;
            Check(shown.tilt_state==before.tilt_state && shown.tilt_deg==before.tilt_deg && shown.tilt_uncertainty_deg==before.tilt_uncertainty_deg &&
                shown.lines.tilt_deg==mat::kRecalibrationStopLines.tilt_deg,(what+": the line is shown as under stop").c_str());
        }
    }
    const auto base=MatInputsOf(rig,rig.before,std::nullopt);
    const auto inside=propose(base,rc::MatLinePolicy::offer);
    Check(inside.candidate.has_value() && inside.refusals.empty() && inside.mat.has_value() && inside.mat->over_line.empty() && inside.mat->stage.over_line.empty(),
        "mat lines: a calibration inside every line lists nothing");
    {
        const auto same=propose(base,rc::MatLinePolicy::stop);
        Check(same.candidate.has_value() && inside.candidate.has_value() && same.candidate->text==inside.candidate->text && same.candidate->profile_bytes==inside.candidate->profile_bytes,
            "mat lines: inside every line the candidate is the same bytes under stop and under offer");
    }
    // The bottom cut: 36 mm since the first calibration. Only `offer` goes past it; the candidate is the one of the same run inside the line.
    {
        auto cut=base;
        cut.root_bottom_um=raster.region_um.bottom+36000;
        refused_by(propose(cut,rc::MatLinePolicy::stop),"mat-bottom-cut-exceeded","mat lines: 36 mm cut, stop");
        refused_by(propose(cut,rc::MatLinePolicy::offer_tilt),"mat-bottom-cut-exceeded","mat lines: 36 mm cut, offer_tilt");
        const auto p=propose(cut,rc::MatLinePolicy::offer);
        Check(p.candidate.has_value() && p.refusals.empty() && p.mat.has_value() && p.mat->findings.empty(),"mat lines: 36 mm cut, offer: the candidate is made and nothing is refused");
        if(p.mat){
            Check(codes_of(p.mat->over_line)=="mat-bottom-cut-exceeded@-1","mat lines: 36 mm cut, offer: the report lists the bottom cut");
            Check(p.mat->bottom_cut_looked && p.mat->profile_looked && p.mat->creation_looked && p.mat->right_edge_looked,"mat lines: 36 mm cut, offer: the steps after the bottom cut are looked at");
            Check(p.mat->bottom_cut_mm>35.0 && p.display.mat_lines.bottom_cut_state==rc::MatLineShown::exceeded && p.display.mat_lines.bottom_cut_mm==p.mat->bottom_cut_mm,
                "mat lines: 36 mm cut, offer: the line is shown as exceeded, with its number");
        }
        Check(p.candidate.has_value() && inside.candidate.has_value() && p.candidate->text==inside.candidate->text,"mat lines: 36 mm cut, offer: the candidate is the one of the run inside the line");
    }
    // The right edge: measured, 3.2 mm off. Only `offer` keeps the candidate; an edge that could not be measured lists nothing (it never refused).
    {
        auto off=base;
        for(auto& node:off.intersections[1])node.normalised.x+=0.0032;
        refused_by(propose(off,rc::MatLinePolicy::stop),"mat-right-edge-exceeded","mat lines: right edge 3.2 mm, stop");
        refused_by(propose(off,rc::MatLinePolicy::offer_tilt),"mat-right-edge-exceeded","mat lines: right edge 3.2 mm, offer_tilt");
        const auto p=propose(off,rc::MatLinePolicy::offer);
        Check(p.candidate.has_value() && p.refusals.empty() && p.mat.has_value() && p.mat->findings.empty(),"mat lines: right edge 3.2 mm, offer: the candidate stays and nothing is refused");
        if(p.mat){
            Check(codes_of(p.mat->over_line)=="mat-right-edge-exceeded@-1" || codes_of(p.mat->over_line)=="mat-right-edge-exceeded@1","mat lines: right edge 3.2 mm, offer: the report lists the right edge");
            Check(p.mat->right_edge.measured && !p.mat->right_edge.findings.empty(),"mat lines: right edge 3.2 mm, offer: measured, and its own findings stay");
            CheckNear(p.mat->right_edge.value_mm,3.2,0.02,"mat lines: right edge 3.2 mm, offer: the value");
            Check(p.display.mat_lines.right_edge_state==rc::MatLineShown::exceeded,"mat lines: right edge 3.2 mm, offer: the line is shown as exceeded");
        }
        Check(p.candidate.has_value() && inside.candidate.has_value() && p.candidate->text==inside.candidate->text,"mat lines: right edge 3.2 mm, offer: the candidate is the one of the run inside the line");
        auto few=base;
        few.intersections[1].clear();
        const auto f=propose(few,rc::MatLinePolicy::offer);
        Check(f.candidate.has_value() && f.refusals.empty() && f.mat.has_value() && f.mat->over_line.empty() && !f.mat->right_edge.measured && !f.mat->right_edge.findings.empty(),
            "mat lines: a right edge that could not be measured is not listed as past its line");
        // Both at once: each is listed, the bottom cut before the right edge.
        auto both=off;
        both.root_bottom_um=raster.region_um.bottom+36000;
        const auto b=propose(both,rc::MatLinePolicy::offer);
        Check(b.candidate.has_value() && b.mat.has_value() && b.mat->over_line.size()==2 && b.mat->over_line[0].refusal==mat::Refusal::bottom_cut_exceeded &&
            b.mat->over_line[1].refusal==mat::Refusal::right_edge_exceeded,"mat lines: the bottom cut and the right edge together are both listed");
    }
}

// The choice among the runs that ended on the bottom cut or on the right edge (ChooseAmongLineRuns), with runs that are told what to answer.
void MatLineRunChoice(){
    const render::OutputRaster raster=ps::Raster(560000,400000,740000,470000,254);
    const MatRig rig("mat: the choice among the runs on a line",false,RigText(false),raster);
    const auto real=ProposeMat(rig,MatInputsOf(rig,rig.before,std::nullopt));
    Check(real.candidate.has_value(),"mat line runs: the scene gives a candidate to copy");
    if(!real.candidate)return;
    const auto candidate=[&](bool held_back){rc::Proposal p=real;p.kept_despite_check=held_back;return p;};
    const auto refused=[](rc::Refusal r){rc::Proposal p;p.refusals={r};return p;};
    using Base=rc::AnewBase;
    struct Answer {rc::LineRun run;rc::Proposal answer;};
    struct Ran {std::optional<rc::Proposal> answer;std::vector<rc::LineRun> order;};
    const auto same=[](const rc::LineRun& x,const rc::LineRun& y){return x.share==y.share && x.raster_anew==y.raster_anew && x.base==y.base;};
    // `stop_at_call`: the call at which a stop is asked for (0: never). A run that is not listed gives no candidate.
    const auto choose=[&](const std::vector<rc::LineRun>& ended,const std::vector<Answer>& answers,int stop_at_call=0){
        Ran ran;
        bool stop=false;
        rc::LineRuns runs;
        runs.run=[&](const rc::LineRun& run){
            ran.order.push_back(run);
            if(stop_at_call>0 && static_cast<int>(ran.order.size())>=stop_at_call){stop=true;return refused(rc::Refusal::stopped);}
            for(const auto& answer:answers)if(same(answer.run,run))return answer.answer;
            return refused(rc::Refusal::creation_check_failed);
        };
        runs.stop_asked=[&]{return stop;};
        ran.answer=rc::ChooseAmongLineRuns(ended,runs);
        return ran;
    };
    const rc::LineRun whole_anew{1.0,true,Base::cameras},whole_narrow{1.0,true,Base::right_in_sheet},whole_follow{1.0,false,Base::cameras};
    const rc::LineRun half_anew{0.5,true,Base::cameras},half_follow{0.5,false,Base::cameras},most_follow{0.7,false,Base::cameras};
    const auto order_is=[&](const Ran& ran,const std::vector<rc::LineRun>& expected){
        if(ran.order.size()!=expected.size())return false;
        for(std::size_t i=0;i<expected.size();++i)if(!same(ran.order[i],expected[i]))return false;
        return true;
    };
    {   // Nothing ended on a line: nothing is run and there is no answer.
        const auto r=choose({},{});
        Check(!r.answer && r.order.empty(),"mat line runs: no run on a line, no answer");
    }
    {   // No run gives a candidate: every run is run once, and there is no answer.
        const auto r=choose({half_anew,whole_follow,whole_anew},{});
        Check(!r.answer && order_is(r,{whole_follow,whole_anew,half_anew}),"mat line runs: no candidate, every run once, the largest share first in the order given");
    }
    {   // The first checked candidate of the largest share answers; no later run is made.
        const auto r=choose({whole_anew,whole_narrow,whole_follow,half_anew},{{whole_narrow,candidate(false)},{whole_follow,candidate(false)},{half_anew,candidate(false)}});
        Check(r.answer && r.answer->candidate && !r.answer->kept_despite_check && r.answer->alignment_range_share==1.0 && order_is(r,{whole_anew,whole_narrow}),
            "mat line runs: the first checked candidate of the largest share answers at once");
    }
    {   // Within one share a checked candidate goes before a held-back one that came first.
        const auto r=choose({whole_anew,whole_follow,half_anew},{{whole_anew,candidate(true)},{whole_follow,candidate(false)},{half_anew,candidate(false)}});
        Check(r.answer && r.answer->candidate && !r.answer->kept_despite_check && order_is(r,{whole_anew,whole_follow}),"mat line runs: a checked candidate of the same share goes before a held-back one");
    }
    {   // A held-back candidate of a larger share answers before a checked one of a smaller share, and the smaller share is not run.
        const auto r=choose({half_anew,whole_anew,whole_follow},{{whole_anew,candidate(true)},{half_anew,candidate(false)}});
        Check(r.answer && r.answer->candidate && r.answer->kept_despite_check && r.answer->alignment_range_share==1.0 && order_is(r,{whole_anew,whole_follow}),
            "mat line runs: a held-back candidate of the larger share answers, and the smaller share is not run");
    }
    {   // The answer carries its share.
        const auto r=choose({half_follow,most_follow},{{half_follow,candidate(false)}});
        Check(r.answer && r.answer->candidate && r.answer->alignment_range_share==0.5 && order_is(r,{most_follow,half_follow}),"mat line runs: the answer of a share carries the share");
    }
    {   // A stop is the answer at once.
        const auto r=choose({whole_anew,whole_follow},{{whole_follow,candidate(false)}},1);
        Check(r.answer && !r.answer->candidate && r.answer->refusals==std::vector<rc::Refusal>{rc::Refusal::stopped} && r.order.size()==1,"mat line runs: a stop is the answer at once");
    }
}

// The search of ProposeRecalibrationFromMat with the lines offered, on rendered pictures (the scene of MatWholePath with the first calibration's range ending
// 36 mm below this one's: every run of the search ends on the bottom cut). Under `stop` and `offer_tilt` the calibration ends there; under `offer` the run is
// made once more past the line, and the candidate says so.
void MatLinesInTheSearch(){
    const Texture texture(7919317);
    const std::function<double(double,double)> paper=[&](double x,double y){return texture(x,y);};
    const render::OutputRaster raster=ps::Raster(560000,100000,740000,260000,254);
    const MatRig rig("mat: the lines in the search",false,RigText(false),raster,0.5);
    const Case c{"mat-lines-shift-30",30,0,0,false};
    const auto truth=TruthOf(c);
    const auto image_a=RenderFrame(truth.a,paper),image_b=RenderFrame(truth.b,paper);
    const auto readings=ReadingsOfTruth(rig,{truth.a,truth.b});
    const std::array<std::string,2> mat_sha{std::string(64,'3'),std::string(64,'4')};
    const std::int64_t root=raster.region_um.bottom+36000;
    for(const auto lines:{rc::MatLinePolicy::stop,rc::MatLinePolicy::offer_tilt}){
        auto in=MakeInputs(rig.active,&image_a,&image_b);
        in.mat_line_policy=lines;
        const auto p=rc::ProposeRecalibrationFromMat(in,readings,mat_sha,root);
        Check(!p.candidate && !p.refusals.empty() && p.refusals.front()==rc::Refusal::mat_refused && ReasonOf(p,rc::Refusal::mat_refused)=="mat-bottom-cut-exceeded" &&
            p.range_anew_fallback.rfind("lines:",0)!=0,"mat lines search: without the lines offered the calibration ends on the bottom cut");
    }
    auto in=MakeInputs(rig.active,&image_a,&image_b);
    in.mat_line_policy=rc::MatLinePolicy::offer;
    const auto p=rc::ProposeRecalibrationFromMat(in,readings,mat_sha,root);
    std::cerr<<"mat lines search: candidate="<<p.candidate.has_value()<<" ready="<<p.ready<<" fallback=["<<p.range_anew_fallback<<"] refusals";
    for(const auto r:p.refusals)std::cerr<<' '<<rc::RefusalCode(r);
    std::cerr<<" detail: "<<p.detail<<'\n';
    Check(p.candidate.has_value(),"mat lines search: with the lines offered a candidate is made");
    Check(p.range_anew_fallback=="lines:mat-refused:mat-bottom-cut-exceeded","mat lines search: the candidate says that the search ended on the bottom cut");
    Check(p.mat.has_value() && p.mat->over_line.size()==1 && p.mat->over_line.front().refusal==mat::Refusal::bottom_cut_exceeded && p.mat->bottom_cut_mm>35.0,
        "mat lines search: the report lists the bottom cut and its number");
    Check(p.alignment_range_share==1.0 && p.wide_performed && p.wide.determined,"mat lines search: the ranges whole, and R1's result is kept");
    Check(p.verification.performed,"mat lines search: the candidate past the line was checked like any other");
    Check(p.display.mat_lines.bottom_cut_state==rc::MatLineShown::exceeded,"mat lines search: the line is shown as exceeded");
    const auto say=[](const char* what,const rc::Proposal& q){
        std::cerr<<what<<": candidate="<<q.candidate.has_value()<<" fallback=["<<q.range_anew_fallback<<"] refusals";
        for(const auto r:q.refusals)std::cerr<<' '<<rc::RefusalCode(r)<<':'<<ReasonOf(q,r);
        std::cerr<<" over "<<(q.mat?q.mat->over_line.size():0)<<" detail: "<<q.detail<<'\n';
    };
    // The right edge, 3.2 mm off the grid of the mat and the bottom inside its line: the search ends on the right edge, and with the lines offered
    // the run is made once more past it.
    {
        auto off=readings;
        for(auto& node:off[1].nodes)node.normalised.x+=0.0032;
        const std::int64_t inside=raster.region_um.bottom;
        auto held=MakeInputs(rig.active,&image_a,&image_b);
        held.mat_line_policy=rc::MatLinePolicy::offer_tilt;
        const auto stopped=rc::ProposeRecalibrationFromMat(held,off,mat_sha,inside);
        say("mat lines search, right edge, offer_tilt",stopped);
        Check(!stopped.candidate && !stopped.refusals.empty() && stopped.refusals.front()==rc::Refusal::mat_refused && ReasonOf(stopped,rc::Refusal::mat_refused)=="mat-right-edge-exceeded",
            "mat lines search: without the lines offered the calibration ends on the right edge");
        auto offered=MakeInputs(rig.active,&image_a,&image_b);
        offered.mat_line_policy=rc::MatLinePolicy::offer;
        const auto q=rc::ProposeRecalibrationFromMat(offered,off,mat_sha,inside);
        say("mat lines search, right edge, offer",q);
        Check(q.candidate.has_value(),"mat lines search: with the lines offered a candidate is made past the right edge");
        Check(q.range_anew_fallback=="lines:mat-refused:mat-right-edge-exceeded","mat lines search: the candidate says that the search ended on the right edge");
        Check(q.mat.has_value() && q.mat->over_line.size()==1 && q.mat->over_line.front().refusal==mat::Refusal::right_edge_exceeded && q.mat->right_edge.measured,
            "mat lines search: the report lists the right edge");
    }
    // The tilt, camera A turned by 3.7 degrees: under stop the calibration ends on the tilt; with the lines offered the search itself goes past it
    // (no second round is needed for the tilt), and the report lists the tilt.
    {
        const Mat k=KOfProjection(rig.parent.parameters.camera_a);
        const Mat tilted_a=Mul3(PanOfCamera(k,3.7),truth.a);
        const auto tilted_image=RenderFrame(tilted_a,paper);
        const auto tilted=ReadingsOfTruth(rig,{tilted_a,truth.b});
        const std::int64_t inside=raster.region_um.bottom;
        auto held=MakeInputs(rig.active,&tilted_image,&image_b);
        const auto stopped=rc::ProposeRecalibrationFromMat(held,tilted,mat_sha,inside);
        say("mat lines search, tilt, stop",stopped);
        Check(!stopped.candidate && !stopped.refusals.empty() && stopped.refusals.front()==rc::Refusal::mat_refused && ReasonOf(stopped,rc::Refusal::mat_refused)=="mat-tilt-exceeded",
            "mat lines search: under stop the calibration ends on the tilt");
        auto offered=MakeInputs(rig.active,&tilted_image,&image_b);
        offered.mat_line_policy=rc::MatLinePolicy::offer;
        const auto q=rc::ProposeRecalibrationFromMat(offered,tilted,mat_sha,inside);
        say("mat lines search, tilt, offer",q);
        Check(ReasonOf(q,rc::Refusal::mat_refused)!="mat-tilt-exceeded" && ReasonOf(q,rc::Refusal::mat_refused)!="mat-tilt-boundary","mat lines search: with the lines offered no run ends on the tilt");
        Check(q.mat.has_value() && !q.mat->over_line.empty() && q.mat->over_line.front().refusal==mat::Refusal::tilt_exceeded && q.mat->over_line.front().camera==0,
            "mat lines search: the report lists the tilt of camera A first");
        Check(q.candidate.has_value(),"mat lines search: a candidate is made past the tilt");
        Check(q.range_anew_fallback.rfind("lines:",0)!=0,"mat lines search: the tilt needs no second round");
    }
}

void MatPath(){
    MatNothingMoved();
    MatBothMoved();
    MatCameraATilted();
    MatCameraBMoved();
    MatCameraBUp();
    MatRowsOfBoth();
    MatRasterAgreesWithPoseRaster();
    MatRangeReadsNewCameraA();
    MatStageInputsAreTheProfilesOwn();
    MatRefusals();
}
}

int main(int argc,char** argv){
    if(argc<2){std::cerr<<"usage: m2_fixed_composite_recalibration_contracts <rig-profile-fixture-folder>\n";return 2;}
    NoteNarrowedRun();
    fixture=ReadAll(fs::path(argv[1])/"calibrated-draft.json");
    if(fixture.empty()){std::cerr<<"the fixture is missing\n";return 2;}
    try{
        const auto started=std::chrono::steady_clock::now();
        const auto lap=[&](const char* name){
            std::cerr<<name<<" done at "<<std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count()<<" s\n";
        };
        const auto run=[&](const char* section,void(*test)(),const char* name){
            if(SectionWanted(section)){test();lap(name);}
        };
        run("kinds",Kinds,"kinds");
        run("format",FormatAndReader,"format and reader");
        run("chain",ChainOnDisk,"chain on disk");
        run("bake",ProfileBake,"profile bake");
        run("units",FitUnits,"fit units");
        run("geometry",GeometryFromPose,"geometry from a pose");
        run("sides",RasterFromSensorSides,"the raster from the sides of the sensors");
        run("frozen",FrozenLeftRight,"frozen left-right scenes");
        run("vertical",VerticalFromPose,"up and down from a pose");
        run("live-jpeg",CandidateLiveAndJpeg,"the live view and the JPEG on a candidate");
        run("refusals-pose",RefusalsFromPose,"refusals from a pose");
        run("pipeline",Pipeline,"pipeline");
        run("vertical-pair",VerticalPair,"vertical pair");
        run("refusals",Refusals,"refusals");
        run("read-back",CandidateReadBack,"candidates read back from their text");
        run("diagnostics",VerificationDiagnostics,"the diagnostics of the check on the new profile");
        run("one-camera-bytes",OnePathIsUnchanged,"the path of one camera, byte for byte");
        run("mat-readings",MatReadingsTurnIntoInputs,"the grid readings of the mat turned into inputs");
        run("mat-readings",MatSamplesFromTheRange,"the samples of the mat stage from the range");
        run("mat-readings",MatPaperJudgements,"the judgements of the paper's turn and shift");
        run("mat-readings",MatNumberingFromThePaper,"the numbering from the paper's content");
        run("mat-readings",MatPaperShiftInThePath,"the paper's shift in the mat path");
        run("mat-readings",MatCheckDecision,"the decision on the check of a candidate of the mat path");
        run("mat-whole",MatWholePath,"the whole path of the mat on rendered pictures");
        run("mat-narrowed",MatNarrowedRange,"the path of the mat with the covers overlapping by little");
        run("mat-narrowed",MatShareChoice,"the choice among the shares of the registration's ranges");
        run("mat-last-stage",MatLastStageAnew,"the range decided anew as the last stage, after the follow run ended on the range");
        run("mat-ranges",MatRangeChoice,"the choice among the ranges of one share, and what a range decided anew gives up");
        run("mat-lines",MatLinesOffered,"the three lines of the mat path offered");
        run("mat-lines",MatLineRunChoice,"the choice among the runs that ended on a line");
        run("mat-lines",MatLinesInTheSearch,"the search of the mat path with the lines offered");
        run("mat-numbering",MatNumberingByPaper,"the numbering of the mat that the paper's content agrees with");
        run("mat",MatPath,"the path of the mat");
        run("photo-correction",PhotoCorrectionCarried,"the photo-correction member carried to a new revision");
    }catch(const std::exception& e){
        std::cerr<<"FAILED: an exception: "<<e.what()<<'\n';
        return 1;
    }
    std::cout<<"fixed composite recalibration: "<<checks<<" checks, "<<failures<<" failures\n";
    return failures==0?0:1;
}
