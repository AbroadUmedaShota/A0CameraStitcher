#pragma once

#include <cstdint>
#include <string>

namespace a0::phase0::experimental {

// Why a body whose shutter was acknowledged is known to have made no photograph (#466). Set by the capture core only when it read the
// body's notices to the end (the bounded wait for the image notice ran out, or the body answered out of focus right after the shutter),
// saw no image notice (0xC101) and no card notice (0x4002), read no completion notice, authorized no object and had no failed read. It
// is a fact about the camera's answer, not a guess: nothing else ever sets it, and a body that took a photograph or may have taken one
// never carries it.
enum class CaptureNoPhotograph : std::uint8_t { none, out_of_focus, no_photograph_notice };

// Facts from one body's capture. The capture core reports them without reading or writing hold records.
struct CaptureHoldSignals {
    std::string alias;
    bool shutter_not_sent{};
    bool original_published_and_verified{};
    bool notification_read_complete{};
    bool authorized_import_incomplete{};
    bool shutter_uncertain{};
    bool object_after_failure{};
    bool additional_unattributed_object{};
    bool object_at_preflight{};
    bool card_image{};
    // #466: the shutter was acknowledged and the body is known to have made no photograph (see CaptureNoPhotograph). Declared after the
    // older members so that their designated initializers keep their order.
    CaptureNoPhotograph no_photograph{};
    // #466: a preflight read of this run (the check or the recheck before the shutter) held a completion notice (0xC102 / 0x400D), which the
    // ledger refuses before a shutter. It is the one fact that tells a late photograph of an earlier capture; it decides nothing alone (see
    // camera_hold.hpp QuietKeep, the only place that reads it).
    bool completion_notice_at_preflight{};
    // #466: the first code, in a batch of notices that the preflight ledger refused, that is not on the closed list of codes known to say no
    // photograph exists (wpd_still_core.hpp WpdStillNoticeSaysNoPhotograph). 0: none. Such a code keeps the notices marked unread. It is only
    // written to the diagnostics (`notice_code`); no decision reads it.
    std::uint16_t unclassified_notice_code{};
};

} // namespace a0::phase0::experimental
