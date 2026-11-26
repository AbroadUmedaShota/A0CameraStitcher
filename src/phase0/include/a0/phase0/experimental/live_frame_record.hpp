#pragma once
// Live View frame record of a pair capture (#309, ADR-0036 decision 1 items 2 and 4): the last decoded Live View frame that the
// development preview already holds for each body when the pair capture is pressed, written next to that capture's originals so that the
// correspondence between a Live View pixel and a captured pixel can be measured on a desk.
//
// Measurement data only. The frames are not originals and not an input of the composite, the estimate, the confirmed position or a
// profile; nothing in the application reads them back. No camera command is sent: the frames are copied from memory and written after
// both originals are saved. A failed write never fails the capture. Logs and the record carry camera aliases only: no path, no
// device identifier.
//
// Built only with A0_BUILD_WPD_LIVE_FRAME_RECORD (default OFF). The header refuses to compile without the macro, so a build without the
// option cannot reach any of it; the test binary defines the macro itself (it is not a product binary).
#if !defined(A0_ENABLE_WPD_LIVE_FRAME_RECORD)
#error "live_frame_record.hpp is only for builds with A0_BUILD_WPD_LIVE_FRAME_RECORD"
#endif
#include "a0/phase0/experimental/preview_af_point.hpp"
#include "a0/phase0/experimental/seam_crops_export.hpp"
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace a0::phase0::experimental {

inline constexpr const char* kLiveFramePairFormat="a0.dev.live-frame-pair/1";
inline const wchar_t* LiveFramesFolderName(){return L"live-frames";}
inline const wchar_t* LiveFramesRecordName(){return L"live-frames.json";}
inline std::array<std::wstring,2> LiveFrameFileNames(){return {L"CAM-A.png",L"CAM-B.png"};}

// One body's last Live View frame: the decoded pixels in stored order (not turned, not reduced), how many frames the body had delivered,
// how old the frame was when it was taken, and the header words of the frame when the body's header could be used.
struct LiveFrameSnapshot {
    std::string alias;
    a0::m2::render::BgrImage frame;
    std::uint64_t frame_count{};
    std::int64_t age_ms{};
    std::optional<D810AfHeader> header;
};
// CAM-A at index 0, CAM-B at index 1. pressed: when the pair capture was pressed (the time the frames were taken); the caller of the
// writer measures the time to the saved originals from it.
struct LiveFramePairSnapshot {
    std::array<LiveFrameSnapshot,2> cameras;
    std::chrono::steady_clock::time_point pressed{};
};

struct LiveFrameRecordResult {
    bool saved{};
    std::string reason; // a short tag when not saved; empty when saved
};

namespace live_frame_record_detail {
inline bool IsToken(const std::string& text,size_t longest){
    if(text.empty() || text.size()>longest)return false;
    for(const char c:text)if(!((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='.'))return false;
    return true;
}
inline bool IsLowerHex64(const std::string& text){
    if(text.size()!=64)return false;
    for(const char c:text)if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return false;
    return true;
}
inline bool ImageUsable(const a0::m2::render::BgrImage& image){
    return image.width && image.height && image.bgr.size()==a0::m2::render::PixelCount(image.width,image.height)*3;
}
inline std::string Narrow(const std::wstring& text){return std::string(text.begin(),text.end());} // ASCII names only
inline std::string RecordText(const LiveFramePairSnapshot& snapshot,const std::array<std::string,2>& original_sha256,
    const std::optional<std::string>& condition_sha256,const std::string& orientation,std::int64_t press_to_originals_ms){
    std::ostringstream s;s.imbue(std::locale::classic());
    const auto names=LiveFrameFileNames();
    s<<"{\"format\":\""<<kLiveFramePairFormat<<"\",\"purpose\":\"measurement of the Live View to capture correspondence (#309)\","
     <<"\"notOriginal\":true,\"stitchInput\":false,\"mountOrientation\":\""<<orientation<<"\",\"conditionSha256\":";
    if(condition_sha256)s<<"\""<<*condition_sha256<<"\"";else s<<"null";
    s<<",\"pressToOriginalsMs\":"<<press_to_originals_ms<<",\"cameras\":[";
    for(size_t i=0;i<2;++i){
        const auto& c=snapshot.cameras[i];
        s<<(i?",":"")<<"{\"alias\":\""<<c.alias<<"\",\"file\":\""<<Narrow(names[i])<<"\",\"width\":"<<c.frame.width<<",\"height\":"<<c.frame.height
         <<",\"orientation\":\"stored\",\"frameCount\":"<<c.frame_count<<",\"ageMsAtPress\":"<<c.age_ms<<",\"header\":";
        if(c.header)s<<"{\"liveWidth\":"<<c.header->live_width<<",\"liveHeight\":"<<c.header->live_height
                     <<",\"imageWidth\":"<<c.header->image_width<<",\"imageHeight\":"<<c.header->image_height<<"}";
        else s<<"null";
        s<<",\"originalSha256\":\""<<original_sha256[i]<<"\"}";
    }
    s<<"]}\n";
    return s.str();
}
inline bool Taken(const std::filesystem::path& path){
    std::error_code error;return std::filesystem::exists(std::filesystem::symlink_status(path,error));
}
}

// Writes `live-frames/CAM-A.png`, `CAM-B.png` and `live-frames.json` under `run_root` (the capture's private run folder, which must
// exist). Nothing is overwritten: when any of the three is already there nothing is written and the reason is "exists". The PNGs are
// lossless BGR copies of the frames; the JSON is written last through a partial file and a rename. Never throws. A write that fails
// halfway leaves the files already written (they are never removed or overwritten) and returns saved=false.
// orientation: the mount orientation name of the condition in force (a token); condition_sha256: the condition file's SHA-256 when one was loaded.
inline LiveFrameRecordResult WriteLiveFramePair(const std::filesystem::path& run_root,const LiveFramePairSnapshot& snapshot,
    const std::array<std::string,2>& original_sha256,const std::optional<std::string>& condition_sha256,const std::string& orientation,
    std::int64_t press_to_originals_ms){
    namespace fs=std::filesystem;using namespace live_frame_record_detail;
    const auto fail=[](const char* reason){return LiveFrameRecordResult{false,reason};};
    try{
        if(!IsToken(orientation,32) || press_to_originals_ms<0)return fail("invalid_input");
        if(condition_sha256 && !IsLowerHex64(*condition_sha256))return fail("invalid_input");
        for(size_t i=0;i<2;++i){
            const auto& c=snapshot.cameras[i];
            if(!IsToken(c.alias,16) || c.age_ms<0 || !IsLowerHex64(original_sha256[i]))return fail("invalid_input");
            if(!ImageUsable(c.frame))return fail("no_frame");
        }
        std::error_code error;
        if(!fs::is_directory(run_root,error))return fail("no_run_folder");
        const auto folder=run_root/LiveFramesFolderName();
        const auto names=LiveFrameFileNames();
        const std::array<fs::path,3> targets{folder/names[0],folder/names[1],folder/LiveFramesRecordName()};
        const auto status=fs::symlink_status(folder,error);
        if(fs::exists(status)){
            // A link is something there, never followed.
            if(!fs::is_directory(status) || fs::is_symlink(status))return fail("exists");
            for(const auto& target:targets){
                auto partial=target;partial+=L".partial";
                if(Taken(target) || Taken(partial))return fail("exists");
            }
        }else if(!fs::create_directory(folder,error) || error)return fail("write_failed");
        // The JSON text is made before any file is written, so a failure of it leaves nothing behind.
        const auto text=RecordText(snapshot,original_sha256,condition_sha256,orientation,press_to_originals_ms);
        WriteBgrPngNoOverwrite(targets[0],snapshot.cameras[0].frame);
        WriteBgrPngNoOverwrite(targets[1],snapshot.cameras[1].frame);
        auto partial=targets[2];partial+=L".partial";
        seam_crops_detail::WriteNewFileDurably(partial,std::vector<std::uint8_t>(text.begin(),text.end()));
        if(!MoveFileExW(partial.c_str(),targets[2].c_str(),MOVEFILE_WRITE_THROUGH)){fs::remove(partial,error);return fail("write_failed");}
        return {true,{}};
    }catch(const std::invalid_argument&){return fail("refused");}
    catch(const std::exception&){return fail("write_failed");}
    catch(...){return fail("write_failed");}
}

// The one log line of a pair capture's record. Aliases are written as A and B; no path and no identifier. `snapshot` may be absent
// (nothing was taken). Success line:
//   live_frame_record saved=2 frames=A:<n>,B:<n> age_ms=A:<n>,B:<n> press_to_originals_ms=<n> not_original=1 stitch_input=0
// Failure line: live_frame_record saved=0 reason=<tag>
inline std::string LiveFrameRecordLogLine(const LiveFrameRecordResult& result,const LiveFramePairSnapshot* snapshot,std::int64_t press_to_originals_ms){
    std::ostringstream s;s.imbue(std::locale::classic());
    if(!result.saved || !snapshot){s<<"live_frame_record saved=0 reason="<<(result.reason.empty()?"unknown":result.reason);return s.str();}
    s<<"live_frame_record saved=2 frames=A:"<<snapshot->cameras[0].frame_count<<",B:"<<snapshot->cameras[1].frame_count
     <<" age_ms=A:"<<snapshot->cameras[0].age_ms<<",B:"<<snapshot->cameras[1].age_ms
     <<" press_to_originals_ms="<<press_to_originals_ms<<" not_original=1 stitch_input=0";
    return s.str();
}

}
