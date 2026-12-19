// The calibration through the path of the mat with the cameras placed either way (#463): the same job, once with A on the left and once with B on the
// left, and in both every value is under the alias of the body it belongs to (the revision, the profile, the report, the record of the grid and the
// record of the confirmation), the pictures and the readings reach the computation in slots (the left one first), and the confirmation stops, with
// nothing written, when the placement in force is not the candidate's.
//
// The computation is replaced by a stand-in that builds the candidate from the pieces the real one calls after its estimate (the profile text of the
// placement, the condition v3 or v4, the binding), so the rest of the job runs for real: the originals are decoded, the sample is composed through the
// review writer, the record is written and the confirmation writes into a copy of the settings folder. The frames are flat JPEGs of the full sensor
// size with a different grey per body, so the picture says which body is the one on the left: the fixed seam render matches the colour of the body on
// the right to the body on the left, so the whole picture is drawn in the grey of the body on the left. Camera and window free; every folder is temporary.
// Argument 1 is the shared rig profile v2 fixture folder.
// Every size, count, value and tolerance below is a value of this test; the rig is synthetic (two cameras side by side, 10 pixels per mm).
#include "a0/phase0/experimental/recalibration_job_core.hpp"
#include "a0/phase0/experimental/recalibration_confirm_core.hpp"
#include "a0/phase0/experimental/recalibration_job.hpp"
#include "a0/common/protocol_json.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/fixed_composite_creation_v3.hpp"
#include "a0/m2/experimental/fixed_composite_profile_common.hpp"
#include "a0/m2/experimental/fixed_composite_recalibration.hpp"
#include "a0/m2/experimental/rig_placement.hpp"
#include "a0/m2/experimental/still_review.hpp"
#include "a0/m2/rig_profile_v2.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "rig_turn_cases.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <vector>

using namespace a0::phase0::experimental;
namespace m2e=a0::m2::experimental;
namespace rc=a0::m2::experimental::recalibration;
namespace cr=a0::m2::experimental::content_registration;
namespace render=a0::m2::render;
namespace ps=a0::phase0::experimental::pair_synthetic;
namespace json=a0::common::protocol_json;
namespace fs=std::filesystem;

namespace {
int checks=0,failures=0;
void Check(bool value,const char* what,int line){++checks;if(!value){++failures;std::cerr<<"FAILED (line "<<line<<"): "<<what<<'\n';}}
#define CHECK(expr) Check((expr),#expr,__LINE__)
bool Has(const std::string& text,const std::string& part){return text.find(part)!=std::string::npos;}

const m2e::FixedCompositeSha256 kHash=ps::Hash();
const auto kNow=std::chrono::system_clock::time_point{std::chrono::sys_days{std::chrono::year{2000}/1/1}+std::chrono::hours(12)};
constexpr const char* kMeasuredAt="2000-01-01T00:00:00Z";
constexpr const char* kRecord="{\"schema\":\"test-record\"}";

std::string ReadAll(const fs::path& path){std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
bool Close(double a,double b){return std::abs(a-b)<1e-6;}
std::vector<unsigned char> Bytes(const std::string& text){return std::vector<unsigned char>(text.begin(),text.end());}
// Every file of a folder, by relative name, with its bytes: two snapshots are equal when nothing was added, removed or changed.
std::map<std::string,std::string> Snapshot(const fs::path& folder){
    std::map<std::string,std::string> files;
    if(!fs::exists(folder))return files;
    for(const auto& entry:fs::recursive_directory_iterator(folder))
        if(entry.is_regular_file())files[fs::relative(entry.path(),folder).generic_string()]=ReadAll(entry.path());
    return files;
}
fs::path TempParent(){
    char* value=nullptr;size_t length=0;
    if(_dupenv_s(&value,&length,"A0_TEST_TMPDIR")==0 && value!=nullptr){
        const std::string text(value);std::free(value);
        if(!text.empty())return fs::path(text);
    }
    return fs::temp_directory_path();
}
fs::path root;
std::string fixture;
fs::path NewFolder(const std::string& name){const auto path=root/name;fs::create_directories(path);return path;}
void CopyFolder(const fs::path& from,const fs::path& to){fs::copy(from,to,fs::copy_options::recursive);}

struct JsonFailure {[[noreturn]] static void Fail(std::string_view,std::string_view){throw std::invalid_argument("test json");}};
json::JsonValue Tree(const std::string& text){return json::BasicJsonParser<JsonFailure>(text).Parse();}
const json::JsonValue& At(const json::JsonValue& v,const char* key){return v.object.at(key);}
double NumberOf(const json::JsonValue& v){return std::stod(v.string);}
render::Matrix3 MatrixOfProfile(const json::JsonValue& profile,const char* alias){
    const auto& rows=At(At(At(At(profile,"cameras"),alias),"projection"),"documentToImage").array;
    render::Matrix3 m{};
    for(size_t r=0;r<3;++r)for(size_t c=0;c<3;++c)m[r*3+c]=std::stod(rows[r].array[c].string);
    return m;
}

m2e::RigPlacement PlacedBoth(m2e::RigBody left,int turns){
    return m2e::RigPlacement{m2e::PlacedCamera{left,m2e::QuarterTurns::Check(turns)},m2e::PlacedCamera{m2e::OtherBody(left),m2e::QuarterTurns::Check(turns)}};
}

// ---- The settings: revision r000001 in today's placement (A on the left), the synthetic rig ---------------------------------------------------
std::string RigText(){
    using ps::detail::WithMatrix;
    return WithMatrix(WithMatrix(fixture,0,{10,0,100,0,10,100}),1,{10,0,-5660,0,10,100});
}
// 180 mm x 160 mm at 254 DPI: 1800 x 1600 pixels, the synthetic rig's seam column 900 (X = 650 mm).
render::OutputRaster Raster(){return ps::Raster(560000,100000,740000,260000,254);}
fs::path MakeSettingsOfRig(const std::string& name,const std::string& profile,const render::OutputRaster& raster){
    const auto folder=NewFolder(name);
    auto c=ps::SampleCondition(folder,profile,m2e::MountOrientation::normal,raster);
    c.registration.envelope={5,1,0.5,2};
    c.registration.surface_envelope=m2e::SurfaceEnvelope{10,2};
    c.registration.limits.convergence_px=0.05;
    c.registration.limits.minimum_unique_blocks=2;
    m2e::ValidateFixedCompositeConditionV3(c);
    const auto revisions=folder/std::string(m2e::kFixedCompositeRevisionFolderName);
    fs::create_directories(revisions);
    m2e::WriteFixedCompositeConditionV3(revisions,c);
    return folder;
}
fs::path MakeSettings(const std::string& name){return MakeSettingsOfRig(name,RigText(),Raster());}
// Two cameras 620 mm apart (A's principal point at X = 400 mm, B's at X = 1020 mm, both at Y = 240 mm, 10 pixels per mm), the raster 1080 mm x 180 mm
// at 254 DPI. With both bodies turned a quarter the carried covers leave a gap, so the provisional condition cannot be made from the revision in force.
std::string PortraitRigText(){
    using ps::detail::WithMatrix;
    return WithMatrix(WithMatrix(fixture,0,{10,0,-320.5,0,10,55.5}),1,{10,0,-6520.5,0,10,55.5});
}
render::OutputRaster PortraitRaster(){return ps::Raster(100000,150000,1180000,330000,254);}
std::optional<m2e::LoadedFixedCompositeConditionV3> Active(const fs::path& settings){
    return m2e::LoadActiveFixedCompositeRevisionV3(settings/std::string(m2e::kFixedCompositeRevisionFolderName),kHash);
}

// ---- Values that differ per body ----------------------------------------------------------------------------------------------------------
// Greys of the pair with the drawing and of the pair on the mat alone (CAM-A first), and one reading per body. A reading is a function of the body, never of
// the side it sits on: CAM-A tilts 1.25 degrees and its fit has 0.41 px rms; CAM-B 2.5 degrees and 0.82 px.
constexpr int kPairGrey[2]{90,170};
constexpr int kMatGrey[2]{60,200};
rc::MatGridReading ReadingOf(std::size_t body){
    const double d=static_cast<double>(body)+1.0;
    rc::MatGridReading r;
    r.measured=true;
    r.lattice_to_plane={0.0101*d,0.00031*d,-0.2127*d,-0.00027*d,0.0099*d,-0.1043*d,0.000001*d,-0.0000007*d,1.0};
    r.tilt_deg_by_method={1.25*d,1.3*d,1.21*d};
    r.tilt_deg=1.25*d;
    r.method_spread_deg=0.0937*d;
    r.fit=rc::ProfileFit{0.41*d,1.73*d,static_cast<unsigned>(2000+body)};
    r.visible_fraction=0.35*d;
    r.lines={static_cast<unsigned>(21+body),static_cast<unsigned>(17+body)};
    r.settle_step_px=0.0123*d;
    for(int k=0;k<5+static_cast<int>(body);++k)r.nodes.push_back(rc::mat::IntersectionNode{k-2,3*k-1,rc::mat::Point{0.01*k*d-0.07,-0.02*k*d+0.031}});
    return r;
}
// What the stand-in saw and what the job asked it.
struct Seen {
    std::vector<std::string> grid_aliases;
    std::vector<int> grid_grey;
    std::vector<double> grid_tx;                      // the projection's translation along X, per call
    int proposed=0;
    int from_drawing=0;                               // how many times the provisional condition was made again from the pair with the drawing
    std::array<int,2> slot_grey{-1,-1};               // the pictures of the pair with the drawing, in slots
    std::array<double,2> slot_tilt{0,0};              // the readings, in slots
    std::array<std::string,2> slot_mat_sha;
    std::string slot_original_sha[2];
    std::optional<m2e::RigPlacement> active_placement;
    std::string active_sha;
};
// The candidate that the real mat path would make, built from the same public pieces it calls (rc::MatProfileText, MakeFixedCompositeConditionV3,
// BindFixedCompositeProfileV3): the new matrices are in slots, the left one 20 pixels from where the condition had it, and the same raster and seam.
rc::Proposal Propose(const rc::Inputs& in,const std::array<rc::MatGridReading,2>& readings,const std::array<std::string,2>& mat_sha){
    const std::array<render::Matrix3,2> matrices{render::Matrix3{10,0,120,0,10,100,0,0,1},render::Matrix3{10,0,-5640,0,10,100,0,0,1}};
    rc::MatProvenance provenance;
    provenance.provenance_id="pair-mat-0123456789abcdef";provenance.measured_at_utc=in.measured_at_utc;
    provenance.input_sha256=mat_sha;provenance.fit={readings[0].fit,readings[1].fit};
    const auto placement=m2e::PlacementOfCondition(in.active);
    const auto profile=rc::MatProfileText(in.profile_bytes,matrices,provenance,placement);
    const std::string record_sha=in.hash(Bytes(kRecord));
    m2e::FixedCompositeV3Request request;
    request.profile_file=m2e::FixedCompositeProfileFileName(in.hash(Bytes(profile)));request.profile_bytes=profile;
    request.policy_sha256=in.active.source.policy_sha256;
    request.sequence=in.active.revision.sequence+1;request.parent_sha256=in.active_sha256;
    request.change.kind=m2e::FixedCompositeRevisionKind::recalibrated;request.change.report_sha256=record_sha;request.change.pair_id=in.pair_id;
    request.orientation=in.active.orientation;request.placement=in.active.placement;request.raster=in.active.raster;
    request.seam_column=in.active.seam.column;request.seam_origin=m2e::FixedSeamOrigin::operator_set;
    request.registration=in.active.registration;request.seam_gate=in.active.seam_gate;request.revision_rules=in.active.revision_rules;
    const auto condition=m2e::MakeFixedCompositeConditionV3(request,in.now,in.hash,[](const m2e::FixedCompositeConditionV3&,const m2e::FixedCompositeProfileBinding&){});
    auto text=m2e::FormatFixedCompositeConditionV3(condition)+"\n";
    auto sha=in.hash(Bytes(text));
    auto binding=m2e::BindFixedCompositeProfileV3(condition,profile,in.hash);
    rc::Proposal p;
    p.candidate=rc::Candidate{profile,request.profile_file,condition,std::move(text),std::move(sha),std::move(binding),m2e::CreationCheckDetailsV3{}};
    p.wide_performed=true;p.wide.determined=true;p.wide.tiles_agreed=21;p.wide.correspondences=14;
    p.wide.pose=cr::PoseParameters{0,0,0.8,30.0,-1.7,0};p.wide.residual_rms_mm=1.25;p.wide.residual_max_mm=3.5;
    p.fine_raster=in.active.raster;
    p.estimate.state=cr::RegistrationState::verified;p.estimate.has_estimate=true;
    p.estimate_record_text=kRecord;p.estimate_record_sha256=record_sha;
    p.verification.performed=true;p.verification.limit_px=in.active.registration.limits.convergence_px;
    p.verification.state=cr::RegistrationState::verified;p.verification.passed=true;
    p.mat=rc::MatReport{};
    rc::PaperShift shift;shift.state=rc::PaperShiftState::measured;
    p.mat->paper_shift=shift;
    p.ready=true;
    return p;
}
RecalibrationComputation StandIn(Seen& seen){
    RecalibrationComputation c;
    c.measure_grid=[&seen](const render::BgrImage& picture,std::string_view alias,const render::CameraProjection& projection){
        seen.grid_aliases.emplace_back(alias);
        seen.grid_grey.push_back(picture.bgr.empty()?-1:static_cast<int>(picture.bgr[0]));
        seen.grid_tx.push_back(projection.document_to_image[2]);
        return ReadingOf(alias=="CAM-A"?0:1);
    };
    c.propose_from_mat=[&seen](const rc::Inputs& in,const std::array<rc::MatGridReading,2>& readings,const std::array<std::string,2>& mat_sha,std::int64_t){
        ++seen.proposed;
        seen.slot_grey={in.camera_a?static_cast<int>(in.camera_a->bgr[0]):-1,in.camera_b?static_cast<int>(in.camera_b->bgr[0]):-1};
        seen.slot_tilt={readings[0].tilt_deg,readings[1].tilt_deg};
        seen.slot_mat_sha=mat_sha;
        seen.slot_original_sha[0]=in.original_a_sha256;seen.slot_original_sha[1]=in.original_b_sha256;
        seen.active_placement=in.active.placement;seen.active_sha=in.active_sha256;
        return Propose(in,readings,mat_sha);
    };
    // The stand-in never makes the provisional condition again: a call is counted and is an error (the scenes that use it all have a provisional condition).
    c.provisional_from_drawing=[&seen](const m2e::LoadedFixedCompositeConditionV3&,std::string_view,const m2e::RigPlacement&,const render::BgrImage&,
        const render::BgrImage&,rc::RasterPlacement,rc::SeamPlacement,const m2e::FixedCompositeSha256&)->m2e::ProvisionalFromDrawing{
        ++seen.from_drawing;
        throw std::logic_error("the provisional condition was made again from the drawing in a scene that has one");
    };
    return c;
}

bool Near(int value,int want){return std::abs(value-want)<=8;}
int GreyAt(const render::BgrImage& image,double fraction){
    if(image.width==0 || image.height==0 || image.bgr.size()<static_cast<size_t>(image.width)*image.height*3){Check(false,"the picture is there",__LINE__);return -1;}
    return image.bgr[(static_cast<size_t>(image.height/2)*image.width+static_cast<unsigned>(image.width*fraction))*3+1];
}

// ---- One job and what it must have written, for either placement ----------------------------------------------------------------------------
// `layout` is the placement of the cameras now; the settings hold revision 1 in today's placement either way. B on the left means that the job starts
// from the provisional condition, and its candidate is a revision with the placement in it (condition v4); A on the left is the job as it was.
void ThroughTheMatPath(const std::string& tag,const std::optional<m2e::RigPlacement>& layout){
    std::cout<<"the mat path, "<<tag<<"\n";
    const bool b_left=layout.has_value();
    const char* left=b_left?"CAM-B":"CAM-A";
    const char* right=b_left?"CAM-A":"CAM-B";
    const std::size_t left_body=b_left?1:0,right_body=b_left?0:1;
    const auto settings=MakeSettings("settings-"+tag);
    const auto parent=Active(settings);
    CHECK(parent.has_value());
    if(!parent)return;
    const auto pair=ps::WriteFrames(NewFolder("pair-"+tag),ps::Flat(kPairGrey[0]),ps::Flat(kPairGrey[1]));
    const auto mat=ps::WriteFrames(NewFolder("mat-"+tag),ps::Flat(kMatGrey[0]),ps::Flat(kMatGrey[1]));
    const std::string pair_sha[2]{ps::Sha(pair.a),ps::Sha(pair.b)};
    const std::string mat_sha[2]{ps::Sha(mat.a),ps::Sha(mat.b)};
    CHECK(pair_sha[0]!=pair_sha[1] && mat_sha[0]!=mat_sha[1] && pair_sha[0]!=mat_sha[0]);

    Seen seen;
    RecalibrationJobRequest request;
    request.original_a=pair.a;request.original_b=pair.b;request.pair_id="pair-0042";request.measured_at_utc=kMeasuredAt;
    RecalibrationMatPair mat_pair;
    mat_pair.original_a=mat.a;mat_pair.original_b=mat.b;mat_pair.pair_id="pair-0007";mat_pair.measured_at_utc="2000-01-01T00:00:05Z";
    request.mat_pair=mat_pair;
    request.rig_layout=layout;
    request.settings_folder=settings;request.staging_folder=root/("staging-"+tag);
    request.hash=kHash;request.live_view_stopped=true;request.thread_count=2;request.now=kNow;
    request.computation=StandIn(seen);
    const auto before=Snapshot(settings);
    const auto o=RunRecalibrationJob(request);
    CHECK(Snapshot(settings)==before);   // the job reads the settings and writes nothing there
    CHECK(seen.from_drawing==0 && !o.provisional_from_drawing);   // today's path and the carried cameras that leave a condition: nothing is made again
    if(!o.candidate){
        for(const auto& f:o.findings)std::cerr<<"  finding "<<f.code<<" "<<f.reason<<'\n';
        CHECK(o.candidate.has_value());
        return;
    }
    const auto& candidate=*o.candidate;
    const auto staging=request.staging_folder;

    // What the measurement and the computation were given: the pictures and the readings by body for the grid, in slots for the computation.
    CHECK(seen.grid_aliases==std::vector<std::string>({"CAM-A","CAM-B"}) && seen.grid_grey.size()==2 && seen.grid_tx.size()==2);
    if(seen.grid_grey.size()==2){CHECK(Near(seen.grid_grey[0],kMatGrey[0]) && Near(seen.grid_grey[1],kMatGrey[1]));}
    // The projection of a body is the matrix of the side it is on: the left one has the matrix at X = 100, the right one the matrix at X = -5660.
    if(seen.grid_tx.size()==2){
        CHECK(std::abs(seen.grid_tx[left_body]-100)<1e-3 && std::abs(seen.grid_tx[right_body]+5660)<1e-3);
    }
    CHECK(seen.proposed==1);
    CHECK(Near(seen.slot_grey[0],kPairGrey[left_body]) && Near(seen.slot_grey[1],kPairGrey[right_body]));
    CHECK(seen.slot_tilt[0]==ReadingOf(left_body).tilt_deg && seen.slot_tilt[1]==ReadingOf(right_body).tilt_deg && seen.slot_tilt[0]!=seen.slot_tilt[1]);
    CHECK(seen.slot_mat_sha[0]==mat_sha[left_body] && seen.slot_mat_sha[1]==mat_sha[right_body]);
    CHECK(seen.slot_original_sha[0]==pair_sha[left_body] && seen.slot_original_sha[1]==pair_sha[right_body]);
    // The condition it was given is the placement's: the provisional one when B is on the left, and the parent on disk is its parent either way.
    CHECK(m2e::PlacementOfCondition(parent->condition)==m2e::RigPlacement{});
    CHECK(seen.active_sha==parent->file_sha256 && o.parent_sha256==parent->file_sha256);
    if(b_left){
        CHECK(seen.active_placement && *seen.active_placement==*layout);
        CHECK(o.provisional_sha256.size()==64 && o.provisional_sha256!=parent->file_sha256);
    }else{
        CHECK(!seen.active_placement.has_value() && o.provisional_sha256.empty());
    }
    CHECK(o.rig_layout && *o.rig_layout==layout.value_or(m2e::RigPlacement{}));

    // The record of the grid is in alias order, each reading under its own body.
    CHECK(o.mat_grid.has_value());
    if(o.mat_grid){
        CHECK(o.mat_grid->reading[0].tilt_deg==ReadingOf(0).tilt_deg && o.mat_grid->reading[1].tilt_deg==ReadingOf(1).tilt_deg);
        CHECK(o.mat_grid->original_sha256[0]==mat_sha[0] && o.mat_grid->original_sha256[1]==mat_sha[1]);
    }

    // The candidate revision.
    CHECK(candidate.condition.revision.sequence==2 && candidate.condition.revision.parent_sha256==std::optional<std::string>(parent->file_sha256));
    CHECK(m2e::PlacementOfCondition(candidate.condition)==layout.value_or(m2e::RigPlacement{}) && candidate.condition.placement.has_value()==b_left);
    CHECK(Has(candidate.text,"\"schema\":\""+std::string(b_left?"a0.fixed-composite-condition.v4":"a0.fixed-composite-condition.v3")+"\""));
    if(b_left){
        CHECK(Has(candidate.text,"\"referenceCamera\":\"CAM-B\",\"targetCamera\":\"CAM-A\"") && Has(candidate.text,"\"mountQuarterTurns\":{\"CAM-A\":0,\"CAM-B\":0}"));
        CHECK(!Has(candidate.text,"mountOrientation"));
    }else{
        CHECK(!Has(candidate.text,"referenceCamera") && !Has(candidate.text,"mountQuarterTurns") && Has(candidate.text,"\"mountOrientation\":\"normal\""));
    }
    CHECK(ReadAll(staging/"candidate-revision.json")==candidate.text && ReadAll(staging/"candidate-profile.json")==candidate.profile_bytes);

    // The candidate profile: the left matrix under the alias of the body on the left, the readings' fit and the mat photographs under their own body.
    {
        const auto profile=Tree(candidate.profile_bytes);
        const auto left_matrix=MatrixOfProfile(profile,left),right_matrix=MatrixOfProfile(profile,right);
        CHECK(Close(left_matrix[2],120) && Close(right_matrix[2],-5640));
        const auto& calibration=At(profile,"calibration");
        CHECK(At(At(calibration,"inputSha256"),"CAM-A").string==mat_sha[0] && At(At(calibration,"inputSha256"),"CAM-B").string==mat_sha[1]);
        CHECK(Close(NumberOf(At(At(At(calibration,"fitResidualPixels"),"CAM-A"),"rms")),ReadingOf(0).fit.rms_px) && Close(NumberOf(At(At(At(calibration,"fitResidualPixels"),"CAM-B"),"rms")),ReadingOf(1).fit.rms_px));
        CHECK(At(At(profile,"documentPlane"),"cameraOrder").string==(b_left?"CAM-B-left-CAM-A-right":"CAM-A-left-CAM-B-right"));
        CHECK(At(profile,"schemaVersion").string==(b_left?"2.1.0":"2.0.0"));
    }

    // The report of the job: the roles, the originals, the layout and the grid by alias.
    {
        const auto text=ReadAll(staging/"recalibration-report.json");
        const auto report=Tree(text);
        CHECK(At(report,"referenceCamera").string==left && At(report,"targetCamera").string==right);
        CHECK(Has(text,std::string("\"referenceCamera\":\"")+left+"\",\"targetCamera\":\""+right+"\""));
        CHECK(At(At(report,"originalSha256"),"CAM-A").string==pair_sha[0] && At(At(report,"originalSha256"),"CAM-B").string==pair_sha[1]);
        CHECK(At(At(report,"parent"),"revisionSha256").string==parent->file_sha256);
        if(b_left){
            CHECK(Has(text,"\"rigLayout\":"+m2e::RigPlacementJson(*layout)) && At(report,"provisionalConditionSha256").string==o.provisional_sha256);
        }else{
            CHECK(!Has(text,"rigLayout") && !Has(text,"provisionalConditionSha256"));
        }
        const auto& grid=At(report,"matGrid");
        CHECK(At(At(grid,"originalSha256"),"CAM-A").string==mat_sha[0] && At(At(grid,"originalSha256"),"CAM-B").string==mat_sha[1]);
        for(std::size_t body=0;body<2;++body){
            const auto& entry=At(At(grid,"cameras"),body?"CAM-B":"CAM-A");
            CHECK(At(entry,"measured").boolean && Close(NumberOf(At(entry,"tiltDeg")),ReadingOf(body).tilt_deg) && Close(NumberOf(At(entry,"fitRmsPx")),ReadingOf(body).fit.rms_px));
        }
        CHECK(At(At(report,"candidate"),"revisionSha256").string==candidate.sha256);
    }

    // The sample is the composite of the candidate: the left of the picture is the body on the left (the body on the right is matched to it in colour),
    // and the review's inputs stay in alias order.
    {
        CHECK(GreyAt(o.thumbnail,0.125)>=0);
        CHECK(Near(GreyAt(o.thumbnail,0.125),kPairGrey[left_body]) && Near(GreyAt(o.thumbnail,0.875),kPairGrey[left_body]));
        const auto review=staging/"review"/"uncalibrated-review.json";
        CHECK(fs::exists(review));
        if(fs::exists(review)){
            const auto saved=m2e::LoadSavedStillReview(review);
            CHECK(saved.camera_a_sha256==pair_sha[0] && saved.camera_b_sha256==pair_sha[1]);
            CHECK(saved.placement.has_value()==b_left);
            if(b_left && saved.placement)CHECK(saved.placement->placement==*layout && !saved.placement->provisional);
            const auto text=ReadAll(review);
            CHECK(Has(text,b_left?"\"a0.uncalibrated-still-review.v14\"":"\"a0.uncalibrated-still-review.v13\""));
        }
    }

    // ---- The confirmation ----
    const auto fresh=[&](const std::string& name){const auto copy=root/name;CopyFolder(settings,copy);return copy;};
    // The placement in force now is not the candidate's: nothing is written, anywhere.
    {
        const auto copy=fresh("confirm-stopped-"+tag);
        const auto settings_before=Snapshot(copy);
        const auto staging_before=Snapshot(staging);
        const std::vector<m2e::RigPlacement> others=b_left
            ?std::vector<m2e::RigPlacement>{m2e::RigPlacement{},PlacedBoth(m2e::RigBody::cam_b,2),PlacedBoth(m2e::RigBody::cam_a,2)}
            :std::vector<m2e::RigPlacement>{PlacedBoth(m2e::RigBody::cam_b,0),PlacedBoth(m2e::RigBody::cam_b,2),PlacedBoth(m2e::RigBody::cam_a,2)};
        for(const auto& now:others){
            const auto stopped=ConfirmRecalibration(o,copy,kHash,RecalibrationConfirmOptions{true,now});
            CHECK(!stopped.written && stopped.reason=="placement-changed" && stopped.revision_sha256.empty() && stopped.sequence==0);
            CHECK(Snapshot(copy)==settings_before && Snapshot(staging)==staging_before);
            CHECK(Active(copy) && Active(copy)->file_sha256==parent->file_sha256);
        }
    }
    // The placement in force is the candidate's: the revision is written, and read back with the placement it was made for.
    {
        const auto copy=fresh("confirm-written-"+tag);
        const auto confirmed=ConfirmRecalibration(o,copy,kHash,RecalibrationConfirmOptions{true,layout.value_or(m2e::RigPlacement{})});
        CHECK(confirmed.written && confirmed.reason.empty() && confirmed.sequence==2 && confirmed.revision_sha256==candidate.sha256);
        const auto now=Active(copy);
        CHECK(now.has_value() && now->condition.revision.sequence==2 && now->file_sha256==candidate.sha256);
        if(now){
            CHECK(m2e::PlacementOfCondition(now->condition)==layout.value_or(m2e::RigPlacement{}) && now->condition.placement.has_value()==b_left);
            CHECK(now->condition.revision.parent_sha256==std::optional<std::string>(parent->file_sha256));
        }
        const auto mark=ReadAll(staging/"confirmation.json");
        CHECK(Has(mark,std::string("\"referenceCamera\":\"")+left+"\",\"targetCamera\":\""+right+"\""));
    }
}

// ---- The path of one pair after a quarter turn (#463 stage 2) --------------------------------------------------------------------------------
// The path of one pair rewrites the target's block alone, so it runs only for the condition's own placement and one that the older formats say. Every
// one of the 32 placements that is not IsMountOrientationPlacement (odd counts, counts that differ, B on the left) is refused with placement-changed
// before anything is read or made; so is today's other placement (both turned 180 degrees), which is not the condition's.
void OnePairAfterATurn(){
    std::cout<<"the path of one pair after a turn\n";
    const auto settings=MakeSettings("settings-one-pair-turns");
    const auto before=Snapshot(settings);
    int refused=0,not_mount=0,index=0;
    for(const auto& layout:AllPlacements()){
        if(layout==m2e::RigPlacement{})continue;
        not_mount+=m2e::IsMountOrientationPlacement(layout)?0:1;
        RecalibrationJobRequest request;
        request.original_a=root/"never-read-a.jpg";request.original_b=root/"never-read-b.jpg";
        request.sha_a=std::string(64,'a');request.sha_b=std::string(64,'b');
        request.pair_id="pair-0042";request.measured_at_utc=kMeasuredAt;
        request.rig_layout=layout;
        request.settings_folder=settings;request.staging_folder=root/("staging-one-pair-"+std::to_string(++index));
        request.hash=kHash;request.live_view_stopped=true;request.thread_count=1;request.now=kNow;
        const auto o=RunRecalibrationJob(request);
        bool changed=false;
        for(const auto& f:o.findings)changed=changed || f.code=="placement-changed";
        CHECK(changed && !o.candidate && !fs::exists(request.staging_folder) && o.provisional_sha256.empty());
        CHECK(o.rig_layout && *o.rig_layout==layout);
        refused+=changed?1:0;
    }
    CHECK(refused==31 && not_mount==30);
    CHECK(Snapshot(settings)==before);
}

// ---- The path of the mat with the bodies turned one odd and one even (#464 H-3) -----------------------------------------------------------------
// One body turned a quarter and the other not give one upright picture and one on its side; the wide search cuts two windows of one size from them,
// so such a placement is treated by the same rule as every other: it is not refused by name. The photographs below do not exist, so a placement that
// gets past the provisional condition stops at the decode of the mat (mat-pair-decode-failed) with nothing measured or proposed; one whose provisional
// condition is refused says so with the provisional condition's own reason (uncovered or invalid). The job writes nothing into the settings.
void MatPathTurnsDiffer(){
    std::cout<<"the path of the mat with turns that differ\n";
    const auto settings=MakeSettings("settings-turns-differ");
    const auto before=Snapshot(settings);
    int went_on=0,refused=0,mixed=0,index=0;
    for(const auto& layout:AllPlacements()){
        if(layout.left.turns.Odd()==layout.right.turns.Odd())continue;
        ++mixed;
        Seen seen;
        RecalibrationJobRequest request;
        request.original_a=root/"never-read-a.jpg";request.original_b=root/"never-read-b.jpg";
        request.sha_a=std::string(64,'a');request.sha_b=std::string(64,'b');
        request.pair_id="pair-0042";request.measured_at_utc=kMeasuredAt;
        RecalibrationMatPair mat_pair;
        mat_pair.original_a=root/"never-read-mat-a.jpg";mat_pair.original_b=root/"never-read-mat-b.jpg";
        mat_pair.sha_a=std::string(64,'c');mat_pair.sha_b=std::string(64,'d');
        mat_pair.pair_id="pair-0007";mat_pair.measured_at_utc="2000-01-01T00:00:05Z";
        request.mat_pair=mat_pair;
        request.rig_layout=layout;
        request.settings_folder=settings;request.staging_folder=root/("staging-turns-differ-"+std::to_string(++index));
        request.hash=kHash;request.live_view_stopped=true;request.thread_count=1;request.now=kNow;
        request.computation=StandIn(seen);
        // This loop holds the refusal of the carried cameras itself (the originals are never read): the provisional condition is not made again
        // from the drawing here. DrawingStart below says what the job does when it is.
        request.computation.provisional_from_drawing=nullptr;
        const auto o=RunRecalibrationJob(request);
        // Not refused for the turns that differ: no such finding, no such line on the log, no such sentence on the screen.
        bool by_shape=false,changed=false,decode_failed=false,provisional_refused=false;
        for(const auto& f:o.findings){
            by_shape=by_shape || f.reason=="sides-differ-in-shape";
            changed=changed || f.code=="placement-changed";
            decode_failed=decode_failed || f.code=="mat-pair-decode-failed";
            provisional_refused=provisional_refused || (f.code=="placement-unusable" && (f.reason=="uncovered" || f.reason=="invalid"));
        }
        CHECK(!by_shape && !changed);
        for(const auto& l:o.log_lines)CHECK(!Has(l,"recalibration_placement_refused") && !Has(l,"sides-differ-in-shape"));
        for(const auto& l:o.screen_lines)CHECK(!Has(l,"2 台の向きがそろっていないため"));
        CHECK(o.findings.size()==1 && (decode_failed!=provisional_refused));
        CHECK(!o.candidate && o.rig_layout && *o.rig_layout==layout);
        CHECK(seen.grid_aliases.empty() && seen.proposed==0 && seen.from_drawing==0 && !o.provisional_from_drawing);
        if(provisional_refused){
            CHECK(!fs::exists(request.staging_folder) && o.provisional_sha256.empty());
            ++refused;
        }else{
            CHECK(o.provisional_sha256.size()==64);
            ++went_on;
        }
    }
    // Of the 32 placements, the 16 whose two counts differ in parity (each body has two odd and two even counts, on either side).
    CHECK(mixed==16 && went_on+refused==mixed);
    std::cout<<"  mixed placements: "<<mixed<<" went on to the mat: "<<went_on<<" provisional condition refused: "<<refused<<"\n";
    CHECK(Snapshot(settings)==before);
}

// ---- The words of a side in the lines of a refused calibration (#464 M-16) -------------------------------------------------------------------
// The job's own lines (outcome.screen_lines) go through the pipe and never name a camera alias: they name the side where the body sits now. A
// screen that shows the lines itself (RecalibrationDisplayLines with RigWordForm::with_alias_when_moved) adds the alias of the body after the word of
// a side whose body is not today's. At today's placement both forms are the job's own lines, byte for byte.
RecalibrationJobOutcome RunRefusedMatJob(const std::string& tag,const std::optional<m2e::RigPlacement>& layout,RecalibrationComputation computation){
    const auto settings=MakeSettings("settings-"+tag);
    const auto pair=ps::WriteFrames(NewFolder("pair-"+tag),ps::Flat(kPairGrey[0]),ps::Flat(kPairGrey[1]));
    const auto mat=ps::WriteFrames(NewFolder("mat-"+tag),ps::Flat(kMatGrey[0]),ps::Flat(kMatGrey[1]));
    RecalibrationJobRequest request;
    request.original_a=pair.a;request.original_b=pair.b;request.pair_id="pair-0042";request.measured_at_utc=kMeasuredAt;
    RecalibrationMatPair mat_pair;
    mat_pair.original_a=mat.a;mat_pair.original_b=mat.b;mat_pair.pair_id="pair-0007";mat_pair.measured_at_utc="2000-01-01T00:00:05Z";
    request.mat_pair=mat_pair;
    request.rig_layout=layout;
    request.settings_folder=settings;request.staging_folder=root/("staging-"+tag);
    request.hash=kHash;request.live_view_stopped=true;request.thread_count=1;request.now=kNow;
    request.computation=std::move(computation);
    const auto before=Snapshot(settings);
    auto o=RunRecalibrationJob(request);
    CHECK(Snapshot(settings)==before);
    CHECK(!o.candidate);
    return o;
}
bool AnyLineHas(const std::vector<std::string>& lines,const std::string& part){
    return std::any_of(lines.begin(),lines.end(),[&](const std::string& l){return Has(l,part);});
}
bool NoAlias(const std::vector<std::string>& lines){return !AnyLineHas(lines,"CAM-");}

void SideWordsOfARefusal(){
    std::cout<<"the words of a side in a refused calibration\n";
    const auto swapped=PlacedBoth(m2e::RigBody::cam_b,0);
    // 1. The grid of CAM-A is not read. With B on the left CAM-A is the right camera: the finding is said of the right side.
    const auto grid_refused=[]{
        RecalibrationComputation c;
        c.measure_grid=[](const render::BgrImage&,std::string_view alias,const render::CameraProjection&){
            if(alias!="CAM-A")return ReadingOf(1);
            rc::MatGridReading refused;
            refused.measured=false;
            refused.refusal="no-grid-found";
            return refused;
        };
        c.propose_from_mat=[](const rc::Inputs&,const std::array<rc::MatGridReading,2>&,const std::array<std::string,2>&,std::int64_t){
            Check(false,"nothing is proposed after a grid that was not read",__LINE__);
            return rc::Proposal{};
        };
        return c;
    };
    {
        const auto today=RunRefusedMatJob("grid-today",std::nullopt,grid_refused());
        CHECK(today.facts.mat_grid_refused[0] && !today.facts.mat_grid_refused[1]);
        CHECK(AnyLineHas(today.screen_lines,"左のカメラで撮ったマットの方眼") && NoAlias(today.screen_lines));
        CHECK(RecalibrationDisplayLines(today).lines==today.screen_lines);
        CHECK(RecalibrationDisplayLines(today,rig_layout_text::RigWordForm::with_alias_when_moved).lines==today.screen_lines);

        const auto moved=RunRefusedMatJob("grid-swapped",swapped,grid_refused());
        // The flags and the finding are by side: CAM-A sits on the right.
        CHECK(!moved.facts.mat_grid_refused[0] && moved.facts.mat_grid_refused[1]);
        CHECK(AnyLineHas(moved.screen_lines,"右のカメラで撮ったマットの方眼") && !AnyLineHas(moved.screen_lines,"左のカメラで撮ったマットの方眼"));
        CHECK(NoAlias(moved.screen_lines) && RecalibrationDisplayLines(moved).lines==moved.screen_lines);
        const auto shown=RecalibrationDisplayLines(moved,rig_layout_text::RigWordForm::with_alias_when_moved);
        CHECK(AnyLineHas(shown.lines,"右のカメラ（CAM-A）で撮ったマットの方眼") && !AnyLineHas(shown.lines,"CAM-B"));
        CHECK(shown.lines.size()==moved.screen_lines.size() && shown.reasons_end==RecalibrationDisplayLines(moved).reasons_end);
        // The log keeps its alias order and says the camera by alias.
        bool logged=false;
        for(const auto& l:moved.log_lines)logged=logged || (Has(l,"recalibration_mat_grid_refused") && Has(l,"camera=a refusal=no-grid-found"));
        CHECK(logged);
    }
    // 2. The mat stage refuses the tilt of the body that tilts 2.5 degrees (CAM-B, ReadingOf(1)); the numbers are in slots, as the computation gives them.
    const auto tilt_refused=[]{
        RecalibrationComputation c;
        c.measure_grid=[](const render::BgrImage&,std::string_view alias,const render::CameraProjection&){return ReadingOf(alias=="CAM-A"?0:1);};
        c.propose_from_mat=[](const rc::Inputs&,const std::array<rc::MatGridReading,2>& readings,const std::array<std::string,2>&,std::int64_t){
            rc::Proposal p;
            p.refusals={rc::Refusal::mat_refused};
            p.refusal_reason[rc::Refusal::mat_refused]="mat-tilt-exceeded";
            p.display.has_mat=true;
            p.display.mat_lines.lines=rc::mat::kRecalibrationStopLines;
            for(std::size_t slot=0;slot<2;++slot){
                p.display.mat_lines.tilt_deg[slot]=readings[slot].tilt_deg;
                p.display.mat_lines.tilt_state[slot]=readings[slot].tilt_deg>2.0?rc::MatLineShown::exceeded:rc::MatLineShown::inside;
            }
            return p;
        };
        return c;
    };
    {
        const auto today=RunRefusedMatJob("tilt-today",std::nullopt,tilt_refused());
        CHECK(AnyLineHas(today.screen_lines,"右のカメラは 2.5°") && !AnyLineHas(today.screen_lines,"左のカメラは") && NoAlias(today.screen_lines));
        CHECK(RecalibrationDisplayLines(today,rig_layout_text::RigWordForm::with_alias_when_moved).lines==today.screen_lines);

        const auto moved=RunRefusedMatJob("tilt-swapped",swapped,tilt_refused());
        CHECK(AnyLineHas(moved.screen_lines,"左のカメラは 2.5°") && !AnyLineHas(moved.screen_lines,"右のカメラは") && NoAlias(moved.screen_lines));
        const auto shown=RecalibrationDisplayLines(moved,rig_layout_text::RigWordForm::with_alias_when_moved);
        CHECK(AnyLineHas(shown.lines,"左のカメラ（CAM-B）は 2.5°") && !AnyLineHas(shown.lines,"CAM-A"));
        // Only the words of the side change: the verdict line and the remedy are the job's own.
        CHECK(!shown.lines.empty() && shown.lines.front()==moved.screen_lines.front());
    }
}

// ---- The provisional condition made again from the pair with the drawing (#468) --------------------------------------------------------------
// With both bodies turned a quarter on the portrait rig the carried cameras leave a gap, so the maker refuses. With a mat pair the job then reads the
// pair with the drawing and asks the computation's `provisional_from_drawing` (replaced here by an answer of the test) before anything is made.
struct DrawingSeen {
    int calls=0;
    std::array<int,2> grey{-1,-1};                    // the pictures the job gave, left one first
    std::optional<m2e::RigPlacement> layout;
};
struct DrawingRun {
    RecalibrationJobOutcome outcome;
    DrawingSeen seen;
    fs::path staging;
    bool settings_untouched=false;
};
m2e::ProvisionalFromDrawing MakerRefusal(m2e::ProvisionalRefusal refusal,const std::string& detail,bool wide_ran,bool wide_determined,const std::string& wide_reason){
    m2e::ProvisionalFromDrawing from;
    from.outcome.refusal=refusal;from.outcome.detail=detail;
    from.wide_ran=wide_ran;from.wide_determined=wide_determined;from.wide_reason=wide_reason;from.wide_tiles=wide_ran?3u:0u;
    return from;
}
// `drawing_present` false names two files that do not exist. `answer` is what the replaced computation returns; it may ask the job to stop.
DrawingRun RunDrawingJob(const std::string& tag,const m2e::RigPlacement& layout,bool drawing_present,
    const std::function<m2e::ProvisionalFromDrawing(std::stop_source&)>& answer){
    DrawingRun run;
    const auto settings=MakeSettingsOfRig("settings-"+tag,PortraitRigText(),PortraitRaster());
    const auto mat=ps::WriteFrames(NewFolder("mat-"+tag),ps::Flat(kMatGrey[0]),ps::Flat(kMatGrey[1]));
    std::filesystem::path pair_a=root/("missing-a-"+tag+".jpg"),pair_b=root/("missing-b-"+tag+".jpg");
    if(drawing_present){
        const auto pair=ps::WriteFrames(NewFolder("pair-"+tag),ps::Flat(kPairGrey[0]),ps::Flat(kPairGrey[1]));
        pair_a=pair.a;pair_b=pair.b;
    }
    std::stop_source stop;
    RecalibrationJobRequest request;
    request.original_a=pair_a;request.original_b=pair_b;request.pair_id="pair-0042";request.measured_at_utc=kMeasuredAt;
    RecalibrationMatPair mat_pair;
    mat_pair.original_a=mat.a;mat_pair.original_b=mat.b;mat_pair.pair_id="pair-0007";mat_pair.measured_at_utc="2000-01-01T00:00:05Z";
    request.mat_pair=mat_pair;
    request.rig_layout=layout;
    request.settings_folder=settings;request.staging_folder=root/("staging-"+tag);
    request.hash=kHash;request.live_view_stopped=true;request.thread_count=1;request.now=kNow;
    request.stop=stop.get_token();
    Seen unused;
    request.computation=StandIn(unused);
    request.computation.provisional_from_drawing=[&](const m2e::LoadedFixedCompositeConditionV3&,std::string_view,const m2e::RigPlacement& placement,
        const render::BgrImage& left,const render::BgrImage& right,rc::RasterPlacement,rc::SeamPlacement,const m2e::FixedCompositeSha256&){
        ++run.seen.calls;
        run.seen.layout=placement;
        run.seen.grey={left.bgr.empty()?-1:static_cast<int>(left.bgr[0]),right.bgr.empty()?-1:static_cast<int>(right.bgr[0])};
        return answer(stop);
    };
    run.staging=request.staging_folder;
    const auto before=Snapshot(settings);
    run.outcome=RunRecalibrationJob(request);
    run.settings_untouched=Snapshot(settings)==before;
    CHECK(unused.from_drawing==0 && unused.proposed==0 && unused.grid_aliases.empty());
    return run;
}
bool OnlyFinding(const RecalibrationJobOutcome& o,const std::string& code,const std::string& reason){
    return o.findings.size()==1 && o.findings[0].code==code && o.findings[0].reason==reason && o.findings[0].klass==FindingClass::no_candidate;
}

void DrawingStart(){
    std::cout<<"the provisional condition made again from the drawing\n";
    using rig_turn_cases_detail::A;
    using rig_turn_cases_detail::B;
    using rig_turn_cases_detail::Placed;
    const auto layout=Placed(A,1,B,1);
    // The search found no overlap: the finding is the calculation's own `no-overlap` with the search's reason, and no folder is made.
    {
        const auto run=RunDrawingJob("drawing-tied",layout,true,[](std::stop_source&){
            return MakerRefusal(m2e::ProvisionalRefusal::uncovered,"wide-tied-starts",true,false,"tied-starts");});
        const auto& o=run.outcome;
        CHECK(run.seen.calls==1 && run.settings_untouched && !o.candidate && !o.provisional_from_drawing && o.provisional_sha256.empty());
        CHECK(OnlyFinding(o,"no-overlap","tied-starts"));
        CHECK(!fs::exists(run.staging));
        CHECK(AnyLineHas(o.log_lines,"recalibration_provisional_refused reason=uncovered"));
        CHECK(AnyLineHas(o.log_lines,"recalibration_provisional_from_drawing_refused reason=uncovered detail=wide-tied-starts wide_tiles=3"));
        CHECK(!AnyLineHas(o.log_lines,"recalibration_provisional_from_drawing=1") && !AnyLineHas(o.log_lines,"recalibration_provisional_start"));
        // The two pictures are the originals of the two cameras in slots (A on the left: CAM-A's grey first).
        CHECK(run.seen.layout==std::optional<m2e::RigPlacement>(layout) && Near(run.seen.grey[0],kPairGrey[0]) && Near(run.seen.grey[1],kPairGrey[1]));
    }
    // The search fixed a position but the raster could not be made: the placement is unusable, said with the maker's own code.
    {
        const auto run=RunDrawingJob("drawing-edge",layout,true,[](std::stop_source&){
            return MakerRefusal(m2e::ProvisionalRefusal::uncovered,"left-edge-unseen",true,true,"");});
        CHECK(run.seen.calls==1 && run.settings_untouched && !run.outcome.candidate && OnlyFinding(run.outcome,"placement-unusable","uncovered"));
        CHECK(!fs::exists(run.staging) && AnyLineHas(run.outcome.log_lines,"recalibration_provisional_from_drawing_refused reason=uncovered detail=left-edge-unseen"));
    }
    // The search did not run (an input it refuses): the same finding with the other code.
    {
        const auto run=RunDrawingJob("drawing-invalid",layout,true,[](std::stop_source&){
            return MakerRefusal(m2e::ProvisionalRefusal::invalid,"wide-input",false,false,"");});
        CHECK(run.seen.calls==1 && OnlyFinding(run.outcome,"placement-unusable","invalid") && !fs::exists(run.staging));
        CHECK(AnyLineHas(run.outcome.log_lines,"recalibration_provisional_from_drawing_refused reason=invalid detail=wide-input wide_tiles=0"));
    }
    // No drawing pair on disk: the job says so before anything else is made, and the computation is not asked.
    {
        const auto run=RunDrawingJob("drawing-missing",layout,false,[](std::stop_source&){
            Check(false,"nothing is made again from a drawing that was not read",__LINE__);
            return m2e::ProvisionalFromDrawing{};});
        CHECK(run.seen.calls==0 && run.settings_untouched && OnlyFinding(run.outcome,"decode-failed","") && !fs::exists(run.staging));
        CHECK(AnyLineHas(run.outcome.log_lines,"recalibration_provisional_refused reason=uncovered") && !AnyLineHas(run.outcome.log_lines,"recalibration_provisional_from_drawing"));
    }
    // B on the left: the first picture the computation gets is CAM-B's original (the left camera, the reference), the second CAM-A's.
    {
        const auto swapped=Placed(B,1,A,1);
        const auto run=RunDrawingJob("drawing-b-left",swapped,true,[](std::stop_source&){
            return MakerRefusal(m2e::ProvisionalRefusal::uncovered,"wide-tied-starts",true,false,"tied-starts");});
        CHECK(run.seen.calls==1 && run.seen.layout==std::optional<m2e::RigPlacement>(swapped));
        CHECK(Near(run.seen.grey[0],kPairGrey[1]) && Near(run.seen.grey[1],kPairGrey[0]));
        CHECK(OnlyFinding(run.outcome,"no-overlap","tied-starts"));
    }
    // A stop asked for while the computation runs: the findings are gone and the outcome says `stopped`, and nothing is made.
    {
        const auto run=RunDrawingJob("drawing-stop",layout,true,[](std::stop_source& stop){
            stop.request_stop();
            return MakerRefusal(m2e::ProvisionalRefusal::uncovered,"wide-tied-starts",true,false,"tied-starts");});
        CHECK(run.seen.calls==1 && OnlyFinding(run.outcome,"stopped","") && !run.outcome.candidate && !fs::exists(run.staging));
        CHECK(!AnyLineHas(run.outcome.log_lines,"recalibration_provisional_from_drawing_refused"));
    }
}

void Guard(const char* name,const std::function<void()>& section){
    try{section();}
    catch(const std::exception& error){++checks;++failures;std::cerr<<"FAILED: "<<name<<" threw: "<<error.what()<<'\n';}
}
}

int main(int argc,char** argv){
    try{
        if(argc<2)throw std::invalid_argument("usage: rig_layout_job_tests <rig-profile-v2 fixture folder>");
        ps::detail::Hr(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
        fixture=ReadAll(fs::path(argv[1])/"calibrated-draft.json");
        if(fixture.empty())throw std::invalid_argument("the fixture is missing");
        root=TempParent()/("rig-layout-job-test-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
        fs::create_directories(root);
        // The same job, today's placement and the swapped one: the same logic, each value under the alias of its own body.
        Guard("A on the left",[&]{ThroughTheMatPath("a-left",std::nullopt);});
        Guard("B on the left",[&]{ThroughTheMatPath("b-left",PlacedBoth(m2e::RigBody::cam_b,0));});
        Guard("one pair after a turn",[&]{OnePairAfterATurn();});
        Guard("mat path, turns that differ",[&]{MatPathTurnsDiffer();});
        Guard("the words of a side in a refused calibration",[&]{SideWordsOfARefusal();});
        Guard("the provisional condition made again from the drawing",[&]{DrawingStart();});
        std::cout<<"checks="<<checks<<" failures="<<failures<<"\n";
        std::error_code ignored;fs::remove_all(root,ignored);
        return failures?1:0;
    }catch(const std::exception& error){
        std::cerr<<"exception: "<<error.what()<<"\n";
        return 2;
    }
}
