#pragma once

// The placement of the two cameras (#463) as the development window reads it: only reads, and through the one reader that the camera agent
// reads it with (ReadAgentRigRecord and ReadAgentCondition of agent_stage2_condition.hpp), so that the window and the Agent draw the same
// placement from the same record and condition. The window writes no record of the placement, sends no press of it and has no button for it; a
// change of the placement is made by the Agent only (a button of the window would make a second writer of the record, which waits for the
// owner's word). The window's own call gives no reader of the record yet (the root of the settings folder is made by the Agent's calibration
// alone), so the placement it reads is the one that the condition says.
// The window draws the joined picture the way the Agent draws it (#464 H-2): the frames in the order of the placement of the condition it read,
// that placement given to the choice, and the same functions (live_composite_frame.hpp: ReduceLivePairInSlots, LiveCompositeChoice::Refresh,
// SnapshotReducedLivePairInSlots). The arrangement of the window is WindowDrawingOf below: with a condition v3 read for the session it is the
// Agent's own (the placement and the counts of AgentCondition, #464 M-12), and the window's mount orientation is used only without one.
//
// This header holds no window, no lock, no thread and no clock. The one place that the window calls the boundary reader is ReadWindowRig.
#include "a0/phase0/experimental/agent_stage2_condition.hpp"
#include "a0/phase0/experimental/live_composite_frame.hpp"
#include "a0/phase0/experimental/rig_layout_text.hpp"

#include <cstddef>
#include <filesystem>
#include <optional>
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

// How the window draws C and what it gives the live registration and the pair capture for it (#464 H-2, M-12).
struct WindowDrawing {
    // The order and the counts of the frames of C (ReduceLivePairInSlots, LiveCompositeChoice::Refresh, SnapshotReducedLivePairInSlots).
    LiveCompositeArrangement arrangement;
    // The one MountOrientation given to the runtime (LiveRuntimeSetup::mount) and to the pair capture's geometry: the condition's (normal for
    // counts that one orientation cannot say, as the condition itself writes) when the arrangement is the condition's, the window's otherwise.
    a0::m2::experimental::MountOrientation mount{a0::m2::experimental::MountOrientation::normal};
    // True when the arrangement is the condition's (the condition v3 that `source` holds is the one the reader drew).
    bool from_condition{false};
    // True when the arrangement is the condition's and the window's mount orientation says other counts: the window draws with the
    // condition's and says so in one line (WindowMountDiffersLine); nothing is refused for it.
    bool mount_differs{false};
};

// The drawing of the window for the condition `source` (the condition read for the session), the reading `read` of the placement
// (ReadWindowRig) and the window's mount orientation `mount` (the mount orientation settings or the command line).
// With a condition v3 that the reader drew (`read` holds the same condition: rig.drawing_sha256 is source's file_sha256), the window takes the
// placement and the counts the Agent takes (AgentCondition::turns, AgentCondition::mount), so a placement turned by 90 or 270 degrees, or
// two cameras turned differently, is drawn as the operator app draws it. When the mount orientation says other counts, the condition is
// drawn and mount_differs is set (#464 M-12: the condition is taken as right). Without such a condition (no condition v3, a reading that
// failed, or a reading of another condition) the counts are the mount orientation's, as the window always turned its frames. Today's
// placement with a mount orientation that agrees gives the arrangement and the mount orientation the window always had.
[[nodiscard]] inline WindowDrawing WindowDrawingOf(const FixedPreviewSource& source, const std::optional<WindowRigRead>& read,
    a0::m2::experimental::MountOrientation mount) {
    namespace m2e = a0::m2::experimental;
    WindowDrawing drawing;
    if (source.loaded_v3 && read && read->condition.Read() && read->condition.rig.drawing_sha256 == source.loaded_v3->file_sha256) {
        drawing.arrangement = LiveCompositeArrangementOf(source, read->condition.turns);
        drawing.mount = read->condition.mount;
        drawing.from_condition = true;
        drawing.mount_differs = !(read->condition.turns == m2e::SideTurnsOfMount(mount));
        return drawing;
    }
    drawing.arrangement = LiveCompositeArrangementOf(source, m2e::SideTurnsOfMount(mount));
    drawing.mount = mount;
    return drawing;
}

// The one line of the log when the window draws with the condition's counts although its mount orientation `file` says others: the mount
// orientation of the window, the placement drawn (aliases and counts only; the counts of the condition's placement are the counts drawn) and
// that the condition was drawn. Nothing is refused for it.
[[nodiscard]] inline std::string WindowMountDiffersLine(const WindowDrawing& drawing, a0::m2::experimental::MountOrientation file) {
    namespace m2e = a0::m2::experimental;
    return "C mount_orientation_differs mount_orientation=" + std::string(m2e::MountOrientationName(file)) + " " +
           m2e::RigLayoutLogFields(drawing.arrangement.placement) + " drawn_with=condition quality_accepted=0";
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
