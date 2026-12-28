// The JPEG path of the registered fixed composite (#417 J8): a condition v3 revision and the profile it names compose a
// two-camera pair into the condition's raster through the capture registration (estimate, layer 2, level, composite, then
// the gate), and the report v8 records it and reads back strictly. The tools that place B by a similarity refuse v8.
//
// Everything is synthetic and camera free, and no window is opened. The frames are full size (7360 x 4912, what the
// profile's camera model fixes) written as JPEG files, from the rig profile v2 fixture (10 pixels per mm, the cameras side
// by side) with a drawing-like texture in the strip around the overlap, as the v7 test of #405 builds them. The "turned"
// rig is the same one mounted a half turn.
//
// Argument 1 is the shared rig profile v2 fixture folder.
#include "a0/m2/experimental/still_review.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v2.hpp"
#include "a0/m2/experimental/fixed_composite_creation.hpp"
#include "a0/m2/experimental/fixed_composite_selection.hpp"
#include "a0/m2/experimental/fixed_scale_correction.hpp"
#include "a0/m2/experimental/fixed_scale_correction_v2.hpp"
#include "a0/m2/experimental/fixed_composite_maps.hpp"
#include "a0/m2/rig_profile_v2.hpp"
#include "similarity_scene.hpp"
#include "registered_review_fixture.hpp"
#include "still_review_raster_hook.hpp"
#include "rig_turn_cases.hpp"
#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

using namespace a0::m2::experimental;
namespace render=a0::m2::render;
namespace fs=std::filesystem;
using Microsoft::WRL::ComPtr;
using namespace std::chrono_literals;

namespace {
int checks=0,failures=0;
void Check(bool value,const char* what,int line){++checks;if(!value){++failures;std::cerr<<"FAILED (line "<<line<<"): "<<what<<'\n';}}
#define CHECK(expr) Check((expr),#expr,__LINE__)
template<class Call> bool Throws(Call call){try{call();}catch(const std::exception&){return true;}return false;}
#define REJECT(expr) Check(Throws([&]{(void)(expr);}),"rejects: " #expr,__LINE__)
using Clock=std::chrono::steady_clock;
double Since(Clock::time_point t){return std::chrono::duration<double>(Clock::now()-t).count();}

const auto kCreated=std::chrono::system_clock::time_point{std::chrono::sys_days{std::chrono::year{2026}/11/4}+12h};
void WriteText(const fs::path& path,const std::string& text){std::ofstream out(path,std::ios::binary|std::ios::trunc);out<<text;}
using namespace registered_review_fixture;
std::vector<unsigned char> ReadBytes(const fs::path& path){return ReadFileBytes(path);}

// The three members report v13 adds (#456: layout.bandMeasureHalfWidthPx, counts.anchorBlocks, placement.byEstimate) taken out of a report text, once
// each: what the older writers wrote. The schema is left as it is.
std::string WithoutV13Members(std::string text){
    for(const char* name:{"bandMeasureHalfWidthPx","anchorBlocks","byEstimate"}){
        const std::string key=std::string(",\"")+name+"\":";
        const auto at=text.find(key);
        Check(at!=std::string::npos && text.find(key,at+1)==std::string::npos,("the v13 member once: "+std::string(name)).c_str(),__LINE__);
        if(at==std::string::npos)continue;
        auto end=at+key.size();
        if(text.compare(end,4,"null")==0)end+=4;
        else if(end<text.size() && text[end]=='{')end=text.find('}',end)+1;
        else while(end<text.size() && text[end]>='0' && text[end]<='9')++end;
        text.erase(at,end-at);
    }
    return text;
}
// A report text of the same record as an older report (v11 or v12) wrote it: the three members out, the schema renamed. A v11 reader refuses the warning
// v12 added, so a record that has it has no v11 text.
std::string AsOlderReport(const std::string& text,const char* version){
    auto older=WithoutV13Members(text);
    const std::string from="\"a0.uncalibrated-still-review.v13\"";
    const auto at=older.find(from);
    Check(at!=std::string::npos,"the text names v13",__LINE__);
    if(at!=std::string::npos)older.replace(at,from.size(),std::string("\"a0.uncalibrated-still-review.")+version+"\"");
    return older;
}

struct Outcome {StillReviewResult result;SavedStillReview saved;std::string text;double seconds{};};
Outcome Run(const StillReviewRequest& request){
    Outcome o;const auto started=Clock::now();
    o.result=WriteUncalibratedStillReview(request);o.seconds=Since(started);
    o.text=ReadText(o.result.report);
    // The registered members alone first, so that a refusal says which check refused.
    if(request.fixed_composite_registration)try{(void)ReadFixedCompositeRegistrationReport(o.text,kHash);}
    catch(const std::exception& error){std::cerr<<"  the reader refused the written report ("<<o.text.size()<<" bytes): "<<error.what()<<std::endl;}
    o.saved=LoadSavedStillReview(o.result.report);
    return o;
}
std::string Describe(const Outcome& o){
    const auto& f=*o.saved.fixed_composite_registration;
    return std::string(GeometryLevelCode(f.registration.level.level))+", estimate "+std::string(content_registration::RegistrationStateCode(f.registration.registration.state))+
        ", layer 2 "+std::string(parallax_correction::ParallaxStateCode(f.registration.parallax.state))+", gate "+std::string(registration_gate::GateStateCode(f.registration.gate.state))+
        ", "+std::string(AssessmentStateText(f.assessment.state))+" ["+[&]{std::string w;for(const auto& x:f.warnings)w+=(w.empty()?"":" ")+std::string(WarningCodeText(x.code));return w;}()+
        "], gate findings ["+[&]{std::string w;for(const auto& x:f.registration.gate.findings)w+=(w.empty()?"":" ")+x.reason;for(const auto& x:f.registration.gate.gate_findings)w+=" "+x.reason;return w;}()+
        "], "+std::to_string(o.seconds)+" s";
}

fs::path root;
std::string base_profile;

void Written(const Outcome& o,const Settings& s,const char* name){
    std::cout<<name<<": "<<Describe(o)<<'\n';
    CHECK(o.saved.fixed_composite_registration.has_value() && !o.saved.fixed_composite_lens && o.text.find("\"a0.uncalibrated-still-review.v13\"")!=std::string::npos);
    CHECK(o.text.find("\"translation\"")==std::string::npos && o.text.find("\"geometryBasis\":\"fixed-composite-registration\"")!=std::string::npos);
    CHECK(o.saved.width==s.loaded.condition.raster.width_pixels && o.saved.height==s.loaded.condition.raster.height_pixels);
    const auto& f=*o.saved.fixed_composite_registration;
    CHECK(f.condition_sha256==s.loaded.file_sha256 && f.condition_sequence==1 && f.seam_column==kSeam && f.layout.mixing_width_px==kSeamBlendDesign.width_pixels);
    CHECK(f.registration.gate.state!=registration_gate::GateState::not_run);   // 900 s is time for every stage
    CHECK(o.result.registration_milliseconds.has_value() && o.result.fixed_composite_registration.has_value());
    // What the writer kept is what the reader reads.
    CHECK(FixedCompositeRegistrationJson(*o.result.fixed_composite_registration,RegistrationReportFormat::v13)==FixedCompositeRegistrationJson(f,RegistrationReportFormat::v13));
    // Report v13 (#456): the three numbers the capture kept are the ones the loader read back, and the band's half width is the smaller of the design's and the
    // estimator's (the band layer 2 was measured on) whenever the band stage ran.
    CHECK(o.result.fixed_composite_registration->registration.band_measure_half_width_px==f.registration.band_measure_half_width_px &&
        o.result.fixed_composite_registration->registration.registration.diagnostics.anchor_blocks==f.registration.registration.diagnostics.anchor_blocks &&
        o.result.fixed_composite_registration->registration.gate.placement_by_estimate.has_value()==f.registration.gate.placement_by_estimate.has_value());
    if(f.registration.band_measure_half_width_px)CHECK(*f.registration.band_measure_half_width_px>=1 && *f.registration.band_measure_half_width_px<=f.layout.band_half_width_px);
    if(f.registration.gate.placement_by_estimate)CHECK(f.registration.gate.placement_by_estimate->unique_blocks==f.registration.registration.diagnostics.unique_blocks &&
        f.registration.gate.placement_by_estimate->consistent_blocks==f.registration.registration.diagnostics.consistent_blocks);
}

// `flat` is a capture of flat frames (G4), whose report v11 can be told as a v8 one.
void Tamper(const Outcome& o,const Outcome& flat){
    std::cout<<"a changed report is refused\n";
    const auto damaged=root/"damaged";fs::create_directories(damaged);
    fs::copy_file(o.saved.jpeg,damaged/"uncalibrated-review.jpg",fs::copy_options::overwrite_existing);
    const auto report=damaged/"uncalibrated-review.json";
    const auto loads=[&](const std::string& text){WriteText(report,text);try{(void)LoadSavedStillReview(report);}catch(const std::exception&){return false;}return true;};
    CHECK(loads(o.text));
    {
        // A report at G4 that was written without a position is, apart from its schema, the v8 report plus two null members, the four members of v11
        // and the surface rule. The v8 file as a whole is read by the loader (the schema picks the reader) and gives the record that the v11 file gives
        // without its v11 members.
        const auto remove_once=[](std::string& text,const std::string& member,const char* what,int line){
            const auto at=text.find(member);
            Check(at!=std::string::npos && text.find(member,at+1)==std::string::npos,what,line);
            if(at!=std::string::npos)text.erase(at,member.size());
        };
        const std::string nulls=",\"confirmedPosition\":null,\"confirmedPositionCheck\":null";
        auto v8=WithoutV13Members(flat.text);   // the three members of v13 first (the file is the v13 file of the capture)
        remove_once(v8,nulls,"the v11 file has the two null members once",__LINE__);
        {   // The four members of v11 (the photo correction, the fallback, the warning tolerance and the refused position), up to the level.
            const auto begin=v8.find(",\"photoCorrection\":"),end=v8.find(",\"geometryLevel\":");
            Check(begin!=std::string::npos && end!=std::string::npos && begin<end && v8.find(",\"photoCorrection\":",begin+1)==std::string::npos,"the v11 file has its members once",__LINE__);
            if(begin!=std::string::npos && end!=std::string::npos && begin<end)v8.erase(begin,end-begin);
        }
        const auto& written=flat.result.fixed_composite_registration;
        CHECK(written && written->registration.seam_line_lambda);
        if(written && written->registration.seam_line_lambda)
            remove_once(v8,",\"surfaceRule\":{\"rule\":\"level-through-seam-line\",\"lambda\":"+FormatRecordNumber(*written->registration.seam_line_lambda)+"}",
                "the v11 file has its surface rule once",__LINE__);
        const std::string v11_schema="a0.uncalibrated-still-review.v13";
        const auto schema=v8.find(v11_schema);
        Check(schema!=std::string::npos,"the v11 file names its schema",__LINE__);
        if(schema!=std::string::npos)v8.replace(schema,v11_schema.size(),"a0.uncalibrated-still-review.v8");
        const auto as_v8=root/"as-v8";fs::create_directories(as_v8);
        fs::copy_file(flat.saved.jpeg,as_v8/"uncalibrated-review.jpg",fs::copy_options::overwrite_existing);
        WriteText(as_v8/"uncalibrated-review.json",v8);
        try{
            const auto read=LoadSavedStillReview(as_v8/"uncalibrated-review.json");
            const auto& v8_record=read.fixed_composite_registration;
            CHECK(v8_record.has_value() && v8_record->registration.level.level==flat.saved.fixed_composite_registration->registration.level.level &&
                !v8_record->registration.confirmed_position && !v8_record->registration.confirmed_check);
            if(v8_record){
                auto older=*flat.saved.fixed_composite_registration;
                older.registration.photo_correction.reset();older.registration.composite_fallback.reset();older.registration.warning_tolerance.reset();
                older.registration.refused_position.reset();
                CHECK(FixedCompositeRegistrationJson(*v8_record)==FixedCompositeRegistrationJson(older));
                CHECK(FixedCompositeRegistrationJson(*v8_record,RegistrationReportFormat::v9)==FixedCompositeRegistrationJson(older,RegistrationReportFormat::v9));
            }
        }catch(const std::exception& error){Check(false,("the v8 file is read: "+std::string(error.what())).c_str(),__LINE__);}
    }
    const auto changed=[&](const std::string& from,const std::string& to){
        const auto at=o.text.find(from);
        if(at==std::string::npos||o.text.find(from,at+1)!=std::string::npos){Check(false,("token not unique: "+from).c_str(),__LINE__);return std::string(o.text);}
        auto t=o.text;t.replace(at,from.size(),to);return t;
    };
    const auto rejected=[&](const std::string& from,const std::string& to,int line){
        const bool ok=!loads(changed(from,to));
        if(!ok)std::cerr<<"  accepted a changed report: "<<from<<" -> "<<to<<'\n';
        Check(ok,"a changed report is refused",line);
    };
#define REJECTED(a,b) rejected(a,b,__LINE__)
    const auto& f=*o.saved.fixed_composite_registration;
    REJECTED("a0.uncalibrated-still-review.v13","a0.uncalibrated-still-review.v7");
    REJECTED("a0.uncalibrated-still-review.v13","a0.uncalibrated-still-review.v8");   // v8 has no confirmedPosition members
    REJECTED("a0.uncalibrated-still-review.v13","a0.uncalibrated-still-review.v9");
    REJECTED("a0.uncalibrated-still-review.v13","a0.uncalibrated-still-review.v10");  // v10 has no photoCorrection members
    REJECTED("a0.uncalibrated-still-review.v13","a0.uncalibrated-still-review.v11");  // v11 and v12 have no members of v13
    REJECTED("a0.uncalibrated-still-review.v13","a0.uncalibrated-still-review.v12");
    REJECTED("\"productQualityAccepted\":false","\"productQualityAccepted\":true");
    REJECTED("\"geometryBasis\":\"fixed-composite-registration\"","\"geometryBasis\":\"fixed-composite-lens\"");
    REJECTED("\"fixedCompositeRegistration\":{","\"fixedCompositeRegistration\":{\"extra\":0,");
    REJECTED("\"output\":{","\"translation\":{\"x\":1,\"y\":0},\"output\":{");
    REJECTED("\"level\":\""+std::string(GeometryLevelCode(f.registration.level.level))+"\"",f.registration.level.level==GeometryLevel::g1?"\"level\":\"G2\"":"\"level\":\"G1\"");
    REJECTED("\"geometryHash\":\""+f.registration.geometry_hash+"\"}","\"geometryHash\":\""+std::string(64,'0')+"\"}");
    REJECTED("\"assessment\":{\"state\":\""+std::string(AssessmentStateText(f.assessment.state))+"\"",
        std::string("\"assessment\":{\"state\":\"")+(f.assessment.state==AssessmentState::within_criteria?"not-judged":"within-criteria")+"\"");
    REJECTED("\"method\":\"fixed-seam\",\"widthPixels\":8","\"method\":\"fixed-seam\",\"widthPixels\":10");   // the hash's mixing width is the blend's
    REJECTED("\"sourceDimensions\":{\"width\":7360","\"sourceDimensions\":{\"width\":7359");
    REJECTED("\"sequence\":1},","\"sequence\":0},");
    REJECTED("\"mixingWidthPx\":8","\"mixingWidthPx\":6");
#undef REJECTED
}

// The capture writes a v13 report (v10's surface rule of the G1 and G2 mappings, the photo correction, and the three numbers of v13), and the loader opens it.
// The lambda it wrote is the one of the profile's camera A and the condition's raster and seam column, bit for bit; the G1 or G2 plane is the estimated one
// turned about the seam line.
void ReadsWritten(const Outcome& o,const Settings& s){
    std::cout<<"the capture writes v13\n";
    const auto folder=root/"v11-written";fs::create_directories(folder);
    fs::copy_file(o.saved.jpeg,folder/"uncalibrated-review.jpg",fs::copy_options::overwrite_existing);
    const auto report=folder/"uncalibrated-review.json";
    const auto& f=*o.saved.fixed_composite_registration;
    const double lambda=content_registration::SeamLineLambda(content_registration::PoseModel(s.loaded.profile.parameters.camera_a).Centre({}),
        content_registration::SurfaceOriginMm(s.loaded.condition.raster,s.loaded.condition.seam.column));
    CHECK(o.text.find("\"a0.uncalibrated-still-review.v13\"")!=std::string::npos);
    // The writer's lambda bit for bit; the one read back by value (the record writes -0 as 0).
    const auto& written=o.result.fixed_composite_registration;
    CHECK(written && written->registration.seam_line_lambda && std::memcmp(&*written->registration.seam_line_lambda,&lambda,sizeof lambda)==0);
    CHECK(f.registration.seam_line_lambda && *f.registration.seam_line_lambda==lambda);
    // What the writer kept and what the loader read are the same v11 record.
    CHECK(written && FixedCompositeRegistrationJson(*written,RegistrationReportFormat::v13)==FixedCompositeRegistrationJson(f,RegistrationReportFormat::v13));
    const auto level=f.registration.level.level;
    if(level==GeometryLevel::g1 || level==GeometryLevel::g2){
        const auto estimated=f.registration.surface.state==SurfaceState::estimated?f.registration.surface.plane:SurfacePlane{};
        const auto applied=content_registration::SurfaceAppliedAcrossWidthOfLambda(estimated,lambda);
        CHECK(f.registration.level.mapping.surface.h0_mm==applied.h0_mm && f.registration.level.mapping.surface.slope_x==0 && f.registration.level.mapping.surface.slope_y==applied.slope_y);
    }
    const auto replaced=[&](std::string text,const std::string& from,const std::string& to){
        const auto at=text.find(from);
        Check(at!=std::string::npos && text.find(from,at+1)==std::string::npos,("one occurrence: "+from.substr(0,40)).c_str(),__LINE__);
        if(at!=std::string::npos)text.replace(at,from.size(),to);
        return text;
    };
    // The same file without its surface rule, or named v9 or v10, is refused.
    const auto rule=",\"surfaceRule\":{\"rule\":\"level-through-seam-line\",\"lambda\":"+FormatRecordNumber(lambda)+"}";
    const auto loads=[&](const std::string& t){WriteText(report,t);try{(void)LoadSavedStillReview(report);}catch(const std::exception&){return false;}return true;};
    CHECK(loads(o.text));
    CHECK(!loads(replaced(o.text,rule,"")));
    CHECK(!loads(replaced(o.text,"\"a0.uncalibrated-still-review.v13\"","\"a0.uncalibrated-still-review.v9\"")));
    CHECK(!loads(replaced(o.text,"\"a0.uncalibrated-still-review.v13\"","\"a0.uncalibrated-still-review.v10\"")));
}

// Reports written before v13 still load as a whole file (#456): the same record as an older writer wrote it (the three members of v13 out, the schema
// named v12 or v11) is read by LoadSavedStillReview, and the record is the capture's without the three numbers (empty, 0, empty). The v13 text of the
// same record keeps them.
void ReadsOlderReports(const Outcome& o){
    std::cout<<"reports v11 and v12 as whole files\n";
    CHECK(o.saved.fixed_composite_registration.has_value());
    if(!o.saved.fixed_composite_registration)return;
    const auto& f=*o.saved.fixed_composite_registration;
    for(const char* version:{"v12","v11"}){
        if(std::string(version)=="v11" && o.text.find("seam-unused-rows-beyond")!=std::string::npos){std::cout<<"  no v11 text of this record (it has the warning v12 added)\n";continue;}
        const auto folder=root/(std::string("older-")+version);fs::create_directories(folder);
        fs::copy_file(o.saved.jpeg,folder/"uncalibrated-review.jpg",fs::copy_options::overwrite_existing);
        const auto report=folder/"uncalibrated-review.json";
        WriteText(report,AsOlderReport(o.text,version));
        bool loaded=false;SavedStillReview older;
        try{older=LoadSavedStillReview(report);loaded=true;}catch(const std::exception& error){std::cerr<<"  the "<<version<<" file is refused: "<<error.what()<<'\n';}
        CHECK(loaded);
        if(!loaded || !older.fixed_composite_registration)continue;
        const auto& g=*older.fixed_composite_registration;
        CHECK(!g.registration.band_measure_half_width_px && g.registration.registration.diagnostics.anchor_blocks==0 && !g.registration.gate.placement_by_estimate);
        // The rest of the record is the capture's: the older writer's text of the one is the older writer's text of the other.
        const auto format=std::string(version)=="v12"?RegistrationReportFormat::v12:RegistrationReportFormat::v11;
        CHECK(FixedCompositeRegistrationJson(g,format)==FixedCompositeRegistrationJson(f,format));
        CHECK(RegistrationWarningsJson(g.warnings)==RegistrationWarningsJson(f.warnings) && RegistrationAssessmentJson(g.assessment)==RegistrationAssessmentJson(f.assessment));
        CHECK(older.jpeg_sha256==o.saved.jpeg_sha256);
    }
}

// The capture's v11 members (#437): a capture that was not given a position records the outcome not-given, the gate on its composite as its
// first gate, no fallback and the seam gate's line as the warning tolerance. The same file in the v10 form (the members taken out, the schema
// named v10) is still read; the members that do not fit the record are refused.
void ReadsV11(const Outcome& o){
    std::cout<<"the capture's v11 members\n";
    const auto folder=root/"v11";fs::create_directories(folder);
    fs::copy_file(o.saved.jpeg,folder/"uncalibrated-review.jpg",fs::copy_options::overwrite_existing);
    const auto report=folder/"uncalibrated-review.json";
    const auto loads=[&](const std::string& t){WriteText(report,t);try{(void)LoadSavedStillReview(report);}catch(const std::exception&){return false;}return true;};
    const auto replaced=[&](std::string text,const std::string& from,const std::string& to){
        const auto at=text.find(from);
        Check(at!=std::string::npos && text.find(from,at+1)==std::string::npos,("one occurrence: "+from.substr(0,40)).c_str(),__LINE__);
        if(at!=std::string::npos)text.replace(at,from.size(),to);
        return text;
    };
    CHECK(o.saved.fixed_composite_registration.has_value());
    if(!o.saved.fixed_composite_registration)return;
    const auto& f=*o.saved.fixed_composite_registration;
    CHECK(!f.registration.confirmed_position && !f.registration.confirmed_check && !f.registration.composite_fallback && !f.registration.refused_position);
    CHECK(f.registration.photo_correction && f.registration.photo_correction->outcome=="not-given" && !f.registration.photo_correction->remade_gate &&
        !f.registration.photo_correction->corrected_mapping);
    if(f.registration.photo_correction){
        const auto& given=f.registration.photo_correction->given_gate;
        CHECK(given.state==f.registration.gate.state && given.cause==f.registration.gate.cause && given.maximum_px==f.registration.gate.after.maximum_px);
    }
    CHECK(f.registration.warning_tolerance && f.registration.warning_tolerance->px==f.limits.seam_limit_px &&
        f.registration.warning_tolerance->source==kWarningToleranceSeamLine);
    CHECK(loads(o.text));
    // The v10 form of the same record: the four members out, the schema v10.
    {
        auto older=f;
        older.registration.photo_correction.reset();older.registration.composite_fallback.reset();older.registration.warning_tolerance.reset();
        older.registration.refused_position.reset();
        const auto v10=replaced(replaced(o.text,FixedCompositeRegistrationJson(f,RegistrationReportFormat::v13),FixedCompositeRegistrationJson(older,RegistrationReportFormat::v10)),
            "\"a0.uncalibrated-still-review.v13\"","\"a0.uncalibrated-still-review.v10\"");
        CHECK(loads(v10));
        CHECK(!loads(replaced(v10,"\"a0.uncalibrated-still-review.v10\"","\"a0.uncalibrated-still-review.v13\"")));
    }
    // A member that does not fit the record, or a code that is not one.
    CHECK(!loads(replaced(o.text,"\"outcome\":\"not-given\"","\"outcome\":\"corrected\"")));
    CHECK(!loads(replaced(o.text,"\"compositeFallback\":null","\"compositeFallback\":\"mystery\"")));
    CHECK(!loads(replaced(o.text,"\"source\":\"seam-line\"","\"source\":\"mystery\"")));
}

void Refusals(const Outcome& o,const Settings& s,const Frames& frames){
    std::cout<<"tools that place B by a similarity refuse v8\n";
    REJECT(MakeFixedCompositeCondition(o.saved,kCreated,1.0));
    REJECT(SavedStillReviewRenderParameters(o.saved));
    REJECT(CompareStillReviewBlends(o.saved,root/"compare",64,64));
    // The registered composite is exclusive.
    auto both=RequestFor(frames,"both",s,4);both.blend=BlendMethod::seam_cut;REJECT(WriteUncalibratedStillReview(both));
    auto no_hash=RequestFor(frames,"no-hash",s,4);no_hash.fixed_composite_registration->condition_sha256="x";REJECT(WriteUncalibratedStillReview(no_hash));
    // A thread count past the limit is refused with its own reason (not as a missing condition), before anything is made.
    {
        auto many=RequestFor(frames,"many-threads",s,kSeamBlendMaxThreads+1);
        std::string reason;
        try{(void)WriteUncalibratedStillReview(many);}catch(const std::invalid_argument& e){reason=e.what();}
        CHECK(reason=="registered fixed composite review: thread count must be 0 (one per hardware thread) or 1..256" && !fs::exists(frames.root/"many-threads"));
    }
    // Another orientation: no composite, only the originals.
    auto turned=RequestFor(frames,"turned-capture",s,4);turned.geometry.orientation=MountOrientation::rotated_180;
    bool skipped=false;try{(void)WriteUncalibratedStillReview(turned);}catch(const FixedCompositeUnavailable& e){skipped=e.Skip()==FixedCompositeSkip::orientation_differs;}
    CHECK(skipped && !fs::exists(frames.root/"turned-capture"));
}

// v8 at p = p_b = 0, pi = 0, q = 0 (the estimate is not trusted on frames without content, so G4) against v7 at scale 1 (no
// estimate either) on the same frames: the same JPEG bytes.
void SameAsV7(const Settings& s){
    std::cout<<"v8 at G4 is v7 at scale 1\n";
    const auto frames=MakeFrames(root,"flat",Flat(128),Flat(128));
    const auto v8=Run(RequestFor(frames,"v8",s,4));
    std::cout<<"  v8: "<<Describe(v8)<<'\n';
    // The v7 condition of the same profile, raster and seam (the scale limit is a sample value).
    const auto v2folder=root/"settings-v2";fs::create_directories(v2folder);
    FixedCompositeV2Request request;
    request.profile_file=CopyFixedCompositeProfile(v2folder,s.profile,kHash);request.profile_bytes=s.profile;request.orientation=MountOrientation::normal;
    request.raster=s.loaded.condition.raster;request.scale_auto_correction_max_percent=1;request.seam_column=kSeam;request.seam_origin=FixedSeamOrigin::operator_set;
    const auto condition=MakeFixedCompositeConditionV2(request,kCreated,kHash,FixedCompositeCreationCheck([](const FixedCompositeConditionV2&,const FixedCompositeProfileBinding&){}));
    WriteFixedCompositeConditionV2(v2folder/kFixedCompositeConditionName,condition);
    const auto selection=SelectFixedComposite(v2folder/kFixedCompositeConditionName,kHash);
    CHECK(selection.IsV2());
    const auto& loaded=std::get<LoadedFixedCompositeConditionV2>(*selection.loaded);
    PreviewReviewGeometry geometry{460,307,229,3,11,MountOrientation::normal};
    StillReviewRequest q{frames.a,frames.b,frames.root/"v7",Sha(frames.a),Sha(frames.b),"synthetic-pair-registered",geometry,Clock::now()+std::chrono::seconds(900)};
    q.fixed_composite_lens=StillReviewRequest::FixedCompositeLens{&loaded.condition,&loaded.profile,loaded.file_sha256,ComparePolicyLimit(1,1.0,FixedPolicyCheck::policy_absent)};
    const auto v7=Run(q);
    CHECK(v7.saved.fixed_composite_lens && v7.saved.fixed_composite_lens->scale.applied_scale==1);
    const auto& f=*v8.saved.fixed_composite_registration;
    CHECK(f.registration.level.level==GeometryLevel::g4 && f.registration.level.mapping.pose.IsZero() && f.registration.level.mapping.IsPoseOnly());
    CHECK(v8.saved.jpeg_sha256==v7.saved.jpeg_sha256);
    CHECK(f.assessment.state!=AssessmentState::within_criteria);
}
// The confirmed position through the writer (#437, report v9): what is written, read back and drawn with.
// `textured` is the pair the estimate is trusted on (G1 without a position) and `plain` its capture without one: a position of this condition is the
// level (the condition's own: G4) and changes the JPEG; another condition's changes nothing, byte for byte.
// Flat frames follow: the estimate decides nothing there, so any position of this condition is the level, whatever its source.
void ConfirmedThroughTheWriter(const Settings& s,const Frames& textured,const Outcome& plain){
    std::cout<<"a confirmed position through the writer\n";
    const auto& base=s.loaded.condition.base_pose;
    CHECK(plain.text.find("\"a0.uncalibrated-still-review.v13\"")!=std::string::npos &&
        plain.text.find("\"confirmedPosition\":null,\"confirmedPositionCheck\":null,\"photoCorrection\":{\"outcome\":\"not-given\"")!=std::string::npos &&
        plain.text.find("\"refusedPosition\":null,\"geometryLevel\":{\"level\":\"G1\"")!=std::string::npos);
    CHECK(!plain.saved.fixed_composite_registration->registration.confirmed_position && !plain.saved.fixed_composite_registration->registration.confirmed_check);
    int counter=0;
    const auto run_with=[&](const Frames& frames,const ConfirmedPosition& p){
        const auto name="with-"+std::to_string(++counter);
        auto q=RequestFor(frames,name.c_str(),s,4);
        q.fixed_composite_registration->confirmed_position=p;
        return Run(q);
    };
    const auto position=[&](ConfirmedPositionSource source,const content_registration::PoseParameters& pose,const SurfacePlane& plane,const std::string& sha){
        ConfirmedPosition p;p.mapping=RegisteredMapping{pose,plane,std::nullopt};p.source=source;p.serial=4;p.condition_sha256=sha;
        if(source==ConfirmedPositionSource::manual){p.base_source=ConfirmedPositionSource::auto_start;p.manual_entered=HandCounts{-12,4,-1};}
        return p;
    };
    const auto registration=[](const Outcome& o)->const CaptureRegistration&{return o.saved.fixed_composite_registration->registration;};
    const content_registration::PoseParameters pose{0.1,0,0.05,0.5,0.25,0};
    const SurfacePlane plane{0.5,0.0,0};
    // The condition's own position is the position the live view drew: G4 whatever its source (the same JPEG, byte for byte, and not the estimate's), recorded
    // and measured. A position of another condition: recorded, not used; the JPEG is the capture without a position, byte for byte.
    {
        const auto own=run_with(textured,position(ConfirmedPositionSource::auto_start,base,{},s.loaded.file_sha256));
        const auto own_fixed=run_with(textured,position(ConfirmedPositionSource::fixed_condition,base,{},s.loaded.file_sha256));
        CHECK(registration(own).level.level==GeometryLevel::g4 && registration(own_fixed).level.level==GeometryLevel::g4 && own.saved.jpeg_sha256==own_fixed.saved.jpeg_sha256 &&
            own.saved.jpeg_sha256!=plain.saved.jpeg_sha256);
        CHECK(registration(own).confirmed_position && !registration(own).confirmed_check->used && registration(own).confirmed_check->seam_difference_px);
        const auto foreign=run_with(textured,position(ConfirmedPositionSource::manual,pose,plane,std::string(64,'e')));
        CHECK(foreign.saved.jpeg_sha256==plain.saved.jpeg_sha256 && registration(foreign).level.level==registration(plain).level.level && registration(foreign).confirmed_position && !registration(foreign).confirmed_check->used);
        CHECK(foreign.text.find("\"source\":\"manual\",\"baseSource\":\"auto-start\"")!=std::string::npos &&
            foreign.text.find("\"manualEntered\":{\"seamDxPx\":-12,\"seamDyPx\":4,\"rotationDeg\":-0.050000000000000003}")!=std::string::npos);
    }
    // A position of this condition set by hand: the level, the JPEG is its drawing and not the estimate's, the record has it as given, and the estimate's
    // difference to it is recorded. A tool that places B by a similarity refuses the report, as it refuses every registered one.
    {
        const auto given=position(ConfirmedPositionSource::manual,pose,plane,s.loaded.file_sha256);
        const auto o=run_with(textured,given);
        const auto& r=registration(o);
        std::cout<<"  hand position on the textured pair: level "<<GeometryLevelCode(r.level.level)<<", difference "<<(r.confirmed_check&&r.confirmed_check->seam_difference_px?std::to_string(*r.confirmed_check->seam_difference_px):std::string("none"))<<'\n';
        CHECK(registration(plain).level.level==GeometryLevel::g1 && r.level.level==GeometryLevel::confirmed && r.level.reasons.empty() && r.confirmed_check && r.confirmed_check->used);
        CHECK(r.confirmed_check && r.confirmed_check->seam_difference_px && *r.confirmed_check->seam_difference_px>0);
        CHECK(r.confirmed_position && r.confirmed_position->mapping.pose.rx_deg==pose.rx_deg && r.confirmed_position->mapping.pose.tx_mm==pose.tx_mm && r.confirmed_position->mapping.surface.h0_mm==0.5 &&
            r.confirmed_position->source==ConfirmedPositionSource::manual && r.confirmed_position->serial==4 && r.confirmed_position->manual_entered==given.manual_entered);
        CHECK(r.level.mapping.pose.ty_mm==pose.ty_mm && r.level.mapping.surface.h0_mm==plane.h0_mm && r.level.mapping.surface.slope_x==plane.slope_x &&
            r.level.mapping.surface.slope_y==plane.slope_y && !r.level.mapping.parallax);
        CHECK(o.saved.jpeg_sha256!=plain.saved.jpeg_sha256);
        // The estimate on the originals is the one without a position, bit for bit (the position is not an input of it).
        CHECK(std::memcmp(&r.registration.pose,&registration(plain).registration.pose,sizeof r.registration.pose)==0 && r.registration.covariance==registration(plain).registration.covariance &&
            r.registration.state==registration(plain).registration.state);
        bool notice=false;
        for(const auto& w:o.saved.fixed_composite_registration->warnings)notice=notice || w.code==WarningCode::position_by_hand;
        CHECK(notice);
        REJECT(MakeFixedCompositeCondition(o.saved,kCreated,1.0));
        REJECT(SavedStillReviewRenderParameters(o.saved));
    }
    // Flat frames: no estimate, so any source of a position of this condition is the level (and the drawing is the same grey either way).
    {
        const auto frames=MakeFrames(root,"flat-confirmed",Flat(128),Flat(128));
        const auto flat=Run(RequestFor(frames,"plain",s,4));
        CHECK(registration(flat).level.level==GeometryLevel::g4 && flat.text.find("\"confirmedPosition\":null,\"confirmedPositionCheck\":null,\"photoCorrection\":{\"outcome\":\"not-given\"")!=std::string::npos &&
            flat.text.find("\"refusedPosition\":null,\"geometryLevel\":{\"level\":\"G4\"")!=std::string::npos);
        for(const auto source:{ConfirmedPositionSource::after_capture,ConfirmedPositionSource::manual}){
            const auto given=position(source,pose,plane,s.loaded.file_sha256);
            const auto o=run_with(frames,given);
            const auto& r=registration(o);
            CHECK(r.level.level==GeometryLevel::confirmed && r.confirmed_check && r.confirmed_check->used && !r.confirmed_check->seam_difference_px && r.confirmed_position->source==source);
            bool notice=false;
            for(const auto& w:o.saved.fixed_composite_registration->warnings)notice=notice || w.code==(source==ConfirmedPositionSource::manual?WarningCode::position_by_hand:WarningCode::position_from_live);
            CHECK(notice);
        }
        // A position the report cannot carry: refused with nothing created.
        auto bad=position(ConfirmedPositionSource::auto_start,pose,plane,s.loaded.file_sha256);bad.mapping.pose.rz_deg=std::numeric_limits<double>::quiet_NaN();
        auto q=RequestFor(frames,"bad-position",s,4);q.fixed_composite_registration->confirmed_position=bad;
        REJECT(WriteUncalibratedStillReview(q));
        CHECK(!fs::exists(frames.root/"bad-position"));
    }
}

// The photo correction through the writer (WriteUncalibratedStillReview): the lower limit of the condition reaches the decision, a caller that does
// not take the corrected position gets the position it gave, and a remake that throws leaves the first composite as the only JPEG.
//  (1) a condition without the lower limit and a position given: kept-not-enabled, whatever the caller says;
//  (2) a condition with the limit and a caller that does not say it takes the corrected position: kept-not-enabled, the JPEG of (1) byte for byte, no limit
//      in the record;
//  (3) the limit and a caller that says it does: the decision runs with the limit (the position is moved past it, so it is corrected);
//  (4) the same capture with a remake that throws, an ordinary failure and memory that runs out alike: one JPEG and one report, row 10, the JPEG of (1)
//      byte for byte;
//  (5) the corrected capture of (3) leaves one JPEG and one report, and the next capture given its corrected mapping is not corrected again and
//      writes the same JPEG.
void PhotoCorrectionThroughTheWriter(const Settings& s,const Frames& textured){
    std::cout<<"the photo correction through the writer\n";
    constexpr double kLowerLimit=0.05;   // a made-up number of this test
    auto limited=s;
    limited.loaded.condition.registration.photo_correction=FixedCompositeConditionV3::Registration::PhotoCorrection{kLowerLimit};
    ConfirmedPosition given;
    given.mapping=RegisteredMapping{content_registration::PoseParameters{0.1,0,0.05,0.5,0.25,0},SurfacePlane{0.5,0.0,0},std::nullopt};
    given.source=ConfirmedPositionSource::after_capture;given.serial=4;given.condition_sha256=s.loaded.file_sha256;
    int counter=0;
    const auto run_with=[&](const Settings& condition,bool caller_takes_it){
        const auto name="photo-correction-"+std::to_string(++counter);
        auto q=RequestFor(textured,name.c_str(),condition,4);
        q.fixed_composite_registration->confirmed_position=given;
        q.fixed_composite_registration->live_takes_photo_correction=caller_takes_it;
        return std::make_pair(Run(q),textured.root/name);
    };
    const auto decided=[](const Outcome& o)->const PhotoCorrectionRecord&{return *o.saved.fixed_composite_registration->registration.photo_correction;};
    const auto level=[](const Outcome& o){return o.saved.fixed_composite_registration->registration.level.level;};
    const auto count=[](const fs::path& folder,const fs::path& extension){
        std::size_t n=0;
        for(const auto& entry:fs::directory_iterator(folder))if(entry.is_regular_file() && entry.path().extension()==extension)++n;
        return n;
    };
    const auto without_limit=run_with(s,true);
    const auto not_declared=run_with(limited,false);
    CHECK(decided(without_limit.first).outcome=="kept-not-enabled" && !decided(without_limit.first).minimum_difference_px && level(without_limit.first)==GeometryLevel::confirmed);
    CHECK(decided(not_declared.first).outcome=="kept-not-enabled" && !decided(not_declared.first).minimum_difference_px && level(not_declared.first)==GeometryLevel::confirmed);
    CHECK(not_declared.first.saved.jpeg_sha256==without_limit.first.saved.jpeg_sha256);
    const auto taken=run_with(limited,true);
    std::cout<<"  caller that takes it: "<<decided(taken.first).outcome<<'\n';
    CHECK(decided(taken.first).minimum_difference_px==std::optional<double>(kLowerLimit));
    CHECK(decided(taken.first).seam_difference_px && *decided(taken.first).seam_difference_px>kLowerLimit);
    CHECK(decided(taken.first).outcome=="corrected" && level(taken.first)==GeometryLevel::photo_corrected && taken.first.saved.jpeg_sha256!=without_limit.first.saved.jpeg_sha256);
    // (5) The corrected capture leaves one JPEG and one report. The next capture is given the corrected mapping (what a live view that takes it gives):
    // the estimate finds the same mapping, the difference is exactly 0, nothing is remade, and its JPEG is the corrected capture's, byte for byte
    // (the JPEG of a correction is drawn with the mapping its record says).
    CHECK(count(taken.second,taken.first.result.jpeg.extension())==1 && count(taken.second,taken.first.result.report.extension())==1);
    CHECK(decided(taken.first).corrected_mapping.has_value());
    if(decided(taken.first).corrected_mapping){
        auto next=given;next.mapping=*decided(taken.first).corrected_mapping;
        auto q=RequestFor(textured,"photo-correction-next",limited,4);
        q.fixed_composite_registration->confirmed_position=next;q.fixed_composite_registration->live_takes_photo_correction=true;
        const auto again=Run(q);
        std::cout<<"  the next capture, given the corrected mapping: "<<decided(again).outcome<<'\n';
        CHECK(decided(again).outcome=="kept-difference-within-band" && decided(again).seam_difference_px==std::optional<double>(0.0) && !decided(again).remade_gate);
        CHECK(level(again)==GeometryLevel::confirmed && again.saved.jpeg_sha256==taken.first.saved.jpeg_sha256);
    }
    struct Failure {const char* what;RemakeFailureForTest kind;};
    for(const auto& f:{Failure{"an ordinary failure",RemakeFailureForTest::runtime_error},Failure{"memory that runs out",RemakeFailureForTest::out_of_memory}}){
        std::cout<<"  remake with "<<f.what<<'\n';
        SetRemakeFailureForTest(f.kind);
        std::optional<std::pair<Outcome,fs::path>> failed;
        try{failed=run_with(limited,true);}catch(...){SetRemakeFailureForTest(RemakeFailureForTest::none);throw;}
        SetRemakeFailureForTest(RemakeFailureForTest::none);
        const auto& o=failed->first;
        CHECK(decided(o).outcome=="kept-remade-unmeasured" && decided(o).remade_gate && !decided(o).remade_gate->maximum_px && !decided(o).corrected_mapping);
        CHECK(level(o)==GeometryLevel::confirmed && o.text.find("\"outcome\":\"kept-remade-unmeasured\"")!=std::string::npos);
        CHECK(o.saved.jpeg_sha256==without_limit.first.saved.jpeg_sha256);
        CHECK(!o.result.jpeg.extension().empty() && count(failed->second,o.result.jpeg.extension())==1 && count(failed->second,o.result.report.extension())==1);
    }
    SetRemakeFailureForTest(RemakeFailureForTest::none);
}

// The capture's entrance (report v10): a confirmed position with a slope across the width, from any source, is refused as an input error
// (std::invalid_argument, "confirmed position: ...") before anything is created; the report v10 cannot carry one.
void EntranceRefusesSlopedPosition(const Settings& s){
    std::cout<<"the entrance refuses a position with a slope across the width\n";
    const auto frames=MakeFrames(root,"flat-sloped",Flat(128),Flat(128));
    const content_registration::PoseParameters pose{0.1,0,0.05,0.5,0.25,0};
    int counter=0;
    for(const auto source:{ConfirmedPositionSource::after_capture,ConfirmedPositionSource::auto_button,ConfirmedPositionSource::manual}){
        ConfirmedPosition sloped;sloped.mapping=RegisteredMapping{pose,SurfacePlane{0.5,0.002,0},std::nullopt};sloped.source=source;sloped.serial=4;
        sloped.condition_sha256=s.loaded.file_sha256;
        if(source==ConfirmedPositionSource::manual){sloped.base_source=ConfirmedPositionSource::auto_start;sloped.manual_entered=HandCounts{-12,4,-1};}
        CHECK(*ConfirmedPositionV10Fault(sloped)!=0);
        const auto name="sloped-position-"+std::to_string(++counter);
        auto q=RequestFor(frames,name.c_str(),s,4);q.fixed_composite_registration->confirmed_position=sloped;
        std::string reason;
        try{(void)WriteUncalibratedStillReview(q);}catch(const std::invalid_argument& e){reason=e.what();}catch(const std::exception& e){reason=std::string("another exception: ")+e.what();}
        CHECK(reason.rfind("confirmed position: ",0)==0);
        if(reason.rfind("confirmed position: ",0)!=0)std::cerr<<"  "<<reason<<'\n';
        CHECK(!fs::exists(frames.root/name));
    }
}

// #445: a remake from the saved photos (the hand adjustment of the result screen) copies the estimate of the pair's first composite (stages 1 to 3)
// and runs stages 4 and 5 only.
//  T1: the same pair and the same position give the remake and a full capture the same JPEG, byte for byte, and the same record, and the remake runs
//      no estimate; for a caller that does not take the photo correction and for one that does (a hand position, and a position it corrects).
//  T2: the first composite's own position gives the first composite again.
//  T9: the remake's report is read by the strict reader; a first composite of another condition, profile, seam, raster, originals or pair is refused
//      (std::invalid_argument) before anything is created.
std::string RecordJson(const Outcome& o){return FixedCompositeRegistrationJson(*o.saved.fixed_composite_registration,RegistrationReportFormat::v13);}
bool ReadStrictly(const Outcome& o){try{(void)ReadFixedCompositeRegistrationReport(o.text,kHash);}catch(const std::exception&){return false;}return true;}
bool RefusedBeforeOutput(const StillReviewRequest& q){
    bool refused=false;
    try{(void)WriteUncalibratedStillReview(q);}
    catch(const std::invalid_argument&){refused=true;}
    catch(const std::exception& e){std::cerr<<"  another exception: "<<e.what()<<'\n';}
    return refused && !fs::exists(q.output_directory);
}
void RemakeFromSavedPhotos(const Settings& s,const Frames& textured){
    std::cout<<"a remake from the saved photos\n";
    constexpr double kLowerLimit=0.05;   // a made-up number of this test
    auto limited=s;
    limited.loaded.condition.registration.photo_correction=FixedCompositeConditionV3::Registration::PhotoCorrection{kLowerLimit};
    // The position the live view gave the first capture (the condition's own), a hand position, and a moved position the photo correction corrects.
    ConfirmedPosition first;
    first.mapping=RegisteredMapping{s.loaded.condition.base_pose,SurfacePlane{},std::nullopt};
    first.source=ConfirmedPositionSource::after_capture;first.serial=3;first.condition_sha256=s.loaded.file_sha256;
    const auto hand=HandPosition(s);
    ConfirmedPosition moved;
    moved.mapping=RegisteredMapping{content_registration::PoseParameters{0.1,0,0.05,0.5,0.25,0},SurfacePlane{0.5,0.0,0},std::nullopt};
    moved.source=ConfirmedPositionSource::after_capture;moved.serial=4;moved.condition_sha256=s.loaded.file_sha256;
    int counter=0;
    const auto request=[&](const Settings& condition,bool caller_takes_it,const ConfirmedPosition& p,const char* kind){
        const auto name="remake-"+std::string(kind)+"-"+std::to_string(++counter);
        auto q=RequestFor(textured,name.c_str(),condition,4);
        q.fixed_composite_registration->confirmed_position=p;
        q.fixed_composite_registration->live_takes_photo_correction=caller_takes_it;
        return q;
    };
    const auto prior_of=[](const Outcome& o){return PriorCaptureStages{o.result.report,o.saved.report_sha256};};
    const auto registration=[](const Outcome& o)->const CaptureRegistration&{return o.saved.fixed_composite_registration->registration;};
    std::optional<Outcome> plain_first;
    for(const bool takes:{false,true}){
        const auto& condition=takes?limited:s;
        const auto first_capture=Run(request(condition,takes,first,"first"));
        std::cout<<"  first capture"<<(takes?" (a caller that takes the photo correction)":"")<<": "<<Describe(first_capture)<<'\n';
        const auto prior=prior_of(first_capture);
        if(!takes)plain_first=first_capture;
        // T2: the first composite's position again.
        {
            auto q=request(condition,takes,first,"again");q.prior_stages=prior;
            const auto runs=CaptureEstimateRunsForTest();
            const auto again=Run(q);
            CHECK(CaptureEstimateRunsForTest()==runs);
            CHECK(again.saved.jpeg_sha256==first_capture.saved.jpeg_sha256 && RecordJson(again)==RecordJson(first_capture));
            CHECK(ReadStrictly(again));
        }
        // T1: the remake against a full capture with the same position.
        std::vector<const ConfirmedPosition*> positions{&hand};
        if(takes)positions.push_back(&moved);
        for(const auto* p:positions){
            const auto before_full=CaptureEstimateRunsForTest();
            const auto full=Run(request(condition,takes,*p,"full"));
            CHECK(CaptureEstimateRunsForTest()==before_full+1);
            auto q=request(condition,takes,*p,"fast");q.prior_stages=prior;
            const auto before_fast=CaptureEstimateRunsForTest();
            const auto fast=Run(q);
            CHECK(CaptureEstimateRunsForTest()==before_fast);
            std::cout<<"  full capture: "<<Describe(full)<<"\n  remake: "<<Describe(fast)<<'\n';
            CHECK(fast.saved.jpeg_sha256==full.saved.jpeg_sha256);
            CHECK(RecordJson(fast)==RecordJson(full));
            CHECK(RegistrationWarningsJson(fast.saved.fixed_composite_registration->warnings)==RegistrationWarningsJson(full.saved.fixed_composite_registration->warnings) &&
                RegistrationAssessmentJson(fast.saved.fixed_composite_registration->assessment)==RegistrationAssessmentJson(full.saved.fixed_composite_registration->assessment));
            CHECK(ReadStrictly(fast));
            if(p==&hand)CHECK(registration(fast).level.level==GeometryLevel::confirmed && fast.saved.jpeg_sha256!=first_capture.saved.jpeg_sha256);
            if(p==&moved)CHECK(registration(fast).photo_correction && registration(fast).photo_correction->outcome=="corrected" &&
                registration(fast).level.level==GeometryLevel::photo_corrected);
        }
    }
    // T9: a first composite that does not match is refused before anything is created.
    std::cout<<"  a first composite of another condition, profile, seam, raster, originals or pair is refused\n";
    CHECK(plain_first.has_value());
    if(!plain_first)return;
    // The first composite's report as an older writer wrote it (v12, v11) is still the parent of a remake (#456): the three numbers of v13 are not in
    // it, so the remake's record has the band's half width empty and the anchors count 0 (what the parent cannot say), and everything else, the JPEG
    // included, is what the remake from the v13 report gives, byte for byte. No estimate is run.
    {
        const auto from_v13=[&]{auto q=request(s,false,hand,"from-v13");q.prior_stages=prior_of(*plain_first);return Run(q);}();
        CHECK(registration(from_v13).band_measure_half_width_px==registration(*plain_first).band_measure_half_width_px &&
            registration(from_v13).registration.diagnostics.anchor_blocks==registration(*plain_first).registration.diagnostics.anchor_blocks);   // copied from its parent
        for(const char* version:{"v12","v11"}){
            if(std::string(version)=="v11" && plain_first->text.find("seam-unused-rows-beyond")!=std::string::npos)continue;   // no v11 text of such a record
            const auto folder=root/(std::string("remake-parent-")+version);fs::create_directories(folder);
            fs::copy_file(plain_first->saved.jpeg,folder/"uncalibrated-review.jpg",fs::copy_options::overwrite_existing);
            const auto report=folder/"uncalibrated-review.json";
            WriteText(report,AsOlderReport(plain_first->text,version));
            const auto parent=LoadSavedStillReview(report);
            auto q=request(s,false,hand,"from-older");q.prior_stages=PriorCaptureStages{report,parent.report_sha256};
            const auto runs=CaptureEstimateRunsForTest();
            const auto remade=Run(q);
            CHECK(CaptureEstimateRunsForTest()==runs);
            CHECK(ReadStrictly(remade));
            CHECK(remade.saved.jpeg_sha256==from_v13.saved.jpeg_sha256);
            CHECK(FixedCompositeRegistrationJson(*remade.saved.fixed_composite_registration,RegistrationReportFormat::v12)==
                FixedCompositeRegistrationJson(*from_v13.saved.fixed_composite_registration,RegistrationReportFormat::v12));
            CHECK(!registration(remade).band_measure_half_width_px && registration(remade).registration.diagnostics.anchor_blocks==0);
            CHECK(registration(remade).gate.placement_by_estimate.has_value()==registration(from_v13).gate.placement_by_estimate.has_value());
        }
    }
    const auto prior=prior_of(*plain_first);
    const auto remake=[&](const Settings& condition,const ConfirmedPosition& p){auto q=request(condition,false,p,"refused");q.prior_stages=prior;return q;};
    {   // Another condition file (the request and its position name it).
        auto q=remake(s,hand);
        const std::string other(64,'d');
        q.fixed_composite_registration->condition_sha256=other;q.fixed_composite_registration->confirmed_position->condition_sha256=other;
        CHECK(RefusedBeforeOutput(q));
    }
    {   // Another profile: its file and the condition's reference to it changed together in memory, the condition file claimed the same.
        auto other=s;
        other.loaded.profile.profile_file_sha256=std::string(64,'a');other.loaded.condition.source.profile_file_sha256=std::string(64,'a');
        CHECK(RefusedBeforeOutput(remake(other,hand)));
    }
    {   // Another seam column.
        auto other=s;other.loaded.condition.seam.column=kSeam+8;
        CHECK(RefusedBeforeOutput(remake(other,hand)));
    }
    {   // Another raster: the condition's and the profile's, changed together.
        auto other=s;
        const auto raster=Raster(560000,10000,740000,480000,254);
        other.loaded.condition.raster=raster;other.loaded.profile.parameters.raster=raster;
        CHECK(RefusedBeforeOutput(remake(other,hand)));
    }
    {   // Other originals under the same pair id.
        const auto other_frames=MakeFrames(root,"remake-other-originals",Flat(128),Flat(128));
        auto q=RequestFor(other_frames,"refused",s,4);q.fixed_composite_registration->confirmed_position=hand;q.prior_stages=prior;
        CHECK(RefusedBeforeOutput(q));
    }
    {auto q=remake(s,hand);q.pair_id="another-pair";CHECK(RefusedBeforeOutput(q));}
    // The first composite's report is not the bytes named; no position; a position of another condition; no registered composite.
    {auto q=remake(s,hand);q.prior_stages->report_sha256=std::string(64,'0');CHECK(RefusedBeforeOutput(q));}
    {auto q=remake(s,hand);q.fixed_composite_registration->confirmed_position.reset();CHECK(RefusedBeforeOutput(q));}
    {auto q=remake(s,hand);q.fixed_composite_registration->confirmed_position->condition_sha256=std::string(64,'e');CHECK(RefusedBeforeOutput(q));}
    {auto q=remake(s,hand);q.fixed_composite_registration.reset();CHECK(RefusedBeforeOutput(q));}
}

// The result screen's preview of a remake (LoadRemakePreviewSource, DrawRemakePreview): three rectangles of the remake's raster at the seam,
// drawn from the saved photos without writing anything.
//  T-P1: a position set by hand (a hand sum that is not 0) gives, in each rectangle, the bytes of the same rectangle of the raster the remake
//        encodes as its JPEG (taken by the writer's raster hook), with 1 thread and with 4; for a caller that does not take the photo correction
//        and for one that does. The times of each step are printed and not judged (the frames are full size).
//  T-P3: a hand position the level cannot use (stage 4 falls to G4): the preview and the remake give the same level, the same mapping and
//        the same pixels.
//  T-P4: loading and drawing create, change or remove no file or folder (the frames' folder, which holds the first composite too, read
//        before and after).
//  T-P5: one byte changed in an original or in the first composite's report makes the load fail with photos_changed; a request the writer
//        would refuse, a drawing request that is not the source's, a rectangle outside the raster and a thread count of 0 fail with internal.
//  A position not set by hand (the hand sum 0 goes back to the first composite's own position) for a caller that takes the photo correction:
//        the preview says that the remake may differ, and it never draws at the level photo-corrected. It is not held to the remake's pixels.
std::optional<render::BgrImage> g_remake_raster;
void KeepRemakeRaster(const render::BgrImage& image){g_remake_raster=image;}
render::BgrImage CropOf(const render::BgrImage& from,const RasterRect& r){
    render::BgrImage out{r.width,r.height,std::vector<std::uint8_t>(static_cast<size_t>(r.width)*r.height*3)};
    for(unsigned y=0;y<r.height;++y)std::copy_n(from.bgr.data()+(static_cast<size_t>(r.top+y)*from.width+r.left)*3,static_cast<size_t>(r.width)*3,out.bgr.data()+static_cast<size_t>(y)*r.width*3);
    return out;
}
// Every file and folder below `folder`: its path, its size and its time, and the SHA-256 of a file.
using FolderState=std::vector<std::tuple<std::string,std::uintmax_t,fs::file_time_type,std::string>>;
FolderState StateOf(const fs::path& folder){
    FolderState out;
    for(const auto& e:fs::recursive_directory_iterator(folder)){
        const bool file=e.is_regular_file();
        out.emplace_back(e.path().generic_string(),file?e.file_size():0,e.last_write_time(),file?Sha(e.path()):std::string());
    }
    std::sort(out.begin(),out.end());
    return out;
}
// The failure of a load or a drawing: "none", the RemakePreviewFailure's name, or "other" for an exception that is not RemakePreviewUnavailable.
std::string FailureName(RemakePreviewFailure f){
    switch(f){
    case RemakePreviewFailure::photos_changed:return "photos_changed";
    case RemakePreviewFailure::memory:return "memory";
    case RemakePreviewFailure::internal:return "internal";
    }
    return "?";
}
template<class Call> std::string PreviewFailureOf(Call call){
    try{call();}
    catch(const RemakePreviewUnavailable& e){return FailureName(e.Failure());}
    catch(const std::exception& e){std::cerr<<"  another exception: "<<e.what()<<'\n';return "other";}
    return "none";
}
bool SameBits(double x,double y){return std::memcmp(&x,&y,sizeof x)==0;}
bool SameMapping(const RegisteredMapping& x,const RegisteredMapping& y){
    const auto& p=x.pose;const auto& q=y.pose;
    return SameBits(p.rx_deg,q.rx_deg) && SameBits(p.ry_deg,q.ry_deg) && SameBits(p.rz_deg,q.rz_deg) && SameBits(p.tx_mm,q.tx_mm) && SameBits(p.ty_mm,q.ty_mm) &&
        SameBits(p.tz_percent,q.tz_percent) && SameBits(x.surface.h0_mm,y.surface.h0_mm) && SameBits(x.surface.slope_x,y.surface.slope_x) &&
        SameBits(x.surface.slope_y,y.surface.slope_y) && x.parallax.has_value()==y.parallax.has_value();
}
void RemakePreview(const Settings& s,const Frames& textured){
    std::cout<<"the result screen's preview of a remake\n";
    constexpr double kLowerLimit=0.05;   // a made-up number of this test
    auto limited=s;
    limited.loaded.condition.registration.photo_correction=FixedCompositeConditionV3::Registration::PhotoCorrection{kLowerLimit};
    ConfirmedPosition first;
    first.mapping=RegisteredMapping{s.loaded.condition.base_pose,SurfacePlane{},std::nullopt};
    first.source=ConfirmedPositionSource::after_capture;first.serial=3;first.condition_sha256=s.loaded.file_sha256;
    const auto hand=HandPosition(s);
    const auto unused=UnusedHandPosition(s);
    ConfirmedPosition moved;
    moved.mapping=RegisteredMapping{content_registration::PoseParameters{0.1,0,0.05,0.5,0.25,0},SurfacePlane{0.5,0.0,0},std::nullopt};
    moved.source=ConfirmedPositionSource::after_capture;moved.serial=4;moved.condition_sha256=s.loaded.file_sha256;
    int counter=0;
    const auto request=[&](const Settings& condition,bool caller_takes_it,const ConfirmedPosition& p,const char* kind){
        const auto name="preview-"+std::string(kind)+"-"+std::to_string(++counter);
        auto q=RequestFor(textured,name.c_str(),condition,4);
        q.fixed_composite_registration->confirmed_position=p;
        q.fixed_composite_registration->live_takes_photo_correction=caller_takes_it;
        return q;
    };
    const auto registration=[](const Outcome& o)->const CaptureRegistration&{return o.saved.fixed_composite_registration->registration;};
    // The remake of `q` with the raster it encodes.
    const auto remake_with_raster=[&](const StillReviewRequest& q){
        g_remake_raster.reset();
        a0::m2::detail::SetBeforeReviewJpegRasterTestHook(&KeepRemakeRaster);
        std::optional<Outcome> o;
        try{o=Run(q);}catch(...){a0::m2::detail::SetBeforeReviewJpegRasterTestHook(nullptr);throw;}
        a0::m2::detail::SetBeforeReviewJpegRasterTestHook(nullptr);
        return *o;
    };
    // The top, the middle and the bottom of the seam, as the result screen shows them.
    const auto rects_of=[](const RemakePreviewSourceShape& shape){
        const std::uint32_t side=256,left=shape.seam_column>side/2?shape.seam_column-side/2:0;
        return std::vector<RasterRect>{{left,0,side,side},{left,shape.height/2-side/2,side,side},{left,shape.height-side,side,side}};
    };
    const auto same_pixels=[](const RemakePreviewDrawing& d,const std::vector<RasterRect>& rects){
        if(!g_remake_raster || d.regions.size()!=rects.size())return false;
        for(size_t k=0;k<rects.size();++k)if(d.regions[k].width!=rects[k].width || d.regions[k].height!=rects[k].height || d.regions[k].bgr!=CropOf(*g_remake_raster,rects[k]).bgr)return false;
        return true;
    };
    const auto print_times=[](const char* what,unsigned threads,const RemakePreviewDrawing& d){
        std::cout<<"  "<<what<<", "<<threads<<" thread(s): load_ms="<<d.times.load_ms<<" level_ms="<<d.times.level_ms<<" plan_ms="<<d.times.plan_ms
            <<" region_ms="<<d.times.region_ms<<" (shown, not judged)\n";
    };
    std::optional<Outcome> plain_first;
    for(const bool takes:{false,true}){
        const auto& condition=takes?limited:s;
        const auto first_capture=Run(request(condition,takes,first,"first"));
        if(!takes)plain_first=first_capture;
        const PriorCaptureStages prior{first_capture.result.report,first_capture.saved.report_sha256};
        // T-P1 and T-P4: a hand position.
        {
            auto q=request(condition,takes,hand,"hand");q.prior_stages=prior;
            const auto before=StateOf(textured.root);
            const auto source=LoadRemakePreviewSource(q);
            const auto shape=DescribeRemakePreviewSource(*source);
            CHECK(shape.width==s.loaded.condition.raster.width_pixels && shape.height==s.loaded.condition.raster.height_pixels && shape.seam_column==kSeam &&
                shape.held_bytes==2ull*kWidth*kHeight*3);
            const auto rects=rects_of(shape);
            std::vector<RemakePreviewDrawing> drawings;
            for(const unsigned threads:{1u,4u}){
                drawings.push_back(DrawRemakePreview(*source,q,rects,threads));
                print_times(takes?"hand position, a caller that takes the photo correction":"hand position",threads,drawings.back());
            }
            CHECK(StateOf(textured.root)==before);
            CHECK(!fs::exists(q.output_directory));
            const auto remake=remake_with_raster(q);
            CHECK(g_remake_raster && g_remake_raster->width==shape.width && g_remake_raster->height==shape.height);
            for(const auto& d:drawings){
                CHECK(same_pixels(d,rects));
                CHECK(!d.photo_correction_may_differ);
                CHECK(d.level==registration(remake).level.level && SameMapping(d.mapping,registration(remake).level.mapping));
            }
            CHECK(registration(remake).level.level==GeometryLevel::confirmed);
        }
        // T-P3: a hand position the level cannot use.
        if(!takes){
            auto q=request(condition,takes,unused,"unused");q.prior_stages=prior;
            const auto source=LoadRemakePreviewSource(q);
            const auto rects=rects_of(DescribeRemakePreviewSource(*source));
            const auto d=DrawRemakePreview(*source,q,rects,4);
            const auto remake=remake_with_raster(q);
            CHECK(registration(remake).level.level==GeometryLevel::g4);
            CHECK(d.level==registration(remake).level.level && SameMapping(d.mapping,registration(remake).level.mapping));
            CHECK(same_pixels(d,rects));
        }
        // The hand sum back to 0 at a position not set by hand, for a caller that takes the photo correction.
        if(takes){
            for(const auto* p:{&first,&moved}){
                auto q=request(condition,takes,*p,"not-by-hand");q.prior_stages=prior;
                const auto source=LoadRemakePreviewSource(q);
                const auto d=DrawRemakePreview(*source,q,rects_of(DescribeRemakePreviewSource(*source)),4);
                CHECK(d.photo_correction_may_differ);
                CHECK(d.level!=GeometryLevel::photo_corrected);
                if(p==&moved){
                    const auto remake=Run(q);
                    // The remake corrected the position (as #445 T1 shows), so its level is not the preview's: the case the screen warns of.
                    CHECK(registration(remake).level.level==GeometryLevel::photo_corrected && d.level!=registration(remake).level.level);
                }
            }
            // The same position for a caller that does not take it: nothing may differ.
            auto q=request(s,false,first,"not-taken");q.prior_stages=PriorCaptureStages{plain_first->result.report,plain_first->saved.report_sha256};
            const auto source=LoadRemakePreviewSource(q);
            CHECK(!DrawRemakePreview(*source,q,rects_of(DescribeRemakePreviewSource(*source)),4).photo_correction_may_differ);
        }
    }
    // T-P5: the refusals. Last in this section: an original and the first composite's report are changed and put back.
    CHECK(plain_first.has_value());
    if(!plain_first)return;
    const PriorCaptureStages prior{plain_first->result.report,plain_first->saved.report_sha256};
    auto q=request(s,false,hand,"refusal");q.prior_stages=prior;
    const auto source=LoadRemakePreviewSource(q);
    const auto rects=rects_of(DescribeRemakePreviewSource(*source));
    const auto one_byte_changed=[&](const fs::path& file){
        const auto bytes=ReadBytes(file);
        auto changed=bytes;changed[changed.size()/2]^=0x01;
        WriteText(file,std::string(changed.begin(),changed.end()));
        const auto failure=PreviewFailureOf([&]{(void)LoadRemakePreviewSource(q);});
        WriteText(file,std::string(bytes.begin(),bytes.end()));
        CHECK(ReadBytes(file)==bytes);
        return failure;
    };
    CHECK(one_byte_changed(textured.a)=="photos_changed");
    CHECK(one_byte_changed(textured.b)=="photos_changed");
    CHECK(one_byte_changed(plain_first->result.report)=="photos_changed");
    CHECK(PreviewFailureOf([&]{(void)LoadRemakePreviewSource(q);})=="none");
    {auto other=q;other.prior_stages->report_sha256=std::string(64,'0');CHECK(PreviewFailureOf([&]{(void)LoadRemakePreviewSource(other);})=="photos_changed");}
    {auto other=q;other.prior_stages.reset();CHECK(PreviewFailureOf([&]{(void)LoadRemakePreviewSource(other);})=="internal");}
    {auto other=q;other.fixed_composite_registration->confirmed_position.reset();CHECK(PreviewFailureOf([&]{(void)LoadRemakePreviewSource(other);})=="internal");}
    {auto other=q;other.pair_id="another-pair";CHECK(PreviewFailureOf([&]{(void)DrawRemakePreview(*source,other,rects,4);})=="internal");}
    {auto other=q;other.camera_a_sha256=std::string(64,'1');CHECK(PreviewFailureOf([&]{(void)DrawRemakePreview(*source,other,rects,4);})=="internal");}
    CHECK(PreviewFailureOf([&]{(void)DrawRemakePreview(*source,q,rects,0);})=="internal");
    {
        const auto shape=DescribeRemakePreviewSource(*source);
        const std::vector<RasterRect> outside{{shape.width-1,0,2,1}};
        CHECK(PreviewFailureOf([&]{(void)DrawRemakePreview(*source,q,outside,4);})=="internal");
    }
    CHECK(PreviewFailureOf([&]{(void)DrawRemakePreview(*source,q,rects,4);})=="none");
    CHECK(!fs::exists(q.output_directory));
}

// ---- A remake in placements with quarter turns (#463 stage 2) ----
// The rig of tests/rig_layout_review_tests.cpp section 4: the two cameras look at the raster near their principal points (CAM-A's at X = 620 mm,
// CAM-B's at X = 680 mm, both at Y = 240 mm; 10 pixels per mm; the fixture's lens, no distortion), so that a camera turned a quarter about its
// optical axis still sees the whole raster. Each body's matrix is the one of its side in today's placement turned about the principal point by
// the body's count, and each original is a slow slope of grey drawn as that camera stores it. Every value is a value of this test.
const std::array<render::Matrix3,2> kQuarterTurnRigBySide{render::Matrix3{10,0,-2520.5,0,10,55.5,0,0,1},render::Matrix3{10,0,-3120.5,0,10,55.5,0,0,1}};
render::Matrix3 QuarterTurnRigMatrixOf(const RigPlacement& p,RigBody body){
    const RigSide side=SideOf(p,body);
    const render::CameraProjection today(render::CameraIntrinsics{10000,10000,3679.5,2455.5},render::LensDistortion{0,0,0,0,0},kQuarterTurnRigBySide[SlotOf(side)]);
    return TurnCameraAboutPrincipalPoint(today,TurnsAt(p,side)).document_to_image;
}
// `text` with the one occurrence of `from` replaced; a token that is absent or there twice fails the check, so that no edit edits nothing.
std::string ReplacedOnce(std::string text,const std::string& from,const std::string& to,int line){
    const auto at=text.find(from);
    if(at==std::string::npos || text.find(from,at+1)!=std::string::npos){Check(false,("test token not there once: "+from).c_str(),line);return text;}
    text.replace(at,from.size(),to);return text;
}
std::string QuarterTurnRigProfile(const RigPlacement& p){
    std::string text=base_profile;
    for(const auto body:{RigBody::cam_a,RigBody::cam_b}){
        const auto m=QuarterTurnRigMatrixOf(p,body);
        text=WithMatrix(text,static_cast<int>(RegisteredIndexOf(body)),{m[0],m[1],m[2],m[3],m[4],m[5]});
    }
    if(BodyAt(p,RigSide::left)==RigBody::cam_b){
        text=ReplacedOnce(text,"\"schemaVersion\": \"2.0.0\"","\"schemaVersion\": \"2.1.0\"",__LINE__);
        text=ReplacedOnce(text,"\"cameraOrder\": \"CAM-A-left-CAM-B-right\"","\"cameraOrder\": \"CAM-B-left-CAM-A-right\"",__LINE__);
    }
    return text;
}
// The drawing as the camera with this affine matrix stores it: a grey that is affine in the document point, stepped along each row.
render::BgrImage SlopeDrawing(const render::Matrix3& m){
    if(m[6]!=0.0 || m[7]!=0.0 || m[8]!=1.0)throw std::invalid_argument("the slope drawing takes an affine matrix");
    const double det=m[0]*m[4]-m[1]*m[3];
    if(det==0.0)throw std::invalid_argument("the slope drawing takes an invertible matrix");
    const double i00=m[4]/det,i01=-m[1]/det,i10=-m[3]/det,i11=m[0]/det;
    const auto grey_at=[&](double u,double v){
        const double du=u-m[2],dv=v-m[5];
        const double X=i00*du+i01*dv,Y=i10*du+i11*dv;
        return 40.0+0.15*(X-250.0)+0.1*(Y+130.0);
    };
    const double origin=grey_at(0,0),per_u=grey_at(1,0)-origin,per_v=grey_at(0,1)-origin;
    auto image=Flat(0);
    for(std::uint32_t y=0;y<image.height;++y){
        auto* out=image.bgr.data()+static_cast<std::size_t>(y)*image.width*3;
        double grey=origin+per_v*y;
        for(std::uint32_t x=0;x<image.width;++x,out+=3,grey+=per_u){
            const int level=static_cast<int>(std::clamp(grey,0.0,255.0)+0.5);
            out[0]=out[1]=out[2]=static_cast<std::uint8_t>(level);
        }
    }
    return image;
}
// The settings folder of registered_review_fixture::MakeSettings (the same sample ranges) with a condition calibrated in `p`: v4 with the
// placement when it is not one of today's two, the orientation normal for odd counts.
Settings QuarterTurnSettings(const fs::path& folder,const std::string& profile,const RigPlacement& p){
    fs::create_directories(folder);
    FixedCompositeConditionV3 c;
    c.created_utc="2026-11-04T12:00:00Z";c.revision.sequence=1;c.revision.change.kind=FixedCompositeRevisionKind::created;
    c.source.profile_file=CopyFixedCompositeProfile(folder,profile,kHash);
    c.source.profile_file_sha256=kHash(std::vector<unsigned char>(profile.begin(),profile.end()));
    c.source.profile_fingerprint_sha256=a0::m2::RigProfileV2::Parse(profile).FingerprintSha256();
    c.source.policy_sha256=std::string(64,'c');
    c.orientation=UniformMountOrientation(p).value_or(MountOrientation::normal);
    if(!IsMountOrientationPlacement(p))c.placement=p;
    c.raster=TallRaster();c.seam.column=kSeam;c.seam.origin=FixedSeamOrigin::operator_set;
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
    auto loaded=LoadActiveFixedCompositeRevisionV3(revisions,kHash);
    if(!loaded)throw std::runtime_error("the written revision did not come back");
    return {folder,std::move(*loaded),profile};
}
std::string TurnsText(const SideTurns& turns){return "left "+std::to_string(turns.left.Count())+" right "+std::to_string(turns.right.Count());}
// What the writer did with a request that it must refuse: the skip and the message of a FixedCompositeUnavailable (none for another exception),
// and whether the output folder stayed absent.
struct WriterRefusal {std::optional<FixedCompositeSkip> skip;std::string message;bool nothing_written{};};
WriterRefusal WriterRefusalOf(const StillReviewRequest& q){
    WriterRefusal r;
    try{(void)WriteUncalibratedStillReview(q);r.message="written";}
    catch(const FixedCompositeUnavailable& e){r.skip=e.Skip();r.message=e.what();}
    catch(const std::exception& e){r.message=e.what();}
    r.nothing_written=!fs::exists(q.output_directory);
    return r;
}
// For placements [2], [8] and [10] (odd counts, the same and differing between the sides, A and B on the left):
//  R1: the first composite is made with the condition calibrated in the placement and marked provisional with a parent; its report is v14.
//  R2: the remake from that report, with the placement of the capture, copies the first composite's estimate and is the same JPEG and the same
//      record, read by the strict reader; it keeps the placement, the provisional mark and the parent (a remake never makes a provisional
//      composite a calibrated one).
//  R3: a remake that says another of the twelve placements than the condition's is refused before anything is written, with the skip
//      orientation-differs and its existing reason for the screen; the message says the counts when they differ and the placement otherwise.
//  R4: a remake whose report would not carry the first composite's placement is refused by the writer itself, before anything is written, as
//      a first composite that differs from the pair: one that says no placement (the writer would take the condition's, not provisional) and
//      one that says the condition's placement without the provisional mark. A remake never makes a provisional composite a calibrated one.
void RemakeInQuarterTurnPlacements(){
    std::cout<<"a remake in placements with quarter turns\n";
    const std::string parent(64,'e');   // the SHA-256 of a calibrated condition, a value of this test
    CHECK(FixedCompositeSkipText(FixedCompositeSkip::orientation_differs)=="固定の合成条件の取り付けの向きが、この撮影と合いません");
    for(const std::size_t index:{std::size_t{2},std::size_t{8},std::size_t{10}}){
        const auto& p=kTwelvePlacements[index];
        const std::string tag="quarter-turn-"+std::to_string(index);
        std::cout<<"  placement "<<index<<" "<<RigPlacementJson(p)<<'\n';
        const auto s=QuarterTurnSettings(root/("settings-"+tag),QuarterTurnRigProfile(p),p);
        CHECK(PlacementOfCondition(s.loaded.condition)==p && SideTurnsOfCondition(s.loaded.condition)==SideTurnsOf(p));
        const auto frames=MakeFrames(root,"frames-"+tag,SlopeDrawing(QuarterTurnRigMatrixOf(p,RigBody::cam_a)),SlopeDrawing(QuarterTurnRigMatrixOf(p,RigBody::cam_b)));
        const CompositePlacement provisional{p,true,parent,false};
        // The position the live view gave the capture (the condition's own), as RemakeFromSavedPhotos gives it.
        ConfirmedPosition first;
        first.mapping=RegisteredMapping{s.loaded.condition.base_pose,SurfacePlane{},std::nullopt};
        first.source=ConfirmedPositionSource::after_capture;first.serial=3;first.condition_sha256=s.loaded.file_sha256;
        int counter=0;
        const auto request=[&](const std::string& kind,const std::optional<CompositePlacement>& placement){
            const auto name=tag+"-"+kind+"-"+std::to_string(++counter);
            auto q=RequestFor(frames,name.c_str(),s,4);
            q.fixed_composite_registration->confirmed_position=first;
            q.placement=placement;
            return q;
        };
        // R1.
        const auto first_capture=Run(request("first",provisional));
        CHECK(first_capture.text.find("\"a0.uncalibrated-still-review.v14\"")!=std::string::npos);
        CHECK(first_capture.text.find("\"rigLayout\":"+RigPlacementJson(p))!=std::string::npos);
        CHECK(first_capture.saved.placement==provisional);
        CHECK(first_capture.saved.fixed_composite_registration.has_value() && ReadStrictly(first_capture));
        CHECK(first_capture.saved.camera_a_sha256==Sha(frames.a) && first_capture.saved.camera_b_sha256==Sha(frames.b));
        if(!first_capture.saved.fixed_composite_registration)continue;
        const PriorCaptureStages prior{first_capture.result.report,first_capture.saved.report_sha256};
        // R2.
        {
            auto q=request("again",provisional);q.prior_stages=prior;
            const auto runs=CaptureEstimateRunsForTest();
            const auto again=Run(q);
            CHECK(CaptureEstimateRunsForTest()==runs);
            CHECK(again.saved.jpeg_sha256==first_capture.saved.jpeg_sha256);
            CHECK(RecordJson(again)==RecordJson(first_capture));
            CHECK(ReadStrictly(again));
            CHECK(again.saved.placement==provisional);
            CHECK(again.text.find("\"a0.uncalibrated-still-review.v14\"")!=std::string::npos);
            CHECK(again.text.find("\"rigLayout\":"+RigPlacementJson(p))!=std::string::npos);
            CHECK(again.text.find("\"provisionalCondition\":true,\"parentConditionSha256\":\""+parent+"\"")!=std::string::npos);
            CHECK(again.saved.camera_a_sha256==first_capture.saved.camera_a_sha256 && again.saved.camera_b_sha256==first_capture.saved.camera_b_sha256);
        }
        // R3.
        for(std::size_t other=0;other<kTwelvePlacements.size();++other){
            if(other==index)continue;
            const auto& q_placement=kTwelvePlacements[other];
            auto q=request("other-"+std::to_string(other),CompositePlacement{q_placement,true,parent,false});q.prior_stages=prior;
            const auto refused=WriterRefusalOf(q);
            const std::string said="placement "+std::to_string(index)+", a remake that says placement "+std::to_string(other)+": ";
            Check(refused.skip==FixedCompositeSkip::orientation_differs,(said+"refused as orientation-differs, got "+refused.message).c_str(),__LINE__);
            Check(refused.nothing_written,(said+"nothing is written").c_str(),__LINE__);
            const std::string detail=SideTurnsOf(q_placement)!=SideTurnsOf(p)
                ?"condition quarter turns "+TurnsText(SideTurnsOf(p))+", capture "+TurnsText(SideTurnsOf(q_placement))
                :"condition placement "+RigPlacementJson(p)+", capture "+RigPlacementJson(q_placement);
            Check(refused.message.find(detail)!=std::string::npos,(said+"the message says "+detail).c_str(),__LINE__);
        }
        // R4.
        for(const auto& asked:{std::optional<CompositePlacement>{},std::optional<CompositePlacement>{CompositePlacement{p,false,std::nullopt,false}}}){
            auto q=request(asked?"calibrated-mark":"no-placement",asked);q.prior_stages=prior;
            const auto refused=WriterRefusalOf(q);
            const std::string said="placement "+std::to_string(index)+(asked?", a remake that drops the provisional mark: ":", a remake that says no placement: ");
            Check(!refused.skip && refused.message=="first composite differs from original pair",(said+"refused as a first composite of another pair, got "+refused.message).c_str(),__LINE__);
            Check(refused.nothing_written,(said+"nothing is written").c_str(),__LINE__);
        }
    }
}

}

int main(int argc,char** argv){
    try{
        if(argc<2)throw std::invalid_argument("usage: still_review_registration_tests <rig-profile-v2 fixture folder>");
        Hr(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
        base_profile=ReadText(fs::path(argv[1])/"calibrated-draft.json");
        root=fs::current_path()/("still-review-registration-test-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
        fs::create_directories(root);
        const auto started=Clock::now();
        const World world(17);
        const auto upright=MakeSettings(root/"settings",ProfileText(base_profile,false),MountOrientation::normal,TallRaster());
        const auto frames=TexturedFrames(root,"textured",upright,false,world);
        // Threads 1 and 4: the same composite and the same report bytes.
        const auto four=Run(RequestFor(frames,"review-4",upright,4));
        Written(four,upright,"upright, 4 threads");
        const auto one=Run(RequestFor(frames,"review-1",upright,1));
        Written(one,upright,"upright, 1 thread");
        CHECK(one.text==four.text && one.saved.jpeg_sha256==four.saved.jpeg_sha256);
        // The same rig mounted a half turn: the same level, read back with the orientation.
        const auto turned_settings=MakeSettings(root/"settings-turned",ProfileText(base_profile,true),MountOrientation::rotated_180,TallRaster());
        const auto turned_frames=TexturedFrames(root,"textured-turned",turned_settings,true,world);
        const auto turned=Run(RequestFor(turned_frames,"review",turned_settings,4));
        Written(turned,turned_settings,"turned");
        CHECK(turned.saved.geometry.orientation==MountOrientation::rotated_180 && turned.text.find("\"mountOrientation\":\"rotated-180\"")!=std::string::npos);
        CHECK(turned.saved.fixed_composite_registration->registration.level.level==four.saved.fixed_composite_registration->registration.level.level);
        const auto flat_frames=MakeFrames(root,"flat-tamper",Flat(128),Flat(128));
        Tamper(four,Run(RequestFor(flat_frames,"review",upright,4)));
        ReadsWritten(four,upright);
        ReadsV11(four);
        ReadsOlderReports(four);
        Refusals(four,upright,frames);
        SameAsV7(upright);
        ConfirmedThroughTheWriter(upright,frames,four);
        EntranceRefusesSlopedPosition(upright);
        PhotoCorrectionThroughTheWriter(upright,frames);
        RemakeFromSavedPhotos(upright,frames);
        RemakePreview(upright,frames);
        RemakeInQuarterTurnPlacements();
        std::cout<<"checks="<<checks<<" failures="<<failures<<" seconds="<<Since(started)<<"\n";
        std::error_code ignored;fs::remove_all(root,ignored);
        return failures?1:0;
    }catch(const std::exception& error){
        std::cerr<<"exception: "<<error.what()<<"\n";
        return 2;
    }
}
