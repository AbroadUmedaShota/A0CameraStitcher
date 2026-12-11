#pragma once
// The seam crops of a saved review, as an image and as PNG bytes (#418 stage 0). Nothing here makes, writes, moves or removes a file: the
// saved review is read, nothing of it is changed, no camera is touched. The part that writes the PNG into a folder is seam_crops_export.hpp.
// The target that compiles this defines NOMINMAX (the Windows header is included below without a guard, so that this file has no
// preprocessor conditional).
#include "a0/m2/experimental/seam_crops.hpp"
#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <array>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace a0::phase0::experimental {

// Size of each crop in the PNG, in composite pixels (not scaled). The crops are narrower
// where the seam is near an image edge, and shorter where the valid rows are fewer. The cell
// is the one of the seam window of the operator app (seam_crops.hpp), so that both cut the same crops.
inline constexpr std::uint32_t kSeamCropExportWidth=a0::m2::experimental::kSeamCropCellWidth,
    kSeamCropExportHeight=a0::m2::experimental::kSeamCropCellHeight,kSeamCropExportGap=a0::m2::experimental::kSeamCropCellGap;
inline constexpr std::array<std::uint8_t,3> kSeamCropExportGapBgr{32,32,32};

inline const wchar_t* SeamCropsReportName(){return L"uncalibrated-review.json";}

// The report of a result folder: the folder itself, or its `review` folder (the layout of a
// pair capture's run folder). An explicit folder only; no search for a newest one.
inline std::filesystem::path ResolveSeamCropsReport(const std::filesystem::path& folder){
    namespace fs=std::filesystem;std::error_code error;
    for(const auto& candidate:{folder/SeamCropsReportName(),folder/L"review"/SeamCropsReportName()})
        if(fs::is_regular_file(candidate,error))return candidate;
    throw std::invalid_argument("no saved review report in the folder");
}

namespace seam_crops_detail {
using Microsoft::WRL::ComPtr;
inline void Hr(HRESULT hr){if(FAILED(hr))throw std::runtime_error("image encoder failure");}
struct Apartment {
    bool initialised;
    Apartment():initialised(SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))){}
    ~Apartment(){if(initialised)CoUninitialize();}
};
// Encodes `image` as a PNG into memory, so the file is written in one piece by WriteNewFileDurably.
inline std::vector<std::uint8_t> EncodePng(const a0::m2::render::BgrImage& image){
    Apartment apartment;
    ComPtr<IStream> memory;Hr(CreateStreamOnHGlobal(nullptr,TRUE,&memory));
    ComPtr<IWICImagingFactory> factory;Hr(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)));
    ComPtr<IWICStream> stream;Hr(factory->CreateStream(&stream));Hr(stream->InitializeFromIStream(memory.Get()));
    ComPtr<IWICBitmapEncoder> encoder;Hr(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder));Hr(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache));
    ComPtr<IWICBitmapFrameEncode> frame;ComPtr<IPropertyBag2> properties;Hr(encoder->CreateNewFrame(&frame,&properties));Hr(frame->Initialize(properties.Get()));
    Hr(frame->SetSize(image.width,image.height));auto format=GUID_WICPixelFormat24bppBGR;Hr(frame->SetPixelFormat(&format));
    if(!IsEqualGUID(format,GUID_WICPixelFormat24bppBGR))throw std::runtime_error("image encoder failure");
    Hr(frame->WritePixels(image.height,image.width*3,static_cast<UINT>(image.bgr.size()),const_cast<BYTE*>(image.bgr.data())));
    Hr(frame->Commit());Hr(encoder->Commit());
    STATSTG stat{};Hr(memory->Stat(&stat,STATFLAG_NONAME));
    if(stat.cbSize.QuadPart<=0 || stat.cbSize.QuadPart>0x7fffffffLL)throw std::runtime_error("image encoder failure");
    std::vector<std::uint8_t> bytes(static_cast<size_t>(stat.cbSize.QuadPart));
    LARGE_INTEGER start{};Hr(memory->Seek(start,STREAM_SEEK_SET,nullptr));
    ULONG read=0;Hr(memory->Read(bytes.data(),static_cast<ULONG>(bytes.size()),&read));
    if(read!=bytes.size())throw std::runtime_error("image encoder failure");
    return bytes;
}
}

struct SeamCropsExported {
    a0::m2::render::BgrImage sheet;
    std::array<std::uint32_t,3> top{},seam_column{},width{};
    std::uint32_t height{};
};

// Reads the saved review of `folder` and cuts the three crops into one sheet (top, middle, bottom from the left). Nothing is written. Throws
// when the report cannot be read or has no seam column or no valid rows.
inline SeamCropsExported CutSeamCropsSheet(const std::filesystem::path& folder){
    namespace m2=a0::m2::experimental;
    const auto record=m2::LoadSavedStillReview(ResolveSeamCropsReport(folder));
    const auto image=m2::LoadStillReviewImage(record);
    const auto crops=m2::ExtractSeamCrops(record,image,kSeamCropExportWidth,kSeamCropExportHeight);
    if(!crops)throw std::invalid_argument("the saved review has no seam column or no valid rows");
    auto sheet=m2::ComposeSeamCropSheet(*crops,kSeamCropExportGap,kSeamCropExportGapBgr);
    SeamCropsExported result;result.height=crops->crop[0].image.height;
    for(size_t i=0;i<3;++i){result.top[i]=crops->crop[i].top;result.seam_column[i]=crops->crop[i].seam_column;result.width[i]=crops->crop[i].image.width;}
    result.sheet=std::move(sheet.image);
    return result;
}

// The PNG bytes of the sheet that CutSeamCropsSheet made, for a caller that hands them to its own record writer. Throws on an invalid image.
inline std::vector<std::uint8_t> EncodeSeamCropsSheetPng(const SeamCropsExported& cut){
    const auto& image=cut.sheet;
    if(!image.width || !image.height || image.bgr.size()!=a0::m2::render::PixelCount(image.width,image.height)*3)throw std::invalid_argument("invalid image");
    return seam_crops_detail::EncodePng(image);
}
}
