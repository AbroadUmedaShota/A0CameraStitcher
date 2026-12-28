#pragma once

// The boundary between the v3 session and the one-button recalibration of the Agent (#351, #439). Declarations only: this header holds no
// code of the calibration and reads none of its parts (the flow, the desk, the job, the confirmation, the reader of the mark, the sinks). The
// build selects the translation unit that implements the factory: the standard Agent gets an empty boundary (no operation `calibration`, no
// press `Recalibration`, and none of the calibration's parts linked), the dedicated build (A0_BUILD_WPD_CAMERA_AGENT_RECALIBRATION) gets the
// desk of the calibration behind these functions (src/phase0/wpd_agent_recalibration.cpp).
//
// Every function is called by the session under the host lock, by one thread at a time; the boundary holds no lock of its own. The session
// gives what it knows of itself (WpdAgentRecalibrationSessionFacts) and begins the shots itself, through its own capture path; the boundary
// answers in the pipe's types and in the capture's. Every sentence comes from the calibration's own texts (recalibration_text.hpp): the
// session makes none.
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/phase0/experimental/agent_rig_layout_parts.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_calibration.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_capture_job.hpp"
#include "a0/phase0/record_store/agent_records.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::phase0 {
class HardwareProcessLease;

namespace experimental {

// What the stage 3 session reads to fill the facts of the calibration flow. Every field is computed in the session's CalibrationFacts() alone.
struct WpdAgentStage3CalibrationFacts {
    bool capture_running{};          // a capture runs, its close was not confirmed, or a recording destination preparation holds the cameras
    bool live_running{};             // every camera live (allLive), the close of the last capture was confirmed, no preparation holds them
    bool composite_ready{};          // the drawn view can be frozen and no focus press holds a camera (CaptureRefusal's `ready`)
    bool hold_record_unreadable{};
    bool camera_hold{};
    bool settings_write_hold{};      // the record of an earlier write blocks capture, or the settings screen reads or writes
    bool sessions_closed{};          // allStopped (SessionsClosed): the job's live_view_stopped and the commit's check 4
    std::string registration_sha256; // MapDigest()
};

// What the session gives the calibration at each step.
struct WpdAgentRecalibrationSessionFacts {
    WpdAgentStage3CalibrationFacts stage3;
    // The condition that the live session read at its last start: its SHA-256 (empty: no condition was read) and its revision (empty: none,
    // or a revision out of the pipe's range).
    std::string condition_sha256;
    // The SHA-256 of the condition on disk when the live session read it but cannot draw it at the placement in force (layout_uncovered); empty
    // otherwise. It is never set together with condition_sha256. The calibration then starts from the two photographs it takes, and the
    // condition on disk is the revision it is made from.
    std::string uncovered_condition_sha256;
    std::optional<std::uint32_t> sequence_in_force;
    // The position that the live view is drawn with was set by hand (placement.source is manual).
    bool position_set_by_hand{};
    // The placement of the two bodies in force, when the stage 2 session says one. Only the rows of the way in read it (a warning before the
    // shots when the bodies are turned one by an odd and one by an even count of quarter turns); nothing is refused by it.
    std::optional<a0::m2::experimental::RigPlacement> placement;
};

// The kinds of the presses that are not the calibration's (the flow's RecalibrationOtherPress). The session maps each press to its kind in
// one switch (WpdCameraAgentV3Session::CalibrationKindOf).
enum class WpdAgentRecalibrationPressKind : unsigned char {
    stop_live,       // StopLive
    holds_cameras,   // CameraSettings, PrepareRecordingDestination
    other,           // every other press
};

// A press that the calibration refuses while it is open: the code (one the press may carry) and the calibration's sentence for its row.
struct WpdAgentRecalibrationRefusal {
    WpdAgentV3PressCode code{WpdAgentV3PressCode::CaptureRunning};
    std::string sentence;
};

// The end of a Recalibration press. `refusal` empty: taken. `resume_live`: the flow asks for Live to be started once (the session's
// ResumeLiveOnce); it can be set for a refusal too (the drawing's shot under another condition goes back to the guide).
struct WpdAgentRecalibrationPressEnd {
    std::optional<WpdAgentV3PressCode> refusal;
    bool resume_live{};
};

// What came of beginning a calibration shot. `refusal` empty: begun. Otherwise the refusal, and nothing was begun. `sentence`: what the
// refusal row says when the code alone does not tell the reason (the PC has no room for a pair, #469); empty: the sentence of the code.
// It is made from a code alone and read as a code alone, for a caller that has no sentence to give or to take.
struct WpdAgentRecalibrationShotBegin {
    std::optional<WpdAgentV3PressCode> refusal;
    std::string sentence;

    WpdAgentRecalibrationShotBegin(std::optional<WpdAgentV3PressCode> code = std::nullopt) : refusal(code) {}
    WpdAgentRecalibrationShotBegin(WpdAgentV3PressCode code, std::string text = {}) : refusal(code), sentence(std::move(text)) {}
    operator std::optional<WpdAgentV3PressCode>() const { return refusal; }
};

// Begins a calibration shot through the session's capture path (the same gate, holds, settings check, room on the disk and deadline as a pair
// capture).
using WpdAgentRecalibrationBeginShot = std::function<WpdAgentRecalibrationShotBegin(WpdAgentCapturePurpose)>;

// Makes the composite of the drawing's pair after the decision: the same compose as a pair capture, on the two verified originals of the
// shot. `used_condition`: the condition that was written and read again after the person used the calibration (empty: the frozen view of the
// shot). `seam_view`: the answer to seamView of the composite (empty when no composite was saved). Given by the Agent's main, which holds the
// capture's code; the calibration's parts do not read it. Called on the calibration's worker; it never uses a camera.
// `remake` (#471): what the hand adjustment of the result needs of that composite (the basis that a pair capture leaves, made by the same
// lines); empty when no composite was saved or the basis cannot be made. The desk hands it on with the composite and does not read it.
using WpdAgentRecalibrationCompose = std::function<WpdAgentV3Result(const WpdAgentCalibrationShot& shot,
    const std::optional<a0::m2::experimental::LoadedFixedCompositeConditionV3>& used_condition, WpdAgentStillClock::time_point deadline,
    std::optional<WpdAgentV3SeamView>& seam_view, std::optional<WpdAgentRemakeBasis>& remake)>;

// What a tick of the calibration gives the session.
struct WpdAgentRecalibrationAdvance {
    bool resume_live{};
    // A composite of the drawing's pair (calibration_decided after a decision, or calibration_drawing for a pair that only a deadline or a hold
    // stopped), with its rows of the calibration: the session shows it as the capture's result.
    std::optional<WpdAgentV3Result> composed;
    WpdAgentCapturePurpose composed_purpose{WpdAgentCapturePurpose::calibration_decided};
    std::optional<WpdAgentV3SeamView> seam_view;   // with `composed`: the answer to seamView of that composite
    // With `composed` (#471): what the hand adjustment of that result needs (empty: it is not offered for it).
    std::optional<WpdAgentRemakeBasis> remake;
    // With `composed` (#471): the SHA-256 of the condition that the calibration read from the settings folder as the one in force when it
    // began to compose (empty: none was read). The live session still holds the condition of its last start then, so the session cannot ask
    // it whether the composite's condition is the one in force.
    std::string condition_in_force_sha256;
    // A revision of the condition was written in this tick, or may have been placed by a commit that stopped after its write began (#304).
    // The session has the view of the placement read the condition again exactly then; a flow that ends without it (abandoned, refused, a
    // pair that could not be composed) leaves the condition that was read as it is.
    bool condition_written{};
};

// ---- The keeping of a position set by hand as the calibration (#471) ----
// A person sets the position of the right picture with the arrows of the result's hand adjustment and presses the keep: the pose that the
// preview drew becomes the base pose of the next revision (kind manual-adjustment), which the live view and the next captures draw with. The
// session decides whether the press is taken (a result with a preview that moved, no capture, no calibration, no settings screen at work);
// the host behind `keep_hand` reads the revision in force and its profile, makes the record (MakeHandRevision of the library) and writes it
// through the entrance that the calibration's confirmation writes through, which asks again at the write whether the parent is still in
// force. Nothing of a camera is touched.
enum class WpdAgentHandKeepEnd {
    kept,                 // the revision was placed: `sequence` and `revision_sha256` are its number and the SHA-256 of its file
    no_revision,          // no condition v3 in force could be read (or the settings folder could not be reached)
    condition_changed,    // the revision in force is not the one that the result was made with
    profile_unreadable,   // the profile of the revision in force could not be read as the record names it
    nothing_to_keep,      // the pose is the base pose of the revision in force
    outside_range,        // the pose is outside the pose range of the revision: a reader would not draw with such a record
    not_covered,          // the two cameras do not cover the output or the seam at the pose
    record_refused,       // the record could not be made (a pose that is not finite, a record that does not validate)
    write_failed,         // the write did not end as placed; see may_be_written
};
struct WpdAgentHandKeepRequest {
    std::string condition_sha256;                                        // WpdAgentRemakeBasis::condition_sha256 of the result
    a0::m2::experimental::content_registration::PoseParameters pose;     // the pose of the right picture that the preview drew
    a0::m2::experimental::SurfacePlane surface{};                        // the paper surface that the preview drew with (all zero: none)
    unsigned threads{1};                                                 // of the cover check (1..256)
};
struct WpdAgentHandKeepOutcome {
    WpdAgentHandKeepEnd end{WpdAgentHandKeepEnd::no_revision};
    std::uint32_t sequence{};
    std::string revision_sha256;
    // What the record says was entered, measured from the base pose of the revision in force at the middle of the seam: set once the profile
    // was read (zero before).
    double seam_dx_px{};
    double seam_dy_px{};
    double rotation_deg{};
    double maximum_seam_displacement_px{};
    // How far the position that was kept is, along the seam, from the one that the preview drew (output px, SeamDifferencePx): 0 for a
    // position without a paper surface; with one, what the slope of the paper leaves (the height goes into the kept pose).
    double seen_difference_px{};
    // The write was begun: whatever `end` says, a revision may stand in the settings folder, and the caller reads the condition again.
    bool may_be_written{};
};
// Runs on the caller's thread (the session calls it from a worker: the cover check takes a moment). Never throws.
using WpdAgentHandKeep = std::function<WpdAgentHandKeepOutcome(const WpdAgentHandKeepRequest&)>;

struct WpdAgentRecalibrationBoundary {
    // The answer to the optional operation `calibration`.
    std::function<WpdAgentV3Calibration(const WpdAgentRecalibrationSessionFacts&)> state;
    // A Recalibration press that passed the session's prefix (a recording destination preparation, a pair capture and a busy settings screen
    // refuse it before). A shot that the flow asks for is begun through `begin_shot` before the step is taken.
    std::function<WpdAgentRecalibrationPressEnd(const WpdAgentV3Request&, const WpdAgentRecalibrationSessionFacts&,
        const WpdAgentRecalibrationBeginShot& begin_shot)> press;
    // The end of a calibration shot (the session's TakeCalibrationShot), with the rows of that shot: the rows that say why a failed shot
    // failed, and for any shot the warning of how it was taken (#426: with Live View stopped and closed first). Empty for a shot that has
    // nothing to say. True: Live is started once.
    std::function<bool(WpdAgentCalibrationShot, std::vector<WpdAgentV3Row> shot_rows, const WpdAgentRecalibrationSessionFacts&)> shot_ended;
    // True while the flow waits for the drawing or for its worker (the job, the commit, the composite): `advance` has something to look at.
    std::function<bool()> advancing;
    std::function<WpdAgentRecalibrationAdvance(const WpdAgentRecalibrationSessionFacts&)> advance;
    // A press of another kind while the calibration is open. Empty: the calibration does not refuse it (the press's own rules decide).
    std::function<std::optional<WpdAgentRecalibrationRefusal>(WpdAgentRecalibrationPressKind)> other_press;
    // The flow holds the cameras' place: it composes, computes, waits for a decision or writes (Live is stopped and stays stopped).
    std::function<bool()> holds_live;
    // The flow composes the drawing's pair.
    std::function<bool()> composing;
    // The job of a pair capture, given the mark of the calibration of the condition that the composite is made with: a composite made while that
    // mark is on the side of "unchecked" carries the row `calibrationMark`. The second argument is that condition, the SHA-256 of the condition
    // that the live session draws with at the moment of the press (the frozen view of the capture is a copy of it); empty: no condition v3 is
    // drawn, and the job is returned as it was, like any other job.
    std::function<WpdAgentStillCaptureJob(WpdAgentStillCaptureJob, std::string_view)> mark_pair_job;
    // Asks the worker of the calibration to stop. Never blocks.
    std::function<void()> stop;
    // Waits for the worker of the calibration to end (it reads saved files and writes through its sinks; it never uses a camera).
    std::function<void()> wait;
    // The placement of the two cameras (#463): the reader and the writer of its record under the settings root that the calibration's product
    // boundaries make at the start (no other root is made for it), and the maker of the condition of a placement that is not the condition's own
    // (the calibration's library). The main gives them to the stage 2 session (InstallAgentRigLayout). Not part of supported(): an empty
    // boundary, and the standard Agent's, has none of them.
    AgentRigLayoutParts rig_layout;
    // The keeping of a position set by hand as the calibration (#471), made by the calibration's product boundaries over the same settings
    // folder. Not part of supported(): an empty boundary, and the standard Agent's, has none, and the session then offers no keep.
    WpdAgentHandKeep keep_hand;

    // An empty boundary has no operation and no press.
    [[nodiscard]] bool supported() const noexcept {
        return static_cast<bool>(state) && static_cast<bool>(press) && static_cast<bool>(shot_ended) && static_cast<bool>(advancing) &&
            static_cast<bool>(advance) && static_cast<bool>(other_press) && static_cast<bool>(holds_live) && static_cast<bool>(composing) &&
            static_cast<bool>(mark_pair_job) && static_cast<bool>(stop) && static_cast<bool>(wait);
    }
};

// The build selects the implementation of this factory. The standard Agent receives an empty boundary and links none of the calibration's
// parts. A lease that this process does not hold gives an empty boundary as well, and so does an empty `parent_alive`, `log` or `compose_pair`.
// `records` is the root of the capture records; the settings folder of the calibration is the one of the same known folder. `compose_pair` is
// the compose of the drawing's pair (WpdAgentRecalibrationCompose); the standard Agent ignores it.
WpdAgentRecalibrationBoundary MakeWpdAgentRecalibration(
    const HardwareProcessLease& lease, const record_store::TrustedRecordRoot& records, std::chrono::steady_clock::time_point expires,
    std::function<bool()> parent_alive, std::function<void(std::string_view)> log, WpdAgentRecalibrationCompose compose_pair);

} // namespace experimental
} // namespace a0::phase0
