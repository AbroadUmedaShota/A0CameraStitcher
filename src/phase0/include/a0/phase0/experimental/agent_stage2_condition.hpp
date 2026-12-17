#pragma once
// The reading of the fixed composite condition by the stage 2 Camera Agent: once per StartLive, from the settings folder, with the same reader
// as the development preview (LoadFixedPreviewSource, which is SelectFixedComposite, the function the pair capture uses) and the same reader of
// the mount orientation. The settings folder is the one boundary with the outside: the product passes AgentSettingsFolder(), a camera-free test
// passes a folder of its own. The profile beside the condition and the mount orientation file are read from the same folder, through the same
// boundary.
//
// What leaves this header: a code from a fixed table and the sentence of that code. The text of an exception (which can carry a path and so the
// user's name) never leaves it, and neither does the condition's SHA-256: the hash is kept for comparison only, and a log line carries at most
// its first eight hex digits (AgentConditionTag).
//
// This header holds no window, no lock, no thread, no clock and no environment variable. It does not write anything.
#include "a0/m2/experimental/fixed_composite_condition.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v2.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/mount_orientation.hpp"
#include "a0/m2/experimental/rig_placement.hpp"
#include "a0/phase0/experimental/fixed_composite_preview.hpp"
#include "a0/phase0/experimental/live_composite_frame.hpp"
#include "a0/phase0/experimental/preview_mount_settings.hpp"
#include "a0/phase0/experimental/rig_layout_text.hpp"
#include "a0/phase0/experimental/wpd_agent_paths.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace a0::phase0::experimental {

// Why the Agent has, or has not, a condition to draw the composite with. `read` is the only code with a condition.
enum class AgentConditionCode {
    read,
    absent,
    invalid,
    orientation_differs,
    size_differs,
    seam_outside_overlap,
    profile_absent,
    profile_differs,
    pose_outside_envelope,
    not_v3,
    mount_unreadable,
    unreadable,
    // The placement in force (a record, or a swap) has no composite that can be made for it (no overlap, or a condition that does not
    // pass the checks). The cameras are not stopped: only the composite is not drawn.
    layout_uncovered,
};

struct AgentConditionCodeName {
    AgentConditionCode code;
    std::string_view log_code;
};
inline constexpr std::array<AgentConditionCodeName, 13> kAgentConditionCodes{{
    {AgentConditionCode::read, "read"},
    {AgentConditionCode::absent, "absent"},
    {AgentConditionCode::invalid, "invalid"},
    {AgentConditionCode::orientation_differs, "orientation-differs"},
    {AgentConditionCode::size_differs, "size-differs"},
    {AgentConditionCode::seam_outside_overlap, "seam-outside-overlap"},
    {AgentConditionCode::profile_absent, "profile-absent"},
    {AgentConditionCode::profile_differs, "profile-differs"},
    {AgentConditionCode::pose_outside_envelope, "pose-outside-envelope"},
    {AgentConditionCode::not_v3, "not-v3"},
    {AgentConditionCode::mount_unreadable, "mount-unreadable"},
    {AgentConditionCode::unreadable, "unreadable"},
    {AgentConditionCode::layout_uncovered, "layout-uncovered"},
}};

// The code of a log line (ASCII, fixed).
[[nodiscard]] inline std::string_view AgentConditionLogCode(AgentConditionCode code) noexcept {
    for (const auto& entry : kAgentConditionCodes) {
        if (entry.code == code) return entry.log_code;
    }
    return "unreadable";
}

// The sentence of a code (UTF-8, fixed; empty for `read`). Where the development preview has a sentence for the same refusal, it is that
// sentence (FixedPreviewUnavailableText), so that the two screens say the same thing for the same file.
[[nodiscard]] inline std::string AgentConditionText(AgentConditionCode code) {
    using S = a0::m2::experimental::FixedCompositeSkip;
    const auto preview = [](S skip) { return LiveCompositeUtf8Of(FixedPreviewUnavailableText(skip)); };
    switch (code) {
    case AgentConditionCode::read: return {};
    case AgentConditionCode::absent: return "固定の合成条件がありません。つないだ映像は出しません";
    case AgentConditionCode::invalid: return preview(S::condition_invalid);
    case AgentConditionCode::orientation_differs: return preview(S::orientation_differs);
    case AgentConditionCode::size_differs: return preview(S::size_differs);
    case AgentConditionCode::seam_outside_overlap: return preview(S::seam_outside_overlap);
    case AgentConditionCode::profile_absent: return preview(S::profile_absent);
    case AgentConditionCode::profile_differs: return preview(S::profile_differs);
    case AgentConditionCode::pose_outside_envelope: return preview(S::pose_outside_envelope);
    case AgentConditionCode::not_v3:
        return "固定の合成条件が、この画面で使える形（v3）ではありません。つないだ映像は出しません。設置の時に作り直してください";
    case AgentConditionCode::mount_unreadable:
        return "取り付けの向きの設定を読めません。つないだ映像は出しません。設置の時に作り直してください";
    case AgentConditionCode::unreadable:
        return "固定の合成条件を読めませんでした。つないだ映像は出しません";
    case AgentConditionCode::layout_uncovered: return std::string(rig_layout_text::kCannotDrawLine);
    }
    return "固定の合成条件を読めませんでした。つないだ映像は出しません";
}

[[nodiscard]] inline AgentConditionCode AgentConditionCodeOf(a0::m2::experimental::FixedCompositeSkip skip) noexcept {
    using S = a0::m2::experimental::FixedCompositeSkip;
    switch (skip) {
    case S::condition_absent: return AgentConditionCode::absent;
    case S::condition_invalid: return AgentConditionCode::invalid;
    case S::orientation_differs: return AgentConditionCode::orientation_differs;
    case S::size_differs: return AgentConditionCode::size_differs;
    case S::seam_outside_overlap: return AgentConditionCode::seam_outside_overlap;
    case S::profile_absent: return AgentConditionCode::profile_absent;
    case S::profile_differs: return AgentConditionCode::profile_differs;
    case S::pose_outside_envelope: return AgentConditionCode::pose_outside_envelope;
    }
    return AgentConditionCode::unreadable;
}

// The first eight hex digits of a SHA-256, the only form of a hash that a log line of the Agent carries. Anything that is not 64 hex digits
// gives "none".
[[nodiscard]] inline std::string AgentConditionTag(std::string_view sha256) {
    if (sha256.size() != 64) return "none";
    for (const char c : sha256) {
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (!hex) return "none";
    }
    return std::string(sha256.substr(0, 8));
}

// The first step of a log line of the stage 2 lanes: every run of 64 or more hex digits (a SHA-256, which the shared parts of the live C write
// whole) is cut to its first eight digits. Nothing else is changed. The line then goes to the host's Log, which is the Agent's own filter of a
// log line (wpd_agent_log_line.hpp); this function has a name of its own so that the two never stand for each other.
[[nodiscard]] inline std::string AgentShortHashes(std::string_view line) {
    const auto hex = [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); };
    std::string out;
    out.reserve(line.size());
    std::size_t index = 0;
    while (index < line.size()) {
        std::size_t end = index;
        while (end < line.size() && hex(line[end])) ++end;
        if (end - index >= 64) {
            out.append(line.substr(index, 8));
            index = end;
        } else if (end > index) {
            out.append(line.substr(index, end - index));
            index = end;
        } else {
            out.push_back(line[index]);
            ++index;
        }
    }
    return out;
}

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
// The maker of the condition of a placement that is not the condition's own (MakeProvisionalCondition of rig_placement.hpp, with the raster
// and the seam that the calibration makes its revisions with). It lives in the library of the calibration, which only the build with the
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
[[nodiscard]] inline AgentRigRecord ReadAgentRigRecord(const AgentRigLayoutReader& reader) noexcept {
    using State = a0::m2::experimental::RigLayoutRecordState;
    AgentRigRecord record;
    if (!reader) return record;
    try {
        const auto folder = reader();
        if (folder.state == State::none) return record;
        record.number = folder.newest_number;
        record.state = State::unreadable;
        if (folder.state != State::read) return record;
        const std::string text(folder.bytes.begin(), folder.bytes.end());
        const auto parsed = a0::m2::experimental::ParseRigLayoutRecord(text);
        if (parsed.sequence != folder.newest_number || !a0::m2::experimental::IsSupportedPlacement(parsed.placement)) return record;
        record.state = State::read;
        record.placement = parsed.placement;
    } catch (...) {
        record.state = State::unreadable;
        record.placement.reset();
    }
    return record;
}

// The placement of the two cameras that a reading was made with, and the condition it draws with.
struct AgentRigState {
    a0::m2::experimental::RigPlacement placement;   // in force
    // True when the condition drawn is the one made in memory for `placement` (never written, never a parent); false when it is N.
    bool provisional{false};
    // The SHA-256 of the condition that is drawn (N's file SHA, or the provisional condition's identity). For comparison only.
    std::string drawing_sha256;
    a0::m2::experimental::RigLayoutRecordState record_state{a0::m2::experimental::RigLayoutRecordState::none};
    std::uint32_t record_number{0};
    // The code of the refusal when no composite can be made for the placement (empty otherwise).
    std::string refusal;

    [[nodiscard]] bool RecordUnreadable() const noexcept {
        return record_state == a0::m2::experimental::RigLayoutRecordState::unreadable;
    }
};

// What one reading gave.
struct AgentCondition {
    AgentConditionCode code{AgentConditionCode::absent};
    // Set when code is `read`: the reader's answer, with the condition v3 in loaded_v3.
    FixedPreviewSource source;
    // The mount orientation of the settings folder (an absent file is normal, as in the development preview).
    a0::m2::experimental::MountOrientation mount{a0::m2::experimental::MountOrientation::normal};
    // The SHA-256 of the condition file, for comparison only (empty unless read).
    std::string sha256;
    // The aliases of the profile's cameras from left to right, from the profile's camera order (empty unless read, and empty when the profile
    // does not put the cameras side by side).
    std::optional<std::vector<std::string>> camera_order;
    // The placement in force and the condition that is drawn. `sha256` stays the SHA-256 of the condition file on disk (N); the condition that
    // is drawn is source.loaded_v3, whose file_sha256 is rig.drawing_sha256 (N's own when the placement is the condition's).
    AgentRigState rig;

    [[nodiscard]] bool Read() const noexcept { return code == AgentConditionCode::read && source.loaded_v3.has_value(); }
};

// The aliases of a profile's cameras from left to right, for the profile's camera order (its documentPlane.cameraOrder, which names the
// profile's cameras CAM-A and CAM-B): A on the left for "CAM-A-left-CAM-B-right"; none for "CAM-A-top-CAM-B-bottom", which has no sides.
[[nodiscard]] inline std::optional<std::vector<std::string>> AgentCameraOrderOf(a0::m2::StitchLayout layout) {
    if (layout == a0::m2::StitchLayout::camera_a_left_camera_b_right) return std::vector<std::string>{"CAM-A", "CAM-B"};
    return std::nullopt;
}

// The settings folder of the product Agent: the same function the development preview uses (wpd_agent_paths.hpp). The one place in the
// stage 2 lanes that names it.
[[nodiscard]] inline std::filesystem::path AgentSettingsFolder() { return WpdPhase0Folder(); }
// The condition file of a settings folder: the one place in the stage 2 lanes that names it.
[[nodiscard]] inline std::filesystem::path AgentConditionFile(const std::filesystem::path& folder) {
    return folder / a0::m2::experimental::kFixedCompositeConditionName;
}

// Reads the condition of `folder` and fixes the placement of the two cameras it is drawn with. Never throws: anything that was not foreseen is
// `unreadable`.
// The order (the one boundary of the placement): the condition N first; then the placement that is in force: `specified` (the host's own
// memory: a placement that was swapped or read before), else the layout `record`, else the placement of N itself. A record that could not be
// read is not used and is said (rig.record_state). The mount orientation file is read only when there is no condition v3 and no record, so
// that a folder with neither says mount_unreadable as before.
// When the placement is not N's, the condition that is drawn is the provisional condition made in memory for it by `provisional` (never
// written): it is in source.loaded_v3, and `sha256` stays N's. When none can be made (or no maker was given), the code is layout_uncovered and
// nothing is drawn.
[[nodiscard]] inline AgentCondition ReadAgentCondition(const std::filesystem::path& folder,
    const a0::m2::experimental::FixedCompositeSha256& hash = a0::m2::experimental::FixedCompositeBytesSha256,
    const AgentRigRecord& record = {}, const std::optional<a0::m2::experimental::RigPlacement>& specified = std::nullopt,
    const AgentProvisionalConditionMaker& provisional = {}) noexcept {
    namespace m2 = a0::m2::experimental;
    AgentCondition result;
    result.rig.record_state = record.state;
    result.rig.record_number = record.number;
    // The placement that is in force when the condition does not say it: the host's own, else the record's.
    std::optional<m2::RigPlacement> chosen;
    if (specified && m2::IsSupportedPlacement(*specified)) chosen = *specified;
    else if (record.state == m2::RigLayoutRecordState::read && record.placement && m2::IsSupportedPlacement(*record.placement))
        chosen = *record.placement;
    if (chosen) result.rig.placement = *chosen;
    // A folder that is not given, or not absolute, would be read from the current folder: it is not read, and nothing is opened.
    if (folder.empty() || !folder.is_absolute()) {
        result.code = AgentConditionCode::unreadable;
        return result;
    }
    try {
        result.source = LoadFixedPreviewSource(AgentConditionFile(folder), hash);
        if (!result.source.loaded_v3 && record.state != m2::RigLayoutRecordState::read) {
            try {
                const auto mount = LoadMountOrientationSettings(folder / kMountOrientationSettingsName);
                if (mount) result.mount = *mount;
            } catch (...) {
                result = AgentCondition{};
                result.rig.record_state = record.state;
                result.rig.record_number = record.number;
                result.code = AgentConditionCode::mount_unreadable;
                return result;
            }
        }
        if (result.source.loaded_v3) {
            result.code = AgentConditionCode::read;
            result.sha256 = result.source.loaded_v3->file_sha256;
            const m2::RigPlacement of_condition = m2::PlacementOfCondition(result.source.loaded_v3->condition);
            const m2::RigPlacement placement = chosen.value_or(of_condition);
            result.rig.placement = placement;
            result.rig.drawing_sha256 = result.sha256;
            if (!(placement == of_condition)) {
                // The condition of the placement that is in force is made in memory from N and the profile it uses.
                // Without a maker (a build without the calibration's library) nothing is made: "unavailable" in the log only.
                std::string refusal;
                if (!provisional) {
                    refusal = "unavailable";
                } else {
                    try {
                        const auto profile = m2::ReadFixedCompositeProfileBytesV3(folder, result.source.loaded_v3->condition, hash);
                        auto outcome = provisional(*result.source.loaded_v3, profile, placement);
                        if (outcome.condition && outcome.condition->loaded) {
                            auto drawn = *outcome.condition->loaded;
                            drawn.file_sha256 = outcome.condition->provisional_sha256;
                            result.source.loaded_v3 = std::move(drawn);
                            result.rig.provisional = true;
                            result.rig.drawing_sha256 = outcome.condition->provisional_sha256;
                        } else {
                            refusal = outcome.refusal ? std::string(m2::ProvisionalRefusalCode(*outcome.refusal)) : std::string("invalid");
                        }
                    } catch (...) {
                        refusal = "invalid";
                    }
                }
                if (!refusal.empty()) {
                    // The cameras go on: only the composite is not drawn. The detail never leaves (no path, no exception text).
                    result.code = AgentConditionCode::layout_uncovered;
                    result.source = FixedPreviewSource{};
                    result.rig.refusal = std::move(refusal);
                    result.rig.drawing_sha256.clear();
                    result.mount = m2::UniformMountOrientation(placement).value_or(m2::MountOrientation::normal);
                    return result;
                }
            }
            result.mount = m2::UniformMountOrientation(placement).value_or(m2::MountOrientation::normal);
            if (result.source.loaded_v3->profile.parameters.layout == a0::m2::StitchLayout::camera_a_left_camera_b_right)
                result.camera_order = std::vector<std::string>{std::string(m2::AliasAt(placement, m2::RigSide::left)),
                    std::string(m2::AliasAt(placement, m2::RigSide::right))};
        } else if (result.source.loaded || result.source.loaded_v2) {
            result.code = AgentConditionCode::not_v3;
        } else {
            result.code = AgentConditionCodeOf(result.source.reason);
        }
        // The reader's detail can hold a path: it is never kept.
        result.source.detail.clear();
        if (result.code != AgentConditionCode::read) result.source = FixedPreviewSource{};
    } catch (...) {
        result = AgentCondition{};
        result.code = AgentConditionCode::unreadable;
    }
    return result;
}

// The condition v3 in force in the settings `folder`, as the Agent's own capture and the development window read the settings (LoadFixedPreviewSource,
// which is SelectFixedComposite): the revision with the highest number of an unbroken chain, held to the range of its own envelope, and refused when
// the settings hold a condition file beside the revisions (two sources). What that reader refuses, what is not a v3 and what cannot be read are all
// "nothing". A caller that makes a composite after the condition may have changed reads it with this, so that it composes with the condition that
// the window composes with. Never throws.
[[nodiscard]] inline std::optional<a0::m2::experimental::LoadedFixedCompositeConditionV3> ReadConditionV3InForce(
    const std::filesystem::path& folder, const a0::m2::experimental::FixedCompositeSha256& hash) noexcept {
    try {
        auto source = LoadFixedPreviewSource(AgentConditionFile(folder), hash);
        return std::move(source.loaded_v3);
    } catch (...) {
        return std::nullopt;
    }
}

} // namespace a0::phase0::experimental
