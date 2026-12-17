// Development-only WPD A/B preview, private still capture and uncalibrated C.
#include "a0/phase0/experimental/d810_preview.hpp"
#include "a0/phase0/experimental/d810_level_average.hpp"
#include "a0/phase0/experimental/wpd_live_view_transfer.hpp"
#include "a0/phase0/experimental/preview_back_buffer.hpp"
#include "a0/phase0/experimental/preview_focus.hpp"
#include "a0/phase0/experimental/preview_af_point.hpp"
#include "a0/phase0/experimental/preview_shutdown.hpp"
#include "a0/phase0/experimental/preview_lifecycle.hpp"
#include "a0/phase0/experimental/wpd_live_pair.hpp"
#include "a0/phase0/experimental/wpd_still_capture.hpp"
#include "a0/phase0/experimental/wpd_settings_read.hpp"
#include "a0/phase0/hardware_process_lease.hpp"
#include "a0/phase0/wpd_transport.hpp"
#include "a0/phase0/experimental/wpd_agent_paths.hpp" // where the settings and the records sit: the same known folder as the product Agent
#include "a0/phase0/experimental/wpd_capture_registration_digest.hpp"
#include "a0/phase0/experimental/preview_capture_holds.hpp"
#include "a0/phase0/pc_direct_capture.hpp"
#include <wincodec.h>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>
#include <fstream>
#include <future>
#include <memory>
#include <algorithm>
#include <cmath>
#include <numbers>
#include "a0/phase0/experimental/preview_merge.hpp"
#include "a0/phase0/experimental/preview_mount_settings.hpp"
#include "a0/phase0/experimental/preview_merge_policy.hpp"
#include "a0/phase0/experimental/still_alignment_text.hpp"
#include "a0/phase0/experimental/fixed_composite_text.hpp"
#include "a0/phase0/experimental/fixed_composite_preview.hpp"
#include "a0/phase0/experimental/live_composite_frame.hpp"
#include "a0/phase0/experimental/d810_level_text.hpp"
#include "a0/phase0/experimental/preview_window_title.hpp"
#if defined(A0_ENABLE_WPD_RECALIBRATION)
#include "a0/phase0/experimental/recalibration_job.hpp" // #434, only with A0_BUILD_WPD_RECALIBRATION: the button that makes the calibration again
#include "a0/phase0/experimental/recalibration_flow.hpp" // the stages of the calibration and what each offers (no window, no camera)
#include "a0/phase0/experimental/recalibration_mark_reader.hpp" // #434: the one reader of the mark of the calibration in force (the camera program reads with it too)
#include "a0/m2/experimental/recalibration_grid_reading.hpp" // #434: the grid reading that the job's mat grid measurement is given
#include "a0/common/protocol_json.hpp"
#include <ctime>
#include <stop_token>
#endif
#include "a0/phase0/experimental/live_registration_runtime.hpp"
#include "a0/phase0/experimental/live_capture_handoff.hpp" // what a pair capture and the live view hand each other, shared with the operator app
#include "a0/phase0/experimental/live_hand_lane.hpp" // the hand steps of the live C, no window
#include "a0/phase0/experimental/live_registration_estimate.hpp"
#include "a0/m2/experimental/confirmed_position_check.hpp" // #437 stage 2: the check of a hand step
#include "a0/m2/experimental/fixed_composite_creation_v3.hpp"  // the cover check that an estimate's position passes
#include "a0/m2/experimental/overlap_estimation.hpp"
#include "a0/phase0/experimental/still_pair.hpp"
#include "a0/phase0/experimental/wpd_still_pair.hpp"
#include "a0/phase0/experimental/still_pair_text.hpp"
#include "a0/phase0/experimental/wpd_still_persist.hpp"
#include "a0/phase0/experimental/pair_cycle_probe.hpp"
#include "a0/phase0/experimental/preview_end_restart_probe.hpp"
#include "a0/m2/experimental/still_review.hpp"
#include "a0/m2/experimental/fixed_composite_selection.hpp"
#include "a0/m2/experimental/grid_sheet_tilt_display.hpp" // #440: the tilt against the mat in the lens-down level area
#include "a0/phase0/experimental/wpd_window_rig_read.hpp" // #463: the placement of the two cameras as the window reads it (read only, through the Agent's own reader)
#include "a0/phase0/experimental/mat_tilt_board.hpp" // #440: the record and the order of work of that tilt, without a window (the camera agent uses it too)
#include "a0/m2/optical_planner.hpp"
#include "a0/phase0/experimental/fixed_composite_lens_text.hpp"
#include "a0/phase0/experimental/pair_review_registration.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "../../../tests/grid_sheet_scene.hpp" // #440: the test generator's grid sheet pictures, for --mat-tilt-jpeg-smoke only
#include "a0/phase0/experimental/preview_button_layout.hpp" // #437: where the buttons stand
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
#include "wpd_settings_write_preview_entry.hpp" // #416 stage B, only with A0_BUILD_WPD_SETTINGS_WRITE: the one way to the write path
#if defined(A0_SETTINGS_WRITE_TEST_TABLES)
#include "../../../tests/d810_settings_write_test_access.hpp" // the confirmation test build only: a table of the test's own
#endif
#endif
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
#include "a0/phase0/experimental/preview_session_owner.hpp" // #426 stage 4, only with A0_BUILD_WPD_LIVE_CAPTURE_PROBE
#include "a0/phase0/experimental/wpd_live_capture_probe.hpp"
#endif
#if defined(A0_ENABLE_WPD_LIVE_FRAME_RECORD)
#include "a0/phase0/experimental/live_frame_record.hpp" // #309 stage 1a, only with A0_BUILD_WPD_LIVE_FRAME_RECORD
#endif

using namespace a0::phase0;
using namespace a0::phase0::experimental;
using Microsoft::WRL::ComPtr;
namespace {
using Clock=std::chrono::steady_clock;
std::atomic<bool> stopping{};
std::atomic<bool> camera_end_observed{};
std::atomic<bool> capture_stop_requested{};
std::atomic<unsigned> ready_count{};
bool cleanup_only=false;
std::mutex output_mutex;
// Both camera Live Views remain active. Serialize WPD calls (not sessions or
// whole focus operations) while investigating the shared-driver I/O failures.
std::mutex wpd_io_mutex;
std::mutex recovery_workflow_mutex;
PreviewShutdownStages shutdown_stages;
std::uint64_t log_sequence{};
void Log(const std::string& value){
    // Sample and emit under the same lock so concurrent workers have one
    // receipt order. UTC is for OS-event correlation, never deadline logic.
    std::lock_guard lock(output_mutex);
    const auto utc=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    std::cout<<value<<" log_sequence="<<++log_sequence<<" log_mono_ms="<<GetTickCount64()<<" log_utc_unix_ms="<<utc<<std::endl;
}
#include "a0/phase0/experimental/wpd_live_camera_core.hpp"
// Both camera Live Views read the same stop flags and the same I/O lock; the cameras are built on this.
LivePairShared live_pair_shared{stopping,camera_end_observed,ready_count,2,wpd_io_mutex,shutdown_stages};
struct ComScope {ComScope(){Check(CoInitializeEx(nullptr,COINIT_MULTITHREADED),"COM initialize");}~ComScope(){CoUninitialize();}};
#include "wpd_dual_preview_camera.hpp"
using Camera=DevPreviewCamera;
#include "wpd_dual_preview_af.hpp"
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
#include "wpd_dual_preview_live_probe.hpp" // #426 stage 4: the session hand-over and the probe thread
#endif
int ReadCaptureDiagnostics(const std::array<std::wstring,2>& ids,bool inspect_events=false,bool require_live_off=false,bool extended_state=false){
    Log("capture_diagnostics=1 shutter_commands=0 setting_writes=0 live_start_commands=0");
    if(inspect_events)Log("event_diagnostics=1 polls_per_camera=4 capture_admission=not_evaluated");
    if(extended_state)Log("camera_state_diagnostics=1 extra_read_only_properties=5 live_start_commands=0");
    for(int i=0;i<2;++i){
        Camera c;c.id=ids[i];c.alias=i==0?"CAM-A":"CAM-B";std::jthread watchdog;
        try{
            c.device=Open(c.id,GENERIC_READ|GENERIC_WRITE);c.opened=true;
            auto map_path=AgentIdentityMapPath();IdentityMap map(map_path);
            if(map.FindAlias(Identity(c.device.Get()))!=std::optional<std::string>(c.alias))throw std::runtime_error("diagnostic camera alias mismatch");
            watchdog=std::jthread([&](std::stop_token stop){
                const auto hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
                if(FAILED(hr)){c.failed=true;stopping=true;return;}
                while(!stop.stop_requested()){c.CancelStalled();std::this_thread::sleep_for(std::chrono::milliseconds(50));}
                CoUninitialize();
            });
            c.send_deadline=Clock::now()+std::chrono::seconds(10);DWORD completion{};
            if(!c.WaitReady(c.send_deadline,&completion))throw std::runtime_error("diagnostic readiness interrupted");
            std::ostringstream ready;ready<<c.alias<<" diagnostic_ready=0x"<<std::hex<<completion;Log(ready.str());
            for(DWORD property:{0x500du,0x500au,0xd061u,0x5001u,0xd1a2u,0xd1a4u}){
                const auto value=c.ReadPreviewProperty(property);
                if((inspect_events || require_live_off) && property==0xd1a2 && value!=0)throw std::runtime_error("diagnostics require Live View off");
            }
            if(extended_state)for(DWORD property:{0xd1b2u,0xd1f0u,0xd1a6u,0xd10bu,0x500eu})c.ReadPreviewProperty(property);
            if(inspect_events){
                const auto deadline=Clock::now()+std::chrono::seconds(10);
                class EventChannel final:public WpdLiveViewCommandChannel {
                public:EventChannel(Camera& camera,Clock::time_point deadline):camera_(camera),deadline_(deadline){}
                private:
                    WpdLiveViewExchange Dispatch(IPortableDeviceValues* request)override{
                        if(!AllowedWpdStillEventDiagnosticRequest(request))throw std::runtime_error("event diagnostic request rejected");
                        std::lock_guard io_lock(wpd_io_mutex);
                        DWORD id{};request->GetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID,&id);
                        const bool cleanup=id==WPD_COMMAND_MTP_EXT_END_DATA_TRANSFER.pid;
                        if(!camera_.opened || camera_.closed || (!cleanup && (camera_.failed || stopping || Clock::now()>=deadline_)))
                            throw std::runtime_error("event diagnostic deadline/ownership");
                        {std::lock_guard lock(camera_.mutex);camera_.busy=true;camera_.busy_since=Clock::now();}
                        WpdLiveViewExchange result;result.status=camera_.device->SendCommand(0,request,&result.results);
                        {std::lock_guard lock(camera_.mutex);camera_.busy=false;}
                        return result;
                    }
                    Camera& camera_;Clock::time_point deadline_;
                } channel(c,deadline);
                for(unsigned poll=0;poll<4;++poll){
                    WpdLiveViewTransferOptions options;options.purpose=WpdPayloadPurpose::StillImage;options.max_payload_bytes=8192;
                    options.may_continue=[&]{return c.opened && !c.closed && !c.failed && !stopping && Clock::now()<deadline;};
                    options.may_cleanup=[&]{return c.opened && !c.closed;};
                    options.begin_request=[]{return BuildWpdStillRequest(WpdStillOperation::Events);};
                    const auto result=ReadWpdLiveViewPayload(channel,options);
                    if(!result.Ok())throw std::runtime_error("event diagnostic transfer failed");
                    const auto events=ParseWpdStillEvents(result.payload);
                    std::ostringstream line;line<<c.alias<<" diagnostic_event_poll="<<poll<<" count="<<events.size()<<" codes="<<std::hex;
                    for(const auto& event:events)line<<event.code<<','; // No handles, storage IDs or payload dump.
                    Log(line.str());
                    if(poll<3)std::this_thread::sleep_for(std::chrono::milliseconds(250));
                }
            }
        }catch(const std::exception& error){c.failed=true;Log(c.alias+" capture_diagnostic_failure: "+error.what());}
        if(c.opened){
            {std::lock_guard lock(c.mutex);c.busy=true;c.busy_since=Clock::now();}
            const auto hr=c.device->Close();
            {std::lock_guard lock(c.mutex);c.busy=false;c.closed=hr==S_OK;c.device.Reset();}
            if(!c.closed)c.failed=true;
        }
        if(watchdog.joinable()){watchdog.request_stop();watchdog.join();}
        Log(c.alias+" capture_diagnostic_closed="+std::to_string(c.closed)+" failed="+std::to_string(c.failed));
        if(c.failed)return 1;
    }
    return 0;
}
// Explicit fault-isolation only: distinguish an A-specific refusal from
// overlapping startup on B. This is never a fallback for dual Live View.
int RunIsolatedAStartDiagnostics(const std::array<std::wstring,2>& ids,bool inspect_busy_frame=false){
    Log("isolated_a_start_diagnostics=1 max_a_starts=1 b_start_commands=0 shutter_commands=0 focus_commands=0 setting_writes=0");
    if(inspect_busy_frame)Log("isolated_busy_frame_probe=1 max_frame_requests=1 original_start_deadline=1 start_failure_preserved=1");
    if(ReadCaptureDiagnostics(ids,false,true)!=0)return 1; // Both must Close before A opens again.
    Camera c;c.alias="CAM-A";c.id=ids[0];bool frame_decoded=false;std::jthread watchdog;
    try{
        Log(c.alias+" isolated_transport_open_begin=1");
        c.device=Open(c.id,GENERIC_READ|GENERIC_WRITE);c.opened=true;
        Log(c.alias+" isolated_transport_open_complete=1");
        auto map_path=AgentIdentityMapPath();IdentityMap map(map_path);
        if(map.FindAlias(Identity(c.device.Get()))!=std::optional<std::string>(c.alias))throw std::runtime_error("isolated diagnostic camera alias mismatch");
        watchdog=std::jthread([&](std::stop_token stop){
            const auto hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            if(FAILED(hr)){c.failed=true;stopping=true;return;}
            while(!stop.stop_requested()){c.CancelStalled();std::this_thread::sleep_for(std::chrono::milliseconds(50));}
            CoUninitialize();
        });
        if(c.ReadPreviewProperty(0xd1a2)!=0 || c.ReadPreviewProperty(0xd1a4)!=0)
            throw std::runtime_error("isolated diagnostic requires A Live off and no prohibition");
        c.start_attempted=true;c.Control(WpdLiveViewOperation::Start);c.started=true;
        if(c.ReadPreviewProperty(0xd1a2)!=1)throw std::runtime_error("isolated A Live on not confirmed");
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        c.send_deadline=Clock::now()+std::chrono::seconds(10);c.frame_dispatched=false;
        WpdLiveViewTransferOptions options;
        options.may_continue=[&]{return ContinuePreviewFrame(stopping,c.frame_dispatched,Clock::now()>=c.send_deadline);};
        options.may_cleanup=[&]{return c.opened && !c.closed;};
        const auto transfer=ReadWpdLiveViewPayload(c,options);
        if(!transfer.Ok())throw std::runtime_error("isolated A preview transfer failed");
        ComPtr<IWICImagingFactory> factory;Check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)),"isolated WIC factory");
        (void)Decode(factory.Get(),D810PreviewJpeg(transfer.payload));frame_decoded=true;
        Log("CAM-A isolated_preview_decoded=1 displayed=0 saved=0 dual_live_accepted=0");
    }catch(const std::exception& error){c.failed=true;Log(c.alias+" isolated_start_failure: "+error.what());
        // Only the explicit, transported Busy response permits this bounded
        // read-only observation. Never turn it into a successful Start or send
        // Start again. Retain the original control deadline.
        if(c.start_result && c.start_result->error==WpdLiveViewResultError::MtpRejected &&
            c.start_result->mtp_response==0x2019 && !stopping && Clock::now()<c.send_deadline){
            const auto deadline=c.send_deadline;
            try{
                DWORD completion{};const bool ready=c.WaitReady(deadline,&completion);
                std::ostringstream state;state<<"CAM-A isolated_post_busy_ready=0x"<<std::hex<<completion;Log(state.str());
                if(ready){
                    if(inspect_busy_frame){
                        c.send_deadline=deadline;c.frame_dispatched=false;
                        WpdLiveViewTransferOptions options;
                        options.may_continue=[&]{return ContinuePreviewFrame(stopping,c.frame_dispatched,Clock::now()>=deadline);};
                        options.may_cleanup=[&]{return c.opened && !c.closed;};
                        Log("CAM-A isolated_busy_frame_dispatch=1 max_frame_requests=1");
                        const auto transfer=ReadWpdLiveViewPayload(c,options);
                        std::ostringstream frame_state;frame_state<<"CAM-A isolated_busy_frame_result="<<static_cast<int>(transfer.error)
                            <<" end_confirmed="<<transfer.end_confirmed<<" received_bytes="<<transfer.received_bytes;
                        if(transfer.command_failure)frame_state<<" mtp=0x"<<std::hex<<transfer.command_failure->mtp_response;
                        if(transfer.end_result)frame_state<<" end_mtp=0x"<<std::hex<<transfer.end_result->mtp_response;
                        frame_state<<" channel_retired="<<transfer.channel_retired;
                        Log(frame_state.str());
                        if(transfer.channel_retired)throw std::runtime_error("busy-frame transfer retired; no further data reads");
                        if(transfer.Ok()){
                            ComPtr<IWICImagingFactory> factory;
                            Check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)),"busy-frame WIC factory");
                            (void)Decode(factory.Get(),D810PreviewJpeg(transfer.payload));
                            Log("CAM-A isolated_busy_frame_decoded=1 displayed=0 saved=0 start_accepted=0 dual_live_accepted=0");
                        }
                        // A rejected or corrupt preview never causes another
                        // frame/Start or turns the original Start into PASS.
                    }
                    const auto observe_until=std::min(deadline,Clock::now()+std::chrono::seconds(3));
                    unsigned polls{};DWORD live{},prohibition{};
                    do{
                        live=c.ReadPreviewProperty(0xd1a2,false,observe_until);
                        prohibition=c.ReadPreviewProperty(0xd1a4,false,observe_until);++polls;
                        if(live!=0 || prohibition!=0 || stopping || Clock::now()+std::chrono::milliseconds(150)>=observe_until)break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    }while(Clock::now()<observe_until);
                    std::ostringstream snapshot;snapshot<<"CAM-A isolated_post_busy_live="<<live<<" prohibition=0x"<<std::hex<<prohibition
                        <<" polls="<<std::dec<<polls<<" start_accepted=0";Log(snapshot.str());
                }
            }catch(const std::exception& observation){Log(std::string("CAM-A isolated_post_busy_observation_failed: ")+observation.what());}
        }
    }
    stopping=true;
    // One Stop even if Start was refused or completion is uncertain. No
    // barrier is needed: B has no open session or worker in this experiment.
    if(c.opened && c.start_attempted)try{c.Control(WpdLiveViewOperation::Stop);c.stopped=true;}
        catch(const std::exception& error){c.failed=true;Log(c.alias+" isolated_stop_failure: "+error.what());}
    if(c.opened){
        {std::lock_guard lock(c.mutex);c.busy=true;c.busy_since=Clock::now();c.cancelled=false;}
        Log(c.alias+" isolated_transport_close_begin=1");const auto hr=c.device->Close();
        {std::lock_guard lock(c.mutex);c.busy=false;c.closed=hr==S_OK;c.device.Reset();}
        {std::ostringstream event;event<<c.alias<<" isolated_transport_close_complete=1 hr=0x"<<std::hex<<static_cast<unsigned long>(hr);Log(event.str());}
        if(!c.closed)c.failed=true;
    }
    if(watchdog.joinable()){watchdog.request_stop();watchdog.join();}
    const bool passed=c.started && frame_decoded && c.stopped && c.closed && !c.failed;
    Log(std::string("isolated_a_start_result=")+(passed?"PASS":"FAIL")+" started="+std::to_string(c.started)+
        " frame_decoded="+std::to_string(frame_decoded)+" stopped="+std::to_string(c.stopped)+" closed="+std::to_string(c.closed)+
        " b_start_commands=0 shutter_commands=0 dual_live_accepted=0");
    return passed?0:1;
}
#include "wpd_dual_preview_ui.hpp"
}
int main(int argc,char** argv){
    try{
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
        // A build that contains the Live-open capture probe says so first (#426 stage 4, ADR-0044). The smoke opens no camera.
        Log(DescribeLiveCaptureProbeBuild());
        if(argc==2 && std::string(argv[1])=="--live-capture-probe-ui-smoke")return RunLiveCaptureProbeUiSmoke();
#endif
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
        // A build that contains the settings write path says so first (#416 stage B). The smoke opens no camera.
        Log("settings_write_build=1 development_only=1 enabled_rows="+std::to_string(D810EnabledRowCount(kD810ProductWriteTable))+" "+D810StageMark(kD810ProductWriteTable));
#if defined(A0_SETTINGS_WRITE_TEST_TABLES)
        // The confirmation test build (the only one with a table-taking controller): its one camera-free smoke, and
        // nothing else. No other argument reaches a camera, a lease or the window.
        if(argc==2 && std::string(argv[1])=="--settings-write-confirm-smoke")return RunSettingsWriteConfirmSmoke();
        if(argc==2 && std::string(argv[1])=="--settings-write-chosen-smoke")return RunSettingsWriteChosenSmoke();
        if(argc==2 && std::string(argv[1])=="--af-point-panel-smoke")return RunAfPanelUiSmoke(); // #426: the AF frame while the settings panel is up
        Log("settings_write_test_build=1 only --settings-write-confirm-smoke, --settings-write-chosen-smoke and --af-point-panel-smoke run here; nothing was opened");
        return 2;
#else
        if(argc==2 && std::string(argv[1])=="--settings-write-ui-smoke")return RunSettingsWriteUiSmoke();
#endif
#endif
        if(argc==2 && std::string(argv[1])=="--level-ui-smoke")return RunLevelUiSmoke();
        if(argc==2 && std::string(argv[1])=="--mat-tilt-jpeg-smoke")return RunMatTiltJpegSmoke();
        if(argc==2 && std::string(argv[1])=="--af-point-ui-smoke")return RunAfPointUiSmoke();
        if(argc==2 && std::string(argv[1])=="--lifecycle-ui-smoke")return RunLifecycleUiSmoke();
        if(argc==2 && std::string(argv[1])=="--fixed-c-ui-smoke")return RunFixedCUiSmoke();
        if(argc==2 && std::string(argv[1])=="--live-c-ui-smoke")return RunLiveCUiSmoke();
        if(argc==2 && std::string(argv[1])=="--settings-ui-smoke")return RunSettingsUiSmoke();
        if(argc==3 && std::string(argv[1])=="--pair-v3-ui-smoke")return RunPairV3UiSmoke(argv[2]);
#if defined(A0_ENABLE_WPD_RECALIBRATION)
        // #434: the calibration button's screens on a synthetic pair and a computation that returns at once. <rig profile v2 fixture folder>
        // [<folder for pictures of the screens>]. No camera, no lease, no settings folder of the machine.
        if((argc==3 || argc==4) && std::string(argv[1])=="--recalibration-ui-smoke")return RunRecalibrationUiSmoke(argv[2],argc==4?argv[3]:"");
#endif
        if(argc==2 && std::string(argv[1])=="--settings-read-diagnostics"){
            ComScope com;HardwareProcessLease lease;return RunSettingsReadDiagnostics(Discover());
        }
        if(argc==2 && std::string(argv[1])=="--isolated-a-start-diagnostics"){
            ComScope com;HardwareProcessLease lease;return RunIsolatedAStartDiagnostics(Discover());
        }
        if(argc==2 && std::string(argv[1])=="--isolated-a-busy-frame-diagnostics"){
            ComScope com;HardwareProcessLease lease;return RunIsolatedAStartDiagnostics(Discover(),true);
        }
        if(argc==2 && std::string(argv[1])=="--camera-state-diagnostics"){
            ComScope com;HardwareProcessLease lease;return ReadCaptureDiagnostics(Discover(),false,true,true);
        }
        if(argc==2 && std::string(argv[1])=="--pair-preflight-diagnostics"){
            ComScope com;HardwareProcessLease lease;const auto ids=Discover();const auto deadline=Clock::now()+std::chrono::seconds(180);
            Log("pair_preflight_diagnostics=1 shutter_commands=0 setting_writes=0");
            for(int i=0;i<2;++i){const auto result=CheckStillOnce(ids[i],i==0?"CAM-A":"CAM-B",deadline);if(!result.ready || !result.closed)return 1;}
            Log("pair_preflight_diagnostics_result=PASS shutter_commands=0");return 0;
        }
        if(argc==2 && (std::string(argv[1])=="--capture-diagnostics" || std::string(argv[1])=="--capture-event-diagnostics")){
            ComScope com;HardwareProcessLease lease;return ReadCaptureDiagnostics(Discover(),std::string(argv[1])=="--capture-event-diagnostics");
        }
        // Optional trailing pair for the timed window only; the earlier forms
        // keep their exact argument counts.
        std::vector<std::string> args(argv,argv+argc);std::optional<MountOrientation> requested_orientation;
        if(args.size()>=5 && args[1]=="--seconds" && args[args.size()-2]=="--mount-orientation"){
            requested_orientation=a0::m2::experimental::ParseMountOrientation(args.back());
            if(!requested_orientation)throw std::runtime_error("invalid mount orientation; use normal or rotated-180");
            args.resize(args.size()-2);
        }
        if((args.size()!=3 && args.size()!=4) || args[1]!="--seconds")throw std::runtime_error("usage: A0CameraStitcher.WpdDualPreview --seconds 0..3600 [--focus-smoke|--af-prepare-smoke|--stop-live-only|--capture-a|--capture-b|--capture-smoke|--merge-smoke|--pair-smoke|--pair-cycle-smoke|--level-smoke|--restart-smoke|--camera-end-restart-smoke] [--mount-orientation normal|rotated-180]; or --capture-diagnostics / --capture-event-diagnostics / --pair-preflight-diagnostics / --isolated-a-start-diagnostics / --isolated-a-busy-frame-diagnostics / --camera-state-diagnostics / --settings-read-diagnostics (no shutter, no setting write)");
        size_t used{};run_seconds=std::stoi(args[2],&used);if(used!=args[2].size() || run_seconds<0 || run_seconds>3600)throw std::runtime_error("invalid duration");
        if(args.size()==4){
            const std::string mode=args[3];
            if(mode=="--stop-live-only"){cleanup_only=true;closing=true;}
            else if(mode=="--capture-a" || mode=="--capture-b"){cleanup_only=true;closing=true;capture_once_alias=mode=="--capture-a"?0:1;}
            else if(mode=="--focus-smoke" && run_seconds>=30)focus_smoke=true;
            else if(mode=="--capture-smoke" && run_seconds>=60)capture_smoke=true;
            else if(mode=="--merge-smoke" && run_seconds>=15)merge_smoke=true;
            else if(mode=="--pair-smoke" && run_seconds>=40)pair_smoke=true;
            else if(mode=="--level-smoke" && run_seconds>=15)level_smoke=true;
            else if(mode=="--restart-smoke" && run_seconds>=30)restart_smoke=true;
            else if(mode=="--camera-end-restart-smoke" && run_seconds>=620)camera_end_restart_smoke=true;
            else if(mode=="--pair-cycle-smoke" && run_seconds>=60)pair_cycle_smoke=true;
            else if(mode=="--af-prepare-smoke" && run_seconds>=15)af_prepare_smoke=true;
            else throw std::runtime_error("invalid test mode or duration");
        }
        if(!cleanup_only){
            // Settings sit beside camera-map-wpd.json. A rejected file stops
            // startup before the hardware lease or any camera session.
            const auto settings=WpdPhase0Folder()/kMountOrientationSettingsName;
            const auto configured=LoadMountOrientationSettings(settings);
            mount_orientation=requested_orientation.value_or(configured.value_or(MountOrientation::normal));
            Log(std::string("mount_orientation=")+a0::m2::experimental::MountOrientationName(mount_orientation)+" source="+
                (requested_orientation?"argument":configured?"settings":"default")+" originals_rotated=0");
            const auto policy_file=WpdPhase0Folder()/kMergePolicySettingsName;
            merge_policy=LoadMergePolicySettings(policy_file,[](const std::vector<unsigned char>& bytes){return a0::phase0::Sha256Hex(bytes);});
            std::ostringstream policy_log;policy_log.imbue(std::locale::classic());policy_log<<"merge_policy=";
            if(merge_policy){policy_log<<"settings sha256="<<merge_policy->sha256<<" rotation_max_degrees="<<merge_policy->rotation_max_degrees<<" scale_max_percent=";
                if(merge_policy->scale_max_percent)policy_log<<*merge_policy->scale_max_percent;else policy_log<<"none";
                policy_log<<" residual_warning_pixels=";
                if(merge_policy->residual_max_pixels)policy_log<<*merge_policy->residual_max_pixels;else policy_log<<"none";
            }else policy_log<<"none rotation_correction=0 scale_correction=0";
            Log(policy_log.str());
        }
        ComScope com;HardwareProcessLease lease;return RunPreviewWindow(Discover(),lease);
    }catch(const std::exception& e){Log(std::string("failure: ")+e.what());return 2;}
}
