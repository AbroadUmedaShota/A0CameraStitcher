# WPD Dual Camera Agent v4 — 撮影用アプリのワンボタン校正の取り決め（案）

Status: 案。取り決めと見本（`tests/fixtures/wpd-camera-agent-v4/`）と、C++ と C# の codec（型・書き手・要求の読み手・答えの読み手）。どちらの codec も組み立てと試験の実行は未確認（※未検証）。Agent の校正の係と WPF の画面は、まだ無い。この文書と見本は、それらを別々に書く前に、受け渡しの形を 1 つに決めるために置く。`AGENTS.md` と `docs/DECISIONS.md` は変えていない（決まりは ADR-0048・ADR-0050。この文書はそれに従い、足さない）
Schema: `a0.camera-agent.wpd-dual.v4`（※案名。名前と marker は実装の変更で変えてよい。変えたら見本も同時に直す）
Issue: #351（ADR-0050 の段 4）· #434（ADR-0048）· 土台: `docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`

名前付きパイプに流す JSON の取り決めで、v3（両台撮影・止め・撮影の設定の承認・写真の傾き）に、撮影用アプリのワンボタン校正（マットの道だけ）を足す。足す物は、校正の流れの state（`calibration`）、校正の押下 5 つ、結果の目的の欄（`capture.purpose`）、有効な校正の印（`calibration.inForce`）、断る符号 11 個。封筒・値の形・要求の検査・拒否の符号の扱いは、断りのない所は v3（と、v3 が引く v2・v1）と同じ。読者は Agent の校正の係と、C++ の codec、WPF の client の型を別々に書く開発者で、v3 の文書を読んである前提で、差だけを書く。

## この文書の読み方

- v3 の文書と見本は変えない。v4 の見本は v3 の見本を v4 の封筒に写した物（全事例）に、校正の事例を足した物
- 「v3 で読み方が割れた所」の表（下）は、v3 の文書の同じ事柄の書き方より優先する。v3 の 2 つの codec の照合で食い違った事柄を、v4 では 1 つに決めてある。決めた理由は表に 1 行ずつ書いた
- 「client の検証」の番号は v3 の 1〜14 を引き継ぎ、校正で変わる物は「14 までの直し」に、足す物は 15 から書く
- 名前の対応（C++・C#・JSON）: JSON の語は小文字始まりの camelCase（`awaitingDrawing`）、C++ の enum と C# の enum の値は同じ綴りを大文字始まり（`AwaitingDrawing`）にする。押下の名前は JSON と C++ と C# で同じ（`RecalibrationShoot`）。型の名前は `WpdAgentV4…`（C++）・`WpdV4…`（C#）（※案名。v3 と同じ付け方）

## v3 との関係

- v1・v2・v3 の文書・見本・codec・Agent は変えない。v4 は新しい schema で、見本は `tests/fixtures/wpd-camera-agent-v4/` に置く
- v4 の Agent は v3 の封筒の要求を `WpdDualProtocolRequired`（v4 の封筒。見本 `refuse-v3-schema-hello`・`refuse-v3-schema-capture`）で拒む。v3 の codec は v4 の頼みを v3 の封筒の `WpdDualProtocolRequired` で拒む（見本 `v3-codec-refuses-v4-hello.response.json`）。線の上で v3 と v4 を読み合う事はしない
- 段 4 の Agent が `hello` で `stage` に `4` を返すのは、撮影用アプリでワンボタン校正を有効にする変更が main に入った後だけ（それまでは v4 を知らない）。段が 4 でない限り、校正の押下は送れない（WPF 側の門。この文書の外）
- `hello` に入れるのは、プロセスが動いている間に変わらない物だけ（v3 と同じ。2 回目の `hello` が 1 つでも違えば、client は Agent を信用しない）

### 答えの読み手の判定と、版違い

答えの読み手（client の codec）は、どの答えにも次の 3 つのどれかを返す。

| 判定 | 意味 | client の動き |
| --- | --- | --- |
| `valid` | この文書の検査に全部通った | 使う |
| `invalid` | 検査に 1 つでも通らない（封筒・項目の過不足・型・値・検証 1〜26） | 不正な答え。Agent を信用しない扱いにして、新しい操作を送らない。ライブを止められなくなるのを避けるため、受け入れた `hello` の後に限り、`hello`・`state`・`StopLive` だけは送ってよい（v3 の client と同じ）。`hello` を受け入れる前は何も送らない |
| `versionMismatch` | v4 の Agent ではない（版が合わない） | Agent を信用しない扱いにはしない。何も送らない（`hello` を受け入れる前にしか起きない）。「版が合わない」と出す |

`versionMismatch` になるのは、**最初の `hello` の答えが次の 2 つのどちらかの時だけ**（閉じた集合）。ほかの答えは全部 `invalid`。

1. v3 の封筒（`schemaVersion` が v3、`simulation` が `false`、`marker` が `WpdDual`、`requestId` が頼みと同じ、`success` が `false`）の `WpdDualProtocolRequired` で、`payload` が `detail` 1 項目だけで、その文が v3 の固定文（`the request is not the WPD dual v3 protocol for this host`）。見本 `v3-envelope-refusal-read-as-version-mismatch`
2. v4 の封筒の成功の `hello`（`resultCode` が `AgentHello`）で、`payload.stage` が整数で 4 でないもの。`stage` 以外の項目は読まない（別の段の表は、その段の規則でしか読めないため）。見本 `hello-stage-3-in-v4-envelope`

v2・v1 の封筒の拒否、`stage` が整数でない `hello`、`hello` 以外の操作への版違いの答え、2 回目以降の `hello` の版違いは、すべて `invalid`（見本 `v2-envelope-refusal-read-as-invalid`）。理由: 組み立てで Agent と WPF が結ばれるので、版が食い違うのは直前の段との取り違えだけ。それ以外は、知らない相手の答えとして信用しない側に倒す。

## v3 で読み方が割れた所を 1 つに決めた表

v3 の C++ の codec と C# の codec を照合した時に食い違った所と、v4 で新しく必要になった同種の所。v4 の codec・Agent・WPF の型は、この表のとおりに書く。

| # | 事柄 | v4 の決め | 理由 |
| --- | --- | --- | --- |
| D1 | 「ライブが動いている」 | 3 つの述語に分ける（下の「ライブの述語」）。押下ごとにどれを使うか表で固定 | v3 は C++ が「全カメラが `live`」、C# が「`starting`・`live`・`stopping` のどれかが 1 台でもある」で、「自動に戻す」の可否が割れた |
| D2 | 文の欄で camera の alias を禁じる範囲 | 許す欄を閉じた一覧で決める（下の「文の決まり」）。一覧に無い欄は、新しい欄も含めて禁じる。alias の字句は「`CAM-`（大文字小文字を区別しない）の直後に英字 1 文字」を、語の境目を見ずに文のどこにあっても当てる | v3 は禁じる欄の組が C++ と C# で違った。許す欄の一覧なら、足した欄が黙って別の扱いにならない |
| D3 | 測りの数（`gate.maxPx`・`gate.linePx`・`tolerance.px`）の字句と比べ方 | 字句は `0` か `[1-9][0-9]{0,8}`、続けて任意で `.` と 1〜6 桁の数字。符号・指数・先頭の余分な 0 は不可。比べは十進の値で行い、2 進の浮動小数の比べにしない。書く時は小数 1 桁以上を必ず付け、末尾の 0 は 1 桁を残して落とす（`1.0`・`0.4`・`0.123456`） | v3 は C++ が十進の字句、C# が `double` で始まり、指数の有無が割れた。範囲内では十進の比べと `double` の比べは同じ答えになるが、字句は 1 つに決める |
| D4 | 見本に無い値の綴り | 列挙する欄の値は全部 `index.json` の一覧にあり、見本に無い値は無い（下の「値の閉じた表」）。写真の傾きの `figure` は時計回りの 8 方向、`state` と `figure` の組も表で固定する。`lastResort`・`tolerance.source` の字種も固定する | v3 は矢印 8 方向のうち 4 つ・`parallel`・`refused` が見本に無く、両 codec が推測で綴りを置いた |
| D5 | 初回の `hello` の版違いと、不正な答えの分類 | 上の「答えの読み手の判定と、版違い」 | v3 は C# が「封筒の `schemaVersion`・`marker`・`simulation` が違う物全部」を版違いに寄せ、C++ は 2 つの事例だけだった |
| D6 | 構造の欄の形（`runId`・`sha256`・札・整数） | 下の「構造の欄の形」で固定。`runId` は `run-` + 1〜13 桁 + `-` + 1〜10 桁、`sha256` は読む時は大小どちらの 16 進も受け・書く時は小文字、整数は先頭 0・符号・小数・指数なし | v3 は `runId` の桁の上限（20 桁と 13／10 桁）、`sha256` の大文字で割れた |
| D7 | 行の並びの件数・並びの検査 | 行の並び（`rows` など）は全部 16 行まで。件数の上限は下の「限度」。止めの並び順は書き手（Agent）だけが守り、読み手は並び順で拒まない | v3 は C++ が行の並びごとに 16、C# が合成の行だけに上限で割れた |
| D8 | 断る順（複数の理由に当たる時） | 順は押下ごとに下で固定する（※仮）。順で決まるのは Agent が返す `code` だけで、読み手（client）は順を検査しない。読み手が見るのは「`code` がその押下の表にある」事だけ | v3 は `ReleaseCameraHold` の順が文書に無く、両 codec の試験が別の順を仮定した |
| D9 | 断った押下が状態を変えるか | 変えない。ただし 2 つの符号（`conditionChanged`・`registrationChanged`）で `RecalibrationShoot` を断る時は、断ったのと同じ 1 手の中で、持っているマットの組を捨てて流れを `guide` に戻す（`flowSerial` が進む）。`pressId` は v3 と同じく、形が正しく新しければ断っても覚える | 校正の元の条件か登録が変わった組を、持ったまま次の撮影を待たない（fail closed） |
| D10 | 要求の検査の順（新しい欄の値の誤り） | 下の「要求の検査」。表に無い `shot`・`decision` と範囲の外の札は、型の誤りと同じ段（順 9）で `InvalidFieldType` にし、`pressId` の形の誤り（`InvalidPressId`。順 10）より先に見る | v3 は範囲の外（札の 0）を `InvalidFieldType` にしたが、表に無い文字列と `pressId` の誤りが重なる時の順を決めていなかった |

### ライブの述語（D1）

カメラの `state` は `stopped`・`starting`・`live`・`stopping`・`failed`（v1）。

| 述語 | 定義 | 使う所 |
| --- | --- | --- |
| `allLive` | 登録した全部のカメラが `live` | 「ライブが動いている」と書いた所すべて。`StepPosition`・`CapturePair`・`ReturnToAutomatic`・`RecalibrationOpen`・`RecalibrationShoot` が `liveNotRunning` で断られる条件は「`allLive` でない」 |
| `allStopped` | 登録した全部のカメラが `stopped`（かつ v1 の `StartLive` の判断が許す） | `StartLive` が許される条件（`liveRunning` で断られる条件は「`allStopped` でない」）。`ReleaseCameraHold` が許される条件（`liveRunning` で断られる条件は「`allStopped` でない」。v3 の Agent の `SessionsClosed` と同じ） |
| `anyActive` | どれかのカメラが `starting`・`live`・`failed`（v1 の `StopLive` の許しと同じ） | `StopLive` が許される条件（`liveNotRunning` で断られる条件は「`anyActive` でない」） |

`stopping` のカメラが混じる間は、3 つのどれにも当たらない事がある（`StartLive` も `StopLive` も許されない）。v1 の決めのままで、v4 は変えない。

## 操作

| 操作 | v3 からの差 |
| --- | --- |
| `hello` | `stage` が 4。押下の表が 12 になり、断りの文の表（`pressRefusals`）が 26 符号になる |
| `state` | `calibration` が増える。`capture` に `purpose` が増える。`presses` が 12 件になる。`capture.result` の規則が 3 つ変わる（下） |
| `press` | 校正の 5 つの押下（`RecalibrationOpen`・`RecalibrationShoot`・`RecalibrationAbort`・`RecalibrationDecide`・`RecalibrationLeave`）が増える |
| `frame`・`compositeFrame` | 変更なし（封筒の版だけ v4） |

画像はパイプで運ばない（v3 と同じ）。校正の結果の画像（見本の合成と継ぎ目の切り出し）は Agent が決まりの置き場に書き、`state` は `runId` と、画像ごとの SHA-256 と大きさだけを渡す。パスは載せない。

## `hello`

```json
{
  "stage": 4,
  "cameras": ["CAM-A", "CAM-B"],
  "presses": ["StartLive", "StopLive", "StepPosition", "CapturePair", "ReturnToAutomatic", "ReleaseCameraHold", "ApproveCaptureSettings", "RecalibrationOpen", "RecalibrationShoot", "RecalibrationAbort", "RecalibrationDecide", "RecalibrationLeave"],
  "stepPosition": { "…": "v3 と同じ" },
  "pressRefusals": [{ "code": "liveNotRunning", "text": "ライブは動いていません" }, "…（26 件）"]
}
```

- `presses` は上の 12 個をこの順に固定する
- `pressRefusals` は、`PressNotAllowed` の `code` の全部（26 個。下の表の順）に、C++ の文を 1 つずつ、同じ順で持つ。WPF は断りの `code` でこの表を引いて文をそのまま出す。符号から文を作らない。文は「文の決まり」に従い、alias を書かない

## 押下

押下の表は `hello` が持つ（順も固定）。押下ごとに `payload` の項目の組が決まり、足りない・余分な項目は `UnexpectedField`、型が違えば `InvalidFieldType`。v3 の 7 つは項目の組も意味も v3 のまま（断る符号の表と、校正の間の扱いが変わる。下）。

| 押下 | 項目（この順） | 意味 |
| --- | --- | --- |
| `RecalibrationOpen` | `press`・`pressId` | 校正の流れを始める（`idle` から `guide` へ）。校正の撮影はまだしない |
| `RecalibrationShoot` | `press`・`pressId`・`shot`・`seenFlowSerial` | `shot` は `mat`（マットだけの 1/2）か `drawing`（図面を置いた 2/2）。`guide` では `mat`、`awaitingDrawing` では `drawing` だけを受ける。受けると両台撮影を始める（`capture.purpose` が `calibrationMat` か `calibrationDrawing`） |
| `RecalibrationAbort` | `press`・`pressId`・`seenFlowSerial` | 計算（`computing`）を止める頼み。止めるのは今の段の終わりで、すぐには止まらない |
| `RecalibrationDecide` | `press`・`pressId`・`decision`・`seenFlowSerial`・`seenOutcomeId` | `result` で人が決める。`decision` は `use`（この校正を使う）・`useUnchecked`（未確認のまま使う）・`retake`（撮り直す）・`quit`（やめる。前の校正のまま）。条件の新しい改訂を書くのは `use` と `useUnchecked` を受けた時だけ |
| `RecalibrationLeave` | `press`・`pressId`・`seenFlowSerial` | `guide`・`awaitingDrawing` で校正をやめる（`idle` へ。何も書かず、持っているマットの組を捨てる） |

値の形:

| 名前 | 形 |
| --- | --- |
| `shot` | `mat`・`drawing` のどれか。大文字小文字を区別する |
| `decision` | `use`・`useUnchecked`・`retake`・`quit` のどれか。この順。大文字小文字を区別する |
| `seenFlowSerial`・`seenOutcomeId` | 1 から 2,147,483,647 までの整数。0 と範囲の外と整数でない値は `InvalidFieldType`。codec が見るのは型と範囲だけで、今の値との一致は Agent の係が見る |

- 値が表に無い `shot`・`decision`（`mat`・`drawing`、4 つの決めの外の文字列）も `InvalidFieldType`。符号を足さない（理由: 拒否の符号の表を v3 と同じ 21 個のままにし、2 つの codec の拒否の表を変えない。`seenHoldSerial` の範囲の外を `InvalidFieldType` にした v3 の扱いに合わせる）
- 受けた押下の答えは `PressAccepted` で、頼みの項目をそのまま返す。受けなかった時は `PressNotAllowed`（`code` つき）
- 校正の 5 つの押下は、人が撮影用アプリのボタンから送る物だけ。担当は、UI の自動操作・合成した窓メッセージ・スクリプトでこれらを押さない（`AGENTS.md` の ADR-0050 の項。この文書の外の決まり）。カメラ無しの試験だけが合成した入力を送る
- 5 つとも、v3 の「制御の表」（1,024 件。※仮の値）に `pressId` を入れる。満杯の時は `PressIdTableFull`（`StopLive` だけは v3 のとおり断らず次の判断へ進む）。断った押下の `pressId` も、形が正しく新しければ覚える

## 要求の検査

v2 の順 0〜12（v3 が引き継いだ順）のままで、新しい押下は次のとおり当てる。最初に当たった物で答える（D10）。

| 順 | 条件 | `resultCode` |
| --- | --- | --- |
| 7〜8 | `payload` に `press` が無い・型が違う・表の 12 個に無い | `UnexpectedField`・`InvalidFieldType`・`UnknownPress` |
| 9 | `payload` の項目の組が、その押下の組と違う（足りない・余分） | `UnexpectedField` |
| 9 | 項目の型・範囲・表の中身が違う: `pressId` が文字列でない、`seenFlowSerial`・`seenOutcomeId`（と v3 の `seen…`）が 1〜2,147,483,647 の整数でない、`shot`・`decision` が文字列でない、または表に無い | `InvalidFieldType` |
| 10 | 値の形: `pressId` が 32 桁の小文字の 16 進でない（すべて 0 も不可） | `InvalidPressId` |
| 10 | `StepPosition` だけ: `cameraAlias`・`direction`・`size` | v3 のとおり（`UnknownCameraAlias`・`UnknownDirection`・`UnknownStepSize`） |
| 11 | 押下の印の表・押下の判断 | `PressAlreadySeen`・`PressIdTableFull`・`PressNotAllowed`（押下の判断は 1 つの関数だけが持つ。v3 と同じ） |

`shot` が表に無く `pressId` の形も違う頼みは `InvalidFieldType`（見本 `refuse-recal-shoot-unknown-shot-bad-press-id`）。

## `PressNotAllowed` の `code`

v3 の 15 個に 11 個を足して 26 個。順は次のとおりで、`hello` の `pressRefusals` と `index.json` の `pressNotAllowedCodes` がこの順を使う。

| # | `code` | いつ |
| --- | --- | --- |
| 1〜15 | v3 の 15 個 | `liveNotRunning`・`liveRunning`・`captureRunning`・`seenSerialChanged`・`compositeNotReady`・`cameraHold`・`holdRecordUnreadable`・`settingsWriteHold`・`settingsMismatch`・`settingsSerialChanged`・`noSettingsToApprove`・`holdChanged`・`holdNotFound`・`holdMoveFailed`・`noManualPosition`（意味は v3 のまま。ただし「ライブが動いている」は上の D1） |
| 16 | `calibrating` | 校正の流れの途中で、その押下が校正の一部ではない（下の「校正の間の押下」） |
| 17 | `busy` | `RecalibrationOpen` で、流れが `idle` でない |
| 18 | `flowChanged` | `seenFlowSerial` が今の `calibration.flowSerial` と違う |
| 19 | `shotNotOffered` | `RecalibrationShoot` の `shot` が、今の段で出ていない（`mat` は `guide` だけ、`drawing` は `awaitingDrawing` だけ） |
| 20 | `outcomeChanged` | `seenOutcomeId` が今の結果の `outcomeId` と違う、または結果が無い |
| 21 | `decisionNotOffered` | `decision` が今の `choices` に出ていない（例: 判定が `usable` の時の `useUnchecked`） |
| 22 | `notComputing` | `RecalibrationAbort` で、止められる計算が無い（計算中でない、または中止をもう頼んだ） |
| 23 | `noCondition` | `RecalibrationShoot` で、校正の元の条件（v3 の条件）が無い、または読めない |
| 24 | `conditionChanged` | `RecalibrationShoot`（`drawing`）で、マットの組を撮った時の条件が今と違う（条件の SHA-256） |
| 25 | `registrationChanged` | `RecalibrationShoot`（`drawing`）で、マットの組を撮った時のカメラの登録（登録の地図の SHA-256）が今と違う |
| 26 | `lifetimeShort` | `RecalibrationOpen`・`RecalibrationShoot` で、Agent の動かせる時間の残りが、校正の撮影 2 回・見本・決めた後の合成を終えるのに足りない |

押下ごとに断る `code` は次のとおり。送った押下の表に無い `code` を持つ答えは、読み手が不正な答えにする（v3 と同じ）。

| 押下 | 断る `code`（※仮の判断順で並べた） |
| --- | --- |
| `StartLive` | `captureRunning`・`calibrating`・`liveRunning` |
| `StopLive` | `liveNotRunning` |
| `StepPosition` | `captureRunning`・`calibrating`・`liveNotRunning` |
| `CapturePair` | `captureRunning`・`calibrating`・`holdRecordUnreadable`・`cameraHold`・`liveNotRunning`・`compositeNotReady`・`settingsWriteHold`・`seenSerialChanged` |
| `ReturnToAutomatic` | `captureRunning`・`calibrating`・`liveNotRunning`・`noManualPosition` |
| `ReleaseCameraHold` | `captureRunning`・`calibrating`・`liveRunning`・`holdRecordUnreadable`・`holdNotFound`・`holdChanged`・`holdMoveFailed` |
| `ApproveCaptureSettings` | `captureRunning`・`calibrating`・`settingsSerialChanged`・`noSettingsToApprove`・`settingsMismatch` |
| `RecalibrationOpen` | `captureRunning`・`busy`・`liveNotRunning`・`compositeNotReady`・`lifetimeShort` |
| `RecalibrationShoot` | `captureRunning`・`flowChanged`・`shotNotOffered`・`holdRecordUnreadable`・`cameraHold`・`liveNotRunning`・`noCondition`・`compositeNotReady`・`settingsWriteHold`・`lifetimeShort`・`conditionChanged`・`registrationChanged` |
| `RecalibrationAbort` | `captureRunning`・`flowChanged`・`notComputing` |
| `RecalibrationDecide` | `captureRunning`・`flowChanged`・`outcomeChanged`・`decisionNotOffered` |
| `RecalibrationLeave` | `captureRunning`・`flowChanged` |

- 決めの根拠: `captureRunning` を常に先頭にするのは、v3 の「撮影の途中は `StopLive` 以外の押下を全部 `captureRunning` で断る」（検証 13）をそのまま校正の押下にも広げるため。`calibrating` をその次にするのは、校正の流れが開いている間は、ほかの条件を言う前に「今は校正の途中」と言う方が、次の動き（校正をやめるか終える）が分かるため
- 撮影の設定（承認の有無・2 台で違う事）は、`RecalibrationShoot` の押下では断らない。v3 の `CapturePair` と同じに、撮影の前の確かめの中で Agent が読み、承認が無い・2 台で違う時はシャッターを 1 つも送らずに撮影を終える（下の「校正の撮影が終わる時」）。v3 に無い符号を足さないため
- 「撮影の途中」は、`capture.status` が `stoppingLive`・`capturing`・`composing` のどれか

### 校正の間の押下（`calibrating` の範囲）

`calibration.phase` が `idle` でない間は、次のとおり。

| 押下 | `guide`・`awaitingDrawing` | `capturingMat`・`capturingDrawing`・`composing` | `computing`・`result`・`committing` |
| --- | --- | --- | --- |
| `StartLive` | v3 の規則で受ける（ライブが止まっている時だけ許される） | `captureRunning` | `calibrating` |
| `StopLive` | v3 の規則（`anyActive` の時だけ許される） | v3 の規則（まだ送っていないシャッターを止める頼み） | v3 の規則（この間ライブは止まっているので `liveNotRunning`） |
| `StepPosition`・`CapturePair`・`ReturnToAutomatic`・`ReleaseCameraHold`・`ApproveCaptureSettings` | `calibrating` | `captureRunning` | `calibrating` |

- `guide` と `awaitingDrawing` で `StartLive` を受けるのは、本体の上限でライブが止まった時に、人が「ライブを始める」で戻せるようにするため。マットの組は残る
- 校正の途中で止めを解く時は、先に「やめる」（`RecalibrationLeave`）を押して準備の画面へ戻る。止めの文はこの順を言う

## `state` に足す欄

`state` の `payload` は、v3 の 10 項目（`cameras`・`presses`・`composite`・`placement`・`level`・`stepPosition`・`capture`・`holds`・`holdsReadable`・`settings`）に `calibration` を足した 11 項目。書き手はこの順で出す。読み手は項目の順に依らない。

- `presses` は `hello` の 12 個と同じ順の 12 件。`reason` は v3 と同じく文の欄で、符号を入れない（許す時は空、断る時は空でない文）
- `capture.allowed`（`CapturePair` の可否）は、`presses[]` の `CapturePair` の行と同じ。断る時の `code` は `CapturePair` の表にある物。校正の流れが `idle` でなく、撮影の途中でもない時は `calibrating`

### `capture.purpose`

`capture` は `status`・`purpose`・`rows`・`allowed`・`result` の 5 項目（この順）。`purpose` は、その `capture` が見せている撮影が何のための物か。

| 値 | いつ |
| --- | --- |
| `none` | `status` が `none` の時だけ |
| `pair` | 人が `CapturePair` を押した撮影（v3 の撮影） |
| `calibrationMat` | `RecalibrationShoot`（`mat`）の撮影 |
| `calibrationDrawing` | `RecalibrationShoot`（`drawing`）の撮影。両台の原画像が確かめられ、期限か止めだけが立って校正をせずに合成した結果も、この値のまま |
| `calibrationDecided` | 人が `use`・`useUnchecked`・`quit`・`retake` のいずれかで決めた後に、図面の組を、その時に有効な条件で合成した結果 |

- `status` が `stoppingLive`・`capturing` の間は `purpose` が `pair`・`calibrationMat`・`calibrationDrawing` のどれか。`composing` の間は `pair`・`calibrationDrawing`・`calibrationDecided`。`ended` の時は `pair`・`calibrationMat`・`calibrationDrawing`・`calibrationDecided`
- 校正の撮影が**成功した**（`cameraSide` が `complete` で止めが立たず、校正の元の組として使える）時、`capture` は `status` が `none`・`purpose` が `none`・`result` が `null` に戻る。成功した 1/2 と 2/2 の結果は `capture.result` に出さない（校正の画面が持つ）。前の撮影の `ended` は、校正の撮影を受けた時に消える
- 校正の撮影が成功しなかった時は、`status` が `ended` になる（下の「校正の撮影が終わる時」）

### `capture.result` の規則の直し

v3 の規則のうち、次の 3 つを v4 では直す。

1. `retake` は必ず入る（v3）→ 「`purpose` が `calibrationMat` か `calibrationDrawing` で `kind` が `none` の結果だけ、`choices` は空（`[]`）にする。校正の失敗は校正の画面が言い、準備の画面へ戻る選びは出さない」。WPF が結果の画面（撮り直す・出力する）を出すのは `choices` が空でない時だけ。`purpose` で出す・出さないを決めない
2. 「`calibrate` は `kind` が `originalsOnly` の時だけ」（v3）は変えない。選ぶと設置・校正の頁へ移る（「校正は開発用の画面で行ってください」という v3 の文は、v4 の結果の行から消す）
3. 結果の `rows` の合成の行は v3 の「結果の行」の順（`result`・`registration`・`tolerance`・`warningNote`。`gate`・`correction` の行は無い）のままで、そのあとに校正に関わる行の `kind` が増える。`calibration`（校正の流れが言う一言。例: 校正はしなかった事）・`calibrationMark`（未確認の校正が有効な間に作った合成である事。下の `inForce` の `mark` が `unchecked`・`lineNotMet`・`unknown` の時に、合成を作る時の `mark` で 1 行置く）。行の `kind` は列挙ではない（v2 と同じ。英字 1〜32 文字）。`calibrationMark` は `kind` が `composite` の結果にだけ置き、`purpose` が `pair` の撮影（押した時の `mark` で固める）にも、校正の流れの合成にも置く。Agent は同じ合成を、その撮影の記録（記録の置き場の run の `state` に 1 件。状態 `ComposedOnUncheckedCalibration` と `mark` の綴り）とログにも残す。開発用の画面の両台撮影・決めた後の合成と同じ判定と文。パイプの形は変えない

#### 結果の警告と帯の行（v3 の今の決めに合わせる）

- 結果の `warnings` の符号は v3 と同じ 25 個（記録の 24 個と `capture-deadline`）。並びと上限は `index.json` の `warningCodes` と `limits.maxWarnings`（25）が決める。同じ符号は 1 つの結果に 2 度出さない
- `seam-displacement`・`seam-unmeasurable`・`gate-not-run` が `warnings` に置けない時は、同じ文を結果の行 `warningNote`（最大 3 行）に置く（v3 の「結果の行」と同じ。見本 `state-capture-composite-warning-note`）
- 帯（`composite.rows`）には、v2 の行の表の `placementNote` と、押下の結果を言う `handNotice`（「自動に戻す」を受けた後の文ほか。v3 の文書の「位置」の節）が入りうる（`position` の次。位置に出来事があった間だけ。見本 `state-capture-kept-by-hand`・`state-capture-corrected`）。行の `kind` は列挙ではなく、同じ `kind` は 1 つだけ（v2・v3 のとおり）
- 位置の出どころ `after-capture`（`placement.source`）は v3 のとおり `state` に出る

### 校正の撮影が終わる時

`RecalibrationShoot` の撮影は、v3 の両台撮影と同じ道（撮影の gate・止め・記録の入口・撮影の設定の確かめ・1 つの 180 秒）を通る（`AGENTS.md` の ADR-0050 の項 (d)）。撮った時に合成・写真からの直し・傾きの測りはしない。

| 撮影の終わり方 | `capture` | 校正の流れ | ライブ |
| --- | --- | --- | --- |
| 成功（`cameraSide` が `complete`、止めなし）の 1/2 | `none` | `awaitingDrawing` | Agent が 1 回始める（始める前にログに 1 行。始めた後の失敗は繰り返さない） |
| 成功の 2/2 | `none` | `computing`（見本の計算。ライブは止めたまま） | 戻さない |
| 失敗（原画像が両台とも確かめられなかった）の 1/2・2/2、撮影の前の確かめ（設定・止め）で止まった 1/2・2/2 | `ended`・`kind` が `none`・`choices` が `[]`・`cameraSide` は `notSent`・`deadline`・`failed`・`uncertain` のどれか。`purpose` は撮影の目的 | `idle`（マットの組を捨てる。`rows` に「校正用の撮影ができませんでした」の一言） | 戻さない |
| 2/2 の両台の原画像が確かめられていて、立ったのが期限か止めだけ | `composing` → `ended`・`kind` が `composite`・`purpose` が `calibrationDrawing`。`warnings`・`choices` は v3 の合成の結果の規則（期限なら `capture-deadline` の警告、`output` は必ず入る） | `composing`（校正は計算しない。行に「校正はしませんでした」）→ `idle` | 戻さない。人が `StartLive` を押す |

- 1/2 で原画像が確かめられても期限か止めだけが立った時は、合成しない（図面の無い組は出力の対象ではない）。上の表の「失敗」の行と同じに扱う
- 校正の元の組（マットの組）のメモリの札（`runId`・原画像の SHA-256・撮った時の条件と登録の地図の SHA-256）は、`state` に出さない

## `calibration`

```json
"calibration": {
  "phase": "idle",
  "flowSerial": 481259,
  "entryRows": [{ "kind": "text", "text": "…" }],
  "rows": [],
  "busy": false,
  "choices": [{ "action": "open", "label": "校正をやり直す", "enabled": true, "reason": "", "safe": false }],
  "outcome": null,
  "inForce": { "sequence": 3, "mark": "checked", "chip": "", "rows": [] },
  "suggest": null
}
```

| 欄 | 型・値 |
| --- | --- |
| `phase` | `idle`・`guide`・`capturingMat`・`awaitingDrawing`・`capturingDrawing`・`computing`・`result`・`committing`・`composing` のどれか（この 9 個） |
| `flowSerial` | 1〜2,147,483,647 の整数。Agent を起動するたびに乱数から始め、段が変わるたびに 1 進む（2,147,483,647 の次は 1）。ライブの動きや `state` を読むだけでは進まない。意味を持たない札で、機器の識別子ではない |
| `entryRows` | 設置・校正の頁の説明の行。1〜16 行。どの段でも出す |
| `rows` | アクションゾーンの行。0〜16 行。`idle` では、前に終わった校正の一言（0 行以上）。`idle` 以外では 1 行以上 |
| `busy` | 進みの帯（割合のない物）を出すか。`capturingMat`・`capturingDrawing`・`computing`・`committing`・`composing` の時だけ真 |
| `choices` | 押せる物。0〜4 件。段ごとの組は下 |
| `outcome` | `result`・`committing` の時だけ値がある。ほかは `null` |
| `inForce` | 今有効な校正の印（下） |
| `suggest` | 勧めの行。`idle` の時だけ値がありうる（`null` か `{"rows": […]}`。行は 1〜16 行） |

行（`entryRows`・`rows`・`suggest.rows`・`inForce.rows`）は `{kind, text}` の 2 項目。`kind` は英字 1〜32 文字で、列挙ではない（知らない `kind` の行は `text` と同じに出す）。`text` は空にできない文。決めた `kind`: `head`（見出しの一言）・`text`（説明）・`warning`（注意）・`refusal`（できない理由と直し方）・`number`（数）・`progress`（進み）・`handReset`（手で直した位置が消える事）・`notice`（前に終わった校正の一言）・`mark`（`inForce` の行）。**同じ `kind` の行を複数置いてよい**（`composite.rows` の「同じ `kind` は 1 つだけ」と違う）。

### 段ごとの組

`choices` は次の組と順に固定する。`action` は `open`・`shootMat`・`shootDrawing`・`abort`・`use`・`useUnchecked`・`retake`・`quit`・`leave`（この 9 個）。`label` は空でない文。`enabled` が偽の時だけ `reason` が空でない文。`safe` が真になれるのは `quit` だけ。

| `phase` | `choices`（この順） | `busy` | `outcome` | `capture.status` | カメラ |
| --- | --- | --- | --- | --- | --- |
| `idle` | `open` | 偽 | `null` | どれでも | どれでも |
| `guide` | `shootMat`・`leave` | 偽 | `null` | `none`・`ended` | どれでも |
| `capturingMat` | なし | 真 | `null` | `stoppingLive`・`capturing`（`purpose` は `calibrationMat`） | どれでも |
| `awaitingDrawing` | `shootDrawing`・`leave` | 偽 | `null` | `none` | どれでも |
| `capturingDrawing` | なし | 真 | `null` | `stoppingLive`・`capturing`（`purpose` は `calibrationDrawing`） | どれでも |
| `computing` | `abort` | 真 | `null` | `none` | 全部 `stopped` |
| `result` | `outcome.verdict` が `usable` なら `use`・`retake`・`quit`、`usableUnverified` なら `useUnchecked`・`retake`・`quit`、`unusable` なら `retake`・`quit` | 偽 | あり | `none` | 全部 `stopped` |
| `committing` | なし | 真 | あり | `none` | 全部 `stopped` |
| `composing` | なし | 真 | `null` | `composing`（`purpose` は `calibrationDecided` か `calibrationDrawing`） | 全部 `stopped` |

- `enabled` が偽になれるのは `open`・`shootMat`・`shootDrawing`・`abort` だけ（`abort` は中止をもう頼んだ時）。`leave`・`use`・`useUnchecked`・`retake`・`quit` は、出ている間は常に `enabled` が真
- `choices` と `presses[]` の対応（検証 17）: `RecalibrationOpen` の行の `allowed` は `open` の `enabled`、`RecalibrationShoot` は `shootMat`・`shootDrawing` のどちらかが `enabled`、`RecalibrationAbort` は `abort` の `enabled`、`RecalibrationDecide` は決めの選び（`use` ほか 4 つのどれか）が出ている事、`RecalibrationLeave` は `leave` が出ている事。出ていない時は、その押下の行は `allowed` が偽
- `capture.status` が撮影の途中（`stoppingLive`・`capturing`・`composing`）の間は、校正の 5 つの押下の行は全部 `allowed` が偽で、`StopLive` 以外の v3 の 6 つの押下の行も全部 `allowed` が偽（検証 13 と同じ）

### 流れの動き

- `idle` → `guide`: `RecalibrationOpen`。流れは条件が無い・止めが立っている時も開く。その時は `shootMat` が `enabled` 偽で、`reason` が理由と先に「やめる」を押す事を言う
- `guide` → `capturingMat`: `RecalibrationShoot`（`mat`）→ 撮影が成功なら `awaitingDrawing`、成功しなければ `idle`（上の表）
- `awaitingDrawing` → `capturingDrawing`: `RecalibrationShoot`（`drawing`）→ 成功なら `computing`、期限か止めだけなら `composing`（校正はしない）→ `idle`、ほかの失敗は `idle`
- `computing` → `result`: 計算が終わった時（使えない結果も `result` に入る）。計算は Agent の別の thread で走り、パイプの答えは計算の間も返る
- `computing` → `idle`: `RecalibrationAbort` を受けた後、今の段が終わった時。何も書かない。ライブを 1 回戻す
- `result` → `committing`（`use`・`useUnchecked`）→ `composing` → `idle`: 条件の新しい改訂を書き（書けなかった時も続ける。`idle` の `rows` に理由）、条件を読み直し、図面の組を有効な条件で合成して `capture.result` に載せ、ライブを 1 回戻す
- `result` → `composing`（`quit`）→ `idle`: 書かずに、前の条件で図面の組を合成して載せ、ライブを 1 回戻す
- `result` → `guide`（`retake`）: マットの組と結果を捨て、ライブを 1 回戻す。図面は合成しない
- `guide`・`awaitingDrawing` → `idle`: `RecalibrationLeave`。ライブは動かしたまま。マットの組を捨てる
- `awaitingDrawing` → `guide`: `RecalibrationShoot`（`drawing`）を `conditionChanged`・`registrationChanged` で断る時（D9）。または Agent が、マットの組の条件か登録が変わった事に気づいた時
- 段が変わるたびに `flowSerial` が 1 進む。`outcomeId` は `computing` から `result` に入るたびに新しい値（乱数から始め、入るたびに 1 進む。2,147,483,647 の次は 1）

### ライブを戻す時（校正の間）

| 場面 | ライブ |
| --- | --- |
| 1/2 の撮影が成功（`complete`・止めなし） | Agent が 1 回始める（`awaitingDrawing` に入る前） |
| 2/2 の撮影の後、計算の間、結果を見ている間、書いている間 | 戻さない（ライブは止まったまま。この間 `StartLive` は断る） |
| 決めた後（`use`・`useUnchecked`・`quit`・`retake`）、または計算を中止した後 | 合成が終わった後に 1 回始める（`retake`・中止は、すぐ 1 回） |
| 失敗した撮影、期限か止めだけで校正をしなかった 2/2 | 戻さない。人が `StartLive` を押す |

- 戻す回数は 1 回で、失敗しても繰り返さない（v3 と同じ）。本体の上限でライブが止まった時は、人が `StartLive` を押す
- `retake` を「決めた後」に数える読みは ※要確認（決まりの文は「決めた後か中止した後の 1 回」。`retake` は `decision` の 1 つなので決めの後に数えた）

### `outcome`

```json
"outcome": {
  "outcomeId": 733140,
  "verdict": "usable",
  "unverifiedKind": "none",
  "runId": "run-222-2",
  "images": [{ "part": "sample", "sha256": "<64 桁の 16 進>", "bytes": 644 }, { "part": "seamCrops", "sha256": "<64 桁の 16 進>", "bytes": 644 }],
  "seamColumns": { "newPx": 16, "previousPx": 17 }
}
```

| 欄 | 内容 |
| --- | --- |
| `outcomeId` | 1〜2,147,483,647 の整数。結果ごとの札（意味を持たない） |
| `verdict` | `usable`・`usableUnverified`・`unusable`（job の区分と同じ綴り） |
| `unverifiedKind` | `none`・`unchecked`・`lineNotMet`。`usableUnverified` の時だけ `unchecked` か `lineNotMet`、ほかは `none`（記録の綴りは `line-not-met`。パイプの綴りは camelCase） |
| `runId` | 2/2 の撮影の実行の ID（D6 の形）。WPF は置き方の決まりで画像のパスを作る |
| `images` | `{part, sha256, bytes}`。`part` は `sample`（見本の合成）・`seamCrops`（継ぎ目の切り出し）。0〜2 件で、同じ `part` を 2 度出さない。`sha256` と `bytes`（1〜2,147,483,647）は WPF が開く前に確かめる |
| `seamColumns` | `{newPx, previousPx}`。見本の画素の列（0 以上の整数）。`previousPx` は前の校正の列で、無ければ `null`。`images` に `sample` がある時だけ値があり、無ければ `seamColumns` が `null`。WPF は線を引くだけ |

- `verdict` が `usable`・`usableUnverified` なら `images` に `sample` がある（`seamColumns` に値がある）。`unusable` では `sample` が無くてもよい
- 校正の画像の置き場（Agent が書き、撮影用アプリが `runId` と画像の `part` から組み立てて開く。パスはパイプに載せない）: 撮影した組（2/2）の run の中の、次の 2 つ。拡張子は書いたとおりで、読む側は `part` で選ぶ

  | `part` | 置き場（run の下） | 内容 |
  | --- | --- | --- |
  | `sample` | `recalibration\review\uncalibrated-review.jpg` | 見本の合成（JPEG） |
  | `seamCrops` | `recalibration\seam-crops.png` | 継ぎ目の切り出し（PNG） |

  run の置き場は `operator-wpd\pairs\<runId>\`（撮影用アプリの記録の置き場の下）。2 つの名前は校正の job が書く名前（見本の合成の書き手の `uncalibrated-review.jpg` と job の芯の `seam-crops.png`）と同じで、置き場が変わる時は、この表と、Agent の書き手・撮影用アプリの読み手を同時に直す。`images[]` の `sha256` と `bytes` は、この 2 つのファイルのバイトのもの
- 結果の行（判定・理由と直し方・数・「確定すると、前の校正へはボタンで戻せません」）は `calibration.rows` に出す。数だけを別の欄で運ばない（文は C++ が作る）。`runId`・`sha256` は WPF がログにも技術情報の窓にも出さない

### `inForce`

```json
"inForce": { "sequence": 4, "mark": "unchecked", "chip": "未確認の校正", "rows": [{ "kind": "mark", "text": "いまの校正は、確かめられないまま使っています" }] }
```

| 欄 | 内容 |
| --- | --- |
| `sequence` | 今有効な条件の改訂の番号（1〜999,999）。有効な v3 の改訂が無い（条件が無い・読めない・まだ読んでいない）時は `null` |
| `mark` | `checked`（確かめた校正）・`unchecked`（確かめられないまま使った）・`lineNotMet`（継ぎ目が線に届かないまま使った）・`unknown`（確かめの記録が見つからない・読めない）・`notCalibrated`（ワンボタン校正で作った profile の改訂が無い。条件が無い時も含む） |
| `chip` | 題の札の文。`mark` が `unchecked`・`lineNotMet`・`unknown` の時だけ空でなく、ほかは `""` |
| `rows` | 設置・校正の頁に出す説明の行。`chip` が空でない時だけ 1 行（`kind` は `mark`）、ほかは 0 行 |

- WPF は `mark` で札を決めず、`chip` が空でない時だけ出す。`mark` は記録と試験のための符号で、知らない値は不正な答え
- 窓と Agent は同じ読み手で `mark` を決める（ADR-0048 の「撮影用アプリで使う時」の 3）。印が無い・読めない時は `unknown`（未確認の側に倒す）
- `sequence` が `null` なら `mark` は `notCalibrated`。`placement.source` が `none` なら `sequence` は `null`
- 校正の直後の水準器は前の値のまま（校正の組で傾きを測らないため）。その事を `entryRows` と結果の行で言う（文は C++）。パイプの欄は変わらない

## 文の決まり

v3 の文の禁止の型（制御文字・パス・識別子・時刻 `\d{1,2}:\d{2}`・月日が 1 桁の日付・`serial` の字・32 桁以上の 16 進の連なり・実行 ID の形 `run-<数字>-<数字>`）を、v4 の全部の文の欄に当てる。文の欄は 512 バイト（UTF-8）まで。

**alias を書いてよい文の欄（閉じた一覧）**: `cameras[].failureText` と、止めの文 4 種（`holds[].rows`・`holds[].resultRows`・`holds[].action`・`holds[].confirm` の 3 つの文）だけ。それ以外の文の欄は全部 alias を書かない。校正の文（`calibration` の全部の文・`capture.result` の校正の行・`pressRefusals` の新しい 11 個）も書かない（理由: 校正の文は、押す物の名前でなく、段と数を言う）。

- alias の字句: `CAM-`（C・A・M は大文字小文字を区別しない）の直後に ASCII の英字 1 文字。語の境目は見ない。文のどこにあっても当てる
- 文の欄: v3 の一覧（`rows`・`resultRows`・`action`・`confirm`・`warnings[].text`・`photoTilt.text`・`presses[].reason`・`capture.allowed.reason`・`pressRefusals[].text`・`level[].position`・`level[].text`・`stepPosition` の文・`settings.rows`・`settings.action`・`settings.confirm`）に、`calibration.entryRows[].text`・`calibration.rows[].text`・`calibration.choices[].label`・`calibration.choices[].reason`・`calibration.inForce.chip`・`calibration.inForce.rows[].text`・`calibration.suggest.rows[].text` を足す
- 構造の欄の例外は v3 のとおり 2 つ（`runId`・`sha256`）。`calibration.outcome.runId`・`calibration.outcome.images[].sha256` も同じ構造の欄で、文の欄に入れない。`flowSerial`・`outcomeId` は意味を持たない札で、機器の識別子ではない
- 画面に出す文は C++ が作り、WPF は受けた文をそのまま出して、作り直さない（ADR-0050 決定 2）。文の言い回しはこの文書では決めない。校正の文は C++ の共有の文の部品（`recalibration_text.hpp`）が作り、見本の文はその部品の文とバイトで同じにそろえてある（開発用の画面に同じ役の文がある物は、画面の文）。数や改訂の番号を含む文は、見本の値で部品の関数が作る形

### null になりうる欄（閉じた一覧）

v3 から引き継ぐ物: `cameras[].frameAgeMs`・`holds[].alias`・`holds[].cause`・`capture.result`・`result.record.gate`・`result.record.tolerance`・`result.record.gate.maxPx`・`result.seamColumn`・`result.images[].cameraAlias`。v4 で足す物: `calibration.outcome`・`calibration.suggest`・`calibration.outcome.seamColumns`・`calibration.outcome.seamColumns.previousPx`・`calibration.inForce.sequence`。ここに無い欄は `null` を受けない（答えは `invalid`、要求は `InvalidFieldType`）。

### 構造の欄の形（D6）

| 欄 | 形 |
| --- | --- |
| 整数 | `0` か `[1-9][0-9]*`。符号・小数点・指数・先頭の余分な 0 なし。特に書いてなければ 0 以上 2,147,483,647 以下 |
| `runId` | `run-[0-9]{1,13}-[0-9]{1,10}` |
| `sha256` | 読む時は大小どちらの 16 進でも 64 文字、書く時は小文字。文の欄には出さない |
| `holdSerial`・`settingsSerial`・`flowSerial`・`outcomeId` | 1〜2,147,483,647 の整数（`settingsSerial` は未読の時だけ 0） |
| `placement.serial` | 0 以上の整数（`source` が `none` なら 0） |
| `inForce.sequence` | 1〜999,999 の整数か `null` |

## 値の閉じた表（D4）

v3 から引き継ぐ列挙は v3 の `index.json` のとおり。v4 で決めた表:

| 列挙 | 値（この順） |
| --- | --- |
| `capture.purpose` | `none`・`pair`・`calibrationMat`・`calibrationDrawing`・`calibrationDecided` |
| `calibration.phase` | `idle`・`guide`・`capturingMat`・`awaitingDrawing`・`capturingDrawing`・`computing`・`result`・`committing`・`composing` |
| `choices[].action` | `open`・`shootMat`・`shootDrawing`・`abort`・`use`・`useUnchecked`・`retake`・`quit`・`leave` |
| `outcome.verdict` | `usable`・`usableUnverified`・`unusable` |
| `outcome.unverifiedKind` | `none`・`unchecked`・`lineNotMet` |
| `outcome.images[].part` | `sample`・`seamCrops` |
| `inForce.mark` | `checked`・`unchecked`・`lineNotMet`・`unknown`・`notCalibrated` |
| `photoTilt.state` | `parallel`・`tilted`・`beyond`・`none`・`refused` |
| `photoTilt.figure` | `none`・`dot`・`arrowUp`・`arrowUpRight`・`arrowRight`・`arrowDownRight`・`arrowDown`・`arrowDownLeft`・`arrowLeft`・`arrowUpLeft`（矢印は上から時計回り。レンズが傾いている側を、そのカメラの映像の上下左右で指す） |
| `readerVerdict`（見本の `answerReader` の事例） | `versionMismatch`・`invalid` |

`photoTilt` の `state` と `figure` の組（v3 の検査 12 を閉じる）: `parallel` は `dot`、`tilted` と `beyond` は矢印 8 方向のどれか、`none` と `refused` は `none`。`text` は `none` なら空、それ以外は 1〜2 行。`old` が真なのは `none` 以外だけ。`refused` の文は、測れなかった理由と次の動き（撮影し直す）を言う。

そのほかの字種: `record.lastResort` は空か `[a-z0-9-]{1,64}`、`record.tolerance.source` は `[A-Za-z-]{1,32}`。

## 限度

v3 の限度に次を足す。どの行の並びも 16 行まで（D7）。

| 項目 | 限度 |
| --- | --- |
| `calibration.entryRows`・`rows`・`suggest.rows`・`inForce.rows` | 各 16 行まで（`entryRows` は 1 行以上） |
| `calibration.choices` | 4 件まで |
| `calibration.outcome.images` | 2 件まで |
| `pressRefusals` | 26 件 |
| `presses`（`hello`・`state`） | 12 件 |
| 制御の表・手の刻みの表 | v3 と同じ（1,024 件・65,536 件。※仮の値） |
| 要求・応答の大きさ・深さ | v3 と同じ（64 KiB・1 MiB・深さ 32） |

## client の検証

client は応答を受けたら、封筒と `payload` の項目の過不足に加えて、v3 の 1〜14（下の直しを当てた形）と 15〜26 を確かめ、1 つでも合わなければ `invalid` として扱う。順は検査の結果に影響しない。

### 14 までの直し

- 検証 3: `capture.allowed` の `code` は 26 個のうち `CapturePair` の表にある物
- 検証 4: 撮影の途中でない時、校正の流れが `idle` でなければ `CapturePair` は不可で `capture.allowed.code` は `calibrating`（止めが並んでいても、`holdsReadable` が偽でも、この符号が先）。`idle` なら v3 のとおり（止めが 1 つでもあれば `cameraHold`、`holdsReadable` が偽なら `holdRecordUnreadable`）。撮影の途中は `captureRunning`。`holdsReadable` が偽の時に `holds` が空である事は、校正の流れの段に関わらず見る（v3 の検証 4・5 のとおり。見本 `invalid-cal-holds-listed-unreadable`）
- 検証 6: `choices` の規則に、「`purpose` が `calibrationMat`・`calibrationDrawing` で `kind` が `none` の結果は `choices` が空」を足す。それ以外は v3 のとおり（`retake` は必ず入る）
- 検証 9: `status` が `ended` ⇔ `result` が `null` でない（変わらない）。`purpose` は `status` が `none` の時だけ `none`（検証 20）
- 検証 10: `ReturnToAutomatic` が許されるのは、`source` が `manual` で、`allLive` で、撮影の途中でなく、校正の流れが `idle` の時だけ
- 検証 13: 撮影の途中は、`StopLive` 以外の押下の行（校正の 5 つを含む 11 個）が全部 `allowed` 偽

### 15〜26

15. `hello`: `stage` が 4。`presses` が 12 個で固定の順。`pressRefusals` が 26 件で、`code` が表の順に 1 度ずつあり、文は文の決まりに従う（alias なし）
16. `calibration`: 項目が 9 つ（`phase`・`flowSerial`・`entryRows`・`rows`・`busy`・`choices`・`outcome`・`inForce`・`suggest`）で、値が表の範囲。`phase` と `choices`・`busy`・`outcome`・`capture.status`・カメラの組が「段ごとの組」の表のとおり
17. `choices` と `presses[]`: 上の対応。`enabled` が偽 ⇔ `reason` が空でない。`safe` は `quit` 以外が真なら不正（`quit` が偽でも読み手は拒まない。Agent は `quit` を真で出す）。`presses[]` の校正の 5 つの行の `reason` は、許す時は空・断る時は空でない
18. 校正の間の押下（`calibrating` の範囲の表）: `phase` が `idle` でない時、`StepPosition`・`CapturePair`・`ReturnToAutomatic`・`ReleaseCameraHold`・`ApproveCaptureSettings` の行は `allowed` 偽。`StartLive` の行は、`phase` が `guide`・`awaitingDrawing` 以外では `allowed` 偽
19. `outcome`: `outcome` があるのは `phase` が `result`・`committing` の時だけ。`verdict` と `unverifiedKind` の組（`usableUnverified` ⇔ `unchecked` か `lineNotMet`。両方向を見る。`usable`・`unusable` で `none` 以外、`usableUnverified` で `none` は不正）。`images` の `part` が重ならない。`seamColumns` に値がある ⇔ `images` に `sample` がある。`verdict` が `unusable` でない時は `sample` がある。`runId` と `sha256` の形は D6
20. `capture.purpose`: `status` が `none` ⇔ `purpose` が `none`。`status` ごとに取れる `purpose` は「`capture.purpose`」の節の表のとおり。`phase` が `capturingMat` なら `purpose` は `calibrationMat`、`capturingDrawing` なら `calibrationDrawing`、`composing` なら `calibrationDecided` か `calibrationDrawing`。`ended` が残っている間の `purpose` と `phase` の組は検査しない（`ended` は次の撮影まで続くため）。結果の `kind` と `purpose` の組は、検証 26 の `choices` の規則のほかは見ない（`purpose` が `calibrationMat` で `kind` が `none` でない結果も、読み手は不正にしない。書き手は作らない）
21. `inForce`: `mark` が表の値。`chip` が空でない ⇔ `mark` が `unchecked`・`lineNotMet`・`unknown`。`rows` は `chip` が空でない時だけ 1 行。`sequence` が `null` なら `mark` は `notCalibrated`（この 1 方向だけ。`sequence` が値を持つまま `mark` が `notCalibrated` なのは不正にしない）。`placement.source` が `none` なら `sequence` は `null`
22. `suggest` が `null` でないのは `phase` が `idle` の時だけ
23. `flowSerial`・`outcomeId` が 1〜2,147,483,647。`seenFlowSerial`・`seenOutcomeId` の 0 は `InvalidFieldType`（要求の側）
24. 文: 上の「文の決まり」。alias を書いてよい欄以外に alias があれば不正。校正の文に時刻・日付・パス・実行 ID・32 桁以上の 16 進があれば不正。`label`・`reason`・`text`・`chip` は 512 バイトまで
25. `PressNotAllowed` の `code`: 送った押下の表にある物（26 個のうち）。校正の 5 つの押下の `code` も同じ検査
26. `result` の規則 1・3（直し）: `purpose` が `calibrationMat`・`calibrationDrawing` で `kind` が `none` の結果は `choices` が `[]`。`rows` の `kind` は英字 1〜32 文字

読み手が見ない物（Agent の試験が見る）:

- 断る順（D8）と、止めの並び順（D7）
- ライブの動き。結果の `cameraSide` と止めの有無から、ライブが戻ったかを確かめない。「`complete` で止めが無ければ戻り、ほかは戻らない」（1/2 の後）と、校正の間の戻し方の表は、Agent の試験が、撮影が終わった直後の `state` の移りで見る
- `flowSerial` が段が変わるたびに 1 進む事。1 回の `state` の答えの中では確かめられない
- 結果の行に「未確認の校正で合成しました」が入る事（`mark` が `unchecked` などの間に作った合成）。合成を作った時の `mark` は後の `state` では変わっている

## 見本

`tests/fixtures/wpd-camera-agent-v4/`（JSON と README）。README と `index.json` が一覧。v3 の見本の全事例を v4 の封筒に写した物（`state` は `calibration` と `capture.purpose` を足した物）と、校正の事例:

- `state-cal-*`: 校正の流れの各段（案内・止めのある案内・条件が無い案内・手で直した位置の案内・撮影中 2 種・図面待ち・図面待ちでライブが止まった形・計算中・中止を頼んだ後・結果 4 種・書いている間・合成の間 2 種）と、終わった後（更新した・未確認のまま更新した・やめた・中止した・撮影に失敗した・期限で校正をしなかった・書けなかった）
- `inForce` の 5 つの `mark`、勧め（`suggest`）、写真の傾きの図形 10 種
- 押下の事例 9 つ（`press-recal-*`）、断る事例（11 個の新しい符号と、校正の間に断られる v3 の押下）、項目の誤りの事例
- 答えの読み手の事例（`answerReader`）: 版違い 2 つと、不正な答え。壊した見本（`invalid-*`）は、検証 3・4・15〜26 のうち状態の欄と、押下の答えの `code` で壊せる物を 1 か所ずつ壊した物で、`violates` に検証の番号を持つ（3 は `invalid-capture-allowed-code-of-another-press`、25 は `invalid-press-code-not-of-the-press`）

## 決めていない所・※要確認

- 校正の文の言い回し（見本の文は案）。`calibrating`・`busy` ほかの `pressRefusals` の文
- `retake` の後にライブを 1 回戻す事（`FR-LV-002` の「決めた後か中止した後の 1 回」を `retake` にも当てた）
- 2/2 で期限か止めだけが立って校正をしなかった後は、ライブを自動で戻さず、人が `StartLive` を押す（決まりの文は 2/2 の後にライブを戻さないと言うだけで、この場面を名指していない）
- 校正の撮影の前の確かめ（撮影の設定・止め）で止まった時は、v3 の両台撮影と同じにライブが止まったままになる（`StartLive` を人が押す）。校正の設計の初めの案は「ライブはそのまま」だった
- `lifetimeShort` の符号の名前。Agent の動かせる時間の残りの決め方（この文書の外）
- 校正の 5 つの押下の `pressId` を制御の表に入れる件数（1,024 件。※仮の値）
- `flowSerial`・`outcomeId` を乱数から始める事と、段ごとに 1 進む事
- `outcome.images[].bytes` の上限（2,147,483,647）は v3 の `images[].bytes` と同じ。実際の画像の大きさの上限は決めていない

## この schema に無い物

前の校正へ戻す押下（最初の版は無し。ADR-0048）、1 組の道（開発用プレビューに残る）、レンズの校正、条件の最初の 1 枚の作成、許容を選ぶ画面、4 台（2×2）の校正、ライブの映像からの位置の推定、AF・設定の書き込み、画像そのものの受け渡し、撮影用アプリの設定ファイルの書き込み。校正は許容（警告の線）を動かさない。
