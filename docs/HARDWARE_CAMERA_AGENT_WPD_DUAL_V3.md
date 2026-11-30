# WPD Dual Camera Agent v3 — 撮影用アプリの両台撮影・撮影を止める記録・撮影の設定の承認の取り決め（案）

Status: 案。取り決めと見本だけ（`tests/fixtures/wpd-camera-agent-v3/`）。C++ と C# の codec も、Agent の撮影の係も、WPF の画面も、まだ無い（※未検証）。この文書と見本は、それらを書く前に形を決めるために置く。
Schema: `a0.camera-agent.wpd-dual.v3`（※案名。名前と marker は実装の変更で変えてよい。変えたら見本も同時に直す）
Issue: #351（ADR-0050 の段 3）· 土台: `docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V2.md`

名前付きパイプに流す JSON の取り決めで、v2 に、撮影（`CapturePair`）とその結果、撮影を止める記録（止め）の表示と解き方、撮影の設定の承認、水準器の写真の傾きの印を足す。封筒・値の形・要求の検査・拒否の符号の扱いは、断りのない所は v2 と同じ。

## v2 との関係

- v1・v2 の文書・見本・codec・Agent は変えない。v3 は新しい schema で、見本は `tests/fixtures/wpd-camera-agent-v3/` に置く
- v3 の Agent は v2 の封筒を拒む（`WpdDualProtocolRequired`。見本 `refuse-v2-schema-hello`・`refuse-v2-schema-capture`）。v2 の codec は v3 の頼みを拒む（見本 `v2-codec-refuses-v3-hello.response.json`）
- v3 の client は、最初に v3 の `hello` を送る。答えが `WpdDualProtocolRequired` の時と、答えの `stage` が 3 でない時（v3 の封筒でも。見本 `hello-stage-2-in-v3-envelope.response.json`）は、v3 の Agent ではないと見て使わない
- `hello` には、プロセスが動いている間に変わらない物だけを入れる（`stage`・カメラの alias・押下の表・手の刻みの表）。止めや撮影の設定のように変わる物は `state` に置く
- 段 3 の Agent が `hello` で `stage` に `3` を返すのは、段 3 を開く変更が main に入った後だけ（それまでは v3 を知らない）

## 操作

| 操作 | v2 からの差 |
| --- | --- |
| `hello` | `stage` が 3。押下の表が 8 つになる（下） |
| `state` | `capture`・`holds`・`holdsReadable`・`settings` が増える。`level[]` の各要素に `photoTilt` が増える |
| `press` | `CapturePair`・`ReturnToAutomatic`・`ReleaseCameraHold`・`SetUnknownRecordsAside`・`ApproveCaptureSettings` が増える |
| `frame`・`compositeFrame` | 変更なし（封筒の版だけ v3） |

画像はパイプで運ばない。結果の画像（合成と原画像）は Agent が決まりの置き場に書き、`state` はその `runId` と、画像ごとの SHA-256 と大きさだけを渡す。パスは載せない。WPF は `runId` から置き場のパスを自分の決まりで作り、SHA-256 と大きさで確かめてから開く。

## 押下

押下の表は `hello` が持つ（順も固定）: `StartLive`・`StopLive`・`StepPosition`・`CapturePair`・`ReturnToAutomatic`・`ReleaseCameraHold`・`SetUnknownRecordsAside`・`ApproveCaptureSettings`。押下ごとに `payload` の項目の組が決まり、足りない・余分な項目は `UnexpectedField`、型が違えば `InvalidFieldType`。

| 押下 | 項目（この順） | 意味 |
| --- | --- | --- |
| `StartLive`・`StopLive` | `press`・`pressId` | v2 のまま |
| `StepPosition` | `press`・`pressId`・`cameraAlias`・`direction`・`size`・`seenSerial` | v2 のまま |
| `CapturePair` | `press`・`pressId`・`seenSerial` | 両台を撮る。`seenSerial` は押した時に画面に出ていた C の `placementSerial`。今の serial と**等しい時だけ**受ける（見た位置で撮る）。撮る前にライブは Agent が止め、撮った後に自動では戻さない |
| `ReturnToAutomatic` | `press`・`pressId`・`seenSerial` | 手で直した位置をやめて、条件の位置に戻す（※仮定: 項目は `StepPosition` の `seenSerial` と同じ形） |
| `ReleaseCameraHold` | `press`・`pressId`・`holdSerial` | 止めを解く。`holdSerial` は `state.holds[]` のその止めの札。人がボタンを押した時だけ送る |
| `SetUnknownRecordsAside` | `press`・`pressId`・`holdSerial` | 知らない記録を脇へ移して止めを解く（※案名）。`kind` が `unknownRecord` の止めだけ |
| `ApproveCaptureSettings` | `press`・`pressId`・`seenSettingsSerial` | 読んだ撮影の設定を承認する。`seenSettingsSerial` は `state.settings.settingsSerial`。承認は人が押した時だけで、画面を自動操作する担当は押さない |

受けた押下の答えは `PressAccepted` で、頼みの項目をそのまま返す。受けなかった時は `PressNotAllowed`。

### `PressNotAllowed` の理由

`PressNotAllowed` の答えだけは、固定の文 `detail` のほかに `reason`（符号）を持つ（※要確認: v2 は拒否の答えに `detail` しか持たせなかった。理由を `state` から引く形にすると、解く押下のように直前に変わる理由が言えない）。符号の一覧は `index.json` の `pressNotAllowedReasons`。

| `reason` | いつ |
| --- | --- |
| `liveNotRunning`・`liveRunning` | ライブの状態が合わない。`capture.allowed.code` にも出る |
| `captureRunning` | 撮影の途中（`stoppingLive`・`capturing`・`composing`）。全部の押下がこれで断られる |
| `seenSerialChanged` | `CapturePair` の `seenSerial` が今の serial と違う |
| `cameraHold`・`holdRecordUnreadable` | 止めが立っている台がある・止めの記録が読めない。`CapturePair` の断り |
| `settingsNotApproved`・`settingsMismatch`・`settingsSerialChanged` | 撮影の設定が承認されていない・2 台で違う・`seenSettingsSerial` が今の札と違う |
| `holdChanged`・`holdNotFound`・`holdMoveFailed` | `ReleaseCameraHold` の断り（札が今の止めと違う・その止めが無い・止めの記録を動かせなかった） |
| `noManualPosition`・`noUnknownRecords` | `ReturnToAutomatic`・`SetUnknownRecordsAside` の対象が無い |

## `state` に足す欄

### `capture`

| 欄 | 中身 |
| --- | --- |
| `status` | `none`・`stoppingLive`・`capturing`・`composing`・`ended`（成功に見える語を持たない） |
| `rows` | 進みの行 `[{kind, text}]`（C++ の文） |
| `allowed` | `{allowed, code, reason}`。`CapturePair` の可否で、`presses[]` の `CapturePair` の行と同じ。断る時の `code` は上の理由の符号、`reason` はその文 |
| `result` | `status` が `ended` の時だけ（それ以外は `null`） |

`result`: `runId`・`kind`（`composite`・`originalsOnly`・`none`）・`cameraSide`（`notSent`・`complete`・`deadline`・`failed`・`uncertain`。合成の結果とは別の欄）・`rows`・`choices`（`retake`・`output`・`calibrate` の部分集合。`retake` は必ず入る。`output` は `kind` が `composite` の時だけ）・`warning`（`null` か `{code, text}`）・`record`・`images`・`seamColumn`。

- 期限を過ぎた時は `kind` が `composite` のまま（両台の原画像が期限の前に公開・確かめ済みの組は、合成を作る）で、`cameraSide` が `deadline`、`record.pastDeadline` が真。カメラ側を成功とは言わない
- `record`（確認記録の元。符号と数だけ。※案: 欄の名前は Agent の撮影の係を書く時に確定）: `decision`（`none`・`accepted`・`acceptedWithWarnings`）・`gate`（`maxPx`・`linePx`）・`tolerance`（`px`・`source`）・`lastResort`（符号か空）・`photoCorrection`（符号）・`pastDeadline`・`overLine`
- `images`: `[{role, cameraAlias, sha256, bytes}]`。`role` は `composite`・`original`。合成の `cameraAlias` は `null`

### `holds`・`holdsReadable`

`holds[]` は撮影を止めている記録。Agent が台ごとに持ち、WPF は写すだけで、止めを立てる事も解く事もしない。

| 欄 | 中身 |
| --- | --- |
| `alias` | 止めの台 |
| `kind` | `powerCycle`（電源の入れ直し待ち）・`cardCheck`（カードの確かめ待ち）・`recordsMissing`（止めの記録の置き場が無い）・`registrationChanged`（カメラを登録し直した後に前の止めが残っている）・`unknownRecord`（知らない記録がある。※案名） |
| `reason` | `inFlight`・`importIncomplete`・`shutterUncertain`・`objectAfterFailure`・`objectAtPreflight`・`cardImage`・`recordUnreadable`・`registrationChanged`（最後は※案名）。細かい理由を出せるのは、その撮影を見ていた Agent だけ。開き直した後は `inFlight` のまま出し、文は「前の撮影が終わったか確かめられません」の形にする |
| `holdSerial` | 1〜2 の 31 乗 − 1 の整数。Agent がその起動の中で乱数で付ける。止めが読めない・ファイルが無い時にも付く。押下は必ずこの札を持つ |
| `rows`・`resultRows` | 準備の画面の行と結果の画面の行。結果の画面の行は、押すボタンを「準備の画面の『…』」と名指す |
| `action`・`confirm` | ボタンの文と、確かめの小窓の文 |

- `recordsMissing`・`registrationChanged`・`unknownRecord` は台ごとに 1 つ出る（全部の台）が、`holdSerial` は 1 つで、押下 1 回で全部を解く（※仮定）
- 止めが 1 つでもあれば `CapturePair` は断られる（`cameraHold`）。止めの記録が読めない時は、止まっている扱いで `holdsReadable` が偽になり、`holdRecordUnreadable` で断る
- 解けるのはライブが動いていず、撮影の途中でない時だけ。準備へ戻る道では解けない
- 文は、見本のとおり C++ が作る。WPF は書き換えない（文の禁止の型を全部の欄に当てる）

### `settings`

`{status, settingsSerial, rows}`。`status` は `unread`（まだ読んでいない。札 0）・`notApproved`・`approved`・`mismatch`（2 台で違う）。撮影の設定は、人が撮影を押した時の、撮らない確かめの中で Agent が自分で読む。承認が無い時は、その押下を止めて、読んだ値を行に出す。`ApproveCaptureSettings` は、ライブが動いていて `notApproved` の時だけ受ける。承認は登録の印に結ぶ。登録し直すと、承認は使えなくなる。

### `level[].photoTilt`

水準器の各行に、写真から測った傾きの印を足す: `{state, figure, old, text}`。`state` は `parallel`・`tilted`・`beyond`・`none`・`refused`、`figure` は `dot`・`none`・矢印 8 方向（`arrowUp`・`arrowUpRight`…）、`old` は古くなったか、`text` は C++ の 2 行（`none` の時は空）。

2 行目は、時刻を文にも欄にも入れず、経過で言う。形は `<N> 分前の写真で測りました`（N は 1〜59）、`1 分以内の写真で測りました`、`1 時間より前の写真で測りました`。測った後に撮影があれば `（その後 <M> 回撮影しました）` を続ける。経過は state を作るたびに C++ が作り直す。文の禁止の型（時刻 `\d{1,2}:\d{2}` を拒む）に例外は足さない。

## 文の決まり

v1 の文の禁止の型を、v3 の全部の文の欄（`rows`・`resultRows`・`action`・`confirm`・`warning.text`・`photoTilt.text` など）に当てる。時刻・パス・識別子・16 進の連なりを文に入れない。止めの文は、台の名前（`CAM-B`）を入れてよい（ボタンの名前と同じ字にするため）。合成の位置の言葉には、v2 のとおり alias を書かない。

## 要求の検査と拒否

v2 のとおり。拒否の符号は 21 個で、固定の文は `refusal-details.json`。`WpdDualProtocolRequired` の文だけが v3 の文になる。`PressNotAllowed` の `reason`（上）が唯一の例外。

## 見本

`tests/fixtures/wpd-camera-agent-v3/`（JSON 97 ファイルと README）。README と `index.json` が一覧。`state` は、起動直後・ライブ（設定が未承認・承認済み・2 台で違う）・撮影の 3 段階・結果 5 種（合成・警告つき・期限・原画像だけ・失敗）・止め 7 種（電源・カード・2 台・記録の置き場が無い・登録し直し・知らない記録・読めない）。

## 決めていない所・※要確認

- `PressNotAllowed` に `reason` を持たせる形（上）。v2 の「拒否の答えは `detail` だけ」から外れる
- `ReturnToAutomatic` の項目（`seenSerial`）、`SetUnknownRecordsAside`・`registrationChanged`・`unknownRecord` の名前と、止めの `reason` の `registrationChanged`
- `record`・`warning` の欄の名前と中身（確認記録 v2 の欄との突き合わせは、Agent の撮影の係を書く時）
- `capture.allowed` と `presses[]` の `CapturePair` の行の関係（見本は同じ値）、止めを解ける条件の細部（ライブが動いていない・撮影の途中でない）
- 写真の傾きの `figure` の名前、`refused` の時の文
- 承認の期限（日数）は決めていない。`settings` に期限の欄は無い

## この schema に無い物

C の合成の位置の推定、自動調整、校正の実行、AF・設定の書き込み、画像そのものの受け渡し、撮影用アプリの設定ファイルの書き込み。
