// Pair transaction contracts (#389, #381): both shutters precede either import,
// and the original-handling rules match the one-body-at-a-time flow. Synthetic
// WPD channels only; no camera is touched. The PC original persistence the pair
// window runs after each import (#408) is tested on a private temporary folder.
#include "wpd_still_fake.hpp"
#include "a0/phase0/experimental/wpd_still_pair.hpp"
#include "a0/phase0/experimental/still_pair_text.hpp"
#include "a0/phase0/experimental/wpd_still_persist.hpp"
#include "a0/phase0/pc_direct_capture.hpp"
#include <wincodec.h>
#include <array>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <set>
#include <thread>
using namespace a0::phase0::experimental;
namespace {
using Clock=std::chrono::steady_clock;
namespace fs=std::filesystem;
int checks{},failures{};
void Check(bool value){++checks;if(!value)++failures;}
bool Contains(const std::string& text,std::string_view part){return text.find(part)!=std::string::npos;}
// Requires a std::exception; returns its text (empty when nothing was thrown).
template<class F>std::string Rejected(F f){
    std::string what;bool rejected=false;
    try{f();}catch(const std::exception& e){rejected=true;what=e.what();}
    Check(rejected);return what;
}
// Requires a std::exception; returns its category when it is a TransportError (empty otherwise).
template<class F>std::string RejectedCategory(F f){
    std::string category;bool rejected=false;
    try{f();}catch(const a0::phase0::TransportError& e){rejected=true;category=e.Category();}catch(const std::exception&){rejected=true;}
    Check(rejected);return category;
}
// Parent of the per-run folder: A0_TEST_TMPDIR when set, else the system
// temporary folder.
fs::path TempParent(){
    char* value=nullptr;std::size_t length=0;
    if(_dupenv_s(&value,&length,"A0_TEST_TMPDIR")==0 && value!=nullptr){
        const std::string text(value);std::free(value);
        if(!text.empty())return fs::path(text);
    }
    return fs::temp_directory_path();
}
// A folder this run created. An existing folder is never reused or removed;
// only the folder created here is removed at the end.
class OwnedTempRoot {
public:
    OwnedTempRoot(){
        static unsigned sequence{};
        root_=TempParent()/("a0-wpd-still-persist-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(++sequence));
        if(!fs::create_directories(root_))throw std::runtime_error("test folder already exists; not reused");
    }
    OwnedTempRoot(const OwnedTempRoot&)=delete;
    OwnedTempRoot& operator=(const OwnedTempRoot&)=delete;
    ~OwnedTempRoot(){std::error_code ignored;fs::remove_all(root_,ignored);}
    const fs::path& Root()const{return root_;}
private:
    fs::path root_;
};
// A solid-colour JPEG encoded by WIC in memory, so it decodes in full.
std::vector<unsigned char> EncodeSolidJpeg(std::uint32_t width,std::uint32_t height,unsigned char value){
    using Microsoft::WRL::ComPtr;
    const auto check=[](HRESULT hr){if(FAILED(hr))throw std::runtime_error("test JPEG encode failed");};
    ComPtr<IWICImagingFactory> factory;check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)));
    ComPtr<IStream> stream;check(CreateStreamOnHGlobal(nullptr,TRUE,&stream));
    ComPtr<IWICBitmapEncoder> encoder;check(factory->CreateEncoder(GUID_ContainerFormatJpeg,nullptr,&encoder));
    check(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache));
    ComPtr<IWICBitmapFrameEncode> frame;ComPtr<IPropertyBag2> properties;check(encoder->CreateNewFrame(&frame,&properties));
    check(frame->Initialize(properties.Get()));check(frame->SetSize(width,height));
    WICPixelFormatGUID format=GUID_WICPixelFormat24bppBGR;check(frame->SetPixelFormat(&format));
    if(format!=GUID_WICPixelFormat24bppBGR)throw std::runtime_error("test JPEG pixel format refused");
    std::vector<BYTE> pixels(static_cast<std::size_t>(width)*height*3U,value);
    check(frame->WritePixels(height,width*3U,static_cast<UINT>(pixels.size()),pixels.data()));
    check(frame->Commit());check(encoder->Commit());
    STATSTG stat{};check(stream->Stat(&stat,STATFLAG_NONAME));
    LARGE_INTEGER start{};check(stream->Seek(start,STREAM_SEEK_SET,nullptr));
    std::vector<unsigned char> bytes(static_cast<std::size_t>(stat.cbSize.QuadPart));ULONG read{};
    check(stream->Read(bytes.data(),static_cast<ULONG>(bytes.size()),&read));
    if(read!=bytes.size())throw std::runtime_error("test JPEG read back failed");
    return bytes;
}
std::vector<unsigned char> ReadAll(const fs::path& path){
    std::ifstream stream(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>()};
}
WpdStillPayload Payload(const std::vector<unsigned char>& jpeg,std::uint32_t width,std::uint32_t height){
    return {jpeg,{static_cast<std::uint32_t>(jpeg.size()),width,height},true};
}
// Every file below `directory` (none when it does not exist).
std::vector<fs::path> FilesUnder(const fs::path& directory){
    std::vector<fs::path> files;std::error_code error;
    if(!fs::exists(directory,error))return files;
    for(const auto& entry:fs::recursive_directory_iterator(directory))if(entry.is_regular_file())files.push_back(entry.path());
    return files;
}
// #408: the window's PC original persistence for one body, on a private folder.
void PersistContracts(){
    OwnedTempRoot temp;
    const auto future=Clock::now()+std::chrono::seconds(60);
    const auto good=EncodeSolidJpeg(16,8,0x55);
    Check(a0::phase0::IsValidJpeg(good));
    const auto original_of=[](const a0::phase0::EvidenceWriter& evidence){return evidence.RunRoot()/"capture"/"CAM-A"/"original.jpg";};
    // Decodable JPEG at the reported size: saved once, hash and size match.
    // A second save for the same body is refused and leaves the first intact.
    {a0::phase0::EvidenceWriter evidence(temp.Root(),"persist-saved","test");
        const auto original=original_of(evidence);
        const auto saved=PersistVerifiedWpdStill(evidence,"CAM-A",Payload(good,16,8),future);
        Check(saved.success && !saved.closed && saved.error.empty() && saved.path==original);
        Check(fs::exists(original) && ReadAll(original)==good && !fs::exists(original.string()+".partial"));
        Check(saved.bytes==good.size() && saved.sha256==a0::phase0::Sha256Hex(good) && saved.sha256.size()==64);
        const auto other=EncodeSolidJpeg(16,8,0xaa);Check(other!=good);
        const auto what=Rejected([&]{(void)PersistVerifiedWpdStill(evidence,"CAM-A",Payload(other,16,8),future);});
        Check(Contains(what,"overwrite") && ReadAll(original)==good);}
    // Markers only, not a decodable image: refused before anything is written.
    {a0::phase0::EvidenceWriter evidence(temp.Root(),"persist-undecodable","test");
        const std::vector<unsigned char> broken{0xff,0xd8,1,2,3,4,0xff,0xd9};Check(a0::phase0::IsValidJpeg(broken));
        Check(RejectedCategory([&]{(void)PersistVerifiedWpdStill(evidence,"CAM-A",Payload(broken,16,8),future);})=="invalid_jpeg_decode");
        Check(!fs::exists(original_of(evidence)) && FilesUnder(evidence.RunRoot()/"capture").empty());}
    // Decodable, but not the size the camera reported: refused, nothing written.
    {a0::phase0::EvidenceWriter evidence(temp.Root(),"persist-wrong-size","test");
        Check(RejectedCategory([&]{(void)PersistVerifiedWpdStill(evidence,"CAM-A",Payload(good,7360,4912),future);})=="jpeg_dimensions_mismatch");
        Check(!fs::exists(original_of(evidence)) && FilesUnder(evidence.RunRoot()/"capture").empty());}
    // No JPEG markers at all: refused by the marker check, before the decode; neither an original nor a partial is written.
    {a0::phase0::EvidenceWriter evidence(temp.Root(),"persist-no-marker","test");
        const std::vector<unsigned char> plain{1,2,3,4,5,6,7,8};Check(!a0::phase0::IsValidJpeg(plain));
        const auto what=Rejected([&]{(void)PersistVerifiedWpdStill(evidence,"CAM-A",Payload(plain,16,8),future);});
        Check(Contains(what,"not a valid JPEG"));
        Check(!fs::exists(original_of(evidence)) && FilesUnder(evidence.RunRoot()/"capture").empty());}
    // Deadline reached before the save, by the clock or by a past deadline: no
    // original, no partial; the bytes are kept once in quarantine for diagnosis.
    for(bool past_deadline:{false,true}){
        a0::phase0::EvidenceWriter evidence(temp.Root(),past_deadline?"persist-past-deadline":"persist-clock-deadline","test");
        const auto deadline=past_deadline?Clock::now()-std::chrono::seconds(1):future;
        const std::function<Clock::time_point()> clock=past_deadline?std::function<Clock::time_point()>{}:[future]{return future+std::chrono::seconds(1);};
        const auto what=Rejected([&]{(void)PersistVerifiedWpdStill(evidence,"CAM-A",Payload(good,16,8),deadline,clock);});
        Check(Contains(what,"PC original persistence failed: transaction_watchdog"));
        Check(!fs::exists(original_of(evidence)) && FilesUnder(evidence.RunRoot()/"capture").empty());
        const auto kept=FilesUnder(evidence.RunRoot()/"quarantine"/"capture"/"CAM-A");
        Check(kept.size()==1 && ReadAll(kept.front())==good);
    }
    // After the session closed: before the deadline nothing changes; at or past
    // it the outcome is no longer a success and says why.
    {const auto deadline=Clock::now();const VerifiedStillOriginal saved{true,true,"original.jpg",8,std::string(64,'a'),{},false};
        auto before=saved;ApplyStillDeadline(before,deadline-std::chrono::milliseconds(1),deadline);
        Check(before.success && before.error.empty() && before.path==saved.path && before.bytes==saved.bytes && before.sha256==saved.sha256);
        auto at=saved;ApplyStillDeadline(at,deadline,deadline);
        Check(!at.success && at.error=="; transaction deadline exceeded; PC bytes retained" && at.path==saved.path && at.bytes==saved.bytes);
        auto after=saved;after.error="close failed";ApplyStillDeadline(after,deadline+std::chrono::seconds(1),deadline);
        Check(!after.success && after.error=="close failed; transaction deadline exceeded; PC bytes retained");}
}
// Test-sized completion wait. Production uses kWpdStillCompletionWaitMax.
const WpdStillCompletionWait kWait{std::chrono::milliseconds(60),std::chrono::milliseconds(2)};
const char* Name(int i){return i==0?"A":"B";}
const std::string kShutterA="A:90c0(ffffffff)",kShutterB="B:90c0(ffffffff)";
struct Lane {
    Fake fake;
    WpdStillCaptureObservation observation;
    std::vector<unsigned char> partial,saved;
    std::optional<WpdStillCaptureRun> run;
    bool persisted{},closed{};
    int collects{},rescues{};
};
// Two synthetic bodies and the step callbacks the real window supplies, kept as
// close to wpd_dual_preview_camera.hpp as an in-memory persist allows.
struct Harness {
    std::array<Lane,2> lane;
    std::vector<std::string> trace,log,events;
    std::atomic<bool> stop{};
    bool deadline_passed{};
    std::array<bool,2> blocked{};
    Clock::time_point deadline=Clock::now()+std::chrono::seconds(60);
    std::function<void()> after_prepare_b;
    std::function<void(int)> close_hook;
    WpdStillCompletionWait wait=kWait;
    Harness(){
        lane[0].fake.jpeg={0xff,0xd8,1,1,1,1,0xff,0xd9};
        lane[1].fake.jpeg={0xff,0xd8,2,2,2,2,2,2,0xff,0xd9};
        for(int i=0;i<2;++i){
            auto& fake=lane[i].fake;
            fake.tag=*Name(i);fake.trace=&trace;
            // Same rule as StillLane::Admitted: nothing after the deadline or a
            // block; a dispatched shutter keeps its import after a stop request.
            fake.admission=[this,i]{return !deadline_passed && !blocked[i] && (lane[i].fake.shutters>0 || !stop);};
        }
    }
    VerifiedStillPair Run(){
        StillPairSteps steps;
        steps.preflight=[&](int i,Clock::time_point){events.push_back(std::string("preflight:")+Name(i));return VerifiedStillPreflight{true,true,{}};};
        steps.prepare=[&](int i,Clock::time_point){
            events.push_back(std::string("open:")+Name(i));auto& l=lane[i];
            l.run.emplace(l.fake,[&l]{return l.fake.admission();},[&l](std::span<const unsigned char> bytes){l.partial.insert(l.partial.end(),bytes.begin(),bytes.end());},&l.observation,wait);
            const auto prepared=PrepareWpdStillRun(*l.run);
            if(i==1 && after_prepare_b)after_prepare_b();
            return prepared;
        };
        steps.shutter=[&](int i){
            auto outcome=SendWpdStillShutter(*lane[i].run);
            if(lane[i].fake.shutters==0)outcome.state=StillShutterState::NotSent; // As StillLane::SendShutter.
            return outcome;
        };
        steps.collect=[&](int i){
            auto& l=lane[i];++l.collects;VerifiedStillOriginal original;
            try{
                auto payload=l.run->Collect();l.saved=payload.jpeg;l.persisted=true;
                original={true,false,std::filesystem::path(std::string(Name(i))+"/original.jpg"),payload.jpeg.size(),std::string(64,i==0?'a':'b'),{}};
            }catch(const WpdStillOutOfFocus& error){original.error=error.what();original.out_of_focus=true;}
            catch(const std::exception& error){original.error=error.what();}
            return original;
        };
        steps.rescue=[&](int i){++lane[i].rescues;lane[i].run->RetainUncertainShutterCandidate();};
        steps.close=[&](int i,VerifiedStillOriginal& original){
            // As StillLane::Finish (#430): a dispatched shutter whose capture did not reach the completion
            // wait polls its notices once before the session closes.
            if(lane[i].run && lane[i].fake.shutters>0)lane[i].run->ObserveCompletionBeforeClose();
            events.push_back(std::string("close:")+Name(i));
            if(close_hook)close_hook(i);
            lane[i].closed=true;original.closed=true;
        };
        steps.log=[&](const std::string& line){log.push_back(line);};
        return CaptureStillPairShutterFirstOnce(steps,[&]{return !stop.load();},deadline);
    }
};
size_t Index(const std::vector<std::string>& trace,const std::string& entry){
    for(size_t i=0;i<trace.size();++i)if(trace[i]==entry)return i;
    return std::string::npos;
}
int Count(const std::vector<std::string>& trace,const std::string& entry){int n=0;for(const auto& e:trace)n+=e==entry;return n;}
bool IsImageOperation(const std::string& entry){return Contains(entry,":1008(") || Contains(entry,":1009(");}
bool Has(const std::vector<std::string>& events,const std::string& entry){return Index(events,entry)!=std::string::npos;}
bool HasLog(const Harness& h,std::string_view part){for(const auto& line:h.log)if(Contains(line,part))return true;return false;}
// Every command sent over either body is one of the allowlisted still
// operations, with the fixed no-AF shutter argument; never 0x9207; each shutter
// at most once (no retry).
void CheckSent(const Harness& h){
    static const std::set<std::string> allowed{"90c8","90c7","90c0(ffffffff)","1015(0000d1a2)","1015(00005004)","1015(00005003)","1015(0000d10b)","1008(0000007b)","1009(0000007b)"};
    bool all_allowed=true;
    for(const auto& entry:h.trace)all_allowed=all_allowed && entry.size()>2 && entry[1]==':' && allowed.count(entry.substr(2))==1;
    Check(all_allowed);
    Check(Count(h.trace,kShutterA)<=1 && Count(h.trace,kShutterB)<=1);
    Check(h.lane[0].fake.shutters<=1 && h.lane[1].fake.shutters<=1);
    for(const auto& entry:h.trace)Check(!Contains(entry,"9207"));
}
void CheckClosedBoth(const Harness& h){Check(h.lane[0].closed && h.lane[1].closed);}
// The pair transaction with real synthetic bodies in the preflight step only (#430): what
// StillLane::RunPreflightOnly does, without the device. The exposure recheck refuses, so the run
// ends right after the preflight, with no exposure possible.
struct PreflightPair {
    std::array<Fake,2> fake;
    std::array<std::vector<WpdStillEvent>,2> queue;
    std::array<WpdStillPreflightRecord,2> record;
    std::vector<std::string> calls,log;
    PreflightPair(){for(int i=0;i<2;++i)fake[i].camera_queue=&queue[i];}
    VerifiedStillPair Run(){
        StillPairSteps steps;
        steps.preflight=[&](int i,Clock::time_point){
            calls.push_back(std::string("preflight")+Name(i));record[i]={};
            VerifiedStillPreflight status;status.closed=true;
            try{ReadWpdStillPreflight(fake[i],[]{return true;},&record[i]);status.ready=true;}
            catch(const std::exception& error){
                const auto refusal=ClassifyWpdStillRefusal(error);
                status.error=error.what();status.kind=refusal.kind;status.event_code=refusal.event_code;
                status.out_of_focus=dynamic_cast<const WpdStillOutOfFocus*>(&error)!=nullptr;
            }
            return status;};
        steps.prepare=[&](int i,Clock::time_point){calls.push_back(std::string("prepare")+Name(i));return StillPairPrepared{false,"stopped after the preflight",false};};
        steps.shutter=[&](int i){calls.push_back(std::string("shutter")+Name(i));return StillShutterOutcome{};};
        steps.collect=[&](int){return VerifiedStillOriginal{};};
        steps.rescue=[](int){};
        steps.close=[&](int,VerifiedStillOriginal& original){original.closed=true;};
        steps.log=[&](const std::string& line){log.push_back(line);};
        return CaptureStillPairShutterFirstOnce(steps,[]{return true;},Clock::now()+std::chrono::seconds(60));
    }
    bool Exposed()const{return fake[0].shutters+fake[1].shutters>0;}
};
}
int main(){
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return 2;
    {
        // Happy path: preflight A, B -> open A, B -> shutter A, B -> import A, B -> close A, B.
        {Harness h;h.lane[0].fake.on_shutter=[]{std::this_thread::sleep_for(std::chrono::milliseconds(30));};
            const auto r=h.Run();CheckSent(h);
            Check(r.complete && r.preflight_complete && r.shutter_dispatched[0] && r.shutter_dispatched[1] && r.error.empty());
            const auto a=Index(h.trace,kShutterA),b=Index(h.trace,kShutterB);
            Check(a!=std::string::npos && b==a+1); // Nothing between the two shutters.
            bool image_before_second_shutter=false;
            for(size_t i=0;i<=b;++i)image_before_second_shutter=image_before_second_shutter || IsImageOperation(h.trace[i]);
            Check(!image_before_second_shutter);
            bool image_after=false;for(size_t i=b+1;i<h.trace.size();++i)image_after=image_after || IsImageOperation(h.trace[i]);
            Check(image_after);
            Check(h.events==std::vector<std::string>{"preflight:A","preflight:B","open:A","open:B","close:A","close:B"});
            Check(h.lane[0].persisted && h.lane[1].persisted && h.lane[0].saved==h.lane[0].fake.jpeg && h.lane[1].saved==h.lane[1].fake.jpeg);
            Check(h.lane[0].saved!=h.lane[1].saved); // Same object handle on both bodies, still no swap.
            Check(h.lane[0].fake.shutters==1 && h.lane[1].fake.shutters==1);
            Check(r.shutter_gap_ms.has_value() && *r.shutter_gap_ms>=30 && *r.shutter_gap_ms<2000);
            Check(r.shutter_gap_ms && HasLog(h,"pair_shutters shutter_gap_ms="+std::to_string(*r.shutter_gap_ms)));
            Check(r.originals[0].success && r.originals[0].closed && r.originals[1].success && r.originals[1].closed);
            // Each body's own observation, both complete on time.
            Check(h.lane[0].observation.shutter_attempted && h.lane[0].observation.complete_event && h.lane[1].observation.complete_event);
            Check(DescribeWpdStillCaptureObservation(h.lane[1].observation)=="shutter_attempted=1 complete_event=1 complete_event_code=0xc102");}
        // Import failure: A only, B only, both. The failed body keeps its private
        // partial and no original; the other body's original is saved; nothing is
        // re-read or re-shot. B is imported even when A failed (already exposed).
        for(int mode=0;mode<3;++mode){
            Harness h;const bool a_fails=mode!=1,b_fails=mode!=0;
            h.lane[0].fake.reject_object_end=a_fails;h.lane[1].fake.reject_object_end=b_fails;
            const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(!r.complete && Contains(r.error,"still data transfer failed"));
            Check(r.shutter_dispatched[0] && r.shutter_dispatched[1] && h.lane[0].fake.shutters==1 && h.lane[1].fake.shutters==1);
            for(int i=0;i<2;++i){
                const bool fails=i==0?a_fails:b_fails;auto& l=h.lane[i];
                Check(l.collects==1 && l.fake.object_reads==1);
                if(fails)Check(!l.persisted && l.partial==l.fake.jpeg && !r.originals[i].success);
                else Check(l.persisted && l.saved==l.fake.jpeg && r.originals[i].success && l.partial==l.fake.jpeg);
            }
            const auto a=Index(h.trace,kShutterA),b=Index(h.trace,kShutterB);Check(b==a+1);
        }
        // Deadline already passed: nothing is opened or sent.
        {Harness h;h.deadline=Clock::now()-std::chrono::seconds(1);const auto r=h.Run();
            Check(!r.complete && r.error=="pair preflight deadline/admission" && h.trace.empty() && h.events.empty() && !r.shutter_dispatched[0] && !r.shutter_dispatched[1]);}
        // Deadline reached after both shutters: no import starts, both close, both
        // exposures stay in the cameras. Nothing is resent.
        {Harness h;h.lane[1].fake.on_shutter=[&]{h.deadline_passed=true;};
            const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(!r.complete && h.lane[0].fake.shutters==1 && h.lane[1].fake.shutters==1);
            Check(!h.lane[0].persisted && !h.lane[1].persisted && h.lane[0].fake.object_reads==0 && h.lane[1].fake.object_reads==0);
            Check(h.lane[0].partial.empty() && h.lane[1].partial.empty() && !r.originals[0].success && !r.originals[1].success);}
        // Deadline reached between the shutters: B is never exposed; A's import is
        // refused too (no transport after the deadline).
        {Harness h;h.deadline=Clock::now()+std::chrono::seconds(2);
            h.lane[0].fake.on_shutter=[&]{while(Clock::now()<h.deadline)std::this_thread::sleep_for(std::chrono::milliseconds(10));h.deadline_passed=true;};
            const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(r.shutter_dispatched[0] && !r.shutter_dispatched[1] && !r.shutter_gap_ms && h.lane[1].fake.shutters==0);
            Check(!r.complete && !h.lane[0].persisted && h.lane[0].fake.object_reads==0 && h.lane[1].collects==0);
            Check(HasLog(h,"pair_shutters shutter_gap_ms=none a_dispatched=1 b_dispatched=0"));}
        // Stop requested before the transaction: nothing happens.
        {Harness h;h.stop=true;const auto r=h.Run();
            Check(!r.complete && h.trace.empty() && r.error=="pair preflight deadline/admission");}
        // Stop between the exposure recheck and A's shutter: no shutter for either.
        {Harness h;h.after_prepare_b=[&]{h.stop=true;};const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(!r.complete && r.error=="pair shutter deadline/admission" && h.lane[0].fake.shutters==0 && h.lane[1].fake.shutters==0 && !r.shutter_dispatched[0] && !r.shutter_dispatched[1]);
            for(const auto& entry:h.trace)Check(!IsImageOperation(entry));}
        // Stop right after A's shutter: B is not exposed; A's dispatched exposure is
        // still imported and saved.
        {Harness h;h.lane[0].fake.on_shutter=[&]{h.stop=true;};const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(!r.complete && r.shutter_dispatched[0] && !r.shutter_dispatched[1] && h.lane[1].fake.shutters==0 && h.lane[1].collects==0);
            Check(h.lane[0].persisted && h.lane[0].saved==h.lane[0].fake.jpeg && r.originals[0].success);
            Check(Contains(r.error,"CAM-B shutter not sent"));}
        // Stop after both shutters: both dispatched exposures are imported and saved;
        // the transaction is still reported incomplete.
        {Harness h;h.lane[1].fake.on_shutter=[&]{h.stop=true;};const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(h.lane[0].persisted && h.lane[1].persisted && r.originals[0].success && r.originals[1].success);
            Check(!r.complete && r.error=="pair completed after deadline/admission");}
        // B's shutter acknowledgement fails: the command was sent once, never
        // resent. A's original is kept; B's candidate is retained as a private
        // partial only, after A's import.
        {Harness h;h.lane[1].fake.reject_shutter=true;const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(!r.complete && r.shutter_dispatched[0] && r.shutter_dispatched[1] && h.lane[1].fake.shutters==1 && r.shutter_gap_ms.has_value());
            Check(h.lane[0].persisted && r.originals[0].success && h.lane[0].saved==h.lane[0].fake.jpeg);
            Check(h.lane[1].rescues==1 && h.lane[1].collects==0 && !h.lane[1].persisted && !r.originals[1].success);
            Check(h.lane[1].partial==h.lane[1].fake.jpeg); // Candidate kept as partial, not an original.
            Check(Contains(r.error,"unconfirmed") && Contains(r.originals[1].error,"unconfirmed"));
            const auto a_object=Index(h.trace,"A:1009(0000007b)"),b_object=Index(h.trace,"B:1009(0000007b)");
            Check(a_object!=std::string::npos && b_object!=std::string::npos && a_object<b_object);}
        // B's shutter is refused before reaching the transport (admission): B was
        // never exposed, A is still imported and saved, no gap is claimed.
        {Harness h;h.lane[0].fake.on_shutter=[&]{h.blocked[1]=true;};const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(!r.complete && r.shutter_dispatched[0] && !r.shutter_dispatched[1] && !r.shutter_gap_ms && h.lane[1].fake.shutters==0);
            Check(h.lane[0].persisted && r.originals[0].success && h.lane[1].rescues==0 && h.lane[1].collects==0 && h.lane[1].partial.empty());
            Check(HasLog(h,"shutter_gap_ms=none"));}
        // A's shutter acknowledgement fails: B is never exposed.
        {Harness h;h.lane[0].fake.reject_shutter=true;const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(!r.complete && h.lane[0].fake.shutters==1 && h.lane[1].fake.shutters==0 && r.shutter_dispatched[0] && !r.shutter_dispatched[1] && !r.shutter_gap_ms);
            Check(h.lane[0].rescues==1 && !h.lane[0].persisted && h.lane[0].partial==h.lane[0].fake.jpeg && h.lane[1].collects==0 && h.lane[1].rescues==0);
            for(const auto& entry:h.trace)Check(entry[0]!='B' || !Contains(entry,"90c0")); // No B shutter.
            Check(Contains(r.error,"unconfirmed"));}
        // Exposure recheck refused for A: no shutter anywhere, B is never opened.
        {Harness h;h.lane[0].fake.preflight_event=0xc101;const auto r=h.Run();CheckSent(h);
            Check(!r.complete && r.preflight_complete && Contains(r.error,"CAM-A exposure preflight: pending SDRAM object code=0xc101 phase=before_shutter"));
            Check(!Has(h.events,"open:B") && Has(h.events,"close:A") && !Has(h.events,"close:B") && h.lane[0].fake.shutters==0);
            for(const auto& entry:h.trace)Check(entry[0]=='A');}
        // ... and for B: A is open but not exposed; both close.
        {Harness h;h.lane[1].fake.preflight_event=0x4005;const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(!r.complete && Contains(r.error,"CAM-B exposure preflight:") && h.lane[0].fake.shutters==0 && h.lane[1].fake.shutters==0 && !r.shutter_dispatched[0]);}
        // #407: B's Live View is on at the exposure recheck: neither body is
        // exposed or read, both close.
        {Harness h;h.lane[1].fake.live_on=true;const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(!r.complete && Contains(r.error,"CAM-B exposure preflight") && Contains(r.error,"Live View off"));
            Check(h.lane[0].fake.shutters==0 && h.lane[1].fake.shutters==0 && !r.shutter_dispatched[0] && !r.shutter_dispatched[1]);
            Check(h.lane[0].fake.object_reads==0 && h.lane[1].fake.object_reads==0 && !h.lane[0].persisted && !h.lane[1].persisted);}
        // OutOfFocus before the shutter is typed through the pair result.
        {Harness h;h.lane[1].fake.out_of_focus_before_shutter=true;const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(!r.complete && r.out_of_focus && h.lane[0].fake.shutters==0 && h.lane[1].fake.shutters==0);}
        // OutOfFocus reported after A's shutter is only known once A is read back:
        // B has been exposed by then and is imported once; the pair fails typed.
        {Harness h;h.lane[0].fake.out_of_focus_after_shutter=true;const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(!r.complete && r.out_of_focus && !h.lane[0].persisted && h.lane[0].fake.object_reads==0);
            Check(h.lane[1].persisted && r.originals[1].success && h.lane[1].fake.shutters==1);}
        // A session that will not close fails that body and still closes the other.
        {Harness h;h.close_hook=[&](int i){if(i==0)throw std::runtime_error("close refused");};const auto r=h.Run();
            Check(!r.complete && h.lane[1].closed && !r.originals[0].success && Contains(r.originals[0].error,"session close failed"));}

        // #381 inside a pair. The completion belongs to the body whose queue it was
        // read from: distinct codes show nothing is swapped, even though A's
        // arrives only after B's shutter and B's came with its image.
        {Harness h;h.lane[0].fake.use_script=true;h.lane[0].fake.post_script={{{0xc101,123}},{},{},{},{{0x400d,0}}};
            const auto r=h.Run();CheckSent(h);
            Check(r.complete);
            Check(h.lane[0].observation.complete_event && h.lane[0].observation.complete_event_code==0x400d && h.lane[0].observation.completion_wait==WpdStillCompletionWaitResult::Seen);
            Check(h.lane[1].observation.complete_event && h.lane[1].observation.complete_event_code==0xc102 && h.lane[1].observation.completion_wait==WpdStillCompletionWaitResult::AlreadySeen);
            Check(DescribeWpdStillCaptureObservation(h.lane[0].observation)=="shutter_attempted=1 complete_event=1 complete_event_code=0x400d");
            Check(DescribeWpdStillCaptureObservation(h.lane[1].observation)=="shutter_attempted=1 complete_event=1 complete_event_code=0xc102");}
        // Only B ever reports a completion: A is not credited with it. A's wait
        // times out, the log says so, and both originals are still saved.
        {Harness h;h.lane[0].fake.use_script=true;h.lane[0].fake.post_script={{{0xc101,123}}};
            const auto r=h.Run();CheckSent(h);
            Check(r.complete && h.lane[0].persisted && h.lane[1].persisted);
            Check(!h.lane[0].observation.complete_event && h.lane[0].observation.completion_wait==WpdStillCompletionWaitResult::TimedOut && h.lane[0].observation.completion_wait_ms>=kWait.max.count());
            Check(Contains(DescribeWpdStillCompletionWait(h.lane[0].observation,kWait),"result=timeout"));
            Check(DescribeWpdStillCaptureObservation(h.lane[0].observation)=="shutter_attempted=1 complete_event=0 complete_event_code=none");
            Check(h.lane[1].observation.complete_event && h.lane[1].observation.complete_event_code==0xc102);}
        // A foreign completion in A's queue (a second one for the same exposure) is
        // rejected as a duplicate. A keeps only its partial; B is unaffected.
        {Harness h;h.lane[0].fake.use_script=true;h.lane[0].fake.post_script={{{0xc101,123},{0xc102,0}},{{0x400d,0}}};
            const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(!r.complete && Contains(r.error,"duplicate capture completion code=0x400d phase=after_shutter"));
            Check(!h.lane[0].persisted && h.lane[0].partial==h.lane[0].fake.jpeg && h.lane[0].fake.shutters==1);
            Check(h.lane[1].persisted && r.originals[1].success && h.lane[1].saved==h.lane[1].fake.jpeg);}
        // A foreign image event in B's queue is ambiguous: B fails with its partial.
        {Harness h;h.lane[1].fake.use_script=true;h.lane[1].fake.post_script={{{0xc101,123}},{{0xc101,200}}};
            const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(!r.complete && Contains(r.error,"ambiguous SDRAM object") && h.lane[0].persisted && r.originals[0].success);
            Check(!h.lane[1].persisted && h.lane[1].partial==h.lane[1].fake.jpeg);}
        // #430 C3 in a pair. A is refused OutOfFocus after its shutter while B was already exposed:
        // B is imported first, and only then does A's session poll its notices once before Close.
        // A's completion is consumed there; no object of A is read or authorized; no shutter is resent.
        {Harness h;h.wait={std::chrono::milliseconds(5000),std::chrono::milliseconds(2)}; // Long bound: the notice arrives on the third poll.
            auto& a=h.lane[0].fake;a.out_of_focus_after_shutter=true;a.use_script=true;a.post_script={{},{},{{0xc102,0}}};
            const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(!r.complete && r.out_of_focus && !h.lane[0].persisted && h.lane[0].fake.object_reads==0 && h.lane[1].persisted && r.originals[1].success);
            const auto& observed=h.lane[0].observation;
            Check(observed.failure.result==WpdStillFailureObservationResult::Seen && observed.complete_event && observed.complete_event_code==0xc102 && !observed.failure.late_object_event);
            Check(a.post_reads==3 && a.shutters==1 && h.lane[1].fake.shutters==1);
            const auto b_object=Index(h.trace,"B:1009(0000007b)");
            size_t a_event=std::string::npos;
            for(size_t i=Index(h.trace,kShutterA)+1;i<h.trace.size();++i)if(h.trace[i]=="A:90c7"){a_event=i;break;}
            Check(b_object!=std::string::npos && a_event!=std::string::npos && b_object<a_event);
            for(const auto& entry:h.trace)Check(!(entry[0]=='A' && IsImageOperation(entry)));
            Check(h.events==std::vector<std::string>{"preflight:A","preflight:B","open:A","open:B","close:A","close:B"});}
        // The same, with an image notice instead: recorded as late, nothing read for it, B unaffected.
        {Harness h;auto& a=h.lane[0].fake;a.out_of_focus_after_shutter=true;a.use_script=true;a.post_script={{{0xc101,123}}};
            const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            const auto& observed=h.lane[0].observation;
            Check(!r.complete && observed.failure.result==WpdStillFailureObservationResult::ObjectEvent && observed.failure.late_object_event && !observed.complete_event);
            for(const auto& entry:h.trace)Check(!(entry[0]=='A' && IsImageOperation(entry)));
            Check(!h.lane[0].persisted && h.lane[0].partial.empty() && h.lane[1].persisted && r.originals[1].success);}
        // A completion never comes: the bound passes, the capture fails as it did (OutOfFocus), B is kept.
        {Harness h;auto& a=h.lane[0].fake;a.out_of_focus_after_shutter=true;
            a.use_script=true;a.post_script.assign(1000,{});
            const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(!r.complete && r.out_of_focus && h.lane[0].observation.failure.result==WpdStillFailureObservationResult::TimedOut && !h.lane[0].observation.complete_event);
            Check(h.lane[1].persisted && r.originals[1].success);}
        // A stop or the deadline before the observation: no notice is read after the shutter.
        {Harness h;auto& a=h.lane[0].fake;a.out_of_focus_after_shutter=true;a.use_script=true;a.post_script={{{0xc102,0}}};
            h.lane[1].fake.on_shutter=[&]{h.deadline_passed=true;};
            const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(!r.complete && a.post_reads==0 && h.lane[0].observation.failure.result==WpdStillFailureObservationResult::Aborted && !h.lane[0].observation.complete_event);}
        // A failure that never dispatched a shutter observes nothing.
        {Harness h;h.lane[1].fake.preflight_event=0x4005;const auto r=h.Run();CheckSent(h);CheckClosedBoth(h);
            Check(!r.complete && h.lane[0].observation.failure.result==WpdStillFailureObservationResult::NotRun && h.lane[1].observation.failure.result==WpdStillFailureObservationResult::NotRun);}
        // The success path is unchanged: both completions are read as before and neither body polls again.
        {Harness h;const auto r=h.Run();CheckSent(h);
            Check(r.complete && h.lane[0].observation.failure.result==WpdStillFailureObservationResult::NotRun && h.lane[1].observation.failure.result==WpdStillFailureObservationResult::NotRun);
            Check(h.lane[0].observation.completion_wait==WpdStillCompletionWaitResult::AlreadySeen && h.lane[1].observation.completion_wait==WpdStillCompletionWaitResult::AlreadySeen);}

        // #430 C2: one press reads what both bodies hold. A and B each carry a leftover completion:
        // the first transaction stops on both and names both, the second passes.
        {PreflightPair p;p.queue[0]={{0xc102,0}};p.queue[1]={{0xc102,0}};
            const auto first=p.Run();
            Check(!first.complete && !first.preflight_complete && p.calls==std::vector<std::string>{"preflightA","preflightB"} && !p.Exposed());
            Check(first.preflight_checked[0] && first.preflight_checked[1] && first.preflight[0].kind==StillPreflightKind::Event && first.preflight[1].kind==StillPreflightKind::Event);
            Check(first.preflight[0].event_code==0xc102 && first.preflight[1].event_code==0xc102 && !first.shutter_dispatched[0] && !first.shutter_dispatched[1]);
            Check(first.error=="CAM-A preflight: pending capture completion code=0xc102 phase=before_shutter; CAM-B preflight: pending capture completion code=0xc102 phase=before_shutter");
            Check(p.record[0].codes.Describe()=="0xc102:1" && p.record[1].codes.Describe()=="0xc102:1" && p.queue[0].empty() && p.queue[1].empty());
            Check(p.log==std::vector<std::string>{"pair_preflight_result a=refused b=refused a_kind=event b_kind=event a_code=0xc102 b_code=0xc102 shutter_commands=0"});
            p.calls.clear();p.log.clear();
            const auto second=p.Run();
            Check(second.preflight_complete && p.calls==std::vector<std::string>{"preflightA","preflightB","prepareA"} && p.log.empty() && !p.Exposed());
            Check(second.preflight[0].ready && second.preflight[1].ready && p.record[0].polls==2 && p.record[1].polls==2);}
        // Several notices in one read, then the next press passes (what an unlucky restart-and-retry cost before).
        {PreflightPair p;p.queue[0]={{0xc102,0},{0x4005,0}};
            const auto first=p.Run();
            Check(!first.preflight_complete && first.preflight[0].kind==StillPreflightKind::Event && first.preflight[0].event_code==0xc102 && first.preflight[1].ready);
            Check(p.record[0].codes.Describe()=="0x4005:1,0xc102:1" && p.record[0].polls==1);
            Check(p.log==std::vector<std::string>{"pair_preflight_result a=refused b=ready a_kind=event b_kind=none a_code=0xc102 b_code=none shutter_commands=0"});
            Check(p.Run().preflight_complete);}
        // A refused for a capture setting or for focus: B is still read; no shutter.
        {PreflightPair p;p.fake[0].out_of_focus_before_shutter=true;p.fake[1].bad_quality=true;
            const auto r=p.Run();
            Check(!r.preflight_complete && r.out_of_focus && r.preflight[0].kind==StillPreflightKind::OutOfFocus && r.preflight[0].out_of_focus && r.preflight[1].kind==StillPreflightKind::Quality);
            Check(p.calls==std::vector<std::string>{"preflightA","preflightB"} && !p.Exposed());
            const auto text=DescribeStillPairPreflightRefusal(r);
            Check(text.find(L"A：ピントが合っていないと本体が答えました。")!=std::wstring::npos && text.find(L"B：画質が JPEG Fine になっていません。")!=std::wstring::npos);}
        {PreflightPair p;p.fake[1].live_on=true;const auto r=p.Run();
            Check(!r.preflight_complete && r.preflight[0].ready && r.preflight[1].kind==StillPreflightKind::LiveViewOn && r.error=="CAM-B preflight: capture requires Live View off");}
        // Classification of what a preflight threw, and the log line for a read.
        {Fake f;f.preflight_event=0x4fff;StillPreflightKind kind{};std::optional<std::uint16_t> code;
            try{ReadWpdStillPreflight(f,[]{return true;});}catch(const std::exception& error){const auto r=ClassifyWpdStillRefusal(error);kind=r.kind;code=r.event_code;}
            Check(kind==StillPreflightKind::Event && code==0x4fff);}
        {const auto refusal=ClassifyWpdStillRefusal(std::runtime_error("still data transfer failed: 3"));Check(refusal.kind==StillPreflightKind::Transport && !refusal.event_code);
            Check(ClassifyWpdStillRefusal(std::runtime_error("still transaction deadline/stop")).kind==StillPreflightKind::Transport);
            Check(ClassifyWpdStillRefusal(WpdStillOutOfFocus{}).kind==StillPreflightKind::OutOfFocus);
            Check(ClassifyWpdStillRefusal(WpdStillStateRefused(WpdStillStateRefusal::Size,"x")).kind==StillPreflightKind::Size);}
        {WpdStillPreflightRecord ready;ready.polls=2;
            Check(DescribeWpdStillPreflightEvents("check",ready,nullptr)=="preflight_events stage=check polls=2 codes=none refresh=0 result=ready refused_code=none kind=none");
            WpdStillPreflightRecord refused;refused.polls=1;refused.refresh=true;const std::vector<WpdStillEvent> events{{0xc102,0x7b},{0x4006,1}};refused.codes.Add(events);
            const WpdStillRefusal why{StillPreflightKind::Event,0xc102};
            const auto line=DescribeWpdStillPreflightEvents("recheck",refused,&why);
            Check(line=="preflight_events stage=recheck polls=1 codes=0x4006:1,0xc102:1 refresh=1 result=refused refused_code=0xc102 kind=event");
            Check(line.find("7b")==std::string::npos);}
        // #426: the refusal of a capture on a Live session that stays open whose check found Live View off, and the line of a read whose
        // readiness answer "out of focus" was taken as "not busy". Live View on keeps its own kind; a line without the tolerated answer
        // is the line it was (checked above).
        {Check(ClassifyWpdStillRefusal(WpdStillStateRefused(WpdStillStateRefusal::LiveViewOff,"x")).kind==StillPreflightKind::LiveViewOff);
            Check(ClassifyWpdStillRefusal(WpdStillStateRefused(WpdStillStateRefusal::LiveViewOn,"x")).kind==StillPreflightKind::LiveViewOn);
            WpdStillPreflightRecord tolerated;tolerated.polls=2;tolerated.focus_answer_tolerated=true;
            Check(DescribeWpdStillPreflightEvents("recheck",tolerated,nullptr)=="preflight_events stage=recheck polls=2 codes=none refresh=0 result=ready refused_code=none kind=none ready_a002=1");
            const WpdStillRefusal off{StillPreflightKind::LiveViewOff,std::nullopt};
            Check(DescribeWpdStillPreflightEvents("check",WpdStillPreflightRecord{},&off)=="preflight_events stage=check polls=0 codes=none refresh=0 result=refused refused_code=none kind=live_view_off");}
        // #426 (T4): the pair transaction with the product channel of a capture on Live sessions that stay open, in the preflight step
        // only. Each body's Live View must be on. Both on: the check passes. One off: that body is refused as live_view_off, the other
        // body is still read, and nothing is exposed. The opposite of today's channel, whose scene stands above (Live View on refuses).
        {const auto run=[](bool a_on,bool b_on,std::array<Fake,2>& fake,std::vector<std::string>& log){
                fake[0].live_on=a_on;fake[1].live_on=b_on;
                StillPairSteps steps;
                steps.preflight=[&fake](int i,Clock::time_point){
                    VerifiedStillPreflight status;status.closed=true;
                    WpdProductStillChannel channel(ProductCaptureSession::Preflight,[&fake,i](auto* request){return fake[i].Emulate(request);},
                        []{return true;},[]{return true;},std::span<const unsigned char>{},nullptr,true);
                    try{ReadWpdStillPreflight(channel,[]{return true;});status.ready=true;}
                    catch(const std::exception& error){
                        const auto refusal=ClassifyWpdStillRefusal(error);
                        status.error=error.what();status.kind=refusal.kind;status.event_code=refusal.event_code;
                    }
                    return status;};
                steps.prepare=[](int,Clock::time_point){return StillPairPrepared{false,"stopped after the preflight",false};};
                steps.shutter=[](int){return StillShutterOutcome{};};
                steps.collect=[](int){return VerifiedStillOriginal{};};
                steps.rescue=[](int){};
                steps.close=[](int,VerifiedStillOriginal& original){original.closed=true;};
                steps.log=[&log](const std::string& line){log.push_back(line);};
                return CaptureStillPairShutterFirstOnce(steps,[]{return true;},Clock::now()+std::chrono::seconds(60));};
            {std::array<Fake,2> fake;std::vector<std::string> log;const auto r=run(true,true,fake,log);
                Check(r.preflight_complete && r.preflight[0].ready && r.preflight[1].ready && log.empty() && fake[0].shutters+fake[1].shutters==0);}
            {std::array<Fake,2> fake;std::vector<std::string> log;const auto r=run(true,false,fake,log);
                Check(!r.preflight_complete && r.preflight[0].ready && r.preflight[1].kind==StillPreflightKind::LiveViewOff && r.error=="CAM-B preflight: capture requires Live View on");
                Check(log==std::vector<std::string>{"pair_preflight_result a=ready b=refused a_kind=none b_kind=live_view_off a_code=none b_code=none shutter_commands=0"});
                Check(fake[0].shutters+fake[1].shutters==0 && !r.shutter_dispatched[0] && !r.shutter_dispatched[1]);}
            {std::array<Fake,2> fake;std::vector<std::string> log;const auto r=run(false,true,fake,log);
                Check(!r.preflight_complete && r.preflight[0].kind==StillPreflightKind::LiveViewOff && r.preflight_checked[1] && r.preflight[1].ready && fake[0].shutters+fake[1].shutters==0);}}
        try{PersistContracts();}catch(const std::exception& error){Check(false);std::cerr<<"persist contracts: "<<error.what()<<"\n";}
    }
    CoUninitialize();std::cout<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
