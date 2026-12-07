# WPD dual Camera Agent v4 共通試験ベクトル（案）（#351・#434）

`a0.camera-agent.wpd-dual.v4` の頼みと答えの見本。取り決めは `docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V4.md`（案）。v1・v2・v3 の見本（`tests/fixtures/wpd-camera-agent-v1/`・`-v2/`・`-v3/`）は変えない。C++ の codec の試験と C# の codec の試験が、この見本を同じ `index.json` から読み、同じ符号で判断する（その codec はまだ無い。この見本と文書が先に決める形）。

すべて合成データ。実機の値・機器の識別子・パス・PC 名・日付を含まない。数（水準器の `1.0°`、撮影の設定の `ISO 100`、継ぎ目のずれの `0.4 px`、校正の `+3 px` など）は切りのよい作り物の値で、測った値ではない。止めの札・設定の札・流れの札・結果の札（`holdSerial`・`settingsSerial`・`flowSerial`・`outcomeId`）は意味を持たない作り物の数。run の ID は時刻に見えない作り物（`run-111-1`・`run-222-2`）。画像の SHA-256 は作り物の 64 桁で、`frame.response.json` と `composite-frame.response.json` の JPEG は v3 と同じ 32×16 の作り物（644 バイト）。16 桁以上の 16 進の連なりは、64 桁の SHA-256 と 32 桁の `pressId` だけ。

## v3 の見本との関係

- v3 の見本の全事例を、v4 の封筒（`schemaVersion` が v4）に写した。`state` の答えには `capture.purpose`（`none`・`pair`）と、校正が `idle` の `calibration` と、校正の 5 つの押下の行を足した。`hello` は `stage` 4・押下 12・断りの文 26。v3 の見本の中身（文・数・札）は、次の 3 つのほかは変えていない。(1) 条件が無い結果の `calibrate` の行の文（設置・校正の頁から行う、に変えた）。(2) 合成の結果の `rows` は v3 の今の「結果の行」の順（`result`・`registration`・`tolerance`・`warningNote`）に組み直した（v3 の見本の `seam`・`correction` の行は、文を `registration` の行に移した）。(3) 位置に出来事のある 2 つの見本（`state-capture-kept-by-hand`・`state-capture-corrected`）の帯に `placementNote` の行を足した。警告の符号は v3 と同じ 25 個で、`state-capture-composite-warning` は v3 の今の見本のとおり 3 つの警告を持つ。`state-capture-composite-warning-note` は、`warnings` に置けない警告を `warningNote` の行に置く形の見本
- v3 の事例のうち、版の取り違えの 3 つは v4 の向きに替えた
  - `refuse-v3-schema-hello`・`refuse-v3-schema-capture`: v3 の封筒の要求を、v4 の Agent が v4 の封筒で拒む
  - `v3-codec-refuses-v4-hello.response.json`: v4 の `hello` を v3 の codec に渡した時の答え（v3 の封筒）
  - `hello-stage-3-in-v4-envelope`・`v3-envelope-refusal-read-as-version-mismatch`: 答えの読み手が `versionMismatch` と読む 2 つ

## 校正の文

校正の文（`calibration` の行・選びの `label` と `reason`・`inForce` の札と行・`pressRefusals` の新しい 11 個）は、C++ の共有の文の部品が作る文とバイトで同じ。開発用の画面に同じ役の文がある物（「校正をやり直す」・計算中の 2 行と段の名・中止を頼んだ後の文・「確定すると、前の校正へは今はボタンで戻せません（もう一度校正が要ります）。」・使えない結果とやめた後の文・書けなかった時の 2 文・結果の 1 行目と数の行と理由の行）は、画面の文。数を含む行（段の名と秒・結果の数・改訂の番号）は、見本の値で作った形。選べない理由 `choices[].reason` は、押せない理由の符号の断りの文と同じ（中止を頼んだ後の `abort` だけは、画面の文）。

## `index.json`

事例ごとに頼み・答え・`resultCode`・Agent の前提を持つ。v3 の `index.json` の項目に、次を足した（`v2Codec` は `v3Codec` に替わった）。

| 項目 | 意味 |
| --- | --- |
| `presses` | `hello` の押下の表（12 個。順も固定） |
| `pressNotAllowedCodes`・`pressCodes` | `PressNotAllowed` の `code` の一覧（26 個。`hello` の `pressRefusals` と同じ順）と、押下ごとに断れる `code`（文書の「判断順」の順）。見本は全部の `code` に 1 つ以上ある |
| `capturePurposes` | `state.capture.purpose` の値 |
| `calibrationPhases`・`calibrationChoiceActions`・`calibrationShots`・`calibrationDecisions` | `calibration.phase`・`choices[].action`・押下の `shot`・`decision` の値 |
| `outcomeVerdicts`・`unverifiedKinds`・`outcomeImageParts` | `outcome` の `verdict`・`unverifiedKind`・`images[].part` |
| `inForceMarks` | `inForce.mark` の値 |
| `calibrationRowKinds` | 校正の行の定めた `kind`（列挙ではない。知らない `kind` も受ける） |
| `photoTiltFigures` | 写真の傾きの `figure` の全部（`none`・`dot`・矢印 8 方向）。v3 の見本に無かった綴りも、この一覧と `state-live-tilt-*` が決める |
| `readerVerdicts` | 答えの読み手の判定（`versionMismatch`・`invalid`） |
| `limits` | v3 の限度に、校正の行・選び・画像の数と、断りの文・押下の数を足した物 |
| `preconditions` | v3 の前提に、校正の流れの前提（`calGuide` ほか）を足した物 |
| `v3Codec` | v3 の codec に v4 の頼みを渡した時の答え |

`case` の `kind` は `accept`（Agent が作る答え）・`refuse`（拒む答え）・`reader`（答えの読み手に渡す答え）。`reader` の事例は `"answerReader": true` と `readerVerdict` を持つ。

- `readerVerdict` が `versionMismatch` の事例: 最初の `hello` の答えが、v3 の封筒の `WpdDualProtocolRequired` か、v4 の封筒で `stage` が 4 でない `hello`
- `readerVerdict` が `invalid` の事例:
  - `v2-envelope-refusal-read-as-invalid`: 隣の版ではない封筒の拒否は、版違いと読まない
  - `invalid-*`: 検証 3・4・15〜26 を 1 か所ずつ壊した答え（25 は押下の答え `invalid-press-code-not-of-the-press`、3 は `invalid-capture-allowed-code-of-another-press`）。`violates` に壊した検証の番号がある。正しい答えを作る側（Agent）が作ってはならない物で、読み手は全部 `invalid` にする

64 KiB を超える頼みはファイルに置かず、`requestSynthesis` で `state.request.json` の末尾に空白を足して作る（v3 と同じ）。

## 校正の流れの見本

`state-cal-*` は、`state-live-ready` を土台に、校正の流れの段ごとに作った答え。`calibration.flowSerial` は段ごとに 1 つ進む作り物の札（481260 から）、`outcome.outcomeId` は結果ごとの作り物の札。

| 段・場面 | 見本 |
| --- | --- |
| `guide` | `state-cal-guide`・`-guide-hold`（止めがあり、撮影の選びを押せない）・`-guide-no-condition`（条件が無く、`inForce.sequence` が `null`）・`-guide-manual`（手で直した位置。`entryRows` に `handReset`） |
| `capturingMat`・`capturingDrawing` | `state-cal-capturing-mat-stopping-live`・`-capturing-mat`・`-capturing-drawing`（`capture.purpose` が `calibrationMat`・`calibrationDrawing`。校正の押下は全部 `captureRunning`） |
| `awaitingDrawing` | `state-cal-awaiting-drawing`（1/2 の後にライブが戻った形）・`-awaiting-drawing-live-stopped`（本体の上限でライブが止まった形。`StartLive` を受けられる） |
| `computing` | `state-cal-computing`・`-computing-abort-requested`（中止を頼んだ後は `abort` を押せない） |
| `result` | `state-cal-result-usable`・`-result-unchecked`・`-result-line-not-met`・`-result-unusable`（決めの選びが判定で変わる。`quit` だけ `safe`） |
| `committing`・`composing` | `state-cal-committing`・`-composing-decided`（決めた後の合成）・`-composing-m3`（期限か止めだけで、校正をせず合成する） |
| 終わった後の `idle` | `state-cal-idle-updated`・`-updated-unchecked`・`-quit`・`-aborted`・`-not-written`・`-mat-failed`（`choices` が空）・`-drawing-deadline`（`purpose` が `calibrationDrawing` の合成。ライブは止まったまま） |
| `inForce`・勧め | `state-cal-idle-in-force-line-not-met`・`-in-force-unknown`・`-in-force-not-calibrated`・`-idle-suggest`・`-idle-lifetime-short`。`unchecked` は `-updated-unchecked`、`checked` はそのほかの `idle` |
| 写真の傾きの図形 | `state-live-tilt-arrows-1`〜`4`（矢印 8 方向。時計回り）・`state-live-tilt-parallel-refused`（`parallel` の `dot` と `refused`） |

## 押下と断りの見本

- 受ける押下: `press-recal-open`・`-shoot-mat`・`-shoot-drawing`・`-abort`・`-decide-use`・`-decide-use-unchecked`・`-decide-retake`・`-decide-quit`・`-leave`（`seen…` の札は、前提の `state-cal-*` の札と同じ）
- `PressNotAllowed` の新しい 11 個の符号: `refuse-recal-*`（押下ごと）。`calibrating` は `refuse-capture-calibrating`・`refuse-start-live-calibrating`・`refuse-step-calibrating`・`refuse-return-calibrating`・`refuse-release-calibrating`・`refuse-approve-calibrating`。撮影の途中の `captureRunning` は `refuse-capture-running-recal-leave`・`refuse-recal-shoot-capture-running`・`refuse-recal-open-capture-running`
- 項目の誤り: `refuse-recal-*-unknown-field`・`-missing-*`・`-seen-flow-zero`・`-seen-flow-type`・`-unknown-shot`・`-unknown-decision`・`-outcome-zero`（表に無い `shot`・`decision` と 0 の札は `InvalidFieldType`。`-unknown-shot-bad-press-id` は `pressId` の形も誤りだが、表の中身の誤りが先に当たるので `InvalidFieldType`）
- `refuse-recal-shoot-condition-changed`・`-registration-changed`: 断った後、Agent はマットの組を捨てて流れを `guide` に戻す（文書の D9。見本の `state` は 1 回の答えなので、その戻りは Agent の試験が見る）

## 組になっている見本

- `press-recal-shoot-mat` の `seenFlowSerial` は `state-cal-guide` の `calibration.flowSerial`、`press-recal-shoot-drawing` は `state-cal-awaiting-drawing`、`press-recal-abort` は `state-cal-computing`、`press-recal-decide-*` の `seenFlowSerial` と `seenOutcomeId` は `state-cal-result-*` の値
- `refuse-recal-shoot-flow-changed`・`refuse-recal-leave-flow-changed`・`refuse-recal-decide-flow-changed` の札は、そのどの `state` の札でもない
- `refuse-press-reuse` は `press-capture` と同じ `pressId`（新しい `requestId`）。ほかの `pressId` は 1 つずつ別
