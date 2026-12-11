#pragma once

// The ids of the attached portable devices whose friendly name holds "D810", in the order the system lists them (empty when the list
// cannot be read whole or holds more than 32 devices). It opens nothing: the caller opens a candidate and compares its identity with the
// registration. Shared by the recording destination preparation and the camera settings write of the Agent, each of which keeps its
// own way of opening a candidate.
#include <windows.h>
#include <PortableDevice.h>
#include <PortableDeviceApi.h>
#include <wrl/client.h>

#include <string>
#include <vector>

namespace a0::phase0::experimental {

inline std::vector<std::wstring> FindAttachedD810s() {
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

} // namespace a0::phase0::experimental
