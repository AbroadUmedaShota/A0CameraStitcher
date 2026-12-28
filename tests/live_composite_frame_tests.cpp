// The picture of C without a window (live_composite_frame.hpp). The development preview used to reduce, turn, choose and draw inside its
// merge loop; the same functions are now called by the loop and by any other host. This test fixes that the move changed no pixel:
//  - every function is compared with the code as it was in the preview before the move, written out again below (the reference), on frames of
//    the preview's own smoke (flat, 400 x 267), textured frames of that size and frames that are reduced (1280 x 854, 1281 x 855 ...);
//  - the picture of C drawn with a condition v3 made by the development tool and read by the preview's own reader is fixed by the SHA-256 of
//    its pixels, in both mount orientations. The reference and the new functions must both give that value;
//  - what is not drawn (a condition of the other orientation, a damaged one, frames of another size) is an outcome with a code and a sentence,
//    and the sentence is the one that the preview shows;
//  - the pair that the estimate of the live registration reads (when it is fresh, and its snapshot) is the preview's code as it was before it moved
//    (#437), on fresh, old, future and missing frames;
//  - the header is read as a file: none of the words that a product Agent must not carry, no #if, no window words (so that the Agent can include it
//    later), and the scan is shown to see what it is meant to see.
// Camera free and window free; files only in a temporary folder. Argument 1 is the repository root, argument 2 the shared rig profile v2 fixture
// folder.
#include "a0/m2/experimental/fixed_composite_selection.hpp"
#include "a0/phase0/experimental/fixed_composite_tool_v2.hpp"
#include "a0/phase0/experimental/fixed_composite_tool_v3.hpp"
#include "a0/phase0/experimental/live_composite_frame.hpp"
#include "a0/phase0/experimental/preview_merge_policy.hpp"
#include "a0/phase0/experimental/preview_mount_settings.hpp"
#include "live_turn_reference.hpp"
#include "rig_turn_cases.hpp"
#include "synthetic_live_view_maps.hpp"
#include <Windows.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <optional>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace px=a0::phase0::experimental;
namespace m2=a0::m2::experimental;
namespace render=a0::m2::render;
namespace fs=std::filesystem;

namespace {
int checks=0,failures=0;
void Check(bool value,const char* what){++checks;if(!value){++failures;std::cerr<<"FAILED: "<<what<<'\n';}}
void Check(bool value,const std::string& what){Check(value,what.c_str());}
#define CHECK(expr) Check((expr),#expr)
template<class Call> bool Throws(Call call){
    try{call();}catch(const std::invalid_argument&){return true;}catch(const std::runtime_error&){return true;}
    return false;
}
#define REJECT(expr) Check(Throws([&]{(void)(expr);}),"rejects: " #expr)

const auto kNow=std::chrono::system_clock::time_point{std::chrono::seconds{1800000000}};
const m2::FixedCompositeSha256 kHash=[](const std::vector<unsigned char>& bytes){return m2::FixedCompositeBytesSha256(bytes);};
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
std::wstring WidenUtf8Strict(const std::string& text){
    if(text.empty())return {};
    const int size=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),nullptr,0);
    if(size<=0)return L"<not UTF-8>";
    std::wstring wide(static_cast<size_t>(size),L'\0');
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),wide.data(),size);
    return wide;
}

// ---- The preview as it was before the move (the reference). Verbatim in what it computes; the window's Pixels type is named OldPixels. ----
struct OldPixels {unsigned width{},height{};std::vector<unsigned char> bytes;};
OldPixels OldToPixels(const render::BgrImage& image){
    OldPixels next{image.width,image.height,{}};next.bytes.resize(static_cast<size_t>(next.width)*next.height*4);
    for(size_t i=0,j=0;i<image.bgr.size();i+=3,j+=4)std::copy_n(image.bgr.data()+i,3,next.bytes.data()+j);
    return next;
}
render::BgrImage OldSmallBgr(const OldPixels& p){
    const auto divisor=std::max(1u,(std::max(p.width,p.height)+639)/640);
    render::BgrImage result{p.width/divisor,p.height/divisor,{}};
    result.bgr.resize(static_cast<size_t>(result.width)*result.height*3);
    for(unsigned y=0;y<result.height;++y)for(unsigned x=0;x<result.width;++x){
        const auto source=(static_cast<size_t>(y*divisor)*p.width+x*divisor)*4;
        const auto target=(static_cast<size_t>(y)*result.width+x)*3;
        std::copy_n(p.bytes.data()+source,3,result.bgr.data()+target);
    }
    return result;
}

// ---- Frames: the preview's smoke makes flat frames of 400 x 267; the textured ones carry a gradient and bars, and a fourth byte that is not 0 ----
px::LiveFramePixels FlatFrame(unsigned w,unsigned h,std::uint8_t value){
    px::LiveFramePixels f{w,h,std::vector<std::uint8_t>(static_cast<size_t>(w)*h*4,0)};
    for(size_t i=0;i<f.bytes.size();i+=4){f.bytes[i]=value;f.bytes[i+1]=value;f.bytes[i+2]=value;}
    return f;
}
px::LiveFramePixels TexturedFrame(unsigned w,unsigned h,unsigned seed){
    px::LiveFramePixels f{w,h,std::vector<std::uint8_t>(static_cast<size_t>(w)*h*4)};
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
        const unsigned base=60+(x*3+y*2+seed*17)%90;
        const bool bar=(x/9+y/13+seed)%5==0;
        auto* p=&f.bytes[(static_cast<size_t>(y)*w+x)*4];
        for(unsigned c=0;c<3;++c)p[c]=static_cast<std::uint8_t>(std::min(255u,base+(bar?70u:0u)+c*5));
        p[3]=0xA5;
    }
    return f;
}
OldPixels OldOf(const px::LiveFramePixels& f){return OldPixels{f.width,f.height,f.bytes};}
bool SameImage(const render::BgrImage& a,const render::BgrImage& b){return a.width==b.width && a.height==b.height && a.bgr==b.bgr;}
bool SameBytes(const px::LiveFramePixels& a,const OldPixels& b){return a.width==b.width && a.height==b.height && a.bytes==b.bytes;}
std::string PixelsSha(unsigned width,unsigned height,const std::vector<std::uint8_t>& bytes){
    std::vector<unsigned char> all;
    for(const auto v:{width,height})for(int s=0;s<32;s+=8)all.push_back(static_cast<unsigned char>((v>>s)&0xFF));
    all.insert(all.end(),bytes.begin(),bytes.end());
    return m2::FixedCompositeBytesSha256(all);
}

// ---- The reduction, the form of a picture and the pair ----
void Reduction(){
    const std::vector<std::pair<unsigned,unsigned>> sizes{{400,267},{640,427},{640,640},{641,300},{1280,854},{1281,855},{1920,1280},{7,5},{1,1},{300,2000}};
    for(const auto& size:sizes){
        const auto frame=TexturedFrame(size.first,size.second,3);
        const auto old=OldSmallBgr(OldOf(frame));
        const auto now=px::ReduceLiveFrame(frame);
        Check(SameImage(old,now),"reduction of "+std::to_string(size.first)+"x"+std::to_string(size.second));
        Check(std::max(now.width,now.height)<=px::kLiveFrameReducedDimension,"reduced side of "+std::to_string(size.first)+"x"+std::to_string(size.second));
        // Any type with width, height and bytes: the preview's own pixel type is such a type.
        const auto from_old_type=px::ReduceLiveFrame(OldOf(frame));
        CHECK(SameImage(old,from_old_type));
        // The picture goes back to the display form with the fourth byte at 0, as it did.
        const auto display=px::LiveFramePixelsOf(now);
        Check(SameBytes(display,OldToPixels(old)),"display form of "+std::to_string(size.first)+"x"+std::to_string(size.second));
        bool fourth_zero=true;
        for(size_t i=3;i<display.bytes.size();i+=4)fourth_zero=fourth_zero && display.bytes[i]==0;
        CHECK(fourth_zero);
    }
    // 1280 x 854 reduces by 2 to the 640 x 427 that the plan of C accepts.
    const auto reduced=px::ReduceLiveFrame(TexturedFrame(1280,854,1));
    CHECK(reduced.width==640 && reduced.height==427);
    // A frame with fewer bytes than its size says is refused, not read past its end.
    px::LiveFramePixels short_frame{400,267,std::vector<std::uint8_t>(400*267*4-1)};
    REJECT(px::ReduceLiveFrame(short_frame));
    // The pair: reduced, then turned like the rig is mounted.
    for(const auto orientation:{m2::MountOrientation::normal,m2::MountOrientation::rotated_180}){
        const auto a=TexturedFrame(1281,855,1),b=TexturedFrame(1281,855,2);
        auto old_a=OldSmallBgr(OldOf(a)),old_b=OldSmallBgr(OldOf(b));
        m2::OrientRenderInput(old_a,orientation);m2::OrientRenderInput(old_b,orientation);
        const auto pair=px::ReduceLivePair(a,b,orientation);
        CHECK(SameImage(old_a,pair.a) && SameImage(old_b,pair.b));
    }
}

// ---- The pair that the estimate of the live registration reads (#437) ----
// The preview's LivePairReady and SnapshotLivePair as they were before the move (4475cefd), after the copies under the camera locks: the same statements
// over frames and times that the test gives. The shared functions (LiveEstimatePairReady, SnapshotReducedLivePair) must answer the same and give the same
// pixels, on fresh, old, future and missing frames, in both orientations; a refused snapshot leaves what it was given untouched.
using SteadyTime=std::chrono::steady_clock::time_point;
bool OldLivePairReady(bool present_a,bool present_b,SteadyTime time_a,SteadyTime time_b,SteadyTime now){
    const bool stopping=false;   // the window's own flag stays in the window, before the shared rule
    return !stopping && present_a && present_b && px::PreviewPairFresh(now,time_a,time_b);
}
bool OldSnapshotLivePair(const OldPixels& a,const OldPixels& b,SteadyTime time_a,SteadyTime time_b,SteadyTime now,m2::MountOrientation orientation,
    render::BgrImage& small_a,render::BgrImage& small_b){
    if(a.bytes.empty() || b.bytes.empty() || !px::PreviewPairFresh(now,time_a,time_b))return false;
    auto pair=px::ReduceLivePair(a,b,orientation);
    small_a=std::move(pair.a);small_b=std::move(pair.b);
    return true;
}
void EstimatePair(){
    using namespace std::chrono_literals;
    const SteadyTime now=SteadyTime{}+1h;
    const std::vector<std::pair<SteadyTime,SteadyTime>> times{{now,now},{now-1s,now-500ms},{now-1999ms,now},{now-2s,now},{now,now-2001ms},
        {now+1ms,now},{now,now+1s},{SteadyTime{},now},{now,SteadyTime{}},{now-10s,now-10s}};
    size_t fresh=0,stale=0;
    for(const auto orientation:{m2::MountOrientation::normal,m2::MountOrientation::rotated_180})
    for(const auto& [time_a,time_b]:times)
    for(const bool present_a:{true,false})for(const bool present_b:{true,false}){
        const bool ready=px::LiveEstimatePairReady(present_a,present_b,time_a,time_b,now);
        CHECK(ready==OldLivePairReady(present_a,present_b,time_a,time_b,now));
        const auto a=present_a?TexturedFrame(1281,855,1):px::LiveFramePixels{1281,855,{}};
        const auto b=present_b?TexturedFrame(1281,855,2):px::LiveFramePixels{1281,855,{}};
        const render::BgrImage untouched{3,2,std::vector<std::uint8_t>(18,7)};
        render::BgrImage new_a=untouched,new_b=untouched,old_a=untouched,old_b=untouched;
        const bool taken=px::SnapshotReducedLivePair(a,b,time_a,time_b,now,orientation,new_a,new_b);
        const bool old_taken=OldSnapshotLivePair(OldOf(a),OldOf(b),time_a,time_b,now,orientation,old_a,old_b);
        CHECK(taken==old_taken && SameImage(new_a,old_a) && SameImage(new_b,old_b));
        CHECK(taken==ready);   // with both frames present, ready and the snapshot agree; with one missing, neither is taken
        if(taken){
            ++fresh;
            CHECK(std::max(new_a.width,new_a.height)<=px::kLiveFrameReducedDimension && new_a.width==new_b.width && new_a.height==new_b.height);
        }else{
            ++stale;
            CHECK(SameImage(new_a,untouched) && SameImage(new_b,untouched));
        }
        // The window's own pixel type is such a frame type too.
        render::BgrImage typed_a=untouched,typed_b=untouched;
        CHECK(px::SnapshotReducedLivePair(OldOf(a),OldOf(b),time_a,time_b,now,orientation,typed_a,typed_b)==taken && SameImage(typed_a,new_a) && SameImage(typed_b,new_b));
    }
    CHECK(fresh>0 && stale>0);
}

// ---- The condition v3, made by the development tool and read by the preview's reader ----
fs::path profile_path;
std::string Policy(){
    return std::string("{\"schema\":\"a0.wpd-registration-policy.v1\",\"registration\":{\"envelope\":{\"positionMm\":5,"
        "\"rotationDeg\":1.5,\"tiltDeg\":2.5,\"heightPercent\":3},"
        "\"limits\":{\"brownLoweAlpha\":8,\"brownLoweBeta\":0.3,\"minimumUniqueBlocks\":3,\"maximumPredictionSigmaPx\":0.5,\"maximumResidualRmsPx\":0.75,"
        "\"maximumResidualP95Px\":1.5,\"maximumBinBiasPx\":0.4,\"convergencePx\":0.05,\"startAgreementPx\":0.25},"
        "\"geometry\":{\"omegaMarginPx\":2,\"guardPx\":72,\"bandHalfWidthPx\":96},\"surfaceEnvelope\":{\"heightMm\":10,\"tiltDeg\":4},"
        "\"applyBeyondEnvelope\":true,\"surfaceScaleWarnPercent\":null,\"parallax\":{\"maxLiftMm\":1},\"live\":null},"
        "\"seamGate\":{\"limitPx\":1,\"guardBandPx\":8},\"revisionRules\":{\"manualAdjustmentMaxSeamPx\":null}}");
}
constexpr const char* kRotated="{\"schema\":\"a0.wpd-mount-orientation.v1\",\"mountOrientation\":\"rotated-180\"}";
int folder_serial=0;
// The settings folder of a setup: the policy, the mount orientation when it is turned, and the first revision made by the tool.
fs::path MakeSettings(const std::string& name,bool rotated,std::array<long long,4> region,std::uint32_t dpi,const fs::path& profile=profile_path){
    const auto root=TempParent()/("a0-live-composite-"+name+"-"+std::to_string(++folder_serial)+"-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);
    WriteAll(root/"wpd-registration-policy.json",Policy());
    if(rotated)WriteAll(root/px::kMountOrientationSettingsName,kRotated);
    px::FixedConditionV3Request request;
    request.settings_folder=root;request.kind=m2::FixedCompositeRevisionKind::created;request.profile=profile;
    request.region_um=region;request.dpi=dpi;request.layer_two=m2::LayerTwoStrainDesignV3{64.0,0.5};
    const auto made=px::MakeFixedCompositeConditionV3File(request,kHash,kNow);
    Check(made.made,"the tool made the condition v3: "+made.message);
    return root;
}
px::FixedPreviewSource LoadSource(const fs::path& root){return px::LoadFixedPreviewSource(root/m2::kFixedCompositeConditionName,kHash);}
// The rig profile of the scene of the quarter turn drawing: the fixture's two cameras with camera B moved 75 mm nearer to camera A (the offset of
// its document-to-image matrix, 9400 -> 8800 px at 8 px per mm). In the fixture the cameras overlap by 39 mm only (x 561 to 600 mm), and the
// creation check of condition v3 holds the seam, with half the blend width, inside B's cover over the whole pose range of the policy (5 mm,
// 1.5 degrees, 2.5 degrees, 3 %, and the paper surface), which moves B's left edge by tens of millimetres at the top row of a raster that
// starts at y = 100 mm. The seam of the wide raster is the middle of that overlap (x = 580.5 mm), which is inside that reach, so the tool
// refused the condition. At 114 mm of overlap (x 486 to 600 mm) the seam is at x = 570 mm and the range holds. A real pair of portrait
// bodies overlaps by more than the landscape pair of the fixture at the same spacing, and the stored cameras are the same for all twelve
// placements here, so the nearer pair stands for them all. The returned folder is the one to remove; the profile is `folder / "calibrated-draft.json"`.
fs::path MakeNearerProfileFolder(){
    std::string text=ReadAll(profile_path);
    const std::string from="9400.0",to="8800.0";
    const auto at=text.find(from);
    if(at==std::string::npos || text.find(from,at+1)!=std::string::npos)throw std::runtime_error("the fixture profile does not hold camera B's offset exactly once");
    text.replace(at,from.size(),to);
    const auto folder=TempParent()/("a0-live-composite-nearer-profile-"+std::to_string(++folder_serial)+"-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(folder);
    WriteAll(folder/"calibrated-draft.json",text);
    return folder;
}
// The condition v2 of the same rig, made by the development tool of v2 (it reads the merge policy and the mount orientation of the folder).
fs::path MakeSettingsV2(const std::string& name,bool rotated){
    const auto root=TempParent()/("a0-live-composite-"+name+"-"+std::to_string(++folder_serial)+"-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);
    WriteAll(root/px::kMergePolicySettingsName,"{\"schema\":\"a0.wpd-merge-policy.v1\",\"rotationAutoCorrectionMaxDegrees\":2,\"scaleAutoCorrectionMaxPercent\":1}");
    if(rotated)WriteAll(root/px::kMountOrientationSettingsName,kRotated);
    px::FixedConditionV2Request request;
    request.profile=profile_path;request.settings_folder=root;request.region_um={540000,100000,620000,140000};request.dpi=1016;
    const auto made=px::MakeFixedCompositeConditionV2File(request,kHash,kNow);
    Check(made.made,"the tool made the condition v2: "+made.message);
    return root;
}
// The condition v1 that the preview's smoke builds in memory: a similarity of a saved review, for frames of 400 x 267 and larger.
m2::LoadedFixedCompositeCondition ConditionV1(m2::MountOrientation orientation){
    m2::FixedCompositeCondition c;
    c.created_utc="2000-01-01T00:00:00Z";c.source.review_report_sha256=std::string(64,'a');c.source.pair_id="pair-1";
    c.source.method=m2::FixedCompositeMethod::manual_still_pixels;c.orientation=orientation;
    c.source_width=1840;c.source_height=1228;c.mapping.translation_x=930;c.mapping.translation_y=9;c.mapping.rotation_degrees=0;c.mapping.scale=1;
    const auto p=m2::SimilarityReviewGeometry(930,9,0,1,1840,1228);
    c.mapping.crop=p.crop;
    const auto plan=render::PlanPairCanvas(1840,1228,1840,1228,p);
    c.output_width=plan.output_width;c.output_height=plan.output_height;c.scale_auto_correction_max_percent=1;
    c.seam={m2::ProvisionalSeamColumn(p,1840,1228),m2::FixedSeamOrigin::band_center_provisional};
    m2::ValidateFixedCompositeCondition(c);
    return m2::LoadedFixedCompositeCondition{c,std::string(64,'b')};
}

// What the preview showed for these two frames before the move: reduce, turn, choose, draw, to the display form.
struct Reference {
    px::FixedPreviewChoice choice;
    render::BgrImage small_a,small_b;
    OldPixels picture;
    double ratio_minimum{},ratio_maximum{};
    std::uint32_t seam_column{};
};
// `maps`: S given to the plan; null is the preview's own way, S from LiveViewMapsFor.
Reference ReferenceDraw(const px::FixedPreviewSource& source,m2::MountOrientation orientation,const px::LiveFramePixels& a,const px::LiveFramePixels& b,
    const px::LiveViewMaps* maps=nullptr){
    Reference r;
    r.small_a=OldSmallBgr(OldOf(a));r.small_b=OldSmallBgr(OldOf(b));
    m2::OrientRenderInput(r.small_a,orientation);m2::OrientRenderInput(r.small_b,orientation);
    if(!maps)r.choice=px::ChoosePreviewC(source,orientation,r.small_a.width,r.small_a.height);
    else{
        // The plan of the condition's own version with S given. A condition that is drawn without S has no such plan.
        r.choice.plan.view_width=r.small_a.width;r.choice.plan.view_height=r.small_a.height;
        if(source.loaded_v2)r.choice.plan=px::PlanFixedPreviewV2(*source.loaded_v2,orientation,r.small_a.width,r.small_a.height,maps);
        else if(source.loaded_v3)r.choice.plan=px::PlanFixedPreviewV3(*source.loaded_v3,orientation,r.small_a.width,r.small_a.height,maps);
        else r.choice=px::ChoosePreviewC(source,orientation,r.small_a.width,r.small_a.height);
        if(source.loaded_v2 || source.loaded_v3)r.choice.mode=r.choice.plan.skip?px::PreviewCMode::unavailable:px::PreviewCMode::fixed_composite;
    }
    if(r.choice.mode!=px::PreviewCMode::fixed_composite)return r;
    const auto drawn=px::RenderFixedPreview(r.choice.plan,r.small_a,r.small_b);
    r.picture=OldToPixels(drawn.image);
    r.ratio_minimum=drawn.record.ratio_minimum;r.ratio_maximum=drawn.record.ratio_maximum;r.seam_column=r.choice.plan.view.seam_column;
    return r;
}

struct Scene {
    const char* name;
    unsigned width,height;
    bool flat;
};
// S acts on a live frame of 640 x 424 only (live_view_frame_map.hpp), so the frames are that size, or twice it (reduced to it). The 400 x 267 frame is
// the size of the preview's own smoke: it never meets S.
const std::vector<Scene> kScenes{{"flat-640x424",640,424,true},{"textured-640x424",640,424,false},{"textured-1280x848",1280,848,false},
    {"textured-400x267",400,267,false}};
std::pair<px::LiveFramePixels,px::LiveFramePixels> FramesOf(const Scene& scene){
    if(scene.flat)return {FlatFrame(scene.width,scene.height,100),FlatFrame(scene.width,scene.height,200)};
    return {TexturedFrame(scene.width,scene.height,1),TexturedFrame(scene.width,scene.height,2)};
}
// The fixed value of each picture: the SHA-256 of width, height and pixels of the display form, taken from the reference (the code as it was
// before the move). Empty: not yet fixed (the test prints the value that it found).
const std::map<std::string,std::string> kGolden{
    {"v3-normal flat-640x424 S=build","96a766772199fc6f3701328ed53b98ced1014a8f6b4899f459e23c1693e21576"},   // 62x27
    {"v3-normal flat-640x424 S=nominal","96a766772199fc6f3701328ed53b98ced1014a8f6b4899f459e23c1693e21576"},   // 62x27
    {"v3-normal flat-640x424 S=synthetic","96a766772199fc6f3701328ed53b98ced1014a8f6b4899f459e23c1693e21576"},   // 62x27
    {"v3-normal textured-640x424 S=build","ef96070d7048aa43d384ec90535ca044b3c204c26809e21b5542b31b64226e60"},   // 62x27
    {"v3-normal textured-640x424 S=nominal","ef96070d7048aa43d384ec90535ca044b3c204c26809e21b5542b31b64226e60"},   // 62x27
    {"v3-normal textured-640x424 S=synthetic","bd4f195d22bed0748d6aca264d006cd4fbdd35bdee4d7eae111512260ed8e4e1"},   // 62x27
    {"v3-normal textured-1280x848 S=build","d439e77d333d5a28d2ee907dd2fa672cc0b31424b2b44e589830fea730a9b56e"},   // 62x27
    {"v3-normal textured-1280x848 S=nominal","d439e77d333d5a28d2ee907dd2fa672cc0b31424b2b44e589830fea730a9b56e"},   // 62x27
    {"v3-normal textured-1280x848 S=synthetic","afaf1473849c66720ecbd95e25ac2f3d89be9939c35bdcee8c82aec2c2e45ab5"},   // 62x27
    {"v3-normal textured-400x267 S=build","e790abdc298e8b561c33c62acc8cc776a3a49fe7c14c1b5b91a65b390797b83f"},   // 39x17
    {"v3-normal textured-400x267 S=nominal","e790abdc298e8b561c33c62acc8cc776a3a49fe7c14c1b5b91a65b390797b83f"},   // 39x17
    {"v3-normal textured-400x267 S=synthetic","f5287036457ad4ec76edde768b7305e73a29832284caf09d0fc4c2655f1a8bc9"},   // 39x17
    {"v3-rotated flat-640x424 S=build","96a766772199fc6f3701328ed53b98ced1014a8f6b4899f459e23c1693e21576"},   // 62x27
    {"v3-rotated flat-640x424 S=nominal","96a766772199fc6f3701328ed53b98ced1014a8f6b4899f459e23c1693e21576"},   // 62x27
    {"v3-rotated flat-640x424 S=synthetic","96a766772199fc6f3701328ed53b98ced1014a8f6b4899f459e23c1693e21576"},   // 62x27
    {"v3-rotated textured-640x424 S=build","ef96070d7048aa43d384ec90535ca044b3c204c26809e21b5542b31b64226e60"},   // 62x27
    {"v3-rotated textured-640x424 S=nominal","ef96070d7048aa43d384ec90535ca044b3c204c26809e21b5542b31b64226e60"},   // 62x27
    {"v3-rotated textured-640x424 S=synthetic","bd4f195d22bed0748d6aca264d006cd4fbdd35bdee4d7eae111512260ed8e4e1"},   // 62x27
    {"v3-rotated textured-1280x848 S=build","d439e77d333d5a28d2ee907dd2fa672cc0b31424b2b44e589830fea730a9b56e"},   // 62x27
    {"v3-rotated textured-1280x848 S=nominal","d439e77d333d5a28d2ee907dd2fa672cc0b31424b2b44e589830fea730a9b56e"},   // 62x27
    {"v3-rotated textured-1280x848 S=synthetic","afaf1473849c66720ecbd95e25ac2f3d89be9939c35bdcee8c82aec2c2e45ab5"},   // 62x27
    {"v3-rotated textured-400x267 S=build","e790abdc298e8b561c33c62acc8cc776a3a49fe7c14c1b5b91a65b390797b83f"},   // 39x17
    {"v3-rotated textured-400x267 S=nominal","e790abdc298e8b561c33c62acc8cc776a3a49fe7c14c1b5b91a65b390797b83f"},   // 39x17
    {"v3-rotated textured-400x267 S=synthetic","f5287036457ad4ec76edde768b7305e73a29832284caf09d0fc4c2655f1a8bc9"},   // 39x17
    {"v2-normal flat-640x424 S=build","2d76426b5cedf7ec299d676dc0086437ea68deb94b9b6cccb2a8fe06b016dd57"},   // 278x139
    {"v2-normal flat-640x424 S=nominal","2d76426b5cedf7ec299d676dc0086437ea68deb94b9b6cccb2a8fe06b016dd57"},   // 278x139
    {"v2-normal flat-640x424 S=synthetic","2d76426b5cedf7ec299d676dc0086437ea68deb94b9b6cccb2a8fe06b016dd57"},   // 278x139
    {"v2-normal textured-640x424 S=build","5cad67c4841940d091207d0102a77cfb574f4a7dcd217ad97bba339f441d8044"},   // 278x139
    {"v2-normal textured-640x424 S=nominal","5cad67c4841940d091207d0102a77cfb574f4a7dcd217ad97bba339f441d8044"},   // 278x139
    {"v2-normal textured-640x424 S=synthetic","7be5010dcbdb7ab973674c1835288f734c52cf24ebb78dda7cc10ccaf44b82bf"},   // 278x139
    {"v2-normal textured-1280x848 S=build","f1eb3ecd3165c9ff9cafd1167756afe4ebd886296672c15d46ef43ba3454b00c"},   // 278x139
    {"v2-normal textured-1280x848 S=nominal","f1eb3ecd3165c9ff9cafd1167756afe4ebd886296672c15d46ef43ba3454b00c"},   // 278x139
    {"v2-normal textured-1280x848 S=synthetic","d5083324c5e34a9c1afeb282de4c684fa528dd26ae2a3773045705777ccdc17b"},   // 278x139
    {"v2-normal textured-400x267 S=build","1507cb2e9b121530cf32e8e93389f2b8c4c80e7273b675dff94fbf678f582ab8"},   // 173x86
    {"v2-normal textured-400x267 S=nominal","1507cb2e9b121530cf32e8e93389f2b8c4c80e7273b675dff94fbf678f582ab8"},   // 173x86
    {"v2-normal textured-400x267 S=synthetic","d8e927553ddafa27df6f8659cc0becc33cbddb6e1df9e40c9866540ac98eeae1"},   // 173x86
    {"v2-rotated flat-640x424 S=build","2d76426b5cedf7ec299d676dc0086437ea68deb94b9b6cccb2a8fe06b016dd57"},   // 278x139
    {"v2-rotated flat-640x424 S=nominal","2d76426b5cedf7ec299d676dc0086437ea68deb94b9b6cccb2a8fe06b016dd57"},   // 278x139
    {"v2-rotated flat-640x424 S=synthetic","2d76426b5cedf7ec299d676dc0086437ea68deb94b9b6cccb2a8fe06b016dd57"},   // 278x139
    {"v2-rotated textured-640x424 S=build","0f21828241de63833fca696e1ffffab80402aa0a10492aa64bf71d79649296f4"},   // 278x139
    {"v2-rotated textured-640x424 S=nominal","0f21828241de63833fca696e1ffffab80402aa0a10492aa64bf71d79649296f4"},   // 278x139
    {"v2-rotated textured-640x424 S=synthetic","0c3c5568daf1e44b6ee9d490a7b10d776a33c6daec8329407c57fa7c77c461bf"},   // 278x139
    {"v2-rotated textured-1280x848 S=build","c837de8209e38ec5ec111b91f1fdff4eb6ec5067e4f79bac07a567857e523094"},   // 278x139
    {"v2-rotated textured-1280x848 S=nominal","c837de8209e38ec5ec111b91f1fdff4eb6ec5067e4f79bac07a567857e523094"},   // 278x139
    {"v2-rotated textured-1280x848 S=synthetic","bd239569a19932f1d05d3fa9420dc82d626d3a5291b8eddf1920aa7a51b44e75"},   // 278x139
    {"v2-rotated textured-400x267 S=build","f80f762d0c9d1632054384813141bc3f9b2fcee9edbeb6e029f89a2f1cb937ba"},   // 173x86
    {"v2-rotated textured-400x267 S=nominal","f80f762d0c9d1632054384813141bc3f9b2fcee9edbeb6e029f89a2f1cb937ba"},   // 173x86
    {"v2-rotated textured-400x267 S=synthetic","3107383946c2086fa0517a14d097706805c5407b869925c69eb8e2f72f283145"},   // 173x86
    {"v1-normal flat-640x424 S=build","03ab9d656693b298f5fb4667730ad11635afe391db58b63346c33141622133e7"},   // 963x420
    {"v1-normal flat-640x424 S=nominal","03ab9d656693b298f5fb4667730ad11635afe391db58b63346c33141622133e7"},   // 963x420
    {"v1-normal flat-640x424 S=synthetic","03ab9d656693b298f5fb4667730ad11635afe391db58b63346c33141622133e7"},   // 963x420
    {"v1-normal textured-640x424 S=build","fc03d31345312fe7afba4f4bbdc3607fc76988bfb069c406899de1922c03b6c6"},   // 963x420
    {"v1-normal textured-640x424 S=nominal","fc03d31345312fe7afba4f4bbdc3607fc76988bfb069c406899de1922c03b6c6"},   // 963x420
    {"v1-normal textured-640x424 S=synthetic","fc03d31345312fe7afba4f4bbdc3607fc76988bfb069c406899de1922c03b6c6"},   // 963x420
    {"v1-normal textured-1280x848 S=build","30958cd65f0e3a9ea99cddaa9915de49e152a3c8950c93bc0d7c3c49ccd9cbfc"},   // 963x420
    {"v1-normal textured-1280x848 S=nominal","30958cd65f0e3a9ea99cddaa9915de49e152a3c8950c93bc0d7c3c49ccd9cbfc"},   // 963x420
    {"v1-normal textured-1280x848 S=synthetic","30958cd65f0e3a9ea99cddaa9915de49e152a3c8950c93bc0d7c3c49ccd9cbfc"},   // 963x420
    {"v1-normal textured-400x267 S=build","69560d3bfe4782db070e79896357b54822f1569950ff7d5a8d141fba07f62698"},   // 602x265
    {"v1-normal textured-400x267 S=nominal","69560d3bfe4782db070e79896357b54822f1569950ff7d5a8d141fba07f62698"},   // 602x265
    {"v1-normal textured-400x267 S=synthetic","69560d3bfe4782db070e79896357b54822f1569950ff7d5a8d141fba07f62698"},   // 602x265
    {"v1-rotated flat-640x424 S=build","03ab9d656693b298f5fb4667730ad11635afe391db58b63346c33141622133e7"},   // 963x420
    {"v1-rotated flat-640x424 S=nominal","03ab9d656693b298f5fb4667730ad11635afe391db58b63346c33141622133e7"},   // 963x420
    {"v1-rotated flat-640x424 S=synthetic","03ab9d656693b298f5fb4667730ad11635afe391db58b63346c33141622133e7"},   // 963x420
    {"v1-rotated textured-640x424 S=build","b6071f9e7f47a2de9f1b9450dfb710d24b97baa4ca7be1d148d685320768083a"},   // 963x420
    {"v1-rotated textured-640x424 S=nominal","b6071f9e7f47a2de9f1b9450dfb710d24b97baa4ca7be1d148d685320768083a"},   // 963x420
    {"v1-rotated textured-640x424 S=synthetic","b6071f9e7f47a2de9f1b9450dfb710d24b97baa4ca7be1d148d685320768083a"},   // 963x420
    {"v1-rotated textured-1280x848 S=build","d120bb6e1a39c56362d3d653641647d454bc03fab2ca0844f00cf442d3628a1a"},   // 963x420
    {"v1-rotated textured-1280x848 S=nominal","d120bb6e1a39c56362d3d653641647d454bc03fab2ca0844f00cf442d3628a1a"},   // 963x420
    {"v1-rotated textured-1280x848 S=synthetic","d120bb6e1a39c56362d3d653641647d454bc03fab2ca0844f00cf442d3628a1a"},   // 963x420
    {"v1-rotated textured-400x267 S=build","22d21cce4aad1cdf7228895e4595a6ff0ba61b49bbc4b5cc3bc263b60eea7c76"},   // 602x265
    {"v1-rotated textured-400x267 S=nominal","22d21cce4aad1cdf7228895e4595a6ff0ba61b49bbc4b5cc3bc263b60eea7c76"},   // 602x265
    {"v1-rotated textured-400x267 S=synthetic","22d21cce4aad1cdf7228895e4595a6ff0ba61b49bbc4b5cc3bc263b60eea7c76"},   // 602x265
};

// What the runtime of the live registration gives the loop: the plan that was baked for the position in force, or none yet.
struct StandInRuntime {
    std::shared_ptr<const px::FixedPreviewPlan> plan;
    std::shared_ptr<const px::FixedPreviewPlan> CurrentPlan() const {return plan;}
};
// How the condition got into the preview: the version, and the source as the preview holds it.
struct Setup {
    const char* label;
    m2::MountOrientation orientation;
    px::FixedPreviewSource source;
    bool registered;   // plan.live is set (condition v3)
};
void DrawnPictures(const std::vector<Setup>& setups){
    std::map<std::string,std::string> pictures;   // label -> SHA-256 of the picture, to compare the S's with each other
    for(const auto& c:setups){
        const auto& source=c.source;
        Check(source.Present(),std::string("the preview holds a condition (")+c.label+")");
        for(const auto& scene:kScenes)for(const char* which:{"build","nominal","synthetic"}){
            const std::string s_name=which;
            const std::string label=std::string(c.label)+" "+scene.name+" S="+which;
            const auto [a,b]=FramesOf(scene);
            // S: the build's own (LiveViewMapsFor; no value in this build), the nominal one given by name, and a made-up one. The made-up one is given to
            // both ways alike.
            const unsigned reduced_width=scene.width>640?scene.width/2:scene.width,reduced_height=scene.width>640?scene.height/2:scene.height;
            px::LiveViewMaps given;
            if(s_name=="nominal")given=synthetic_live_view_maps::NominalD810Maps(reduced_width,reduced_height);
            if(s_name=="synthetic")given=synthetic_live_view_maps::SyntheticD810Maps(reduced_width,reduced_height);
            const px::LiveViewMaps* maps=s_name=="build"?nullptr:&given;
            const auto reference=ReferenceDraw(source,c.orientation,a,b,maps);
            Check(reference.choice.mode==px::PreviewCMode::fixed_composite,label+": the reference draws with the condition");
            if(reference.choice.mode!=px::PreviewCMode::fixed_composite)continue;
            Check((reference.choice.plan.live!=nullptr)==c.registered,label+": the plan is the registered one exactly for the condition v3");

            // The new functions, in the order the loop calls them.
            const auto pair=px::ReduceLivePair(a,b,c.orientation);
            CHECK(SameImage(reference.small_a,pair.a) && SameImage(reference.small_b,pair.b));
            px::LiveCompositeChoice selection;
            CHECK(selection.Refresh(source,c.orientation,pair.a.width,pair.a.height,maps));
            CHECK(!selection.Refresh(source,c.orientation,pair.a.width,pair.a.height,maps));       // the same size: kept
            CHECK(selection.choice && selection.choice->mode==px::PreviewCMode::fixed_composite);
            if(!selection.choice)continue;
            CHECK(!px::BakedChoiceInForce(*selection.choice,std::shared_ptr<StandInRuntime>{}));   // no runtime
            const auto frame=px::DrawLiveComposite(*selection.choice,pair.a,pair.b);
            Check(frame.outcome==px::LiveCompositeOutcome::drawn,label+": drawn");
            Check(SameBytes(frame.pixels,reference.picture),label+": the pixels are the pixels of the code before the move");
            Check(frame.ratio_minimum==reference.ratio_minimum && frame.ratio_maximum==reference.ratio_maximum && frame.seam_column==reference.seam_column,
                label+": the brightness ratios and the seam column");
            CHECK(frame.text.empty() && !frame.skip);
            // Twice from the same input: the same pixels.
            const auto again=px::DrawLiveComposite(*selection.choice,pair.a,pair.b);
            Check(again.pixels.bytes==frame.pixels.bytes && again.pixels.width==frame.pixels.width,label+": drawn twice gives the same pixels");
            // The picture is not blank and not the frames' own: it holds the seam of C.
            const auto& bytes=frame.pixels.bytes;
            bool varies=false;
            for(size_t i=4;i<bytes.size() && !varies;i+=4)varies=bytes[i]!=bytes[0];
            Check(!bytes.empty() && (scene.flat || varies),label+": the picture of textured frames is not flat");
            // The fixed value.
            const auto sha=PixelsSha(frame.pixels.width,frame.pixels.height,frame.pixels.bytes);
            const auto reference_sha=PixelsSha(reference.picture.width,reference.picture.height,reference.picture.bytes);
            Check(sha==reference_sha,label+": the SHA-256 of the pixels is the reference's");
            pictures[label]=sha;
            const auto golden=kGolden.find(label);
            if(golden==kGolden.end()){std::cout<<"golden \""<<label<<"\" "<<sha<<" ("<<frame.pixels.width<<"x"<<frame.pixels.height<<")\n";Check(false,label+": no fixed value yet");}
            else Check(golden->second==sha,label+": the SHA-256 of the pixels is the fixed value");
        }
        // S reaches the picture where it should: the build here has no value of S, so its own S is the nominal one; a made-up S that is given changes the picture of a
        // condition v2 or v3 and never that of a v1.
        for(const auto& scene:kScenes){
            const std::string base=std::string(c.label)+" "+scene.name+" S=";
            if(!pictures.count(base+"build") || !pictures.count(base+"nominal") || !pictures.count(base+"synthetic"))continue;
            Check(pictures[base+"build"]==pictures[base+"nominal"],base+": the build's S is the nominal one");
            const bool acts=std::string(c.label).rfind("v1",0)!=0;
            if(scene.flat)continue;   // flat frames give a flat C: S moves nothing that can be seen
            Check((pictures[base+"synthetic"]!=pictures[base+"nominal"])==acts,base+": a made-up S changes the picture of a condition v2 or v3 and not of a v1");
        }
    }
}

void BakedPlan(const fs::path& root){
    const auto source=LoadSource(root);
    if(!source.loaded_v3){Check(false,"baked plan: the condition is read");return;}
    const auto [a,b]=FramesOf(kScenes[1]);
    const auto pair=px::ReduceLivePair(a,b,m2::MountOrientation::normal);
    px::LiveCompositeChoice selection;
    (void)selection.Refresh(source,m2::MountOrientation::normal,pair.a.width,pair.a.height);
    const auto& base=*selection.choice;
    if(base.mode!=px::PreviewCMode::fixed_composite || !base.plan.live){Check(false,"baked plan: the base plan is the registered one");return;}
    const auto rebaked=px::RebakePreviewB(base.plan,m2::RegisteredMapping{m2::content_registration::PoseParameters{0.2,-0.1,0.1,0.5,0.3,0.1},{},std::nullopt});
    Check(rebaked.ok,"baked plan: B's table is baked for a position: "+rebaked.detail);
    if(!rebaked.ok)return;
    const auto runtime=std::make_shared<StandInRuntime>();
    // Nothing baked yet: the base choice is in force.
    CHECK(!px::BakedChoiceInForce(base,runtime));
    // No runtime at all.
    CHECK(!px::BakedChoiceInForce(base,std::shared_ptr<StandInRuntime>{}));
    runtime->plan=std::make_shared<const px::FixedPreviewPlan>(rebaked.plan);
    const auto in_force=px::BakedChoiceInForce(base,runtime);
    CHECK(in_force && in_force->mode==base.mode);
    if(!in_force)return;
    const auto base_frame=px::DrawLiveComposite(base,pair.a,pair.b);
    const auto baked_frame=px::DrawLiveComposite(*in_force,pair.a,pair.b);
    CHECK(base_frame.outcome==px::LiveCompositeOutcome::drawn && baked_frame.outcome==px::LiveCompositeOutcome::drawn);
    // The picture drawn with the baked plan is what the old loop drew with it: RenderFixedPreview of that plan.
    const auto old_baked=OldToPixels(px::RenderFixedPreview(rebaked.plan,pair.a,pair.b).image);
    CHECK(SameBytes(baked_frame.pixels,old_baked));
    // ... and it is not the base picture (the position moved B).
    CHECK(baked_frame.pixels.bytes!=base_frame.pixels.bytes);
    // A choice that is not a registered fixed composite is never replaced.
    px::FixedPreviewChoice unavailable;unavailable.mode=px::PreviewCMode::unavailable;unavailable.plan.skip=m2::FixedCompositeSkip::size_differs;
    CHECK(!px::BakedChoiceInForce(unavailable,runtime));
    px::FixedPreviewChoice uncalibrated;
    CHECK(!px::BakedChoiceInForce(uncalibrated,runtime));
    auto not_registered=base;not_registered.plan.live.reset();
    CHECK(!px::BakedChoiceInForce(not_registered,runtime));
}

// A new size is chosen again; a choice that throws keeps the earlier one.
void ChoiceKeepsItsSize(const fs::path& root){
    const auto source=LoadSource(root);
    px::LiveCompositeChoice selection;
    CHECK(!selection.choice);
    CHECK(selection.Refresh(source,m2::MountOrientation::normal,400,267));
    CHECK(selection.width==400 && selection.height==267);
    CHECK(!selection.Refresh(source,m2::MountOrientation::normal,400,267));
    CHECK(selection.Refresh(source,m2::MountOrientation::normal,640,427));
    CHECK(selection.width==640 && selection.height==427 && selection.choice && selection.choice->plan.view_width==640);
    CHECK(selection.Refresh(source,m2::MountOrientation::normal,400,267));
    CHECK(selection.choice && selection.choice->plan.view_width==400 && selection.choice->plan.view_height==267);
}

// ---- What is not drawn ----
const std::wstring kOldFailedText=L"固定の合成条件でCを描けませんでした。A/Bのフレームの大きさを確認してください";
void NotDrawn(const fs::path& normal_root,const fs::path& rotated_root){
    const auto [a,b]=FramesOf(kScenes[1]);
    const auto pair=px::ReduceLivePair(a,b,m2::MountOrientation::normal);
    const auto expect_unavailable=[&](const char* label,const px::FixedPreviewSource& source,m2::MountOrientation orientation,m2::FixedCompositeSkip skip){
        px::LiveCompositeChoice selection;
        (void)selection.Refresh(source,orientation,pair.a.width,pair.a.height);
        Check(selection.choice && selection.choice->mode==px::PreviewCMode::unavailable,std::string(label)+": the choice is unavailable");
        if(!selection.choice)return;
        const auto frame=px::DrawLiveComposite(*selection.choice,pair.a,pair.b);
        Check(frame.outcome==px::LiveCompositeOutcome::unavailable,std::string(label)+": unavailable");
        Check(frame.skip==skip,std::string(label)+": the code of the refusal");
        Check(frame.pixels.bytes.empty() && frame.pixels.width==0 && frame.pixels.height==0,std::string(label)+": no pixels");
        Check(WidenUtf8Strict(frame.text)==px::FixedPreviewUnavailableText(skip) && !frame.text.empty(),std::string(label)+": the sentence is the preview's");
    };
    // A condition made for the other orientation.
    expect_unavailable("rotated condition on a normal mount",LoadSource(rotated_root),m2::MountOrientation::normal,m2::FixedCompositeSkip::orientation_differs);
    expect_unavailable("normal condition on a rotated mount",LoadSource(normal_root),m2::MountOrientation::rotated_180,m2::FixedCompositeSkip::orientation_differs);
    CHECK(px::FixedPreviewUnavailableText(m2::FixedCompositeSkip::orientation_differs)==L"固定の合成条件の取り付けの向きが、この画面の向きと合いません。Cを描きません");
    // A damaged condition file: the reader says it is invalid and C says why.
    {
        const auto folder=TempParent()/("a0-live-composite-damaged-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        fs::create_directories(folder);
        WriteAll(folder/m2::kFixedCompositeConditionName,"{\"schema\":\"a0.fixed-composite-condition.v3\",\"broken\":");
        const auto damaged=LoadSource(folder);
        CHECK(damaged.Present() && !damaged.loaded && !damaged.loaded_v2 && !damaged.loaded_v3);
        expect_unavailable("damaged condition",damaged,m2::MountOrientation::normal,damaged.reason);
        std::error_code ignored;fs::remove_all(folder,ignored);
    }
    // No condition at all: the uncalibrated C is not drawn by this function.
    {
        px::LiveCompositeChoice selection;
        (void)selection.Refresh(px::FixedPreviewSource{},m2::MountOrientation::normal,pair.a.width,pair.a.height);
        CHECK(selection.choice && selection.choice->mode==px::PreviewCMode::uncalibrated);
        const auto frame=px::DrawLiveComposite(*selection.choice,pair.a,pair.b);
        CHECK(frame.outcome==px::LiveCompositeOutcome::not_fixed && frame.pixels.bytes.empty() && frame.text.empty() && !frame.skip);
    }
    // A size that the plan cannot be made for (nothing was seen yet).
    {
        px::LiveCompositeChoice selection;
        (void)selection.Refresh(LoadSource(normal_root),m2::MountOrientation::normal,0,0);
        CHECK(selection.choice && selection.choice->mode==px::PreviewCMode::unavailable);
        const auto frame=px::DrawLiveComposite(*selection.choice,pair.a,pair.b);
        CHECK(frame.outcome==px::LiveCompositeOutcome::unavailable && frame.pixels.bytes.empty());
    }
    // Every refusal the plan has, with the sentence of the preview.
    for(const auto skip:{m2::FixedCompositeSkip::condition_absent,m2::FixedCompositeSkip::condition_invalid,m2::FixedCompositeSkip::orientation_differs,
            m2::FixedCompositeSkip::size_differs,m2::FixedCompositeSkip::seam_outside_overlap,m2::FixedCompositeSkip::profile_absent,
            m2::FixedCompositeSkip::profile_differs,m2::FixedCompositeSkip::pose_outside_envelope}){
        // The plan of a refusal that comes from the condition was made for a size (the frames have one); only a pair whose two sizes differ
        // is planned for 0 x 0 (checked right below).
        px::FixedPreviewChoice choice;choice.mode=px::PreviewCMode::unavailable;choice.plan.skip=skip;
        choice.plan.view_width=pair.a.width;choice.plan.view_height=pair.a.height;
        const auto frame=px::DrawLiveComposite(choice,pair.a,pair.b);
        const std::string label=std::string("refusal ")+std::string(m2::FixedCompositeSkipCode(skip));
        Check(frame.outcome==px::LiveCompositeOutcome::unavailable && frame.skip==skip,label);
        Check(WidenUtf8Strict(frame.text)==px::FixedPreviewUnavailableText(skip),label+": sentence");
    }
    // The size refusal of a pair whose two sizes differ (planned for 0 x 0) has its own draft sentence; the approved one is not used for it.
    {
        px::FixedPreviewChoice choice;choice.mode=px::PreviewCMode::unavailable;choice.plan.skip=m2::FixedCompositeSkip::size_differs;
        const auto frame=px::DrawLiveComposite(choice,pair.a,pair.b);
        CHECK(frame.outcome==px::LiveCompositeOutcome::unavailable && frame.skip==m2::FixedCompositeSkip::size_differs);
        CHECK(frame.text==px::LiveCompositeSizesDifferDraftText() && !frame.text.empty());
        CHECK(WidenUtf8Strict(frame.text)!=px::FixedPreviewUnavailableText(m2::FixedCompositeSkip::size_differs));
    }
    // An unavailable choice that names no refusal is a failure to draw, not a crash.
    {
        px::FixedPreviewChoice choice;choice.mode=px::PreviewCMode::unavailable;
        const auto frame=px::DrawLiveComposite(choice,pair.a,pair.b);
        CHECK(frame.outcome==px::LiveCompositeOutcome::failed && WidenUtf8Strict(frame.text)==kOldFailedText);
    }
    // Frames that do not fit the plan (the plan was made for 400 x 267; these are 300 x 200): the preview said this sentence and drew nothing.
    {
        const auto source=LoadSource(normal_root);
        px::LiveCompositeChoice selection;
        (void)selection.Refresh(source,m2::MountOrientation::normal,pair.a.width,pair.a.height);
        const auto fitted=px::ReduceLivePair(TexturedFrame(300,200,1),TexturedFrame(300,200,2),m2::MountOrientation::normal);
        const auto frame=px::DrawLiveComposite(*selection.choice,fitted.a,fitted.b);
        Check(frame.outcome==px::LiveCompositeOutcome::failed,"frames of another size are a failure to draw");
        CHECK(frame.pixels.bytes.empty() && !frame.skip);
        CHECK(WidenUtf8Strict(frame.text)==kOldFailedText && frame.text==px::LiveCompositeDrawFailedText());
        // The reference throws on the same input (what the old code caught).
        REJECT(px::RenderFixedPreview(selection.choice->plan,fitted.a,fitted.b));
    }
}

void Utf8(){
    const std::vector<std::wstring> texts{L"",L"abc",L"固定の合成条件",L"A/B のフレーム ※",L"é€",L"\U0001F600 x"};
    for(const auto& text:texts){
        const auto utf8=px::LiveCompositeUtf8Of(text);
        CHECK(WidenUtf8Strict(utf8)==text);
    }
    // A lone surrogate is the replacement character, never an invalid sequence.
    const std::wstring lone{L'a',static_cast<wchar_t>(0xD800),L'b'};
    CHECK(px::LiveCompositeUtf8Of(lone)==std::string("a\xEF\xBF\xBD""b"));
    const std::wstring low_first{static_cast<wchar_t>(0xDC00),static_cast<wchar_t>(0xD800)};
    CHECK(px::LiveCompositeUtf8Of(low_first)==std::string("\xEF\xBF\xBD\xEF\xBF\xBD"));
}

// ---- The header as a file: what a product Agent must not carry, and the words of a window ----
std::string StripComments(const std::string& text){
    std::string out;
    for(size_t i=0;i<text.size();){
        if(text.compare(i,2,"//")==0){while(i<text.size() && text[i]!='\n')++i;}
        else if(text.compare(i,2,"/*")==0){const auto end=text.find("*/",i+2);i=end==std::string::npos?text.size():end+2;}
        else if(text[i]=='"'){out+=text[i++];while(i<text.size() && text[i]!='"'){if(text[i]=='\\' && i+1<text.size())out+=text[i++];out+=text[i++];}if(i<text.size())out+=text[i++];}
        else out+=text[i++];
    }
    return out;
}
std::string Lower(std::string text){std::transform(text.begin(),text.end(),text.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});return text;}
// The words that the Agent's source check forbids (tests/wpd_camera_agent_source_tests.cmake: the foreach of words, the identifiers ending in _override, the
// calls ->Delete( SetValues( Resources(, and the opcodes, matched on the lower case text), then the words of a window, then any #if.
const std::vector<std::string> kAgentWords{"AllowedD810PreviewRequest","AdmitD810PreviewDispatch","DispatchAfPoint","ApplyAfPoint","PreviewFocusMailbox",
    "BuildPreviewFocusRequest","AllowedWpdStillRequest","PreviewSessionOwner","LiveCaptureProbe","WpdSettings","DeleteRecoveredObject","DefaultIdentityMapPath",
    "GetEnvironmentVariable","getenv","_wgetenv","dupenv","EnvironmentValue","RealEnvironmentVariable","ApplyTimeoutEnvironmentOverrides","ExpandEnvironmentStrings",
    "EnumObjects","CreateObjectWithPropertiesAndData","GetEnvironmentStrings","_wenviron","_environ","RegOpenKey","RegGetValue","RegQueryValue","GetProcAddress","LoadLibrary"};
const std::vector<std::string> kAgentOpcodes{"9205","9204","90c1","90c0","1016","9207","90c2","90cb"};
const std::vector<std::string> kWindowWords{"HWND","HDC","SendMessage","InvalidateRect","CreateWindow"};
std::vector<std::string> Hits(const std::string& raw){
    const auto text=StripComments(raw);
    const auto lower=Lower(text);
    std::vector<std::string> hits;
    for(const auto& word:kAgentWords)if(text.find(word)!=std::string::npos)hits.push_back(word);
    for(const auto& opcode:kAgentOpcodes)if(lower.find("0x"+opcode)!=std::string::npos)hits.push_back("0x"+opcode);
    for(size_t at=text.find("_override");at!=std::string::npos;at=text.find("_override",at+1))
        if(at>0 && std::isalnum(static_cast<unsigned char>(text[at-1])))hits.push_back("_override");
    for(const auto* call:{"->Delete(","SetValues(","Resources("})
        if(text.find(call)!=std::string::npos)hits.push_back(call);
    for(const auto& word:kWindowWords)if(text.find(word)!=std::string::npos)hits.push_back(word);
    // Any #if, #ifdef, #ifndef, #elif.
    for(size_t at=0;(at=text.find('#',at))!=std::string::npos;++at){
        size_t i=at+1;while(i<text.size() && (text[i]==' ' || text[i]=='\t'))++i;
        const auto word=text.substr(i,5);
        if(word.compare(0,2,"if")==0 || word.compare(0,4,"elif")==0)hits.push_back("#if");
    }
    // An include of the Windows header: the functions here need none.
    if(lower.find("<windows.h>")!=std::string::npos || lower.find("\"windows.h\"")!=std::string::npos)hits.push_back("windows.h");
    return hits;
}

void SourceOfTheHeader(const fs::path& root){
    const auto path=root/"src"/"phase0"/"include"/"a0"/"phase0"/"experimental"/"live_composite_frame.hpp";
    const auto text=ReadAll(path);
    Check(!text.empty(),"the header is read");
    // The scan sees what it is meant to see: the header's own functions are in what it reads.
    CHECK(StripComments(text).find("DrawLiveComposite")!=std::string::npos && StripComments(text).find("ReduceLiveFrame")!=std::string::npos);
    const auto hits=Hits(text);
    for(const auto& hit:hits)std::cerr<<"the header holds: "<<hit<<'\n';
    Check(hits.empty(),"the header holds none of the words of a product Agent's check, no #if and no window");
    // Blindness: the scan finds each word when it is put in (and ignores it in a comment).
    for(const auto& word:kAgentWords)Check(!Hits(text+"\nvoid injected(){"+word+"(0);}\n").empty(),"the scan finds "+word);
    for(const auto& opcode:kAgentOpcodes)Check(!Hits(text+"\nconst unsigned injected=0X"+opcode+";\n").empty(),"the scan finds opcode "+opcode);
    for(const auto& word:kWindowWords)Check(!Hits(text+"\nvoid injected(){"+word+"(0);}\n").empty(),"the scan finds "+word);
    CHECK(!Hits(text+"\nint injected_override;\n").empty());
    CHECK(!Hits(text+"\nvoid injected(Object* object){object->Delete(0);}\n").empty());
    CHECK(!Hits(text+"\nvoid injected(Object* object){object->SetValues(0);}\n").empty());
    CHECK(!Hits(text+"\nvoid injected(Object* object){object->Resources(0);}\n").empty());
    CHECK(!Hits(text+"\n#if defined(X)\n#endif\n").empty());
    CHECK(!Hits(text+"\n#ifdef X\n#endif\n").empty());
    CHECK(!Hits(text+"\n#include <Windows.h>\n").empty());
    CHECK(Hits(text+"\n// getenv HWND #if\n/* SendMessage */\n").empty());
}

// The files that the header reads from this repository, and what each of them holds of the same words. Printed, not judged: what the Agent's
// own source check reads is the preprocessed text, and it is the one that decides when a later change includes this header.
std::set<std::string> IncludeClosure(const fs::path& root,const fs::path& start){
    const std::vector<fs::path> roots{root/"src"/"phase0"/"include",root/"src"/"m2"/"include",root/"src"/"common"/"include"};
    std::set<std::string> seen;
    std::vector<fs::path> todo{start};
    while(!todo.empty()){
        const auto file=todo.back();todo.pop_back();
        if(!seen.insert(file.generic_string()).second)continue;
        const auto text=ReadAll(file);
        for(size_t at=0;(at=text.find("#include \"",at))!=std::string::npos;){
            at+=10;const auto end=text.find('"',at);if(end==std::string::npos)break;
            const auto name=text.substr(at,end-at);
            for(const auto& base:roots){
                const auto candidate=base/name;
                if(fs::exists(candidate)){todo.push_back(candidate);break;}
            }
            at=end;
        }
    }
    return seen;
}
void IncludesOfTheHeader(const fs::path& root){
    const auto path=root/"src"/"phase0"/"include"/"a0"/"phase0"/"experimental"/"live_composite_frame.hpp";
    const auto closure=IncludeClosure(root,path);
    Check(closure.size()>5,"the include closure of the header is found");
    size_t dirty=0;
    for(const auto& file:closure){
        const auto hits=Hits(ReadAll(file));
        if(hits.empty())continue;
        ++dirty;
        std::cout<<"include closure: "<<fs::path(file).filename().string()<<" holds";
        for(const auto& hit:hits)std::cout<<' '<<hit;
        std::cout<<'\n';
    }
    std::cout<<"include closure: "<<closure.size()<<" repository files, "<<dirty<<" with a word of the Agent's check, a #if or a window word\n";
}

// ---- Quarter turns by side (#463 stage 2) ----
// The source of a condition v3 calibrated with `placement`, in the record's one form for it (orientation alone for the placements that one
// MountOrientation says with camera A at the left, the placement otherwise). The cameras of the profile are the loaded ones for every placement.
px::FixedPreviewSource SourceAt(const px::FixedPreviewSource& loaded,const m2::RigPlacement& placement){
    auto source=loaded;
    if(!source.loaded_v3)return source;
    auto& condition=source.loaded_v3->condition;
    if(m2::IsMountOrientationPlacement(placement)){condition.orientation=*m2::UniformMountOrientation(placement);condition.placement.reset();}
    else{condition.orientation=m2::MountOrientation::normal;condition.placement=placement;}
    return source;
}

// The reduction by side: each frame turned by the count of its side, the stored size kept; #0 and #4 are the reduction of stage 1 byte for byte;
// two stored sizes that differ give the size 0 x 0 and still the two frames.
void QuarterTurnReduction(){
    const auto a=TexturedFrame(1281,855,1),b=TexturedFrame(1281,855,2);
    const auto small_a=px::ReduceLiveFrame(a),small_b=px::ReduceLiveFrame(b);
    for(std::size_t i=0;i<kTwelvePlacements.size();++i){
        const auto turns=m2::SideTurnsOf(kTwelvePlacements[i]);
        const std::string label="QuarterTurnReduction #"+std::to_string(i);
        const auto pair=px::ReduceLivePair(a,b,turns);
        Check(pair.view_width==small_a.width && pair.view_height==small_a.height,label+": the stored size");
        Check(SameImage(pair.a,m2::TurnImage(small_a,turns.left)) && SameImage(pair.b,m2::TurnImage(small_b,turns.right)),label+": each side by its count");
        Check(pair.a.width==m2::TurnedSize(small_a.width,small_a.height,turns.left).width && pair.b.height==m2::TurnedSize(small_b.width,small_b.height,turns.right).height,
            label+": the turned size");
        const render::BgrImage untouched{3,2,std::vector<std::uint8_t>(18,7)};
        render::BgrImage snap_a=untouched,snap_b=untouched;
        const SteadyTime now=SteadyTime{}+std::chrono::hours(1);
        Check(px::SnapshotReducedLivePair(a,b,now,now,now,turns,snap_a,snap_b) && SameImage(snap_a,pair.a) && SameImage(snap_b,pair.b),label+": the snapshot");
        if(i==0 || i==4){
            const auto orientation=i==0?m2::MountOrientation::normal:m2::MountOrientation::rotated_180;
            const auto reference=live_turn_reference::OrientPair(small_a,small_b,orientation);
            const auto by_mount=px::ReduceLivePair(a,b,orientation);
            Check(SameImage(pair.a,reference.a) && SameImage(pair.b,reference.b) && SameImage(by_mount.a,reference.a) && SameImage(by_mount.b,reference.b),
                label+": the reduction of stage 1");
        }
    }
    const auto other=TexturedFrame(1280,848,2);
    const auto turns8=m2::SideTurnsOf(kTwelvePlacements[8]);
    const auto differing=px::ReduceLivePair(a,other,turns8);
    const auto small_other=px::ReduceLiveFrame(other);
    CHECK(small_other.width!=small_a.width && differing.view_width==0 && differing.view_height==0);
    CHECK(SameImage(differing.a,m2::TurnImage(small_a,turns8.left)) && SameImage(differing.b,m2::TurnImage(small_other,turns8.right)));
}

// A sheet of nine round marks, painted into the stored live frame of each camera by its own projection and S: the brightness of a pixel is a
// Gaussian of the distance, on the paper, of the pixel from the middle of the mark (the camera's local scale inverted at the middle), so a mark
// is round on the paper and its middle is where the camera puts it. 640 x 424 is the live size that S acts on; the background is 100.
constexpr std::array<double,3> kMarkX{550.0,580.0,610.0};
constexpr std::array<double,3> kMarkY{108.0,120.0,132.0};
constexpr double kMarkSigmaMm=1.6;
px::LiveFramePixels MarkedFrame(const render::CameraProjection& camera,const m2::StillToLiveMapping& map,unsigned w,unsigned h){
    std::vector<double> level(static_cast<std::size_t>(w)*h,100.0);
    const auto stored=[&](double x,double y){
        render::Point raw{};
        if(!render::TryProjectDocument(camera,{x,y},raw))throw std::runtime_error("a mark is not projected");
        return render::Point{raw.x*map.scale_x+map.offset_x,raw.y*map.scale_y+map.offset_y};
    };
    for(const double mx:kMarkX)for(const double my:kMarkY){
        const auto c=stored(mx,my),px_=stored(mx+0.5,my),nx=stored(mx-0.5,my),py=stored(mx,my+0.5),ny=stored(mx,my-0.5);
        // d stored / d paper (per mm), and its inverse.
        const double j00=px_.x-nx.x,j01=py.x-ny.x,j10=px_.y-nx.y,j11=py.y-ny.y;
        const double det=j00*j11-j01*j10;
        if(!(std::abs(det)>0))throw std::runtime_error("a mark has no scale");
        const double i00=j11/det,i01=-j01/det,i10=-j10/det,i11=j00/det;
        const int reach=static_cast<int>(std::ceil(6.0*kMarkSigmaMm*std::max({std::abs(j00),std::abs(j01),std::abs(j10),std::abs(j11)})))+1;
        for(int v=static_cast<int>(c.y)-reach;v<=static_cast<int>(c.y)+reach;++v)for(int u=static_cast<int>(c.x)-reach;u<=static_cast<int>(c.x)+reach;++u){
            if(u<0 || v<0 || u>=static_cast<int>(w) || v>=static_cast<int>(h))continue;
            const double du=u-c.x,dv=v-c.y;
            const double ex=i00*du+i01*dv,ey=i10*du+i11*dv;
            level[static_cast<std::size_t>(v)*w+u]+=150.0*std::exp(-(ex*ex+ey*ey)/(2*kMarkSigmaMm*kMarkSigmaMm));
        }
    }
    px::LiveFramePixels frame{w,h,std::vector<std::uint8_t>(static_cast<std::size_t>(w)*h*4,0)};
    for(std::size_t i=0;i<level.size();++i){
        const auto value=static_cast<std::uint8_t>(std::clamp(std::lround(level[i]),0L,255L));
        frame.bytes[i*4]=frame.bytes[i*4+1]=frame.bytes[i*4+2]=value;
    }
    return frame;
}
// The weighted middle of the brightness above the background in a window of the picture.
std::optional<render::Point> MarkMiddle(const px::LiveFramePixels& picture,double x,double y,double reach){
    double sum=0,sx=0,sy=0;
    for(int v=static_cast<int>(std::floor(y-reach));v<=static_cast<int>(std::ceil(y+reach));++v)
        for(int u=static_cast<int>(std::floor(x-reach));u<=static_cast<int>(std::ceil(x+reach));++u){
            if(u<0 || v<0 || u>=static_cast<int>(picture.width) || v>=static_cast<int>(picture.height))return std::nullopt;
            const double weight=std::max(0.0,static_cast<double>(picture.bytes[(static_cast<std::size_t>(v)*picture.width+u)*4])-105.0);
            sum+=weight;sx+=weight*u;sy+=weight*v;
        }
    if(!(sum>0))return std::nullopt;
    return render::Point{sx/sum,sy/sum};
}

// T-B5: for the twelve placements, the picture of C drawn from the frames as they are turned on the screen puts each of nine marks of the
// paper where the JPEG's drawing has it (the point of the paper on the condition's raster, at the scale of C), within one pixel of C; the
// click of a mark gives the camera of its side and the pixel of that camera's frame in the stored order. The frames of a placement with
// camera B at the left are painted with S of camera B there (the slots of the picture). A count that the condition was not made with, and a
// pair whose stored sizes differ, are not drawn and throw nothing.
void QuarterTurnDrawing(const px::FixedPreviewSource& loaded){
    if(!loaded.loaded_v3){Check(false,"QuarterTurnDrawing: the condition is read");return;}
    const unsigned w=640,h=424;
    const auto maps=synthetic_live_view_maps::SyntheticD810Maps(w,h);
    const auto& raster=loaded.loaded_v3->condition.raster;
    const double sx=w/7360.0,pitch_live=(25.4/raster.dpi)/sx;
    const double left_mm=raster.region_um.left/1000.0,top_mm=raster.region_um.top/1000.0;
    const double reach=6.0/pitch_live;   // 6 mm of the paper, half the distance between two marks
    for(std::size_t i=0;i<kTwelvePlacements.size();++i){
        const auto& placement=kTwelvePlacements[i];
        const auto turns=m2::SideTurnsOf(placement);
        const std::string label="QuarterTurnDrawing #"+std::to_string(i);
        const auto source=SourceAt(loaded,placement);
        const auto& profile=source.loaded_v3->profile.parameters;
        const auto in_slots=px::LiveViewMapsInSlots(placement,w,h,&maps);
        const auto frame_left=MarkedFrame(profile.camera_a,in_slots.camera_a,w,h),frame_right=MarkedFrame(profile.camera_b,in_slots.camera_b,w,h);
        const auto pair=px::ReduceLivePair(frame_left,frame_right,turns);
        Check(pair.view_width==w && pair.view_height==h,label+": the stored size");
        px::LiveCompositeChoice selection;
        Check(selection.Refresh(source,turns,pair.view_width,pair.view_height,&maps,&placement),label+": chosen");
        Check(!selection.Refresh(source,turns,pair.view_width,pair.view_height,&maps,&placement),label+": kept for the same size and counts");
        if(!selection.choice || selection.choice->mode!=px::PreviewCMode::fixed_composite){
            Check(false,label+": drawn with the condition");
            if(selection.choice)std::cerr<<"  "<<selection.choice->plan.detail<<'\n';
            continue;
        }
        const auto frame=px::DrawLiveComposite(*selection.choice,pair.a,pair.b);
        Check(frame.outcome==px::LiveCompositeOutcome::drawn,label+": drawn");
        if(frame.outcome!=px::LiveCompositeOutcome::drawn)continue;
        const auto geometry=px::LiveCompositeGeometryOf(selection.choice->plan,placement);
        Check(geometry.has_value(),label+": the geometry of the click");
        if(turns!=m2::SideTurns{})Check(!px::LiveCompositeGeometryOf(selection.choice->plan,m2::RigPlacement{}),label+": a click with other counts is refused");
        double worst=0;
        int found=0;
        for(const double mx:kMarkX)for(const double my:kMarkY){
            const render::Point expected{(mx-left_mm)/pitch_live-0.5,(my-top_mm)/pitch_live-0.5};
            const auto middle=MarkMiddle(frame.pixels,expected.x,expected.y,reach);
            if(!middle)continue;
            ++found;
            worst=std::max(worst,std::hypot(middle->x-expected.x,middle->y-expected.y));
            if(!geometry)continue;
            // The click of the mark: the pixel of the frame of each camera that shows it, in the stored order (the frame is the JPEG here).
            const auto cx=static_cast<std::uint32_t>(std::lround(expected.x)),cy=static_cast<std::uint32_t>(std::lround(expected.y));
            const render::Point paper{left_mm+(cx+.5)*pitch_live,top_mm+(cy+.5)*pitch_live};
            for(const auto side:{px::LiveCompositeSide::First,px::LiveCompositeSide::Second}){
                const auto point=px::LiveCompositeToJpeg(*geometry,side,cx,cy,w,h);
                if(point.kind!=px::LiveCompositePointKind::Shown)continue;
                const bool first=side==px::LiveCompositeSide::First;
                render::Point raw{};
                if(!render::TryProjectDocument(first?profile.camera_a:profile.camera_b,paper,raw)){Check(false,label+": the mark is projected");continue;}
                const auto& map=first?in_slots.camera_a:in_slots.camera_b;
                const double u=raw.x*map.scale_x+map.offset_x,v=raw.y*map.scale_y+map.offset_y;
                Check(std::abs(double(point.x)-u)<=1.0 && std::abs(double(point.y)-v)<=1.0,label+": the click is the stored pixel of the camera of its side");
                Check(px::LiveCompositeAliasAt(*geometry,side)==m2::RigBodyAlias(first?placement.left.body:placement.right.body),label+": the alias of the side");
            }
        }
        Check(found==9 && worst<=1.0,label+": the marks are where the JPEG has them (worst "+std::to_string(worst)+" px of C)");
    }
    // Counts that the condition was not made with: chosen again, not drawn, nothing thrown.
    {
        const auto source=SourceAt(loaded,kTwelvePlacements[8]);
        const auto [a,b]=FramesOf(kScenes[1]);
        const auto pair=px::ReduceLivePair(a,b,m2::SideTurnsOf(kTwelvePlacements[8]));
        px::LiveCompositeChoice selection;
        CHECK(selection.Refresh(source,m2::SideTurnsOf(kTwelvePlacements[8]),pair.view_width,pair.view_height,&maps,&kTwelvePlacements[8]));
        CHECK(selection.choice && selection.choice->mode==px::PreviewCMode::fixed_composite);
        CHECK(selection.Refresh(source,m2::SideTurnsOf(kTwelvePlacements[9]),pair.view_width,pair.view_height,&maps,&kTwelvePlacements[9]));
        CHECK(selection.choice && selection.choice->mode==px::PreviewCMode::unavailable && selection.choice->plan.skip==m2::FixedCompositeSkip::orientation_differs);
        const auto turned=px::ReduceLivePair(a,b,m2::SideTurnsOf(kTwelvePlacements[9]));
        if(selection.choice){
            const auto frame=px::DrawLiveComposite(*selection.choice,turned.a,turned.b);
            CHECK(frame.outcome==px::LiveCompositeOutcome::unavailable && frame.skip==m2::FixedCompositeSkip::orientation_differs && frame.pixels.bytes.empty());
        }
        // Two stored sizes that differ: the size 0 x 0, a refusal of the size, and the frames are still there.
        const auto differing=px::ReduceLivePair(TexturedFrame(640,424,1),TexturedFrame(640,427,2),m2::SideTurnsOf(kTwelvePlacements[8]));
        CHECK(differing.view_width==0 && differing.view_height==0 && !differing.a.bgr.empty() && !differing.b.bgr.empty());
        px::LiveCompositeChoice none;
        CHECK(none.Refresh(source,m2::SideTurnsOf(kTwelvePlacements[8]),differing.view_width,differing.view_height,&maps,&kTwelvePlacements[8]));
        CHECK(none.choice && none.choice->mode==px::PreviewCMode::unavailable && none.choice->plan.skip==m2::FixedCompositeSkip::size_differs);
        if(none.choice){
            const auto frame=px::DrawLiveComposite(*none.choice,differing.a,differing.b);
            CHECK(frame.outcome==px::LiveCompositeOutcome::unavailable && frame.skip==m2::FixedCompositeSkip::size_differs);
        }
    }
}

// #464 H-2: a caller that gives no placement gives the frames with camera A at the left (neither the camera agent nor the development window
// is such a caller: both give the placement of their LiveCompositeArrangement, WindowArrangementDrawsLikeTheAgent below). For each of the twelve
// placements, a condition that puts camera B at the left is refused by that caller (orientation_differs with the detail of the placement,
// nothing planned, nothing drawn), whatever the counts; a condition with camera A at the left gives that caller the choice it had before (the
// same as ChoosePreviewC), and the caller that gives the placement is never refused.
void NoPlacementRefusesCameraBLeft(const px::FixedPreviewSource& loaded){
    if(!loaded.loaded_v3){Check(false,"NoPlacementRefusesCameraBLeft: the condition is read");return;}
    const unsigned w=640,h=424;
    const auto maps=synthetic_live_view_maps::SyntheticD810Maps(w,h);
    const auto [a,b]=FramesOf(kScenes[1]);
    // The twelve, and one whose bodies are turned one by an odd and one by an even count (the wide search calibrates it, so the choice for it is held the same way).
    std::vector<m2::RigPlacement> placements(kTwelvePlacements.begin(),kTwelvePlacements.end());
    placements.push_back(rig_turn_cases_detail::Placed(rig_turn_cases_detail::A,0,rig_turn_cases_detail::B,1));
    for(std::size_t i=0;i<placements.size();++i){
        const auto& placement=placements[i];
        const auto turns=m2::SideTurnsOf(placement);
        const std::string label="NoPlacementRefusesCameraBLeft #"+std::to_string(i);
        const auto source=SourceAt(loaded,placement);
        const bool b_left=placement.left.body==m2::RigBody::cam_b;
        Check(px::LiveConditionPutsCameraBLeft(source)==b_left,label+": the side of camera B is read from the record");
        const auto pair=px::ReduceLivePair(a,b,turns);
        px::LiveCompositeChoice without_placement;
        Check(without_placement.Refresh(source,turns,pair.view_width,pair.view_height),label+": chosen without a placement");
        px::LiveCompositeChoice with_maps;
        Check(with_maps.Refresh(source,turns,pair.view_width,pair.view_height,&maps),label+": chosen with S and without a placement");
        if(!without_placement.choice || !with_maps.choice)continue;
        if(b_left){
            for(const auto* choice:{&*without_placement.choice,&*with_maps.choice}){
                Check(px::IsLiveCompositePlacementRefusal(*choice) && choice->mode==px::PreviewCMode::unavailable,label+": refused");
                Check(choice->plan.skip==m2::FixedCompositeSkip::orientation_differs && !choice->plan.mapped && !choice->plan.live,label+": nothing planned");
                Check(choice->plan.turns==turns && choice->plan.view_width==pair.view_width,label+": the counts and the size of the refusal");
                const auto frame=px::DrawLiveComposite(*choice,pair.a,pair.b);
                Check(frame.outcome==px::LiveCompositeOutcome::unavailable && frame.pixels.bytes.empty() &&
                    frame.skip==m2::FixedCompositeSkip::orientation_differs,label+": nothing drawn, and the reason is said");
            }
            Check(px::IsLiveCompositePlacementRefusal(px::ChooseLiveComposite(source,turns,pair.view_width,pair.view_height)),label+": refused without S");
            if(const auto mount=m2::UniformMountOrientation(placement))
                Check(px::IsLiveCompositePlacementRefusal(px::ChooseLiveComposite(source,*mount,pair.view_width,pair.view_height)),label+": refused by the form of one orientation");
        }else{
            // Camera A at the left: what ChoosePreviewC gives, as before.
            const auto before=px::ChoosePreviewC(source,turns,pair.view_width,pair.view_height);
            Check(!px::IsLiveCompositePlacementRefusal(*without_placement.choice) && without_placement.choice->mode==before.mode &&
                without_placement.choice->plan.skip==before.plan.skip,label+": the choice of before");
            Check(!px::IsLiveCompositePlacementRefusal(*with_maps.choice),label+": not refused with S");
        }
        // The caller that gives the placement (the Agent) is never refused by it.
        px::LiveCompositeChoice with_placement;
        Check(with_placement.Refresh(source,turns,pair.view_width,pair.view_height,&maps,&placement) && with_placement.choice &&
            !px::IsLiveCompositePlacementRefusal(*with_placement.choice),label+": not refused with the placement");
    }
    // A record v3 (no placement) is never refused.
    Check(!px::LiveConditionPutsCameraBLeft(loaded) && !px::LiveConditionPutsCameraBLeft(px::FixedPreviewSource{}),"a record without a placement is not camera B at the left");
}

// #464 H-2: the development window draws C as the camera agent's lane does. The lane is given the frames in the order of the placement of its
// condition (the session's ReadFramesInSlots), turns them by the condition's counts and gives that placement to Refresh. The window's merge loop
// holds the frames in registered order (CAM-A, CAM-B) and calls ReduceLivePairInSlots, SnapshotReducedLivePairInSlots and Refresh with its
// arrangement. Since #464 M-12 that arrangement is, for a condition v3 that the Agent's reader drew, the lane's own (the condition's placement and
// counts: WindowDrawingOf, wpd_window_rig_read.hpp, held against the Agent in agent_stage2_agreement_tests); the counts of one mount orientation
// (SideTurnsOfMount) are the window's only without such a condition. Below, the arrangement is made with each mount orientation's counts, so that
// both answers of the shared functions are held: for each of the twelve placements and each mount orientation:
//  - the arrangement's placement is the condition's placement;
//  - when the counts are the condition's (always the case for the window with a condition v3), the window's pair, choice and picture are the
//    lane's, byte for byte, camera B at the left included, with the S of the test and with the build's S (the window gives none);
//  - counts that are not the condition's are refused by the choice (orientation_differs), never with the refusal of the placement, and nothing
//    is drawn: a caller that gives them draws no joined picture, which is why the window gives the condition's;
//  - the pair of the estimate (the snapshot) is the pair that C is drawn from.
// For today's placement (#0 normal, #4 rotated by 180 degrees) the window's new calls give the pixels of its calls before (ReduceLivePair and
// the form of Refresh with one MountOrientation, no placement), byte for byte, and the same refusal for the other mount orientation.
void WindowArrangementDrawsLikeTheAgent(const px::FixedPreviewSource& loaded){
    if(!loaded.loaded_v3){Check(false,"WindowArrangementDrawsLikeTheAgent: the condition is read");return;}
    const unsigned w=640,h=424;
    const auto maps=synthetic_live_view_maps::SyntheticD810Maps(w,h);
    const auto same_pixels=[](const px::LiveFramePixels& a,const px::LiveFramePixels& b){return a.width==b.width && a.height==b.height && a.bytes==b.bytes;};
    // Not a mount orientation: the window holds no arrangement without a condition v3 other than camera A at the left.
    Check(px::LiveCompositeArrangementOf(px::FixedPreviewSource{},m2::SideTurnsOfMount(m2::MountOrientation::rotated_180)).placement==m2::RigPlacement{},
        "an arrangement without a condition v3 has camera A at the left");
    for(std::size_t i=0;i<kTwelvePlacements.size();++i){
        const auto& placement=kTwelvePlacements[i];
        const auto turns=m2::SideTurnsOf(placement);
        const std::string label="WindowArrangementDrawsLikeTheAgent #"+std::to_string(i);
        const auto source=SourceAt(loaded,placement);
        const auto& profile=source.loaded_v3->profile.parameters;
        // The frames as the cameras give them, painted with the S of the camera at each side; the window holds them in registered order.
        const auto in_slots=px::LiveViewMapsInSlots(placement,w,h,&maps);
        const auto frame_left=MarkedFrame(profile.camera_a,in_slots.camera_a,w,h),frame_right=MarkedFrame(profile.camera_b,in_slots.camera_b,w,h);
        const bool b_left=placement.left.body==m2::RigBody::cam_b;
        const auto& camera_a=b_left?frame_right:frame_left;
        const auto& camera_b=b_left?frame_left:frame_right;
        // The lane: the frames in slot order, the condition's counts, the condition's placement.
        const auto lane=px::LiveCompositeArrangementOf(source,turns);
        Check(lane.placement==placement && lane.turns==turns,label+": the lane's arrangement is the condition's placement and counts");
        const auto lane_pair=px::ReduceLivePair(frame_left,frame_right,turns);
        const auto lane_in_slots=px::ReduceLivePairInSlots(camera_a,camera_b,lane);
        Check(SameImage(lane_in_slots.a,lane_pair.a) && SameImage(lane_in_slots.b,lane_pair.b) && lane_in_slots.view_width==lane_pair.view_width &&
            lane_in_slots.view_height==lane_pair.view_height,label+": the frames in registered order are put in the slots of the placement");
        for(const auto* given:{&maps,static_cast<const px::LiveViewMaps*>(nullptr)}){
            const std::string with=label+(given?" (the S of the test)":" (the build's S)");
            px::LiveCompositeChoice lane_choice;
            CHECK(lane_choice.Refresh(source,turns,lane_pair.view_width,lane_pair.view_height,given,&lane.placement));
            if(!lane_choice.choice){Check(false,with+": the lane chooses");continue;}
            for(const auto mount:{m2::MountOrientation::normal,m2::MountOrientation::rotated_180}){
                const std::string case_label=with+" "+std::string(m2::MountOrientationName(mount));
                const auto window=px::LiveCompositeArrangementOf(source,m2::SideTurnsOfMount(mount));
                Check(window.placement==placement,case_label+": the window's placement is the condition's");
                // The merge loop: the pair in the slots of the arrangement, the stored size of the reduced frames (what the camera agent gives; the
                // turned frames have the other order at a quarter turn), the arrangement's placement.
                const auto window_pair=px::ReduceLivePairInSlots(camera_a,camera_b,window);
                px::LiveCompositeChoice window_choice;
                CHECK(window_choice.Refresh(source,window.turns,window_pair.view_width,window_pair.view_height,given,&window.placement));
                if(!window_choice.choice){Check(false,case_label+": the window chooses");continue;}
                Check(!px::IsLiveCompositePlacementRefusal(*window_choice.choice),case_label+": never the refusal of the placement");
                // The snapshot of the estimate is the pair that C is drawn from; a pair that is not fresh is not taken.
                render::BgrImage snap_left,snap_right;
                const SteadyTime now=SteadyTime{}+std::chrono::hours(1);
                Check(px::SnapshotReducedLivePairInSlots(camera_a,camera_b,now,now,now,window,snap_left,snap_right) &&
                    SameImage(snap_left,window_pair.a) && SameImage(snap_right,window_pair.b),case_label+": the pair of the estimate");
                Check(!px::SnapshotReducedLivePairInSlots(camera_a,camera_b,now-std::chrono::hours(1),now,now,window,snap_left,snap_right),
                    case_label+": a pair that is not fresh is not taken");
                if(window.turns==turns){
                    Check(SameImage(window_pair.a,lane_pair.a) && SameImage(window_pair.b,lane_pair.b),case_label+": the lane's pair");
                    Check(window_choice.choice->mode==lane_choice.choice->mode && window_choice.choice->plan.skip==lane_choice.choice->plan.skip,
                        case_label+": the lane's choice");
                    if(lane_choice.choice->mode!=px::PreviewCMode::fixed_composite){
                        // With the S of the test the condition is drawn (QuarterTurnDrawing); the build's S may say otherwise for both.
                        if(given)Check(false,case_label+": the lane draws");
                        continue;
                    }
                    const auto lane_frame=px::DrawLiveComposite(*lane_choice.choice,lane_pair.a,lane_pair.b);
                    const auto window_frame=px::DrawLiveComposite(*window_choice.choice,window_pair.a,window_pair.b);
                    Check(lane_frame.outcome==px::LiveCompositeOutcome::drawn && window_frame.outcome==px::LiveCompositeOutcome::drawn &&
                        same_pixels(window_frame.pixels,lane_frame.pixels) && window_frame.seam_column==lane_frame.seam_column,case_label+": the lane's picture, byte for byte");
                }else{
                    Check(window_choice.choice->mode==px::PreviewCMode::unavailable &&
                        window_choice.choice->plan.skip==m2::FixedCompositeSkip::orientation_differs,case_label+": counts that are not the condition's are refused by the choice");
                    const auto window_frame=px::DrawLiveComposite(*window_choice.choice,window_pair.a,window_pair.b);
                    Check(window_frame.outcome==px::LiveCompositeOutcome::unavailable && window_frame.pixels.bytes.empty() &&
                        window_frame.skip==m2::FixedCompositeSkip::orientation_differs,case_label+": nothing drawn, and the reason is said");
                }
            }
        }
        // Today's placement: the window's calls of before, byte for byte (no S given, as the window gives none).
        if(i==0 || i==4){
            for(const auto mount:{m2::MountOrientation::normal,m2::MountOrientation::rotated_180}){
                const std::string case_label=label+" "+std::string(m2::MountOrientationName(mount))+": the window's calls of before";
                const auto before_pair=px::ReduceLivePair(camera_a,camera_b,mount);
                px::LiveCompositeChoice before;
                CHECK(before.Refresh(source,mount,before_pair.a.width,before_pair.a.height));
                const auto window=px::LiveCompositeArrangementOf(source,m2::SideTurnsOfMount(mount));
                const auto window_pair=px::ReduceLivePairInSlots(camera_a,camera_b,window);
                px::LiveCompositeChoice now_choice;
                CHECK(now_choice.Refresh(source,window.turns,window_pair.view_width,window_pair.view_height,nullptr,&window.placement));
                Check(SameImage(window_pair.a,before_pair.a) && SameImage(window_pair.b,before_pair.b),case_label+": the pair");
                if(!before.choice || !now_choice.choice){Check(false,case_label+": chosen");continue;}
                Check(now_choice.choice->mode==before.choice->mode && now_choice.choice->plan.skip==before.choice->plan.skip &&
                    now_choice.choice->plan.view_width==before.choice->plan.view_width && now_choice.choice->plan.view_height==before.choice->plan.view_height &&
                    now_choice.choice->plan.lens_aware==before.choice->plan.lens_aware && now_choice.choice->plan.seam_shift==before.choice->plan.seam_shift,
                    case_label+": the choice");
                const auto before_frame=px::DrawLiveComposite(*before.choice,before_pair.a,before_pair.b);
                const auto now_frame=px::DrawLiveComposite(*now_choice.choice,window_pair.a,window_pair.b);
                Check(now_frame.outcome==before_frame.outcome && now_frame.skip==before_frame.skip && same_pixels(now_frame.pixels,before_frame.pixels) &&
                    now_frame.seam_column==before_frame.seam_column,case_label+": the picture");
            }
        }
    }
}

// #464 L-7: the form of Refresh with one MountOrientation keeps the counts of its choice (SideTurnsOfMount of it), like the form with the
// counts does. A call of the other form with the same counts keeps the choice, and with other counts chooses again. Before, the first form left
// `turns` at its default, so the counts of a rotated choice were read as {0,0}: the form with the counts chose again for nothing, and a call
// with {0,0} on the same size kept a rotated choice. Calls of one form only (today's callers) give the same results as before.
void OrientationFormKeepsItsCounts(const fs::path& normal_root,const fs::path& rotated_root){
    const auto [a,b]=FramesOf(kScenes[1]);
    const auto pair=px::ReduceLivePair(a,b,m2::MountOrientation::normal);
    const unsigned w=pair.view_width,h=pair.view_height;
    const auto normal_counts=m2::SideTurnsOfMount(m2::MountOrientation::normal);
    const auto rotated_counts=m2::SideTurnsOfMount(m2::MountOrientation::rotated_180);
    CHECK(!(normal_counts==rotated_counts));
    const auto rotated_source=LoadSource(rotated_root);
    const auto normal_source=LoadSource(normal_root);
    {
        px::LiveCompositeChoice selection;
        CHECK(selection.Refresh(rotated_source,m2::MountOrientation::rotated_180,w,h));
        CHECK(selection.turns==rotated_counts);
        CHECK(selection.choice && selection.choice->mode==px::PreviewCMode::fixed_composite);
        // The counts of the choice in force: kept.
        CHECK(!selection.Refresh(rotated_source,rotated_counts,w,h));
        CHECK(selection.choice && selection.choice->mode==px::PreviewCMode::fixed_composite);
        // Other counts on the same size: chosen again, and the counts are the new ones.
        CHECK(selection.Refresh(rotated_source,normal_counts,w,h));
        CHECK(selection.turns==normal_counts);
        CHECK(selection.choice && selection.choice->mode==px::PreviewCMode::unavailable &&
            selection.choice->plan.skip==m2::FixedCompositeSkip::orientation_differs);
    }
    {
        px::LiveCompositeChoice selection;
        CHECK(selection.Refresh(normal_source,m2::MountOrientation::normal,w,h));
        CHECK(selection.turns==normal_counts);
        CHECK(!selection.Refresh(normal_source,normal_counts,w,h));
        CHECK(selection.Refresh(normal_source,rotated_counts,w,h));
        CHECK(selection.turns==rotated_counts);
        CHECK(selection.choice && selection.choice->mode==px::PreviewCMode::unavailable &&
            selection.choice->plan.skip==m2::FixedCompositeSkip::orientation_differs);
    }
    {
        // The form with the counts first: the form with one orientation of the same size and counts keeps the choice and its counts.
        px::LiveCompositeChoice selection;
        CHECK(selection.Refresh(rotated_source,rotated_counts,w,h));
        CHECK(!selection.Refresh(rotated_source,m2::MountOrientation::rotated_180,w,h));
        CHECK(selection.turns==rotated_counts);
        CHECK(selection.choice && selection.choice->mode==px::PreviewCMode::fixed_composite);
        // A new size through the form with one orientation chooses again and keeps the counts of that orientation.
        CHECK(selection.Refresh(rotated_source,m2::MountOrientation::rotated_180,w/2,h/2));
        CHECK(selection.turns==rotated_counts && selection.width==w/2 && selection.height==h/2);
    }
}

// The development window with two stored sizes that differ (the two live frames of different sizes). Since 5a36de85 the merge loop gives the
// stored size of the reduced pair (0 x 0 when the two differ), as the camera agent does, so C is refused for its size with the sentence of the
// shared refusal, and nothing is drawn; the frames are still there for the estimate and the capture. Before, the plan was made for the size of
// the left frame, the draw failed and the window said the failed-to-draw sentence (checked below for the placement of today, where the turned
// size is the stored size). Held for the twelve placements, with the S of the test and with the build's S (the window gives none), and for the
// arrangement of the condition, with camera B at the left included: the refusal is the one of the size, never the one of the placement.
void WindowRefusesDifferingStoredSizes(const px::FixedPreviewSource& loaded){
    if(!loaded.loaded_v3){Check(false,"WindowRefusesDifferingStoredSizes: the condition is read");return;}
    const auto maps=synthetic_live_view_maps::SyntheticD810Maps(640,424);
    const auto camera_a=TexturedFrame(640,424,1),camera_b=TexturedFrame(640,427,2);
    for(std::size_t i=0;i<kTwelvePlacements.size();++i){
        const auto& placement=kTwelvePlacements[i];
        const std::string label="WindowRefusesDifferingStoredSizes #"+std::to_string(i);
        const auto source=SourceAt(loaded,placement);
        const auto arrangement=px::LiveCompositeArrangementOf(source,m2::SideTurnsOf(placement));
        const auto reduced=px::ReduceLivePairInSlots(camera_a,camera_b,arrangement);
        Check(reduced.view_width==0 && reduced.view_height==0 && !reduced.a.bgr.empty() && !reduced.b.bgr.empty(),label+": the size 0 x 0 and the frames are there");
        for(const auto* given:{&maps,static_cast<const px::LiveViewMaps*>(nullptr)}){
            const std::string with=label+(given?" (the S of the test)":" (the build's S)");
            px::LiveCompositeChoice selection;
            Check(selection.Refresh(source,arrangement.turns,reduced.view_width,reduced.view_height,given,&arrangement.placement),with+": chosen");
            if(!selection.choice){Check(false,with+": a choice is held");continue;}
            Check(selection.choice->mode==px::PreviewCMode::unavailable && selection.choice->plan.skip==m2::FixedCompositeSkip::size_differs &&
                !px::IsLiveCompositePlacementRefusal(*selection.choice),with+": the refusal is the one of the size");
            const auto frame=px::DrawLiveComposite(*selection.choice,reduced.a,reduced.b);
            Check(frame.outcome==px::LiveCompositeOutcome::unavailable && frame.skip==m2::FixedCompositeSkip::size_differs &&
                frame.pixels.bytes.empty() && WidenUtf8Strict(frame.text)==L"左右のカメラのライブビューの画像の大きさが違うため、Cを描きません" &&
                frame.text==px::LiveCompositeSizesDifferDraftText() && WidenUtf8Strict(frame.text)!=px::FixedPreviewUnavailableText(m2::FixedCompositeSkip::size_differs),
                with+": nothing drawn and the sentence is the draft one for the frames, not the approved one for the condition");
        }
    }
    // The window's call of before (the size of the left frame; today's placement, where it is the stored size): the plan was made, the draw failed.
    {
        const auto source=SourceAt(loaded,kTwelvePlacements[0]);
        const auto arrangement=px::LiveCompositeArrangementOf(source,m2::SideTurnsOf(kTwelvePlacements[0]));
        const auto reduced=px::ReduceLivePairInSlots(camera_a,camera_b,arrangement);
        px::LiveCompositeChoice before;
        CHECK(before.Refresh(source,arrangement.turns,reduced.a.width,reduced.a.height,&maps,&arrangement.placement));
        CHECK(before.choice && before.choice->mode==px::PreviewCMode::fixed_composite);
        if(before.choice){
            const auto frame=px::DrawLiveComposite(*before.choice,reduced.a,reduced.b);
            CHECK(frame.outcome==px::LiveCompositeOutcome::failed && WidenUtf8Strict(frame.text)==kOldFailedText);
        }
    }
}

// #304 (V1, V2, V3): the pass that the development window's merge loop makes over a pair of live frames (TakeLivePairPass: the one function that
// the window calls) and what it gives the pair capture with the picture: the size of the frames and the overlap.
//  - Drawn with a condition (fixed): the stored size of the reduced frames, whatever the counts of the cameras (the camera agent's capture takes the
//    size of the plan it froze, which is made for that size), and 30% of its width when no overlap is held or the one held does not fit; for the
//    counts of today's placement (no turn or a half turn) the size of the frame at the left, as the window always gave. A held overlap that is at
//    least the width of the frame at the left once it is turned (a quarter exchanges width and height) is not kept.
//  - Drawn without one (uncalibrated): the size of the frame at the left once it is turned, and the held overlap is kept, whatever it is.
//  - Two stored sizes that differ: C is refused for its size, and the capture is given the size of the frame at the left, a geometry that the
//    capture's validation accepts (ScalePreviewReviewGeometry), so that nothing is stopped for it.
// The geometry is judged by the validation that the capture runs it through (ScalePreviewReviewGeometry), not by a copy of its rule.
bool CaptureAccepts(unsigned width,unsigned height,unsigned overlap){
    try{
        (void)m2::ScalePreviewReviewGeometry(m2::PreviewReviewGeometry{width,height,overlap,0,1,m2::MountOrientation::normal},
            static_cast<std::uint32_t>(a0::m2::kD810SensorWidthPixels),static_cast<std::uint32_t>(a0::m2::kD810SensorHeightPixels));
        return true;
    }catch(const std::exception&){return false;}
}
void PairPassGivesThePairCaptureItsGeometry(const px::FixedPreviewSource& loaded){
    if(!loaded.loaded_v3){Check(false,"PairPassGivesThePairCaptureItsGeometry: the condition is read");return;}
    const unsigned w=640,h=424;
    const auto maps=synthetic_live_view_maps::SyntheticD810Maps(w,h);
    const auto camera_a=TexturedFrame(w,h,1),camera_b=TexturedFrame(w,h,2),camera_b_taller=TexturedFrame(w,h+3,2);
    const px::FixedPreviewSource none;   // no condition file: the uncalibrated C
    for(std::size_t i=0;i<kTwelvePlacements.size();++i){
        const auto& placement=kTwelvePlacements[i];
        const std::string label="PairPassGivesThePairCaptureItsGeometry #"+std::to_string(i);
        const auto turns=m2::SideTurnsOf(placement);
        const bool left_quarter=turns.left.Count()%2==1;
        // C drawn with the condition.
        {
            const auto source=SourceAt(loaded,placement);
            const auto arrangement=px::LiveCompositeArrangementOf(source,turns);
            px::LiveCompositeChoice selection;
            const auto pass=px::TakeLivePairPass(selection,source,arrangement,camera_a,camera_b,&maps);
            Check(pass.chosen_now && pass.mode==px::PreviewCMode::fixed_composite,label+": chosen, drawn with the condition");
            Check(pass.capture_width==w && pass.capture_height==h,label+": the capture is given the stored size");
            Check(pass.reduced.view_width==w && pass.reduced.view_height==h,label+": the stored size of the pass");
            Check(pass.reduced.a.width==(left_quarter?h:w) && pass.reduced.a.height==(left_quarter?w:h),label+": the frame at the left is turned by its count");
            if(!left_quarter)Check(pass.capture_width==pass.reduced.a.width && pass.capture_height==pass.reduced.a.height,label+": the size that the window always gave");
            // The overlap: none held is 30% of the width; one that fits is kept; one that is at least the width of the frame at the left once
            // turned is not (500 is below the stored width and not below the turned width of a quarter); one at least the stored width is not.
            Check(pass.OverlapFor(0)==w*30/100 && pass.OverlapFor(100)==100,label+": no overlap held and one that fits");
            Check(pass.OverlapFor(500)==(left_quarter?w*30/100:500u),label+": an overlap of 500 held");
            Check(pass.OverlapFor(700)==w*30/100,label+": an overlap past the stored width held");
            for(const unsigned held:{0u,100u,500u,700u})
                Check(CaptureAccepts(pass.capture_width,pass.capture_height,pass.OverlapFor(held)),label+": the capture accepts the geometry (held "+std::to_string(held)+")");
        }
        // C drawn without a condition: the frames as they are turned, and a held overlap stays.
        {
            const auto arrangement=px::LiveCompositeArrangementOf(none,turns);
            px::LiveCompositeChoice selection;
            const auto pass=px::TakeLivePairPass(selection,none,arrangement,camera_a,camera_b);
            Check(pass.chosen_now && pass.mode==px::PreviewCMode::uncalibrated,label+": chosen, uncalibrated");
            Check(pass.capture_width==pass.reduced.a.width && pass.capture_height==pass.reduced.a.height,label+": uncalibrated: the size of the turned frame at the left");
            Check(pass.capture_width==(left_quarter?h:w),label+": uncalibrated: the turned width");
            Check(pass.OverlapFor(0)==pass.capture_width*30/100,label+": uncalibrated: none held is 30% of the turned width");
            Check(pass.OverlapFor(500)==500 && pass.OverlapFor(700)==700,label+": uncalibrated: a held overlap stays");
        }
        // Two stored sizes that differ: C is refused for the size, and the capture is not stopped for it.
        {
            const auto source=SourceAt(loaded,placement);
            const auto arrangement=px::LiveCompositeArrangementOf(source,turns);
            px::LiveCompositeChoice selection;
            const auto pass=px::TakeLivePairPass(selection,source,arrangement,camera_a,camera_b_taller,&maps);
            Check(pass.reduced.view_width==0 && pass.reduced.view_height==0,label+": the stored sizes differ");
            Check(pass.mode==px::PreviewCMode::unavailable && selection.choice && selection.choice->plan.skip==m2::FixedCompositeSkip::size_differs,
                label+": C is refused for its size");
            Check(pass.capture_width==pass.reduced.a.width && pass.capture_height==pass.reduced.a.height && pass.capture_width>0,
                label+": the capture is given the size of the frame at the left");
            Check(pass.OverlapFor(0)==pass.capture_width*30/100,label+": 30% of that width");
            for(const unsigned held:{0u,100u,700u})
                Check(CaptureAccepts(pass.capture_width,pass.capture_height,pass.OverlapFor(held)),label+": the capture goes through (held "+std::to_string(held)+")");
        }
    }
}

// #0 and #4 through the forms that take counts: the pixels of the code before the move (the reference of DrawnPictures), byte for byte.
void QuarterTurnStageOnePictures(const std::vector<Setup>& setups){
    for(const auto& c:setups){
        if(!c.registered)continue;
        const auto turns=m2::SideTurnsOfMount(c.orientation);
        for(const auto& scene:kScenes){
            const std::string label=std::string("QuarterTurnStageOnePictures ")+c.label+" "+scene.name;
            const auto [a,b]=FramesOf(scene);
            const unsigned reduced_width=scene.width>640?scene.width/2:scene.width,reduced_height=scene.width>640?scene.height/2:scene.height;
            const auto given=synthetic_live_view_maps::SyntheticD810Maps(reduced_width,reduced_height);
            const auto reference=ReferenceDraw(c.source,c.orientation,a,b,&given);
            if(reference.choice.mode!=px::PreviewCMode::fixed_composite){Check(false,label+": the reference draws");continue;}
            const auto pair=px::ReduceLivePair(a,b,turns);
            Check(pair.view_width==reduced_width && pair.view_height==reduced_height && SameImage(pair.a,reference.small_a) && SameImage(pair.b,reference.small_b),
                label+": the pair");
            px::LiveCompositeChoice selection;
            CHECK(selection.Refresh(c.source,turns,pair.view_width,pair.view_height,&given));
            if(!selection.choice){Check(false,label+": chosen");continue;}
            const auto frame=px::DrawLiveComposite(*selection.choice,pair.a,pair.b);
            Check(frame.outcome==px::LiveCompositeOutcome::drawn && SameBytes(frame.pixels,reference.picture) && frame.seam_column==reference.seam_column,
                label+": the pixels of the code before the move");
        }
    }
}
}

int main(int argc,char* argv[]){
    try{
        if(argc!=3)throw std::invalid_argument("expected the repository root and the shared rig profile v2 fixture folder");
        const fs::path root=argv[1],fixtures=argv[2];
        profile_path=fixtures/"calibrated-draft.json";
        if(ReadAll(profile_path).empty())throw std::runtime_error("fixture profile is missing");
        const auto step=[](const char* name){std::cerr<<"["<<name<<"]"<<std::endl;};
        step("reduction");Reduction();
        step("the pair of the estimate");EstimatePair();
        step("utf-8");Utf8();
        step("header source");SourceOfTheHeader(root);IncludesOfTheHeader(root);
        step("conditions");
        const std::array<long long,4> region{580000,100000,598000,108000};
        const auto normal_root=MakeSettings("normal",false,region,1016);
        const auto rotated_root=MakeSettings("rotated",true,region,1016);
        const auto v2_normal_root=MakeSettingsV2("v2-normal",false),v2_rotated_root=MakeSettingsV2("v2-rotated",true);
        std::vector<Setup> setups;
        setups.push_back({"v3-normal",m2::MountOrientation::normal,LoadSource(normal_root),true});
        setups.push_back({"v3-rotated",m2::MountOrientation::rotated_180,LoadSource(rotated_root),true});
        setups.push_back({"v2-normal",m2::MountOrientation::normal,LoadSource(v2_normal_root),false});
        setups.push_back({"v2-rotated",m2::MountOrientation::rotated_180,LoadSource(v2_rotated_root),false});
        for(auto orientation:{m2::MountOrientation::normal,m2::MountOrientation::rotated_180}){
            px::FixedPreviewSource v1;v1.loaded=ConditionV1(orientation);
            setups.push_back({orientation==m2::MountOrientation::normal?"v1-normal":"v1-rotated",orientation,std::move(v1),false});
        }
        CHECK(setups[0].source.loaded_v3 && setups[1].source.loaded_v3 && setups[2].source.loaded_v2 && setups[3].source.loaded_v2);
        step("drawn pictures");DrawnPictures(setups);
        step("baked plan");BakedPlan(normal_root);
        step("choice");ChoiceKeepsItsSize(normal_root);
        step("the form with one orientation keeps the counts");OrientationFormKeepsItsCounts(normal_root,rotated_root);
        step("not drawn");NotDrawn(normal_root,rotated_root);
        step("quarter turns");
        QuarterTurnReduction();
        QuarterTurnStageOnePictures(setups);
        const auto nearer_profile_folder=MakeNearerProfileFolder();
        const auto wide_root=MakeSettings("quarter-turns",false,{540000,100000,620000,140000},1016,nearer_profile_folder/"calibrated-draft.json");
        QuarterTurnDrawing(LoadSource(wide_root));
        step("no placement refuses camera B at the left");
        NoPlacementRefusesCameraBLeft(LoadSource(wide_root));
        step("the window draws as the camera agent");
        WindowArrangementDrawsLikeTheAgent(LoadSource(wide_root));
        step("the window refuses two stored sizes that differ");
        WindowRefusesDifferingStoredSizes(LoadSource(wide_root));
        step("the pair capture's size and overlap");
        PairPassGivesThePairCaptureItsGeometry(LoadSource(wide_root));
        std::error_code ignored;
        for(const auto& folder:{normal_root,rotated_root,v2_normal_root,v2_rotated_root,wide_root,nearer_profile_folder})fs::remove_all(folder,ignored);
    }catch(const std::exception& e){++failures;std::cerr<<"unexpected exception: "<<e.what()<<'\n';}
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures?1:0;
}
