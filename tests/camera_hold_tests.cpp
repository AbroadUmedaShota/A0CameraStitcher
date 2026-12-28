#include "a0/phase0/experimental/camera_hold.hpp"
#include "record_root_test_seam.hpp"

#include <Windows.h>
#include <Aclapi.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace rs = a0::phase0::record_store;
using namespace a0::phase0::experimental;

const std::vector<std::string> kAliases{"CAM-A", "CAM-B"};
const std::string kMap(64, 'a');
const std::string kChangedMap(64, 'b');
int failures = 0;

void Check(bool condition, std::string_view message) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

class Store final {
public:
    Store() : temp_(TempParent()),
        sandbox_(MakeSandbox(temp_)), root_(MakeRoot(sandbox_)), holds(rs::HoldsLocation::From(root_)) {
        (void)rs::EnsureRootFolders(root_);
    }

    ~Store() {
        if (sandbox_.parent_path() == temp_ && sandbox_.filename().native().starts_with(L"a0-camera-hold-")) {
            std::error_code ignored;
            fs::remove_all(sandbox_, ignored);
        }
    }

    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;

    [[nodiscard]] fs::path Root() const { return root_.Path(); }
    [[nodiscard]] fs::path Folder() const { return Root() / "holds"; }

    void Prepare(CameraHoldSession& session) const {
        const auto initial = ReadCameraHolds(session, holds, kAliases, kMap);
        Check(initial.holds_readable && initial.holds.size() == 1 && initial.holds.front().kind == CameraHoldKind::records_missing,
            "a new root has a single group hold");
        const auto result = ReleaseCameraHold(session, holds, kAliases, kMap, initial.holds.at(0).hold_serial, false, true,
            CameraHoldRecovery::power_cycle);
        Check(result == ReleaseCameraHoldResult::released, "operator confirmation prepares the hold folders");
    }

private:
    static fs::path TempParent() {
        const auto temp = fs::absolute(fs::temp_directory_path()).lexically_normal();
        return temp.filename().empty() ? temp.parent_path() : temp;
    }

    static fs::path MakeSandbox(const fs::path& temp) {
        static unsigned sequence{};
        const auto unique = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" + std::to_string(++sequence);
        const auto sandbox = temp / ("a0-camera-hold-" + unique);
        if (!fs::create_directory(sandbox)) throw std::runtime_error("test sandbox is already present");
        return sandbox;
    }

    static rs::TrustedRecordRoot MakeRoot(const fs::path& sandbox) {
        rs::test_seam::SetKnownFolderBase(sandbox / "A0CameraStitcher");
        rs::test_seam::SetDriveType(DRIVE_FIXED);
        return rs::TrustedRecordRoot::ForKnownFolder();
    }

    fs::path temp_;
    fs::path sandbox_;
    rs::TrustedRecordRoot root_;

public:
    const rs::HoldsLocation holds;
};

// Deny creating a child file without restricting reads of the marks written before the test injects the failure.
class DenyNewFiles final {
public:
    explicit DenyNewFiles(const fs::path& folder) {
        directory_ = CreateFileW(folder.c_str(), READ_CONTROL | WRITE_DAC,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (directory_ == INVALID_HANDLE_VALUE) throw std::runtime_error("test could not open its directory ACL");
        if (!SetTemporaryAcl()) {
            Close();
            throw std::runtime_error("test could not restrict new files in its directory");
        }
        changed_ = true;
    }

    ~DenyNewFiles() {
        if (changed_) {
            const DWORD restored = SetSecurityInfo(directory_, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                nullptr, nullptr, original_acl_, nullptr);
            Check(restored == ERROR_SUCCESS, "restore the test directory ACL");
        }
        Close();
    }

    DenyNewFiles(const DenyNewFiles&) = delete;
    DenyNewFiles& operator=(const DenyNewFiles&) = delete;

private:
    bool SetTemporaryAcl() {
        if (GetSecurityInfo(directory_, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr,
            &original_acl_, nullptr, &original_descriptor_) != ERROR_SUCCESS || !original_acl_) return false;
        alignas(DWORD) std::array<BYTE, SECURITY_MAX_SID_SIZE> world_sid{};
        DWORD sid_size = static_cast<DWORD>(world_sid.size());
        if (!CreateWellKnownSid(WinWorldSid, nullptr, world_sid.data(), &sid_size)) return false;
        EXPLICIT_ACCESSW deny{};
        deny.grfAccessPermissions = FILE_ADD_FILE;
        deny.grfAccessMode = DENY_ACCESS;
        deny.grfInheritance = NO_INHERITANCE;
        deny.Trustee.TrusteeForm = TRUSTEE_IS_SID;
        deny.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
        deny.Trustee.ptstrName = reinterpret_cast<LPWSTR>(world_sid.data());
        PACL restricted = nullptr;
        if (SetEntriesInAclW(1, &deny, original_acl_, &restricted) != ERROR_SUCCESS) return false;
        const DWORD applied = SetSecurityInfo(directory_, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
            nullptr, nullptr, restricted, nullptr);
        (void)LocalFree(restricted);
        return applied == ERROR_SUCCESS;
    }

    void Close() noexcept {
        if (original_descriptor_) (void)LocalFree(original_descriptor_);
        (void)CloseHandle(directory_);
    }

    HANDLE directory_{INVALID_HANDLE_VALUE};
    PSECURITY_DESCRIPTOR original_descriptor_{};
    PACL original_acl_{};
    bool changed_{};
};

void Write(const fs::path& file, std::string_view bytes) {
    std::ofstream output(file, std::ios::binary);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (!output) throw std::runtime_error("could not write test record");
}

[[nodiscard]] std::string Read(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    if (!input) throw std::runtime_error("could not open test record");
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

[[nodiscard]] std::size_t EntryCount(const fs::path& folder) {
    return static_cast<std::size_t>(std::distance(fs::directory_iterator(folder), fs::directory_iterator{}));
}

[[nodiscard]] std::vector<CaptureHoldSignals> NormalFacts() {
    std::vector<CaptureHoldSignals> facts;
    for (const auto& alias : kAliases) {
        CaptureHoldSignals body;
        body.alias = alias;
        body.original_published_and_verified = true;
        body.notification_read_complete = true;
        facts.push_back(body);
    }
    return facts;
}

// The facts of one body of a capture that sent a shutter and saved its original, for the bodies of `aliases` (#460).
[[nodiscard]] std::vector<CaptureHoldSignals> FactsOf(const std::vector<std::string>& aliases) {
    std::vector<CaptureHoldSignals> facts;
    for (const auto& alias : aliases) {
        CaptureHoldSignals body;
        body.alias = alias;
        body.original_published_and_verified = true;
        body.notification_read_complete = true;
        facts.push_back(body);
    }
    return facts;
}

[[nodiscard]] const CameraHold& OnlyRow(const CameraHolds& state, CameraHoldKind kind) {
    Check(state.holds_readable && state.holds.size() == 1 && state.holds.front().kind == kind, "expected exactly one hold of the given kind");
    return state.holds.at(0);
}

void MissingLayout() {
    Store store;
    CameraHoldSession session;
    int calls = 0;
    const auto core = [&] { ++calls; return NormalFacts(); };
    Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, core) == HeldPairCaptureResult::camera_hold && calls == 0,
        "the first capture stops before sending a command");
    Check(!fs::exists(store.Folder()), "reading and pressing capture do not prepare missing holds");
    store.Prepare(session);
    for (const auto& missing : {store.Folder(), store.Root() / "pairs", store.Root() / "approved-settings"}) {
        const auto aside = missing.parent_path() / "aside";
        fs::rename(missing, aside);
        const auto state = ReadCameraHolds(session, store.holds, kAliases, kMap);
        const auto serial = OnlyRow(state, CameraHoldKind::records_missing).hold_serial;
        Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, core) == HeldPairCaptureResult::camera_hold && calls == 0,
            "a missing folder causes zero core calls");
        Check(!fs::exists(missing), "only operator confirmation repairs the missing folder");
        Check(ReleaseCameraHold(session, store.holds, kAliases, kMap, serial, false, true, CameraHoldRecovery::power_cycle) ==
            ReleaseCameraHoldResult::released,
            "confirmation repairs the missing folder");
        Check(fs::is_directory(missing), "the expected folder has been recreated");
        fs::rename(aside, aside.parent_path() / ("previous-" + missing.filename().string()));
    }
}

void PrewriteAndNormalCleanup() {
    Store store;
    CameraHoldSession session;
    store.Prepare(session);
    std::vector<std::pair<std::string, std::int32_t>> clears;
    const auto result = RunHeldPairCapture(session, store.holds, kAliases, kMap, [&] {
        const auto before = ReadCameraHolds(session, store.holds, kAliases, kMap);
        Check(before.holds_readable && before.holds.size() == 2, "both marks exist before the first core call");
        const auto mark = Read(store.Folder() / "CAM-A.power-cycle");
        const std::string prefix = "{\"schemaVersion\":\"a0.camera-agent.wpd-capture-hold.v1\",\"alias\":\"CAM-A\",\"kind\":\"powerCycle\",\"reason\":\"inFlight\",\"holdSerial\":";
        Check(mark.starts_with(prefix) && mark.ends_with('}') && mark.substr(prefix.size(), mark.size() - prefix.size() - 1).find_first_not_of("0123456789") == std::string::npos,
            "the persisted mark contains only the specified JSON fields");
        const auto registration = Read(store.Folder() / "registration.json");
        Check(registration == "{\"schemaVersion\":\"a0.camera-agent.wpd-capture-hold-registration.v1\",\"mapSha256\":\"" + kMap + "\"}",
            "the registration record contains only the schema and map hash");
        return NormalFacts();
    }, [&](const HoldClearedEvent& event) {
        Check(event.code == "holdCleared", "callback reports the fixed clear code");
        clears.emplace_back(event.alias, event.serial);
    });
    Check(result == HeldPairCaptureResult::completed, "normal capture completes");
    Check(ReadCameraHolds(session, store.holds, kAliases, kMap).holds.empty(), "normal capture clears both active marks");
    Check(clears.size() == 2 && EntryCount(store.Folder() / "released") == 0, "both clear callbacks and no operator releases");
    for (const auto& [alias, serial] : clears) {
        Check(fs::is_regular_file(store.Folder() / "cleared" / (alias + ".power-cycle." + std::to_string(serial) + ".json")),
            "the physical mark was archived under its stored serial");
    }
}

void FailureHoldsRemainAfterRestart() {
    const std::array failures_to_signal{&CaptureHoldSignals::authorized_import_incomplete, &CaptureHoldSignals::shutter_uncertain,
        &CaptureHoldSignals::object_after_failure, &CaptureHoldSignals::additional_unattributed_object,
        &CaptureHoldSignals::object_at_preflight, &CaptureHoldSignals::card_image};
    for (const auto flag : failures_to_signal) {
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        const auto result = RunHeldPairCapture(session, store.holds, kAliases, kMap, [&] {
            auto facts = NormalFacts();
            facts[0].*flag = true;
            return facts;
        });
        Check(result == HeldPairCaptureResult::completed, "the core completed and holds were retained");
        if (flag == &CaptureHoldSignals::card_image) {
            const auto current = ReadCameraHolds(session, store.holds, kAliases, kMap);
            Check(current.holds.size() == 2 && current.holds[0].kind == CameraHoldKind::power_cycle &&
                current.holds[0].cause == CameraHoldCause::in_flight && current.holds[1].kind == CameraHoldKind::card_check &&
                current.holds[1].cause == CameraHoldCause::card_image,
                "card notice causes match both v3 rows immediately after capture");
        }
        CameraHoldSession restarted;
        const auto held = ReadCameraHolds(restarted, store.holds, kAliases, kMap);
        const auto expected = flag == &CaptureHoldSignals::card_image ? 2u : 1u;
        Check(held.holds_readable && held.holds.size() == expected, "retained marks survive restart");
        Check(!held.holds.empty() && held.holds.front().alias == kAliases.front() && held.holds.front().kind == CameraHoldKind::power_cycle,
            "the power-cycle check applies only to the affected body and comes first");
        if (expected == 2 && held.holds.size() == 2) {
            Check(held.holds[1].kind == CameraHoldKind::card_check && held.holds[1].cause == CameraHoldCause::card_image &&
                held.holds[1].hold_serial != held.holds[0].hold_serial,
                "card notice creates a second distinct hold on the same body");
        }
        bool called = false;
        Check(RunHeldPairCapture(restarted, store.holds, kAliases, kMap, [&] { called = true; return NormalFacts(); }) == HeldPairCaptureResult::camera_hold && !called,
            "capture after restart sends no commands");
    }
}

void InterruptedNotificationsRemainHeld() {
    for (const bool sent : {false, true}) {
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, [&] {
            auto facts = NormalFacts();
            facts[0].shutter_not_sent = !sent;
            facts[0].original_published_and_verified = sent;
            facts[0].notification_read_complete = false;
            return facts;
        }) == HeldPairCaptureResult::completed, "a completed core can leave unread notifications");
        const auto state = ReadCameraHolds(session, store.holds, kAliases, kMap);
        Check(OnlyRow(state, CameraHoldKind::power_cycle).alias == kAliases.front(), "an incomplete notification read retains its body's hold");
        Check(EntryCount(store.Folder() / "cleared") == 1, "the other body was cleared");
    }
}

void CoreAndCallbackExceptionsPreserveEvidence() {
    struct CoreInterrupted {};
    struct CallbackInterrupted {};
    Store interrupted;
    CameraHoldSession session;
    interrupted.Prepare(session);
    try {
        (void)RunHeldPairCapture(session, interrupted.holds, kAliases, kMap, []() -> std::vector<CaptureHoldSignals> { throw CoreInterrupted{}; });
        Check(false, "core interruption reaches the caller");
    } catch (const CoreInterrupted&) {
        CameraHoldSession restarted;
        Check(ReadCameraHolds(restarted, interrupted.holds, kAliases, kMap).holds.size() == 2, "marks survive an interrupted core");
    }
    Store callback;
    CameraHoldSession fresh;
    callback.Prepare(fresh);
    try {
        (void)RunHeldPairCapture(fresh, callback.holds, kAliases, kMap, NormalFacts, [](const HoldClearedEvent&) { throw CallbackInterrupted{}; });
        Check(false, "callback interruption reaches the caller");
    } catch (const CallbackInterrupted&) {
        Check(ReadCameraHolds(fresh, callback.holds, kAliases, kMap).holds.size() == 1 && EntryCount(callback.Folder() / "cleared") == 1,
            "callback interruption occurs after the first archive and leaves the other mark active");
    }
}

void CardEvidencePrecedesClearCallbacks() {
    struct CallbackInterrupted {};
    Store store;
    CameraHoldSession session;
    store.Prepare(session);
    try {
        (void)RunHeldPairCapture(session, store.holds, kAliases, kMap, [] {
            auto facts = NormalFacts();
            facts[1].card_image = true;
            return facts;
        }, [](const HoldClearedEvent&) { throw CallbackInterrupted{}; });
        Check(false, "clear callback exception keeps its original type");
    } catch (const CallbackInterrupted&) {
        CameraHoldSession restarted;
        const auto holds = ReadCameraHolds(restarted, store.holds, kAliases, kMap);
        Check(holds.holds.size() == 2 && holds.holds[0].alias == kAliases[1] &&
            holds.holds[0].kind == CameraHoldKind::power_cycle && holds.holds[1].kind == CameraHoldKind::card_check &&
            holds.holds[1].cause == CameraHoldCause::card_image,
            "the second camera's card evidence is persisted before the first safe camera's callback");
    }
}

void PendingCardRecordRequiresCardCheck() {
    Store store;
    CameraHoldSession session;
    store.Prepare(session);
    Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, [] {
        auto facts = NormalFacts();
        facts[0].object_at_preflight = true;
        return facts;
    }) == HeldPairCaptureResult::completed, "fixture retains the first body's prewrite");
    // A card-record write was interrupted before its partial could be published.
    const auto partial = store.Folder() / "CAM-A.card-check.partial";
    Write(partial, "{");
    CameraHoldSession restarted;
    const auto after = ReadCameraHolds(restarted, store.holds, kAliases, kMap);
    Check(after.holds.size() == 2 && after.holds[0].kind == CameraHoldKind::power_cycle &&
        after.holds[1].kind == CameraHoldKind::card_check && after.holds[1].cause == CameraHoldCause::record_unreadable,
        "a pending card file is a separate card check after restart");
    Check(ReleaseCameraHold(restarted, store.holds, kAliases, kMap, after.holds.at(0).hold_serial, false, true,
        CameraHoldRecovery::power_cycle) == ReleaseCameraHoldResult::hold_changed,
        "power cycle alone is insufficient for a restarted unresolved capture");
    Check(ReleaseCameraHold(restarted, store.holds, kAliases, kMap, after.holds.at(0).hold_serial, false, true,
        CameraHoldRecovery::power_cycle_and_card_check) == ReleaseCameraHoldResult::released,
        "combined confirmation releases only the power hold");
    const auto held = ReadCameraHolds(restarted, store.holds, kAliases, kMap);
    const auto& row = OnlyRow(held, CameraHoldKind::card_check);
    Check(fs::is_regular_file(partial) && row.cause == CameraHoldCause::record_unreadable &&
        row.recovery == CameraHoldRecovery::card_check, "the separate card record keeps its card-only confirmation");
    Check(ReleaseCameraHold(restarted, store.holds, kAliases, kMap, row.hold_serial, false, true, CameraHoldRecovery::card_check) ==
        ReleaseCameraHoldResult::released && !fs::exists(partial), "card confirmation archives the pending record");
}

void UnreadableAndUnknownRecords() {
    Store store;
    CameraHoldSession session;
    store.Prepare(session);
    Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, NormalFacts) == HeldPairCaptureResult::completed,
        "fixture has a matching registration record");
    const auto active = store.Folder() / "CAM-A.power-cycle";
    for (const auto text : {"", "{\"schemaVersion\":", "{\"schemaVersion\":\"future-format\",\"alias\":\"CAM-A\",\"kind\":\"powerCycle\",\"reason\":\"inFlight\",\"holdSerial\":9}"}) {
        Write(active, text);
        const auto state = ReadCameraHolds(session, store.holds, kAliases, kMap);
        const auto& row = OnlyRow(state, CameraHoldKind::power_cycle);
        Check(row.cause == CameraHoldCause::record_unreadable && row.hold_serial > 0, "malformed records hold the named body and have a visible serial");
        Check(ReleaseCameraHold(session, store.holds, kAliases, kMap, 0, false, true, std::nullopt) == ReleaseCameraHoldResult::hold_changed,
            "release without a matching serial is refused");
        // #466: the kind comes from the name of the record, and without a card record of the body the power cycle is the only step.
        Check(row.recovery == CameraHoldRecovery::power_cycle, "an unreadable power record without a card record asks for the power cycle only");
        Check(ReleaseCameraHold(session, store.holds, kAliases, kMap, row.hold_serial, false, true,
            CameraHoldRecovery::power_cycle_and_card_check) == ReleaseCameraHoldResult::hold_changed,
            "a proof for a step that is not asked for does not release the hold");
        Check(ReleaseCameraHold(session, store.holds, kAliases, kMap, row.hold_serial, false, true, CameraHoldRecovery::power_cycle) ==
            ReleaseCameraHoldResult::released, "operator can archive an unreadable active entry");
    }
    const auto unknown = store.Folder() / "unknown.ext";
    const auto unknown_folder = store.Folder() / "unrecognized-folder";
    Write(active, "{");
    Write(unknown, "retained");
    fs::create_directory(unknown_folder);
    Write(unknown_folder / "inside", "retained");
    const auto state = ReadCameraHolds(session, store.holds, kAliases, kMap);
    Check(state.holds.size() == 2 && state.holds.front().kind == CameraHoldKind::unknown_record && !state.holds.front().alias,
        "unknown group hold comes before the body hold");
    const auto serial = state.holds.at(0).hold_serial;
    Check(ReleaseCameraHold(session, store.holds, kAliases, kMap, serial, false, true, CameraHoldRecovery::power_cycle) ==
        ReleaseCameraHoldResult::released,
        "operator can archive the unknown entries together");
    Check(fs::is_regular_file(active) && !fs::exists(unknown) && !fs::exists(unknown_folder), "group release leaves the named body hold in place");
    Check(EntryCount(store.Folder() / "released") == 5, "unknown directory and file were moved alongside the prior three archives");
}

void ReleaseRequiresCurrentSerialAndClosedSessions() {
    Store store;
    CameraHoldSession session;
    store.Prepare(session);
    Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, [] {
        auto facts = NormalFacts();
        facts[0].authorized_import_incomplete = true;
        return facts;
    }) == HeldPairCaptureResult::completed, "fixture retains a valid hold");
    const auto state = ReadCameraHolds(session, store.holds, kAliases, kMap);
    const auto serial = OnlyRow(state, CameraHoldKind::power_cycle).hold_serial;
    Check(ReleaseCameraHold(session, store.holds, kAliases, kMap, serial, true, true, CameraHoldRecovery::power_cycle) ==
        ReleaseCameraHoldResult::capture_running,
        "capture must have finished");
    Check(ReleaseCameraHold(session, store.holds, kAliases, kMap, serial, false, false, CameraHoldRecovery::power_cycle) ==
        ReleaseCameraHoldResult::live_running,
        "live and its sessions must be closed");
    const auto active = store.Folder() / "CAM-A.power-cycle";
    Write(active, "changed");
    Check(ReleaseCameraHold(session, store.holds, kAliases, kMap, serial, false, true, CameraHoldRecovery::power_cycle) ==
        ReleaseCameraHoldResult::hold_changed,
        "a replacement entry is never moved using the old serial");
    const auto fresh = ReadCameraHolds(session, store.holds, kAliases, kMap);
    Check(ReleaseCameraHold(session, store.holds, kAliases, kMap, fresh.holds.at(0).hold_serial, false, true,
        CameraHoldRecovery::power_cycle) == ReleaseCameraHoldResult::released,
        "the newly observed hold can be released");
    Check(!fs::exists(active) && EntryCount(store.Folder() / "released") == 1, "release moves the record without discarding it");
}

void RegistrationChanges() {
    Store store;
    CameraHoldSession session;
    store.Prepare(session);
    Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, [] {
        auto facts = NormalFacts();
        facts[0].object_at_preflight = true;
        return facts;
    }) == HeldPairCaptureResult::completed, "fixture retains a hold of the old registration");
    const std::vector<std::string> changed_aliases{"CAM-C", "CAM-D"};
    const auto group = ReadCameraHolds(session, store.holds, changed_aliases, kChangedMap);
    const auto serial = OnlyRow(group, CameraHoldKind::registration_changed).hold_serial;
    bool called = false;
    Check(RunHeldPairCapture(session, store.holds, changed_aliases, kChangedMap, [&] { called = true; return NormalFacts(); }) == HeldPairCaptureResult::camera_hold && !called,
        "new aliases do not bypass a hold of the old registration");
    Check(ReleaseCameraHold(session, store.holds, changed_aliases, kChangedMap, serial, false, true, CameraHoldRecovery::power_cycle) ==
        ReleaseCameraHoldResult::hold_changed, "registration change cannot skip card confirmation when moving a capture hold");
    Check(ReleaseCameraHold(session, store.holds, changed_aliases, kChangedMap, serial, false, true,
        CameraHoldRecovery::power_cycle_and_card_check) == ReleaseCameraHoldResult::released,
        "explicit confirmation archives old marks and map record");
    Check(EntryCount(store.Folder() / "released") == 2, "old hold and old map bytes were archived");
    Check(ReadCameraHolds(session, store.holds, kAliases, kMap).holds.empty(), "registration can change freely when no holds remain");
    Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, NormalFacts) == HeldPairCaptureResult::completed,
        "the next capture updates the map and proceeds");
    Check(EntryCount(store.Folder() / "released") == 3, "outdated map was archived instead of overwritten");
}

void UnwritablePreflightDoesNotCallCore() {
    Store store;
    CameraHoldSession session;
    store.Prepare(session);
    Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, NormalFacts) == HeldPairCaptureResult::completed,
        "fixture created the initial map file");
    const auto registration = store.Folder() / "registration.json";
    const HANDLE locked = CreateFileW(registration.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (locked == INVALID_HANDLE_VALUE) throw std::runtime_error("test could not lock the registration file");
    bool called = false;
    const auto result = RunHeldPairCapture(session, store.holds, kAliases, kChangedMap, [&] { called = true; return NormalFacts(); });
    (void)CloseHandle(locked);
    Check(result == HeldPairCaptureResult::record_unwritable && !called, "unwritable preflight is a refusal with no core call");
    Check(fs::is_regular_file(registration), "failed archive leaves registration in place");
}

void UnrecordableCardImageAsksForBothStepsInItsProcess() {
    Store store;
    CameraHoldSession session;
    store.Prepare(session);
    std::optional<DenyNewFiles> deny;
    const auto result = RunHeldPairCapture(session, store.holds, kAliases, kMap, [&] {
        Check(fs::is_regular_file(store.Folder() / "CAM-A.power-cycle"), "power mark precedes the first camera instruction");
        deny.emplace(store.Folder());
        auto facts = NormalFacts();
        facts[0].card_image = true;
        return facts;
    });
    deny.reset();
    Check(result == HeldPairCaptureResult::hold_finalization_failed, "new card evidence could not be written");
    Check(!fs::exists(store.Folder() / "CAM-A.card-check") && !fs::exists(store.Folder() / "CAM-A.card-check.partial"),
        "the failure left neither full nor partial card evidence");

    // The body reported a card image, so it stays held until its card is checked. No card record exists, so the process that saw the
    // card image remembers it: its power-cycle hold asks for both steps, and the power cycle alone does not release it.
    {
        const auto state = ReadCameraHolds(session, store.holds, kAliases, kMap);
        Check(state.holds_readable && state.holds.size() == 2, "both prewritten marks still hold capture");
        const auto& marked = state.holds.at(0);
        Check(marked.alias == "CAM-A" && marked.kind == CameraHoldKind::power_cycle &&
            marked.recovery == CameraHoldRecovery::power_cycle_and_card_check,
            "the process that saw the card image asks for the power cycle and the card check");
        const auto& other = state.holds.at(1);
        Check(other.alias == "CAM-B" && other.kind == CameraHoldKind::power_cycle && other.recovery == CameraHoldRecovery::power_cycle,
            "the body that reported no card image is asked for the power cycle only");
        for (const auto proof : {CameraHoldRecovery::power_cycle, CameraHoldRecovery::card_check}) {
            Check(ReleaseCameraHold(session, store.holds, kAliases, kMap, marked.hold_serial, false, true, proof) ==
                ReleaseCameraHoldResult::hold_changed, "one step alone cannot release the hold of the body that reported a card image");
        }
        Check(ReleaseCameraHold(session, store.holds, kAliases, kMap, marked.hold_serial, false, true, std::nullopt) ==
            ReleaseCameraHoldResult::hold_changed, "a serial without operator confirmation cannot release the hold");
        const auto again = ReadCameraHolds(session, store.holds, kAliases, kMap);
        Check(again.holds.size() == 2 && again.holds.at(0).hold_serial == marked.hold_serial &&
            again.holds.at(0).recovery == CameraHoldRecovery::power_cycle_and_card_check, "the refused releases changed nothing");
    }

    // A process started afterwards has no record of the card image: no card-check record could be written, and nothing else on disk says
    // it. It asks for the power cycle only (#466).
    CameraHoldSession restarted;
    const auto restarted_state = ReadCameraHolds(restarted, store.holds, kAliases, kMap);
    Check(restarted_state.holds_readable && restarted_state.holds.size() == 2, "both marks hold capture after a restart");
    const auto& restarted_mark = restarted_state.holds.at(0);
    Check(restarted_mark.alias == "CAM-A" && restarted_mark.kind == CameraHoldKind::power_cycle &&
        restarted_mark.recovery == CameraHoldRecovery::power_cycle,
        "a retained mark without a card record asks for the power cycle only after a restart");
    for (const auto proof : {CameraHoldRecovery::power_cycle_and_card_check, CameraHoldRecovery::card_check}) {
        Check(ReleaseCameraHold(restarted, store.holds, kAliases, kMap, restarted_mark.hold_serial, false, true, proof) ==
            ReleaseCameraHoldResult::hold_changed, "a proof for a step that is not asked for cannot release the hold");
    }
    bool called = false;
    Check(RunHeldPairCapture(restarted, store.holds, kAliases, kMap, [&] { called = true; return NormalFacts(); }) ==
        HeldPairCaptureResult::camera_hold && !called, "a restart cannot capture before the power cycle is confirmed");

    // In the process that saw the card image, both steps release the hold, and only the named camera's.
    const auto current = ReadCameraHolds(session, store.holds, kAliases, kMap).holds.at(0);
    Check(ReleaseCameraHold(session, store.holds, kAliases, kMap, current.hold_serial, false, true,
        CameraHoldRecovery::power_cycle_and_card_check) == ReleaseCameraHoldResult::released,
        "the current serial and both steps release the named hold");
    Check(!fs::exists(store.Folder() / "CAM-A.power-cycle") && fs::is_regular_file(store.Folder() / "CAM-B.power-cycle"),
        "recovery applies only to the named camera");
}

// #466: when a card record of the same body exists, its power-cycle hold still asks for both steps after a restart, and a card record of
// the other body does not change the first body's power-cycle-only text. Each hold of a body is judged by the records of that body.
void CardRecordKeepsBothStepsForItsOwnBodyOnly() {
    Store store;
    CameraHoldSession session;
    store.Prepare(session);
    Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, [] {
        auto facts = NormalFacts();
        facts[1].card_image = true;
        return facts;
    }) == HeldPairCaptureResult::completed, "a card image of the second body is recorded as card evidence");
    CameraHoldSession restarted;
    const auto state = ReadCameraHolds(restarted, store.holds, kAliases, kMap);
    Check(state.holds_readable && state.holds.size() == 2 && state.holds[0].alias == kAliases[1] &&
        state.holds[0].kind == CameraHoldKind::power_cycle && state.holds[1].alias == kAliases[1] &&
        state.holds[1].kind == CameraHoldKind::card_check, "the second body holds its power cycle and its card check");
    Check(state.holds[0].recovery == CameraHoldRecovery::power_cycle_and_card_check, "a power cycle beside a card record asks for both steps");
    Check(state.holds[1].recovery == CameraHoldRecovery::card_check, "the card record keeps its own card-only confirmation");
    Check(ReleaseCameraHold(restarted, store.holds, kAliases, kMap, state.holds[0].hold_serial, false, true,
        CameraHoldRecovery::power_cycle) == ReleaseCameraHoldResult::hold_changed,
        "the power cycle alone does not release a body that has a card record");
    Check(ReleaseCameraHold(restarted, store.holds, kAliases, kMap, state.holds[0].hold_serial, false, true,
        CameraHoldRecovery::power_cycle_and_card_check) == ReleaseCameraHoldResult::released,
        "both steps release the power-cycle hold of the body that has a card record");

    // The first body has no card record: a power-cycle hold of it asks for the power cycle only, whatever the second body has.
    Store other;
    CameraHoldSession other_session;
    other.Prepare(other_session);
    Check(RunHeldPairCapture(other_session, other.holds, kAliases, kMap, [] {
        auto facts = NormalFacts();
        facts[0].authorized_import_incomplete = true;
        facts[1].card_image = true;
        return facts;
    }) == HeldPairCaptureResult::completed, "the first body keeps a power-cycle hold and the second a card record");
    CameraHoldSession other_restarted;
    const auto both = ReadCameraHolds(other_restarted, other.holds, kAliases, kMap);
    bool first_is_power_only = false;
    bool second_is_combined = false;
    for (const auto& row : both.holds) {
        if (row.kind != CameraHoldKind::power_cycle) continue;
        if (row.alias == kAliases[0]) first_is_power_only = row.recovery == CameraHoldRecovery::power_cycle;
        if (row.alias == kAliases[1]) second_is_combined = row.recovery == CameraHoldRecovery::power_cycle_and_card_check;
    }
    Check(first_is_power_only && second_is_combined, "a card record of one body does not add the card step to the other body");
}

void KnownOutcomeKeepsOrdinaryRecoveryInThisSession() {
    Store store;
    CameraHoldSession session;
    store.Prepare(session);
    Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, [] {
        auto facts = NormalFacts();
        facts[0].original_published_and_verified = false;
        facts[0].shutter_not_sent = true;
        facts[0].object_at_preflight = true;
        return facts;
    }) == HeldPairCaptureResult::completed, "fixture has a retained mark for a known no-shutter result");
    const auto incoming = ReadCameraHolds(session, store.holds, kAliases, kMap);
    const auto& marked = OnlyRow(incoming, CameraHoldKind::power_cycle);
    Check(marked.recovery == CameraHoldRecovery::power_cycle, "confirmed in-session outcomes keep ordinary power-cycle recovery");
    fs::rename(store.Root() / "approved-settings", store.Root() / "previous-settings");
    const auto missing = ReadCameraHolds(session, store.holds, kAliases, kMap);
    const auto& repair = OnlyRow(missing, CameraHoldKind::records_missing);
    Check(repair.recovery == CameraHoldRecovery::power_cycle && ReleaseCameraHold(session, store.holds, kAliases, kMap,
        repair.hold_serial, false, true, CameraHoldRecovery::power_cycle) == ReleaseCameraHoldResult::released,
        "layout repair keeps its ordinary group confirmation");
    Check(fs::is_regular_file(store.Folder() / "CAM-A.power-cycle"), "layout repair preserves the retained mark");
    const std::vector<std::string> remaining_aliases{"CAM-B"};
    const auto unknown = ReadCameraHolds(session, store.holds, remaining_aliases, kMap);
    const auto& group = OnlyRow(unknown, CameraHoldKind::unknown_record);
    Check(group.recovery == CameraHoldRecovery::power_cycle_and_card_check, "an unknown group cannot archive a camera mark without both checks");
    Check(ReleaseCameraHold(session, store.holds, remaining_aliases, kMap, group.hold_serial, false, true,
        CameraHoldRecovery::power_cycle) == ReleaseCameraHoldResult::hold_changed, "ordinary unknown-record confirmation preserves unrelated camera evidence");
    const auto original = ReadCameraHolds(session, store.holds, kAliases, kMap);
    Check(ReleaseCameraHold(session, store.holds, kAliases, kMap, original.holds.at(0).hold_serial, false, true,
        CameraHoldRecovery::power_cycle) == ReleaseCameraHoldResult::released, "power-only proof still releases a known outcome when targeted");
}


// #460: a capture of the bodies that Live View found writes a mark for those bodies only, and a body that was not marked is not touched:
// no mark is written, moved or cleared for it. What is read stays every registered body.
void OnlyTheMarkedBodyIsMarkedAndCleared() {
    for (const std::string present : {"CAM-A", "CAM-B"}) {
        const std::string absent = present == "CAM-A" ? "CAM-B" : "CAM-A";
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        std::vector<std::pair<std::string, std::int32_t>> clears;
        const auto result = RunHeldPairCapture(session, store.holds, kAliases, kMap, [&] {
            Check(fs::is_regular_file(store.Folder() / (present + ".power-cycle")), "the present body's mark precedes the first camera instruction");
            Check(!fs::exists(store.Folder() / (absent + ".power-cycle")) && !fs::exists(store.Folder() / (absent + ".card-check")),
                "no mark is written for the body that was not found");
            Check(ReadCameraHolds(session, store.holds, kAliases, kMap).holds.size() == 1, "one mark holds capture while the core runs");
            return FactsOf({present});
        }, [&](const HoldClearedEvent& event) { clears.emplace_back(event.alias, event.serial); }, std::vector<std::string>{present});
        Check(result == HeldPairCaptureResult::completed, "a capture of the present body completes");
        Check(clears.size() == 1 && clears.front().first == present, "only the present body's mark is cleared");
        Check(ReadCameraHolds(session, store.holds, kAliases, kMap).holds.empty(), "nothing holds capture afterwards");
        Check(EntryCount(store.Folder() / "cleared") == 1 && EntryCount(store.Folder() / "released") == 0, "one archived mark and no release");
        Check(!fs::exists(store.Folder() / (absent + ".power-cycle")), "the absent body still has no mark");
        // The registration record is the same one a capture of both bodies writes.
        Check(Read(store.Folder() / "registration.json") ==
            "{\"schemaVersion\":\"a0.camera-agent.wpd-capture-hold-registration.v1\",\"mapSha256\":\"" + kMap + "\"}",
            "the registration record is the one of a capture of both bodies");
    }
}

// The reading side does not depend on which bodies are marked: a hold on any registered body stops the capture before any core call or
// write, and the record of that hold stays byte for byte as it was, whether it belongs to the body that is marked or to the one that is not.
void RetainedHoldOfEitherBodyStopsASubsetCapture() {
    for (const std::string held_alias : {"CAM-A", "CAM-B"}) {
        for (const std::string present : {"CAM-A", "CAM-B"}) {
            Store store;
            CameraHoldSession session;
            store.Prepare(session);
            Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, [&] {
                auto facts = NormalFacts();
                for (auto& body : facts)
                    if (body.alias == held_alias) body.authorized_import_incomplete = true;
                return facts;
            }) == HeldPairCaptureResult::completed, "fixture retains one body's hold");
            const auto record = store.Folder() / (held_alias + ".power-cycle");
            const auto before = Read(record);
            const auto registration = Read(store.Folder() / "registration.json");
            bool called = false;
            Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, [&] { called = true; return FactsOf({present}); }, {},
                std::vector<std::string>{present}) == HeldPairCaptureResult::camera_hold && !called,
                "a hold on either body stops a capture of one body before any command");
            Check(Read(record) == before && Read(store.Folder() / "registration.json") == registration,
                "the retained record and the registration stay byte for byte as they were");
            const auto other = held_alias == "CAM-A" ? "CAM-B" : "CAM-A";
            Check(!fs::exists(store.Folder() / (std::string(other) + ".power-cycle")), "no mark was written for the other body");
            Check(EntryCount(store.Folder() / "cleared") == 1 && EntryCount(store.Folder() / "released") == 0,
                "nothing was cleared or released by the refused capture");
            Check(ReadCameraHolds(session, store.holds, kAliases, kMap).holds.size() == 1, "the one hold remains");
        }
    }
}

// A retained hold after a capture of one body is that body's alone, and it stops the next capture of either kind.
void RetainedHoldAfterASubsetCaptureIsOnlyThatBodys() {
    Store store;
    CameraHoldSession session;
    store.Prepare(session);
    Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, [] {
        auto facts = FactsOf({"CAM-B"});
        facts[0].shutter_uncertain = true;
        return facts;
    }, {}, std::vector<std::string>{"CAM-B"}) == HeldPairCaptureResult::completed, "a retained failure of the present body completes the core");
    const auto state = ReadCameraHolds(session, store.holds, kAliases, kMap);
    const auto& row = OnlyRow(state, CameraHoldKind::power_cycle);
    Check(row.alias == "CAM-B" && row.cause == CameraHoldCause::shutter_uncertain, "the hold is the present body's and keeps its cause");
    Check(!fs::exists(store.Folder() / "CAM-A.power-cycle"), "the absent body has none");
    bool called = false;
    Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, [&] { called = true; return NormalFacts(); }) == HeldPairCaptureResult::camera_hold && !called,
        "a capture of both bodies stops for it");
    Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, [&] { called = true; return FactsOf({"CAM-A"}); }, {},
        std::vector<std::string>{"CAM-A"}) == HeldPairCaptureResult::camera_hold && !called, "so does a capture of the other body alone");
}

// The facts the core returns are the marked bodies' facts: a set for a body that was not marked is a mismatch, and the marks stay.
void FactsMustBeTheMarkedBodies() {
    Store store;
    CameraHoldSession session;
    store.Prepare(session);
    Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, NormalFacts, {}, std::vector<std::string>{"CAM-A"}) ==
        HeldPairCaptureResult::hold_finalization_failed, "facts for a body that was not marked finalize nothing");
    Check(fs::is_regular_file(store.Folder() / "CAM-A.power-cycle") && !fs::exists(store.Folder() / "CAM-B.power-cycle"),
        "the mark of the marked body stays and none appears for the other");
    Store wrong_body;
    CameraHoldSession other_session;
    wrong_body.Prepare(other_session);
    Check(RunHeldPairCapture(other_session, wrong_body.holds, kAliases, kMap, [] { return FactsOf({"CAM-B"}); }, {},
        std::vector<std::string>{"CAM-A"}) == HeldPairCaptureResult::hold_finalization_failed, "facts of the wrong body finalize nothing");
}

// A list of bodies to mark that is empty, repeats a body or names one that is not registered is refused whole, before anything is written.
void InvalidMarkListsAreRefusedBeforeAnyWrite() {
    for (const auto& bad : {std::vector<std::string>{}, std::vector<std::string>{"CAM-A", "CAM-A"}, std::vector<std::string>{"CAM-C"},
            std::vector<std::string>{"CAM-A", "CAM-C"}}) {
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        bool called = false;
        Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, [&] { called = true; return NormalFacts(); }, {}, bad) ==
            HeldPairCaptureResult::record_unwritable && !called, "an invalid list of bodies to mark is refused with no core call");
        Check(!fs::exists(store.Folder() / "registration.json") && !fs::exists(store.Folder() / "CAM-A.power-cycle") &&
            !fs::exists(store.Folder() / "CAM-B.power-cycle"), "nothing was written");
    }
}

// Naming both bodies is the same as naming none: the marks, the registration and the clears are those of a capture of both bodies.
void NamingBothBodiesIsTheDefault() {
    std::vector<std::string> trace[2];
    for (const int named : {0, 1}) {
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        const auto result = RunHeldPairCapture(session, store.holds, kAliases, kMap, [&] {
            trace[named].push_back(Read(store.Folder() / "CAM-A.power-cycle").substr(0, 60));
            trace[named].push_back(std::to_string(fs::exists(store.Folder() / "CAM-B.power-cycle")));
            return NormalFacts();
        }, [&](const HoldClearedEvent& event) { trace[named].push_back(std::string(event.alias)); },
            named == 0 ? std::nullopt : std::optional<std::vector<std::string>>{kAliases});
        trace[named].push_back(std::to_string(static_cast<int>(result)));
        trace[named].push_back(std::to_string(EntryCount(store.Folder() / "cleared")));
        trace[named].push_back(std::to_string(ReadCameraHolds(session, store.holds, kAliases, kMap).holds.size()));
    }
    Check(trace[0] == trace[1], "naming both bodies gives the same marks, clears and result as naming none");
}

// #466: a body whose shutter was acknowledged and which made no photograph (the capture core states it as CaptureNoPhotograph, having read
// the notices to the end with no image notice, no completion and no failed read) has its mark cleared, because the outcome is confirmed.
void NoPhotographClearsTheMark() {
    for (const auto reason : {CaptureNoPhotograph::out_of_focus, CaptureNoPhotograph::no_photograph_notice}) {
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        const auto result = RunHeldPairCapture(session, store.holds, kAliases, kMap, [&] {
            auto facts = NormalFacts();
            facts[0].original_published_and_verified = false;
            facts[0].no_photograph = reason;
            return facts;
        });
        Check(result == HeldPairCaptureResult::completed, "a capture with a stated no-photograph outcome completes");
        Check(ReadCameraHolds(session, store.holds, kAliases, kMap).holds.empty(), "a stated no-photograph outcome leaves no mark");
        Check(EntryCount(store.Folder() / "cleared") == 2, "both marks were archived as cleared, not deleted");
    }
}

// The statement of no photograph does not stand alone: every other fact that says a photograph may exist, or that the notices were not
// read to the end, keeps the mark as before.
void NoPhotographDoesNotOverrideOtherEvidence() {
    const std::array blockers{&CaptureHoldSignals::authorized_import_incomplete, &CaptureHoldSignals::shutter_uncertain,
        &CaptureHoldSignals::object_after_failure, &CaptureHoldSignals::additional_unattributed_object,
        &CaptureHoldSignals::object_at_preflight, &CaptureHoldSignals::card_image};
    for (const auto flag : blockers) {
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, [&] {
            auto facts = NormalFacts();
            facts[0].original_published_and_verified = false;
            facts[0].no_photograph = CaptureNoPhotograph::no_photograph_notice;
            facts[0].*flag = true;
            return facts;
        }) == HeldPairCaptureResult::completed, "the core completed and the mark was judged");
        const auto state = ReadCameraHolds(session, store.holds, kAliases, kMap);
        Check(state.holds_readable && !state.holds.empty() && state.holds.front().alias == kAliases.front() &&
            state.holds.front().kind == CameraHoldKind::power_cycle,
            "another fact that a photograph may exist keeps the mark of that body");
    }
    {
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, [&] {
            auto facts = NormalFacts();
            facts[0].original_published_and_verified = false;
            facts[0].no_photograph = CaptureNoPhotograph::no_photograph_notice;
            facts[0].notification_read_complete = false;
            return facts;
        }) == HeldPairCaptureResult::completed, "unread notices are judged");
        Check(OnlyRow(ReadCameraHolds(session, store.holds, kAliases, kMap), CameraHoldKind::power_cycle).alias == kAliases.front(),
            "notices that were not read to the end keep the mark");
    }
    {
        // Without the statement, a body that sent the shutter and published no original keeps its mark, as before.
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        Check(RunHeldPairCapture(session, store.holds, kAliases, kMap, [&] {
            auto facts = NormalFacts();
            facts[0].original_published_and_verified = false;
            return facts;
        }) == HeldPairCaptureResult::completed, "the core completed");
        Check(OnlyRow(ReadCameraHolds(session, store.holds, kAliases, kMap), CameraHoldKind::power_cycle).alias == kAliases.front(),
            "a shutter without an original and without the statement keeps the mark");
    }
}

// #466 (a): a core that throws leaves the marks of the bodies that were handed nothing archived as cleared, and rethrows; a body that may
// have been handed something keeps its mark.
void ThrowingCoreReleasesOnlyBodiesThatWereHandedNothing() {
    struct CoreInterrupted {};
    for (const int sent_to : {-1, 0, 1}) {
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        const NothingSentProbe nothing_sent = [&](std::string_view alias) { return sent_to < 0 || alias != kAliases[static_cast<std::size_t>(sent_to)]; };
        std::vector<std::string> cleared;
        try {
            (void)RunHeldPairCapture(session, store.holds, kAliases, kMap, []() -> std::vector<CaptureHoldSignals> { throw CoreInterrupted{}; },
                [&](const HoldClearedEvent& event) { cleared.push_back(std::string(event.alias)); }, std::nullopt, nothing_sent);
            Check(false, "the exception of the core reaches the caller after the release");
        } catch (const CoreInterrupted&) {
            CameraHoldSession restarted;
            const auto left = ReadCameraHolds(restarted, store.holds, kAliases, kMap);
            if (sent_to < 0) {
                Check(left.holds_readable && left.holds.empty() && cleared.size() == 2U, "nothing was sent to either body: both marks are cleared");
            } else {
                Check(left.holds_readable && left.holds.size() == 1U &&
                    left.holds.front().alias == kAliases[static_cast<std::size_t>(sent_to)] && cleared.size() == 1U,
                    "only the mark of the body that may have been sent something stays");
            }
            Check(EntryCount(store.Folder() / "cleared") == (sent_to < 0 ? 2U : 1U), "released marks were archived, not deleted");
        }
    }
    // Without a probe nothing is released, as before.
    Store store;
    CameraHoldSession session;
    store.Prepare(session);
    try {
        (void)RunHeldPairCapture(session, store.holds, kAliases, kMap, []() -> std::vector<CaptureHoldSignals> { throw CoreInterrupted{}; });
        Check(false, "the exception reaches the caller");
    } catch (const CoreInterrupted&) {
        CameraHoldSession restarted;
        Check(ReadCameraHolds(restarted, store.holds, kAliases, kMap).holds.size() == 2U, "no probe: both marks stay");
    }
}

// #466 (a): a check after the core that fails (facts of the wrong bodies) leaves the result `unsent_marks_released` only when every mark of
// this run could be archived because nothing was sent; otherwise the result is the failure it was.
void FailedCheckReleasesWhenNothingWasSent() {
    for (const bool nothing_sent_to_b : {true, false}) {
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        const NothingSentProbe nothing_sent = [&](std::string_view alias) { return alias == kAliases[0] || nothing_sent_to_b; };
        const auto result = RunHeldPairCapture(session, store.holds, kAliases, kMap, [] {
            auto facts = NormalFacts();
            facts.pop_back();
            return facts;
        }, {}, std::nullopt, nothing_sent);
        Check(result == (nothing_sent_to_b ? HeldPairCaptureResult::unsent_marks_released : HeldPairCaptureResult::hold_finalization_failed),
            "a failed check names the release only when every mark was released");
        const auto left = ReadCameraHolds(session, store.holds, kAliases, kMap).holds.size();
        Check(left == (nothing_sent_to_b ? 0U : 1U), "the mark of a body that may have been sent something stays");
    }
}

// ---- #466 H1: what the Agent remembers of a body after a silent failure ----

// A shutter was acknowledged for CAM-A, no notice of a photograph ever came and nothing else was seen (CaptureNoPhotograph); CAM-B saved its original.
[[nodiscard]] std::vector<CaptureHoldSignals> SilentFacts(std::size_t body = 0) {
    auto facts = NormalFacts();
    facts[body].original_published_and_verified = false;
    facts[body].no_photograph = CaptureNoPhotograph::no_photograph_notice;
    return facts;
}

// The capture stopped at its checks (no shutter) and the preflight read of `body` held a completion notice left over from an earlier capture.
[[nodiscard]] std::vector<CaptureHoldSignals> LateNoticeFacts(std::size_t body = 0) {
    auto facts = NormalFacts();
    for (auto& entry : facts) {
        entry.original_published_and_verified = false;
        entry.shutter_not_sent = true;
    }
    facts[body].completion_notice_at_preflight = true;
    return facts;
}

struct QuietRun {
    HeldPairCaptureResult result{};
    QuietHoldOutcomes quiet;
};

[[nodiscard]] QuietRun RunQuiet(Store& store, CameraHoldSession& session, const std::vector<CaptureHoldSignals>& facts) {
    QuietRun run;
    run.result = RunHeldPairCapture(session, store.holds, kAliases, kMap, [&] { return facts; }, {}, std::nullopt, {}, &run.quiet);
    return run;
}

[[nodiscard]] bool HoldsOnly(CameraHoldSession& session, Store& store, std::string_view alias) {
    const auto state = ReadCameraHolds(session, store.holds, kAliases, kMap);
    return state.holds_readable && state.holds.size() == 1 && state.holds.front().alias == alias &&
        state.holds.front().kind == CameraHoldKind::power_cycle;
}

[[nodiscard]] bool NoHolds(CameraHoldSession& session, Store& store) {
    const auto state = ReadCameraHolds(session, store.holds, kAliases, kMap);
    return state.holds_readable && state.holds.empty();
}

// What the person does on the preparation screen: confirm the recovery that the hold itself asks for.
void ReleaseTheHold(CameraHoldSession& session, Store& store) {
    const auto state = ReadCameraHolds(session, store.holds, kAliases, kMap);
    Check(state.holds_readable && state.holds.size() == 1, "one hold to release");
    if (state.holds.size() != 1) return;
    const auto& hold = state.holds.front();
    Check(ReleaseCameraHold(session, store.holds, kAliases, kMap, hold.hold_serial, false, true, hold.recovery) ==
        ReleaseCameraHoldResult::released, "the hold was released on the preparation screen");
}

// B2: the first silent failure of a body lets its mark go; the next one with no imported original of that body between keeps it.
void SilentFailureIsLetGoOnceAndKeptWhenItRepeats() {
    Store store;
    CameraHoldSession session;
    store.Prepare(session);
    auto run = RunQuiet(store, session, SilentFacts());
    Check(run.result == HeldPairCaptureResult::completed && NoHolds(session, store) && run.quiet.empty(), "the first silent failure lets the mark go");
    run = RunQuiet(store, session, SilentFacts());
    Check(run.result == HeldPairCaptureResult::completed && HoldsOnly(session, store, "CAM-A") &&
        run.quiet.size() == 1U && run.quiet.at("CAM-A") == QuietHoldKept::repeated_silent_failure,
        "the second silent failure in a row keeps the mark of that body and says why");
    {
        const auto row = OnlyRow(ReadCameraHolds(session, store.holds, kAliases, kMap), CameraHoldKind::power_cycle);
        Check(row.cause == CameraHoldCause::in_flight && row.recovery == CameraHoldRecovery::power_cycle,
            "the kept mark asks for a power cycle only, the recovery of a confirmed outcome");
    }
    // The person power-cycled the camera and released the hold: the count starts again, so the next silent failure is let go like a first one.
    ReleaseTheHold(session, store);
    run = RunQuiet(store, session, SilentFacts());
    Check(run.result == HeldPairCaptureResult::completed && NoHolds(session, store) && run.quiet.empty(),
        "the release of a power-cycle hold forgets the silent failures: the next one is let go again");
    run = RunQuiet(store, session, SilentFacts());
    Check(HoldsOnly(session, store, "CAM-A") && run.quiet.size() == 1U, "and the one after it is kept");
    ReleaseTheHold(session, store);
    // An original of that body, imported and verified, ends the count.
    run = RunQuiet(store, session, NormalFacts());
    Check(run.result == HeldPairCaptureResult::completed && NoHolds(session, store) && run.quiet.empty(), "a normal capture clears the marks");
    run = RunQuiet(store, session, SilentFacts());
    Check(NoHolds(session, store) && run.quiet.empty(), "after an imported original the next silent failure is let go again");
    run = RunQuiet(store, session, SilentFacts());
    Check(HoldsOnly(session, store, "CAM-A") && run.quiet.size() == 1U, "and the one after it is kept");
}

// The count is for each body. An out-of-focus answer is not a silent failure and neither starts nor adds to it. A restart forgets it.
void SilentFailureCountIsForEachBodyAndOnlyForSilence() {
    {
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        (void)RunQuiet(store, session, SilentFacts(0));
        const auto run = RunQuiet(store, session, SilentFacts(1));
        Check(NoHolds(session, store) && run.quiet.empty(), "a silent failure of the other body is its own first one");
    }
    {
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        auto facts = SilentFacts();
        facts[0].no_photograph = CaptureNoPhotograph::out_of_focus;
        for (int i = 0; i < 3; ++i) {
            const auto run = RunQuiet(store, session, facts);
            Check(run.result == HeldPairCaptureResult::completed && NoHolds(session, store) && run.quiet.empty(),
                "an out-of-focus answer lets the mark go every time");
        }
        const auto run = RunQuiet(store, session, SilentFacts());
        Check(NoHolds(session, store) && run.quiet.empty(), "and does not count as a silent failure");
    }
    {
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        (void)RunQuiet(store, session, SilentFacts());
        CameraHoldSession restarted;
        const auto run = RunQuiet(store, restarted, SilentFacts());
        Check(NoHolds(restarted, store) && run.quiet.empty(), "a restarted Agent has forgotten the silent failure");
    }
    {
        // A silent failure whose notices were not all read is not a confirmed outcome: its mark stays for that reason and it is not counted.
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        auto unread = SilentFacts();
        unread[0].notification_read_complete = false;
        auto run = RunQuiet(store, session, unread);
        Check(HoldsOnly(session, store, "CAM-A") && run.quiet.empty(), "unread notices keep the mark for their own reason");
        ReleaseTheHold(session, store);
        run = RunQuiet(store, session, SilentFacts());
        Check(NoHolds(session, store) && run.quiet.empty(), "and the unread one was not counted");
    }
}

// B1: after a silent failure was let go, a completion notice read by a preflight of that body means a photograph came late: the mark stays and
// says it is a late notice (the cause of an image notice at the preflight). A leftover completion alone, or one after the watch ended, is let go.
void LateCompletionNoticeAfterASilentFailureKeepsTheMark() {
    {
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        const auto run = RunQuiet(store, session, LateNoticeFacts());
        Check(run.result == HeldPairCaptureResult::completed && NoHolds(session, store) && run.quiet.empty(),
            "a leftover completion notice of a body that made no silent failure is let go");
    }
    {
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        (void)RunQuiet(store, session, SilentFacts());
        const auto run = RunQuiet(store, session, LateNoticeFacts());
        Check(run.result == HeldPairCaptureResult::completed && HoldsOnly(session, store, "CAM-A") &&
            run.quiet.size() == 1U && run.quiet.at("CAM-A") == QuietHoldKept::late_notice,
            "a completion notice at the next preflight of a watched body keeps its mark and says why");
        const auto row = OnlyRow(ReadCameraHolds(session, store.holds, kAliases, kMap), CameraHoldKind::power_cycle);
        Check(row.cause == CameraHoldCause::object_at_preflight && row.recovery == CameraHoldRecovery::power_cycle,
            "the cause is the one of a notice of a photograph at the preflight");
        // The person power-cycles the camera and releases the hold: the watch is over.
        ReleaseTheHold(session, store);
        const auto after = RunQuiet(store, session, LateNoticeFacts());
        Check(NoHolds(session, store) && after.quiet.empty(), "after the release of the hold the watch has ended");
    }
    {
        // The other body is not watched: its late notice is let go, and the watched body's mark goes with a run that saw nothing late.
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        (void)RunQuiet(store, session, SilentFacts(0));
        const auto run = RunQuiet(store, session, LateNoticeFacts(1));
        Check(NoHolds(session, store) && run.quiet.empty(), "a completion notice of an unwatched body is let go");
    }
    {
        // An imported original of the body ends the watch.
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        (void)RunQuiet(store, session, SilentFacts());
        (void)RunQuiet(store, session, NormalFacts());
        const auto run = RunQuiet(store, session, LateNoticeFacts());
        Check(NoHolds(session, store) && run.quiet.empty(), "after an imported original the watch has ended");
    }
    {
        // An image notice at the preflight keeps the mark as it always did, and is not reported as the memory's decision.
        Store store;
        CameraHoldSession session;
        store.Prepare(session);
        (void)RunQuiet(store, session, SilentFacts());
        auto facts = LateNoticeFacts();
        facts[0].completion_notice_at_preflight = false;
        facts[0].object_at_preflight = true;
        const auto run = RunQuiet(store, session, facts);
        Check(HoldsOnly(session, store, "CAM-A") && run.quiet.empty(), "an image notice keeps the mark for its own reason");
    }
}

} // namespace

int main() {
    for (const auto test : {MissingLayout, PrewriteAndNormalCleanup, FailureHoldsRemainAfterRestart,
        InterruptedNotificationsRemainHeld, CoreAndCallbackExceptionsPreserveEvidence, CardEvidencePrecedesClearCallbacks,
        PendingCardRecordRequiresCardCheck, UnreadableAndUnknownRecords,
        ReleaseRequiresCurrentSerialAndClosedSessions, RegistrationChanges, UnwritablePreflightDoesNotCallCore,
        UnrecordableCardImageAsksForBothStepsInItsProcess, CardRecordKeepsBothStepsForItsOwnBodyOnly,
        KnownOutcomeKeepsOrdinaryRecoveryInThisSession,
        OnlyTheMarkedBodyIsMarkedAndCleared, RetainedHoldOfEitherBodyStopsASubsetCapture, RetainedHoldAfterASubsetCaptureIsOnlyThatBodys,
        FactsMustBeTheMarkedBodies, InvalidMarkListsAreRefusedBeforeAnyWrite, NamingBothBodiesIsTheDefault,
        NoPhotographClearsTheMark, NoPhotographDoesNotOverrideOtherEvidence, ThrowingCoreReleasesOnlyBodiesThatWereHandedNothing,
        FailedCheckReleasesWhenNothingWasSent, SilentFailureIsLetGoOnceAndKeptWhenItRepeats,
        SilentFailureCountIsForEachBodyAndOnlyForSilence, LateCompletionNoticeAfterASilentFailureKeepsTheMark}) {
        try {
            test();
        } catch (...) {
            Check(false, "unexpected error from a camera hold test scene");
        }
    }
    return failures == 0 ? 0 : 1;
}
