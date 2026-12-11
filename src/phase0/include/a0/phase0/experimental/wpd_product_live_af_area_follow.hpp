#pragma once
// The second press of a double click on the merged picture (#442): after the move of both AF frames, one AF press for each camera whose frame
// was placed. Read only by the build with that press (src/phase0/agent_live_focus/on_af_joined_focus) and by the camera-free tests. The build
// with the move on the merged picture alone declares FollowAfAreaWithFocus (wpd_product_live_focus.hpp) and never calls it.
//
// What this file does: it defines the one function of the focus turn that takes the second press (FollowAfAreaWithFocus), and it makes the
// entrance of the session for it. It does not send, and it does not admit: the AF press that follows runs through the ordinary path of a
// focus press (the reserved press that the worker runs and the send port admits), and the turn only gets there when the move ended placed
// (RunAfAreaReservation in wpd_product_live_af_area.hpp is the one place that reads the flag this function raises). No press of the pipe other
// than a person's second press raises it.
#include "a0/phase0/experimental/wpd_product_live_af_area_joined_session.hpp"
#include "a0/phase0/experimental/wpd_product_live_focus.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace a0::phase0::experimental {
// The second press for one turn. The turn takes it only when its last press is a move of the AF frame (not a focus press) that was made at
// `first_press`, the second press is within kProductLiveAfAreaFollowWindow of it and no second press was taken for it before, and there is
// no capture, no settings write and no refusal of the body for this turn.
//   A move that is reserved or runs: the flag is raised and the AF press is made when the move ends placed (Chained).
//   A move that has ended placed, with a fresh frame: the AF press is reserved now, as Reserve does (Reserved).
//   Anything else (a move that ended in another way, a retired turn, a press that is not the move of that time): nothing changes (Refused).
inline ProductLiveAfAreaFollow ProductLiveFocusTurn::FollowAfAreaWithFocus(Clock::time_point first_press, bool capture, bool writing,
    Clock::time_point now) {
    std::lock_guard lock(mutex_);
    if (capture || writing || af_refused_ || af_then_focus_ || kind_ != Kind::AfArea || pressed_ != first_press || now < first_press ||
        now - first_press >= kProductLiveAfAreaFollowWindow) return ProductLiveAfAreaFollow::Refused;
    switch (phase_) {
    case Phase::FrameWaiting:
    case Phase::Pending:
    case Phase::Checking:
    case Phase::ArmedAfArea:
    case Phase::Consumed:
        af_then_focus_ = true;
        follow_deadline_ = now + kProductLiveFocusDeadline;
        return ProductLiveAfAreaFollow::Chained;
    case Phase::Idle:
    case Phase::Frame:
        if (af_end_ != ProductLiveAfAreaEnd::Placed || !FreshLocked(now)) return ProductLiveAfAreaFollow::Refused;
        phase_ = phase_ == Phase::Frame ? Phase::FrameWaiting : Phase::Pending;
        kind_ = Kind::Focus;
        action_ = LiveFocusAction::AutoFocus;
        last_action_ = LiveFocusAction::AutoFocus;
        last_.reset();
        pressed_ = now;
        deadline_ = now + kProductLiveFocusDeadline;
        return ProductLiveAfAreaFollow::Reserved;
    case Phase::Armed:
    case Phase::Retired: break;
    }
    return ProductLiveAfAreaFollow::Refused;
}

// What the answer says of the second press, and whether one was taken for the last press on the merged picture.
enum class ProductLiveAfAreaJoinedFollowText { None, Followed, NotPlaced, Late };

struct ProductLiveAfAreaJoinedFollowState {
    std::mutex mutex;
    bool taken{};
    ProductLiveFocusTurn::Clock::time_point taken_for{};   // the `at` of the press on the merged picture that the second press was taken for
    ProductLiveAfAreaJoinedFollowText text{ProductLiveAfAreaJoinedFollowText::None};
    ProductLiveFocusTurn::Clock::time_point text_at{};
};

// The camera's AF press that follows a reserved move: the turn's answer, for the camera of that index.
// Taken: at least one camera's turn is chained to the move or has the AF reserved. NotSent: nothing taken and nothing wrong with the press
// (it is late, there is no move to follow, or the frame was not placed). Refused: this move was followed already, or the press cannot be taken.
template<class Visit>
ProductLiveAfAreaPress FollowProductLiveAfAreaJoinedCore(Visit&& visit, const ProductLiveAfAreaJoinedRecord& record, bool owns_writer_lease,
    ProductLiveFocusTurn::Clock::time_point now, ProductLiveAfAreaJoinedFollowState& follow) {
    using Text = ProductLiveAfAreaJoinedFollowText;
    using Outcome = ProductLiveAfAreaJoinedOutcome;
    const auto say = [&](Text text) {
        std::lock_guard lock(follow.mutex);
        follow.text = text;
        follow.text_at = now;
    };
    if (!owns_writer_lease) return ProductLiveAfAreaPress::Refused;
    bool moved_any = false;
    for (const auto& camera : record.cameras) moved_any = moved_any || camera.outcome == Outcome::Reserved;
    if (!record.valid || record.moved || !moved_any || now < record.at || now - record.at >= kProductLiveAfAreaFollowWindow) {
        say(Text::Late);
        return ProductLiveAfAreaPress::NotSent;
    }
    {
        std::lock_guard lock(follow.mutex);
        // The third press of a double click, or a second one after the first: nothing more is taken for this move.
        if (follow.taken && follow.taken_for == record.at) return ProductLiveAfAreaPress::Refused;
        follow.taken = true;
        follow.taken_for = record.at;
    }
    bool followed = false;
    for (std::size_t index = 0; index < record.cameras.size(); ++index) {
        if (record.cameras[index].outcome != Outcome::Reserved) continue;
        auto result = ProductLiveAfAreaFollow::Refused;
        (void)visit(index, [&](auto& camera, DWORD) {
            result = camera.FocusTurn().FollowAfAreaWithFocus(record.at, false, !owns_writer_lease, now);
        });
        if (result != ProductLiveAfAreaFollow::Refused) followed = true;
    }
    say(followed ? Text::Followed : Text::NotPlaced);
    return followed ? ProductLiveAfAreaPress::Reserved : ProductLiveAfAreaPress::NotSent;
}

// The press for the session: the camera's AF press that follows the last press on the merged picture.
template<class Stage2>
ProductLiveAfAreaPress FollowProductLiveAfAreaJoined(Stage2& stage2, const std::vector<std::string>& aliases, bool owns_writer_lease,
    ProductLiveAfAreaJoinedState& state, ProductLiveAfAreaJoinedFollowState& follow) {
    if (aliases.size() != 2) return ProductLiveAfAreaPress::Refused;
    ProductLiveAfAreaJoinedRecord record;
    {
        std::lock_guard lock(state.mutex);
        record = state.record;
    }
    return FollowProductLiveAfAreaJoinedCore(ProductLiveAfAreaJoinedVisitor(stage2, aliases), record, owns_writer_lease,
        ProductLiveFocusTurn::Clock::now(), follow);
}

// What the answer says of the second press at `now` for the record of the last press: whether it can be pressed and the sentence.
inline ProductLiveAfAreaJoinedFocusSay SayProductLiveAfAreaJoinedFollow(const ProductLiveAfAreaJoinedRecord& record,
    ProductLiveFocusTurn::Clock::time_point now, ProductLiveAfAreaJoinedFollowState& follow) {
    using Text = ProductLiveAfAreaJoinedFollowText;
    ProductLiveAfAreaJoinedFocusSay say;
    bool moved_any = false;
    for (const auto& camera : record.cameras) moved_any = moved_any || camera.outcome == ProductLiveAfAreaJoinedOutcome::Reserved;
    std::lock_guard lock(follow.mutex);
    const bool taken = follow.taken && follow.taken_for == record.at;
    const bool within = record.valid && !record.moved && moved_any && now >= record.at && now - record.at < kProductLiveAfAreaFollowWindow;
    say.allowed = within && !taken;
    if (!say.allowed) say.reason = LiveAfJoinedFollowLateText();
    if (follow.text != Text::None && now >= follow.text_at && now - follow.text_at < LiveAfRequestShown) {
        switch (follow.text) {
        case Text::Followed: say.line = LiveAfJoinedFollowText(); break;
        case Text::NotPlaced: say.line = LiveAfJoinedFollowNotSentText(); break;
        case Text::Late: say.line = LiveAfJoinedFollowLateText(); break;
        case Text::None: break;
        }
    }
    return say;
}

// Gives the boundaries of the session the second press, after the press on the merged picture (InstallProductLiveAfAreaJoined, whose state it
// shares): without that entrance nothing is given. `owns_writer_lease` is the same lease word as the others.
template<class Stage2>
void InstallProductLiveAfAreaJoinedFollow(WpdAgentStage3Boundaries<Stage2>& boundaries, std::function<bool()> owns_writer_lease,
    const std::shared_ptr<ProductLiveAfAreaJoinedState>& state) {
    if (!state || !boundaries.af_area_joined_answer || !boundaries.af_area_joined_press) return;
    const auto owns = [owns_writer_lease] {
        try {
            return owns_writer_lease && owns_writer_lease();
        } catch (...) {
            return false;
        }
    };
    auto follow = std::make_shared<ProductLiveAfAreaJoinedFollowState>();
    {
        std::lock_guard lock(state->mutex);
        state->focus_say = [follow](const ProductLiveAfAreaJoinedRecord& record, ProductLiveFocusTurn::Clock::time_point now) {
            return SayProductLiveAfAreaJoinedFollow(record, now, *follow);
        };
    }
    boundaries.af_area_follow_press = [state, follow, owns](Stage2& stage2, const std::vector<std::string>& aliases) {
        switch (FollowProductLiveAfAreaJoined(stage2, aliases, owns(), *state, *follow)) {
        case ProductLiveAfAreaPress::Reserved: return WpdAgentAfAreaPress::Reserved;
        case ProductLiveAfAreaPress::NotSent: return WpdAgentAfAreaPress::NotSent;
        case ProductLiveAfAreaPress::Refused: break;
        }
        return WpdAgentAfAreaPress::Refused;
    };
}
}
