# WPD dual Camera Agent v3 共通試験ベクトル（案）（#351）

`a0.camera-agent.wpd-dual.v3` の頼みと答えの見本。取り決めは `docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`（案）。v1・v2 の見本（`tests/fixtures/wpd-camera-agent-v1/`・`tests/fixtures/wpd-camera-agent-v2/`）は変えない。v3 の C++ の codec の試験と C# の codec の試験が、この見本を同じ index から読み、同じ符号で判断する（その codec はまだ無い。この見本と文書が先に決める形）。

すべて合成データ。実機の値・機器の識別子・パス・PC 名・日付を含まない。数（水準器の `1.0°`・`-2.0°`、撮影の設定の `ISO 100`・`1/125`・`f/8`、継ぎ目のずれの `0.4 px` など）は切りのよい作り物の値で、測った値ではない。run の ID は `run-231001-1`（fixture の決まりの合成値）。

`frame.response.json` と `composite-frame.response.json` の JPEG は、v2 の見本と同じ 32×16 の作り物（644 バイト。左半分と右半分を別の灰色で塗っただけ。JFIF のみで、EXIF・ICC・注記なし）で、写真ではない。`state` の `capture.result.images` の SHA-256（64 桁）は、この JPEG の SHA-256 で、合成の絵と 2 台の原画像の 3 つとも同じ値と大きさ（644）にしてある（見本に実物の画像は無い）。この値だけが 64 桁の 16 進で、ほかに 16 桁以上の 16 進の連なりは無い。

`index.json` が一覧で、事例ごとに頼み・答え・`resultCode`・Agent の前提を持つ。v2 の `index.json` に加えて次の項目がある。

| 項目 | 意味 |
| --- | --- |
| `presses` | `hello` の押下の表（順も固定）。v2 の 3 つに `CapturePair`・`ReturnToAutomatic`・`ReleaseCameraHold`・`SetUnknownRecordsAside`・`ApproveCaptureSettings` が増える |
| `holdKinds`・`holdReasons` | `state.holds[]` の `kind` と `reason` の一覧 |
| `captureStatuses`・`resultKinds`・`cameraSides`・`choices` | `state.capture` の `status`、結果の `kind`、カメラ側の結果 `cameraSide`、結果の画面の選び |
| `settingsStatuses`・`photoTiltStates` | `state.settings.status`、水準器の `photoTilt.state` |
| `pressNotAllowedReasons` | `PressNotAllowed` の答えが運ぶ `reason` の一覧。見本は全部に 1 つずつある（`liveNotRunning` だけは `capture.allowed` の符号にだけ出る） |
| `limits` | v2 の限度に、止めの数・画像の数・止めの札の桁（31 bit）を足した物 |
| `preconditions` | `initial`・`idle`・`live`・`liveReady`・`liveManual`・`liveMismatch`・`liveSettingsPending`・`capturing`・`ended`・`held`・`heldAtStart` |
| `v2Codec` | v2 の codec に v3 の頼みを渡した時の答え。v2 の封筒の `WpdDualProtocolRequired`（`v2-codec-refuses-v3-hello.response.json`） |

`case` に `"answerReader": true` が付いた事例は、Agent が作る答えではなく、答えの読み手（client の codec）に渡す答えの見本。`hello-stage-2-in-v3-envelope.response.json` は、v3 の封筒なのに `stage` が 3 でない `hello`。読み手は `WpdDualProtocolRequired` で拒む。

64 KiB を超える頼みはファイルに置かず、`requestSynthesis` で `state.request.json` の末尾に空白を足して作る（v1・v2 と同じ）。

## v2 との違いが見える見本

- `PressNotAllowed` の答えだけは、固定の文（`detail`）のほかに `reason` を持つ。ほかの拒否は `detail` だけ（`refusal-details.json` は 21 の符号と文で、v2 と同じ並び。`WpdDualProtocolRequired` の文だけが v3 になる）
- 止めの見本（`state-hold-*`）は、準備の画面に出す行 `rows` と、結果の画面に出す行 `resultRows` を両方持つ。結果の画面の行は、押すボタンを「準備の画面の『…』」と名指す
- 止めの `holdSerial` は、`ReleaseCameraHold`・`SetUnknownRecordsAside` の押下が必ず持つ。`recordsMissing`・`registrationChanged`・`unknownRecord` は、台ごとに 1 つ出るが `holdSerial` は 1 つ（押下 1 回で全部の台の止めを解く）
- `state.capture.result.cameraSide` は、合成の結果の `kind` とは別の欄。期限を過ぎた時は `kind` が `composite` のまま `cameraSide` が `deadline` になり、カメラ側は成功と言わない
- 水準器の写真の傾きの印 `photoTilt` は、時刻を持たない。経過で言う（`12 分前の写真で測りました`・`1 時間より前の写真で測りました`・`（その後 1 回撮影しました）`）

## 組になっている見本

- `state-live.response.json` の `composite.frameNumber`・`placement.serial` は、`composite-frame.response.json` の `frameNumber`・`placementSerial` と同じ（同じ時点）
- `press-approve-settings.request.json` の `seenSettingsSerial`（4）は、`state-live.response.json` の `settings.settingsSerial`
- `press-release-hold`（札 7）は `state-hold-power-cycle`、`press-release-records-missing`（札 31）は `state-hold-records-missing`、`press-set-unknown-aside`（札 33）は `state-hold-unknown-record` の止めの札
- `refuse-approve-settings-mismatch` の `seenSettingsSerial`（5）は `state-live-settings-mismatch`。`refuse-release-hold-changed` の札（8）は、そのどの止めの札でもない
- `refuse-press-reuse` は `press-capture` と同じ `pressId`（新しい `requestId`）。ほかの `pressId` は 1 つずつ別
