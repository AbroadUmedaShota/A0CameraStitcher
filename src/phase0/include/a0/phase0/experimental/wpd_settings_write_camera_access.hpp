#pragma once
// Opening a registered camera for the camera settings write channel (#416 stage B, ADR-0038 decisions 6, 9 and 12, M-5;
// ADR-0041). Shared by the development preview and the camera agent: neither has an opening of its own.
//
// The registered camera is opened by the host's own `open` (the host names the WPD client and the access), its identity is
// matched against the registration again by the host's `identity_matches`, and only then are the model and firmware strings of
// the device object read. When anything fails, or the identity does not match, nothing is handed out (an empty transport) and
// the device is closed. The controller gets a transport function, the model and firmware strings and the watchdog's flag,
// never the device. One camera at a time: a second Open before the Close is refused.
//
// The watchdog cancels the device when a call does not return within 12 s and raises the flag; the session then sends nothing
// more. The access is used only by the screen's worker, under the host's hardware lease, which outlives it.
//
// This header has the settings channel's one send port (the transport's SendCommand). No conditional compilation: the
// development preview reaches it only through its entry (wpd_settings_write_preview_entry.hpp).
#include "a0/phase0/experimental/wpd_settings_write.hpp"
#include <PortableDevice.h>
#include <PortableDeviceApi.h>
#include <wrl/client.h>
#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>

namespace a0::phase0::experimental {
// The model and firmware version strings of the device object, read with the identity (no other Content, Properties or
// Resources use). They are compared with the fixed table and never logged or recorded.
inline std::string NarrowSettingsWriteText(const wchar_t* text) {
    if (!text) return {};
    const int length = lstrlenW(text);
    if (length <= 0 || length > 64) return {};
    const int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, length, nullptr, 0, nullptr, nullptr);
    if (n <= 0 || n > 256) return {};
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, length, out.data(), n, nullptr, nullptr);
    return out;
}
inline std::pair<std::string, std::string> SettingsWriteBodyVersion(IPortableDevice* device) {
    std::pair<std::string, std::string> out;
    Microsoft::WRL::ComPtr<IPortableDeviceContent> content;
    Microsoft::WRL::ComPtr<IPortableDeviceProperties> properties;
    Microsoft::WRL::ComPtr<IPortableDeviceKeyCollection> keys;
    WpdValues values;
    if (device->Content(&content) != S_OK || content->Properties(&properties) != S_OK ||
        CoCreateInstance(CLSID_PortableDeviceKeyCollection, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&keys)) != S_OK)
        return out;
    if (keys->Add(WPD_DEVICE_MODEL) != S_OK || keys->Add(WPD_DEVICE_FIRMWARE_VERSION) != S_OK) return out;
    if (FAILED(properties->GetValues(WPD_DEVICE_OBJECT_ID, keys.Get(), &values)) || !values) return out;
    const auto text = [&](REFPROPERTYKEY key) {
        PWSTR raw{};
        std::string s;
        if (values->GetStringValue(key, &raw) == S_OK) s = NarrowSettingsWriteText(raw);
        CoTaskMemFree(raw);
        return s;
    };
    out.first = text(WPD_DEVICE_MODEL);
    out.second = text(WPD_DEVICE_FIRMWARE_VERSION);
    return out;
}

// What the host gives the access. Every function is required: an access without one opens nothing.
struct WpdSettingsWriteCameraHost {
    // Opens the device of `id` for reading and writing (the preview: its Open with GENERIC_READ|GENERIC_WRITE). May throw.
    std::function<Microsoft::WRL::ComPtr<IPortableDevice>(const std::wstring& id)> open;
    // Whether the opened device is the registered body of `camera` (the preview: its identity map). May throw (a mismatch).
    std::function<bool(IPortableDevice* device, D810Camera camera)> identity_matches;
    // The host's log (lines name the camera alias only, never an identifier).
    std::function<void(const std::string&)> log;
};

// D810SettingsCameraAccess over the registered ids of CAM-A and CAM-B (indexed like D810Camera).
class WpdSettingsWriteCameraAccess final: public D810SettingsCameraAccess {
public:
    // How long a call may take before the watchdog cancels the device.
    static constexpr std::chrono::milliseconds kWatchdogLimit{12000};
    WpdSettingsWriteCameraAccess(std::array<std::wstring, 2> ids, WpdSettingsWriteCameraHost host): ids_(std::move(ids)), host_(std::move(host)) {}
    WpdSettingsWriteCameraAccess(const WpdSettingsWriteCameraAccess&) = delete;
    WpdSettingsWriteCameraAccess& operator=(const WpdSettingsWriteCameraAccess&) = delete;
    ~WpdSettingsWriteCameraAccess() override {
        if (open_) CloseSession(*open_, host_.log);
    }
    D810OpenedCamera Open(D810Camera camera) override {
        if (open_) return {}; // never two at once
        const auto index = static_cast<std::size_t>(camera);
        if (index > 1 || ids_[index].empty() || !host_.open || !host_.identity_matches || !host_.log) return {};
        auto session = std::make_unique<Session>();
        session->camera = camera;
        session->alias = D810CameraAlias(camera);
        session->cancelled = std::make_shared<std::atomic<bool>>(false);
        try {
            session->device = host_.open(ids_[index]);
            session->opened = static_cast<bool>(session->device);
        } catch (const std::exception&) {
            host_.log(session->alias + " settings_write_open_failed=1 setting_writes=0");
            return {};
        }
        if (!session->opened) {
            host_.log(session->alias + " settings_write_open_failed=1 setting_writes=0");
            return {};
        }
        std::pair<std::string, std::string> version;
        bool matched = false;
        try {
            matched = host_.identity_matches(session->device.Get(), camera);
            if (matched) version = SettingsWriteBodyVersion(session->device.Get());
        } catch (const std::exception&) {
            matched = false;
        }
        if (!matched) {
            host_.log(session->alias + " settings_write_identity_mismatch=1 setting_writes=0");
            CloseSession(*session, host_.log);
            return {};
        }
        auto* s = session.get();
        // The watchdog only raises the flag and cancels the device; the session sees the flag on the I/O thread.
        s->watchdog = std::jthread([s, log = host_.log](std::stop_token token) {
            if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
                s->cancelled->store(true);
                return;
            }
            while (!token.stop_requested()) {
                if (s->busy && GetTickCount64() - s->tick.load() > static_cast<ULONGLONG>(kWatchdogLimit.count()) && !s->cancelled->exchange(true)) {
                    log(s->alias + " settings write watchdog cancelling stalled I/O; lease retained");
                    s->device->Cancel();
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            CoUninitialize();
        });
        open_ = std::move(session);
        return {[s](IPortableDeviceValues* request) {
                    if (s->cancelled->load()) throw std::runtime_error("settings session cancelled");
                    WpdLiveViewExchange reply;
                    s->tick = GetTickCount64();
                    s->busy = true;
                    reply.status = s->device->SendCommand(0, request, &reply.results);
                    s->busy = false;
                    return reply;
                },
            version.first, version.second, s->cancelled};
    }
    bool Close(D810Camera camera) override {
        if (!open_ || open_->camera != camera) return false;
        const bool closed = CloseSession(*open_, host_.log);
        open_.reset();
        return closed;
    }

private:
    struct Session {
        D810Camera camera{};
        std::string alias;
        Microsoft::WRL::ComPtr<IPortableDevice> device;
        bool opened{};
        std::shared_ptr<std::atomic<bool>> cancelled;
        std::atomic<bool> busy{};
        std::atomic<ULONGLONG> tick{};
        std::jthread watchdog; // Last: joined first, before the state it reads goes away.
    };
    // Close under the watchdog (a stalled Close is cancelled too), then stop the watchdog.
    static bool CloseSession(Session& s, const std::function<void(const std::string&)>& log) {
        bool closed = true;
        if (s.opened) {
            s.tick = GetTickCount64();
            s.busy = true;
            const auto hr = s.device->Close();
            s.busy = false;
            closed = hr == S_OK;
            s.opened = false;
            if (log) log(s.alias + " settings_write_session_closed=" + std::to_string(closed));
        }
        if (s.watchdog.joinable()) {
            s.watchdog.request_stop();
            s.watchdog.join();
        }
        return closed;
    }
    std::array<std::wstring, 2> ids_;
    WpdSettingsWriteCameraHost host_;
    std::unique_ptr<Session> open_;
};
} // namespace a0::phase0::experimental
