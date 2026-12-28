#pragma once

// The room on the disk before a capture (#469): the lines and what a number of free bytes means. No file, no device and no window is touched
// here; the number comes from the record store (RecordVolumeFreeBytes) through a boundary of the session (WpdAgentStage3Boundaries::capture_room).
//
// Only one case stops a press: the number is known and one pair does not fit. The photographs could then not be saved, so the press is
// refused before anything is changed and no shutter is sent. A number that cannot be told never stops a press (the capture goes on, and a
// save that fails is said as it always was), and a number that is only getting small is a warning beside a capture that goes on.
//
// The lines are not read from a file or from the screen; they are the numbers below.

#include <algorithm>
#include <cstdint>
#include <optional>

namespace a0::phase0::experimental {

inline constexpr std::uint64_t kCaptureRoomMebibyte = 1024ULL * 1024ULL;

// What one press needs at one time, for a pair, one camera and a shot of a calibration alike. 40 MB is taken as the upper bound of one
// original of the bodies. While a pair is saved the disk holds each photograph twice (the original and the copy that the transfer wrote):
// 4 x 40 = 160. The JPEG of the composite is at most 64. Together 224; the records, the preview files and a margin make it 256.
inline constexpr std::uint64_t kCaptureRoomOnePairBytes = 256ULL * kCaptureRoomMebibyte;

// What a pair leaves on the disk when it is over, as a round number: two originals and a composite, with the records. The copies of the
// transfers are gone by then. Used only for the number of pairs in the sentence, which says "about".
inline constexpr std::uint64_t kCaptureRoomKeptPerPairBytes = 64ULL * kCaptureRoomMebibyte;

// Below this number of pairs the warning is said: about a third of a day of 300 pairs, so there is time to make room.
inline constexpr std::uint64_t kCaptureRoomWarnPairs = 100;

enum class CaptureRoom {
    not_asked,   // no boundary is installed: nothing is known and nothing is said
    unknown,     // the number could not be read (the records folder is not made yet, or the disk did not answer): the capture goes on
    enough,
    low,         // the capture goes on with a warning
    full,        // one pair does not fit: the press is refused
};

struct CaptureRoomSeen {
    CaptureRoom room{CaptureRoom::not_asked};
    // About how many more pairs can be saved (`low` only): 1 to kCaptureRoomWarnPairs - 1. A pair fits while the room is `low`, so the
    // number is never 0 there.
    std::uint32_t pairs_left{};
};

[[nodiscard]] constexpr CaptureRoomSeen JudgeCaptureRoom(std::optional<std::uint64_t> free_bytes) noexcept {
    if (!free_bytes) return {CaptureRoom::unknown, 0};
    if (*free_bytes < kCaptureRoomOnePairBytes) return {CaptureRoom::full, 0};
    const std::uint64_t pairs = (*free_bytes - kCaptureRoomOnePairBytes) / kCaptureRoomKeptPerPairBytes;
    if (pairs >= kCaptureRoomWarnPairs) return {CaptureRoom::enough, 0};
    return {CaptureRoom::low, static_cast<std::uint32_t>(std::max<std::uint64_t>(pairs, 1))};
}

} // namespace a0::phase0::experimental
