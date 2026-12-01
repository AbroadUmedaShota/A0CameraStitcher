#include "wpd_still_fake.hpp"
#include "a0/phase0/experimental/wpd_still_persist.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace a0::phase0::experimental;

namespace {

using Session = ProductCaptureSession;
using Clock = std::chrono::steady_clock;
const auto admitted = [] { return true; };
constexpr WpdStillCompletionWait short_wait{std::chrono::milliseconds(100), std::chrono::milliseconds(1)};

void Check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

template<class Operation>
void ExpectFailure(Operation operation) {
    try { operation(); }
    catch (const std::exception&) { return; }
    throw std::runtime_error("operation unexpectedly succeeded");
}

void MediaAndPerCameraBinding() {
    Fake baseline;
    WpdProductStillChannel preflight(Session::Preflight, [&](auto* request) { return baseline.Emulate(request); },
        admitted, admitted);
    WpdStillPreflightRecord report;
    ReadWpdStillPreflight(preflight, admitted, &report);
    Check(report.recording_media == std::vector<unsigned char>{1} && report.holds.notification_read_complete,
        "initial media and notices were not recorded");

    for(const auto& media : std::vector<std::vector<unsigned char>>{{0}, {1, 0}, {}, {2}, {255}}) {
        Fake body;
        body.recording_media = media;
        WpdProductStillChannel capture(Session::Capture, [&](auto* request) { return body.Emulate(request); },
            admitted, admitted, report.recording_media);
        WpdStillCaptureObservation observation;
        WpdStillCaptureRunCore run(capture, admitted, [](auto) {}, &observation, short_wait);
        ExpectFailure([&] { run.Preflight(); });
        ExpectFailure([&] { run.Shutter(); });
        Check(body.shutters == 0 && !capture.CaptureAttempted(), "wrong immediate media reached the shutter");
    }

    Fake body;
    std::vector<std::string> trace;
    body.trace = &trace;
    const std::vector<unsigned char> no_media_proof;
    WpdProductStillChannel capture_without_baseline(Session::Capture, [&](auto* request) { return body.Emulate(request); },
        admitted, admitted, no_media_proof);
    WpdStillCaptureRunCore unproven(capture_without_baseline, admitted, [](auto) {});
    unproven.Preflight();
    ExpectFailure([&] { unproven.Shutter(); });
    Check(body.shutters == 0, "capture session substituted its own media for missing preflight");

    Fake good;
    WpdProductStillChannel capture(Session::Capture, [&](auto* request) { return good.Emulate(request); },
        admitted, admitted, report.recording_media);
    std::vector<unsigned char> transferred;
    WpdStillCaptureObservation observation;
    WpdStillCaptureRunCore run(capture, admitted, [&](auto bytes) { transferred.insert(transferred.end(), bytes.begin(), bytes.end()); },
        &observation, short_wait);
    run.Preflight();
    run.Shutter();
    const auto payload = run.Collect();
    Check(good.shutters == 1 && good.object_reads == 1 && transferred == good.jpeg && payload.jpeg == good.jpeg &&
        observation.holds.notification_read_complete, "product channel could not collect its own event object");
    ExpectFailure([&] { run.Shutter(); });
    Check(good.shutters == 1, "product channel resent the shutter");
}

void HoldEvidence() {
    Fake preflight_body;
    preflight_body.preflight_event = 0xc101;
    preflight_body.preflight_companion = 0x4002;
    WpdStillPreflightRecord baseline;
    WpdProductStillChannel preflight(Session::Preflight, [&](auto* request) { return preflight_body.Emulate(request); },
        admitted, admitted);
    ExpectFailure([&] { ReadWpdStillPreflight(preflight, admitted, &baseline); });
    Check(baseline.holds.object_at_preflight && baseline.holds.card_image &&
        !baseline.holds.notification_read_complete && preflight_body.shutters == 0,
        "a full preflight reply hid a card event after its first rejection");

    Fake failed_body;
    WpdStillPreflightRecord failed_read;
    WpdProductStillChannel failed_channel(Session::Preflight, [&](auto* request) {
        DWORD code{};
        request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE, &code);
        if (code == 0x90c7) throw std::runtime_error("synthetic event send failure");
        return failed_body.Emulate(request);
    }, admitted, admitted);
    ExpectFailure([&] { ReadWpdStillPreflight(failed_channel, admitted, &failed_read); });
    Check(!failed_read.holds.notification_read_complete && failed_body.shutters == 0,
        "a failed event dispatch completed the preflight notification stream");

    const std::vector<unsigned char> media{1};
    Fake body;
    body.use_script = true;
    body.post_script = {{{0xc101, body.handle}, {0xc102, 0}}, {{0xc101, body.handle + 1}, {0x4002, 0}}};
    WpdProductStillChannel channel(Session::Capture, [&](auto* request) { return body.Emulate(request); },
        admitted, admitted, media);
    WpdStillCaptureObservation observation;
    WpdStillCaptureRunCore run(channel, admitted, [](auto) {}, &observation, short_wait);
    run.Preflight();
    run.Shutter();
    ExpectFailure([&] { (void)run.Collect(); });
    Check(observation.holds.authorized_import_incomplete && observation.holds.additional_unattributed_object &&
        observation.holds.card_image && !observation.holds.notification_read_complete,
        "a second object and card event reached potential publication or lost hold evidence");

    Fake uncertain_body;
    uncertain_body.reject_shutter = true;
    WpdProductStillChannel uncertain_channel(Session::Capture, [&](auto* request) { return uncertain_body.Emulate(request); },
        admitted, admitted, media);
    WpdStillCaptureObservation uncertain;
    WpdStillCaptureRunCore uncertain_run(uncertain_channel, admitted, [](auto) {}, &uncertain, short_wait);
    uncertain_run.Preflight();
    ExpectFailure([&] { uncertain_run.Shutter(); });
    uncertain_run.ObserveCompletionBeforeClose();
    Check(uncertain.holds.shutter_uncertain && !uncertain.holds.shutter_not_sent &&
        !uncertain.holds.notification_read_complete && uncertain_body.object_reads == 0,
        "an unconfirmed product shutter failed to report conservative hold evidence");

    Fake late_body;
    late_body.out_of_focus_after_shutter = true;
    WpdProductStillChannel late_channel(Session::Capture, [&](auto* request) { return late_body.Emulate(request); },
        admitted, admitted, media);
    WpdStillCaptureObservation late;
    WpdStillCaptureRunCore late_run(late_channel, admitted, [](auto) {}, &late, short_wait);
    late_run.Preflight();
    late_run.Shutter();
    ExpectFailure([&] { (void)late_run.Collect(); });
    late_run.ObserveCompletionBeforeClose();
    Check(late.holds.object_after_failure && late_body.object_reads == 0,
        "a late object after a failed collection was imported or lost as hold evidence");
}

void InterruptedNotifications() {
    const std::vector<unsigned char> media{1};
    Fake body;
    body.use_script = true;
    body.post_script = {{{0xc101, body.handle}}, {}, {}, {{0xc101, body.handle + 1}, {0x4002, 0}}};
    bool active = true;
    const auto allowed = [&] { return active; };
    WpdProductStillChannel channel(Session::Capture, [&](auto* request) {
        auto reply = body.Emulate(request);
        DWORD id{};
        request->GetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID, &id);
        if (body.post_reads == 4 && id == WPD_COMMAND_MTP_EXT_END_DATA_TRANSFER.pid) active = false;
        return reply;
    }, allowed, admitted, media);
    WpdStillCaptureObservation observation;
    WpdStillCaptureRunCore run(channel, allowed, [](auto) {}, &observation, short_wait);
    run.Preflight();
    run.Shutter();
    ExpectFailure([&] { (void)run.Collect(); });
    Check(!observation.holds.notification_read_complete && observation.holds.card_image &&
        observation.holds.additional_unattributed_object,
        "admission ended after END and dropped the card or extra-object evidence");
}

void PublicationIsIndependentOfCleanup() {
    using a0::phase0::record_store::PersistOutcome;
    PersistOutcome watchdog;
    watchdog.path = "retained.jpg";
    watchdog.bytes = 4;
    watchdog.sha256 = std::string(64, 'a');
    watchdog.error_category = "transaction_watchdog";
    auto retained = VerifiedWpdStillOriginal(watchdog);
    Check(!retained.published && !retained.success, "retained bytes after watchdog were treated as a publication");

    auto accepted = watchdog;
    accepted.success = true;
    StillPairSteps steps;
    steps.preflight = [](int, auto) { return VerifiedStillPreflight{true, true}; };
    steps.prepare = [](int, auto) { return StillPairPrepared{true}; };
    steps.shutter = [](int) { return StillShutterOutcome{StillShutterState::Sent}; };
    steps.collect = [&](int) { return VerifiedWpdStillOriginal(accepted); };
    steps.close = [](int body, VerifiedStillOriginal& result) {
        if (body == 1) throw std::runtime_error("synthetic Close failure");
        result.closed = true;
        const auto deadline = Clock::now();
        ApplyStillDeadline(result, deadline, deadline);
    };
    const auto pair = CaptureStillPairShutterFirstOnce(steps, admitted, Clock::now() + std::chrono::seconds(10));
    Check(pair.published && !pair.complete && pair.holds[0].original_published_and_verified &&
        pair.holds[1].original_published_and_verified && pair.holds[1].notification_read_complete,
        "cleanup erased a verified original or notices, or marked the camera complete");
}

} // namespace

int main() {
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(initialized)) return EXIT_FAILURE;
    int status = EXIT_SUCCESS;
    try {
        MediaAndPerCameraBinding();
        HoldEvidence();
        InterruptedNotifications();
        PublicationIsIndependentOfCleanup();
    } catch (const std::exception& error) {
        std::cerr << "Still capture core: " << error.what() << '\n';
        status = EXIT_FAILURE;
    }
    CoUninitialize();
    return status;
}
