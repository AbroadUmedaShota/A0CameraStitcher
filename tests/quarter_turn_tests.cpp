// Quarter turns of one placed camera (#463, quarter_turn.hpp): the counts, the turn of points, vectors and images, and that a turn of
// two quarters is today's rotation of 180 degrees. Header only; no camera, no file. Every size and position below is a value of this test.
#include "a0/m2/experimental/quarter_turn.hpp"
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace a0::m2::experimental;
namespace render=a0::m2::render;

namespace {
int checks=0,failures=0;
void Check(bool value,const char* what){++checks;if(!value){++failures;std::cerr<<"FAILED: "<<what<<'\n';}}
#define CHECK(expr) Check((expr),#expr)
template<class Call> bool Throws(Call call){
    try{call();}catch(const std::invalid_argument&){return true;}
    return false;
}
#define REJECT(expr) Check(Throws([&]{(void)(expr);}),"rejects: " #expr)

const std::array<QuarterTurns,4> kAll{QuarterTurns::Check(0),QuarterTurns::Check(1),QuarterTurns::Check(2),QuarterTurns::Check(3)};
// Odd and even sizes, wide and tall, so that a swapped width and height shows.
const std::array<std::array<std::uint32_t,2>,5> kSizes{{{7,5},{6,4},{5,8},{1,3},{4,1}}};

// A picture whose every pixel differs: the value of a channel says where it was.
render::BgrImage Picture(std::uint32_t width,std::uint32_t height){
    render::BgrImage image;image.width=width;image.height=height;image.bgr.resize(static_cast<std::size_t>(width)*height*3);
    for(std::uint32_t y=0;y<height;++y)for(std::uint32_t x=0;x<width;++x){
        const std::size_t at=(static_cast<std::size_t>(y)*width+x)*3;
        image.bgr[at]=static_cast<std::uint8_t>(x);image.bgr[at+1]=static_cast<std::uint8_t>(y);image.bgr[at+2]=static_cast<std::uint8_t>(10+x+y);
    }
    return image;
}
bool SamePixel(const render::BgrImage& a,std::uint32_t ax,std::uint32_t ay,const render::BgrImage& b,std::uint32_t bx,std::uint32_t by){
    const std::size_t i=(static_cast<std::size_t>(ay)*a.width+ax)*3,j=(static_cast<std::size_t>(by)*b.width+bx)*3;
    return a.bgr[i]==b.bgr[j] && a.bgr[i+1]==b.bgr[j+1] && a.bgr[i+2]==b.bgr[j+2];
}

void Counts(){
    for(int k=0;k<4;++k)CHECK(QuarterTurns::Check(k).Count()==k);
    REJECT(QuarterTurns::Check(-1));
    REJECT(QuarterTurns::Check(4));
    CHECK(QuarterTurns::Of(4).Count()==0 && QuarterTurns::Of(5).Count()==1 && QuarterTurns::Of(-1).Count()==3 && QuarterTurns::Of(-4).Count()==0 && QuarterTurns::Of(-6).Count()==2);
    CHECK(QuarterTurns{}.Count()==0);
    CHECK(!kAll[0].Odd() && kAll[1].Odd() && !kAll[2].Odd() && kAll[3].Odd());
    for(const auto a:kAll){
        CHECK((a+a.Inverse())==QuarterTurns::Check(0));
        for(const auto b:kAll){
            CHECK((a+b).Count()==(a.Count()+b.Count())%4);
            CHECK(((a+b)-b)==a);
        }
    }
    // The only two counts that a MountOrientation can say.
    CHECK(QuarterTurnsOf(MountOrientation::normal).Count()==0 && QuarterTurnsOf(MountOrientation::rotated_180).Count()==2);
    CHECK(MountOrientationOfTurns(kAll[0])==MountOrientation::normal && MountOrientationOfTurns(kAll[2])==MountOrientation::rotated_180);
    CHECK(!MountOrientationOfTurns(kAll[1]) && !MountOrientationOfTurns(kAll[3]));
    // The turn buttons.
    CHECK(StepOf(TurnDirection::clockwise).Count()==1 && StepOf(TurnDirection::counterclockwise).Count()==3);
    CHECK(TurnDirectionName(TurnDirection::clockwise)=="clockwise" && TurnDirectionName(TurnDirection::counterclockwise)=="counterclockwise");
    CHECK(ParseTurnDirection("clockwise")==TurnDirection::clockwise && ParseTurnDirection("counterclockwise")==TurnDirection::counterclockwise);
    CHECK(!ParseTurnDirection("") && !ParseTurnDirection("Clockwise") && !ParseTurnDirection("left") && !ParseTurnDirection("clockwise "));
}

void Sizes(){
    for(const auto& s:kSizes)for(const auto k:kAll){
        const auto size=TurnedSize(s[0],s[1],k);
        if(k.Odd())CHECK(size.width==s[1] && size.height==s[0]);else CHECK(size.width==s[0] && size.height==s[1]);
    }
}

void Points(){
    for(const auto& s:kSizes){
        const auto w=s[0],h=s[1];
        for(const auto k:kAll){
            const auto turned=TurnedSize(w,h,k);
            for(std::uint32_t y=0;y<h;++y)for(std::uint32_t x=0;x<w;++x){
                const render::Point p{static_cast<double>(x),static_cast<double>(y)};
                const auto q=TurnPoint(p,w,h,k);
                // Pixel centres go to pixel centres inside the turned size.
                CHECK(q.x>=0.0 && q.x<=static_cast<double>(turned.width)-1.0 && q.y>=0.0 && q.y<=static_cast<double>(turned.height)-1.0);
                CHECK(q.x==std::floor(q.x) && q.y==std::floor(q.y));
                const auto back=UnturnPoint(q,w,h,k);
                CHECK(back.x==p.x && back.y==p.y);
                // The matrix says the same as the function.
                const auto m=QuarterTurnPixelMatrix(w,h,k);
                CHECK(m[0]*p.x+m[1]*p.y+m[2]==q.x && m[3]*p.x+m[4]*p.y+m[5]==q.y && m[6]==0.0 && m[7]==0.0 && m[8]==1.0);
            }
            // A position outside the image is turned by the same formula and is neither clamped nor refused.
            const render::Point outside{-3.5,static_cast<double>(h)+2.25};
            const auto q=TurnPoint(outside,w,h,k);
            const auto back=UnturnPoint(q,w,h,k);
            CHECK(back.x==outside.x && back.y==outside.y);
        }
    }
    // The four formulas, written out for one size (W=7, H=5, the point (2, 1)).
    const render::Point p{2.0,1.0};
    const auto k0=TurnPoint(p,7,5,kAll[0]),k1=TurnPoint(p,7,5,kAll[1]),k2=TurnPoint(p,7,5,kAll[2]),k3=TurnPoint(p,7,5,kAll[3]);
    CHECK(k0.x==2.0 && k0.y==1.0);
    CHECK(k1.x==3.0 && k1.y==2.0);     // (H-1-y, x)
    CHECK(k2.x==4.0 && k2.y==3.0);     // (W-1-x, H-1-y)
    CHECK(k3.x==1.0 && k3.y==4.0);     // (y, W-1-x)
    // U_k after U_j is U_(k+j), where the second turn takes the size that the first one made.
    for(const auto& s:kSizes)for(const auto j:kAll)for(const auto k:kAll){
        const auto mid=TurnedSize(s[0],s[1],j);
        for(std::uint32_t y=0;y<s[1];++y)for(std::uint32_t x=0;x<s[0];++x){
            const render::Point p0{static_cast<double>(x),static_cast<double>(y)};
            const auto twice=TurnPoint(TurnPoint(p0,s[0],s[1],j),mid.width,mid.height,k);
            const auto once=TurnPoint(p0,s[0],s[1],j+k);
            CHECK(twice.x==once.x && twice.y==once.y);
        }
    }
}

void Vectors(){
    const render::Point d{3.0,-2.0};
    CHECK(TurnVector(d,kAll[0]).x==3.0 && TurnVector(d,kAll[0]).y==-2.0);
    CHECK(TurnVector(d,kAll[1]).x==2.0 && TurnVector(d,kAll[1]).y==3.0);
    CHECK(TurnVector(d,kAll[2]).x==-3.0 && TurnVector(d,kAll[2]).y==2.0);
    CHECK(TurnVector(d,kAll[3]).x==-2.0 && TurnVector(d,kAll[3]).y==-3.0);
    for(const auto k:kAll){
        const auto back=UnturnVector(TurnVector(d,k),k);
        CHECK(back.x==d.x && back.y==d.y);
    }
    // A vector is a point turned without its origin: the difference of two turned points is the turned difference.
    for(const auto k:kAll){
        const render::Point a{1.0,4.0},b{6.0,2.0};
        const auto ta=TurnPoint(a,9,7,k),tb=TurnPoint(b,9,7,k),tv=TurnVector({b.x-a.x,b.y-a.y},k);
        CHECK(tb.x-ta.x==tv.x && tb.y-ta.y==tv.y);
    }
}

void Angles(){
    for(const double degrees:{-179.5,-90.0,-0.25,0.0,0.25,45.0,90.0,179.5}){
        CHECK(TurnClockwiseDegrees(degrees,kAll[0])==degrees);
        CHECK(TurnClockwiseDegrees(degrees,kAll[1])==degrees+90.0);
        // Today's expression for rotated-180, bit for bit.
        CHECK(TurnClockwiseDegrees(degrees,kAll[2])==degrees-180.0);
        CHECK(TurnClockwiseDegrees(degrees,kAll[3])==degrees-90.0);
    }
}

void Images(){
    for(const auto& s:kSizes)for(const auto k:kAll){
        const auto original=Picture(s[0],s[1]);
        const auto turned=TurnImage(original,k);
        const auto size=TurnedSize(s[0],s[1],k);
        CHECK(turned.width==size.width && turned.height==size.height && turned.bgr.size()==static_cast<std::size_t>(size.width)*size.height*3);
        // Every pixel is where TurnPoint says.
        for(std::uint32_t y=0;y<s[1];++y)for(std::uint32_t x=0;x<s[0];++x){
            const auto q=TurnPoint({static_cast<double>(x),static_cast<double>(y)},s[0],s[1],k);
            CHECK(SamePixel(original,x,y,turned,static_cast<std::uint32_t>(q.x),static_cast<std::uint32_t>(q.y)));
        }
        // The input is not changed by the copy form, and the in-place form gives the same picture.
        CHECK(original.bgr==Picture(s[0],s[1]).bgr);
        auto in_place=original;TurnImageInPlace(in_place,k);
        CHECK(in_place.width==turned.width && in_place.height==turned.height && in_place.bgr==turned.bgr);
        auto oriented=original;OrientRenderInput(oriented,k);
        CHECK(oriented.width==turned.width && oriented.height==turned.height && oriented.bgr==turned.bgr);
        // Back to the stored order.
        const auto back=TurnImage(turned,k.Inverse());
        CHECK(back.width==original.width && back.height==original.height && back.bgr==original.bgr);
        // Four quarters are no turn at all.
        auto four=original;for(int i=0;i<4;++i)TurnImageInPlace(four,kAll[1]);
        CHECK(four.width==original.width && four.height==original.height && four.bgr==original.bgr);
    }
    // U_k after U_j is U_(k+j), on pictures.
    for(const auto& s:kSizes)for(const auto j:kAll)for(const auto k:kAll){
        const auto original=Picture(s[0],s[1]);
        const auto twice=TurnImage(TurnImage(original,j),k);
        const auto once=TurnImage(original,j+k);
        CHECK(twice.width==once.width && twice.height==once.height && twice.bgr==once.bgr);
    }
    // k=2 is today's rotation of 180 degrees: the bytes and, for a buffer of the wrong size, the refusal.
    for(const auto& s:kSizes){
        auto turned=Picture(s[0],s[1]);TurnImageInPlace(turned,kAll[2]);
        auto today=Picture(s[0],s[1]);Rotate180(today);
        CHECK(turned.width==today.width && turned.height==today.height && turned.bgr==today.bgr);
        auto by_orientation=Picture(s[0],s[1]);OrientRenderInput(by_orientation,MountOrientation::rotated_180);
        CHECK(by_orientation.bgr==today.bgr);
    }
    // k=0 looks at nothing, as OrientRenderInput does for normal: even an image that is not a picture is left as it is.
    {
        render::BgrImage broken;broken.width=5;broken.height=5;broken.bgr.assign(3,7);
        TurnImageInPlace(broken,kAll[0]);
        CHECK(broken.width==5 && broken.height==5 && broken.bgr==std::vector<std::uint8_t>(3,7));
        // An odd count refuses a buffer that is not width x height x 3.
        REJECT(TurnImageInPlace(broken,kAll[1]));
        REJECT(TurnImageInPlace(broken,kAll[3]));
        REJECT((void)TurnImage(broken,kAll[1]));
    }
}

// The counts by side (stage 2): slot 0 is the left, slot 1 the right; one MountOrientation only for equal counts of 0 or 2.
void SidesOfTurns(){
    for(const auto left:kAll)for(const auto right:kAll){
        const SideTurns turns{left,right};
        CHECK(TurnsOfSlot(turns,0)==left && TurnsOfSlot(turns,1)==right);
        REJECT(TurnsOfSlot(turns,2));
        REJECT(TurnsOfSlot(turns,static_cast<std::size_t>(-1)));
        const auto uniform=UniformMountOrientationOfTurns(turns);
        if(left==right && !left.Odd()){
            CHECK(uniform==MountOrientationOfTurns(left));
            CHECK(SideTurnsOfMount(*uniform)==turns);
        }else CHECK(!uniform);
        // Set: the counts as they are, whatever the orientation beside them; unset: the orientation for both.
        for(const auto mount:{MountOrientation::normal,MountOrientation::rotated_180}){
            CHECK(SideTurnsOr(std::optional<SideTurns>(turns),mount)==turns);
            CHECK(SideTurnsOr(std::nullopt,mount)==SideTurnsOfMount(mount));
        }
        CHECK((turns==SideTurns{left,right}) && (left==right || !(turns==SideTurns{right,left})));
    }
    CHECK(SideTurnsOfMount(MountOrientation::normal)==(SideTurns{kAll[0],kAll[0]}));
    CHECK(SideTurnsOfMount(MountOrientation::rotated_180)==(SideTurns{kAll[2],kAll[2]}));
    CHECK(SideTurns{}==(SideTurns{kAll[0],kAll[0]}));
    REJECT(SideTurnsOfMount(static_cast<MountOrientation>(7)));
}
}

int main(){
    try{
        Counts();Sizes();Points();Vectors();Angles();Images();SidesOfTurns();
    }catch(const std::exception& e){++failures;std::cerr<<"unexpected exception: "<<e.what()<<'\n';}
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures?1:0;
}
