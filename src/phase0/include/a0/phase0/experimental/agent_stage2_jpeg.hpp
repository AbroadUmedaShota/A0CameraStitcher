#pragma once
#include <windows.h>
#include <objbase.h>
#include <wincodec.h>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

// The JPEG of the live C of the camera program (stage 2): the pixels of the drawn C (BGRA, as LiveFramePixels holds them) become the bytes of
// a baseline JPEG. A header of its own, with the Windows imaging component and nothing else: no file, no registry key read by this code, no
// environment variable, no library of the window or of the offline stitcher (the encoder of those is not borrowed), no library loaded by name.
// The imaging component itself is started through the COM class registration of the system (CoCreateInstance of CLSID_WICImagingFactory in the
// process), and it loads its own codecs; this code does not choose them.
//
//  - Only the JFIF application segment (APP0) is written. No Exif, no comment, no other application segment: the picture says nothing about
//    where it came from.
//  - The size of the picture is the size of C. A C that is larger than the limit of the pipe (kAgentCompositeJpegMaxDimension on a side)
//    is not encoded.
//  - The bytes are the same for the same pixels within one machine, one version of the imaging component and one run of the program (the quality
//    is one constant; the chroma subsampling and the metadata are the component's defaults, and another version of Windows may round or code
//    otherwise). They are not a hash of a picture to keep or to compare across machines.
//  - A JPEG of more than kAgentCompositeJpegMaxBytes is not returned: the answer says bytes_over_limit and how large it came out to be. No
//    smaller version is tried and the quality is not lowered.
//  - Every way to fail is a status of the result with a fixed code; no HRESULT, no message of the system and no exception leaves the function.
//
// The function needs the thread to have COM; if it has none, the function makes it for the call (and leaves it as it found it). The program
// links ole32 and windowscodecs.
namespace a0::phase0::experimental {

// The longest side of C that is encoded, and the most bytes of a JPEG that is returned (the limits of the pipe agreement).
inline constexpr std::uint32_t kAgentCompositeJpegMaxDimension = 1024;
inline constexpr std::size_t kAgentCompositeJpegMaxBytes = 256 * 1024;
// The quality of the encoder, from 0 to 1 (the property ImageQuality of the imaging component's JPEG encoder). The one place that says it.
inline constexpr float kAgentCompositeJpegQuality = 0.85f;

enum class AgentCompositeJpegStatus {
    ok,
    no_pixels,             // a size of 0, or no pixels given
    pixels_short,          // fewer bytes than width * height * 4
    dimension_over_limit,  // a side of more than kAgentCompositeJpegMaxDimension
    encoder_unavailable,   // COM or the imaging component could not be started
    encode_failed,         // the encoder refused the picture or the bytes could not be taken from it
    bytes_over_limit       // the JPEG is larger than kAgentCompositeJpegMaxBytes (encoded_bytes says by how much)
};

struct AgentCompositeJpegResult {
    AgentCompositeJpegStatus status{AgentCompositeJpegStatus::no_pixels};
    std::vector<std::uint8_t> jpeg;   // only with status ok
    std::uint32_t width{}, height{};  // of the pixels that were given
    std::size_t encoded_bytes{};      // the size of the JPEG that the encoder made, also with bytes_over_limit; 0 when none was made
};

[[nodiscard]] inline std::string_view AgentCompositeJpegStatusCode(AgentCompositeJpegStatus status) {
    switch (status) {
    case AgentCompositeJpegStatus::ok: return "ok";
    case AgentCompositeJpegStatus::no_pixels: return "no-pixels";
    case AgentCompositeJpegStatus::pixels_short: return "pixels-short";
    case AgentCompositeJpegStatus::dimension_over_limit: return "dimension-over-limit";
    case AgentCompositeJpegStatus::encoder_unavailable: return "encoder-unavailable";
    case AgentCompositeJpegStatus::encode_failed: return "encode-failed";
    case AgentCompositeJpegStatus::bytes_over_limit: return "bytes-over-limit";
    }
    return "unknown";
}

namespace agent_stage2_jpeg_detail {

// One reference to a COM object, released at the end of the scope.
template<class T>
class Ref {
public:
    Ref() = default;
    Ref(const Ref&) = delete;
    Ref& operator=(const Ref&) = delete;
    ~Ref() { if (pointer_) pointer_->Release(); }
    T** Put() { return &pointer_; }
    [[nodiscard]] T* Get() const { return pointer_; }
    T* operator->() const { return pointer_; }
private:
    T* pointer_{};
};

// COM on the calling thread for the length of a call: started when the thread has none, kept as it is when it has one (of either
// threading model), and finished only if this started it.
class ComScope {
public:
    ComScope() {
        const HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (result == S_OK || result == S_FALSE) { usable_ = true; started_ = true; }
        else if (result == RPC_E_CHANGED_MODE) usable_ = true;
    }
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;
    ~ComScope() { if (started_) CoUninitialize(); }
    [[nodiscard]] bool Usable() const { return usable_; }
private:
    bool usable_{false}, started_{false};
};

// Fills `result` and returns its status. Throws what the standard library throws; the caller catches it.
inline AgentCompositeJpegStatus EncodeInto(std::uint32_t width, std::uint32_t height, const std::uint8_t* bgra, AgentCompositeJpegResult& result) {
    ComScope com;
    if (!com.Usable()) return AgentCompositeJpegStatus::encoder_unavailable;

    Ref<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.Put()))))
        return AgentCompositeJpegStatus::encoder_unavailable;
    Ref<IStream> stream;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, stream.Put()))) return AgentCompositeJpegStatus::encode_failed;
    Ref<IWICBitmapEncoder> encoder;
    if (FAILED(factory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, encoder.Put()))) return AgentCompositeJpegStatus::encoder_unavailable;
    if (FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return AgentCompositeJpegStatus::encode_failed;
    Ref<IWICBitmapFrameEncode> frame;
    Ref<IPropertyBag2> properties;
    if (FAILED(encoder->CreateNewFrame(frame.Put(), properties.Put()))) return AgentCompositeJpegStatus::encode_failed;

    PROPBAG2 option{};
    option.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
    VARIANT quality{};
    quality.vt = VT_R4;
    quality.fltVal = kAgentCompositeJpegQuality;
    if (FAILED(properties->Write(1, &option, &quality))) return AgentCompositeJpegStatus::encode_failed;
    if (FAILED(frame->Initialize(properties.Get()))) return AgentCompositeJpegStatus::encode_failed;
    if (FAILED(frame->SetSize(width, height))) return AgentCompositeJpegStatus::encode_failed;
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    if (FAILED(frame->SetPixelFormat(&format)) || format != GUID_WICPixelFormat24bppBGR) return AgentCompositeJpegStatus::encode_failed;

    // The alpha channel is dropped: C is drawn opaque.
    const std::size_t stride = static_cast<std::size_t>(width) * 3;
    std::vector<std::uint8_t> rows(stride * height);
    for (std::size_t y = 0; y < height; ++y) {
        const std::uint8_t* from = bgra + y * static_cast<std::size_t>(width) * 4;
        std::uint8_t* to = rows.data() + y * stride;
        for (std::size_t x = 0; x < width; ++x) {
            to[x * 3 + 0] = from[x * 4 + 0];
            to[x * 3 + 1] = from[x * 4 + 1];
            to[x * 3 + 2] = from[x * 4 + 2];
        }
    }
    if (FAILED(frame->WritePixels(height, static_cast<UINT>(stride), static_cast<UINT>(rows.size()), rows.data())))
        return AgentCompositeJpegStatus::encode_failed;
    if (FAILED(frame->Commit()) || FAILED(encoder->Commit())) return AgentCompositeJpegStatus::encode_failed;

    HGLOBAL memory{};
    STATSTG statistics{};
    if (FAILED(GetHGlobalFromStream(stream.Get(), &memory)) || !memory || FAILED(stream->Stat(&statistics, STATFLAG_NONAME)))
        return AgentCompositeJpegStatus::encode_failed;
    const unsigned long long size = statistics.cbSize.QuadPart;
    result.encoded_bytes = static_cast<std::size_t>(size);
    if (size == 0) return AgentCompositeJpegStatus::encode_failed;
    if (size > kAgentCompositeJpegMaxBytes) return AgentCompositeJpegStatus::bytes_over_limit;
    const void* bytes = GlobalLock(memory);
    if (!bytes) return AgentCompositeJpegStatus::encode_failed;
    result.jpeg.assign(static_cast<const std::uint8_t*>(bytes), static_cast<const std::uint8_t*>(bytes) + static_cast<std::size_t>(size));
    GlobalUnlock(memory);
    return AgentCompositeJpegStatus::ok;
}

}  // namespace agent_stage2_jpeg_detail

// The JPEG of `byte_count` bytes of BGRA pixels, `width` x `height`, rows one after the other with no padding.
[[nodiscard]] inline AgentCompositeJpegResult EncodeAgentCompositeJpeg(std::uint32_t width, std::uint32_t height, const std::uint8_t* bgra,
    std::size_t byte_count) {
    AgentCompositeJpegResult result;
    result.width = width;
    result.height = height;
    if (width == 0 || height == 0 || !bgra) { result.status = AgentCompositeJpegStatus::no_pixels; return result; }
    if (width > kAgentCompositeJpegMaxDimension || height > kAgentCompositeJpegMaxDimension) {
        result.status = AgentCompositeJpegStatus::dimension_over_limit;
        return result;
    }
    if (static_cast<unsigned long long>(byte_count) < static_cast<unsigned long long>(width) * height * 4) {
        result.status = AgentCompositeJpegStatus::pixels_short;
        return result;
    }
    try {
        result.status = agent_stage2_jpeg_detail::EncodeInto(width, height, bgra, result);
    } catch (...) {
        result.status = AgentCompositeJpegStatus::encode_failed;
    }
    if (result.status != AgentCompositeJpegStatus::ok) result.jpeg.clear();
    return result;
}

// Any frame with width, height and bytes in the layout of LiveFramePixels (live_composite_frame.hpp).
template<class Frame>
[[nodiscard]] AgentCompositeJpegResult EncodeAgentCompositeJpeg(const Frame& frame) {
    return EncodeAgentCompositeJpeg(static_cast<std::uint32_t>(frame.width), static_cast<std::uint32_t>(frame.height), frame.bytes.data(), frame.bytes.size());
}

// The form of the boundary that the lane of C is given (a function from the pixels to the bytes of a JPEG): empty when there is no JPEG.
template<class Frame>
[[nodiscard]] std::vector<std::uint8_t> AgentCompositeJpeg(const Frame& frame) {
    AgentCompositeJpegResult result = EncodeAgentCompositeJpeg(frame);
    if (result.status != AgentCompositeJpegStatus::ok) return {};
    return std::move(result.jpeg);
}

// The encoder that the camera program gives the lane of C and the preview of the result screen: AgentCompositeJpeg, with COM started once on
// each calling thread at that thread's first picture and kept until that thread ends, instead of started and finished for every picture. It
// is called from two kinds of thread: the lane's thread, and the thread that draws a preview of the result (a thread of std::async; the
// session's result_preview_encoder). The name says only the first. A thread that already has COM keeps it as it is.
template<class Frame>
[[nodiscard]] std::vector<std::uint8_t> AgentCompositeJpegOnLaneThread(const Frame& frame) {
    thread_local const agent_stage2_jpeg_detail::ComScope lane_com;
    return AgentCompositeJpeg(frame);
}

}  // namespace a0::phase0::experimental
