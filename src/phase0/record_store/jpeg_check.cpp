#include "a0/phase0/record_store/agent_records.hpp"
#include "a0/phase0/transport_error.hpp"

#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace a0::phase0::record_store {
namespace {

using Microsoft::WRL::ComPtr;

void CheckHr(HRESULT result, std::string_view operation) {
    if (FAILED(result)) {
        throw TransportError(
            "invalid_jpeg_decode",
            std::string("WIC JPEG operation failed: ") +
                std::string(operation));
    }
}

class ComApartment final {
public:
    ComApartment() {
        const HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(result) && result != RPC_E_CHANGED_MODE) {
            CheckHr(result, "initialize COM");
        }
        owns_initialization_ = SUCCEEDED(result);
    }

    ~ComApartment() {
        if (owns_initialization_) CoUninitialize();
    }

private:
    bool owns_initialization_{};
};

} // namespace

DecodedJpegInfo FullyDecodeJpeg(
    const std::vector<unsigned char>& bytes,
    std::uint32_t expected_width,
    std::uint32_t expected_height) {
    if (bytes.empty() || bytes.size() > kMaximumJpegBytes ||
        bytes.size() > std::numeric_limits<DWORD>::max() ||
        expected_width == 0 || expected_height == 0) {
        throw TransportError(
            "invalid_jpeg_decode", "JPEG input or expected dimensions are invalid");
    }

    ComApartment apartment;
    ComPtr<IWICImagingFactory> factory;
    CheckHr(CoCreateInstance(
        CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&factory)), "create imaging factory");
    ComPtr<IWICStream> stream;
    CheckHr(factory->CreateStream(&stream), "create memory stream");
    CheckHr(stream->InitializeFromMemory(
        const_cast<BYTE*>(reinterpret_cast<const BYTE*>(bytes.data())),
        static_cast<DWORD>(bytes.size())), "initialize memory stream");

    ComPtr<IWICBitmapDecoder> decoder;
    CheckHr(factory->CreateDecoderFromStream(
        stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder),
        "create JPEG decoder");
    GUID container{};
    CheckHr(decoder->GetContainerFormat(&container), "read container format");
    if (container != GUID_ContainerFormatJpeg) {
        throw TransportError(
            "invalid_jpeg_decode", "decoded image container is not JPEG");
    }
    UINT frame_count = 0;
    CheckHr(decoder->GetFrameCount(&frame_count), "read frame count");
    if (frame_count != 1) {
        throw TransportError(
            "invalid_jpeg_decode", "JPEG must contain exactly one frame");
    }
    ComPtr<IWICBitmapFrameDecode> frame;
    CheckHr(decoder->GetFrame(0, &frame), "open JPEG frame");
    UINT width = 0;
    UINT height = 0;
    CheckHr(frame->GetSize(&width, &height), "read JPEG dimensions");
    if (width != expected_width || height != expected_height) {
        throw TransportError(
            "jpeg_dimensions_mismatch",
            "decoded JPEG dimensions do not match the approved profile");
    }

    ComPtr<IWICFormatConverter> converter;
    CheckHr(factory->CreateFormatConverter(&converter),
        "create pixel converter");
    CheckHr(converter->Initialize(
        frame.Get(), GUID_WICPixelFormat24bppBGR,
        WICBitmapDitherTypeNone, nullptr, 0.0,
        WICBitmapPaletteTypeCustom), "initialize pixel converter");
    constexpr UINT bytes_per_pixel = 3;
    if (width > std::numeric_limits<UINT>::max() / bytes_per_pixel) {
        throw TransportError(
            "invalid_jpeg_decode", "decoded JPEG row is too large");
    }
    const UINT stride = width * bytes_per_pixel;
    constexpr UINT rows_per_chunk = 32;
    if (stride > std::numeric_limits<UINT>::max() / rows_per_chunk) {
        throw TransportError(
            "invalid_jpeg_decode", "decoded JPEG chunk is too large");
    }
    std::vector<unsigned char> pixels(
        static_cast<std::size_t>(stride) * rows_per_chunk);
    for (UINT top = 0; top < height;) {
        const UINT rows = std::min(rows_per_chunk, height - top);
        WICRect rect{
            0, static_cast<INT>(top), static_cast<INT>(width),
            static_cast<INT>(rows)};
        CheckHr(converter->CopyPixels(
            &rect, stride, stride * rows, pixels.data()),
            "decode JPEG pixels");
        top += rows;
    }
    return {width, height};
}

bool IsValidJpeg(const std::vector<unsigned char>& bytes) {
    return bytes.size() >= 4 && bytes[0] == 0xFF && bytes[1] == 0xD8 && bytes[bytes.size() - 2] == 0xFF && bytes.back() == 0xD9;
}

} // namespace a0::phase0::record_store
