#pragma once

// The placement of the two cameras (#463) as the development window reads it: only reads, and through the one reader that the camera agent
// reads it with (ReadAgentRigRecord and ReadAgentCondition of agent_stage2_condition.hpp), so that the window and the Agent draw the same
// placement from the same record and condition. The window writes no record of the placement, sends no press of it and has no button for it; a
// change of the placement is made by the Agent only (stage 3 brings the buttons here). The window's own call gives no reader of the record
// yet (the root of the settings folder is made by the Agent's calibration alone), so the placement it reads is the one that the condition says.
// The window's merge loop gives the frames with CAM-A at the left, so it draws the joined picture only for a condition that puts CAM-A at the
// left; for one that puts CAM-B at the left it says why and draws none (#464 H-2, live_composite_frame.hpp: LiveCompositePlacementRefusal).
//
// This header holds no window, no lock, no thread and no clock. The one place that the window calls the boundary reader is ReadWindowRig.
#include "a0/phase0/experimental/agent_stage2_condition.hpp"
#include "a0/phase0/experimental/rig_layout_text.hpp"

#include <cstddef>
#include <filesystem>
#include <string>

namespace a0::phase0::experimental {

// What one reading of the settings folder gave the window.
struct WindowRigRead {
    // The answer of the boundary reader. `condition.Read()` is true when a condition can be drawn; for a placement that is not the
    // condition's, `condition.source.loaded_v3` is the condition made in memory for it (never written).
    AgentCondition condition;
    // The placement in force, for the words of the window: today's placement unless the reader fixed another one.
    a0::m2::experimental::RigPlacement placement;

    // True when the window draws with the condition made in memory for the placement instead of the condition file.
    [[nodiscard]] bool Provisional() const noexcept { return condition.Read() && condition.rig.provisional; }
};

// The one call of the boundary reader from the window. `reader` is the window's boundary to the record store (an empty one means "no
// record"); `provisional` is the maker of the condition of a placement that is not the condition's own (an empty one makes none, and such a
// placement is layout_uncovered). The reader's answer is kept whole; nothing is written and nothing is sent.
[[nodiscard]] inline WindowRigRead ReadWindowRig(const std::filesystem::path& folder,
    const a0::m2::experimental::FixedCompositeSha256& hash, const AgentRigLayoutReader& reader,
    const AgentProvisionalConditionMaker& provisional = {}) noexcept {
    WindowRigRead read;
    try {
        read.condition = ReadAgentCondition(folder, hash, ReadAgentRigRecord(reader), std::nullopt, provisional);
        if (read.condition.Read() || read.condition.code == AgentConditionCode::layout_uncovered) {
            read.placement = read.condition.rig.placement;
        }
    } catch (...) {
        read = WindowRigRead{};
    }
    return read;
}

// The name of a camera in a heading of the window: the alias and the side it is shown at, "CAM-A（左）" for today's placement (the words the
// window has always had), "CAM-B（左）" when CAM-B is the camera on the left. `registered_index` is the camera's place in the window's own
// lists (0 CAM-A, 1 CAM-B), which the window keeps in alias order.
[[nodiscard]] inline std::string WindowCameraHeading(const a0::m2::experimental::RigPlacement& placement, std::size_t registered_index) {
    namespace m2e = a0::m2::experimental;
    const m2e::RigBody body = m2e::RigBodyAtRegisteredIndex(registered_index);
    return std::string(m2e::RigBodyAlias(body)) + std::string(rig_layout_text::kAliasOpen) +
           std::string(rig_layout_text::SideInitial(m2e::SideOf(placement, body))) + std::string(rig_layout_text::kAliasClose);
}

} // namespace a0::phase0::experimental
