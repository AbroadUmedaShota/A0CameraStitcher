#include "a0/m2/experimental/fixed_composite_recalibration.hpp"
#include "a0/common/protocol_json.hpp"
#include "a0/m2/experimental/fixed_composite_creation.hpp"
#include "a0/m2/experimental/fixed_composite_maps.hpp"
#include "a0/m2/experimental/overlap_estimation.hpp"
#include "a0/m2/experimental/seam_blend.hpp"
#include "a0/m2/optical_planner.hpp"
#include "a0/m2/rig_profile_v2.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
#include <new>
#include <sstream>

namespace a0::m2::experimental::recalibration {
namespace {
namespace json=a0::common::protocol_json;
using json::JsonKind;
using json::JsonValue;
using content_registration::PoseModel;
using content_registration::PoseParameters;
using render::Point;

constexpr const char* kPrefix="fixed composite recalibration: ";
[[noreturn]] void Reject(const std::string& what){throw std::invalid_argument(kPrefix+what);}
struct Failure {[[noreturn]] static void Fail(std::string_view code,std::string_view){Reject("JSON "+std::string(code));}};

std::vector<unsigned char> Bytes(std::string_view text){return std::vector<unsigned char>(text.begin(),text.end());}
// 17 significant digits in the classic locale (every double is written exactly), a zero as 0: the notation of the formats document.
std::string Num(double v){
    if(!std::isfinite(v))throw std::invalid_argument("number is not recordable");
    std::ostringstream out;out.imbue(std::locale::classic());out<<std::setprecision(17)<<(v==0?0.0:v);
    return out.str();
}
std::string Quoted(const std::string& s){return "\""+json::JsonEscape(s)+"\"";}
std::string PoseJson(const PoseParameters& p){
    return "{\"rxDeg\":"+Num(p.rx_deg)+",\"ryDeg\":"+Num(p.ry_deg)+",\"rzDeg\":"+Num(p.rz_deg)+",\"txMm\":"+Num(p.tx_mm)+",\"tyMm\":"+Num(p.ty_mm)+
        ",\"tzPercent\":"+Num(p.tz_percent)+"}";
}
std::string StringsJson(const std::vector<std::string>& v){
    std::string s="[";
    for(std::size_t i=0;i<v.size();++i)s+=(i?",":"")+Quoted(v[i]);
    return s+"]";
}

// ---- Coverage of one camera, as the creation check of the condition counts it (the profile fixes the sensor's frame) ----
bool Covered(const render::OutputToCamera& map,double x,double y){
    Point raw{};
    try{if(!map({x,y},raw))return false;}
    catch(const std::invalid_argument&){return false;}   // a document point the projection cannot represent is not covered
    if(!std::isfinite(raw.x) || !std::isfinite(raw.y))return false;
    return raw.x>=0.0 && raw.y>=0.0 && raw.x<static_cast<double>(kD810SensorWidthPixels) && raw.y<static_cast<double>(kD810SensorHeightPixels);
}
constexpr double kScanStepPx=32.0;       // a cover run is far longer than this on any usable rig
constexpr double kScanLimitPx=65535.0;
constexpr int kBisections=18;
// The edge of the covered run that holds x0, in `direction`, to within the doubling step times 2^-kBisections.
double EdgeSearch(const render::OutputToCamera& map,double y,double x0,double direction,double limit){
    double inside=x0,outside=x0,step=1;
    for(;;){
        const double x=x0+direction*step;
        if((direction<0 && x<limit) || (direction>0 && x>limit))return limit;
        if(!Covered(map,x,y)){outside=x;break;}
        inside=x;step*=2;
    }
    for(int i=0;i<kBisections;++i){
        const double mid=(inside+outside)/2;
        if(Covered(map,mid,y))inside=mid;else outside=mid;
    }
    return inside;
}
// A covered position on the row, by a coarse scan from `from` upward; nullopt when there is none before kScanLimitPx.
std::optional<double> FindCovered(const render::OutputToCamera& map,double y,double from){
    for(double x=from;x<kScanLimitPx;x+=kScanStepPx)if(Covered(map,x,y))return x;
    return std::nullopt;
}
struct Run {double left{},right{};};
std::optional<Run> RunOfRow(const render::OutputToCamera& map,double y,double scan_from=0.0){
    const auto start=FindCovered(map,y,scan_from);
    if(!start)return std::nullopt;
    return Run{EdgeSearch(map,y,*start,-1,-kScanLimitPx),EdgeSearch(map,y,*start,+1,kScanLimitPx)};
}

// ---- A small JSON writer over the common parser's value (keys in the parser's order) ----
std::string Dump(const JsonValue& v){
    switch(v.kind){
    case JsonKind::string:return Quoted(v.string);
    case JsonKind::boolean:return v.boolean?"true":"false";
    case JsonKind::number:return v.string;
    case JsonKind::null_value:return "null";
    case JsonKind::array:{
        std::string s="[";
        for(std::size_t i=0;i<v.array.size();++i)s+=(i?",":"")+Dump(v.array[i]);
        return s+"]";
    }
    case JsonKind::object:{
        std::string s="{";bool first=true;
        for(const auto& [key,child]:v.object){s+=(first?"":",")+Quoted(key)+":"+Dump(child);first=false;}
        return s+"}";
    }
    }
    return "null";
}
JsonValue NumberValue(double v){JsonValue j;j.kind=JsonKind::number;j.string=Num(v);return j;}
JsonValue StringValue(const std::string& v){JsonValue j;j.kind=JsonKind::string;j.string=v;return j;}
JsonValue NullValue(){return JsonValue{};}
JsonValue& Member(JsonValue& v,const char* key){
    if(v.kind!=JsonKind::object)Reject(std::string("the profile has no object where ")+key+" is expected");
    const auto found=v.object.find(key);
    if(found==v.object.end())Reject(std::string("the profile has no member ")+key);
    return found->second;
}
double RealOf(const JsonValue& v){
    if(v.kind!=JsonKind::number)Reject("the profile has a value that is not a number");
    double n{};
    const auto r=std::from_chars(v.string.data(),v.string.data()+v.string.size(),n);
    if(r.ec!=std::errc{} || r.ptr!=v.string.data()+v.string.size() || !std::isfinite(n))Reject("the profile has a number that is not finite");
    return n;
}
std::string StringOf(const JsonValue& v){
    if(v.kind!=JsonKind::string)Reject("the profile has a value that is not a string");
    return v.string;
}
render::CameraProjection ProjectionOf(JsonValue& projection){
    auto& k=Member(projection,"intrinsics");auto& d=Member(projection,"distortion");auto& rows=Member(projection,"documentToImage");
    if(rows.kind!=JsonKind::array || rows.array.size()!=3)Reject("documentToImage is not a 3 x 3 matrix");
    render::Matrix3 h{};
    for(std::size_t row=0;row<3;++row){
        if(rows.array[row].kind!=JsonKind::array || rows.array[row].array.size()!=3)Reject("documentToImage is not a 3 x 3 matrix");
        for(std::size_t column=0;column<3;++column)h[row*3+column]=RealOf(rows.array[row].array[column]);
    }
    return render::CameraProjection(render::CameraIntrinsics(RealOf(Member(k,"fxPixels")),RealOf(Member(k,"fyPixels")),RealOf(Member(k,"cxPixels")),RealOf(Member(k,"cyPixels"))),
        render::LensDistortion(RealOf(Member(d,"k1")),RealOf(Member(d,"k2")),RealOf(Member(d,"k3")),RealOf(Member(d,"p1")),RealOf(Member(d,"p2"))),h);
}
JsonValue MatrixValue(const render::Matrix3& h){
    JsonValue rows;rows.kind=JsonKind::array;
    for(std::size_t row=0;row<3;++row){
        JsonValue r;r.kind=JsonKind::array;
        for(std::size_t column=0;column<3;++column)r.array.push_back(NumberValue(row==2 && column==2?1.0:h[row*3+column]));
        rows.array.push_back(std::move(r));
    }
    return rows;
}

// What the parent profile says about itself that the new record and the checks need.
struct ParentFacts {
    double sheet_width_mm{},sheet_height_mm{};
    std::string provenance_id,tool_id;
};
JsonValue ParseProfileTree(std::string_view bytes){
    if(bytes.size()>kMaximumFixedCompositeProfileBytes)Reject("the profile is too large");
    return json::BasicJsonParser<Failure>(bytes).Parse();
}
ParentFacts FactsOf(std::string_view profile_bytes){
    auto tree=ParseProfileTree(profile_bytes);
    ParentFacts f;
    auto& plane=Member(tree,"documentPlane");
    f.sheet_width_mm=RealOf(Member(plane,"sheetWidthMm"));f.sheet_height_mm=RealOf(Member(plane,"sheetHeightMm"));
    auto& calibration=Member(tree,"calibration");
    f.provenance_id=StringOf(Member(calibration,"provenanceId"));
    f.tool_id=StringOf(Member(Member(calibration,"tool"),"toolId"));
    return f;
}

PoseParameters Minus(const PoseParameters& a,const PoseParameters& b){
    return {a.rx_deg-b.rx_deg,a.ry_deg-b.ry_deg,a.rz_deg-b.rz_deg,a.tx_mm-b.tx_mm,a.ty_mm-b.ty_mm,a.tz_percent-b.tz_percent};
}

// The placement that the active revision's changes are counted from: its base pose, or the profile's own (pose 0) when a hand adjustment
// put the base pose beyond the envelope (pose_outside_envelope, the revision is intact). A raster measured at a pose that far out may leave
// camera B no row to cover; and the revision that this makes has base pose 0 whatever the parent's was.
bool BasePoseOutsideEnvelope(const FixedCompositeConditionV3& active){
    try{RequireFixedCompositeBasePoseInEnvelopeV3(active);}
    catch(const FixedCompositePoseOutsideEnvelope&){return true;}
    return false;
}
PoseParameters ReferencePose(const FixedCompositeConditionV3& active){return BasePoseOutsideEnvelope(active)?PoseParameters{}:active.base_pose;}

void ValidateInputs(const Inputs& in,bool images){
    using namespace fixed_composite_detail;
    if(!in.hash)Reject("no SHA-256 provider");
    if(!IsPairId(in.pair_id))Reject("the pair identity is not a pair identity");
    if(!IsUtcTimestamp(in.measured_at_utc))Reject("the time of the shot is not a UTC time");
    if(!IsLowerHex64(in.active_sha256) || !IsLowerHex64(in.original_a_sha256) || !IsLowerHex64(in.original_b_sha256))Reject("a SHA-256 is not 64 lower-case hex digits");
    if(in.thread_count<1 || in.thread_count>256)Reject("the thread count is outside 1..256");
    // The time goes into the revision as its creation time: the clock's epoch would be written as a real time. Layer 2's constants are needed
    // by the creation check when the condition enables layer 2; without them the check would refuse for a reason that is the caller's.
    if(in.now==std::chrono::system_clock::time_point{})Reject("the time of the new revision is not given");
    if(in.active.registration.parallax && !in.layer_two)Reject("the condition enables layer two and the design constants of its strain bound are not given");
    if(images){
        if(!in.camera_a || !in.camera_b)Reject("both originals are required");
        for(const auto* image:{in.camera_a,in.camera_b})
            if(image->width==0 || image->height==0 || image->bgr.size()!=render::PixelCount(image->width,image->height)*3)Reject("an original is not a complete BGR image");
        if(in.camera_a->width!=in.camera_b->width || in.camera_a->height!=in.camera_b->height)Reject("the two originals differ in size");
    }
}
// The path of one pair rewrites the target's block alone and keeps the reference's, so it can only carry a placement that the older formats say
// (A on the left, both bodies turned alike). A caller that has another placement is the caller's mistake: the entrances refuse it first with
// kPlacementChangedCode (OnePairRecalibrationAllowed), and only the path of the mat writes a revision whose placement differs from its parent's.
void RequireOnePairPlacement(const Inputs& in){
    if(!IsMountOrientationPlacement(PlacementOfCondition(in.active)))
        Reject(std::string("the path of one pair does not serve this placement (")+std::string(kPlacementChangedCode)+")");
}
bool Stopped(const Inputs& in){return in.control.stop && in.control.stop();}
void Announce(const Inputs& in,Stage stage){if(in.progress)in.progress(stage);}

// `sub_reason` is the lower-level code of the refusal (Proposal::refusal_reason); the first one given for a refusal stays.
void Refuse(Proposal& p,Refusal reason,const std::string& detail,const std::string& sub_reason={}){
    if(std::find(p.refusals.begin(),p.refusals.end(),reason)==p.refusals.end())p.refusals.push_back(reason);
    if(!detail.empty())p.detail+=(p.detail.empty()?"":"; ")+detail;
    if(!sub_reason.empty())p.refusal_reason.emplace(reason,sub_reason);
}

// ---- The rows that the target camera does not see (Refusal::band_uncovered) ----
// Whether both cameras have a sample somewhere on the row: the coarse scan of every 8th column and then every column that
// MappedFixedSeamBand makes to find the run of a row, with the coverage rule of Covered. It never throws (a mapping that cannot be
// evaluated is a column that is not covered).
bool RowHasBothCameras(const render::OutputToCamera& a,const render::OutputToCamera& b,std::uint32_t width,std::uint32_t row){
    const double y=static_cast<double>(row);
    for(std::uint32_t x=0;x<width;x+=8)if(Covered(b,x,y) && Covered(a,x,y))return true;
    for(std::uint32_t x=0;x<width;++x)if(x%8!=0 && Covered(b,x,y) && Covered(a,x,y))return true;
    return false;
}
// The rows at the top and at the bottom of the raster in which the cameras do not both have a sample, counted inwards from each edge up
// to the first row that has one. The distance of a row is the raster's pixel pitch.
Display::TargetCoverShortfall UncoveredRows(const render::OutputToCamera& a,const render::OutputToCamera& b,const render::OutputRaster& raster,bool at_estimate){
    Display::TargetCoverShortfall s;
    s.present=true;s.at_estimate=at_estimate;
    const std::uint32_t height=raster.height_pixels,width=raster.width_pixels;
    std::uint32_t top=0;
    while(top<height && !RowHasBothCameras(a,b,width,top))++top;
    if(top==height){s.all_rows=true;s.rows_top=s.rows_bottom=height;}
    else{
        std::uint32_t bottom=0;
        while(!RowHasBothCameras(a,b,width,height-1-bottom))++bottom;   // row `top` has them, so this ends
        s.rows_top=top;s.rows_bottom=bottom;
    }
    const double pitch=25.4/raster.dpi;
    s.top_mm=static_cast<double>(s.rows_top)*pitch;s.bottom_mm=static_cast<double>(s.rows_bottom)*pitch;
    return s;
}
// No row of the raster has a sample of the target camera: nothing needs to be scanned.
Display::TargetCoverShortfall AllRowsUncovered(const render::OutputRaster& raster,bool at_estimate){
    Display::TargetCoverShortfall s;
    s.present=true;s.at_estimate=at_estimate;s.all_rows=true;
    s.rows_top=s.rows_bottom=raster.height_pixels;
    const double mm=static_cast<double>(raster.height_pixels)*(25.4/raster.dpi);
    s.top_mm=s.bottom_mm=mm;
    return s;
}
// The lower-level reason of a band that cannot be taken: which edge of the raster the target camera misses, or, when every row has both
// cameras, that no column is common to all rows.
std::string BandReasonOf(const Display::TargetCoverShortfall& s){
    if(s.all_rows)return "all-rows";
    if(s.rows_top>0 && s.rows_bottom>0)return "top-and-bottom";
    if(s.rows_top>0)return "top";
    if(s.rows_bottom>0)return "bottom";
    return "no-common-column";
}

render::OutputRaster RasterWithWidth(const render::OutputRaster& old,std::int64_t width){
    if(width<1)throw RecalibrationRefused(Refusal::range_collapsed,"the new raster would have no width","no-width");
    if(width>static_cast<std::int64_t>(render::kMaximumImageDimension))
        throw RecalibrationRefused(Refusal::raster_too_large,"the new raster is wider than the render limit");
    // The largest extent (micrometres) whose ceiling at this DPI is `width` pixels.
    const std::int64_t extent=width*25400/static_cast<std::int64_t>(old.dpi);
    render::OutputRaster out(render::DocumentRegionUm{old.region_um.left,old.region_um.top,old.region_um.left+extent,old.region_um.bottom},old.dpi,
        static_cast<std::uint32_t>(width),old.height_pixels);
    try{render::ValidateOutputRaster(out);}
    catch(const std::invalid_argument& e){throw RecalibrationRefused(Refusal::raster_too_large,e.what());}
    return out;
}
}

std::string_view RefusalCode(Refusal refusal){
    switch(refusal){
    case Refusal::no_overlap:return "no-overlap";
    case Refusal::band_uncovered:return "band-uncovered";
    case Refusal::range_collapsed:return "range-collapsed";
    case Refusal::estimate_failed:return "estimate-failed";
    case Refusal::estimate_not_verified:return "estimate-not-verified";
    case Refusal::tilt_exceeded:return "tilt-exceeded";
    case Refusal::height_exceeded:return "height-exceeded";
    case Refusal::profile_invalid:return "profile-invalid";
    case Refusal::raster_too_large:return "raster-too-large";
    case Refusal::raster_outside_sheet:return "raster-outside-sheet";
    case Refusal::creation_check_failed:return "creation-check-failed";
    case Refusal::reestimate_not_verified:return "reestimate-not-verified";
    case Refusal::reestimate_displacement:return "reestimate-displacement";
    case Refusal::stopped:return "stopped";
    case Refusal::mat_refused:return "mat-refused";
    }
    return {};
}
std::string_view StageCode(Stage stage){
    switch(stage){
    case Stage::wide_search:return "wide-search";
    case Stage::fine_fit:return "fine-fit";
    case Stage::bake:return "bake";
    case Stage::check:return "check";
    case Stage::verify:return "verify";
    }
    return {};
}

// ===== R1 =====================================================================================================================
namespace {
// Gauss-Newton with damping on (tx, ty, rz): the rigid shift of the document plane that carries A's document points onto B's.
struct DocumentPair {Point a,b;};
bool Residuals(const PoseModel& model,const std::vector<DocumentPair>& pairs,const PoseParameters& pose,std::vector<double>& r){
    try{
        const auto g=model.Homography(pose);
        r.clear();
        for(const auto& c:pairs){
            Point y{};
            if(!render::TryTransform(g,c.a,y))return false;
            r.push_back(y.x-c.b.x);r.push_back(y.y-c.b.y);
        }
    }catch(const std::invalid_argument&){return false;}
    return true;
}
double Cost(const std::vector<double>& r){double s=0;for(const double v:r)s+=v*v;return s;}
bool Solve3(std::array<std::array<double,4>,3> m,std::array<double,3>& x){
    for(int col=0;col<3;++col){
        int pivot=col;
        for(int row=col+1;row<3;++row)if(std::abs(m[row][col])>std::abs(m[pivot][col]))pivot=row;
        if(!(std::abs(m[pivot][col])>1e-300))return false;
        std::swap(m[col],m[pivot]);
        for(int row=0;row<3;++row){
            if(row==col)continue;
            const double f=m[row][col]/m[col][col];
            for(int k=col;k<4;++k)m[row][k]-=f*m[col][k];
        }
    }
    for(int i=0;i<3;++i)x[i]=m[i][3]/m[i][i];
    return true;
}
bool FitRigidShift(const PoseModel& model,const std::vector<DocumentPair>& pairs,PoseParameters& pose){
    pose=PoseParameters{};
    std::vector<double> r,rp,rm;
    if(!Residuals(model,pairs,pose,r))return false;
    double cost=Cost(r),damping=1e-6;
    constexpr double kStep[3]{0.01,0.01,0.001};   // mm, mm, degrees: finite differences of the Jacobian
    for(int iteration=0;iteration<40;++iteration){
        std::vector<std::array<double,3>> jacobian(r.size());
        for(int k=0;k<3;++k){
            auto up=pose,down=pose;
            (k==0?up.tx_mm:k==1?up.ty_mm:up.rz_deg)+=kStep[k];
            (k==0?down.tx_mm:k==1?down.ty_mm:down.rz_deg)-=kStep[k];
            if(!Residuals(model,pairs,up,rp) || !Residuals(model,pairs,down,rm))return false;
            for(std::size_t i=0;i<r.size();++i)jacobian[i][static_cast<std::size_t>(k)]=(rp[i]-rm[i])/(2*kStep[k]);
        }
        std::array<std::array<double,4>,3> normal{};
        for(std::size_t i=0;i<r.size();++i)
            for(int a=0;a<3;++a){
                for(int b=0;b<3;++b)normal[static_cast<std::size_t>(a)][static_cast<std::size_t>(b)]+=jacobian[i][static_cast<std::size_t>(a)]*jacobian[i][static_cast<std::size_t>(b)];
                normal[static_cast<std::size_t>(a)][3]-=jacobian[i][static_cast<std::size_t>(a)]*r[i];
            }
        bool improved=false;
        for(int attempt=0;attempt<12 && !improved;++attempt){
            auto system=normal;
            for(int a=0;a<3;++a)system[static_cast<std::size_t>(a)][static_cast<std::size_t>(a)]+=damping*(1+normal[static_cast<std::size_t>(a)][static_cast<std::size_t>(a)]);
            std::array<double,3> delta{};
            if(!Solve3(system,delta)){damping*=10;continue;}
            auto trial=pose;trial.tx_mm+=delta[0];trial.ty_mm+=delta[1];trial.rz_deg+=delta[2];
            std::vector<double> tr;
            if(Residuals(model,pairs,trial,tr) && Cost(tr)<=cost){
                const double step=std::max({std::abs(delta[0]),std::abs(delta[1]),std::abs(delta[2])});
                pose=trial;r=std::move(tr);cost=Cost(r);damping=std::max(damping/10,1e-12);improved=true;
                if(step<1e-10)return true;
            }else damping*=10;
        }
        if(!improved)return true;   // a minimum within the arithmetic
    }
    return true;
}

// A copy of the width x height rectangle of `image` whose top left pixel is (x, y). The rectangle lies inside the image.
render::BgrImage CropImage(const render::BgrImage& image,unsigned x,unsigned y,unsigned width,unsigned height){
    if(static_cast<unsigned long long>(x)+width>image.width || static_cast<unsigned long long>(y)+height>image.height)Reject("a window lies outside its picture");
    render::BgrImage out;
    out.width=width;out.height=height;
    const std::size_t row_bytes=static_cast<std::size_t>(width)*3;
    out.bgr.resize(static_cast<std::size_t>(height)*row_bytes);
    for(unsigned row=0;row<height;++row){
        const auto* from=image.bgr.data()+(static_cast<std::size_t>(y+row)*image.width+x)*3;
        std::copy_n(from,row_bytes,out.bgr.data()+static_cast<std::size_t>(row)*row_bytes);
    }
    return out;
}

WideStart WideStartFromPrior(const render::BgrImage& a,const render::BgrImage& b,SideTurns turns,const render::CameraProjection& camera_a,
    const render::CameraProjection& camera_b,int prior_x,int prior_y);
std::vector<WideStart> WideStartsFromPrior(const render::BgrImage& a,const render::BgrImage& b,SideTurns turns,const render::CameraProjection& camera_a,
    const render::CameraProjection& camera_b,int prior_x,int prior_y,bool every_attempt);

// `every_attempt` false: the one start that the rough search chose (one element, WideStartOn). True: every start that the search tried and that gave an
// estimate, each fitted the same way, in the order tried; none of them is chosen here (the path of the mat asks the grid, MatAgreedStart).
std::vector<WideStart> WideStartsOn(const Inputs& in,const render::DocumentRenderParameters& parent,bool every_attempt){
    WideStart out;
    const auto& a=*in.camera_a;const auto& b=*in.camera_b;
    // The overlap estimator takes upright frames (the reference left, the target right). Each side's picture is stored in the
    // body's own order; it is turned upright below by that side's count (U_k, quarter_turn.hpp) and the matched points are carried back
    // to the stored order. A count of 0 copies nothing.
    const SideTurns turns=SideTurnsOfCondition(in.active);

    // The prior: where the calibrated mappings put the middle of the overlap, as a translation of B to A.
    int prior_x=0,prior_y=0;
    {
        const auto input=PoseCorrectedDocumentMappedFixedSeamInput(parent,PoseParameters{});
        const auto rows=MappedFixedSeamBand(a,b,input,in.thread_count);
        const std::size_t height=rows.size();
        std::optional<std::size_t> at;
        for(std::size_t d=0;d<height && !at;++d)
            for(const long long sign:{1LL,-1LL}){
                const long long y=static_cast<long long>(height/2)+sign*static_cast<long long>(d);
                if(y>=0 && y<static_cast<long long>(height) && rows[static_cast<std::size_t>(y)].first<rows[static_cast<std::size_t>(y)].end){at=static_cast<std::size_t>(y);break;}
            }
        if(!at){out.reason="prior-rejected";return {out};}
        const auto& row=rows[*at];
        const double x=(static_cast<double>(row.first)+static_cast<double>(row.end)-1)/2,y=static_cast<double>(*at);
        Point raw_a{},raw_b{};
        if(!input.camera_a({x,y},raw_a) || !input.camera_b({x,y},raw_b)){out.reason="prior-rejected";return {out};}
        // The translation of the target to the reference in the upright frames. With one count on both sides it is that count's turn of
        // the stored difference (for 2 exactly the negation it always was); with two counts each point is turned with its own side's.
        Point d{raw_a.x-raw_b.x,raw_a.y-raw_b.y};
        if(turns.left==turns.right)d=TurnVector(d,turns.left);
        else{
            const Point ua=TurnPoint(raw_a,a.width,a.height,turns.left),ub=TurnPoint(raw_b,b.width,b.height,turns.right);
            d={ua.x-ub.x,ua.y-ub.y};
        }
        prior_x=static_cast<int>(std::lround(d.x));prior_y=static_cast<int>(std::lround(d.y));
    }
    return WideStartsFromPrior(a,b,turns,parent.camera_a,parent.camera_b,prior_x,prior_y,every_attempt);
}
WideStart WideStartOn(const Inputs& in,const render::DocumentRenderParameters& parent){return WideStartsOn(in,parent,false).front();}

// R1 after the prior: the two stored pictures are turned upright, matched, and the matched points are carried back to the stored order and
// fitted. `camera_a` and `camera_b` are the cameras whose document points the matches are read against; the pose is measured on camera_b.
WideStart WideStartFromPrior(const render::BgrImage& a,const render::BgrImage& b,SideTurns turns,const render::CameraProjection& camera_a,
    const render::CameraProjection& camera_b,int prior_x,int prior_y){
    return WideStartsFromPrior(a,b,turns,camera_a,camera_b,prior_x,prior_y,false).front();
}
std::vector<WideStart> WideStartsFromPrior(const render::BgrImage& a,const render::BgrImage& b,SideTurns turns,const render::CameraProjection& camera_a,
    const render::CameraProjection& camera_b,int prior_x,int prior_y,bool every_attempt){
    WideStart refused;
    std::optional<render::BgrImage> turned_a,turned_b;
    if(turns.left.Count()!=0)turned_a=TurnImage(a,turns.left);
    if(turns.right.Count()!=0)turned_b=TurnImage(b,turns.right);
    const render::BgrImage* upright_a=turned_a?&*turned_a:&a;
    const render::BgrImage* upright_b=turned_b?&*turned_b:&b;
    // One side turned by an odd count and the other by an even one (#464 H-3) give two upright pictures of different shapes, and the overlap
    // estimator matches only pictures of one shape. It is then given two windows of one size cut from the pictures, with the prior between
    // the windows, and the matched points are carried back by the windows' origins below. Two pictures of one shape (the sides turned alike,
    // or a square picture) go to the estimator as they are, with the prior as it is.
    std::optional<CommonShapeWindows> windows;
    std::optional<render::BgrImage> window_a,window_b;
    int estimate_prior_x=prior_x,estimate_prior_y=prior_y;
    if(upright_a->width!=upright_b->width || upright_a->height!=upright_b->height){
        windows=CommonShapeWindowsOf({upright_a->width,upright_a->height},{upright_b->width,upright_b->height},prior_x,prior_y);
        if(!windows){refused.reason="prior-rejected";return {refused};}
        window_a=CropImage(*upright_a,windows->a_x,windows->a_y,windows->width,windows->height);
        window_b=CropImage(*upright_b,windows->b_x,windows->b_y,windows->width,windows->height);
        // The turned pictures are not used again, and upright_a and upright_b may point into them: they are pointed at the windows first.
        upright_a=&*window_a;upright_b=&*window_b;
        turned_a.reset();turned_b.reset();
        estimate_prior_x=windows->prior_x;estimate_prior_y=windows->prior_y;
    }
    std::vector<OverlapSimilarityEstimate> estimates;
    try{
        if(every_attempt)estimates=EstimateOverlapSimilarityAttempts(*upright_a,*upright_b,estimate_prior_x,estimate_prior_y);
        else estimates.push_back(EstimateOverlapSimilarity(*upright_a,*upright_b,estimate_prior_x,estimate_prior_y));
    }
    catch(const std::invalid_argument&){refused.reason="prior-rejected";return {refused};}
    // One estimate of the search to the start that it gives: the agreed tiles as document points, and the shift of the paper plane fitted to them.
    const auto start_of=[&](const OverlapSimilarityEstimate& estimate){
    WideStart out;
    out.tiles_agreed=estimate.agreed;
    if(estimate.status!=OverlapEstimateStatus::estimated_not_judged){out.reason=std::string(SimilarityUndeterminedReasonCode(estimate.reason));return out;}

    std::vector<DocumentPair> pairs;
    for(const auto& tile:estimate.tiles){
        if(!tile.agreed)continue;
        // Pixel-corner coordinates of the upright frame to the stored order's sample index.
        Point ia{tile.a_x-0.5,tile.a_y-0.5},ib{tile.b_x-0.5,tile.b_y-0.5};
        // A tile of a window is a point of the upright picture once the window's origin is added; the turn back takes the stored size.
        if(windows){
            ia.x+=static_cast<double>(windows->a_x);ia.y+=static_cast<double>(windows->a_y);
            ib.x+=static_cast<double>(windows->b_x);ib.y+=static_cast<double>(windows->b_y);
        }
        ia=UnturnPoint(ia,a.width,a.height,turns.left);ib=UnturnPoint(ib,b.width,b.height,turns.right);
        Point da{},db{};
        if(TryDocumentPointOfRawPixel(camera_a,ia,da) && TryDocumentPointOfRawPixel(camera_b,ib,db))pairs.push_back({da,db});
    }
    out.correspondences=static_cast<unsigned>(pairs.size());
    // Three unknowns, two equations a point: fewer than two points cannot determine them.
    if(pairs.size()<2){out.reason="no-correspondence";return out;}
    const PoseModel model(camera_b);
    PoseParameters pose{};
    if(!FitRigidShift(model,pairs,pose)){out.reason="fit-failed";return out;}
    std::vector<double> r;
    if(!Residuals(model,pairs,pose,r)){out.reason="fit-failed";return out;}
    double sum=0,maximum=0;
    for(std::size_t i=0;i+1<r.size();i+=2){const double d=std::hypot(r[i],r[i+1]);sum+=d*d;maximum=std::max(maximum,d);}
    out.pose=pose;out.residual_rms_mm=std::sqrt(sum/static_cast<double>(pairs.size()));out.residual_max_mm=maximum;
    out.determined=true;
    return out;
    };
    std::vector<WideStart> starts;
    for(const auto& estimate:estimates)starts.push_back(start_of(estimate));
    if(starts.empty()){refused.reason="no-correspondence";starts.push_back(refused);}   // every attempt asked for, and none gave an estimate
    return starts;
}
}

std::optional<CommonShapeWindows> CommonShapeWindowsOf(QuarterTurnSize a,QuarterTurnSize b,int prior_x,int prior_y){
    // The prior says: a point of the left picture = the same point of the right picture + prior. Cut a window of the common size from each
    // picture, the right window at (b_x, b_y) and the left at (a_x, a_y): the prior between the windows is prior + b_origin - a_origin, so the
    // origins that give a wanted window prior q are a_origin = prior - q (q <= prior) or b_origin = q - prior (q > prior), and q ranges over
    // [prior - (wa - wc), prior + (wb - wc)]. Computed in long long: the differences are negative on one side.
    const long long wa=a.width,ha=a.height,wb=b.width,hb=b.height;
    const long long wc=std::min(wa,wb),hc=std::min(ha,hb);
    const long long px=prior_x,py=prior_y;
    const auto clamp=[](long long value,long long low,long long high){return value<low?low:value>high?high:value;};
    const long long qx=clamp(kCommonShapeLeadPixels,px-(wa-wc),px+(wb-wc));
    const long long qy=clamp(0,py-(ha-hc),py+(hb-hc));
    if(qx<=0 || qx>=wc || qy<=-hc || qy>=hc)return std::nullopt;
    CommonShapeWindows out;
    out.width=static_cast<unsigned>(wc);out.height=static_cast<unsigned>(hc);
    out.prior_x=static_cast<int>(qx);out.prior_y=static_cast<int>(qy);
    if(qx<=px)out.a_x=static_cast<unsigned>(px-qx);else out.b_x=static_cast<unsigned>(qx-px);
    if(qy<=py)out.a_y=static_cast<unsigned>(py-qy);else out.b_y=static_cast<unsigned>(qy-py);
    return out;
}

WideStart EstimateWideStart(const Inputs& in){
    ValidateInputs(in,true);
    const auto parent=BindFixedCompositeProfileV3(in.active,in.profile_bytes,in.hash);
    return WideStartOn(in,parent.parameters);
}

WideStart EstimateWideStartOfCameras(const render::BgrImage& left,const render::BgrImage& right,const RigPlacement& placement,
    const render::CameraProjection& left_camera,const render::CameraProjection& right_camera){
    for(const auto* image:{&left,&right})
        if(image->width==0 || image->height==0 || image->bgr.size()!=render::PixelCount(image->width,image->height)*3)Reject("a picture is not a complete BGR image");
    if(left.width!=right.width || left.height!=right.height)Reject("the two pictures differ in size");
    const SideTurns turns=SideTurnsOf(placement);
    WideStart out;
    // The middle of each picture, as a point of the document, and the middle of the two points: the one place that both cameras are given as
    // seeing. Each camera is asked where that point lies in its own picture, and the difference of the two upright positions is the prior.
    const render::Point centre{(static_cast<double>(left.width)-1.0)/2.0,(static_cast<double>(left.height)-1.0)/2.0};
    Point document_left{},document_right{},raw_left{},raw_right{};
    if(!TryDocumentPointOfRawPixel(left_camera,centre,document_left) || !TryDocumentPointOfRawPixel(right_camera,centre,document_right)){
        out.reason="prior-rejected";return out;
    }
    const Point middle{(document_left.x+document_right.x)/2.0,(document_left.y+document_right.y)/2.0};
    if(!render::TryProjectDocument(left_camera,middle,raw_left) || !render::TryProjectDocument(right_camera,middle,raw_right)){
        out.reason="prior-rejected";return out;
    }
    const Point upright_left=TurnPoint(raw_left,left.width,left.height,turns.left),upright_right=TurnPoint(raw_right,right.width,right.height,turns.right);
    const double dx=upright_left.x-upright_right.x,dy=upright_left.y-upright_right.y;
    if(!std::isfinite(dx) || !std::isfinite(dy)){out.reason="prior-rejected";return out;}
    // The estimator takes a prior with 0 < x < width and |y| < height of the window it is given (overlap_similarity.cpp); a prior beyond that
    // is moved to the nearest value it takes, and the search over the whole range of overlaps finds the real one.
    const auto size_left=TurnedSize(left.width,left.height,turns.left),size_right=TurnedSize(right.width,right.height,turns.right);
    const long long common_width=std::min(size_left.width,size_right.width),common_height=std::min(size_left.height,size_right.height);
    if(common_width<2 || common_height<2){out.reason="prior-rejected";return out;}
    const auto clamp=[](long long value,long long low,long long high){return value<low?low:value>high?high:value;};
    const int prior_x=static_cast<int>(clamp(static_cast<long long>(std::llround(dx)),1,common_width-1));
    const int prior_y=static_cast<int>(clamp(static_cast<long long>(std::llround(dy)),-(common_height-1),common_height-1));
    return WideStartFromPrior(left,right,turns,left_camera,right_camera,prior_x,prior_y);
}

render::CameraProjection CameraMovedBy(const render::CameraProjection& camera,const PoseParameters& pose){
    auto moved=camera;
    moved.document_to_image=PoseModel(camera).CameraHomography(pose);
    return moved;
}

std::optional<LeftEdgeSeen> RasterSeenFromTheLeftBy(const render::OutputRaster& raster,const render::CameraProjection& camera_a,double margin_mm){
    if(!std::isfinite(margin_mm) || margin_mm<0)Reject("the margin is not a length");
    render::OutputToCamera map;
    try{map=render::DocumentOutputToCamera(raster,camera_a);}
    catch(const std::invalid_argument&){return std::nullopt;}
    bool seen_on_every_row=true;
    for(std::uint32_t row=0;row<raster.height_pixels && seen_on_every_row;++row)
        if(!Covered(map,0.0,static_cast<double>(row)))seen_on_every_row=false;
    if(seen_on_every_row)return LeftEdgeSeen{raster,0};
    // Where the covered run of each row begins: the camera sees the whole raster from the largest of them on.
    double first_seen=0.0;
    for(std::uint32_t row=0;row<raster.height_pixels;++row){
        const auto run=RunOfRow(map,static_cast<double>(row));
        if(!run)return std::nullopt;
        first_seen=std::max(first_seen,run->left);
    }
    const double removed_real=std::ceil(first_seen+margin_mm*static_cast<double>(raster.dpi)/25.4);
    if(!std::isfinite(removed_real) || removed_real<1.0 || removed_real>=static_cast<double>(raster.width_pixels))return std::nullopt;
    const auto removed=static_cast<std::uint32_t>(removed_real);
    // The left edge moves in whole micrometres, to the right of the removed columns; the right edge, the top, the bottom and the DPI stay.
    const std::int64_t dpi=raster.dpi;
    const std::int64_t left_um=raster.region_um.left+(static_cast<std::int64_t>(removed)*25400+dpi-1)/dpi;
    if(!(raster.region_um.right>left_um))return std::nullopt;
    const std::int64_t width=((raster.region_um.right-left_um)*dpi+25399)/25400;
    if(width<1 || width>static_cast<std::int64_t>(render::kMaximumImageDimension))return std::nullopt;
    render::OutputRaster moved(render::DocumentRegionUm{left_um,raster.region_um.top,raster.region_um.right,raster.region_um.bottom},raster.dpi,
        static_cast<std::uint32_t>(width),raster.height_pixels);
    try{render::ValidateOutputRaster(moved);}
    catch(const std::invalid_argument&){return std::nullopt;}
    return LeftEdgeSeen{moved,removed};
}

// ===== R3 =====================================================================================================================
std::string ReanchoredProfileText(std::string_view parent_profile_bytes,const PoseParameters& p_hat,const Provenance& provenance){
    using namespace fixed_composite_detail;
    for(const double v:{p_hat.rx_deg,p_hat.ry_deg,p_hat.rz_deg,p_hat.tx_mm,p_hat.ty_mm,p_hat.tz_percent})
        if(!std::isfinite(v))Reject("the pose is not finite");
    if(!IsUtcTimestamp(provenance.measured_at_utc) || !IsLowerHex64(provenance.input_sha256_camera_b))Reject("the provenance has a time or a hash that is malformed");
    if(!std::isfinite(provenance.fit.rms_px) || provenance.fit.rms_px<0 || !std::isfinite(provenance.fit.max_px) || provenance.fit.max_px<0)Reject("the fit residual is not a measure");
    {
        const auto& id=provenance.provenance_id;
        const auto alnum=[](char c){return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9');};
        if(id.empty() || id.size()>128 || !alnum(id.front()) || !std::all_of(id.begin(),id.end(),[&](char c){return alnum(c)||c=='.'||c=='_'||c=='-';}))
            Reject("the provenance identifier is not an identifier");
    }
    auto tree=ParseProfileTree(parent_profile_bytes);
    if(StringOf(Member(tree,"status"))!="draft")Reject("only a draft profile is re-anchored");
    auto& calibration=Member(tree,"calibration");
    if(calibration.kind!=JsonKind::object)Reject("the parent profile is not calibrated");
    auto& projection_b=Member(Member(Member(tree,"cameras"),"CAM-B"),"projection");
    if(projection_b.kind!=JsonKind::object)Reject("the parent profile has no camera B");
    const PoseModel model(ProjectionOf(projection_b));
    Member(projection_b,"documentToImage")=MatrixValue(model.CameraHomography(p_hat));

    Member(tree,"profileId")=NullValue();
    Member(Member(calibration,"tool"),"toolId")=StringValue(std::string(kToolId));
    Member(Member(calibration,"tool"),"version")=StringValue(std::string(kToolVersion));
    Member(calibration,"provenanceId")=StringValue(provenance.provenance_id);
    Member(calibration,"measuredAt")=StringValue(provenance.measured_at_utc);
    Member(Member(calibration,"inputSha256"),"CAM-B")=StringValue(provenance.input_sha256_camera_b);
    {
        JsonValue fit;fit.kind=JsonKind::object;
        fit.object["rms"]=NumberValue(provenance.fit.rms_px);fit.object["max"]=NumberValue(provenance.fit.max_px);
        Member(Member(calibration,"fitResidualPixels"),"CAM-B")=std::move(fit);
    }
    auto& rig=Member(calibration,"rigMeasurements");
    Member(rig,"baselineMm")=NullValue();Member(rig,"overlapMm")=NullValue();
    Member(Member(rig,"cameraToDocumentMm"),"CAM-B")=NullValue();
    auto text=Dump(tree);
    if(text.size()>kMaximumFixedCompositeProfileBytes)Reject("the new profile is too large");
    // The readers take it: a calibrated draft.
    try{
        const auto parsed=RigProfileV2::Parse(text);
        if(parsed.IsApproved() || !parsed.IsCalibrated())Reject("the new profile is not a calibrated draft");
    }catch(const std::invalid_argument& e){
        if(std::string_view(e.what()).starts_with(kPrefix))throw;
        Reject(std::string("the new profile does not pass the rig profile reader: ")+e.what());
    }
    return text;
}

ProfileFit FitInCameraPixels(const content_registration::RegistrationResult& estimate,const render::OutputRaster& raster,const render::CameraProjection& camera_b_after){
    ProfileFit fit;
    const auto map=render::DocumentOutputToCamera(raster,camera_b_after);
    double sum=0;
    for(const auto& o:estimate.diagnostics.observations){
        if(!(o.weight>0) || !std::isfinite(o.residual_px))continue;
        Point right{},left{},down{},up{};
        try{
            if(!map({o.x+0.5,o.y},right) || !map({o.x-0.5,o.y},left) || !map({o.x,o.y+0.5},down) || !map({o.x,o.y-0.5},up))continue;
        }catch(const std::invalid_argument&){continue;}
        // The columns of the Jacobian of the output-to-camera mapping (camera pixels per output pixel).
        const double jxx=right.x-left.x,jyx=right.y-left.y,jxy=down.x-up.x,jyy=down.y-up.y;
        double scale;
        const double n=std::hypot(o.normal.x,o.normal.y);
        if(o.one_directional && n>0){
            const double nx=o.normal.x/n,ny=o.normal.y/n;
            scale=std::hypot(jxx*nx+jxy*ny,jyx*nx+jyy*ny);
        }else scale=std::sqrt(std::abs(jxx*jyy-jxy*jyx));
        const double value=o.residual_px*scale;
        if(!std::isfinite(value))continue;
        sum+=value*value;fit.max_px=std::max(fit.max_px,value);++fit.points;
    }
    if(fit.points)fit.rms_px=std::sqrt(sum/fit.points);
    return fit;
}

// ===== The raster ============================================================================================================
namespace {
// ---- The rows that camera B keeps seeing (RasterPlacement::follow_camera_b) ----
// The outermost covered integer from `inside` (a covered one) towards `direction`, within [low,high], taking the covered positions around
// `inside` to be one run: the step doubles until a position is not covered, then the integers in between are bisected.
template<class Covers>
long long OutermostCovered(const Covers& covers,long long inside,int direction,long long low,long long high){
    long long good=inside,step=1;
    for(;;){
        long long x=good+direction*step;
        if(x<low)x=low;else if(x>high)x=high;
        if(x==good)return good;
        if(covers(x)){good=x;step*=2;continue;}
        long long bad=x;
        while(std::llabs(bad-good)>1){
            const long long middle=good+(bad-good)/2;
            (covers(middle)?good:bad)=middle;
        }
        return good;
    }
}
struct RowSpan {long long first{},last{};};   // rows first..last, both included

// On each row of the raster, the run [first,end) of columns that A and B both cover: the one that holds the first covered column found
// (the previous row's column, then every 8th from the left), walked to both ends. A row on which none is found is not `ok`.
struct OverlapRuns {std::vector<bool> ok;std::vector<long long> first,end;};
OverlapRuns OverlapOfRows(const render::OutputToCamera& a,const render::OutputToCamera& b,std::uint32_t width,std::uint32_t height){
    constexpr long long kSeedStep=8;
    OverlapRuns runs;runs.ok.assign(height,false);runs.first.assign(height,0);runs.end.assign(height,0);
    const long long last_column=static_cast<long long>(width)-1;
    long long hint=-1;
    for(std::uint32_t y=0;y<height;++y){
        const double row=static_cast<double>(y);
        const auto both=[&](long long x){return Covered(b,static_cast<double>(x),row) && Covered(a,static_cast<double>(x),row);};
        long long seed=-1;
        if(hint>=0 && hint<=last_column && both(hint))seed=hint;
        for(long long x=0;x<=last_column && seed<0;x+=kSeedStep)if(both(x))seed=x;
        if(seed<0)continue;
        hint=seed;
        runs.first[y]=OutermostCovered(both,seed,-1,0,last_column);
        runs.end[y]=OutermostCovered(both,seed,+1,0,last_column)+1;
        runs.ok[y]=true;
    }
    return runs;
}

// The rows of `span` in which camera B covers `column` at every offset of the range around `pose`: for each offset, the run of rows around
// the middle row of the raster (the covered rows of a column are one run), and the rows common to all of them. nullopt when an offset
// does not cover the column at the middle row. Throws std::invalid_argument when a mapping cannot be made (a paper surface that is not
// below both cameras).
std::optional<RowSpan> RowsCoveredOverRange(const render::OutputRaster& raster,const render::CameraProjection& camera_a,const render::CameraProjection& camera_b,
    const PoseModel& model_b,const PoseParameters& pose,const std::vector<CreationOffsetV3>& offsets,std::uint32_t seam_column,double column,RowSpan span){
    const long long middle=(static_cast<long long>(raster.height_pixels)-1)/2;
    for(const auto& offset:offsets){
        RegisteredMapping mapping;
        mapping.pose=CreationOffsetPoseV3(pose,offset);mapping.surface=CreationOffsetSurfaceV3(offset);
        const auto map=RegisteredDocumentOutputToCamera(raster,camera_a,camera_b,model_b,mapping,seam_column);
        const auto covers=[&](long long y){return Covered(map,column,static_cast<double>(y));};
        if(middle<span.first || middle>span.last || !covers(middle))return std::nullopt;
        span.first=OutermostCovered(covers,middle,-1,span.first,middle);
        span.last=OutermostCovered(covers,middle,+1,middle,span.last);
    }
    return span;
}

// Whether, on every row of the raster, A covers the seam column and half the blend width beyond it and B covers the seam column, at the
// base pose and at the two ends of every axis of the range: what the creation check refuses by name when it does not hold.
bool SeamColumnCovered(const render::OutputRaster& raster,const render::CameraProjection& camera_a,const render::CameraProjection& camera_b,const PoseModel& model_b,
    const std::vector<CreationOffsetV3>& offsets,std::uint32_t seam_column,double half){
    const auto map_a=render::DocumentOutputToCamera(raster,camera_a);
    for(const auto& offset:offsets){
        RegisteredMapping mapping;
        mapping.pose=CreationOffsetPoseV3(PoseParameters{},offset);mapping.surface=CreationOffsetSurfaceV3(offset);
        const auto map_b=RegisteredDocumentOutputToCamera(raster,camera_a,camera_b,model_b,mapping,seam_column);
        for(std::uint32_t y=0;y<raster.height_pixels;++y){
            const double row=static_cast<double>(y),seam=static_cast<double>(seam_column);
            if(!(Covered(map_b,seam,row) && Covered(map_a,seam,row) && Covered(map_a,seam+half,row)))return false;
        }
    }
    return true;
}

// The cap on the paper lift in output pixels that the creation check holds the seam columns against (0 without layer 2).
double LiftCapPx(const FixedCompositeConditionV3& active,const FixedCompositeProfileBinding& parent,const render::DocumentRenderParameters& moved){
    if(!active.registration.parallax)return 0.0;
    auto condition=active;condition.base_pose=PoseParameters{};
    auto binding=parent;binding.parameters=moved;
    const auto cap=active.registration.parallax->max_lift_mm*BaselineGeometryOfCondition(condition,binding).k_px_per_mm;
    if(!std::isfinite(cap))throw std::invalid_argument("the lift cap is not finite");
    return cap;
}

// ---- The right edge over the rows that are kept, by B's sides alone ----
// The same doubling and bisection as EdgeSearch, over a predicate: the edge of the covered run that holds x0, in `direction`, or `limit`.
template<class Covers>
double EdgeOfRun(const Covers& covers,double x0,double direction,double limit){
    double inside=x0,outside=x0,step=1;
    for(;;){
        const double x=x0+direction*step;
        if((direction<0 && x<limit) || (direction>0 && x>limit))return limit;
        if(!covers(x)){outside=x;break;}
        inside=x;step*=2;
    }
    for(int i=0;i<kBisections;++i){
        const double mid=(inside+outside)/2;
        if(covers(mid))inside=mid;else outside=mid;
    }
    return inside;
}
// Whether the point is between the two sides of the camera's sensor that run across the rows of the drawing: the stored x only (the
// stored y is not looked at). With the two mountings of the rig (normal and a half turn) the stored x runs along the drawing's x, so the
// run of a row under this rule ends at B's left and right sides, never where B's upper or lower side crosses the row. A mounting whose
// stored x runs along the drawing's y (a camera turned a quarter) would need the other side; the callers check on the middle row, for the matrix
// before and for the matrix after, that this rule finds the end of the whole cover, and use the whole cover when it does not.
bool CoveredAcross(const render::OutputToCamera& map,double x,double y){
    Point raw{};
    try{if(!map({x,y},raw))return false;}
    catch(const std::invalid_argument&){return false;}
    if(!std::isfinite(raw.x) || !std::isfinite(raw.y))return false;
    return raw.x>=0.0 && raw.x<static_cast<double>(kD810SensorWidthPixels);
}
// The right end of B's run on a row by its sides alone. The run is looked for from the position that RunOfRow starts from (a position B
// covers by the whole rule), so that on a row whose run ends at B's right side the end is RunOfRow's, to the bit; on a row that B does
// not cover at all, from the first position between its sides.
std::optional<double> RightSideOfRow(const render::OutputToCamera& map,double y){
    auto start=FindCovered(map,y,0.0);
    for(double x=0;!start && x<kScanLimitPx;x+=kScanStepPx)if(CoveredAcross(map,x,y))start=x;
    if(!start)return std::nullopt;
    return EdgeOfRun([&](double x){return CoveredAcross(map,x,y);},*start,+1,kScanLimitPx);
}

// ---- How many rows the move of B allows to give up (the owner's decision: the height shrinks by what B moved up or down, no more) ----
// The upper and the lower end, in rows of the raster (fractional), of the run of rows in which the camera covers `column`, from the middle row
// outwards and up to one raster height beyond the raster on each side (the rows given up cannot be more than the raster's height, so what lies
// further does not change the answer; it is not a line). nullopt when the middle row is not covered.
struct ColumnEnds {double top{},bottom{};};
std::optional<ColumnEnds> EndsOnColumn(const render::OutputToCamera& map,double column,std::uint32_t height){
    const double middle=static_cast<double>((static_cast<long long>(height)-1)/2);
    const auto covers=[&](double y){return Covered(map,column,y);};
    if(!covers(middle))return std::nullopt;
    const double h=static_cast<double>(height);
    return ColumnEnds{EdgeOfRun(covers,middle,-1,-h),EdgeOfRun(covers,middle,+1,h-1.0+h)};
}
// The rows that may be given up at the top and at the bottom: how far B's upper and lower ends on the seam column moved between the parent
// (its placement, its seam column) and `pose` (the leftmost column the new seam can take, `seam_column`), at the pose itself and not at the
// vertices of the range around it, in whole rows rounded down. A turn of B moves its ends on the seam column too; that is counted as a move up
// or down. nullopt when an end cannot be found: then nothing is given up.
struct RowsAllowed {long long top{},bottom{};};
std::optional<RowsAllowed> RowsAllowedByTheMove(const FixedCompositeConditionV3& active,const FixedCompositeProfileBinding& parent,const PoseParameters& pose,
    double seam_column){
    const auto& old=active.raster;
    const PoseModel model_b(parent.parameters.camera_b);
    const auto before=EndsOnColumn(PoseCorrectedDocumentOutputToCamera(old,parent.parameters.camera_b,model_b,ReferencePose(active)),static_cast<double>(active.seam.column),
        old.height_pixels);
    const auto after=EndsOnColumn(PoseCorrectedDocumentOutputToCamera(old,parent.parameters.camera_b,model_b,pose),seam_column,old.height_pixels);
    if(!before || !after)return std::nullopt;
    const auto rows=[](double moved){return static_cast<long long>(std::floor(std::max(0.0,moved)));};
    return RowsAllowed{rows(after->top-before->top),rows(before->bottom-after->bottom)};
}

// The rows of the raster to keep when camera B has moved by `pose`, and how far the right edge then moves (pixels). nullopt when no row is
// to be given up: the raster that the right edge alone gives stands (the check's own conditions hold on it, or B did not move up or down
// at the seam, or the rows cannot be chosen); the caller then goes on with it and the later steps decide.
//
// The rows are first those that the creation check will hold, as far as its range reaches: the rows in which B covers the columns that the
// seam and half the blend width (and the lift cap) can reach, at every vertex of the check's range around the new profile, and, when A does
// not cover the new raster's last column on every one of them, the rows in which B covers that column at every vertex without the paper
// surface. The vertices reach further than the check holds B (the check holds the disc, the vertices are the octagon around it, and it
// counts them only where its linear prediction fails), so these rows can be fewer than the check needs: the rows given up are then brought
// back to what B's move allows (RowsAllowedByTheMove). The check decides last.
//
// `ends` is the raster that the right edge alone gives, when it has a width: gate 1 looks at it. The rows are chosen on the raster in force,
// whose columns do not depend on how far B's right edge has moved. The seam column of the new raster lies between `low` and `high`: the
// middle of the band of the rows that have an overlap, taken over all of them (it cannot be further left) and over the rows that keep B at
// the column on its left (it cannot be further right).
struct RowsKept {RowSpan rows;std::int64_t right_move{};};
std::optional<RowsKept> RowsBKeeps(const FixedCompositeConditionV3& active,const FixedCompositeProfileBinding& parent,const PoseParameters& pose,
    const std::optional<render::OutputRaster>& ends,SeamPlacement seam_placement){
    const auto& old=active.raster;
    const std::uint32_t height=old.height_pixels,width=old.width_pixels;
    const long long last_row=static_cast<long long>(height)-1;
    const auto& camera_a=parent.parameters.camera_a;
    auto moved_b=parent.parameters.camera_b;
    moved_b.document_to_image=PoseModel(parent.parameters.camera_b).CameraHomography(pose);
    const PoseModel model_moved(moved_b);
    const double half=static_cast<double>((kSeamBlendDesign.width_pixels+1)/2-1);
    const auto clamp_column=[&](long long column){return static_cast<std::uint32_t>(std::clamp<long long>(column,0,static_cast<long long>(width)-1));};
    const bool keep_seam=seam_placement==SeamPlacement::keep_previous;
    const auto cap=LiftCapPx(active,parent,render::DocumentRenderParameters(ends?*ends:old,camera_a,moved_b,parent.parameters.layout,parent.parameters.resampling));

    // Gate 1: when the check's own named conditions hold on the raster that the right edge alone gives, nothing is given up. Its seam column
    // is the one the candidate and the check take (the middle of the band, or the previous column); without a band on every row the gate is
    // passed over (the check, which takes the band at the base pose, would refuse that raster).
    if(ends){
        std::optional<std::uint32_t> column;
        if(keep_seam)column=active.seam.column;
        else{
            try{column=FixedCompositeProvisionalSeamColumn(render::DocumentRenderParameters(*ends,camera_a,moved_b,parent.parameters.layout,parent.parameters.resampling));}
            catch(const std::invalid_argument&){column.reset();}
        }
        auto points=CreationRangeAxisEndsV3(active);
        points.insert(points.begin(),CreationOffsetV3{});
        if(column && *column<ends->width_pixels && SeamColumnCovered(*ends,camera_a,moved_b,model_moved,points,*column,half))return std::nullopt;
    }

    // The overlap of A and B on every row of the raster in force: the smallest of the run's ends over the rows that have one.
    const auto runs=OverlapOfRows(render::DocumentOutputToCamera(old,camera_a),render::DocumentOutputToCamera(old,moved_b),width,height);
    bool any_row=false;
    long long smallest_first=std::numeric_limits<long long>::max(),smallest_end=std::numeric_limits<long long>::max();
    for(std::uint32_t y=0;y<height;++y){
        if(!runs.ok[y])continue;
        any_row=true;
        smallest_first=std::min(smallest_first,runs.first[y]);smallest_end=std::min(smallest_end,runs.end[y]);
    }
    if(!any_row)return std::nullopt;
    const auto vertices=CreationRangeVerticesV3(active,true);
    const long long low=keep_seam?static_cast<long long>(active.seam.column):(smallest_first+smallest_end)/2;
    const double column_left=static_cast<double>(low)-half-cap;

    auto rows=RowsCoveredOverRange(old,camera_a,moved_b,model_moved,PoseParameters{},vertices,clamp_column(low),column_left,RowSpan{0,last_row});
    if(!rows)return std::nullopt;
    // The rows that have an overlap, around the middle row (a row without one cannot be in a raster that has a band).
    {
        const long long middle=last_row/2;
        if(!runs.ok[static_cast<std::size_t>(middle)])return std::nullopt;
        long long first=middle,last=middle;
        while(first>rows->first && runs.ok[static_cast<std::size_t>(first-1)])--first;
        while(last<rows->last && runs.ok[static_cast<std::size_t>(last+1)])++last;
        rows=RowSpan{first,last};
    }
    long long high=low;
    if(!keep_seam){
        long long largest_first_kept=0,largest_end_kept=0;
        for(long long y=rows->first;y<=rows->last;++y){
            largest_first_kept=std::max(largest_first_kept,runs.first[static_cast<std::size_t>(y)]);
            largest_end_kept=std::max(largest_end_kept,runs.end[static_cast<std::size_t>(y)]);
        }
        high=(largest_first_kept+largest_end_kept)/2;
    }
    const double column_right=static_cast<double>(high)+half+cap;
    rows=RowsCoveredOverRange(old,camera_a,moved_b,model_moved,PoseParameters{},vertices,clamp_column(high),column_right,*rows);
    if(!rows)return std::nullopt;

    // The right edge follows B's right side over the rows that are kept, by B's sides alone: where B's turned upper or lower side crosses a row
    // it does not decide the row's right edge. That this rule finds B's right side is made sure on the middle row at the parent's placement,
    // where the run of the whole cover ends at B's right side; when it does not (a mounting whose stored x is not the drawing's x), nothing is
    // given up.
    const PoseModel model_b(parent.parameters.camera_b);
    const auto map_before=PoseCorrectedDocumentOutputToCamera(old,parent.parameters.camera_b,model_b,ReferencePose(active));
    const auto map_after=PoseCorrectedDocumentOutputToCamera(old,parent.parameters.camera_b,model_b,pose);
    {
        const double middle=static_cast<double>(last_row/2);
        const auto whole=RunOfRow(map_before,middle);
        const auto side=RightSideOfRow(map_before,middle);
        if(!whole || !side || whole->right!=*side)return std::nullopt;
    }
    std::vector<double> side_before(height,std::numeric_limits<double>::quiet_NaN()),side_after=side_before;
    const auto right_move=[&](const RowSpan& span)->std::optional<std::int64_t>{
        double smallest_before=std::numeric_limits<double>::infinity(),smallest_after=smallest_before;
        for(long long y=span.first;y<=span.last;++y){
            const auto k=static_cast<std::size_t>(y);
            if(std::isnan(side_before[k]))side_before[k]=RightSideOfRow(map_before,static_cast<double>(y)).value_or(std::numeric_limits<double>::infinity());
            if(std::isnan(side_after[k]))side_after[k]=RightSideOfRow(map_after,static_cast<double>(y)).value_or(std::numeric_limits<double>::infinity());
            smallest_before=std::min(smallest_before,side_before[k]);smallest_after=std::min(smallest_after,side_after[k]);
        }
        if(!std::isfinite(smallest_before) || !std::isfinite(smallest_after))return std::nullopt;
        return static_cast<std::int64_t>(std::llround(smallest_after-smallest_before));
    };

    // The check's other condition: the last column of the new raster is covered by A or by B over the range of poses (the paper surface is not
    // part of it). A does not move; when A does not cover that column on every row that is kept, B has to, on the rows that are kept. The last
    // column is the new raster's, from the right edge over these rows; it is not looked for again after the rows are narrowed by it (once: a
    // raster on which this still fails is the check's to refuse).
    {
        const auto first_move=right_move(*rows);
        if(!first_move)return std::nullopt;
        const double last_column=static_cast<double>(static_cast<std::int64_t>(width)+*first_move)-1.0;
        const auto map_a=render::DocumentOutputToCamera(old,camera_a);
        bool a_covers_all=true;
        for(long long y=rows->first;y<=rows->last && a_covers_all;++y)a_covers_all=Covered(map_a,last_column,static_cast<double>(y));
        // When B does not cover that column even on the middle row at every vertex (the right edge is near B's right side, and the vertices
        // reach further than the check holds B), no row can be chosen by it: the rows are left as they are and the check decides.
        if(!a_covers_all){
            if(const auto by_last=RowsCoveredOverRange(old,camera_a,moved_b,model_moved,PoseParameters{},CreationRangeVerticesV3(active,false),clamp_column(high),last_column,*rows))
                rows=by_last;
        }
    }

    // No more is given up than B's move allows: the rows are brought back outwards to that.
    const auto allowed=RowsAllowedByTheMove(active,parent,pose,static_cast<double>(low));
    if(!allowed)return std::nullopt;
    const RowSpan kept{std::min(rows->first,allowed->top),std::max(rows->last,last_row-allowed->bottom)};
    if(kept.first==0 && kept.last==last_row)return std::nullopt;
    const auto move=right_move(kept);
    if(!move)return std::nullopt;
    return RowsKept{kept,*move};
}

// The raster of the active one with only the rows first..last: the top edge moves down and the bottom edge up to a whole micrometre
// that is not outside the rows (the ceiling of the top, the floor of the bottom), and the height is the exact ceiling of the new extent.
render::OutputRaster RasterOfRows(const render::OutputRaster& old,const RowSpan& rows){
    const std::int64_t dpi=old.dpi;
    const auto& r=old.region_um;
    const std::int64_t top=r.top+(rows.first*25400+dpi-1)/dpi;
    const std::int64_t bottom=std::min(r.bottom,r.top+((rows.last+1)*25400)/dpi);
    if(!(bottom>top))throw RecalibrationRefused(Refusal::band_uncovered,"no row of the raster is left to camera B","all-rows");
    const auto height=static_cast<std::uint32_t>(((bottom-top)*dpi+25399)/25400);
    render::OutputRaster out(render::DocumentRegionUm{r.left,top,r.right,bottom},old.dpi,old.width_pixels,height);
    try{render::ValidateOutputRaster(out);}
    catch(const std::invalid_argument& e){throw RecalibrationRefused(Refusal::raster_too_large,e.what());}
    return out;
}
}

render::OutputRaster ProposeRaster(const FixedCompositeConditionV3& active,const FixedCompositeProfileBinding& parent,const PoseParameters& p_hat,RasterPlacement placement,
    SeamPlacement seam){
    const auto& old=active.raster;
    if(placement==RasterPlacement::keep)return old;
    const PoseModel model_b(parent.parameters.camera_b);
    const auto map_old=PoseCorrectedDocumentOutputToCamera(old,parent.parameters.camera_b,model_b,ReferencePose(active));
    const auto map_new=PoseCorrectedDocumentOutputToCamera(old,parent.parameters.camera_b,model_b,p_hat);
    // The right edge of B's cover on each row; the smallest over the rows is what the raster's right edge follows. Where B's sides alone can
    // be told (RightSideOfRow agrees with the whole cover on the middle row at the parent's placement), the right edge follows B's right side,
    // so that a turned upper or lower side of B crossing a row does not narrow the raster; on a row whose cover ends at B's right side the
    // two are the same number, so a raster that B's sides end on every row (a move along the baseline) is what it was, to the bit.
    double smallest_old=std::numeric_limits<double>::infinity(),smallest_new=smallest_old;
    double side_old=smallest_old,side_new=smallest_old;
    const double middle=static_cast<double>((static_cast<long long>(old.height_pixels)-1)/2);
    const auto whole_middle=RunOfRow(map_old,middle);
    const auto side_middle=RightSideOfRow(map_old,middle);
    const bool by_sides=whole_middle && side_middle && whole_middle->right==*side_middle;
    for(std::uint32_t y=0;y<old.height_pixels;++y){
        const double row=static_cast<double>(y);
        if(const auto run=RunOfRow(map_old,row))smallest_old=std::min(smallest_old,run->right);
        if(const auto run=RunOfRow(map_new,row))smallest_new=std::min(smallest_new,run->right);
        if(by_sides){
            if(const auto side=RightSideOfRow(map_old,row))side_old=std::min(side_old,*side);
            if(const auto side=RightSideOfRow(map_new,row))side_new=std::min(side_new,*side);
        }
    }
    if(!std::isfinite(smallest_old))Reject("camera B covers no row of the active raster at the active base pose");
    if(!std::isfinite(smallest_new))throw RecalibrationRefused(Refusal::band_uncovered,"camera B covers no row of the raster at the estimated pose","all-rows");
    const bool sides_found=by_sides && std::isfinite(side_old) && std::isfinite(side_new);
    const auto delta=static_cast<std::int64_t>(std::llround(sides_found?side_new-side_old:smallest_new-smallest_old));
    // The raster that follows the right edge alone; it is refused (a width that is gone or over the limit) after the rows have been looked at.
    std::optional<render::OutputRaster> by_width;
    std::optional<RecalibrationRefused> refused;
    try{by_width=delta==0?old:RasterWithWidth(old,static_cast<std::int64_t>(old.width_pixels)+delta);}
    catch(const RecalibrationRefused& e){refused=e;}

    // The rows that B no longer sees at the top or the bottom are given up, as far as B's move allows; the right edge then follows B's right
    // side over the rows that are kept.
    std::optional<RowsKept> kept;
    try{kept=RowsBKeeps(active,parent,p_hat,by_width,seam);}
    catch(const std::invalid_argument&){kept.reset();}   // a mapping that cannot be made on the way: nothing is given up
    if(kept){
        const auto shorter=RasterOfRows(old,kept->rows);
        if(kept->right_move==0)return shorter;
        return RasterWithWidth(shorter,static_cast<std::int64_t>(shorter.width_pixels)+kept->right_move);
    }
    if(refused)throw *refused;
    return *by_width;
}

// ===== The estimate's record =================================================================================================
namespace {
std::string EstimateRecord(const Inputs& in,const ParentFacts& facts,const WideStart& wide,const content_registration::RegistrationResult& estimate,
    const PoseParameters& p_hat,const ProfileFit& fit,const std::string& profile_fingerprint){
    const auto& c=in.active;const auto& d=estimate.diagnostics;
    const auto& env=c.registration.envelope;
    // The prior that pulls the directions the band cannot see towards the base pose: factor x the envelope of each component.
    const double f=in.design.prior_sigma_factor;
    const PoseParameters prior{f*env.tilt_deg,f*env.tilt_deg,f*env.rotation_deg,f*env.position_mm,f*env.position_mm,f*env.height_percent};
    // The roles are the aliases of the bodies on the left and on the right; each original's hash is written under its own body's alias, in alias order.
    const auto placement=PlacementOfCondition(c);
    const auto originals=AliasValuesOfSlots(placement,std::array<std::string,2>{in.original_a_sha256,in.original_b_sha256});
    std::string s="{\"schema\":"+Quoted(std::string(kEstimateRecordSchema))+",\"pairId\":"+Quoted(in.pair_id)+",\"measuredAt\":"+Quoted(in.measured_at_utc)+
        ",\"referenceCamera\":"+Quoted(std::string(AliasAt(placement,RigSide::left)))+",\"targetCamera\":"+Quoted(std::string(AliasAt(placement,RigSide::right)))+
        ",\"originalSha256\":{"+Quoted(std::string(RigBodyAlias(originals[0].body)))+":"+Quoted(originals[0].value)+","+
        Quoted(std::string(RigBodyAlias(originals[1].body)))+":"+Quoted(originals[1].value)+"}"
        ",\"parent\":{\"revisionSequence\":"+std::to_string(c.revision.sequence)+",\"revisionSha256\":"+Quoted(in.active_sha256)+
        ",\"profileFileSha256\":"+Quoted(c.source.profile_file_sha256)+",\"profileFingerprintSha256\":"+Quoted(profile_fingerprint)+
        ",\"profileProvenanceId\":"+Quoted(facts.provenance_id)+",\"profileToolId\":"+Quoted(facts.tool_id)+
        ",\"reanchoredBefore\":"+(facts.tool_id==kToolId?"true":"false")+"}"
        ",\"mountOrientation\":"+Quoted(MountOrientationName(c.orientation))+
        ",\"wideSearch\":{\"tilesAgreed\":"+std::to_string(wide.tiles_agreed)+",\"correspondences\":"+std::to_string(wide.correspondences)+
        ",\"txMm\":"+Num(wide.pose.tx_mm)+",\"tyMm\":"+Num(wide.pose.ty_mm)+",\"rzDeg\":"+Num(wide.pose.rz_deg)+
        ",\"residualRmsMm\":"+Num(wide.residual_rms_mm)+",\"residualMaxMm\":"+Num(wide.residual_max_mm)+"}"
        ",\"estimate\":{\"state\":"+Quoted(std::string(content_registration::RegistrationStateCode(estimate.state)))+",\"reasons\":"+StringsJson(estimate.reasons)+
        ",\"pose\":"+PoseJson(p_hat)+",\"poseSigma\":"+PoseJson(estimate.pose_sigma)+",\"priorSigma\":"+PoseJson(prior)+
        ",\"informationConditionNumber\":"+Num(d.information_condition_number)+
        ",\"points\":"+std::to_string(d.points)+",\"inliers\":"+std::to_string(d.inliers)+",\"outerIterations\":"+std::to_string(d.outer_iterations)+
        ",\"uniqueBlocks\":"+std::to_string(d.unique_blocks)+",\"anchorBlocks\":"+std::to_string(d.anchor_blocks)+
        ",\"residualRmsPx\":"+Num(d.residual.rms)+",\"residualP95Px\":"+Num(d.residual.p95)+
        ",\"secondStart\":"+Quoted(std::string(content_registration::SecondStartCode(d.second_start)))+
        ",\"targetResidualPx\":{\"rms\":"+Num(fit.rms_px)+",\"max\":"+Num(fit.max_px)+",\"points\":"+std::to_string(fit.points)+"}}}";
    return s;
}

// ===== The candidate's geometry =============================================================================================
struct Plan {
    std::string profile_bytes,profile_name;
    render::OutputRaster raster;
    std::uint32_t seam_column{};
    FixedSeamOrigin seam_origin{FixedSeamOrigin::band_center_provisional};
    render::DocumentRenderParameters parameters;
};

void FillMotion(Display& display,const Inputs& in,const FixedCompositeProfileBinding& parent,const PoseParameters& p_hat){
    const auto& active=in.active;
    const auto reference=ReferencePose(active);
    display.previous_outside_envelope=BasePoseOutsideEnvelope(active);
    display.motion=content_registration::OutputFrameOf(parent.parameters.camera_a,parent.parameters.camera_b,active.raster,active.seam.column,reference,p_hat,
        content_registration::SurfacePlane{});
    display.pose=content_registration::DisplayOf(Minus(p_hat,reference),PoseModel(parent.parameters.camera_b));
    display.pose.output_frame=display.motion;
    display.has_motion=true;
}
void FillPrevious(Display& display,const FixedCompositeConditionV3& active){
    const auto& r=active.raster;
    const double pitch=25.4/r.dpi,left=static_cast<double>(r.region_um.left)/1000.0;
    display.seam_column_previous=active.seam.column;
    display.seam_x_previous_mm=left+(static_cast<double>(active.seam.column)+0.5)*pitch;
    display.width_previous_px=r.width_pixels;display.height_previous_px=r.height_pixels;
    display.right_previous_mm=static_cast<double>(r.region_um.right)/1000.0;
    display.top_previous_mm=static_cast<double>(r.region_um.top)/1000.0;display.bottom_previous_mm=static_cast<double>(r.region_um.bottom)/1000.0;
}
// Where the wide search saw B against A, as the drawing shows it. It is a hint for the screen and the report: when the frame cannot be
// worked out the hint is left out and the refusal stands.
void FillStartMotion(Display& display,const Inputs& in,const FixedCompositeProfileBinding& parent,const PoseParameters& p0){
    const auto& active=in.active;
    try{
        display.start_motion=content_registration::OutputFrameOf(parent.parameters.camera_a,parent.parameters.camera_b,active.raster,active.seam.column,
            ReferencePose(active),p0,content_registration::SurfacePlane{});
        display.has_start_motion=true;
        display.previous_outside_envelope=BasePoseOutsideEnvelope(active);
    }catch(const std::invalid_argument&){display.has_start_motion=false;}
}
void FillNew(Display& display,const Plan& plan){
    const auto& r=plan.raster;
    const double pitch=25.4/r.dpi,left=static_cast<double>(r.region_um.left)/1000.0;
    display.seam_column_new=plan.seam_column;
    display.seam_x_new_mm=left+(static_cast<double>(plan.seam_column)+0.5)*pitch;
    display.width_new_px=r.width_pixels;display.height_new_px=r.height_pixels;
    display.right_new_mm=static_cast<double>(r.region_um.right)/1000.0;
    display.top_new_mm=static_cast<double>(r.region_um.top)/1000.0;display.bottom_new_mm=static_cast<double>(r.region_um.bottom)/1000.0;
    display.has_new=true;
    // Overlap and the seam's distance to the photographs' edges, row by row, with the new mapping and the same coverage rule as the check.
    const auto map_a=render::DocumentOutputToCamera(r,plan.parameters.camera_a);
    const auto map_b=render::DocumentOutputToCamera(r,plan.parameters.camera_b);
    const double right_limit=static_cast<double>(r.width_pixels)-1.0;
    double narrowest=std::numeric_limits<double>::infinity();
    double distance_a=std::numeric_limits<double>::infinity(),distance_b=distance_a;
    for(std::uint32_t y=0;y<r.height_pixels;++y){
        const double row=static_cast<double>(y);
        const auto run_a=RunOfRow(map_a,row),run_b=RunOfRow(map_b,row);
        double width=0;
        if(run_a && run_b){
            const double left_edge=std::max(run_b->left,0.0),right_edge=std::min(run_a->right,right_limit);
            width=std::max(0.0,right_edge-left_edge);
        }
        if(width<narrowest){narrowest=width;display.narrowest_overlap_row=y;}
        Point raw_a{},raw_b{},next_a{},next_b{};
        const Point seam{static_cast<double>(plan.seam_column),row};
        // The stored pixel order is the profile's, so which side of a photograph faces the drawing's right depends on the mounting: one
        // output pixel further along the row says which way the stored x runs (a half-turn mounting runs it backwards). A's edge that
        // matters is the one on the drawing's right, B's the one on the drawing's left.
        const double step=seam.x+1.0<=right_limit?1.0:-1.0;
        const Point probe{seam.x+step,row};
        bool ok=false;
        try{ok=map_a(seam,raw_a) && map_b(seam,raw_b) && map_a(probe,next_a) && map_b(probe,next_b);}catch(const std::invalid_argument&){}
        if(ok && Covered(map_a,seam.x,seam.y) && Covered(map_b,seam.x,seam.y)){
            const double run_a_x=(next_a.x-raw_a.x)*step,run_b_x=(next_b.x-raw_b.x)*step;
            const double last=static_cast<double>(kD810SensorWidthPixels)-1.0;
            if(run_a_x!=0 && run_b_x!=0){
                distance_a=std::min(distance_a,run_a_x>0?last-raw_a.x:raw_a.x);
                distance_b=std::min(distance_b,run_b_x>0?raw_b.x:last-raw_b.x);
            }
        }
    }
    if(std::isfinite(narrowest)){display.narrowest_overlap_mm=narrowest*pitch;display.has_overlap=true;}
    if(std::isfinite(distance_a) && std::isfinite(distance_b)){
        display.edge_distance_a_px=distance_a;display.edge_distance_b_px=distance_b;
        display.edge_share_a=distance_a/static_cast<double>(kD810SensorWidthPixels);display.edge_share_b=distance_b/static_cast<double>(kD810SensorWidthPixels);
        display.has_edge_distance=true;
    }
}

// The raster held inside the sheet that the profile describes. A camera that sits further out than at the calibration before sees past the sheet's right
// edge (or its bottom edge), and the raster that follows it would go beyond the sheet. The columns and the rows beyond the sheet are given up; the left and
// the top edge stay. Nothing is refused for it: an output region stays inside the sheet, and the calibration is still made (#468).
// `parent`: the raster of the revision before. Where that one already ends beyond the sheet (a range decided anew, #470), its own edge is the
// line: what the revision before held is not given up. With a parent inside the sheet the line is the sheet's edge, as before.
// `cut_right_mm`, `cut_bottom_mm`: how much was given up at each edge (zero when nothing was).
render::OutputRaster RasterInsideSheet(const render::OutputRaster& raster,const render::OutputRaster& parent,const ParentFacts& facts,double& cut_right_mm,
    double& cut_bottom_mm){
    cut_right_mm=cut_bottom_mm=0.0;
    const auto dpi=static_cast<std::int64_t>(raster.dpi);
    const auto sheet_right_um=std::max(static_cast<std::int64_t>(std::floor(facts.sheet_width_mm*1000.0)),parent.region_um.right);
    const auto sheet_bottom_um=std::max(static_cast<std::int64_t>(std::floor(facts.sheet_height_mm*1000.0)),parent.region_um.bottom);
    auto out=raster;
    if(out.region_um.bottom>sheet_bottom_um){
        // The rows whose bottom edge is inside the sheet.
        const std::int64_t rows=(sheet_bottom_um-out.region_um.top)*dpi/25400;
        if(rows<1)throw RecalibrationRefused(Refusal::range_collapsed,"no row of the new raster is inside the sheet of the profile","no-height");
        const auto before=out.region_um.bottom;
        out=RasterOfRows(out,RowSpan{0,static_cast<long long>(rows)-1});
        cut_bottom_mm=static_cast<double>(before-out.region_um.bottom)/1000.0;
    }
    if(out.region_um.right>sheet_right_um){
        // The columns whose right edge is inside the sheet (RasterWithWidth refuses a raster that has no width left).
        const std::int64_t width=(sheet_right_um-out.region_um.left)*dpi/25400;
        const auto before=out.region_um.right;
        out=RasterWithWidth(out,width);
        cut_right_mm=static_cast<double>(before-out.region_um.right)/1000.0;
    }
    return out;
}

// The pieces that make the candidate; throws RecalibrationRefused.
Plan MakePlan(const Inputs& in,const FixedCompositeProfileBinding& parent,const ParentFacts& facts,const PoseParameters& p_hat,const Provenance& provenance,
    Display& display){
    const auto& active=in.active;
    const auto raster=[&]{
        try{return RasterInsideSheet(ProposeRaster(active,parent,p_hat,in.raster,in.seam),active.raster,facts,display.sheet_cut_right_mm,display.sheet_cut_bottom_mm);}
        catch(const RecalibrationRefused& e){
            if(e.GetReason()==Refusal::band_uncovered)display.target_cover_shortfall=AllRowsUncovered(active.raster,true);
            throw;
        }
    }();
    display.width_new_px=raster.width_pixels;display.right_new_mm=static_cast<double>(raster.region_um.right)/1000.0;
    Announce(in,Stage::bake);
    std::string profile;
    try{profile=ReanchoredProfileText(in.profile_bytes,p_hat,provenance);}
    catch(const std::invalid_argument& e){throw RecalibrationRefused(Refusal::profile_invalid,e.what());}
    std::optional<render::DocumentRenderParameters> parameters;
    try{parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluationInSides(raster,render::Resampling::bilinear);}
    catch(const std::invalid_argument& e){throw RecalibrationRefused(Refusal::profile_invalid,std::string("the new profile cannot be used over the new raster: ")+e.what());}
    std::uint32_t column;FixedSeamOrigin origin;
    if(in.seam==SeamPlacement::keep_previous){
        column=active.seam.column;origin=FixedSeamOrigin::operator_set;
        if(column>=raster.width_pixels)throw RecalibrationRefused(Refusal::creation_check_failed,"the previous seam column is outside the new raster");
    }else{
        try{column=FixedCompositeProvisionalSeamColumn(*parameters);}
        catch(const std::invalid_argument& e){
            display.target_cover_shortfall=UncoveredRows(render::DocumentOutputToCamera(raster,parameters->camera_a),render::DocumentOutputToCamera(raster,parameters->camera_b),raster,true);
            throw RecalibrationRefused(Refusal::band_uncovered,std::string("the new profile has no overlap band: ")+e.what(),BandReasonOf(display.target_cover_shortfall));
        }
        origin=FixedSeamOrigin::band_center_provisional;
    }
    return Plan{profile,FixedCompositeProfileFileName(in.hash(Bytes(profile))),raster,column,origin,*parameters};
}

Provenance ProvenanceOf(const Inputs& in,const std::string& record_sha256,const ProfileFit& fit){
    return Provenance{"pair-reanchor-"+record_sha256.substr(0,16),in.measured_at_utc,in.original_b_sha256,fit};
}

void BuildFromPose(const Inputs& in,Proposal& out,const PoseParameters& p_hat,const ProfileFit& fit,const std::string& record_text){
    const auto parent=BindFixedCompositeProfileV3(in.active,in.profile_bytes,in.hash);
    const auto facts=FactsOf(in.profile_bytes);
    out.has_pose=true;out.pose=p_hat;out.fit=fit;
    out.estimate_record_text=record_text;out.estimate_record_sha256=in.hash(Bytes(record_text));
    FillPrevious(out.display,in.active);
    FillMotion(out.display,in,parent,p_hat);
    std::optional<Plan> plan;
    try{plan=MakePlan(in,parent,facts,p_hat,ProvenanceOf(in,out.estimate_record_sha256,fit),out.display);}
    catch(const RecalibrationRefused& e){Refuse(out,e.GetReason(),e.what(),e.GetSubReason());return;}
    catch(const std::invalid_argument& e){Refuse(out,Refusal::profile_invalid,e.what());return;}
    FillNew(out.display,*plan);

    Announce(in,Stage::check);
    FixedCompositeV3Request request;
    request.profile_file=plan->profile_name;request.profile_bytes=plan->profile_bytes;request.policy_sha256=in.active.source.policy_sha256;
    request.sequence=in.active.revision.sequence+1;request.parent_sha256=in.active_sha256;
    request.change.kind=FixedCompositeRevisionKind::recalibrated;request.change.report_sha256=out.estimate_record_sha256;request.change.pair_id=in.pair_id;
    request.orientation=in.active.orientation;request.placement=in.active.placement;request.raster=plan->raster;
    request.seam_column=plan->seam_column;request.seam_origin=plan->seam_origin;
    request.registration=in.active.registration;request.seam_gate=in.active.seam_gate;request.revision_rules=in.active.revision_rules;
    CreationCheckDetailsV3 details;
    std::optional<FixedCompositeConditionV3> condition;
    try{
        condition=MakeFixedCompositeConditionV3(request,in.now,in.hash,MakeFixedCompositeCreationCheckV3(&details,CreationCheckOptionsV3{in.layer_two}));
    }catch(const std::invalid_argument& e){
        std::string what=e.what();
        // A profile or a record that the readers refuse is not the check's failure.
        Refuse(out,what.find("creation check")!=std::string::npos || what.find("fixed composite creation v3")!=std::string::npos?Refusal::creation_check_failed:Refusal::profile_invalid,what);
        return;
    }
    std::string text=FormatFixedCompositeConditionV3(*condition)+"\n";
    std::string sha256=in.hash(Bytes(text));
    try{
        auto binding=BindFixedCompositeProfileV3(*condition,plan->profile_bytes,in.hash);
        out.candidate=Candidate{plan->profile_bytes,plan->profile_name,*condition,std::move(text),std::move(sha256),std::move(binding),std::move(details)};
    }catch(const std::invalid_argument& e){Refuse(out,Refusal::profile_invalid,e.what());}
}
}

Proposal ProposeFromPose(const Inputs& in,const PoseParameters& p_hat,const ProfileFit& fit,std::string estimate_record_text){
    ValidateInputs(in,false);
    RequireOnePairPlacement(in);
    Proposal out;
    BuildFromPose(in,out,p_hat,fit,estimate_record_text);
    return out;
}

// ===== The path of the mat (the one-button recalibration) ================================================================================
// The two matrices that the stage of the mat makes are taken to a candidate the way a pose of B is. What is shared with the path above is the parts that take
// a mapping (the rows and the edges of a cover); nothing of that path is changed.
std::array<render::Matrix3,2> CurrentMatricesOf(const FixedCompositeConditionV3& active,const FixedCompositeProfileBinding& parent){
    const PoseModel model_b(parent.parameters.camera_b);
    return {parent.parameters.camera_a.document_to_image,model_b.CameraHomography(ReferencePose(active))};
}

namespace {
bool IsIdentifier(const std::string& id){
    const auto alnum=[](char c){return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9');};
    return !id.empty() && id.size()<=128 && alnum(id.front()) && std::all_of(id.begin(),id.end(),[&](char c){return alnum(c)||c=='.'||c=='_'||c=='-';});
}
JsonValue FitValue(const ProfileFit& fit){
    JsonValue v;v.kind=JsonKind::object;
    v.object["rms"]=NumberValue(fit.rms_px);v.object["max"]=NumberValue(fit.max_px);
    return v;
}
// The order that the profile names is the placement's (2.0.0 for A on the left, 2.1.0 for B on the left). A profile whose order is the top/bottom
// one, which no placement says, keeps it, and so does a profile whose order already names the placement's left body.
void SetCameraOrderFor(JsonValue& tree,const RigPlacement& placement){
    auto& plane=Member(tree,"documentPlane");
    const auto order=StringOf(Member(plane,"cameraOrder"));
    const auto left=LeftBodyOfProfileCameraOrder(order);
    if(!left || *left==BodyAt(placement,RigSide::left))return;
    const auto wanted=ProfileCameraOrderFor(placement);
    Member(plane,"cameraOrder")=StringValue(std::string(wanted));
    Member(tree,"schemaVersion")=StringValue(std::string(*ProfileSchemaVersionFor(wanted)));
}
}

std::string MatProfileText(std::string_view parent_profile_bytes,const std::array<render::Matrix3,2>& document_to_image,const MatProvenance& provenance,
    const RigPlacement& placement){
    using namespace fixed_composite_detail;
    for(const auto& h:document_to_image){
        for(const double v:h)if(!std::isfinite(v))Reject("a matrix of the mat is not finite");
        if(h[8]!=1.0)Reject("a matrix of the mat is not normalised to [2][2] = 1");
    }
    if(!IsUtcTimestamp(provenance.measured_at_utc))Reject("the provenance has a time that is malformed");
    for(const auto& sha:provenance.input_sha256)if(!IsLowerHex64(sha))Reject("the provenance has a hash that is malformed");
    for(const auto& fit:provenance.fit)
        if(!std::isfinite(fit.rms_px) || fit.rms_px<0 || !std::isfinite(fit.max_px) || fit.max_px<0)Reject("the fit residual is not a measure");
    if(!IsIdentifier(provenance.provenance_id))Reject("the provenance identifier is not an identifier");
    auto tree=ParseProfileTree(parent_profile_bytes);
    if(StringOf(Member(tree,"status"))!="draft")Reject("only a draft profile is re-anchored");
    auto& calibration=Member(tree,"calibration");
    if(calibration.kind!=JsonKind::object)Reject("the parent profile is not calibrated");
    // The matrices, the hashes and the residuals come in slots (the reference, then the target) and are written under the alias of the body in
    // that slot. For A on the left this is the keys CAM-A, CAM-B in that order, as before.
    if(!IsValidPlacement(placement))Reject("the placement names one camera on both sides");
    const std::array<std::string,2> names{std::string(AliasAt(placement,RigSide::left)),std::string(AliasAt(placement,RigSide::right))};
    for(std::size_t c=0;c<2;++c){
        auto& projection=Member(Member(Member(tree,"cameras"),names[c].c_str()),"projection");
        if(projection.kind!=JsonKind::object)Reject("the parent profile has no camera "+names[c]);
        Member(projection,"documentToImage")=MatrixValue(document_to_image[c]);
    }
    SetCameraOrderFor(tree,placement);
    Member(tree,"profileId")=NullValue();
    Member(Member(calibration,"tool"),"toolId")=StringValue(std::string(kToolId));
    Member(Member(calibration,"tool"),"version")=StringValue(std::string(kMatToolVersion));
    Member(calibration,"provenanceId")=StringValue(provenance.provenance_id);
    Member(calibration,"measuredAt")=StringValue(provenance.measured_at_utc);
    auto& rig=Member(calibration,"rigMeasurements");
    Member(rig,"baselineMm")=NullValue();Member(rig,"overlapMm")=NullValue();
    for(std::size_t c=0;c<2;++c){
        Member(Member(calibration,"inputSha256"),names[c].c_str())=StringValue(provenance.input_sha256[c]);
        Member(Member(calibration,"fitResidualPixels"),names[c].c_str())=FitValue(provenance.fit[c]);
        Member(Member(rig,"cameraToDocumentMm"),names[c].c_str())=NullValue();
    }
    auto text=Dump(tree);
    if(text.size()>kMaximumFixedCompositeProfileBytes)Reject("the new profile is too large");
    // The readers take it: a calibrated draft.
    try{
        const auto parsed=RigProfileV2::Parse(text);
        if(parsed.IsApproved() || !parsed.IsCalibrated())Reject("the new profile is not a calibrated draft");
    }catch(const std::invalid_argument& e){
        if(std::string_view(e.what()).starts_with(kPrefix))throw;
        Reject(std::string("the new profile does not pass the rig profile reader: ")+e.what());
    }
    return text;
}

std::string ProvisionalProfileText(std::string_view parent_profile_bytes,const std::array<render::Matrix3,2>& document_to_image_by_alias,const RigPlacement& placement){
    for(const auto& h:document_to_image_by_alias){
        for(const double v:h)if(!std::isfinite(v))Reject("a matrix of the provisional profile is not finite");
        if(h[8]!=1.0)Reject("a matrix of the provisional profile is not normalised to [2][2] = 1");
    }
    if(!IsValidPlacement(placement))Reject("the placement names one camera on both sides");
    auto tree=ParseProfileTree(parent_profile_bytes);
    if(StringOf(Member(tree,"status"))!="draft")Reject("only a draft profile is carried to another placement");
    if(Member(tree,"calibration").kind!=JsonKind::object)Reject("the profile is not calibrated");
    for(std::size_t c=0;c<2;++c){
        const std::string alias(RigBodyAlias(RigBodyAtRegisteredIndex(c)));
        auto& projection=Member(Member(Member(tree,"cameras"),alias.c_str()),"projection");
        if(projection.kind!=JsonKind::object)Reject("the profile has no camera "+alias);
        Member(projection,"documentToImage")=MatrixValue(document_to_image_by_alias[c]);
    }
    SetCameraOrderFor(tree,placement);
    auto text=Dump(tree);
    if(text.size()>kMaximumFixedCompositeProfileBytes)Reject("the provisional profile is too large");
    try{
        const auto parsed=RigProfileV2::Parse(text);
        if(parsed.IsApproved() || !parsed.IsCalibrated())Reject("the provisional profile is not a calibrated draft");
        if(parsed.CameraBLeft()!=(BodyAt(placement,RigSide::left)==RigBody::cam_b))Reject("the provisional profile does not name the placement's order");
    }catch(const std::invalid_argument& e){
        if(std::string_view(e.what()).starts_with(kPrefix))throw;
        Reject(std::string("the provisional profile does not pass the rig profile reader: ")+e.what());
    }
    return text;
}

// ---- The raster for two cameras that both have a new matrix ----
namespace {
// How many rows of the raster may be given up at the top and at the bottom for what the cover of one camera did on a column: how far its upper and its lower
// end moved on the seam column (the active revision's column before, the leftmost column that the new seam can take after), in whole rows rounded down.
// nullopt when an end cannot be found.
std::optional<RowsAllowed> RowsAllowedByTheMoveOfOne(const render::OutputRaster& old,const render::CameraProjection& before,const render::CameraProjection& after,
    double column_before,double column_after){
    const auto ends_before=EndsOnColumn(render::DocumentOutputToCamera(old,before),column_before,old.height_pixels);
    const auto ends_after=EndsOnColumn(render::DocumentOutputToCamera(old,after),column_after,old.height_pixels);
    if(!ends_before || !ends_after)return std::nullopt;
    const auto rows=[](double moved){return static_cast<long long>(std::floor(std::max(0.0,moved)));};
    return RowsAllowed{rows(ends_after->top-ends_before->top),rows(ends_before->bottom-ends_after->bottom)};
}
struct AllowedByCamera {RowsAllowed a,b;};
std::optional<AllowedByCamera> RowsAllowedByTheMoveOfBoth(const render::OutputRaster& old,const render::CameraProjection& a_before,const render::CameraProjection& a_after,
    const render::CameraProjection& b_before,const render::CameraProjection& b_after,double column_before,double column_after){
    const auto a=RowsAllowedByTheMoveOfOne(old,a_before,a_after,column_before,column_after);
    const auto b=RowsAllowedByTheMoveOfOne(old,b_before,b_after,column_before,column_after);
    if(!a || !b)return std::nullopt;
    return AllowedByCamera{*a,*b};
}

// The rows of the raster to keep when both cameras have new matrices, and how far the right edge then moves (pixels): RowsBKeeps for two cameras. Camera A is
// no longer a fixed reference: what A covers is looked at with its new matrix, and what may be given up is the larger of what A's and B's end on the seam column
// moved. The rows are the same ones, in the same order, as RowsBKeeps takes.
std::optional<RowsKept> RowsOfBothKeep(const FixedCompositeConditionV3& active,const FixedCompositeProfileBinding& parent,const render::CameraProjection& a_after,
    const render::CameraProjection& b_before,const render::CameraProjection& b_after,const std::optional<render::OutputRaster>& ends,SeamPlacement seam_placement){
    const auto& old=active.raster;
    const std::uint32_t height=old.height_pixels,width=old.width_pixels;
    const long long last_row=static_cast<long long>(height)-1;
    const PoseModel model_moved(b_after);
    const double half=static_cast<double>((kSeamBlendDesign.width_pixels+1)/2-1);
    const auto clamp_column=[&](long long column){return static_cast<std::uint32_t>(std::clamp<long long>(column,0,static_cast<long long>(width)-1));};
    const bool keep_seam=seam_placement==SeamPlacement::keep_previous;
    const auto cap=LiftCapPx(active,parent,render::DocumentRenderParameters(ends?*ends:old,a_after,b_after,parent.parameters.layout,parent.parameters.resampling));

    // Gate 1: when the check's own named conditions hold on the raster that the right edge alone gives, nothing is given up.
    if(ends){
        std::optional<std::uint32_t> column;
        if(keep_seam)column=active.seam.column;
        else{
            try{column=FixedCompositeProvisionalSeamColumn(render::DocumentRenderParameters(*ends,a_after,b_after,parent.parameters.layout,parent.parameters.resampling));}
            catch(const std::invalid_argument&){column.reset();}
        }
        auto points=CreationRangeAxisEndsV3(active);
        points.insert(points.begin(),CreationOffsetV3{});
        if(column && *column<ends->width_pixels && SeamColumnCovered(*ends,a_after,b_after,model_moved,points,*column,half))return std::nullopt;
    }

    const auto runs=OverlapOfRows(render::DocumentOutputToCamera(old,a_after),render::DocumentOutputToCamera(old,b_after),width,height);
    bool any_row=false;
    long long smallest_first=std::numeric_limits<long long>::max(),smallest_end=std::numeric_limits<long long>::max();
    for(std::uint32_t y=0;y<height;++y){
        if(!runs.ok[y])continue;
        any_row=true;
        smallest_first=std::min(smallest_first,runs.first[y]);smallest_end=std::min(smallest_end,runs.end[y]);
    }
    if(!any_row)return std::nullopt;
    const auto vertices=CreationRangeVerticesV3(active,true);
    const long long low=keep_seam?static_cast<long long>(active.seam.column):(smallest_first+smallest_end)/2;
    const double column_left=static_cast<double>(low)-half-cap;

    auto rows=RowsCoveredOverRange(old,a_after,b_after,model_moved,PoseParameters{},vertices,clamp_column(low),column_left,RowSpan{0,last_row});
    if(!rows)return std::nullopt;
    {
        const long long middle=last_row/2;
        if(!runs.ok[static_cast<std::size_t>(middle)])return std::nullopt;
        long long first=middle,last=middle;
        while(first>rows->first && runs.ok[static_cast<std::size_t>(first-1)])--first;
        while(last<rows->last && runs.ok[static_cast<std::size_t>(last+1)])++last;
        rows=RowSpan{first,last};
    }
    long long high=low;
    if(!keep_seam){
        long long largest_first_kept=0,largest_end_kept=0;
        for(long long y=rows->first;y<=rows->last;++y){
            largest_first_kept=std::max(largest_first_kept,runs.first[static_cast<std::size_t>(y)]);
            largest_end_kept=std::max(largest_end_kept,runs.end[static_cast<std::size_t>(y)]);
        }
        high=(largest_first_kept+largest_end_kept)/2;
    }
    const double column_right=static_cast<double>(high)+half+cap;
    rows=RowsCoveredOverRange(old,a_after,b_after,model_moved,PoseParameters{},vertices,clamp_column(high),column_right,*rows);
    if(!rows)return std::nullopt;

    // The right edge follows B's right side over the rows that are kept, by B's sides alone (as RowsBKeeps does; B's before is the matrix the revision draws with).
    const auto map_before=render::DocumentOutputToCamera(old,b_before);
    const auto map_after=render::DocumentOutputToCamera(old,b_after);
    {
        const double middle=static_cast<double>(last_row/2);
        const auto whole=RunOfRow(map_before,middle);
        const auto side=RightSideOfRow(map_before,middle);
        if(!whole || !side || whole->right!=*side)return std::nullopt;
        // The same for B's new matrix (a camera that was turned a quarter has its sides run to the scan limit): nothing is given up then.
        const auto whole_after=RunOfRow(map_after,middle);
        const auto side_after_middle=RightSideOfRow(map_after,middle);
        if(side_after_middle && (!whole_after || whole_after->right!=*side_after_middle))return std::nullopt;
    }
    std::vector<double> side_before(height,std::numeric_limits<double>::quiet_NaN()),side_after=side_before;
    const auto right_move=[&](const RowSpan& span)->std::optional<std::int64_t>{
        double smallest_before=std::numeric_limits<double>::infinity(),smallest_after=smallest_before;
        for(long long y=span.first;y<=span.last;++y){
            const auto k=static_cast<std::size_t>(y);
            if(std::isnan(side_before[k]))side_before[k]=RightSideOfRow(map_before,static_cast<double>(y)).value_or(std::numeric_limits<double>::infinity());
            if(std::isnan(side_after[k]))side_after[k]=RightSideOfRow(map_after,static_cast<double>(y)).value_or(std::numeric_limits<double>::infinity());
            smallest_before=std::min(smallest_before,side_before[k]);smallest_after=std::min(smallest_after,side_after[k]);
        }
        if(!std::isfinite(smallest_before) || !std::isfinite(smallest_after))return std::nullopt;
        return static_cast<std::int64_t>(std::llround(smallest_after-smallest_before));
    };
    {
        const auto first_move=right_move(*rows);
        if(!first_move)return std::nullopt;
        const double last_column=static_cast<double>(static_cast<std::int64_t>(width)+*first_move)-1.0;
        const auto map_a=render::DocumentOutputToCamera(old,a_after);
        bool a_covers_all=true;
        for(long long y=rows->first;y<=rows->last && a_covers_all;++y)a_covers_all=Covered(map_a,last_column,static_cast<double>(y));
        if(!a_covers_all){
            if(const auto by_last=RowsCoveredOverRange(old,a_after,b_after,model_moved,PoseParameters{},CreationRangeVerticesV3(active,false),clamp_column(high),last_column,*rows))
                rows=by_last;
        }
    }

    // No more is given up than the move of the cameras allows: the larger of what A's and what B's end on the seam column moved, at each edge.
    const auto allowed=RowsAllowedByTheMoveOfBoth(old,parent.parameters.camera_a,a_after,b_before,b_after,static_cast<double>(active.seam.column),static_cast<double>(low));
    if(!allowed)return std::nullopt;
    const RowSpan kept{std::min(rows->first,std::max(allowed->a.top,allowed->b.top)),std::max(rows->last,last_row-std::max(allowed->a.bottom,allowed->b.bottom))};
    if(kept.first==0 && kept.last==last_row)return std::nullopt;
    const auto move=right_move(kept);
    if(!move)return std::nullopt;
    return RowsKept{kept,*move};
}

// Camera A has to see the raster's left edge (the active revision's, kept) on every row that is kept: the left edge is the one thing that is not moved, and
// nothing else in the check holds it for A.
void RequireLeftEdgeSeen(const render::OutputRaster& raster,const render::CameraProjection& camera_a_after){
    const auto map=render::DocumentOutputToCamera(raster,camera_a_after);
    for(std::uint32_t y=0;y<raster.height_pixels;++y)
        if(!Covered(map,0.0,static_cast<double>(y)))
            throw RecalibrationRefused(Refusal::creation_check_failed,"camera A does not see the left edge of the raster on every row that is kept","left-edge-uncovered");
}
}

render::OutputRaster ProposeRasterForCameras(const FixedCompositeConditionV3& active,const FixedCompositeProfileBinding& parent,const render::CameraProjection& camera_a_after,
    const render::CameraProjection& camera_b_after,RasterPlacement placement,SeamPlacement seam){
    const auto& old=active.raster;
    if(placement==RasterPlacement::keep){RequireLeftEdgeSeen(old,camera_a_after);return old;}
    auto camera_b_before=parent.parameters.camera_b;
    camera_b_before.document_to_image=CurrentMatricesOf(active,parent)[1];
    const auto map_old=render::DocumentOutputToCamera(old,camera_b_before);
    const auto map_new=render::DocumentOutputToCamera(old,camera_b_after);
    // The right edge of B's cover on each row; the smallest over the rows is what the raster's right edge follows (by B's sides alone where they can be told,
    // as ProposeRaster does).
    double smallest_old=std::numeric_limits<double>::infinity(),smallest_new=smallest_old;
    double side_old=smallest_old,side_new=smallest_old;
    const double middle=static_cast<double>((static_cast<long long>(old.height_pixels)-1)/2);
    const auto whole_middle=RunOfRow(map_old,middle);
    const auto side_middle=RightSideOfRow(map_old,middle);
    bool by_sides=whole_middle && side_middle && whole_middle->right==*side_middle;
    // The same has to hold with B's new matrix: a camera that was turned a quarter has its stored x along the drawing's y, so that its sides alone
    // run to the scan limit on every row and say nothing of where its cover ends. Then the whole cover decides the right edge, for both matrices.
    if(by_sides){
        const auto whole_after=RunOfRow(map_new,middle);
        const auto side_after=RightSideOfRow(map_new,middle);
        if(side_after && (!whole_after || whole_after->right!=*side_after))by_sides=false;
    }
    for(std::uint32_t y=0;y<old.height_pixels;++y){
        const double row=static_cast<double>(y);
        if(const auto run=RunOfRow(map_old,row))smallest_old=std::min(smallest_old,run->right);
        if(const auto run=RunOfRow(map_new,row))smallest_new=std::min(smallest_new,run->right);
        if(by_sides){
            if(const auto side=RightSideOfRow(map_old,row))side_old=std::min(side_old,*side);
            if(const auto side=RightSideOfRow(map_new,row))side_new=std::min(side_new,*side);
        }
    }
    if(!std::isfinite(smallest_old))Reject("camera B covers no row of the active raster at the active placement");
    if(!std::isfinite(smallest_new))throw RecalibrationRefused(Refusal::band_uncovered,"camera B covers no row of the raster with its new matrix","all-rows");
    const bool sides_found=by_sides && std::isfinite(side_old) && std::isfinite(side_new);
    const auto delta=static_cast<std::int64_t>(std::llround(sides_found?side_new-side_old:smallest_new-smallest_old));
    std::optional<render::OutputRaster> by_width;
    std::optional<RecalibrationRefused> refused;
    try{by_width=delta==0?old:RasterWithWidth(old,static_cast<std::int64_t>(old.width_pixels)+delta);}
    catch(const RecalibrationRefused& e){refused=e;}

    std::optional<RowsKept> kept;
    try{kept=RowsOfBothKeep(active,parent,camera_a_after,camera_b_before,camera_b_after,by_width,seam);}
    catch(const std::invalid_argument&){kept.reset();}   // a mapping that cannot be made on the way: nothing is given up
    if(kept){
        const auto shorter=RasterOfRows(old,kept->rows);
        const auto raster=kept->right_move==0?shorter:RasterWithWidth(shorter,static_cast<std::int64_t>(shorter.width_pixels)+kept->right_move);
        RequireLeftEdgeSeen(raster,camera_a_after);
        return raster;
    }
    if(refused)throw *refused;
    RequireLeftEdgeSeen(*by_width,camera_a_after);
    return *by_width;
}

// ---- The range decided anew from what the two cameras see (#470) ----
namespace {
constexpr long long kAnewGuardPx=2;        // kept inside every edge that the search finds
constexpr long long kAnewSampleRows=32;    // the right camera's right side is followed over its pose range on every 32nd row
constexpr int kAnewRounds=4;               // how often the rows are narrowed, and how often the result is pulled in when the check refuses it
constexpr long long kAnewPullInPx=8;       // by how much it is pulled in, on every side, each time
constexpr double kAnewSensorGuard=0.25;    // a quarter of the sensor's size

// The camera's map over the raster, without the document points whose image point before the lens is further outside the sensor than a quarter
// of its size. Over a whole sheet the lens model is asked far outside the picture, where it need not be monotonic; such a point is not one that
// the camera sees.
render::OutputToCamera NearTheSensor(const render::OutputRaster& raster,const render::CameraProjection& camera){
    auto inner=render::DocumentOutputToCamera(raster,camera);
    const auto h=camera.document_to_image;
    const double pitch=25.4/static_cast<double>(raster.dpi);
    const double left=static_cast<double>(raster.region_um.left)/1000.0,top=static_cast<double>(raster.region_um.top)/1000.0;
    const double width=static_cast<double>(kD810SensorWidthPixels),height=static_cast<double>(kD810SensorHeightPixels);
    return [inner=std::move(inner),h,pitch,left,top,width,height](Point output,Point& raw){
        const double x=left+(output.x+.5)*pitch,y=top+(output.y+.5)*pitch;
        // The matrix need not be normalised (CameraMovedBy): the sign of the denominator is told against h22.
        const double w=(h[6]*x+h[7]*y+h[8])/h[8];
        if(!std::isfinite(w) || !(w>0))return false;
        const double u=(h[0]*x+h[1]*y+h[2])/(w*h[8]),v=(h[3]*x+h[4]*y+h[5])/(w*h[8]);
        if(!(u>=-kAnewSensorGuard*width && u<(1+kAnewSensorGuard)*width && v>=-kAnewSensorGuard*height && v<(1+kAnewSensorGuard)*height))return false;
        if(!inner(output,raw))return false;
        // Seen only kRasterAnewSensorEdgePx inside every side of the sensor.
        return raw.x>=kRasterAnewSensorEdgePx && raw.x<=width-1.0-kRasterAnewSensorEdgePx && raw.y>=kRasterAnewSensorEdgePx && raw.y<=height-1.0-kRasterAnewSensorEdgePx;
    };
}

// The band [first,end) of columns that both cameras cover on every row of the span.
struct BandOfColumns {long long first{},end{};};
BandOfColumns BandOfRows(const OverlapRuns& runs,const RowSpan& rows){
    BandOfColumns band{std::numeric_limits<long long>::min(),std::numeric_limits<long long>::max()};
    for(long long y=rows.first;y<=rows.last;++y){
        const auto k=static_cast<std::size_t>(y);
        band.first=std::max(band.first,runs.first[k]);band.end=std::min(band.end,runs.end[k]);
    }
    return band;
}

// The longest run of rows whose covers share a band of at least `need` columns. Of two runs of one length, the one nearer the middle of the
// rows, and then the upper one.
std::optional<RowSpan> LongestRowsWithBand(const OverlapRuns& runs,long long need){
    const long long count=static_cast<long long>(runs.ok.size());
    std::optional<RowSpan> best;
    long long best_rows=0;
    const auto off_middle=[&](const RowSpan& s){return std::llabs(s.first+s.last-(count-1));};
    for(long long first=0;first<count && count-first>=best_rows;++first){
        if(!runs.ok[static_cast<std::size_t>(first)])continue;
        long long begin=std::numeric_limits<long long>::min(),end=std::numeric_limits<long long>::max(),last=-1;
        for(long long y=first;y<count && runs.ok[static_cast<std::size_t>(y)];++y){
            begin=std::max(begin,runs.first[static_cast<std::size_t>(y)]);end=std::min(end,runs.end[static_cast<std::size_t>(y)]);
            if(end-begin<need)break;
            last=y;
        }
        if(last<0)continue;
        const RowSpan span{first,last};
        const long long rows=last-first+1;
        if(rows>best_rows || (rows==best_rows && off_middle(span)<off_middle(*best))){best=span;best_rows=rows;}
    }
    return best;
}

// The rows and the columns first_column..last_column (not negative) of the base raster, as a raster: the left edge is the ceiling of the first
// column's left side in micrometres, and the width is exact (RasterWithWidth).
render::OutputRaster RasterCut(const render::OutputRaster& base,const RowSpan& rows,long long first_column,long long last_column){
    auto strip=RasterOfRows(base,rows);
    const auto dpi=static_cast<std::int64_t>(base.dpi);
    strip.region_um.left=base.region_um.left+(first_column*25400+dpi-1)/dpi;
    return RasterWithWidth(strip,last_column-first_column+1);
}

// The base raster of the range decided anew: the part of the document plane that the two cameras can see at all, at `dpi`. A range is cut
// out of it; it is not limited to the sheet, because the cameras see past the sheet's edges and what they see there belongs to the output
// (#470). Its columns are those that either camera can see, its rows those that both can (a row needs the seam's band, and so both cameras).
// "Can see" is the sensor widened by the guard of NearTheSensor, taken back to the document plane; the box is held within one sheet beyond
// the sheet on every side, which is as far as the profile reads a range (RigProfileV2, the reading in sides).
// With AnewBase::right_in_sheet the box is that of the sensor itself (no guard) and ends at the sheet's right edge at the latest.
std::optional<render::OutputRaster> BaseOfTheTwoCameras(const ParentFacts& facts,std::uint32_t dpi_value,const render::CameraProjection& camera_a,
    const render::CameraProjection& camera_b,AnewBase kind){
    const auto dpi=static_cast<std::int64_t>(dpi_value);
    const double sheet_width_um=std::floor(facts.sheet_width_mm*1000.0),sheet_height_um=std::floor(facts.sheet_height_mm*1000.0);
    struct Box {double left{},top{},right{},bottom{};};
    const double guard=kind==AnewBase::cameras?kAnewSensorGuard:0.0;
    const auto box_of=[guard](const render::CameraProjection& camera)->std::optional<Box>{
        const auto& h=camera.document_to_image;
        const auto back=render::Invert(h);
        const double width=static_cast<double>(kD810SensorWidthPixels),height=static_cast<double>(kD810SensorHeightPixels);
        Box box{std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity(),-std::numeric_limits<double>::infinity(),
            -std::numeric_limits<double>::infinity()};
        for(const double u:{-guard*width,(1+guard)*width})for(const double v:{-guard*height,(1+guard)*height}){
            Point at{};
            if(!render::TryTransform(back,Point{u,v},at))return std::nullopt;
            // The corner has to lie on the camera's side of the plane's horizon (the same sign as in NearTheSensor).
            const double w=(h[6]*at.x+h[7]*at.y+h[8])/h[8];
            if(!std::isfinite(w) || !(w>0))return std::nullopt;
            box.left=std::min(box.left,at.x);box.right=std::max(box.right,at.x);box.top=std::min(box.top,at.y);box.bottom=std::max(box.bottom,at.y);
        }
        return box;
    };
    const auto a=box_of(camera_a),b=box_of(camera_b);
    if(!a || !b)return std::nullopt;
    // Millimetres of the plane to whole micrometres, held within one sheet beyond the sheet.
    const double left_um=std::max(-sheet_width_um,std::floor(std::min(a->left,b->left)*1000.0));
    const double right_um=std::min(kind==AnewBase::cameras?2*sheet_width_um:sheet_width_um,std::ceil(std::max(a->right,b->right)*1000.0));
    const double top_um=std::max(-sheet_height_um,std::floor(std::max(a->top,b->top)*1000.0));
    const double bottom_um=std::min(2*sheet_height_um,std::ceil(std::min(a->bottom,b->bottom)*1000.0));
    if(!std::isfinite(left_um) || !std::isfinite(right_um) || !std::isfinite(top_um) || !std::isfinite(bottom_um) || !(right_um>left_um) || !(bottom_um>top_um))
        return std::nullopt;
    const auto left=static_cast<std::int64_t>(left_um),top=static_cast<std::int64_t>(top_um);
    // The whole columns and rows of the box, from its top left corner.
    const std::int64_t width=(static_cast<std::int64_t>(right_um)-left)*dpi/25400,height=(static_cast<std::int64_t>(bottom_um)-top)*dpi/25400;
    const auto limit=static_cast<std::int64_t>(render::kMaximumImageDimension);
    if(width<1 || height<1 || width>limit || height>limit)return std::nullopt;
    // A box of more pixels than one image may hold is not searched: there is no range decided anew then.
    if(static_cast<std::uint64_t>(width)*static_cast<std::uint64_t>(height)>render::kMaximumDecodedPixels)return std::nullopt;
    const render::OutputRaster base(render::DocumentRegionUm{left,top,left+width*25400/dpi,top+height*25400/dpi},dpi_value,static_cast<std::uint32_t>(width),
        static_cast<std::uint32_t>(height));
    render::ValidateOutputRaster(base);
    return base;
}

// Whether the creation check itself holds for the two cameras over `parameters.raster`, with `seam` as the middle of the band and a zero base
// pose: the record is the active one with the raster, the seam and the base pose replaced, and the binding the parent's with the parameters.
bool CreationCheckHolds(const FixedCompositeConditionV3& active,const FixedCompositeProfileBinding& parent,const render::DocumentRenderParameters& parameters,
    std::uint32_t seam,const std::optional<LayerTwoStrainDesignV3>& layer_two){
    auto condition=active;
    condition.raster=parameters.raster;condition.seam={seam,FixedSeamOrigin::band_center_provisional};condition.base_pose=PoseParameters{};
    auto binding=parent;binding.parameters=parameters;
    try{MakeFixedCompositeCreationCheckV3(nullptr,CreationCheckOptionsV3{layer_two})(condition,binding);}
    catch(const std::invalid_argument&){return false;}
    return true;
}

std::optional<render::OutputRaster> RasterAnew(const FixedCompositeConditionV3& active,const FixedCompositeProfileBinding& parent,std::string_view profile_bytes,
    const render::CameraProjection& camera_a,const render::CameraProjection& camera_b,double left_margin_mm,const std::optional<LayerTwoStrainDesignV3>& layer_two,
    AnewBase kind,RangeAnewSeen* seen){
    if(!std::isfinite(left_margin_mm) || left_margin_mm<0)return std::nullopt;
    const auto facts=FactsOf(profile_bytes);
    const auto dpi=static_cast<std::int64_t>(active.raster.dpi);
    if(dpi<1 || !std::isfinite(facts.sheet_width_mm) || !std::isfinite(facts.sheet_height_mm) || !(facts.sheet_width_mm>0) || !(facts.sheet_height_mm>0) ||
        facts.sheet_width_mm>1.0e6 || facts.sheet_height_mm>1.0e6)return std::nullopt;
    // What the two cameras can see at all, whether on the sheet or beyond it.
    const auto found=BaseOfTheTwoCameras(facts,active.raster.dpi,camera_a,camera_b,kind);
    if(!found)return std::nullopt;
    const auto& base=*found;
    const auto width=static_cast<std::int64_t>(base.width_pixels),height=static_cast<std::int64_t>(base.height_pixels);

    // Where the two covers overlap on each row, at the calibration.
    const auto map_a=NearTheSensor(base,camera_a),map_b=NearTheSensor(base,camera_b);
    const auto runs=OverlapOfRows(map_a,map_b,base.width_pixels,base.height_pixels);
    const long long last_column=width-1;
    const double half=static_cast<double>((kSeamBlendDesign.width_pixels+1)/2-1);
    const double cap=LiftCapPx(active,parent,render::DocumentRenderParameters(active.raster,camera_a,camera_b,parent.parameters.layout,parent.parameters.resampling));
    // What the creation check asks around the seam column, and the narrowest band that can hold it.
    const long long reach=static_cast<long long>(std::ceil(half+cap))+kAnewGuardPx;
    const long long need=2*reach+2;
    long long widest=0,first_seen=-1,last_seen=-1;
    for(std::size_t k=0;k<runs.ok.size();++k)
        if(runs.ok[k]){
            widest=std::max(widest,runs.end[k]-runs.first[k]);
            if(runs.end[k]-runs.first[k]>=need){
                if(first_seen<0)first_seen=static_cast<long long>(k);
                last_seen=static_cast<long long>(k);
            }
        }
    if(widest<need)return std::nullopt;
    if(seen && first_seen>=0){
        const double pitch=25.4/static_cast<double>(dpi),top=static_cast<double>(base.region_um.top)/1000.0;
        *seen=RangeAnewSeen{top+static_cast<double>(first_seen)*pitch,top+static_cast<double>(last_seen+1)*pitch};
    }
    // The rows whose overlap is at least half the widest one share the band: a row on which the overlap tapers off (a corner of a cover) is left out,
    // so that the middle of the band is the middle of the overlap and not of a corner.
    auto rows=LongestRowsWithBand(runs,std::max(need,widest/2));
    if(!rows)return std::nullopt;

    const PoseModel model_b(camera_b);
    auto with_surface=CreationRangeVerticesV3(active,true);with_surface.insert(with_surface.begin(),CreationOffsetV3{});
    auto pose_only=CreationRangeVerticesV3(active,false);pose_only.insert(pose_only.begin(),CreationOffsetV3{});
    // The rows of `raster` on which the right camera covers the columns `by` to the left and to the right of `seam` over the whole range.
    const auto rows_of_seam=[&](const render::OutputRaster& raster,std::uint32_t seam,long long by)->std::optional<RowSpan>{
        const RowSpan all{0,static_cast<long long>(raster.height_pixels)-1};
        auto kept=RowsCoveredOverRange(raster,camera_a,camera_b,model_b,PoseParameters{},with_surface,seam,static_cast<double>(seam)-static_cast<double>(by),all);
        if(kept)kept=RowsCoveredOverRange(raster,camera_a,camera_b,model_b,PoseParameters{},with_surface,seam,static_cast<double>(seam)+static_cast<double>(by),*kept);
        return kept;
    };
    for(int round=0;round<kAnewRounds;++round){
        const auto band=BandOfRows(runs,*rows);
        if(band.end-band.first<need)return std::nullopt;
        const auto strip=RasterOfRows(base,*rows);
        const auto kept=rows_of_seam(strip,static_cast<std::uint32_t>((band.first+band.end)/2),reach);
        if(!kept)return std::nullopt;
        if(kept->first==0 && kept->last==static_cast<long long>(strip.height_pixels)-1)break;
        rows=RowSpan{rows->first+kept->first,rows->first+kept->last};
    }

    // On each row: where the left camera's cover begins (the left edge is put `left_margin_mm` inside it; where the base is held at one sheet
    // beyond the sheet and the cover reaches that line, on the line itself), and where the right camera's cover ends.
    const bool left_at_bound=base.region_um.left<=-static_cast<std::int64_t>(std::floor(facts.sheet_width_mm*1000.0));
    const auto margin=static_cast<long long>(std::ceil(left_margin_mm*static_cast<double>(dpi)/25.4));
    std::vector<long long> left(static_cast<std::size_t>(height),0),right(static_cast<std::size_t>(height),-1);
    for(long long y=rows->first;y<=rows->last;++y){
        const auto k=static_cast<std::size_t>(y);
        const double row=static_cast<double>(y);
        const long long begin=OutermostCovered([&](long long x){return Covered(map_a,static_cast<double>(x),row);},runs.first[k],-1,0,last_column);
        left[k]=begin==0 && left_at_bound?0:begin+margin+kAnewGuardPx;
        right[k]=OutermostCovered([&](long long x){return Covered(map_b,static_cast<double>(x),row);},runs.end[k]-1,+1,0,last_column);
    }
    // The right camera's right side comes in when the camera is anywhere in its pose range: by how much, on every kAnewSampleRows-th row. A row
    // between two of them takes the larger of the two (the side of a cover is one line between two corners, so the larger one holds for the rows between).
    {
        const auto band=BandOfRows(runs,*rows);
        const long long seam=(band.first+band.end)/2;
        const auto strip=RasterOfRows(base,*rows);
        std::vector<render::OutputToCamera> maps;
        maps.reserve(pose_only.size());
        for(const auto& offset:pose_only){
            RegisteredMapping mapping;
            mapping.pose=CreationOffsetPoseV3(PoseParameters{},offset);mapping.surface=CreationOffsetSurfaceV3(offset);
            maps.push_back(RegisteredDocumentOutputToCamera(strip,camera_a,camera_b,model_b,mapping,static_cast<std::uint32_t>(seam)));
        }
        const long long count=rows->last-rows->first+1;
        std::vector<long long> samples;
        for(long long t=0;t<count;t+=kAnewSampleRows)samples.push_back(t);
        if(samples.back()!=count-1)samples.push_back(count-1);
        std::vector<long long> comes_in(samples.size(),0);
        for(std::size_t i=0;i<samples.size();++i){
            const double row=static_cast<double>(samples[i]);
            const long long at_calibration=right[static_cast<std::size_t>(rows->first+samples[i])];
            long long worst=at_calibration;
            for(const auto& map:maps){
                const auto covers=[&](long long x){return Covered(map,static_cast<double>(x),row);};
                // Nothing beyond the side at the calibration is asked for: only how far the side comes in matters.
                const long long end=at_calibration<seam || !covers(seam)?seam-1:OutermostCovered(covers,seam,+1,seam,at_calibration);
                worst=std::min(worst,end);
            }
            comes_in[i]=at_calibration-worst;
        }
        for(long long t=0;t<count;++t){
            const auto i=static_cast<std::size_t>(t/kAnewSampleRows);
            const auto j=std::min(i+1,samples.size()-1);
            right[static_cast<std::size_t>(rows->first+t)]-=std::max(comes_in[i],comes_in[j])+kAnewGuardPx;
        }
    }

    // The largest rectangle of those rows: for every first row, the rows below it are added one by one while the band between the two edges still
    // holds the seam.
    struct Cut {RowSpan rows;long long first_column{},last_column{};};
    std::optional<Cut> best;
    long long best_area=0;
    for(long long first=rows->first;first<=rows->last;++first){
        if((rows->last-first+1)*width<=best_area)break;   // no rectangle that begins here or below can be larger
        long long edge_left=0,edge_right=last_column,band_first=std::numeric_limits<long long>::min(),band_end=std::numeric_limits<long long>::max();
        for(long long y=first;y<=rows->last;++y){
            const auto k=static_cast<std::size_t>(y);
            edge_left=std::max(edge_left,left[k]);edge_right=std::min(edge_right,right[k]);
            band_first=std::max(band_first,runs.first[k]);band_end=std::min(band_end,runs.end[k]);
            if(std::min(band_end,edge_right+1)-std::max(band_first,edge_left)<need)break;
            const long long area=(edge_right-edge_left+1)*(y-first+1);
            if(area>best_area){best_area=area;best=Cut{RowSpan{first,y},edge_left,edge_right};}
        }
    }
    if(!best)return std::nullopt;

    // The rectangle as a raster, looked at once more on its own rows and columns (the seam is the middle of its own band), and then given to the
    // creation check. Rows that do not hold are left out; a raster that the check refuses is pulled in on every side and asked again.
    auto cut=*best;
    for(int round=0;round<2*kAnewRounds;++round){
        if(cut.rows.last<cut.rows.first || cut.last_column-cut.first_column+1<need)return std::nullopt;
        const auto raster=RasterCut(base,cut.rows,cut.first_column,cut.last_column);
        const auto pull_in=[&cut]{cut.rows.first+=kAnewPullInPx;cut.rows.last-=kAnewPullInPx;cut.first_column+=kAnewPullInPx;cut.last_column-=kAnewPullInPx;};
        // What the profile asks of a raster for each camera (the four corners in front of the camera, the lens model monotonic up to them): a
        // raster that does not hold it is pulled in like one that the creation check refuses.
        bool projects=true;
        try{render::ValidateCameraProjection(camera_a,raster);render::ValidateCameraProjection(camera_b,raster);}
        catch(const std::invalid_argument&){projects=false;}
        if(!projects){pull_in();continue;}
        const render::DocumentRenderParameters parameters(raster,camera_a,camera_b,parent.parameters.layout,parent.parameters.resampling);
        const std::uint32_t seam=FixedCompositeProvisionalSeamColumn(parameters);
        auto kept=rows_of_seam(raster,seam,reach-1);
        if(kept)kept=RowsCoveredOverRange(raster,camera_a,camera_b,model_b,PoseParameters{},pose_only,seam,static_cast<double>(raster.width_pixels)-1.0,*kept);
        if(!kept)return std::nullopt;
        if(kept->first!=0 || kept->last!=static_cast<long long>(raster.height_pixels)-1){
            cut.rows=RowSpan{cut.rows.first+kept->first,cut.rows.first+kept->last};
            continue;
        }
        if(CreationCheckHolds(active,parent,parameters,seam,layer_two))return raster;
        pull_in();
    }
    return std::nullopt;
}

// The record with the ranges of the registration (the envelope of the right camera's pose and the range of the paper's surface) held to
// `share` of themselves, for the decisions that ask what holds over those ranges: the range of the output and the creation check. The
// candidate's own record keeps the ranges whole. A share of 1 (or more) gives the record itself.
FixedCompositeConditionV3 ConditionHeldTo(const FixedCompositeConditionV3& condition,double share){
    if(!(share<1.0))return condition;
    auto held=condition;
    auto& envelope=held.registration.envelope;
    envelope.position_mm*=share;envelope.rotation_deg*=share;envelope.tilt_deg*=share;envelope.height_percent*=share;
    if(held.registration.surface_envelope){held.registration.surface_envelope->height_mm*=share;held.registration.surface_envelope->tilt_deg*=share;}
    return held;
}
}

double EdgesGivenUpMm(const render::DocumentRegionUm& range,const render::DocumentRegionUm& than,const render::DocumentRegionUm& within){
    // Each edge held to `within`: an edge outside it counts as the edge of `within` itself.
    const auto held=[](std::int64_t edge,std::int64_t from,std::int64_t to){return std::clamp(edge,from,to);};
    const std::int64_t top=held(range.top,within.top,within.bottom)-held(than.top,within.top,within.bottom);
    const std::int64_t bottom=held(than.bottom,within.top,within.bottom)-held(range.bottom,within.top,within.bottom);
    const std::int64_t left=held(range.left,within.left,within.right)-held(than.left,within.left,within.right);
    const std::int64_t right=held(than.right,within.left,within.right)-held(range.right,within.left,within.right);
    return static_cast<double>(std::max<std::int64_t>({0,top,bottom,left,right}))/1000.0;
}

std::optional<render::OutputRaster> ProposeRasterAnewForCameras(const FixedCompositeConditionV3& active,const FixedCompositeProfileBinding& parent,
    std::string_view profile_bytes,const render::CameraProjection& camera_a,const render::CameraProjection& camera_b,double left_margin_mm,
    const std::optional<LayerTwoStrainDesignV3>& layer_two,AnewBase base,RangeAnewSeen* seen){
    // RecalibrationRefused is a std::invalid_argument: a raster that cannot be cut, a mapping that cannot be made and a band that is not there all end here.
    try{return RasterAnew(active,parent,profile_bytes,camera_a,camera_b,left_margin_mm,layer_two,base,seen);}
    catch(const std::invalid_argument&){return std::nullopt;}
}

bool RasterWithinSheetOrParent(const render::OutputRaster& raster,const render::OutputRaster& parent,std::string_view profile_bytes){
    try{
        const auto facts=FactsOf(profile_bytes);
        const auto sheet_right=static_cast<std::int64_t>(std::floor(facts.sheet_width_mm*1000.0)),sheet_bottom=static_cast<std::int64_t>(std::floor(facts.sheet_height_mm*1000.0));
        const auto& r=raster.region_um;const auto& p=parent.region_um;
        return r.left>=std::min<std::int64_t>(0,p.left) && r.top>=std::min<std::int64_t>(0,p.top) && r.right<=std::max(sheet_right,p.right) &&
            r.bottom<=std::max(sheet_bottom,p.bottom);
    }catch(const std::invalid_argument&){return false;}
}

// ---- The candidate of the mat ----
namespace {
std::string FindingsText(const std::vector<mat::Finding>& findings){
    std::string text;
    for(const auto& f:findings){
        if(!text.empty())text+=", ";
        text+=std::string(mat::RefusalCode(f.refusal));
        if(f.camera>=0)text+=std::string(" (camera ")+(f.camera==0?"A":"B")+")";
    }
    return text;
}
// A refusal of the mat path: every finding goes to the report, the first one is the lower-level reason.
void RefuseByMat(Proposal& out,MatReport& report,std::vector<mat::Finding> findings){
    if(findings.empty())findings.push_back({mat::Refusal::invalid_input,-1});
    report.findings.insert(report.findings.end(),findings.begin(),findings.end());
    Refuse(out,Refusal::mat_refused,"the mat path refused: "+FindingsText(findings),std::string(mat::RefusalCode(findings.front().refusal)));
}
MatLineShown ShownOf(mat::LineState state){
    switch(state){
    case mat::LineState::inside:return MatLineShown::inside;
    case mat::LineState::boundary:return MatLineShown::boundary;
    case mat::LineState::exceeded:return MatLineShown::exceeded;
    }
    return MatLineShown::not_looked;
}
// What the screen shows of the lines: the values of the lines are the constant's, and what was measured against each. A line whose step did not run
// is left as it is made, "not looked at".
void FillMatDisplay(Display& display,const MatReport& report,const mat::Inputs& stage){
    display.has_mat=true;
    display.mat_camera=report.stage.camera;
    auto& lines=display.mat_lines;
    lines.lines=mat::kRecalibrationStopLines;
    for(std::size_t c=0;c<2;++c){
        if(!report.stage.reading_filled[c])continue;
        lines.tilt_deg[c]=report.stage.camera[c].tilt_deg;
        lines.tilt_uncertainty_deg[c]=stage.camera[c].method_spread_deg;
        lines.tilt_state[c]=ShownOf(mat::CompareTilt(lines.tilt_deg[c],lines.tilt_uncertainty_deg[c]));
    }
    if(report.bottom_cut_looked){
        lines.bottom_cut_mm=report.bottom_cut_mm;
        lines.bottom_cut_state=ShownOf(mat::CompareValue(lines.bottom_cut_mm,lines.lines.bottom_cut_mm));
    }
    if(report.right_edge_looked){
        // A measurement that was refused for want of nodes has no value; one whose error is over its line has one that is not to be trusted. Neither is
        // inside or over the line: only a measured value is compared with it.
        const auto& edge=report.right_edge;
        lines.right_edge_mm=edge.value_mm;lines.right_edge_error_mm=edge.error_mm;
        lines.right_edge_state=edge.measured?ShownOf(mat::CompareValue(edge.value_mm,lines.lines.right_edge_mm)):MatLineShown::unmeasurable;
    }
}

// The steps of the path, in the order that they refuse in. `out` and `report` hold what was made when one of them stops it.
void RunMatPath(const Inputs& in,const MatCandidateInputs& mi,const FixedCompositeProfileBinding& parent,const ParentFacts& facts,mat::Inputs& stage,Proposal& out,MatReport& report){
    // 1. the mat stage
    report.stage=mat::Build(stage);
    if(!report.stage.ok || !report.stage.matrices){RefuseByMat(out,report,report.stage.findings);return;}
    // A tilt over its line that did not refuse the stage (MatLinePolicy::offer_tilt and offer): the run goes on and says so.
    report.over_line=report.stage.over_line;
    // A numbering that came from the paper's content is judged against the current calibration's own search.
    if(mi.choice_from_paper)
        if(const auto refusal=mat::JudgePaperTurn(report.stage.numbering)){RefuseByMat(out,report,{mat::Finding{*refusal,-1}});return;}
    auto& matrices=*report.stage.matrices;
    // The paper's shift of camera B, taken before anything reads the matrices: the range, the profile and the right edge are those of the shifted matrices.
    if(mi.paper_shift){
        const auto& shift=*mi.paper_shift;
        report.paper_shift=shift;
        // A shift that is doubtful, or past its line, does not stop the calibration (#470): it is left out, camera B's matrix stays the one that the
        // grid of the mat gave (the plane of the mat is what the calibration describes; a capture finds what is left from its own photographs), and
        // the report says which of the two it was. The job offers the candidate with that warning.
        if(shift.state==PaperShiftState::doubtful)report.paper_shift_left_out=mat::Refusal::paper_shift_doubtful;
        else if(shift.state==PaperShiftState::measured){
            if(const auto refusal=mat::JudgePaperShift(shift.pose.tx_mm,shift.pose.ty_mm,report.stage.frame.cell_mm))report.paper_shift_left_out=*refusal;
            else{
                auto camera_b_stage=parent.parameters.camera_b;camera_b_stage.document_to_image=matrices.document_to_image[1];
                PoseParameters translation{};translation.tx_mm=shift.pose.tx_mm;translation.ty_mm=shift.pose.ty_mm;
                // A matrix that the pose model cannot take (a camera tilted far past its line can give one) leaves the shift out, like one that
                // cannot be normalised: the calibration is the one of the mat alone.
                render::Matrix3 shifted{};
                try{shifted=PoseModel(camera_b_stage).CameraHomography(translation);}
                catch(const std::invalid_argument&){shifted={};}
                const double scale=shifted[8];
                if(!(std::abs(scale)>0) || !std::isfinite(scale))report.paper_shift_left_out=mat::Refusal::paper_shift_doubtful;
                else{
                    for(auto& v:shifted)v/=scale;
                    matrices.document_to_image[1]=shifted;
                }
            }
        }
    }
    auto camera_a_after=parent.parameters.camera_a;camera_a_after.document_to_image=matrices.document_to_image[0];
    auto camera_b_after=parent.parameters.camera_b;camera_b_after.document_to_image=matrices.document_to_image[1];

    // 2. the raster
    render::OutputRaster raster=in.active.raster;
    // What the range is decided over: the registration's ranges whole, or held to a share of themselves (Inputs::alignment_range_share).
    const auto ranged=ConditionHeldTo(in.active,in.alignment_range_share);
    try{
        if(in.raster_anew){
            // A camera turned a quarter sees a range of another shape: the range is decided anew from the two new matrices (#470), and not from
            // the rows of the revision before. ProposeRecalibrationFromMat runs the path again with those rows when this leaves no candidate.
            report.range_anew=true;report.range_anew_base=in.raster_anew_base;
            RangeAnewSeen seen{};
            const auto anew=ProposeRasterAnewForCameras(ranged,parent,in.profile_bytes,camera_a_after,camera_b_after,kRasterAnewLeftMarginMm,in.layer_two,
                in.raster_anew_base,&seen);
            if(seen.bottom_mm>seen.top_mm)report.range_anew_seen=seen;
            if(!anew){Refuse(out,Refusal::creation_check_failed,"the range could not be decided anew from what the two cameras see","range-anew");return;}
            // Nothing of it is cut at the sheet's edges: where the two cameras see past the sheet, the range reaches there.
            raster=*anew;
            if(in.raster_anew_keeps_rows){
                // What deciding the range anew gives up of the active revision's range against following it (no picture is read for this). A following
                // range that cannot be made gives nothing to hold the anew range against.
                try{
                    double cut_right=0,cut_bottom=0;
                    const auto following=RasterInsideSheet(ProposeRasterForCameras(ranged,parent,camera_a_after,camera_b_after,in.raster,in.seam),in.active.raster,facts,
                        cut_right,cut_bottom);
                    report.range_anew_gives_up_mm=EdgesGivenUpMm(raster.region_um,following.region_um,in.active.raster.region_um);
                }catch(const std::invalid_argument&){}
            }
        }else raster=RasterInsideSheet(ProposeRasterForCameras(ranged,parent,camera_a_after,camera_b_after,in.raster,in.seam),in.active.raster,facts,
            out.display.sheet_cut_right_mm,out.display.sheet_cut_bottom_mm);
        out.display.width_new_px=raster.width_pixels;out.display.right_new_mm=static_cast<double>(raster.region_um.right)/1000.0;
    }catch(const RecalibrationRefused& e){
        if(e.GetReason()==Refusal::band_uncovered)out.display.target_cover_shortfall=AllRowsUncovered(in.active.raster,true);
        Refuse(out,e.GetReason(),e.what(),e.GetSubReason());return;
    }catch(const std::invalid_argument& e){Refuse(out,Refusal::profile_invalid,e.what());return;}
    report.range_looked=true;
    {
        const auto rows=[&](std::int64_t um){return static_cast<long long>(std::llround(static_cast<double>(um)*static_cast<double>(raster.dpi)/25400.0));};
        // A range decided anew may reach further than the active revision's: then nothing was given up at that edge.
        report.given_up_top=std::max(0LL,rows(raster.region_um.top-in.active.raster.region_um.top));
        report.given_up_bottom=std::max(0LL,rows(in.active.raster.region_um.bottom-raster.region_um.bottom));
    }

    // 3. the bottom cut, against the root of the chain. A range that ends below the root's (one decided anew, or one that follows such a revision)
    // gives nothing up at the bottom: the cut is 0, never negative.
    report.root_bottom_um=mi.root_bottom_um;
    report.bottom_cut_mm=std::max(0.0,static_cast<double>(mi.root_bottom_um-raster.region_um.bottom)/1000.0);
    report.bottom_cut_looked=true;
    if(const auto refusal=mat::JudgeBottomCut(report.bottom_cut_mm)){
        // Past the line: the run ends here, or goes on and says so when the lines are offered (MatLinePolicy::offer).
        if(in.mat_line_policy!=MatLinePolicy::offer){RefuseByMat(out,report,{mat::Finding{*refusal,-1}});return;}
        report.over_line.push_back(mat::Finding{*refusal,-1});
    }

    // 4. the new profile
    Announce(in,Stage::bake);
    // The profile names the photographs on the mat alone as its inputs when it was given them (the grid was read from those), the pair's own otherwise.
    const bool own_inputs=mi.original_sha256[0].empty() && mi.original_sha256[1].empty();
    const MatProvenance provenance{"pair-mat-"+out.estimate_record_sha256.substr(0,16),in.measured_at_utc,own_inputs?std::array<std::string,2>{in.original_a_sha256,in.original_b_sha256}:mi.original_sha256,mi.fit};
    std::string profile;
    try{profile=MatProfileText(in.profile_bytes,matrices.document_to_image,provenance,PlacementOfCondition(in.active));}
    catch(const std::invalid_argument& e){Refuse(out,Refusal::profile_invalid,e.what());return;}
    std::optional<render::DocumentRenderParameters> parameters;
    try{parameters=RigProfileV2::Parse(profile).ValidateCalibrationForEvaluationInSides(raster,render::Resampling::bilinear);}
    catch(const std::invalid_argument& e){Refuse(out,Refusal::profile_invalid,std::string("the new profile cannot be used over the new raster: ")+e.what());return;}
    report.profile_looked=true;

    // 5. the seam and the creation check
    std::uint32_t column;FixedSeamOrigin origin;
    if(in.seam==SeamPlacement::keep_previous){
        column=in.active.seam.column;origin=FixedSeamOrigin::operator_set;
        if(column>=raster.width_pixels){Refuse(out,Refusal::creation_check_failed,"the previous seam column is outside the new raster");return;}
    }else{
        try{column=FixedCompositeProvisionalSeamColumn(*parameters);}
        catch(const std::invalid_argument& e){
            out.display.target_cover_shortfall=UncoveredRows(render::DocumentOutputToCamera(raster,parameters->camera_a),render::DocumentOutputToCamera(raster,parameters->camera_b),raster,true);
            Refuse(out,Refusal::band_uncovered,std::string("the new profile has no overlap band: ")+e.what(),BandReasonOf(out.display.target_cover_shortfall));
            return;
        }
        origin=FixedSeamOrigin::band_center_provisional;
    }
    const Plan plan{profile,FixedCompositeProfileFileName(in.hash(Bytes(profile))),raster,column,origin,*parameters};
    FillNew(out.display,plan);
    try{
        report.allowed_top={};report.allowed_bottom={};
        if(const auto allowed=RowsAllowedByTheMoveOfBoth(in.active.raster,parent.parameters.camera_a,camera_a_after,[&]{auto b=parent.parameters.camera_b;b.document_to_image=report.before[1];return b;}(),
            camera_b_after,static_cast<double>(in.active.seam.column),static_cast<double>(column))){
            report.has_allowed_rows=true;
            report.allowed_top={allowed->a.top,allowed->b.top};report.allowed_bottom={allowed->a.bottom,allowed->b.bottom};
        }
    }catch(const std::invalid_argument&){}   // a diagnostic: it is left out when the mappings cannot be made

    Announce(in,Stage::check);
    report.creation_looked=true;
    FixedCompositeV3Request request;
    request.profile_file=plan.profile_name;request.profile_bytes=plan.profile_bytes;request.policy_sha256=in.active.source.policy_sha256;
    request.sequence=in.active.revision.sequence+1;request.parent_sha256=in.active_sha256;
    request.change.kind=FixedCompositeRevisionKind::recalibrated;request.change.report_sha256=out.estimate_record_sha256;request.change.pair_id=in.pair_id;
    request.orientation=in.active.orientation;request.placement=in.active.placement;request.raster=plan.raster;
    request.seam_column=plan.seam_column;request.seam_origin=plan.seam_origin;
    request.registration=in.active.registration;request.seam_gate=in.active.seam_gate;request.revision_rules=in.active.revision_rules;
    CreationCheckDetailsV3 details;
    std::optional<FixedCompositeConditionV3> condition;
    try{
        // The record is made with the ranges whole; the check looks at it with the ranges held to the share that the range was decided over.
        FixedCompositeCreationCheckV3 check=MakeFixedCompositeCreationCheckV3(&details,CreationCheckOptionsV3{in.layer_two});
        if(in.alignment_range_share<1.0)
            check=[whole=std::move(check),share=in.alignment_range_share](const FixedCompositeConditionV3& made,const FixedCompositeProfileBinding& binding){
                whole(ConditionHeldTo(made,share),binding);
            };
        condition=MakeFixedCompositeConditionV3(request,in.now,in.hash,check);
    }catch(const std::invalid_argument& e){
        std::string what=e.what();
        // A profile or a record that the readers refuse is not the check's failure.
        Refuse(out,what.find("creation check")!=std::string::npos || what.find("fixed composite creation v3")!=std::string::npos?Refusal::creation_check_failed:Refusal::profile_invalid,what);
        return;
    }
    std::string text=FormatFixedCompositeConditionV3(*condition)+"\n";
    std::string sha256=in.hash(Bytes(text));
    try{
        auto binding=BindFixedCompositeProfileV3(*condition,plan.profile_bytes,in.hash);
        out.candidate=Candidate{plan.profile_bytes,plan.profile_name,*condition,std::move(text),std::move(sha256),std::move(binding),std::move(details)};
    }catch(const std::invalid_argument& e){Refuse(out,Refusal::profile_invalid,e.what());return;}

    // 6. the right edge, on the candidate's own matrices and range
    mat::RightEdgeInputs edge;
    edge.document_to_image=matrices.document_to_image;
    for(std::size_t c=0;c<2;++c)edge.intrinsics[c]=stage.camera[c].intrinsics;
    edge.choice=report.stage.numbering.candidates[0].choice;
    edge.turns_to_drawing=report.stage.frame.turns_to_drawing;
    edge.nodes=mi.intersections;
    edge.right_mm=static_cast<double>(raster.region_um.right)/1000.0;
    edge.top_mm=static_cast<double>(raster.region_um.top)/1000.0;
    edge.bottom_mm=static_cast<double>(raster.region_um.bottom)/1000.0;
    report.right_edge=mat::RightEdgeOnCandidate(edge);
    report.right_edge_looked=true;
    // A right edge that was measured and is over its line stops the candidate, as before, unless the lines are offered (MatLinePolicy::offer): then the
    // candidate stays and the report says that it is past the line. One that could not be measured (the grid of
    // the mat does not reach it, or the measurement's error is over its own line) does not refuse the candidate (#468): the findings stay in
    // `report.right_edge`, and the job offers the candidate as one whose right edge was not confirmed, for the person to decide on the sample.
    if(report.right_edge.measured && !report.right_edge.findings.empty()){
        if(in.mat_line_policy!=MatLinePolicy::offer){out.candidate.reset();RefuseByMat(out,report,report.right_edge.findings);return;}
        report.over_line.insert(report.over_line.end(),report.right_edge.findings.begin(),report.right_edge.findings.end());
    }
}
}

MatCandidateInputs MatInputsFromReadings(const std::array<MatGridReading,2>& readings){
    for(const auto& reading:readings)
        if(!reading.measured)throw std::invalid_argument("a grid reading that was refused is not turned into inputs of the mat stage");
    MatCandidateInputs out;
    for(std::size_t c=0;c<2;++c){
        out.stage.camera[c].lattice_to_plane=readings[c].lattice_to_plane;
        out.stage.camera[c].method_spread_deg=readings[c].method_spread_deg;
        out.intersections[c]=readings[c].nodes;
        out.fit[c]=readings[c].fit;
    }
    return out;
}

namespace {
// The stage's inputs as the mat path reads them: the caller's, with the intrinsics, the picture's size and the matrices before taken from the profile and the active revision
// (the stage, the raster and the screen read the same "before").
// `lines`: the caller's policy for the lines; the stage reads only what it says of the tilt, and every stage of one call reads the same.
mat::Inputs PrepareMatStage(const MatCandidateInputs& mi,const FixedCompositeProfileBinding& parent,const std::array<render::Matrix3,2>& before,MatLinePolicy lines){
    mat::Inputs stage=mi.stage;
    stage.tilt_line_refuses=lines==MatLinePolicy::stop;
    const std::array<const render::CameraProjection*,2> cameras{&parent.parameters.camera_a,&parent.parameters.camera_b};
    for(std::size_t c=0;c<2;++c){
        const auto& k=cameras[c]->intrinsics;
        stage.camera[c].intrinsics={k.fx_pixels,k.fy_pixels,k.cx_pixels,k.cy_pixels};
        stage.camera[c].image_width=static_cast<std::uint32_t>(kD810SensorWidthPixels);
        stage.camera[c].image_height=static_cast<std::uint32_t>(kD810SensorHeightPixels);
        stage.camera[c].current_document_to_image=before[c];
    }
    return stage;
}
}

Proposal ProposeFromMat(const Inputs& in,const MatCandidateInputs& mi,std::string estimate_record_text){
    ValidateInputs(in,false);
    if(!(in.alignment_range_share>0) || in.alignment_range_share>1.0)Reject("the share of the registration's ranges is not in (0, 1]");
    // The root may end above the active revision: a range decided anew (#470) can reach below the first calibration's. The bottom cut is then 0.
    Proposal out;
    const auto parent=BindFixedCompositeProfileV3(in.active,in.profile_bytes,in.hash);
    const auto facts=FactsOf(in.profile_bytes);
    MatReport report;
    report.before=CurrentMatricesOf(in.active,parent);
    // The stage reads the same "before" as the raster and the screen, and the profile's own intrinsics.
    mat::Inputs stage=PrepareMatStage(mi,parent,report.before,in.mat_line_policy);
    out.estimate_record_text=std::move(estimate_record_text);
    out.estimate_record_sha256=in.hash(Bytes(out.estimate_record_text));
    FillPrevious(out.display,in.active);
    RunMatPath(in,mi,parent,facts,stage,out,report);
    FillMatDisplay(out.display,report,stage);
    out.mat=std::move(report);
    return out;
}

MatSamples MatSamplesOf(const FixedCompositeConditionV3& active,const FixedCompositeProfileBinding& parent){
    MatSamples out;
    const Point centre=content_registration::SurfaceOriginMm(active.raster,active.seam.column);
    for(int i=-2;i<=2;++i)
        for(int j=-2;j<=2;++j)out.numbering_band.push_back({centre.x+10.0*static_cast<double>(i),centre.y+10.0*static_cast<double>(j)});
    const auto before=CurrentMatricesOf(active,parent);
    const auto& region=active.raster.region_um;
    const double left=static_cast<double>(region.left)/1000.0,right=static_cast<double>(region.right)/1000.0;
    const double top=static_cast<double>(region.top)/1000.0,bottom=static_cast<double>(region.bottom)/1000.0;
    const double width=static_cast<double>(kD810SensorWidthPixels),height=static_cast<double>(kD810SensorHeightPixels);
    for(int j=0;top+10.0*static_cast<double>(j)<=bottom;++j)
        for(int i=0;left+10.0*static_cast<double>(i)<=right;++i){
            const double x=left+10.0*static_cast<double>(i),y=top+10.0*static_cast<double>(j);
            const int camera=x<centre.x?0:1;
            Point at{};
            if(!render::TryTransform(before[static_cast<std::size_t>(camera)],{x,y},at))continue;
            if(at.x>=0 && at.x<=width-1 && at.y>=0 && at.y<=height-1)out.frame_samples.push_back({x,y,camera});
        }
    return out;
}

mat::NumberingResult PaperNumberingOf(const Inputs& in,const MatCandidateInputs& mi,const PoseParameters& wide_pose){
    ValidateInputs(in,false);
    const auto parent=BindFixedCompositeProfileV3(in.active,in.profile_bytes,in.hash);
    const auto before=CurrentMatricesOf(in.active,parent);
    mat::Inputs stage=PrepareMatStage(mi,parent,before,in.mat_line_policy);
    stage.camera[1].current_document_to_image=PoseModel(parent.parameters.camera_b).CameraHomography(wide_pose);
    stage.choice.reset();
    return mat::NumberFromCurrent(stage);
}

PaperShift PaperShiftOf(const content_registration::RegistrationResult& estimate,const content_registration::RegistrationLimits& limits){
    PaperShift out;
    const auto& coarse=estimate.diagnostics.coarse_shift;
    if(coarse.determined){
        out.state=PaperShiftState::measured;
        out.pose.tx_mm=coarse.pose.tx_mm;out.pose.ty_mm=coarse.pose.ty_mm;
        return out;
    }
    const auto assessed=content_registration::AssessEvidenceShortage(estimate,limits);
    if(assessed.shortage_only){
        out.state=PaperShiftState::not_measured;
        if(!estimate.reasons.empty())out.reason=estimate.reasons.front();
    }else{
        out.state=PaperShiftState::doubtful;
        out.reason=assessed.doubt;
    }
    return out;
}

PaperShift MeasurePaperShift(const Inputs& in,const std::array<render::Matrix3,2>& matrices){
    ValidateInputs(in,true);
    const auto parent=BindFixedCompositeProfileV3(in.active,in.profile_bytes,in.hash);
    auto camera_a=parent.parameters.camera_a;camera_a.document_to_image=matrices[0];
    auto camera_b=parent.parameters.camera_b;camera_b.document_to_image=matrices[1];
    const render::DocumentRenderParameters parameters(in.active.raster,camera_a,camera_b,parent.parameters.layout,parent.parameters.resampling);
    content_registration::RegistrationSettings settings;
    const auto& g=in.active.registration.geometry;
    settings.geometry={in.active.seam.column,kSeamBlendDesign.width_pixels,g.omega_margin_px,g.guard_px,g.band_half_width_px};
    settings.envelope=in.active.registration.envelope;settings.limits=in.active.registration.limits;settings.design=in.design;
    settings.surface_envelope=std::nullopt;   // six degrees: the paper is taken to lie on the table
    settings.base_pose=PoseParameters{};
    content_registration::RegistrationResult estimate;
    try{
        content_registration::ValidateRegistrationSettings(settings);
        estimate=content_registration::EstimateRegistration(*in.camera_a,*in.camera_b,parameters,settings,in.thread_count,in.control);
    }catch(const std::invalid_argument&){
        PaperShift failed;
        failed.state=PaperShiftState::doubtful;failed.reason="estimate-failed";
        return failed;
    }
    return PaperShiftOf(estimate,in.active.registration.limits);
}

namespace {
// The record of what the mat path measured, which the revision's reportSha256 is the hash of: so it holds only what is known before the candidate is made. The
// readings of the two cameras (the grid evidence), the numbering that the current calibration alone gives and the one from the paper's content (R1's pose), R1,
// the shape and the frame of the stage, and the paper's shift. What comes after the candidate (the bottom cut, the right edge, the lines, the check, the sample)
// is in the job's report, not here.
std::string MatEstimateRecordText(const Inputs& in,const std::array<MatGridReading,2>& readings,const std::array<std::string,2>& mat_original_sha256,const WideStart& wide,
    const mat::NumberingResult& current,const mat::NumberingResult& paper,const mat::Result* stage,const std::optional<PaperShift>& shift){
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s<<std::setprecision(17);
    const auto num=[](double v)->std::string{
        if(!std::isfinite(v))return "null";
        std::ostringstream o;o.imbue(std::locale::classic());o<<std::setprecision(17)<<v;
        auto text=o.str();
        if(text.find_first_of("eE")!=std::string::npos){   // plain numbers only, as the other records
            char buffer[400];
            const auto r=std::to_chars(buffer,buffer+sizeof buffer,v,std::chars_format::fixed);
            if(r.ec==std::errc{})text.assign(buffer,r.ptr);
        }
        return text;
    };
    const auto numbering=[&](const mat::NumberingResult& n){
        std::string t="{\"decided\":"+std::string(n.decided?"true":"false")+",\"currentTurnDecided\":"+(n.current_turn_decided?"true":"false")+",\"candidates\":[";
        for(std::size_t k=0;k<n.candidates.size();++k){
            const auto& c=n.candidates[k];
            t+=std::string(k?",":"")+"{\"turns\":"+std::to_string(c.choice.turns)+",\"shiftX\":"+std::to_string(c.choice.shift_x)+",\"shiftY\":"+std::to_string(c.choice.shift_y)+
               ",\"fractionX\":"+num(c.fraction.x)+",\"fractionY\":"+num(c.fraction.y)+",\"spreadCells\":"+num(c.spread_cells)+"}";
        }
        return t+"]}";
    };
    // Everything that belongs to a camera is written under that camera's alias, in alias order, whichever side it is on; the roles name the aliases of the
    // bodies on the left (the reference) and on the right (the target). The inputs and the readings come in slots.
    const auto placement=PlacementOfCondition(in.active);
    const auto originals=AliasValuesOfSlots(placement,std::array<std::string,2>{in.original_a_sha256,in.original_b_sha256});
    const auto mat_originals=AliasValuesOfSlots(placement,mat_original_sha256);
    const auto grid_readings=AliasValuesOfSlots(placement,std::array<const MatGridReading*,2>{&readings[0],&readings[1]});
    s<<"{\"schema\":\""<<kMatEstimateRecordSchema<<"\",\"pairId\":\""<<in.pair_id<<"\",\"referenceCamera\":\""<<AliasAt(placement,RigSide::left)<<"\",\"targetCamera\":\""<<AliasAt(placement,RigSide::right)
     <<"\",\"originalSha256\":{\""<<RigBodyAlias(originals[0].body)<<"\":\""<<originals[0].value<<"\",\""<<RigBodyAlias(originals[1].body)<<"\":\""<<originals[1].value<<"\"}"
     <<",\"matOriginalSha256\":{\""<<RigBodyAlias(mat_originals[0].body)<<"\":\""<<mat_originals[0].value<<"\",\""<<RigBodyAlias(mat_originals[1].body)<<"\":\""<<mat_originals[1].value<<"\"},\"grid\":{";
    for(std::size_t c=0;c<2;++c){
        const auto& r=*grid_readings[c].value;
        s<<(c?",":"")<<"\""<<RigBodyAlias(grid_readings[c].body)<<"\":{\"tiltDeg\":"<<num(r.tilt_deg)<<",\"methodSpreadDeg\":"<<num(r.method_spread_deg)<<",\"fitRmsPx\":"<<num(r.fit.rms_px)
         <<",\"fitMaxPx\":"<<num(r.fit.max_px)<<",\"fitPoints\":"<<r.fit.points<<",\"visibleFraction\":"<<num(r.visible_fraction)<<",\"nodes\":"<<r.nodes.size()<<",\"latticeToPlane\":[";
        for(std::size_t i=0;i<r.lattice_to_plane.size();++i)s<<(i?",":"")<<num(r.lattice_to_plane[i]);
        s<<"]}";
    }
    s<<"},\"wideSearch\":{\"txMm\":"<<num(wide.pose.tx_mm)<<",\"tyMm\":"<<num(wide.pose.ty_mm)<<",\"rzDeg\":"<<num(wide.pose.rz_deg)<<",\"tilesAgreed\":"<<wide.tiles_agreed
     <<",\"correspondences\":"<<wide.correspondences<<"},\"numberingFromCurrent\":"<<numbering(current)<<",\"numberingFromPaper\":"<<numbering(paper)<<",\"stage\":";
    if(stage){
        s<<"{\"cellMm\":"<<num(stage->frame.cell_mm)<<",\"angleDeg\":"<<num(stage->frame.angle_deg)<<",\"turnsToDrawing\":"<<stage->frame.turns_to_drawing
         <<",\"stretchRatio\":"<<num(stage->shared_shape.stretch_ratio)<<",\"cameraBMoveFromCurrentMm\":"<<num(stage->frame.residual_max_mm[1])<<"}";
    }else s<<"null";
    s<<",\"paperShift\":";
    if(shift){
        const char* state=shift->state==PaperShiftState::measured?"measured":shift->state==PaperShiftState::not_measured?"not-measured":"doubtful";
        s<<"{\"state\":\""<<state<<"\",\"txMm\":"<<num(shift->pose.tx_mm)<<",\"tyMm\":"<<num(shift->pose.ty_mm)<<",\"rzDeg\":"<<num(shift->pose.rz_deg)<<",\"reason\":\""<<shift->reason<<"\"}";
    }else s<<"null";
    s<<"}";
    return s.str();
}
}

std::optional<NumberingByPaper> FindNumberingByPaper(const Inputs& in,const MatCandidateInputs& mi,const PaperShift& shift,double cell_mm,
    const std::function<PaperShift(const mat::NumberChoice&,const std::array<render::Matrix3,2>&)>& shift_against){
    if(shift.state!=PaperShiftState::measured || !(cell_mm>0) || !std::isfinite(cell_mm) || !mi.stage.choice || !shift_against)return std::nullopt;
    if(!std::isfinite(shift.pose.tx_mm) || !std::isfinite(shift.pose.ty_mm))return std::nullopt;
    if(std::abs(shift.pose.tx_mm/cell_mm)>kMatNumberingMoveMostCells+0.5 || std::abs(shift.pose.ty_mm/cell_mm)>kMatNumberingMoveMostCells+0.5)return std::nullopt;
    const auto whole_cells=[](const PaperShift& s,double cell){return std::array<long,2>{std::lround(s.pose.tx_mm/cell),std::lround(s.pose.ty_mm/cell)};};
    const auto cells=whole_cells(shift,cell_mm);
    if(cells[0]==0 && cells[1]==0)return std::nullopt;
    // How the axes and the signs of the shift lie in the grid's numbering is not assumed: each way is tried.
    std::vector<std::array<long,2>> moves;
    for(const auto& base:{std::array<long,2>{cells[0],cells[1]},std::array<long,2>{cells[1],cells[0]}})
        for(const long sx:{1L,-1L})
            for(const long sy:{1L,-1L}){
                const std::array<long,2> move{sx*base[0],sy*base[1]};
                if(std::find(moves.begin(),moves.end(),move)==moves.end())moves.push_back(move);
            }
    const auto parent=BindFixedCompositeProfileV3(in.active,in.profile_bytes,in.hash);
    const auto before=CurrentMatricesOf(in.active,parent);
    std::optional<NumberingByPaper> best;
    double least_mm=0;
    for(const auto& move:moves){
        MatCandidateInputs trial=mi;
        trial.stage.choice->shift_x+=static_cast<int>(move[0]);trial.stage.choice->shift_y+=static_cast<int>(move[1]);
        // The same policy for the tilt as the runs of the path: a tilt that is offered there does not keep the numbering from being looked for here.
        auto stage=PrepareMatStage(trial,parent,before,in.mat_line_policy);
        const auto built=mat::Build(stage);
        if(!built.ok || !built.matrices || !(built.frame.cell_mm>0))continue;
        const auto again=shift_against(*trial.stage.choice,built.matrices->document_to_image);
        if(Stopped(in))return std::nullopt;
        if(again.state!=PaperShiftState::measured || !std::isfinite(again.pose.tx_mm) || !std::isfinite(again.pose.ty_mm))continue;
        const auto left=whole_cells(again,built.frame.cell_mm);
        if(left[0]!=0 || left[1]!=0)continue;
        const double mm=std::hypot(again.pose.tx_mm,again.pose.ty_mm);
        if(!best || mm<least_mm){
            best=NumberingByPaper{*trial.stage.choice,{static_cast<int>(move[0]),static_cast<int>(move[1])},again};
            least_mm=mm;
        }
        if(!mat::JudgePaperShift(again.pose.tx_mm,again.pose.ty_mm,built.frame.cell_mm))break;
    }
    return best;
}

void JudgeMatCheck(Proposal& proposal,const PaperShift& shift,const content_registration::RegistrationLimits& limits){
    const auto& v=proposal.verification;
    if(v.state==content_registration::RegistrationState::verified && v.passed){proposal.ready=true;return;}
    if(v.state==content_registration::RegistrationState::verified){
        Refuse(proposal,Refusal::reestimate_displacement,"verification: the estimate on the new profile still moves the seam by "+Num(v.seam_displacement_px)+
            " px (the line is "+Num(v.limit_px)+" px)");
        // The estimate held and found what is left at the seam: the candidate stays in the proposal with this one refusal, and the job offers it with the
        // number for the person to decide (#468). A capture corrects a displacement of this kind from its own photographs.
        return;
    }
    std::string reasons;
    for(const auto& x:v.reasons)reasons+=(reasons.empty()?"":",")+x;
    const std::string checked="verification: "+std::string(content_registration::RegistrationStateCode(v.state))+" ["+reasons+"]";
    // What the check found is classed by the job (ClassifyProposal). The mark says only what the rule before #470 did with such a candidate.
    const bool shortage_only=v.state==content_registration::RegistrationState::undetermined &&
        content_registration::AssessEvidenceShortage(v.reasons,v.evidence,limits).shortage_only;
    const bool shift_confirms=shift.state==PaperShiftState::measured && !(proposal.mat && proposal.mat->paper_shift_left_out);
    proposal.kept_despite_check=!shortage_only || !shift_confirms;
    // With neither the paper's shift measured nor this check made, the numbering is the one that R1's pose gave and nothing on the paper confirms it
    // (a whole cell off would show there). The candidate stays all the same: a calibration is not stopped for want of marks on the paper. The job offers
    // it with the warning that says so, and the person looks at the seam of the sample.
    // A check that did not pass for another reason than a shortage of marks keeps the candidate as well: whether such a candidate is offered is the
    // job's decision (its policy for a finding that says "checked and it looked wrong"), not the computation's.
    Refuse(proposal,Refusal::reestimate_not_verified,checked);
}

// The start that the grid of the mat agrees with, among every start that the rough search tried (#468). The search chooses the start with the most agreeing
// tiles, and on a paper with repeating content a wrong start can win. The grid is a witness that the content cannot fool: only a pose that puts camera B
// within a small part of a cell of what both cameras read of the grid can be numbered. A start is taken when the grid numbers its pose and every other
// start that the grid numbers gives the same numbering; two starts numbered differently leave no witness, and nothing is taken.
std::optional<std::pair<WideStart,mat::NumberingResult>> MatAgreedStart(const Inputs& in,const render::DocumentRenderParameters& parent,const MatCandidateInputs& mi){
    std::optional<std::pair<WideStart,mat::NumberingResult>> found;
    for(auto& start:WideStartsOn(in,parent,true)){
        if(!start.determined)continue;
        auto numbering=PaperNumberingOf(in,mi,start.pose);
        if(!numbering.decided)continue;
        if(found){
            const auto& x=found->second.candidates[0].choice;const auto& y=numbering.candidates[0].choice;
            if(x.turns!=y.turns || x.shift_x!=y.shift_x || x.shift_y!=y.shift_y)return std::nullopt;
            continue;
        }
        found.emplace(std::move(start),std::move(numbering));
    }
    return found;
}

namespace {
// A candidate that the rule before #470 dropped after its check (Proposal::kept_despite_check), and one that it kept.
bool HeldBackCandidate(const Proposal& p){return p.candidate.has_value() && p.kept_despite_check;}
bool CheckedCandidate(const Proposal& p){return p.candidate.has_value() && !p.kept_despite_check;}
// Whether a run of the path ended because the range of the output or the creation check could not hold over the registration's ranges.
bool EndsOnTheRanges(const Proposal& p){
    if(p.candidate || p.refusals.empty())return false;
    const Refusal reason=p.refusals.front();
    return reason==Refusal::creation_check_failed || reason==Refusal::band_uncovered || reason==Refusal::range_collapsed;
}
}

// The ranges of the registration whole first. When that leaves no candidate because the range of the output or the creation check cannot
// hold over them (two cameras whose covers overlap by little: the seam cannot stay inside the overlap wherever the right camera may be in
// its whole range), the path is run again with the ranges held to a share of themselves, the largest share first. A calibration is what a
// person asks for after a camera was moved: it is not refused for the camera having moved. The candidate of such a run says the share
// (Proposal::alignment_range_share) and the job offers it with that warning. Its record keeps the ranges whole; a mapping of a later
// capture that leaves the overlap is told by the check of each capture (CheckRegisteredMappingCover), as for any mapping.
Proposal ChooseAmongShares(const ShareRuns& runs,double asked_share){
    const auto was_stopped=[&](const Proposal& p){
        return runs.stop_asked() || std::find(p.refusals.begin(),p.refusals.end(),Refusal::stopped)!=p.refusals.end();
    };
    // `ended`: whether a run inside the call that gave `p` ended on the ranges, also when a later run of the same share ended on something else
    // (a camera turned a quarter ends with the run that follows the revision before, which can end on the sheet or on the size of the range).
    const auto on_the_ranges=[&](const Proposal& p,bool ended){
        if(p.candidate || was_stopped(p))return false;
        return EndsOnTheRanges(p) || ended;
    };
    auto whole=runs.run(asked_share);
    if(asked_share<1.0 || !on_the_ranges(whole,runs.ended_on_the_ranges()))return whole;
    // A larger share can hold on fewer rows than a smaller one (covers that overlap by less at one end): a candidate whose range decided anew
    // holds most of the rows that both cameras see is taken at once; otherwise the smaller shares are tried too, and the candidate with the
    // most rows is the answer. A run that ends on something else than the ranges is kept as the answer of last resort.
    // A candidate of the kind that used to be dropped after its check is taken at once only when it holds most of the rows (the matrices do not
    // depend on the share, so the check of a smaller share reads the same ones); otherwise a checked candidate of a smaller share goes before it.
    const auto holds_most_rows=[](const Proposal& p){
        if(!p.mat || !p.mat->range_anew || !p.mat->range_anew_seen)return true;
        const auto& region=p.candidate->condition.raster.region_um;
        return static_cast<double>(region.bottom-region.top)/1000.0>=kNarrowedShareRowsEnough*(p.mat->range_anew_seen->bottom_mm-p.mat->range_anew_seen->top_mm);
    };
    std::optional<Proposal> most_rows,most_rows_weak,other;
    const auto taller=[](const Proposal& p,const std::optional<Proposal>& than){
        return !than || p.candidate->condition.raster.height_pixels>than->candidate->condition.raster.height_pixels;
    };
    // The runs over the ranges whole may have ended on the ranges before the paper's shift was measured. When a run of a share is the first to
    // move the numbering by the paper's content (FindNumberingByPaper), the ranges whole are asked once more with that numbering before a share
    // is taken: a numbering that was off, and not covers that overlap by little, may be all that kept them from holding.
    // A candidate of that run of the kind that used to be dropped after its check is not taken before a checked candidate of the share that moved
    // the numbering (that one is then judged as any share's candidate).
    bool whole_asked_again=runs.numbering_moved();
    std::optional<Proposal> whole_again_weak;
    for(const double share:kNarrowedAlignmentShares){
        auto narrowed=runs.run(share);
        const bool ended=runs.ended_on_the_ranges();
        if(was_stopped(narrowed))return narrowed;
        if(!whole_asked_again && runs.numbering_moved()){
            whole_asked_again=true;
            auto again=runs.run(1.0);
            if(was_stopped(again) || CheckedCandidate(again) || (HeldBackCandidate(again) && !CheckedCandidate(narrowed)))return again;
            if(HeldBackCandidate(again))whole_again_weak=std::move(again);
        }
        if(on_the_ranges(narrowed,ended))continue;
        narrowed.alignment_range_share=share;
        if(!narrowed.candidate){
            if(!other)other=std::move(narrowed);
            continue;
        }
        if(holds_most_rows(narrowed))return narrowed;
        if(HeldBackCandidate(narrowed)){if(taller(narrowed,most_rows_weak))most_rows_weak=std::move(narrowed);}
        else if(taller(narrowed,most_rows))most_rows=std::move(narrowed);
    }
    if(most_rows)return std::move(*most_rows);
    if(whole_again_weak)return std::move(*whole_again_weak);
    if(most_rows_weak)return std::move(*most_rows_weak);
    if(other)return std::move(*other);
    return whole;
}

namespace {
// The code that a run of the path ended on, for Proposal::range_anew_fallback: the first refusal's code, and its lower-level reason after a colon.
std::string EndedOn(const Proposal& p){
    if(p.refusals.empty())return std::string("no-candidate");
    std::string code(RefusalCode(p.refusals.front()));
    if(const auto reason=p.refusal_reason.find(p.refusals.front());reason!=p.refusal_reason.end() && !reason->second.empty())code+=":"+reason->second;
    return code;
}
}

// How the range of the output is decided for one share of the registration's ranges: which runs of the path are made, in which order, and which
// answers. The runs are given (RangeRuns), so that the choice can be told apart from the path itself.
Proposal ChooseAmongRanges(const RangeRuns& runs,const Inputs& held){
    const auto ended_on=[](const Proposal& p){return EndedOn(p);};
    const auto was_stopped=[&](const Proposal& p){
        return runs.stop_asked() || std::find(p.refusals.begin(),p.refusals.end(),Refusal::stopped)!=p.refusals.end();
    };
    // A candidate that the rule before #470 dropped after its check (Proposal::kept_despite_check), and one that it kept. Where the path is run
    // more than once, a run that gives the second kind is the answer as it always was; the first kind is held back and is the answer only when
    // no later run gives the second (it used to end with no candidate there).
    const auto weak=[](const Proposal& p){return HeldBackCandidate(p);};
    const auto strong=[](const Proposal& p){return CheckedCandidate(p);};
    std::optional<Proposal> kept;
    const auto keep=[&](const Proposal& p,const std::string& fallback){
        if(!weak(p) || kept)return;
        kept=p;kept->range_anew_fallback=fallback;
    };
    if(!held.raster_anew){
        // The range that follows the revision before. A revision whose range was decided anew holds every row that the cameras could give
        // then, so a camera that has moved a little since cannot follow it: when this run ends without a candidate on the range itself (not
        // on the mat, the estimate or a stop), the range is decided anew as the last stage (#470), from the two bases in turn. A candidate of
        // that stage passed the same checks as any other; when it gives none either, the refusal of the first run is the answer.
        auto follow=runs.run(held);
        const auto on_the_range=[](const Proposal& p){
            if(p.refusals.empty())return false;
            switch(p.refusals.front()){
                case Refusal::band_uncovered: case Refusal::range_collapsed: case Refusal::raster_too_large:
                case Refusal::raster_outside_sheet: case Refusal::creation_check_failed: return true;
                default: return false;
            }
        };
        if(follow.candidate || was_stopped(follow) || !on_the_range(follow) || !RasterMayBeDecidedAnew(held.raster,held.seam))return follow;
        std::string fallback="follow:"+ended_on(follow);
        for(const AnewBase base:{AnewBase::cameras,AnewBase::right_in_sheet}){
            Inputs last=held;
            last.raster_anew=true;last.raster_anew_base=base;
            auto anew=runs.run(last);
            if(strong(anew) || was_stopped(anew)){anew.range_anew_fallback=fallback;return anew;}
            keep(anew,fallback);
            fallback+="|"+ended_on(anew);
        }
        if(kept)return std::move(*kept);
        follow.range_anew_fallback=fallback;
        return follow;
    }

    // The range decided anew (#470). When that run leaves no candidate, the path is run again with the active revision's range, so that a
    // calibration is never worse off than it was before the range was decided anew. Not after a stop, and not when the run ended before the
    // range was looked at (the mat stage or the paper's shift refused: the other range would end at the same place).
    // Between the two, the range is decided anew once more from the narrower base (AnewBase::right_in_sheet): a right edge too far out, or a
    // base of too many pixels, does not cost what was gained above and below the sheet.
    const auto goes_on=[&](const Proposal& p){return !strong(p) && !was_stopped(p) && p.mat && p.mat->range_anew;};
    // How much of the active revision's range the candidate `p` gives up against the candidate `than` (EdgesGivenUpMm on the two ranges).
    const auto gives_up_against=[&](const Proposal& p,const Proposal& than){
        return EdgesGivenUpMm(p.candidate->condition.raster.region_um,than.candidate->condition.raster.region_um,held.active.raster.region_um);
    };
    // A checked candidate of a range decided anew (from either base) that, by the path's own measure, ends inside the range that follows the
    // revision (within the revision's range) by more than the tolerance: the following run is asked as well (Inputs::raster_anew_keeps_rows), and
    // answers when it is checked and its range really keeps more than the tolerance of what the anew one gives up. Deciding the range anew does
    // not cost a calibration what following the revision would have kept.
    const auto rows_kept=[&](Proposal decided)->Proposal{
        if(!held.raster_anew_keeps_rows || !strong(decided) || !decided.mat || !(decided.mat->range_anew_gives_up_mm>kRangeAnewGivesUpToleranceMm))return decided;
        Inputs follow=held;
        follow.raster_anew=false;
        auto following=runs.run(follow);
        if(was_stopped(following))return following;
        if(strong(following) && gives_up_against(decided,following)>kRangeAnewGivesUpToleranceMm){following.range_anew_fallback="rows";return following;}
        return decided;
    };
    auto anew=runs.run(held);
    if(!goes_on(anew))return rows_kept(std::move(anew));
    keep(anew,std::string());
    std::string fallback=ended_on(anew);
    if(held.raster_anew_base==AnewBase::cameras){
        Inputs narrower=held;
        narrower.raster_anew_base=AnewBase::right_in_sheet;
        auto second=runs.run(narrower);
        if(!goes_on(second)){second.range_anew_fallback=fallback;return rows_kept(std::move(second));}
        keep(second,fallback);
        fallback+="|"+ended_on(second);
    }
    Inputs follow=held;
    follow.raster_anew=false;
    auto again=runs.run(follow);
    again.range_anew_fallback=fallback;
    if(kept && !strong(again) && !was_stopped(again)){
        // Two candidates that are both held back after their check: the one of the range decided anew answers, unless it gives up more than the
        // tolerance of the revision's range against the following one (Inputs::raster_anew_keeps_rows).
        if(held.raster_anew_keeps_rows && weak(again) && gives_up_against(*kept,again)>kRangeAnewGivesUpToleranceMm){again.range_anew_fallback="rows";return again;}
        return std::move(*kept);
    }
    return again;
}

std::optional<Proposal> ChooseAmongLineRuns(std::vector<LineRun> ended,const LineRuns& runs){
    const auto was_stopped=[&](const Proposal& p){
        return runs.stop_asked() || std::find(p.refusals.begin(),p.refusals.end(),Refusal::stopped)!=p.refusals.end();
    };
    std::stable_sort(ended.begin(),ended.end(),[](const LineRun& x,const LineRun& y){return x.share>y.share;});
    std::optional<Proposal> held_back;
    double held_back_share=0;
    for(const auto& line_run:ended){
        if(held_back && line_run.share<held_back_share)break;
        auto p=runs.run(line_run);
        if(was_stopped(p))return p;
        if(!p.candidate)continue;
        p.alignment_range_share=line_run.share;
        if(CheckedCandidate(p))return p;
        if(!held_back){held_back=std::move(p);held_back_share=line_run.share;}
    }
    return held_back;
}

Proposal ProposeRecalibrationFromMat(const Inputs& in,const std::array<MatGridReading,2>& readings,const std::array<std::string,2>& mat_original_sha256,std::int64_t root_bottom_um){
    ValidateInputs(in,true);
    if(!(in.alignment_range_share>0) || in.alignment_range_share>1.0)Reject("the share of the registration's ranges is not in (0, 1]");
    for(const auto& sha:mat_original_sha256)
        if(!fixed_composite_detail::IsLowerHex64(sha))Reject("the SHA-256 of a photograph on the mat is not 64 lower-case hex digits");
    auto mi=MatInputsFromReadings(readings);
    mi.root_bottom_um=root_bottom_um;
    mi.original_sha256=mat_original_sha256;
    Proposal out;
    const auto parent=BindFixedCompositeProfileV3(in.active,in.profile_bytes,in.hash);

    // R1 on the pair with the drawing: where the paper's content says camera B is.
    Announce(in,Stage::wide_search);
    out.wide_performed=true;
    out.wide=WideStartOn(in,parent.parameters);
    if(Stopped(in)){Refuse(out,Refusal::stopped,"stopped after the wide search");return out;}

    // The numbering from R1's pose; what the current calibration alone would say is judged by the stage (choice_from_paper), and is kept in the record.
    auto samples=MatSamplesOf(in.active,parent);
    mi.stage.numbering_band=std::move(samples.numbering_band);
    mi.stage.frame_samples=std::move(samples.frame_samples);
    mi.stage.nominal_cell_mm=0;
    auto numbering=out.wide.determined?PaperNumberingOf(in,mi,out.wide.pose):mat::NumberingResult{};
    if(!numbering.decided){
        // The start that the search chose is not one that the grid of the mat can number (or the search chose none): the other starts that it tried are asked.
        if(auto agreed=MatAgreedStart(in,parent.parameters,mi)){out.wide=std::move(agreed->first);numbering=std::move(agreed->second);}
        if(Stopped(in)){Refuse(out,Refusal::stopped,"stopped after the wide search");return out;}
    }
    if(!out.wide.determined){Refuse(out,Refusal::no_overlap,"wide search: "+out.wide.reason,out.wide.reason);return out;}
    if(!numbering.decided){
        std::vector<mat::Finding> findings=numbering.findings;
        if(findings.empty())findings.push_back({mat::Refusal::invalid_input,-1});
        Refuse(out,Refusal::mat_refused,"the mat path refused: "+FindingsText(findings),std::string(mat::RefusalCode(findings.front().refusal)));
        return out;
    }
    const auto current=mat::NumberFromCurrent([&]{auto stage=PrepareMatStage(mi,parent,CurrentMatricesOf(in.active,parent),in.mat_line_policy);stage.choice.reset();return stage;}());
    mi.stage.choice=numbering.candidates[0].choice;
    mi.choice_from_paper=true;

    // The matrices of the mat stage, and so the paper's shift measured against them, depend on the numbering alone: not on how the range is decided
    // nor on the share of the registration's ranges. Each is measured once and kept for the later runs of the path.
    std::vector<std::pair<mat::NumberChoice,PaperShift>> shifts_measured;
    const auto same_choice=[](const mat::NumberChoice& x,const mat::NumberChoice& y){return x.turns==y.turns && x.shift_x==y.shift_x && x.shift_y==y.shift_y;};
    const auto shift_against=[&](const Inputs& run,const mat::NumberChoice& choice,const std::array<render::Matrix3,2>& matrices)->PaperShift{
        for(const auto& kept:shifts_measured)if(same_choice(kept.first,choice))return kept.second;
        auto measured=MeasurePaperShift(run,matrices);
        if(!Stopped(run))shifts_measured.emplace_back(choice,measured);
        return measured;
    };
    // The numbering that the paper's content agrees with (FindNumberingByPaper, #470). Looked at once, at the first run that measured a shift.
    bool numbering_by_paper_looked=false;
    std::optional<mat::NumberChoice> numbering_by_paper;
    std::array<int,2> numbering_moved_cells{};
    const auto look_for_numbering_by_paper=[&](const Inputs& run,const MatCandidateInputs& inputs,const PaperShift& shift,double cell_mm){
        const auto found=FindNumberingByPaper(run,inputs,shift,cell_mm,[&](const mat::NumberChoice& choice,const std::array<render::Matrix3,2>& matrices){
            return shift_against(run,choice,matrices);
        });
        if(!found)return;
        numbering_by_paper=found->choice;numbering_moved_cells=found->moved_cells;
    };
    const auto record_text=[&](const Inputs& run,const mat::Result* stage,const std::optional<PaperShift>& shift){
        auto text=MatEstimateRecordText(run,readings,mat_original_sha256,out.wide,current,numbering,stage,shift);
        // A numbering moved on the paper's word is in the record of the candidate; a record without it reads as it always did.
        if(numbering_by_paper && !text.empty() && text.back()=='}'){
            text.pop_back();
            text+=",\"numberingMovedCells\":["+std::to_string(numbering_moved_cells[0])+","+std::to_string(numbering_moved_cells[1])+"]}";
        }
        return text;
    };
    const auto marked=[&](Proposal p){
        p.wide_performed=true;p.wide=out.wide;
        if(numbering_by_paper && p.mat)p.mat->numbering_moved_cells=numbering_moved_cells;
        return p;
    };

    // The rest of the path, with the range decided as `run` says (Inputs::raster_anew); `inputs` is the path's own copy (it gets the paper's shift).
    const auto rest=[&](const Inputs& run,MatCandidateInputs inputs)->Proposal{
        if(numbering_by_paper)inputs.stage.choice=*numbering_by_paper;
        // The path once without the paper's shift, for the matrices that the shift is measured against; a refusal of it is the refusal of the whole.
        Announce(run,Stage::fine_fit);
        auto first=marked(ProposeFromMat(run,inputs,record_text(run,nullptr,std::nullopt)));
        if(!first.refusals.empty() || !first.mat || !first.mat->stage.matrices)return first;
        if(Stopped(run)){Refuse(first,Refusal::stopped,"stopped before the paper's shift");first.candidate.reset();return first;}
        auto shift=shift_against(run,*inputs.stage.choice,first.mat->stage.matrices->document_to_image);
        if(Stopped(run)){Refuse(first,Refusal::stopped,"stopped during the paper's shift");first.candidate.reset();return first;}
        if(!numbering_by_paper_looked){
            look_for_numbering_by_paper(run,inputs,shift,first.mat->stage.frame.cell_mm);
            if(Stopped(run)){Refuse(first,Refusal::stopped,"stopped during the paper's shift");first.candidate.reset();return first;}
            numbering_by_paper_looked=true;
            if(numbering_by_paper){
                // The path from its start with the numbering that the paper agrees with; a refusal of it is the refusal of the whole.
                inputs.stage.choice=*numbering_by_paper;
                first=marked(ProposeFromMat(run,inputs,record_text(run,nullptr,std::nullopt)));
                if(!first.refusals.empty() || !first.mat || !first.mat->stage.matrices)return first;
                if(Stopped(run)){Refuse(first,Refusal::stopped,"stopped before the paper's shift");first.candidate.reset();return first;}
                shift=shift_against(run,*inputs.stage.choice,first.mat->stage.matrices->document_to_image);
                if(Stopped(run)){Refuse(first,Refusal::stopped,"stopped during the paper's shift");first.candidate.reset();return first;}
            }
        }

        inputs.paper_shift=shift;
        auto second=marked(ProposeFromMat(run,inputs,record_text(run,&first.mat->stage,shift)));
        if(!second.refusals.empty() || !second.candidate)return second;
        if(Stopped(run)){Refuse(second,Refusal::stopped,"stopped after the creation check");second.candidate.reset();return second;}

        // The check of the new profile, as the path of one camera makes it: the estimator the way a capture runs it, on the pair with the drawing. A check that could
        // not be made for want of marks alone keeps the candidate (the job offers it as unchecked, with the refusal that says so) only when the paper's shift was measured;
        // since #470 the other ways not to pass keep it too (JudgeMatCheck), for the job to offer with a warning: marked as held back
        // (Proposal::kept_despite_check) where the rule before dropped it; a seam that still moves keeps it without the mark, as since #468.
        Announce(run,Stage::verify);
        second.verification=VerifyCandidate(run,*second.candidate);
        const auto& v=second.verification;
        if(Stopped(run) || std::find(v.reasons.begin(),v.reasons.end(),"time-budget")!=v.reasons.end()){
            Refuse(second,Refusal::stopped,"stopped during the verification");second.candidate.reset();return second;
        }
        JudgeMatCheck(second,shift,run.active.registration.limits);
        return second;
    };
    const auto ended_on=[](const Proposal& p){return EndedOn(p);};
    const auto was_stopped=[&](const Proposal& p){
        return Stopped(in) || std::find(p.refusals.begin(),p.refusals.end(),Refusal::stopped)!=p.refusals.end();
    };
    // Whether a run of the path ended because the range of the output or the creation check could not hold over the registration's ranges,
    // also when a later run of the same share ended on something else (a camera turned a quarter ends with the run that follows the revision
    // before, which can end on the sheet or on the size of the range).
    const auto ends_on_the_ranges=[](const Proposal& p){return EndsOnTheRanges(p);};
    bool ended_on_the_ranges=false;
    // The lines offered (MatLinePolicy::offer): the search below runs with the tilt offered and the other two lines still ending a run, and the
    // runs that ended on the bottom cut or on the right edge are kept here (the share, how the range was decided, its base), each once. They
    // are run once more with those lines offered only when the search leaves no candidate (the end of this function).
    std::vector<LineRun> ended_on_a_line;
    const auto ends_on_a_line=[](const Proposal& p){
        if(p.candidate || p.refusals.empty() || p.refusals.front()!=Refusal::mat_refused)return false;
        const auto reason=p.refusal_reason.find(Refusal::mat_refused);
        return reason!=p.refusal_reason.end() && (reason->second==mat::RefusalCode(mat::Refusal::bottom_cut_exceeded) ||
            reason->second==mat::RefusalCode(mat::Refusal::right_edge_exceeded));
    };
    const auto ranged_rest=[&](const Inputs& run)->Proposal{
        auto p=rest(run,mi);
        if(ends_on_the_ranges(p))ended_on_the_ranges=true;
        if(in.mat_line_policy==MatLinePolicy::offer && run.mat_line_policy!=MatLinePolicy::offer && ends_on_a_line(p)){
            const LineRun ended{run.alignment_range_share,run.raster_anew,run.raster_anew?run.raster_anew_base:AnewBase::cameras};
            if(std::none_of(ended_on_a_line.begin(),ended_on_a_line.end(),[&](const LineRun& x){return x.share==ended.share && x.raster_anew==ended.raster_anew && x.base==ended.base;}))
                ended_on_a_line.push_back(ended);
        }
        return p;
    };
    // Everything below this line for one share of the registration's ranges (`held` is `in` with that share): ChooseAmongRanges.
    RangeRuns range_runs;
    range_runs.run=[&](const Inputs& run){return ranged_rest(run);};
    range_runs.stop_asked=[&]{return Stopped(in);};
    const auto at_share=[&](const Inputs& held)->Proposal{return ChooseAmongRanges(range_runs,held);};

    // The choice among the shares of the registration's ranges (ChooseAmongShares): the ranges whole first, then the shares.
    ShareRuns runs;
    runs.run=[&](double share){
        Inputs held=in;
        held.alignment_range_share=share;
        // The search itself does not go past the bottom cut or the right edge: a candidate inside them is looked for first.
        if(held.mat_line_policy==MatLinePolicy::offer)held.mat_line_policy=MatLinePolicy::offer_tilt;
        ended_on_the_ranges=false;
        return at_share(held);
    };
    runs.ended_on_the_ranges=[&]{return ended_on_the_ranges;};
    runs.numbering_moved=[&]{return numbering_by_paper.has_value();};
    runs.stop_asked=[&]{return Stopped(in);};
    auto answer=ChooseAmongShares(runs,in.alignment_range_share);
    if(in.mat_line_policy!=MatLinePolicy::offer || answer.candidate || was_stopped(answer) || ended_on_a_line.empty())return answer;

    // The search left no candidate, and runs of it ended on the bottom cut or on the right edge: a calibration is not stopped for a line (the
    // owner, 2026-12-27). Those runs are run once more with the lines offered (ChooseAmongLineRuns). When none gives a candidate, the answer
    // is the search's own.
    LineRuns line_runs;
    line_runs.run=[&](const LineRun& ended){
        Inputs again=in;
        again.alignment_range_share=ended.share;again.raster_anew=ended.raster_anew;again.raster_anew_base=ended.base;
        return ranged_rest(again);
    };
    line_runs.stop_asked=[&]{return Stopped(in);};
    auto past_a_line=ChooseAmongLineRuns(ended_on_a_line,line_runs);
    if(!past_a_line)return answer;
    if(past_a_line->candidate)past_a_line->range_anew_fallback="lines:"+ended_on(answer);
    return std::move(*past_a_line);
}

// ===== The verification =====================================================================================================
Verification VerifyCandidate(const Inputs& in,const Candidate& candidate){
    ValidateInputs(in,true);
    Verification v;
    v.performed=true;
    const auto& c=candidate.condition;
    v.limit_px=c.registration.limits.convergence_px;
    content_registration::RegistrationSettings settings;
    settings.geometry={c.seam.column,kSeamBlendDesign.width_pixels,c.registration.geometry.omega_margin_px,c.registration.geometry.guard_px,c.registration.geometry.band_half_width_px};
    settings.envelope=c.registration.envelope;settings.limits=c.registration.limits;settings.design=in.design;
    settings.surface_envelope=c.registration.surface_envelope;settings.base_pose=c.base_pose;
    const auto& parameters=candidate.binding.parameters;
    content_registration::RegistrationResult r;
    try{
        content_registration::ValidateRegistrationSettings(settings);
        r=content_registration::EstimateRegistration(*in.camera_a,*in.camera_b,parameters,settings,in.thread_count,in.control);
    }catch(const std::invalid_argument&){
        v.state=content_registration::RegistrationState::undetermined;v.reasons={"estimate-failed"};
        return v;
    }
    v.state=r.state;v.reasons=r.reasons;
    v.inliers=r.diagnostics.inliers;v.points=r.diagnostics.points;
    v.evidence=content_registration::EvidenceCountsOf(r.diagnostics);
    v.converged=r.diagnostics.converged;v.last_change_px=r.diagnostics.last_change_px;v.change_history_px=r.diagnostics.change_history_px;
    v.second_start=r.diagnostics.second_start;v.second_start_difference_px=r.diagnostics.second_start_difference_px;v.fit_window=r.diagnostics.fit_window;
    if(!r.has_estimate)return v;
    v.pose=r.pose;
    if(r.surface.state==SurfaceState::estimated)v.surface=r.surface.plane;
    try{
        const PoseModel model_b(parameters.camera_b);
        const auto centre_a=PoseModel(parameters.camera_a).Centre(PoseParameters{});
        const auto origin=content_registration::SurfaceOriginMm(parameters.raster,c.seam.column);
        const auto frame=content_registration::FrameOfRaster(parameters.raster);
        for(std::uint32_t y=0;y<parameters.raster.height_pixels;++y){
            const auto total=content_registration::RegisteredDisplacement(model_b,frame,centre_a,origin,r.pose,v.surface,static_cast<double>(c.seam.column),static_cast<double>(y));
            const auto pose_only=content_registration::RegisteredDisplacement(model_b,frame,centre_a,origin,r.pose,content_registration::SurfacePlane{},
                static_cast<double>(c.seam.column),static_cast<double>(y));
            v.seam_displacement_px=std::max(v.seam_displacement_px,std::hypot(total.x,total.y));
            v.seam_displacement_pose_only_px=std::max(v.seam_displacement_pose_only_px,std::hypot(pose_only.x,pose_only.y));
        }
    }catch(const std::invalid_argument&){
        v.reasons.push_back("displacement-failed");
        v.seam_displacement_px=std::numeric_limits<double>::infinity();
        return v;
    }
    v.passed=r.state==content_registration::RegistrationState::verified && v.seam_displacement_px<=v.limit_px;
    return v;
}

// ===== The whole =============================================================================================================
Proposal ProposeRecalibration(const Inputs& in){
    ValidateInputs(in,true);
    RequireOnePairPlacement(in);
    Proposal out;
    const auto parent=BindFixedCompositeProfileV3(in.active,in.profile_bytes,in.hash);
    const auto facts=FactsOf(in.profile_bytes);
    const auto joined=[](const std::vector<std::string>& v){std::string s;for(const auto& x:v)s+=(s.empty()?"":",")+x;return s;};

    Announce(in,Stage::wide_search);
    out.wide_performed=true;
    out.wide=WideStartOn(in,parent.parameters);
    if(Stopped(in)){Refuse(out,Refusal::stopped,"stopped after the wide search");return out;}
    if(!out.wide.determined){Refuse(out,Refusal::no_overlap,"wide search: "+out.wide.reason,out.wide.reason);return out;}
    FillPrevious(out.display,in.active);
    FillStartMotion(out.display,in,parent,out.wide.pose);

    // The geometry of the fine stage: the new raster and the seam at the start pose.
    render::OutputRaster raster_fine=in.active.raster;
    try{raster_fine=ProposeRaster(in.active,parent,out.wide.pose,in.raster,in.seam);}
    catch(const RecalibrationRefused& e){
        if(e.GetReason()==Refusal::band_uncovered)out.display.target_cover_shortfall=AllRowsUncovered(in.active.raster,false);
        Refuse(out,e.GetReason(),e.what(),e.GetSubReason());return out;
    }
    catch(const std::invalid_argument& e){Refuse(out,Refusal::profile_invalid,e.what());return out;}
    render::DocumentRenderParameters parameters_fine(raster_fine,parent.parameters.camera_a,parent.parameters.camera_b,parent.parameters.layout,parent.parameters.resampling);
    std::uint32_t seam_fine;
    if(in.seam==SeamPlacement::keep_previous){
        seam_fine=in.active.seam.column;
        if(seam_fine>=raster_fine.width_pixels){Refuse(out,Refusal::creation_check_failed,"the previous seam column is outside the raster");return out;}
    }else{
        std::optional<MappedFixedSeamInput> input;
        try{
            input.emplace(PoseCorrectedDocumentMappedFixedSeamInput(parameters_fine,out.wide.pose));
            seam_fine=FixedCompositeBandCenter(FixedCompositeBandOfRows(MappedFixedSeamBand(*in.camera_a,*in.camera_b,*input,in.thread_count)));
        }catch(const std::invalid_argument& e){
            // Without the mappings (the projection cannot be set up over the raster) no row can be counted: the target camera sees none.
            std::string reason="all-rows";
            if(input){
                out.display.target_cover_shortfall=UncoveredRows(input->camera_a,input->camera_b,raster_fine,false);
                reason=BandReasonOf(out.display.target_cover_shortfall);
            }
            Refuse(out,Refusal::band_uncovered,std::string("no overlap band at the start pose: ")+e.what(),reason);
            return out;
        }
    }
    out.fine_raster=raster_fine;

    Announce(in,Stage::fine_fit);
    content_registration::RegistrationSettings settings;
    const auto& g=in.active.registration.geometry;
    settings.geometry={seam_fine,kSeamBlendDesign.width_pixels,g.omega_margin_px,g.guard_px,g.band_half_width_px};
    settings.envelope=in.active.registration.envelope;settings.limits=in.active.registration.limits;settings.design=in.design;
    settings.surface_envelope=std::nullopt;   // six degrees: the paper is taken to lie on the table
    settings.base_pose=out.wide.pose;
    try{
        content_registration::ValidateRegistrationSettings(settings);
        out.estimate=content_registration::EstimateRegistration(*in.camera_a,*in.camera_b,parameters_fine,settings,in.thread_count,in.control);
    }catch(const std::invalid_argument& e){Refuse(out,Refusal::estimate_failed,e.what());return out;}
    const auto& estimate=out.estimate;
    if(std::find(estimate.reasons.begin(),estimate.reasons.end(),"time-budget")!=estimate.reasons.end() || Stopped(in)){
        Refuse(out,Refusal::stopped,"stopped during the fine stage");return out;
    }
    if(estimate.has_estimate){out.has_pose=true;out.pose=estimate.pose;}
    if(out.has_pose){FillPrevious(out.display,in.active);FillMotion(out.display,in,parent,out.pose);}
    if(estimate.state!=content_registration::RegistrationState::verified || !estimate.has_estimate){
        // A pose beyond the tilt or the height line is the condition's own reason to start again from the chart: say it by name.
        for(const auto component:estimate.exceeded){
            if(component==content_registration::EnvelopeComponent::tilt)Refuse(out,Refusal::tilt_exceeded,"the estimated tilt is over registration.envelope.tiltDeg");
            if(component==content_registration::EnvelopeComponent::height)Refuse(out,Refusal::height_exceeded,"the estimated height change is over registration.envelope.heightPercent");
        }
        Refuse(out,Refusal::estimate_not_verified,"fine stage: "+std::string(content_registration::RegistrationStateCode(estimate.state))+" ["+joined(estimate.reasons)+"]");
        return out;
    }
    const PoseParameters p_hat=estimate.pose;
    {
        const auto& env=in.active.registration.envelope;
        // The camera was moved, not turned: a tilt or a change of height is not what this does (docs: the lens and A are kept, and
        // the pose of B is a shift of the paper plane). The lines are the condition's own.
        if(std::hypot(p_hat.rx_deg,p_hat.ry_deg)>env.tilt_deg)Refuse(out,Refusal::tilt_exceeded,"the estimated tilt is over registration.envelope.tiltDeg");
        if(std::abs(p_hat.tz_percent)>env.height_percent)Refuse(out,Refusal::height_exceeded,"the estimated height change is over registration.envelope.heightPercent");
        if(!out.refusals.empty())return out;
    }

    // The residual in camera B's pixels is measured on the mapping that the new profile will have.
    auto moved_b=parent.parameters.camera_b;
    moved_b.document_to_image=PoseModel(parent.parameters.camera_b).CameraHomography(p_hat);
    out.fit=FitInCameraPixels(estimate,raster_fine,moved_b);
    const auto record=EstimateRecord(in,facts,out.wide,estimate,p_hat,out.fit,parent.profile_fingerprint_sha256);

    BuildFromPose(in,out,p_hat,out.fit,record);
    if(!out.candidate)return out;
    if(Stopped(in)){Refuse(out,Refusal::stopped,"stopped after the creation check");out.candidate.reset();return out;}

    Announce(in,Stage::verify);
    out.verification=VerifyCandidate(in,*out.candidate);
    const auto& v=out.verification;
    if(Stopped(in) || std::find(v.reasons.begin(),v.reasons.end(),"time-budget")!=v.reasons.end()){
        Refuse(out,Refusal::stopped,"stopped during the verification");out.candidate.reset();return out;
    }
    if(v.state!=content_registration::RegistrationState::verified || !v.passed){
        if(v.state!=content_registration::RegistrationState::verified)
            Refuse(out,Refusal::reestimate_not_verified,"verification: "+std::string(content_registration::RegistrationStateCode(v.state))+" ["+joined(v.reasons)+"]");
        else Refuse(out,Refusal::reestimate_displacement,"verification: the estimate on the new profile still moves the seam by "+Num(v.seam_displacement_px)+
            " px (the line is "+Num(v.limit_px)+" px)");
        out.candidate.reset();
        return out;
    }
    out.ready=true;
    return out;
}

FixedCompositeSelection SelectionOfCandidate(const Candidate& candidate){
    FixedCompositeSelection selection;
    selection.loaded=LoadedFixedCompositeConditionAny{LoadedFixedCompositeConditionV3{candidate.condition,candidate.sha256,candidate.binding}};
    return selection;
}
}
