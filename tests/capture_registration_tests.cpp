// Contracts of the capture registration (#417 J8, docs/design/fixed-composite-registration.md 11.17, 11.18, 11.22, 11.25 and
// docs/design/fixed-composite-registration-formats.md 4): the report v8's record, its writer and strict reader, the derived
// warnings and assessment, and the geometry hash. Camera and file free.
#include "a0/m2/experimental/capture_registration.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v2.hpp"
#include "a0/m2/experimental/fixed_composite_maps.hpp"
#include "a0/m2/experimental/seam_blend.hpp"
#include "registration_fixtures.hpp"
#include "parallax_scene.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iostream>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace ex=a0::m2::experimental;
namespace cr=a0::m2::experimental::content_registration;
namespace pc=a0::m2::experimental::parallax_correction;
namespace rg=a0::m2::experimental::registration_gate;
namespace fx=a0::tests::registration_fixtures;
namespace fsm=a0::m2::experimental::fast_seam_measurer;

namespace {
int failures=0,checks=0;
void Check(bool ok,const char* what,int line){++checks;if(!ok){++failures;std::cerr<<"FAIL line "<<line<<": "<<what<<'\n';}}
#define CHECK(x) Check((x),#x,__LINE__)
template<class F>bool Throws(F f){try{f();}catch(const std::exception&){return true;}return false;}
// A function that keeps its own stack frame (never inlined into its caller). The report v11's checks call the helpers below many times from one
// function, and a frame that holds the locals of each call inlined is larger than the stack.
#ifdef _MSC_VER
#define A0_TEST_OWN_FRAME __declspec(noinline)
#else
#define A0_TEST_OWN_FRAME __attribute__((noinline))
#endif

const ex::FixedCompositeSha256 kHash=[](const std::vector<unsigned char>& bytes){return ex::FixedCompositeBytesSha256(bytes);};

ex::RegistrationLines Lines(bool apply_beyond=true){
    ex::RegistrationLines l;
    l.envelope={10,2,1,5};l.surface_envelope=ex::SurfaceEnvelope{40,8};l.apply_beyond_envelope=apply_beyond;l.max_lift_mm=1.0;
    l.seam_limit_px=1;l.seam_guard_band_px=0.25;
    return l;
}
pc::ParallaxDesign Design(){return pc::kParallaxDesignDraft;}
// A gate that ran and passed, with the quantities a writer records.
rg::RegistrationGateResult PassedGate(){
    rg::RegistrationGateResult g;g.state=rg::GateState::pass;g.cause=rg::GateCause::none;g.remedy="none";
    g.rows.dx_measured_share=1;g.rows.rows_with_content=20;g.rows.rows_dx_measured=20;g.rows.rows_measured=20;g.rows.rows_blank=4;g.rows.blank={{36,99}};
    g.placement=rg::PlacementBasis::anchors;
    g.maxima.two_directional_px=0.4;g.maxima.one_directional_px=0.3;g.maxima.one_directional_normal=a0::m2::render::Point{0,1};
    g.maxima.one_directional_component=rg::OneDirectionalComponent::across_baseline;
    g.after.maximum_px=0.4;g.after.maxima.two_directional_px=0.4;g.after.maxima.one_directional_px=0.3;g.before=g.after;
    g.anchor_columns=std::pair<std::uint32_t,std::uint32_t>{300,700};
    g.design.minimum_baseline_component=0.5;g.design.lift_ratio=3;g.design.lift_share=0.9;g.design.wide_search_radius_px=40;g.design.wide_search_half_width_px=64;
    g.design.wide_search_block_rows=96;g.design.wide_search_minimum_correlation=0.5;g.design.wide_search_secondary_ratio=0.8;g.design.wide_search_consistency_px=1.5;
    g.design.wide_search_minimum_blocks=2;g.design.wide_search_trigger_share=0.5;g.design.maximum_unmeasured_content_share=0.25;
    return g;
}
const char* kSeamGateText="{\"schema\":\"a0.seam-gate.v1\",\"state\":\"pass\",\"findings\":[]}";

ex::TimeBudgetRecord AllStages(){
    ex::TimeBudgetRecord t;
    for(const auto& e:ex::kReviewStageTexts)t.planned.push_back(e.first);
    t.cost_model.stage_ms={100,200,300,400,500,600,700};t.cost_model.tail_reserve_ms=800;
    return t;
}

// A consistent record of the given level. The estimate is verified with a small pose; layer 2 has three rows.
A0_TEST_OWN_FRAME ex::SavedFixedCompositeRegistration Record(ex::GeometryLevel level,bool rotated=false){
    ex::SavedFixedCompositeRegistration r;
    r.condition_sha256=fx::Hex64('7');r.condition_sequence=3;r.profile_file="wpd-fixed-composite-profile-0123456789abcdef.json";
    r.profile_file_sha256=fx::Hex64('a');r.profile_fingerprint_sha256=fx::Hex64('b');
    r.raster=a0::m2::render::OutputRaster{a0::m2::render::DocumentRegionUm{0,0,254000,127000},100,1000,500};
    r.seam_column=500;r.seam_origin=rotated?"operator":"band-center-provisional";
    r.layout.seam_column=500;r.layout.mixing_width_px=8;r.layout.omega_margin_px=8;r.layout.guard_px=16;r.layout.band_half_width_px=256;
    r.base_pose={0.05,0,0,0.5,0,0};
    r.limits=Lines();
    auto& c=r.registration;
    c.registration.state=cr::RegistrationState::verified;c.registration.has_estimate=true;
    c.registration.pose={0.1,-0.1,0.05,1.0,-0.5,0.2};c.registration.pose_sigma={0.01,0.01,0.01,0.1,0.1,0.05};
    for(int i=0;i<36;++i)c.registration.covariance[i]=i%7==0?1e-4:0;
    c.registration.display={1.1180339887498949,1,-0.5,0.05,0.14142135623730953,0.1,-0.1,0.2,0.75};
    c.registration.diagnostics.outer_iterations=2;c.registration.diagnostics.points=120;c.registration.diagnostics.inliers=110;
    c.registration.diagnostics.unique_blocks=8;c.registration.diagnostics.consistent_blocks=8;
    c.surface.state=ex::SurfaceState::estimated;c.surface.plane={2,0.01,-0.005};c.surface.tilt_deg=0.64;
    c.surface.covariance={0.01,0,0,0,1e-6,0,0,0,1e-6};c.surface.baseline_equivalent_mm=3;c.surface.scale={1.001,1.0005,1.002};
    c.parallax.state=pc::ParallaxState::applied;c.parallax.baseline={1,0};c.parallax.k_px_per_mm=2.5;c.parallax.design=Design();
    c.parallax.rows={{100,0.25,0.1,40,true},{164,0.5,0.1,40,true},{228,0,0,0,true}};
    c.parallax.rows[0].state=c.parallax.rows[1].state=pc::ParallaxRowState::measured;c.parallax.rows[2].reason="too-few-points";
    for(auto& row:c.parallax.rows){row.lift_mm=-row.q/2.5;row.points=row.state==pc::ParallaxRowState::measured?30:0;}
    c.parallax.summary={0.5,0.2,164,0.001963,460,940,300};c.parallax.summary.rows_measured=2;c.parallax.summary.rows_filled=1;
    c.parallax.seam_column=500;c.parallax.first_row=100;c.parallax.row_step=64;
    c.parallax.lift.limit_mm=1;c.parallax.lift.maximum_mm=0.2;c.parallax.lift.at_row=164;
    c.gate=PassedGate();
    c.time_budget=AllStages();
    c.level.level=level;
    switch(level){
    case ex::GeometryLevel::g1:
        c.level.mapping={c.registration.pose,c.surface.plane,ex::ParallaxProfileOf(c.parallax,r.seam_column)};break;
    case ex::GeometryLevel::g2:
    case ex::GeometryLevel::photo_corrected:   // the position and the plane are set by the caller (the report v11 tests)
        c.level.mapping={c.registration.pose,c.surface.plane,std::nullopt};break;
    case ex::GeometryLevel::g3:{
        c.registration.state=cr::RegistrationState::undetermined;c.registration.reasons={"brown-lowe"};
        c.coarse_shift=ex::UniformShift{1.5,0.25,-0.25};
        auto pose=r.base_pose;pose.tx_mm+=0.25;pose.ty_mm+=-0.25;
        c.level.mapping={pose,ex::SurfacePlane{1.5,0,0},std::nullopt};break;}
    case ex::GeometryLevel::confirmed:   // the position is set by the caller (WithPosition)
        c.level.mapping={c.registration.pose,c.surface.plane,std::nullopt};break;
    case ex::GeometryLevel::g4:
        c.registration.state=cr::RegistrationState::undetermined;c.registration.has_estimate=false;c.registration.reasons={"coarse-no-unique-blocks"};
        c.surface=ex::SurfaceEstimate{};c.surface.state=ex::SurfaceState::not_estimated;
        c.parallax=pc::ParallaxResult{};c.parallax.state=pc::ParallaxState::not_applied;c.parallax.reasons={"not-implemented"};
        c.level.mapping={r.base_pose,{},std::nullopt};break;
    }
    r.seam_gate_json=kSeamGateText;
    ex::DeriveSavedFixedCompositeRegistration(r,kHash);
    return r;
}
A0_TEST_OWN_FRAME std::string ReportText(const ex::SavedFixedCompositeRegistration& r){
    return "{\"schema\":\"a0.uncalibrated-still-review.v8\",\"fixedCompositeRegistration\":"+ex::FixedCompositeRegistrationJson(r)+
        ",\"warnings\":"+ex::RegistrationWarningsJson(r.warnings)+",\"assessment\":"+ex::RegistrationAssessmentJson(r.assessment)+"}";
}
// The report v10 text of a record: what a capture writes (its G1 and G2 mappings apply the plane turned about the seam line, which v8 and v9 do not read).
A0_TEST_OWN_FRAME std::string ReportTextV10(const ex::SavedFixedCompositeRegistration& r){
    return "{\"schema\":\"a0.uncalibrated-still-review.v10\",\"fixedCompositeRegistration\":"+ex::FixedCompositeRegistrationJson(r,ex::RegistrationReportFormat::v10)+
        ",\"warnings\":"+ex::RegistrationWarningsJson(r.warnings)+",\"assessment\":"+ex::RegistrationAssessmentJson(r.assessment)+"}";
}
// The report v13 text of a record: what a capture writes now (v12's members and three numbers that are record only, #456).
A0_TEST_OWN_FRAME std::string ReportTextV13(const ex::SavedFixedCompositeRegistration& r){
    return "{\"schema\":\"a0.uncalibrated-still-review.v13\",\"fixedCompositeRegistration\":"+ex::FixedCompositeRegistrationJson(r,ex::RegistrationReportFormat::v13)+
        ",\"warnings\":"+ex::RegistrationWarningsJson(r.warnings)+",\"assessment\":"+ex::RegistrationAssessmentJson(r.assessment)+"}";
}
bool Reads(const std::string& text){try{(void)ex::ReadFixedCompositeRegistrationReport(text,kHash);}catch(const std::invalid_argument&){return false;}return true;}
bool HasCode(const std::vector<ex::RegistrationWarning>& v,ex::WarningCode code){for(const auto& w:v)if(w.code==code)return true;return false;}

void RoundTrip(){
    std::cout<<"round trip of every level\n";
    for(const auto level:{ex::GeometryLevel::g1,ex::GeometryLevel::g2,ex::GeometryLevel::g3,ex::GeometryLevel::g4}){
        const auto r=Record(level);
        const auto text=ReportText(r);
        CHECK(Reads(text));
        const auto back=ex::ReadFixedCompositeRegistrationReport(text,kHash);
        CHECK(ReportText(back)==text);
        CHECK(back.registration.level.level==level);
        CHECK(back.registration.geometry_hash==r.registration.geometry_hash && back.registration.gate.geometry_hash==r.registration.geometry_hash);
    }
    // #470: a range that begins before the origin of the document plane (it reaches beyond the sheet) is written and read back as it is.
    {
        auto r=Record(ex::GeometryLevel::g1);
        const auto inside_hash=r.registration.geometry_hash;
        r.raster=a0::m2::render::OutputRaster{a0::m2::render::DocumentRegionUm{-100000,-50000,154000,77000},100,1000,500};
        ex::DeriveSavedFixedCompositeRegistration(r,kHash);
        const auto text=ReportText(r);
        const std::string region="\"regionUm\":{\"left\":-100000,\"top\":-50000,\"right\":154000,\"bottom\":77000}";
        const auto at=text.find(region);
        CHECK(at!=std::string::npos && r.registration.geometry_hash!=inside_hash);
        CHECK(Reads(text));
        if(at!=std::string::npos && Reads(text)){
            const auto back=ex::ReadFixedCompositeRegistrationReport(text,kHash);
            CHECK(ReportText(back)==text && back.raster.region_um.left==-100000 && back.raster.region_um.top==-50000);
            // An edge further out than the record holds is refused.
            auto far=text;far.replace(at,region.size(),"\"regionUm\":{\"left\":-1000000001,\"top\":-50000,\"right\":-999746001,\"bottom\":77000}");
            CHECK(!Reads(far));
        }
    }
    // G1 applies layer 2; G2 does not, and says so.
    const auto g1=Record(ex::GeometryLevel::g1),g2=Record(ex::GeometryLevel::g2);
    CHECK(g1.registration.level.applied.parallax && !g2.registration.level.applied.parallax);
    CHECK(!HasCode(g1.warnings,ex::WarningCode::geometry_level) && HasCode(g2.warnings,ex::WarningCode::geometry_level));
    CHECK(g1.assessment.state==ex::AssessmentState::within_criteria && g1.warnings.empty());
    CHECK(g2.assessment.state==ex::AssessmentState::within_criteria);
    CHECK(g1.registration.geometry_hash!=g2.registration.geometry_hash);
}

void Tamper(){
    std::cout<<"a changed report is refused\n";
    const auto r=Record(ex::GeometryLevel::g1);
    const auto text=ReportText(r);
    CHECK(Reads(text));
    const auto changed=[&](const std::string& from,const std::string& to){
        const auto at=text.find(from);
        if(at==std::string::npos || text.find(from,at+1)!=std::string::npos){Check(false,("token not unique: "+from).c_str(),__LINE__);return text;}
        auto t=text;t.replace(at,from.size(),to);return t;
    };
    const auto rejected=[&](const std::string& from,const std::string& to,int line){
        const bool ok=!Reads(changed(from,to));
        if(!ok)std::cerr<<"  accepted a changed report: "<<from<<" -> "<<to<<'\n';
        Check(ok,"a changed report is refused",line);
    };
#define REJECTED(a,b) rejected(a,b,__LINE__)
    REJECTED("\"condition\":{\"sha256\":\""+fx::Hex64('7'),"\"condition\":{\"sha256\":\""+fx::Hex64('8'));   // geometry hash
    REJECTED("\"mapping\":{\"pose\":{\"rxDeg\":0.10000000000000001","\"mapping\":{\"pose\":{\"rxDeg\":0.10000000000000002");   // mapping and hash
    REJECTED("\"qPx\":[0.25,0.5,0]","\"qPx\":[0.25,0.5,0.125]");                       // layer 2 samples
    REJECTED("\"aPx\":48","\"aPx\":49");
    REJECTED("\"weightFlatPx\":48","\"weightFlatPx\":49");                           // the profile is layer 2's rows with its design
    REJECTED("\"level\":\"G1\"","\"level\":\"G2\"");
    REJECTED("\"beyondEnvelopeApplied\":false","\"beyondEnvelopeApplied\":true");
    REJECTED("\"applied\":{\"pose\":true","\"applied\":{\"pose\":false");
    REJECTED("\"state\":\"pass\",\"findings\":[],\"gateFindings\"","\"state\":\"undetermined\",\"findings\":[],\"gateFindings\"");
    REJECTED("\"assessment\":{\"state\":\"within-criteria\"","\"assessment\":{\"state\":\"not-judged\"");
    REJECTED("\"warnings\":[]","\"warnings\":[{\"code\":\"geometry-level\",\"class\":\"notice\",\"component\":\"geometry-level\",\"value\":0,\"limit\":null,\"unit\":\"rows\",\"rowsPx\":null,\"rowsMm\":null,\"interpretations\":[],\"remedy\":\"none\",\"remedyAmountMm\":null,\"applied\":false,\"source\":\"condition\"}]");
    REJECTED("\"geometryHash\":\""+r.registration.geometry_hash+"\"}","\"geometryHash\":\""+std::string(64,'0')+"\"}");
    REJECTED("\"geometryHash\":\""+r.registration.geometry_hash+"\",\"seamGate\"","\"geometryHash\":\""+std::string(64,'0')+"\",\"seamGate\"");
    REJECTED("\"valueFromBase\":0.20000000000000001,","\"valueFromBase\":0.25,");                     // components are derived from p-hat - p_b
    REJECTED("\"exceeded\":{\"height\":false","\"exceeded\":{\"height\":true");
    REJECTED("\"layout\":{","\"layout\":{\"extra\":0,");
    REJECTED("\"folds\":[],","");
    REJECTED("\"guardPx\":16","\"guardPx\":16.0");                                    // not the writer's text for the value
    REJECTED("\"maxLiftMm\":1,","\"maxLiftMm\":null,");                               // a parallax state against the condition
    REJECTED("\"plannedStages\":[\"wide-search-diagnostic\",","\"plannedStages\":[");
    REJECTED("\"seamGate\":{\"findings\":[],\"schema\":\"a0.seam-gate.v1\",\"state\":\"pass\"}","\"seamGate\":{\"findings\":[],\"schema\":\"a0.seam-gate.v1\",\"state\":\"fail\"}");
    REJECTED("\"remedy\":\"none\",\"lift\"","\"remedy\":\"retake\",\"lift\"");
    REJECTED("\"qualityAccepted\":false","\"qualityAccepted\":true");
    // The split (no split here: every row a verify row with a hole; the gate has no correct rows).
    REJECTED("\"mode\":\"hole\"","\"mode\":\"split\"");
    REJECTED("\"reason\":\"too-few-points\",\"role\":\"verify\"","\"reason\":\"too-few-points\",\"role\":\"correct\"");
    REJECTED("\"rowsWithHole\":3","\"rowsWithHole\":2");
    REJECTED("\"rowsCorrected\":0","\"rowsCorrected\":1");
    REJECTED("\"corrected\":null,\"anchors\"","\"corrected\":{\"maximumPx\":0.5,\"twoDirectionalPx\":0.5,\"oneDirectionalPx\":null,\"beforeMaximumPx\":0.5,"
        "\"rowsWithContent\":0,\"rowsMeasured\":0,\"independent\":false},\"anchors\"");
#undef REJECTED
    // A G1 record of the split: the roles follow from the period and the phase, the gate keeps the correct rows' reference.
    {
        auto s=Record(ex::GeometryLevel::g1);
        auto& p=s.registration.parallax;p.verify_period_rows=2;p.verify_phase=1;p.summary.points_excluded=12;
        for(auto& row:p.rows)row.hole=false;
        auto& gate=s.registration.gate;
        gate.rows.rows_corrected=2;gate.rows.corrected={{100,131},{228,259}};
        rg::GateCorrectedReference k;k.after.maximum_px=0.5;k.after.maxima.two_directional_px=0.5;k.before.maximum_px=0.75;k.rows_with_content=2;k.rows_measured=2;
        gate.corrected=k;
        ex::DeriveSavedFixedCompositeRegistration(s,kHash);
        CHECK(p.rows[0].role==pc::ParallaxRowRole::correct && p.rows[1].role==pc::ParallaxRowRole::verify && p.summary.rows_verify==1 && p.summary.rows_correct==2);
        const auto split=ReportText(s);
        CHECK(Reads(split) && ReportText(ex::ReadFixedCompositeRegistrationReport(split,kHash))==split);
        const auto swap=[&](const std::string& from,const std::string& to){auto t=split;const auto at=t.find(from);if(at!=std::string::npos)t.replace(at,from.size(),to);return t;};
        CHECK(!Reads(swap("\"independent\":false","\"independent\":true")));
        CHECK(!Reads(swap("\"verifyPhase\":1","\"verifyPhase\":0")));
        CHECK(!Reads(swap("\"verifyPhase\":1","\"verifyPhase\":2")));
        auto none=s;none.registration.gate.corrected.reset();none.registration.gate.rows.rows_corrected=0;none.registration.gate.rows.corrected.clear();
        CHECK(!Reads(ReportText(none)));   // a G1 gate on split rows keeps the correct rows' reference
    }
    // The members in another order are the same values: accepted (the reader does not depend on the order).
    const auto moved=changed("\"surface\":{\"state\":\"estimated\",","\"surface\":{\"applied\":true,\"state\":\"estimated\",");
    CHECK(!Reads(moved));   // duplicated member: the JSON reader refuses it
}

void Derivations(){
    std::cout<<"warnings and the assessment\n";
    const auto base=Record(ex::GeometryLevel::g2);
    // A pose component exactly at its range is inside; just above is a warning that applies (apply_beyond true).
    {
        auto r=base;r.registration.registration.pose.tz_percent=r.base_pose.tz_percent+5;r.registration.level.mapping.pose=r.registration.registration.pose;
        ex::DeriveSavedFixedCompositeRegistration(r,kHash);
        CHECK(!HasCode(r.warnings,ex::WarningCode::camera_height));
        r.registration.registration.pose.tz_percent=r.base_pose.tz_percent+5.001;r.registration.level.mapping.pose=r.registration.registration.pose;
        ex::DeriveSavedFixedCompositeRegistration(r,kHash);
        CHECK(HasCode(r.warnings,ex::WarningCode::camera_height) && r.registration.level.beyond_envelope_applied);
        CHECK(r.assessment.state==ex::AssessmentState::outside_criteria);
        CHECK(Reads(ReportText(r)));
    }
    // The gate did not run: unverified, never within the criteria.
    {
        auto r=Record(ex::GeometryLevel::g4);
        r.registration.gate=rg::RegistrationGateResult{};r.seam_gate_json.reset();
        r.registration.time_budget.planned.pop_back();r.registration.time_budget.skipped={{ex::ReviewStage::gate,"time-budget"}};
        ex::DeriveSavedFixedCompositeRegistration(r,kHash);
        CHECK(HasCode(r.warnings,ex::WarningCode::gate_not_run) && HasCode(r.warnings,ex::WarningCode::geometry_level));
        CHECK(!HasCode(r.warnings,ex::WarningCode::time_budget));
        CHECK(r.assessment.state==ex::AssessmentState::not_judged);
        CHECK(Reads(ReportText(r)));
    }
    // Over the line: the maximum plus U above L is exceeded; equal is not.
    {
        auto r=base;r.registration.gate.state=rg::GateState::fail;r.registration.gate.cause=rg::GateCause::lift;r.registration.gate.remedy="shift-drawing-horizontal";
        r.registration.gate.after.maximum_px=0.75;r.seam_gate_json="{\"schema\":\"a0.seam-gate.v1\",\"state\":\"fail\"}";
        ex::DeriveSavedFixedCompositeRegistration(r,kHash);
        CHECK(!HasCode(r.warnings,ex::WarningCode::seam_displacement) && HasCode(r.warnings,ex::WarningCode::gate_configuration));
        r.registration.gate.after.maximum_px=0.8;ex::DeriveSavedFixedCompositeRegistration(r,kHash);
        CHECK(HasCode(r.warnings,ex::WarningCode::seam_displacement));
        for(const auto& w:r.warnings)if(w.code==ex::WarningCode::seam_displacement)CHECK(w.remedy==ex::Remedy::shift_drawing_horizontal && w.value==0.8+0.25 && w.limit==1.0);
        CHECK(r.assessment.state==ex::AssessmentState::outside_criteria);
        CHECK(Reads(ReportText(r)));
    }
    // The line of that warning is the one expression of the seam gate's line (SeamLineExceeded). Over a grid of lines and maxima, at the
    // edge of each line and one step either side, the warning is given exactly when the maximum plus the guard band is above the limit, as
    // the expression was written out where it stood before it was shared. The value of the warning is that sum, and its limit the limit.
    {
        long long seen=0,given=0;
        for(const double limit:{0.5,1.0,3.25})
            for(const double guard:{0.0,0.25,0.5}){
                const double edge=limit-guard;
                std::vector<double> maxima{edge,std::nextafter(edge,2.0*limit),std::nextafter(edge,0.0),edge+1e-9,edge-1e-9,limit,0.0,
                    std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()};
                for(int i=1;i<=40;++i)maxima.push_back(0.125*i);
                for(const double maximum:maxima){
                    auto r=base;r.registration.gate.state=rg::GateState::fail;r.registration.gate.cause=rg::GateCause::lift;
                    r.registration.gate.remedy="shift-drawing-horizontal";
                    r.limits.seam_limit_px=limit;r.limits.seam_guard_band_px=guard;
                    r.registration.gate.after.maximum_px=maximum;r.seam_gate_json="{\"schema\":\"a0.seam-gate.v1\",\"state\":\"fail\"}";
                    ex::DeriveSavedFixedCompositeRegistration(r,kHash);
                    const bool expected=maximum+guard>limit;
                    const bool warned=HasCode(r.warnings,ex::WarningCode::seam_displacement);
                    ++seen;if(warned)++given;
                    if(warned!=expected)CHECK(warned==expected);
                    for(const auto& w:r.warnings)if(w.code==ex::WarningCode::seam_displacement)CHECK(w.value==maximum+guard && w.limit==limit);
                }
            }
        CHECK(seen>0 && given>0 && given<seen);
    }
    // The gate's own findings become the warnings of 11.17.2.
    {
        auto r=base;auto& g=r.registration.gate;g.state=rg::GateState::undetermined;
        g.gate_findings={{"dx-unmeasured","review-visually"},{"placement-unverified","review-visually"}};g.placement=rg::PlacementBasis::none;
        g.rows.rows_dx_measured=0;g.rows.unmeasured={{64,95},{320,351}};g.rows.dx_measured_share=0;
        ex::DeriveSavedFixedCompositeRegistration(r,kHash);
        CHECK(HasCode(r.warnings,ex::WarningCode::seam_dx_unmeasured) && HasCode(r.warnings,ex::WarningCode::placement_unverified));
        CHECK(!HasCode(r.warnings,ex::WarningCode::gate_configuration));
        for(const auto& w:r.warnings)if(w.code==ex::WarningCode::seam_dx_unmeasured)
            CHECK(w.warning_class==ex::WarningClass::unverified && w.value==20 && w.rows_px && w.rows_px->first==64 && w.rows_px->last==351 && w.rows_mm);
        CHECK(r.assessment.state==ex::AssessmentState::not_judged);
        CHECK(Reads(ReportText(r)));
    }
    // 11.30: what could not be measured, when the gate did not make it a reason, is information (a notice), and the gate's pass
    // stands: lines along the baseline on 3 measured rows, content unmeasured on 2 rows of 22, blank rows. The seam gate's own
    // reasons about it (here a failed seam gate) are kept as they are.
    {
        auto r=base;auto& g=r.registration.gate;
        g.rows.rows_with_content=22;g.rows.rows_measured=20;g.rows.rows_dx_measured=17;g.rows.rows_content_unmeasured=2;
        g.rows.dx_measured_share=17.0/22;g.rows.content_unmeasured_share=2.0/22;g.rows.unmeasured={{64,95},{320,351}};g.rows.content_unmeasured={{128,159},{192,223}};
        g.findings={{"unmeasurable-content","shift-paper-and-retake"},{"unpredicted-empty-block","use-calibrated-prediction"},{"global-placement-unverified","place-distinctive-content-and-retake"}};
        g.placement=rg::PlacementBasis::estimate;
        r.seam_gate_json="{\"schema\":\"a0.seam-gate.v1\",\"state\":\"fail\",\"findings\":[{\"reason\":\"unmeasurable-content\",\"remedy\":\"shift-paper-and-retake\"},"
            "{\"reason\":\"unpredicted-empty-block\",\"remedy\":\"use-calibrated-prediction\"},{\"reason\":\"global-placement-unverified\",\"remedy\":\"place-distinctive-content-and-retake\"}]}";
        ex::DeriveSavedFixedCompositeRegistration(r,kHash);
        bool dx=false,unmeasured=false;
        for(const auto& w:r.warnings){
            if(w.code==ex::WarningCode::seam_dx_unmeasured){dx=true;CHECK(w.warning_class==ex::WarningClass::notice && w.value==3 && w.remedy==ex::Remedy::none);}
            if(w.code==ex::WarningCode::seam_unmeasurable){unmeasured=true;CHECK(w.warning_class==ex::WarningClass::notice && w.value==2 && w.interpretations.empty() &&
                w.rows_px && w.rows_px->first==128 && w.rows_px->last==223);}
        }
        CHECK(dx && unmeasured && !HasCode(r.warnings,ex::WarningCode::placement_unverified) && !HasCode(r.warnings,ex::WarningCode::gate_configuration));
        CHECK(r.assessment.state==ex::AssessmentState::within_criteria);
        const auto text=ReportText(r);
        CHECK(Reads(text));
        // A pass over a failed seam gate is read only when the seam gate's reasons are the ones this part decides again.
        auto other=r;other.registration.gate.findings.push_back({"transition-outside-band","check-gate-band"});
        other.seam_gate_json="{\"schema\":\"a0.seam-gate.v1\",\"state\":\"fail\",\"findings\":[{\"reason\":\"unmeasurable-content\",\"remedy\":\"shift-paper-and-retake\"},"
            "{\"reason\":\"unpredicted-empty-block\",\"remedy\":\"use-calibrated-prediction\"},{\"reason\":\"global-placement-unverified\",\"remedy\":\"place-distinctive-content-and-retake\"},"
            "{\"reason\":\"transition-outside-band\",\"remedy\":\"check-gate-band\"}]}";
        ex::DeriveSavedFixedCompositeRegistration(other,kHash);   // the writer writes it; the reader refuses it
        CHECK(!Reads(ReportText(other)));
        auto bare=r;bare.seam_gate_json="{\"schema\":\"a0.seam-gate.v1\",\"state\":\"fail\"}";
        CHECK(!Reads(ReportText(bare)));
        // The rows' counts and shares are consistent, or the report is refused.
        const std::string token="\"rowsContentUnmeasured\":2";
        const auto at=text.find(token);
        CHECK(at!=std::string::npos && !Reads(std::string(text).replace(at,token.size(),"\"rowsContentUnmeasured\":3")));
    }
    // 11.30: the reasons of what could not be measured are unverified, with the reasons as readings.
    {
        auto r=base;auto& g=r.registration.gate;g.state=rg::GateState::fail;g.cause=rg::GateCause::unmeasurable;g.remedy="shift-drawing-horizontal";
        g.rows.rows_with_content=22;g.rows.rows_measured=20;g.rows.rows_dx_measured=20;g.rows.rows_content_unmeasured=2;g.rows.rows_one_sided=1;
        g.rows.dx_measured_share=20.0/22;g.rows.content_unmeasured_share=2.0/22;g.rows.content_unmeasured={{128,159},{192,223}};
        g.gate_findings={{"one-sided-content","review-visually"}};
        r.seam_gate_json=kSeamGateText;   // the seam gate passed: a block measured the row's neighbours
        ex::DeriveSavedFixedCompositeRegistration(r,kHash);
        bool seen=false;
        for(const auto& w:r.warnings)if(w.code==ex::WarningCode::seam_unmeasurable){seen=true;CHECK(w.warning_class==ex::WarningClass::unverified &&
            w.interpretations==std::vector<std::string>{"one-sided-content"} && w.remedy==ex::Remedy::review_visually);}
        CHECK(seen && r.assessment.state==ex::AssessmentState::not_judged && !HasCode(r.warnings,ex::WarningCode::gate_configuration));
        CHECK(Reads(ReportText(r)));
    }
    // Layer 2 above maxLiftMm is exceeded and applied only at G1.
    {
        auto r=Record(ex::GeometryLevel::g1);auto& lift=r.registration.parallax.lift;   // as layer 2 reports a row over the line
        lift.exceeded=true;lift.maximum_mm=1.2;lift.exceeded_rows=1;lift.first_exceeded_row=lift.last_exceeded_row=164;
        ex::DeriveSavedFixedCompositeRegistration(r,kHash);
        CHECK(HasCode(r.warnings,ex::WarningCode::seam_lift_limit) && r.registration.level.beyond_envelope_applied);
        for(const auto& w:r.warnings)if(w.code==ex::WarningCode::seam_lift_limit)CHECK(w.applied && w.rows_px && w.rows_px->first==164 && w.unit==ex::WarningUnit::mm);
        CHECK(Reads(ReportText(r)));
    }
    // The assessment's fourth case is a writer's error.
    CHECK(Throws([]{(void)ex::DeriveRegistrationAssessment({},rg::GateState::fail);}));
    CHECK(ex::DeriveRegistrationAssessment({},rg::GateState::pass).state==ex::AssessmentState::within_criteria);
    // The writer refuses an inconsistent record.
    {
        auto r=base;r.warnings.clear();
        CHECK(!HasCode(base.warnings,ex::WarningCode::geometry_level) || Throws([&]{(void)ex::FixedCompositeRegistrationJson(r);}));
        auto s=base;s.registration.level.beyond_envelope_applied=!s.registration.level.beyond_envelope_applied;
        CHECK(Throws([&]{(void)ex::FixedCompositeRegistrationJson(s);}));
    }
}

void Hash(){
    std::cout<<"geometry hash\n";
    const auto r=Record(ex::GeometryLevel::g1);
    const auto in=ex::GeometryHashInputOf(r);
    const auto h=ex::RegistrationGeometryHash(in,kHash);
    CHECK(h==ex::RegistrationGeometryHash(in,kHash) && h.size()==64);
    std::vector<std::function<void(ex::GeometryHashInput&)>> edits{
        [](ex::GeometryHashInput& x){x.condition_sha256[0]='8';},
        [](ex::GeometryHashInput& x){x.profile_fingerprint_sha256[0]='c';},
        [](ex::GeometryHashInput& x){x.seam_column+=1;},
        [](ex::GeometryHashInput& x){x.level=ex::GeometryLevel::g2;},
        [](ex::GeometryHashInput& x){x.base_pose.rz_deg=std::nextafter(x.base_pose.rz_deg,1.0);},
        [](ex::GeometryHashInput& x){x.applied_pose.tz_percent+=1e-12;},
        [](ex::GeometryHashInput& x){x.applied_surface.slope_y=-x.applied_surface.slope_y;},
        [](ex::GeometryHashInput& x){x.applied_parallax->q_px[1]=std::nextafter(x.applied_parallax->q_px[1],1.0);},
        [](ex::GeometryHashInput& x){x.applied_parallax->a_px+=1;},
        [](ex::GeometryHashInput& x){x.applied_parallax->l_px+=1;},
        [](ex::GeometryHashInput& x){x.applied_parallax->first_row_px+=1;},
        [](ex::GeometryHashInput& x){x.applied_parallax->baseline.y=1e-300;},
        [](ex::GeometryHashInput& x){x.applied_parallax.reset();},
        [](ex::GeometryHashInput& x){x.mixing_width_px+=2;},
        [](ex::GeometryHashInput& x){x.omega_half_width_px+=1;},
        [](ex::GeometryHashInput& x){x.raster.dpi=200;},
    };
    for(std::size_t i=0;i<edits.size();++i){auto x=in;edits[i](x);const bool differs=ex::RegistrationGeometryHash(x,kHash)!=h;
        if(!differs)std::cerr<<"  edit "<<i<<" kept the hash\n";CHECK(differs);}
    // -0 is 0 (the report writes it as 0), and nothing else is rounded: the next double is another hash.
    auto zero=in;zero.applied_surface.slope_x=0.0;auto negative=in;negative.applied_surface.slope_x=-0.0;auto tiny=in;tiny.applied_surface.slope_x=std::nextafter(0.0,1.0);
    CHECK(ex::RegistrationGeometryHash(zero,kHash)==ex::RegistrationGeometryHash(negative,kHash));
    CHECK(ex::RegistrationGeometryHash(zero,kHash)!=ex::RegistrationGeometryHash(tiny,kHash));
    CHECK(Throws([&]{(void)ex::RegistrationGeometryHash(in,ex::FixedCompositeSha256{});}));
}

// The fixture builder writes the writer's shape: its default text is refused only because its sample values are not the
// derivation of each other, not for a member or a type.
// The point source of layer 2 (formats 4.8.1): null for the band's points; else what the capture chose, checked against the record by the
// writer and the reader alike.
void PointSourceReport(){
    std::cout<<"layer 2's point source in the report\n";
    auto r=Record(ex::GeometryLevel::g1);
    r.registration.parallax.summary.points_input=320;   // the points layer 2 was given
    CHECK(!r.registration.point_source && ReportText(r).find("\"folds\":[],\"pointSource\":null,\"geometryLevel\"")!=std::string::npos);
    const auto points=r.registration.parallax.summary.points_input;
    CHECK(points>0);
    const auto with=[&](const ex::LayerTwoPointSource& s){auto c=r;c.registration.point_source=s;ex::DeriveSavedFixedCompositeRegistration(c,kHash);return c;};
    ex::LayerTwoPointSource used;used.fast_measurer_used=true;used.points_used=points;used.edge_share=0.125;used.edge_share_line=0.25;
    const auto u=with(used);
    const auto text=ReportText(u);
    CHECK(Reads(text) && ReportText(ex::ReadFixedCompositeRegistrationReport(text,kHash))==text);
    CHECK(text.find("\"pointSource\":{\"fastMeasurerUsed\":true,\"pointsUsed\":"+std::to_string(points)+",\"edgeShare\":0.125,\"edgeShareLine\":0.25,\"fallbackReason\":null}")!=std::string::npos);
    const auto back=ex::ReadFixedCompositeRegistrationReport(text,kHash);
    CHECK(back.registration.point_source && back.registration.point_source->fast_measurer_used && back.registration.point_source->points_used==points &&
        back.registration.point_source->edge_share && *back.registration.point_source->edge_share==0.125);
    const auto changed=[&](const std::string& from,const std::string& to){
        const auto at=text.find(from);
        if(at==std::string::npos || text.find(from,at+1)!=std::string::npos){Check(false,("token not unique: "+from).c_str(),__LINE__);return text;}
        auto t=text;t.replace(at,from.size(),to);return t;
    };
    const auto refused=[&](const std::string& from,const std::string& to,int line){Check(!Reads(changed(from,to)),"a changed point source is refused",line);};
#define REFUSED(a,b) refused(a,b,__LINE__)
    REFUSED("\"fastMeasurerUsed\":true","\"fastMeasurerUsed\":false");                                  // used, with no reason
    REFUSED("\"pointsUsed\":"+std::to_string(points)+",","\"pointsUsed\":"+std::to_string(points+1)+",");   // not the points layer 2 was given
    REFUSED("\"pointsUsed\":"+std::to_string(points)+",","\"pointsUsed\":0,");
    REFUSED("\"edgeShare\":0.125","\"edgeShare\":0.5");                                                  // over the line, yet used
    REFUSED("\"edgeShare\":0.125","\"edgeShare\":null");
    REFUSED("\"edgeShareLine\":0.25","\"edgeShareLine\":1.5");
    REFUSED("\"fallbackReason\":null","\"fallbackReason\":\"edge-share\"");
    REFUSED("\"pointSource\":{\"fastMeasurerUsed\":true,","\"pointSource\":{\"extra\":0,\"fastMeasurerUsed\":true,");
#undef REFUSED
    {   // The member is not optional: a report without it is refused (formats 1.2).
        auto nul=ReportText(r);
        const std::string token="\"pointSource\":null,";
        const auto at=nul.find(token);
        CHECK(at!=std::string::npos && !Reads(nul.replace(at,token.size(),"")));
    }
    // The three reasons for not using the fast points, each consistent with its share and the line.
    ex::LayerTwoPointSource edge;edge.points_used=0;edge.edge_share=0.5;edge.edge_share_line=0.25;edge.fallback_reason="edge-share";
    ex::LayerTwoPointSource none;none.edge_share=0.0625;none.edge_share_line=0.25;none.fallback_reason="no-points";
    ex::LayerTwoPointSource failed;failed.edge_share=std::nullopt;failed.edge_share_line=0.25;failed.fallback_reason="measurer-failed";
    for(const auto& s:{edge,none,failed}){
        const auto t=ReportText(with(s));
        CHECK(Reads(t) && ReportText(ex::ReadFixedCompositeRegistrationReport(t,kHash))==t);
    }
    // A reason that does not fit the share, an unknown reason, a count with no use: the writer refuses to write them, the reader to read them.
    const auto refuses=[&](ex::LayerTwoPointSource s,int line){
        auto c=r;c.registration.point_source=s;
        Check(Throws([&]{(void)ex::FixedCompositeRegistrationJson(c);}),"the writer refuses an inconsistent point source",line);
    };
    auto bad=edge;bad.edge_share=0.125;refuses(bad,__LINE__);          // edge-share, share under the line
    bad=none;bad.edge_share=0.5;refuses(bad,__LINE__);                 // no-points, share over the line
    bad=failed;bad.edge_share=0.0;refuses(bad,__LINE__);               // a failed measurement has no share
    bad=edge;bad.fallback_reason="mystery";refuses(bad,__LINE__);
    bad=edge;bad.points_used=3;refuses(bad,__LINE__);
    bad=used;bad.points_used=points+1;refuses(bad,__LINE__);           // not layer 2's points
    bad=used;bad.edge_share=0.5;refuses(bad,__LINE__);                 // used over the line
    bad=used;bad.fallback_reason="no-points";refuses(bad,__LINE__);
    // Used while layer 2 has no rows to say how many points it got.
    {
        auto g2=Record(ex::GeometryLevel::g2);
        g2.registration.parallax.rows.clear();
        g2.registration.point_source=used;
        CHECK(Throws([&]{(void)ex::FixedCompositeRegistrationJson(g2);}));
    }
}

void Fixture(){
    std::cout<<"the fixture builder's text\n";
    const auto message=[](const std::string& text){
        try{(void)ex::ReadFixedCompositeRegistrationReport(text,kHash);}catch(const std::invalid_argument& error){return std::string(error.what());}
        return std::string("accepted");
    };
    CHECK(message(fx::ReportV8Text()).rfind("report v8: derived fields",0)==0);
    fx::ReportV8Options g4;g4.level="G4";g4.registration_state="undetermined";g4.has_estimate=false;g4.surface_state="not-estimated";
    g4.gate_state="not-run";g4.time_planned_stages.pop_back();g4.time_skipped={{"gate","time-budget"}};
    CHECK(message(fx::ReportV8Text(g4)).rfind("report v8: derived fields",0)==0);
    fx::ReportV8Options extra;extra.output_path="x";   // a member outside the three is the caller's
    CHECK(message(fx::ReportV8Text(extra)).rfind("report v8: derived fields",0)==0);
}

void Components(){
    std::cout<<"components from the base pose\n";
    const cr::PoseParameters base{0.5,0,0,3,4,1};
    const auto c=ex::RegistrationComponentsFromBase({0.5,0,0,6,8,1},base,{5,2,1,5});
    CHECK(c.size()==4 && c[0].value==5 && !c[0].exceeded && c[1].value==0 && c[3].value==0);
    const auto d=ex::RegistrationComponentsFromBase({0.5,0,0,6,8.0001,1},base,{5,2,1,5});
    CHECK(d[0].exceeded);
    CHECK(Throws([&]{(void)ex::RegistrationComponentsFromBase({},base,{});}));
}

// ---- The time plan, the level, and the capture path ----
namespace render=a0::m2::render;
void Plan(){
    std::cout<<"time plan\n";
    ex::ReviewStageCosts costs;costs.stage_ms={100,200,300,400,500,600,700};costs.tail_reserve_ms=800;
    const double all=100+200+300+400+500+600+700+800;
    auto t=ex::PlanReviewStages(all,costs);
    CHECK(t.planned.size()==7 && t.skipped.empty());                                   // equal fits
    t=ex::PlanReviewStages(all-1,costs);
    CHECK(t.skipped.size()==1 && t.skipped[0].stage==ex::ReviewStage::wide_search_diagnostic && t.skipped[0].reason=="time-budget");
    t=ex::PlanReviewStages(all-100-200,costs);
    CHECK(t.skipped.size()==2 && t.skipped[1].stage==ex::ReviewStage::band_measurement && t.planned.front()==ex::ReviewStage::parallax);
    t=ex::PlanReviewStages(800+700,costs);                                               // only the gate is left
    CHECK(t.planned.size()==1 && t.planned[0]==ex::ReviewStage::gate);
    t=ex::PlanReviewStages(799,costs);                                                   // not even the tail: nothing runs, the composite is still made
    CHECK(t.planned.empty() && t.skipped.size()==7);
    CHECK(Throws([&]{(void)ex::PlanReviewStages(-1,costs);}) && Throws([&]{(void)ex::PlanReviewStages(std::nan(""),costs);}));
    auto bad=costs;bad.stage_ms[3]=-1;CHECK(Throws([&]{(void)ex::PlanReviewStages(1e9,bad);}));
}

ex::MappingCoverCheckFunction CoverAll(){return [](const ex::RegisteredMapping&){return ex::MappingCoverCheck{true,true};};}
// The seam line's lambda of the synthetic rig's camera A (rig::Rig below) over a raster and a seam column.
double RigLambdaOver(const render::OutputRaster& raster,std::uint32_t seam_column);
void Levels(){
    std::cout<<"geometry level\n";
    const auto r=Record(ex::GeometryLevel::g1);
    const auto lines=Lines(true),strict=Lines(false);
    ex::GeometryLevelInput in;in.registration=&r.registration.registration;in.surface=&r.registration.surface;in.parallax=&r.registration.parallax;
    in.base_pose=r.base_pose;in.lines=&lines;in.seam_column=r.seam_column;in.cover_check=CoverAll();
    in.seam_line_lambda=RigLambdaOver(r.raster,r.seam_column);
    auto d=ex::SelectGeometryLevel(in);
    CHECK(d.level==ex::GeometryLevel::g1 && d.reasons.empty() && d.mapping.parallax && d.applied.parallax && !d.beyond_envelope_applied);
    // A candidate that leaves the seam outside the overlap is passed over, with the reason.
    in.cover_check=[](const ex::RegisteredMapping& m){return ex::MappingCoverCheck{!m.parallax,true};};
    d=ex::SelectGeometryLevel(in);
    CHECK(d.level==ex::GeometryLevel::g2 && d.reasons==std::vector<std::string>{"seam-outside-overlap-at-level"});
    const auto base=r.base_pose;
    in.cover_check=[base](const ex::RegisteredMapping& m){
        const bool at_base=m.pose.tx_mm==base.tx_mm && m.pose.rx_deg==base.rx_deg && m.surface.IsZero();
        return ex::MappingCoverCheck{true,at_base};};
    d=ex::SelectGeometryLevel(in);
    CHECK(d.level==ex::GeometryLevel::g4 && d.reasons.size()==2 && d.reasons[0]=="output-uncovered-at-level" && !d.applied.pose);
    // A check that cannot build the mapping counts as a seam that cannot be drawn.
    in.cover_check=[](const ex::RegisteredMapping& m)->ex::MappingCoverCheck{if(m.parallax)throw std::invalid_argument("x");return {true,true};};
    CHECK(ex::SelectGeometryLevel(in).level==ex::GeometryLevel::g2);
    // G4 that fails: the condition is broken, no composite.
    in.cover_check=[](const ex::RegisteredMapping&){return ex::MappingCoverCheck{false,true};};
    bool unavailable=false;try{(void)ex::SelectGeometryLevel(in);}catch(const ex::GeometryLevelUnavailable& e){unavailable=!e.SeamCovered();}
    CHECK(unavailable);
    in.cover_check=CoverAll();
    // Beyond a range: applied and warned with applyBeyondEnvelope, not applied without.
    auto far=r.registration.registration;far.pose.rz_deg=r.base_pose.rz_deg+2.5;
    in.registration=&far;
    d=ex::SelectGeometryLevel(in);CHECK(d.level==ex::GeometryLevel::g1 && d.beyond_envelope_applied);
    in.lines=&strict;d=ex::SelectGeometryLevel(in);CHECK(d.level==ex::GeometryLevel::g4 && !d.beyond_envelope_applied);
    in.registration=&r.registration.registration;
    // Layer 2 beyond maxLiftMm without applyBeyondEnvelope: G2.
    auto lifted=r.registration.parallax;lifted.lift.exceeded=true;in.parallax=&lifted;
    CHECK(ex::SelectGeometryLevel(in).level==ex::GeometryLevel::g2);
    in.lines=&lines;d=ex::SelectGeometryLevel(in);CHECK(d.level==ex::GeometryLevel::g1 && d.beyond_envelope_applied);
    in.parallax=&r.registration.parallax;
    // Not trusted: the coarse shift (G3) or nothing (G4). The pose of G3 is p_b plus the shift, the plane its h0 only.
    auto untrusted=r.registration.registration;untrusted.state=cr::RegistrationState::undetermined;in.registration=&untrusted;
    CHECK(ex::SelectGeometryLevel(in).level==ex::GeometryLevel::g4);
    in.coarse_shift=ex::UniformShift{3,0.5,-0.25};
    d=ex::SelectGeometryLevel(in);
    CHECK(d.level==ex::GeometryLevel::g3 && d.mapping.pose.tx_mm==r.base_pose.tx_mm+0.5 && d.mapping.pose.ty_mm==-0.25 && d.mapping.surface.h0_mm==3 &&
        d.mapping.surface.slope_x==0 && !d.mapping.parallax && d.mapping.pose.rx_deg==r.base_pose.rx_deg);
    in.coarse_shift=ex::UniformShift{50,0,0};in.lines=&strict;CHECK(ex::SelectGeometryLevel(in).level==ex::GeometryLevel::g4);
    in.lines=&lines;d=ex::SelectGeometryLevel(in);CHECK(d.level==ex::GeometryLevel::g3 && d.beyond_envelope_applied);
    // The level and the report agree on the derived flags.
    {
        auto rec=r;rec.registration.registration=untrusted;rec.registration.coarse_shift=in.coarse_shift;rec.registration.level=d;
        rec.registration.surface=ex::SurfaceEstimate{};rec.registration.surface.state=ex::SurfaceState::not_estimated;
        ex::DeriveSavedFixedCompositeRegistration(rec,kHash);
        CHECK(rec.registration.level.beyond_envelope_applied==d.beyond_envelope_applied && Reads(ReportText(rec)));
        CHECK(HasCode(rec.warnings,ex::WarningCode::surface_height) && HasCode(rec.warnings,ex::WarningCode::geometry_level));
    }
    ex::GeometryLevelInput missing;CHECK(Throws([&]{(void)ex::SelectGeometryLevel(missing);}));
}

// A synthetic rig (two cameras over a flat sheet, as the estimator's own tests build it, with a fixed pattern instead of a
// pseudo-random one).
namespace rig {
constexpr unsigned kW=1200,kH=800;
constexpr double kFocal=1560,kPi=3.14159265358979323846;
const render::LensDistortion kLens{-0.035,0.012,0.0,0.0005,-0.0003};
render::Matrix3 Mul(const render::Matrix3& a,const render::Matrix3& b){
    render::Matrix3 r{};for(int i=0;i<3;++i)for(int j=0;j<3;++j)for(int k=0;k<3;++k)r[3*i+j]+=a[3*i+k]*b[3*k+j];return r;
}
render::CameraProjection Camera(double x0,double y0,double depth,double roll,double tilt_x,double tilt_y){
    const double d=kPi/180;
    const render::Matrix3 rz{std::cos(roll*d),-std::sin(roll*d),0,std::sin(roll*d),std::cos(roll*d),0,0,0,1};
    const render::Matrix3 rx{1,0,0,0,std::cos(tilt_x*d),-std::sin(tilt_x*d),0,std::sin(tilt_x*d),std::cos(tilt_x*d)};
    const render::Matrix3 ry{std::cos(tilt_y*d),0,std::sin(tilt_y*d),0,1,0,-std::sin(tilt_y*d),0,std::cos(tilt_y*d)};
    const auto rot=Mul(rz,Mul(rx,ry));
    const double c0[3]{rot[0],rot[3],rot[6]},c1[3]{rot[1],rot[4],rot[7]};
    const double t[3]{-x0*c0[0]-y0*c1[0],-x0*c0[1]-y0*c1[1],-x0*c0[2]-y0*c1[2]+depth};
    const double cx=(kW-1)/2.0,cy=(kH-1)/2.0;
    auto h=Mul(render::Matrix3{kFocal,0,cx,0,kFocal,cy,0,0,1},render::Matrix3{c0[0],c1[0],t[0],c0[1],c1[1],t[1],c0[2],c1[2],t[2]});
    const double n=h[8];for(auto& v:h)v/=n;h[8]=1;
    return render::CameraProjection(render::CameraIntrinsics(kFocal,kFocal,cx,cy),kLens,h);
}
bool SheetPoint(const render::CameraProjection& c,double u,double v,render::Point& out){
    const auto& i=c.intrinsics;const auto& d=c.distortion;
    const double xd=(u-i.cx_pixels)/i.fx_pixels,yd=(v-i.cy_pixels)/i.fy_pixels;double x=xd,y=yd;
    for(int it=0;it<60;++it){const double r2=x*x+y*y,radial=1+d.k1*r2+d.k2*r2*r2+d.k3*r2*r2*r2;
        x+=xd-(x*radial+2*d.p1*x*y+d.p2*(r2+2*x*x));y+=yd-(y*radial+d.p1*(r2+2*y*y)+2*d.p2*x*y);}
    return render::TryTransform(render::Invert(c.document_to_image),{i.fx_pixels*x+i.cx_pixels,i.fy_pixels*y+i.cy_pixels},out);
}
// A sum of plane waves with fixed (golden-ratio) wavelengths, directions and phases: no lattice, no repeat, no random numbers.
double Sheet(double x,double y,bool blank){
    if(blank)return 255;
    double s=150;
    for(int k=0;k<40;++k){
        const auto frac=[](double v){return v-std::floor(v);};
        const double wavelength=4.0*std::pow(10.0,frac(0.6180339887*(k+1))),angle=2*kPi*frac(0.7548776662*(k+1)),phase=2*kPi*frac(0.5698402910*(k+1));
        s+=36.0*std::sqrt(2.0/40)*std::cos(2*kPi/wavelength*(std::cos(angle)*x+std::sin(angle)*y)+phase);
    }
    return s;
}
render::BgrImage Raw(const render::CameraProjection& c,bool blank){
    render::BgrImage im{kW,kH,std::vector<std::uint8_t>(static_cast<std::size_t>(kW)*kH*3)};
    for(unsigned v=0;v<kH;++v)for(unsigned u=0;u<kW;++u){render::Point p{};std::uint8_t value=0;
        if(SheetPoint(c,u,v,p))value=static_cast<std::uint8_t>(std::clamp(std::lround(Sheet(p.x,p.y,blank)),0L,255L));
        const std::size_t at=(static_cast<std::size_t>(v)*kW+u)*3;im.bgr[at]=im.bgr[at+1]=im.bgr[at+2]=value;}
    return im;
}
// A sheet that holds one pattern only, repeating with the same period in both directions (as the estimator's own tests draw it): every
// block has a twin one period away, so there is nothing to register on.
render::BgrImage RawRepeating(const render::CameraProjection& c,double period_mm){
    render::BgrImage im{kW,kH,std::vector<std::uint8_t>(static_cast<std::size_t>(kW)*kH*3)};
    for(unsigned v=0;v<kH;++v)for(unsigned u=0;u<kW;++u){render::Point p{};std::uint8_t value=0;
        if(SheetPoint(c,u,v,p))value=static_cast<std::uint8_t>(std::clamp(std::lround(150+45*std::cos(2*kPi*p.x/period_mm)+45*std::cos(2*kPi*p.y/period_mm)),0L,255L));
        const std::size_t at=(static_cast<std::size_t>(v)*kW+u)*3;im.bgr[at]=im.bgr[at+1]=im.bgr[at+2]=value;}
    return im;
}
struct Rig {
    render::OutputRaster raster{render::DocumentRegionUm(20000,20000,770000,340000),48,(750000u*48+25399)/25400,(320000u*48+25399)/25400};
    render::CameraProjection a=Camera(270,180,700,0.3,-0.15,0.1),b=Camera(520,180,700,-0.4,0.2,-0.1);
    render::DocumentRenderParameters parameters{raster,a,b,a0::m2::StitchLayout::camera_a_left_camera_b_right,render::Resampling::bilinear};
};
}
double RigLambdaOver(const render::OutputRaster& raster,std::uint32_t seam_column){
    return cr::SeamLineLambda(cr::PoseModel(rig::Rig{}.a).Centre({}),cr::SurfaceOriginMm(raster,seam_column));
}

ex::CaptureRegistrationRequest Request(const rig::Rig& g,const render::BgrImage& a,const render::BgrImage& b,unsigned threads){
    ex::CaptureRegistrationRequest r;
    r.camera_a=&a;r.camera_b=&b;r.parameters=&g.parameters;
    // The seam column: the middle of the overlap on the raster's middle row.
    const auto band=ex::MappedFixedSeamBand(a,b,ex::DocumentMappedFixedSeamInput(g.parameters));
    const auto& middle=band[band.size()/2];
    const std::uint32_t seam=(middle.first+middle.end)/2;
    r.estimator.geometry={seam,8,4,40,200};
    r.estimator.envelope={10.0,2.0,1.0,1.0};
    r.estimator.limits.brown_lowe_alpha=8;r.estimator.limits.brown_lowe_beta=0.3;r.estimator.limits.minimum_unique_blocks=2;
    r.estimator.limits.maximum_prediction_sigma_px=1.0;r.estimator.limits.maximum_residual_rms_px=0.5;r.estimator.limits.maximum_residual_p95_px=1.0;
    r.estimator.limits.maximum_bin_bias_px=0.5;r.estimator.limits.convergence_px=0.02;r.estimator.limits.start_agreement_px=0.3;
    r.estimator.design=cr::kRegistrationDesignDraft;
    // A 48 dpi raster (about a quarter of a real one): the estimator's own tests shrink these lengths the same way.
    r.estimator.design.coarse_block_rows=256;r.estimator.design.coarse_maximum_radius_px=256;r.estimator.design.fine_point_spacing_px=32;
    r.estimator.design.fine_patch_px=48;r.estimator.design.fine_search_radius_px=16;r.estimator.design.fine_maximum_search_radius_px=64;
    r.estimator.design.fine_global_search_radius_px=36;
    r.lines=Lines();r.lines.envelope=r.estimator.envelope;
    r.blend=ex::kSeamBlendDesign;
    r.design=ex::CaptureRegistrationDesignDraft();
    for(auto* d:{&r.design.omega,&r.design.band}){d->global_search_radius_px=128;d->global_minimum_anchors=2;}
    const auto parameters=g.parameters;
    r.cover_check=[parameters,&a,&b,seam](const ex::RegisteredMapping& m){
        const auto pair=ex::RegisteredDocumentMappedFixedSeamInput(parameters,m,seam);
        return ex::MappingCoverCheck{ex::CanRenderMappedFixedSeam(a,b,pair,seam,ex::kSeamBlendDesign),true};
    };
    r.thread_count=threads;
    return r;
}
ex::RegistrationRecordIdentity Identity(){
    return {fx::Hex64('7'),1,"wpd-fixed-composite-profile-0123456789abcdef.json",fx::Hex64('a'),fx::Hex64('b'),std::nullopt,"band-center-provisional"};
}
std::vector<std::uint8_t> V7Pixels(const rig::Rig& g,const render::BgrImage& a,const render::BgrImage& b,std::uint32_t seam){
    // The composites of the capture and of the lens-aware review are drawn with the colour match and the seam feather (#429).
    return ex::RenderMappedFixedSeam(a,b,ex::ScaledDocumentMappedFixedSeamInput(g.parameters,1.0),seam,ex::kSeamBlendDesign,ex::kColorMatchFeathered).image.bgr;
}

// The final gate's Omega aligned to layer 2's rows: layer 2 moved B's coverage at the top, so the final Omega begins 5 rows after
// the layout layer 2's rows were made on (lattice rows from 86, gate rows 102 + 32 i, ten of them).
void AlignToLayerTwo(){
    std::cout<<"the gate's rows are layer 2's\n";
    namespace sg=a0::m2::seam_gate;
    const auto make=[](std::uint32_t top){
        rg::RegistrationGateLayout layout;auto& o=layout.omega;
        o.width=1000;o.height=500;o.band.assign(500,{});o.transition.assign(500,{});
        for(std::uint32_t y=top;y<420;++y){o.band[y]={488,513};o.transition[y]={496,505};}
        layout.outside_measurable={{0,85},{430,499}};
        return layout;
    };
    auto moved=make(91);
    const auto dropped=ex::AlignGateOmegaToRows(moved,102,32,10,32);
    const auto& o=moved.omega;
    // The first of layer 2's lattice rows the final Omega covers is 118 (86 + 32): rows 91..117 and, after layer 2's last lattice
    // row 405, rows 406..419 are left out, with their transition.
    CHECK(dropped==27+14);
    CHECK(o.band[117].begin==o.band[117].end && o.band[118].begin<o.band[118].end && o.band[405].begin<o.band[405].end && o.band[406].begin==o.band[406].end);
    CHECK(o.transition[100].begin==o.transition[100].end && o.transition[200].begin<o.transition[200].end);
    CHECK(moved.outside_measurable.size()==4 && moved.outside_measurable[1].first==91 && moved.outside_measurable[1].last==117 &&
        moved.outside_measurable[2].first==406 && moved.outside_measurable[2].last==419);
    CHECK(sg::CheckTransitionBandContained(o.band,o.transition,o.width).Contained());
    // The measurer's first row (the first band row + 16) is a row of layer 2.
    std::uint32_t first=0;while(o.band[first].begin>=o.band[first].end)++first;
    CHECK(first+16==102+32);
    // Already on the lattice: only the rows after layer 2's last one go.
    auto aligned=make(86);
    CHECK(ex::AlignGateOmegaToRows(aligned,102,32,10,32)==14 && aligned.omega.band[86].begin<aligned.omega.band[86].end && aligned.outside_measurable.size()==3);
    // Rows of another step are a programming error.
    auto other=make(86);
    CHECK(Throws([&]{(void)ex::AlignGateOmegaToRows(other,102,16,10,32);}));
}

// The band the capture path measures is the design's own, apart from the estimator's band, and it holds what layer 2 reads.
void MeasuredBand(){
    std::cout<<"the measured band\n";
    const rig::Rig g;
    const auto a=rig::Raw(g.a,false),b=rig::Raw(g.b,false);
    const auto base=Request(g,a,b,4);
    const std::uint32_t omega_half=base.estimator.geometry.omega_half_width_px();
    // The relation between the constants: the draft's band holds layer 2's column radius (rounded up) and its point patch, and the
    // band is measured with the patch and lattice layer 2's points have.
    const auto draft=ex::CaptureRegistrationDesignDraft();
    const std::uint32_t reach=static_cast<std::uint32_t>(std::ceil(draft.parallax.column_radius_px))+draft.parallax.point_patch_px;
    CHECK(draft.band_measure_half_width_px>=reach && ex::CaptureBandReachesLayerTwo(draft,omega_half));
    CHECK(draft.band.patch_px==draft.parallax.point_patch_px && draft.band.point_spacing_px==draft.parallax.column_spacing_px);
    auto d=draft;
    d.band_measure_half_width_px=reach;CHECK(ex::CaptureBandReachesLayerTwo(d,omega_half));
    d.band_measure_half_width_px=reach-1;CHECK(!ex::CaptureBandReachesLayerTwo(d,omega_half));
    d.band_measure_half_width_px=0;CHECK(ex::CaptureBandReachesLayerTwo(d,omega_half));   // the estimator's band, as before
    d.band_measure_half_width_px=reach;CHECK(!ex::CaptureBandReachesLayerTwo(d,reach+1));
    d=draft;d.parallax.column_radius_px=std::numeric_limits<double>::quiet_NaN();CHECK(!ex::CaptureBandReachesLayerTwo(d,omega_half));
    d=draft;d.parallax.point_patch_px+=8;d.band_measure_half_width_px=reach+7;CHECK(!ex::CaptureBandReachesLayerTwo(d,omega_half));
    auto narrow_band=base;narrow_band.design.band_measure_half_width_px=reach-1;
    CHECK(Throws([&]{(void)ex::PrepareCaptureRegistration(narrow_band);}));
    // The band measured is narrower, layer 2 and the composite are the same, and the report's layout is still the estimator's.
    // This scene is a quarter of a real one and its overlap is narrower than the draft's band, so layer 2 gets a narrower kernel
    // here. The regression reads a point whose footprint is within the kernel's reach of the gate's pixels: at most Omega's half
    // width + the gate footprint (51) + the reach (3 sigma = 48) + a remeasured point's footprint (50) = 157 px from the seam,
    // and the lattice has no column between 157 and the measured band's end + half the spacing.
    auto wide=base;wide.design.parallax.column_radius_px=112;wide.design.parallax.kernel_sigma_x_px=16;
    const std::uint32_t scene_reach=160;
    // Neither band is cut by the overlap (its half width is about 190 px), and the half widths differ by a multiple of the point
    // spacing: the lattice columns of the two bands are the same ones.
    wide.estimator.geometry.band_half_width_px=scene_reach+16;
    wide.design.band_measure_half_width_px=0;
    auto narrow=wide;narrow.design.band_measure_half_width_px=scene_reach;
    auto pw=ex::PrepareCaptureRegistration(wide),pn=ex::PrepareCaptureRegistration(narrow);
    const auto width=[](const rg::RegistrationGateLayout& l){std::uint32_t most=0;for(const auto& row:l.band.band)most=std::max(most,row.end-row.begin);return most;};
    CHECK(pw.layout_before_layer_two && pn.layout_before_layer_two);
    const std::uint32_t ww=width(*pw.layout_before_layer_two),wn=width(*pn.layout_before_layer_two);
    std::cout<<"  band width "<<ww<<" px, measured band width "<<wn<<" px\n";
    CHECK(wn<=2*scene_reach+1 && wn<ww);
    CHECK(pw.capture.parallax.Applied() && pn.capture.parallax.Applied() && pw.capture.parallax.rows.size()==pn.capture.parallax.rows.size());
    bool same_q=pw.capture.parallax.rows.size()==pn.capture.parallax.rows.size();
    for(std::size_t i=0;same_q && i<pw.capture.parallax.rows.size();++i)
        same_q=std::memcmp(&pw.capture.parallax.rows[i].q,&pn.capture.parallax.rows[i].q,sizeof(double))==0 && pw.capture.parallax.rows[i].points==pn.capture.parallax.rows[i].points;
    CHECK(same_q);
    CHECK(pw.composite.image.bgr==pn.composite.image.bgr && pw.capture.level.level==pn.capture.level.level);
    ex::MeasureCaptureRegistrationGate(wide,pw);ex::MeasureCaptureRegistrationGate(narrow,pn);
    CHECK(pn.capture.gate.state==pw.capture.gate.state && pn.capture.gate.band && pw.capture.gate.band);
    CHECK(pn.capture.gate.anchor_columns && pn.capture.gate.anchor_columns->first>=narrow.estimator.geometry.seam_column-scene_reach &&
        pn.capture.gate.anchor_columns->second<=narrow.estimator.geometry.seam_column+scene_reach);
    CHECK(pn.capture.gate.maxima.two_directional_px==pw.capture.gate.maxima.two_directional_px &&
        pn.capture.gate.maxima.one_directional_px==pw.capture.gate.maxima.one_directional_px);
    const auto recw=ex::RecordOfCapture(Identity(),wide,pw,kHash),recn=ex::RecordOfCapture(Identity(),narrow,pn,kHash);
    CHECK(recn.layout.band_half_width_px==narrow.estimator.geometry.band_half_width_px && recn.layout.band_half_width_px==recw.layout.band_half_width_px);
    CHECK(Reads(ReportTextV10(recn)));
    // The band stage's band is not the gate's own: at G4 the level drops the band layer 2 used and the gate measures its band on the
    // estimator's width, where its anchors are the only evidence of the placement.
    auto g4=base;g4.design.parallax.column_radius_px=16;g4.design.band_measure_half_width_px=48;
    g4.cover_check=[inner=base.cover_check](const ex::RegisteredMapping& m){auto c=inner(m);if(!m.IsPoseOnly() || !m.pose.IsZero())c.seam_covered=false;return c;};
    auto pg=ex::PrepareCaptureRegistration(g4);ex::MeasureCaptureRegistrationGate(g4,pg);
    CHECK(pg.capture.level.level==ex::GeometryLevel::g4 && pg.capture.gate.state!=rg::GateState::not_run && pg.capture.gate.anchor_columns);
    CHECK(pg.capture.gate.anchor_columns && pg.capture.gate.anchor_columns->second-pg.capture.gate.anchor_columns->first>2*48);
}

// The band stage evaluates the first band_stage_anchors anchors only (#417): the band's points, layer 2, the composite and the gate's
// decision are those of the run with all of them, the anchors are the first of the full set with its results, the band keeps the
// design the gate was given, and the band the gate measures itself (G4) evaluates all of its anchors. The correct rows' reference
// measurement evaluates one.
void BandStageAnchors(){
    std::cout<<"the band stage's anchors\n";
    const rig::Rig g;
    const auto a=rig::Raw(g.a,false),b=rig::Raw(g.b,false);
    auto full=Request(g,a,b,4);
    full.design.band_stage_anchors=0;
    auto pa=ex::PrepareCaptureRegistration(full);
    CHECK(pa.band && pa.capture.level.level==ex::GeometryLevel::g1);
    const std::uint32_t candidates=pa.band?pa.band->global.candidates:0,all=pa.band?pa.band->global.evaluated:0;
    std::cout<<"  anchors: "<<candidates<<" candidates, "<<all<<" evaluated with all of them\n";
    CHECK(all>=2 && all==std::min<std::uint32_t>(candidates,full.design.band.global_maximum_evaluations));
    ex::MeasureCaptureRegistrationGate(full,pa);
    for(const std::uint32_t n:{1u,2u}){
        auto few=full;few.design.band_stage_anchors=n;
        auto pf=ex::PrepareCaptureRegistration(few);
        CHECK(pf.band && pf.band->global.evaluated==n && pf.band->global.candidates==candidates);
        auto pr=ex::PrepareCaptureRegistration(full);   // the band of the full run, before the gate takes it
        if(pf.band && pr.band){
            bool prefix=pf.band->global.anchors.size()==n;
            for(std::size_t k=0;prefix && k<n;++k){
                const auto& x=pf.band->global.anchors[k];const auto& y=pr.band->global.anchors[k];
                prefix=x.x==y.x && x.y==y.y && x.status==y.status && x.local.x==y.local.x && x.local.y==y.local.y && x.wide.x==y.wide.x && x.wide.y==y.wide.y;
            }
            CHECK(prefix);
            bool points=pf.band->points.size()==pr.band->points.size() && pf.band->blocks.size()==pr.band->blocks.size();
            for(std::size_t i=0;points && i<pf.band->points.size();++i){
                const auto& x=pf.band->points[i];const auto& y=pr.band->points[i];
                points=x.status==y.status && x.x==y.x && x.y==y.y && std::memcmp(&x.displacement,&y.displacement,sizeof(x.displacement))==0;
            }
            CHECK(points);
            // The measurement carries the design it was asked for, so the gate's check of the placement constants holds.
            CHECK(pf.band->design.global_maximum_evaluations==few.design.band.global_maximum_evaluations &&
                pf.band->design.global_minimum_anchors==few.design.band.global_minimum_anchors);
        }
        CHECK(pf.capture.parallax.Applied() && pf.capture.parallax.rows.size()==pa.capture.parallax.rows.size() && pf.capture.level.level==pa.capture.level.level);
        bool same_q=pf.capture.parallax.rows.size()==pa.capture.parallax.rows.size();
        for(std::size_t i=0;same_q && i<pf.capture.parallax.rows.size();++i)same_q=std::memcmp(&pf.capture.parallax.rows[i].q,&pa.capture.parallax.rows[i].q,sizeof(double))==0;
        CHECK(same_q && pf.composite.image.bgr==pa.composite.image.bgr);
        ex::MeasureCaptureRegistrationGate(few,pf);
        const auto& gf=pf.capture.gate;const auto& ga=pa.capture.gate;
        CHECK(gf.state==ga.state && gf.cause==ga.cause && gf.maxima.two_directional_px==ga.maxima.two_directional_px &&
            gf.maxima.one_directional_px==ga.maxima.one_directional_px && gf.after.maximum_px==ga.after.maximum_px && gf.before.maximum_px==ga.before.maximum_px);
        // The basis of the placement: the anchors verify it when enough of those evaluated do (the first ones only here), otherwise
        // the trusted estimate does; the full run may have had more verified anchors than the first n.
        const auto minimum=few.design.band.global_minimum_anchors;
        const bool anchors_few=gf.seam_gate && gf.seam_gate->global_verified>=minimum;
        std::cout<<"  "<<n<<" anchors: verified "<<(gf.seam_gate?gf.seam_gate->global_verified:0)<<" (all: "<<(ga.seam_gate?ga.seam_gate->global_verified:0)<<"), placement by "<<(anchors_few?"anchors":"estimate")<<"\n";
        CHECK(gf.placement==(anchors_few?rg::PlacementBasis::anchors:rg::PlacementBasis::estimate));
        CHECK(!anchors_few || ga.placement==rg::PlacementBasis::anchors);
        CHECK(gf.seam_gate && ga.seam_gate && gf.seam_gate->global_evaluated==n && ga.seam_gate->global_evaluated==all && gf.seam_gate->global_candidates==ga.seam_gate->global_candidates);
        CHECK(gf.seam_gate && ga.seam_gate && gf.seam_gate->global_contradicted<=ga.seam_gate->global_contradicted && gf.seam_gate->global_verified<=ga.seam_gate->global_verified);
        CHECK(Reads(ReportTextV10(ex::RecordOfCapture(Identity(),few,pf,kHash))));
        // Report v13 (#456): the three numbers are what this capture measured. The band's half width is the smaller of the design's (0: the estimator's)
        // and the estimator's band; the estimate the gate was given carries the estimate's own counts; the record is one the v13 writer writes and reads back.
        const std::uint32_t estimator_band=few.estimator.geometry.band_half_width_px;
        const std::uint32_t expected_band=few.design.band_measure_half_width_px?std::min<std::uint32_t>(few.design.band_measure_half_width_px,estimator_band):estimator_band;
        CHECK(pf.capture.band_measure_half_width_px && *pf.capture.band_measure_half_width_px==expected_band);
        CHECK(gf.placement!=rg::PlacementBasis::estimate || (gf.placement_by_estimate &&
            gf.placement_by_estimate->unique_blocks==pf.capture.registration.diagnostics.unique_blocks &&
            gf.placement_by_estimate->consistent_blocks==pf.capture.registration.diagnostics.consistent_blocks));
        // As a capture does before it writes its record: the photo correction's step fills the members that v11 and later carry.
        ex::ApplyPhotoCorrection(few,pf);
        const auto text_v13=ReportTextV13(ex::RecordOfCapture(Identity(),few,pf,kHash));
        CHECK(Reads(text_v13) && text_v13.find("\"bandMeasureHalfWidthPx\":"+std::to_string(expected_band))!=std::string::npos);
    }
    // The correct rows' reference measurement evaluates one anchor and gives the same maxima whatever the stage's setting.
    CHECK(pa.capture.gate.corrected_measurement && pa.capture.gate.corrected_measurement->global.evaluated==1 &&
        pa.capture.gate.corrected_measurement->design.global_maximum_evaluations==full.design.omega.global_maximum_evaluations);
    // The band the gate measures itself (the level is G4, so the band layer 2 used is not the placement's evidence) evaluates all.
    auto g4=full;g4.design.band_stage_anchors=1;
    g4.cover_check=[inner=full.cover_check](const ex::RegisteredMapping& m){auto c=inner(m);if(!m.IsPoseOnly() || !m.pose.IsZero())c.seam_covered=false;return c;};
    auto pg=ex::PrepareCaptureRegistration(g4);ex::MeasureCaptureRegistrationGate(g4,pg);
    auto g4_full=g4;g4_full.design.band_stage_anchors=0;
    auto ph=ex::PrepareCaptureRegistration(g4_full);ex::MeasureCaptureRegistrationGate(g4_full,ph);
    CHECK(pg.capture.level.level==ex::GeometryLevel::g4 && pg.capture.gate.seam_gate && ph.capture.gate.seam_gate &&
        pg.capture.gate.seam_gate->global_evaluated==ph.capture.gate.seam_gate->global_evaluated && pg.capture.gate.seam_gate->global_evaluated>=2);
}

// Where layer 2's points come from (design 11.31). The default is the band's points and a capture is what it was; with the fast
// measurer selected, layer 2 is given its points when they pass the stops, else the band's, and the choice is recorded.
bool SameRows(const pc::ParallaxResult& x,const pc::ParallaxResult& y){
    bool same=x.rows.size()==y.rows.size() && x.folds.size()==y.folds.size() && x.state==y.state;
    for(std::size_t i=0;same && i<x.rows.size();++i)same=std::memcmp(&x.rows[i].q,&y.rows[i].q,sizeof(double))==0 && x.rows[i].points==y.rows[i].points && x.rows[i].state==y.rows[i].state;
    return same;
}
void PointSource(){
    std::cout<<"layer 2's points: the band's or the fast measurer's\n";
    const rig::Rig g;
    const auto a=rig::Raw(g.a,false),b=rig::Raw(g.b,false);
    // The default is the band; nothing about the fast measurer is recorded.
    auto base=Request(g,a,b,4);
    CHECK(base.design.layer_two_points==ex::LayerTwoPoints::band && ex::CaptureRegistrationDesignDraft().layer_two_points==ex::LayerTwoPoints::band);
    auto pb=ex::PrepareCaptureRegistration(base);
    CHECK(!pb.capture.point_source && pb.capture.parallax.Applied());
    // The fast measurer's constants are not read while the band is selected, even when they are not valid.
    auto unread=base;unread.design.fast_measurer={};
    auto pu=ex::PrepareCaptureRegistration(unread);
    CHECK(!pu.capture.point_source && SameRows(pu.capture.parallax,pb.capture.parallax) && pu.composite.image.bgr==pb.composite.image.bgr);
    // Selected and not valid: refused.
    auto bad=base;bad.design.layer_two_points=ex::LayerTwoPoints::fast_measurer;bad.design.fast_measurer.search_radius_px=3;
    CHECK(Throws([&]{(void)ex::PrepareCaptureRegistration(bad);}));
    // Selected and used: the sheet has no repeat and layer 1 is right, so the points pass the stops.
    auto fast=base;fast.design.layer_two_points=ex::LayerTwoPoints::fast_measurer;
    auto pf=ex::PrepareCaptureRegistration(fast);
    const auto& src=pf.capture.point_source;
    if(src)std::cout<<"  used "<<src->fast_measurer_used<<", points "<<src->points_used<<", edge share "<<(src->edge_share?*src->edge_share:-1)<<" (line "<<src->edge_share_line
        <<"), reason "<<(src->fallback_reason?*src->fallback_reason:"-")<<"; layer 2 "<<pc::ParallaxStateCode(pf.capture.parallax.state)<<", points input "<<pf.capture.parallax.summary.points_input
        <<" (band "<<pb.capture.parallax.summary.points_input<<"), max shift "<<pf.capture.parallax.summary.max_shift_px<<" px, level "<<ex::GeometryLevelCode(pf.capture.level.level)<<'\n';
    CHECK(src && src->fast_measurer_used && src->points_used>0 && !src->fallback_reason && src->edge_share && *src->edge_share<=src->edge_share_line &&
        src->edge_share_line==fast.design.fast_measurer.edge_share_line);
    CHECK(src && pf.capture.parallax.summary.points_input==src->points_used && pf.capture.parallax.Applied() && pf.capture.level.level==ex::GeometryLevel::g1);
    // The fast points move B by about what the band's did, on a flat sheet (the same truth).
    CHECK(std::abs(pf.capture.parallax.summary.max_shift_px-pb.capture.parallax.summary.max_shift_px)<0.5);
    // The band is still measured for the gate: the same anchors, and the gate's decision does not use the fast points.
    CHECK(pf.band && pb.band && pf.band->points.size()==pb.band->points.size() && pf.band->global.evaluated==pb.band->global.evaluated);
    // Threads 1 and 4: the same points, the same q, the same composite.
    auto fast1=fast;fast1.thread_count=1;
    auto p1=ex::PrepareCaptureRegistration(fast1);
    CHECK(p1.capture.point_source && src && p1.capture.point_source->points_used==src->points_used && SameRows(p1.capture.parallax,pf.capture.parallax) &&
        p1.composite.image.bgr==pf.composite.image.bgr);
    // The record of a capture that used the fast points is one the strict reader accepts, and it names what the capture chose.
    ex::MeasureCaptureRegistrationGate(fast,pf);
    {
        const auto record=ex::RecordOfCapture(Identity(),fast,pf,kHash);
        const auto text=ReportTextV10(record);
        CHECK(Reads(text) && text.find("\"pointSource\":{\"fastMeasurerUsed\":true,\"pointsUsed\":"+std::to_string(src?src->points_used:0))!=std::string::npos);
        const auto back=ex::ReadFixedCompositeRegistrationReport(text,kHash);
        CHECK(back.registration.point_source && src && back.registration.point_source->points_used==src->points_used && ReportTextV10(back)==text);
        // The default capture's record says null.
        ex::MeasureCaptureRegistrationGate(base,pb);
        const auto band_text=ReportTextV10(ex::RecordOfCapture(Identity(),base,pb,kHash));
        CHECK(Reads(band_text) && band_text.find("\"pointSource\":null,")!=std::string::npos);
    }
    // Not passing the stops: the band's points, bit for bit the default's.
    const auto falls_back=[&](const char* reason,auto&& change){
        auto r=fast;change(r.design.fast_measurer);
        auto p=ex::PrepareCaptureRegistration(r);
        const auto& s=p.capture.point_source;
        const bool recorded=s && !s->fast_measurer_used && s->points_used==0 && s->fallback_reason && *s->fallback_reason==reason;
        return recorded && SameRows(p.capture.parallax,pb.capture.parallax) && p.composite.image.bgr==pb.composite.image.bgr && p.capture.level.level==pb.capture.level.level;
    };
    CHECK(falls_back("no-points",[](fsm::Design& d){d.content_level_dn=1e9;}));                  // nothing has content
    CHECK(falls_back("measurer-failed",[](fsm::Design& d){d.strip_margin_px=40;}));              // the measurement throws
    // The edge-share stop is covered on a sheet with a known misplacement in m2_fast_seam_measurer_contracts; the capture path here has no misplacement.
}

void Capture(){
    std::cout<<"capture path\n";
    const rig::Rig g;
    const auto a=rig::Raw(g.a,false),b=rig::Raw(g.b,false);
    // Threads 1 and 4: the same composite and the same report bytes.
    auto r1=Request(g,a,b,1),r4=Request(g,a,b,4);
    auto p1=ex::PrepareCaptureRegistration(r1);ex::MeasureCaptureRegistrationGate(r1,p1);
    auto p4=ex::PrepareCaptureRegistration(r4);ex::MeasureCaptureRegistrationGate(r4,p4);
    const auto rec1=ex::RecordOfCapture(Identity(),r1,p1,kHash),rec4=ex::RecordOfCapture(Identity(),r4,p4,kHash);
    std::cout<<"  level "<<ex::GeometryLevelCode(p1.capture.level.level)<<", estimate "<<cr::RegistrationStateCode(p1.capture.registration.state)
        <<", gate "<<rg::GateStateCode(p1.capture.gate.state)<<", assessment "<<ex::AssessmentStateText(rec1.assessment.state)<<'\n';
    CHECK(p1.composite.image.bgr==p4.composite.image.bgr && ReportText(rec1)==ReportText(rec4));
    CHECK(p1.capture.gate.state!=rg::GateState::not_run && rec1.seam_gate_json && Reads(ReportTextV10(rec1)));
    CHECK(p1.composite.image.width==g.raster.width_pixels && p1.composite.image.height==g.raster.height_pixels);
    // B sits at its calibration and the sheet is flat: the estimate is trusted, layer 2 is applied (and moves B by almost
    // nothing), and the seam is within the line.
    CHECK(p1.capture.level.level==ex::GeometryLevel::g1 && p1.capture.registration.state==cr::RegistrationState::verified);
    CHECK(p1.capture.parallax.Applied() && p1.capture.parallax.summary.max_shift_px<0.5 && p1.capture.level.mapping.parallax);
    CHECK(p1.capture.surface.state==ex::SurfaceState::estimated && std::abs(p1.capture.surface.plane.h0_mm)<0.5);
    CHECK(p1.capture.gate.state==rg::GateState::pass);
    CHECK(std::abs(p1.baseline.x)>0.99 && p1.baseline_px_per_mm>0);
    // The gate measured on layer 2's rows (AlignGateOmegaToRows): every point of Omega is on one of them.
    {
        const auto& pr=p1.capture.parallax;
        bool on=p1.capture.gate.measurement && !p1.capture.gate.measurement->points.empty() && pr.row_step>0;
        for(const auto& p:p1.capture.gate.measurement->points)
            on=on && p.y>=pr.first_row && (p.y-pr.first_row)%pr.row_step==0 && (p.y-pr.first_row)/pr.row_step<pr.rows.size();
        CHECK(on);
    }
    // p = p_b = 0, pi = 0, q = 0 (G4): the composite is the v7 composite at scale 1, byte for byte.
    auto forced=Request(g,a,b,4);
    forced.cover_check=[inner=forced.cover_check](const ex::RegisteredMapping& m){auto c=inner(m);if(!m.IsPoseOnly() || !m.pose.IsZero())c.seam_covered=false;return c;};
    auto pf=ex::PrepareCaptureRegistration(forced);
    CHECK(pf.capture.level.level==ex::GeometryLevel::g4 && pf.capture.level.reasons==std::vector<std::string>(2,"seam-outside-overlap-at-level"));
    CHECK(pf.composite.image.bgr==V7Pixels(g,a,b,forced.estimator.geometry.seam_column));
    ex::MeasureCaptureRegistrationGate(forced,pf);
    const auto recf=ex::RecordOfCapture(Identity(),forced,pf,kHash);
    CHECK(Reads(ReportText(recf)) && HasCode(recf.warnings,ex::WarningCode::geometry_level));
    // No time at all: every stage is dropped, the composite is still made (at G4), the gate is not run.
    auto none=Request(g,a,b,4);none.remaining_ms=[]{return 0.0;};
    auto pn=ex::PrepareCaptureRegistration(none);ex::MeasureCaptureRegistrationGate(none,pn);
    const auto recn=ex::RecordOfCapture(Identity(),none,pn,kHash);
    CHECK(pn.capture.level.level==ex::GeometryLevel::g4 && pn.capture.gate.state==rg::GateState::not_run && pn.capture.time_budget.planned.empty());
    CHECK(pn.composite.image.bgr==V7Pixels(g,a,b,none.estimator.geometry.seam_column));
    CHECK(HasCode(recn.warnings,ex::WarningCode::gate_not_run) && HasCode(recn.warnings,ex::WarningCode::time_budget) && recn.assessment.state==ex::AssessmentState::not_judged);
    CHECK(Reads(ReportText(recn)) && !recn.seam_gate_json);
    // The estimator's stop margin is a time: finite and not negative.
    for(const double margin:{-1.0,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()}){
        auto bad=Request(g,a,b,4);bad.design.estimator_stop_margin_ms=margin;
        CHECK(Throws([&]{(void)ex::PrepareCaptureRegistration(bad);}));
    }
    // The estimator's stop (RunEstimateStages): it is asked to stop when the time left is under the tail reserve, the stop margin and the
    // costs of the stages after it that the plan keeps (band-measurement, parallax, gate). The clock stands still at the time that keeps
    // every stage, so only the margin decides whether that line is above the time left. Checked: the reason's word and the dropped stage,
    // never the estimate's numbers.
    {
        auto timed=Request(g,a,b,4);
        const auto& kc=timed.design.costs;
        double all=kc.tail_reserve_ms;for(const double v:kc.stage_ms)all+=v;
        const auto cost=[&kc](ex::ReviewStage s){return kc.stage_ms[static_cast<std::size_t>(s)];};
        const double after=kc.tail_reserve_ms+cost(ex::ReviewStage::band_measurement)+cost(ex::ReviewStage::parallax)+cost(ex::ReviewStage::gate);
        timed.remaining_ms=[all]{return all;};
        const auto has=[](const std::vector<std::string>& v,const char* s){return std::find(v.begin(),v.end(),s)!=v.end();};
        const auto planned=[](const ex::TimeBudgetRecord& t,ex::ReviewStage s){return std::find(t.planned.begin(),t.planned.end(),s)!=t.planned.end();};
        const auto dropped_for_time=[](const ex::TimeBudgetRecord& t,ex::ReviewStage s){
            for(const auto& e:t.skipped)if(e.stage==s)return e.reason=="time-budget";
            return false;
        };
        // No margin: the line is not above the time left, so the estimator is never told to stop and both of its stages stay planned.
        timed.design.estimator_stop_margin_ms=0;
        const auto kept=ex::PrepareCaptureRegistration(timed);
        CHECK(!has(kept.capture.registration.reasons,"time-budget") && planned(kept.capture.time_budget,ex::ReviewStage::fine_and_fit) &&
            planned(kept.capture.time_budget,ex::ReviewStage::coarse));
        // A margin that puts the line above the time left: the estimator stops at its first ask. The reason is time-budget and the fine
        // stage is dropped for the time; the coarse stage ran before the ask and stays planned.
        timed.design.estimator_stop_margin_ms=all-after+1000;
        const auto stopped=ex::PrepareCaptureRegistration(timed);
        CHECK(has(stopped.capture.registration.reasons,"time-budget") && dropped_for_time(stopped.capture.time_budget,ex::ReviewStage::fine_and_fit) &&
            planned(stopped.capture.time_budget,ex::ReviewStage::coarse));
    }
    // Time for everything but the band measurement and the wide search: the gate runs on Omega's anchors.
    auto some=Request(g,a,b,4);
    const auto& k=some.design.costs;double sum=k.tail_reserve_ms;for(const double v:k.stage_ms)sum+=v;
    const double left=sum-k.stage_ms[0]-k.stage_ms[1];
    some.remaining_ms=[left]{return left;};
    auto ps=ex::PrepareCaptureRegistration(some);ex::MeasureCaptureRegistrationGate(some,ps);
    const auto recs=ex::RecordOfCapture(Identity(),some,ps,kHash);
    // Without the band, layer 2 has no points: it is dropped too, and the level is G2.
    CHECK(ps.capture.time_budget.skipped.size()==3 && ps.capture.time_budget.skipped[1].stage==ex::ReviewStage::band_measurement &&
        ps.capture.time_budget.skipped[2].stage==ex::ReviewStage::parallax && ps.capture.level.level==ex::GeometryLevel::g2);
    CHECK(ps.capture.gate.state!=rg::GateState::not_run && !ps.capture.gate.band && HasCode(recs.warnings,ex::WarningCode::time_budget) && Reads(ReportTextV10(recs)));
    // The values of a stage that ran do not depend on the time: the same estimate, bit for bit.
    CHECK(std::memcmp(&ps.capture.registration.pose,&p1.capture.registration.pose,sizeof p1.capture.registration.pose)==0 &&
        ps.capture.surface.plane.h0_mm==p1.capture.surface.plane.h0_mm);
    // A blank sheet: nothing to estimate, G4, the v7 composite.
    const auto wa=rig::Raw(g.a,true),wb=rig::Raw(g.b,true);
    auto blank=Request(g,wa,wb,4);
    auto pb=ex::PrepareCaptureRegistration(blank);
    CHECK(pb.capture.level.level==ex::GeometryLevel::g4 && pb.composite.image.bgr==V7Pixels(g,wa,wb,blank.estimator.geometry.seam_column));
    ex::MeasureCaptureRegistrationGate(blank,pb);
    const auto recb=ex::RecordOfCapture(Identity(),blank,pb,kHash);
    CHECK(Reads(ReportText(recb)) && recb.assessment.state!=ex::AssessmentState::within_criteria);
}

// The split on the pixels (11.4, 11.5): B's pixels that only the verify rows' gate points read are changed (the content there moved
// 3 px across), and the band measured again with B placed by the pose and the plane gives layer 2 the same q on every row, bit for
// bit, while the gate's verify rows measured with the changed B see the change. "Only the verify rows read": inside each verify row's
// pixels (VerifyRowPixels) shrunk by the measurer's first search radius and 5 px (the feature smoothing, the interpolation and the
// two mappings' difference), each mapped into B by the final mapping with its 3 x 3 raw neighbours.
void SplitPixels(){
    std::cout<<"the split on the pixels\n";
    namespace sg=a0::m2::seam_gate;
    const rig::Rig g;
    const auto a=rig::Raw(g.a,false),b=rig::Raw(g.b,false);
    auto r=Request(g,a,b,4);
    auto p=ex::PrepareCaptureRegistration(r);ex::MeasureCaptureRegistrationGate(r,p);
    const auto& par=p.capture.parallax;
    CHECK(p.capture.level.level==ex::GeometryLevel::g1 && par.verify_period_rows==6 && par.verify_phase==0 && par.summary.points_excluded>0 && par.summary.rows_verify>0);
    // The gate decided on the verify rows only; the correct rows are its reference, never independent.
    bool verify=p.capture.gate.measurement.has_value() && !p.capture.gate.measurement->points.empty();
    // Each point is on layer 2's lattice (a whole number of row steps from the first row, as Capture checks), and on a verify row of it.
    if(verify)for(const auto& q:p.capture.gate.measurement->points)
        verify=verify && q.y>=par.first_row && (q.y-par.first_row)%par.row_step==0 && ((q.y-par.first_row)/par.row_step)%6==0;
    CHECK(verify && p.capture.gate.corrected && p.capture.gate.corrected_measurement && p.capture.gate.rows.rows_corrected>0);
    // Layer 2's request as the capture path makes it.
    CHECK(p.layer_two_mapping.has_value());
    if(!p.layer_two_mapping)return;
    const ex::RegisteredMapping m0=*p.layer_two_mapping;
    rg::RegistrationGateRequest gq;
    gq.camera_a=&a;gq.camera_b=&b;gq.mapped=ex::RegisteredDocumentMappedFixedSeamInput(g.parameters,m0,r.estimator.geometry.seam_column);gq.registered=m0;
    gq.layout=r.estimator.geometry;gq.blend=r.blend;gq.gate_design=r.design.omega;gq.gate_limits={r.lines.seam_limit_px,r.lines.seam_guard_band_px,"condition"};
    gq.design=r.design.gate;gq.baseline=p.baseline;gq.thread_count=4;
    const auto layout0=rg::MakeRegistrationGateLayout(gq);
    pc::ParallaxRequest q;
    q.rows.output_width=layout0.omega.width;q.rows.output_height=layout0.omega.height;q.rows.seam_column=par.seam_column;
    q.rows.omega_half_width_px=layout0.omega_half_width_px;q.rows.gate_footprint=pc::GateFootprint(r.design.omega,true);
    q.rows.first_row=par.first_row;q.rows.row_step=par.row_step;q.rows.row_count=static_cast<std::uint32_t>(par.rows.size());
    q.rows.verify_period_rows=par.verify_period_rows;q.rows.verify_phase=par.verify_phase;
    q.baseline=pc::MakeBaselineGeometry(g.parameters,p.capture.registration.pose,p.layer_two_mapping->surface.h0_mm);
    q.design=r.design.parallax;q.max_lift_mm=r.lines.max_lift_mm;q.apply_beyond_line=r.lines.apply_beyond_envelope;q.thread_count=4;
    const auto band=[&](const a0::m2::render::BgrImage& camera_b){return sg::MeasureSeam(a,camera_b,layout0.band,r.design.band,gq.gate_limits,{},4);};
    const auto base_band=band(b);
    q.points=pc::PointsFromSeamMeasurement(base_band);
    const auto base=pc::EstimateParallax(q);
    const auto same_q=[](const pc::ParallaxResult& x,const pc::ParallaxResult& y){
        bool same=x.rows.size()==y.rows.size() && x.folds.size()==y.folds.size();
        for(std::size_t i=0;same && i<x.rows.size();++i)same=std::memcmp(&x.rows[i].q,&y.rows[i].q,sizeof(double))==0;
        return same;
    };
    CHECK(same_q(base,par));   // the request is the capture path's
    auto moved=b;
    const auto shrink=static_cast<std::int64_t>(std::max(r.design.band.search_radius_px,r.design.omega.search_radius_px))+5;
    std::size_t changed=0;
    const auto at=[&](long long u,long long w){return (static_cast<std::size_t>(w)*b.width+static_cast<std::size_t>(u))*3;};
    for(std::size_t i=par.verify_phase;i<par.rows.size();i+=par.verify_period_rows){
        const auto v=pc::VerifyRowPixels(q.rows,i);
        for(auto y=v.y0+shrink;y<v.y1-shrink;++y)for(auto x=v.x0+shrink;x<v.x1-shrink;++x){
            a0::m2::render::Point raw{};
            if(!p.mapped.camera_b({static_cast<double>(x),static_cast<double>(y)},raw))continue;
            const long long u0=std::lround(raw.x),w0=std::lround(raw.y);
            for(long long w=w0-1;w<=w0+1;++w)for(long long u=u0-1;u<=u0+1;++u){
                if(u<0 || w<0 || u+3>=static_cast<long long>(b.width) || w>=static_cast<long long>(b.height))continue;
                for(int k=0;k<3;++k)moved.bgr[at(u,w)+k]=b.bgr[at(u+3,w)+k];
                ++changed;
            }
        }
    }
    const auto moved_band=band(moved);
    // Every band point the change reached is one layer 2 leaves out (its footprint shares a pixel with a verify row).
    std::size_t differs=0,kept_differs=0;
    bool same_lattice=base_band.points.size()==moved_band.points.size();
    for(std::size_t i=0;same_lattice && i<base_band.points.size();++i){
        const auto& x=base_band.points[i];const auto& y=moved_band.points[i];
        same_lattice=x.x==y.x && x.y==y.y;
        if(x.status==y.status && x.Counted()==y.Counted() && std::memcmp(&x.displacement,&y.displacement,sizeof x.displacement)==0)continue;
        ++differs;
        const auto f=rg::GatePatchOf(x,r.design.band),f2=rg::GatePatchOf(y,r.design.band);
        bool touches=false;
        for(std::size_t k=par.verify_phase;k<par.rows.size() && !touches;k+=par.verify_period_rows){
            const auto v=pc::VerifyRowPixels(q.rows,k);
            touches=!rg::PatchesShareNoPixel(v,f) || !rg::PatchesShareNoPixel(v,f2);
        }
        kept_differs+=!touches;
    }
    CHECK(same_lattice && kept_differs==0);
    auto again=q;again.points=pc::PointsFromSeamMeasurement(moved_band);
    const auto after=pc::EstimateParallax(again);
    std::cout<<"  B's pixels changed "<<changed<<", band points whose value changed "<<differs<<", points left out "<<par.summary.points_excluded<<'\n';
    CHECK(changed>0 && differs>0);   // the change reaches the band's points near the verify rows (they are left out)
    CHECK(same_q(base,after));
    // The verify rows see it: the decided layout (aligned and split as the capture path does) measured with the changed B.
    auto gf=gq;gf.mapped=p.mapped;
    auto layout=rg::MakeRegistrationGateLayout(gf);
    (void)ex::AlignGateOmegaToRows(layout,par.first_row,par.row_step,q.rows.row_count,r.design.omega.point_spacing_px);
    (void)rg::SplitGateOmega(layout,par.first_row,par.row_step,q.rows.row_count,par.verify_period_rows,par.verify_phase,r.design.omega.point_spacing_px);
    const auto v_base=sg::MeasureSeam(a,b,layout.omega,r.design.omega,gq.gate_limits,{},4),v_moved=sg::MeasureSeam(a,moved,layout.omega,r.design.omega,gq.gate_limits,{},4);
    bool reproduced=v_base.points.size()==p.capture.gate.measurement->points.size();
    for(std::size_t i=0;reproduced && i<v_base.points.size();++i)
        reproduced=v_base.points[i].y==p.capture.gate.measurement->points[i].y && v_base.points[i].x==p.capture.gate.measurement->points[i].x &&
            std::memcmp(&v_base.points[i].displacement,&p.capture.gate.measurement->points[i].displacement,sizeof v_base.points[i].displacement)==0;
    double largest=0;std::size_t status=0;
    for(std::size_t i=0;i<v_base.points.size() && i<v_moved.points.size();++i){
        const auto& x=v_base.points[i];const auto& y=v_moved.points[i];
        if(x.Counted()!=y.Counted() || x.status!=y.status){++status;continue;}
        if(x.Counted())largest=std::max(largest,std::hypot(x.displacement.x-y.displacement.x,x.displacement.y-y.displacement.y));
    }
    std::cout<<"  the verify rows: points whose status changed "<<status<<", the largest change of a point counted both times "<<largest<<" px\n";
    CHECK(reproduced);
    CHECK(status>0 || largest>1);
}

// #417: a stage that throws is dropped and the capture goes on one level lower; the composite is made in every case and the
// warnings say which stage failed (the owner's decision 1).
bool Interprets(const std::vector<ex::RegistrationWarning>& v,ex::WarningCode code,const std::string& reading){
    for(const auto& w:v)if(w.code==code && std::find(w.interpretations.begin(),w.interpretations.end(),reading)!=w.interpretations.end())return true;
    return false;
}
bool SkippedFor(const ex::TimeBudgetRecord& t,ex::ReviewStage stage,const std::string& reason){
    for(const auto& s:t.skipped)if(s.stage==stage)return s.reason==reason;
    return false;
}
void StageFailures(){
    std::cout<<"a stage that throws is dropped\n";
    const rig::Rig g;
    const auto a=rig::Raw(g.a,false),b=rig::Raw(g.b,false);
    // The estimate throws (a limit the estimator refuses): G4, the v7 composite, the gate still runs on it.
    {
        auto r=Request(g,a,b,4);r.estimator.limits.convergence_px=0;
        ex::PreparedCaptureRegistration p;
        CHECK(!Throws([&]{p=ex::PrepareCaptureRegistration(r);}));
        CHECK(p.capture.level.level==ex::GeometryLevel::g4 && !p.capture.registration.has_estimate &&
            p.capture.registration.reasons==std::vector<std::string>{"estimate-failed"});
        CHECK(p.composite.image.bgr==V7Pixels(g,a,b,r.estimator.geometry.seam_column));
        CHECK(SkippedFor(p.capture.time_budget,ex::ReviewStage::fine_and_fit,"stage-failed") && SkippedFor(p.capture.time_budget,ex::ReviewStage::coarse,"stage-failed"));
        ex::MeasureCaptureRegistrationGate(r,p);
        const auto rec=ex::RecordOfCapture(Identity(),r,p,kHash);
        CHECK(p.capture.gate.state!=rg::GateState::not_run && Interprets(rec.warnings,ex::WarningCode::geometry_level,"estimate-failed"));
        // Not a stage dropped for the time.
        CHECK(!HasCode(rec.warnings,ex::WarningCode::time_budget) && Reads(ReportText(rec)));
    }
    // Layer 2 throws (Omega's half width, 8 px here, above layer 2's a): G2 on the trusted estimate, the gate still runs.
    {
        auto r=Request(g,a,b,4);r.design.parallax.weight_flat_px=7;
        ex::PreparedCaptureRegistration p;
        CHECK(!Throws([&]{p=ex::PrepareCaptureRegistration(r);}));
        CHECK(p.capture.registration.state==cr::RegistrationState::verified && p.capture.level.level==ex::GeometryLevel::g2 && !p.capture.level.mapping.parallax);
        CHECK(!p.capture.parallax.Applied() && p.capture.parallax.reasons==std::vector<std::string>{"layer-two-failed"});
        CHECK(SkippedFor(p.capture.time_budget,ex::ReviewStage::parallax,"stage-failed") &&
            std::find(p.capture.time_budget.planned.begin(),p.capture.time_budget.planned.end(),ex::ReviewStage::band_measurement)!=p.capture.time_budget.planned.end());
        CHECK(p.composite.image.width==g.raster.width_pixels && p.composite.image.height==g.raster.height_pixels);
        ex::MeasureCaptureRegistrationGate(r,p);
        const auto rec=ex::RecordOfCapture(Identity(),r,p,kHash);
        CHECK(p.capture.gate.state!=rg::GateState::not_run && Interprets(rec.warnings,ex::WarningCode::geometry_level,"layer-two-failed"));
        CHECK(!HasCode(rec.warnings,ex::WarningCode::time_budget) && Reads(ReportTextV10(rec)));
    }
    // The gate throws (a design constant it refuses, set after the composite was drawn): the composite stands, not judged.
    {
        auto r=Request(g,a,b,4);
        auto p=ex::PrepareCaptureRegistration(r);
        const auto composite=p.composite.image.bgr;const auto level=p.capture.level.level;
        r.design.gate.maximum_unmeasured_content_share=1.5;
        CHECK(!Throws([&]{ex::MeasureCaptureRegistrationGate(r,p);}));
        CHECK(p.capture.gate.state==rg::GateState::not_run && p.composite.image.bgr==composite && p.capture.level.level==level);
        CHECK(SkippedFor(p.capture.time_budget,ex::ReviewStage::gate,"stage-failed") && SkippedFor(p.capture.time_budget,ex::ReviewStage::wide_search_diagnostic,"stage-failed"));
        const auto rec=ex::RecordOfCapture(Identity(),r,p,kHash);
        CHECK(Interprets(rec.warnings,ex::WarningCode::gate_not_run,"gate-failed") && rec.assessment.state==ex::AssessmentState::not_judged);
        CHECK(!HasCode(rec.warnings,ex::WarningCode::time_budget) && Reads(ReportTextV10(rec)) && !rec.seam_gate_json);
        // The reader takes stage-failed and time-budget only.
        auto text=ReportTextV10(rec);
        const auto at=text.find("\"reason\":\"stage-failed\"");
        CHECK(at!=std::string::npos);
        if(at!=std::string::npos)CHECK(!Reads(text.replace(at,std::string("\"reason\":\"stage-failed\"").size(),"\"reason\":\"stage-broke\"")));
    }
    // Out of memory is not a stage's failure: it goes to the caller.
    {
        auto r=Request(g,a,b,4);
        auto p=ex::PrepareCaptureRegistration(r);
        r.remaining_ms=[]()->double{throw std::bad_alloc();};
        bool passed_on=false;
        try{ex::MeasureCaptureRegistrationGate(r,p);}catch(const std::bad_alloc&){passed_on=true;}
        CHECK(passed_on);
    }
    // The same in the stages of PrepareCaptureRegistration: the time is asked for inside the stages' own try blocks too (the estimator's
    // stop; the end of the band measurement and layer 2's start and end), and std::bad_alloc from there goes to the caller as well.
    // The clock stands still at the time that keeps every stage and throws at its k-th ask. Which ask is inside a stage is not taken
    // on trust: another exception thrown at the same ask must be that stage's failure (dropped, stage-failed), and only then is
    // std::bad_alloc from that ask checked.
    {
        auto r=Request(g,a,b,4);
        double plenty=r.design.costs.tail_reserve_ms;for(const double v:r.design.costs.stage_ms)plenty+=v;
        std::atomic<std::size_t> asks{0};
        std::size_t throw_at=0;bool out_of_memory=false;
        r.remaining_ms=[&asks,&throw_at,&out_of_memory,plenty]()->double{
            if(asks.fetch_add(1)+1==throw_at){if(out_of_memory)throw std::bad_alloc();throw std::runtime_error("the test's clock failed");}
            return plenty;
        };
        // 0: it returned; 1: std::bad_alloc reached the caller; 2: another exception did.
        const auto run=[&](std::size_t k,bool memory,ex::PreparedCaptureRegistration* out){
            asks=0;throw_at=k;out_of_memory=memory;
            try{auto p=ex::PrepareCaptureRegistration(r);if(out)*out=std::move(p);return 0;}
            catch(const std::bad_alloc&){return 1;}
            catch(const std::exception&){return 2;}
        };
        // A capture whose clock never throws: how often it asks. RunEstimateStages asks 6 times before the estimator (the first plan, the
        // photo correction's stage, and twice at the start of each of the estimate's two stages), then the estimator's stop asks, and
        // 13 times after the estimate when the band and layer 2 run (the ends of the estimate's two stages; 2 and 1 for the band
        // measurement, 2 and 1 for layer 2, 2 and 1 for the fold refit; twice around the composite).
        ex::PreparedCaptureRegistration whole;
        CHECK(run(0,false,&whole)==0);
        const std::size_t total=asks.load();
        CHECK(whole.capture.parallax.Applied() && total>=6+1+13);
        // Before the estimate: no stage's try block is open, and every ask passes std::bad_alloc on.
        for(std::size_t k=1;k<=6;++k)CHECK(run(k,true,nullptr)==1);
        // The 7th ask is the estimator's first stop, inside the stage of the estimate.
        {
            ex::PreparedCaptureRegistration p;
            CHECK(run(7,false,&p)==0 && p.capture.registration.reasons==std::vector<std::string>{"estimate-failed"} &&
                SkippedFor(p.capture.time_budget,ex::ReviewStage::fine_and_fit,"stage-failed"));
            CHECK(run(7,true,nullptr)==1);
        }
        // The 8th ask from the last is the end of the band measurement, inside the stage of the band and layer 2.
        if(total>=6+1+13){
            const std::size_t k=total-8;
            ex::PreparedCaptureRegistration p;
            CHECK(run(k,false,&p)==0 && p.capture.parallax.reasons==std::vector<std::string>{"layer-two-failed"} &&
                SkippedFor(p.capture.time_budget,ex::ReviewStage::parallax,"stage-failed"));
            CHECK(run(k,true,nullptr)==1);
        }
    }
}
}

// ---- The confirmed position (#437, report v9) ----
// The window's confirmed position, as a capture is given it: a pose and a surface (no layer 2), where it came from, the window's counter and
// the condition it belongs to. A hand position carries what was entered (12 px along the seam, 4 px across it upward, 0.2 degrees: 3, -1, 4 counts).
ex::ConfirmedPosition Position(ex::ConfirmedPositionSource source,const cr::PoseParameters& pose,const ex::SurfacePlane& plane={},const std::string& sha=fx::Hex64('7')){
    ex::ConfirmedPosition p;
    p.mapping=ex::RegisteredMapping{pose,plane,std::nullopt};p.source=source;p.serial=9;p.condition_sha256=sha;
    if(source==ex::ConfirmedPositionSource::manual){p.base_source=ex::ConfirmedPositionSource::auto_button;p.manual_entered=ex::HandCounts{12,-4,4};}
    return p;
}
const cr::PoseParameters kPositionPose{0.15,-0.05,0.1,0.75,-0.25,0.1};
// A record at `level` with the position and its check, every derived field derived again. For the level confirmed the mapping is the position.
ex::SavedFixedCompositeRegistration WithPosition(ex::GeometryLevel level,const ex::ConfirmedPosition& p,bool used,std::optional<double> difference=std::nullopt){
    auto r=Record(level==ex::GeometryLevel::confirmed?ex::GeometryLevel::g2:level);
    r.registration.confirmed_position=p;r.registration.confirmed_check=ex::ConfirmedPositionCheck{used,difference};
    if(level==ex::GeometryLevel::confirmed){r.registration.level.level=level;r.registration.level.mapping=ex::ConfirmedMappingOf(p);}
    ex::DeriveSavedFixedCompositeRegistration(r,kHash);
    return r;
}
A0_TEST_OWN_FRAME std::string ReportTextV9(const ex::SavedFixedCompositeRegistration& r){
    return "{\"schema\":\"a0.uncalibrated-still-review.v9\",\"fixedCompositeRegistration\":"+ex::FixedCompositeRegistrationJson(r,ex::RegistrationReportFormat::v9)+
        ",\"warnings\":"+ex::RegistrationWarningsJson(r.warnings)+",\"assessment\":"+ex::RegistrationAssessmentJson(r.assessment)+"}";
}
bool SameBits(const cr::PoseParameters& a,const cr::PoseParameters& b){return std::memcmp(&a,&b,sizeof a)==0;}
bool SameEstimate(const cr::RegistrationResult& a,const cr::RegistrationResult& b){
    bool same=a.state==b.state && a.reasons==b.reasons && a.has_estimate==b.has_estimate && SameBits(a.pose,b.pose) && SameBits(a.pose_sigma,b.pose_sigma) &&
        a.covariance==b.covariance && a.components.size()==b.components.size();
    for(std::size_t i=0;same && i<a.components.size();++i)same=a.components[i].value==b.components[i].value && a.components[i].exceeded==b.components[i].exceeded;
    return same;
}
// What a capture estimated, all of it: the pose and its covariance, the paper plane, the coarse shift and layer 2's result.
bool SameCaptureEstimate(const ex::CaptureRegistration& a,const ex::CaptureRegistration& b){
    if(!SameEstimate(a.registration,b.registration))return false;
    if(a.surface.state!=b.surface.state || std::memcmp(&a.surface.plane,&b.surface.plane,sizeof a.surface.plane)!=0 || a.surface.tilt_deg!=b.surface.tilt_deg ||
        a.surface.covariance!=b.surface.covariance || a.surface.exceeded.height!=b.surface.exceeded.height || a.surface.exceeded.tilt!=b.surface.exceeded.tilt)return false;
    if(a.coarse_shift.has_value()!=b.coarse_shift.has_value())return false;
    if(a.coarse_shift && (a.coarse_shift->surface_height_mm!=b.coarse_shift->surface_height_mm || a.coarse_shift->translation_x_mm!=b.coarse_shift->translation_x_mm ||
        a.coarse_shift->translation_y_mm!=b.coarse_shift->translation_y_mm))return false;
    return a.parallax.state==b.parallax.state && a.parallax.reasons==b.parallax.reasons && a.parallax.rows.size()==b.parallax.rows.size() && a.parallax.folds.size()==b.parallax.folds.size() &&
        a.parallax.summary.max_shift_px==b.parallax.summary.max_shift_px;
}
const ex::RegistrationWarning* FindWarning(const std::vector<ex::RegistrationWarning>& v,ex::WarningCode code){for(const auto& w:v)if(w.code==code)return &w;return nullptr;}

void ConfirmedValues(){
    std::cout<<"the confirmed position's own values\n";
    const cr::PoseParameters base{0.05,0,0,0.5,0,0};
    // The codes, in both directions; the v8 list is what it was.
    for(const auto& e:ex::kConfirmedPositionSourceTexts)CHECK(ex::ParseConfirmedPositionSource(e.second)==e.first && ex::ConfirmedPositionSourceCode(e.first)==e.second);
    CHECK(ex::kConfirmedPositionSourceTexts.size()==5 && !ex::ParseConfirmedPositionSource("placement-manual") && !ex::ParseConfirmedPositionSource(""));
    CHECK(ex::GeometryLevelCode(ex::GeometryLevel::confirmed)=="confirmed" && ex::ParseGeometryLevel("confirmed")==ex::GeometryLevel::confirmed && !ex::ParseGeometryLevel("G5"));
    CHECK(ex::kWarningCodeTexts.size()==21 && ex::kWarningCodeTextsV9.size()==3 && ex::kWarningCodeTextsV12.size()==1);
    for(const auto& e:ex::kWarningCodeTextsV9)CHECK(ex::IsWarningCodeOfV9(e.first) && ex::ParseWarningCode(e.second)==e.first && ex::WarningCodeText(e.first)==e.second);
    for(const auto& e:ex::kWarningCodeTexts)CHECK(!ex::IsWarningCodeOfV9(e.first) && ex::ParseWarningCode(e.second)==e.first);
    CHECK(ex::WarningComponentText(ex::WarningComponent::confirmed_position)=="confirmed-position" && ex::ParseWarningComponent("confirmed-position")==ex::WarningComponent::confirmed_position);
    // The new names do not use the word the v8 members use for something else.
    for(const auto& e:ex::kWarningCodeTextsV9)CHECK(e.second.find("placement")==std::string_view::npos);
    CHECK(ex::WarningComponentText(ex::WarningComponent::confirmed_position).find("placement")==std::string_view::npos);
    // The condition's own position: by value (-0 is 0), pose and surface together.
    auto p=Position(ex::ConfirmedPositionSource::auto_button,base);
    CHECK(ex::IsConditionPosition(p,base));
    auto negative_zero=base;negative_zero.ry_deg=-0.0;negative_zero.tz_percent=-0.0;
    CHECK(ex::IsConditionPosition(Position(ex::ConfirmedPositionSource::auto_button,negative_zero),base));
    auto nudged=base;nudged.tx_mm=std::nextafter(nudged.tx_mm,1.0);
    CHECK(!ex::IsConditionPosition(Position(ex::ConfirmedPositionSource::auto_button,nudged),base));
    CHECK(!ex::IsConditionPosition(Position(ex::ConfirmedPositionSource::auto_button,base,ex::SurfacePlane{0,0,1e-300}),base));
    CHECK(ex::IsConditionPosition(Position(ex::ConfirmedPositionSource::manual,base),base));   // the source does not matter, the values do
    // A position a report cannot carry.
    CHECK(Throws([&]{ex::ValidateConfirmedPosition(Position(ex::ConfirmedPositionSource::auto_button,kPositionPose));}) == false);
    const auto invalid=[&](const std::function<void(ex::ConfirmedPosition&)>& change){
        auto q=Position(ex::ConfirmedPositionSource::auto_button,kPositionPose);change(q);return Throws([&]{ex::ValidateConfirmedPosition(q);});
    };
    CHECK(invalid([](ex::ConfirmedPosition& q){q.mapping.pose.rx_deg=std::nan("");}));
    CHECK(invalid([](ex::ConfirmedPosition& q){q.mapping.surface.slope_x=std::numeric_limits<double>::infinity();}));
    CHECK(invalid([](ex::ConfirmedPosition& q){q.mapping.parallax=ex::ParallaxProfile{};}));
    CHECK(invalid([](ex::ConfirmedPosition& q){q.condition_sha256="abc";}));
    CHECK(invalid([](ex::ConfirmedPosition& q){q.condition_sha256=std::string(64,'G');}));
    CHECK(invalid([](ex::ConfirmedPosition& q){q.base_source=ex::ConfirmedPositionSource::auto_start;}));         // a base without a hand step
    CHECK(invalid([](ex::ConfirmedPosition& q){q.manual_entered=ex::HandCounts{4,0,0};}));                       // an amount without a hand step
    CHECK(invalid([](ex::ConfirmedPosition& q){q.source=ex::ConfirmedPositionSource::manual;}));                 // a hand step without its base and amount
    auto hand=Position(ex::ConfirmedPositionSource::manual,kPositionPose);
    CHECK(!Throws([&]{ex::ValidateConfirmedPosition(hand);}));
    auto zero_sum=hand;zero_sum.manual_entered=ex::HandCounts{};CHECK(Throws([&]{ex::ValidateConfirmedPosition(zero_sum);}));
    auto manual_base=hand;manual_base.base_source=ex::ConfirmedPositionSource::manual;CHECK(Throws([&]{ex::ValidateConfirmedPosition(manual_base);}));
    CHECK(ex::ConfirmedMappingOf(hand).pose.tx_mm==hand.mapping.pose.tx_mm && !ex::ConfirmedMappingOf(hand).parallax);
}

// SelectGeometryLevel with a confirmed position (ADR-0046, decision 5): the candidates of each row, the reasons, estimate_hit.
void ConfirmedLevels(){
    std::cout<<"geometry level with a confirmed position\n";
    const auto r=Record(ex::GeometryLevel::g1);
    const auto lines=Lines(true),strict=Lines(false);
    const auto base=r.base_pose,estimate=r.registration.registration.pose;
    const auto at_base=[base](const ex::RegisteredMapping& m){return SameBits(m.pose,base) && m.surface.IsZero();};
    ex::GeometryLevelInput in;in.registration=&r.registration.registration;in.surface=&r.registration.surface;in.parallax=&r.registration.parallax;
    in.base_pose=base;in.lines=&lines;in.seam_column=r.seam_column;in.cover_check=CoverAll();
    in.seam_line_lambda=RigLambdaOver(r.raster,r.seam_column);
    const auto auto_position=Position(ex::ConfirmedPositionSource::auto_button,kPositionPose,ex::SurfacePlane{1,0.002,0});
    const auto hand_position=Position(ex::ConfirmedPositionSource::manual,kPositionPose,ex::SurfacePlane{1,0.002,0});
    const auto is_position=[&](const ex::RegisteredMapping& m){return SameBits(m.pose,kPositionPose);};
    const auto same_decision=[](const ex::GeometryLevelDecision& a,const ex::GeometryLevelDecision& b){
        return a.level==b.level && a.reasons==b.reasons && SameBits(a.mapping.pose,b.mapping.pose) && a.mapping.surface.h0_mm==b.mapping.surface.h0_mm &&
            a.mapping.parallax.has_value()==b.mapping.parallax.has_value() && a.beyond_envelope_applied==b.beyond_envelope_applied && a.estimate_hit.has_value()==b.estimate_hit.has_value();
    };
    // No position: G1. The condition's own position of any source is the position the live view drew: G4, with no reason; the estimate is only
    // checked (estimate_hit), also when G1 fails the check.
    const auto none=ex::SelectGeometryLevel(in);
    CHECK(none.level==ex::GeometryLevel::g1 && none.estimate_hit && none.estimate_hit->pose.rx_deg==estimate.rx_deg && !none.estimate_hit->parallax);
    for(const auto source:{ex::ConfirmedPositionSource::fixed_condition,ex::ConfirmedPositionSource::auto_button,ex::ConfirmedPositionSource::manual}){
        const auto own=Position(source,base);
        in.confirmed_position=&own;
        auto own_level=ex::SelectGeometryLevel(in);
        CHECK(own_level.level==ex::GeometryLevel::g4 && own_level.reasons.empty() && at_base(own_level.mapping) && !own_level.mapping.parallax && !own_level.applied.pose &&
            !own_level.beyond_envelope_applied && own_level.estimate_hit && SameBits(own_level.estimate_hit->pose,none.estimate_hit->pose) && !own_level.estimate_hit->parallax);
        in.cover_check=[](const ex::RegisteredMapping& m){return ex::MappingCoverCheck{!m.parallax,true};};   // G1 fails the check, G2 passes it
        own_level=ex::SelectGeometryLevel(in);
        CHECK(own_level.level==ex::GeometryLevel::g4 && own_level.reasons.empty() && at_base(own_level.mapping) && own_level.estimate_hit);
        in.cover_check=CoverAll();
    }
    auto untrusted=r.registration.registration;untrusted.state=cr::RegistrationState::undetermined;
    {
        in.registration=&untrusted;in.coarse_shift=ex::UniformShift{3,0.5,-0.25};
        const auto own=Position(ex::ConfirmedPositionSource::auto_button,base);in.confirmed_position=&own;
        const auto g4=ex::SelectGeometryLevel(in);
        CHECK(g4.level==ex::GeometryLevel::g4 && g4.reasons.empty() && !g4.estimate_hit);   // the condition's own position is never G3
        in.confirmed_position=nullptr;
        CHECK(ex::SelectGeometryLevel(in).level==ex::GeometryLevel::g3);                     // without a position G3, as before
        in.registration=&r.registration.registration;in.coarse_shift.reset();
    }
    // An automatic position: the position, then G4. G1 and G2 are only checked (estimate_hit), never the level and never in the reasons; G3 is
    // never a candidate.
    in.confirmed_position=&auto_position;
    auto d=ex::SelectGeometryLevel(in);
    CHECK(d.level==ex::GeometryLevel::confirmed && d.reasons.empty() && d.estimate_hit && SameBits(d.estimate_hit->pose,none.estimate_hit->pose) && !d.estimate_hit->parallax);
    CHECK(SameBits(d.mapping.pose,kPositionPose) && d.mapping.surface.h0_mm==1 && d.mapping.surface.slope_x==0.002 && d.mapping.surface.slope_y==0 && !d.mapping.parallax);
    in.cover_check=[&](const ex::RegisteredMapping& m){return ex::MappingCoverCheck{is_position(m),true};};   // the estimate's mappings leave the seam outside
    d=ex::SelectGeometryLevel(in);
    CHECK(d.level==ex::GeometryLevel::confirmed && d.reasons.empty() && !d.estimate_hit);
    CHECK(SameBits(d.mapping.pose,kPositionPose) && d.mapping.surface.h0_mm==1 && d.mapping.surface.slope_x==0.002 && d.mapping.surface.slope_y==0 && !d.mapping.parallax);
    CHECK(d.applied.pose && d.applied.surface && !d.applied.parallax && !d.beyond_envelope_applied);
    in.cover_check=[&](const ex::RegisteredMapping& m){return ex::MappingCoverCheck{at_base(m),true};};       // only the condition's own mapping is covered
    d=ex::SelectGeometryLevel(in);
    CHECK(d.level==ex::GeometryLevel::g4 && d.reasons==std::vector<std::string>{"seam-outside-overlap-at-level"} && !d.estimate_hit && !d.applied.pose);
    in.cover_check=[&](const ex::RegisteredMapping& m){return ex::MappingCoverCheck{true,!is_position(m)};};   // the position's output edge is not covered
    d=ex::SelectGeometryLevel(in);
    CHECK(d.level==ex::GeometryLevel::g4 && d.reasons==std::vector<std::string>{"output-uncovered-at-level"} && d.estimate_hit);   // the estimate is not used instead
    in.cover_check=[&](const ex::RegisteredMapping& m){return ex::MappingCoverCheck{true,!(is_position(m) || SameBits(m.pose,estimate))};};
    d=ex::SelectGeometryLevel(in);
    CHECK(d.level==ex::GeometryLevel::g4 && d.reasons==std::vector<std::string>{"output-uncovered-at-level"} && !d.estimate_hit);
    in.cover_check=CoverAll();
    // Whatever its source, a position at the same place decides the same (the estimate hits, or not).
    for(const bool hits:{true,false}){
        if(!hits)in.cover_check=[&](const ex::RegisteredMapping& m){return ex::MappingCoverCheck{is_position(m) || at_base(m),true};};
        in.confirmed_position=&hand_position;
        const auto by_hand=ex::SelectGeometryLevel(in);
        CHECK(by_hand.level==ex::GeometryLevel::confirmed && by_hand.estimate_hit.has_value()==hits);
        for(const auto source:{ex::ConfirmedPositionSource::auto_start,ex::ConfirmedPositionSource::auto_button,ex::ConfirmedPositionSource::after_capture}){
            const auto automatic=Position(source,kPositionPose,ex::SurfacePlane{1,0.002,0});
            in.confirmed_position=&automatic;
            CHECK(same_decision(ex::SelectGeometryLevel(in),by_hand));
        }
        in.cover_check=CoverAll();
    }
    in.confirmed_position=&auto_position;
    // Out of range without applyBeyondEnvelope: the estimate is no candidate, the position is the level (scene (a) of the ADR).
    auto far=r.registration.registration;far.pose.rz_deg=base.rz_deg+2.5;in.registration=&far;in.lines=&strict;
    d=ex::SelectGeometryLevel(in);
    CHECK(d.level==ex::GeometryLevel::confirmed && d.reasons.empty() && !d.estimate_hit && !d.beyond_envelope_applied);
    in.confirmed_position=nullptr;
    CHECK(ex::SelectGeometryLevel(in).level==ex::GeometryLevel::g4);   // without the position it is G4, as before
    // A position that is itself beyond a range is used only when the condition applies what is beyond a range (as the estimate is): refused without
    // applyBeyondEnvelope, whatever its source, and applied with it, saying so. A position set by hand is never beyond the pose envelope.
    auto beyond_pose=base;beyond_pose.tx_mm+=12;
    const auto beyond=Position(ex::ConfirmedPositionSource::auto_start,beyond_pose);
    in.confirmed_position=&beyond;
    CHECK(Throws([&]{(void)ex::SelectGeometryLevel(in);}));          // strict lines
    in.registration=&untrusted;in.coarse_shift.reset();in.lines=&lines;      // no estimate stands in the way
    d=ex::SelectGeometryLevel(in);
    CHECK(d.level==ex::GeometryLevel::confirmed && d.beyond_envelope_applied && SameBits(d.mapping.pose,beyond_pose));
    const auto beyond_hand=Position(ex::ConfirmedPositionSource::manual,beyond_pose);
    in.confirmed_position=&beyond_hand;
    CHECK(Throws([&]{(void)ex::SelectGeometryLevel(in);}));          // even with applyBeyondEnvelope: a step past the range is refused
    in.lines=&strict;CHECK(Throws([&]{(void)ex::SelectGeometryLevel(in);}));
    for(const auto edge:{base.tx_mm+10.0,base.tx_mm-10.0}){            // exactly at the limit is inside
        auto at_edge=base;at_edge.tx_mm=edge;
        const auto hand_edge=Position(ex::ConfirmedPositionSource::manual,at_edge);
        in.confirmed_position=&hand_edge;in.lines=&strict;
        CHECK(ex::SelectGeometryLevel(in).level==ex::GeometryLevel::confirmed);
    }
    auto rotated=base;rotated.rz_deg+=2.0001;                          // a component of the pose that is not the position
    const auto hand_rotated=Position(ex::ConfirmedPositionSource::manual,rotated);
    in.confirmed_position=&hand_rotated;in.lines=&lines;CHECK(Throws([&]{(void)ex::SelectGeometryLevel(in);}));
    // The paper surface's range is not read for a position set by hand: a pose that is inside with a surface that is outside is the level when the condition applies it.
    const auto hand_surface=Position(ex::ConfirmedPositionSource::manual,kPositionPose,ex::SurfacePlane{45,0.002,0});
    in.confirmed_position=&hand_surface;in.lines=&lines;
    d=ex::SelectGeometryLevel(in);
    CHECK(d.level==ex::GeometryLevel::confirmed && d.beyond_envelope_applied);
    in.lines=&strict;CHECK(Throws([&]{(void)ex::SelectGeometryLevel(in);}));
    // A position of the source "fixed-condition" is the condition's own, so one that is not is refused.
    const auto fixed_moved=Position(ex::ConfirmedPositionSource::fixed_condition,kPositionPose);
    in.confirmed_position=&fixed_moved;in.lines=&lines;CHECK(Throws([&]{(void)ex::SelectGeometryLevel(in);}));
    in.registration=&r.registration.registration;in.lines=&lines;
    // Not trusted, with a coarse shift: the position, never G3.
    in.registration=&untrusted;in.coarse_shift=ex::UniformShift{3,0.5,-0.25};in.confirmed_position=&auto_position;
    d=ex::SelectGeometryLevel(in);
    CHECK(d.level==ex::GeometryLevel::confirmed && d.reasons.empty() && !d.estimate_hit);
    in.confirmed_position=nullptr;CHECK(ex::SelectGeometryLevel(in).level==ex::GeometryLevel::g3);
    in.registration=&r.registration.registration;in.coarse_shift.reset();
    // A hand position: the position, then G4; G1 and G2 are only checked (estimate_hit), never the level and never in the reasons.
    in.confirmed_position=&hand_position;
    d=ex::SelectGeometryLevel(in);
    CHECK(d.level==ex::GeometryLevel::confirmed && d.reasons.empty() && d.estimate_hit && SameBits(d.mapping.pose,kPositionPose) && !d.mapping.parallax);
    CHECK(SameBits(d.estimate_hit->pose,estimate) && d.estimate_hit->surface.h0_mm==none.mapping.surface.h0_mm && !d.estimate_hit->parallax);
    in.cover_check=[&](const ex::RegisteredMapping& m){return ex::MappingCoverCheck{is_position(m),true};};      // the estimate does not pass the check
    d=ex::SelectGeometryLevel(in);
    CHECK(d.level==ex::GeometryLevel::confirmed && d.reasons.empty() && !d.estimate_hit);
    in.cover_check=[&](const ex::RegisteredMapping& m){return ex::MappingCoverCheck{!is_position(m),true};};     // the position does not pass it (scene (c) of the ADR)
    d=ex::SelectGeometryLevel(in);
    CHECK(d.level==ex::GeometryLevel::g4 && d.reasons==std::vector<std::string>{"seam-outside-overlap-at-level"} && d.estimate_hit && SameBits(d.mapping.pose,base));
    in.cover_check=[&](const ex::RegisteredMapping& m){return ex::MappingCoverCheck{at_base(m),true};};
    d=ex::SelectGeometryLevel(in);
    CHECK(d.level==ex::GeometryLevel::g4 && d.reasons.size()==1 && !d.estimate_hit);
    in.cover_check=CoverAll();
    // The estimate is not trusted: a hand position is still the level.
    in.registration=&untrusted;d=ex::SelectGeometryLevel(in);
    CHECK(d.level==ex::GeometryLevel::confirmed && !d.estimate_hit);
    in.registration=&r.registration.registration;
    // A position a report cannot carry is a programming error here too.
    auto bad=auto_position;bad.mapping.pose.rz_deg=std::nan("");in.confirmed_position=&bad;
    CHECK(Throws([&]{(void)ex::SelectGeometryLevel(in);}));
    bad=auto_position;bad.mapping.parallax=ex::ParallaxProfile{};CHECK(Throws([&]{(void)ex::SelectGeometryLevel(in);}));
}

// The report v9: the writer, the reader, what v8 keeps, and the derived warnings.
void ConfirmedReport(){
    std::cout<<"report v9\n";
    // 1. A position the capture drew with: automatic (from the live view) and by hand. The numbers come back bit for bit.
    {
        const auto position=Position(ex::ConfirmedPositionSource::auto_button,kPositionPose,ex::SurfacePlane{1,0.0078125,-0.00390625});
        const auto r=WithPosition(ex::GeometryLevel::confirmed,position,true);
        const auto text=ReportTextV9(r);
        CHECK(Reads(text));
        const auto back=ex::ReadFixedCompositeRegistrationReport(text,kHash);
        CHECK(ReportTextV9(back)==text && back.registration.level.level==ex::GeometryLevel::confirmed);
        CHECK(back.registration.confirmed_position && back.registration.confirmed_check && back.registration.confirmed_check->used && !back.registration.confirmed_check->seam_difference_px);
        const auto& q=*back.registration.confirmed_position;
        CHECK(q.source==ex::ConfirmedPositionSource::auto_button && q.serial==9 && !q.base_source && !q.manual_entered && q.condition_sha256==position.condition_sha256);
        CHECK(SameBits(q.mapping.pose,position.mapping.pose) && q.mapping.surface.h0_mm==1 && q.mapping.surface.slope_x==0.0078125 && q.mapping.surface.slope_y==-0.00390625);
        CHECK(SameBits(back.registration.level.mapping.pose,position.mapping.pose) && !back.registration.level.mapping.parallax);
        CHECK(text.find("\"confirmedPosition\":{\"referenceCamera\":\"CAM-A\",\"targetCamera\":\"CAM-B\",\"serial\":9,\"source\":\"auto-button\",\"baseSource\":null,\"conditionSha256\":\""+fx::Hex64('7')+"\",\"pose\":{")!=std::string::npos);
        CHECK(text.find(",\"manualEntered\":null},\"confirmedPositionCheck\":{\"used\":true,\"seamDifferencePx\":null},\"geometryLevel\":{\"level\":\"confirmed\"")!=std::string::npos);
        // The derived flags of the level: the position's pose is applied, the surface (not zero) is applied, no layer 2, and the estimate is not what was applied.
        CHECK(r.registration.level.applied.pose && r.registration.level.applied.surface && !r.registration.level.applied.parallax && !r.registration.surface.applied);
        CHECK(text.find("\"registration\":{")!=std::string::npos && !r.registration.registration.exceeded.size());
        CHECK(FindWarning(r.warnings,ex::WarningCode::position_from_live) && !FindWarning(r.warnings,ex::WarningCode::position_by_hand) && !FindWarning(r.warnings,ex::WarningCode::estimate_beyond_envelope));
        CHECK(Throws([&]{(void)ex::FixedCompositeRegistrationJson(r);}));   // a v8 text has no place for it
        // The other report of the same record is the v8 reader's refusal: the schema says which reader reads it.
        auto as_v8=text;as_v8.replace(as_v8.find("v9"),2,"v8");CHECK(!Reads(as_v8));
        auto as_v10=text;as_v10.replace(as_v10.find("v9"),2,"v10");CHECK(!Reads(as_v10));
    }
    {
        const auto position=Position(ex::ConfirmedPositionSource::manual,kPositionPose);
        const auto r=WithPosition(ex::GeometryLevel::confirmed,position,true,1.5);
        const auto text=ReportTextV9(r);
        CHECK(Reads(text));
        const auto back=ex::ReadFixedCompositeRegistrationReport(text,kHash);
        CHECK(ReportTextV9(back)==text);
        const auto& q=*back.registration.confirmed_position;
        const ex::HandCounts entered{12,-4,4};
        CHECK(q.source==ex::ConfirmedPositionSource::manual && q.base_source==ex::ConfirmedPositionSource::auto_button && q.manual_entered && *q.manual_entered==entered);
        CHECK(back.registration.confirmed_check->seam_difference_px==1.5);
        CHECK(text.find("\"baseSource\":\"auto-button\"")!=std::string::npos &&
            text.find("\"manualEntered\":{\"seamDxPx\":12,\"seamDyPx\":-4,\"rotationDeg\":0.20000000000000001}},\"confirmedPositionCheck\":{\"used\":true,\"seamDifferencePx\":1.5}")!=std::string::npos);
        CHECK(FindWarning(r.warnings,ex::WarningCode::position_by_hand) && !FindWarning(r.warnings,ex::WarningCode::position_from_live));
        // The warning is a notice with no amount, whose component is the position's.
        const auto* w=FindWarning(r.warnings,ex::WarningCode::position_by_hand);
        CHECK(w->warning_class==ex::WarningClass::notice && w->component==ex::WarningComponent::confirmed_position && w->value==0 && !w->limit && w->unit==ex::WarningUnit::rows &&
            w->remedy==ex::Remedy::none && w->applied && w->interpretations.empty() && !w->rows_px && !w->rows_mm && w->source==ex::WarningSource::condition);
        // Tampered texts (each token is unique in the text).
        const auto changed=[&](const std::string& from,const std::string& to){
            const auto at=text.find(from);
            if(at==std::string::npos || text.find(from,at+1)!=std::string::npos){Check(false,("token not unique: "+from).c_str(),__LINE__);return text;}
            auto t=text;t.replace(at,from.size(),to);return t;
        };
        const auto rejected=[&](const std::string& from,const std::string& to,int line){
            const bool ok=!Reads(changed(from,to));
            if(!ok)std::cerr<<"  accepted a changed report: "<<from<<" -> "<<to<<'\n';
            Check(ok,"a changed v9 report is refused",line);
        };
        // A whole pixel that is not a multiple of 4 px is an amount too (the smallest step is 1 px), and it is written back as it was read.
        for(const auto& [from,to,counts]:std::vector<std::tuple<std::string,std::string,ex::HandCounts>>{
                {"\"seamDxPx\":12","\"seamDxPx\":13",{13,-4,4}},{"\"seamDyPx\":-4","\"seamDyPx\":-1",{12,-1,4}}}){
            const auto one_px=changed(from,to);
            const bool reads=Reads(one_px);
            CHECK(reads);
            if(!reads)continue;
            const auto read=ex::ReadFixedCompositeRegistrationReport(one_px,kHash);
            CHECK(read.registration.confirmed_position->manual_entered==std::optional<ex::HandCounts>(counts) && ReportTextV9(read)==one_px);
        }
#define REJECTED9(a,b) rejected(a,b,__LINE__)
        REJECTED9("\"referenceCamera\":\"CAM-A\"","\"referenceCamera\":\"CAM-B\"");
        REJECTED9("\"targetCamera\":\"CAM-B\"","\"targetCamera\":\"CAM-A\"");
        REJECTED9("\"source\":\"manual\"","\"source\":\"manually\"");
        REJECTED9("\"source\":\"manual\"","\"source\":\"auto-button\"");                    // an amount and a base without a hand step
        REJECTED9("\"baseSource\":\"auto-button\"","\"baseSource\":\"manual\"");
        REJECTED9("\"baseSource\":\"auto-button\"","\"baseSource\":null");
        // The amounts are whole counts: 1 px along the seam and across it, 0.05 degrees. Parts of a pixel and a turn that is no multiple of 0.05 are refused.
        REJECTED9("\"seamDxPx\":12","\"seamDxPx\":12.5");
        REJECTED9("\"seamDyPx\":-4","\"seamDyPx\":-4.5");
        REJECTED9("\"rotationDeg\":0.20000000000000001","\"rotationDeg\":0.20000000000000002");
        REJECTED9("\"rotationDeg\":0.20000000000000001","\"rotationDeg\":0.070000000000000007");
        REJECTED9("\"manualEntered\":{\"seamDxPx\":12,\"seamDyPx\":-4,\"rotationDeg\":0.20000000000000001}","\"manualEntered\":null");
        REJECTED9("\"manualEntered\":{\"seamDxPx\":12,","\"manualEntered\":{\"extra\":1,\"seamDxPx\":12,");
        REJECTED9("\"used\":true","\"used\":false");
        REJECTED9("\"seamDifferencePx\":1.5","\"seamDifferencePx\":-1.5");
        REJECTED9("\"serial\":9","\"serial\":9.5");
        REJECTED9("\"serial\":9","\"serial\":-9");
        REJECTED9("\"confirmedPositionCheck\":{\"used\":true,","\"confirmedPositionCheck\":{\"extra\":1,\"used\":true,");
        REJECTED9("\"conditionSha256\":\""+fx::Hex64('7')+"\"","\"conditionSha256\":\""+fx::Hex64('8')+"\"");   // the level confirmed needs this condition's position
        REJECTED9("\"conditionSha256\":\""+fx::Hex64('7')+"\"","\"conditionSha256\":\"abc\"");
        REJECTED9("\"referenceCamera\":\"CAM-A\",","");                                  // a missing member
        REJECTED9("\"code\":\"position-by-hand\"","\"code\":\"position-by-foot\"");
        REJECTED9("\"code\":\"position-by-hand\"","\"code\":\"position-from-live\"");     // not what is derived
        REJECTED9("\"component\":\"confirmed-position\"","\"component\":\"placement\"");
        // The position of the level's mapping is the position, bit for bit: a position in the report that is another one is refused although the rest agrees.
        REJECTED9("\"conditionSha256\":\""+fx::Hex64('7')+"\",\"pose\":{\"rxDeg\":0.14999999999999999,","\"conditionSha256\":\""+fx::Hex64('7')+"\",\"pose\":{\"rxDeg\":0.15000000000000002,");
#undef REJECTED9
        // The writer will not write a record whose position is not what the level used.
        auto other=r;other.registration.level.mapping.pose.rx_deg=std::nextafter(other.registration.level.mapping.pose.rx_deg,1.0);
        ex::DeriveSavedFixedCompositeRegistration(other,kHash);
        CHECK(Throws([&]{(void)ex::FixedCompositeRegistrationJson(other,ex::RegistrationReportFormat::v9);}));
    }
    // 2. A record without a position is the v8 record: the v9 text is the v8 text with the schema, the two members as null, and nothing else.
    {
        for(const auto level:{ex::GeometryLevel::g1,ex::GeometryLevel::g2,ex::GeometryLevel::g3,ex::GeometryLevel::g4}){
            const auto r=Record(level);
            const auto v8=ex::FixedCompositeRegistrationJson(r),v9=ex::FixedCompositeRegistrationJson(r,ex::RegistrationReportFormat::v9);
            const std::string marker=",\"geometryLevel\":{",inserted=",\"confirmedPosition\":null,\"confirmedPositionCheck\":null";
            const auto at=v8.find(marker);
            CHECK(at!=std::string::npos && v8.find(marker,at+1)==std::string::npos);
            auto expected=v8;expected.insert(at,inserted);
            CHECK(v9==expected && Reads(ReportTextV9(r)) && Reads(ReportText(r)));
            // The two texts are read as what they are: the same record, whatever the version.
            const auto from8=ex::ReadFixedCompositeRegistrationReport(ReportText(r),kHash),from9=ex::ReadFixedCompositeRegistrationReport(ReportTextV9(r),kHash);
            CHECK(ex::FixedCompositeRegistrationJson(from8)==v8 && ex::FixedCompositeRegistrationJson(from9)==v8 && !from9.registration.confirmed_position && !from9.registration.confirmed_check);
            CHECK(ex::RegistrationWarningsJson(from8.warnings)==ex::RegistrationWarningsJson(from9.warnings));
        }
    }
    // 3. A v8 text read by the v9 reader as v9 is missing the two members; a v9 text read as v8 has two more. A v8 text that already holds a v9 code is refused.
    {
        const auto r=Record(ex::GeometryLevel::g2);
        auto v8_as_v9=ReportText(r);v8_as_v9.replace(v8_as_v9.find("v8"),2,"v9");CHECK(!Reads(v8_as_v9));
        auto v9_as_v8=ReportTextV9(r);v9_as_v8.replace(v9_as_v8.find("v9"),2,"v8");CHECK(!Reads(v9_as_v8));
        auto code=ReportText(r);const auto at=code.find("\"code\":\"geometry-level\"");CHECK(at!=std::string::npos);
        code.replace(at,std::string("\"code\":\"geometry-level\"").size(),"\"code\":\"position-by-hand\"");CHECK(!Reads(code));
    }
    // 4. What a record may and may not say about the position (the writer refuses; the reader refuses the same).
    {
        const cr::PoseParameters base{0.05,0,0,0.5,0,0};
        const auto auto_p=Position(ex::ConfirmedPositionSource::auto_button,kPositionPose),hand_p=Position(ex::ConfirmedPositionSource::manual,kPositionPose);
        const auto other_sha=Position(ex::ConfirmedPositionSource::auto_button,kPositionPose,{},fx::Hex64('8'));
        const auto condition_p=Position(ex::ConfirmedPositionSource::auto_button,base);
        const auto refused=[&](const ex::SavedFixedCompositeRegistration& r){return Throws([&]{(void)ex::FixedCompositeRegistrationJson(r,ex::RegistrationReportFormat::v9);});};
        // Allowed.
        CHECK(!refused(WithPosition(ex::GeometryLevel::g1,auto_p,false,0.5)) && !refused(WithPosition(ex::GeometryLevel::g2,auto_p,false)) && !refused(WithPosition(ex::GeometryLevel::g4,auto_p,false)));
        CHECK(!refused(WithPosition(ex::GeometryLevel::g4,hand_p,false)) && !refused(WithPosition(ex::GeometryLevel::g2,other_sha,false)) && !refused(WithPosition(ex::GeometryLevel::g3,condition_p,false)));
        CHECK(!refused(WithPosition(ex::GeometryLevel::g1,condition_p,false,0.25)) && !refused(WithPosition(ex::GeometryLevel::g3,other_sha,false)));
        CHECK(Reads(ReportTextV9(WithPosition(ex::GeometryLevel::g4,hand_p,false))) && Reads(ReportTextV9(WithPosition(ex::GeometryLevel::g1,auto_p,false,0.5))));
        // Refused: used and the level disagree, the level confirmed for another condition's or the condition's own position, a hand position at G1/G2/G3, G3 with a position.
        CHECK(refused(WithPosition(ex::GeometryLevel::g1,auto_p,true)));
        CHECK(refused(WithPosition(ex::GeometryLevel::confirmed,auto_p,false)));
        CHECK(refused(WithPosition(ex::GeometryLevel::confirmed,other_sha,true)));
        CHECK(refused(WithPosition(ex::GeometryLevel::confirmed,condition_p,true)));
        CHECK(refused(WithPosition(ex::GeometryLevel::g1,hand_p,false)) && refused(WithPosition(ex::GeometryLevel::g2,hand_p,false)) && refused(WithPosition(ex::GeometryLevel::g3,hand_p,false)));
        CHECK(refused(WithPosition(ex::GeometryLevel::g3,auto_p,false)));
        CHECK(refused(WithPosition(ex::GeometryLevel::g4,auto_p,false,0.5)));          // no estimate that was usable: no difference to it
        CHECK(refused(WithPosition(ex::GeometryLevel::g1,other_sha,false,0.5)));       // another condition's position is not compared
        CHECK(refused(WithPosition(ex::GeometryLevel::g1,auto_p,false,-0.5)) && refused(WithPosition(ex::GeometryLevel::g1,auto_p,false,std::nan(""))));
        auto fixed_but_not=Position(ex::ConfirmedPositionSource::fixed_condition,kPositionPose);
        CHECK(refused(WithPosition(ex::GeometryLevel::g2,fixed_but_not,false)));       // "fixed-condition" is the condition's own position
        // The ranges: a position set by hand with its pose outside the envelope, and a position beyond a range that the condition does not apply, are refused
        // at any level; the same positions of another condition are only recorded.
        auto far_pose=kPositionPose;far_pose.tx_mm=Record(ex::GeometryLevel::g2).base_pose.tx_mm+12;
        const auto far_hand=Position(ex::ConfirmedPositionSource::manual,far_pose),far_auto=Position(ex::ConfirmedPositionSource::auto_button,far_pose);
        CHECK(refused(WithPosition(ex::GeometryLevel::confirmed,far_hand,true)) && refused(WithPosition(ex::GeometryLevel::g4,far_hand,false)));
        CHECK(!refused(WithPosition(ex::GeometryLevel::confirmed,far_auto,true)));     // the condition applies what is beyond a range
        auto no_apply=WithPosition(ex::GeometryLevel::confirmed,far_auto,true);no_apply.limits.apply_beyond_envelope=false;
        CHECK(refused(no_apply));
        auto no_apply_g4=WithPosition(ex::GeometryLevel::g4,far_auto,false);no_apply_g4.limits.apply_beyond_envelope=false;
        CHECK(refused(no_apply_g4));
        auto other_far=Position(ex::ConfirmedPositionSource::manual,far_pose,{},fx::Hex64('8'));
        CHECK(!refused(WithPosition(ex::GeometryLevel::g4,other_far,false)));
        // A check without a position, a position without a check, the level confirmed without either.
        auto lone=Record(ex::GeometryLevel::g2);lone.registration.confirmed_check=ex::ConfirmedPositionCheck{false,std::nullopt};CHECK(refused(lone));
        auto bare=WithPosition(ex::GeometryLevel::g2,auto_p,false);bare.registration.confirmed_check.reset();CHECK(refused(bare));
        auto empty=Record(ex::GeometryLevel::g2);empty.registration.level.level=ex::GeometryLevel::confirmed;ex::DeriveSavedFixedCompositeRegistration(empty,kHash);CHECK(refused(empty));
    }
    // 5. The fixture builder's text has the v9 shape: the reader reaches the derived fields (and stops there: the fixture does not derive them).
    {
        const auto message=[](const std::string& text){
            try{(void)ex::ReadFixedCompositeRegistrationReport(text,kHash);}catch(const std::invalid_argument& error){return std::string(error.what());}
            return std::string("accepted");
        };
        CHECK(message(fx::ReportV9Text()).rfind("report v9: derived fields",0)==0);
        fx::ReportV8Options o;
        o.level="confirmed";o.mapping_pose=fx::Pose{0.25,-0.125,0.0625,1.5,-0.5,0.25};o.mapping_plane=std::array<double,3>{1,0.0078125,-0.00390625};
        o.level_applied_surface=true;o.pose_applied=false;o.surface_applied=false;
        o.confirmed_position=fx::ReportV8Options::ConfirmedPositionSpec{};
        o.confirmed_check=fx::ReportV8Options::ConfirmedCheckSpec{true,std::nullopt};
        CHECK(message(fx::ReportV9Text(o)).rfind("report v9: derived fields",0)==0);
        o.confirmed_position->source="manual";o.confirmed_position->base_source="after-capture";o.confirmed_position->manual_entered=std::array<double,3>{-12,4,-0.20000000000000001};
        o.confirmed_check=fx::ReportV8Options::ConfirmedCheckSpec{true,2.5};
        CHECK(message(fx::ReportV9Text(o)).rfind("report v9: derived fields",0)==0);
        o.confirmed_position->manual_entered=std::array<double,3>{-11.5,4,-0.2};   // not whole counts (a count is 1 px)
        CHECK(message(fx::ReportV9Text(o)).rfind("report v9: position hand amounts",0)==0);
        o.confirmed_position->manual_entered=std::array<double,3>{-12,4,-0.20000000000000001};
    }
}

// The warnings a record derives for the level confirmed: the pose and surface components are the position's, the notices say whose position it is.
void ConfirmedWarnings(){
    std::cout<<"warnings with a confirmed position\n";
    const cr::PoseParameters base=Record(ex::GeometryLevel::g2).base_pose;
    // Within the ranges: no component warning, only the notice.
    {
        const auto r=WithPosition(ex::GeometryLevel::confirmed,Position(ex::ConfirmedPositionSource::auto_start,kPositionPose),true);
        CHECK(!HasCode(r.warnings,ex::WarningCode::camera_position) && !HasCode(r.warnings,ex::WarningCode::surface_height) && FindWarning(r.warnings,ex::WarningCode::position_from_live));
        CHECK(HasCode(r.warnings,ex::WarningCode::geometry_level) && !r.registration.level.beyond_envelope_applied && r.assessment.state!=ex::AssessmentState::outside_criteria);
    }
    // The position beyond its ranges (an automatic one, which the condition applies): its own components are warned about, applied, from p_b; the level
    // says it applied a beyond-range amount.
    {
        auto pose=kPositionPose;pose.tx_mm=base.tx_mm+12;pose.rz_deg=base.rz_deg+2.5;
        const ex::SurfacePlane plane{45,0.2,0};
        const auto r=WithPosition(ex::GeometryLevel::confirmed,Position(ex::ConfirmedPositionSource::auto_start,pose,plane),true);
        const auto* position=FindWarning(r.warnings,ex::WarningCode::camera_position);
        const auto* rotation=FindWarning(r.warnings,ex::WarningCode::camera_rotation);
        const auto* height=FindWarning(r.warnings,ex::WarningCode::surface_height);
        const auto* tilt=FindWarning(r.warnings,ex::WarningCode::surface_tilt);
        CHECK(position && rotation && height && tilt && !HasCode(r.warnings,ex::WarningCode::camera_tilt) && !HasCode(r.warnings,ex::WarningCode::camera_height));
        if(position && rotation && height && tilt){
            CHECK(position->warning_class==ex::WarningClass::exceeded && position->applied && position->value==std::hypot(pose.tx_mm-base.tx_mm,pose.ty_mm-base.ty_mm) && position->limit==10.0);
            CHECK(rotation->applied && rotation->value==std::abs(pose.rz_deg-base.rz_deg) && rotation->limit==2.0);
            CHECK(height->applied && height->value==45 && height->limit==40.0 && height->remedy==ex::Remedy::place_drawing_again);
            const double expected_tilt=std::atan(0.2)*180.0/3.14159265358979323846;
            CHECK(tilt->applied && std::abs(tilt->value-expected_tilt)<1e-12 && tilt->limit==8.0);
        }
        CHECK(r.registration.level.beyond_envelope_applied && r.assessment.state==ex::AssessmentState::outside_criteria);
        CHECK(FindWarning(r.warnings,ex::WarningCode::position_from_live) && Reads(ReportTextV9(r)));
        // The same position by hand is a position that a report cannot carry as the level: the pose is outside the envelope, and a step past it is refused.
        CHECK(Throws([&]{(void)ReportTextV9(WithPosition(ex::GeometryLevel::confirmed,Position(ex::ConfirmedPositionSource::manual,pose,plane),true));}));
        // In the order of the codes: the pose warnings, the surface warnings, ... and the notices of the position last.
        std::size_t last=0;bool ordered=true;
        for(const auto& w:r.warnings){const auto i=static_cast<std::size_t>(w.code);ordered=ordered && i>=last;last=i;}
        CHECK(ordered && static_cast<int>(ex::WarningCode::position_by_hand)>static_cast<int>(ex::WarningCode::time_budget));
    }
    // A position set by hand has its pose inside the envelope; only its paper surface can be beyond a range (which the condition applies): the surface's
    // components are warned about, the pose's are not.
    {
        const ex::SurfacePlane plane{45,0.2,0};
        const auto r=WithPosition(ex::GeometryLevel::confirmed,Position(ex::ConfirmedPositionSource::manual,kPositionPose,plane),true);
        CHECK(FindWarning(r.warnings,ex::WarningCode::surface_height) && FindWarning(r.warnings,ex::WarningCode::surface_tilt) && !HasCode(r.warnings,ex::WarningCode::camera_position));
        CHECK(r.registration.level.beyond_envelope_applied && FindWarning(r.warnings,ex::WarningCode::position_by_hand) && Reads(ReportTextV9(r)));
        // The condition that does not apply what is beyond a range refuses it.
        auto strict=r;strict.limits.apply_beyond_envelope=false;
        CHECK(Throws([&]{(void)ReportTextV9(strict);}));
    }
    // A trusted estimate beyond its range that was not applied: the notice that the camera may have moved, with the components that exceeded.
    {
        auto r=Record(ex::GeometryLevel::g2);
        r.registration.registration.pose.rz_deg=r.base_pose.rz_deg+2.5;
        r.registration.registration.pose.tx_mm=r.base_pose.tx_mm+11;
        r.registration.confirmed_position=Position(ex::ConfirmedPositionSource::auto_button,kPositionPose);
        r.registration.confirmed_check=ex::ConfirmedPositionCheck{true,std::nullopt};
        r.registration.level.level=ex::GeometryLevel::confirmed;r.registration.level.mapping=ex::ConfirmedMappingOf(*r.registration.confirmed_position);
        ex::DeriveSavedFixedCompositeRegistration(r,kHash);
        const auto* beyond=FindWarning(r.warnings,ex::WarningCode::estimate_beyond_envelope);
        CHECK(beyond && beyond->warning_class==ex::WarningClass::unverified && beyond->component==ex::WarningComponent::confirmed_position && beyond->remedy==ex::Remedy::check_camera_mount &&
            !beyond->applied && beyond->value==0 && !beyond->limit);
        if(beyond)CHECK(beyond->interpretations==std::vector<std::string>({"camera-position","camera-rotation"}));
        // The photographs say that the setup moved while the picture shows the live view position: the assessment is not "within criteria", whatever the gate says.
        CHECK(r.registration.gate.state==rg::GateState::pass && r.assessment.state==ex::AssessmentState::not_judged && r.assessment.exceeded.empty() &&
            r.assessment.unverified==std::vector<ex::WarningCode>{ex::WarningCode::estimate_beyond_envelope});
        {
            // The paper plane that the estimate found beyond its range is said as well (it is not left out of the notice), and alone it gives the same assessment.
            auto plane=Record(ex::GeometryLevel::g2);
            plane.registration.surface.state=ex::SurfaceState::estimated;plane.registration.surface.plane={45,0.2,0};plane.registration.surface.tilt_deg=std::atan(0.2)*180.0/3.14159265358979323846;
            plane.registration.confirmed_position=Position(ex::ConfirmedPositionSource::auto_button,kPositionPose);
            plane.registration.confirmed_check=ex::ConfirmedPositionCheck{true,std::nullopt};
            plane.registration.level.level=ex::GeometryLevel::confirmed;plane.registration.level.mapping=ex::ConfirmedMappingOf(*plane.registration.confirmed_position);
            ex::DeriveSavedFixedCompositeRegistration(plane,kHash);
            const auto* named=FindWarning(plane.warnings,ex::WarningCode::estimate_beyond_envelope);
            CHECK(named && named->warning_class==ex::WarningClass::unverified && named->interpretations==std::vector<std::string>({"surface-height","surface-tilt"}));
            CHECK(plane.assessment.state==ex::AssessmentState::not_judged && Reads(ReportTextV9(plane)));
            // A plane that is within its range says nothing.
            plane.registration.surface.plane={1,0.01,0};plane.registration.surface.tilt_deg=0.5;
            ex::DeriveSavedFixedCompositeRegistration(plane,kHash);
            CHECK(!HasCode(plane.warnings,ex::WarningCode::estimate_beyond_envelope));
        }
        // The estimate's own components are not warned about (it was not applied; the position's components are within).
        CHECK(!HasCode(r.warnings,ex::WarningCode::camera_position) && !HasCode(r.warnings,ex::WarningCode::camera_rotation) && FindWarning(r.warnings,ex::WarningCode::position_from_live));
        CHECK(Reads(ReportTextV9(r)));
        // The same estimate at a level that applies it (G2, with a position that was not used): the estimate's components are warned about, as at G2 always, and no notice of the position.
        auto g2=r;g2.registration.level.level=ex::GeometryLevel::g2;g2.registration.level.mapping={g2.registration.registration.pose,g2.registration.surface.plane,std::nullopt};
        g2.registration.confirmed_check=ex::ConfirmedPositionCheck{false,0.75};
        ex::DeriveSavedFixedCompositeRegistration(g2,kHash);
        CHECK(HasCode(g2.warnings,ex::WarningCode::camera_position) && HasCode(g2.warnings,ex::WarningCode::camera_rotation));
        CHECK(!HasCode(g2.warnings,ex::WarningCode::estimate_beyond_envelope) && !HasCode(g2.warnings,ex::WarningCode::position_from_live) && !HasCode(g2.warnings,ex::WarningCode::position_by_hand));
        CHECK(Reads(ReportTextV9(g2)));
        // An estimate that is not trusted says nothing about the camera.
        auto untrusted=r;untrusted.registration.registration.state=cr::RegistrationState::undetermined;ex::DeriveSavedFixedCompositeRegistration(untrusted,kHash);
        CHECK(!HasCode(untrusted.warnings,ex::WarningCode::estimate_beyond_envelope) && FindWarning(untrusted.warnings,ex::WarningCode::position_from_live));
    }
    // A hand position at G4 (the cheap check refused it): no notice of the position; the record says it only with the position and its check.
    {
        const auto r=WithPosition(ex::GeometryLevel::g4,Position(ex::ConfirmedPositionSource::manual,kPositionPose),false);
        CHECK(!HasCode(r.warnings,ex::WarningCode::position_by_hand) && !HasCode(r.warnings,ex::WarningCode::position_from_live) && HasCode(r.warnings,ex::WarningCode::geometry_level));
    }
}

// The composite with a confirmed position on a real rig (the estimator, layer 2, the level and the render are the capture path's own).
void ConfirmedCapture(){
    std::cout<<"capture path with a confirmed position\n";
    const rig::Rig g;
    const auto a=rig::Raw(g.a,false),b=rig::Raw(g.b,false);
    const std::string sha=fx::Hex64('7');
    auto request=Request(g,a,b,4);
    request.condition_sha256=sha;
    const std::uint32_t seam=request.estimator.geometry.seam_column;
    const auto render_with=[&](const ex::RegisteredMapping& m,const render::BgrImage& ia,const render::BgrImage& ib,std::uint32_t seam_column){
        return ex::RenderMappedFixedSeam(ia,ib,ex::RegisteredDocumentMappedFixedSeamInput(g.parameters,m,seam_column),seam_column,ex::kSeamBlendDesign,ex::kColorMatchFeathered,4).image.bgr;
    };
    const cr::PoseParameters position_pose{0.05,-0.04,0.2,0.4,-0.2,0.1};
    const ex::SurfacePlane position_plane{0.5,0.001,0};
    // The plane of a position the capture writes into a v10 record, which carries no slope across the width.
    const ex::SurfacePlane level_position_plane{0.5,0.0,0};
    const auto with=[&](const std::optional<ex::ConfirmedPosition>& p){auto q=request;q.confirmed_position=p;return q;};
    // The capture without a position: the estimate is trusted, G1.
    auto none=with(std::nullopt);
    auto p0=ex::PrepareCaptureRegistration(none);
    CHECK(p0.capture.level.level==ex::GeometryLevel::g1 && !p0.capture.confirmed_position && !p0.capture.confirmed_check);
    // The composite is drawn with the colour match and the seam feather (#429): a direct call with the same inputs and kColorMatchFeathered gives its bytes
    // and its record, and the call without the feather does not.
    {
        const auto direct=ex::RenderMappedFixedSeam(a,b,p0.mapped,seam,ex::kSeamBlendDesign,ex::kColorMatchFeathered,4);
        const auto without=ex::RenderMappedFixedSeam(a,b,p0.mapped,seam,ex::kSeamBlendDesign,{},4);
        CHECK(p0.composite.record.feather.requested && p0.composite.record.feather.applied && p0.composite.record.feather.covered_rows>0);
        CHECK(p0.composite.image.bgr==direct.image.bgr && p0.composite.image.bgr!=without.image.bgr);
        CHECK(p0.composite.record.feather.covered_rows==direct.record.feather.covered_rows && p0.composite.record.feather.offset_minimum==direct.record.feather.offset_minimum &&
            p0.composite.record.feather.offset_maximum==direct.record.feather.offset_maximum);
    }
    // 1. The condition's own position, from any source, is the position the live view drew: the composite is G4's (the v7 composite), the estimate is
    // that of the capture without a position, and the difference to it is measured at the seam.
    {
        for(const auto source:{ex::ConfirmedPositionSource::fixed_condition,ex::ConfirmedPositionSource::auto_start}){
            auto r=with(Position(source,request.base_pose));
            auto p=ex::PrepareCaptureRegistration(r);
            CHECK(p.composite.image.bgr==V7Pixels(g,a,b,seam) && p.composite.image.bgr!=p0.composite.image.bgr && p.capture.level.level==ex::GeometryLevel::g4 &&
                p.capture.level.reasons.empty() && SameCaptureEstimate(p.capture,p0.capture));
            CHECK(p.capture.confirmed_position && p.capture.confirmed_check && !p.capture.confirmed_check->used && p.capture.confirmed_check->seam_difference_px);
            CHECK(!p.capture.level.mapping.parallax && SameBits(p.capture.level.mapping.pose,request.base_pose) && p.capture.level.mapping.surface.IsZero());
            ex::MeasureCaptureRegistrationGate(r,p);
            CHECK(Reads(ReportTextV10(ex::RecordOfCapture(Identity(),r,p,kHash))));
        }
    }
    // 2. An automatic position that is not the condition's, while the estimate is trusted and hits: the position is the level, the estimate is only measured
    // and does not see it (the same estimate, bit for bit). The difference to the estimate is measured at the seam.
    {
        auto r=with(Position(ex::ConfirmedPositionSource::auto_button,position_pose,level_position_plane));
        auto p=ex::PrepareCaptureRegistration(r);
        CHECK(p.capture.level.level==ex::GeometryLevel::confirmed && p.capture.level.reasons.empty() && SameCaptureEstimate(p.capture,p0.capture));
        CHECK(p.composite.image.bgr==render_with(ex::RegisteredMapping{position_pose,level_position_plane,std::nullopt},a,b,seam) && p.composite.image.bgr!=p0.composite.image.bgr);
        CHECK(p.capture.confirmed_check && p.capture.confirmed_check->used && p.capture.confirmed_check->seam_difference_px && *p.capture.confirmed_check->seam_difference_px>0);
        // The number is the one function's, for the estimate's pose and surface (no layer 2) and the position.
        const cr::PoseModel model_b(g.parameters.camera_b);
        const auto centre_a=cr::PoseModel(g.parameters.camera_a).Centre({});
        CHECK(p.capture.level.estimate_hit.has_value());
        if(!p.capture.level.estimate_hit)return;
        const ex::RegisteredMapping estimate=*p.capture.level.estimate_hit;
        const double expected=ex::SeamDifferencePx(model_b,centre_a,cr::SurfaceOriginMm(g.raster,seam),cr::FrameOfRaster(g.raster),estimate,ex::ConfirmedMappingOf(*r.confirmed_position),seam,g.raster.height_pixels);
        CHECK(p.capture.confirmed_check && p.capture.confirmed_check->seam_difference_px==expected);
        ex::MeasureCaptureRegistrationGate(r,p);
        const auto record=ex::RecordOfCapture(Identity(),r,p,kHash);
        CHECK(Reads(ReportTextV10(record)) && FindWarning(record.warnings,ex::WarningCode::position_from_live));
    }
    // 3. A position set by hand, while the estimate is trusted and hits: the position is the level, whatever the estimate says. The estimate is still made (bit for bit the
    // same), its difference to the position is recorded, and the composite's bytes are the render of the position's mapping by another route (the maker and the
    // renderer called directly). The band is not kept: the gate measures its own.
    {
        auto position=Position(ex::ConfirmedPositionSource::manual,position_pose,position_plane);
        auto r=with(position);
        auto p=ex::PrepareCaptureRegistration(r);
        CHECK(p.capture.level.level==ex::GeometryLevel::confirmed && p.capture.level.reasons.empty() && SameCaptureEstimate(p.capture,p0.capture));
        CHECK(SameBits(p.capture.level.mapping.pose,position_pose) && p.capture.level.mapping.surface.h0_mm==0.5 && p.capture.level.mapping.surface.slope_x==0.001 && !p.capture.level.mapping.parallax);
        CHECK(p.composite.image.bgr==render_with(ex::RegisteredMapping{position_pose,position_plane,std::nullopt},a,b,seam));
        CHECK(p.composite.image.bgr!=p0.composite.image.bgr && !p.band && !p.layout_before_layer_two);
        CHECK(p.capture.confirmed_check && p.capture.confirmed_check->used && p.capture.confirmed_check->seam_difference_px && *p.capture.confirmed_check->seam_difference_px>0);
        ex::MeasureCaptureRegistrationGate(r,p);
        CHECK(p.capture.gate.state!=rg::GateState::not_run && p.capture.gate.placement!=rg::PlacementBasis::estimate);   // no estimate stands behind the placement
        const auto record=ex::RecordOfCapture(Identity(),r,p,kHash);
        const auto text=ReportTextV9(record);
        CHECK(Reads(text) && FindWarning(record.warnings,ex::WarningCode::position_by_hand));
        const auto back=ex::ReadFixedCompositeRegistrationReport(text,kHash);
        CHECK(back.registration.confirmed_position && SameBits(back.registration.confirmed_position->mapping.pose,position.mapping.pose) &&
            back.registration.confirmed_position->mapping.surface.h0_mm==position.mapping.surface.h0_mm &&
            back.registration.confirmed_position->mapping.surface.slope_x==position.mapping.surface.slope_x && back.registration.confirmed_position->serial==position.serial &&
            back.registration.confirmed_position->manual_entered==position.manual_entered);
        CHECK(SameBits(back.registration.level.mapping.pose,position_pose) && ReportTextV9(back)==text);
    }
    // 4. A position of another condition is recorded and not used: the capture is what it was without it.
    {
        auto r=with(Position(ex::ConfirmedPositionSource::manual,position_pose,level_position_plane,fx::Hex64('8')));
        auto p=ex::PrepareCaptureRegistration(r);
        CHECK(p.capture.level.level==ex::GeometryLevel::g1 && p.composite.image.bgr==p0.composite.image.bgr && SameCaptureEstimate(p.capture,p0.capture));
        CHECK(p.capture.confirmed_position && p.capture.confirmed_check && !p.capture.confirmed_check->used && !p.capture.confirmed_check->seam_difference_px);
        ex::MeasureCaptureRegistrationGate(r,p);
        CHECK(Reads(ReportTextV10(ex::RecordOfCapture(Identity(),r,p,kHash))));
        // No condition hash given with the request: nothing belongs to it.
        auto unnamed=with(Position(ex::ConfirmedPositionSource::manual,position_pose,position_plane));unnamed.condition_sha256.clear();
        auto pu=ex::PrepareCaptureRegistration(unnamed);
        CHECK(pu.capture.level.level==ex::GeometryLevel::g1 && !pu.capture.confirmed_check->used && pu.composite.image.bgr==p0.composite.image.bgr);
    }
    // 5. The cheap check refuses the position (scene (c) for a hand position): G4, with the reason, the position recorded and the difference to the estimate measured.
    {
        const auto position=Position(ex::ConfirmedPositionSource::manual,position_pose,position_plane);
        auto r=with(position);
        r.cover_check=[inner=r.cover_check,position_pose](const ex::RegisteredMapping& m){auto c=inner(m);if(SameBits(m.pose,position_pose))c.seam_covered=false;return c;};
        auto p=ex::PrepareCaptureRegistration(r);
        CHECK(p.capture.level.level==ex::GeometryLevel::g4 && p.capture.level.reasons==std::vector<std::string>{"seam-outside-overlap-at-level"});
        CHECK(p.composite.image.bgr==V7Pixels(g,a,b,seam) && p.capture.confirmed_check && !p.capture.confirmed_check->used && p.capture.confirmed_check->seam_difference_px);
        ex::MeasureCaptureRegistrationGate(r,p);
        const auto record=ex::RecordOfCapture(Identity(),r,p,kHash);
        CHECK(Reads(ReportTextV9(record)) && !FindWarning(record.warnings,ex::WarningCode::position_by_hand));
    }
    // 6. An automatic position, the estimate's mappings refused by the cheap check (scene (b)): the position is the level, and the refused estimate gives it no
    // reason (it was only measured); when the position is refused as well, G4 with the position's one reason.
    {
        const auto position=Position(ex::ConfirmedPositionSource::auto_start,position_pose,position_plane);
        const auto estimate_pose=p0.capture.registration.pose;
        auto r=with(position);
        r.cover_check=[inner=r.cover_check,estimate_pose](const ex::RegisteredMapping& m){auto c=inner(m);if(SameBits(m.pose,estimate_pose))c.seam_covered=false;return c;};
        auto p=ex::PrepareCaptureRegistration(r);
        CHECK(p.capture.level.level==ex::GeometryLevel::confirmed && p.capture.level.reasons.empty());
        CHECK(p.composite.image.bgr==render_with(ex::RegisteredMapping{position_pose,position_plane,std::nullopt},a,b,seam) && SameCaptureEstimate(p.capture,p0.capture));
        CHECK(p.capture.confirmed_check && p.capture.confirmed_check->used && !p.capture.confirmed_check->seam_difference_px);   // the estimate did not hit
        ex::MeasureCaptureRegistrationGate(r,p);
        CHECK(Reads(ReportTextV9(ex::RecordOfCapture(Identity(),r,p,kHash))));
        auto r2=r;
        r2.cover_check=[inner=request.cover_check,estimate_pose,position_pose](const ex::RegisteredMapping& m){auto c=inner(m);if(SameBits(m.pose,estimate_pose) || SameBits(m.pose,position_pose))c.seam_covered=false;return c;};
        auto p2=ex::PrepareCaptureRegistration(r2);
        CHECK(p2.capture.level.level==ex::GeometryLevel::g4 && p2.capture.level.reasons==std::vector<std::string>{"seam-outside-overlap-at-level"} && p2.composite.image.bgr==V7Pixels(g,a,b,seam));
        CHECK(p2.capture.confirmed_check && !p2.capture.confirmed_check->used);
        ex::MeasureCaptureRegistrationGate(r2,p2);
        CHECK(Reads(ReportTextV9(ex::RecordOfCapture(Identity(),r2,p2,kHash))));
    }
    // 7. (The scene of the ADR where the estimate is trusted but beyond its range without applyBeyondEnvelope is made without the estimator above, in
    // ConfirmedLevels (the level) and ConfirmedWarnings (the record's notice): on this rig the estimator's own prior keeps a trusted estimate in range.)
    // 8. Nothing to estimate (a blank sheet): without a position G4 (the v7 composite); an automatic or a hand position is the level; another condition's is not used.
    {
        const auto wa=rig::Raw(g.a,true),wb=rig::Raw(g.b,true);
        auto blank=Request(g,wa,wb,4);blank.condition_sha256=sha;
        auto pb=ex::PrepareCaptureRegistration(blank);
        CHECK(pb.capture.level.level==ex::GeometryLevel::g4 && pb.composite.image.bgr==V7Pixels(g,wa,wb,blank.estimator.geometry.seam_column));
        const ex::RegisteredMapping mapping{position_pose,position_plane,std::nullopt};
        for(const auto source:{ex::ConfirmedPositionSource::after_capture,ex::ConfirmedPositionSource::manual}){
            auto r=blank;r.confirmed_position=Position(source,position_pose,position_plane);
            auto p=ex::PrepareCaptureRegistration(r);
            CHECK(p.capture.level.level==ex::GeometryLevel::confirmed && p.composite.image.bgr==render_with(mapping,wa,wb,blank.estimator.geometry.seam_column) && SameBits(p.capture.level.mapping.pose,position_pose));
            CHECK(p.capture.confirmed_check && p.capture.confirmed_check->used && !p.capture.confirmed_check->seam_difference_px);
            ex::MeasureCaptureRegistrationGate(r,p);
            const auto record=ex::RecordOfCapture(Identity(),r,p,kHash);
            CHECK(Reads(ReportTextV9(record)) && FindWarning(record.warnings,source==ex::ConfirmedPositionSource::manual?ex::WarningCode::position_by_hand:ex::WarningCode::position_from_live));
        }
        auto other=blank;other.confirmed_position=Position(ex::ConfirmedPositionSource::manual,position_pose,position_plane,fx::Hex64('8'));
        auto po=ex::PrepareCaptureRegistration(other);
        CHECK(po.capture.level.level==ex::GeometryLevel::g4 && po.composite.image.bgr==pb.composite.image.bgr && !po.capture.confirmed_check->used);
    }
    // A position the report cannot carry is refused before anything is drawn.
    {
        auto r=with(Position(ex::ConfirmedPositionSource::auto_button,position_pose));r.confirmed_position->mapping.pose.rx_deg=std::nan("");
        CHECK(Throws([&]{(void)ex::PrepareCaptureRegistration(r);}));
    }
    // 7b. Scene (a) on the real estimator: camera B was moved by 1.5 mm after the calibration (the photographs of B are taken from a shifted camera while the
    // profile is the calibration's), the condition's position range is 0.5 mm and it does not apply what is beyond a range. The estimate on the originals is
    // trusted but outside the envelope, so it is no candidate; the automatic position is the level, the notice says that the setup moved, and the assessment is
    // not "within criteria" although the gate passes.
    {
        const double shift=1.5;
        const auto moved_b=rig::Raw(rig::Camera(520,180+shift,700,-0.4,0.2,-0.1),false);
        auto r=Request(g,a,moved_b,4);r.condition_sha256=sha;
        r.estimator.envelope.position_mm=0.5;r.lines.envelope=r.estimator.envelope;r.lines.apply_beyond_envelope=false;
        r.confirmed_position=Position(ex::ConfirmedPositionSource::auto_button,position_pose,position_plane);
        auto p=ex::PrepareCaptureRegistration(r);
        const auto state=p.capture.registration.state;
        CHECK(state==cr::RegistrationState::out_of_envelope);
        if(state==cr::RegistrationState::out_of_envelope){
            CHECK(p.capture.level.level==ex::GeometryLevel::confirmed && p.capture.level.reasons.empty() && !p.capture.level.estimate_hit);
            CHECK(p.capture.confirmed_check && p.capture.confirmed_check->used && !p.capture.confirmed_check->seam_difference_px);
            ex::MeasureCaptureRegistrationGate(r,p);
            const auto record=ex::RecordOfCapture(Identity(),r,p,kHash);
            const auto* notice=FindWarning(record.warnings,ex::WarningCode::estimate_beyond_envelope);
            CHECK(notice && notice->warning_class==ex::WarningClass::unverified && !notice->interpretations.empty() && Reads(ReportTextV9(record)));
            CHECK(record.assessment.state!=ex::AssessmentState::within_criteria);
        }
    }
    // 9. The ranges (ADR-0046 decisions 4 and 5): a position of this condition that its ranges do not allow is refused at the entrance, before the estimate runs,
    // the cheap check is asked or anything is drawn, so that no JPEG is made that a report cannot describe. A position of another condition is not read.
    {
        auto far_pose=position_pose;far_pose.tx_mm=request.base_pose.tx_mm+11;   // the envelope's position range is 10 mm
        int asked=0;
        const auto counted=[&](ex::CaptureRegistrationRequest r){
            r.cover_check=[inner=r.cover_check,&asked](const ex::RegisteredMapping& m){++asked;return inner(m);};
            return r;
        };
        const auto refuses=[&](ex::CaptureRegistrationRequest r){
            asked=0;
            const bool threw=Throws([&]{(void)ex::PrepareCaptureRegistration(counted(std::move(r)));});
            return threw && asked==0;
        };
        // By hand: a pose outside the envelope is refused, with or without applyBeyondEnvelope.
        auto hand_far=with(Position(ex::ConfirmedPositionSource::manual,far_pose,position_plane));
        CHECK(refuses(hand_far));
        hand_far.lines.apply_beyond_envelope=false;CHECK(refuses(hand_far));
        // Automatic: refused when the condition does not apply what is beyond a range, a level of its own when it does.
        auto auto_far=with(Position(ex::ConfirmedPositionSource::auto_button,far_pose,position_plane));
        auto_far.lines.apply_beyond_envelope=false;CHECK(refuses(auto_far));
        // A position of the source fixed-condition that is not the condition's own.
        CHECK(refuses(with(Position(ex::ConfirmedPositionSource::fixed_condition,position_pose))));
        // The surface's range (not the pose's): by hand it is read only as a range that the condition applies or not.
        const ex::SurfacePlane high{45,0.001,0};   // the surface envelope's height is 40 mm
        auto hand_high=with(Position(ex::ConfirmedPositionSource::manual,position_pose,high));
        hand_high.lines.apply_beyond_envelope=false;CHECK(refuses(hand_high));
        // The same positions that are allowed.
        {
            const auto wa=rig::Raw(g.a,true),wb=rig::Raw(g.b,true);
            auto blank=Request(g,wa,wb,4);blank.condition_sha256=sha;
            auto allowed=blank;allowed.confirmed_position=Position(ex::ConfirmedPositionSource::auto_button,far_pose,position_plane);
            auto pa=ex::PrepareCaptureRegistration(allowed);
            CHECK(pa.capture.level.level==ex::GeometryLevel::confirmed && pa.capture.level.beyond_envelope_applied && SameBits(pa.capture.level.mapping.pose,far_pose));
            ex::MeasureCaptureRegistrationGate(allowed,pa);
            const auto record=ex::RecordOfCapture(Identity(),allowed,pa,kHash);
            CHECK(Reads(ReportTextV9(record)) && FindWarning(record.warnings,ex::WarningCode::camera_position) && FindWarning(record.warnings,ex::WarningCode::position_from_live));
            auto hand_surface=blank;hand_surface.confirmed_position=Position(ex::ConfirmedPositionSource::manual,position_pose,high);
            auto ph=ex::PrepareCaptureRegistration(hand_surface);
            CHECK(ph.capture.level.level==ex::GeometryLevel::confirmed && ph.capture.level.beyond_envelope_applied);
            ex::MeasureCaptureRegistrationGate(hand_surface,ph);
            const auto hand_record=ex::RecordOfCapture(Identity(),hand_surface,ph,kHash);
            CHECK(Reads(ReportTextV9(hand_record)) && FindWarning(hand_record.warnings,ex::WarningCode::surface_height) && !FindWarning(hand_record.warnings,ex::WarningCode::camera_position));
            // Exactly at the pose envelope's limit is inside.
            auto edge_pose=position_pose;edge_pose.tx_mm=request.base_pose.tx_mm+10.0;edge_pose.ty_mm=request.base_pose.ty_mm;
            auto edge=blank;edge.confirmed_position=Position(ex::ConfirmedPositionSource::manual,edge_pose,position_plane);
            CHECK(ex::PrepareCaptureRegistration(edge).capture.level.level==ex::GeometryLevel::confirmed);
        }
        // Another condition's position is recorded and not read, wherever it is.
        auto other=with(Position(ex::ConfirmedPositionSource::manual,far_pose,position_plane,fx::Hex64('8')));
        auto po=ex::PrepareCaptureRegistration(other);
        CHECK(po.capture.level.level==ex::GeometryLevel::g1 && po.capture.confirmed_check && !po.capture.confirmed_check->used);
        // The gate's wide-search diagnostic runs for the level confirmed as it does for G3 and G4 (a level that no estimate stands behind): the same pair
        // measured at the level confirmed and at G4 (the cheap check refuses the position) carries the same diagnostic result.
        {
            const auto position=Position(ex::ConfirmedPositionSource::manual,position_pose,position_plane);
            auto confirmed=with(position);
            auto pc_=ex::PrepareCaptureRegistration(confirmed);
            ex::MeasureCaptureRegistrationGate(confirmed,pc_);
            auto refused_position=with(position);
            refused_position.cover_check=[inner=refused_position.cover_check,position_pose](const ex::RegisteredMapping& m){auto c=inner(m);if(SameBits(m.pose,position_pose))c.seam_covered=false;return c;};
            auto p4=ex::PrepareCaptureRegistration(refused_position);
            ex::MeasureCaptureRegistrationGate(refused_position,p4);
            CHECK(pc_.capture.level.level==ex::GeometryLevel::confirmed && p4.capture.level.level==ex::GeometryLevel::g4);
            CHECK(pc_.capture.gate.state!=rg::GateState::not_run && p4.capture.gate.state!=rg::GateState::not_run);
            CHECK(pc_.capture.gate.wide_search.has_value()==p4.capture.gate.wide_search.has_value());
        }
    }
    const auto estimate_pose=p0.capture.registration.pose;
    const auto refusing=[](const ex::MappingCoverCheckFunction& inner,const cr::PoseParameters& pose){
        return ex::MappingCoverCheckFunction([inner,pose](const ex::RegisteredMapping& m){auto c=inner(m);if(SameBits(m.pose,pose))c.seam_covered=false;return c;});
    };
    // 10. The JPEG is made with the position the live view drew (the capture does not move it): for each source, with the estimate hitting and not, the
    // level's mapping is the position bit for bit (the condition's own position is G4, whose mapping it is), and the composite's bytes are the render of the
    // position by another route (the maker and the renderer called directly).
    for(const auto source:{ex::ConfirmedPositionSource::fixed_condition,ex::ConfirmedPositionSource::auto_start,ex::ConfirmedPositionSource::auto_button,ex::ConfirmedPositionSource::manual}){
        const bool own=source==ex::ConfirmedPositionSource::fixed_condition;
        const auto position=own?Position(source,request.base_pose):Position(source,position_pose,level_position_plane);
        for(const bool hits:{true,false}){
            auto r=with(position);
            if(!hits)r.cover_check=refusing(r.cover_check,estimate_pose);
            auto p=ex::PrepareCaptureRegistration(r);
            const auto& level=p.capture.level;
            CHECK(level.level==(own?ex::GeometryLevel::g4:ex::GeometryLevel::confirmed) && level.reasons.empty() && level.estimate_hit.has_value()==hits);
            CHECK(SameBits(level.mapping.pose,position.mapping.pose) && std::memcmp(&level.mapping.surface,&position.mapping.surface,sizeof level.mapping.surface)==0 && !level.mapping.parallax);
            CHECK(p.composite.image.bgr==render_with(ex::ConfirmedMappingOf(position),a,b,seam) && SameCaptureEstimate(p.capture,p0.capture));
            CHECK(p.capture.confirmed_check && p.capture.confirmed_check->used==!own && p.capture.confirmed_check->seam_difference_px.has_value()==hits);
            ex::MeasureCaptureRegistrationGate(r,p);
            CHECK(Reads(ReportTextV10(ex::RecordOfCapture(Identity(),r,p,kHash))));
        }
    }
    // 11. Only the estimate differs: it hits; the cheap check refuses it; it is beyond the ranges, which the condition applies. The JPEG's bytes are the same
    // three times; the record has the difference the one function gives for the estimate and the position (none when the estimate did not hit), read back the
    // same; beyond the ranges the record says estimate-beyond-envelope, and only there.
    {
        const auto position=Position(ex::ConfirmedPositionSource::auto_button,position_pose,level_position_plane);
        auto hit=with(position),missed=with(position),beyond=with(position);
        missed.cover_check=refusing(missed.cover_check,estimate_pose);
        beyond.lines.envelope.position_mm=beyond.lines.envelope.rotation_deg=beyond.lines.envelope.tilt_deg=beyond.lines.envelope.height_percent=1e-12;
        beyond.lines.apply_beyond_envelope=true;
        const cr::PoseModel model_b(g.parameters.camera_b);
        const auto centre_a=cr::PoseModel(g.parameters.camera_a).Centre({});
        std::vector<std::vector<std::uint8_t>> bytes;
        for(auto* r:{&hit,&missed,&beyond}){
            auto p=ex::PrepareCaptureRegistration(*r);
            bytes.push_back(p.composite.image.bgr);
            const auto& check=p.capture.confirmed_check;
            CHECK(p.capture.level.level==ex::GeometryLevel::confirmed && SameBits(p.capture.level.mapping.pose,position_pose) && check && check->used);
            CHECK(p.capture.level.estimate_hit.has_value()==(r!=&missed) && SameEstimate(p.capture.registration,p0.capture.registration));
            if(!check)continue;
            if(p.capture.level.estimate_hit){
                const double expected=ex::SeamDifferencePx(model_b,centre_a,cr::SurfaceOriginMm(g.raster,seam),cr::FrameOfRaster(g.raster),*p.capture.level.estimate_hit,
                    ex::ConfirmedMappingOf(position),seam,g.raster.height_pixels);
                CHECK(check->seam_difference_px && *check->seam_difference_px==expected && expected>0);
            }else CHECK(!check->seam_difference_px);
            ex::MeasureCaptureRegistrationGate(*r,p);
            const auto record=ex::RecordOfCapture(Identity(),*r,p,kHash);
            const auto text=ReportTextV10(record);
            CHECK(Reads(text));
            if(!Reads(text))continue;
            const auto back=ex::ReadFixedCompositeRegistrationReport(text,kHash);
            CHECK(back.registration.confirmed_check && back.registration.confirmed_check->seam_difference_px==check->seam_difference_px);
            CHECK((FindWarning(record.warnings,ex::WarningCode::estimate_beyond_envelope)!=nullptr)==(r==&beyond));
        }
        CHECK(bytes.size()==3 && bytes[0]==bytes[1] && bytes[1]==bytes[2] && bytes[0]!=p0.composite.image.bgr);
    }
    // 12. The cheap check refuses the position, whatever its source: G4 (the condition's own mapping) with the position's one reason; the position is recorded
    // as it was given and not used, and the difference to the estimate is measured.
    for(const auto source:{ex::ConfirmedPositionSource::auto_start,ex::ConfirmedPositionSource::auto_button,ex::ConfirmedPositionSource::manual}){
        const auto position=Position(source,position_pose,level_position_plane);
        auto r=with(position);
        r.cover_check=refusing(r.cover_check,position_pose);
        auto p=ex::PrepareCaptureRegistration(r);
        CHECK(p.capture.level.level==ex::GeometryLevel::g4 && p.capture.level.reasons==std::vector<std::string>{"seam-outside-overlap-at-level"});
        CHECK(p.composite.image.bgr==V7Pixels(g,a,b,seam) && SameBits(p.capture.level.mapping.pose,request.base_pose) && p.capture.level.mapping.surface.IsZero());
        CHECK(p.capture.confirmed_position && SameBits(p.capture.confirmed_position->mapping.pose,position_pose) && p.capture.confirmed_position->source==source &&
            p.capture.confirmed_position->serial==position.serial);
        CHECK(p.capture.confirmed_check && !p.capture.confirmed_check->used && p.capture.confirmed_check->seam_difference_px);
        // The difference is the one between the estimate and the position that was given, not the condition's own mapping that the JPEG fell to: the value
        // is the one function's, and it is not the value against the mapping of the level.
        if(p.capture.confirmed_check && p.capture.confirmed_check->seam_difference_px && p.capture.level.estimate_hit){
            const cr::PoseModel model_b(g.parameters.camera_b);
            const auto centre_a=cr::PoseModel(g.parameters.camera_a).Centre({});
            const auto origin=cr::SurfaceOriginMm(g.raster,seam);
            const auto frame=cr::FrameOfRaster(g.raster);
            const double against_position=ex::SeamDifferencePx(model_b,centre_a,origin,frame,*p.capture.level.estimate_hit,ex::ConfirmedMappingOf(position),seam,g.raster.height_pixels);
            const double against_level=ex::SeamDifferencePx(model_b,centre_a,origin,frame,*p.capture.level.estimate_hit,p.capture.level.mapping,seam,g.raster.height_pixels);
            CHECK(against_position>0 && against_position!=against_level && *p.capture.confirmed_check->seam_difference_px==against_position);
        }
        ex::MeasureCaptureRegistrationGate(r,p);
        const auto record=ex::RecordOfCapture(Identity(),r,p,kHash);
        CHECK(Reads(ReportTextV10(record)) && !FindWarning(record.warnings,ex::WarningCode::position_by_hand) && !FindWarning(record.warnings,ex::WarningCode::position_from_live));
    }
}

// ---- The report v10: the surface rule (the plane the G1 and G2 mappings apply) ----
// The seam line's lambda of a synthetic camera A centre over the record's raster and seam column: a_x_mm 60 gives a lambda below -0.1, 200
// one above +0.1 (the record's seam column is at about 127 mm, the centre 600 mm high).
double LambdaOf(const ex::SavedFixedCompositeRegistration& r,double a_x_mm){
    return cr::SeamLineLambda(cr::CameraCentre{a_x_mm,60,600},cr::SurfaceOriginMm(r.raster,r.seam_column));
}
// The record a v10 writer takes: the lambda set and, at G1 and G2, the mapping's plane the estimated one turned about the seam line by it.
A0_TEST_OWN_FRAME ex::SavedFixedCompositeRegistration AsV10(ex::SavedFixedCompositeRegistration r,double lambda){
    r.registration.seam_line_lambda=lambda;
    if(r.registration.level.level==ex::GeometryLevel::g1 || r.registration.level.level==ex::GeometryLevel::g2){
        const auto estimated=r.registration.surface.state==ex::SurfaceState::estimated?r.registration.surface.plane:ex::SurfacePlane{};
        r.registration.level.mapping.surface=cr::SurfaceAppliedAcrossWidthOfLambda(estimated,lambda);
    }
    ex::DeriveSavedFixedCompositeRegistration(r,kHash);
    return r;
}
bool SameValues(const ex::SurfacePlane& a,const ex::SurfacePlane& b){return a.h0_mm==b.h0_mm && a.slope_x==b.slope_x && a.slope_y==b.slope_y;}
A0_TEST_OWN_FRAME std::string ReadRefusal(const std::string& text){
    try{(void)ex::ReadFixedCompositeRegistrationReport(text,kHash);}catch(const std::invalid_argument& e){return e.what();}
    return {};
}
// The one occurrence of `from` in `text` replaced by `to` (a second occurrence or none fails the check and leaves the text as it was).
A0_TEST_OWN_FRAME std::string ReplacedOnce(const std::string& text,const std::string& from,const std::string& to,int line){
    const auto at=text.find(from);
    const bool once=at!=std::string::npos && text.find(from,at+1)==std::string::npos;
    Check(once,("one occurrence of "+from).c_str(),line);
    if(!once)return text;
    auto t=text;t.replace(at,from.size(),to);return t;
}
#define REPLACED(text,from,to) ReplacedOnce((text),(from),(to),__LINE__)
// A v8 or v9 text given another schema and a surfaceRule member at the end of geometryLevel (where the v10 writer puts it).
std::string WithRule(const std::string& text,const std::string& schema_from,const std::string& schema_to,const std::string& rule,int line){
    auto t=schema_from==schema_to?text:ReplacedOnce(text,schema_from,schema_to,line);
    return ReplacedOnce(t,"},\"gate\":{\"state\"",rule+"},\"gate\":{\"state\"",line);
}
std::string RuleMember(const std::string& lambda_text){return ",\"surfaceRule\":{\"rule\":\"level-through-seam-line\",\"lambda\":"+lambda_text+"}";}

void ReportV10(){
    std::cout<<"report v10\n";
    const std::string v8="a0.uncalibrated-still-review.v8",v9="a0.uncalibrated-still-review.v9",v10="a0.uncalibrated-still-review.v10";
    // 1. Every level round trips, with a lambda below and above 0. The lambda and the mapping come back by value; the rule is written at every level.
    for(const double a_x:{60.0,200.0}){
        for(const auto level:{ex::GeometryLevel::g1,ex::GeometryLevel::g2,ex::GeometryLevel::g3,ex::GeometryLevel::g4}){
            const auto plain=Record(level);
            const double lambda=LambdaOf(plain,a_x);
            CHECK(std::abs(lambda)>=0.1 && (a_x<100)==(lambda<0));
            const auto r=AsV10(plain,lambda);
            const auto text=ReportTextV10(r);
            CHECK(Reads(text));
            if(!Reads(text))std::cerr<<"  "<<ReadRefusal(text)<<'\n';
            const auto back=ex::ReadFixedCompositeRegistrationReport(text,kHash);
            CHECK(ReportTextV10(back)==text && back.registration.level.level==level);
            CHECK(back.registration.seam_line_lambda && *back.registration.seam_line_lambda==lambda);
            CHECK(SameValues(back.registration.level.mapping.surface,r.registration.level.mapping.surface));
            CHECK(text.find(RuleMember(ex::FormatRecordNumber(lambda))+"},\"gate\":{")!=std::string::npos);
            if(level==ex::GeometryLevel::g1 || level==ex::GeometryLevel::g2){
                // The turned plane: no slope across the width (+0), and not the estimated plane (its slope across the width is not 0).
                const auto& s=r.registration.level.mapping.surface;
                CHECK(s.slope_x==0 && !std::signbit(s.slope_x) && plain.registration.surface.plane.slope_x!=0 && s.h0_mm!=plain.registration.surface.plane.h0_mm);
                CHECK(r.registration.geometry_hash!=plain.registration.geometry_hash);
            }else CHECK(r.registration.geometry_hash==plain.registration.geometry_hash);
        }
    }
    const auto g1=Record(ex::GeometryLevel::g1);
    const double lambda=LambdaOf(g1,60);
    const auto turned=AsV10(g1,lambda);
    const auto turned_text=ReportTextV10(turned);
    // 2. v9 reads the estimated plane (as it always did) and refuses the turned one; v10 refuses the estimated one, in the writer and in the reader.
    CHECK(Reads(ReportTextV9(g1)));
    CHECK(!Reads(ReportTextV9(turned)));
    {
        auto estimated=g1;estimated.registration.seam_line_lambda=lambda;
        CHECK(Throws([&]{(void)ex::FixedCompositeRegistrationJson(estimated,ex::RegistrationReportFormat::v10);}));
        const auto text=WithRule(ReportTextV9(g1),v9,v10,RuleMember(ex::FormatRecordNumber(lambda)),__LINE__);
        CHECK(!Reads(text) && ReadRefusal(text).rfind("report v10: ",0)==0);
    }
    // The surgery itself writes what the v10 writer writes (a record whose mapping the rule does not change).
    {
        const auto g4=Record(ex::GeometryLevel::g4);
        const double l4=LambdaOf(g4,200);
        const auto text=WithRule(ReportTextV9(g4),v9,v10,RuleMember(ex::FormatRecordNumber(l4)),__LINE__);
        CHECK(Reads(text) && text==ReportTextV10(AsV10(g4,l4)));
        // A v8 or v9 text with a surfaceRule is refused; so is a v10 text without one.
        CHECK(!Reads(WithRule(ReportTextV9(g4),v9,v9,RuleMember(ex::FormatRecordNumber(l4)),__LINE__)));
        CHECK(!Reads(WithRule(ReportText(g4),v8,v8,RuleMember(ex::FormatRecordNumber(l4)),__LINE__)));
        CHECK(!Reads(REPLACED(ReportTextV10(AsV10(g4,l4)),RuleMember(ex::FormatRecordNumber(l4)),"")));
        CHECK(!Reads(REPLACED(ReportTextV9(g4),v9,v10)));
        // Below G1 and G2 the rule does not draw anything: a lambda that cannot turn the estimated plane is still a record (a capture that passed over G1 and
        // G2 for it writes one).
        for(const auto level:{ex::GeometryLevel::g3,ex::GeometryLevel::g4}){
            auto far=Record(level);far.registration.seam_line_lambda=1000.0;
            CHECK(!Throws([&]{(void)ex::FixedCompositeRegistrationJson(far,ex::RegistrationReportFormat::v10);}) && Reads(ReportTextV10(far)));
        }
    }
    // 3. The rule's members: an unknown rule, a lambda that is not a finite number, a member too many or too few.
    {
        const auto rule=RuleMember(ex::FormatRecordNumber(lambda));
        CHECK(!Reads(REPLACED(turned_text,"\"rule\":\"level-through-seam-line\"","\"rule\":\"level-through-seam\"")));
        CHECK(!Reads(REPLACED(turned_text,"\"rule\":\"level-through-seam-line\"","\"rule\":\"baked\"")));
        CHECK(!Reads(REPLACED(turned_text,"\"rule\":\"level-through-seam-line\"","\"rule\":null")));
        CHECK(!Reads(REPLACED(turned_text,rule,",\"surfaceRule\":{\"rule\":\"level-through-seam-line\",\"lambda\":1e999}")));
        CHECK(!Reads(REPLACED(turned_text,rule,",\"surfaceRule\":{\"rule\":\"level-through-seam-line\",\"lambda\":\""+ex::FormatRecordNumber(lambda)+"\"}")));
        CHECK(!Reads(REPLACED(turned_text,rule,",\"surfaceRule\":{\"rule\":\"level-through-seam-line\",\"lambda\":null}")));
        CHECK(!Reads(REPLACED(turned_text,rule,",\"surfaceRule\":{\"rule\":\"level-through-seam-line\"}")));
        CHECK(!Reads(REPLACED(turned_text,rule,",\"surfaceRule\":{\"rule\":\"level-through-seam-line\",\"lambda\":"+ex::FormatRecordNumber(lambda)+",\"extra\":0}")));
        CHECK(!Reads(REPLACED(turned_text,rule,",\"surfaceRule\":null")));
        // Another lambda than the one the plane was turned with.
        CHECK(!Reads(REPLACED(turned_text,rule,RuleMember(ex::FormatRecordNumber(LambdaOf(g1,200))))));
    }
    // 4. A lambda that cannot turn the plane at G1 (f = 1 - slope_x lambda <= 0): the writer and the reader refuse it.
    {
        auto broken=turned;broken.registration.seam_line_lambda=100.0;   // the estimated slope across the width is 0.01
        CHECK(Throws([&]{(void)cr::SurfaceAppliedAcrossWidthOfLambda(g1.registration.surface.plane,100.0);}));
        CHECK(Throws([&]{(void)ex::FixedCompositeRegistrationJson(broken,ex::RegistrationReportFormat::v10);}));
        CHECK(!Reads(REPLACED(turned_text,RuleMember(ex::FormatRecordNumber(lambda)),RuleMember("100"))));
    }
    // 5. No lambda: the v10 writer refuses the record (std::logic_error naming v10); the v8 and v9 writers do not read the lambda.
    {
        std::string what;bool logic=false;
        try{(void)ex::FixedCompositeRegistrationJson(g1,ex::RegistrationReportFormat::v10);}
        catch(const std::invalid_argument&){}catch(const std::logic_error& e){logic=true;what=e.what();}
        CHECK(logic && what.rfind("report v10 ",0)==0);
        auto with_lambda=g1;with_lambda.registration.seam_line_lambda=lambda;
        CHECK(ex::FixedCompositeRegistrationJson(with_lambda,ex::RegistrationReportFormat::v9)==ex::FixedCompositeRegistrationJson(g1,ex::RegistrationReportFormat::v9));
        CHECK(ex::FixedCompositeRegistrationJson(with_lambda)==ex::FixedCompositeRegistrationJson(g1));
        CHECK(ex::FixedCompositeRegistrationJson(with_lambda).find("surfaceRule")==std::string::npos);
    }
    // 6. The confirmed position: v10 refuses one with a slope across the width (by value: -0 is 0), in the writer and in the reader; the level confirmed
    // with a level position round trips.
    {
        const auto sloped=Position(ex::ConfirmedPositionSource::auto_button,kPositionPose,ex::SurfacePlane{1,0.002,0},fx::Hex64('8'));
        const auto level=Position(ex::ConfirmedPositionSource::auto_button,kPositionPose,ex::SurfacePlane{1,-0.0,-0.00390625},fx::Hex64('8'));
        CHECK(*ex::ConfirmedPositionV10Fault(sloped)!=0 && *ex::ConfirmedPositionV10Fault(level)==0);
        auto tiny=sloped;tiny.mapping.surface.slope_x=std::numeric_limits<double>::denorm_min();CHECK(*ex::ConfirmedPositionV10Fault(tiny)!=0);
        for(const bool slope:{true,false}){
            const auto r=WithPosition(ex::GeometryLevel::g4,slope?sloped:level,false);   // a position of another condition: recorded, not used
            const double l=LambdaOf(r,200);
            const auto text=WithRule(ReportTextV9(r),v9,v10,RuleMember(ex::FormatRecordNumber(l)),__LINE__);
            CHECK(Reads(text)!=slope);
            CHECK(Throws([&]{(void)ex::FixedCompositeRegistrationJson(AsV10(r,l),ex::RegistrationReportFormat::v10);})==slope);
            CHECK(Reads(ReportTextV9(r)));   // v9 carries either
        }
        const auto used=Position(ex::ConfirmedPositionSource::auto_button,kPositionPose,ex::SurfacePlane{1,0,-0.00390625});
        const auto r=AsV10(WithPosition(ex::GeometryLevel::confirmed,used,true),LambdaOf(Record(ex::GeometryLevel::g4),60));
        const auto text=ReportTextV10(r);
        CHECK(Reads(text) && ReportTextV10(ex::ReadFixedCompositeRegistrationReport(text,kHash))==text);
    }
}

// ---- The plane the capture applies (report v10): the estimated plane turned about the seam line ----
std::uint64_t BitsOf(double v){std::uint64_t b{};std::memcpy(&b,&v,sizeof b);return b;}
bool SamePlaneBits(const ex::SurfacePlane& a,const ex::SurfacePlane& b){return BitsOf(a.h0_mm)==BitsOf(b.h0_mm) && BitsOf(a.slope_x)==BitsOf(b.slope_x) && BitsOf(a.slope_y)==BitsOf(b.slope_y);}
double TiltDegOf(const ex::SurfacePlane& p){return std::atan(std::hypot(p.slope_x,p.slope_y))*180/rig::kPi;}
template<class F>bool ThrowsInvalid(F f){try{f();}catch(const std::invalid_argument&){return true;}catch(...){return false;}return false;}
// The largest distance (document mm) between B's document points of two mappings of the same pose, over every row of the seam column.
double SeamColumnGapMm(const render::DocumentRenderParameters& p,std::uint32_t seam,const cr::PoseParameters& pose,const ex::SurfacePlane& one,const ex::SurfacePlane& other){
    const cr::PoseModel model_b(p.camera_b);
    const auto a=cr::PoseModel(p.camera_a).Centre({});
    const auto origin=cr::SurfaceOriginMm(p.raster,seam);
    const auto frame=cr::FrameOfRaster(p.raster);
    const auto h1=cr::RegisteredHomography(model_b,a,origin,pose,one),h2=cr::RegisteredHomography(model_b,a,origin,pose,other);
    double worst=0;
    for(std::uint32_t y=0;y<p.raster.height_pixels;++y){
        const render::Point x{frame.left_mm+(seam+0.5)*frame.pitch_mm,frame.top_mm+(y+0.5)*frame.pitch_mm};
        render::Point q1{},q2{};
        if(!render::TryTransform(h1,x,q1) || !render::TryTransform(h2,x,q2))return std::numeric_limits<double>::infinity();
        worst=std::max(worst,std::hypot(q1.x-q2.x,q1.y-q2.y));
    }
    return worst;
}
// The synthetic rig's two frames of a sheet on the plane of the given height (at the seam's middle) and tilts.
struct Frames {render::BgrImage a,b;};
Frames TiltedSheet(double h0_mm,double tilt_x_deg,double tilt_y_deg){
    const rig::Rig g;
    const parallax_scene::Rig scene_rig{g.raster,g.a,g.b};
    const auto seam=parallax_scene::PlaceSeam(scene_rig);
    parallax_scene::SceneSpec spec;spec.name="tilted";spec.field.plane=parallax_scene::PlaneOver(seam,h0_mm,tilt_x_deg,tilt_y_deg);
    const parallax_scene::SceneModel model(scene_rig,seam,spec);
    return {parallax_scene::RenderRaw(model,parallax_scene::Camera::a),parallax_scene::RenderRaw(model,parallax_scene::Camera::b)};
}
ex::GeometryLevelInput LevelInputOf(const ex::SavedFixedCompositeRegistration& r,const ex::SurfaceEstimate& surface,const ex::RegistrationLines& lines){
    ex::GeometryLevelInput in;in.registration=&r.registration.registration;in.surface=&surface;
    in.base_pose=r.base_pose;in.lines=&lines;in.seam_column=r.seam_column;in.cover_check=CoverAll();
    in.seam_line_lambda=RigLambdaOver(r.raster,r.seam_column);
    return in;
}

void AppliedSurface(){
    std::cout<<"the plane the capture applies\n";
    const rig::Rig g;
    // (a) The capture path: a raised sheet tilted across the width (and one that is not), estimated and trusted. The level's mapping, M0 and layer 2's
    // baseline read the product's own fields: the estimated plane and the record's lambda.
    for(const double tilt_x:{2.0,0.0}){
        const auto frames=TiltedSheet(6.0,tilt_x,0.5);
        auto r=Request(g,frames.a,frames.b,4);
        auto p=ex::PrepareCaptureRegistration(r);
        const auto& c=p.capture;
        const auto seam=r.estimator.geometry.seam_column;
        std::cout<<"  tilt across "<<tilt_x<<": level "<<ex::GeometryLevelCode(c.level.level)<<", estimate "<<cr::RegistrationStateCode(c.registration.state)<<", plane "<<
            c.surface.plane.h0_mm<<" "<<c.surface.plane.slope_x<<" "<<c.surface.plane.slope_y<<", lambda "<<(c.seam_line_lambda?*c.seam_line_lambda:0.0)<<'\n';
        // The lambda is the calibration's: camera A's centre and the plane origin of the raster and the seam column, bit for bit.
        const double calibration_lambda=cr::SeamLineLambda(cr::PoseModel(g.parameters.camera_a).Centre({}),cr::SurfaceOriginMm(g.parameters.raster,seam));
        CHECK(c.seam_line_lambda && BitsOf(*c.seam_line_lambda)==BitsOf(calibration_lambda) && std::abs(calibration_lambda)>=0.1);
        const bool estimated=c.registration.state==cr::RegistrationState::verified && c.surface.state==ex::SurfaceState::estimated &&
            (c.level.level==ex::GeometryLevel::g1 || c.level.level==ex::GeometryLevel::g2);
        CHECK(estimated);
        if(!estimated || !c.seam_line_lambda)continue;
        const auto applied=cr::SurfaceAppliedAcrossWidthOfLambda(c.surface.plane,*c.seam_line_lambda);
        CHECK(SamePlaneBits(c.level.mapping.surface,applied) && SameBits(c.level.mapping.pose,c.registration.pose));
        CHECK(p.layer_two_mapping && SameBits(p.layer_two_mapping->pose,c.registration.pose) && SamePlaneBits(p.layer_two_mapping->surface,applied) && !p.layer_two_mapping->parallax);
        CHECK(!c.parallax.rows.empty() && p.layer_two_mapping && BitsOf(c.parallax.baseline_geometry.paper_height_mm)==BitsOf(p.layer_two_mapping->surface.h0_mm));
        if(tilt_x!=0)   // the scene tells the two planes apart
            CHECK(std::abs(c.surface.plane.slope_x)>0.01 && std::abs(c.surface.plane.h0_mm)>1 && BitsOf(applied.h0_mm)!=BitsOf(c.surface.plane.h0_mm));
        // (c') On every row of the seam column the applied mapping is the estimated one.
        CHECK(SeamColumnGapMm(g.parameters,seam,c.registration.pose,c.level.mapping.surface,c.surface.plane)<=1e-9);
        // The difference at the seam (seamDifferencePx) of the level's estimate_hit, which applies the turned plane, is the one of the estimated plane
        // within 1e-9 mm in output pixels: both are measured on the seam column, against a position of B moved 1 mm across.
        if(tilt_x!=0){
            CHECK(c.level.estimate_hit.has_value());
            if(c.level.estimate_hit){
                const cr::PoseModel model_b(g.parameters.camera_b);
                const auto centre_a=cr::PoseModel(g.parameters.camera_a).Centre({});
                const auto origin=cr::SurfaceOriginMm(g.raster,seam);
                const auto frame=cr::FrameOfRaster(g.raster);
                auto moved_pose=r.base_pose;moved_pose.tx_mm+=1;
                const ex::RegisteredMapping reference{moved_pose,ex::SurfacePlane{},std::nullopt};
                const double of_applied=ex::SeamDifferencePx(model_b,centre_a,origin,frame,*c.level.estimate_hit,reference,seam,g.raster.height_pixels);
                const double of_estimated=ex::SeamDifferencePx(model_b,centre_a,origin,frame,ex::RegisteredMapping{c.registration.pose,c.surface.plane,std::nullopt},
                    reference,seam,g.raster.height_pixels);
                const auto precision=std::cout.precision(17);
                std::cout<<"  seam difference px: applied "<<of_applied<<", estimated "<<of_estimated<<", difference "<<(of_applied-of_estimated)<<'\n';
                std::cout.precision(precision);
                CHECK(std::abs(of_applied-of_estimated)<=1e-9/frame.pitch_mm && of_estimated>0);
            }
        }
        // The record keeps the estimated plane for the ranges and warnings, and is written as v10.
        ex::MeasureCaptureRegistrationGate(r,p);
        const auto rec=ex::RecordOfCapture(Identity(),r,p,kHash);
        CHECK(SamePlaneBits(rec.registration.surface.plane,c.surface.plane) && Reads(ReportTextV10(rec)));
        if(!Reads(ReportTextV10(rec)))std::cerr<<"  "<<ReadRefusal(ReportTextV10(rec))<<'\n';
    }
    const auto r=Record(ex::GeometryLevel::g2);
    const auto lines=Lines(true),strict=Lines(false);
    const double lambda=RigLambdaOver(r.raster,r.seam_column);
    CHECK(std::abs(lambda)>=0.1);
    // (a) No slope across the width, +0 or -0: G2's plane has the height and the slope along the height bit for bit and a slope across the width of +0.
    for(const double zero:{0.0,-0.0}){
        auto surface=r.registration.surface;surface.plane.slope_x=zero;
        const auto d=ex::SelectGeometryLevel(LevelInputOf(r,surface,lines));
        CHECK(d.level==ex::GeometryLevel::g2 && BitsOf(d.mapping.surface.h0_mm)==BitsOf(surface.plane.h0_mm) && BitsOf(d.mapping.surface.slope_y)==BitsOf(surface.plane.slope_y) &&
            BitsOf(d.mapping.surface.slope_x)==BitsOf(0.0));
    }
    // (c') Large heights too (beyond the range, applied with applyBeyondEnvelope): the seam column is drawn as the estimated plane draws it.
    {
        const std::uint32_t seam=g.raster.width_pixels/2;
        auto at=r;at.raster=g.raster;at.seam_column=seam;
        for(const ex::SurfacePlane plane:{ex::SurfacePlane{-120,0.03,0.01},ex::SurfacePlane{-120,-0.03,-0.01},ex::SurfacePlane{6,0.035,0.009}}){
            auto surface=r.registration.surface;surface.plane=plane;surface.tilt_deg=TiltDegOf(plane);
            const auto d=ex::SelectGeometryLevel(LevelInputOf(at,surface,lines));
            CHECK(d.level==ex::GeometryLevel::g2 && d.mapping.surface.slope_x==0 && !std::signbit(d.mapping.surface.slope_x));
            CHECK(SeamColumnGapMm(g.parameters,seam,d.mapping.pose,d.mapping.surface,plane)<=1e-9);
        }
    }
    // (e) The ranges are judged on the estimated plane. A height inside the range as estimated and beyond it as applied: G2, not beyond.
    {
        auto high=r.registration.surface;high.plane={39.9,0.01/lambda,0};high.tilt_deg=TiltDegOf(high.plane);
        const auto d=ex::SelectGeometryLevel(LevelInputOf(r,high,strict));
        CHECK(d.level==ex::GeometryLevel::g2 && !d.beyond_envelope_applied && std::abs(d.mapping.surface.h0_mm)>strict.surface_envelope->height_mm);
        // A tilt beyond the range as estimated and inside it as applied: no candidate without applyBeyondEnvelope, applied and said with it.
        auto steep=r.registration.surface;steep.plane={1,0.15,0};steep.tilt_deg=TiltDegOf(steep.plane);
        CHECK(steep.tilt_deg>strict.surface_envelope->tilt_deg);
        CHECK(ex::SelectGeometryLevel(LevelInputOf(r,steep,strict)).level==ex::GeometryLevel::g4);
        const auto beyond=ex::SelectGeometryLevel(LevelInputOf(r,steep,lines));
        CHECK(beyond.level==ex::GeometryLevel::g2 && beyond.beyond_envelope_applied && TiltDegOf(beyond.mapping.surface)<strict.surface_envelope->tilt_deg);
    }
    // (h) A trusted estimate needs the lambda (finite); an estimate that is not trusted does not.
    {
        auto in=LevelInputOf(r,r.registration.surface,lines);
        in.seam_line_lambda.reset();CHECK(ThrowsInvalid([&]{(void)ex::SelectGeometryLevel(in);}));
        in.seam_line_lambda=std::numeric_limits<double>::quiet_NaN();CHECK(ThrowsInvalid([&]{(void)ex::SelectGeometryLevel(in);}));
        in.seam_line_lambda=-std::numeric_limits<double>::infinity();CHECK(ThrowsInvalid([&]{(void)ex::SelectGeometryLevel(in);}));
        auto untrusted=r.registration.registration;untrusted.state=cr::RegistrationState::undetermined;
        in.registration=&untrusted;in.seam_line_lambda.reset();
        CHECK(!Throws([&]{(void)ex::SelectGeometryLevel(in);}) && ex::SelectGeometryLevel(in).level==ex::GeometryLevel::g4);
    }
    // (i) A plane that turns away from camera A across the seam (f = 1 - slope_x lambda <= 0): decided without a throw, below G1 and G2, with the reason;
    // a given position (automatic or by hand) is the level and the reason is not the level's.
    {
        // slope_x lambda of 1.5 and 2 (f = -0.5 and -1; exactly 1 can round to an f just above 0).
        for(const double f:{-0.5,-1.0}){
            auto away=r.registration.surface;away.plane={2,(1.0-f)/lambda,-0.005};away.tilt_deg=TiltDegOf(away.plane);
            CHECK(ThrowsInvalid([&]{(void)cr::SurfaceAppliedAcrossWidthOfLambda(away.plane,lambda);}));
            auto in=LevelInputOf(r,away,lines);in.parallax=&r.registration.parallax;
            ex::GeometryLevelDecision d;
            CHECK(!Throws([&]{d=ex::SelectGeometryLevel(in);}));
            CHECK(d.level==ex::GeometryLevel::g4 && d.reasons==std::vector<std::string>{"surface-rule-failed"} && !d.estimate_hit);
            const auto live=Position(ex::ConfirmedPositionSource::auto_button,kPositionPose,ex::SurfacePlane{1,0,0});
            in.confirmed_position=&live;
            d=ex::SelectGeometryLevel(in);
            CHECK(d.level==ex::GeometryLevel::confirmed && d.reasons.empty() && !d.estimate_hit);   // a given position: the reason is not the level's
            const auto hand=Position(ex::ConfirmedPositionSource::manual,kPositionPose,ex::SurfacePlane{1,0,0});
            in.confirmed_position=&hand;
            d=ex::SelectGeometryLevel(in);
            CHECK(d.level==ex::GeometryLevel::confirmed && d.reasons.empty() && !d.estimate_hit);
            // The record of the capture without a position: v10 writes and reads the reason; v9 has no such reason; the reason where the plane can be
            // turned is refused.
            in.confirmed_position=nullptr;
            auto rec=r;rec.registration.surface=away;rec.registration.level=ex::SelectGeometryLevel(in);rec.registration.seam_line_lambda=lambda;
            ex::DeriveSavedFixedCompositeRegistration(rec,kHash);
            CHECK(Reads(ReportTextV10(rec)));
            if(!Reads(ReportTextV10(rec)))std::cerr<<"  "<<ReadRefusal(ReportTextV10(rec))<<'\n';
            CHECK(!Reads(ReportTextV9(rec)));
            auto turnable=rec;turnable.registration.surface=r.registration.surface;ex::DeriveSavedFixedCompositeRegistration(turnable,kHash);
            CHECK(Throws([&]{(void)ex::FixedCompositeRegistrationJson(turnable,ex::RegistrationReportFormat::v10);}));
            // The reason is there once, from a trusted estimate, and never at G1 or G2: the v10 writer refuses each, and the reader refuses the reason twice,
            // both for the reason (no other check refuses first).
            const auto written_refusal=[](const ex::SavedFixedCompositeRegistration& x)->std::string{
                try{(void)ex::FixedCompositeRegistrationJson(x,ex::RegistrationReportFormat::v10);}catch(const std::logic_error& e){return e.what();}catch(...){return "another exception";}
                return "";
            };
            const auto for_the_reason=[](const std::string& s){const std::string tail="surface rule reason";return s.size()>=tail.size() && s.compare(s.size()-tail.size(),tail.size(),tail)==0;};
            auto twice=rec;twice.registration.level.reasons.emplace_back("surface-rule-failed");
            CHECK(for_the_reason(written_refusal(twice)));
            {
                auto text=ReportTextV10(rec);
                const std::string once="\"reasons\":[\"surface-rule-failed\"]";
                const auto at=text.find(once);
                CHECK(at!=std::string::npos && text.find(once,at+1)==std::string::npos);
                if(at!=std::string::npos)text.replace(at,once.size(),"\"reasons\":[\"surface-rule-failed\",\"surface-rule-failed\"]");
                const auto refusal=ReadRefusal(text);
                CHECK(refusal.find("surface rule reason")!=std::string::npos);
                if(refusal.find("surface rule reason")==std::string::npos)std::cerr<<"  "<<refusal<<'\n';
            }
            auto untrusted=rec;untrusted.registration.registration.state=cr::RegistrationState::undetermined;
            CHECK(for_the_reason(written_refusal(untrusted)));
            auto at_g2=AsV10(r,lambda);at_g2.registration.level.reasons={"surface-rule-failed"};
            CHECK(at_g2.registration.level.level==ex::GeometryLevel::g2 && written_refusal(AsV10(r,lambda)).empty() && for_the_reason(written_refusal(at_g2)));
        }
    }
    // A lambda that is not finite (camera A's centre as good as on the table) is an input error of the capture: refused before the level is chosen
    // (the cheap check is never asked) and before anything is drawn.
    {
        const auto a=rig::Raw(g.a,false),b=rig::Raw(g.b,false);
        auto q=Request(g,a,b,4);
        const double height=1e-307;
        const double cx=(rig::kW-1)/2.0,cy=(rig::kH-1)/2.0;
        const render::CameraProjection low(render::CameraIntrinsics(rig::kFocal,rig::kFocal,cx,cy),rig::kLens,render::Matrix3{rig::kFocal,0,cx*height,0,rig::kFocal,cy*height,0,0,height});
        const render::DocumentRenderParameters parameters{g.raster,low,g.b,a0::m2::StitchLayout::camera_a_left_camera_b_right,render::Resampling::bilinear};
        const bool not_finite=[&]{
            try{return !std::isfinite(cr::SeamLineLambda(cr::PoseModel(low).Centre({}),cr::SurfaceOriginMm(g.raster,q.estimator.geometry.seam_column)));}
            catch(const std::invalid_argument&){return true;}
        }();
        CHECK(not_finite);
        q.parameters=&parameters;
        int asked=0;
        q.cover_check=[&asked,inner=q.cover_check](const ex::RegisteredMapping& m){++asked;return inner(m);};
        CHECK(ThrowsInvalid([&]{(void)ex::PrepareCaptureRegistration(q);}) && asked==0);
    }
}


// ---- The report v11: the photo correction, the composite fallback and the warning tolerance ----
// A report v11 text of a record: what a capture that writes v11 writes (the v10 record with three more members).
A0_TEST_OWN_FRAME std::string ReportTextV11(const ex::SavedFixedCompositeRegistration& r){
    return "{\"schema\":\"a0.uncalibrated-still-review.v11\",\"fixedCompositeRegistration\":"+ex::FixedCompositeRegistrationJson(r,ex::RegistrationReportFormat::v11)+
        ",\"warnings\":"+ex::RegistrationWarningsJson(r.warnings)+",\"assessment\":"+ex::RegistrationAssessmentJson(r.assessment)+"}";
}
// What the v11 writer refuses a record with, or empty.
A0_TEST_OWN_FRAME std::string WriterRefusal(const ex::SavedFixedCompositeRegistration& r,ex::RegistrationReportFormat format=ex::RegistrationReportFormat::v11){
    try{(void)ex::FixedCompositeRegistrationJson(r,format);}catch(const std::logic_error& e){return e.what();}catch(const std::exception&){return "another exception";}
    return {};
}
// The numbers of the tests are made up: a lower limit of the seam difference of 2.5, a seam gate line of 1 and a guard band of 0.25 (Lines()).
constexpr double kMadeUpLowerLimit=2.5;
// What the seam gate says of a composite with this maximum (output px): fail by displacement when the maximum plus the guard band is past the line,
// else pass. No maximum: the gate did not run.
A0_TEST_OWN_FRAME ex::PhotoCorrectionGate GateWith(std::optional<double> maximum){
    ex::PhotoCorrectionGate g;
    if(!maximum)return g;
    g.maximum_px=maximum;
    if(*maximum+Lines().seam_guard_band_px>Lines().seam_limit_px){g.state=rg::GateState::fail;g.cause=rg::GateCause::displacement;}
    else{g.state=rg::GateState::pass;g.cause=rg::GateCause::none;}
    return g;
}
fx::PhotoGateSpec GateSpecOf(const ex::PhotoCorrectionGate& g){
    return fx::PhotoGateSpec{std::string(rg::GateStateCode(g.state)),std::string(rg::GateCauseCode(g.cause)),g.maximum_px,g.placement_mismatch};
}
ex::PhotoCorrectionGate GateOfSpec(const fx::PhotoGateSpec& s){
    ex::PhotoCorrectionGate g;
    g.state=*rg::ParseGateState(s.state);g.cause=*rg::ParseGateCause(s.cause);g.maximum_px=s.maximum_px;g.placement_mismatch=s.placement_mismatch;
    return g;
}
// The record's gate as GateWith says it.
A0_TEST_OWN_FRAME void SetReportGate(ex::SavedFixedCompositeRegistration& r,const ex::PhotoCorrectionGate& g){
    auto& c=r.registration;
    c.gate=PassedGate();c.time_budget=AllStages();r.seam_gate_json=kSeamGateText;
    if(g.state==rg::GateState::not_run){
        c.gate=rg::RegistrationGateResult{};c.gate.state=rg::GateState::not_run;
        c.time_budget.planned.pop_back();c.time_budget.skipped.push_back({ex::ReviewStage::gate,"time-budget"});
        r.seam_gate_json.reset();
        return;
    }
    c.gate.after.maximum_px=g.maximum_px;c.gate.before=c.gate.after;
    if(g.state==rg::GateState::fail){
        c.gate.state=rg::GateState::fail;c.gate.cause=rg::GateCause::displacement;c.gate.remedy=std::string(rg::GateCauseRemedy(g.cause));
        r.seam_gate_json="{\"schema\":\"a0.seam-gate.v1\",\"state\":\"fail\"}";
    }
    if(g.placement_mismatch)c.gate.findings.push_back({"global-placement-mismatch","retake"});
}
// The twelve rows of the decision's table, as a capture of that row would record them: the numbers the record needs (row 1 is a capture that was not
// given a position of its condition, row 12 the one that corrected it).
struct V11Row {
    std::optional<double> lower_limit,difference;
    std::optional<double> given_maximum;   // the gate on the composite made first (empty: the gate did not run)
    bool remade{false};
    std::optional<double> remade_maximum;
};
V11Row RowNumbers(int row){
    V11Row n;
    n.given_maximum=0.4;
    if(row>=2)n.difference=3.0;
    if(row>=3)n.lower_limit=kMadeUpLowerLimit;
    if(row==2)n.difference=3.0;
    if(row==4)n.difference=std::nullopt;
    if(row==6)n.difference=2.0;
    if(row==7)n.given_maximum=std::nullopt;
    if(row==8)n.given_maximum=0.5;
    if(row>=9)n.given_maximum=2.0;
    if(row>=10)n.remade=true;
    if(row==11)n.remade_maximum=1.9;
    if(row==12)n.remade_maximum=0.5;
    return n;
}
const std::array<const char*,12> kOutcomeCodes{"not-given","kept-not-enabled","kept-by-hand","kept-estimate-not-verified","kept-beyond-range","kept-difference-within-band",
    "kept-gate-unmeasured","kept-gate-within-line","kept-time-budget","kept-remade-unmeasured","kept-no-improvement","corrected"};
// The mapping the correction gives the position: the estimate's pose and its plane turned about the seam line.
fx::PhotoCorrectionSpec::Mapping CorrectedMappingOf(double lambda){
    const auto base=Record(ex::GeometryLevel::g2);
    const auto& pose=base.registration.registration.pose;
    const auto plane=cr::SurfaceAppliedAcrossWidthOfLambda(base.registration.surface.plane,lambda);
    return fx::PhotoCorrectionSpec::Mapping{fx::Pose{pose.rx_deg,pose.ry_deg,pose.rz_deg,pose.tx_mm,pose.ty_mm,pose.tz_percent},plane.h0_mm,plane.slope_x,plane.slope_y};
}
// What a capture of this row records (the text's members, as the document gives them).
A0_TEST_OWN_FRAME fx::PhotoCorrectionSpec SpecOfRow(int row,double lambda){
    const auto n=RowNumbers(row);
    fx::PhotoCorrectionSpec s;
    s.outcome=kOutcomeCodes[row-1];s.minimum_difference_px=n.lower_limit;s.seam_difference_px=n.difference;
    s.given_gate=GateSpecOf(GateWith(n.given_maximum));
    if(n.remade)s.remade_gate=GateSpecOf(GateWith(n.remade_maximum));
    if(row==12)s.corrected_mapping=CorrectedMappingOf(lambda);
    s.tolerance_px=Lines().seam_limit_px;s.tolerance_source="seam-line";
    return s;
}
// The record of a capture of `row` (its position, its estimate, its level and its gate) that records `spec` as its three v11 members: the same spec
// as SpecOfRow gives is a consistent record, any other is the record of that row with a claim that may not fit.
A0_TEST_OWN_FRAME ex::SavedFixedCompositeRegistration RecordOfRow(int row,const fx::PhotoCorrectionSpec& spec,double lambda){
    const auto n=RowNumbers(row);
    auto r=Record(ex::GeometryLevel::g2);
    auto& c=r.registration;
    c.seam_line_lambda=lambda;
    if(row>=2){
        const auto position=Position(row==3?ex::ConfirmedPositionSource::manual:ex::ConfirmedPositionSource::auto_button,kPositionPose,ex::SurfacePlane{1,0,-0.00390625});
        c.confirmed_position=position;
        c.confirmed_check=ex::ConfirmedPositionCheck{row!=12,n.difference};
        if(row==12){
            c.level.level=ex::GeometryLevel::photo_corrected;
            c.level.mapping={c.registration.pose,cr::SurfaceAppliedAcrossWidthOfLambda(c.surface.plane,lambda),std::nullopt};
        }else{
            c.level.level=ex::GeometryLevel::confirmed;c.level.mapping=ex::ConfirmedMappingOf(position);
        }
    }else{
        c.level.mapping.surface=cr::SurfaceAppliedAcrossWidthOfLambda(c.surface.plane,lambda);
    }
    if(row==5){   // the estimate is trusted and beyond a range
        c.registration.state=cr::RegistrationState::out_of_envelope;c.registration.pose.tx_mm=r.base_pose.tx_mm+20;
    }
    SetReportGate(r,row==12?GateWith(n.remade_maximum):GateWith(n.given_maximum));
    ex::PhotoCorrectionRecord p;
    p.outcome=spec.outcome;p.minimum_difference_px=spec.minimum_difference_px;p.seam_difference_px=spec.seam_difference_px;
    p.given_gate=GateOfSpec(spec.given_gate);
    if(spec.remade_gate)p.remade_gate=GateOfSpec(*spec.remade_gate);
    if(spec.corrected_mapping){const auto& m=*spec.corrected_mapping;
        p.corrected_mapping=ex::RegisteredMapping{cr::PoseParameters{m.pose.rx_deg,m.pose.ry_deg,m.pose.rz_deg,m.pose.tx_mm,m.pose.ty_mm,m.pose.tz_percent},ex::SurfacePlane{m.h0_mm,m.slope_x,m.slope_y},std::nullopt};}
    c.photo_correction=std::move(p);c.composite_fallback=spec.fallback;
    c.warning_tolerance=ex::WarningToleranceRecord{spec.tolerance_px,spec.tolerance_source};
    ex::DeriveSavedFixedCompositeRegistration(r,kHash);
    return r;
}
A0_TEST_OWN_FRAME ex::SavedFixedCompositeRegistration RecordOfRow(int row,double lambda){return RecordOfRow(row,SpecOfRow(row,lambda),lambda);}

// The text of one member of a report text, as written (an object, or null).
std::string MemberOf(const std::string& text,const std::string& key){
    const auto name="\""+key+"\":";
    const auto at=text.find(name);
    if(at==std::string::npos)return {};
    const auto begin=at+name.size();
    if(text.compare(begin,4,"null")==0)return "null";
    int depth=0;
    for(auto i=begin;i<text.size();++i){
        if(text[i]=='{')++depth;
        else if(text[i]=='}' && --depth==0)return text.substr(begin,i+1-begin);
    }
    return {};
}
// Positions of the condition's own that the capture's entrance refuses: a slope across the width, and a hand position past the envelope.
ex::ConfirmedPosition SlopedPosition(){return Position(ex::ConfirmedPositionSource::auto_button,kPositionPose,ex::SurfacePlane{1,0.0078125,0});}
ex::ConfirmedPosition FarHandPosition(){
    auto pose=kPositionPose;pose.tx_mm+=50;
    return Position(ex::ConfirmedPositionSource::manual,pose,ex::SurfacePlane{1,0,-0.00390625});
}
// The record made at the level G4 with no estimate kept (the condition's own mapping), as a capture that made its composite without one records it.
void AtG4(ex::SavedFixedCompositeRegistration& r){
    const auto g4=Record(ex::GeometryLevel::g4);
    auto& c=r.registration;
    c.registration=g4.registration.registration;c.surface=g4.registration.surface;c.parallax=g4.registration.parallax;
    c.coarse_shift=g4.registration.coarse_shift;c.level=g4.registration.level;
    ex::DeriveSavedFixedCompositeRegistration(r,kHash);
}
// A record of a composite made by a last resort, as the table of the formats document gives its stage, position, used flag and outcome row.
A0_TEST_OWN_FRAME ex::SavedFixedCompositeRegistration RecordOfFallback(const std::string& code,double lambda){
    ex::SavedFixedCompositeRegistration r;
    if(code=="position-refused"){          // the position was refused: no confirmed one, a refused one, level G4, row 1
        r=RecordOfRow(1,lambda);AtG4(r);r.registration.refused_position=ex::RefusedPositionRecord{SlopedPosition()};
    }else if(code=="condition-mapping-uncovered"){   // made with the estimate's mapping at G2, the position kept as given, gate not run
        r=RecordOfRow(7,lambda);r.registration.level=RecordOfRow(1,lambda).registration.level;r.registration.confirmed_check->used=false;
    }else if(code=="base-pose-beyond-range"){       // no estimate kept, G4, the position kept as given
        r=RecordOfRow(4,lambda);AtG4(r);r.registration.confirmed_check->used=false;
    }else if(code=="record-rederived"){            // the record was made again: the gates did not run
        r=RecordOfRow(7,lambda);
    }else{                                         // redrawn
        r=RecordOfRow(4,lambda);AtG4(r);r.registration.confirmed_check->used=false;SetReportGate(r,GateWith(std::nullopt));
    }
    r.registration.composite_fallback=code;
    ex::DeriveSavedFixedCompositeRegistration(r,kHash);
    return r;
}
// A row 5 record whose estimate is verified and whose plane is past the surface envelope (the range is exceeded by the surface alone).
A0_TEST_OWN_FRAME ex::SavedFixedCompositeRegistration SurfaceBeyondRow5(const fx::PhotoCorrectionSpec& spec,double lambda){
    auto r=RecordOfRow(5,spec,lambda);
    auto& c=r.registration;
    c.registration.state=cr::RegistrationState::verified;c.registration.pose=Record(ex::GeometryLevel::g2).registration.registration.pose;
    c.surface.plane.h0_mm=50;
    ex::DeriveSavedFixedCompositeRegistration(r,kHash);
    return r;
}

A0_TEST_OWN_FRAME void ReportV11Codes(){
    std::cout<<"report v11: the codes\n";
    // The twelve outcomes in the order of the decision's table, spelled as it spells them; no other text is one (exact match).
    namespace phc=a0::m2::experimental::photo_correction;
    CHECK(phc::kAllOutcomes.size()==12);
    for(std::size_t i=0;i<12;++i){
        CHECK(phc::OutcomeCode(phc::kAllOutcomes[i])==kOutcomeCodes[i] && ex::PhotoCorrectionOutcomeRow(kOutcomeCodes[i])==static_cast<int>(i)+1);
        for(std::size_t j=0;j<i;++j)CHECK(phc::OutcomeCode(phc::kAllOutcomes[i])!=phc::OutcomeCode(phc::kAllOutcomes[j]));
        const std::string code=kOutcomeCodes[i];
        CHECK(code.find_first_not_of("abcdefghijklmnopqrstuvwxyz-")==std::string::npos && code.front()!='-' && code.back()!='-');
    }
    CHECK(ex::kPhotoCorrectionRowCorrected==12 && std::string(kOutcomeCodes[ex::kPhotoCorrectionRowCorrected-1])=="corrected");
    for(const char* other:{"","Corrected","corrected ","kept_by_hand","kept-by-hand\n","kept","not_given"})CHECK(ex::PhotoCorrectionOutcomeRow(other)==0);
    // The five reasons of a composite made by a last resort, and the two places a tolerance comes from.
    CHECK(ex::kCompositeFallbackCodes.size()==5);
    for(const auto code:ex::kCompositeFallbackCodes)CHECK(ex::IsCompositeFallbackCode(code));
    for(const char* other:{"","Redrawn","redrawn ","record_rederived","unknown"})CHECK(!ex::IsCompositeFallbackCode(other));
    CHECK(ex::kWarningToleranceSeamLine=="seam-line" && ex::kWarningToleranceCondition=="condition");
    // The level: a code of its own, which no older level has.
    CHECK(ex::GeometryLevelCode(ex::GeometryLevel::photo_corrected)=="photo-corrected" && ex::ParseGeometryLevel("photo-corrected")==ex::GeometryLevel::photo_corrected);
    CHECK(!ex::ParseGeometryLevel("Photo-corrected") && !ex::ParseGeometryLevel("photo_corrected") && !ex::ParseGeometryLevel(""));
    for(const auto level:{ex::GeometryLevel::g1,ex::GeometryLevel::g2,ex::GeometryLevel::g3,ex::GeometryLevel::g4,ex::GeometryLevel::confirmed,ex::GeometryLevel::photo_corrected})
        CHECK(ex::ParseGeometryLevel(ex::GeometryLevelCode(level))==level);
}

// What a text with the members of `spec` in place of the members of `of` is read as: the refusal (empty when it is read).
A0_TEST_OWN_FRAME std::string RefusalWithSpec(const std::string& valid,const fx::PhotoCorrectionSpec& of,const fx::PhotoCorrectionSpec& spec,int line){
    return ReadRefusal(ReplacedOnce(valid,fx::ReportV11MembersJson(of),fx::ReportV11MembersJson(spec),line));
}

// The checks of the report v11 below are in functions of their own: one function that holds them all has a stack frame that is larger than the stack.
A0_TEST_OWN_FRAME void ReportV11BeyondRange(double lambda){
    {   // an estimate beyond a range is row 5 (with a difference or without one), never row 4 or a later row
        const auto spec=SpecOfRow(5,lambda);
        CHECK(WriterRefusal(RecordOfRow(5,spec,lambda)).empty() && Reads(ReportTextV11(RecordOfRow(5,spec,lambda))));
        auto later=spec;later.outcome="kept-difference-within-band";later.minimum_difference_px=3.25;
        CHECK(WriterRefusal(RecordOfRow(5,later,lambda))=="report v11 record is not consistent: photo correction range");
        CHECK(RefusalWithSpec(ReportTextV11(RecordOfRow(5,spec,lambda)),spec,later,__LINE__)=="report v11: photo correction range");
        // Without a difference (the condition does not apply a range beyond, so no candidate was made to measure one): row 5 as well.
        auto none=spec;none.seam_difference_px.reset();
        auto no_difference=RecordOfRow(5,none,lambda);no_difference.registration.confirmed_check->seam_difference_px.reset();
        ex::DeriveSavedFixedCompositeRegistration(no_difference,kHash);
        CHECK(WriterRefusal(no_difference).empty() && Reads(ReportTextV11(no_difference)));
        // Row 4 refuses it, with a difference or without.
        auto as_row4=none;as_row4.outcome="kept-estimate-not-verified";
        auto row4_record=RecordOfRow(5,as_row4,lambda);row4_record.registration.confirmed_check->seam_difference_px.reset();
        ex::DeriveSavedFixedCompositeRegistration(row4_record,kHash);
        CHECK(WriterRefusal(row4_record)=="report v11 record is not consistent: photo correction row 4");
        CHECK(RefusalWithSpec(ReportTextV11(no_difference),none,as_row4,__LINE__)=="report v11: photo correction row 4");
        // A verified estimate whose plane alone is past the surface envelope is beyond the range too: row 5, and no later row.
        const auto by_surface=SurfaceBeyondRow5(spec,lambda);
        CHECK(WriterRefusal(by_surface).empty() && Reads(ReportTextV11(by_surface)));
        CHECK(WriterRefusal(SurfaceBeyondRow5(later,lambda))=="report v11 record is not consistent: photo correction range");
        CHECK(RefusalWithSpec(ReportTextV11(by_surface),spec,later,__LINE__)=="report v11: photo correction range");
    }
}
A0_TEST_OWN_FRAME void ReportV11LevelRule(double lambda){
    {   // a position that was given and kept has a level chosen from the confirmed one and G4: another level is refused, by the writer and by the reader
        auto by_level=RecordOfRow(8,lambda);
        const auto g2=RecordOfRow(1,lambda);   // a record at G2 (the level and its mapping)
        by_level.registration.level=g2.registration.level;by_level.registration.confirmed_check->used=false;
        CHECK(by_level.registration.level.level==ex::GeometryLevel::g2);
        // The same record as a composite made by a last resort has no such rule, so its text can be written; the text without the code is the
        // record the reader must refuse. The code is one that the table of the formats document puts at G2.
        auto by_fallback=by_level;by_fallback.registration.composite_fallback="condition-mapping-uncovered";
        ex::DeriveSavedFixedCompositeRegistration(by_fallback,kHash);
        CHECK(WriterRefusal(by_fallback).empty());
        ex::DeriveSavedFixedCompositeRegistration(by_level,kHash);
        CHECK(WriterRefusal(by_level)=="report v11 record is not consistent: photo correction level");
        const auto text=ReportTextV11(by_fallback);
        CHECK(Reads(text));
        CHECK(ReadRefusal(ReplacedOnce(text,"\"compositeFallback\":\"condition-mapping-uncovered\"","\"compositeFallback\":null",__LINE__))=="report v11: photo correction level");
        // The record at the confirmed level (the row's own) and the one at G4 are read.
        auto at_g4=RecordOfRow(8,lambda);at_g4.registration.level=Record(ex::GeometryLevel::g4).registration.level;at_g4.registration.confirmed_check->used=false;
        ex::DeriveSavedFixedCompositeRegistration(at_g4,kHash);
        CHECK(WriterRefusal(at_g4).empty() && Reads(ReportTextV11(at_g4)));
    }
}
A0_TEST_OWN_FRAME void ReportV11Fallbacks(double lambda){
    // Each reason as the table of the formats document has it (the stage, the position, the used flag and the outcome row of the reason).
    for(const auto code:ex::kCompositeFallbackCodes){
        const auto r=RecordOfFallback(std::string(code),lambda);
        const auto refusal=WriterRefusal(r);
        CHECK(refusal.empty());
        if(!refusal.empty()){std::cerr<<"  "<<code<<": "<<refusal<<'\n';continue;}
        const auto text=ReportTextV11(r);
        CHECK(Reads(text));
        if(!Reads(text)){std::cerr<<"  "<<code<<": "<<ReadRefusal(text)<<'\n';continue;}
        const auto back=ex::ReadFixedCompositeRegistrationReport(text,kHash);
        CHECK(ReportTextV11(back)==text && text.find("\"compositeFallback\":\""+std::string(code)+"\",")!=std::string::npos &&
            back.registration.refused_position.has_value()==(code=="position-refused"));
    }
    {   // The refused position: the member is null, or holds the position as it was given (a position that a report can carry)
        for(const auto& refused:{ex::RefusedPositionRecord{SlopedPosition()},ex::RefusedPositionRecord{FarHandPosition()},ex::RefusedPositionRecord{}}){
            auto r=RecordOfFallback("position-refused",lambda);r.registration.refused_position=refused;
            const auto refusal=WriterRefusal(r);
            CHECK(refusal.empty());
            if(!refusal.empty()){std::cerr<<"  refused position: "<<refusal<<'\n';continue;}
            const auto text=ReportTextV11(r);
            CHECK(Reads(text));
            if(Reads(text)){
                const auto back=ex::ReadFixedCompositeRegistrationReport(text,kHash);
                CHECK(ReportTextV11(back)==text && back.registration.refused_position && back.registration.refused_position->position.has_value()==refused.position.has_value());
            }
        }
        const auto base=RecordOfFallback("position-refused",lambda);
        const auto text=ReportTextV11(base);
        const auto refused_json=MemberOf(text,"refusedPosition");
        CHECK(refused_json.rfind("{\"position\":{",0)==0);
        auto spec=SpecOfRow(1,lambda);spec.fallback="position-refused";spec.refused_position_json=refused_json;
        CHECK(text.find(fx::ReportV11MembersJson(spec))!=std::string::npos);
        // The rules of the member, by the writer and by the reader, each with its name (members of the spec changed: the reader's text).
        const auto reader=[&](const fx::PhotoCorrectionSpec& changed,int line){return RefusalWithSpec(text,spec,changed,line);};
        {auto changed=spec;changed.fallback.reset();
         auto r=base;r.registration.composite_fallback.reset();
         CHECK(WriterRefusal(r)=="report v11 record is not consistent: refused position without a fallback" && reader(changed,__LINE__)=="report v11: refused position without a fallback");}
        {auto changed=spec;changed.outcome="kept-not-enabled";
         auto r=base;r.registration.photo_correction->outcome="kept-not-enabled";
         CHECK(WriterRefusal(r)=="report v11 record is not consistent: refused position outcome" && reader(changed,__LINE__)=="report v11: refused position outcome");}
        {auto changed=spec;changed.refused_position_json="null";
         auto r=base;r.registration.refused_position.reset();
         CHECK(WriterRefusal(r)=="report v11 record is not consistent: composite fallback without the refused position" && reader(changed,__LINE__)=="report v11: composite fallback without the refused position");}
        // A refused position and a confirmed one together: the segments of a record that was given a position.
        {
            const auto given=RecordOfRow(12,lambda);
            const auto given_text=ReportTextV11(given);
            // The check without its difference (a difference needs a trusted estimate, which a composite without one does not have).
            const auto check_text=ReplacedOnce(MemberOf(given_text,"confirmedPositionCheck"),"\"seamDifferencePx\":3}","\"seamDifferencePx\":null}",__LINE__);
            const auto given_members="\"confirmedPosition\":"+MemberOf(given_text,"confirmedPosition")+",\"confirmedPositionCheck\":"+check_text;
            auto r=base;
            r.registration.confirmed_position=given.registration.confirmed_position;r.registration.confirmed_check=given.registration.confirmed_check;
            CHECK(WriterRefusal(r)=="report v11 record is not consistent: refused position with a position");
            CHECK(ReadRefusal(ReplacedOnce(text,"\"confirmedPosition\":null,\"confirmedPositionCheck\":null",given_members,__LINE__))=="report v11: refused position with a position");
            // A position that the entrance lets through is not a refused one (the confirmed position of a given record, in range, no slope).
            auto passes=base;passes.registration.refused_position=ex::RefusedPositionRecord{*given.registration.confirmed_position};
            CHECK(WriterRefusal(passes)=="report v11 record is not consistent: refused position not refused");
            CHECK(ReadRefusal(ReplacedOnce(text,"\"refusedPosition\":"+refused_json,"\"refusedPosition\":{\"position\":"+MemberOf(given_text,"confirmedPosition")+"}",__LINE__))==
                "report v11: refused position not refused");
        }
        // A position of another condition is not the condition's own refusal.
        {
            auto other=SlopedPosition();other.condition_sha256=fx::Hex64('8');
            auto r=base;r.registration.refused_position=ex::RefusedPositionRecord{other};
            CHECK(WriterRefusal(r)=="report v11 record is not consistent: refused position condition");
            auto other_json=refused_json;
            const auto at=other_json.find(fx::Hex64('7'));
            CHECK(at!=std::string::npos);
            if(at!=std::string::npos){
                other_json.replace(at,64,fx::Hex64('8'));
                CHECK(ReadRefusal(ReplacedOnce(text,"\"refusedPosition\":"+refused_json,"\"refusedPosition\":"+other_json,__LINE__))=="report v11: refused position condition");
            }
        }
        // A position that a report cannot carry is not written.
        {
            auto bad=SlopedPosition();bad.mapping.pose.tx_mm=std::numeric_limits<double>::quiet_NaN();
            auto r=base;r.registration.refused_position=ex::RefusedPositionRecord{bad};
            CHECK(WriterRefusal(r)=="report v11 record is not consistent: position not finite");
        }
    }
}

// The gates of the photo correction record whether the seam gate found the placement contradicted (placementMismatch): copied from the gate,
// written and read back, compared with the report's gate as the state, the cause and the maximum are, and never true for a gate that did not run.
A0_TEST_OWN_FRAME void ReportV11PlacementMismatch(double lambda){
    {   // The copy of a gate's result.
        rg::RegistrationGateResult gate;
        gate.state=rg::GateState::fail;gate.cause=rg::GateCause::displacement;gate.after.maximum_px=0.5;
        CHECK(!ex::PhotoCorrectionGateOf(gate).placement_mismatch);
        gate.findings.push_back({"global-placement-mismatch","retake"});
        const auto copy=ex::PhotoCorrectionGateOf(gate);
        CHECK(copy.state==rg::GateState::fail && copy.cause==rg::GateCause::displacement && copy.maximum_px && *copy.maximum_px==0.5 && copy.placement_mismatch);
        CHECK(rg::PlacementContradicted(gate));
        rg::RegistrationGateResult not_run;not_run.findings.push_back({"global-placement-mismatch","retake"});
        CHECK(!ex::PhotoCorrectionGateOf(not_run).placement_mismatch);
    }
    // The first composite's placement contradicted (a failure by displacement with the maximum inside the line): the report's gate has the
    // finding, and the record's member says so. Its gate calls for a remake, so the record is one of row 9 on (here row 9, no time for the remake);
    // the same record at row 8 is refused.
    ex::PhotoCorrectionGate first=GateWith(0.5);
    first.state=rg::GateState::fail;first.cause=rg::GateCause::displacement;first.placement_mismatch=true;
    auto spec=SpecOfRow(9,lambda);spec.given_gate=GateSpecOf(first);
    auto r=RecordOfRow(9,spec,lambda);
    SetReportGate(r,first);ex::DeriveSavedFixedCompositeRegistration(r,kHash);
    CHECK(WriterRefusal(r).empty());
    {
        auto at8=SpecOfRow(8,lambda);at8.given_gate=GateSpecOf(first);
        auto r8=RecordOfRow(8,at8,lambda);
        SetReportGate(r8,first);ex::DeriveSavedFixedCompositeRegistration(r8,kHash);
        CHECK(WriterRefusal(r8)=="report v11 record is not consistent: photo correction row 8 line");
        const auto text8=ReplacedOnce(ReportTextV11(r),"\"outcome\":\"kept-time-budget\"","\"outcome\":\"kept-gate-within-line\"",__LINE__);
        CHECK(ReadRefusal(text8)=="report v11: photo correction row 8 line");
    }
    const auto text=ReportTextV11(r);
    CHECK(Reads(text));
    CHECK(text.find("\"givenGate\":{\"state\":\"fail\",\"cause\":\"displacement\",\"maximumPx\":0.5,\"placementMismatch\":true}")!=std::string::npos);
    const auto back=ex::ReadFixedCompositeRegistrationReport(text,kHash);
    CHECK(back.registration.photo_correction && back.registration.photo_correction->given_gate.placement_mismatch);
    CHECK(ReportTextV11(back)==text);
    // The warning placement-mismatch, the member and the report's gate go together: the record above has one warning of that name, its member
    // is true and its report's gate has the finding; the record of the same row without the contradiction has none of the three.
    {
        const auto count=[](const ex::SavedFixedCompositeRegistration& x){
            return std::count_if(x.warnings.begin(),x.warnings.end(),[](const ex::RegistrationWarning& w){return w.code==ex::WarningCode::placement_mismatch;});
        };
        CHECK(count(r)==1 && r.registration.photo_correction->given_gate.placement_mismatch && rg::PlacementContradicted(r.registration.gate));
        auto plain=SpecOfRow(9,lambda);auto quiet_gate=first;quiet_gate.placement_mismatch=false;plain.given_gate=GateSpecOf(quiet_gate);
        auto quiet=RecordOfRow(9,plain,lambda);
        SetReportGate(quiet,quiet_gate);ex::DeriveSavedFixedCompositeRegistration(quiet,kHash);
        CHECK(count(quiet)==0 && !quiet.registration.photo_correction->given_gate.placement_mismatch && !rg::PlacementContradicted(quiet.registration.gate));
    }
    // The member is false when the gate found no contradiction, and it is not optional.
    {
        const auto plain=ReportTextV11(RecordOfRow(8,lambda));
        CHECK(plain.find("\"placementMismatch\":false}")!=std::string::npos && plain.find("\"placementMismatch\":true")==std::string::npos);
        CHECK(!Reads(ReplacedOnce(plain,",\"placementMismatch\":false}","}",__LINE__)));
        CHECK(!Reads(ReplacedOnce(plain,"\"placementMismatch\":false}","\"placementMismatch\":null}",__LINE__)));
    }
    // The member against the report's gate: a record that does not say what the report's gate found is refused by the writer and the reader.
    {   // (a maximum past the line, so that the row's rule holds with the member either way and the comparison with the report's gate decides)
        ex::PhotoCorrectionGate past=GateWith(2.0);past.placement_mismatch=true;
        auto at9=SpecOfRow(9,lambda);at9.given_gate=GateSpecOf(past);
        auto loud=RecordOfRow(9,at9,lambda);
        SetReportGate(loud,past);ex::DeriveSavedFixedCompositeRegistration(loud,kHash);
        CHECK(WriterRefusal(loud).empty());
        auto silent=loud;silent.registration.photo_correction->given_gate.placement_mismatch=false;
        CHECK(WriterRefusal(silent)=="report v11 record is not consistent: photo correction gate against the report's");
        CHECK(ReadRefusal(ReplacedOnce(ReportTextV11(loud),"\"placementMismatch\":true","\"placementMismatch\":false",__LINE__))=="report v11: photo correction gate against the report's");
    }
    // A remade composite whose placement was contradicted is recorded at row 11 (the report's gate is the first composite's, so it is not compared).
    {
        auto remade=SpecOfRow(11,lambda);remade.remade_gate->placement_mismatch=true;
        const auto at11=RecordOfRow(11,remade,lambda);
        CHECK(WriterRefusal(at11).empty() && Reads(ReportTextV11(at11)));
    }
    // The placement mismatch: never on a gate that did not run, and the same as the report's gate for the gate it is compared with. Named in the
    // writer and in the reader, with the record of the row changed in its members only (as ReportV11 does).
    const auto refused=[&](int row,const std::function<void(fx::PhotoCorrectionSpec&)>& change,const std::string& name,int line){
        const auto valid_spec=SpecOfRow(row,lambda);auto changed=valid_spec;change(changed);
        const auto valid_text=ReportTextV11(RecordOfRow(row,valid_spec,lambda));
        Check(WriterRefusal(RecordOfRow(row,changed,lambda))=="report v11 record is not consistent: "+name,("writer refuses "+name).c_str(),line);
        Check(RefusalWithSpec(valid_text,valid_spec,changed,line)=="report v11: "+name,("reader refuses "+name).c_str(),line);
    };
    refused(7,[](fx::PhotoCorrectionSpec& c){c.given_gate.placement_mismatch=true;},"photo correction gate placement",__LINE__);
    refused(10,[](fx::PhotoCorrectionSpec& c){c.remade_gate->placement_mismatch=true;},"photo correction gate placement",__LINE__);
    // A contradicted first composite is never kept at row 8, and a contradicted remake is never taken (the rows' rules come before the comparison
    // with the report's gate).
    refused(8,[](fx::PhotoCorrectionSpec& c){c.given_gate.placement_mismatch=true;},"photo correction row 8 line",__LINE__);
    refused(12,[](fx::PhotoCorrectionSpec& c){c.remade_gate->placement_mismatch=true;},"photo correction remade against the first",__LINE__);
    // The first composite contradicted and the remake not: the remake is taken whatever the two maxima (here a larger one), so row 12 is read and
    // row 11 is refused.
    {
        auto at12=SpecOfRow(12,lambda);at12.given_gate.placement_mismatch=true;at12.remade_gate=GateSpecOf(GateWith(2.5));
        auto r12=RecordOfRow(12,at12,lambda);
        SetReportGate(r12,GateWith(2.5));ex::DeriveSavedFixedCompositeRegistration(r12,kHash);
        CHECK(WriterRefusal(r12).empty() && Reads(ReportTextV11(r12)));
        auto at11=SpecOfRow(11,lambda);at11.given_gate.placement_mismatch=true;at11.remade_gate=GateSpecOf(GateWith(2.5));
        CHECK(WriterRefusal(RecordOfRow(11,at11,lambda))=="report v11 record is not consistent: photo correction remade against the first");
    }
}
// Two named scenes of the remade composite's ruling on its placement. A ruling that could not confirm the placement (the finding
// placement-unverified) and one that a trusted estimate confirmed (verifiedBy estimate) are not a contradicted placement: the gate's copy has
// no placement mismatch, and the decision compares the two maxima as before.
A0_TEST_OWN_FRAME void ReportV11RemadeRulings(){
    namespace phc=a0::m2::experimental::photo_correction;
    const auto remade_ruling=[](rg::GateState state,rg::PlacementBasis basis,bool unverified){
        rg::RegistrationGateResult g;
        g.state=state;g.cause=rg::GateCause::none;g.after.maximum_px=0.5;g.placement=basis;
        if(unverified)g.gate_findings.push_back({"placement-unverified","review-visually"});
        return g;
    };
    const auto decide=[](const ex::PhotoCorrectionGate& remade){
        phc::Input in;
        in.position_given=true;in.minimum_difference_px=2.25;in.estimate_present=true;in.estimate_trusted=true;in.candidate_present=true;
        in.within_range=true;in.difference_px=2.75;in.gate_given_maximum_px=2.5;in.gate_limit_px=1;in.gate_guard_band_px=0.25;
        in.time_budget_allows_remake=true;in.gate_remade_maximum_px=remade.maximum_px;in.gate_remade_placement_mismatch=remade.placement_mismatch;
        return phc::Decide(in).outcome;
    };
    // With the first composite contradicted (the placement contradiction revision): the remake is taken when its own placement is not
    // contradicted, whatever the maxima, both when its ruling could not confirm the placement and when a trusted estimate confirmed it.
    const auto decide_after_contradiction=[](const ex::PhotoCorrectionGate& remade){
        phc::Input in;
        in.position_given=true;in.minimum_difference_px=2.25;in.estimate_present=true;in.estimate_trusted=true;in.candidate_present=true;
        in.within_range=true;in.difference_px=2.75;in.gate_given_maximum_px=0.5;in.gate_given_placement_mismatch=true;in.gate_limit_px=1;
        in.gate_guard_band_px=0.25;in.time_budget_allows_remake=true;in.gate_remade_maximum_px=remade.maximum_px;
        in.gate_remade_placement_mismatch=remade.placement_mismatch;
        return phc::Decide(in).outcome;
    };
    {   // the first composite contradicted, the remade composite's ruling could not confirm its placement: taken (it is not a contradiction)
        auto ruling=remade_ruling(rg::GateState::undetermined,rg::PlacementBasis::none,true);ruling.after.maximum_px=2.5;
        CHECK(decide_after_contradiction(ex::PhotoCorrectionGateOf(ruling))==phc::Outcome::corrected);
    }
    {   // the first composite contradicted, the remade composite's placement confirmed by a trusted estimate: taken
        auto ruling=remade_ruling(rg::GateState::fail,rg::PlacementBasis::estimate,false);ruling.cause=rg::GateCause::displacement;ruling.after.maximum_px=2.5;
        CHECK(decide_after_contradiction(ex::PhotoCorrectionGateOf(ruling))==phc::Outcome::corrected);
    }
    {   // the first composite contradicted and the remade one too: kept
        auto ruling=remade_ruling(rg::GateState::fail,rg::PlacementBasis::none,false);ruling.cause=rg::GateCause::displacement;
        ruling.findings.push_back({"global-placement-mismatch","retake"});
        CHECK(decide_after_contradiction(ex::PhotoCorrectionGateOf(ruling))==phc::Outcome::kept_no_improvement);
    }
    {   // the remade composite's ruling could not confirm its placement
        const auto copy=ex::PhotoCorrectionGateOf(remade_ruling(rg::GateState::undetermined,rg::PlacementBasis::none,true));
        CHECK(!copy.placement_mismatch && copy.state==rg::GateState::undetermined);
        CHECK(decide(copy)==phc::Outcome::corrected);
    }
    {   // the remade composite's placement confirmed by a trusted estimate
        const auto copy=ex::PhotoCorrectionGateOf(remade_ruling(rg::GateState::pass,rg::PlacementBasis::estimate,false));
        CHECK(!copy.placement_mismatch && copy.state==rg::GateState::pass);
        CHECK(decide(copy)==phc::Outcome::corrected);
        auto worse=copy;worse.maximum_px=2.4;   // not better by more than the guard band: kept, as without a ruling on the placement
        CHECK(decide(worse)==phc::Outcome::kept_no_improvement);
    }
}
void ReportV11(){
    std::cout<<"report v11\n";
    ReportV11Codes();
    const double lambda=LambdaOf(Record(ex::GeometryLevel::g2),60);
    // 1. Every row round trips, and the writer writes the members as the document gives them (the fixture's text, made without the writer): after
    // confirmedPositionCheck, before geometryLevel. The number of every member comes back bit for bit, the level photo-corrected is the row 12's alone.
    for(int row=1;row<=12;++row){
        const auto spec=SpecOfRow(row,lambda);
        const auto r=RecordOfRow(row,spec,lambda);
        const std::string refusal=WriterRefusal(r);
        CHECK(refusal.empty());
        if(!refusal.empty()){std::cerr<<"  row "<<row<<": "<<refusal<<'\n';continue;}
        const auto text=ReportTextV11(r);
        CHECK(Reads(text));
        if(!Reads(text)){std::cerr<<"  row "<<row<<": "<<ReadRefusal(text)<<'\n';continue;}
        const auto back=ex::ReadFixedCompositeRegistrationReport(text,kHash);
        CHECK(ReportTextV11(back)==text);
        const auto members=fx::ReportV11MembersJson(spec);
        const auto at=text.find(members);
        CHECK(at!=std::string::npos && text.find(members,at+1)==std::string::npos);
        CHECK(text.compare(at+members.size(),std::string(",\"geometryLevel\":").size(),",\"geometryLevel\":")==0);
        const auto check_at=text.find("\"confirmedPositionCheck\":");
        CHECK(check_at!=std::string::npos && check_at<at && text[at-1]==',');
        CHECK(back.registration.photo_correction && back.registration.photo_correction->outcome==kOutcomeCodes[row-1] && !back.registration.composite_fallback &&
            back.registration.warning_tolerance && back.registration.warning_tolerance->px==Lines().seam_limit_px && back.registration.warning_tolerance->source=="seam-line");
        CHECK((back.registration.level.level==ex::GeometryLevel::photo_corrected)==(row==12) && back.registration.photo_correction->corrected_mapping.has_value()==(row==12));
        if(row==12){
            const auto& q=*back.registration.photo_correction->corrected_mapping;
            CHECK(SameBits(q.pose,back.registration.level.mapping.pose) && SamePlaneBits(q.surface,back.registration.level.mapping.surface) && !q.parallax);
            // A correction is made within the range: the level does not apply an estimate that is beyond it.
            CHECK(!back.registration.level.beyond_envelope_applied && text.find("\"beyondEnvelopeApplied\":false")!=std::string::npos);
            // The position the capture was given is kept as it was given; the corrected mapping is a member of its own.
            CHECK(back.registration.confirmed_position && !SameBits(back.registration.confirmed_position->mapping.pose,q.pose) && back.registration.confirmed_check && !back.registration.confirmed_check->used);
            CHECK(back.registration.level.reasons.empty() && !HasCode(back.warnings,ex::WarningCode::position_from_live) && HasCode(back.warnings,ex::WarningCode::geometry_level));
        }
    }
    std::cout<<"report v11: the older versions\n";
    // 2. The older versions: the readers read what they always read, and a v11 text is not one of theirs (nor theirs a v11's).
    {
        const auto g2=Record(ex::GeometryLevel::g2);
        const auto v10=AsV10(g2,lambda);
        CHECK(Reads(ReportText(g2)) && Reads(ReportTextV9(g2)) && Reads(ReportTextV10(v10)));
        // The v10 writer writes what it wrote: at the levels whose mapping the surface rule does not change, the v9 text of the record with the rule
        // member put in and the schema named v10 (made without the v10 writer), byte for byte.
        for(const auto level:{ex::GeometryLevel::g3,ex::GeometryLevel::g4}){
            const auto plain=Record(level);
            const double l=LambdaOf(plain,200);
            const auto expected=WithRule(ReportTextV9(plain),"a0.uncalibrated-still-review.v9","a0.uncalibrated-still-review.v10",RuleMember(ex::FormatRecordNumber(l)),__LINE__);
            CHECK(ReportTextV10(AsV10(plain,l))==expected && !Throws([&]{(void)ReportTextV10(AsV10(plain,l));}));
        }
        const auto v11_text=ReportTextV11(RecordOfRow(1,lambda));
        const std::string v8="a0.uncalibrated-still-review.v8",v9="a0.uncalibrated-still-review.v9",v10_schema="a0.uncalibrated-still-review.v10",v11="a0.uncalibrated-still-review.v11";
        for(const auto& older:{v8,v9,v10_schema}){
            const auto text=ReplacedOnce(v11_text,v11,older,__LINE__);
            const auto refusal=ReadRefusal(text);
            CHECK(!refusal.empty() && refusal.rfind("report v"+older.substr(older.rfind('v')+1)+": ",0)==0);
        }
        // A v10 text read as v11 lacks the three members.
        const auto as_v11=ReplacedOnce(ReportTextV10(v10),v10_schema,v11,__LINE__);
        CHECK(!Reads(as_v11) && ReadRefusal(as_v11).rfind("report v11: ",0)==0);
        // The older writers refuse a record that is v11's (a member of v11 or the level photo-corrected), naming it; a record without them is theirs.
        const auto r=RecordOfRow(8,lambda);
        for(const auto format:{ex::RegistrationReportFormat::v8,ex::RegistrationReportFormat::v9,ex::RegistrationReportFormat::v10}){
            const auto what=WriterRefusal(r,format);
            CHECK(what.find("record is not consistent: the record is v11's")!=std::string::npos);
        }
        const auto corrected=RecordOfRow(12,lambda);
        CHECK(WriterRefusal(corrected,ex::RegistrationReportFormat::v10).find("the record is v11's")!=std::string::npos);
        auto only_level=AsV10(g2,lambda);only_level.registration.level.level=ex::GeometryLevel::photo_corrected;
        ex::DeriveSavedFixedCompositeRegistration(only_level,kHash);
        CHECK(WriterRefusal(only_level,ex::RegistrationReportFormat::v10).find("the record is v11's")!=std::string::npos);
        // The level is not in an older text (the same text with the level named in it).
        const auto level_text=ReplacedOnce(ReportTextV10(v10),"\"level\":\"G2\"","\"level\":\"photo-corrected\"",__LINE__);
        CHECK(ReadRefusal(level_text)=="report v10: level");
        // A v11 writer refuses a record that has no three members.
        auto bare=AsV10(g2,lambda);
        CHECK(WriterRefusal(bare).find("report v11 record is not consistent: photo correction missing")==0);
        auto no_tolerance=r;no_tolerance.registration.warning_tolerance.reset();
        CHECK(WriterRefusal(no_tolerance).find("warning tolerance missing")!=std::string::npos);
        // The member of a refused position is v11's alone: the older writers refuse a record that has it, the older readers refuse a text that has it.
        auto only_refused=AsV10(g2,lambda);only_refused.registration.refused_position=ex::RefusedPositionRecord{};
        for(const auto format:{ex::RegistrationReportFormat::v8,ex::RegistrationReportFormat::v9,ex::RegistrationReportFormat::v10})
            CHECK(WriterRefusal(only_refused,format).find("record is not consistent: the record is v11's")!=std::string::npos);
        for(const auto& older_text:{ReportText(g2),ReportTextV9(g2),ReportTextV10(v10)}){
            const auto with_member=ReplacedOnce(older_text,",\"geometryLevel\":",",\"refusedPosition\":null,\"geometryLevel\":",__LINE__);
            CHECK(!Reads(with_member) && Reads(older_text));
            CHECK(older_text.find("placementMismatch")==std::string::npos);
        }
    }
    // 3. A record that the rules of the document refuse, named by the first rule it breaks, in the writer ("report v11 record is not consistent: ...")
    // and in the reader ("report v11: ..."); the same record text with only the three members changed.
#define REFUSED(row,change,fault) do{ \
        const auto valid_spec=SpecOfRow((row),lambda);auto changed=valid_spec;change; \
        const auto valid_text=ReportTextV11(RecordOfRow((row),valid_spec,lambda)); \
        const std::string name=std::string(fault); \
        Check(WriterRefusal(RecordOfRow((row),changed,lambda))=="report v11 record is not consistent: "+name,("writer refuses "+name).c_str(),__LINE__); \
        Check(RefusalWithSpec(valid_text,valid_spec,changed,__LINE__)=="report v11: "+name,("reader refuses "+name).c_str(),__LINE__); \
    }while(0)
    // The corrected mapping is the outcome corrected's, and its level's.
    REFUSED(12,changed.corrected_mapping.reset(),"photo correction mapping");
    REFUSED(11,changed.corrected_mapping=CorrectedMappingOf(lambda),"photo correction mapping");
    REFUSED(11,changed=SpecOfRow(12,lambda),"photo correction level");     // the outcome corrected on a capture that kept the position
    REFUSED(12,changed=SpecOfRow(11,lambda),"photo correction level");     // the level photo-corrected for an outcome that kept it
    REFUSED(12,changed.corrected_mapping->pose.tx_mm+=1,"photo correction mapping against the level");
    REFUSED(12,changed.corrected_mapping->slope_x=0.0078125,"photo correction mapping against the level");
    // The gate on the remade composite: only rows 10 to 12, with a maximum except at row 10, and the correction only when it is better by more than the guard band.
    REFUSED(12,changed.remade_gate=GateSpecOf(GateWith(1.9)),"photo correction remade against the first");
    REFUSED(11,changed.remade_gate=GateSpecOf(GateWith(0.5)),"photo correction remade against the first");
    REFUSED(12,changed.remade_gate.reset(),"photo correction remade gate");
    REFUSED(9,changed.remade_gate=GateSpecOf(GateWith(0.5)),"photo correction remade gate");
    REFUSED(10,changed.remade_gate=GateSpecOf(GateWith(1.0)),"photo correction remade maximum");
    REFUSED(12,changed.remade_gate->maximum_px.reset(),"photo correction remade maximum");
    // The guard band is part of "better": a maximum 0.25 (the guard band) below the first is not better, a hair more is.
    {
        auto at_band=SpecOfRow(12,lambda);at_band.remade_gate=GateSpecOf(GateWith(2.0-0.25));
        CHECK(WriterRefusal(RecordOfRow(12,at_band,lambda))=="report v11 record is not consistent: photo correction remade against the first");
        auto past_band=SpecOfRow(12,lambda);past_band.remade_gate=GateSpecOf(GateWith(std::nextafter(2.0-0.25,0.0)));
        CHECK(WriterRefusal(RecordOfRow(12,past_band,lambda))=="report v11 record is not consistent: photo correction gate against the report's");   // better, but not the report's gate
    }
    // The lower limit and the difference.
    REFUSED(2,changed.minimum_difference_px=kMadeUpLowerLimit,"photo correction lower limit");
    REFUSED(3,changed.minimum_difference_px.reset(),"photo correction lower limit");
    REFUSED(8,changed.minimum_difference_px=-1.0,"photo correction lower limit");
    REFUSED(8,changed.seam_difference_px=2.0,"photo correction seam difference against the check");
    REFUSED(8,changed.seam_difference_px=-1.0,"photo correction seam difference");
    REFUSED(6,changed.minimum_difference_px=1.5,"photo correction row 6");     // the difference 2 is above the lower limit 1.5
    REFUSED(7,changed.minimum_difference_px=3.25,"photo correction row 7");     // the difference 3 is not above the lower limit 3.25
    REFUSED(7,changed.minimum_difference_px=3.0,"photo correction row 7");     // equal is not above
    // Which row the record's own facts allow.
    REFUSED(6,changed.outcome="kept-estimate-not-verified","photo correction row 4");   // a verified estimate that gave a difference
    REFUSED(4,changed.outcome="kept-beyond-range","photo correction row 5");            // the estimate is verified and within the range, not trusted and beyond it
    REFUSED(2,changed.outcome="not-given","photo correction against the position");
    REFUSED(3,changed.outcome="kept-estimate-not-verified","photo correction against the hand position");
    REFUSED(4,changed.outcome="kept-by-hand","photo correction against the hand position");
    {   // a position of another condition is not given: row 1 only, and a position of its own condition is given
        auto other=RecordOfRow(1,lambda);
        other.registration.confirmed_position=Position(ex::ConfirmedPositionSource::auto_button,kPositionPose,ex::SurfacePlane{1,0,-0.00390625},fx::Hex64('8'));
        other.registration.confirmed_check=ex::ConfirmedPositionCheck{false,std::nullopt};
        ex::DeriveSavedFixedCompositeRegistration(other,kHash);
        CHECK(WriterRefusal(other).empty() && Reads(ReportTextV11(other)));
        auto given=other;given.registration.confirmed_position->condition_sha256=given.condition_sha256;
        ex::DeriveSavedFixedCompositeRegistration(given,kHash);
        CHECK(WriterRefusal(given)=="report v11 record is not consistent: photo correction against the position");
    }
    std::cout<<"report v11: the rules of the rows\n";
    ReportV11BeyondRange(lambda);
    ReportV11LevelRule(lambda);
    ReportV11PlacementMismatch(lambda);
    ReportV11RemadeRulings();
    // The gate on the composite made first.
    REFUSED(7,changed.given_gate=GateSpecOf(GateWith(0.4)),"photo correction row 7 gate");
    REFUSED(8,changed.given_gate=fx::PhotoGateSpec{},"photo correction row 8 gate");
    REFUSED(8,changed.given_gate=GateSpecOf(GateWith(2.0)),"photo correction row 8 line");
    REFUSED(9,changed.given_gate=GateSpecOf(GateWith(0.5)),"photo correction row 9 line");
    REFUSED(8,changed.given_gate.state="not-run","photo correction gate maximum");
    REFUSED(8,changed.given_gate.maximum_px=-0.5,"photo correction gate maximum");
    REFUSED(8,changed.given_gate=GateSpecOf(GateWith(0.75)),"photo correction gate against the report's");
    REFUSED(8,changed.given_gate.state="undetermined","photo correction gate against the report's");
    REFUSED(12,changed.remade_gate=GateSpecOf(GateWith(0.4)),"photo correction gate against the report's");
    // The composite made by a last resort has its own gate; it is never a correction; a position that was refused was given.
    REFUSED(8,changed.fallback="mystery","composite fallback");
    REFUSED(12,changed.fallback="redrawn","composite fallback with a correction");
    REFUSED(1,changed.fallback="position-refused","composite fallback without the refused position");
    ReportV11Fallbacks(lambda);
    // The warning tolerance: the seam gate's own line, or the condition's own (any positive number).
    REFUSED(8,changed.tolerance_px=2.0,"warning tolerance against the seam gate's line");
    REFUSED(8,changed.tolerance_source="mystery","warning tolerance source");
    REFUSED(8,changed.tolerance_source="Condition","warning tolerance source");
    REFUSED(8,changed.tolerance_px=0.0,"warning tolerance");
    REFUSED(8,changed.tolerance_px=-1.0,"warning tolerance");
    for(const double px:{0.5,1.0,2.0,1e-9}){
        auto spec=SpecOfRow(8,lambda);spec.tolerance_source="condition";spec.tolerance_px=px;
        const auto r=RecordOfRow(8,spec,lambda);
        CHECK(WriterRefusal(r).empty() && Reads(ReportTextV11(r)));
    }
    // An outcome that is not one of the twelve.
    for(const char* other:{"Corrected","kept_by_hand","kept","corrected "})REFUSED(8,changed.outcome=other,"photo correction outcome");
    {
        const auto valid_spec=SpecOfRow(8,lambda);auto empty=valid_spec;empty.outcome="";
        CHECK(!Reads(ReplacedOnce(ReportTextV11(RecordOfRow(8,valid_spec,lambda)),fx::ReportV11MembersJson(valid_spec),fx::ReportV11MembersJson(empty),__LINE__)));
    }
#undef REFUSED
    // 4. The members as members: a missing, extra or mistyped one is refused.
    {
        const auto spec=SpecOfRow(12,lambda);
        const auto text=ReportTextV11(RecordOfRow(12,spec,lambda));
        const auto without=[&](const std::string& part){return ReplacedOnce(text,part,"",__LINE__);};
        CHECK(!Reads(without(",\"compositeFallback\":null")) && !Reads(without(",\"warningTolerance\":{\"px\":1,\"source\":\"seam-line\"}")));
        CHECK(!Reads(without(",\"refusedPosition\":null")));
        CHECK(!Reads(ReplacedOnce(text,"\"refusedPosition\":null","\"refusedPosition\":{}",__LINE__)));
        CHECK(!Reads(ReplacedOnce(text,"\"refusedPosition\":null","\"refusedPosition\":{\"position\":null,\"extra\":0}",__LINE__)));
        CHECK(!Reads(ReplacedOnce(text,"\"refusedPosition\":null","\"refusedPosition\":0",__LINE__)));
        {
            auto no_photo=text;
            const auto begin=no_photo.find("\"photoCorrection\":"),end=no_photo.find(",\"compositeFallback\":");
            CHECK(begin!=std::string::npos && end!=std::string::npos && begin>1);
            if(begin!=std::string::npos && end!=std::string::npos && begin>1)no_photo.erase(begin-1,end-(begin-1));
            CHECK(!Reads(no_photo) && no_photo!=text);
        }
        CHECK(!Reads(ReplacedOnce(text,"\"photoCorrection\":{\"outcome\"","\"photoCorrection\":{\"extra\":0,\"outcome\"",__LINE__)));
        CHECK(!Reads(ReplacedOnce(text,",\"warningTolerance\":{\"px\":1,",",\"warningTolerance\":{\"extra\":0,\"px\":1,",__LINE__)));
        CHECK(!Reads(ReplacedOnce(text,"\"compositeFallback\":null","\"compositeFallback\":{\"reason\":\"redrawn\"}",__LINE__)));
        CHECK(!Reads(ReplacedOnce(text,"\"compositeFallback\":null","\"compositeFallback\":\"\"",__LINE__)));
        CHECK(!Reads(ReplacedOnce(text,"\"warningTolerance\":{\"px\":1,","\"warningTolerance\":{\"px\":\"1\",",__LINE__)));
        CHECK(!Reads(ReplacedOnce(text,"\"warningTolerance\":{\"px\":1,","\"warningTolerance\":{\"px\":1e999,",__LINE__)));
        CHECK(!Reads(ReplacedOnce(text,"\"correctedMapping\":{\"pose\"","\"correctedMapping\":{\"parallax\":null,\"pose\"",__LINE__)));
        CHECK(!Reads(ReplacedOnce(text,"\"givenGate\":{\"state\"","\"givenGate\":{\"extra\":0,\"state\"",__LINE__)));
        // The level's reasons of a corrected position: none.
        CHECK(ReadRefusal(ReplacedOnce(text,"\"level\":\"photo-corrected\",\"reasons\":[]","\"level\":\"photo-corrected\",\"reasons\":[\"seam-outside-overlap-at-level\"]",__LINE__))==
            "report v11: photo correction mapping against the level");
        // The photo-corrected level's mapping is the estimate's, by value, in the writer too.
        auto moved=RecordOfRow(12,spec,lambda);moved.registration.level.mapping.pose.tx_mm+=1;ex::DeriveSavedFixedCompositeRegistration(moved,kHash);
        CHECK(!WriterRefusal(moved).empty());
    }
    // 5. A hand position is never corrected, and a corrected position has no range or surface that is beyond.
    {
        auto by_hand=RecordOfRow(12,lambda);
        by_hand.registration.confirmed_position->source=ex::ConfirmedPositionSource::manual;
        by_hand.registration.confirmed_position->base_source=ex::ConfirmedPositionSource::auto_button;by_hand.registration.confirmed_position->manual_entered=ex::HandCounts{12,-4,4};
        ex::DeriveSavedFixedCompositeRegistration(by_hand,kHash);
        CHECK(!WriterRefusal(by_hand).empty());
        auto beyond=RecordOfRow(12,lambda);beyond.registration.surface.plane.h0_mm=100;ex::DeriveSavedFixedCompositeRegistration(beyond,kHash);
        CHECK(!WriterRefusal(beyond).empty());
    }
}

// ---- The photo correction on the capture path (#437, ADR-0046 second amendment; formats document 4.15) ----
// Each of the functions below keeps its own frame (A0_TEST_OWN_FRAME, at the top of the file).
// The time plan's stage photo-correction: dropped before any of the seven stages, so it never changes their plan.
A0_TEST_OWN_FRAME void PhotoCorrectionPlan(){
    std::cout<<"the photo correction's stage in the time plan\n";
    ex::ReviewStageCosts costs;costs.stage_ms={100,200,300,400,500,600,700};costs.tail_reserve_ms=800;
    const double stages=100+200+300+400+500+600+700,stage=250;
    // Every stage, the tail and the remake fit exactly: kept. A millisecond less: the remake is dropped, and the seven are planned as before.
    CHECK(ex::PlanPhotoCorrectionStage(stages+800+stage,costs,stages,stage));
    CHECK(!ex::PlanPhotoCorrectionStage(stages+800+stage-1,costs,stages,stage));
    CHECK(ex::PlanReviewStages(stages+800+stage-1,costs).skipped.empty());
    // With the other stages run, the time left decides alone (the tail is still kept).
    CHECK(ex::PlanPhotoCorrectionStage(800+stage,costs,0,stage) && !ex::PlanPhotoCorrectionStage(800+stage-1,costs,0,stage));
    for(const double bad:{-1.0,std::nan(""),std::numeric_limits<double>::infinity()}){
        CHECK(Throws([&]{(void)ex::PlanPhotoCorrectionStage(bad,costs,0,stage);}) && Throws([&]{(void)ex::PlanPhotoCorrectionStage(1e9,costs,bad,stage);}) &&
            Throws([&]{(void)ex::PlanPhotoCorrectionStage(1e9,costs,0,bad);}));
    }
    // The design's cost is finite and not below 0, and the capture refuses one that is not.
    CHECK(std::isfinite(ex::CaptureRegistrationDesignDraft().photo_correction_ms) && ex::CaptureRegistrationDesignDraft().photo_correction_ms>0);
}

// What the gate is asked to do at each level. The composite remade with the estimate's mapping (photo-corrected) is asked as the composite of a
// given position (confirmed) is, member for member: the band measured before layer 2 is not kept (the gate measures its own), the wide-search
// diagnostic runs, and no estimate confirms the placement (the gate is given no placement_by_estimate). G1 to G4 as before.
A0_TEST_OWN_FRAME void PhotoCorrectionGateSettings(){
    std::cout<<"the gate's settings of each level\n";
    using L=ex::GeometryLevel;
    const auto same=[](const ex::GateSettings& a,const ex::GateSettings& b){
        return a.keep_band_before_layer_two==b.keep_band_before_layer_two && a.wide_search==b.wide_search && a.estimate_may_confirm_placement==b.estimate_may_confirm_placement;
    };
    CHECK(same(ex::GateSettingsOfLevel(L::photo_corrected),ex::GateSettingsOfLevel(L::confirmed)));
    for(const auto l:{L::g1,L::g2}){const auto s=ex::GateSettingsOfLevel(l);CHECK(s.keep_band_before_layer_two && !s.wide_search && s.estimate_may_confirm_placement);}
    for(const auto l:{L::g3,L::g4,L::confirmed,L::photo_corrected}){
        const auto s=ex::GateSettingsOfLevel(l);CHECK(!s.keep_band_before_layer_two && s.wide_search && !s.estimate_may_confirm_placement);
    }
}

// The level's answer of "beyond the range" for a trusted estimate (SelectGeometryLevel's G2 candidate, which records it), from the capture's
// estimate and surface alone, with the request's lines and a condition that applies what is beyond.
std::optional<bool> LevelSaysBeyond(const ex::CaptureRegistration& c,const ex::CaptureRegistrationRequest& r){
    auto lines=r.lines;lines.apply_beyond_envelope=true;
    ex::GeometryLevelInput in;
    in.registration=&c.registration;in.surface=&c.surface;in.base_pose=r.base_pose;in.lines=&lines;in.seam_column=r.estimator.geometry.seam_column;
    in.cover_check=[](const ex::RegisteredMapping&){return ex::MappingCoverCheck{true,true};};in.seam_line_lambda=c.seam_line_lambda;
    const auto d=ex::SelectGeometryLevel(in);
    if(d.level!=ex::GeometryLevel::g2)return std::nullopt;
    return d.beyond_envelope_applied;
}

// What every capture of the photo correction's scenes holds: its record goes through the v11 writer and reader with its outcome and reads back
// as it was written, the estimate ran once, the capture made no last resort (no composite fallback and no refused position: this path writes
// neither), and a trusted estimate's range is the level's ("beyond" in both, or neither; an estimate the estimator itself calls out of the
// envelope is beyond). Returns whether the range was compared with the level's (it is not when the level would not be G2).
A0_TEST_OWN_FRAME bool CaptureRecordHolds(const ex::SavedFixedCompositeRegistration& record,const ex::CaptureRegistration& c,const ex::CaptureRegistrationRequest& r,
    std::uint64_t estimates,int line){
    const std::string outcome=c.photo_correction?c.photo_correction->outcome:std::string("none");
    const auto refusal=WriterRefusal(record);
    Check(refusal.empty(),("the v11 writer takes the capture's record: "+refusal).c_str(),line);
    if(refusal.empty()){
        const auto text=ReportTextV11(record);
        Check(Reads(text),("the v11 reader takes the capture's record: "+ReadRefusal(text)).c_str(),line);
        if(Reads(text)){
            const auto back=ex::ReadFixedCompositeRegistrationReport(text,kHash);
            Check(back.registration.photo_correction && back.registration.photo_correction->outcome==outcome && ReportTextV11(back)==text,"the record reads back",line);
        }
    }
    Check(estimates==1,"the estimate ran once",line);
    Check(!c.composite_fallback && !c.refused_position,"no composite fallback and no refused position",line);
    if(c.registration.has_estimate && c.registration.state==cr::RegistrationState::verified){
        const auto level=LevelSaysBeyond(c,r);
        if(level){Check(*level==ex::PhotoCorrectionBeyondRange(c,r.base_pose,r.lines),"the range is the level's",line);return true;}
    }else if(c.registration.has_estimate && c.registration.state==cr::RegistrationState::out_of_envelope){
        Check(ex::PhotoCorrectionBeyondRange(c,r.base_pose,r.lines),"out of the envelope is beyond",line);
    }
    return false;
}

// The photo correction on the capture path: the synthetic rig through the capture path (PrepareCaptureRegistration, MeasureCaptureRegistrationGate, ApplyPhotoCorrection), then the
// record (RecordOfCapture) through the v11 writer and reader. The cameras are the profile's own, so the true position of B is the base pose
// with a flat sheet. The lower limit of the seam difference is a made-up number (kMadeUpLowerLimit).
A0_TEST_OWN_FRAME void PhotoCorrectionCapture(){
    std::cout<<"the photo correction on the capture path\n";
    namespace phc=a0::m2::experimental::photo_correction;
    const rig::Rig g;
    const auto a=rig::Raw(g.a,false),b=rig::Raw(g.b,false);
    const std::string sha=fx::Hex64('7');
    auto request=Request(g,a,b,4);
    request.condition_sha256=sha;request.photo_correction_minimum_difference_px=kMadeUpLowerLimit;
    // The scenes below are a caller whose live view takes a corrected position (the two named scenes after (h) set it by their own request).
    request.live_takes_photo_correction=true;
    const std::uint32_t seam=request.estimator.geometry.seam_column;
    const cr::PoseModel model_b(g.parameters.camera_b);
    const auto centre_a=cr::PoseModel(g.parameters.camera_a).Centre({});
    const auto difference=[&](const ex::RegisteredMapping& x,const ex::RegisteredMapping& y){
        return ex::SeamDifferencePx(model_b,centre_a,cr::SurfaceOriginMm(g.raster,seam),cr::FrameOfRaster(g.raster),x,y,seam,g.raster.height_pixels);
    };
    const ex::RegisteredMapping truth{request.base_pose,ex::SurfacePlane{},std::nullopt};
    // The estimate's mapping (the candidate) from a capture without a position.
    const auto p0=ex::PrepareCaptureRegistration(request);
    CHECK(p0.capture.level.estimate_hit.has_value() && p0.capture.registration.state==cr::RegistrationState::verified);
    if(!p0.capture.level.estimate_hit)return;
    const auto hit=*p0.capture.level.estimate_hit;
    struct Run {ex::PreparedCaptureRegistration prepared;rg::RegistrationGateResult given_gate;ex::SavedFixedCompositeRegistration record;std::uint64_t estimates{};};
    // One capture through the path: the estimate runs once, whatever the photo correction does.
    const auto run=[&](const ex::CaptureRegistrationRequest& r){
        Run out;
        const auto before=ex::CaptureEstimateRunsForTest();
        out.prepared=ex::PrepareCaptureRegistration(r);
        ex::MeasureCaptureRegistrationGate(r,out.prepared);
        out.given_gate=out.prepared.capture.gate;
        ex::ApplyPhotoCorrection(r,out.prepared);
        out.estimates=ex::CaptureEstimateRunsForTest()-before;
        out.record=ex::RecordOfCapture(Identity(),r,out.prepared,kHash);
        return out;
    };
    const auto outcome=[](const Run& x){return x.prepared.capture.photo_correction?x.prepared.capture.photo_correction->outcome:std::string("none");};
    // The record goes through the v11 writer and reader with its outcome; a trusted estimate's range is the level's ("beyond" in both, or neither).
    // The scenes compare the range with the level's at least once (checked at the end), so that the comparison is not skipped every time.
    int range_compared=0;
    const auto recorded=[&](const Run& x,const ex::CaptureRegistrationRequest& r,int line){
        range_compared+=CaptureRecordHolds(x.record,x.prepared.capture,r,x.estimates,line);
    };
    const auto given=[&](ex::ConfirmedPositionSource source,const ex::RegisteredMapping& m){
        auto r=request;r.confirmed_position=Position(source,m.pose,m.surface);return r;
    };
    const auto moved_from=[&](const ex::RegisteredMapping& base,double tx,double ty,double rz,double h0){
        auto m=base;m.pose.tx_mm+=tx;m.pose.ty_mm+=ty;m.pose.rz_deg+=rz;m.surface.h0_mm+=h0;return m;
    };
    const auto moved=[&](double tx,double ty,double rz,double h0){return moved_from(hit,tx,ty,rz,h0);};
    // (a) The position is the true position with a little noise, ten times: never corrected (the difference to the estimate is within the lower
    // limit). The noise is centred on the true position and not on the estimate, so that an estimate that is off the truth shows as a difference.
    for(int k=0;k<10;++k){
        const double e=0.02*(k-5);
        const auto r=given(ex::ConfirmedPositionSource::after_capture,moved_from(truth,e,-0.5*e,0.002*(k%3-1),0.05*(k%2)));
        const auto x=run(r);
        CHECK(outcome(x)=="kept-difference-within-band" && x.prepared.capture.level.level==ex::GeometryLevel::confirmed && !x.prepared.capture.photo_correction->remade_gate);
        recorded(x,r,__LINE__);
    }
    // (b) Moved past the lower limit along the seam, across it, about the optical axis and in the paper's height: corrected. The corrected mapping is
    // the estimate's, bit for bit; it is no farther from the true position than the given one; the remade gate is better or the first one's
    // placement was contradicted; the report's gate is the remade composite's own gate, its composite the render of the estimate's mapping. The
    // given position is recorded as it was given.
    {
        // Which way each scene was corrected, written from the design and not from the decision's own expression: the remade composite's
        // maximum plus the guard band below the first one's (design: G(H) + U < G(P)), or the first composite's placement contradicted (then
        // the maxima are not compared). A remade composite with a contradicted placement is never taken. At least one scene takes the first way
        // (the other is run on purpose in PhotoCorrectionCaptureScenes).
        int corrected_as_better=0;
        struct Move {const char* what;double tx,ty,rz,h0;};
        for(const auto& m:{Move{"across the seam",4,0,0,0},Move{"along the seam",0,4,0,0},Move{"about the axis",0,0,1.5,0},Move{"paper height",0,0,0,10}}){
            std::cout<<"  moved "<<m.what<<'\n';
            const auto position=moved(m.tx,m.ty,m.rz,m.h0);
            const auto r=given(ex::ConfirmedPositionSource::after_capture,position);
            const auto x=run(r);
            const auto& c=x.prepared.capture;
            const auto& p=c.photo_correction;
            CHECK(p && p->seam_difference_px && *p->seam_difference_px>kMadeUpLowerLimit);
            std::cout<<"    outcome "<<outcome(x)<<", difference "<<(p && p->seam_difference_px?*p->seam_difference_px:-1.0)<<", first gate "
                <<(p && p->given_gate.maximum_px?*p->given_gate.maximum_px:-1.0)<<", remade gate "<<(p && p->remade_gate && p->remade_gate->maximum_px?*p->remade_gate->maximum_px:-1.0)<<'\n';
            CHECK(outcome(x)=="corrected");
            recorded(x,r,__LINE__);
            if(!p || outcome(x)!="corrected" || !p->corrected_mapping || !p->remade_gate)continue;
            CHECK(c.level.level==ex::GeometryLevel::photo_corrected && SameBits(c.level.mapping.pose,hit.pose) && SamePlaneBits(c.level.mapping.surface,hit.surface) && !c.level.mapping.parallax);
            CHECK(SameBits(p->corrected_mapping->pose,hit.pose) && SamePlaneBits(p->corrected_mapping->surface,hit.surface));
            CHECK(difference(hit,truth)<=difference(position,truth));
            CHECK(p->remade_gate->maximum_px && p->given_gate.maximum_px && !p->remade_gate->placement_mismatch);
            if(p->remade_gate->maximum_px && p->given_gate.maximum_px && !p->given_gate.placement_mismatch){
                CHECK(*p->remade_gate->maximum_px+request.lines.seam_guard_band_px<*p->given_gate.maximum_px);
                ++corrected_as_better;
            }
            std::cout<<"    corrected "<<(p->given_gate.placement_mismatch?"after the first placement was contradicted":"as better by more than the guard band")<<'\n';
            // The report's gate is the remade composite's gate itself; the first one is kept as the record's givenGate.
            const auto remade_copy=ex::PhotoCorrectionGateOf(c.gate);
            CHECK(remade_copy.state==p->remade_gate->state && remade_copy.maximum_px==p->remade_gate->maximum_px && remade_copy.placement_mismatch==p->remade_gate->placement_mismatch);
            const auto first_copy=ex::PhotoCorrectionGateOf(x.given_gate);
            CHECK(first_copy.state==p->given_gate.state && first_copy.maximum_px==p->given_gate.maximum_px);
            CHECK(x.prepared.composite.image.bgr==ex::RenderMappedFixedSeam(a,b,ex::RegisteredDocumentMappedFixedSeamInput(g.parameters,hit,seam),seam,ex::kSeamBlendDesign,ex::kColorMatchFeathered,4).image.bgr);
            CHECK(c.confirmed_position && SameBits(c.confirmed_position->mapping.pose,position.pose) && c.confirmed_position->source==ex::ConfirmedPositionSource::after_capture &&
                c.confirmed_check && !c.confirmed_check->used);
            // The remade composite is asked as a given position's is (GateSettingsOfLevel): its placement is verified by the anchors or not at all
            // (never by the estimate), the wide-search diagnostic runs for it as it ran for the first, and no band of the first is carried to it.
            CHECK(c.gate.placement!=rg::PlacementBasis::estimate && x.given_gate.placement!=rg::PlacementBasis::estimate);
            CHECK(c.gate.wide_search.has_value() && x.given_gate.wide_search.has_value());
            // The remade gate measured a band of its own (its band diagnostic is there and the band stage is in its plan); the band and the
            // layout measured before layer 2 are not carried to it.
            CHECK(c.gate.band.has_value() && std::find(c.time_budget.planned.begin(),c.time_budget.planned.end(),ex::ReviewStage::band_measurement)!=c.time_budget.planned.end());
            CHECK(!x.prepared.layout_before_layer_two);
        }
        CHECK(corrected_as_better>=1);
    }
    // (c) Moved by less than the lower limit (but moved): kept, within the band.
    {
        const auto r=given(ex::ConfirmedPositionSource::after_capture,moved(0.5,0,0,0));
        const auto x=run(r);
        const auto& p=x.prepared.capture.photo_correction;
        CHECK(p && p->seam_difference_px && *p->seam_difference_px>0 && *p->seam_difference_px<=kMadeUpLowerLimit);
        CHECK(outcome(x)=="kept-difference-within-band" && x.prepared.capture.level.level==ex::GeometryLevel::confirmed);
        recorded(x,r,__LINE__);
    }
    const auto far=moved(4,0,0,0);
    // (d) A blank sheet: no trusted estimate, the position stays.
    {
        const auto wa=rig::Raw(g.a,true),wb=rig::Raw(g.b,true);
        auto blank=Request(g,wa,wb,4);blank.condition_sha256=sha;blank.photo_correction_minimum_difference_px=kMadeUpLowerLimit;blank.live_takes_photo_correction=true;
        blank.confirmed_position=Position(ex::ConfirmedPositionSource::after_capture,far.pose,far.surface);
        const auto x=run(blank);
        CHECK(outcome(x)=="kept-estimate-not-verified" && x.prepared.capture.level.level==ex::GeometryLevel::confirmed);
        recorded(x,blank,__LINE__);
    }
    // (e) Beyond the range (the condition applies it, so the candidate is made and the difference measured): the position stays.
    {
        auto r=given(ex::ConfirmedPositionSource::after_capture,far);
        r.lines.envelope.position_mm=r.lines.envelope.rotation_deg=r.lines.envelope.tilt_deg=r.lines.envelope.height_percent=1e-12;
        r.lines.apply_beyond_envelope=true;
        // The position itself is inside what the entrance allows for an automatic position when the condition applies what is beyond.
        const auto x=run(r);
        CHECK(outcome(x)=="kept-beyond-range" && x.prepared.capture.level.level==ex::GeometryLevel::confirmed);
        CHECK(ex::PhotoCorrectionBeyondRange(x.prepared.capture,r.base_pose,r.lines));
        recorded(x,r,__LINE__);
    }
    // (f) Set by hand: never corrected, nothing remade.
    {
        const auto r=given(ex::ConfirmedPositionSource::manual,far);
        const auto x=run(r);
        CHECK(outcome(x)=="kept-by-hand" && x.prepared.capture.level.level==ex::GeometryLevel::confirmed && !x.prepared.capture.photo_correction->remade_gate);
        recorded(x,r,__LINE__);
    }
    // (g) No time for the remake: every stage of the capture runs, the remake does not (row 9). Its first plan dropped it; the seven are planned.
    {
        auto r=given(ex::ConfirmedPositionSource::after_capture,far);
        double stages=0;for(const double s:r.design.costs.stage_ms)stages+=s;
        const double constant=stages+r.design.costs.tail_reserve_ms+r.design.photo_correction_ms-1;
        r.remaining_ms=[constant]{return constant;};
        const auto x=run(r);
        CHECK(!x.prepared.photo_correction_planned && x.prepared.capture.time_budget.skipped.empty());
        CHECK(outcome(x)=="kept-time-budget" && x.prepared.capture.level.level==ex::GeometryLevel::confirmed && !x.prepared.capture.photo_correction->remade_gate);
        recorded(x,r,__LINE__);
    }
    // A condition without the lower limit: row 2, the limit not recorded.
    {
        auto r=given(ex::ConfirmedPositionSource::after_capture,far);r.photo_correction_minimum_difference_px.reset();
        const auto x=run(r);
        CHECK(outcome(x)=="kept-not-enabled" && !x.prepared.capture.photo_correction->minimum_difference_px);
        recorded(x,r,__LINE__);
    }
    // No position: row 1, the composite is the capture's own level; the warning tolerance is the seam gate's line.
    {
        const auto x=run(request);
        CHECK(outcome(x)=="not-given" && x.prepared.capture.warning_tolerance && x.prepared.capture.warning_tolerance->px==request.lines.seam_limit_px &&
            x.prepared.capture.warning_tolerance->source=="seam-line");
        recorded(x,request,__LINE__);
    }
    // (h) ApplyPhotoCorrection never runs the estimate, whatever it decides (a remake included).
    {
        const auto r=given(ex::ConfirmedPositionSource::after_capture,far);
        auto prepared=ex::PrepareCaptureRegistration(r);
        ex::MeasureCaptureRegistrationGate(r,prepared);
        const auto before=ex::CaptureEstimateRunsForTest();
        ex::ApplyPhotoCorrection(r,prepared);
        CHECK(ex::CaptureEstimateRunsForTest()==before && prepared.capture.photo_correction && prepared.capture.photo_correction->remade_gate.has_value());
    }
    // (i) A remake that throws (row 10), an ordinary failure and memory that runs out alike: the position given stays, its composite is the one
    // kept (the one a caller that does not take the correction gets), the remade gate is recorded as not run, and the v11 writer and reader take
    // the record. The same capture without the failure is corrected, so the scenes reach the remake.
    {
        const auto r=given(ex::ConfirmedPositionSource::after_capture,far);
        CHECK(outcome(run(r))=="corrected");
        auto without=r;without.live_takes_photo_correction=false;
        const auto kept=run(without);
        struct Failure {const char* what;ex::RemakeFailureForTest kind;};
        for(const auto& f:{Failure{"an ordinary failure",ex::RemakeFailureForTest::runtime_error},Failure{"memory that runs out",ex::RemakeFailureForTest::out_of_memory}}){
            std::cout<<"  remake with "<<f.what<<'\n';
            ex::SetRemakeFailureForTest(f.kind);
            std::optional<Run> failed;
            try{failed=run(r);}catch(...){ex::SetRemakeFailureForTest(ex::RemakeFailureForTest::none);throw;}
            ex::SetRemakeFailureForTest(ex::RemakeFailureForTest::none);
            const auto& x=*failed;
            const auto& c=x.prepared.capture;
            const auto& p=c.photo_correction;
            CHECK(outcome(x)=="kept-remade-unmeasured");
            CHECK(p && p->remade_gate && !p->remade_gate->maximum_px && p->remade_gate->state==rg::GateState::not_run && !p->corrected_mapping);
            CHECK(c.level.level==ex::GeometryLevel::confirmed && SameBits(c.level.mapping.pose,far.pose) && SamePlaneBits(c.level.mapping.surface,far.surface));
            CHECK(x.prepared.composite.image.bgr==kept.prepared.composite.image.bgr);
            CHECK(c.confirmed_position && SameBits(c.confirmed_position->mapping.pose,far.pose) && c.confirmed_check && c.confirmed_check->used);
            recorded(x,r,__LINE__);
        }
        CHECK(outcome(run(r))=="corrected");
    }
    // The caller does not take a corrected position (the default of the request), the condition carries the lower limit and the position is moved
    // past it: row 2. The JPEG is the given position's, the record carries no limit, the estimate ran once, and the capture is the one a condition
    // without the limit makes, bit for bit; the v11 writer and reader take the record.
    {
        auto r=given(ex::ConfirmedPositionSource::after_capture,far);r.live_takes_photo_correction=false;
        const auto x=run(r);
        const auto& c=x.prepared.capture;
        CHECK(outcome(x)=="kept-not-enabled" && c.photo_correction && !c.photo_correction->minimum_difference_px && !c.photo_correction->corrected_mapping && !c.photo_correction->remade_gate);
        CHECK(c.level.level==ex::GeometryLevel::confirmed && SameBits(c.level.mapping.pose,far.pose) && SamePlaneBits(c.level.mapping.surface,far.surface));
        CHECK(!ex::PhotoCorrectionLowerLimitOf(r).has_value());
        recorded(x,r,__LINE__);
        auto without=given(ex::ConfirmedPositionSource::after_capture,far);without.photo_correction_minimum_difference_px.reset();
        const auto y=run(without);
        CHECK(outcome(y)=="kept-not-enabled" && x.prepared.composite.image.bgr==y.prepared.composite.image.bgr &&
            ReportTextV11(x.record)==ReportTextV11(y.record));
        // No position given: the limit is no more recorded than for a condition without it.
        auto none=request;none.live_takes_photo_correction=false;
        const auto z=run(none);
        CHECK(outcome(z)=="not-given" && z.prepared.capture.photo_correction && !z.prepared.capture.photo_correction->minimum_difference_px);
        recorded(z,none,__LINE__);
    }
    // The same capture of a caller that takes a corrected position: corrected, the limit recorded.
    {
        auto r=given(ex::ConfirmedPositionSource::after_capture,far);r.live_takes_photo_correction=true;
        const auto x=run(r);
        const auto& c=x.prepared.capture;
        CHECK(ex::PhotoCorrectionLowerLimitOf(r)==std::optional<double>(kMadeUpLowerLimit));
        CHECK(outcome(x)=="corrected" && c.level.level==ex::GeometryLevel::photo_corrected && c.photo_correction && c.photo_correction->minimum_difference_px==std::optional<double>(kMadeUpLowerLimit));
        recorded(x,r,__LINE__);
    }
    // #471: the condition's own position was kept by a person as the calibration, and the capture is given exactly that position: no lower
    // limit is taken, so the position is not corrected from the photos (the record carries no limit and no corrected mapping), also for a
    // caller that takes a corrected position. Any other position, a position of another condition and a condition that was not kept by hand
    // take the limit as before.
    {
        auto own=given(ex::ConfirmedPositionSource::fixed_condition,truth);own.live_takes_photo_correction=true;
        own.confirmed_position->condition_sha256=own.condition_sha256;
        CHECK(ex::IsConditionPosition(*own.confirmed_position,own.base_pose));
        CHECK(ex::PhotoCorrectionLowerLimitOf(own)==std::optional<double>(kMadeUpLowerLimit));
        own.condition_position_kept_by_hand=true;
        CHECK(!ex::PhotoCorrectionLowerLimitOf(own).has_value());
        const auto x=run(own);
        const auto& p=x.prepared.capture.photo_correction;
        CHECK(p && !p->minimum_difference_px && !p->corrected_mapping && !p->remade_gate && x.prepared.capture.level.level!=ex::GeometryLevel::photo_corrected);
        recorded(x,own,__LINE__);
        auto moved=given(ex::ConfirmedPositionSource::after_capture,far);moved.live_takes_photo_correction=true;moved.condition_position_kept_by_hand=true;
        CHECK(ex::PhotoCorrectionLowerLimitOf(moved)==std::optional<double>(kMadeUpLowerLimit));
        auto foreign=own;foreign.confirmed_position->condition_sha256=fx::Hex64('9');
        CHECK(ex::PhotoCorrectionLowerLimitOf(foreign)==std::optional<double>(kMadeUpLowerLimit));
        auto none=request;none.live_takes_photo_correction=true;none.condition_position_kept_by_hand=true;
        CHECK(ex::PhotoCorrectionLowerLimitOf(none)==std::optional<double>(kMadeUpLowerLimit));
    }
    CHECK(range_compared>0);
}

// More scenes of the photo correction on the capture path, each through PrepareCaptureRegistration, MeasureCaptureRegistrationGate,
// ApplyPhotoCorrection and the record's v11 writer and reader (CaptureRecordHolds), on the synthetic rig of PhotoCorrectionCapture. The lower
// limit is the made-up one and the caller takes a corrected position, unless a scene says otherwise.
//  (1) A range the condition does not apply (applyBeyondEnvelope false, as an ordinary condition): an estimate beyond it gives no candidate and no
//      seam difference, and the capture stops at kept-beyond-range, not at kept-estimate-not-verified; so does an estimate the estimator itself
//      calls out of the envelope. The same range applied: the difference is measured, and the position still stays.
//  (2) The condition's own position given (the first capture after a calibration: the level G4) while the sheet lies elsewhere: corrected. The
//      true position given in the same condition: never corrected, although the estimate started from the condition's position.
//  (3) The gate on the composite of the given position, with a line wide enough that its maximum is within it: kept within the line, nothing
//      remade; the same gate not run (it threw): kept unmeasured, nothing remade; within the line but with its placement contradicted: remade,
//      and corrected without comparing the maxima; the same without time for the remake: kept for the time.
//  (4) The next capture given the corrected mapping: the seam difference is exactly 0, nothing is remade, its composite is the corrected one.
//  (5) A sheet that repeats one pattern: no trusted estimate, the position stays.
//  (6) A cost of the stage photo-correction that is not finite or below 0: refused before anything is estimated.
A0_TEST_OWN_FRAME void PhotoCorrectionCaptureScenes(){
    std::cout<<"more scenes of the photo correction on the capture path\n";
    const rig::Rig g;
    const auto a=rig::Raw(g.a,false),b=rig::Raw(g.b,false);
    const std::string sha=fx::Hex64('7');
    auto request=Request(g,a,b,4);
    request.condition_sha256=sha;request.photo_correction_minimum_difference_px=kMadeUpLowerLimit;request.live_takes_photo_correction=true;
    const std::uint32_t seam=request.estimator.geometry.seam_column;
    const cr::PoseModel model_b(g.parameters.camera_b);
    const auto centre_a=cr::PoseModel(g.parameters.camera_a).Centre({});
    const auto difference=[&](const ex::RegisteredMapping& x,const ex::RegisteredMapping& y){
        return ex::SeamDifferencePx(model_b,centre_a,cr::SurfaceOriginMm(g.raster,seam),cr::FrameOfRaster(g.raster),x,y,seam,g.raster.height_pixels);
    };
    // The cameras are the profile's own: the true position of B is the request's base pose with a flat sheet.
    const ex::RegisteredMapping truth{request.base_pose,ex::SurfacePlane{},std::nullopt};
    auto far=truth;far.pose.tx_mm+=4;   // across the seam, past the lower limit
    struct Run {ex::PreparedCaptureRegistration prepared;ex::GeometryLevel first_level{};rg::RegistrationGateResult given_gate;ex::SavedFixedCompositeRegistration record;std::uint64_t estimates{};};
    // One capture through the path. before_gate and after_gate run around the gate on the composite of the given position (a scene of that gate).
    const auto run=[&](const ex::CaptureRegistrationRequest& r,const std::function<void()>& before_gate,const std::function<void(ex::PreparedCaptureRegistration&)>& after_gate){
        Run out;
        const auto before=ex::CaptureEstimateRunsForTest();
        out.prepared=ex::PrepareCaptureRegistration(r);
        out.first_level=out.prepared.capture.level.level;
        if(before_gate)before_gate();
        ex::MeasureCaptureRegistrationGate(r,out.prepared);
        if(after_gate)after_gate(out.prepared);
        out.given_gate=out.prepared.capture.gate;
        ex::ApplyPhotoCorrection(r,out.prepared);
        out.estimates=ex::CaptureEstimateRunsForTest()-before;
        out.record=ex::RecordOfCapture(Identity(),r,out.prepared,kHash);
        return out;
    };
    const auto plain=[&](const ex::CaptureRegistrationRequest& r){return run(r,{},{});};
    const auto outcome=[](const Run& x){return x.prepared.capture.photo_correction?x.prepared.capture.photo_correction->outcome:std::string("none");};
    const auto recorded=[&](const Run& x,const ex::CaptureRegistrationRequest& r,int line){(void)CaptureRecordHolds(x.record,x.prepared.capture,r,x.estimates,line);};
    const auto given=[&](const ex::CaptureRegistrationRequest& base,ex::ConfirmedPositionSource source,const ex::RegisteredMapping& m){
        auto r=base;r.confirmed_position=Position(source,m.pose,m.surface);return r;
    };
    // (6) Refused at the entrance, before the estimate.
    for(const double bad:{-1.0,std::nan(""),std::numeric_limits<double>::infinity()}){
        auto r=given(request,ex::ConfirmedPositionSource::after_capture,far);r.design.photo_correction_ms=bad;
        const auto before=ex::CaptureEstimateRunsForTest();
        CHECK(Throws([&]{(void)ex::PrepareCaptureRegistration(r);}) && ex::CaptureEstimateRunsForTest()==before);
    }
    // (1) A range the condition does not apply. Every range is made tiny, so the estimate is beyond it; the entrance then allows the condition's own
    // position only, and that is the position given.
    {
        auto r=request;
        r.lines.envelope.position_mm=r.lines.envelope.rotation_deg=r.lines.envelope.tilt_deg=r.lines.envelope.height_percent=1e-12;
        r.lines.apply_beyond_envelope=false;
        r.confirmed_position=Position(ex::ConfirmedPositionSource::auto_button,r.base_pose);
        const auto x=plain(r);
        const auto& c=x.prepared.capture;
        CHECK(c.registration.has_estimate && c.registration.state==cr::RegistrationState::verified && ex::PhotoCorrectionBeyondRange(c,r.base_pose,r.lines));
        CHECK(outcome(x)=="kept-beyond-range" && !c.level.estimate_hit && c.photo_correction && !c.photo_correction->seam_difference_px && !c.photo_correction->remade_gate);
        CHECK(x.first_level==ex::GeometryLevel::g4 && c.level.level==ex::GeometryLevel::g4);
        recorded(x,r,__LINE__);
        // The same range applied: the candidate is made and the difference measured, and row 5 still keeps the position (before row 6).
        auto applied=r;applied.lines.apply_beyond_envelope=true;
        const auto y=plain(applied);
        const auto& d=y.prepared.capture;
        CHECK(outcome(y)=="kept-beyond-range" && d.level.estimate_hit && d.photo_correction && d.photo_correction->seam_difference_px && !d.photo_correction->remade_gate);
        CHECK(d.level.level==ex::GeometryLevel::g4);
        recorded(y,applied,__LINE__);
    }
    // An estimate the estimator calls out of the envelope: the condition's base pose is 3 mm off the sheet's true position along the seam, and the
    // envelope's position is 2 mm (the estimator's and the condition's alike, as one condition gives both). The condition does not apply the range;
    // the condition's own position is given.
    {
        auto r=request;
        r.base_pose.ty_mm+=3;
        r.estimator.envelope.position_mm=2;r.lines.envelope=r.estimator.envelope;r.lines.apply_beyond_envelope=false;
        r.confirmed_position=Position(ex::ConfirmedPositionSource::auto_button,r.base_pose);
        const auto x=plain(r);
        const auto& c=x.prepared.capture;
        std::cout<<"  estimate off the base pose: "<<cr::RegistrationStateCode(c.registration.state)<<", outcome "<<outcome(x)<<'\n';
        CHECK(c.registration.has_estimate && c.registration.state==cr::RegistrationState::out_of_envelope);
        CHECK(outcome(x)=="kept-beyond-range" && !c.level.estimate_hit && c.photo_correction && !c.photo_correction->seam_difference_px && !c.photo_correction->remade_gate);
        CHECK(c.level.level==ex::GeometryLevel::g4);
        recorded(x,r,__LINE__);
    }
    // (2) The condition's base pose 4 mm off the sheet's true position along the seam (the sheet was exchanged after the calibration), and the
    // condition's own position given: the composite is first drawn at G4, the estimate finds the sheet, and the position is corrected to it.
    {
        auto condition=request;condition.base_pose.ty_mm+=4;
        const ex::RegisteredMapping own{condition.base_pose,ex::SurfacePlane{},std::nullopt};
        const auto r=given(condition,ex::ConfirmedPositionSource::auto_button,own);
        CHECK(r.confirmed_position && ex::IsConditionPosition(*r.confirmed_position,r.base_pose));
        const auto x=plain(r);
        const auto& c=x.prepared.capture;
        const auto& p=c.photo_correction;
        std::cout<<"  the condition's own position: first level "<<ex::GeometryLevelCode(x.first_level)<<", outcome "<<outcome(x)<<'\n';
        CHECK(x.first_level==ex::GeometryLevel::g4 && c.confirmed_check && !c.confirmed_check->used);
        CHECK(p && p->seam_difference_px && *p->seam_difference_px>kMadeUpLowerLimit);
        CHECK(outcome(x)=="corrected" && c.level.level==ex::GeometryLevel::photo_corrected);
        recorded(x,r,__LINE__);
        if(p && p->corrected_mapping){
            CHECK(SameBits(p->corrected_mapping->pose,c.registration.pose) && difference(*p->corrected_mapping,truth)<=difference(own,truth));
            CHECK(x.prepared.composite.image.bgr==ex::RenderMappedFixedSeam(a,b,ex::RegisteredDocumentMappedFixedSeamInput(g.parameters,*p->corrected_mapping,seam),seam,
                ex::kSeamBlendDesign,ex::kColorMatchFeathered,4).image.bgr);
        }
        CHECK(c.confirmed_position && ex::IsConditionPosition(*c.confirmed_position,r.base_pose) && c.confirmed_position->source==ex::ConfirmedPositionSource::auto_button);
        // The true position given in the same condition: the estimate starts from the condition's position and still finds the sheet, so the
        // difference is within the lower limit and the position stays.
        const auto t=given(condition,ex::ConfirmedPositionSource::after_capture,truth);
        const auto y=plain(t);
        CHECK(outcome(y)=="kept-difference-within-band" && y.prepared.capture.level.level==ex::GeometryLevel::confirmed && !y.prepared.capture.photo_correction->remade_gate);
        recorded(y,t,__LINE__);
    }
    // (3) The gate on the composite of the given position (4 mm across the seam from the true position). The condition's line is made wide (20 px, a
    // made-up number of this test) so that the maximum the gate measures there is within it.
    {
        auto wide=request;wide.lines.seam_limit_px=20;
        const auto r=given(wide,ex::ConfirmedPositionSource::after_capture,far);
        // Within the line: kept, nothing remade.
        const auto x=plain(r);
        const auto& p=x.prepared.capture.photo_correction;
        CHECK(p && p->seam_difference_px && *p->seam_difference_px>kMadeUpLowerLimit);
        CHECK(p && p->given_gate.maximum_px && *p->given_gate.maximum_px+r.lines.seam_guard_band_px<=r.lines.seam_limit_px && !p->given_gate.placement_mismatch);
        CHECK(outcome(x)=="kept-gate-within-line" && x.prepared.capture.level.level==ex::GeometryLevel::confirmed && p && !p->remade_gate);
        recorded(x,r,__LINE__);
        // The gate throws (here the clock it reads fails while it is planned): the gate is not run, the position is kept unmeasured, nothing is remade.
        bool clock_fails=false;
        auto failing=r;failing.remaining_ms=[&clock_fails]()->double{if(clock_fails)throw std::runtime_error("the clock failed (test)");return 1e9;};
        const auto n=run(failing,[&]{clock_fails=true;},[&](ex::PreparedCaptureRegistration&){clock_fails=false;});
        clock_fails=false;
        const auto& q=n.prepared.capture.photo_correction;
        CHECK(n.given_gate.state==rg::GateState::not_run);
        CHECK(outcome(n)=="kept-gate-unmeasured" && q && !q->given_gate.maximum_px && !q->remade_gate && n.prepared.capture.level.level==ex::GeometryLevel::confirmed);
        recorded(n,failing,__LINE__);
        // The seam gate finds the placement contradicted (its wide search disagrees) while the maximum is within the line: the result is made here
        // as the gate makes it (the seam gate's finding global-placement-mismatch, the gate failed for displacement, no placement basis).
        const auto contradict=[](ex::PreparedCaptureRegistration& prepared){
            auto& gate=prepared.capture.gate;
            if(!gate.seam_gate)return;
            auto& inner=*gate.seam_gate;
            inner.state=a0::m2::seam_gate::SeamGateState::fail;
            inner.global_contradicted=std::max<std::uint32_t>(inner.global_contradicted,1);
            inner.findings.push_back({"global-placement-mismatch","retake-then-recalibrate"});
            gate.findings=inner.findings;
            gate.state=rg::GateState::fail;gate.cause=rg::GateCause::displacement;gate.remedy=std::string(rg::GateCauseRemedy(gate.cause));gate.lift.reset();
            gate.placement=rg::PlacementBasis::none;
            std::erase_if(gate.gate_findings,[](const rg::GateFinding& f){return f.reason=="placement-unverified";});
        };
        const auto m=run(r,{},contradict);
        const auto& s=m.prepared.capture.photo_correction;
        CHECK(rg::PlacementContradicted(m.given_gate) && m.given_gate.after.maximum_px && *m.given_gate.after.maximum_px+r.lines.seam_guard_band_px<=r.lines.seam_limit_px);
        CHECK(s && s->given_gate.placement_mismatch && s->remade_gate && s->remade_gate->maximum_px && !s->remade_gate->placement_mismatch);
        CHECK(outcome(m)=="corrected" && m.prepared.capture.level.level==ex::GeometryLevel::photo_corrected);
        if(s && s->remade_gate){
            const auto report_gate=ex::PhotoCorrectionGateOf(m.prepared.capture.gate);
            CHECK(report_gate.state==s->remade_gate->state && report_gate.maximum_px==s->remade_gate->maximum_px && !report_gate.placement_mismatch);
        }
        recorded(m,r,__LINE__);
        // The same without time for the remake: the contradicted placement calls for the remake, and the time plan keeps the position (row 9).
        auto late=r;
        double stages=0;for(const double cost:late.design.costs.stage_ms)stages+=cost;
        const double constant=stages+late.design.costs.tail_reserve_ms+late.design.photo_correction_ms-1;
        late.remaining_ms=[constant]{return constant;};
        const auto t=run(late,{},contradict);
        CHECK(!t.prepared.photo_correction_planned && rg::PlacementContradicted(t.given_gate));
        CHECK(outcome(t)=="kept-time-budget" && t.prepared.capture.level.level==ex::GeometryLevel::confirmed && !t.prepared.capture.photo_correction->remade_gate);
        recorded(t,late,__LINE__);
    }
    // (4) The capture after a correction: the live view takes the corrected mapping and gives it with the next capture. The estimate finds the same
    // mapping, so the seam difference is exactly 0, nothing is remade, and the composite is the corrected one, bit for bit.
    {
        const auto r=given(request,ex::ConfirmedPositionSource::after_capture,far);
        const auto first=plain(r);
        const auto& p=first.prepared.capture.photo_correction;
        CHECK(outcome(first)=="corrected" && p && p->corrected_mapping);
        recorded(first,r,__LINE__);
        if(p && p->corrected_mapping){
            const auto next=given(request,ex::ConfirmedPositionSource::after_capture,*p->corrected_mapping);
            const auto x=plain(next);
            const auto& q=x.prepared.capture.photo_correction;
            CHECK(outcome(x)=="kept-difference-within-band" && q && q->seam_difference_px==std::optional<double>(0.0) && !q->remade_gate && !q->corrected_mapping);
            CHECK(x.prepared.capture.level.level==ex::GeometryLevel::confirmed && SameBits(x.prepared.capture.level.mapping.pose,p->corrected_mapping->pose) &&
                SamePlaneBits(x.prepared.capture.level.mapping.surface,p->corrected_mapping->surface));
            CHECK(x.prepared.composite.image.bgr==first.prepared.composite.image.bgr);
            recorded(x,next,__LINE__);
        }
    }
    // (5) A sheet that repeats one pattern (a period of 14 mm, a made-up number of this test): no trusted estimate, the position stays.
    {
        const auto ra=rig::RawRepeating(g.a,14),rb=rig::RawRepeating(g.b,14);
        auto repeating=Request(g,ra,rb,4);
        repeating.condition_sha256=sha;repeating.photo_correction_minimum_difference_px=kMadeUpLowerLimit;repeating.live_takes_photo_correction=true;
        repeating.confirmed_position=Position(ex::ConfirmedPositionSource::after_capture,far.pose,far.surface);
        const auto x=plain(repeating);
        std::cout<<"  repeating sheet: estimate "<<cr::RegistrationStateCode(x.prepared.capture.registration.state)<<", outcome "<<outcome(x)<<'\n';
        CHECK(outcome(x)=="kept-estimate-not-verified" && x.prepared.capture.level.level==ex::GeometryLevel::confirmed && !x.prepared.capture.photo_correction->remade_gate);
        recorded(x,repeating,__LINE__);
    }
}

// The decision, the writer and the reader on one grid (with the two placement mismatches): an input of rows 8 to 12 → Decide → the record of that
// outcome, which the writer and the reader take; the same record with any other of the twelve outcomes is refused by both.
A0_TEST_OWN_FRAME void ReportV11DecisionGrid(double lambda){
    std::cout<<"report v11: the decision, the writer and the reader on one grid\n";
    namespace phc=a0::m2::experimental::photo_correction;
    const auto gate_of=[](std::optional<double> maximum,bool mismatch){
        auto gate=GateWith(maximum);
        if(gate.state!=rg::GateState::not_run && mismatch){gate.state=rg::GateState::fail;gate.cause=rg::GateCause::displacement;gate.placement_mismatch=true;}
        return gate;
    };
    int taken=0,refused_others=0,cases=0;
    for(const std::optional<double> given_maximum:{std::optional<double>(0.5),std::optional<double>(2.0)})
    for(const bool given_mismatch:{false,true})
    for(const bool time:{true,false})
    for(const std::optional<double> remade_maximum:{std::optional<double>(),std::optional<double>(0.5),std::optional<double>(1.9),std::optional<double>(2.5)})
    for(const bool remade_mismatch:{false,true}){
        const auto first=gate_of(given_maximum,given_mismatch),remade=gate_of(remade_maximum,remade_mismatch);
        phc::Input in;
        in.position_given=true;in.minimum_difference_px=kMadeUpLowerLimit;in.estimate_present=true;in.estimate_trusted=true;in.candidate_present=true;
        in.within_range=true;in.difference_px=3.0;in.gate_given_maximum_px=first.maximum_px;in.gate_given_placement_mismatch=first.placement_mismatch;
        in.gate_limit_px=Lines().seam_limit_px;in.gate_guard_band_px=Lines().seam_guard_band_px;in.time_budget_allows_remake=time;
        const auto early=phc::DecideBeforeRemake(in);
        const bool remake=std::holds_alternative<phc::NeedsRemake>(early);
        if(remake){in.gate_remade_maximum_px=remade.maximum_px;in.gate_remade_placement_mismatch=remade.placement_mismatch;}
        const auto decided=phc::Decide(in).outcome;
        const int row=phc::OutcomeRow(decided);
        ++cases;
        // The record of that outcome, with the gates of the grid.
        auto spec=SpecOfRow(row,lambda);
        spec.given_gate=GateSpecOf(first);
        if(row>=10)spec.remade_gate=GateSpecOf(remade);else spec.remade_gate.reset();
        auto r=RecordOfRow(row,spec,lambda);
        SetReportGate(r,row==12?remade:first);ex::DeriveSavedFixedCompositeRegistration(r,kHash);
        const auto refusal=WriterRefusal(r);
        Check(refusal.empty(),("the writer takes the decided record: "+refusal).c_str(),__LINE__);
        if(!refusal.empty())continue;
        const auto text=ReportTextV11(r);
        CHECK(Reads(text));
        ++taken;
        for(const auto other:phc::kAllOutcomes){
            if(other==decided)continue;
            const auto code=std::string(phc::OutcomeCode(other));
            const bool reader_refuses=!Reads(ReplacedOnce(text,"\"outcome\":\""+std::string(phc::OutcomeCode(decided))+"\"","\"outcome\":\""+code+"\"",__LINE__));
            auto changed=r;changed.registration.photo_correction->outcome=code;
            const bool writer_refuses=!WriterRefusal(changed).empty();
            Check(reader_refuses && writer_refuses,("another outcome is refused: "+code).c_str(),__LINE__);
            refused_others+=reader_refuses && writer_refuses;
        }
    }
    CHECK(cases==64 && taken==cases && refused_others==cases*11);
}

// The placement contradiction revision of ADR-0046 (its 4): the first composite's placement contradicted and the remade composite's ruling could not
// confirm its placement (placement-unverified, verifiedBy none). The remade one is taken (row 12); its record says that the placement could not be
// confirmed (the warning placement-unverified) and is not judged within the criteria. Through the gate's copy, the record, the writer and the reader.
A0_TEST_OWN_FRAME void ReportV11RemadeUnverified(double lambda){
    std::cout<<"report v11: a remade composite whose placement could not be confirmed\n";
    ex::PhotoCorrectionGate first=GateWith(0.5);
    first.state=rg::GateState::fail;first.cause=rg::GateCause::displacement;first.placement_mismatch=true;
    auto spec=SpecOfRow(12,lambda);
    spec.given_gate=GateSpecOf(first);
    // The remade gate as the gate gives it: undetermined, no cause, a maximum, the finding placement-unverified, the placement none.
    auto r=RecordOfRow(12,spec,lambda);
    SetReportGate(r,GateWith(0.5));
    auto& gate=r.registration.gate;
    gate.state=rg::GateState::undetermined;gate.cause=rg::GateCause::none;gate.placement=rg::PlacementBasis::none;
    gate.gate_findings.push_back({"placement-unverified","review-visually"});
    const auto copy=ex::PhotoCorrectionGateOf(gate);
    CHECK(!copy.placement_mismatch && copy.state==rg::GateState::undetermined && copy.maximum_px && *copy.maximum_px==0.5);
    r.registration.photo_correction->remade_gate=copy;
    ex::DeriveSavedFixedCompositeRegistration(r,kHash);
    const auto refusal=WriterRefusal(r);
    CHECK(refusal.empty());
    if(!refusal.empty()){std::cerr<<"  "<<refusal<<'\n';return;}
    CHECK(r.registration.photo_correction->outcome=="corrected" && r.registration.level.level==ex::GeometryLevel::photo_corrected);
    CHECK(FindWarning(r.warnings,ex::WarningCode::placement_unverified)!=nullptr && r.assessment.state!=ex::AssessmentState::within_criteria);
    const auto text=ReportTextV11(r);
    CHECK(Reads(text));
    if(Reads(text)){
        const auto back=ex::ReadFixedCompositeRegistrationReport(text,kHash);
        CHECK(back.registration.photo_correction->remade_gate && back.registration.photo_correction->remade_gate->state==rg::GateState::undetermined &&
            !back.registration.photo_correction->remade_gate->placement_mismatch && back.assessment.state==r.assessment.state);
    }
}

// ---- The report v12 (#456): the warning seam-unused-rows-beyond ----
// A report v12 text of a record: what a capture writes now (v11's members and one more warning code).
A0_TEST_OWN_FRAME std::string ReportTextV12(const ex::SavedFixedCompositeRegistration& r){
    return "{\"schema\":\"a0.uncalibrated-still-review.v12\",\"fixedCompositeRegistration\":"+ex::FixedCompositeRegistrationJson(r,ex::RegistrationReportFormat::v12)+
        ",\"warnings\":"+ex::RegistrationWarningsJson(r.warnings)+",\"assessment\":"+ex::RegistrationAssessmentJson(r.assessment)+"}";
}
// The record of row 1 at the level G1 with the split, whose seam gate passed (maximum 0.4 against the line 1 and the guard band 0.25) and whose correct rows'
// reference (the rows the pass or fail did not use) has this maximum.
A0_TEST_OWN_FRAME ex::SavedFixedCompositeRegistration SplitG1Record(double lambda,double corrected_maximum){
    auto r=RecordOfRow(1,lambda);
    auto& c=r.registration;
    c.level.level=ex::GeometryLevel::g1;c.level.mapping.parallax=ex::ParallaxProfileOf(c.parallax,r.seam_column);
    auto& p=c.parallax;p.verify_period_rows=2;p.verify_phase=1;p.summary.points_excluded=12;
    for(auto& row:p.rows)row.hole=false;
    auto& gate=c.gate;
    gate.rows.rows_corrected=2;gate.rows.corrected={{100,131},{228,259}};
    rg::GateCorrectedReference k;k.after.maximum_px=corrected_maximum;k.after.maxima.two_directional_px=corrected_maximum;k.before.maximum_px=corrected_maximum;
    k.rows_with_content=2;k.rows_measured=2;
    gate.corrected=k;
    ex::DeriveSavedFixedCompositeRegistration(r,kHash);
    return r;
}
const ex::RegistrationWarning* UnusedRowsWarning(const std::vector<ex::RegistrationWarning>& v){
    for(const auto& w:v)if(w.code==ex::WarningCode::seam_unused_rows_beyond)return &w;
    return nullptr;
}
A0_TEST_OWN_FRAME void ReportV12(){
    std::cout<<"report v12: the warning for the rows the seam gate did not use\n";
    const double lambda=LambdaOf(Record(ex::GeometryLevel::g2),60);
    // The code is the one v12 adds: spelled, found and parsed through its own table, and not a code of v8 or v9.
    CHECK(ex::kWarningCodeTextsV12.size()==1 && ex::WarningCodeText(ex::WarningCode::seam_unused_rows_beyond)=="seam-unused-rows-beyond");
    CHECK(ex::ParseWarningCode("seam-unused-rows-beyond")==ex::WarningCode::seam_unused_rows_beyond && ex::IsWarningCodeOfV12(ex::WarningCode::seam_unused_rows_beyond));
    CHECK(!ex::IsWarningCodeOfV9(ex::WarningCode::seam_unused_rows_beyond) && !ex::IsWarningCodeOfV12(ex::WarningCode::seam_displacement));
    // The correct rows within the line (the edge: the maximum plus the guard band equal to the line is within): no warning, and v11 still writes the record.
    for(const double maximum:{0.0,0.5,0.75}){
        const auto r=SplitG1Record(lambda,maximum);
        CHECK(r.registration.gate.state==rg::GateState::pass && !UnusedRowsWarning(r.warnings) && !HasCode(r.warnings,ex::WarningCode::seam_displacement));
        CHECK(WriterRefusal(r,ex::RegistrationReportFormat::v12).empty() && Reads(ReportTextV12(r)));
        CHECK(WriterRefusal(r,ex::RegistrationReportFormat::v11).empty() && Reads(ReportTextV11(r)));
    }
    // Past the line: one warning of the class exceeded, the value and the line as the displacement warning has them, nothing to do (the sentence says what to do).
    const auto r=SplitG1Record(lambda,0.8);
    const auto* w=UnusedRowsWarning(r.warnings);
    CHECK(w!=nullptr && r.registration.gate.state==rg::GateState::pass && !HasCode(r.warnings,ex::WarningCode::seam_displacement));
    if(!w)return;
    CHECK(w->warning_class==ex::WarningClass::exceeded && w->component==ex::WarningComponent::seam && w->value==0.8+0.25 && w->limit==1.0 &&
        w->unit==ex::WarningUnit::px && w->remedy==ex::Remedy::none && w->interpretations.empty());
    CHECK(std::count_if(r.warnings.begin(),r.warnings.end(),[](const ex::RegistrationWarning& x){return x.code==ex::WarningCode::seam_unused_rows_beyond;})==1);
    CHECK(r.assessment.state==ex::AssessmentState::outside_criteria &&
        std::find(r.assessment.exceeded.begin(),r.assessment.exceeded.end(),ex::WarningCode::seam_unused_rows_beyond)!=r.assessment.exceeded.end());
    // The v12 text reads back as it was written, and says the code.
    const auto text=ReportTextV12(r);
    CHECK(Reads(text) && text.find("\"seam-unused-rows-beyond\"")!=std::string::npos);
    if(Reads(text)){
        const auto back=ex::ReadFixedCompositeRegistrationReport(text,kHash);
        CHECK(ReportTextV12(back)==text && UnusedRowsWarning(back.warnings)!=nullptr);
    }
    // A v8 to v11 writer does not write a record that has the warning, and a v8 to v11 reader does not read the code.
    CHECK(WriterRefusal(r,ex::RegistrationReportFormat::v11)=="report v11 record is not consistent: warnings");
    for(const auto format:{ex::RegistrationReportFormat::v8,ex::RegistrationReportFormat::v9,ex::RegistrationReportFormat::v10})
        CHECK(!WriterRefusal(r,format).empty());
    const auto as_v11=ReplacedOnce(text,"a0.uncalibrated-still-review.v12","a0.uncalibrated-still-review.v11",__LINE__);
    CHECK(!Reads(as_v11) && ReadRefusal(as_v11)=="report v11: warning code");
    // A record without the warning is a v11 record as it was (a report written before v12 reads as it was written), and is not a consistent v12 record.
    auto before=r;
    std::erase_if(before.warnings,[](const ex::RegistrationWarning& x){return x.code==ex::WarningCode::seam_unused_rows_beyond;});
    before.assessment=ex::DeriveRegistrationAssessment(before.warnings,before.registration.gate.state);
    const auto old_text=ReportTextV11(before);
    CHECK(WriterRefusal(before,ex::RegistrationReportFormat::v11).empty() && Reads(old_text));
    if(Reads(old_text)){
        const auto back=ex::ReadFixedCompositeRegistrationReport(old_text,kHash);
        CHECK(ReportTextV11(back)==old_text && !UnusedRowsWarning(back.warnings));
    }
    CHECK(WriterRefusal(before,ex::RegistrationReportFormat::v12)=="report v12 record is not consistent: warnings");
}

// ---- The report v13 (#456): three numbers kept to look back on ----
// layout.bandMeasureHalfWidthPx, registration.diagnostics.counts.anchorBlocks and gate.placement.byEstimate. Nothing reads them for a decision; the
// older versions have no such members.
A0_TEST_OWN_FRAME ex::SavedFixedCompositeRegistration RecordV13(){
    // A record a capture writes from v11 on (the surface rule of v10 and the three members of v11, as row 1 of the photo correction has them),
    // with the three numbers of v13.
    auto r=RecordOfRow(1,LambdaOf(Record(ex::GeometryLevel::g2),60));
    r.registration.band_measure_half_width_px=128;
    r.registration.registration.diagnostics.anchor_blocks=5;
    r.registration.gate.placement_by_estimate=rg::PlacementByEstimate{r.registration.registration.diagnostics.unique_blocks,r.registration.registration.diagnostics.consistent_blocks};
    ex::DeriveSavedFixedCompositeRegistration(r,kHash);
    return r;
}
A0_TEST_OWN_FRAME void ReportV13(){
    std::cout<<"report v13: the band's half width, the anchors count and what the gate was given as an estimate\n";
    const auto r=RecordV13();
    CHECK(WriterRefusal(r,ex::RegistrationReportFormat::v13).empty());
    const auto text=ReportTextV13(r);
    // Where the three sit in the JSON.
    CHECK(text.find("\"layout\":{\"mixingWidthPx\":8,\"omegaMarginPx\":8,\"guardPx\":16,\"bandHalfWidthPx\":256,\"bandMeasureHalfWidthPx\":128}")!=std::string::npos);
    CHECK(text.find("\"anchorBlocks\":5")!=std::string::npos);
    CHECK(text.find("\"placement\":{\"verifiedBy\":")!=std::string::npos && text.find("\"byEstimate\":{\"uniqueBlocks\":8,\"consistentBlocks\":8}")!=std::string::npos);
    // It reads back as it was written.
    CHECK(Reads(text));
    if(Reads(text)){
        const auto back=ex::ReadFixedCompositeRegistrationReport(text,kHash);
        CHECK(back.registration.band_measure_half_width_px && *back.registration.band_measure_half_width_px==128);
        CHECK(back.registration.registration.diagnostics.anchor_blocks==5);
        CHECK(back.registration.gate.placement_by_estimate && back.registration.gate.placement_by_estimate->unique_blocks==8 &&
            back.registration.gate.placement_by_estimate->consistent_blocks==8);
        CHECK(ReportTextV13(back)==text);
    }
    // The one mechanism: the two numbers of the estimate the gate was given are the estimate's own counts (registration.diagnostics.counts), and the
    // v13 reader and writer refuse a record whose two sets differ.
    auto differs=r;
    differs.registration.gate.placement_by_estimate=rg::PlacementByEstimate{8,7};
    ex::DeriveSavedFixedCompositeRegistration(differs,kHash);
    CHECK(WriterRefusal(differs,ex::RegistrationReportFormat::v13)=="report v13 record is not consistent: placement by estimate counts");
    CHECK(!Reads(REPLACED(text,"\"byEstimate\":{\"uniqueBlocks\":8,\"consistentBlocks\":8}","\"byEstimate\":{\"uniqueBlocks\":8,\"consistentBlocks\":7}")));
    // A band that is 0 or wider than the estimator's band is not a band layer 2 was measured on.
    for(const std::uint32_t band:{0u,257u}){
        auto bad=r;bad.registration.band_measure_half_width_px=band;
        ex::DeriveSavedFixedCompositeRegistration(bad,kHash);
        CHECK(WriterRefusal(bad,ex::RegistrationReportFormat::v13)=="report v13 record is not consistent: layer two band");
        CHECK(ReadRefusal(REPLACED(text,"\"bandMeasureHalfWidthPx\":128","\"bandMeasureHalfWidthPx\":"+std::to_string(band)))=="report v13: layer two band");
    }
    {   // The widest band that is possible (the estimator's own) and the narrowest are written and read.
        for(const std::uint32_t band:{1u,256u}){
            auto edge=r;edge.registration.band_measure_half_width_px=band;
            ex::DeriveSavedFixedCompositeRegistration(edge,kHash);
            CHECK(WriterRefusal(edge,ex::RegistrationReportFormat::v13).empty() && Reads(ReportTextV13(edge)));
        }
    }
    // A placement verified by the estimate was given one; an estimate given to a gate that did not run is not a record.
    auto verified=r;
    verified.registration.gate.placement=rg::PlacementBasis::estimate;verified.registration.gate.placement_by_estimate.reset();
    ex::DeriveSavedFixedCompositeRegistration(verified,kHash);
    CHECK(WriterRefusal(verified,ex::RegistrationReportFormat::v13)=="report v13 record is not consistent: placement verified by estimate without one");
    auto not_run=r;
    not_run.registration.gate.state=rg::GateState::not_run;
    CHECK(!WriterRefusal(not_run,ex::RegistrationReportFormat::v13).empty());
    // A record that has none of the three (a gate given no estimate, no band measured): null, 0 and null, and it reads back as it was.
    auto none=r;
    none.registration.band_measure_half_width_px.reset();none.registration.registration.diagnostics.anchor_blocks=0;none.registration.gate.placement_by_estimate.reset();
    ex::DeriveSavedFixedCompositeRegistration(none,kHash);
    CHECK(WriterRefusal(none,ex::RegistrationReportFormat::v13).empty());
    const auto none_text=ReportTextV13(none);
    CHECK(none_text.find("\"bandMeasureHalfWidthPx\":null")!=std::string::npos && none_text.find("\"anchorBlocks\":0")!=std::string::npos &&
        none_text.find("\"byEstimate\":null")!=std::string::npos);
    CHECK(Reads(none_text));
    if(Reads(none_text)){
        const auto back=ex::ReadFixedCompositeRegistrationReport(none_text,kHash);
        CHECK(!back.registration.band_measure_half_width_px && back.registration.registration.diagnostics.anchor_blocks==0 && !back.registration.gate.placement_by_estimate);
        CHECK(ReportTextV13(back)==none_text);
    }
    // The older writers leave the three out, so a record written as v12 reads as v12 and the three are empty, 0 and empty.
    const auto v12_text=ReportTextV12(r);
    CHECK(v12_text.find("bandMeasureHalfWidthPx")==std::string::npos && v12_text.find("anchorBlocks")==std::string::npos && v12_text.find("byEstimate")==std::string::npos);
    CHECK(Reads(v12_text));
    if(Reads(v12_text)){
        const auto back=ex::ReadFixedCompositeRegistrationReport(v12_text,kHash);
        CHECK(!back.registration.band_measure_half_width_px && back.registration.registration.diagnostics.anchor_blocks==0 && !back.registration.gate.placement_by_estimate);
        CHECK(ReportTextV12(back)==v12_text);
    }
    // The members are strict both ways: a v8 to v12 reader refuses a report that has them, and the v13 reader refuses one that has not.
    for(const char* older:{"v8","v9","v10","v11","v12"})
        CHECK(!Reads(REPLACED(text,"a0.uncalibrated-still-review.v13",std::string("a0.uncalibrated-still-review.")+older)));
    CHECK(!Reads(REPLACED(v12_text,"a0.uncalibrated-still-review.v12","a0.uncalibrated-still-review.v13")));
    // Every older version still writes and reads its own record: v11 this one (with the warnings that v11 has), and v10 one without the members of v11.
    CHECK(WriterRefusal(r,ex::RegistrationReportFormat::v11).empty() && Reads(ReportTextV11(r)));
    const auto v10=AsV10(Record(ex::GeometryLevel::g2),LambdaOf(Record(ex::GeometryLevel::g2),60));
    CHECK(WriterRefusal(v10,ex::RegistrationReportFormat::v10).empty() && Reads(ReportTextV10(v10)));
}

// ---- The reason that says "the patterns disagreed" (#456, Q21) ----
// registration.reasons is an open list of strings: the code content_registration::kPatternsDisagreeReason, put after the estimator's own reasons by
// the capture's estimate site, is written and read back as it is in every report version, and a record that has no such code reads as it did.
A0_TEST_OWN_FRAME void ReportPatternsDisagree(){
    std::cout<<"report: the code that says the patterns disagreed\n";
    const std::vector<std::string> with_code{"unique-blocks",cr::kPatternsDisagreeReason};
    for(const auto& reasons:{with_code,std::vector<std::string>{"too-few-points",cr::kPatternsDisagreeReason},std::vector<std::string>{"unique-blocks"}}){
        auto r=Record(ex::GeometryLevel::g4);
        r.registration.registration.state=cr::RegistrationState::undetermined;
        r.registration.registration.has_estimate=false;
        r.registration.registration.reasons=reasons;
        ex::DeriveSavedFixedCompositeRegistration(r,kHash);
        const auto text=ReportText(r);
        CHECK(Reads(text));
        if(!Reads(text))continue;
        const auto back=ex::ReadFixedCompositeRegistrationReport(text,kHash);
        CHECK(back.registration.registration.reasons==reasons && cr::HasPatternsDisagreeReason(back.registration.registration.reasons)==(reasons.size()==2));
        CHECK(ReportText(back)==text);
    }
}

int main(int argc,char** argv){
    // Every line is written at once, so that the last one before a crash is in the log.
    std::cout<<std::unitbuf;
    // With the argument report-v11, the report v11's checks alone (the short ones; the capture paths take minutes).
    if(argc>1 && std::string(argv[1])=="report-v11"){
        try{
            ReportV11();
            const double lambda=LambdaOf(Record(ex::GeometryLevel::g2),60);
            ReportV11DecisionGrid(lambda);
            ReportV11RemadeUnverified(lambda);
            ReportV12();
            ReportV13();
            ReportPatternsDisagree();
        }catch(const std::exception& error){std::cerr<<"unexpected exception: "<<error.what()<<'\n';return 1;}
        std::cout<<checks<<" checks, "<<failures<<" failures\n";
        return failures?1:0;
    }
    try{
        RoundTrip();
        Tamper();
        PointSourceReport();
        Derivations();
        Hash();
        Components();
        Fixture();
        Plan();
        Levels();
        AlignToLayerTwo();
        MeasuredBand();
        BandStageAnchors();
        PointSource();
        Capture();
        SplitPixels();
        StageFailures();
        ConfirmedValues();
        ConfirmedLevels();
        ConfirmedReport();
        ConfirmedWarnings();
        ConfirmedCapture();
        ReportV10();
        AppliedSurface();
        ReportV11();
        PhotoCorrectionPlan();
        PhotoCorrectionGateSettings();
        {
            const double lambda=LambdaOf(Record(ex::GeometryLevel::g2),60);
            ReportV11DecisionGrid(lambda);
            ReportV11RemadeUnverified(lambda);
        }
        ReportV12();
        ReportV13();
        ReportPatternsDisagree();
        PhotoCorrectionCapture();
        PhotoCorrectionCaptureScenes();
    }catch(const std::exception& error){std::cerr<<"unexpected exception: "<<error.what()<<'\n';return 1;}
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures?1:0;
}
