// The boundaries of the rig layout record that a host gives the stage 2 session (#463), apart from the condition reader, so that a header
// that only carries them (the calibration boundary of the v3 session) does not read the composite preview or the live view map.
#pragma once

#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/rig_placement.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace a0::phase0::experimental {

// What the layout record of the settings folder gave (read once by the host, at the first need).
struct AgentRigRecord {
    a0::m2::experimental::RigLayoutRecordState state{a0::m2::experimental::RigLayoutRecordState::none};
    std::uint32_t number{0};   // the number of the highest record that was read (0 when none)
    std::optional<a0::m2::experimental::RigPlacement> placement;   // set exactly when state is read
};

// What the host's reader of the layout record found: the store's answer (ReadRigLayout of record_store/agent_settings.hpp) carried over as it
// is by the host that holds the trusted root, so that this header does not read the store's settings entrance. `bytes` are those of the
// highest record when `state` is read; `newest_number` is its number (0 when there is none).
struct AgentRigLayoutFolder {
    a0::m2::experimental::RigLayoutRecordState state{a0::m2::experimental::RigLayoutRecordState::none};
    std::vector<unsigned char> bytes;
    std::uint32_t newest_number{0};
};

// The one reader of the layout record. `reader` is the host's boundary to the record store (ReadRigLayout behind a trusted root); an empty one
// means "no record". Never throws: a record that cannot be parsed, whose sequence is not its number or whose placement the stage does not
// support is `unreadable`.
using AgentRigLayoutReader = std::function<AgentRigLayoutFolder()>;
// The one writer of the layout record: the host's boundary to the record store (PublishRigLayoutExclusive behind a trusted root). It takes the
// number of the record and the text of the record, and says whether the record was placed. An empty one places nothing.
using AgentRigLayoutWriter = std::function<bool(std::uint32_t number, const std::string& record_text)>;
// The maker of the condition of a placement that is not the condition's own (MakeProvisionalConditionForView of rig_placement.hpp, with the
// raster and the seam that the calibration makes its revisions with; a camera turned a quarter has its range decided anew, #470). It lives in the library of the calibration, which only the build with the
// calibration links: the host that has it gives it, and an empty one makes nothing (such a placement is then layout_uncovered).
using AgentProvisionalConditionMaker = std::function<a0::m2::experimental::ProvisionalOutcome(
    const a0::m2::experimental::LoadedFixedCompositeConditionV3& in_force, std::string_view in_force_profile_bytes,
    const a0::m2::experimental::RigPlacement& placement)>;
// The three boundaries of the placement that a host gives the stage 2 session (InstallAgentRigLayout of wpd_agent_product_still.hpp). An empty
// member gives nothing (see each type above).
struct AgentRigLayoutParts {
    AgentRigLayoutReader reader;
    AgentRigLayoutWriter writer;
    AgentProvisionalConditionMaker provisional;
};

}  // namespace a0::phase0::experimental
