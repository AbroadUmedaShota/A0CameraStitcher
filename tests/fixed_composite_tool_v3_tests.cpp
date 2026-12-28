// The development entry that makes and revises the fixed composite condition v3 (#417) and the creation checks it runs: refusals, no
// overwrite, the revision chain, the policy file, manual adjustment and rollback, migration from v2, and the checks against a brute
// force over the pose range. Camera free; every file lives in a temporary folder. Argument 1 is the shared rig profile v2 fixture folder.
// Every range, line and limit below is a value of this test; the product code has no default for any of them.
#include "a0/phase0/experimental/fixed_composite_tool_v3.hpp"
#include "a0/m2/experimental/fixed_composite_maps.hpp"
#include "a0/m2/experimental/fixed_composite_selection.hpp"
#include "a0/m2/experimental/hand_revision.hpp"
#include "rig_turn_cases.hpp"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

namespace px=a0::phase0::experimental;
namespace m2=a0::m2::experimental;
namespace render=a0::m2::render;
namespace fs=std::filesystem;
using namespace std::chrono_literals;

namespace {
int checks=0,failures=0;
void Check(bool value,const char* what){++checks;if(!value){++failures;std::cerr<<"FAILED: "<<what<<'\n';}}
#define CHECK(expr) Check((expr),#expr)
template<class Call> bool Throws(Call call){
    try{call();}catch(const std::invalid_argument&){return true;}catch(const std::runtime_error&){return true;}
    return false;
}
#define REJECT(expr) Check(Throws([&]{(void)(expr);}),"rejects: " #expr)

const auto kNow=std::chrono::system_clock::time_point{std::chrono::sys_days{std::chrono::year{2026}/11/10}+12h};
const m2::FixedCompositeSha256 kHash=[](const std::vector<unsigned char>& bytes){return m2::FixedCompositeBytesSha256(bytes);};
std::string HashOf(const std::string& text){return m2::FixedCompositeBytesSha256(std::vector<unsigned char>(text.begin(),text.end()));}
std::string ReadAll(const fs::path& path){std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
void WriteAll(const fs::path& path,const std::string& text){std::ofstream out(path,std::ios::binary|std::ios::trunc);out<<text;}
fs::path TempParent(){
#ifdef _MSC_VER
    char* value=nullptr;size_t length=0;
    if(_dupenv_s(&value,&length,"A0_TEST_TMPDIR")==0 && value!=nullptr){
        const std::string text(value);std::free(value);
        if(!text.empty())return fs::path(text);
    }
#endif
    return fs::temp_directory_path();
}
std::set<std::string> Listing(const fs::path& folder){
    std::set<std::string> names;
    if(fs::exists(folder))for(const auto& e:fs::directory_iterator(folder))names.insert(e.path().filename().string());
    return names;
}
bool Contains(const std::string& text,const std::string& part){return text.find(part)!=std::string::npos;}
std::string Replace(std::string text,const std::string& from,const std::string& to){
    const auto at=text.find(from);
    if(at==std::string::npos){Check(false,("test token absent: "+from).c_str());return text;}
    text.replace(at,from.size(),to);return text;
}

std::string draft;
fs::path profile_path;

// The policy file of this test. The first line of the registration part has the pose range; the rest is as the condition test's.
std::string Policy(double position_mm=5,bool parallax=true,bool surface=true,double surface_height_mm=10,std::optional<double> photo_correction_px=std::nullopt){
    return std::string("{\"schema\":\"a0.wpd-registration-policy.v1\",\"registration\":{\"envelope\":{\"positionMm\":")+std::to_string(position_mm)+
        ",\"rotationDeg\":1.5,\"tiltDeg\":2.5,\"heightPercent\":3},"
        "\"limits\":{\"brownLoweAlpha\":8,\"brownLoweBeta\":0.3,\"minimumUniqueBlocks\":3,\"maximumPredictionSigmaPx\":0.5,\"maximumResidualRmsPx\":0.75,"
        "\"maximumResidualP95Px\":1.5,\"maximumBinBiasPx\":0.4,\"convergencePx\":0.05,\"startAgreementPx\":0.25},"
        "\"geometry\":{\"omegaMarginPx\":2,\"guardPx\":72,\"bandHalfWidthPx\":96},\"surfaceEnvelope\":"+(surface?"{\"heightMm\":"+std::to_string(surface_height_mm)+",\"tiltDeg\":4}":"null")+
        ",\"applyBeyondEnvelope\":true,\"surfaceScaleWarnPercent\":null,\"parallax\":"+(parallax?"{\"maxLiftMm\":1}":"null")+",\"live\":null"+(photo_correction_px?",\"photoCorrection\":{\"minimumSeamDifferencePx\":"+std::to_string(*photo_correction_px)+"}":std::string())+"},"
        "\"seamGate\":{\"limitPx\":1,\"guardBandPx\":8},\"revisionRules\":{\"manualAdjustmentMaxSeamPx\":null}}";
}
fs::path NewFolder(const std::string& name){
    const auto root=TempParent()/("a0-fixed-tool-v3-"+name+"-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);return root;
}
// 18 mm x 8 mm inside the 39 mm overlap of the fixture cameras, 180 x 80 pixels at 254 DPI.
px::FixedConditionV3Request Request(const fs::path& folder,m2::FixedCompositeRevisionKind kind=m2::FixedCompositeRevisionKind::created){
    px::FixedConditionV3Request r;
    r.settings_folder=folder;r.kind=kind;r.profile=profile_path;r.region_um={580000,100000,598000,108000};r.dpi=254;
    r.layer_two=m2::LayerTwoStrainDesignV3{64.0,0.5};   // this test's design constants
    return r;
}
using Kind=m2::FixedCompositeRevisionKind;
const fs::path kRevisions=std::string(m2::kFixedCompositeRevisionFolderName);

void Refusals(){
    const auto root=NewFolder("refusals");
    // No folder.
    auto missing=Request(root/"nope");
    CHECK(!px::MakeFixedCompositeConditionV3File(missing,kHash,kNow).made);
    // No policy file, and nothing is written.
    auto r=px::MakeFixedCompositeConditionV3File(Request(root),kHash,kNow);
    CHECK(!r.made && !r.checked && Contains(r.message,"方針ファイル") && Listing(root).empty());
    // A broken policy: unknown member, unset value, null where a range is needed.
    WriteAll(root/"wpd-registration-policy.json",Replace(Policy(),"\"registration\":{","\"registration\":{\"extra\":1,"));
    r=px::MakeFixedCompositeConditionV3File(Request(root),kHash,kNow);
    CHECK(!r.made && Contains(r.message,"方針ファイル") && Listing(root)==std::set<std::string>{"wpd-registration-policy.json"});
    WriteAll(root/"wpd-registration-policy.json",Replace(Policy(),"\"positionMm\":5.000000","\"positionMm\":null"));
    CHECK(!px::MakeFixedCompositeConditionV3File(Request(root),kHash,kNow).made);
    WriteAll(root/"wpd-registration-policy.json",std::string(px::kMaximumRegistrationPolicyBytes+1,' '));
    CHECK(!px::MakeFixedCompositeConditionV3File(Request(root),kHash,kNow).made);
    WriteAll(root/"wpd-registration-policy.json",Policy());
    // Layer 2 is enabled but the design constants were not given: fail closed.
    auto no_design=Request(root);no_design.layer_two.reset();
    r=px::MakeFixedCompositeConditionV3File(no_design,kHash,kNow);
    CHECK(!r.made && Contains(r.message,"検査に通りませんでした") && !fs::exists(root/kRevisions));
    // A layer-2 design whose strain bound the lift line breaks.
    auto strict=Request(root);strict.layer_two=m2::LayerTwoStrainDesignV3{64.0,0.01};
    CHECK(!px::MakeFixedCompositeConditionV3File(strict,kHash,kNow).made);
    // Bad inputs of the raster and the profile.
    auto bad=Request(root);bad.region_um={598000,100000,580000,108000};CHECK(!px::MakeFixedCompositeConditionV3File(bad,kHash,kNow).made);
    bad=Request(root);bad.dpi=0;CHECK(!px::MakeFixedCompositeConditionV3File(bad,kHash,kNow).made);
    bad=Request(root);bad.profile=root/"no-profile.json";CHECK(!px::MakeFixedCompositeConditionV3File(bad,kHash,kNow).made);
    bad=Request(root);bad.region_um={100000,100000,110000,108000};   // outside B's cover
    CHECK(!px::MakeFixedCompositeConditionV3File(bad,kHash,kNow).made);
    // A later kind needs a revision in force; saved-estimate needs the v8 reader.
    for(const auto kind:{Kind::values,Kind::manual_adjustment,Kind::rollback}){
        auto later=Request(root,kind);later.entered=m2::FixedCompositeRevisionChangeV3::Entered{1,0,0};later.restore_sequence=1;
        r=px::MakeFixedCompositeConditionV3File(later,kHash,kNow);
        CHECK(!r.made && Contains(r.message,"改訂がまだありません"));
    }
    r=px::MakeFixedCompositeConditionV3File(Request(root,Kind::saved_estimate),kHash,kNow);
    CHECK(!r.made && Contains(r.message,"saved-estimate"));
    // A condition file of an older version is not replaced.
    WriteAll(root/m2::kFixedCompositeConditionName,"{\"schema\":\"a0.fixed-composite-condition.v1\"}");
    r=px::MakeFixedCompositeConditionV3File(Request(root),kHash,kNow);
    CHECK(!r.made && Contains(r.message,"v1"));
    WriteAll(root/m2::kFixedCompositeConditionName,"{\"schema\":\"a0.fixed-composite-condition.v2\"}");
    r=px::MakeFixedCompositeConditionV3File(Request(root),kHash,kNow);
    CHECK(!r.made && Contains(r.message,"固定の合成条件が既にあります"));
    CHECK(!fs::exists(root/kRevisions));
    std::error_code ignored;fs::remove_all(root,ignored);
}

void Chain(){
    const auto root=NewFolder("chain");
    WriteAll(root/"wpd-registration-policy.json",Policy());
    // A dry run checks everything and writes nothing.
    auto dry=Request(root);dry.dry_run=true;
    auto r=px::MakeFixedCompositeConditionV3File(dry,kHash,kNow);
    CHECK(r.checked && !r.made && Listing(root)==std::set<std::string>{"wpd-registration-policy.json"});
    CHECK(Contains(r.message,"dry-run"));
    // r000001.
    r=px::MakeFixedCompositeConditionV3File(Request(root),kHash,kNow);
    Check(r.made && r.checked,("created: "+r.message).c_str());
    const auto first_file=root/kRevisions/"r000001.json";
    CHECK(fs::exists(first_file) && r.file==first_file);
    CHECK(Listing(root).size()==3);   // policy, the profile copy, the revisions folder
    const auto first_text=ReadAll(first_file);
    {
        const auto active=m2::LoadActiveFixedCompositeRevisionV3(root/kRevisions,kHash);
        CHECK(active && active->condition.revision.sequence==1 && active->condition.revision.change.kind==Kind::created && active->condition.base_pose.IsZero());
        CHECK(active && active->condition.source.policy_sha256==HashOf(ReadAll(root/"wpd-registration-policy.json")));
        CHECK(active && active->condition.raster.width_pixels==180 && active->condition.seam.column==90 && active->condition.seam.origin==m2::FixedSeamOrigin::band_center_provisional);
        CHECK(active && active->condition.registration.parallax && active->condition.registration.parallax->max_lift_mm==1 && active->condition.registration.surface_envelope);
        CHECK(active && !active->condition.registration.surface_scale_warn_percent && !active->condition.revision_rules.manual_adjustment_max_seam_px);
        // The record is not a v2 record: no scale limit.
        CHECK(!Contains(first_text,"scaleAutoCorrection"));
    }
    bool has_details=false;
    for(const auto& d:r.details)if(Contains(d,"k_px_per_mm="))has_details=true;
    CHECK(has_details);
    // Never overwrite: r000001 is not made again, and the bytes survive.
    r=px::MakeFixedCompositeConditionV3File(Request(root),kHash,kNow);
    CHECK(!r.made && ReadAll(first_file)==first_text);

    // values: the same policy has nothing to write; a changed one is revision 2.
    r=px::MakeFixedCompositeConditionV3File(Request(root,Kind::values),kHash,kNow);
    CHECK(!r.made && Contains(r.message,"同じ"));
    WriteAll(root/"wpd-registration-policy.json",Policy(6));
    r=px::MakeFixedCompositeConditionV3File(Request(root,Kind::values),kHash,kNow);
    Check(r.made,("values: "+r.message).c_str());
    {
        const auto active=m2::LoadActiveFixedCompositeRevisionV3(root/kRevisions,kHash);
        CHECK(active && active->condition.revision.sequence==2 && active->condition.revision.parent_sha256==HashOf(first_text));
        CHECK(active && active->condition.registration.envelope.position_mm==6 && active->condition.source.policy_sha256==HashOf(ReadAll(root/"wpd-registration-policy.json")));
    }
    CHECK(ReadAll(first_file)==first_text);

    // manual adjustment: the displacement entered is the displacement of the new base pose at the seam's middle; there is no cap on its size.
    const auto before_manual=m2::LoadActiveFixedCompositeRevisionV3(root/kRevisions,kHash);
    auto manual=Request(root,Kind::manual_adjustment);
    manual.entered=m2::FixedCompositeRevisionChangeV3::Entered{12.5,-7.25,0.1};
    r=px::MakeFixedCompositeConditionV3File(manual,kHash,kNow);
    Check(r.made,("manual: "+r.message).c_str());
    // Inside the pose range the message is what it was: nothing about the range.
    CHECK(!r.outside_envelope && !Contains(r.message,"範囲の外") && !Contains(r.message,"rollback"));
    {
        const auto active=m2::LoadActiveFixedCompositeRevisionV3(root/kRevisions,kHash);
        CHECK(active && active->condition.revision.sequence==3 && active->condition.revision.change.kind==Kind::manual_adjustment);
        if(active){
            const auto& c=active->condition;
            CHECK(c.revision.change.entered && c.revision.change.entered->seam_dx_px==12.5 && c.revision.change.entered->rotation_deg==0.1);
            CHECK(c.base_pose.rz_deg==0.1 && c.base_pose.tx_mm!=0 && c.base_pose.ty_mm!=0 && c.base_pose.rx_deg==0 && c.base_pose.tz_percent==0);
            namespace d=px::fixed_tool_v3_detail;
            const d::cr::PoseModel model(active->profile.parameters.camera_b);
            const auto frame=d::cr::FrameOfRaster(active->profile.parameters.raster);
            const auto at=d::RelativeDisplacement(model,frame,before_manual->condition.base_pose,c.base_pose,c.seam.column,(c.raster.height_pixels-1)/2.0);
            CHECK(std::abs(at.x-12.5)<1e-6 && std::abs(at.y+7.25)<1e-6);
            CHECK(c.revision.change.maximum_seam_displacement_px && *c.revision.change.maximum_seam_displacement_px>=std::hypot(12.5,7.25)-1.0);
            // The range and the lines are carried, the policy hash is the earlier revision's.
            CHECK(c.registration.envelope.position_mm==6 && c.source.policy_sha256==before_manual->condition.source.policy_sha256);
        }
    }
    // An entry that is not a number is refused, and nothing is written. (The size of an entry is not refused, and neither is a base pose
    // that leaves the pose range: see the end of this function.)
    {
        auto huge=Request(root,Kind::manual_adjustment);
        huge.entered=m2::FixedCompositeRevisionChangeV3::Entered{std::nan(""),0,0};
        CHECK(!px::MakeFixedCompositeConditionV3File(huge,kHash,kNow).made);
        auto none=Request(root,Kind::manual_adjustment);
        CHECK(!px::MakeFixedCompositeConditionV3File(none,kHash,kNow).made);
        // A large adjustment that stays inside the pose range is made: 28 px at this raster is about 2.8 mm.
        auto large=Request(root,Kind::manual_adjustment);
        large.entered=m2::FixedCompositeRevisionChangeV3::Entered{-20,15,0};
        r=px::MakeFixedCompositeConditionV3File(large,kHash,kNow);
        Check(r.made,("large manual: "+r.message).c_str());
    }
    // rollback: a new revision that carries the content of an earlier one; nothing is removed.
    const auto texts_before=[&]{std::vector<std::string> t;for(int i=1;i<=4;++i)t.push_back(ReadAll(root/kRevisions/m2::FixedCompositeRevisionFileName(i)));return t;}();
    for(const std::uint32_t bad_sequence:{0u,4u,5u,6u,100u}){
        auto bad=Request(root,Kind::rollback);bad.restore_sequence=bad_sequence;
        CHECK(!px::MakeFixedCompositeConditionV3File(bad,kHash,kNow).made);
    }
    auto back=Request(root,Kind::rollback);back.restore_sequence=1;
    r=px::MakeFixedCompositeConditionV3File(back,kHash,kNow);
    Check(r.made,("rollback: "+r.message).c_str());
    {
        const auto active=m2::LoadActiveFixedCompositeRevisionV3(root/kRevisions,kHash);
        CHECK(active && active->condition.revision.sequence==5 && active->condition.revision.change.kind==Kind::rollback);
        CHECK(active && active->condition.revision.change.restored_sha256==HashOf(first_text));
        CHECK(active && active->condition.base_pose.IsZero() && active->condition.registration.envelope.position_mm==5);
        CHECK(active && active->condition.revision.parent_sha256==HashOf(texts_before[3]));
    }
    for(int i=1;i<=4;++i)CHECK(ReadAll(root/kRevisions/m2::FixedCompositeRevisionFileName(i))==texts_before[i-1]);
    // Going back to the revision in force's own content (a rollback of revision 5 from revision 5's successor) is also allowed.
    auto again=Request(root,Kind::rollback);again.restore_sequence=2;
    CHECK(px::MakeFixedCompositeConditionV3File(again,kHash,kNow).made);
    CHECK(m2::LoadActiveFixedCompositeRevisionV3(root/kRevisions,kHash)->condition.registration.envelope.position_mm==6);
    // A hand adjustment that takes the base pose out of the pose range (registration.envelope) is written: its size has no upper bound,
    // not even at the range (the owner's decision). The tools load it, and the reader that draws with the condition refuses it until a
    // rollback brings the base pose back.
    {
        const auto length_before=Listing(root/kRevisions).size();
        auto beyond=Request(root,Kind::manual_adjustment);
        beyond.entered=m2::FixedCompositeRevisionChangeV3::Entered{80,0,0};
        // A dry run says it already; the written revision says that a capture and the live view do not use it and that a rollback
        // brings it back, and does not send anyone to calibrate again.
        {
            auto beyond_dry_run=beyond;beyond_dry_run.dry_run=true;
            const auto d=px::MakeFixedCompositeConditionV3File(beyond_dry_run,kHash,kNow);
            CHECK(d.checked && !d.made && d.outside_envelope && Contains(d.message,"範囲の外のため、書いても撮影とライブの C には使われません"));
            CHECK(Listing(root/kRevisions).size()==length_before);
        }
        r=px::MakeFixedCompositeConditionV3File(beyond,kHash,kNow);
        Check(r.made,("manual beyond the range: "+r.message).c_str());
        CHECK(r.outside_envelope && Contains(r.message,"範囲の外のため、撮影とライブの C には使われません。rollback で戻せます") && !Contains(r.message,"作り直"));
        CHECK(Listing(root/kRevisions).size()==length_before+1);
        const auto active=m2::LoadActiveFixedCompositeRevisionV3(root/kRevisions,kHash);
        CHECK(active && active->condition.revision.change.kind==Kind::manual_adjustment);
        if(active){
            const auto& c=active->condition;
            CHECK(std::hypot(c.base_pose.tx_mm,c.base_pose.ty_mm)>c.registration.envelope.position_mm);
        }
        const auto drawn=m2::SelectFixedComposite(root/m2::kFixedCompositeConditionName,kHash);
        CHECK(!drawn.loaded && drawn.reason==m2::FixedCompositeSkip::pose_outside_envelope);
        auto restore=Request(root,Kind::rollback);restore.restore_sequence=1;
        CHECK(px::MakeFixedCompositeConditionV3File(restore,kHash,kNow).made);
        CHECK(m2::SelectFixedComposite(root/m2::kFixedCompositeConditionName,kHash).IsV3());
    }
    // A foreign file in the revisions folder stops every later write: the history is not guessed.
    WriteAll(root/kRevisions/"notes.txt","x");
    CHECK(!px::MakeFixedCompositeConditionV3File(Request(root,Kind::values),kHash,kNow).made);
    fs::remove(root/kRevisions/"notes.txt");
    std::error_code ignored;fs::remove_all(root,ignored);
}

void MigrationAndLayers(){
    const auto root=NewFolder("migrate");
    WriteAll(root/"wpd-registration-policy.json",Policy(5,false,false));
    // A v2 record made the old way, then moved out of the way by a person.
    m2::FixedCompositeV2Request v2_request;
    v2_request.profile_file=m2::FixedCompositeProfileFileName(HashOf(draft));v2_request.profile_bytes=draft;
    v2_request.raster=render::OutputRaster{render::DocumentRegionUm{580000,100000,598000,108000},254,180,80};
    v2_request.scale_auto_correction_max_percent=1;v2_request.seam_column=90;v2_request.orientation=m2::MountOrientation::rotated_180;
    const auto v2=m2::MakeFixedCompositeConditionV2(v2_request,kNow,kHash,[](const m2::FixedCompositeConditionV2&,const m2::FixedCompositeProfileBinding&){});
    WriteAll(root/"moved-v2.json",m2::FormatFixedCompositeConditionV2(v2)+"\n");
    (void)m2::CopyFixedCompositeProfile(root,draft,kHash);
    auto request=Request(root,Kind::migrated_from_v2);request.v2_condition=root/"moved-v2.json";
    // Without the file it is refused; a v2 file in place stops it; layers without a range are written as null.
    auto no_file=request;no_file.v2_condition=root/"absent.json";
    CHECK(!px::MakeFixedCompositeConditionV3File(no_file,kHash,kNow).made);
    auto r=px::MakeFixedCompositeConditionV3File(request,kHash,kNow);
    Check(r.made,("migrated: "+r.message).c_str());
    const auto active=m2::LoadActiveFixedCompositeRevisionV3(root/kRevisions,kHash);
    CHECK(active && active->condition.revision.change.kind==Kind::migrated_from_v2 && active->condition.revision.change.v2_sha256==HashOf(ReadAll(root/"moved-v2.json")));
    if(active){
        const auto& c=active->condition;
        CHECK(c.orientation==m2::MountOrientation::rotated_180 && c.seam.column==90 && c.raster.width_pixels==180 && c.base_pose.IsZero());
        CHECK(!c.registration.surface_envelope && !c.registration.parallax);
        CHECK(!Contains(ReadAll(root/kRevisions/"r000001.json"),"scaleAutoCorrection"));
    }
    // Without a layer-2 line no design is needed.
    auto second=NewFolder("nolayer");
    WriteAll(second/"wpd-registration-policy.json",Policy(5,false,false));
    auto plain=Request(second);plain.layer_two.reset();
    Check(px::MakeFixedCompositeConditionV3File(plain,kHash,kNow).made,"layers off need no design");
    std::error_code ignored;fs::remove_all(root,ignored);fs::remove_all(second,ignored);
}

// The check against a brute force: the pose range is walked on a fixed set of poses with the exact scan of v2 (RequireFixedCompositeSeam
// and RequireFixedCompositeCoverage), and the check must agree at a range 20 percent smaller and 20 percent larger than the one the
// brute force says is the last that holds.
bool BruteForceHolds(const m2::FixedCompositeProfileBinding& binding,std::uint32_t seam,double position_mm,double tilt_deg,double rotation_deg,double height_percent){
    namespace cr=m2::content_registration;
    constexpr double kPi=3.14159265358979323846;
    std::vector<cr::PoseParameters> poses;
    for(int a=0;a<8;++a){
        const double tx=position_mm*std::cos(a*kPi/4),ty=position_mm*std::sin(a*kPi/4);
        for(const double s:{-1.0,1.0})for(const double t:{-1.0,1.0})
            for(int b=0;b<4;++b)
                poses.push_back({tilt_deg*std::cos(b*kPi/2),tilt_deg*std::sin(b*kPi/2),s*rotation_deg,tx,ty,t*height_percent});
    }
    for(const auto& pose:poses){
        try{
            const auto input=m2::PoseCorrectedDocumentMappedFixedSeamInput(binding.parameters,pose);
            m2::RequireFixedCompositeCoverage(input);
            m2::RequireFixedCompositeSeam(input,seam);
        }catch(const std::invalid_argument&){return false;}
    }
    return true;
}
bool BruteForceHoldsSurface(const m2::FixedCompositeProfileBinding& binding,std::uint32_t seam,double height_mm,double tilt_deg){
    constexpr double kPi=3.14159265358979323846;
    const double slope=std::tan(tilt_deg*kPi/180);
    for(int a=0;a<8;++a)for(const double u:{-1.0,0.0,1.0}){
        m2::RegisteredMapping mapping;
        mapping.surface.h0_mm=u*height_mm;mapping.surface.slope_x=slope*std::cos(a*kPi/4);mapping.surface.slope_y=slope*std::sin(a*kPi/4);
        try{
            const auto input=m2::RegisteredDocumentMappedFixedSeamInput(binding.parameters,mapping,seam);
            m2::RequireFixedCompositeCoverage(input);
            m2::RequireFixedCompositeSeam(input,seam);
        }catch(const std::invalid_argument&){return false;}
    }
    return true;
}
void AgainstBruteForce(){
    const auto root=NewFolder("brute");
    WriteAll(root/"wpd-registration-policy.json",Policy());
    // A region whose left edge is close to B's cover: B covers document x above 561 mm, the region starts at 565 mm.
    auto request=Request(root);request.region_um={565000,100000,575000,108000};
    auto layer_off=Policy(5,false,true);
    WriteAll(root/"wpd-registration-policy.json",layer_off);
    request.layer_two.reset();
    const auto parameters=a0::m2::RigProfileV2::Parse(draft).ValidateCalibrationForEvaluation(
        render::OutputRaster{render::DocumentRegionUm{565000,100000,575000,108000},254,100,80},render::Resampling::bilinear);
    m2::FixedCompositeProfileBinding binding{parameters,std::nullopt,HashOf(draft),std::string(64,'0')};
    const auto seam=m2::FixedCompositeProvisionalSeamColumn(parameters);
    // The largest position range that the brute force accepts (others fixed), by bisection.
    double lo=0.1,hi=40;
    for(int i=0;i<10;++i){
        const double mid=(lo+hi)/2;
        if(BruteForceHolds(binding,seam,mid,0.5,0.5,0.5))lo=mid;else hi=mid;
    }
    const double last_good=lo;
    CHECK(last_good>1 && last_good<30);
    (void)root;
    const auto policy_with=[&](double position){
        auto text=Policy(position,false,false);   // the brute force over the pose range has no paper surface
        text=Replace(text,"\"rotationDeg\":1.5,\"tiltDeg\":2.5,\"heightPercent\":3","\"rotationDeg\":0.5,\"tiltDeg\":0.5,\"heightPercent\":0.5");
        return text;
    };
    // The record has to be made with a pose range that holds the base pose (zero), which any range does.
    const auto run=[&](double position){
        WriteAll(root/"wpd-registration-policy.json",policy_with(position));
        auto r=request;
        // A new folder per try: nothing is overwritten.
        const auto folder=NewFolder("brute-try");
        WriteAll(folder/"wpd-registration-policy.json",policy_with(position));
        r.settings_folder=folder;r.dry_run=true;
        const auto result=px::MakeFixedCompositeConditionV3File(r,kHash,kNow);
        std::error_code ignored;fs::remove_all(folder,ignored);
        return result;
    };
    const auto inside=run(last_good*0.8),outside=run(last_good*1.2);
    Check(inside.checked,("accepts 80 percent of the brute force's last good range: "+inside.message).c_str());
    Check(!outside.checked,"refuses 120 percent of the brute force's last good range");
    // The same for the paper surface's range (the pose range kept small).
    {
        double slo=0.5,shi=60;
        for(int i=0;i<10;++i){
            const double mid=(slo+shi)/2;
            if(BruteForceHoldsSurface(binding,seam,mid,2))slo=mid;else shi=mid;
        }
        const auto surface_run=[&](double height){
            const auto folder=NewFolder("brute-surface");
            auto text=Policy(0.5,false,true,height);
            text=Replace(text,"\"rotationDeg\":1.5,\"tiltDeg\":2.5,\"heightPercent\":3","\"rotationDeg\":0.1,\"tiltDeg\":0.1,\"heightPercent\":0.1");
            text=Replace(text,"\"tiltDeg\":4}","\"tiltDeg\":2}");
            WriteAll(folder/"wpd-registration-policy.json",text);
            auto r=request;r.settings_folder=folder;r.dry_run=true;
            const auto result=px::MakeFixedCompositeConditionV3File(r,kHash,kNow);
            std::error_code ignored;fs::remove_all(folder,ignored);
            return result;
        };
        CHECK(slo>1 && slo<50);
        const auto inside_surface=surface_run(slo*0.7),outside_surface=surface_run(slo*1.3);
        Check(inside_surface.checked,("accepts 70 percent of the brute force's last good surface height: "+inside_surface.message).c_str());
        Check(!outside_surface.checked,"refuses 130 percent of the brute force's last good surface height");
        bool reported=false;
        for(const auto& d:inside_surface.details)if(d.find("surface_range_outer_edge_uncovered=")!=std::string::npos)reported=true;
        CHECK(reported);
    }
    // A broken range far outside is refused with a reason that names the row and the check.
    const auto far=run(last_good*3);
    CHECK(!far.checked && Contains(far.message,"row "));
    std::error_code ignored;fs::remove_all(root,ignored);
}

// The same check on records made without the tool: a base pose, a lift line, a provisional seam column that is not the band middle.
void CreationCheckDirect(){
    m2::FixedCompositeV3Request request;
    request.profile_file="wpd-fixed-composite-profile-test.json";request.profile_bytes=draft;request.policy_sha256=std::string(64,'d');
    request.sequence=1;request.change.kind=Kind::created;
    request.raster=render::OutputRaster{render::DocumentRegionUm{580000,100000,598000,108000},254,180,80};
    request.seam_column=90;request.seam_origin=m2::FixedSeamOrigin::band_center_provisional;
    request.registration.envelope={5,1.5,2.5,3};
    request.registration.limits.brown_lowe_alpha=8;request.registration.limits.brown_lowe_beta=0.3;request.registration.limits.minimum_unique_blocks=3;
    request.registration.limits.maximum_prediction_sigma_px=0.5;request.registration.limits.maximum_residual_rms_px=0.75;request.registration.limits.maximum_residual_p95_px=1.5;
    request.registration.limits.maximum_bin_bias_px=0.4;request.registration.limits.convergence_px=0.05;request.registration.limits.start_agreement_px=0.25;
    request.registration.geometry={2,72,96};
    request.registration.surface_envelope=m2::SurfaceEnvelope{10,4};request.registration.apply_beyond_envelope=true;
    request.registration.parallax=m2::FixedCompositeConditionV3::Registration::Parallax{1.0};
    request.seam_gate={1.0,8.0};
    m2::CreationCheckDetailsV3 details;
    const m2::CreationCheckOptionsV3 options{m2::LayerTwoStrainDesignV3{64.0,0.5}};
    const auto make=[&](const m2::FixedCompositeV3Request& r,const m2::CreationCheckOptionsV3& o){
        return m2::MakeFixedCompositeConditionV3(r,kNow,kHash,m2::MakeFixedCompositeCreationCheckV3(&details,o));
    };
    const auto c=make(request,options);
    CHECK(details.lift_cap_px>0 && details.maximum_strain>0 && details.maximum_strain<=0.5);
    // The range that the check holds the seam over, for the callers that choose something so that the check holds (#439): the vertices
    // (each disc by the octagon around it, each scalar by its two ends) and the two ends of every axis, from the condition's own ranges.
    {
        const auto vertices=m2::CreationRangeVerticesV3(c,true);
        CHECK(vertices.size()==4096 && m2::CreationRangeVerticesV3(c,false).size()==256);
        auto six=c;six.registration.surface_envelope=std::nullopt;
        CHECK(m2::CreationRangeVerticesV3(six,true).size()==256);
        const double outer=1.0/std::cos(3.14159265358979323846/8);
        bool exact=true;
        for(const auto& v:vertices){
            exact=exact && std::abs(std::hypot(v.tx,v.ty)-5*outer)<1e-9 && std::abs(std::hypot(v.rx,v.ry)-2.5*outer)<1e-9 && std::abs(std::abs(v.rz)-1.5)<1e-12 &&
                std::abs(std::abs(v.tz)-3)<1e-12 && std::abs(std::abs(v.h0)-10)<1e-12;
        }
        CHECK(exact);
        const auto ends=m2::CreationRangeAxisEndsV3(c);
        CHECK(ends.size()==18 && m2::CreationRangeAxisEndsV3(six).size()==12);
        if(ends.size()==18){
            CHECK(ends[0].tx==5 && ends[1].tx==-5 && ends[2].ty==5 && ends[3].ty==-5 && ends[4].rx==2.5 && ends[5].rx==-2.5 && ends[6].ry==2.5 && ends[7].ry==-2.5);
            CHECK(ends[8].rz==1.5 && ends[9].rz==-1.5 && ends[10].tz==3 && ends[11].tz==-3 && ends[12].h0==10 && ends[13].h0==-10);
            const double slope=std::tan(4*3.14159265358979323846/180);
            CHECK(std::abs(ends[14].gx-slope)<1e-15 && ends[15].gx==-ends[14].gx && std::abs(ends[16].gy-slope)<1e-15 && ends[17].gy==-ends[16].gy);
        }
        // The pose and the paper plane of an offset: the base pose moved by the offset, the plane by its last three components.
        const m2::content_registration::PoseParameters base{0.1,0.2,0.3,1.0,2.0,0.5};
        const auto moved=m2::CreationOffsetPoseV3(base,m2::CreationOffsetV3{1,2,3,4,5,6,7,8,9});
        CHECK(std::abs(moved.tx_mm-2)<1e-12 && std::abs(moved.ty_mm-4)<1e-12 && std::abs(moved.rx_deg-3.1)<1e-12 && std::abs(moved.ry_deg-4.2)<1e-12 &&
            std::abs(moved.rz_deg-5.3)<1e-12 && std::abs(moved.tz_percent-6.5)<1e-12);
        const auto plane=m2::CreationOffsetSurfaceV3(m2::CreationOffsetV3{1,2,3,4,5,6,7,8,9});
        CHECK(plane.h0_mm==7 && plane.slope_x==8 && plane.slope_y==9);
    }
    // k and the cap follow the design: cap = maxLiftMm x k; strain = (pi/2) cap / L.
    {
        const auto binding=m2::BindFixedCompositeProfileV3(c,draft,kHash);
        const auto g=m2::BaselineGeometryOfCondition(c,binding);
        CHECK(std::abs(g.e_b.x*g.e_b.x+g.e_b.y*g.e_b.y-1)<1e-12 && g.baseline_mm>0 && g.k_px_per_mm>0);
        CHECK(std::abs(details.lift_cap_px-1.0*g.k_px_per_mm)<1e-9);
        CHECK(std::abs(details.maximum_strain-3.14159265358979323846/2*details.lift_cap_px/64.0)<1e-9);
        // The fixture: A and B are 575 mm apart along x at 1250 mm over the table, 10 output px per mm: k = 10 * 575 / (1250 - 10).
        CHECK(std::abs(g.e_b.x-1)<1e-9 && std::abs(g.baseline_mm-575)<1e-6 && std::abs(g.k_px_per_mm-10.0*575.0/(1250.0-10.0))<1e-6);
    }
    // Strain bound: a shorter falloff or a larger lift breaks it.
    REJECT(make(request,m2::CreationCheckOptionsV3{m2::LayerTwoStrainDesignV3{4.0,0.5}}));
    REJECT(make(request,m2::CreationCheckOptionsV3{m2::LayerTwoStrainDesignV3{std::nan(""),0.5}}));
    REJECT(make(request,m2::CreationCheckOptionsV3{m2::LayerTwoStrainDesignV3{64.0,0}}));
    REJECT(make(request,m2::CreationCheckOptionsV3{}));
    auto big_lift=request;big_lift.registration.parallax=m2::FixedCompositeConditionV3::Registration::Parallax{50.0};
    REJECT(make(big_lift,options));
    // Layer 2 off: no design needed and no cap.
    auto off=request;off.registration.parallax=std::nullopt;
    (void)make(off,m2::CreationCheckOptionsV3{});
    CHECK(details.lift_cap_px==0);
    // A provisional seam column that is not the band middle; an operator column is only checked for cover.
    auto moved=request;moved.seam_column=91;
    REJECT(make(moved,options));
    moved.seam_origin=m2::FixedSeamOrigin::operator_set;
    (void)make(moved,options);
    // A base pose near the edge of the range is checked from there: the range around it reaches the cover's edge sooner.
    auto edge=request;edge.sequence=2;edge.parent_sha256=std::string(64,'c');edge.change.kind=Kind::values;edge.base_pose={0,0,0,0,4.9,0};
    (void)make(edge,options);
    // The cover of the region near B's edge: a range that moves B past the seam column minus half the blend width is refused.
    auto near=request;near.raster=render::OutputRaster{render::DocumentRegionUm{565000,100000,575000,108000},254,100,80};near.seam_column=50;
    near.registration.parallax=std::nullopt;near.registration.surface_envelope=std::nullopt;near.registration.envelope={1,0.5,0.5,0.5};
    (void)make(near,options);
    near.registration.envelope.position_mm=30;
    REJECT(make(near,options));
    // The paper surface's range lowers the same margin: a surface that can be lifted by 2 mm leaves it, one by 20 mm does not.
    near.registration.envelope={0.5,0.2,0.2,0.2};
    near.registration.surface_envelope=m2::SurfaceEnvelope{2,2};
    (void)make(near,options);
    CHECK(details.details.size()>=1);
    near.registration.surface_envelope=m2::SurfaceEnvelope{20,2};
    REJECT(make(near,options));
    // Without a range for the surface the surface is not part of the check.
    near.registration.surface_envelope=std::nullopt;
    (void)make(near,options);
    bool outer_edge_reported=false;
    for(const auto& line:details.details)if(line.find("surface_range_outer_edge_uncovered=disabled")!=std::string::npos)outer_edge_reported=true;
    CHECK(outer_edge_reported);
    // The per-capture cheap check: the seam and the outer edge at the base pose.
    {
        const auto binding=m2::BindFixedCompositeProfileV3(c,draft,kHash);
        m2::RegisteredMapping mapping;
        const auto cover=m2::CheckRegisteredMappingCover(binding.parameters,mapping,c.seam.column,m2::kSeamBlendDesign);
        CHECK(cover.seam_covered && cover.output_covered && cover.uncovered_edge_pixels==0);
        // A pose that pushes B's cover over the seam column.
        bool lost_somewhere=false;
        for(const double shift:{-60.0,60.0}){
            m2::RegisteredMapping far;far.pose.ty_mm=shift;
            lost_somewhere=lost_somewhere || !m2::CheckRegisteredMappingCover(binding.parameters,far,c.seam.column,m2::kSeamBlendDesign).seam_covered;
        }
        CHECK(lost_somewhere);
        // A paper surface goes through the registered mapping maker: a small one keeps the seam and the edge covered, a mapping that moves B
        // over the seam does not, and the zero surface is the pose-only answer.
        m2::RegisteredMapping surface;surface.surface.h0_mm=5;
        const auto lifted=m2::CheckRegisteredMappingCover(binding.parameters,surface,c.seam.column,m2::kSeamBlendDesign);
        CHECK(lifted.seam_covered && lifted.output_covered);
        m2::RegisteredMapping zero_surface;
        CHECK(m2::CheckRegisteredMappingCover(binding.parameters,zero_surface,c.seam.column,m2::kSeamBlendDesign).seam_covered==cover.seam_covered);
        bool refused_or_lost=false;
        for(const double sign:{-1.0,1.0}){
            m2::RegisteredMapping too_high;too_high.surface.h0_mm=sign*60;too_high.pose.ty_mm=sign*8;
            try{refused_or_lost=refused_or_lost || !m2::CheckRegisteredMappingCover(binding.parameters,too_high,c.seam.column,m2::kSeamBlendDesign).seam_covered;}
            catch(const std::invalid_argument&){refused_or_lost=true;}
        }
        CHECK(refused_or_lost);
    }
}
}

// The member registration.photoCorrection is put into the record by a `values` revision from a policy file that has it, as any other value of
// the policy is; the tool needs no new command. Every later revision carries it. A `values` revision whose policy file lacks the member while
// the parent has it is refused (nothing is written); a rollback to a revision without it is the way to drop it.
void PhotoCorrectionByValues(){
    const auto root=NewFolder("photo-correction");
    const auto policy_file=root/"wpd-registration-policy.json";
    const auto active_of=[&]{return m2::LoadActiveFixedCompositeRevisionV3(root/kRevisions,kHash);};
    WriteAll(policy_file,Policy());
    auto r=px::MakeFixedCompositeConditionV3File(Request(root),kHash,kNow);
    Check(r.made,("created: "+r.message).c_str());
    const auto first_file=root/kRevisions/"r000001.json";
    const auto first_text=ReadAll(first_file);
    CHECK(!Contains(first_text,"photoCorrection"));

    // The policy with the member: revision 2 names revision 1 by its SHA-256 and differs from it in the member and the policy hash only.
    WriteAll(policy_file,Policy(5,true,true,10,2.25));
    r=px::MakeFixedCompositeConditionV3File(Request(root,Kind::values),kHash,kNow);
    Check(r.made,("values with the member: "+r.message).c_str());
    const auto first=m2::ParseFixedCompositeConditionV3(first_text);
    {
        const auto active=active_of();
        CHECK(active && active->condition.revision.sequence==2 && active->condition.revision.change.kind==Kind::values &&
            active->condition.revision.parent_sha256==HashOf(first_text));
        CHECK(active && active->condition.registration.photo_correction && active->condition.registration.photo_correction->minimum_seam_difference_px==2.25);
        CHECK(active && active->condition.source.policy_sha256==HashOf(ReadAll(policy_file)));
        if(active){
            auto stripped=active->condition;
            stripped.registration.photo_correction.reset();stripped.created_utc=first.created_utc;stripped.revision=first.revision;stripped.source=first.source;
            CHECK(m2::FormatFixedCompositeConditionV3(stripped)==first_text.substr(0,first_text.size()-1));
        }
    }
    CHECK(ReadAll(first_file)==first_text);
    r=px::MakeFixedCompositeConditionV3File(Request(root,Kind::values),kHash,kNow);
    CHECK(!r.made && Contains(r.message,"同じ"));

    // A revision that is not made from the policy carries the member.
    auto manual=Request(root,Kind::manual_adjustment);
    manual.entered=m2::FixedCompositeRevisionChangeV3::Entered{1.5,-0.5,0.05};
    r=px::MakeFixedCompositeConditionV3File(manual,kHash,kNow);
    Check(r.made,("manual: "+r.message).c_str());
    {
        const auto active=active_of();
        CHECK(active && active->condition.revision.sequence==3 && active->condition.registration.photo_correction &&
            active->condition.registration.photo_correction->minimum_seam_difference_px==2.25);
    }
    // The parent has the member and the policy file does not: refused, the member is named, nothing is written and the active revision stays.
    {
        const auto before_refusal=Listing(root/kRevisions);
        const auto active_before=active_of();
        WriteAll(policy_file,Policy(6));
        r=px::MakeFixedCompositeConditionV3File(Request(root,Kind::values),kHash,kNow);
        CHECK(!r.made && !r.checked && Contains(r.message,"photoCorrection") && Contains(r.message,"rollback"));
        CHECK(Listing(root/kRevisions)==before_refusal);
        const auto active=active_of();
        CHECK(active && active_before && active->file_sha256==active_before->file_sha256 && active->condition.revision.sequence==3 &&
            active->condition.registration.photo_correction);
    }
    // The parent has the member and the policy file keeps it: the revision is made and the member is the same double, bit for bit.
    {
        const auto parent=active_of();
        WriteAll(policy_file,Policy(6,true,true,10,2.25));
        r=px::MakeFixedCompositeConditionV3File(Request(root,Kind::values),kHash,kNow);
        Check(r.made,("values that keep the member: "+r.message).c_str());
        const auto active=active_of();
        CHECK(active && parent && active->condition.revision.sequence==4 && active->condition.registration.photo_correction && parent->condition.registration.photo_correction);
        if(active && parent && active->condition.registration.photo_correction && parent->condition.registration.photo_correction)
            CHECK(std::bit_cast<std::uint64_t>(active->condition.registration.photo_correction->minimum_seam_difference_px)==
                std::bit_cast<std::uint64_t>(parent->condition.registration.photo_correction->minimum_seam_difference_px));
    }
    auto back=Request(root,Kind::rollback);back.restore_sequence=1;
    r=px::MakeFixedCompositeConditionV3File(back,kHash,kNow);
    Check(r.made,("rollback to the revision without the member: "+r.message).c_str());
    {
        const auto active=active_of();
        CHECK(active && active->condition.revision.sequence==5 && !active->condition.registration.photo_correction);
    }
    // The parent has no member and the policy file has none: made as before, and the record has no such member.
    {
        WriteAll(policy_file,Policy(6));
        r=px::MakeFixedCompositeConditionV3File(Request(root,Kind::values),kHash,kNow);
        Check(r.made,("values without the member on a parent without it: "+r.message).c_str());
        const auto active=active_of();
        CHECK(active && active->condition.revision.sequence==6 && !active->condition.registration.photo_correction &&
            !Contains(ReadAll(root/kRevisions/"r000006.json"),"photoCorrection"));
    }
    // The member is a value of the policy like the others: a policy that has it again makes a revision that has it.
    WriteAll(policy_file,Policy(5,true,true,10,2.25));
    r=px::MakeFixedCompositeConditionV3File(Request(root,Kind::values),kHash,kNow);
    Check(r.made,("values with the member again: "+r.message).c_str());
    {
        const auto active=active_of();
        CHECK(active && active->condition.revision.sequence==7 && active->condition.registration.photo_correction);
    }
    // A policy whose member is not a measure is refused and nothing is written.
    const auto before=Listing(root/kRevisions);
    WriteAll(policy_file,Policy(5,true,true,10,-1.0));
    r=px::MakeFixedCompositeConditionV3File(Request(root,Kind::values),kHash,kNow);
    CHECK(!r.made && Contains(r.message,"方針ファイル") && Listing(root/kRevisions)==before);
    std::error_code ignored;fs::remove_all(root,ignored);
}

// #471: a revision that follows a record with a placement (condition v4, #463) keeps the placement. The tool did not carry it: after quarter
// turns the next revision would have been an unturned v3 record, and after a swap it was refused for the profile's camera order.
void PlacementIsCarried(){
    const auto root=NewFolder("placement");
    WriteAll(root/"wpd-registration-policy.json",Policy());
    auto r=px::MakeFixedCompositeConditionV3File(Request(root),kHash,kNow);
    Check(r.made,("placement, created: "+r.message).c_str());
    const auto first=m2::LoadActiveFixedCompositeRevisionV3(root/kRevisions,kHash);
    CHECK(first && !first->condition.placement);
    if(!first){std::error_code ignored;fs::remove_all(root,ignored);return;}
    // r000002 by hand: the same condition with both bodies turned a quarter. CAM-A stays on the left, so the profile's camera order is the
    // parent's and the profile file is the same one.
    const auto turned=rig_turn_cases_detail::Placed(rig_turn_cases_detail::A,1,rig_turn_cases_detail::B,1);
    CHECK(!m2::IsMountOrientationPlacement(turned) && m2::IsSupportedPlacement(turned));
    auto second=first->condition;
    second.revision.sequence=2;second.revision.parent_sha256=first->file_sha256;
    second.revision.change={};second.revision.change.kind=Kind::values;
    second.placement=turned;second.orientation=m2::UniformMountOrientation(turned).value_or(m2::MountOrientation::normal);
    m2::WriteFixedCompositeConditionV3(root/kRevisions,second);
    const auto second_text=ReadAll(root/kRevisions/"r000002.json");
    const auto with_placement=m2::LoadActiveFixedCompositeRevisionV3(root/kRevisions,kHash);
    CHECK(with_placement && with_placement->condition.revision.sequence==2 && with_placement->condition.placement==turned);
    CHECK(m2::FixedCompositeConditionSchemaOf(second_text)=="a0.fixed-composite-condition.v4");

    // manual adjustment: r000003 is v4 with the same placement and the same orientation.
    auto manual=Request(root,Kind::manual_adjustment);
    manual.entered=m2::FixedCompositeRevisionChangeV3::Entered{1,0,0};
    r=px::MakeFixedCompositeConditionV3File(manual,kHash,kNow);
    Check(r.made,("placement, manual: "+r.message).c_str());
    {
        const auto active=m2::LoadActiveFixedCompositeRevisionV3(root/kRevisions,kHash);
        CHECK(active && active->condition.revision.sequence==3 && active->condition.revision.change.kind==Kind::manual_adjustment);
        CHECK(active && active->condition.placement==turned && active->condition.orientation==second.orientation);
        CHECK(m2::FixedCompositeConditionSchemaOf(ReadAll(root/kRevisions/"r000003.json"))=="a0.fixed-composite-condition.v4");
    }
    // values: r000004 keeps it too.
    WriteAll(root/"wpd-registration-policy.json",Policy(6));
    r=px::MakeFixedCompositeConditionV3File(Request(root,Kind::values),kHash,kNow);
    Check(r.made,("placement, values: "+r.message).c_str());
    {
        const auto active=m2::LoadActiveFixedCompositeRevisionV3(root/kRevisions,kHash);
        CHECK(active && active->condition.revision.sequence==4 && active->condition.placement==turned);
    }
    // rollback: to r000002 (the same placement) is made and keeps the placement; to r000001 (another placement) is refused, as another
    // orientation is.
    auto back=Request(root,Kind::rollback);back.restore_sequence=1;
    r=px::MakeFixedCompositeConditionV3File(back,kHash,kNow);
    CHECK(!r.made && Contains(r.message,"別の rig"));
    back.restore_sequence=2;
    r=px::MakeFixedCompositeConditionV3File(back,kHash,kNow);
    Check(r.made,("placement, rollback: "+r.message).c_str());
    {
        const auto active=m2::LoadActiveFixedCompositeRevisionV3(root/kRevisions,kHash);
        CHECK(active && active->condition.revision.sequence==5 && active->condition.placement==turned);
    }
    CHECK(ReadAll(root/kRevisions/"r000002.json")==second_text);
    std::error_code ignored;fs::remove_all(root,ignored);
}

// #471: the revision that keeps a position set by hand (hand_revision.hpp). The record's base pose is the pose that was given, bit for bit,
// also after the record was written and read again; what it records as entered is what the pose does at the seam's middle; the rig's
// identity, the ranges and the lines are the parent's; and the development tool's manual adjustment of that entry arrives at the same pose.
void HandRevision(){
    const auto root=NewFolder("hand-revision");
    WriteAll(root/"wpd-registration-policy.json",Policy());
    auto r=px::MakeFixedCompositeConditionV3File(Request(root),kHash,kNow);
    Check(r.made,("hand revision, created: "+r.message).c_str());
    const auto parent=m2::LoadActiveFixedCompositeRevisionV3(root/kRevisions,kHash);
    CHECK(parent.has_value());
    if(!parent){std::error_code ignored;fs::remove_all(root,ignored);return;}
    const auto profile=ReadAll(root/parent->condition.source.profile_file);
    const auto request_of=[&](const m2::content_registration::PoseParameters& pose){
        m2::HandRevisionRequest request;
        request.parent=&*parent;request.profile_bytes=profile;request.pose=pose;request.created=kNow;
        return request;
    };
    auto pose=parent->condition.base_pose;
    pose.tx_mm+=0.21;pose.ty_mm-=0.13;pose.rz_deg+=0.05;

    // Refusals: nothing is made.
    {
        auto out=m2::MakeHandRevision(request_of(parent->condition.base_pose),kHash);
        CHECK(out.refusal==m2::HandRevisionRefusal::nothing_to_keep && !out.condition && !out.cover_checked);
        auto far_away=pose;far_away.tx_mm=100;   // the pose range of this test's policy is 5 mm
        out=m2::MakeHandRevision(request_of(far_away),kHash);
        CHECK(out.refusal==m2::HandRevisionRefusal::outside_envelope && !out.condition && !out.cover_checked);
        auto not_a_number=pose;not_a_number.ty_mm=std::nan("");
        out=m2::MakeHandRevision(request_of(not_a_number),kHash);
        CHECK(out.refusal==m2::HandRevisionRefusal::pose_not_finite && !out.condition);
        auto other_profile=request_of(pose);
        const std::string changed=profile+" ";
        other_profile.profile_bytes=changed;
        out=m2::MakeHandRevision(other_profile,kHash);
        CHECK(out.refusal==m2::HandRevisionRefusal::record_refused && !out.condition && !out.what.empty());
        auto no_parent=request_of(pose);no_parent.parent=nullptr;
        REJECT(m2::MakeHandRevision(no_parent,kHash));
        auto no_threads=request_of(pose);no_threads.threads=0;
        REJECT(m2::MakeHandRevision(no_threads,kHash));
        CHECK(Listing(root/kRevisions).size()==1);
    }

    // The record.
    const auto out=m2::MakeHandRevision(request_of(pose),kHash);
    Check(out.refusal==m2::HandRevisionRefusal::none && out.condition.has_value(),
        ("hand revision: "+std::string(m2::HandRevisionRefusalWord(out.refusal))+" "+out.what).c_str());
    if(!out.condition){std::error_code ignored;fs::remove_all(root,ignored);return;}
    const auto& made=*out.condition;
    CHECK(out.cover_checked && out.seam_covered && out.output_covered);
    CHECK(made.revision.sequence==2 && made.revision.parent_sha256==parent->file_sha256 && made.revision.change.kind==Kind::manual_adjustment);
    CHECK(made.base_pose.tx_mm==pose.tx_mm && made.base_pose.ty_mm==pose.ty_mm && made.base_pose.rz_deg==pose.rz_deg &&
        made.base_pose.rx_deg==pose.rx_deg && made.base_pose.ry_deg==pose.ry_deg && made.base_pose.tz_percent==pose.tz_percent);
    CHECK(made.source.profile_file==parent->condition.source.profile_file && made.source.profile_file_sha256==parent->condition.source.profile_file_sha256 &&
        made.source.policy_sha256==parent->condition.source.policy_sha256);
    CHECK(made.orientation==parent->condition.orientation && made.placement==parent->condition.placement && made.seam.column==parent->condition.seam.column &&
        made.raster.width_pixels==parent->condition.raster.width_pixels && made.raster.height_pixels==parent->condition.raster.height_pixels);
    CHECK(made.registration.envelope.position_mm==parent->condition.registration.envelope.position_mm);
    {
        namespace d=m2::hand_revision_detail;
        const d::cr::PoseModel model(parent->profile.parameters.camera_b);
        const auto frame=d::cr::FrameOfRaster(parent->profile.parameters.raster);
        const auto at=d::RelativeDisplacement(model,frame,parent->condition.base_pose,pose,made.seam.column,(made.raster.height_pixels-1)/2.0);
        CHECK(made.revision.change.entered && made.revision.change.entered->seam_dx_px==at.x && made.revision.change.entered->seam_dy_px==at.y);
        CHECK(made.revision.change.entered && made.revision.change.entered->rotation_deg==pose.rz_deg-parent->condition.base_pose.rz_deg);
        CHECK(std::hypot(at.x,at.y)>0.5);   // the change of this test is one that can be seen
        CHECK(made.revision.change.maximum_seam_displacement_px && *made.revision.change.maximum_seam_displacement_px>=std::hypot(at.x,at.y)-1e-9);
    }

    // The development tool's manual adjustment of the same entry, in a copy of the folder, arrives at the same pose (its solver's tolerance).
    {
        const auto copy=NewFolder("hand-revision-tool");
        fs::copy(root,copy,fs::copy_options::recursive);
        auto manual=Request(copy,Kind::manual_adjustment);
        manual.entered=*made.revision.change.entered;
        const auto by_tool=px::MakeFixedCompositeConditionV3File(manual,kHash,kNow);
        Check(by_tool.made,("hand revision, the tool's manual adjustment: "+by_tool.message).c_str());
        const auto active=m2::LoadActiveFixedCompositeRevisionV3(copy/kRevisions,kHash);
        CHECK(active && active->condition.revision.sequence==2);
        if(active){
            const auto& b=active->condition.base_pose;
            CHECK(std::abs(b.tx_mm-pose.tx_mm)<1e-6 && std::abs(b.ty_mm-pose.ty_mm)<1e-6 && std::abs(b.rz_deg-pose.rz_deg)<1e-12);
            CHECK(b.rx_deg==pose.rx_deg && b.ry_deg==pose.ry_deg && b.tz_percent==pose.tz_percent);
        }
        std::error_code ignored;fs::remove_all(copy,ignored);
    }

    // Written and read again: the revision in force is this record, and its base pose is the pose, bit for bit.
    m2::WriteFixedCompositeConditionV3(root/kRevisions,made);
    {
        const auto active=m2::LoadActiveFixedCompositeRevisionV3(root/kRevisions,kHash);
        CHECK(active && active->condition.revision.sequence==2 && active->condition.revision.change.kind==Kind::manual_adjustment);
        if(active){
            const auto& b=active->condition.base_pose;
            CHECK(b.tx_mm==pose.tx_mm && b.ty_mm==pose.ty_mm && b.rz_deg==pose.rz_deg && b.rx_deg==pose.rx_deg && b.ry_deg==pose.ry_deg && b.tz_percent==pose.tz_percent);
            // A second one follows the first: its parent is the record that was just written, and the pose of the first is nothing to keep.
            m2::HandRevisionRequest again;
            again.parent=&*active;again.profile_bytes=profile;again.pose=pose;again.created=kNow;
            CHECK(m2::MakeHandRevision(again,kHash).refusal==m2::HandRevisionRefusal::nothing_to_keep);
            again.pose.tx_mm-=0.21;
            const auto second=m2::MakeHandRevision(again,kHash);
            CHECK(second.refusal==m2::HandRevisionRefusal::none && second.condition && second.condition->revision.sequence==3 &&
                second.condition->revision.parent_sha256==active->file_sha256);
        }
    }

    // A position with a paper surface: a record has no surface, so its base pose is the pose that draws the same at the seam's middle on
    // the table plane. A level paper goes into the translation whole; a slope leaves a difference along the seam, which is returned.
    {
        namespace d=m2::hand_revision_detail;
        const auto& parameters=parent->profile.parameters;
        const d::cr::PoseModel model(parameters.camera_b);
        const auto centre_a=d::cr::PoseModel(parameters.camera_a).Centre({});
        const auto origin=d::cr::SurfaceOriginMm(parameters.raster,parent->condition.seam.column);
        const auto frame=d::cr::FrameOfRaster(parameters.raster);
        const double column=parent->condition.seam.column,middle=(parameters.raster.height_pixels-1)/2.0;
        const auto drawn_at=[&](const m2::RegisteredMapping& m){
            return m2::hand_detail::Moved(d::cr::RegisteredHomography(model,centre_a,origin,m.pose,m.surface),frame,column,middle);
        };
        const auto apart=[](render::Point a,render::Point b){return std::hypot(a.x-b.x,a.y-b.y);};
        const auto along_seam=[&](const m2::RegisteredMapping& a,const m2::RegisteredMapping& b){
            return m2::SeamDifferencePx(model,centre_a,origin,frame,a,b,parent->condition.seam.column,parameters.raster.height_pixels);
        };
        CHECK(out.pose.tx_mm==pose.tx_mm && out.pose.ty_mm==pose.ty_mm && out.seam_difference_px==0);   // without a surface: the pose given

        auto level=request_of(pose);level.surface.h0_mm=3.0;
        const m2::RegisteredMapping seen{pose,level.surface,std::nullopt};
        const auto kept=m2::MakeHandRevision(level,kHash);
        Check(kept.refusal==m2::HandRevisionRefusal::none && kept.condition.has_value(),
            ("hand revision with a level paper: "+std::string(m2::HandRevisionRefusalWord(kept.refusal))+" "+kept.what).c_str());
        if(kept.condition){
            const auto& b=kept.condition->base_pose;
            const m2::RegisteredMapping fixed{b,{},std::nullopt};
            CHECK(b.tx_mm==kept.pose.tx_mm && b.ty_mm==kept.pose.ty_mm);
            CHECK(b.rz_deg==pose.rz_deg && b.rx_deg==pose.rx_deg && b.ry_deg==pose.ry_deg && b.tz_percent==pose.tz_percent);
            CHECK(apart(drawn_at(seen),drawn_at(fixed))<1e-6);                                          // the same at the seam's middle
            CHECK(apart(drawn_at(seen),drawn_at(m2::RegisteredMapping{pose,{},std::nullopt}))>0.5);     // the pose alone is not what was seen
            CHECK(kept.seam_difference_px==along_seam(seen,fixed) && kept.seam_difference_px<0.5);      // a level paper is a translation
            // What the record says was entered is measured to the kept pose.
            const auto at=d::RelativeDisplacement(model,frame,parent->condition.base_pose,b,column,middle);
            CHECK(kept.condition->revision.change.entered && kept.condition->revision.change.entered->seam_dx_px==at.x &&
                kept.condition->revision.change.entered->seam_dy_px==at.y);
        }
        auto sloped=level;sloped.surface.slope_y=0.2;   // steep, because this test's raster is short along the seam
        const auto tilted=m2::MakeHandRevision(sloped,kHash);
        Check(tilted.refusal==m2::HandRevisionRefusal::none && tilted.condition.has_value(),
            ("hand revision with a sloped paper: "+std::string(m2::HandRevisionRefusalWord(tilted.refusal))+" "+tilted.what).c_str());
        if(tilted.condition){
            const m2::RegisteredMapping seen_sloped{pose,sloped.surface,std::nullopt},fixed{tilted.condition->base_pose,{},std::nullopt};
            CHECK(apart(drawn_at(seen_sloped),drawn_at(fixed))<1e-6);
            CHECK(tilted.seam_difference_px==along_seam(seen_sloped,fixed) && tilted.seam_difference_px>kept.seam_difference_px+0.05);   // a slope is not a pose
        }
        auto not_a_height=level;not_a_height.surface.h0_mm=std::nan("");
        CHECK(m2::MakeHandRevision(not_a_height,kHash).refusal==m2::HandRevisionRefusal::pose_not_finite);
        // The base pose with a paper over it is a position to keep (the paper's height moves the picture), not "nothing to keep".
        auto base_raised=request_of(parent->condition.base_pose);base_raised.surface.h0_mm=3.0;
        CHECK(m2::MakeHandRevision(base_raised,kHash).refusal==m2::HandRevisionRefusal::none);
    }

    // A parent with a placement (condition v4): the record keeps it.
    {
        auto placed=*parent;
        const auto turned=rig_turn_cases_detail::Placed(rig_turn_cases_detail::A,1,rig_turn_cases_detail::B,1);
        placed.condition.placement=turned;placed.condition.orientation=m2::UniformMountOrientation(turned).value_or(m2::MountOrientation::normal);
        m2::HandRevisionRequest request;
        request.parent=&placed;request.profile_bytes=profile;request.pose=pose;request.created=kNow;
        const auto kept=m2::MakeHandRevision(request,kHash);
        Check(kept.refusal==m2::HandRevisionRefusal::none && kept.condition.has_value(),
            ("hand revision with a placement: "+std::string(m2::HandRevisionRefusalWord(kept.refusal))+" "+kept.what).c_str());
        CHECK(kept.condition && kept.condition->placement==turned && kept.condition->orientation==placed.condition.orientation);
    }
    std::error_code ignored;fs::remove_all(root,ignored);
}

int main(int argc,char* argv[]){
    try{
        if(argc!=2)throw std::invalid_argument("expected the shared rig profile v2 fixture folder");
        const fs::path fixtures=argv[1];
        profile_path=fixtures/"calibrated-draft.json";
        draft=ReadAll(profile_path);
        if(draft.empty())throw std::runtime_error("fixture profile is missing");
        const auto step=[](const char* name){std::cerr<<"["<<name<<"]"<<std::endl;};
        step("refusals");Refusals();step("chain");Chain();step("migration");MigrationAndLayers();step("direct");CreationCheckDirect();step("brute force");AgainstBruteForce();step("photo correction member");PhotoCorrectionByValues();step("placement carried");PlacementIsCarried();step("hand revision");HandRevision();
    }catch(const std::exception& e){++failures;std::cerr<<"unexpected exception: "<<e.what()<<'\n';}
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures?1:0;
}
