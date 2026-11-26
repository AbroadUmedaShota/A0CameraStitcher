// Contracts of the Live View frame record of a pair capture (#309 stage 1a): two frames and one JSON record written
// next to a capture's originals. Synthetic frames and temporary folders only; no camera, no window.
// The test binary defines A0_ENABLE_WPD_LIVE_FRAME_RECORD itself (it is not a product binary).
#include "a0/phase0/experimental/live_frame_record.hpp"
#include <wincodec.h>
#include <wrl/client.h>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

using namespace a0::phase0::experimental;
namespace fs=std::filesystem;
namespace {
int checks{},failures{};
void Check(bool value,const char* what){++checks;if(!value){++failures;std::cerr<<"failed: "<<what<<'\n';}}
bool Contains(const std::string& text,const std::string& part){return text.find(part)!=std::string::npos;}

a0::m2::render::BgrImage Pattern(unsigned width,unsigned height,unsigned seed){
    a0::m2::render::BgrImage image{width,height,{}};
    image.bgr.resize(static_cast<size_t>(width)*height*3);
    for(unsigned y=0;y<height;++y)for(unsigned x=0;x<width;++x)for(unsigned k=0;k<3;++k)
        image.bgr[(static_cast<size_t>(y)*width+x)*3+k]=static_cast<std::uint8_t>((x*7+y*13+k*61+seed*29+((x^y)&15)*3)&0xff);
    return image;
}
std::string ReadText(const fs::path& path){
    std::ifstream in(path,std::ios::binary);return std::string(std::istreambuf_iterator<char>(in),{});
}
// Decodes a PNG into 24-bit BGR rows (no padding).
bool DecodePng(const fs::path& path,a0::m2::render::BgrImage& out){
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> factory;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))))return false;
    ComPtr<IWICBitmapDecoder> decoder;
    if(FAILED(factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder)))return false;
    ComPtr<IWICBitmapFrameDecode> frame;if(FAILED(decoder->GetFrame(0,&frame)))return false;
    ComPtr<IWICFormatConverter> converter;if(FAILED(factory->CreateFormatConverter(&converter)))return false;
    if(FAILED(converter->Initialize(frame.Get(),GUID_WICPixelFormat24bppBGR,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)))return false;
    UINT width=0,height=0;if(FAILED(converter->GetSize(&width,&height)))return false;
    out.width=width;out.height=height;out.bgr.assign(static_cast<size_t>(width)*height*3,0);
    return SUCCEEDED(converter->CopyPixels(nullptr,width*3,static_cast<UINT>(out.bgr.size()),out.bgr.data()));
}
std::string Sha(char c){return std::string(64,c);}

LiveFramePairSnapshot MakeSnapshot(){
    LiveFramePairSnapshot snapshot;
    snapshot.cameras[0]={"CAM-A",Pattern(640,424,1),123,41,D810AfHeader{640,424,7360,4912,100,80,3000,2000,0,0}};
    snapshot.cameras[1]={"CAM-B",Pattern(320,212,2),131,58,std::nullopt};
    return snapshot;
}
size_t CountFiles(const fs::path& folder){
    size_t n=0;std::error_code error;
    if(fs::is_directory(folder,error))for(const auto& entry:fs::directory_iterator(folder,error)){(void)entry;++n;}
    return n;
}
}

int main(){
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    const auto work=fs::temp_directory_path()/("a0-live-frame-record-test-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    fs::create_directories(work);
    const std::array<std::string,2> originals{Sha('a'),Sha('b')};
    const std::optional<std::string> condition=Sha('c');
    try{
        // 1. A pair is written: the PNGs read back bit for bit, the JSON has its fields.
        const auto snapshot=MakeSnapshot();
        const auto run=work/"run-1";fs::create_directories(run);
        const auto result=WriteLiveFramePair(run,snapshot,originals,condition,"rotated-180",1100);
        Check(result.saved && result.reason.empty(),"a pair is written");
        const auto folder=run/"live-frames";
        Check(CountFiles(folder)==3,"exactly the two frames and the record are in the folder");
        Check(!fs::exists(folder/"live-frames.json.partial") && !fs::exists(folder/"CAM-A.png.partial") && !fs::exists(folder/"CAM-B.png.partial"),"no partial file is left");
        a0::m2::render::BgrImage read_a,read_b;
        Check(DecodePng(folder/"CAM-A.png",read_a) && read_a.width==640 && read_a.height==424 && read_a.bgr==snapshot.cameras[0].frame.bgr,"CAM-A reads back bit for bit");
        Check(DecodePng(folder/"CAM-B.png",read_b) && read_b.width==320 && read_b.height==212 && read_b.bgr==snapshot.cameras[1].frame.bgr,"CAM-B reads back bit for bit (its own size)");
        const auto json=ReadText(folder/"live-frames.json");
        Check(Contains(json,"\"format\":\"a0.dev.live-frame-pair/1\""),"json: format name");
        Check(Contains(json,"\"notOriginal\":true") && Contains(json,"\"stitchInput\":false"),"json: not an original, not a stitch input");
        Check(Contains(json,"(#309)"),"json: purpose names the issue");
        Check(Contains(json,"\"mountOrientation\":\"rotated-180\"") && Contains(json,"\"conditionSha256\":\""+*condition+"\""),"json: mount orientation and condition hash");
        Check(Contains(json,"\"pressToOriginalsMs\":1100"),"json: press to originals");
        Check(Contains(json,"\"alias\":\"CAM-A\"") && Contains(json,"\"file\":\"CAM-A.png\"") && Contains(json,"\"width\":640,\"height\":424") &&
            Contains(json,"\"orientation\":\"stored\"") && Contains(json,"\"frameCount\":123,\"ageMsAtPress\":41") &&
            Contains(json,"\"header\":{\"liveWidth\":640,\"liveHeight\":424,\"imageWidth\":7360,\"imageHeight\":4912}") &&
            Contains(json,"\"originalSha256\":\""+originals[0]+"\""),"json: CAM-A fields");
        Check(Contains(json,"\"alias\":\"CAM-B\"") && Contains(json,"\"file\":\"CAM-B.png\"") && Contains(json,"\"width\":320,\"height\":212") &&
            Contains(json,"\"frameCount\":131,\"ageMsAtPress\":58") && Contains(json,"\"header\":null") &&
            Contains(json,"\"originalSha256\":\""+originals[1]+"\""),"json: CAM-B fields (no usable header is null)");
        // No path, no drive, no separator: the only slash is the one of the format name.
        std::string without_format=json;
        const std::string format_name="a0.dev.live-frame-pair/1";
        for(auto at=without_format.find(format_name);at!=std::string::npos;at=without_format.find(format_name))without_format.erase(at,format_name.size());
        bool drive=false;
        for(size_t i=1;i<without_format.size();++i)if(without_format[i]==':' && ((without_format[i-1]>='A'&&without_format[i-1]<='Z')||(without_format[i-1]>='a'&&without_format[i-1]<='z')))drive=true;
        Check(without_format.find('\\')==std::string::npos && without_format.find('/')==std::string::npos && !drive,"json: no path separator and no drive");
        Check(!Contains(json,work.string()) && !Contains(json,work.filename().string()) && !Contains(json,"run-1"),"json: no folder name of the run");

        // 2. A second write does not overwrite and says why; what was written stays as it was.
        const auto before_json=ReadText(folder/"live-frames.json");
        auto other=MakeSnapshot();other.cameras[0].frame=Pattern(640,424,9);
        const auto again=WriteLiveFramePair(run,other,originals,condition,"normal",5);
        Check(!again.saved && again.reason=="exists","a second write is refused as exists");
        a0::m2::render::BgrImage reread;
        Check(DecodePng(folder/"CAM-A.png",reread) && reread.bgr==snapshot.cameras[0].frame.bgr && ReadText(folder/"live-frames.json")==before_json && CountFiles(folder)==3,"the first record is unchanged");

        // 3. A run folder that does not exist: saved=false with a tag, no exception, nothing created.
        const auto missing=work/"no-such-run";
        const auto gone=WriteLiveFramePair(missing,snapshot,originals,condition,"normal",1);
        Check(!gone.saved && gone.reason=="no_run_folder" && !fs::exists(missing),"a missing run folder returns a tag and creates nothing");
        const auto blocked=work/"run-file";{std::ofstream out(blocked,std::ios::binary);out<<"x";}
        const auto not_folder=WriteLiveFramePair(blocked,snapshot,originals,condition,"normal",1);
        Check(!not_folder.saved && not_folder.reason=="no_run_folder","a run path that is a file returns a tag");

        // 4. Input checks come before any write: nothing is created.
        const auto run_2=work/"run-2";fs::create_directories(run_2);
        auto bad_hash=WriteLiveFramePair(run_2,snapshot,{Sha('a'),std::string("zz")},condition,"normal",1);
        Check(!bad_hash.saved && bad_hash.reason=="invalid_input" && !fs::exists(run_2/"live-frames"),"a hash that is not 64 lower hex is refused");
        auto bad_condition=WriteLiveFramePair(run_2,snapshot,originals,std::optional<std::string>("C:\\x"),"normal",1);
        Check(!bad_condition.saved && bad_condition.reason=="invalid_input" && !fs::exists(run_2/"live-frames"),"a condition hash that is a path is refused");
        auto bad_orientation=WriteLiveFramePair(run_2,snapshot,originals,condition,"C:\\folder\\x",1);
        Check(!bad_orientation.saved && bad_orientation.reason=="invalid_input" && !fs::exists(run_2/"live-frames"),"an orientation that is a path is refused");
        auto bad_alias=MakeSnapshot();bad_alias.cameras[1].alias="..\\CAM-B";
        Check(WriteLiveFramePair(run_2,bad_alias,originals,condition,"normal",1).reason=="invalid_input" && !fs::exists(run_2/"live-frames"),"an alias with a separator is refused");
        auto empty_frame=MakeSnapshot();empty_frame.cameras[0].frame={};
        const auto no_frame=WriteLiveFramePair(run_2,empty_frame,originals,condition,"normal",1);
        Check(!no_frame.saved && no_frame.reason=="no_frame" && !fs::exists(run_2/"live-frames"),"an empty frame is refused as no_frame");
        auto short_frame=MakeSnapshot();short_frame.cameras[1].frame.bgr.pop_back();
        Check(WriteLiveFramePair(run_2,short_frame,originals,condition,"normal",1).reason=="no_frame" && !fs::exists(run_2/"live-frames"),"a frame whose bytes do not match its size is refused");
        Check(WriteLiveFramePair(run_2,snapshot,originals,condition,"normal",-1).reason=="invalid_input","a negative time is refused");

        // 5. No condition hash is written as null; the pair is still saved.
        const auto run_3=work/"run-3";fs::create_directories(run_3);
        const auto no_condition=WriteLiveFramePair(run_3,snapshot,originals,std::nullopt,"normal",0);
        Check(no_condition.saved && Contains(ReadText(run_3/"live-frames"/"live-frames.json"),"\"conditionSha256\":null"),"no condition is written as null");

        // 6. A leftover partial record, a file where the folder goes, and one of the three already there: refused, nothing overwritten.
        const auto run_4=work/"run-4";fs::create_directories(run_4/"live-frames");
        {std::ofstream out(run_4/"live-frames"/"live-frames.json.partial",std::ios::binary);out<<"left";}
        const auto partial=WriteLiveFramePair(run_4,snapshot,originals,condition,"normal",1);
        Check(!partial.saved && partial.reason=="exists" && CountFiles(run_4/"live-frames")==1 && ReadText(run_4/"live-frames"/"live-frames.json.partial")=="left","a leftover partial record is refused and kept");
        const auto run_5=work/"run-5";fs::create_directories(run_5);
        {std::ofstream out(run_5/"live-frames",std::ios::binary);out<<"file";}
        const auto file_there=WriteLiveFramePair(run_5,snapshot,originals,condition,"normal",1);
        Check(!file_there.saved && file_there.reason=="exists" && ReadText(run_5/"live-frames")=="file","a file in the folder's place is refused and kept");
        const auto run_6=work/"run-6";fs::create_directories(run_6/"live-frames");
        {std::ofstream out(run_6/"live-frames"/"CAM-B.png",std::ios::binary);out<<"png";}
        const auto one_taken=WriteLiveFramePair(run_6,snapshot,originals,condition,"normal",1);
        Check(!one_taken.saved && one_taken.reason=="exists" && CountFiles(run_6/"live-frames")==1,"one of the three taken: nothing is written");

        // 7. The log line: the success shape, the failure shape, no path and no identifier.
        const auto line=LiveFrameRecordLogLine(result,&snapshot,1100);
        Check(line=="live_frame_record saved=2 frames=A:123,B:131 age_ms=A:41,B:58 press_to_originals_ms=1100 not_original=1 stitch_input=0","log: success line");
        const auto failed_line=LiveFrameRecordLogLine(again,&snapshot,1100);
        Check(failed_line=="live_frame_record saved=0 reason=exists","log: failure line");
        Check(LiveFrameRecordLogLine({false,"no_frame"},nullptr,0)=="live_frame_record saved=0 reason=no_frame","log: nothing taken");
        Check(!Contains(line,"CAM-") && line.find('\\')==std::string::npos && line.find('/')==std::string::npos && !Contains(line,work.string()),"log: no path and no camera name");
    }catch(const std::exception& error){
        Check(false,"no exception escapes the writer");std::cerr<<"exception: "<<error.what()<<'\n';
    }
    std::error_code ignored;fs::remove_all(work,ignored);
    std::cout<<"live_frame_record_tests checks="<<checks<<" failures="<<failures<<'\n';
    CoUninitialize();
    return failures?1:0;
}
