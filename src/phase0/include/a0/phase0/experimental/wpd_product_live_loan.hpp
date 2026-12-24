#pragma once
// Who may send to the open session of one camera of the product camera agent (#426 stage 4, ADR-0044).
//
// The Live worker of a camera owns the camera's open session while it reads frames. A still capture can borrow that session instead of
// closing it and opening a new one. The hand-over is one word per camera:
//   the host asks the worker to hold                             Live -> HoldRequested                 RequestHold
//   the worker answers between two frames and sends nothing      HoldRequested -> Held                 AcknowledgeHold
//   the capture borrows the session and gets a token             Held -> Lent                          Lend
//   the capture gives the session back with that token           Lent -> Held                          Return
//   the host gives the session back to the worker                Held -> Live, HoldRequested -> Live   Release
//   the worker ends                                              every state but Lent -> Retired       RetireFromHeld, RetireUnlessLent
// A token matches only while the session is lent to it, and every lend has a new token: a borrower that gave the session back, or that
// was told to, cannot pass IsLentTo again. A session that is lent is never retired. The worker waits for the return instead, so a session
// is not stopped or closed under its borrower; there is no change that leaves Lent except Return with the right token.
//
// State and token share one atomic word and every change is one compare-and-swap, so two owners can never both pass a check. This
// header touches no camera, no device and no COM object, and holds no function object.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>
#include <thread>

namespace a0::phase0::experimental {
enum class ProductLiveLoanState : unsigned { Live = 0, HoldRequested = 1, Held = 2, Lent = 3, Retired = 4 };

class ProductLiveLoan final {
public:
    using Token = std::uint64_t;
    ProductLiveLoan() = default;
    ProductLiveLoan(const ProductLiveLoan&) = delete;
    ProductLiveLoan& operator=(const ProductLiveLoan&) = delete;
    [[nodiscard]] ProductLiveLoanState State() const noexcept { return StateOf(word_.load()); }
    // Host side. Live -> HoldRequested. False when the session is in any other state: a request does not stack, and a camera whose
    // worker ended is not asked.
    bool RequestHold() noexcept { return Change(ProductLiveLoanState::Live, ProductLiveLoanState::HoldRequested); }
    // Worker side, between two frames. HoldRequested -> Held. False when the request was withdrawn.
    bool AcknowledgeHold() noexcept { return Change(ProductLiveLoanState::HoldRequested, ProductLiveLoanState::Held); }
    // Borrower side. Held -> Lent, with a fresh token. Empty when the session is not held.
    [[nodiscard]] std::optional<Token> Lend() noexcept {
        auto current = word_.load();
        for (;;) {
            if (StateOf(current) != ProductLiveLoanState::Held) return std::nullopt;
            const Token next = TokenOf(current) + 1;
            if (word_.compare_exchange_weak(current, Pack(next, ProductLiveLoanState::Lent))) return next;
        }
    }
    // True only while the session is lent to exactly this token.
    [[nodiscard]] bool IsLentTo(Token token) const noexcept {
        return token != 0 && word_.load() == Pack(token, ProductLiveLoanState::Lent);
    }
    // Borrower side. Lent -> Held, for the current token only.
    bool Return(Token token) noexcept {
        auto expected = Pack(token, ProductLiveLoanState::Lent);
        return token != 0 && word_.compare_exchange_strong(expected, Pack(token, ProductLiveLoanState::Held));
    }
    // Host side. Held -> Live, or HoldRequested -> Live (the request is withdrawn). Never from Lent. One compare-and-swap loop over both
    // source states: a worker that answers between two separate attempts cannot make the release miss.
    bool Release() noexcept {
        auto current = word_.load();
        for (;;) {
            const auto state = StateOf(current);
            if (state != ProductLiveLoanState::Held && state != ProductLiveLoanState::HoldRequested) return false;
            if (word_.compare_exchange_weak(current, Pack(TokenOf(current), ProductLiveLoanState::Live))) return true;
        }
    }
    // Worker side. Held -> Retired. False from every other state.
    bool RetireFromHeld() noexcept { return Change(ProductLiveLoanState::Held, ProductLiveLoanState::Retired); }
    // Worker side, when it ends. Live, HoldRequested or Held -> Retired. True when the word says Retired afterwards (also when it said so
    // before). False, and nothing changed, while the session is lent: the caller waits for the return and asks again. A lend and this
    // call that race are decided by the one word: exactly one of them takes effect.
    [[nodiscard]] bool RetireUnlessLent() noexcept {
        auto current = word_.load();
        for (;;) {
            const auto state = StateOf(current);
            if (state == ProductLiveLoanState::Lent) return false;
            if (state == ProductLiveLoanState::Retired) return true;
            if (word_.compare_exchange_weak(current, Pack(TokenOf(current), ProductLiveLoanState::Retired))) return true;
        }
    }
private:
    static constexpr unsigned kStateBits = 3;
    static constexpr std::uint64_t Pack(Token token, ProductLiveLoanState state) noexcept {
        return (token << kStateBits) | static_cast<std::uint64_t>(state);
    }
    static constexpr ProductLiveLoanState StateOf(std::uint64_t word) noexcept {
        return static_cast<ProductLiveLoanState>(word & ((1u << kStateBits) - 1));
    }
    static constexpr Token TokenOf(std::uint64_t word) noexcept { return word >> kStateBits; }
    bool Change(ProductLiveLoanState from, ProductLiveLoanState to) noexcept {
        auto current = word_.load();
        while (StateOf(current) == from) {
            if (word_.compare_exchange_weak(current, Pack(TokenOf(current), to))) return true;
        }
        return false;
    }
    std::atomic<std::uint64_t> word_{Pack(0, ProductLiveLoanState::Live)};
};

// What the worker read of the Live View status of the body (property 0xD1A2) for the hold request that it answered last.
//   Unread  no request was answered yet; or the read has not ended; or the worker answered a request without a read of its own (a
//           request that was made again before the worker saw the release of the one before it: a parked worker sends nothing)
//   On      the body answered 1 at the frame boundary, right before the worker parked
//   Off     the body answered anything else
// The host reads it once the word says Held. Only On says that the Live View was on for that request.
enum class ProductLiveLoanBefore : unsigned { Unread = 0, On = 1, Off = 2 };

// How one call of the hold step ended.
//   NotAsked   no hold was requested: nothing was read and nothing waited
//   Withdrawn  the request was withdrawn before the worker answered it: the worker goes on with the next frame
//   Released   the worker parked and the host gave the session back: the worker goes on with the next frame
//   Retired    the pair stops: the word is retired and the worker's loop ends by its own stop and close
enum class ProductLiveLoanHoldEnd { NotAsked, Withdrawn, Released, Retired };
inline const char* ProductLiveLoanHoldEndName(ProductLiveLoanHoldEnd end) noexcept {
    switch (end) {
    case ProductLiveLoanHoldEnd::NotAsked: return "not_asked";
    case ProductLiveLoanHoldEnd::Withdrawn: return "withdrawn";
    case ProductLiveLoanHoldEnd::Released: return "released";
    case ProductLiveLoanHoldEnd::Retired: return "retired";
    }
    return "unknown";
}

// How often a parked worker looks at the word.
inline constexpr std::chrono::milliseconds kProductLiveLoanPoll{2};

// The hold step of a camera's worker. It is called on the worker thread at the frame boundary: after the work between two frames
// (a reserved focus press, a move of the AF frame) and before the next frame is asked for. The camera of the product agent and the
// camera-free tests call it alike.
//   stopping()           the common stop flag of the pair, as the worker's loop reads it
//   read_live_status()   one read of the Live View status of the body (0xD1A2) through the camera's ordinary send port; it may throw,
//                        and the exception leaves this function with the word unchanged (the request stays HoldRequested)
// Without a request the step is one atomic load. With one, the worker still owns the session: it reads the status once, publishes it
// in `before`, answers (Held) and from then on sends nothing: this function has no other send, and it returns only
//   - when the host gave the session back (Live): the caller goes on with the next frame;
//   - when the pair stops and the session is not lent: the word is retired and the caller's loop ends by its own stop and close.
// While the session is lent the worker waits, also when the pair stops: the borrower gives the session back first. A stop that races
// with a lend is decided by the word (RetireUnlessLent), so the worker never leaves under a borrower. The wait is therefore bounded by
// the borrower alone; with no borrower it ends at the first look after the stop.
// A request that is made again before the worker saw the release of the one before it is answered from where the worker is parked,
// without a read: `before` says Unread for it. When the pair stops before the status was read, nothing is read.
template<class Stopping, class ReadLiveStatus>
ProductLiveLoanHoldEnd ProductLiveLoanHold(ProductLiveLoan& loan, std::atomic<ProductLiveLoanBefore>& before, Stopping stopping,
    ReadLiveStatus read_live_status) {
    if (loan.State() != ProductLiveLoanState::HoldRequested) return ProductLiveLoanHoldEnd::NotAsked;
    if (!stopping()) {
        // The word says HoldRequested (or the request was withdrawn a moment ago): the worker owns the session and may send.
        before.store(ProductLiveLoanBefore::Unread);
        const unsigned long status = read_live_status();
        before.store(status == 1UL ? ProductLiveLoanBefore::On : ProductLiveLoanBefore::Off);
        if (!loan.AcknowledgeHold()) return ProductLiveLoanHoldEnd::Withdrawn;
    }
    // Parked: nothing is sent from here on.
    for (;;) {
        const auto state = loan.State();
        if (state != ProductLiveLoanState::Lent) {
            if (stopping()) {
                if (loan.RetireUnlessLent()) return ProductLiveLoanHoldEnd::Retired;
                // Lent between the two looks: wait for the return.
            } else if (state == ProductLiveLoanState::Live) {
                return ProductLiveLoanHoldEnd::Released;
            } else if (state == ProductLiveLoanState::Retired) {
                return ProductLiveLoanHoldEnd::Retired;
            } else if (state == ProductLiveLoanState::HoldRequested) {
                before.store(ProductLiveLoanBefore::Unread);
                (void)loan.AcknowledgeHold();
            }
        }
        std::this_thread::sleep_for(kProductLiveLoanPoll);
    }
}
}
