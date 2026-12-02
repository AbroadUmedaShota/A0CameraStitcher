// The private Win32 entry for the dedicated recording destination diagnostic.
// Included in the dedicated main after the shared WPD discovery helpers.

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
    case Status::PreparedCameraMemory: return L"記録先を本体メモリーに変更しました。";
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
            RecordingDestinationCameraAccess access(std::move(ids[1]), deadline, [] { return true; },
                [](IPortableDevice* device) { return Identity(device); }, *expected, [&] {
                    const IdentityMap current(map_path);
                    return current.FindIdentity("CAM-B") == expected && current.FindAlias(*expected) == "CAM-B";
                }, L"A0 WPD Recording Destination Probe");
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
