// What the screen before the shot shows about the cameras (#417 LC): the direction of camera A at calibration found from its
// calibrated projection, B's direction from the live estimate, the sentences made through TXT, and the sentence about the state of
// the live C. The projections are built from known rotations, so the expected values are known without any measured rig.
// Camera and display free.
#include "a0/phase0/experimental/live_registration_display.hpp"
#include "a0/phase0/experimental/capture_stage_text.hpp"
#include "a0/m2/experimental/rig_placement.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <utility>
#include <vector>

using namespace a0::phase0::experimental;
namespace ex=a0::m2::experimental;
namespace render=a0::m2::render;

namespace {
int checks=0,failures=0;
void Check(bool value,const char* what){++checks;if(!value){++failures;std::cerr<<"FAILED: "<<what<<'\n';}}
#define CHECK(expr) Check((expr),#expr)
bool Near(double a,double b,double tolerance){return std::abs(a-b)<=tolerance;}
bool Contains(const std::string& text,const std::string& part){return text.find(part)!=std::string::npos;}
constexpr double kNaN=std::numeric_limits<double>::quiet_NaN();
constexpr double kPi=3.14159265358979323846;

using Mat=std::array<double,9>;
Mat Mul(const Mat& a,const Mat& b){
    Mat r{};
    for(int i=0;i<3;++i)for(int j=0;j<3;++j)for(int k=0;k<3;++k)r[i*3+j]+=a[i*3+k]*b[k*3+j];
    return r;
}
Mat Rx(double deg){const double c=std::cos(deg*kPi/180),s=std::sin(deg*kPi/180);return {1,0,0,0,c,-s,0,s,c};}
Mat Ry(double deg){const double c=std::cos(deg*kPi/180),s=std::sin(deg*kPi/180);return {c,0,s,0,1,0,-s,0,c};}
Mat Rz(double deg){const double c=std::cos(deg*kPi/180),s=std::sin(deg*kPi/180);return {c,-s,0,s,c,0,0,0,1};}

constexpr double kFx=6000,kFy=6000,kCx=3680,kCy=2456;
// A pinhole camera over the table: the centre at (x0, y0) mm and `height` mm over the table (the camera's z points to the table),
// turned by R (the table's axes to the camera's: x right, y down, z forward). No lens distortion. image_turned: the image is
// turned by 180 degrees about the principal point, which is a camera mounted upside down.
render::CameraProjection Camera(const Mat& r,double x0,double y0,double height,bool image_turned){
    // camera coordinates = R (P - C), P = (x, y, 0), C = (x0, y0, -height); the homography is K [R e1, R e2, -R C]
    const std::array<double,3> t{-(r[0]*x0+r[1]*y0+r[2]*(-height)),-(r[3]*x0+r[4]*y0+r[5]*(-height)),-(r[6]*x0+r[7]*y0+r[8]*(-height))};
    Mat cam{r[0],r[1],t[0],r[3],r[4],t[1],r[6],r[7],t[2]};
    Mat k{kFx,0,kCx,0,kFy,kCy,0,0,1};
    Mat h=Mul(k,cam);
    if(image_turned)h=Mul(Mat{-1,0,2*kCx,0,-1,2*kCy,0,0,1},h);
    for(auto& v:h)v/=h[8];
    return render::CameraProjection(render::CameraIntrinsics(kFx,kFy,kCx,kCy),render::LensDistortion(0,0,0,0,0),h);
}

void Tilt(){
    // Tilt about the camera's x axis: the lens faces the +y side of the drawing (down on the screen).
    const auto down=CameraOrientationOfCalibratedA(Camera(Rx(1.2),600,120,1100,false),ex::MountOrientation::normal);
    CHECK(down && Near(down->lens_tilt_deg,1.2,1e-7) && Near(down->lens_direction.x,0,1e-7) && Near(down->lens_direction.y,1,1e-7));
    CHECK(down && Near(down->rotation_clockwise_deg,0,1e-7));
    // About y: the lens faces -x (left).
    const auto left=CameraOrientationOfCalibratedA(Camera(Ry(1.0),600,120,1100,false),ex::MountOrientation::normal);
    CHECK(left && Near(left->lens_tilt_deg,1.0,1e-7) && Near(left->lens_direction.x,-1,1e-7) && Near(left->lens_direction.y,0,1e-7));
    // Opposite signs face the opposite sides.
    const auto up=CameraOrientationOfCalibratedA(Camera(Rx(-0.7),600,120,1100,false),ex::MountOrientation::normal);
    CHECK(up && Near(up->lens_tilt_deg,0.7,1e-7) && Near(up->lens_direction.y,-1,1e-7));
    // A diagonal tilt: about 0.9 degrees to the lower right, the angles combine as the axis does.
    const auto diagonal=CameraOrientationOfCalibratedA(Camera(Mul(Ry(-0.5),Rx(0.5)),600,120,1100,false),ex::MountOrientation::normal);
    CHECK(diagonal && diagonal->lens_direction.x>0.6 && diagonal->lens_direction.y>0.6 && Near(diagonal->lens_tilt_deg,0.7,0.02));
    // The tilt does not depend on where the camera stands or how high.
    const auto elsewhere=CameraOrientationOfCalibratedA(Camera(Rx(1.2),-300,900,1500,false),ex::MountOrientation::normal);
    CHECK(elsewhere && Near(elsewhere->lens_tilt_deg,1.2,1e-7) && Near(elsewhere->lens_direction.y,1,1e-7));
    // No tilt: no direction.
    const auto level=CameraOrientationOfCalibratedA(Camera(Rx(0),600,120,1100,false),ex::MountOrientation::normal);
    CHECK(level && Near(level->lens_tilt_deg,0,1e-7) && level->lens_direction.x==0 && level->lens_direction.y==0);
}

void Turn(){
    // Turned about its own axis: positive when clockwise as seen on the screen, which is minus the angle at which the drawing
    // appears turned in the image.
    for(const double deg:{2.0,-2.0,0.4,45.0,-120.0,90.0}){
        const auto o=CameraOrientationOfCalibratedA(Camera(Rz(deg),600,120,1100,false),ex::MountOrientation::normal);
        Check(o && Near(o->rotation_clockwise_deg,-deg,1e-7) && Near(o->lens_tilt_deg,0,1e-7),"a turn about the axis, nothing else");
    }
    // The turn and a tilt together: the tilt is the same wherever the roll is, and the turn is still the roll (to a small coupling).
    const auto both=CameraOrientationOfCalibratedA(Camera(Mul(Rz(2.0),Rx(1.2)),600,120,1100,false),ex::MountOrientation::normal);
    CHECK(both && Near(both->lens_tilt_deg,1.2,1e-7) && Near(both->lens_direction.y,1,1e-7) && Near(both->rotation_clockwise_deg,-2.0,0.05));
    // A half turn is the other side of the wrap.
    const auto half=CameraOrientationOfCalibratedA(Camera(Rz(180),600,120,1100,false),ex::MountOrientation::normal);
    CHECK(half && Near(half->rotation_clockwise_deg,180,1e-7));
}

void Mounting(){
    // A rig mounted turned by 180 degrees has the image upside down in its projection. The same physical setup gives the same
    // value for either mounting, and the half turn is not reported as a turn to correct.
    for(const auto& r:{Rx(1.2),Mul(Rz(2.0),Rx(1.2)),Mul(Rz(-3.5),Ry(0.8)),Rz(0.3),Mat{1,0,0,0,1,0,0,0,1}}){
        const auto normal=CameraOrientationOfCalibratedA(Camera(r,600,120,1100,false),ex::MountOrientation::normal);
        const auto turned=CameraOrientationOfCalibratedA(Camera(r,600,120,1100,true),ex::MountOrientation::rotated_180);
        Check(normal && turned,"both mountings give a value");
        if(!normal || !turned)continue;
        Check(Near(normal->rotation_clockwise_deg,turned->rotation_clockwise_deg,1e-7) && Near(normal->lens_tilt_deg,turned->lens_tilt_deg,1e-7) &&
            Near(normal->lens_direction.x,turned->lens_direction.x,1e-7) && Near(normal->lens_direction.y,turned->lens_direction.y,1e-7),"same value for either mounting");
        // The same sentences.
        const auto a=LiveOrientationTextsOf(normal,std::nullopt),b=LiveOrientationTextsOf(turned,std::nullopt);
        Check(a.a_short==b.a_short && a.a_detail==b.a_detail,"same sentences for either mounting");
    }
    // The image turned and the mount left as normal reads as a half turn of the camera: nothing is flipped twice or hidden.
    const auto upside=CameraOrientationOfCalibratedA(Camera(Rx(1.2),600,120,1100,true),ex::MountOrientation::normal);
    CHECK(upside && Near(std::abs(upside->rotation_clockwise_deg),180,1e-7) && Near(upside->lens_tilt_deg,1.2,1e-7));
}

// Quarter turns (#463 stage 2): a body turned about its optical axis by delta quarter turns (TurnCameraAboutPrincipalPoint) and shown upright
// by a count that grew by delta is the same camera on the screen. For the sixteen pairs (k, delta), the value of A at calibration for the
// camera turned by k + delta with the count k + delta is the value for the camera turned by k with the count k, within 1e-6 degree (the turn
// compared modulo 360), except that for a tilted lens whose lean is not along an image axis two readings of which exactly one has an odd count
// differ by the coupling below. The tilt and the side the lens faces are of the drawing and do not move. The count 2 is the form that takes
// rotated-180, bit for bit.
double TurnDifferenceDegrees(double a,double b){
    double d=std::fmod(a-b,360.0);
    if(d>180.0)d-=360.0;
    if(d<=-180.0)d+=360.0;
    return std::abs(d);
}
// What the turn of a camera is: the direction of the image's x axis over the drawing (content_registration::OrientationOf). A body turned
// by one quarter turn has, as its x axis, the upright picture's y axis, and a lens that leans by `tilt` stretches the drawing by 1/cos(tilt)
// along the side it leans to, so the two image axes are not exactly a right angle apart on the drawing unless the lean lies along one of
// them (or there is no lean). The two readings of the same camera then differ, for an odd count, by up to the largest departure from a right
// angle that a stretch of r = 1/cos(tilt) gives between two perpendicular directions: asin((r^2 - 1) / (r^2 + 1)) = asin(sin^2 / (1 + cos^2)).
// That is 0.0126 degrees at 1.2 degrees of tilt and 0.107 degrees at the 3.5 degrees line. For an even count the two readings are the same
// straight line seen from either end, and they agree to rounding.
double CouplingBoundDegrees(double tilt_deg){
    const double t=tilt_deg*kPi/180.0,s=std::sin(t),c=std::cos(t);
    return std::asin(s*s/(1.0+c*c))*180.0/kPi;
}
void QuarterTurnsOfA(){
    // `aligned`: no lean, or a lean along an image axis, where the readings agree to rounding for every count.
    struct Case {Mat r;bool aligned;};
    for(const auto& [r,aligned]:std::vector<Case>{{Mul(Rz(2.0),Rx(1.2)),false},{Mul(Rz(-3.5),Ry(0.8)),false},{Rz(179.5),true},{Rx(0.9),true},
            {Mat{1,0,0,0,1,0,0,0,1},true}}){
        const auto upright=Camera(r,600,120,1100,false);
        const auto reference=CameraOrientationOfCalibratedA(upright,ex::QuarterTurns{});
        Check(reference.has_value(),"the upright camera gives a value");
        if(!reference)continue;
        const double coupled=aligned?1e-6:CouplingBoundDegrees(reference->lens_tilt_deg)+1e-6;
        for(int k=0;k<4;++k){
            const auto count=ex::QuarterTurns::Check(k);
            const auto camera=ex::TurnCameraAboutPrincipalPoint(upright,count);
            const auto at_k=CameraOrientationOfCalibratedA(camera,count);
            Check(at_k && TurnDifferenceDegrees(at_k->rotation_clockwise_deg,reference->rotation_clockwise_deg)<=(count.Odd()?coupled:1e-6) &&
                Near(at_k->lens_tilt_deg,reference->lens_tilt_deg,1e-6),"a camera turned by k with the count k is the upright camera");
            if(!at_k)continue;
            for(int delta=0;delta<4;++delta){
                const auto step=ex::QuarterTurns::Check(delta);
                // The two readings are taken at counts k and k + delta; they differ by the coupling only when exactly one of them is odd.
                const double tolerance=count.Odd()!=(count+step).Odd()?coupled:1e-6;
                const auto moved=CameraOrientationOfCalibratedA(ex::TurnCameraAboutPrincipalPoint(camera,step),count+step);
                Check(moved && TurnDifferenceDegrees(moved->rotation_clockwise_deg,at_k->rotation_clockwise_deg)<=tolerance &&
                    Near(moved->lens_tilt_deg,at_k->lens_tilt_deg,1e-6) && Near(moved->lens_direction.x,at_k->lens_direction.x,1e-6) &&
                    Near(moved->lens_direction.y,at_k->lens_direction.y,1e-6),"(k, delta): the body turned by delta with the count grown by delta");
                // The same camera with a count that did not grow reads as a turn of delta quarter turns (clockwise on the screen for delta 1).
                const auto unchanged=CameraOrientationOfCalibratedA(ex::TurnCameraAboutPrincipalPoint(camera,step),count);
                Check(unchanged && TurnDifferenceDegrees(unchanged->rotation_clockwise_deg,at_k->rotation_clockwise_deg+90.0*delta)<=tolerance,
                    "a body turned and a count left as it was is a turn of the camera");
            }
        }
        // The count 2 and rotated-180: bit for bit, from the projection and from the orientation.
        const auto turned=Camera(r,600,120,1100,true);
        const auto by_mount=CameraOrientationOfCalibratedA(turned,ex::MountOrientation::rotated_180);
        const auto by_count=CameraOrientationOfCalibratedA(turned,ex::QuarterTurns::Check(2));
        Check(by_mount && by_count && by_mount->rotation_clockwise_deg==by_count->rotation_clockwise_deg && by_mount->lens_tilt_deg==by_count->lens_tilt_deg &&
            by_mount->lens_direction.x==by_count->lens_direction.x && by_mount->lens_direction.y==by_count->lens_direction.y,"rotated-180 is the count 2");
        const auto by_normal=CameraOrientationOfCalibratedA(upright,ex::MountOrientation::normal);
        Check(by_normal && by_normal->rotation_clockwise_deg==reference->rotation_clockwise_deg && by_normal->lens_tilt_deg==reference->lens_tilt_deg,
            "normal is the count 0");
    }
}

void Unmeasurable(){
    const auto bad=render::CameraProjection(render::CameraIntrinsics(kFx,kFy,kCx,kCy),render::LensDistortion(0,0,0,0,0),Mat{0,0,0,0,0,0,0,0,0});
    CHECK(!CameraOrientationOfCalibratedA(bad,ex::MountOrientation::normal));
    // Two columns that are the same direction: the plane cannot be decomposed.
    const auto degenerate=render::CameraProjection(render::CameraIntrinsics(kFx,kFy,kCx,kCy),render::LensDistortion(0,0,0,0,0),Mat{1,1,100,1,1,100,0,0,1});
    CHECK(!CameraOrientationOfCalibratedA(degenerate,ex::MountOrientation::normal));
}

// B against A, from the estimator's own relative orientation: the sentences are TXT's, the same for either mounting.
void BAgainstA(){
    namespace cr=ex::content_registration;
    for(const bool turned:{false,true}){
        const auto mount=turned?ex::MountOrientation::rotated_180:ex::MountOrientation::normal;
        const auto a=Camera(Rx(0),300,120,1100,turned);
        const auto b=Camera(Mul(Rz(2.0),Rx(1.2)),900,120,1100,turned);
        const auto relative=cr::RelativeOrientationOf(cr::OrientationOf(a),cr::OrientationOf(b));
        const auto value=CameraOrientationOfBAgainstA(relative);
        Check(value && Near(value->rotation_clockwise_deg,-2.0,0.05) && Near(value->lens_tilt_deg,1.2,0.02) && Near(value->lens_direction.y,1,1e-3),"B against A");
        // A is level, so its value is nothing; B's sentence is the relative one.
        const auto a_value=CameraOrientationOfCalibratedA(a,mount);
        Check(a_value && Near(a_value->rotation_clockwise_deg,0,1e-7) && Near(a_value->lens_tilt_deg,0,1e-7),"A level for either mounting");
        const auto t=LiveOrientationTextsOf(a_value,value);
        Check(t.b_short=="B: 左回りに 2°、図面の下へ 1.2° 傾き" && t.a_short=="A（校正時）: 回転なし、傾きなし","sentences of B against A");
    }
    cr::RelativeOrientation bad;bad.rotation_clockwise_deg=kNaN;
    CHECK(!CameraOrientationOfBAgainstA(bad));
    CHECK(!CameraOrientationOfCalibratedA(cr::CameraOrientation{{0,0},1000,kNaN,{0,0},0},ex::MountOrientation::normal));
}

void Estimate(){
    CHECK(!CameraOrientationOfEstimate(std::nullopt));
    ex::OutputFrameDisplay display;
    display.rotation_clockwise_deg=2.5;display.lens_direction={std::sqrt(0.5),-std::sqrt(0.5)};display.lens_tilt_deg=1.2;
    const auto o=CameraOrientationOfEstimate(display);
    CHECK(o && o->rotation_clockwise_deg==2.5 && o->lens_tilt_deg==1.2 && o->lens_direction.x==display.lens_direction.x);
    auto bad=display;bad.rotation_clockwise_deg=kNaN;
    CHECK(!CameraOrientationOfEstimate(bad));
    bad=display;bad.lens_tilt_deg=std::numeric_limits<double>::infinity();
    CHECK(!CameraOrientationOfEstimate(bad));
    bad=display;bad.lens_direction.y=kNaN;
    CHECK(!CameraOrientationOfEstimate(bad));
}

void Texts(){
    const auto a=CameraOrientationOfCalibratedA(Camera(Mul(Rz(2.0),Rx(1.2)),600,120,1100,false),ex::MountOrientation::normal);
    ex::OutputFrameDisplay display;
    display.rotation_clockwise_deg=2.5;display.lens_direction={std::sqrt(0.5),-std::sqrt(0.5)};display.lens_tilt_deg=1.2;
    const auto b=CameraOrientationOfEstimate(display);
    const auto t=LiveOrientationTextsOf(a,b);
    // The sentences are TXT's, unchanged.
    CHECK(t.a_short==CameraOrientationShortText(OrientationSubject::camera_a_at_calibration,a));
    CHECK(t.b_short==CameraOrientationShortText(OrientationSubject::camera_b_against_a,b));
    CHECK(t.a_detail==CameraOrientationDetailText(OrientationSubject::camera_a_at_calibration,a));
    CHECK(t.b_detail==CameraOrientationDetailText(OrientationSubject::camera_b_against_a,b));
    CHECK(Contains(t.a_short,"A（校正時）") && Contains(t.a_short,"左回りに 2°") && Contains(t.a_short,"図面の下へ 1.2° 傾き"));
    CHECK(Contains(t.b_short,"B: ") && Contains(t.b_short,"右回りに 2.5°") && Contains(t.b_short,"図面の右上へ 1.2° 傾き"));
    CHECK(t.line==t.a_short+" ／ "+t.b_short && t.line.find('\n')==std::string::npos);
    // No estimate for B: the line says so and still shows A.
    const auto none=LiveOrientationTextsOf(a,std::nullopt);
    CHECK(Contains(none.line,"B: 向きを測れていません") && Contains(none.line,"A（校正時）") && Contains(none.b_detail,"向きを測れていません"));
    const auto neither=LiveOrientationTextsOf(std::nullopt,std::nullopt);
    CHECK(Contains(neither.line,"A（校正時）: 向きを測れていません"));
    // The same inputs give the same sentences.
    CHECK(LiveOrientationTextsOf(a,b).line==t.line);
}

void StateText(){
    LiveRegistrationView view;
    const auto fixed_waiting=LiveRegistrationStateText(view,true);
    view.fixed_reason="estimate-failed";
    const auto fixed_failed=LiveRegistrationStateText(view,true);
    view.fixed_reason="hold-expired";
    const auto fixed_expired=LiveRegistrationStateText(view,true);
    view.state=LiveRegistrationState::tracking;
    const auto tracking=LiveRegistrationStateText(view,true);
    view.beyond_envelope=true;
    const auto beyond=LiveRegistrationStateText(view,true);
    view.beyond_envelope=false;view.state=LiveRegistrationState::holding;
    const auto holding=LiveRegistrationStateText(view,true);
    const auto disabled=LiveRegistrationStateText(view,false);
    const std::array<std::string,7> all{fixed_waiting,fixed_failed,fixed_expired,tracking,beyond,holding,disabled};
    for(std::size_t i=0;i<all.size();++i){
        Check(!all[i].empty(),"a sentence for every state");
        for(std::size_t j=i+1;j<all.size();++j)Check(all[i]!=all[j],"different states read differently");
        // The picture is a guide: it never says within criteria, passed, or that the composite cannot be saved.
        Check(!Contains(all[i],"合格") && !Contains(all[i],"基準内") && !Contains(all[i],"書き出せません") && !Contains(all[i],"保存できません"),"no verdict in the sentence");
        Check(all[i].find('\n')==std::string::npos,"one line");
    }
    CHECK(Contains(tracking,"目安") && Contains(beyond,"範囲の外") && Contains(holding,"直前の推定") && Contains(disabled,"無効"));
    CHECK(Contains(fixed_expired,"固定") && Contains(fixed_failed,"固定") && Contains(fixed_waiting,"待って"));
    // The sentence does not depend on anything but the view: the disabled sentence wins over the state.
    view.state=LiveRegistrationState::tracking;
    CHECK(LiveRegistrationStateText(view,false)==disabled);
    // Which components are outside the range: named in the order position, rotation, tilt, height, then the paper's; an unknown code is left out.
    view.beyond_envelope=true;
    view.exceeded_components={"tilt","position"};
    CHECK(Contains(LiveRegistrationStateText(view,true),"範囲を超えた量: 位置・傾き）"));
    view.exceeded_components={"surface-tilt","rotation","height","surface-height","something-else"};
    CHECK(Contains(LiveRegistrationStateText(view,true),"範囲を超えた量: 回転・高さ・紙面の高さ・紙面の傾き）"));
    CHECK(LiveExceededComponentsText({})=="" && LiveExceededComponentsText({"something-else"})=="");
    CHECK(LiveExceededComponentsText({"position"})=="位置");
    for(const auto& codes:{std::vector<std::string>{},std::vector<std::string>{"position"}}){
        view.exceeded_components=codes;
        const auto text=LiveRegistrationStateText(view,true);
        Check(Contains(text,"許容の範囲の外の値で描いています") && text.find('\n')==std::string::npos && !Contains(text,"合格"),"the sentence about the range stays a guide's sentence on one line");
    }
    // Inside the range nothing is named, whatever the view still holds.
    view.beyond_envelope=false;
    CHECK(!Contains(LiveRegistrationStateText(view,true),"範囲を超えた量"));
}
}

// B moved by an estimate, against A: the same construction as the estimator's own orientation, so the zero pose gives B as calibrated.
void BFromPose(){
    namespace cr=ex::content_registration;
    const render::OutputRaster raster{render::DocumentRegionUm{450000,60000,650000,160000},254,2000,1000};
    const render::DocumentRenderParameters profile{raster,Camera(Rx(0),520,120,1100,false),Camera(Mul(Rz(1.0),Rx(0.5)),580,120,1100,false),
        a0::m2::StitchLayout::camera_a_left_camera_b_right,render::Resampling::bilinear};
    const auto calibrated=CameraOrientationOfBFromPose(profile,cr::PoseParameters{});
    const auto direct=cr::RelativeOrientationOf(cr::OrientationOf(profile.camera_a),cr::OrientationOf(profile.camera_b));
    Check(calibrated && Near(calibrated->rotation_clockwise_deg,direct.rotation_clockwise_deg,1e-6) && Near(calibrated->lens_tilt_deg,direct.tilt_deg,1e-6),"zero pose is B as calibrated");
    Check(calibrated && Near(calibrated->lens_tilt_deg,0.5,0.02) && Near(std::abs(calibrated->rotation_clockwise_deg),1.0,0.05),"the rig's own tilt and turn are seen");
    const auto moved=CameraOrientationOfBFromPose(profile,cr::PoseParameters{0,0,3.0,0,0,0});
    Check(moved && moved->rotation_clockwise_deg!=calibrated->rotation_clockwise_deg && Near(std::abs(moved->rotation_clockwise_deg-calibrated->rotation_clockwise_deg),3.0,0.2),"a turn of the pose is a turn of B");
    const auto tilted=CameraOrientationOfBFromPose(profile,cr::PoseParameters{1.5,0,0,0,0,0});
    Check(tilted && tilted->lens_tilt_deg>calibrated->lens_tilt_deg+0.5,"a tilt of the pose is a tilt of B");
    // A pose that is not finite, and a profile that cannot be decomposed, are not measured.
    Check(!CameraOrientationOfBFromPose(profile,cr::PoseParameters{kNaN,0,0,0,0,0}),"a pose that is not finite");
    auto broken=profile;broken.camera_b=render::CameraProjection(render::CameraIntrinsics(kFx,kFy,kCx,kCy),render::LensDistortion(0,0,0,0,0),Mat{1,1,100,1,1,100,0,0,1});
    Check(!CameraOrientationOfBFromPose(broken,cr::PoseParameters{}),"a profile that cannot be decomposed");
    // The row: the explanation of the two values, then TXT's line.
    const auto a=CameraOrientationOfCalibratedA(profile.camera_a,ex::MountOrientation::normal);
    const auto texts=LiveOrientationTextsOf(a,moved);
    const auto row=LiveOrientationRowText(texts);
    CHECK(Contains(row,"Aに対する今の値") && Contains(row,texts.line) && row.find('\n')==std::string::npos);
}

// B against A on a placement whose two sides are turned by different counts (#463 L3). Each stored projection reports 90 degrees more per
// quarter turn of its own body, so B's turn less A's carries 90 degrees per quarter turn of the difference (right less left); the counts
// remove it. For the sixteen pairs (left, right), the rig whose bodies are turned by those counts reads, with the counts, as the upright
// rig: the turn within the coupling of an odd count (B leans by 0.5 degrees here), the tilt and the side the lens faces to rounding. The
// same counts on both sides change nothing, bit for bit (every rig of today), and without the counts the difference is seen.
void BFromPoseOfTurnedSides(){
    namespace cr=ex::content_registration;
    const render::OutputRaster raster{render::DocumentRegionUm{450000,60000,650000,160000},254,2000,1000};
    const render::DocumentRenderParameters upright{raster,Camera(Rx(0),520,120,1100,false),Camera(Mul(Rz(1.0),Rx(0.5)),580,120,1100,false),
        a0::m2::StitchLayout::camera_a_left_camera_b_right,render::Resampling::bilinear};
    // A shift only, which turns nothing whichever way a turned body reads it.
    for(const auto& pose:{cr::PoseParameters{},cr::PoseParameters{0,0,0,1.0,-0.5,0}}){
        const auto reference=CameraOrientationOfBFromPose(upright,pose);
        Check(reference.has_value(),"the upright rig gives B");
        if(!reference)continue;
        const double coupled=CouplingBoundDegrees(reference->lens_tilt_deg)+1e-6;
        for(int left=0;left<4;++left)for(int right=0;right<4;++right){
            const ex::SideTurns turns{ex::QuarterTurns::Check(left),ex::QuarterTurns::Check(right)};
            auto turned=upright;
            turned.camera_a=ex::TurnCameraAboutPrincipalPoint(upright.camera_a,turns.left);
            turned.camera_b=ex::TurnCameraAboutPrincipalPoint(upright.camera_b,turns.right);
            const auto with_counts=CameraOrientationOfBFromPose(turned,pose,turns);
            const bool odd=turns.left.Odd()||turns.right.Odd();
            Check(with_counts && TurnDifferenceDegrees(with_counts->rotation_clockwise_deg,reference->rotation_clockwise_deg)<=(odd?coupled:1e-6) &&
                Near(with_counts->lens_tilt_deg,reference->lens_tilt_deg,1e-6) && Near(with_counts->lens_direction.x,reference->lens_direction.x,1e-6) &&
                Near(with_counts->lens_direction.y,reference->lens_direction.y,1e-6),"the bodies turned by their counts read as the upright rig");
            // The same projections without the counts: the difference of the counts is in B against A, 90 degrees per quarter turn.
            const auto without=CameraOrientationOfBFromPose(turned,pose);
            const double carried=90.0*static_cast<double>((turns.right-turns.left).Count());
            Check(without && TurnDifferenceDegrees(without->rotation_clockwise_deg,reference->rotation_clockwise_deg+carried)<=(odd?coupled:1e-6),
                "without the counts the difference of the counts is carried");
            // Equal counts: the value with the counts is the value without them, bit for bit.
            if(left==right)Check(with_counts && without && with_counts->rotation_clockwise_deg==without->rotation_clockwise_deg &&
                with_counts->lens_tilt_deg==without->lens_tilt_deg && with_counts->lens_direction.x==without->lens_direction.x &&
                with_counts->lens_direction.y==without->lens_direction.y,"equal counts change nothing");
        }
    }
    // Today's rigs, normal and turned by 180 degrees, bit for bit.
    for(const bool image_turned:{false,true}){
        auto rig=upright;
        rig.camera_a=Camera(Rx(0),520,120,1100,image_turned);
        rig.camera_b=Camera(Mul(Rz(1.0),Rx(0.5)),580,120,1100,image_turned);
        const auto mount=image_turned?ex::MountOrientation::rotated_180:ex::MountOrientation::normal;
        const auto before=CameraOrientationOfBFromPose(rig,cr::PoseParameters{0,0,3.0,0,0,0});
        const auto after=CameraOrientationOfBFromPose(rig,cr::PoseParameters{0,0,3.0,0,0,0},ex::SideTurnsOfMount(mount));
        Check(before && after && before->rotation_clockwise_deg==after->rotation_clockwise_deg && before->lens_tilt_deg==after->lens_tilt_deg &&
            before->lens_direction.x==after->lens_direction.x && before->lens_direction.y==after->lens_direction.y,"today's rigs are unchanged");
        Check(before && after && LiveOrientationTextsOf(std::nullopt,before).b_short==LiveOrientationTextsOf(std::nullopt,after).b_short,"the same sentence");
    }
    // What cannot be measured stays so with the counts.
    Check(!CameraOrientationOfBFromPose(upright,cr::PoseParameters{kNaN,0,0,0,0,0},ex::SideTurns{ex::QuarterTurns{},ex::QuarterTurns::Check(1)}),
        "a pose that is not finite");
}

// The two sentences that belong to the connection of the estimator and to a table that could not be made.
void ConnectionTexts(){
    LiveRegistrationView view;
    view.fixed_reason="estimate-failed";
    const auto failed=LiveRegistrationStateText(view,true);
    view.last_failure={std::string(kLiveEstimatorUnavailableReason)};
    const auto unavailable=LiveRegistrationStateText(view,true);
    CHECK(unavailable!=failed && Contains(unavailable,"未接続") && Contains(unavailable,"固定の位置") && unavailable.find('\n')==std::string::npos);
    // Another failure keeps the ordinary sentence; the reason of the connection only counts while no estimate is in force.
    view.last_failure={"too-few-points"};
    CHECK(LiveRegistrationStateText(view,true)==failed);
    view.last_failure={std::string(kLiveEstimatorUnavailableReason)};
    view.fixed_reason="hold-expired";
    CHECK(!Contains(LiveRegistrationStateText(view,true),"未接続"));
    // A table that could not be made for the estimate in force: said, whatever the state, unless C is fixed anyway.
    view.state=LiveRegistrationState::tracking;
    const auto tracking=LiveRegistrationStateText(view,true);
    const auto not_drawn=LiveRegistrationStateText(view,true,true);
    CHECK(not_drawn!=tracking && Contains(not_drawn,"描けませんでした") && Contains(not_drawn,"直前") && not_drawn.find('\n')==std::string::npos);
    CHECK(!Contains(not_drawn,"合格") && !Contains(not_drawn,"基準内") && !Contains(not_drawn,"書き出せません") && !Contains(not_drawn,"保存できません"));
    view.state=LiveRegistrationState::holding;
    CHECK(Contains(LiveRegistrationStateText(view,true,true),"描けませんでした"));
    view.state=LiveRegistrationState::fixed;
    CHECK(!Contains(LiveRegistrationStateText(view,true,true),"描けませんでした"));
    CHECK(Contains(LiveRegistrationStateText(view,false,true),"無効"));
    // A session whose registration could not be set up.
    const auto start_failed=LiveRegistrationStartFailedText();
    CHECK(Contains(start_failed,"始められませんでした") && Contains(start_failed,"固定の位置") && start_failed!=unavailable && start_failed.find('\n')==std::string::npos);
}

// The state row of the live C under the position that is confirmed once (#437 stage 1): the words of the states, which never call the picture
// within a criterion, say where the position came from, and are one line.
void PlacementTexts(){
    LivePlacementView view;
    view.live_enabled=true;
    const auto one_line=[](const std::string& text){return !text.empty() && text.find('\n')==std::string::npos;};
    const auto no_verdict=[](const std::string& text){
        return !Contains(text,"基準内") && !Contains(text,"合格") && !Contains(text,"書き出せません") && !Contains(text,"保存できません");
    };
    // Waiting for an estimate, and running one: the same words ("composing automatically").
    view.activity=LivePlacementActivity::requested;view.ask=LiveEstimateAsk::start;
    CHECK(LivePlacementStateText(view)=="自動合成中です…");
    view.activity=LivePlacementActivity::estimating;
    CHECK(LivePlacementStateText(view)=="自動合成中です…" && LivePlacementStateText(view,true)=="自動合成中です…");
    view.activity=LivePlacementActivity::idle;view.ask.reset();
    // The condition's position, nothing asked yet (a session that began with an estimate that was refused or not wanted).
    auto text=LivePlacementStateText(view);
    CHECK(Contains(text,"条件の位置") && Contains(text,"［自動調整］") && !Contains(text,"自動位置合わせ") && one_line(text) && no_verdict(text));
    // A condition that has no live estimate.
    view.live_enabled=false;
    text=LivePlacementStateText(view);
    CHECK(Contains(text,"無効") && Contains(text,"固定の写像") && one_line(text));
    view.live_enabled=true;
    // Placed: where from, and the components that are outside the range, named.
    view.source=LivePlacementSource::auto_start;view.outcome=LivePlacementOutcomeKind::placed;view.outcome_ask=LiveEstimateAsk::start;
    text=LivePlacementStateText(view);
    CHECK(Contains(text,"位置を確定しました（自動・開始時）") && !Contains(text,"範囲") && one_line(text) && no_verdict(text));
    view.outcome_ask=LiveEstimateAsk::condition_changed;
    CHECK(Contains(LivePlacementStateText(view),"（自動・開始時）"));
    view.source=LivePlacementSource::auto_button;view.outcome_ask=LiveEstimateAsk::button;
    CHECK(Contains(LivePlacementStateText(view),"位置を確定しました（自動・ボタン）"));
    view.beyond_envelope=true;view.exceeded_components={"rotation","position"};
    text=LivePlacementStateText(view);
    CHECK(Contains(text,"許容の範囲の外の値で描いています") && Contains(text,"範囲を超えた量: 位置・回転）") && one_line(text) && no_verdict(text));
    view.beyond_envelope=false;view.exceeded_components.clear();
    // An estimate that decided nothing: the reason in plain words, what is kept, where it came from, and what to do.
    view.outcome=LivePlacementOutcomeKind::not_decided;view.last_failure={"too-dark"};
    text=LivePlacementStateText(view);
    CHECK(Contains(text,"映像からは位置を合わせ直せませんでした（理由: 暗すぎます）") && Contains(text,"いまの位置のまま撮影できます（出どころ: ボタンの自動）") && Contains(text,"図面の模様が写る所で［自動調整］を押すと、もう一度合わせます。") && !Contains(text,"自動位置合わせ") &&
        one_line(text) && no_verdict(text));
    view.source=LivePlacementSource::fixed_condition;
    CHECK(Contains(LivePlacementStateText(view),"出どころ: 条件の位置"));
    // The reasons, one sentence each; an unknown code is "not reliable", never a sentence of another reason.
    const std::vector<std::pair<const char*,const char*>> reasons{{"too-dark","暗すぎます"},{"no-overlap","重なりが足りません"},{"coarse-no-unique-blocks","模様が足りません"},
        {"unique-blocks","模様が足りません"},{"too-few-points","模様が足りません"},{"repeating-only","繰り返して"},{"coarse-ambiguous","映像からは、位置を一つに決めきれませんでした"},
        {"coarse-inconsistent","大まかな位置が一致しませんでした"},{"out-of-envelope","許容の範囲の外の値でした"},{kLiveEstimatorUnavailableReason.data(),"未接続"},
        {"bake-failed","Cを描けませんでした"},{"estimate-refused","途中で失敗しました"},{"estimator-exception","途中で失敗しました"},{"prediction-uncertain","確かではありません"},
        {"something-new","確かではありません"}};
    for(const auto& r:reasons)CHECK(Contains(LiveEstimateReasonText({r.first}),r.second));
    CHECK(Contains(LiveEstimateReasonText({}),"確かではありません"));
    // A tie between hypotheses is not a repeating pattern: the two reasons read differently, and the tie does not point at the paper.
    const std::string tie_text=LiveEstimateReasonText({"coarse-ambiguous"});
    CHECK(tie_text!=LiveEstimateReasonText({"repeating-only"}));
    CHECK(!Contains(tie_text,"模様") && !Contains(tie_text,"繰り返") && !Contains(tie_text,"紙"));
    CHECK(LiveEstimateReasonText({"too-dark","no-overlap"})==LiveEstimateReasonText({"too-dark"}));   // the first code
    // #456 Q21: patterns that were there and disagreed ("模様が食い違いました") are told apart from too few patterns ("模様が足りません") by the code that the
    // estimate's caller added after counting; a list without the code (an older one, or one the caller did not count) keeps the sentence it had.
    // Only unique-blocks takes the code: too-few-points says "模様が足りません" with the code beside it as well as without.
    {
        const std::string disagree=ex::content_registration::kPatternsDisagreeReason;
        CHECK(LiveEstimateReasonText({"unique-blocks",disagree})=="模様が食い違いました");
        CHECK(LiveEstimateReasonText({"unique-blocks"})=="模様が足りません");
        CHECK(LiveEstimateReasonText({"too-few-points",disagree})=="模様が足りません");
        CHECK(LiveEstimateReasonText({"too-few-points"})=="模様が足りません");
        // The code means nothing beside another first reason, and the coarse stage's "no unique block" is never a disagreement.
        for(const char* reason:{"too-few-points","coarse-no-unique-blocks","repeating-only","too-dark","no-overlap","coarse-ambiguous","something-new"})
            CHECK(LiveEstimateReasonText({reason,disagree})==LiveEstimateReasonText({reason}));
        CHECK(LiveEstimateReasonText({disagree})==LiveEstimateReasonText({"something-new"}));
        CHECK(LiveEstimateReasonText({"unique-blocks",disagree})!=LiveEstimateReasonText({"coarse-no-unique-blocks",disagree}));
        // One line and no internal code on the screen.
        CHECK(!Contains(LiveEstimateReasonText({"unique-blocks",disagree}),"patterns") && LiveEstimateReasonText({"unique-blocks",disagree}).find('\n')==std::string::npos);
    }
    // A position that could not be drawn.
    view.outcome=LivePlacementOutcomeKind::placed;view.source=LivePlacementSource::after_capture;
    text=LivePlacementStateText(view,true);
    CHECK(Contains(text,"撮影JPEGの位置ではCを描けませんでした") && Contains(text,"直前") && one_line(text) && no_verdict(text));
    view.source=LivePlacementSource::auto_button;
    CHECK(Contains(LivePlacementStateText(view,true),"推定した位置ではCを描けませんでした"));
    // After a shot (#437): the JPEG was made with P, or the cheap check refused P and the JPEG has the condition's own position; either way the live C
    // keeps P. The record's difference at the seam to the estimate on the originals is said, with the number written as the record's own sentence writes it.
    view.outcome=LivePlacementOutcomeKind::none;view.source=LivePlacementSource::auto_button;
    LivePlacementCaptureNote note;
    note.level="confirmed";note.made_with_placement=true;note.before_source=LivePlacementSource::auto_button;note.difference_px=2.46;
    view.capture=note;
    text=LivePlacementStateText(view);
    CHECK(Contains(text,"ライブで決めていた位置で JPEG を作りました（撮った写真から測った位置とは、継ぎ目で最大 2.46 px 違います）。ライブの位置は変えていません") &&
        !Contains(text,"撮影の後の自動調整") && !Contains(text,"移しました") && !Contains(text,"局所の補正") && one_line(text) && no_verdict(text));
    view.capture->difference_px=2.0;
    CHECK(Contains(LivePlacementStateText(view),"（撮った写真から測った位置とは、継ぎ目で最大 2 px 違います）"));
    // Not measured (the estimate was not usable): said so, and never "nan".
    for(const std::optional<double> none:{std::optional<double>{},std::optional<double>{kNaN}}){
        view.capture->difference_px=none;
        text=LivePlacementStateText(view);
        CHECK(Contains(text,"ライブで決めていた位置で JPEG を作りました（自動では測れませんでした）。ライブの位置は変えていません") && !Contains(text,"nan") && one_line(text));
    }
    // The condition's own position (the live view had nothing decided): the JPEG was made with it.
    view.source=LivePlacementSource::fixed_condition;view.capture->before_source=LivePlacementSource::fixed_condition;view.capture->level="G4";view.capture->difference_px=1.5;
    text=LivePlacementStateText(view);
    CHECK(Contains(text,"ライブで見ていた条件の位置で JPEG を作りました（撮った写真から測った位置とは、継ぎ目で最大 1.5 px 違います）。ライブの位置は変えていません") && one_line(text) && no_verdict(text));
    // G4 because the cheap check refused P: the JPEG has the condition's own position, and the live C keeps P.
    view.source=LivePlacementSource::auto_button;view.capture->before_source=LivePlacementSource::auto_button;view.capture->made_with_placement=false;
    text=LivePlacementStateText(view);
    CHECK(Contains(text,"ライブで決めていた位置では継ぎ目が重なりの外に出るか合成の端に、どちらのカメラにも写っていない所が出るため、JPEG は条件の位置で作りました。ライブは決めた位置のままです（ライブの位置は、撮った写真から測った位置と継ぎ目で最大 1.5 px 違います）") &&
        !Contains(text,"移しました") && one_line(text) && no_verdict(text));
    view.capture->difference_px=std::nullopt;
    text=LivePlacementStateText(view);
    CHECK(Contains(text,"ライブは決めた位置のままです") && !Contains(text,"（自動") && one_line(text));
    // Layer 2 in a note (a JPEG made with P has none): its largest shift when the record gave one; without a number the sentence still says that C does not
    // draw it; a layer 2 that moves nothing is not dropped.
    view.capture->layer_two_dropped=true;view.capture->layer_two_max_px=0.43;
    CHECK(Contains(LivePlacementStateText(view),"。JPEGの局所の補正（最大 0.4 px）はライブのCには出ません"));
    view.capture->layer_two_max_px=12.34;
    CHECK(Contains(LivePlacementStateText(view),"JPEGの局所の補正（最大 12.3 px）はライブのCには出ません"));
    view.capture->layer_two_max_px=kNaN;
    text=LivePlacementStateText(view);
    CHECK(Contains(text,"。局所の補正はライブのCには出ません") && !Contains(text,"局所の補正（") && !Contains(text,"nan"));
    view.capture->layer_two_max_px=std::nullopt;
    text=LivePlacementStateText(view);
    CHECK(Contains(text,"。局所の補正はライブのCには出ません") && !Contains(text,"局所の補正（"));
    view.capture->layer_two_max_px=0.43;
    view.capture->layer_two_dropped=false;
    CHECK(!Contains(LivePlacementStateText(view),"局所の補正"));
    // The button is named only where it works: a condition without registration.live refuses it.
    view.live_enabled=false;
    text=LivePlacementStateText(view);
    CHECK(!Contains(text,"［自動調整］") && Contains(text,"ライブは決めた位置のままです") && one_line(text));
    view.capture->layer_two_dropped=true;
    text=LivePlacementStateText(view);
    CHECK(!Contains(text,"［自動調整］") && Contains(text,"JPEGの局所の補正（最大 0.4 px）はライブのCには出ません") && text.size()>=std::string("出ません").size() && text.substr(text.size()-std::string("出ません").size())=="出ません");
    view.live_enabled=true;view.capture->layer_two_dropped=false;
    // A position that an older session's shot made, carried with no note, is still said.
    view.source=LivePlacementSource::after_capture;
    view.capture.reset();
    CHECK(Contains(LivePlacementStateText(view),"撮影の後の位置で描いています"));
    // The source words.
    CHECK(LivePlacementSourceText(LivePlacementSource::fixed_condition)=="条件の位置" && LivePlacementSourceText(LivePlacementSource::auto_start)=="開始時の自動" &&
        LivePlacementSourceText(LivePlacementSource::auto_button)=="ボタンの自動" && LivePlacementSourceText(LivePlacementSource::after_capture)=="撮影の後の位置");
    // The same view gives the same sentence.
    CHECK(LivePlacementStateText(view)==LivePlacementStateText(view));
}

// The sentences of the hand steps (#437 stage 2): the buttons' counts and what the sentences say of them, every refusal, the busy and dropped
// sentences, the state row of a hand-set position before and after a shot, and the way back. The directions are held to what is drawn by the
// window smoke; here the table is held to its own words.
void HandTexts(){
    using ex::HandCounts;
    // The six buttons, three sizes: the counts, and the direction that the sentence names for the same counts.
    const std::vector<std::pair<LiveHandButton,const char*>> buttons{{LiveHandButton::right,"左右 右へ"},{LiveHandButton::left,"左右 左へ"},{LiveHandButton::down,"上下 下へ"},
        {LiveHandButton::up,"上下 上へ"},{LiveHandButton::turn_clockwise,"回り 時計回りに"},{LiveHandButton::turn_counter_clockwise,"回り 反時計回りに"}};
    for(const auto& button:buttons){
        for(const auto size:{LiveHandStepSize::coarse,LiveHandStepSize::fine,LiveHandStepSize::pixel}){
            const auto counts=LiveHandCountsOf(button.first,size);
            const bool turn=button.first==LiveHandButton::turn_clockwise || button.first==LiveHandButton::turn_counter_clockwise;
            const int amount=std::abs(turn?counts.rotation:counts.seam_dx+counts.seam_dy);
            // 12 px = 12, 4 px = 4, 1 px = 1, 0.2 degrees = 4, 0.05 degrees = 1 (the smallest step turns as the fine one)
            CHECK(amount==(size==LiveHandStepSize::coarse?(turn?4:12):size==LiveHandStepSize::fine?(turn?1:4):1));
            CHECK((counts.seam_dx!=0)+(counts.seam_dy!=0)+(counts.rotation!=0)==1);   // one axis at a time
            CHECK(Contains(LiveHandMovesText(counts),button.second));
        }
        // The choice between two sizes gives the counts of the fine step and of the coarse one.
        CHECK(LiveHandCountsOf(button.first,true)==LiveHandCountsOf(button.first,LiveHandStepSize::fine) &&
            LiveHandCountsOf(button.first,false)==LiveHandCountsOf(button.first,LiveHandStepSize::coarse));
        // A size that is none of the three enters nothing (never the counts of another size).
        CHECK(LiveHandCountsOf(button.first,static_cast<LiveHandStepSize>(99)).IsZero());
    }
    // The names and the words of the sizes, and what the switch picks next: coarse, fine, smallest and coarse again.
    CHECK(std::string(LiveHandStepSizeCode(LiveHandStepSize::coarse))=="coarse" && std::string(LiveHandStepSizeCode(LiveHandStepSize::fine))=="fine" &&
        std::string(LiveHandStepSizeCode(LiveHandStepSize::pixel))=="pixel" && std::string(LiveHandStepSizeCode(static_cast<LiveHandStepSize>(99)))=="unknown");
    CHECK(LiveHandStepSizeWord(LiveHandStepSize::coarse)=="粗い" && LiveHandStepSizeWord(LiveHandStepSize::fine)=="細かい" && LiveHandStepSizeWord(LiveHandStepSize::pixel)=="最小");
    CHECK(NextLiveHandStepSize(LiveHandStepSize::coarse)==LiveHandStepSize::fine && NextLiveHandStepSize(LiveHandStepSize::fine)==LiveHandStepSize::pixel &&
        NextLiveHandStepSize(LiveHandStepSize::pixel)==LiveHandStepSize::coarse);
    // Opposite buttons cancel exactly in counts (the sum comes back to exactly 0 whatever the order).
    for(const auto& pair:std::vector<std::pair<LiveHandButton,LiveHandButton>>{{LiveHandButton::right,LiveHandButton::left},{LiveHandButton::down,LiveHandButton::up},
        {LiveHandButton::turn_clockwise,LiveHandButton::turn_counter_clockwise}})
        for(const auto size:{LiveHandStepSize::coarse,LiveHandStepSize::fine,LiveHandStepSize::pixel})
            CHECK(ex::AddHandCounts(LiveHandCountsOf(pair.first,size),LiveHandCountsOf(pair.second,size)).IsZero());
    // The screen's own signs: right, down and clockwise are positive; the constants of the table are what the window smoke checks against a drawing.
    {
        const auto right=LiveHandScreenMoveOf(LiveHandCountsOf(LiveHandButton::right,false)),down=LiveHandScreenMoveOf(LiveHandCountsOf(LiveHandButton::down,true));
        const auto turn=LiveHandScreenMoveOf(LiveHandCountsOf(LiveHandButton::turn_clockwise,false));
        CHECK(right.right_px==12 && right.down_px==0 && right.clockwise_deg==0);
        CHECK(down.down_px==4 && down.right_px==0);
        CHECK(Near(turn.clockwise_deg,0.2,1e-15) && turn.right_px==0);
        CHECK(kLiveHandSeamDxScreenSign*kLiveHandSeamDxScreenSign==1 && kLiveHandSeamDyScreenSign*kLiveHandSeamDyScreenSign==1 && kLiveHandRotationScreenSign*kLiveHandRotationScreenSign==1);
        // The values themselves, written here without the constants: the three signs, and the counts that one press to the right, downward
        // and clockwise enters. A sign or a count that changes turns this red; which way the picture moves is held by the window smoke.
        CHECK(kLiveHandSeamDxScreenSign==-1 && kLiveHandSeamDyScreenSign==-1 && kLiveHandRotationScreenSign==-1);
        const auto right_coarse=LiveHandCountsOf(LiveHandButton::right,false),right_fine=LiveHandCountsOf(LiveHandButton::right,true);
        const auto down_coarse=LiveHandCountsOf(LiveHandButton::down,false),down_fine=LiveHandCountsOf(LiveHandButton::down,true);
        const auto turn_coarse=LiveHandCountsOf(LiveHandButton::turn_clockwise,false),turn_fine=LiveHandCountsOf(LiveHandButton::turn_clockwise,true);
        CHECK(right_coarse.seam_dx==-12 && right_coarse.seam_dy==0 && right_coarse.rotation==0 && right_fine.seam_dx==-4 && right_fine.seam_dy==0 && right_fine.rotation==0);
        CHECK(down_coarse.seam_dx==0 && down_coarse.seam_dy==-12 && down_coarse.rotation==0 && down_fine.seam_dx==0 && down_fine.seam_dy==-4 && down_fine.rotation==0);
        CHECK(turn_coarse.seam_dx==0 && turn_coarse.seam_dy==0 && turn_coarse.rotation==-4 && turn_fine.seam_dx==0 && turn_fine.seam_dy==0 && turn_fine.rotation==-1);
        CHECK(LiveHandCountsOf(LiveHandButton::right,LiveHandStepSize::pixel)==(HandCounts{-1,0,0}) && LiveHandCountsOf(LiveHandButton::down,LiveHandStepSize::pixel)==(HandCounts{0,-1,0}) &&
            LiveHandCountsOf(LiveHandButton::turn_clockwise,LiveHandStepSize::pixel)==(HandCounts{0,0,-1}));
    }
    // The sum as a sentence: zero is 0, the three parts are always there, and a degree has two decimals.
    CHECK(LiveHandMovesText({})=="左右 0 px・上下 0 px・回り 0°");
    CHECK(LiveHandMovesText(ex::AddHandCounts(LiveHandCountsOf(LiveHandButton::right,false),LiveHandCountsOf(LiveHandButton::turn_clockwise,true)))=="左右 右へ 12 px・上下 0 px・回り 時計回りに 0.05°");
    CHECK(LiveHandMovesText(ex::AddHandCounts(LiveHandCountsOf(LiveHandButton::up,true),LiveHandCountsOf(LiveHandButton::turn_counter_clockwise,false)))=="左右 0 px・上下 上へ 4 px・回り 反時計回りに 0.20°");
    CHECK(LiveHandMovesText(LiveHandCountsOf(LiveHandButton::right,LiveHandStepSize::pixel))=="左右 右へ 1 px・上下 0 px・回り 0°");
    CHECK(LiveHandMovesText(ex::AddHandCounts(LiveHandCountsOf(LiveHandButton::up,LiveHandStepSize::pixel),LiveHandCountsOf(LiveHandButton::turn_counter_clockwise,LiveHandStepSize::pixel)))==
        "左右 0 px・上下 上へ 1 px・回り 反時計回りに 0.05°");
    // 12, 4 and 1 px to the right are 17 px, and 1 px back is 16 px.
    {
        auto sum=ex::AddHandCounts(LiveHandCountsOf(LiveHandButton::right,LiveHandStepSize::coarse),LiveHandCountsOf(LiveHandButton::right,LiveHandStepSize::fine));
        sum=ex::AddHandCounts(sum,LiveHandCountsOf(LiveHandButton::right,LiveHandStepSize::pixel));
        CHECK(LiveHandMovesText(sum)=="左右 右へ 17 px・上下 0 px・回り 0°");
        CHECK(LiveHandMovesText(ex::AddHandCounts(sum,LiveHandCountsOf(LiveHandButton::left,LiveHandStepSize::pixel)))=="左右 右へ 16 px・上下 0 px・回り 0°");
    }
    // The scale: one live pixel is so many pixels of the JPEG, and a value that cannot be one says nothing.
    CHECK(Contains(LiveHandScaleText(11.5),"ライブの 1 画素は撮影の約 11.5 画素") && Contains(LiveHandScaleText(11.5),"拡大確認・再Merge"));
    CHECK(LiveHandScaleText(0).empty() && LiveHandScaleText(kNaN).empty() && LiveHandScaleText(-3).empty());
    // The first sentence alone (the operator app has no "拡大確認・再Merge"), and the development preview's text is that sentence and the rest.
    CHECK(LiveHandScaleFirstText(11.5)=="ライブの 1 画素は撮影の約 11.5 画素に当たります。" && !Contains(LiveHandScaleFirstText(11.5),"拡大確認"));
    CHECK(LiveHandScaleText(11.5)==LiveHandScaleFirstText(11.5)+"細かく合わせる時は、撮影してから「拡大確認・再Merge」で見てください");
    CHECK(LiveHandScaleFirstText(0).empty() && LiveHandScaleFirstText(kNaN).empty() && LiveHandScaleFirstText(-3).empty());
    // The live pixel in the JPEG's pixels: the grid's pitch over the raster's (25.4 / dpi); no value from a pitch or a density that is not positive.
    CHECK(std::abs(LivePixelInOutputPxOf(0.508,1000)-20.0)<1e-9 && LivePixelInOutputPxOf(0,1000)==0 && LivePixelInOutputPxOf(0.5,0)==0 && LivePixelInOutputPxOf(kNaN,1000)==0 && LivePixelInOutputPxOf(0.5,-1)==0);

    // Every refusal has its own words and says what to do; none is empty, none is another's, and the ones that change nothing say so.
    const std::vector<LiveHandOutcome> outcomes{LiveHandOutcome::refused_not_configured,LiveHandOutcome::refused_capturing,LiveHandOutcome::refused_stopped,LiveHandOutcome::refused_not_drawn,
        LiveHandOutcome::refused_zero,LiveHandOutcome::refused_range,LiveHandOutcome::refused_envelope,LiveHandOutcome::refused_cover,LiveHandOutcome::refused_unsolvable,
        LiveHandOutcome::refused_error,LiveHandOutcome::refused_stale};
    std::vector<std::string> seen;
    LiveHandResult result;
    CHECK(LiveHandRefusalText(result).empty() || result.outcome!=LiveHandOutcome::accepted);   // the default result is not an accepted one
    result.outcome=LiveHandOutcome::accepted;
    CHECK(LiveHandRefusalText(result).empty());
    for(const auto outcome:outcomes){
        result.outcome=outcome;
        const auto text=LiveHandRefusalText(result);
        CHECK(!text.empty() && text.find('\n')==std::string::npos && std::find(seen.begin(),seen.end(),text)==seen.end());
        seen.push_back(text);
        CHECK(!Contains(text,"基準内") && !Contains(text,"合格"));
    }
    CHECK(seen.size()==11);
    result.outcome=LiveHandOutcome::refused_envelope;result.exceeded={"position"};
    auto text=LiveHandRefusalText(result);
    CHECK(Contains(text,"範囲の端です。これ以上は動かせません") && Contains(text,"超える項目: 位置") && Contains(text,"校正の取り直し") && Contains(text,"位置は変えていません"));
    text=LiveHandRefusalText(result,true);
    CHECK(Contains(text,"今の位置は範囲の外") && Contains(text,"［自動調整］か校正の取り直し") && !Contains(text,"範囲の端です"));
    result.outcome=LiveHandOutcome::refused_cover;result.seam_covered=false;result.output_covered=true;
    CHECK(Contains(LiveHandRefusalText(result),"継ぎ目が重なりの外に出るため") && Contains(LiveHandRefusalText(result),"位置は変えていません"));
    result.seam_covered=true;result.output_covered=false;
    CHECK(Contains(LiveHandRefusalText(result),"合成の端に、どちらのカメラにも写っていない所が出るため") && !Contains(LiveHandRefusalText(result),"継ぎ目"));
    result.outcome=LiveHandOutcome::refused_not_drawn;
    CHECK(Contains(LiveHandRefusalText(result),"描き終わるまで少し待ってから押してください") && !Contains(LiveHandRefusalText(result),"ライブを止めて再開"));
    CHECK(Contains(LiveHandRefusalText(result,false,true),"［自動調整］を押すか、ライブを止めて再開してください"));
    // A host without the button "自動調整" (the operator app) is not told to press it; only the part that names it changes.
    CHECK(LiveHandRefusalText(result,false,true,false)=="ライブの合成がまだ確定した位置で描けていないので、位置を動かせません。ライブを止めて再開してください");
    CHECK(LiveHandRefusalText(result,false,false,false)==LiveHandRefusalText(result,false,false,true) && LiveHandRefusalText(result,true,false,false)==LiveHandRefusalText(result));
    result.outcome=LiveHandOutcome::refused_envelope;result.exceeded={"position"};
    CHECK(LiveHandRefusalText(result,true,false,false)=="今の位置は範囲の外で、この押し方では範囲の内に入りません。範囲の外の位置を直すのは校正の取り直しです。位置は変えていません");
    CHECK(LiveHandRefusalText(result,false,false,false)==LiveHandRefusalText(result));
    CHECK(!Contains(LiveHandRefusalText(result,true,true,false),"自動調整") && Contains(LiveHandRefusalText(result,true,true,true),"［自動調整］か校正の取り直し"));
    result.outcome=LiveHandOutcome::refused_stopped;
    CHECK(Contains(LiveHandRefusalText(result),"ライブを止めている間は位置を動かせません") && Contains(LiveHandRefusalText(result),"「ライブ再開」"));
    result.outcome=LiveHandOutcome::refused_capturing;
    CHECK(Contains(LiveHandRefusalText(result),"撮影中は位置を動かせません"));

    // The check of a press that takes a moment, the presses that came meanwhile, and what happens to them.
    CHECK(LiveHandBusyText(0)=="押したことを受け付けました。位置を確かめています…");
    CHECK(Contains(LiveHandBusyText(3),"押したことを受け付けました。位置を確かめています…") && Contains(LiveHandBusyText(3),"3 回分は、確かめが終わってからまとめて入れます"));
    CHECK(LiveHandQueueDroppedText(0).empty() && LiveHandQueueDroppedText(2)=="続けて押した 2 回分も反映していません");
    CHECK(Contains(LiveHandDroppedByCaptureText(),"撮影を頼んだので") && Contains(LiveHandDroppedByCaptureText(),"位置は撮影の前のまま"));
    // The refusal and the presses that waited behind it are two sentences, ended with the full stop between them.
    CHECK(LiveHandRefusalWithQueueText("この位置では継ぎ目が重なりの外に出るため、動かせません。位置は変えていません",2)==
        "この位置では継ぎ目が重なりの外に出るため、動かせません。位置は変えていません。続けて押した 2 回分も反映していません");
    CHECK(LiveHandRefusalWithQueueText("位置を画面に描いている途中です",0)=="位置を画面に描いている途中です");
    // A press that is not checked at once is not lost silently: the sentences say how many presses went and where the position stays.
    CHECK(LiveHandQueueLostText(4)=="押した 4 回分は反映していません。この分では位置を変えていません");
    CHECK(LiveHandQueueLostText(2,true)=="押した 2 回分は反映していません。この分では位置を変えていません。「ライブ再開」を押してから、もう一度押してください");
    CHECK(LiveHandQueueLostText(2)!=LiveHandQueueLostText(2,true) && LiveHandQueueLostText(2)!=LiveHandDroppedByCaptureText());
    // The presses that were waiting for the screen, while no check runs, and the presses that a pair capture did not take in.
    CHECK(LiveHandWaitingText(3)=="押したことを受け付けました。前の位置を描き終えてから、まとめて入れます（3 回分）" && !Contains(LiveHandWaitingText(3),"確かめています"));
    CHECK(LiveCaptureUnenteredAskText(3)=="（撮影の直前に押した手の押下 3 回分は、入れずに撮ります）");
    CHECK(LiveCaptureUnenteredResultText(3)=="撮影の直前に押した手の押下 3 回分は入っていません。JPEG とライブは、撮影の前の位置のままです");
    // one camera's capture does not hold the position: the first sentence only
    CHECK(LiveCaptureUnenteredResultText(3,false)=="撮影の直前に押した手の押下 3 回分は入っていません");
    // The button of the estimate while a check runs or presses wait: not accepted, and what to do.
    CHECK(LiveEstimateRefusedByHandText()=="手で動かしている途中です。動き終わってから押してください");

    // How a press is taken (RouteLiveHandPress): it waits while a check runs, and while the position that a check of the window was given is not on the
    // screen yet. A picture that is not drawn with P for any other reason is not waited for.
    {
        LiveHandPressContext idle;idle.drawn=true;idle.live_running=true;
        const auto with=[&](auto change){auto context=idle;change(context);return RouteLiveHandPress(context);};
        CHECK(RouteLiveHandPress(idle)==LiveHandPressRoute::start);   // nothing runs and the screen is drawn with P
        CHECK(with([](LiveHandPressContext& c){c.busy=true;})==LiveHandPressRoute::queue);                        // a check runs, or a run waits
        CHECK(with([](LiveHandPressContext& c){c.hand_wanted=true;})==LiveHandPressRoute::queue);                 // an earlier press waits to be drawn
        CHECK(with([](LiveHandPressContext& c){c.drawn=false;c.hand_undrawn=true;})==LiveHandPressRoute::queue);  // P is the position of a press and the picture is not drawn with it
        CHECK(with([](LiveHandPressContext& c){c.hand_wanted=true;c.drawn=false;c.hand_undrawn=true;})==LiveHandPressRoute::queue);
        // A picture that is not drawn with P and no press of the window is the reason (an estimate's position, a shot's, a session that began, a table laid
        // again): the machine refuses the press with "drawing now", and it is never added on top of a position that it did not see
        CHECK(with([](LiveHandPressContext& c){c.drawn=false;})==LiveHandPressRoute::start);
        CHECK(with([](LiveHandPressContext& c){c.drawn=true;c.hand_undrawn=true;})==LiveHandPressRoute::start);   // the mark of a position that is drawn now: nothing to wait for
        // Nothing to wait for: the machine refuses these with its own sentence
        CHECK(with([](LiveHandPressContext& c){c.drawn=false;c.hand_undrawn=true;c.bake_failed=true;})==LiveHandPressRoute::start);   // a wait would not end
        CHECK(with([](LiveHandPressContext& c){c.drawn=false;c.hand_undrawn=true;c.live_running=false;})==LiveHandPressRoute::start);
        CHECK(with([](LiveHandPressContext& c){c.drawn=false;c.hand_undrawn=true;c.capturing=true;})==LiveHandPressRoute::start);
        CHECK(with([](LiveHandPressContext& c){c.hand_wanted=true;c.capturing=true;})==LiveHandPressRoute::start);
        // A capture holds P while a check still runs: the press cannot start and is refused now (it would only be dropped later)
        CHECK(with([](LiveHandPressContext& c){c.busy=true;c.capturing=true;})==LiveHandPressRoute::refuse_capturing);
        // A check that runs and a Live that is stopping: the press still waits (the stop drops what waits, with its sentence)
        CHECK(with([](LiveHandPressContext& c){c.busy=true;c.live_running=false;})==LiveHandPressRoute::queue);
        // every route has its own code
        CHECK(LiveHandPressRouteCode(LiveHandPressRoute::start)=="start" && LiveHandPressRouteCode(LiveHandPressRoute::queue)=="queue" &&
            LiveHandPressRouteCode(LiveHandPressRoute::refuse_capturing)=="refuse-capturing");
    }
    // A check that was refused because something moved while it ran: stale is entered again; not drawn only when it began with the screen drawn with the same P.
    {
        LiveHandRetryContext retry;retry.began_drawn=true;retry.serial_at_begin=7;retry.serial_now=7;
        const auto with=[&](LiveHandOutcome outcome,auto change){auto context=retry;context.outcome=outcome;change(context);return LiveHandCheckIsEnteredAgain(context);};
        const auto same=[](LiveHandRetryContext&){};
        CHECK(with(LiveHandOutcome::refused_stale,same));
        CHECK(with(LiveHandOutcome::refused_stale,[](LiveHandRetryContext& c){c.began_drawn=false;c.serial_now=9;}));   // stale is entered again whatever the picture was
        CHECK(with(LiveHandOutcome::refused_not_drawn,same));                                                         // the table was laid again under the same P
        CHECK(!with(LiveHandOutcome::refused_not_drawn,[](LiveHandRetryContext& c){c.began_drawn=false;}));            // it began against a picture that was not drawn with P
        CHECK(!with(LiveHandOutcome::refused_not_drawn,[](LiveHandRetryContext& c){c.serial_now=8;}));                // P is another one now: what the press saw is gone
        CHECK(!with(LiveHandOutcome::refused_not_drawn,[](LiveHandRetryContext& c){c.bake_failed=true;}));             // a wait would not end
        for(const auto outcome:{LiveHandOutcome::accepted,LiveHandOutcome::refused_cover,LiveHandOutcome::refused_envelope,LiveHandOutcome::refused_capturing,LiveHandOutcome::refused_stopped,
            LiveHandOutcome::refused_range,LiveHandOutcome::refused_unsolvable,LiveHandOutcome::refused_error,LiveHandOutcome::refused_zero})
            CHECK(!with(outcome,same));
    }
    CHECK(Contains(LiveHandWithdrewEstimateText(),"自動調整の途中だった"));
    CHECK(Contains(LiveHandBecameConditionText(),"条件の位置に戻った"));
    CHECK(LiveEstimateRefusedText(LiveAskResult::accepted).empty() && Contains(LiveEstimateRefusedText(LiveAskResult::capturing),"撮影中は［自動調整］を押せません") &&
        !LiveEstimateRefusedText(LiveAskResult::busy).empty() && !LiveEstimateRefusedText(LiveAskResult::disabled).empty());
    // #467: a press that finds the estimate running says so and what to do (it said "自動合成中です…" nowhere but in the state row before).
    CHECK(LiveEstimateRefusedText(LiveAskResult::busy)=="自動調整は実行中です。終わるまで待ってから撮影してください");
    // #467: the estimate before the shot decided no position: the one sentence, with the reason, for the state row of the window and the result of the
    // operator app.
    {
        const std::vector<std::string> dark{"too-dark"},blocks{"unique-blocks"},ambiguous{"coarse-ambiguous"};
        CHECK(LiveEstimateNotDecidedBeforeCaptureText(dark)=="撮影の前の自動調整は、映像から位置を決められませんでした（理由: 暗すぎます）");
        CHECK(LiveEstimateNotDecidedBeforeCaptureText(blocks)=="撮影の前の自動調整は、映像から位置を決められませんでした（理由: 模様が足りません）");
        CHECK(LiveEstimateNotDecidedBeforeCaptureText(ambiguous)=="撮影の前の自動調整は、映像から位置を決められませんでした（理由: 映像からは、位置を一つに決めきれませんでした）");
        // The reason is the one of LiveEstimateReasonText, whatever the list holds.
        CHECK(Contains(LiveEstimateNotDecidedBeforeCaptureText({}),"理由: "+LiveEstimateReasonText({})));
        // The sentence of the shot says it after what the shot did, once, and only when the note carries the conclusion.
        LivePlacementCaptureNote note;
        note.level="confirmed";note.made_with_placement=true;
        const auto plain=LivePlacementCaptureText(note);
        CHECK(!Contains(plain,"撮影の前の自動調整"));
        note.estimate_not_decided=true;note.estimate_not_decided_reasons=blocks;
        const auto said=LivePlacementCaptureText(note);
        CHECK(said==plain+"。"+LiveEstimateNotDecidedBeforeCaptureText(blocks));
        CHECK(Contains(said,"撮影の前の自動調整は、映像から位置を決められませんでした（理由: 模様が足りません）"));
        // The conclusion is the last thing the sentence says, after the layer 2 that the JPEG has.
        note.level="G4";note.made_with_placement=false;note.layer_two_dropped=true;
        const auto with_layer_two=LivePlacementCaptureText(note);
        const auto conclusion=LiveEstimateNotDecidedBeforeCaptureText(blocks);
        CHECK(Contains(with_layer_two,LivePlacementLayerTwoText(note)) && with_layer_two.size()>=conclusion.size() &&
            with_layer_two.compare(with_layer_two.size()-conclusion.size(),conclusion.size(),conclusion)==0);
        // The state row after the shot (the machine's outcome is cleared by the shot; the note carries it).
        LivePlacementView shot;
        shot.live_enabled=true;
        note.layer_two_dropped=false;note.level="confirmed";note.made_with_placement=true;
        shot.capture=note;
        CHECK(Contains(LivePlacementStateText(shot),LiveEstimateNotDecidedBeforeCaptureText(blocks)));
        CHECK(Contains(LivePlacementEventText(shot),LiveEstimateNotDecidedBeforeCaptureText(blocks)));
    }
    // The operator app's refusal of its estimate button when no estimate can be asked for (the v3 pipe's autoAdjustUnavailable) is the
    // development preview's sentence for a button that its condition turns off, byte for byte.
    {
        const auto& refusals=capture_stage_text::kPressRefusals;
        const auto found=std::find_if(refusals.begin(),refusals.end(),[](const capture_stage_text::Refusal& r){return r.code=="autoAdjustUnavailable";});
        CHECK(found!=refusals.end() && std::string(found->text)==LiveEstimateRefusedText(LiveAskResult::disabled));
    }
    // A capture that was not started.
    CHECK(LiveCaptureRefusalText(LiveCaptureAdmission::accepted).empty());
    CHECK(Contains(LiveCaptureRefusalText(LiveCaptureAdmission::not_drawn),"ライブの合成がまだ確定した位置で描けていないので、撮影できません") && !Contains(LiveCaptureRefusalText(LiveCaptureAdmission::not_drawn),"ライブを止めて再開"));
    CHECK(Contains(LiveCaptureRefusalText(LiveCaptureAdmission::not_drawn,true),"［自動調整］を押すか、ライブを止めて再開してください"));
    CHECK(!LiveCaptureRefusalText(LiveCaptureAdmission::not_configured).empty() && !LiveCaptureRefusalText(LiveCaptureAdmission::already_capturing).empty() &&
        LiveCaptureRefusalText(LiveCaptureAdmission::not_configured)!=LiveCaptureRefusalText(LiveCaptureAdmission::already_capturing));

    // The state row.
    LivePlacementView view;
    view.live_enabled=true;
    const auto one_line=[](const std::string& value){return !value.empty() && value.find('\n')==std::string::npos;};
    view.source=LivePlacementSource::manual;view.base_source=LivePlacementSource::auto_button;
    view.hand_entered=ex::AddHandCounts(LiveHandCountsOf(LiveHandButton::right,false),LiveHandCountsOf(LiveHandButton::turn_clockwise,true));
    text=LivePlacementStateText(view);
    CHECK(Contains(text,"手で直しました（Bの絵の動きの合計: 左右 右へ 12 px・上下 0 px・回り 時計回りに 0.05°。px は撮影の JPEG の画素です）。この位置で撮影します") && Contains(text,"［自動調整］") && one_line(text));
    CHECK(!Contains(text,"ライブのCもその位置へ移しました") && !Contains(text,"条件の位置で描いています"));
    // The shot after a hand step: the live C stays at the hand-set position, whether the JPEG was made with it (confirmed) or with the condition's own
    // position (G4, the cheap check refused the hand-set one). The first of these used to be said as "the live C moved to the JPEG's position".
    view.capture=LivePlacementCaptureNote{};view.capture->level="confirmed";view.capture->difference_px=0.0;
    text=LivePlacementStateText(view);
    CHECK(Contains(text,"手で直した位置で JPEG を作りました（撮った写真から測った位置との差は、継ぎ目で 0 px でした）。ライブは手で直した位置のままです") && !Contains(text,"移しました") && !Contains(text,"この位置で撮影します") && one_line(text));
    view.capture->level="G4";
    text=LivePlacementStateText(view);
    CHECK(Contains(text,"手で直した位置では継ぎ目が重なりの外に出るか合成の端に、どちらのカメラにも写っていない所が出るため、JPEG は条件の位置で作りました。ライブは手で直した位置のままです（ライブの位置と、撮った写真から測った位置との差は、継ぎ目で 0 px でした）") && !Contains(text,"ライブのCもその位置へ移しました") && one_line(text));
    view.capture.reset();
    // Without the registration.live the way back through an estimate is not named.
    view.live_enabled=false;
    CHECK(!Contains(LivePlacementStateText(view),"［自動調整］"));
    view.live_enabled=true;
    // A hand position that waits to be drawn, an estimate asked for, a capture that holds the position, a bake that failed.
    view.hand_wanted=ex::HandCounts{4,0,0};
    CHECK(Contains(LivePlacementStateText(view),"手で直した位置を描いています…") && one_line(LivePlacementStateText(view)));
    view.hand_wanted.reset();
    view.activity=LivePlacementActivity::requested;view.ask=LiveEstimateAsk::button;
    CHECK(LivePlacementStateText(view)=="自動合成中です…");
    view.activity=LivePlacementActivity::idle;view.ask.reset();
    view.capturing=true;
    CHECK(Contains(LivePlacementStateText(view),"撮影中は位置を動かせません") && one_line(LivePlacementStateText(view)));
    view.capturing=false;
    // A hand-set position whose table could not be baked says it is the hand-set one, not an estimate.
    CHECK(Contains(LivePlacementStateText(view,true),"手で直した位置ではCを描けませんでした") && !Contains(LivePlacementStateText(view,true),"推定した位置"));
    // A hand position after an estimate that decided nothing says where the position came from.
    view.outcome=LivePlacementOutcomeKind::not_decided;view.last_failure={"repeating-only"};
    text=LivePlacementStateText(view);
    CHECK(Contains(text,"いまの位置のまま撮影できます（出どころ: 手で直した位置）") && Contains(text,"［自動調整］を押すと、もう一度合わせます") && !Contains(text,"写真から位置を直します"));
    view.outcome=LivePlacementOutcomeKind::none;view.last_failure.clear();
    // Back to what it was before the hand steps (the sum came back to 0): said once.
    view.source=LivePlacementSource::auto_button;view.base_source.reset();view.hand_entered.reset();view.hand_returned=true;
    text=LivePlacementStateText(view);
    CHECK(Contains(text,"手で動かした量が 0 に戻ったので、手で直す前の位置に戻しました") && !Contains(text,"撮影の後の自動調整") && one_line(text));
    view.hand_returned=false;
    // A shot that used the position as it was (level confirmed) while the position is an estimate's.
    view.outcome=LivePlacementOutcomeKind::placed;view.outcome_ask=LiveEstimateAsk::button;
    view.capture=LivePlacementCaptureNote{};view.capture->level="confirmed";view.capture->before_source=LivePlacementSource::auto_button;
    text=LivePlacementStateText(view);
    CHECK(Contains(text,"ライブで決めていた位置で JPEG を作りました（自動では測れませんでした）。ライブの位置は変えていません") && one_line(text));
    // A shot with a position that an older session's shot made (after_capture): not "moved to the JPEG's position".
    view.source=LivePlacementSource::after_capture;view.capture=LivePlacementCaptureNote{};view.capture->level="confirmed";view.capture->difference_px=0.0;
    view.capture->before_source=LivePlacementSource::after_capture;
    text=LivePlacementStateText(view);
    CHECK(Contains(text,"ライブで決めていた位置で JPEG を作りました（撮った写真から測った位置との差は、継ぎ目で 0 px でした）。ライブの位置は変えていません") &&
        !Contains(text,"条件の位置で作りました") && !Contains(text,"移しました") && one_line(text));
    view.source=LivePlacementSource::auto_button;
    view.capture.reset();
    // A condition that changed under a hand-set position: said in front of whatever else is said.
    view.hand_discarded_by_condition=true;view.source=LivePlacementSource::fixed_condition;view.outcome=LivePlacementOutcomeKind::none;
    text=LivePlacementStateText(view);
    CHECK(text.find("固定の合成条件が変わったので、手で直した位置を捨て、新しい条件の位置に戻しました。自動調整を 1 回行います。")==0 && one_line(text));
    view.activity=LivePlacementActivity::requested;view.ask=LiveEstimateAsk::condition_changed;
    CHECK(Contains(LivePlacementStateText(view),"自動調整を 1 回行います。自動合成中です…"));
    // Without a live estimate in the condition nothing is estimated, so no estimate is promised.
    view.live_enabled=false;view.activity=LivePlacementActivity::idle;view.ask.reset();
    text=LivePlacementStateText(view);
    CHECK(text.find("固定の合成条件が変わったので、手で直した位置を捨て、新しい条件の位置に戻しました。")==0 && !Contains(text,"自動調整を 1 回行います") && one_line(text));
    view.live_enabled=true;
    // A layer 2 that is too small to read as a number is said without one; the screen that is not drawn with the position yet says so.
    {
        LivePlacementView shot_view;shot_view.live_enabled=true;shot_view.source=LivePlacementSource::after_capture;
        shot_view.capture=LivePlacementCaptureNote{};shot_view.capture->level="confirmed";shot_view.capture->layer_two_dropped=true;shot_view.capture->difference_px=1.0;
        shot_view.capture->layer_two_max_px=0.03;
        text=LivePlacementStateText(shot_view);
        CHECK(Contains(text,"。局所の補正はライブのCには出ません") && !Contains(text,"最大 0.0") && !Contains(text,"局所の補正（"));
        shot_view.capture->layer_two_max_px=0.05;
        CHECK(Contains(LivePlacementStateText(shot_view),"JPEGの局所の補正（最大 0.1 px）はライブのCには出ません"));
        CHECK(Contains(LiveNotDrawnYetText(),"まだ確定した位置で描けていません") && Contains(LiveNotDrawnYetText(),"少し待って") && LiveNotDrawnYetText().find('\n')==std::string::npos);
    }
    // No sentence of the hand steps calls the picture within a criterion or says that a composite cannot be saved.
    for(const auto& sentence:{LiveHandBusyText(2),LiveHandWaitingText(2),LiveHandDroppedByCaptureText(),LiveHandWithdrewEstimateText(),LiveHandBecameConditionText(),LiveHandScaleText(11.5),
            LiveHandQueueLostText(2,true),LiveCaptureUnenteredAskText(2),LiveCaptureUnenteredResultText(2),LiveEstimateRefusedByHandText()})
        CHECK(!Contains(sentence,"基準内") && !Contains(sentence,"合格") && !Contains(sentence,"書き出せません") && !Contains(sentence,"保存できません"));
}

// The state row against the machine (#437 stage 2): each situation is brought about in a LivePlacementMachine with the calls the window makes, and the
// sentence made from the machine's own view says what the machine holds, not what a neighbouring situation would say. A sentence that is made from
// the view alone could say "the condition's position" for a hand-set one, or "moved to the JPEG's position" for a position that the shot kept.
void StateTextFollowsMachine(){
    const std::string sha(64,'a'),other(64,'b');
    const ex::content_registration::PoseParameters base{0.1,-0.2,0.3,1.0,-2.0,0.4};
    // A check that accepts and moves B in proportion to the counts, so that no result is the condition's own position.
    const LiveHandChecker checker=[](const ex::RegisteredMapping& hand_base,const ex::HandCounts& total){
        LiveHandCheck check;check.status=LiveHandCheck::Status::accepted;check.mapping=hand_base;
        check.mapping.pose.tx_mm+=0.0125*total.seam_dx;check.mapping.pose.ty_mm+=0.0125*total.seam_dy;check.mapping.pose.rz_deg+=0.01*total.rotation;
        return check;
    };
    const auto started=[&]{LivePlacementMachine machine;machine.BeginSession(sha,base,true);return machine;};
    const auto text_of=[](const LivePlacementMachine& machine){return LivePlacementStateText(machine.View());};
    const auto press=[&](LivePlacementMachine& machine,LiveHandButton button,bool fine){
        const auto result=machine.HandStep(LiveHandCountsOf(button,fine),LiveHandContext{true,true},checker);
        CHECK(result.outcome==LiveHandOutcome::accepted);
        machine.Committed();
    };
    const auto placed_by_estimate=[&](LivePlacementMachine& machine,double tx){
        const auto job=machine.BeginJob();
        CHECK(job.has_value());
        LiveEstimateOutcome outcome;outcome.usable=true;outcome.pose=base;outcome.pose.tx_mm+=tx;
        if(job){machine.Accept(*job,outcome);machine.Committed();}
    };
    const auto condition_mapping=ex::RegisteredMapping{base,{},std::nullopt};
    const auto one_line=[](const std::string& value){return !value.empty() && value.find('\n')==std::string::npos;};

    // A hand-set position is by hand, with its amounts (the sentence is made from the machine's sum), and is not "the condition's position".
    {
        auto machine=started();
        press(machine,LiveHandButton::right,false);
        auto view=machine.View();
        auto text=text_of(machine);
        CHECK(view.source==LivePlacementSource::manual && view.hand_entered && !view.hand_returned && !view.capturing);
        CHECK(Contains(text,"手で直しました（Bの絵の動きの合計: "+LiveHandMovesText(*view.hand_entered)+"。px は撮影の JPEG の画素です）。この位置で撮影します") && !Contains(text,"条件の位置で描いています") && one_line(text));
        press(machine,LiveHandButton::turn_clockwise,true);
        view=machine.View();text=text_of(machine);
        CHECK(Contains(text,"左右 右へ 12 px・上下 0 px・回り 時計回りに 0.05°") && *view.hand_entered==ex::AddHandCounts(LiveHandCountsOf(LiveHandButton::right,false),LiveHandCountsOf(LiveHandButton::turn_clockwise,true)));
        // the shot freezes the position: said while it holds
        const auto begin=machine.BeginCapture(true);
        CHECK(begin.admission==LiveCaptureAdmission::accepted && begin.grant);
        CHECK(machine.View().capturing && Contains(text_of(machine),"撮影中は位置を動かせません") && one_line(text_of(machine)));
        // the JPEG was made with the position: the live C stays at it
        CHECK(begin.grant && machine.ApplyCapture(machine.Placement(),"confirmed",sha,std::nullopt,begin.grant->serial));
        view=machine.View();text=text_of(machine);
        CHECK(view.source==LivePlacementSource::manual && view.capture && view.capture->level=="confirmed" && !view.capturing);
        CHECK(Contains(text,"手で直した位置で JPEG を作りました（自動では測れませんでした）。ライブは手で直した位置のままです") && !Contains(text,"移しました") && !Contains(text,"条件の位置で描いています") && one_line(text));
        // the cheap check refused the hand-set position at the shot: the JPEG has the condition's own, the live C still the hand-set one
        const auto second=machine.BeginCapture(true);
        CHECK(second.admission==LiveCaptureAdmission::accepted && second.grant);
        CHECK(second.grant && machine.ApplyCapture(condition_mapping,"G4",sha,std::nullopt,second.grant->serial));
        view=machine.View();text=text_of(machine);
        CHECK(view.source==LivePlacementSource::manual && view.capture && view.capture->level=="G4");
        CHECK(Contains(text,"手で直した位置では継ぎ目が重なりの外に出るか合成の端に、どちらのカメラにも写っていない所が出るため、JPEG は条件の位置で作りました。ライブは手で直した位置のままです") && !Contains(text,"ライブのCもその位置へ移しました") && one_line(text));
        // a condition that changed: the hand-set position is dropped and one estimate is asked for, and the row says both
        machine.BeginSession(other,base,true);
        view=machine.View();text=text_of(machine);
        CHECK(view.source==LivePlacementSource::fixed_condition && !view.hand_entered && view.hand_discarded_by_condition && view.activity==LivePlacementActivity::requested);
        CHECK(text.find("固定の合成条件が変わったので、手で直した位置を捨て、新しい条件の位置に戻しました。自動調整を 1 回行います。")==0 && Contains(text,"自動合成中です…") && !Contains(text,"手で直しました"));
    }
    // A position that was not by hand has no sentence about a hand-set one when the condition changes.
    {
        auto machine=started();
        placed_by_estimate(machine,0.3);
        machine.BeginSession(other,base,true);
        CHECK(!machine.View().hand_discarded_by_condition && !Contains(text_of(machine),"手で直した位置を捨て"));
    }
    // The sum comes back to exactly 0: the position is what it was before the hand steps and the sentence says that (from the condition's position, and from an estimate's).
    for(const bool from_estimate:{false,true}){
        auto machine=started();
        if(from_estimate)placed_by_estimate(machine,0.3);
        const auto before=machine.View();
        press(machine,LiveHandButton::right,false);
        press(machine,LiveHandButton::up,true);
        CHECK(machine.View().source==LivePlacementSource::manual);
        press(machine,LiveHandButton::left,false);
        press(machine,LiveHandButton::down,true);
        const auto view=machine.View();const auto text=text_of(machine);
        CHECK(view.hand_returned && !view.hand_entered && view.source==before.source && LivePlacementSameMapping(view.mapping,before.mapping));
        CHECK(Contains(text,"手で動かした量が 0 に戻ったので、手で直す前の位置に戻しました") && !Contains(text,"撮影の後の自動調整") && !Contains(text,"手で直しました") &&
            !Contains(text,"Cは条件の位置で描いています") && one_line(text));
    }
    // A shot keeps an estimate's position (#437): at the level confirmed (the JPEG was made with it) and at G4 (the cheap check refused it), the position and
    // its source stay, the row does not say "moved", and the record's difference is said; a result at G2 is refused.
    {
        auto machine=started();
        placed_by_estimate(machine,0.3);
        const auto source=machine.View().source;
        const auto begin=machine.BeginCapture(true);
        CHECK(begin.admission==LiveCaptureAdmission::accepted && begin.grant && begin.grant->source==source);
        CHECK(begin.grant && machine.ApplyCapture(machine.Placement(),"confirmed",sha,std::nullopt,begin.grant->serial,0.75));
        const auto view=machine.View();const auto text=text_of(machine);
        CHECK(view.source==source && view.capture && view.capture->level=="confirmed");
        CHECK(Contains(text,"ライブで決めていた位置で JPEG を作りました（撮った写真から測った位置とは、継ぎ目で最大 0.75 px 違います）。ライブの位置は変えていません") &&
            !Contains(text,"移しました") && !Contains(text,"条件の位置で作りました") && one_line(text));
        // a result at a level whose mapping the live C did not draw is refused, and the row is what it was
        const auto first=machine.BeginCapture(true);
        CHECK(first.admission==LiveCaptureAdmission::accepted && first.grant);
        ex::RegisteredMapping made=machine.Placement();made.pose.tx_mm+=0.2;
        CHECK(first.grant && !machine.ApplyCapture(made,"G2",sha,std::nullopt,first.grant->serial) && machine.View().source==source && text_of(machine)==text);
        // the cheap check refused the position: the JPEG has the condition's own, and the live C keeps the position
        const auto again=machine.BeginCapture(true);
        CHECK(again.admission==LiveCaptureAdmission::accepted && again.grant);
        const auto serial=machine.Serial();
        CHECK(again.grant && machine.ApplyCapture(condition_mapping,"G4",sha,std::nullopt,again.grant->serial,0.75));
        const auto kept=text_of(machine);
        CHECK(machine.View().source==source && machine.Serial()==serial &&
            Contains(kept,"JPEG は条件の位置で作りました。ライブは決めた位置のままです（ライブの位置は、撮った写真から測った位置と継ぎ目で最大 0.75 px 違います）") && !Contains(kept,"移しました"));
    }
    // A hand position that waits to be drawn, and an estimate that was asked for: said while they wait.
    {
        auto machine=started();
        const auto result=machine.HandStep(LiveHandCountsOf(LiveHandButton::right,false),LiveHandContext{true,true},checker);
        CHECK(result.outcome==LiveHandOutcome::accepted && machine.View().hand_wanted);
        CHECK(Contains(text_of(machine),"手で直した位置を描いています…") && !Contains(text_of(machine),"自動合成中です…"));   // the press withdrew the estimate
        machine.Committed();
        CHECK(!machine.View().hand_wanted && machine.View().source==LivePlacementSource::manual);
    }
}

// The codes of where a position came from: the live log's and the report's are the same words, for every source (the window gives the report the
// live code read back as the report's source).
void SourceCodes(){
    for(const auto source:{LivePlacementSource::fixed_condition,LivePlacementSource::auto_start,LivePlacementSource::auto_button,LivePlacementSource::after_capture,LivePlacementSource::manual}){
        const auto parsed=ex::ParseConfirmedPositionSource(LivePlacementSourceCode(source));
        CHECK(parsed.has_value() && ex::ConfirmedPositionSourceCode(*parsed)==LivePlacementSourceCode(source));
    }
}

// A position corrected from the photos (#437), brought about in a LivePlacementMachine with the calls the window makes: the state row while it waits
// to be drawn, after it was drawn and after it could not be; the refusal of the estimate button while it waits; what the button "back to automatic"
// says, including a return that waits to be drawn. No sentence carries the level's code, says that the live position was not changed while it is
// about to change, or carries the words of the warning and its two choices (another change says those).
void PhotoCorrectionTexts(){
    const std::string sha(64,'a');
    const ex::content_registration::PoseParameters base{0.1,-0.2,0.3,1.0,-2.0,0.4};
    const auto started=[&]{
        LivePlacementMachine machine;machine.BeginSession(sha,base,true);
        const auto job=machine.BeginJob();
        LiveEstimateOutcome outcome;outcome.usable=true;outcome.pose=base;outcome.pose.tx_mm+=0.3;
        if(job){machine.Accept(*job,outcome);machine.Committed();}
        return machine;
    };
    ex::RegisteredMapping corrected{base,{},std::nullopt};corrected.pose.tx_mm+=0.7;
    const auto taken=[&](LivePlacementMachine& machine){
        const auto begin=machine.BeginCapture(true);
        CHECK(begin.admission==LiveCaptureAdmission::accepted && begin.grant);
        CHECK(begin.grant && machine.ApplyCapture(corrected,std::string(kLiveCapturePhotoCorrectedLevel),sha,std::nullopt,begin.grant->serial));
    };
    const std::string hint="。図面を入れ替えた時は［自動調整］を押してください";
    std::vector<std::string> said;
    // While it waits.
    auto machine=started();
    taken(machine);
    auto view=machine.View();
    CHECK(view.photo_corrected_wanted.has_value() && view.capture && view.capture->level==kLiveCapturePhotoCorrectedLevel);
    const auto waiting=LivePlacementStateText(view);
    CHECK(waiting=="写真に合わせて直した位置をライブで描いています…" && waiting==LivePhotoCorrectionWaitingText());
    CHECK(!Contains(waiting,"ライブの位置は変えていません"));
    said.push_back(waiting);
    // The note itself, wherever it is said: the JPEG was remade with the corrected position, and nothing of the live C.
    CHECK(LivePlacementCaptureText(*view.capture)=="写真に合わせて直した位置で JPEG を作りました");
    said.push_back(LivePlacementCaptureText(*view.capture));
    // The estimate button while it waits: refused by the machine, and said.
    CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::busy);
    CHECK(LiveEstimateRefusedByPhotoCorrectionText()=="写真から直した位置をライブで描いています。描けてからもう一度押してください");
    said.push_back(LiveEstimateRefusedByPhotoCorrectionText());
    // "Back to automatic" while it waits.
    const auto refused=machine.ReturnToAutomatic(LiveHandContext{true,true});
    CHECK(refused.outcome==LiveHandOutcome::refused_not_drawn && LiveReturnToAutomaticText(refused,true)==LiveEstimateRefusedByPhotoCorrectionText());
    // Drawn: the note is gone and the row says the position after the shot.
    {
        auto drawn=machine;
        drawn.Committed();
        const auto text=LivePlacementStateText(drawn.View());
        CHECK(text=="Cは撮影の後の位置で描いています"+hint);
        said.push_back(text);
    }
    // Not drawn: the JPEG has a position the live C does not draw; the live C stays.
    {
        auto failed=machine;
        failed.DrawFailed("bake-failed");
        CHECK(failed.View().photo_corrected_not_drawn && !failed.View().photo_corrected_wanted);
        const auto text=LivePlacementStateText(failed.View());
        CHECK(text=="写真に合わせて直した撮影の JPEG は、ライブで描けなかった位置で作りました。ライブは前の位置のままです"+hint);
        CHECK(Contains(LivePlacementStateText(failed.View(),false),LivePhotoCorrectionNotDrawnText()));
        said.push_back(text);
        // A second session of the same condition drops it the same way.
        auto again=machine;
        again.BeginSession(sha,base,true);
        CHECK(LivePlacementStateText(again.View())==waiting);   // carried once: still waiting
        again.BeginSession(sha,base,true);
        CHECK(LivePlacementStateText(again.View())==text);
    }
    // The button "back to automatic": every answer, and a return that waits to be drawn is not "nothing was entered".
    {
        const auto answer=[](LiveHandOutcome outcome){LiveHandResult r;r.outcome=outcome;return r;};
        CHECK(LiveReturnToAutomaticText(answer(LiveHandOutcome::accepted))=="手で直す前の位置に戻します");
        CHECK(LiveReturnToAutomaticText(answer(LiveHandOutcome::refused_capturing))=="撮影中は自動に戻せません。撮影が終わってから押してください");
        CHECK(LiveReturnToAutomaticText(answer(LiveHandOutcome::refused_stopped))=="ライブを止めている間は自動に戻せません。「ライブ再開」を押してから押してください");
        CHECK(LiveReturnToAutomaticText(answer(LiveHandOutcome::refused_not_drawn))=="位置を画面に描いている途中です。描き終わるまで少し待ってから押してください");
        CHECK(Contains(LiveReturnToAutomaticText(answer(LiveHandOutcome::refused_not_drawn),false,false,true),"［自動調整］を押すか、ライブを止めて再開してください"));
        // A host without the button "自動調整" is not told to press it; the sentence still says what to do, and nothing else changes with the argument.
        {
            const auto no_button=LiveReturnToAutomaticText(answer(LiveHandOutcome::refused_not_drawn),false,false,true,false);
            CHECK(no_button=="ライブの合成がまだ確定した位置で描けていないので、自動に戻せません。ライブを止めて再開してください" && !Contains(no_button,"自動調整"));
            said.push_back(no_button);
            for(const auto outcome:{LiveHandOutcome::accepted,LiveHandOutcome::refused_capturing,LiveHandOutcome::refused_stopped,LiveHandOutcome::refused_not_drawn,
                    LiveHandOutcome::refused_not_configured,LiveHandOutcome::refused_zero,LiveHandOutcome::refused_range}){
                CHECK(LiveReturnToAutomaticText(answer(outcome),false,false,false,false)==LiveReturnToAutomaticText(answer(outcome)));
                CHECK(LiveReturnToAutomaticText(answer(outcome),true,true,false,false)==LiveReturnToAutomaticText(answer(outcome),true,true,false,true));
            }
        }
        CHECK(LiveReturnToAutomaticText(answer(LiveHandOutcome::refused_not_configured))=="ライブが始まっていないので、自動に戻せません");
        CHECK(LiveReturnToAutomaticText(answer(LiveHandOutcome::refused_zero))=="手で動かした位置ではないので、自動に戻すものはありません。位置は変えていません");
        CHECK(LiveEstimateRefusedByHandText()=="手で動かしている途中です。動き終わってから押してください");   // a hand check runs or presses wait
        for(const auto outcome:{LiveHandOutcome::accepted,LiveHandOutcome::refused_capturing,LiveHandOutcome::refused_stopped,LiveHandOutcome::refused_not_drawn,
                LiveHandOutcome::refused_not_configured,LiveHandOutcome::refused_zero,LiveHandOutcome::refused_range})
            said.push_back(LiveReturnToAutomaticText(answer(outcome)));
        // P by hand, back to automatic once (the return waits to be drawn), then the button again: refused as zero, and said as "returning".
        const LiveHandChecker checker=[](const ex::RegisteredMapping& hand_base,const ex::HandCounts& total){
            LiveHandCheck check;check.status=LiveHandCheck::Status::accepted;check.mapping=hand_base;check.mapping.pose.tx_mm+=0.0125*total.seam_dx;return check;
        };
        auto hand=started();
        CHECK(hand.HandStep(LiveHandCountsOf(LiveHandButton::right,false),LiveHandContext{true,true},checker).outcome==LiveHandOutcome::accepted);
        hand.Committed();
        CHECK(hand.ReturnToAutomatic(LiveHandContext{true,true}).outcome==LiveHandOutcome::accepted);
        const auto returning=hand.View();
        CHECK(returning.hand_wanted && returning.hand_wanted->IsZero());
        const auto second=hand.ReturnToAutomatic(LiveHandContext{true,true});
        CHECK(second.outcome==LiveHandOutcome::refused_zero);
        const auto text=LiveReturnToAutomaticText(second,false,returning.hand_wanted && returning.hand_wanted->IsZero());
        CHECK(text=="手で直す前の位置に戻している途中です。描き終わるまで少し待ってください" && !Contains(text,"ものはありません"));
        said.push_back(text);
    }
    for(const auto& sentence:said){
        Check(!sentence.empty() && sentence.find('\n')==std::string::npos,("one line: "+sentence).c_str());
        for(const char* word:{"photo-corrected","ずれているかもしれません","撮り直","出力する","基準内","合格","保存できません","書き出せません"})
            Check(!Contains(sentence,word),("no forbidden word in: "+sentence).c_str());
    }
}

// The sentence of an event of P (#437), for a host that makes no estimate: made from the machine's own view, it is the state row's sentence when something
// happened to P (a shot holds it, a hand or a corrected position waits, the bake failed, a corrected position was not drawn, a shot left its note, the hand
// sum came back to 0, the condition dropped the hand position), and empty for every other state (the condition's position, a settled hand position, an
// estimate's position, the position after a shot) whose sentence the state row keeps saying for a window that has the estimate.
// The sentence of a position that the video could not decide (#445): three parts. The second says what the shot does after the capture and is told by
// the condition's lower limit of the correction from the photos and by where the position came from (a hand position is never corrected); the third
// names the button only where the button works. No sentence says that the position is corrected from the photos where that cannot happen.
void UndecidedPositionTexts(){
    const auto undecided=[](LivePlacementSource source,bool live_enabled){
        LivePlacementView view;
        view.outcome=LivePlacementOutcomeKind::not_decided;view.last_failure={"too-dark"};
        view.source=source;view.live_enabled=live_enabled;
        return view;
    };
    const std::string corrected="撮影の後、写真でずれが大きいと分かった時は、写真から位置を直します。";
    const std::string measured="撮影の後、写真でつなぎ目のずれを測って結果に出します。";
    const std::string button="図面の模様が写る所で［自動調整］を押すと、もう一度合わせます。";
    const auto first=[](const char* source){
        return std::string("映像からは位置を合わせ直せませんでした（理由: 暗すぎます）。いまの位置のまま撮影できます（出どころ: ")+source+"）。";
    };

    // The three parts, word for word.
    const auto automatic=undecided(LivePlacementSource::auto_button,true);
    CHECK(LivePlacementStateText(automatic,false,true)==first("ボタンの自動")+corrected+button);
    CHECK(LivePlacementStateText(automatic,false,false)==first("ボタンの自動")+measured+button);
    CHECK(LivePlacementStateText(automatic)==LivePlacementStateText(automatic,false,false));
    CHECK(LivePlacementStateText(undecided(LivePlacementSource::auto_button,false),false,true)==first("ボタンの自動")+corrected);
    CHECK(LivePlacementStateText(undecided(LivePlacementSource::auto_button,false),false,false)==first("ボタンの自動")+measured);
    // A hand position is not corrected from the photos, whatever the condition says.
    CHECK(LivePlacementStateText(undecided(LivePlacementSource::manual,true),false,true)==first("手で直した位置")+measured+button);

    // Every source, every condition, with and without the button: the sentence that promises the correction is said exactly where it can happen.
    for(const auto source:{LivePlacementSource::fixed_condition,LivePlacementSource::auto_start,LivePlacementSource::auto_button,LivePlacementSource::after_capture,
            LivePlacementSource::manual}){
        for(const bool offered:{false,true}){
            for(const bool live:{false,true}){
                const auto view=undecided(source,live);
                const auto text=LivePlacementStateText(view,false,offered);
                const bool correction=offered && source!=LivePlacementSource::manual;
                CHECK(Contains(text,"写真から位置を直します")==correction);
                CHECK(Contains(text,"写真でつなぎ目のずれを測って結果に出します")==!correction);
                CHECK(Contains(text,"［自動調整］")==live);
                CHECK(Contains(text,"映像からは位置を合わせ直せませんでした（理由: 暗すぎます）") && Contains(text,"いまの位置のまま撮影できます（出どころ: "));
                CHECK(!Contains(text,"前の位置のままです") && !Contains(text,"模様のある所で") && !Contains(text,"見送りました") && !Contains(text,"合わせ直します"));
                CHECK(!text.empty() && text.find('\n')==std::string::npos && text.ends_with("。"));
                // An undecided position is not an event that a host without an estimate says.
                CHECK(LivePlacementEventText(view,false,offered).empty());
            }
        }
    }

    // The argument changes nothing else: a placed position, a shot in progress and a bake that failed are said as they were.
    LivePlacementView placed;
    placed.live_enabled=true;placed.source=LivePlacementSource::auto_button;placed.outcome=LivePlacementOutcomeKind::placed;placed.outcome_ask=LiveEstimateAsk::button;
    CHECK(LivePlacementStateText(placed,false,true)==LivePlacementStateText(placed,false,false) && Contains(LivePlacementStateText(placed,false,true),"位置を確定しました"));
    CHECK(LivePlacementStateText(placed,true,true)==LivePlacementStateText(placed,true,false));
    auto capturing=automatic;capturing.capturing=true;
    CHECK(LivePlacementStateText(capturing,false,true)==LivePlacementStateText(capturing,false,false));
}

void PlacementEventTexts(){
    const std::string sha(64,'a'),other(64,'b');
    const ex::content_registration::PoseParameters base{0.1,-0.2,0.3,1.0,-2.0,0.4};
    const LiveHandChecker checker=[](const ex::RegisteredMapping& hand_base,const ex::HandCounts& total){
        LiveHandCheck check;check.status=LiveHandCheck::Status::accepted;check.mapping=hand_base;
        check.mapping.pose.tx_mm+=0.0125*total.seam_dx;check.mapping.pose.ty_mm+=0.0125*total.seam_dy;check.mapping.pose.rz_deg+=0.01*total.rotation;
        return check;
    };
    const auto started=[&](bool live){LivePlacementMachine machine;machine.BeginSession(sha,base,live);return machine;};
    const auto state_of=[](const LivePlacementMachine& machine,bool bake_failed=false){return LivePlacementStateText(machine.View(),bake_failed);};
    const auto event_of=[](const LivePlacementMachine& machine,bool bake_failed=false){return LivePlacementEventText(machine.View(),bake_failed);};
    const auto press=[&](LivePlacementMachine& machine,LiveHandButton button,bool settle=true){
        const auto result=machine.HandStep(LiveHandCountsOf(button,false),LiveHandContext{true,true},checker);
        CHECK(result.outcome==LiveHandOutcome::accepted);
        if(settle)machine.Committed();
    };
    const auto placed_by_estimate=[&](LivePlacementMachine& machine){
        const auto job=machine.BeginJob();
        CHECK(job.has_value());
        LiveEstimateOutcome outcome;outcome.usable=true;outcome.pose=base;outcome.pose.tx_mm+=0.3;
        if(job){machine.Accept(*job,outcome);machine.Committed();}
    };
    // An event says what the state row says, word for word; a state that is no event says nothing.
    const auto says=[&](const LivePlacementMachine& machine,const char* what,bool bake_failed=false){
        const auto event=event_of(machine,bake_failed);
        Check(!event.empty() && event==state_of(machine,bake_failed) && event.find('\n')==std::string::npos,(std::string("the event is the state row's sentence: ")+what).c_str());
    };
    const auto silent=[&](const LivePlacementMachine& machine,const char* what){
        Check(event_of(machine).empty() && !state_of(machine).empty(),(std::string("no event, and the state row still has its sentence: ")+what).c_str());
    };
    // The position that nothing happened to: the condition's (with and without a live estimate), an estimate's, a settled hand position.
    silent(started(false),"the condition's position without an estimate");
    silent(started(true),"the condition's position with an estimate in the condition");
    {
        auto machine=started(true);
        placed_by_estimate(machine);
        silent(machine,"an estimate's position");
    }
    // A hand position: while it waits to be drawn it is said, once it is drawn it is not (the position row says the amounts).
    {
        auto machine=started(false);
        press(machine,LiveHandButton::right,false);
        CHECK(machine.View().hand_wanted.has_value());
        says(machine,"a hand position waits");
        CHECK(event_of(machine)=="手で直した位置を描いています…");
        says(machine,"the bake of a hand position failed",true);
        machine.Committed();
        silent(machine,"a settled hand position");
        // a shot holds P
        const auto begin=machine.BeginCapture(true);
        CHECK(begin.admission==LiveCaptureAdmission::accepted && begin.grant);
        says(machine,"a shot holds P");
        // the shot left its note on the hand position
        CHECK(begin.grant && machine.ApplyCapture(machine.Placement(),"confirmed",sha,std::nullopt,begin.grant->serial));
        says(machine,"a shot left its note on a hand position");
        CHECK(event_of(machine).find("手で直した位置で JPEG を作りました")!=std::string::npos);
    }
    // The condition changed and dropped the hand position: the sentence in front is said, and the sentence of the condition's position that follows it is not.
    {
        auto machine=started(false);
        press(machine,LiveHandButton::right);
        machine.BeginSession(other,base,false);
        const auto view=machine.View();
        CHECK(view.hand_discarded_by_condition && view.source==LivePlacementSource::fixed_condition && !view.capture && !view.hand_wanted);
        const auto dropped=event_of(machine);
        CHECK(dropped=="固定の合成条件が変わったので、手で直した位置を捨て、新しい条件の位置に戻しました。");
        CHECK(state_of(machine).find(dropped)==0 && state_of(machine).size()>dropped.size());
    }
    // The sum comes back to 0, by the buttons and by "back to automatic": said, with no word of the estimate button when the condition has none.
    {
        auto machine=started(false);
        press(machine,LiveHandButton::right);
        press(machine,LiveHandButton::left);
        CHECK(machine.View().hand_returned);
        says(machine,"the sum came back to 0 by the buttons");
        CHECK(event_of(machine)=="手で動かした量が 0 に戻ったので、手で直す前の位置に戻しました");
        auto back=started(false);
        press(back,LiveHandButton::up);
        CHECK(back.ReturnToAutomatic(LiveHandContext{true,true}).outcome==LiveHandOutcome::accepted);
        CHECK(back.View().hand_wanted && back.View().hand_wanted->IsZero());
        says(back,"the way back waits to be drawn");
        back.Committed();
        CHECK(back.View().hand_returned && !back.View().hand_entered);
        CHECK(event_of(back)=="手で動かした量が 0 に戻ったので、手で直す前の位置に戻しました");
    }
    // A position corrected from the photos: said while it waits and when it could not be drawn, not once it is drawn (the position after a shot is no event).
    {
        auto machine=started(true);
        placed_by_estimate(machine);
        const std::string hint="。図面を入れ替えた時は［自動調整］を押してください";
        ex::RegisteredMapping corrected{base,{},std::nullopt};corrected.pose.tx_mm+=0.7;
        const auto begin=machine.BeginCapture(true);
        CHECK(begin.admission==LiveCaptureAdmission::accepted && begin.grant);
        CHECK(begin.grant && machine.ApplyCapture(corrected,std::string(kLiveCapturePhotoCorrectedLevel),sha,std::nullopt,begin.grant->serial));
        CHECK(machine.View().photo_corrected_wanted.has_value());
        says(machine,"a corrected position waits");
        CHECK(event_of(machine)==LivePhotoCorrectionWaitingText());
        auto drawn=machine;
        drawn.Committed();
        silent(drawn,"a corrected position was drawn");
        auto failed=machine;
        failed.DrawFailed("bake-failed");
        CHECK(failed.View().photo_corrected_not_drawn);
        says(failed,"a corrected position was not drawn");
        CHECK(event_of(failed)==LivePhotoCorrectionNotDrawnText()+hint);
    }
}

int main(){
    try{
        SourceCodes();
        Tilt();
        Turn();
        Mounting();
        QuarterTurnsOfA();
        Unmeasurable();
        BAgainstA();
        Estimate();
        Texts();
        StateText();
        BFromPose();
        BFromPoseOfTurnedSides();
        ConnectionTexts();
        PlacementTexts();
        HandTexts();
        StateTextFollowsMachine();
        PhotoCorrectionTexts();
        PlacementEventTexts();
        UndecidedPositionTexts();
    }catch(const std::exception& e){++failures;std::cerr<<"unexpected exception: "<<e.what()<<'\n';}
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures?1:0;
}
