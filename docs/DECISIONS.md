# 意思決定記録

## ADR-0001: USBのみの撮影トランザクション

- 状態: Accepted
- 決定: ハードウェア同期を追加せず、`DualCamera`では静止平面原稿を二台で順次撮影する。`SingleCamera`追加はADR-0023で扱う。
- 影響: 実シャッター時刻差は保証せず、transaction整合性と合成結果で判定する。

## ADR-0002: Nikon Camera Remote SDKの排他的順次制御

- 状態: Accepted for Phase 0
- 決定: D810用Camera Remote SDKを第一候補とし、同時に一台だけセッションを開く。
- 理由: 正式機材がD810で、対象が静止原稿のため、複数台同時制御を前提にしない順次方式を採用できる。
- 影響: modeにかかわらず同時に一台だけを制御する。`SingleCamera`は選択alias一台で完了し、`DualCamera`は`CAM-A`の撮影・回収・close後に`CAM-B`へ進む。SDK不成立時のWPD調査は別承認を必要とする。

## ADR-0003: JPEG Fine Lから開始

- 状態: Accepted
- 決定: Phase 0とMVPの初期入力をFX JPEG Fine Lとする。
- 影響: NEF、16-bit、TIFFはMVP後とする。

## ADR-0004: 固定平面A0原稿を第一対象にする

- 状態: Accepted
- 決定: 動体・遠景より先に、固定した平面A0級原稿を対象とする。
- 影響: MVPの投影はPlanar Homography。円筒・球面投影は対象外。

## ADR-0005: D750からD810へ正式変更

- 状態: Accepted; camera cardinality amended by ADR-0023
- 決定: 正式製品のcamera modelをNikon D810へ変更する。当初の二台固定cardinalityはADR-0023により明示的一台／二台modeへ拡張する。
- 根拠: 2026-08-03のproduct owner判断。
- 影響: 旧D750前提は参考履歴のみ。D810最大7360×4912をM2光学計算へ使用する。

## ADR-0006: 単一進行transactionと自動再試行禁止

- 状態: Accepted
- 決定: 未完了transactionは一件だけとし、各カメラの唯一の新規JPEGだけを採用する。曖昧・timeout・部分失敗は`FailedPartial`で確定する。
- 影響: 同一transactionを再開せず、操作者は新規transactionを開始する。取得済み画像は削除しない。

## ADR-0007: SDK内部評価と製品再配布を分離

- 状態: Accepted for workflow
- 決定: SDK使用許諾の本人同意後に内部評価を行い、installerや製品への同梱はリリース前に別途承認する。
- 影響: SDK配布物と資料はリポジトリへ含めない。

## ADR-0008: SDK USB transportを配置元から明示ロード

- 状態: Accepted for Phase 0
- 決定: `Type0014.md3`より先に、同じlicensed SDK x64 directoryの`NkdPTP.dll`を絶対pathでloadする。SDK binaryはbuild directoryへcopyしない。
- 根拠: 公式sampleはSDK binary directoryをcurrent directoryにするとD810を列挙したが、Phase 0 CLIはrepository rootから起動すると0台だった。同一moduleを使いcurrent directoryだけを変更するとCLIも1台を列挙し、明示load後はrepository rootから成功した。
- 影響: カメラ列挙はprocess current directoryに依存しない。CMakeは`NkdPTP.dll`、`NkRoyalmile.dll`、`dnssd.dll`を含む完全なignored SDK directoryだけをadapter有効条件とする。

## ADR-0009: SDK Source ID由来のcamera mappingを一台構成で採用する

- 状態: Superseded; ephemeral Source IDを使う結論は無効
- 決定: SDKのraw Source ID自体は表示・commitせず、hash化したlocal identityを`CAM-A/B` mapping候補にする。CLIは撮影時に列挙順ではなくこのmappingを必ず解決する。
- 実機証拠: [run-1785917466375-1](evidence/phase0/run-1785917466375-1/identity-continuity-summary.json)で、記録済み電源再投入arrivalより前から存在するSDK/WPD local identity mapが再列挙後も変更されず、両transportが一台のD810を`CAM-A`へ復元した。実識別子とmap hashはcommit対象に含めない。
- 制約: Nikon MAID資料はSource child IDの再接続・USB port変更後の永続性を保証していない。一台構成の電源再投入は合格したが、二台の接続順変更とUSB port変更は未証明である。
- 影響: `WI-0011`は一台構成で完了とし、`WI-0014`で接続順変更3回と両cameraのport交換を実測する。維持できなければ二台撮影へ進まずidentity方式を再設計する。

2026-08-08のbody swap証拠により、MAID source object IDは物理D810のstable identityではないと判明した。現行契約はdocumented Source `Name`/`Interface`とWPD device serialから作るlocal-only identity-v2であり、CAM-Bはcheckpoint、CAM-Aと二台復元性は未検証である。過去のPassをidentity-v2合格へ読み替えない。

## ADR-0010: Phase 0 transportをWPD/PTPへ変更

- 状態: Superseded by ADR-0017、ADR-0019、ADR-0020
- 決定: 2026-08-04、product ownerが`REVISE-WPD`を明示承認した。以後のPhase 0撮影・JPEG回収はWindows Portable Device APIを使用する。
- 根拠: Nikon SDK adapterと公式sampleの双方で、D810のCaptureとカメラ側保存は成立したが、`SaveMedia=SDRAM`および`Card + SDRAM`でPC転送用Itemが生成されなかった。WPDは同じD810を列挙し、静止画撮影コマンド、JPEG Object差分検出、PC取得に成功した。
- 証拠: `run-1785826415773-1`は1 transactionを`Complete`で終了し、7360×4912、18,107,696 bytes、SHA-256 `09292cecaa9d4f1e9f92dc1367d681070c95510653a0645d93585411ef0ea3e5`のJPEGを保存した。
- 影響: カメラ側画像は削除しない。WPD用alias台帳をSDK用と分離する。二台・100回・異常系が完了するまで最終transport GOとはしない。

## ADR-0011: 一台選択式SDK Live Viewとhybrid transactionの排他handoff

- 状態: Provisional for Phase 0A
- 決定: MVPに一台選択式のSDK Live Viewを追加する。二台同時表示とプレビューframeの原画像・合成入力への使用は対象外とする。Live ViewのstopとSDK session close後だけhybrid transactionを開始し、WPD baseline/full close、SDK one card capture/full close、WPD recovery成功後に選択中一台のLive Viewを再開する。Phase 0Aのhandoffは物理D810が一台だけ接続された場合に限定する。
- 根拠: 固定リグで原稿位置、重複、ピント、照明を確認する必要がある一方、SDKとWPDの同時カメラ占有は避ける必要がある。
- 実機証拠: `run-1785834861034-1`で10 frame取得を確認した。手動handoffはWPD撮影`run-1785834883573-1`と撮影後Live View`run-1785834891891-1`で成立し、`run-1785834999815-1`では自動handoff 1/1に成功した。`run-1785835030476-1`は最初の5回成功後にWPD `image_event_timeout`とLive View再開hangが発生したため、10回連続の合格証拠ではない。
- 影響: Phase 0AへP0-A4を追加する。既存のWPD handoff証拠はhistorical/Partialであり、hybrid handoffの合格証拠ではない。失敗frameや失敗transactionを自動再利用しない。Phase 0Bでは一台ずつ接続してSDK/WPD identityを同じaliasへ登録するcross-transport bindingを先に実装し、完了までは二台接続時のhandoffを拒否する。

## ADR-0012: WPD撮影targetを一意なfunctional objectへ固定

- 状態: Accepted for Phase 0A implementation
- 決定: WPD session開始時に`WPD_FUNCTIONAL_CATEGORY_STILL_IMAGE_CAPTURE`のfunctional object IDを取得し、一件だけの場合に`WPD_PROPERTY_COMMON_COMMAND_TARGET`へ設定する。0件、複数件、不正型は推測せず`open_failed`とする。
- 根拠: 2026-08-05の`run-1785893437110-1`はSDK close後のWPD撮影で`capture_command_failed`となった。実装をMicrosoft WPDのcommand契約と照合したところ、必須targetが未指定だった。
- 影響: `SendCommand`自体のHRESULT、戻り値のcommon HRESULT、任意driver error codeを、実識別子を含めない16進診断として保持する。修正の実機成立性は新規WPD単体transactionで確認し、成功前にhandoff連続試験へ進まない。

## ADR-0013: WPD command結果不確定時は候補を隔離して失敗確定

- 状態: Accepted for Phase 0A safety
- 決定: `SendCommand`が`S_OK`でもcommon HRESULTが失敗、欠落、読取不能の場合は、撮影commandを再送せずpost-baseline観測を一度だけ行う。得られた全候補は`artifacts/phase0/quarantine`へbytes・SHA-256付きで保持するが、`original.jpg`へ昇格せずtransactionを`FailedPartial`で確定する。
- 根拠: `S_OK`はdriverがcommand結果を返したことだけを示し、common HRESULTの`E_FAIL`を撮影成功へ読み替えられない。一方、シャッターが物理動作した場合の新規objectを観測前に捨てるとPC側診断証拠を失う。
- 影響: 候補が一件でも`Complete`、`Paired`、CAM-B、Live View resumeへ進まない。0件、複数件、観測・download失敗も分類して保持し、同一transactionの再試行・候補再利用を行わない。

## ADR-0014: 撮影前のSDK状態probeは読み取り専用とする

- 状態: Accepted for Phase 0A diagnostics
- 決定: `sdk-status --alias CAM-A`はSDK source sessionでcapabilityを`Get`するだけとし、Live View開始・停止、撮影、SaveMedia、露出・WB等のカメラ設定を変更しない。終了時にSDK sessionを閉じ、匿名summaryだけを保存する。
- 根拠: WPD撮影再試験前にLive ViewがOFFで禁止要因がないことをPC側から確認し、物理状態の推測を減らす必要がある。
- 実機証拠: Enum capability読取を追加した`run-1785903488159-1`でLive View `off`、セレクター`photo`、prohibit mask `0`、レリーズ`S`、session closeを確認した。firmwareは別の読み取り専用WPD標準propertyで`V1.14`を取得した。
- 影響: セレクターの人手確認待ちは解消した。status probe自体をP0-A2撮影成功やP0-A4 Live View成功の証拠には数えない。

## ADR-0015: WPD target互換性を撮影前に検証しMTP responseを判定証拠にする

- 状態: Accepted for Phase 0A diagnostics
- 決定: `GetCommandOptions(WPD_COMMAND_STILL_IMAGE_CAPTURE_INITIATE)`を読み取り、still-image functional objectが一件で、`WPD_OPTION_VALID_OBJECT_IDS`がある場合はその交差も一件のときだけtargetを採用する。query失敗、0件、複数件、不正値は`SendCommand`前に停止する。common HRESULTだけで原因が特定できない場合はETWを一transactionに限定して採取し、raw traceはgitignored、匿名summaryだけをcommit可能とする。
- 実機証拠: 電源再投入後の`run-1785908501354-1`は`S / photo / Live View off / prohibit 0 / session closed`を確認した。ETW付き[run-1785908732670-1](evidence/phase0/run-1785908732670-1/report.md)では、MTP `InitiateCapture`（`0x100E`、parameter `0,0`）へ4453.125ms後`0x2002 GeneralError`を受信した。`SendCommand S_OK`、common `E_FAIL`、standard ObjectAdded 0件、新規JPEG 0件、`FailedPartial`、自動再試行なしである。
- 影響: target指定、SDK session競合、Live View状態、静止画セレクターと一過性の電源状態は標準WPD失敗の説明から除外できる。この時点の「HG-0007再判断待ち」と混成経路の禁止はADR-0017で置換済みである。標準WPD capture command自体は現行hybrid経路で送らない。

## ADR-0016: Vendor opcode広告はquery-onlyで確認し実行を別判断にする

- 状態: Accepted for Phase 0A diagnostics
- 決定: Microsoft公式`WPD_COMMAND_MTP_EXT_GET_SUPPORTED_VENDOR_OPCODES`だけを独立status probeで送る。個別一覧、vendor extension文字列、実識別子は保存せず、件数と`0x9207`広告有無だけを匿名化する。撮影commandとvendor operationは送らない。既定read-only accessが拒否された場合も自動fallbackせず、明示的read/write query-only runを別証拠にする。
- 実機証拠: 電源再投入後のquery-only [run-1785908518274-1](evidence/phase0/run-1785908518274-1/report.md)は34件と`0x9207`広告有無を匿名記録した。capture command・vendor operationは未送信である。
- 影響: `0x9207`が広告されることだけを確認でき、意味、parameter、event、撮影・回収成立性、利用許可は未確認である。標準`0x100E`の広告有無もvendor APIからは推定しない。ADR-0017でhybrid経路は承認されたが、vendor-op評価・実装・実行は引き続き対象外である。
- 追記（2026-10-14、ADR-0036・Issue #307）: ADR-0036で改定（Proposed）。ライブビューの3命令（開始・画像の取得・終了）だけをWPD経由で送る例外を提案している。撮影とカードに触る命令（`0x9207`を含む）の禁止は変えない。承認までは本ADRの文面が効く。

## ADR-0017: 標準WPD不成立後のone-shot hybrid評価

- 状態: Superseded by ADR-0019
- 決定: product ownerは、`WPD baseline + full close → Nikon SDK exactly-one capture to camera card + full close → WPD reopen, no capture command, recover exactly one new JPEG`をPhase 0の承認経路とした。
- 根拠: 電源再投入後も[run-1785908732670-1](evidence/phase0/run-1785908732670-1/report.md)で標準`0x100E`は`0x2002`、ObjectAdded/JPEG 0件、`FailedPartial`だった。query-only [run-1785908518274-1](evidence/phase0/run-1785908518274-1/report.md)の`0x9207`広告は、operationの意味・実行許可・成功の証拠ではない。
- 影響: vendor operationを実装・送信せず、SDK/WPD sessionを重複させない。hardware evidenceによりdatetime相関契約はADR-0019でRejectedとなり、captureは承認済みADR-0020のsingle-slot spool経路だけで評価する。
- 追記（2026-10-14、ADR-0036・Issue #307）: ADR-0036で改定（Proposed）。vendor operationを送らない点について、ライブビューの3命令だけを例外とする案がある。hybridの経路の判断は変えない。承認までは本ADRの文面が効く。

## ADR-0018: PC原本を唯一の正本とし、camera cardは一過性の転送元にする

- 状態: Accepted
- 決定: WPD recoveryで取得したJPEGはPCの`.partial`、JPEG検証、SHA-256、atomic renameを経て`original.jpg`へ確定する。このPC原本だけを製品上保持する。camera cardの永続保持は要件にしない。
- 根拠: card captureとPC回収の責務を分離し、card上の状態に製品データ保持を依存させないため。削除は回収失敗時の診断可能性も下げる。
- 影響: `HG-0008`承認後のsingle-slot spoolだけは、PC確定後にjust-recovered objectを削除できる。existing cardのbulk delete/formatは禁止する。PC確定前の候補、0件・複数件・遅延・曖昧画像は正本にせず、診断として保持して新規transactionで扱う。

## ADR-0019: WPD device clock cutoffによるhybrid画像帰属を撤回する

- 状態: Rejected by hardware evidence
- 根拠: [run-1785914842210-1](evidence/phase0/run-1785914842210-1/report.md)はWPD baselineが10.385秒で`baseline_timeout`となり、SDK open/capture前に0/1件の`FailedPartial`で終了した。read-only [run-1785917005306-1](evidence/phase0/run-1785917005306-1/report.md)はWPD full close/reopen 3 sample（1500ms）をsession close 3/3で完了し、datetime 3/3 availableだったが、advance 0/equal 2、JPEG date 240/240、latest object date > device time 3/3だった。
- 影響: device datetimeとobject dateのcutoffを製品帰属契約に使わない。承認済みADR-0020のsingle-slot spool経路を除き、captureをfail-closedにする。

## ADR-0020: dedicated empty/cleared cardをsingle-slot transient spoolとして使用する

- 状態: Accepted — `HG-0008` approved 2026-08-06
- 決定: 専用empty/cleared cardだけをsingle-slot spoolとして使う。SDK exactly-one capture後にWPDで唯一のexact objectを回収し、PC `.partial`、JPEG・size検証、SHA-256、atomic `original.jpg`確定、再読込検証を完了してからそのobjectだけを削除し、spoolが空であることを確認する。
- 失敗時: baseline、capture、recovery、候補0件・複数件・遅延・曖昧画像、JPEG/size検証、download、persist、delete、empty-after確認のいずれかに失敗した場合は削除しない。PC原本が確定済みなら保持し、transactionを`FailedPartial`で終了する。同一transactionをretryまたは再開しない。
- 制約: existing cardのbulk delete/format、vendor operation（`0x9207`を含む）は禁止する。実機one-shot、10/10、fault、handoffの合格証拠はまだない。
- 追記（2026-10-14、ADR-0036・Issue #307）: ADR-0036で改定（Proposed）。禁止するvendor operationのうち、ライブビューの3命令だけを例外とする案がある。`0x9207`とspoolの規則は変えない。承認までは本ADRの文面が効く。

## ADR-0021: 設置は自動補正可能範囲までとし固定profile＋上限付き補正を使う

- 状態: Accepted for design and software pre-gate; optical thresholds pending
- 決定: 操作者へpixel単位の完全な手動位置合わせを要求しない。承認済みrig profileの固定レンズ補正・planar warpを基準とし、撮影ごとの位置・回転・倍率・露出・色の差が承認済み上限内の場合だけ一時的に自動補正する。判定は`ready`、`ready-auto-correction`、`physical-adjustment-required`の三状態とする。
- 安全境界: 撮影ごとに自由なhomographyを再推定せず、補正結果でrig profileを自動学習・更新しない。判定器はprofileのstatus、対応schema版、provenance、校正日時、有効期限を構造化入力から検証する。全画角不足、重複不足、設定不整合、上限超過、draft・不整合・期限切れprofileは成功扱いにせず、物理調整または再キャリブレーションを案内する。
- 検証順: 実機不要の純粋判定・schema・synthetic contractを先行し、一台ではレンズ校正案内・設定読取・provenance記録を検証する。左右固定transform、seam、実写A0品質は二台と承認済みchartが揃うまで合格にしない。
- 未解決: 数値閾値、校正target、profile有効期限・再校正triggerは`HG-0001`と`HG-0002`で決定する。
- 追記（2026-11-04、ADR-0037・Issue #396・#397）: ADR-0037で改定（Accepted、2026-11-04）。撮影ごとの位置（平行移動）・回転の補正をやめ、設置ごとに固定した写像と縦一直線の継ぎ目で合成する。撮影ごとの推定はずれの診断とゲート（#385）の入力に使う。撮影ごとに変えるのは、継ぎ目に沿った明るさの比と、上限以内の倍率（ピントの合わせ直しや高さの違いによる左右の倍率の差。上限は所有者の決定で1%から始める。上限を超えたら補正せず不合格）だけ。縦一直線の継ぎ目の列は人がCの画面で決めて固定の条件に保存する（#403）。判定は`ready`と`physical-adjustment-required`の二状態にし、`ready-auto-correction`を廃止する。本文の書き換えは後の変更で行い、それまでは本追記とADR-0037が優先する。

## ADR-0022: Phase 0実機入口を一経路へ閉じoperator session内でprocess横断排他する

- 状態: Accepted for Phase 0 safety
- 決定: 旧`capture-single`、`capture-pair`、`stability`はfake contract専用とし、実SDK/WPD transportをcamera open前に拒否する。承認済み実機撮影入口は確認flag付き`hybrid-capture-single`と、その後段の`hybrid-fault-single`／Live View handoffに限定する。
- 排他: 実SDK/WPDへ触れる全Phase 0 CLI commandは`Local\` Windows named mutexをprocess終了まで保持する。transport内のsession guardとtransaction内の`ActiveGuard`は維持し、同じinteractive Windows logon sessionの同一process内・process間で二層排他する。別user session／serviceからの実機操作はMVP運用外とし、M4のinstaller・運用policyで禁止する。
- timeout: pairとhybridは共通の180秒transaction watchdogを持ち、各open、capture、download、delete、closeへ残時間以下を渡す。PC保存では`.partial`書込み後とcanonical rename直前にも期限を確認し、期限切れ後は次のtransport、canonical rename、delete、成功状態へ進まない。期限前に確定済みのPC原本または未確定`.partial`は保持し、安全なcloseは期限後も試行できる。両台撮影の確認用合成（JPEGと報告）は原本とは別に扱う: 原画像を保存した後は、期限を過ぎても合成は作り（時間の無い段は省く）、JPEGと報告を保存して、画面に期限を過ぎたことを出す（ADR-0046の改定案2。開発用プレビューの両台撮影で固定の合成条件v3の合成を作る時は実装済み。ほかの合成は、JPEGを保存して検証するまでに期限を過ぎれば合成は作らず原本を残す今の動きのまま）。保存して検証した後に期限を過ぎても出来上がったJPEGと報告は消さず、画面に期限を過ぎたことを出す。検査（ゲート）が間に合わなければ未実施（not-run）として報告を書く（所有者の決定、#417）。
- 根拠: 旧direct WPD入口が通常CLIに残り、既定transportがWPDだったこと、および従来のSDK/session guardがprocess内限定だったことを独立レビューで確認した。
- 検証: fake-only validator、実CLI negative test、別processによるnamed mutex contention/release、pair/hybrid zero-budget、SDK capture途中超過、canonical rename直前超過のwatchdog contractをSDK有無のsuiteへ追加する。これは実機one-shotや二重process実機試験の合格証拠ではない。

## ADR-0023: 明示的なSingleCameraとDualCamera製品mode

- 状態: Accepted
- 決定日: 2026-08-10
- 決定: 製品は`SingleCamera`と`DualCamera`を明示選択可能にする。`SingleCamera`は登録済み`CAM-A`または`CAM-B`一台を一transactionで撮影・検証・保存し、`DualCamera`は従来どおり`CAM-A → CAM-B`の順次撮影と合成を行う。
- mode境界: mode、required aliases、profile IDはtransaction開始時に固定する。接続台数からmodeを推定せず、`DualCamera`の一台不足を`SingleCamera`へ自動降格しない。active transaction中のmode変更は禁止する。
- 初期一台構成: `SingleCamera`はSDKとWPDの双方で同じ登録済みD810が厳密に一台だけ列挙される場合に限定する。二台接続中に片方だけを選択する運用は、別の安全判断と実機証拠が得られるまで許可しない。
- 出力: `SingleCamera`はcanonical `original.jpg`を画像処理せず単一撮影出力として明示exportし、`StitchOutcome=NotApplicable`とする。合成済みまたはA0品質合格とは表示しない。`DualCamera`の合成・再合成契約は維持する。
- 操作: Live View、接続・identity・card・設定状態確認、撮影、結果確認、明示export、診断、新規撮影準備をmode別に提供する。撮影設定はread-onlyのままとし、write操作は別承認まで追加しない。
- 安全: 両modeでdedicated single-slot spool、SDK/WPD session非重複、operator-session-wide lease、180秒watchdog、canonical PC original、exact just-recovered object cleanup、no retryを維持する。
- 未決: 一台modeの対象原稿サイズ、DPI、crop、将来のlens/crop処理、品質・性能・耐久基準は`HG-0009`で決める。software-onlyまたは既存Phase 0一台証拠を、実WPF Camera Agent連携、一台製品受入、二台実機、A0品質へ読み替えない。
- 追記（ADR-0038・Issue #416）: ADR-0038で改定（Accepted）。操作の「write操作は別承認まで追加しない」の「別承認」をADR-0038とし、`DualCamera`の本番の画面に、CAM-Aの露出の5項目をCAM-Bへ写す「写す」操作だけを足す（ADR-0038の段C）。`SingleCamera`の撮影設定はread-onlyのまま。段Cの前提条件が揃うまでは本文が効く。本文の書き換えは段Cを始める変更で行う。
- 追記2（#351・#416、2026-12-07の所有者の決定。ADR-0050の「所有者の要件と決定」の11）: 段Cで`DualCamera`の撮影用アプリに足すのは、「写す」だけでなく、開発用プレビューと同じ「カメラの設定」（「設置・校正」から。左右それぞれのISO・シャッター速度・絞り・ホワイトバランスの種類・測光の5つ）になった。`SingleCamera`の撮影設定はread-onlyのまま。本文は、撮影用アプリで書き込みを有効にする変更（ADR-0050の決定9の追記の条件）まで効く。
- 追記3（#351、2026-12-09の所有者の決定。ADR-0050の「所有者の要件と決定」の14）: 上の「二台接続中に片方だけを選択する運用は、別の安全判断と実機証拠が得られるまで許可しない」から、ADR-0050の決定3の追記の片台撮影だけを除く。`DualCamera`のmodeのまま、登録した2台がつながり両方のライブが動いている時に、人が選んだ1台を1回撮って保存する形に限る。modeの変更・自動の降格・`SingleCamera`の契約は変えない。片台撮影の実機の証拠はまだ無く、実機で初めて使う回で取る。本文は変えない。
- 追記4（#460・#462、2026-12-16の所有者の決定。ADR-0050の「所有者の要件と決定」の25）: 上の追記3の「登録した2台がつながり両方のライブが動いている時に」は、所有者が改めた。ライブを始めた時の探しで登録の2台のうち1台だけが見つかった時は、見つかった本体だけでライブを動かし、そのライブが動いている時に、その1台を撮って保存できる。見つからなかった本体（いない本体）は、そのライブの間は開き直さず、何も送らない。modeの変更・自動の降格・`SingleCamera`の契約は変えない。本文の「別の安全判断」は、2026-12-16のsecurityの読み（#462。実装を読み、HIGH 0・条件付きのGo）を当てる。その読みが求めた決まりの文は、ADR-0036決定2の7の追記とADR-0050の「所有者の要件と決定」の25に入れた。実機の証拠は、2026-12-17に登録の1台と登録に無いD810の1台をつないだ状態で、登録の1台のライブが始まった所まで。1台での片台撮影・元の画像の出力・［撮り直す］は、実機では確かめていない（※未検証）。本文は変えない。
- 追記5（#463、ADR-0051。2026-12-28に所有者が承認）: 決定の`CAM-A → CAM-B`は、本体の名前（alias）の順で、画面の左右の順ではない。ADR-0051で左右を入れ替えた並び（CAM-Bが左）でも、シャッターと取り込みはCAM-A → CAM-Bの順のまま。合成で左に置くのは、その並びで左にいる本体の原画像。本文は変えない。

## ADR-0024: SingleCamera先行製品契約をCAM-Aと原画像保存に固定する

- 状態: Accepted
- 決定日: 2026-08-10
- 対象: 最初の`SingleCamera`製品lane。`DualCamera`の二台A0契約は変更しない。
- identity: `SingleCamera`は`CAM-A`だけを対象とし、SDK/WPD双方でD810が厳密に一台のcurrent sessionであること、かつ登録済みWPD serial digestと一致することを要求する。SDKの衝突するSource Name/Interfaceを永続identityに使わず、SDK側は`exactly-one-current-session`としてのみ選択する。二台接続、missing、duplicate、digest不一致はcamera open前にfail closedする。旧identity-v2を自動移行・自動成功扱いしない。
- 出力: 検証済みcanonical originalの`7360×4912` JPEGをbyte-identicalに明示exportする。SingleCameraではcrop、lens補正、DPI metadata、物理原稿寸法、合成品質を保証せず、`StitchOutcome=NotApplicable`とする。保存先は操作者が選択するfixed-local directoryとし、network、UNC、device path、ADS、removable、reparse chainを拒否する。
- profile: アプリ内で観測済みread-only設定を操作者が承認し、30日有効のlocal profileを作成する。初期設定はJPEG Fine、L、S、1/6秒、F8、ISO 64、Preset 1、非空のopaque focus tokenとし、SDKが広告しないFileTypeは`unavailable`として記録する。アプリはcamera settingを書き換えない。承認、期限、alias、profile SHAは撮影transactionへ固定し、撮影直前にも一致を再検証する。
- Live View: 製品UIは開始、継続frame取得、停止を明示操作できる対話的Live Viewを必要とする。現行`hardware.v1`の有限probeは診断専用であり、この要件の合格証拠にしない。継続session、heartbeat、寿命、backpressure、capture handoffを持つ別versionのprotocolで実装する。
- 受入順: 実機撮影は専用empty spoolが用意され明示再開されるまで行わない。再開後はone-shot、10回のcharacterizationでp95を算出し、その実測値をproduct ownerが目標として承認してから、100件連続の初回成功をrelease acceptanceとする。自動retryは行わない。
- Dual境界: 当時の二台SDK identity collisionはDual laneだけをBlockしていた。この未決境界は2026-08-20のADR-0025でsession-local operator binding relaxationへ置換した。SingleCameraの`CAM-A` exact-one identity-v3をDualのCAM-A/B binding証拠へ読み替えない。

## ADR-0025: DualCameraをAgent session内の操作者Live View割当へ限定して再開する

- 状態: Accepted relaxation; implementation and hardware acceptance pending
- 決定日: 2026-08-20
- 決定: documentedな恒久SDK body identityが得られないため、`HG-0003B`をsession-local operator bindingの承認で解消する。Dual Camera Agent session開始時にSDK candidate source objectを厳密に二つだけ取得し、二候補を同時表示せず一台ずつLive View表示する。操作者は表示内容を確認して各candidateを`CAM-A`または`CAM-B`へexactly onceで明示割当する。candidate source object、candidate ordinal、列挙順、USB portは永続identityにせず、割当は同じAgent processのmemory-only `DualIdentitySessionBinding`としてだけ保持する。
- protocol: 安定済み`a0.camera-agent.hardware-dual.v2`は変更しない。別schema `a0.camera-agent.hardware-dual-binding.v1`に`begin-binding`、`start-candidate-live-view`、`get-candidate-live-view-frame`、`confirm-alias`、`complete-binding`を定義する。candidate ordinalはbinding session内だけで有効であり、公開・保存可能な証拠は匿名alias、provider、version、`confirmedAt`、`invalidationReason`に限定する。preview、raw identifier、serial、source object、candidate ordinalは保存・公開しない。
- 完了条件: 同一candidateの二重割当、candidate数が二以外、`CAM-A`または`CAM-B`不足、candidate Live View停止未確認、SDK session full close未確認ではbindingを拒否する。両candidateのLive View停止とSDK session full closeを確認した後だけ内部`DualIdentitySessionBinding`を`Ready`にする。
- invalidation: Agent restart、USB reconnect、camera countまたはtopology変化、SDK manager再生成、任意のSDK errorでbindingを即時invalidにし、再binding完了までは`HardwarePending`とする。撮影はbindingが保持するsource objectを再列挙せず使用する。
- recovery: SDK撮影後、対応するWPD aliasからexactly one objectを回収できなければ、取得済みPC原本を保持して`FailedPartial`にする。他aliasの探索、別objectの削除、自動retryは行わない。
- residual risk: 操作者がLive Viewを見誤ってCAM-A/Bを逆に割り当てるriskは受容して残す。transaction順序は`CAM-A → CAM-B`だが、実シャッター開口時刻の同期や時刻差上限は保証しない。
- gate境界: `HG-0003B`はこのrelaxation決定としてopen/unresolvedから除く。ただし決定だけでは`Hardware Ready`にしない。Issue #9のcore、binding protocol、WPF、capture backendと、実機one-shot、10回、100回が完了するまでDualCameraは`HardwarePending`を維持する。
- 追記（2026-10-14、ADR-0035・Issue #291）: bindingが`Ready`の間、割り当て済みのaliasについて、操作者が選んだ1台のLive Viewを開いてよい。候補選択の`start-candidate-live-view`は再開せず、別schema `a0.camera-agent.hardware-dual-bound-live-view.v1`で行う（既存schemaは変えない追加）。同時に開くSDK sourceとLive Viewは1つまでで、切り替えのたびに前のLive Viewの停止とSDK sourceのcloseを確認してから次を開く。操作者が1回押したときだけ動く「両方を更新」（CAM-A、CAM-Bの順に1 frameずつ取り直し、選んでいた側のLive Viewに戻す）は自動の繰り返しではない。撮影のtransaction IDを作る前に、すべてのLive ViewとSDK sourceが閉じたことを確認する。SDK errorと失効の事象はbindingを失効させ、開き直しも再試行もしない。previewの保存・公開・撮影入力への使用の禁止は変えない。

## ADR-0026: StitchJobのdurable commit pointをversioned manifestの検証済みpublishに固定する

- 状態: Accepted; StitchJob manifest実装済み（Issue #40完了）／他4 artifact typeはPost-MVPへ延期（Issue #205）
- 決定日: 2026-08-20（GitHub Issue #39でuser承認・ERI20 roadmap）
- 決定: StitchJobの唯一のdurable commit pointを`a0.stitch-job-manifest.v1`のatomic・non-replacing publishと直後の再読込検証とする。file存在だけをsuccessとする判定は廃止する。
- commit順序: ①CAM-A/Bのimmutable input snapshot、rig/profile、engine情報を固定 ②output candidateを`.partial`へ生成しflush、full JPEG decode、寸法・size ceiling・SHA-256を検証 ③outputをnon-replacingでpublish ④manifestを別`.partial`へ書きflush ⑤manifestをnon-replacingでatomic publishし、再読込してschema・transaction/job ID・全hash・寸法・result stateを照合 ⑥⑤完了時点だけterminal success。
- manifest最小項目: schema/version、immutable StitchJob IDとCaptureTransaction ID、ordered CAM-A/CAM-B input hash、rig/profile ID・version・hash、engine ID・version、output relative path・SHA-256・寸法・encoded size、terminal result state、`completedAtUtc`、`automaticRetryCount = 0`。実識別子、serial、absolute path、preview、実画像は保存しない。
- crash/recovery: outputが存在してもmanifestが未確定・欠落・partial・schema不一致・hash不一致ならsuccessではない。crash前のinput/output/manifest candidateは診断用に保持し、自動cleanup・自動retry・既存成果物の置換をしない。recoveryはsame-IDのmanifestとartifactをread-only検証し、新しいstitchを自動実行しない。terminal manifestはimmutableで、restitchは新しいStitchJob IDと新manifestを作る。
- migration: v1以前の「file exists = success」は移行せずfail closed。明示migration toolを別承認しない限りlegacy artifactをterminal扱いしない。
- 実装時の補足（Issue #40）: rig/profile hashは呼び出し側が渡す値ではなく、stitcherが実際に適用したprofile値の正規化表現から算出する。渡された値と別のprofileのhashを組み合わせられると、作られていない変換を記録したmanifestができ下流で検出できないため。
- 範囲境界: これはsoftware-onlyのarchitecture decisionであり、画質閾値、A0品質、実機撮影、Hardware Ready、実シャッター同期を承認するものではない。free homography、rig自動学習、原本上書き、retryは引き続き禁止。2026-09-17のProduct Owner判断により、CaptureTransaction、ReviewRecord、ExportRecord、DiagnosticBundleのversioned artifact化は現行MVPへ追加せず、既存挙動を維持したままIssue #205でPost-MVPに追跡する。4種は未実装である。

## ADR-0027: Dual実機撮影方式の検証にCaptureRecoveryOnlyを限定許可する

- 状態: Accepted for controlled Dual hardware verification
- 決定日: 2026-08-27
- 決定: 製品責任者の明示承認に基づき、承認済みrig profileがない段階でも、DualのSDK撮影・WPD回収・canonical PC原本保存だけを評価する`CaptureRecoveryOnly`を許可する。これは製品撮影・合成・A0品質受入ではない。
- protocol: 安定済み`a0.camera-agent.hardware-dual.v2`のcapabilitiesでは`start-reserved-capture-recovery-only`をadditiveに広告するが、既存v2のcapabilities・予約・通常開始・照会・終了payload/result shapeは変更しない。CaptureRecoveryOnlyの開始・同一ID照会・終了は別schema `a0.camera-agent.hardware-dual-capture-recovery-only.v1`を使う。追加操作はrig snapshotと`rigProfileFrozen`を受け取らず、代わりに`captureRecoveryOnlyApproved=true`を厳密に要求する。
- 安全境界: current-session binding、承認済みread-only capture profile、全Live View停止・SDK full close、両card empty、CAM-A→CAM-B、SDK/WPD非重複、canonical原本の再読込検証後だけのexact-object delete、empty-after、180秒watchdog、no retryを通常経路と同じく必須とする。CAM-A失敗時はCAM-Bへ進まず、CAM-B失敗時はCAM-A原本を保持する。
- 結果境界: 追加操作の結果は`capturePurpose=CaptureRecoveryOnly`、`stitchOutcome=Pending`、`a0QualityApproval=Unapproved`を明示し、rig evidenceを生成しない。合成、再合成、合成JPEG export、A0品質合格、実シャッター同期保証を意味しない。
- integration境界: native Dual AgentとWPF製品UIの`CaptureRecoveryOnly` software経路は接続済みである。これは契約試験とローカルbuildの状態であり、実WPF・実D810操作は未検証とする。one-shot、10回、p95承認後100回、異常系の実機証拠が揃うまで撮影方式をGOにしない。

## ADR-0028: DualCameraのSDK Module保持を限定例外として許可する

- 状態: Accepted for controlled Dual `CaptureRecoveryOnly` verification
- 決定日: 2026-08-31
- 決定: 同一Agent process内のmemory-only `DualIdentitySessionBinding`を維持するため、controlled Dual `CaptureRecoveryOnly`に限りSDK Moduleをopaque binding tokenの保持だけの目的で残せる。これはSDK/WPD session同時openの許可ではない。
- 境界: WPDをopenする前に、全candidate Live View、SDK source object、SDK capture sessionをcloseする。WPD open中はSDK API、Live View、capture、candidate enumeration、camera setting writeを一切行わず、WPD closeまでSDK operationを開始しない。WPD cleanupを確認できない場合はSDK API（`End`を含む）を呼ばず、そのAgentを隔離してterminal化し、古いbindingの失効理由を上位へ返して操作者の再bindingを必須にする。ModuleはAgent/binding-session terminal teardown、Agent restart、USB reconnect、camera count/topology変化、SDK manager再生成、任意のSDK errorでunloadし、bindingをinvalidにする。確認済みWPD cleanup後に有効bindingを保持できるのは将来の同一binding連続runのための境界だけであり、現sliceはcoexistence probeとone-shot前software gateまでである。同一bindingの10/100 runnerは未実装で、固定600秒host lifetimeとの両立も未解決のため、10 pair・100 pairを開始またはPass扱いにしない。
- 不変条件: source objectの再列挙・再bindingなし、no retry、camera setting writeなし、vendor operation、existing cardのbulk delete/format禁止、PC canonical originalの再読込検証後だけのexact-object delete、CAM-A失敗時はCAM-Bを開始しない、CAM-B失敗時はCAM-A originalを保持する、を維持する。
- 実機再開前の技術gate: pair-level read-only preflightでWPD D810 exact-two、CAM-A/B map exact-one、両card payload 0、全WPD session closeを一括確認する。さらにproduction adapterのread-only coexistence probeで、WPD open前のSDK source/capture session close、Module retained、WPD session close、WPD open中SDK operation 0を確認する。focused/full回帰と独立reviewの`PASS`後だけoperator-resume済みone-shotへ進む。
- 受入境界: このADRはCaptureRecoveryOnlyのtransport検証だけを対象とし、合成、A0品質、実シャッター同期、releaseを承認しない。one-shot、10 pair、実測p95の製品責任者承認、100 pair、異常系の証跡は引き続き別gateである。
- 追記（2026-10-14、ADR-0035・Issue #291）: Moduleを残す目的に「`Ready`の後のbound Live Viewのsourceを開くこと」を足す。WPDをopenする前に全Live ViewとSDK sourceをcloseする規則、WPD open中にSDK operationを行わない規則は変えない。
- 追記（2026-10-14、ADR-0036・Issue #307）: ADR-0036で改定（Proposed）。WPD経由のライブビューの3命令の例外を提案している。SDKとWPDを同じカメラで重ねないこと、撮影の前にすべてのライブビュー（WPD・SDK）を閉じて確かめることは保つ。別々のカメラの間で重ねてよいかは決めておらず、それまでは本ADRの「WPD open中はSDK operationを行わない」が効く。

## ADR-0030: STEP4までの受入反復を最大5回へ変更する

- 決定日: 2026-09-21
- 根拠: 本人指示「STEP4までの対応を完了せてください。100回テストは多すぎるので多くても5回程度に収めてください。」
- 決定: 今回の完成範囲はソフトウェア安定化、一台実WPF受入、二台撮影受入、実写A0合成受入まで。新規の実機・実写反復試験は一つの計画された受入系列につき最大5回とし、最初のone-shotもこの5回に含める。Singleは最大5撮影、Dualは最大5組（各body最大5撮影、全体最大10シャッター）とする。成功までの補充、同じ系列を分割して回数を増やすこと、自動retryは禁止する。
- 置換範囲: ADR-0024/0025/0027/0028と旧計画の10回characterization・100回耐久・10回handoffを今回の最大5回へ置換する。既存100回内部coordinatorは過去契約の検証用として保持するが、製品UI/CLIには接続しない。過去の実機1/10/100成功記録やソフトウェアfixtureは改変しない。
- 判定: 五つの初回結果、実行回数、失敗数、全時間値・最大時間を記録する。p95を併記する場合も5標本の記述統計であり、長期信頼性や100回耐久と同等とは主張しない。最初の失敗・未確定・割当失効・時間不足で停止し、未実行は未実行と記録する。既存の性能承認は該当mode・条件だけに適用する。
- 不変条件: 原本保持、SDK/WPD非重複、CAM-A→CAM-B、exact-object cleanup、180秒watchdog、明示割当、no fallback、no retryを維持する。5回への変更はカメラ設定・カード整理・品質閾値・最終リグの承認ではない。
- 未確定時の記録: DualのHardwarePending・割当失効では成功系列の集約証跡を作らない。既存transaction/recovery記録を正本とし、5回の結果が揃ったとは扱わない。
- 実施条件: 対象PC・body・候補SHA/hash・操作・上限を対応付けた実機計画と現在の状態を確認する。本人指示により操作 PC-3は使用しない。現在PC（操作 PC-4）のOS検出はD810一台であり、SDK/WPD readiness・撮影は未実施。実写corpusとHG-0001/0002は未充足。STEP4完了は実写品質の証拠が揃ってから判定する。配布・release（M4）は今回の範囲外。
- ADR-0032で改定／解釈を確定（2026-10-07）: 試行の数え方、ソフト起因でシャッター0の拒否の扱い（判定の例外）、系列の始まり、USB抜去の別系列、保存の合格線、想定外の扱い（割当失効の読み方を含む）はADR-0032に従う。

## ADR-0029: SDK PC直接保存を受入済み経路と分離して評価する

- 状態: Experimental / hardware acceptance failed
- 決定日: 2026-09-16
- 決定: D810のSDK PC直接保存は、dedicated single-slot spool経路の合格を変更せず、独立した候補laneとして評価する。PC直接保存が実機でPC原本を確定するまで、製品経路、MVP受入、従来spool経路の代替として扱わない。
- 安全境界: D810一台と明示alias、operator-session-wide lease、SDK/WPD非重複、最大一回capture、180秒watchdog、SaveMedia復元readback、card fallback／camera delete／format／自動retry 0を必須とする。PC原本は完全JPEG decode・寸法・SHA-256・atomic rename・再読込検証を完了した`original.jpg`だけとする。
- 実機結果: 2026-09-16の2回は、どちらも`FailedPartial / image_event_timeout`、PC原本0件だった。1回目はpost-baselineの同一Item IDを1件観測したが`CaptureComplete` 0、2回目はpost-baseline採用候補0だった。2回目の採用候補0からraw callback 0を断定しない。`cardUnchanged=false`はafter fingerprint取得不能であり、card mutationの証拠ではない。
- 仮説境界: 旧失敗のSDRAM Item残存またはItem ID再利用によるbaseline除外は有力仮説だが未確定である。仮説を決定事実として記録しない。
- 次gate: SDRAM baseline非空をcapture dispatch前に拒否し、filter前raw event／baseline-hit／Children遷移／SaveMedia readback／Capture開始結果を匿名診断するsoftware changeは、PR #202として2026-09-17に`main`へ統合した。次は固定artifactによる実機評価であり、このsoftware統合だけでは実機再開・採用を意味しない。追加撮影は毎回、対象artifact・回数・復元条件を限定した明示承認を要する。

## ADR-0031: DualCameraの最終Live View目標を左右二画面へ更新し、SDK capability gateまで現行一台表示を維持する

- 状態: Accepted product direction; implementation blocked on SDK capability and hardware safety evidence。2026-10-05に実機PoCを凍結（Blocked、末尾の状態の追記）
- 決定日: 2026-09-21
- 決定: `DualCamera`の最終operator experienceは、CAM-Aを左、CAM-Bを右に表示する横長の二pane Live Viewとする。各paneはalias、Live/映像停止、最終frame受信時刻を表示する。二paneをframe同期済み・合成済み・原画像と表示せず、previewを撮影・合成入力・永続証拠へ用いない。
- 現行との差分: 現行`a0.camera-agent.hardware-dual-binding.v1`、`NikonDualBindingSdkAdapter`、fake adapterはいずれも同時に一つのLive Viewだけを許可し、切替時に前candidateをstopしてSDK source/capture sessionをcloseする。このfail-closed制約を、SDK vendor documentationと実機証拠なしに解除しない。従って本ADRは、現行UIへ偽の二画面表示や二重session APIを追加する許可ではない。
- 2026-09-21追加調査: 正規配布SDKの `Module/ReadMe_Eng.txt` Limitations（77行）は一つのmoduleで二台以上の制御を許可しない。`Module/Documents/English/Usage of Type0014 Module(E).pdf` p.6 §8と `MAID3Type0014(E).pdf` p.171 §6.15も複数Sourceの同時openを制限する。したがって現行一module内で二本のLive Viewを開く案は非対応であり、単なる未実装ではない。別process/moduleの構成は資料で保証されておらず、既存排他契約との整合も未確認。代替構成の設計と別承認実機PoCまでは現行制限を維持する。資料・SDK binaryはrepositoryへ転載・同梱しない。
- 実装前gate: (1) ライセンス下のSDK documentationで二つの独立session/sourceによる同時Live Viewを許可すること、(2) 二台start、継続frame、片側停止、例外、USB切断で全sessionを決定的にstop/closeできること、(3) binding aliasの取り違え防止と再binding条件、(4) capture開始前に両Live Viewと全SDK source/capture sessionをcloseしWPD open中SDK operation 0を維持すること、(5) transaction排他・no retry・原本保持を維持すること、をsoftware contractと明示承認済み最大5回の実機検証で確認する。
- 失敗時: 片側のframe取得停止、session close未確認、SDK error、USB topology変化、candidate count変化は両paneをLive成功と見せず、bindingをinvalidにして`HardwarePending`へ戻す。capture transaction開始は拒否する。
- 範囲外: リアルタイム合成、自由homography、previewからのA0品質判断、hardware shutter synchronizationの保証。実機PoCはこのdecisionだけでは開始せず、対象・回数・操作を明記した別承認を要する。
- 状態の追記（2026-10-05）: 凍結（Blocked）。2プロセス×2 moduleの構成による二台Live Viewの実機PoCを、(i) ベンダーの書面確認、または (ii) 所有者が新しい実機予算を明示承認するまで止める。二画面Live Viewの目標そのものは放棄しない（PMの仮定）。根拠は4点。二台runはrun-04・run-05とも候補列挙の直後、最初の命令で失敗した（run-04の分類は記録が無く※推定、run-05はselectで `worker_selection_invalidated`）。run-05ではworker 1がSDKを読み込む前に止まったため、2 moduleの共存は試験できていない。実装前gate (1)「ライセンス下のSDK資料が独立session／sourceによる同時Live Viewを許可すること」は、手元の資料では満たせない。実機preview枠は5/5を消費した。MVPのLive Viewは一台選択式のまま（AGENTS.md）。経緯と証跡は `docs/DUAL_LIVE_WORKER_POC.md` の「二台実機run-05」節、作業順は `docs/CURRENT_STATUS.md` の2026-10-05 run-05節。計装 A（`853c075`）を 2026-10-05 に main へ入れた。同日時点でmainへは未着地）。凍結解除の判断材料はAの計装データで、データを取る次の実機1回には所有者の新たな承認が要る。
- 状態の追記（2026-10-13の所有者の決定、2026-10-14記録、Issue #291）: 二台のライブビューは、当面「選んだ側をLive、反対側はその最終frameの静止画」と「両方を更新」ボタンで進める。最終目標の二台とも動く映像は放棄せず、別Issue（#292）で追う。所有者が確かめたいのは、設置時の構図合わせ・ピント・原稿ごとの収まり・2台が生きていることの4つで、当面の構成で4つとも満たせる。実装前gate (1)〜(5)と2026-10-05の凍結は#292の範囲にだけかかる。#291は一module・一Live Viewのままで、上の「1 moduleで複数台は不可」の制限に触れない。詳細はADR-0035。
- 追記（2026-10-14、ADR-0036・Issue #307）: ADR-0036で改定（Proposed）。所有者の決定（2026-10-14、#306）に基づき、最終の操作者の画面を、承認済みrig profileで描く表示専用の合成Cにし、左右の二paneを技術担当者向けへ移す案。「保存した合成と表示しない」「同期と表示しない」は残す。承認までは本ADRの文面が効く。
- 追記（2026-11-04、ADR-0036決定1・Issue #396・#397）: ADR-0036決定1で改定（Accepted）。最終の操作者の画面は、承認済みのrig profileで描く表示専用の合成Cにする。左右の二paneは技術担当者向けへ移す（置き場所は※未決）。「保存した合成と表示しない」「同期と表示しない」は残す。Cは写像と縦一直線の継ぎ目の列を固定で描く（列は人がCの画面で決めて保存する、#403）。明るさはframeごとに継ぎ目に沿って合わせる。二台とも動く映像の実現方式（B案）は決定2で保留（Proposed）。本文の書き換えは後の変更で行う。承認済みのprofileが無い間は、操作者の画面は本文の形のまま。

## ADR-0032: 受入試行の定義・回数の数え方・USB抜去・保存の合格線を定める

- 状態: Accepted。所有者が2026-10-07に推奨案どおり承認した（末尾の決定欄）。
- 改訂: 2026-10-08に6-Aの表の「transaction作成前の機体照合の失効」の行を実装に合わせて改訂した（末尾の改訂欄）。2026-10-13に「照合の確定から5分」の誤りに訂正注記を足した（#294、末尾の改訂欄）。
- 起票日: 2026-10-07（草案）
- 決定日: 2026-10-07
- 承認者: 所有者
- 決定: 1-A、2-B（条件(i)〜(iii)付き）、3-A、4-A、5-A、6-A。決める事項5の`FR-CAP-007`の解釈（#226の原画像書き出しは「製品export」に当たらない）も承認した。2-Bにより`NFR-REL-001`、MVP受入条件6、ADR-0030の判定を改定し、その他は解釈として既存文書を補う。各文書には本ADRへの参照を付けた。
- 根拠: #230。所有者の目標（2026-10-06、#227）「合成はさておき、保存ができる・二台操作ができることを保証する」。所有者の決定（2026-10-06、#221）「二台の1回目（transaction `020a434c…`、シャッター0）もADR-0030の最大5組に数える。使用2組、残り3組」。#225のコードレビューで確認待ちになったM-6（この決定と`NFR-REL-001`の関係）。
- 背景: 次の4点が文書間で揃っていない。
  - `NFR-REL-001`（[要件](PRODUCT_REQUIREMENTS.md)「非機能要件」）は「予定5回が全て成功」「最初の失敗で停止し、不足分を補充しない」、MVP受入条件6は「失敗時はその系列を不合格として止める」、`FR-CAP-007`は「6組目・補充撮影・自動retryを行わない」、ADR-0030は「同じ系列を分割して回数を増やすこと」を禁じる。どの文書も「試行」が何を指すか（シャッター1回以上か、transaction作成か）を定めていない。
  - 二台の1回目は、CAM-Aのシャッター直前確認がソフトの不具合（#222、D810が`fileType`を広告しない）で必ず失敗したもので、シャッター0、カード操作0、原画像0だった。所有者はこれを5組に数えると決めたが、上の文面どおりに読むと二台系列は1組目で不合格・停止済みになる。#227は残り3組を続ける前提で書かれている。
  - 一台は、2026-10-05（カメラ側はComplete・シャッター1、アプリ側は`original_reread_failed`で保存不可、#216）と2026-10-06（1回目は`OutOfFocus`でシャッター0、2回目はCompleteで書き出しのSHA-256一致）の試行を系列に数えず、#227で新しく最大5回とする案になっている。二台と扱いが揃っていない。
  - #227の受入基準は「記録する」だけで合格線がない。USB抜去を二台の残り3組に含めるか、上限を6組にするかも決まっていない。
- 用語（本ADRの中だけで使う）:
  - transaction作成: 操作者が撮影の主ボタンを押し、新しいclient transaction IDがcamera access前にjournalへ永続化されたこと。同一IDの照会（例: 2026-10-06 16:06の二台の操作。pendingが残っていたため新しいtransactionは作られなかった）はtransaction作成ではない。
  - シャッター: SDK撮影命令によりカメラが実際に撮影したこと。二台では各bodyのシャッターを別に数える。証跡上でどのイベントをシャッターの根拠にするかは※要確認（候補はSDK capture成功のイベントと、撮影後のカード上のobject 1件）。
  - ソフト起因の拒否: シャッターの前に、本製品のソフトの判定（設定確認、readiness、照会の読み取り等）が撮影を拒否し、その原因が本製品のソフトの不具合としてIssueで特定されたもの。カメラ側が撮影を拒否したもの（例: AFが合焦しない`OutOfFocus`）と、操作者・環境の要因（ケーブル、カード、ピント）は含めない。
  - 系列: ADR-0030の「一つの計画された受入系列」。mode別に一つ。

### 決める事項1: 試行の定義

- 1-A: transaction作成を1試行とする。シャッター数は試行の属性として記録する。一台・二台で共通にする。
- 1-B: シャッター1回以上（二台はCAM-Aのシャッター）を1試行とする。シャッター0のtransactionは試行に数えず、記録だけ残す。一台・二台で共通にする。
- 1-C: mode別に定義する（例: 一台はシャッター、二台はtransaction作成）。
- 推奨: 1-A。journalのtransaction IDで機械的に数えられ、シャッターの判定根拠（※要確認）に依存しない。所有者の2026-10-06の決定（シャッター0の1回目を数える）とも矛盾しない。シャッター0の扱いは決める事項2で別に決められるので、定義の段階で除外する必要はない。1-Bはシャッター0のtransactionを何度でも繰り返せる余地が残り、ADR-0030の「補充しない」と緊張する。1-Cではmode間で結果を比べられなくなる。
- 既存文書との関係: 解釈にとどまる。`NFR-REL-001`の「初回試行」と`FR-CAP-007`の「組」の定義を補うだけで、上限5回と補充禁止は変えない。

### 決める事項2: シャッター0のソフト起因の拒否を、回数の予算と合否のそれぞれに数えるか

一台・二台で同じ扱いにする（どの案でも共通）。

- 2-A: 予算に数え、合否にも数える。文面どおりの読み方。二台系列は2026-10-06の1組目で不合格・停止済みとなり、残り3組は撮らない。二台の受入をやり直すには新しい系列が要り、ADR-0030の分割禁止との関係で所有者の改定判断が別に必要になる。
- 2-B: 予算に数え、合否には数えない。条件を3つ付ける。(i) 証跡でシャッター0、カード操作0、原画像0、削除0、自動再試行0が確認できる。(ii) 原因をIssueで特定し、修正がmainに入ってから同じ系列を再開する。修正前に次の試行を始めない。(iii) 同じ原因による2回目の拒否は合否に数える（失敗）。予算を消費するので回数は増えず、ADR-0030の「分割して回数を増やす」には当たらない。
- 2-C: 予算にも合否にも数えない。二台は残り4組になる。所有者の2026-10-06の決定（1回目を数える）を取り消すことになる。
- 推奨: 2-B。所有者の2026-10-06の決定は「予算に数える」までで、合否の扱いは決めていない（M-6）。2-Bはその決定をそのまま保ち、カメラにも原画像にも何も起きていないソフトの不具合を、製品の信頼性の失敗としては扱わない。予算は消費するので、不具合が出るたびに撮り直せる形にもならない。2-Aを選ぶと二台の残り3組は撮れず、#227の二台部分は新しい系列の承認待ちになる。
- 対象外: カメラ側の拒否と、操作者・環境の要因によるシャッター0（例: 一台2026-10-06 1回目の`OutOfFocus`）は、どの案でも予算と合否の両方に数える（失敗）。製品の利用者も同じ状況に遭うため。
- 既存文書との関係: 2-Aは改定なし（文面どおり）。2-Bと2-Cは`NFR-REL-001`の「予定5回が全て成功」「最初の失敗で停止」、MVP受入条件6、ADR-0030の判定に例外を設けるため改定にあたる。承認された場合は`docs/PRODUCT_REQUIREMENTS.md`の`NFR-REL-001`・`FR-CAP-007`と`.autodev/requirements/normalized.json`の同じ項目に、ADR-0032への参照と例外の条件を追記する。

### 決める事項3: 既に行った試行の扱い

| 試行 | 内容 | 3-A（推奨） | 3-B | 3-C |
|---|---|---|---|---|
| 一台 2026-10-05 | カメラ側Complete・シャッター1、アプリ側`original_reread_failed`で保存不可（#216） | 系列に数えない（V-1CAM-005の検証） | 系列の1回目（失敗。系列は不合格） | 系列に数えない |
| 一台 2026-10-06 1回目 | `OutOfFocus`、シャッター0 | 系列に数えない | 3-Bでは10-05の時点で系列は停止済み | 系列に数えない |
| 一台 2026-10-06 2回目 | Complete、書き出しのSHA-256一致、採用 | 系列に数えない | 同上 | 系列に数えない |
| 二台 2026-10-06 1回目（`020a434c…`） | `Failed / CaptureCameraA`、シャッター0、ソフト起因（#222） | 系列の1組目（合否は決める事項2に従う） | 系列の1組目 | 系列に数えない |
| 二台 2026-10-06 16:06の操作 | 同一IDの照会。新しいtransaction 0 | 試行ではない | 試行ではない | 試行ではない |
| 二台 2026-10-06 2回目（`d1d8cda5…`） | `Succeeded`、27秒、両原本保存 | 系列の2組目（成功） | 系列の2組目 | 系列に数えない |
| 以後 | | 一台は#227で新しい系列（最大5回）。二台は残り3組 | 一台の系列は不合格。二台は残り3組 | 一台・二台とも#227で新しい系列（各最大5） |

- 推奨: 3-A。系列の始まりを「所有者がその系列を数えると決めた時点」とする規則にすれば、一台と二台の違いを説明できる。二台は所有者が2026-10-06に1回目から数えると決めたので、その時点から系列が始まっている。一台は2026-10-05・10-06の試行を系列として数える決定がなく、どちらも#216の不具合の発見と修正確認（V-1CAM-005）として行ったため、#227で新しい系列を始める。
- 3-Aの注意点: 二台系列は異なるビルド（1組目はmain `2c2582b`、2組目はmain `cb3df7d`、残り3組は#225・#226の着地後のビルド）にまたがる。ADR-0030の実施条件（対象PC・body・候補SHA/hashの対応付け）を満たすため、各組の記録にビルドのcommitとexeのSHA-256を書く。ビルドをまたいだ結果を一つの系列として合否判定してよいかは、所有者の判断に含める。
- 3-B（一台も10-05から数える）は文面に最も近いが、一台系列は既に不合格になる。3-C（二台も数えない）は一台と完全に揃う一方、所有者の2026-10-06の決定を取り消すことになり、二台の実機の組も余分に使う（残り3組が5組になる）。
- 既存文書との関係: 3-Aと3-Cは解釈（ADR-0030の「計画された受入系列」の始まりを定める）。3-Cは所有者決定の変更を伴う。

### 決める事項4: USB抜去の扱い

- 4-A: USB抜去は正常系列と別の異常系列とし、mode別に1回ずつ行う（一台1回、二台1組）。正常系列の5回の予算に含めない。異常系列の上限は1回で、結果が不明でも追加の抜去はしない（追加は所有者の新たな承認を要する）。合格線は抜く段に依存しない不変条件とする。
- 4-B: 二台の残り3組のうち1組を抜去に使う（正常2組＋異常1組）。抜去の組は正常系列の失敗として数えるため、`NFR-REL-001`の「予定5回が全て成功」を満たせなくなる。
- 4-C: 二台の上限を6組にし、6組目を抜去に使う。`FR-CAP-007`の「6組目を行わない」の改定が要る。
- 推奨: 4-A。MVP受入条件6が既に「USB再接続など個別異常系の結果を記録する」と正常系列と分けて書いており、4-Aはそれを具体化するだけで済む。4-Bと4-Cでは正常系列の合否と抜去の結果が混ざる。実施順は正常系列の後とする（#235の当日の順番どおり）。
- 不変条件（4-Aの合格線。抜いた段は記録するが合否には使わない）:
  1. カード上のobjectの削除0（PC原本の再読込検証が済んでいないobjectを削除しない）
  2. 自動再試行0
  3. 抜去の前にPCで確定済みの原画像は保持される（サイズとSHA-256が抜去の前後で変わらない）。二台でCAM-A確定後にCAM-B側で抜いた場合はCAM-Aの原画像が残る
  4. 終端は`FailedPartial`または`HardwarePending`で止まり、成功を表示しない
  5. 復旧後は新しいtransactionでだけ再開し、同じIDで撮影をやり直さない。二台はUSBのtopology変化でbindingが失効するため、機体照合からやり直す
- 復旧手順: カード上に残ったobjectは自動で帰属・削除しない。必要なら操作者が退避してから手動でclearし、read-onlyの確認で空を確かめてから次へ進む（[Phase 0試験計画](PHASE0_TEST_PLAN.md)の`hybrid-fault-single`と同じ扱い）。
- ※要確認: 抜去をWPFの画面操作中に行うか、Phase 0 CLIの`hybrid-fault-single`／`hybrid-fault-pair`のoperator gate（SDK close後・WPD open前に止まる）で行うか。WPFには抜く時点で止めて待つgateがないため、抜く段は操作者の手のタイミングで決まる。#227の目的（アプリで保存できることの保証）からはWPFでの実施を推奨するが、どの段で抜けたかを証跡から特定できるかは確認が要る。二台でどちらのbodyを抜くか（CAM-A確定後にCAM-Bを抜くと不変条件3を確かめられる）も所有者の判断に含める。
- 既存文書との関係: 4-Aは解釈（MVP受入条件6、`FR-CAP-006`、ADR-0030の「一つの計画された受入系列につき最大5回」の範囲内）。4-Cは`FR-CAP-007`の改定。

### 決める事項5: 保存の合格線

- 5-A: 正常系列の全件で次の4つを満たす。
  1. 撮影結果が成功（一台は`Complete`、二台は`Succeeded`）
  2. アプリの書き出し操作で、一台は1枚、二台は2枚（CAM-A・CAM-B）の原画像を操作者が選んだ固定ローカルフォルダへ書き出し、書き出したファイルのSHA-256を`Get-FileHash`で再計算して、アプリが表示する原画像のSHA-256と一致する
  3. カード上の削除は回収した該当1件だけで、それ以外の削除0、自動再試行0
  4. 失敗時（書き出し失敗、SHA-256不一致、保存先の異常）は成功を表示せず、理由と次の操作を表示する
- 5-B: 1・3・4は全件、2は各modeで1回だけ確かめる（抜き取り）。
- 推奨: 5-A。#235のG5（保存）は「一台1枚・二台2枚を指定フォルダへbyte-identicalに書き出す」ことを求めており、抜き取りでは系列の一部でしか保証できない。書き出しは実機の追加撮影を伴わない。
- 4の確かめ方: 正常系列では失敗が起きない前提のため、実機で4を確かめられるのは失敗が起きたときとUSB抜去系列だけになる。保存先の異常（書き込み不可のフォルダ等）の実機試験は本ADRでは追加しない。書き出し失敗時の表示を固定するソフト試験があるかは※要確認（無ければ#226か別Issueで追加する）。
- 二台の原画像書き出しについての解釈: `FR-CAP-007`は`CaptureRecoveryOnly`で「製品exportを開始しない」と定め、ADR-0027は合成JPEG exportを意味しないとしている。#226の書き出しは保持済みの原画像をbyte-identicalに複製するもので、合成JPEGの製品exportではないと解釈する。この解釈も所有者の承認対象に含める。
- 既存文書との関係: 解釈。MVP受入条件3（一台のbyte-identicalな明示保存）を二台の原画像にも当てはめ、合格線を具体化する。上の`FR-CAP-007`の解釈を含む。

### 決める事項6: 実機日に想定外が起きたときの扱い

- 6-A: 次の表に従う。
- 6-B: 表を持たず、その場で所有者が判断する。
- 推奨: 6-A。実機日は照合の有効期限（確定から5分）とAgentの寿命（起動から10分）に追われるため、判断を事前に決めておく方が誤操作が少ない。
  - 訂正（2026-10-13、#294）: 「照合の有効期限（確定から5分）」は誤り。照合には確定からの期限は無く、失効するのは事象のときだけ（FR-CAP-002、ADR-0025）。5分は撮影の主ボタンを押した時点で作る撮影開始スナップショットの期限。実機日の時間を決めるのはAgentの寿命（起動から10分）と撮影の受付の締切（起動から6分55秒、残り185秒が要る）。定義は[二台の撮影にかかわる時間の定義](HARDWARE_CAMERA_AGENT_DUAL_BINDING_V1.md#二台の撮影にかかわる時間の定義)。推奨の6-Aは変えない。

| 起きたこと | 系列の扱い | その日の扱い | 記録 |
|---|---|---|---|
| 正常系列のn回目（n組目）が失敗（`Failed`・`FailedPartial`・書き出しのSHA-256不一致・環境起因のシャッター0を含む） | その系列を停止。残りを撮らない。系列は不合格 | 別modeの系列は、原因がそのmode固有と判断できる場合だけ続けてよい。共通部分（Agent、保存、journal）が疑わしければ終了 | 原画像・カードに触らずに証跡を保存し、Issueを立てる |
| シャッター0のソフト起因の拒否 | 決める事項2に従う。2-Bなら系列を一時停止し、修正の着地後に同じ系列を再開 | 終了 | Issueを立てる |
| 撮影結果に影響しない新しい不具合（表示、終了ロック等） | その試行の判定は記録された結果に従う | 終了してIssueを立てる。続けるかは所有者がその場で判断 | Issueを立てる |
| 結果不明（pendingが解けない、`HardwarePending`） | 同一IDの照会だけを行う。新しいtransactionを始めない。確定しなければ系列を停止 | 確定しなければ終了 | 照会の結果を記録 |
| transaction作成前の機体照合の失効 | 試行に数えない。5組の実行はそこで停止する。アプリを終了して起動し直し、機体照合からやり直して新しい5組の実行で続ける（2026-10-08改訂。改訂前は「照合からやり直す」「続行」。末尾の改訂欄） | 起動し直して続ける。受入予算の残数は手順で管理する | 失効の時刻と、撮影を始めなかった組の番号を記録 |
| transaction作成前のAgentの自然終了 | 試行に数えない。照合からやり直す | 続行 | 終了の時刻を記録 |
| transaction作成後の割当失効 | ADR-0030どおり系列を停止 | 終了 | Issueを立てる |
| 撮影前の確認でカードが空でない | 撮影しない。試行に数えない | 退避・手動clearは所有者の判断。行わなければ終了 | payload件数を記録 |
| アプリが閉じられない（終了ロック） | 試行の結果には影響しない | #225の案内どおりAgentの自然終了を待ってもう一度閉じる。強制終了しない | 待った時間を記録 |
| USB抜去系列で不変条件のどれかが崩れた | 異常系列は不合格 | 終了 | P0のIssueを立てる |

- 注記（#451、ADR-0050の「所有者の要件と決定」の20）: 上の表の「アプリが閉じられない（終了ロック）」の行の「Agentの自然終了を待ってもう一度閉じる」は、撮影用アプリのWPD v3の道では、Camera Agentが「どのカメラにももう何も送らない」と答えた時にも閉じる。強制終了しないのは同じ。答えを持たないCamera Agentと、答えが偽の時は、今の行のまま。状態はADR-0050の「所有者の要件と決定」の20の状態の行を見る。
- 既存文書との関係: 解釈。ADR-0030の「最初の失敗・未確定・割当失効・時間不足で停止し、未実行は未実行と記録する」を具体化する。transaction作成前の照合失効を停止条件に含めない点は、ADR-0030の「割当失効で停止」の読み方を定めるもので、所有者の承認対象に含める。

### 推奨案のまとめと承認後の作業

- 推奨: 1-A、2-B、3-A、4-A、5-A、6-A。この組み合わせでは、二台は1組目（ソフト起因・合否に数えない）と2組目（成功）を使って残り3組、一台は#227で新しく最大5回、USB抜去は各mode 1回の別系列になる。
- 承認後の作業: (1) 本ADRの状態をAcceptedにし、決定日と承認者を記入する。(2) 2-Bまたは2-Cを選んだ場合は`NFR-REL-001`・`FR-CAP-007`と`.autodev/requirements/normalized.json`の同じ項目を改定する。(3) #227の受入基準を本ADRの合格線に書き換える。(4) #225のM-6を閉じる。(5) `docs/CURRENT_STATUS.md`の#221節に決定を反映する。
- 範囲外: 合成・A0品質（`HG-0001/0002`）、電源断、二台同時Live View（ADR-0031で凍結）、性能目標の新規承認。本ADRは実機の撮影開始そのものを承認しない。実機日の実施は#227で別に承認する。

### 所有者の決定欄

| 項目 | 選択肢 | 推奨 | 所有者の選択 | 決定日 | 備考 |
|---|---|---|---|---|---|
| 1 試行の定義 | 1-A / 1-B / 1-C | 1-A | 1-A | 2026-10-07 | |
| 2 シャッター0のソフト起因の拒否 | 2-A / 2-B / 2-C | 2-B | 2-B | 2026-10-07 | 条件(i)〜(iii)付き。`NFR-REL-001`・MVP受入条件6・ADR-0030の改定 |
| 3 既に行った試行 | 3-A / 3-B / 3-C | 3-A | 3-A | 2026-10-07 | 二台はビルドをまたいで一つの系列として判定する（各組にビルドのcommitとexeのSHA-256を記録）。二台は残り3組、一台は#227で新しく最大5回 |
| 4 USB抜去 | 4-A / 4-B / 4-C | 4-A | 4-A | 2026-10-07 | 実施経路は本文の推奨どおりWPF。抜いた段を証跡から特定できるかと抜くbodyは、#227の実施計画で確かめる（※要確認のまま） |
| 5 保存の合格線 | 5-A / 5-B | 5-A | 5-A | 2026-10-07 | 二台の原画像書き出しは製品exportではないという`FR-CAP-007`の解釈を承認 |
| 6 想定外の扱い | 6-A / 6-B | 6-A | 6-A | 2026-10-07 | transaction作成前の照合失効を停止条件に含めない読み方を承認 |

- 承認者: 所有者（選択肢から「推奨案どおり承認」を選んだ）
- 承認日: 2026-10-07
- 承認後の作業の状況（2026-10-07）: (1) 状態・決定日・承認者を記入した。(2) `docs/PRODUCT_REQUIREMENTS.md`の`NFR-REL-001`・`FR-CAP-007`・MVP受入条件6、ADR-0030、`.autodev/requirements/normalized.json`の同じ項目に本ADRへの参照を付けた。(3) #227の受入基準の書き換えと(4) #225のM-6を閉じる作業はIssue側で行う。(5) `docs/CURRENT_STATUS.md`の表記を承認済みに直した。

### 改訂欄

- 改訂（2026-10-08）: 6-Aの表の「transaction作成前の機体照合の失効、Agentの自然終了」の行を2行に分け、機体照合の失効の行を実装に合わせた。改訂前の扱いは「試行に数えない。照合からやり直す。続行」。改訂後は「試行に数えない。5組の実行はそこで停止する。アプリを終了して起動し直し、機体照合からやり直して新しい5組の実行で続ける」。Agentの自然終了の行は改訂していない。
  - 理由: 実装は5組の実行を1プロセス1回に限り、機体照合のスナップショットを5組全体で共有するため、同じプロセスで照合をやり直して続ける手段がない。安全ゲート（照合が有効でない組は撮らない、1プロセス1回）を変えずに済む方を選んだ。
  - 決定: 所有者（2026-10-08、「ADR-0032を実装に合わせる」）。関連Issue: #259、#251。
  - 用語: 「5組の実行」は、`--capture-recovery-only --capture-recovery-run-count 5`で起動したアプリが主ボタン1回で行う最大5組の連続撮影を指す。ADR-0030の受入系列とは別のもので、照合の失効で5組の実行が止まっても受入系列は停止せず、不合格にもしない（決める事項6の「transaction作成前の照合失効を停止条件に含めない」は維持）。
  - 実装の事実（main `22572ce`で確認）: 主ボタンを押した時点で有効時間5分の照合スナップショットを1つ作り、5組の実行の全組に同じものを渡す（`src/m3/OperatorShell/ViewModels/OperatorShellViewModel.cs`の`RunCaptureRecoveryOnlyAsync`）。各組の開始時にスナップショットが有効でなければ、撮影IDを作る前に`IdentityNotReady`で返り、シャッターは切らない（`src/m3/OperatorShell/Hardware/HardwareDualCaptureRecoveryOnlyWorkflow.cs`の`CaptureAsync`）。5組の実行はこの結果で停止し、集約証跡は作らない。同じプロセスで2回目の5組の実行は始められない（`src/m3/OperatorShell/Hardware/CaptureRecoveryOnlyFiveRunCoordinator.cs`の`HasStarted`）。組数は5に固定で、5未満を指定する手段も、組と組の間で止める操作もない（同ファイルの`RequestedCount`、`src/m3/OperatorShell/App.xaml.cs`は`--capture-recovery-run-count`に5だけを受け付ける）。
  - 試行の数え方: 試行の正本はjournalで、transaction作成を1試行とする（1-A）。アプリ画面の撮影回数（`TransactionStartCount`）と5組の実行の技術情報の`attempted`は、transaction作成前の拒否（照合の失効、事前確認の失敗）も含むため、受入の記録には使わない。
  - 受入予算の残数: 起動し直した5組の実行はまた最大5組を撮るため、受入系列の残りの予算（例: 二台は残り3組）はアプリでは管理せず、手順で管理する。残りが5組未満のときに5組の実行を始めると予算を超えうるため、主ボタンを押す前に残数を確かめる。`--capture-recovery-run-count`を付けずに起動した1組モードは主ボタン1回で1組だけを撮り、照合スナップショットもその都度作る。
  - 確かめること: #227の前に二台1組の実際の所要時間を測り、5組が照合の有効時間5分に収まるかを確かめる。二台1組の所要時間の記録は、決める事項3の表の二台2回目（27秒）の1件だけで、5組分の所要時間は未測定。
    - 訂正（2026-10-13、#294）: ここの「照合の有効時間5分」は、主ボタンを押した時点から5分の撮影開始スナップショットを指す（上の実装の事実のとおり）。照合そのものには期限が無い。5組の実行が収まるべき時間は、このスナップショットの5分と、撮影の受付の締切（Agentの起動から6分55秒）の両方。定義は[二台の撮影にかかわる時間の定義](HARDWARE_CAMERA_AGENT_DUAL_BINDING_V1.md#二台の撮影にかかわる時間の定義)。
- 改訂（2026-10-13、#294）: 決める事項6の推奨の理由にある「照合の有効期限（確定から5分）」を訂正した（同所の訂正注記）。照合には確定からの期限は無く、5分は主ボタンを押した時点で作る撮影開始スナップショットの期限。コードは2026-08-29の`39ab449`から押した時点で作っており、誤っていたのは文書。6-Aの表と推奨は変えない。

## ADR-0033: 合成の段階0〜3を定め、pilot撮影系列と開発用draft合成を受入系列・製品経路から分ける

- 状態: Accepted（2026-10-08、所有者）。起票時は所有者の決定（#233・#42）を写した部分だけがAcceptedで、起票者が足した定義・数え方・手順はProposedだった。所有者が同日に草案のとおり承認し、6節の撮影設定とレンズの型式も決めた（末尾の決定欄）。
- 起票日: 2026-10-08（草案）
- 根拠: #272（本ADRの草案）、#278（合成の道筋。段階の表と守ること）。所有者の決定（2026-10-08）: #233「pilotを撮ってよい。最大36組（較正用12・開発用24）。ADR-0030とは別枠。holdoutに使わない。#227の後、1日以内。機材の購入はpilotの結果を見てから、A0チャートの印刷代だけ先に許可」、#42「v0.1を測り始めるための物差しとして使ってよい。最終承認はlocked holdoutの結果の後」。
- 関係するADR: ADR-0021（撮影ごとにhomographyを推定しない）、ADR-0024（アプリはカメラ設定を書き換えず、承認済みread-only capture profileとの一致を撮影直前に確かめる）、ADR-0026（StitchJobのproduct manifest）、ADR-0027（`CaptureRecoveryOnly`）、ADR-0028（Agent終了でbindingが失効する）、ADR-0030（受入系列は最大5回）、ADR-0032（受入試行の数え方）。並行のADR-0034（#271、rig profile v2）とは扱う事項を分け、本ADRはprofileの形式を定めない。
- 範囲外: 品質基準の最終承認（`HG-0001`）、承認リグと機材の購入（`HG-0002`・#43）、段階3の合格線（ADR-0027を改定する新しいADRで決める）、#227の実施承認。本ADRは実機の撮影開始そのものを承認しない。pilotの実施日は#227の完了後に別に決める。

### 1. 「合成を動かす」の段階0〜3（Proposed）

道筋の親Issue（#278）の表を本ADRで正本にする。#278の表と食い違う場合は本ADRに従う。

| 段階 | 状態 | 受入基準 | 使う入力 | 合格しても意味しないこと | 対応 |
|---|---|---|---|---|---|
| 0 | ソフトだけで、実寸の合成チャート二枚を合成して測れる | 正解つきの実寸の合成ペア（#269）を評価経路で合成し、正解に対する位置ずれ、処理時間、ピークメモリ、同じ入力での出力hashの一致を数値で記録できる。実機の操作0、実写0 | 合成ペアだけ | 実写で動くこと、品質の合格 | #268・#269・#270・#273・#274・#275 |
| 1 | 実写2枚から1枚の合成画像が出て、目で見て、ずれを数字で読める | pilotの1組（CAM-A・CAM-B各1枚）から評価専用exe（#273）が合成画像1枚を出し、記録に`profileStatus=draft`と`quality=not-evaluated`が残る。人が目で見た所見と、重なり帯のずれの数値（#275の評価器）を記録する。合否は付けない | pilotの組 | 品質、較正の妥当性、製品経路で動くこと | pilot（本ADRの2〜6節） |
| 2a | 開発用の実写の組で、v0.1の物差しで全項目を測れる | v0.1候補の全項目（#42の2026-09-17のコメントの一覧）について、pilotの開発用の組で評価器が値を出す。値を出せない項目が0件。製品の合否は決めない | pilotの開発用の組 | 品質基準への合格、承認リグの性能 | #45〜#47 |
| 2b | 承認リグのlocked holdoutで品質基準に合格する | 承認済みのリグとprofileで、パイプライン凍結後に撮ったlocked holdoutが、所有者が最終承認した品質基準に合格する | locked holdout（pilotは使わない） | アプリの撮影経路で動くこと | G4a・#49・`HG-0001` |
| 3 | アプリで撮影→合成→確認→合成JPEGの書き出しまで実機で通る | 実WPFで二台の撮影から合成JPEGの書き出しまでを実機で通す。合格線はADR-0027を改定する新しいADRで決める | 製品経路の撮影 | （新しいADRで定める） | G4b・D-4 |

- 各段階の合格を次の段階の合格に読み替えない。段階1で合成画像が出ても段階2aの「全項目を測れる」の代わりにならず、段階2aで測れても段階2bの合格の代わりにならない。
- 段階は[検証計画](STITCHING_VALIDATION_AND_EXPERT_REVIEW.md) §4.1のL1〜L5とは別の物差しで、互いに読み替えない。段階1・2aの証拠は手元の機材の暫定リグによるもので、L3（承認済み二台rig）とL4（製品経路）の証拠にならない。
- 段階1・2aの数値は実写由来の値なので、リポジトリにコミットしない（7節）。

### 2. pilot撮影系列の数え方

Accepted（2026-10-08、所有者、#233）:

- pilot（合成の開発用の試し撮り）を撮ってよい。上限は最大36組で、内訳は較正用12組・開発用24組。手元の機材の暫定リグと自社チャートで撮る。
- ADR-0030の受入系列（最大5回）とは別枠で数える。pilotの組は受入系列の予算を消費せず、受入系列の結果にも数えない。逆に受入系列の組をpilotに数えない。
- holdoutには使わない。
- #227の後に撮り、1日以内に収める。
- 機材の購入（同じ型のレンズ・照明・測定器など）はpilotの結果を見てから上限を決める。A0チャートの印刷代だけ先に許可する。

Proposed:

- 1組の定義: リグと原稿を動かさずに、CAM-A→CAM-Bの順に各bodyで1回ずつシャッターを切って得る原画像2枚。順序はADR-0027と同じ。
- 数える時点: CAM-Aのシャッターが切れた時点で1組を消費する。ADR-0032の受入試行（transaction作成を1試行とする）と数え方が違うのは、アプリ外の経路（5節）にはtransactionが無いため。上限は最大72シャッター（各body最大36）になる。
- シャッター0で終わった組（カメラ側の拒否、ソフトの拒否、照合の失効）は組数に数えず、起きた時刻と理由を記録する。シャッター0が続く場合はその日のpilotを止め、原因をIssueにする。
- 失敗した組: 片側だけ撮れた組、ピントやブレや露出が外れた組、原画像の保存に失敗した組は組数に数える。上限の範囲でなら撮り直してよいが、36組を超えて補充しない。失敗した組の画像は消さずに同じsplitに残し、失敗の種類を記録する（failure sensitivityの材料にする）。
- 内訳: 較正用12組と開発用24組は互いに融通しない。較正用が余っても開発用に回さず、逆も同じ。
- 1日で上限に届かなかった場合は、残りを撮らずにpilotを終える。別の日に続けるには所有者の新しい判断が要る。

### 3. splitとgroup、holdoutとの分離

Accepted（2026-10-08、所有者、#233）: pilotの画像をholdoutに使わない。

Proposed:

- pilotの36組はすべて`development` splitに入れる。較正用の12組はdevelopmentの中の役割（draftキャリブレーション #277 の入力）として扱い、`calibration` splitには入れない。`locked-holdout`と`release`には入れない。
- 理由: [コーパスの契約](CORPUS_CONTRACTS.md)の「split分離」は、同じ`originalMasterGroupId`、`captureSessionGroupId`、`rigStateGroupId`、`derivationFamilyId`を異なるsplitに置くことを禁じている。同じ日に同じ暫定リグで較正用と開発用を撮ると、`captureSessionGroupId`と`rigStateGroupId`が`calibration`と`development`にまたがる。両者の間でリグを組み直せばgroupは分かれるが、較正の結果を同じリグ状態の開発用の組に当てられなくなる。pilotのキャリブレーションはdraftであり、`calibration` splitの用途（profile calibration）にも当たらない。
- holdoutの分離: holdoutはパイプライン凍結後に、pilotと別の原稿の版（`originalMasterGroupId`が別）、別の撮影日（`captureSessionGroupId`が別）、別のリグ状態（`rigStateGroupId`が別）で撮る。pilotで使った版下をholdoutで使わない。版下はdevelopment用とholdout用の2系統を分けて作る（#276）。
- pilotの結果を見てパイプラインを直すのは凍結の前だけとする。holdoutを見て直した場合、そのsetはlocked holdoutとして失効する（コーパスの契約のとおり）。
- ※要確認: 承認リグで較正とholdoutを撮るとき、同じリグ状態が`calibration`と`locked-holdout`にまたがる。`rigStateGroupId`の粒度（設置1回ごとか、設置して較正した状態ごとか）は#43・#49で決める必要がある。本ADRでは決めない。

### 4. 開発用のdraft合成（評価専用exe、#273）

Proposed:

- 製品の合成はapprovedのprofileだけを受け付ける。この拒否（`src/m2/offline_stitcher.cpp`の`rig profile must be approved`）を変えない。製品のM2Adapterにdraftを許す分岐を足さない。approvedを名乗る試験用のprofileを作らない（provenanceの偽装になる）。
- 評価専用の合成は製品と別のexeにし、既定OFFのCMake optionを付けたときだけビルドする。既定のビルド成果物と配布物に含めない。
- 出力の記録に`profileStatus=draft`と`quality=not-evaluated`を残す。ADR-0026のproduct manifest（`a0.stitch-job-manifest.v1`）を書かず、別のschemaの記録を書く（名前は#273で決める）。出力先は製品のルートの外にする。
- draftの出力と記録を、approved profile、product manifest、`HG-0001`の合格の証拠に流用しない。
- ADR-0021のとおり、撮影ごとにhomographyを推定しない。推定するのは開発時の校正ツール（#277）だけで、その結果はdraftのprofileにとどまる。
- ※要確認: 既存のcorpus manifestと[M2 pre-gate](M2_PRE_GATE.md)は品質の欄を`qualityDecision: not-evaluated`と書く。評価用の記録の欄名を`quality`にするか`qualityDecision`に揃えるかは#273で決める。

追記（ADR-0050・Issue #351）: 本節はADR-0050で改定（Accepted、#351）。製品のM2Adapterの「approvedのprofileだけを受け付ける」拒否は変えない。例外として、いつもの撮影用アプリの未確認の合成を、SDKを使わないCamera Agentの中で開発用プレビューと同じ部品で作り、画面と記録に「未確認」と数を出し、未校正の記録の書式（ADR-0046の報告）で残す事を足す。この合成はapproved profile、product manifest、product-successのStitchJob、`HG-0001`の証拠に使わない。製品のbuildに入れる時期と既定OFFのoptionの扱いは、ADR-0050の段1の設計で決める。本文の書き換えはその変更で行う。

### 5. 撮影経路

Proposed:

- 既定の経路: アプリの`CaptureRecoveryOnly`の1組モード（`--capture-recovery-run-count`を付けずに起動）。5組の実行は組数が5に固定で、pilotの残数の管理に合わないため使わない。
  - 実装の事実（main `b9d48cd`で確認）: 1組モードは主ボタン1回で1組を撮り、押すたびに有効時間5分の照合スナップショットを作る（`src/m3/OperatorShell/ViewModels/OperatorShellViewModel.cs`の`RunCaptureRecoveryOnlyAsync`）。組の開始時にスナップショットが有効でなければ、撮影IDを作る前に`IdentityNotReady`で返り、シャッターは切らない（`src/m3/OperatorShell/Hardware/HardwareDualCaptureRecoveryOnlyWorkflow.cs`）。起動時の組数は1か5だけを受け付ける（`src/m3/OperatorShell/MainWindow.xaml.cs`）。Agentは起動から10分で自分で終了する（`src/phase0/include/a0/phase0/agent_host_lifetime.hpp`の`kDefaultBudgetMilliseconds = 600000`。C#側の写しは`src/m3/OperatorShell/Hardware/DualCameraAgentLifecycle.cs`の`AgentMaxLifetime`）。Agentが終わるとbindingは失効し（ADR-0028）、機体照合からやり直す。
  - 36組を撮るにはAgentの起動と機体照合を何度も繰り返す。二台1組の所要時間の記録は27秒の1件（ADR-0032）だけで、Agentの起動と機体照合にかかる時間は未測定（※要確認）。
  - pilotのtransactionは受入系列と同じjournalに入る。取り違えないよう、pilotのtransactionと組番号・用途の対応をリポジトリの外の記録に書く。結果は`capturePurpose=CaptureRecoveryOnly`、`stitchOutcome=Pending`のままで、pilotの組は#227の証拠にならない。
  - 両カードが空であることが撮影の前提で、回収した1件だけを再読込検証の後に消す（ADR-0027のとおり）。
- アプリ外の経路（カメラ単体で撮り、カードから読み出す）: 機体照合5分とAgent 10分の失効のため、1日の中で予定の組数をアプリで撮り切れないと分かったときに使う。切り替えは実施前に所有者が了承する。
  - 訂正（2026-10-13、#294）: 「機体照合5分」は誤り。機体照合には期限が無い。5分は主ボタンを押した時点で作る撮影開始スナップショットの期限で、1組モードでは押すたびに作る。アプリで撮れる組数を決めるのは、Agentの寿命（起動から10分）と撮影の受付の締切（起動から6分55秒、残り185秒が要る）。定義は[二台の撮影にかかわる時間の定義](HARDWARE_CAMERA_AGENT_DUAL_BINDING_V1.md#二台の撮影にかかわる時間の定義)。アプリ外の経路に切り替える条件の考え方は変えない。
  - 位置付け: [検証計画](STITCHING_VALIDATION_AND_EXPERT_REVIEW.md) §4.1の注記にある「アプリ外の承認済み手順で取得された画像」と、§4.2の「本アプリ外の別途承認済み取得手順」に当たる。本節がその手順の草案で、所有者の承認で承認済みの手順になる。結果はofflineの評価にだけ使い、`HG-0003B`、製品のcapture flow、L4、#227の証拠にしない。
  - 手順:
    1. 撮影前に両カードの中身の件数を確かめて記録する。空でないカードを消さない。pilot用には空のカードを用意する。
    2. CAM-A→CAM-Bの順に各1回シャッターを切る。シャッターの切り方（リモートレリーズの有無）は※要確認。
    3. カードから原画像をPCへコピーする。移動はしない。コピー先はリポジトリの外にする。
    4. コピー元とコピー先のSHA-256を`Get-FileHash -Algorithm SHA256`で計算し、一致を記録する。
    5. 組ごとに記録する項目: 組番号、用途（較正用・開発用）、CAM-A・CAM-Bと本体の対応、カード上のファイル名、SHA-256、撮影条件（露出モード、シャッター速度、絞り、ISO、WB、フォーカスモード、画質とサイズ。EXIFから読む）、撮影時刻、原稿の版、リグ状態、取得者と取得方法。本体の識別子（serial）はリポジトリの外の記録にだけ書き、リポジトリでは別名（CAM-A・CAM-B）で書く。
    6. カード上のファイルを手で消さない。カードをフォーマットしない。どちらも所有者の明示の判断があるときだけ行う。
  - 注意: カードにpilotの画像が残っていると、アプリの経路はカードが空でないため撮影しない（ADR-0027）。アプリの経路に戻る前に、カードの扱いを所有者が決める。

### 6. 撮影設定（2026-10-08、所有者が決定）

- フォーカス: 通常の撮影は2台ともMF。撮影前に別操作のピント合わせを使う場合は、操作者が対象の本体とレンズをAFに切り替える。微調整にはライブビューのAF-Sを使う。
- 絞りとcapture profile: 承認済みの設定（F8）で撮る。pilot用に別のprofileは承認しない。アプリは設定を書き換えず、撮影直前に承認済みprofileとカメラの設定の一致を確かめる（ADR-0024）ので、F8から変えるとアプリの経路では別のprofileの承認が要る。二台で使う承認済みprofileの名前と有効期限は、pilotの前に確かめる（※要確認）。
- レンズ: 手元の2本は同じ型（所有者の回答）。型式の名前は※未記録で、pilotの撮影記録に書く。

### 7. 実画像と実写由来の値をコミットしない

Proposed（#278の「守ること」を本ADRで確かめ直したもの）:

- pilotの原画像、合成画像、評価の数値、EXIF、hash、transaction ID、撮影の日時をリポジトリにコミットしない。保存先はリポジトリの外にする。
- pushの前に`pwsh -NoProfile -File scripts/Test-ReplayFixtureLeak.ps1 -Base origin/main`で、pushする内容にこのPCの実際の識別子が含まれないことを照合する（#241・#243・#260）。
- ※要確認: 段階1・2aの結果（ずれの数値など）をPUBLICのIssueにどこまで書くか。

### 所有者に確認すること

1. 1節の段階0〜3の受入基準。
2. 2節の数え方（1組の定義、CAM-Aのシャッターで1組を消費、シャッター0は数えない、失敗した組は数えて補充しない、内訳を融通しない、1日で終わらなければ打ち切る）。
3. 3節のpilotをすべて`development`に入れる扱い。
4. 4節のdraft合成の扱い。
5. 5節のアプリ外の経路の手順と、切り替えを所有者が了承する運用。
6. 6節の撮影設定（MF、capture profile、絞り）。
7. 手元のレンズの型式。

### ADR-0033の所有者の決定欄

| 項目 | 状態 | 所有者の選択 | 決定日 | 備考 |
|---|---|---|---|---|
| pilotを撮ってよい・最大36組（較正12・開発24）・ADR-0030と別枠・holdoutに使わない・#227の後1日以内 | Accepted | 承認 | 2026-10-08 | #233 |
| v0.1を測り始めるための物差しとして使う（最終承認はlocked holdoutの後） | Accepted | 承認 | 2026-10-08 | #42 |
| 機材の購入はpilotの結果を見てから・A0チャートの印刷代だけ先に許可 | Accepted | 承認 | 2026-10-08 | #233 |
| 1 段階0〜3の受入基準 | Accepted | 草案のとおり承認 | 2026-10-08 | #272 |
| 2 pilotの数え方 | Accepted | 草案のとおり承認 | 2026-10-08 | #272 |
| 3 split（すべて`development`） | Accepted | 草案のとおり承認 | 2026-10-08 | #272 |
| 4 draft合成の扱い | Accepted | 草案のとおり承認 | 2026-10-08 | #273 |
| 5 撮影経路とアプリ外の手順 | Accepted | 草案のとおり承認（アプリ外への切り替えはその都度所有者が了承） | 2026-10-08 | #272 |
| 6 撮影設定 | Accepted | 2台ともMF、承認済みの設定（F8） | 2026-10-08 | #272 |
| 7 レンズの型式 | 回答あり | 2本は同じ型（型式の名前は撮影記録に書く） | 2026-10-08 | #233 |

## ADR-0034: rig profile 2.0.0を文書平面基準にし、カメラごとのレンズ係数とmm/DPIの出力ラスタを持たせる

- 状態: Accepted（2026-10-08、所有者が草案のとおり承認。「所有者の確認が要る点」の1〜9も草案の読み方のとおり）。製品の挙動は#274の実装と最初のapproved（#45）まで変わらない。
- 起票日: 2026-10-08
- 関連: #271（本ADR）、#278（合成の道筋）、#274、#277、#273、#45、#46、#42（`HG-0001`）、#43（`HG-0002`）、ADR-0021、ADR-0026
- 設計: [rig profile 2.0.0の設計](design/rig-profile-v2.md)。schemaは`docs/schemas/rig-profile.v2.schema.json`、雛形は`samples/public/rig-profile.v2.draft.example.json`、試験は`scripts/Test-RigProfileV2Schema.ps1`（ctest `m2_rig_profile_v2_schema`）。
- 背景: 1.1.0はCAM-Aの生pixelを基準にした固定3×3（CAM-B→CAM-A）と%のcropだけを持ち、レンズ係数・DPI・出力の向きの欄が無い。C++と.NETはcropをpxで持ち、JSONの%と単位も合っていない。#42のv0.1候補（A0横8426×5960・180 DPI）を一度の写像で出せず、#46の完了条件「resamplingは1回」を満たせない。

### 決定事項（案）

1. rig profile 2.0.0を文書平面基準にする。座標は出力と同じ向きで見た用紙の左上を原点とするmm（X右・Y下）。カメラごとに内部パラメータ（fx・fy・cx・cy）、Brown–Conradyの5係数（k1・k2・k3・p1・p2。名前つきの欄で全部必須）、文書→歪みのない画像の3×3射影変換（行優先、列ベクトル、`H[2][2]` = 1）を持つ。
2. 出力ラスタを文書のmm（用紙の内側の領域、1 µm刻み）と整数のDPIで決める。画素数は`ceil(幅[µm] × DPI / 25400)`と一致させる。出力画素の中心から各カメラの生pixelまでを1本の式（文書→画像→歪み→生pixel）で求め、resamplingは1回にする。
3. 生pixelはJPEGに保存された順で使い、画素(i, j)の標本点を(i, j)に置く（OpenCVと同じ）。被覆の判定は1.1.0の`[0,w)`×`[0,h)`（#86）を引き継ぐ。EXIF Orientationは校正・生成・合成・評価のどの段でも適用しない。
4. draftは「校正の値」（用紙と向き、写像とレンズ係数、校正の記録）を全部そろえて持つか、全部nullにする。「所有者の決定」（出力ラスタ、補正上限、品質の閾値、承認の記録）はdraftに持たせない。approvedは全部を持つ。
5. 向きはリグの配置の決定（`HG-0002`）として`documentPlane`に置く。DPIと出力領域は出力品質の決定（`HG-0001`）として`outputRaster`に置く。
6. manifestの`rigProfile.sha256`は、正規化した行（数はIEEE 754 binary64のビット列）のSHA-256とする。評価時刻は入れない（1.1.0の`ProfileFingerprint`は`assessedAt`を入れていた）。
7. 1.1.0は試験専用として残す。1.1.0では実リグのprofileを作らず、承認もしない。移行はストラングラー方式（設計12節）で、製品のadapterから1.1.0を外すのは2.0.0の最初のapproved（#45）の後。

### 却下した案

- CAM-A基準のまま両カメラにレンズ係数を足す（1.1.0の拡張）: 出力の格子がCAM-Aの画素に縛られ、A0のmmとDPIに合わせるための回転・拡縮の段が後ろに残る。その段は2回目のresamplingになるか、1本の式にまとめるとCAM-Aを特別扱いした文書平面基準と同じになる。cropも%とpxのままで、出力の形の要件を満たせない。
- 校正の結果を3つ目の状態（candidate等）で表す: #272・#273・#277が「draftのprofile」と書いており、並行作業の語とずれる。draftの中で校正の値と所有者の決定を分ければ同じ安全性が得られる。
- draftの値をすべてnullに限る（1.1.0と同じ）: #277の受入基準「出力profileは常にdraftで、provenanceを持つ」と矛盾する。
- 係数をOpenCVの並びの配列で持つ、接線の係数を任意にして欠けたら0とする、fingerprintをファイルのbyte列やRFC 8785で作る: 設計15節。

### 守る不変条件

1. 製品の合成はapprovedのprofileだけを受け付ける。校正の値があるdraftも拒否する。draftでの合成は評価専用の別exeと別manifest（#273）で行う。
2. 撮影ごとにhomographyを推定しない（ADR-0021）。推定は開発時の校正ツール（#277）だけで行う。撮影ごとの補正は承認された上限の内側の相似変換に限る。
3. 製品コードに数値の既定値（閾値、レンズ係数、DPI、用紙の寸法）を置かない。欄が無ければ失敗にする。A0の寸法はschemaが固定し、製品はprofileから読む。
4. resamplingは1回。中間画像を作らない。
5. EXIF Orientationを適用しない。
6. profileを実行時に変更・学習しない。内容が変われば新しい`profileId`にする。
7. fingerprintはstitcherが自分で読んで適用した値から計算する（ADR-0026）。
8. profileに物理的な識別子と自由記述の欄を置かない。

追記（2026-11-04、ADR-0037・Issue #396・#397）: 不変条件2はADR-0037で改定（Accepted、2026-11-04）。撮影ごとの平行移動・回転の補正を合成に使わず、撮影ごとの補正は継ぎ目に沿った明るさの比と、承認された上限以内の倍率に限る。倍率の推定では回転を固定の値に縛り、補正の中心はBの画像の中心を固定の写像で出力へ移した点に置き、推定できない時は補正しない（所有者の決定（2026-11-04、#396））。本文の書き換えは後の変更で行い、それまでは本追記とADR-0037が優先する。

追記（ADR-0050・Issue #351）: 不変条件1はADR-0050で改定（Accepted、#351）。いつもの撮影用アプリで固定の合成条件から描き「未確認」と数付きで出す合成は、製品の合成（product manifest）に数えない、と読む（※読み方、所有者に見せる）。製品の合成がapprovedのprofileだけを受け付ける事と、draftを拒む事は変えない。本文の書き換えはADR-0050の段ごとの変更で行う。

### 所有者の確認が要る点

1. draftの定義: 校正の値（レンズ係数・写像・校正の記録）をdraftに入れてよいか。#271の受入基準の「draftなのに値が入っている」を「所有者が決める値が入っている」と読んだ。#277の受入基準と両立させるため。
2. 出力の向きをリグの決定（`HG-0002`・#43）に含めること。
3. 出力領域を用紙の内側に限ること。用紙の外に余白をつけた出力は2.0.0では作らない。（追記 #470、2026-12-28: profile自身の領域は用紙の内側のまま。ワンボタン校正が決め直した固定の合成条件v3・v4の範囲は、2台のカメラに写っていれば用紙の外へ出てよい。ADR-0048の「所有者の要件と決定」の13）
4. 画素数の丸めを切り上げにすること。A0横180 DPIで8426×5960となり、#42の候補と一致する。
5. 位置ずれとseamのpixelを「出力のpixel（`outputRaster.dpi`での）」と定めること。#42の候補「registration p95 0.5 px」がどちらのpixelかの確認を含む。
6. 重なりの下限を%からmm（文書座標）に変えること。
7. 1.1.0を試験専用とし、製品のadapterから外す時期を2.0.0の最初のapproved（#45）の後とすること。
8. 有効期限（`approval.validUntil`）と再校正のtriggerは#43・#45で決める。本ADRは欄だけを用意する。
9. `approval.decisionRef`に何を書くか（Issueのコメントの識別子など）。人名は書かない。

### 承認後の作業と範囲外

- 承認後の作業: 本ADRをAcceptedにし、決定日と承認者を記入する（2026-10-08に済み）。#274でC++と.NETのreader・実行時の検査・fingerprintを実装し、両方に同じ試験ベクトルを置く。#277・#273・#269を本ADRの規約に合わせる。`docs/M2_PRE_GATE.md`と`docs/ARCHITECTURE.md`のrig profileの記述を更新する。
- 範囲外: C++・.NETの実装（#274）、数値（DPI・閾値・レンズ係数）の決定、リグの決定（#43）、合成の段階とpilot（#272のADR草案）。

## ADR-0035: 照合がReadyの間、選んだ1台のLive Viewを開けるようにする

- 状態: Proposed。前半（binding host側）の実装は書き終えたが、ビルドも実機の確認もしていない（※未検証）。所有者の承認が要るかは※要確認。製品の方向は2026-10-13の所有者の決定で決まっており、要件はFR-LV-001（Dualで選んだ1台の継続Live View）がすでに許している。
- 決定日: 2026-10-14（案）
- 関連: Issue #291（前半）、#295（後半）、ADR-0025・0028・0031、`docs/HARDWARE_CAMERA_AGENT_DUAL_BOUND_LIVE_VIEW_V1.md`、`docs/OPERATOR_UI_SPEC.md`の「実機の二台構成のステージ」
- 決定: 照合（binding）が`Ready`の間、割り当て済みのaliasについて、操作者が選んだ1台のLive Viewを開けるようにする。Live Viewを受け持つ部品はAgentの中に1つだけ置き、binding hostから呼ぶ。schemaは`a0.camera-agent.hardware-dual-bound-live-view.v1`で、命令は`start-bound-live-view`、`get-bound-live-view-frame`、`stop-bound-live-view`の3つ。「両方を更新」の命令は作らず、WPFが3命令を組み合わせる。封筒の`marker`は受ける側のhostのもの（binding pipeは`HardwareBinding`）で、各hostは自分のmarkerの要求だけを受ける。既存のbinding v1・Dual v2の命令と形は変えない。
- 範囲: 前半（#291）はbinding host（`Ready`から`activate-capture`まで）と、WPFのステージ・撮影前に閉じる処理。撮影の後のLive View（capture host側の受付判定、`OnIdle`の接続、`activate-capture`後のWPDの振り分け、古い静止画の警告）は後半（#295）。前半だけが着地している間は、撮影の後の画面に「撮影後は機体照合のやり直しが必要です」を出す。
- 守る不変条件:
  1. SDKのsourceとLive Viewは、2つのhostを通して同時に1つまで。開いているかどうかの正はadapterの報告で、部品の記録から推測しない。
  2. 開けるのは、bindingが`Ready`で、予約・dispatch中・未確定のtransactionが無いときだけ（後半）。
  3. WPFはLive Viewが閉じたことを確かめてから撮影のtransaction IDを作る。確かめられなければ試行に数えずに止まる（ADR-0032の1-A）。何も開いたことがなければ、Agentへ何も送らない。
  4. WPDを開くのは、sourceもLive Viewも開いていないときだけ（ADR-0028のまま）。`activate-capture`は、開いているLive Viewがあれば`BoundLiveViewOpen`で拒否し、bindingは`Ready`のまま残す。
  5. SDKの例外と失効の事象はbindingを失効させる。開き直しも再試行もしない。復旧は照合のやり直しだけ。
  6. previewのframeは保存・公開せず、撮影や合成の入力にも使わない。
  7. 既存の命令と形、capabilitiesを変えない。Live Viewを使わない撮影では、Agentへ送る命令の列が今と同じ。
  8. Live ViewでAgentの寿命を延ばさない。keep-aliveは作らない。クライアントが黙った場合に備え、Agent側が一定時間で自分で止めて閉じる（`OnIdle`）。
- 時間の定義: 照合そのものに「確定から何分」という期限は無い。画面に出す時間は「撮影できる残り」で、Agentの起動時刻＋600秒−185秒（watchdog 180秒、応答3秒、後始末2秒）から導く。WPFが読むプロセスの起動時刻はnativeの時計より早いので、値は短めに出る（失敗側に倒れる）。Agentが応答に載せる`captureAdmissionRemainingMs`は、受け取ってからの経過を引いて、短い方を使う。起動時刻が分からないときは「残り時間を確認できません」と出し、切り替えと「両方を更新」を押せなくする。5分は、主ボタンを押したときにWPFが作る撮影開始snapshotの有効時間で、照合の期限ではない。
- 選ばなかった案: (B) 撮影の後にbinding hostへ戻す。受入済みの一方向のactivate契約と終了処理（#225・#228）を作り直すことになり、往復の途中でどちらのpipeが生きているかをWPFが取り違える。(C) 1組ごとにAgentを作り直す。capture hostは自然終了（最長10分）するまで次を起動できず、照合のやり直しとキャップの付け外しが組の数だけ増える。
- 影響: 受入済みの撮影経路に入る変更は、撮影前のstop（使っていなければ何も送らない）と`activate-capture`の確認だけ。1回の照合で撮れる組数はLive Viewを使うと3〜4組の見込み（※推定）。
- 実機で確かめる点（実機日の別系列、シャッターを切らないものと切るものがある）: Ready後のLive（A・B各60秒連続のframe率とSDKエラー頻度）、切り替えと「両方を更新」の所要時間、Live View後の撮影（撮影前に閉じる処理から1組）、Live中のUSB抜去での失効、Live中にアプリを閉じたときのstop。どれも※未検証。回数と系列は実機日の前に所有者の承認を取る。
- 範囲外: 二台とも動く映像（#292）、vendor operation、SDKの2重読み込み、HDMIの取り込み、previewを撮影や合成の入力にすること。
- 追記（2026-10-14、ADR-0036・Issue #307）: ADR-0036で改定（Proposed）。主画面を表示専用の合成Cにし、A・Bの表示を技術担当者向けへ移す案。不変条件6（previewを合成の入力にしない）は「保存の合成の入力にしない」に絞る案で、Cは保存せず、撮影・保存の合成の入力にもしない。範囲外の「二台とも動く映像」「vendor operation」はB案（ライブビューの3命令の例外）で改定する案。承認までは本ADRの文面が効く。
- 追記（2026-11-04、ADR-0036決定1・Issue #396・#397）: ADR-0036決定1で改定（Accepted）。主画面を表示専用の合成Cにし、A・Bの表示を技術担当者向けへ移す。不変条件6は「保存の合成の入力にしない」に絞る。Cは保存せず、撮影・保存の合成・補正の推定・profileの入力にしない。範囲外の「二台とも動く映像」「vendor operation」は決定2で保留（Proposed）のまま、本ADRの文面が効く。本文の書き換えは後の変更で行う。承認済みのprofileが無い間は、主画面は本文の形のまま。
- 追記（2026-11-19、ADR-0046・Issue #437）: 不変条件6はADR-0046で改定（Accepted、2026-11-19）。開発用プレビューの固定の合成条件v3に限り、ライブビューのframeから推定したCAM-Bの位置（幾何で、画素ではない）が、原寸の推定が当たらない両台撮影のJPEGの位置になってよい。frameは今までどおり保存・公開せず、合成の画素は確かめた原画像2枚だけから作る。本文の書き換えは後の変更で行い、それまでは本追記とADR-0046が優先する。
- 追記（ADR-0046の改定案・Issue #437・#351）: 上の追記の「原寸の推定が当たらない両台撮影のJPEGの位置になってよい」は、ADR-0046の改定案（Accepted）で「窓から位置を渡された両台撮影のJPEGの位置になる（原寸の推定は差を測るだけ）」に改める。frameを保存・公開しない事と、合成の画素を確かめた原画像2枚だけから作る事は変わらない。改定案の状態はADR-0046の「ADR-0046の改定案」の節に書く。

## ADR-0036: ライブビューを承認済みrig profileで描く表示専用の合成Cにし、WPD経由のライブビュー3命令をvendor operationの例外にする

- 状態: 決定1 Accepted（2026-11-04、#396）／決定2 Accepted（改訂案のとおり、#351の所有者の回答。改訂案は#326・#351の所有者の決定「本番でもWPDを使ってよい」に合わせて書き直したもの。元の前提条件だったNikon SDK使用許諾の読み直しは前提にしない）。決定2を製品の経路で使い始めるのは、決定2の1-aのgateとchannel、それを通して送るCamera Agent（パイプと組み立てを含む）が、securityのレビュー（実装を読みHIGH 0）を通った後（ADR-0050の段1）。決定1の実装は、#398・#399が関数と記録、#400（JPEG）と#401（開発用ビルドのC）は経路に接続済み、#402・#403は未実装。承認済みのrig profileも無いので、操作者の画面にCはまだ出ない（開発用ビルドのCだけが条件で描く）。決定2に関わる改定の対象は、追記を置いた物も含めて、段1の変更で本文を書き換えるまで、製品の経路について今の文面がそのまま効く（「決定2の改訂案で影響する対象」の追記）。AGENTS.mdは人が書き換えるので、本ADRでは本文を変えない。
- 起票日: 2026-10-14
- 決定日: 決定1 2026-11-04（#396）。決定2は#351の所有者の回答による（日付はcommitの記録による）
- 関連: #307（本ADR）、#306（所有者の決定と技術の道筋）、#396（2026-11-04の所有者の決定）、#397〜#403（決定1の文書と実装。#403はCの画面で継ぎ目の列を決めて保存する操作）、ADR-0037（撮影ごとの位置・回転の補正をやめる。Accepted）、#292（B案）、#293（今のスコープ）、#291・#295（ADR-0035）、#280・#281・#282（合成のレンダラー・reader・製品の入口）、#274・#277（profileの選択と校正）、#46（撮影ごとの補正）、#43・#42・#45（リグ・品質基準・承認済みprofile）、#233（pilot）、`HG-0010`・`HG-0011`、#326・#351（決定2の改訂案の元になった所有者の決定）、#328〜#331（開発用のWPD二台同時ライブビュー）、#440（水準器）、ADR-0038（CAM-Aの露出の設定をCAM-Bへ写す書き込み。Accepted）、ADR-0039（製品の経路でのWPD経由の撮影。Accepted）、ADR-0044（ライブを開いたまま撮る探り）、ADR-0045（カメラと継ぎ目の呼び方）、ADR-0050（いつもの撮影用アプリを開発用の画面と同じ仕組みにする。Accepted）
- 背景: ADR-0031は、CAM-Aを左・CAM-Bを右に置く二paneを最終の操作者の画面とし、二paneを合成済みと見せないこと、リアルタイム合成を範囲外とすることを決めた。ADR-0035（#291）は、当面の形として選んだ1台をLive、反対側を静止画にした。所有者は2026-10-14に、操作者の画面ではA・Bの区別を見せず、2台の映像を合成した1枚（以下C）を出すこと、Cの両側を動かすためにB案（WPD経由でPTPのライブビュー命令を送る、#292）を今のスコープに入れることを決めた（#306）。B案は、vendor operationを送らないと定めたADR-0016・0017・0020・0028と`CON-003`に当たるため、例外を明文にする必要がある。

### ADR-0036の所有者の決定（2026-10-14、#306）

所有者が決めたのは次の6点。下の「決定1」「決定2」「不変条件」は、これを規則の形に落とした案で、案の部分は承認を要する。

1. 時期: 今のスコープ（#293）に入れる。進め方は、先に合成の本体を作り、それを映像に反映する。
2. Cの動き: 両側とも動くC。B案（#292）を今のスコープに入れる。
3. 見た目: 保存される合成と同じにする。位置・継ぎ目（幾何）に加えて、明るさと色も合わせる（撮影ごとの補正#46をCにも当てる）。
4. A・Bのカメラごとの表示: 技術担当者向けに残す（設置・ピント合わせ・不具合の切り分け）。操作者の通常の画面はCだけ。
5. 校正（#277）の基準点の検出: OpenCVを開発ツールだけで使い、製品には同梱しない。製品への同梱の判断（`HG-0005`）は別。
6. pilotの間、ライブビューのframeを操作PC-1の中に記録してよい。公開リポジトリとIssueには載せない。

### ADR-0036の所有者の決定（2026-11-04、#396）

所有者は2026-11-04に#396で次を決めた。

- 決定1だけを承認する。決定2は保留する。保留の理由は、決定2の前提条件（決定2の3）であるNikon SDK使用許諾の読み直しがまだ済んでいないため。決定2の本文は変えず、Proposedのまま残す。
- ライブのCは、書き出すJPEGの合成に合わせる。見え方を同じにし、撮影ごとに合成点（幾何と継ぎ目の位置）を変えない。幾何と継ぎ目は固定で合成する（Q1〜Q4の前文）。
- Q1 明るさ: 撮影ごとに合わせてよい。今のJPEG（#368）と同じく継ぎ目に沿ってBに比を掛ける方法で、Cでも同じ計算をする。合成の位置は動かさない。
- Q2 #362: 「設置が変わったら校正をやり直して、固定の位置を更新する」と読み替える。重なりの自動推定（#364・#365）は、ずれの検出と再校正の案内にだけ使い、合成の位置には使わない。撮影ごとの位置・回転・倍率の補正をやめることはADR-0021の改定になるので、ADR-0037に分ける（2026-11-04に確認点B7の修正つきでAccepted。倍率だけは上限以内で撮影ごとに補正する）。
- Q4 継ぎ目（同日に2回改定。下は最後の決定）: 縦にまっすぐな1本にする。列は基本固定で、設置ごとの固定の合成条件（#399）に持たせ、すべての撮影で同じ列を使う。撮影ごとに自動で列を選ぶことはしない。列は人が決め、Cの画面で継ぎ目の線をマウスでドラッグして、重なりの帯の余裕の内側で左右に動かす。CとJPEGは同じ列を使い、Cで動かした列がその後の撮影のJPEGに使われる。選んだ列は報告に記録し、検品の時に一目で分かるようにする（StillReviewの継ぎ目の表示など）。行ごとに曲がる道筋（#368のseam-cutの形）は使わない。写像（幾何）を撮影ごとに変えないことは変わらない。操作と保存は#403で設計し、所有者に見せてから実装する。
  - 経緯: 最初の決定は「列は校正の時にずれが最も小さかった位置で決め、校正データに持たせる」。1回目の改定は「撮影ごとに帯の余裕の中で最も良い列を探してよい」。どちらも最後の決定で置き換わった。
  - 所有者の※仮定（再開後に設計で確かめる）: 列をドラッグする場所はライブのCの画面。保存済みの結果（StillReview）で列を変えて作り直すのは、親を残した別保存として扱う。自動で良い列を探す処理は、作るとしても候補の表示だけにする。この※仮定は、下の確認点Aの回答で設計の案とともに承認された。
- 確認点A・B・Cの回答（2026-11-04、#396）: 所有者はB7だけを取り上げて直し、ほかは案のとおり承認した（ほかが案のとおりである事は、2026-12-12に所有者が確認した。#456）。本ADRに関わるのは次のとおり。
  - A（#403の設計の案1〜7）: 承認。[設計](design/fixed-composite.md)の5節に決定として書いた。
  - C1: Cの画面で人が動かした列を固定の合成条件に保存することは、決定1の5（Cを補正の推定やprofileの入力にしない）に当たらない。列はライブビューの画素から推定した値ではなく、人の操作で決めた値だから。決定1の10に書いた。
  - C2: 製品の経路で継ぎ目の列を承認済みのrig profileに持たせるかは、#45の時に決める。
  - C3: 「承認していただく点」の7（未決は別のIssueで決める）を、決定1の範囲でも承認済みとして扱う。
  - C4: AGENTS.mdの差し替えの案のうち、決定2に関わる文は、決定2の判断の時に今のAGENTS.mdに合わせて作り直す。
  - B7（ADR-0037）: 書き出すJPEGだけ、上限以内の倍率を撮影ごとに補正する。Cは撮影の前に倍率を知らないので固定の写像で描き、CとJPEGの幾何の違いは上限以内の倍率の差だけになる。決定1の10に書いた。
- 決定1の2・3は、この決定に合わせて2026-11-04に書き直し、継ぎ目の10を足した。元の文面（撮影ごとの補正#46をCにも当てる）はgitの履歴に残る。設計は[固定の合成条件と縦一直線の継ぎ目による合成](design/fixed-composite.md)。

### ADR-0036の所有者の決定（#326・#351）

所有者は#326と#351に同じ文面で次を決めた。

- 本番でもWPDを使ってよい。本番の経路は、開発用プレビュー（#330〜#343、#389、#405）と同じくWPD経由で撮影・2台同時のライブ・合成をそろえる方向で組む。
- 決定2（WPD経由のライブビュー命令、保留）を、この決定に沿って改定する。案を作り、所有者の確認を取る。
- 実装の根拠は公開の資料（libgphoto2・digiCamControlの固定commit、MicrosoftのWPDの資料）だけを使い、Nikon SDK同梱の資料は使わない今の約束は変えない。#326の論点のうち、所有者の決定で進めるのはこの範囲。
- 製品の経路で合成をつなぐのは、合成の品質（#385・#417）が出た後（所有者の指示「まず継ぎ目をしっかり合わせる」）。この項は、その後の所有者の回答（#351。ADR-0050の「所有者の要件と決定」）で置き換わる案: 正式な校正の前でも、合成を「未確認」と数付きで出す。#385の線は変えない。

所有者は#351で補足した。「本番でもWPDを使ってよい」は、ライブビューだけでなく撮影も含む。撮影はADR-0039で扱う。

Issue #326の残りの論点（SDK取得時に適用された契約の版、同梱の仕様書を独自の実装に使う権利、仕様由来のソースの公開の条件）は未解決のまま残る。改訂案は、同梱の資料を使わないことで、元の前提の(a)（同梱の仕様書を実装に使ってよい範囲）には依存しない。公開は、決定2の3の出典の記録による。決定2の本文はこの決定に合わせて書き直した改訂案で、元の文面（起票時の案）はgitの履歴に残る。改訂の要点は決定2の頭の表にある。

### 決定1: 表示専用の合成C（Accepted、2026-11-04、#396）

1. 製品の経路では、Cは承認済み（approved）のrig profileだけで描く。draft、期限切れ、fingerprintが一致しないprofileでは描かない。開発経路は2の副項のとおり。
2. Cの写像は、approved profileの写像をライブビューの画素へ縮めたものとする（`K_lv = S·K`、`H_lv = S·H`、歪み係数はそのまま）。描画は保存の合成と同じレンダラー（#280）を通す。`S`はライブビューの画素と撮影画像の画素の対応（拡縮と平行移動）で、測定で決めた固定の値とし、frameごとに推定しない。`S`の値と置き場所（機種の定数か、profileの欄か）は測定の後に別に承認する。
   - 承認済みのprofileが出るまでの開発経路では、設置ごとに一度作る「固定の合成条件（未承認）」（#399）を、同じように`S`でライブビューの画素へ縮めて使う。この条件は承認済みのprofileではなく、approvedを名乗らない。描くCは表示専用で、保存しない（5のとおり）。画面には未校正・未承認であることと、`S`が※未検証の仮定であること（#309）を出す。
   - 追記（#309、所有者の決定）: `S`の値と置き場所。D810のライブの枠640×424について、カメラごと（CAM-A・CAM-B）に実測した`S`（横と縦の倍率とずれ）を使う。AとBで値が違ったため、機種の定数にはしない。値は公開のリポジトリに書かず、開発用プレビューのbuildを作る操作PCのCMakeの値（`A0_WPD_LIVE_VIEW_MAP_A`・`A0_WPD_LIVE_VIEW_MAP_B`）としてだけ持つ。読むのはrawからライブの画素への1段（`LiveViewOfRaw`）の出どころ`LiveViewMapsFor`だけで、値の無いbuildと640×424でない枠は名目の`S`（ずれ0）を使い、その事をログに出す。Cの格子の刻み・継ぎ目の列・ぼかし幅は名目の倍率のまま。JPEGの経路は使わない。本体を替えたら測り直す。承認済みのprofile（#45）ができた時に、profileの欄へ移すかを決める。測りの合否: 4つの数で写せる事（せん断・放射・領域の残差）と各数の精度は目標の内。AとBの差とBの2回の再現は目標の外で、今は「見て使える合成を先に」の方針で入れ、保証の線としては残す。この追記は「未確認」の表示を外さない（ADR-0050、決定2の5）。
   - 追記（#351、段2の前の決まりの文の承認。ADR-0050の「所有者の要件と決定」の8）: 上の追記のうち、値の置き場所と読み手と、本体を替えた時の扱いを次のとおり改める。値は公開のリポジトリに書かず、値を測った操作PC-1の組み立ての設定（CMakeの値`A0_WPD_LIVE_VIEW_MAP_A`・`A0_WPD_LIVE_VIEW_MAP_B`）にだけ置く。組み立ての時に値を書いたファイルは、その組み立ての置き場の中に置いたまま、そのPCの外に出さず、commitしない。値の要約の札（8桁）も、値と同じく公開の場（リポジトリとIssue）に書かない。値を読んでよいのは、開発用プレビューのexeと、いつもの撮影用アプリのCamera Agent（Nikon SDKを読まない物）のexe（とその組み立ての時の検査）だけで、試験のプログラムとlibraryは読まない。Camera Agentを値ありで作る時は、横で使う開発用プレビューのexeと同じ値を入れ、ログに出る札を、実機で初めて使う前と値を変えるたびに人が見比べる。値の無いbuildは名目の`S`で描いてログにそう出し、いつもの撮影用アプリは、ADR-0050の載せる順の段2（つないだ映像・手の刻み・水準器）を有効にする変更から、画面にもそう出す。`S`が変えるのはCの画素の置き場所だけで、段を開く事・押下・撮影・「未確認」の札には効かない。値そのものはログ・画面・パイプに出さない。値の入ったCamera Agentは操作PC-1の中だけで使い、ほかのPCには値を入れずに作った物を使う。本体を替えた時と、左右の本体を付け替えた時は、測り直して、値を入れたexeを全部作り直す（上の追記の「本体を替えたら測り直す」を含めて改める）。上の追記のそのほか（読むのは`LiveViewMapsFor`だけ、名目の`S`の決め方、Cの格子の刻み、測りの合否、「未確認」の表示を外さない事など）は変えない。
   - この開発経路は、ADR-0033の4節の評価専用の入口と同じ扱いにする。既定OFFのCMake option（今は`A0_BUILD_WPD_DUAL_PREVIEW`）を付けたビルドだけに入れ、製品の配布物に入れない。製品の合成がapprovedのprofileだけを受け付ける規則（ADR-0033の4節、ADR-0034の不変条件1）は変えない。7の「承認済みのprofileが無い間は操作者の画面にCを出さない」もそのまま効く。
3. 明るさは保存の合成に合わせる。継ぎ目に沿った窓でAとBの輝度の比を求め、行方向にならしてBに掛ける（#368と同じ計算。#396のQ1）。JPEGでは撮影ごと、Cではframeごとに比を求める。比を求めても合成の位置（写像と継ぎ目の列）は動かさない。色の補正（#46のチャンネルごとの補正）は本ADRの範囲外のまま（※未決）。どの方法でも、ライブビューのframeから自由なhomographyを推定しない。
4. 「保存される合成と同じ見た目」と言えるのは、ライブビューが撮影画像の範囲を拡縮と平行移動だけで写していることを確かめた後とする。確かめ方は、ライセンス下の資料を読む（リポジトリには要旨だけを書く）、実機でシャッターを切らずに測る、pilotで原画像と比べる、の3段。確かめられなければCを出さない。拡大表示中など、撮影範囲の全体を写していないframeでは描かない。
   - 追記（#309、所有者の決定）: 確かめ方の3段目（pilotで原画像と比べる）として、開発用プレビューの両台撮影の時に、PCが持っている最後のライブの1コマ（A・B）を、その撮影の非公開の記録の置き場に保存する（既定OFFのCMake option `A0_BUILD_WPD_LIVE_FRAME_RECORD`）。カメラへの命令は増やさない。保存したコマは`S`の測定だけに使い、原画像・合成・推定・位置・profileの入力にしない。測り方は、カメラごとに、ライブの1コマと同じ撮影の原画像を製品の画素の約束（rawの画素の番号 × 倍率 ＋ ずれ）で縮めて区画ごとに比べ、横と縦の倍率とずれの4つの数を求める。4つの数で写せない残り（回転・ゆがみ）が線を越えたら、拡縮と平行移動だけで写すとは言わない。
5. Cは表示専用とする。保存しない。画素をログ・journalに書かない。撮影、保存の合成、書き出し、補正の推定、profileの選択の入力にしない。Cの画像は、保存と書き出しのAPIが受け付けない型で持つ。
6. A・Bのカメラごとの表示は技術担当者向けに残す。操作者の通常の画面はCだけで、CAM-A・CAM-Bの名前を出さない。技術担当者向けの表示を置く場所（保守画面か、表示の切り替えか）は`docs/OPERATOR_UI_SPEC.md`の改定で決める（※未決）。
   - 追記（#351、段2の前の決まりの文の承認）: いつもの撮影用アプリでは、表示の切り替えに決めた（ADR-0050の「範囲外と未決」の追記）。
7. 承認済みのprofileが無い間は、操作者の画面にCを出さず、出せない理由を表示する。draftのprofileでCを描くことは、AGENTS.md（承認済みの固定rig profileを使う）、ADR-0033の4節、ADR-0034の不変条件1に反するため、本ADRでは認めない。#306の依存の順序5にある「開発用の画面で下書きのCを所有者に見せる」は、ADR-0033の4節の評価専用の入口の範囲で行い、製品の配布物に入れない（※この読み方は所有者の確認事項）。
8. 片側のframeが全く無い時は描かない。片側が最終frameの静止画のまま描くCの扱い（B案が成り立つまで、ADR-0035の形のframeで描く場合）は`HG-0011`に含める。画面に「同時」「同期」と書かず、2台のframeの時刻が違うことを常設の注記で伝える。
9. 計算は、保存の合成と同じC++を小さなDLLにしてWPFから呼ぶ案を採る（#306の技術の道筋）。1枚35〜65 ms、20 MB未満の見込み（※推定。実装の前に操作PC-1で計測する）。描画はUIスレッドの外で行い、最新のframeだけを描く。
10. 継ぎ目は縦にまっすぐな1本で、出力の画素の1列に置く（#396のQ4の最後の決定）。行ごとに曲がる道筋は使わない。列は写像と一緒に固定の条件（開発経路では固定の合成条件#399。製品経路で承認済みのprofileに持たせるかは#45の時に決める）に持たせ、すべての撮影とframeで同じ列を使う。列を動かすのは人だけで、Cの画面で継ぎ目の線をドラッグし、帯の余裕の内側で左右に動かす。「この列で固定」を押した時だけ、固定の合成条件の新しい改訂として保存し、以後のJPEGとCの両方に使う。開発経路の初期値は帯の中央（※仮）。使った列とその出どころは報告に記録し、検品の時に一目で分かるように示す。CとJPEGは、列を入力に取る同じ合成の関数（#398）を通り、Cの列は原寸の列を`S`で縮めたもの（保存するのは原寸の列を丸めた値）。操作と保存の細部は[設計](design/fixed-composite.md)の5節（#403）。
    - 人が動かした列の保存は、5（Cを補正の推定やprofileの入力にしない）に当たらない（C1、2026-11-04）。列はライブビューの画素から推定した値ではなく、人の操作で決めた値だから。Cの画素は保存せず、保存するのは列の値だけ。
    - 写像と列は撮影やframeの内容で動かさない。例外はADR-0037の決定6で、書き出すJPEGだけ、左右の倍率の差が上限以内なら撮影ごとに倍率を当てる。Cは撮影の前に倍率を知らないので、固定の写像のまま描く。CとJPEGの幾何の違いは、`S`の縮尺を除くと、上限以内の倍率の差だけになる。

追記（2026-11-19、ADR-0046・Issue #437）: 決定1の5と、10の2つ目の副項（写像を撮影やframeの内容で動かさない）は、ADR-0046で改定（Accepted、2026-11-19）。開発用プレビューの固定の合成条件v3に限り、Cは確定した位置（CAM-Aに対するCAM-Bの姿勢と紙面。層2を含まない）を1つ持ち、その位置はCの推定（決めた3つの時だけ）、人の手の押下（条件の範囲の内だけ）、撮影の結果、条件の変化でだけ変わる。両台撮影のJPEGは、原寸の推定が当たる時はその推定で、当たらない時と手で直した時はこの位置で作る。Cの画像は今までどおり保存せず、合成の入力にしない。位置は窓の中だけで持ち、固定の合成条件とprofileには人が明示して保存した時だけ書く。本文の書き換えは後の変更で行い、それまでは本追記とADR-0046が優先する。

追記（ADR-0046の改定案・Issue #437・#351）: 上の追記のうち、Cの位置が「撮影の結果」で変わる事と、両台撮影のJPEGを「原寸の推定が当たる時はその推定で」作る事は、ADR-0046の改定案（Accepted）で改める。窓から位置を渡された両台撮影のJPEGは、原寸の推定によらずこの位置で作り（条件の位置のままなら条件の位置）、撮影はこの位置を変えない。原寸の推定は、この位置との差を測るだけ。改定案の状態はADR-0046の「ADR-0046の改定案」の節に書く。

追記（ADR-0046の改定案2・Issue #437）: 上の追記の「撮影はこの位置を変えない」と「原寸の推定は、この位置との差を測るだけ」は、ADR-0046の改定案2（Accepted、※未実装）で改める。位置の出どころに、撮影の写真からの直し（`after-capture`）が加わる。直すのは改定案2の条件がすべてそろった時だけで、Cは表示専用のまま、Cの画素は保存せず、撮影・保存の合成の入力にしない（決定1の5は変えない）。

追記（ADR-0050・Issue #351）: 決定1の1・4・7・9はADR-0050で改定（Accepted、#351）。いつもの撮影用アプリでは、承認済みのprofileが無い間も、固定の合成条件で描いたCを「未確認」と数付きで出してよい（1・7。条件はADR-0050の決定4）。確かめる前は「保存される合成と同じ見た目」と言わず、「未確認」と出して表示する（4）。計算はSDKを使わないCamera Agentの中で行い、WPFは表示と操作の受け渡しだけを行う（9。DLLをWPFから呼ぶ案は採らない）。Cは表示専用のまま（5）。本文の書き換えはADR-0050の段ごとの変更で行い、それまでは本追記とADR-0050が優先する。

### 決定2: B案 — WPD経由のライブビュー3命令の例外（Accepted、改訂案のとおり、#351）

保留（2026-11-04、#396）: 所有者は元の決定2を承認していない。前提条件の3（Nikon SDK使用許諾の読み直し）が済んでいなかったため。

追記（ADR-0038・Issue #416）: 下の2の「カメラの設定を書き換える命令…も禁止のまま」は変えない。ADR-0038（Accepted）のCAM-Bへの露出の5項目の書き込みは、標準のPTPのSetDevicePropValue（`0x1016`）を専用のgateで送るもので、vendor operationではなく、ライブビューの例外を広げない。ADR-0038の例外はADR-0038だけで扱う。

改訂案: 所有者の決定（#326・#351）「本番でもWPDを使ってよい」に合わせて、下の本文を書き直した。改訂案が承認されるまでは、改定の対象（ADR-0016・0017・0020・0028・0031・0035、`CON-003`、`FR-CAP-005`、`FR-LV-003`など）の今の文面が効く。開発用プレビューのWPD二台同時ライブビュー（#328〜#331）は、決定2が保留の間に、AGENTS.mdの所有者の指示（開発用に限ったWPD二台同時ライブビュー）で実装・実機確認されたもので（#351の表）、改訂案の承認はその経路の受入を変えない。いつもの撮影用アプリ（OperatorShell）に何をどの順で載せるかはADR-0050で決め、本決定はライブビューの命令の例外だけを扱う。

承認（#351）: 所有者は、改訂案を決定にしてよいと答えた（ADR-0050の「所有者の要件と決定」の5）。下の本文が決定2として効く。製品の経路で使い始めるのは、1-aのgateとchannel、それを通して送るCamera Agent（パイプと組み立てを含む）が、securityのレビュー（実装を読みHIGH 0）を通った後（ADR-0050の段1）。それまでは、製品の経路は今の形（ADR-0035のSDKで選んだ1台）のまま。段の変更が有効にしていない物を、ファイル・環境変数・レジストリの値・コマンドラインのoption・UIの自動操作で開けない。製品の受入（決定2の4とADR-0039）までは、WPDの経路は既定OFFのoptionで作った組み立てにだけ入る。securityのレビューの条件は、決定にした時に締める側へ足した条件で、元の改訂案には無かった。

改訂の要点（元の文 → 改訂案）:

| 項 | 元の文の要旨 | 改訂案 | 変える理由 |
|---|---|---|---|
| 1 | ライブビューの3命令（開始・画像の取得・終了）だけをWPD経由で送ってよい例外にする。対象はD810の写真ライブビュー | 3命令の例外を、開発用プレビューと製品の経路の両方に効かせる。命令は開始`0x9201`・画像の取得`0x9203`・終了`0x9202`。前提の問い合わせとしてDeviceReady `0x90C8`も同じ例外に入れる（※要確認、所有者の確認事項） | 所有者の決定「本番でもWPDを使ってよい」。元の2の「前提として別のvendor operationが要ると分かったら止めて判断を仰ぐ」に当たる。開発用の実装で、開始の前に`0x90C8`の応答を確かめている（`docs/WPD_DUAL_PREVIEW.md`） |
| 1-a（新） | なし | 製品の経路のライブは、新しい専用のgateとchannelから送る。通す物を一覧で挙げ、ほかはすべて拒否する。このchannelはカードの列挙・削除の能力を持たない | securityの確認。今の製品のWPDのtransport（`src/phase0/wpd_transport.cpp`）にはMTPの命令の許可リストが無く、同じobjectがカードの画像を消す`DeleteRecoveredObject`を持つ |
| 1-b（新） | なし | 水準器の値は、`0x9203`で受け取ったframeのheaderから読む。水準器のために命令を足さない | 水準器を製品にも載せる（ADR-0050、#440）。開発用の水準器も同じframeから読む（AGENTS.mdの#342の行） |
| 2 | 撮影とカードに触る命令（`0x9207`を含む）、設定を書き換える命令、3命令以外のvendor operationは禁止のまま | 残す。WPD経由の撮影と設定の書き込みは本決定に含めない。製品の経路のWPD経由の撮影はADR-0039、カメラの設定の書き込みはADR-0038・0041。AFと近遠の微調整は2-aに従う。AF枠の移動`0x9205`、ライブを開いたまま撮る探り（ADR-0044）は入れない（AF枠の移動は、このgateの普通の入口では入れないまま。撮影用アプリの専用の入口は、決定2の2の追記とADR-0050の「所有者の要件と決定」の15）。追記（#426、2026-12-28）: 探りは入れないまま。撮影用アプリの借りる撮影は、ADR-0050の「所有者の要件と決定」の28のとおり、既定OFFのoptionの版だけに入れる | 所有者の決定は撮影も含む（#351の補足）。撮影の経路はADR-0020・0023・0024・0027・0028と`CON-003`の契約に触るので、ライブビューの例外と一緒にせずADR-0039に分ける。AFは所有者の決定（#416・#351。本体に手が届かないため）。AF枠と探りは開発用だけの指示（AGENTS.mdの#426の行、ADR-0044） |
| 3 | 前提条件は所有者による使用許諾の読み直し。済むまで実装と実機の試作に着手しない | 前提条件を「所有者が、公開のリポジトリで進めることを判断済み（#326）」に置き換える。実装の時の決まりとして、公開の資料だけを根拠にし、Nikon SDK同梱の資料を使わず、出典を固定のcommitで記録する | 所有者の決定（#326・#351）。同梱の資料を使わなければ、同梱の仕様書を使う範囲の論点には依存しない。公開は出典の記録による |
| 4 | 実機の試作の前に、対象・回数・中止の条件を別に承認する | 開発用の試作は済んだ（#328〜#331）。製品の経路の実機の受入の前に、対象・回数・中止の条件を別に承認する | 試作の段は過ぎた。製品の受入は開発用の確認と分ける（#351のR3） |
| 5 | B案のframeがSDK経由のframeと同じ範囲を写すかは試作で確かめ直す | 製品のCの比較の相手をSDK経由のframeから撮影画像に改める。WPDのframeが撮影画像の範囲を拡縮と平行移動だけで写すことを確かめる前は、製品の操作者の画面のCを「未確認」と数付きで出し、合格に数えない（ADR-0050） | 製品の経路でSDKのライブビューを使わなくなれば、比べる相手は撮影画像になる。確かめる前でも合成を出すことは所有者の回答（#351、ADR-0050） |
| 6 | 成り立たなかった場合の扱いは未決。それまではADR-0035の形 | 製品の経路の受入に通らなかった場合の扱いは未決のまま。通るまでは、製品の二台のライブビューはADR-0035の形（SDK、選んだ1台） | 変えない（※未決） |
| 7（新） | なし | 登録済みのカメラ（今はCAM-AとCAM-Bの2台）に1つずつのWPD sessionを同時に開くことを、ライブビューの間に限って認める。`FR-CAP-005`の「一つのWPD sessionだけ」を改定する | 2台とも動く映像には2つのWPD sessionが要る。#326の残作業にも「`FR-CAP-005`のWPD session上限を改定する」とある |
| 8（新） | なし | 製品の経路の各部（ライブ、撮影、合成）は別々の変更で入れる。合成は正式な校正の前でも「未確認」と数付きで出してよい。#385のゲートの線は変えない（ADR-0050） | 元の案は「合成をつなぐのは#385・#417の品質の後」。所有者の回答（#351）で置き換わる案 |

1. vendor operationのうち、D810の写真ライブビューの3命令（開始`0x9201`・画像の取得`0x9203`・終了`0x9202`）を、WPD経由で送ってよい例外にする。前提の問い合わせとしてDeviceReady `0x90C8`（データ相なし・引数なし）も同じ例外に含める（※要確認、所有者の確認事項）。例外は開発用プレビューと製品の経路の両方に効く。製品の経路で使ってよいのは、本決定の承認の後に、1-aのgateとchannelを作り、そのgateとchannel、それを通して送るCamera Agent（パイプと組み立てを含む）がsecurityのレビュー（実装を読みHIGH 0）を通ってから（#351で決定にした時に足した条件）。
   - 1-a（製品のライブのgateとchannel）: 製品の経路のライブは、新しい専用のgateとchannelだけから送る。今の製品のWPDのtransport（`src/phase0/wpd_transport.cpp`）には足さない。このtransportにはMTPの命令の許可リストが無く（`SendCommand`はvendor opcodeの問い合わせと標準の撮影命令の2か所だけ）、同じobjectがカードの画像を消す`DeleteRecoveredObject`（cleanup tokenの持ち主が`Content()->Delete`で消す）を持つため。gateが通すのは次の物だけで、ほかはすべて送る前に拒否する。
     - 上の4命令（`0x9201`・`0x9203`・`0x9202`・`0x90C8`）。引数の数と値、命令の種類（データ相なし／読み取り）をoperationごとに固定し、32 bit全体で比べる。
     - `0x1015`のうち、一覧で名前を挙げたcodeだけ。開発用のライブのgateは11個のcodeを読む（`src/phase0/include/a0/phase0/experimental/d810_preview.hpp`の`D810PreviewPropertyBytes`）。製品で読むcodeの値の一覧は別のIssueで決める。「別のIssueで決める」のはこの一覧だけで、一覧に無いcodeは拒否する。
     - 自分の転送のREAD_DATAとEND。gateがbeginの応答から持つ自分のcontextだけを通す（開発用のgateはcontextを見ずに通している。`d810_preview.hpp`の`AllowedD810PreviewRequest`）。
     - 2-aのAFと近遠の微調整は、このgateで選択した登録カメラと押下の操作を照合し、1回分の許可を消費して通す。
     - 拒否する物の例: `0x1016`、WITH_DATA_TO_WRITE、WRITE_DATA、`0x90C0`（ADR-0044の探りのように、ライブのsessionから撮る送り方を含む）、`0x9205`（このgateの普通の入口では拒む。撮影用アプリのAF枠の移動は、決定2の2の追記の専用の入口だけが通す）、`0x9207`、`0x90C2`、`0x90CB`、2-aの条件の外の`0x90C1`と`0x9204`。
     - 追記（#426、2026-12-28）: ライブのgateは、これからも`0x90C0`を拒む。借りる撮影は、ライブの担当が待っている間に、同じsessionへ撮影のgate（ADR-0039決定2）を通して送る。ライブのgateを広げた物ではない。
     - このchannelは、カードの列挙・削除・objectの作成・propertyの書き込みを構造上呼べない作りにする。identityの読み取りのほかに、WPDのContent・Properties・ResourcesのAPIを使わない。cleanup tokenを持たない。
     - カメラはカメラの一覧（登録済みのalias）から扱い、gate・channel・記録の欄に台数を2に固定した書き方や、位置入りの名前を増やさない（ADR-0045）。
   - 1-b（水準器）: 製品の画面の水準器の値は、1-aの`0x9203`で受け取ったframeのheaderから、映像と同じframeに結び付けて読む。水準器のために命令もpropertyの読み取りも足さない。読み方と見せ方（向きと「今は平行」）は#440の決まりに従い、開発用と製品で同じ部品を使う（ADR-0050）。
2. 撮影とカードに触る命令（`0x9207`を含む）は引き続き禁止する。カメラの設定を書き換える命令と、上の4つと2-aのピント合わせ以外のvendor operationも、本決定では禁止のまま。開発用プレビューで使っている命令のうち、no-AFの撮影（`0x90C0`）を製品の経路に入れるかはADR-0039で扱う。近遠の微調整は2-aの条件で送る。AF枠の移動（`0x9205`）は開発用に限る。ライブを開いたまま撮る探り（ADR-0044）は製品の経路に入れない。カメラの設定の書き込みはADR-0038・0041で扱い、本決定の例外を広げない。上の4つとAFの前提として、設定の書き込みや別のvendor operationが要ると分かった場合は、例外を広げずにそこで止め、改めて判断を仰ぐ。
   - 追記（#426、2026-12-28。ADR-0050の「所有者の要件と決定」の28）: 「製品の経路に入れない」は、開発用の探りの事に限る。撮影用アプリのCamera Agentは、既定OFFのoptionを入れた版だけ、借りる撮影をしてよい。`0x9207`・AF枠の移動・設定の書き込みを撮影の中で送らない事は変えない。
   - 2-a（AFと近遠の微調整、#351）: 製品のライブのgateに案1を採る。人が選んだ登録カメラで、1回の押下につき1回だけ許可する。AFは `0x90C1` に引数なし。近遠の微調整は `0x9204` に、固定の方向（近1・遠2）と刻み10をUINT32で与える。撮影はADR-0039のAFなしのまま。
     - カメラごとに操作を直列化し、撮影中、設定書き込み中、前の操作が残る時には受け付けない。転送中は送らない。対象の映像の転送中に押された時は、受付の中で待たずに、そのフレームの終わりを待つ予約として1件だけ受ける。待つ間も操作が残る物として扱い、撮影・記録先の準備・2度目の押下は受け付けない。そのフレームが正しく終わり、そのフレームのENDを押下から0.3秒以内に確かめた時だけ、直後のフレームの間に送る。転送の失敗・停止・終了の時と、ENDを確かめたのが押下から0.3秒より後の時は、予約を捨てて駆動せず、次のフレームへ持ち越さない。転送中の押下を断らずにそのフレームの後で送る点は開発用の画面に合わせた（#351の所有者の回答）。送ってよい範囲は製品の方が狭い。開発用の画面には0.3秒で捨てる決まりが無く、期限の10秒も実行の開始から数える。製品はENDを確かめたのが押下から0.3秒より後なら捨て、期限の10秒を押下から数える。転送が終了した対象カメラのworkerで、DeviceReadyとフォーカスモード `0xD061` を確認する。MF・読み取れない値・対象外のモードでは駆動しない。微調整はAF-Sでだけ行う。
     - 送信直前に許可を使い切る。停止・期限・拒否で許可を破棄し、自動での実行・再送・設定書き込みを行わない。反対側の映像は続ける。応答後にDeviceReadyを確認し、OutOfFocusは成功としない。完了は光学的な合焦を保証しない。結果不明時は両方のライブを止める。
     - 操作の期限は押下から10秒、同期呼び出しには12秒で中止を要求する。本体とレンズの切り替えは操作者が行う。
     - 製品で操作を有効にする前に、このgateの安全のレビューでHIGHが残っていないこと、開発用・製品の共通処理の一致試験が通ったことを確認する。実機での操作には別途の開始の合図が要る。
   - 追記（#442、2026-12-10の所有者の決定。ADR-0050の「所有者の要件と決定」の15）: 上の「AF枠の移動（`0x9205`）は開発用に限る」は、所有者が改めた。撮影用アプリでは、既定OFFのoptionで作った版の時だけ、AF枠の移動を製品のライブのgateの専用の入口から送る（`AGENTS.md`の#426の項と、ADR-0050の項の(f)）。2-aの「人が選んだ登録カメラで、1回の押下につき1回だけ許可する」には例外を1つ足す。つないだ映像の上の1回のクリックは、各カメラに多くて1回の枠の移動を許し、ダブルクリックの2回目は、枠が置けたと本体が答えたカメラごとに多くて1回のAFを許す。カメラごとに操作を直列化する事、撮影中・設定の書き込み中・前の操作が残る時に受けない事、MFでは送らない事、送り直さない事、完了が分からない時に両方のライブを止める事は、2-aのまま。撮影はADR-0039のAFなしのままで、AFと撮影を1つの操作にまとめない（ADR-0039の3）。このうち「ダブルクリックの2回目は…AFを許す」の部分は、16（#444）で取り下げた（下の追記2）。
   - 追記2（#444、2026-12-10の所有者の決定。ADR-0050の「所有者の要件と決定」の16）: 上の追記のダブルクリックの2回目のAFは取り下げた。ダブルクリックの2回目以降は何も送らない。2-aの「人が選んだ登録カメラで、1回の押下につき1回だけ許可する」の例外に、撮影準備の画面のCtrl+Fを足す。Ctrl+Fの1回の押下は、登録した各カメラに、その本体のAF枠がある所で多くて1回のAFを許す。WPFはそれを左のカメラ（CAM-A）のAFの押下1回と右のカメラ（CAM-B）のAFの押下1回として順に渡し、Camera Agentはそれぞれを2-aのAFボタンの押下と同じに判定し、送る直前にその台の許可を使い切る。2台目は、1台目の後の最初の状態の読みで、1秒以内で、AFの押下の条件が成り立ったままの時だけ渡し、そうでない時は捨てて、ためない・やり直さない。片方が断られても、もう片方のAFは続ける。直列化・受けない時・MFで送らない事・送り直さない事・完了が分からない時に両方のライブを止める事は、2-aのまま。撮影用アプリの2台の道ではフォーカスの欄を出さないので、近遠の微調整を押す入口は、所有者が改めて求めるまでその道には無い。
3. 前提条件: 所有者が、公開のリポジトリで進めることを判断済み（#326）。実装・試験・文書の決まりは次のとおり（#326・#351の所有者の決定）。
   - (a) 命令・イベント・プロパティの番号と意味、送る順序・期限・応答の扱いなどの手順は、公開の資料（固定commitのlibgphoto2・digiCamControl、MicrosoftのWPDの資料）に同じ番号・意味・手順が載っている物だけを使う。公開の資料に見つからない物と、別の製造者の同じ番号と取り違えうる物は入れない。
   - (b) Nikon SDK同梱の資料（MTP仕様書を含む）は、実装・試験・文書の根拠に使わない（#326の既存の約束）。
   - (c) 出典は`third_party/PTP_PROTOCOL_REFERENCES.md`に、番号・意味・手順ごとに固定のcommit（タグではなく40桁のcommit）・パス・行で記録する。記録に無い物は実装に入れない。コード、コメント、識別子名、定数の並びは写さず、資料を転載しない。
   - 同梱の資料を使う必要が出た時は、#326の論点を先に決める。
   - 参照元のライセンスの表示は、確かめた形のまま写す。libgphoto2はリポジトリの`COPYING`がLGPL 2.1で、`ptp.h`の表示は「version 2 or any later version」（どちらの版かは文面の上であいまい）。digiCamControlはMIT（`third_party/digicamcontrol-NOTICE.txt`）。番号と意味の参照に留め、コードを写さずリンクもしない。
4. 製品の経路の実機の受入の前に、対象（機体と系列）、回数、中止の条件を別に承認する（ADR-0030・0032と同じ扱い）。開発用プレビューの実機の確認（#328〜#331）は、製品の経路の受入に数えない。本ADRの承認は実機の受入の承認を含まない。
5. 製品のCにWPD経由のframeを使ってよい。ただし、そのframeが撮影画像の範囲を拡縮と平行移動だけで写すこと（決定1の4、#309）を確かめるまでは、製品の操作者の画面のCは「未確認」と数付きで出し、合格・受入の数に入れない（ADR-0050）。確かめた後も、Cは表示専用のまま（決定1の5）。
6. WPD経由のライブビューが製品の経路の受入に通らなかった場合の扱いは決まっていない（※未決、所有者の確認事項）。通るまでは、製品の二台のライブビューはADR-0035の形（SDKで選んだ1台）のまま。
7. 登録済みのカメラ（今はCAM-AとCAM-Bの2台）に、それぞれ1つずつのWPD sessionを同時に開くことを、ライブビューの間に限って認める（`FR-CAP-005`の改定、※案）。同じカメラでSDKとWPDのsessionを重ねないこと、撮影の前にすべてのライブビューを閉じて確かめることは変えない（不変条件1・2）。開くのはoperator-session-wideのleaseの下で、登録済みのidentityと照合した後だけ。撮影のtransactionの間に2つのWPD sessionを開くこと（開発用の#389の形）はADR-0039で扱い、本決定の7には含めない。
   - 追記（#426、2026-12-28。ADR-0050の「所有者の要件と決定」の28）: 借りる撮影では、撮影の前に閉じず、ライブのsessionをそのまま撮影に使い、撮影の後に閉じて確かめる。sessionの数は増えない（1台に1つのまま）。SDKとWPDのsessionを重ねない事は変えない。
   - 追記（#460・#462、2026-12-16の所有者の決定。ADR-0050の「所有者の要件と決定」の25）: 上の「登録済みのidentityと照合した後だけ」に、例外を1つ置く。撮影用アプリのライブを始める時の探しは、バスの上のD810を1台につき1回、読み取りだけで開いて身元を読み、その後で登録と照合する。照合の前に開くのは、この1回だけ。身元が登録の2つのどちらとも違うD810（ほかのプログラムが使っているカメラなど）は探しの結果に入れず、そのライブの間は開き直さず、ほかに何も送らず、カメラの枠も作らない。登録の本体でも、つながっていない・開けなかった・身元が読めなかったか空だった・閉じを確かめられなかった本体は「いない本体」とし、そのライブの間は開き直さず、何も送らない。この探しは、そのライブを始める押下（人の［ライブを始める］か、結果のために残した1回を［撮り直す］が送る時）ごとに1回だけ走り、ライブの途中では走らない。照合の後に開くsessionは、今どおり登録済みのidentityと照合した物だけ。不変条件1（同じカメラでSDKとWPDのsessionを重ねない）の文は変えない。登録に無いD810がほかのプログラムのSDKのsessionを持っている時も、この1回の読み取りの開きは今のやり方のまま続ける（2026-12-17の所有者の答え。問い「ライブを始める時に、登録に無いカメラを『読むだけ』で1回だけ開く今のやり方を、そのまま続けてよいですか？」に「はい」）。不変条件1の例外は、照合の前のこの1回の読み取りの開きだけで、登録の本体と、照合の後に開くsessionには及ばない。
8. 製品の経路は、ライブ、撮影、合成を別々の変更で入れる。合成は、正式な校正（承認済みのprofile）の前でも「未確認」と数付きで操作者の画面に出してよい（ADR-0050）。#385のゲートの線と、書き出しの止め（ADR-0037の不変条件9）は変えない。WPD経由の撮影を製品の経路に入れることは、本決定ではなくADR-0039（Proposed）で決める。ADR-0039はADR-0020・0023・0027・0028と`CON-003`の改定を伴う。

決定2の改訂案の実機の受入（4の別の承認の後）で必ず確かめる項目:

1. 製品のライブのgateが、1-aの一覧（4命令、決めた`0x1015`のcode、自分の転送のREAD_DATAとEND）と2-aのAF・微調整のほかを送らないこと（記録で0件）。
2. 2つのsessionを開閉でき、撮影の前に両方を閉じたことを確かめていること。
3. WPDのframeが、撮影画像の範囲を拡縮と平行移動だけで写すこと（5）。確かめるまでは、画面のCが「未確認」と出ていること。
4. AFと微調整: 1押下1送信で、MFの時とAF-Fで微調整を求めた時は送らずに理由が出ること。撮影・設定の書き込みの間は拒否されること。完了の応答とDeviceReadyが記録に残り、OutOfFocusが成功と出ないこと。
5. 水準器: 値を読むために、1-aの一覧の外の命令が0件であること（1-b）。

### 守る不変条件

決定1の承認（2026-11-04）で、4〜6はAcceptedとして効く。1〜3は既存のADR（0006・0028・0032・0035）の規則を写したもので、そのまま効く。1〜3のうち決定2の例外（WPD経由のライブビュー）に関わる部分は、決定2と一緒にProposedのままだった。決定2がAcceptedになった（#351）ので、その部分もAcceptedとして効く。4の「撮影ごとの」補正をさらに狭め、撮影ごとの位置・回転の補正もやめる（倍率だけは上限以内で書き出すJPEGに当てる）改定はADR-0037（Accepted、2026-11-04）にある。4の本文の書き換えは後の変更で行う。

1. SDKとWPDのsessionを同じカメラで重ねない。別々のカメラの間でSDKとWPDを同時に開いてよいかは本ADRでは決めない（※未決）。決めるまでは、ADR-0028の「WPD open中はSDK operationを行わない」をそのまま守る。
2. 撮影の前に、すべてのライブビュー（WPD経由とSDK経由）を閉じ、閉じたことを確かめる。確かめられなければ試行に数えず、撮影を始めない（ADR-0035の不変条件3、ADR-0032の1-A）。
   - 追記（#426、2026-12-28。ADR-0050の「所有者の要件と決定」の28）: 例外は、既定OFFのoptionを入れたCamera Agentの借りる撮影だけ。この時は、撮影の前に「全部のライブの担当が止まって待っている事」と「`0xD1A2`が1である事」を確かめ、撮影の後に全部を閉じて、閉じた事を確かめる。確かめられなければ、今までと同じくライブも撮影も始められない状態にする（閉じて撮る撮り方にも替えない。アプリを閉じて開き直すまで続く）。借りられずに閉じて撮る時と、SDKを使う経路（ADR-0035・ADR-0032）は、上の文のまま。
3. no retry。ライブビューの失敗で自動の開き直しをしない。原本を保持する（ADR-0006・0018・0020）。
4. 撮影ごとのhomographyの推定はしない（ADR-0021を維持）。Cでもframeごとに推定しない。profileを実行時に変更・学習しない。
5. ライブビューのframeとCを保存・公開しない。例外は所有者が認めたpilotの間の記録だけで、操作PC-1の中に限り、公開リポジトリとIssueに載せない。この記録を有効にする手段（既定OFFの開発用の設定など）とholdoutに使わないことは、承認後にNFR-SEC-001の改定とあわせて決める（※案）。
6. 画面に「同時」「同期」と書かない。シャッターの同期を保証しない（`CON-002`）。

決定2の改訂案との関係（Accepted、#351）: 不変条件1〜3は改訂案でも文面を変えない。1の「同じカメラでSDKとWPDのsessionを重ねない」は、製品の経路をWPDだけで組んでも、SDKを使う経路（ADR-0025・0028・0035）が残る間はそのまま効く。登録済みのカメラに1つずつのWPD sessionを同時に開くことは決定2の7で扱い、SDKとWPDの重なりの規則とは別にする。「別々のカメラの間でSDKとWPDを同時に開いてよいか」は改訂案でも決めない（※未決）。決まるまでは、別々のカメラの間でも重ねない（AGENTS.mdの「Never overlap SDK and WPD sessions」）。`SingleCamera`と`DualCamera`を切り替える時は、片方のsessionがすべて閉じたのを確かめてから、もう片方を開く。

### 決定2の改訂案で影響する対象

改訂案がProposedの間は、どの対象にも追記を置かない（※案）。承認の時に、下の表の対象に「ADR-0036決定2で改定」の追記を置き、本文の書き換えは後の変更で行う。下の「改定の対象と、承認後の差し替えの案」の表の決定2の行（ADR-0016・0017・0020・0028、`CON-003`）は、改訂案でも方向を変えない（ライブビューの命令だけを例外とし、`0x9207`の禁止は残す）。改訂案で足す・変えるのは次の対象。

追記（#351の承認）: 決定2はAcceptedになった。下の表の対象のうち、`FR-CAP-005`・`FR-LV-001`・`FR-LV-003`・`FR-UI-003`・PRODUCT_REQUIREMENTSの「二台同時Live Viewは、ADR-0031のSDK capability・安全性gateを満たすまで有効化しない」の行と対象外の「vendor operation（`0x9207`を含む）の実装・送信」の行、`docs/OPERATOR_UI_SPEC.md`のステージと「常時禁止」には「ADR-0036決定2で改定」の追記を置いた。AGENTS.mdは、ADR-0050の項が製品の経路のライブを名指している。ほかの対象（ADR-0031・ADR-0035・`docs/D810_PC_CONTROL_CAPABILITIES.md`・受入の範囲・`HG-0010`・ADR-0033の6節と`docs/OPERATOR_GUIDE.md`・`docs/WPD_PREVIEW_FOCUS.md`）への追記と、全部の対象の本文の書き換えは、段1の変更で行う。それまでは、製品の経路について各対象の今の文面が効く。

| 対象 | 今の文面の要旨 | 改訂案での改定の方向 |
|---|---|---|
| ADR-0031の実装前gate（1）と凍結の追記 | ライセンス下のSDK資料が二つの独立session／sourceによる同時Live Viewを許可すること。2プロセス×2 moduleのPoCは凍結 | 二台とも動く映像の実現方式をWPD（決定2）にし、gate（1）を「公開の資料だけを根拠にする」（決定2の3）に置き換える。SDKを2つ読み込む案の凍結はそのまま |
| ADR-0035の範囲外 | 二台とも動く映像、vendor operation | 決定2の承認で、WPD経由のライブビューの命令に限って範囲に入る。製品の受入までは本文の形 |
| `FR-CAP-005` | 同時に一つのWPD sessionだけを開く | ライブビューの間に限り、登録済みのカメラに1つずつのWPD sessionを認める（決定2の7） |
| `FR-LV-003` | SDK vendor documentationと実機PoCで二つの独立したsource/capture session | 実現方式をWPDにし、SDK資料の条件を外す |
| `FR-UI-003`、PRODUCT_REQUIREMENTSの「二台同時Live Viewは、ADR-0031のSDK capability・安全性gateを満たすまで有効化しない」の行 | SDKのgateが未達の間は二台同時を見せない | gateを決定2の受入（決定2の4）に置き換える |
| `docs/D810_PC_CONTROL_CAPABILITIES.md`の「二台同時Live View」の行 | 将来目標・ADR-0031のSDK capabilityの技術gate待ち | 開発用プレビューは実装・実機確認済み（#328〜#331）、製品は決定2の受入待ち |
| AGENTS.md（開発用のWPD二台同時ライブビューの文、`Never send vendor operation 0x9207 ...`の文） | 開発用に限る | 製品の経路でもライブビューの4つの命令を許す文を足す。文の案はADR-0050の「AGENTS.mdに入れる文」（確認点C4のとおり、今のAGENTS.mdに合わせて作り直した） |
| 受入の範囲（ADR-0030・0032、#227） | 製品の二台の受入はSDK撮影・WPD回収の経路 | WPD経由のライブビューの製品の受入を新しい系列として別に承認する（決定2の4）。開発用の確認と既存の系列には数えない |
| `HG-0010` | 二台とも動くライブビューをMVPに含めるか、実現方式 | 実現方式はWPD（所有者の決定、#326・#351）と記録する。MVPに含めるかは※要確認 |
| `FR-LV-001` | 「Nikon SDK経由の対話的Live View開始、継続frame取得、停止」 | 受入の後に製品のライブをWPDへ移すなら、実現方式の文をWPD（本決定）に直す。受入までは本文のまま |
| ADR-0033の6節、`docs/OPERATOR_GUIDE.md` の「カードとピントの用意」 | 通常の撮影は2台ともMF | 2-aの操作を使う時は対象の本体とレンズを手でAFに切り替える。アプリはモードを読み、AFモードを設定する命令は送らない |
| `docs/PRODUCT_REQUIREMENTS.md`の対象外の「自動露出、オートISO、AFを使った撮影」 | AFを使った撮影は対象外 | 撮影はno-AFのまま（ADR-0039）なので「AFを使った撮影」は対象外のまま。撮影の前に別の操作として送るAF（2-a）を対象に足す（※読み方、所有者の承認の点） |
| `docs/WPD_PREVIEW_FOCUS.md` | 開発用のAF・微調整 | 製品のAFと微調整は2-aの範囲を使う。開発用のAF枠移動はこの範囲に含めない。撮影用アプリのAF枠の移動（カメラごと・つないだ映像・ダブルクリックのAF。#442）は、ADR-0050の「所有者の要件と決定」の15に従い、同じ文書の別の節に書く。ダブルクリックのAFは16（#444）で取り下げ、AF枠の位置でのAFはCtrl+Fで行う |
| `docs/OPERATOR_UI_SPEC.md`の「フォーカス操作」「常時禁止」 | 実機のフォーカス操作は承認まで無効。vendor operationは`0x9207`を含め禁止 | 2-aの安全レビューと一致試験を満たした版で、ライブ中のAFと近遠の微調整を有効にする |

承認後に確かめる対象にADR-0022の「承認済み実機撮影入口は…に限定する」（`docs/DECISIONS.md`のADR-0022の決定）を足す。製品のCamera AgentのWPDの撮影の入口にも及ぶかを確かめる（※要確認。撮影の入口はADR-0039）。

改訂案で変えないもの: ADR-0020の`0x9207`とspoolの規則、ADR-0023・0024の製品のSingleCameraの契約、ADR-0027・0028のCaptureRecoveryOnlyの経路（製品の経路のWPD経由の撮影はADR-0039、決定2の8）、`CON-004`（Nikon SDKを同梱しない）。

### 改定の対象と、承認後の差し替えの案

本ADRがProposedの間は、各対象に「ADR-0036で改定（Proposed）」の追記だけを置き、本文は変えない。承認後に次の方向で本文を書き換える。

2026-11-04（#396・#397）: 決定1の承認を受け、決定1に関わる行を「決定1承認により改定」とした。この変更では各対象の本文を書き換えず、既存の「ADR-0036で改定（Proposed）」の追記の後ろに「決定1で改定（Accepted）」の追記を足した。本文の書き換えは、技術担当者向けの表示の置き場所（決定1の6、※未決）と`.autodev`の要件の正規化をあわせて行う時に回す（承認後の作業）。決定2に関わる行と部分はProposedのまま。

| 対象 | 今の文面の要旨 | 承認後の改定の方向 | 扱い（2026-11-04） |
|---|---|---|---|
| ADR-0016 | vendor operationは送らない | ライブビューの3命令だけを例外とし、`0x9207`の禁止は残す | 決定2。Proposedのまま |
| ADR-0017（Superseded） | vendor operationを実装・送信しない | 同上。hybridの経路の判断は変えない | 決定2。Proposedのまま |
| ADR-0020 | `0x9207`を含むvendor operationを禁止 | ライブビューの3命令だけを例外とする。spoolの規則は変えない | 決定2。Proposedのまま |
| ADR-0028 | WPD open中はSDK operationを行わない。vendor operation禁止 | ライブビューの3命令の例外を足す。別カメラ間の重なりは不変条件1のとおり未決 | 決定2。Proposedのまま |
| ADR-0031 | 最終の操作者の画面は二pane。合成済みと表示しない。リアルタイム合成は範囲外 | 最終の操作者の画面をCにし、二paneは技術担当者向けへ移す。「保存した合成と表示しない」「同期と表示しない」は残す | 決定1承認により改定（Accepted）。追記を更新、本文は未改定 |
| ADR-0035 | 主画面はA・Bの固定配置。previewを合成の入力にしない（不変条件6） | 主画面をCにし、A・Bは技術担当者向けへ。不変条件6を「保存の合成の入力にしない」に絞る | 決定1承認により改定（Accepted）。範囲外の「二台とも動く映像」「vendor operation」は決定2でProposedのまま。追記を更新、本文は未改定 |
| `FR-LV-001` | プレビュー画像を合成入力に使用しない | 対象を「保存する合成の入力」に絞り、表示専用のCを除く | 決定1承認により改定（Accepted）。追記を更新、本文は未改定 |
| `FR-LV-003` | 実現方式は未決 | B案を今のスコープとし（所有者の決定）、操作者の画面はCにする | 操作者の画面をCにする部分は決定1承認により改定（Accepted）。B案の部分は決定2でProposedのまま。追記を更新 |
| `FR-LV-004` | 当面の形（選んだ側がLive、反対側は静止画） | B案が成り立つまでのCのframeの出どころとして残す。自動の交互表示はしないを維持 | Cのframeの出どころとして残す部分は決定1（8）に当たりAccepted。B案が成り立つかは決定2でProposedのまま。追記を更新 |
| `CON-003` | vendor operation（`0x9207`を含む）は禁止 | ライブビューの3命令だけを例外とする | 決定2。Proposedのまま |
| `docs/OPERATOR_UI_SPEC.md` | ステージ、実機の二台構成のステージ、常時禁止 | 主画面をC、A・Bを技術担当者向けにする。半分を「左側／右側」など位置の言葉で呼び、古い半分は画素を変えない重ね表示で示す | 主画面をCにし合成入力を「保存する合成の入力」に絞る部分は決定1承認により改定（Accepted）。vendor operationの部分は決定2でProposedのまま。追記を更新、本文は未改定 |
| AGENTS.md | 下の2文 | 下の差し替えの案（承認後に人が変える） | 下の注記のとおり、今のAGENTS.mdに1文目は無い。案は作り直しが要る（人が書き換える） |
| `HG-0011` | 静止画が古い時の扱い | 片側が静止画のCを含める | 決定1（8）に当たる。問いの更新は未着手 |

追記（#351の承認）: 決定2はAcceptedになった。上の表の「決定2。Proposedのまま」の行（ADR-0016・0017・0020・0028、`CON-003`）と、ほかの行の「決定2でProposedのまま」「決定2で保留」の部分は、「決定2で改定（Accepted、#351）。本文は段1の変更で書き換える」と読む。表の「扱い」の列はその時点の記録なので書き換えない。AGENTS.mdの行の差し替えの案（下の2文）は使わない。製品の経路のライブとvendor operationの例外の文は、AGENTS.mdのADR-0050の項に置き換わった（確認点C4のとおり、今のAGENTS.mdに合わせて作り直した）。

承認後に確かめる対象（本ADRでは追記を置かない）: `FR-UI-003`、`NFR-SEC-001`（pilotの記録）、PRODUCT_REQUIREMENTSの「MVP対象外」のLive Viewプレビューの行、`.autodev/requirements/normalized.json`、`HG-0010`、`docs/HARDWARE_CAMERA_AGENT_DUAL_BOUND_LIVE_VIEW_V1.md`（全体を写すframeかを示す欄）。

AGENTS.mdの差し替えの案（承認までは今の文言が効く）:

- 今: `One selected-camera Live View is in MVP; simultaneous two-camera Live View, preview-as-original/preview-as-stitch-input, RAW/NEF, GPU acceleration, and hardware shutter synchronization are deferred.`
- 案: `One selected-camera Live View is in MVP. A display-only composite Live View may render Live View frames through an approved rig profile only (ADR-0036); it is never saved and never used as an original, stitch input, correction estimate, or profile input. Two-camera Live View through the WPD Live View exception follows ADR-0036. Preview-as-original/preview-as-stitch-input, RAW/NEF, GPU acceleration, and hardware shutter synchronization are deferred.`
- 今: ``Never send vendor operation `0x9207` or retry the transaction.``
- 案: ``The only permitted vendor operations are the three Live View operations (start, get frame, end) over WPD under ADR-0036. Never send any capture- or card-related vendor operation, including `0x9207`, and never retry the transaction.``

注記（2026-11-04、#397）: 1文目の「今」の文（`One selected-camera Live View is in MVP; ...`）は、2026-11-04のAGENTS.mdには無い。開発用の二台のライブビューを認めた文（`Start with FX JPEG Fine L. The user's instruction authorizes a development-only WPD two-camera simultaneous Live View preview ...`）と、その後の開発用の指示の文に置き換わっている。2文目の`Never send vendor operation `0x9207` or retry the transaction.`は今もある。

- 1文目の案は、決定2の判断の時に、今のAGENTS.mdの文面に合わせて作り直す（確認点C4で承認、2026-11-04）。
- 決定1に関わる部分（表示専用のCを承認済みのprofileか固定の合成条件だけで描き、保存しない）は、撮影ごとの補正の文と同じ所に関わるので、ADR-0037の差し替えの案にまとめた。AGENTS.mdは人が書き換える。

### 範囲外と未決

- B案の実現性: 起票の時は実機で確かめていなかった（工数は10〜20人日の見込み、※推定、#292の机上検討）。その後、開発用プレビューで実装・実機確認された（#328〜#331、#351の表）。製品の経路では未実装・未受入。
- 承認済みのprofileの時期: #43（最終のリグ）と#42の一部の後、#45で決まる。Cが操作者の画面に出る時期はこれに依存する。
- Cに色の補正を当てる方法（#46）。明るさは決定1の3で決めた（2026-11-04）。
- `S`の値、機種の定数かprofileの欄か、2台で同じ値か。
- 技術担当者向けの表示の置き場所。
- 別々のカメラの間でSDKとWPDを同時に開いてよいか。
- B案が成り立たなかった場合の扱い。
- 本ADRの決定が`HG-0010`（二台とも動くライブビューをMVPに含めるか、実現方式）の回答に当たるか。
- HDMIの取り込みの案と、SDKを2つ読み込む案（ADR-0031の凍結）は本ADRで扱わない。

### ADR-0036で所有者に承認していただく点

1. 決定1（表示専用の合成C）の1〜9。特に、承認済みのprofileが出るまで操作者の画面にCを出さないこと（7）と、開発用の画面で下書きのCを見せる手順をADR-0033の4節の範囲で行う読み方（7）。
2. 決定2（ライブビューの3命令の例外）の1〜6。例外の範囲を3命令に限り、撮影とカードに触る命令（`0x9207`を含む）を禁止のまま残すこと。
3. B案の前提条件として、使用許諾の確認（所有者の作業）を置くこと。
4. 実機の試作の前に、対象・回数・中止の条件を別に承認する手順。
5. 守る不変条件の1〜6。特に、別カメラ間のSDKとWPDの重なりを未決のまま残し、ADR-0028の規則を守ること（1）。
6. 改定の対象の表と、AGENTS.mdの差し替えの案。
7. 未決の項目を、本ADRの承認の後に別のIssueで決めること。

回答（2026-11-04、#396）: 1は承認（2・3は#396の決定で書き直した）。2〜4は保留（決定2）。5は決定1にかかる4〜6が承認、決定2の例外に関わる部分は保留。6は決定1に関わる行が承認、AGENTS.mdは人が書き換える。7は承認の範囲の未決について同じ扱いとする（2026-11-04の確認点C3で、案のとおり承認と読んだ。※読み方）。

決定2の改訂案（#326・#351）で承認していただく点:

8. 決定2の改訂案の1〜8。特に、例外を開発用プレビューと製品の経路の両方に効かせること（1）、DeviceReady `0x90C8`を例外に含めること（1）、製品のライブを専用のgateとchannelから送り、通す物を一覧で閉じること（1-a）、水準器をframeのheaderから読み命令を足さないこと（1-b）、微調整・AF枠の移動・no-AFの撮影の命令とライブを開いたまま撮る探りを本決定では製品の経路に入れないこと（2）、前提条件を「公開の資料だけを根拠にし、Nikon SDK同梱の資料を使わない」に置き換えること（3）、正式な校正の前のCを「未確認」と数付きで出すこと（5・8、ADR-0050）。AFを製品の経路に入れることは所有者が決めた（2-a、#416・#351）。この時点で未決だった項目の採択結果は2-aに記す。
9. 登録済みのカメラに1つずつのWPD sessionを、ライブビューの間に限って同時に開く`FR-CAP-005`の改定（決定2の7）。
10. WPD経由の撮影を製品の経路に入れる判断を、本ADRではなくADR-0039にすること（決定2の8）。
11. 「決定2の改訂案で影響する対象」の表と、追記を承認の時に置く扱い。
12. 決定2の3の前提条件と、実装の時の決まり(a)〜(c)。ADR-0038・0039も同じ決まりに従う。

回答（#351）: 所有者は決定2の改訂案を決定にしてよいと答えた（ADR-0050の「所有者の要件と決定」の5）。8〜12を承認と読む。当時未決だったAFの送信口・運用・期限については、その後の決定2の2-aに従う。DeviceReady `0x90C8`を例外に含めること（決定2の1）は、この回答に含むと読む（※読み方、所有者に見せる）。製品で読む`0x1015`のcodeの一覧（1-a）は、別のIssueで決める（Issueの文面は所有者に見せてから立てる）。

### 承認後の作業

- 状態をAcceptedにし、決定日を記入する。決定1は2026-11-04に済み。決定2は#351の所有者の回答でAcceptedにした（済み）。「決定2の改訂案で影響する対象」には、その節の追記のとおり追記を置いた。製品の経路の命令の許可リスト（1-aの`0x1015`のcodeの一覧）と受入の系列は、別のIssueで決める。
- 改定の対象の本文を、表の方向で書き換える。AGENTS.mdは人が差し替える。決定1に関わる対象は、2026-11-04（#397）に追記だけを「決定1で改定（Accepted）」に更新した。本文の書き換えは残っている。
- `HG-0011`の問いにCを含めて回答を求める。`HG-0010`との関係を所有者に確かめる。
- `.autodev`の要件と計画を正規化し直す。
- `third_party/libgphoto2-NOTICE.txt`を新しく置く（リポジトリ名、commit、`COPYING`がLGPL 2.1であること、`ptp.h`の著作権の表示者、番号・意味・解析の手順の確かめにだけ使いコードを写さずリンクもしないこと）。digiCamControlの`NikonBase.cs`のほかに引くファイルにもハッシュを付ける。READMEに商標の注記を1行足す。リポジトリのライセンスが未設定であることを書く（ライセンスは所有者が決める）。

## ADR-0037: 撮影ごとの位置・回転の補正をやめ、設置ごとに固定した写像と縦一直線の継ぎ目で合成する（倍率だけは上限以内で撮影ごとに補正する）

- 状態: Accepted（2026-11-04、#396。B7は所有者の修正のとおり。倍率の上限は所有者の決定で1%から始める（実機で測った後に見直す前提）。倍率の補正の細部3点も同日に所有者が決定。明るさの比の上限値は未決）。所有者は確認点B7だけを取り上げて直したので、ほかの確認点は案のとおり承認と読んだ（※読み方）。実装は#398・#399が関数と記録まで。経路への接続（#400〜#403）は未実装。ADR-0021の決定と安全境界、ADR-0034の不変条件2、ADR-0036の不変条件4の本文の書き換えは残っており（承認後の作業）、それまでは各対象の追記が本ADRへの改定を示す。AGENTS.mdは人が書き換えるので本文を変えず、下の差し替えの案を人が反映する。
- 起票日: 2026-11-04
- 決定日: 2026-11-04（#396の所有者の回答）
- 関連: #396（所有者の決定Q1〜Q4と確認点A・B・Cの回答）、#397（本ADR）、#398（縦一直線の継ぎ目の合成関数。列を入力に取る）、#399（固定の合成条件）、#400（JPEGの経路）、#401（Cの経路）、#402（自動推定を診断と再校正の案内に）、#403（Cの画面で継ぎ目の線をドラッグして列を決め、固定の合成条件に保存する）、#385（継ぎ目のズレのゲート）、#394・WP-04（ゲートを開発経路へつなぐ前の修正と接続）、#362・#364・#365・#368、#374（平置きの校正）、#45（承認済みprofile）、#46（撮影ごとの補正）、ADR-0021・0033・0034・0036
- 設計: [固定の合成条件と縦一直線の継ぎ目による合成](design/fixed-composite.md)
- 追記（#463、ADR-0051。2026-12-28に所有者が承認）: 本ADRの「A」「B」は、合成の中では「基準（左に置いたカメラ）」「対象（右に置いたカメラ）」と読む。倍率を当てる先、継ぎ目の左右、明るさの比を掛ける先は、置き場所に従う。今の並び（CAM-Aが左）では今までと同じ。どの本体がどちらの置き場所かはADR-0051の並びで決まり、本ADRの決定は変えない。
- 背景: ADR-0021は、承認済みrig profileの固定の写像を基準にし、撮影ごとの位置・回転・倍率・露出・色の差を承認済みの上限の内側で一時的に補正すると決めた。開発経路はこれに沿って、両台撮影のたびにJPEGで相似を推定して合成の幾何に当て（#365）、継ぎ目の道筋を画像の内容で選んでいる（#368）。ライブのCは自動位置合わせv2（#364）か手動の値で描き、帯の全体を線形featherで混ぜる。このため、CとJPEGで合成点が違い、撮影ごとにも合成点が変わる。所有者は2026-11-04に、Cを書き出すJPEGに合わせ、撮影ごとに合成点（幾何と継ぎ目の位置）を変えず、幾何と継ぎ目を固定で合成すると決めた（#396）。継ぎ目の列は同じ日に2回改められ、最後の決定では、縦一直線の列を人がCの画面で決めて固定の合成条件に保存し、すべての撮影で同じ列を使う。確認点の回答（B7）で、ピントの合わせ直しと高さの違いによる倍率の差だけは、上限以内なら撮影ごとに補正することになった。撮影ごとの位置・回転の補正をやめることは、ADR-0021の決定と、ADR-0034の不変条件2（撮影ごとの補正は承認された上限の内側の相似変換に限る）の改定になる。

### ADR-0037の元になった所有者の決定（2026-11-04、#396）

- ライブのCは書き出すJPEGの合成に合わせ、見え方を同じにする。撮影ごとに合成点を変えない。幾何と継ぎ目は固定で合成する。
- Q1 明るさ: 撮影ごとに合わせてよい。継ぎ目に沿ってBに比を掛ける今の方法で、Cでも同じ計算をする。合成の位置は動かさない。
- Q2 #362: 「設置が変わったら校正をやり直して、固定の位置を更新する」と読み替える。重なりの自動推定（#364の推定器など）は、ずれの検出と再校正の案内にだけ使い、合成の位置には使わない。
- Q4 継ぎ目（同日に2回改定。下は最後の決定）: 縦にまっすぐな1本。列は基本固定で、設置ごとの固定の合成条件（#399）に持たせ、すべての撮影で同じ列を使う。撮影ごとに自動で列を選ぶことはしない。列は人が決め、Cの画面で継ぎ目の線をマウスでドラッグして、重なりの帯の余裕の内側で左右に動かす。CとJPEGは同じ列を使い、Cで動かした列がその後の撮影のJPEGに使われる。選んだ列は報告に記録し、検品の時に一目で分かるようにする。行ごとに曲がる道筋（#368のseam-cutの形）は使わない。写像（幾何）を撮影ごとに変えないことは変わらない。
  - 経緯: 最初の決定は「列は校正の時にずれが最も小さかった位置で決め、校正データに持たせる」。1回目の改定は「撮影ごとに帯の余裕の中で最も良い列を探してよい」。どちらも最後の決定で置き換わった。
- #368の内容で道筋を選ぶseam-cutと、#365の撮影ごとの相似の補正は、書き出す合成の幾何から外れる。診断とゲートの入力としては残す。
- 確認点A・B・Cの回答（2026-11-04）: B7以外は案のとおり承認。B2は二状態にする（`ready-auto-correction`を廃止）。B5は明るさの比に上限を置く（値は実機で測ってから）。C1は「人の操作で決めた列の保存はADR-0036決定1の5に当たらない」と読む。
- B7の決定: ピントは撮影のたびに合わせ直してよく、設置の時に固定する運用にはしない。ピントの合わせ直しや高さの違いで左右のカメラの写る大きさ（倍率）に差が出た時は、差が上限以内なら撮影ごとに補正する。上限を超えたら補正せず、ゲートで不合格にして「ピントか高さを確かめてください」と案内する。回転と平行移動は撮影ごとに直さない。継ぎ目の列は変えない。
- B7の上限（2026-11-04、#396）: 倍率の補正の上限は1%で始める。左右の倍率の差が1%以内なら撮影ごとに補正し、超えたら補正せずゲートで不合格にして案内する。値は実機で測った後に見直す。
- B7の細部（2026-11-04、#396、所有者の言葉「推奨どおりで」）: (1) 回転は固定の値に縛り、撮影ごとに変えるのは倍率だけ。(2) 倍率の補正の中心は継ぎ目の列の上に置き、継ぎ目の線を動かさない（同日の後の決定で置き換わった。決定6 の中心の項）。(3) 倍率を推定できない時は補正しない。固定の写像のまま合成し、ゲートの判定に任せる。

### 決定

1. **固定の写像で合成する**: 書き出す合成の幾何は、設置ごとに固定した写像で決める。製品経路では承認済みrig profileの写像（ADR-0034）。承認済みのprofileが出るまでの開発経路では、設置ごとに一度作る「固定の合成条件（未承認）」（#399）。どちらも撮影ごとに作り直さない。撮影ごとの位置（平行移動）と回転の補正は合成の幾何に当てない。例外は決定6の倍率だけ。
2. **撮影ごとの推定は診断に限る**: 撮影JPEGでの相似の推定（#365）、ライブの自動位置合わせv2（#364）、ゲート（#385）の測定は、固定の写像からのずれを測って報告に残し、ゲートの入力と再校正の案内（#402）にだけ使う。例外は決定6の倍率の補正。推定の方法は#365の推定器の倍率の部分を使う案で、#400の実装に合わせて書く（※案）。合成の写像、継ぎ目の列、固定の合成条件、profileには書き戻さない。
3. **明るさは撮影ごとに合わせる**: 継ぎ目に沿った窓でAとBの輝度の比を行ごとに求め、行方向にならしてBに掛ける（#368と同じ計算）。JPEGは撮影ごと、Cはframeごとに求める。比を求めても合成の位置は動かさない。比には上限を置く（B5）。上限の値は実機で測ってから決める（※未決）。上限を超えた時の扱いも値と一緒に決める（※未決）。色の補正（#46）は本ADRの範囲外（※未決）。
4. **継ぎ目は縦一直線の1本**: 継ぎ目は出力の画素の1列で、すべての行で同じ列に置く。行ごとに曲がる道筋（#368の`RenderPairSeamCut`の形）は書き出す合成にもCにも使わない。列は固定の合成条件（#399）に持たせ、すべての撮影で同じ列を使う。製品経路で承認済みのprofileに持たせるかは#45の時に決める（C2）。撮影ごとに自動で列を選ばない。列を動かすのは人だけで、Cの画面で継ぎ目の線をドラッグし、帯の余裕の内側で左右に動かす。「この列で固定」を押した時だけ、固定の合成条件の新しい改訂として保存し、以後の撮影のJPEGとCの両方に使う。開発経路の列の初期値は帯の中央で、記録と画面に※仮と出す。操作と保存の細部は[設計](design/fixed-composite.md)の5節（#403、2026-11-04に承認）。使った列とその出どころは報告に記録し、検品の時に一目で分かるように示す。CとJPEGは、列を入力に取る同じ合成の関数（#398）を通る。列がどこかの行でAとBの重なり（と混ぜ幅）から外れる時は合成せずに失敗にする。
5. **設置が変われば校正をやり直す**: 固定の合成条件とprofileの写像を更新するのは、設置が変わった時の再校正だけ（#362の読み替え）。設置の時の推定（#364・#365）から作った条件は、人が見て確かめた上で使ってよい（B3）。継ぎ目の列は、人がCの画面で動かして保存した時に更新する（決定4）。どちらの更新も人が明示して行い、撮影の結果から自動では更新しない。台の揺れやシャッターの振動で組ごとにAとBが動いた撮影は、固定の写像からずれた分がゲートで測られ、合格線を超えれば書き出さない（原画像は残す、#385）。揺れない取り付けを前提にする（B1）。
6. **倍率だけは上限以内で撮影ごとに補正する（B7）**: ピントは撮影のたびに合わせ直してよい。左右の倍率の差が上限以内なら、撮影ごとにBに倍率だけを当てる。上限を超えたら補正せず（倍率1）、ゲートで不合格にして「ピントか高さを確かめてください」と案内する。上限で切った部分的な補正はしない。上限は所有者の決定で1%（初期値。実機で測った後に見直す前提）。倍率の差は「倍率を%にした値と100の差の絶対値」で比べ、1%ちょうどは補正する（#365の倍率の判定と同じ比べ方、※案）。値はコードに既定値として埋め込まず、方針ファイル（`wpd-merge-policy.json`の`scaleAutoCorrectionMaxPercent`）か固定の合成条件の記録（開発経路。値は方針ファイルから条件を作る時に写す、未承認）から読む。どちらにも値が無ければ倍率を補正しない（倍率1）。
   - 倍率の推定では、回転を固定の写像の値に縛る。撮影ごとに変えるのは倍率だけ（所有者の決定（2026-11-04、#396））。推定の方法は#365の推定器の倍率の部分を使う案で、#400の実装に合わせて書く（※案）。
   - 倍率の補正の中心は、Bの画像の中心（原寸の (幅/2, 高さ/2)、写像の `anchor:"image-center"` と同じ取り方）を固定の写像で出力へ移した点にする（所有者の決定（2026-11-04、#396、所有者の言葉「Bの中心に改める」）。同日の最初の決定の「継ぎ目の列の上」を置き換える）。ピントや高さの変化はBの光学中心のまわりにかかるので、この中心なら倍率でないずれが残らない。継ぎ目の線は動かない: 継ぎ目は出力の列で決まり、合成の窓の左端を保つので、Bをどこを中心に拡大しても列は変わらない。
   - 倍率を推定できない時（繰り返し模様、候補が定まらないなど）は補正しない。固定の写像のまま合成し、ゲートの判定に任せる（所有者の決定（2026-11-04、#396））。報告に「倍率を推定できなかった」と残す（記録の書き方は#400）。
   - 推定した倍率と当てた倍率、上限の値と出どころは報告に記録する。
   - ライブのCは撮影の前に倍率を知らないので、固定の写像のまま描く。CとJPEGの幾何の違いは、上限以内の倍率の差だけになる。

追記（2026-11-19、ADR-0046・Issue #437）: 決定1・2はADR-0046で改定（Accepted、2026-11-19）。開発用プレビューの固定の合成条件v3に限り、両台撮影のJPEGの幾何は、原寸の推定が当たる時はその推定（#417の今の作り）、当たらない時と手で直した時はライブの確定した位置にする。ライブのCの位置は、決めた3つの時の推定、人の手の押下（条件の範囲の内だけ）、撮影の結果、条件の変化でだけ変わる。推定の始め・事前分布・範囲の基準は条件の基準の姿勢のままで、継ぎ目の列は変えない。本文の書き換えは後の変更で行い、それまでは本追記とADR-0046が優先する。

追記（ADR-0046の改定案・Issue #437・#351）: 上の追記の「原寸の推定が当たる時はその推定（#417の今の作り）、当たらない時と手で直した時はライブの確定した位置」と、ライブのCの位置が「撮影の結果」で変わる事は、ADR-0046の改定案（Accepted）で改める。窓から位置を渡された両台撮影のJPEGの幾何は、原寸の推定によらずライブの確定した位置にし（条件の位置のままなら条件の位置）、撮影はその位置を変えない。原寸の推定は差を測るだけ。位置を渡されない撮影は、上の追記のまま。改定案の状態はADR-0046の「ADR-0046の改定案」の節に書く。

追記（ADR-0046の改定案2・Issue #437）: 上の追記の「原寸の推定は差を測るだけ」と「撮影はその位置を変えない」は、ADR-0046の改定案2（Accepted、※未実装）で改める。写真からの直しの条件がすべてそろった撮影は、同じ原画像から推定の写像で作り直した合成をJPEGにし、ライブの確定した位置もその写像に替わる。手で直した位置は撮影で変えない。推定の始め・事前分布・範囲の基準と継ぎ目の列は変えない。状態はADR-0046の「ADR-0046の改定案2」の節に書く。

### ADR-0021の三状態の扱い（決定、B2）

ADR-0021は、設置の判定を`ready`、`ready-auto-correction`、`physical-adjustment-required`の三状態にした（コードでは`src/m2/include/a0/m2/setup_assessment.hpp`の`SetupReadiness`）。B2の回答で、`ready-auto-correction`を廃止し、`ready`と`physical-adjustment-required`（再校正か物理調整の案内）の二状態にする。

- 固定の条件からのずれの大きさは状態にせず、診断の値として表示と報告に出す。明るさの比と上限以内の倍率は毎回当てるので、状態に数えない。
- 書き出してよいかはゲート（#385）が決め、設置の判定は案内にとどまる。
- 再校正を案内する境目の値は所有者が決める（#402、B4）。決まるまではずれの値を表示するだけで、状態を分けない。
- `SetupReadiness`と表示の変更は別の実装のIssueで行う（※未着手）。

### ADR-0034の不変条件2との関係

- 今: 「撮影ごとにhomographyを推定しない（ADR-0021）。推定は開発時の校正ツール（#277）だけで行う。撮影ごとの補正は承認された上限の内側の相似変換に限る。」
- 改定（B9で承認した案をB7と2026-11-04の決定に合わせて直した。本文の書き換えは承認後の作業）: 「撮影ごとにhomographyも相似も推定して合成に当てない。合成に使う写像の推定は、開発時の校正ツール（#277）と、設置時に固定の合成条件を作る時だけで行う。撮影ごとの推定は、ずれの診断とゲートの入力に使う。撮影ごとの補正は、継ぎ目に沿った明るさの比と、承認された上限以内の倍率に限る。倍率の推定では回転を固定の値に縛り、補正の中心はBの画像の中心を固定の写像で出力へ移した点に置く。上限を超えた倍率と、推定できない倍率は当てない。」（細部の3点は所有者の決定（2026-11-04、#396））
- profile 2.0.0の`correctionEnvelope`（[rig profile 2.0.0の設計](design/rig-profile-v2.md)の2.4節）: B8の案のとおり、回転の欄は補正の上限から再校正の案内の境目に読み替える。倍率の欄はB7で撮影ごとの補正の上限として残ると読む（※読み方。B8の案は回転・倍率の両方を読み替える案だったが、B7で倍率の補正が戻ったため）。本ADRではschemaを変えない。

### #385の決定との関係

- ゲートの量は、書き出す合成と同じ写像でAとBを別々に置いて測る（[品質ゲート](M2_SEAM_QUALITY_GATE.md)の3.2節）。写像が固定になってもゲートの作りは変わらない。決定6で倍率を当てた撮影は、当てた後の写像で測る。遷移帯は、固定の合成条件の列と混ぜ幅から決まり、`SeamCutTransitionBand`にすべての行で同じ列の道筋を渡せる。
- D2（継ぎ目のそばの局所合わせ）: 取り下げる（B6）。撮影ごとに写像を変え、Cには当てない設計なのでCとJPEGの見え方も変わり、#396の決定と食い違うため。品質ゲートの5.6節に追記を置いた。
- D3（AF-Sを前提にする）: B7で、撮影ごとのピントの合わせ直しで変わる倍率は、上限以内なら決定6で補正する。上限を超えた撮影はゲートで不合格にし、「ピントか高さを確かめてください」と案内する。歪みのわずかな変化は残差としてゲートに出る（※推定、実機で未確認）。
- 大域的な配置の確認（品質ゲートの16.11節、#394）: 撮影ごとの推定が周期1つ分ずれた位置を合成に使う危険は無くなり、固定の条件を作る時の確認へ役目が移る。決定6の倍率の推定は繰り返し模様で誤ることがあり、その扱いは#400で決める（推定できない時は補正しない、※案）。詳細は#394・WP-04の再開時に見直す。

### 守る不変条件

1. 合成の写像（平行移動と回転）と継ぎ目の列は、撮影やframeの内容で変えない。同じ固定の条件からは、どの撮影でも同じ写像と同じ列を使う。例外は決定6の上限以内の倍率だけ。
2. 撮影ごとの推定の結果を、合成の写像、継ぎ目の列、固定の合成条件、profileに書き戻さない。自動で学習・更新しない。撮影ごとに当てた倍率も次の撮影に持ち越さない。
3. 固定の合成条件の更新は、人が明示した再校正（写像）と、人がCの画面で列を動かして「この列で固定」を押す操作（継ぎ目の列）だけで行う。更新は新しい改訂として保存し、前の記録を消さずに残し、新しい記録は前の記録のSHA-256を持つ（A3）。
4. 撮影ごと（Cではframeごと）に変えてよいのは、継ぎ目に沿った明るさの比と、上限以内の倍率（JPEGだけ）だけ。どちらも平行移動・回転・継ぎ目の列を動かさない。継ぎ目は行ごとに曲げない。
5. CとJPEGは同じ固定の条件と、列を入力に取る同じ合成の関数（#398）を通り、同じ列を使う。幾何の違いは、Cをライブビューの画素へ縮める`S`（ADR-0036決定1の2）と、JPEGだけに当てる上限以内の倍率。このほか、Cでの混ぜ幅と明るさの窓の扱い（設計の3.4節、※未決）によって、画素の見え方も違いうる。
6. 使った継ぎ目の列とその出どころ、当てた倍率は報告に記録し、検品の時に一目で分かるように示す。
7. ADR-0021の安全境界は残す。自由なhomographyを推定しない。上限を超えた値をclampして合格にしない。未承認の閾値をコードに置かない。
8. 固定の合成条件（未承認）を承認済みのprofileとして扱わない。製品の合成はapprovedのprofileだけを受け付ける（ADR-0033の4節、ADR-0034の不変条件1）。
9. ゲートの合格線を超えた撮影は書き出さない。どの状態でも原画像は残す（#385）。

追記（2026-11-19、ADR-0046・Issue #437）: 不変条件1・2・4はADR-0046で改定（Accepted、2026-11-19）。開発用プレビューの固定の合成条件v3に限り、JPEGの写像の姿勢は撮影ごとに原寸の推定かライブの確定した位置になり、ライブのCの位置は上の決定の追記の時に変わる。frameごとには変えず、継ぎ目の列も変えない。撮影の結果は、ライブの確定した位置として窓の中でだけ次の撮影へ持ち越し、写像・固定の合成条件・profileに書き戻さず、推定の基準にも入れない。本文の書き換えは後の変更で行い、それまでは本追記とADR-0046が優先する。

追記（ADR-0046の改定案・Issue #437・#351）: 上の追記の「JPEGの写像の姿勢は撮影ごとに原寸の推定かライブの確定した位置になり」と「撮影の結果は、ライブの確定した位置として窓の中でだけ次の撮影へ持ち越し」は、ADR-0046の改定案（Accepted）で改める。窓から位置を渡された両台撮影のJPEGの写像はライブの確定した位置で、撮影の結果はその位置を変えないので、撮影から次の撮影へ持ち越す値は無い。位置を渡されない撮影の写像は、上の追記のまま撮影ごとに原寸の推定で決まりうる。改定案の状態はADR-0046の「ADR-0046の改定案」の節に書く。

追記（ADR-0046の改定案2・Issue #437）: 上の追記の「撮影から次の撮影へ持ち越す値は無い」は、ADR-0046の改定案2（Accepted、※未実装）で改める。写真からの直しの条件がすべてそろった撮影に限り、JPEGの写像は撮影の推定の写像（層2なし）になり、その写像がライブの確定した位置として窓の中でだけ次の撮影へ持ち越される。写像・固定の合成条件・profileに書き戻さず、推定の基準にも入れない。不変条件9は改定案2で改める: ゲートの線を超えた撮影は、使う人が警告を見て「出力する」を選んだ時だけ書き出し、記録に線を超えたまま出力したと残す。自動では書き出さない。どの状態でも原画像は残す（#385）。

### 改定の対象と差し替えの案

本ADRはAcceptedだが、改定の対象の本文の書き換えは別の変更で行う（承認後の作業）。それまでは各対象の追記が本ADRへの改定を示す。AGENTS.mdは人が書き換えるので、追記も置かず、下に案だけを置く。

| 対象 | 今の文面の要旨 | 改定の方向 | 2026-11-04の追記 |
|---|---|---|---|
| ADR-0021 決定 | 撮影ごとの位置・回転・倍率・露出・色の差を上限の内側で一時的に補正する。三状態 | 幾何は固定の写像。継ぎ目は固定の縦一直線の列。撮影ごとに変えるのは継ぎ目に沿った明るさの比（色は※未決）と上限以内の倍率だけ。二状態 | 置いた |
| ADR-0021 安全境界 | 撮影ごとに自由なhomographyを再推定しない。profileを自動学習・更新しない | 残す。「撮影ごとの平行移動・回転を合成に当てない」「固定の合成条件を自動で更新しない」を足す | 同上 |
| ADR-0034 不変条件2 | 撮影ごとの補正は承認された上限の内側の相似変換に限る | 上の改定 | 置いた |
| ADR-0036 不変条件4 | 撮影ごとのhomographyの推定はしない | 撮影ごとの平行移動・回転を合成に当てない、に揃える | 不変条件の前文に置いた |
| `FR-STI-003` | 撮影ごとの差が上限の内側なら一時的な残差補正 | 幾何は固定の変換。継ぎ目は固定の縦一直線の列。撮影ごとに変えるのは明るさの比と上限以内の倍率だけ | 置いた |
| `FR-STI-005` | 自動補正量が範囲を超えたら成功扱いにしない | 倍率は上限を超えたら補正せず不合格。位置・回転は固定の条件からのずれ（診断の値）に読み替える | 置いた |
| `FR-STI-006` | `補正不要`・`自動補正して続行`・`物理調整が必要` | 二状態（`自動補正して続行`を廃止） | 置いた |
| `docs/WPD_STILL_REVIEW.md` の#365・#368の節 | 撮影ごとの相似を合成に当てる。内容で道筋を選ぶ | #400で書き換える。相似と道筋は診断として報告に残し、倍率だけを上限以内で当てる | 節の頭に注記を置いた |
| `docs/WPD_PREVIEW_MERGE.md` の冒頭・#364の節 | 自動位置合わせv2と手動の調整がCの位置を変える。線形feather | #401（Cの節。書き換え済み）・#402（v2の節）で書き換える | 節の頭に注記を置いた |
| `docs/M2_SEAM_QUALITY_GATE.md` の5.6節 | 撮影ごとの局所合わせのADR草案（D2） | D2を取り下げる（B6） | 置いた |
| AGENTS.md | 下の3文 | 下の差し替えの案（人が反映する） | 置かない |

書き換えの時に確かめる対象（本ADRでは追記を置かない）: `FR-UI-001`（設置と自動補正可否の表示）、PRODUCT_REQUIREMENTSの受入の9（範囲内の差だけを自動補正する）、`docs/ARCHITECTURE.md`・`docs/M2_PRE_GATE.md`・`docs/ROADMAP.md`・`docs/FEATURE_VERIFICATION_PLAN.md`・`docs/STITCHING_VALIDATION_AND_EXPERT_REVIEW.md`の三状態の記述、`docs/M2_AUTO_OVERLAP.md`（相似の保持`T_hold`の節と、撮影ごとの補正を前提にした節）、`docs/M2_SEAM_QUALITY_GATE.md`の0節・6節・7節、`docs/design/rig-profile-v2.md`の`correctionEnvelope`、`src/m2/include/a0/m2/setup_assessment.hpp`、`.autodev/requirements/normalized.json`。

AGENTS.mdの差し替えの案（B9で承認した案をB7と2026-11-04の決定に合わせて直した。人が反映するまでは今の文言が効く）:

- 今: `Treat setup as an automatic-correction envelope, not pixel-perfect manual placement: use an approved fixed rig profile plus transient bounded per-capture correction. Do not freely re-estimate a homography, hard-code unapproved optical thresholds, clamp an over-limit result into success, or automatically learn/update the rig profile.`
- 案: `Treat setup as a calibrated fixed installation, not pixel-perfect manual placement: compose every capture with one fixed geometry per installation (an approved rig profile, or on development paths an unapproved fixed composite condition) and one straight vertical seam column stored with it (ADR-0037). Only a person may move the seam column, by dragging it in the C view within the overlap margins and pressing the fix button; save it as a new revision of the fixed condition and use it for every later JPEG and C. Record the column used in every report. Per-capture position and rotation estimates are diagnostics and seam-gate inputs only; they never move the composite geometry or the seam. Per capture, only brightness (the A/B ratio along the seam applied to B) and a left/right scale difference within the owner-approved limit may be corrected; read the limit from the policy file or the fixed composite record, never from a code default. Estimate scale with rotation held at the fixed value, centre the scale correction on the centre of B's image moved into the output by the fixed mapping (the seam is a column of the output window and does not move), and do not apply a scale that is over the limit or cannot be estimated (compose with the fixed mapping and leave the decision to the seam gate). Never bend the seam row by row. Recalibrate and replace the fixed condition when the installation changes. Do not freely re-estimate a homography, hard-code unapproved optical thresholds, clamp an over-limit result into success, or automatically learn/update the rig profile or the fixed composite condition.`
- 今: `A provisional fixed-parameter C review view may consume live frames in memory and must be labelled uncalibrated.`
- 案: `A development C view may consume live frames in memory only through the same fixed composite condition and straight-seam function as the saved JPEG, scaled to Live View pixels (ADR-0036 decision 1, ADR-0037); it does not apply the per-capture scale correction. It must be labelled uncalibrated and unapproved, and the Live View-to-still mapping must be labelled unverified until measured (#309).`
- 今: `The later request for rough automatic merge plus manual refinement also authorizes a button-triggered translation proposal in the uncalibrated development C view. Keep the search bounded to the visible manual translation range, identify the result as a proposal requiring visual review, and permit manual pixel refinement. No per-frame homography estimation, rig-profile learning, optical acceptance threshold or final calibration approval is implied.`
- 案: `The button-triggered estimate in the development C view reports the offset from the fixed composite condition and may advise recalibration; it never moves C. Manual or automatic alignment may be used only by explicit operator action to create or replace the fixed composite condition when the installation is set up. No per-frame homography estimation, rig-profile learning, optical acceptance threshold or final calibration approval is implied.`

書き換えの時に確かめるAGENTS.mdの文: #334の文の`snapshot C geometry`（JPEGの幾何はCの値でなく固定の条件から取るので、記録するものが変わる）、#336・#338の文（StillReviewの手動の再Merge。B9で、保存済みの組を調べる道具として残すことが承認された）。

### 範囲外と未決

- 実装（#398〜#403）。
- 値: 明るさの比の上限（実機で測ってから）、再校正の案内の境目（#402）。
- 倍率の推定の方法は#400で決めた（#365の推定器が返した合意タイルから、回転を固定の値に縛り、推定の中だけ平行移動を自由にして倍率を求め直す。当てるのは倍率だけ）。回転を縛ること、補正の中心をBの画像の中心を固定の写像で出力へ移した点に置くこと、推定できない時は補正しないことは所有者の決定（2026-11-04、#396）。
- 製品経路で継ぎ目の列と倍率の上限を承認済みのprofileに持たせるか（#45の時）。
- 色の補正（#46）。承認済みのprofile（#45）と最終のリグ（#43）。Cのframeの出どころ（ADR-0036決定2、保留）。#394・WP-04の見直しの詳細。

### 所有者の回答の記録（2026-11-04、#396）

確認点Bの番号は#396のコメント「所有者に確認していただきたい点」のもの。

| 確認点 | 回答 |
|---|---|
| B1 撮影ごとの位置・回転・倍率の補正を合成に当てない。揺れて動いた撮影は不合格 | 案のとおり承認（※読み方）。ただし倍率はB7で例外 |
| B2 三状態の扱い | 二状態にする（`ready-auto-correction`を廃止） |
| B3 設置時の推定から作った条件を、人が確かめて使ってよいか | 案のとおり承認（※読み方） |
| B4 再校正の案内の境目。決まるまでは値を表示するだけ | 案のとおり承認（※読み方）。値は未決 |
| B5 明るさの比に上限を置くか | 置く。値は実機で測ってから |
| B6 #385のD2（局所合わせ）を取り下げるか | 取り下げる（案のとおり、※読み方） |
| B7 #385のD3（AF-S）の倍率 | 所有者の修正: ピントは都度合わせてよい。倍率の差は上限以内なら撮影ごとに補正、超えたら不合格で案内。上限は1%で始める（同日の決定。実機で測った後に見直す）。細部の3点（回転を固定の値に縛る、推定できない時は補正しない、中心）も同日に決定。中心は最初「継ぎ目の列上」（所有者の言葉「推奨どおりで」）としたが、同日の後の決定で「Bの画像の中心を固定の写像で出力へ移した点」に改めた（所有者の言葉「Bの中心に改める」） |
| B8 `correctionEnvelope`の回転・倍率の欄の読み替え | 案のとおり承認（※読み方）。倍率はB7で補正の上限として残ると読む |
| B9 ADR-0034の不変条件2の改定とAGENTS.mdの差し替えの案、StillReviewの手動の再Merge | 案のとおり承認（※読み方）。改定と案はB7と同日の細部の決定に合わせて直した |

### 承認後の作業

- ADR-0021の決定と安全境界、ADR-0034の不変条件2、ADR-0036の不変条件4の本文を書き換える。AGENTS.mdは人が差し替える。
- 改定の対象の表の本文と、書き換えの時に確かめる対象を書き換える。二状態に合わせて`SetupReadiness`と表示を直す（別Issue）。
- 倍率の上限（1%）を実機で測った後に見直す。明るさの比の上限の値を所有者が決めたら、本ADRと設計に記録する。
- `.autodev`の要件と計画を正規化し直す。

## ADR-0038: CAM-Aの露出の設定（露出モード・シャッター速度・絞り・ISO）をCAM-Bへ写す書き込みを、開発用プレビューから始めて本番の画面でも、カメラの設定を書かない規則の例外にする

- 後の決定: 書く台と項目は、ADR-0041（PCでカメラごとに選んだ値を両台に書く）で改めた。本節の「書けるのはCAM-Bだけ」「Aには書かない」は、ADR-0041の承認より前の決定として残す。値を選ぶ計画には ADR-0041 が効く。
- 状態: Accepted（#416、所有者）。所有者は、書けるのはCAM-Bの5項目だけであること、Aが M・ISO感度自動制御OFF・Bulbでない時だけ写すこと、各命令は1回だけで再送しないこと、一致を確かめられない間は撮影を止め再起動しても解けないことを示した確認に承認し、段Bを継ぎ目合わせと並行で進めてよいとした。同じ承認に、カメラを壊しうる設定を変えられないようにし、対象を一般的なカメラの設定と同じ範囲にとどめる条件が付いた（下の「所有者の承認」と、決定の「範囲の原則」）。securityの確認（判定は条件付き、HIGH 0件）のMEDIUM 1〜5は決定3・5・6・8・9・10・11と段Cの前提条件に、段Aの安全の門の変更を見た時のsecurityの注意は決定9に入れた。段A（読むだけの表示）の実装はブランチ`claude/issue-416-h1`にあり、独立の試験に合格したが、本ADRの承認の時点ではmainに未統合で、実機でも動かしていない（※未検証）。段B（開発用プレビューでの書き込み）と段C（本番の画面での書き込み。段の呼び名は本書のもの）は、本ADRの承認の時点では未着手。プロパティのcodeは段Aの実機の読み取りで確定する（※未検証）。実機への書き込みは、そのcodeを1つに確定した後にだけ行う。なお、WBと測光を「写す」項目に足す改訂案は、下の「ADR-0038の改訂案」の節にProposedとして書いてあり、所有者の承認までは上の5項目のままが効く。
- 決定日: #416の所有者の承認による（日付はIssueの記録による）
- 関連: #416（本ADR。設計、所有者の決定と回答と承認、securityの設計レビューM-1〜M-8）、#415（合成の側の明るさと色の合わせ）、#374（Bが関わる平置きの校正の撮り直し）、#292・#326（Nikon SDK同梱の資料を使わない約束）、#351（本番でもWPDを使う所有者の決定）、ADR-0014・0016・0023・0024・0028・0030・0032・0036、本番の経路をWPDへ移すADR（未承認の下書き、#351。本ADRの段Cの前提）、AGENTS.md、`docs/WPD_DUAL_PREVIEW.md`、`docs/D810_PC_CONTROL_CAPABILITIES.md`、`docs/OPERATOR_UI_SPEC.md`、`docs/OPERATOR_GUIDE.md`、`src/phase0/include/a0/phase0/experimental/d810_preview.hpp`、`src/m3/OperatorShell`
- 背景: 二台のD810を吊り下げたリグでは本体のボタンに手が届かない。#416の原画像のEXIFでは、両台の露出モードと絞りは同じで、シャッター速度とISOが違い、BがAより明るく写っていた（#416）。左右の明るさが違うと合成の色が合わず、校正の目印の検出も落ちる（#416では、Bの重なりの一部がチャートの灰色の照合を通らなかった）。合成の側の明るさの比（#415、ADR-0037の決定3）は設定をそろえた後も使うが、設定の違いから来る差を比だけで埋める前提にはしない。今のリポジトリは、開発用プレビューでも製品でも「アプリはカメラの設定を書かない」を安全の規則にしている（下の「外す規則と外す範囲」）。PCからBの設定を書くには、この規則の例外を明文にする必要がある。

### ADR-0038の所有者の決定（#416）

所有者の言葉（#416）: 「左右でカメラの明るさが違うので、合うようにしてほしい。つまりある程度のカメラ設定をpc側から操作できるようにするべき」「カメラコントロールプロ２でいじれる範囲はいじれるのが良い」。

#416で所有者が決めたのは次のとおり。下の「決定」は、これを規則の形に落とした案。

1. PCから書く項目は段1のうちWBを除いたもの。露出モード、シャッター速度、絞り、ISO（ISO感度自動制御のOFFを含む）。段1全部とWBを書かないことの組み合わせをこう読んだ（※読み方。#416で所有者に伝えてある）。
2. WBは今は書かない。表示だけ。色は#415と一緒に扱う。
3. 開発用プレビュー（`wpd_dual_preview`）に限る。Liveの停止を確かめた後、撮影のtransactionの外で、許可した項目だけ、Aから読んだ値だけをBに書く。値はBが広告する値の一覧にあるものに限る。書いた後に読み直し、合わなければ撮影を止める。再試行しない。記録を残す。製品の経路（ADR-0023・0024、PRODUCT_REQUIREMENTSの対象外の行）は変えない。（範囲は、下の「下書きを見ての回答」の1で本番の画面にも広げた。書き方の条件はそのまま効く。）
4. 写す条件: AがMモード・ISO感度自動制御がOFF・シャッター速度がBulb／Timeでない時だけ写す。満たさなければ何も書かずに理由を出す。
5. 書き込みがうまくいかなかった時（読み直しの不一致・途中の失敗・結果が分からない）は撮影ボタンを止め、操作者が読み直して一致を確かめるまで戻さない（ウィンドウを閉じると解除）。
6. 露出モードをPCから書けない時は本体で合わせる。
7. 書く順番（露出モード → ISO自動OFF → ISO → シャッター速度 → 絞り）、期限（読む30秒・写す60秒、※仮）、写す時にAも読み直すこと、記録の項目は設計の案のとおり。
8. 段の分け方: 段Aは読むだけ（表示と`--settings-read-diagnostics`）。段Bが書き込みで、本ADRのAccepted、AGENTS.mdの改定、securityのgateのレビューの後に着手する。

段2（露出補正、測光、ピクチャーコントロール、画質・サイズ、AFモード）の書き込みは、#416の所有者の方向には挙がっているが本ADRに含めない。含めるなら本ADRを改定する。

### ADR-0038の所有者の決定（下書きを見ての回答、#416）

所有者は本ADRの下書きを見て、#416で次を決めた。

1. カメラの設定は操作者も変えられるようにする。開発用の画面だけに留めず、本番の画面からも書けるようにする。
2. 撮影ボタンを戻す条件は「読み直して一致を確かめた時」だけ。「もう一度写して一致した時」は入れない。

同じ回答で所有者は次も示した。本番の画面から書く段は、本番の経路のWPDへの移行と実機の受入の後に置く（※仮定。所有者は下書きで案を出すように求めた。本書では段Cと呼ぶ）。操作者がAからBへ写す以外に値を選べるようにするか（段1の5つのプロパティの外を含む）は未決。

1は上の決定3の「開発用プレビューに限る」を置き換える。2は上の決定5の文面を所有者が確かめたもので、本文の決定8はこの文面のまま。

### ADR-0038の所有者の決定（未決への回答、#416・#351）

所有者は、下書きに残っていた未決について次を決めた。

1. 操作者が設定の値そのものを選ぶ機能は入れない。まず「AからBへ写す」だけにする。値を選ぶ機能は、入れるなら将来の別のADRで扱う（決定3）。上の「操作者がAからBへ写す以外に値を選べるようにするか」はこれで閉じる。
2. 設定の書き込みが一致で終わらなかった時の撮影の止めは、OperatorShellとCamera Agentの再起動をまたいで持ち越す。解けるのは「読み直して5項目が一致した時」だけ（段Cの前提条件の(b)〜(d)）。開発用プレビューの「ウィンドウを閉じると解除」（上の決定5）は段Bだけに限る（決定8）。

追記（#351・#416、2026-12-07の所有者の決定。ADR-0050の「所有者の要件と決定」の11）: 上の「下書きを見ての回答」の後の段落の「本番の画面から書く段は、本番の経路のWPDへの移行と実機の受入の後に置く（※仮定）」と、この節の1の「まず『AからBへ写す』だけにする」は、段C（撮影用アプリ）について所有者が改めた。段Cでは、撮影用アプリの「設置・校正」から、開発用プレビューと同じ「カメラの設定」（写す操作と、ADR-0041の選んだ値の書き込み）を使う。書けるのは左右それぞれの5つ（ISO・シャッター速度（1秒まで）・絞り・WBの種類・測光）だけ。実機で初めて試すのは、撮影用アプリの撮影を実機で確かめる回の後半で、その回の撮影の確認を先に済ませた後。和文の全文と手順の案はADR-0050の「所有者の要件と決定」の11。

### ADR-0038の所有者の承認（#416）

所有者は#416で次を承認した。

1. 本ADRをAcceptedにする。確認に示した要点は次の4つ。書けるのはCAM-Bの5項目だけ（決定2）。Aが M・ISO感度自動制御OFF・Bulbでない時だけ写す（決定4）。各命令は1回だけ送り、再送しない（決定7）。一致を確かめられない間は撮影を止め、再起動しても解けない（決定8。段Bの「ウィンドウを閉じると解除」は上の未決への回答のとおり段Bだけ）。
2. 段Bを、継ぎ目の位置合わせの作業と並行して進めてよい。実機への書き込みは、段Aの実機の読み取りで決定13のcodeを1つに確定した後に行う（段Bの前提条件3）。

同じ承認に、所有者は条件を付けた。所有者の言葉（#416）: 「カメラを壊すような設定は変えられないようにね。あくまで一般的なカメラ設定と同じ。」。続けて、範囲の目安をメーカーの撮影用の制御ソフトで変えられる設定と同じにしてもよい、と述べた。本書はこれを、対象を足す時の範囲の目安と読んだ（※読み方。所有者に確認中）。どちらも決定の「範囲の原則」に入れた。本ADRの対象は5項目のままで、この目安の内側にある。

### ADR-0038の改訂: 「写す」の項目にホワイトバランスと測光を足す（所有者が決定。案2と案4の3は保留、#416）

- 状態: **所有者が、WBと測光を写す項目に足すと決めた**（所有者の言葉は次の行。#416への記録の形は※要確認）。実装は段1: AGENTS.mdの例外の文に反映し、コードの定数`kD810Adr38RevisionAccepted`を真にして、製品の表のCAM-BのWBと測光の行を有効にした。決定2の「WB（`0x5005`）、測光（`0x500B`）…は読むだけ」の行のうちWBと測光は、本節で置き換わる。**案2（WBがプリセットの時の扱い）と案4の3は保留・未決のまま**で、今の動きは「写さず、理由を出す」側。
- 発端: 所有者の言葉（#416）「5 は足しましょう。左右差が生まれてしまいます」。実機の読み取り（読むだけ）で、両台のWBと測光が違う項目として出た。実機の値は本書に書かない。
- 実装の状態: 計画・確定の画面・読み戻しの照合・gateは7項目で動く。製品の表のCAM-BのWBと測光の行は有効（段1。偽の本体で確かめた）。確定の画面のWBの行の注記は「種類だけを写します。微調整・自動の型・蛍光灯の型は写りません」。実機では、CAM-BのISO・ホワイトバランス・測光・絞り・シャッター速度を1回に1項目ずつ書き、どれも読み戻しが一致した。段2で絞りの行、段3でシャッター速度の行も有効にした（ADR-0038が承認した5項目のうち）。段3は、実機で本体の表示とPCの値を見比べる確認と、0xD100を読むだけの確認を済ませてからmainへ入れた。見比べでは、有限の値は本体の表示と同じ値で、BulbとTimeは名前で読めた。本体のX250は0x500Dでは1/250秒と同じ値で返るので、PCの表示と読み戻しの照合では普通の1/250秒と区別できない（0xD100は別の値を返すが、書き込みの経路は0xD100を読まない）。1/1250秒より速い値は分子が1でない分数で表示され、本体の表示とは書き方が違う。

**調べた事**（出典は`third_party/PTP_PROTOCOL_REFERENCES.md`の末尾の節。固定commitの行のアンカー。公開の資料だけで、Nikon SDK同梱の資料は使っていない）

| 項目 | code | 型 | 値 | 出典での扱い |
|---|---|---|---|---|
| WB | `0x5005` | UINT16、列挙 | 標準の1〜7（Manual・Automatic・One-push Automatic・Daylight・Fluorescent・Tungsten・Flash）、Nikonの`0x8010`〜`0x8016`（Cloudy・Shade・Color Temperature・Preset・Off・Flash・Natural light auto） | 上流の設定の表に書き込みの関数がある（書ける項目として載っている） |
| 測光 | `0x500B` | UINT16、列挙 | 汎用の表（他社の値も載る）は1 Average・2 Center Weighted・3 Multi Spot・4 Center Spot。Nikon用の名前の表は2 Center-weighted・3 Multi-pattern・4 Spot・`0x8010` Highlight-weighted（1の名前は無い）。画面と文書にはNikon用の名前を出し、1は値のまま出す（名前の食い違いは出典の記録の「Metering mode names」） | 同上 |

- 標準のPTPの番号（`0x5005`・`0x500B`）に、Nikon独自の値（WBの`0x8010`〜）が乗る形。どちらも標準の設定の命令`0x1016`で書き、vendor operationは要らない。
- GetSet: アプリは読む時に`GetSet`とFormFlagを読み、書く直前に毎回、`GetSet`が1で、列挙（値あり）か範囲（stepが正）の時だけ書く（決定13）。この2項目が実機で`GetSet=1`かは、本書の作業では確かめていない（※未検証。段Aの読み取りの行で人が確かめる）。
- 値の意味はメーカーごとの表の意味で、D810でその意味かは確かめていない（※未照合。出典の記録のとおり、公開の表は機種ごとではない）。画面は、名前を確かめた値だけ名前で出し、それ以外は`raw 0x…`で出す（段Aと同じ）。
- WBの付随する設定（出典の末尾の節）: 種類ごとの微調整（`0xD017`〜`0xD01D`、本体により型が違う）、色温度（`0xD01E`。名前だけで、型と単位の出典が無い）、プリセット番号（`0xD01F`）、プリセットの値（`0xD025`〜`0xD029`、UINT32。上流は書き込みの関数を持たず、単位の記述も無い）。
- 測光の付随する設定: 中央重点の範囲（`0xD059`、UINT8。値の表は本体で違う）。スポット測光の位置を持つプロパティは、見た範囲では見つからなかった（AF点に連動すると思われるが、※未確認）。
- 登録した白（プリセット）の**中身**を写す公開の手段は、確かめられなかった。中身を持つ`0xD025`〜`0xD029`は上流で書けない扱い、`0xD01F`は番号、白を測る操作（`0x9402`〜`0x9406`）はvendor operationで、アプリは送らない。→ 下の(c)は成り立たない（※未成立）。

**案1 項目と値の集合**

- 写す項目を5項目から7項目にする。順番は、既存の5項目の後に WB → 測光（表の順＝書く順）。向きはAからBだけ、書く相手はCAM-Bだけ（決定2・3のまま）。値を選ぶ入力は作らない。
- WBで写す値は、名前を確かめた種類だけ: `0x0002` Automatic、`0x0004` Daylight、`0x0005` Fluorescent、`0x0006` Tungsten、`0x0007` Flash、`0x8010` Cloudy、`0x8011` Shade。本体の別の中身に頼る値（`0x0001` Manual、`0x0003` One-push Automatic、`0x8012` Color Temperature、`0x8013` Preset）と、名前を確かめていない値（`0x8014`〜）は写さない。
- 測光で写す値は1〜4だけ。
- どちらも、CAM-Bが自分の一覧にその値を広告している時だけ書く（決定の「値」）。1項目1回、再送なし、巻き戻しなし、書いた後に読み戻して一致／不一致／不明（決定7・8）。前提は既存の表のとおり（Bが M・ISO感度自動制御OFF。Aは写す条件で既に M・OFF）。
- 2項目は、計画全体を拒否させない。Bが値を広告していない・書けない・読めない時は、その項目だけを「外した項目」に理由つきで出し、露出の5項目の計画は作る（5項目の失敗が従来どおり計画を拒否する扱いは変えない）。
- 写すのは「種類」だけで、WBの微調整と測光の付随設定（中央重点の範囲）は写らない。確定の画面のWBの行に「種類だけを写します。微調整・自動の型・蛍光灯の型は写りません」と出す（行数は増やさない）。
- 写さない物（所有者の決定: 写せる値の一覧にある Automatic と Fluorescent は残す）: Automaticの時のオートの型（`0xD141`、ptp.h の `PTP_DPC_NIKON_WBAutoType`）と、Fluorescentの時の蛍光灯の型（`0xD14F`、同 `PTP_DPC_NIKON_FlourescentType`）も写らない。同じ数の種類でも、型が違えば色が違いうる。番号は公開の出典（libgphoto2 の ptp.h、固定commitの 2562・2571 行）の定義のとおりで、D810がこの2つを持つか・どう答えるかは確かめていない（※未検証）。確定の画面の注記にこの2つを足した（WBの行を有効にする前に入れる、という所有者の決定による）。

**案2 WBがプリセットの時の扱い（保留。所有者と相談。既定の案は置かない）**（Aの登録した白は、BがPresetになってもBに登録された白が使われる見込みで、色が揃うとは限らない。所有者の言葉は「要相談。一旦カメラコントロールプロと同じように」。Camera Control Pro 2の扱いは下の「改訂案その2」の案Cに書いた）

| 案 | 内容 | 長所 | 短所 |
|---|---|---|---|
| (a) | モード（Preset）だけ写す。確定の画面に「Bの登録済みの白が使われます。色が揃わない事があります」と必ず出す | 左右のモードは揃う | Bに白が登録されていない・古い時、Autoより悪い色になりうる。登録の有無は読めない。画面の警告に頼る |
| (b) | AがPresetの時は、WBを「写せない項目」として外し、理由を出す。Bの値は変えない | 登録した白の中身を写せないのに、写したように見せない。Bを悪化させない。実装は既存の「内容に頼る値は書かない」に沿う | WBは操作者が本体で合わせる必要がある（画面がそう案内する） |
| (c) | 登録した白の中身まで写す | 色まで揃う | 公開の資料で書けると確かめられなかった（上の「調べた事」）。成り立たない |

判断材料（どの案も、所有者と相談して決める。上の表のどれを既定にするかは、本書では決めない）: (a)は「写した」ように見えて色が揃わず、Bのプリセットが未登録・古い時は元より悪くなりうる。(b)は何もしない側に倒れ、既存の規則（本体の別の中身に頼る値は書かない、止めを解く比較では不明）と矛盾しないが、WBは操作者が本体で合わせることになる。(c)は、Aの登録した白の中身を写す手段が公開の資料では確かめられておらず、今は成り立たない。Camera Control Pro 2は、プリセットの番号を選び、PCから白を測って登録し、コメントを編集できる（下の案C）。それと同じ形でBの白を整えるには、白を測る操作を送る決まりの改訂が要る。

部品の今の動きは、暫定的に(b)と同じ「写さず、理由を出す」にしてある。これは最小の（何も書かない側の）動きとして入れただけで、既定の案として選んだものではない。行は無効の表の中にあり、承認までは何も書かない。(a)に変える時の変更は小さい（`excluded`からPresetを外し、確定の画面に警告を足す）。(c)や、白を測る操作を使う案は、別のADRになる。

(b)の動きの細部（暫定）: 外すのは、AのWBが写せない値の時（Manual・One-push・Color Temperature・Preset・名前のない値）。Bが同じ数値を読んでいても、白の中身が同じとは限らないので、「外した項目」に載せて、比べられないことを画面に出す。Bが今Presetで、Aが名前のある種類（例: Daylight）なら、Bにその種類を書く（Bの登録した白は本体に残る）。

**案3 一般的なカメラ設定と同じ範囲に入るかの見立て**

- 所有者の条件（承認の条件）「カメラを壊すような設定は変えられないように。あくまで一般的なカメラ設定と同じ」と、範囲の目安（メーカーの撮影用の制御ソフトで撮影者が変えられる撮影の設定）に照らす。
- WBと測光のモードは、本体のボタンとメニューで撮影者がふつうに変える撮影の設定で、本体の動作・寿命・firmware・記録先・カード・時計・カスタムメニューの保存に関わらない。値の一覧はBが広告した物に限り、名前を確かめた値だけを書く。よって範囲の内側と見立てる（※見立て。メーカーの制御ソフトで変えられるかは、公開の一次情報を確かめていない。所有者の方針の目安に当たるかは所有者の判断）。
- 測光モードが写る明るさに効くかは、露出モードによる。Mでは測光は露出計の表示に効くだけで、写る明るさは変えないのがふつうと考えられるが、出典は確かめていない（※要確認）。左右の本体の設定をそろえる目的（所有者の方針）には効く。

**案4 変わる物と、所有者に決めてもらう事**

1. 決定2の行の置き換えと、AGENTS.mdの例外の文（5つ→7つ）の人の手の改定。
2. 撮影の止めを解く比較（5項目が両台で同じ）は、WBと測光の行が有効になった時に7項目になる（行が無効の間は5項目のまま）。
3. **未決（所有者）**: WBの行が有効で、AがPresetの時、止めを解く比較は「不明」になって解けない（今の実装の、安全側の動作。試験で固定した）。止めが掛かるのは書き込みの失敗の後だけだが、解くにはAの本体でWBを名前のある種類にするしかなくなる。案(i) 今のまま。案(ii) 書かない値（写せない種類）は、止めを解く比較から外す（書き込みの失敗の対象になりえないため。比べられないことは画面に出す）。(ii)は、決定の「不明を一致と数えない」を緩めるので、採るならsecurityの確認を通してから。どちらにするかはWBのプリセットの扱い（案2）と一緒に、所有者と相談して決める。(ii)を採るなら、securityの確認を通してから。行を有効にする前に決める。
4. **窓の大きさ（実装済み）**: 7項目の確定の画面は最大11行（外した項目があれば最大12行）。開発用プレビューの窓は、12行が入る大きさ（クライアント領域で幅1240・高さ931 px）より小さくできない。作業領域がそれより小さい画面で行が入らない時は、「窓を大きくしてください」と出て書き込めない（何も書かない側）。行の詰め方を変えるかは、必要になった時に決める。
5. 実機で確かめる事（承認と別に承認を取る。ADR-0030・0032と同じ扱い）: 2項目の`GetSet`と一覧、Bが広告する値、書き込みと読み戻しが1項目ずつ一致するか。最初は1項目（例: 測光）から始める案（※案）。

**承認後の作業**: 決定2の行の置き換え、AGENTS.mdの人の手の改定、`kD810Adr38RevisionAccepted`を真にするcommit、案4の3の決定、`docs/WPD_DUAL_PREVIEW.md`・`docs/OPERATOR_GUIDE.md`の追従、実機の受入の別承認。

### ADR-0038の改訂案その2: PCの画面でカメラごとに設定を選べる形にする（Camera Control Pro 2に近い形。ADR-0041として承認済み、#416）

- 状態: **ADR-0041として承認済み**。この節は承認の前の案のまま残す。決まった中身はADR-0041を見る。この節とADR-0041が違う所は、ADR-0041が効く。
- 発端: 所有者の言葉（#416）「WB もさわれるようにしてほしい」「アプリ上で色味補正が入るのは良いんだけど、最大限カメラ側で揃える努力はしたいからね」「ニコンのカメラコントロールプロと同じ設定を引っ張ってくる、でもいいよ」「最終的にソフト側から変えられる仕組みにしてないと詰む場面が出てくる」。条件は変わらない: 「カメラを壊すような設定は変えられないように。あくまで一般的なカメラ設定と同じ」。WBがプリセットの時の扱いは「要相談。一旦カメラコントロールプロと同じように」（所有者）。
- 目標: Nikon Camera Control Pro 2（以下CCP2）のように、PCの画面で**カメラごと（CAM-A・CAM-B）に**一般的な撮影の設定を選んで書ける形。「AからBへ写す」は、その上の便利な操作（Aの値をBにも入れる）として残す。実機で分かった事実は、実機の値として本書には書かない。
- 実装の状態: 無し。7項目の「写す」（上の改訂案）の部品が、試験用の表で動くところまで。製品の表の行は無効のまま。

**案A CCP2が変えられる設定（メーカーの公開の説明で確かめた範囲）**

出典は、メーカーの公開のオンラインヘルプ（英語版）のページだけ。SDKの同梱資料は使っていない。D810の欄は、ページの記述にD810が名指しされているか、除外の一覧に無いことによる。ページに書いていないことは「未確認」。ページの文章は写さず、設定の名前と対象機種だけを書く。

| タブ・メニュー | 設定（CCP2の名前） | D810についてページに書いてあること | 出典 |
|---|---|---|---|
| Exposure 1 | Exposure Mode | 現在のモードを表示する。本体で変えるしかない機種が名指しされているが、D810は名指しされていない。PCから変えられるかは**未確認** | [08_camera_controls_01](https://nikonimglib.com/ccp2/onlinehelp/en/08_camera_controls_01.html) |
| Exposure 1 | Shutter Speed、Bulb、Aperture | シャッター速度はM・Sモード、絞りはM・Aモードで調整できる。Bulbは、D3系・D700・D300系・D90・D7000・D5100・D5000を除く機種で使える（D810は除外されていない）。シャッター速度・絞りには、本体側のロックの設定がある | 同上 |
| Exposure 1 | Exposure Comp.、Flash Comp. | 露出モードによって使えるかが変わる | 同上 |
| Exposure 1 | Exposure Preview、AE Lock | D810でExposure Previewが使える | 同上 |
| Exposure 2 | Metering | D810は、CCP2から変えられる機種に挙がっている（D3系・D800・D700・D300系・Dfは、本体側の設定で決まる） | [08_camera_controls_02](https://nikonimglib.com/ccp2/onlinehelp/en/08_camera_controls_02.html) |
| Exposure 2 | ISO Sensitivity、Auto Control（Detail: 最大感度・最低シャッター速度） | ISOの自動制御を入れ切りできる。詳細で最大感度と最低シャッター速度を決める | 同上 |
| Exposure 2 | White Balance: 種類 | 蛍光灯は電球の型の一覧が出る。オートは、D810でオートの種類の一覧が出る | 同上 |
| Exposure 2 | White Balance: 色温度（Choose color temp.） | D810は専用のダイアログ。2500 Kから10,000 Kまで10 K刻み。緑-マゼンタの調整つき | 同上 |
| Exposure 2 | White Balance: Fine Tune | D810は、琥珀-青の軸が0.5刻み、緑-マゼンタの軸が0.25刻み。各軸で両方向に6段 | 同上 |
| Exposure 2 | White Balance: プリセット | プリセットを選び、コメント（36文字まで）をEditで編集できる。プリセットが保護されていると、Fine tune・Editが使えない。**番号の名前（d-0〜d-4など）はページに書いていない（未確認）** | 同上 |
| Exposure 2 | White Balance (LV) | D810で使える。PCのモニターのためのWBで、写真には影響しない | 同上 |
| Camera メニュー | Measure White Balance | PCの側からダイアログを開き、本体を取扱説明書のとおりに構えてOKを押すと、プリセットの白を測れる。複数のプリセットを持つ機種は、測った値の保存先をダイアログの上のメニューで選べ、保護もできる。使えるのはP・S・A・Mモードのみ。本体の操作が要る範囲（白い物を写す構え）は、ページに詳しく書いていない | [10_camera_menu_01](https://nikonimglib.com/ccp2/onlinehelp/en/10_camera_menu_01.html) |
| Image Processing | Picture Control | 選ぶか、別ソフト（Picture Control Utility 2）で編集する | [08_camera_controls_05](https://nikonimglib.com/ccp2/onlinehelp/en/08_camera_controls_05.html) |
| Image Processing | Color Space、Active D-Lighting | ページに挙がっている（機種の除外の記述は無い） | 同上 |
| Image Processing | HDR Mode | D810で使える。詳細ボタンで調整する。「On (single photo)」は、1枚撮ると自動で終わる | 同上 |
| Image Processing | Long exposure noise reduction、High ISO NR | ページに挙がっている | 同上 |
| Image Processing | Vignette Control、Auto distortion control | D810で使える（Auto distortion controlはD3系・D700・D300系・D90が除外で、D810は除外されていない） | 同上 |
| Image Processing | Diffraction compensation | D810は挙がっていない | 同上 |
| Storage | Image Quality、Image Area、Image Size、記録先、スロットの設定ほか | D810でJPEG/TIFFとRAWのサイズ、Primary Slot Selection、Secondary Slot Functionが使える | [08_camera_controls_03](https://nikonimglib.com/ccp2/onlinehelp/en/08_camera_controls_03.html) |
| Mechanical | Release Mode、ブラケティング、AFエリア、フォーカスモード、フリッカー低減、レンズ、セルフタイマー、ミラーアップほか | D810で使える（Release Modeは「本体で操作を有効にする」設定の時は、本体でしか変えられない） | [08_camera_controls_04](https://nikonimglib.com/ccp2/onlinehelp/en/08_camera_controls_04.html) |
| Camera メニュー | カスタム設定、日時、著作権と画像コメント、IPTC、撮影バンク、ブラケティング、インターバルタイマー、ライブビュー、フラッシュ、HDMI、本体の操作など | メニューの項目名が、1〜2文の説明つきで並ぶ | [10_camera_menu_01](https://nikonimglib.com/ccp2/onlinehelp/en/10_camera_menu_01.html) |

- 一般的なカメラ設定にあたるのは、Exposure 1・Exposure 2・Image Processingの上の行。Storage（画質・サイズ・記録先）、Mechanical（AF・ドライブ・ブラケティング・レンズ）、Cameraメニュー（カスタム設定・日時・著作権・IPTC・インターバルなど）は、承認の条件（本体の動作や寿命に関わりうる設定は変えない）とADR-0038の範囲の原則に照らして、入れない（撮影の前の検査がJPEG Fine・FX Lを求めることも理由）。
- CCP2の設定とPTPのプロパティの対応は、名前による推定で、D810での対応は未照合（※）。CCP2が内部でどの命令を使うかは、公開の説明からは分からない（※未確認）。

**案B 番号と値を公開の資料で確かめられるものと、今の仕組みで扱えるか**

「番号・型・値」は、`third_party/PTP_PROTOCOL_REFERENCES.md`の固定commit（libgphoto2）の行のアンカー。「今の仕組み」は、段Aの読む表（`kD810SettingSpecs`）と、書く表（`kD810WriteItems`）の今の行。

| 設定 | 番号・型・値（公開の資料） | 今の仕組み | 一般の範囲の見立て |
|---|---|---|---|
| 露出モード | `0x500E` UINT16、1 M・2 P・3 A・4 S（照合済み） | 読む・書く行あり（Mだけ固定） | 内側。Mだけに固定のまま（合成の前提） |
| シャッター速度 | `0x500D` UINT32、1/10000秒単位（照合済み） | 読む・書く行あり。Bulb・Time・1秒超は拒否 | 内側 |
| 絞り | `0x5007` UINT16、値/100（照合済み） | 読む・書く行あり | 内側 |
| ISO、ISO自動制御 | `0x500F` UINT16、`0xD054`か`0xD16A` UINT8（照合済み） | 読む・書く行あり（自動制御はOFFだけ） | 内側 |
| ISO自動制御の最大感度・最低シャッター速度 | `0xD183`・`0xD164`（名前のみ: ptp.h#L2618・#L2589）。値の表はconfig.c#L12561-L12563（D90の値で埋めた表。D810は未照合） | 行なし | 内側の見込み。ISO自動OFFが前提なので、揃える必要は薄い |
| 露出補正 | `0x5010` INT16、値/1000 EV（照合済み） | 読む・書く行あり（無効。ADR-0041の項目に入らず、別の決定が要る） | 内側 |
| 測光モード | `0x500B` UINT16、1〜4（照合済み） | 読む・書く行あり（上の改訂案） | 内側 |
| WBの種類 | `0x5005` UINT16（照合済み。値は上の改訂案のとおり） | 読む・書く行あり（上の改訂案） | 内側。蛍光灯の電球の型とオートの種類を決める別のプロパティは、公開の資料で確かめていない（**未確認**） |
| WBの色温度 | `0xD01E`。名前だけで、型と単位の出典なし（ptp.h#L2338、ptp.c#L6557）。CCP2のD810の説明は2500〜10,000 K・10 K刻み | 行なし | 内側。型・単位を実機の読み取りで確かめるまで書かない（案E） |
| WBの微調整 | `0xD017`〜`0xD01D`。型は本体ごとにINT8／UINT8／UINT16（config.c#L12331-L12347）。CCP2のD810の説明は琥珀-青0.5刻み・緑-マゼンタ0.25刻み・各方向6段 | 行なし | 内側。D810の型は未確認。型を実機の読み取りで確かめるまで書かない |
| WBのプリセットの選択 | 番号`0xD01F` UINT8、範囲、上流は書ける扱い（ptp.h#L2339、config.c#L12348）。意味（スロット番号か）は**未確認** | 行なし | 番号の選択は内側の見込み |
| WBのプリセットの白の中身 | `0xD025`〜`0xD029` UINT32。上流は書き込み関数なし、単位の記述なし（config.c#L12349-L12353） | 行なし。書く手段は確かめられていない | 書かない |
| WBのプリセットの名前（コメント） | `0xD020`〜`0xD024`、文字列（ptp.h#L2340-L2344） | 文字列は読み取りが拒否する | 入れない |
| WBを測る（Measure White Balance） | 公開の資料にあるのは操作の名前だけ: `0x9402`〜`0x9406`（ptp.h#L623-L627、vendor operation）。CCP2がこれを使うかは**未確認** | 送らない決まり（vendor operationを送らない） | 案Cで相談 |
| Picture Control（選択中の項目） | `0xD200`。番号のみ（ptp.h#L2702）、config.cに項目なし。型・値は**未確認** | 読む行あり（型はUINT16。実装の表に合わせた。実機の型は※未照合） | 選択は内側の見込み。型を確かめるまで書かない。編集は入れない |
| 色空間 | `0xD032` UINT8、0 sRGB・1 AdobeRGB（config.c#L12107、表はconfig.c#L4974-L4978） | 行なし | 内側 |
| Active D-Lighting | `0xD14E` UINT8。値の表は本体ごとに違う（D90系はconfig.c#L7589-L7597。D850は別の関数: config.c#L12467）。D810は**未照合** | 読む行あり | 内側。型と値を確かめるまで書かない |
| HDR | `0xD130` UINT8、On・Off（config.c#L12234） | 行なし | 入れない（撮影の動作が変わる）。Offのままを読んで確かめる側 |
| 長秒時ノイズ低減 | `0xD06B` UINT8、On・Off（config.c#L12137） | 行なし | 入れない（露光時間が伸びる。ADR-0041の「増える危険」の撮影の前提との衝突と同じ） |
| 高感度ノイズ低減 | `0xD070` UINT8、Off・Low・Normal・High（config.c#L12565。D90の値で埋めた表。D810は未照合） | 行なし | 内側の見込み。型と値を確かめるまで書かない |
| ヴィネットコントロール | `0xD0F7` UINT8、High・Normal・Moderate・Off（config.c#L12373、表はconfig.c#L8092-L8098） | 行なし | 内側。周辺の明るさに効く |
| 自動歪曲補正 | `0xD0F8` UINT8、On・Off（config.c#L12372） | 行なし | 内側。**幾何に効く**ので、校正した時と同じ値であることを前提にする |
| WB (LV)（モニター用） | `0xD1A7`（名前のみ: ptp.h#L2637） | 行なし | 入れない（写真に影響しない） |
| 画質・サイズ・記録先、フォーカス、ブラケティング、セルフタイマー、カスタム設定、日時、著作権、IPTCなど | — | 表に無い | 入れない（案Aの理由） |

- 「写すだけで足りる」物（測光、色空間、ヴィネット、自動歪曲補正、ADL、高感度NR、WBの種類で名前のある物）と、「PCで値を選ぶ必要がある」物（WBがプリセットの時の種類、色温度、微調整の値、プリセットの選択）がある。前者は、読むだけの表で両台が違うと分かった物から、「Aから写す」の枠に足せる（項目ごとに承認が要る）。後者は、本案の「選ぶ」の枠が要る。
- 番号の一覧表は上流のもので、D810の表ではない（出典の記録と同じ）。D810の型・値は、実機の読み取り（読むだけ）で確かめるまで書かない。

**案C WBのプリセットの扱い（所有者と相談。既定の案は置かない）**

CCP2はWBのプリセットを、**PCから白を測って保存先を選べる**形で扱う（案Aの表の「Measure White Balance」）。測る時は、本体を取扱説明書のとおりに構える操作が要る。プリセットのコメントの編集と保護もできる。アプリで同じことをするには、白を測る操作（vendor operation）を送る必要があり、今の決まり（`0x90C2`・`0x9207`ほかのvendor operationは送らない）の改訂が要る。

「両台で同じ白にそろえる」ための現実的な手順の案（どれもまだ決めない）:

1. **名前のある固定の種類にそろえる**: 両台をDaylight・Fluorescent・Tungsten・Flash・Cloudy・Shadeのどれかに書く（案D）。登録した白は使わない。今の仕組みで書ける。微調整が両台で違うと色は少し違う（微調整は別のプロパティ）。
2. **色温度の数値でそろえる**: 両台を同じ色温度にする。ケルビンで決められるので、1より揃えやすい見込み。型と単位の確認が先に要る（案E）。
3. **プリセットは各台で本体で測り、アプリは番号の選択だけ**: 白の測定は本体の操作にして、アプリは「どのプリセットを使うか」の番号（`0xD01F`）を両台で合わせる。vendor operationは要らない。ただし、同じ白を写して測った両台のプリセットが、同じ色になる保証はない。番号の意味と書けるかは未確認。
4. **アプリから白を測る（CCP2と同じ）**: 白い紙に両台を向け、アプリが両台に測定の命令を送る。同じ被写体を同時に測れるので、3より揃いやすい見込み。vendor operation（`0x9402`〜`0x9406`の名前が公開の資料にある。CCP2がこれを使うかは未確認）を送る決まりの改訂が要る。`0x9207`などと同じ種類の危険の議論を、別のADRで通す話になる。
5. **Aのプリセットの中身をBに写す**: 中身の`0xD025`〜`0xD029`は、公開の資料では書けない扱いで、単位も不明。成り立たない（※未成立）。

判断材料（見立て。決めるのは所有者）: 1・2は今の決まりの内側で、先に進められる。3は番号の意味が確かめられれば内側に入る。4は決まりの改訂が要るが、CCP2と同じ使い勝手で、Aの白を活かしたまま両台を揃えられる手段になりうる。5は成り立たない。上の改訂案の案2（AがPresetの時の(a)(b)(c)）は、この手順の選択と一緒に決める。

**案D 画面の形と、安全の決まりを両台に掛ける時の扱い**

1. 画面の形（案）: カメラごとの一覧。行は設定、列はCAM-AとCAM-B。各セルに「今の値」（読める形と生の値）と、選べる値の一覧。選べる値は、そのカメラが広告した値の一覧と、名前を確かめた値の一覧の両方に入るものだけ。自由入力は置かない。行ごとに「AをBにも入れる」の操作（今の「Aから写す」）を残す。変える予定の行には印を付ける。
2. 確定の画面: 台ごとに「今の値 → 書く値」を並べる。ADR-0038決定5の注意（自動では元に戻らない、1項目1回で再送しない）を最初の行に出す。Aを変えるので、基準のカメラが変わること、承認済みのcapture profileと食い違うと撮影が止まることも出す。**今の確定の画面は、窓の高さに入る行数（窓の最小の大きさで12行）に収める作りで、CCP2のように多くの設定を並べるには足りない**。一覧と確定の画面は、別の描画領域（スクロールのある一覧）にする必要がある（実装の論点）。
3. 書く順番: 台ごとに、Bを先、Aを最後（Aは合成とprofileの基準なので、最後に変える）。台の中は、表の順（露出モード → ISO自動OFF → ISO → シャッター → 絞り → WB → 測光 → ほか）。所有者はBが先・Aが最後に決めた（ADR-0041決定6）。
4. 今の安全の決まりを両台に掛ける: 命令は標準の`0x1016`だけ。各命令1回、再送なし、巻き戻しなし。書く前に、計画と**両台の前の値**を記録に書いてflushする（書けなければ1件も送らない）。両台とも、書く直前にLive停止・型・`GetSet`・広告された値を読み直す。書いた後に読み戻して一致／不一致／不明を出す。1件以上送った操作が一致で終わらなければ、撮影を止める。解けるのは、読み直して両台の止めの対象の項目がそろって一致した時だけ。再起動をまたぐ止めの扱いはADR-0038のとおり。台をまたぐ掛け金（先の台で失敗・不明になったら、後の台は書き込みで開かない）を使う。
5. **片方だけ変わった時**: Bが書けてAが失敗・不明なら、Bだけが変わった状態になる。画面は台ごとの結果を出す（「CAM-B: 一致（書いた）／CAM-A: 書いていない（または不明）」）。撮影を止める。自動では戻さない（前の値は記録にある）。解くのは、読み直して両台が揃った時だけ。続けるには、同じ操作をもう一度確定するか、本体で合わせる。Bの書き込みに失敗した時は、Aに1件も送らない。
6. 承認済みのcapture profileとの関係: 今のprofileの照合はWBを比べる（※要確認: `HardwareSingleCaptureProfileStore.cs`の記述による）。AのWBがPresetから別の種類に変わると、profileとの照合で撮影が止まる見込み。書いたことをprofileの承認の代わりにしない（ADR-0038不変条件6）ので、profileを承認し直す手順が要る。段Cの論点と同じ話で、本案では解かない。
7. 実機への書き込みは、承認と別に、対象（A・B）・項目・回数・中止の条件を承認してから行う（ADR-0030・0032と同じ扱い）。

**案E 色温度の数値指定（`0xD01E`）の型と単位を、読むだけで確かめる手順**

公開の資料には番号と名前しか無い。**番号は作らない・型は推測で確定しない**。すべて読むだけ（`0x1014`のPropDesc読み取り。書き込みは0）。

1. 段Aの読む表に、診断の行だけの項目として`0xD01E`（型は仮にUINT16、※仮定）を足す。型が違えば、本体が返した型つきで`type_mismatch`として出る（`0xD200`と同じ。合わせ込まない）。同じ形で`0xD01F`（UINT8）と、微調整の`0xD017`〜`0xD01D`も足す（型は本体ごとに違うので、実測の型つきで出す）。
2. 所有者が、**本体の操作で**WBを色温度の指定にして、本体の表示のケルビンを控える（アプリは書かない）。段Aの読み取りを1回流し、`0xD01E`の型・`GetSet`・形式・現在値・最小・最大・stepを見る。
3. 本体の色温度を別の値に変えて、もう1回読む。本体の表示（K）と現在値の対応から、単位と刻みを推定する。CCP2の説明（D810: 2500〜10,000 K、10 K刻み）と比べて、現在値がその範囲にあり、stepが10に当たるなら、単位はKと見てよい見込み（※推定。「確定」とは書かない）。
4. 微調整は、本体で琥珀-青と緑-マゼンタを動かして読み、範囲（各方向6段の見込み）と型を見る。
5. 両台で同じ手順を行い、同じ型・単位であることを確かめる。
6. 結果は、実機の値を書かずに、「型・単位・GetSet・書けるか」の結論だけを出典の記録に残す。公開の出典が無いまま、実機の測定だけで単位を確定する扱いにするかは、所有者の判断（承認の条件の「公開の資料だけ」との関係）。

色温度の数値指定を書く案は、型と単位が確かめられた後に、別の項目として改めて提案する。

**案F 段階の案（どの順で広げるか）**

0. **最初の段**: 「AからBへ写す」を使える所まで（上の改訂案の7項目。AがPresetの時の扱いは案2のとおり保留）。製品の表の行を有効にするのは、改訂の承認と実機の別承認の後。
1. **読むだけの表を広げる**（書き込み0）: 色空間・ヴィネット・自動歪曲補正・HDR・高感度NR・WBの微調整・プリセット番号・色温度・中央重点の範囲を、診断の行として足し、両台のどれが違うかを実機で読む。型は実測の型つきで出す。違う項目が分かってから、どれを揃えるかを決められる（案E）。
2. **WBの種類を選んで両台に書く**（案Dの画面の最小版: 一覧は1項目、両台に同じ値）。ADR-0041の最初の項目として扱う。案Cの1（名前のある固定の種類）で、Aがプリセットでも揃えられる。
3. **カメラごとに値を選ぶ**（CCP2に近い一覧）: ISO・シャッター・絞り・露出補正・測光などを、台ごとに選べるようにする。台ごとに違う値を書く計画は、gateの照合が重くなる（ADR-0041決定7）ので、項目ごとに承認。
4. **色温度の数値と微調整、プリセットの番号選択**: 案Eで型・単位が確かめられた後に、項目ごとに承認。
5. **アプリから白を測る**（案Cの4）: 決まりの改訂のADRを別に通した後。通らなければやらない。

各段に、承認（項目ごと）、securityの確認、偽の本体の試験、実機の別承認が要る。

**案G ほかのADRとの整理**

- 上の改訂案（5→7項目、Aから写す。Aは読むだけ）は、そのまま別に承認できる。Aにも書く部分は、ADR-0041（値を選んで両台に書く）の側に置く。ADR-0041は本書の末尾にある（Accepted。表の行は段ごとに開く。どの段まで開いているかは同ADRの冒頭に書く）。
- 本案の段2以降は、ADR-0041の「項目ごとに新しいADR」に当たる。項目ごとの案は、WBの種類（段2）、WB以外の写すだけの項目（段1の結果の後）、色温度と微調整（段4）、白を測る操作（段5、別のADR）に分ける。
- AGENTS.mdの例外の文は、各ADRの承認ごとに人の手の改定が要る。

**所有者に決めてもらう事**

1. 目標の形: 「CCP2のように、PCの画面でカメラごとに設定を選べる」を最終形とし、「Aから写す」をその上の便利な操作として残すこと。
2. **WBがプリセットの時の扱い**（案C）。上の改訂案の案2の(a)(b)(c)と、案Cの1〜5のどれで進めるか。既定の案は置いていない。
3. 段の順番（案F）。特に、段1（読むだけの表を広げる）を先に進めてよいか。
4. 書く順番: Bが先・Aが最後（本案）か、Aが先か。→ 所有者はBが先・Aが最後に決めた（ADR-0041決定6）。
5. 白を測る操作（vendor operation）を送る決まりの改訂を、別のADRで検討するか（案Cの4）。
6. 色温度の型・単位を実機の測定で確かめる案（案E）で進めてよいか。
7. 自動歪曲補正・ヴィネットのように幾何や周辺光量に効く項目を、揃える対象に入れるか（入れる場合は、校正した時と同じ値であることを前提にする）。
8. 一般的なカメラの設定と同じ範囲の見立て: 案Aの上の3タブの項目は、撮影者が本体でふつうに変える設定で、メーカーの制御ソフトで変えられる範囲の目安に入ると見立てる（CCP2の公開の説明で確かめた範囲。D810の可否が未確認の物は別）。本体の動作・寿命・firmware・記録先・カードには関わらない。Aに書くことで増える危険は、基準のカメラが変わること、承認済みのprofileと食い違って撮影が止まることで、壊す危険ではない。最終判断は所有者。
9. 実機の確認の別承認（対象・項目・回数・中止の条件）。最初はBだけの1回（※案）。

### 外す規則と外す範囲

本ADRが外すのは、下の表で「外す」とした行の、CAM-Bの5つのプロパティ（決定2）に書く部分だけ。段B（開発用プレビュー）と段C（本番の画面）で外す範囲が違うので、列を分けた。ほかの行の文面はそのまま効く。段Cの列は、段Cの前提条件が揃うまで効かない（今の文面が効く）。

| 規則 | 場所 | 段B（開発用プレビュー） | 段C（本番の画面） |
|---|---|---|---|
| `Do not change firmware or camera settings outside the documented test profile.` | AGENTS.md | 外す。開発用プレビューの中で、5つのプロパティをCAM-Bに書くことだけを例外にする | 外す。本番の画面の「写す」操作で、同じ5つをCAM-Bに書くことだけを例外にする。どちらの段もfirmwareとほかの設定は変えない |
| `This does not authorize capture, camera-setting writes, ...`（開発用のWPD二台ライブビューの文） | AGENTS.md | 外す。同上。ライブビューの経路（`AllowedD810PreviewRequest`）からは今までどおり書けない | 当たらない（開発用の文） |
| `No exposure/AF-mode setting writes, capture, or AF-point movement is included.`（#331のフォーカスの文。#426で、AF点の移動の部分は別の項目に分けた） | AGENTS.md | 外す範囲は露出モードをMにする書き込みだけ。AFモードの書き込みは禁止のまま。AF点の移動（0x9205）はこの行の範囲ではなく、#426の項目（AGENTS.md）が、クリックで置いた1か所への枠の移動だけを、専用のgateで1クリックにつき最大1回認める | 当たらない（開発用の文） |
| `it does not permit 0x9207, camera-setting writes, card deletion/format, ...`（AGENTS.mdのno-AFのSDRAM撮影を認めた文。前の下書きでは#343の文と書いたが、文の中にIssueの番号は無く、`docs/WPD_STILL_CAPTURE.md`の#332の文と読める。※要確認） | AGENTS.md | 外す範囲は5つのプロパティだけ。撮影の経路の中では書かない（決定6）。`0x9207`、カードの削除・フォーマット、画像の再利用、シャッターの自動の再試行は禁止のまま | 当たらない（開発用の文。製品の経路の撮影の命令は、本番の経路をWPDへ移すADR（未承認の下書き）で扱う） |
| `This adapter can never dispatch capture/property writes.`（`AllowedD810PreviewRequest`の注記） | `d810_preview.hpp` | 外さない。ライブビューのgateは`0x1016`を拒否したまま。書き込みは別のgateだけが通す（決定9） | 外さない。本番の経路のライブビューと撮影のgateも`0x1016`を拒否する作りにする（※案） |
| 段Aの読むだけのgate（`D810SettingsReadGate`。`0x1016`・WITH_DATA_TO_WRITE・WRITE_DATAを常に拒否） | 段AのAGENTS.mdの1行と`wpd_settings_read.hpp` | 外さない。段Aのgateは段Bの後も書けない作りのまま | 外さない |
| 「Phase 0ではカメラ設定を人が固定し、ツールは変更しない」と、表の「露出・WB・画質等の変更: 未実装。書込実装・実機試験は別途承認して一項目ずつ行う」 | `docs/D810_PC_CONTROL_CAPABILITIES.md` | 本ADRが表の行の「別途承認」に当たる。Phase 0のCLI（`sdk-status`など）は変更しないまま | 同じ。Phase 0のCLIは変更しないまま |
| 「アプリからカメラの設定を書かない。案内は人が設定を確かめる形にする」ほか3か所 | `docs/M2_AUTO_OVERLAP.md`（8.2節の表、9.2節のP3、11節の12、16節の採らなかった案の表） | 開発用プレビューでは「Aの設定をBに写す」を案内の先にしてよい、と読み替える | 製品の案内でも「写す」を案内の先にしてよい。文面は段Cの設計で作る |
| ADR-0036決定2（Proposed、保留）の2「カメラの設定を書き換える命令と、3命令以外のvendor operationも禁止のまま」 | 本書 | 外さない。ライブビューの例外を広げない。本ADRの書き込みは標準のPTPの`0x1016`で、vendor operationではない。別の例外として本ADRだけで扱う | 同じ |
| ADR-0014（`sdk-status`は読むだけ） | 本書 | 外さない | 外さない |
| ADR-0023の「撮影設定はread-onlyのままとし、write操作は別承認まで追加しない」 | 本書 | 外さない | 外す。本ADRを「別承認」とし、`DualCamera`の本番の画面に「写す」操作だけを足す。`SingleCamera`では書かない（写す相手が無いため、※案） |
| ADR-0024の「アプリはcamera settingを書き換えない」 | 本書 | 外さない | 外さない（`SingleCamera`の`CAM-A`の契約で、書かない）。capture profileとの照合との関係は段Cの論点 |
| ADR-0028の「camera setting writeなし」 | 本書 | 外さない | 外さない。SDKのCaptureRecoveryOnlyの経路の規則で、本ADRの書き込みは撮影のtransactionの外でWPDの経路だけで行う |
| `FR-CAP-005`の「WPD open中のSDK API、Live View、capture、enumeration、settings writeはすべて禁止」 | `docs/PRODUCT_REQUIREMENTS.md` | 外さない | 外さない。ADR-0028のSDK Module保持中の規則として読む（※読み方、所有者の確認事項）。本ADRの書き込みはWPDのsessionを1台ずつ開いて行う（決定6） |
| 対象外の「別契約が承認される前のアプリからの撮影設定write」 | `docs/PRODUCT_REQUIREMENTS.md` | 外さない（製品の経路の行） | 本ADRを「別契約」とし、5つのプロパティの「写す」だけを対象外から外す |
| `FR-UI-002`の「read-onlyカメラ設定」 | `docs/PRODUCT_REQUIREMENTS.md` | 外さない | 外す範囲は`DualCamera`の「写す」操作だけ |
| 「カメラ設定はread-onlyで、実機write契約が承認されるまで変更ボタンを提供しない」 | `docs/OPERATOR_UI_SPEC.md`（画面の構成の節） | 外さない | 外す。「写す」操作だけを置く。置き場所（`カメラ設定`の保守画面か、撮影ダッシュボードか）は※要確認 |
| 「本分類は`SingleCamera`での撮影設定write禁止を含む既存の常時禁止を緩和しない」 | `docs/OPERATOR_UI_SPEC.md`（フォーカス操作の節） | 外さない | 外さない |
| 「アプリはカメラの設定を書き換えません」、10節の表の「カメラの設定を、アプリから変える｜禁止」 | `docs/OPERATOR_GUIDE.md` | 外さない | 外す。段Cの開始と同じ変更で、操作者の手順を書き直す |
| 「アプリはカメラの設定を書き換えず、撮影直前に承認済みの capture profile との一致を確かめる」 | `docs/PILOT_CAPTURE_PROCEDURE.md` | 外さない | 前半だけ外す。capture profileとの一致の確認は残す |

追記（#351・#416、2026-12-07の所有者の決定。ADR-0050の「所有者の要件と決定」の11）: 上の表の段Cの列の「写す」は、撮影用アプリの「設置・校正」の「カメラの設定」（写す操作と選んだ値の書き込み。左右それぞれの5つ）と読む。段Cの列が効くのは、撮影用アプリで書き込みを有効にする変更（ADR-0050の決定9の追記の条件）から。それまでは今の文面が効く。`SingleCamera`の行（ADR-0024ほか）は変えない。

### 決定

**範囲の原則**（所有者の承認の条件、#416）: 下の決定1〜14は、すべてこの原則の内側で読む。

- 対象: 書き込みの対象は、カメラ本体の操作で撮影者がふつうに変える露出の設定（露出モード・ISO感度自動制御・ISO感度・シャッター速度・絞り）に限る。本体の動作や寿命に関わりうる設定、サービス用・調整用の項目、firmware、カスタムメニューの保存や初期化、時計、記録先、カードのフォーマット、清掃・ミラーアップ、そのほかここに挙げない項目は、書き込みの対象にしない。プロパティごとの扱いは決定2の表で固定する。
- 対象を足す時: 範囲の目安は、メーカーの撮影用の制御ソフトで撮影者が変えられる撮影の設定とする（所有者の方針、#416。※読み方、所有者に確認中）。目安の内側の項目でも、本体の動作や寿命に関わりうる項目は足さない。足す時は項目ごとに新しいADRにし、決定3〜14をすべて当てる。項目の番号と意味の根拠は、これまでどおり公開の資料だけとする（決定13、不変条件8）。
- 有効にする手段: 書き込みを有効にするか、どの宛先・項目・codeに書けるかは、リポジトリの中の固定の表（コンパイル時の定数）だけで決める（決定13）。表を変える手段は、レビューを通したcommitだけ。実行時のファイル・環境変数・レジストリ・コマンドラインの引数は、絞る方向（止める）にだけ効かせ、宛先・項目・値・codeを広げる向きには効かせない。絞る側の入力が読めない・壊れている時は、止める側に倒す。承認や「実機で確かめた」に見えるファイルを置いても何も有効にならないことを、試験で固定する（securityの確認、HIGH 1）。
- 値: 書くのは、CAM-B自身が受け付けると広告した値の一覧（PropDescのEnumなら値の一覧、Rangeならmin〜maxでstepに乗る値）にある値だけ。Rangeの`step`が0以下の時と、FormFlagがNoneの時は書けない扱いにする。一覧に無い値、範囲の外の値、シャッター速度のBulb（`0xFFFFFFFF`）・Time（`0xFFFFFFFD`）、長時間の露光になる値は、gateが送る前に拒否する（送信0）。長時間の露光とみなす上限の秒数は所有者が決める（※要確認）。決まるまでの既定はコードの定数で置き、未定を上限なしと扱わない（※案: 1秒）。Bulb・Timeは、決定13で選んだcodeの符号化で判定する。決定2〜4はこの値の条件を引く。
- 命令: 書き込みに使う命令は、標準のPTPの設定の命令（SetDevicePropValue `0x1016`）だけ。`0x90C2`（ChangeCameraMode）を含むvendor operationと`0x9207`は送らない（決定2・14）。書くために別の命令が要ると分かった時は、例外を広げずに止める（決定14）。

1. **範囲と段**: 書き込みは次の2つの段で入れる。どちらの段も、同じgate（決定9）、同じ5つのプロパティ（決定2）、同じ条件（範囲の原則と決定3〜14）で書き、段ごとに条件を緩めない。
   - 段B（開発用プレビュー）: 既定OFFのCMake option `A0_BUILD_WPD_DUAL_PREVIEW`を付けたビルドの開発用プレビュー`A0CameraStitcher.WpdDualPreview`の中で書く。書き込みの経路（設定の読み書きのchannel、決定9のgate、「写す」の操作）は、`A0_BUILD_WPD_DUAL_PREVIEW`とは別の既定OFFのbuild optionの内側に置く。OFFのbuildには、書き込みのchannelも「写す」の操作も入らない（securityの確認。optionの名前は段Bの設計で決める、※要確認）。実機に向けるbuildでこのoptionをONにするのは、段Bの前提条件の「実機に書く前」が揃った後だけ。
   - 段C（本番の画面）: 本番の画面（OperatorShell）の`DualCamera`から、操作者が同じ「写す」操作で書く。書く処理は本番の経路のWPDの実装の中に置く（※前提: 別のADRの承認。本番の経路をWPDへ移すADRは未承認の下書き、#351）。段Cは、段Bを終え、本番の経路がWPDに移り、製品の経路の実機の受入を通った後に始める（※仮定。所有者の回答（#416）で下書きの案として示された順）。gateとカメラのI/Oは、leaseを持つprocess（Camera Agent）だけに置く（段Cの前提条件の(a)）。
     - 追記（#351・#416、2026-12-07の所有者の決定。ADR-0050の「所有者の要件と決定」の11）: 段Cの操作は「写す」だけでなく、開発用プレビューと同じ「カメラの設定」（ADR-0041の選んだ値の書き込みを含む）になった。置き場は撮影用アプリの「設置・校正」。書けるのは左右それぞれのISO・シャッター速度（1秒まで）・絞り・WBの種類・測光の5つだけで、露出モードとISO感度自動制御は段Cでは書かない。書く処理はCamera Agentの中で、開発用プレビューと同じ共有の部品で動く。画面からCamera Agentへ設定の値そのものは送らず、送るのは台・項目・一覧の何番目かだけ（番号を値に戻すのは、Camera Agentが自分でカメラから読んだ一覧）。段Cを始める時期は、上の「段Bを終え…製品の経路の実機の受入を通った後」を改め、段Cの前提条件と論点の追記のとおり。
   - どちらの段も、SDKの経路、Phase 0のCLI、`SingleCamera`には入れない（`SingleCamera`は※案）。書き込み用のコマンドラインの入口は作らない。段Bの入口は画面の「写す」操作だけ。段Cでは、画面の「写す」操作がCamera Agentのprotocolを通るので、Agentのprotocolも入口になる。段Cの操作は新しいschemaにし、確定した計画の識別子を必須にし、Agentが受けた時に決定3〜14の条件をすべて見直す（Agentのpipeは対話ログオンのSIDだけに開き、remoteを拒否するが、同じログオンのprocessからは呼べるため）。
2. **書いてよいプロパティと値**（code ごとにgateで固定する。M-3）:
   - 露出モード（`0x500E`）: M（値1）だけ。Bが`GetSet=1`を返した時だけ書く。
   - ISO感度自動制御（`0xD054`、候補`0xD16A`）: OFF（値0）だけ。
   - ISO（`0x500F`）、シャッター速度（`0x500D`）、絞り（`0x5007`）: Aから読んだ値で、範囲の原則の値の条件に合うものだけ（シャッター速度のBulb・Time・長時間の露光は拒否）。
   - WB（`0x5005`）、測光（`0x500B`）、露出補正（`0x5010`）、ピクチャーコントロール（`0xD200`）、アクティブD-ライティング（`0xD14E`）は読むだけ。
   - 上の表に無いプロパティと任意のプロパティは書かない（範囲の原則の対象）。カードの削除・フォーマット、firmware、通信の設定、カスタムメニュー全般（c4を含む）の命令、`0x9207`、ChangeCameraMode（`0x90C2`）は送らない。
3. **向きと値の出どころ**: AからBへだけ写す。B→Aの向きと、操作者が項目ごとに値を選ぶ入力は作らない（所有者の決定、#416・#351。値を選ぶ機能は、入れるなら将来の別のADRで扱う）。書く値は、確定した計画（決定5）の値だけ。計画はAから読んだ値から作り、範囲の原則の値の条件（Bが返したPropDescの一覧にある値）に合う値に限る。確定の後、最初の`0x1016`の前に、同じ操作の中でAの値とBのPropDescを読み直す。読み直した値が計画と1つでも違えば、1件も送らずに止め、計画を作り直す（操作者がもう一度確定する）。読み直した新しい値を書くことはしない（操作者が確かめていない値になるため）。
4. **写す条件**: AがM（`0x500E`=1）、ISO感度自動制御がOFF、シャッター速度がBulb・Timeでない時だけ写す。満たさなければ1件も送らず、満たさない項目を画面に出す。ISO・シャッター速度・絞りをBに書くのは、Bの露出モードがMで、BのISO感度自動制御がOFFになっていることを読み直して確かめた後だけ（M-3）。
5. **書く順番**: 露出モード → ISO自動OFF → ISO → シャッター速度 → 絞り。差のある項目だけを書き、差が無ければ何も送らない。送る前に、項目・Bの今の値・書く値の一覧を操作者に見せ、操作者が確定した時だけ書く。自動では前の値に戻らないことを、確定の画面に必ず出す。gateが持つのは、確定した計画（codeと値の組）だけで、Armできるのは確定した計画にある(code, 値)の組だけ（M-3）。計画に無い組のArmは送信0で拒否する。
   - 読む段と書く段を分ける。読む段（期限30秒、※仮）でAとBを読んで計画を作り、sessionを閉じる。操作者が確定するのを待つ間はsessionを開いておかない。確定の後に書く段（期限60秒、※仮）を始め、決定3の読み直しから進める。
6. **書いてよい時**: 両台のLiveが止まりworkerがjoinしてsessionがClose済みで、Bの`0xD1A2`（Live状態）を読んで0の時だけ。撮影のtransactionが無く、停止要求が無く、期限内であること。`Capturing`・`Stitching`の間は「写す」を無効にする。カメラを使う処理の持ち主（なし／Live／撮影／設定）を1つのatomicで表す（M-4）。持ち主が移る時は、今の値を比べてから入れ替える（compare-and-swap）。持ち主になれなかった要求は送信0で拒否する。設定の操作中はLiveの再開、Discover、撮影、AFを受け付けない。段Cでは、この値をカメラのI/Oを持つprocess（Camera Agent）の1か所だけに置き、2つの経路（SDKとWPD）が残る間はSDKのModuleの保持（ADR-0028）も持ち主に含める（段Cの前提条件の(a)・(f)）。AとBを同時に開かない。lease の下で、Aを開いて読み直して閉じ、それからBを開く。開く時は登録済みのidentityと照合し直す。
7. **1回だけ送る**: 各命令は1回だけ送る。再送、自動の巻き戻し（前の値に書き戻すこと）はしない。途中の項目で失敗したら、残りの項目は送らない。1回の「写す」操作で、1つのcodeに書くのは1回まで（M-1）。
8. **読み直しと撮影の停止**: 各項目を書いた後にBのPropDescを読み直し、今の値が書いた値と一致するかを確かめる。結果は一致／不一致／不明の3つにする（M-2）。「送った」は、`0x1016`のbeginをtransportに渡した時点とする。渡す処理が例外で終わった場合も送ったに数える（撮影のchannelが`0x90C0`をExchangeの前に「試みた」にするのと同じ作り。`wpd_still_capture.hpp`の`Dispatch`）。1件以上送った操作が一致で終わらなければ、二台撮影とA・Bの単独撮影のボタンを無効にし、撮影の要求（`RequestCapture`）でも拒否する。戻すのは、操作者が「読み直す」を押して、5項目すべて（決定2で書く5つ。計画にあった項目だけではない）がAとBで一致した時だけ（所有者が下書きを見て確かめた条件、#416。「次の『写す』が一致で終わった時」は戻す条件に入れない）。結果が「不明」「未確認」の間は「写す」を無効にし、「読み直す」で状態が分かった後だけ押せるようにする。
   - 段B: ウィンドウを閉じると停止は解ける（所有者の決定5。段Bだけに限る、#416・#351）が、終わりの記録が無い操作は次の起動で「未確認」と出す（決定11、M-8）。
   - 段C: 止めはOperatorShellとCamera Agentの再起動、Agentの寿命切れ、照合の失効をまたいで持ち越す。解けるのは読み直して5項目が一致した時だけ（所有者の決定、#416・#351。段Cの前提条件の(b)〜(d)）。
9. **gateを分ける**: 書き込みは、設定の読み書き専用のchannelと、新しいgate（設計の案の名前は`D810SettingsWriteGate`）だけが通す。既存の許可リスト`AllowedD810PreviewRequest`は広げず、ライブビューのworkerは構造上`0x1016`を送れないままにする。段Aの`D810SettingsReadGate`も書けない作りのまま残す。段Cでも同じgateを使い、本番の経路の撮影とライブビューのgateに`0x1016`を足さない。gateは1つのsessionに1つの状態機械（Idle／ReadOpen／WriteBegun／WriteSent／Retired）とし、次を守る（M-1）。
   - `0x1016`のbeginを渡す前にArmを消費して世代を進める。書き込みのENDの後は世代を進め、次の`0x1016`の前にLiveの状態とPropDescの読み直しをgate自身が強制する。
   - transfer の context は、gateがbeginの応答から持つ。WRITE_DATAは、通した`0x1016`の直後の1回だけ受け付け、NUM_BYTES_TO_WRITE、TRANSFER_DATAの要素数、中身の3つを、計画の値の符号化と完全一致で比べる。データ長は型（UINT8・UINT16・UINT32）と一致させる。
   - operation番号と引数は32 bit全体で比べ、命令の種類（データ相なし／読み取り／書き込み）をoperationごとに固定する。
   - 失敗、結果不明、Cancelの後は、そのsessionで`0x1016`を送らない（Retired）。
   - 段Aの読み取りのgateの「本体が明示に拒否した時はIdleに戻って次へ進む」は、読むだけの命令の性質で、書き込みのgateに持ち込まない（securityの注意、#416）。書き込みでは、本体の拒否・応答の欠落・例外・タイムアウトのどれも「適用されなかった」を意味しない。そうなった項目の結果は「不明」とし（決定8）、gateはRetiredにする。その操作の残りの項目は送らない（決定7）。読み直しは結果を確かめるためだけに行い、読み直した後も次の項目へは進まない。失敗した項目を飛ばして次の項目を書くこと（項目をまたぐ前進）は許さない。AとBが食い違ったまま残るため（決定7）。
   - WRITE_DATAで1 byteでもデータを送った後の拒否は、応答のcodeにかかわらず常に閉じる（読み取りのgateの、データの無いtransferの拒否を終わりとみなす扱いと逆）。拒否を判定する関数は、読み取りのgateのもの（段Aの`IsExplicitMtpRejection`）と共有しない。
   - 書き込みのchannelは、identityの読み取りのほかにWPDのContent・Properties・ResourcesのAPIを使わない。WPDのpropertyのAPI（`IPortableDeviceProperties::SetValues`）で設定を書く道を作らない。カードの列挙・削除・objectの作成を構造上呼べない作りにする。
10. **期限**: 読む段を30秒、書く段を60秒（どちらも※仮）の期限で囲む（決定5）。操作者が確定するのを待つ時間は、どちらの期限にも含めない（待つ間はsessionを開いていないため）。`0x1016`のbeginは、書く段の残り時間が、残りの項目の数だけの書き込みと読み直しに余裕を足した長さ以上ある時だけ通す。この余裕の値は段Aの実機の読み取りの時間から決める（※要確認）。beginを通した後のWRITE_DATAとENDは操作の期限で切らず、I/Oのwatchdogだけで縛る（M-6。データ相の途中で切ると本体が次の命令を受け付けなくなることがあるため。`ContinuePreviewFrame`と同じ考え方）。watchdogは、開発用の撮影と同じく、I/Oが12秒止まったらCancelを1回送る（`wpd_dual_preview_main.cpp`。値は※仮）。watchdogが働いた項目の結果は「不明」とする。
11. **記録**: 最初の`0x1016`の前に、計画（項目と書く値）とBの前の値を操作PC-1の中のprivateな記録に書き、OSのバッファの先まで書く（`FlushFileBuffers`かwrite-through）。この記録が書けなければ1件も送らない。各項目の後に、読み直しの値と結果（一致／不一致／不明）を足し、操作の終わりの行を書く。途中の項目や終わりの行が書けなければ、その操作の結果を「不明」とし、撮影を止める（決定8）。終わりの行が無い操作は「未確認」とし、次の起動時と読む画面に出す（M-8）。記録の項目はalias、項目、前の値、書いた値、読み直しの値、結果、時刻、操作ID。device ID、serial、digest、transferのcontext、生のbytesは書かない。記録は公開リポジトリとIssueに載せない。置き場所は`%LOCALAPPDATA%\A0CameraStitcher`の下にする（push前の漏れの検査`scripts/Test-ReplayFixtureLeak.ps1`がその下の記録を針にするため）。段Bと段Cで同じ記録を共有する（段Cの前提条件の(d)）。下の段は、その下のどのフォルダにするかを段Bの設計で決める（※要確認）。
12. **終わり方**: ウィンドウを閉じる時は、停止の旗を立て、設定のworkerの終わりとBのCloseを待ってからleaseを手放す（M-5）。停止の旗は操作ごとの専用のもので、立てたら戻さない（M-4）。
13. **codeの固定と、有効にする表**: ISO感度自動制御のcode（`0xD054`か`0xD16A`）と、シャッター速度のcode（標準の`0x500D`かNikon独自の`0xD100`）は、段Aの実機の読み取りで確定した1つだけを、リポジトリの中の固定の表（コンパイル時の定数）に入れる。実行時に候補を探したり、片方が失敗したらもう片方へ切り替えたり、ファイルや引数でcodeを選んだりしない（M-7、securityの確認のHIGH 1）。
   - 書き込みを有効にするか、どの行を有効にするかも、この表だけで決める。有効にする手段は、表を変えるcommit（レビュー付き）だけ（範囲の原則の「有効にする手段」）。
   - codeが確定して表にcommitされるまで、ISO感度自動制御とシャッター速度の行は無効にし、仮の既定のcodeを置かない。決定4はBのISO感度自動制御を確定したcodeで読むので、それまではISO・シャッター速度・絞りも書けない状態が正しい。
   - 表の各行は、宛先（CAM-Bだけ）、code、型、書いてよい値の条件、確かめた機種とfirmwareの版を持つ（機種と版は※案。版の文字列は機体を特定しない）。本体の機種か版が表と違えば書かない。
   - 項目が本体で書けるかは、記録やファイルで判断しない。書く直前の読み直し（決定3）で毎回、PropDescの型が表と一致すること、`GetSet=1`であること、FormFlagがEnumかRangeであることを確かめ、1つでも外れれば送信0にする。書く値と型は、同じ操作の中で読み直したPropDescからだけ取る。
   - 公開の資料の表はメーカーごとで、機種ごとではない（`third_party/PTP_PROTOCOL_REFERENCES.md`）。取り違えたcodeがD810では別の意味を持つおそれがある（※未検証）。codeを実機の読み取りで1つに確定させるのはこのため。
   - `0xD100`の値の符号化（Bulb・Timeの印と値の単位）は、出典の記録に無い（※要確認）。`0xD100`を選ぶ時は、その出典を記録（段Bの前提条件8）してから有効にする。
14. **露出モードを書けない時**: Bが`0x500E`に`GetSet=0`を返した時や、書き込みを拒んだ時は、露出モードを書かずに操作を止め、「本体でMにしてください」と案内する（所有者の決定6）。公開の資料（digiCamControl、libgphoto2の`_put_Nikon_Bulb`）では、Nikonは露出モードを書く前にChangeCameraMode `0x90C2`を送っている（#416の設計）。`0x90C2`は送らない。書くために`0x90C2`や別のvendor operationが要ると分かっても、例外を広げずにそこで止め、改めて所有者の判断を仰ぐ。

### 段Bの前提条件

段Bの前提条件は、下の1〜8を3つの時点に分けて求める（securityの確認、MEDIUM 1）。所有者の承認の2（段Bを継ぎ目の位置合わせと並行して進めてよい。gate、撮影の止め、偽の本体を使う試験までを先に実装する）は、時点(i)の後の実装と試験を認めたものと読む。所有者の決定の8（本ADRのAccepted、AGENTS.mdの改定、securityのgateのレビューの後に着手する）は、この承認で、実装と偽の本体の試験については改められたと読む（※読み方。所有者に確認する。確認が取れるまでは、この安全側の読み方で扱う）。どの時点でも、前の時点の条件は満たしたままにする。

- (i) 実装と偽の本体の試験を始める前: 1と5。5は、偽のtransportの試験で固定する受入基準で、試験は実装と一緒に作る。
- (ii) mainに入れる前: 4（gateの設計レビュー。統合前のコードのレビューで兼ねてよい）。加えて、2（AGENTS.mdの改定）か、書き込みの経路を既定OFFのbuild option（決定1）の内側に閉じることの、どちらか。
- (iii) 実機に書く前: 2・3・7・8のすべて。(ii)でbuild optionを選んだ場合も、実機に書く前には2が要る。6は、試験の部分を(ii)までに、実機の部分を実機の受入で確かめる。

1. 本ADRがAcceptedになっている（#416で満たした）。
2. AGENTS.mdが、下の「改定の対象」の方向で人の手で改定されている。
3. 段Aがmainに統合され、実機の読み取り（`--settings-read-diagnostics`）で次を確かめている。`0x1014`の応答が`0x2001`か、`0x500E`・`0x500D`・`0x5007`・`0x500F`の`GetSet`と一覧、ISO感度自動制御が`0xD054`と`0xD16A`のどちらに答えるか、`0xD100`の有無、ISO・シャッター速度が本体の表示（EXIF）と一致するか。決定13のcodeはこの結果で決める。
4. securityの設計レビューの指摘M-1〜M-8が、gateの設計と試験に入っている（対応は決定の各項に書いた）。LOWの10件（撮影の起動点でも停止を確かめる、ボタンの処理の中で条件を見直す、Aを読むだけにする仕組みを型で固定、長い露光を写さない、受け付けない状態、試験の掃引、記録に出さないもの、段Aの分のAGENTS.mdの1行、実機の受入は1項目から、書き込みを外せるbuild option）は段Bの中で扱う。
5. 偽のtransportの試験で、#416の受入基準を固定している。許可外のプロパティ、PropDescに無い値、Live中・停止未確認・撮影中、単独や2回目のWRITE_DATA、データ長違いを、送る前に拒否する（送信0）。読み直しの不一致で撮影ボタンが無効になり、再試行しない。途中の失敗で残りを送らない。期限切れ・停止要求の後に新しい`0x1016`を送らない。差が無ければ送信0。ログに識別子が出ない。`AllowedD810PreviewRequest`は`0x1016`を拒否したまま。既存のCTestがRelease・Debugで合格する。
6. 書いた後に本体が送る`DevicePropChanged`（`0x4006`）は、今の`wpd_still_capture.hpp`のまま読み飛ばしてよい。書いた後にBの値が変わったことを見つける手段にはしない。それは撮影の直前の照合で5項目を読むこと（段Cの前提条件の(e)）を正とする。段Bでは、`0x4006`で次の撮影のpreflightが拒否しないことを試験と実機で確かめる。
7. 実機の受入の前に、対象（CAM-B）、項目、回数、中止の条件を別に承認する（ADR-0030・0032と同じ扱い）。LOWの指摘のとおり、最初は1項目から始める案（※案）。本ADRの承認は実機の受入の承認を含まない。
8. 本ADRで使う番号・意味・手順（`0xD054`か`0xD16A`、`0xD100`、`0x90C2`の扱い、書く順番、PropDescの読み方）の出典が、`third_party/PTP_PROTOCOL_REFERENCES.md`に公開の資料の固定のcommitの行のアンカーで記録されている。段Aのブランチの版には番号・型とPropDescの読み方の分があり、`0x90C2`の扱いと書く順番の出典はまだ無い（※要確認）。

### 段Cの前提条件と論点

段Cは次がすべて揃うまで始めない（※案。順番は所有者の回答の※仮定による）。

1. 段Bが上の前提条件のとおりに実装され、開発用プレビューで、別に承認した実機の確認を終えている。
2. 本番の経路の撮影とライブビューをWPDへ移すADRがAcceptedになり（※前提: 別のADRの承認。本ADRの承認の時点では未承認の下書き、#351）、本番の経路の撮影とライブビューがWPDに移り、製品の経路の実機の受入を通っている。
3. 下の「改定の対象」の段Cの行を承認し、AGENTS.mdを人が改定し、操作者向けの文書（`docs/OPERATOR_GUIDE.md`ほか）を書き直している。
4. securityの設計レビューを、本番の画面に広げた設計（下の論点を含む）でもう一度通している。M-1〜M-8の対応は、段Bと同じgateをそのまま使うことで引き継ぐ。
5. 本番の画面からの書き込みの実機の受入を、対象・項目・回数・中止の条件を決めて別に承認している（ADR-0030・0032と同じ扱い）。段Bの実機の確認は段Cの受入に数えない。
6. 次の(a)〜(h)を設計と試験に入れている（securityの確認、MEDIUM 5）。どの論点をどう解いても、この安全側の要件は守る。
   - (a) 書き込みのgateとカメラのI/Oは、leaseを持つprocess（Camera Agent）だけに置く。WPFはWPDを開かず、確定した計画の識別子だけを送る。
   - (b) 撮影の止めの正本は、ディスクに残る記録（決定11）とする。Agentは起動の時と撮影の要求を受けるたびに記録を読み、未解決の書き込みがあれば撮影を拒否する。記録が読めない・壊れている時も拒否する。記録を消すと止めが解ける作りにしない（securityの確認、MEDIUM 2）。記録が無いことを「未解決なし」と読まない。例えば、未解決の印を記録とは別の所（製品のjournalなど）にも残し、どちらかが未解決を示すか、どちらかが読めない時は拒否する（※案）。撮影の直前の照合(e)は、記録が消えたり書き換えられたりした時の最後の守りになるので、必須のまま残す。WPFのBlockerは表示のための写しとする（今の`CameraStateRequiresInspection`と同じ扱い。`src/m3/Foundation/OperatorWorkflow/OperatorWorkflowModel.cs`）。
   - (c) 止めは、Agentの寿命切れ（最長10分。`DualCameraAgentLifecycle.cs`の`AgentMaxLifetime`）、AgentやOperatorShellの再起動、照合の失効（`FR-CAP-002`）では解けない。解くのは読み直して5項目が一致した時だけ（所有者の決定、#416・#351）。止めをAgentのmemoryだけに持つと、10分以内に消えるため。
   - (d) 段Bと段Cで記録を共有する。開発用プレビューで未解決の書き込みを残したまま本番の画面を開いても、撮影は止まったままにする。
   - (e) 撮影の直前のprofileの照合（ADR-0024。WPDの経路での照合の作りは、本番の経路をWPDへ移すADRで決める）で、書き込みの対象の5項目を両台とも読む。Aの値がprofileから外れていた時に、その誤りをBへ写したまま撮影に進まないため。今の画面の`SettingsMismatch`のBlockerを、WPDの経路でも効かせるための条件。
   - (f) 2つの経路（SDKとWPD）が残る間は、持ち主の値（決定6）にSDKのModuleの保持（ADR-0028）も含める。
   - (g) 書き込みの操作は、段Cの受入を通るまで、製品のbuildとAgentのcapabilitiesで既定OFFにする。
   - (h) Agentの残りの寿命が、書く段の期限（決定10）に余裕を足した長さより短い時は受け付けない（撮影の受付に残り185秒を求める`FR-CAP-002`と同じ考え方。余裕の値は※要確認）。
   - 操作者の誤操作については、`Capturing`・`Stitching`の間は「写す」を無効にし（決定6）、自動では元に戻らないことを確定の画面に必ず出す（決定5）。
7. 段Bの前提条件の8（出典の記録）を満たしている。

本番の画面に広げた時の残りの論点（段Cの設計で決める。どれも※要確認）:

- 名前の出し方: 操作者の通常の画面はCだけで、CAM-A・CAM-Bの名前を出さない（ADR-0036決定1の6）。「AからBへ写す」を操作者にどう示すか（左・右など位置の言葉にするか、`カメラ設定`の保守画面にだけ置くか）。
- 状態ゲートへのつなぎ方: (b)の記録の写しを、`OperatorActionAvailability`と`FR-UI-002`の状態ゲートにどうつなぐか。終わりの記録が無い操作の「未確認」（M-8）を本番の画面のどこに出すか。
- 承認済みのcapture profileとの関係: Bへ写した後のBの値がprofileと違えば、撮影は止まる。写す操作とprofileの承認の順番、写した後にprofileを承認し直すか（不変条件6のとおり、書いたことをprofileの承認の代わりにしない）。
- 写す間の表示: 写す間はLiveを止めるので、製品のC（ADR-0036決定1）の表示が古くなる。その間の表示の扱い。
- 承認済みのcapture profileの露出モード: 文書の間で書き方が割れている。本書のADR-0024の周りの記述とコードの注記（`src/m3/OperatorShell/Hardware/HardwareSingleCaptureProfileStore.cs`の`ExposureMode(S)`）はS、`docs/CURRENT_STATUS.md`と`docs/`の引き継ぎの文書の1つはM。コードはSDKの経路の値を比べていて、その値の意味は確かめていない（※要確認）。段Cの前に確かめる。profileがSなら、決定4により段Cの「写す」は使えない。
- 記録: (b)の記録を製品の記録（journal）と同じ所に置くか、別のprivateな記録にするか。どちらも`%LOCALAPPDATA%\A0CameraStitcher`の下（決定11）。

追記（#351・#416、2026-12-07の所有者の決定。ADR-0050の「所有者の要件と決定」の11）: 所有者は、段Cを撮影用アプリの「設置・校正」の「カメラの設定」として決め、実機で初めて試す時期を改めた。上の前提条件と論点は、次のように読む。

- 前提条件の2の「製品の経路の実機の受入を通っている」は、所有者が改めた。撮影用アプリで書き込みを実機で初めて試すのは、撮影用アプリの撮影を実機で確かめる回の後半で、その回の撮影の確認（アプリで撮影・画像のマージ・映像でずらした分だけ画像もずれる事・画像の出力）を先に済ませた後。撮影用アプリの撮影の実機の確認が全部済むのは待たない。
- 前提条件の4と6の(g)は、次の形で満たす。既定のbuildには書き込みの処理を入れず、専用のbuildの時だけ入れる。有効にする変更は、securityのレビュー（実装を読みHIGH 0）を通り、開発用プレビューと撮影用アプリが同じ読みと同じ選択から同じ計画・同じ書き込み・同じ文になる事の試験が通った後にだけ、mainに入れる。
- 前提条件の6の(a)の「確定した計画の識別子だけを送る」は、選んだ値の書き込みが入ったので、「設定の値そのものは送らない」と読む。撮影用アプリの画面が送るのは、どの台の・どの項目の・一覧の何番目か、と押下だけ。番号を値に戻すのは、Camera Agentが自分でカメラから読んだ一覧。
- 前提条件の5（実機の受入の別の承認）: 所有者に見せた初めて使う時の手順の案（読むだけ → 右のISOを1段（1件）→ 左のISO（1件）→ 左の設定を右に写す（5件まで）→ 選んだ値で元に戻す（10件まで）。合わせて20件まで。「一致」以外が出たらその日の書き込みはやめる。押すのはすべて所有者）は、ADR-0050の「所有者の要件と決定」の11。実機で使う回ごとの所有者の合図は、ADR-0050の「載せる順」の後の段落のとおり。
- 論点の「名前の出し方」は、置き場を撮影用アプリの「設置・校正」とし、表と名前は開発用プレビューと同じ「カメラの設定」で決まった。
- 論点の「承認済みのcapture profileとの関係」は、書いて設定が変わると前の［この設定で承認］は使えなくなり、次の撮影の前にもう一度承認する形で決まった。左右で値が違う時は、今と同じく警告を出して撮影できる（ADR-0039決定7の左右差の警告の追記）。
- 追記（#458、2026-12-16の所有者の決定。ADR-0050の「所有者の要件と決定」の23）: 上の「次の撮影の前にもう一度承認する形」は、所有者が改めた。書いて設定が変わった後も、承認し直すまで撮影を止める事はしない。両台撮影は進め、シャッターを渡した時は結果に「承認した撮影の設定と違う設定で撮った」警告の行を出す。承認し直すかは操作者が選ぶ。書き込みを確定する押下（`ConfirmWrite`）をCamera Agentが受けた時は、画面に出している読んだ設定を消し、次の撮影で読み直す。書き込みが確かめた一致で終わらなかった時の止め（［設定を読み直す］で一致を確かめるまで撮らない）は変えない。
- 残りの論点（状態ゲートへのつなぎ方、写す間の表示、承認済みのcapture profileの露出モード、記録の置き場）は、段Cの設計で決める（※要確認）。

### 実機の受入で必ず確かめる項目

段B（前提条件7の別の承認の後）:

1. 段Aの読み取り（前提条件3の項目: `0x1014`の応答、`GetSet`、ISO感度自動制御のcode、`0xD100`の有無、EXIFとの一致）。
2. 1項目から始める。書いた後のPropDescの読み直しが一致し、次の二台撮影のEXIF（ExposureTime・FNumber・ISO・露出モード）がAと一致すること。
3. 露出モードを`0x90C2`なしで書けるか（`GetSet`と応答のcode）。書けない時は、ほかの項目を1件も送らずに止まり、案内が出ること。
4. 書いた後の`0x4006`で、次のpreflightが拒否しないこと。
5. 書いた値が、電源を入れ直した後も残るか（※未検証）。
6. 書き込みのデータ相の途中での失敗（別に承認した1回。例えばUSBを抜く）で、結果が「不明」になって撮影が止まること。終わりの行の無い操作が、次の起動で「未確認」と出ること。その後、カメラが次の命令を受け付けるか。
7. 設定の操作中はLiveの再開と撮影が拒否され、Live中と撮影中は「写す」が拒否されること。
8. 記録にdevice ID・serial・digest・context・生のbytesが無いこと。push前の漏れの検査が通ること。

段C（段Bの項目に加えて）:

9. 未解決の書き込みがある時、Agentの寿命切れ・Agentの再起動・OperatorShellの再起動の後も撮影が止まったままであること。
10. 開発用プレビューで未解決の書き込みを残した後に本番の画面を開いても、撮影が止まること。
11. Bの5項目がprofileから外れていれば、撮影の直前の照合で撮影が止まること。

### 守る不変条件

1. ライブビューのgate（`AllowedD810PreviewRequest`）と段Aの読むだけのgateは`0x1016`・WITH_DATA_TO_WRITE・WRITE_DATAを拒否したまま。書き込みを通すのは決定9のgateだけ。段Cの本番の経路のライブビューと撮影のgateも`0x1016`を通さない（※案）。
2. 書くのはCAM-Bの決定2のプロパティだけ。Aには書かない。Aは読むだけで、読むだけであることを型で固定する（LOWの指摘、※案）。
3. Liveの最中と撮影のtransactionの中では書かない。設定の操作中はLiveも撮影も始めない。
4. no retry。命令を再送せず、自動で前の値へ戻さず、失敗した項目の後を送らない。
5. 一致を確かめるまで撮影しない。不一致・不明は撮影の停止で終える。
6. 設定を書いたことを、合成の品質、校正の合格、承認済みのcapture profile（ADR-0024の30日profile）の代わりにしない。製品の撮影の前の照合（ADR-0024）は今のまま。
7. 実カメラの識別子を記録・画面・ログ・公開リポジトリ・Issueに出さない。
8. 識別子と符号化は公開の資料（libgphoto2・digiCamControlの固定commit）で確かめ、コードを写さない。Nikon SDK同梱のMTP仕様書は使わない（#292・#326・#351の約束）。

### PTPの命令とプロパティ（出典と確定の状態）

命令は標準のPTPのGetDevicePropDesc（`0x1014`）、GetDevicePropValue（`0x1015`）、SetDevicePropValue（`0x1016`）。`0x1016`はvendor operationではない。プロパティの値は#416の設計が公開のlibgphoto2（固定commit `92171a3`の`ptp.h`・`config.c`・`ptp-pack.c`）で照合したもので、行のアンカーは段Aのブランチ`claude/issue-416-h1`の`third_party/PTP_PROTOCOL_REFERENCES.md`にあり、本ADRの承認の時点でmainに未統合。書く順番（決定5）、露出モードの前の`0x90C2`（決定14）など手順の出典も、番号と同じく出典の記録（段Bの前提条件8）の対象にする。`0xD200`の型はブランチの版でも照合していない（下の表の※未照合）ので、出典がそろうまで使わない。D810の実機で読んだ値は無い（※未検証）。

| 項目 | code | 型 | 符号化 | 本ADRでの扱い |
|---|---|---|---|---|
| 露出モード | `0x500E` | UINT16 | 1=M、2=P、3=A、4=S | Mだけ書く（決定2・14） |
| シャッター速度 | `0x500D`（Nikon独自の`0xD100`もある） | UINT32 | 1/10000秒。`0xFFFFFFFF`=Bulb、`0xFFFFFFFD`=Time | 有限の値だけ書く。この機種では `0x500D` に確定した（固定の表のCAM-Bの行は段3で有効にした。CAM-Aの行は、値を選ぶ経路の段T3（ADR-0041）で有効にした。写す経路はCAM-Aに書かず、計画がAの値を読み、Bulb・Time・1秒超を拒むために使う）。`0xD100` は符号化の出典が無く、表に入れられない（決定13） |
| 絞り | `0x5007` | UINT16 | F値×100 | 書く |
| ISO | `0x500F` | UINT16 | ISOの値 | 書く |
| ISO感度自動制御 | `0xD054`（候補`0xD16A`） | UINT8 | 0=OFF | OFFだけ書く。この機種では `0xD054` に確定した（`0xD16A` は使わない。固定の表の2台分の行は無効のままで、ISOの行を書く前にAとBの値を読むために使う）（決定13） |
| WB | `0x5005` | UINT16 | | 名前を確かめた種類だけCAM-Bへ写す（ADR-0038の改訂。製品の表のCAM-Bの行は有効。写す経路で、実機で1項目ずつ書いて読み戻しが一致した） |
| 測光 | `0x500B` | UINT16 | | 値1〜4をCAM-Bへ写す（同上） |
| 露出補正 | `0x5010` | INT16 | | 読むだけ |
| ピクチャーコントロール | `0xD200` | UINT16（実装の表に合わせた。実機の型は※未照合） | | 読むだけ |
| アクティブD-ライティング | `0xD14E` | UINT8 | | 読むだけ |

**codeの選び方と、この機種での確定**（決定13）: 公開の資料が名前を挙げている候補のうち、段Aの実機の読み取りで型・GetSet・形が合った1つだけを固定の表に入れる。資料に符号化の出典が無い候補は、表に入れられない（シャッター速度の `0xD100` は、入れるとbuildが通らない）。実行時に探すことも、切り替えることもしない。この機種では、ISO感度自動制御を `0xD054`（`0xD16A` は、実機の読み取りでbeginの失敗とENDの`0x200A`で答えた）、シャッター速度を `0x500D` に確定した。ADR-0038（写す経路）で有効にした行はCAM-BのISO・シャッター速度・絞り・WB・測光の5行だけ（選んだ値の経路で段ごとに開くCAM-Aの行は、ADR-0041の「有効にする順」に従う。WBと測光は本ADRの改訂による。絞りは段2、シャッター速度は段3）。ISO感度自動制御の行は、codeを持つが無効のまま。シャッター速度の段3は、mainへ入れる前に、実機で本体の表示とPCの値を3点見比べる確認と、0xD100を読むだけの確認をする決まり（所有者の指示）。

### 選ばなかった案

- 既存の`AllowedD810PreviewRequest`に`0x1016`を足す案。ライブビューのworkerが書ける作りになり、frameの取得の途中や停止の処理から書き込みが出る道ができる。gateを分けて、ライブビューのworkerからは構造上書けないままにする。
- 任意のプロパティを書ける汎用の書き込みの案。カードの削除・フォーマット、通信、カスタムメニューにつながる値を1つのgateで見分けることになる。項目ごとの表に絞り、足す時は範囲の原則のとおり項目ごとに新しいADRにする。
- 承認済みのcapture profileの値をBに書く案（#416の本文の案）。profileは製品の経路の照合（ADR-0024）のためのもので、書く値の出どころにすると、照合する値をアプリが自分で書くことになり、照合の意味が変わる。段Bでも段Cでも、Aから読んだ値だけにする。
- 合成の側の明るさの比（#415）だけで差を埋める案。比は使い続けるが、両台の差はシャッター速度とISOの違いから来ていて、設定をそろえる方が校正の目印の検出に直接効く（※推定。#374の撮り直しで確かめる）。
- 本体で人が合わせる案。吊り下げたままでは手が届かない。露出モードだけは書けない場合にこの方法へ戻す（決定14）。
- 書き込みを開発用プレビューだけに留める案（前の下書きの範囲）。所有者の回答（#416）の1で採らない。
- 段Cを段Bと同時に始める案。製品の経路はまだSDKの撮影とカードのspoolで、WPDの書き込みを足すとSDKとWPDの経路が混ざる。本番の経路がWPDに移って受入を通った後に置く（※仮定）。

### 改定の対象

本ADRはAcceptedだが、改定の対象の本文の書き換えは別の変更で行う（承認後の作業）。それまでは各対象の追記が本ADRへの改定を示す。AGENTS.mdは人が書き換えるので、追記も置かず、本文も変えない（書き換えの案は#416で所有者に示し、所有者が見てから反映する）。`.autodev/requirements/normalized.json`も本ADRの変更では書き換えず、要件の正規化で直す。段Cの行は、段Cの前提条件が揃うまで今の文面が効き、本文の書き換えは段Cを始める変更で行う。

| 対象 | 段 | 今の文面の要旨 | 改定の方向 | 追記 |
|---|---|---|---|---|
| AGENTS.md（上の表の開発用の3文。#331のフォーカスの文、二台ライブビューの文、no-AFのSDRAM撮影の文） | B | 開発用プレビューでもカメラの設定を書かない | 開発用プレビューの「Aの設定をBに写す」だけを例外として足す。文面は人が書き換える | 置かない |
| AGENTS.md（段Aの1行、段Aのブランチにある） | B | 段Aは書き込みを含まない | 段Aの文は残し、段Bの文を別に足す | 置かない |
| AGENTS.md（`Do not change firmware or camera settings ...`） | B・C | 記録された試験のprofileの外でカメラの設定を変えない | 開発用プレビューと本番の画面の「写す」の5つのプロパティを例外として足す。firmwareとほかの設定は変えないまま。文面は人が書き換える | 置かない |
| `docs/D810_PC_CONTROL_CAPABILITIES.md` | B・C | 露出・WB・画質等の変更は未実装、別途承認 | 露出の5項目（露出モード・ISO感度自動制御・ISO・シャッター速度・絞り）は本ADRで承認。段Bは開発用プレビュー、段Cは本番の画面。WBとほかの項目は未承認のまま | 表の後に置いた |
| `docs/M2_AUTO_OVERLAP.md`（8.2節の表、9.2節のP3、11節の12、16節の採らなかった案の表） | B・C | アプリは設定を書かない | 段Bで開発用プレビューの案内に、段Cで製品の案内に「Aの設定をBに写す」を足す | 11節の12の後に置いた |
| `docs/WPD_DUAL_PREVIEW.md` | B | 段Aの節（段Aのブランチ） | 段Bの節を足す（gate、記録、撮影の停止と解除） | 冒頭に置いた |
| ADR-0036 決定2（Proposed、保留）の2 | — | 設定を書き換える命令は禁止のまま | 変えない。本ADRへの参照だけを足す | 決定2の保留の注記の後に置いた |
| ADR-0023（操作の「撮影設定はread-onlyのままとし、write操作は別承認まで追加しない」） | C | 撮影設定はread-only | `DualCamera`の「写す」の5つのプロパティだけを足す。`SingleCamera`はread-onlyのまま | 置いた |
| `docs/PRODUCT_REQUIREMENTS.md`（対象外の「別契約が承認される前のアプリからの撮影設定write」、`FR-UI-002`の「read-onlyカメラ設定」） | C | 撮影設定のwriteは対象外、カメラ設定はread-only | 本ADRの「写す」だけを除く | 両方の行の後に置いた |
| `docs/OPERATOR_UI_SPEC.md`（画面の構成の節の「カメラ設定はread-onlyで…変更ボタンを提供しない」） | C | 変更ボタンを置かない | 「写す」操作だけを置く。置き場所は※要確認 | 置いた |
| `docs/OPERATOR_GUIDE.md`（「アプリはカメラの設定を書き換えません」、10節の表） | C | アプリは設定を読むだけ | 「写す」操作の手順と、書き込みがうまくいかなかった時の撮影の止め（再起動をまたいで残ること）と戻し方を書く。「5つのプロパティをBに書く以外は書き換えない」は残す | 置かない。操作者の手順なので、段Cを始める変更で書き直す |
| `docs/PILOT_CAPTURE_PROCEDURE.md`（アプリの経路の記述） | C | アプリは設定を書き換えない | 前半を改め、capture profileとの一致の確認は残す | 置かない。段Cを始める変更で書き直す |
| `.autodev/requirements/normalized.json`（「camera-setting writes without a separately approved contract」を対象外とする行、「Keep camera settings read-only」） | B・C | 別に承認した契約が無いカメラの設定の書き込みは対象外。カメラの設定は読むだけ | 本ADRを「別に承認した契約」とし、5つのプロパティの「写す」だけを除く。本体は要件の正規化で直す | 置かない |

追記（#351・#416、2026-12-07の所有者の決定。ADR-0050の「所有者の要件と決定」の11）: 上の表の段Cの行の「写す」は、撮影用アプリの「設置・校正」の「カメラの設定」（写す操作と選んだ値の書き込み。左右それぞれの5つ）と読む。この決定を入れた変更で、`docs/OPERATOR_GUIDE.md`（2章の手順の行、新しい道の節の「カメラの設定」、10章の表）を書き直し、`docs/OPERATOR_UI_SPEC.md`（画面構成の節、メニューバーの表）に追記を置き、`AGENTS.md`の文を改めた。ほかの対象（`docs/PRODUCT_REQUIREMENTS.md`、`docs/PILOT_CAPTURE_PROCEDURE.md`、`docs/D810_PC_CONTROL_CAPABILITIES.md`、`docs/M2_AUTO_OVERLAP.md`、`docs/WPD_DUAL_PREVIEW.md`、`.autodev/requirements/normalized.json`）と、Camera Agentの取り決めの文書（`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`）は、まだ書き換えていない（取り決めの文書は、通信を足す変更で直す）。

承認後に確かめる対象（追記は置かない）: ADR-0014・0024・0028、`FR-CAP-005`（上の表の読み方）、`FR-STI-006`（カメラ設定の整合の判定）、`docs/PHASE0_TEST_PLAN.md`、`docs/APP_ARCHITECTURE_REVIEW_AND_IMPLEMENTATION_PLAN.md`、`docs/HARDWARE_CAMERA_AGENT_DUAL_BINDING_V1.md`（段CでCamera Agentに操作を足す場合）。ADR-0014・0024・0028はPhase 0のCLIか`SingleCamera`かSDKの経路の文で、本ADRでは変えない。

### 範囲外と未決

- 段Cの時期と順番。本番の経路のWPDへの移行と実機の受入の後に置く案は※仮定（所有者の回答、#416）。
- 操作者が値そのものを選ぶ機能（5つのプロパティの外を含む）。入れない（所有者の決定、#416・#351）。入れるなら将来の別のADR。
- `SingleCamera`で書かないこと（※案）。
- WBとほかの項目の書き込み。範囲の原則のとおり、足すなら項目ごとに新しいADR。WBは#415で色と一緒に決める。
- 段Cの残りの論点（上の「段Cの前提条件と論点」）。
- 追記（#351・#416、2026-12-07の所有者の決定。ADR-0050の「所有者の要件と決定」の11）: 上の1つ目（段Cの時期と順番）と2つ目（操作者が値そのものを選ぶ機能）は、段C（撮影用アプリ）について決まった。撮影用アプリの「設置・校正」から開発用プレビューと同じ「カメラの設定」を使い、ADR-0041の5項目（左右それぞれ）を一覧から選んで書ける。5つのプロパティの外は、これまでどおり項目ごとに別の決定が要る（範囲の原則）。実機で初めて試す時期は「段Cの前提条件と論点」の追記。
- 期限の値（読む段30秒・書く段60秒・watchdog 12秒）は※仮。beginを通す余裕の値と、Agentの残りの寿命の余裕の値は※要確認。長時間の露光とみなす上限の秒数は※要確認で、決まるまではコードの定数の既定（※案: 1秒）で縛る（範囲の原則）。記録の置き場所は`%LOCALAPPDATA%\A0CameraStitcher`の下で、その下のフォルダは※要確認。
- 書いた設定が本体の電源を切った後も残るか、本体の表示とEXIFがいつ変わるかは確かめていない（※未検証）。
- 範囲の目安（メーカーの撮影用の制御ソフトで撮影者が変えられる撮影の設定）の読み方は、所有者に確認中（※読み方）。

### 承認後の作業

- 改定の対象のうち追記を置いた対象（上の表の「追記」の列）は、本ADRの承認の変更で置いた。本文の書き換えは別の変更で行う。
- AGENTS.mdは人が改定する（段Bの前提条件2）。書き換えの案は#416で所有者に示す。`.autodev`の要件は正規化で直す。
- 段Aをmainに統合し、実機の読み取りで決定13のcodeを確定して本ADRの表に記録する。
- 段Bは、段Bの前提条件の3つの時点のとおりに進める。実装と偽のtransportの試験は時点(i)の後に並行で進め、gateの設計レビュー（前提条件4）と統合前のレビュー、独立の試験を経てmainに入れ、時点(iii)が揃った後に、別に承認した実機の受入に進む。その後に#374の撮り直し。
- 段Cは、段Cの前提条件が揃ってから、論点を設計で決め、securityのレビューを通して実装する。段Cの行の改定の対象の本文は、段Cを始める変更で書き換える。

## ADR-0039: 製品の経路で、WPD経由のno-AFのSDRAM撮影とPC保存を認める

- 状態: Accepted（#351の所有者の回答）。所有者の決定（#351）に基づく。製品の経路のWPD経由の撮影は未実装・未受入。あるのは開発用の経路（#332・#343・#345・#381・#389）の実装と、開発用の実機の撮影だけ。撮影の段（ADR-0050の段3）の実装（製品の経路で`0x90C0`を送るコードを含む）と実機は、下の「撮影の段に入る前の条件」の8項目がすべて満たされるまで始めない。撮影の段の変更が入るまでは、下の「変える既存の決定」の表の対象の今の文面が、製品の経路について効く。`AGENTS.md`の「A human must approve the transport decision before integrated MVP implementation starts.」に当たる承認は、本ADRとADR-0036決定2への所有者の回答（#351）とする（`DualCamera`の経路に限る。`SingleCamera`は変えない）。securityの確認の指摘を決定2・4・6・8と変更表に入れ、所有者の決定（#416・#351）で範囲を`DualCamera`に限り、カードの扱いとAFを決めた。最初の下書きの後に、ADR-0038の照合の項目の増加（#416）、撮影をライブと同じプロセスで行う事（#437）、撮った組を校正に使う事（#434）を入れ、合成の時期の参照を取り下げた下書き（ADR-0040）からADR-0050に移した。
- 起票: #351の所有者の補足を受けて起票した
- 決定日: #351の所有者の回答による（日付はcommitの記録による）
- 関連: #351（所有者の決定と補足）、#326（Nikon SDK同梱の資料の論点）、#416（ADR-0038・0041）、#437（ADR-0046、確定した位置）、#434（撮影の1組からの校正の取り直し）、#332・#336・#343・#345・#381・#389（開発用のWPD撮影）、#385・#417（合成の品質）、#227（製品の二台の受入）、ADR-0002・0006・0015・0016・0017・0018・0020・0022・0023・0024・0025・0027・0028・0030・0032・0033・0036・0038・0041・0044・0045・0046・0050、`CON-002`・`CON-003`・`CON-004`、`FR-CAP-001`〜`FR-CAP-007`、`FR-LV-002`、`docs/WPD_STILL_CAPTURE.md`、`docs/WPD_STILL_REVIEW.md`、`docs/WPD_PREVIEW_FOCUS.md`、`src/phase0/include/a0/phase0/experimental/wpd_still_capture.hpp`、`third_party/digicamcontrol-NOTICE.txt`、`third_party/PTP_PROTOCOL_REFERENCES.md`、AGENTS.md
- 背景: 製品の撮影の経路は、SDKでカードに1枚撮り、WPDでその1枚を回収し、PCの原本を確かめた後にカードのそのobjectだけを消す形（ADR-0020、`FR-CAP-003`・`FR-CAP-004`）。二台はこの形をCaptureRecoveryOnlyとして評価している（ADR-0027・0028、`FR-CAP-007`）。標準のWPDの撮影（`0x100E`）は、D810で`0x2002`を返して成り立たなかった（ADR-0015）。開発用プレビューでは、公開の資料を根拠にしたno-AFのSDRAM撮影（`0x90C0`、引数`0xFFFFFFFF`）で、A・Bの撮影とPC保存を実装し、開発用に実機で撮っている（`docs/WPD_STILL_CAPTURE.md`。保存したprivateな組は#336で使っている。合否は開発状況記録にあり、本ADRでは製品の証拠に数えない）。所有者は、製品の経路の撮影もWPDにそろえると決めた。この撮影は、vendor operationを送らないと定めたADR-0016・0020・0028と`CON-003`、SDKで撮る前提のADR-0002・0023・0024・0027と要件に当たる。例外と置き換えの範囲を明文にする必要がある。

### ADR-0039の所有者の決定（#351）

所有者は#351で次を決めた。

- 本番でもWPDを使ってよい。本番の経路は、開発用プレビュー（#330〜#343、#389、#405）と同じくWPD経由で撮影・2台同時のライブ・合成をそろえる方向で組む。
- 実装の根拠は公開の資料（libgphoto2・digiCamControlの固定commit、MicrosoftのWPDの資料）だけを使い、Nikon SDK同梱の資料は使わない今の約束は変えない。
- 製品の経路で合成をつなぐのは、合成の品質（#385・#417）が出た後（所有者の指示「まず継ぎ目をしっかり合わせる」）。この項は、その後の所有者の回答（#351、ADR-0050）で置き換わる案: 正式な校正の前でも合成を「未確認」と数付きで出す。#385の線は変えない。
- 補足: 「本番でもWPDを使ってよい」は、ライブビューだけでなく撮影も含む。本番の経路でWPD経由の撮影を認めるADRを続けて下書きする（ADR-0020・0023・0024・0027・0028と`CON-003`に触れる）。

所有者は、下書きに残っていた未決について次を決めた（#416・#351）。

- 本番でもPCからピント合わせ（AF `0x90C1`）をできるようにする（本体に手が届かないため）。AFは撮影の命令ではなく、ライブの間の別の操作として扱う（ADR-0036決定2の2-a）。近遠の微調整も同じ条件でライブの間だけ行う。
- 一台だけの撮影（`SingleCamera`）はWPDに切り替えない。本ADRの範囲は`DualCamera`だけ。
- WPDの撮影の経路では、撮影の前にカードが空であることを求めない。カードに記録されないことは、実機の受入で1回確かめる。

#293のリリースの条件D1（「合成なしの二台は製品として出さない。合成ができるまでリリースしない。二台は今の評価経路（CaptureRecoveryOnly）のままとし、製品の位置づけを変えるADRは作らない」）のうち、後半（二台を評価経路のままにし、製品の位置づけを変えるADRを作らない）は、#351の所有者の決定で置き換わったと読む（※読み方。所有者は#351で本ADRを決定にしてよいと答え、この読み方はその回答に含むと読んだ。所有者に見せる）。前半の「合成ができるまでリリースしない」と、配布は社内のPCだけ（D2）は変えない。

撮影の時に合成の位置を動かさず、ボタンで決めた位置（ライブで見ていた位置）のままJPEGを作る事（#351に記録した所有者の回答）は、別の変更でADR-0046とAGENTS.mdを改める。本ADRはその決まりを製品の経路でもそのまま使い、ここでは書き直さない。

ライブビューの命令の例外とAFはADR-0036決定2の改訂案で、カメラの設定の書き込みはADR-0038・0041で扱う。下の「決定」は、撮影について所有者の決定を規則の形に落とした物で、所有者の回答（#351）で決定になった。

撮影の段の前の決まりの文の承認（#351、2026-11-30）: 撮影の段に入る前に、決まりの文（本ADR、ADR-0050、AGENTS.md）の直し19本と、カメラの命令の出典の文書（`third_party/PTP_PROTOCOL_REFERENCES.md`・`third_party/digicamcontrol-NOTICE.txt`）の追加を、和文の1枚にして所有者に見せた。問いは2つ。

1. 問い「決まりの文と出典の文書を、この 1 枚のとおりに直してよいですか」
2. 問い「「左のシャッターと右のシャッターの間に中止の合図を入れると、右は写らない」確かめは、人の手では起こせないので、カメラを使わない試験で毎回確かめ、実機では行わない事にしてよいですか」

所有者の答え: 「おすすめで」（どちらも、おすすめは「はい」）。1により、本ADRの決定2〜4・6・7、命令の表、変更表の`FR-LV-002`の行、撮影の段に入る前の条件の4・8を改め（各所の「追記（#351、撮影の段の前の決まりの文の承認）」とその「追記の続き」。決定2の偽のtransportの項目と、条件4・8の括弧は、その場で書き換えた）、AGENTS.mdの3つの行（#416段Bの項、ADR-0050の項の(a)、180秒のwatchdogの行）を改めた。2は「実機の受入で必ず確かめる項目」の5の追記にした。19本のうち、まだ本書とAGENTS.mdに元の文か置き場が無い物（ADR-0050決定7の追記の言い換え、操作の手引きと受入の計画の手順、付け替えの手順、設計の英文の案の言い換え）は、その文書を書く変更で入れる。18・19（操作の手引きと受入の計画の手順、付け替えの手順）は、撮影用アプリの撮影と保存を有効にする変更より前に入れる。この承認は、撮影の段の実装も実機での使用も有効にしない。

### 開発用の経路で分かっている事実

どれも開発用の経路の事実で、製品の経路では未実装・未受入。

| 項目 | 事実 | 根拠 |
|---|---|---|
| 撮影の命令 | no-AFのSDRAM撮影`0x90C0`（引数`0xFFFFFFFF`、データ相なし）を、撮影を許した時（armed）だけ1回送る。AFと撮影を一緒にする命令は使わない | `docs/WPD_STILL_CAPTURE.md`の冒頭の2段落、`wpd_still_capture.hpp`の`BuildWpdStillRequest`・`AllowedWpdStillRequest`、`third_party/digicamcontrol-NOTICE.txt`（digiCamControlの固定commit `a95ee52`の`NikonBase.cs`） |
| ほかに送る命令 | DeviceReady `0x90C8`、イベントの読み取り`0x90C7`、`0x1015`で`0xD1A2`（Live状態）・`0x5004`（画質）・`0x5003`（画像サイズ）を読む。撮影後のイベントに結び付いたhandleだけに`0x1008`（ObjectInfo）・`0x1009`（Object）を送る。撮影の許可リストはこれだけ | `wpd_still_capture.hpp`の`AllowedWpdStillRequest` |
| 撮影先とカード | 引数`0xFFFFFFFF`は公開の資料でSDRAMへの撮影。画像は撮影後の新しいSDRAMのobjectのイベント1件に結び付けて取り込む。カードの列挙・削除・formatは送らない。カードに画像が記録されないことを実機で確かめた記録は、本書と`docs/WPD_STILL_CAPTURE.md`には無い（※要確認） | `docs/WPD_STILL_CAPTURE.md`の2・3・4段落 |
| 撮影前の条件 | LiveViewStatus=0、JPEG Fineだけ、7360×4912を読み、違えば設定を変えずに拒否する。2回の事前のイベントの読み取りで未回収の画像があれば拒否する。StoreAdded（`0x4004`）などの状態の変化の後は撮影条件を1回だけ読み直し、さらに2回イベントを確かめる。両台撮影では、両Liveを止めてCloseした後に、A・Bの非撮影のpreflightとCloseを先に行い、実際の撮影の時にも読み直す。Aのシャッターの後のDeviceReadyでOutOfFocusが分かったら止める | `docs/WPD_STILL_CAPTURE.md`（#343・#345の段落、#389の節）、AGENTS.mdの#343の行、`third_party/PTP_PROTOCOL_REFERENCES.md` |
| 期限 | 両台撮影は1つの180秒のtransaction（1つのdeadline）。期限の後は次のtransport、rename、成功状態を始めない。取得済みのpartialとoriginalは消さない | `docs/WPD_STILL_CAPTURE.md`の#389の節、AGENTS.md（#389の行と180秒のwatchdogの行）、ADR-0022 |
| sessionの持ち方 | SDKのsessionは開かない。両台撮影では、A・Bの2つのWPD sessionを照合から完了イベントの見届けまで開いたままにし、WPDの呼び出しは1つのスレッドから順に送る。leaseは全sessionのCloseまで持つ | `docs/WPD_STILL_CAPTURE.md`の#389の節 |
| 順番 | Aのシャッター → Bのシャッター → Aの取り込みと保存 → Bの取り込みと保存。Bのシャッターは、Aの受付を確かめた後だけ送る | `docs/WPD_STILL_CAPTURE.md`の#389の節、AGENTS.mdの#389の行 |
| 再試行しない | シャッター・取り込み・保存・期限のどれかが失敗したら、再送・再試行・画像の差し替えをしない。停止要求は未送信のシャッターを止め、送信済みの1枚の取り込みと保存は続ける。Bが露光済みなら、Aの取り込みが失敗してもBを1回だけ取り込む。結果の分からないシャッターの候補はprivateなpartialに留め、originalにしない | `docs/WPD_STILL_CAPTURE.md`の#389の表、AGENTS.mdの#389の行 |
| 完了イベント | 取り込みの後、同じsessionで完了イベント（`0xC102`か`0x400D`）を最大5秒（推定の設計定数）見届けてからCloseする。観測であり再試行ではない | `docs/WPD_STILL_CAPTURE.md`の#381の節 |
| PCの保存 | privateな`*-transport.jpg.partial`に逐次書き、最終転送、JPEGの全画素の復号と実寸、SHA-256、atomicな`original.jpg`のpublish、再読み込みのsize・hashを確かめる。撮影用アプリは、その確かめの後に写しを消す（#469、決定4の追記） | `docs/WPD_STILL_CAPTURE.md`の5段落 |
| シャッターの時刻差 | `shutter_gap_ms`を測って記録するだけで、同時の露光も上限も保証しない。目標の値は所有者が決める | `docs/WPD_STILL_CAPTURE.md`の#389の節、`CON-002` |
| 根拠の資料 | 公開の資料（digiCamControl・libgphoto2の固定commit）だけ。Nikon SDK同梱の仕様書は使わない | `docs/WPD_STILL_CAPTURE.md`の2段落、`third_party/` |
| 撮影のgateが見る物 | 許可リストが見るのはMTPの命令（`WPD_COMMAND_MTP_EXT_*`）だけ。READ_DATAとENDはcontextを見ずに通す。WPDのContent・Properties・ResourcesのAPI（削除、列挙、objectの作成、propertyの書き込み）はgateを通らない。製品のspoolの経路は`Content()->Delete`でカードの画像を消し、それをcleanup token（回収の後にだけ発行）が止めている | `wpd_still_capture.hpp`の`AllowedWpdStillRequest`、`src/phase0/wpd_transport.cpp`の`DeleteRecoveredObject` |
| 取り込みが終わらなかった画像 | 期限切れや取り込みの失敗の時、画像はカメラのSDRAMに残り、保存されない。帰属は撮影の後の新しい`0xC101`のイベント1件とhandleの対応だけで決まる。読み終えたイベントは次のpreflightで「未回収」として見つからない。次の撮影で返るhandleの中身が新しい画像か残った画像かは、確かめた記録が無い（※未検証） | `docs/WPD_STILL_CAPTURE.md`の#389の表、`wpd_still_capture.hpp`の`WpdStillEventLedger` |
| 記録先 | 開発用のライブのgateは記録先のproperty（`0xD10B`。注記ではrecording media）を読むが、撮影のpreflightは読まない。記録先がカードの時の`0x90C0`の振る舞いは確かめていない（※未検証）。カードの画像のイベント`0x4002`は撮影を終端の失敗にする | `d810_preview.hpp`の`D810PreviewPropertyBytes`、`wpd_still_capture.hpp`の`WpdStillEventLedger` |
| 確定した位置の受け渡し | 開発用の窓は、撮影を頼んだ時のライブの確定した位置Pを、同じプロセスの中で撮影の合成へ渡す | ADR-0046、`docs/WPD_DUAL_PREVIEW.md`の#437の節 |

### 開発用の命令のうち製品の経路に入れる物・入れない物（案）

| 命令 | 開発用での使い方 | 製品の経路（案） | 根拠と状態 |
|---|---|---|---|
| `0x90C0`（引数`0xFFFFFFFF`） | 撮影 | 入れる。1回の撮影でカメラごとに1回まで、armedの時だけ。ライブを閉じた後のtransactionからだけ送る。追記（#426、2026-12-28）: 既定OFFのoptionを入れたCamera Agentでは、借りたライブのsessionで行うtransactionからも送る（ADR-0050の「所有者の要件と決定」の28）。1回までとarmedの条件は同じ。右の欄の「入れない」は、開発用の探りの事に限る | 開発用で使っている撮影の命令はこれだけで、標準の`0x100E`は成り立たなかった（ADR-0015）。ライブを開いたまま撮る送り方（ADR-0044の探り）は入れない。※所有者の承認の点 |
| DeviceReady `0x90C8` | 撮影の前後の確認 | 入れる | ADR-0036決定2の改訂案の1でも、ライブビューの前提として例外に入れる案。※所有者の承認の点 |
| イベントの読み取り`0x90C7` | 事前の確認と画像の帰属 | 入れる | 画像の帰属と撮影前の条件に要る（上の表）。※所有者の承認の点 |
| `0x1015`（`0xD1A2`・`0x5004`・`0x5003`。追記（#351、撮影の段の前の決まりの文の承認）: 記録先と、照合の項目の露出のモード・ISOの自動・ISO・シャッター速度・絞り・ホワイトバランスの種類・測光） | 撮影前の読み取り | 入れる | 標準の命令。上の表の「撮影前の条件」。記録先は決定4の追記、照合の項目は決定7 |
| `0x1008`・`0x1009`（イベントに結び付いたhandleだけ） | 取り込み | 入れる | 標準の命令 |
| `0x1015`（`0x500A`・`0x5001`） | #343の読み取りの診断 | 入れない（追記（#351、撮影の段の前の決まりの文の承認）: 読み取りの診断のうち製品の経路に入れないのは、この2つだけにする。元の行の`0x500D`は外し、シャッター速度として上の行で読む） | AGENTS.mdの#343の行 |
| AF `0x90C1` | 撮影の前の別の操作（#331） | 製品の経路に入れる（所有者の決定、#416・#351）。ただし撮影の経路のgateには入れない。ライブの間の別の操作として、ADR-0036決定2の2-aの条件とgateで送る | 開発用の事実は`docs/WPD_PREVIEW_FOCUS.md`。2台ともMFにする今の運用（ADR-0033の6節、`docs/OPERATOR_GUIDE.md`）と、製品の要件の対象外の「AFを使った撮影」の扱いは、ADR-0036決定2の「影響する対象」の表 |
| 近遠の微調整`0x9204` | 同上 | ライブ中の別の操作に限り、ADR-0036決定2の2-aに従う | 撮影の経路では送らない |
| AF枠の移動`0x9205` | ライブの画面のクリック（#426） | 入れない | 開発用だけの指示（AGENTS.mdの#426の行） |
| 標準の撮影`0x100E` | 送らない | 入れない | ADR-0015。今のhybridの経路でも送らない |
| `0x9207` | 送らない | 送らない（変えない） | ADR-0016・0020、`CON-003`、AGENTS.md |
| ChangeCameraMode `0x90C2` | 通常のgateで拒否 | 送らない（変えない） | AGENTS.mdの#337の行、ADR-0038の決定14 |
| SetDevicePropValue `0x1016` | 撮影の経路では送らない | 撮影の経路では送らない。設定の書き込みはADR-0038・0041のgateだけ | ADR-0038の決定9 |
| カードの列挙・削除・format | 送らない | 送らない | 上の表の「撮影先とカード」 |

### 決定

1. **範囲**: 製品の`DualCamera`の撮影を、WPD経由のno-AFのSDRAM撮影とPC保存で行ってよい。`SingleCamera`はWPDに切り替えない（所有者の決定、#416・#351。今は二台だけ）。`SingleCamera`の契約（ADR-0023・0024の`SingleCamera`の部分）は変えない。
2. **命令**: 製品の撮影の経路で送ってよい命令は、上の表で撮影の経路に「入れる」とした物だけにする。許可リストは送る直前のgateで固定し、operation番号と引数を32 bit全体で比べる（開発用の`AllowedWpdStillRequest`と同じ考え方、※案）。`0x9207`、`0x90C2`、`0x90C1`、`0x9204`、`0x9205`、`0x1016`は撮影のgateで拒否する。表で※要確認とした命令は、所有者が決めるまで入れない。次も守る（securityの確認）。
   - 撮影のchannelは、identityの読み取りのほかに、WPDのContent・Properties・ResourcesのAPIを使わない。列挙・削除・objectの作成・propertyの書き込み（`IPortableDeviceContent::Delete`・`EnumObjects`・`CreateObjectWithPropertiesAndData`、`IPortableDeviceProperties::SetValues`、`IPortableDeviceResources`の書き込み）は構造上呼べない作りにする。撮影の経路を今の製品のspoolのtransport（`src/phase0/wpd_transport.cpp`）の上に作らない。
   - SDRAMの経路ではcleanup tokenを発行しない。
   - READ_DATAとENDは、gateがbeginの応答から持つ自分のcontextだけを通す（開発用のgateはcontextを見ずに通している）。
   - 偽のtransportの試験で次を固定する（ADR-0038段Bの前提条件5と同じ形）: armedでない`0x90C0`、2回目の`0x90C0`、結び付けていないhandleと0・`0xFFFFFFFF`、`AuthorizeObject`の前と2回目、シャッターの前の`0xC101`、2件の`0xC101`、別の台のイベントの取り違え、`0x4002`が終端になること、`Delete`と`SetValues`の呼び出しが0回、期限の後の原画像（撮ったままの写真）の公開の改名が0回、AとBのシャッターの間の停止要求でBへシャッターを送らないこと（実機の受入で必ず確かめる項目の5の追記）。
3. **手順**: 両台撮影は、開発用の#389の順（両台の非撮影のpreflightとClose → 両台のsessionを開いて照合と撮影直前の再確認 → Aのシャッター → Bのシャッター → Aの取り込みと保存 → Bの取り込みと保存 → 完了イベントの見届けとClose）を、1つの180秒のdeadlineで行う。CAM-AからCAM-Bの順（ADR-0023）は、シャッターの順と取り込みの順として保つ。撮影の前にすべてのライブを止めて閉じ、閉じた事を確かめる（ADR-0036の不変条件2）。ライブを開いたまま撮る順（ADR-0044）は本ADRに含めない。
   - 追記（#426、2026-12-28。ADR-0050の「所有者の要件と決定」の28）: 既定OFFのoptionを入れたCamera Agentでは、ライブを開いたまま撮る順も本ADRに含める。順は、全部のライブの担当を待たせる → sessionを借りる → 両台の確かめと撮影直前の再確認 → Aのシャッター → Bのシャッター → Aの取り込みと保存 → Bの取り込みと保存 → 完了イベントの見届け → sessionを返す → ライブを全部止めて閉じ、閉じた事を確かめる。上の「preflightとClose」「sessionを開いて」のCloseと開く事は、借りる撮影では行わない。1つの180秒のdeadlineは変えない。
   - 追記（#351、撮影の段の前の決まりの文の承認）: 両台の原画像が期限の前に公開・確かめ済みなら、カメラの側の後始末（完了の見届けかClose）が期限を越えても、合成は作る。撮影は期限を過ぎた扱いのままで、ライブは自動で戻さない。
4. **原本とカード**: PCの`original.jpg`を唯一の正本にする（ADR-0018は変えない）。この経路はカードを使わない前提なので、ADR-0020のsingle-slot spool（撮影前のカードの空の確認、回収した1件の削除、空の再確認）を適用せず、カードの削除は0にする（※案）。撮影の前にカードが空であることを求めない（所有者の決定、#416・#351）。カードに記録されないことは、製品の実機の受入で1回確かめる（下の「実機の受入で必ず確かめる項目」の1）。preflightで記録先のproperty（`0xD10B`）を読み、期待の値でなければ撮らない（値は書かない）案は※要確認（値の意味と期待の値が公開の資料で確かめられていない）。この確認が無いと、本体の設定が変わってカードに記録されるようになっても気づけず、製品の撮影の画像がカードに残りうる。そのため、値の意味と期待の値を公開の資料で確かめ、この読み取りをpreflightに入れる事を、撮影の段に入る前の条件にする（条件の8。元は「Acceptedにする前提条件」の8）。
   - SDRAMの経路では、PCの保存が終わるまで、カメラの側に控え（spoolの経路のカード）が残らない。シャッターの後の失敗は、撮り直しで回復する（原稿は静止しているので撮り直せる）。操作者向けの文書にもこの扱いを書く。
   - 追記（#351、撮影の段の前の決まりの文の承認）: preflightと撮影の直前（シャッターを送る同じsessionの確かめ）に、両台の記録先のproperty（`0xD10B`、1バイト。写真を書く先がカードか本体のメモリかの設定）を読み、`0x01`（SDRAM、本体のメモリ）でなければ撮らない。値は書かない。値の意味の出典は`third_party/PTP_PROTOCOL_REFERENCES.md`の「Recording media (0xD10B) read before the shot」の節。カードに書かれない事は、製品の受入（下の「実機の受入で必ず確かめる項目」の1）で1回確かめる。D810での値の意味は公開の資料では決まらない。上の「※要確認」の案は、この追記で決まった（撮影の段に入る前の条件の8）。
   - 追記（#351、撮影の段の前の決まりの文の承認）: 撮影の記録は、アプリ専用の置き場（known folder）から作った1つのフォルダ（根）の下に、1つの入口だけで書く。Camera Agentが使える入口は、その根と、形を確かめた名前しか受け取らない。
   - 追記の続き（#351・#434、校正の段の前の決まりの文の承認）: 上の追記（撮影の記録を書く根と入口は1つ）を広げる。いつもの撮影用アプリでワンボタン校正を有効にする変更から、Camera Agentが使える入口（Camera Agentがファイルを書く、1つだけの口）は、撮影の記録の根のほかに、設定の置き場の根も受け取る。設定の置き場の根は、撮影の記録の根と同じアプリ専用の置き場（known folder）の求め方からだけ作る。入口が設定の置き場に書けるのは、条件の新しい改訂・profileの写し・未確認の印の3つだけ。（#471の追記: 結果の画面の［この位置を校正に入れる］でも、条件の新しい改訂を1つ書く。profileの写しと印は書かない。書ける物の種類は増えない。ADR-0052）名前は入口が改訂の番号と中身のhashから作り、書くのは人が撮影用アプリで「この校正を使う」か「未確認のまま使う」を押した時だけ。どちらの根の下でも、消さず、上書きしない（ADR-0048の「撮影用アプリで使う時」）。
   - 追記（#466、2026-12-21の所有者の指示。ADR-0050の「所有者の要件と決定」の27。所有者は向きを指示し、この文を2026-12-28に承認した）: Camera Agentは、撮影の記録の根の下に、診断の行のファイルを新しく書く。設定の置き場の根の下には書かない（上の追記の続きの「設定の置き場に書ける物」は増えない）。書くのは、根の直下の`diagnostics`のフォルダの中だけ。フォルダは根が既にある時だけ作り、根そのものはこのために作らない。名前はCamera Agentが作る`diag-<数字>-<数字>.log`の形だけで、ファイルは新しく作り、作ったプロセスだけが後ろに書き足す。書く行は、決まった形で、行の頭が許した一覧にある物だけ。カメラは別名（CAM-Aなど）だけで書き、製造番号・道・測った値は入らない。1ファイルは256 KiBまで、ファイルは256個まで。256個がそろったら新しいファイルを開かず、行を捨てて数える。消さず、上書きせず、動かさない。ファイルは時刻を含むので手元のPCに留め、Issue・commit・文書に貼らない（ADR-0050の決定11の「技術の情報を手元に留める」と同じ扱い）。
   - 追記（#469、2026-12-28に所有者が承認。ADR-0050の「所有者の要件と決定」の29）: 撮影の記録の根の下では何も消さない決まり（`AGENTS.md`のADR-0050の項の(d)）に、例外を1つ足す。撮影用アプリの転送用の写し（その撮影の`transport\<alias>.jpg.partial`）だけは、同じ撮影・同じカメラの`original.jpg`を読み直して、大きさとSHA-256が記録と一致し、写しも同じ中身だった時に消す。消す所は記録の入口の中の1か所だけで、消す名前は、確かめたaliasから入口が作る（呼ぶ側はほかのファイルを名指せない）。原本が無い・原本か写しが違う・写しを開けない・期限を過ぎた・撮影が終わる途中、のどれかなら写しは残す。どの場合も、結果・止めの記録・ライブの戻しは変えない。開発用プレビューの写しは今までどおり残る。
5. **sessionとidentity**: SDKのsessionを開かない。両台撮影の間は登録済みのカメラ（今はCAM-AとCAM-B）に1つずつのWPD sessionを開く（`FR-CAP-005`の改定）。WPDの呼び出しは1つのスレッドから順に送る。カメラは登録済みのWPD serial digestで照合し、開くたびに照合し直す（開発用と同じ、※案）。カメラはカメラの一覧から扱い、台数を2に固定した書き方を新しい欄・gate・試験に増やさない（ADR-0045）。ADR-0025のSDKの候補を操作者が割り当てる照合は、WPDの経路では使わない（※案、所有者の承認の点）。ADR-0025の照合はSDKのModuleの保持（ADR-0028）を要し、WPDの経路の「SDKのModuleを保持しない」（変更表のADR-0028の行）と両立しないため。operator-session-wideのleaseは全sessionのCloseまで持つ。
   - 追記（#426、2026-12-28）: 借りる撮影ではsessionを開かないので、ライブの担当がそのsessionを開いた時に読んだ身元を、撮影の時の登録と比べる。身元の読み直しは送らない。合わなければ借りない。
   - WPD serial digestは公開の固定の文字列・長さ・serialのSHA-256で、鍵が無い（`src/phase0/wpd_transport.cpp`の`DeriveWpdStableIdentity`）。serialの取りうる値が少なければ、digestから総当たりでserialに戻せる（※想定シナリオ。D810のserialの桁数は確かめていない）。digestもserialと同じ扱いにする（不変条件8）。手元にだけ置く鍵を使うHMACにするかは、実装の段で検討する（※案）。
   - 追記（#351、所有者の回答）: 登録の照合が確かめるのは、両台撮影では「登録した2台がつながっている事」だけで、どちらが左かは確かめない（1台だけのライブと、そこでの片台撮影では、見つかった本体が登録の本体である事。ADR-0050の「所有者の要件と決定」の25）。左右の付け替えと地図の向きの誤りは、アプリでは見つからない。
   - 追記の続き: 2台の左右を付け替えた時と本体を替えた時は、撮影用アプリを閉じてから2台とも登録し直し、カメラごとの`S`を測り直して開発用プレビューと撮影用アプリの両方を作り直し、レンズの校正（rig profileを作る校正）からやり直すまで、つないだ映像・位置の手直し・撮影を使わない。ワンボタン校正ではレンズの値とCAM-Aの写像が変わらないので、付け替えは直らない。
   - 追記（#463、ADR-0051。2026-12-28に所有者が承認）: 上の追記の続きのうち、左右の付け替えの扱いを改める。同じ2台の本体・同じレンズ・同じズームのまま左右を付け替えた時（縦に付けて映像を90°ずつ回す時も同じ）は、登録し直さず、`S`も測り直さず、アプリも作り直さない。撮影用アプリの画面で左右を入れ替え（回した時は回転のボタンで映像を立て）、その並びで「設置・校正」（マットの道）を1回行う。それまでも撮影と出力は止めず、警告を出す（ADR-0051）。本体を替えた時とレンズを替えた時、ズームを動かした時は、上の追記の続きのまま。登録の照合がどちらが左かを確かめない事も変わらないので、付け替えた後の最初のライブでは、カメラごとの表示で左右と向きが物の上の並びと合っている事を、撮影の前に人が確かめる。
   - 追記の続き: 登録し直した後の最初のライブでは、カメラごとの表示で左右が合っている事を、撮影の前に人が確かめる。
   - 追記の続き（#351、撮影の段の前の決まりの文の承認）: 止めが立っている間は、左右のカメラの付け替えも、アプリへの登録のし直しもしない。登録し直した時に止めが残っていれば、全部のカメラを止める。
6. **再試行しない**: 上の表の「再試行しない」のとおり。原本の扱い（partialを残す、結果の分からない候補を昇格させない、期限の後に成功状態へ進まない）は変えない。完了イベントの見届けは観測として残す。
   - 取り込みが途中で失敗した後の止め（securityの確認）: `AuthorizeObject`の後に取り込みか保存が終わらなかった側は、そのカメラの電源を入れ直したことを確かめるまで撮影を止める（`CameraStateRequiresInspection`と同じ扱い）。SDRAMに残った画像が次の撮影の原画像になると、別の原稿の画像を組にする曖昧な画像の採用になり、`NFR-REL-001`の0件に反するため。電源の入れ直しでSDRAMが空になるか、残った画像が次の取り込みに出るかは、製品の受入の前に、別に承認した1回で確かめる（※未検証）。
   - 追記（#351、撮影の段の前の決まりの文の承認）: 取り込みが途中で止まったカメラの止めは、撮影の前に手元の記録へ先に書く。そのカメラの写真を確かめ終え、カメラからの知らせを最後まで読み終えた時だけ片付ける。アプリを開き直しても解けず、人が撮影用アプリで電源の入れ直しを押した時だけ解ける。
   - 追記の続き: 止めを立てるのは、取り込みか保存が終わらなかった時、結果の分からないシャッター、失敗の後の見届けかpreflightで、回収されていない写真の知らせ（`0xC101`）を読んだ時。カードの画像の知らせ（`0x4002`）では、人がカードを確かめるまで止める。
   - 追記の続き（#466、2026-12-28に所有者が承認。見せた紙の問いの形のまま）: カードの確かめを求めるのは、そのカメラのカードの確かめの記録がある時（書きかけの物を含む）と、同じ起動の間にそのカメラのカードの画像の知らせを見て、その記録をPCに書けなかった時。記録を書けなかった事は、Camera Agentのメモリだけが覚えている。アプリを閉じて開き直した後は覚えていないので、その止めは電源の入れ直しだけで解ける（カードの写真が次の撮影に混ざらない作りだが、実機では※未検証）。どちらにも当たらない、そのカメラの電源の入れ直し待ちの止めは、電源の入れ直しだけを求める。全部の台の止め（登録し直した後に止めが残っている時、登録に無い名前のカメラの止めの記録がある時）の求め方は変えない。
   - 追記の続き: 撮影用アプリの撮影と保存を有効にする変更から、止めの記録の置き場が無い時は、初めて使う日も含めて全部のカメラを止める。人が両方の電源を入れ直して「両方の電源を入れ直しました」を押した時だけ、置き場を作る。
   - 追記の続き: 撮影用アプリの撮影と保存を有効にする変更から（それまで開発用プレビューの動きは今のまま）、開発用プレビューも同じ止めの記録を同じやり方で読み書きし、止めがあるカメラでは撮影も校正の撮影もしない。開発用プレビューでは止めを解かない。
   - 追記（#466、2026-12-21の所有者の指示。ADR-0050の「所有者の要件と決定」の27。所有者は向きを指示し、この文を2026-12-28に承認した）: 上の追記の「そのカメラの写真を確かめ終え、カメラからの知らせを最後まで読み終えた時だけ片付ける」に、Camera Agentが自分で片付ける場合を2つ足す。片付けは今までと同じく、止めの記録を片付けた記録の置き場へ移す事で、消さない。
     - (a) その撮影で、そのカメラに「答えを変える命令」（知らせの読み`0x90C7`・シャッター・画像の情報の読み・画像の読み）を1つも渡していない時。撮影が例外で終わった時と、撮影の後に記録が食い違った時も同じ。
     - (b) シャッターは受け付けられ、そのカメラの知らせを読めていて、写真の知らせ（`0xC101`）・カードの知らせ（`0x4002`）・完了の知らせ（`0xC102`／`0x400D`）のどれも無く、本体がピントが合わない（OutOfFocus `0xA002`）と答えた時、または写真の知らせを待つ15秒と、続く5秒の見届けが静かだった時（以下、静かな失敗）。
     - 追記（#426、2026-12-28）: 借りる撮影では、シャッターの後に`0xA002`と答えても、写真の知らせを15秒の上限まで待つ。写真が来れば1回だけ取り込み、保存する。来ないまま続く見届けも静かだった時に、ピントが合わないと答えた失敗として扱う。
   - 追記の続き: (b)の静かな失敗にだけ、Camera Agentがプロセスのメモリでカメラごとに覚える物から決まる条件を付ける。覚えはCamera Agentを起動し直すと消え、登録が変わると消える。
     - 同じカメラで静かな失敗が2回続いたら、2回目は片付けない。数えは、そのカメラの原画像を取り込んで確かめた時と、人がそのカメラの電源を入れ直して準備の画面で止めを解いた時に0に戻る。
     - 静かな失敗で片付けたカメラは、そのどちらかが起きるまで見張る。見張りの間に、後の撮影の点検でそのカメラの完了の知らせを読んだら、写真が遅れて出来たとみなして片付けない。点検で写真の知らせ（`0xC101`）を読んだ時は、今までどおり止めになる。
     - ピントが合わない答えは数えない。本体が自分で答えたため。
   - 追記の続き: 点検で台帳が断った知らせの束は、束の番号が全部「写真が無い事を告げると分かっている閉じた一覧」（`0xC102`・`0x400D`・`0x4006`・`0xC104`・`0x4004`・`0x4008`・`0xC10C`）に入る時だけ、読み終えたとする。一覧に無い番号は今までどおり止めになり、診断の行に`notice_code=0x....`で番号を出す。
   - 追記の続き: 今までどおり止めが残る物は、取り込みか保存が済んでいない写真、失敗の後に出た写真、点検で見つかった写真、遅れて来た写真の知らせ、送ったか分からないシャッター、読み終えられなかった知らせ、カードの知らせ。解くのは人だけで、準備の画面で解く。エージェント（AI）は止めの記録に触らず、解除を押さない（`AGENTS.md`のADR-0050の項の(a)）。開発用プレビューは、この追記で足した片付け（(a)、(b)のピントが合わない答えと静かな失敗、撮影が例外で終わった時と記録が食い違った時）をどれもしない（今までの動きのまま。覚えを撮影ごとに作り直すので、静かな失敗の2つの条件が効かないため）。点検で断った知らせの束の扱い（閉じた一覧）は、両方が使う点検の部品にあるので、開発用プレビューでも同じ。
   - 追記の続き（残りの危険。securityの条件。#466）: 静かな失敗を1回目に片付けた後、知らせが失われたまま写真が本体に残った時と、知らせが次の撮影の点検より後に遅れて届いた時は、次の撮影でそのカメラの古い写真を新しい原画像として取り込みうる。`NFR-REL-001`の取り違え0件に当たる危険。守りは3つあるが、どれも実機では確かめていない（※未検証）: 次のライブの開始が読む`0xD1A4`（D810がその時に立てるかは確かめていない）、次の撮影の点検での知らせの読み、次の撮影の「余分な写真」の判定。覚えはCamera Agentの起動し直しで消えるので、起動し直した後の1回目の静かな失敗は、また片付く。見張りも同じ覚えなので一緒に消え、開発用プレビューには見張りが無い。このため、撮影用アプリが静かな失敗を片付けた後に、起動し直したCamera Agentか開発用プレビューで撮ると、点検で読んだ遅れた完了の知らせは止めにならない（その回の撮影は点検で止まるが、止めの記録は片付く。机上の読みで、実機では見ていない）。遅れて届く写真の知らせの扱いを決める時に、この穴も一緒に扱う（見張りを止めの記録の側に持たせれば、2つとも閉じる）。静かな失敗の結果の文は「写真が届きませんでした」に留め、写真が出来ていないとは言い切らない。
   - 追記の続き（所有者の決定、2026-12-28）: 上の残りの危険は、今の動きのまま受け入れる（ADR-0050の「所有者の要件と決定」の27）。実機で、静かな失敗の後に前の写真が次の撮影の写真として出る事が1度でも見えたら、コードの手当てを入れ、その時に、起動し直した後の穴も一緒に扱う。
   - 追記の続き（まだ入れていない物）: カードの知らせを警告にする事、送ったか分からないシャッターの止めを`0xD1A4`を読んで片付ける事（実機で確かめた後）、結果の画面から止めを解く事、開発用プレビューを同じ動きにする事。
   - 追記（#469、2026-12-28に所有者が承認）: 上の「partialを残す」は、結果の分からない候補・終わらなかった取り込み・期限の後の写しの事で、今までどおり残す。撮影用アプリが原本を確かめ終えたカメラの写しは消す（決定4の追記）。
7. **capture profileと設定の照合**: 撮影の直前の承認済みのcapture profileとの照合（ADR-0024、`FR-CAP-007`）を残す。今のprofileの項目（シャッター速度・絞り・ISO・WBなど）はSDKで読んでいて、開発用のWPDの撮影は画質・画像サイズ・Live状態しか読んでいない。WPDの経路で同じ項目を読む方法は、ADR-0038の段Aの読み取り（`0x1014`・`0x1015`）で決める（※要確認）。読む項目には、ADR-0038・0041で両台を比べる項目（露出の5項目と、行が有効な間のホワイトバランスの種類と測光）を両台とも含める（ADR-0038段Cの前提条件の(e)。今の画面の`SettingsMismatch`のBlockerをWPDの経路でも効かせるため）。
   - 設定の書き込みが確かめた一致で終わらなかった時の撮影の止め（AGENTS.mdの#416段Bの行。読み直しで一致を確かめるまで撮らない、閉じても再起動しても解けない）を、製品の撮影の経路でも守る。製品の経路が止めの記録を読む作りは※要確認（書き込みのoptionの無いbuildは記録を読まないので、そのbuildでも撮らない、というAGENTS.mdの文と同じ扱いにする案）。
   - 追記（#351、撮影の段の前の決まりの文の承認）: 書き込みのoptionの無いbuildが記録を読まない、という文は開発用のbuildの事に限る。撮影用アプリのCamera Agentは、開発用プレビューと同じ読み手でこの記録を読み、止めが効いている間と、記録が読めない間は撮らない（AGENTS.mdの#416段Bの行）。上の※要確認は、この追記で決まった。
   - 追記（#351、撮影の段の前の決まりの文の承認）: 撮影設定の照合は、11項目の値と長さで行う。人が承認した撮影設定は、Camera Agentが自分で読んだ値から、人が押した時にアプリ側の記録へ書き、カメラの登録に結ぶ。
   - 追記（#426、2026-12-28）: ライブの状態（`0xD1A2`）の欄は、借りる撮影でも閉じてからの撮影でも0と書く。1回の承認は、両方の撮り方に効く。実際の`0xD1A2`は撮影の前の確かめで別に見る。
   - 追記（#351、左右差の警告）: 所有者は、撮影用アプリでISO、シャッター速度、絞り、ホワイトバランス、測光の左右差を警告にすることを承認した。各機体が既存の撮影条件を満たし、左右の違いがこの5項目に限られる場合、違っている項目を表示して、既存の［この設定で承認］で左右それぞれの設定を一度承認できる。承認は登録済みの左右の順と11項目それぞれの値・長さに結ぶ。同じ組み合わせは警告を表示したまま撮影できる。撮影直前に各機体をその機体の承認値と照合し、値や長さが変わっていれば止める。記録先、JPEGの必要条件、カメラの保留、#416の設定書き込み後の止めも引き続き照合する。今回の承認はコード変更とカメラなし試験まで。
   - 追記（#458、2026-12-16の所有者の決定。ADR-0050の「所有者の要件と決定」の23）: 上の「撮影直前に各機体をその機体の承認値と照合し、値や長さが変わっていれば止める」は、所有者が改めた。承認の記録は、両台撮影の1回につき1回、2台の読むだけの確かめ・左右の決まり・登録と設定の書き込みの止めの確かめが通った後に読む。一致しない時と承認が無い時は止めずに撮り、シャッターを渡した時だけ、結果に警告の行（`settingsUnapproved`）を出す。承認の有無で、カメラへ送る命令の並びは変わらない。撮影は承認の記録を読むだけで、書かない・動かさない。読むだけの確かめとシャッターの間の確かめは、同じ撮影の確かめでその機体から読んだ値と比べ、値や長さが変わっていれば止める（承認の記録とは比べない）。左右の決まり（5項目以外の違い）・露出モードM・ISO感度自動制御の切・JPEG Fine・FX L・記録先・登録のdigest・カメラの保留と知らせ・#416の設定書き込み後の止めは、今どおりシャッターの前に止める。校正の撮影も同じ道を通り、警告の行は出さない。片台撮影は承認の記録を読まず、警告も出さない（ADR-0050の決定3の追記2）。
8. **経路の選び方**: 製品のWPDの撮影の経路が受入を通るまで、今のSDKの撮影とカードのspoolの経路を残す。2つの経路を自動で切り替えない（ADR-0030の不変条件のno fallback）。SDKの経路を外す時期は、受入の後に別に決める（※案）。次も守る（securityの確認）。
   - 経路はtransactionを作る時に固定し、記録に残し、transactionの間は変えない。
   - 追記（#426、2026-12-28。ADR-0050の「所有者の要件と決定」の28）: 上の「2つの経路」は、SDKの経路とWPDの経路の事で、自動で切り替えない事は変えない。借りる撮影と、ライブを閉じてからの撮影は、同じWPDの経路の中の2つの撮り方とする。借りられない時は、撮影の命令を1つも送っていない間に限り、同じ押下の中で閉じる撮り方に替える。送り始めた後は替えない。どちらで撮ったかは診断の行に書き、閉じて撮った時は結果の警告の行にも出す。撮影の記録には、まだ書かない。
   - 既定値を持たない。設定が無い・読めない・知らない値の時は撮影を拒否する。
   - 受入を通っていない経路は、製品のbuildで選べないようにする。
   - ライブ（ADR-0035のSDK／ADR-0036決定2のWPD）と撮影（spool／SDRAM）の組み合わせも同じ扱いにし、承認した組み合わせだけを選べるようにする。
9. **入れる順**: ライブ（ADR-0036決定2）、撮影（本ADR）、合成を別々の変更で入れる。いつもの撮影用アプリに載せる順と、合成を正式な校正の前に「未確認」と数付きで出す扱いはADR-0050で決める。
10. **根拠**: 実装・試験・文書の根拠は公開の資料だけにし、Nikon SDK同梱の資料を使わない（#326・#351）。実装の時の決まりはADR-0036決定2の3の(a)〜(c)に従う（撮影前の確認の読み取りの手順も出典の記録の対象）。`CON-004`は変えない。
11. **ライブと同じプロセスで撮る**（#437）: 製品の両台撮影は、ライブを持つのと同じCamera Agentのプロセスの中で行う。撮影を頼んだ時のライブの確定した位置P（ADR-0046）は、そのプロセスの中で撮影の合成へ渡し、WPFを経由して写し直さない。撮影の前にライブを止めて閉じる順（3）は変えない。SDKを使うCamera Agentとは別のプロセスにし、1つのプロセスでSDKとWPDを混ぜない（※案。ビルドの組み合わせはADR-0050の7）。
   - 追記（#426、2026-12-28）: 既定OFFのoptionを入れたCamera Agentの借りる撮影では、順は決定3の追記のとおり。確定した位置Pの渡し方と、SDKとWPDを1つのプロセスで混ぜない事は変えない。
   - 追記（ADR-0046の改定案2・#437）: 撮影の写真から位置を直す事と、撮影ボタンを押した後に合成を必ず作って見せる事（ADR-0046の改定案2。実装の状態はその節に書く）は、撮影の後の合成と位置の扱いで、本ADRの撮影の道（命令・手順・原本・再試行しない）を変えない。自動の撮り直しも、撮影の中のAFも足さない。「撮り直す」は使う人が選んだ時だけで、次の撮影は撮影の操作を押すまで始めない。直した位置も、同じプロセスの中で次の撮影へ渡す。
12. **撮った組を校正に使う**（#434）: 製品の両台撮影で確かめた原画像2枚は、ワンボタン校正（撮影の1組からの校正の取り直し）の入力にしてよい。使い方・範囲・断る条件は、開発用の側で先に決める決まり（ADR-0048）に従い、製品の画面で使い始めるのはその決まりがAcceptedになった後（ADR-0050の5）。校正の取り直しは新しい撮影をしない。原画像は消さず書き換えない。校正の取り直しが作る切り出し・中間の画像・報告も、原画像と同じくprivateに置き、commitしない（AGENTS.mdの「Never commit … real customer originals, or captured production images」）。
   - 追記（#351・#434、校正の段の前の決まりの文の承認）: 上の「校正の取り直しは新しい撮影をしない」は、計算の処理（job）についての決まり。いつもの撮影用アプリでワンボタン校正を有効にする変更から、撮影用アプリの校正の2回の撮影は、人が押すたびのふだんの両台撮影として行う。
   - 追記（#351・#434、校正の段の前の決まりの文の承認）: いつもの撮影用アプリでワンボタン校正を有効にする変更から、校正の図面を置いた組は、人が決めた後（使う・未確認のまま使う・やめる）に、その時に有効な条件でふだんの撮影と同じに合成し、撮り直すか出力するかを選べる。両台の原画像が確かめ済みで、カメラの側の後始末が期限の内に終わらなかったか、撮影の止めがかかっただけの時は、校正はせずに同じように合成し、警告つきで選べる。マットだけの組は合成しない。開発用プレビューも、そうする変更から同じにする（遅くとも撮影用アプリで校正を有効にする変更から。それまで開発用プレビューの動きは今のまま）。

### 実機の受入で必ず確かめる項目

1. カードに画像が記録されないこと。系列の前後でカードのpayloadを数えて確かめる。カードの列挙は撮影の許可リストの外なので、別に承認した読むだけの確認として行う（決定4、所有者の決定）。
2. 1回のシャッターにつき各台の`0xC101`が1件で、別の台に数えないこと。完了イベントの見届けが記録に残ること。
3. 保存の完全性: 全画素の復号、SHA-256、上書きしないrename、読み直し。失敗した時に`.partial`が残り、期限の後にrenameしないこと。
4. 取り込みの途中の失敗（別の系列。ADR-0032のUSB抜去の扱い）の後、SDRAMに残った画像が次の撮影の取り込みに混ざらないこと。混ざる余地があるなら、決定6の止めが働くこと。
5. AとBのシャッターの間に停止要求を入れた時、Bが露光しないこと。
   - 追記（#351、所有者の回答）: この場面は、Aのシャッターの受付からBのシャッターまでが短く、人の手では起こせない。カメラを使わない試験（偽のtransport）で毎回確かめ、実機の受入では行わない。
6. WPDのtransactionの間、SDKの操作が0回であること（`NFR-OBS-001`の記録の形で）。
7. `shutter_gap_ms`が記録され、画面に「同時」「同期」と出ないこと。
8. 撮影の直前のprofileの照合が、決定7で決めた項目をWPDで読んで行われること。
9. 撮影に渡した位置が、頼んだ時のライブの確定した位置と同じで、記録とライブのログに同じ数で残ること（決定11、ADR-0046）。

### 製品の受入

- 製品の経路の実機の受入は、開発用の確認（#332・#343・#345・#389の実機の撮影、#336のprivateな組）と別の系列にする。開発用の撮影は製品の受入に数えない。
- 系列は新しく始め、ADR-0030の最大5組とADR-0032の数え方（試行の定義、ソフト起因でシャッター0の拒否、USB抜去の別系列、保存の合格線）に従う。最初のone-shotを5組に含める。最初の失敗・未確定で止め、補充と自動の再試行をしない。
- 対象（機体と系列）、回数、中止の条件、カードの扱いを、受入の前に所有者が別に承認する。本ADRの承認は受入の承認を含まない。
- CaptureRecoveryOnly（ADR-0027）の系列の記録と、WPDの経路の系列の記録を混ぜない（※案）。

### 記録先が再接続後も残るかの開発用の確認（#351）

所有者は、操作PC-1で一度だけ、専用の画面から記録先の保持を確かめることを承認した。専用ビルドの確認画面を所有者が押した後、排他を取り、左右2台の登録を読み取り専用で照合する。右（CAM-B）のライブが止まり、現在が既知のカード側の値で、記録先の項目が本体メモリーを受け付ける場合だけ、本体メモリーの固定値を最大1回送る。同じ接続で読み戻し、閉じたことを確認した後、右の同じ登録機体へ読み取り専用でつなぎ直して値を確かめる。照合、通信、読み戻し、接続の終了に失敗した場合はそこで止める。

撮影、ライブ開始、カード操作、他項目の設定、再送、自動で元へ戻す操作はこの確認に含めない。製品の撮影は決定4の記録先の確認に従う。結果を見て撮影用アプリへの接続を決める。

### 撮影用アプリの［PCへ取り込む準備］（#351）

所有者は、カメラ設定の書き込みを開発用に限る規則に、記録先を整える操作だけの例外を承認した。専用の撮影用ビルドで既定OFFの `A0_BUILD_WPD_CAMERA_AGENT_RECORDING_DESTINATION` を有効にした場合に限る。操作者が確認した後、既存の排他を保持して登録済みの左右D810を照合し、両機体のライブ停止を確認する。既知のカード側の値を読み、機体の記録先の項目が本体メモリーを受け付ける場合だけ、その固定値を各機体に最大1回送る。同じ接続で読み戻し、接続終了を確認する。照合、通信、読み戻し、接続終了のいずれかを確認できなければそこで止める。画面には左右別の結果を出す。

この操作は撮影、ライブ開始、カード操作、他の設定変更、自動再試行、自動復元を行わない。撮影の際は決定4の記録先確認を引き続き行う。承認の範囲はコード変更とカメラなしの試験まで。実機での初回使用は、対象、回数、中止の条件を示して別に所有者の承認を受ける。

追記（#351・#416、2026-12-07の所有者の決定。ADR-0050の「所有者の要件と決定」の11）: 上の「カメラ設定の書き込みを開発用に限る規則」は、その後に所有者が改めた。撮影用アプリの「設置・校正」から、開発用プレビューと同じ「カメラの設定」（左右それぞれの5つ）を使える（ADR-0050の決定9の追記）。［PCへ取り込む準備］の中身と、その承認の範囲は変わらない。

### 撮影の段（ADR-0050の段3）に入る前の条件（元の「Acceptedにする前提条件」）

所有者の回答（#351）で本ADRをAcceptedにした時に、下の8項目を「Acceptedにする前提条件」から「撮影の段に入る前の条件」に読み替えた。項目は1つも外さず、文も変えていない。撮影の段の実装（製品の経路で`0x90C0`を送るコードを含む）と実機での使用は、8項目がすべて満たされるまで始めない。各項の末尾の括弧は、Acceptedにした時の状態で、「満たした」と書くのは満たした項だけ。所有者に見せる項は、見た後に「満たした」と書き直す。securityが読み替えに反対した時は、所有者に聞き直さずに「8項目がそろった時にAccepted」の形に戻す（どちらも所有者の回答の範囲に入る）。

1. 上の命令の表で※要確認とした命令（`0x9204`・#343の読み取りの診断）を所有者が決めている。決めない物は「入れない」として承認してよい。AF`0x90C1`は所有者が決めた（ADR-0036決定2の2-a。どのgateから送るかの案1・案2はADR-0036で決める）。（満たした: 決めていない2つは「入れない」として承認と読む）
2. ADR-0025の照合をWPDの経路で使わないこと（決定5の※案）を所有者が承認している。`SingleCamera`を含めないこと（決定1）とカードの空を求めないこと（決定4）は所有者が決めた（#416・#351）。（満たした: 所有者が答えた（#351）。WPDの経路は登録の印で確かめ、付け替えの手順は決定5の追記に入れた）
3. ADR-0036決定2の改訂案（WPD経由のライブビュー）が、本ADRと同時かそれより先にAcceptedになっている。撮影の前後にライブビューを止めて開き直す手順が、決定2の例外に依存するため。（満たした: ADR-0036決定2を同じ変更でAcceptedにした）
4. securityの設計レビューを、製品の撮影のgate（許可リスト、armedの持ち方、handleの結び付け、2つのsessionの持ち方）に加えて、WPDのAPIのほかの面とcleanup token（決定2）、SDRAMに残った画像（決定6）、経路の選び方（決定8）で通している。（満たした。設計の読み: securityの設計の読み〔条件つき〕のHIGH 2つを設計に入れ、設計の読み直しでHIGH 0を確かめた。MEDIUMは実装の作業の条件に入れた。実装の読みは有効化の変更の後に別に行う）
5. 下の「変える既存の決定」の表を承認し、AGENTS.mdの改定の文を人が承認している（文の案は、AGENTS.mdのADR-0050の項）。（満たした: 変える既存の決定の表とAGENTS.mdのADR-0050の項の文を所有者に見せた（#351））
6. 決定7で、profileの照合に読む項目（ADR-0038・0041で比べる項目を含む）を決めている（ADR-0038段Cの前提条件の(e)と同じもの）。（満たした: 照合に読む11項目と長さ、承認した撮影設定の作り方を決定7の追記に入れた。項目の名前は命令の表の`0x1015`の行）
7. 撮影の経路で使う番号・意味・手順（撮影前の確認の読み取りの手順を含む）の出典が、ADR-0036決定2の3の(c)のとおり記録されている。（満たした: 撮影の経路で使う番号・意味・手順の出典を`third_party/PTP_PROTOCOL_REFERENCES.md`の「#351 product still capture: sources of the numbers」の節に足した）
8. 記録先のproperty（`0xD10B`）の値の意味と期待の値を公開の資料で確かめ、preflightで読んで期待の値でなければ撮らない（値は書かない、fail-closed）形を決定4に入れている。公開の資料で確かめられない時は、カードの扱いを所有者が改めて決めている。（満たした: 値の意味と期待の値（`0x01`＝SDRAM）を`third_party/PTP_PROTOCOL_REFERENCES.md`の「Recording media (0xD10B) read before the shot」の節の公開の資料で確かめ、preflightと撮影の直前に読む形を決定4の追記に入れた。カードに書かれない事は、製品の受入で1回確かめる。D810での値の意味は公開の資料では決まらない）

撮影の段の実装に進むのは上の8項目がすべて満たされた後、実機に進むのは上の「製品の受入」の別の承認の後。

### 守る不変条件

1. `0x9207`と`0x90C2`を送らない。
2. 撮影のtransactionは同時に1つだけ。シャッターはカメラごとに1回まで。no retry（ADR-0006）。
3. PCの`original.jpg`を唯一の正本にし、検証の前に昇格させない（ADR-0018）。
4. 同じカメラでSDKとWPDのsessionを重ねない。WPDの経路の撮影のtransactionの間はSDKのsessionを開かない。別々のカメラの間でSDKとWPDを同時に開いてよいかは本ADRでも決めない（ADR-0036の不変条件1）。決まるまでは、別々のカメラの間でも重ねない（AGENTS.mdの「Never overlap SDK and WPD sessions」）。`SingleCamera`と`DualCamera`を切り替える時は、片方のsessionがすべて閉じたのを確かめてから、もう片方を開く。
5. 撮影の前に、すべてのライブビューを閉じて確かめる（ADR-0036の不変条件2）。
   - 追記（#426、2026-12-28）: 借りる撮影では、ADR-0036の不変条件2の追記のとおり、撮影の後に閉じて確かめる。
6. シャッターの同期を保証しない（`CON-002`）。
7. カードの一括削除・formatをしない。
8. 実カメラの識別子を記録・公開しない（`CON-004`、AGENTS.md）。WPD serial digestもserialと同じ扱いにし、記録・ログ・画面・Issue・公開リポジトリに出さない。登録の記録は`%LOCALAPPDATA%\A0CameraStitcher`の下に置く（push前の漏れの検査が、その下の64桁のhexとNikonのUSBのserialを針にするため）。

### 変える既存の決定

本ADRがProposedの間は、どの対象の本文も変えず、追記も置かない（承認の時に置く、※案）。表の「変えない部分」は、SDKの経路が残る間そのまま効く。

追記（#351の承認）: 本ADRはAcceptedになった。表の対象のうち、`FR-CAP-005`、`docs/PRODUCT_REQUIREMENTS.md`の対象外の「vendor operation（`0x9207`を含む）の実装・送信」、#293のリリースの条件D1（`docs/CURRENT_STATUS.md`）には「ADR-0039で改定」の追記を置いた。AGENTS.mdは、ADR-0050の項が製品の経路の撮影を名指している。ほかの対象への追記と、全部の対象の本文の書き換えは、撮影の段（ADR-0050の段3）の変更で行う。それまでは、製品の経路について各対象の今の文面が効く。

| 対象 | 今の文（要旨か引用） | 変える範囲 | 変えない部分 |
|---|---|---|---|
| ADR-0002 | 「`DualCamera`は`CAM-A`の撮影・回収・close後に`CAM-B`へ進む」 | WPDの経路では、シャッターをA→Bの順に送り、両方の後にA→Bの順で取り込む（#389の順）。2つのWPD sessionを開く | 同時に開くSDK sessionは1つ。SDKの経路の順 |
| ADR-0016 | 「撮影commandとvendor operationは送らない」 | 製品のWPDの撮影の経路で、上の表の「入れる」のvendor operation（`0x90C0`・`0x90C8`・`0x90C7`）を送ってよい例外を足す | `0x9207`の扱い、query-onlyの確認 |
| ADR-0017（Superseded） | 「vendor operationを実装・送信せず」 | ADR-0016と同じ方向の追記 | hybridの経路の判断 |
| ADR-0020 | 「SDK exactly-one capture後にWPDで唯一のexact objectを回収」「vendor operation（`0x9207`を含む）は禁止する」 | WPDの経路はspoolを使わない別の経路とし（決定4）、本ADRの命令だけをvendor operationの禁止の例外にする | spoolの規則、`0x9207`の禁止、カードの一括削除・formatの禁止 |
| ADR-0019 | 影響の「承認済みADR-0020のsingle-slot spool経路を除き、captureをfail-closedにする」 | 本ADRの`DualCamera`のWPDのSDRAMの経路を、fail-closedの例外に足す | device datetimeとobject dateのcutoffを製品の帰属の契約に使わないこと。ほかの撮影はfail-closedのまま |
| ADR-0023 | 「両modeでdedicated single-slot spool、SDK/WPD session非重複…」 | `DualCamera`のWPDの経路ではspoolを求めない（決定4） | `SingleCamera`の部分は変えない（決定1。`SingleCamera`はWPDに切り替えない）。mode境界、自動降格の禁止、lease、180秒、canonical原本、no retry。撮影設定のread-onlyの文はADR-0038で扱う |
| ADR-0025、`NFR-SEC-001` | 「Dual bindingのpreview、raw identifier、serial、source objectまたはcandidate ordinalを保存・公開しない」。SDKの候補を一台ずつ表示し、操作者が`CAM-A`・`CAM-B`に割り当てる | WPDの経路では、ADR-0025の照合を使わず、登録済みのWPD serial digestで照合する（決定5の※案）。`DualCamera`でもdigestを手元に保存することになるので、digestを保存してよい物として足す。保存の場所は`%LOCALAPPDATA%\A0CameraStitcher`の下に限り、公開はしない（不変条件8） | serialとraw identifierを保存・公開しないこと、誤割当のリスクの記録、previewを保存しない |
| `NFR-OBS-001` | 「WPD capture command未送信」を記録の項目にする | spoolの経路に限る文に直す。WPDの経路では、送った撮影の命令（`0x90C0`の回数と結果）、経路の種類（決定8）、SDKの操作が0回であることを記録する | 匿名の記録、ほかの項目 |
| `FR-UI-001`、`docs/OPERATOR_UI_SPEC.md`のカードの確認（「modeが要求するcameraの接続、identity、read-only設定整合、card、Live View」と、mode変更の時のcardの再検査）、画面の`CardNotKnownEmpty`のBlocker（`OperatorWorkflowModel.cs`） | 撮影の前にカードが空であることを確かめ、確かめられなければ撮影のBlocker | `DualCamera`のWPDの経路では、カードの空を求めない（決定4、所有者の決定）。この経路では`CardNotKnownEmpty`をBlockerにしない。カードの欄は「この経路はカードに記録しない」の表示にする（表示の形は※案）。決定6の止め（取り込みが終わらなかったカメラの電源の入れ直し）は`CameraInspectionRequired`と同じ扱いのBlockerにする | spoolの経路では今のBlockerのまま |
| ADR-0027 | 「DualのSDK撮影・WPD回収・canonical PC原本保存だけを評価する`CaptureRecoveryOnly`」「CAM-A失敗時はCAM-Bへ進まず」 | WPDの経路の撮影を、CaptureRecoveryOnlyとは別の製品の経路として足す。Aが失敗した時の扱いは#389の表に合わせる（Aのシャッターが拒否・未確認ならBを露光しない。Bが露光済みなら1回だけ取り込む） | CaptureRecoveryOnlyの契約とschema |
| ADR-0028 | 「WPD open中はSDK API…を一切行わず」、vendor operationの禁止 | WPDの経路ではSDK Moduleを保持しない。vendor operationの禁止に本ADRの例外を足す | SDKの経路のModule保持の規則 |
| ADR-0036 決定2の7（改訂案） | 2つのWPD sessionはライブビューの間に限る | 撮影のtransactionの間の2つのsessionは本ADRで認める | ライブビューの例外の範囲 |
| `CON-003` | 「専用empty/cleared card single-slot spool以外の帰属・削除経路を実装・実行しない」「vendor operation（`0x9207`を含む）…は禁止する」 | WPDのSDRAMの撮影の帰属（撮影後の新しいobjectのイベント1件に結び付ける）を、spoolとは別の帰属の経路として認める。本ADRの命令だけをvendor operationの禁止の例外にする | `0x9207`、カードの一括削除・format、retry、SDKとWPDの重なりの禁止、削除はPC原本の検証の後だけ |
| `FR-CAP-001`・`FR-CAP-002` | SDKの候補の割り当てとWPDの登録 | `DualCamera`のWPDの経路では、登録済みのWPD serial digestで照合する（決定5の※案） | fail closed、alias不足の拒否、`SingleCamera`の文 |
| `FR-CAP-003`・`FR-CAP-004` | SDKでカードに撮影 → WPDで回収 → 削除 → 空の確認 | WPDの経路では、SDRAMの撮影 → 取り込み → PC保存とし、カードの削除を行わない | SDKの経路の文、PC原本の検証 |
| `FR-CAP-005` | 「同時に…一つのWPD sessionだけを開く」 | 撮影のtransactionの間、登録済みのカメラに1つずつのWPD sessionを認める（ADR-0036決定2の7のライブビューの改定と合わせる） | 撮影のtransactionは1つ、SDKとWPDの非重複 |
| `FR-CAP-007` | CaptureRecoveryOnly | 変えない。WPDの経路は別の要件として足す（※案） | 全文 |
| `FR-LV-002` | spoolのtransactionの後にSDKのLive Viewを再開 | WPDの経路では、保存とsessionのCloseを確かめた後にWPDのライブビューを再開する（開発用と同じ）。追記（#351、撮影の段の前の決まりの文の承認）: ライブを戻すのは、カメラの側が完了した時の1回だけ。期限を過ぎた組・止めの立った組・結果の分からない組では戻さない。追記（#351・#434、校正の段の前の決まりの文の承認）: いつもの撮影用アプリでワンボタン校正を有効にする変更から、校正の時にライブを戻すのは、マットだけの撮影の後の1回（カメラの側の後始末が済み、撮影の止めがかかっていない時だけ）と、決めた後か中止した後の1回だけ。図面の撮影の後と計算の間、撮影が失敗した時は戻さない。追記（#449、2026-12-11の所有者の決定）: 撮影用アプリの撮影を結果の画面に出す変更から、結果を画面に出す撮影（両台撮影、片台撮影、校正で決めた後の合成）では、上の1回を撮り終えた時（決めた後の合成が出た時）には送らず、結果が出ている間はライブを止めたままにする。その1回は、人が結果を片付けた時（［撮り直す］）か、結果から校正を開いた時に送る。送る時にも止めの記録を読み直し、止めが無く読める時だけ送る。送れなかった時と始まらなかった時は繰り返さず、人が［ライブを始める］を押す。今戻さない撮影（失敗、期限、止め、結果の分からない組）は、片付けても戻さない。開発用プレビューは今のまま（撮り終えた時に戻す）。追記（#466、2026-12-21の所有者の指示。ADR-0050の「所有者の要件と決定」の27）: シャッターを渡した失敗のうち、渡した全部のカメラでシャッターが受け付けられ、決定6の追記の(b)で写真が無いと確かめられた撮影（ピントが合わない答えか、静かな失敗）は、検査で止まった撮影（#456）と同じく、結果のための1回を取っておく。止めが残らず、原画像を公開しておらず、止めの要求が無く、開いた接続を全部閉じた時だけ。（#426の借りる撮影では、借りた接続も全部閉じた時だけ。2026-12-28）止めが残った撮影と、送ったか分からない撮影は今までどおり戻さない | 自動で再開しない |
| `docs/PRODUCT_REQUIREMENTS.md`の対象外 | 「vendor operation（`0x9207`を含む）の実装・送信」 | 本ADRとADR-0036決定2の命令を除く | `0x9207` |
| `docs/PRODUCT_REQUIREMENTS.md`のMVP受入条件2・4・8 | SDK撮影とWPD回収、spoolの言葉 | WPDの経路の言葉を足す | 原画像を失わない、no retry、lease、180秒 |
| AGENTS.md | `Never overlap SDK and WPD sessions. Stop and fully close SDK Live View before the hybrid transaction; ...`、#332・#389の開発用の行、``Never send vendor operation `0x9207` or retry the transaction.`` | 製品の経路でもWPDの撮影を認める文を足す（文の案は、AGENTS.mdのADR-0050の項） | `0x9207`とretryの禁止、SDKとWPDを重ねない |
| `docs/WPD_STILL_CAPTURE.md` | 開発用の経路 | 製品の経路の節を足すか、別の文書にする（※案） | 開発用の記録 |
| `docs/D810_PC_CONTROL_CAPABILITIES.md` | 撮影の行 | WPDの撮影を製品の経路として書く | Phase 0のCLIの行 |
| #293のリリースの条件D1 | 二台は評価経路（CaptureRecoveryOnly）のまま、製品の位置づけを変えるADRは作らない | 後半は#351の決定で置き換わったと記録する（※読み方） | 「合成ができるまでリリースしない」、D2（配布は社内のPCだけ） |

変えないもの: ADR-0006・0018・0022（no retry、PCの原本、180秒とlease）、ADR-0024（`SingleCamera`の契約。`SingleCamera`はWPDに切り替えない、決定1）、ADR-0029（SDKのPC直接保存の評価）、ADR-0030・0032（回数と数え方。製品の受入は新しい系列）、ADR-0044（ライブを開いたまま撮る探り。開発用だけ）、`CON-002`・`CON-004`。

追記（#426、2026-12-28）: 開発用だけなのは、ADR-0044の探り（段P）の事。撮影用アプリの借りる撮影は、ADR-0050の「所有者の要件と決定」の28で入れる。

承認後に確かめる対象（追記は置かない）: ADR-0022の「承認済み実機撮影入口は…に限定する」が製品のCamera AgentのWPDの撮影の入口にも及ぶか（※要確認）、`HG-0008`（spoolの承認をSDKの経路に限るか）、`docs/PHASE0_TEST_PLAN.md`、`docs/HARDWARE_CAMERA_AGENT_DUAL_BINDING_V1.md`、`docs/OPERATOR_GUIDE.md`・`docs/PILOT_CAPTURE_PROCEDURE.md`（カードの扱い）、`.autodev/requirements/normalized.json`。

### 範囲外と未決

- SDKの撮影とカードのspoolの経路を外す時期（決定8）。
- 微調整・#343の読み取りの診断を製品の経路に入れるか（命令の表）。AFは入れる（所有者の決定）。
- ADR-0025の照合を使わないこと（決定5の※案）。`SingleCamera`を含めないこととカードの空を求めないことは所有者が決めた。
- カードに画像が記録されないことの確認（実機の受入の1）。preflightで記録先を読む案（決定4、※要確認。撮影の段に入る前の条件の8）。
- 電源の入れ直しでSDRAMに残った画像が消えるか（決定6、※未検証）。
- capture profileの項目をWPDで読む方法と、設定の書き込みの止めの記録を製品の経路が読む作り（決定7）。
- 完了イベントの待ちの上限5秒は推定（`docs/WPD_STILL_CAPTURE.md`）。`shutter_gap_ms`の目標の値は所有者が決める。

### ADR-0039で所有者に承認していただく点

1. 決定1〜12。特に、命令の表の撮影の経路に「入れる」（`0x90C0`・`0x90C8`・`0x90C7`と、標準の読み取り・取り込み）と、`0x9207`・`0x90C2`を送らないこと。撮影のchannelがWPDのAPIのほかの面を使わずcleanup tokenを発行しないこと（2）、取り込みが終わらなかったカメラを電源の入れ直しまで止めること（6）、設定の照合の項目と書き込みの止め（7）、経路に既定値を持たないこと（8）、ライブと同じプロセスで撮ること（11）、撮った組を校正に使うこと（12）。
2. 命令の表の※要確認の命令（`0x9204`・#343の読み取りの診断）と、決定4の記録先を読む案、決定5の※案。
3. 製品の受入を開発用の確認と分けること、Acceptedにする前提条件。
4. 変える既存の決定の表と、追記を承認の時に置く扱い。#293のD1の後半の読み方。

回答（#351）: 所有者は本ADRを決定にしてよいと答えた（ADR-0050の「所有者の要件と決定」の5）。1・3・4を承認と読む。2のうち、※要確認の命令（`0x9204`・#343の読み取りの診断）は「入れない」として承認と読む（撮影の段に入る前の条件の1の文のとおり）。決定4の記録先を読む案は、撮影の段に入る前の条件の8として残す。決定5の※案（ADR-0025の照合をWPDの経路で使わない）と、#293のD1の後半の読み方は、この回答に含むと読む（※読み方、所有者に見せる）。「Acceptedにする前提条件」は「撮影の段に入る前の条件」に読み替えた（その節の頭の文）。

### 承認後の作業

- 済み（#351）: 状態をAcceptedにし、決定日の行を改めた。表の対象の一部に「ADR-0039で改定」の追記を置いた（「変える既存の決定」の追記）。AGENTS.mdの文はADR-0050の項に入っている。残りの対象への追記は、撮影の段の変更で置く。
- 製品の撮影のgateを設計し、securityのレビューを通してから実装する。
- 製品の受入の系列を別に承認してから実機に進む。
- ADR-0038の段Cの前提条件2（本番の経路の受入）が満たされたかを、受入の後に記録する。

## ADR-0041: PCでカメラごとに選んだ撮影の設定の値を、両台のカメラに書く（CAM-Bを先に、CAM-Aを最後に）

- 状態: Accepted（#416、所有者）。所有者は、AGENTS.mdの決まりの文（#416の段Bの項の(b)と、ADR-0041の例外の項）と、下の「ADR-0041の所有者の決定」を承認した。**承認は書いてよい範囲を決めたもので、書き込みを有効にしたものではない。** 段T3のコードは、CAM-Bに選んだ値と、CAM-Aに選んだ値（CAM-Aは5項目すべて）を書けるようにしてある（製品の表の`chosen_values`と定数`kD810Adr41Accepted`は真。CAM-Aの版の欄はCAM-Bの欄を参照で持つ。有効な行の集合は`static_assert`が見張る）。実機では、T1（CAM-Bに選んだ値）、T2（CAM-AのISO。CAM-Aの本体の照合は表と一致）、T3（CAM-Aの残り4項目を1回の確定で）を試して、どれも読み戻しと読み直しが一致した（下の「実機の事実」）。有効にするのは、下の「有効にする順」の段ごとに、前の段が実機で一致してから使う、表を開く別のcommitだけ（使う＝起動する・mainへ入れるのは、前の段が一致した後）。本ADRの承認は、開発用プレビューの段B（ADR-0038の段の呼び名）に限る。追記（#351・#416、2026-12-07の所有者の決定。ADR-0050の「所有者の要件と決定」の11）: 前の文の「段Bに限る」は、所有者が改めた。撮影用アプリの「設置・校正」でも、開発用プレビューと同じ「カメラの設定」で、本ADRの5項目を左右それぞれに選んで書ける（ADR-0038の段C。※未実装）。有効にする条件と実機で初めて試す時期は、ADR-0050の決定9の追記とADR-0038の「段Cの前提条件と論点」の追記。
- 決定日: #416の所有者の承認による（日付はIssueの記録による）
- 関連: #416、ADR-0038（本ADRが広げる元。範囲の原則、決定1〜14、ADR-0038の改訂）、ADR-0024（承認済みのcapture profileとの照合）、#415（色と明るさの合わせ）、AGENTS.md、`docs/WPD_DUAL_PREVIEW.md`（「#416 カメラごとに値を選んで書く画面」の節と、書き込みの「実行」）、`docs/D810_PC_CONTROL_CAPABILITIES.md`、`third_party/PTP_PROTOCOL_REFERENCES.md`、`src/phase0/include/a0/phase0/experimental/d810_settings_choice.hpp`、`src/phase0/include/a0/phase0/experimental/d810_settings_plan_chosen.hpp`
- 背景: ADR-0038は、CAM-Aから読んだ値をCAM-Bへ写すことだけを認め、操作者が値を選ぶ機能を「入れるなら将来の別のADR」とした（ADR-0038の「未決への回答」の1）。吊り下げたリグでは本体のボタンに手が届かないので、CAM-Aの値そのものを変えたい時や、左右で違う値にしたい時に、PCから変えられないと作業が止まる。所有者は、最終的にソフトの側から設定を変えられる仕組みを持つ方向を示した（ADR-0038の「改訂案その2」の発端）。本ADRがその「別のADR」に当たる。安全の条件はADR-0038の承認に付いた条件のまま（カメラを壊しうる設定は変えられないようにし、一般的なカメラの設定と同じ範囲にとどめる）。
- 実機の事実（値は書かない）: ADR-0038とその改訂でCAM-AからCAM-Bへ写す5項目（ISO・WB・測光・絞り・シャッター速度）は、実機で1回に1項目ずつ書き、どれも読み戻しが一致した。選んだ値の経路は、T1（CAM-Bの1項目）とT2（CAM-Aの1項目）を実機で試して、読み戻しと読み直しが一致した。その後、CAM-Bの残り4項目（シャッター速度・絞り・WBの種類・測光）を1回の確定で書き、4項目とも読み戻しが一致し、読み直しで撮影の止めが残らず、CAM-Aへの書き込みは無かった。続けてT3として、CAM-Aの同じ4項目を1回の確定で表の順に書き、4項目とも読み戻しが一致し、読み直しで撮影の止めが残らず、CAM-Bへの書き込みは無かった。4項目は書く段の期限に余裕を持って収まった。さらに、両台に3項目（ISO・シャッター速度・測光）を、CAM-B、CAM-Aの順に台ごとに1回の確定で書き、どちらも一致した。確定と設定の画面の操作は所有者が行った。実機で試していないのは、CAM-BとCAM-Aの項目を1回の確定に混ぜた計画、5項目すべてを1回の確定で書く計画、途中で不一致になった時の止まり方（偽のaccessの試験だけ。※未検証）。

### ADR-0041の所有者の決定（#416）

1. 目標: PCでカメラごとに値を選べる（例: CAM-AはISO 100、CAM-BはISO 200）。CAM-Aにも書く。
2. 書く順: CAM-Bが先、CAM-Aが最後。
3. 項目: ISO・シャッター速度・絞り・WBの種類・測光。WBの自動と蛍光灯は一覧に残すが、その型（自動の型・蛍光灯の型）は写さない・書かない。プリセットの中身・色温度・微調整は書かない。測光は値を選ぶ画面で選べる。
4. ISOの幅: 標準の範囲（64〜12800）だけ。Lo・Hiは出さない。値の並びは本体が返す一覧を使う。
5. 露出は1秒以下。Bulb・Timeは書かない。露出モードとISO感度自動制御の書き込みは広げない。
6. CAM-Bの書き込みが途中で失敗した時は、まだ送っていないCAM-Aの値も、両台を合わせるまで撮影を止める対象に含める。
7. 止めが掛かっている間に設定の画面を閉じても、ライブは自動で再開しない（手の「ライブ再開」では再開できる）。
8. 「Aと同じにする」を使う時に、CAM-AがMである事までは求めない。
9. 再送しない。自動の入口（コマンドライン、UIの自動操作）は無い。確定は人が押す。
10. 有効にする順: CAM-Bに選んだ値（T1）→ CAM-AのISO（T2）→ CAM-Aの残り4項目（T3）。T1とT2は、実機で1項目を確かめてから次へ進む。T3は、CAM-Aの最初の1項目（ISO）がCAM-Aで単独で一致した後なら、同じ機種・同じ版のCAM-Bで単独で一致している項目を、CAM-Aにまとめて書いてよい（確定は1回）。
11. CAM-Aの本体の版の確かめ方: 表のCAM-Aの版の欄にはCAM-Bの欄を参照で入れる（版の文字列を増やさない）。所有者がCAM-Aを読んだ時の照合（ログの`CAM-A settings_write_body_check`の`firmware_match`）が1なら、CAM-AもCAM-Bと同じ機種・同じ版の扱いになる。0なら、CAM-Aには何も送られない。その時だけ、元の手順（所有者がOFFのbuildでCAM-Aの版を読み、表の1行にだけ入れる。T2・T3のexeは作り直す）に戻す。

### 決定

1. **書く相手と値の出どころ**: 操作者が台ごとに選んだ値を、CAM-BとCAM-Aに書く。台ごとに違う値でよい。ADR-0038の「AからBへ写す」は別の操作として残し、本ADRはその文面を変えない。
2. **項目**: ISO感度（`0x500F`）・シャッター速度・絞り（`0x5007`）・WBの種類（`0x5005`）・測光（`0x500B`）の5つ。codeは製品の表（ADR-0038決定13）のものを使う。露出モード・ISO感度自動制御・露出補正は選べない。値を選ぶ計画は露出モードとISO感度自動制御を書かず、書く台はどれも、既にMとISO自動OFFを読んでいる事を求める。露出補正、ピクチャーコントロール、アクティブD-ライティングなど、ここに無い項目と、ここに無い計画の種類は無効のままで、入れるなら項目ごとに別の決定が要る（ADR-0038の範囲の原則）。
3. **値**: 書く相手の本体が自分のPropDescで広告した値のうち、次を満たす値だけを、一覧から選ぶ（自由入力は置かない）。
   - ISO: 64〜12800。Lo・Hiは出さない。
   - シャッター速度: 1秒以下の有限の値。Bulb・Time・1秒を超える露出は書かない。
   - 絞り: 本体の一覧の値。
   - WB: 名前を確かめた種類だけ（Automatic・Daylight・Fluorescent・Tungsten・Flash・Cloudy・Shade）。Manual・One-push Automatic・Color Temperature・Preset は本体の別の中身に頼るので、選ばない。種類ごとの微調整、Automaticの時の型（`0xD141`）、Fluorescentの時の型（`0xD14F`）、プリセットの中身、色温度は書かない。
   - 測光: 中央重点・マルチパターン・スポット（値2〜4）。値1は公開の資料に名前が無いので選べない（「写す」では1〜4のまま）。
   - ISOの幅と1秒の上限はコンパイル時の定数で、`static_assert`が上限を見張る。広げるのは決定とレビュー付きのcommitで、実行時の入力では変わらない。
4. **計画**: 「N 件を書き込む…」を押すと、書き込みの経路が自分で両台を読み直し、その最後の完全な読み取りから計画を作る。1つでも拒否があれば計画全体を拒否する（一部だけ通さない）。今の値と同じ選びは書かない。確定の画面に台ごとの「今の値 → 書く値」と書く順を出し、人が確定を押した時だけ書く（ADR-0038決定5の確定の手順）。
5. **「Aと同じにする」**: CAM-Bの行で選べる。計画を作る時に、CAM-Aの選び（無ければCAM-Aの今の値）で解く。CAM-Aの値を元にするだけで、CAM-Aに書かない時は、CAM-AがMである事までは求めない（書く台がMとISO自動OFFを読む事は変わらない）。CAM-Aの今の値で解いた時は、その値が実行の前に変われば送らない。
6. **書く順**: CAM-Bの項目を全部書いて読み戻してから、CAM-Aの項目を送る。台の中は表の順。CAM-AとCAM-Bを同時に開かない（ADR-0038決定6）。
7. **gateと記録**: gateは、そのsessionを開いた1台の、確定した計画の項目にだけ標準の`0x1016`を通す（ADR-0038決定9のArmを台ごとにした形）。どちらかの台で1項目でも失敗・不明になれば、操作の掛け金が落ち、どちらの台にも残りを送らない。最初の`0x1016`の前に、計画と書く相手すべての前の値を記録に書いてflushし、書けなければ1件も送らない（ADR-0038決定11を両台に広げた形）。書く直前に、書く相手ごとにLive状態（`0xD1A2`が0）・露出モード・ISO自動・その項目のPropDescを読み直す。期限は両台の残りの項目の全部で数える（秒数は`docs/WPD_DUAL_PREVIEW.md`。※仮）。
8. **1回だけ、巻き戻さない**: 各命令は1回だけ送り、再送しない。前の値への自動の書き戻しはしない（ADR-0038決定7）。
9. **撮影の止め**: 1件以上送った書き込みが一致で終わらなければ、撮影を止める。止めが値を選ぶ計画を含む履歴の時、解けるのは、読み直しで、計画した項目（写す操作の項目も含む）がそれぞれの台で最後に計画した値を返し、それらの台がMとISO自動OFFを読む時だけ。CAM-Bの書き込みが途中で失敗・不明になった時も、まだ送っていないCAM-Aの値は止めの対象に残る（解くには、CAM-Aを本体でその値にする）。記録の一部が読めない時、または送った可能性のある操作のstepの行が計画の行と合わない時は、ADR-0038決定8の比較（止めの対象の項目がCAM-AとCAM-Bで一致）でだけ解ける。記録があって読めない時は解かない。本体の別の中身に頼るWBの値は一致と数えない。窓を閉じても再起動しても解けない。不一致だけの止めの間は、それを直す計画を通す。それ以外の止め（不明・終わりの記録が無い・記録が読めない）の間は、計画を作らず実行もしない。
10. **ライブの再開**: 設定の画面はライブの領域と入れ替わる。画面を閉じた時にライブを自動で再開するのは、画面自身がライブを止めた時だけで、撮影の止めが掛かっている間、撮影の失敗の後、切断の失敗の後、窓を閉じる途中、読み取り・読み直し・実行が終わらなかった時は、自動では再開しない。手の「ライブ再開」では再開できる。
11. **入口**: 画面の操作だけ。コマンドラインの入口とUIの自動操作の入口は無い。AIは、所有者がその1回を明示して許した時（書き込みは計画を見た後）を除き、設定の画面の開閉・値の選択・書き込みと確定のボタンを、UIの自動操作やscriptで押さない。
12. **有効にする手段**: 有効な行・計画の種類・property code・本体の機種と版は、リポジトリの中の固定の表（コンパイル時の定数）だけで決め、レビュー付きのcommitでだけ変える。ファイル・環境変数・レジストリ・コマンドラインの引数・UIの自動操作では何も有効にならない（ADR-0038の範囲の原則と決定13）。CAM-Aには、表がCAM-Aのその行を有効にし、本体が表の名前のCAM-Aの機種と版を返す時だけ書く。本体の版の文字列は本書に書かない。
13. **使わないもの**: `0x90C2`（ChangeCameraMode）、`0x9207`、ほかのvendor operation、firmware・カード・記録先・カスタムメニューの変更は、本ADRでも認めない。書いたことを承認済みのcapture profileとの照合の代わりにしない（ADR-0038不変条件6）。

### 有効にする順

承認の後も、段を1つずつ進め（段T3のコードはCAM-Aの残り4項目まで開く）、どの段も実機の書き込みの前に、所有者の別の承認（対象・項目・回数・止める条件）を取る。複数項目の計画は、その各項目がその台で単独で一致した後にだけ試す。ただしCAM-Aは、最初の1項目がCAM-Aで単独で一致した後なら、同じ機種・同じ版のCAM-Bで単独で一致している項目をCAM-Aにまとめて書いてよい（AGENTS.mdの決まりの文）。

| 段 | 開くもの | 次の段へ進む条件 |
|---|---|---|
| T1 | CAM-Bに選んだ値（`kD810Adr41Accepted`と`chosen_values`を真にする。表の行は変えない） | CAM-Bで1項目を書き、読み戻しと読み直しが一致した |
| T2 | CAM-AのISOの行と、CAM-Aの本体の版の欄（CAM-Bの欄を参照で入れる。所有者の決定11） | 所有者がCAM-Aを読んだ時の照合で`firmware_match=1`になり、CAM-AのISOを書いて、読み戻しと読み直しが一致した |
| T3 | CAM-Aの残りの行（シャッター速度・絞り・WBの種類・測光）の4行を、1 commitで開く。確定は1回で、4項目を表の順に書く。途中で一致以外になれば、その項目で止まり、残りは送らない。4項目を1回の確定にしてよいのは、表のCAM-Aの版の欄がCAM-Bの欄の参照のままで、T2の読み取りでCAM-Aの本体の照合が一致した時だけ。版が違う時は、CAM-Aの行を1段に1行ずつ開く | 4項目が読み戻しと読み直しで一致した（途中で止まった時は、読み直しの後、別の承認で残りを選び直す） |

T3の確定の前の条件（所有者の承認に入れる）: (1) 計画はCAM-Aだけの4項目で、CAM-Bの項目を同じ確定に混ぜない。(2) 直前のT2の結果がCAM-Aの読み取りで`firmware_match=1`、書き込みが一致、読み直しで止めが無い。(3) 両台に同じ型のレンズが付いている。(4) WBは自動・蛍光灯以外の名前のある種類にする（自動・蛍光灯の型は書かないので、色まで揃うとは限らない。型の差を承知の上で選ぶ時は、その旨を承認に書く）。(5) 4項目が書く段の期限に収まる事。T2の確定から結果までの秒数の4倍が40秒を超えるなら、T3を2回に分ける（実機のT3では、4項目は1回の確定で書く段の期限に余裕を持って収まった）。

各段のcommitの前の作業（レビュー・独立の試験・漏えいの照合など）は、securityの確認（#416）の申し送りに従う。中身は※要確認（本書には写していない）。

### 増える危険と、それへの手当て

- CAM-Aへの書き込み: CAM-Aは合成と校正の基準で、承認済みのprofileとも照合される。手当て: CAM-Aは最後に書き、CAM-Bで失敗・不明になればCAM-Aへは1件も送らない（決定6・7）。CAM-Aに書く計画の確定の画面には、基準のカメラである事と、撮影用アプリでは、承認した撮影の設定と違う値になると撮影の前に止まる事を出す。CAM-Aの行は段T2（ISO）とT3（残り4項目）で開く。
- 片方だけ書けた状態: CAM-Bだけが変わってCAM-Aが変わらない状態が残りうる。手当て: 計画したすべての値（送っていないCAM-Aの値も含む）を読み直しで確かめるまで撮影を止める（決定9）。巻き戻しはしない。
- 台ごとに違う値: 左右の露出が違うまま撮れる。手当て: 違う値は操作者が選んだ時だけで、確定の画面に台ごとの値を並べる。左右の明るさの比は合成の側（#415）で扱う。
- 値が同じでも色が合わない: WBのPreset・Color Temperatureや、自動・蛍光灯の型は本体の中身に頼る。手当て: 選ばない・書かない。止めの比較では一致と数えない（決定3・9）。
- 有効にする手段の抜け道: 手当て: 固定の表とレビュー付きのcommitだけ（決定12）。承認や「実機で確かめた」に見えるファイルを置いても何も有効にならない事を試験で固定している（`docs/WPD_DUAL_PREVIEW.md`の試験の項）。
- 撮影の前提との衝突: 画質・画像サイズ・フォーカス・記録先、撮影や時間の動きを起こす設定（インターバル、ブラケティング、セルフタイマー、長秒時ノイズ低減など）は項目に入れない（決定2）。

### 改定の対象

| 対象 | 状態 |
|---|---|
| AGENTS.md（#416の段Bの項と、ADR-0041の例外の項） | 所有者が承認した文面が入っている。複数項目の計画の条件に、CAM-Aについての例外を1文足した（所有者の決定10） |
| ADR-0038 決定2・3、不変条件2（CAM-Bだけに書く、Aから写すだけ、Aには書かない） | 段Bの値を選ぶ計画については本ADRが上書きする。ADR-0038の本文には、ADR-0041 で改めた旨の案内を入れた（#456） |
| ADR-0038 決定8（止めを解く比較） | 値を選ぶ計画を含む履歴では決定9の規則。写すだけの履歴はADR-0038のまま |
| `docs/WPD_DUAL_PREVIEW.md` | 値を選ぶ画面と計画の節がある（表の行は段ごとに開く。今の段は同ADRの冒頭） |
| `docs/D810_PC_CONTROL_CAPABILITIES.md` | 段T1以降で行を開いた時に追従する |

### 範囲外と未決

- 本番の画面（段C）へ広げる事。本ADRは段Bに限る（ADR-0038の段Cの前提条件は変えない）。
  - 追記（#351・#416、2026-12-07の所有者の決定。ADR-0050の「所有者の要件と決定」の11）: 段Cへ広げる事は、所有者が決めた（状態の行の追記）。
- 露出補正・ピクチャーコントロール・アクティブD-ライティング・色温度・微調整・プリセットの番号の選択・白を測る操作。どれも別の決定が要る（ADR-0038の改訂案その2の案B〜F）。
- 承認済みのcapture profileの照合は測光を比べない（`src/m3/OperatorShell/Hardware/HardwareSingleCaptureProfileStore.cs`）。測光の食い違いを撮影の前に見つけるのは決定9の止めだけ（※要確認: profileの照合に足すかは段Cの論点）。
- 実機のPropDescが列挙か範囲か、ISOのLo・Hiの符号化、日本語の表示名、書く段の期限（※未検証・※仮。`docs/WPD_DUAL_PREVIEW.md`の※未検証の項）。

## ADR-0043: 継ぎ目の色の補正は、値の推定をPythonの道具で行い、画像に当てる式はC++の1つにする

- 状態: Accepted（#429、所有者）。承認の中身は下の「ADR-0043の所有者の決定」の1〜6。本ADRは置き場所と境目を決めたもので、計画を画像に当てる機能を有効にしたものではない。C++の計画の読み手と当てる関数は未実装で、アプリからPythonを呼ぶ所は無い。
- 決定日: #429の所有者の決定による（日付はIssueの記録による）
- 関連: #429、#415（今の色の合わせ方）、#434（校正の流れ）、ADR-0036 決定5（OpenCVを開発ツールだけで使い、製品に同梱しない）、`HG-0005`、`python/README.md`、`python/requirements.txt`、`python/requirements-dev.txt`
- 背景: これまでのコードはC++（合成、カメラの通信）とC#（操作画面）だけで、Pythonは無かった。継ぎ目の色は、合成のたびにC++が測る今の合わせ方（#415）で揃えている。実機では、継ぎ目に残る色の差の中心は、照明の映り込みが左右のカメラで違う場所に出る事だった。計算だけの補正では継ぎ目が分からない所までは届かず、値の求め方はまだ変わりうる。一方で、ライブの合成Cと撮った画像の合成Cで色の当て方が違えば、ライブを見て確かめる意味が無くなる。

### ADR-0043の所有者の決定（#429）

1. Pythonをリポジトリに入れてよい。
2. アプリ本体（画面、カメラの通信、撮影、設定の書き込み）はPythonに移さず、今の言語のままにする。
3. 映像の合成（ライブのC）はC++のまま。
4. 色合わせはPythonで作ってよい。
5. ライブのCと撮った画像のCで、継ぎ目の場所、位置の合わせ方、手順を食い違わせない。
6. 色合わせのPythonは、校正の時と開発の時だけ動く道具にする。撮影のたびには呼ばない。アプリにPythonとnumpyを同梱しない。

### 決定

1. **役割の分け方**: 継ぎ目の色の補正の値は、Python（numpy）の道具`python/a0seam`が求め、計画のファイル`a0.seam-color-plan.v1`に書く。Pythonが書くのは計画だけで、画像を描かない・保存しない・変えない。計画を画像に当てるのはC++の1つの関数とする。
2. **同じ計画、同じ式**: ライブのCと撮った画像のCは、同じ計画を同じC++の関数で当てる。結び目の間の補間（文書のy（mm）について線形、両端は端の値を保つ）も、その関数の中の1か所だけに置く。
3. **境目は計画の書式**: C++が読むのは計画の契約の欄だけで、`diagnostics`（Pythonの証拠）は解釈しない。推定の方法を変えても、後で推定をC++に移しても、計画の書式が同じなら描く側とライブは変わらない。
4. **Pythonが動く時**: 校正の時（色の基準を作る段）と開発の時（保存済みの組から計画を作り、C++で描き直して比べる）だけ。撮影とライブのCはPythonを起動しない。今のアプリにはPythonを呼ぶ所が無い。校正の流れから呼ぶのは#434の後の段で、別の作業とする。
5. **Pythonが無いPC**: 撮影はでき、色は今の合わせ方（#415）のまま。計画が無い時、計画を当てられない時も同じで、撮影もライブも止めない。
6. **同梱しない**: アプリはPythonとnumpyを同梱しない。道具を使うPCには、Python 3.12と`python/requirements.txt`のパッケージを入れておく。
7. **依存**: 実行時の依存はnumpyだけとし、`python/requirements.txt`で版を固定する。試験の依存（pytestとその依存）は`python/requirements-dev.txt`に分け、これも版を固定する。

### 理由

- 撮影のたびに推定すると、値が撮影ごとに変わり、ライブのCと撮った画像のCの色が食い違う元になる。Pythonの有無で撮影の結果が変わる事にもなる。
- 推定を1か所（Python）、当て方を1か所（C++）に置けば、静止画とライブが同じ式を通る事が、運用の注意ではなく仕組みで決まる。
- 推定もC++に書くと、同じ方法を2つの言語で持ち、方法を変えるたびに2か所を直す事になる。所有者は色合わせをPythonで作る事を選んだ。配るPCにPythonを入れられないと分かった時は、計画の書式を変えずに推定をC++へ移せる。

### やらない事

- 撮影のたびの推定（撮影ごとにPythonを呼ぶ事）。
- Pythonで画像を描く事。試験の基準と、開発の道具で比べるための描画は除く（どちらも製品の出力には使わない）。
- 製品の計算にOpenCVのPython版を入れる事。`a0seam`はOpenCVを使わない。

### 影響

- リポジトリに`python/`が入った: `a0seam`（推定の部品）、起動口`estimate_seam_row_gain.py`、合成した画像だけを使う試験（`python/tests/`）、`requirements.txt`、`requirements-dev.txt`、`README.md`。C++とC#のコード、ビルド、製品の出力は変わらない。
- 依存の扱い: ADR-0036 決定5は変えない。PythonとnumpyもOpenCVと同じ扱いで、リポジトリは同梱せず、requirementsで版を指すだけにする。アプリと一緒に配る事になったら、`HG-0005`の範囲にPython本体とnumpyのnativeの部品を足して別に決める。その時はライセンスのファイル一式も一緒に配る（numpyのWindows向けwheelは、OpenBLAS、LAPACK、libgfortranなど別のライセンスの部品を含む。一覧は`python/README.md`）。
- 文書: `docs/ARCHITECTURE.md`の技術スタックと、`docs/CURRENT_STATUS.md`の配布の行・`HG-0005`の行・Partialに追従した。`AGENTS.md`のDevelopmentの行は、所有者が差分を見て承認してから直す（未反映）。

### 未決（※要確認）

- 計画を読むC++の読み手と、計画を当てる関数（未実装）。読み手が拒否する条件と、書式の文書もその作業で決める。
- 校正の流れのどこで推定を動かすか（#434の後の段）。アプリがPythonを子プロセスとして起動する時の決まりは、securityのレビューを通す。
- 基準の撮影（白と黒）から値を求める方式への移行。同じ計画の書式に、閉じた符号を足して入れる見込み。
- Pythonとnumpyを配る事になった時の扱い（`HG-0005`）。

### 追記（#429、所有者の承認）: 継ぎ目のなじませ

継ぎ目のなじませは、rgb-paperの色合わせの後で、行ごとの色の差をBに足す。その値は、描いている2枚の絵から、ライブのCと撮った画像のCの両方が呼ぶ1つのC++の描画の関数の中で測る。同じ関数を通るので、2つは食い違わない。`a0.seam-color-plan.v1`のファイルを使わず、Pythonを呼ばない。後で、測った計画がこれに代わる時も、本ADRの計画の書式と、当てるC++の関数は1つという決まりは、そのまま残る。

追記（ADR-0046の改定案2・#437）: 撮影の写真から位置を直した時の作り直しの合成と、最後の砦の合成（ADR-0046の改定案2。実装の状態はその節に書く）も、同じC++の描画の関数で色を当てる。色の道（推定はPythonの道具、当てる式はC++の1つ）は変えない。

## ADR-0044: 開発用プレビューの撮影を、ライブビューを開いたまま AF なしの SDRAM 撮影で行う（段P・段1・段2）

- 状態: Proposed（#426 段階4）。段Pの決まりの文だけを先に承認してもらい、段1・2は段Pの実機の結果を見てから決める。
  - 追記（#426、2026-12-28。ADR-0050の「所有者の要件と決定」の28）: 所有者の指示で、撮影用アプリのCamera Agentに借りる撮影を入れる（既定OFFのoption）。決定2の「段Pで両台とも…分かった後に」は、撮影用アプリには当てない。代わりに、最初の実機の確かめで、CAM-AとCAM-Bの両方を片台撮影から順に確かめる。CAM-Aでは、探り（段P）でライブを開いたままの撮影を試していない。2026-12-25に、所有者が操作する撮影用アプリの両台撮影で、CAM-AとCAM-Bの両方が借りる撮影で撮れた（片台撮影から順に、の確かめはしていない。※未検証）。開発用プレビューの段1・段2は、上の文のまま。
- 決定日: 未定
- 関連: #426（段階4）、#389（二台撮影の1取引）、#381（完了通知の観測）、#343・#345（撮影前の点検）、#430（未分類の知らせ0x4005）、#373（ライブの連続時間）、#331（AF・微調整）、ADR-0036（不変条件2）、ADR-0035（不変条件3）、ADR-0032（1-A）、ADR-0038・ADR-0041（決定13）、`docs/WPD_STILL_CAPTURE.md`、`docs/WPD_PREVIEW_FOCUS.md`、`third_party/PTP_PROTOCOL_REFERENCES.md`
- 背景: 開発用プレビューは、撮る前に両方のライブを止めて閉じ、AFなしのSDRAM撮影（`0x90C0` / `0xFFFFFFFF`）を送っている。両台のフォーカスモードセレクターがAFのまま、PCのAFで両台とも合焦の応答を得た後に二台撮影をすると、片方は保存され、もう片方は撮影の後のDeviceReadyでOutOfFocus（`0xA002`）を返して止まった。アプリはAFを送っていないので、ライブを閉じた後に本体が自分の合焦の判定でレリーズを止めている見立て（※未検証）。セレクターをMにすれば撮れるが、AFのたびに本体に触る事になる。公開の2つの実装（digiCamControl、libgphoto2）は、ライブ中の撮影ではライブを止めずにAFなしで撮る。メーカーのPC制御ソフトもライブビューの窓から撮る。D810がライブ中の`0x90C0`を受けるか、その時にAFが走るか、撮影の後にライブが続くかは、公開の資料に無い。

### ADR-0044の所有者の要件と選択（#426）

1. 要件: 「AF と シャッターボタンは別で考える必要があります。カメラコントロールプロで撮影するときは、撮影ボタン押下したら AF→シャッターとはなりません。AF(手動)→シャッター（手動）で動作しなければいけない。」
2. 運用: 両台のフォーカスモードセレクターはAFのまま。PCのAFボタンで合わせ、PCの撮影ボタンで撮る。本体には触らない。
3. 選択: 本体のカスタムメニューa2を変える案は採らず、ライブを開いたまま`0x90C0` / `0xFFFFFFFF`で撮る案で進める（「２で進めて」）。`0x9207`は使わない。

### 決定

1. **段P（探り）**: 既定OFFのbuild option `A0_BUILD_WPD_LIVE_CAPTURE_PROBE` の実行ファイルだけに、画面の操作を1つ足す。固定の定数が名指す1台（CAM-Bが先、CAM-AはCAM-Bの結果を見たレビュー付きのcommitの後）に、1プロセスで1回だけ、ライブを開いたまま`0x90C0` / `0xFFFFFFFF`を送る。応答、撮影の後のDeviceReady、シャッターの前後のeventのcodeと数、objectの有無、完了通知、撮影の後のライブの状態を記録する。画像は1回だけ取り込み、本体に残さない。シャッターが拒まれた時、またはシャッターの後に想定の順序から外れた事（結果が不明、撮影の後または取り込み前のDeviceReadyがbusyの後の`0x2001`でない、想定外のevent、objectが2個、`0x4002`、完了通知の観測中のeventの読みの失敗など）が起きた時は、そこで止まる。その後に送るのは、既存の上限の内で帰属した1個を探すためのeventの読みと、その1個の`0x1008`・`0x1009`を1回（partialへ）だけで、完了通知の観測、`0xD1A2`の読み直し、ライブの1枚読みは送らない（ログに`live_after=not_read`と残す）。最後は両方のライブを「ライブ停止」と同じ経路で止め、Startは送らない。撮影の経路は変えない。
2. **段1（単台）**: 段Pで両台とも撮影が通り、AFが走らず、撮影の後のライブの状態が分かった後に、単台の撮影ボタンをライブを開いたままの経路に替える。
3. **段2（二台）**: 段1の後に、#389の1取引をライブを開いたままの順に替える。両方のworkerを止める → A、Bの順にそれぞれのsessionで点検 → Aのシャッター → Bのシャッター → Aの取り込みと保存 → Bの取り込みと保存 → 両方の完了の観測 → ライブの扱い。
4. **sessionの持ち主は1人**: 撮影は、workerが今のフレームの転送をENDまで終えて止まった後に、そのsessionを借りる。1つのsessionに送るのは、その時の持ち主（workerか、借りた撮影）だけ。持ち主の切り替えは1つのatomicで行う。
5. **専用のgate**: 借りたsessionでだけ、静止画の撮影と同じ命令（DeviceReady、撮影の設定の3つの読み取り、CheckEvent、1回のシャッター、認めたobjectの情報とデータ、自分の転送のREAD・END）を通す。ライブ・静止画・設定の既存のgateは変えない。
6. **ライブの条件**: 撮る前に`0xD1A2`が1である事を求める。ほかの点検（JPEG Fine、FX L、eventの基準線、DeviceReady）は今のまま。
7. **eventとobject**: ledgerは今の`WpdStillEventLedger`の規則。足してよいのは、`third_party/PTP_PROTOCOL_REFERENCES.md`の公開の出典に名前があり、段Pで観察したcodeだけで、レビュー付きのcommitで足す。名前の無いcodeはシャッターの後なら止める。画像の持ち主は、そのsessionでその取引のシャッターの後に来た`0xC101` 1個だけ。
8. **撮影の後のライブ**: `0xD1A2`を1回読む。1で次のフレームが普通に読めればそのまま続ける（Startなし）。0なら両方を止めて閉じ、今の撮影の後と同じく新しいchannelで開き直す。それ以外、または撮影の失敗・不明では、両方を止めて自動では開き直さない。段Pでは、想定外の後はこの読み直しも行わない。段Pの結果に合わせて、使わない分岐は決定から外す。
9. **ライブの連続時間**: 撮影を始めるのは、撃つカメラのライブの開始から段Pで5分、段1・2で7分（どちらも※仮）を過ぎていない時だけ。本体のc4（10分）の自動終了と撮影の取引を重ねない。
10. **使わない物**: `0x9207`、`0x90CB`、撮影の取引の中でのAF・レンズ駆動・AF枠の移動・ライブの開始と終了・フレームの取得、設定の書き込み（a2、AFモードを含む）、カード・記録先の操作、`0x90C3`とobjectの削除。
11. **入口**: 画面の操作だけ。人が押す。コマンドライン、ファイル、環境変数、UIの自動操作では有効にならない。AIはUIの自動操作やscriptで押さない。実機で使う時は、そのたびに所有者が対象・回数・止める条件を承認する。
12. **今の経路を残す**: ライブを閉じてから撮る経路は、コマンドラインの撮影の診断（`--capture-a`・`--capture-b`・`--capture-smoke`）の経路として残す。ボタンをどちらの経路に向けるかは、レビュー付きのcommitだけで変える。

追記（#426、2026-12-28。撮影用アプリの1段目。ADR-0050の「所有者の要件と決定」の28）: 撮影用アプリの借りる撮影は、上の決定と次の所が違う。
- 決定3・4: 撮影の後はsessionを返し、必ずライブを全部止めて閉じる。
- 決定5: 専用のgateを作らず、今の静止画の撮影のgateをそのまま使う。通す命令は同じ。
- 決定6: `0xD1A2`が1である事に加え、シャッターの前のDeviceReadyが`0xA002`なら「準備中ではない」として進む。
- 決定8: 撮影の後の`0xD1A2`の読み直しと、Startなしで続ける事は、1段目に入れない。
- 決定9: ライブの長さで撮影を断らない。待ちに入る前か、待ちの途中でライブが終わっていた時の扱いは28のとおり。
- 決定12: ライブを閉じてから撮る経路は、コマンドラインの診断だけでなく、撮影用アプリでも、借りられない時の撮り方として残す。
- 「退ける案」の「撮影の後は毎回ライブを閉じて開き直す（今と同じ）」: 1段目は、はじめの一歩としてこの形を採る。退けるのは、撮影の後もライブを続ける次の段から。

### 守る不変条件

1. `0x90C0` / `0xFFFFFFFF`は1台に1回。再送しない。channelとledgerは取引ごとに作り直す。
2. 1つのsessionに同時に送る者は1人。持ち主の切り替えはフレームの転送の境目でだけ。
3. 撮影の取引の中でAFもレンズ駆動もAF枠の移動もしない。AFと撮影を1つの操作にまとめない（#426の段階5の「枠＋AF」に撮影は入れない）。
4. 本体の設定を書かない。`0x9207`を送らない。
5. 画像の持ち主が曖昧なら`original.jpg`にしない（partialだけ）。古い画像を代わりに使わない。
6. SDKのsessionを開かない。WPDのsessionは2つまで。leaseを全sessionのCloseまで持つ。
7. 期限を過ぎたら、次のtransport・保存・成功状態を始めない。取得済みのpartialとoriginalは消さない。
8. 本体の応答と光学的な合焦を同じものとして扱わない。

### 退ける案

| 案 | 退ける理由 |
|---|---|
| ライブを開いたまま`0x9207`で撮る | AGENTS.mdの36・63行、ADR-0036決定2、ADR-0041決定13が禁止している。digiCamControlはD810の型でも、ライブ中は`0x90C0`だけで撮っている（NikonBase.csの`CapturePhotoNoAf`、D810の型はこれを上書きしない）。段Pで`0x90C0`が通れば要らない。通らなかった時は、所有者の判断の材料として出す |
| 所有者が本体でa2（AF-S時の優先）をレリーズに1回だけ変える | 所有者が本体の操作をしないと決めた。撮影の時にAFが走る場合には効かない |
| PCからa2（`0xD049`）を書く | AGENTS.mdの49行が名指しで禁じている。カスタムメニューの変更はADR-0041決定13の外。値の名前は他機種の表にしか無い |
| 撮る前にAFモード（`0xD161`）をMFに書き、撮った後に戻す（digiCamControlのライブの外の方法） | 撮影の取引の中に書き込みが2回入る。戻しに失敗するとMFのまま残る。AGENTS.mdの35・49・58行、ADR-0041決定2に当たる |
| a4をAF-ONのみにする | 説明書では、a2がフォーカスのままなら合焦できない時は切れない。単独では効かない |
| AF-Cにしてa1をレリーズにする | 本体の操作が要る。AF-Cは押している間合わせ続けるので、撮影の時にAFが走る危険が大きい |
| 今のまま（AFで合わせた後に本体でMにする） | AFのたびに本体に触る。Mの運用でピントがずれた記録がある |
| 撮影の段をworkerに頼む形（sessionを貸さない） | #331の「workerだけが送る」は守れるが、#389の取引のコードを作り直す事になり、A・Bのシャッターの間にスレッドの受け渡しが入る |
| 撮影の後は毎回ライブを閉じて開き直す（今と同じ） | 段Pでライブが続くと分かれば要らない。毎回のStartは、Startが`0x2019`を返した記録があるので失敗の元を増やす。ライブが撮影で終わる本体では、この形を決定8の分岐として残す |

### 実機の受入

- 段P（CAM-B、次にCAM-A。それぞれ別の承認で1回）: 押す前にPCのAFで合わせ、PCの「近」でわざとぼかす。記録が揃うこと（シャッターの応答、撮影の後のDeviceReady、eventのcodeと数、objectの取り込みの結果、`0xD1A2`、撮影の後の1枚、AF枠の言葉の前後）。再送が0、設定の書き込みが0、Startが0、ほかのカメラのI/Oが止めの間に0。保存した画像がぼけたままなら、撮影の時にAFは走っていないと読む。
- 段1（各カメラ1回ずつ、合焦させた状態で）: 保存され、OutOfFocusが出ない。撮影の後のライブが決定8のとおりに扱われる。続けて同じカメラでもう1回撮り、前の撮影の完了通知が残って止まらない事を見る。
- 段2: 二台撮影を1組。両方が保存され、再送が0、`shutter_gap_ms`を記録する。その後、同じ窓で2組目（#343と同じく、表示された結果を見てから）。
- 品質はこれまでどおり#385のゲートで見る。本ADRの受入は、撮影が要件どおりに動く事の確認で、合成の品質の受入ではない。

### 影響と改定の対象

| 対象 | 扱い |
|---|---|
| AGENTS.md | 段Pの項を足す（この枝に入れてある。所有者が差分を見て承認するまでmainに入れない）。段1・2は36・40・47・49・52行の差分と新しい項 |
| ADR-0036 不変条件2（撮影の前にすべてのライブを閉じる） | 開発用のWPDプレビューに限って本ADRが例外にする。製品の経路（WPF・SDK）には効かせない。追記（#426、2026-12-28）: 撮影用アプリのWPDの経路にも、既定OFFのoptionを入れたCamera Agentに限って例外を効かせる（ADR-0036の不変条件2の追記）。SDKの経路には効かせないまま |
| ADR-0035 不変条件3、ADR-0032 1-A | 製品の経路の決まりなので変えない |
| `docs/WPD_STILL_CAPTURE.md` | 段Pの節、段1・2の順序と表 |
| `docs/WPD_PREVIEW_FOCUS.md` | 「通信はカメラごとのworkerだけ」を「その時の持ち主だけ」に直す（段P） |
| `third_party/PTP_PROTOCOL_REFERENCES.md`、`third_party/digicamcontrol-NOTICE.txt` | 段Pの出典の節 |

### 未決（※要確認）

- D810がライブ中の`0x90C0`を受けるか、AFが走るか、撮影の後にライブが続くか、どのeventが来るか（段Pで確かめる）。
- ライブ中の撮影で、本体のc4の時計が戻るか。
- 取り込んだ後のSDRAMの画像を、削除の命令なしで本体がどう扱うか。
- 撮影の後に、AF枠の位置やライブの拡大の状態が戻るか。
- 期限と時間の上限の値（60秒、5分、7分、3秒）。

### 段Pの実装の置き場所

- 許可リストと手順: `src/phase0/include/a0/phase0/experimental/wpd_live_capture_probe.hpp`（このheaderはoptionが無いと`#error`で止まる）。sessionの持ち主の状態: `preview_session_owner.hpp`。画面とCameraの側: `src/phase0/experimental/wpd_dual_preview_live_probe*.hpp`。
- 試験: `wpd_live_capture_probe_contracts`（許可リストと手順を偽の本体で）、`preview_session_owner_contracts`、`preview_live_capture_probe_ui_contracts`（optionがONのbuildだけ。カメラを使わない）、`preview_live_capture_probe_binary_contracts`（OFFのexeに入口が無いこと）、`preview_live_capture_probe_source_contracts`（シャッターの組み立てと送信が1か所、ボタンへの合成クリックが試験の中だけ）。
- 手順と実機の操作: `docs/WPD_STILL_CAPTURE.md`の「ライブを開いたまま撮る探り」。

## ADR-0045: 4台（2×2）の配置に備えて、カメラの名前・位置・継ぎ目と、基準と対象のカメラの欄の呼び方を先に決める（文書だけ）

- 状態: Proposed（#438）。2026-11-18に所有者が、3台目・4台目のカメラの名前、合成の新しい呼び名、その呼び名に直す時期の3点を決めた（下の「ADR-0045の所有者の決定」）。ほかの点は決定待ち。文書だけの案で、コード・書式・試験は変えない。ただし#434の記録3種だけは、2026-11-19の所有者の決定により、本ADRの採用を待たずに先に形を変えた（下の「ADR-0045の所有者の決定」、今やる物の2）。
- 決定日: 未定（上の3点は2026-11-18）
- 関連: #438、#434（撮影の1組からの校正の取り直しと、その記録3種）、#429（継ぎ目の色の計画）、#437（ライブのCの位置P）、ADR-0030、ADR-0031、ADR-0034（rig profile 2.0.0）、ADR-0036（表示専用の合成C）、ADR-0037（縦一直線の継ぎ目）、ADR-0038・ADR-0041（設定の書き込み）、ADR-0043（色の計画）、ADR-0044（不変条件6）、`docs/design/rig-profile-v2.md`、`docs/design/fixed-composite-registration-formats.md`、`docs/design/recalibration-from-pair.md`
- 背景: 今はD810を2台、左右に並べて使っている（CAM-Aが左、CAM-Bが右。吊り下げで、合成の前に両方の画像を180°回す）。上段に2台・下段に2台の2×2、合わせて4台の配置が前提になる可能性が高い。まだ確定ではない。確定してから書式を直すと、公開済みの書式の版上げと、ライブのCとJPEGのCの一致の試験の書き直しが要る。確定の前に位置合わせや画面を4台用に作り変えると、使わないかもしれない作りを抱える。そこで呼び方だけを先に決め、これから足す書式・記録の欄を、4台になっても名前を変えずに済む形にする。

### ADR-0045の所有者の決定（#438）

2026-11-18に、所有者が次の3点を決めた。

1. 3台目・4台目のカメラの名前は`CAM-C`・`CAM-D`とする（決定1の表の案2）。今の2台は`CAM-A`・`CAM-B`のまま。
2. 合成（今「C」と呼んでいる、ライブの合成の画面と、保存する合成の画像）の新しい呼び名は「M」（MergeのM）とする。
3. 合成の呼び名を実際に直す作業（画面の題と見出し、その文字を見る試験、docs）は、4台が確定してから行う。それまでは今の「C」のまま。

この3点を、決定1と決定6、守る不変条件6、今やる物の4、待つ物に入れた。ほかの点（下の「所有者に確かめる事」の表）は決定待ちで、状態はProposedのまま。

2026-11-19に、所有者が#434の記録3種（推定の記録・校正の報告・確定の記録）について次の3点を決めた。決定4・5を、この3種の分だけ先に決めた事になる。ADR全体の状態はProposedのまま。

1. 形は「揃える」案（基準・対象のカメラの欄を足し、欄の名前にA・Bを埋めている所をカメラの名前で引く形に改める）。
2. 版はv1のまま。公開した後に形を変える時はv2にする。
3. 校正をONにしたビルドを実機で動かした事は無い。

これに合わせて決めた事（設計とレビュー。所有者の決定ではない）:

- 欄の名前: `referenceCamera`・`targetCamera`を3種に足し、推定の記録の`inputs`と校正の報告の`originals`を`originalSha256`（aliasを鍵にしたオブジェクト）に、`cameraBResidualPx`を`targetResidualPx`に、校正の報告の`edgeShareA`・`edgeShareB`を`edgeShare`（aliasを鍵にしたオブジェクト）に改めた。
- 版の決まりの書き方: 公開のmainに入った後に、欄を足す・除く、欄の名前・型・意味を変える時は新しい版（v2）にする。`docs/design/recalibration-from-pair.md`の6節に書いた。
- 書式の文書（`docs/design/fixed-composite-registration-formats.md`）の1節の決まり8は条件v3・報告v8の決まりで、記録3種には及ぼさない（未決の1）。
- 決定3から、実機に改める前の形の記録は無い前提とし、改める前の形を読む仕組みは作らない。

所有者の決定とこれに合わせて決めた事を、決定5の表、今やる物の2、影響と改定の対象、未決の1、所有者に確かめる事の表に入れた。

### 今の呼び方（コードで確かめた事）

2026-11-18に、手元のmain（ee77d69）の木をgrepとファイルの読み取りで確かめた。行番号はこのcommitの物。「C」と「M」の数は、ee77d69に本ADRを足しただけの2f93cccの木で数え直した（コード・試験・ほかの文書はee77d69と同じ）。

- カメラの名前はalias `CAM-A`・`CAM-B`。本体とaliasの対応は照合のファイル（`IdentityMap`）に置き、リポジトリには本体の識別子を書かない。
- 書式の中でカメラを書く形が4つ混ざっている。
  1. aliasを鍵にしたオブジェクト: rig profile 2.0.0の`cameras`・`calibration.inputSha256`・`calibration.fitResidualPixels`（`docs/schemas/rig-profile.v2.schema.json`）、照合のファイル。
  2. aliasを値に持つ欄: 報告v1〜v8の`inputs[].alias`、`a0.saved-review-evaluation-inputs.v1`の`cameraAlias`。
  3. 欄の名前や符号に記号を埋めた物: #434の記録の`cameraASha256`・`cameraBSha256`・`cameraBResidualPx`（2026-11-19に決定4の形に改めた）、色の計画v1の`bindings[].kind`の`capture-original-a`・`capture-original-b`。
  4. 名前と位置を1つにした符号: profileの`documentPlane.cameraOrder`（`CAM-A-left-CAM-B-right`・`CAM-A-top-CAM-B-bottom`）と、コードの`StitchLayout`。
- 左右は文書の座標（x右・y下、profileの`conventions.documentPlane`）で、取付の向きを当てた後の向き。吊り下げでは画像の左右が部屋と逆に写るので、`rotated-180`では両方の画像を180°回してからAを左、Bを右に並べる（`docs/WPD_PREVIEW_MERGE.md`の#361の節）。取付の向き（条件v3の`mountOrientation`）はリグ全体で1つの値で、片側だけの回転は対象外。
- 基準と対象: 条件v3の`basePose`、報告v8の`registration.pose`、ライブの位置P（`live_placement.hpp`）、#434の推定の記録の`estimate.pose`は、どれもCAM-Aに対するCAM-Bの姿勢で、どちらのカメラかを書く欄が無い。色もAを基準にBへ倍率を掛ける（`seam_blend.hpp`の#415の注、ADR-0043）。
- 継ぎ目: 条件v3と報告v8の`seam`は出力の列（`column`）1つで、CAM-AとCAM-Bの間の縦の継ぎ目1本を暗に指す。色の計画v1の結び目は、継ぎ目に沿った位置`yMm`。
- 「C」: ライブの合成と保存の合成を「C」と呼んでいる。ADR-0036の題（表示専用の合成C）、画面の題「A/B Live + C（…）」（`preview_window_title.hpp`）、見出し「C 仮Merge（未校正）」（`preview_merge.hpp`）、書式の文書の「LC＝ライブの C の担当」「C の px」、開発用プレビューのログの行の頭の「C 」（`C live_placement serial=…`など）、試験の名前`preview_fixed_c_ui_contracts`・`preview_live_c_ui_contracts`とそのsmokeの出力の鍵`fixed_c_ui_*`・`live_c_ui_*`。docsでは`docs/`の24のファイルと`AGENTS.md`が「ライブのC」「合成C」「Cの画素」などの形でCを合成の意味に使う（一覧と数え方は「待つ物」の「合成の呼び名をCからMに直す範囲」）。一方で文の中のカメラは、単独の「A」「B」で書いている（「Bの姿勢」）。
- `CAM-C`は今、試験で「受け付けないalias」の例に使っている（docsを除き11ファイル18行。`tests/phase0_tests.cpp`、`tests/dual_bound_live_view_tests.cpp`、`tests/fixtures/calibration-session/negative-cases.json`、`scripts/Test-RigProfileV2Schema.ps1`など。`git grep -c CAM-C`）。docsでは本ADRだけが`CAM-C`を書く。
- 単独の「C」には合成のほかの意味もある。ADR-0038の段C、回復コマンドC（`docs/design/dual-preview-topology-diag.md`、`docs/DUAL_LIVE_WORKER_POC.md`、`docs/MACHINE_OPERATION.md`）、確認点・案の記号（「確認点 A・B・C」「案C」）、式の中のC（`docs/M2_CALIBRATION_LENS.md`の費用C）。

### 「M」の今の使われ方（grepで確かめた事）

2026-11-18に2f93cccの木で、単独の「M」と、「M」に数字や記号が続く形を探した（コードは文字列の中、文書は`` ` ``の外の文。数は本ADRの行を除く）。合成をMと呼ぶ所有者の決定は変えない。直す作業の時に書き分けが要る所として書く。

| 今の「M」の意味 | 場所 | 合成のMとの関係 |
|---|---|---|
| 露出モードのM（マニュアル露出。`0x500E`の値1） | 画面の文字: `d810_settings.hpp` 251（設定の表の値「M」）、`d810_settings_write_screen.hpp`の6行（109・115・210・230・393・683。「CAM-A が M（マニュアル露出）ではありません」「本体を M に」など）、`wpd_settings_write_ui.hpp` 1729・1734（「本体を M に」「M（読むだけ）」）。試験: testsの5ファイル34行（`d810_settings_write_tests.cpp` 19行、`hardware_camera_agent_tests.cpp` 9行と`phase0_tests.cpp` 3行は撮影モードの値「M」、`d810_settings_choice_tests.cpp` 2行、`d810_settings_tests.cpp` 1行）。文書: ADR-0038・ADR-0041（「AがMモード」「AがM」「Mだけ書く」）、`WPD_DUAL_PREVIEW.md`、`CALIBRATION_CAPTURE_PROCEDURE.md`、`PILOT_CAPTURE_PROCEDURE.md`、`D810_PC_CONTROL_CAPABILITIES.md`、`CURRENT_STATUS.md`、引き継ぎの文書（`docs/HANDOFF_*.md`の1つ）、`AGENTS.md`（`exposure mode (M only)`）、`third_party/PTP_PROTOCOL_REFERENCES.md` | 一番近い。設定の書き込みの表（ADR-0038・0041）は開発用プレビューの同じ窓に出て、出ている間は合成の欄の場所を使う（`wpd_dual_preview_ui.hpp` 1777〜1782の`in_place_of_c`の注）。直した後は、同じ窓の同じ場所に、合成の「M」と露出モードの「M」が入れ替わりで出る |
| フォーカスモードとレンズの切り替えのM（マニュアルフォーカス） | `PILOT_CAPTURE_PROCEDURE.md` 79・83、`OPERATOR_GUIDE.md` 109・110（「M（マニュアル）にする」）、ADR-0044の本文（「セレクターをMにすれば撮れる」）、`WPD_PREVIEW_FOCUS.md` 31・64（「露出をMのまま」「本体がMの時」） | 手順書と文書の文。画面の文字には無い |
| 画像サイズのM（D810のL・M・S） | `tests/pc_direct_capture_tests.cpp` 388（「M(5520*3680)」を拒む試験）。製品はLだけ（`dual_hardware_camera_agent.cpp` 270） | 試験の値だけ |
| 計画の段とモジュールの名前（Mと数字） | 段M0〜M4（`docs/ROADMAP.md`）、M7（`CI_COST_PROFILE.md`）、ディレクトリ`src/m2`・`src/m3`・`tests/m3`、名前空間`a0::m2`、`A0CameraStitcher.M3.slnx`、文書`docs/M2_*.md`・`docs/M3_*.md`の35ファイル、設計の実測の項目M1（`design/fixed-composite-registration.md`の11.12節）。文書の中の「M」と数字の形は34ファイルで約155か所（M3 55、M2 52、M1 28、M4 13、M0 5、M7 2） | 数字が続くので、単独のMとは字面が違う。「M2」「M3」が合成の2つ目・3つ目に見えるおそれは残る（※推定） |
| 指摘と確認の番号 M-1〜M-8 | ADR-0038の設計レビューの指摘の番号（`DECISIONS.md` 20行）、コードの注（`d810_settings_write.hpp` 2行、`wpd_settings_write.hpp` 2行、`wpd_settings_write_ui.hpp` 1行）、`tests/m3`の3ファイル26行、`design/dual-preview-topology-diag.md`の手動確認M-1 | ハイフンと数字が付く。合成のMに番号を付ける時は、この形を使わない |
| 作業の大きさの目安 S・M・L | `M2_SEAM_QUALITY_GATE.md`（「G3 評価経路への接続（M）」など12か所）、`M2_AUTO_OVERLAP.md` 7か所、`design/fixed-composite-registration.md`と`design/fixed-composite-lens.md`の表の大きさの列 | 見出しの末尾の「（M）」が、合成の事に見えるおそれがある（※推定） |
| 文と式の変数のM | `WPD_DUAL_PREVIEW.md` 54（「最大 M px」）・169（「違う M」）、`DUAL_LIVE_WORKER_POC.md` 171〜196と`CURRENT_STATUS.md` 115（余裕の時間M。D = W + M）、`worker_preview_dispatcher_tests.cpp`の試験の文3行 | 文の中に単独のMとして出る |
| Mergeの語 | 画面の「両台撮影 → 仮Merge保存」（`preview_window_title.hpp` 81）と見出し「C 仮Merge（未校正）」、`PRODUCT_REQUIREMENTS.md` 49（「映像をMergeする（C）」）、文書の「未校正 Merge」「画像Merge」 | 取り違えではない。MがMergeのMである事と合う |

### 決定（案）

決定1の3台目・4台目の名前と合成の呼び名、決定6の直す時期（4台が確定してから）は、所有者が2026-11-18に決めた。決定6の書き方と読み方、ほかの決定は案。

1. **カメラの名前**: 名前はaliasで、付けた順の記号とする。位置（上下・左右）も役（基準・対象）も名前に入れない。位置はrig profileに、役は記録の欄に書く。今の2台は`CAM-A`・`CAM-B`のまま変えない。3台目・4台目は`CAM-C`・`CAM-D`とする（下の表の案2。所有者が2026-11-18に選んだ）。合成の呼び名は「C」から「M」（MergeのM）に改める。直す作業は4台が確定してから行い、それまでとその後の書き方・読み方は決定6による。文の中の3台目・4台目は、単独の「C」「D」で書かず、`CAM-C`・`CAM-D`か「カメラC」「カメラD」と書く。画面の「CAM-A（左）」の括弧の位置は名前の一部でなく、profileの位置から出す表示とする（今は`wpd_dual_preview_ui.hpp`の719・820行に直書き）。

| 案 | 3台目・4台目 | 合成の呼び名 | 良い所 | 困る所 |
|---|---|---|---|---|
| 1 | `CAM-D`・`CAM-E` | Cのまま | 今の画面・ログ・文書のCが全部そのまま正しい。過去の文書を読む時に、Cがカメラか合成かを迷わない（前の版の案は、この理由で案1を推していた） | Cが抜けて見えるので、理由をprofileの文書と画面の説明に1行書く。DがD810のDと並ぶ（`CAM-`を付けて書けば分かれる） |
| 2（所有者が選んだ案。2026-11-18） | `CAM-C`・`CAM-D` | 「M」（MergeのM）に改める。直すのは4台が確定してから | 記号が続いて自然。Mは画面の「仮Merge保存」の語と合う | 画面の題と見出し、その文字を見る試験、docsのCを直す（範囲は「待つ物」の表）。ADRの本文など直さない文書ではCが合成のままなので、決定6の読み方で読む。Mは露出モードのM（開発用プレビューの同じ窓の設定の表に出る）、作業の大きさの目安「（M）」、段とモジュールの名前（M2・M3）にも使っている（「「M」の今の使われ方」）。試験の11ファイル18行が`CAM-C`を「受け付けないalias」の例に使っているので、4台で`CAM-C`を受け付ける時に替える |
| 3 | `CAM-C`・`CAM-D` | Cのまま。カメラは必ず`CAM-C`と書く | 直す物が無い | 今の文は単独のA・Bでカメラを指すので、「Cの姿勢」「Cの画素」がどちらを指すかが書き手の注意に頼る。ログの行の頭の「C 」とカメラCの欄が並ぶ |
| 4 | 番号（`CAM-1`〜`CAM-4`） | Cのまま | 位置を番号で話す時に数が合う | 今のCAM-A・CAM-Bと同じ本体に2つの名前が付く。番号が位置の番号に見え、カメラを付け替えると番号と位置がずれる |

2. **位置の呼び方**: 位置はカメラの段（上段・下段）とカメラの列（左・右）の組で呼び、4つを「上段・左」「上段・右」「下段・左」「下段・右」とする（短くは左上・右上・左下・右下）。数で書く時は(カメラの段, カメラの列)の組で、上・左から1で数える（左上が(1, 1)）。番号1つで呼ぶ時は左上から1・2、左下から3・4とし、これは表示の呼び名でカメラの名前ではない。上下左右は文書の座標（x右・y下）で、取付の向きを当てた後、つまり合成の画面とJPEGで見た向きとする。部屋で見た向きと、カメラの画像のままの向きでは呼ばない。「段」「列」だけで書かず「カメラの段」「カメラの列」と書く（「段」はADR-0044の段P・段1や推定の段G1〜G4に、「列」は継ぎ目の列（出力の画素の列）に使っている）。
   - 名前と位置の対応はrig profileにだけ書く。照合のファイル（本体とalias）には位置を書かない。画面・ログ・報告の位置の表示はprofileから引く。
   - 記録に書く形（案。profile 3.0.0で決める）: `cameras.<alias>.position`に`{"cameraRow": 1, "cameraColumn": 2}`。`row`・`column`だけの名前は出力の画素の行と列（`seam.column`・`rowsPx`）に、`grid`は層2の格子に使っているので避ける。
   - 下段の取付の向きは未定とする。上段と下段で向きが違えば、リグ全体で1つの`mountOrientation`では書けず、カメラごとの向きが要る。置き場所（profileのカメラごとか、条件か）はprofile 3.0.0で決める。
   - 今の2台は、カメラの段が1つ・列が2つの場合として読む（決定5）。

3. **継ぎ目の呼び方**: 隣り合う2台の間の継ぎ目を、その2台の組で呼ぶ。縦の継ぎ目（上下に走る線で、左右の2台を分ける）は左のカメラ、右のカメラの順に、横の継ぎ目（左右に走る線で、上下の2台を分ける）は上のカメラ、下のカメラの順に書く。文では「縦の継ぎ目CAM-A–CAM-B」「横の継ぎ目CAM-A–CAM-C」（後者は例。どのカメラがどこに入るかは未定）。
   - 記録の欄（案）: `{"direction": "vertical", "cameras": ["CAM-A", "CAM-B"]}`。`direction`は`vertical`か`horizontal`、`cameras`は2つのaliasを上の順で。
   - 2×2では継ぎ目が4区間になる。上段の縦の継ぎ目（左上–右上）、下段の縦の継ぎ目（左下–右下）、左側の横の継ぎ目（左上–左下）、右側の横の継ぎ目（右上–右下）。
   - 4台が集まる所は「継ぎ目の交点」と呼ぶ。欄（案）は`{"cameras": [左上, 右上, 左下, 右下]}`（それぞれalias）。上段と下段の縦の継ぎ目が同じ出力の列に並ぶか（1本の直線か）はADR-0037を4台へ広げる時の決定で、ここでは決めない。並ばない時は交点が1点にならず、横の継ぎ目の上で3台が集まる点が2つできる。
   - 今の2台の`seam.column`は、縦の継ぎ目CAM-A–CAM-Bの列として読む。交点は無い。

4. **基準と対象のカメラの欄**: 2台の関係を表す値（姿勢、位置のずれ、色の倍率、継ぎ目のずれ）には、`referenceCamera`（基準のカメラ。その値を測る時に動かさない側）と`targetCamera`（対象のカメラ。その値で動かす・補正する側）を付け、値はaliasにする。
   - 星形（今）では、どの対も`referenceCamera`が`CAM-A`。輪で閉じる形では、継ぎ目ごとの測定はその継ぎ目の2台を基準と対象にし、輪を閉じた後の各カメラの姿勢は、全体で動かさない1台を`referenceCamera`、そのカメラを`targetCamera`にする。どちらの形でも欄の名前は変わらない。
   - 1台ごとの値を並べる時は、aliasを鍵にしたオブジェクトにする（profile 2.0.0の`calibration.inputSha256`と同じ形。例`{"CAM-A": "<sha256>", "CAM-B": "<sha256>"}`）。対象のカメラの値を1つだけ持つ欄は、名前を役で始める（例`targetResidualPx`）。欄の名前や符号に記号を埋める形（`cameraASha256`、`capture-original-a`）は新しく作らない。
   - ログ（`key=value`の行）は同じ語のsnake_case（`reference_camera=CAM-A target_camera=CAM-B`）、継ぎ目は`seam_direction=vertical seam_cameras=CAM-A,CAM-B`の形にする。
   - 値はaliasだけ。本体の識別子は書かない（今の決まりのまま）。

5. **今の2台の書式との対応**: 今ある書式は（#434の記録3種を除き）変えずに、次のとおり読む。基準・対象・継ぎ目・位置の欄が無い記録は、2台の既定（CAM-Aが基準、CAM-Bが対象、縦の継ぎ目CAM-A–CAM-Bが1本、カメラの段が1つで列が2つ）として読む。4台の記録は版の違う書式になるので、欄の無い記録を4台の記録として読む事は無い。
   - 追記（#463、ADR-0051。2026-12-28に所有者が承認）: 2台のまま左右を入れ替えられるようにした（ADR-0051）。決定4の「星形（今）では、どの対も`referenceCamera`が`CAM-A`」は、「`referenceCamera`は左に置いた本体のalias」と読み替える。今の並び（CAM-Aが左）では`CAM-A`のまま。欄の無い記録を決定5の既定で読む事は変えない。左右を入れ替えた並び・90°回した並びを書くために、条件`a0.fixed-composite-condition.v4`（`referenceCamera`・`targetCamera`・aliasごとの`mountQuarterTurns`）、rig profile 2.1.0（`cameraOrder`の`CAM-B-left-CAM-A-right`）、撮影の報告`a0.uncalibrated-still-review.v14`（`rigLayout`）を使った。下の「待つ物」の「条件v4」は4台の書式を指していたが、v4の名前は2台の並びに使ったので、4台の条件はv4より後の版にする（※案）。カメラごとの値はどの並びでもaliasの下に置き、決定4の「値はalias」は変えない。

| 今の書式と欄 | この案での読み方 |
|---|---|
| profile 2.0.0 `cameraOrder`: `CAM-A-left-CAM-B-right` | カメラの段が1つ・列が2つ。CAM-Aが(1, 1)、CAM-Bが(1, 2) |
| profile 2.0.0 `cameraOrder`: `CAM-A-top-CAM-B-bottom` | カメラの段が2つ・列が1つ。CAM-Aが(1, 1)、CAM-Bが(2, 1)。継ぎ目は横の継ぎ目CAM-A–CAM-B |
| 条件v3 `basePose`、報告v8 `registration`・`geometryLevel.mapping.pose`、ライブのP（`LivePlacementFields`の`tx_mm=`ほか） | 基準CAM-A、対象CAM-B |
| 条件v3・報告v8 `seam.column` | 縦の継ぎ目CAM-A–CAM-Bの出力の列 |
| 条件v3 `mountOrientation` | 全カメラに同じ向き |
| 報告の`inputs[].alias`、`cameraAlias` | そのまま（値がalias） |
| #434の記録3種の`referenceCamera`・`targetCamera`、`originalSha256`・`edgeShare`（aliasが鍵）、`targetResidualPx`（2026-11-19に決定4の形に改めた） | 役の欄のとおり読む。改める前の形（`cameraASha256`・`cameraBSha256`・`cameraBResidualPx`など）の記録は無い前提で、読まない（所有者の決定3による） |
| 色の計画v1 `globalGainBgr`・`knots[].yMm`、`capture-original-a`・`capture-original-b` | 基準CAM-A、対象CAM-B、縦の継ぎ目CAM-A–CAM-Bに沿った位置 |

6. **合成の呼び名の移行（CからMへ）**: 直す作業（「待つ物」の「合成の呼び名をCからMに直す作業」）の前と後で、次のように書き、読む。直す時期は所有者の決定3（4台が確定してから）。
   - 前も後も: 単独の「C」はカメラを指さない。カメラは必ず`CAM-C`（文では「カメラC」）と書く。4台目も`CAM-D`か「カメラD」と書く。
   - 直す作業が済むまで: 単独の「C」は今までどおり合成を指す（画面の題「A/B Live + C（…）」、見出し「C 仮Merge（未校正）」、ログの行の頭の「C 」、文書の「ライブのC」）。新しく書く文書でも、合成を「C」と書いてよい。文では「合成」「ライブの合成」「保存の合成」と言葉で書く方を勧める（直す前にも後にも正しく読め、直す時の行が増えない）。「M」は、本ADRの決定の説明を除き、まだ合成の名前に使わない（同じ物に2つの名前を並べない）。
   - 直した後: 合成は「M」。単独の「C」を合成の意味で新しく書かない（ログの行の頭の印・試験の名前・コードの識別子は未決の6による）。Mにはほかの意味があるので（「「M」の今の使われ方」）、次の書き分けを案とする（※要確認、未決の5）。
     - 文では合成である事が分かる語を前に付ける（「合成M」「ライブのM」「保存のM」）。語の付かない単独の「M」で合成を指さない。
     - 露出モードは「Mモード」か「露出モードM」と書き、文の中の「AがM」の形を新しく書かない。フォーカスは「フォーカスのM」と書く。設定の表の値の「M」は、列の見出し（「露出モード」）が付くのでそのままでよい。
     - 画面の合成の欄の見出しは「M」1字で始めず、「合成M」のように語を付ける（設定の書き込みの表が同じ場所に出るため）。
     - 作業の大きさの目安は「規模M」と書くか、小・中・大で書く。段とモジュールの名前（M2・M3）と指摘の番号（M-1）は数字が付くのでそのまま。
   - 直す前に書かれた文書（過去のADR、日付つきの記録の文書、Issueとcommitの文、直す前に書かれたログ）: 単独の「C」は合成と読む。単独の「C」がカメラを指す事は前も後も無いので、文書がいつ書かれたかを確かめずに読める。直す前の文書の単独の「M」は合成を指さない（露出モード、大きさの目安など）。上の書き分けを採れば、語の付かない単独の「M」は、いつ書かれた文書でも合成を指さない。

### 理由

- 名前に位置を入れると、カメラを付け替えた時や取付の向きを変えた時に、照合のファイル（本体とalias）と過去の記録の名前が合わなくなる。位置をprofileに置けば、付け替えはprofileの改訂で済む。
- 欄の名前に記号を埋める形（`cameraBResidualPx`）は、輪で閉じる形で対象がBでない時に名前と中身が食い違い、4台では台数の分だけ欄が増える。役の欄（`referenceCamera`・`targetCamera`）とaliasを鍵にしたオブジェクトなら、台数と解き方が変わっても欄の名前は変わらない。
- 継ぎ目を2台の組で呼べば、継ぎ目の場所はprofileの位置から決まり、継ぎ目の番号と場所の対応表が要らない。
- 欄の無い記録を2台の既定として読む決まりを先に置けば、今の書式を版上げせずに読み続けられる。
- 呼び方だけなら、4台が来なくても失う物が無い。版上げと作り変えは4台が確定してからにする。
- 移行（決定6）は「単独の「C」はカメラに使わない」の1つを軸にした。こうすれば単独の「C」は、いつ書かれた文書でも合成と読める。Issueとcommitの文と直す前に書かれたログは直せず、過去のADRも書き換えない案（未決の7）なので、読み方を書かれた時期で変えない形にした。直す時期で読み分ける形（ある日より前の文書のCは合成、後はカメラ）は、文書ごとに日付を確かめる手間が残り、日付の無い文やログの断片では決められないので採らない。
- 合成の呼び名を直すのを4台の確定まで待つのは、所有者の決定3による。4台が来なければ`CAM-C`は使われず、合成のCとぶつからないので、待つ間に失う物は無い。

### 守る不変条件

1. 1つの本体には1つのalias。aliasは位置で変えない。
2. 位置の正本はrig profile。画面・ログ・報告は位置をprofileから引き、文字列に直書きしない。
3. 上下左右は文書の座標で、取付の向きを当てた後の向き。
4. 2台の関係を表す値には、基準と対象のカメラを欄で書く。欄の無い今の書式は決定5の既定で読む。
5. ライブのログとJPEGの報告は、同じカメラ・同じ継ぎ目に同じ語と同じaliasを使う。
6. 単独の「C」はカメラを指さない。3台目・4台目は`CAM-C`・`CAM-D`（文では「カメラC」「カメラD」）と書く。単独の「C」は、合成の呼び名を直す前は合成の呼び名で、直した後は新しく書かない（直す前の文書の単独の「C」は合成と読む。ログの行の頭の印・試験の名前・コードの識別子は未決の6による）。合成の呼び名「M」は、本ADRの決定の説明を除き、直す作業が済むまで、画面・ログ・新しい文書の合成の名前に使わない（決定6）。

### 退ける案

| 案 | 退ける理由 |
|---|---|
| 3台目・4台目を`CAM-D`・`CAM-E`にして、合成をCのまま残す（決定1の表の案1。前の版の案で推していた） | 所有者が案2を選んだ（2026-11-18）。推していた理由は、今の画面・ログ・文書のCを直さずに済み、過去の文書を読む時にCがカメラか合成かを迷わない事。案2では、後者を決定6の読み方で補う |
| 合成をCのまま残し、カメラは必ず`CAM-C`と書く（案3）、番号で呼ぶ（案4） | 所有者が案2を選んだ（2026-11-18）。案3は単独の「C」がどちらを指すかが書き手の注意に頼る。案4は同じ本体に名前が2つ付く |
| 移行で、単独の「C」の読み方を直した日の前と後で分ける（前は合成、後はカメラC） | 文書ごとに日付を確かめる手間が残り、日付の無い文やログの断片では決められない。決定6は、単独の「C」をカメラに使わない事で、読み方を1つにした |
| 名前に位置を入れる（`CAM-TL`など） | 付け替えや取付の向きの変更のたびに、照合と記録の名前が変わる |
| 今すぐN台の書式を作る（profile 3.0.0、条件v4、報告はv9の次の版。v9はADR-0046が2台のまま使った） | 4台が来なければ、版と読み手と一致の試験が増えるだけになる |
| 継ぎ目を番号で呼ぶ（継ぎ目1、継ぎ目2） | 番号と場所の対応表が別に要り、配置が変わると番号の意味が変わる |
| 基準と対象を記号の欄で書く（`cameraA*`・`cameraB*`） | 輪で閉じる形では、基準がCAM-Aとは限らない |
| 位置の欄を`row`・`column`にする | 出力の画素の行と列（`seam.column`など）と読み違える |
| 位置を0から数える | 文と画面の呼び名（1から）と記録の数が1つずれる。数え方の変換は書き手と読み手の1か所に置く |

### 2台を決め打ちにしている場所

ee77d69で確かめた（製品の層の`src/m3`の行は2026-11-19に同じ木で確かめた）。直すのは4台が確定した後（下の「待つ物」）。

| 場所 | 2台の決め打ち | 4台で要る物 |
|---|---|---|
| `src/phase0/include/a0/phase0/phase0.hpp` 418〜440、472〜477、502〜503 | `IdentityMap`がaliasごとの欄`cam_a_`・`cam_b_`を持ち、照合と取り込みの数もA・Bごとの欄 | aliasの表で持つ |
| `src/phase0/hardware_camera_agent.cpp` 394〜395、1381〜1399 | 受け付けるaliasは`CAM-A`か`CAM-B`だけ。照合のファイルの鍵はちょうどこの2つ（`RequireExactFields`） | aliasの表、照合のファイルの書式の版 |
| `src/phase0/experimental/wpd_dual_preview_ui.hpp` 2〜10、484、719、820 | カメラ・worker・ID・撮影ボタンが`std::array<…,2>`。aliasを`i==0?"CAM-A":"CAM-B"`で決め、表と窓の見出しに「CAM-A（左）」「CAM-B（右）」を直書き | 台数と位置をprofileから取る |
| `src/phase0/experimental/wpd_dual_preview_main.cpp` 72〜77、115〜132、713〜716 | 照合でCAM-AとCAM-Bの2つを探す。両方の点検の待ち合わせが`ready_count<2`。全カメラのWPDの呼び出しを1つのmutexで順に通す | 待ち合わせの数。4台を同じmutexで回すと1台あたりのフレームの間隔が延びる（※推定） |
| `src/phase0/include/a0/phase0/experimental/still_pair.hpp` 58〜66、82〜83、118、185〜196 | 撮影の1取引がAのシャッター、Bのシャッターの2台で、`shutter_gap_ms`は2台の差 | 4台の順と180秒の配分、シャッターの間隔の記録 |
| `src/phase0/include/a0/phase0/experimental/d810_settings_write.hpp` 38〜39、222 | `enum class D810Camera {A, B}`、Aの露出をBへ写す`copy_a_to_b` | 写す元と先の組、書く順 |
| `src/m2/include/a0/m2/render.hpp` 27〜30 | `StitchLayout`が「A左・B右」と「A上・B下」の2つ | カメラの段と列の並び |
| `src/m2/rig_profile_v2.cpp` 316〜335 | `cameraOrder`の2つの符号と、`cameras`の鍵がちょうど`CAM-A`・`CAM-B` | profile 3.0.0 |
| `docs/schemas/rig-profile.v2.schema.json` 64〜65、79〜86、108〜126 | 同上（schemaの`enum`と`required`）。`calibration.inputSha256`・`fitResidualPixels`の必須の鍵も`CAM-A`・`CAM-B` | profile 3.0.0 |
| `src/m2/include/a0/m2/experimental/seam_blend.hpp` 44〜56、215〜218 | 合成の入力が`camera_a`（左）と`camera_b`（右）。色はAを基準にBへ掛け、右の端へ向けて薄める | 横の継ぎ目と交点の混ぜ方、色の基準 |
| `src/m2/content_registration.cpp` 1783〜1796、2216〜2217 | 推定はA左・B右だけを受け付け、Bの姿勢だけを動かす（星形）。残差は縦の継ぎ目の列（`seam_column`）の近くで見る | 継ぎ目ごとの推定と、輪で閉じる解き方 |
| `src/m2/include/a0/m2/seam_gate.hpp` 72〜74 | ゲートは出力の行ごとに継ぎ目の列（`seam_x`）を測る。縦の継ぎ目だけ | 横の継ぎ目のゲート |
| `src/phase0/include/a0/phase0/experimental/live_placement.hpp` 18〜26、101〜114 | ライブのCの位置PはカメラB 1台の位置。ログの欄はどのカメラの値かを書かない | 対象のカメラごとのP、ログの基準と対象の欄 |
| `src/m2/fixed_composite_recalibration.cpp` 420〜432、507〜524 | 取り直すのはCAM-Bの写像だけ。記録の欄が`cameraASha256`・`cameraBSha256`・`cameraBResidualPx` | 決定4の形（記録の欄は2026-11-19に決定4の形に改めた） |
| `src/phase0/include/a0/phase0/experimental/recalibration_job.hpp` 389 | 校正の報告の`originals`が`cameraASha256`・`cameraBSha256` | 決定4の形（2026-11-19に改めた） |
| `src/m2/still_review_report_impl.hpp` 533〜535、680 | 報告の`inputs`がちょうど2つで、順にCAM-A・CAM-B | 報告のv9の次の版でN個（v9はADR-0046が2台のまま使った） |
| `python/a0seam/record.py` 35 | 色の計画v1の`bindings`の符号がA・Bの原画像（`capture-original-a`・`capture-original-b`）。結び目は縦の継ぎ目に沿った`yMm` | 継ぎ目と基準・対象の欄 |
| `src/m3/Foundation/DualCamera/DualCameraProductModel.cs` 92、98、132〜134 | 製品のrig profile（`DualCameraRigProfile`、`SchemaVersion` 1.1.0）の`CameraAliases`の既定が`CAM-A`・`CAM-B`で、`Validate`が数2とこの並びちょうどを求める。`Layout`は「A左・B右」と「A上・B下」の2つ、姿勢は`CameraBToCameraA`の1つ | aliasの表、カメラの段と列の並び、対ごとの姿勢 |
| `src/m3/Foundation/DualCamera/RigProfileV2.cs` 10〜15、150、152〜153、277、385〜387 | rig profile 2.0.0の.NETの読み手。`cameraOrder`の2つの符号と、`cameras`と対の欄（`Pair`）の鍵がちょうど`CAM-A`・`CAM-B`で、値は`RigPairV2<T>`の`CameraA`・`CameraB`に入る。指紋の正規形（`Canonical`）の鍵の順も`CAM-A`・`CAM-B` | profile 3.0.0。C++の読み手（`src/m2/rig_profile_v2.cpp`）と同じ版で直す |
| `src/m3/Foundation/Hardware/HardwareCameraAgentProtocol.cs` 1255、1640〜1642 | 撮影のprofileのaliasも、カメラのaliasも、受け付けるのは`CAM-A`か`CAM-B`だけ | aliasの表 |
| 製品のmode`DualCamera`（`src/m3/Foundation/Transactions/SimulatedTransactionModel.cs` 12〜16の`CameraOperatingMode`）と名前空間`A0CameraStitcher.M3.Foundation.DualCamera`（`src/m3`の9ファイルが宣言） | modeと名前空間の名前が2台を指す。mode`DualCamera`はCAM-A → CAM-Bの順に2台で撮って合成する（ADR-0023） | 4台をどのmodeで撮るか（ADR-0023の改訂）。名前を変えるかはその時に決める |
| `?"CAM-A…":"CAM-B…"`の形の直書き全体 | srcの16ファイル33行、testsの8ファイル19行（grepで数えた） | aliasの表を引く1か所 |
| `src/m3`の`"CAM-A"`・`"CAM-B"`の直書き全体 | 31ファイル117行（`git grep -l -E '"CAM-[AB]"' -- src/m3`と`git grep -c`で数えた。XAMLの画面の文字を含む） | aliasの表を引く1か所 |
| `AGENTS.md` 6・34・42行 | 範囲が「Nikon D810 x2」。登録したA/Bの照合。撮影の1取引がA、Bの2台で、WPDのsessionが2つ | 所有者の決定で範囲を改める |
| ADR-0023（製品のmode`DualCamera`はCAM-A → CAM-Bの順の2台）、ADR-0030（不変条件のCAM-A→CAM-B）、ADR-0031（左右二画面）、ADR-0037（縦一直線の継ぎ目）、ADR-0038（AからBへ写す）、ADR-0041（Bを先に、Aを最後に書く）、ADR-0043（Aを基準にBの色を合わせる）、ADR-0044 不変条件6（WPDのsessionは2つまで） | 2台を前提にした決定 | 4台が確定した時に改訂する |

### 今やる物と待つ物

今やる物（4台が来なくても損が出ない物。どれも本ADRが採用された後に、それぞれのIssueで行う。2だけは2026-11-19の所有者の決定により、採用の前に#434で先に行った）:

1. 新しいコードと書式に、`i==0?"CAM-A":"CAM-B"`の形、欄の名前や符号に記号を埋める形、名前に位置を添えた直書きの文字列を増やさない。今ある物は直さない。
2. #434の記録3種（推定の記録`a0.pair-recalibration-estimate.v1`、校正の報告`a0.pair-recalibration-report.v1`、確定の記録`a0.pair-recalibration-confirmation.v1`。2026-11-18の時点で公開のmainには無く、本ADRと同じpushで公開される）に`referenceCamera`・`targetCamera`を足す。`inputs`・`originals`を`originalSha256`（aliasを鍵にしたオブジェクト）に、`cameraBResidualPx`を`targetResidualPx`に、校正の報告の`edgeShareA`・`edgeShareB`を`edgeShare`（aliasを鍵にしたオブジェクト）に改める。2026-11-19の所有者の決定1〜3により、この3種の分だけ先に行い、版はv1のままにした（未決の1）。
3. #429の色の計画（`a0.seam-color-plan.v1`）に、継ぎ目（`direction`と2台のalias）と`referenceCamera`・`targetCamera`を入れる。v1は公開のmainにある（`python/a0seam`）。計画を読むC++の読み手と書式の文書はまだ無い（ADR-0043の未決）ので、読み手を作る前に足すのが一番安い。`bindings`の`capture-original-a`・`capture-original-b`は今の意味のまま残す。v1に足すかv2にするかは未決の2。
4. 新しく書く文書では、3台目・4台目のカメラを単独の記号で書かず、`CAM-C`・`CAM-D`か「カメラC」「カメラD」と書く。合成は、直す作業が済むまで今の「C」のままで、文では「合成」「ライブの合成」「保存の合成」と言葉で書く方を勧める（画面やログの文字を引く時は「C」）。「M」は、直す作業が済むまで合成の名前に使わない（決定6）。カメラの位置は決定2の向きで書く。

待つ物（4台が確定してから、別のIssueで）:

- rig profile 3.0.0（N台の`cameras`、`position`、カメラごとの取付の向き、`cameraOrder`の置き換え）。profileの読み手はC++（`src/m2/rig_profile_v2.cpp`）と.NET（`src/m3/Foundation/DualCamera/RigProfileV2.cs`）の2つあるので、3.0.0でも2つが食い違わない事を試験で固定する（2.0.0では両方の試験が`tests/fixtures/rig-profile-v2`の同じ正規形とSHA-256を読む）。
- 条件v4と、報告のv9の次の版（継ぎ目ごとの位置、基準と対象の欄、交点）。報告v9は、ADR-0046が2台の確定した位置の欄（`confirmedPosition`、基準と対象のカメラは`CAM-A`・`CAM-B`）のために先に使った。
- 推定器の輪で閉じる解き方。今はCAM-Aを中心にCAM-Bだけを動かす星形で、2×2では対角の2台が交点の近くでしか重ならない（※推定）ので、星形のままでは対角のカメラを測りにくい。
- 継ぎ目のゲートと合成の、横の継ぎ目と交点（ADR-0037の縦一直線を4台へ）。
- ライブのCの位置PのN台化と、色合わせを4台で閉じる形（ADR-0043の基準はA）。
- 撮影の順と180秒の配分、WPDのsessionの数（ADR-0044の不変条件6）、ADR-0030の不変条件のCAM-A→CAM-B。
- 照合のファイルの4台化。受け付けるaliasに`CAM-C`・`CAM-D`を足す時、試験の11ファイル18行が「受け付けないalias」の例に使っている`CAM-C`を、範囲の外の名前（例`CAM-Z`。※案）に替える。
- 画面の2×2化（ADR-0031の左右二画面）。
- 設定の書き込みの4台化（ADR-0038の写す元と先、ADR-0041の書く順）。
- ログに`reference_camera`・`target_camera`を足す事。足す時は、ライブとJPEGの両方の行を書く1つの関数（`LivePlacementFields`）に足す。
- 合成の呼び名をCからMに直す作業（所有者の決定3。4台が確定してから）。直す範囲は下の表。書き方と読み方は決定6。

#### 合成の呼び名をCからMに直す範囲

2026-11-18に2f93cccの木をgrepで数えた。コードは文字列の中の単独の「C」（`C:\`、`C++`、`C#`、`CAM-C`を除く）を、日本語を含む文字列、ログの行の頭の「C 」、そのほかに分け、別の意味の行（`content_registration_tests.cpp`の「C below the minimum」の変数C、`render_tests.cpp`の「C runtime」、`calibration_observation_session_tests.cpp`のチャートの点の名前など）を除いた。文書は`` ` ``の外の単独の「C」の行を数え、ファイルごとに中を見て合成の意味があるかを分けた。数は直す時に数え直す。

| 種類 | 場所と件数 | 決まり（版上げ）との関係 |
|---|---|---|
| 画面の文字 | srcの7ファイル49行。`live_registration_display.hpp` 19行（「Cは条件の位置で描いています」など）、`fixed_composite_preview.hpp` 16行（「C 固定の合成条件 v3（…）」など）、`wpd_dual_preview_ui.hpp` 8行（「ライブCに戻す」など。うち2行はsmokeの確認）、`wpd_recalibration_ui.hpp` 2行、`fixed_composite_tool_v3.hpp` 2行、`preview_merge.hpp` 1行（見出し「C 仮Merge（未校正）」）、`preview_window_title.hpp` 1行（題「A/B Live + C（…）」） | 所有者の決定3の範囲。書式ではない |
| その文字を見る試験 | testsの6ファイル27行（`live_registration_display_tests.cpp` 14、`live_registration_runtime_tests.cpp` 7、`fixed_composite_preview_tests.cpp` 2、`fixed_composite_tool_v3_tests.cpp` 2、`fixed_composite_preview_v2_tests.cpp` 1、`preview_merge_tests.cpp` 1）と、上のsmokeの2行。窓の題のsmoke（`wpd_dual_preview_ui.hpp` 2338・2356）は`PreviewTitleFrame`を通して比べるので、題の文字は1か所で変わる | 所有者の決定3の範囲 |
| docs | `docs/`の24ファイル: `DECISIONS.md`、`WPD_PREVIEW_MERGE.md`、`WPD_STILL_REVIEW.md`、`WPD_DUAL_PREVIEW.md`、`WPD_PREVIEW_FOCUS.md`、`WPD_LIVE_VIEW_CODEC.md`、`WPD_LIVE_VIEW_TRANSFER.md`、`M2_AUTO_OVERLAP.md`、`M2_SEAM_QUALITY_GATE.md`、`M2_EVALUATION_RENDER_CONDITIONS.md`、`M2_DRAFT_STITCH_EVAL.md`、`M2_REVIEW_EVAL_INTEGRATION.md`、`M2_SAVED_EVALUATION_CONDITIONS.md`、`PRODUCT_REQUIREMENTS.md`、`OPERATOR_UI_SPEC.md`、`CALIBRATION_CAPTURE_PROCEDURE.md`、`CURRENT_STATUS.md`、`DEVELOPMENT_STATUS_20261015.md`、`DUAL_LIVE_LICENSE_REVIEW_20261016.md`、`design/fixed-composite.md`、`design/fixed-composite-lens.md`、`design/fixed-composite-registration.md`、`design/fixed-composite-registration-formats.md`、`design/recalibration-from-pair.md`。ほかに`AGENTS.md`の6行（29・37・40・41・50・55。英文の「live C」「A/B/C」）。候補の行は24ファイルで約490行（本ADRの行を含む）で、段C・確認点C・案C・式の中のCなど別の意味の行を含むので、直す時に1行ずつ見る。合成でないCだけのファイル: `design/dual-preview-topology-diag.md`・`DUAL_LIVE_WORKER_POC.md`・`MACHINE_OPERATION.md`（回復コマンドC）、`M2_CALIBRATION_LENS.md`（費用C）、`D810_PC_CONTROL_CAPABILITIES.md`（段C）、`TEST_READINESS_2026-08-26.md`（区分C） | 所有者の決定3の範囲。ADRの本文と日付つきの記録の文書を書き換えるかは未決の7。`AGENTS.md`は、2台の範囲（6・34・42行）を改める時に合わせて直す |
| ログの行の頭の「C 」 | 書く所: srcの2ファイル22行（`wpd_dual_preview_ui.hpp` 17、`live_registration_runtime.hpp` 5。`C live_placement`、`C composite mode=`、`C auto_overlap_v2`など）。読む試験: testsの2ファイル11行（`live_registration_runtime_tests.cpp` 10、`live_registration_estimator_tests.cpp` 1）とsmokeの1行（`wpd_dual_preview_ui.hpp` 2686）。文書の引用: `WPD_PREVIEW_MERGE.md` 3行、`WPD_DUAL_PREVIEW.md` 2行。ログの鍵（`live_placement`など）にはCが無い | このログには版の決まりが無い（`docs/design/fixed-composite-registration-formats.md`の1節の決まり8が名指すのは条件v3と報告v8）。ライブとJPEGを突き合わせる欄（`LivePlacementFields`が書く部分）に印は入らず、JPEGの側の行`pair_review_placement`には印が無いので、印を変えても突き合わせる欄は変わらない（印を含めて比べる試験の行は直す）。変えるか据え置くかは未決の6 |
| 試験の名前、smokeの鍵、起動の引数 | ctestの名前`preview_fixed_c_ui_contracts`・`preview_live_c_ui_contracts`（`CMakeLists.txt` 1557〜1562の4行）、起動の引数`--fixed-c-ui-smoke`・`--live-c-ui-smoke`（`wpd_dual_preview_main.cpp` 1019・1020）、smokeの出力の鍵`fixed_c_ui_synthetic`・`fixed_c_ui_failed_check`・`fixed_c_ui_checks`と`live_c_ui_*`の同じ3つ（`wpd_dual_preview_ui.hpp`）。文書の引用は`WPD_DUAL_PREVIEW.md` 58・317、`WPD_PREVIEW_MERGE.md` 94 | 書式ではない。CIの`ctest -R`の絞り込み（`.github/workflows/software-ci.yml`）にこの名前は無い。変えるかは未決の6 |
| コードの識別子と注 | `PreviewCMode`（srcの3ファイル33行、testsの3ファイル27行）、`RunFixedCUiSmoke`・`RunLiveCUiSmoke`（`wpd_dual_preview_ui.hpp` 2143・2383）、`in_place_of_c`（`wpd_dual_preview_ui.hpp` 3行）、smokeの中の変数`in_c`・`c_has`。注（`//`の行）では、src・testsの37ファイル約300行に単独の「C」がある（別の意味を含む） | 書式ではない。変えるかは未決の6 |
| 書式（schema）と記録の欄 | `docs/schemas`の25ファイルと、記録を書くコードのJSONの欄の名前に、合成の意味のCは無い（0件）。書式の文書`docs/design/fixed-composite-registration-formats.md`の説明の語（「LC＝ライブの C の担当」の札3か所、`registration.live.limits`の単位「C の px」）だけがある。製品の画面（`src/m3`）とpythonの文字列にも合成のCは無い | 欄の名前を変えないので、直す作業で書式の版は上がらない。説明の語を直すのは文書の直し。欄の名前を変える事になった時は、条件v3・報告v8は同じ文書の1節の決まり8（mainに入った後の変更は新しい版）、rig profileは版（ADR-0034の2.0.0の次）、#434の記録3種は未決の1による |

### 製品の条件との関係

所有者の製品の条件は、ライブのCと書き出すJPEGのCの位置合わせが食い違わない事（映像の側でずらした量が、JPEGに同じだけ効く事）。今はライブの位置Pと撮影の記録の位置を同じ関数（`live_placement.hpp`の`LivePlacementFields`、101〜114行）が書き、2つのログの行を文字列で比べられる。4台でもこれを保つため、呼び方と欄の名前はライブのログとJPEGの報告で同じ物を使う。カメラはalias、役は`referenceCamera`・`targetCamera`（ログでは`reference_camera`・`target_camera`）、継ぎ目は向きと2台の組。片方だけが別の名前を使うと、同じカメラ・同じ継ぎ目の値をライブとJPEGで突き合わせられなくなる。本ADRは文書だけで、ライブのCにもJPEGのCにも、位置合わせの結果にも触れない。

### 所有者に確かめる事

| 確かめる事 | 答えで変わる所 |
|---|---|
| 3台目・4台目の名前（決定1の案1〜4） | 決定済み（2026-11-18、案2）。`CAM-C`・`CAM-D`、合成の呼び名はM、直すのは4台が確定してから。決定1・決定6、不変条件6、今やる物の4、待つ物に入れた |
| 合成のMと露出モードのMなどの書き分け（決定6の案。文の「合成M」「Mモード」、画面の見出しの「合成M」） | 直す作業の画面の見出しと、文書の書き方（未決の5） |
| #434の記録に基準・対象のカメラの欄を足すのを、手元のmainを公開する前にするか | 決定済み（2026-11-19）。公開する前に、3種の分だけ先に決めて、欄を足し、名前をaliasで引く形に揃える。版はv1のままで、公開した後に形を変える時はv2。実機に古い形の記録は無い前提。今やる物の2・未決の1に入れた |
| 位置を番号1つで呼ぶ時の並び（左上から1・2、左下から3・4でよいか）と、それが合成の画面で見た並びか、部屋で見た並びか | 決定2の番号の対応 |
| 今の2台（CAM-A・CAM-B）が上段・下段のどちらに入るか | profileでの2台の位置（名前は変わらない） |
| 下段の取付の向き（上段と同じく吊り下げで180°回すか、別の向きか） | カメラごとの向きの欄が要るか（profile 3.0.0） |
| 紙の大きさと向き（A0横のままか、より大きい紙か） | profileの`documentPlane.paper`（今は`ISO-216-A0`だけ）、出力のラスタ |
| 要る細かさ（DPI。今の候補は180 DPI） | 1台が写す範囲と重なりの幅。4台にする目的が広さか細かさか |
| 撮影にかけられる時間（今は2台で1つの180秒） | 撮影の順と時間の配分 |
| 4台の重なりの幅（縦の継ぎ目と横の継ぎ目のそれぞれ） | 推定器の帯の幅、交点の扱い、作る時の検査 |
| ライブのCも4台で見るか、撮影の合成だけを4台にするか | 待つ物の順番（ライブのPのN台化を先にするか） |

### 影響と改定の対象

| 対象 | 扱い |
|---|---|
| `docs/DECISIONS.md` | 本ADRを足す（Proposed）。2026-11-18の所有者の決定と、2026-11-19の所有者の決定（とそれに合わせて決めた事）を入れた。ほかのADRの本文は変えない |
| コード・試験・書式・`AGENTS.md` | 変えない（#434の記録3種を書くコードとその試験、記録を説明する文書を除く。次の行） |
| #434の記録3種 | 2026-11-19の所有者の決定により、本ADRの採用を待たずに、今やる物の2として#434のcommitで変えた。版はv1のまま |
| 色の計画 | 採用された後に、今やる物の3として別のcommitで変える |
| ADR-0023・0030・0031・0037・0038・0041・0043・0044、`AGENTS.md`の6・34・43行（上の「2台を決め打ちにしている場所」の表はee77d69の行番号で、同じ項を42行と書く） | 4台が確定した時に改訂の対象になる。今は変えない |
| 合成のC（画面の文字、その文字を見る試験、docs、ログの行の頭の「C 」、試験の名前、コードの識別子） | 4台が確定した後、待つ物の「合成の呼び名をCからMに直す作業」で変える。今は変えない。範囲は待つ物の表 |
| ADR-0036の題（表示専用の合成C）など、Cを合成の意味で使うADRの本文 | 変えず、決定6の読み方で読む（※要確認。未決の7） |
| 試験の`CAM-C`（受け付けないaliasの例。11ファイル18行） | 4台で`CAM-C`を受け付ける時に、範囲の外の名前に替える |

### 未決（※要確認）

1. **書式の決まりの「main」**: `docs/design/fixed-composite-registration-formats.md`の1節の決まり8は「main に入った後の変更は新しい版（v4・v9）にし、古い読み手を残す」、同じ文書の状態の節は「v3 と v8 は main に入るまで凍結しない」と書く。
   - 読める事: 決まりが名指すのは条件v3と報告v8。#434の記録3種はこの文書の表に無く、記録を説明する`docs/design/recalibration-from-pair.md`の6節と`docs/WPD_STILL_REVIEW.md`にも版の決まりは無い。条件v3と報告v8は公開のmainにもあるので、mainをどちらに読んでも凍結済み。3種のうち推定の記録と校正の報告には製品の読み手が無く（試験だけが読む）、確定の記録は`wpd_recalibration_ui.hpp`の`RecalibrationRecordedAsUnchecked`が`schema`・`revisionSha256`・`unverified`の3つだけを読むので、欄を足しても今の読み手は読める。推定の記録のSHA-256は条件v3の`reportSha256`とprofileの`provenanceId`に入るので、欄を足すと、これから作る記録のSHA-256の値が変わる（既にある記録は変わらない）。
   - 読めない事: 決まり8の「main」は、手元のmainに統合した時点を指すか、公開した時点を指すか。決まり8が条件v3・報告v8以外の記録にも及ぶか。pushの後は、記録3種がどちらの読み方でもmainに入っているので、残る問いは「決まり8が条件v3・報告v8以外の記録に及ぶか」の1つになる。
   - 所有者の決定（2026-11-19）: 版はv1のまま。公開した後に形を変える時はv2にする。
   - これに合わせて決めた事（設計とレビュー）: 公開のmainに入った後に、欄を足す・除く、欄の名前・型・意味を変える時は新しい版（v2）にする。この決まりは`docs/design/recalibration-from-pair.md`の6節に書いた。決まり8は条件v3・報告v8の決まりのままで、記録3種には及ぼさない。校正をONにしたビルドを実機で動かした事は無い（所有者の決定3）ので、実機に改める前の形の記録は無い前提とし、改める前の形を読む仕組みは作らない。
2. 色の計画v1に欄を足す時の扱い。v1は公開のmainにあり、書式の文書と読み手がまだ無い。v1のまま足すかv2にするかは、計画の書式の文書を書く時に決める。
3. 2×2の対角の2台がどれだけ重なるか（交点の近くだけか）と、星形のまま測れる範囲（※推定。配置と重なりの幅が決まってから確かめる）。
4. 位置の欄の名前（`cameraRow`・`cameraColumn`）と、カメラごとの取付の向きの置き場所は、profile 3.0.0で決める。
5. **「M」の書き分け**: 決定6の案（文では「合成M」「ライブのM」「保存のM」、露出モードは「Mモード」「露出モードM」、画面の合成の欄の見出しは「合成M」、作業の大きさは「規模M」）でよいか。合成をMと呼ぶ所有者の決定は変えず、書き方だけを決める。
   - 読める事: 露出モードのMは、開発用プレビューの同じ窓の設定の表に出て、その表は合成の欄の場所を使う（「「M」の今の使われ方」）。直した後に見出しを「M」1字にすると、同じ場所に意味の違う「M」が入れ替わりで出る。
   - 答えで変わる所: 直す作業の画面の見出しと文書の書き方、決定6の書き分け。
6. **ログの行の頭の「C 」、試験の名前、コードの識別子**: 直す作業で「M」に変えるか、据え置くか。
   - 読める事: 開発用プレビューのログには版の決まりが無く、書式（schema）と記録の欄の名前には合成のCが無い（待つ物の表）。ライブとJPEGを突き合わせる欄には印が入らない。
   - 据え置く時は、ログの「C 」を合成の印として決定6の読み方で読み、画面と文書だけがMになる。変える時は、ログを読む試験と、ログの行を引く文書（`WPD_PREVIEW_MERGE.md`・`WPD_DUAL_PREVIEW.md`）を同じcommitで直し、古いログの「C 」は合成と読む。
   - 答えで変わる所: 直す作業の範囲（待つ物の表の「ログの行の頭」「試験の名前」「コードの識別子」の行）。
7. **直さない文書の範囲**: ADRの本文（ADR-0036の題を含む）と、ファイル名に日付がある記録の文書（`DEVELOPMENT_STATUS_20261015.md`、`DUAL_LIVE_LICENSE_REVIEW_20261016.md`など）を、直す作業で書き換えずに残すか。案は、残して決定6の読み方で読む事（ADRとその時点の記録は、書いた時の言葉のまま残す方が、後から経緯を追える）。
   - 答えで変わる所: 待つ物の表の「docs」の行の範囲と件数。

## ADR-0046: 開発用プレビューのライブの合成とJPEGの合成が、1つの確定した位置を共有する（#437 段2）

- 状態: Accepted（2026-11-19、#437 段2）。所有者が本ADRの決まりの変更と、下の「AGENTS.mdに入れた文」を承認し、ボタンの名前、推定の途中でライブを止めた時の扱い、手の刻みを決めた（下の「ADR-0046の所有者の要件と決定」の5）。段1の前に所有者が決めた3点（Issueのコメント「設計の要点と、所有者の決定」）と、2026-11-19の所有者の指示も、同じ節に書いた。本ADRの変更は文書だけで、コード・試験・書式は変えない。`AGENTS.md`には、承認された文を別のcommitで入れた。段2の実装は、「段の切り分け」の順で行う。同じ日に、承認された文と本ADRの決定が1つの答えになるように、技術の側で決めた事を足し（「技術の側で決めた事」）、決定3〜5・7を直して決定9・10を足し、試験の計画と不変条件を直した。所有者の決定は変えていない。所有者に聞いていない事と、残った技術の側の問いは、※案・※要確認のまま残した（「所有者に確かめる事」）。同じ日の再レビューの後に、所有者が3つを決めた（「ADR-0046の所有者の要件と決定」の6）。これに合わせて決定2〜7・9・10を直して決定11を足し、技術の側で決めた事・保証・試験の計画・不変条件を直し、ADR-0035・0036・0037に改定の追記を置いた（「影響と改定の対象」）。
- 状態の追記: その後、所有者が撮影の時の扱いを改めた（「ADR-0046の所有者の要件と決定」の8、#351）。これに合わせた改定を「ADR-0046の改定案: 撮影の時は合成を動かさない」の節にProposedとして書き、本文の当たる所に「改定案」の印を付けた。改定案は、`AGENTS.md`の文の案を所有者が承認した後にAcceptedにする。その後、所有者の回答（#351。その節の状態の行）で改定案はAcceptedになった。本文の「改定案」の印の所は、改定案の文が優先する。
- 状態の追記2: その後、所有者が、撮った写真でずれを見つけた時に位置を直す事と、撮影ボタンを押した時の流れを求め、決まりの文の改定を承認した（「ADR-0046の所有者の要件と決定」の9、#437）。改定は「ADR-0046の改定案2」の節に書いた（Accepted）。本文と改定案の節の当たる所は、改定案2の文が優先する。本文の書き換えは後の変更で行う。
- 状態の追記3: その後、所有者が、写真からの直しの判定と警告で、継ぎ目のゲートが見つけた図面の配置の食い違いを読む事を承認した（「ADR-0046の所有者の要件と決定」の10、#437）。改めは「ADR-0046の改定案2」の節の「配置の食い違いの改め」に書いた。改めが効くのは、その4に書いた時からで、それまでは改定案2の今の文のまま。
- 決定日: 2026-11-19（所有者の承認。段1の前の3点は、Issueのそのコメントの日）
- 関連: #437、#417（撮影ごとの位置合わせ、報告v8）、#418（撮影の後の確認画面、手直し）、#434（撮影の1組からの校正の取り直し）、#438（ADR-0045）、#396、#403、#309（ライブの枠と撮影画像の対応S）、#304（後回しにした指摘）、ADR-0021、ADR-0035（不変条件6）、ADR-0036（決定1の5・10、確認点C1、不変条件4）、ADR-0037（決定1・2、不変条件1〜4・7）、ADR-0043、ADR-0045、`docs/design/fixed-composite-registration.md`（11.9・11.19・11.21・11.28）、`docs/design/fixed-composite-registration-formats.md`、`docs/WPD_DUAL_PREVIEW.md`（#437の節）
- 背景: 条件v3（`registration.live`がある時）の開発用プレビューでは、段1（手元のmain）で、ライブの合成がCAM-Bの位置を1つだけ持ち、推定は窓で最初にライブを始めた時と「自動位置合わせ」ボタンを押した時だけ走るようになった。撮影の後は、ライブの合成をJPEGの合成が当てた写像で描く。一方でJPEGの合成は今も、撮影ごとに条件の基準の姿勢p_bから原寸で推定し、ライブの位置を受け取らない（設計11.21の決定「Cの推定はJPEGに渡さない」）。原寸の推定が決まらない撮影（繰り返し模様、模様が足りない）では、JPEGは粗の段の目安（G3）か条件の位置（G4）で作られ、ライブで確定していた位置とは別になる。この画面から手で位置を直す道も無い（条件v3の間、重なり・上下のボタンは`ui_position_request_ignored`で断る）。所有者は、手で直した分もJPEGに同じだけ効く事を求めた。ライブの映像から求めた位置や手で決めた位置をJPEGの位置に使うのは、今の決まり（下の「変わる決まり」）の変更になる。

### ADR-0046の所有者の要件と決定（#437）

1. 要件（Issueの本文）: 「自動マージについては頭の１回＋手動の”自動調整ボタンを押下”した時のみにしたいな。（シャッター後は自動調整が１回入る）」「勿論その映像は出力されたjpgと同じでないといけない（手動調整した分はjpg側でも同じ表示されていないといけない）」
2. 受入の条件（Issueのコメント、所有者の指示）: ライブの合成と書き出すJPEGの合成が食い違わない事（継ぎ目の場所、手順、位置、色の補正。手で直した分はJPEGにも同じく反映する）を、設計と試験で保証する。解像度の違いで保証できない物は、大きさを数字で示す。位置や補正の値とその出どころは、ライブのログとJPEGの報告に同じ書き方で残す。一致の試験が無い変更はmainに入れない（レビューでHIGHとして扱う）。
3. 段1の前の決定（Issueのコメント「設計の要点と、所有者の決定」）:
   1. 手で直した後に撮った時、シャッターの後の自動は手の位置を変えない。手の位置でJPEGを作り、自動で測った位置との差を画面に出す。
   2. 撮影の後の自動で位置が決まらない時は、ライブで確定していた位置をJPEGに使う。今の決まりの変更なので、ADRとAGENTS.mdの文の承認を実装の前に別に取る（本ADR）。
   3. 手で直した位置は、アプリを閉じるまで覚える。次回も使う時は、保存の操作で残す（保存は段3）。
4. 2026-11-19の指示: 手で直した位置がJPEGに同じく反映されなければ調整する意味が無いので、段2を実装する。
5. 2026-11-19の決定（本ADRへの回答）:
   1. 決まりの変更（本ADR）を承認する。`AGENTS.md`に足す文（新しい項1つと、2つの行の末尾への追記。下の「AGENTS.mdに入れた文」）も承認する。
   2. ボタンの名前: 固定の合成条件v3がある時は「自動調整」にする。条件が無い時の未校正の合成のボタンは「自動位置合わせ」のまま（「所有者に確かめる事」の1の(b)）。
   3. 推定の途中でライブを止めた時: 頼みを残し、再開の時にその1回だけ続きを行う（同2の(a)。段1の今の作りのまま）。
   4. 手の刻み: 左右・上下は12 pxと4 px、回りは0.2°と0.05°（同5の(a)）。1 pxは、原寸の継ぎ目の確認画面（#418）ができてから足す。追記（#471、2026-12-28、所有者の依頼）: 1 pxの刻みを#418を待たずに足した。左右・上下は12 px・4 px・1 px、回りは0.2°・0.05°・0.05°（ADR-0052）。
6. 2026-11-19の決定（本ADRの再レビューの後の問いへの回答）:
   1. 手で位置を直した後に合成の条件が替わった時は、手で直した位置を捨てる（新しい条件の位置に戻し、自動を1回走らせ、画面でそう言う）。「アプリを閉じるまで覚える」の例外。
   2. 手で動かして入れた量の合計がちょうど0に戻った時は、「手で直していない」に戻す（手の印を消し、手で直す前の状態に戻す。出どころも手で直す前に戻す。撮影の後は今までどおり自動が位置を決める。画面でそう言う）。手で直す前の出どころによらず同じ扱いに揃える。
   3. ライブの画面が確定した位置でまだ描けていない間（描き直しの途中、描き直しに失敗した時）は、両台撮影を受け付けない。描き直しが失敗したままの時は、「自動調整」を押すかライブを止めて再開するよう画面で案内する。
7. 段2の実装の途中の決定（実装の途中の問いへの回答）:
   1. 手で動かして入れた量の合計がちょうど0に戻った時は、手で直す前の位置が範囲の外の自動の位置でも、止めずに「手で直していない」に戻す（問い「合計 0 に戻ったら」への選択「『手で直していない』に戻す」と、その後の「範囲の外の自動の位置にも戻す」の了承。6の2と同じ扱い）。
   2. 撮影した原画像から測ったCAM-Bの位置が範囲の外なのに、ライブで決めていた位置でJPEGを作った撮影は、判定の見出しを「基準内」ではなく「確かめが要る」（判定しない）にする。JPEGは今までどおりライブで決めていた位置で作る（実装のレビューの後の問いへの選択「はい、『確かめが要る』にする」）。
8. 段2の後の所有者の言葉と決定（#351）:
   1. 言葉: 「この間も言ったかもしれないけど、ワンボタン調整→（ここではもう自動で調整されない）→撮影準備　のフローだからね。　映像や画像が常に動いちゃったら意味がないから、ある程度決まった場所で調整が入らないとだめだと思う。」
   2. 問い「撮影した時は、写真の合成を動かさず、ボタンで決めた位置（映像で見ていた位置）のまま作る形に変えてよいですか。」への答え: 「はい」。
9. 撮った写真で直す事と、撮影ボタンを押した時の流れについての所有者の言葉と決定（#437）:
   1. 言葉: 「校正を決めた って言うけど、それはお前がきめたやつだろ？ アプリリリースのときは非エンジニアが使う前提なんだから、自動で調整されないと意味なくないかい？」
   2. 言葉: 「と、いうのも、サイズが大きい図面を複数枚取るので、撮影毎になんならワンボタン校正ボタンを押下するわけもあるわけです。 なので、はじめの1回（マット＋図面の画像から校正する）と、図面を入れ替えたときに、映像（もしくはjpgに）ズレが生じた場合に検知、自動的に調整が必要になるわけです（手動ボタンで調整したら、以降は動かないように等の配慮は必要）」
   3. 問い「図面を入れ替えた後の撮影で、アプリが写真からずれを見つけて位置を自動で直した時、その撮影の合成も直した位置で作り直して保存してよいですか」と、問い「手で直した後は、図面を入れ替えても自動では直さず、「自動に戻す」かワンボタン校正を押した時にだけ自動に戻す形でよいですか」への答え: 「おすすめでok」（どちらも「はい」）。
   4. 直す下限（条件ファイルに持つ値。値はこの文書に書かない）と、自動調整のリリースの条件を「ずれを写真で見つけ、自動で小さくする」までにし、「1 px の内に入れる」は別の仕事で後に進める事への答え: 「おすすめで。」
   5. 言葉: 「ただ、下限がそれであっても、上限を超えても、いかなる場合でも画像出力はされるものとする（いかなる場合でも警告まで）」
   6. 言葉: 「いかなるっていうのは、警告でズレてるかもしれやん！と出すが、　とりなおしor出力　みたいな感じにするってことやで。」
   7. 警告の線についての言葉: 「それは一旦良いよ　どこまで許容にするかを最終的に選べるようにするから。」
   8. 言葉: 「その2つは出さなくてもよい　あくまで撮影ボタンを押下したときの鼻吸い」（末尾の「鼻吸い」は「話」と読む。※読み方。範囲は撮影ボタンを押した時の流れで、ほかの場面の決まりは広げない）
   9. 問い「決まりの文を、変更A（写真からの直し）と変更B（撮影ボタンを押した時の流れ）で改めてよいですか」への答え: 「おすすめで」（はい）。
   10. 問い「写真が撮れなかった時、保存先に書けない時、合成の条件がまだ無い・読めない時、カメラに写る範囲が継ぎ目に届かない時は、合成の画像を作る材料がそろいません。この時は、残せた原画像（片方だけ撮れた時はその1枚）を残し、『合成を作れませんでした』と理由を出して、『撮り直す』（条件が無い・読めない時は『校正』）だけを出す形でよいですか」への答え: 「おすすめで」（はい）。
10. 写真からの直しで、図面の配置の食い違いを読む事についての所有者の決定（#437、2026-11-30）:
   1. 所有者に見せた事: コードと文書を読んで、撮影の後、継ぎ目のずれの数は小さいのに、図面全体が模様1つ分ずれた所で合って見えている場面がありうると分かった（継ぎ目のゲートが広い探索で「配置の食い違い」に気づく場面）。今の決まり（改定案2の変更Aの1の(5)(7)）は数だけで判断するので、直す前の合成に食い違いがあっても「位置はそのまま」にし、直した合成に食い違いがあっても数が小さければ直した位置を採る。継ぎ目の線の数と直す範囲は変えない。実機の記録でこの場面が起きた例は、まだ見ていない。
   2. 問い1「自動調整の判断を、次のように改めてよいですか。・直す前の合成に食い違いがある時は、数が小さくても、写真で位置を直す処理に進む ・直した合成に食い違いがある時は、直した位置を採らない ・直す前にあって、直した後に無くなった時は、直した位置を採る（直した後のずれが基準を超えていれば、今のとおり『基準外』と出します）」
   3. 問い2「食い違いのある合成には、ずれの数が小さくても『ずれているかもしれません』と出して、撮り直すか出力するかを選んでいただく形にしてよいですか」（出力は止めない）
   4. 所有者の答え: 「おすすめで」（2つとも、おすすめは「はい」）。
   5. その後に所有者に見せた事（技術の側の読み）: 承認された「直す前にあって、直した後に無くなった時は、直した位置を採る」の「無くなった」には、直した後の合成で「食い違いがあるかどうかを確かめられなかった」時も入る、と技術の側で読んでいる。この時は直した位置を採り、その合成は合格とは出ない。確かめられなかった事は画面に出る。この読みである事は文書に明記し、試験で場面を固定する。
   6. 所有者の言葉: 「おすすめで進めてください」。

6の1は決定10、6の2は決定3、6の3は決定11に入れた。6の1と6の2は、それまで技術の側で決めていた事（前の「技術の側で決めた事」の7と、5の一部）を所有者が決めた形で、6の2で、手で直す前が条件の位置でない時の扱いが変わった（前は手の位置のまま）。6の3は、前の「技術の側で決める問い」の「ライブの表がまだPで焼かれていない間の撮影」への答え。

7の1は決定3と技術の側で決めた事の16に、7の2は技術の側で決めた事の13と「報告v9の差分」に入れた。7の1は、それまで技術の側で決めた事の16に「所有者が了承した」と書いていた部分（範囲の外の自動の位置にも戻す）を、所有者の決定の節に移した物。7の2で、前は`notice`で判定が「基準内」になりえた撮影が、「確かめが要る」（`not-judged`）になった。

8は「ADR-0046の改定案: 撮影の時は合成を動かさない」の節に入れた。8により、1の括弧「シャッター後は自動調整が１回入る」は、撮影の後に原画像2枚で推定を1回走らせるが、位置と合成を動かさずに差を測るだけ、の意味に改まると読む（※読み方）。1の文は所有者の言葉なので変えない。

9は「ADR-0046の改定案2」の節に入れた。9により、8の1の「映像や画像が常に動いちゃったら意味がない」は残したまま、撮影の後の1回の推定は、改定案2の条件がすべてそろった時だけ位置を直す、の意味に改まると読む（※読み方）。動かしていない時に写真の測りの幅で位置が動かないように、直す下限を置く。9の5〜7の「画像出力」「出力」は、警告を出した上で使う人が「撮り直す」か「出力する」を選ぶ事と読む（9の6の所有者の言葉による）。9の1〜8の文は所有者の言葉なので変えない。

10は「ADR-0046の改定案2」の節の「配置の食い違いの改め」に入れた。10の問い1は変更Aの1の(5)(7)を、問い2は変更Bの5の警告の条件を改める。10の5・6は、その節の言葉の定めの読み方の注と、4の試験の文に入れた。この承認だけでは、判定の改めも警告の改めも動き出さない。どちらも、その節の4に書いた時から効く。

所有者に聞いていない事: 候補として挙がった「次の撮影の前（AFの後）の自動の1回」（「所有者に確かめる事」の3）。承認された文は自動が走る時を3つに限るので、足さずに候補として残す。所有者が足すと決めた時は本ADRを改める。範囲の端で断る事（同4）は個別には聞いていないが、承認された決定4と`AGENTS.md`の文（`a step past the envelope is refused, never clamped into success`）に含まれる。技術の側で決めた事（所有者の決定の趣旨に合わせた物）は、所有者の決定と分けて「技術の側で決めた事」に書いた。残りの問いは「所有者に確かめる事」の後の「技術の側で決める問い」に書いた。その後、段2の実装で残りはなくなった（下の段2の記録）。

### ADR-0046の改定案: 撮影の時は合成を動かさない（Accepted、#437・#351）

- 状態: Accepted。所有者は動きの変更に「はい」と答えた（「ADR-0046の所有者の要件と決定」の8）。`AGENTS.md`の文の変更（下の「AGENTS.mdの文の案」）は、所有者の回答「決まりの英文は入れていいよ。　お前がそう判断したなら」（水準器と本節の英文の2つについての回答）で入れた。改定案のコードと文書は、この回答の後に一緒にmainへ入れる。元の文: 「`AGENTS.md`の文の変更は所有者の承認待ち。改定案のコードと文書は、その承認の後に一緒にmainへ入れ、本節をAcceptedにする。承認されなかった時は、本節と`AGENTS.md`の文の案を改める。」
- 背景: 決定5では、自動の出どころのPで原寸の推定が当たると、JPEGをその推定で作り、撮影の後のPもその写像に替わった。条件の位置のPでは、原寸の推定が当たればG1・G2で作った。どちらも、撮影の前に見ていたライブの合成とJPEGの合成が違いうる。所有者は、調整はボタンで行い、撮影の段では自動で調整しない流れを求めた（8の1）。
- 確かめた事: 下の1〜7は、改定案のコード（`src/m2/capture_registration.cpp`の`SelectGeometryLevel`と撮影の段の組み立て、`live_placement.hpp`の`LivePlacementMachine::ApplyCapture`、`wpd_dual_preview_ui.hpp`の`ApplyCaptureToLivePlacement`・`StartCaptureWorker`・`RequestCapture`、`live_registration_display.hpp`、`fixed_composite_registration_text.hpp`の`ConfirmedPositionText`）を読んで書いた。ビルドと試験はこの文書の変更では走らせていない。

改定の中身:

1. **JPEGの位置**: 窓から位置を渡された両台撮影（Pの条件のSHA-256が撮影の時に読んだ条件と同じ時）は、Pの出どころによらず、Pで JPEG を作る。候補は`confirmed`（写像はP、層2なし）とG4で、Pが条件の位置の時はG4だけ（G4の写像は条件の位置で、その時のPと同じ）。
2. **原寸の推定は測るだけ**: 原寸の推定は今までどおりp_bから走らせ、G1・G2の候補を今までと同じ作り方で作って安い検査に当てるが、段にはしない。最初に通った候補（層2を除く）とPの継ぎ目での差を`confirmedPositionCheck.seamDifferencePx`に書く。G1・G2が作れない事と落ちた事は段の理由にしない。G3は作らない。決定5の「原寸の推定が当たる」の定義は変えず、差を測る推定を決めるためだけに使う。
3. **安い検査がPを断った時**: G4（条件の位置）で作り、段の理由を残す。Pは変えない。撮影の後の文で、JPEGは条件の位置で作り、ライブは決めた位置のままである事を言う。
4. **撮影の後**: 撮影は、P・出どころ・`serial`・手で入れた量を変えない。窓が撮影の結果を機械に渡すのは今までどおりだが、機械が受けるのは、段が`confirmed`で写像がPと同じ時と、段がG4で写像が条件の位置の時だけで、ほかの段（G1〜G3）は断って何も変えない。受けた時は、撮影の後の文のための記録の差を持つだけ。撮影の結果を当てた後の焼き直しは起きない（次にライブを始めた時の焼き直しは今までどおり）。
5. **位置を渡されない撮影**: 次の撮影は、今までどおりG1〜G4の段で作る。撮影の前に条件が変わった時（Pの条件のSHA-256が撮影の時に読んだ条件と違う。Pは記録するが使わない）、条件のためにライブの合成に絵が無い時（`RequestCapture`の`no_picture_by_condition`）、校正の取り直しの見本の撮影、窓がライブの位置合わせを持たない時。どの場合も、Pは撮影で変わらない。
6. **変えない物**: 推定の始め・事前分布・範囲の基準はp_b。ゲートの測り方と`assessment`の導き方。警告の導き方（`confirmed`での`estimate-beyond-envelope`を含む）。`productQualityAccepted`はfalse。報告の版・書き手・読み手（前の形の報告もそのまま読む）。止める線と確かめの線の数。起動時の1回、ボタン、手の押下、撮影の間の凍結、条件の変化の扱い（決定2〜4・9〜11）。
7. **文**: 「撮影の後の自動調整で…」の文をなくした。
   - 撮影の後のライブの状態の行: 自動の位置は「ライブで決めていた位置で JPEG を作りました（撮った写真から測った位置とは、継ぎ目で最大 N px、約 M mm 違います）。ライブの位置は変えていません」、条件の位置は「ライブで見ていた条件の位置で JPEG を作りました（…）。ライブの位置は変えていません」。括弧の中は 1 つの関数（`SeamDifferencePhrase`）が作り、記録の文もライブの行も同じ文字になる。M は N に出力の画素の間隔（25.4 ÷ 出力の dpi、単位は mm）を掛けた値で、間隔が分からない時と、M が小数 2 桁で 0 に読める時は付けない。差が小数 2 桁で 0 に読める時は「撮った写真から測った位置との差は、継ぎ目で 0 px でした」、撮った写真から測った位置が条件の範囲の外で差を出していない時は「撮った写真から測った位置は条件の範囲の外で、継ぎ目の差は出していません」、それ以外で測れない時は「自動では測れませんでした」。安い検査が断った時は「ライブで決めていた位置では継ぎ目が重なりの外に出るか出力の端が覆われないため、JPEG は条件の位置で作りました。ライブは決めた位置のままです」で、記録に差があれば括弧で足す。この時の差は、JPEG の位置ではなく渡された位置（ライブの位置）と推定の差なので、差の文に主語を付けて「ライブの位置は、撮った写真から測った位置と継ぎ目で最大 N px、約 M mm 違います」と言う（0 に読める時は「ライブの位置と、撮った写真から測った位置との差は、継ぎ目で 0 px でした」）。手の位置の行も同じ括弧で差を言う（「手で直した位置で JPEG を作りました（差の文）。ライブは手で直した位置のままです」。手の位置が断られた時は括弧の中が上の主語つきの文）。
   - 撮影の側の文（`ConfirmedPositionText`）: 自動の位置は「ライブで決めた位置で作りました（…）」、条件の位置は「ライブで見ていた条件の位置で作りました（…）」、手の位置は「手で直した位置で JPEG を作りました（…）」。安い検査が断った時は「ライブで決めた位置では…JPEG は条件の位置で作りました。ライブは決めた位置のままです」（手の位置は今までの文）で、記録に差があれば「。」に続けて上の主語つきの差の文（「ライブの位置は、…違います」）を足す。「。合わせ直してください（「自動調整」を押す）」は、ゲートが基準外の時か、原寸の推定が確かで条件の範囲の外の時だけ足す。
   - 手で入れた量の合計が0に戻った時の文は「手で動かした量が 0 に戻ったので、手で直す前の位置に戻しました」で終わる（`registration.live`がある時は「。紙を替えた時は「自動調整」を押してください」を足す）。

今のコードの動きで、所有者にまだ確かめていない事（※要確認）:

- `registration.live`の無い条件では、Pはいつも条件の位置なので、両台撮影のJPEGはいつもG4（条件の固定の写像）になる。前は原寸の推定が当たればG1・G2で作っていた。この条件には「自動調整」のボタンが無く、JPEGの位置を直す手段は手の刻みだけになる。
- 起動時の自動が位置を決められず、Pが条件の位置のまま撮った時は、原寸の推定が当たってもG4で作る。
- 8の2の問いは「ボタンで決めた位置のまま作る」で、ボタンの無い条件と、ボタンで位置が決まっていない時までは言っていない。この2つも同じ扱いでよいかを所有者に聞く。違う扱いを選んだ時は、本節とコードを改める。

本文の当たる所（今の文 → 改定案）:

| 所 | 今の文（要旨） | 改定案 |
|---|---|---|
| 所有者の要件と決定の1の括弧 | 「シャッター後は自動調整が１回入る」 | 所有者の言葉なので変えない。8で、撮影の後の推定は測るだけと読む |
| 決定2 | 自動が走るのは3つの時。3つ目は撮影の後に原画像2枚で1回 | 3つは変えない。撮影の後の1回は、位置を渡された撮影では差を測るだけで、Pもライブの合成も動かさない |
| 決定3（合計が0に戻った時） | 撮影の後は今までどおり自動が位置を決める。文の末尾は「撮影の後の自動調整で位置が変わることがあります」 | 撮影の後も位置は変わらない。文は上の7 |
| 決定4の4つ目と決定11 | 撮影の結果を当てた後の焼き直しが済む前は、手の押下と両台撮影を断る | 撮影の結果はPを変えないので、この焼き直しは起きない。セッションの始めとPの焼き直しが落ちた後の扱いは変えない |
| 決定5の「当たる」の定義 | `AGENTS.md`の"trusted estimate"は「当たる」の意味で読む | 定義は変えない。差を測る推定を決めるためだけに使う |
| 決定5の表 | 出どころで候補が変わる（条件の位置: G1〜G4、自動: G1・G2・`confirmed`・G4、手: `confirmed`・G4）。撮影の後のPは自動の行でJPEGの写像（`after-capture`） | 位置を渡された撮影は、条件の位置: G4、それ以外: `confirmed`・G4。G1・G2は差を測るだけ。撮影の後のPは変えない。位置を渡されない撮影はG1〜G4のまま |
| 決定5の場面(a)(b)(c) | (b) `confirmed`も落ちればG4で、撮影の後のPはG4の写像（`after-capture`） | (a) 条件の位置のPはG4、ほかは`confirmed`。(b) 推定は段に使わないので、Pで作り、Pが落ちればG4。どれも撮影の後のPは変えない。(c) は今のまま |
| 決定5の補足の1 | Pが条件の位置なら、出どころによらず表の1行目（今の段） | Pが条件の位置なら、出どころによらずG4だけ |
| 決定5の補足の3 | 撮影の結果を当てる時、Pの9数か出どころが変わった時だけ`serial`を進める | 撮影は`serial`を進めない |
| 決定5の補足の4 | 撮影の後のPは、自動の行ではG4の写像（`after-capture`） | どの行でもPのまま |
| 保証する物の3 | 撮影の後、ライブの合成はJPEGと同じ写像で描く。G1では層2だけが違う | 位置を渡された撮影では、JPEGの写像がPなので、層2の違いも無い。安い検査が断ってG4で作った撮影は、ライブ（P）とJPEG（条件の位置）が違い、文がそう言う |
| 保証しない事「ライブとJPEGが違う撮影」の2 | JPEGと撮影の後のライブは条件の位置。文は「撮影の後の自動調整では位置を決められず、…ライブも条件の位置にしました」 | JPEGは条件の位置、撮影の前と後のライブはP。文は上の7 |
| 一致の試験の計画の3・6 | 撮影の後のPはG4の写像（`after-capture`）、G1・G2と自動の行のG4の後は`serial`が1つ進む。自動の位置から0に戻した時は、次の撮影の後に自動が位置を決める | 撮影の後のPと`serial`は、どの段でも変わらない。足す試験: JPEGの写像がPとビットで同じ（出どころ4通り × 原寸の推定が当たる／当たらない）、推定だけが違う3回でJPEGのバイトが同じ、撮影の後にP・出どころ・`serial`が同じ、G1〜G3の撮影の結果を機械が断る。6の画面の流れの文（手で直した位置でJPEGを作りました（…））の括弧の中は、上の7の差の文（`SeamDifferencePhrase`）に替わる |
| 理由の2 | 原寸の推定が当たる時はそれを使う。撮影の後はライブもその写像に移る | 8で改めた。ライブで見ていた位置とJPEGの位置を同じにし、推定との差は数で出す |
| 退ける案「ライブのPをいつもJPEGに使い、原寸の推定は確かめだけにする」 | 自動の位置しか無い撮影でも、JPEGの継ぎ目の細かさがライブの解像度まで落ちる | 8で採る。書いた欠点は残り、推定との差を数で出す |
| 守る不変条件の1 | Pが変わるのは、推定の結果、手の押下、撮影の結果、条件の変化の4つ | 撮影の結果を除いた3つ |
| 守る不変条件の15 | 手で直した位置は撮影の後も手のまま | どの出どころの位置も、撮影の後はそのまま |
| 「AGENTS.mdに入れた文」 | 41行の項の3つの文（下の案の「今の文」） | 下の「AGENTS.mdの文の案」。承認の後に、別のcommitで入れる |
| ADR-0035・0036・0037の追記 | 原寸の推定が当たらない時と手で直した時にPを使う。撮影の結果でPが変わる | 各ADRに改定案の追記を置いた（本文と前の追記は変えない） |
| `docs/WPD_DUAL_PREVIEW.md`、`docs/WPD_STILL_REVIEW.md`、`docs/design/fixed-composite-registration.md`、`docs/design/fixed-composite-registration-formats.md`（4.13.2・4.13.3） | 撮影の後にPが替わる。JPEGは原寸の推定が当たる時はその推定 | 改定案の動きに合わせて直した |

#### AGENTS.mdの文の案

`AGENTS.md`の#437の項の3つの文を、次のように替える案。ほかの文は変えない。

1. 今: `..., once per press of its estimate button, and once on the two verified originals after a pair capture.`
   案: `..., once per press of its estimate button, and once on the two verified originals after a pair capture, which never moves the confirmed position or the live composite.`
2. 今: `A pair composite uses a trusted estimate on the originals unless the confirmed position was set by hand; when the estimate is not trusted, or the position was set by hand, it uses the confirmed position (a position that is still the condition's own keeps the existing geometry levels).`
   案: `A pair capture that is given the confirmed position of the same condition makes its pair composite (the JPEG) with that position, whatever its source; a position that is still the condition's own is the condition's fixed mapping (level G4). A trusted estimate on the originals (one whose G1 or G2 mapping passes the cheap cover check) is then only measured against the position at the seam and never replaces it. When the cheap cover check refuses the position, the pair composite is made with the condition's fixed mapping and says so, while the live composite keeps the position. A pair composite that is not given a confirmed position of the same condition (the condition changed before the capture, the live composite had no picture under the condition, the window's live registration could not be set up, or a recalibration sample) keeps the existing geometry levels.`
3. 今: `After the capture the confirmed position becomes the mapping the composite used, without layer 2, while a hand-set position stays.`
   案: `A capture never changes the confirmed position, its source, its serial or the amounts entered by hand.`

案の読み方: "trusted estimate"は決定5の「当たる」で、2の括弧がその定義を書く。後ろの文の"its seam difference to a trusted estimate"も同じ意味になる。"live composite"はライブの合成、"pair composite (the JPEG)"は両台撮影のJPEGの合成。39行の"transient bounded per-capture correction"は許しで求めではないので変えない（※読み方）。

### ADR-0046の改定案2: 撮影の写真でずれを見つけた時は位置を直し、撮影ボタンを押した後は合成を必ず作って見せる（Accepted、#437）

- 状態: Accepted。所有者は、決まりの文を変更A（写真からの直し）と変更B（撮影ボタンを押した時の流れ）で改める事と、材料がそろわない4つの時の扱いに「おすすめで」と答えた（「ADR-0046の所有者の要件と決定」の9の9・10）。所有者に見せたのは、改める文の一覧を和文で載せた1枚で、`AGENTS.md`の英文はその一覧のとおりに入れた。本節の変更は文書だけで、コード・試験・書式は変えない。
- 決定日: 2026-11-27（所有者の承認）
- 実装の状態: 本節の決まりのうち、写真からの直しの撮影の側（判定・作り直し・記録）、期限の後も合成を作る扱い（開発用プレビューの両台撮影と、いつもの撮影用アプリのCamera Agentの両台撮影で、固定の合成条件v3の合成に限る）、直した結果を持つ報告の版（報告v11）、条件の直す下限の欄（書式の文書の3節）の読み書きは実装済み。写真からの直しは、呼び手が直した位置を受けると宣言した時だけ位置を直す。宣言する呼び手は2か所で、開発用プレビューの窓の両台撮影と、いつもの撮影用アプリのCamera Agentの両台撮影。どちらもコードの定数で、源の検査（`m2_photo_correction_caller_source_contracts`）がこの2か所を固定する。窓の宣言は、窓の道のライブとJPEGの一致の試験（`m2_live_capture_agreement_contracts`）と同じ変更で入れた。Camera Agentの宣言は、その道でライブとJPEGの一致を固定する試験（`agent_stage3_capture_agreement_contracts`。手で動かした位置がJPEGにも同じに乗る事、窓とCamera Agentが同じ原画像から同じJPEGを作る事、次のライブに渡す位置が直した写像とビットで同じ事）と一緒に入れた。直す下限の欄の無い条件では、宣言した呼び手でも直さない（変更Aの2）。条件v3の撮影で直さなかった時は、そのことを報告v11に残す。撮影用アプリの撮影の結果の画面には、確かめられなかった事の警告と、「撮り直す」「出力する」の2つの選びがある。最後の砦の合成、開発用プレビューの警告と2つの選び、使う人が選ぶ警告の許容とその置き場（変更Bの6）は ※未実装。報告v11は最後の砦・断った位置・警告の許容を記録する欄を持つが、最後の砦と断った位置の欄はいつも空（null）で、警告の許容には継ぎ目の判定の線を書く。実装は段ごとの変更で入れ、入るまでは今のコードの動き（改定案の節の形）のまま。
- 範囲: 写真からの直しと、撮影ボタンを押した時の流れに関わる決まりだけを改める（9の8）。校正・ライブの推定・設定の書き込み・受入など、ほかの場面の決まりは変えない。写真から測った傾き（水準器）・ワンボタン校正（ADR-0048の案）・機体照合の代わりの登録の印は、本節に入れない（文は入れる前に所有者に見せる）。
- 改め: 2026-11-30に、所有者が、変更Aの1の(5)(7)と変更Bの5の警告の条件で図面の配置の食い違いを読む事を承認した（「ADR-0046の所有者の要件と決定」の10）。中身といつから効くかは、下の「配置の食い違いの改め」に書いた。(5)(7)と変更Bの5の文は、改めが効くまでの決まりなので、書き換えずに残した。

改定の中身（変更A: 写真からの直し）:

1. **直す時**: 位置を渡された両台撮影で、撮影の後の1回の推定（決定2の3つ目）の結果が次の7つを全部満たした時だけ、位置を写真の推定に直す。(1) 渡された位置が手で直した位置ではない。(2) 推定が`verified`で、推定の成分と紙面のどれも条件の範囲（p_bから測る）の外ではない。(3) G1かG2の写像（層2を除く）が安い検査を通る。(4) その写像と渡された位置の継ぎ目での差が数（有限で0以上）で、条件の直す下限より大きい。(5) 渡された位置で作った合成のゲートが、線を超えたずれを測った（最大＋ガードの幅が線を超える。警告`seam-displacement`と同じ式）。(6) 時間の計画が作り直しの段を入れられる。(7) 同じ原画像からその写像で作り直した合成のゲートの最大が、(5)の最大よりガードの幅を超えて小さい。1つでも欠けたら、位置・出どころ・`serial`を変えず、欠けた条件を画面と記録に出す。(5)と(7)は、下の「配置の食い違いの改め」の1・2で改める（効くのはその4に書いた時から）。
2. **直す下限**: 新しい線は直す下限だけで、条件ファイルの`registration.photoCorrection.minimumSeamDifferencePx`に持つ（書式の文書の3節）。コードに値を書かない。欄の無い条件では写真からの直しは働かず、今のまま動く。継ぎ目の線・ガードの幅・範囲・推定の確かめの線の数は変えない。
3. **推定は増やさない**: 直す時も、撮影の後に1回走った推定の結果を使う。推定・層2・粗の段をもう一度は回さない（「やり直しの推定は無い」のまま）。推定の始め・事前分布・範囲の基準はp_bのまま。結果の画面で手で直して作り直す時（#445）も、撮影の後に1回走った推定の結果を報告から使い、推定をやり直さず、カメラを使わない。
4. **直した撮影の合成**: 直した撮影は、作り直した合成がその撮影のただ1つの合成（JPEGと報告）になる（9の3の1つ目）。直す前の合成は保存しない（数だけを記録に残す）。合成のJPEGは位置を決め終えてから1回だけ書く。撮影の後に結果の画面で手で直して作り直した版（#445）は、この合成とは別の版として別のフォルダに置き、この合成を消さず、書き換えない。
5. **直した後の位置**: 位置はその写像（層2なし）、出どころは`after-capture`になる。ライブの合成をその位置で焼き直し、描けた時に`serial`が1つ進む。描けるまで両台撮影を受け付けない（決定11のまま）。次の撮影に渡す位置は、直した写像とビットで同じ。
6. **手で直した位置**: 撮影では変えない（図面を入れ替えた後も）。測って差を出すだけで、作り直しはしない。手で直した位置が自動に戻るのは、「自動に戻す」を押した時（手で直す前の位置にビットで戻る。入れた量の合計が0に戻った時と同じ道）と、条件が変わった時（ワンボタン校正を含む）だけ（9の3の2つ目）。
7. **未確認のまま**: 直した位置も、校正の位置も「未確認」のまま。品質の証拠にしない。直した後もゲートが線を超えていれば、判定は「基準外」（測れなかった時は「確かめられない」）で、画面は「基準外」と出し、直す前と後の数と「ずれているかもしれません」の警告を並べて見せる。線は緩めない。
8. **記録**: 撮影の記録は、渡された位置（意味は今と同じ「渡されたまま」）と別に、写真からの直しの結果（直した／欠けた条件、測れた時のゲートの2つの最大、直した時の写像）を持ち、ライブのログと同じ書き方で書く。記録の版と欄は、実装の変更で書式の文書に書く。

改定の中身（変更B: 撮影ボタンを押した時の流れ）:

1. **合成は必ず作る**: 両台撮影で検証済みの原画像2枚を保存した後は、その2枚から合成を描けない時を除き、どの撮影も合成を1つ作って画面に出す。期限、断られた位置、範囲、推定、継ぎ目の判定、記録の失敗のどれでも止めず、どれも基準を通った事にはしない（9の5）。
2. **最後の砦の順**: いつもの道（渡された位置か段の選び。写真からの直しを含む）で描けない時は、条件の位置（G4）、G4も安い検査に落ちる時は推定の写像（層2を除く。安い検査を通る時だけ）の順に試し、最初に描けた物を1回だけJPEGと報告にする。描く途中や記録を作る途中で失敗した時は、同じ写像で描き直すか、推定・層2・ゲートを回さずにG4で描き直す（推定を回さないので、やり直しの推定には当たらない）。最後の砦でも、位置・出どころ・`serial`は変えない。1回の撮影で残るJPEGは1つで、報告の無いJPEGは残さない。撮影の合成は今までどおり`review/`に1回だけ保存する。撮影の後に結果の画面で手で直して作り直した時（#445）だけ、版ごとに別のフォルダ（`review-rNNNN`）へ新しいJPEGと報告を書く。1つの版のJPEGも1回だけ書く。作り直しが押してから180秒を過ぎても保存し、警告を出す。出力は止めない。
3. **期限**: 原画像を保存した後は、期限を過ぎても合成を作る。時間の無い段は省き、JPEGと報告を保存して、画面に期限を過ぎた事を出す。カメラの側の期限（撮影・取り込み・改名・成功の状態）は変えない。
4. **入力**: 合成は検証済みの原画像2枚だけから描き、ライブの画素は使わない（ADR-0036決定1の5のまま）。
5. **警告と2つの選び**: 継ぎ目のずれの最大が使う人の警告の許容を超えた時（許容を選ぶまでは判定の線そのもの）、判定が測れなかった時、いつもの段の一部を省いて作った時、ライブが直した位置を描けなかった時は、画面に「ずれているかもしれません」と数を出し、「撮り直す」と「出力する」を選ばせる（9の6）。使う人が選ぶまで、出力も削除も撮り直しもしない。「撮り直す」は前の画像を消さず、次の撮影は撮影ボタンを押すまで始めない。「出力する」を選んで線を超えたまま出力した合成は、記録にそう残す。`productQualityAccepted`はfalseのまま。警告の条件は、下の「配置の食い違いの改め」の3で1つ足す（効くのはその4に書いた時から）。
6. **警告の許容**: 判定の線（`seamGate`の線とガードの幅）とは別の値にし、最終的に使う人が選べる形にする（9の7）。選ぶ画面と置き場は後の変更で決める。それまでは判定の線と同じ式で警告を出す（今の実力では毎回出る）。許容は判定・書き出しの線・写真からの直しを動かさない。
7. **材料がそろわない4つの時**（9の10）: 写真が撮れなかった時、保存先に書けない時、合成の条件が無い・読めない時、カメラに写る範囲が継ぎ目に届かない時（どの写像でも継ぎ目が重なりに入らない時）は、合成を作らない。残せた原画像（片方だけ撮れた時はその1枚）を残し、「合成を作れませんでした」と理由を出し、「撮り直す」だけを出す。条件が無い・読めない時は「撮り直す」の代わりに「校正」を出す。合成の無い結果は「出力する」を選べない。写っていない所を塗らず、ライブの映像で代わりの画像を作らない。

撮影ボタンを押した後の順: 撮影 → 原画像の保存 → 渡された位置で描く → ゲート → 写真からの直しの判定 →（直す時だけ）推定の写像で描く → ゲート → 判定 → 選んだ合成のJPEGと報告を1回だけ書く → 読み戻し →（直した時）ライブを描き直す → 結果の画面で警告を出し、「撮り直す」か「出力する」を選ぶ。

配置の食い違いの改め（「ADR-0046の所有者の要件と決定」の10、#437。決定日: 2026-11-30〔所有者の承認〕）:

ここで「配置の食い違い」は、合成の継ぎ目のゲートが、錨の広い探索で、局所の測定と別の位置に一意な一致を見つけた事を言う（ゲートの所見`global-placement-mismatch`。警告`placement-mismatch`はこの所見から出る。`docs/M2_SEAM_QUALITY_GATE.md`の16.11）。食い違いのある合成の継ぎ目のずれの最大は、広い探索が支えない位置で測った値で、その合成がどれだけずれているかを言わない。ゲートの裁定が配置を確かめられなかった時（裁定の所見`placement-unverified`。錨でも確かな推定でも確かめられず、`gate.placement.verifiedBy`が`none`。設計`docs/design/fixed-composite-registration.md`の11.30）は、渡された位置の合成でも作り直した合成でも、食い違いに当たらない（※読み方。問い1の「無くなった」に、直した後の合成で食い違いがあるかを確かめられなかった時も入る、と技術の側で読んだ。この読みは所有者に見せ、「おすすめで進めてください」と答えをもらった。「ADR-0046の所有者の要件と決定」の10の5・6。そこで見せた「確かめられなかった」は、この時を言う）。この時の判定と画面は、今の決まりのまま（同じ11.30: 判定は`undetermined`で合格にならず、警告`placement-unverified`が出る）。錨では確かめられず、確かな推定で確かめられた時（`gate.placement.verifiedBy`が`estimate`。裁定に`placement-unverified`は無い）は、確かめられた時に当たる。食い違いの所見も無いので、渡された位置の合成に食い違いがあった時は、問い1の3つ目の字のとおり直した位置を採り、判定は今の決まりのまま（合格になりうる）。

1. **(5)の改め**（問い1の1つ目）: 変更Aの1の(5)は「渡された位置で作った合成のゲートが、線を超えたずれを測った（最大＋ガードの幅が線を超える。警告`seam-displacement`と同じ式）か、ずれの最大を測った上で配置の食い違いを見つけた」になる。食い違いがあれば、ずれの最大が線の内でも、(6)と(7)へ進む。(5)に足すのは配置の食い違いだけで、ゲートのほかの所見の扱いは変えない。
2. **(7)の改め**（問い1の2つ目と3つ目）: 変更Aの1の(7)は「同じ原画像からその写像で作り直した合成のゲートが、配置の食い違いを見つけず、ずれの最大を測った。渡された位置の合成に食い違いが無かった時は、さらにその最大が(5)の最大よりガードの幅を超えて小さい」になる（作り直した合成の最大が測れている事は、今の(7)のまま）。作り直した合成に食い違いがあれば、ずれの最大がどれだけ小さくても直した位置を採らない。渡された位置の合成に食い違いがあり、作り直した合成に無い時は、2つの最大を比べずに直した位置を採る。直した後もゲートが線を超えていれば、今のとおり判定は「基準外」で、画面も「基準外」と出す（変更Aの7）。
3. **警告の改め**（問い2）: 変更Bの5の警告の条件に「合成のゲートが配置の食い違いを見つけた時」を足す。ずれの最大が警告の許容の内でも、その合成には「ずれているかもしれません」と数を出し、「撮り直す」と「出力する」を選ばせる。出力は止めない。ほかは変更Bの5のまま（使う人が選ぶまで、出力も削除も撮り直しもしない）。
4. **いつから効くか**: 1と2は、開発用プレビューかいつもの撮影用アプリの両台撮影が、mainで写真からの直しを初めて動かす時から効く。mainの両台撮影で写真からの直しが1と2なしに動く事は無い形にし、初めて動かす変更が1と2も入れる。それまでは(5)(7)の今の文のまま。3は、開発用プレビューといつもの撮影用アプリのそれぞれで、両台撮影の合成に変更Bの5の警告（「ずれているかもしれません」）を初めて出す変更がmainに入った時から、そのアプリで効く。どの条件の警告を初めて出す変更でも、その変更が食い違いの時の警告も入れる。この改めを入れた時点のmainには、写真からの直しも変更Bの5の警告も無かった（※未実装）。この改めはその時点の撮影の動きと画面の文を変えない。両台撮影で写真からの直しを動かす変更でも、両台撮影の合成に変更Bの5の警告を出す変更でもない変更には、この改めは何も求めない。この改めに合わせて、設計の11.32.1〜11.32.3、`docs/WPD_DUAL_PREVIEW.md`の#437の節、`docs/OPERATOR_UI_SPEC.md`の撮影ボタンを押した後の流れ、本節の「本文の当たる所」の表を、1・2と3のそれぞれの効き始めの変更で直す。渡された位置の合成に食い違いがあり、作り直した合成の裁定が配置を確かめられない時に変更Bの5の警告が出るかは ※要確認。1と2の効き始めの変更の試験で、この場面を2つに分けて名前つきで固定する。裁定が配置を確かめられなかった時（`placement-unverified`）は、直した位置を採り、判定は合格にならず、確かめられなかった事が出る。確かな推定で確かめられた時（`verifiedBy`が`estimate`）は、直した位置を採り、今の決まりのまま判定する。いつもの撮影用アプリで変更Bの5の警告を初めて出す変更は、写真で直した位置の合成の裁定に`placement-unverified`がある時に、配置を確かめられなかった事も画面に出す（出し方はその変更で決め、試験で固定する）。開発用プレビューでは、今の警告`placement-unverified`がこれを出す。
5. **変えない物**: 継ぎ目の線、ガードの幅、直す下限、条件の範囲、推定の確かめの線の数。変更Aの1の(1)〜(4)と(6)（食い違いがあっても、これらは今のまま要る）。推定は撮影1回につき1回のまま。
6. **表の読み方**: 下の「本文の当たる所」の表の「所有者の要件と決定の8の1」の行の「ゲートの悪化」は、1と2が効いた後は「ゲートの悪化か配置の食い違い」と読む。

本文の当たる所（今の文 → 改定案2）:

| 所 | 今の文（要旨） | 改定案2 |
|---|---|---|
| 所有者の要件と決定の8の1 | 「映像や画像が常に動いちゃったら意味がない」 | 所有者の言葉なので変えない。写真からの直しは、直す下限を超える差とゲートの悪化がそろった時だけ動くと読む |
| 決定2 | 撮影の後の1回は、位置を渡された撮影では差を測るだけ（改定案の節の2） | 差を測り、上の変更Aの1の7つがそろった時だけ位置を直す |
| 決定5の表 | 位置を渡された撮影の候補は`confirmed`とG4 | 写真からの直しの段（作り直した合成）を足す。名前と符号は実装の変更で決める |
| 保証する物の3 | 位置を渡された撮影では、JPEGの写像がPと同じ | 直した撮影も、JPEGの写像と次のPがビットで同じ |
| 守る不変条件の1 | Pが変わるのは、推定の結果、手の押下、条件の変化（改定案） | 写真からの直しを足す |
| 守る不変条件の15 | どの出どころの位置も、撮影の後はそのまま（改定案） | 手で直した位置は撮影の後もそのまま。自動の位置は写真からの直しの時だけ変わる |
| 退ける案 | − | 下の「退ける案（改定案2）」を足す |
| 一致の試験の計画 | − | 写真からの直しの判定の行ごとの試験、直した写像とライブとJPEGの一致、推定が1回だけ呼ばれる事、最後の砦の道ごとの試験を、実装の変更で足す |

退ける案（改定案2）:

| 案 | 退ける理由 |
|---|---|
| 推定と位置の差が線を超えたら直す（ゲートを見ない） | 同じ置き方で撮った写真どうしでも差が出るので、撮るたびに位置が動く。直して悪くなる撮影も防げない |
| 作り直した合成がゲートの線に届いた時だけ直す | 線に届く撮影がほとんど無く、所有者に見える変化が出ない。線を緩めずに「良くなったら採り、線を超えた事は正直に出す」方が役に立つ |
| いつも写真の推定で作る（改定案の前の形） | 所有者が8で退けた形（映像や画像が常に動く） |
| 材料がそろわない時に、写っていない所を塗るかライブの映像で代わりの画像を作る | 写っていない所は作らない、ライブの画素は合成に使わない、の決まりを変える。ライブで見た映像と保存される画像が違ってしまう（9の10の問いの「いいえ」の側） |

`AGENTS.md`に入れた文: #437の項の第1文の終わり、「A pair capture that is given …」「A trusted estimate on the originals …」の文、写真からの直しの文（足した）、安い検査が位置を断った時の文、「A capture never changes …」の文、「Every pair composite records …」の文、「A hand-set or Live-View-derived position …」の文と、項の終わりに足した合成を必ず作る文。#437の確定した位置の行（自動補正の範囲の項）の終わり、#334の項の期限の句、ADR-0050の項の(b)の書き出しの句・(c)・操作の列。ほかの行は変えていない。

未決（※要確認）:

1. 写真からの直しの段・決まりの符号・記録の欄の名前と版（実装の変更で、書式の文書に書く）。
2. 警告の許容を選ぶ画面と、許容の置き場（後の変更）。
3. 開発用プレビューの窓での「出力する」の扱い（窓には採用の段が無い）。
4. 校正の撮影（見本）の合成を、撮影の合成としてもう1つ作るか。時間の枠をどう取るか。

### 今の作り（コードで確かめた事）

2026-11-19に、手元のmain（b081023）の木をgrepとファイルの読み取りで確かめた。行番号はこのcommitの物。本ADRの枝のcommitは文書だけなので、コードの行番号は枝の上でも同じ。ビルドと試験は走らせていない（※未検証）。その後に#434の記録の欄の変更が手元のmainに入った。その変更が触ったファイルのうち、本ADRがコードの行を引くのは`recalibration_job.hpp`だけで、その所は関数の名前で指した（「段の切り分け」の後の「ほかの作業との重なり」）。ほかの引いた行は、その変更で変わらない。

- 確定した位置: `src/phase0/include/a0/phase0/experimental/live_placement.hpp`の`LivePlacementMachine`。値はCAM-Bの姿勢6数と紙面3数（`RegisteredMapping`、層2なし）。ほかに出どころ（`fixed-condition`・`auto-start`・`auto-button`・`after-capture`、32〜41行）、通し番号`serial`、条件のSHA-256を持つ。手の出どころは無い。
- 描く写像: 位置が変わる時は必ずCAM-Bの表を焼き直してから切り替える（`docs/WPD_DUAL_PREVIEW.md` 48行）。ライブの写像`LiveViewRegisteredOutputToCamera`とJPEGの写像`RegisteredDocumentOutputToCamera`の一致は、試験`SameConventionAsTheJpeg`（`tests/fixed_composite_preview_v3_tests.cpp` 252〜279行）が、紙面のある写像も含めて1e-6ライブ画素以内に縛っている。
- 撮影へ渡る物: `StillReviewRequest`（`src/m2/include/a0/m2/experimental/still_review.hpp` 328〜378行）には、#334の未校正の合成の幾何の写し`geometry`（331行の`PreviewReviewGeometry`。ライブの枠の大きさ・重なり・上下のずれ）があるが、条件v3の部分`FixedCompositeRegistration`（370〜376行）には位置の欄が無い。撮影の推定の始め・事前分布・範囲の基準・G4の写像は、どれも条件の`basePose`（`src/m2/capture_registration.cpp` 1311行・1392行）。段を選ぶ`SelectGeometryLevel`（同1030〜1071行）の候補はG1〜G4だけ。
- 段の候補の作り方（同1036〜1054行）: G1・G2の候補は、推定器が位置を出して状態が`verified`か`out_of_envelope`で（`Trusted()`、266〜268行）、さらに推定の姿勢と紙面が範囲の内か、条件の`applyBeyondEnvelope`がtrueの時だけできる。G3の候補は`Trusted()`でない時だけできる。したがって、状態が`out_of_envelope`で`applyBeyondEnvelope`がfalseの撮影は、G3も作られずG4になる。候補は順に安い検査に通し（1056〜1065行）、G1・G2が検査に落ちた時もG3は作られずG4になる。
- 安い検査は写像と条件だけで決まる: 撮影の時の`RegisteredMappingCoverOnThreads`（`src/m2/uncalibrated_review_impl.hpp` 40〜67行）は、`CheckRegisteredMappingCover`（`src/m2/include/a0/m2/experimental/fixed_composite_creation_v3.hpp` 68行）と同じ答えを返す。答えはprofileの値・写像・継ぎ目の列・混ぜ幅（条件の値ではなく設計の定数`kSeamBlendDesign`、`src/m2/include/a0/m2/experimental/seam_blend.hpp` 38行）で決まり、画素を読まない。撮影の時の関数は、原画像が原寸（`kD810SensorWidthPixels`×`kD810SensorHeightPixels`）の時だけ自分の数え方を使い、ほかの大きさでは`CheckRegisteredMappingCover`そのものを呼ぶ。2つが同じ答えを返す事を縛る試験は、今は無い。条件v3はprofileをファイルのSHA-256と指紋で名指す（`fixed_composite_condition_v3.hpp` 108〜110行）。
- 機械の値（`live_placement.hpp`）: `Placement()`（275行）と`Serial()`（277行）が描いているPで、`Wanted()`（222行）は焼き直しを待っている位置があればそれを返す。待っている位置は、焼き直しが通った後の`Committed()`（227〜237行）でPになる。`ApplyCapture`（251〜267行）が照合するのは条件のSHA-256だけ。同じ条件で始めたセッションは、走っていた推定を頼みに戻す（`BeginSession`、163〜166行。所有者の決定5の3の「頼みを残す」）。
- 撮影の要求と推定・焼き直し: 推定と焼き直しの働き手はライブが動いている間だけ走り、`stopping`で止まる（`src/phase0/experimental/wpd_dual_preview_ui.hpp` 385〜389行）。`RequestCapture`（889〜907行）が`stopping`を立てる。ただし、働き手は焼く前には止まりの印を見るが、焼き終えた後は見ず、基準の表と`WantedSerial()`だけを比べてPを置き換える（`live_registration_runtime.hpp`の`Rebake`、577行と584〜590行）。撮影を頼んだ時に焼き直しの途中だと、頼んだ後にPが変わりうる。撮影の結果は、窓が`ApplyCaptureToLivePlacement`を呼んでから次のライブを始める（`wpd_dual_preview_ui.hpp` 1096〜1097行）。
- Pで描けていない間: セッションの始めに基準の表が置かれると、焼いた表を捨てる（`live_registration_runtime.hpp`の`PublishBase`、441行）。Pが条件の位置でなければ、Pで焼き終えるまでは基準の表（条件の位置）で描く。撮影の結果を当てた後もPが先に変わり、表は次のライブで焼き直す。1回の働きは、頼みがあれば推定を先に走らせ、その後に焼き直す（`RunPass`、462行と518行）。焼き直しが落ちた時、待っている位置があれば捨て（`DrawFailed`）、Pそのものの焼き直しなら同じ写像を焼き直さず、待つ写像が変わるか基準の表が置き直されるまで待つ（`Rebake`、567行と597〜598行）。この間、ライブは前の表か基準の表で描き、描いている物とPが違う。
- 撮影の後（段1の時点の調べを、今の作りに合わせて直した）: 窓の`ApplyCaptureToLivePlacement`（`src/phase0/experimental/wpd_dual_preview_ui.hpp`）は、撮影用アプリと同じ関数`ApplyCaptureRecordToLive`（`live_capture_handoff.hpp`）で記録をライブに渡し、窓のログには`C ui_apply_capture …`の1行を書く（数は`LivePlacementFields`、`live_placement.hpp`）。撮影の側の行（`pair_review_*`）は、読み戻した報告から書き、窓の写しからは書かない。
- 数の書き方: ログは`LivePlacementNumber`（同104〜109行）、報告は`Num`（`capture_registration.cpp` 28〜31行）。どちらも有効数字17桁・classicのlocale・-0を0と書くが、関数が2つあり、有限でない数の扱いが違う（ログは`nan`と書き、報告は例外を投げる）。
- 手直しの式: 条件の改訂`manual-adjustment`の`SolveManualChange`（`src/phase0/include/a0/phase0/experimental/fixed_composite_tool_v3.hpp` 127〜147行）。紙面を持たない姿勢だけの式で、継ぎ目の列の中央の行で、入れたdx・dy（出力px）になるtx・tyを解く。範囲の成分は`RegistrationComponentsFromBase`（`capture_registration.cpp` 766〜777行）。位置は|(tx, ty)|、回りは|rz|で、どちらもp_bからの差。線を超えた時だけ外。
- 偽の本体の差し込み口（`wpd_dual_preview_ui.hpp`）: `pair_capture_backend`・`pair_settings_folder_override`・`pair_review_root_override`（910〜912行）、`live_estimator_override`・`live_design_override`（110〜111行）。これらを使う窓の試験は`preview_live_c_ui_contracts`（`--live-c-ui-smoke`）と`preview_pair_v3_ui_contracts`（`--pair-v3-ui-smoke`）で、`CMakeLists.txt` 1561行・1568行にある。手のボタンはまだ無いので、その押下の差し込みは段2で作る（既存のsmokeと同じく、試験の中だけで窓の自分のボタンへ押下を送る）。
- 報告v8は公開のmainにある。書式の文書の1節の決まり8（`docs/design/fixed-composite-registration-formats.md` 16行）により、欄を足すならv9にして、v8の読み手を残す。

### 決定

1. **確定した位置**: 窓は確定した位置Pを1つ持つ。Pは、CAM-A（基準のカメラ）に対するCAM-B（対象のカメラ）の姿勢6数（rx・ry・rz度、tx・ty mm、tz %）と紙面3数（h0 mm、slope_x、slope_y）の9数で、層2を含まない。ほかに出どころ、通し番号、条件のSHA-256を持つ。出どころが手の時は、手で直す前の位置の出どころと、入れた量の合計（継ぎ目でのdx・dyを出力px、回りを度）も持つ。出どころの符号に`manual`を足し、ほかの符号は段1のまま。ライブの合成はPで描き、Pを置き換えるのはCAM-Bの表の焼き直しが通った後。
2. **自動が走るのは3つの時だけ**: 窓で最初にライブを始めた時（条件のファイルのSHA-256が変わった時も1回）、ボタンを押した時、撮影の後に原画像2枚で1回。裏の追従、変化の検出、時間で条件の位置へ戻る事、再試行はしない（段1のまま）。推定が決まらなければPはそのままで、理由を画面に出す。ライブの推定の結果は、描く前（待つ位置にする前）に、手の押下と同じ安い検査（決定4）に当て、落ちれば決まらなかった扱いにする（技術の側で決めた事の8）。推定の途中でライブを止めた時は、頼みを残し、再開の時にその1回だけ続きを行う（段1のまま。所有者の決定）。ライブを始めた時（再開を含む）は、残した頼みの推定より先にPで表を焼く。焼き直しが落ちても、残した頼みの推定は走らせる（技術の側で決めた事の11）。ボタンの名前は、条件v3の時は「自動調整」、条件が無い時の未校正の合成では「自動位置合わせ」のまま（所有者の決定）。
   - 改定案（#351）: 撮影の後の1回は、位置を渡された両台撮影では差を測るだけで、Pもライブの合成も動かさない（「ADR-0046の改定案」の節の2・4）。
3. **手で動かす**: 動かせるのは面内の3つ（継ぎ目に沿う左右＝基線の向き、上下、光軸まわりの回り）。傾き・高さ・紙面は動かさない（設計11.19.3の`manual-adjustment`と同じ）。量は撮影の出力の画素と度で表す（`manual-adjustment`の`entered`と同じ単位。窓の中での持ち方は下の1つ目）。刻みは、左右・上下が12 px（ライブの合成の約1画素）と4 px、回りが0.2°と0.05°（所有者の決定）。1 pxの刻みは、原寸の継ぎ目の確認画面（#418）ができてから足す。
   - 手の位置は、手で直す前の位置に、入れた量の合計を1回で解いて足した物とする。押すたびに前の値へ積み上げない。式が線形でないので、積み上げると押した順で値が変わりうり、段3で保存した改訂の値ともずれる。入れた量は、最小の刻み（左右・上下は4 px、回りは0.05°）の整数の数で持ち、合計と「ちょうど0」の判定はその数で行う。式と記録に渡す量は、その数から1回で作る（技術の側で決めた事の15）。入れた量の合計が3つとも0の時は、解かずに手で直す前の位置そのものを返す（技術の側で決めた事の5）。
   - 手の押下を描く前に次の押下が来た時は受け付け、合計を足し直して手で直す前の位置から解き直し、待っている位置を置き換える。待っている位置が捨てられた時（撮影の要求、焼き直しの失敗）は、入れた量の合計もPの物に戻す（技術の側で決めた事の9）。
   - 式は`SolveManualChange`を紙面のある写像へ広げた1つの関数にする。紙面が0の時は今の式と同じ値を返す。
   - 推定の途中で手で動かすと、その推定の結果は捨てる。手の押下は、残していた自動の頼み（頼んだだけでまだ走っていない物、ライブを止めた時に残した物を含む）も取り消す。取り消した頼みは、ライブを再開した後も走らず、手の位置を上書きしない。ボタンを押せば、また1回走る（技術の側で決めた事の3）。押下を確かめている間に推定の結果が届き、描かれるのを待っていても、押下が勝ち、その結果は捨てる。確かめの間にPか、描かれるのを待つ手の位置が変わった時だけ、押下は古い扱いで断る（窓は量を足し直して確かめ直す）。
   - 入れた量の合計が3つともちょうど0に戻った時は、手で直す前の出どころによらず、「手で直していない」に戻す（所有者の決定6の2・7の1）。Pを手で直す前の位置（ビットで同じ）にし、出どころを手で直す前の出どころに戻し、手の印（手で直す前の位置の出どころと入れた量）を消す。撮影の後は、戻した出どころの決定5の表の行のとおり、今までどおり自動が位置を決める。状態の行で「手で動かした量が 0 に戻ったので、手で直す前の位置に戻しました。撮影の後の自動調整で位置が変わることがあります」と言う。手で直す前が条件の位置なら、決定5の補足の1により表の1行目になる（改定案: 撮影の後も位置は変わらず、文は「…手で直す前の位置に戻しました」で終わる。「ADR-0046の改定案」の節の7）。
   - 合計が0でないのに、結果のPが条件の位置とビットで同じになった時も、出どころを`fixed-condition`にして手の印を消し、表の1行目にする（技術の側で決めた事の5。起きる見込みは小さい）。
   - 手の押下は推定を使わないので、`registration.live`が無い条件でも受け付ける。窓は条件v3でライブの合成の位置合わせを始められた時は、`registration.live`の有無によらず手のボタンを出す。
4. **範囲の端で断り、丸めない**: 手で動かした後の姿勢が、条件の`registration.envelope`の内（p_bからの差。`RegistrationComponentsFromBase`の判定）にある時だけ受け付ける。超える押下は断ってPを変えず、端の値に丸めて通す事もしない。断った時は、範囲の端である事と、設置が動いた時は校正の取り直し（#434）で直す事を画面に出す。次の4つは技術の側で決めた事（「技術の側で決めた事」の2・3・4）:
   - 見るのは姿勢の範囲（`registration.envelope`の位置・回り・傾き・高さの4成分）だけで、紙面の範囲（`surfaceEnvelope`）と層2の線は見ない。手は紙面を動かさず、紙面は手で直す前の位置のまま残る（`AGENTS.md`の"the condition's pose envelope"）。
   - 自動の推定が範囲の外のまま当てられた（`applyBeyondEnvelope`）Pからも、結果の姿勢が範囲の内に入る押下だけを受け付ける。結果が範囲の外に残る押下は、超えている成分を減らす向きでも断り、Pを変えない。断った時は、範囲の外の位置を直すのは「自動調整」のボタンか校正の取り直し（#434）である事を画面に出す。手は傾きと高さを動かさないので、傾きか高さが範囲の外のPからは、どの押下も断る。
   - 範囲とは別に、結果の写像に安い検査（決定5の補足の3と同じ`CheckRegisteredMappingCover`を、条件のprofileと継ぎ目の列、設計の定数の混ぜ幅`kSeamBlendDesign`で。混ぜ幅は条件の値ではない）を当てる。落ちる押下は断ってPを変えず、継ぎ目が重なりの外に出る事（または出力の端が覆われない事）を画面に出す。手の式が解けない（収束しない）押下も断る。
   - 受け付けるのは、ライブの合成がPで描かれている時（ライブが動いていて、使っている表がPで焼かれている時）だけ。ライブを止めている間、止める途中、セッションの始めの焼き直しが済む前、撮影の結果を当てた後の焼き直しが済む前、Pの焼き直しが落ちた後は断り、状態の行で言う（両台撮影と同じ判定。決定11）。Pの置き換えは焼き直しが通った後で（決定1）、ライブを止めている間は焼き直しが走らない（「今の作り」）ので、受け付けても描けず、画面に出ないPが撮影へ渡りうるため。撮影を頼んでから撮影の結果を当てるまでも断る（決定9）。
   - 改定案（#351）: 撮影の結果はPを変えないので、上の「撮影の結果を当てた後の焼き直しが済む前」は起きない（「ADR-0046の改定案」の節の4）。
5. **JPEGの位置の選び方**: 撮影の要求の時に、ライブの合成が描いているP（機械の`Placement()`と`Serial()`。焼き直しを待っている位置の`Wanted()`ではない）を値で写し、通し番号と条件のSHA-256と一緒に撮影へ渡す。両台撮影を受け付けるのは、ライブの合成がPで描けている時だけなので（決定11）、写したPは画面に出ていた合成の位置と同じ。撮影の推定は今までどおりp_bから原寸で行う（Pを推定の始め・事前分布・範囲の基準にしない）。段は、Pの出どころで決まる候補を順に安い検査に通し、最初に通った物にする（下の表）。

「原寸の推定が当たる」の定義（技術の側で決めた事の1）: 今の`SelectGeometryLevel`がG1かG2を選ぶ事。つまり、推定器が位置を出して状態が`verified`か`out_of_envelope`で（`Trusted()`）、推定の姿勢と紙面が範囲の内か条件の`applyBeyondEnvelope`がtrueで、そうしてできたG1かG2の候補が安い検査に通る事（「今の作り」の段の候補の作り方）。設計11.18の「確か」とコードの`Trusted()`は、このうち推定器の状態だけを言い、本ADRの「当たる」より広い。`AGENTS.md`の新しい項の"trusted estimate"は、「当たる」の意味で読む。手の行では、G1・G2の候補を同じ作り方で作って安い検査に当て、当たるかどうかを決める（JPEGには使わない）。`Trusted()`の名前と意味は変えない。改定案では、この定義を、JPEGの段を選ぶためでなく、Pとの差を測る推定を決めるためだけに使う（「ADR-0046の改定案」の節の2）。

| 撮影の前のPの出どころ | 候補の順（最初に安い検査を通った物を使う） | JPEGの写像 | 撮影の後のP |
|---|---|---|---|
| 条件の位置（`fixed-condition`）、補足の1・2に当たるP、Pを渡されない合成 | 今と同じ: G1・G2（推定が当たる時）、G3（`Trusted()`でなく、粗の段の目安がある時）、G4 | 選んだ段の写像（今と同じ） | JPEGの写像（層2を除く）、`after-capture` |
| 自動（`auto-start`・`auto-button`）、前の撮影（`after-capture`） | G1・G2（今と同じ作り方）、新しい段`confirmed`（写像はP、層2なし）、G4。G3は候補にしない | 選んだ段の写像 | JPEGの写像（層2を除く）。G1・G2・G4では`after-capture`。`confirmed`ではPそのもので、出どころも変えない |
| 手（`manual`） | `confirmed`、G4。G1・G2は候補にしない | `confirmed`ならP、G4なら条件の位置 | Pのまま（`manual`のまま。G4に下がっても動かさない） |

改定案（#351）: 位置を渡された撮影では、上の表を「ADR-0046の改定案」の節の1〜4で置き換える。出どころによらずPでJPEGを作り（条件の位置はG4だけ）、G1・G2は差を測るだけで、撮影の後のPは変えない。位置を渡されない撮影は表の1行目のまま。

手の行では、原寸の推定が当たる時、その写像（層2を除く）とPの継ぎ目での差を測って記録する（`confirmedPositionCheck`）。

3つの場面の答え（技術の側で決めた事の1・6）:

- (a) 推定器の状態が`out_of_envelope`で、条件の`applyBeyondEnvelope`がfalse: G1・G2の候補ができないので、推定は当たらない。自動のPなら`confirmed`でJPEGを作り、撮影の後もPのまま。条件の位置のPなら今と同じG4。手のPなら`confirmed`。
- (b) G1・G2の候補はあるが、安い検査に落ちる: 推定は当たらない。自動のPなら`confirmed`。`confirmed`も落ちればG4で、各段の理由を残し、撮影の後のPはG4の写像（条件の位置、`after-capture`）になる。今のコードはこの場面で、G1・G2の後にG3を作らないのでG4にする。`confirmed`が落ちると、撮影の前に見ていたライブ（P）とJPEG（条件の位置）が違うので、撮影の後の文と報告でそう言う（「保証する物としない物」の「ライブとJPEGが違う撮影」の2）。ライブの推定の結果には描く前に同じ検査を当てるので（決定2）、同じ条件ではこれが起きるのは、前の撮影がG1で、層2を除いた写像（撮影の後のP）が検査に落ちる時に限られる見込み。
- (c) 手のPが、撮影の時に安い検査に落ちる: JPEGはG4（条件の位置）で作り、撮影の後のPは手のまま（`AGENTS.md`の"a hand-set position stays"）。この場面では、撮影の後のライブ（手の位置）とJPEG（条件の位置）が違う（「ライブとJPEGが違う撮影」の1）。撮影の後の文と報告で、「手で直した位置では継ぎ目が重なりの外に出るため、JPEG は条件の位置で作りました。ライブは手で直した位置のままです」（出力の端が覆われない時は「出力の端が覆われないため」）と言う。手の押下に同じ検査を当てるので（決定4）、同じ条件（SHA-256が同じで、同じprofileを名指す）ならこの場面は起きない見込み（「今の作り」のとおり、検査は写像と条件と設計の定数だけで決まる。押下の時と撮影の時の検査が同じ答えを返す事は、試験の5で縛る）。
- 改定案（#351）: (a)は、条件の位置のPならG4、ほかのPなら`confirmed`。(b)は、推定を段に使わないのでPで作り、Pが落ちればG4。(a)(b)(c)のどれでも撮影の後のPは変えない（「ADR-0046の改定案」の節の1〜4）。

決定5の補足:

- Pが条件の位置とビットで同じ（姿勢がp_b、紙面が0）なら、出どころによらず表の1行目として扱う（`AGENTS.md`の"a position that is still the condition's own keeps the existing geometry levels"）。手で動かしてこうなったPは、押下の時に手の印を消す（決定3）。
- Pの条件のSHA-256が、撮影の時に読んだ条件と違えばPを使わず、表の1行目として扱い、使わなかった理由を記録し、撮影の後の文でも言う（「ライブとJPEGが違う撮影」の3）。
- 撮影の結果を当てる時、`serial`は、Pの9数か出どころが変わった時だけ進める。`confirmed`の時と、手の行でG4に下がった時は進めない（技術の側で決めた事の10）。
- `confirmed`の写像が安い検査（継ぎ目が重なりの内、出力が覆われる。設計11.23.4）に落ちた時はG4に下げ、理由（`seam-outside-overlap-at-level`・`output-uncovered-at-level`）を残す。撮影の後のPは、自動の行ではG4の写像（`after-capture`）、手の行では手のまま（上の(c)）。手の押下にも同じ検査を当てる（決定4）。
- 撮影の要求の時に推定が走っていたら、その結果は捨て、描いているPを渡す。焼き直しを待っている位置（推定の結果か手の押下）も捨てる（決定9）。
- 改定案（#351）: 補足の1は「Pが条件の位置なら、出どころによらずG4だけ」に、補足の3は「撮影は`serial`を進めない」に、補足の4の撮影の後のPは「どの行でもPのまま」に替わる。補足の2・5は変わらない（「ADR-0046の改定案」の節）。

6. **窓の中だけで持つ**: Pは窓（プロセス）の中の値で、ライブを止めて再開しても、撮影の後も続く。窓を閉じると捨てる。条件が変わった時は、手で直した位置も捨てる（決定10。所有者の決定6の1）。ファイルに書くのは、Pを使った合成の記録（報告とログ）だけ。条件とprofileに書くのは人が明示して保存した時だけで、段3で`manual-adjustment`か`saved-estimate`の新しい改訂として書く。自動で保存しない。学習しない。
7. **記録**: 報告をv9（`a0.uncalibrated-still-review.v9`）にし、Pの値・出どころ・通し番号・条件のSHA-256・手で入れた量・原寸の推定との差を残す（欄の案は「報告v9の差分（案）」）。ライブのログと撮影の側のログは、同じ関数で同じ17桁の書き方にする。撮影の側の行は、窓が写した値でなく、JPEGの作り手が書いた記録（読み直した報告）から書く。ログの基準と対象のカメラの欄（`reference_camera=CAM-A target_camera=CAM-B`）は、v9と同じcommitで、ライブの行と撮影の側の行の両方を書く1つの関数に足す（技術の側で決めた事の7、「ADR-0045との関係」の3）。
8. **表示と品質**: ライブの合成は目安で、「基準内」と書かない。手で直した事、ライブで決めた事は、品質の証拠にも不合格の理由にもしない。ゲートは`confirmed`の写像もほかの段と同じように測り、`assessment`の導き方は変えない。`productQualityAccepted`は常にfalse。画面と報告には、手で直した位置で作った事、ライブで決めた位置で作った事を、ゲートの結果と分けて出す。
9. **撮影の間はPを動かさない**（技術の側で決めた事の2・12）: ここでの撮影は両台撮影。撮影を頼んだ時に、走っている推定の結果と、焼き直しを待っている位置（推定の結果と手の押下）を捨て、撮影へ渡したPのままにする。待っている位置を捨てる時は、待つ写像の通し番号（`WantedSerial()`）を進めて、焼き直しの途中の働き手にその結果を捨てさせ、手の押下の入れた量の合計もPの物に戻す（技術の側で決めた事の9）。撮影を頼んでから撮影の結果を当てるまで（JPEGができなかった時は、その知らせが戻るまで）は、手の押下と「自動調整」のボタンを断り、状態の行で「撮影中は位置を動かせません。撮影が終わると動かせます」と言い、「自動調整」を押した時は「撮影中は「自動調整」を押せません。撮影が終わってから押してください」と言う。JPEGがP(n)、ライブがP(n+1)という食い違いを作らないため。焼き直しの途中の働き手は、撮影を頼んだ後でもPを置き換えうる（「今の作り」）ので、止めるのは機械の側で行う。推定の頼みそのものは、ライブを止めた時と同じく残し、JPEGができて結果を当てた時に取り消す（段1のまま）。JPEGができなかった時は、再開の時にその1回だけ続ける（所有者の決定5の3と同じ扱い）。片方だけの撮影は合成のJPEGを作らず、Pを渡さず、撮影の結果でPを変えないので、ライブを止めた時と同じ扱いにする（頼みを残し、手の押下はライブを止めている間として断る）。
10. **条件が変わった時**（所有者の決定6の1）: ライブを始める時に読んだ条件のSHA-256が、Pの持つSHA-256と違えば、Pは手の位置でも捨てて新しい条件の位置に戻し（手の印と入れた量も捨てる）、推定を1回頼む（段1の`BeginSession`のまま。新しい条件に`registration.live`が無い時は頼まない）。「アプリを閉じるまで覚える」（段1の前の決定の3）の例外。Pが手の位置だった時は、状態の行の前に「固定の合成条件が変わったので、手で直した位置を捨て、新しい条件の位置に戻しました。自動調整を 1 回行います。」を付ける（新しい条件に`registration.live`が無い時は「自動調整を 1 回行います。」を付けない）。Pが手の位置でなかった時は、この文を付けず、状態の行は推定の間の文と推定の結果の文になる。
11. **Pで描けている時だけ両台撮影を受け付ける**（所有者の決定6の3）: 両台撮影の要求は、画面に出ているライブの合成の絵を描いた表が、Pで焼いた表である時（その表の焼いた写像がPとビットで同じ時）だけ受け付ける。セッションの始めと撮影の結果を当てた後の焼き直しの途中と、Pの焼き直しが落ちた後は、断って撮影を始めず、Pも`serial`も変えず、状態の行で「ライブの合成がまだ確定した位置で描けていないので、撮影できません。少し待ってからもう一度押してください」と言う。Pの焼き直しが落ちたまま（同じ写像は焼き直さない。「今の作り」）の時は、「ライブの合成がまだ確定した位置で描けていないので、撮影できません。「自動調整」を押すか、ライブを止めて再開してください」と案内する。「自動調整」の推定が位置を出せば待つ写像が変わり、ライブを始め直せば基準の表が置き直されるので、どちらでも焼き直しがもう一度試される。
   - 所有者の決定6の3の「描き直しの途中」は、Pが変わった後か表が置き直された後に、Pで表を焼いている間と読む（技術の側で決めた事の14）。手の押下か推定の結果が焼き直しを待っている間は、ライブはまだ前のPで描けているので受け付け、待っている位置は捨てる（決定9）。
   - 条件のためにライブの合成に絵が無い時（今の作りで撮影を止めない場面。`RequestCapture`の`no_picture_by_condition`）は、今のまま受け付け、Pを渡さない（表の1行目。描いている位置が無い）。
   - この決定により、撮影の要求の時に画面に出ていたPと、JPEGに渡すPが同じと言える（保証1、不変条件2）。手の押下も同じ判定で断る（決定4）。
   - 改定案（#351）: 撮影の結果はPを変えないので、上の「撮影の結果を当てた後の焼き直しの途中」は起きない（「ADR-0046の改定案」の節の4）。

#### 報告v9の差分（案）

- `schema`は`a0.uncalibrated-still-review.v9`。ほかの欄はv8と同じ名前・型・並び。v8の読み手は残し、v8の報告を今までどおり読む。
- `fixedCompositeRegistration.confirmedPosition`（`geometryLevel`の前）: nullか`{referenceCamera, targetCamera, serial, source, baseSource, conditionSha256, pose{rxDeg, ryDeg, rzDeg, txMm, tyMm, tzPercent}, surface{h0Mm, slopeX, slopeY}, manualEntered}`。`referenceCamera`は`CAM-A`、`targetCamera`は`CAM-B`。`baseSource`は出どころが`manual`の時だけ符号で、ほかはnull。`manualEntered`は`{seamDxPx, seamDyPx, rotationDeg}`かnull。窓から位置を渡されなかった合成（校正の取り直しの見本の合成など）はnull。
- `fixedCompositeRegistration.confirmedPositionCheck`: nullか`{used, seamDifferencePx}`。`used`は`confirmed`の段で作ったか。`seamDifferencePx`は、原寸の推定が当たる時（決定5の定義）のその写像（層2を除く）とPの、継ぎ目での差の最大（出力px）で、当たらない時はnull。測り方は1つの関数にし、画面の文に出す数と同じ値にする。
- `geometryLevel.level`に`confirmed`を足す。読み手は、写像の姿勢と紙面が`confirmedPosition`とビットで同じで、`parallax`がnullである事を確かめる。`applied.pose`はtrue。`beyondEnvelopeApplied`（派生値）は、`confirmed`ではPの成分（p_bからの差）と紙面で見る。`camera-*`と`surface-*`の警告も、`confirmed`ではPの成分から導く（G1・G2の推定の成分と同じ導き方）。`confirmed`の段で、原寸の推定が確か（`Trusted()`）で、推定の姿勢の成分か紙面が線を超えた時は、別に`unverified`の警告を1つ出す（符号は`estimate-beyond-envelope`、`interpretations`に超えた成分の`camera-*`の符号と、推定した紙面が範囲の外なら`surface-height`・`surface-tilt`、`remedy`は`check-camera-mount`）。`unverified`なので`assessment`は`not-judged`になり、ゲートが通っても`within-criteria`にならない。JPEGはPで作る（所有者の決定7の2、技術の側で決めた事の13）。
- 警告の符号に`position-by-hand`（notice、`remedy`は`none`）と`position-from-live`（notice、`none`）を足す。成分の符号は`confirmed-position`。量の無い符号として書く。
- 新しい欄の名前に`placement`を使わない。v8の`gate.placement`（大域的な配置の確かめ方）と、警告の`placement-unverified`・`placement-mismatch`が別の意味で使っている。コードの識別子（`LivePlacement*`）とログの行の名前（`C live_placement`）は変えない。

### 技術の側で決めた事（所有者の決定の趣旨に合わせた）

2026-11-19に、承認された`AGENTS.md`の文と本ADRの決定が1つの答えになるように、技術の側で決めた。所有者の決定（「ADR-0046の所有者の要件と決定」）ではない。所有者が違う形を選んだ時は、本ADRを改める。同じ日に所有者が決めた物（条件が変わった時に手の位置を捨てる事、合計が0に戻った時の扱い）は、所有者の決定6の1・2に移し、この表から外した（前の7と、前の5の一部）。前の8は7にした。8〜15は再レビューの後に足した。

| # | 決めた事 | 理由 | 合わせた所有者の決定と`AGENTS.md`の文 |
|---|---|---|---|
| 1 | 「原寸の推定が当たる」を、`SelectGeometryLevel`がG1かG2を選ぶ事と定め、出どころごとの候補の順を決めた（決定5） | `Trusted()`の意味で読むと、範囲の外で`applyBeyondEnvelope`がfalseの撮影と、G1・G2が安い検査に落ちる撮影で、JPEGが今のコードのままG4になり、ライブで見ていた位置と違うJPEGができる | 段1の前の決定の2。"when the estimate is not trusted, or the position was set by hand, it uses the confirmed position" |
| 2 | 両台撮影を頼んでから結果を当てるまで、手の押下と「自動調整」のボタンを断り、走っている推定と焼き直しを待っている位置を捨てる（決定9） | JPEGがP(n)、ライブがP(n+1)になるのを防ぐ。今の作りでは、焼き直しの途中の働き手が、撮影を頼んだ後にPを置き換えうる | 受入の条件（ライブとJPEGが食い違わない）。"Every pair composite records the confirmed position it was given" |
| 3 | 手の押下で、残していた自動の頼みも取り消す。ライブがPを描いていない間の手の押下は断る（決定3・4） | 手で直した後に、前に頼んだ推定が手の位置を上書きしない。ライブを止めている間は焼き直しが走らず、手の位置を描けない | 段1の前の決定の1。所有者の決定5の3（所有者に示した推しの文に「その間に手で動かせば、その推定は捨てる」がある。「所有者に確かめる事」の2） |
| 4 | 手の押下に安い検査を当てて断る。範囲の外のPからは、結果が範囲の内に入る押下だけを受け付ける。見るのは姿勢の範囲だけ（決定4） | 撮影の時に手の位置が検査に落ちてJPEGが条件の位置になる場面（決定5の(c)）を、押下の時に防ぐ。範囲の外に残る押下を通すと、範囲の外の手の位置ができる | 所有者の決定5の1（決定4の承認）。"only while the result stays inside the condition's pose envelope … a step past the envelope is refused, never clamped into success" |
| 5 | 入れた量の合計が0の時は、解かずに手で直す前の位置そのものを返す。合計が0でないのに結果が条件の位置とビットで同じになったPは、出どころを`fixed-condition`にして手の印を消し、表の1行目にする（決定3） | 所有者の決定6の2の「手で直す前の状態に戻す」を、式の丸めによらずビットで決める。条件の位置と同じPに手の印を残すと、表の1行目と"a hand-set position stays"が食い違う | 所有者の決定6の2。"a position that is still the condition's own keeps the existing geometry levels"、"a hand-set position stays" |
| 6 | 撮影の時に手の位置が安い検査に落ちたら、JPEGはG4、Pは手のまま、そう文で言う（決定5の(c)） | 手の位置を自動で動かさない。ライブとJPEGが違う事を隠さない | 段1の前の決定の1。"a hand-set position stays" |
| 7 | ログの基準と対象のカメラの欄を、v9と同じcommitで、両方の行を書く1つの関数に足す（決定7） | 撮影の側の行は、段2で読み直した報告v9から新しく書く行で、v9の`confirmedPosition`は`referenceCamera`・`targetCamera`を持つ。同じ欄が無ければログと報告を突き合わせられない | 受入の条件（値と出どころを同じ書き方で残す）。"written with the same numbers as the live log" |
| 8 | ライブの推定の結果にも、描く前に手の押下と同じ安い検査を当て、落ちれば決まらなかった扱いにする（決定2） | 検査を通さずに受け付けると、撮影の時に`confirmed`が落ちてG4になり、撮影の前に見ていたライブとJPEGが違う（決定5の(b)）。手の押下と同じく、描く前に防ぐ | 要件1（その映像はJPEGと同じ）。段1の前の決定の2 |
| 9 | 手の押下を描く前に次の押下が来た時は受け付け、待っている位置を、合計から解き直した物に置き換える。待っている位置を捨てた時は、入れた量の合計もPの物に戻す（決定3・9） | 続けて押した時に断ると押下が抜ける。合計を戻さないと、記録の`manualEntered`とPの写像が合わない | 不変条件12（合計を1回で解く） |
| 10 | 撮影の結果を当てる時、Pの9数か出どころが変わった時だけ`serial`を進める（決定5の補足） | `serial`はPの変化の数。値が同じPで進めると、報告の`serial`と撮影の後のライブの`serial`が同じPで食い違う | 不変条件1。"a change counter (`serial`)" |
| 11 | ライブを始めた時（再開を含む）は、残した頼みの推定より先にPで表を焼く。焼き直しが落ちても、残した頼みの推定は走らせる（決定2） | 今の`RunPass`は推定を先に走らせる（「今の作り」）。Pを焼く前に推定が走ると、その間は手の押下を断るので（決定4）、所有者に示した「その間に手で動かせば、その推定は捨てる」が成り立たない。焼き直しが落ちたまま推定も走らないと、頼みが残り続けて「自動調整」のボタンも断られる | 所有者の決定5の3（所有者に示した推しの文。「所有者に確かめる事」の2）。所有者の決定6の3の案内 |
| 12 | 決定9の撮影は両台撮影だけ。片方だけの撮影は、ライブを止めた時と同じ扱いにする（決定9） | 片方だけの撮影は合成のJPEGを作らずPを渡さず、撮影の結果でPを変えない。凍結する物が無い | "Every pair composite records the confirmed position it was given" |
| 13 | `confirmed`の段の`camera-*`・`surface-*`はPの成分から導き、原寸の推定が確かでその姿勢の成分か紙面が線を超えた時は、別に`unverified`の警告を1つ出す（報告v9の差分）。判定は`not-judged`になる | Pの成分だけから導くと、場面(a)（推定は確かだが範囲の外）で、設置が動いたかもしれない合図が警告から消える。`notice`にすると、写真が言う設置の動きと、ライブで決めた位置で作ったJPEGの食い違いを「基準内」と言いうる | 所有者の決定7の2。決定8（ゲートの結果と分けて出す）。ADR-0037の決定5（設置が変われば校正をやり直す） |
| 14 | 所有者の決定6の3の「まだ描けていない間」を、画面に出ている絵を描いた表の焼いた写像がPとビットで同じでない間と読む。待っている位置の焼き直しの間は受け付け、待っている位置を捨てる（決定11） | 待っている位置はまだ確定していない。その間もライブは前のPで描けていて、渡すPは画面のPと同じ。判定を`CurrentPlan()`の今の値でなく画面に出ている絵の表で行えば、表が替わった直後の1枚でも食い違わない | 所有者の決定6の3。決定9 |
| 15 | 入れた量は最小の刻み（1 px・0.05°。#471で4 pxから改めた、ADR-0052）の整数の数で持ち、合計と「ちょうど0」の判定をその数で行う。式と記録に渡す量は、その数から1回で作る（決定3） | 倍精度で足し引きすると、0.2°＋0.05°−0.2°−0.05°が0にならない（−1.39e-17。2026-11-19にPythonの倍精度で`0.2+0.05-0.2-0.05`を計算した）。押した順で「ちょうど0」かが変わる。1 pxの刻みを足す時は、最小の刻みを1 pxにする | 所有者の決定6の2（ちょうど0）。所有者の決定5の4（刻み） |
| 16 | 入れた量の合計が0に戻る押下は、決定4の「押下」に数えない。手で直す前の位置が範囲の外の自動の位置でも、その位置に戻す（所有者の決定7の1） | 戻る先は手で直す前に描いていた位置そのもので、手で動かして範囲の外へ出る押下ではない。範囲の端で断る決まりは、後者のためにある。合計が0の押下を断ると、範囲の外の自動の位置から動かした後で元に戻れなくなる | 所有者の決定7の1・6の2。`AGENTS.md`の"a step past the envelope is refused, never clamped into success"（決定4の読み方） |
| 17 | `confirmed`でも、ゲートの広い探索の診断（`wide_search`）をG3・G4と同じに走らせる（書式の文書4.13.3） | `confirmed`は推定が裏に付かない段で、G3・G4と同じく推定の帯を使わない | 決定8（ゲートは`confirmed`の写像もほかの段と同じように測る） |

### 保証する物としない物

縮尺の数は今のコードから出す。ライブの合成の格子の比sは、ライブの枠の幅wを撮影の幅7360（`kD810SensorWidthPixels`、`src/m2/include/a0/m2/optical_planner.hpp` 9行）で割った値で（`src/phase0/include/a0/phase0/experimental/fixed_composite_preview.hpp` 320〜323行の`PlanLensAwarePreview`）、格子のピッチは出力のピッチの1/s（同222行の`MakeFixedPreviewGrid`）。したがってライブの合成の1画素は、出力の7360/w画素に当たる。ライブの枠の幅を640とすると（ライブの縮小の長辺の上限。`docs/M2_AUTO_OVERLAP.md`のF7と`docs/M2_SEAM_QUALITY_GATE.md`が使う値。縮小の前の枠の画素数は#309で測っておらず、縮小の後の幅が640になるかは※仮定）、11.5 pxで、180 dpiの出力では図面の上の約1.6 mm。本ADRの11.5と、それから出した数（約6 px、0.09画素、0.35画素）は、この仮定による。

| # | 保証する事 | 大きさ | 確かめ方（「一致の試験の計画」の番号） |
|---|---|---|---|
| 保証1 | 両台撮影の要求の時にライブの合成が描いているP、JPEGに渡したP、JPEGが`confirmed`で当てた写像は同じ値。両台撮影を受け付けるのはライブの合成がPで描けている時だけなので（決定11）、描いているPはPそのもの | 9数がビットで一致（-0と+0は同じと数える） | 1・3・4・10・11 |
| 保証2 | 同じPから作るライブの写像は、JPEGの写像をsで縮めた物 | 1e-6ライブ画素以内 | 既存の`SameConventionAsTheJpeg`に手の位置を足す（1） |
| 保証3 | 撮影の後、ライブの合成はJPEGと同じ写像で描く | `confirmed`では層2の違いも無い。G1では層2だけが違い、その最大を記録の値で出す（段1のまま） | 3・6 |
| 保証4 | 手で入れた量が、ライブとJPEGに同じだけ効く | 式の上で、継ぎ目の列の中央の行の変位が入れたdx・dyと1e-6 px以内 | 5 |
| 保証5 | 位置の値と出どころが、ライブのログとJPEGの報告で同じ書き方 | 同じ関数が書いた17桁の文字列が一致 | 4 |

保証しない事:

- **見た目の細かさ**: ライブの合成の1画素は出力の11.5 px。継ぎ目のずれが目で分かるのをライブで0.5画素とすると（※経験則）、ライブで合って見えてもJPEGでは約6 px（0.5 × 11.5）までずれうる（※推定）。ゲートの線（出力1 px）はライブの0.09画素で、ライブでは見えない。1 pxの精度を言えるのは原寸のゲートだけ。手の刻みの4 pxはライブの約0.35画素で、押してもライブではほとんど動いて見えない。
- **ライブの推定の精度**: ライブの解像度で推定したPは、原寸の推定より粗い（不確かさがライブの画素で出るので、出力の画素では約11.5倍になる）。`confirmed`の段は、その粗さのままJPEGに入る。そのずれは報告とゲートが測って出す。
- **ライブの枠と撮影画像の対応S**（#309）: 実機で測った。値は公開のリポジトリに置かない（ADR-0036 決定1の2の追記）。値の無いbuildは名目の`S`のままで、※未検証。Sが外れていれば、ライブで推定したPにも、ライブを見て手で直したPにも、その分が入る。
- **時刻の違い**: 推定に使うCAM-AとCAM-Bのライブの2枚は同時ではない。最後のライブの枠からシャッターまでの間に紙や台が動いた分は、Pに入らない。
- **紙を替えた時**: Pは前の紙の紙面を持ったままで、ボタンを押すまで新しい紙には合わない（画面で押すように案内する）。
- **ライブとJPEGが違う撮影**: 次の3つの場面では、撮影の前に見ていたライブか、撮影の後のライブが、JPEGと違い、保証1・3の外になる。どれも撮影の後の文と報告で言う（撮影の側の文は`ConfirmedPositionText`）。
  1. 手のPが、撮影の時に安い検査に落ちる（決定5の(c)）: JPEGは条件の位置（G4）、撮影の後のライブは手の位置。文は「手で直した位置では継ぎ目が重なりの外に出るため、JPEG は条件の位置で作りました。ライブは手で直した位置のままです」（出力の端が覆われない時は「出力の端が覆われないため」、段の理由が無い時は「安い検査に通らないため」）。ライブの状態の行は、記録の理由を持たないので両方を言い、「手で直した位置では継ぎ目が重なりの外に出るか出力の端が覆われないため、JPEG は条件の位置で作りました。ライブは手で直した位置のままです」と言う。
  2. 自動の行のPで、原寸の推定が当たらず、`confirmed`も安い検査に落ちる（決定5の(b)）: JPEGと撮影の後のライブは条件の位置（G4）で、撮影の前に見ていたライブ（P）と違う。文は「撮影の後の自動調整では位置を決められず、ライブで決めた位置では継ぎ目が重なりの外に出るため、JPEG は条件の位置で作りました。ライブも条件の位置にしました」（理由の部分は1と同じ替え方）。
  3. 撮影の時に読み直した条件のファイルのSHA-256が、Pの物と違う（決定5の補足の2）: Pは使わず、JPEGは新しい条件の段で作る。撮影の結果はライブに当てられず（`ApplyCapture`が別の条件を断る）、次にライブを始めた時に、Pは新しい条件の位置に戻り、自動調整を1回行う（決定10）。文は「撮影の前に固定の合成条件が変わったので、ライブの位置を使わずに、新しい条件で JPEG を作りました。ライブは新しい条件の位置に戻し、自動調整を 1 回行います」（手で直した位置だった時は、2文目が「手で直した位置を捨て、ライブは新しい条件の位置に戻し、自動調整を 1 回行います」）。
  - 1と2は、手の押下とライブの推定の結果に、描く前に同じ安い検査を当てるので（決定2・4）、同じ条件では起きない見込み（押下の時と撮影の時の検査が同じ答えを返す事は、試験の5で縛る）。2が残るのは、前の撮影がG1で、層2を除いた写像（撮影の後のP）が検査に落ちる時。3は、ライブを始めた後に条件のファイルが変わった時だけ起きる。G1の層2の違いは保証3のとおりで、この3つには数えない。
- **ライブの表がまだPで焼かれていない間**: セッションの始めと撮影の結果を当てた後の焼き直しが済む前と、Pの焼き直しが落ちた後は、ライブが描いている物（基準の表か前の表）とPが違う。この間は両台撮影と手の押下を断るので（決定11・4）、この違いはJPEGに入らない。画面のライブがPと違うのは、この間だけ。

### 一致の試験の計画

どれもカメラを使わない。期待値は試験の側の式か別の経路の出力から作り、確かめる関数そのものを呼んで期待値を作らない。

| # | 固定する事 | 置き場所（※案） | 落ちるべき変異 |
|---|---|---|---|
| 1 | 手の押下でPが変わり、ライブの合成のCAM-Bの表が、その写像（`RegisteredDocumentOutputToCamera`をsで縮めた物）と1e-6ライブ画素以内で一致する。`SameConventionAsTheJpeg`の写像の組に手の位置を足す | `preview_live_registration_runtime_contracts`、`preview_fixed_composite_v3_contracts` | 手の押下で焼き直さない |
| 2 | Pが勝手に動かない: 偽の時計でフレームと時刻を流しても、頼んだ推定の結果・手の押下・撮影の結果・条件の変化のほかでは`serial`が変わらない。推定は頼んだ回数だけ走る。推定の途中の手の押下は、その推定の結果を捨てる。押下の確かめの間に推定の結果が届き、描かれるのを待っていても、押下は受け付けられてその結果を捨てる（Pか、描かれるのを待つ手の位置が変わった時だけ、押下は古い扱いで断られる）。推定の途中でライブを止めると、その推定の位置は安い検査に当てられず、描かれず、頼みが残る。手の押下は、残していた頼み（頼んだだけでまだ走っていない物と、走っている物）を取り消し、その後に推定が走らない（`counters.jobs`が増えない）。推定の途中でライブを止めて頼みを残し、再開の後、推定が始まる前に手で押すと、その頼みは取り消され、推定は走らず、Pは手の位置のまま。再開の時は、残した頼みの推定より先にPで表が焼かれ（焼き直しの行が推定の行より先）、その推定の途中に手で押すと、推定の結果は捨てられ、頼みも取り消される。偽の焼き直しで落とした時も、残した頼みの推定は走る。ライブの推定の結果のうち安い検査に落ちる物（試験の側の検査の関数で落とす）は、決まらなかった扱いで、Pと`serial`が変わらず、理由が残る。ライブを止めている間と、セッションの始めの焼き直しの前と、Pの焼き直しが落ちた後の手の押下は断られ、Pと`serial`が変わらない。手の押下を描く前の次の押下は受け付けられ、待っている位置が置き換わり、描いた後のPは2つの押下の合計から解いた物とビットで同じ | `preview_live_placement_contracts`（偽の推定器）、`preview_live_registration_runtime_contracts` | 推定の結果で手の位置を上書きする。手の押下の後も頼みを残す。止めている間の押下を受け付ける。再開の時に推定を先に走らせる。安い検査に落ちる推定の結果を描く |
| 3 | JPEGの段: 決定5の表の3行、補足の4つ、場面(a)(b)(c)。(a) 状態が`out_of_envelope`で`applyBeyondEnvelope`がfalseの推定で、自動のPは`confirmed`、条件の位置のPはG4。(b) G1・G2の候補を安い検査で落とすと（試験の側の検査の関数で落とす）、自動のPは`confirmed`、`confirmed`も落とすとG4で、撮影の後のPはG4の写像（`after-capture`）。(c) 手のPで`confirmed`を落とすとG4で、撮影の後のPは手のまま（出どころ`manual`、9数がビットで同じ）。`confirmed`の撮影と、手の行でG4に下がった撮影の後は`serial`が撮影の前と同じで、G1・G2と自動の行のG4の後は1つ進む。撮影の時に読み直した条件のSHA-256がPの物と違うと、Pは使われず（`confirmedPositionCheck.used`がfalse）、使わなかった理由が残る。`confirmed`の写像がPとビットで同じ。手の時は、原寸の推定が当たっても写像がPのまま。Pが条件の位置の時、合成の画素のバイトがPを渡さない時と同じ。Pが条件の位置でない時も、原寸の推定の結果（`registration`）がPを渡さない時とビットで同じ（Pが推定に入らない事）。条件の位置でないPの`confirmed`の合成の画素が、同じPを別の経路（試験の中で`RegisteredDocumentMappedFixedSeamInput`と`RenderMappedFixedSeam`を原画像2枚に直接当てる）で描いた画素とバイトで同じ | `m2_capture_registration_contracts`（既存のG3・G4の合成の場面を使う）、`still_review_condition_v3_contracts`、`preview_live_placement_contracts`（撮影の後のP） | Pを推定の始めにする。原寸の推定で手の位置を上書きする。(a)(b)でG4にする。(c)でPを条件の位置にする。`confirmed`で層2を当てる |
| 4 | ログと報告: 偽の撮影（`pair_capture_backend`）で撮り、ライブの行`C live_placement …`と、読み直した報告v9から書いた撮影の側の行の`serial`・`source`・基準と対象のカメラ・9数の文字列が一致する。報告のJSONの数を読み直すと、渡したPとビットで同じ | `preview_pair_v3_ui_contracts` | 数の書き方を片方だけ変える。撮影の側の行を窓の写しから書く |
| 5 | 手の式と押下の検査: 紙面のあるPで、継ぎ目の列の中央の行の変位が入れたdx・dyと1e-6 px以内。紙面が0の時は今の`SolveManualChange`と同じ値。押した順を変えても同じ値。合計が0の時は手で直す前の位置とビットで同じ。範囲のちょうど端は受け付け、越える押下は断ってPを変えない（丸めない）。範囲の外のPから、結果が範囲の内に入る押下は受け付け、結果が範囲の外に残る押下は（超えている成分を減らす向きでも）断ってPと`serial`を変えない。傾きか高さが範囲の外のPからは、どの押下も断る。紙面が紙面の範囲の外でも、姿勢が範囲の内なら受け付ける（見るのは姿勢の範囲だけ）。安い検査に落ちる押下と、式が解けない押下は断る。同じ条件で、押下の時の検査（`CheckHandStep`）、ライブの推定の結果の検査、撮影の時の検査（`RegisteredMappingCoverOnThreads`）が、境の近くの写像（ちょうど通る物と1刻み先で落ちる物を、継ぎ目が重なりの外に出る向きと出力の端が覆われない向きの両方で）に同じ答えを返す。3つとも同じ1つの関数`CheckRegisteredMappingCover`を呼び、その答えは、原寸（`kD810SensorWidthPixels`×`kD810SensorHeightPixels`）の枠を確保して数えた前の作りの答えと同じで、走査のスレッドの数によらない | 新しい純粋な部品の試験（m2）、`preview_live_placement_contracts`、3つの検査の一致は`pair_review_cover_check_contracts`、枠の版と大きさだけの版の一致は`m2_seam_blend_mapped_contracts` | 範囲で断らない。端に丸める。範囲の外のPで、範囲の外に残る押下を通す。紙面の範囲で断る。撮影の時の検査だけを変える |
| 6 | 画面の流れ: 開始 → 確定 → 手の押下 → 撮影 → 撮影の後もPが手のまま、文が「手で直した位置でJPEGを作りました（自動で測ると継ぎ目で最大N px違います）」の形。ボタンを押して推定が通ると手の印が消える。条件の位置からと自動の位置（`auto-button`）から、それぞれ+12 pxの後に−12 pxを押すと（0.2°と0.05°を混ぜて押して戻した時も）、Pが手で直す前の位置とビットで同じになり、出どころが手で直す前の物に戻り、手の印が消え、状態の行がそう言う。自動の位置から戻した時は、次の撮影の後に自動が位置を決める（表の2行目）。刻み: 1回の押下で増える最小の刻みの数が、12 pxは3、4 pxは1、0.2°は4、0.05°は1で、刻みはこの4つのほかに無い。`manualEntered`は、その数から作った値とビットで同じ。撮影の後の文が、手のPがG4に下がった時、自動のPがG4に下がった時、撮影の前に条件が変わった時に、保証しない事の「ライブとJPEGが違う撮影」の文の形になる。手のボタンが窓の幅1000・1024・1056・1400・1920で外へはみ出さず、ほかのボタンと重ならない | `preview_live_c_ui_contracts`、`preview_pair_v3_ui_contracts`、既存の`CheckButtonLayouts`、`preview_live_placement_contracts`（刻みと0に戻る場面） | 撮影の後にPを推定の写像にする。0に戻ったPに手の印を残す。手で直す前が自動の時に手の位置のままにする。刻みの値を変える。入れた量を浮動小数で足し引きする |
| 7 | 条件のSHA-256が変わると、Pは手の位置でも条件の位置に戻り、手の印と入れた量が消え、推定を1回頼み、状態の行が手の位置を捨てた事を言う（所有者の決定6の1）。別の条件のPは、JPEGにもライブにも使わない。撮影の時に読み直した条件が変わっていた時は、撮影の結果がライブに当てられず、次にライブを始めた時にPが新しい条件の位置に戻る | `preview_live_placement_contracts`、`m2_capture_registration_contracts`、`preview_live_c_ui_contracts`（文） | 条件の変化でPや手の印を持ち越す |
| 8 | 書式: v9の読み手が厳格（未知の欄・欠けた欄、`confirmed`の写像が`confirmedPosition`と違う、知らない符号を拒否）。v8の読み手が今のv8を前と同じに読み、既存の試験が試験のコードを変えずに通る。v9の文字列は`tests/registration_fixtures.hpp`の関数で作る | `m2_capture_registration_contracts`ほか、v8を読む既存の試験 | 読み手が`confirmed`の写像を確かめない |
| 9 | 変わらない物: 条件が無い時・v1・v2のライブの合成。未校正のライブの合成のボタン300〜304の働き | `preview_fixed_c_ui_contracts`ほか既存の試験 | |
| 10 | 撮影の要求の時のP: 焼き直しの途中（推定の結果か手の押下が描かれるのを待っている間）と推定の途中に撮影を頼み、報告v9の`confirmedPosition.serial`と9数が、頼んだ時に描いていたP（`Placement()`・`Serial()`）と一致し、`Wanted()`の値でない。走っていた推定の結果と、待っていた位置は捨てられ、撮影の後のPに入らない。機械の試験で、待っていた位置の`Committed()`を撮影の要求の後に呼んでも、Pが変わらない。撮影を頼んでから結果を当てるまでの手の押下と「自動調整」のボタンは断られ、Pも`serial`も変わらず、状態の行がそう言う。待っている位置を捨てる時に`WantedSerial()`が進む。待っていた手の押下を捨てた時、報告の`manualEntered`・`baseSource`と、撮影の後のライブの入れた量が、Pの物（捨てた押下を含まない）と同じ。片方だけの撮影では、残した頼みが再開の後に1回だけ走る | `preview_live_placement_contracts`（機械）、`preview_pair_v3_ui_contracts`（偽の撮影の画面） | 撮影へ`Wanted()`を渡す。撮影の要求で待っている位置を捨てない。撮影の途中の手の押下を受け付ける。捨てた押下の量を報告に残す |
| 11 | Pで描けていない間の両台撮影: セッションの始めの焼き直しの前、撮影の結果を当てた後の焼き直しの前、Pの焼き直しが落ちた後（焼き直しは、表を焼けない位置を当てて落とす）に両台撮影を頼むと断られ、撮影は始まらず（偽の撮影の呼ばれた数が増えない）、Pも`serial`も変わらず、状態の行がそう言う。焼き直しが落ちたままの時は、状態の行が「自動調整」とライブの再開を案内する。「自動調整」の推定の結果が描かれた後と、ライブを再開してPが描かれた後は受け付ける。判定は画面に出ている絵を描いた表で行い、表が替わった直後でも、渡したPは画面のPと同じ。条件のためにライブの合成に絵が無い時は今のまま受け付け、`confirmedPosition`がnull | `preview_pair_v3_ui_contracts`（偽の撮影）、`preview_live_registration_runtime_contracts`（描けているかの判定） | 描けていない間の撮影を受け付ける。`CurrentPlan()`の今の値で判定する。案内を出さない |

### 理由

1. 所有者の要件（手で直した分をJPEGに同じだけ効かせる、ライブとJPEGを食い違わせない）は、ライブとJPEGが同じ1つの値を使わなければ守れない。値を1つにすれば、一致を9数のビットの比較として試験に固定できる。
2. 原寸の推定が当たる時（決定5の定義）はそれを使う。原寸の推定はライブの約11.5倍細かい画素で測るので（縮尺の比）、自動の位置しか無い撮影でJPEGの精度を落とさない。撮影の後はライブもその写像に移るので、撮影の後の「同じ」は保たれる（段1）。改定案で改める（「ADR-0046の改定案」の節の表）。
3. 原寸の推定が決まらない撮影で条件の位置（G4）や目安（G3）に落ちると、ライブで見ていた位置と違うJPEGができる。ライブで確定していた位置を使えば、ライブで見た物とJPEGが同じになる（所有者の決定2）。
4. 手で直すのは、自動が決まらない場面（繰り返し模様、無地）がほとんどで、そこでは原寸の推定も決まらない事が多い（※推定）。手の位置を原寸の推定で上書きしなくても失う物は小さく、所有者が嫌った「手で直しても勝手にまた自動が効く」を避けられる（所有者の決定1）。差は数で出す。
5. 範囲と推定の基準をいつも条件のp_bに置けば、Pが撮影やボタンのたびに変わっても基準が歩かない。これが「自動で学習しない」の守りになる。
6. 窓の中だけで持ち、保存を人の明示にすれば、条件とprofileの改訂の決まり（ADR-0037の不変条件3、設計11.19.4の改訂の列）を変えずに済む。

### 退ける案

| 案 | 退ける理由 |
|---|---|
| 裏の追従を残す（段1の前の形） | 所有者が嫌った「手で直しても勝手にまた自動が効く」の元。静かな場面でも揺れ、推定と焼き直しがCPUを使う |
| ライブのPをいつもJPEGに使い、原寸の推定は確かめだけにする | 自動の位置しか無い撮影でも、JPEGの継ぎ目の精度がライブの解像度まで落ちる。所有者の「シャッター後は自動調整が1回入る」とも合わない。改定案で採る（所有者の要件と決定の8）。この欠点は残り、推定との差を数で出す |
| 今のまま、JPEGをp_bから独立に作る | 手で直した分がJPEGに効かない（所有者の2026-11-19の指示）。撮影の前のライブとJPEGが別の値になる |
| 手で直した後も、原寸の推定が当たるならJPEGをその推定で作り、「手の位置に戻す」ボタンを置く | 所有者の決定1 |
| 範囲の外のPから、超えている成分を増やさない押下だけを通す（前の※案） | `AGENTS.md`の"only while the result stays inside the condition's pose envelope"と合わない。範囲の外の手の位置ができる |
| 撮影の途中も手の押下を受け付け、撮影の結果を当てる時に`serial`を照合して食い違いを言う | 食い違いを作ってから言う形になる。断れば作らない（決定9） |
| 手の位置が撮影の時に安い検査に落ちたら、撮影の後のPをG4の写像にする | 手で直した位置が自動で動く（段1の前の決定の1、`AGENTS.md`の"a hand-set position stays"） |
| 条件が変わっても手の位置を持ち越す | Pは条件のp_bとprofileに結び付いた値で、別の条件では別の位置になる（不変条件11）。所有者の決定6の1 |
| 手で直す前が条件の位置でない時は、合計が0に戻っても手の位置のままにする（前の案） | 所有者の決定6の2（手で直す前の出どころによらず「手で直していない」に戻す） |
| Pで描けていない間の両台撮影も受け付け、描いている表の写像か`Wanted()`を渡す | 描いている表の写像は、出どころと`serial`を持つ確定した位置Pではなく、`Wanted()`は画面に出ていない。どちらを渡しても、画面か記録のどちらかと合わない。所有者の決定6の3 |
| 手の押下を描く前の次の押下を断る | 続けて押した押下が抜け、押した回数と動いた量が合わない（技術の側で決めた事の9） |
| 手の値を範囲の端に丸めて通す | `AGENTS.md` 39行（`clamp an over-limit result into success`の禁止）、ADR-0037の不変条件7 |
| 範囲の外の手の値も、警告つきで当てる（推定の`applyBeyondEnvelope`と同じ扱い） | 範囲の外の手直しの改訂は、撮影とライブの合成の読み手が使わない（設計11.29のN1、所有者の決定）。窓の中でだけ通すと、保存した時と使った時で扱いが変わる。範囲の外が要るのは設置が動いた時で、その直し方は校正の取り直し（#434） |
| 窓を閉じる時にPを条件やprofileに書く。Pを次の推定の基準にする | 自動の学習に当たる（`AGENTS.md` 39行、ADR-0037の不変条件2・3）。所有者の決定3（残す時は保存の操作） |
| Pを撮影の推定の始めにする | 収束は速くなる見込み（※推定）だが、ライブの値が原寸の推定に入り、Pの誤りが推定に移る。決まりの変更も広がる |
| 層2もライブの合成に描く | ライブの解像度では層2の点が足りない。ライブの写像の作り手（`LiveDocumentHomography`）は層2を受け付けない |
| 手の押下ごとに前の値へ足し込む | 押した順で値が変わりうる。段3で保存した改訂の値と、使った値がずれる |
| 段2を報告v8のまま、符号を足すだけで済ます（書式の決まり8の例外） | 例外は既にある欄だけを使う変更に限る。出どころ・通し番号・手で入れた量には新しい欄が要る |
| 新しい欄の名前を`placement`にする | v8の`gate.placement`と警告の`placement-*`が別の意味で使っている |
| 手の量をライブの画素で持つ | ライブの枠の大きさで値の意味が変わる。`manual-adjustment`（出力px）にそのまま保存できない |

### 守る不変条件

1. Pが変わるのは、頼んだ推定の結果、手の押下、撮影の結果、条件のSHA-256の変化の4つだけ。時刻とフレームの内容では変わらない（改定案: 撮影の結果を除いた3つ。「ADR-0046の改定案」の節の4）。
2. ライブの合成のCAM-Bの表の写像はP。ただし、セッションの始めと撮影の結果を当てた後は表を焼き終えるまで、Pの焼き直しが落ちた後は次に焼けるまで、Pで描けていない。Pの置き換え（推定の結果と手の押下）は焼き直しが通った後。両台撮影と手の押下を受け付けるのは、画面に出ている合成の絵がPで焼いた表で描かれている時だけ（決定11・4）。JPEGに渡すPは、撮影の要求の時に描いていたP（機械の`Placement()`と`Serial()`。`Wanted()`ではない。`serial`で照合する）で、画面に出ていた合成の位置と同じ。
3. 推定の始め・事前分布・ゲージ・範囲の基準は、条件のp_b。Pにしない。
4. ライブの推定が決まらない時（安い検査に落ちた時を含む）はPを保つ。条件の位置に戻さず、再試行しない。撮影の時の原寸の推定が決まらない時は、決定5の表のとおり。
5. 手の押下は、結果の姿勢が範囲の内で（見るのは姿勢の範囲だけ）、結果の写像が安い検査に通り、ライブがPを描いている時だけ受け付ける。範囲の外のPからも、結果が範囲の内に入る押下だけ。越える押下は断り、丸めない。
6. Pはファイルに書かない（Pを使った合成の記録を除く）。条件とprofileへの書き込みは、人の明示の保存だけ（段3）。
7. JPEGの画素は、確かめた原画像2枚だけから作る。Pは幾何で、画像ではない。
8. ライブとJPEGは、同じPから、同じ作り手の写像・同じ継ぎ目の列・同じ混ぜ方（mmで同じ幅）で描く。違ってよいのは解像度とG1の層2だけで、その大きさは記録に残す。
9. 手で直した事、ライブで決めた事を品質の証拠に数えない。ゲートは同じように測る。
10. Pが条件の位置の時、合成の画素は今と同じバイト。条件が無い時と、v1・v2の条件の時の合成とライブの合成は変えない。
11. 別の条件のSHA-256のPは、JPEGにもライブにも使わない。
12. 手の位置は、手で直す前の位置に、入れた量の合計を1回で解いて足した物。入れた量は最小の刻みの整数の数で持ち、「ちょうど0」はその数で決める。
13. ライブのログと報告は、Pを同じ関数の同じ書き方（17桁）で書き、同じ`serial`・`source`・基準と対象のカメラを書く。
14. 両台撮影を頼んでから撮影の結果を当てるまで、Pは変わらない。手の押下と「自動調整」のボタンを断り、走っている推定と焼き直しを待っている位置を捨てる。
15. 手で直した位置は自動では動かない。手の位置を変えるのは、手の押下（合計が0に戻って「手で直していない」に戻る時と、条件の位置に戻った時を含む）、ボタンで頼んだ推定の結果、条件の変化だけ。撮影の後も手のまま（G4に下がった時も）。改定案では、どの出どころの位置も撮影の後はそのまま。
16. 手の押下は、残していた自動の頼みを取り消す。

### 変わる決まり

2026-11-19にb081023の木で行番号を取り直した。`docs/DECISIONS.md`の行番号だけは、ADR-0035・0036・0037に本ADRの改定の追記を置いた後の木の物（同じ日。#434の記録の欄の変更はこの3つの節より後のADR-0045の節を触るので、手元のmainに統合してもこの行番号は変わらない）。`AGENTS.md`の行番号は、承認された文を入れる前の物。入れた後は、新しい項が41行に入り、入れる前の41行から後が1つずつ下がる（39・40行と34・37行は変わらない）。

| 決まり | 今の文（要旨） | 段2で当たる所 | 本ADRでの扱い |
|---|---|---|---|
| ADR-0036 決定1の5（`docs/DECISIONS.md` 667行） | Cは撮影、保存の合成、書き出し、補正の推定、profileの選択の入力にしない | ライブの映像から推定したPを、JPEGの位置に使う | 開発用プレビューの条件v3に限って例外にする。合成の画像そのものは、今までどおり入力にしない。手の位置には確認点C1（652行・673行。人の操作で決めた値は当たらない）の読み方を当てる |
| ADR-0036 決定1の10（674行）、ADR-0037 決定1・2（793行・794行）、ADR-0037 不変条件1（831行） | 写像を撮影やframeの内容で動かさない。撮影ごとの推定とライブの自動位置合わせは診断に限る | #417の原寸の推定（G1・G2）が、既にJPEGの写像を撮影ごとに変えている（設計11.14・11.16）。ADR-0037の決定6を置き換えるADRは未起票（設計11.29のU8）。本ADRは、そこにライブのPを足す | 本ADRは#417の今の作り（G1〜G4）を前提にし、U8のADRより先に例外を書いた。承認された`AGENTS.md`の新しい項が、撮影ごとに原画像で原寸の推定を使う事（"A pair composite uses a trusted estimate on the originals"）と、Pを使う事を先に書いたので、U8のADRは、この項と本ADRを前提に書く |
| ADR-0037 不変条件4（834行） | 撮影ごと（Cではframeごと）に変えてよいのは、継ぎ目に沿った明るさの比と上限以内の倍率（JPEGだけ）だけで、平行移動・回転・継ぎ目の列を動かさない | JPEGの写像の姿勢が、撮影ごとに原寸の推定かPになる（G1・G2は#417で既にそう）。ライブの合成の姿勢が、決定2の3つの時・手の押下・撮影の結果・条件の変化で変わる | 上の行と同じ扱い。frameごとには変えない（不変条件1）。継ぎ目の列は変えない |
| ADR-0035 不変条件6（608行。ADR-0036 決定1で「保存の合成の入力にしない」に絞った。715行） | previewのframeを保存・公開せず、撮影や合成の入力にしない | ライブの映像から推定したPが、JPEGの位置になる | ADR-0036 決定1の5の行と同じ扱い（開発用プレビューの条件v3に限る例外）。frameの画素は保存せず、合成の入力にしない。合成は原画像2枚だけから作る |
| ADR-0037 不変条件2（832行） | 撮影ごとの推定の結果を、写像・条件・profileに書き戻さない。次の撮影に持ち越さない | 撮影の後のPが、次の撮影で原寸の推定が決まらない時のJPEGの位置になる（窓の中の持ち越し） | 窓の中で持ち越すだけの例外にする。条件・profileには書かず、推定の基準にも入れない |
| 設計11.21の決定（`docs/design/fixed-composite-registration.md` 818行）、11.9の「ライブの C」（423行）、11.28の不変条件18（1075行） | Cの推定はJPEGに渡さない | 同上 | 「ライブの確定した位置は、原寸の推定が当たらない時（本ADRの決定5の定義）と手で直した時にJPEGの位置になる。推定の始め・事前分布・範囲の基準にはしない。層2はライブに当てない」に改める。11.21の追従・保つ時間・τ_bakeの記述（820行と836〜844行）は段1で使われなくなったので、同じ変更で今の形に書き直す |
| `docs/WPD_DUAL_PREVIEW.md` 53行・56行 | JPEGの位置は変えていない。位置を合成の写像に書き戻さない | 同上 | 段2の節を足して書き直す |
| `AGENTS.md` 39行 | 自動補正の範囲。上限を超えた結果をclampして合格にしない。rig profileを自動で学習・更新しない | 窓の中のPが、profileや条件の更新ではない事を明文にする | 末尾に1文を足した（下の「AGENTS.mdに入れた文」） |
| `AGENTS.md` 40行 | ボタンの推定は、未校正のCの平行移動の候補だけ | 条件v3の時は、ボタンが姿勢と紙面の推定を1回走らせ、その結果をライブとJPEGに使う | 末尾に1文を足し、後に新しい項を入れた（下の「AGENTS.mdに入れた文」） |
| `AGENTS.md` 34行（`preview-as-stitch-input`）・37行 | ライブをstitchの入力にしない。開発用のCはライブの枠をメモリの中で使う | Pはライブの枠から求めた幾何で、画素ではない | 新しい項に「幾何で、画像でない。合成は原画像2枚だけから作る」と書く。34行・37行は変えない |
| `AGENTS.md` 41行（入れる前の行番号。#334の項） | Cの幾何を写して記録する。ライブからJPEGへの対応は未検証の仮定 | 条件v3では、撮影へ写す物がPになる | 変えない。未検証の仮定である事は、新しい項でも言う |
| 書式の文書の1節の決まり8（`fixed-composite-registration-formats.md` 16行） | mainに入った後の変更は新しい版にする | 報告にPの欄を足す | 決まりのとおりv9にする。決まりは変えない |

変えない決まり: 設計11.19.2の表（推定の始め・事前分布・ゲージ・範囲の基準はp_b）、11.19.3の改訂の種類、ADR-0021の安全境界（自由なhomographyを推定しない、学習しない）、ADR-0036の不変条件4（frameごとに推定しない）。

### AGENTS.mdに入れた文

2026-11-19に所有者が承認し、`AGENTS.md`に入れた文。本ADRに決定を書き入れたcommitとは別のcommitで入れ、`AGENTS.md`のほかの行は変えていない。文は、本節の引用をファイルから取り出してそのまま入れた（入れた後の39〜41行を本節の文と`cmp`で比べ、バイトで一致した。2026-11-19）。行番号は入れる前の`AGENTS.md`（b081023の木）の物で、入れた後は新しい項が41行になる。

40行（入れる前の行番号。以下同じ）の後に足した項:

> - The owner's request in #437 (ADR-0046) narrows the automatic registration of the development composite view drawn with a fixed composite condition v3 to three events: once when Live View first starts in the window (and once when the condition file changes), once per press of its estimate button, and once on the two verified originals after a pair capture. No background, periodic or retried estimate runs, and nothing else moves the live composite. The window keeps one confirmed position of CAM-B relative to CAM-A (its pose and the paper surface, never layer 2) with its source and a change counter (`serial`); the live composite is drawn with it and is re-baked before it changes. A person may move it by bounded in-plane steps (along and across the seam and about the optical axis, in output pixels and degrees) only while the result stays inside the condition's pose envelope measured from the condition's base pose; a step past the envelope is refused, never clamped into success. A pair composite uses a trusted estimate on the originals unless the confirmed position was set by hand; when the estimate is not trusted, or the position was set by hand, it uses the confirmed position (a position that is still the condition's own keeps the existing geometry levels). After the capture the confirmed position becomes the mapping the composite used, without layer 2, while a hand-set position stays. The estimate's start, prior and envelope stay measured from the condition's base pose, never from the confirmed position. Every pair composite records the confirmed position it was given, its source and serial and its seam difference to a trusted estimate, written with the same numbers as the live log. The position lives in memory only and is discarded when the window closes; it changes a fixed composite condition only when the operator explicitly saves it as a new revision. A hand-set or Live-View-derived position is never quality evidence, and the seam gate measures it like any other mapping. It is geometry, not an image: composites are still rendered only from the two verified originals, and the Live View-to-still correspondence it depends on stays unverified (#309).

39行の末尾に、空白1つの後に足した: `The #437 confirmed position of the development preview is neither a rig profile nor a fixed composite condition update.`

40行の末尾に、空白1つの後に足した: `With a fixed composite condition v3 the button follows the #437 entry below instead.`

「次の撮影の前（AFの後）の自動」は所有者に聞いておらず、文は3つの時だけのまま。所有者が足すと決めた時は、本ADRを改め、1文目の「three events」とその列挙を直す（所有者に確かめる事の3）。ボタンの名前（条件v3の時は「自動調整」。所有者の決定）は`AGENTS.md`に書かない（画面の文字の正本はコード）。

#### 本節の文の読み方

承認された文の字面のうち、次の5か所は読み違えの余地がある。本ADRの決定は、次の読み方で書いた。字面を直すのは、次に`AGENTS.md`を改める時（所有者の承認を取り直す時）とし、それまでは本節の読み方で読む。

- "No background, periodic or retried estimate runs, and nothing else moves the live composite.": 自動の推定の話で、「3つの時のほかに、自動の推定でライブの合成を動かさない」の意味。後の文の手の押下と撮影の結果（"After the capture …"）、条件の変化で条件の位置に戻す事（決定10）は、これに含まない。
- "(and once when the condition file changes)": 条件のファイルを見張る事ではない。窓はライブを始める時に条件を読み直し（`wpd_dual_preview_ui.hpp` 483行の`LoadFixedSource`・`PrepareLiveRuntime`）、SHA-256をPの物と比べる（`live_placement.hpp`の`BeginSession`）。今の作りのままで、ライブを動かしている間に変えた条件は、次にライブを始めた時に効く。
- "retried": 結果を出した推定（位置を決められなかった物を含む）を、もう一度走らせない事。推定の途中でライブを止めた時に残した頼みを、再開の時に1回だけ続ける事（所有者の決定5の3）と、画像が揃わず何も推定しなかった頼みを、揃った時に走らせる事（`live_placement.hpp`の`Release`、213〜219行）は含まない。
- "Every pair composite records the confirmed position it was given": 条件v3で作る組の合成（報告v9）の話。窓からPを渡されなかった合成（校正の取り直しの見本の合成）は、`confirmedPosition`をnullで書く。条件が無い時と、v1・v2の条件の時の報告は変えない。
- 40行の末尾の"instead": 条件v3の時は、ボタンが平行移動の候補を出す代わりに、新しい項の推定（姿勢と紙面、押すたびに1回）を走らせる、の意味。手で動かす時も、40行の"manual pixel refinement"ではなく、新しい項の刻み（範囲の内だけ）に従う。40行の禁止（frameごとのhomographyの推定、rig profileの学習、光学の合否の線、最終の校正の承認）は条件v3の時も効く。

### ADR-0045との関係

1. 報告v9で足す`confirmedPosition`は2台の関係を表す値なので、ADR-0045の決定4のとおり`referenceCamera`（`CAM-A`）と`targetCamera`（`CAM-B`）を付け、欄の名前にA・Bの記号を埋めない。v9は2台のままで、`inputs`はv8と同じくちょうど2つ（N台の書式は作らない。ADR-0045の退ける案のとおり）。
2. ADR-0045の「待つ物」と「2台を決め打ちにしている場所」の表は、4台の書式を「報告v9」と書いていた。本ADRが2台のv9を先に使ったので、4台の報告はその次の版になる。段2の文書のcommitで、ADR-0045の3か所（「退ける案」の表、「2台を決め打ちにしている場所」の表、「待つ物」）を「v9の次の版」に直した。ADR-0045の未決の1が引く書式の決まり8の「（v4・v9）」は、決まりの文の引用なので変えていない。
3. ログの`reference_camera=CAM-A target_camera=CAM-B`は、ADR-0045（Proposed）では待つ物（4台が確定してから`LivePlacementFields`に足す）。本ADRでは、段2でv9と同じcommitに入れ、ライブの行と撮影の側の行の両方を書く1つの関数に足す（決定7、技術の側で決めた事の7）。理由: 撮影の側の行は、段2で読み直した報告v9から新しく書く行で、v9の`confirmedPosition`は`referenceCamera`・`targetCamera`を持つ。新しく書く行に同じ欄が無ければ、ログと報告を同じ欄で突き合わせられない。値は2台のまま（`CAM-A`・`CAM-B`）で、欄の名前はADR-0045の決定4の形（snake_case）なので、4台の書式（継ぎ目ごとの組）はADR-0045の待つ物のまま残る。
4. 継ぎ目はv8と同じ`seam.column`で、ADR-0045の決定5の読み方では縦の継ぎ目CAM-A–CAM-B。差もこの列に沿って測る。継ぎ目の新しい欄は足さない。
5. 文の書き方: 本ADRは、合成を「ライブの合成」「JPEGの合成」と言葉で書き、カメラを`CAM-A`・`CAM-B`と書いた（ADR-0045の決定6、今やる物の4）。コード・ログ・画面の文字を引く所と、ほかのADRの文を要約した所だけ「C」のまま（`C live_placement`など）。

### 段の切り分け（段2）

着手の前の承認は済んだ。本ADRと上の`AGENTS.md`の文は、2026-11-19に所有者が承認した。`AGENTS.md`には、承認された文を、本ADRに決定を書き入れたcommitとは別のcommitで入れた。段2の実装は、次の順にcommitを分けて行う。大きさは※推定。段1は、設計の時の見積り約1,000行に対し、追加2,030行・削除868行だった（2026-11-19に`git diff --shortstat 6738bd1^1 6738bd1`で数えた。12ファイル）。

| # | 中身 | 触るファイル（※案） | 試験の計画の番号 | 大きさ（※推定） |
|---|---|---|---|---|
| 1 | 純粋な部品: 数の書き方を1つにする（報告とログ）。手の式（紙面つき）。継ぎ目での差の測り方 | m2の新しいheader（例`confirmed_position.hpp`）、`capture_registration.cpp`の`Num`、`live_placement.hpp`の`LivePlacementNumber`、`fixed_composite_tool_v3.hpp`の`SolveManualChange`（新しい式を呼ぶ。値は変えない） | 5 | 400〜700行 |
| 2 | JPEGの側: 撮影の要求のPの欄、段`confirmed`と出どころごとの候補の順（決定5）、報告v9の書き手と読み手、警告の符号と文、v9の組み立て、ログの基準と対象のカメラの欄（決定7）。書式の決まり1により1つのcommit | `still_review.hpp`、`capture_registration.hpp`・`.cpp`、`still_review_report_impl.hpp`、`uncalibrated_review_impl.hpp`、`pair_review_registration.hpp`、`fixed_composite_registration_text.hpp`、`live_placement.hpp`の行を書く関数、`tests/registration_fixtures.hpp`、書式の文書 | 3・7・8 | 1,500〜2,200行 |
| 3 | 機械: 手の出どころ、手の押下（刻みの整数の数、範囲と安い検査、描いている時だけ、頼みの取り消し、続けて押した時、合計が0に戻った時、条件の位置に戻った時）、ライブの推定の結果の安い検査、再開の時にPを先に焼く順、Pで描けているかの判定、撮影の間の扱い（決定9）、撮影の結果が`confirmed`とG4の時の扱いと`serial` | `live_placement.hpp`、`live_registration_runtime.hpp` | 2・3・5・6・7・10・11 | 500〜900行 |
| 4 | 窓: 手のボタン、撮影へPを渡す口、Pで描けていない間の両台撮影を断る判定と案内（決定11）、状態の文、ログの行 | 新しい`live_placement_controls_ui.hpp`（`wpd_dual_preview_ui.hpp`へは数か所の呼び出しだけ）、`live_registration_display.hpp`、`preview_button_layout.hpp`を使うボタンの組の一覧 | 1・4・6・7・9・10・11 | 900〜1,400行 |
| 5 | 文書: 設計11.9・11.21・11.28、`WPD_DUAL_PREVIEW.md`の段2の節、本ADRの状態（ADR-0035・0036・0037の追記は2026-11-19に置いた） | docsだけ | | 100〜200行 |

合わせて約3,400〜5,400行（※推定）。

段3に残す物:

- 「この位置を保存」。Pが条件の位置に手の量だけを足した物なら`manual-adjustment`、直前の撮影がG1・G2（推定が当たった）で基準内なら`saved-estimate`の改訂にする。自動の紙面を含むPは、改訂が紙面を持たないのでそのまま保存できず、画面でそう言う。
- `saved-estimate`の元にv9の報告を読む読み手。
- 撮影の後の原寸の継ぎ目の確認画面への入口（#418）と、手で直した位置で撮った合成の作り直し（#418の段2）。
- 追記（#445、2026-12-10の所有者の決定）: 撮影の後の結果の画面で、その1枚だけに使う手直しと、保存済みの2枚からの作り直しは、#445に移した。#445は条件を改めない別の入口で、結果の画面で入れた手直しは次の撮影に持ち越さない。次の撮影は、ライブの位置をそのまま使う（ライブで手で直していた時は、その手の位置のまま）。#418の決定2（手直しは固定の合成条件の改訂になり、以後の撮影すべてに効く）は変えず、上の「この位置を保存」とともに段3に残す。

ほかの作業との重なり: #434の記録の欄の変更（基準と対象のカメラの欄）は、本ADRの直しより先に手元のmainに入った。段2の文書のcommit（上の表の5）が触る`docs/WPD_DUAL_PREVIEW.md`と重なる所は、その変更の後の形に合わせる。本ADRの`docs/DECISIONS.md`の変更（本ADRの節と、ADR-0035・0036・0037の追記）は、その変更が触ったADR-0045の節を触らない。本ADRが引くほかのファイルの行のうち、その変更でずれた物は関数の名前で指した。#434の`tests/registration_fixtures.hpp`の変更（改訂の種類`recalibrated`）は前からmainにある。校正の取り直しの見本の合成（`src/phase0/include/a0/phase0/experimental/recalibration_job.hpp`の、見本の工程`RecalibrationStage::sample`で`ComposePairWithSelection`を呼ぶ所）は窓のPを受け取らないので、v9では`confirmedPosition`をnullで書く。

### 所有者に確かめる事

2026-11-19に、所有者が1・2・5を決め、本ADRと`AGENTS.md`の文を承認した。3は聞いていない。4は個別には聞いていないが、承認に含まれる。表の「推し」は、所有者に示した時のまま残した。同じ日の再レビューの後に、所有者は、条件が変わった時の手の位置、合計が0に戻った時、Pで描けていない間の両台撮影の3つも決めた（「ADR-0046の所有者の要件と決定」の6。この表の外）。

| # | 確かめる事 | 選択肢 | 推し | 所有者の決定 |
|---|---|---|---|---|
| 1 | ボタンの名前 | (a) 今の「自動位置合わせ」のまま。(b) 条件v3の時だけ「自動調整」にする。条件が無い時の未校正の合成のボタンは働きが違う（平行移動の候補を出す）ので「自動位置合わせ」のまま | (b)。所有者の言葉が「自動調整ボタン」で、撮影の後の文も既に「撮影の後の自動調整で…」と言っている。手のボタン（左右・上下・回り）と並んだ時に、「自動」と「手」の対で読める | (b)。条件v3の時は「自動調整」、条件が無い時の未校正の合成のボタンは「自動位置合わせ」のまま（決定2） |
| 2 | 推定の途中でライブを止めた時 | (a) 頼みを残す。再開の時に、その1回だけ続きを行う（段1の今の作り）。(b) 捨てる。再開の後は、押すまで位置を変えない | (a)。押した1回や開始時の1回が、結果を出さずに消えない。自動が走る時を新しく増やさない。再開の後は状態の行が「自動合成中です…」と出し、その間に手で動かせば、その推定は捨てる | (a)。段1の今の作りのまま（決定2） |
| 3 | 次の撮影の前（AFの後）に自動を1回足すか | (a) 足さない。AFの後の状態の行で「紙を替えた時、ピントを合わせ直した時は、ボタンを押してください」と案内する。(b) 足す。両台のAFが応答した後に1回走らせ、手で直した位置の時は測るだけで動かさない。(c) 足し、手の位置も動かす | (a)。AFはカメラごとに押すので、2回走らせるか、両方のAFを待つ時間の決まりが要る（時間で動く決まりは不変条件1と合わない）。手で直した位置とぶつかる（(c)は所有者の決定1の考えと合わない）。AFの直後のライブの枠はレンズが動いて揺れ、推定が決まりにくい（※推定）。シャッターの後に原寸の推定が毎回走るので、JPEGに効くのは原寸の推定が決まらない撮影の時だけ。(b)の利点は、撮る前のライブの合成が今の紙とピントに合う事と、原寸の推定が決まらない時のJPEGの位置が新しくなる事。(b)を選ぶ時は`AGENTS.md`の文の「three events」を4つに直す | 聞いていない（※要確認）。承認された文は自動が走る時を3つに限るので、自動の1回は足さない。(b)・(c)は候補として残す。所有者が足すと決めた時は本ADRを改める（その時は`AGENTS.md`の文の「three events」とその列挙も直す）。(a)の案内の文は決めていない |
| 4 | 手で直す量を、条件の範囲の端で断ってよいか | (a) 断る（決定4）。(b) 範囲の外も警告つきで当てる | (a)。所有者の決定9（手直しの量に上限を置かない）は量の上限の話で、範囲の外の手直しは撮影とライブの合成が使わない（設計11.29のN1）。範囲の外が要るのは設置が動いた時で、校正の取り直し（#434）で直す | (a)。個別には聞いていないが、承認された決定4と`AGENTS.md`の文（`a step past the envelope is refused, never clamped into success`）に含まれる |
| 5 | 手の刻み | (a) 左右・上下が12 px（ライブの約1画素）と4 px、回りが0.2°と0.05°（決定3の案）。(b) これに1 pxを足す | (a)。12 pxはライブで1画素動いて見える。4 pxはライブの約0.35画素で、補間で継ぎ目の見え方が少し変わる程度（※推定）。1 pxはライブの0.09画素で、画面の上ではほぼ変わらないので、原寸の継ぎ目の確認画面（#418）から使えるようにしてから足す | (a)。1 pxは原寸の継ぎ目の確認画面ができてから足す（決定3） |

技術の側で決める問い: 段2の実装で残りはなくなった（下の「決まった物」）。

決まった物: #417のADR（設計11.29のU8）との順は、`AGENTS.md`の新しい項が先に例外を書いたので本ADRが先（「変わる決まり」）。範囲の外のPからの押下と、手の押下の安い検査は決定4に書いた（技術の側で決めた事の4）。ライブの表がまだPで焼かれていない間の両台撮影は、所有者が決めた（所有者の決定6の3、決定11）。段2の実装で次の5つを決めた（書式の文書4.13.2・4.13.4、`docs/WPD_DUAL_PREVIEW.md`の#437段2の節）。報告の読み手は`seamDifferencePx`を作り直さず（作り直すにはprofileの写像が要る）、記録の値として、有限で0以上か、条件が同じで推定が確かな時だけ数があるかを確かめる。警告の符号は`position-by-hand`・`position-from-live`・`estimate-beyond-envelope`（`unverified`）、成分の符号は`confirmed-position`にした。StillReviewがv9の報告を開いた時は、v7・v8と同じく手の再Mergeを使えなくした。撮影の後の文と状態の行の文は、決定3・9〜11と「保証しない事」に引いた形にした（撮影の側は`fixed_composite_registration_text.hpp`の`ConfirmedPositionText`、ライブの側は`live_registration_display.hpp`）。安い検査は`CheckRegisteredMappingCover`の1つにまとめた。手の押下・ライブの推定の結果・撮影の候補のどれもこれを呼び、画素を読まず、枠を確保しない（「今の作り」に書いた、撮影の時の関数が原寸の原画像で自分の数え方を使う作りは、段2でなくした）。

### 影響と改定の対象

| 対象 | 扱い |
|---|---|
| `docs/DECISIONS.md` | 本ADRを足した（Proposed）。2026-11-19に所有者の決定を書き入れ、Acceptedにした。同じ日に、技術の側で決めた事を足し、決定3〜5・7・9・10、試験の計画、不変条件を直した（所有者の決定は変えていない）。同じ日の再レビューの後に、所有者の決定6を書き入れ、決定2〜7・9・10を直して決定11を足し、技術の側で決めた事・保証・試験の計画・不変条件を直した。ほかのADRには追記だけを置き（次の行）、本文は変えない |
| コード・試験・書式 | 本ADRのcommitでは変えない。段2のcommitで変える |
| `AGENTS.md` | 本ADRのcommitでは変えない。承認された文を、別のcommitで入れた（「AGENTS.mdに入れた文」）。ほかの行は変えていない |
| ADR-0036 決定1の5・10、ADR-0037 決定1・2、不変条件1・2・4、ADR-0035 不変条件6 | 本ADRが採用されたので、2026-11-19に各ADRへ「ADR-0046で改定」の追記を置いた（本文は書き換えていない）。ADR-0035は箇条の最後の追記の列、ADR-0036は決定1の10の後、ADR-0037は決定の6の後と守る不変条件の9の後。本文の書き換えは、各ADRの承認後の作業と一緒に後の変更で行い、それまでは追記と本ADRが優先する |
| 設計11.9・11.21・11.27・11.28の18、`docs/WPD_DUAL_PREVIEW.md`の#437の節、`docs/WPD_STILL_REVIEW.md`の条件v3の保存の流れ | 段2の文書のcommitで書き直した |
| `docs/design/fixed-composite-registration-formats.md` | 段2のcommit 2でv9の節（4.13）を足した。段2の文書のcommitで、5.1の表の`estimate-beyond-envelope`の行と、中身が決まった予約の欄を直した |
| ADR-0045の「報告v9」の文 | 段2の文書のcommitで、3か所を「v9の次の版」に直した（「ADR-0045との関係」の2） |
| 改定案2（#437） | ADR-0036決定1・ADR-0037の決定と不変条件9・ADR-0039決定11・ADR-0043・ADR-0050の決定4・5・11と180秒の期限の行（所有者の決定、#417）に、改定案2の追記を置いた（本文と前の追記は変えない）。設計11.21・11.25・11.27.3・11.28と新しい11.32、書式の文書の1節と3節、`docs/WPD_DUAL_PREVIEW.md`の#437の節、`docs/OPERATOR_UI_SPEC.md`の設計図Bを直した |

### 未決（※要確認）

1. 手のボタンのIDは、段2の実装で320〜326に決めた（320 左、321 右、322 上、323 下、324 反時計回り、325 時計回り、326 刻みの切り替え。未校正の合成のボタン300〜304とは別の範囲）。幅と並べ方は`preview_button_layout.hpp`の`LowerButtonItems`。刻みの値は所有者が決めた（決定3）。
2. 実機で見る事（段2の実装の後、所有者の承認を得て行う）: Pを固定して撮り、ライブの継ぎ目のずれ（ライブの画素 × 11.5）とJPEGのゲートの最大を比べ、「ライブで合って見える時のJPEGのずれは約6 px」の見積りを確かめる。同じ撮影で、ライブの推定と原寸の推定の継ぎ目での差を見ると、Sの外れも一緒に見える。
3. Pythonは位置の経路に入れない。解析でPythonを使う時は、ADR-0043と#429の決まり（定数の正本を1か所、共通の試験ベクトル、丸めの決め）を位置にも当て、Pythonが出した値をPや条件に直接入れない。

## ADR-0048: 撮影の1組からの校正の取り直し（ワンボタン校正）を、開発用プレビューの今の手順と範囲のまま決まりにする

- 状態: Accepted（#434・#351の所有者の回答）。所有者は、ワンボタン校正の決まりを、開発用プレビューで今動いている手順と範囲のまま正式な決まりにする事に答えた（下の「ADR-0048の所有者の要件と決定」の9）。決まりの文は入れる前に見せる約束で、本文と、いつもの撮影用アプリで使う時の決まりの文を見せて承認を受けた（下の「校正の段の前の決まりの文の承認」）。本ADRの変更は文書だけで、コード・試験・書式は変えない。いつもの撮影用アプリで使い始めるのは、ADR-0050の載せる順の段4の変更から（下の「撮影用アプリで使う時」）。それまでは開発用プレビューの今の作り（既定OFFのoption）だけがあり、その動きは本ADRを入れても変わらない。
- 決定日: #434・#351の所有者の回答による（日付は下の「校正の段の前の決まりの文の承認」と、commitの記録による）
- 関連: #434（撮影の1組からの校正の取り直し）、#439（上下の追従）、#440（マットの方眼の測り）、#437（ADR-0046、確定した位置）、#351（ADR-0050）、#385（継ぎ目のゲート）、#438（ADR-0045）、#309、#304、ADR-0021、ADR-0033、ADR-0034、ADR-0039（決定4・12、変更表の`FR-LV-002`）、ADR-0045（決定4）、ADR-0046、ADR-0050（決定2・6・8・11、載せる順の段4）、`docs/design/recalibration-from-pair.md`、`docs/design/grid-sheet-tilt.md`、`docs/WPD_DUAL_PREVIEW.md`の「#434 校正をやり直すボタン」の節、`src/m2/include/a0/m2/experimental/fixed_composite_recalibration.hpp`、`src/m2/include/a0/m2/experimental/recalibration_mat.hpp`、`src/phase0/include/a0/phase0/experimental/recalibration_job.hpp`、`src/phase0/include/a0/phase0/experimental/recalibration_text.hpp`、`src/phase0/experimental/wpd_recalibration_ui.hpp`、AGENTS.md（#342の項〔#440で改訂〕、#437の項、ADR-0050の項）
- 背景: 固定の合成条件v3は、設置の時に技術担当がレンズの校正から作る。カメラの間隔を変えた時やカメラが動いた時に、レンズの校正を最初からやり直さず、撮影の1組から写像を取り直して条件の新しい改訂を足す道が、開発用プレビューの既定OFFのoption（`A0_BUILD_WPD_RECALIBRATION`）に実装されている（#434・#439・#440）。道は2つある。図面を置いた1組からCAM-Bの写像だけを取り直す道（1組の道）と、図面を置く前にマットだけを撮った組と図面を置いた組の2組から、マットの方眼で2台の写像を作り直す道（マットの道）。ADR-0039決定12とADR-0050決定6は、この決まりを「ADR-0048の案。mainに未登録」として名指していた（本ADRを入れた変更で、本ADRを名指す形に改めた）。本ADRは、その中身を開発用プレビューの今の作りのとおりに書き、いつもの撮影用アプリで使う時の決まりを足す。

### ADR-0048の所有者の要件と決定（#434）

1. 依頼（所有者の言葉）: 「映像と画像マージ部分をさっさと完璧にしたいので、ワンボタン位置調整とか。その辺をかなり優先度上げて行きたいです。」「無理　ある程度はカメラ上で補正してほしい。　特にレンズ歪みも」「ただ、大歪みが合ってはいけないので、カメラはこれくらい傾いてるよ→直した範疇で補正を入れる　みたいなのが理想です」「概ねそんな感じ　開発を進めてください」（「測って見せる → 範囲の内なら補正する → 大きすぎたら黙って補正せず知らせて止める」への返事）。
2. 向き: ワンボタン校正だけに「測る → 見せる → 範囲の内だけ作り直す → 外は止める」を認める事に「はい」。
3. 目安の線（2026-12-27までの呼び名は「止める線」）: カメラの傾き、図面の下が削られる幅、右の端の食い違いの3つ（ADR-0050決定8の線と同じ3つ）。超えても止めず、測った数を入れた警告つきで出す（下の12。2026-12-27までは「超えたら止める」）。値は変えず、コードの1か所（`mat::kRecalibrationStopLines`）に置く。
4. マットだけの写真: 作り直しのたびに、図面を置く前にマットだけで1回撮る事に「はい」。
5. 左のカメラ（CAM-A）の形もマットから作り直してよいかに「はい」。
6. 見本の継ぎ目が線に届かない時: 問い「校正の見本で、継ぎ目のずれが基準を超えたと測れた時や、測れない所がある時でも、『使えない』とは出さず、数や『確かめられていません』を画面に出した上で、『未確認のまま使う』を押せば使える形のままでよいですか（基準の数字そのものは変えない）」への回答「はい　そのまま進めて」。この決まりは、ADR-0050決定6の追記から本ADRの「人が決める事」の5に移した。
7. 撮影ごとの範囲を超えて作り直す時も、確かめられなかった校正を警告つきで使えるか: 範囲を超える時は閉じる案に「いいえ、警告つきで使えるまま」。
8. 「おすすめで進めます」として伝え、所有者から異論が無かった事（その時の返事は別の2つの問いへの答えで、これらを読まれたかは記録に無い）: 校正の紙は、いつものカッターマットの上に薄い紙をじかに置く（冊子は撮るたびの自動調整と手の調整に任せる）。測ったら怪しい所が出た校正は保存させず、紙を替えて撮り直してもらう。「前の校正に戻す」ボタンは直前の校正と行き来する形にする（この点は、下の「校正の段の前の決まりの文の承認」の問い2の答えで、最初の版では持たず後の版で足す形になった。下の「前の校正へ戻す」）。目印の見分けの細かい穴2件をふさぐ。線すれすれの数の時は作らずに撮り直しをお願いし、範囲を超えた値を丸めて通さない。（追記 #470: このうち「測ったら怪しい所が出た校正は保存させず」と「線すれすれの数の時は作らずに」は、下の11・12で所有者が改めた。候補が作れる時は警告つきで出す。丸めて通さない事は変わらない。）
9. 決まりにしてよいか: 問い「ワンボタン校正の決まりを、開発用の画面で今動いている手順と範囲のまま正式な決まりにする」への回答「おすすめで」（はい）。
10. 画像の出力（ADR-0046、#437の所有者の決まり）: 「ただ、下限がそれであっても、上限を超えても、いかなる場合でも画像出力はされるものとする（いかなる場合でも警告まで）」「いかなるっていうのは、警告でズレてるかもしれやん！と出すが、　とりなおしor出力　みたいな感じにするってことやで。」。決まりが及ぶのは撮影ボタンを押した時の流れで（所有者の補足）、校正はどの結果になっても撮影と出力を止めない（下の「変える物と変えない物」）。
11. 止めずに警告つきで出す（#470、2026-12-25）: 所有者の言葉「校正したんですが、”カメラの位置が前回と大きく変わっており～”という文章が出るんですが、校正するときは前回のカメラ位置から大きく変わるからするので、それが理由で弾かれると校正の意味がないと思うんですが」「基本校正は完全にストップをかけないで、条件付きで使える位にしておいてほしいな。他も基本そうかな？？」「今回のように校正で足止めを食らうケースを極力減らしたい。」。候補が作れた校正は、確かめて合っていなかった時・疑いがある時も止めず、理由と警告を付けて出し、人が見本を見て決める（「人が決める事」の1）。止める時の文は、カメラが「前回から動いた」事を理由にしない（2台に何が写っているかで言う）。上の2の「外は止める」は、候補が作れない時に限る。
12. 3つの線を超えた時（#470、2026-12-27）: 問い「カメラの傾き3.5°・図面の下が削られる幅3.5 cm・右の端の食い違い3 mmを超えた時も、止めずに警告つきで出す形に変えてよいですか」への回答「はい（警告に変える）」。線の値は変えない。上の3と「断る線の扱い」、ADR-0050決定8をこの答えに合わせた。
13. 出力の範囲（#470、2026-12-25・2026-12-27）: 所有者の言葉「映像を９０°回した時とかはその時に合うロジックで作成が出来ないとだめです。」「だめです。上下しっかり入るようにしてほしい。⇒カメラの傾きなどでどうしても失われるのは仕方ないが、意図的に使えるのに削るは無し。」。問い「カメラを90°回していない並び（横置き）でも、出力の範囲を2台のカメラに写っている所まで広げてよいですか」への回答「はい（横置きも広げる）」。校正は、どの並び・向きでも、マットの道で、出力の範囲を2台のカメラに写っている所から決め直す（`docs/design/recalibration-from-pair.md`の3.3節。開発用プレビューの1組の道は3.2節のまま）。
14. 上の11〜13の決まりの文の承認（2026-12-28）: 書き換えの案（前 → 後）を和文の1枚にして所有者に見せ、問い「書き換えの案のとおりに直して、mainに入れてよいですか」に「はい」の答えを受けた。11〜13で所有者の代わりに決めた事（線を超えた校正を出す順、決め直した範囲が前の範囲の行や端を5 mmより多く失う時は前の範囲を守る事と、その5 mmが仮の値である事、右の端が方眼の外まで広がった時は右の端を「確かめていません」と出す事）は、確認の紙に並べて見せた。実機では未確認（※未検証）。注（確認の紙には無く、所有者の答えの後、2026-12-28にコードと突き合わせて足した条件）: 5 mmの比べをするのは、どのカメラも奇数回の90°で回っていない並びだけ。細かい決まりは`docs/design/recalibration-from-pair.md`の3.3節。
15. 校正の画面の文の承認（#468・#470、2026-12-28）: まだ見せていなかった次の4組の文を所有者に見せ、問い「この字面のまま入れてよいですか」に「はい」の答えを受けた。(1)「合成の範囲の右の端は、マットの方眼がそこまで写っていなかったので、確かめていません」と「見本の右の端を見て、使うかどうかを決めてください。確かめるには、マットの方眼が右のカメラに写る範囲の右の端まで届くように置いて、マットだけの撮影（1/2）からやり直してください」。(2)「合成の範囲の右の端を、マットの方眼から測れませんでした。この点は確かめていません」と「見本の右の端を見て、使うかどうかを決めてください」。(3)「新しい校正を図面の写真で確かめたところ、継ぎ目に約 N のずれが残っています」と「見本の継ぎ目を見て、使うかどうかを決めてください。撮影のたびに、写真から位置を合わせ直します」。(4)「合成の範囲は、校正が持っている用紙の端までにしました（カメラはその外も写していますが、右の約 N mm、下の約 N mm は合成に入りません）」。文は`recalibration_text.hpp`が作る。

校正の段の前の決まりの文の承認（#351・#434、2026-11-30）: いつもの撮影用アプリで校正を使えるようにする前に、本ADRの本文と、撮影用アプリで校正する時の決まりの直し（ADR-0039、ADR-0050、AGENTS.md、操作の手引き）を合わせた14本を、和文の1枚にして所有者に見せた。問いは3つ。

1. 問い「校正の決まりの本文と、撮影用アプリで校正する時の決まりの直しを合わせた 14 本（1・7・12 番が本文）を、この 1 枚のとおりに入れてよいですか。1 番と 8 番は、問い 2 と問い 3 の答えのとおりに書きます」
2. 問い「撮影用アプリの最初の版では、「前の校正に戻す」ボタンを入れずに出してよいですか。後の版で足します。それまでは、うまくいかなかった時はもう一度校正します。決める前の画面には「確定すると、前の校正へは今はボタンで戻せません（もう一度校正が要ります）」と出ます。撮影用アプリで最初に選ばれているのは「やめる（前の校正のまま）」です」
3. 問い「校正ボタンで直せるのは、同じ 2 台のカメラの向きや位置が動いた時と、1 度外して同じ場所に付け直した時（左右も本体もレンズも同じ）です。初めての設置・左右の入れ替え・本体やレンズの交換は、技術担当がレンズの校正からやり直す形で、最初の版を出してよいですか」

所有者の答え: 「おすすめで」（3つとも、おすすめは「はい」）。1により、本ADRを入れ、ADR-0039の決定4・12と変更表の`FR-LV-002`の行、ADR-0050の決定2・6・11に「追記（#351・#434、校正の段の前の決まりの文の承認）」とその「追記の続き」を置き、ADR-0050決定6の今の追記を本ADRの「人が決める事」の5へ移した。ADR-0039決定12とADR-0050決定6の「ADR-0048の案」は本ADRを名指す形に改め、AGENTS.mdのADR-0050の項（(d)と、担当が押さない物の文、校正の技術情報の文）を改めた。2は下の「前の校正へ戻す」と「撮影用アプリで使う時」の2に、3は「範囲外と未決」に書いた。14本のうち、操作の手引きの校正の文（校正をする時と、付け替え・交換の時の扱い）は、今の操作の手引き（`docs/OPERATOR_GUIDE.md`）にWPDの撮影の節も校正の節も無いので入れていない。撮影用アプリで校正を有効にする変更より前に入れる。この承認は、撮影用アプリの校正の実装も実機での使用も有効にしない。

### 決定

1. **2つの道**:
   - 1組の道（画面の「撮影して校正する」）: 図面を置いた両台撮影の1組から、CAM-Bの「文書 → 画像」の写像だけを取り直す。開発用プレビューと開発用のコマンドラインに置く。
   - マットの道（画面の「マットで校正（1/2）」→「図面を置いて撮る（2/2）」）: 図面を外してマットだけを写した組と、図面をマットの真ん中に置いた組の2組を続けて撮る。マットの方眼の読みから2台の写像を作り直し、図面の中身で2台の方眼の番号合わせを確かめる。
   - どちらも同じjob（`RunRecalibrationJob`）、同じ判定、同じ画面の文（`recalibration_text.hpp`）で動く。開発用プレビューとコマンドラインは同じコードを走らせる。
2. **流れ**: 案内 → 撮影 → 計算 → 結果 → 人が決める。
   - 撮影は「両台撮影」と同じ入口・同じ期限・同じ失敗の扱いで撮り、原画像だけを保存する。撮った時に合成しない。撮影が失敗した時は校正を始めず、撮影の失敗の扱い（撮り直さない）がそのまま働く。
   - 計算の間はライブを止めたまま（sessionを開かない、自動で開き直さない）。段の名前と経過の秒を出す。「中止」で止められ、何も書かない。計算はファイルを読まず書かない。校正の記録のフォルダに記録を書くのはjobだけで、設定のフォルダには書かない。
   - 結果は、見本（新しい校正で合成した縮小画像）と継ぎ目の切り出し、判定・理由と直し方・数を出す。見本は、撮影が使う合成の関数（`ComposePairWithSelection`）に、確定で書く改訂そのものを渡して作る。画面のために別の計算や別の値を持たない。
   - 「撮り直す」は案内へ戻る。マットの道は、マットだけの撮影（1/2）からやり直す。2/2の前の「やめる」、撮影の失敗、窓を閉じた時は、マットだけの組を使わずに捨てる。撮った原画像は消さない。
3. **変える物と変えない物**: 下の節。
4. **断る線**: 下の「断る線の扱い」。
5. **人が決める**: 下の「人が決める事」。条件の新しい改訂を書くのは、人が「この校正を使う」か「未確認のまま使う」を押した時だけ。
6. **書く順と未確認の印**: 下の「書く順」「未確認の印」。
7. **記録**: 下の「記録」。

### 変える物と変えない物

変える物:

- 新しいdraft profile 1つと、それを名指す条件の新しい改訂1つ（種類`recalibrated`）。profile・出力ラスタ・継ぎ目の列を親と変えてよいのは、この種類だけ。
- 1組の道: CAM-Bの「文書 → 画像」の写像だけ。1組からCAM-Bの姿勢p-hatを求め、`PoseModel(B).CameraHomography(p-hat)`をCAM-Bの`documentToImage`にする。新しいprofileではp_b = 0。CAM-Aのブロックは親のまま。出どころの名は`pair-reanchor-`で始まる。
- マットの道: 2台の「文書 → 画像」の写像。マットの方眼の形（2台で共有）とカメラごとの姿勢から作る（カメラごとの自由なhomographyにしない）。出どころの名は`pair-mat-`で始まり、道具の版は`kMatToolVersion`。
- 出力ラスタと継ぎ目の列。既定は`kRecalibrationRasterPlacement`（`follow_camera_b`）と`kRecalibrationSeamPlacement`（`band_center`）で、決め方は`docs/design/recalibration-from-pair.md`の3節。上下が縮む時は、縮んだ量をmmで画面と報告に出す（#439）。

変えない物:

- レンズ（Kと係数）、内部の値、取り決め、用紙、`calibration.method`と`chartId`（親のバイトのまま）。
- 撮影の経路、方針ファイルの値、継ぎ目のゲート（`seam_gate.*`）とその線、#385の線、目安の線の値、警告の線（許容）。
- 前の改訂と前のprofile。消さず、上書きしない。
- 撮影ごとの範囲、その事前分布と基準の姿勢、手のボタンの範囲、ADR-0046の確定した位置の決まり。校正を使うと条件が変わるので、確定した位置は新しい条件の位置に戻る（AGENTS.mdの#437の項）。
- 撮影と出力。校正がどの結果になっても（使えない・やめる・中止）、撮影ボタンと出力は止めない。撮影してよいかの判断に「校正が要る」を足さない。校正の勧めは知らせだけ。
- 新しいprofileはdraftのまま（`profileId`はnull）。承認済みのrig profileにせず、製品の品質の合格の証拠にしない（ADR-0033の4節）。校正は人の押下でだけ改訂を足すので、ADR-0021とAGENTS.mdの「rig profileを自動で学ばない・更新しない」に当たらない。

### 断る線の扱い

- 新しい閾値を作らない。線はコードの定数か条件の欄か、推定器と作る時の検査の既存の判定。どれも、レビューを通したcommitでだけ変わり、ファイル・option・画面・環境変数・コマンドラインでは変わらない。
- 1組の道の線: 条件の欄（`registration.envelope`の傾きと高さ、確かめの推定の`registration.limits`の`convergencePx`）と、作る時の検査（`creation-check-failed`）、出力ラスタの限界（`raster-too-large`・`raster-outside-sheet`）。
- マットの道の線: 目安の線は`mat::kRecalibrationStopLines`の1か所（`tilt_deg`＝各カメラのマットに対する傾き、`bottom_cut_mm`＝図面の下が削られる幅、`right_edge_mm`＝右の端の食い違い、`right_edge_error_mm`＝右の端を測れたと言える誤差）。方眼の番号合わせと紙のずれの線は`mat::kAlignmentLines`。
  - 傾きは測りの不確かさ（方眼の3つの出し方の幅）つきで比べる。線をまたぐ時（境目、`tilt_boundary`）も、超えた時と同じに警告つきで出す。
  - 3つの線のどれを超えても止めない（「ADR-0048の所有者の要件と決定」の12。`kRecalibrationFoundWrongPolicy`＝`offer_with_warning`の時、jobが計算に`MatLinePolicy::offer`を渡す）。所見の符号は`tilt-over-line`・`bottom-cut-over-line`・`right-edge-over-line`で、どれも「確かめられなかった」の扱い（未確認のまま使う）。下の削れと右の端の線を超えた校正は、線の内側の校正がどの探し方でも作れなかった時にだけ出す。傾きはどの探し方も止めない。
  - 図面の下が削られる幅は、最初の改訂（根の改訂）の範囲の下の端から数える。
  - 2台のうち片方でも方眼を測れない時と、番号合わせが決まらない時は、止める。紙のずれを測れず、確かめの推定も`verified`にならなかった時は、止めずに候補を残し、番号を確かめられていない事の警告（`numbering-not-confirmed`）を付けて出す（#470。それまでは止めていた）。
- 方眼を測れない時と番号合わせが決まらない時は候補を作らず、理由と次にする事を出す。範囲の外と境目は、マットの道で候補が作れる時は警告つきで出し、測った量を出す（傾きはどのカメラが何度か、下の端は最初の校正よりどれだけ上で終わるか、右の端は食い違いの大きさ。「ADR-0048の所有者の要件と決定」の11・12）。丸めて合格にしない。黙って補正しない。
- 符号と区分の一覧は`docs/design/recalibration-from-pair.md`の5節。マットの道の符号は`mat-`で始まる（`recalibration_mat.cpp`の`RefusalCode`）。

### 人が決める事

1. 確定させない: 候補か見本を作れなかった時（`docs/design/recalibration-from-pair.md`の5節の表）。この時は「撮り直す」「やめる（前の校正のまま）」だけを出す。候補が残った時は、新しいprofileでの確かめ・見本の推定・見本のゲートが「合っていなかった」「疑いがある」「確かめが働かなかった」と出しても止めず（ただし開発用プレビューの1組の道では、新しいprofileでの確かめに落ちた候補は今までどおり残さない）、理由と警告を付けて出し、人が見本を見て「未確認のまま使う」を押して確定できる（「ADR-0048の所有者の要件と決定」の11。`kRecalibrationFoundWrongPolicy`＝`offer_with_warning`。対象の符号は`OfferedWhenFoundWrong`の1か所）。警告つきで出した校正は「確認済み」にならない。2026-12-25までは、確かめて合っていなかった時・疑いがある時・測ったら怪しかった時（`kRecalibrationSuspectContentPolicy`＝`reject`）も確定させなかった。
2. 確かめられなかった時（目印が足りなくて測れなかっただけで、合っていない印が何も無い時）は、警告を見た上で人が「未確認のまま使う」を押して確定できる（`kRecalibrationUnverifiedPolicy`＝`confirm_with_warning`）。「目印が足りない」の組は`content_registration::AssessEvidenceShortage`の1か所で決める。理由が1つでも組の外にある時、理由が空の時、知らない符号の時は疑いの区分になる。（追記 #470、2026-12-28: 疑いの区分でも、候補があれば上の1のとおり警告つきで出す。）
3. 撮影ごとの範囲を超えて作り直す時も、2と同じに警告つきで確定できる（「ADR-0048の所有者の要件と決定」の7）。
4. 「未確認のまま使う」は既定のボタンにしない（Enterで押されない）。押した後は、画面に「未確認の校正」と出し続ける。
5. 見本の継ぎ目が線に届かない時（ADR-0050決定6の追記から移した。「ADR-0048の所有者の要件と決定」の6）: 開発用プレビューの校正の見本で、2つの位置の確かめ（新しいprofileでの確かめの推定と、見本の推定）がどちらも`verified`で、見本の継ぎ目が線に届かない時は、確定させない側に倒さず、人が決める形にする。線に届かないのは、ゲートが継ぎ目のずれの超過を測った時（`gate-line-not-met`。測れた超過だけと言える時に限る）と、線の近くか上の点を測り直しで確かめられず継ぎ目を測れなかった時（`gate-line-unconfirmed`）。画面に線と測れた最大の数、または「確かめられていません」を出した上で、「未確認のまま使う」を押した時だけ確定する。確定の記録（`confirmation.json`）には未確認の印と、その種類（線に届いていない校正か、確かめられなかった校正か）を残す。継ぎ目の線の数字（1 px）とゲートの判定は変えない。どちらかの推定が`verified`でない時、ゲートが動かなかった時、片方のカメラにだけ写る所がある時、測れた超過だけと言えない時は、今までどおり確定させない。範囲の決まり（目安の線3.5°・3.5 cm・3 mmの値と、マットの道の線）も変えない。（追記 #470、2026-12-28: 上の「今までどおり確定させない」時も、候補があれば上の1のとおり警告つきで出す。）切り替えはコードの定数`kRecalibrationLineNotMetPolicy`の1か所（`recalibration_job_core.hpp`）で、詳しい区分は`docs/design/recalibration-from-pair.md`の5節の「確かめられなかった時の扱い」。
6. 3つの方針の定数は、それぞれ`recalibration_job_core.hpp`の1か所にだけ置く。押下・ファイル・環境変数・コマンドラインで変えない。
7. 確定するのは人の押下だけ。「中止」「撮り直す」「やめる」では何も書かない。時間で閉じない。
8. 決める前の画面には、前の校正へボタンで戻せない事を出す（下の「前の校正へ戻す」）。

### 書く順

確定（`ConfirmRecalibration`）だけが設定のフォルダに書く。計算の時にメモリに持った候補を書き、校正の記録のフォルダの写しは読み戻さない。

1. 有効な改訂を読み直し、そのSHA-256が候補の親と同じで、番号が親の次であるかを確かめる。違えば書かない（「条件が変わった」）。
2. 書くバイトが、確かめた候補のバイトとSHA-256のとおりかを確かめる。
3. profileの写しを書く（名前は内容のhash。同じバイトが既にあれば済みとし、違うバイトは断る）。
4. 改訂を書く（排他の`.partial`、読み直し、置き換えない改名）。
5. 読み直して、有効な改訂が候補であるかを確かめる。
6. 校正の記録のフォルダに、確定の記録（`confirmation.json`）を書く。

途中で失敗しても何も消さない。profileの写しだけが残っても、名前が内容なので害は無く、有効な改訂は前のまま。同じ結果で2回確定しようとすると1で止まる。撮影用アプリで使う時の書く順の足し（印を改訂より先に置く）は、下の「撮影用アプリで使う時」の3。

### 未確認の印

- 条件v3の書式に、未確認の印を置く場所は無い（書式は変えない）。
- 今の作り（下の「撮影用アプリで使う時」の3の印に替わるまで）: 確定の記録（`a0.pair-recalibration-confirmation.v1`）に、`unverified`と`unverifiedKind`（`unchecked`・`line-not-met`）、線に届かない校正では見せた最大と線を残す。開発用プレビューは、確定した実行の間は印を出し続ける。起動し直した後は、撮影の記録の根の下を新しい順に探して確定の記録を読み、有効な改訂のSHA-256を名指して`unverified`が真の時だけ出す（`RecalibrationRecordedAsUnchecked`。読む件数と大きさに上限がある）。記録が見つからない時と、未確認の校正の上に手直しの改訂を重ねた時は出ない。

### 記録

- 記録は3種: 推定の記録（1組の道`a0.pair-recalibration-estimate.v1`、マットの道`kMatEstimateRecordSchema`）、校正の報告（`a0.pair-recalibration-report.v1`）、確定の記録（`a0.pair-recalibration-confirmation.v1`）。欄は`docs/design/recalibration-from-pair.md`の6節。
- カメラはaliasだけで書き、基準と対象のカメラの欄は`kReferenceCamera`・`kTargetCamera`からだけ書く（ADR-0045決定4）。記録・画面の文・ログに、パス・機器の識別子・WPD serial digestを書かない。
- 版は、公開のmainに入った後に欄の名前・型・意味を変える時に上げる（設計の6節の「版の決まり」）。
- 校正の取り直しが作る切り出し・見本・中間の画像・報告は、原画像と同じくprivateに置き、commitしない（ADR-0039決定12、AGENTS.md）。原画像は消さず書き換えない。

### 前の校正へ戻す

- 前の校正へボタンで戻す道は、最初の版では持たない（所有者の回答、「校正の段の前の決まりの文の承認」の問い2）。開発用プレビューの今の作りにも、いつもの撮影用アプリの最初の版にも無い。profileが違う改訂へは、今の`rollback`で戻れない。校正がうまくいかなかった時は、もう一度校正する。
- 決める前の画面には「確定すると、前の校正へは今はボタンで戻せません（もう一度校正が要ります）」と出す（開発用プレビューの今の文。`docs/WPD_DUAL_PREVIEW.md`の#434の節）。
- 戻す道（直前の校正と行き来する形。「ADR-0048の所有者の要件と決定」の8）は後の版で足し、その変更で本ADRを改める。後で足す時に設定の置き場の形を変えずに済むように作る。

### 撮影用アプリで使う時（ADR-0050の載せる順の段4）

いつもの撮影用アプリでワンボタン校正を有効にする変更から、次を守る。開発用プレビューは、各項に書いた時まで今の作りのまま。

1. 撮影用アプリに出すのはマットの道だけで、1組の道は開発用プレビューに残す（ADR-0050決定6の「追記（#351・#434、校正の段の前の決まりの文の承認）」）。校正の撮影、条件の改訂を書く入口と設定の置き場、決めた後の合成、校正の時のライブ、置き場の求め方、担当が押さない物は、ADR-0039決定4・12の追記、変更表の`FR-LV-002`の行の追記、ADR-0050決定2・6・11の追記、AGENTS.mdのADR-0050の項に従う。撮影用アプリとCamera Agentの間は、通信v3の任意の操作`calibration`（読む）と任意の押下`Recalibration`（押す）で運ぶ（`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「校正（任意の操作と押下。#351、#439）」。閉じた候補のv4の通信は使わない）。
2. 撮影用アプリで設定を書き換える押下は、「この校正を使う」と「未確認のまま使う」の2つだけ。（#471の追記: 結果の画面の［この位置を校正に入れる］が3つ目になった。ADR-0052）決める前の画面で最初に選ばれているのは「やめる（前の校正のまま）」（所有者の回答、「校正の段の前の決まりの文の承認」の問い2）。
3. 未確認の校正の印は、設定の置き場の条件の隣の小さな記録に、改訂を書く前に置く。確かめた校正にも置く。開発用プレビューと撮影用アプリは同じ読み手で読み、印が無い・読めない時は未確認として出す。手直しのように、profileを変えない改訂を足しても、印は引き継がれる。開発用プレビューがこの印を読み書きするのは、印の読み手を共有にする変更から（遅くとも撮影用アプリで校正を有効にする変更から）で、それまでは上の「未確認の印」の今の作りのまま。
4. 未確認の校正（確かめの記録が見つからない時を含む）が有効な間に作った合成は、結果の画面にそう出し、その撮影の記録にも残す。開発用プレビューは、3の印を読み書きする変更から同じにする（遅くとも撮影用アプリで校正を有効にする変更から）。
5. 実機で初めて押す前に所有者に声をかけ、機体・回数・止める条件を挙げて合図を受ける（ADR-0050の載せる順の後の段落）。
6. 追記（#351、段2の前の決まりの文の承認。ADR-0050の「所有者の要件と決定」の8）: この項は、その変更をmainに入れる前に満たす条件で、入れた時から効く。撮影用アプリで校正を有効にする変更は、Camera Agentが設定の置き場に書く道と、開発用プレビューと撮影用アプリが同じ置き場と同じ読み方を使う事の試験が、securityのレビュー（実装を読みHIGH 0）を通った後にだけmainに入れる（ADR-0050の載せる順の段4の前提）。
7. 追記（#351、段2の前の決まりの文の承認。ADR-0050の「所有者の要件と決定」の8）: この項は、入れた時から効く。担当は、校正の印と印の置き場に触らない（作らない・動かさない・書き換えない・置き換えない・消さない。無いフォルダを作り直す時も、「見つかりません」の札を消す時も同じ）。札を消してよいのは、もう一度の校正だけ。ここで言う印は、今の作りでは校正の記録のフォルダの確定の記録（`a0.pair-recalibration-confirmation.v1`）で、3の印に替わった後はその印。担当は、条件の改訂とprofileの写しを、手で作らず、動かさず、書き換えず、置き換えず、消さない。それらを足すのは、レビューを通した道具（人が押す開発用プレビューの確定と、印を書かないStillReviewの条件の道具`--make-fixed-composite-condition-v3`）だけ。この項は、担当が本物の設定の置き場に書いてよい、という許しを与えない。試験や道具が本物の設定の置き場に間違えて書いた物は、そのまま残して、所有者に知らせる。カメラを使わない試験が自分の一時フォルダに試験の材料として作る印とそのフォルダは、この項の印と置き場に当たらないが、本物の設定の置き場と本物の校正の記録のフォルダの印に担当が触らない事は変わらない（ADR-0050の「所有者の要件と決定」の9）。
8. 追記（#351・#434、写真から測った傾きと置き場の札の決まりの文の承認。ADR-0050の「所有者の要件と決定」の9）: この項は、入れた時から効く。設定の置き場・校正の記録のフォルダ・撮影の記録の根・撮影の止めのフォルダの場所から作った札は、校正の技術情報と同じく手元にだけ置き、Issue・commit・文書に貼らない。2つの画面が同じ置き場を求める事を確かめた証跡としても貼らない。
9. 追記（#351・#434、ADR-0050の「所有者の要件と決定」の9）: `AGENTS.md`のADR-0050の項の(d)の、Camera Agentが条件の新しい改訂を「開発用プレビューと同じに書く」は、同じ形式・同じ名前・同じ確定の手順（上の「書く順」と、本節の3）で書く事を言う。書く関数そのものは、開発用プレビューと別でよい。#471の追記: 手で合わせた位置の改訂は、同じ形式・同じ名前・同じ書く口で書く。校正の報告・印・profileの写しは書かず、書いた後に有効な改訂を読み直して確かめる（ADR-0052）。

### 技術の側で決めた事（所有者の決定ではない）

1. 右の端を測れたと言える誤差の線（`right_edge_error_mm`）は、目安の線と同じ定数に置いた技術の側の値。
2. 継ぎ目の列と出力ラスタの既定（`band_center`・`follow_camera_b`）と、もう一方の値（`keep_previous`・`keep`）を持つ作り。
3. 見本の合成にかけてよい時間は`kRecalibrationSampleWindow`。合格の線ではない。両台撮影の期限（ADR-0039決定3）はシャッターの物で、ここでは使わない。
4. 有効な改訂の手直しが範囲の外に出ている時も、校正のやり直しを始められる。出力ラスタの決め方と位置の変化の基準は、profileの姿勢（0）にする（`docs/design/recalibration-from-pair.md`の5節の「範囲の外に出た手直しから始める」）。
5. 方眼の部品を校正から呼ぶのは、マットの道の受け渡し役だけ。許しの一覧（`CMakeLists.txt`の`A0_GRID_SHEET_TILT_ALLOWED_USERS`）の外のtargetからは呼べない。水準器の「テーブルに対する傾き」の値は、表示とログだけで、校正に入れない（AGENTS.mdの#342の項）。
6. jobは`live_view_stopped`を言われない時は断る。ライブを止めるのは呼び手の仕事。

### 影響と改定の対象

| 対象 | 改める事 |
|---|---|
| ADR-0050決定6の追記（#434） | 本ADRの「人が決める事」の5に移し、元の場所には移した先を書いた（本ADRを入れた変更） |
| ADR-0050決定6の本文、ADR-0039決定12、AGENTS.mdのADR-0050の項の(d) | 「ADR-0048の案。mainに未登録」「its development rule」を、本ADRを名指す形にした（本ADRを入れた変更） |
| ADR-0039決定4・12と変更表の`FR-LV-002`の行、ADR-0050決定2・6・11、AGENTS.mdのADR-0050の項 | 撮影用アプリで使う時の決まりの追記を置いた（本ADRを入れた変更。効くのは各追記に書いた変更から） |
| `docs/design/recalibration-from-pair.md`の5節の終わり（未確認の印）と6節の「版の決まり」 | 印の置き場と読み手を「撮影用アプリで使う時」の3に合わせる変更で改める |
| `docs/WPD_DUAL_PREVIEW.md`の「#434」の節の「未確認の印」 | 同上 |
| `docs/OPERATOR_GUIDE.md` | 撮影用アプリで校正を有効にする変更より前に、校正の節（校正をする時と、付け替え・交換の時の扱い）を足す |

### 範囲外と未決

- 前の校正へボタンで戻す道（上の「前の校正へ戻す」。後の版で足す）。
- 初めての設置、左右のカメラの入れ替え、カメラ本体やレンズの交換。校正のボタンでは直らず、技術担当がレンズの校正からやり直す（所有者の回答、「校正の段の前の決まりの文の承認」の問い3）。
  - 追記（#463、ADR-0051。2026-12-28に所有者が承認）: このうち「左右のカメラの入れ替え」は、同じ2台の本体・同じレンズ・同じズームのままなら、範囲の内に移す。縦に付けて映像を90°ずつ回す時も同じ。撮影用アプリの画面で左右を入れ替え・回転してから、その並びでマットの道の校正を1回行って直す（ADR-0051。マットの道は2台の写像を両方作り直し、レンズの値は親のまま残すため）。この校正が入れ替え・回転の後に結果まで届くかは、実機では確かめていない（※未検証）。1組の道（開発用プレビューの「撮影して校正する」）は、並びが条件と違う間と、今の並び（CAM-Aが左・2台とも0°か180°）以外では、`placement-changed`で断る。初めての設置、本体やレンズの交換、ズームを動かした時は、このまま範囲の外。左右で向きの奇偶が違う並び（1台は横・1台は縦）も、同じマットの道で校正する（ADR-0051の決定5。2026-12-28に所有者が承認）。技術担当の作業（登録のし直し・映像と写真の位置の対応の値の測り直し・アプリの作り直し・レンズの校正）が全部済むまで、つないだ映像と合成は正しくならないので、このアプリでの撮影を待ってもらう手順にする。左右の入れ替えとレンズだけの交換には、アプリが撮影を止める仕組みが無い（本体を替えた時は、ライブが始まらない）。撮影が通れば、原画像は残る。作業の期間と段取りは※要確認。条件の初めの1枚を作る事も、本ADRの範囲の外。
- 校正のボタンで直すのは、同じ2台のカメラの向きや位置が動いた時と、1度外して同じ場所に付け直した時（左右も本体もレンズも同じ）。付け直した時にピントリングかズームが動いていた場合に、校正がそれを見つけて止めるかは※要確認。
- 1組の道を撮影用アプリに出す事。
- レンズの係数を撮影の1組から直す事。
- 4台（2×2）の校正。今は基準と対象の役の定数の1組だけを使う。
- 許容（警告の線）を選ぶ画面。校正は許容を動かさない。
- 校正の組での水準器の測り。校正の直後の水準器は前の値のままで、マットだけで1回撮ると新しくなる（AGENTS.mdの#342の項）。
- 実機での確かめ。撮影用アプリの校正の実機の受入は、ADR-0050の受入の系列で別に承認を受ける。

## ADR-0050: いつもの撮影用アプリ（OperatorShell）を、開発用プレビュー（WpdDualPreview）と同じ仕組みにする

- 状態: Accepted（#351の所有者の回答）。所有者は向きに「はい」と答えた後（「所有者の要件と決定」の2）、決定にしてよいと答えた（同じ節の5）。本ADRの本文と`AGENTS.md`のADR-0050の項は、入れた後に所有者に見せる（所有者の回答の5）。本ADRの変更は文書だけで、コード・試験・書式は変えない。いつもの撮影用アプリの画面は、「載せる順」の段ごとの変更で載せる。
- 決定日: #351の所有者の回答による（日付はcommitの記録による）
- 関連: #351（ロードマップと所有者の決定）、#29〜#34（撮影ダッシュボードの合意済みの配置）、#437（ADR-0046、確定した位置）、#434（ワンボタン校正）、#440（水準器）、#385（継ぎ目のゲート）、#293（リリースの条件D1）、#309（ライブの枠と撮影画像の対応S）、ADR-0033（4節）、ADR-0034（不変条件1）、ADR-0036（決定1の1・4・7・9、決定2の改訂案）、ADR-0037（不変条件9）、ADR-0039、ADR-0044、ADR-0045、ADR-0046、`docs/OPERATOR_UI_SPEC.md`、`docs/WPD_DUAL_PREVIEW.md`、AGENTS.md
- 背景: 開発用プレビュー（`src/phase0/experimental/wpd_dual_preview_*`）では、2台の映像、つないだ映像（C）、自動調整、手で位置を動かすボタン、ワンボタン校正（既定OFF）、水準器が動いている。いつもの撮影用アプリ（`src/m3/OperatorShell`）は、SDKで選んだ1台のライブ（ADR-0035）とCaptureRecoveryOnlyの撮影（ADR-0027）のままで、これらは1つも載っていない。載せるのを止めているのは次の決まり。2台のライブと撮影はADR-0036決定2（保留）とADR-0039（下書き）。合成を操作者の画面に出す事は、ADR-0036決定1の1・7（承認済みのprofileだけで描き、無い間は出さない）、ADR-0033の4節（製品の合成はapprovedだけ、draftは別のexe）、AGENTS.mdの#334の行（承認済みのprofileとproduct-successのStitchJobを作らない）。自動調整と位置のボタンは、ADR-0046とAGENTS.mdの#437の行が開発用プレビューに限っている。水準器はAGENTS.mdの#342の行（開発用）。計算の置き場所は、ADR-0036決定1の9がDLLをWPFから呼ぶ案を採っている。

### ADR-0050の所有者の要件と決定（#351）

1. 所有者がはじめから求めている事（所有者の言葉）:
   > ・合成が正しくできること（映像マージでずらしたら、画像マージもその分ずれるという点も含む）
   > ・UI上で正しく動作すること
   > ・水準器が現状あまり正しくないので、カメラ内部の水準器を正しく機能させ、カメラがどのくらい傾いているのか視覚的にわかるようにすること

   「UI」は、いつもの撮影用アプリの画面を指す。水準器で満たす線は「どちらに傾いてるかと今並行だよ　が出せれば満足です」。
2. 問い「いつもの撮影用アプリを、開発用の画面と同じ仕組みにしてよいですか。」への回答: 「はい　そのまま進めて　UI案は確か渡してるはずだよね？」。問いの中身（所有者に見せた文のまま）: 「開発用の画面で動いている 2 台の映像・つないだ映像・自動調整・位置のボタン・ワンボタン校正・水準器を、同じ部品のまま、いつもの撮影用アプリに載せる。正式な校正の前でも合成は「未確認」と数字付きで出す。変えない物: 約 0.11 mm の線、止める線 3.5°・3.5 cm・3 mm、一台での撮影。決まりの英文は入れる前に見せる。」（止める線の3つは、カメラの傾き3.5°、図面の下が削られる幅3.5 cm、右の端の食い違い3 mm。約0.11 mmの線は#385。）
3. 調整が入る場所（所有者の言葉）: 「ワンボタン調整→（ここではもう自動で調整されない）→撮影準備　のフローだからね。　映像や画像が常に動いちゃったら意味がないから、ある程度決まった場所で調整が入らないとだめだと思う。」
4. 載せる画面: 所有者の画面の案は#29に記録した撮影ダッシュボード（左に大きなステージ、右に拡大・フォーカス・アクション、上にタイトルバーとメニューバー）で、#29〜#34で実装済み。仕様は`docs/OPERATOR_UI_SPEC.md`の「画面構成」。
5. 決定にしてよいかの回答と、載せ始める時期（所有者の言葉）:
   - 問い「この 3 つ（撮影用のアプリを開発用の画面と同じ部品で 1 段ずつ動かす／撮影用のアプリで 2 台の映像を出す／撮影用のアプリで両台撮影をして PC に保存する）を『決定』にしてよいですか」と、問い「つないだ映像は、今は数 px のずれが残り『未確認』と出る状態です。この状態のまま、撮影用のアプリにも『未確認』と数字付きで出してよいですか」への回答: 「それははいでok」。3つは本ADR、ADR-0036決定2、ADR-0039に当たる。
   - 載せ始める時期と、画面の案に無いボタン: 「UIへの移植は開発画面で納得の行くものが出来たら始めたい。　モック案は古いので、ないボタン等があれば近しいところに追加してもらってokって感じではある」。続けて「（前略）作業を続けつつ、　UI統合に向けて動いてほしくて、移植できるものは素直に移植、Claudeで判断できる限りボタンを増やしたりするのは作業して良くて、判断に困るものがでたものを明日の朝確認できるようにしたい」。
   - 順番: 「使ってよいです。　ただ、UI統合後はすべてマージされた状態のものを使いたいので、その辺の作業が終了し、すべてメインマージが終わってから作業してほしい。」
   - 線の厳しさ: 「厳しさのけんに関しては、アプリリリースには関係ないものとします。（現状厳しすぎて画像出力が出来ないわけではないので）」。線の厳しさを設定で選べるようにする検討は、リリースの範囲の外に置く（「範囲外と未決」）。線の数字は変えない。
   - 決まりの文を入れる事: 問い（要旨）「今夜に限り、決まりの文（AGENTS.mdと決定の記録）を、担当の判断で入れてよいですか」を含む3つの問いを一度に伺い、回答は「すべてok」。許しはその夜に限る。入れた文は後で所有者に全部見せる。
6. ワンボタン校正の見本の継ぎ目が線に届かない時の扱い（#434）: 問い「校正の見本で、継ぎ目のずれが基準（1 px）を超えたと測れた時や、測れない所がある時でも、『使えない』とは出さず、数や『確かめられていません』を画面に出した上で、『未確認のまま使う』を押せば使える形のままでよいですか（基準の数字そのものは変えない）」への回答: 「はい　そのまま進めて」。決まりの形は、ADR-0048の「人が決める事」の5（元は決定6の追記）。
7. ワンボタン校正をいつもの撮影用アプリで使う時の決まりの文（#351・#434）: 承認の記録はADR-0048の「校正の段の前の決まりの文の承認」。本ADRでは、決定2・6・11の「追記（#351・#434、校正の段の前の決まりの文の承認）」に入れた。
8. 段2の前の決まりの文の承認（#351）: いつもの撮影用アプリで段2（つないだ映像・手で位置を動かすボタン・水準器）を有効にする前に、所有者に1枚を見せた。1枚には、下の問い1〜3と、決まりの文11本の要点の表と、11本の和文の全文（下の表の和文の欄）への案内を載せた。札の1句は、問い1の中に「1番の文に足す」と文で示した。
   1. 問い「段2の決まりの文11本を、1枚のとおりに入れてよいか」。1番の文に「値の要約の札も、値と同じく公開の場に書かない」の1句を足す。
   2. 問い「実測の値が入ったカメラ用プログラムは、このPCの中だけで使う、という決まりでよいか」（11本の6番）。
   3. 問い「つないだ映像の画面の上に『つないだ映像／カメラごと』の切り替えを置いてよいか」（画面の写しを添えた）。

   所有者の答え: 「進めておいてください」。その後の、1枚の問いをどれもおすすめ（「はい」）でよいかの確かめ（同じ確かめの中に、本ADRと別の件の問いが1つあった）への答えは「うん」。1と2により、11本を下の表の入れ先に入れた（各所の「追記（#351、段2の前の決まりの文の承認）」）。3は「範囲外と未決」の追記に入れた。所有者が選んだのは、切り替えを置く事まで。既定・自動では切り替えない・「カメラごと」の間は手の刻みを押せない、の細目は、設計の側の裁きと前からの決まり（#29の手動の切り替えだけ、`docs/OPERATOR_UI_SPEC.md`の自動切替をしない）から入れた。段2を有効にするのは段2の変更で、実機で使う時の合図は「載せる順」の後の段落のとおり。

   | No. | 所有者に見せた和文 | 入れた先（英文は`AGENTS.md`の文の頭） | 和文より狭めた句（広げた句は無い） |
   | --- | --- | --- | --- |
   | 1 | 映像と写真の位置の対応の値（カメラごとに測った値）は、公開のリポジトリ（履歴付きのファイル置き場）に書かず、この PC の組み立ての設定にだけ置く。組み立ての時に値を書いたファイルは、その組み立ての置き場の中に置いたまま、PC の外に出さず、変更の履歴にも入れない | `AGENTS.md`の"The measured Live View-to-capture correspondence S"、ADR-0036決定1の2の追記 | 「この PC」を、値を測った操作PC-1と名指した。build/referenceに置かない（前からの句） |
   | 札 | 値の要約の札も、値と同じく公開の場に書かない（1番に足した1句） | 同上の"Like the values, the eight-digit label" | 公開の場を、このリポジトリとIssueと書いた |
   | 2 | この値を読んでよいのは、開発用の画面と、撮影用アプリのカメラ用プログラム（とその組み立ての時の検査）だけ。試験用のプログラムと部品は読まない | 同上の"Only the development preview executable" | カメラ用プログラムを、Nikon SDKを読まない物に絞った |
   | 3 | カメラ用プログラムを値ありで作る時は、横で使う開発用の画面と同じ値を入れる。ログ（動作の記録）に出る値の要約の札（8 桁）を、実機で初めて使う前と、値を変えるたびに、人が見比べる | 同上の"When the camera agent is built with the values" | なし |
   | 4 | 値の無い組み立ては名目の値で描き、ログにそう出す。撮影用アプリは、画面にもそう出す | 同上の"A build without the values" | 画面に出すのは、段2を有効にする変更から（1枚の「いつから効くか」の欄） |
   | 5 | この値が変えるのは、つないだ映像の画素（点）の置き場所だけ。段を開く事・押せる事・撮影・「未確認」の札には効かない。値そのものは、ログ・画面・通信に出さない | 同上の"S changes only where" | 通信を、Camera Agentのパイプと書いた |
   | 6 | 値の入ったカメラ用プログラムはこの PC の中だけで使い、ほかの PC には、値を入れずに作った物を使う（問い 2） | 同上の"A camera agent that carries the values" | 「この PC」を操作PC-1と名指した |
   | 7 | カメラ本体を替えた時と、左右のカメラ本体を付け替えた時は、値を測り直して、値を入れたプログラムを全部作り直す | 同上の"When a camera body is replaced" | なし |
   | 8 | 撮影用アプリのつないだ映像の帯には、少なくとも次を出す。「未確認」の札。位置の出どころと、手で動かした量。映像の継ぎ目のずれは、この画面では測らない事。撮影の継ぎ目の線（約 0.11 mm）と、撮影の前はまだ撮影していない事。値が名目の値か試験の値の時は、その事。文と数はカメラ用プログラムの中で作り、画面は言い換えない。撮影と保存が入るまでは、撮影用アプリは、つないだ映像の位置と継ぎ目のずれを、映像からも写真からも測らない | 本ADRの決定4の追記（和文だけ） | 帯に出すのは、段2を有効にする変更から |
   | 9 | 撮影用アプリのカメラ本体の水準器の行は、カメラ本体が水平に近いと言う時だけ、左右と前後の数を出す。それ以外の時（吊り下げの台でレンズが下を向いている時を含む）は、量・向き・平行に触れない決まった 1 文だけを出す。カメラ本体の値からは、どの時も「平行」と出さない | 本ADRの決定7の追記（和文だけ） | 段2を有効にする変更から |
   | 10 | 撮影用アプリで校正を有効にする前に、カメラ用プログラムが設定の置き場に書く道と、2 つの画面が同じ置き場と同じ読み方を使う事の試験に、安全を見る役の AI の確かめ（重い問題 0）を通す | `AGENTS.md`の"The change that enables the one-button recalibration"、本ADRの載せる順の段4の前提、ADR-0048の「撮影用アプリで使う時」の6 | 確かめを、securityのレビュー（HIGH 0）と書き、その変更をmainに入れる前の条件にした |
   | 11 | 担当は、未確認の校正の印と印の置き場に触らない（作らない・動かさない・書き換えない・消さない。「見つかりません」の札を消す時も同じで、札を消せるのはもう一度の校正だけ）。合成の条件の新しい版と、カメラごとの写り方の設定の写しは、確かめ済みの道具でだけ足し、手で触らない。試験や道具が本物の設定の置き場に間違えて書いた物は、そのまま残して、持ち主に知らせる | `AGENTS.md`の"Agents never touch the calibration marks"、ADR-0048の「撮影用アプリで使う時」の7 | 印を、今の確定の記録と後の印の両方と名指し、確かめた校正の印も含めた。禁じる事に、置き換えと無いフォルダの作り直しを足した。道具を2つ名指した。担当に書く許しを与えない事を書いた |

   整合の直し（所有者の承認の外）: 同じ変更で、11本と前からの決まりに合わせるために、次を直した。決まりの中身は変えていない。本ADRの載せる順の段2と段3の行（自動調整と、写真から測った向きと平行の置き場所）、ADR-0036決定1の6の追記（決まった先を指す）、`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V1.md`と`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V2.md`の状態の行。

   6番は、今は文だけで守っている。値の入ったCamera Agentと入っていない物を見分ける仕組みや、ほかのPCへ写す事を止める仕組みは無い。
9. 写真から測った傾きと置き場の札の決まりの文、写真からの直しの実装の状態の行、校正の決まりの読み方2つの承認（#351・#434）: 所有者は先に、いつもの撮影用アプリの水準器を「マットだけを撮った写真から測った傾き（どちらへ傾いているか・平行か・測った時）」で段3から出す事に「おすすめで」と答えた。その時、決まりの文そのものは入れる前に見せると伝えた。測った時の言い方を「写真を撮ってからの経過」に替える事は、段3の決まりの文の承認で答えを受けた。その後、下の5本の和文を1枚で見せた。1と3は見せるだけで、2・4・5は問い（おすすめはどれも「はい」）。所有者の答えは「すべておすすめで進めてください」（はい、おすすめのとおり）。これにより、下の表の入れ先に入れた。

   | No. | 所有者に見せた和文 | 入れた先 |
   | --- | --- | --- |
   | 1 | 撮影用アプリでも、開発用の画面と同じ部品で、2 台で撮った後に 1 組につき 1 回測ります。出すのは、どちらへ傾いているか、平行か、何分前の写真で測ったかです。校正の撮影と 1 台だけの撮影では測りません。傾きは表示だけに使い、撮影してよいかの判定や合成には使いません | `AGENTS.md`の#342の項の最後の文と、ADR-0050の項の(e)、本ADRの決定7の追記（決定7の本文の「判定に使うか」と「範囲外と未決」の行も、この追記に合わせた） |
   | 2 | 置き場の場所から作った札も、公開の場に貼らない決まりを足す。校正の記録や設定をしまうフォルダの場所から作る 8 桁の札を、Issue や変更の記録に貼らない | `AGENTS.md`の"The recalibration's technical details"、ADR-0048の「撮影用アプリで使う時」の8 |
   | 3 | 写真で位置を直す決まりの「どこまで作ったか」の行を、今の作りに合わせる | ADR-0046の改定案2の節の「実装の状態」の行 |
   | 4 | 決まりの「開発用の画面と同じ書き手で書く」を、「同じ形式・同じ名前・同じ確定の手順で書く」と読む（書く関数そのものは別） | `AGENTS.md`のADR-0050の項の(d)の"the same format, the same names and the same confirmation steps"、ADR-0048の「撮影用アプリで使う時」の9 |
   | 5 | 試験が一時フォルダに作る作り物の「未確認の印」は、「担当は印に触らない」の対象の外と読む | `AGENTS.md`の"Agents never touch the calibration marks"の続きの文、ADR-0048の「撮影用アプリで使う時」の7の最後の文 |

   4と5は決まりの読み方を文にしたもので、担当が本物の設定の置き場と本物の校正の記録のフォルダの印に触らない事と、Camera Agentが開発用プレビューと同じ形式・同じ名前・同じ確定の手順で書く事は変わらない。
10. 撮影用アプリのライブの映像からの［自動調整］（#351・#437、2026-12-07の所有者の決定）: 問い「ライブの映像からの［自動調整］ボタンも、撮影用アプリに要りますか？」への所有者の回答は「はい」。これで、決定5の追記（ADR-0046の改定案2・#437）の「推定のボタンを持たず、ライブを始めた時にも推定しない」と、`AGENTS.md`のADR-0050の項の(c)の同じ例外は、所有者が改めた。続けて下の和文を見せ、問い「この形に書き換えてよいですか？」への所有者の回答は「はい」。
   > 撮影用アプリにも、開発用の画面と同じ［自動調整］を入れます。
   > ・アプリでいちばん最初にライブを始めた時と、校正を変えた後に最初にライブを始めた時に 1 回、映像からカメラの位置を合わせます。あとは［自動調整］を押した時だけ合わせ、勝手には動きません。
   > ・手で直した後でも、［自動調整］を押すと映像から合わせた位置に置き換わります（開発用の画面と同じです）。
   > ・合わせている途中に撮影を押すと、合わせる前の位置で撮ります。途中でライブを止めた時は、次にライブを始めた時に 1 回だけ続けます。
   > ・撮影の後に写真でずれを直す働きと［自動に戻す］は、今のままです。カメラに送る命令は増えません。

   入れた先: `AGENTS.md`のADR-0050の項の(c)と操作の列、本ADRの決定5の追記2・決定11の追記2・載せる順の段2と段3の行、`docs/OPERATOR_UI_SPEC.md`の段2のステージの節とADR-0050の改定の段落。和文より広げた句と狭めた句は無い。和文の外から入れたのは次の2つで、どちらも前からの決まりに合わせた物: 推定はCamera Agentの中で開発用プレビューと同じ共有の部品で行い、撮影用アプリの画面は押下を送って返ってきた文を出すだけ（決定2）。撮影用アプリでこの推定を有効にする変更は、securityのレビュー（実装を読みHIGH 0）を通り、ライブで決めた位置がそのまま写真の合成に使われる事と、開発用プレビューと撮影用アプリが同じ映像で同じ位置になる事の試験が通った版にだけ入れる（決定2の一致の試験。securityのレビューの形は段1・段4と同じ）。
11. 撮影用アプリの「設置・校正」からのカメラの設定の書き込み（#351・#416、2026-12-07の所有者の決定）: 所有者は先に「基本的には開発画面で調整してた内容はすべてuiに落とし込みする必要があると思ってください。」と述べた（「ui」は撮影用アプリ）。その洗い出しで入れる順の2番目が、この書き込み。本項が決まりにするのは、カメラの設定の書き込みだけ。問い「決まりの文を、この形に書き換えてよいですか？」と下の和文を見せ、所有者の回答は「はい」。これで、決定9の「設定の書き込み（ADR-0038・0041。段Cは別に決める）…は開発用に限る」と、`AGENTS.md`のADR-0050の項の"camera-setting writes ... stay development-only"は、所有者が改めた。ADR-0038の段C（本番の画面での書き込み）は、この決定で決めた。
   > 撮影用アプリの「設置・校正」から、開発用の画面と同じ「カメラの設定」を使えるようにします。
   > ・書けるのは、左右それぞれの ISO・シャッター速度（1 秒まで）・絞り・ホワイトバランス（晴天・曇天などの種類だけ）・測光の 5 つです。カメラが受け付けると答えた値の中から選ぶだけで、数を打ち込む欄はありません。露出モード・画質・記録先・カードなどは書きません。
   > ・書くのは、ライブを止めている間に、確認の画面で［書き込む（1回だけ）］を押した時だけです。撮影中・記録先の準備中・ピント合わせの途中は書けません。右（B）を先に、左（A）を最後に書き、各項目は 1 回だけ送って、送り直しや元に戻す事はしません。
   > ・書いた後はカメラから読み直して確かめます。違っていた・確かめられなかった時はそこで止めて残りは送らず、［設定を読み直す］で合っていると分かるまで撮影を止めます（アプリを閉じても止めたままです）。
   > ・設定が変わると前の［この設定で承認］は使えなくなるので、次の撮影の前にもう一度承認してもらいます。左右で値が違う時は、今と同じく警告を出して撮影できます。

   続けて、問い「実機で初めて試す時期を、撮影の確認と同じ回の後半にしてよいですか？」への所有者の回答は「はい」。前の決まりの案（ADR-0038の段Cの前提条件の2）は「撮影用アプリの撮影の実機の確認が全部済んでから」だった。撮影用アプリの撮影を実機で確かめる回で、撮影の確認（アプリで撮影・画像のマージ・映像でずらした分だけ画像もずれる事・画像の出力）を先に済ませ、書き込みはその回の後半に初めて試す。問いに添えた、初めて使う時の手順の案は次のとおり。読むだけ → 右の ISO を今の値の隣の 1 段に（1 件）→ 左の ISO（1 件）→ 左の設定を右に写す（5 件まで）→ 選んだ値で元に戻す（10 件まで）。合わせて 20 件まで。「一致」以外が出たら、その日の書き込みはやめる。押すのはすべて所有者。実機で使う回ごとの所有者の合図（本ADRの「載せる順」の後の段落）は、これとは別に変わらない。

   入れた先: `AGENTS.md`のADR-0050の項の(g)と操作の列、#416の段Bの項の終わり、`Do not change firmware or camera settings`の文、ADR-0041の例外の項と記録先の準備の例外の項の頭。本書の決定9の追記・決定11の追記3・載せる順の後の追記、ADR-0023の追記2、ADR-0038（所有者の決定の追記、決定1の段Cの追記、外す規則の表の後の追記、段Cの前提条件と論点の追記、改定の対象の追記、範囲外と未決の追記）、ADR-0039の記録先の準備の節の追記、ADR-0041（状態の行と範囲外と未決の追記）。`docs/OPERATOR_UI_SPEC.md`の画面構成の節とメニューバーの表、`docs/OPERATOR_GUIDE.md`の2章の手順の行・新しい道の節の「カメラの設定」・10章の表。和文より広げた句と狭めた句は無い。和文の外から入れたのは次の3つで、どれも前からの決まり（決定2、ADR-0038の段Cの前提条件の(a)・(g)・4）に合わせた物。
   1. 書く処理はCamera Agentの中で、開発用プレビューと同じ共有の部品で動く。撮影用アプリの画面は表示と押下の受け渡しだけで、画面からCamera Agentへ設定の値そのものは送らない。送るのは、どの台の・どの項目の・一覧の何番目か、だけ。番号を値に戻すのは、Camera Agentが自分でカメラから読んだ一覧。
   2. 既定のbuildには書き込みの処理を入れない。入れるのは専用のbuildの時だけ。
   3. 撮影用アプリで書き込みを有効にする変更は、securityのレビュー（実装を読みHIGH 0）を通り、開発用プレビューと撮影用アプリが同じ読みと同じ選択から同じ計画・同じ書き込み・同じ文になる事の試験が通った後にだけ、mainに入れる。
   - 追記（#458、2026-12-16の所有者の決定。下の23）: 和文の4つ目の行の「設定が変わると前の［この設定で承認］は使えなくなるので、次の撮影の前にもう一度承認してもらいます」は、所有者が改めた。設定が変わった後も撮影は止めず、シャッターを渡した時は結果に警告の行を出す。承認し直すかは操作者が選ぶ。書き込みが確かめた一致で終わらなかった時の止め（和文の3つ目の行）は変えない。和文は当時の決定の記録として残す。
12. 撮影結果で継ぎ目の線を出す場所（#351・#418、2026-12-08の所有者の決定）: 11の所有者の言葉（開発用の画面で調整していた事は撮影用アプリに入れる）に沿って、開発用の確認の窓（StillReview）で保存JPEGの継ぎ目を原寸で見る操作を、撮影用アプリの撮影結果に入れる。前からの決まり（`docs/OPERATOR_UI_SPEC.md`の段2のステージの節の「撮影結果と保存画像には線を入れない」）では、撮影結果に継ぎ目の線を出す場所が無かった。問い「継ぎ目の線は［詳細確認］の窓の中だけに出す、と決まりの文を書き換えてよいですか。」（設計の側の元の言い方は「撮影結果の画面に［詳細確認（継ぎ目・原寸）］というボタンを足して、その窓の中でだけ継ぎ目の線を出せるようにします。決まりの文をこの形に書き換えてよいですか？」）への所有者の回答は「はい」（おすすめが「はい」の問いで、進捗の報告への返事は「おすすめで」）。入れた和文は次のとおり（問いの中身を文にした物）。この和文の4行と、下の「和文の外から入れたのは次の2つ」の2つは、2026-12-08に所有者へ「こう変えます（違えば言ってください）」の形で見せた。それへの返事（異論も承認の言葉も）は、まだ無い。
   > 撮影用アプリで撮影結果に継ぎ目の線を出せるのは、撮影結果の［詳細確認（継ぎ目・原寸）］の窓の中だけです。
   > ・線ははじめは出さず、窓で「継ぎ目を表示」を押した時だけ画面に重ねます。
   > ・保存する画像にも出力する画像にも、線は入れません。
   > ・開発用の画面の今の決まりは変えません。

   入れた先: `docs/OPERATOR_UI_SPEC.md`の段2のステージの節の「つないだ映像の欄」の線の項（例外の2文を足した）と、同じ節の後の「撮影結果の［詳細確認（継ぎ目・原寸）］の窓」の節、本ADRの載せる順の段3の行。`AGENTS.md`には線を出す場所の決まりの文が無いので変えていない。つないだライブ映像の線（「表示」の「継ぎ目の線」）の決まりは変えていない。和文より広げた句と狭めた句は無い。和文の外から入れたのは次の2つで、どちらも前からの決まりと設計の側の裁きに合わせた物。
   1. 線の列はカメラ用プログラムの答え（`seamView` の `seam.column`、上中下の時は各範囲の `seamIndex`）で、WPFは列を作り直さない（決定2、`AGENTS.md`のADR-0050の項の(f)）。
   2. 窓には保存・書き出し・写しの操作を置かない。
13. 校正をやり直した直後の図面の写真の合成（#351・#439、2026-12-08の所有者の決定）: 問い「校正をやり直して［この校正を使う］を押した直後に出る図面の写真は、新しい校正の位置そのままで合成し、そのあと映像が最初に映す位置とそろえる形でよいですか？」への所有者の回答は「はい　両方とも」。入れた先: 本ADRの決定6の追記（#351・#439、決めた後の合成）。
   - 回答の「両方とも」は、同じ時に伺った別の問いと合わせた返事。別の問いの扱いはまだ決まっていないので、この項には書かない。
14. 撮影用アプリの片台撮影（#351、2026-12-09の所有者の決定）: 所有者は先に「基本的には開発画面で調整してた内容はすべてuiに落とし込みする必要があると思ってください。」と述べた（11）。2026-12-09に、下の和文と書き換える所の3つを所有者に見せ、問い「片台撮影の決まりの文を、上の内容で AGENTS.md と docs に書き入れてよいですか？」への所有者の回答は「どうぞ」。
   > 撮影用アプリに、開発用の画面と同じ［CAM-A だけ撮影・保存］［CAM-B だけ撮影・保存］を入れます。
   > ・2 台ともつながり、両方のライブが動いている時だけ押せます。押せる条件は［撮影］と同じです。
   > ・シャッターを送るのは、選んだ 1 台に 1 回だけです。撮る前の確かめ・撮影の設定の承認・撮影の止め・180 秒の期限・送り直さない事は、2 台の撮影と同じです。
   > ・撮った 1 枚は保存するだけで、合成・出力・校正・傾きの測り・位置の直しには使いません。結果で選べるのは［撮り直す］だけです。失敗した 2 台の撮影の片方を埋める事にも使いません。
   > ・1 台だけをつなぐ使い方（SingleCamera）は今のまま変えません。

   見せた書き換える所の3つ:
   > 1. 「二台つないでいる時に片方だけを使う運用は許可しない」→「上の形の片台撮影だけは除く」
   > 2. 撮影用アプリで許している撮影は「2 台の撮影だけ」→「2 台の撮影と、上の片台撮影」
   > 3. 以前「変えない物」に挙げていただいた「一台での撮影」は、1 台だけをつなぐ使い方の事と読み、今回の片台撮影はそれに当たらないと読みます

   3の「一台での撮影」は、2の問いの中身の「変えない物」の語で、決定8の「一台での撮影（`SingleCamera`。…）」と同じく、1台だけをつなぐ使い方（`SingleCamera`）と読む。片台撮影は`DualCamera`の中の操作で、それに当たらない。和文のボタンの名は、画面の文（カメラ用プログラムの`capture_stage_text.hpp`の`DescribeOneCameraButton`が作る「CAM-A だけ撮影・保存」「CAM-B だけ撮影・保存」）と同じ。

   入れた先: `AGENTS.md`の開発用の二台のライブの項の最後の文、ADR-0050の項の(a)・(f)と操作の列。ADR-0023の追記3、本ADRの決定3の追記、決定11の追記4、載せる順の後の追記2。`docs/OPERATOR_UI_SPEC.md`の表示の切り替え・片台撮影の節・常時禁止、`docs/OPERATOR_GUIDE.md`の表示の切り替えの表・片台撮影の節・8章の基本の決まり。和文より広げた句は無い。和文の外から入れたのは次の3つで、どれも前からの決まり（決定2、ADR-0039、`docs/OPERATOR_UI_SPEC.md`の常時禁止の「過去の片側画像との自動ペア」）に合わせた物。
   1. 撮影の道はADR-0039の両台撮影と同じ部品を通し、撮る前の読むだけの確かめは2台とも行う。撮らない側にはシャッターも取り込みの命令も送らない。シャッターの直前の承認の確かめは、選んだ1台のシャッターの直前に行う。
   2. 計算と画面の文はCamera Agentの中で作り、画面は表示と押下の受け渡しだけ。コマンドラインと自動の入口は作らない。
   3. 有効にする変更は、securityのレビュー（実装を読みHIGH 0）を通り、開発用プレビューと撮影用アプリの片台撮影が同じ部品で同じ命令の並び・同じ保存・同じ文になる事の試験が通った後にだけ、mainに入れる。
     - 追記（#426、2026-12-28）: 一致の範囲は、決定3の追記（#351）に足した#426の追記のとおり。optionを入れたCamera Agentの撮影が違ってよいのは、「所有者の要件と決定」の28に並べた所だけ。
   - 和文の「押せる条件は［撮影］と同じです」と今の実装の違い（実装の事実。所有者の決定ではない。※要確認）: (1) ボタンは「カメラごと」の表示の各カメラの欄にあり、その表示の時だけ押せる（［撮影］は「つないだ映像」の表示の時だけ押せる。`src/m3/OperatorShell/ViewModels/WpdCaptureStageViewModel.cs`の`OneCameraGate`）。(2) 合成を作らないので、つないだ映像が今の位置で描けるのを待たない（`wpd_camera_agent_v3_session.hpp`の`CaptureKind::one_camera`）。ほかの断りは［撮影］と同じ関数（`CaptureRefusal`）で決め、2台とも新しいframeが届いている事を求める。この2つを決まりの文に入れるか、実装を和文に合わせるかは、所有者に聞いて決める。決まりの文（`AGENTS.md`のADR-0050の項の(a)）は和文のまま「［撮影］と同じ条件」と書いた。
   - 追記（#458、2026-12-16の所有者の決定。下の23）: この項のうち次の3つは、所有者が改めた。和文と「和文の外から入れたのは次の3つ」の文は、当時の決定の記録として残す。
     1. 和文の3つ目の行の「撮る前の確かめ・撮影の設定の承認…は、2 台の撮影と同じです」と、和文の外から入れた1の「撮る前の読むだけの確かめは2台とも行う」「シャッターの直前の承認の確かめは、選んだ1台のシャッターの直前に行う」: 撮る側の確かめは2台の撮影と同じに全部残す。撮らない側も開いて確かめて閉じるが、止めるのは止めの記録（読めない記録を含む）・知らせ・登録の照合・閉じの確かめ・通信の失敗の時と、期限・止める押下・登録のdigest・#416の設定書き込み後の止めの時だけ。準備中・ピント・ライブ表示中・画質・大きさ・記録先・承認・左右の決まりでは止めない。片台撮影は承認の記録を読まず、警告も出さない。
     2. 和文の4つ目の行の「撮った 1 枚は保存するだけで、合成・出力…には使いません。結果で選べるのは［撮り直す］だけです」: 撮ったままの写し（再圧縮しない）を、結果の画面の［元の画像を出力する］で出力できる。合成・校正・傾きの測り・位置の直し・失敗した2台の撮影の片方を埋める事には、今後も使わない。
     3. 撮らない側に送る物は、開く・読むだけの確かめ・閉じる、だけのまま。撮らない側の設定の11項目は読まない。
   - 追記（#460・#462、2026-12-16の所有者の決定。下の25）: 和文の2つ目の行の「2 台ともつながり、両方のライブが動いている時だけ押せます」は、所有者が改めた。ライブを始めた時に登録の2台のうち1台だけが見つかった時は、その1台のライブが動いている時に、その1台のボタンを押せる。見つからなかったカメラ（いない本体）は開かず、何も送らず、止めの記録も作らない。前からある止めの記録は今どおり読み、止めがあれば片台撮影も止める。和文は当時の決定の記録として残す。
15. 撮影用アプリのつないだ映像で両台のAF枠を動かす事と、ダブルクリックのAF（#442、2026-12-10の所有者の決定）: 所有者の要望（原文）: 「両台のカメラフォーカスを１つの□で扱えるようにしてほしいです（要はその□に合わせて、両台のカメラフォーカスを移動できるようにしてほしい）。…その映像の真ん中にフォーカスしたい時は 左のカメラは右側にフォーカスが寄って、右カメラは左にフォーカスが寄るイメージ…後はフォーカスをあわせる位置をダブルクリックでそこにフォーカスが合うようなショートカット？が入るとなお良いです。」。問い「片方のカメラにしか写っていない場所を押した時はどうしますか」への回答は「近い端に寄せる」。問い「クリックの割り当て」への回答は「クリック=枠、ダブル=枠＋AF」。
   続けて下の和文を見せ、問い「決まりの文を、この形に書き換えてよいですか？」への所有者の回答は、2026-12-10に「はい」（この内容で文書に入れてよい）。
   > 撮影用アプリでも、AF の枠を動かせるようにします（専用の版の時だけ）。
   > ・つないだ映像を 1 回押すと、両台の AF の枠をその場所へ動かします。その場所が写っていないカメラは、同じ高さで一番近い写っている所へ動かします。
   > ・1 回のクリックで、1 台へ送る枠の移動は多くて 1 回です。並べて待たせず、送り直しません。
   > ・ダブルクリックの 2 回目は「枠が動いた後に AF を 1 回」の合図です。枠が置けたと本体が答えたカメラにだけ、AF を 1 回送ります。断られた・送れなかった・結果が分からない時は AF を送りません。2 回目を押さない限り、枠の移動の後に AF はしません。
   > ・人が押した時のほかに、アプリが枠を動かす事はありません。結果が分からない時は、送り直さずに両方のライブを止めます。MF の時と撮影の間は送らず、設定は書きません。
   > ・担当は、カメラごとの映像もつないだ映像も、自動の操作で押しません。カメラごとの映像を押して 1 台だけ動かす入口は残します。

   これで、決定9の「AF枠の移動…は開発用に限る」、ADR-0036決定2の2の同じ句、`AGENTS.md`のADR-0050の項の(f)の"The AF-frame move (0x9205) ... stay development-only"は、所有者が改めた。今よりゆるめた句は次の4つ。(1) 1台のそのカメラ自身の映像の上に、つないだ映像の上で両台を足した。(2) 押した点が写っていないカメラは、同じ高さで一番近い写っている所へ動かす（押した点そのものではない所へ枠が行く）。(3) 移動の後に自動でAFしない、に、人が2回目を押した時だけ1回を足した。(4) 1回の押下で選んだ1台に1回、に、つないだ映像の2回目の押下は各台に1回を足した。

   入れた先: `AGENTS.md`の#331の項、#426の項、ADR-0050の項の(f)と操作の列。ADR-0036決定2の1-aの拒否する物の例の一句、決定2の2の追記と表の行、本ADRの決定9の追記2・決定11の追記5。`docs/OPERATOR_UI_SPEC.md`のフォーカス操作、`docs/WPD_PREVIEW_FOCUS.md`の#426の節と撮影用アプリの節、`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`のAF枠の移動の節とつないだ映像のAF枠の節。和文より狭めた句は次の3つ（広げた句は無い）。その高さにそのカメラが写す所が無い時は、そのカメラの枠を動かさず理由を出す。同じダブルクリックの3回目以降は何も送らない。撮影用アプリでつないだ映像からの最初の移動と最初のAFには、それぞれ所有者の合図が要る。和文の外から入れたのは次の2つで、どちらも前からの決まり（決定2）に合わせた物。
   1. 押した点から各カメラの点を求める事、移動とAFを決めて送る事、画面の文を作る事はCamera Agentの中で行う。WPFは押した画素と押下を渡し、答えを描くだけ。
   2. 有効にする変更は、securityのレビュー（実装を読みHIGH 0）を通った後にだけ、mainに入れる。
   - 同じ答えに含めた事: 文書が「AF枠の移動は開発用だけ」のままなのに、撮影用アプリの「カメラごと」の表示で1台の枠を動かす入口（既定OFFの`A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA`）が既にコードに入っていた。この食い違いも同じ変更で直し、「カメラごと」の表示での移動も上の和文の「カメラごとの映像を押して1台だけ動かす入口」として正式に認める事を所有者に伝え、「はい」を受けた。ADR-0036決定2の1-aの「拒否する物の例」の`0x9205`には、普通の入口では拒み、専用の入口だけが通す、の一句を足した。
   - 同じ日に所有者が「はい」と答えた事: (1) 枠の色。各カメラの本体が報告した枠は、本体の合焦の印で色を分ける（印が無い時は赤、有る時は緑、読めない時は灰）。この印は本体の報告で、光学的にピントが合っている事の保証ではない。押した位置の□は、赤と紛れないよう白の点線で描く（実装の決め。所有者が同じ日に「はいどうぞ」と承認した読み上げ用の名前「クリックした位置の枠（白の点線）」に合わせた）。(2) 「カメラごと」の表示の枠も同じ色分けにする（実装の事実: 印は`afArea`の答えに欄を足さず、Camera Agentの別の読み`afAreaMarks`で取る。カメラへは何も送らず手元のheaderを読むだけで、`A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA`の版に一緒に入る。画面は`afArea`と同じカメラのframeの番号が一致した時だけ塗る。欄は`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`）。(3) 画面の文9本を下書きのまま使う（一覧は`docs/OPERATOR_UI_SPEC.md`のフォーカス操作）。
   - 実機では確かめていない（※未確認）: `0x9205`がD810で効くか、端へ寄せた位置を本体が断るか、両台へほぼ同時に送る事、移動の直後にAFを送る事。ダブルクリックの2回目を受ける間（1回目から2秒）は※仮定で、取り決めの文書（`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`）だけに書いた。
   - 追記（#444、2026-12-10の所有者の決定。下の16）: この項のうち、ダブルクリックの2回目のAF（和文の4つ目の行、問い「クリックの割り当て」への回答の「ダブル=枠＋AF」、ゆるめた句の(3)と(4)のうち2回目の押下の部分、狭めた句の「同じダブルクリックの3回目以降は何も送らない」と「最初のAF」）は、所有者が実機で触った後に取り下げた。つないだ映像のクリックで両台の枠を動かす事と、カメラごとの映像のクリックで1台の枠を動かす事は、この項のまま。AF枠の位置でのAFは、16のCtrl+Fで行う。この項の文は当時の決定の記録として残す。
16. 撮影用アプリのCtrl+FのAF、ライブの映像の拡大の吹き出し、2台の道でフォーカスの欄を出さない事（#444、2026-12-10の所有者の決定）: 所有者が実機で15のダブルクリックのAFを触った後の要望（原文）: 「ダブルクリックのAFが絶妙に操作感が悪いです。WクリックでAFを撤廃し、キーボードショートカット（Ctrl+F）で、□がある位置にフォーカスをあわせる　みたいな挙動にしましょう。」「あと、映像にマウスオーバーで吹き出しのようなものを出し、その部分の拡大表示できる機能を追加したいです。拡大率はおまかせします。で、２台体制の時の右カラムのフォーカスは非表示でokです（上記のAFで事足りるので）」。問いへの所有者の答えは、Ctrl+Fは「いつも 2 台とも」、拡大は「ライブの映像だけ」。`AGENTS.md`に入れる英語の文（#331の項・#426の項・ADR-0050の項の(f)）と、新しい画面の文「Ctrl+F: 枠（□）の位置で 2 台とも AF」を所有者に見せ、2026-12-10に3つとも「はい」を受けた。
   決まった動き（撮影用アプリの2台の道`--hardware-dual-wpd`）:
   - つないだ映像の1回のクリックは、両方の枠を動かすだけ。ダブルクリックの2回目・3回目は何も送らない（15のダブルクリックのAFは取り下げ）。カメラごとの映像のクリック（その1台の枠を動かす）は今のまま。
   - Ctrl+Fの1回で、WPFは今あるAFの押下（`AutoFocus`）を、左のカメラ（CAM-A）→右のカメラ（CAM-B）の順に1回ずつCamera Agentへ渡す。送ってよいか・結果の文は、AFボタンの押下と同じ検査でCamera Agentが1回ごとに決める（ADR-0036決定2の2-a）。枠を動かしていなくても、本体が今持っている枠の位置でAFする。つないだ映像の表示でもカメラごとの表示でも同じで、文字を入れる欄にカーソルがあっても効く。
   - 2台目は、1台目の後の最初の状態の読みで、1秒以内で、AFの押下の条件が成り立ったままの時だけ渡す（1秒は、1台目のカメラの答えを受け取った時から数える。キーを押した時からではない。2026-12-12の所有者の答え、#456）。変わっていたら渡さない（ためない・やり直さない）。片方が断られても（例: その本体がMF）もう片方はAFする。結果が分からない時は今までどおり両方のライブを止める。
   - AFの結果と断りの理由は、Camera Agentの文を映像の下に「CAM-A: …」「CAM-B: …」の形で出す。案内の1行「Ctrl+F: 枠（□）の位置で 2 台とも AF」を映像の下に出す（新しい画面の文はこの1本だけ）。
   - 拡大の吹き出し: ライブの映像（つないだ映像・カメラごとの映像）にマウスを乗せると、カーソルの近くに236×236の吹き出しが出て、カーソルの下を映像の画素の4倍で見せる（4倍は仮の値で、見て変える）。映像だけを拡大し（AF枠や線は入れない）、クリックを取らず、カメラには何も送らない。窓の側だけの表示で、撮影後の結果の画像には出ない。限り: ライブの映像そのもの（最大で幅1024画素）を伸ばすだけなので、カメラが送る映像より細かくは見えない。
   - 右の欄の「フォーカス」（見出し・カメラの選択・AF／近くへ／遠くへ）は、2台の道では出ない。近くへ／遠くへは2台の道では押せなくなる。ほかの道は今のまま。
   - Camera Agent（C++）のコードは変えない。撮影用アプリの組み立てでは`A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED_FOCUS`（既定OFF）を使わないので、配るCamera Agentは`FocusAfterJoinedMove`を知らない押下（`UnknownPress`）として断る。ソースと取り決め（pipe・C#の読み書き）は残っている（片付けは#304）。
   - 担当は、実機に対してCtrl+F・クリックを、画面の自動操作・合成したキー・スクリプトで送らない。カメラを使わない試験だけが合成した入力を送る（決定11の追記6）。
   これで、15のうちダブルクリックの2回目のAFの部分は取り下げた（15の追記）。決定9の追記2のうち同じ部分と、ADR-0036決定2の2の追記の同じ部分も、16で改めた（決定9の追記3、ADR-0036決定2の2の追記2）。今よりゆるめた句は次の2つ。(1) 1回の押下で選んだ1台に1回、に、Ctrl+Fの1回の押下は各台に1回のAFを足した（枠を動かしていなくてもAFする）。(2) 2台の道では、フォーカスの欄のカメラの選択を経ずにAFを頼める。狭めた句は次の2つ。(1) ダブルクリックの2回目からAFを頼めなくなった。(2) 2台の道では近遠の微調整の入口が無くなった。
   入れた先: `AGENTS.md`の#331の項、#426の項、ADR-0050の項の(f)と操作の列。ADR-0036決定2の2の追記の一文と追記2と表の`docs/WPD_PREVIEW_FOCUS.md`の行、本ADRの決定9の追記3・決定11の追記6。`docs/OPERATOR_UI_SPEC.md`の右の欄の構成・ステージの拡大の吹き出し・フォーカス操作・キー操作、`docs/OPERATOR_GUIDE.md`のピント合わせ、`docs/WPD_PREVIEW_FOCUS.md`の#426の節と撮影用アプリの節、`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の`mergedHint`の行・つないだ映像のAF枠の節・`FocusAfterJoinedMove`の節。
   - 実機では確かめていない（※要確認）: 両台へAFを続けて送る事、2台目が1秒以内に渡る事、片方がMFの時にもう片方がAFする事、吹き出しの4倍で紙の文字やピントの具合が見分けられるか。2台目を渡す間の1秒は※仮定の値。組み立てと試験もまだ（2026-12-10の時点で未実行）。
17. 撮影用アプリの結果の画面での手直しと、保存済みの2枚からの作り直し（#445、2026-12-10の所有者の決定）: 所有者の方針（2026-12-10、原文のまま）は「手動が在ると言って、手動には基本たよならい方針で。　タダ、その路線は必要なので、そんな感じで進めましょう」。問い「結果の画面の手直しは、その1枚だけに使う。」（2026-12-10）への所有者の回答は「はい」。`AGENTS.md`に入れる英語の文（#437の項、ADR-0050の項の(b)・(f)と自動の入口なしの文）を所有者に見せ、2026-12-10に「どうぞ」を受けた。
   決まった動き（撮影用アプリの2台の道）:
   - 撮影の合成は今までどおり`review/`に1回だけ保存する。結果の画面で手で直して［作り直す］を押した時だけ、版ごとに別のフォルダ（`review-rNNNN`）へ新しい合成と報告を書く。1つの版のJPEGは1回だけ書く。
   - 作り直しは、撮影の時の推定を報告から使い回し、推定をやり直さない。保存済みの元の写真2枚から描き、カメラは使わない。
   - 前の版・元の写真・条件・記録（版ごとの意図の記録`state/revision-NNNN.json`を含む）は消さず、書き換えない。
   - 手直しの量・確かめ・文・合成はCamera Agentが作る。WPFは押し（`AdjustResult`）を渡し、画面に出ている版を出力するだけ（決定2）。
   - 結果の画面で入れた手直しはその1枚だけに使い、次の撮影に持ち越さない。次の撮影は、ライブの位置をそのまま使う（ライブで手で直していた時は、その手の位置のまま）。確定した位置・その出どころ・`serial`・ライブで手で入れた量は変えない。#418の決定2（条件の改訂として以後の撮影すべてに効く手直し）は変えず、別の入口として残す。追記（#471、2026-12-28）: 人が［この位置を校正に入れる］を押した時だけ、画面の位置を条件の新しい改訂として書き、次の撮影とライブに使う。押さない限り、この項のとおり（ADR-0052）。
   - 作り直しが押してから180秒を過ぎても保存し、警告を出す。出力は止めない。
   - 担当は、結果の画面の矢印・［元に戻す］・［作り直す］を、画面の自動操作・合成した入力・スクリプトで押さない。実機がつながっていてもいなくても同じ。カメラを使わない試験だけが合成した入力を送る（決定11の追記6と同じ形）。追記（#471）: 押さない物に［この位置を校正に入れる］を足す（ADR-0052）。

   入れた先: `AGENTS.md`の#437の項、ADR-0050の項の(b)・(f)と自動の入口なしの文。ADR-0046の改定案2の変更Aの3・4と変更Bの2、ADR-0046の段3に残す物の追記。
   - 実装・組み立て・試験・実機の確かめは、まだしていない（2026-12-10の時点）。
18. 撮影用アプリの結果の画面の手直しの下見（#446、#445の続き。2026-12-10と2026-12-11の所有者の決定）: 所有者の言葉（2026-12-10、原文のまま）は「撮影結果の画面で　例えば下を連打したら、その場ですぐ変わる訳ではなくて、作り直しをおさないとわからないんだね。　これってリアルタイムで反映するように変えられないのかな」。同じ日、「つなぎ目の拡大 3 か所がその場で動く。全体と保存は［作り直す］の時だけ」という形への所有者の回答は「おｋ　それで移行」。2026-12-11に、画面の文8本と理由3つ・Issueの本文・`AGENTS.md`に入れる英語の文（#437の項）の和文を所有者に見せ、「はい」を受けた。
   決まった動き（撮影用アプリの2台の道）:
   - 手直しの欄を開いている間、矢印を押すたびに、つなぎ目の3か所（上・中・下）を原寸で描き直して出す（下見）。合成の全体と保存は［作り直す］の時だけ。
   - 下見は表示にだけ使う。保存しない・書き出さない・記録（`review-rNNNN`を含む）に残さない・品質の根拠に使わない。カメラを使わず、ライブの映像からも作らない。保存した2枚の写真から、［作り直す］と同じ段4と同じ描き方で、つなぎ目の3か所だけを描く。
   - 下見の画素（JPEGにする前）が、同じ位置で［作り直す］が保存する合成の同じ所と一致する事を試験で固定し、この一致の試験が無い変更はmainに入れない。ただし手直しの合計が0で根の位置が手動でない時は、作り直しで写真からの直しが働くことがあり、下見はその事を文で示す。
   - 続けて押した矢印は、10回まで順に受ける。範囲を超えた所（または確かめで断られた所）で残りを捨て、端に寄せず、捨てた回数を文で出す。
   - 下見の描き方・文・合成はCamera Agentが作り、WPFは押下を渡して答えをそのまま出す（決定2）。
   #445の設計では下見を「入れない」としていたが、この決定で取り入れた。決定2と`AGENTS.md`のADR-0050の項の(f)は変えない（下見には押す操作が無く、読むだけのため）。

   入れた先: `AGENTS.md`の#437の項（#445の作り直しの文の後）。`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の操作`resultPreview`の節、`docs/OPERATOR_UI_SPEC.md`と`docs/OPERATOR_GUIDE.md`の結果の画面の手直し。
   - 実装と組み立ては済んだ（2026-12-11）。つなぎ目の描き方を分ける前と同じ絵になる事の試験と、合成・色合わせの今ある5本は、通ったと報告を受けたが、コマンドと出力の記録は無い（※未検証）。下見の絵と［作り直す］の絵が一致する事の試験と、カメラ用プログラムの側の試験は、結果の記録が無い（※未検証）。窓の試験は流していない。実機の確かめはまだしていない（2026-12-11の時点の記録。`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「結果の画面の手直しの下見」）。
19. 撮影用アプリの結果の画面が出ている間のライブ（#449、2026-12-11の所有者の決定）: 所有者の言葉（2026-12-11、原文のまま）は「撮影後マージされた画像の確認画面が出ると思うんだけども、それが出ると同時に、おそらく内部的にはライブビューが写ってる状態だと思うんだよ」「カメラの熱問題もあるので、確認画面を閉じてからカメラが映る状態になるのが良いのではないかと考えます」。結果を画面に出す撮影ではライブを戻さず、結果を片付けた時に始める形（手直し・下見・作り直し・出力は今のまま、出力は止めない。片付けた後に数秒待つ事と、図面を替えた後の自動調整がその分遅れる事を含む）に、所有者は「ok」と答えた。
   決まった動き（撮影用アプリの2台の道）:
   - 両台撮影・片台撮影・校正で決めた後の合成が結果の画面に出ている間、ライブは止めたまま。撮り終えた時に戻していた1回は、Camera Agentが結果の約束として持つ。
   - その1回は、［撮り直す］（任意の押下`DismissResult`）か、結果から開いた校正の`open`の時にだけ、Camera Agentが送る。送る前に止めの記録を読み直し、ログに1行書く。失敗しても繰り返さない。タイマーでは送らない。
   - 人が［ライブを始める］を押した時と次の撮影の時は、その1回を捨てる。
   - 今ライブを戻さない撮影（失敗、期限、止め、結果の分からない組）は、片付けても戻さない。
   - 結果の画面には、その1回がある間だけ、Camera Agentの文で1行「確認の間はカメラを止めています。［撮り直す］で映像に戻ります。」を出す。
   - 始めるかどうかはCamera Agentが決め、WPFは［撮り直す］の押下を渡すだけ（決定2）。
   - 開発用プレビューは変えない。
20. 撮影用アプリの点検（#450）のHIGH 4件の直し（#451、2026-12-11の所有者の指示）: 所有者の言葉（2026-12-11、原文のまま）は「HIGHの4件から直していって」。新しい画面の文と、起動し直しの後の扱い（アプリを開き直した時と同じ）には「どぞ」、この決まりの文には「はい。」と答えた。Camera Agentの寿命の12時間と、Camera Agentを強制終了しない事は、今ある決まりのまま変えない。寿命の終わりの予告を今回は入れない事は担当の案で、所有者に見せた。
    決まった動き（撮影用アプリの2台の道）:
    - 出力していない結果を［撮り直す］か窓の×で片付ける時だけ、確かめの窓を1回出す。「戻る」なら何も変えず、Camera Agentに何も送らない。出力していない結果とは、結果の選択肢に「出力」があり、表示中の版を［出力する］でも［書き出す］でも保存していない結果（※設計の仮定。所有者の物差しの「出力」に合わせた）。
    - Camera Agentが終わったら、撮影の画面に終わった理由と［カメラ用のプログラムを起動する］を出す。押すのは人だけで、押してもライブは始めず、カメラに何も送らない。自動では起動し直さない。Blockedの時（前のCamera Agentが止まったと確かめられない時）はボタンを出さない。
    - #449で結果のために残したライブの1回は、Camera Agentの起動し直しを越えない。起動し直した後は、人の［ライブを始める］でだけライブを始める。終わった時に出ていた結果は出力のために画面に残し、［撮り直す］は新しいCamera Agentに何も送らずに片付ける。止めの記録は起動し直しで解かない。
    - 起動し直した後は、アプリを開き直した時と同じ扱い。位置は校正の位置に戻り、手で合わせた分は消え、最初にライブを始めた時に映像からの推定が1回走る。
    - 寿命（起動から12時間）は変えない。寿命で終わった事（終了コード0）を文で示し、上の［カメラ用のプログラムを起動する］で続ける。文に12時間の数は入れない（数はCamera Agentの定数1か所に置き、案内書に書く）。
    - 撮影用アプリは、Camera Agentが「どのカメラにももう何も送らない」と答えた時、StartLiveが許されていなくても閉じる。撮影が無いか終わっていて、カメラがすべて止まっているか失敗している時だけ。強制終了はしない。答えを持たないCamera Agentとは今の条件のまま。
    - 閉じてよいかの判断はCamera Agentが行い、WPFは答えを読むだけ（決定2）。新しい文（確かめの窓・終わった時の理由の欄・終了コード0の文）の持ち主は画面。Camera Agentが知り得ない事（画面が出力したか、Camera Agentのプロセスが終わったか、その終了コード）についての文で、今ある画面の文（寿命の文、記録先の準備の確かめ）と同じ並び。

    入れた先: `AGENTS.md`のADR-0050の項の(a)・(c)と操作の列。`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「撮影の画面の Agent の終わりと閉じ方」と、「結果の画面の間のライブ」の「撮影用アプリの側」。`docs/OPERATOR_GUIDE.md`の結果の画面・撮影できる時間・「カメラ用のプログラムが終わった時と、アプリを閉じる時」。`docs/OPERATOR_UI_SPEC.md`の「結果の片付けの確かめと、カメラ用プログラムの終わり（#451）」。ADR-0032の決める事項6の表の注記。
    - 状態: 実装済み（`450666ec`）。試験: 2026-12-11に、変えた所に当たる試験だけを1回流した。C#は `A0CameraStitcher.M3.FoundationTests.exe` が `Foundation tests: 250/250 passed.`、`A0CameraStitcher.M3.OperatorShellTests.exe` の `--wpd-result-put-away`・`--wpd-agent-restart`・`--wpd-close-when-sends-ended`・`--wpd-result-live-hold`・`--wpd-agent-lifecycle` がどれも `PASS`（`hardwareOperations=0`）。C++は `ctest -C Release -R` で1本ずつ流した14本（`wpd_camera_agent_protocol_v3_contracts`・`agent_stage3_session_contracts`・`wpd_camera_agent_source_contracts`・`wpd_camera_agent_session_contracts`・`wpd_camera_agent_session_behavior_contracts`・`wpd_camera_agent_dispatcher_contracts`・`wpd_camera_agent_fixes_contracts`・`agent_stage3_fixture_agreement_contracts`・`agent_stage3_capture_contracts`・`agent_stage3_capture_agreement_contracts`・`agent_stage4_session_contracts`・`agent_stage4_recalibration_contracts`・`agent_stage4_live_agreement_contracts`・`capture_stage_text_contracts`）がどれも `Passed`。窓を開く試験（`--wpd-capture-screen`）も同じ日に1回流して `exit=0`・`PASS`（`hardwareOperations=0`）。実機は※未検証（所有者が確かめる）。［カメラ用のプログラムを起動する］と確かめの窓の［撮り直す］は人が押す操作で、担当は実機に対して押さない（決定11の追記7と、`AGENTS.md`のADR-0050の項の操作の列）。
21. 撮影用アプリのつないだライブの映像に、重なりの範囲を色で出す（#454、2026-12-12の所有者の指示）: 所有者の言葉（2026-12-12、原文のまま）は「画面上でどこからどこまでが重なっているのか色でわかりやすくしたいんだけどできる？（オンオフは勿論できるように）」「ライブだけでok」。見え方・やり方・新しい画面の文をまとめた計画を所有者に見せ、所有者は承認した。
    決まった動き（撮影用アプリの2台の道）:
    - メニュー「表示」の「重なりの範囲」でオン・オフする。初めはオフで、選びは保存しない。
    - 出すのはつないだライブの映像だけ。カメラごとの表示・結果の画面・拡大の吹き出し・出力するJPEGには出さない。
    - 範囲はCamera Agentが、合成が使っている行ごとの重なりから求める。画面は受け取った範囲を塗るだけで、計算しない。
    - 合成の絵・位置・撮影・出力は変えない。カメラには何も送らない。`AGENTS.md`の決まりの文は変えない。
    - 重なりの形は、ライブと写真の対応（S）・校正・位置から決まる。実機で見た重なりの数、塗りの画面写し、名目と実測のビルドの比べは、公開のリポジトリとIssueに書かない（securityの読みの条件、2026-12-12）。

    入れた先: `docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の任意の読み`compositeOverlap`の節。`docs/OPERATOR_UI_SPEC.md`のつないだ映像とメニュー「表示」の欄。`docs/OPERATOR_GUIDE.md`の表示メニューの説明。
    - 状態と試験の記録は`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の節に書く。実機は※未検証。
22. 撮影用アプリの2台の道に、カメラごとのAFのボタンを戻す（#455、2026-12-12の所有者の指示）: 所有者の言葉（2026-12-12、原文のまま）は「AFのボタン消えてね？　あれはそれぞれでやりたいケースがあるから、残しといて良かったんだけども」「矢印の真ん中が空いてるからそこに入れてもいいよ」。16（#444）で2台の道のフォーカスの欄を出さない形にしたため、片方だけAFする入口が無くなっていた。置き方の3つの案を見せ、所有者は「真ん中に左右 2 つ」を選んだ。`AGENTS.md`に足す英語の文（ADR-0050の項の(f)）には「はい」と答えた。
    決まった動き（撮影用アプリの2台の道）:
    - 位置の矢印の十字の真ん中に［左AF］［右AF］を横に並べる。1回押すと、そのカメラだけ1回AFする。場所はその本体のAF枠の位置。
    - 押してよいかの判定と文はCamera Agentが作り、WPFは押下を渡して文を出すだけ。判定は今あるAFの押下と同じ。
    - Ctrl+F（2台ともAF）、映像のクリックでのAF枠の移動、拡大の吹き出しは変えない。
    - ［近くへ］［遠くへ］は戻さない。
    - 新しい画面の文: ボタン「左AF」「右AF」、マウスを置いた時の文「左のカメラ（CAM-A）だけ AF」「右のカメラ（CAM-B）だけ AF」。

    入れた先: `AGENTS.md`のADR-0050の項の(f)。`docs/OPERATOR_UI_SPEC.md`・`docs/OPERATOR_GUIDE.md`・`docs/WPD_PREVIEW_FOCUS.md`・`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`。
    - 状態と試験の記録は`docs/OPERATOR_UI_SPEC.md`の節に書く。実機は※未検証。

   入れた先: 変更表の`FR-LV-002`の行の追記、`AGENTS.md`のADR-0050の項の(a)と操作の列。`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の押下`DismissResult`の節と校正のライブの表、`docs/OPERATOR_GUIDE.md`と`docs/OPERATOR_UI_SPEC.md`の結果の画面。
   - 実装と組み立ては済んだ。カメラなしの試験は当たる分が緑（2026-12-11。流した試験と結果は`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「結果の画面の間のライブ」の状態の行）。窓を開く試験と実機の確かめは、まだしていない（※未検証）。

23. 本番でも厳しすぎない形にする事（#458・#456、2026-12-15と2026-12-16の所有者の指示と決定）: 所有者の言葉（2026-12-15、原文のまま）:
    > 文章を考えてもらったと思うんだけど、本番環境になったとしても”判定や設定が厳しすぎて画像が撮影出来ない・画像が出力できない・撮影が出来ない（カメラが止まる）”と言った事象は避けたいと考えています。まずは現状のそういったところを検査し、事象に当てはまるか否かを検討してください

    > 確認が終わったら、もし止まったり出力されない部分があるなら、修正しておいてほしい。

    > 機能を破壊する行為だけは勘弁してください

    検査の後、2026-12-16に、はい／いいえの問い8つと、それぞれのおすすめを所有者に見せた。所有者の答えは「おすすめで」。下の表の「決定」は、その時のおすすめ。問いの欄は要旨（問いの文そのものは※要確認。所有者に見せた控えから写していない）。

    | No. | 問い（要旨） | 決定 |
    | --- | --- | --- |
    | 1 | 設定を変えた後の撮影 | 承認し直しで止めない。承認が無い・古い時は止めずに撮り、結果に警告の行を出す。左右の決まり・撮影の前提・確かめとシャッターの間の変化・登録・設定の書き込みの止め・保留・知らせは今どおり止める |
    | 2 | 片台撮影 | 撮らない側の機体の状態では撮影を止めない（準備中・ピント・ライブ表示中・画質・大きさ・記録先・承認・左右の決まり）。撮らない側の知らせ・保留・登録の照合・閉じの確かめ・通信の失敗は今どおり止める。片台は承認の記録を読まず、警告も出さない |
    | 3 | 片台で撮った1枚 | 画面から出力できる（撮ったままの写し）。合成・校正・傾き・位置の直し・ペアの穴埋めには今後も使わない |
    | 4 | 合成が作れなかった時 | 保存済みの元の画像を取り出すボタンを出す（任意の読み`resultOriginals`。ボタンの名と一言はCamera Agentが作る） |
    | 5 | USB・ネットワークのフォルダ | 警告つきで出力を通す。アプリ自身のフォルダは断ったまま |
    | 6 | 左右の計画の混在（Q32） | 今のまま。変更なし |
    | 7 | 「模様どうしが食い違いました」の文 | 点が足りない時（too-few-points）は元の文に戻す（#456）。unique-blocksの食い違いの文は今のまま |
    | 8 | 「本番でも厳しすぎない」の要件 | 今後の仕事の物差しにする。決まりの文には、1〜5の理由として書く |

    決まった動き（撮影用アプリの2台の道）:
    - 承認（1）: 承認の記録は、両台撮影の1回につき1回、2台の読むだけの確かめ・左右の決まり・登録と設定の書き込みの止めの確かめが通った後に読む。一致しない時と承認が無い時も撮り、シャッターを渡した時だけ、結果に警告の行（`settingsUnapproved`）を出す。承認の有無で、カメラへ送る命令の並びは変わらない。撮影は承認の記録を読むだけで、書かない・動かさない。読むだけの確かめとシャッターの間の確かめは、同じ撮影の確かめでその機体から読んだ値と比べ、変わっていれば止める。書き込みを確定する押下（`ConfirmWrite`）をCamera Agentが受けた時は、画面に出している読んだ設定を消し、次の撮影で読み直す。押下とシャッターの間に登録が変わった時と、書き込みがまだ確かめられていない時の止めの名は`RegistrationOrWriteHold`。校正の撮影も同じ道を通り、警告の行は出さない。
    - 片台撮影（2）: 撮る側の確かめは一つも減らさない。撮らない側には、開く・読むだけの確かめ・閉じる、のほかに何も送らない。撮らない側の設定の11項目は読まない。2台の撮影の判定は変えない。
    - 元の画像の出力（3・4）: 保存した元の画像があって合成が無い結果（片台撮影と、合成が作れなかった両台撮影）では、Camera Agentが任意の読み`resultOriginals`で［元の画像を出力する］を出してよいと答え、ボタンの名と一言を作る。押すのは人だけ。画面は、結果に載った元の画像だけを長さとSHA-256で確かめ、バイトのまま写す（再圧縮しない）。置き場と名付けは［出力する］と同じで、名の末尾に`_A`／`_B`を足し、読み直してから名前を付ける。既にあるファイルは置き換えない。確かめか名前の問題が1つでもあれば何も書かない。書き込みの途中で失敗した時は、先に書けた1枚は残る。カメラには何も送らず、止めの記録も解かない。出力は記録（`operator-wpd-review`）を書かない。
    - 出力先（5）: 出力先の道は`X:\…`と`\\server\share\…`の形だけ。取り外せるドライブとネットワークの共有は、断らずに警告する。同期のサービスが持つフォルダも警告つきで通す。Camera Agentの撮影の記録と、アプリ自身の記録と設定のフォルダは、名前と、書く直前に掴んだフォルダの識別子の2段で断る。このPCの共有と、名前を差し替えるリンク（シンボリックリンク・ジャンクション・マウントポイント）も断る。
    - 変えない物（6・7）: 左右の計画の混在の扱い。unique-blocksの食い違いの文。点が足りない時の文は元の文に戻した（画面の文だけで、決まりの文は無い）。

    開発の担当が所有者に代わって決めた物（所有者の確かめ待ち）:
    - 元の画像の出力では、記録（`operator-wpd-review`）を書かない。記録の置き場の`*.json`を全部読む作りなので、知らない項目の記録が1つ入ると、同じPCの古いアプリが記録を読めなくなるおそれがあるため。
    - 同期のサービスが持つフォルダを、警告つきで通す。デスクトップやドキュメントが同期のフォルダになっているPCで出力できないのは、所有者の言う「厳しすぎて出力できない」に当たるため。
    - 元の画像の名の末尾は`_A`・`_B`。
    - 設計の案にあった「カメラ用プログラムの設定のフォルダも出力先として断る」は、`AGENTS.md`のADR-0050の項の(b)の断りの列に入っていない（2026-12-17の書き換えでコードの事実に合わせた。※要確認）。

    入れた先: `AGENTS.md`のADR-0039決定7の左右差の警告の項（"The owner approved warning for differences"）、ADR-0050の項の(a)・(b)・(d)・(f)・(g)。ADR-0038の段Cの前提条件と論点の追記、ADR-0039決定7の追記、本ADRの決定3の追記2、「所有者の要件と決定」の11と14の追記。カメラの操作の一覧（`AGENTS.md`のADR-0050の項の操作の列と決定11）には［元の画像を出力する］を足さない。カメラに何も送らない操作で、今の［出力する］も一覧に入っていないため。和文の引用（11と14）は変えていない。
    - 状態: 実装はmainに入った（`eaf45ef1`の統合）。試験の記録は`docs/OPERATOR_GUIDE.md`・`docs/OPERATOR_UI_SPEC.md`・`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の各節の状態の行を見る。実機は※未検証。
24. 撮影用アプリのライブの映像に、マス目を出す（#459、2026-12-16の所有者の指示。言葉の日付は※要確認）: 所有者の言葉（原文のまま）は「こんな感じで画面にマス目を出してまっすぐ置けてるかな　みたいな確認ができる使用にできる？」「こっちが設定画面。　簡単に表示非表示ができるようにしてほしい。プランモードで検討し、Issueを立ててから作業したい」。見え方・出し入れの入口・設定の項目・覚える物をまとめた計画を所有者に見せ、所有者は承認した。
    決まった動き（撮影用アプリの2台の道）:
    - 出すのはライブの映像だけ（つないだ映像と、カメラごとの映像の両方）。撮影の後の結果の画面と、出力するJPEGには出さない。拡大の吹き出しにも入れない。
    - 線は映像を等分する横の線と縦の線（N本でN+1等分）。対角線はオンの時だけ。線の太さは画面の上の太さで、映像の拡大・縮小で変わらない。
    - 重なる順は映像 → 重なりの範囲 → マス目 → 継ぎ目の線 → AF枠。マス目はクリックを取らず、映像のクリック（AF枠の移動）は変わらない。
    - 表示・非表示は3通りで同じスイッチ: 映像の上の「つないだ映像／カメラごと」の切り替えの段の［マス目］のボタン、キーボードのG（文字の入力中は効かない）、メニュー「表示」の「マス目」。
    - 設定は［マス目］の隣の［設定］か、メニュー「表示」の「マス目の設定…」から開く窓「マス目の設定」。項目は「横の線の数」（1〜99）・「縦の線の数」（1〜99）・「線の太さ」（1〜10）・「対角線を表示」・「線の色」（白・黒・赤・水色・黄緑）と［初めの値に戻す］。変えるとすぐ線が変わる。
    - 本数・太さ・色・対角線・表示のオン・オフを覚え、次の起動でも同じにする。初めての時は非表示・横7本・縦11本・太さ1・黄緑・対角線なし。設定のファイルは、出力の名前付けの設定と同じアプリ自身のフォルダに置き、書くのはWPF（C#）の側。読めない時は初めの値で動く。覚えるファイルが開くのは表示の選びだけで、段や押下は開けない。
    - マス目は目安。撮影・出力・判定には使わず、出ていても何も止まらない。Camera Agentには何も送らず、取り決め（v3）の押下と読みは増えない（画面だけの物）。合成の絵・位置・撮影・出力は変えない。
    - 模擬の画面の方眼グリッド（列×行1〜24・プリセット）は今のまま。
    - 線の位置とマス目の画面の文は、画面（WPF）が持つ。Camera Agentが知り得ない、画面だけの表示の事なので、20の「新しい文の持ち主は画面」と同じ扱いにする（※要確認。決定2の「画面の文をC#で書き直さない」と食い違わないと読んだ。所有者の確かめはまだ）。

    入れた先: `docs/OPERATOR_UI_SPEC.md`のメニュー「表示」の行、段2のステージの「つないだ映像の欄」、節「ライブの映像のマス目（#459）」、拡大の吹き出しの節。`docs/OPERATOR_GUIDE.md`の「マス目で図面がまっすぐ置けているかを見る（#459）」と、※要確認の一覧の33。`AGENTS.md`の決まりの文は変えない。
    - 状態と試験の記録は`docs/OPERATOR_UI_SPEC.md`の節に書く。実機は※未検証。
25. カメラが1台だけの日でも、撮影用アプリでライブと片台撮影をする（#460・#462、2026-12-16の所有者の指示と決定）: 所有者の言葉（2026-12-16、原文のまま）は「ちょっと仕事の都合上今片方しかカメラさせないから、それで確認する。」「片方だけだとカメラ立ち上がらないの？」。問い「片方だけでもライブと撮影ができるように直しますか？」への所有者の回答は「はい」。続けて（#462、同じ日）「かたっぽ繋いでるのになんかカメラ表示されないな」「かたっぽ関係ないカメラつながってるんだけどこれが悪さしてる？」。
    決まった動き（撮影用アプリの2台の道）:
    - 登録は2台のまま。ライブを始めた時の探しで登録の2台のうち1台だけが見つかった時は、見つかった本体だけでライブを動かす。
    - 探しは、バスの上のD810を1台につき1回、読み取りだけで開いて身元を読み、その後で登録と照合する。照合の前に開くのはこの1回だけ（ADR-0036決定2の7の追記）。身元が登録の2つのどちらとも違うD810（ほかのプログラムが使っているカメラなど）は探しの結果に入れず、そのライブの間は開き直さず、ほかに何も送らず、カメラの枠も作らない（#462）。
    - 登録の本体のうち、つながっていない・開けなかった・身元が読めなかったか空だった・閉じを確かめられなかった本体は「いない本体」。いない本体は、そのライブが終わるまで開き直さず、何も送らず、止めの記録も作らない。前からある止めの記録は今どおり読み、書き換えない・動かさない・消さない。どちらかの本体に止めがあれば、片台撮影も止める。
    - 「いない」は、ライブを始めた時の探しの結果だけで決まる。パイプの頼みからは決めない。撮影の時に開けなかった本体は「いない」と見なさず、今どおり失敗にする。
    - 探しが何も始めないのは、登録が別々で空でない2つの身元を持っていない時、登録の本体が1台も見つからない時、1つの登録の身元に2台が答えた時、機器の一覧が読めない時。Camera Agentは断りをログに固定の語1つ（`live_start_failed=bodies reason=<語>`。none-found・duplicate・registration・bus・placement・other のどれか）で書き、機器の識別子と例外の文は書かない。
    - 1台の間にできるのは、つながっている本体のライブ・AF（［左AF］［右AF］。Ctrl+Fと［両方AF］は、つながっている本体だけに届く）・その本体の映像の上でのAF枠の移動・水準器・片台撮影・元の画像の出力（23）。［撮り直す］で1台のライブに戻る。
    - 1台の間は、つないだ映像を作らない。2台が要る押下（両台撮影・［自動調整］・位置の刻み・［自動の位置に戻す］・つないだ映像からのAF枠の移動・校正・カメラの設定・記録先の準備）は、Camera Agentの文で理由を付けて断る。そのライブで撮った結果から校正を開く事もしない。位置・出どころ・serial・手で入れた量は動かさない。頼まれた推定は残し、次に2台そろって始まったライブで1回行う（決定5の追記2の追記）。
    - 自動ではつなぎ直さず、表示も自動では切り替えない。ライブの途中でつないだ本体は足さない。探しが走り直すのは、ライブをもう一度始めた時（人の［ライブを始める］か、結果のために残した1回を［撮り直す］が送る時）だけ。
    - 2台が見つかった時の答え・ログの行・カメラへ送る命令の並びは変えない。v3の取り決めの形（状態の語・押下の表・断りの符号の表・`hello`と`state`のカメラは登録の2台）は変えない。いない本体は`stopped`（失敗の文なし）と答え、理由はCamera Agentの文で言う。文にはカメラの名前を入れない。
    - 追記（#426、2026-12-28）: 上の「変えない」は、1台だけでライブを始める変更（#460）の範囲の事。借りる撮影の命令とログの行は、28のとおり。
    - 画面に出る新しい文（4つ。Camera Agentが作る。`capture_stage_text.hpp`）: 「登録した 2 台のうち 1 台が見つからなかったので、見つかったカメラだけでライブを映しています。2 台で撮る時は、もう 1 台をつないでから、ライブを止めて、もう一度始めてください」（撮影の状態の行の新しい種類`cameraMissing`）「カメラが 1 台だけなので、つないだ映像は作れません。カメラごとの表示で確かめてください」「このカメラは、ライブを始めた時に見つかりませんでした」「カメラが 1 台だけなので押せません。1 台で撮る時は、カメラごとの表示のボタンを使ってください」。

    理由: 所有者の仕事の都合で、カメラを1台しかつなげない日がある。前は、ライブの開始が2台そろわないと失敗し、片台撮影も2台のライブが動いている時だけだったので、1台では撮影用アプリで何も確かめられなかった。登録に無いD810が1台でもつながっていると、ライブの開始ごと断っていた（#462）。

    変えない物（安全の止め）: 照合の後に開くたびの登録の照合、リース、撮影の止めの記録、設定の書き込みの止め、180秒の期限、送り直さない事、自動でつなぎ直さない事、表示を自動で切り替えない事。開発用の画面（2台がそろわないとライブを始めないまま。探しの厳しい形も変えない）。`DualCamera`のmodeのままで、接続台数でmodeを変えず、`SingleCamera`へ降格しない。ADR-0036の不変条件1の文。

    今回入れない物: ライブの途中で2台目を足す事、表示の自動切り替え、1台での記録先の準備・カメラの設定・校正、カメラの欄の「つながっていない」の札、開発用の画面の1台のライブ。

    securityの読み（2026-12-16、#462）: 実装を読み、HIGH 0・条件付きのGo。条件の決まりの文は、`AGENTS.md`のADR-0050の項の(a)（いない本体の定義と、探しの読み取りだけの開き）、ADR-0023の追記4、ADR-0036決定2の7の追記、本ADRの決定3の追記2、ADR-0039決定5の追記の「両台撮影では」の句に入れた。残る1つは所有者が決めた（2026-12-17）: 不変条件1（同じカメラでSDKとWPDのsessionを重ねない）について、ほかのプログラムが使っているかもしれない登録に無いD810を、探しの時に1回だけ読み取りで開く事を例外として認めるか、そのようなD810をつながない使い方にするか。問い「ライブを始める時に、登録に無いカメラを『読むだけ』で1回だけ開く今のやり方を、そのまま続けてよいですか？」への答えは「はい」。入れた先はADR-0036決定2の7の追記。

    入れた先: `AGENTS.md`のADR-0050の項の(a)・(c)。ADR-0023の追記4、ADR-0036決定2の7の追記、ADR-0039決定5の追記、本ADRの決定3の追記2、決定5の追記2の追記、「所有者の要件と決定」の14の追記。`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「#460 カメラが 1 台だけの時（ライブと片台の撮影）」。`docs/OPERATOR_GUIDE.md`と`docs/OPERATOR_UI_SPEC.md`の1台の時の節。
    - 状態: 実装はmainに入った（`eaf45ef1`の統合）。実機（2026-12-17、操作PC-1）: 登録の1台と登録に無いD810の1台をつないだ状態で、登録の1台のライブが始まった。所有者の言葉は「めっちゃいい感じ」。1台での片台撮影 → ［元の画像を出力する］ → ［撮り直す］は、実機では確かめていない（※未検証）。
26. ライブを始められない時の［ライブを止める］と、前のライブが終わり切る前の開始の断り（#461・#457）: 所有者の言葉（#461、2026-12-16、原文のまま）は「繋ぐ前にライブを押したら、ライブのボタンを再押下できなくなるのをなんとかしたい。」。#457の所有者の言葉は、この項を書いた時に手元の控えに無かった（※要確認）。
    決まった動き（撮影用アプリの2台の道）:
    - #461: ライブの開始が登録の本体を1台も見つけられなかった後と、カメラの失敗でライブが終わった後は、Camera Agentは失敗の表示を残し、［ライブを止める］の押下（失敗を見た印）が来るまで次のライブの開始を断る。この間、撮影の画面の1つのライブのボタンは［ライブを止める］を送る（名は今のまま）。マウスを重ねると、Camera Agentが開始を断った理由の文が出る。つないだ映像の画面が前からしていた形と同じ。押すと失敗の表示が消え、ボタンは［ライブを始める］に戻る。変えたのは画面（WPF）だけで、Camera Agentは変えていない。
    - #457: 前のライブの手の確かめが走っている・待っている押下がある、または合成のレーン（Cの描画と焼き直し）が終わっていない間は、Camera Agentはライブの開始を、何も始めず何も送らずに断る（v3の断りの符号は`liveRunning`。理由は「ライブを停止しています。終わるまでお待ちください」）。Camera Agentが自分で送り直す事はしない。確かめとレーンが終われば、開始は自然に許される。項目・符号・文は増やさない。
    - どちらも、カメラへ送る命令は増えない。自動でライブを始め直す事はしない。

    入れた先: `docs/OPERATOR_GUIDE.md`の「ライブの開始と停止、表示の切り替え」（#461）。`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V2.md`の押下の項と`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の押下の表（#457）。`AGENTS.md`の決まりの文は変えない（前からある「ライブの失敗で自動の開き直しをしない」の範囲の中の動き）。
    - 状態: 実装はmainに入った（`eaf45ef1`の統合）。実機は※未検証。
27. 普通の動作で撮影を止めない事と、失敗の文に次にする事を書く事（#466、2026-12-21の所有者の指示）: 所有者の言葉（2026-12-21、原文のまま）:
    > 前の撮影のなんちゃらって出て撮影が出来ない。　電源切入したけどボタンが押せない。　こういったことで撮影が止まることがないようにしたいんだけども

    > 今撮影ボタン押したけど、またエラー表示でて撮影が出来なかった。　こういった警告周りで撮影が止まるのはだめ。明らかにヤバい動作のときは止めて良いけど、いわゆる通常の動作で止める設計はやめてほしい

    > 改修を続けてください。　取れませんでした　ではユーザーがわからないので、　何をどうしたらこの問題を解決できるのか明示することは出来ますか？

    所有者はこの向きを指示した。下の決まりの文（ADR-0039決定4・6の追記、変更表の`FR-LV-002`の行の追記、`AGENTS.md`のADR-0050の項の(a)・(d)）と画面の文は、所有者に見せた紙のとおりに、2026-12-28に承認された。
    決まった動き（撮影用アプリの2台の道）:
    - 止めをCamera Agentが自分で片付ける場合を2つ足す（ADR-0039決定6の追記の(a)・(b)）。そのカメラに答えを変える命令を1つも渡していない撮影と、シャッターは受け付けられたが写真が無いと確かめられた撮影（ピントが合わない答えか、静かな失敗）。片付けは片付けた記録の置き場へ移す事で、消さない。
    - 静かな失敗は、同じカメラで2回続いたら片付けない。静かな失敗で片付けたカメラの後の点検で完了の知らせを読んだら、遅れた写真とみなして片付けない。覚えはCamera Agentのメモリだけ（ADR-0039決定6の追記の続き）。
    - 点検で台帳が断った知らせは、閉じた一覧の番号だけの時に読み終えたとする。分類の無い番号は止めのまま、診断の行に番号を出す。
    - 写真が無いと確かめられた撮影は、結果のための1回のライブの開始を取っておく（［撮り直す］で映像に戻る。変更表の`FR-LV-002`の行の追記。19と#456の決まりを改める）。
    - 失敗した撮影の文は全部「何が起きたか＋次に何をするか」で、最後に［撮影］などの押す物を名指す。校正の撮影の文は、押す物の代わりに「校正の画面に戻って、もう一度撮影してください」と言う。文はCamera Agentが作り、画面は出すだけ（決定2、`AGENTS.md`のADR-0050の項の(f)）。静かな失敗の文は「写真が届きませんでした」に留め、写真が出来ていないとは言い切らない。
    - Camera Agentは、撮影の記録の根の下の`diagnostics`に診断の行のファイルを書く（ADR-0039決定4の追記）。
    - 残りの危険と、まだ入れていない物は、ADR-0039決定6の追記の続きに書いた。
    - securityの読み（#466、2026-12-21に2回）: 条件付きの承認。HIGHは無い。条件は、静かな失敗で片付けたカメラを覚えて後の点検の完了の知らせで止める事、同じカメラで2回続いたら片付けない事、結果の文は言い切らず残りの危険をADRに書く事、点検で断った知らせは閉じた一覧の番号だけを読み終えたとする事の4つで、上とADR-0039決定6の追記の続きに入れた。2回目の読みは、撮影用アプリの道でこの4つが入っている事を確かめ、実機の確かめに出してよいとした。mainの前に残る条件は3つ: 残りの危険をADRに書く事（決定6の追記の続きに書いた）、静かな失敗の後に遅れて届く写真の知らせの扱いを決める事（コードで手当てするか、所有者が受け入れてここに記録するか。実機の確かめで遅れた写真が1度でも見えたら、コードの手当てを入れる）、開発用プレビューでも覚えが効くようにする事（今は撮影ごとに覚えが空になる。このため段1では、開発用プレビューは静かな失敗もピントが合わない答えも片付けない形にした。同じ動きにするのは次の段）。3回目の読み（2026-12-21。コードの読みの差し戻しが2回続いたので、securityをもう1回入れた）: 条件付きの承認、HIGHは無い。開発用プレビューではこの追記の片付けがどの道でも起きない事を読みで確かめ、3つ目の条件は満たしたとした。mainの前に残るのは、遅れて届く写真の知らせの扱いを決める事。
    - 所有者の決定（2026-12-28）: 上の「静かな失敗の後に遅れて届く写真の知らせの扱い」は、今の動きのまま受け入れる。問い「「写真が届きませんでした」の後は今の動きのまま（手当ては前の写真が1回でも出たら入れる）で、mainに統合してよいですか」に、所有者は「はい」と答えた。実機で、静かな失敗の後に前の写真が次の撮影の写真として1度でも出たら、コードの手当て（撮影の前にカメラの状態を1回読む）を別のIssueで入れる。残りの危険の中身は変わらない（ADR-0039決定6の追記の続き）。

    入れた先: `AGENTS.md`のADR-0050の項の(a)・(d)。ADR-0039決定4・6の追記、変更表の`FR-LV-002`の行の追記。`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の`holds`の節・「撮り終えた時と、残した 1 回」の表・結果の約束の「ライブの戻し」・`settings`の節。`docs/OPERATOR_GUIDE.md`の撮影の設定の止めの表と結果の行の表。`docs/OPERATOR_UI_SPEC.md`の設定の書き込みの節。`tests/fixtures/wpd-camera-agent-v3/README.md`の校正の見本の行。
    - 状態: 実装は2026-12-28にmainへ入れた（枝`claude/issue-470-turned-range`の統合）。次の文は、枝`claude/issue-463-placement`にあった時の確かめ。試験は、2026-12-21に操作PC-1で、変えた所に当たる15本だけを`ctest -R <名前>`で1本ずつ流し、どれも通った（全部の試験は流していない）。最後の版で流した10本: `capture_stage_text_contracts`・`agent_stage3_session_contracts`・`agent_stage3_capture_contracts`・`agent_stage3_fixture_agreement_contracts`・`agent_stage4_session_contracts`・`preview_capture_hold_contracts`・`still_pair_contracts`・`rig_layout_text_contracts`・`wpd_camera_agent_isolation_contracts`・`wpd_camera_agent_source_contracts`。その前の版で流し、その後に当たるファイルを変えていない5本: `phase0_camera_hold_contracts`・`wpd_still_core_contracts`・`agent_diagnostics_contracts`・`agent_diagnostics_source_contracts`・`wpd_camera_agent_object_contracts`。C#の試験は流していない（C#の変更は無い。※未検証）。実機は※未検証。
28. 撮影ボタンでピントを動かさない事（#426の段階4、2026-12-24の所有者の指示。この文は2026-12-28に承認）: 所有者の言葉は「AFを押す→撮影（ここではフォーカスの移動無し）というワークフローにしたいのね？　撮影ボタン押下するとAFかかるのが正しくない動作だとずっと説明しているはずだが」。
    - 入れる物: 既定OFFのbuild option `A0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE`を入れたCamera Agentだけが、ライブを開いたまま撮る（以下、借りる撮影）。optionを入れないCamera Agentは、今までどおりライブを全部止めて閉じてから撮る。
    - 順番: ライブの担当が、見つかっている全部のカメラで、今のフレームを終え、`0xD1A2`を1回読んで1を確かめ、何も送らずに待つ。撮影が、その開いたsessionを借りて、撮影の前の確かめ・シャッター・取り込みを今までの撮影のgateのまま送り、sessionを返す。その後、ライブを全部止めて閉じ、閉じた事を確かめる。
    - 1つのsessionに同時に送るのは1人だけ。借りる撮影の中でも、AF・レンズ駆動・AF枠の移動・ライブの開始と終了・フレームの取得・設定の書き込みを送らない。
    - 借りられない時: 担当が3秒以内に待ちに入れない、`0xD1A2`が1でない、sessionを貸せない、のどれかなら、撮影の命令を1つも送っていない間に限り、同じ押下の中で今までどおりライブを閉じて撮る。前の借りる撮影で、カメラとのやり取りに異常が出た、プログラムの異常で打ち切られた（［撮影を止める］を押した時と、時間切れの時は含まない）、終わった時にライブが自分で終わっていた、のどれかの後は、そのCamera Agentが動いている間、ずっとこの撮り方にする。借りられない事だけを理由に撮影を断らない。シャッターを送った時は、結果に警告の行`liveClosedCapture`を出す。
    - 例外: 待ちに入る間にライブが自分で終わった時は、シャッターを送らずに撮影を終える。sessionを借りた後の確かめで、撮るカメラの`0xD1A2`が1でなかった時は、シャッターを送らずに`live_view_off`で断る。
    - 閉じた事を確かめられなかった後は、ライブも撮影も始められない。閉じて撮る撮り方にも替えない。アプリを閉じて開き直す（ADR-0036の不変条件2の追記）。
    - 撮った後: ライブは必ず閉じる。開いたまま続ける事はしない。映像に戻す決まり（#449・#456・#466）は変えない。
    - 開発用プレビューとの違い（optionを入れたCamera Agentの撮影に当てる。借りられずに閉じて撮った時の警告の行と進みの行を含む）: 上の順番と閉じる時、sessionを開かないので身元の読み直しを送らない事（ADR-0039決定5の追記）、`0xD1A2`は0でなく1を求める事、`0xA002`だけでは止めない事（シャッターの前は進み、後は写真の知らせを上限まで待つ）、画面の文（準備の間の進みの行、警告の行`liveClosedCapture`、ライブが止まっていた時の断り`live_view_off`）、診断のログの行。これ以外は、ライブを閉じてからの撮影と同じにする。
    - 変えない物: シャッターは1台に1回で再送しない。CAM-AからCAM-Bの順。1つの180秒の期限。撮影の前の確かめ。撮影の止めと記録。
    - 状態: 2026-12-25に、所有者が操作する撮影用アプリ（optionを入れた版）で、両台撮影と校正の撮影が、2台ともライブを開いたまま撮れた（手元の記録で確かめた。`0xA002`の返事も、閉じて撮る撮り方への切り替えも無かった）。片台撮影から順に確かめる手順、借りられない時の道、`live_view_off`の断りは、実機では見ていない（※未検証）。実機で使う時は、対象・回数・止める条件を所有者が別に承認する。
29. 長い連続撮影の保存と、PCの空きが足りない時の撮影（#469、2026-12-25の所有者の指示と決定。この文は2026-12-28に承認）: 所有者の言葉（2026-12-25、原文のまま）は「一応確認したいんだけど、連続で１日３００枚とか撮影したとして。アプリが重くなったり、落ちる、保存が出来ないと言ったことはないですか？一応そういった使い方も考えられるから、そこも確認してほしいな。」。
    - 1組も入らないと分かっている時だけ、シャッターを送らずに断る（所有者の決定、2026-12-25。普通の動作で撮影を止めない決まり（27）の例外）。Camera Agentは撮影の押下の前に、撮影の記録の置き場があるディスクの空きを読み、256 MiB（1組を保存する間に一度に要る量）に足りないと読めた時だけ、空きが足りないと言って断る。断りの符号は`compositeNotReady`のままで、ほかに断る理由が無い時にだけ当てる。両台撮影・片台撮影・校正の撮影に当てる。
    - 空きが少ないだけの時（1組を64 MiBで数えて、あと100組を下回った時）は、警告の行（種類`captureRoomLow`）を出して撮影を続ける。空きを読めない時は、何も出さず、止めない。256 MiB・64 MiB・100組は、所有者の代わりに決めた値で、実際の1組の大きさと合うかは実機の回で見る（※要検証）。
    - 転送用の写しは、原本を確かめた後に消す（ADR-0039決定4・6の追記、`AGENTS.md`のADR-0050の項の(d)の例外）。消さずに残すと、1組が使う量がおよそ2倍になる。
    - 撮影用アプリの組の確認の記録では、書きかけの記録が残っていても、ほかの結果の保存と読み出しを止めない（書きかけの物は読まず、消さない）。ほかの記録の置き場は今までどおり断る。
    - ［出力する］と［書き出す］で保存先がいっぱいの時は、専用の文で、何をすればよいかを言う。「このセッション N 件」は、一覧の6行を超えても数え、［書き出す］で出した分も数える。
    - 新しい画面の文（6つ）は、所有者に見せた紙の字面のまま。撮影の側の4つはCamera Agentが作り、出力の側の2つは画面が作る。

    入れた先: `AGENTS.md`（#389の行、180秒の行、撮影の設定の承認の行、ADR-0050の項の(a)・(d)）。ADR-0039決定4・6の追記と「PCの保存」の行。`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「空きが足りない時の断りと、行 `captureRoomLow`」。`docs/OPERATOR_GUIDE.md`と`docs/OPERATOR_UI_SPEC.md`の文の表。`docs/WPD_STILL_CAPTURE.md`の写しの文。
    - 状態: 実装は2026-12-28にmainへ入れた（枝`claude/issue-470-turned-range`の統合）。カメラなしの試験は2026-12-25に、変えた所に当たる分と、製品の撮影の道で組を続けて保存する試験（20組と、名指しで流す300組）が通った（Issue #469の記録）。実機では未確認（※未検証）。

撮影の時に写真の合成を動かさず、ボタンで決めた位置（ライブで見ていた位置）のまま作る事（#351に記録した所有者の回答）は、別の変更でADR-0046とAGENTS.mdを改める。本ADRはその決まりをいつもの撮影用アプリでもそのまま使う。

### 決定

1. **載せる先**: いつもの撮影用アプリの撮影ダッシュボード（#29〜#34、`docs/OPERATOR_UI_SPEC.md`の「画面構成」）に載せる。新しい見た目は起こさない。#29の案に無いボタンは、案の近い場所に足してよい（所有者の要件と決定の5）。ステージの「合成プレビュー」がC、「CAM-A live」「CAM-B live」がカメラごとの表示（ADR-0036決定1の6の技術担当者向けの表示）になる。開発用プレビューで正しく動いた物から、段ごとに載せる（下の「載せる順」）。
2. **同じ部品で作る**（ADR-0036決定1の9を改める）: 2台の映像、C、確定した位置、自動調整、手のボタン、ワンボタン校正、水準器、画面に出す文と数は、開発用プレビューと同じC++の部品を、SDKを使わない新しいCamera Agentの中で動かす。WPFは表示と操作の受け渡しだけを行い、合成・位置・判定・画面の文をC#で書き直さない。SDKを使う今のCamera Agentを広げず、1つのプロセスでSDKとWPDを混ぜない。映像と写真（JPEG）の一致の試験（ADR-0046の試験の計画）は、いつもの撮影用アプリの経路でも同じ試験を通す。一致の試験が無い変更はmainに入れない。
   - 追記（#351・#434、校正の段の前の決まりの文の承認）: 開発用プレビューと撮影用アプリは、設定の置き場（登録の地図・条件・方針を置くフォルダ）・校正の記録・撮影の止めの記録の置き場を、同じ求め方（アプリ専用の置き場のknown folder）で決める。環境変数からは決めない。SDKを使う今までの経路と、Phase 0のコマンドライン（`src/phase0/main.cpp`）の求め方は変えない。開発用プレビューの診断用のコマンドラインのmodeは、開発用プレビューと同じにする。撮影用アプリのWPDのCamera Agent（SDKを使わない新しいCamera Agent）は、今からknown folderだけで決める（登録の地図は今もそうしている）。開発用プレビューは、求め方をこの形にする変更から同じにする。その変更は、Camera Agentが条件を読み始める変更・開発用プレビューが止めの記録を読み書きし始める変更・撮影用アプリの撮影と保存を有効にする変更・撮影用アプリでワンボタン校正を有効にする変更のうち、いちばん早い物より前にmainに入れ、それまで開発用プレビューの求め方は今のまま。撮影の止めの記録の置き場は、ADR-0039決定6の追記の続きのとおり、撮影と保存を有効にする変更から両方が同じやり方で決める。2つが同じ置き場を求める事は、開発用プレビューの求め方を替える変更から試験で確かめる。
   - 追記（#451、2026-12-11の所有者の指示。「所有者の要件と決定」の20）: 撮影用アプリが窓を閉じる時、Camera AgentがStartLiveを許していなくても閉じてよいかは、Camera Agentが答える。v3の取り決めに任意の読みを1つ足す（`readSendsEnded`。問いは欄なし、答えは`ended`の1欄だけ。部品を持たないCamera Agentは`UnsupportedOperation`）。Camera Agentが真を返すのは、カメラの閉じを確かめられなかった印（撮影の閉じ・設定の閉じ・記録先の準備の閉じ、またはライブの係がライブの開始も停止も断る状態）があり、仕事（撮影・記録先の準備・設定の読み書き・作り直し・ピント合わせ・校正の計算と書き込み・ライブの係の仕事）がどれも動いていない時だけ。真の間はすべての押下を断るかカメラに何も届かず、1つのプロセスの中で偽に戻らない。撮影用アプリは、撮影が無いか終わっていてカメラがすべて止まっているか失敗している時だけこれを読み、真なら閉じる。強制終了はしない。`state`の欄・`hello`の押下の表・断りの符号の表は変えない。古いCamera Agentとの組では今の動き（閉じない）に戻るだけ。取り決めの正は`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「撮影の画面の Agent の終わりと閉じ方」（状態は「所有者の要件と決定」の20の状態の行を見る）。
3. **2台の映像**: ADR-0036決定2（改訂案）の例外で、両方のカメラを動く映像で出す。撮影はADR-0039のWPD経由の撮影で行う。どちらもAcceptedになった（#351）。段1と段3の変更が入るまでは、今のSDKの1台のライブとCaptureRecoveryOnlyの撮影のまま。
   - 追記（#351、2026-12-09の所有者の決定。「所有者の要件と決定」の14）: 撮影用アプリに片台撮影（［CAM-A だけ撮影・保存］［CAM-B だけ撮影・保存］）を入れる。撮影用アプリに組み込んだが、実機ではまだ確かめていない（※要確認）。`DualCamera`のmodeのまま、登録した2台がつながり両方のライブが動いている時だけ、人の押下で、選んだ1台にだけシャッターを1回送って原画像を保存する。押せる条件と断りは［撮影］と同じ（今の実装との違いは「所有者の要件と決定」の14の末尾）。撮影の道はADR-0039の両台撮影と同じ部品を通す（撮る前の読むだけの確かめは2台とも行い、撮影の設定の承認・記録先`0xD10B`の確かめ・止めの記録・記録の根と入口・180秒の期限・再送なしも同じ）。撮らない側にはシャッターも取り込みの命令も送らない。シャッターの直前の承認の確かめは、選んだ1台のシャッターの直前に行う。結果は原画像1枚だけで、合成・写真からの直し・継ぎ目の確かめ・写真から測る傾き・位置・校正・出力につながず、選べるのは［撮り直す］だけ。過去や別の撮影の片側の画像と組にせず、失敗した両台撮影の片方を埋める事にも使わない。コマンドラインと自動の入口を作らない（決定11の追記4）。`SingleCamera`の契約（ADR-0023・0024）と決定8は変えない。ボタンの文・押せない理由・結果の文はCamera Agentの中で作り、WPFは表示と押下の受け渡しだけ（決定2）。有効にする変更は、securityのレビュー（実装を読みHIGH 0）を通り、開発用プレビューと撮影用アプリの片台撮影が同じ部品で同じ命令の並び・同じ保存・同じ文になる事の試験が通った後にだけ、mainに入れる。
   - 追記（#426、2026-12-28。「所有者の要件と決定」の28）: 開発用プレビューと撮影用アプリの一致は、ライブを閉じてから撮る撮り方で今までどおり守り、試験もその撮り方で通す。既定OFFのoptionを入れたCamera Agentの撮影（借りる撮影と、借りられずに閉じて撮った撮影）は、28の「開発用プレビューとの違い」に並べた所だけが違ってよい。閉じて撮った撮影で違ってよいのは、待ちに入る時の`0xD1A2`の1回の読み取り、警告の行、進みの行、診断のログの行だけ。そのほかの命令・保存・止めは同じにし、借りる撮影の側の試験で確かめる。optionを入れないCamera Agentでは、一致の決まりは何も変わらない。
   - 追記2（#458・#460・#462、2026-12-16の所有者の決定。「所有者の要件と決定」の23と25）: 上の追記のうち、次の所は所有者が改めた。上の追記の文は当時の決定の記録として残す。
     1. 「登録した2台がつながり両方のライブが動いている時だけ」（25）: ライブを始めた時の探しで登録の2台のうち1台だけが見つかった時は、見つかった本体だけでライブを動かし、その本体の片台撮影を押せる。押せるのは、撮る本体がいない本体でなく、そのライブと、見つかった本体のライブが全部動いている時。探しは、バスの上のD810を1台につき1回、読み取りだけで開いて身元を読んでから登録と照合する（ADR-0036決定2の7の追記）。登録に無いD810は探しの結果に入れない。登録の本体のうち、つながっていない・開けなかった・身元が読めなかったか空だった・閉じを確かめられなかった本体は「いない本体」とし、そのライブが終わるまで開き直さず、何も送らず、止めの記録も作らない。前からある止めの記録は今どおり読み、止めがあれば片台撮影も止める。両台撮影・［自動調整］・位置の刻み・自動に戻す・つないだ映像からのAF枠の移動・校正・カメラの設定・記録先の準備は、1台の間は理由を付けて断る。自動ではつなぎ直さない。v3の取り決めの形は変えない（いない本体は`stopped`で、理由はCamera Agentの文で言う）。
     2. 「撮影の設定の承認…も同じ」「シャッターの直前の承認の確かめは、選んだ1台のシャッターの直前に行う」（23）: 片台撮影は承認の記録を読まず、承認で止めず、警告も出さない。
     3. 「撮る前の読むだけの確かめは2台とも行い」（23・25）: 撮る側の確かめは一つも減らさない。撮らない側がライブを始めた時に見つかった本体なら、開いて確かめて閉じるが、止めるのは止めの記録（読めない記録を含む）・知らせ・登録の照合・閉じの確かめ・通信の失敗の時と、期限・止める押下・登録のdigest・#416の設定書き込み後の止めの時だけ。準備中・ピント・ライブ表示中・画質・大きさ・記録先・左右の決まりでは止めない。撮らない側の設定は読まない。撮らない側がいない本体なら、開かず、何も送らず、止めの記録を読むだけ。
       - 追記（#426、2026-12-28）: 借りる撮影では、撮らない側も開いているライブのsessionで確かめ、そのまま返す。撮らない側のライブ表示が消えていた事（`live_view_off`）では止めない。
     4. 「結果は原画像1枚だけで、…出力につながず、選べるのは［撮り直す］だけ」（23）: 結果から［元の画像を出力する］で、撮ったままの写しを出力できる。合成・写真からの直し・継ぎ目の確かめ・写真から測る傾き・位置・校正にはつながない。過去や別の撮影の片側の画像と組にしない事、失敗した両台撮影の片方を埋めない事は変えない。
     - 片台撮影の断り（`CaptureRefusal`）と、有効にする変更の条件（securityのレビュー（実装を読みHIGH 0）と、開発用プレビューと撮影用アプリの一致の試験）は上の追記のまま。1台だけのライブは開発用プレビューに無いので、1の動きは一致の試験の相手を持たない（※要確認）。
     - 追記（#426、2026-12-28）: 一致の範囲は、決定3の追記（#351）に足した#426の追記のとおり。optionを入れたCamera Agentの撮影が違ってよいのは、「所有者の要件と決定」の28に並べた所だけ。
   - 追記（#451、2026-12-11の所有者の指示。「所有者の要件と決定」の20）: 撮影の画面は、Camera Agentが終わった時に人が押す［カメラ用のプログラムを起動する］を持つ（状態は「所有者の要件と決定」の20の状態の行を見る）。起動し直しの前後で、表示中の結果（出力と［書き出す］はできる。手直し・作り直し・下見・継ぎ目の窓は出ない）、止めの記録、撮影の設定の承認（記録と照らしてカメラの設定が同じなら。※要確認）は残る。確かめた位置と手で合わせた位置は、Camera Agentの中にあるので消える（アプリを開き直した時と同じ。※要確認）。撮影の途中だった回は送り直さない（※要確認）。起動し直しの後の最初のライブでは、映像からの推定をもう1回行う（`AGENTS.md`のADR-0050の項の(c)。所有者は「どぞ」と答えた）。
4. **正式な校正の前の合成**（ADR-0036決定1の1・4・7、ADR-0033の4節、AGENTS.mdの#334の行を改める）: 承認済みのrig profileが無い間も、固定の合成条件（未承認、#399）で描いたCと、撮影の後のJPEGの合成を、いつもの撮影用アプリの画面に出してよい。条件は次のとおり。
   - 画面と記録にいつも「未確認」と出す。承認済みのprofileではない事と、ライブの枠と撮影画像の対応（S、#309）が確かめられていない事を伝える。
   - 数を付けて出す。数は今ある測り（継ぎ目の差、#385のゲートの値、カメラの傾き）から出し、どの数をどこに出すかは段2の設計で決める（※要確認）。届いていない線は「届いていない」と出し、黙って合っているように見せない。
     - 追記（#351、段2の前の決まりの文の承認。「所有者の要件と決定」の8）: 撮影用アプリで本ADRの載せる順の段2（つないだ映像・手の刻み・水準器）を有効にする変更から、つないだ映像の帯には少なくとも次を出す。「未確認」の札。位置の出どころと、手で動かした量。映像の継ぎ目のずれは、この画面では測らない事。撮影の継ぎ目の線（約0.11 mm）と、撮影の前はまだ撮影していない事。映像と写真の位置の対応（`S`）が名目の値か試験の値の時は、その事。文と数はCamera Agentの中で作り、画面は言い換えない。撮影と保存を有効にする変更までは、撮影用アプリは、つないだ映像の位置と継ぎ目のずれを、映像からも写真からも測らない。
   - 合格・受入の数に入れない。承認済みのprofile、product manifest（ADR-0026）、product-successのStitchJob、`HG-0001`の証拠に使わない。製品のM2Adapterの「approvedのprofileだけを受け付ける」拒否（ADR-0033の4節）は変えず、未確認の合成はCamera Agentの中の開発用と同じ部品で作り、未校正の記録の書式（ADR-0046の報告）で残す。
   - 固定の合成条件で描いた合成には、いつも「未確認」と出す。「未確認」の表示を外せるのは、製品の関門が受け付ける承認済みのrig profileで描いた合成だけで、ADR-0036決定2の5の確かめ（#309。ライブの枠が撮影画像の範囲を拡縮と平行移動だけで写すこと）が済んだ後に限る。承認済みのprofileがあるだけでは外れない。ファイル・環境変数・レジストリの値・コマンドラインのoption・UIの自動操作では外せない。
   - #385のゲートの線と、線を超えた撮影を書き出さない決まり（ADR-0037の不変条件9）は変えない。線の内側の未確認の合成を書き出してよいかは、その段で所有者が決める。決まるまでは書き出さず、未確認の合成はprivateな未校正の記録（ADR-0046の報告の書式）にだけ残す。
     - 追記（ADR-0046の改定案2・#437）: 上の2文は、ADR-0046の改定案2（Accepted、※未実装）で改める。線の内か外かによらず、未確認の合成は、使う人が警告と数を見て「出力する」を選んだ時だけ書き出し、記録に未確認のまま出力した事と、線を超えていた時は線を超えたまま出力した事を残す。自動では書き出さない。#385のゲートの線の数は変えない。
   - Cは表示専用のまま（ADR-0036決定1の5）。Cの画素を保存せず、撮影・保存の合成の入力にしない。
   - 製品のbuildに入れる時期と、既定OFFのoption（ADR-0033の4節、ADR-0036決定1の2の副項）の扱いは、段1の設計で決める（※要確認）。buildに入っても、#293のD1（合成ができるまでリリースしない）とD2（配布は社内のPCだけ）は変えない。
5. **自動調整と位置のボタン**（ADR-0046とAGENTS.mdの#437の行の範囲を広げる）: ADR-0046の確定した位置、自動調整（窓で最初にライブを始めた時と、ボタンを押した時）、手の刻みのボタンを、いつもの撮影用アプリでも同じ決まりで使う。自動の調整は決めた時だけ走り、裏の追従・時間での戻り・再試行はしない。流れは「ワンボタン調整 → （ここでは自動で調整しない）→ 撮影準備」。撮影の時の扱いは、#437の別の変更で決まった形に従う。
   - 追記（ADR-0046の改定案2・#437）: いつもの撮影用アプリでは、ライブの映像からの推定で確定した位置を動かさない（推定のボタンを持たず、ライブを始めた時にも推定しない）。位置が動くのは、両台撮影の後の写真からの直し、手の刻み、「自動に戻す」、条件の変化だけ（`AGENTS.md`のADR-0050の項の(c)）。写真からの直しと撮影ボタンを押した後の流れは、ADR-0046の改定案2（Accepted、※未実装）に従う。
   - 追記2（#351・#437、2026-12-07の所有者の決定。「所有者の要件と決定」の10）: 上の追記のうち、いつもの撮影用アプリは「推定のボタンを持たず、ライブを始めた時にも推定しない」の部分は、所有者が改めた。いつもの撮影用アプリにも、開発用プレビューと同じ［自動調整］を入れる（※未実装）。
     - アプリでいちばん最初にライブを始めた時と、校正を変えた後に最初にライブを始めた時に1回、映像からカメラの位置を合わせる。あとは［自動調整］を押した時だけ合わせ、勝手には動かない。
     - 手で直した後でも、［自動調整］を押すと映像から合わせた位置に置き換わる（開発用プレビューと同じ）。
     - 合わせている途中に撮影を押すと、合わせる前の位置で撮る。途中でライブを止めた時は、次にライブを始めた時に1回だけ続ける。
     - 撮影の後に写真でずれを直す働きと「自動に戻す」は、今のまま。カメラに送る命令は増えない。
     - 位置が動くのは、この映像からの推定、両台撮影の後の写真からの直し、手の刻み、「自動に戻す」、条件の変化だけ（`AGENTS.md`のADR-0050の項の(c)）。
     - 推定はCamera Agentの中で、開発用プレビューと同じ共有の部品で行う。撮影用アプリの画面は押下を送り、返ってきた文を出すだけ（決定2）。
     - 撮影用アプリでこの推定を有効にする変更は、securityのレビュー（実装を読みHIGH 0）を通り、ライブで決めた位置がそのまま写真の合成（JPEG）に使われる事と、開発用プレビューと撮影用アプリが同じ映像で同じ位置になる事の試験が通った後にだけ、mainに入れる（決定2の一致の試験）。
     - 追記（#460、2026-12-16の所有者の決定。「所有者の要件と決定」の25）: 上の「最初にライブを始めた時」「次にライブを始めた時」は、登録の2台がそろって始まったライブを言う。1台だけのライブ（`AGENTS.md`のADR-0050の項の(a)）では推定をせず、［自動調整］・手の刻み・「自動に戻す」を断り、位置・出どころ・serial・手で入れた量を動かさない。頼まれた推定と、途中でライブを止めて残した推定は残し、次に2台がそろって始まったライブで1回行う。
6. **ワンボタン校正**: 開発用プレビューと同じjobと同じ範囲の決まり（#434、ADR-0048）で、いつもの撮影用アプリにも置く。範囲の外では作り直さず、戻す向きと量を出す（追記 #470、2026-12-28: 所有者が改めた。範囲の外でも、マットの道で校正が作れる時は止めずに、測った量を入れた警告つきで出す。決定8と、ADR-0048の「所有者の要件と決定」の11・12）。開発用の決まりは校正の側で先に決め、実機で初めて押す前に所有者に声をかける。いつもの撮影用アプリで使い始めるのは、その決まりがAcceptedになった後。
   - 追記（#434、所有者の決定。「所有者の要件と決定」の6）: 開発用プレビューの校正の見本で継ぎ目が線に届かない時の扱いは、ADR-0048の「人が決める事」の5に移した（ADR-0048を入れた変更）。
   - 追記（#351・#434、校正の段の前の決まりの文の承認）: いつもの撮影用アプリでワンボタン校正を有効にする変更から、撮影用アプリに出すのはマットの道（マットだけの組 → 図面を置いた組）だけにする。1組の道（「撮影して校正する」）は開発用プレビューに残す。決まりはADR-0048。
   - 追記（#351・#439、決めた後の合成。「所有者の要件と決定」の13）: 図面を置いた組の決めた後の合成（使う・未確認のまま使う・やめる。書けなかった時と期限切れの時を含む）と、期限か止めだけが立った図面の組の合成は、開発用プレビューの窓とCamera Agentの両方で次のとおりに作る。実装は入っているが、ビルドと試験の実行はこれから（2026-12-08の時点で未実行）。
     - 条件: 合成を始める時に読み直した、いま有効な条件v3。窓は`SelectFixedComposite`で読み、Camera Agentは`ReadConditionV3InForce`（`agent_stage2_condition.hpp`。中身は同じ`SelectFixedComposite`）で読む。
     - 位置: 撮った時の条件と同じ間は、撮った時の位置（無ければ位置なし）。条件が替わった時（校正を使った時と、結果の画面の間に別の道具が改訂を足した時）は、撮った時の位置（手で直した位置を含む）を捨て、新しい条件自身の位置（基準の姿勢、紙の面なし）で作る。条件が替わるとライブの位置も条件の位置に戻る（ADR-0046の決定10）。新しい条件自身の位置で作る形は、所有者の決定（「所有者の要件と決定」の13）で入れる側に決まった。
     - 規則の関数は1つ（`DecidedPairPosition`、`pair_review_registration.hpp`）で、窓（`RecalibrationDecidedPosition`）とCamera Agent（`DecidedComposeSetup`）が同じ関数を呼ぶ。撮った時の条件は、窓は撮影を頼んだ時の選択（`pending_condition_sha256`）から、Camera Agentは撮影の設定の選択から取る。2つが同じ位置・同じ文になる事は、試験（`tests/agent_stage4_recalibration_tests.cpp`）で固定する作りにした。
     - 流れが見込んだ改訂（書いた改訂。書かなかった時は図面を撮った時の改訂）と違う改訂で作った時は、Camera Agentは結果の行`calibrationRevision`に、窓は`calibration_note`に、同じ文「図面の写真は、いま有効な校正（改訂 N）で合成しました。」（`RecalibrationComposedOnInForceRevisionText`）を出す。行の扱いは`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「結果の行」。
     - 残る違い（#304の候補）: 有効な条件を読み手が断った時（基準の姿勢が範囲の外、出どころが2つ）と読めなかった時、Camera Agentは撮った時の条件で合成して改訂の行を出さず、窓は理由を付けて合成を飛ばす。試験（`TestDeskDecidedWithARefusedCondition`）は、この違いをそのまま固定している。ただしCamera Agentの合成の印は、何も書かなかった道でも、合成に使った条件の印だと確かめられる時（机が印と一緒に持つ条件が、合成に使った条件と同じ時）だけその印にし、確かめられない時は未確認（`unknown`）にする。読めなかった時は書いた道と同じログ`condition_reread=0`を1回出す。画面の行は既存の「未確認の校正で合成しました」だけで、新しい文は足していない（実装の事実。所有者の決定ではない）。試験は`TestDeskDecidedWithAnUnreadableCondition`と`SceneDecidedComposeMarkOf`。
     - ふつうの対の撮影の印（実装の事実。所有者の決定ではない。#351・#439の読み48のM1・M2と、読み50のH1〜H3・M-a・M-bを直した）: 印は、その合成に使う条件（押した時にライブのセッションが描いている条件。撮影の側が凍結した映像の条件は、同じ錠の下で直前に取るその写しなので同じ）の印にする。セッションが押した時にその条件のSHA-256を渡し（`mark_pair_job`の第2引数）、v3の条件を読んでいない時は、窓が印なしにするのと同じに印を付けない。机が持つ印が、その条件の印だと分かっている（有効な改訂がその条件だと分かっている時に読んだ、または書いた直後）なら、設定も印も読まずにその印にする。そうでない時は、有効な改訂を設定から1回読み、それがセッションの条件の時だけ印を読んで机に残す（次からは何も読まない）。有効な改訂が別の改訂の時（別の道具が、セッションが条件を読んだ後に足した時）、読めない時、読み手が断る時は未確認（`unknown`）にし、机は何も書き替えない。前の条件の印と、`calibration`の問い合わせで最後に渡された条件は、印の根拠にしない。`calibration`の問い合わせでセッションの条件が替わった時も、机は有効な改訂を先に読み、セッションの条件と同じ時だけ印を読む（違う時と読めない時は、条件の名前を残したまま未確認にして印は読まず、次の押下でもう一度確かめる）。机が書いた直後は、書いた改訂とその印を1組として持ち、Liveを張り直してセッションがその改訂を読んでも読み直さない。ふつうの使い方（条件が替わらない）では、条件と印は1つの条件につき1回ずつ読み、押すたびには読まない。窓との違い（実装の事実。どれもAgentが未確認の側に倒れる。名前を挙げて試験で固定する）: (1) 別の道具がLiveの動いている間に改訂を足し、その前に問い合わせも押下もしていない時、窓はセッション開始で読んだ印を出し、Agentは未確認。(2) Liveを張り直した後、問い合わせも押下もせずに押し、その時に設定が読めない（読み手が断る時を含む）時、窓はセッション開始で読んだ印を出し、Agentは未確認（読める時の次の押下で印を読む）。(3) Liveを張り直していなくても、一度も問い合わせず押下もしていない時に設定が読めなければ、窓は印を出し、Agentは未確認。どの場面でも、Agentは、その条件の印だと確かめていない印を出さず、「確認済み」も付けない。画面の文・行・記録・ログに新しい物は足していない。窓との一致と上の違いは`ScenePairMarkWindowAndAgent`、机の持ち方は`SceneDeskKeepsTheConditionOfItsMark`で固定する。窓の側の写し`WindowSession`は、窓と同じ名前・同じ文で書き、`tests/settings_root_source_tests.cmake`の6が窓・写し・開発用の画面の呼び出しの文を1回ずつ縛る作りにした。書いた直後からLiveを張り直すまでの間の画面の「有効な改訂」の欄は、古い番号と新しい印の組が出うる（#304の候補）。
7. **水準器**（AGENTS.mdの#342の行を製品にも広げる）: 開発用プレビューと同じ部品で、どちらへ傾いているかと、今は平行かを出す。値はライブのframeのheaderから読み、命令を足さない（ADR-0036決定2の1-b）。読み方と見せ方は#440の決まり（AGENTS.mdの#342の行を改める変更）に従う。その変更がmainに入るまで、いつもの撮影用アプリは水準器の状態（向きと平行）を出さない。撮影してよいかの判定には使わない（`AGENTS.md`の#342の項。下の「写真から測った傾きの決まりの文の承認」の追記）。
   - 追記（#440・#351）: #440の変更は、本ADRのAcceptedと同じ統合でmainに入る（AGENTS.mdの#342の項）。いつもの撮影用アプリに出すのは、その項の(1)（本体の水準器。ライブのframeのheaderから読む）だけで、(2)（写真から測ったテーブルに対する傾き。開発用プレビューの水準器の欄に出す）は、所有者が広げると決めるまで開発用プレビューのまま。吊り下げのリグではレンズが下を向くので、(1)は傾きの量を出さない。写真から測る値が撮影用アプリに出るとしても、写真を撮れる段3からになる。
   - 追記（#351、段2の前の決まりの文の承認。「所有者の要件と決定」の8）: 撮影用アプリで本ADRの載せる順の段2を有効にする変更から、撮影用アプリのカメラ本体の水準器の行は、本体の値が水平に近いと言う時だけ、左右と前後の数を出す。それ以外の時（吊り下げのリグでレンズが下を向いている時を含む）は、量・向き・平行に触れない決まった1文だけを出す。本体の値からは、どの時も「平行」と出さない。
   - 追記（#351、写真から測った傾きの決まりの文の承認。「所有者の要件と決定」の9）: 上の#440・#351の追記の(2)（写真から測ったテーブルに対する傾き）は、本ADRの載せる順の段3から、いつもの撮影用アプリにも出す。Camera Agentが開発用プレビューと同じ部品で、同じ時・同じ優先度・同じ上限のもとで、撮影用アプリ自身の両台撮影の検証済みの原画像2枚から測り、状態・向き・写真を撮ってからの経過を、同じ文と同じ線で出す。校正の組と一台の撮影では測らない。値は表示とログだけで、撮影してよいかの判定・合成・位置・設定・校正には使わない（`AGENTS.md`の#342の項）。時刻は文に入れない。開発用プレビューの傾きの文も、その状態と文を窓の外の部品に移す変更から、時刻ではなく経過で言う。段3のその変更が入るまで、撮影用アプリは(1)だけを出す。
8. **変えない物**: 約0.11 mmの線（#385）の数。目安の線の値（カメラの傾き3.5°、図面の下が削られる幅3.5 cm、右の端の食い違い3 mm。所有者の決定）。線を超えたら黙って補正せず、測った数を知らせて、警告つきで出す（止めない。所有者の決定2026-12-27、ADR-0048の「所有者の要件と決定」の12。それまでは「知らせて止める」）。一台での撮影（`SingleCamera`。ADR-0023・0024、ADR-0039の決定1）。受入の回数と数え方（ADR-0030・0032）。いつもの撮影用アプリの受入は、開発用の確認と別の系列にし、撮影の段の前に所有者に聞く。シャッターの同期を保証しない（`CON-002`）。
9. **フォーカスの範囲**。AFと近遠の微調整はADR-0036決定2の2-aの条件・安全レビュー・一致試験を満たした版で有効にする。AF枠の移動、ライブを開いたまま撮る探り（ADR-0044）、設定の書き込み（ADR-0038・0041。段Cは別に決める）、色の推定（ADR-0043）は開発用に限る。撮影はAFなし。操作は人の押下に限り、自動操作とコマンドからの入口を設けない。
   - 追記（#351・#416、2026-12-07の所有者の決定。「所有者の要件と決定」の11）: 上の「設定の書き込み（ADR-0038・0041。段Cは別に決める）」を開発用に限る部分は、所有者が改めた。撮影用アプリの「設置・校正」から、開発用プレビューと同じ「カメラの設定」を使えるようにする（ADR-0038の段C。※未実装）。中身は「所有者の要件と決定」の11の和文のとおりで、`AGENTS.md`のADR-0050の項の(g)。書く処理はCamera Agentの中で開発用プレビューと同じ共有の部品で動き、撮影用アプリの画面は表示と押下の受け渡しだけで、設定の値そのものをCamera Agentへ送らない（送るのは台・項目・一覧の何番目かだけで、番号を値に戻すのはCamera Agentが自分でカメラから読んだ一覧）。既定のbuildには書き込みの処理を入れず、専用のbuildの時だけ入れる。有効にする変更は、securityのレビュー（実装を読みHIGH 0）を通り、開発用プレビューと撮影用アプリが同じ読みと同じ選択から同じ計画・同じ書き込み・同じ文になる事の試験が通った後にだけ、mainに入れる。ライブを開いたまま撮る探りと色の推定は、開発用に限ったまま。AF枠の移動は、下の追記2。
   - 追記2（#442、2026-12-10の所有者の決定。「所有者の要件と決定」の15）: 上の「AF枠の移動…は開発用に限る」の部分は、所有者が改めた。撮影用アプリでも、既定OFFのoptionで作った版の時だけ、AF枠を動かせる（※実機では未確認）。カメラごとの表示で押すと、そのカメラの枠だけが動く。つないだ映像を1回押すと、両台の枠がその場所へ動き、その場所が写っていないカメラは、同じ高さで一番近い写っている所へ動く。ダブルクリックの2回目は、枠が置けたと本体が答えたカメラにだけAFを1回送る合図で、2回目を押さない限り移動の後にAFはしない。1回のクリックで各台へ送る枠の移動は多くて1回で、並べて待たせず、送り直さない。結果が分からない時は送り直さずに両方のライブを止める。MFの時と撮影の間は送らず、設定は書かない。撮影はAFなしのままで、AFと撮影を1つの操作にまとめない（ADR-0039の3）。中身は`AGENTS.md`の#426の項とADR-0050の項の(f)。点の写し・送る決め・画面の文はCamera Agentの中で作り、WPFは表示と押下の受け渡しだけ（決定2）。有効にする変更は、securityのレビュー（実装を読みHIGH 0）を通った後にだけ、mainに入れる。このうち「ダブルクリックの2回目は…AFを1回送る合図」の部分は、16（#444）で取り下げた（下の追記3）。
   - 追記3（#444、2026-12-10の所有者の決定。「所有者の要件と決定」の16）: 上の追記2のダブルクリックの2回目のAFは取り下げた。ダブルクリックの2回目以降は何も送らず、撮影用アプリの組み立てでは`A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED_FOCUS`を使わない。AF枠の位置でのAFは、撮影準備の画面のCtrl+Fで頼む。Ctrl+Fの1回で、WPFはAFの押下を左のカメラ→右のカメラの順に1回ずつ渡し、Camera Agentがそれぞれを AFボタンの押下と同じ検査で決める（ADR-0036決定2の2の追記2）。2台の道ではフォーカスの欄（見出し・カメラの選択・AF・近くへ・遠くへ）を出さず、近遠の微調整はその道では押せない。ライブの映像の拡大の吹き出しは表示だけで、何も送らない。中身は`AGENTS.md`の#426の項とADR-0050の項の(f)。※実機では未確認。
   - 追記（#426、2026-12-28。「所有者の要件と決定」の28）: 開発用に限る「ライブを開いたまま撮る探り」は、ADR-0044の段Pの事。撮影用アプリの借りる撮影は、28のとおり既定OFFのoptionで入れる。「撮影はAFなし」は変えず、借りる撮影でも同じ。
10. **カメラの数**: 部品はカメラの一覧から作り、2台に固定した書き方を新しい部品・欄に増やさない（ADR-0045）。
11. **入口と記録**（AGENTS.mdの#426・ADR-0044の行と同じ扱い。#416段Bの行にある、所有者が1回だけ許した操作を自動で押してよい例外は持ち込まない）: いつもの撮影用アプリのカメラの操作（実機にsessionを開く操作と実機に何かを送る操作のすべて。ライブの開始と停止、AF、撮影など。あわせて自動調整、位置のボタン、ワンボタン校正）に、コマンドラインと自動の入口を作らない。新しいCamera Agentは、開発用プレビューの診断用のコマンドラインのmodeを持たない。担当は、実機につながった状態でこれらをUIの自動操作・合成した窓メッセージ・スクリプトで押さない。合成した入力を送るのは、カメラを使わない試験だけ。ログ・画面の文・合成の記録は、カメラをaliasだけで呼び、実カメラの識別子とWPD serial digestを出さない（ADR-0039の不変条件8）。
   - 追記（ADR-0046の改定案2・#437）: 上の操作の列の「自動調整」は、決定5の追記により「自動に戻す」に替わる（`AGENTS.md`のADR-0050の項の操作の列）。入口と記録の扱いは同じ。
   - 追記2（#351・#437、2026-12-07の所有者の決定。「所有者の要件と決定」の10）: 決定5の追記2により、上の追記の「替わる」を改め、操作の列は「自動調整」と「自動に戻す」の両方を含む（`AGENTS.md`のADR-0050の項の操作の列）。入口と記録の扱いは同じ。
   - 追記3（#351・#416、2026-12-07の所有者の決定。「所有者の要件と決定」の11）: 決定9の追記により、上の操作の列は「カメラの設定」のボタンも含む（`AGENTS.md`のADR-0050の項の操作の列）。入口と記録の扱いは同じ。`AGENTS.md`の#416の段Bの項にある、所有者が1回だけ許した操作を担当が押してよい例外は、ここにも持ち込まない。
   - 追記（#351・#434、校正の段の前の決まりの文の承認）: 担当は、校正の5つの押下（始める・撮る・中止・決める・やめる）を、実機がつながっているかどうかに関わらず、UIの自動操作・合成した窓メッセージ・スクリプトで押さない。合成した入力を送るのは、カメラを使わない試験だけ。この決まりは、押下が撮影用アプリに入る前から効く。
   - 追記4（#351、2026-12-09の所有者の決定。「所有者の要件と決定」の14）: 決定3の追記により、上の操作の列は、片台撮影の2つのボタン（［CAM-A だけ撮影・保存］［CAM-B だけ撮影・保存］）も含む（`AGENTS.md`のADR-0050の項の操作の列）。入口と記録の扱いは同じ。
   - 追記5（#442、2026-12-10の所有者の決定。「所有者の要件と決定」の15）: 決定9の追記2により、上の操作の列は、カメラの映像かつないだ映像の上でAF枠を動かすクリックとダブルクリックも含む（`AGENTS.md`のADR-0050の項の操作の列）。入口と記録の扱いは同じ。ダブルクリックのAFは16（#444）で取り下げた（下の追記6）。
   - 追記6（#444、2026-12-10の所有者の決定。「所有者の要件と決定」の16）: 決定9の追記3により、上の操作の列は、AF枠を動かすクリックとCtrl+Fを含む（`AGENTS.md`のADR-0050の項の操作の列）。担当は、実機に対してCtrl+F・クリックを、UIの自動操作・合成した窓メッセージやキー・スクリプトで送らない。合成した入力を送るのは、カメラを使わない試験だけ。入口と記録の扱いは同じ。
   - 追記7（#451、2026-12-11の所有者の指示。「所有者の要件と決定」の20）: 決定3の追記により、上の操作の列は、撮影の画面の［カメラ用のプログラムを起動する］も含む（`AGENTS.md`のADR-0050の項の操作の列）。押してもライブは始めない。入口と記録の扱いは同じ。担当は、実機がつながっているかどうかに関わらず、これをUIの自動操作・合成した窓メッセージ・スクリプトで押さない。合成した入力を送るのは、カメラを使わない試験だけ。

### 載せる順

| 段 | いつもの撮影用アプリに増える物 | 前提 |
|---|---|---|
| 下ごしらえ | 増えない（開発用プレビューの流れを窓から切り離し、同じ進行役を呼ぶ形にする） | 本ADRと関係なく進めてよい |
| 1 | 2台とも動く映像 | ADR-0036決定2がAccepted（済み、#351）。製品のライブのgateとchannel（ADR-0036決定2の1-a）、それを通して送るCamera Agent（パイプと組み立てを含む）が、securityのレビュー（実装を読みHIGH 0）を通った後。実機は所有者に声をかけてから |
| 2 | 「未確認」と数付きのC、手で位置を動かすボタン、本体の水準器（自動調整は決定5の追記と追記2、水準器の出し方は決定7の段2の追記のとおり） | 開発用プレビューで、cmのずれが消えた合成を所有者が見た後（所有者の回答の5で満たしたと読む。数pxのずれが残り「未確認」と出る状態のまま出してよい、という回答のため。※読み方、所有者に見せる）。水準器は#440の変更がmainに入った後（決定7） |
| 3 | 撮影と保存。手で動かした分が写真の合成にも出る。撮影の後の写真からの直し（決定5の追記）。ライブの映像からの［自動調整］（開始時とボタン。決定5の追記2）。写真から測った傾き（向きと平行。決定7の追記）。撮影結果の［詳細確認（継ぎ目・原寸）］の窓（見るだけ。継ぎ目の線はこの窓の中だけで、はじめは出さない。「所有者の要件と決定」の12） | ADR-0039がAccepted（済み、#351）で、ADR-0039の「撮影の段に入る前の条件」の8項目がすべて満たされた後。受入の計画を所有者が承認 |
| 4 | ワンボタン校正 | 校正の決まりがAccepted、校正の枝がmainに入っている。Camera Agentが設定の置き場に書く道と、開発用プレビューと撮影用アプリが同じ置き場と同じ読み方を使う事の試験が、securityのレビュー（実装を読みHIGH 0）を通った後（「所有者の要件と決定」の8。ADR-0048の「撮影用アプリで使う時」の6） |

各段の`docs/OPERATOR_UI_SPEC.md`の書き換えは、その段の変更で行う。

実機で使う時は、担当が始める回ごとに、また誰が始めるかによらず各段を実機で初めて使う時に、機体・回数・止める条件を挙げて所有者の合図を受ける。ライブと撮影の製品の受入は、これとは別に、ADR-0036決定2の4とADR-0039の「製品の受入」の承認を受ける。

追記（#351・#416、2026-12-07の所有者の決定。「所有者の要件と決定」の11）: 撮影用アプリの「カメラの設定」の書き込み（決定9の追記）は、上の表に行を足していない。有効にする条件は決定9の追記のとおり。実機で初めて試すのは、段3の撮影を実機で確かめる回の後半で、その回の撮影の確認（アプリで撮影・画像のマージ・映像でずらした分だけ画像もずれる事・画像の出力）を先に済ませた後。手順の案と止める条件は「所有者の要件と決定」の11。この時も、上の段落の所有者の合図を受ける。

追記2（#351、2026-12-09の所有者の決定。「所有者の要件と決定」の14）: 片台撮影（決定3の追記）も、上の表に行を足していない。有効にする条件は決定3の追記のとおり。実機で初めて使う時は、上の段落の所有者の合図を受ける。

### #29の設計原則のうち置き換わる文

| #29の文 | 置き換える決定 | 置き換えた後 |
|---|---|---|
| 一台選択式 Live View（二台同時LVは対象外） | #351の所有者の決定（本番でもWPD、2台同時のライブ）、ADR-0036決定2の改訂案、本ADRの決定3 | 2台とも動く映像を出す。CAM-A・CAM-Bの表示は技術担当者向けに残る |
| LV切替は手動のみ。自動交互切替は実装しない | 置き換えない | 両方が動くので切り替えは表示の選択だけになる。自動の交互表示はしない |
| LVフレームは原画像・合成の入力に使用しない | ADR-0036決定1の5（Cは表示専用）、ADR-0046（ライブで決めた位置を写真の合成に使う）、本ADRの決定4・5 | ライブの画素は今までどおり原画像・合成の入力にしない。ライブで決めた位置（画素ではなく位置の値）は写真の合成に使う |
| 「プレビュー表示のみ・原画像／合成には不使用」を常設表示 | 同上 | 文を直す（ライブの画素は使わず、位置だけを使う事が分かる文。文は段2で決める。※要確認） |
| ステージ「合成プレビュー」= ライブ側=動画、非ライブ側=最終フレームの静止画 | 本ADRの決定1・3 | 両側とも動く映像のC。「未確認」と数を付ける |
| fail-closed／自動リトライ0／`OperatorActionAvailability`による操作可否の一元管理 | 置き換えない | そのまま。自動調整・位置のボタン・ワンボタン校正・水準器の操作も同じ一元管理に入れる |
| 配色テーマ、SIMULATEDバッジ等の既存表示契約 | 置き換えない | そのまま |

### 影響と改定の対象

本ADRがProposedの間は、どの対象にも追記を置かない（※案）。承認の時に、下の対象に「ADR-0050で改定」の追記を置き、本文の書き換えは段ごとの変更で行う。

追記（#351の承認）: 本ADRはAcceptedになった。下の対象のうち、ADR-0036決定1の1・4・7・9、ADR-0033の4節、ADR-0034の不変条件1、#293のD1（`docs/CURRENT_STATUS.md`）、`FR-UI-003`・`FR-LV-001`・`FR-LV-003`、`docs/OPERATOR_UI_SPEC.md`に「ADR-0050で改定」の追記を置いた。AGENTS.mdの項は入っている。ADR-0046の改定案（撮影の時は合成を動かさない）は、同じ統合でAcceptedにした（ADR-0046のその節の状態の行）。決定5のとおり、いつもの撮影用アプリでも同じ決まりを使う。本文の書き換えは段ごとの変更で行い、それまでは各対象の今の文面が今の画面を表す。

| 対象 | 今の文の要旨 | 改定の方向 |
|---|---|---|
| ADR-0036決定1の1・7 | 製品のCは承認済みのprofileだけで描き、無い間は操作者の画面に出さない | 決定4の条件で、承認済みのprofileの前でも「未確認」と数付きで出す |
| ADR-0036決定1の4 | Sを確かめた後でなければ「保存される合成と同じ見た目」と言わない。確かめられなければCを出さない | 「同じ見た目」とは言わないまま、確かめる前は「未確認」と出して表示する |
| ADR-0036決定1の9 | 計算は小さなDLLにしてWPFから呼ぶ | 決定2のとおり、計算はCamera Agentの中、WPFは表示だけ |
| ADR-0033の4節 | 製品の合成はapprovedだけ。評価専用の合成は製品と別のexe・既定OFFのoption | M2Adapterの拒否は変えない。未確認の合成をCamera Agentの中で作る事を例外に足す。buildの扱いは段1で決める |
| ADR-0034の不変条件1 | 製品の合成はapprovedのprofileだけ | 未確認の合成は製品の合成（product manifest）に数えない、と読む（※読み方） |
| ADR-0046 | 開発用プレビューの固定の合成条件v3に限る | いつもの撮影用アプリにも広げる |
| #293のD1 | 二台は評価経路のまま、製品の位置づけを変えるADRは作らない | 後半は#351の決定で置き換わったと記録する（ADR-0039）。「合成ができるまでリリースしない」は残す |
| `FR-UI-003`、`FR-LV-001`、`FR-LV-003` | 一台選択式のライブ、SDK経由 | ADR-0036決定2の改訂案の表と合わせて直す |
| `docs/OPERATOR_UI_SPEC.md` | 一台選択式、実機のフォーカス無効、承認済みのprofileが無い間はCを出さない、ほか | 段ごとに書き換える。書き換わる所の一覧は本ADRの承認の時に#351の子のIssueに置く |
| AGENTS.md | 開発用に限った行（#331〜#342、#437ほか） | 新しい項を1つ足し、関わる行の末尾に参照を足す（文の案は別のcommit） |

### 範囲外と未決

- 出す数の種類と置き場所（決定4、段2の設計）。追記（#351、段2の前の決まりの文の承認）: 段2のつないだ映像の帯に少なくとも出す物は、決定4の追記に書いた。
- 線の内側の未確認の合成を書き出してよいか（決定4。その段で所有者が決める。決まるまでは書き出さない）。追記（ADR-0046の改定案2・#437）: 撮影ボタンを押した後の流れでは、使う人が警告と数を見て「出力する」を選んだ時だけ書き出す形に決まった（決定4の追記）。
- 製品のbuildにCamera Agentと未確認の合成を入れる時期とoption（決定4）。
- 水準器を撮影してよいかの判定に使うか（決定7）。追記（#351、写真から測った傾きの決まりの文の承認）: 使わない（決定7と、その追記。`AGENTS.md`の#342の項）。
- 「非原画像・非合成入力」の常設の文の直し方（#29の表）。
- いつもの撮影用アプリの受入の系列（撮影の段の前に所有者に聞く）。
- カメラごとの映像の置き場所（技術担当者向けの表示の置き場所、ADR-0036決定1の6。段1の前に写しを見せて聞く）。
  - 追記（#351、段2の前の決まりの文の承認の問い3。「所有者の要件と決定」の8）: カメラごとの映像は、ステージの表示の切り替えで出す（切り替えを置く事を所有者が決めた）。選べるのは「つないだ映像」と「カメラごと」（登録したカメラの映像を並べる）で、既定は「つないだ映像」。切り替えは人が選んだ時だけで、自動では切り替えない。「カメラごと」の間は手の刻みを押せない（既定から後の細目は、設計の側の裁きと前からの決まりから入れた）。これでADR-0036決定1の6の「表示の切り替え」を選んだ。画面の言葉での書き方は`docs/OPERATOR_UI_SPEC.md`の段2の節。
- 線の厳しさ（継ぎ目のゲートの線など）を設定で選べるようにするか。アプリのリリースには関係しない（所有者の決定、「所有者の要件と決定」の5）。検討するとしても、リリースの範囲の外で扱う。線の数字は変えない。
- 寿命の終わりの予告（#451）。Camera Agentが撮影の行で「あと約N分で決まりどおり終わります」と知らせる案（文の持ち主はCamera Agent、しきい値は※仮定の30分）は、今回は入れない（担当の案を所有者に見せた）。入れる時は`state`の欄を増やさず、撮影の行の種類を1つ足す形にする。
- 寿命の終わり近くで撮影を断る時の文が、寿命専用の文でない事（#451の設計で読んだ範囲。※要確認。#450のM相当として別票）。
- 結果から校正を開いた時に、Camera Agentが結果を片付けると、画面も確かめなしで結果を片付ける道（`ReconcileResultAfterCalibration`）。#451の確かめの窓の範囲の外。
- 終了コード10で終わった後の次の起動が、預かりの印のため終了コード6で失敗し、「カメラを別のアプリが使っている可能性があります」という合わない文が出る見込み（※要確認）。直すなら、寿命の文に終了コードごとの「起動し直しを勧めるか」を足し、ライブの段と撮影の段の両方で使う形で別票にする。
- 読みの輪が予期しない例外で黙って止まる件（#450のM-1）。#451の終わりの見つけ方は読みの輪に頼るので、早めに直す。

### ADR-0050で所有者に承認していただく点

1. 本ADRの本文と、`AGENTS.md`に入れる文（別のcommit）。向きは所有者が「はい」と答えた（#351）。
2. #293のD1の後半を置き換わったと読む事（ADR-0039）。

回答（#351）: 1は、所有者が決定にしてよいと答えた（「所有者の要件と決定」の5）。本文と`AGENTS.md`の項は、入れた後に所有者に見せる（見せ済みかは※要確認）。2は、ADR-0039を決定にしてよいという回答に含むと読む（※読み方、所有者に見せる）。

### 承認後の作業

- 済み（#351）: 状態をAcceptedにし、決定日の行を改めた。上の対象の一部に追記を置いた（「影響と改定の対象」の追記）。`AGENTS.md`の項は入っており、その中の承認を条件にした1文を、Acceptedに合わせて改めた。
- 済み（#351）: ADR-0036決定2の改訂案とADR-0039を、同じ変更でAcceptedにした（段1・段3の前提）。
- 段ごとのIssueを#351の子として立てる（文面は所有者に見せてから）。

## ADR-0051: カメラの左右の入れ替えと、カメラごとの映像の90°の回転（本体の名前・置き場所・向き）

- 状態: Accepted（2026-12-28、所有者。決まりの文と、まだ確認していなかった画面の文を、見せた紙のとおりに承認した。起票時はProposed）。所有者は向きと5つの問い（下の「所有者の要件と決定」）に答え、画面の文の1〜6を承認した。実装は2026-12-28にmainへ入れた（枝`claude/issue-470-turned-range`の統合）。カメラなしの試験と読みまで済んだ。実機では、所有者が2026-12-25に縦向きの並びで校正と撮影を行った（そこで出た範囲の指摘は#470で直した）。決めた手順での受入はしていない。本ADRの変更は文書だけで、コード・試験・書式は変えない。
- 起票日: 2026-12-19
- 関連: #463（入れ替えと回転）、#464（全体の読みの結果と直し）、#304（読みで残った物）、#437（ADR-0046、確定した位置）、#434（ADR-0048、ワンボタン校正）、#351（ADR-0050）、#458（元の画像の出力）、#309（ライブの枠と撮影画像の対応S）、ADR-0023、ADR-0037、ADR-0039（決定5）、ADR-0045、ADR-0046、ADR-0048、ADR-0050、`src/m2/include/a0/m2/experimental/rig_placement.hpp`、`src/m2/include/a0/m2/experimental/quarter_turn.hpp`、`src/m2/include/a0/m2/experimental/fixed_composite_condition_v3.hpp`、`src/phase0/include/a0/phase0/record_store/agent_settings.hpp`、`src/phase0/include/a0/phase0/experimental/wpd_agent_rig_layout_press.hpp`、`src/phase0/include/a0/phase0/experimental/rig_layout_text.hpp`、`src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp`、AGENTS.md（#309のSの項、#437の項、ADR-0050の項の(d)(f)(g)）
- 背景: 今までの作りは「CAM-Aが左で基準、CAM-Bが右で動かす側」「向きは2台そろって0°か180°」を決め打ちにしていた。左右を逆に付けた時は、登録し直し・`S`の測り直し・アプリの作り直し・レンズの校正のやり直しが要り（ADR-0039決定5の追記の続き、ADR-0048の範囲外）、現場では直せなかった。縦向きに付ける道は無かった。合成の正本は今も「原稿の座標 → 射影 → カメラの生の画素」で、つないだ映像も同じ表で描き、向きは表の最後の1段だけで効く。マットの道の校正は2台の写像を両方作り直し、レンズの値は親のまま残す（ADR-0048決定1）。このため、並びと向きを入口で付け替えれば、後ろの合成・推定・校正はそのまま使える。

### ADR-0051の所有者の要件と決定（#463）

1. 依頼（所有者の言葉、2026-12-17）:
   > ・カメラの画面上でAB左右逆につけてしまったりしたときにマウスドラッグで入れ替えができること
   > ・映像の回転機能（今はカメラを横向きにつけているが、縦につける可能性がある）
   > ⇒出力されるものは映像とイコールになるように
   > ・どの向きに回転、カメラの左右入れ替えをしても同じロジックで校正/補正がかかること
2. 入れ替えた後も、名前（CAM-A／CAM-B）は本体についたまま。画面は「左: CAM-B」「右: CAM-A」と出す。
3. 縦向きに付ける時も、2台は左右に並ぶ。継ぎ目は縦の線のまま。
4. 並び・向きを変えた直後は「設置・校正」を1回やり直す。それまでは止めずに警告を出す。
5. 「元の画像を出力する」の1台ずつの画像は、撮ったまま出す（回さない）。合成した画像は、必ず映像と同じ向き・同じ左右。
6. 校正の前にアプリを閉じても、並びを覚えている。
7. 画面の文の1〜6（下の「画面の文」）を、計画の承認でこの文のまま入れる。
8. 片方だけ回した並び（1台は横・1台は縦）も、ほかの並びと同じマットの道で校正する（決定5）。依頼の4つめ（どの向きに回しても同じロジックで校正がかかる事）に合わせて、所有者の代わりに決めた（2026-12-19。その前は断っていた。2026-12-28に所有者が承認）。
9. 承認（2026-12-28）: 所有者は、決まりの文の書き換え（`AGENTS.md`、本ADR、ほかのADRに足した注）と、まだ確認していなかった画面の文を、見せた紙（2026-12-19から12-22に足した分を含む）のとおりに承認した。所有者の答えは「はい」。紙にある変更のうち、［自動調整］が確かでない案でも位置を動かす変更（#467の一部）は、この時mainに入れた枝に無く、その決まりの文も入れていない。

所有者の代わりに決めた事（計画に書いて承認を受けた）: ドラッグの持ち手は欄の見出しの帯で、映像そのものではない（映像の上のクリックは、押した時にAF枠の移動を送るため）。回転は90°刻み・手動・カメラごと。水準器から向きを自動では決めない。並びを元に戻した時も、その並びでもう1回校正する（前の校正を自動で選び直さない。ADR-0048が後の版に回した「前の校正へ戻す」に当たるため）。これは別の並びで校正した後の事で、校正をしないまま元の並びに戻した時は、決定4のとおり校正済みに戻る。

### 決定

1. **3つの言葉を分ける**:
   - 本体の名前（alias、CAM-A／CAM-B）: 登録の身元、`S`、レンズ、止めの記録、設定の書き込み、シャッターの順、原画像とその名前（`_A`／`_B`）。並びが変わっても変えない。
   - 置き場所（左／右）: 左が基準、右が対象。合成、推定、継ぎ目、手の矢印、［左AF］［右AF］は置き場所に従う。
   - 向き: 置いた本体ごとの90°の回数（0〜3）。今の`rotated-180`は「2台とも2」と同じ。
   - 並び: `{左: {名前, 回数}, 右: {名前, 回数}}`。本体を置き場所へ結ぶのは`rig_placement.hpp`の`RegisteredIndexAt`の1か所だけ。向きを読むのは`quarter_turn.hpp`の関数だけ。
2. **安全の順序と照合は名前で決め、並びを読まない**: シャッターはCAM-A → CAM-B（ADR-0023、#389）、設定の書き込みはCAM-Bが先・CAM-Aが後（ADR-0041、AGENTS.mdのADR-0050の項の(g)）、止めの記録、身元の照合、lease、撮影の設定の承認の記録、見つからない本体（ADR-0050の「所有者の要件と決定」の25）、片台撮影は、どの並びでも今と同じ。並びを読んでよいのは、ライブの枠を合成の入力へ並べる所、撮影の時に固める設定、つないだ映像の表、つないだ映像のAF、左右の文の5か所だけ（`rig_placement.hpp`の冒頭の注）。安全の側のファイルが並びの型を名指ししない事は、ソースの検査で固める。
3. **入れ替えと回転の押下**（取り決めv3に足すだけ）:
   - 任意の読み`rigLayout`（左右の本体と回数、校正済みか、文、押せるかと理由）と、任意の押下`SwapSides`・`TurnCamera`・`TurnBoth`。押下は、画面が見た`rigLayout`の番号（`rigLayoutSerial`）を持つ。`placement`の名前は#437の確定した位置が使っているので、並びは`rigLayout`と呼ぶ。
   - どの押下も、本体に何も送らない。ライブは止めず、その場で効く。
   - 断る場面: 撮影（準備・合成を含む）、作り直し、校正の全段、カメラの設定の読み書き、位置合わせ（推定と手の一歩の確かめ）、ライブの開始・停止、AF、確かめられなかった後始末、結果の画面を出している間、画面が見た並びが今の並びと違う時。拒否の符号は増やさない（`CaptureRunning`・`SeenSerialChanged`・`SettingsWriteHold`の3つを使う）。理由の文はカメラ用プログラムが場面ごとに作る。
   - 画面: 「カメラごと」の表示で、欄の見出しの帯をもう片方の帯へドラッグすると`SwapSides`を1回送る。［左右を入れ替える］［2台とも右に 90° 回す］［2台とも左に 90° 回す］と、カメラごとの［右に 90° 回す］［左に 90° 回す］は、表示の切り替えの横の［並び・向き］を押すと開く吹き出しの中にある（所有者の声、2026-12-21「常に画面に出ているけど、でなくて良い」。ボタンの名前「並び・向き」は2026-12-28に所有者が承認）。吹き出しを開く・閉じるのは表示だけで、カメラ用プログラムには何も送らない。［並び・向き］も中のボタンも、カメラ用プログラムが読みに答えた時だけ出る。
   - 画面はカメラごとの映像を、読みの回数どおりに90°単位で回して描く。表示だけで、原画像・合成・記録は回さない。回した映像の上のクリックは、回す前の映像の画素としてカメラ用プログラムへ届く（WPFの回転の下での座標は※未検証。画面の試験で固定する）。
4. **仮の条件**: その並びの校正がまだ無い間は、有効な改訂Nから、メモリの中だけで「仮の条件」を作る。左右それぞれ、レンズは今そこにある本体の物、姿勢は前にその置き場所にあった物、向きの差だけ主点のまわりに回す。出力のラスタと継ぎ目の列は、校正の置き方の関数でもう一度決める。仮の条件は書かず、改訂の親にも候補にもしない。
   - つないだ映像は仮の条件で描き、画面の文の1を出す。仮の条件を作れない時（重なりの帯が無い、できた条件が確かめを通らない）は、つないだ映像を描かず画面の文の2を出す。
   - 撮影と出力は止めない。仮の条件で合成できた時は警告つき（画面の文の3）で、報告に仮の条件で撮った事を残す。合成できない時は原画像を保存し、［元の画像を出力する］で出せる（#458の道）。
   - 校正済みとするのは、効いている並びが最新の改訂の並びと、左右の本体・2台の回数まで完全に同じ時だけ。並びは安全の判断を変えない。
   - 撮影は、［撮影］を押した時の並びと条件（仮かどうかを含む）で固める。作り直しは報告に残った並びを使い、校正済みに格上げしない。
   - 条件を読めていて、つないだ映像がその条件では描けないと決まった時（左右のコマの保存の大きさが違う、条件をライブの大きさへ縮められない）も、撮影用アプリは両台撮影を受け付ける（#464の直しの中で見つけた。その前は、1台だけの撮影は通るのに両台撮影は受け付けないままだった）。開発用の画面と同じで、確定した位置を渡さない撮影になり、合成は2枚の原画像から作る（AGENTS.mdの#437の項）。大きさと重なりは開発用の画面と同じ関数で決める。まだ1枚も描いていない間、位置の描き直しの途中、コマが古い間は、今までどおり待つ。撮影の前の確かめ（止めの記録、登録の照合、設定の確かめ、シャッターの順）は変えない。校正の撮影も同じ入口を通る。
5. **校正**:
   - 親と並びが違う改訂を書けるのはマットの道だけ（その場で撮った2組から2台の写像を測るため）。書く改訂の番号はN+1、親はディスクの上の改訂N（親のハッシュで照合）。
   - 1組の道（開発用プレビューの「撮影して校正する」）は、効いている並びが条件の並びと違う間と、今の並び（CAM-Aが左・2台とも0°か180°）以外では、`placement-changed`で断る（画面の文は2026-12-28に所有者が承認）。
   - 片方だけ回した並び（左右で回数の奇偶が違う、32通りのうち16通り）も、同じマットの道で校正する（#464 H-3。所有者の代わりに決め、2026-12-28に所有者が承認）。立てた2枚の絵の縦横が違うので、広い探しの入口で、2枚から同じ大きさの窓を切り出して推定器へ渡し、見つかった点に窓の原点を足してから元の画素へ戻す（`fixed_composite_recalibration.hpp`の`CommonShapeWindowsOf`）。2枚が同じ大きさの時はこの道に入らず、式も順も今までと同じ。窓が取れない時は、重なりが見つからない時と同じ断りになる。前にあった断り（`sides-differ-in-shape`）、入口の警告の行、その2つの下書きの文は消した。
   - 回した並びで、仮の条件からマットの道が結果まで届く事は、カメラなしの試験で確かめた。本物の格子の読みと本物の計算で、片方だけ90°の2つの並び、2台とも90°、左右の入れ替えが候補まで届く（カメラが仮の条件のとおりに立っている絵。`recalibration_rig_layout_contracts`、2026-12-19に通過）。カメラを1°未満傾けて描いた絵では、今の並びと同じ形（左右の入れ替えだけ）でも候補の確かめの値が残り、候補に届かない並びがあった。これは測るだけの記録にしてあり、絵の作りのせいか道のせいかは※未確認（#304）。実機は※未検証。届かない時も撮影と原画像の出力は止めない。
   - 追記（#463。所有者の答え「はい」、2026-12-21。画面の文は2026-12-28に承認）: 有効な改訂Nから仮の条件を作れない並び（決定4の「作れない時」。回した後にカメラを寄せ直した時に起きる）でも、「設置・校正」は止めない。
     - 入口は開き、マットだけの写真と図面を置いた写真の2組を撮れる（その前は、1枚目の撮影で「校正の元になる条件がありません」と断っていた。画面の文の2と食い違っていた）。入口には、その並びの条件を2組の写真から作る事の知らせを1行出す（文は2026-12-28に所有者が承認）。
     - 図面を置いた写真の重なりから2台の位置を測って仮の条件をもう一度作り、そこからマットの道を始める。測り直した仮の条件も書かず、親はディスクの上の改訂N、書く改訂はN+1。
     - 合成の範囲の左の端は、左のカメラが見える所まで内側へ寄せる事がある（ADR-0048と`docs/design/recalibration-from-pair.md`の「左端は親のまま」の例外）。寄せた時は、寄せた幅を結果の画面にmmで出し、止めない（文は2026-12-28に所有者が承認）。
     - 目安の線（傾き・下の削れ・右の端）の値と測り方は変えない。傾きはマットに対して、下の削れは根の改訂に対して、右の端は基準の側の方眼に対して測るので、仮の条件の作り方の影響を受けない。
     - 校正の起点は、前の校正から運んだ位置ではなく、図面の写真から測り直した位置にする（所有者に はい／いいえ で聞いた。答えは「はい」）。
     - 図面の写真に重なりが見つからない時は`no-overlap`で止まる。左のカメラが範囲を写さない時は、校正の既定の決まりでは先に範囲を決め直して仮の条件を作り（#470。`docs/design/recalibration-from-pair.md`の3.3節）、それでも作れない時に`placement-unusable`で止まる。撮影と原画像の出力は止めない。
     - 寄せ直した後の2台の重なりが、条件の範囲に対して狭い時は、作成の確かめ（`creation-check-failed`）で止まる。継ぎ目と混ぜ幅の半分が、範囲のどの端でも2台の覆いの内側に要るためで、今までの校正と同じ確かめ。（追記 #470、2026-12-28: 今は止まる前に、撮るたびの自動の合わせ込みの幅を狭めて試し、通る幅があれば警告つきで出す。どの幅でも通らない時に止まる。）
     - カメラなしの試験で、2台とも90°回して寄せ直した絵（本物の格子の読みと本物の計算）が、図面の写真から始めて候補まで届く事を確かめた（`recalibration_rig_layout_contracts`の`#468`の場面）。実機は※未検証。
     - 仮の条件を作れる並び、今の並び、条件が無い時は、この道に入らない（今までと同じバイト）。
6. **書式**（書き手は、その並びを書ける一番古い版で書く。今の並びでは今と同じバイト）:
   - 固定の合成条件: `a0.fixed-composite-condition.v4`は、v3の`mountOrientation`の場所に`referenceCamera`・`targetCamera`（左・右の本体のalias）と、aliasごとの`mountQuarterTurns`を書く。CAM-Aが左で2台とも0か2の時はv3のまま書く。v3は読み続ける。
   - rig profile: 2.1.0は、2.0.0に`cameraOrder`の`CAM-B-left-CAM-A-right`を足しただけ。CAM-Aが左の時は2.0.0のまま書く（回数はprofileに書かず、条件にだけ書く）。
   - 撮影の報告: 仮の条件で撮った時、並びの記録が読めなかった時、今の並び以外の時だけ`a0.uncalibrated-still-review.v14`にし、`mountOrientation`の場所に`rigLayout`・`provisionalCondition`・`parentConditionSha256`・`rigLayoutRecordUnreadable`を書く。ほかは今のv13。
   - カメラごとの値（行列・ハッシュ・パス・誤差・読み）は、どの並びでもそのカメラのaliasの下に置く。どちらが左かは別の欄に書く。
7. **並びの記録**（設定の置き場に書ける4種類目のファイル。AGENTS.mdのADR-0050の項の(d)）:
   - 置き場所と名前: 設定の置き場の`wpd-rig-layouts`の下に`l000001.json`〜`l999999.json`。改訂のフォルダ（`wpd-fixed-composite-revisions`）には置かない（改訂でないファイルがあると、改訂の読み手が連なりごと断るため）。
   - 中身は`{"schema":"a0.rig-layout.v1","sequence":N,"left":{"camera":…,"quarterTurns":…},"right":{…}}`だけ（1 KiBまで）。校正済みの印、改訂の番号やハッシュ、パス、時刻、PCの名前、本体の識別子、`S`は書かない。
   - 書くのは、人の`SwapSides`・`TurnCamera`・`TurnBoth`を受けた時だけ。1回の押下で新しい番号を1つ足す。上書きしない・消さない・番号を飛ばさない。ドラッグの途中、起動の時、校正では書かない。書けなかった時は、メモリの中の並びを保ち、その事を出す（文は2026-12-28に所有者が承認）。
   - 読むのは起動の時に一番新しい番号の1つだけ。書きかけ（`.partial`）は番号に関係なく読み飛ばす。番号の欠け、知らない名前、壊れた中身の時は「読めない」とし、条件の並びで始めて画面の文の5を出し、撮影の報告にも残す。撮影は止めない。記録が無い時は条件の並び、条件も無い時は開発用の向きのファイルの回数でCAM-Aが左。
8. **原画像**: 回した後も、原画像は撮ったままの向きで保存し、［元の画像を出力する］もバイトのまま写す（AGENTS.mdのADR-0050の項の(b)）。名前は本体の名前（`_A`／`_B`）のまま。合成した画像は文書の座標で作るので、映像と同じ向き・同じ左右になる。
9. **`S`は本体の値**: `S`はaliasで持ち、カメラ用プログラムが本体ごとに描く側へ入れ替える。同じ2台の本体・同じレンズ・同じズームのままの入れ替えと回転では、`S`を測り直さず、アプリも作り直さない。本体を替えた時は今までどおり測り直す。今の値が、CAM-Aとして登録した本体で測った物である事は、ラベルを人が見比べる今の手順で確かめる（※要確認。値は読まない）。
10. **一方通行**（#464 H-4）: 入れ替えた並び・回した並び（v3で書けない並び）で1回校正すると、設定の置き場に条件v4の改訂が足される。#463より前のアプリ（今のmain、前に渡したアプリ）の読み手は、改訂を1番から全部読み、v3でない物が1つでもあると連なりごと断る（mainの`src/m2/fixed_composite_condition_v3.cpp`の`ParseFixedCompositeConditionV3`と、改訂の連なりの読み）。このため、その設定の置き場では、古いアプリはつないだ映像と合成の画像を作れない。撮影と原画像の保存は続く。元の並びで校正し直しても、v4の改訂が連なりに残るので戻らない。戻すには改訂のフォルダを人が退ける事になる。
   - 入れ替え・回転した並びで校正する前に、設定の置き場の控えを取る。
   - 並びの記録だけ（校正をしていない）なら、古いアプリは`wpd-rig-layouts`を読まない見込み（※未検証）。
   - 初めてv4の改訂を書く事になる校正では、結果の画面の行の最後に、その事の知らせを1行出す（連なりにv4の改訂がまだ無く、候補がv4の時だけ。止めない。押す物は増やさない。文は2026-12-28に所有者が承認）。
11. **開発用の画面とPython**（枝の`11a7061a`の時点）:
   - 開発用の画面は、条件が言う並びを読むが、並びの記録は読まない。入れ替え・回転のボタンは無い。条件が言う左右の並びは、撮影用アプリと同じ関数（コマを左右の順に並べ替えて同じ計画を選ぶ）で描く。CAM-Bが左の条件でも、撮影用アプリと同じ絵になる（一致の試験で固定。実機は※未検証）。回転の回数も、条件がある時は撮影用アプリと同じく条件から取るので、90°・270°の並びも撮影用アプリと同じ向きで描く。計画は、回す前のコマの大きさで選ぶ（撮影用アプリと同じ。回した後の大きさで選ぶと、90°・270°では縦横が入れ替わって描けない）。撮影用アプリと同じ絵・同じ位置になる事は、90°・270°を含む8つの並び（2台とも90°、2台とも270°、左右で90°と270°の2通り。それぞれCAM-Aが左・CAM-Bが左）と、片方だけ180°回した4つの並びで、一致の試験で固定した（2026-12-19に`agent_stage2_agreement_contracts`が通過）。「ライブの位置がJPEGに同じだけ出る事」は、2台とも90°、2台とも270°、左が90°・右が270°、左が270°・右が90°の並び（それぞれCAM-Aが左・CAM-Bが左）と、右だけ180°回した並びの9場面で固定した（同日に`agent_stage3_capture_agreement_contracts`が通過）。実機は※未検証。固定の条件で描く時、前の回から残った重なりの幅が、回した後のコマの幅以上なら、コマの幅の30%に戻す（両台撮影が大きさの確かめで断られないように。校正なしの回の重なりは戻さない）。コマの縮小、計画の選び方、この重なりの戻し、両台撮影に渡す大きさは、開発用の画面と撮影用アプリが同じ1つの関数（`live_composite_frame.hpp`の`TakeLivePairPass`）を呼んで決める。開発用の画面がこの関数を呼んでいる事はソースの字面で、渡す大きさと重なりが撮影用アプリと同じになる事は12の並びで、試験で固定した。固定の条件で描く時に両台撮影へ渡す大きさは、保存の（回す前の）コマの大きさで、90°・270°の時だけ前と値が変わる。並びを渡さない呼び手がCAM-Bが左の条件を描く事は断る（#464 H-2の守り）。カメラごとの映像と両台撮影は続く。
   - 取り付けの向きのファイル（`wpd-mount-orientation.json`）と条件の向きが食い違う時は、条件の向きを正とする（2026-12-28に所有者が承認）。撮影用アプリも開発用の画面も、条件がある時は条件から回転の数と並びを取って描き、止めない。開発用の画面は、食い違いをログに1行残す（`C mount_orientation_differs`）。向きのファイルを読むのは、開発用の画面は条件が無い時、撮影用アプリは条件も並びの記録も無い時だけ。
   - Python（`python/a0seam/record.py`）は、今の並び以外の並びを理由を出して断る関数を持つ。依頼の読み手（`request.py`）は`rigLayout`をこの関数で確かめ、今の並び（無い時・nullの時を含む）は今までと同じ計画を作り、今の並び以外の依頼は、ほかの欄を読む前に理由を出して断る。色の計画は今の並びの撮影でだけ使う。
   - ライブの位置のログ（`C live_placement`）の`reference_camera`／`target_camera`は、その時の並びに従う（左が`reference_camera`。今の並びでは今までと同じバイト）。撮影の確定位置のログ（`pair_review_confirmed_position`）は、報告に並びがある時（v14）はその並びに従い、無い時は`CAM-A`／`CAM-B`と書く。報告v14も並びに従う。

### 画面の文

承認済み（所有者、2026-12-17）。字面の正本は`src/phase0/include/a0/phase0/experimental/rig_layout_text.hpp`。

1. 「この並び・向きではまだ校正していません。ずれているかもしれません。「設置・校正」で 1 回校正してください」
2. 「この並び・向きでは、つないだ映像を作れません。カメラごとの表示で確かめ、「設置・校正」で校正してください」
3. 「校正していない並び・向きで撮りました。ずれているかもしれません」
4. 「撮影・校正・カメラの設定の途中は、入れ替えと回転はできません」
5. 「前の並びの記録が読めなかったので、校正の時の並びで始めました」
6. ボタン［左右を入れ替える］［右に 90° 回す］［左に 90° 回す］、見出し「左: 」「右: 」に本体の名前（例「左: CAM-B」）

所有者の確認の前に下書きだった文は、同じファイルの「Draft wording」の文。所有者に見せた1枚に字面のまま載せ、2026-12-28に承認された（ファイルの中の見出し「Draft wording」は、次にそこを触る時に直す）。

### 変える物と変えない物

| 物 | 扱い |
|---|---|
| 今の並び（CAM-Aが左・2台とも0°か180°）の書式・画素・ログの行・命令 | 1バイトも変えない |
| シャッターの順、設定の書き込みの順、止め、照合、lease、承認の記録 | 本体の名前のまま（決定2） |
| 継ぎ目のゲートの線、目安の線の値、受入の数 | 変えない |
| 撮影・出力を止める条件 | 増やさない。並びが原因の時は警告だけ |
| 設定の置き場に書ける物 | 3種類から4種類（並びの記録を足す） |
| 入れ替え・回転の押下 | 本体に何も送らない |

### 影響と改定の対象

| 対象 | 改める事 |
|---|---|
| AGENTS.md（#309の`S`の項） | 「左右の本体を入れ替えたら`S`を測り直す」を、「`S`は本体の値。同じ本体・レンズ・ズームのままの入れ替えと回転では測り直さない。本体の交換は今まで通り」に |
| AGENTS.md（#437の項） | 確定した位置を「CAM-Aに対するCAM-B」から「基準（左）に対する対象（右）。CAM-Aが左の時はCAM-Aに対するCAM-B」に |
| AGENTS.md（ADR-0050の項の(d)） | 設定の置き場に書けるのを3つから4つに（並びの記録） |
| AGENTS.md（ADR-0050の項の(f)） | 並びと文はカメラ用プログラムが決め、画面は並べて回して押下を送るだけ。映像の回転は表示だけ |
| AGENTS.md（ADR-0050の項の(g)） | 「right camera (B) first」を「CAM-Bが先・CAM-Aが後（どちらの側でも）」に |
| ADR-0039決定5の追記の続き | 同じ本体・レンズ・ズームのままの付け替えは、画面の入れ替え・回転とマットの道の校正1回で直す、の追記 |
| ADR-0048の範囲外 | 「左右の入れ替え」を範囲の内へ、の追記 |
| ADR-0023・ADR-0037・ADR-0045 | 「A」「B」「CAM-Aが基準」を、名前の順・置き場所で読み替える追記 |
| `docs/OPERATOR_GUIDE.md` | 「左右のカメラの付け替えと、本体の交換」の節と、校正の節の「直らない時」 |
| `docs/design/recalibration-from-pair.md` | 理由の表から`sides-differ-in-shape`を外し、縦横が違う2枚から同じ大きさの窓を切り出す事を足した（済み） |
| `src/m2/include/a0/m2/experimental/mount_orientation.hpp`の注 | 「A左」の決め打ちの注を並びで読む形に（コードの注。別の票） |

### 範囲外と未決

- 片方だけ回した並びの校正は、所有者の代わりに「校正する」と決めた（決定5。2026-12-28に所有者が承認）。所有者が「断るままがよい」と答えた時は、窓の切り出しの呼び出しを外して前の断りに戻す。
- 回して寄せ直した後に、仮の条件が作れない並び（画面の文の2が出ている時）の校正は、図面を置いた写真から位置を測り直して始める（決定5の追記。所有者の答え「はい」）。実機は※未検証。図面の重なりが少ない時・模様が少ない時は`no-overlap`で止まり、紙を替えて撮り直しても止まる時は、技術担当がその並び・向きで最初の条件を作り直す。
- 前の校正へボタンで戻す道（ADR-0048のまま、後の版）。
- 縦に付け替える時にズームを動かした場合。アプリの校正1回では直らず、技術担当のレンズの校正が要る（今の決まりと同じ）。
- 開発用の画面の入れ替え・回転のボタン（段3。並びの記録の書き手が2つになるので、所有者に聞いてから）。
- 色合わせの計画（ADR-0043）を今の並び以外で使えるか（※要確認）。
- 押下から応答までの時間（並びによって仮の条件の計算が入る。押下の待ちは60秒。かかる時間は未計測）。
- 4台（2×2）。並びを「置き場所ごとの名前と向き」で持つので、ふさがない（ADR-0045）。
- 実機での確かめ。入れ替え（段1）と回転（段2）を、それぞれ所有者が実機で見る。本体・回数・止める条件を示して合図を受けてから。

### 承認後の作業

- 所有者に和文の1枚を見せ、2026-12-28に「はい」をもらった。状態はAccepted。
- 画面の文は2026-12-28に所有者が承認した。コードの中の見出し「Draft wording」を承認済みの印に移す事が残る。

---
## ADR-0052: 結果の画面で手で合わせた位置を、校正に入れる（#471）

- 状態: Accepted（2026-12-28、所有者。決まりの文の書き換えと新しい画面の文を、見せた2枚のとおりに「はい」と承認した）。
- 起票日: 2026-12-28
- 関連: #471、#437（ADR-0046、確定した位置と手の刻み）、#434（ADR-0048、ワンボタン校正）、#351（ADR-0050）、#445・#446（結果の画面の手直しと下見）、#463（ADR-0051）、#304（読みで残った物）
- 背景: ワンボタン校正の結果が合っていない事が多い。校正のうち「合わせる」所を、手でもできるようにする。［自動調整］（ライブの映像から合わせる）は別の機能で、この決定では変えない。

### ADR-0052の所有者の要件と決定（#471）

1. 依頼（所有者の言葉、2026-12-28）: 「自動校正後、うまくいかなかったとき等に１pxづつ手動でずらして調整できる機能って絶対あったほうが良いと思うんだよね」「ワンボタン校正の話。　あれがうまくイカないケースが多くて困ってるから、校正→うまくイカなかった時に手動へスムーズに移動できるフローが合ったほうが良いんじゃなかろうかという話。画像からうまく調整⇒映像側にも反映　みたいなイメージ」「自動調整とワンボタン校正の扱いって別では？　僕が言っているのはワンボタン校正の校正の部分を手で合わせる方法も置いておかないとだめでは？という話」
2. 承認（2026-12-28）: 下の決定と画面の文を見せ、「はい」をもらった。

### 決定

1. **刻み**: 手の量の数の1つは1 px（回りは0.05°）。矢印の刻みは、粗い（12 px・0.2°）・細かい（4 px・0.05°）・最小（1 px・0.05°）の3つ。ADR-0046の所有者の決定5の4と、技術の側の決定15を改める。作り直しの記録は版を上げ、前の単位の記録と見分ける。
2. **校正に入れる**: 撮影用アプリの結果の画面で、人が［この位置を校正に入れる］を押した時、画面に出ている位置を、固定の合成条件の新しい改訂1つ（種類は今ある「手の調整」）として書く。ライブの映像と次の撮影は、その改訂の位置で描く。ADR-0046の決定6が言う「人が明示して保存した時」は、この押下に当たる。自動では保存しない。
3. **書き方**: 書くのはカメラ用プログラムで、校正の確定と同じ1つの書く口を通す。親は押した時に有効な改訂で、結果を作った時の条件と同じである事を、書く直前にもう一度確かめる。違えば書かずに断る。前の改訂は消さない・上書きしない。profileの写し・未確認の印・校正の報告は書かない。書いた後に有効な改訂を読み直し、書いた物と同じ時だけ「入れました」と言う。
4. **検査**: 見るのは、入れる位置が条件の範囲の内である事と、その位置で2台の写真が用紙の全体と継ぎ目に届く事の2つ。校正が改訂を作る時の範囲まるごとの検査は回さない。動かした大きさでは断らない（ADR-0046の決定9）。
5. **用紙の面を持つ位置**: ライブの推定や写真からの直しの位置は、用紙の高さと傾きを持つ事がある。改訂は面を持たないので、台の面の上で、継ぎ目の真ん中の行が同じに描かれる姿勢に直してから入れる。高さの分は位置に入る。傾きの分は入らない。入れた位置が描いていた位置から継ぎ目に沿って0.5 pxを超えて離れる所がある時は、画面にその事を出す。
6. **出す時・出さない時**: 手で入れた量が0でない時に押せる。入れた後は、入れた量と違う量にした時にまた押せる。その並び・向きの校正がまだ無い時（ADR-0051の仮の条件）は押せず、理由を出す。いちばん新しい画面の答えに対する押下だけを受ける。入れている間は、矢印・［元に戻す］・［作り直す］・このボタンを押せない。
7. **入れた後は自動で動かさない**: 有効な改訂が手で入れた改訂（種類が手の調整で、別の並びのために作った仮の条件ではない物）の間は、ライブを最初に始めた時と条件が変わった時の1回の推定を行わず、条件の位置そのもので撮った時の写真からの直しも行わない（ADR-0046の決定2と改定案2の例外）。［自動調整］は今までどおり働く。「設置・校正」で校正し直すと元の動きに戻る。開発用の道具で前に作った手の調整の改訂にも同じく効く。
8. **校正を決めた後の合成**: 「この校正を使う」「未確認のまま使う」の後に出る合成にも、手直しの欄を出す。そこから2の押下まで続けて行ける。
9. **手直しの範囲の文**: 押さない限り、手直しはその1枚だけに使う（ADR-0050の「所有者の要件と決定」の17は、この押下を除いてそのまま）。
10. **担当が押さない物**: ［この位置を校正に入れる］を足す。実機がつながっていてもいなくても、画面の自動操作・合成した入力・スクリプトで押さない。カメラを使わない試験だけが合成した入力を送る。
11. **画面の文**: すべてカメラ用プログラムが作り、画面は並べて押下を送るだけ（ADR-0050の(f)）。

### 画面の文（2026-12-28に所有者が承認）

| 時 | 文 |
|---|---|
| 刻みの選び | 粗い（12 px・0.2°）／細かい（4 px・0.05°）／最小（1 px・0.05°） |
| ボタン | この位置を校正に入れる |
| 手直しの範囲（ボタンが使える時） | この手直しは、この 1 枚だけに使います。次の撮影とライブの映像にも使う時は、［この位置を校正に入れる］を押してください |
| 入れている間 | この位置を校正に入れています…（カメラは使いません） |
| 入った | この位置を校正に入れました。次の撮影とライブの映像は、この位置で合わせます（手で合わせた校正です。確かめの撮影はしていません） |
| 用紙の傾きの分が残った | この合成は、用紙の傾きも合わせて作っています。傾きの分は校正に入らないため、つなぎ目の上や下の端は、次の撮影で少し違って見えることがあります |
| 範囲の外 | この位置は校正で使える範囲の外のため、校正に入れられませんでした。矢印で戻すか、「設置・校正」で校正し直してください |
| 写真が届かない | この位置では 2 台の写真が用紙の全体に届かないため、校正に入れられませんでした。矢印で戻すか、カメラの向きを直してください |
| 同じ位置 | この位置は今の校正と同じです。校正は変えていません |
| 読めない | 今の校正の記録を読めなかったため、校正に入れられませんでした。もう一度押してください。続く時は「設置・校正」で校正し直してください |
| 書けない | 校正の記録を書けませんでした。校正は変わっていません。もう一度押してください |
| 書いている途中で止まった | 校正の記録を書いている途中で止まりました。校正に入ったか確かめられません。次の撮影の合成で位置を確かめてください |
| 校正の無い並び | この並び・向きではまだ校正していないため、この位置は校正に入れられません。先に「設置・校正」で 1 回校正してください |
| ライブ（手で入れた校正の間） | Cは手で合わせて校正に入れた位置で描いています。自動では動かしません。映像から合わせ直す時は［自動調整］を押してください |

### 残っている事（#304）

- ライブの「手で合わせて校正に入れた位置」の文は、撮影や［自動調整］の後に別の文に置き換わる。出し続ける形にする事が残る。
- 用紙の傾きの分を位置に入れる方法（回りも一緒に解く）、範囲の外になった時や姿勢に直せなかった時の文の言い分け。
- 校正の印は、手で入れた後も前のまま。手で合わせた校正である事を印に出す事が残る。
- 実機での確かめは所有者が行う（初めて使う段なので、本体・回数・止める条件を示して合図をもらう）。
