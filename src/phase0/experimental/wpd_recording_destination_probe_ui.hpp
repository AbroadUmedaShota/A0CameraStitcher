// The private Win32 entry for the dedicated recording destination diagnostic.
// Included in the dedicated main after the shared WPD discovery helpers.

class RecordingDestinationProbeCameraAccess final {
public:
    RecordingDestinationProbeCameraAccess(std::wstring id, std::filesystem::path map_path,
        std::string expected_identity, Clock::time_point deadline)
        : id_(std::move(id)), map_path_(std::move(map_path)),
          expected_identity_(std::move(expected_identity)), deadline_(deadline) {}

    ~RecordingDestinationProbeCameraAccess() { (void)Close(); }

    RecordingDestinationPreparationBoundary Boundary() {
        return {
            [this](auto mode) { return OpenVerified(mode); },
            [this] { return port_->ReadLiveActive(); },
            [this] { return port_->ReadDestination(); },
            [this] { return port_->SupportsCameraMemoryWrite(); },
            [this] { return RegistrationMatches() && port_->SetCameraMemoryOnce(); },
            [this] { return Close(); },
        };
    }

private:
    // As in the capture port, wait for a call to Cancel to finish before
    // starting another operation on the device, including Close.
    class ActiveCall {
    public:
        ActiveCall(RecordingDestinationProbeCameraAccess& owner, bool cleanup) : owner_(owner) {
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
        RecordingDestinationProbeCameraAccess& owner_;
    };

    [[nodiscard]] bool MayContinue() const noexcept {
        return !cancelled_ && Clock::now() < deadline_;
    }

    [[nodiscard]] bool RegistrationMatches() const {
        const IdentityMap map(map_path_);
        return map.FindIdentity("CAM-B") == expected_identity_ && map.FindAlias(expected_identity_) == "CAM-B";
    }

    bool OpenVerified(RecordingDestinationSessionMode mode) {
        if (device_ || !close_confirmed_ || !MayContinue() || !RegistrationMatches()) return false;
        Check(CoCreateInstance(CLSID_PortableDeviceFTM, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&device_)),
            "recording destination device");
        auto client = Values();
        Check(client->SetStringValue(WPD_CLIENT_NAME, L"A0 WPD Recording Destination Probe"), "client name");
        Check(client->SetUnsignedIntegerValue(WPD_CLIENT_MAJOR_VERSION, 0), "client version");
        Check(client->SetUnsignedIntegerValue(WPD_CLIENT_MINOR_VERSION, 1), "client version");
        Check(client->SetUnsignedIntegerValue(WPD_CLIENT_REVISION, 0), "client version");
        const DWORD access = mode == RecordingDestinationSessionMode::ReadOnly ? GENERIC_READ : GENERIC_READ | GENERIC_WRITE;
        Check(client->SetUnsignedIntegerValue(WPD_CLIENT_DESIRED_ACCESS, access), "client access");
        Check(client->SetUnsignedIntegerValue(WPD_CLIENT_SECURITY_QUALITY_OF_SERVICE, SECURITY_IMPERSONATION), "client security");
        if (!StartWatchdog()) return false;
        {
            const ActiveCall call(*this, false);
            if (!MayContinue()) return false;
            open_attempted_ = true;
            if (device_->Open(id_.c_str(), client.Get()) != S_OK) return false;
            opened_ = true;
        }
        {
            const ActiveCall call(*this, false);
            if (!MayContinue() || Identity(device_.Get()) != expected_identity_ || !MayContinue()) return false;
        }
        if (!RegistrationMatches() || !MayContinue()) return false;
        port_ = std::make_unique<WpdRecordingDestinationProbePort>(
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
        return true;
    }

    bool StartWatchdog() {
        std::promise<bool> ready;
        auto start = ready.get_future();
        watchdog_ = std::jthread([this, ready = std::move(ready)](std::stop_token stop) mutable {
            const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            ready.set_value(SUCCEEDED(com));
            if (FAILED(com)) return;
            while (!stop.stop_requested()) {
                ComPtr<IPortableDevice> device;
                {
                    std::lock_guard lock(mutex_);
                    const auto now = Clock::now();
                    if (started_ && !cancelled_call_ &&
                        (now - *started_ >= std::chrono::seconds(12) || (!cleanup_ && now >= deadline_))) {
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

    bool Close() noexcept {
        port_.reset();
        opened_ = false;
        if (open_attempted_) {
            open_attempted_ = false;
            close_confirmed_ = false;
            try {
                HRESULT hr;
                {
                    const ActiveCall call(*this, true);
                    hr = device_->Close();
                }
                std::lock_guard lock(mutex_);
                close_confirmed_ = hr == S_OK && !cancelled_call_;
            } catch (...) {}
        }
        watchdog_.request_stop();
        if (watchdog_.joinable()) watchdog_.join();
        device_.Reset();
        return close_confirmed_;
    }

    std::wstring id_;
    std::filesystem::path map_path_;
    std::string expected_identity_;
    Clock::time_point deadline_;
    ComPtr<IPortableDevice> device_;
    std::unique_ptr<WpdRecordingDestinationProbePort> port_;
    bool opened_{}, open_attempted_{}, close_confirmed_{true};
    std::atomic<bool> cancelled_{false};
    std::mutex mutex_;
    std::condition_variable cancel_finished_;
    std::optional<Clock::time_point> started_;
    bool cleanup_{}, cancelled_call_{}, cancel_in_progress_{};
    std::jthread watchdog_;
};

const wchar_t* RecordingDestinationProbeResultText(RecordingDestinationPreparationStatus status) {
    using Status = RecordingDestinationPreparationStatus;
    switch (status) {
    case Status::InvalidBoundary: return L"診断を準備できませんでした。";
    case Status::OpenFailed: return L"右の登録済みカメラとの接続を確かめられませんでした。";
    case Status::LiveStateReadFailed: return L"ライブビューの状態を読み取れませんでした。";
    case Status::LiveActive: return L"ライブビューが動作しているため止めました。";
    case Status::DestinationReadFailed: return L"記録先を読み取れませんでした。";
    case Status::UnknownDestination: return L"記録先が確認できない値だったため止めました。";
    case Status::AlreadyCameraMemory: return L"記録先はすでに本体メモリーです。設定の変更と再接続は行いませんでした。";
    case Status::WriteUnsupported: return L"記録先を本体メモリーに設定できることを確かめられませんでした。";
    case Status::WriteUnconfirmed: return L"記録先の変更結果を確かめられませんでした。";
    case Status::ReadbackMismatch: return L"書き込み直後の記録先が本体メモリーと一致しませんでした。";
    case Status::CloseUnconfirmed: return L"カメラとの接続が閉じたことを確かめられませんでした。";
    case Status::Retained: return L"再接続後も本体メモリーの設定が残りました。";
    case Status::ReturnedToCard: return L"書き込み直後は本体メモリーでしたが、再接続後はカード側に戻りました。";
    }
    return L"診断結果を確認できませんでした。";
}

int RunRecordingDestinationProbeUi() {
    constexpr auto title = L"A0 記録先の保持診断（開発用）";
    constexpr auto confirmation =
        L"登録済みの左右を読み取り専用で照合します。\n\n"
        L"右のカメラ（CAM-B）の記録先がカード側の場合、本体メモリーへ一度だけ変更し、"
        L"直後と再接続後に読み戻します。\n"
        L"異常があれば止めます。シャッター、ライブビュー開始、カード操作は行いません。\n\n"
        L"この診断を開始しますか？";
    if (MessageBoxW(nullptr, confirmation, title, MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES) {
        Log("recording_destination_probe=1 cancelled=1 write_attempted=0");
        return 0;
    }
    try {
        RecordingDestinationPreparationResult result;
        {
            ComScope com;
            const HardwareProcessLease lease;
            if (lease.RecoveredAbandonedOwner()) throw std::runtime_error("previous camera ownership was abandoned");
            const auto deadline = Clock::now() + std::chrono::seconds(30);
            const auto map_path = AgentIdentityMapPath();
            const IdentityMap map(map_path);
            const auto expected = map.FindIdentity("CAM-B");
            if (!expected || expected->empty()) throw std::runtime_error("registered camera required");
            auto ids = DiscoverProbeCameras(map_path);
            RecordingDestinationProbeCameraAccess access(std::move(ids[1]), map_path, *expected, deadline);
            result = CheckRecordingDestinationRetention(access.Boundary());
        }
        Log("recording_destination_probe=1 alias=CAM-B status=" + std::to_string(static_cast<int>(result.status)) +
            " stage=" + std::to_string(static_cast<int>(result.stage)) + " write_attempted=" + std::to_string(result.write_attempted));
        using Status = RecordingDestinationPreparationStatus;
        const bool observed = result.status == Status::Retained || result.status == Status::ReturnedToCard ||
            result.status == Status::AlreadyCameraMemory;
        MessageBoxW(nullptr, RecordingDestinationProbeResultText(result.status), title,
            MB_OK | (observed ? MB_ICONINFORMATION : MB_ICONWARNING));
        return observed ? 0 : 1;
    } catch (...) {
        Log("recording_destination_probe=1 unavailable=1");
        MessageBoxW(nullptr, L"診断を開始できませんでした。登録と接続を確かめてください。", title,
            MB_OK | MB_ICONWARNING);
        return 1;
    }
}
