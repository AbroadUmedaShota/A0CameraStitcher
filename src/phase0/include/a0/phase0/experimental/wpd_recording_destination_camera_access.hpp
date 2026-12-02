#pragma once

#include "a0/phase0/experimental/wpd_recording_destination_port.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <future>
#include <memory>
#include <mutex>
#include <thread>

namespace a0::phase0::experimental {

class RecordingDestinationCameraAccess final {
public:
    using Clock = std::chrono::steady_clock;
    using IdentityReader = std::function<std::string(IPortableDevice*)>;
    using Admission = std::function<bool()>;

    struct Discovery {
        std::size_t index;
        std::optional<bool> live_active;
    };

    RecordingDestinationCameraAccess(std::wstring id, Clock::time_point deadline, Admission may_continue,
        IdentityReader read_identity, std::string expected_identity = {}, Admission registration_matches = {},
        const wchar_t* client_name = L"A0 WPD Recording Destination")
        : id_(std::move(id)), deadline_(deadline), may_continue_(std::move(may_continue)),
          read_identity_(std::move(read_identity)), expected_identity_(std::move(expected_identity)),
          registration_matches_(std::move(registration_matches)), client_name_(client_name) {}

    ~RecordingDestinationCameraAccess() { (void)Close(); }

    RecordingDestinationPreparationBoundary Boundary() {
        return {
            [this](auto mode) { return OpenVerified(mode); },
            [this] { return port_->ReadLiveActive(); },
            [this] { return port_->ReadDestination(); },
            [this] { return port_->SupportsCameraMemoryWrite(); },
            [this] { return RegistrationMatches() && port_->SetCameraMemoryOnce([this] { return RegistrationMatches(); }); },
            [this] { return Close(); },
        };
    }

    // Ask WPD for the access required by the Live View state read. This path
    // gives the fixed port only read-only mode and provides no preparation boundary.
    std::optional<Discovery> Discover(const std::array<std::string, 2>& identities) {
        if (!OpenDevice(GENERIC_READ | GENERIC_WRITE)) return std::nullopt;
        const auto identity = ReadIdentity();
        if (identity.empty()) return std::nullopt;
        const auto found = std::ranges::find(identities, identity);
        if (found == identities.end()) return std::nullopt;
        auto reader = MakePort(RecordingDestinationSessionMode::ReadOnly);
        return Discovery{static_cast<std::size_t>(found - identities.begin()), reader->ReadLiveActive()};
    }

    bool Close() noexcept {
        port_.reset();
        opened_ = false;
        if (open_attempted_) {
            open_attempted_ = false;
            close_confirmed_ = false;
            try {
                HRESULT result;
                {
                    const ActiveCall call(*this, true);
                    result = device_->Close();
                }
                std::lock_guard lock(mutex_);
                close_confirmed_ = result == S_OK && !cancelled_call_;
            } catch (...) {}
        }
        watchdog_.request_stop();
        if (watchdog_.joinable()) watchdog_.join();
        device_.Reset();
        return close_confirmed_;
    }

private:
    class ActiveCall {
    public:
        ActiveCall(RecordingDestinationCameraAccess& owner, bool cleanup) : owner_(owner) {
            std::unique_lock lock(owner_.mutex_);
            owner_.cancel_finished_.wait(lock, [&] { return !owner_.cancel_in_progress_; });
            owner_.started_ = Clock::now();
            owner_.cleanup_ = cleanup;
            owner_.cancelled_call_ = false;
        }
        ~ActiveCall() {
            std::lock_guard lock(owner_.mutex_);
            owner_.started_.reset();
        }
        ActiveCall(const ActiveCall&) = delete;
        ActiveCall& operator=(const ActiveCall&) = delete;
    private:
        RecordingDestinationCameraAccess& owner_;
    };

    static void Check(HRESULT status) {
        if (status != S_OK) throw std::runtime_error("recording destination connection failed");
    }

    bool MayContinue() const noexcept {
        try {
            return !cancelled_ && Clock::now() < deadline_ && may_continue_ && may_continue_();
        } catch (...) {
            return false;
        }
    }

    bool RegistrationMatches() const {
        return registration_matches_ && registration_matches_();
    }

    bool OpenVerified(RecordingDestinationSessionMode mode) {
        if (expected_identity_.empty() || !RegistrationMatches()) return false;
        const DWORD access = mode == RecordingDestinationSessionMode::ReadOnly ? GENERIC_READ : GENERIC_READ | GENERIC_WRITE;
        if (!OpenDevice(access) || ReadIdentity() != expected_identity_ || !RegistrationMatches() || !MayContinue())
            return false;
        port_ = MakePort(mode);
        return true;
    }

    bool OpenDevice(DWORD access) {
        if (device_ || !close_confirmed_ || id_.empty() || !MayContinue()) return false;
        Check(CoCreateInstance(CLSID_PortableDeviceFTM, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&device_)));
        WpdValues client;
        Check(CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&client)));
        Check(client->SetStringValue(WPD_CLIENT_NAME, client_name_));
        Check(client->SetUnsignedIntegerValue(WPD_CLIENT_MAJOR_VERSION, 0));
        Check(client->SetUnsignedIntegerValue(WPD_CLIENT_MINOR_VERSION, 1));
        Check(client->SetUnsignedIntegerValue(WPD_CLIENT_REVISION, 0));
        Check(client->SetUnsignedIntegerValue(WPD_CLIENT_DESIRED_ACCESS, access));
        Check(client->SetUnsignedIntegerValue(WPD_CLIENT_SECURITY_QUALITY_OF_SERVICE, SECURITY_IMPERSONATION));
        if (!StartWatchdog()) return false;
        const ActiveCall call(*this, false);
        if (!MayContinue()) return false;
        open_attempted_ = true;
        opened_ = device_->Open(id_.c_str(), client.Get()) == S_OK;
        return opened_ && MayContinue();
    }

    std::string ReadIdentity() {
        const ActiveCall call(*this, false);
        if (!opened_ || !MayContinue() || !read_identity_) return {};
        auto identity = read_identity_(device_.Get());
        return MayContinue() ? std::move(identity) : std::string{};
    }

    std::unique_ptr<WpdRecordingDestinationPort> MakePort(RecordingDestinationSessionMode mode) {
        return std::make_unique<WpdRecordingDestinationPort>(
            [this](IPortableDeviceValues* request) {
                WpdLiveViewExchange reply;
                {
                    const ActiveCall call(*this, false);
                    if (!opened_ || !MayContinue()) throw std::runtime_error("recording destination session ended");
                    reply.status = device_->SendCommand(0, request, &reply.results);
                }
                if (!MayContinue()) throw std::runtime_error("recording destination operation interrupted");
                return reply;
            },
            [this] { return opened_ && MayContinue(); }, mode);
    }

    bool StartWatchdog() {
        std::promise<bool> ready;
        auto start = ready.get_future();
        watchdog_ = std::jthread([this, ready = std::move(ready)](std::stop_token stop) mutable {
            const auto result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            ready.set_value(SUCCEEDED(result));
            if (FAILED(result)) return;
            while (!stop.stop_requested()) {
                Microsoft::WRL::ComPtr<IPortableDevice> device;
                {
                    std::lock_guard lock(mutex_);
                    const auto now = Clock::now();
                    if (started_ && !cancelled_call_ &&
                        (now - *started_ >= std::chrono::seconds(12) || (!cleanup_ && !MayContinue()))) {
                        cancelled_call_ = true;
                        cancel_in_progress_ = true;
                        cancelled_ = true;
                        device = device_;
                    }
                }
                if (device) {
                    (void)device->Cancel();
                    {
                        std::lock_guard lock(mutex_);
                        cancel_in_progress_ = false;
                    }
                    cancel_finished_.notify_all();
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            CoUninitialize();
        });
        return start.get();
    }

    std::wstring id_;
    Clock::time_point deadline_;
    Admission may_continue_;
    IdentityReader read_identity_;
    std::string expected_identity_;
    Admission registration_matches_;
    const wchar_t* client_name_;
    Microsoft::WRL::ComPtr<IPortableDevice> device_;
    std::unique_ptr<WpdRecordingDestinationPort> port_;
    bool opened_{}, open_attempted_{}, close_confirmed_{true};
    std::atomic<bool> cancelled_{false};
    std::mutex mutex_;
    std::condition_variable cancel_finished_;
    std::optional<Clock::time_point> started_;
    bool cleanup_{}, cancelled_call_{}, cancel_in_progress_{};
    std::jthread watchdog_;
};

} // namespace a0::phase0::experimental
