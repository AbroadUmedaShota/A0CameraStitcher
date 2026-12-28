# WPD Dual Camera Agent v3 — 撮影用アプリの両台撮影・撮影を止める記録・撮影の設定の承認の取り決め（案）

Status: 案。取り決めと見本だけ（`tests/fixtures/wpd-camera-agent-v3/`）。C++ と C# の codec も、Agent の撮影の係も、WPF の画面も、まだ無い（※未検証）。この文書と見本は、それらを書く前に形を決めるために置く。`AGENTS.md` と `docs/DECISIONS.md` は変えていない
Schema: `a0.camera-agent.wpd-dual.v3`（※案名。名前と marker は実装の変更で変えてよい。変えたら見本も同時に直す）
Issue: #351（ADR-0050 の段 3）· 土台: `docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V2.md`

名前付きパイプに流す JSON の取り決めで、v2 に、撮影（`CapturePair`）とその結果、撮影を止める記録（止め）の表示と解き方、撮影の設定の承認、水準器の写真の傾きの印、ピント合わせ、ライブの映像からの［自動調整］（`AutoAdjust`）、任意のカメラの設定（`cameraSettings`・`CameraSettings`）と、任意のワンボタン校正（`calibration`・`Recalibration`）を足す。封筒・値の形・要求の検査・拒否の符号の扱いは、断りのない所は v2 と同じ。読者は Agent と WPF の client を実装する開発者で、v2 の文書を読んである前提で、差だけを書く。

## v2 との関係

- v1・v2 の文書・見本・codec・Agent は変えない。v3 は新しい schema で、見本は `tests/fixtures/wpd-camera-agent-v3/` に置く
- v3 の Agent は v2 の封筒を拒む（`WpdDualProtocolRequired`。見本 `refuse-v2-schema-hello`・`refuse-v2-schema-capture`）。v2 の codec は v3 の頼みを v2 の封筒の `WpdDualProtocolRequired` で拒む（見本 `v2-codec-refuses-v3-hello.response.json`）
- v3 の client は、最初に v3 の `hello` を送る。次のどちらの答えも「版が合わない」と読み、v3 の Agent ではないとして使わない（Agent を信用しない扱いにはしない。見本は `index.json` の `answerReader` の事例）
  - v2 の封筒の `WpdDualProtocolRequired`（`v2-envelope-refusal-read-as-version-mismatch`）
  - 答えの `stage` が 3 でない `hello`（v3 の封筒でも。`hello-stage-2-in-v3-envelope`）
- `hello` には、プロセスが動いている間に変わらない物だけを入れる（`stage`・カメラの alias・押下の表・手の刻みの表・断りの文の表）。止めや撮影の設定のように変わる物は `state` に置く。2 回目の `hello` が 1 つでも違えば、client は Agent を信用しない（v2 と同じ）
- 段 3 の Agent が `hello` で `stage` に `3` を返すのは、段 3 を開く変更が main に入った後だけ（それまでは v3 を知らない）

## 操作

| 操作 | v2 からの差 |
| --- | --- |
| `hello` | `stage` が 3。押下の表が 11 個になり、断りの文の表（`pressRefusals`）が付く |
| `state` | `capture`・`holds`・`holdsReadable`・`settings`・`focus` が増える。`placement.source` に `after-capture`・`auto-start`・`auto-button` が増える。`level[]` の各要素に `photoTilt` が増える |
| `press` | `CapturePair`・`ReturnToAutomatic`・`ReleaseCameraHold`・`ApproveCaptureSettings`・`AutoFocus`・`FocusNear`・`FocusFar`・`AutoAdjust` が増える（任意の `PrepareRecordingDestination`・`CameraSettings`・`Recalibration`・`MoveAfArea` は表の外。下の「記録先の準備」「カメラの設定」「校正」「AF 枠の移動」。`CaptureOne` も表の外。下の「片台の撮影」。`MoveAfAreaJoined` も表の外。下の「つないだ映像の AF 枠」（ダブルクリックの 2 回目の `FocusAfterJoinedMove` は #456 で取り除いた）。`AdjustResult` も表の外。下の「結果の画面の手直し」。`DismissResult` も表の外。下の「結果の画面の間のライブ」） |
| `frame` | 封筒の版は v3。画像の項目は v2 と同じ |
| `compositeFrame` | 合成ライブ画像に、その画像の継ぎ目の列 `seamColumn` を追加 |
| `recordingDestinationPreparation` | v3 で増えた任意の操作。組み込んだ Agent だけが受ける（下の「記録先の準備」） |
| `cameraSettings` | v3 で増えた任意の操作。設定の書き込みを組み込んだ Agent だけが受ける（下の「カメラの設定」） |
| `seamView` | v3 で増えた任意の操作。最後に保存した合成の継ぎ目の窓の中身を持つ Agent だけが受ける（下の「原寸で継ぎ目を見る」） |
| `afArea` | v3 で増えた任意の操作。AF 枠の移動を組み込んだ Agent だけが受ける（下の「AF 枠の移動」）。持たない Agent は `UnsupportedOperation` |
| `calibration` | v3 で増えた任意の操作。校正を組み込んだ Agent だけが受ける（下の「校正」） |
| `oneCameraCapture` | v3 で増えた任意の操作。片台の撮影を組み込んだ Agent だけが受ける（下の「片台の撮影」）。持たない Agent は `UnsupportedOperation` |
| `afAreaJoined` | v3 で増えた任意の操作。つないだ映像の AF 枠を組み込んだ Agent だけが受ける（下の「つないだ映像の AF 枠」）。持たない Agent は `UnsupportedOperation` |
| `afAreaMarks` | v3 で増えた任意の操作。AF 枠の移動を組み込んだ Agent が一緒に持つ（下の「枠の色と、カメラごとの合焦の印」）。持たない Agent は `UnsupportedOperation` |
| `resultAdjust` | v3 で増えた任意の操作。結果の画面の手直しを持つ Agent だけが受ける（下の「結果の画面の手直し」）。持たない Agent は `UnsupportedOperation` |
| `resultPreview` | v3 で増えた任意の操作（#446。書いて組み立ては通った。試験は一部が未了、実機は※要確認）。結果の画面の手直しの下見を持つ Agent だけが受ける（下の「結果の画面の手直しの下見」）。持たない Agent は `UnsupportedOperation` |
| `readSendsEnded` | v3 で増えた任意の操作（#451。実装済み。試験と実機の状態は下の「撮影の画面の Agent の終わりと閉じ方」の状態の行）。答えは `{ "ended": bool }`、結果の印は `SendsEnded`。Agent が「どのカメラにももう何も送らない」状態かを答える。持つ Agent だけが受ける（下の「撮影の画面の Agent の終わりと閉じ方」）。持たない Agent は `UnsupportedOperation` |
| `compositeOverlap` | v3 で増えた任意の操作（#454。書いた。組み立てと試験は※未検証）。表示中のつないだライブの映像のうち、左右のカメラの両方が写っている列を行ごとに返す。答えの印は `CompositeOverlap`。持つ Agent だけが受ける（下の「#454 つないだ映像の重なりの範囲」）。持たない Agent は `UnsupportedOperation` |
| `resultOriginals` | v3 で増えた任意の操作（#458。書いた。組み立てと試験は※未実行）。表示中の結果に、保存済みの元の画像をそのまま出力してよいか、どの画像か、ボタンの名前とその下の文を返す。答えの印は `ResultOriginals`。選択肢（`choices`）には足さない。持つ Agent だけが受ける（下の「#458 結果の元の画像」）。持たない Agent は `UnsupportedOperation` |

画像はパイプで運ばない。結果の画像（合成と原画像）は Agent が決まりの置き場に書き、`state` はその `runId` と、画像ごとの SHA-256 と大きさだけを渡す。パスは載せない。WPF は `runId` から置き場のパスを自分の決まりで作り、SHA-256 と大きさで確かめてから開く。例外は `resultPreview` の切り抜き（下見の JPEG 1 枚）で、これは保存しない画像なので置き場が無く、答えに載せて運ぶ（`frame`・`compositeFrame` と同じ base64 の欄）。

## `compositeFrame`

成功時の `payload` は `frameNumber`、`placementSerial`、`width`、`height`、`seamColumn`、`frameBytes`、`frameBase64` の7項目。`seamColumn` は同じ答えの JPEG を描いた計画の継ぎ目の列で、左端を 0 とする整数。`0 ≤ seamColumn < width` を満たす。位置を更新中に以前の画像を返す場合も、その画像を描いた時の列を返す。撮影結果の `seamColumn` は撮影した合成画像上の列で、単位となる画像が異なる。

## `hello`

```json
{
  "stage": 3,
  "cameras": ["CAM-A", "CAM-B"],
  "presses": ["StartLive", "StopLive", "StepPosition", "CapturePair", "ReturnToAutomatic", "ReleaseCameraHold", "ApproveCaptureSettings", "AutoFocus", "FocusNear", "FocusFar", "AutoAdjust"],
  "stepPosition": { "cameras": ["CAM-B"], "directions": ["left", "right", "up", "down", "rotateCcw", "rotateCw"], "sizes": [{ "size": "fine", "text": "4 px・0.05°" }, { "size": "coarse", "text": "12 px・0.2°" }, { "size": "pixel", "text": "1 px・0.05°" }] },
  "pressRefusals": [{ "code": "liveNotRunning", "text": "ライブは動いていません" }, "…"]
}
```

`pressRefusals` は、`PressNotAllowed` の `code`（下）の全部に、C++ の文を 1 つずつ、`index.json` の `pressNotAllowedCodes` と同じ順で持つ。WPF は断りの `code` でこの表を引き、見つけた文をそのまま出す。符号から文を作らない。断りの理由は直前に変わる事があり（止めの札が変わった・記録を動かせなかった、など）`state` の `presses[].reason` では言えないので、プロセスの間に変わらない文を符号ごとに `hello` に置く。

## 押下

押下の表は `hello` が持つ（順も固定）: `StartLive`・`StopLive`・`StepPosition`・`CapturePair`・`ReturnToAutomatic`・`ReleaseCameraHold`・`ApproveCaptureSettings`・`AutoFocus`・`FocusNear`・`FocusFar`・`AutoAdjust`。押下を足す時は表の後ろに足し、前の押下の順と番号は変えない（`AutoAdjust` は 11 番目）。押下ごとに `payload` の項目の組が決まり、足りない・余分な項目は `UnexpectedField`、型が違えば `InvalidFieldType`。

| 押下 | 項目（この順） | 意味 |
| --- | --- | --- |
| `StartLive`・`StopLive` | `press`・`pressId` | v2 のまま（前のセッションの手の確かめと合成のレーンが終わるまで `StartLive` を許さない事も、v2 の押下の項のとおり。準備・設定の画面・止めの解除・校正の「カメラが閉じた」は 1 段目の判断のままで、この待ちでは変わらない。× で閉じる時は、待ちが終わるまで閉じるのが延びる）。`StopLive` は撮影の途中でも受ける（下） |
| `StepPosition` | `press`・`pressId`・`cameraAlias`・`direction`・`size`・`seenSerial` | v2 のまま |
| `CapturePair` | `press`・`pressId`・`seenSerial` | 両台を撮る。`seenSerial` は押した時に画面に出ていた C の `placementSerial`。今の serial と**等しい時だけ**受ける（見た位置で撮る）。合成の条件が無い・読めなくて C の絵が無い時は、絵の番号が無いので、`state.placement.serial`（`source` が `none` なら 0）を送る。撮る前にライブは Agent が止める（ライブを開いたまま撮る処理を組み込んだ Agent では、開いたまま撮り、撮った後に止める。借りられない時は、撮る前に止める。#426）。撮った後にライブを戻す条件は「`capture`」の節 |
| `ReturnToAutomatic` | `press`・`pressId`・`seenSerial` | 手で直した位置をやめ、最初の手の刻みの前の位置に、ビットまで同じに戻す（その位置の出どころは `fixed-condition`・`auto-start`・`auto-button`・`after-capture` のどれか）。`seenSerial` の扱いは `StepPosition` と同じ（v2 の手の係の規則。古い絵に対する押下は、位置を変えずに受け、`handNotice` の行で言う）。`CapturePair` の「等しい時だけ」にはしない |
| `ReleaseCameraHold` | `press`・`pressId`・`seenHoldSerial` | 止めを解く。`seenHoldSerial` は `state.holds[]` のその止めの `holdSerial`。人がボタンを押した時だけ送る。止めの種類で押下を分けない（下の「止め」） |
| `ApproveCaptureSettings` | `press`・`pressId`・`seenSettingsSerial` | 読んだ撮影の設定を承認する。`seenSettingsSerial` は `state.settings.settingsSerial`（1 以上）。承認は人が押した時だけで、画面を自動操作する担当は押さない |
| `AutoFocus`・`FocusNear`・`FocusFar` | `press`・`pressId`・`cameraAlias` | 登録カメラ1台のライブ中にピントを合わせる。画面から値や命令番号は送らない。 |
| `AutoAdjust` | `press`・`pressId`・`seenSerial` | ［自動調整］。開発用の画面の［自動調整］と同じく、Agent がすでに受け取っているライブの映像から位置を 1 回合わせる（下の「自動調整」）。数・位置・刻み・待ち時間など、推定に渡る値の項目は無い。`seenSerial` の扱いは `StepPosition` と同じ（古い絵に対する押下は、位置を変えずに受け、`handNotice` の行で言う）。`CapturePair` の「等しい時だけ」にはしない |

フォーカス押下の受理は操作の完了を示さない。状態の `focus` は登録順に1台1行で、`alias`、`autoFocus`、`near`、`far`、`status`、`text` を持つ。操作3欄は各々対応する `press`、`allowed`、`reason` を持つ。許可時は理由が空で、拒否時は理由を表示する。全体の押下表は、その操作を許すカメラが1台以上ある時に許可。状態は `idle`・`running`・`completed`・`refused`・`uncertain`、文はカメラ側が返したものを表示する。完了が不明なら両台のライブを停止する。光学的な合焦は人が映像で確認する。

### ライブを開いたまま撮る処理を組み込んだ Agent と、組み込んでいない Agent（#426）

既定 OFF の `A0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE` を ON にした Agent だけが、ライブを開いたまま撮る。`A0_BUILD_WPD_CAMERA_AGENT` と `A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS` が ON でなければ、CMake が構成を止める。動いている間に切り替える手段は無い。押下の表と通信の形は、どちらの Agent も同じ。

- 組み込んでいない Agent（既定）: 今までどおり、ライブを全部止めて閉じてから撮る
- 組み込んだ Agent: ADR-0050 の「所有者の要件と決定」の 28 のとおり。両台撮影・片台撮影・校正の撮影のどれも同じ道を通る。撮った後はライブを必ず閉じる

### フォーカスを組み込んだ Agent と、組み込んでいない Agent

カメラへフォーカスを送る処理は、既定 OFF の `A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS` を ON にした Agent だけが持つ。通信の形（押下の表、`focus` の行、断りの符号）はどちらも同じ。

- 組み込んでいない Agent（既定）: カメラは今までの `wpd_product_live_camera.hpp` のまま。ライブ中で映像が新しい時、`focus` の 3 欄は「この版ではピント合わせを使えません」で偽、押下は `focusUnavailable`。カメラへは何も送らない
- 組み込んだ Agent: 開いて本人確認したカメラごとに、そのカメラの寿命の間だけ「順番」（turn）が 1 つある。押下はその順番の予約になり、送るのはそのカメラの映像の担当が、フレームとフレームの間に 1 回だけ

組み込んだ Agent が押下を受ける条件（`focus` の 3 欄もこれで決まる。セッションの排他の中で、予約の時にもう一度確かめる）:

| 条件 | 欄の理由（偽の時） |
| --- | --- |
| そのカメラの最後に読めたフレームが 2 秒未満 | 映像を待っています |
| そのカメラに予約・実行中の操作が無い（後ろに積まない） | 前の操作が終わるまで待ってください |
| そのカメラにフレームの転送の終わりを待つ押下が無い（転送中の押下は断らず、そのフレームの終わりを待つ予約として 1 件だけ受ける。下の「転送中の押下」） | 前の操作が終わるまで待ってください |
| この Agent がカメラ操作の lease を持っている（設定の書き込みは、開発用の窓でも、設定の書き込みを組み込んだ Agent でも、この lease の下でだけ動く） | 設定の書き込みの確認を待っています |
| ライブ開始前に読んだフォーカスの設定（0xD061）: AF-S なら 3 つとも、AF-F なら `AutoFocus` だけ | 本体・レンズのAF/MスイッチをAF側にしてください、微調整にはライブビューのAF-S設定が必要です、未対応のフォーカス設定です |

撮影中、記録先の準備中、ライブが止まっている時、設定の書き込みの記録が書き込みの途中を示す時は、セッションが先に断る（上の表の理由より前）。映像からの位置の推定が頼まれている・走っている間（下の「自動調整」）も、セッションが 3 欄を「前の操作が終わるまで待ってください」で偽にして断る。

撮影用アプリの 2 台の道の Ctrl+F（#444、ADR-0050 の「所有者の要件と決定」の 16）は、新しい押下を作らない。WPF が今ある `AutoFocus` の押下を、左のカメラ（CAM-A）→右のカメラ（CAM-B）の順に 1 回ずつ送るだけで、Agent はそれぞれを AF ボタンの押下と同じに判定し、答えと文も同じ。2 台目は、1 台目の答えの後の最初の `state` の読みで、1 秒以内（※仮定の値。1 台目のカメラの答えを受け取った時から数え、キーを押した時からではない。#456）で、`focus` の `AutoFocus` の欄が押せるままの時だけ送り、そうでない時は送らない（WPF の側の決め。Agent は知らない）。取り決め（押下の表・欄・符号）は変えない。

撮影用アプリの 2 台の道のカメラごとの AF のボタン［左AF］［右AF］（#455、ADR-0050 の「所有者の要件と決定」の 22）も、新しい押下を作らない。1 回押すと、WPF はそのカメラを名指しした今ある `AutoFocus` の押下を 1 回だけ送り、送り直さない（左は `state` の 1 台目の CAM-A、右は 2 台目の CAM-B）。Agent は AF ボタンの押下と同じに判定し、答えと文も同じ。ボタンが押せるかと押せない理由は、そのカメラの `focus` の `AutoFocus` の欄から取る（左は `focus` の 1 行目、右は 2 行目。画面は判定を作らない）。これで 2 台の道の AF の押下の入口は、Ctrl+F（2 台とも）と、このカメラごとのボタン（1 台だけ）の 2 つになる。取り決め（押下の表・欄・符号）と Agent の C++ は変えない。

1 回の押下でカメラに送る物（映像の担当がフレームの間に、この順で）:

1. DeviceReady（Busy の間は期限まで繰り返す）
2. フォーカスの設定 0xD061 を読み直す。許されない設定なら、ここで終わり、駆動は 0 回
3. 駆動を 1 回: `AutoFocus` は 0x90C1（引数なし）、`FocusNear`・`FocusFar` は 0x9204（UINT32 の方向 1 か 2、刻み 10 の 2 引数）。値は Agent の中で固定で、押下の項目から数は来ない。送る直前に、止め・期限・その順番の許可を確かめ、許可はここで使い切る
4. DeviceReady

期限は押下の時点から 10 秒（押下を受けた時に予約し、その時から数える。転送中の押下も同じ）。応答の戻らない呼び出しは 12 秒で中止を求め、両台を止める。再送・自動の実行・設定の書き込みはしない。

転送中の押下（断らずにそのフレームの後で送る点は開発用の画面に合わせた。0.3 秒で捨てる決まりと、期限を押下から数える点は製品だけで、送ってよい範囲は製品の方が狭い）: そのカメラのフレームの転送中に押された時は、押下を断らずに「このフレームの終わりを待つ予約」として 1 件だけ受け、答えはすぐ返す（受付の中で待たない）。待つ間もそのカメラは使用中と数え、撮影と記録先の準備は断り、2 度目の押下は断る。そのフレームの END が確かめられ、それが押下から 0.3 秒以内だった時だけ、直後のフレームの間に上の 1〜4 を 1 回行う。転送の失敗・ライブの停止・カメラの終了のどれかの時と、END を確かめたのが押下から 0.3 秒より後の時は予約を捨て、何も送らず（結果は「操作を取り消しました」）、次のフレームへは持ち越さない。期限の 10 秒は押下の時点から数える（上と同じ）。送る前の確かめ（DeviceReady・0xD061・送信口の照合）は変わらない。

結果（`focus[].status` と `text`。文は開発用の画面と同じ）:

| 起きた事 | `status` | 両台のライブ |
| --- | --- | --- |
| 駆動が受けられ、最後の DeviceReady も済んだ | `completed`（「AFコマンド完了（合焦は映像で確認）」など） | そのまま |
| カメラが断った（MTP の符号）、最後の DeviceReady が合焦できなかった（0xA002） | `refused`（符号を表示。成功にしない） | そのまま |
| 送る前に止め・期限で取り消した、設定が許されなかった | `refused` | そのまま |
| 駆動の前の DeviceReady が期限まで Busy、DeviceReady が誤りを返した、0xD061 が読めなかった（駆動は 0 回） | `refused`（「操作を取り消しました」） | そのまま（駆動を送っていないため。読みの失敗で転送が乱れた時は、送信口の照合が後の要求を断り、映像の失敗としてライブが止まる） |
| 駆動の後で、答えが「したかどうか」を言わない、通信が例外で切れた、最後の DeviceReady が読めなかった | `uncertain`（「結果が分からないため両方のライブを停止しました」） | 両台とも止める（共通の止めの旗）。そのカメラは失敗になり、順番は捨てる。自動で再開しない。そのカメラの `focus` の行は、両台が止まった後も `uncertain` とこの文を返し続ける（止まりを確かめる `StopLive` か、次のライブの開始まで）。3 欄は「ライブが停止しています」で偽 |

ライブの停止・カメラの切り替え・Agent の終了では、その順番を捨てる。新しいライブは新しいカメラと新しい順番で始まり、前の予約は残らない。フォーカスの操作が残っている間は、撮影と記録先の準備を断る。撮影の断りの符号は `compositeNotReady` のまま（`CapturePair` にピント合わせの符号は無い）で、`capture.allowed` と `CapturePair` の行の理由は、そのカメラの `focus` の行の文（「AF 実行中…」「ピント微調整中…」）にする。

受けた押下の答えは `PressAccepted` で、頼みの項目をそのまま返す。受けなかった時は `PressNotAllowed`。

`StopLive` は撮影の途中（`stoppingLive`・`capturing`）でも受ける。この時の `StopLive` は「まだ送っていないシャッターを止める頼み」で、送ったシャッターと取り込みは止めない（見本 `press-stop-during-capture`）。`composing` に入った後と、止めを一度受けた後と、撮影の後のライブの終わりだけを待っている間（#426）は、`liveNotRunning`（「ライブは動いていません」）で断る（Agent の `CanStopCapture`。見本 `state-capture-composing`）。ほかの押下は、撮影の途中は全部 `captureRunning`（「撮影中は押せません」）で断る。

### 自動調整（`AutoAdjust`）

撮影用アプリの［自動調整］。開発用の画面の［自動調整］と同じ共有の部品で、Agent がライブの映像から位置を合わせる。カメラに送る命令は増えない（推定は Agent がすでに受け取った映像の写しを読むだけ）。

- 映像から合わせるのは次の時だけ: この Agent で最初にライブを始めた時に 1 回、校正（合成の条件）を変えた後に最初にライブを始めた時に 1 回、`AutoAdjust` を受けた時に 1 回。ほかの時には勝手に動かない（追従・再試行・時間での戻しをしない）
- 手で直した位置（`manual`）でも、`AutoAdjust` を受けると映像から合わせた位置に置き換わる（開発用の画面と同じ）
- 合わせている途中に `CapturePair` を受けると、合わせる前の位置で撮る（推定の結果は捨て、頼みは残す）。途中でライブを止めた時は、次にライブを始めた時に 1 回だけ続ける
- 撮影の後に写真でずれを直す働きと `ReturnToAutomatic` は変わらない
- 受けた答え（`PressAccepted`）は「頼みを受けた」だけで、位置が動いた事を言わない。進み具合と結果は `composite.rows` の `placementNote`・`handNotice` が開発用の画面の文で言う（「自動合成中です…」「位置を確定しました（自動・ボタン）…」「映像からは位置を合わせ直せませんでした（理由: …）…」など）。決まった位置が描けると `placement` が `auto-button`（ライブの開始時なら `auto-start`）になり、`serial` が 1 進む
- `presses[]` の `AutoAdjust` の行: 撮影の途中は `captureRunning`、記録先の準備の間は準備の理由、ライブが動いていない時は `liveNotRunning`、映像からの推定を頼めない時（合成の条件が読めていない・条件に映像からの推定が無い・推定を持たない Agent）は `autoAdjustUnavailable`。それ以外は許可。推定の途中、写真から直した位置を描いている途中、手で動かしている途中も許可のままで、押すと受けて何もせず、何をしなかったかを `handNotice` で言う（開発用の画面のボタンと同じ扱い）
- フォーカスとは重ねない（フォーカスを組み込んだ Agent だけ。組み込んでいない Agent には働きが無い）: どちらかのカメラにピントの押下が予約・実行されている間に `AutoAdjust` を受けると、受けて頼みを残し、推定はピントの押下が終わってから映像の写しを取る。推定が頼まれている・走っている間（推定の結果が描けるまで）は、`focus` の 3 欄を「前の操作が終わるまで待ってください」で偽にし、ピントの押下を `focusUnavailable` で断る。ライブを始めた時の推定（上の 1 つ目）の間も同じ

### 記録先の準備（任意の操作）

操作 `recordingDestinationPreparation` と押下 `PrepareRecordingDestination` は、記録先の準備を組み込んだ Agent（既定 OFF の `A0_BUILD_WPD_CAMERA_AGENT_RECORDING_DESTINATION`）だけが受ける。組み込んでいない Agent は、操作を `UnsupportedOperation`、押下を `UnknownPress` で断る。どちらも `hello` の押下の表と `state.presses[]` に入らない（表は上の 11 個のまま）。

- `recordingDestinationPreparation` の `payload` は `{}`。答えの `resultCode` は `RecordingDestinationPreparation` で、`payload` は `status`（`idle`・`running`・`finished`）・`allowed`・`reason`・`rows`（`alias`・`text` を登録順に CAM-A、CAM-B の 2 行）。`allowed` は `reason` が空の時だけ真で、`running` の間は偽
- `PrepareRecordingDestination` の項目は `press`・`pressId`。受けた答えは準備の始まりだけを示し、進みと結果は `recordingDestinationPreparation` で読む。Agent のプロセスの間に受けるのは 1 回まで
- 準備が動いている間と、接続の終了を確かめられなかった後は、`state.presses[]` の全部の行が `allowed` 偽になり、`focus` の 3 欄も偽になる
- 準備はライブが両台とも止まっている時だけ始まり、フォーカスはライブ中だけ受けるので、両者は同時に動かない。フォーカスの操作がまだ残っている間（フォーカスの境界がある Agent だけ）は、準備を `liveRunning` で断る

### カメラの設定（任意の操作。#416）

撮影用アプリの「設置・校正」の［カメラの設定］。開発用の画面の「カメラの設定」と同じ共有の部品（設定の画面・パネルのライブの止めと再開・23 個の操作の出し方・ドロップダウンの中身・押した後の行）が Agent の中で動き、Agent が読み・計画し・書き・読み戻す。WPF は Agent が返した画面を描き、押されたボタンを送るだけで、判定も文も持たない。

操作 `cameraSettings` と押下 `CameraSettings` は、設定の書き込みを組み込んだ Agent（既定 OFF のオプション。組み込み方は A2・I2 の票で決める）だけが受ける。組み込んでいない Agent は、操作を `UnsupportedOperation`、押下を `UnknownPress` で断る（見本 `camera-settings-unsupported`・`camera-settings-press-unknown`）。どちらも `hello` の押下の表・断りの符号の表・`state.presses[]` に入らない（表は上の 11 個と 17 個のまま）。WPF は最初の `cameraSettings` が `UnsupportedOperation` なら、設定のパネルを出さない。

**値を線に流さない。** 押下が運ぶのは「どのボタンか（`action`）」と、その `action` だけが持つ次の欄だけで、設定の値・プロパティの番号・書き込む数の欄は無い。値は、Agent が自分でカメラから読んだ一覧で、並びの何番目かから戻す。欄の過不足（値を足した押下も）は `UnexpectedField`、範囲の外の番号・5 つ以外の項目は `InvalidFieldType`、登録外の台は `UnknownCameraAlias`、知らない `action` は `UnknownPress` で、Agent も WPF の client も断る（見本 `camera-settings-press-value`・`-entry-range`・`-item`）。

| `action` | 欄（`press`・`pressId`・`action` のほか） | 開発用の画面の操作 |
| --- | --- | --- |
| `openPanel` | — | 「カメラの設定」 |
| `closePanel` | — | 「設定の画面を閉じる」／「閉じてライブに戻る」 |
| `pick` | `cameraAlias`・`item`・`entry`・`seenPanelSerial` | 値を選ぶ欄（台 × 項目の 10 個） |
| `pickSameAsA` | `item`・`seenPanelSerial` | 「A と同じにする」（5 個） |
| `cancelPicks` | `seenPanelSerial` | 「変更を取り消す」 |
| `planPicks` | `seenPanelSerial` | 「N 件を書き込む…」 |
| `copyAToB` | — | 「A の設定を B に写す」 |
| `confirmWrite` | `seenViewSerial` | 「書き込む（1回だけ）」 |
| `discardPlan` | `seenViewSerial` | 「やめる」 |
| `reread` | — | 「設定を読み直す」 |

- `item` は `iso`・`shutterSpeed`・`aperture`・`whiteBalance`・`metering` の 5 つだけ（露出モード・ISO 感度自動制御・露出補正などは読むだけで、選べない）
- `entry` はそのセルの `entries[]` の何番目か（0〜1,024。カメラが並べる値は 1,024 個までで、選べない今の値の行が 1 つ前に立つ事がある）。値ではない
- `seenPanelSerial` は見ていた `panel.serial`、`seenViewSerial` は見ていた `view.serial`（どちらも 1〜2,147,483,647）。今の物と違えば、Agent は何も変えずに `seenSerialChanged` で断る（見本 `camera-settings-press-stale`）
- 押下の答え `PressAccepted` は「受けた」だけを言い、項目をそのまま返す。何が起きたかは次の `cameraSettings` で読む
- 断りの `code` は `liveRunning`・`captureRunning`・`seenSerialChanged`・`settingsWriteHold` の 4 つだけ（新しい符号は作らない）。いつ使うかは Agent の決まり（A2 の票）。それ以外の「今は押せない」は、開発用の画面と同じく受けて何もせず、`notice` の文で言う

`cameraSettings` の `payload` は `{}`。答えの `resultCode` は `CameraSettings` で、`payload` は次の欄（見本 `camera-settings-*.response.json`）。

| 欄 | 中身 |
| --- | --- |
| `step` | `idle`・`readingForPlan`・`confirming`・`writing`・`rereading`・`readingForPanel`・`readingForChosen` |
| `busy` | カメラを読む・書く仕事が走っている。`step` が `idle`・`confirming` 以外の時だけ真 |
| `captureHeld` | 設定の書き込みの記録が撮影を止めている（開発用の画面が橙で描く時） |
| `offer` | ボタンの上の行（「A の設定を B に写す」が何をするか、押せない理由）。空でない。設定の画面（`panel`）が開いていて閉じられる間（`closePanel` が `shown` と `enabled` の両方真の間。撮影・記録先の準備の最中は Agent が `enabled` を偽にし、ライブの状態を読めない間は `shown` が偽なので、付かない）は、先頭に「撮影の準備に戻るには、先に「<`closePanel` の `label`>」を押してください。」と空白 1 つが付く（撮影用アプリの［撮影の準備に戻る］が押せない理由。WPF の `HoldReason` はこの `offer` をそのまま出す）。付けた形でも 512 バイトに収まる（共有の部品の最長の申し出が 384 バイトで、先頭の文は 99 バイト）。開発用の画面にこの先頭の文は無い（戻るボタンが無いため）。合意の試験は、この先頭の文を除いた `offer` を開発用の画面のものと比べる |
| `notice` | 最後の押下か、読み・書きの終わりの後に言う行。空でもよい |
| `stopNotice` | `notice` に続く止めの文（撮影を止めている理由。記録が傷んでいる時はその助言を含む）。設定の画面を開いた直後に、撮影が止まっている時だけ入る。ほかの行（押下の返事・申し出・まとめなど）では空の文字列。空でもよい |
| `controls` | 8 つのボタンを決まった順に: `openPanel`・`closePanel`・`cancelPicks`・`planPicks`・`copyAToB`・`reread`・`confirmWrite`・`discardPlan`。各 `label`（今の名前）・`shown`・`enabled`。ボタンの名前が押下の `action` |
| `panel` | パネルが開いている時だけ。`serial`・`stale`（書いた後で値が古い）・`title`・`headers`（5 列の名）・`rows`（7 行）・`summary`（パネルの下の行）。閉じている時は `null` |
| `panel.rows[]` | 上から `exposureMode`・`isoAuto`（読むだけ）、`iso`・`shutterSpeed`・`aperture`・`whiteBalance`・`metering`（選べる）。各 `item`・`label`・`difference`（`=`・`≠`・`?`）・`cameras`（登録順に 1 台 1 つ）・`sameAsA`（選べる行だけ。`label`・`shown`・`enabled`。読むだけの行は `null`） |
| `panel.rows[].cameras[]` | `alias`・`value`（読むだけの行の値の文。選べる行は空）・`note`（選べない理由か「＊変更予定」。空でもよい）・`entries`（選べる行のドロップダウンの中身。各 `label`・`pickable`。読むだけの行は空）・`selected`（今出す番号か `null`）・`pick`（選べる行のドロップダウンの `shown`・`enabled`。読むだけの行は `null`） |
| `view` | 確認の画面か最後の結果。`serial`・`title`・`lines`（32 行まで ※仮の値）・`confirmation`（確認の画面なら真）。無い時は `null` |

- 23 個の操作の内訳: `controls` の 8 つ、`pick` の 10 個（選べる行 × 2 台）、`sameAsA` の 5 個。WPF は `shown` が真の物を出し、`shown` と `enabled` が両方真の物だけ押せる
- 文は全部、共有の部品が作った物をそのまま載せる（Agent の通信の層でも WPF でも文を作らない）。文は台の名前（`CAM-A`・`CAM-B`）を含んでよい（止めの文と同じ決まり）。時刻・日付・パス・識別子は入れない。1 つの文は 512 バイトまで（超える文があると答え全体が書けない。共有の部品が作りうる全部の文の長さを `settings_write_wire_text_contracts` が見る）
- 書く前の読み直しのあとにカメラとの接続を閉じられなかった時（何も送らずに止まる。記録の理由は `reread_incomplete`）は、結果の `view` の題と `notice` が「何も書いていません。書く前に読んだあと、カメラとの接続を閉じられなかったため、ライブは再開できません。」になり、最後の行は「撮影の止めはありません。」の代わりに「撮影もできません。この画面を閉じて、本体・USB接続を確認してください。」になる（記録に撮影の止めがある時は、その文がこの行の後ろに付く）。文は共有の部品（`D810SettingsWriteScreen` の `ApplyRun`）が作り、開発用の画面も同じ文を出す。コードも見本の形も足さない
- カメラとの接続を閉じられなかった読み取りは、書く前の読み直しのほかにもある（設定の画面を開く読み取り・写す前の読み取り・「N 件を書き込む…」の前の読み取り・読み直し。理由は `read_incomplete`・`reread_incomplete`）。どの結果の `view` も、最後の行が「撮影の止めはありません。」の代わりに「カメラとの接続を閉じられなかったため、ライブは再開できません。撮影もできません。この画面を閉じて、本体・USB接続を確認してください。」になる（書く前の読み直しは題が最初の一文を言うので、2 文目から）。ライブは再開されず、撮影もライブが要るので、どちらも本当である。設定の画面を開く読み取りでは、閉じ失敗でない時に付く「ライブは止まっています。「ライブ再開」で再開できます。」の行は付かない。書き込みのあとの閉じ失敗（結果が不明）にも同じ最後の行が付き、記録に撮影の止めがある時は、その文がこの行の後ろに付く。文は共有の部品（`Finish`）が作り、開発用の画面も同じ文を出す
- 開発用の画面の状況の行は、「両台の設定を読みました…」の後ろに空白 1 つと止めの文（と傷みの助言）をつないだ 1 行になる。記録が傷んだ写すの不一致の時は、つないだ形が 557 バイトで 512 を超える。Agent は文を切らず、選ばず、いつも 2 つの欄に分けて載せる: 前半（共有の部品の `StatusLineWithoutStop()`）を `notice`、止めの文（`StatusLineStop()`）を `stopNotice`。WPF は `notice` の下に `stopNotice` を同じ見た目で出す（空なら出さない）。2 つを空白でつなげば、開発用の画面の 1 行と同じ文になる（見本 `camera-settings-panel-opened-held`）
- client の検証（WPF と C++ の読み手が同じ物を見る）: `busy` と `step` が合う、`step` が `confirming` なら `view.confirmation` が真、`controls` が 8 つで決まった順、`panel` があれば `serial` が 1 以上・列の名が 5 つ・行が 7 つで決まった順・`difference` が 3 つの印のどれか・各行が登録の台の数のセルを登録順に持つ・読むだけの行は値があってドロップダウンが無い・選べる行はドロップダウン（1〜1,025 個）があって値が無い・`selected` が並びの中、`view` があれば `serial` が 1 以上で行が 32 まで。1 つでも外れたら不正な応答。`stopNotice` は `notice` と同じ文の規則（空でもよい・512 バイトまで）で、欄が足りない答えも不正な応答
- 旧い版との混在: 固定の表は変えないので、`hello` と `state` は組み込みの有無で同じ。組み込んでいない Agent に送っても、知らない操作・押下として断られるだけで、Agent を信用しない扱いにはならない
- 押下の印は設定の表（下の「押下の印の表」）

### 原寸で継ぎ目を見る（任意の操作。#351、#418）

撮影用アプリの撮影結果の［詳細確認（継ぎ目・原寸）］の窓が見る物。最後に保存した合成（保存 JPEG）の大きさ・継ぎ目の列・「継ぎ目へ」の点・原寸で並べる上中下の 3 つの範囲・升・題・案内・数字の行・ボタンと案内の文を、共有の部品 `SeamView`（`seam_view.hpp`。検査用の窓 StillReview と同じ関数）が 1 回だけ作り、Agent が載せる。WPF は渡された列・範囲・文で保存 JPEG を描くだけで、位置も文も作らない。画像は線で運ばず、結果の画像と同じく `runId` から置き場のパスを作って SHA-256 と大きさで確かめてから開く。

操作 `seamView` は、その答えを持つ Agent だけが受ける。持たない Agent は `UnsupportedOperation` で断る（見本 `seam-view-unsupported`）。押下は無い（新しい押下も断りの符号も作らない）。`hello`・断りの符号の表・`state.presses[]` に入らない（表は上の 11 個と 17 個、断りの符号は 21 個のまま）。撮影結果の形も変えない。WPF は最初の `seamView` が `UnsupportedOperation` なら入口を出さない。今の製品の Agent の session はこの操作を持つ（`SupportsSeamView()` は常に真で、dispatcher は `session.SeamView()` の答えをそのまま返す）。`UnsupportedOperation` で断るのは、この操作を持たない session で組んだ Agent だけ。答えは撮影が合成を保存して確かめた後に 1 回だけ作り（`MakeSeamViewAnswer`）、撮影が動いている間・結果が無い時・答えの `runId` が今の結果と合わない時は `present` 偽で返す（コードを読んだ。※未実行）。

`seamView` の `payload` は `{}`。欄を足した要求は `UnexpectedField` で断る（見本 `seam-view-extra-field`）。答えの `resultCode` は `SeamView`。見る合成が無い時の `payload` は `present` 偽の 1 欄だけ（見本 `seam-view-absent`）。ある時の `payload` は次の欄（見本 `seam-view-available`・`seam-view-unavailable`）。

| 欄 | 中身 |
| --- | --- |
| `present` | 見る合成があるか。偽なら、ほかの欄は無い |
| `runId` | その合成の run id。どの画像かを照合するためだけに使い、画面にもログにも出さない |
| `jpegSha256` | 保存 JPEG の SHA-256。照合用で、画面にもログにも出さない |
| `width`・`height` | 保存 JPEG の大きさ（1〜65,535） |
| `seam` | 継ぎ目。`available` が真なら `column`・`point`・`crops`、偽なら `reason` だけ（下） |
| `cell` | 上中下の 1 つの升の大きさ `width`・`height` と、升の間 `gap`（画素。共有の部品の 481・640・8） |
| `title` | 窓の題。組の番号は入れない |
| `help` | 題の下の案内（共有の部品は 2 行） |
| `summary` | 画像の上の行。1 行目は必ず「未確認」の文（`AgentUnconfirmedRowText()`。ライブの合成の帯と、撮影結果の `unconfirmed` の行と同じ字）。2 行目が検査用の窓と同じ行（保存 JPEG の大きさ・水準・取付） |
| `lines` | 数字の欄。空の行は空の文字列 |
| `labels` | ボタンの文: `open`（入口）・`fit`（全体表示）・`actual`（100%）・`twice`（200%）・`toSeam`（継ぎ目へ）・`seamShow`・`seamHide`・`crops`（継ぎ目の上・中・下）・`cropsBack`（全体表示に戻る） |
| `notices` | 画像の下の案内: `initial`・`seamShown`・`seamHidden`・`cropsShown`・`cropsBack`・`cropsUnavailable` |

- `seam.available` が真の時: `column`（保存 JPEG の左端を 0 とする継ぎ目の列。`0 ≤ column < width`）、`point`（`x`・`y`。「継ぎ目へ」が中央に寄せる点。撮影結果の `gate.maxPx` と同じ書き方の符号なしの数で、半画素を持てる）、`crops`（上・中・下の順に 3 つ。各 `slot`・`left`・`top`・`width`・`height`・`seamIndex`・`label`）。1 つの範囲は保存 JPEG の中に収まる（`left + width ≤ width`、`top + height ≤ height`）。`seamIndex` は範囲の中の継ぎ目の列で `0 ≤ seamIndex < crop.width`。WPF は保存 JPEG をこの範囲で切り出して、原寸（保存 JPEG の 1 画素＝画面の 1 画素）で左から上・中・下の順に並べる
- `seam.available` が偽の時（線形 feather で継ぎ目の列の記録が無い合成、範囲を切れない合成）: `reason`（空でない文）だけ。列・点・範囲は無い。窓は開き、倍率と移動は使えて、継ぎ目へ・継ぎ目の線・上中下は押せない
- 4 台（2×2）が決まるまでは、`seam` は 1 つ。広げる時は版を改める。撮影用アプリと Agent は一緒に出すので、版をまたぐ互換は考えない（※仮定）

欄の名前と並びは、共有の `SeamView`（`usable`・`width`・`height`・`seam_available`・`unavailable_reason`・`column`・`point`・`crops`・`cell`・`title`・`help`・`summary`・`lines`・`labels`・`notices`）から機械的に写した物。`usable` が偽の時、Agent は答えを作らず（`MakeSeamViewAnswer` が空を返す）、`present` 偽で返す。答えの文が決まりを外れた時と作る途中で例外が出た時も同じで、撮影の結果は変えない（写す側は `wpd_camera_agent_v3_capture.hpp` に入っている。コードを読んだ。※未実行）。

- 文は全部、共有の部品が作った物をそのまま載せる（Agent の通信の層でも WPF でも文を作らない）。文は台の名前（`CAM-A` など）を入れない（`IsWpdAgentV3DisplayText` の決まり）。時刻・日付・パス・識別子・run id の形も入れない。1 つの文は 512 バイトまで、並び（`help`・`summary`・`lines`）は 16 まで、答え全体は 1 MiB まで。上限は変えない。文が決まりを外れると答え全体が書けない（Agent は `AgentFailure`）ので、Agent は文を `FitPipeText` に通してから渡す
- `summary` の 1 行目（ADR-0050 (b)）: 見る合成は固定の合成条件で描いた未確認の合成なので、窓の上に必ず「未確認」と出す。文は新しく作らず、ライブの合成の帯と撮影結果の `unconfirmed` の行が呼ぶ `AgentUnconfirmedRowText()` を共有の `MakeSeamView` が 1 行目に置く（帯・結果・窓の 3 か所が同じ関数）。継ぎ目を見られない答え（`seam.available` 偽）にも置く。`present` が真の答えで 1 行目がこの文でない（空・2 行目以降にある・別の文）時は、Agent は答えを書かず（書く側の検査 `CheckWpdAgentV3SeamView`）、C++ の読み手も不正な応答にする。撮影用アプリ（C#）は文を知らず、見本の `summary` の 1 行目をそのまま窓の上に出す。検査用の窓 StillReview の題・文・行は変えない（開発用の窓に「未確認」を出すかは別の話）。1 行足すので `summary` は 2 行で、上限の 16 に当たらない
- 共有の `SeamViewPanelLines` は、警告が多いと 16 行を超えうる。Agent の答えでは、警告でない行（状態の行・手の位置の行・空行・明るさの行・色の行）を全部残し、収まらない分は警告の行の後ろの方から落とす（行の数は 16 以下）。警告の行の範囲は共有の `MakeSeamViewPanel`（`SeamView` の `warnings_first`・`warnings_count`）が返す。状態の行は警告が 2 件以上の時に既存の「全件は記録とログにあります」の語尾を付ける。StillReview は全部の行を出す
- client の検証（WPF と C++ の読み手が同じ物を見る）: `present` を含む欄の過不足、`runId` と `jpegSha256` の形、大きさと升の範囲（`width`・`height`・升は 1〜65,535、`gap` は 0〜65,535）、`column` が画像の中、`point` の書き方、範囲が 3 つで上中下の順・画像の中・`seamIndex` が範囲の中、文の規則（`reason`・`title`・`help`・`summary`・`labels`・`notices`・各 `label` は空でなく、`lines` だけ空の行を許す）。1 つでも外れたら不正な応答。範囲外の数・負の数・小数の大きさ・文字列の数は、型の不一致として同じく断る
- 断りは、要求の形の符号（`RequestTooLarge`・`MalformedEnvelope`・`UnexpectedField`・`InvalidFieldType`・`WpdDualProtocolRequired`・`InvalidRequestId`）と `UnsupportedOperation`・`AgentFailure` だけ。ほかの符号は不正な応答
- 旧い版との混在: 固定の表は変えないので、`hello` と `state` は組み込みの有無で同じ。組み込んでいない Agent に送っても、知らない操作として断られるだけで、Agent を信用しない扱いにはならない

### 校正（任意の操作と押下。#351、#439）

撮影用アプリの「設置・校正」のワンボタン校正（案内 → マットの撮影 → 図面の撮影 → 計算 → 結果を見て決める → 決めた後の合成）。流れの段・選び・文は、共有の部品（`recalibration_flow.hpp`・`recalibration_text.hpp`・`recalibration_mark.hpp`。開発用の画面の校正と同じ関数）と Agent の中の係が持つ。WPF は Agent が返した段・選び・文を描き、押されたボタンを `Recalibration` で送るだけで、判定も文も持たない。

操作 `calibration` と押下 `Recalibration` は、校正を組み込んだ Agent（既定 OFF のオプション ※名前は Agent の票で決める）だけが受ける。組み込んでいない Agent は、操作を `UnsupportedOperation`、押下を `UnknownPress` で断る。どちらも `hello` の押下の表・断りの符号の表・`state.presses[]` に入らない（表は上の 11 個と 17 個のまま。`state` の 10 項目も、`capture` の形も変えない）。WPF は、Agent につないだ時に `calibration` を 1 回試し、`UnsupportedOperation` なら校正の入口を出さない（今の「校正は開発用の画面で行ってください」のまま）。`hello` に操作の一覧は無いので、一覧では確かめない。

`calibration` は、つないだ時に 1 回、`Recalibration` の答え（受けた・断られた）の後に 1 回、校正の頁を開いている間は `state` を読むたびに読む。頁を閉じている間は、これ以外に読まない。

#### `calibration`（読む）

`payload` は `{}`。欄を足した要求は `UnexpectedField`。答えの `resultCode` は `Calibration`、`payload` は次の 9 項目（書き手はこの順で出す。読み手は順に依らない）。

```json
{
  "phase": "idle",
  "flowSerial": 481259,
  "entryRows": [{ "kind": "text", "text": "…" }],
  "rows": [],
  "busy": false,
  "choices": [{ "action": "open", "label": "…", "enabled": true, "reason": "", "safe": false }],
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
| `rows` | アクションゾーンの行。0〜16 行。`idle` では前に終わった校正の一言（0 行以上）、`idle` 以外では 1 行以上 |
| `busy` | 進みの帯（割合のない物）を出すか。`capturingMat`・`capturingDrawing`・`computing`・`committing`・`composing` の時だけ真 |
| `choices` | 押せる物。0〜4 件。段ごとの組は下 |
| `outcome` | `result`・`committing` の時だけ値がある。ほかは `null` |
| `inForce` | 今有効な校正の印（下） |
| `suggest` | 勧めの行。`idle` の時だけ値がありうる（`null` か `{"rows": […]}`。行は 1〜16 行） |

行（`entryRows`・`rows`・`suggest.rows`・`inForce.rows`）は `{kind, text}` の 2 項目。`kind` は英字 1〜32 文字で、列挙ではない（知らない `kind` の行は `text` と同じに出す）。`text` は空にできない文。決めた `kind` は `head`（見出しの一言）・`text`（説明）・`warning`（注意）・`refusal`（できない理由と直し方）・`number`（数）・`progress`（進み）・`handReset`（手で直した位置が消える事）・`notice`（前に終わった校正の一言）・`mark`（`inForce` の行）。同じ `kind` の行を複数置いてよい（`composite.rows` の「同じ `kind` は 1 つだけ」と違う）。

**段ごとの組。** `choices` は次の組と順に固定する。`action` は `open`・`shootMat`・`shootDrawing`・`abort`・`use`・`useUnchecked`・`retake`・`quit`・`leave`（この 9 個で、`Recalibration` の `action` と同じ綴り。選びの `action` をそのまま押下に送る）。`label` は空でない文。`enabled` が偽の時だけ `reason` が空でない文。`safe` が真になれるのは `quit` だけ。

| `phase` | `choices`（この順） | `busy` | `outcome` | `capture.status`（Agent が守る。client は照合しない） |
| --- | --- | --- | --- | --- |
| `idle` | `open` | 偽 | `null` | どれでも |
| `guide` | `shootMat`・`leave` | 偽 | `null` | `none`・`ended` |
| `capturingMat` | なし | 真 | `null` | `stoppingLive`・`capturing` |
| `awaitingDrawing` | `shootDrawing`・`leave` | 偽 | `null` | `none` |
| `capturingDrawing` | なし | 真 | `null` | `stoppingLive`・`capturing` |
| `computing` | `abort` | 真 | `null` | `none` |
| `result` | `outcome.verdict` が `usable` なら `use`・`retake`・`quit`、`usableUnverified` なら `useUnchecked`・`retake`・`quit`、`unusable` なら `retake`・`quit` | 偽 | あり | `none` |
| `committing` | なし | 真 | あり | `none` |
| `composing` | なし | 真 | `null` | `composing` |

- `enabled` が偽になれるのは `open`・`shootMat`・`shootDrawing`・`abort` だけ（`abort` は中止をもう頼んだ時）。`leave`・`use`・`useUnchecked`・`retake`・`quit` は、出ている間は常に `enabled` が真
- 流れは、条件が無い・止めが立っている時も開く。その時は `shootMat` が `enabled` 偽で、`reason` が理由と、先に「やめる」を押す事を言う
- 校正の途中で止めを解く時は、先に `leave` で準備の画面へ戻る。止めの文はこの順を言う

**流れの動き。**

- `idle` → `guide`: `open`
- `guide` → `capturingMat`: `shootMat`。撮影が成功なら `awaitingDrawing`、成功しなければ `idle`（下の「校正の撮影の間と後」）
- `awaitingDrawing` → `capturingDrawing`: `shootDrawing`。成功なら `computing`、期限か止めだけが立った時は `composing`（校正はしない）→ `idle`、ほかの失敗は `idle`
- `computing` → `result`: 計算が終わった時（使えない結果も `result` に入る）。計算は Agent の別の thread で走り、パイプの答えは計算の間も返る
- `computing` → `idle`: `abort` を受けた後、今の段が終わった時。何も書かない
- `result` → `committing`（`use`・`useUnchecked`）→ `composing` → `idle`: 条件の新しい改訂を書き（書けなかった時も続ける。`idle` の `rows` に理由）、条件を読み直し、図面の組を有効な条件で合成して `capture.result` に載せる
- `result` → `composing`（`quit`）→ `idle`: 書かずに、前の条件で図面の組を合成して載せる
- `result` → `guide`（`retake`）: マットの組と結果を捨てる。図面は合成しない
- `guide`・`awaitingDrawing` → `idle`: `leave`。ライブは動かしたまま、マットの組を捨てる
- `awaitingDrawing` → `guide`: マットの組を撮った時の条件か登録が変わった事に Agent が気づいた時、または `shootDrawing` を条件の変化・登録の変化で断る時
- 段が変わるたびに `flowSerial` が 1 進む。`outcomeId` は `computing` から `result` に入るたびに新しい値（乱数から始め、入るたびに 1 進む。2,147,483,647 の次は 1）

**ライブを戻す時。** 戻す回数は 1 回で、失敗しても繰り返さない（v3 と同じ）。本体の上限でライブが止まった時は、人が `StartLive` を押す。

| 場面 | ライブ |
| --- | --- |
| 1/2 の撮影が成功（`complete`・止めなし） | Agent が 1 回始める（`awaitingDrawing` に入る前。始める前にログに 1 行書く） |
| 2/2 の撮影の後、計算の間、結果を見ている間、書いている間 | 戻さない（ライブは止まったまま） |
| 決めた後（`use`・`useUnchecked`・`quit`）の合成が終わった後、計算を中止した後、`retake` | 1 回始める（`retake`・中止はすぐ）。合成を結果に出した時は、その結果を片付けた時（`DismissResult`）か校正を開いた時に 1 回。この部品の無い Agent は合成の後すぐ（下の「結果の画面の間のライブ」。#449。実機は※未検証）。合成が作れず結果に出ない時は、今どおりすぐ |
| 失敗した撮影、期限か止めだけで校正をしなかった 2/2 | 戻さない。人が `StartLive` を押す |

**`outcome`。**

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
| `verdict` | `usable`・`usableUnverified`・`unusable` |
| `unverifiedKind` | `none`・`unchecked`・`lineNotMet`。`usableUnverified` の時だけ `unchecked` か `lineNotMet`、ほかは `none`（両方向で見る）。記録の綴りは `line-not-met`、パイプの綴りは camelCase |
| `runId` | 2/2 の撮影の実行の ID（`run-<数字>-<数字>`）。WPF は置き場の決まりで画像のパスを作る |
| `images` | `{part, sha256, bytes}`。`part` は `sample`（見本の合成）・`seamCrops`（継ぎ目の切り出し）。0〜2 件で、同じ `part` を 2 度出さない。`sha256` は 64 桁の 16 進、`bytes` は 1〜2,147,483,647。WPF は開く前に確かめる |
| `seamColumns` | `{newPx, previousPx}`。見本の画素の列（0 以上の整数）。`previousPx` は前の校正の列で、無ければ `null`。`images` に `sample` がある時だけ値があり、無ければ `seamColumns` が `null`。WPF は線を引くだけ |

- `verdict` が `usable`・`usableUnverified` なら `images` に `sample` がある。`unusable` では `sample` が無くてもよい
- 画像は線で運ばない。置き場は撮影した組（2/2）の run の下で、Agent が書き、WPF が `runId` と `part` から組み立てて開く（`sample` は `recalibration\review\uncalibrated-review.jpg`、`seamCrops` は `recalibration\seam-crops.png`。run は `operator-wpd\pairs\<runId>\`）。置き場が変わる時は、この表と Agent の書き手・WPF の読み手を同時に直す。`sha256` と `bytes` は、この 2 つのファイルのバイトのもの
- 結果の行（判定・理由と直し方・数・「確定すると、前の校正へはボタンで戻せません」）は `calibration.rows` に出す。数だけを別の欄で運ばない。`runId`・`sha256` は WPF がログにも技術情報の窓にも出さない
- 仕事が始まらなかった時（呼ぶ側の誤りの 3 つの所見 `live-not-stopped`・`staging-exists`・`staging-in-settings`）の結果の行は、判定の行（`head`）の「この校正は使えません」と、`text` の「校正を始められませんでした。技術担当へ知らせてください。前の校正のままです。」の 2 行で、その後に使えない結果と同じ「この校正は保存できません。前の校正のままです。」が続く。呼ぶ側へ向けた所見の文と符号は行に出さない。開発用の画面と Agent は、この 2 行を `RecalibrationDisplayLines`（`recalibration_job_core.hpp`）の 1 つの関数から取る。文は WPF では作らない。試験は `TestDeskJobNotStarted`（`a0_agent_stage4_recalibration_tests`）と `CheckNotStartedDisplay`（`a0_recalibration_job_tests`）（書いた。実行は未）

**`inForce`。**

```json
"inForce": { "sequence": 4, "mark": "unchecked", "chip": "…", "rows": [{ "kind": "mark", "text": "…" }] }
```

| 欄 | 内容 |
| --- | --- |
| `sequence` | 今有効な条件の改訂の番号（1〜999,999）。有効な改訂が無い（条件が無い・読めない・まだ読んでいない）時は `null` |
| `mark` | `checked`（確かめた校正）・`unchecked`（確かめられないまま使った）・`lineNotMet`（継ぎ目が線に届かないまま使った）・`unknown`（確かめの記録が見つからない・読めない）・`notCalibrated`（ワンボタン校正で作った改訂が無い。条件が無い時も含む） |
| `chip` | 題の札の文。`mark` が `unchecked`・`lineNotMet`・`unknown` の時だけ空でなく、ほかは `""` |
| `rows` | 設置・校正の頁に出す説明の行。`chip` が空でない時だけ 1 行（`kind` は `mark`）、ほかは 0 行 |

- WPF は `mark` で札を決めず、`chip` が空でない時だけ出す。`mark` は記録と試験のための符号で、知らない値は不正な答え
- 窓と Agent は同じ読み手で `mark` を決める（ADR-0048 の「撮影用アプリで使う時」の 3）。印が無い・読めない時は `unknown`（未確認の側に倒す）
- `sequence` が `null` なら `mark` は `notCalibrated`（この 1 方向だけ。`sequence` が値を持つまま `mark` が `notCalibrated` なのは不正にしない）
- 校正の直後の水準器は前の値のまま（校正の組で傾きを測らないため）。その事を `entryRows` と結果の行で言う（文は C++）

**限度と値の表。**

| 項目 | 限度・値 |
| --- | --- |
| `entryRows`・`rows`・`suggest.rows`・`inForce.rows` | 各 16 行まで（`entryRows` は 1 行以上） |
| `choices` | 4 件まで |
| `outcome.images` | 2 件まで |
| `inForce.sequence` | 1〜999,999 か `null` |
| `flowSerial`・`outcomeId` | 1〜2,147,483,647 |
| 文 | 1 つ 512 バイトまで |
| `phase`・`action`・`verdict`・`unverifiedKind`・`part`・`mark` | 上の表の綴りだけ。大文字小文字を区別する |

`calibration` の文（行の `text`・選びの `label` と `reason`・`chip`）は台の名前（`CAM-A` など）を入れない（`IsWpdAgentV3DisplayText` の決まり。理由: 校正の文は押す物の名前でなく段と数を言う）。時刻・日付・パス・識別子・run id の形・32 桁以上の 16 進の連なりも入れない。`runId` と `sha256` は構造の欄で、文の欄に入れない。文は共有の文の部品が作った物をそのまま載せる（Agent の通信の層でも WPF でも文を作らない）。文の言い回しはこの文書では決めない。

#### `Recalibration`（押す）

1 つの押下で、`action` が 9 語の中のどれかを言う。`press`・`pressId`・`action` は全部の `action` に要り、ほかの欄は `action` で決まる（欄の過不足は `UnexpectedField`）。欄は `press`・`pressId`・`action`・`seenFlowSerial`・`seenOutcomeId` の順。

| `action` | ほかに要る欄 | 受ける段 |
| --- | --- | --- |
| `open` | なし | `idle` |
| `shootMat` | `seenFlowSerial` | `guide` |
| `shootDrawing` | `seenFlowSerial` | `awaitingDrawing` |
| `abort` | `seenFlowSerial` | 撮影・計算の間 |
| `leave` | `seenFlowSerial` | 案内の間（`guide`・`awaitingDrawing`） |
| `use`・`useUnchecked`・`retake`・`quit` | `seenFlowSerial`・`seenOutcomeId` | `result` |

- `seenFlowSerial` は見ていた `flowSerial`、`seenOutcomeId` は見ていた `outcome.outcomeId`（どちらも 1〜2,147,483,647）。比べるのにだけ使う。置き場の道・命令の引数・書く値にしない
- 読む順（`CameraSettings` と同じ）: (1) `action` が無い → `UnexpectedField`、文字列でない → `InvalidFieldType`、9 語に無い → `UnknownPress`。(2) 欄の組が `action` の組と違う（足りない・余分）→ `UnexpectedField`。(3) 番号が 0・範囲の外・整数でない → `InvalidFieldType`。(4) `pressId` の形 → `InvalidPressId`
- 受けた答えは `PressAccepted` で、頼みの欄をそのまま返す。何が起きたかは次の `calibration` で読む
- 校正の押下は、人が撮影用アプリのボタンから送る物だけ。担当は、UI の自動操作・合成した窓メッセージ・スクリプトでこれらを押さない。カメラ無しの試験だけが合成した入力を送る
- 帳簿: `pressId` は制御の表（65,536 件。※仮の値）に入れる。満杯の時は `PressIdTableFull`

**古い画面の番号と断り。** 断りの `code` は `CapturePair` と同じ 7 つ（`liveNotRunning`・`captureRunning`・`seenSerialChanged`・`compositeNotReady`・`cameraHold`・`holdRecordUnreadable`・`settingsWriteHold`）だけで、新しい符号は作らない（`hello` の `pressRefusals` は 17 個のまま）。細かい理由は符号で言わず、`calibration.rows` の `refusal` 行で言う。Agent は前置き（ほかの部分の途中か）を先に、次に校正の判断を当てる。

| 断りの元 | `code` |
| --- | --- |
| 記録先の準備の途中 | `captureRunning` |
| いつもの撮影・片台の撮影の途中、または校正の撮影・合成の途中 | `captureRunning` |
| 設定の書き込みが動いている、または記録が撮影を止めている | `settingsWriteHold` |
| 今の `flowSerial` と違う・今の段で出していない `action`・今の `outcomeId` と違う（結果が無い）・今の選びに出ていない決め・止められる計算が無い・条件か登録が変わった・`open` を `idle` 以外で受けた | `seenSerialChanged` |
| 校正の元の条件が無い・読めない、Agent の動かせる時間が足りない、フォーカス・AF の枠の予約・推定の途中、両台の新しい frame がそろっていない、PC の空きが 1 組分に足りない（#469。ほかの理由が無い時だけ） | `compositeNotReady` |
| ライブが動いていない | `liveNotRunning` |
| 止めが立っている | `cameraHold` |
| 止めの記録が読めない | `holdRecordUnreadable` |
| 設定の書き込みの止め | `settingsWriteHold` |

- 寿命が足りない時に `compositeNotReady` を使うのは、いつもの撮影の断りと同じ
- 断った時、Agent は `calibration.rows` の先頭に `refusal` 行を 1 つ置く。文は校正の文の部品の断りの文。この行は 16 行の上限で落とさない（足りない時は後ろの行を落とす ※仮定）。消えるのは、`flowSerial` が進んだ時か、次の `Recalibration` を受けた時。Agent のログには断りの理由の語を 1 行残す（符号は 7 つにまとまるので、理由はログで区別する）
- WPF は、`Recalibration` の断りでは `code` で `pressRefusals` を引かない。`calibration` を読み直し、断りの行を出す。`code` はログと試験のため（`seenSerialChanged` の文「画面の絵が今の位置より古くなりました…」を校正の画面に出さないため）。`Recalibration` 以外の押下を校正が断った時（下の「校正の間のほかの押下」）は、断りの行は無く、v3 のとおり `code` で `pressRefusals` を引く

#### 校正の間のほかの押下

校正は、ライブが動いていて、人が台の上を整えるのを待つ間（`guide`・`awaitingDrawing`）を、開発用の画面と同じに扱い、ライブの押下と撮影を断らない。断るのは、校正がカメラを持つ間（撮影・計算・結果・書く・合成）と、ライブを止めて設定を書き換える押下だけ。

| `phase` | 固定の 11（`StopLive` 以外）・`MoveAfArea`・`MoveAfAreaJoined`・`CaptureOne` | `StopLive` | `CameraSettings`・`PrepareRecordingDestination` |
| --- | --- | --- | --- |
| `idle` | 校正は何もしない | 校正は何もしない | 校正は何もしない |
| `guide`・`awaitingDrawing` | 各押下の v3 の決まりだけ（校正は断らない） | v3 の決まり。流れは段に残り、撮影の押下は `liveNotRunning` で断る | `captureRunning`（線に乗るのは `code` だけ。下の注） |
| `capturingMat`・`capturingDrawing`・`composing` | `captureRunning`（いつもの撮影の途中と同じ） | v3 の決まり（撮影の途中は受ける） | `captureRunning` |
| `computing`・`result`・`committing` | `captureRunning`。理由の文は校正の文 | v3 の決まり（ライブは止まっているので `liveNotRunning`） | `captureRunning`（線に乗るのは `code` だけ。下の注） |

- `state` の `presses[]` と `capture.allowed` は、撮影・合成の間は今の `capture` の枝のまま（校正の撮影も同じ道を通る）。`computing`・`result`・`committing` の間は、`StopLive` 以外の行が全部 `allowed` 偽で、`reason` は校正の文。案内の間は v3 のまま
- 右の列の `CameraSettings`・`PrepareRecordingDestination` を校正が断る時（`idle` 以外の全部の段）、線に乗るのは `PressNotAllowed` の `code`（`captureRunning`）だけで、校正の文を運ぶ欄は無い。2 つとも `presses[]` の表の外で、`calibration.rows` の `refusal` 行も置かない（置くのは `Recalibration` の断りだけ）。WPF はほかの押下と同じに `code` で `pressRefusals` を引き、`captureRunning` の文を出す。`recordingDestinationPreparation` の `reason` も、この間は `captureRunning` の文
- 校正と設定の書き込みは同じ Agent に組み込めない（`A0_BUILD_WPD_CAMERA_AGENT_RECALIBRATION` と `A0_BUILD_WPD_CAMERA_AGENT_SETTINGS_WRITE` を両方 ON にすると構成で止まる）。校正を組み込んだ Agent は `CameraSettings` を `UnknownPress` で断るので、右の列で実際に届くのは `PrepareRecordingDestination` だけ。校正を組み込んでいない Agent では、校正は何も断らない
- 案内の間に `CameraSettings` を断るのは、マットの組と図面の組の間で露出が変わると、校正が比べる 2 組の写りが変わるため（※推定）。撮影用アプリは、校正の頁を開いている間、撮影のボタンを出さない（画面の決め。線では断らない）

#### 校正の撮影の間と後

校正の撮影（マット・図面）は、v3 の両台撮影と同じ道（撮影の gate・止め・記録の入口・撮影の設定の確かめ・1 つの 180 秒）を通る。撮った時に合成・写真からの直し・水準の測りはしない。

- 撮影の間: `capture.status` は `stoppingLive`・`capturing`（いつもの撮影と同じ）。`rows` は進みの行、`capture.allowed` は `captureRunning`。校正の撮影を受けた時、前の撮影の結果（`capture.result` と、`seamView` の元）を消す
- 成功した撮影の後: `status` は `none`、`result` は無し。成功した 1/2 と 2/2 の組は `capture.result` に出さない（校正が持つ）。ライブを閉じてから撮った警告の行（`liveClosedCapture`、#426）だけは、成功した時も失敗した時も `calibration.rows` に足す
- 失敗した撮影の後: `status` は `none`、`result` は無し。失敗の中身（原画像が確かめられない・撮影の前の確かめで止まった・1/2 で期限か止めだけが立った）の文は `calibration.rows` の `warning` 行（「校正用の撮影ができませんでした」と、v3 の失敗の結果の行と同じ理由の文）で言う。止めが立てば `state.holds` に出る。`retake` が必ず入る（v3）という決まりと `ended` ⇔ `result`（検証 9）は変わらない
- 2/2 で原画像が両台とも確かめられ、立ったのが期限か止めだけの時: 校正は計算せず、`composing` を経て `ended`・`kind` は `composite`。v3 の合成の結果の決まりのまま（`output`・`retake`、期限なら `capture-deadline` の警告）。結果の行に `calibration`（「校正はしませんでした」）を置く。戻すのはライブではなく人の `StartLive`
- 決めた後（`use`・`useUnchecked`・`quit`）の合成: `composing` を経て `ended`・`kind` は `composite`（`output`・`retake`）。結果の行に `calibration`（どの決めの後の合成か）を置き、印が `unchecked`・`lineNotMet`・`unknown` の時は `calibrationMark` も置く。この合成は、ライブの位置には当てない（開発用の画面と同じ）。合成に使う校正は、どの決めでも合成を始めた時に有効な改訂（開発用の画面と同じ）。図面を撮った時の改訂のままなら撮った時の位置、改訂が替わった時（校正を使った時と、結果の画面の間に別の道具が改訂を足した時）は新しい校正の位置（基準の姿勢・紙の面なし。手で直した位置は捨てる）を渡して作る（開発用の画面と同じ関数 `DecidedPairPosition`）。期限か止めだけが立った図面の組の合成も、同じ条件と同じ位置の決まりで作る。何も書かなかった道（`quit`・書けなかった時・期限か止めだけが立った図面の組）の印は、合成に使った条件（いま有効な条件。読めなかった時は撮った時の条件）の印だと確かめられる時だけ、机が読んだ印にする。確かめられる時とは、次の 2 つが両方成り立つ時。(1) 有効な条件が読めた時は、それが図面を撮った時の条件と同じ（別の道具が結果の画面の間に改訂を足した時は違う）。(2) 机が印と一緒に持つ条件（印を最後に読んだ時の条件。机が書いた直後は、書いた改訂。セッションの条件を机に渡す時は、有効な改訂を先に読み、セッションの条件と同じ時だけ印を読むので、違う時は印が `unknown`）が、合成に使った条件と同じ。机は印と、その印を読んだ条件を、1 組として持つ（印だけを読み直して条件を古いまま残す事はない）。どちらかが成り立たない時と、どちらかの条件が分からない時は `unknown`（未確認の側）にして、`calibrationMark` の行・図面の組の `state/composed-on-unchecked-calibration.json`・ログ `composed_on_unchecked=1 mark_state=unknown` を出す。有効な条件が読めなかった時は、書いた道と同じログ `condition_reread=0` を 1 回出す。読めて、印が合成に使った条件の印だと確かめられなかった時は、ログ `condition_revision_matches=0` を 1 回出す（書いた道で、読み直した改訂が書いた改訂でなかった時と同じ語。どちらの場合も理由は出さない）。ここで言う期限は、合成に渡す 900 秒（`kRecalibrationSampleWindow`）で、撮影の 180 秒ではない。合成の期限が過ぎても印の決め方は変わらない（「期限か止めだけが立った図面の組」の期限は、撮影の 180 秒の側）。この場面だけを言う新しい文は無く、行の文は既存の「未確認の校正で合成しました」。`calibration` の行は書いた時だけ「新しい校正を読み直せなかったため」の文で、書かなかった時は流れの言葉（`quit` の文など）のまま。合成は止めず、`output` は出る
- 校正の元の組（マットの組）のメモリの札（`runId`・原画像の SHA-256・撮った時の条件と登録の地図の SHA-256）は、`state` に出さない

結果の行の `calibrationMark`・`calibration`・`calibrationRevision` の順と、16 行の上限で落とさない扱いは、下の「結果の行」。

### AF 枠の移動（任意の操作と押下。#351、#426）

撮影用アプリのカメラ別の画像の上で押した所へ、そのカメラの AF 枠を動かす。WPF が送るのは、カメラ・押した画像の番号とその大きさ・押した画素だけで、枠の位置・大きさ・命令の引数は送らない。画面の座標から JPEG の画素への換算は WPF がして、その先（本体の座標への換算・枠の範囲の丸め・命令の組み立て・送信）は全部 Agent が持つ。画面に出す文は Agent が 1 回だけ作り、WPF は作らない。組み込んでいない Agent は `afArea` を `UnsupportedOperation`、`MoveAfArea` を `UnknownPress` で断り、撮影用アプリはこの入口を出さない。`hello` と `state` は変えない。

#### `afArea`（読む）

欄を持たない（`payload` は `{}`。欄を足した要求は `UnexpectedField`）。何も変えない。答えの `resultCode` は `AfArea`。`payload` は `mergedHint` と `cameras`。

| 項目 | 中身 |
| --- | --- |
| `mergedHint` | つないだ映像の上で枠をどう動かすかを、画面が出す文。空にしない。つないだ映像の押下（下の「つないだ映像の AF 枠」）を組み込んでいない Agent は、合成の画像の上では動かせない事を言う（今の文）。組み込んだ Agent（`..._JOINED`）は「つないだ映像を押すと両台の AF 枠が動きます」を返す（`live_af_area.hpp` の `LiveAfJoinedHintText`）。ダブルクリックで AF も行うと言う文は、#456 でダブルクリックの AF を取り除いたため無い。欄の形は変えない |
| `cameras` | `hello` の `cameras` と同じ順で 1 台 1 要素（1〜8 台） |

`cameras[]` の要素は次の 9 項目（この順）。

| 項目 | 中身 |
| --- | --- |
| `alias` | 登録のカメラ名 |
| `frameNumber`・`frameWidth`・`frameHeight` | 下の 2 つの枠と、押下の `seenFrame` が指す画像の番号（1〜2,147,483,647）とその JPEG の大きさ（1〜1,024）。Agent がまだ画像を持たないカメラは 3 つとも 0 |
| `click` | `allowed`（真偽）と `reason`（文）。押せない時だけ `reason` に文が入り、押せる時は空。画像が無いカメラは押せない |
| `line` | AF 枠の移動の間にフォーカスの行へ出す文。空でもよい |
| `status` | AF 枠の状態の文。空でもよい |
| `reported` | カメラが報告した枠。`x`・`y`・`width`・`height` の画素。無い時は `null`。描く色は合焦の印で分ける（下の「つないだ映像の AF 枠」の「枠の色」） |
| `requested` | 頼んだ場所。同じ形。無い時は `null` |

- 枠は、その画像の中に収まる（幅・高さが 1 以上、右端と下端が `frameWidth`・`frameHeight` を超えない）。画像が無いカメラは枠も持たない
- 文は「文の決まり」に従う（カメラ名・時刻・日付・run ID・パスを含まない。512 バイトまで）
- 押せるかどうかは `state` の押下の表と別の読みで、間に状態が変わりうる。`click.allowed` が真でも、押した時にフォーカス系の押下の `code` で断られる事はあり、それは壊れた取り決めではない

#### `MoveAfArea`（押す）

欄は `press`・`pressId`・`cameraAlias`・`seenFrame`・`frameWidth`・`frameHeight`・`x`・`y` の順で、全部が要る（過不足は `UnexpectedField`）。

| 欄 | 範囲 |
| --- | --- |
| `cameraAlias` | `hello` の登録のカメラ名 |
| `seenFrame` | 押した時に画面に出ていた画像の番号。`afArea` の `frameNumber`（1〜2,147,483,647） |
| `frameWidth`・`frameHeight` | その画像の JPEG の大きさ（1〜1,024）。`afArea` の `frameWidth`・`frameHeight` |
| `x`・`y` | 押した画素。`0〜frameWidth − 1`・`0〜frameHeight − 1` |

- 読む順: (1) 押下の名前が表と任意の押下に無い（組み込んでいない Agent）→ `UnknownPress`。(2) 欄の組が違う → `UnexpectedField`。(3) 数が整数でない・範囲の外・画素が画像の外 → `InvalidFieldType`（範囲の外の数は、v3 のほかの所と同じく型の違いとして断る）。(4) `pressId` の形が違う → `InvalidPressId`。(5) `cameraAlias` が登録に無い → `UnknownCameraAlias`
- 受けた答えは `PressAccepted` で、頼みの欄をそのまま返す。枠が動いたかどうかは次の `afArea` で読む
- 帳簿: `pressId` はフォーカス系の押下の表（65,536 件）に入れる。満杯の時は `PressIdTableFull`
- 断りの `code` は `AutoFocus`・`FocusNear`・`FocusFar` と同じ 4 つ（`liveNotRunning`・`captureRunning`・`settingsWriteHold`・`focusUnavailable`）だけで、新しい符号は作らない。文は `hello` の `pressRefusals` を `code` で引く
- 押した時に画像が古くなっていた時は、断らない（新しい符号は作らない）。Agent は `seenFrame` を今の画像の番号と比べず、そのカメラの一番新しい frame の header で位置を作る（開発用の窓のクリックと同じ）。押した画像の大きさがその frame の JPEG と違う時と、header が古い時（`LiveAfBoundsMaxAge` 以上）は、押下を受けて（`PressAccepted`）何も送らず、そのカメラの行の文で理由を言う。header が使えない時も同じで、文は「AF 枠の位置が分からない」旨（`wpd_product_live_af_area.hpp` の `ProductLiveAfAreaReadClick`・`ReserveProductLiveAfAreaOn`）
- `focusUnavailable` で断るのは、そのカメラがライブで動いていない、［自動調整］の推定を頼んだ後か推定の途中、MF か AF-S・AF-F 以外のモード、そのカメラで操作の予約か実行が残る、本体が前に枠の移動を断った（次にライブを始めるまで受けない）、画素から位置が作れない、予約が取れない時
- 押下は、人が撮影用アプリのカメラ別の画像を押した時だけ送る。担当は、UI の自動操作・合成した窓メッセージ・スクリプトで押さない。カメラ無しの試験だけが合成した入力を送る

### つないだ映像の AF 枠（任意の操作と押下。#442）

撮影用アプリのつないだ映像の上の 1 点で、両台の AF 枠を動かす。WPF が送るのは、押したつないだ映像の画素とその絵の番号・位置の番号・大きさだけで、カメラの名も、カメラごとの点も、命令の引数も送らない。つないだ映像の点からカメラごとの点を求める事（その絵を描いた計画の表を引く・向きを戻す・縮めた倍率を戻す）、送る決め、画面の文は、全部 Agent が持つ。カメラごとの移動は、上の `MoveAfArea` と同じ予約の入口を、カメラごとに 1 回ずつ通る。枠を動かした後に AF を送る事はない。

ダブルクリックの AF（#442）は、#444（2026-12-10 の所有者の決定。ADR-0050 の「所有者の要件と決定」の 16）で取り下げ、2026-12-12 の所有者の「要らないコードは消してよい」を受けて #456 で取り除いた。取り除いた物は、押下 `FocusAfterJoinedMove`（欄・2 秒の受ける間・答えの取り決めと、C++・C# の読み書き）、組み立ての option `A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED_FOCUS`、その見本（`tests/fixtures/wpd-camera-agent-v3/` の `af-area-joined-press-focus*`・`af-area-joined-focus-*`）と試験。`FocusAfterJoinedMove` は取り決めの押下の名ではなくなり、どの Agent も知らない押下（`UnknownPress`）として断る（欄の過不足や `pressId` の形を見る前に断る）。古い Agent も古い画面も、新しく送られる物・受ける物は無い（`hello` の押下の表は元から `FocusAfterJoinedMove` を含まず、押下の名は文字列のまま。内部の数値の並びが 1 つ詰まるだけで、線の上には出ない）。ダブルクリックの 2 回目・3 回目は何も送らない（`MainWindow.xaml.cs` の ClickCount の決め）。枠の位置での AF は、撮影用アプリの Ctrl+F（2 台とも）か、#455 のカメラごとの AF のボタン［左AF］［右AF］（1 台だけ）、#456 の［両方AF］（Ctrl+F と同じ）で頼む（上の「フォーカスを組み込んだ Agent と、組み込んでいない Agent」の後の段落）。

| option | 組み込む物 | 組み込んでいない Agent の答え |
| --- | --- | --- |
| `A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED`（`A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA` が要る） | `afAreaJoined`・`MoveAfAreaJoined` | `afAreaJoined` は `UnsupportedOperation`、`MoveAfAreaJoined` は `UnknownPress` |

既定 OFF。組み込んでいない時、撮影用アプリはこの入口を出さない。`hello`・`state`・`afArea` の欄は変えない（`afArea` に欄を足すと、古い画面が読めずに止まるため）。

#### `afAreaJoined`（読む）

欄を持たない（`payload` は `{}`。欄を足した要求は `UnexpectedField`）。何も変えない。答えの `resultCode` は `AfAreaJoined`。`payload` は次の 9 項目（この順）。

| 項目 | 中身 |
| --- | --- |
| `frameNumber` | 今画面に出ているつないだ映像の絵の番号（1〜2,147,483,647）。押下の `seenFrame` が指す物 |
| `placementSerial` | その絵を描いた位置の番号（0〜9,007,199,254,740,991。JSON の数が正確に持てる最大の 2^53 − 1）。押下の `seenSerial` が指す物 |
| `frameWidth`・`frameHeight` | その絵の大きさ（1〜1,024。合成ライブ画像の上限と同じ） |
| `click` | 1 回目のクリック（`MoveAfAreaJoined`）を送れるか。`allowed`（真偽）と `reason`（文）の 2 つ（この順）。押せない時だけ `reason` に文が入る。絵が無い時は押せない |
| `focus` | 取り下げたダブルクリックの 2 回目を送れるか、の名残の欄。同じ形（`allowed` と `reason`）。Agent はいつも `allowed` を偽にし、`reason` に「この版では、つないだ映像で動かせるのは枠だけです。AF は行いません」を入れる（#456 で 2 回目の押下を取り除いた後も、答えの形を変えないために欄を残した）。画面はこの欄を使わない。欄を消すのは答えの形を変える事なので、古い画面との取り決めを決め直してからにする（※未決） |
| `line` | フォーカスの行へ出す文。押下で枠が動いた時の文か、押した絵が今の絵と違った時の文。空でもよい |
| `requested` | 押した位置の□。`x`・`y`・`width`・`height` のつないだ映像の画素。無い時は `null`。大きさは最初のカメラの `reported` と同じ（無い時は絵の短い辺の 1/20、最小 4 画素）で、絵の中に切り詰める。押してから 10 秒（`LiveAfRequestShown`）の間、押した絵が今の絵と同じ時だけ出す |
| `cameras` | `hello` の `cameras` と同じ順で 1 台 1 要素（1〜8 台） |

Agent にまだ絵が無い時は、`frameNumber`・`placementSerial`・`frameWidth`・`frameHeight` が 4 つとも 0 で、`requested` と各カメラの `reported` は `null`。

`cameras[]` の要素は次の 5 項目（この順）。

| 項目 | 中身 |
| --- | --- |
| `alias` | 登録のカメラ名 |
| `reported` | そのカメラが報告した枠を、つないだ映像の画素へ写した矩形。同じ形。無い時と、絵の外に出る時は `null` |
| `focusMark` | 本体の合焦の印。真（有る）・偽（無い）・`null`（header が使えない・古い）。`reported` が `null` の時は必ず `null`（同じ header から作るため） |
| `line` | そのカメラの文。いつもは `afArea` の同じカメラの `line`。押してから 10 秒の間は、押下がそのカメラについて言う文（端へ寄せた・写っていないので動かさない・絵が変わった）に替わる。空でもよい |
| `reason` | そのカメラを今押せない理由。押せる時は空 |

- 矩形は絵の中に収まる（幅・高さが 1 以上、右端と下端が `frameWidth`・`frameHeight` を超えない）
- 文は「文の決まり」に従う（カメラ名・時刻・日付・run ID・パスを含まない。512 バイトまで）
- 押せるかどうかは `state` の押下の表と別の読みで、間に状態が変わりうる。`click.allowed` が真でも、押した時にフォーカス系の押下の `code` で断られる事はあり、それは壊れた取り決めではない
- 座標の写しは Agent が、その絵を描いた計画の表から作る（`live_composite_point.hpp`）。WPF は矩形をそのまま描く
- 書く所と読む所: `wpd_camera_agent_v3_af_area_joined.hpp`（C++ の答えと検証）、`src/m3/Foundation/Hardware/WpdCameraAgentProtocolV3AfAreaJoined.cs`・`WpdCameraAgentAfAreaJoinedV3.cs`（C#）

#### `MoveAfAreaJoined`（押す）

欄は `press`・`pressId`・`seenFrame`・`seenSerial`・`frameWidth`・`frameHeight`・`x`・`y` の順で、全部が要る（過不足は `UnexpectedField`）。`cameraAlias` は無い。

| 欄 | 範囲 |
| --- | --- |
| `seenFrame` | 押した時に画面に出ていたつないだ映像の絵の番号。`afAreaJoined` の `frameNumber`（1〜2,147,483,647） |
| `seenSerial` | その絵を描いた位置の番号。`afAreaJoined` の `placementSerial`（0〜9,007,199,254,740,991） |
| `frameWidth`・`frameHeight` | その絵の大きさ。`afAreaJoined` の大きさ（1〜1,024） |
| `x`・`y` | 押した画素。`0〜frameWidth − 1`・`0〜frameHeight − 1` |

- 読む順は `MoveAfArea` と同じ（`UnknownPress` → `UnexpectedField` → `InvalidFieldType` → `InvalidPressId`）。範囲の外の数は `InvalidFieldType`。`cameraAlias` を足した押下は `UnexpectedField`。`x`・`y` は、Agent 自身が描いた絵の大きさで範囲を見てから、表の添字に使う
- カメラごとの決め: 押した点を写しているカメラは、その点へ。写していないカメラは、つないだ映像の同じ行で継ぎ目の側へたどり、そのカメラが写している一番近い列の点へ寄せる。表の外の値はそのまま使わない。同じ行にそのカメラが写す所が無ければ、そのカメラは動かさず、理由の文を出す
- 両台の点を先に求めてから、`hello` の順に 1 台ずつ予約する。片方の予約が取れても、もう片方が取れない時に取り消さない
- 押下を受けて（`PressAccepted`）何も送らない時: 押した絵の `seenSerial` か大きさが今の絵と違う（`seenFrame` は比べない）。文は答えの `line` の「つないだ映像の位置が変わったため、枠は動かしません。もう一度押してください」。両台とも写す所が無い・カメラの画像の大きさが絵を描いた時と違う・カメラの側の読みで送らなかった時も、受けて何も送らず、各カメラの `line` で理由を言う。新しい符号は作らない
- `focusUnavailable` で断る時: どのカメラも予約が取れず、どのカメラも文で答えなかった時（両台とも MF・操作中・本体が前に断った・カメラの画像が無い、など）。今画面に絵が無い時、登録が 2 台でない時、［自動調整］の推定を頼んだ後か推定の途中の時も同じ
- 1 回の押下で、カメラごとの移動は多くて 1 回。並べて待たせない。送り直さない
- 受けた答えは `PressAccepted` で、頼みの欄をそのまま返す。枠が動いたかどうかは次の `afAreaJoined` で読む
- 帳簿: `pressId` はフォーカス系の押下の表（65,536 件）に入れる。満杯の時は `PressIdTableFull`
- 断りの `code` は `MoveAfArea` と同じ 4 つ（`liveNotRunning`・`captureRunning`・`settingsWriteHold`・`focusUnavailable`）だけで、新しい符号は作らない（`wpd_camera_agent_protocol_v3.hpp` の `WpdAgentV3PressCodesOf`）
- 今の実装は登録が 2 台の時だけ受ける（3 台以上・1 台は `focusUnavailable`）。カメラの数を 2 に固定しない書き方（ADR-0045）に直すかは※未定

#### `FocusAfterJoinedMove`（取り除いた押下）

ダブルクリックの 2 回目に送る押下だった（#442）。#444 で取り下げ、#456 で取り除いた（上の「つないだ映像の AF 枠」の 2 段落目）。欄・2 秒の受ける間・答えの取り決めはもう無い。この名の押下が来たら、Agent は `UnknownPress` で断る。

#### 枠の色と、カメラごとの合焦の印

- つないだ映像の上で、押した位置の□は白の点線で描く。各カメラの本体が報告した枠は、本体の合焦の印で色を分ける。印が無い時は赤、有る時は緑、読めない時は灰
- 合焦の印は、ライブの frame の header の byte 48 の値が 1 でない時に「有る」と読む（`docs/WPD_PREVIEW_FOCUS.md` の #426 の段 1）。この印は本体の報告で、光学的にピントが合っている事の保証ではない
- 「カメラごと」の表示の `reported` の枠も、同じ色分けにする。今の `afArea` の答えには欄を足せない（足すと古い画面が読めずに止まる）ので、カメラごとの合焦の印は `afArea` とは別の読み `afAreaMarks`（下）で取る。「カメラごと」の表示で押した位置（`afArea` の `requested`）は、つないだ映像の□とそろえて白の点線で描く（※仮定。所有者にはまだ聞いていない）
- 色を決めるのは画面の側で、Agent は印（有る・無い・読めない）を返すだけ。文の中で印を「ピントが合った」と言わない

#### `afAreaMarks`（読む）

欄を持たない（`payload` は `{}`。欄を足した要求は `UnexpectedField`）。何も変えない。押下は無い。カメラへは何も送らず、Agent が手元に持つ各カメラの header を読むだけ。答えの `resultCode` は `AfAreaMarks`。`payload` は `cameras` だけ。

```json
{"cameras":[{"alias":"CAM-A","frameNumber":21,"focusMark":true},{"alias":"CAM-B","frameNumber":0,"focusMark":null}]}
```

`cameras[]` は `hello` の `cameras` と同じ順で 1 台 1 要素（1〜8 台、`alias` の重複なし）。要素は次の 3 項目（この順）。座標・枠の大きさ・header の生の値・文は入れない。

| 項目 | 中身 |
| --- | --- |
| `alias` | 登録のカメラ名 |
| `frameNumber` | 印を出した header の frame の番号（1〜2,147,483,647）。同じ frame の間は、`afArea` の同じカメラの `frameNumber` と同じ番号。使える header が無い時は 0 |
| `focusMark` | 本体の合焦の印。真（有る）・偽（無い）・`null`（読めない）。`null` なのは `frameNumber` が 0 の時だけで、印がある時の `frameNumber` は 1 以上 |

- `frameNumber` が 0・`focusMark` が `null` になるのは、そのカメラがライブで動いていない、まだ frame を読んでいない、header が使えない、header が古い（`LiveAfBoundsMaxAge` 以上）時
- 画面は、`afArea` の枠をこの印で塗るのを、同じカメラの `frameNumber` が 2 つの答えで一致した時だけにする（別の frame の印で塗らないため）。一致しない時にどの色で描くかは、画面の側の変更で決める（※要確認）
- 載る版: `A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA` が ON の Agent（AF 枠の移動と一緒に入る。専用の option は無い）。ほかの版は `UnsupportedOperation`。古い画面はこの操作を読まないので影響は無い。`afArea` の答えのバイトは変わらない
- 書かない物（Agent が送らない・client が信用しない）: カメラ数が 1〜8 の外、`hello` と違う順・違う数、`alias` の重複、範囲の外の `frameNumber`、`frameNumber` が 0 で印がある答え、`frameNumber` が 1 以上で印が `null` の答え（最後の 1 つは C# の読み手が拒む。C++ の検証の食い違いは下の「決めていない所」）
- 書く所と読む所: `src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_af_area_marks.hpp`（C++ の答えと検証）、`wpd_product_live_af_area_session.hpp` の `ProductLiveAfAreaMarksOf`（Agent が印を作る所）、`src/m3/Foundation/Hardware/WpdCameraAgentAfAreaMarksV3.cs`・`WpdCameraAgentProtocolV3AfAreaMarks.cs`（C#）。見本は `tests/fixtures/wpd-camera-agent-v3/af-area-marks*.json`

#### 共通の決まり

- 押下は、人が撮影用アプリのつないだ映像を押した時だけ送る。担当は、UI の自動操作・合成した窓メッセージ・スクリプトで押さず、ダブルクリックもしない。Ctrl+F の `AutoFocus` も、合成したキーで送らない（#444）。［左AF］［右AF］の `AutoFocus` も、画面の自動操作で押さない（#455）。カメラ無しの試験だけが合成した入力を送る
- ログに、つないだ映像の点とカメラごとの座標を並べて書かない（並べると、映像と写真の対応 `S` に近い物が読めるため）
- 0x9205 と 0x90C1 を作る所と許す所（`BuildLiveAfAreaRequest`・`AdmitAfArea`・`BuildLiveFocusRequest`・`AdmitFocus`）は変えない
- 実機では※未確認: 0x9205 が D810 で効くか、端へ寄せた位置を本体が断るか、両台へほぼ同時に送る事、移動の直後に AF を送る事

### 片台の撮影（任意の操作と押下。#351）

撮影用アプリで、1 台だけを撮る。画面に出すボタンの文と、そのボタンが撮るカメラは Agent が 1 回だけ作り、WPF は作らない。撮る・保存する・結果を作る流れは両台の撮影（`CapturePair`）と同じ道を通り、押下の判定（ライブ・撮影の途中・止め・設定の書き込み・見ていた serial）と断りの符号も同じ。違うのは、撮るのが 1 台である事、結果が合成を持たない事、そして合成が描けているかを待たない事だけ（開発用の窓の片台のボタンも合成を見ずに押せる。体の映像が新しく届いていれば押せる）。組み込んでいない Agent は `oneCameraCapture` を `UnsupportedOperation`、`CaptureOne` を `UnknownPress` で断り、撮影用アプリは片台のボタンを出さない。

#### `oneCameraCapture`（読む）

欄を持たない（`payload` は `{}`。欄を足した要求は `UnexpectedField`）。何も変えない。答えの `resultCode` は `OneCameraCapture`。`payload` は `cameras` だけ。

| 項目 | 中身 |
| --- | --- |
| `cameras` | 片台の撮影を頼めるカメラ。1 台 1 要素で 1〜8 台。`hello` の `cameras` の順の部分列（並べ替えない・同じカメラを 2 度書かない・登録に無いカメラを書かない）。頼めないカメラは書かない。ライブを始めた時に見つからなかった登録の本体も書かない（#460。下の「#460 カメラが 1 台だけの時」） |

`cameras[]` の要素は次の 3 項目（この順）。

| 項目 | 中身 |
| --- | --- |
| `alias` | 登録のカメラ名 |
| `button` | そのカメラのボタンの文。空にしない。512 バイトまで。時刻・日付・run ID・パスを含まない。カメラ名は書いてよいが、**自分のカメラ名だけ**を 1 回以上書く（別のカメラ名・大文字小文字の違う名・名前の無い文は断る）。名は `CAM-` に ASCII の英字 1 字が続く形で、文のどの位置から始まる名も数える（`CAM-CAM-A` は `CAM-C` と `CAM-A` の 2 つ。ASCII 以外の字は名の一部にならない）。ボタンは「どのカメラを撮るか」を言う唯一の所なので、名前を持つ |
| `capture` | そのボタンを今押せるか。欄は `allowed`（真偽）と `reason`（文字列）の 2 つだけ（この順）。`allowed` が真の時 `reason` は空、偽の時は空にしない（`state` の `presses[]` と同じ約束）。`reason` は 512 バイトまで・時刻・日付・run ID・パスを含まず、**カメラ名を含まない**（`state` の押せない理由と同じ規則）。判定は押下 `CaptureOne` を受ける時の判定と同じ関数が作り、`reason` は同じ状況で `CapturePair` の行（`state.capture.allowed`）が言う文と同じ（新しい文は作らない） |

- 押せるかどうかと、押せない理由は、1 台ごとに `capture` で言う。`state` の `presses[]` の `CapturePair` の行は合成の準備を待つので、片台のボタンの判定には使わない（合成が描けていなくても片台は撮れる）。今の判定はカメラによらないので、どのカメラの `capture` も同じ値になる。カメラごとに違う判定（片方のカメラだけ止めが立つ等）が要る時も、形はこのまま（符号は 17 のまま）
- 押下を受ける判定は、`CapturePair` と次の点だけが違う。(1) 合成が描けているか（`compositeNotReady` の理由の 1 つ）を見ない。(2) 代わりに、2 台の体の映像がそれぞれ新しく届いているかを見る（#460 から: ライブを始めた時に見つかった本体の映像が、全部新しく届いているかを見る。2 台が見つかった時は今と同じ）。(3) 撮るカメラが `CAM-A`・`CAM-B` の登録の組でない時は `compositeNotReady`。ほかの断り（ライブ・撮影の途中・最初の止め・止めの記録・設定の書き込み・見ていた serial）は同じ符号で断る
- `compositeNotReady` が片台の押下に残る意味: ピント操作の予約中・実行中（理由の文はピントの行の文）、体の映像が新しくない、撮影の寿命が許さない、撮影の経路が組み込まれていない、登録の組でないカメラ、撮影の始めの確保に失敗、PC の空きが 1 組分に足りない（#469。理由の文は空きの文）。※要確認: この符号の共有の文（「つないだ映像がまだ今の位置で描けていません…」）は、合成と関係のない理由では言い足りない。新しい文は作らず、そのまま使う
- 画面の文の作り手は Agent だけ。下の文は見本の作り物で、本物の文は Agent が決める。答えの `capture.reason` を画面にそのまま出す

#### `CaptureOne`（押す）

欄は `press`・`pressId`・`cameraAlias`・`seenSerial` の順で、全部が要る（過不足は `UnexpectedField`）。

| 欄 | 範囲 |
| --- | --- |
| `cameraAlias` | `hello` の登録のカメラ名。`oneCameraCapture` の `cameras` に載せたカメラを頼む |
| `seenSerial` | 押した時に画面に出ていた C の `placementSerial`（`CapturePair` と同じ。0〜2,147,483,647。絵が無い時は `state.placement.serial`）。今の serial と等しい時だけ受ける |

- 読む順: (1) 押下の名前が表と任意の押下に無い（組み込んでいない Agent）→ `UnknownPress`。(2) 欄の組が違う → `UnexpectedField`。(3) `seenSerial` が整数でない・範囲の外、`cameraAlias` が文字列でない → `InvalidFieldType`。(4) `pressId` の形が違う → `InvalidPressId`。(5) `cameraAlias` が登録に無い → `UnknownCameraAlias`。(6) `pressId` が使用済み → `PressAlreadySeen`（表が満杯なら `PressIdTableFull`）。(7) 今の状態が許さない → `PressNotAllowed` と 7 つの符号のどれか
- 受けた答えは `PressAccepted` で、頼みの欄（`press`・`pressId`・`cameraAlias`・`seenSerial`）をそのまま返す。撮った結果は `state` の `capture` で読む
- 帳簿: `pressId` は制御の表（65,536 件）に入れる（下の「押下の印の表」）。`CapturePair` と同じ表なので、片台の撮影が連続して表を埋める事は両台の撮影の扱いと同じ
- 断りの `code` は `CapturePair` と同じ 7 つ（`liveNotRunning`・`captureRunning`・`seenSerialChanged`・`compositeNotReady`・`cameraHold`・`holdRecordUnreadable`・`settingsWriteHold`）だけで、新しい符号は作らない。文は `hello` の `pressRefusals` を `code` で引く。固定の 11 の押下の表・17 の符号・80 の見本の事例は変わらない
- 押下は、人が撮影用アプリの片台のボタンを押した時だけ送る。担当は、UI の自動操作・合成した窓メッセージ・スクリプトで押さない。カメラ無しの試験だけが合成した入力を送る

#### 撮らない側のカメラ（#458）

片台の撮影でも、撮らない側のカメラは撮影の前の確かめで 1 回だけ開き、知らせを読み、閉じる（#426 の借りる撮影では、開いているライブの接続で 1 回だけ確かめ、返す。この手順は飛ばさない。例外は、撮らない側がライブを始めた時に見つからなかった本体の時だけ。下の表の最後の行と「#460 カメラが 1 台だけの時」）。撮らない側にはシャッター・撮影の直前の再確認・取り込みを送らず、撮影の設定も読まない。撮影を止めるかどうかは、撮らない側について次のとおりに分ける。

| 撮らない側の答え | 撮影 |
| --- | --- |
| 準備中のまま・ピントが合っていない・ライブビューが止まり切っていない・ライブビューが止まっていた（`live_view_off`、#426 の借りる撮影だけ）・画質・画像サイズ・記録先 | 止めない。ただし、閉じた事を確かめられ、知らせを最後まで読め、点検の時に本体に画像が無く（`object_at_preflight`・`card_image` が偽）、の 3 つがそろう時だけ。そろわなければ止める |
| 知らせ（0xC101 ほか）・状態が落ち着かない・本体の確認・通信・接続の終了・期限・停止 | 止める（シャッター 0）。今までと同じ |
| 答えが無い: 撮らない側が、ライブを始めた時の探しで見つからなかった登録の本体（#460） | 止めない。その本体は開かず、何も送らず、読まず、止めの記録も作らない。撮影の前の確かめは撮る側の 1 回だけ。もとからある止めの記録は今どおり読み、どちらかの本体に止めがあれば撮影も断る。撮影の時に開けなかった本体は、この行に当たらない（今どおり失敗） |

- 片台の撮影は、左右の設定の決まり（2 台で違ってよい 5 項目以外の違い）を当てず、撮影の設定の承認の記録を読まない。結果に `settingsUnapproved`・`settingsWarning` の行は付かず、`state.settings` も変えない
- 撮る側のカメラは今までどおり: 撮る側の点検・再確認で断られた時、点検と再確認の間で設定が変わった時（`settingsMismatch`）、登録が変わった時か設定の書き込みの確かめが済んでいない時は、シャッターを送らずに止める
- 撮らない側の答えで止めなかった時、その台の `refusalLeft`・`refusalRight` の行は付けない（撮影は止まっていないため）。止めなかった事は Agent のログに `one_camera_other_tolerated` の 1 行で残す
- 止めの記録（保留）は両台とも今までどおり作り、撮らない側の止めは、点検で閉じて知らせを読めた時に解く。ただし、ライブを始めた時に見つからなかった本体には作らない（#460。開かない本体なので、止めを立てる理由が無い）。その本体のもとからある記録は書き換えない・動かさない・消さない

#### 結果の欄 `oneCamera`（`state.capture.result`）

片台の撮影の結果は、`result` の最後に欄 `oneCamera`（登録のカメラ名の文字列）を 1 つ足す。欄が無い結果は今までと同じ（9 項目のまま・同じ規則・同じ読み書き）。欄がある結果は、9 項目に加えて 10 項目目として持ち、次の規則をすべて守る。

| 規則 | 内容 |
| --- | --- |
| `kind` | 保存した時は `originalsOnly`、保存しなかった時（撮影の前の確かめで止まった・撮れなかった）は `none`。`composite` は取らない |
| `images` | `originalsOnly` は `role` が `original` で `cameraAlias` が `oneCamera` と同じ画像が**ちょうど 1 枚**。`none` は 0 枚。合成の画像は持たない。別のカメラの原画像は持たない |
| `choices` | `retake` だけ。`output`・`calibrate` は入れない（出力するものも校正する物も無い） |
| 合成の欄 | `warnings` は空、`seamColumn` は `null`、`record.gate`・`record.tolerance` は `null`、`record.decision` は `none`、`record.photoCorrection` は `not-given`、`record.overLine` は偽 |
| `rows` | 結果の行（`result`）に加え、行の種類 `noComposite`（合成を作らなかった事を言う 1 行）を置いてよい。行の種類は英字 1〜32 字の開いた集合で、一覧では照合しない。進みの行（`capture.rows` の `progress`）は今までと同じ |
| 画像の置き場 | 原画像の置き場の規則は両台の撮影と同じ（`runId` から決まりで作る）。結果にパスの欄は足さない |

- `none` と `originalsOnly` の分け方を欄 `oneCamera` の有無で決める理由: `kind` の 3 つの語は変えずに、片台の撮影が出せる結果（保存した・しなかった）を既存の語で言うため。欄が無い `originalsOnly` の規則（原画像の枚数・`calibrate` の選び・結果の行）は変えない
- 読み手は、`oneCamera` が登録のカメラである事、上の規則に外れない事、画像が 1 枚で別名が `oneCamera` と同じ事を確かめ、外れた結果は不正な答えにする（C++ の読み・書きと C# の読みの両方）。書き手も同じ規則に外れた結果は書かない

### 結果の画面の手直し（任意の操作と押下。#445）

撮影用アプリの結果の画面で、合成の位置を人が手で直し、保存した 2 枚の原画像から合成を作り直す。決まりは `docs/DECISIONS.md` の ADR-0050 の「所有者の要件と決定」の 17 と、`AGENTS.md` の #437 の項・ADR-0050 の項の (b)・(f)。位置合わせは自動が基本で、この部品は予備の入口。手直しの量・矢印の確かめ・文・合成は Agent が作り、WPF は押下を渡して答えをそのまま出し、画面に出ている版を出力する。作り直しはカメラに何も送らない。

任意の部品は 1 つの旗（`WpdAgentV3OptionalParts::result_adjust`）で、操作 `resultAdjust`、押下 `AdjustResult`、結果の欄 `revision` の 3 つを一緒に持つ。旗が立つのは、Agent が 2 台の撮影の道をつないでいる時（session の `SupportsResultAdjust()`）。持たない Agent は `resultAdjust` を `UnsupportedOperation`、`AdjustResult` を `UnknownPress` で断り、撮影用アプリは手直しの欄を出さない。`hello` の押下の表（11 個）・断りの符号の表（17 個）・`index.json` の `cases` の数は変えない。押下の名前・操作の名前・答えの名前の綴りは隣の任意の部品に合わせた（押下は PascalCase、操作は camelCase、答えの `resultCode` は `ResultAdjust`）。

#### `resultAdjust`（読む）

欄を持たない（`payload` は `{}`。欄を足した要求は `UnexpectedField`）。何も変えない。答えの `resultCode` は `ResultAdjust`。`payload` は次の 8 項目（この順）。

```json
{
  "runId": "run-111-1",
  "revision": 1,
  "available": true,
  "status": "idle",
  "adjustSerial": 3,
  "entered": "手直し: …",
  "rows": ["つなぎ目が合っていない時だけ、位置を手で直して作り直せます", "この手直しは、この 1 枚だけに使います。次の撮影には使いません"],
  "allowed": { "step": true, "reset": true, "remake": true, "keep": false }
}
```

| 項目 | 中身 |
| --- | --- |
| `runId` | `state` の `capture.result` の run。終わった結果が無い時は `null` |
| `revision` | 画面に出ている版。撮影そのものの合成は 1、作り直した版は 2〜999。`runId` と一緒に `null` |
| `available` | 手直しを出すか |
| `status` | `idle`（何もしていない）・`remaking`（作り直している）・`failed`（最後の作り直しが失敗した） |
| `adjustSerial` | 押下が送り返す番号（0〜2,147,483,647）。手直しの量・版・`status`・`available`・結果のどれかが変わった時と、矢印の確かめが終わった時（通っても断られても）に 1 進む。作り直しの経過の秒だけでは進まない |
| `entered` | 入れた量の文（`result_adjust_text::EnteredText`）。量が無い時は「手直し: なし」。`available` が偽なら空 |
| `rows` | Agent が作った文（16 行まで）。WPF は上から出すだけ |
| `allowed` | `{step, reset, remake, keep}`（この順。4 つとも必須。#471 で `keep` を足した）。各ボタンを今押せるか |

`rows` の中身:

| 状態 | `rows` |
| --- | --- |
| 結果が無い・撮影中・合成の無い結果（`originalsOnly`・`none`・片台の撮影・校正の撮影） | `[]` |
| 合成だが対象外（段が G1〜G3、撮影の時に位置が無かった、手の位置で手の基準の控えが無い、写真から直した位置でその記録が無い） | `[NotOfferedText()]`。`available` は偽 |
| 条件（校正）が撮影の時と違う | `[ConditionChangedText()]`。`available` は偽 |
| 出せる・何も起きていない | `[HeadingText(), OnlyThisSheetText()]` |
| 出せる・矢印の確かめ中 | `[HeadingText(), OnlyThisSheetText(), CheckingText()]` |
| 出せる・確かめで断られた直後 | `[HeadingText(), OnlyThisSheetText(), StepRefusedText(r)]`（ライブの手の押下が同じ断りに出す文） |
| 作り直し中 | `[HeadingText(), OnlyThisSheetText(), RemakingText(経過秒)]` |
| 作り直しに失敗 | `[HeadingText(), OnlyThisSheetText(), RemakeFailedText(f)]` |

`allowed`（`available` が真で `status` が `idle`・`failed` の時。押下の判定と同じ 1 つの関数が出す）:

- `step`: 矢印の確かめ中でなく、下の「押下を断る状態」に当たらない
- `reset`: 上に加えて、入れた量が 0 でない
- `remake`: 上に加えて、入れた量が、画面に出ている版を作った時の量と違い、次の版の番号が 999 以下
- `keep`（#471）: `step` の条件に加えて、矢印の確かめと待ちが空で、Agent が改訂を書く口を持ち、結果がその並び・向きの校正で作られていて（仮の条件ではない）、入れた量が 0 でない（1 回入れた後は、入れた時の量と違う）

答えが守る事（`CheckWpdAgentV3ResultAdjust`。書き手は破る答えを書かず、読み手は破る答えを不正な答えにする）:

1. `runId` と `revision` は両方あるか両方 `null`。`runId` は `run-<数字>-<数字>`、`revision` は 1〜999
2. `runId` が `null`: `available` は偽、`status` は `idle`、`entered` は空、`rows` は空、`allowed` は 3 つとも偽
3. `available` が偽: `status` は `idle`、`entered` は空、`allowed` は 3 つとも偽
4. `status` が `remaking`: `allowed` は 3 つとも偽
5. `adjustSerial` は 0〜2,147,483,647
6. `entered` と `rows` の各行は「文の決まり」に従う（512 バイトまで・カメラ名・時刻・日付・run ID・パスを含まない）。`rows` は 16 行まで

押せるかどうかは `state` と別の読みで、間に状態が変わりうる。`allowed` が真でも押下が下の符号で断られる事はあり、壊れた取り決めではない。

`OnlyThisSheetText()` は「この手直しは、この 1 枚だけに使います。次の撮影には使いません」（#456）。手直しを出せる答えの 2 行目に必ず入り、見出しの下・入れた量の文（`entered`）の上に出す文として決めた。対象外・条件が違う答えには入れない。

文の正本は `src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_result_adjust.hpp` の `result_adjust_text`（見出し・手直しの効く範囲・入れた量・確かめ中・断り・進み・失敗・対象外・条件が違う）。失敗の理由は 4 つの語だけ（`prior_changed`「保存した写真か記録が撮影の時と違います」、`composite_unavailable`「合成を作れませんでした」、`write_failed`「記録を書けませんでした」、`internal`「内部のエラーです（詳細はログ）」）で、例外の文（パスが入りうる）は画面に出さない。

#### `AdjustResult`（押す）

```json
{
  "press": "AdjustResult",
  "pressId": "a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5",
  "action": "step",
  "runId": "run-111-1",
  "seenAdjustSerial": 3,
  "direction": "right",
  "size": "fine"
}
```

| 欄 | 中身 |
| --- | --- |
| `action` | `step`（矢印 1 刻み）・`reset`（入れた量を 0 に戻す）・`remake`（保存した 2 枚から作り直す）・`keep`（今の位置を校正に入れる。#471） |
| `runId` | 押した時に画面に出ていた結果の run（`resultAdjust` の `runId`） |
| `seenAdjustSerial` | 押した時に画面に出ていた `resultAdjust` の `adjustSerial`（0〜2,147,483,647） |
| `direction`・`size` | `step` の時だけ。`StepPosition` と同じ 6 方向（`left`・`right`・`up`・`down`・`rotateCcw`・`rotateCw`）と 3 つの大きさ（`fine`・`coarse`・`pixel`。`pixel` は 1 px・0.05° の最小の刻み。表は v2 と共有、#471）。手の数への写し方もライブの `StepPosition` と同じ |

- 欄の組: `step` は `press`・`pressId`・`action`・`runId`・`seenAdjustSerial`・`direction`・`size`、`reset`・`remake`・`keep` は `press`・`pressId`・`action`・`runId`・`seenAdjustSerial`（この順）。量（px・度）・位置・条件の SHA-256・改訂の番号は線に載せない
- 読む順: (1) 押下の名前が表と任意の押下に無い（部品を持たない Agent）→ `UnknownPress`。(2) `action` が無い → `UnexpectedField`、文字でない → `InvalidFieldType`、3 つのどれでもない → `UnknownPress`。(3) 欄の組が `action` に合わない → `UnexpectedField`。(4) `pressId` が文字でない、`runId` が文字でないか run の形でない、`seenAdjustSerial` が範囲の外 → `InvalidFieldType`。`step` の `direction`・`size` が文字でない → `InvalidFieldType`、知らない値 → `UnknownDirection`・`UnknownStepSize`。(5) `pressId` の形 → `InvalidPressId`
- 受けた答えは `PressAccepted` で、頼みの欄を同じ順でそのまま返す。作り直しの押下は受けた所で答え、作り直しの終わりを待たない。進みと結果は次の `resultAdjust` と `state` で読む
- 確かめで断られた `step` も、押下としては `PressAccepted`。断りの文は次の `resultAdjust` の `rows` に出る（ライブの `StepPosition` と同じ）。量は変えず、端に丸めない
- 帳簿: `pressId` は手の刻みの表（`StepPosition`・`AutoAdjust` と同じ）に入れる（下の「押下の印の表」）
- 断りの `code` は既存の 3 つ（`captureRunning`・`seenSerialChanged`・`compositeNotReady`）だけで、新しい符号は作らない

押下の判定（上から見て、最初に当たった物を返す）:

| 順 | 状態 | 返す |
| --- | --- | --- |
| 1 | 準備の操作がカメラを押さえている、撮影の途中、校正の流れが断る、設定の書き込みの途中 | `captureRunning`（校正の符号をそのまま返さない） |
| 2 | 作り直しの途中、校正に入れている途中（`keep`）、または矢印の確かめの途中 | `captureRunning` |
| 3 | 結果が無い、`runId` が画面の結果と違う、`available` が偽（対象外・条件が違う） | `compositeNotReady` |
| 4 | `seenAdjustSerial` が今の `adjustSerial` と違う | `seenSerialChanged` |
| 5 | `step` | 受ける。確かめを Agent の排他の外で始める（確かめの間は 2 に当たる） |
| 6 | `reset` | 受ける。量が 0 なら何も変えない。0 でなければ 0 に戻す |
| 7 | `remake` で、量が画面の版を作った時と同じ | 受けて何も変えない |
| 7 | `remake` で、次の版の番号が 999 を超える | `compositeNotReady` |
| 7 | `remake` で、今の条件の SHA-256 が撮影の時の報告の条件と違う | `compositeNotReady`（以後 `available` は偽、`rows` は `ConditionChangedText()`） |
| 7 | `remake` で、版のフォルダがもう在る | `compositeNotReady`（その番号は使った事にして次へ進む） |
| 7 | `remake` を受ける | 版の番号 n を取る → 版のフォルダ `review-rNNNN` を排他で作る → 意図の記録 `state/revision-NNNN.json` を書く → 作り直しの係を起こす（期限は押した時刻から 180 秒）→ `status` を `remaking` に |
| 8 | `keep` で、上の `allowed.keep` の条件に当たらない、または今の条件が結果の条件と違うと分かっている | `compositeNotReady`（条件が違う時は以後 `available` は偽、`rows` は `ConditionChangedText()`） |
| 8 | `keep` を受ける | 下見で見せていた位置（確かめを通った位置）を、Agent の排他の外の係に渡す。係は、設定の置き場の有効な改訂を読み直し、結果の条件と同じである事・位置が条件の範囲の内である事・その位置で 2 台が用紙を覆う事を見てから、種類 `manual_adjustment` の改訂を 1 つ足し、読み直して確かめる。カメラへは何も送らない。`status` は `idle` のままで、途中は `allowed` が 4 つとも偽、`rows` に `KeepingText()` |

校正に入れる押下の終わり（#471）: 入った時は `rows` に `KeptText()` を出し、以後この結果の条件は新しい改訂として扱う（矢印・作り直し・もう一度入れる、が続けて使える）。ライブが動いているか機体を探している途中なら、その場でレーンを始め直して新しい改訂で描く。用紙の高さと傾きも合わせた位置（ライブの推定や写真からの補正の位置）の合成だった時は、係がその位置を、台の面の上でつなぎ目の真ん中が同じに描かれる姿勢に直してから改訂にする（改訂は用紙の面を持たない。高さの分は位置に入り、傾きの分は入らない）。入れた位置が描いていた位置からつなぎ目に沿って 0.5 px を超えて離れる所がある時だけ、`rows` に `KeepPositionOnlyText()` も出す。入らなかった時は `rows` に `KeepFailedText(f)` を出し、何も変えない。係が「条件が替わった」と答えた時は `available` を偽にして `ConditionChangedText()` を出す。どの終わりでも `adjustSerial` は進む。古い番号の `keep` は `seenSerialChanged`（`remake` と同じ、いちばん新しい番号だけ受ける）。

作り直しの終わり: 成功した時は、結果と `seamView` の答えを新しい版に替え、`revision` を n にし、`status` を `idle` に戻す。失敗した時は `status` を `failed` にし、`rows` に失敗の文を出す。前の版・版のフォルダ・意図の記録は残し、版の番号は使い直さない。期限の 180 秒を過ぎても合成は保存し、警告を出す（出力は止めない）。作り直しの記録の形と置き場は `docs/WPD_STILL_REVIEW.md` の「結果の画面での作り直し」と書式の文書の 4.16。

#### 作り直しの間の、ほかの押下

撮影の合成の途中（`composing`）の表には揃えない（`composing` は `StopLive` 以外を全部止めるが、作り直しの間もライブは使える）。`capture.status` は `ended` のまま。

| 押下 | 作り直しの間 |
| --- | --- |
| `StartLive`・`StopLive`・`StepPosition`・`ReturnToAutomatic` | 今までどおりに判定する |
| `CapturePair` | 止めの記録が読めない → `holdRecordUnreadable`、止めがある → `cameraHold`、それ以外 → `captureRunning` |
| `ReleaseCameraHold`・`ApproveCaptureSettings`・`AutoFocus`・`FocusNear`・`FocusFar`・`AutoAdjust` | `captureRunning` |
| `PrepareRecordingDestination`・`CameraSettings`・`Recalibration`（どの `action` も）・`MoveAfArea`・`MoveAfAreaJoined`・`CaptureOne` | `captureRunning` |
| `AdjustResult` | `captureRunning` |

- 上の符号は、どれもその押下の `code` の表（下の「`PressNotAllowed` の `code`」）にある
- `state` の押下の表（`presses[]`）と `capture.allowed` も、作り直しの間は上の表で埋める。断りの理由の文は `result_adjust_text::RemakingReasonText()`（「保存した 2 枚の写真から作り直しています（カメラは使いません）」）。`capture.allowed` は、撮影の止めの断りがあればそれを、無ければ `{false, captureRunning, RemakingReasonText()}`
- 任意の部品の答え（`afArea`・`afAreaJoined`・`calibration`・`oneCameraCapture`・`cameraSettings`・`recordingDestinationPreparation`）の「押せるか」も、作り直しの間は押せないと言う（※未実装の所あり。理由の文が `RemakingReasonText()` で足りるかは決めていない）
- 撮影用アプリは、作り直しの間は［出力する］と［撮り直す］を押させない（WPF の側の決め）

#### 結果の欄 `revision`（`state.capture.result`）

作り直した版の結果は、`result` の最後（`seamColumn` の後）に欄 `revision`（整数 2〜999）を 1 つ足す。版 1（撮影そのものの合成）と合成の無い結果には欄そのものが無い（9 項目のまま）。読み手が通す欄の組は「9 項目」「9 項目 + `oneCamera`」「9 項目 + `revision`」の 3 つ。`revision` は `kind` が `composite` の時だけで、`oneCamera` と同時には無い。`revision` は任意の部品の旗で絞らない（`oneCamera` と同じ）。

版 2 以上の結果の `rows` は、`unconfirmed` の行のすぐ後に種類 `revision` の行を 1 つ持つ（`capture_stage_text.hpp` の `AgentRevisionRowText`。「保存した 2 枚の写真から作り直した合成です（版 N）」）。手で直した位置の文は `registration` の行が今までどおり言う。

作り直した版の結果は、表示中の版が撮影の時に持っていた `calibrationMark`・`holdNotice`・`handNotice`・`settingsWarning` の行を引き継ぐ（#453・M-7。これらは撮影の合成の後に足される行で、作り直しの結果が自分では持たない）。`calibrationMark` は `revision` の行のすぐ後（`unconfirmed` のすぐ後に `revision` が来る上の決まりを動かさない）、ほかの 3 つは末尾に元の順で置く。同じ種類で同じ文の行が作り直しの結果にもうあれば足さない。行の数が上限の 16 に達している時は、`calibrationMark` を入れるために後ろから見て最初の消してよい行を 1 つ消し（`result`・`unconfirmed`・`revision`・`calibrationMark`・`calibration`・`calibrationRevision` は消さない）、ほかの 3 つは入る間だけ足す。引き継ぐ元は常に表示中の版なので、何度作り直しても行は残り、二重にならない。`liveHeld` は `state` の写しにだけ立つ行なので対象外。行の文は変えない。`liveClosedCapture`（#426）は、`settingsUnapproved` と同じ置き場と同じ扱いで引き継ぐ。

```json
"result": {
  "runId": "run-111-1",
  "kind": "composite",
  "cameraSide": "complete",
  "rows": [
    {"kind": "result", "text": "…"},
    {"kind": "unconfirmed", "text": "未確認　正式の校正がまだ無いため、品質の保証には使えません"},
    {"kind": "revision", "text": "保存した 2 枚の写真から作り直した合成です（版 2）"},
    {"kind": "registration", "text": "…"}
  ],
  "choices": ["retake", "output"],
  "warnings": [],
  "record": {},
  "images": [],
  "seamColumn": 16,
  "revision": 2
}
```

（`rows` の一部・`record`・`images` は略。形は `state-capture-composite` と同じ）

- 画面は結果を `runId` と版の組で採る。版が変わったら、その版の合成を確かめ直してから出す
- 押下は、人が撮影用アプリの結果の画面のボタンを押した時だけ送る。担当は、実機がつながっていてもいなくても、UI の自動操作・合成した窓メッセージ・スクリプトで押さない。カメラ無しの試験だけが合成した入力を送る
- 書く所と読む所: `wpd_camera_agent_protocol_v3.hpp`（操作・押下・`action`・`revision` の欄と検査）、`wpd_camera_agent_v3_result_adjust.hpp`（答えの型・検査・書き手・文）、`wpd_camera_agent_v3_response_reader.hpp`（読み手）、`wpd_camera_agent_v3_session.hpp`（判定と作り直しの係）、C# の `src/m3/Foundation/Hardware/WpdCameraAgentResultAdjustV3.cs`・`WpdCameraAgentProtocolV3ResultAdjust.cs`・`WpdCameraAgentClientV3.cs`（`IWpdResultAdjustClient`）。見本は `tests/fixtures/wpd-camera-agent-v3/result-adjust-*` と `state-capture-composite-revision`（`index.json` の別の節 `resultAdjust`）
- 状態: 取り決め・文・見本・C# の読み書き・画面は書いた。Agent の判定と作り直しの係も実装済み（`wpd_camera_agent_v3_session.hpp` の `PressAdjustResult`・`BeginRemake`、`wpd_camera_agent_v3_capture.hpp` の作り直しの部品）。この節は継ぎ目の取り決めを正として書いた。組み立てと試験は未実行（※未検証）。実機では確かめていない（※要確認）。作り直し 1 回の時間と、その間のライブへの影響は実機で測る

#### 続けて押した矢印（#446）

Issue #446 で、矢印（`action` が `step`）を続けて押した時に落とさず順に受ける形に変えた。決まりは `docs/DECISIONS.md` の ADR-0050 の「所有者の要件と決定」の 18。押下の名前・欄・`action`・断りの符号（3 つ）・`resultAdjust` の 8 項目と `status` の表は変えない。上の「押下の判定」の表から変わる所だけを書く。

状態: Agent の側（`wpd_camera_agent_v3_session.hpp`）と画面の側は書き、組み立ては通った（2026-12-11）。Agent の側の試験は流している最中で結果はまだ無い（※未検証）。画面の試験は未実行（※未検証）。実機では確かめていない（※要確認）。

- 待ち: Agent は、確かめている `step` の後ろに、受けた `step` を最大 10 個待たせ（`kResultStepQueueMax`）、確かめを 1 つずつ順に行う。各段は、その前の段までに入った合計に対して確かめる。確かめの途中でも、待ちが 10 個未満なら `step` は受ける（`PressAccepted`）。待ちが 10 個ある時に来た `step` は `captureRunning`（新しい符号は作らない）。待ちに入れた時も `adjustSerial` は 1 進む
- 捨てる: 範囲の外か確かめの断り（確かめを始められなかった時を含む）が出たら、待っている `step` を全部捨てる。端には寄せない。`resultAdjust` の `rows` は `StepsDroppedText(r, 捨てた数)` で、今の `StepRefusedText(r)` の後に同じ行で「（続けて押した残りの N 回は入れていません）」を続ける（別の行にはしない。捨てた数が 0 の時は今の `StepRefusedText(r)` と同じ文）。結果が替わった時・校正が変わった時・作り直しが始まった時も、待ちは捨てる（この時は文を出さない）
- 確かめの途中の文: `resultAdjust` の `rows` に、ライブの手の押下と同じ `LiveHandBusyText(待っている数)` を出す。下見（`resultPreview`）の `rows` には出さない
- 断りが見える前に押された矢印（Q11。2026-12-15 の所有者の答え「続けて押した後、カメラ用プログラムが待っていた押しを捨てた時にも、数が実際と合うように、知らせを 1 つ足してよい」→「はい」）: 断られた矢印の後ろに押された矢印は、Agent の待ちに入っている物（上の「捨てる」）のほかに、画面がまだ送っていない物と、断りが画面に出る前に押されて後から着く物がある。文の「N 回」を、そのどれも漏らさず・二重に数えずに合わせる。
  - 取り決めに足した形: **欄も操作も押下も足さない**。`resultAdjust` の答え（8 項目）・`hello`・断りの符号・`index.json` の `cases` と節は変えない。足したのは `AdjustResult` の `step` の `seenAdjustSerial` の使い方だけで、古い画面と新しい Agent、新しい画面と古い Agent のどちらでも、読み手が欄を拒む事は起きない
  - Agent の決まり: 確かめの断りを出した答えの `adjustSerial`（`refused_serial`）を控える。断りが出ている間（次の押下が受けられるか［元に戻す］・［作り直す］まで）に来た `step` が、`seenAdjustSerial` がそれより小さい答えを名指していたら、その押下は「断りが見える前に押された物」として、受ける（`PressAccepted`。断りの符号は出さない）が、確かめず、量に入れず、捨てた数に 1 足して `adjustSerial` を 1 進める。文は同じ `StepsDroppedText(r, 捨てた数)` で、数は待っていて捨てた分とこの分の合計になる。名指す番号が断りの答えの番号以上なら、新しい押下として今までどおり受ける。数えるのは Agent だけで、画面は数を作らない
  - 画面の決まり: 矢印の押下は、押した時に画面に出ていた答えの `adjustSerial` を名指す（待ちに入れた矢印も、送る時に読んでいる番号ではなく押した時の番号）。画面は文を読まず、断りを見て待ちを捨てる事もしない。待ちの矢印は 1 回ずつ順に送り、送り直さない。待ちに入れられなかった押下（待ちが 10 ある時）は送らず、どこにも数えない
  - 数え方: 押した矢印 = 入った矢印 + 断られた矢印 1 + 文の N（Agent が数えた捨てた数）+ 画面が待ちに入れられなかった押下。どの押下も 1 か所でだけ数える
  - 古い Agent（この決まりを持たない）: 断りの後に来た矢印を今までどおり新しい押下として受け、量に入れる。文の N は待っていて捨てた分だけで、今までと同じ。新しい画面を古い Agent につないでも壊れない（名指す番号が古いだけで、Agent は basis 以上なら受ける）
  - 古い画面（押す時に読んでいる番号を名指す）と新しい Agent: 数が合う範囲が狭いだけで壊れない（読んでいた番号が断りの答えより前なら数える、後なら新しい押下として入る）
  - 選ばなかった形: 「`resultAdjust` に捨てた数の欄を足す」は、読み手が欄の過不足を拒む（`ReadExactObject`）ため、古い画面が断りの答えを読めなくなる。足すなら任意の操作と `hello` の旗（`readSendsEnded`・`resultPreview` の形）が要るが、その形では数を文に合わせるために画面が数を足して文を作ることになり、画面が文を作らない決まり（ADR-0050 の (f)）に合わない。`rows` に新しい種類の行を足す形（`liveRows` の形）は、`resultAdjust` の `rows` に種類が無いので使えない
- 番号: Agent は `adjustSerial` のほかに、基準の番号（basis）を持つ。basis は、結果が替わった時・作り直しの始まりと終わり（書けなかった時を含む）・［元に戻す］の時・校正が変わった時に、`adjustSerial` を 1 進めてその値を写す（版が替わるのは作り直しの終わり、手直しの提供が無くなるのは校正が変わった時）。`step` と `reset` は `basis ≤ seenAdjustSerial ≤ adjustSerial` なら受け、外なら `seenSerialChanged`。`remake` は今のまま `seenAdjustSerial` が `adjustSerial` と等しい時だけ受ける（画面で見ていた量で作るため）。basis は線に載せない
- 判定の 2 行目（確かめの途中）: `step` は上の待ちの規則に替わる。確かめているか待ちがある間の `reset`・`remake` は今のまま `captureRunning`
- `allowed`: `step` は待ちが 10 個未満なら確かめの途中でも真。`reset`・`remake`・`keep` は確かめと待ちが空の時だけ真（`reset` は量が 0 でない時、`remake` は量と版の番号の条件も今のまま、`keep` は上の `allowed` の条件）
- 下見ができても `adjustSerial` は進めない（進めると［作り直す］が `seenSerialChanged` で断られるため）。下見は自分の番号 `previewSerial` を持つ（次の節）

### 結果の画面の手直しの下見（任意の操作。#446）

状態（2026-12-11）: 取り決め、C++ と C# の codec（依頼・答え・検査・書き手・読み手・文）、見本、Agent の係（session・dispatcher・capture）、画面は書き、組み立ては通った（C++ はカメラ用プログラムと試験の全体、C# は FoundationTests と OperatorShellTests。エラー 0）。試験のうち、つなぎ目の描き方を分ける前と同じ絵になる事（`m2_seam_blend_split_contracts`）と合成・色合わせの今ある 5 本は、まとめ役が流して通ったと報告した（コマンドと出力はこの文書に写していない。※未検証）。下見の絵と作り直しの絵の一致（`still_review_registration_contracts`）とカメラ用プログラム側の試験は流している最中で、結果はまだ無い（※未検証）。窓の試験は未実行（※未検証）。実機では確かめていない（※要確認）。下見が出るまでの秒数と作り直しの秒数は実機で測っていない（※要確認）。

手直しの欄を開いている間、矢印を押すたびに、つなぎ目の 3 か所（上・中・下）を原寸で描き直して画面に出す。合成の全体と保存は［作り直す］（`AdjustResult` の `remake`）の時だけ。決まりは `docs/DECISIONS.md` の ADR-0050 の「所有者の要件と決定」の 18 と、`AGENTS.md` の #437 の項（#446 の文）。

- 描く元: 保存した 2 枚の原画像。カメラにもライブの映像にも触らない。位置は［作り直す］と同じ関数（`WpdAgentRemakePositionOf`）で根の位置に手直しの合計を足した物。合成の書き手への要求は［作り直す］と同じ 1 か所（`wpd_camera_agent_v3_capture.hpp` の `RemakeCallOf`）で作り、Agent の合成の書き手の呼び出し（`ComposeAgentPair`）を、何も書かずに要求だけを組み立てる形で通す
- 描き方: ［作り直す］と同じ段 4 と同じつなぎ目の描き方（m2 の `DrawRemakePreview`）で、3 か所の矩形だけを描く。混ぜ方の計画は全体で測ってから矩形を描く。つなぎ目の判定・写真からの直し・書き出し・記録は走らせない。描く糸の数は論理プロセッサの数から 2 を引いた数（1 以上。ライブの映像の分を残すため）で、画素は糸の数で変わらない
- 一致: 下見の画素（JPEG にする前）は、同じ位置で［作り直す］が保存する合成の同じ矩形とバイトで同じ。これを試験（`still_review_registration_contracts`）で固定する（試験は書いた。結果はまだ無い ※未検証）。例外は、手直しの合計が 0 で根の位置が手で決めた物でなく、条件が写真からの直しに使う最小のつなぎ目の差を持つ時で、作り直しで写真からの直しが働くことがある（下見は判定も写真からの直しも走らせないので、作り直しの絵と違いうる）。その時、m2 は `photo_correction_may_differ` を真にし、下見は `PhotoCorrectionMayDifferText()` の行を出す
- 書かない物: 記録（`review-rNNNN` を含む）・出力のフォルダ・報告・設定。下見の画像は保存せず、出力にも品質の根拠にも使わない。ログには 1 回の描画ごとに数だけの 1 行（`result_preview_ms` で始まり、読み込み・段 4・計画・矩形・JPEG の各ミリ秒、糸の数、読み込んだ写真が持つ MB）を書く。run・パス・ハッシュ・位置は書かない
- 矩形: 画面に出ている版の `seamView` の `crops`（上・中・下）と同じ場所・同じ大きさ。`seamView` に 3 つそろっていない時は `failed`（`internal`）
- 読み込み: 保存した 2 枚を読み込むのは、矢印（または［元に戻す］）の押下を Agent が受けて、量が画面の版の量と違った最初の時だけ。`state`・`resultAdjust`・`resultPreview` を読む操作では読み込みを始めない。読み込みの時に、［作り直す］と同じ照合（2 枚の写真と最初の合成の記録の SHA-256）をする。違えば `failed`（`photos_changed`）
- 後勝ち: 走る下見の仕事は 1 本だけ。描いている間に量が変わったら、終わった絵は捨て、最新の量で 1 本だけ描き直す。古い量の絵は返さない

#### `hello` と任意の部品

任意の部品は旗 `WpdAgentV3OptionalParts::result_preview`。持つのは session の `SupportsResultPreview()` が真の Agent（手直し `resultAdjust` を持ち、切り抜きの JPEG の書き手 `result_preview_encoder` を渡された session。撮影用アプリのカメラ用プログラム `wpd_camera_agent_main.cpp` は、ライブのつないだ絵と同じ書き手 `AgentCompositeJpegOnLaneThread` を渡す）。止めている間の Agent も持たない側に倒す。持たない Agent は `resultPreview` を `UnsupportedOperation` で断り、撮影用アプリは下見を出さず、#445 のまま保存した版の切り抜きを出す。操作の表は末尾に `resultPreview` を足すだけ（C++ の `WpdAgentV3Operation::ResultPreview`）。押下の表（11 個）・断りの符号の表（17 個）・`AdjustResult` の `action`・`resultAdjust` の 8 項目と `status` の表・`seamView` の slot の表は変えない。新しい押下は無い。

#### `resultPreview`（読む）

```json
{ "slot": "middle", "previewSerial": 7 }
```

上は操作 `resultPreview` の依頼の欄だけを書いた（封筒の欄は他の操作と同じ。欄の名前は継ぎ目の決めで `slot`・`previewSerial` に固定した）。欄の順は `slot`・`previewSerial`。

| 欄 | 中身 |
| --- | --- |
| `slot` | `top`・`middle`・`bottom`（`seamView` の slot の表と同じ綴り）か `null`。`null` なら状態だけを返し、切り抜きを付けない |
| `previewSerial` | 欲しい下見の番号（0〜2,147,483,647）。切り抜きは、この番号が今の下見の番号と同じ時だけ付く |

- 何も変えない（読み込みも描画も始めない）
- 欄の過不足は `UnexpectedField`、型の違い・範囲外・知らない slot の名前は `InvalidFieldType`（C で決めた。断りの符号の表は増やさない）

答えの `resultCode` は `ResultPreview`。`payload` は次の 6 項目（この順）。

```json
{
  "runId": "run-111-1",
  "revision": 1,
  "previewSerial": 7,
  "status": "shown",
  "rows": ["下見です。まだ保存していません（出力されるのは版 1 のままです）。［作り直す］を押すと、この位置で合成を作って保存します"],
  "crop": {
    "slot": "middle", "left": 3200, "top": 2136, "width": 481, "height": 640,
    "seamIndex": 240, "label": "…", "frameBytes": 123456, "frameBase64": "…"
  }
}
```

（数は形を見せるための作り物）

| 項目 | 中身 |
| --- | --- |
| `runId` | 画面の結果の run。結果が無い時は `null` |
| `revision` | 画面に出ている（保存した）版。`runId` と一緒に `null` |
| `previewSerial` | 今の下見の番号。下見を描く量が新しく変わるたびに 1 進む（0〜2,147,483,647。上限に届いたらそこで止まる）。写真を手放しても番号は戻さない（古い番号が新しい絵を指さないため） |
| `status` | 下の 5 つのどれか |
| `rows` | Agent が作った文（16 行まで）。WPF は上から出すだけ |
| `crop` | 切り抜き 1 枚か `null`。付く条件は下 |

`status` の 5 つ:

| `status` | いつ | `rows` |
| --- | --- | --- |
| `none` | 下見が要らない。撮影の最中か結果が無い、合成の無い結果、手直しの対象外、校正が変わった、量が画面の版の量と同じ、作り直しの最中、写真を手放してからまだ押下が無い | 撮影の最中か結果が無い時と、合成の無い結果の時は `[]`（行を出さない）。校正が変わった時は今の `ConditionChangedText()`。それ以外は `[SavedText(版)]` |
| `loading` | 保存した 2 枚を読み込んでいる | `[LoadingText()]`。同じ結果で 2 回目からの読み込みは `[ReloadingText()]`（2本目） |
| `drawing` | 下見を描いている（量が変わってまだ描き始めていない時を含む） | 前の下見が無い時は `[DrawingText(false)]`、前の下見を持っている時は `[DrawingText(true)]` |
| `shown` | 番号 `previewSerial` の 3 枚がそろっている | `[ShownText(保存した版)]`。写真からの直しの例外の時は 2 行目に `PhotoCorrectionMayDifferText()` |
| `failed` | 描けなかった | `[FailedText(理由)]` |

矢印の確かめの途中の文 `LiveHandBusyText(待ちの数)` は、`resultAdjust` の `rows` に置き、下見の `rows` には置かない（上の「続けて押した矢印」）。

`crop` が付く条件は 3 つすべて: `status` が `shown`、依頼の `previewSerial` が今の `previewSerial` と同じ、`slot` が `null` でない。違う番号の絵は決して返さない。

`crop` の欄:

- 位置の欄（`slot`・`left`・`top`・`width`・`height`・`seamIndex`・`label`）は `seamView` の `crops` の 1 つと同じ型（`WpdAgentV3SeamViewCrop`）。`label` は `seamView` と同じ文
- `frameBytes`・`frameBase64`: 下見の JPEG。262,144 バイト（`kWpdAgentMaxFrameBytes`）以下、長い辺 1,024 以下。`width`・`height` は JPEG の大きさと同じ（Agent は描いた矩形の大きさが `crops` の大きさと同じ事を確かめてから JPEG にする。codec は JPEG を開かない）。検査は `frame` の画像と同じ（先頭 `FFD8`・末尾 `FFD9`・大きさ・辺）
- 品質: ライブのつないだ絵と同じ書き手で 1 回だけ JPEG にする。画質を段階的に下げて書き直す処理は入れていない。262,144 バイトか辺の上限を超えた切り抜きは `failed`（`internal`）になる（※要確認: 実際の切り抜きの大きさで超えるかは実機の写真で見ていない）

`failed` の理由は 3 つだけで、例外の文（パスが入りうる）は画面に出さない。

| 理由 | 文の（理由: ○○）の所 |
| --- | --- |
| `photos_changed` | 保存した写真が撮影の時と違います |
| `memory` | メモリが足りません |
| `internal` | 内部のエラーです（詳細はログ） |

`memory` は、読み込みか描画でメモリが取れなかった時。`internal` は、それ以外の例外のほか、描いた時の条件の SHA-256 が空の時、`seamView` の 3 か所がそろわない時、切り抜きが JPEG の上限を超えた時、仕事の糸を始められなかった時。ログの行は理由の符号（`photos_changed`・`memory`・`internal`）だけを書く。

答えが守る事（C++ の書き手と C# の読み手の両方に置く検査 `CheckWpdAgentV3ResultPreview`。書き手は破る答えを書かず、読み手は破る答えを不正な答えにする）:

1. `runId` と `revision` は両方あるか両方 `null`。形は `resultAdjust` と同じ
2. 結果が無い（`runId` が `null`）なら `status` は `none`、`rows` は空、`crop` は `null`
3. `crop` があるのは `status` が `shown` の時だけ
4. `rows` は 16 行まで、各行は「文の決まり」に従う（台の名前を入れない）
5. `previewSerial` は 0〜2,147,483,647
6. `crop` の画像は上の検査を満たし、位置の欄は `seamView` の範囲の検査を満たす
7. 知らない欄は拒む

読み方（WPF、`WpdCaptureStageViewModel`）: 手直しの欄が開いていて、手直しが提供され、保存した版の 3 か所の切り抜きが分かっている間、`state` の回ごとに `slot` を `null` にして 1 回読む。`shown` で番号がまだ受け取っていない物の時だけ、`top`・`middle`・`bottom` を 3 回読む。3 枚が同じ番号でそろってから、その番号の文と 3 枚を一度に替える。そろう前に新しい番号の文だけを先に出す事はしない。1 枚でも番号・slot・結果・大きさが違うか、読めない時は、前の 3 枚と文を残し、次の回に読み直す。答えが別の結果か版を名指す時は使わない。最初の読みが `UnsupportedOperation` なら、その Agent には二度と頼まず、#445 の形のまま。

上の「文と 3 枚を同じ番号の組で出す」所は、レビューを受けて画面の側で直した（2026-12-11。`SetPreviewAnswer` は、まだ絵を受け取っていない番号の `shown` の文を取り込まず、3 枚がそろった所で文と絵を一度に入れ替える）。窓の試験は未実行（※未検証）。

#### 文

文の正本は新しいヘッダ `wpd_camera_agent_v3_result_preview.hpp` の `result_preview_text`（と、捨てた数の文だけ `result_adjust_text`）。WPF は文を作らない。

| 関数 | 文 |
| --- | --- |
| `ShownText(saved_revision)` | 下見です。まだ保存していません（出力されるのは版 N のままです）。［作り直す］を押すと、この位置で合成を作って保存します |
| `DrawingText(false)` | 下見を描いています… |
| `DrawingText(true)` | 下見を描き直しています。いま見えているのは前の位置の下見です |
| `LoadingText()` | 保存した 2 枚の写真を読み込んでいます（初めの 1 回だけ）… |
| `ReloadingText()`（2本目） | 保存した 2 枚の写真をもう一度読み込んでいます… |
| `FailedText(failure)` | 下見を描けませんでした（理由: ○○）。保存した合成はそのままです |
| `SavedText(revision)` | 保存した合成（版 N）のつなぎ目です |
| `PhotoCorrectionMayDifferText()` | この位置で作り直すと写真からの直しが働くため、下見と少し違う合成になることがあります |
| `result_adjust_text::StepsDroppedText(result, dropped)` | （今の `StepRefusedText(result)` の後に）（続けて押した残りの N 回は入れていません） |

#### 撮影・作り直し・閉じる時

- 下見を始めない時: 撮影の準備・撮影・校正・設定の書き込みが動いている時、作り直しの最中、止めている時、結果が無い時と手直しの対象外の時。下見の仕事を始める前に毎回、校正の SHA-256 を確かめる（作り直しの始まりと同じ）。撮影の時と違えば手直しを提供しない形に変え（`ConditionChangedText()`）、待っている矢印を捨て、写真を手放す
- 走っている下見は途中で止めない。終わった時に古ければ捨てる。撮影は下見の仕事を待たずに進める
- 読み込んだ 2 枚を手放す時: 撮影の押下を受けて前の結果を片付けた時（その撮影が後で断られても戻さない）、校正の撮影の結果を出した時、結果（run か版）が替わった時、作り直しが始まった時、校正が変わった時、止める・閉じる時、最後に使ってから 5 分（`kResultPreviewIdleRelease`）使われなかった時。5 分の時だけは写真だけを手放し、下見の状態と出ている 3 枚の JPEG は残す。それ以外は下見も忘れ、次の押下まで下見を描かない。ただし、作り直しが失敗で終わった時は、入れた量が表示中の版の量と違えば、押下を待たずにその量の下見をもう一度描く（写真を読み直す。カメラへは何も送らず、書く物も無い。#453・L-8。2本目。状態は下の「#453 の 2 本目」）。手放した後に量が変わると、写真をもう一度読み込む（その結果で初めて読む時の文は `LoadingText()` の「初めの 1 回だけ」、同じ結果で 2 回目からの文は `ReloadingText()`。#453・L-10。2本目）
- 写真を持っている間のメモリは、2 枚を展開した分で約 200 MB（※推定。実機の写真で測っていない）
- 閉じる時は、カメラを閉じた後に、下見の読み込みと描画の仕事を待つ（作り直しの係と同じ）
- 作り直しは、下見の読み込みも絵も使わない。自分で読み、照合し、描く。作り直しが始まる時に下見の写真を手放すので、2 組を同時には持たない

#### 書く所と読む所

`wpd_camera_agent_protocol_v3.hpp`（操作・任意部品・依頼の欄 `preview_slot`・`preview_serial`・`resultCode`）、新 `wpd_camera_agent_v3_result_preview.hpp`（答えの型 `WpdAgentV3ResultPreview`・`WpdAgentV3ResultPreviewStatus`・`WpdAgentV3ResultPreviewCrop`・検査・書き手 `BuildWpdAgentV3ResultPreviewResponse`・文）、`wpd_camera_agent_v3_session.hpp`（`SupportsResultPreview()`・`ResultPreviewAnswer`・待ちと番号・下見の係 `AdvanceResultPreview`）、`wpd_camera_agent_v3_dispatcher.hpp`（`resultPreview` の受け口）、`wpd_camera_agent_v3_capture.hpp`（`RemakeCallOf`・`RemakePreviewCallOf` と、作り直しの元 `WpdAgentRemakeBasis` の `load_preview`・`draw_preview`）、`wpd_camera_agent_v3_capture_job.hpp`（その型）、`wpd_camera_agent_main.cpp`（切り抜きの JPEG の書き手）、m2 の `still_review.hpp`（`LoadRemakePreviewSource`・`DrawRemakePreview`）。C# は新 `WpdCameraAgentProtocolV3ResultPreview.cs`・`WpdCameraAgentResultPreviewV3.cs` と `WpdCameraAgentClientV3.cs`（`IWpdResultPreviewClient.ReadResultPreviewAsync`。答えの `crop` の `slot` と番号が依頼と違えば不正な答え）、撮影用アプリの `WpdCameraAgentLifecycleV3.cs` の `PressTrackingClient`（同じ入口を通す読み）、`WpdCaptureStageViewModel.cs`・`MainWindow.xaml`・新 `Themes/SeamCrops.xaml`（［詳細確認（継ぎ目・原寸）］の窓と同じ升の部品）。

### 結果の画面の間のライブ（任意の押下。#449）

状態（2026-12-11）: 実装と組み立ては済んだ。カメラなしの試験は、当たる分だけを 1 本ずつ流して緑（2026-12-11。`ctest -C Release -R <名前>` で `agent_stage3_capture_contracts`・`agent_stage3_session_contracts`・`agent_stage3_fixture_agreement_contracts`・`agent_stage3_capture_agreement_contracts`・`agent_stage4_session_contracts`・`agent_stage4_recalibration_contracts`・`wpd_camera_agent_protocol_v3_contracts`・`wpd_camera_agent_dispatcher_contracts`・`wpd_camera_agent_source_contracts`・`capture_stage_text_contracts` の 10 本が Passed、`A0CameraStitcher.M3.FoundationTests.exe` が 243/243 passed、`A0CameraStitcher.M3.OperatorShellTests.exe --wpd-result-live-hold` が PASS）。窓を開く試験（`--wpd-capture-screen`）は2026-12-11に1回流して `exit=0`・`PASS`（`hardwareOperations=0`）。実機は※未検証。この節は、実装の前に固めた取り決め（名・欄・答え・断り・行の種類）を正として書き、実装をそれに合わせた。

撮影用アプリの結果の画面が出ている間は、カメラのライブを止めたままにし、人が結果を片付けた時に 1 回だけ始める。カメラの熱を抑えるため。決まりは `docs/DECISIONS.md` の ADR-0050 の「所有者の要件と決定」の 19、変更表の `FR-LV-002` の行の追記（#449）と、`AGENTS.md` の ADR-0050 の項の (a)。ライブを始めるかどうかは Agent だけが決め、画面は［撮り直す］の押下を `DismissResult` で渡すだけ。手直し・下見・作り直し・出力はカメラを使わないので、今のまま動く。出力は止めない。

任意の部品は 1 つの旗（`WpdAgentV3OptionalParts::result_dismiss`、既定は偽）で、押下 `DismissResult` と結果の行の種類 `liveHeld` を一緒に持つ。旗が立つのは session の `SupportsResultDismiss()` が真の時（2 台の撮影の道をつないでいて、境界の値 `WpdAgentStage3Boundaries::hold_live_for_result` が真。撮影用アプリのカメラ用プログラムだけがこの値を真にする）。開発用プレビューは変えない（今どおり撮り終えた時にライブを戻す）。`hello` の押下の表（11 個）・断りの符号の表（17 個）・`state` の欄・読む操作・`index.json` の `cases` の数は変えない。

#### 撮り終えた時と、残した 1 回

部品を持つ Agent は、今撮り終えた時にライブを 1 回始めている所で始めず、その 1 回を結果の約束（以下、残した 1 回）として持つ。

| 撮影・場面 | 部品の無い Agent（今） | 部品を持つ Agent |
| --- | --- | --- |
| 両台撮影・片台撮影が完了（`cameraSide` が `complete`・止めなし・Close を確かめた） | 撮り終えた時に 1 回始める | 始めない。1 回を残す |
| 校正で決めた後（`use`・`useUnchecked`・`quit`）の合成を結果に出した | 合成が出た時に 1 回始める | 始めない。その合成の結果に 1 回を残す |
| 検査で止まった撮影（どちらの本体にもシャッターを送らずに止まった。止めの要求が無く、止めの記録が立たず、開いた接続と借りた接続を全部閉じた。#456・#426） | 撮り終えた時に 1 回始める | 完了した撮影と同じ。始めない。1 回を残す（［撮り直す］で映像が戻る） |
| シャッターを送ったが写真が無いと確かめられた撮影（送った全部のカメラでシャッターが受け付けられ、ピントが合わないと本体が答えたか、静かな失敗。止めが残らず、原画像を公開しておらず、止めの要求が無く、開いた接続と借りた接続を全部閉じた。撮影の途中で例外にならなかった。#466。2026-12-28 に承認。実機は※未検証） | 始めない | 検査で止まった撮影と同じ。始めない。1 回を残す（［撮り直す］で映像が戻る。`NoPhotographKeepsLive`） |
| 失敗・期限・止め・結果の分からない組・Close を確かめられなかった撮影、シャッターを送った（送った可能性がある）撮影（上の #466 の行を除く）、止めの記録が立った撮影 | 始めない。人が `StartLive` を押す | 変えない（1 回を残さない。片付けても始めない） |
| 校正のマットだけの撮影（1/2）の成功、校正の中止・`retake`、決めた後の合成が作れなかった時 | 1 回始める | 変えない（結果の画面が出ないので、すぐ始める） |

`retake` の選びを持たない結果には 1 回を残さない（離れられない結果でライブが止まったままにならないため）。

「検査で止まった撮影」の行の「止めの記録が立たず」は、本体の状態（ライブビュー・画質・画像サイズ・ピント・準備中のまま・状態が落ち着かない）で断った時にも成り立つ（#458）。点検は断る前に通知を最後まで読み、読み終えて何も残っていなければ、断ったカメラの止めは立たない。通知に画像やカードの記録があった時、または通知を読み終えられなかった時は、今までどおり止めが立つ。読み方は `docs/WPD_STILL_CAPTURE.md` の「カメラの状態で断った点検も、通知を読み切ってから断る (#458)」。

残した 1 回を使うのは次の 2 つだけ。タイマーでも、読む操作でも使わない。

- `DismissResult`（`runId` が残した 1 回の結果と同じ時）
- 結果から開いた校正の `Recalibration` の `open` が受けられ、流れが開いた時（校正の案内の段で映像が要るため）
  - 結果の画面の間はライブが止まっているので、そのままでは校正は `open` を断る。そこで、残した 1 回を今送れる時（下の送らない条件に当たらず、止めが無く、止めの記録が読める時）は、Agent は校正に渡す事実（`RecalibrationFacts`）のうち「ライブは動いている」「つないだ映像は出せる」を真にして渡す。校正はライブ停止を理由に `open` を断らない
  - 送れない時（止めがある・止めの記録が読めない・撮影や記録先の準備や設定の途中・Close を確かめられなかった）は、本当の事実を渡すので、`open` は校正の今までの理由で断られる
  - 流れが既に開いている時も本当の事実で聞く（開けるのは止まっている流れだけなので、置き換えた事実が効くのは `open` だけ）

使う時は、まず残した 1 回を消してから、撮り終えた時と同じ関数（`RestartLiveAfterCapture`）を通す。止めの記録を読み直し、止めが無く読める時だけ、ログに 1 行書いてから `StartLive` を 1 回送る。撮影・設定の画面・設定の書き込み・記録先の準備の途中、Close を確かめられなかった時も送らない。送れなかった時と、送ったがライブが始まらなかった時は繰り返さず、人が `StartLive` を押す（v3 の「ライブの戻し」と同じ）。

残した 1 回を捨てる時: 人の `StartLive` が受けられた時、次の撮影（両台・片台・校正）が始まった時、結果が消えた時か別の結果を置いた時（新しい結果の 1 回に置き換わる）、止める・閉じる時。

#### `DismissResult`（押す）

```json
{
  "press": "DismissResult",
  "pressId": "b6b6b6b6b6b6b6b6b6b6b6b6b6b6b6b6",
  "runId": "run-111-1"
}
```

| 欄 | 中身 |
| --- | --- |
| `runId` | ［撮り直す］を押した時に画面に出ていた結果の run（`IsWpdAgentV3RunId` の形） |

- 欄はちょうど `press`・`pressId`・`runId` の 3 つ（この順）
- 読む順と断り: 部品の無い Agent は `UnknownPress`。欄の過不足は `UnexpectedField`、型と `runId` の形は `InvalidFieldType`、`pressId` の形は `InvalidPressId`、同じ `pressId` は `PressAlreadySeen`、表が満杯は `PressIdTableFull`、内部の失敗は `AgentFailure`
- `PressNotAllowed` は返さない（下の「`PressNotAllowed` の `code`」の表にも足さない）。答えは受けた時の `PressAccepted` だけ。始めたかどうかは次の `state` のカメラの状態で分かる。`PressAccepted` が送った欄（`press`・`pressId`・`runId`）を同じ順でそのまま返すか（`AdjustResult` と同じ形）は※要確認（C# の読み手は返す形で書いている最中）
- 受けても何もしない時: 残した 1 回が無い、`runId` が残した 1 回の結果と違う、もう使った（2 回目の `DismissResult`）。この時も `PressAccepted` で、ログに 1 行書く
- 作り直し（#445）の途中に来た時は、今の `StartLive` と同じに扱う（作り直しの間も `StartLive` は受けている）。撮影用アプリは作り直しの間［撮り直す］を押させないので、守りとして置く
- `DismissResult` は Agent の結果（`capture.result`）・記録・保存した写真・条件・止めの記録・校正の印に触らない。`capture.status` は `ended` のまま、次の撮影まで続く
- 帳簿: `pressId` は制御の表（65,536 件）に入れる（下の「押下の印の表」）

ログ（run ID・機器の識別子・パスは書かない）: 1 回を残した時 `live_restart=held`、使った時 `live_restart=dismissed` か `live_restart=calibration_open`、使えなかった時 `live_restart=dropped` と理由の語。送る直前の今の `before_capture_restart` の 1 行はそのまま。

#### 結果の行 `liveHeld`

Agent は `state` を作る時、残した 1 回がその結果の物である間だけ、`capture.result.rows` の最後に種類 `liveHeld` の行を 1 つ足す。文は Agent の文（`capture_stage_text.hpp` の定数）で、画面は言い換えない。

| 種類 | 文 |
| --- | --- |
| `liveHeld` | 確認の間はカメラを止めています。［撮り直す］で映像に戻ります。 |

- 出ない時: 失敗・止め・期限の結果、残した 1 回を使った後か捨てた後（校正を開いて 1 回を使った後に、撮らずに戻って出し直した結果を含む）、部品の無い Agent
- Agent の結果そのもの（記録・見本の比べに使う物）には足さない。`state` を作る時だけ足す
- 行は 16 行までの上限の中で足す。結果の行がすでに 16 行ある時の扱いは※要確認（持ち場の実装で決まる。上の「結果の行」の数）
- 行の種類は一覧で照合しない開いた集合なので、`liveHeld` を知らない古い画面もそのまま 1 行として出す

#### 結果の行 `liveStopped`（#453・L-5。2本目）

状態（2026-12-12）: 下の「#453 の 2 本目」の状態のとおり（この節の試験 3 本は `Passed`。実機は※未検証）。main には入っていない。文の定数と種類は `capture_stage_text.hpp`、`state` に足す所は `wpd_camera_agent_v3_session.hpp`。

1 回を残さない結果（失敗・期限・止め・結果の分からない撮影。上の表の 3 行目）は、片付けてもライブを始めない。人が `StartLive` を押す。1 回を残した結果には `liveHeld` の行が出るが、残さない結果には何も出ず、［撮り直す］を押せば映像に戻ると思って押して戻らない。そのため、その結果の最後に種類 `liveStopped` の行を 1 つ足す。

| 種類 | 文 |
| --- | --- |
| `liveStopped` | この結果では、［撮り直す］を押しても映像は戻りません。映像に戻すには［ライブを始める］を押してください。 |

- 足すのは、次の全部が成り立つ時だけ。部品（`result_dismiss`）を持つ。結果があり撮影の最中でない。結果の選択肢に `retake` がある。この結果に残した 1 回が無い。どちらのカメラも `Live` でない。`state` の押下の表で `StartLive` が許されている（閉じを確かめられなかった時・止めがある時は許されないので、行は出ない。「押してください」が嘘にならない）。結果の行が 16 行未満
- `liveHeld` と `liveStopped` は同じ結果に同時に立たない。立つ時は、どちらも結果の最後の行
- `state` を作る時だけ足す写し。Agent の結果そのもの・記録・見本の比べには足さない（`liveHeld` と同じ）
- 部品の旗は `result_dismiss` のまま。`hello` の押下の表（11 個）・断りの符号の表（17 個）・`state` の欄・`index.json` の `cases` の数は変えない。カメラへ送る物は増えない
- 行の種類は開いた集合（英字 1〜32 字）なので、C++ の読み手・検査と C# の codec は `liveStopped` をそのまま 1 行として読む。種類の一覧で照合する所は無く、足す所も無い
- 試験: 文と種類は `capture_stage_text_contracts`。`state` に足す条件は `agent_stage3_capture_contracts`（`TestStoppedLiveRowOnAResultWithoutTheKeptStart`。C++ の session の側が書く）。見本との食い違いの守りは `agent_stage3_fixture_agreement_contracts`

#### 撮影用アプリの側

- ［撮り直す］は、今どおり結果をその場で片付けてから、`DismissResult` を 1 回だけ送る。送り直さない。送るかどうかを結果の種類（成功・失敗・片台）で分けない
- 1 回目に `UnknownPress` が返ったら（部品の無い Agent）、その接続では以後送らない。文は出さない
- 結果から［校正］を開いた時は、今どおり `open` だけを送り、`DismissResult` は送らない。撮らずに戻って同じ run の結果を出し直す時は、結果の行だけを Agent の今の行に取り替える（`liveHeld` が残らないように）。ほかの欄（記録・画像・選び・版）は替えない
- 片付けた後、ライブが上がるまでは、準備の画面に今の文（「ライブを開始しています。しばらくお待ちください」など）が出る。#453 の 3 つ目の束から、「つないだ映像」の表示の映像の場所に `liveStarting` の行（「ライブを始めています（{経過}）」）も出る（下の「#453 の 3 つ目の束」）
- 出力していない結果を［撮り直す］で片付ける時は、片付ける前に確かめの窓を 1 回出す（#451。実装済み。状態は下の「撮影の画面の Agent の終わりと閉じ方」の状態の行）。「戻る」を選ぶか窓を閉じた時は、結果を片付けず `DismissResult` も送らない。確かめの間に画面の結果の版が変わった時も片付けない。結果を片付けて `DismissResult` を 1 回送る順は変えない（下の「撮影の画面の Agent の終わりと閉じ方」）
- Agent を［カメラ用のプログラムを起動する］で起動し直した後、前の Agent が作った結果を［撮り直す］で片付ける時は、`DismissResult` を送らない（#451。実装済み。状態は下の「撮影の画面の Agent の終わりと閉じ方」の状態の行）。残した 1 回は前の Agent と一緒に消えていて、新しい Agent はその run を知らないため。ライブは人が［ライブを始める］で始める

#### 古い相手との組み合わせ

| 画面 | Agent | 撮り終えた時 | ［撮り直す］ |
| --- | --- | --- | --- |
| 新 | 部品あり | 始めない（1 回を残す） | `DismissResult` → Agent が 1 回始める |
| 新 | 部品なし | 今どおり始める | `DismissResult` → `UnknownPress`。以後送らない |
| 古い | 部品あり | 始めない（1 回を残す） | 何も送らない。準備の画面でライブが止まったまま。人が［ライブを始める］を押せば 1 回始まり、残した 1 回は捨てる |
| 古い | 部品なし | 今どおり | 今どおり |

どの組み合わせでも、ライブを始められない状態は残らない。撮影用アプリは同じ出力に入れた Agent を起動するので、3 行目の組み合わせは配る物では起きない見込み（※要確認）。

#### 分かっている限り

- ［撮り直す］を押してから映像が出るまで数秒待つ（秒数は実機で測っていない。※未計測）
- 図面を替えた後の自動調整は、ライブが戻るまで動かないので、その分遅れる
- 熱がどれだけ下がるかは測っていない（※未計測）
- 結果の画面の間は、ほかの頁の映像や水準器も止まって見える（水準器はライブの映像の頭の値から読むため。※要確認）
- 結果から校正を開くと、結果を隠して持ったままライブが動く。撮らずに戻った時、結果の画面の間もライブが動いている（止め直す押下は作らない）
- 古い画面と新しい Agent の組み合わせでは、片付けた後に人が［ライブを始める］を押す
- 下見の写真（約 200 MB ※推定）を手放す時は変えない（片付けた後も 5 分までは持つ）

#### 書く所と読む所（予定）

C++ の `wpd_camera_agent_protocol_v3.hpp`（押下 `WpdAgentV3Press::DismissResult`、旗 `result_dismiss`、要求の欄 `dismiss_run_id`、読み取り）、`wpd_camera_agent_v3_dispatcher.hpp`（旗）、`wpd_camera_agent_v3_session.hpp`（`SupportsResultDismiss()`・`PressDismissResult`・残した 1 回）、`capture_stage_text.hpp`（`liveHeld` の文）、`wpd_agent_product_still.hpp`（境界の値）。C# の `WpdCameraAgentProtocolV3.cs`（`WpdV3Press.DismissResult`）、新 `WpdCameraAgentProtocolV3ResultDismiss.cs`（要求を作る所と検査）・`WpdCameraAgentResultDismissV3.cs`（`WpdV3DismissResultPress`）、`WpdCameraAgentClientV3.cs`（`IWpdResultDismissClient.DismissResultAsync`）、`WpdCaptureStageViewModel.cs`（［撮り直す］と校正の後の出し直し）。見本は `tests/fixtures/wpd-camera-agent-v3/` の `dismiss-result-*` と状態の `state-capture-composite-live-held`（`index.json` の別の節 `dismissResult`。`cases` の数と固定の表は変えない）。

### 撮影の画面の Agent の終わりと閉じ方（任意の操作。#451）

状態（2026-12-11）: 実装済み（`450666ec`）。試験: 2026-12-11に、変えた所に当たる試験だけを1回流した。C#は `A0CameraStitcher.M3.FoundationTests.exe` が `Foundation tests: 250/250 passed.`、`A0CameraStitcher.M3.OperatorShellTests.exe` の `--wpd-result-put-away`・`--wpd-agent-restart`・`--wpd-close-when-sends-ended`・`--wpd-result-live-hold`・`--wpd-agent-lifecycle` がどれも `PASS`（`hardwareOperations=0`）。C++は `ctest -C Release -R` で1本ずつ流した14本（`wpd_camera_agent_protocol_v3_contracts`・`agent_stage3_session_contracts`・`wpd_camera_agent_source_contracts`・`wpd_camera_agent_session_contracts`・`wpd_camera_agent_session_behavior_contracts`・`wpd_camera_agent_dispatcher_contracts`・`wpd_camera_agent_fixes_contracts`・`agent_stage3_fixture_agreement_contracts`・`agent_stage3_capture_contracts`・`agent_stage3_capture_agreement_contracts`・`agent_stage4_session_contracts`・`agent_stage4_recalibration_contracts`・`agent_stage4_live_agreement_contracts`・`capture_stage_text_contracts`）がどれも `Passed`。窓を開く試験（`--wpd-capture-screen`）も同じ日に1回流して `exit=0`・`PASS`（`hardwareOperations=0`）。実機は※未検証（所有者が確かめる）。［カメラ用のプログラムを起動する］と確かめの窓の［撮り直す］は人が押す操作で、担当は実機に対して押さない（`AGENTS.md` の ADR-0050 の項の操作の列）。この節は、実装の前に固めた取り決め（操作・答えの欄・古い相手の扱い）を先に書き、実装をそれに合わせた。操作の名前は `readSendsEnded`、答えは `{ "ended": bool }`、結果の印は `SendsEnded`、任意の部品の旗は `sends_ended`、見本は `sends-ended-*` で確定。

点検（#450）で HIGH とした 4 件を直す（所有者の言葉は「HIGHの4件から直していって」）。パイプの取り決めが増えるのは H-4 の任意の読み 1 つだけで、H-1〜H-3 は撮影用アプリの画面と寿命の文だけを変える。`state` の欄・`hello` の押下の表（11 個）・断りの符号の表（17 個）・`index.json` の `cases` の数は変えない。決まりは `docs/DECISIONS.md` の ADR-0050 の「所有者の要件と決定」の 20 と、`AGENTS.md` の ADR-0050 の項の (a)・(c) と操作の列（どちらも所有者に見せてから入れた）。

| 件 | 何が起きていたか | 直し方 | 取り決め |
| --- | --- | --- | --- |
| H-1 | ［撮り直す］と窓の × で、出力していない結果が確かめなしで消えていた | 出力していない結果を片付ける時だけ、確かめの窓を 1 回出す | 変えない |
| H-2 | Agent が終わると、撮影の画面が「カメラ用のプログラムの状態を読み直しています」のまま戻れなかった | 終わった理由と［カメラ用のプログラムを起動する］を撮影の画面に出す。押すのは人。押しても Live は始めない | 変えない |
| H-3 | 起動から 12 時間で Agent が終了コード 0 で終わると、画面の文が連絡を勧めていた | 12 時間は変えない。終了コード 0 の文を「決まった時間で終わった」に直し、H-2 の道で続ける | 変えない |
| H-4 | Agent が「撮影用のアプリを閉じてください」と言う状態で、撮影用アプリが閉じられなかった | Agent に「どのカメラにももう何も送らない」かを聞く任意の読みを足し、はいなら閉じる。強制終了はしない | 任意の読みを 1 つ足す |

#### `readSendsEnded`（読む。H-4）

撮影用アプリが窓を閉じる時に、Agent の答えだけで「この Agent はもうカメラに何も送らない」と判断するための読み。判断を画面で推さず Agent に置く（ADR-0050 決定 2）。

問い: 欄なし（操作の名前だけ）。

答え:

```json
{
  "ended": true
}
```

| 欄 | 中身 |
| --- | --- |
| `ended` | 真: どのカメラにももう何も送らない状態。偽: それ以外 |

- 欄は `ended` の 1 つだけ。余分な欄・足りない欄・型の違いは、読み手が不正な答えにする
- Agent が真を返すのは、次の 2 つがそろった時だけ
  - 閉じを確かめられなかった印が立っている: 撮影の閉じ、設定の閉じ、記録先の準備の閉じのどれか。または 1 段目（ライブの係）が StartLive と StopLive をどちらも断る状態
  - 何も動いていない: 撮影、記録先の準備の仕事、設定の読み書き、作り直し（#445）、ピント合わせ、校正の計算と書き込み、1 段目のライブの仕事のどれも動いていない
- 「何も動いていない」を条件に入れるのは、印があると Agent の閉じる処理が校正の書き込みなどを待たずに例外で止まり、書いている最中に閉じると書き込みが切れるため
- 断り: 部品を持たない Agent は `UnsupportedOperation`。持つ Agent も、止めている最中（閉じる処理に入った後）は、ほかの任意の部品と同じく `UnsupportedOperation` で断る。要求の形の符号（`RequestTooLarge`・`MalformedEnvelope`・`UnexpectedField`・`InvalidFieldType`・`WpdDualProtocolRequired`・`InvalidRequestId`）と `AgentFailure` はほかの読みと同じ共通の読み取りで返る（C# の読み手が受ける断りも共通の符号だけ。欄を付けた問いの見本 `sends-ended-extra-field` は `UnexpectedField`）。結果の印は `SendsEnded`
- 読むだけで、押下ではない。`pressId` を持たず、押下の印の表に入れない。撮影用アプリの閉じる係（`PressTrackingClient`）は、これを押下に数えずに通す

Agent が守ること:

- 真の間は、表の押下も任意の押下も、すべて断るか、カメラに何も届かない
- 1 つの Agent のプロセスの中で、真から偽に戻らない
- 止めの記録と記録は、閉じても解かない（今のまま）

#### 閉じを確かめられなかった後の、記録先の準備の理由（#451 LOW・2本目）

状態（2026-12-12）: 下の「#453 の 2 本目」の状態のとおり（この節の試験 `agent_stage3_session_contracts` は `Passed`。実機は※未検証）。main には入っていない。文は新しくないが、その状態で画面に出る文が変わるので 2本目にした。

`recordingDestinationPreparation` の `idle` の理由は、閉じを確かめられなかった後（`LiveRestartBlocked()`）・1 段目の止めの後（`Stage1LiveBlocked()`）・「もう送らない」（`sends_ended`）の後でも、押下の断りの符号 `liveRunning` の文「ライブを止めてから押してください」だった。ライブを止めても準備はできないので、文が合わない。

- 準備の押下の断りの符号が `liveRunning` で、かつ上の 3 つのどれかが立っている時だけ、`reason` を `DescribePreparationBlock(CloseUnconfirmed)` の文「カメラとの接続が閉じたことを確認できませんでした。」にする（今ある文）
- 押下の断りの符号は `liveRunning` のまま。準備の押下の断りの符号は 5 つに決まっている（`kPrepareRecordingDestinationCodes`）ので変えない。押下の断りの文も今のまま
- `allowed` は偽のまま。撮影用アプリは偽の間、準備のボタンを押せなくする（C# の側の確認待ち。押せた場合の押下の断りの文は今どおり）
- 試験は `agent_stage3_session_contracts`（`TestSendsEndedAfterStageOneBlock` と、撮影の閉じを確かめられなかった後の場面。C++ の session の側が書く）

#### 撮影用アプリが閉じる時（H-4）

閉じる係（`WpdCameraAgentLifecycleV3.cs` の `WpdAgentTalkV3.StopAndWaitAsync`）は、今の 3 つの条件（撮影が無いか終わっている・カメラがすべて止まっている・StartLive が許されているか校正が結果の頁で待っている）がそろえば今のまま閉じる。そろわなかった時だけ、次を足す。

- 撮影が無いか終わっていて（`capture.status` が `none` か `ended`）、カメラがすべて止まっているか失敗している時に、`readSendsEnded` を読む
- `ended` が真なら閉じる。偽なら今のまま待ち、閉じられなければ今の「閉じられません」の扱い（Blocked）になる
- `UnsupportedOperation` が返ったら、その閉じる間は二度と聞かない（校正の答えを覚える形と同じ）
- アプリは Agent を強制終了しない。アプリが終わると、Agent は親が終わったことを見て自分で閉じる。閉じを確かめられなかった印があるので、Agent は終了コード 10 で終わる（今と同じ終わり方）

| × を押した時の状態 | Agent の答え | 次 | カメラへ送るもの |
| --- | --- | --- | --- |
| Live 中 | 聞かない（今の条件がそろう） | 今のまま止めて閉じる。手の確かめかレーンが終わるまで、閉じるのが延びる（待ちの間は StartLive が許されず、待ちが終われば閉じる。約 30 秒を超えると閉じられず、待ってからもう一度 × を押す） | StopLive 最大 3 回 |
| 撮影中 | 聞かない（撮影が終わっていない） | 今のまま待つ | なし |
| 記録先の準備中（印の前） | `ended: false` | 今のまま閉じない | なし |
| 設定の書き込み中 | 先に画面が最大 150 秒待つ | 今のまま | なし |
| 撮影の閉じの印・何も動いていない | `ended: true` | 閉じる（新） | 最初の StopLive 1 回は送るが Agent が断る。カメラへは何も行かない |
| 1 段目が StartLive と StopLive を断る状態・何も動いていない | `ended: true` | 閉じる（新） | 同上 |
| 記録先の準備の印・準備の仕事がまだ動いている | `ended: false` | 今のまま閉じない。終わってからの × で閉じる | なし |
| 印あり・校正の計算か書き込みの最中 | `ended: false` | 今のまま閉じない。終わってからの × で閉じる | なし |
| 部品を持たない Agent | `UnsupportedOperation` | 今のまま閉じない | なし |

#### 古い相手との組み合わせ（H-4）

| 画面 | Agent | × で閉じられない状態の時 |
| --- | --- | --- |
| 新 | 部品あり | `ended` が真なら閉じる |
| 新 | 部品なし | `UnsupportedOperation`。今のまま閉じない |
| 古い | 部品あり | 読まない。今のまま閉じない |
| 古い | 部品なし | 今のまま |

どの組み合わせでも、今より閉じにくくはならない。撮影用アプリと Agent は一緒に配る（上の「原寸で継ぎ目を見る」の「撮影用アプリと Agent は一緒に出す」）。

#### Agent が終わった時の撮影の画面（H-2・H-3。取り決めは変えない）

- 撮影の画面は、状態の読みで Agent の終わりを見つけたら、終わった理由の文（撮影用アプリの寿命の文。Exited・Blocked・Closed・起動の失敗）と［カメラ用のプログラムを起動する］を出す。ボタンを出すのは、終わり方が Exited か起動の失敗の時だけ。Blocked、閉じている途中、答えを信じられなくなった後は出さない
- ボタンを押すと、新しい Agent を起動してつなぎ直す。押しても何も送らない（`hello`・`state` などの読みだけ）。Live は人が［ライブを始める］で始める
- つなぎ直した後は、任意の部品の有無をもう一度聞く。前の Agent が `UnsupportedOperation`・`UnknownPress` で断った部品も、新しい Agent には聞き直す
- 前の Agent の結果は、出力のために画面に残す。出力と［書き出す］はできる。手直し・作り直し・下見・継ぎ目の窓は、新しい Agent がその run を知らないので出ない
- 前の Agent の結果を［撮り直す］で片付けても、`DismissResult` は送らない（上の「結果の画面の間のライブ」の「撮影用アプリの側」）
- 寿命（起動から 12 時間）で終わった時の終了コードは 0。撮影用アプリが生きている間の 0 は寿命の終わりとして、文を「起動してから決まった時間がたったため、決まりどおり終わりました（終了コード 0）。」「続けるには、[カメラ用のプログラムを起動する] を押してください。」にする（所有者が 2026-12-11 に認めた文。`WpdCameraAgentLifecycle.cs` の定数 `LifetimeEndedCause`・`LifetimeEndedAction`）。12 時間の数は Agent の定数 1 か所にだけ置き、文には入れない
- 寿命の終わりの予告（`state.capture.rows` に行を足す案）は、この票では入れない

#### 結果を片付ける前の確かめ（H-1。取り決めは変えない）

- 出力していない結果: 結果の選択肢に「出力」があり、表示中の版を［出力する］でも［書き出す］でも保存していない結果。「出力」の選択肢が無い結果（失敗・片台の撮影など）は聞かない
- ［撮り直す］と窓の × の時だけ、確かめの窓を 1 回出す。「戻る」なら何も変えず、Agent に何も送らない
- × で「閉じる」を選んだ後に閉じる処理が止まって窓が残った時は、同じ版の結果なら次の × で聞き直さない
- 文と窓の形は `docs/OPERATOR_UI_SPEC.md` の「結果の片付けの確かめと、カメラ用プログラムの終わり（#451）」

#### 分かっている限り・※要確認

- 印の後に `capture.status` が `ended` になるか（ならないと新しい条件に入らない）。Agent の試験 `tests/agent_stage3_session_tests.cpp` の `TestSendsEndedAfterCapture` で固定した（試験の結果は上の状態の行）。実機は※未検証
- 撮影の途中（シャッター・転送）に USB を抜いた時、閉じを確かめられなかった印が立つか（抜いた機器でカメラを閉じる呼び出しが何を返すか）。Live だけの最中に抜いた時は、読んだ範囲では印は立たない（どちらも※要確認・実機）
- 設定の閉じの印だけが立っている時に、記録先の準備がまだ受けられるか（※要確認）
- 終了コード 10 で終わった後に次に起動すると、預かりの印が残っていて終了コード 6 で起動に失敗し、「カメラを別のアプリが使っている可能性があります」という合わない文が出る見込み（※要確認）。H-2 の［カメラ用のプログラムを起動する］を押した時も同じ。害は無い（起動しないだけ）
- 起動し直した後は、アプリを開き直した時と同じ扱い（所有者が認めた）。最初の［ライブを始める］で、カメラの位置の推定（`AGENTS.md` の ADR-0050 の項の (c)）が 1 回走る。(c) の文はこの扱いを含む形で入った
- 起動し直した後も、撮影の設定の承認は、記録と照らしてカメラの設定が同じなら承認のまま残る見込み（※要確認）
- 確かめた位置・手で合わせた位置は Agent の中にあるので、起動し直すと消え、位置は校正の位置に戻る（アプリを開き直した時と同じ扱い。所有者が認めた。実機は※未検証）

#### 書く所と読む所（#451）

C++ の `wpd_camera_agent_protocol_v3.hpp`（操作の名前・任意の部品の旗 `sends_ended`・答えの書き手）、`wpd_camera_agent_v3_dispatcher.hpp`（受け口）、`wpd_camera_agent_v3_response_reader.hpp`（答えの読み取り）、`wpd_camera_agent_session.hpp`・`wpd_camera_agent_v2_session.hpp`（1 段目の `LiveBlocked()`・`LiveWorkersIdle()`）、`wpd_camera_agent_v3_session.hpp`（`CameraSendsEnded()`）。C# は新 `WpdCameraAgentProtocolV3SendsEnded.cs`（`WpdV3SendsEnded`・答えの読み手・問いの書き手）、`WpdCameraAgentClientV3.cs`（`IWpdSendsEndedClient.ReadSendsEndedAsync`）、撮影用アプリの `WpdCameraAgentLifecycleV3.cs`（`WpdAgentTalkV3.StopAndWaitAsync`・`PressTrackingClient`）、`WpdCameraAgentLifecycle.cs`（`ExitParts` の終了コード 0 の文）、`WpdCaptureStageViewModel.cs`・`MainWindow.xaml`・`MainWindow.xaml.cs`（確かめの窓・終わりの帯・起動のボタン）。見本は `tests/fixtures/wpd-camera-agent-v3/` の `sends-ended-*` と `index.json` の別の節 `sendsEnded`（`cases` の数と固定の表は変えない）。

#### 答えが受け取られなかった時（#453・M-2・M-3）

パイプの受け口は、答えを書いた後に相手の受け取りの印（ACK）が来ないと、今まで Agent を終わらせていた（終了コード 3。終わり方は `PipeCut`。ACK を待つのは 1 秒で、`docs/HARDWARE_CAMERA_AGENT_V1.md` のとおり）。PC が重い瞬間などで `state` の読みの ACK が 1 秒遅れただけでも終わる事が点検（#450）で見つかった。v3 の Agent だけ、読みの答えについて次の取り決めにする。

- 押下でない依頼（`hello`・`state`・`frame` など、押下以外のすべて）の答えが受け取られなかった時は、Agent を終わらせずに続ける。続けて失った答えが 5 回目で終わる（4 回まで続ける。定数 `kWpdAgentV3LostReadAnswersTolerated`。画面が状態を 5 回続けて読めないと知らせ「カメラ用のプログラムと連絡が取れません。映像の表示は止めました。カメラが止まったかは確かめていません」（`WpdLiveStageText.AlertAgentGone`）を出す数と揃えた。※仮の値）。答えが受け取られたら数は 0 に戻る。依頼を読み切る前に切れた場合は、数を変えない
- 押下の答えが受け取られなかった時は、今どおり終わる。相手は押下が行われたかを知れず、画面は同じ押下を送り直さないため
- 読めなかった依頼（断りを返すだけで何もしない）は押下に数えない。依頼を読む前に例外が出た時は押下に数える（安全側）
- 失った答えがあるたびに、固定の 1 行 `agent_answer_lost=<連続の数> serving=<0 か 1>` を書く（道・識別子は入らない）
- ループは Agent の dispatcher が判断の入り口（`KeepServingAfterLostAnswer`）を持つ時だけ続ける。持たない受け口（1 台の Agent・2 台の束ねの Agent・v2）は今と同じに終わる。ACK を待つ 1 秒・`serve_once`・親が終わった時に閉じる事・閉じを確かめられなかった時に預かりの印を残す事（強制終了しない）は変えない
- 窓を閉じる時（M-3）に画面が飛んでいる読みを取り消すと、その答えは渡せないが、Agent は終わらずに続け、今の閉じ方（撮影が終わるのを待つ）に乗る。Agent 側に別の変更は無い。画面の側は、同じ票（#453）で「閉じる時に飛んでいる依頼を取り消さず、答えを受け取ってから今の閉じ方に進む」形にした（押下を取り消すと Agent は終わる）。撮影用アプリの `WpdCaptureStageViewModel.PollOnceAsync` は、状態の読みの要求に、窓を閉じる時（`Close()`）にだけ取り消される札を使う。読みの輪の札は、鍵の待ちと読みの間の待ちだけを終わらせる（`docs/OPERATOR_UI_SPEC.md` の「閉じる時に、飛んでいる読みを取り消さない（M-3の画面の側）」）
- ※要確認: 読みに見えて副作用のある操作が無いか（`cameraSettings`・`calibration` は状態を返すだけに見える）。2026-12-11 の読み（`wpd_camera_agent_v3_dispatcher.hpp` の `Answer` の分岐を読んだ範囲）では、押下（`press`）以外の操作はすべて状態を返すだけだった。分岐が呼ぶ session の各関数の中は、この読みの範囲に入っていない。V1 の文書の「ACK が無ければ終了コード 3」は 1 台の Agent の取り決めで、そのまま（この文書の v3 の読みだけが例外）。実機は※未検証

#### #453 の 1 本目の直し（点検 #450 の残り。取り決めは変えない）

状態（2026-12-11）: 書いて、組み立ては通った（カメラ用プログラム `A0CameraStitcher.WpdCameraAgent` と下の表の試験のプログラム。エラー 0）。画面の文も決まりも変えない直しだけ。実機は※未検証。

試験は 2026-12-11 に 1 本ずつ流した（`ctest --test-dir <試験の組み立て先> -C Release -R "^<名前>$" --output-on-failure`）。

- 1 回目で `Passed`: `wpd_camera_agent_protocol_v3_contracts`（2.78 秒）・`agent_stage3_session_contracts`（3.42 秒）・`agent_stage3_capture_contracts`（37.28 秒）・`agent_stage3_fixture_agreement_contracts`（4.52 秒）・`agent_stage3_capture_agreement_contracts`（323.54 秒）。表の外であわせて流した `dual_hardware_camera_agent_pipe_contracts`・`hardware_camera_agent_contracts`・`wpd_camera_agent_session_contracts`・`wpd_camera_agent_source_contracts`・`agent_stage4_live_agreement_contracts` も `Passed`
- `agent_stage2_host_contracts` は 1 回目 `Failed`（3,467 の検査のうち 1 つ）。`wpd_camera_agent_main.cpp` の `AgentCompositeJpegOnLaneThread(` の数を 1 と決めた検査が古かった。#446 から、つないだ映像と結果の下見の 2 か所で使っている。#453 の変更が原因ではない。検査を「2 か所を名指しして合計 2」に直し、この 1 本だけ流し直して `Passed`（35.81 秒）
- `wpd_camera_agent_dispatcher_contracts` は 1 回目と 2 回目が `Failed`（`four refusals counted`）。4 人目の知らない相手だけ「つないですぐ切る」書き方で、Agent が接続を受け取る前に切れると Agent はその相手を見ないので数えない。どちらが速いかで決まる検査だった。#453 の前（`857d76cc`）の試験のプログラムでは 2 回 `Passed`、#453 の後は 2 回 `Failed`。知らない相手を落とす道のコードは #453 で変えていない。4 人目も先の 3 人と同じく落とされるまでつないだままにし、この 1 本だけ 2 回流し直して 2 回 `Passed`（28.08 秒・37.12 秒）。検査（4 回数える事）は変えていない

| 件 | 直した事 | 試験（ctest） |
| --- | --- | --- |
| M-22 | 制御の表を 1,024 件から 65,536 件に（上の「押下の印の表」） | `wpd_camera_agent_protocol_v3_contracts` |
| M-2 | 読みの答えが受け取られなかった時は続ける。5 回続けて失うか、押下の答えなら終わる（上の「答えが受け取られなかった時」） | `wpd_camera_agent_dispatcher_contracts`（ループ）・`agent_stage3_session_contracts`（v3 の判断の入り口） |
| M-3 | Agent 側は M-2 と同じ。C# に「閉じる時に飛んでいる依頼を取り消さない」を頼む | M-2 と同じ |
| M-5 | 写真から直した位置を「手以外の出来事」に数える（上の `placement`） | `agent_stage2_host_contracts`・`agent_stage3_capture_agreement_contracts`（ライブと JPEG の一致の試験） |
| M-7 | 作り直した版が、撮影の時の 4 種の行を引き継ぐ（上の `revision`） | `agent_stage3_capture_contracts`・`agent_stage3_fixture_agreement_contracts` |
| L-6 | 撮影の始まり（凍結の後）で例外が出ても、凍結をほどいて片付ける。閉じを確かめられなかった印を誤って立てない。印を立てる条件は変えない。断りは凍結の失敗と同じ `compositeNotReady`（新しい符号・文は無い） | `agent_stage3_session_contracts` |
| L-9 | 下見が `none` か `failed` になった時に、持っていた前の下見（`shown_delta` と 3 枚）を忘れる。「いま見えているのは前の位置の下見です」は、画面が前の下見を出している間だけに出る（上の「文」の表のとおり） | `agent_stage3_capture_contracts` |
| #451 MEDIUM | 「動いている仕事がある間は `ended: false`」の試験に、設定の読み書き・作り直し・校正の撮影の 3 つを足す（試験だけ） | `agent_stage3_session_contracts`・`agent_stage3_capture_contracts` |

#### #453 の 2 本目（画面に出る文が増える・変わる分）

状態（2026-12-12）: 書いて、組み立ては通った（`cmake --build build\wt-result-preview-agent --config Release`。カメラ用プログラム `A0CameraStitcher.WpdCameraAgent` と試験のプログラム 8 本。終了コード 0）。文の表は所有者に見せ、書いたとおりに入れると決まった（2026-12-12）。作業木（枝 `claude/issue-453-tier2-texts`）にだけあり、main には入っていない。実機は※未検証。取り決め（パイプの形）で増えるものは無い（行の種類は開いた集合）。各件の中身は、それぞれの節（`ReloadingText()` と下見の読み直しは「結果の下見」の「撮影・作り直し・閉じる時」と「文」、`liveStopped` は「結果の画面の間のライブ」、準備の理由は「撮影の画面の Agent の終わりと閉じ方」）にある。

試験は 2026-12-12 に 1 本ずつ流した（`ctest --test-dir build\wt-result-preview-agent -C Release -R "^<名前>$"`。実機なし）。

- 1 回目で `Passed`: `capture_stage_text_contracts`（0.15 秒）・`wpd_camera_agent_protocol_v3_contracts`（3.28 秒）・`agent_stage3_session_contracts`（3.71 秒）・`agent_stage3_fixture_agreement_contracts`（3.32 秒）・`agent_stage4_session_contracts`（3.07 秒）・`agent_stage3_capture_contracts`（36.65 秒）・`wpd_camera_agent_dispatcher_contracts`（37.40 秒）
- `agent_stage3_capture_agreement_contracts`: 1 回目で `Passed`（342.31 秒）
- `wpd_camera_agent_session_contracts`: 1 回目で `Passed`（0.58 秒）
- `wpd_camera_agent_source_contracts`: 1 回目で `Passed`（424.33 秒）
- 撮影用アプリ（C#）の組み立てと試験の結果は、`docs/OPERATOR_UI_SPEC.md` の「画面の文の新設・変更と、隠す物・新しい入口（#453 の 2 本目）」の状態に書く

| 件 | 直した事 | 文 | 試験（ctest） |
| --- | --- | --- | --- |
| L-5 | 1 回を残さない結果で、ライブが止まっていて `StartLive` が許されている間、結果の最後に種類 `liveStopped` の行を足す | 「この結果では、［撮り直す］を押しても映像は戻りません。映像に戻すには［ライブを始める］を押してください。」（`capture_stage_text::kLiveStoppedRowText`） | `capture_stage_text_contracts`・`agent_stage3_capture_contracts`・`agent_stage3_fixture_agreement_contracts` |
| L-8 | 作り直しが失敗で終わった後、入れた量が表示中の版と違えば、押下を待たずにその量の下見をもう一度描く | 新しい文は無い（下見の状態の文のまま） | `agent_stage3_capture_contracts` |
| L-10 | 同じ結果で 2 回目からの写真の読み込みは、「初めの 1 回だけ」と言わない | 「保存した 2 枚の写真をもう一度読み込んでいます…」（`result_preview_text::ReloadingText()`） | `wpd_camera_agent_protocol_v3_contracts`（文）・`agent_stage3_capture_contracts` |
| #451 LOW | 閉じを確かめられなかった後・1 段目の止めの後の、記録先の準備の理由を、今ある文に替える | 「カメラとの接続が閉じたことを確認できませんでした。」（今ある `DescribePreparationBlock(CloseUnconfirmed)`） | `agent_stage3_session_contracts` |

- 赤が出たら、その試験だけ流し直す
- 画面の側の文とボタンは `docs/OPERATOR_GUIDE.md`・`docs/OPERATOR_UI_SPEC.md` に書いた。閉じを確かめられなかった後に、準備のボタンの理由の欄に `reason` の文が出る事は、画面ではまだ確かめていない（※要確認）
- 決まり（`AGENTS.md`・`docs/DECISIONS.md`）は変えない。L-8 は、この文書の「それ以外は下見も忘れ、次の押下まで下見を描かない」の取り決めを、作り直しの失敗の時だけ変える

#### #453 の 3 つ目の束（ライブの待ちの行と、図面を入れ替えた時のすすめの行）

状態（2026-12-12）: 書いて、組み立ては通った（`cmake --build build\wt-result-preview-agent --config Release`。カメラ用プログラム `A0CameraStitcher.WpdCameraAgent` と試験のプログラム 12 本。終了コード 0）。作業木（枝 `claude/issue-453-tier2-texts`）にだけあり、main には入っていない。実機は※未検証。取り決め（パイプの形）で増えるものは無い（行の種類は開いた集合）。決まり（`AGENTS.md`・`docs/DECISIONS.md`）は変えない。

所有者の決定（2026-12-12）: 図面を入れ替えた時、アプリは自分では自動調整しない。すすめる文だけを出す。決まりは変えない。この束の `drawingSwap` の行も A-1 の文も、すすめるだけで、推定を頼まず位置を動かさない。［自動調整］は人が押す（上の「自動調整（`AutoAdjust`）」のまま）。

文の表は所有者に見せ、書いたとおりに入れると決まった（2026-12-12）。決まったのは、映像の場所の 2 つの文（`liveStarting`・`liveIdle`）と、図面の入れ替えのすすめの 2 つの文（A-1・A-2 = `drawingSwap`）。

試験は 2026-12-12 に 1 本ずつ流した（`ctest --test-dir build\wt-result-preview-agent -C Release -R "^<名前>$"`。実機なし）。

- 1 回目で `Passed`: `capture_stage_text_contracts`（0.13 秒）・`preview_live_placement_contracts`（0.07 秒）・`wpd_camera_agent_protocol_v3_contracts`（2.77 秒）・`agent_stage3_session_contracts`（3.42 秒）・`agent_stage3_fixture_agreement_contracts`（3.25 秒）・`agent_stage4_session_contracts`（2.70 秒）・`agent_stage3_capture_contracts`（36.93 秒）
- 1 回目は `Failed`、直して 2 回目で `Passed`: `preview_live_registration_display_contracts`（0.22 秒）・`preview_live_registration_runtime_contracts`（6.61 秒）。A-1 で文の中のボタンの書き方が変わったのに、試験が古い書き方（「自動調整」）を期待していた。検査は緩めず、「入っている」検査 2 つを新しい書き方に移し、「入っていない」検査 3 つは新旧の両方が無い事を見る形にした
- 1 回目で `Passed`（下の「秒の言い方」の置き直しの前のプログラムで流した）: `wpd_camera_agent_session_contracts`（0.71 秒）・`live_estimate_dev_operator_agreement_contracts`（12.40 秒）・`agent_stage3_capture_agreement_contracts`（328.83 秒）・`agent_stage4_live_agreement_contracts`（311.67 秒）。置き直しの後は、この 4 本は組み立て直しただけで、流し直していない（※未検証。置き直しは文を作る関数の置き場所だけで、合成と位置の計算には触れていない）
- `wpd_camera_agent_source_contracts`: 1 回目は `Failed`（410.10 秒）。秒の言い方を `recalibration_text.hpp` から借りたため、カメラ用プログラムの本体が一覧に無いファイル（`recalibration_text.hpp` と、それが読む 2 つ）を読む形になっていた。検査は変えず、秒の言い方を `capture_stage_text.hpp` の `LiveElapsedText` に置き直した。直した後に、この試験だけを流し直して `Passed`（525.41 秒）
- 置き直しの後に流し直して `Passed`: `capture_stage_text_contracts`（0.17 秒）・`agent_stage3_session_contracts`（6.91 秒）・`agent_stage3_fixture_agreement_contracts`（5.47 秒）・`agent_stage4_session_contracts`（4.53 秒）・`agent_stage3_capture_contracts`（39.88 秒）。2 つの言い方が同じである事は `recalibration_text_contracts` が値ごとに比べる（`ctest --test-dir build\wt-result-preview -C Release -R "^recalibration_text_contracts$"`、`Passed`、0.40 秒）
- 撮影用アプリ（C#）の組み立てと試験の結果は、`docs/OPERATOR_UI_SPEC.md` の「映像の場所の待ちの文と、図面を入れ替えた時のすすめ（#453 の 3 つ目の束）」の状態に書く
- 読み: 承認、HIGH 0 件（2026-12-12）。MEDIUM・LOW は #304

##### `capture.rows` に足す 3 つの行

文は `capture_stage_text.hpp` の定数。画面は言い換えない。

| 種類 | 文 | 定数 |
| --- | --- | --- |
| `liveStarting` | ライブを始めています（{経過}） | `kLiveStartingRowHead`・`kLiveStartingRowTail`（`LiveStartingRowText(elapsed)` が組む） |
| `liveIdle` | ライブは止まっています。［ライブを始める］で始まります | `kLiveIdleRowText` |
| `drawingSwap` | 図面を入れ替えた時は、手を離してから［自動調整］を押し、それから撮影してください | `kDrawingSwapRowText` |

- {経過}は `LiveElapsedText`（`capture_stage_text.hpp`）の言い方。校正の経過の文（`recalibration_text.hpp` の `RecalibrationElapsedText`）と同じ言い方で、同じである事は `recalibration_text_contracts` が値ごとに比べる。カメラ用プログラムの本体は校正のファイルを読まないので、関数は別に置いてある。60 秒未満は「12 秒」、60 秒以上は「1 分 5 秒」の形で、1 秒未満は切り捨てる
- 足す所は `wpd_camera_agent_v3_session.hpp` の `AddLiveAndSwapRows`。`state` を作る時、押下の表（`presses`）ができた後に呼ぶ。足す先は `state.capture.rows` の今ある行の後ろ
- 順は `liveStarting` か `liveIdle`（同時には立たない）、その後に `drawingSwap`、最後に `captureRoomLow`（#469）。行が 16 行（`kWpdAgentV3MaxRows`）に達していれば、その行は足さない
- `state` を作る時だけ足す写し。行は覚えず、押下では作らず、カメラへ送る物は増えない（`liveHeld`・`liveStopped` と同じ形）。`hello` の押下の表（11 個）・断りの符号の表（17 個）・`state` の欄・`index.json` の `cases` の数は変えない（80 件）。後から足した見本 3 本（下の「見本の変更」）は `cases` に入れず、別の節 `liveRows` に置いた。`cases` の数を 80 件に固定している試験があり（`tests/wpd_camera_agent_protocol_v3_tests.cpp` の「the cases are the 80 cases before」）、隣の節 `dismissResult` は、節の中の状態の見本が結果の最後に `liveHeld` の行を持つ物と決めているので、`liveHeld` を持たない 3 本はそこにも入れられない
- 行の種類は開いた集合（英字 1〜32 字）なので、C++ の読み手・検査と C# の codec は 3 つの種類をそのまま 1 行として読む。`capture.status` が `none` の見本 7 本に `liveIdle` の行が入った形で、`wpd_camera_agent_protocol_v3_contracts` と `agent_stage3_fixture_agreement_contracts` が `Passed`（2026-12-12。上の試験）。C# の codec が `capture.status` `none` で行を持つ `state` を拒まない事を、この見本で確かめた試験の名前は※要確認

出る条件（`AddLiveAndSwapRows` の式のとおり。どれも、Agent の中で撮影が走っていない時だけ）:

- `liveStarting`: どれかのカメラの状態が `starting`。秒は、Agent がライブの開始を送った時から、カメラ用プログラムの時計（`WpdAgentStillClock::now()`。試験は `WpdAgentStage3Boundaries::clock` で差し替える）で数える。送った時の印を付けるのは、人の `StartLive` の押下が受けられた時と、`ResumeLiveOnce` が開始を送れた時（結果に残した 1 回を［撮り直す］か校正を開く事で送った時を含む）。Agent が自分で送っていない開始（校正の側や host の開始）は、カメラが `starting` と出た最初の `state` から数える。`starting` のカメラが無い `state` を、`starting` を見た後に一度作ると、印を消す
- `liveIdle`: `starting` のカメラが無く、カメラが 1 台以上あって全部 `stopped`、何も出していない、`state` の押下の表で `StartLive` が許されている。「何も出していない」は、`capture.status` が `none` の時か、`ended` で、今の結果を人が `DismissResult` で片付けた時（`result_put_away_run_` が今の結果の run と同じ）。`StartLive` が許されていない時は行を作らない（押下の理由の文が出る）
  - ※要確認: 出る時を広げた。設計（M-18）では `capture.status` が `none` の時だけだった。一度でも撮ると、次の撮影まで `capture.status` は `ended` のまま（上の `capture` の表）なので、結果を［撮り直す］で片付けた後も出るようにした
- `drawingSwap`: 位置の機械の印 `result_closed` が立っていて（下の「`DismissResult` で付く 2 つの印」）、手で直す途中でなく（`hand_wanted` が偽）、位置の出どころが手（`manual`）でない。手で直した位置の時は出さない（［自動調整］を押すと手の位置が置き換わるため）。位置の機械を持たない 2 段目のセッションでは出ない
  - 行はすすめる文なので、［自動調整］が断られる間は出さない（所有者の答え、2026-12-12、Q3）。判断は `state.presses` の `AutoAdjust` の行（許されているか）で、押下と同じ判断（`AutoAdjustRefusal` と、全部の押下を止める枝）を使う。新しい条件は足していない。ライブが動いていない時・条件に `registration.live` が無い時・推定を頼めない時は、行が出ない。文は変えていない。見本 `state-capture-drawing-swap` は、`AutoAdjust` が許されている状態のままで有効。試験: `agent_stage3_capture_tests` の `DrawingSwapRowFollowsAClosedResult`（断られる間は行が無い・戻ると出る）、`capture_stage_text_tests` の `CheckCapture`（行がある見本は `AutoAdjust` が許されている）
  - ※要確認: 設計との違い。設計で行を消すとしていたのは、［自動調整］・手で直す・次の撮影の 3 つ（#304 の読みによる。この文書を直す時に設計の文とは突き合わせていない）。今の作りは、それに加えて、断られた［自動調整］の押し・撮影の結果の位置の反映・条件の変化でも消える。出る結果も絞っていて、片台の撮影と校正の撮影の結果を片付けた時は出ない（下の「`DismissResult` で付く 2 つの印」）

##### `DismissResult` で付く 2 つの印

`PressDismissResult` が、今までの動き（残した 1 回を使うかどうか。上の「`DismissResult`（押す）」）の前に付ける。どちらも推定を頼まず、位置を動かさず、カメラへ何も送らない。

- 位置の印（`LivePlacementMachine::MarkResultClosed`）: 押下の `runId` が今の結果の run と同じで、その結果が片台の撮影でなく、目的が両台の撮影（校正の撮影でない）時に付ける。付ける先は、ライブの係（runtime）があればその機械、無ければ次のセッションが引き継ぐ機械。runtime の側はログにも書かない
  - 印は付けた時の改訂の数（`revision_`）と推定を頼んだ数を覚え、`ResultClosed()` は、その後に次のどれも無かった間だけ真: ［自動調整］の押下（受けても断っても `RequestEstimate` が数える）、手の刻みが受けられた時（自動に戻すのを含む）、両台撮影の受け付け、撮影の結果の位置の反映、条件の変化
  - 撮影（片台を含む）を受け付けた時は、`ClearResultClosed` で印を外す
  - 印を読むのは `drawingSwap` の判断（`LivePlacementView::result_closed`）だけ。位置の機械のほかの道は読まず書かない
- `result_put_away_run_`: 押下の `runId` が今の結果の run と同じなら、結果の種類を問わず、その run を覚える。読むのは `liveIdle` の判断だけ。次の結果は別の run なので、外す事はしない

##### A-1: 位置の行の後ろの文

`live_registration_display.hpp` の `Body` が、条件に `registration.live` がある時（`view.live_enabled`）に位置の行（`composite.rows` の `placementNote`）の後ろに付ける文の言葉だけを替えた。付く時は変えていない。開発用の画面と同じ部品なので、開発用の画面の文も替わる（`docs/WPD_DUAL_PREVIEW.md`）。

| 前 | 今 |
| --- | --- |
| 。紙を替えた時は「自動調整」を押してください | 。図面を入れ替えた時は［自動調整］を押してください |

##### 見本の変更

- `capture.status` が `none` の 7 本（`state-initial`・`state-hold-record-unreadable`・`state-hold-records-missing`・`state-hold-registration-changed`・`state-hold-same-camera`・`state-hold-unknown-record`・`state-holds-unreadable`）の `capture.rows` に、`liveIdle` の行を 1 つ足した（前は空）
- `state-live-auto-adjusted` の `placementNote` の文を A-1 の文に替えた
- #304 の片付けで、状態の見本を 3 本足した（2026-12-12。下の「#304 の片付けの試験の記録」で組み立てと試験を流した）。一覧は `index.json` の新しい節 `liveRows`（節 `dismissResult` の後）で、`cases` には入れていない

  | 見本 | 行 | 内容 |
  | --- | --- | --- |
  | `state-live-starting.response.json` | `liveStarting` | 止まっている所から `StartLive` を押し、本体を探している間。両台が `starting`。`capture.rows` に「ライブを始めています（0 秒）」（見本の秒は 0） |
  | `state-capture-drawing-swap.response.json` | `drawingSwap` | 両台の撮影の結果を片付け、取っておいたライブの開始が送られた後。両台が `live`、`capture.status` は `ended`、`liveHeld` の行は無い |
  | `state-capture-composite-live-stopped.response.json` | `liveStopped` | 時間の枠を過ぎた撮影の結果。開始は取っておかれず、カメラは止まっていて `StartLive` は押せる。結果の最後の行が `liveStopped` |

  - 節 `liveRows` が持つのは、`note`・`rowKinds`（`liveStarting`・`liveIdle`・`drawingSwap`・`liveStopped`）・`limits`（`maxRows` 16・`maxTextBytes` 512）・`liveIdleSampleInCases`・`cases`（上の 3 件）
  - `state-live-idle` という名前の見本は作っていない。`liveIdle` の行を持つ見本は、上の 7 本として `cases` の中に既にあり、`liveIdleSampleInCases` がそのうちの `state-initial` を名指す
  - `liveStopped` は `capture.rows` でなく結果の最後の行（#449 の行。`liveHeld` の見本は節 `dismissResult`）
  - 見本の README の節は「ライブの場所を言う行（#453）」

##### この束に入っていない物

- 撮影の間の秒（設計の表の「{進みの文}（{n} 秒）」）。撮影の間の映像の場所は、今までどおり進みの行だけ
- 設計 M-6 の案 B（結果を閉じた後に自動調整を 1 回する）。所有者の決定（上）により入れない

##### 試験

- 文と種類: `capture_stage_text_contracts`（`CheckLiveStateRows`）
- `state` に足す条件・順・秒: `agent_stage3_capture_contracts`（`LiveRowsFollowTheStateOfLive`・`LiveIdleRowWaitsUntilTheResultIsPutAway`・`DrawingSwapRowFollowsAClosedResult`）
- 位置の印: `preview_live_placement_contracts`（`ResultClosedMark`）
- A-1 の文: `preview_live_registration_display_contracts`・`preview_live_registration_runtime_contracts`
- 見本との食い違いの守り: `agent_stage3_fixture_agreement_contracts`。`agent_stage3_session_contracts` は、`liveIdle` を除いた行を見る形に直した
- 節 `liveRows` の見本（#304 の片付けで書いた試験。2026-12-12 に流した。下の記録）: `wpd_camera_agent_protocol_v3_contracts` の `CheckLiveRowSamples` が節の表と 3 本を読み、3 本が `cases` に無い事、`liveIdleSampleInCases` の見本が `cases` にあって `liveIdle` の行を持つ事を見る。`agent_stage3_fixture_agreement_contracts` は 3 本を段 3 のセッションが作る状態と比べる（`tests/agent_stage3_fixture_agreement_tests.cpp`）。`capture_stage_text_contracts` はフォルダの `state` の見本を全部読み、`liveStarting` と `drawingSwap` の行を文の表と比べる。C# は `WpdCameraAgentProtocolV3Tests.LiveRowSamplesAreReadAsync`（Foundation）が節と 3 本を読み、`--wpd-live-wait-rows` の `LiveWaitRowsOfTheSharedSamplesAsync` が画面での出方を見る

#### #304 の片付けの試験の記録（2026-12-12、操作 PC-1、カメラなし）

- 組み立て: `cmake --build build\wt-result-preview-agent --config Release --target <束 B・C に当たる 22 個> -- /m /v:m` → exit 0（エラー 0）。C# は `dotnet build A0CameraStitcher.M3.slnx -c Release …` → 警告 0・エラー 0
- C++ の試験（`ctest --test-dir build\wt-result-preview-agent -C Release -R "^<名前>$"` を 1 本ずつ）: `capture_stage_text_contracts`・`wpd_camera_agent_protocol_v3_contracts`・`wpd_camera_agent_dispatcher_contracts`・`preview_live_registration_display_contracts`・`preview_live_registration_runtime_contracts`・`preview_live_placement_contracts`・`agent_stage3_session_contracts`・`agent_stage3_capture_contracts`・`agent_stage4_session_contracts`・`agent_stage3_fixture_agreement_contracts`・`agent_stage3_capture_agreement_contracts`（388 s）・`agent_stage2_host_contracts`・`agent_live_capture_agreement_contracts`・`agent_live_capture_agreement_control_contracts`・`m2_registration_gate_contracts`・`m2_content_registration_contracts`・`still_pair_contracts`・`wpd_still_capture_contracts`・`wpd_still_pair_contracts`・`wpd_camera_agent_source_contracts`（349 s）・`m2_capture_registration_contracts`（319 s）の 21 本が Passed。`pair_review_registration_contracts` は開発用の画面のビルドの場所（`build\wt-result-preview`）で組み立てて 1 回流し、Passed（186 s）
- C# の試験: Foundation 261/261。OperatorShellTests の `--wpd-live-wait-rows`・`--wpd-read-guard`・`--wpd-result-live-hold`・`--wpd-result-put-away`・`--wpd-result-verify`・`--wpd-right-column`・`--wpd-agent-restart`・`--wpd-agent-lifecycle`・`--wpd-overlap-band`・`--wpd-af-buttons`・`--wpd-second-bundle`・`--wpd-close-when-sends-ended` と、窓を開く `--wpd-capture-screen` が PASS（hardwareOperations=0）。OperatorStatusTests も PASS
- 1 回目の赤 1 本: `--wpd-second-bundle`。Ctrl+F の 2 台目の待ちを戻らない時計で測る形にしたのに、試験が PC の時計だけを進めていた。試験の時計を両方進める形（`FocusClock.Pass`）に直し、その入口だけ流し直して PASS
- 実機では確かめていない（※要確認）

#### #454 つないだ映像の重なりの範囲（任意の読み `compositeOverlap`）

状態（2026-12-12）: 書いて、組み立てと当たる試験は通った（下の記録）。作業木（枝 `claude/issue-454-live-overlap-band`）にだけあり、main には入っていない。実機は※未検証。

記録（2026-12-12、カメラなし）:

- 組み立て（C++）: `cmake --build build\wt-result-preview-agent --config Release`（カメラ用プログラム `A0CameraStitcher.WpdCameraAgent`、試験のプログラム 13 本、守りの検査が読む前処理 2 本）。終了コード 0。1 回目は、名前の表の中の位置を確かめる `static_assert` 2 つで止まった。操作が 1 つ増えた分の数を直して通った。
- 試験（`ctest --test-dir build\wt-result-preview-agent -C Release -R "^名前$"` を 1 本ずつ）: 次の 14 本が `Passed`。`preview_live_composite_point_contracts`・`wpd_camera_agent_protocol_v3_contracts`・`agent_stage2_host_contracts`・`agent_stage2_agreement_contracts`・`agent_live_capture_agreement_contracts`・`agent_live_capture_agreement_control_contracts`・`agent_stage3_session_contracts`・`agent_stage3_fixture_agreement_contracts`・`agent_stage3_capture_contracts`・`agent_stage4_session_contracts`・`agent_stage4_live_agreement_contracts`（350.91 秒）・`wpd_camera_agent_dispatcher_contracts`・`wpd_camera_agent_session_contracts`・`wpd_camera_agent_source_contracts`（450.46 秒）。
- 1 回目に赤だった 4 本と、直した事:
  - `agent_stage2_host_contracts`・`agent_live_capture_agreement_contracts`・`agent_live_capture_agreement_control_contracts`: 新しい帯の試験が「手の 1 歩で帯の行が変わる」と決めていた。試験の小さい絵では 1 歩が 1 列に満たないので、行は変わらない。帯が B の表と同じだけ動く事は関数の試験（`preview_live_composite_point_contracts`）が見ているので、ここは「新しい計画の絵は、その計画で探し直した帯を持つ」に直した。行の比べは 7 行おきをやめ、全部の行にした。
  - `agent_stage2_agreement_contracts`: 「未確認」の行の文は #445 で変わっていたのに、試験が前の文を待っていた（#454 より前からの赤）。今の文に合わせた。
  - `agent_live_capture_agreement_contracts` の漏れの見張り（作り物の S の数が文に出ない事）が、1 回目に小数 4 桁の短い書き方で 2 件当たった。流し直した 14 回は当たらず、どの文に当たったかは※不明（#304）。
- 撮影用アプリの側の記録は `docs/OPERATOR_UI_SPEC.md` の「つないだ映像の重なりの範囲（#454）」。

所有者の言葉（2026-12-12、原文のまま）:

- 「画面上でどこからどこまでが重なっているのか色でわかりやすくしたいんだけどできる？（オンオフは勿論できるように）」
- 「ライブだけでok　まずはプランモードでプランからお願いします」

計画は所有者が承認した（2026-12-12）。決めた事: 出すのはつないだライブの映像だけ。メニューでオン・オフでき、初めはオフ。出力する画像には入れない。決まりの文（`AGENTS.md`）は変えていない。決定の記録は、所有者に文を見せてから `docs/DECISIONS.md` の ADR-0050 の「所有者の要件と決定」に 21 として足した。

##### 何のための読みか

撮影用アプリ（2 台の道 `--hardware-dual-wpd`）は、つないだライブの映像の上に、左右のカメラの両方が写っている帯を水色の半透明で塗る（見え方は `docs/OPERATOR_UI_SPEC.md` の「つないだ映像の重なりの範囲（#454）」）。この読みは、その帯の形をカメラ用プログラムから受け取るための物。画面（WPF）は受け取った範囲を塗るだけで、範囲を計算しない（ADR-0050 決定 2 と同じ分け方）。帯は行ごとの形のまま塗り、長方形に丸めない。

合成の絵・位置の計算・出力・撮影の流れは変えない。カメラへ送る物も増えない。

##### 頼み

`operation` は `compositeOverlap`、`payload` は `{}`。欄を足した頼みは `UnexpectedField`。押下ではないので、`hello` の押下の表（11 個）と断りの符号の表（17 個）は変えない。読みは何も変えない。

```json
{"schemaVersion":"a0.camera-agent.wpd-dual.v3","simulation":false,"marker":"WpdDual","requestId":"wd-8801","operation":"compositeOverlap","payload":{}}
```

##### 答え

`resultCode` は `CompositeOverlap`。`payload` は次の 7 項目だけで、過不足は違反。

```json
{
  "frameNumber": 12,
  "placementSerial": 0,
  "width": 32,
  "height": 16,
  "seamColumn": 16,
  "first": [10, 10, 10, 11, 11, 11, 12, 12, 12, 12, 11, 11, 11, 10, 10, 10],
  "end": [22, 22, 23, 23, 23, 24, 24, 24, 24, 23, 23, 23, 22, 22, 22, 22]
}
```

| 項目 | 中身 |
| --- | --- |
| `frameNumber` | 1〜2,147,483,647。その重なりを持つ絵の番号。意味と範囲は `compositeFrame` の答えと同じ |
| `placementSerial` | 0〜2,147,483,647。その絵を描いた位置の番号。`compositeFrame` と同じ |
| `width`・`height` | どちらも 1〜1024。その絵の大きさ。`compositeFrame` と同じ |
| `seamColumn` | `0 ≤ seamColumn < width`。その絵を描いた計画の継ぎ目の列。`compositeFrame` と同じ |
| `first`・`end` | 整数の配列。どちらも長さは `height` で、上の行から並ぶ。行 y では列 `[first[y], end[y])` が両方のカメラに写っている |

約束:

- 全行で `0 ≤ first[y] ≤ seamColumn < end[y] ≤ width`。継ぎ目の列は必ず帯の中にある
- 重なりの無い行を表す形は無い。約束を外れる行が 1 つでもあれば、答えずに断る
- 5 つの数（`frameNumber`・`placementSerial`・`width`・`height`・`seamColumn`）は、重なりを持つ絵の物。画面は、そのうち `placementSerial`・`width`・`height`・`seamColumn` が画面に出している絵と全部同じ時だけ塗る（`frameNumber` は比べない）
- S の数・8 桁の札・計画や条件のハッシュ・帯の幅などの要約は答えに入れない（見本 `composite-overlap-invalid-extra-field` の `bandWidth` のような欄は違反）

##### 断り

| 断り | 出る時 |
| --- | --- |
| `CompositeFrameUnavailable` | 表示中の絵が無い（ライブを待っている・絵が作れない・フレームが古い・ライブが止まっている）、または表示中の絵が重なりを持っていない（求めるのに失敗した・約束を外れる行があった） |
| `CompositeFrameTooLarge` | 絵の一辺が 1024 を超える。答えは送らない |
| `UnsupportedOperation` | 部品を持たないカメラ用プログラム。任意の部品の旗（`WpdAgentV3OptionalParts`）に新しい旗を立てない版 |
| `UnexpectedField` | 頼みの `payload` が `{}` でない |

共通の断り（封筒・版・頼みの形の検査）は今までどおり。上限と断りの名前は `compositeFrame` と同じ定数を使う。書き手は `RequireBuild` で同じ約束を確かめ、最後に答え全体が `kWpdAgentMaxResponseBytes` 以下かを見る。

##### カメラ用プログラムの側

- 重なりは `DrawOnce`（`agent_stage2_composite.hpp`）で、描いた計画が前の絵と違う時だけ 1 回求める。`MappedFixedSeamBand` に、計画の `mapped` と計画の寸法の絵を渡す。同じ計画の間は前に求めた結果（`shared_ptr<const std::vector<MappedOverlapRow>>`）を使い回す
- 求めるのは、lane の `mutex_` とパイプの `host_mutex_` の外
- 求める処理は独立した try/catch の中に置く。例外や約束を外れる行があれば「この絵の重なりは無い」として扱い、絵は今までどおり保存・表示する。求めるのに失敗しても映像は止めない。合成の画素・計画・位置・serial は変えない
- 重なりは絵（`AgentCompositePicture`）と一緒に持つ。答えるのは表示中の絵（`ShownPicture` と同じ条件）の重なりだけ。結果の画面・継ぎ目の見え方・作り直しには答えない
- 答える時は持っている結果を写すだけで、`MappedFixedSeamBand` は呼ばない。カメラに何も送らない
- `compositeFrame` と `state` の答えは 1 バイトも変えない
- ログには行の値も、その最小・最大・幅・合計・ハッシュも書かない。書いてよいのは「重なりを求められなかった」という数なしの固定の 1 行を、計画ごとに 1 回まで。既存の `C agent_composite_plan` の行にも足さない。技術情報の文・記録・例外の文にも行の値を出さない

##### 画面の側（読み手）

- 読み手は `DeserializeAfAreaMarksResponse`・`DeserializeCompositeFrameResponse` と同じ形。項目の過不足なし、整数、範囲、`seamColumn < width` を確かめる。配列は `GetArrayLength()` が `height` と等しい事を先に確かめてから読み、全行の約束を確かめる。違反の文は決まった文にし、値を入れない
- 断りとして受けるのは、共通の断り・`UnsupportedOperation`・`CompositeFrameUnavailable`・`CompositeFrameTooLarge` だけ。ほかは違反
- 読むのは、メニュー「重なりの範囲」がオンで、つないだ映像の表示中・ライブ中・絵が画面にある間だけ。状態の読み 1 回につき 1 回
- `UnsupportedOperation` を一度受けたら、そのカメラ用プログラムには二度と聞かない（新しいカメラ用プログラムでは覚えを消す）。ほかの断りは塗りを消すだけで、失敗の回数に数えず、信頼も落とさない
  - 失敗の数え方（`WpdCaptureStageViewModel.cs` の `ReadCompositeOverlapAsync` と、状態の読みの受け口）: 断りは数えない。断りは、カメラ用プログラムが生きていて答えた物で、通信の失敗ではないため。通信の失敗（`IOException`）と時間切れ（`TimeoutException`）は、状態の読みのほかの読みと同じ受け口に落ち、その回の状態を無しとして、失敗の回数（`_failedReads`）に 1 を足す。パイプの具合を表す物なので、ほかの読みと分けない。回数が続けて上限（`MaxConsecutiveFailures`）に達すると、カメラ用プログラムに届かない時の文を出す。取り決めに反する答えは、ほかの読みと同じく違反として扱う
- `WpdCameraAgentLifecycleV3` の包みは新しい口を中へ渡し、口を持たない相手には `UnsupportedOperation` を返す（`ReadAfAreaMarksAsync` と同じ形）
- 重なりは塗る以外に使わない（AF の点の置き換え・位置の推定・撮影の判断に使わない）

##### 古い画面・古いカメラ用プログラムとの組み合わせ

| 画面 | カメラ用プログラム | 動き |
| --- | --- | --- |
| この読みを知らない | 部品を持つ | 画面は読まない。カメラ用プログラムは計画ごとに重なりを求めて持つが、ほかの答えは変わらない |
| この読みを知る | 部品を持たない | `UnsupportedOperation`。画面はそのカメラ用プログラムに二度と聞かず、メニューの項目は押せない（理由「このカメラ用プログラムでは、重なりの範囲は出せません」） |
| この読みを知る | 部品を持つ | 上の取り決めどおり |

撮影用アプリとカメラ用プログラムは同じ出力に入れて配る前提だが、上の 2 つ目の組でも止まらずに帯が出ないだけにする。

##### 重なりの範囲の見本

`tests/fixtures/wpd-camera-agent-v3/composite-overlap*.json`（16 本）と、`index.json` の別の節 `compositeOverlap`（`cases` の数と固定の表は変えない）。受け入れ 1・断り 4・読み手が拒むべき答え 9・頼み 2。値は全部作り物で、`composite-frame.response.json` の絵（番号 12・位置の番号 0・32×16・継ぎ目の列 16）にそろえてある。一覧は見本の README の「つないだ映像の重なりの範囲（任意。#454）」。

- 見本は手で作った数だけ。実機で動かした答えや、実測の S のビルドの答えは写さない
- 重なりを求める試験は、名目か作り物の S（`a0_live_view_map_nominal`・`_synthetic`）と作り物の条件で行う
- この文書・Issue・コミットの文・試験には、実機で見た重なりの数、塗りの画面写し、名目と実測のビルドの塗りの比べを書かない

##### 書く所と読む所（#454）

前例は `afAreaMarks` の置き場（C++: `wpd_camera_agent_v3_af_area_marks.hpp`・`wpd_camera_agent_protocol_v3.hpp`・`wpd_camera_agent_v3_dispatcher.hpp`・`wpd_camera_agent_v3_response_reader.hpp`・`wpd_camera_agent_v3_session.hpp`。C#: `WpdCameraAgentProtocolV3AfAreaMarks.cs`・`WpdCameraAgentAfAreaMarksV3.cs`・`WpdCameraAgentClientV3.cs`・`WpdCameraAgentLifecycleV3.cs`・`WpdCaptureStageViewModel.cs`）。重なりを求める所は `agent_stage2_composite.hpp` の `DrawOnce`。新しく足したファイルは、C++ が `wpd_camera_agent_v3_composite_overlap.hpp`（答えの検査と書き手）、C# が `WpdCameraAgentCompositeOverlapV3.cs`・`WpdCameraAgentProtocolV3CompositeOverlap.cs`（答えの型と読み手）・`WpdOverlapBandShape.cs`（塗りの形）。重なりを返す関数は `live_composite_point.hpp` の `LiveCompositeOverlapOf`。試験の名前は状態の行の下に書いた。

#### #458 結果の元の画像（任意の読み `resultOriginals`）

状態: 書いた。組み立てと試験は未実行（※未検証）。実機は※未検証。

所有者の答え（2026-12-16）: 8 つの質問のうち「片台で撮った 1 枚を画面から出力できる」と「合成が作れなかった時に、保存済みの元の画像を取り出すボタン」の 2 つは、答えが「おすすめで」（おすすめは「はい」）。答えの言葉は原文のまま。

##### 何のための読みか

つないだ画像が作れなかった結果（合成できなかった組・片台の撮影・校正を決めた結果）でも、保存済みの元の画像を画面から取り出せるようにする。この読みは、取り出してよいか、どの画像か、ボタンの名前とその下の文をカメラ用プログラムから受け取るための物。画面（WPF）は受け取った物を出すだけで、取り出してよいかを自分では決めず、文も持たない。

選択肢（`choices`）には足さない。選択肢は 3 つの語（`retake`・`output`・`calibrate`）の表で、古い画面は表にない語を読めずに断る。この読みは別の操作なので、読まない画面は何も知らされず、持たない Agent は `UnsupportedOperation` で断る。`state`・`result`・`hello` は 1 バイトも変えない（`resultAdjust`〔#445〕と同じ足し方）。

##### 頼み

`operation` は `resultOriginals`、`payload` は `{}`。欄を足した頼みは `UnexpectedField`（結果は選ばせない。答えは `state` が見せている結果のものだけ）。押下ではないので、`hello` の押下の表（11 個）と断りの符号の表（17 個）は変えない。読みは何も変えず、カメラへ何も送らない。

```json
{"schemaVersion":"a0.camera-agent.wpd-dual.v3","simulation":false,"marker":"WpdDual","requestId":"wd-8901","operation":"resultOriginals","payload":{}}
```

##### 答え

`resultCode` は `ResultOriginals`。`payload` は次の 5 項目だけで、過不足は違反。

```json
{
  "offered": true,
  "runId": "run-111-1",
  "originals": [
    { "cameraAlias": "CAM-A", "sha256": "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef", "bytes": 644 },
    { "cameraAlias": "CAM-B", "sha256": "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210", "bytes": 652 }
  ],
  "label": "元の画像を出力する",
  "note": "撮ったままの元の画像を出力します。つないだ画像ではありません"
}
```

| 項目 | 中身 |
| --- | --- |
| `offered` | 真偽。元の画像を出力してよいか |
| `runId` | `run-<数字>-<数字>` または `null`。答えが属する結果の run。`offered` が偽の時だけ `null` |
| `originals` | 配列。要素は `cameraAlias`・`sha256`・`bytes` の 3 つだけ（役割も場所も持たない）。`offered` が真なら 1〜2 件、偽なら空 |
| `label` | ボタンの名前。`offered` が偽なら空文字 |
| `note` | ボタンの下の文。`offered` が偽なら空文字 |

約束:

- 出すのは、`state` が見せている結果が、つないだ画像を持たず（`kind` が `originalsOnly`）、画像が 1〜2 件ですべて元の画像の時だけ。撮影の目的や、つないだ画像が無い理由は問わない。つないだ画像のある結果、写真の無い結果、結果が無い時は出さない（`offered` が偽の答え）
- `runId` と `originals` は、その結果の `runId` と `images` と同じ値・同じ並び。画面は、自分が見せている結果の `runId` と元の画像が答えと全部同じ時だけ答えを使う
- `originals` の各要素: `cameraAlias` は `hello` の `cameras` のどれか（重複なし）、`sha256` は 64 桁の 16 進、`bytes` は 1〜2,147,483,647
- 場所（パス）は答えに入れない。画面は `runId` とカメラで保存済みのファイルを探し、`bytes` と `sha256` を突き合わせる。一致しなければ出力しない
- `label` と `note` は表示してよい文（長さは 512 バイトまで。カメラの別名・場所・時刻・日付・run を書かない）。文の字は Agent 側の `wpd_camera_agent_v3_result_originals.hpp`（`result_originals_text`）に 1 か所だけ置く。この 2 文は取り決めで、字を変えるなら両側の見本と試験を一緒に直す
  - ボタン: 「元の画像を出力する」
  - 下の文: 「撮ったままの元の画像を出力します。つないだ画像ではありません」
- 書き手は、読み手が断る答えを作らない。出せない画像が混ざった結果は、答えを作らず `offered` が偽にする
- `run` と SHA-256 はログに書かない

##### 断り

| 断り | 出る時 |
| --- | --- |
| `UnsupportedOperation` | 部品を持たないカメラ用プログラム（`WpdAgentV3OptionalParts::result_originals` を立てない版）、または止まる途中 |
| `UnexpectedField` | 頼みの `payload` が `{}` でない |

共通の断り（封筒・版・頼みの形の検査）は今までどおり。受けるのは共通の断りだけで、押下の断りやカメラの断りは違反。

##### カメラ用プログラムの側

- 答えは `ResultOriginalsOf(shown)`（`wpd_camera_agent_v3_result_originals.hpp`）が、`state` が見せている結果から作る。セッションの口は `ResultOriginals()` の 1 つだけで、撮影中（`state` が結果を見せない間）は「出さない」答えを返す
- ディスパッチャは、セッションが `SupportsResultOriginals()` と `ResultOriginals()` を持つ時だけ操作を開く（`resultAdjust` と同じ「組み込みの検出」）。持たないセッションは `UnsupportedOperation`
- 撮影の流れ・結果の組み立て・行の作りは変えない

##### 画面の側（読み手）

- `IWpdResultOriginalsClient.ReadResultOriginalsAsync` と、`WpdCameraAgentProtocolV3Codec.DeserializeResultOriginalsResponse`。項目の過不足なし、型、上の約束を確かめ、`hello` の `cameras` を渡して別名を照らす
- 断りとして受けるのは共通の断りだけ。`UnsupportedOperation` なら、画面は元の画像の出力を出さない
- `WpdCameraAgentLifecycleV3` の包みは新しい口を中へ渡し、口を持たない相手には `UnsupportedOperation` を返す（`ReadResultAdjustAsync` と同じ形）
- ボタンと出力の画面側（`ViewModels/`・`MainWindow.xaml`・記録の書き出し）はこの取り決めの範囲外

##### 古い画面・古いカメラ用プログラムとの組み合わせ

| 画面 | カメラ用プログラム | 動き |
| --- | --- | --- |
| この読みを知らない | 部品を持つ | 画面は読まない。ほかの答えは 1 バイトも変わらない |
| この読みを知る | 部品を持たない | `UnsupportedOperation`。元の画像の出力は出ない。止まらない |
| この読みを知る | 部品を持つ | 上の取り決めどおり |

##### 見本と試験

`tests/fixtures/wpd-camera-agent-v3/result-originals*.json`（33 本）と、`index.json` の別の節 `resultOriginals`（`cases` の数と固定の表は変えない）。受け入れ 3・断り 2・読み手が拒むべき答え 26・頼み 2。値は全部作り物（SHA-256 は 16 桁の並びのくり返し、カメラは CAM-A・CAM-B だけ）。

- C++: `wpd_camera_agent_protocol_v3_tests.cpp` の `CheckResultOriginalsOperation`・`ResultOriginalsAnswerRules`・`ResultOriginalsOfFollowsTheResult`・`OperationNamesKeepTheirPlaces`・`CheckResultOriginalsSamples`。`OperationNamesKeepTheirPlaces` は、操作の名前の表が 18 個になっても名前の位置と、`resultAdjust`・`state`・`compositeFrame` の答えが変わらない事を見る
- C#: `WpdCameraAgentProtocolV3Tests.ResultOriginals.cs`・`WpdCameraAgentClientV3Tests.ResultOriginals.cs`
- 試験は書いただけで、まだ流していない（※未実行）。流すのは最後の 1 回で、変えた所に当たる試験だけ

置き場: C++ は `wpd_camera_agent_v3_result_originals.hpp`（新）、`wpd_camera_agent_protocol_v3.hpp`・`wpd_camera_agent_v3_dispatcher.hpp`・`wpd_camera_agent_v3_response_reader.hpp`・`wpd_camera_agent_v3_session.hpp`。C# は `WpdCameraAgentResultOriginalsV3.cs`・`WpdCameraAgentProtocolV3ResultOriginals.cs`（新）、`WpdCameraAgentProtocolV3.cs`・`WpdCameraAgentClientV3.cs`・`WpdCameraAgentLifecycleV3.cs`。

#### #460 カメラが 1 台だけの時（ライブと片台の撮影）

状態: カメラ用プログラムの変更は書いている途中（※実装中）。組み立てと試験は未実行、実機は※未検証。決まりの文は 2026-12-17 に入れた: `AGENTS.md` の ADR-0050 の項の (a)・(c)、`docs/DECISIONS.md` の ADR-0023 の追記 4・ADR-0036 決定 2 の 7 の追記・ADR-0039 決定 5 の追記・ADR-0050（「所有者の要件と決定」の 25、決定 3 の追記 2、決定 5 の追記 2 の追記）。

所有者の言葉（2026-12-16、原文のまま）: 「ちょっと仕事の都合上今片方しかカメラさせないから、それで確認する。」「片方だけだとカメラ立ち上がらないの？」。問い「片方だけでもライブと撮影ができるように直しますか？」への答えは「はい」。

##### 何が変わるか

登録は 2 台のまま。ライブを始めた時の探しで、登録の 2 台のうち 1 台だけが見つかった時は、見つかった本体だけでライブを動かす。その本体で、ライブの映像・AF・その本体の映像の上の AF 枠の移動・片台の撮影・元の画像の出力（#458）ができる。2 台が見つかった時の答え・ログの行・カメラへ送る命令の並びは、1 バイトも変えない。

- 登録の本体が 1 台も見つからない時は今どおり、ライブは始まらない（`live_start_failed=bodies reason=none-found`。下の「断った時の理由の語」）
- 登録に無い D810 がつながっていても、ライブは始まる（#462）。身元が登録の 2 つのどちらとも違う本体は、探しの結果に入れず、開き直さず、何も送らず、カメラの枠も作らない。ほかの仕事で使っている D810 が同じ PC につながっていても、登録の本体のライブは止まらない。探しの時に身元を読むための読み取りの open が 1 回あるだけ。実機ではまだ確かめていません（※未検証）
- 探しの時に開けない・身元を読めない・身元が空で返る・閉じ方が確かめられない D810 は、その 1 台を「見つからなかった」として飛ばし、探しは続ける。飛ばした本体の読み取りの口は、読めなかった時も閉じる。デバイス一覧そのものが読めない時（1 回の探しで 32 台を超える時を含む）は、今どおり探し全体の失敗。実機ではまだ確かめていません（※未検証）
- 同じ登録の身元を持つ本体が 2 台ある時、登録の身元が空の時、登録の 2 つが同じ身元の時は、今どおり始めない。登録が 2 台でない時も今どおり始めない。見つかった本体は、いつも登録の 2 台の部分列
- 開発用の画面と記録先の確認の道具が使う厳しい探し（登録の本体が全部あり、登録に無い D810 が無い事を求める）は変えない

###### 断った時の理由の語（#462）

探しが本体を 1 台も返さずに終わった時、ログの 1 行を `live_start_failed=bodies reason=<語>` にする。行の頭の `live_start_failed=bodies` は今までと同じで、語は後ろに足す。語は次の 6 つだけで、例外の文・システムの符号・身元・道は入れない。画面に出る文は、どの理由でも今までと同じ 1 つ。

| 語 | 意味 |
| --- | --- |
| `none-found` | デバイス一覧は読めたが、登録の本体が 1 台も無い |
| `duplicate` | 同じ登録の身元を持つ本体が 2 台ある |
| `registration` | 登録が使えない（登録が無い・身元が空・登録の 2 つが同じ身元・登録の表が読めない） |
| `bus` | デバイス一覧そのものが読めない（作れない・更新できない・取れない・32 台を超える） |
| `placement` | 見つかった本体が登録の別名の並びに合わない（探しのあとの、セッション自身の確かめ） |
| `other` | 上のどれでもない例外 |

探しが成功した時の行 `inventory registered=… bound=… SDK=0` の後ろに、`ignored=<登録に無いので飛ばした D810 の数> unreadable=<開けない・読めないので飛ばした D810 の数>` を足す（前の鍵の名前と順は変えない）。探しが登録の本体を返さずに断った時は、別の 1 行 `inventory_refused registered=<数> d810=<読めた D810 の数> unreadable=<数> SDK=0` を残す。どれも数だけで、身元は書かない。
- 「いない」は、ライブを始めた時の探しの結果だけで決まる。パイプの頼みからは決めない。撮影の時に開けなかった本体も「いない」とは見なさない（今どおり失敗）
- 自動ではつなぎ直さない。ライブの途中でもう 1 台をつないでも、そのライブには入らない。2 台に戻るのは、人がライブを止めて、もう一度始めた時だけ。表示（つないだ映像・カメラごと）も自動では切り替えない
- 開発用の画面は変えない（2 台がそろわないとライブを始めないまま）

##### 取り決めの形は変えない

`a0.camera-agent.wpd-dual.v3` の形は変えない。`hello` と `state` のカメラは登録の 2 台のまま。状態の語 5 つ（`stopped`・`starting`・`live`・`stopping`・`failed`）、押下の表 11 個、断りの符号 17 個、`state` の欄、`index.json` の `cases` の数は変えない。C# の読み手と画面も変えない。1 台である事と、その時に押せない理由は、カメラ用プログラムが作る文（行と理由）で言う。行の種類は開いた集合なので、今の画面は新しい種類の行をそのまま出す。

##### 意味の決まり

1. ライブが動いている間（どれかのカメラが `starting`・`live`・`stopping` の間）の `stopped` は、ライブを始めた時に見つからなかった登録の本体を言う。その本体は `frameCount` が 0、`failureText` が空（失敗ではない）。ライブを止めると 2 台とも `stopped` に戻り、`StartLive` は今どおり押せる。次の `StartLive` で、探しをもう一度する
2. その間、`state.capture.rows` に種類 `cameraMissing` の行がちょうど 1 行ある。文は下の「文」の 1。行の上限（16 行）は守る。ほかの行との並びの位置は※要確認
3. `oneCameraCapture` の `cameras` には、いない本体を書かない（`hello` の `cameras` の順の部分列という今の決まりのまま、要素が 1 つになる）
4. 片台の撮影で、撮らない側がいない本体の時は、その本体を開かず、何も送らず、読まず、止めの記録を作らない（上の「撮らない側のカメラ（#458）」の表の最後の行）。もとからある止めの記録は今どおり読み、どちらかの本体に止めがあれば、片台の撮影も断る。記録は書き換えない・動かさない・消さない

##### 押下の判定

判定は、カメラ用プログラムの中の 1 か所で 2 つに分ける。

- 2 台用: 「登録のカメラが全部 Live」。今の判定のまま
- 1 台でも使える押下: 「そのカメラがいない本体でなく、Live で、いる本体が全部 Live」

いない本体が無い時は、2 つは同じ値になる。

| 押下 | いる本体 | いない本体・1 台の間に断る物 |
| --- | --- | --- |
| `AutoFocus`・`FocusNear`・`FocusFar` | 今どおり | 断る。そのカメラのフォーカスの行は `allowed` が偽、理由は「文」の 3。符号は※要確認 |
| `MoveAfArea`（その本体の映像の上の点） | 今どおり | 断る（符号は※要確認） |
| `CaptureOne` | 押せる（判定は上の「`CaptureOne`（押す）」と、上で直した (2)） | `compositeNotReady` で断る。カメラには何も送らない。ログに `reason=one_camera_target_absent` |
| `CapturePair` | 1 台の間は断る | `compositeNotReady` |
| `AutoAdjust`・`ReturnToAutomatic`・`StepPosition` | 1 台の間は断る | `liveNotRunning` |
| `MoveAfAreaJoined`・`Recalibration`・`CameraSettings`・`PrepareRecordingDestination` | 1 台の間は断る | 符号は今の 17 個のどれか（※要確認） |
| `StartLive`・`StopLive` | 今どおり | 今どおり |

- 2 台用の押下の `reason` は、文の 4（「カメラが 1 台だけなので押せません。…」）。`state.capture.allowed` と `presses[]` の `CapturePair` の行は、同じ値・同じ文にする
- 押下を送ってしまった時の断りの文は、今どおり `hello` の `pressRefusals` の、符号ごとの文。1 台用の文ではない。画面は `state` の理由で先にボタンを押せなくしているので、ふつうは届かない（※要確認）
- 推定が頼まれている間は AF を止める決まりがある。1 台の間は推定を走らせないので、「推定が頼まれている」とは見なさない。1 台の間に AF が止まったままになるのを防ぐため
- Ctrl+F と［両方AF］は、押せる本体にだけ届く。いない本体の AF の押下は、上の表のとおり断られる。画面が押せない側の押下を送らずに済ませるかは※要確認

##### つないだ映像・位置・推定・水準器

- 1 台の間は、つないだ映像の係を止める（ライブが止まった時と同じ止め方）。`composite.status` は `unavailable` のまま。`composite.rows` は `unconfirmed` の行と、文の 2 の status の行だけ。推定中の文（「自動合成中です…」）は出さない
- 位置（P）・出どころ・serial・手で入れた量は動かさない。位置の刻みは断る（上の表）
- ライブの開始で頼まれる推定（カメラ用プログラムを起動した後の最初のライブ・校正を変えた後の最初のライブ）は、1 台のライブでは走らせず、頼まれたまま残す。次に登録の 2 台がそろって始まったライブで 1 回走る
- 写真からの直し・つないだ画像・写真から測る傾きは、1 台の間は作らない（片台の撮影の結果は、今どおり合成を持たない）
- 水準器: いない本体の `level[].text` は文の 3。いる本体の行は今どおり

##### 1 台の時の文

文はカメラ用プログラムが作る。どの文にもカメラの名前（`CAM-A` など）を入れない（C# の読み手は、つないだ映像の表示に出す文と押下の理由にカメラの名前があると断るため）。

| No. | 出る所 | 文 |
| --- | --- | --- |
| 1 | `capture.rows` の `cameraMissing` の行（準備の画面の撮影の状態の行） | 登録した 2 台のうち 1 台が見つからなかったので、見つかったカメラだけでライブを映しています。2 台で撮る時は、もう 1 台をつないでから、ライブを止めて、もう一度始めてください |
| 2 | つないだ映像の帯の status の行 | カメラが 1 台だけなので、つないだ映像は作れません。カメラごとの表示で確かめてください |
| 3 | いない本体の水準器の行と、AF の押せない理由 | このカメラは、ライブを始めた時に見つかりませんでした |
| 4 | 2 台用の押下の押せない理由 | カメラが 1 台だけなので押せません。1 台で撮る時は、カメラごとの表示のボタンを使ってください |

##### ログ

ライブの開始の行 `live_session_started cameras=<いる数>` に、いない本体の別名を `absent=<別名>` で添える。2 台の時は今と同じ行（`absent` を付けない）。別名だけを書き、機器の識別子は書かない。

##### 変えない物

- 2 台がそろった時の `hello`・`state`・任意の読みの答え、ログの行、カメラへ送る命令の並び（片台の撮影で撮らない側を 1 回開き、読み、閉じる事を含む）
- 登録の照合（探しと、開くたび）・リース・撮影の止め・設定の書き込みの止め・180 秒の期限・送り直さない事・自動でつなぎ直さない事・表示を自動で切り替えない事
- 開発用の画面

##### この票に入れない物

ライブの途中で 2 台目を足す事、表示の自動切り替え、1 台での記録先の準備・カメラの設定・校正、カメラの欄の「つながっていない」の札、開発用の画面の 1 台のライブ。

##### 1 台の時の見本と試験

- 2 台の今の見本は 1 バイトも変えない。1 台のライブの見本を足す（名前は※要確認。案は `state-live-one-camera-a.response.json`・`state-live-one-camera-b.response.json`）。`index.json` の節 `liveRows` の `rowKinds` に `cameraMissing` を足す。`oneCameraCapture` の要素が 1 つの答えは、今ある見本 `one-camera-subset` の形
- 試験は書く。流していない（※未実行）。流すのは最後の 1 回で、変えた所に当たる試験だけ

##### 分からない事（※要確認）

- 電源を切った本体がケーブルでつながっている時、探しでどう見えるか
- いない本体に止めの記録が残っている時に、片台の撮影が断られる事（決まりどおりの見込み）を実機で
- つながっている本体の記録先が、もうカメラ内メモリーになっている事（記録先の準備は 2 台が要る）
- 登録が 1 台だけの時は、今どおり始まらない（実機で確かめる時の前提）

### `PressNotAllowed` の `code`

`PressNotAllowed` の答えだけは、固定の文 `detail` のほかに `code`（符号）を持つ。ほかの拒否は `detail` だけ。`reason` は v3 でも文の欄の名前で、符号を入れない（`presses[].reason`・`capture.allowed.reason`）。符号の欄は `code`（`capture.allowed.code` と同じ名）と、止めの `cause`。

符号は押下ごとに決まる。送った押下の表にない `code` を持つ答えは、読み手が不正な答えにする。

| 押下 | 断る `code` |
| --- | --- |
| `StartLive` | `liveRunning`・`captureRunning` |
| `StopLive` | `liveNotRunning` |
| `StepPosition` | `liveNotRunning`・`captureRunning` |
| `CapturePair` | `liveNotRunning`・`captureRunning`・`seenSerialChanged`・`compositeNotReady`・`cameraHold`・`holdRecordUnreadable`・`settingsWriteHold` |
| `AutoFocus`・`FocusNear`・`FocusFar` | `liveNotRunning`・`captureRunning`・`settingsWriteHold`・`focusUnavailable` |
| `ReturnToAutomatic` | `liveNotRunning`・`captureRunning`・`noManualPosition` |
| `AutoAdjust` | `liveNotRunning`・`captureRunning`・`autoAdjustUnavailable` |
| `ReleaseCameraHold` | `liveRunning`・`captureRunning`・`holdRecordUnreadable`・`holdChanged`・`holdNotFound`・`holdMoveFailed` |
| `ApproveCaptureSettings` | `captureRunning`・`settingsMismatch`・`settingsSerialChanged`・`noSettingsToApprove` |
| `PrepareRecordingDestination`（任意・表の外） | `liveRunning`・`captureRunning`・`cameraHold`・`holdRecordUnreadable`・`settingsWriteHold` |
| `CameraSettings`（任意・表の外） | `liveRunning`・`captureRunning`・`seenSerialChanged`・`settingsWriteHold` |
| `Recalibration`（任意・表の外） | `liveNotRunning`・`captureRunning`・`seenSerialChanged`・`compositeNotReady`・`cameraHold`・`holdRecordUnreadable`・`settingsWriteHold` |
| `MoveAfArea`（任意・表の外） | `liveNotRunning`・`captureRunning`・`settingsWriteHold`・`focusUnavailable` |
| `MoveAfAreaJoined`（任意・表の外） | `liveNotRunning`・`captureRunning`・`settingsWriteHold`・`focusUnavailable` |
| `CaptureOne`（任意・表の外） | `CapturePair` と同じ 7 つ |
| `AdjustResult`（任意・表の外） | `captureRunning`・`seenSerialChanged`・`compositeNotReady` |

| `code` | いつ |
| --- | --- |
| `liveNotRunning`・`liveRunning` | ライブの状態が合わない。`CapturePair` では `capture.allowed.code` にも出る |
| `captureRunning` | 撮影の途中 |
| `seenSerialChanged` | `CapturePair` の `seenSerial` が今の serial と違う。`CameraSettings` では、見ていたパネルか確認の画面が今の物と違う。`Recalibration` では、見ていた `flowSerial`・`outcomeId` が今の物と違う、または今の段で受けない `action` |
| `compositeNotReady` | 両台の新しい frame がそろっていない、または、条件が読めているのに今の位置で C を描けていない（写真からの直しの後の焼き直しが済む前を含む）。合成の条件が無い・読めない時は、この符号で断らない（撮影は受け、合成は「作れませんでした」と校正の選びで終わる）。#469 から、PC の空きが 1 組分に足りないと読めた時もこの符号で断る（理由の文は空きの文。下の「空きが足りない時の断りと、行 `captureRoomLow`」） |
| `cameraHold` | 止めが 1 つでも立っている |
| `holdRecordUnreadable` | 止めの記録が読めない（`holdsReadable` が偽）。`CapturePair` と `ReleaseCameraHold` の断り |
| `settingsWriteHold` | 設定の書き込みの止めが効いている（止めの記録は、開発用の画面と設定の書き込みを組み込んだ Agent で同じ物を読む）。`CameraSettings` では、止めが写す・書く計画を許さない時 |
| `settingsMismatch`・`settingsSerialChanged`・`noSettingsToApprove` | `ApproveCaptureSettings` の断り（2 台で違う・札が今と違う・承認する物が無い）。`noSettingsToApprove` は設定が `unread` か `approved` の時 |
| `holdChanged`・`holdNotFound`・`holdMoveFailed` | `ReleaseCameraHold` の断り（札が今の止めと違う・その止めが無い・止めの記録を動かせなかった） |
| `focusUnavailable` | 対象カメラがピント操作を受け付けない。フォーカス欄に理由を表示する |
| `noManualPosition` | `ReturnToAutomatic` の対象が無い |
| `autoAdjustUnavailable` | `AutoAdjust` で映像からの推定を頼めない（合成の条件が読めていない・条件に映像からの推定が無い・推定を持たない Agent）。文は開発用の画面の「この固定の合成条件では、映像からの自動調整は無効です」と同じ |

- `Recalibration` の断りは `CapturePair` と同じ 7 つ。細かい理由は符号でなく `calibration.rows` の `refusal` 行で言う（上の「校正」）。`MoveAfArea`・`MoveAfAreaJoined` は `AutoFocus` と同じ 4 つ、`CaptureOne` は `CapturePair` と同じ 7 つ。`AdjustResult` は 3 つで、`captureRunning` は撮影・準備の操作・校正・設定の書き込み・作り直し・矢印の確かめの途中、`seenSerialChanged` は `seenAdjustSerial` が今の `adjustSerial` と違う時、`compositeNotReady` は結果が無い・別の結果・対象外・条件が撮影の時と違う・版の番号が 999 を超える・版のフォルダがもう在る時（上の「結果の画面の手直し」）。符号は 17 のまま増やさない
- カメラが 1 台だけのライブの間（#460）は、2 台用の押下を上の表の符号で断る（`CapturePair`・`CaptureOne` のいない本体は `compositeNotReady`、`AutoAdjust`・`ReturnToAutomatic`・`StepPosition` は `liveNotRunning`）。表も符号の数も変えない（上の「#460 カメラが 1 台だけの時」）
- `DismissResult`（任意・表の外。#449。実機は※未検証）は `PressNotAllowed` を返さないので、上の表に行を持たない。届いた答えが `PressNotAllowed` なら、読み手は不正な答えにする
- 撮影の設定が承認されていない・2 台で違う事は、`CapturePair` の押下では断らない。2 台で違う事は撮影の前の確かめ（`capture` の節）で止める。承認されていない事では止めず、撮って結果に `settingsUnapproved` の行を足す（#458）
- `CapturePair` が複数の理由に当たる時の順（※仮）: `captureRunning`、`holdRecordUnreadable`、`cameraHold`、`liveNotRunning`、`compositeNotReady`、`settingsWriteHold`、`seenSerialChanged`。PC の空きの不足（#469、符号は `compositeNotReady`）は、ほかの理由が 1 つも無い時にだけ当てる（一番最後）
- 押下の理由を `state` から引く形では、解く押下のように直前に変わる理由が言えない。そのため `PressNotAllowed` だけは、v1・v2 の「拒否は `detail` だけ」の例外として、符号を持つ

## 押下の印の表

Agent が受けた `pressId` を覚える表は、v2 の 2 つにピント合わせの表と設定の表（任意）を足して 4 つに分ける。どの `pressId` も、どの表でも、どの押下でも、2 度は使えない（`PressAlreadySeen`）。

| 表 | 入れる押下 | 満杯の時 |
| --- | --- | --- |
| 制御の表（65,536 件。※仮の値） | `StartLive`・`StopLive`・`CapturePair`・`ReturnToAutomatic`・`ReleaseCameraHold`・`ApproveCaptureSettings`・`Recalibration`（任意。どの `action` でも）・`CaptureOne`（任意）・`DismissResult`（任意。#449。実機は※未検証） | 新しい押下は `PressIdTableFull` で断る（fail closed）。`StopLive` は v2 のとおり、印を覚えずに断らず次の判断へ進む |
| 手の刻みの表（65,536 件。※仮の値） | `StepPosition`・`AutoAdjust`・`AdjustResult`（任意。どの `action` でも） | この 3 つだけを `PressIdTableFull` で断る。推定の途中の `AutoAdjust` は受けて何もしないので、何度押されても制御の表は埋まらず、撮影とライブの開始は断られない |
| ピント合わせの表（65,536 件。※仮の値） | `AutoFocus`・`FocusNear`・`FocusFar`・`MoveAfArea`（任意）・`MoveAfAreaJoined`（任意） | ピント合わせの押下だけを `PressIdTableFull` で断る。断られたピント合わせの押下が多くても、制御の表は埋まらず、撮影とライブの開始は断られない |
| 設定の表（65,536 件。※仮の値） | `CameraSettings`（任意） | 設定の押下だけを `PressIdTableFull` で断る。値を選ぶ押下が多くても、制御の表は埋まらない |

断った押下の `pressId` も、形が正しく新しい物は覚える（同じ要求を 2 回送って違う答えを返さないため。v2 と同じ）。

制御の表の上限は、はじめ 1,024 件だった（#450 の M-22。長い撮影の日に満杯になり、撮影もライブの開始も断られる）。表は同じ押下を 2 回送らないための守りで、古い印を忘れると、届くのが遅れた古い押下がもう一度カメラへ送られうる。そのため忘れて空ける事はせず、上限をほかの 3 つの表と同じ 65,536 件に上げた（#453）。満杯の時の断り方（`StopLive` は覚えずに判断へ進み、ほかは `PressIdTableFull`）は変えない。使う量は、32 文字の印 65,536 件で 1 件 100〜130 バイトとして 7〜8 MB ほど（※推定。測っていない）。v2 の制御の表（1,024 件）は変えない。

## `state` に足す欄

### `capture`

| 欄 | 中身 |
| --- | --- |
| `status` | `none`・`stoppingLive`・`capturing`・`composing`・`ended`（成功に見える語を持たない）。ライブを開いたまま撮る Agent（#426）が、ライブの担当の待ちを待つ間も `stoppingLive` で、進みの行だけが「映像を一時止めて、撮影の準備をしています」になる。`ended` は、次の `CapturePair` を受けるまで続く（その間にライブを始め直しても変わらない） |
| `rows` | 進みの行 `[{kind, text}]`（C++ の文）。#453 の 3 つ目の束から、ライブの待ちの行（`liveStarting`・`liveIdle`）と図面の入れ替えのすすめ（`drawingSwap`）、PC の空きの警告（`captureRoomLow`、#469）も、`state` を作る時に後ろへ足す（上の「#453 の 3 つ目の束」） |
| `allowed` | `{allowed, code, reason}`。`CapturePair` の可否で、`presses[]` の `CapturePair` の行と同じ。断る時の `code` は上の符号、`reason` はその時の文 |
| `result` | `status` が `ended` の時だけ（それ以外は `null`） |

`result`: `runId`・`kind`・`cameraSide`・`rows`・`choices`・`warnings`・`record`・`images`・`seamColumn`。片台の撮影（任意）の結果だけ、最後に `oneCamera` が付く（上の「片台の撮影」）。結果の画面で作り直した版（任意。版 2 以上）の結果だけ、最後に `revision` が付く（上の「結果の画面の手直し」）。

| 欄 | 中身 |
| --- | --- |
| `kind` | `composite`・`originalsOnly`・`none` |
| `cameraSide` | `notSent`（シャッターを送らなかった）・`complete`・`deadline`・`failed`・`uncertain`（結果が分からない）。合成の結果とは別の欄。成功に見える語は持たない |
| `rows` | 結果の行 `[{kind, text}]`。合成が作れなかった理由もここに書く（警告にしない）。合成の結果の行は、下の「結果の行」 |
| `choices` | `retake`・`output`・`calibrate` の部分集合 |
| `warnings` | `[{code, text}]`。0 個以上。`kind` が `composite` の時だけ空でなくなる |
| `record` | 確認記録の元（下） |
| `images` | `[{role, cameraAlias, sha256, bytes}]`。`role` は `composite`・`original`。合成の `cameraAlias` は `null` |
| `seamColumn` | 継ぎ目の列。`kind` が `composite` の時だけ数、ほかは `null`。※2 台の継ぎ目 1 つに固定した欄。4 台（2×2）になる時は版を改め、継ぎ目の配列に替える |

結果の約束:

- **ライブの戻し**: 撮影が終わった時、Agent がライブを 1 回始めるのは、`cameraSide` が `complete` で、止めが 1 つも立っていない時だけ（始める前にログに 1 行書く。始めた後のライブの失敗は繰り返さない）。期限（`deadline`）・失敗（`failed`）・結果が分からない（`uncertain`）・シャッターを送らなかった（`notSent`）時と、止めが立った組では始めない。始めなかった時は、人が `StartLive` を押す。見本は、始めた形（`state-capture-composite`・`-composite-warning`・`-corrected`・`-kept-by-hand`・`-originals-only`・`-no-condition`）と、始めない形（`-deadline`・`-composite-held`・`-failed`・`-stopped-settings`）
  - 結果の画面の間のライブ（任意の部品 `result_dismiss`。#449。実機は※未検証）を持つ Agent は、上の「始める」時にも撮り終えた時には始めず、その 1 回を結果の約束として持ち、人が［撮り直す］で結果を片付けた時（`DismissResult`）か結果から校正を開いた時に送る（上の「結果の画面の間のライブ」）。始めない時の決まりは変えない。見本は `state-capture-composite-live-held`（カメラは止まったまま、結果の行の最後が `liveHeld`）
  - #466（2026-12-21 の所有者の指示。2026-12-28 に承認）: その部品を持つ Agent は、シャッターを送った失敗（`failed`）のうち写真が無いと確かめられた撮影にも、1 回を残す（上の「撮り終えた時と、残した 1 回」の表の #466 の行）。止めが残った撮影と、結果が分からない撮影は今までどおり残さない
- **出力を止めない**: `kind` が `composite` なら `choices` に `output` が必ず入る。警告・期限・線の超え・止めのどれでも外れない。`composite` でない結果に `output` は入らない
- 期限を過ぎた時は `kind` が `composite` のまま（両台の原画像が期限の前に公開・確かめ済みの組は、合成を作る）で、`cameraSide` が `deadline`、`record.pastDeadline` が真、`warnings` に `capture-deadline`。カメラ側を成功とは言わない
- `retake` は必ず入る（準備の画面へ戻るだけで、撮影を始めない）。`calibrate` は、合成の条件が無い・読めない時（`kind` が `originalsOnly`）だけで、合成の結果には入れない
- 撮影の前の確かめ（設定・止め・ライブを止められたか。#426 の借りる撮影では、待ちの間にライブが自分で終わっていないか）で止まった時は、シャッターを 1 つも送らず、`kind` が `none`・`cameraSide` が `notSent`・`choices` が `retake` だけ
- 撮影の前の確かめで止まった結果の `rows` には、カメラが断った理由の行（種類 `refusalLeft`・`refusalRight`）が付く。下の「結果の行 `refusalLeft`・`refusalRight`」

#### `warnings`

`code` の綴りは、確認記録・報告（v13）の警告の符号と同じ（`docs/design/fixed-composite-registration-formats.md` の警告の表）。記録の符号は全部ここにある（26 個。下の表）。各 `text` は C++ の文で、開発用の画面が同じ警告に出す 1 行（【基準外】などの区分、文、直し方）と同じ。1 つの `text` は 512 バイトまでで、超える時は文字の切れ目で切って「…」を付ける。継ぎ目のずれの警告は「ずれているかもしれません」と言う。

| `code` | 意味 |
| --- | --- |
| `seam-displacement` | 継ぎ目のずれの最大（`record.gate.maxPx`）が、操作する人の許容（`record.tolerance.px`。選ぶまでは線と同じ）を超えた |
| `seam-dx-unmeasured`・`seam-unmeasurable` | 左右のずれを測れなかった行がある・継ぎ目の中身から測れなかった。`seam-unmeasurable` は、最大が測れなかった（`maxPx` が `null`）時に出る |
| `placement-unverified` | 図面の配置を確かめられなかった |
| `placement-mismatch` | 図面の配置が食い違っている（食い違いは線の超えと別の警告で、最大の数が小さくても出る） |
| `gate-configuration`・`gate-not-run` | 継ぎ目のゲートの設定の問題・ゲートが動かなかった（`gate-not-run` も `maxPx` が `null`） |
| `geometry-level`・`time-budget` | 位置合わせの段を省いた・時間の予算で段を省いた |
| `capture-deadline` | 撮影の時間の枠を過ぎた（※報告に無い符号。この取り決めで 1 つ決めた名。要確認） |
| `camera-position`・`camera-rotation`・`camera-tilt`・`camera-height` | 推定した B の位置・回転・傾き・高さが、線を超えた |
| `surface-height`・`surface-tilt` | 推定した紙面の高さ・傾きが、範囲を超えた（高さには、動かした量を言うお知らせもある） |
| `output-edge-uncovered` | 出力の外周に、写真が届いていない所がある |
| `seam-lift`・`seam-lift-limit` | 継ぎ目で紙面が浮いて見える（お知らせ）・浮きが限度を超えた |
| `fold-near-seam`・`gutter-in-band` | 折り目の線が継ぎ目に近い・のどの線の帯が継ぎ目にかかる |
| `seam-wide-search` | 継ぎ目を合わせるのに、広い範囲を探した |
| `position-by-hand`・`position-from-live` | 撮影に渡された位置が、手で直した位置・ライブが写真から直した位置だった（お知らせ） |
| `estimate-beyond-envelope` | 使わなかった推定が、範囲の外だった（設置が動いたかもしれない） |
| `seam-unused-rows-beyond` | 継ぎ目の合否に使わなかった行（記録の `gate.corrected`）で、ずれが線を超えていた（合否は通っている。出力は止めない。【基準外】） |

警告は重なる。同じ `code` は 1 つの結果に 2 度出さない（記録に同じ符号が 2 つ以上ある時は、文を「。」でつないで 1 つにする）。1 つの結果の警告の数の上限は、符号の数（`index.json` の `maxWarnings`、26）。合成が作れなかった事は警告にしない（`kind` と `rows` で言う）。

次の 3 つの符号は、`record` の規則（下）で `warnings` に置けない時だけ、`warnings` に入れずに結果の行（種類 `warningNote`）へ同じ文で置く。記録の警告を 1 つも捨てないため。

| `code` | `warnings` に置く時 | 置けない時 |
| --- | --- | --- |
| `seam-displacement` | `maxPx` が `tolerance.px` を超えている | `maxPx` が許容以下、または `null` |
| `seam-unmeasurable`・`gate-not-run` | `maxPx` が `null` | `maxPx` が数 |

規則が求めるのに記録に無い時は、Agent が次の文を置く。`maxPx` が許容を超えた時の `seam-displacement`（「継ぎ目がずれているかもしれません。表示されたずれと許容を確かめてください」）、`maxPx` が `null` の時の `seam-unmeasurable`（「継ぎ目のずれを測れませんでした」）、期限の `capture-deadline`、最後の砦の時の `geometry-level`。

#### 結果の行

合成の結果の `rows` は、次の順に並ぶ。

1. `result`: 結果の 1 行（写真から位置を直した時は、そう言う文）
2. `unconfirmed`: 「未確認　正式の校正がまだ無いため、品質の保証には使えません」。`state` の `composite.rows` の先頭の行と同じ文と種類。承認済みの rig profile ができるまで、合成の画像はいつも未確認と言う。合成の画像を持つ結果（`kind` が `composite`）に必ず 1 つあり、持たない結果（`originalsOnly`・`none`）には無い。Agent の撮影の係が書き、client は文を作らずにそのまま出す。校正の印とは別の意味（承認された profile の合成ではない事）で、校正を持つ Agent でも全部の合成に付ける
3. `calibrationMark`: 校正（任意）を持つ Agent だけ。校正の印が `unchecked`・`lineNotMet`・`unknown` の時だけ 1 行（確かめていない校正で作った合成である事）。`kind` が `composite` の結果にだけ置く。`CapturePair` の撮影は押した時の印（押す直前に固める。印は、その合成に使う条件、つまり押した時にライブのセッションが描いている条件の印で、セッションがその条件の SHA-256 を渡す。v3 の条件を描いていない時は印を付けない（開発用の画面と同じ）。机が、有効な改訂がその条件だと分かっている時に読んだ印を持っていれば、設定も印も読まずにその印。そうでなければ有効な改訂を設定から 1 回読み、セッションの条件と同じ時だけ印を読んで机に残す（次からは読まない）。別の改訂の時と、読めない時と、読み手が断る時は `unknown`。前の条件の印と、`calibration` の問い合わせで最後に渡された条件は根拠にしない。開発用の画面と違うのは、`unknown` の側に倒れる場面だけで、`docs/DECISIONS.md` の「ふつうの対の撮影の印」に名前を挙げている）、校正の流れの合成は合成を始めた時の印（その印が合成に使う条件の印だと確かめられない時は `unknown`。決めた後の合成の項）
4. `calibration`: 校正（任意）を持つ Agent だけ。校正の流れの合成（決めた後の合成と、期限か止めだけが立った図面の組の合成）にだけ 1 行。校正の流れが言う一言（「校正はしませんでした」・どの決めの後の合成か）。校正の流れの合成が、流れが見込んだ改訂（書いた改訂、書かなかった時は図面の撮影の時の改訂）と別の改訂で作られた時だけ、続けて `calibrationRevision` を 1 行（「図面の写真は、いま有効な校正（改訂 N）で合成しました。」）。`calibrationRevision` は `calibration` と同じ順位で、`calibration` の直後に置く。上限で落ちるのは `registration` 以降と同じ後ろの側で、`calibrationRevision` は落とさない（`calibration` と同じく、入れる時に満杯なら後ろの行を 1 行落として入れる。Agent のログは、入ったかどうかを `composed_on_another_revision=1`（入らなければ続けて `row_added=0`）で言う）
5. `registration`: 開発用の画面の「状態の行」と同じ文を 1 文ずつ（位置合わせの段、渡された位置と写真の直し、B の姿勢と紙面、ゲート、判定と警告の数、時間で省いた段）。文が取り決めの規則に合わない行は出さない
6. `tolerance`: 警告の許容
7. `warningNote`: 上の 3 つの符号のうち `warnings` に置けなかった警告（あれば、最大 3 行）
8. `liveHeld`: 結果の画面の間のライブ（任意。#449。実機は※未検証）を持つ Agent だけ。その結果に残した 1 回がある間だけ、`state` を作る時に最後に 1 行（「確認の間はカメラを止めています。［撮り直す］で映像に戻ります。」）。Agent の結果そのものには足さない（上の「結果の画面の間のライブ」）
9. `liveStopped`（2本目。#453・L-5）: `liveHeld` と同じ形。1 回を残さない結果で、ライブが止まっていて `StartLive` が許されている間だけ、`state` を作る時に最後に 1 行（「この結果では、［撮り直す］を押しても映像は戻りません。映像に戻すには［ライブを始める］を押してください。」）。`liveHeld` とは同時に立たない（上の「結果の行 `liveStopped`」）

行の種類は一覧では照合しない（英字 1〜32 字）。行は 16 行まで。合成の結果の行は多くて 14 行（`result` 1・`unconfirmed` 1・`registration` 7・`tolerance` 1・`warningNote` 3・止めの知らせ `holdNotice` 1）。

#### 結果の行 `refusalLeft`・`refusalRight`（#458）

撮影の前の確かめ（`ReadWpdStillPreflight`）でカメラに断られ、シャッターを送らずに止まった結果（理由 `StoppedBeforeCapture`、および記録先の断り `RecordingDestination`）に、断られたカメラごとに 1 行足す。両台撮影と片台撮影の両方で足し、片台の結果の行は両台の行と同じになる。

- 順: 理由の行（`result` と、`settings` などの理由の行）の後、`holdNotice` の前。種類は 2 つ（左は `refusalLeft`、右は `refusalRight`）。2 台とも断られた時は 2 行
- 文: 「左のカメラ：」または「右のカメラ：」に、断りの種類ごとの 1 文を続ける。カメラの名前（`CAM-A` など）は書かない。左右は、撮影の係の中の 0 番を左、1 番を右とする（`recalibration_text.hpp` と同じ決め）。※要確認: 条件の左右が逆の時は、位置の語と食い違う
- 文の元: 開発用の画面の「撮影前の点検」の文と同じ表（種類 → 1 文）を、窓を持たない共有の部品 `still_preflight_text.hpp` に 1 つだけ置き、開発用の画面（`still_pair_text.hpp`）と Agent の両方が呼ぶ。開発用の画面の文は 1 字も変えない。知らせの種類（0xC102・0x4005・0xC101）の文は、符号（16 進）を含めて出す
- 断りの種類と文:

| 種類 | 文 |
| --- | --- |
| 知らせ 0xC102・0x400D | 前の撮影の『撮影終了』の知らせが本体に残っていました（0xC102）。 |
| 知らせ 0x4005 | 本体から『記録先が外れた』という知らせが届いていました（0x4005）。USB の抜き差し後に出ることがあります。 |
| 知らせ 0xC101 | PC に取り込んでいない画像が本体にある、という知らせがありました（0xC101）。 |
| 知らせ（ほか） | 想定していない知らせがありました（0x....）。符号が無い時は「想定していない知らせがありました。」 |
| 状態が落ち着かない | 本体の状態が続けて変わったので止めました。 |
| 画質 | 画質が JPEG Fine になっていません。 |
| 画像サイズ | 画像サイズが L になっていません。 |
| ライブビュー | ライブビューが止まり切っていませんでした。 |
| ライブビューが止まっていた（`live_view_off`、#426 の借りる撮影だけ） | カメラのライブビューが止まっていたため、撮影しませんでした。［撮り直す］で映像に戻してから、もう一度［撮影］を押してください。 |
| 10 秒準備中 | 本体が 10 秒たっても準備中のままでした。 |
| ピント | ピントが合っていないと本体が答えました。 |
| 本体の確認 | 登録済みのカメラとして確かめられませんでした。 |
| 通信 | 本体と通信できませんでした。 |
| 接続の終了 | 点検の後の接続の終了を確かめられませんでした。 |
| 期限・停止 | 制限時間または停止の要求で点検を終えられませんでした。 |

- 記録先の断り（`RecordingMedia`）の本体は、これまでどおり `RecordingDestination` の理由の行が言うので、その本体には `refusalLeft`・`refusalRight` を足さない。もう 1 台が別の理由で断られていれば、その行を足す
- 撮影の直前の再確認（`steps.prepare`）で断られた時も同じ行を足す。点検の結果は `VerifiedStillPair::recheck`・`recheck_refused` に残す（`CapturePair`・`CaptureOne` の引数は変えない）。点検が断られた時はそちらを先に使う
- 足さない時: シャッターを送った・送った疑いがある（`shutter_dispatched`・`shutter_uncertain`）、撮影が終わっている（`complete`・`published`）、理由が上の 2 つ以外、点検を開く所で例外になった（`preflight_checked` が偽。期限・停止・通信の区別がつかない）。種類が付かない断りも足さない。「点検していません」という行は足さない
- 型の規則は他の文と同じ（512 バイトまで・別名なし・`\` と `//` なし・時刻の形なし・行は 16 行まで）。止めた結果の行は理由 2・断り 2・`holdNotice` 数行で 16 行に届かないので、足して落とす行は無い。上限に満ちている時は足さない（既存の行を落とさない）
- 既知の食い違い（※要確認・直していない）: カメラが M モードでない、または ISO が自動の時、撮影の設定を読む所の例外が「通信」と分類され、行は「本体と通信できませんでした。」になる。開発用の画面も同じ文を出す。直すには分類か文の追加が要る

- `CapturePair` の撮影の結果: 校正の印の行（`calibrationMark`）が付くと 15 行。設定の警告の行（`settingsWarning`）は、撮影を終える時（`FinishCapture`）に、行が 16 行に満たない時だけ最後に 1 行足す（満ちていれば足さず、ほかの行は落とさない）ので、最も多い時は 16 行で、上限を超えない。
- 校正の流れの合成（決めた後の合成と、期限か止めだけが立った図面の組の合成）の結果: `settingsWarning`・`settingsUnapproved` は付かない（校正の撮影の結果は `FinishCapture` で捨て、失敗した撮影の行からも `settingsWarning`・`settingsUnapproved` を除く）。校正の 2 行（`calibrationMark`・`calibration`）が付くと 16 行。流れの見込んだ改訂と別の改訂で作られた時は、`calibrationRevision` が 1 行付く（`calibration` の直後）ので、最も多い時は 17 行。上限で落ちるのは後ろに付く行（`registration` 以降）で、先頭の 5 行（`result`・`unconfirmed`・`calibrationMark`・`calibration`・`calibrationRevision`。後ろの 3 つは無い事がある）は落とさない。17 行の時は、後ろの行を 1 行落とす。

#### 結果の行 `settingsUnapproved`（#458）

両台の撮影で、シャッターを送った（送った疑いを含む）時に、撮影の前の確かめで読んだ設定が承認の記録と合っていなかった時だけ、1 行足す。承認は撮影を止める理由ではない。承認が合う時と合わない時で、カメラへ送る命令の並びは同じで、承認の記録は撮影の中で読むだけ（書かない・動かさない）。

- 文: 「警告　承認していない撮影の設定で撮りました。設置・校正の画面で設定を確かめ、よければ『この設定で承認』を押してください」
- 足すのは撮影を終える時（`FinishCapture`）。置き場は、上限で落とさない先頭の行（`result`・`unconfirmed`・`revision`・`calibrationMark`・`calibration`・`calibrationRevision`）の直後。この行も上限で落とさない種類に入る
- 行が 16 行に満ちている時は、落としてよい行（上の先頭の行と `holdNotice` 以外）の最後の 1 行を落として入れる。落としてよい行が無い時は足さない
- 合成・自動調整・出力・選び（`choices`）・`warnings`・`kind` は、承認が合う時と同じ。警告の符号は足さない（行だけ）
- 結果の画面で作り直した版にも、`calibrationMark` と同じく持ち越す（先頭の行の直後）
- 片台の撮影と校正の撮影には付けない。初めての撮影（承認の記録がまだ無い）も、合っていない側に数える
- `settingsWarning`（左右で違う設定の警告）は、承認の有無によらず、左右の設定が違い、シャッターを送った時に、行に空きがあれば最後に 1 行足す

※要確認: `unconfirmed`（「校正が正式ではありません」）と `calibrationMark`（「確かめていない校正で作った」）は、どちらも「未確認」の語を使う。言い方が重なって見えないかは、実機の前に文の表で見直す

#### 結果の行 `liveClosedCapture`（#426）

ライブを開いたまま撮る処理を組み込んだ Agent が、借りられずにライブを閉じてから撮り、シャッターを送った（送った疑いを含む）時に、1 行足す。警告だけで、合成・出力・選び（`choices`）は変わらない。

- 文: 「今回はライブを止めてから撮影しました。ピントが動いた可能性があります。写真を確かめ、ぼけていれば［撮り直す］を押し、映像が戻ってから AF を押して、もう一度［撮影］を押してください。」片台撮影と校正の撮影では、押す物の名前をそれぞれの画面に合わせる
- 置き場と上限の扱いは `settingsUnapproved` と同じ。上限で落とさない種類に入る
- 結果の画面で作り直した版にも持ち越す
- 校正の撮影では、成功でも失敗でも `calibration.rows` に足す
- 組み込んでいない Agent は、この行を出さない

#### 空きが足りない時の断りと、行 `captureRoomLow`（#469）

- 撮影の押下（両台撮影・片台撮影・校正の撮影）の前に、Agent は撮影の記録の置き場があるディスクの空きを読む。1 組を保存する間に要る量（256 MiB）に足りないと読めた時だけ、シャッターを送らずに断る。断りの `code` は `compositeNotReady` のままで、新しい符号は作らない。ほかに断る理由が 1 つも無い時にだけ当てる（順は一番最後）
- 理由の文は「PC の保存先の空きが足りないため、撮影できません。PC の空きを増やしてください。」。押す前から `capture.allowed` の理由としても出る。校正の撮影を押した時の断りの行は「PC の保存先の空きが足りないため、撮影しませんでした。シャッターは送っていません。PC の空きを増やしてから、校正の画面に戻って、もう一度撮影してください。」
- 空きが少ない時（1 組を 64 MiB で数えて、あと 100 組を下回った時）は、行の種類 `captureRoomLow` の 1 行を出して、撮影は続ける。文は「PC の保存先の空きが少なくなっています。あと約 N 組で保存できなくなります。PC の空きを増やしてください。」。空きが 1 組分に足りないと読めた時の行は「PC の保存先の空きが足りなくなりました。このままでは次の撮影はできません。PC の空きを増やしてください。」（撮影の結果にも、撮影していない時の状態にも出る。保存できなかった撮影の結果にも足す）
- この行が出るのは、撮影が動いておらず結果も出していない時の状態と、両台撮影・片台撮影の結果。校正で決めた後の合成の結果と、作り直した版には出さない（作り直した版へ引き継ぐ行ではない）。空き不足の理由で既に断っている時は、状態に重ねて出さない
- 空きを読めない時は、何も出さず、撮影も止めない
- 行は一覧の最後に足す。行が 16 行（`kWpdAgentV3MaxRows`）に達していれば足さない
- 行の種類は開いた集合なので、古い画面もそのまま 1 行として出す

#### `record`

確認記録の元。符号と数だけで、欄の名前は Agent の撮影の係を書く時に確定する（※案）。

`decision`（`none`・`accepted`・`acceptedWithWarnings`）・`gate`・`tolerance`・`lastResort`（符号か空）・`photoCorrection`・`pastDeadline`・`overLine`。

- `gate`（`{maxPx, linePx}`）と `tolerance`（`{px, source}`）は、合成を作った時だけあり、合成の無い結果では `null`（無い合成の数に読めないようにする）。合成では `linePx` と `tolerance.px` は数で、`maxPx` は数か `null`。`maxPx` が `null` なのは、ゲートが最大を測れなかった時で、その時だけ `warnings` に `seam-unmeasurable` か `gate-not-run` が入り、`overLine` は偽で `seam-displacement` は出ない（見本 `state-capture-composite-unmeasured`）。測れなくても `kind` は `composite` のままで、警告と 2 つの選び（`retake`・`output`）が出る。出力は止めない
- 警告の線と記録の線は別の物: `seam-displacement` は `maxPx` が `tolerance.px`（許容）を超えた時、`overLine` は `maxPx` が `linePx`（ゲート自身の線）を超えた時に真。許容を選ぶまでは 2 つの数は同じ
- `photoCorrection`: 写真からの位置の直しの判定の符号を、記録と同じ綴りでそのまま出す（12 個。`index.json` の `photoCorrectionCodes`）。直さなかった時に、どの条件が欠けたかを画面と記録で言うため。直した・直さなかった理由は、`rows` の `registration` の行の 1 つが言う。合成の無い結果は `not-given`（※要確認: 記録の符号表の「位置を渡されない」と同じ綴りを、判定をしなかった結果に使う）

| 符号 | 意味 |
| --- | --- |
| `corrected` | 写真から位置を直した（`placement.source` は `after-capture`） |
| `not-given` | 位置を渡されなかった（直しの判定をしなかった） |
| `kept-not-enabled` | 条件が直しを有効にしていない |
| `kept-by-hand` | 手で直した位置なので直さなかった（`placement.source` は `manual`） |
| `kept-estimate-not-verified` | 推定が確かでない |
| `kept-beyond-range` | 推定が範囲の外 |
| `kept-difference-within-band` | 位置と推定の差が、条件の最小の差以内 |
| `kept-gate-within-line` | 継ぎ目のずれが線の内で、直す必要が無い |
| `kept-gate-unmeasured` | ゲートが最大を測れなかった |
| `kept-time-budget` | 時間の予算が作り直しを許さない |
| `kept-remade-unmeasured` | 作り直した合成の最大を測れなかった |
| `kept-no-improvement` | 作り直した合成が良くならなかった |

### `placement`

`{source, serial}`。`source` は `none`（条件をまだ読んでいない）・`fixed-condition`（条件に書いてある位置）・`manual`（手の刻みを使った位置）・`after-capture`（撮影の写真から直した位置）・`auto-start`（ライブを始めた時に映像から合わせた位置）・`auto-button`（［自動調整］で映像から合わせた位置）の 6 つ。値は後ろに足し、前の 4 つの順は変えない。綴りは確認記録の報告の位置の出どころと同じ。`serial` は v2 と同じ数え方。Agent は、自分の位置の出どころを 6 つのどれかで必ず言う（言えない出どころを `none`・`serial` 0 にしない。そうすると画面の絵の `serial` と食い違い、撮影が `seenSerialChanged` で断られ続ける）。

- 映像から位置が決まって描けると、`source` は `auto-start` か `auto-button` になり、`serial` は 1 進む（上の「自動調整」）

- 写真から位置を直す（撮影の中で、直す条件がそろった時だけ）と、`source` は `after-capture` になり、`serial` は焼き直しが通ってから 1 進む。直す前は `CapturePair` を `compositeNotReady` で断る
- 写真から直した位置が P に入った時も、手以外の出来事として数える（#453・M-5。V2 の文書の `seenSerial` の規則と同じ。映像からの推定が P を替えた時と同じ扱い）。それより前の絵を見て押した矢印は、量を足さず `serial` も変えず、`PressAccepted` で受けて `handNotice` で言う（文は「画面の映像が古い間に押されたので、動かしませんでした。もう一度押してください」。新しい文は無い）。撮影の後のライブで、画面がまだ直す前の絵を出している短い間に押した矢印は何もせず、押し直せば効く。手の押下が戻った道（`ReturnToAutomatic` の戻り先が `after-capture`）は数えない。位置の計算・写真から直す条件・戻り先は変えない
- 手で直した位置（`manual`）は、撮影が変えない。写真からの直しもしない（`record.photoCorrection` は `kept-by-hand`）
- `ReturnToAutomatic` が許されるのは、`source` が `manual` で、ライブが動いていて、撮影の途中でない時だけ。戻った後の位置の出どころは、最初の手の刻みの前の位置（`fixed-condition`・`auto-start`・`auto-button`・`after-capture` のどれか）。［自動調整］で手の位置が置き換わった後は、手の位置が無いので `noManualPosition`
- `ReturnToAutomatic` を受けた後の結果（戻す・手で直した位置が無い・描き終わるまで待つ・手の確かめの途中・古い絵への押下など）は、`PressAccepted` の後に `composite.rows` の `handNotice` で言う。文は開発用の画面の「自動に戻す」と同じ関数が作る。映像からの推定を持つ Agent は、開発用の画面と同じく「自動調整」の名を出す形の文を、推定を持たない Agent（段 2 の組み立て）は出さない形の文を使う。戻した位置が描かれると `placementNote` の行（v2 の文書の行の表）が戻したことを言う。次の撮影は、この戻した位置で JPEG を作る

### `holds`・`holdsReadable`

`holds[]` は撮影を止めている記録。Agent が持ち、WPF は写すだけで、止めを立てる事も解く事もしない。

| 欄 | 中身 |
| --- | --- |
| `alias` | 止めの台。台に結ばない止め（下の「全部の台の止め」）は `null` |
| `kind` | `powerCycle`（電源の入れ直し待ち）・`cardCheck`（カードの確かめ待ち）・`recordsMissing`（止めの記録の置き場が無い）・`registrationChanged`（カメラを登録し直した後に前の止めが残っている）・`unknownRecord`（知らない記録がある。※案名） |
| `cause` | 台の止めの細かい理由: `inFlight`・`importIncomplete`・`shutterUncertain`・`objectAfterFailure`・`objectAtPreflight`・`cardImage`・`recordUnreadable`。全部の台の止め（`alias` が `null`）は `null`（`kind` が理由を言う）。細かい理由を出せるのは、その撮影を見ていた Agent だけ。開き直した後は `inFlight` のまま出し、文は「前の撮影が終わったか確かめられません」の形にする。止めの記録の中身が読めない時は `recordUnreadable`（その止めは解ける） |
| `holdSerial` | 1〜2 の 31 乗 − 1 の整数。Agent がその起動の中で乱数で付ける意味を持たない札。読めない止め・ファイルが無い止めにも付く。同じ `holds[]` の中で重ならない |
| `rows`・`resultRows` | 準備の画面の行と、結果の画面の行。結果の画面の行は、押すボタンを「準備の画面の『…』」と名指す |
| `action` | ボタンの文 |
| `confirm` | 確かめの小窓 `{text, accept, cancel}`。`accept`・`cancel` は小窓のボタンの文（例: 「入れ直した」「まだ」） |

- 並び: 全部の台の止め（`alias` が `null`）を先に、続けて台の止めを `cameras` の順・同じ台の中では `powerCycle`、`cardCheck` の順。同じ台に両方が立つ事がある（見本 `state-hold-same-camera`）。ボタンは 1 行に 1 つで、押すとその行の止めだけを解く
- **全部の台の止め**: `recordsMissing`・`registrationChanged`・`unknownRecord` は、台ごとに並べず `alias` が `null` の 1 件で出す。同時に 1 件まで（優先は `recordsMissing`、`registrationChanged`、`unknownRecord` の順。※仮）。`recordsMissing`・`registrationChanged` の時は台の止めを並べない（押下 1 回で全部が動く）。`unknownRecord` の時は台の止めも並べる（この押下は台の止めを動かさない）
- **解く押下は 1 つ**: 止めの種類で押下を分けない。`ReleaseCameraHold` を、止めの行の `holdSerial` で押す。`unknownRecord` の行で押した時、Agent は知らない物を脇へ移す（消さない）。WPF は止めの種類で押下を選ぶ判断を持たない
- **読めない時**: 止めの置き場が読めない・列挙できない・reparse がある時は `holdsReadable` が偽で、`holds` は空、`CapturePair` は `holdRecordUnreadable` で断り、`ReleaseCameraHold` は許さない（アプリでは解けない）。撮影の途中でない時に `holds` が 1 つでもあれば、`CapturePair` は `cameraHold` で断る（撮影の途中は `captureRunning` が先）。撮影の途中は、その撮影の先書きの印を `holds` に出さない（終わった時に残っていれば止めとして出る）
- 解けるのはライブが動いていず、撮影の途中でない時だけ。準備へ戻る道では解けない
- 文は、見本のとおり C++ が作る。WPF は書き換えない
- **Agent が自分で片付ける止め（#466、2026-12-21 の所有者の指示。2026-12-28 に承認。実機は※未検証）**: 撮影の先書きの印（`powerCycle`）を、Agent は撮影の終わりに片付けた記録の置き場へ移す（消さない）。移すのは、その台の原画像を確かめ、知らせを最後まで読み終えた時（今まで）に加えて、次の 2 つの時。決まりの文は ADR-0039 決定 6 の追記と `AGENTS.md` の ADR-0050 の項の (a)
  - (a) その撮影で、その台に答えを変える命令（知らせの読み `0x90C7`・シャッター・画像の情報の読み・画像の読み）を 1 つも transport に渡していない時。撮影が例外で終わった時と、撮影の後に記録が食い違った時も、渡していない台の印だけを移す（`RunHeldPairCapture` の結果は `unsent_marks_released`）。渡したかもしれない台の印は残す
  - (b) シャッターは受け付けられ、知らせを読めていて、写真（`0xC101`）・カード（`0x4002`）・完了（`0xC102`／`0x400D`）の知らせのどれも無く、本体がピントが合わない（`0xA002`）と答えた時か、写真の知らせを待つ 15 秒と続く 5 秒の見届けが静かだった時（静かな失敗）
  - 静かな失敗だけの条件（Agent のメモリだけで覚える。起動し直すと忘れ、登録が変わると消す）: 同じ台の 2 回目の静かな失敗は移さない（`cause` は `inFlight`）。数えは、その台の原画像を取り込んで確かめた時と、人が電源を入れ直して準備の画面でその台の止めを解いた時に 0 に戻る。静かな失敗で移した台の後の点検で完了の知らせを読んだ時は、遅れた写真とみなして移さない（`cause` は `objectAtPreflight`）。ピントが合わない答えは数えない
  - 点検で台帳が断った知らせの束は、番号が全部閉じた一覧（`0xC102`・`0x400D`・`0x4006`・`0xC104`・`0x4004`・`0x4008`・`0xC10C`）に入る時だけ読み終えたとする。一覧に無い番号は止めのままで、Agent のログの行 `capture_pair stage=hold outcome=kept reason=notification_unread` に `notice_code=0x....` を足す
  - 撮影の止めの終わりは、Agent のログに `capture_pair stage=hold` で始まる 1 行で書く。移した時は `outcome=released` と `reason`（`nothing_sent`・`out_of_focus`・`no_photograph_notice`）、残した時は `outcome=kept` と `reason`（`shutter_uncertain`・`import_incomplete`・`object_after_failure`・`object_at_preflight`・`card_image`・`late_notice_after_silent_failure`・`repeated_silent_failure`・`notification_unread`・`no_original_unexplained`、中身が例外の時は `core_exception`）。`no_original_unexplained` は、シャッターは受け付けたが原画像が無く、写真が無いとも確かめられていない時の語で、以前の `records` を言い換えた物。完了して今までどおり移した撮影は書かない
  - シャッターを渡した本体の原画像を保存できなかった時は、その本体ごとに `capture_pair stage=original_detail camera=<別名>` の 1 行で、取り込みがどの段で止まったか（`step`）、直後の準備の問い合わせの答え（`ready` と `mtp`）、失敗の後の観測の終わり方（`observation`）と完了待ち（`completion_wait`）を書き、続く `stage=original_notices` の 1 行で、読んだ知らせの番号と数を書く。値は固定の語・別名・応答の番号・数だけで、識別子・パス・ハンドル・例外の文は書かない。観測を足しただけで、カメラへ送る物と止めの判定は変わらない
  - 借りる撮影（#426）は、`capture_pair stage=live_hold`（担当の待ち）、`stage=live_loan`（借りたか、`way=borrowed` か `way=closed_fallback` か、替えた `reason`）、`stage=live_close_after`（撮影の後の終わり）の行を書く。待ちに入る前のライブの状態（`0xD1A2`）の読み取りを本体が断った時は、カメラの行に `live_loan_status_rejected=1` を書く（この時は借りずに、閉じて撮る。この行は Agent のログにだけ出て、診断の記録のファイルには残らない）。値は固定の語・別名・応答の番号・数だけ。どちらで撮ったかは、撮影の記録には書かない
  - 診断の行のファイルは、書いている間も、ほかのプロセスが読むだけなら開ける（書き込み・追記・削除・移動では開けない）。読む側は書き込みの共有を付けて開く
  - 静かな失敗の覚えで印を残した台があり、残る止めがそれだけの時は、結果の行が台ごとに起きた事と止めを解く手順を言うので、止めの知らせの行（`holdNotice`）は足さない
  - 開発用プレビューは (a) と、例外で終わった時の移しをしない（今までの動きのまま）
- **診断の行のファイル（#466。2026-12-28 に承認。実機は※未検証）**: Agent は、標準エラーに出す行と同じ行のうち、決まった形で行の頭が許した一覧にある物だけを、撮影の記録の根の直下の `diagnostics` に `diag-<数字>-<数字>.log` の名で書く（`agent_records.hpp` の「Diagnostic lines」、`agent_diagnostics.cpp`）。根は作らない。1 ファイル 256 KiB・256 個まで。そろったら新しいファイルを作らず、行を捨てて数える。消さない・上書きしない・動かさない。ファイルは時刻を含むので手元の PC に留め、Issue・commit・文書に貼らない。撮影用アプリが起動した Agent だけが書く
  - 映像からの自動調整の行（#467。実機は※未検証）。値は固定の語だけで、数・別名・パス・識別子は書かない。ライブの記録の係（`LiveRegistrationRuntime`）が書き、手の係の行（開発用の画面と並べて照らす行）には足さない
    - `live_estimate_refused reasons=<語>[,<語>…] source=<語>`: 推定が位置を決められなかった時。`reasons` は理由の語を 1〜8 個、コンマでつないだ形（この鍵だけ許す）
    - `live_estimate_placed ask=<start|condition-changed|button> source=<auto-start|auto-button|…>`: 推定の位置が P に入った時
    - `live_estimate_press result=<accepted|busy|disabled|capturing>`: ［自動調整］の押下をランタイムが受けた時の答え。古い絵への押下（`stale`）と、手の係の段で断った押下（手で動かしている途中・写真から直した位置を描いている途中）は、ランタイムに届かないのでこの行に出ない
    - `live_estimate_dropped reason=capture`: 撮影の頭に、まだ位置になっていない推定を捨てた時
  - 撮影の前の推定が「位置を決められなかった」で終わっていた時、撮影の後の状態の文と、ペアの撮影の結果の行（`handNotice`）が「撮影の前の自動調整は、映像から位置を決められませんでした（理由: …）」と言う。結果の行は撮り直した版にも引き継ぐ。`uncalibrated-review.json` の形は変えない。撮影用アプリの結果の画面には［自動調整］が無いので、結果の位置の文（`RegistrationStatusLines`）は、写真の推定が範囲の外で位置が条件の位置のままの時、先にワンボタン校正をやり直すと言い、［自動調整］は［撮り直す］で映像に戻ってから押すと言う
  - ［自動調整］が実行中に押された時（`busy`）は、手の係の知らせの行に「自動調整は実行中です。終わるまで待ってから撮影してください」を出す。撮影は止めない。推定が終わるか、ライブが止まると消える

### `settings`

`{status, settingsSerial, rows, action, confirm}`。

- `status`: `unread`（まだ読んでいない。`settingsSerial` は 0）・`notApproved`・`approved`・`mismatch`（2 台で違う）
- `settingsSerial`: 読むたびに Agent が付ける 1〜2 の 31 乗 − 1 の乱数の札（意味を持たない。数え上げにしない）。Agent を起動し直した後の読みと重ならないようにするためで、画面で見ていない値を承認しないための札になる。`unread` の時だけ 0
- `action`・`confirm`: 承認のボタンの文（「この設定で承認」）と確かめの小窓 `{text, accept, cancel}`。`status` に関わらず固定の文
- 設定は、人が撮影を押した時の、撮らない前の確かめの中で、Agent が自分で読む。ここだけで読み、`CapturePair` の押下では断らない。2 台で違う時（左右の決まりに合わない時）は、その撮影を前の確かめで止め（シャッター 0）、結果は `cameraSide` が `notSent`・`choices` が `retake`、読んだ値は `settings.rows` に出す（見本 `state-capture-stopped-settings-mismatch`）。止めた後、ライブは止まっている
- 承認が無い時・承認と違う時は、撮影を止めない（#458）。撮って、結果に `settingsUnapproved` の行を足す（上の「結果の行 `settingsUnapproved`」）。登録が変わった時と、設定の書き込みの確かめが済んでいない時だけは、今までどおり止める（理由 `RegistrationOrWriteHold`。行は `result` と `settings`「設定の書き込みの確かめが済んでいません。［設置・校正］を開いて設定の確かめを済ませてから、もう一度［撮影］を押してください」。#466 の文で、2026-12-28 に所有者が承認した。`state` の押下の表の理由 `settingsWriteHold` の文は変わらない。見本 `state-capture-stopped-settings` は、書き込みの確かめが済んでいなくて止まった場面）
- カメラの設定の書き込み（`CameraSettings` の `confirmWrite`）を受けた時は、読んだ設定を忘れる（`status` は `unread` に戻る）。次の撮影で読み直す
- `ApproveCaptureSettings` を受けるのは、撮影の途中でなく、`status` が `notApproved` の時（ライブが動いているかは問わない）。承認は登録の印に結ぶ。登録し直すと、承認は使えなくなる
- 承認の期限は決めていない。欄も足さない。期限が切れたら `notApproved` に戻し、文で言う（版を改めずに済む）

### `level[].photoTilt`

水準器の各行に、写真から測った傾きの印を足す: `{state, figure, old, text}`。`state` は `parallel`・`tilted`・`beyond`・`none`・`refused`、`figure` は `dot`・`none`・矢印 8 方向（`arrowUp`・`arrowUpRight`…）、`old` は古くなったか、`text` は C++ の 2 行（`none` の時は空）。

- `figure` の矢印は、レンズが傾いている側をそのカメラの映像の上下左右で指す（`arrowUp` は映像の上）。向きは C++ が決め、WPF は角度を計算せず、形を描くだけ
- `old` は、写真を撮った後に、本体が水平に近いと言った時だけ真（`AGENTS.md` の水準器の項）。経過の長さでは付けない。付いた `old` は次の測りまで残る（カメラを下に戻して本体が値を出さなくなっても消えない）
- 2 行目は、時刻を文にも欄にも入れず、経過で言う。形は `<N> 分前の写真で測りました`（N は 1〜59）、`1 分以内の写真で測りました`、`1 時間より前の写真で測りました`。測った後に撮影があれば `（その後 <M> 回撮影しました）` を続ける。経過は state を作るたびに C++ が作り直す。文の禁止の型（時刻 `\d{1,2}:\d{2}` を拒む）に例外は足さない
- `photoTilt` に値を出すのは、`AGENTS.md` の水準器の項（#342・#440）を、写真から測った傾きを撮影用アプリに出す形に改める変更が入った後だけ。それまで Agent は、どの行も `state` を `none` で出す（見本には値のある行がある）
- 値を出す Agent は、2 台での撮影が完了して原画像が保存された後に、その 2 枚から 1 組につき 1 回だけ測る。測るのは開発用プレビューと同じ部品で、撮影してよいかの判定・保留・合成・位置・設定には値を渡さない。校正の撮影と 1 台だけの撮影では測らない（Agent には 2 台の撮影しか無い）。測っている途中で前の値が無い行と、一度も測っていない行は `none`、測れなかった行（校正の設定が無い組を含む）は `refused` と文
- `none` の行は取り決めで文が空なので、画面は固定の文を自分で出す（開発用プレビューの窓の「まだ測っていません」とは別の文。取り決めは変えない）

## 文の決まり

v1・v2 の文の禁止の型を、v3 の全部の文の欄に当てる。文の欄は、`rows`・`resultRows`・`action`・`confirm` の 3 つの文・`warnings[].text`・`photoTilt.text`・`presses[].reason`・`capture.allowed.reason`・`pressRefusals[].text`・`level[].position`・`level[].text`・`stepPosition` の文・`settings.rows`・`settings.action`・`settings.confirm`。時刻・日付・パス・識別子・`serial` の字・32 桁以上の 16 進の連なりを文に入れない。止めの文は、台の名前（`CAM-B`）を入れてよい（ボタンの名前と同じ字にするため）。カメラの設定（任意）の文も、台の名前を入れてよい（開発用の画面の文をそのまま載せるため）。原寸で継ぎ目を見る（任意）の文（`title`・`help`・`summary`・`lines`・`labels`・`notices`・`seam.reason`・各 `crops[].label`）は、台の名前を入れない。校正（任意）の文（`calibration` の `entryRows[].text`・`rows[].text`・`choices[].label`・`choices[].reason`・`inForce.chip`・`inForce.rows[].text`・`suggest.rows[].text`、結果の行 `calibration`・`calibrationMark` の文）も、台の名前を入れない。合成の位置の言葉には、v2 のとおり alias を書かない。

構造の欄の例外は 2 つだけ。

- `result.runId`: 形は `run-<数字>-<数字>`。本物の数字は時刻を含む（作った時刻の数）ので、v2 の「時刻を含めない」の例外として構造の欄だけに置く。見本は時刻に見えない作り物（`run-111-1`）
- `result.images[].sha256`: 64 桁の 16 進。構造の欄だけで、文の欄に入れない

`runId` と `sha256` は、WPF がログにも技術情報の窓にも出さない。`holdSerial`・`settingsSerial` は意味を持たない乱数の札で、機器の識別子ではない。

## 要求の検査と拒否

v2 のとおり。拒否の符号は 21 個で、固定の文は `refusal-details.json`。`WpdDualProtocolRequired` の文だけが v3 の文になる。`PressNotAllowed` の `code`（上）が唯一の例外。

## client の検証

client は応答を受けたら、封筒と `payload` の項目の過不足に加えて、次を確かめ、1 つでも合わなければ不正な応答として扱う。v2 の確かめ（`hello`・`state`・拒否の文）は、v3 の欄に読み替えて、そのまま行う。

1. `PressNotAllowed` は `code` を必ず持ち、その押下の `code` の表にある値。ほかの拒否は `detail` だけで、`code` を持たない。`detail` はその符号の決まった 1 文
2. `hello` の `pressRefusals` は、`code` の一覧の全部に 1 文ずつ、一覧と同じ順。文は文の決まりに従う
3. `capture.allowed` は `presses[]` の `CapturePair` の行と `allowed`・`reason` が同じ。`code` は許可の時だけ空で、断りの時は `CapturePair` の `code` の表にある値
4. 撮影の途中でない時、`holds` が 1 つでもあれば `CapturePair` は不可で `capture.allowed.code` は `cameraHold`。撮影の途中は `holds` が空で、`code` は `captureRunning`。`holdsReadable` が偽なら `holds` は空、`code` は `holdRecordUnreadable`、`ReleaseCameraHold` は不可
5. `holdSerial` は 1〜2,147,483,647 で、`holds[]` の中で重ならない。`alias` が `null` の行は全部の台の `kind` で `cause` が `null`、同時に 1 件まで。同じ `alias` と `kind` の行は 1 件まで。`recordsMissing`・`registrationChanged` の行がある時は、ほかの行が無い
6. `kind` が `composite` ⇔ `choices` に `output`。`warnings` が空でない ⇒ `kind` が `composite`。`warnings` の `code` は一覧にあり、同じ `code` が 2 度出ない。`calibrate` は `kind` が `originalsOnly` の時だけ。`retake` は必ず入る
7. `images`: 合成の画像は `kind` が `composite` の時だけ 1 つ。原画像の `cameraAlias` は `cameras` にあり、重ならない
8. `cameraSide` が `deadline` ⇔ `record.pastDeadline` が真。`kind` が `composite` でない結果では `gate`・`tolerance`・`seamColumn` が `null`、`composite` ではこの 3 つに値があり、`gate.linePx` と `tolerance.px` は数。`gate.maxPx` が `null` ⇔ `warnings` に `seam-unmeasurable` か `gate-not-run` がある（`null` の時、`overLine` は偽で `seam-displacement` は無い）。`maxPx` が数なら、`overLine` ⇔ `maxPx` が `linePx` を超えた、`seam-displacement` ⇔ `maxPx` が `tolerance.px` を超えた
9. `status` が `ended` ⇔ `result` が `null` でない
10. `placement.source` は 6 つのどれか。`none` なら `serial` は 0。`ReturnToAutomatic` が許されるのは `source` が `manual` で、ライブが動いていて、撮影の途中でない時だけ
11. `settings.status` が `unread` ⇔ `settingsSerial` が 0。それ以外は 1〜2,147,483,647。`seenSettingsSerial` の 0 は `InvalidFieldType`
12. `photoTilt.state` が `none` ⇒ `figure` も `none`、`text` は空。`old` が真 ⇒ `state` は `none` でない（`old` は付いたら次の測りまで残るので、`mark` との組は確かめない）
13. 撮影の途中は、`StopLive` 以外の押下は全部不可
14. `runId` は `run-<数字>-<数字>`。`sha256` は 64 桁の 16 進で、文の欄に現れない
15. `compositeFrame` の成功応答は `seamColumn` を必ず持つ。整数以外と、同じ画像の列の範囲から外れた値を拒む
16. `AutoAdjust` が許されるのは、ライブが動いていて、撮影の途中でない時だけ
17. `calibration`（任意）: 項目が 9 つ（`phase`・`flowSerial`・`entryRows`・`rows`・`busy`・`choices`・`outcome`・`inForce`・`suggest`）で、値が「校正」の節の表の範囲。同じ答えの中だけで決まる物を見る: `phase` と `choices`・`busy`・`outcome` が段ごとの組の表のとおり、`enabled` が偽 ⇔ `reason` が空でない（偽になれるのは `open`・`shootMat`・`shootDrawing`・`abort` だけ）、`safe` が真になれるのは `quit` だけ（`quit` が偽でも読み手は拒まない）、`outcome` があるのは `result`・`committing` の時だけ、`unverifiedKind` が `none` 以外 ⇔ `verdict` が `usableUnverified`、`images` の `part` が重ならない、`seamColumns` に値がある ⇔ `images` に `sample` がある、`verdict` が `unusable` でない時は `sample` がある、`runId` と `sha256` の形、`inForce` の `chip` が空でない ⇔ `mark` が `unchecked`・`lineNotMet`・`unknown`、`inForce.rows` は `chip` が空でない時だけ 1 行、`sequence` が `null` なら `mark` は `notCalibrated`、`suggest` が `null` でないのは `idle` の時だけ、行は 16 行まで、文は台の名前を書かず 512 バイトまで
18. `Recalibration`（任意）の答え: `PressAccepted` は送った `action` と番号をそのまま返す。`PressNotAllowed` の `code` は `CapturePair` の 7 つのどれか。`seenFlowSerial`・`seenOutcomeId` の 0 は `InvalidFieldType`（要求の側）
19. `afArea`（任意）: 項目が 2 つ（`mergedHint`・`cameras`）で、`cameras` は `hello` の `cameras` と同じ順・同じ数。1 台の項目が 9 つで、番号・大きさは「AF 枠の移動」の表の範囲（画像が無い時は 3 つとも 0）。`click.reason` は押せない時だけ空でなく、画像が無いカメラは押せない。枠は画像の中に収まり、画像が無いカメラは枠を持たない。文は文の決まりに従い、`mergedHint` は空でない
20. `MoveAfArea`（任意）の答え: `PressAccepted` は送った 6 つの欄（`cameraAlias`・`seenFrame`・`frameWidth`・`frameHeight`・`x`・`y`）をそのまま返す。`PressNotAllowed` の `code` は `AutoFocus` と同じ 4 つのどれか。数の範囲と画素が画像の中にある事は、要求の側で `InvalidFieldType`
21. `afAreaJoined`（任意）: 項目が 9 つ（`frameNumber`・`placementSerial`・`frameWidth`・`frameHeight`・`click`・`focus`・`line`・`requested`・`cameras`）で、`cameras` は `hello` の `cameras` と同じ順・同じ数（1〜8、`alias` の重複なし）。1 台の項目が 5 つ。番号・位置の番号・大きさは「つないだ映像の AF 枠」の表の範囲で、絵が無い時は 4 つとも 0。`click`・`focus` は `reason` が押せない時だけ空でなく、絵が無い時に `click` は押せない。`requested` と各カメラの `reported` は絵の中に収まり、絵が無い時は `null`。`focusMark` は `reported` が `null` の時は `null`。文は文の決まりに従う
22. `MoveAfAreaJoined`（任意）の答え: `PressAccepted` は送った 6 つの欄（`seenFrame`・`seenSerial`・`frameWidth`・`frameHeight`・`x`・`y`）をそのまま返す。`PressNotAllowed` の `code` は `AutoFocus` と同じ 4 つのどれか。数の範囲と画素が絵の中にある事は、要求の側で `InvalidFieldType`
23. `afAreaMarks`（任意）: 項目は `cameras` だけで、`hello` の `cameras` と同じ順・同じ数。1 台の項目が 3 つ（`alias`・`frameNumber`・`focusMark`）。`frameNumber` は 0〜2,147,483,647 で、0 ⇔ `focusMark` が `null`
24. `resultAdjust`（任意）: 項目が 8 つ（`runId`・`revision`・`available`・`status`・`adjustSerial`・`entered`・`rows`・`allowed`）で、「結果の画面の手直し」の「答えが守る事」の 6 つを満たす
25. `AdjustResult`（任意）の答え: `PressAccepted` は送った欄を同じ順でそのまま返す（`press`・`pressId` の後に、`step` は 5 つ、`reset`・`remake`・`keep` は 3 つ）。`PressNotAllowed` の `code` は `captureRunning`・`seenSerialChanged`・`compositeNotReady` のどれか
26. 結果の `revision`: 欄の組が「9 項目」「9 項目 + `oneCamera`」「9 項目 + `revision`」のどれか。`revision` は 2〜999 で、`kind` が `composite` の時だけ
27. `resultPreview`（任意、#446）: 項目が 6 つ（`runId`・`revision`・`previewSerial`・`status`・`rows`・`crop`）で、「結果の画面の手直しの下見」の「答えが守る事」の 7 つを満たす。加えて、`crop` の `slot` と `previewSerial` は依頼の値と同じ（違えば不正な答え）
28. `compositeOverlap`（任意、#454）: 項目が 7 つ（`frameNumber`・`placementSerial`・`width`・`height`・`seamColumn`・`first`・`end`）で、どれも整数か整数の配列。`frameNumber` は 1〜2,147,483,647、`placementSerial` は 0〜2,147,483,647、`width`・`height` は 1〜1024、`seamColumn < width`。`first`・`end` の長さは `height` で（数を確かめてから読む）、全行で `0 ≤ first ≤ seamColumn < end ≤ width`。断りとして受けるのは、共通の断り・`UnsupportedOperation`・`CompositeFrameUnavailable`・`CompositeFrameTooLarge` だけ
29. `resultOriginals`（任意、#458）: 項目が 5 つ（`offered`・`runId`・`originals`・`label`・`note`）。`offered` が偽なら `runId` が `null`、`originals` が空、`label` と `note` が空文字。真なら `runId` が `run-<数字>-<数字>`、`originals` が 1〜2 件（各要素は `cameraAlias`・`sha256`・`bytes` の 3 つだけで、`cameraAlias` は `hello` の `cameras` のどれかで重複なし、`sha256` は 64 桁の 16 進、`bytes` は 1〜2,147,483,647）、`label` と `note` が表示してよい文

押下の表が 11 個と違う `hello`（`AutoAdjust` を持たない 10 個の表など）と、断りの文の表が 17 個と違う `hello` は不正な応答で、client はその Agent を使わない（`state` の押下の表も同じ）。撮影用アプリと Agent は同じ出力に入れて配るので、版の違う組は作らない前提で、混ざった時は止まる側に倒す。

`calibration` と `state` は別の読みで、間に状態が変わりうる。次の照合は client の検証にしない（Agent の試験が見る）: `phase` と `capture` の `status` の対応、選びと `presses[]` の行の対応、案内の間の `capture.allowed`、止めの一覧、位置の結び付き、`flowSerial` が段ごとに 1 進む事、結果の行に「確かめていない校正で作った合成」が入る事（合成を作った時の印は、後の `state` では変わっている）。

ライブの動きは、client の検証に入れない。`ended` は次の `CapturePair` まで続き、その間に人が `StartLive` を押せば、失敗の結果のままライブが動く。本体の上限でライブが止まる事もある。読み手は「撮影の直後」を知らないので、結果の `cameraSide` と止めの有無からライブの動きを確かめない。「`complete` で止めが無ければ戻り、ほかは戻らない」は、Agent の試験が、撮影が終わった直後の `state` の移りで見る。見本の撮影後の `state` は、その直後の形。結果の画面の間のライブ（任意。#449）を持つ Agent が撮り終えた時に始めず 1 回を残す事、`DismissResult` で 1 回始める事、`liveHeld` の行の有無と残した 1 回の有無が合う事も、client の検証にしない（Agent の試験が見る）。

## 見本

`tests/fixtures/wpd-camera-agent-v3/`（JSON と README）。README と `index.json` が一覧。`state` は、起動直後・ライブ（設定を読む前・未承認・承認済み・手で直した位置・［自動調整］で合わせた位置）・撮影の 3 段階・結果（合成・警告つき・写真から直した撮影・手の位置のまま直さなかった撮影・合成ができた組に止めが立つ形・期限・原画像だけ・条件が無い・失敗・設定で止まった 2 種）・止め（電源・カード・2 台・同じ台の 2 種・記録の中身が読めない・記録の置き場が無い・登録し直し・知らない記録・読めない）。カメラの設定（任意）の見本は `camera-settings-*` で、`index.json` の別の節 `cameraSettings` が一覧（`cases` の数と固定の表は変えない）。原寸で継ぎ目を見る（任意）の見本は `seam-view-*` で、同じく別の節 `seamView` が一覧。校正（任意）の見本は `calibration-*` で、同じく別の節 `calibration` が一覧（84 組。`calibration` の答えの正常 29・不正 15、押下の受け 9・断り 29、読みの断り 2）。答えは `state` の外側を持たず、9 項目だけ。9 段・3 つの判定・5 つの印・9 つの `action`・7 つの断りの符号を全部含む。答えの中で決まる決まりを 1 つ破った答えの見本は、読み手が違反にする。`state` と突き合わせる決まりの見本は無い（Agent の試験が見る）。C++ と C# の codec の試験が同じ節を読む。見本は閉じた候補 `29cbd9d9` の v4 の見本から写した（写し方と写さなかった物は README）。AF 枠の移動（任意）の見本は `af-area-*` で、`index.json` の別の節 `afArea` が一覧（`cases` の数と固定の表は変えない。操作の答え 2・操作の断り 2・押下の受理 2・押下の断り 12。文は試験用の作り物）。つないだ映像の AF 枠（任意）の見本は `af-area-joined-*` で、別の節 `afAreaJoined` が一覧（29 組。操作の答え 4・操作の断り 2・押下の受理 3・押下の断り 20）。合焦の印（任意）の見本は `af-area-marks-*` で、別の節 `afAreaMarks` が一覧（5 組。答え 3・断り 2）。どちらも `cases` の数と固定の表は変えない。結果の画面の手直し（任意）の見本は `result-adjust-*` と状態の `state-capture-composite-revision` で、別の節 `resultAdjust` が一覧と表（`pressNotAllowedCodes`・`limits`）を持つ（`cases` の数と固定の表は変えない。文は試験用の作り物）。C++ と C# の codec の試験が同じ節を読む。結果の画面の手直しの下見（任意）の見本は `result-preview-*` で、別の節 `resultPreview` が一覧と表（`statuses`・`slots`・`limits`）を持つ（14 組。答え 9・断り 5。画像を持つ答えは 1 つで、画像は `frame.response.json` と同じ作り物の JPEG。`cases` の数と固定の表は変えない。文は `result_preview_text` の文）。C++ と C# の codec の試験が同じ節を読む。結果の画面の間のライブ（任意、#449）の見本は `dismiss-result-*` と状態の `state-capture-composite-live-held` で、別の節 `dismissResult` が一覧（`cases` の数と固定の表は変えない。読み書きの試験は `wpd_camera_agent_protocol_v3_contracts` と `agent_stage3_fixture_agreement_contracts`。実機は※未検証）。ライブの場所を言う行（#453）の見本は、状態の `state-live-starting`・`state-capture-drawing-swap`・`state-capture-composite-live-stopped` の 3 本で、別の節 `liveRows` が一覧と表（`rowKinds`・`limits`・`liveIdleSampleInCases`）を持つ（`cases` の数と固定の表は変えない。`liveIdle` の行の見本は `cases` の中の `state-initial` ほか 7 本。C++ の試験に加えて、C# の読み手と画面の試験も読む。2026-12-12 に流した）。つないだ映像の重なりの範囲（任意、#454）の見本は `composite-overlap*` で、別の節 `compositeOverlap` が一覧と表（`limits`・`refusals`）を持つ（16 本。受け入れ 1・断り 4・読み手が拒むべき答え 9・頼み 2。値は `composite-frame.response.json` の絵にそろえた作り物。`cases` の数と固定の表は変えない）。

## 決めていない所・※要確認

- `PressNotAllowed` に符号 `code` を持たせる形と、押下ごとの `code` の表（上）。v2 の「拒否の答えは `detail` だけ」から外れる
- `capture-deadline` の綴り、`record` の欄の名前と中身（`decision` の `accepted` は合格に読めるので、確認記録 v2 の欄と突き合わせる時に、出力した時に記録する種別と分かる名にする）。`photoCorrection` の符号は、写真からの直しの判定の符号（12 個）と同じ綴り。合成の無い結果に `not-given` を使う事は要確認
- `CapturePair` の断りの順、全部の台の止めの優先、全部の台の止めの `cause` を `null` にする事
- `StopLive` を撮影の途中で受ける形（まだ送っていないシャッターだけを止める頼み）
- 写真の傾きの `figure` の名前と、矢印の向きの定義、`refused` の時の文
- 承認の期限は決めていない。`settings` に期限の欄は無い
- 校正（任意）の文の言い回し（見本の文は案）。結果の行 `unconfirmed` と `calibrationMark` が、どちらも「未確認」の語を使う言い方
- `retake` の後にも図面の組を合成するか。閉じた候補の v4 の文書は `retake` を含め、開発用の窓の注は `use` と `quit` だけを名指しする（※未確認。Agent の票が芯の決めに従い、試験で見る）
- 校正の撮影の前の確かめ（撮影の設定・止め）で止まった時は、v3 の両台撮影と同じにライブが止まったままになる（人が `StartLive` を押す）。校正の設計の初めの案は「ライブはそのまま」だった
- `flowSerial`・`outcomeId` を乱数から始める事と、段ごとに 1 進む事。校正の押下の `pressId` を制御の表に入れる件数（65,536 件。※仮の値）
- `MoveAfArea`・`MoveAfAreaJoined` を押した時に画面の絵が古くなっていた時は、断らずに受けて何も送らず、文で言う（上の各節）。4 つの符号で足り、固定の表（17）は増やさない。`seenFrame` を Agent が比べない事（比べるのは大きさと、つないだ映像では位置の番号だけ）は今の実装の事実で、番号も比べるかは決めていない（※未定。開発用の窓のクリックも番号を比べず、一番新しい frame の header で位置を作る）
- `afAreaMarks` の C++ の検証（`CheckWpdAgentV3AfAreaMarks`）は、`frameNumber` が 1 以上で `focusMark` が `null` の答えを通す。C# の読み手は同じ答えを拒む。Agent が印を作る所（`ProductLiveAfAreaMarksOf`）はこの形を作らないので、今の Agent の答えは食い違わない。C++ の検証を C# にそろえるかは※未定（見本の README と `index.json` の文は C# の側の「0 ⇔ `null`」）
- `MoveAfAreaJoined` が登録 2 台の時だけ受ける事（上の「つないだ映像の AF 枠」）
- 結果の画面の手直し（任意）: 作り直しの間に Agent を閉じた時、閉じる処理が作り直しの係を待つ長さ（書き手は 180 秒を過ぎても止まらない）。`adjustSerial` が上限に届いた時の扱い。矢印の確かめに使う覆いの確かめを、ライブの物と分けて持つか。任意の部品の答えの「押せるか」を作り直しの間に偽にする所（※未実装・※未定）
- 結果の画面の手直しの下見（任意、#446）: 書いて組み立ては通った（2026-12-11）。下見の絵と作り直しの絵の一致の試験とカメラ用プログラム側の試験は結果待ち、窓の試験は未実行（※未検証）。実機では確かめていない（※要確認）。分かっている限り:
  - 下見は、画面が欄を閉じている時や、下見を読まない古い画面がつながっている時も、Agent が受けた矢印ごとに写真の読み込み（約 200 MB ※推定）と描画が走る。画面が読むかどうかを Agent は見ていない（#304 に送る）
  - 切り抜きの JPEG が 262,144 バイトを超えると、画質を下げて書き直さずに `failed`（`internal`）になる
  - 手直しの合計が 0 で根の位置が手で決めた物でない時は、下見と作り直しの絵が少し違う事がある（`PhotoCorrectionMayDifferText()` で言う）
  - 下見が出るまでの秒数と作り直しの秒数は実機で測っていない
  - 続けて押した矢印の待ちの上限 10（Agent と画面の両方）は所有者の決定の数で、実機で押して足りるかは見ていない
  - 見本の節の名前は `index.json` の `resultPreview`。`width`・`height` が JPEG の大きさと同じかを codec は検査しない（JPEG を開かないため）。Agent は描いた矩形の大きさを確かめてから JPEG にし、画面は JPEG を開いた大きさが `crops` と違えばその組を使わない
- 結果の画面の間のライブ（任意、#449）: 実装・組み立て・カメラなしの試験は済んだ（上の「結果の画面の間のライブ」の状態の行）。窓を開く試験（`--wpd-capture-screen`）は2026-12-11に1回流して `exit=0`・`PASS`（`hardwareOperations=0`）。実機は※未検証。片付けた後に映像が出るまでの秒数と、熱がどれだけ下がるかは測っていない。結果の行が 16 行ある時の `liveHeld` の扱い、撮影用アプリが同じ出力の Agent だけを起動する事、結果の画面の間にほかの頁の映像と水準器が止まって見えるかは※要確認
- 撮影の画面の Agent の終わりと閉じ方（任意の `readSendsEnded`、#451）: 実装済み。試験と実機の状態は上の「撮影の画面の Agent の終わりと閉じ方」の状態の行。USB を抜いた時に印が立つか、終了コード 10 の後の次の起動が終了コード 6 になるかは※要確認（上の「撮影の画面の Agent の終わりと閉じ方」の「分かっている限り・※要確認」）
- つないだ映像の重なりの範囲（任意の `compositeOverlap`、#454）: 書いた。組み立てと試験は※未検証。計画が変わった時に重なりを求めるのにかかる時間と、その間にライブの絵が遅れるかは測っていない。実機で帯が写っている範囲と合って見えるかは※未検証
- Ctrl+F の 2 台目を送る 1 秒（WPF の側）も※仮定の値で、実機で 1 台目の AF の答えから次の `state` までの時間を見て決め直す

## この schema に無い物

前の校正へ戻す押下（最初の版は無し。ADR-0048）、1 組の道（開発用プレビューに残る）、レンズの校正、条件の最初の 1 枚の作成、許容を選ぶ画面（校正は許容＝警告の線を動かさない）、4 台（2×2）の校正、撮影とAFの一体操作、設定の値そのものの受け渡し（設定の書き込みは任意の「カメラの設定」で、値は線に乗らない）、結果の画像そのものの受け渡し（例外は保存しない下見の切り抜きで、任意の `resultPreview` が 1 枚ずつ運ぶ）、撮影用アプリの設定ファイルの書き込み、映像からの推定に渡す値（数・位置・刻み・待ち時間）、Agent の寿命の残り時間とその予告（#451 では入れない）。写真から位置を直す事（撮影の中で、条件がそろった時だけ。`placement.source` の `after-capture`）と、ライブの映像から位置を合わせる事（上の「自動調整」。`auto-start`・`auto-button`）は、ここにある。
