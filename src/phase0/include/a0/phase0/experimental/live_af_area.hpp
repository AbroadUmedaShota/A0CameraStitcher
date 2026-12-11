#pragma once
// AF frame of the Live View (#426): what the frame header says about it, whether that can be used, where a
// click or a picture pixel lies in the header's coordinate space, the rectangles to draw, what one camera
// keeps about it, and the sentences that say so. Nothing here sends a command, owns a window or a device,
// or builds a request; the flow of one move and its sentences are in live_af_area_operation.hpp.
//
// The development preview and the camera agent read the same parts, so this header holds no conditional
// compilation and names nothing of a window.
//
// Public source: digiCamControl NikonD600Base.GetAdditionalLiveViewData (D810
// ancestor), fixed commit in third_party/PTP_PROTOCOL_REFERENCES.md. The words
// are signed big-endian (BaseMTPCamera.ToInt16), at the same offsets as the
// level words in d810_preview.hpp. Whether a D810 fills them as that driver
// expects is not established (unverified): every value is validated, and anything
// that does not fit is treated as unknown rather than drawn.
#include "a0/phase0/experimental/d810_live_frame.hpp"
#include <algorithm>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>

namespace a0::phase0::experimental {
// Words of the frame header that describe the AF frame. The image size is the
// coordinate space of the frame centre; it is not the JPEG size.
struct D810AfHeader {
    int live_width{},live_height{};   // offsets 8, 10
    int image_width{},image_height{}; // offsets 12, 14
    int frame_width{},frame_height{}; // offsets 24, 26: size of the AF frame
    int center_x{},center_y{};        // offsets 28, 30: centre of the AF frame
    unsigned focus_mark{};            // byte 48; the public driver reads "!= 1" as focused
    unsigned orientation_byte{};      // byte 37; logged only
    bool operator==(const D810AfHeader&) const = default;
    // The body's own report. Not an optical focus decision.
    [[nodiscard]] bool FocusReported() const { return focus_mark != 1; }
};
inline constexpr int D810AfMaxExtent=0x7fff; // the words are signed 16 bit
// Raw words, only when the payload has the D810 envelope. Validity is separate.
inline std::optional<D810AfHeader> D810PreviewAfWords(std::span<const unsigned char> payload){
    try{D810PreviewJpeg(payload);}catch(const std::runtime_error&){return {};}
    const auto word=[&](size_t offset){
        const int value=(static_cast<int>(payload[offset])<<8)|payload[offset+1];
        return value>=32768?value-65536:value;
    };
    D810AfHeader header;
    header.live_width=word(8);header.live_height=word(10);
    header.image_width=word(12);header.image_height=word(14);
    header.frame_width=word(24);header.frame_height=word(26);
    header.center_x=word(28);header.center_y=word(30);
    header.focus_mark=payload[48];header.orientation_byte=payload[37];
    return header;
}
enum class D810AfReject { None, ImageSize, AspectMismatch, FrameSize, Center };
inline const char* D810AfRejectName(D810AfReject reason){
    switch(reason){
    case D810AfReject::None:return "none";
    case D810AfReject::ImageSize:return "image_size";
    case D810AfReject::AspectMismatch:return "aspect_mismatch";
    case D810AfReject::FrameSize:return "frame_size";
    case D810AfReject::Center:return "center";
    }
    return "unknown";
}
// The aspect ratio of the header's image size may differ from the JPEG's by at
// most 2 percent; the live size words are not part of the geometry and are not
// judged. A frame larger than the image, or a centre outside it, is unknown.
inline D810AfReject ValidateD810AfHeader(const D810AfHeader& header,unsigned jpeg_width,unsigned jpeg_height){
    if(header.image_width<1 || header.image_height<1 || header.image_width>D810AfMaxExtent || header.image_height>D810AfMaxExtent)
        return D810AfReject::ImageSize;
    if(!jpeg_width || !jpeg_height)return D810AfReject::ImageSize;
    const std::int64_t left=static_cast<std::int64_t>(header.image_width)*jpeg_height;
    const std::int64_t right=static_cast<std::int64_t>(jpeg_width)*header.image_height;
    if((left>right?left-right:right-left)*50>right)return D810AfReject::AspectMismatch;
    if(header.frame_width<1 || header.frame_height<1 || header.frame_width>header.image_width || header.frame_height>header.image_height)
        return D810AfReject::FrameSize;
    if(header.center_x<0 || header.center_y<0 || header.center_x>=header.image_width || header.center_y>=header.image_height)
        return D810AfReject::Center;
    return D810AfReject::None;
}
// A header that can be drawn and used as a coordinate space, or nothing.
inline std::optional<D810AfHeader> D810PreviewAfFrame(std::span<const unsigned char> payload,unsigned jpeg_width,unsigned jpeg_height,D810AfReject* reason=nullptr){
    const auto words=D810PreviewAfWords(payload);
    const auto verdict=words?ValidateD810AfHeader(*words,jpeg_width,jpeg_height):D810AfReject::ImageSize;
    if(reason)*reason=verdict;
    if(!words || verdict!=D810AfReject::None)return {};
    return words;
}

// One AF frame position, in the coordinate space of the frame header. The size of that space travels with
// the position, so the worker can refuse it when the header changed after the click.
struct LiveAfPoint {
    std::uint16_t x{},y{},width{},height{};
    [[nodiscard]] bool Plausible()const{return width>=1 && height>=1 && width<=0x7fff && height<=0x7fff && x<width && y<height;}
    bool operator==(const LiveAfPoint&)const=default;
};

// A rectangle in the pixels of the picture it is laid on: the display pixels of a window, or the pixels of
// the JPEG itself.
struct LiveAfRect {int left{},top{},width{},height{};};
// Where the header's frame lies inside the picture drawn into `picture`.
// Same space as the click conversion below: header image size -> picture.
inline std::optional<LiveAfRect> LiveAfFrameInRect(const D810AfHeader& header,const LiveAfRect& picture){
    if(picture.width<=0 || picture.height<=0 || header.image_width<1 || header.image_height<1)return {};
    const auto scale_x=[&](double value){return picture.left+static_cast<int>(std::lround(value*picture.width/header.image_width));};
    const auto scale_y=[&](double value){return picture.top+static_cast<int>(std::lround(value*picture.height/header.image_height));};
    const double half_w=header.frame_width/2.0,half_h=header.frame_height/2.0;
    const int left=scale_x(header.center_x-half_w),right=scale_x(header.center_x+half_w);
    const int top=scale_y(header.center_y-half_h),bottom=scale_y(header.center_y+half_h);
    return LiveAfRect{left,top,std::max(1,right-left),std::max(1,bottom-top)};
}

using LiveAfClock=std::chrono::steady_clock;
inline constexpr auto LiveAfBoundsMaxAge=std::chrono::seconds(2);

// The coordinate space of the latest usable frame header, with the time it was read.
struct LiveAfBounds {unsigned width{},height{};LiveAfClock::time_point at{};};
inline std::optional<LiveAfBounds> LiveAfBoundsFrom(const std::optional<D810AfHeader>& frame,LiveAfClock::time_point at){
    if(!frame)return {};
    return LiveAfBounds{static_cast<unsigned>(std::max(0,frame->image_width)),static_cast<unsigned>(std::max(0,frame->image_height)),at};
}
// Missing, zero, wider than a signed 16 bit word, older than two seconds or from the future: unusable.
inline bool LiveAfBoundsUsable(const std::optional<LiveAfBounds>& bounds,LiveAfClock::time_point now){
    return bounds && bounds->width>=1 && bounds->height>=1 && bounds->width<=static_cast<unsigned>(D810AfMaxExtent) &&
        bounds->height<=static_cast<unsigned>(D810AfMaxExtent) && now>=bounds->at && now-bounds->at<LiveAfBoundsMaxAge;
}

// Diagnostic log throttle: the first frame, a change (at most once a second)
// and a heartbeat every five seconds. The values are on-screen coordinates of
// the body's own frame, not identifiers.
class LiveAfLogThrottle final {
public:
    using Clock=std::chrono::steady_clock;
    bool ShouldLog(const std::optional<D810AfHeader>& words,D810AfReject verdict,Clock::time_point now){
        const bool same=started_ && words==last_words_ && verdict==last_verdict_;
        if(started_){
            const auto elapsed=now-last_log_;
            if(same ? elapsed<std::chrono::seconds(5) : elapsed<std::chrono::seconds(1))return false;
        }
        started_=true;last_words_=words;last_verdict_=verdict;last_log_=now;return true;
    }
private:
    bool started_{};std::optional<D810AfHeader> last_words_;D810AfReject last_verdict_{};Clock::time_point last_log_{};
};
// The position the operator last asked for, in the header's space, for the red outline.
struct LiveAfMark {unsigned x{},y{},width{},height{};std::chrono::steady_clock::time_point at{};};
// What one camera knows about its AF frame. The owner guards it with its own
// mutex, except `log`, which only the frame-reading worker touches.
struct LiveAfState {
    std::optional<D810AfHeader> frame;           // usable header of the latest frame, else unknown
    std::chrono::steady_clock::time_point frame_at{};
    D810AfReject reject{D810AfReject::ImageSize}; // why `frame` is unknown
    std::optional<LiveAfMark> request;           // the last accepted click
    LiveAfLogThrottle log;
};
inline std::string DescribeD810AfWords(const std::optional<D810AfHeader>& words,D810AfReject verdict){
    if(!words)return "af_header_words=unavailable";
    const auto& h=*words;
    return "af_header_words live="+std::to_string(h.live_width)+"x"+std::to_string(h.live_height)+
        " image="+std::to_string(h.image_width)+"x"+std::to_string(h.image_height)+
        " frame="+std::to_string(h.frame_width)+"x"+std::to_string(h.frame_height)+
        " center="+std::to_string(h.center_x)+","+std::to_string(h.center_y)+
        " mark="+std::to_string(h.focus_mark)+" orientation_byte="+std::to_string(h.orientation_byte)+
        " usable="+(verdict==D810AfReject::None?"1":"0")+" reject="+D810AfRejectName(verdict)+" commands_sent=0";
}

// A click on the picture drawn into `picture`, as a point in the header's space. The picture is the
// part of the pane that shows the camera's frame: a click on the margin is not a point. The point is
// the centre of the frame, so it is moved inside by half the frame size; the frame then lies wholly
// in the image. The header must already be usable (D810PreviewAfFrame).
inline std::optional<LiveAfPoint> LiveAfPointFromClick(const LiveAfRect& picture,int click_x,int click_y,const D810AfHeader& header){
    if(picture.width<=0 || picture.height<=0 || header.image_width<1 || header.image_height<1 ||
        header.image_width>D810AfMaxExtent || header.image_height>D810AfMaxExtent)return {};
    // The far edge is summed in 64 bit: a picture near the largest coordinate must not overflow an int.
    if(click_x<picture.left || click_x>=static_cast<std::int64_t>(picture.left)+picture.width ||
        click_y<picture.top || click_y>=static_cast<std::int64_t>(picture.top)+picture.height)return {};
    // The middle of the clicked display pixel, in header units.
    const auto convert=[](std::int64_t offset,std::int64_t display,std::int64_t space){return ((2*offset+1)*space)/(2*display);};
    std::int64_t x=convert(click_x-picture.left,picture.width,header.image_width);
    std::int64_t y=convert(click_y-picture.top,picture.height,header.image_height);
    const std::int64_t low_x=header.frame_width/2,high_x=header.image_width-(header.frame_width-header.frame_width/2);
    const std::int64_t low_y=header.frame_height/2,high_y=header.image_height-(header.frame_height-header.frame_height/2);
    if(low_x>high_x || low_y>high_y)return {};
    x=std::clamp(x,low_x,high_x);y=std::clamp(y,low_y,high_y);
    LiveAfPoint request{static_cast<std::uint16_t>(x),static_cast<std::uint16_t>(y),
        static_cast<std::uint16_t>(header.image_width),static_cast<std::uint16_t>(header.image_height)};
    if(!request.Plausible())return {};
    return request;
}

// The pictures of the operator screen are laid out in the pixels of the JPEG itself, so a click arrives as a
// JPEG pixel and a rectangle goes back as JPEG pixels. The three functions below are the steps of that path;
// the development preview, whose pictures are shown at another size, takes the same two steps for a click on
// its picture, so that the same click gives the same point on both screens.
struct LiveAfPixel {int x{},y{};};
// The JPEG pixel that holds the middle of the display pixel (click_x, click_y) of the picture drawn into
// `picture`, or nothing for a click outside it.
inline std::optional<LiveAfPixel> LiveAfJpegPixelFromDisplay(const LiveAfRect& picture,int click_x,int click_y,unsigned jpeg_width,unsigned jpeg_height){
    if(picture.width<=0 || picture.height<=0 || !jpeg_width || !jpeg_height || jpeg_width>static_cast<unsigned>(INT_MAX) || jpeg_height>static_cast<unsigned>(INT_MAX))return {};
    if(click_x<picture.left || click_x>=static_cast<std::int64_t>(picture.left)+picture.width ||
        click_y<picture.top || click_y>=static_cast<std::int64_t>(picture.top)+picture.height)return {};
    const auto convert=[](std::int64_t offset,std::int64_t display,std::int64_t space){return ((2*offset+1)*space)/(2*display);};
    return LiveAfPixel{static_cast<int>(convert(click_x-picture.left,picture.width,jpeg_width)),
        static_cast<int>(convert(click_y-picture.top,picture.height,jpeg_height))};
}
// A pixel of the JPEG, as a point in the header's space (the same conversion as a click on a picture that is
// drawn at the JPEG's own size).
inline std::optional<LiveAfPoint> LiveAfPointFromJpegPixel(unsigned jpeg_width,unsigned jpeg_height,int pixel_x,int pixel_y,const D810AfHeader& header){
    if(!jpeg_width || !jpeg_height || jpeg_width>static_cast<unsigned>(INT_MAX) || jpeg_height>static_cast<unsigned>(INT_MAX))return {};
    return LiveAfPointFromClick(LiveAfRect{0,0,static_cast<int>(jpeg_width),static_cast<int>(jpeg_height)},pixel_x,pixel_y,header);
}
// Where the header's frame lies in the JPEG, in JPEG pixels.
inline std::optional<LiveAfRect> LiveAfFrameInJpeg(const D810AfHeader& header,unsigned jpeg_width,unsigned jpeg_height){
    if(!jpeg_width || !jpeg_height || jpeg_width>static_cast<unsigned>(INT_MAX) || jpeg_height>static_cast<unsigned>(INT_MAX))return {};
    return LiveAfFrameInRect(header,LiveAfRect{0,0,static_cast<int>(jpeg_width),static_cast<int>(jpeg_height)});
}

// ---------------------------------------------------------------------------------------------
// Sentences. The development window and the operator screen say the same words.
// ---------------------------------------------------------------------------------------------
// The red outline is shown for this long, so that the move can be compared with the green frame the body
// reports afterwards.
inline constexpr auto LiveAfRequestShown=std::chrono::seconds(10);
// The request is shown only while the header it was made in is still the current one.
inline bool LiveAfRequestVisible(const LiveAfState& state,std::chrono::steady_clock::time_point now){
    if(!state.frame || !state.request)return false;
    const auto& mark=*state.request;
    return now>=mark.at && now-mark.at<LiveAfRequestShown && mark.width==static_cast<unsigned>(state.frame->image_width) &&
        mark.height==static_cast<unsigned>(state.frame->image_height);
}
inline const wchar_t* LiveAfRejectText(D810AfReject reason){
    switch(reason){
    case D810AfReject::ImageSize:return L"画像サイズ";
    case D810AfReject::AspectMismatch:return L"縦横比がJPEGと合わない";
    case D810AfReject::FrameSize:return L"枠の大きさ";
    case D810AfReject::Center:return L"枠の位置";
    case D810AfReject::None:break;
    }
    return L"";
}
// The line under the picture. The caller holds whatever guards `state`.
inline std::wstring LiveAfStatusText(const LiveAfState& state,std::chrono::steady_clock::time_point now){
    if(!state.frame){
        if(state.frame_at==std::chrono::steady_clock::time_point{})return L"AF枠: 未取得";
        return std::wstring(L"AF枠: 不明（")+LiveAfRejectText(state.reject)+L"が使えません）";
    }
    const auto& f=*state.frame;
    return L"AF枠（本体の報告）: 中心 "+std::to_wstring(f.center_x)+L","+std::to_wstring(f.center_y)+
        L" / 枠 "+std::to_wstring(f.frame_width)+L"x"+std::to_wstring(f.frame_height)+
        L" / 合焦の印: "+(f.FocusReported()?L"あり":L"なし")+L"（本体の報告）"+
        (LiveAfRequestVisible(state,now)?L" / 要求 "+std::to_wstring(state.request->x)+L","+std::to_wstring(state.request->y):L"");
}
// While the move runs.
inline std::wstring LiveAfRunningText(){return L"AF枠を移動しています…";}
// A click was queued.
inline std::wstring LiveAfAcceptedText(){return L"AF枠の移動を受け付けました…";}
// A click on a picture whose header is not usable.
inline std::wstring LiveAfHeaderUnknownText(){return L"AF枠の位置が不明なため、枠は動かしません";}

// ---------------------------------------------------------------------------------------------
// The sentences of the one frame that moves both AF frames from a point of the merged picture (#442). `second` is the camera drawn at the
// right; a sentence never names a camera alias (the pipe does not allow it on this part of the answer).
// ---------------------------------------------------------------------------------------------
// The place is not in this camera's picture; the frame goes to the nearest place of the same height that it shows.
inline std::wstring LiveAfJoinedEdgeText(bool second){
    return std::wstring(L"この場所は")+(second?L"右":L"左")+L"のカメラに写っていないため、同じ高さの写っている端へ枠を置きます";
}
// The place is not in this camera's picture and no place of the same height is.
inline std::wstring LiveAfJoinedNotShownText(bool second){
    return std::wstring(L"この場所は")+(second?L"右":L"左")+L"のカメラに写っていないため、枠は動かしません";
}
// The merged picture changed (its place or its size) between the picture that was pressed and the one that is shown.
inline std::wstring LiveAfJoinedMovedText(){return L"つないだ映像の位置が変わったため、枠は動かしません。もう一度押してください";}
// The second press of a double click: AF follows the move.
inline std::wstring LiveAfJoinedFollowText(){return L"枠を動かした後に AF を 1 回送ります";}
// The second press of a double click, and the frame was not placed: nothing more is sent.
inline std::wstring LiveAfJoinedFollowNotSentText(){return L"枠が置けなかったため、AF は送りません";}
// The second press cannot be used: this Agent moves the frame only, or the first press is not there (any more).
inline std::wstring LiveAfJoinedNoFollowText(){return L"この版では、つないだ映像で動かせるのは枠だけです。AF は行いません";}
inline std::wstring LiveAfJoinedFollowLateText(){return L"AF は、枠を動かした直後のダブルクリックで行います";}
// The line of the answer's mergedHint for an Agent that takes a press on the merged picture.
inline std::wstring LiveAfJoinedHintText(bool with_focus){
    return with_focus?std::wstring(L"つないだ映像を押すと両台の AF 枠が動きます。ダブルクリックで AF も行います")
                     :std::wstring(L"つないだ映像を押すと両台の AF 枠が動きます");
}
}
