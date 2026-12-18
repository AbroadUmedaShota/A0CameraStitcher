#pragma once
// The placements that the tests of quarter turns (#463 stage 2) go through, in one place so that every test names them alike.
// Header only; values of the tests, no camera, no file.
//
// kTwelvePlacements, in this order (index 0 is today's A left with no turn, index 4 today's A left with both turned 180 degrees):
//    #  left  right      #  left  right
//    0  A 0   B 0        6  A 3   B 3
//    1  B 0   A 0        7  B 3   A 3
//    2  A 1   B 1        8  A 1   B 3
//    3  B 1   A 1        9  A 3   B 1
//    4  A 2   B 2       10  B 1   A 3
//    5  B 2   A 2       11  B 3   A 1
// AllPlacements(): the 32 placements, the left body (A, then B) by the left count (0..3) by the right count (0..3).
#include "a0/m2/experimental/rig_placement.hpp"
#include <array>
#include <cstddef>
#include <initializer_list>

namespace rig_turn_cases_detail {
using a0::m2::experimental::PlacedCamera;
using a0::m2::experimental::QuarterTurns;
using a0::m2::experimental::RigBody;
using a0::m2::experimental::RigPlacement;
constexpr RigPlacement Placed(RigBody left, int left_turns, RigBody right, int right_turns) {
    return RigPlacement{PlacedCamera{left, QuarterTurns::Of(left_turns)}, PlacedCamera{right, QuarterTurns::Of(right_turns)}};
}
constexpr RigBody A = RigBody::cam_a;
constexpr RigBody B = RigBody::cam_b;
}

inline constexpr std::array<a0::m2::experimental::RigPlacement, 12> kTwelvePlacements{
    rig_turn_cases_detail::Placed(rig_turn_cases_detail::A, 0, rig_turn_cases_detail::B, 0),
    rig_turn_cases_detail::Placed(rig_turn_cases_detail::B, 0, rig_turn_cases_detail::A, 0),
    rig_turn_cases_detail::Placed(rig_turn_cases_detail::A, 1, rig_turn_cases_detail::B, 1),
    rig_turn_cases_detail::Placed(rig_turn_cases_detail::B, 1, rig_turn_cases_detail::A, 1),
    rig_turn_cases_detail::Placed(rig_turn_cases_detail::A, 2, rig_turn_cases_detail::B, 2),
    rig_turn_cases_detail::Placed(rig_turn_cases_detail::B, 2, rig_turn_cases_detail::A, 2),
    rig_turn_cases_detail::Placed(rig_turn_cases_detail::A, 3, rig_turn_cases_detail::B, 3),
    rig_turn_cases_detail::Placed(rig_turn_cases_detail::B, 3, rig_turn_cases_detail::A, 3),
    rig_turn_cases_detail::Placed(rig_turn_cases_detail::A, 1, rig_turn_cases_detail::B, 3),
    rig_turn_cases_detail::Placed(rig_turn_cases_detail::A, 3, rig_turn_cases_detail::B, 1),
    rig_turn_cases_detail::Placed(rig_turn_cases_detail::B, 1, rig_turn_cases_detail::A, 3),
    rig_turn_cases_detail::Placed(rig_turn_cases_detail::B, 3, rig_turn_cases_detail::A, 1),
};

[[nodiscard]] constexpr std::array<a0::m2::experimental::RigPlacement, 32> AllPlacements() {
    std::array<a0::m2::experimental::RigPlacement, 32> all{};
    std::size_t at = 0;
    for (const auto left : {rig_turn_cases_detail::A, rig_turn_cases_detail::B})
        for (int left_turns = 0; left_turns < 4; ++left_turns)
            for (int right_turns = 0; right_turns < 4; ++right_turns)
                all[at++] = rig_turn_cases_detail::Placed(left, left_turns,
                    left == rig_turn_cases_detail::A ? rig_turn_cases_detail::B : rig_turn_cases_detail::A, right_turns);
    return all;
}
