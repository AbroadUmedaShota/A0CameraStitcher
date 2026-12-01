#pragma once

#include <string>

namespace a0::phase0::experimental {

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
};

} // namespace a0::phase0::experimental
