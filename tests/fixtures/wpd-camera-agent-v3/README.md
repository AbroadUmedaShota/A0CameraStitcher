# WPD dual Camera Agent v3 共通試験ベクトル（案）（#351）

`a0.camera-agent.wpd-dual.v3` の頼みと答えの見本。取り決めは `docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`（案）。v1・v2 の見本（`tests/fixtures/wpd-camera-agent-v1/`・`tests/fixtures/wpd-camera-agent-v2/`）は変えない（例外は 1 つ: 手で動かす刻みの 3 つ目 `pixel` は v2 と v3 で共有の表なので、#471 で両方の見本に足した）。v3 の C++ の codec の試験と C# の codec の試験が、この見本を同じ index から読み、同じ符号で判断する（その codec はまだ無い。この見本と文書が先に決める形）。

すべて合成データ。実機の値・機器の識別子・パス・PC 名・日付を含まない。数（水準器の `1.0°`・`-2.0°`、撮影の設定の `ISO 100`・`1/125`・`f/8`、継ぎ目のずれの `0.4 px` など）は切りのよい作り物の値で、測った値ではない。止めの札（`holdSerial`）と設定の札（`settingsSerial`）は意味を持たない作り物の数。run の ID は `run-111-1`（本物の形は作った時刻の数を含むので、見本は時刻に見えない作り物にしてある）。

`frame.response.json` と `composite-frame.response.json` の JPEG は、v2 の見本と同じ 32×16 の作り物（644 バイト。左半分と右半分を別の灰色で塗っただけ。JFIF のみで、EXIF・ICC・注記なし）で、写真ではない。`state` の `capture.result.images` の SHA-256（64 桁）は、この JPEG の SHA-256 で、合成の絵と 2 台の原画像の 3 つとも同じ値と大きさ（644）にしてある（見本に実物の画像は無い）。この値だけが 64 桁の 16 進で、ほかに 16 桁以上の 16 進の連なりは無い。

`index.json` が一覧で、事例ごとに頼み・答え・`resultCode`・Agent の前提を持つ。v2 の `index.json` に加えて次の項目がある。

| 項目 | 意味 |
| --- | --- |
| `compositeFrameReader` | ライブ合成の列は正常例で左から数えて 16（左端は 0）。項目を欠く見本と、幅と同じ列を指定した見本は、どちらも読み手が拒む |
| `presses` | `hello` の押下の表（順も固定。11 個）。v2 の 3 つに `CapturePair`・`ReturnToAutomatic`・`ReleaseCameraHold`・`ApproveCaptureSettings`、フォーカスの `AutoFocus`・`FocusNear`・`FocusFar`、自動調整の `AutoAdjust` が増える。足した物は表の後ろに足し、前の押下の順は変えない |
| `sizes` | 手で動かす刻みの表（順も固定）。`fine`・`coarse`・`pixel` の 3 つで、v2 と同じ表。量の文の見本は `4 px・0.05°`・`12 px・0.2°`・`1 px・0.05°` |
| `pressNotAllowedCodes`・`pressCodes` | `PressNotAllowed` の答えが運ぶ `code` の一覧（`hello` の `pressRefusals` と同じ順）と、押下ごとに断れる `code`。見本は全部の `code` に 1 つずつある |
| `holdKinds`・`groupHoldKinds`・`holdCauses` | `state.holds[]` の `kind`、全部の台の止め（`alias` が `null`）の `kind`、台の止めの `cause` |
| `placementSources` | `state.placement.source` の値（`after-capture` と、映像から合わせた位置の `auto-start`・`auto-button` を含む。綴りは確認記録の報告の位置の出どころと同じ） |
| `captureStatuses`・`resultKinds`・`cameraSides`・`choices` | `state.capture` の `status`、結果の `kind`、カメラ側の結果 `cameraSide`、結果の画面の選び |
| `warningCodes`・`photoCorrectionCodes` | `result.warnings[].code`（確認記録・報告の警告の綴りと同じ。期限だけこの取り決めの名）、`result.record.photoCorrection` |
| `settingsStatuses`・`photoTiltStates` | `state.settings.status`、水準器の `photoTilt.state` |
| `readerVerdicts` | 答えの読み手の判定（`answerReader` の事例の `readerVerdict`） |
| `limits` | v2 の限度に、止めの数（`2×maxCameras+1`）・画像の数（`maxCameras+1`）・警告の数・止めの札の桁（31 bit）を足した物 |
| `preconditions` | `initial`・`idle`・`live`・`liveSettingsPending`・`liveReady`・`liveManual`・`liveAutoAdjusted`・`liveNoLiveEstimate`・`liveRebaking`・`liveSettingsWriteHold`・`capturing`・`ended`・`endedLiveBack`・`endedSettingsMismatch`・`held`・`heldAtStart` |
| `v2Codec` | v2 の codec に v3 の頼みを渡した時の答え。v2 の封筒の `WpdDualProtocolRequired`（`v2-codec-refuses-v3-hello.response.json`） |

`case` に `"answerReader": true` が付いた事例は、Agent が作る答えではなく、答えの読み手（client の codec）に渡す答えの見本で、`kind` は `reader`、`readerVerdict` に読み手の判定を持つ。`hello-stage-2-in-v3-envelope.response.json` は、v3 の封筒なのに `stage` が 3 でない `hello`。`v2-codec-refuses-v3-hello.response.json` は、v2 の封筒の `WpdDualProtocolRequired`。どちらも読み手は `versionMismatch`（版が合わない。Agent を信用しない扱いにはしない）と読む。

64 KiB を超える頼みはファイルに置かず、`requestSynthesis` で `state.request.json` の末尾に空白を足して作る（v1・v2 と同じ）。

## v2 との違いが見える見本

- `PressNotAllowed` の答えだけは、固定の文（`detail`）のほかに符号 `code` を持つ。ほかの拒否は `detail` だけ（`refusal-details.json` は 21 の符号と文で、v2 と同じ並び。`WpdDualProtocolRequired` の文だけが v3 になる）。`reason` は文の欄だけで、符号に使わない
- `hello` の `pressRefusals` は、`code` ごとの断りの文の表。画面は `code` でこの表を引いて出す
- 撮影が終わった時、`cameraSide` が `complete` で止めが無い組はライブが戻っている（`state-capture-composite` ほか）。期限・失敗・結果が分からない・シャッターを送らなかった・止めが立った組はライブが止まったまま
- `result.warnings` は配列。`state-capture-composite-warning` は 3 つ重なる（継ぎ目の 2 つと、位置合わせの `camera-tilt`）。合成が作れなかった理由は警告にせず、`result.rows` に書く（`state-capture-originals-only`）。ゲートが測れなかった合成は `gate.maxPx` が `null` で、警告と出力の選びが出る（`state-capture-composite-unmeasured`）。`record.photoCorrection` は写真からの直しの判定の符号（12 個）と同じ綴り。合成の無い結果の `record.gate`・`record.tolerance`・`seamColumn` は `null`
- 合成の画像を持つ結果（`kind` が `composite`。`state-capture-composite`・`-composite-held`・`-composite-revision`・`-composite-unmeasured`・`-composite-warning`・`-corrected`・`-deadline`・`-kept-by-hand`）は、`result.rows` の 2 番目（結果の文の次）に種類 `unconfirmed` の行を 1 つ持つ。文はライブの帯の先頭の行と同じ「未確認　正式の校正がまだ無いため、品質の保証には使えません」で、Agent の撮影の係が書く（`AddComposite`）。合成の画像を持たない結果（`originalsOnly`・`none`）には無い
- `placement.source` の `after-capture`（`state-capture-corrected`）と、手で直した位置（`state-live-manual`・`state-capture-kept-by-hand`）と、［自動調整］で映像から合わせた位置 `auto-button`（`state-live-auto-adjusted`）
- 押下 `AutoAdjust`（［自動調整］）は `pressId` と `seenSerial` だけを持つ（`press-auto-adjust`）。断る符号は `liveNotRunning`・`captureRunning`・`autoAdjustUnavailable`（`refuse-auto-adjust-live-not-running`・`refuse-auto-adjust-unavailable`）。受けた答えは推定の結果ではなく、進み具合と結果は `composite.rows` が言う
- 設定は撮影の前の確かめで読む。`CapturePair` の押下では断らない。設定を読む前（`state-live`）は `settingsSerial` が 0。承認が無い・承認と違う設定でも撮影は止めず、撮って結果に種類 `settingsUnapproved` の行を足す（#458。この行を持つ見本は無い。文は `capture_stage_text.hpp` の表で、C# の読み手が通す事は `WpdCameraAgentProtocolV3Tests` の `CorrectStatesAreNotRefusedAsync` が見本の写しで確かめる）。撮影を止めるのは、2 台の設定が左右の決まりに合わない時（`state-capture-stopped-settings-mismatch`。`ApproveCaptureSettings` は `settingsMismatch` で断る）と、登録が変わった時と、設定の書き込みの確かめが済んでいない時（`state-capture-stopped-settings`。結果の行は `result` と `settings`。読んだ設定は承認が無いままで、承認の有無は止めの理由ではない）
- 止めの見本（`state-hold-*`）は、準備の画面に出す行 `rows` と、結果の画面に出す行 `resultRows` を両方持つ。結果の画面の行は、押すボタンを「準備の画面の『…』」と名指す。全部の台の止め（`recordsMissing`・`registrationChanged`・`unknownRecord`）は `alias` が `null` の 1 件で、押下 1 回で全部の台の止めを解く。`unknownRecord` は台の止めを並べて出し、解く押下は台の止めを動かさない
- 止めを解く押下は `ReleaseCameraHold` だけ（`seenHoldSerial`）。知らない記録の止めも同じ押下で、Agent が知らない物を脇へ移す
- `state` の見本の文は、カメラ用プログラム（C++）が実際に返す文とバイト単位で同じにしてある（下の「C++ との突き合わせ」）。画面は受け取った文をそのまま出す
- `state.capture.result.cameraSide` は、合成の結果の `kind` とは別の欄。期限を過ぎた時は `kind` が `composite` のまま `cameraSide` が `deadline` になり、カメラ側は成功と言わない
- 水準器の写真の傾きの印 `photoTilt` は、時刻を持たない。経過で言う（`12 分前の写真で測りました`・`1 時間より前の写真で測りました`・`（その後 1 回撮影しました）`）。`old` は本体が水平に近いと言った時だけ真（`state-live` の CAM-A）。75 分たっても本体が言わなければ `old` は偽、一度付いた `old` は次の測りまで残る（`state-live-ready` の CAM-A と CAM-B）

## C++ との突き合わせ

`state` の文の欄は、書く所が 3 つに分かれる。

| 書く所 | 欄 |
| --- | --- |
| 段 3 のセッション（`wpd_camera_agent_v3_session.hpp`。文は `capture_stage_text.hpp` の表） | 押下の表の `CapturePair`・`ReturnToAutomatic`・`ReleaseCameraHold`・`ApproveCaptureSettings`・`AutoFocus`・`FocusNear`・`FocusFar`・`AutoAdjust`、撮影の途中は `StopLive` 以外の全部、`capture.rows`・`capture.allowed`、`focus` の行、`holds`、`settings` |
| 段 2 のセッション（`wpd_camera_agent_session.hpp`・`wpd_camera_agent_v2_session.hpp`） | 撮影の途中でない時の `StartLive`・`StopLive`・`StepPosition`、`composite` の行、`level` の `position`・`text`、`stepPosition` の語、`cameras` の `failureText` |
| 撮影の係 | `capture.result` の行と警告 |

段 3 のセッションが書く欄の決まり（見本はこの決まりで書いてある）:

- 断った押下の理由は、その符号の文（`hello` の `pressRefusals` と同じ）。`CapturePair` が `liveNotRunning` の時だけ「ライブを始めてから撮影できます」
- 撮影の途中（`stoppingLive`・`capturing`・`composing`）は、`StopLive` 以外の全部が「撮影中は押せません」。`StopLive` は `composing` に入るまで受け、`composing` の間は「ライブは動いていません」で断る（`state-capture-composing`）
- `ReturnToAutomatic` は、ライブが止まっていれば「ライブは動いていません」、手で直した位置でなければ「手で直した位置はありません」
- `AutoAdjust` は、ライブが止まっていれば「ライブは動いていません」、映像からの推定を頼めなければ（合成の条件が読めていない・条件に映像からの推定が無い・推定を持たない Agent）`autoAdjustUnavailable` の文（開発用の画面の「この固定の合成条件では、映像からの自動調整は無効です」と同じ文）。それ以外は許可（推定の途中・写真から直した位置を描いている途中・手で動かしている途中も許可で、押すと受けて、何をしたかは `composite.rows` が開発用の画面の文で言う）。見本の条件はどれも映像からの推定を持つ形で、条件が無い `state-capture-no-condition` だけが `autoAdjustUnavailable`
- `ReleaseCameraHold` は、両台のセッションが閉じていなければ（ライブ中）「ライブを止めてから押してください」、止めが読めなければ「撮影を止める記録が読めません」、止めが無ければ「解く止めがありません」
- `ApproveCaptureSettings` は、設定が違えば `settingsMismatch` の文、承認待ちの設定が無ければ（未読・承認済み）「承認する撮影の設定はありません」
- `capture.rows` は、撮影の途中の進みの行、設定の警告の行、ライブの場所を言う行（`liveStarting`・`liveIdle`・`drawingSwap`。下の「ライブの場所を言う行」）。止めが読めない時の行は書かない（`state-holds-unreadable`）
- `focus` の行の理由は、撮影中「撮影中です」、ライブが止まっている「ライブが停止しています」、映像が古い「映像を待っています」（表 `DescribeFocusReason`）。フォーカスを組み込んだ Agent では、映像からの推定が頼まれている・走っている間も「前の操作が終わるまで待ってください」で断る（見本はどれも推定が頼まれていない形なので、この文を持つ見本は無い）
- 止めの文: `powerCycle` は、同じ台の `cardCheck` が並んでいない時は電源だけの版（`入れ直した`）で、カードの手順は出さない（#466。カードの写真は元の画像にならないため）。同じ台の `cardCheck` の記録がある時（`state-hold-same-camera`）と `registrationChanged` は、電源を入れ直して本体でカードの中も確かめる版（`両方済ませた`）。記録と Agent の覚えがそう決める（`camera_hold.hpp`）。この Agent の撮影で結果を確かめた台の `powerCycle` も電源だけの版。`cardCheck`・`recordsMissing`・`unknownRecord` は今の文

段 2 のセッションの文: ライブが止まっている時の `StopLive` は「ライブは止まっています」、`StepPosition` は「ライブが動いている時だけ、位置を動かせます」、合成の条件が読めない時の `StepPosition` は「固定の合成条件を読めていないので、位置を動かせません」（`state-capture-no-condition`）。

試験:

- `tests/capture_stage_text_tests.cpp`（`capture_stage_text_contracts`）: 見本の状態からセッションと同じ順で文の表を引き、段 3 のセッションが書く欄を比べる。段 2 のセッションが書く押下の行と、下の「決まらない」`focus` の行は数えて、比べない
- `tests/agent_stage3_fixture_agreement_tests.cpp`（`agent_stage3_fixture_agreement_contracts`）: 本物の段 3 のセッションと dispatcher を、見本の段 2 の部分を返す作り物の段 2 の上で動かし、`state` の答えを見本と欄ごとに比べる（文はバイト単位）。止めは試験の記録の置き場に Agent と同じ形で書くか、作り物の撮影の中で `RunHeldPairCapture` を通して作る。35 本の `state` の見本を全部比べる。段 2 の部分と撮影の結果は見本から渡すので、その比べはセッションがそのまま渡す事だけを確かめる

比べていない所（※決まらない）:

- ライブ中に断る `focus` の行（`state-live`・`-live-manual`・`-live-settings-pending`、`state-capture-composite`・`-composite-revision`・`-composite-unmeasured`・`-composite-warning`・`-corrected`・`-kept-by-hand`・`-no-condition`・`-originals-only` の 11 本）: フォーカスを組み込んでいない Agent（既定）は「この版ではピント合わせを使えません」、組み込んだ Agent はカメラごとのフォーカスの設定・順番・lease で文が決まり、見本の状態からは決まらない。`focusUnavailable` の文を置いたまま
- `composite` の行（段 2）: 合成の条件を読んだか、位置の出来事、手の刻みの知らせで決まり、見本の状態からは決まらない。「撮影の途中です」「つないだ映像は、ライブを始めると出ます」「つないだ映像はまだ出ていません（ライブを始めてください）」「つないだ映像は出せません（合成の条件が読めません）」「位置: 前の撮影の写真から直した位置」と、`seamStill` の「最後の撮影…」は、C++ のどこにも無い文
- `level` の `photoTilt.text`（`state-live`・`-live-ready`）: C++（`grid_sheet_tilt_display.hpp` の `MatTiltTextOf`）は「傾き: …」の形で、見本の「写真で測った傾き: 左右 … / 前後 …」と形が違う。見本の数から C++ の文は決まらない
- `capture.result` の行と警告（撮影の係）: 見本の数（継ぎ目のずれなど）から作る文で、C++ の撮影の係とはまだ突き合わせていない。`DescribeResult` の行と、合成の画像を持つ結果の `unconfirmed` の行（ある結果とない結果）を `capture_stage_text_tests` が比べる

## 組になっている見本

- `state-live.response.json` の `composite.frameNumber`・`placement.serial` は、`composite-frame.response.json` の `frameNumber`・`placementSerial` と同じ（同じ時点）
- `press-approve-settings.request.json` の `seenSettingsSerial` は、`state-live-settings-pending.response.json` の `settings.settingsSerial`。`refuse-approve-settings-mismatch` は `state-capture-stopped-settings-mismatch`、`refuse-approve-no-settings` は `state-live-ready` の札
- `press-release-hold`（`seenHoldSerial` は CAM-B の止め）は `state-hold-power-cycle`、`press-release-records-missing` は `state-hold-records-missing`、`press-release-unknown-record` は `state-hold-unknown-record` の全部の台の止めの札
- `refuse-release-hold-changed` の札は、そのどの止めの札でもない
- `press-auto-adjust` の `seenSerial` は `state-live` の `placement.serial`。`refuse-auto-adjust-unavailable` は `state-capture-no-condition`、`refuse-auto-adjust-live-not-running` は `state-initial` の時。`state-live-auto-adjusted` は `state-live-ready` の後に［自動調整］で位置が決まって描けた時（`placement.serial` が 1 進み、`CapturePair` はその serial で受ける）
- `press-return-to-automatic` の `seenSerial` は `state-live-manual` の `placement.serial`。`refuse-capture-seen-serial-changed` の `seenSerial` は、その serial と違う
- `press-capture` の `seenSerial` は `state-live-ready` の `placement.serial`
- `refuse-press-reuse` は `press-capture` と同じ `pressId`（新しい `requestId`）。ほかの `pressId` は 1 つずつ別

## カメラの設定（任意。#416）

設定の書き込みを組み込んだ Agent だけが受ける操作 `cameraSettings` と押下 `CameraSettings` の見本。`index.json` の `cases` には入れず、別の節 `cameraSettings` に一覧と表（`actions`・`items`・`rowItems`・`steps`・`controls`・`pressCodes`・`limits`）を置く（`cases` の数と固定の表は変えない）。名は `camera-settings-` で始める（`state-`・`refuse-` で始まる見本を全部読む試験に混ざらないため）。`offered` が偽の事例は、組み込んでいない Agent の答え。

| 見本 | 状態 |
| --- | --- |
| `camera-settings-panel-opened` | パネルを開いた直後。両台を読んだ（作り物の値）。ライブは人が止めていた（閉じるボタンは「設定の画面を閉じる」） |
| `camera-settings-panel-opened-held` | 上と同じ開いた直後で、写すの不一致が撮影を止めていて、記録の一部も読めない。開発用の画面の 1 行（状況の行、空白、止めの文と傷みの助言）を、`notice`（状況の行）と `stopNotice`（止めの文と助言）に分けて載せた。つないだ形は 575 バイトで、欄ごとなら 512 バイトに入る |
| `camera-settings-picked` | CAM-B の ISO と CAM-A のホワイトバランスを選んだ。下書きだけで、カメラには何も送っていない |
| `camera-settings-confirming` | その 2 件の確認の画面（`view.serial` 3）。「書き込む（1回だけ）」が押せる |
| `camera-settings-written-match` | 2 件とも書いて、読み戻しが一致。パネルの値は古い（`stale`）ので、読み直すまで選べない |
| `camera-settings-stopped-mismatch` | CAM-B の ISO の読み戻しが違った。そこで止め、CAM-A は書いていない。撮影を止めている（不一致） |
| `camera-settings-stopped-unknown` | CAM-B の ISO を読み戻せなかった。撮影を止めている（不明）。読み直すまで書けない |
| `camera-settings-unreadable-cell` | CAM-B のホワイトバランスが読めない。CAM-A はプリセットで、その行は選べない今の値として先頭に立つ |
| `camera-settings-unsupported` | 組み込んでいない Agent の `UnsupportedOperation` |
| `camera-settings-press-pick`・`-press-confirm` | 受けた押下（項目をそのまま返す） |
| `camera-settings-press-stale` | 読み直した後のパネルへの選び。`seenSerialChanged` で断る |
| `camera-settings-press-value`・`-press-entry-range`・`-press-item` | 値を足した押下（`UnexpectedField`）、並びの外の番号（`InvalidFieldType`）、5 つ以外の項目（`InvalidFieldType`） |
| `camera-settings-press-unknown` | 組み込んでいない Agent に `press-pick` を送った時の `UnknownPress` |

- 文は全部、開発用の画面の共有の部品（`d810_settings_write_screen.hpp`・`d810_settings_choice.hpp`）の文を、作り物の読み取りに当ててつないだ物で、バイト単位で同じ（手で打った文は無い。作った台本は作業メモの `make_settings_fixtures.py`）。値は作り物（ISO 100・1/125・f/8・晴天・マルチパターンなど）
- `stopNotice` は、`notice` が「パネルを開いた直後に画面が言った行」の時だけ、その行に続く止めの文（撮影を止めている理由と、記録が傷んでいる時の助言）を持つ。ほかの行（押下の返事・まとめ・申し出など）では空の文字列。開発用の画面の 1 行は、`notice`、空白 1 つ、`stopNotice` の順につないだ物と同じ。止めの文が長くても欄は切らず、いつも別の欄に載せる
- 見本の serial は、新しく立てた Agent で、ライブを人が止めてからパネルを開いた時の数（パネルを開くと `panel.serial` 1・`view` は無し、「N 件を書き込む…」で `view.serial` 2 を消して 3 の確認、書くと 4 の結果と `panel.serial` 2）。ライブの再開などで画面を片付けると数は進む
- 同じ形を本物のセッションが返す事（A2 の票）は、まだ突き合わせていない（※未検証）
- 組: `camera-settings-press-pick` の `seenPanelSerial` は `camera-settings-panel-opened` の `panel.serial`、`entry` 2 は CAM-B の ISO の並びの 3 番目（200）。`camera-settings-press-confirm` の `seenViewSerial` は `camera-settings-confirming` の `view.serial`。`camera-settings-press-stale` は `camera-settings-written-match`（`panel.serial` 2）の後に、古い 1 を送った時

## 原寸で継ぎ目を見る（任意。#351、#418）

継ぎ目の窓の操作 `seamView` の見本。`index.json` の `cases` には入れず、別の節 `seamView` に一覧と表（`slots`・`limits`）を置く（`cases` の数と固定の表は変えない）。名は `seam-view-` で始める。`offered` が偽の事例は、組み込んでいない Agent の答え。

| 見本 | 状態 |
| --- | --- |
| `seam-view-available` | 保存した合成がある。継ぎ目の列・「継ぎ目へ」の点・上中下の 3 つの範囲・升・題・案内・数字の行・ボタンと案内の文を全部載せた形。`summary` の 1 行目は「未確認」の文（撮影結果の `unconfirmed` の行と同じ字） |
| `seam-view-unavailable` | 継ぎ目の列の記録が無い合成（線形 feather）。`seam` は `available` 偽と `reason` だけで、列・点・範囲は無い。ほかの欄は変わらない（`summary` の 1 行目の「未確認」の文も同じ） |
| `seam-view-absent` | 見る合成が無い。`{"present": false}` だけ |
| `seam-view-unsupported` | 組み込んでいない Agent の `UnsupportedOperation`。撮影用アプリは入口を出さない |
| `seam-view-extra-field` | 要求に欄を足した時の `UnexpectedField`（操作は中身を持たない） |

- 値は全部作り物（2400 × 1800 の画像、継ぎ目の列 1203、`run-111-1`、並びだけが意味を持つ SHA-256）。上中下の範囲は、共有の計画（升 481 × 640・間 8）が作る形に合わせた（幅 481 で継ぎ目の列が中央の 240 番目。行は 0〜639・580〜1219・1160〜1799）
- ボタンと案内の文は、共有の `seam_view_text.hpp` の文と同じ字。数字の行（`lines`）は、空の行を含む形の見本で、中身は作り物（※実際に共有の部品が作る文との字の一致は、セッションをつなぐ票 A3 の試験で見る。未検証）
- `point` の `x`・`y` は、撮影結果の `gate.maxPx` と同じ書き方の数（整数部 9 桁まで・小数 6 桁まで・符号なし）。半画素を持てるように小数で書く

## ワンボタン校正（任意。#351、#439）

操作 `calibration` と押下 `Recalibration` の見本。`index.json` の `cases` には入れず、別の節 `calibration` に一覧と表（`phases`・`actions`・`verdicts`・`unverifiedKinds`・`imageParts`・`marks`・`pressNotAllowedCodes`・`limits`）を置く（`cases` の数と固定の表は変えない）。名は `calibration` で始める（`state-`・`refuse-`・`press-` の頭で数える試験に掛からない）。事例の `kind` は `accept`（読み手が受ける）・`refuse`（断り）・`invalid`（答えの中で決まる決まりを 1 つ破った答え。読み手が違反にする）。`offered` が偽の事例は、校正を組み込んでいない Agent の答え。C++ の codec の試験と C# の codec の試験が、この節を同じように読む。

| 見本 | 本数 | 状態 |
| --- | --- | --- |
| `calibration.request.json` | 1 | 読みの頼み（`payload` は `{}`）。`calibration-state-*`・`calibration-invalid-*`・`calibration-unsupported` は、この `requestId`（`wd-0910`）の答え |
| `calibration-state-<名前>` | 29 | `calibration` の答え。9 段（`idle`・`guide`・`capturingMat`・`awaitingDrawing`・`capturingDrawing`・`computing`・`result`・`committing`・`composing`）、判定 3 つ（`usable`・`usableUnverified`・`unusable`）、`unverifiedKind` 3 つ、印 5 つを全部含む。答えは 9 項目だけで、`state` の外側と `capture` は持たない |
| `calibration-press-<action>` | 9 組 | 9 つの `action` の押下とその受け。受けは要求の欄をそのまま返す。番号は組になる答えの番号（`shoot-mat`・`leave` は `calibration-state-guide`、`shoot-drawing` は `-awaiting-drawing`、`abort` は `-computing`、`use`・`retake`・`quit` は `-result-usable`、`use-unchecked` は `-result-unchecked` の `flowSerial` と `outcomeId`）。`open` は番号を持たない |
| `calibration-refuse-<符号>-<action>` ほか | 29 組 | 押下の断り。`PressNotAllowed` 16 組（7 つの符号を全部。`seenSerialChanged` は 7 つの `action`。`open` は校正がもう開いている時）、`UnexpectedField` 4 組、`InvalidFieldType` 4 組、`UnknownPress` 3 組、`InvalidPressId` 1 組、`PressAlreadySeen` 1 組（`calibration-press-use` と同じ `pressId`） |
| `calibration-invalid-<名前>` | 15 | 答えの中で決まる決まりを 1 つ破った答え |
| `calibration-unsupported` | 1 | 組み込んでいない Agent の `UnsupportedOperation`。撮影用アプリは入口を出さない |
| `calibration-press-unsupported` | 1 組 | 同じ Agent に `Recalibration` を送った時の `UnknownPress` |
| `calibration-extra-field` | 1 組 | 読みの頼みに欄を足した時の `UnexpectedField` |

- 答えの 9 項目は、書き手の順（`phase`・`flowSerial`・`entryRows`・`rows`・`busy`・`choices`・`outcome`・`inForce`・`suggest`）のまま。C++ の試験は、読んだ答えを書き直して同じバイトになる事を見る
- `calibration-invalid-*` が破る決まり（1 つずつ。`outcome-seam-columns` だけ、画像に `sample` が無いのに `seamColumns` がある形で 2 つに触れる）: `alias-in-text`（文に台の名前）・`computing-not-busy`（`busy`）・`disabled-without-reason`（`enabled` と `reason`）・`flow-serial-zero`（`flowSerial` が 0）・`guide-choice-order`（選びの順）・`idle-with-outcome`（`outcome` が出る段でない）・`inforce-chip-empty`（印と `chip`）・`inforce-null-sequence`（`sequence` が `null` で印が `notCalibrated` でない）・`outcome-duplicate-part`（同じ `part` が 2 つ）・`outcome-kind`（`verdict` と `unverifiedKind`）・`outcome-seam-columns`・`result-choices`（判定と選び）・`row-kind`（`kind` が英字でない）・`suggest-in-guide`（`idle` 以外の `suggest`）・`time-in-text`（文に時刻）
- 断りの番号は `PressNotAllowed` の符号 7 つだけ（`liveNotRunning`・`captureRunning`・`seenSerialChanged`・`compositeNotReady`・`cameraHold`・`holdRecordUnreadable`・`settingsWriteHold`）。細かい理由は答えに出ない（`calibration.rows` の `refusal` 行が言う）ので、同じ符号・同じ `action` の別の理由は 1 つにまとめた
- 要求は、欄の読む順（`action` → 欄の組 → 番号の型と範囲 → `pressId`）の見本にもなる。`calibration-refuse-unknown-press-action-bad-press-id` は、知らない `action` と書式の違う `pressId` が重なる時に `UnknownPress` になる（`action` が先）事を言う
- 文は、閉じた候補 `29cbd9d9` の v4 の見本の文のまま。共有の文の部品（`recalibration_text.hpp`・`capture_stage_text.hpp`）が作った物で、数（`0.4 mm`・`1.6 px` など）は切りのよい作り物の値。62 の文のうち 53 は `recalibration_text.hpp` などの校正の部品に同じ字で在り（2026-12-08、ソースを字で突き合わせた）、残りは数を書式で組む文と `capture_stage_text.hpp` などの文（字の突き合わせは校正の部品の名前を持つソースだけに掛けた）。この版の部品が今も同じ字を作る事は未検証（`state` の見本と同じ扱い）
- run の ID は `run-222-2`、`sha256` は並びだけが意味を持つ作り物。画像は線で運ばないので、ファイルは無い

### v4 の見本からの写し

元は `git show 29cbd9d9:tests/fixtures/wpd-camera-agent-v4/…` の `state-cal-*` 30・`press-recal-*` 18（9 組）・`refuse-recal-*` 62（31 組）・`invalid-cal-*` 22。写しの道具と照合は作業メモの `calibration-v3-samples-work`（`gen_v3cal.py`・`check_v3cal.py`）。

- 答えは `state` の外側を外して `calibration` の 9 項目だけにした。`capture.purpose` は持たない
- v4 の押下 5 つ（`RecalibrationOpen`・`Shoot`・`Abort`・`Decide`・`Leave`）は、1 つの押下 `Recalibration` と `action` に直した（`shot`・`decision` の語は `action` の語）。断りの符号は、v4 の細かい語（`flowChanged`・`shotNotOffered`・`lifetimeShort` など）を、7 つの符号に寄せた
- 写さなかった物（後の票で Agent の試験が持つ）
  - `state-cal-capturing-mat-stopping-live`: `calibration` の答えが `state-cal-capturing-mat` と同じ。違いは `state` の `capture.status` にあって、答えには出ない
  - 別の見本にまとめた断り 6 組: `shoot-condition-changed`・`shoot-registration-changed`（`shoot-not-offered` へ）、`decide-flow-changed`（`decide-outcome-changed` へ）、`open-lifetime-short`（`open-composite-not-ready` へ）、`shoot-lifetime-short`・`shoot-no-condition`（`shoot-composite-not-ready` へ）
  - `refuse-*-calibrating` と `refuse-capture-running-recal-leave`（14 本）: 校正の間の別の押下の断り。`state` と突き合わせる表で、Agent の試験（T5）が持つ
  - state と突き合わせる `invalid-cal-*` 7 種（`capture-allowed-code`・`capture-allowed-in-guide`・`capturing-mat-wrong-purpose`・`choice-press-mismatch`・`failed-shot-choices`・`holds-listed-unreadable`・`purpose-none-while-running`）: 答えだけでは決まらない。Agent の試験（T4・T5）が持つ。なお `invalid-cal-result-choices` は答えの中で決まるので、写した（設計メモの 8 種の内に数えてあったのは誤り）
- 後から写した物: `refuse-recal-open-busy`（校正がもう開いている時の `open`）は、desk の符号の表が文書と同じ `seenSerialChanged` になった後に `calibration-refuse-seen-serial-changed-open` にした（`requestId` と `pressId` は v4 のまま）
- 写しで直した物: `calibration-state-idle-mat-failed` の失敗した撮影の行は、v4 の見本では `notice`、v3 の文書（`calibration.rows` の `warning` 行）と Agent の desk では `warning`。見本と共有の文の表（`RecalibrationFixedRows`）を `warning` にした。見本には、Agent が 1 行目の次に足す理由の行（`capture_stage_text.hpp` の `DescribeResult(NoPhotograph)` の文、同じく `warning`）も足した。マットの撮影でシャッターを送った後に原画像が確かめられなかった場面の文。文は新しく作っていない。#466 で文が「撮影できませんでした。原因は分かっていません。次の順に確かめてから、校正の画面に戻って、もう一度撮影してください。①カメラの電源と USB ②［両方AF］でピントを合わせる」に変わった（校正の撮影の文は、［撮影］の代わりに「校正の画面に戻って、もう一度撮影してください」と言う。`AdaptRowsToCalibrationShotDraft`。2026-12-28 に所有者が承認した文）
- 新しく足した物（v4 に無い）: 読みの頼みに欄を足した断り、`action` が無い・文字列でない押下、書式の違う `pressId`、同じ `pressId` の使い回し、組み込んでいない Agent の `UnknownPress`

## AF 枠の移動（任意。#351、#426）

操作 `afArea` と押下 `MoveAfArea` の見本。`index.json` の `cases` には入れず、別の節 `afArea` に一覧と表（`pressNotAllowedCodes`・`limits`）を置く（`cases` の数と固定の表は変えない）。名は `af-area` で始める。`offered` が偽の事例は、AF 枠の移動を組み込んでいない Agent の答え。C++ の codec の試験と C# の codec の試験が、この節を同じように読む。

| 見本 | 状態 |
| --- | --- |
| `af-area-ready` | 2 台。CAM-A は報告された枠と頼んだ枠の両方を持ち、CAM-B は報告された枠だけ。どちらも押せる |
| `af-area-busy` | CAM-A は移動中（押せない・理由と行を持つ・頼んだ枠だけ残る）。CAM-B はまだ画像が無い（番号と大きさは 0、枠は無い、押せない） |
| `af-area-unsupported` | 組み込んでいない Agent の `UnsupportedOperation` |
| `af-area-extra-field` | 要求に欄を足した時の `UnexpectedField`（操作は中身を持たない） |
| `af-area-press-move`・`-press-move-corner` | 受けた押下（欄をそのまま返す）。後者は画像の最後の画素 |
| `af-area-refuse-live-not-running`・`-capture-running`・`-settings-write-hold`・`-focus-unavailable` | 押下の断り（`PressNotAllowed` と、フォーカス系の押下と同じ 4 つの符号） |
| `af-area-refuse-invalid-field-type-*` | 範囲の外（画素が画像の外・画像の番号 0・画像の幅が 1024 超）。範囲の外の数は、v3 のほかの所と同じく `InvalidFieldType` |
| `af-area-refuse-unknown-camera-alias`・`-invalid-press-id`・`-press-reuse`・`-unexpected-field-missing-x` | 登録の無い別名、書式の違う `pressId`、同じ `pressId` の使い回し、`x` の無い押下 |
| `af-area-press-unsupported` | 組み込んでいない Agent の `UnknownPress` |

- 文は全部、試験用の作り物（`Placeholder …`）。本物の文は Agent が 1 度だけ作る。見本は文の中身を決めない
- 値は作り物（640 × 424 の画像、画像の番号 17 と 9）。画素は JPEG の画素
- 押下の欄は `cameraAlias`・`seenFrame`・`frameWidth`・`frameHeight`・`x`・`y` の順（画面は、押した画像の番号と大きさ、押した画素だけを送る）

## 結合画像からの AF 枠の移動（任意。#442）

操作 `afAreaJoined` と押下 `MoveAfAreaJoined` の見本。結合した画像の 1 か所を押すと、2 台の AF 枠が一緒に動く。二度押しの 2 回目以降は何も送らない。動かした後に AF を 1 回送る押下 `FocusAfterJoinedMove`（#442）は、所有者の判断（2026-12-10、#444）で取り下げ、押下・見本・組み込みの選択肢を #456 で外した。その名は、どの Agent にとっても知らない押下（`UnknownPress`）である。答えの `focus`（2 回目を送れるか）の欄は、答えの形を変えないために残してあり、Agent は常に「送れない」と書く（見本の `focus` が「送れる」の物は、読む側が両方を受けることの確認で、Agent が書く値ではない）。押した画素から各カメラの位置を出すのは Agent で、画面は押した画素と、押した時に見えていた画像の番号・配置の通し番号・大きさだけを送る。`index.json` の `cases` には入れず、別の節 `afAreaJoined` に一覧と表（`pressNotAllowedCodes`・`limits`）を置く（`cases` の数と固定の表は変えない）。名は `af-area-joined` で始める（`af-area` の節の試験は、この名を自分の節の外として扱う）。`offered` が偽の事例は、この部品を組み込んでいない Agent の答え。C++ の codec の試験と C# の codec の試験が、この節を同じように読む。

| 見本 | 状態 |
| --- | --- |
| `af-area-joined-ready` | 画像あり（番号 21・通し番号 5・960 × 400）。押下は押せる（`focus` も「送れる」の形で、読む側の確認用）。頼んだ枠あり。CAM-A は報告された枠と `focusMark` が真、CAM-B は報告された枠と `focusMark` が偽 |
| `af-area-joined-busy` | 移動中。押下も `focus` も押せない（理由と行がある）。CAM-A は `focusMark` が偽と文を持ち、CAM-B はこの画像に枠が無い（`reported` と `focusMark` が null） |
| `af-area-joined-one-side` | 片方だけ位置が出る。CAM-A は枠あり・`focusMark` が真、CAM-B は枠が無く理由を持つ。押下は押せ、`focus` は「送れない」 |
| `af-area-joined-no-picture` | Agent にまだ画像が無い。番号・通し番号・大きさは 0、押下も `focus` も押せない、頼んだ枠も無い |
| `af-area-joined-unsupported` | 組み込んでいない Agent の `UnsupportedOperation` |
| `af-area-joined-extra-field` | 要求に欄を足した時の `UnexpectedField`（操作は中身を持たない） |
| `af-area-joined-press-move`・`-press-move-corner` | 受けた押下（欄をそのまま返す）。後者は番号・通し番号・大きさの最大と画像の最後の画素 |
| `af-area-joined-refuse-*`（`live-not-running`・`capture-running`・`settings-write-hold`・`focus-unavailable`） | 押下の断り（`PressNotAllowed` と、フォーカス系の押下と同じ 4 つの符号） |
| `af-area-joined-refuse-invalid-field-type-*` | 範囲の外（画素が画像の外・画像の番号 0・通し番号が 2^53・画像の幅が 1024 超）。範囲の外の数は、v3 のほかの所と同じく `InvalidFieldType` |
| `af-area-joined-refuse-unexpected-field-*` | `y` の無い押下、カメラの別名を足した押下（この押下はカメラを名指さない） |
| `af-area-joined-refuse-invalid-press-id`・`-refuse-press-reuse` | 書式の違う `pressId`、同じ `pressId` の使い回し |
| `af-area-joined-press-unsupported` | 組み込んでいない Agent の `UnknownPress` |

- 文は全部、試験用の作り物（`Placeholder …`）。本物の文は Agent が 1 度だけ作る。見本は文の中身を決めない
- 値は作り物（960 × 400 の結合画像、番号 21〜23）。矩形は結合画像の画素。`seenSerial` と `placementSerial` は 0 から 2^53 - 1 まで（JSON の数が正確に持てる最大）。画像の大きさは 1〜1024（結合画像の JPEG の上限）
- 各カメラの `focusMark` は、本体の合焦の印（ヘッダの報告）で、光学的な合焦の判定ではない。真・偽・null の 3 つを、見本のどれかが持つ。`reported` が null の時は必ず null
- 押下 `MoveAfAreaJoined` の欄は `seenFrame`・`seenSerial`・`frameWidth`・`frameHeight`・`x`・`y` の順（カメラの別名は無い）
- 答えの `cameras` は hello の順で、台数も同じ。`click` と `focus` は `allowed` が真の時は `reason` が空、偽の時は空でない

## AF 枠の合焦の印（任意。#442）

操作 `afAreaMarks` の見本。「カメラごと」の画像の上に描く AF 枠を、結合した画像と同じ色分けにするための読み。各カメラの本体の合焦の印（ライブビューのヘッダの報告。光学的な合焦の判定ではない）と、その印を出したヘッダの画像の番号だけを返す。座標・枠の大きさ・ヘッダの生の値は返さない。枠そのものは `afArea` の `reported` から描き、画面は `afArea` の `frameNumber` と、この読みの `frameNumber` が同じ時だけ、その印で枠を塗る（食い違う時は塗らない）。押下は無く、要求は欄を持たない。Agent はカメラへ何も送らず、手元のヘッダを読むだけ。`index.json` の `cases` には入れず、別の節 `afAreaMarks` に一覧と表（`limits`）を置く（`cases` の数と固定の表は変えない）。名は `af-area-marks` で始める（`af-area` の節の試験は、この名を自分の節の外として扱う）。`offered` が偽の事例は、枠の移動を組み込んでいない Agent の答え。C++ の codec の試験と C# の codec の試験が、この節を同じように読む。

| 見本 | 状態 |
| --- | --- |
| `af-area-marks-ready` | 2 台とも使えるヘッダを持つ。CAM-A は `focusMark` が真（画像の番号 21）、CAM-B は偽（画像の番号 34） |
| `af-area-marks-one-side` | CAM-A だけが使えるヘッダを持つ。CAM-B は `frameNumber` が 0・`focusMark` が null |
| `af-area-marks-no-header` | どちらも使えるヘッダが無い（ライブビューが動いていない、またはヘッダが古い）。番号は 0、印は null |
| `af-area-marks-unsupported` | 組み込んでいない Agent の `UnsupportedOperation` |
| `af-area-marks-extra-field` | 要求に欄を足した時の `UnexpectedField`（操作は中身を持たない） |

- 値は作り物。`focusMark` は真・偽・null の 3 つを、見本のどれかが持つ。`frameNumber` が 0 なのは `focusMark` が null の時だけ
- 答えの `cameras` は hello の順で、台数も同じ

## つないだ映像の重なりの範囲（任意。#454）

操作 `compositeOverlap` の見本。撮影用アプリがつないだライブの映像の上に、左右のカメラの両方が写っている帯を塗るための読み。表示中の絵について、行ごとに両方のカメラが写っている列 `[first[y], end[y])` を返す。答えの 7 項目は `frameNumber`・`placementSerial`・`width`・`height`・`seamColumn`・`first`・`end` で、最初の 5 つは `compositeFrame` の答えと同じ意味・同じ範囲。`first` と `end` は長さが `height` で、全行で `0 ≤ first ≤ seamColumn < end ≤ width`。重なりの無い行を表す形は無い。押下は無く、要求は欄を持たない。Agent は絵を描いた時に持った物を写すだけで、答えるために計算せず、カメラへ何も送らない。`index.json` の `cases` には入れず、別の節 `compositeOverlap` に一覧と表（`limits`・`refusals`）を置く（`cases` の数と固定の表は変えない）。名は `composite-overlap` で始める（`composite-frame` の見本と混ざらない）。事例の `kind` は `accept`（読み手が受ける）・`refuse`（断り）で、読み手が拒むべき答えは節の中の `reader` に置き、`readerVerdict` は `violation`。`offered` が偽の事例は、この部品を組み込んでいない Agent の答え。取り決めは `docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md` の「#454 つないだ映像の重なりの範囲」。

| 見本 | 本数 | 状態 |
| --- | --- | --- |
| `composite-overlap.request.json` | 1 | 読みの頼み（`payload` は `{}`、`requestId` は `wd-8801`）。下の答えと断りは、`extra-field` を除いてこの頼みの答え |
| `composite-overlap.response.json` | 1 | 受け入れ。`composite-frame.response.json` の絵の帯で、両端が行ごとに違う（`first` は 10〜12、`end` は 22〜24） |
| `composite-overlap-unavailable` | 1 | 表示中のつないだ絵が無い、または表示中の絵が帯を持っていない（`CompositeFrameUnavailable`） |
| `composite-overlap-too-large` | 1 | 絵が `compositeFrame` の上限を超えるので、帯も送らない（`CompositeFrameTooLarge`） |
| `composite-overlap-unsupported` | 1 | 組み込んでいない Agent の `UnsupportedOperation` |
| `composite-overlap-extra-field.request.json`・`.response.json` | 2 | 頼みに欄（`frameNumber`）を足した時の `UnexpectedField`（操作は中身を持たない） |
| `composite-overlap-invalid-row-count` | 1 | `first` が 15 個（`height` は 16） |
| `composite-overlap-invalid-end-count` | 1 | `end` が 17 個 |
| `composite-overlap-invalid-first-past-seam` | 1 | `first` が `seamColumn` を超える行がある（8 行目が 17） |
| `composite-overlap-invalid-end-at-seam` | 1 | `end` が `seamColumn` と同じ行がある（11 行目が 16。継ぎ目が帯の中に無い） |
| `composite-overlap-invalid-end-past-width` | 1 | `end` が `width` を超える行がある（8 行目が 33） |
| `composite-overlap-invalid-seam-outside` | 1 | `seamColumn` が 32 で、絵の列でない |
| `composite-overlap-invalid-frame-number-zero` | 1 | `frameNumber` が 0 |
| `composite-overlap-invalid-extra-field` | 1 | 答えに無い欄（帯の幅 `bandWidth`）を足した |
| `composite-overlap-invalid-end-missing` | 1 | `end` が無い |

合わせて 16 本。受け入れ 1・断り 4（`unavailable`・`too-large`・`unsupported`・`extra-field`）・読み手が拒むべき形 9・頼み 2。

- 値は全部作り物で、`composite-frame.response.json` の絵（`frameNumber` 12・`placementSerial` 0・32×16・継ぎ目の列 16）にそろえてある。画面はこの 4 つ（`placementSerial`・`width`・`height`・`seamColumn`）が出している絵と同じ時だけ塗るので、2 つの見本を並べると「塗る」組になる
- 読み手が拒むべき答えは、受け入れの見本から 1 か所だけを崩した物で、どれも 1 つの決まりだけを破る
- 実機で動かした答えや、実測の S のビルドの答えは写していない。行の数は手で作った物で、カメラの重なりを測った値ではない
- 上限（`limits`）は `compositeFrame` と同じ: 一辺 1〜1024、`frameNumber` 1〜2,147,483,647、`placementSerial` 0〜2,147,483,647。断りとして受けるのは、共通の断りと `refusals` の 4 つだけ

## 結果の元の画像（任意。#458）

操作 `resultOriginals` の見本。つないだ画像が無い結果（合成できなかった組・片台の撮影・校正を決めた結果）について、保存済みの元の画像をそのまま出力してよいか、どの画像か、ボタンの名前とその下の文を返す。答えの 5 項目は `offered`・`runId`・`originals`（各要素は `cameraAlias`・`sha256`・`bytes` だけ。役割も場所も持たない）・`label`・`note`。`offered` が偽の時は `runId` が null、`originals` が空、`label` と `note` が空文字。真の時は `runId` が状態の結果の `runId`、`originals` が 1〜2 件で状態の結果の `images` と同じ並び・同じ値、`label` と `note` が表示してよい文。出すのは、状態が見せている結果の種類が `originalsOnly` で、画像が 1〜2 件ですべて元の画像の時だけ（撮影の目的は問わない）。つないだ画像のある結果と、写真の無い結果は出さない。選択肢（`choices`）には足さない。押下は無く、要求は欄を持たない。Agent はカメラへ何も送らず、何も変えない。`index.json` の `cases` には入れず、別の節 `resultOriginals` に一覧と表（`limits`・`refusals`・`texts`）を置く（`cases` の数と固定の表は変えない）。名は `result-originals` で始める。事例の `kind` は `accept`・`refuse` で、`offered` は「この部品を組み込んだ Agent の答えか」を表す（偽は組み込んでいない Agent の `UnsupportedOperation`）。読み手が拒むべき答えは節の中の `reader` に置き、`readerVerdict` は `violation`。取り決めは `docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md` の「#458 結果の元の画像」。

| 見本 | 本数 | 状態 |
| --- | --- | --- |
| `result-originals.request.json` | 1 | 読みの頼み（`payload` は `{}`、`requestId` は `wd-8901`）。下の答えと断りは、`extra-field` を除いてこの頼みの答え |
| `result-originals-two.response.json` | 1 | 受け入れ。合成できなかった組が両方の元の画像を残した。CAM-A・CAM-B の 2 件 |
| `result-originals-one.response.json` | 1 | 受け入れ。片台の撮影、または片方だけ残った組。CAM-B の 1 件 |
| `result-originals-not-offered.response.json` | 1 | 受け入れ。出さない答え（結果が無い・つないだ画像がある・元の画像が無い）。`runId` は null、一覧と 2 つの文は空 |
| `result-originals-unsupported.response.json` | 1 | 組み込んでいない Agent の `UnsupportedOperation` |
| `result-originals-extra-field.request.json`・`.response.json` | 2 | 頼みに欄（`runId`）を足した時の `UnexpectedField`（操作は中身を持たない。結果は選ばせない） |
| `result-originals-invalid-not-offered-with-run`・`-original`・`-label`・`-note` | 4 | 出さない答えに、run・元の画像・名前・文のどれかが付いている |
| `result-originals-invalid-offered-no-run`・`-no-original` | 2 | 出す答えに run が無い、または一覧が空 |
| `result-originals-invalid-three-originals`・`-duplicate-camera`・`-unknown-camera` | 3 | 3 件ある、同じカメラが 2 件ある、hello に無いカメラ（CAM-C） |
| `result-originals-invalid-short-digest`・`-digest-not-hex`・`-bytes-zero`・`-bytes-past-limit`・`-run-id-form` | 5 | 64 桁でない・16 進でない SHA-256、大きさが 0・上限超え、run の形が違う |
| `result-originals-invalid-label-empty`・`-note-empty`・`-note-names-camera`・`-label-with-path` | 4 | 名前が空・文が空・文がカメラの別名を書く・名前に場所を書く |
| `result-originals-invalid-extra-item`・`-missing-item` | 2 | 答えの項目が 6 つ、または 4 つ |
| `result-originals-invalid-original-has-role`・`-original-missing-bytes`・`-original-extra-field`・`-original-without-camera` | 4 | 元の画像の要素が、役割を持つ・大きさが無い・欄が余る・カメラが無い |
| `result-originals-invalid-offered-not-boolean`・`-originals-not-list` | 2 | `offered` が真偽でない、`originals` が配列でない |

合わせて 33 本。受け入れ 3・断り 2（`unsupported`・`extra-field`）・読み手が拒むべき形 26・頼み 2。

- 値は全部作り物。SHA-256 は 16 桁の並びを 4 回くり返した物、大きさは数百、カメラは CAM-A・CAM-B だけ。run は `run-111-1`
- 場所（パス）は答えに入れない。画面は run とカメラで保存済みのファイルを探し、答えの大きさと SHA-256 と突き合わせる
- 名前とその下の文は Agent が作る（`result_originals_text`）。画面はそのまま表示し、自分では文を持たない。`texts` に正本の字をそのまま置いてある
- 実機で動かした答えは写していない
- 上限（`limits`）は 1〜2 件、大きさ 1〜2,147,483,647、SHA-256 64 桁。断りとして受けるのは共通の断り（`UnsupportedOperation`・`UnexpectedField` ほか）だけ

## 片台の撮影（任意。#351）

操作 `oneCameraCapture`・押下 `CaptureOne`・状態の結果の欄 `oneCamera` の見本。`index.json` の `cases` には入れず、別の節 `oneCamera` に一覧と表（`pressNotAllowedCodes`・`limits`）を置く（`cases` の数と固定の表は変えない）。名は `one-camera` で始める。状態の見本は `one-camera-state-` で始める（`state-` で始めると、ステージ 3 の見本の突き合わせの試験が、セッションの答えと比べてしまう）。`offered` が偽の事例は、片台の撮影を組み込んでいない Agent の答え。種別 `violation` は、読む側が断らなければならない答え。C++ の codec の試験と C# の codec の試験が、この節を同じように読む。

| 見本 | 状態 |
| --- | --- |
| `one-camera-ready`・`-subset` | 2 台のボタンと、CAM-B だけのボタン（hello の順の部分列）。ボタンの文は自分の別名だけを書く。どの要素も `capture` を持ち、押せる状態（`allowed` が真・`reason` が空） |
| `one-camera-not-allowed` | 2 台とも今は押せない答え。`capture` の `allowed` が偽で、`reason` は別名を含まない文（`CapturePair` の行の文と同じ事を言う） |
| `one-camera-unsupported`・`-extra-field` | 組み込んでいない Agent の `UnsupportedOperation`、要求に欄を足した時の `UnexpectedField`（操作は中身を持たない） |
| `one-camera-invalid-*` | 答えの断り（ボタンが別のカメラを書く・2 台を書く・別名が無い・小文字・空・時刻入り、順が違う・重複・登録の無いカメラ・カメラが 0 台） |
| `one-camera-invalid-capture-*` | `capture` の断り（欄が無い・欄が余る・`allowed` が真偽でない・`allowed` が真なのに `reason` がある・偽なのに `reason` が空・`reason` にカメラ名・`reason` に時刻） |
| `one-camera-press-capture-a`・`-capture-b` | 受けた押下（`cameraAlias` と `seenSerial` をそのまま返す）。後者は `seenSerial` が 0 |
| `one-camera-refuse-*`（符号 7 つ） | 押下の断り（`PressNotAllowed`。符号は `CapturePair` と同じ 7 つ） |
| `one-camera-refuse-unexpected-field-*`・`-invalid-field-type-*`・`-invalid-press-id`・`-unknown-camera-alias`・`-press-reuse` | 欄の過不足、型と範囲、書式の違う `pressId`、登録の無い別名、`pressId` の使い回し |
| `one-camera-press-unsupported` | 組み込んでいない Agent の `UnknownPress` |
| `one-camera-state-saved`・`-saved-camera-b`・`-not-saved` | 結果の欄 `oneCamera` を持つ状態。保存した時は `originalsOnly` で原画 1 枚、保存しなかった時は `none` で画像 0 枚。選べるのは `retake` だけ。行の種別に `noComposite` を置く |
| `one-camera-state-invalid-*` | 結果の断り（`output`・`calibrate` を選べる、原画 2 枚、別のカメラの原画、登録の無いカメラ、継ぎ目、`none` に画像、`originalsOnly` に画像が無い、写真の補正、合成の種別） |

- 文は全部、試験用の作り物（`Placeholder …`）。本物の文は Agent が 1 度だけ作る。見本は文の中身を決めない
- 押下の欄は `cameraAlias`・`seenSerial` の順（`pressId` の後）。画面は、押した時に見ていた画像の番号だけを送る
- 結果の `oneCamera` は最後の欄。無い結果は、今までと同じに読み書きする（`state-capture-originals-only` などの見本が証拠）

## 結果の画面の手直し（任意。#445）

操作 `resultAdjust`・押下 `AdjustResult`・状態の結果の欄 `revision` の見本。結果の画面で位置を手で直し、保存した 2 枚の写真から合成を作り直す。`index.json` の `cases` には入れず、別の節 `resultAdjust` に一覧と表（`pressNotAllowedCodes`・`limits`）を置く（`cases` の数と固定の表は変えない）。名は `result-adjust` で始め、状態の見本だけ `state-capture-composite-revision`。C++ の codec の試験と C# の codec の試験が、この節を同じように読む。`offered` が偽の事例は、この部品を組み込んでいない Agent の答え。

| 見本 | 状態 |
| --- | --- |
| `result-adjust-idle` | 結果あり（`runId`・版 1）。手直しを出せる。入れた量があり、矢印・戻す・作り直しの 3 つが押せる（校正に入れるは押せない） |
| `result-adjust-checking` | 押した矢印を確かめている間。`rows` に「確かめています」の文があり、どれも押せない |
| `result-adjust-remaking` | 作り直している間（`status` が `remaking`）。どれも押せない |
| `result-adjust-failed` | 作り直しに失敗した後（`status` が `failed`）。入れた量はそのまま、矢印・戻す・作り直しが押せる |
| `result-adjust-not-offered`・`-condition-changed` | 手直しの対象外の合成、条件が撮影の時と違う合成（`available` が偽。理由の文が 1 行あり、どれも押せない） |
| `result-adjust-no-result` | 結果が無い。`runId` と `revision` が null、`rows` は空、どれも押せない |
| `result-adjust-revision` | 版 2 を出している。入れた量は作り直した時のまま（作り直しは押せない） |
| `result-adjust-keep-offered` | 位置を校正に入れられる答え。4 つとも押せる。`rows` の 2 行目は［この位置を校正に入れる］を案内する文（#471） |
| `result-adjust-unsupported` | 組み込んでいない Agent の `UnsupportedOperation` |
| `result-adjust-extra-field` | 要求に欄を足した時の `UnexpectedField`（操作は中身を持たない） |
| `result-adjust-press-step`・`-press-reset`・`-press-remake`・`-press-keep`・`-press-step-corner` | 受けた押下（欄をそのまま返す）。矢印は `direction` と `size` を持ち、戻す・作り直し・校正に入れるは持たない。最後の 1 つは通し番号の最大（2^31 - 1）と最大の長さの run |
| `result-adjust-refuse-*`（`capture-running`・`seen-serial-changed`・`composite-not-ready`） | 押下の断り（`PressNotAllowed` と、既存の 3 つの符号） |
| `result-adjust-refuse-unknown-action` | `action` が 4 つのどれでもない押下（`UnknownPress`） |
| `result-adjust-refuse-unexpected-field-*` | `action` の無い押下、戻すのに `direction` と `size` を持つ押下（`UnexpectedField`） |
| `result-adjust-refuse-invalid-field-type-*` | run の形が違う、通し番号が負（`InvalidFieldType`） |
| `result-adjust-refuse-unknown-direction`・`-unknown-step-size`・`-invalid-press-id` | 表に無い方向、表に無い大きさ、書式の違う `pressId` |
| `result-adjust-press-unsupported` | 組み込んでいない Agent の `UnknownPress` |
| `state-capture-composite-revision` | 状態。作り直した合成。結果の最後の欄が `revision`（2）で、行に kind `revision` がある |

- 文は見本の文。本物の文は Agent が 1 度だけ作る（`result_adjust_text`）。見本は文の中身を決めない
- 手直しを出せる答え（`available` が真）の `rows` は、1 行目が見出し、2 行目がこの手直しの効く範囲の文（`result_adjust_text::OnlyThisSheetText`。#456。位置を校正に入れられない Agent は「この手直しは、この 1 枚だけに使います。次の撮影には使いません」、入れられる Agent は［この位置を校正に入れる］を案内する文。#471）、3 行目からが確かめ中・断り・進み・失敗の文。出せない答え（`available` が偽）には 2 行目の文は無い
- 値は作り物（run、通し番号 3〜7）。`adjustSerial` は 0 から 2^31 - 1 まで、`revision` は 1 から 999 まで。状態の結果の `revision` は 2 以上の時だけ書く。版 1 と合成の無い結果には欄そのものが無い
- 押下の欄の順は `press`・`pressId`・`action`・`runId`・`seenAdjustSerial`、矢印だけ続けて `direction`・`size`。量（px・度）は線に載せない
- 答えの `allowed` はちょうど 4 つ（`step`・`reset`・`remake`・`keep` の順）。全部偽なのは、結果が無い時・出せない時・確かめている間・作り直している間・校正に入れている間（`status` は `idle` のまま、`rows` に文が出る）

## 結果の画面の下見（任意。#446）

操作 `resultPreview` の見本。結果の画面で手直しの量を入れるたびに、Agent が保存した 2 枚の写真から継ぎ目の上・中・下を描き直し、画面はその状態と、出来上がった 1 つの範囲の画像を読む。下見は保存も出力もしない（保存するのは `resultAdjust` の作り直しだけ）。`index.json` の `cases` には入れず、別の節 `resultPreview` に一覧と表（`statuses`・`slots`・`limits`）を置く（`cases` の数と固定の表は変えない）。名は `result-preview` で始める。C++ の codec の試験と C# の codec の試験が、この節を同じように読む。`offered` が偽の事例は、この部品を組み込んでいない Agent の答え。

要求の欄は `slot`（`top`・`middle`・`bottom`・`null`）と `previewSerial`（0 から 2^31 - 1）の 2 つだけ。`slot` が `null` の時は状態だけを読む。答えの欄は `runId`・`revision`・`previewSerial`・`status`・`rows`・`crop` の順で、`crop` は下見が出ていて（`shown`）、問われた番号が今の番号と同じで、`slot` を問われた時だけ入る。それ以外は `null`。

| 見本 | 状態 |
| --- | --- |
| `result-preview-none` | 結果が無い。`runId` と `revision` が null、番号 0、`none`、`rows` は空、`crop` は null |
| `result-preview-saved` | 結果はあるが下見はまだ無い（`none`）。行は「保存した合成のつなぎ目です」 |
| `result-preview-loading` | 保存した 2 枚の写真を読んでいる（初めの 1 回だけ）。`crop` は null |
| `result-preview-drawing`・`-drawing-again` | 描いている間。2 つめは前の位置の下見が画面に出ている間の文。どちらも `crop` は null |
| `result-preview-shown` | 下見が出ている。範囲は問われていないので `crop` は null。行は「下見です。まだ保存していません」と、写真からの直しで少し違うことがある旨 |
| `result-preview-shown-crop` | 下見が出ていて、問われた番号が今の番号と同じ。中の範囲が小さな作り物の JPEG で返る |
| `result-preview-shown-other-serial` | 古い番号の範囲を問われた。答えは今の番号の状態で、画像は付けない |
| `result-preview-failed` | 下見を描けなかった。行に理由があり、保存した合成はそのまま |
| `result-preview-unsupported` | 組み込んでいない Agent の `UnsupportedOperation` |
| `result-preview-extra-field` | `slot` と `previewSerial` 以外の欄を足した時の `UnexpectedField` |
| `result-preview-refuse-invalid-field-type-*`（`slot`・`serial`・`serial-limit`） | 表に無い `slot`、負の番号、2^31 - 1 を超える番号（`InvalidFieldType`） |

- 文は `result_preview_text` の文と同じ字。見本の画像は `frame.response.json` と同じ 32×16 の作り物の JPEG で、写真ではない
- 値は作り物（run、番号 0〜5、範囲の場所）。画像は 256 KiB 以下・1 辺 1024 以下・先頭が SOI で末尾が EOI。範囲の場所と継ぎ目の列は、継ぎ目の窓の範囲と同じ決まりで読む
- 画像を持つ答えは 1 つの範囲だけ。3 つ分を 1 つの答えに入れると 1 MiB に収まらない

## 結果を片付けた時の押下（#449）

押下 `DismissResult` と、結果の行の種類 `liveHeld` の見本。結果の画面があるあいだ Agent はライブを止めたままにし、人が結果を片付けた時、または［撮り直す］を押した時に、画面がそれを Agent に伝える。ライブを始めるかどうかは Agent が決め、押下は伝えるだけ。`index.json` の `cases` には入れず、別の節 `dismissResult` に一覧と表（`pressNotAllowedCodes` は空・`rowKind`・`limits`）を置く（`cases` の数と固定の表は変えない）。名は `dismiss-result` で始め、状態の見本だけ `state-capture-composite-live-held`。C++ の codec の試験が、この節を読む。`offered` が偽の事例は、この部品を組み込んでいない Agent の答え。

| 見本 | 内容 |
|---|---|
| `dismiss-result-press` | 受けた押下。答えは `press`・`pressId`・`runId` をそのまま返す。この押下は `PressNotAllowed` では断られない（することが無ければ何もしない） |
| `dismiss-result-press-unsupported` | 組み込んでいない Agent の `UnknownPress` |
| `dismiss-result-refuse-invalid-field-type-run-id` | `runId` の形が違う（`InvalidFieldType`） |
| `dismiss-result-refuse-invalid-press-id` | 書式の違う `pressId`（`InvalidPressId`） |
| `dismiss-result-refuse-unexpected-field-extra`・`-missing-run-id` | 欄が多い、`runId` が無い（`UnexpectedField`） |
| `dismiss-result-refuse-press-reuse` | `dismiss-result-press` の `pressId` をもう一度送った（`PressAlreadySeen`） |
| `state-capture-composite-live-held` | 結果の画面があり、Agent がライブを止めている状態。カメラは止まっていて `StartLive` は押せる。結果の最後の行が `liveHeld`（文は `capture_stage_text` の `kLiveHeldRowText`） |

- `liveHeld` の行は、結果が `retake` の選択肢を持ち、Agent が始めるライブを取っておいている間だけ、状態の結果の最後の行に付く。記録した結果には入らない
- 値は作り物（run は `run-111-1`）

## ライブの場所を言う行（#453）

`capture.rows` の `liveStarting`・`liveIdle`・`drawingSwap` と、結果の最後の行 `liveStopped` の見本。どれも Agent が状態の写しにだけ足す行で、押下・欄・符号・固定の表は増えない（`hello` にも出ない）。`index.json` の `cases` には入れず、別の節 `liveRows` に一覧と表（`rowKinds`・`limits`・`liveIdleSampleInCases`）を置く（`cases` の数と固定の表は変えない）。`liveIdle` の行を持つ見本は、撮影の前の止まっている状態の 7 本（`state-initial` ほか。節は `state-initial` を名指す）。`liveHeld` は上の節。C++ の codec の試験が、この節を読む。

| 見本 | 内容 |
|---|---|
| `state-live-starting` | 止まっている所から `StartLive` を押し、本体を探している間。両台が `starting`、`StartLive` は「ライブを開始しています。しばらくお待ちください」で断り、`StopLive` は押せる。`capture.rows` に `liveStarting`（「ライブを始めています（0 秒）」。秒は Agent が開始を送ってからの秒で、見本は 0） |
| `state-capture-drawing-swap` | 両台の撮影の結果を片付け、取っておいたライブの開始が送られた後。両台が `live`、結果は状態に残り（`capture.status` は `ended`、`liveHeld` の行は無い）、`capture.rows` に `drawingSwap`。フォーカスを組み込んだ Agent の形（`focus` の行は許可） |
| `state-capture-composite-live-stopped` | 時間の枠を過ぎた撮影の結果（`state-capture-deadline` と同じ結果）を、結果のあいだライブを止めておく Agent が出した状態。開始は取っておかれず、カメラは止まっていて `StartLive` は押せる。結果の最後の行が `liveStopped` |
| `state-live-one-camera-a`・`-b` | 登録した 2 台のうち 1 台だけでライブを映している間（#460）。見つかった本体は `live`、見つからなかった本体は `stopped`。`capture.rows` に `cameraMissing` が 1 行。下の節 |

- 行が付く条件は `wpd_camera_agent_v3_session.hpp` の `State`・`AddLiveAndSwapRows`、文は `capture_stage_text.hpp`（`LiveStartingRowText`・`kLiveIdleRowText`・`kDrawingSwapRowText`・`kLiveStoppedRowText`）
- `state-live-starting` の段 2 の部分（`StartLive`・`StopLive` の行、`composite` の「つないだ映像を待っています」）は、段 2 のセッションが本体を探している間に書く文
- `tests/agent_stage3_fixture_agreement_tests.cpp` が 3 本とも本物の段 3 のセッションの状態と比べる。`liveStarting` は止めた時計、`drawingSwap` は片付けの押下でセッションが位置の機械に付ける印、`liveStopped` は開始を取っておけない撮影で出す
- 値は作り物（run は `run-111-1`）

## 1 台だけでライブを映す時（#460）

登録した 2 台のうち、ライブを始めた時の探しで見つかったのが 1 台だけの時の状態の見本。登録は 2 台のまま（`hello` と `state` のカメラの数は 2）で、押下の表 11・状態の語 5 つ・断りの符号 17 は増えない。`index.json` では節 `liveRows` の `rowKinds` に `cameraMissing` を足し、見本 2 本を同じ節の `cases` に置いた（`index.json` の `cases` の 80 件は変わらない）。2 台そろった時の見本は 1 バイトも変えていない。

意味の決まりは 4 つ。

1. 動いている間の `stopped` は、ライブを始めた時に見つからなかった登録の本体。止めたからでも、止まったからでもない。`frameCount` は 0、`frameAgeMs` は `null`、`failureText` は空。この印は、探しの結果だけで決まる（途中で映像が来なくなっても `stopped` にはならない）
2. その間は `capture.rows` に `cameraMissing` の行が 1 行。理由は文で言う（文にカメラの名前は入れない。読む側が断る）
3. `oneCameraCapture` の `cameras` には、いない本体を書かない（`hello` の順の部分列。1 台だけを書く）。いない別名を `CaptureOne` で撮る頼みは、`PressNotAllowed` の符号 `compositeNotReady` で断る
4. 1 台撮影で、撮らない側がいない本体の時は、開かず・読まず・止めの記録を作らない（カメラ用プログラムの動き。状態の答えには出ない）。撮る側の本体がいない時は、命令を 1 つも送らずに断る

| 見本 | 内容 |
|---|---|
| `state-live-one-camera-a` | 1 台目だけがいる。1 台目が `live`（フレームあり）、2 台目が `stopped`。`StopLive` は押せる。`StepPosition`・`CapturePair`・`ReturnToAutomatic`・`AutoAdjust` は「カメラが 1 台だけなので押せません。…」で断り、`capture.allowed` は `CapturePair` の行と同じ文・符号 `compositeNotReady`。`AutoFocus`・`FocusNear`・`FocusFar` は 1 台目の行だけが許可で、押下の表は許可。2 台目の `focus` の 3 つは「このカメラは、ライブを始めた時に見つかりませんでした」で不許可、水準器の行の文も同じ。`composite` は `unavailable`（`unconfirmed` の行と、つないだ映像は作れないと言う `status` の行）。`capture.rows` は `cameraMissing` の 1 行 |
| `state-live-one-camera-b` | 2 台目だけがいる。上の左右を入れ替えた形 |
| `one-camera-subset-camera-a` | `oneCameraCapture` の答え。1 台目だけを書く（2 台目だけの答えは `one-camera-subset`） |
| `one-camera-refuse-camera-missing-a`・`-b` | いない別名への `CaptureOne`（`-a` は 1 台目がいない時の 1 台目、`-b` は 2 台目がいない時の 2 台目）。`PressNotAllowed`、符号 `compositeNotReady` |

- 文は 4 つ（字は `capture_stage_text.hpp` の正本。見本は正本の字をそのまま置く）。`cameraMissing` の行、つないだ映像の `status` の行、いない側の水準器の行と `focus` の理由（同じ文）、2 台だけの押下の理由と `capture.allowed` の理由（同じ文）
- `state-live-one-camera-*` は `state-` で始まるので、`tests/agent_stage3_fixture_agreement_tests.cpp` が本物の段 3 のセッション（1 台だけがいる設定）の状態と比べる。`one-camera-` で始まる 3 種は、節 `oneCamera` の `cases` に置いた（C++ と C# の codec の試験が読む）
- 値は作り物（`frameCount` は `state-live-ready` と同じ 30 と 29）。実機で動かした答えは写していない

## 手で直した位置の物差しの行（#456 R-1）

`composite.rows` の `livePixelScale`（ライブの 1 画素が撮影の約何画素か）の見本。段 2 のセッションが、位置の出どころが `manual` で絵が出ていて、値が分かる時だけ `position` の次に足す行。文は開発用の画面の文（`LiveHandScaleText`）の 1 文目だけ（`LiveHandScaleFirstText`）で、2 文目の「拡大確認・再Merge」は運ばない。`index.json` の `cases` には入れず（80 件のまま）、別の節 `positionRows` に置いた。

| 見本 | 内容 |
|---|---|
| `state-live-pixel-scale` | `state-live-manual` と同じ状態（位置は手で直した位置、シリアル 2）に、`composite.rows` の `position` の次の行 `livePixelScale` を足した形。値は作り物（11.5） |

- 行を足す所は `wpd_camera_agent_v2_session.hpp` の `Composite`。行の種類は開いた集合なので、画面は知らない種類もカメラ用プログラムの順のまま出す
- 試験: `wpd_camera_agent_protocol_v3_tests.cpp` の `CheckPositionRowSamples`（見本の読み書きと、行の順・文）、`agent_stage2_host_tests.cpp`（本物の段 2 のセッションが手で直した位置で行を作り、条件の位置では作らない）、`live_registration_display_tests.cpp`（文）

## もうカメラへ何も送らないことの読み取り（任意。#451）

操作 `readSendsEnded` の見本。ライブを止めた時に閉じを確かめられなかった（ライブを始める押下を二度と受け付けない）Agent が、「ほかにカメラへ送る物も無い」と言えるかどうかを、撮影用アプリが読む。答えは `{ "ended": bool }` だけで、真の時だけアプリは Agent を待たずに閉じてよい。読み取りはカメラへ何も送らず、`state`・`hello` の押下の表・断りの符号の表は変えない。`index.json` の `cases` には入れず、別の節 `sendsEnded` に一覧を置く（`cases` の数と固定の表は変えない）。名は `sends-ended` で始める。C++ の codec の試験と C# の codec の試験が、この節を同じように読む。`offered` が偽の事例は、この部品を組み込んでいない Agent、または止まりかけている Agent の答え。

| 見本 | 内容 |
|---|---|
| `sends-ended-true` | `ended` が真。閉じを確かめられず、動いている物が無い |
| `sends-ended-false` | `ended` が偽。普通の状態、または閉じを確かめられなくても何かが動いている |
| `sends-ended-unsupported` | 組み込んでいない Agent、または止まりかけている Agent の `UnsupportedOperation` |
| `sends-ended-extra-field` | 要求に欄を足した時の `UnexpectedField`（操作は中身を持たない） |
| `sends-ended-violation-*` | 読み手が違反として退ける答え（欄が多い・`ended` が無い・真偽でない・押下の断りの形） |

- 要求は `sends-ended.request.json` の 1 つだけ。値は作り物
- 一度真になった答えは偽に戻らない

## 2 台の並び（左右の入れ替え。任意。#463）

読みの操作 `rigLayout` と、押下 `SwapSides`・`TurnCamera`・`TurnBoth` の見本。`rigLayout` の答えは、画面の左と右にどの本体（alias）があるか、それぞれの 90° の回数（`quarterTurns` 0〜3）、見出し（「左: 」「右: 」＋alias）、その並びで校正したか（`calibrated`）、校正していない時の帯の文（`line`）、前の並びの記録が読めなかった時の文（`recordNote`）、入れ替えと回転を今押せるか（`swapSides`・`turn`。`allowed` が偽の時だけ `reason` が空でない）。読みはカメラへ何も送らず、何も変えない。押下は、画面で見た答えの `rigLayoutSerial` を名指す。`TurnCamera` は `cameraAlias` と `direction`、`TurnBoth` は `direction` も名指す（`clockwise`・`counterclockwise`）。

`index.json` の `cases` には入れず（数と固定の表は変えない）、一覧と表は別のファイル `rig-layout-index.json` に置く（`operations`・`presses`・`turnDirections`・`pressCodes`・`cases`）。名は `rig-layout`・`swap-sides`・`turn-camera`・`turn-both` で始める。事例の `kind` は `accept`（読み手が受ける）・`refuse`（断り）・`invalid`（答えの中で決まる決まりを 1 つ破った答え。読み手が違反にする。`why` に破った決まり）。`rigLayoutOffered` が偽の事例は、この部品を組み込んでいない Agent の答え。`turnOffered` は回転の押下を受ける Agent の答えか（回転は段 2 から受ける。古い Agent は回転を受けず、`UnknownPress` で断る）。C++ の codec の試験（`wpd_camera_agent_rig_layout_protocol_tests.cpp`）と C# の codec の試験（`WpdCameraAgentProtocolV3Tests.RigLayout.cs`）が、このファイルを同じように読み、`rig-layout-index.json` に無いファイルが同じ頭で置かれていないかも確かめる。

| 見本 | 本数 | 状態 |
| --- | --- | --- |
| `rig-layout` | 1 | 受け入れ。B が左・A が右、どちらも 0 回、校正していない（`line` は承認済みの文 1）、回転は出さない（`turn` は null）。`rigLayoutSerial` 3 |
| `rig-layout-calibrated` | 1 | 受け入れ。A が左・B が右で校正済み（`line` は空）。記録が読めなかった文あり、入れ替えと回転は今は押せない（理由は承認済みの文 4） |
| `rig-layout-turned` | 1 | 受け入れ。B が左・A が右、どちらも 3 回。番号は上限の 2,147,483,647 |
| `rig-layout-opposite` | 1 | 受け入れ。B が左で 1 回・A が右で 3 回（2 台が反対の向き）、校正していない（`line` は承認済みの文 1）。`rigLayoutSerial` 5 |
| `rig-layout-unsupported` | 1 | 組み込んでいない Agent の `UnsupportedOperation` |
| `rig-layout-extra-field` | 1 | 頼みに欄を足した時の `UnexpectedField`（操作は中身を持たない） |
| `rig-layout-invalid-*` | 11 | 同じ本体が両側にある・見出しが反対の側を言う・回数が 4・押せるのに理由がある・押せないのに理由が無い・hello に無い本体・帯の文が alias を書く・校正済みなのに帯の文がある・校正していないのに帯の文が無い・番号が 0・欄が欠ける |
| `swap-sides-press` | 1 | 受け入れ。見た番号 3 |
| `swap-sides-press-unsupported` | 1 | 組み込んでいない Agent の `UnknownPress` |
| `swap-sides-refuse-capture-running`・`-seen-serial-changed`・`-settings-write-hold` | 3 | `PressNotAllowed`。符号は 3 つだけ（新しい符号は足さない。断りの文の表は 17 のまま） |
| `swap-sides-refuse-unexpected-field-extra`・`-missing-serial` | 2 | 欄が余る・番号が無い時の `UnexpectedField` |
| `swap-sides-refuse-invalid-field-type-serial`・`-serial-zero` | 2 | 番号が数でない・0 の時の `InvalidFieldType` |
| `turn-camera-press`・`turn-both-press` | 2 | 受け入れ（回転を受ける Agent の答え。段 2 から） |
| `turn-camera-press-unsupported`・`turn-both-press-unsupported` | 2 | 古い Agent（段 1 まで）の `UnknownPress`（画面は「未対応」として扱う） |
| `turn-camera-refuse-unknown-direction`・`turn-both-refuse-unknown-direction` | 2 | 向きの名前が違う時の `UnknownDirection` |
| `turn-camera-refuse-unknown-camera-alias` | 1 | hello に無い本体の `UnknownCameraAlias` |
| `turn-both-refuse-unexpected-field-camera-alias`・`turn-camera-refuse-unexpected-field-missing-direction` | 2 | 両方を回す押下に本体を書いた・向きが無い時の `UnexpectedField` |
| `turn-camera-refuse-capture-running` | 1 | `PressNotAllowed`（`captureRunning`） |
| `turn-camera-refuse-seen-serial-changed`・`turn-both-refuse-settings-write-hold` | 2 | `PressNotAllowed`（`seenSerialChanged`・`settingsWriteHold`）。入れ替えと同じ 3 つの符号 |

合わせて 38 事例（頼みと答えで 76 本）と `rig-layout-index.json`。

- 値は全部作り物。本体は CAM-A・CAM-B だけ。押下の `pressId` は同じ 2 桁のくり返し
- 文は承認済みの文（`rig_layout_text.hpp` の文 1・4・5）を字のとおりに写した。帯と理由の文は alias を書かない（表示の文の決まり）。見出しだけが alias を持つ
- 押下の答えは押下の頼みの欄をくり返すだけで、新しい並びは `rigLayout` を読み直して知る
- 実機で動かした答えは写していない
