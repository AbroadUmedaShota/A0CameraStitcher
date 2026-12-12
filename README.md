# A0 Camera Stitcher

社内名称「大判撮影ツール（A0対応）」の開発リポジトリです。製品は、Nikon D810一台で検証済み原画像を撮影・保存する`SingleCamera`と、固定したD810二台で静止平面原稿を順次撮影して一枚へ合成する`DualCamera`を明示選択できる構成を目標とします。接続台数からmodeを推定せず、二台構成の不足時に一台構成へ自動降格しません。

## 現在の段階

2026-09-17時点の`main`はPR #202までを含む`2efa30e7259c3c76e7f98bdba26127d4aa47207f`です。従来のdedicated single-slot spool経路ではSingleCameraの実機撮影・回収・耐久が合格済みですが、別評価中のSDK PC直接保存は2回とも`FailedPartial / image_event_timeout`で、PC原本を保存できていません。したがってPC直接保存は未受入であり、従来経路の合格やMVP完成へ読み替えません。現在の匿名証拠と次工程は[現在の開発状況](docs/CURRENT_STATUS.md#2026-09-16-pc直接保存の実機評価)を参照してください。

PR #202のSDRAM事前確認・匿名診断追加はsoftware-only CIと独立レビューに合格し、2026-09-17に`main`へ統合しました。これは追加実機撮影やPC原本保存の合格を意味しません。

総合状態は`in-progress`です。2026-08-26にNikon D810一台、`SingleCamera`、`CAM-A`のCamera Agent撮影経路でone-shot 1/1、10/10 characterization、Product Ownerによるp95 `14.643秒`承認、100/100耐久を完了しました。111件の原画像再検証も合格し、原画像消失・誤削除・曖昧採用・自動retry・復旧不能停止は各0件です。ただし、実WPF画面からの100回操作、撮影を挟むContinuous Live View handoff 10回、物理USB切断・保存先障害は未検証であり、SingleCamera全体の判定は`Partial`です。詳細は[SingleCamera実機結果](docs/SINGLE_CAMERA_HARDWARE_RESULTS_2026-08-26.md)を参照してください。DualCameraは二台前提を維持し、実capture backendと同一Agent内CAM-A/B割当は実装済みですが、実機one-shot／10回／承認後100回が未完了のため`HardwarePending`のままです。

DualCameraのsoftware側では、Dual専用schema `a0.camera-agent.hardware-dual.v2`、durable pair store、同一Agent session内の明示CAM-A/B割当、実SDK撮影→SDK完全終了→WPD回収・検証・exact-object cleanupを順次行うproduction backendを実装済みです。通常の合成経路とは別に、承認済み外部profileを厳密読込する`CaptureRecoveryOnly`をWPFへ接続し、CAM-A→CAM-B各最大一回、自動retry 0、曖昧時same-ID照会だけ、B失敗時A原本保持、合成`Pending`・A0品質`Unapproved`をsoftware contractとして検証しています。2026-10-06に実WPFで初回1組が`Succeeded`になりましたが（[現在の開発状況](docs/CURRENT_STATUS.md)）、最大5組の受入（#227）が済むまでは二台撮影の合格を主張しません。

第三者向けの現在地、5分デモ、主張可能範囲は[Phase 0 二台カメラ・ショーケース](docs/PHASE0_SHOWCASE.md)に集約しています。一台の実Camera Agent撮影・回収・耐久は合格しましたが、実WPF UI受入は未完了です。二台順次撮影の安全なsoftware contractは提示可能である一方、実機二台撮影とA0品質の受入は未完了です。

PCへ`.partial`、JPEG・size検証、SHA-256、atomic rename、再読込検証を完了した`original.jpg`だけを製品上の正本とします。カメラカードは一過性の転送元で、永続保持を要件にしません。承認済みの専用empty/cleared card single-slot spoolでは、撮影前にJPEG以外も含むcamera payload objectが0件であることを確認し、その後にjust-recovered WPD objectだけを削除して再びpayload 0件を確認します。候補0件・複数件・遅延・無効画像、download/persist/delete失敗では削除せず、PC原本があれば保持して`FailedPartial`にします。existing cardのbulk delete/format、vendor operation、retryは禁止です。

## MVPの前提

- 対象: 静止した平面原稿。二台構成はA0級。一台構成は`7360×4912`原画像のbyte-identical保存だけを保証し、対象原稿サイズ・DPI・crop・lens補正・物理寸法は保証しない
- mode: `SingleCamera`または`DualCamera`をactive transaction外で明示選択し、開始時に固定する
- カメラ: `SingleCamera`は登録済みNikon D810を厳密に一台、`DualCamera`は登録済みD810二台と固定リグ
- 接続証拠: committed済み匿名記録にはD810一台のcheckpointがある。現在のlive接続台数・aliasはこのREADMEから断定せず、実行時のread-only inventoryで確認する
- 接続: Windows 11 x64 PCへUSB接続
- 制御: WPD baseline/recoveryと、カメラカードへ一回撮影するNikon SDK、および一台選択式SDK Live View
- 入力: FX JPEG Fine L
- 出力: `SingleCamera`はcanonical `original.jpg`のbyte-identicalな明示export（合成なし）、`DualCamera`は合成JPEG
- 時間目標: `DualCamera`はp95 10秒以内を暫定目標とする。`SingleCamera`は10回実測p95 `14.643秒`が承認済みで、Camera Agent撮影経路の100件耐久は合格済み
- 保存: PCへ確定・再読込検証済みの原画像を保持。カメラカードは一過性の転送元で、承認済みsingle-slot spoolではexact WPD objectだけを削除して空状態を確認する

## ドキュメント

- [社内PCへの導入・アンインストール・診断情報の回収](docs/INSTALL_GUIDE.md)
- [正規機械操作の入口（開発候補・読取り専用CLI）](docs/MACHINE_OPERATION.md)
- [Phase 0 二台カメラ・ショーケース](docs/PHASE0_SHOWCASE.md)
- [現在の開発状況](docs/CURRENT_STATUS.md)
- [SingleCamera実機結果（2026-08-26）](docs/SINGLE_CAMERA_HARDWARE_RESULTS_2026-08-26.md)
- [製品要件](docs/PRODUCT_REQUIREMENTS.md)
- [アーキテクチャ](docs/ARCHITECTURE.md)
- [Phase 0実機検証計画](docs/PHASE0_TEST_PLAN.md)
- [Phase 0 readiness](docs/PHASE0_READINESS.md)
- [D810 PC制御項目](docs/D810_PC_CONTROL_CAPABILITIES.md)
- [M2オフラインpre-gate](docs/M2_PRE_GATE.md)
- [アプリ機能検証計画](docs/FEATURE_VERIFICATION_PLAN.md)
- [M3 simulated統合基盤](docs/M3_SIMULATED_FOUNDATION.md)
- [アプリ構成レビューと実装計画](docs/APP_ARCHITECTURE_REVIEW_AND_IMPLEMENTATION_PLAN.md)
- [Hardware Camera Agent v1](docs/HARDWARE_CAMERA_AGENT_V1.md)
- [ロードマップ](docs/ROADMAP.md)
- [意思決定記録](docs/DECISIONS.md)
- [旧D750参照会話（履歴のみ）](docs/REFERENCE_CONVERSATION.md)

## Phase 0 CLI

```powershell
$a0Phase0Exe = 'C:\A0CameraStitcher\candidate\Release\A0CameraStitcher.Phase0.exe'
$a0ExpectedSha256 = '<信頼できる候補の検証記録にある64桁のSHA-256>'
pwsh -NoProfile -NonInteractive -File .\scripts\Test-Phase0Readiness.ps1 -Stage Single -Phase0ExecutablePath $a0Phase0Exe -ExpectedPhase0Sha256 $a0ExpectedSha256
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 '-DNIKON_D810_SDK_ROOT=.tools/nikon/d810-remote-sdk'
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
build\Debug\A0CameraStitcher.Phase0.exe sdk-status --alias CAM-A
build\Debug\A0CameraStitcher.Phase0.exe wpd-status --alias CAM-A
build\Debug\A0CameraStitcher.Phase0.exe spool-status --alias CAM-A
build\Debug\A0CameraStitcher.Phase0.exe wpd-correlation-status --alias CAM-A
build\Debug\A0CameraStitcher.Phase0.exe live-view --alias CAM-A --duration-seconds 300
build\Debug\A0CameraStitcher.Phase0.exe live-view-handoff --alias CAM-A --count 5 --frames 1
```

readinessは実機確認用です。上記のパスと期待hashは、使用を承認された候補の記録に置き換え、実機確認の条件が揃っている場合だけ実行してください。未指定・不一致ならPnP/SDK/WPDを呼ぶ前に`BLOCKED`で終了します。Debug/Releaseを自動選択しません。実行ファイルからその場で自己計算したhashだけでは最新版の証明になりません。詳細とfake-only回帰は[readinessの使用方法](docs/PHASE0_READINESS.md#実行ファイルを明示するreadiness)を参照してください。

Phase 0Bの旧identity-v2登録は履歴診断用checkpointとしてのみ保持します。列挙順、USB port、衝突するSDK Name/Interface digest、旧mapを二台のproduction binding根拠にしません。

`inventory`はread-onlyであり、未登録個体を`CAM-A/B`へ自動割当てしません。`bind-cross-transport-identity`と旧identity-v2 mapはlegacy diagnostic／checkpointであり、production `Ready`の登録手順ではありません。`HG-0003B`でdocumented providerが承認され、CAM-A/Bそれぞれのlocal proofと二台inventoryのeach alias exactly onceが一致するまではdefault `Blocked / identity_strategy_unresolved`です。

```powershell
build\Debug\A0CameraStitcher.Phase0.exe bind-cross-transport-identity --alias CAM-A --single-camera-connected-confirmed # legacy diagnostic only
# production ReadyにはHG-0003B承認provider、CAM-A/B local proof、each alias exactly onceが別途必要
build\Debug\A0CameraStitcher.Phase0.exe verify-dual-identity # legacy map diagnostic; identity_strategy_unresolved until HG-0003B provider approval
# identity合格後、二台の専用spoolが双方emptyかread-only確認
build\Debug\A0CameraStitcher.Phase0.exe verify-dual-spools
```

`HG-0003B`承認provider、CAM-A/B local proof、each alias exactly once、二台の専用empty spool、全安全確認が揃った後だけ、Phase 0 CLIで実機pairを実行できます。`--count`が受け付けるのは1〜5です（ADR-0030。範囲外は引数の検証で拒否）。この経路の二台identity検証は上記のとおり既定で`identity_strategy_unresolved`になるため、二台の製品経路の受入には使いません。二台の正規経路は下の「M3 application shell」にあるWPF `--hardware-dual --capture-recovery-only`です。

```powershell
build\Debug\A0CameraStitcher.Phase0.exe hybrid-capture-pair --count 1 --exclusive-camera-control-confirmed --dedicated-spool-scope-confirmed --dual-dedicated-spools-confirmed --exact-object-delete-confirmed
build\Debug\A0CameraStitcher.Phase0.exe hybrid-capture-pair --count 5 --exclusive-camera-control-confirmed --dedicated-spool-scope-confirmed --dual-dedicated-spools-confirmed --exact-object-delete-confirmed
```

`hybrid-capture-pair`は最初に共通のdual identity検証を必ず実行し、SDK/WPD各2台、CAM-A/B各1、unbound 0でなければ匿名の事前確認証跡を残し、card accessとcaptureを行わずexit 5で停止します。合格後は各pairを一つの180秒watchdogで管理し、CAM-Aのverified PC originalとexact cleanupが完了した後だけCAM-Bを開始します。A/Bいずれかの失敗で直ちに停止し、自動retryは0です。匿名summaryは全attempted pairの所要時間sample数とnearest-rank p50/p95/maxをmsで保存しますが、Phase 0の合否には使いません。二台は順次撮影であり、実シャッター同期は保証しません。

二台異常系は、両カードをemptyと確認したうえで`hybrid-fault-pair`を使います。`--alias CAM-A|CAM-B`は省略不可です。選択bodyのSDK card captureと完全close後、WPD recovery open前にoperator gateがreadyとなった時だけ指定bodyのUSB切断または電源断を行います。CAM-A異常ではCAM-Bを開始せず、CAM-B異常ではCAM-Aの検証済みPC原本を保持します。いずれも未確定bodyの原本化・削除・自動retryを行わず、新しいrun IDのtransactionを要求します。

```powershell
build\Debug\A0CameraStitcher.Phase0.exe hybrid-fault-pair --alias CAM-A --scenario usb-disconnect --operator-gate pair_a_usb --exclusive-camera-control-confirmed --dedicated-spool-scope-confirmed --dual-dedicated-spools-confirmed --exact-object-delete-confirmed
build\Debug\A0CameraStitcher.Phase0.exe hybrid-fault-pair --alias CAM-B --scenario power-off --operator-gate pair_b_power --exclusive-camera-control-confirmed --dedicated-spool-scope-confirmed --dual-dedicated-spools-confirmed --exact-object-delete-confirmed
```

CAM-A完了後・CAM-B開始前のプロセス終了試験は`hybrid-interrupt-pair`を使います。CAM-Aのverified PC originalとexact cleanupが完了すると中断専用gateがreadyになります。その時点でPhase 0プロセスを終了し、`continue` markerは作成しません。このgateはmarkerやtimeoutで正常復帰せず、CAM-Bへ進めません。再起動後、開始時に表示されたrun IDで`report --run-id`を実行し、`after-CAM-A-before-CAM-B`、CAM-A原本保持、retry禁止、新規transaction必須を確認します。

```powershell
build\Debug\A0CameraStitcher.Phase0.exe hybrid-interrupt-pair --operator-gate pair_boundary_exit --exclusive-camera-control-confirmed --dedicated-spool-scope-confirmed --dual-dedicated-spools-confirmed --exact-object-delete-confirmed
build\Debug\A0CameraStitcher.Phase0.exe report --run-id <表示されたrun-id>
```

`report --run-id`はpairのdurable event logから途中停止段階を匿名診断します。進行中の撮影を停止済みと誤判定しないよう、camera sessionを開かないreport処理自体もoperator-session camera-control leaseで直列化します。途中停止・terminal failure・不整合証跡を成功や自動retryへ変換せず、新規transactionを要求します。

`spool-status --alias CAM-A`はread-only WPD sessionを一回だけ開き、folder/functional nodeを除く全payload件数だけを匿名保存して閉じます。Object ID・名前・実識別子は保存せず、capture、vendor operation、settings、deleteは0件です。`wpd-correlation-status --alias CAM-A`はread-onlyでWPD full close/reopenとdevice/object datetimeを診断しますが、clock cutoffは帰属根拠に使いません。

`hybrid-fault-single`は空spoolでone-shotが合格した後だけ使用します。SDK one captureとSDK close後、WPD recovery open前にoperator gateを出し、`usb-disconnect`または`power-off`を一回だけ試験します。異常後は`FailedPartial`、delete/retry 0、新規transactionでのみ復旧する契約です。

2026-08-09のoperator判断により、物理的な電源再投入・再起動と実`power-off`復旧subtestはPhase 0の必須合否から除外しました。`power-off` CLIとfake contractは安全回帰用に残します。USB切断、software process再起動、二台identity、接続順・port確認、empty spool、1/10/100 pairはスキップしません（回数は2026-09-21のADR-0030で最大5へ変更）。

旧`capture-single`、`capture-pair`、`stability`はfake contract専用です。`--transport sdk`または`wpd`はcamera sessionを開く前に拒否し、実機経路は確認付き`hybrid-capture-single`と`hybrid-capture-pair`だけに限定します。実SDK/WPDへ触れるコマンドはoperator-session-wide named OS leaseを保持するため、同じWindowsログオンsession内の別processとの同時実行もfail closedになります。別ユーザーsessionやserviceからの起動はMVP運用外とし、installer／運用policyで禁止します。

旧`CAM-A` continuity証拠のうちWPD側は履歴として保持しますが、SDK側の結論はephemeral MAID source object IDを使っていたため無効化しました。Standalone Live Viewは5分04秒・2,424 frame、停止、SDK close、preview非保存に成功しています。2026-08-26にidentity-v3と専用empty spoolを使うCamera Agent撮影one-shot 1/1、10/10、100/100を完了しましたが、Continuous Live Viewを撮影前後に切り替えるhandoff 10回とDualCameraの証拠には読み替えません。

一台の設定read-only診断 [run-1786040075194-1](docs/evidence/phase0/run-1786040075194-1/report.md)では、SDKが返した値としてJPEG Fine、L 7360×4912、S、1/6秒、F8、ISO 64、WB Preset 1、focus opaque値1を取得しました。FileTypeはnot-advertisedです。撮影設定write、capture、Live View開始、WPD、deleteは行わずSDK sessionを閉じました。MAID control-plane callback登録は既存`CapSet`を使い得るため、証拠上で撮影設定writeと区別しています。native command-trace testとfocus値の意味確定が残るため、この検証はPartialです。

2026-08-07の一台再検証でも、[設定read-only](docs/evidence/phase0/run-1786077278290-1/report.md)、[10 frame Live View](docs/evidence/phase0/run-1786077291889-1/report.md)、[終了後OFF確認](docs/evidence/phase0/run-1786077302493-1/report.md)に合格しました。実撮影、WPD、card確認、deleteは実行していません。

Nikon SDKは本人同意済みで、`.tools/nikon/d810-remote-sdk`へローカル隔離配置し、CMake変数`NIKON_D810_SDK_ROOT`で参照します。SDK配布物、実カメラ識別子、実写画像はcommitしません。

## M2 pre-gate CLI

`A0CameraStitcher.OpticalPlanner.exe`は、明示入力されたDPI、frame回転、二枚の配置、重複pixel、cropからA0幾何候補を計算します。`a0_m2_setup`は、明示入力された目標値・自動補正上限から`ready`、`ready-auto-correction`、`physical-adjustment-required`を判定します。どちらも未承認の数値を既定値にせず、最終リグやA0品質の承認には使いません。詳細は[M2オフラインpre-gate](docs/M2_PRE_GATE.md)と[アプリ機能検証計画](docs/FEATURE_VERIFICATION_PLAN.md)を参照してください。

## M3 application shell

```powershell
pwsh -NoProfile -File .\scripts\Test-M3Simulated.ps1
dotnet run --project .\src\m3\OperatorShell\A0CameraStitcher.M3.OperatorShell.csproj -c Debug
dotnet run --project .\src\m3\OperatorShell\A0CameraStitcher.M3.OperatorShell.csproj -c Debug -- --simulated
```

引数なしでは起動モード選択画面を開きます。`--simulated`のWPF shellとNamed Pipe agentは実機非接続のfakeであり、画面、IPC、保存物に`Simulated`を常設して実D810、Nikon SDK、WPDへ接続しません。詳細は[M3 simulated統合基盤](docs/M3_SIMULATED_FOUNDATION.md)を参照してください。

実機一台画面はC++ Camera Agentを別processの`--serve-once`として起動し、WPF process内へNikon SDK/WPDを読み込みません。起動しただけではcameraへ接続せず、画面上の明示同意とread-only状態確認を要求します。別の実機画面とのoperator-session排他、client transaction IDのcamera access前永続化、同一IDの結果照会、no retry、SingleCameraでのstitch `NotApplicable`、FailedPartialを含む再読込済みoriginalのbyte-identical明示exportを実装しています。

```powershell
cmake -S . -B build-sdk -G "Visual Studio 17 2022" -A x64 '-DNIKON_D810_SDK_ROOT=.tools/nikon/d810-remote-sdk'
cmake --build build-sdk --config Release --target A0CameraStitcher.CameraAgent
$sdkRoot = (Resolve-Path .tools/nikon/d810-remote-sdk).Path
$sdkModules = @(Get-ChildItem -LiteralPath $sdkRoot -Recurse -File -Filter Type0014.md3 |
    Where-Object { $_.FullName.Replace('\', '/') -match '/Module/Win/Binary Files/x64/Type0014\.md3$' })
if ($sdkModules.Count -ne 1) { throw 'Nikon D810 x64 runtime module must be unique.' }
$env:NIKON_D810_SDK_MODULE_PATH = $sdkModules[0].FullName
dotnet run --project .\src\m3\OperatorShell\A0CameraStitcher.M3.OperatorShell.csproj -c Release -- --hardware-single --camera-agent .\build-sdk\Release\A0CameraStitcher.CameraAgent.exe
```

SDK対応AgentはローカルSDKの絶対パスをバイナリへ埋め込みません。実行時は、Agentを起動する同じprocess環境の`NIKON_D810_SDK_MODULE_PATH`で、信頼できる固定ローカルドライブ上の正規x64 moduleを明示します。remote path、reparse point、未設定、不足、誤った配置はfail-closedです。SDKは取得元を確認したローカル隔離配置だけを指定してください。

実機SingleのContinuous Live View handoffを最大5回の受入証跡付きで実施する場合だけ、上記へ
`--single-handoff-acceptance-count 5 --source-sha <実際にbuildした40文字lower-hex SHA>`を追加します。
通常起動ではcollectorを有効にしません。5回は5 frameではなく、撮影・回収・exact cleanup・
Live View再開と最終stopを伴う5 transactionです。初回を含む最大5回で、失敗・未確定では追加撮影せず停止します。collectorが`Complete`を出すには5/5の
匿名時系列証跡が必要で、欠落・破損・途中終了はPassになりません。

Camera Agentは`%LOCALAPPDATA%\A0CameraStitcher\camera-agent\approved-single-capture-profile.json`が存在し、CAM-A、期限、read-only observed settingsが一致する場合だけ`Ready`にします。WPFの「観測値を30日プロファイルとして承認」は現在の観測値をlocal profileへ保存しますが、camera settingは変更しません。identity-v3は`%LOCALAPPDATA%\A0CameraStitcher\phase0\single-identity-v3.json`です。これらはsoftware boundaryであり、製品撮影合格の主張ではありません。wire、journal、profile schemaの詳細は[Hardware Camera Agent v1](docs/HARDWARE_CAMERA_AGENT_V1.md)を参照してください。

### 実機二台（CaptureRecoveryOnly）

二台の正規経路は、WPFをコマンドラインから起動する方法だけです。起動モード選択画面からは開けません。Agentは既定でWPFの実行ファイルと同じフォルダの`A0CameraStitcher.DualCameraAgent.exe`を使います（`--camera-agent`で同じフォルダ内の別名を指定できます）。一台と同じく`NIKON_D810_SDK_MODULE_PATH`の設定が必要です。

```powershell
.\A0CameraStitcher.M3.OperatorShell.exe --hardware-dual --wpd-camera-map <camera-map-wpd.json> --capture-recovery-only --approved-capture-profile <承認profile.json> --dual-identity-proof <proofファイル>
```

- `--capture-recovery-run-count`を付けなければ1組です。付ける場合に受け付ける値は`5`だけで、同じCAM-A/B割当のまま最大5組を順に実行します。5組モードは一度開始すると同じ起動中に再開できません。
- `--wpd-camera-map`は、D810を1台ずつ接続してPhase 0 CLIの`bind-identity --alias CAM-A|CAM-B --transport wpd --single-camera-connected-confirmed`で作るmapです。`CAM-A`と`CAM-B`の2項目だけを持ち、値は互いに異なる必要があります。
- `--approved-capture-profile`は`a0.dual-capture-profile.operator-approved.v1`の承認profileで、画面からは作れません。正準サンプルは`tests/m3/OperatorShellTests/Program.cs`にあります。
- `--dual-identity-proof`はこの経路ではパスだけを受け取り、中身を検証しません。何を置くべきかは※要確認です。
- 撮影の前に、`A0CameraStitcher.DualCameraAgent.exe`の`--read-only-sdk-probe` → プロセス終了の確認 → `--read-only-wpd-probe --wpd-camera-map <map>` → `--read-only-coexistence-probe --wpd-camera-map <map>`を順に実行し、すべて`terminalState: Pass`であることを確かめます（[Phase 0試験計画](docs/PHASE0_TEST_PLAN.md)のP0-B1）。WPFはprobeの合否を確認しないため、手順として守ります。
- 機体照合（CAM-A/Bの割当）には確定からの期限はありません。ただしAgentは起動から10分で自然終了し、撮影を受け付けるのは起動から6分55秒までです（残り185秒が要るため）。照合を確定したら続けて撮影し、閉じるときはAgentの終了を待ちます。5分の期限は照合ではなく、撮影の主ボタンを押した時点で作る撮影開始スナップショットのものです。詳しくは[二台の撮影にかかわる時間の定義](docs/HARDWARE_CAMERA_AGENT_DUAL_BINDING_V1.md#二台の撮影にかかわる時間の定義)を参照してください。
- 結果は合成`Pending`、A0品質`Unapproved`です。合成と合成JPEGのexportは行いません。2026-10-06の実機結果は[現在の開発状況](docs/CURRENT_STATUS.md)を参照してください。
- 撮影した原画像（CAM-A・CAM-B）を操作者が選んだこのPC内のフォルダへ保存する機能は#226で実装済みです。保存するのは撮影した原画像そのもので、合成JPEGのexportとは別です。実機での受入は#227で行います。

## 試験を流す時の注意

試験をいつ・どこまで流すかは `AGENTS.md` の Verification の決まりに従います。ここは、流す時に関係のない赤を出さないための手順です（#304）。下のコマンドは、この節を書いた時には流していません（※未検証）。

- **カメラ用プログラムの source の試験の前に、前処理を組み立て直す。** `wpd_camera_agent_source_contracts` は、ソースそのものではなく、前処理の target `A0CameraStitcher.WpdCameraAgent.Preprocess` が書いた出力（ビルドフォルダの `wpd_camera_agent_source_check` の下の `.i`）を読みます。ヘッダを直した後に組み立てずに流すと、古い出力を読んで、直しと関係のない赤が出ます。target と試験があるのは、`A0_BUILD_WPD_CAMERA_AGENT=ON` で `BUILD_TESTING` が有効な MSVC のビルドフォルダだけです。

  ```powershell
  cmake --build <カメラ用プログラムのビルドフォルダ> --config Release --target A0CameraStitcher.WpdCameraAgent.Preprocess
  ctest --test-dir <カメラ用プログラムのビルドフォルダ> -C Release -R "^wpd_camera_agent_source_contracts$" --output-on-failure
  ```

- **長い試験は 1 本ずつ流し、組み立てと重ねない。** `wpd_camera_agent_source_contracts` の時間切れは 900 秒で、CMake の設定ではほかの試験と並べて流せます（`RUN_SERIAL` は付いていません）。`ctest -j` でほかの試験と並べたり、同じ時に組み立てを走らせたりすると、時間切れで赤になる事があります。位置合わせの一致の試験（`agent_stage4_live_agreement_contracts` など）も同じ扱いにし、`ctest -R "^名前$"` で 1 本ずつ流します。
- **同じ project の `dotnet build` を 2 つ重ねない。** 重ねると片方が失敗し、前に組み立てた古い試験の実行ファイルが残ったままになります（#304 の読みで挙がった事。この節を書く時には再現させていません）。組み立ては 1 つずつ行い、組み立てが失敗した後は、試験の実行ファイルの更新時刻が今の組み立ての物である事を確かめてから流します。

## 公式根拠

- [Nikon SDK downloads](https://sdk.nikonimaging.com/apply/)
- [Nikon SDK information/FAQ](https://sdk.nikonimaging.com/information/en/)
- [Nikon D810 specifications](https://nij.nikon.com/products/lineup/slr/d810/spec.html)

## 取扱い

このリポジトリとIssueは公開されています。Nikon SDK、ライセンス対象資料、カメラ固有識別子、実写サンプル、顧客原稿、生成物、認証情報はコミットしません。
