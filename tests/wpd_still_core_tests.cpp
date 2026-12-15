#include "wpd_still_fake.hpp"
#include "a0/phase0/experimental/wpd_still_persist.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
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

// ---- #458: a refusal by the body's own state reads the notices to their end before it is thrown ----
// A preflight that the body refuses by its own state (not ready, Live View on, a capture setting, no focus, a state that did not settle)
// has sent no shutter. It reads the notice queue to its end once (the two reads of the baseline, 0x90C7 only) and marks the stream as read
// when that finishes and no notice was refused, so that a refusal does not leave the camera held. The refusal that is thrown is the
// original one. The commands are checked as the trace of the synthetic body: "<tag>:<opcode>[(<argument>)]", the tag being '-'.

enum class Thrown { None, State, Focus, Other };
using Trace = std::vector<std::string>;

const std::string kReadyCommand = "-:90c8";
const std::string kLiveCommand = "-:1015(0000d1a2)";
const std::string kQualityCommand = "-:1015(00005004)";
const std::string kSizeCommand = "-:1015(00005003)";
const std::string kMediaCommand = "-:1015(0000d10b)";
const std::string kEventsCommand = "-:90c7";

Trace Joined(Trace head, const Trace& tail) {
    head.insert(head.end(), tail.begin(), tail.end());
    return head;
}

std::vector<WpdStillEvent> Notices(std::initializer_list<WpdStillEvent> events) { return std::vector<WpdStillEvent>(events); }

// Only the commands of the read-only preflight: readiness, the three capture settings, the recording place and the notices.
bool OnlyReadOnlyPreflightCommands(const Trace& trace) {
    return std::ranges::all_of(trace, [](const std::string& entry) {
        return entry == kReadyCommand || entry == kLiveCommand || entry == kQualityCommand || entry == kSizeCommand ||
            entry == kMediaCommand || entry == kEventsCommand;
    });
}

// One preflight of a synthetic body through the product channel, with the faults a case needs.
struct StateRefusalRun {
    Fake body;
    Trace trace;
    std::vector<WpdStillEvent> queue;                    // what the camera holds for the next 0x90C7 read
    std::map<int, std::vector<WpdStillEvent>> arrives;   // notices added to the queue before this 0x90C7 read (0-based)
    int failing_read{-1};                                // this 0x90C7 read fails
    int stop_after_read{-1};                             // the admission ends once this 0x90C7 read was sent
    unsigned not_ready_response{};                       // every readiness answer is this response code
    bool profile_fails{};                                // every property read fails
    bool stopped{};                                      // the admission has ended
    bool with_record{true};

    int event_reads{};
    WpdStillPreflightRecord record;
    Thrown thrown{Thrown::None};
    WpdStillStateRefusal reason{};
    std::string what;

    void Run() {
        body.trace = &trace;
        body.camera_queue = &queue;
        WpdProductStillChannel channel(Session::Preflight, [&](auto* request) -> WpdLiveViewExchange {
            DWORD id{}, code{};
            request->GetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID, &id);
            request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE, &code);
            if (id == WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_READ.pid && code == 0x90c7) {
                const int index = event_reads++;
                if (index == failing_read) throw std::runtime_error("synthetic event read failure");
                if (const auto found = arrives.find(index); found != arrives.end())
                    queue.insert(queue.end(), found->second.begin(), found->second.end());
                if (index == stop_after_read) stopped = true;
            }
            if (profile_fails && id == WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_READ.pid && code == 0x1015)
                throw std::runtime_error("synthetic property read failure");
            if (not_ready_response && id == WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE.pid && code == 0x90c8) {
                trace.push_back(kReadyCommand);
                auto reply = Reply(true);
                reply->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_RESPONSE_CODE, not_ready_response);
                return {S_OK, reply};
            }
            return body.Emulate(request);
        }, admitted, admitted);
        const auto may_continue = [this] { return !stopped; };
        try {
            ReadWpdStillPreflight(channel, may_continue, with_record ? &record : nullptr);
        } catch (const WpdStillStateRefused& error) {
            thrown = Thrown::State;
            reason = error.Reason();
            what = error.what();
        } catch (const WpdStillOutOfFocus& error) {
            thrown = Thrown::Focus;
            what = error.what();
        } catch (const std::exception& error) {
            thrown = Thrown::Other;
            what = error.what();
        }
    }
};

using Tweak = std::function<void(StateRefusalRun&)>;
using Verify = std::function<void(const StateRefusalRun&)>;

struct RefusalCase {
    const char* name;
    Tweak arrange;
    Thrown thrown;
    WpdStillStateRefusal reason;   // when a state refusal is thrown
    const char* text;
    Trace before;                  // the commands up to the refusal, the reads of the notices before it included
};

std::vector<RefusalCase> RefusalCases() {
    const auto refresh = [](StateRefusalRun& run) { run.arrives[0] = Notices({{0x4004, 0}}); };   // StoreAdded: the profile is read again
    return {
        {"Live View on", [](StateRefusalRun& run) { run.body.live_on = true; }, Thrown::State, WpdStillStateRefusal::LiveViewOn,
            "capture requires Live View off", {kReadyCommand, kLiveCommand}},
        {"another quality", [](StateRefusalRun& run) { run.body.bad_quality = true; }, Thrown::State, WpdStillStateRefusal::Quality,
            "capture requires JPEG Fine only; camera settings unchanged", {kReadyCommand, kLiveCommand, kQualityCommand}},
        {"another size", [](StateRefusalRun& run) { run.body.wrong_size = true; }, Thrown::State, WpdStillStateRefusal::Size,
            "capture requires FX JPEG L; camera settings unchanged", {kReadyCommand, kLiveCommand, kQualityCommand, kSizeCommand}},
        {"out of focus", [](StateRefusalRun& run) { run.body.out_of_focus_before_shutter = true; }, Thrown::Focus,
            WpdStillStateRefusal::NotReady, "camera reports OutOfFocus; no automatic AF or shutter retry", {kReadyCommand}},
        {"a state that does not settle", [](StateRefusalRun& run) {
            run.arrives[0] = Notices({{0x4004, 0}});
            run.arrives[2] = Notices({{0x4004, 0}});
        }, Thrown::State, WpdStillStateRefusal::NotSettled, "camera state did not settle after capture profile refresh",
            {kReadyCommand, kLiveCommand, kQualityCommand, kSizeCommand, kEventsCommand, kEventsCommand,
             kReadyCommand, kLiveCommand, kQualityCommand, kSizeCommand, kEventsCommand, kEventsCommand}},
        {"Live View on after the refresh", [refresh](StateRefusalRun& run) {
            refresh(run);
            run.body.live_on_after_refresh = true;
        }, Thrown::State, WpdStillStateRefusal::LiveViewOn, "capture requires Live View off",
            {kReadyCommand, kLiveCommand, kQualityCommand, kSizeCommand, kEventsCommand, kEventsCommand, kReadyCommand, kLiveCommand}},
        {"another quality after the refresh", [refresh](StateRefusalRun& run) {
            refresh(run);
            run.body.bad_quality_after_refresh = true;
        }, Thrown::State, WpdStillStateRefusal::Quality, "capture requires JPEG Fine only; camera settings unchanged",
            {kReadyCommand, kLiveCommand, kQualityCommand, kSizeCommand, kEventsCommand, kEventsCommand, kReadyCommand, kLiveCommand,
             kQualityCommand}},
    };
}

void ExpectRefusal(const StateRefusalRun& run, const RefusalCase& item) {
    Check(run.thrown == item.thrown && (item.thrown != Thrown::State || run.reason == item.reason) && run.what == item.text, item.name);
    Check(run.body.shutters == 0 && run.body.object_reads == 0 && OnlyReadOnlyPreflightCommands(run.trace), item.name);
}

void StateRefusalsReadTheirNotices() {
    const Trace two_reads{kEventsCommand, kEventsCommand};
    for (const auto& item : RefusalCases()) {
        // The reads of the notices that the refusal came after (the baseline, and the second one when the profile was read again).
        const int first = static_cast<int>(std::ranges::count(item.before, kEventsCommand));
        const auto polls_after = [first](int extra) { return static_cast<unsigned>(first + extra); };
        const auto run_case = [&](const Tweak& tweak, const Verify& verify) {
            StateRefusalRun run;
            item.arrange(run);
            tweak(run);
            run.Run();
            ExpectRefusal(run, item);
            verify(run);
        };

        // (a) The two reads end with nothing refused: the stream is marked as read, the refusal is the original one, no object or card notice.
        run_case([](StateRefusalRun&) {}, [&](const StateRefusalRun& run) {
            Check(run.trace == Joined(item.before, two_reads) && run.event_reads == first + 2 && run.record.polls == polls_after(2), item.name);
            Check(run.record.holds.notification_read_complete && !run.record.holds.object_at_preflight && !run.record.holds.card_image,
                item.name);
        });
        // The same without a record to fill: the same reads, nothing to mark.
        run_case([](StateRefusalRun& run) { run.with_record = false; }, [&](const StateRefusalRun& run) {
            Check(run.trace == Joined(item.before, two_reads) && run.event_reads == first + 2, item.name);
        });
        // (b) An image notice, a card notice or both in the first read, or an image notice in the second: the stream stays unread and the
        // facts of the notice are kept; the first refused notice ends the reading.
        run_case([&](StateRefusalRun& run) { run.arrives[first] = Notices({{0xc101, run.body.handle}}); }, [&](const StateRefusalRun& run) {
            Check(!run.record.holds.notification_read_complete && run.record.holds.object_at_preflight && !run.record.holds.card_image &&
                run.event_reads == first + 1, item.name);
        });
        run_case([&](StateRefusalRun& run) { run.arrives[first] = Notices({{0x4002, 0}}); }, [&](const StateRefusalRun& run) {
            Check(!run.record.holds.notification_read_complete && !run.record.holds.object_at_preflight && run.record.holds.card_image &&
                run.event_reads == first + 1, item.name);
        });
        run_case([&](StateRefusalRun& run) { run.arrives[first] = Notices({{0xc101, run.body.handle}, {0x4002, 0}}); },
            [&](const StateRefusalRun& run) {
                Check(!run.record.holds.notification_read_complete && run.record.holds.object_at_preflight && run.record.holds.card_image,
                    item.name);
            });
        run_case([&](StateRefusalRun& run) { run.arrives[first + 1] = Notices({{0xc101, run.body.handle}}); }, [&](const StateRefusalRun& run) {
            Check(!run.record.holds.notification_read_complete && run.record.holds.object_at_preflight &&
                run.event_reads == first + 2, item.name);
        });
        // A notice that the ledger refuses and that is no image or card (a completion left over from an earlier capture) also leaves it unread.
        run_case([&](StateRefusalRun& run) { run.arrives[first] = Notices({{0xc102, 0}}); }, [&](const StateRefusalRun& run) {
            Check(!run.record.holds.notification_read_complete && !run.record.holds.object_at_preflight && !run.record.holds.card_image,
                item.name);
        });
        // (c) A read that fails, in the first or the second place, or a deadline or stop in between: unread, and no error but the original.
        run_case([&](StateRefusalRun& run) { run.failing_read = first; }, [&](const StateRefusalRun& run) {
            Check(!run.record.holds.notification_read_complete && run.event_reads == first + 1 && run.record.polls == polls_after(0), item.name);
        });
        run_case([&](StateRefusalRun& run) { run.failing_read = first + 1; }, [&](const StateRefusalRun& run) {
            Check(!run.record.holds.notification_read_complete && run.event_reads == first + 2 && run.record.polls == polls_after(1), item.name);
        });
        run_case([&](StateRefusalRun& run) { run.stop_after_read = first; }, [&](const StateRefusalRun& run) {
            Check(!run.record.holds.notification_read_complete && run.event_reads == first + 1 && run.record.polls == polls_after(1), item.name);
        });
    }

    // A body that is busy for the whole 10 s wait is refused as not ready, after the same two reads. (It takes the whole wait, so only the
    // clean read is run.)
    {
        StateRefusalRun run;
        run.not_ready_response = 0x2019;
        run.Run();
        const auto commands = run.trace.size();
        Check(run.thrown == Thrown::State && run.reason == WpdStillStateRefusal::NotReady && run.what == "still camera not ready" &&
            commands > 2 && run.trace[commands - 1] == kEventsCommand && run.trace[commands - 2] == kEventsCommand &&
            std::ranges::count(run.trace, kReadyCommand) == static_cast<std::ptrdiff_t>(commands - 2),
            "a body that stays busy is refused as not ready after two reads of the notices");
        Check(run.event_reads == 2 && run.record.polls == 2 && run.record.holds.notification_read_complete &&
            run.body.shutters == 0 && OnlyReadOnlyPreflightCommands(run.trace), "a refusal as not ready marks the stream as read");
    }
}

// The preflight that passes sends the commands it sent before, in the same order and number, and a failure that is not the camera's own
// answer adds no read and leaves the stream unread (so the camera stays held).
void PassingAndUntypedPreflightsAreNotChanged() {
    {
        StateRefusalRun run;
        run.Run();
        Check(run.thrown == Thrown::None && run.event_reads == 2 && run.record.polls == 2 && !run.record.refresh &&
            run.record.holds.notification_read_complete &&
            run.trace == Trace{kReadyCommand, kLiveCommand, kQualityCommand, kSizeCommand, kEventsCommand, kEventsCommand, kMediaCommand},
            "a preflight that passes reads the profile, the notices twice and the recording place, as it did");
    }
    {
        StateRefusalRun run;
        run.arrives[0] = Notices({{0x4004, 0}});
        run.Run();
        Check(run.thrown == Thrown::None && run.event_reads == 4 && run.record.polls == 4 && run.record.refresh &&
            run.record.holds.notification_read_complete &&
            run.trace == Trace{kReadyCommand, kLiveCommand, kQualityCommand, kSizeCommand, kEventsCommand, kEventsCommand,
                kReadyCommand, kLiveCommand, kQualityCommand, kSizeCommand, kEventsCommand, kEventsCommand, kMediaCommand},
            "a preflight with one refresh reads the profile and the notices twice each, as it did");
    }
    // The recording place is refused after the stream was marked as read, with no read added.
    {
        StateRefusalRun run;
        run.body.recording_media = {0};
        run.Run();
        Check(run.thrown == Thrown::State && run.reason == WpdStillStateRefusal::RecordingMedia && run.event_reads == 2 &&
            run.record.holds.notification_read_complete,
            "a refusal of the recording place adds no read and keeps the stream marked as read");
    }
    // A readiness answer that is neither ready nor busy: the untyped failure it was, with no read and the stream unread.
    {
        StateRefusalRun run;
        run.not_ready_response = 0x2002;
        run.Run();
        Check(run.thrown == Thrown::Other && run.what == "still camera not ready" && run.event_reads == 0 &&
            !run.record.holds.notification_read_complete && run.body.shutters == 0,
            "a readiness answer that is not a state refusal reads no notices");
    }
    // A property read that fails (the transport), a notice that the ledger refuses on the baseline, and an admission that has ended.
    {
        StateRefusalRun run;
        run.profile_fails = true;
        run.Run();
        Check(run.thrown == Thrown::Other && run.event_reads == 0 &&
            !run.record.holds.notification_read_complete, "a failed property read reads no notices");
    }
    {
        StateRefusalRun run;
        run.arrives[0] = Notices({{0xc102, 0}});
        run.Run();
        Check(run.thrown == Thrown::Other && run.event_reads == 1 && !run.record.holds.notification_read_complete &&
            run.trace == Trace{kReadyCommand, kLiveCommand, kQualityCommand, kSizeCommand, kEventsCommand},
            "a notice refused on the baseline stops the preflight as it did, with the stream unread");
    }
    {
        StateRefusalRun run;
        run.stopped = true;
        run.Run();
        Check(run.thrown == Thrown::Other && run.what == "still transaction deadline/stop" && run.event_reads == 0 && run.trace.empty(),
            "an admission that has ended sends nothing");
    }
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
        PassingAndUntypedPreflightsAreNotChanged();
        StateRefusalsReadTheirNotices();
    } catch (const std::exception& error) {
        std::cerr << "Still capture core: " << error.what() << '\n';
        status = EXIT_FAILURE;
    }
    CoUninitialize();
    return status;
}
