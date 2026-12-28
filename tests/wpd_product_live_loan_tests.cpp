// Contracts of the loan of a camera's open Live View session to a still capture (wpd_product_live_loan.hpp; #426 stage 4, ADR-0044).
// No device is opened and no camera is used: the body is a fake IPortableDevice that implements SendCommand only, and the test is not
// linked into any product or agent binary.
//
// Fixed here:
//   - the word (ProductLiveLoan): every change from every state, the token of a lend (fresh each time, a stale one never matches), no
//     way to retire a session that is lent, no change of a retired word, and the same answers as the development window's word
//     (preview_session_owner.hpp) for every sequence of the changes the two share;
//   - the hold step (ProductLiveLoanHold) with a stop flag and a status read that the test writes: one read before the worker parks,
//     no read for a request that was made again while it is parked, the release, the withdrawal, the stop while it holds, the stop
//     while the session is lent (the worker waits for the return), a lend that races with the stop, and a read that throws;
//   - the two cameras that have the loan (wpd_product_live_focus_camera.hpp and wpd_product_live_af_area_camera.hpp), each on its real
//     send port: the worker answers at the frame boundary only and after the reserved focus press ran, exactly one read of the Live View
//     status (0xD1A2) reaches the body before it parks, nothing reaches the body while it is held or lent, a stop while it is held
//     retires the word, a stop while the session is lent waits for the return, and the end of the worker's loop retires the word;
//   - the header as a file (argument 1): none of the names that a unit of the camera agent may not hold, no function object, no device
//     type and no preprocessor condition.
#include "a0/phase0/phase0.hpp"
#include "a0/phase0/experimental/d810_level_average.hpp"
#include "a0/phase0/experimental/d810_live_frame.hpp"
#include "a0/phase0/experimental/wpd_live_view_transfer.hpp"
#include "a0/phase0/experimental/preview_shutdown.hpp"
#include "a0/phase0/experimental/preview_lifecycle.hpp"
#include "a0/phase0/hardware_process_lease.hpp"
#include "a0/phase0/wpd_transport.hpp"
#include "a0/phase0/experimental/wpd_product_live_gate.hpp"
#include "a0/phase0/experimental/wpd_product_live_focus.hpp"
#include "a0/phase0/experimental/wpd_product_live_af_area.hpp"
#include "a0/phase0/experimental/wpd_product_live_loan.hpp"
#include "a0/phase0/experimental/wpd_agent_paths.hpp"
#include "a0/phase0/experimental/preview_session_owner.hpp"
#include <wincodec.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

using namespace a0::phase0;
using namespace a0::phase0::experimental;
using Microsoft::WRL::ComPtr;
// The core keeps functions that this test does not call (it opens no device).
#pragma warning(disable : 4505)
namespace {
std::mutex log_mutex;
std::vector<std::string> log_lines;
void Log(const std::string& value) {
    std::lock_guard lock(log_mutex);
    log_lines.push_back(value);
}
#include "a0/phase0/experimental/wpd_live_camera_core.hpp"
#include "a0/phase0/experimental/wpd_product_live_focus_camera.hpp"
// The camera with the move of the AF frame has the same names: it is read into a namespace of its own, beside the focus camera.
namespace af_area_camera {
#include "a0/phase0/experimental/wpd_product_live_af_area_camera.hpp"
}
using FocusCamera = ProductLiveCamera;
using AfAreaCamera = af_area_camera::ProductLiveCamera;

int failures = 0, checks = 0;
std::string context;   // what the checks that follow are about
void check(bool value, const char* what) {
    ++checks;
    if (!value) {
        ++failures;
        std::cerr << "FAILED check " << checks << " [" << context << "] " << what << "\n";
    }
}
void ClearLog() {
    std::lock_guard lock(log_mutex);
    log_lines.clear();
}
int LogCount(const char* needle) {
    std::lock_guard lock(log_mutex);
    int count = 0;
    for (const auto& line : log_lines) if (line.find(needle) != std::string::npos) ++count;
    return count;
}
// Waits until `predicate` holds; false when it did not within the limit.
template<class Predicate>
bool Eventually(Predicate predicate, std::chrono::milliseconds limit = std::chrono::seconds(5)) {
    const auto deadline = std::chrono::steady_clock::now() + limit;
    while (!predicate()) {
        if (std::chrono::steady_clock::now() >= deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

using State = ProductLiveLoanState;
using Before = ProductLiveLoanBefore;
using HoldEnd = ProductLiveLoanHoldEnd;
using Token = ProductLiveLoan::Token;

// ---- The word --------------------------------------------------------------------------------------------------------------------------
// The word is not copied or moved (a copy would be a second owner record of the same session), every change is noexcept, and there is no
// way to retire it whatever its state: the development window's word has one (Retire), and the check sees it there.
template<class Word>
concept HasUnconditionalRetire = requires(Word& word) { word.Retire(); };
static_assert(!std::is_copy_constructible_v<ProductLiveLoan> && !std::is_copy_assignable_v<ProductLiveLoan>);
static_assert(!std::is_move_constructible_v<ProductLiveLoan> && !std::is_move_assignable_v<ProductLiveLoan>);
static_assert(!HasUnconditionalRetire<ProductLiveLoan>, "a session that is lent must not be retired");
static_assert(HasUnconditionalRetire<PreviewSessionOwner>, "the check sees an unconditional Retire where there is one");
static_assert(noexcept(std::declval<ProductLiveLoan&>().RequestHold()) && noexcept(std::declval<ProductLiveLoan&>().AcknowledgeHold()) &&
    noexcept((void)std::declval<ProductLiveLoan&>().Lend()) && noexcept(std::declval<ProductLiveLoan&>().Return(Token{})) &&
    noexcept(std::declval<ProductLiveLoan&>().Release()) && noexcept(std::declval<ProductLiveLoan&>().RetireFromHeld()) &&
    noexcept((void)std::declval<ProductLiveLoan&>().RetireUnlessLent()) && noexcept((void)std::declval<const ProductLiveLoan&>().State()) &&
    noexcept((void)std::declval<const ProductLiveLoan&>().IsLentTo(Token{})));
static_assert(static_cast<unsigned>(State::Live) == static_cast<unsigned>(PreviewSessionState::Live) &&
    static_cast<unsigned>(State::HoldRequested) == static_cast<unsigned>(PreviewSessionState::HoldRequested) &&
    static_cast<unsigned>(State::Held) == static_cast<unsigned>(PreviewSessionState::Held) &&
    static_cast<unsigned>(State::Lent) == static_cast<unsigned>(PreviewSessionState::Lent) &&
    static_cast<unsigned>(State::Retired) == static_cast<unsigned>(PreviewSessionState::Retired));

const State kStates[]{State::Live, State::HoldRequested, State::Held, State::Lent, State::Retired};
const char* NameOf(State state) {
    switch (state) {
    case State::Live: return "Live";
    case State::HoldRequested: return "HoldRequested";
    case State::Held: return "Held";
    case State::Lent: return "Lent";
    case State::Retired: return "Retired";
    }
    return "?";
}
// Brings a new word to `state`. The token of the lend when the state is Lent, else 0.
Token Put(ProductLiveLoan& loan, State state) {
    if (state == State::Live) return 0;
    if (state == State::Retired) {
        (void)loan.RetireUnlessLent();
        return 0;
    }
    loan.RequestHold();
    if (state == State::HoldRequested) return 0;
    loan.AcknowledgeHold();
    if (state == State::Held) return 0;
    const auto token = loan.Lend();
    return token ? *token : 0;
}

// Every change from every state: it succeeds from the states it is written for and moves the word there, and it fails from every other
// state and leaves the word, and the token of a lend, as they were.
void EveryChangeFromEveryState() {
    struct Change {
        const char* name;
        std::function<bool(ProductLiveLoan&, Token)> run;
        std::function<bool(State)> allowed;
        State to;
    };
    const Change changes[]{
        {"RequestHold", [](ProductLiveLoan& loan, Token) { return loan.RequestHold(); },
            [](State from) { return from == State::Live; }, State::HoldRequested},
        {"AcknowledgeHold", [](ProductLiveLoan& loan, Token) { return loan.AcknowledgeHold(); },
            [](State from) { return from == State::HoldRequested; }, State::Held},
        {"Lend", [](ProductLiveLoan& loan, Token) { return loan.Lend().has_value(); },
            [](State from) { return from == State::Held; }, State::Lent},
        {"Return with the token", [](ProductLiveLoan& loan, Token token) { return loan.Return(token); },
            [](State from) { return from == State::Lent; }, State::Held},
        {"Return with another token", [](ProductLiveLoan& loan, Token token) { return loan.Return(token + 1); },
            [](State) { return false; }, State::Live},
        {"Return with no token", [](ProductLiveLoan& loan, Token) { return loan.Return(0); },
            [](State) { return false; }, State::Live},
        {"Release", [](ProductLiveLoan& loan, Token) { return loan.Release(); },
            [](State from) { return from == State::Held || from == State::HoldRequested; }, State::Live},
        {"RetireFromHeld", [](ProductLiveLoan& loan, Token) { return loan.RetireFromHeld(); },
            [](State from) { return from == State::Held; }, State::Retired},
        {"RetireUnlessLent", [](ProductLiveLoan& loan, Token) { return loan.RetireUnlessLent(); },
            [](State from) { return from != State::Lent; }, State::Retired},
    };
    for (const auto& change : changes) {
        for (const State from : kStates) {
            context = std::string(change.name) + " from " + NameOf(from);
            ProductLiveLoan loan;
            const Token token = Put(loan, from);
            check(loan.State() == from && (from == State::Lent) == (token != 0), "the word was brought to the state");
            const bool allowed = change.allowed(from);
            check(change.run(loan, token) == allowed, "the change succeeds from the states it is written for and from no other");
            check(loan.State() == (allowed ? change.to : from), "the word moved there, or stayed");
            if (from == State::Lent) {
                check(loan.IsLentTo(token) == (loan.State() == State::Lent), "the token matches exactly while the session stays lent to it");
                check(!loan.IsLentTo(token + 1), "no other token matches");
            }
            check(!loan.IsLentTo(0), "no token of zero matches");
        }
    }
}

// The path of one capture, the tokens, and the end of the worker.
void TokensAndTheEnd() {
    context = "the word";
    {
        ProductLiveLoan loan;
        check(loan.State() == State::Live, "a new session belongs to the Live worker");
        check(!loan.AcknowledgeHold() && !loan.Lend() && !loan.Release() && !loan.RetireFromHeld(), "nothing to answer, lend or release");
        check(!loan.Return(1) && !loan.Return(0) && !loan.IsLentTo(0) && !loan.IsLentTo(1), "no token matches before a lend");
        check(loan.RequestHold() && !loan.RequestHold(), "a second request does not stack");
        check(!loan.Lend(), "a session that was only asked to hold is not lent");
        check(loan.AcknowledgeHold() && !loan.AcknowledgeHold(), "the worker answers once");
        const auto token = loan.Lend();
        check(token && *token != 0 && loan.IsLentTo(*token), "lent with a token");
        check(!loan.Lend() && !loan.Release() && !loan.RequestHold() && !loan.AcknowledgeHold(), "a lent session takes no other change");
        check(loan.Return(*token) && !loan.Return(*token) && !loan.IsLentTo(*token), "the token returns the session once");
        check(loan.Release() && loan.State() == State::Live, "released to the Live worker");
    }
    {   // Every lend has a new token, and a token of an earlier lend never matches again.
        ProductLiveLoan loan;
        loan.RequestHold();
        loan.AcknowledgeHold();
        Token last = 0;
        bool fresh = true, stale_refused = true;
        for (int round = 0; round < 1000; ++round) {
            const auto token = loan.Lend();
            if (!token || *token == 0 || *token <= last) fresh = false;
            if (token && last != 0 && (loan.IsLentTo(last) || loan.Return(last))) stale_refused = false;
            if (token) {
                loan.Return(*token);
                last = *token;
            }
        }
        check(fresh, "a fresh token each lend");
        check(stale_refused, "the token of an earlier lend neither matches nor returns the session while it is lent again");
        check(loan.Release() && !loan.IsLentTo(last), "no token matches after the release");
    }
    {   // A session that is lent is not retired: the worker waits for the return.
        ProductLiveLoan loan;
        const Token token = Put(loan, State::Lent);
        check(!loan.RetireUnlessLent() && !loan.RetireFromHeld() && loan.State() == State::Lent && loan.IsLentTo(token),
            "no retire from Lent, and the borrower keeps the session");
        check(loan.Return(token) && loan.RetireUnlessLent() && loan.State() == State::Retired, "after the return the worker retires the word");
        check(!loan.IsLentTo(token) && !loan.Return(token), "the token of the capture matches nothing afterwards");
        check(!loan.RequestHold() && !loan.AcknowledgeHold() && !loan.Lend() && !loan.Release() && !loan.RetireFromHeld() &&
            loan.State() == State::Retired, "nothing changes a retired word");
        check(loan.RetireUnlessLent() && loan.State() == State::Retired, "retiring again says that it is retired");
    }
    {   // A request that was not answered yet, and a held session, are retired by the end of the worker.
        ProductLiveLoan asked, held;
        (void)Put(asked, State::HoldRequested);
        (void)Put(held, State::Held);
        check(!asked.RetireFromHeld() && asked.RetireUnlessLent() && asked.State() == State::Retired, "a request that was not answered");
        check(held.RetireFromHeld() && held.State() == State::Retired && !held.Lend(), "a held session; it is not lent afterwards");
    }
}

// The same answers as the development window's word, for every sequence of seven of the changes the two words share.
void SameAnswersAsTheDevelopmentWord() {
    context = "the word and the development window's word";
    constexpr int kChanges = 6, kLength = 7;
    int total = 1;
    for (int i = 0; i < kLength; ++i) total *= kChanges;
    bool same = true;
    int lends = 0, sequences = 0;
    for (int code = 0; code < total && same; ++code, ++sequences) {
        ProductLiveLoan loan;
        PreviewSessionOwner owner;
        Token newest_loan = 0, newest_owner = 0, stale_loan = 0, stale_owner = 0;
        int rest = code;
        for (int step = 0; step < kLength && same; ++step, rest /= kChanges) {
            bool a = false, b = false;
            switch (rest % kChanges) {
            case 0: a = loan.RequestHold(); b = owner.RequestHold(); break;
            case 1: a = loan.AcknowledgeHold(); b = owner.AcknowledgeHold(); break;
            case 2: {
                const auto x = loan.Lend();
                const auto y = owner.Lend();
                a = x.has_value();
                b = y.has_value();
                if (x && y) {
                    same = *x == *y;
                    stale_loan = newest_loan;
                    stale_owner = newest_owner;
                    newest_loan = *x;
                    newest_owner = *y;
                    ++lends;
                }
                break;
            }
            case 3: a = loan.Return(newest_loan); b = owner.Return(newest_owner); break;
            case 4: a = loan.Return(stale_loan); b = owner.Return(stale_owner); break;
            default: a = loan.Release(); b = owner.Release(); break;
            }
            same = same && a == b && static_cast<unsigned>(loan.State()) == static_cast<unsigned>(owner.State()) &&
                loan.IsLentTo(newest_loan) == owner.IsLentTo(newest_owner) && loan.IsLentTo(stale_loan) == owner.IsLentTo(stale_owner);
        }
    }
    check(same && sequences == total, "every sequence gives the same answers, states and tokens");
    check(lends > 1000, "the sequences reach lends, returns and second lends");
}

// Races on the one word: exactly one side takes effect.
void RacesOnTheWord() {
    context = "races on the word";
    {   // Borrowers race for one held session.
        bool one_winner = true;
        for (int round = 0; round < 200; ++round) {
            ProductLiveLoan loan;
            (void)Put(loan, State::Held);
            std::atomic<int> winners{};
            std::atomic<bool> go{};
            std::vector<std::thread> threads;
            std::vector<Token> tokens(4, 0);
            for (int i = 0; i < 4; ++i)
                threads.emplace_back([&, i] {
                    while (!go) std::this_thread::yield();
                    if (const auto token = loan.Lend()) {
                        tokens[i] = *token;
                        ++winners;
                    }
                });
            go = true;
            for (auto& thread : threads) thread.join();
            int matching = 0;
            for (const auto token : tokens) if (token && loan.IsLentTo(token)) ++matching;
            one_winner = one_winner && winners == 1 && matching == 1;
        }
        check(one_winner, "exactly one borrower wins, and exactly one token matches");
    }
    {   // The lend of a capture and the end of the worker race for a held session: the session is lent and stays, or it is retired
        // and not lent. Never both, never neither.
        bool exclusive = true;
        int lent = 0, retired = 0;
        for (int round = 0; round < 500; ++round) {
            ProductLiveLoan loan;
            (void)Put(loan, State::Held);
            std::atomic<bool> go{};
            std::optional<Token> token;
            bool gone = false;
            std::thread borrower([&] { while (!go) std::this_thread::yield(); token = loan.Lend(); });
            std::thread worker([&] { while (!go) std::this_thread::yield(); gone = loan.RetireUnlessLent(); });
            go = true;
            borrower.join();
            worker.join();
            const bool lent_and_kept = token && !gone && loan.State() == State::Lent && loan.IsLentTo(*token);
            const bool retired_unlent = !token && gone && loan.State() == State::Retired;
            exclusive = exclusive && lent_and_kept != retired_unlent;
            if (lent_and_kept) ++lent;
            if (retired_unlent) ++retired;
        }
        check(exclusive && lent + retired == 500, "a lend and the end of the worker: exactly one of them takes effect");
    }
    {   // The host's Release and the worker's answer race for a request: the release never misses.
        bool released = true;
        for (int round = 0; round < 400; ++round) {
            ProductLiveLoan loan;
            (void)Put(loan, State::HoldRequested);
            std::atomic<bool> go{};
            bool release = false;
            std::thread worker([&] { while (!go) std::this_thread::yield(); (void)loan.AcknowledgeHold(); });
            std::thread host([&] { while (!go) std::this_thread::yield(); release = loan.Release(); });
            go = true;
            worker.join();
            host.join();
            released = released && release && loan.State() == State::Live;
        }
        check(released, "the release takes the request back, answered or not");
    }
}

// ---- The hold step, with a stop flag and a status read that the test writes --------------------------------------------------------------
// One worker at the frame boundary. `on_look` is the stop flag: it is called with the number of the look (the first is the look before
// the status read, the later ones are the looks of the parked worker, one per turn of its wait while the session is not lent), so a
// test acts as the host between two looks of the worker without a second thread. `on_read` runs inside the status read.
struct HoldScript {
    ProductLiveLoan loan;
    std::atomic<Before> before{Before::Unread};
    unsigned long status{1};
    int reads{}, looks{};
    std::function<void()> on_read;
    std::function<bool(int)> on_look;
    HoldEnd Run() {
        return ProductLiveLoanHold(loan, before,
            [this] { ++looks; return on_look ? on_look(looks) : false; },
            [this] { ++reads; if (on_read) on_read(); return status; });
    }
};

void HoldStepAlone() {
    context = "the hold step";
    for (const State state : {State::Live, State::Retired}) {
        HoldScript s;
        (void)Put(s.loan, state);
        check(s.Run() == HoldEnd::NotAsked && s.reads == 0 && s.looks == 0 && s.before == Before::Unread && s.loan.State() == state,
            "without a request nothing is read, nothing waits and nothing changes");
    }
    {   // The host gives the session back: one read before the worker parked, then the next frame.
        HoldScript s;
        s.loan.RequestHold();
        bool held_when_parked = false;
        s.on_look = [&](int look) {
            if (look == 2) held_when_parked = s.loan.State() == State::Held && s.before == Before::On && s.reads == 1;
            if (look == 3) s.loan.Release();
            return false;
        };
        check(s.Run() == HoldEnd::Released && s.loan.State() == State::Live, "released: the worker goes on with the next frame");
        check(held_when_parked && s.reads == 1, "the status was read once, published, and the worker answered after it");
    }
    for (const unsigned long status : {0UL, 1UL, 2UL, 0xffUL, 0x101UL}) {
        HoldScript s;
        s.status = status;
        s.loan.RequestHold();
        s.on_look = [&](int look) { if (look == 2) s.loan.Release(); return false; };
        check(s.Run() == HoldEnd::Released && s.before == (status == 1 ? Before::On : Before::Off), "only the value 1 says that the Live View is on");
    }
    {   // The request is withdrawn while the worker reads the status: it is not answered.
        HoldScript s;
        s.loan.RequestHold();
        s.on_read = [&] { s.loan.Release(); };
        check(s.Run() == HoldEnd::Withdrawn && s.loan.State() == State::Live && s.reads == 1 && s.looks == 1,
            "a withdrawn request is not answered and the worker goes on with the next frame");
    }
    {   // The pair stops while the worker holds: the word is retired and the step ends.
        HoldScript s;
        s.loan.RequestHold();
        s.on_look = [](int look) { return look >= 3; };
        check(s.Run() == HoldEnd::Retired && s.loan.State() == State::Retired && s.reads == 1, "a stop while it holds retires the word");
        check(!s.loan.Lend() && !s.loan.RequestHold(), "a retired session is not lent and not asked again");
    }
    {   // The pair stops before the status was read: nothing is read.
        HoldScript s;
        s.loan.RequestHold();
        s.on_look = [](int) { return true; };
        check(s.Run() == HoldEnd::Retired && s.loan.State() == State::Retired && s.reads == 0 && s.before == Before::Unread,
            "a stop before the read retires the word and reads nothing");
    }
    {   // Release followed at once by a new request, before the worker saw the release: the worker answers from where it is parked,
        // reads nothing, and says so (Unread).
        HoldScript s;
        s.loan.RequestHold();
        bool asked_again = false, held_again = false;
        s.on_look = [&](int look) {
            if (look == 2) asked_again = s.loan.Release() && s.loan.RequestHold();
            if (look == 4) {
                held_again = s.loan.State() == State::Held && s.before == Before::Unread;
                s.loan.Release();
            }
            return false;
        };
        check(s.Run() == HoldEnd::Released && asked_again && held_again, "the new request is answered without leaving the boundary");
        check(s.reads == 1, "and without a second read: a parked worker sends nothing");
    }
    {   // The same, with the pair stopping: the new request is not answered, the word is retired.
        HoldScript s;
        s.loan.RequestHold();
        bool asked_again = false;
        s.on_look = [&](int look) {
            if (look == 2) asked_again = s.loan.Release() && s.loan.RequestHold();
            return look >= 2;
        };
        check(s.Run() == HoldEnd::Retired && asked_again && s.loan.State() == State::Retired && s.reads == 1,
            "a release and a new request while the pair stops end in the retired word");
    }
    {   // The status read throws: the exception leaves the step, the request stays unanswered, and the end of the worker retires it.
        HoldScript s;
        s.loan.RequestHold();
        s.on_read = [] { throw std::runtime_error("injected read failure"); };
        bool threw = false;
        try { (void)s.Run(); } catch (const std::runtime_error&) { threw = true; }
        check(threw && s.loan.State() == State::HoldRequested && s.before == Before::Unread && s.reads == 1,
            "a read that fails leaves the request unanswered");
        check(s.loan.RetireUnlessLent() && s.loan.State() == State::Retired, "and the end of the worker retires it");
    }
    {   // The pair stops while the session is lent: the worker waits for the return, then retires the word.
        HoldScript s;
        s.loan.RequestHold();
        std::atomic<bool> stop{}, done{};
        s.on_look = [&](int) { return stop.load(); };
        HoldEnd end = HoldEnd::NotAsked;
        std::thread worker([&] { end = s.Run(); done = true; });
        const bool held = Eventually([&] { return s.loan.State() == State::Held; });
        const auto token = s.loan.Lend();
        stop = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        const bool waited = token && !done && s.loan.IsLentTo(*token);
        const bool returned = token && s.loan.Return(*token);
        worker.join();
        check(held && token.has_value(), "the worker parked and the session was lent");
        check(waited, "a stop while the session is lent does not end the worker: it waits");
        check(returned && end == HoldEnd::Retired && s.loan.State() == State::Retired && s.reads == 1,
            "after the return the word is retired and the step ends");
    }
    {   // The session is lent between the worker's look at the word and its look at the stop flag: the retire does not take effect
        // and the worker waits for the return.
        HoldScript s;
        s.loan.RequestHold();
        std::atomic<bool> lent{}, done{};
        std::optional<Token> token;
        s.on_look = [&](int look) {
            if (look == 2) {
                token = s.loan.Lend();
                lent = true;
            }
            return look >= 2;
        };
        HoldEnd end = HoldEnd::NotAsked;
        std::thread worker([&] { end = s.Run(); done = true; });
        const bool reached = Eventually([&] { return lent.load(); });
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        const bool waited = reached && token && !done && s.loan.IsLentTo(*token);
        const bool returned = reached && token && s.loan.Return(*token);
        worker.join();
        check(waited, "a lend that races with the stop keeps the session with its borrower");
        check(returned && end == HoldEnd::Retired && s.loan.State() == State::Retired, "after the return the word is retired");
    }
    {   // The session is lent and returned, and the host releases it without a stop: the worker goes on.
        HoldScript s;
        s.loan.RequestHold();
        std::atomic<bool> done{};
        HoldEnd end = HoldEnd::NotAsked;
        std::thread worker([&] { end = s.Run(); done = true; });
        const bool held = Eventually([&] { return s.loan.State() == State::Held; });
        const auto token = s.loan.Lend();
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        const bool waited = token && !done;
        const bool returned = token && s.loan.Return(*token);
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        const bool still_parked = !done && s.loan.State() == State::Held;
        const bool released = s.loan.Release();
        worker.join();
        check(held && waited && returned && still_parked, "the worker stays parked while the session is lent and after it came back");
        check(released && end == HoldEnd::Released && s.loan.State() == State::Live && s.reads == 1, "the release ends the hold");
    }
}

// ---- The cameras with the loan, on a fake body --------------------------------------------------------------------------------------------
// One request as the body saw it.
struct Seen {
    std::string what;           // ready, start, stop, frame, property, read, end, or drive (anything else the gate does not classify)
    DWORD opcode{};
    std::vector<DWORD> arguments;
    bool operator==(const Seen&) const = default;
};
Seen Read(IPortableDeviceValues* request) {
    Seen seen;
    const auto shape = ClassifyProductLiveRequest(request);
    if (!shape) seen.what = "drive";
    else switch (shape->operation) {
    case ProductLiveOperation::DeviceReady: seen.what = "ready"; break;
    case ProductLiveOperation::Start: seen.what = "start"; break;
    case ProductLiveOperation::Stop: seen.what = "stop"; break;
    case ProductLiveOperation::Frame: seen.what = "frame"; break;
    case ProductLiveOperation::ReadProperty: seen.what = "property"; break;
    case ProductLiveOperation::ReadData: seen.what = "read"; break;
    case ProductLiveOperation::EndTransfer: seen.what = "end"; break;
    }
    PROPVARIANT value{};
    if (request->GetValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE, &value) == S_OK && value.vt == VT_UI4) seen.opcode = value.ulVal;
    PropVariantClear(&value);
    ComPtr<IPortableDevicePropVariantCollection> parameters;
    DWORD count{};
    if (request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &parameters) == S_OK && parameters &&
        parameters->GetCount(&count) == S_OK) {
        for (DWORD index = 0; index < count; ++index) {
            PROPVARIANT argument{};
            if (parameters->GetAt(index, &argument) == S_OK) seen.arguments.push_back(argument.vt == VT_UI4 ? argument.ulVal : 0xffffffffU);
            PropVariantClear(&argument);
        }
    }
    return seen;
}
std::vector<std::string> Whats(const std::vector<Seen>& sent) {
    std::vector<std::string> whats;
    for (const auto& seen : sent) whats.push_back(seen.what);
    return whats;
}
// The reads of the Live View status (GetDevicePropValue 0x1015 of 0xD1A2) among what the body saw.
int StatusReads(const std::vector<Seen>& sent) {
    int count = 0;
    for (const auto& seen : sent)
        if (seen.what == "property" && seen.opcode == 0x1015 && seen.arguments == std::vector<DWORD>{0xd1a2}) ++count;
    return count;
}
// One property read on the body: its begin, its one data read and its END.
const std::vector<std::string> kOneRead{"property", "read", "end"};

WpdValues ResultValues(bool final_reply = false, DWORD mtp = 0x2001) {
    WpdValues result;
    CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&result));
    result->SetErrorValue(WPD_PROPERTY_COMMON_HRESULT, S_OK);
    if (final_reply) result->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_RESPONSE_CODE, mtp);
    return result;
}
WpdLiveViewExchange FinalReply(DWORD mtp = 0x2001) { return {S_OK, ResultValues(true, mtp)}; }
// The begin of a one-byte property read (the Live View status 0xD1A2 and the focus mode word 0xD061 are one byte each).
// With `total` 0 the begin says that no data follows: the read ends there and only its END is sent.
WpdLiveViewExchange PropertyBegin(ULONGLONG total = 1) {
    auto result = ResultValues();
    result->SetStringValue(WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT, L"ctx-property");
    result->SetUnsignedLargeIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_TOTAL_DATA_SIZE, total);
    result->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPTIMAL_TRANSFER_BUFFER_SIZE, 64);
    return {S_OK, result};
}
WpdLiveViewExchange PropertyRead(unsigned char value) {
    static unsigned char byte{};
    byte = value;
    auto result = ResultValues();
    result->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_READ, 1);
    result->SetBufferValue(WPD_PROPERTY_MTP_EXT_TRANSFER_DATA, &byte, 1);
    return {S_OK, result};
}
WpdLiveViewExchange CommandFailedReply() {
    auto result = ResultValues();
    result->SetErrorValue(WPD_PROPERTY_COMMON_HRESULT, E_FAIL);
    return {S_OK, result};
}

// A body that has SendCommand only. Every other method answers E_NOTIMPL, so a camera that used any of them would show. What it saw is
// kept under a lock: the host side of a test reads it while the worker is parked.
class FakeBody final : public IPortableDevice {
public:
    unsigned char live_status{1};               // the byte it answers for the Live View status 0xD1A2
    unsigned char mode{};                       // the byte it answers for the focus mode word 0xD061 (0: AF-S)
    bool status_unreadable{};                   // the begin of the status read fails
    // The body itself refuses the status read with a response code that is not "OK" (0x2019 here). 1: the begin carries the code.
    // 2: the begin has no data and the END carries the code. 0: it answers the read.
    int status_refusal{};
    std::function<void(const Seen&)> on_send;   // runs before the body answers
    std::vector<Seen> Sent() const {
        std::lock_guard lock(mutex_);
        return sent_;
    }
    void Clear() {
        std::lock_guard lock(mutex_);
        sent_.clear();
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IPortableDevice)) {
            *out = static_cast<IPortableDevice*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --references_;
        if (left == 0) delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE Open(LPCWSTR, IPortableDeviceValues*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SendCommand(const DWORD, IPortableDeviceValues* request, IPortableDeviceValues** results) override {
        const auto seen = Read(request);
        {
            std::lock_guard lock(mutex_);
            sent_.push_back(seen);
        }
        if (on_send) on_send(seen);
        WpdLiveViewExchange reply = FinalReply();
        if (seen.what == "property") {
            reading_ = seen.arguments.empty() ? 0 : seen.arguments.front();
            const bool status = reading_ == 0xd1a2;
            if (status_unreadable && status) reply = CommandFailedReply();
            else if (status && status_refusal == 1) reply = FinalReply(0x2019);
            else if (status && status_refusal == 2) reply = PropertyBegin(0);
            else reply = PropertyBegin();
        } else if (seen.what == "read") {
            reply = PropertyRead(reading_ == 0xd1a2 ? live_status : mode);
        } else if (seen.what == "end" && reading_ == 0xd1a2 && status_refusal == 2) {
            reply = FinalReply(0x2019);
        }
        if (results) {
            *results = reply.results.Get();
            if (*results) (*results)->AddRef();
        }
        return reply.status;
    }
    HRESULT STDMETHODCALLTYPE Content(IPortableDeviceContent**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Capabilities(IPortableDeviceCapabilities**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Cancel() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Close() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Advise(const DWORD, IPortableDeviceEventCallback*, IPortableDeviceValues*, LPWSTR*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Unadvise(LPCWSTR) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetPnPDeviceID(LPWSTR*) override { return E_NOTIMPL; }
private:
    mutable std::mutex mutex_;
    std::vector<Seen> sent_;
    DWORD reading_{};                           // the property of the read that is open; the worker's thread alone
    std::atomic<ULONG> references_{1};
};

// The shared flags of a pair, as the session's Run holds them.
struct Pair {
    std::atomic<bool> stop_flag{}, end_observed{};
    std::atomic<unsigned> ready{};
    std::mutex io;
    PreviewShutdownStages stages;
    LivePairShared shared{stop_flag, end_observed, ready, 2, io, stages};
};

void PutWord(std::vector<unsigned char>& data, size_t offset, int value) {
    data[offset] = static_cast<unsigned char>((value >> 8) & 0xff);
    data[offset + 1] = static_cast<unsigned char>(value & 0xff);
}
// A frame with the 384-byte prefix and a JPEG-shaped body, for the camera that reads the words of the AF frame from the header.
std::vector<unsigned char> AfPayload() {
    std::vector<unsigned char> data(390, 0);
    data[384] = 0xff;
    data[385] = 0xd8;
    data[388] = 0xff;
    data[389] = 0xd9;
    PutWord(data, 12, 1280);
    PutWord(data, 14, 852);
    PutWord(data, 24, 160);
    PutWord(data, 26, 120);
    PutWord(data, 28, 500);
    PutWord(data, 30, 300);
    data[48] = 2;
    return data;
}

// One opened camera of a pair, with a fake body and its Live View started. The thread that makes the rig is the camera's worker (the
// first thread that sends), so the worker's steps are called on that thread and the host's side runs on another.
template<class Camera>
struct Rig {
    Pair& pair;
    Camera camera;
    FakeBody* fake{};
    ComPtr<IPortableDevice> keep;
    Rig(Pair& shared_pair, const char* alias) : pair(shared_pair), camera(shared_pair.shared, alias, L"fake-body") {
        fake = new FakeBody;
        keep.Attach(fake);
        {
            std::lock_guard lock(camera.mutex);
            camera.device = keep;
            camera.opened = true;
            camera.opened_identity = std::string("identity-of-") + alias;   // what the core keeps when it opened the session
        }
        camera.Send(BuildWpdLiveViewOperation(WpdLiveViewOperation::Start).Get());
        fake->Clear();
    }
    // The END of the frame whose turn the worker holds, and the decoded frame, in the order of the core's loop.
    void EndOfFrame() {
        camera.OnTransferEnded();
        if constexpr (requires { camera.AfAreaView(); }) {
            Pixels decoded;
            decoded.width = 640;
            decoded.height = 426;
            const auto payload = AfPayload();
            camera.OnFrame(payload, decoded);
            std::lock_guard lock(camera.mutex);
            ++camera.frames;
        }
        camera.OnFrameStored(std::nullopt);
    }
    // The worker's turn of one frame: BetweenFrames (the turn is taken before the BEGIN), then the END and the decoded frame. True when
    // the frame was taken.
    bool Frame() {
        camera.BetweenFrames();
        auto& turn = camera.FocusTurn();
        if (turn.Retired()) return false;
        if (turn.BeginFrame()) {   // BetweenFrames did not take it
            turn.EndFrame(std::nullopt);
            return false;
        }
        EndOfFrame();
        return true;
    }
};

// The worker's step between two frames on this thread, while `host` runs on another thread (it gets a flag that says that the worker
// left the step). A host that leaves the worker parked is helped out by the stop flag, and that is a failed check. True when the step
// threw.
template<class Camera, class Host>
bool StepWithHost(Rig<Camera>& rig, Host host) {
    std::atomic<bool> left{}, forced{};
    std::thread other([&] {
        host(left);
        if (!Eventually([&] { return left.load(); })) {
            forced = true;
            rig.pair.stop_flag = true;
        }
    });
    bool threw = false;
    try { rig.camera.BetweenFrames(); } catch (const std::exception&) { threw = true; }
    left = true;
    other.join();
    check(!forced, "the worker left its step without help");
    return threw;
}

template<class Camera>
void CameraLendsItsSession(const char* which) {
    const auto quiet = std::chrono::milliseconds(40);
    context = std::string(which) + ": no request";
    {
        ClearLog();
        Pair pair;
        Rig<Camera> rig(pair, "CAM-A");
        check(rig.Frame() && rig.Frame(), "frames");
        check(rig.fake->Sent().empty() && rig.camera.Loan().State() == State::Live && rig.camera.LoanBefore() == Before::Unread,
            "without a request the step between two frames reads nothing and the word stays with the Live worker");
        check(LogCount("live_loan_end") == 0, "and no end of a hold is written");
        check(rig.camera.LoanDevice().Get() == rig.keep.Get() && rig.camera.OpenedIdentity() == "identity-of-CAM-A",
            "the open session and the identity kept at its open are given to the host");
        Camera closed(pair.shared, "CAM-B", L"fake-body");
        check(closed.LoanDevice().Get() == nullptr && closed.OpenedIdentity().empty(), "a camera that was not opened gives neither");
    }
    context = std::string(which) + ": lent, and the pair stops while it is lent";
    {
        ClearLog();
        Pair pair;
        Rig<Camera> rig(pair, "CAM-A");
        auto& loan = rig.camera.Loan();
        check(rig.Frame(), "a frame");
        check(loan.RequestHold() && rig.fake->Sent().empty() && loan.State() == State::HoldRequested, "the request itself sends nothing");
        bool held = false, live_on = false, quiet_held = false, lent = false, same_session = false, waited = false, quiet_lent = false,
            returned = false;
        std::vector<Seen> at_held;
        const bool threw = StepWithHost(rig, [&](const std::atomic<bool>& left) {
            held = Eventually([&] { return loan.State() == State::Held; });
            at_held = rig.fake->Sent();
            live_on = rig.camera.LoanBefore() == Before::On;
            std::this_thread::sleep_for(quiet);
            quiet_held = !left && rig.fake->Sent().size() == at_held.size();
            const auto token = loan.Lend();
            lent = token && loan.IsLentTo(*token);
            same_session = rig.camera.LoanDevice().Get() == rig.keep.Get();
            pair.stop_flag = true;                    // the pair stops while the capture has the session
            std::this_thread::sleep_for(quiet);
            waited = token && !left && loan.IsLentTo(*token);
            quiet_lent = rig.fake->Sent().size() == at_held.size();
            returned = token && loan.Return(*token);
        });
        check(!threw && held, "the worker answered at the frame boundary");
        check(Whats(at_held) == kOneRead && StatusReads(at_held) == 1, "exactly one read of the Live View status reached the body before it parked");
        check(live_on, "the value it read is published for the host");
        check(quiet_held, "nothing reaches the body while the worker holds, and it stays in its step");
        check(lent && same_session, "the capture borrows the session that is open");
        check(waited, "a stop while the session is lent does not end the worker's step");
        check(quiet_lent, "nothing reaches the body from the worker while the session is lent");
        check(returned && loan.State() == State::Retired, "after the return the word is retired");
        check(rig.fake->Sent() == at_held, "the worker sent nothing after its one read");
        check(LogCount("live_loan_end=retired") == 1 && rig.camera.FocusStopping() && !rig.camera.failed, "the hold ended by the stop, without a failure");
        rig.camera.OnLoopEnd();                       // the core's loop sees the stop and ends
        check(rig.camera.FocusTurn().Retired() && !loan.RequestHold() && !loan.Lend(), "the camera that ended is not asked or lent again");
        {
            std::lock_guard lock(rig.camera.mutex);   // the core closed the session
            rig.camera.closed = true;
            rig.camera.device.Reset();
        }
        check(rig.camera.LoanDevice().Get() == nullptr, "a closed session is not given to a borrower");
    }
    context = std::string(which) + ": released";
    {
        ClearLog();
        Pair pair;
        Rig<Camera> rig(pair, "CAM-A");
        auto& loan = rig.camera.Loan();
        check(rig.Frame(), "a frame");
        for (int round = 1; round <= 2; ++round) {
            bool held = false, released = false;
            check(loan.RequestHold(), "the host asks");
            const bool threw = StepWithHost(rig, [&](const std::atomic<bool>&) {
                held = Eventually([&] { return loan.State() == State::Held; });
                released = loan.Release();
            });
            check(!threw && held && released && loan.State() == State::Live, "held, then given back to the worker");
            check(LogCount("live_loan_end=released") == round, "the hold ended by the release");
            rig.EndOfFrame();                         // the frame whose turn the worker kept through the hold
            check(rig.Frame() && rig.Frame(), "the frames go on");
            const auto sent = rig.fake->Sent();
            check(StatusReads(sent) == round && static_cast<int>(sent.size()) == 3 * round, "one read for each hold (begin, data, END), and nothing else");
            check(rig.camera.LoanBefore() == Before::On && !rig.camera.failed && !rig.camera.FocusStopping(), "the pair runs on");
        }
    }
    context = std::string(which) + ": Live View off at the boundary";
    {
        Pair pair;
        Rig<Camera> rig(pair, "CAM-A");
        auto& loan = rig.camera.Loan();
        rig.fake->live_status = 0;
        check(rig.Frame() && loan.RequestHold(), "a frame, and the host asks");
        bool held = false, live_off = false;
        (void)StepWithHost(rig, [&](const std::atomic<bool>&) {
            held = Eventually([&] { return loan.State() == State::Held; });
            live_off = rig.camera.LoanBefore() == Before::Off;
            loan.Release();
        });
        check(held && live_off && StatusReads(rig.fake->Sent()) == 1, "the worker parks all the same and says that the Live View was not on");
    }
    context = std::string(which) + ": the pair stops while the worker holds";
    {
        ClearLog();
        Pair pair;
        Rig<Camera> rig(pair, "CAM-A");
        auto& loan = rig.camera.Loan();
        check(rig.Frame() && loan.RequestHold(), "a frame, and the host asks");
        bool held = false;
        (void)StepWithHost(rig, [&](const std::atomic<bool>&) {
            held = Eventually([&] { return loan.State() == State::Held; });
            pair.stop_flag = true;
        });
        check(held && loan.State() == State::Retired && LogCount("live_loan_end=retired") == 1, "the word is retired and the step ends");
        check(Whats(rig.fake->Sent()) == kOneRead && !rig.camera.failed, "nothing was sent after the one read, and it is not a failure");
    }
    context = std::string(which) + ": a reserved focus press runs first";
    {
        Pair pair;
        Rig<Camera> rig(pair, "CAM-A");
        auto& loan = rig.camera.Loan();
        check(rig.Frame(), "a decoded frame");
        check(rig.camera.FocusTurn().Reserve(LiveFocusAction::AutoFocus, false, false, Clock::now()), "a press is reserved");
        check(loan.RequestHold(), "and the host asks for the hold");
        bool held = false;
        std::vector<Seen> at_held;
        (void)StepWithHost(rig, [&](const std::atomic<bool>&) {
            held = Eventually([&] { return loan.State() == State::Held; });
            at_held = rig.fake->Sent();
            loan.Release();
        });
        const auto sent = rig.fake->Sent();
        const std::vector<std::string> expected{"ready", "property", "read", "end", "drive", "ready", "property", "read", "end"};
        check(held && Whats(sent) == expected, "the press runs whole (ready, mode, drive, ready), then the one status read");
        check(sent.size() == expected.size() && sent[1].arguments == std::vector<DWORD>{0xd061} && sent[6].arguments == std::vector<DWORD>{0xd1a2},
            "the first read is the focus mode of the press, the last is the Live View status");
        check(at_held == sent, "the worker answered only after all of it, and sent nothing afterwards");
    }
    context = std::string(which) + ": a request during a frame transfer";
    {
        Pair pair;
        Rig<Camera> rig(pair, "CAM-A");
        auto& loan = rig.camera.Loan();
        check(rig.Frame(), "a frame");
        rig.camera.BetweenFrames();                   // the worker takes the turn for the next frame: no request yet
        check(loan.RequestHold(), "the host asks while the frame is in transfer");
        rig.EndOfFrame();
        check(loan.State() == State::HoldRequested && rig.fake->Sent().empty() && rig.camera.LoanBefore() == Before::Unread,
            "the request is not answered during the transfer or the decode");
        bool held = false;
        (void)StepWithHost(rig, [&](const std::atomic<bool>&) {
            held = Eventually([&] { return loan.State() == State::Held; });
            loan.Release();
        });
        check(held && Whats(rig.fake->Sent()) == kOneRead, "it is answered at the next frame boundary, after the one read");
    }
    context = std::string(which) + ": the status read fails";
    {
        Pair pair;
        Rig<Camera> rig(pair, "CAM-A");
        auto& loan = rig.camera.Loan();
        rig.fake->status_unreadable = true;
        check(rig.Frame() && loan.RequestHold(), "a frame, and the host asks");
        bool threw = false;
        try { rig.camera.BetweenFrames(); } catch (const std::exception&) { threw = true; }
        check(threw, "the failure leaves the worker's step, as a frame that fails");
        check(loan.State() == State::HoldRequested && rig.camera.LoanBefore() == Before::Unread, "the request was not answered");
        rig.camera.OnLoopEnd();                       // the core's loop ends on the failure
        check(loan.State() == State::Retired && !loan.Lend(), "the end of the loop retires the word");
    }
    // #426 stage 4: a body that itself refuses the status read did not say that its Live View is on. The worker parks and says "not
    // on", so the session is not lent and the picture of that press is taken with closed sessions; the camera did not fail. The stage 2
    // session leaves such a worker parked and ends it by the stop of the pair, so the scene ends by that stop.
    for (const int shape : {1, 2}) {
        context = std::string(which) + ": the body refuses the status read" + (shape == 1 ? " at the begin" : " at the END");
        ClearLog();
        Pair pair;
        Rig<Camera> rig(pair, "CAM-A");
        auto& loan = rig.camera.Loan();
        rig.fake->status_refusal = shape;
        check(rig.Frame() && loan.RequestHold(), "a frame, and the host asks");
        bool held = false, live_off = false;
        const bool threw = StepWithHost(rig, [&](const std::atomic<bool>&) {
            held = Eventually([&] { return loan.State() == State::Held; });
            live_off = rig.camera.LoanBefore() == Before::Off;
            pair.stop_flag = true;
        });
        check(!threw && !rig.camera.failed, "a read that the body refuses is not a failure of the camera");
        check(held && live_off, "the worker parks and says that the Live View was not on");
        const std::vector<std::string> sent = shape == 1 ? std::vector<std::string>{"property"} : std::vector<std::string>{"property", "end"};
        check(Whats(rig.fake->Sent()) == sent && StatusReads(rig.fake->Sent()) == 1, "one status read, and nothing after it");
        check(LogCount("live_loan_status_rejected=1") == 1, "the refusal is written to the log once");
        check(loan.State() == State::Retired && !loan.Lend() && LogCount("live_loan_end=retired") == 1,
            "the stop of the pair retires the word, and the session was never lent");
    }
    context = std::string(which) + ": the pair stops during the status read";
    {
        ClearLog();
        Pair pair;
        Rig<Camera> rig(pair, "CAM-A");
        auto& loan = rig.camera.Loan();
        check(rig.Frame() && loan.RequestHold(), "a frame, and the host asks");
        rig.fake->on_send = [&pair](const Seen& seen) { if (seen.what == "read") pair.stop_flag = true; };
        bool threw = false;
        try { rig.camera.BetweenFrames(); } catch (const std::exception&) { threw = true; }
        check(!threw && !rig.camera.failed, "a stop during the read is not a failure of the camera");
        check(Whats(rig.fake->Sent()) == kOneRead, "the read that was begun is ended");
        check(loan.State() == State::Retired && LogCount("live_loan_end=retired") == 1, "and the word is retired at once");
    }
    context = std::string(which) + ": the pair stops before the step";
    {
        Pair pair;
        Rig<Camera> rig(pair, "CAM-A");
        auto& loan = rig.camera.Loan();
        check(rig.Frame() && loan.RequestHold(), "a frame, and the host asks");
        pair.stop_flag = true;
        rig.camera.BetweenFrames();
        check(rig.fake->Sent().empty() && loan.State() == State::HoldRequested, "a worker that stops takes no frame and answers no request");
        rig.camera.OnLoopEnd();
        check(loan.State() == State::Retired && !loan.Release(), "the end of the loop retires the request that was not answered");
    }
}

// ---- The header as a file -----------------------------------------------------------------------------------------------------------------
// The header is read by the units of the camera agent in every build with the focus press: it holds none of the names that those units
// may not hold (the comments included, since some checks read every line), no function object, no device type, no send and no
// preprocessor condition, and it has no change that retires a session whatever its state.
void HeaderAsAFile(const char* path) {
    context = "the header as a file";
    std::ifstream file(path, std::ios::binary);
    std::stringstream buffer;
    buffer << file.rdbuf();
    const std::string text = buffer.str();
    check(text.size() > 1000 && text.find("class ProductLiveLoan final") != std::string::npos, "the header was read");
    for (const char* word : {"PreviewSessionOwner", "PreviewSessionState", "LiveCaptureProbe", "std::function", "IPortableDevice", "ComPtr",
            "SendCommand", "#if", "#elif", "#else", "Retire()", "void Retire("}) {
        const bool absent = text.find(word) == std::string::npos;
        check(absent, word);
    }
}
} // namespace

int main(int argc, char** argv) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    EveryChangeFromEveryState();
    TokensAndTheEnd();
    SameAnswersAsTheDevelopmentWord();
    RacesOnTheWord();
    HoldStepAlone();
    CameraLendsItsSession<FocusCamera>("the focus camera");
    CameraLendsItsSession<AfAreaCamera>("the camera with the move of the AF frame");
    if (argc > 1) HeaderAsAFile(argv[1]);
    else {
        context = "the header as a file";
        check(false, "the path of wpd_product_live_loan.hpp is given as argument 1");
    }
    std::cout << "wpd_product_live_loan_tests: " << (checks - failures) << "/" << checks << " checks passed\n";
    CoUninitialize();
    return failures == 0 ? 0 : 1;
}
