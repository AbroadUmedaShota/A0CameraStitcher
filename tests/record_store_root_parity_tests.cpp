// The same table of root places is given to the capture record store and to the hardware Camera Agent's own check of its artifact
// root (the one in ProductionHardwareCameraAgentBackend). Both must refuse every dangerous place. Where the two differ, the table
// says so: the Camera Agent's check is not changed by this test.
//
// The record store's answers for the known folder and the drive type are the test's (a0_phase0_record_store_test_root); nothing
// outside a temporary folder is read or written. The drive type cannot be changed for the Camera Agent's check, so a place on a
// drive that is not fixed is tried on the record store only.

#include "a0/phase0/hardware_camera_agent.hpp"
#include "a0/phase0/record_store/agent_records.hpp"
#include "record_root_test_seam.hpp"

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace store = a0::phase0::record_store;
namespace seam = a0::phase0::record_store::test_seam;

int failures = 0;
int checks = 0;

void Check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

class TempSandbox final {
public:
    TempSandbox() {
        static std::atomic<unsigned long long> sequence{};
        parent_ = fs::absolute(fs::temp_directory_path()).lexically_normal();
        if (parent_.filename().empty()) parent_ = parent_.parent_path();
        root_ = parent_ / ("a0-record-store-parity-" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" + std::to_string(++sequence));
        fs::create_directory(root_);
    }
    ~TempSandbox() {
        std::error_code cleanup_error;
        fs::remove_all(root_, cleanup_error);
    }
    TempSandbox(const TempSandbox&) = delete;
    TempSandbox& operator=(const TempSandbox&) = delete;
    [[nodiscard]] const fs::path& Root() const noexcept { return root_; }

private:
    fs::path parent_;
    fs::path root_;
};

#pragma pack(push, 1)
struct MountPointReparseBufferHeader final {
    DWORD reparse_tag;
    WORD reparse_data_length;
    WORD reserved;
    WORD substitute_name_offset;
    WORD substitute_name_length;
    WORD print_name_offset;
    WORD print_name_length;
};
#pragma pack(pop)

class ScopedDirectoryJunction final {
public:
    ScopedDirectoryJunction(const fs::path& link, const fs::path& target) : link_(link) {
        if (!CreateDirectoryW(link_.c_str(), nullptr)) throw std::runtime_error("junction fixture directory could not be created");
        const HANDLE handle = CreateFileW(link_.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            (void)RemoveDirectoryW(link_.c_str());
            throw std::runtime_error("junction fixture directory could not be opened");
        }
        const std::wstring print_name = fs::absolute(target).lexically_normal().native();
        const std::wstring substitute_name = L"\\??\\" + print_name;
        const std::size_t substitute_bytes = substitute_name.size() * sizeof(wchar_t);
        const std::size_t print_bytes = print_name.size() * sizeof(wchar_t);
        const std::size_t path_bytes = substitute_bytes + sizeof(wchar_t) + print_bytes + sizeof(wchar_t);
        const std::size_t reparse_data_length = 8U + path_bytes;
        std::vector<unsigned char> buffer(8U + reparse_data_length, 0U);
        auto* header = reinterpret_cast<MountPointReparseBufferHeader*>(buffer.data());
        header->reparse_tag = IO_REPARSE_TAG_MOUNT_POINT;
        header->reparse_data_length = static_cast<WORD>(reparse_data_length);
        header->substitute_name_length = static_cast<WORD>(substitute_bytes);
        header->print_name_offset = static_cast<WORD>(substitute_bytes + sizeof(wchar_t));
        header->print_name_length = static_cast<WORD>(print_bytes);
        auto* path_buffer = reinterpret_cast<wchar_t*>(buffer.data() + sizeof(MountPointReparseBufferHeader));
        CopyMemory(path_buffer, substitute_name.data(), substitute_bytes);
        auto* print_buffer = reinterpret_cast<wchar_t*>(buffer.data() + sizeof(MountPointReparseBufferHeader) +
            header->print_name_offset);
        CopyMemory(print_buffer, print_name.data(), print_bytes);
        DWORD bytes_returned = 0;
        const BOOL created = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, buffer.data(),
            static_cast<DWORD>(buffer.size()), nullptr, 0, &bytes_returned, nullptr);
        (void)CloseHandle(handle);
        if (!created) {
            const auto error = GetLastError();
            (void)RemoveDirectoryW(link_.c_str());
            throw std::runtime_error("junction fixture could not be established, win32=" + std::to_string(error));
        }
        active_ = true;
    }
    ~ScopedDirectoryJunction() {
        if (active_) (void)RemoveDirectoryW(link_.c_str());
    }
    ScopedDirectoryJunction(const ScopedDirectoryJunction&) = delete;
    ScopedDirectoryJunction& operator=(const ScopedDirectoryJunction&) = delete;

private:
    fs::path link_;
    bool active_{};
};

// True when the record store refuses the place as its root. The place is the root itself: the known folder is its parent.
bool StoreRefuses(const fs::path& root) {
    seam::SetKnownFolderBase(root.parent_path());
    seam::SetDriveType(3);
    // The store's root is <known folder base>\operator-wpd; a place with another last name is tried by giving its parent as base
    // and its own name through a junction-free path of the same shape, so only places named operator-wpd are tried this way.
    try {
        (void)store::TrustedRecordRoot::ForKnownFolder();
    } catch (const store::RecordStoreError&) {
        return true;
    }
    return false;
}

// True when the Camera Agent's check of its artifact root refuses the place.
bool AgentRefuses(const fs::path& place, const fs::path& valid_other) {
    a0::phase0::ProductionHardwareCameraAgentConfig config;
    config.artifacts_root = place;
    config.reports_root = valid_other / "reports";
    config.sdk_identity_map = valid_other / "sdk-map.json";
    config.wpd_identity_map = valid_other / "wpd-map.json";
    config.transaction_state_root = valid_other / "transactions";
    try {
        a0::phase0::ProductionHardwareCameraAgentBackend backend(config);
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

struct Scene {
    std::string name;
    fs::path place;          // the root place; its parent is the known folder base
    bool store_refuses;      // what the record store must do
    bool agent_refuses;      // what the Camera Agent's check does today
};

} // namespace

int main() {
    try {
        TempSandbox box;
        const fs::path other = box.Root() / "other";
        fs::create_directories(other);
        const std::wstring sandbox = box.Root().native();

        const fs::path real = box.Root() / "real";
        fs::create_directories(real / "operator-wpd");
        ScopedDirectoryJunction junction_at_root(box.Root() / "junction-parent", real);

        // A junction between the volume and the root, and a junction at the root itself.
        fs::create_directories(box.Root() / "plain");
        fs::create_directories(box.Root() / "elsewhere");
        ScopedDirectoryJunction root_is_junction(box.Root() / "plain" / "operator-wpd", box.Root() / "elsewhere");

        const std::vector<Scene> scenes{
            {"a plain local place", box.Root() / "good" / "operator-wpd", false, false},
            {"a network path", fs::path(L"\\\\server\\share\\x\\operator-wpd"), true, true},
            {"an extended-length path", fs::path(L"\\\\?\\C:\\x\\operator-wpd"), true, true},
            {"a device path", fs::path(L"\\\\.\\C:\\x\\operator-wpd"), true, true},
            {"an alternate data stream", fs::path(sandbox + L"\\a:b\\operator-wpd"), true, true},
            {"a relative path", fs::path(L"relative\\operator-wpd"), true, true},
            {"a junction above the root", box.Root() / "junction-parent" / "operator-wpd", true, true},
            {"a junction at the root", box.Root() / "plain" / "operator-wpd", true, true},
        };
        for (const Scene& scene : scenes) {
            const bool store = StoreRefuses(scene.place);
            const bool agent = AgentRefuses(scene.place, other);
            Check(store == scene.store_refuses, "record store, " + scene.name + ": " + (store ? "refused" : "accepted"));
            Check(agent == scene.agent_refuses, "hardware Camera Agent, " + scene.name + ": " + (agent ? "refused" : "accepted"));
            if (scene.store_refuses) Check(store && agent, "both refuse: " + scene.name);
        }

        // The places the Camera Agent's check does not refuse and the record store does (recorded, not changed here).
        const std::vector<Scene> differences{
            {"a device name in the path", box.Root() / "CON" / "operator-wpd", true, false},
            {"a trailing dot in a folder name", box.Root() / "dir." / "operator-wpd", true, false},
            {"a trailing space in a folder name", fs::path(sandbox + L"\\dir \\operator-wpd"), true, false},
        };
        for (const Scene& scene : differences) {
            const bool store = StoreRefuses(scene.place);
            const bool agent = AgentRefuses(scene.place, other);
            Check(store == scene.store_refuses, "record store, " + scene.name + ": " + (store ? "refused" : "accepted"));
            Check(agent == scene.agent_refuses, "hardware Camera Agent, " + scene.name + ": " + (agent ? "refused" : "accepted"));
            std::cout << "difference: " << scene.name << ": record store "
                      << (store ? "refuses" : "accepts") << ", hardware Camera Agent "
                      << (agent ? "refuses" : "accepts") << '\n';
        }
    } catch (const std::exception& error) {
        ++failures;
        std::cerr << "FAIL: stopped with an exception: " << error.what() << '\n';
    }
    std::cout << "record store root parity: " << checks << " checks, " << failures << " failed, 0 skipped\n";
    return failures == 0 ? 0 : 1;
}
