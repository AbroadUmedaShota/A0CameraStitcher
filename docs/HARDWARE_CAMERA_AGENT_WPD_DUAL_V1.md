# WPD Dual Camera Agent v1 — 撮影用アプリの 2 台ライブ表示の取り決め

Status: 段 1 の取り決めと見本。codec（C++・C#）、Agent の session と dispatcher、撮影用アプリの段 1 の画面はこの取り決めで実装した。製品（撮影用アプリの WPD の道）は、段 2 を開く変更から v2（`HARDWARE_CAMERA_AGENT_WPD_DUAL_V2.md`）で話し、v1 の Agent の係と段 1 の画面は試験のために残る
Schema: `a0.camera-agent.wpd-dual.v1`（※案名。名前と marker は実装の票で変えてよい。変えたら見本も同時に直す）
Issue: #351（ADR-0050 の段 1）· 関連: ADR-0036 決定 2、`HARDWARE_CAMERA_AGENT_DUAL_BOUND_LIVE_VIEW_V1.md`

撮影用のアプリ（WPF）と、WPD で 2 台のカメラのライブを動かす新しい Camera Agent（C++、Nikon SDK を読み込まない）の間で、名前付きパイプに流す JSON の取り決め。読者は Agent と WPF の client を実装・保守する開発者で、`DualBoundLiveViewProtocolCodec` と同じ封筒の書き方を知っている前提で書く。

## 目的と範囲

この schema が運ぶのは次の 4 つだけ。

| 操作 | 向き | 用途 |
| --- | --- | --- |
| `hello` | WPF → Agent | 登録済みの alias の一覧と、受け付ける押下の表を知る |
| `state` | WPF → Agent | カメラごとの状態・frame の数と、押下ごとの許可を知る |
| `press` | WPF → Agent | ライブの開始・停止を頼む |
| `frame` | WPF → Agent | 1 台の最新の frame（JPEG）を受け取る |

- 操作の一覧はコードに固定する。足す時は schema の版を改め、見本も改める
- 押下は `StartLive` と `StopLive` の 2 つだけ。再開は「止めて閉じた後の `StartLive`」で、専用の押下は無い
- カメラの設定の読み書き、AF、撮影、合成、位置の調整、水準器は、この schema に無い
- 用途は WPF の状態表示、ライブの開始・停止、映像の表示だけ

## 封筒

要求は 6 項目で、どれも 1 回ずつ必須。余分な項目は拒否する（`DualBoundLiveViewProtocolCodec` と同じ書き方）。

| 項目 | 型 | 値 |
| --- | --- | --- |
| `schemaVersion` | string | `a0.camera-agent.wpd-dual.v1` |
| `simulation` | boolean | `false` だけ |
| `marker` | string | `WpdDual`（※案名） |
| `requestId` | string | 1〜128 文字。英数字と `.` `-` `_` |
| `operation` | string | 上の 4 つのどれか |
| `payload` | object | 操作ごとに決まった項目だけ。項目が無い操作は `{}` |

応答は 7 項目で、どれも 1 回ずつ必須。

| 項目 | 型 | 値 |
| --- | --- | --- |
| `schemaVersion`・`simulation`・`marker` | | 要求と同じ |
| `requestId` | string | 要求のものを返す。要求が読めない、または形が不正なら `"rejected"` |
| `success` | boolean | 成功なら `true` |
| `resultCode` | string | 操作ごとの成功の符号、または拒否の符号 |
| `payload` | object | 成功は操作ごとの項目。拒否は `{"detail": "<文>"}` |

- 拒否の `detail` は `resultCode` ごとに決まった英語の 1 文で、要求の中身（alias・id など）を写さない。長さは 256 バイト（UTF-8）まで
- 大きさの上限: 要求は 65,536 バイト（64 KiB）まで、応答は 1,048,576 バイト（1 MiB）まで。JSON の深さは 32 まで
- client は、応答の封筒と `payload` に、この文書に無い項目があれば不正な応答として扱う（欠けている場合も同じ）。`DualBoundLiveViewProtocolCodec` の client は余分な項目を読み飛ばすが、この schema は読み飛ばさない（パスや識別子の混入を見逃さないため）

## 値の形

| 名前 | 形 |
| --- | --- |
| alias | `CAM-` と英大文字 1 文字（`CAM-A`、`CAM-B`、…）。大文字小文字は区別する。`hello` が返した物と完全に一致する物だけを受ける |
| `pressId` | 32 文字の 16 進数（`0-9a-f`。大文字は不可）。すべて `0` は不可。押下ごとに新しく作る（WPF は新しい GUID を `N` 形式の小文字にして使う） |
| 文（`reason`・`failureText`） | UTF-8 で 512 バイトまで。制御文字（U+0000〜U+001F、U+007F）を含まない。パス・機器の識別子を含まない（下の「パスと識別子」） |
| 数 | 特に書いてなければ 0 以上 2,147,483,647 以下の整数 |

## 操作

### `hello`

押下の表と登録済みの alias を返す。カメラは開かない。

要求の `payload` は `{}`。

```json
{
  "schemaVersion": "a0.camera-agent.wpd-dual.v1",
  "simulation": false,
  "marker": "WpdDual",
  "requestId": "wd-0001",
  "operation": "hello",
  "payload": {}
}
```

成功（`AgentHello`）の `payload`:

```json
{
  "stage": 1,
  "cameras": ["CAM-A", "CAM-B"],
  "presses": ["StartLive", "StopLive"]
}
```

| 項目 | 内容 |
| --- | --- |
| `stage` | `1` だけ（この schema を実装した段） |
| `cameras` | 登録済みの alias。1〜8 個、重複なし。2 台に固定しない。以降の `state` と `frame` はこの一覧と完全に一致する alias だけを使う |
| `presses` | 受け付ける押下の表。`["StartLive", "StopLive"]` の順に固定 |

`cameras` は、本体を開かずに分かる登録の情報から作る（登録の地図を読むだけで作る。実機では未確認）。

### `state`

今の状態を返す。カメラは開かない。

要求の `payload` は `{}`。

成功（`AgentState`）の `payload`（ライブ中の見本）:

```json
{
  "cameras": [
    { "alias": "CAM-A", "state": "live", "frameCount": 12, "frameAgeMs": 40, "failureText": "" },
    { "alias": "CAM-B", "state": "live", "frameCount": 11, "frameAgeMs": 65, "failureText": "" }
  ],
  "presses": [
    { "press": "StartLive", "allowed": false, "reason": "ライブは動いています" },
    { "press": "StopLive", "allowed": true, "reason": "" }
  ]
}
```

| 項目 | 内容 |
| --- | --- |
| `cameras` | `hello` の `cameras` と同じ alias を同じ順に、1 台 1 件 |
| `cameras[].state` | `stopped`・`starting`・`live`・`stopping`・`failed` のどれか |
| `cameras[].frameCount` | そのカメラで復号に通った frame の数。ライブを始めるたびに 0 から数える |
| `cameras[].frameAgeMs` | 最後に復号に通った frame から経った ms。`frameCount` が 0 なら `null`、1 以上なら整数 |
| `cameras[].failureText` | `state` が `failed` の時だけ空でない文。それ以外は空文字 |
| `presses` | `hello` の `presses` と同じ押下を同じ順に、1 件ずつ |
| `presses[].allowed` | その押下を今受け付けるか。Agent が自分の状態から決める |
| `presses[].reason` | `allowed` が `false` の時だけ空でない文。`true` の時は空文字 |

WPF のボタンは、この `allowed` と自分の側の条件の両方が許した時だけ押せる。ただし Agent は、押下を受けた時にもう一度自分で判断する（下の「押下」）。

### `press`

ライブの開始・停止を頼む。

```json
{
  "schemaVersion": "a0.camera-agent.wpd-dual.v1",
  "simulation": false,
  "marker": "WpdDual",
  "requestId": "wd-0003",
  "operation": "press",
  "payload": {
    "press": "StartLive",
    "pressId": "11111111111111111111111111111111"
  }
}
```

成功（`PressAccepted`）の `payload` は要求の 2 項目をそのまま返す。

```json
{ "press": "StartLive", "pressId": "11111111111111111111111111111111" }
```

- `PressAccepted` は「受けて、開始（停止）の手順に入った」ことを表す。ライブが動いた（止まった）ことは表さない。結果は `state` で見る
- 応答が来るまでの時間は決めない。WPF の待ちの上限は client の票で決める（※要確認）。応答が来なくても、同じ押下を送り直さない。状態は `state` で見る

### `frame`

1 台の最新の frame を返す。

```json
{
  "schemaVersion": "a0.camera-agent.wpd-dual.v1",
  "simulation": false,
  "marker": "WpdDual",
  "requestId": "wd-0005",
  "operation": "frame",
  "payload": { "cameraAlias": "CAM-A" }
}
```

成功（`LiveFrame`）の `payload`:

```json
{
  "cameraAlias": "CAM-A",
  "frameNumber": 12,
  "width": 16,
  "height": 16,
  "frameBytes": 647,
  "frameBase64": "<base64>"
}
```

| 項目 | 内容 |
| --- | --- |
| `cameraAlias` | 要求と同じ |
| `frameNumber` | 復号に通った frame の通し番号（1 以上）。同じ frame を続けて頼むと同じ番号が返る |
| `width`・`height` | frame の画素の大きさ。どちらも 1 以上 1,024 以下 |
| `frameBytes` | base64 にする前の JPEG のバイト数。1 以上 262,144（256 KiB）以下 |
| `frameBase64` | JPEG を標準の base64（`=` の詰めあり、改行・空白なし）にした文字列 |

frame の約束:

- Agent が返すのは、自分の WIC の復号に通った frame の JPEG のバイトだけ。復号に失敗した frame は返さない
- 先頭 2 バイトが `FF D8`（SOI）、末尾 2 バイトが `FF D9`（EOI）
- `frameBytes` と base64 を戻した長さが一致する
- `width` と `height` は Agent が復号の結果から書く。v1 では、client は JPEG の中の寸法と照合しない（宣言の値の範囲だけを見る）
- client は、全画素を作る前に、alias・番号・寸法の範囲・長さ・SOI と EOI・base64 の形を確かめる。1 つでも合わなければ、その frame を使わずに映像を止める側に進む（`StopLive` を送る。自動で `StartLive` はしない）
- frame はメモリにだけ置く。ログ・ファイルに書かない。数えるのは件数だけ

frame がまだ無い（カメラが `live` でない、または最初の frame が来ていない）時は、`LiveViewFrameUnavailable` で拒否する。拒否でもライブは止まらない。

## 要求の検査と拒否

Agent は上から順に評価し、最初に当たった物で答える。

| 順 | 条件 | `resultCode` | 応答の `requestId` |
| --- | --- | --- | --- |
| 0 | 要求が 65,536 バイトを超える（中身は解析しない） | `RequestTooLarge` | `rejected` |
| 1 | JSON として読めない、object でない、深さが 32 を超える | `MalformedEnvelope` | `rejected` |
| 2 | 封筒の項目が足りない、または余分にある | `UnexpectedField` | 読めて形が正しければ要求のもの |
| 3 | 封筒の項目の型が違う（`payload` が object でない場合を含む） | `InvalidFieldType` | 同上 |
| 4 | `schemaVersion` が違う、`simulation` が `true`、`marker` が違う | `WpdDualProtocolRequired` | 同上 |
| 5 | `requestId` の形が不正 | `InvalidRequestId` | `rejected` |
| 6 | `operation` が 4 つのどれでもない（`payload` の中身は見ない） | `UnsupportedOperation` | 要求のもの |
| 7 | `payload` の項目が足りない、または余分にある（型の誤りは `InvalidFieldType`） | `UnexpectedField` | 要求のもの |
| 8 | `press` が表に無い | `UnknownPress` | 要求のもの |
| 8 | `pressId` の形が不正 | `InvalidPressId` | 要求のもの |
| 8 | `cameraAlias` が alias の形でない、または `hello` の一覧に無い（大文字小文字も区別する） | `UnknownCameraAlias` | 要求のもの |
| 9 | 同じ `pressId` を、この Agent がすでに受けている | `PressAlreadySeen` | 要求のもの |
| 9 | 受けた `pressId` を覚える表が満杯（1,024 件、※仮の値） | `PressIdTableFull` | 要求のもの |
| 9 | 押下が今の状態で許されない | `PressNotAllowed` | 要求のもの |
| 9 | frame が無い | `LiveViewFrameUnavailable` | 要求のもの |
| 9 | frame が 262,144 バイトを超える | `LiveViewFrameTooLarge` | 要求のもの |
| 10 | 想定外の例外 | `AgentFailure` | 要求のもの |

- 順 9 は、封筒と `payload` の形が全部正しい要求にだけ当てる。拒否した要求は状態を変えない。ただし `pressId` は、形が正しく新しい物なら、許された押下でも `PressNotAllowed` で拒否された押下でも、覚える（同じ要求を 2 回送って違う答えを返さないため）
- `AgentFailure` の `detail` に、例外の文・パス・スタックトレースを入れない

## 押下

- 押下の表は `StartLive` と `StopLive` の 2 つで、Agent のコードに固定する。ファイル・環境変数・引数・パイプの要求から受けない
- Agent は押下を受けた時に、自分の進行役の錠の中で、開発用の画面と同じ判断（`CanStartLive`・`CanStopLive`）をもう一度する。WPF のボタンが押せたことも、`state` の `allowed` が `true` だったことも根拠にしない。判断が許さなければ `PressNotAllowed`
- `pressId` は押下ごとに新しく作る。同じ `pressId` の 2 回目は、`requestId` が違っても `PressAlreadySeen` で拒否する。覚える範囲は Agent のプロセスの間で、Agent を作り直せば空になる
- 許される組み合わせ（段 1）:

| 押下 | 許される時 |
| --- | --- |
| `StartLive` | 全カメラが `stopped`（閉じている）で、開発用の画面と同じ `CanStartLive` の判断が許す |
| `StopLive` | どれかのカメラが `starting`・`live`・`failed` で、同じ `CanStopLive` の判断が許す |

- WPF は、答えが来ない押下を送り直さない。送り直したくなったら、`state` を読み、新しい `pressId` で人の操作としてやり直す

## 本体に触れる場面

- `hello`・`state`・`frame` は、カメラを開かず、カメラに何も送らない。`frame` が返すのは、worker がメモリに持っている復号済みの JPEG
- カメラの本体を開く処理（登録済みの機体の照合を含む）は、`StartLive` の押下を受けた処理の中だけで行う。Agent の起動・`hello`・`state` では行わない
- Agent は、起動しただけではライブを始めない。始めるのは `StartLive` だけで、Agent を作り直した後も自動では始めない

## パスと識別子

応答の中身は、alias・状態の符号・数・パスを含まない文・JPEG の base64 だけ。次を含めない。

- ファイルやフォルダの場所（`C:\` の形、`\\` で始まる形、`/Users/` などを含む）
- WPD の機体 ID（`\\?\usb#vid_…` の形）、シリアル、シリアルから作った digest（64 桁の 16 進数）
- PC 名・ユーザー名・年月日・時刻

見本はこれらを含まず、試験は応答の全種類にこれらの針が無いことを確かめる。

## 見本

`tests/fixtures/wpd-camera-agent-v1/` に置く。C++ の試験と C# の試験が同じ見本を読む（`tests/fixtures/rig-profile-v2/` と同じ置き方）。値はすべて作り物で、実機の値・識別子・日付を含まない。frame の JPEG は 16×16 の作り物（JFIF の 647 バイト）。

| ファイル | 内容 |
| --- | --- |
| `index.json` | 見本の一覧。限度の値、登録済みの alias、事例（頼み・答え・符号・前提） |
| `<operation>.request.json` | 成功する頼み。`hello`・`state`・`press-start`・`press-stop`・`frame` |
| `hello.response.json`・`state-idle.response.json`・`state-live.response.json`・`state-failed.response.json`・`press-start.response.json`・`press-stop.response.json`・`frame.response.json` | 成功の答え |
| `frame-unavailable.response.json` | frame が無い時の拒否の答え |
| `refuse-*.request.json`・`refuse-*.response.json` | 拒否される頼みと、その答え |

`index.json` の事例の項目:

| 項目 | 意味 |
| --- | --- |
| `kind` | `accept`（成功を期待）または `refuse`（拒否を期待） |
| `precondition` | Agent の側の前提。`idle`（閉じている）、`live`（2 台とも動いていて frame がある）、`failed`（1 台が失敗、もう 1 台は動いている）。符号の試験（codec の試験）は無視してよく、進行役を含めた試験が使う |
| `after` | 同じ Agent に、先にこの事例を流しておく（`refuse-press-reuse` が `press-start` の後で拒否される、のように使う） |
| `request` | 頼みのファイル。無い時は `requestSynthesis` で作る |
| `requestSynthesis` | `from` の頼みの末尾に空白（U+0020）を足して、全体を `padWithTrailingSpacesToTotalBytes` バイトにしたもの（64 KiB のファイルを置かないため） |
| `response`・`resultCode` | 期待する答えと、その `resultCode` |

拒否の見本:

| 事例 | 何を確かめるか | `resultCode` |
| --- | --- | --- |
| `refuse-unknown-operation` | 知らない操作 | `UnsupportedOperation` |
| `refuse-unknown-press` | 表に無い押下の符号 | `UnknownPress` |
| `refuse-unknown-field` | `payload` の余分な項目 | `UnexpectedField` |
| `refuse-too-large` | 上限を 1 バイト超える要求（上限ちょうどの `state-at-limit` は成功） | `RequestTooLarge` |
| `refuse-alias-case` | 大文字小文字だけ違う alias（`cam-a`） | `UnknownCameraAlias` |
| `refuse-alias-unregistered` | 形は正しいが登録されていない alias（`CAM-Z`） | `UnknownCameraAlias` |
| `refuse-press-reuse` | 同じ `pressId` の 2 回目 | `PressAlreadySeen` |
| `refuse-press-not-allowed` | 閉じている時の `StopLive` | `PressNotAllowed` |
| `refuse-wrong-marker` | 別の schema の marker | `WpdDualProtocolRequired` |

## 実機で確かめていない点

見本は codec（C++・C#）の試験で当てている。下の表は、表を書いた時の状態で、実機での確かめの結果はこの文書に記録しない（※要確認）。

| 点 | 状態 |
| --- | --- |
| `hello` の `cameras` を、本体を開かずに作れるか | ※要確認 |
| `PressAccepted` が返るまでの時間（`StartLive` は本体を開く処理を含む） | ※未測定。WPF の待ちの上限はそれを見て決める |
| `PressIdTableFull` の 1,024 件、`cameras` の 8 台、`failureText`・`reason` の 512 バイト | ※仮の値 |
| schema 名と marker（`WpdDual`） | ※案名 |
