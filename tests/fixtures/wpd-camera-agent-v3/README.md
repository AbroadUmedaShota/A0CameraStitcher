# WPD dual Camera Agent v3 共通試験ベクトル（案）（#351）

`a0.camera-agent.wpd-dual.v3` の頼みと答えの見本。取り決めは `docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`（案）。v1・v2 の見本（`tests/fixtures/wpd-camera-agent-v1/`・`tests/fixtures/wpd-camera-agent-v2/`）は変えない。v3 の C++ の codec の試験と C# の codec の試験が、この見本を同じ index から読み、同じ符号で判断する（その codec はまだ無い。この見本と文書が先に決める形）。

すべて合成データ。実機の値・機器の識別子・パス・PC 名・日付を含まない。数（水準器の `1.0°`・`-2.0°`、撮影の設定の `ISO 100`・`1/125`・`f/8`、継ぎ目のずれの `0.4 px` など）は切りのよい作り物の値で、測った値ではない。止めの札（`holdSerial`）と設定の札（`settingsSerial`）は意味を持たない作り物の数。run の ID は `run-111-1`（本物の形は作った時刻の数を含むので、見本は時刻に見えない作り物にしてある）。

`frame.response.json` と `composite-frame.response.json` の JPEG は、v2 の見本と同じ 32×16 の作り物（644 バイト。左半分と右半分を別の灰色で塗っただけ。JFIF のみで、EXIF・ICC・注記なし）で、写真ではない。`state` の `capture.result.images` の SHA-256（64 桁）は、この JPEG の SHA-256 で、合成の絵と 2 台の原画像の 3 つとも同じ値と大きさ（644）にしてある（見本に実物の画像は無い）。この値だけが 64 桁の 16 進で、ほかに 16 桁以上の 16 進の連なりは無い。

`index.json` が一覧で、事例ごとに頼み・答え・`resultCode`・Agent の前提を持つ。v2 の `index.json` に加えて次の項目がある。

| 項目 | 意味 |
| --- | --- |
| `compositeFrameReader` | ライブ合成の列は正常例で左から数えて 16（左端は 0）。項目を欠く見本と、幅と同じ列を指定した見本は、どちらも読み手が拒む |
| `presses` | `hello` の押下の表（順も固定）。v2 の 3 つに `CapturePair`・`ReturnToAutomatic`・`ReleaseCameraHold`・`ApproveCaptureSettings` が増える |
| `pressNotAllowedCodes`・`pressCodes` | `PressNotAllowed` の答えが運ぶ `code` の一覧（`hello` の `pressRefusals` と同じ順）と、押下ごとに断れる `code`。見本は全部の `code` に 1 つずつある |
| `holdKinds`・`groupHoldKinds`・`holdCauses` | `state.holds[]` の `kind`、全部の台の止め（`alias` が `null`）の `kind`、台の止めの `cause` |
| `placementSources` | `state.placement.source` の値（`after-capture` を含む） |
| `captureStatuses`・`resultKinds`・`cameraSides`・`choices` | `state.capture` の `status`、結果の `kind`、カメラ側の結果 `cameraSide`、結果の画面の選び |
| `warningCodes`・`photoCorrectionCodes` | `result.warnings[].code`（確認記録・報告の警告の綴りと同じ。期限だけこの取り決めの名）、`result.record.photoCorrection` |
| `settingsStatuses`・`photoTiltStates` | `state.settings.status`、水準器の `photoTilt.state` |
| `readerVerdicts` | 答えの読み手の判定（`answerReader` の事例の `readerVerdict`） |
| `limits` | v2 の限度に、止めの数（`2×maxCameras+1`）・画像の数（`maxCameras+1`）・警告の数・止めの札の桁（31 bit）を足した物 |
| `preconditions` | `initial`・`idle`・`live`・`liveSettingsPending`・`liveReady`・`liveManual`・`liveRebaking`・`liveSettingsWriteHold`・`capturing`・`ended`・`endedLiveBack`・`endedSettingsMismatch`・`held`・`heldAtStart` |
| `v2Codec` | v2 の codec に v3 の頼みを渡した時の答え。v2 の封筒の `WpdDualProtocolRequired`（`v2-codec-refuses-v3-hello.response.json`） |

`case` に `"answerReader": true` が付いた事例は、Agent が作る答えではなく、答えの読み手（client の codec）に渡す答えの見本で、`kind` は `reader`、`readerVerdict` に読み手の判定を持つ。`hello-stage-2-in-v3-envelope.response.json` は、v3 の封筒なのに `stage` が 3 でない `hello`。`v2-codec-refuses-v3-hello.response.json` は、v2 の封筒の `WpdDualProtocolRequired`。どちらも読み手は `versionMismatch`（版が合わない。Agent を信用しない扱いにはしない）と読む。

64 KiB を超える頼みはファイルに置かず、`requestSynthesis` で `state.request.json` の末尾に空白を足して作る（v1・v2 と同じ）。

## v2 との違いが見える見本

- `PressNotAllowed` の答えだけは、固定の文（`detail`）のほかに符号 `code` を持つ。ほかの拒否は `detail` だけ（`refusal-details.json` は 21 の符号と文で、v2 と同じ並び。`WpdDualProtocolRequired` の文だけが v3 になる）。`reason` は文の欄だけで、符号に使わない
- `hello` の `pressRefusals` は、`code` ごとの断りの文の表。画面は `code` でこの表を引いて出す
- 撮影が終わった時、`cameraSide` が `complete` で止めが無い組はライブが戻っている（`state-capture-composite` ほか）。期限・失敗・結果が分からない・シャッターを送らなかった・止めが立った組はライブが止まったまま
- `result.warnings` は配列。`state-capture-composite-warning` は 3 つ重なる（継ぎ目の 2 つと、位置合わせの `camera-tilt`）。合成が作れなかった理由は警告にせず、`result.rows` に書く（`state-capture-originals-only`）。ゲートが測れなかった合成は `gate.maxPx` が `null` で、警告と出力の選びが出る（`state-capture-composite-unmeasured`）。`record.photoCorrection` は写真からの直しの判定の符号（12 個）と同じ綴り。合成の無い結果の `record.gate`・`record.tolerance`・`seamColumn` は `null`
- `placement.source` の `after-capture`（`state-capture-corrected`）と、手で直した位置（`state-live-manual`・`state-capture-kept-by-hand`）
- 設定は撮影の前の確かめで止める（`state-capture-stopped-settings`・`-stopped-settings-mismatch`）。`CapturePair` の押下では断らない。設定を読む前（`state-live`）は `settingsSerial` が 0
- 止めの見本（`state-hold-*`）は、準備の画面に出す行 `rows` と、結果の画面に出す行 `resultRows` を両方持つ。結果の画面の行は、押すボタンを「準備の画面の『…』」と名指す。全部の台の止め（`recordsMissing`・`registrationChanged`・`unknownRecord`）は `alias` が `null` の 1 件で、押下 1 回で全部の台の止めを解く。`unknownRecord` は台の止めを並べて出し、解く押下は台の止めを動かさない
- 止めを解く押下は `ReleaseCameraHold` だけ（`seenHoldSerial`）。知らない記録の止めも同じ押下で、Agent が知らない物を脇へ移す
- フォーカスの理由は、Agent のセッション（`wpd_camera_agent_v3_session.hpp`）が書く文と同じにしてある。撮影の途中（`state-capture-capturing`・`-composing`・`-stopping-live`）は、押下の表の 3 つが `captureRunning` の文、`focus` の行が「撮影中です」。撮影の途中でなく両台のライブが止まっている見本は、押下の表が `focusUnavailable` の文、`focus` の行が「ライブが停止しています」。ライブ中で断る見本の `focus` の行は、フォーカスを組み込んだ Agent ではカメラごとの状態で文が決まるため `focusUnavailable` の文を置いたままで、C++ の出力とはまだ突き合わせていない
- `state.capture.result.cameraSide` は、合成の結果の `kind` とは別の欄。期限を過ぎた時は `kind` が `composite` のまま `cameraSide` が `deadline` になり、カメラ側は成功と言わない
- 水準器の写真の傾きの印 `photoTilt` は、時刻を持たない。経過で言う（`12 分前の写真で測りました`・`1 時間より前の写真で測りました`・`（その後 1 回撮影しました）`）。`old` は本体が水平に近いと言った時だけ真（`state-live` の CAM-A）。75 分たっても本体が言わなければ `old` は偽、一度付いた `old` は次の測りまで残る（`state-live-ready` の CAM-A と CAM-B）

## 組になっている見本

- `state-live.response.json` の `composite.frameNumber`・`placement.serial` は、`composite-frame.response.json` の `frameNumber`・`placementSerial` と同じ（同じ時点）
- `press-approve-settings.request.json` の `seenSettingsSerial` は、`state-live-settings-pending.response.json` の `settings.settingsSerial`。`refuse-approve-settings-mismatch` は `state-capture-stopped-settings-mismatch`、`refuse-approve-no-settings` は `state-live-ready` の札
- `press-release-hold`（`seenHoldSerial` は CAM-B の止め）は `state-hold-power-cycle`、`press-release-records-missing` は `state-hold-records-missing`、`press-release-unknown-record` は `state-hold-unknown-record` の全部の台の止めの札
- `refuse-release-hold-changed` の札は、そのどの止めの札でもない
- `press-return-to-automatic` の `seenSerial` は `state-live-manual` の `placement.serial`。`refuse-capture-seen-serial-changed` の `seenSerial` は、その serial と違う
- `press-capture` の `seenSerial` は `state-live-ready` の `placement.serial`
- `refuse-press-reuse` は `press-capture` と同じ `pressId`（新しい `requestId`）。ほかの `pressId` は 1 つずつ別
