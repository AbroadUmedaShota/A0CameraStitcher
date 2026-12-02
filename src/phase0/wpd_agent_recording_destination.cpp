#include "a0/phase0/experimental/wpd_agent_recording_destination.hpp"
#include "a0/phase0/experimental/wpd_recording_destination_camera_access.hpp"
#include "a0/phase0/hardware_process_lease.hpp"

#include <vector>

namespace a0::phase0::experimental {
namespace {

using Access = RecordingDestinationCameraAccess;
using Status = RecordingDestinationPreparationStatus;

class Apartment final {
public:
    Apartment() : status_(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
    ~Apartment() { if (Ready()) CoUninitialize(); }
    bool Ready() const noexcept { return SUCCEEDED(status_); }
    Apartment(const Apartment&) = delete;
    Apartment& operator=(const Apartment&) = delete;
private:
    HRESULT status_;
};

std::vector<std::wstring> FindAttachedD810s() {
    Microsoft::WRL::ComPtr<IPortableDeviceManager> manager;
    if (CoCreateInstance(CLSID_PortableDeviceManager, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&manager)) != S_OK ||
        manager->RefreshDeviceList() != S_OK) return {};
    DWORD count{};
    if (manager->GetDevices(nullptr, &count) != S_OK || count == 0 || count > 32) return {};
    struct DeviceIds {
        std::vector<PWSTR> values;
        ~DeviceIds() { for (const auto id : values) CoTaskMemFree(id); }
    } ids{std::vector<PWSTR>(count, nullptr)};
    if (manager->GetDevices(ids.values.data(), &count) != S_OK || count > ids.values.size()) return {};

    std::vector<std::wstring> candidates;
    for (DWORD index = 0; index < count; ++index) {
        const auto id = ids.values[index];
        if (!id || !*id) return {};
        DWORD length{};
        if (manager->GetDeviceFriendlyName(id, nullptr, &length) != S_OK || length == 0 || length > 4096)
            continue;
        std::wstring name(length, L'\0');
        if (manager->GetDeviceFriendlyName(id, name.data(), &length) != S_OK) return {};
        if (name.find(L"D810") != std::wstring::npos) candidates.emplace_back(id);
    }
    return candidates;
}

RecordingDestinationPreparationPairResult PreflightFailure(Status status, std::optional<std::size_t> index = {}) {
    const RecordingDestinationPreparationResult result{status};
    return {
        !index || *index == 0 ? std::optional{result} : std::nullopt,
        !index || *index == 1 ? std::optional{result} : std::nullopt,
    };
}

RecordingDestinationPreparationPairResult RunPreparation(
    std::string_view digest, std::stop_token stop, Access::Clock::time_point deadline, Access::Clock::time_point expires,
    const Access::Admission& parent_alive, const Access::IdentityReader& read_identity,
    const WpdAgentRecordingDestinationRegistration& read_registration) {
    const Apartment apartment;
    if (!apartment.Ready()) return PreflightFailure(Status::InvalidBoundary);
    const auto may_continue = [stop, deadline, expires, &parent_alive] {
        const auto now = Access::Clock::now();
        return !stop.stop_requested() && now < deadline && now < expires && parent_alive && parent_alive();
    };
    if (!may_continue() || !read_registration) return PreflightFailure(Status::InvalidBoundary);
    const auto registration = read_registration(digest);
    const auto registration_matches = [digest, &may_continue, &read_registration, &registration] {
        return may_continue() && read_registration(digest) == registration;
    };
    if (!registration) return PreflightFailure(Status::InvalidBoundary);

    // Listing candidate WPD IDs opens nothing. Inspect only the two candidates,
    // one at a time, then open again for the fixed preparation.
    auto candidates = FindAttachedD810s();
    if (candidates.size() != 2 || candidates[0] == candidates[1]) return PreflightFailure(Status::OpenFailed);
    std::array<std::wstring, 2> registered_ids;
    for (const auto& candidate : candidates) {
        if (!registration_matches()) return PreflightFailure(Status::InvalidBoundary);
        Access access(candidate, deadline, may_continue, read_identity);
        std::optional<Access::Discovery> found;
        try { found = access.Discover(*registration); }
        catch (...) {}
        if (!access.Close()) return PreflightFailure(Status::CloseUnconfirmed, found ? std::optional{found->index} : std::nullopt);
        if (!found || !registered_ids[found->index].empty()) return PreflightFailure(Status::OpenFailed);
        if (!found->live_active) return PreflightFailure(Status::LiveStateReadFailed, found->index);
        if (*found->live_active) return PreflightFailure(Status::LiveActive, found->index);
        registered_ids[found->index] = candidate;
    }

    Access camera_a(std::move(registered_ids[0]), deadline, may_continue, read_identity,
        (*registration)[0], registration_matches);
    Access camera_b(std::move(registered_ids[1]), deadline, may_continue, read_identity,
        (*registration)[1], registration_matches);
    return PrepareRecordingDestinationPair(camera_a.Boundary(), camera_b.Boundary());
}

} // namespace

WpdAgentRecordingDestinationPreparation MakeWpdAgentRecordingDestinationPreparation(
    const HardwareProcessLease& lease, std::chrono::steady_clock::time_point expires,
    std::function<bool()> parent_alive, std::function<std::string(IPortableDevice*)> read_identity,
    WpdAgentRecordingDestinationRegistration read_registration) {
    if (lease.RecoveredAbandonedOwner()) return {};
    return [expires, parent_alive = std::move(parent_alive), read_identity = std::move(read_identity),
        read_registration = std::move(read_registration)](std::string_view digest, std::stop_token stop,
        Access::Clock::time_point deadline) {
        return RunPreparation(digest, stop, deadline, expires, parent_alive, read_identity, read_registration);
    };
}

} // namespace a0::phase0::experimental
