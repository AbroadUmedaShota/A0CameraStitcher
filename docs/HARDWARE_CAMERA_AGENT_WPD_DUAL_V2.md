# WPD Dual Camera Agent v2 — 撮影用アプリの合成表示・手の位置調整・本体の水準器の取り決め（案）

Status: 撮影用アプリの WPD の道で、段 2 を開く変更から使う取り決め。見本、codec（C++・C#）、Agent の段 2 の係（session・dispatcher）、撮影用アプリの段 2 の画面は、この取り決めで実装した。段 2 を開く変更から、Agent の main は v2 の session と dispatcher で答え（`hello` の `stage` は 2）、撮影用アプリの製品の窓は段 2 の画面と v2 の Agent の起動を作る。それまでの main と窓は v1 のまま。実機での動きは※未検証。この文書は決まりを定めない（決まりは `AGENTS.md` と `docs/DECISIONS.md` の ADR-0050）
Schema: `a0.camera-agent.wpd-dual.v2`（※案名。名前と marker は実装の変更で変えてよい。変えたら見本も同時に直す）
Issue: #351（ADR-0050 の段 2）· 土台: `docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V1.md`

撮影用のアプリ（WPF）と、WPD で 2 台のカメラのライブを動かす Camera Agent（C++、Nikon SDK を読み込まない）の間で、名前付きパイプに流す JSON の取り決めの、段 2 の版。読者は Agent と WPF の client を実装・保守する開発者で、v1 の文書を読んである前提で書く。v1 と同じ所は繰り返さず、差だけを書く。

## v1 との関係

- v1 の文書・見本（`tests/fixtures/wpd-camera-agent-v1/`）・codec・Agent は変えない。v2 は新しい schema で、見本は `tests/fixtures/wpd-camera-agent-v2/` に置く
- 今の Agent（v1）は v2 を知らない。v2 の要求は、v1 の検査の順 4 で `WpdDualProtocolRequired`（v1 の封筒）で拒まれる。見本: `v1-codec-refuses-v2-hello.response.json`。v2 の Agent も、v1 の要求を同じ符号（v2 の封筒）で拒む
- どの版で話すかは組み立てで 1 つに決まる。v2 の client は、最初に v2 の `hello` を送る。v1 の封筒の `WpdDualProtocolRequired` が返るか、`stage` が 2 でなければ、版が合わないとして止まる。v1 で話し直さず、段 2 の頼み（`StepPosition`・`compositeFrame`）も送らない。Agent と WPF の結びは同じ変更で入るので、版が食い違うのは組み立ての誤りで、黙って下の版に落ちるより止まる方が安全
- 段 2 の Agent が `hello` で `stage` に `2` を返すのは、段 2 を開く変更が main に入った後だけ。その前の Agent は v2 を知らないままで、この schema は効かない

## 目的と範囲

この schema が運ぶのは次の 5 つ。

| 操作 | 向き | v1 からの差 |
| --- | --- | --- |
| `hello` | WPF → Agent | `stage` が 2。押下の表に `StepPosition` が増え、その引数の表（`stepPosition`）が付く |
| `state` | WPF → Agent | 合成の状態と帯の行（`composite`）、位置の出どころと通し番号（`placement`）、水準器の行（`level`）、動かせるカメラの位置の言葉（`stepPosition`）が増える |
| `press` | WPF → Agent | `StepPosition`（手で位置を動かす）が増える。押下ごとに `payload` の項目の組が決まる。`StepPosition` は、押した時に画面に出ていた絵の番号（`seenSerial`）を送る |
| `frame` | WPF → Agent | 変更なし（1 台の最新の frame） |
| `compositeFrame` | WPF → Agent | 新しい操作。つないだ映像（合成 C）の最新の 1 枚を受け取る |

- 操作の一覧と押下の表はコードに固定する。足す時は schema の版を改め、見本も改める
- 位置は、条件に書いてある位置と、手の刻みだけで決まる。ライブの映像から位置を推定して動かす操作、「自動で合わせる」「自動に戻す」は、この schema に無い
- 撮影、AF、校正、カメラの設定の読み書き、写真から測る傾きは、この schema に無い
- 画面に出す文（帯の行・理由・水準器の行・刻みの量・手の押下の結果）は C++ の側で作る。WPF は受けた文をそのまま出し、作り直さない（ADR-0050 決定 2）

## v1 との差の一覧

| 場所 | v1 | v2 |
| --- | --- | --- |
| `schemaVersion` | `a0.camera-agent.wpd-dual.v1` | `a0.camera-agent.wpd-dual.v2` |
| `hello.stage` | `1` | `2` |
| `hello.presses` | `StartLive`・`StopLive` | 末尾に `StepPosition` |
| `hello.stepPosition` | 無い | 動かせるカメラ・向きの表・刻みの表（量の文付き） |
| `state.presses` | 2 件 | 3 件（`StepPosition` が増える） |
| `state.composite`・`placement`・`level`・`stepPosition` | 無い | 増える。`placement` は `source` と `serial` だけで、向き・刻みごとの可否の表は持たない |
| `press` の `payload` | 常に `press`・`pressId` | `StepPosition` だけ、`cameraAlias`・`direction`・`size`・`seenSerial` が増える |
| `compositeFrame` | 無い | 増える。答えの符号は `CompositeFrame` |
| 拒否の `resultCode` | v1 の一覧 | `CompositeFrameUnavailable`・`CompositeFrameTooLarge`・`CameraNotMovable`・`UnknownDirection`・`UnknownStepSize` が増える。拒否の `payload` は v1 と同じく `detail` だけ |
| 限度 | v1 の限度 | 合成の絵は 262,144 バイト・1,024 px 四方まで。文は 512 バイト、帯の行は 16 行まで（下の「値の形」） |

## 封筒

v1 と同じ 6 項目（要求）・7 項目（応答）で、余分な項目と足りない項目を拒否する書き方も同じ。違いは `schemaVersion` が `a0.camera-agent.wpd-dual.v2` であることだけ。`marker` は `WpdDual` のまま（※案名）。

- `schemaVersion` が v2 でない要求（v1 の要求を含む）は、`marker` の誤りと同じく `WpdDualProtocolRequired` で拒む。拒否の `detail` は `the request is not the WPD dual v2 protocol for this host`
- 大きさの上限、JSON の深さ、`requestId` の形、拒否の `detail` の書き方（英語の 1 文・256 バイトまで・要求の中身を写さない）は v1 と同じ
- client は、応答の封筒と `payload` に、この文書に無い項目があれば不正な応答として扱う（欠けている場合も同じ）。v1 と同じで、知らない項目を読み飛ばさない

## 値の形

v1 の alias・`pressId`・数の形はそのまま使う。増える物:

| 名前 | 形 |
| --- | --- |
| `direction` | `left`・`right`・`up`・`down`・`rotateCcw`・`rotateCw` のどれか。この順に固定。大文字小文字を区別する |
| `size` | `fine`・`coarse`・`pixel` のどれか。この順に固定（`pixel` は #471 で後ろに足した最小の刻み）。大文字小文字を区別する |
| `seenSerial` | 0 から 2,147,483,647 までの整数（先頭に 0 を付けない・符号・小数・指数なし）。範囲の外と整数でない値は `InvalidFieldType`。codec が見るのは型と範囲だけで、今の `serial` との大小は Agent の手の係が見る（下の `press`） |
| `kind`（帯の行の種類） | 英字 1〜32 文字。列挙ではない。client は知らない `kind` の行も、受けた順にそのまま出す。同じ `kind` の行は 1 つだけ |
| `composite.status` | `unavailable`・`drawn`・`notBuilt` のどれか |
| `placement.source` | `none`・`fixed-condition`・`manual` のどれか（記録とライブのログの綴りと同じ） |
| `level[].mark` | `none`・`collecting`・`bodyUnverified` のどれか |
| `level[].position`・`stepPosition.cameras[].text`（`state`） | カメラの位置の言葉（「左側のカメラ」など）。空にできない・alias を書かない・512 バイトまで |
| 文 | v1 と同じ（UTF-8 で 512 バイトまで・制御文字なし・パスと識別子なし）。空にできない欄は下に書く。つないだ映像の表示に出す文（帯の行・水準器の行とその位置の言葉・刻みの量・動かす映像の位置の言葉・押下の理由）は、カメラの alias（`CAM-` と英字 1 文字。大文字小文字を区別しない）も書かない。位置の言葉（「右側の映像」など）で言い、言葉は Agent が条件の左右の並びから作る。カメラ個別の `failureText` は、そのカメラのタブに出る文なので alias を書いてよい |

## 操作

### `hello`

押下の表、手の位置調整の表、登録済みの alias を返す。カメラは開かない。要求の `payload` は `{}`。`hello` には Agent のプロセスが動いている間に変わらない物だけを入れる。条件で変わる言葉は入れない（2 回目の `hello` が 1 つでも違えば client は Agent を信用しない）。

成功（`AgentHello`）の `payload`:

```json
{
  "stage": 2,
  "cameras": ["CAM-A", "CAM-B"],
  "presses": ["StartLive", "StopLive", "StepPosition"],
  "stepPosition": {
    "cameras": ["CAM-B"],
    "directions": ["left", "right", "up", "down", "rotateCcw", "rotateCw"],
    "sizes": [
      { "size": "fine", "text": "4 px・0.05°" },
      { "size": "coarse", "text": "12 px・0.2°" },
      { "size": "pixel", "text": "1 px・0.05°" }
    ]
  }
}
```

| 項目 | 内容 |
| --- | --- |
| `stage` | `2` だけ |
| `cameras` | v1 と同じ。1〜8 個、重複なし。先頭は必ず基準のカメラ（位置を動かさない側。Agent の定数で決まる） |
| `presses` | `["StartLive", "StopLive", "StepPosition"]` の順に固定 |
| `stepPosition.cameras` | 動かせるカメラの alias。`cameras` から先頭を除いた物と同じ（順も同じ）。0〜7 個。client が頼みに入れる alias はこれ。画面に出す位置の言葉は条件で変わるので `hello` に置かず、`state` の `stepPosition.cameras` に置く |
| `stepPosition.directions` | 6 つの向きを上の順に |
| `stepPosition.sizes` | 刻みの表。`size` は `fine`・`coarse`・`pixel` の順、`text` はその刻みの量を表す文（空でない）。量は開発用の画面と同じ Agent の定数で、client は量を送らない。Agent が作る文は「細かい（4 px・0.05°）」「粗い（12 px・0.20°）」「最小（1 px・0.05°）」。表は 3 つで固定なので、表が 2 つだった版（#471 より前）の Agent と client を混ぜると `hello` で合わない。Agent と撮影用アプリは同じ版で入れる |

### `state`

今の状態を返す。カメラは開かない。要求の `payload` は `{}`。見本は `state-initial`・`state-idle`・`state-live`・`state-live-stepped`・`state-live-hand-refused`・`state-live-not-built`・`state-failed`。

`payload` は `cameras`・`presses`・`composite`・`placement`・`level`・`stepPosition` の 6 項目。

`cameras` は v1 と同じ。`presses` は `hello` の `presses` と同じ 3 件を同じ順に、`{press, allowed, reason}` で返す（`allowed` と `reason` の関係は v1 と同じ）。`StepPosition` の `allowed` は「今、手の位置調整を受けられる状態か」。`false` になるのは、ライブが動いていない・条件が無いか読めない・止まりかけの時だけで、`reason` にその理由を書く。範囲の端や、継ぎ目が重なりの外に出る場合は `false` にしない（押した後の結果として、帯の `handNotice` 行で言う）。

#### `composite`

```json
{
  "status": "drawn",
  "unconfirmed": true,
  "frameNumber": 7,
  "rows": [
    { "kind": "unconfirmed", "text": "未確認　正式の校正がまだ無いため、品質の保証には使えません" },
    { "kind": "position", "text": "位置: 校正の時のまま" },
    { "kind": "seamVideo", "text": "継ぎ目のずれ（映像）: この画面では測りません" },
    { "kind": "seamStill", "text": "継ぎ目の線 約 0.11 mm（1 px）: まだ撮影していません" }
  ]
}
```

| 項目 | 内容 |
| --- | --- |
| `status` | `unavailable`: つないだ映像を出せない（ライブが動いていない、片方の映像が止まっている、条件が無い・読めない、など）。`drawn`: 今の位置の絵がある（焼き直しを待つ間も `drawn`。絵の位置の古さは `placementSerial` で見る）。`notBuilt`: 今の位置では作れなかったので、直前に作れた絵のまま |
| `unconfirmed` | 常に `true`。v2 に「未確認」を外す道は無い（ADR-0050 (b)） |
| `frameNumber` | 今取れる最新の合成の通し番号。取れる絵が無ければ `0`（`status` が `unavailable` の時、かつその時だけ） |
| `rows` | 帯の行。1〜16 行。1 行目は常に `kind` が `unconfirmed` の行。行は `{kind, text}` の 2 項目で、`text` は空にできない |

行の約束:

- 段 2 で出る `kind` と、出る時:

| `kind` | 出る時 |
| --- | --- |
| `unconfirmed` | いつも（1 行目） |
| `position` | 条件が読めた時。位置の出どころと、手で入れた量（`manual` の時） |
| `placementNote` | `position` の次。位置に出来事があった間だけ（手で直した位置か写真から直した位置を描いている間、撮影の JPEG が位置に付けた注記、手で動かした量が 0 に戻った後、描けなかった時）。開発用の画面の状態の行と同じ文で、条件の位置のままの時・手で直し終えた時は出ない |
| `livePixelScale` | `position` の次（`placementNote` があればその次）、`seamVideo` の前。位置の出どころが手（`manual`）で、ライブの絵が出ていて、ライブの 1 画素が撮影の何画素か分かる時だけ（分からなければ行を作らない）。文は開発用の画面が手で直した位置の状態の行の後ろに足す文の 1 文目だけ: 「ライブの 1 画素は撮影の約 11.5 画素に当たります。」（2 文目は開発用の画面のボタンを言うので運ばない。#456 R-1）。手の刻みは撮影の JPEG の画素で数えるので、その物差しを言う行 |
| `seamVideo` | 絵が出る時（`drawn`・`notBuilt`）。段 2 は映像の継ぎ目のずれを測らないので、「この画面では測りません」と書く |
| `seamStill` | 条件が読めた時。撮影の継ぎ目の線の数と、段 2 では「まだ撮影していません」 |
| `status` | 絵が出ない時、今の位置で作れなかった時、焼き直しを待っている時 |
| `handNotice` | 直前の手の押下に言う事がある時（範囲の端・拒んだ・捨てた、など。開発用の画面の通知と同じ文） |
| `viewMap` | ライブ中で、映像と写真の位置の対応（S）が実測の値でない時。試験の値（host が渡した S か、試験の作り物の値で組んだ build）なら「試験の値で描いています」、名目の値なら「名目の値で描いています」の文。実測の値の時は出ない |

- 1 行目の次からは、Agent が並べた順に出す。client は行を足さず、引かず、並べ替えない
- 数がある行は、数を文の中に書く。数だけを別の欄で運ばない（文を C++ の側で作るため）
- 届いていない線は、その線の行に「届いていません」と書き、行を省かない。測れなかった値は「測れていません」、測らない値は「測りません」、まだ測っていない値は「まだ測っていません」と書く。合格・良好などの語は使わない。段 2 の `seamStill` はいつも「まだ撮影していません」で、線を通ったと読める語は出ない
- 校正の時に記録した継ぎ目の数の行は、段 2 に無い（条件ファイルにその数が無い）
- 文は受けたまま出す。言い換え・切り詰め・前後の空白の除去をしない

#### `placement`

```json
{ "source": "manual", "serial": 2 }
```

| 項目 | 内容 |
| --- | --- |
| `source` | 今描いている位置の出どころ。`none`: 条件をまだ読んでいない（起動直後）。`fixed-condition`: 条件に書いてある位置。`manual`: 手の刻みを使った位置 |
| `serial` | 位置の通し番号。0 以上。Agent のプロセスの中で増えるだけで、ライブを始め直しても 0 に戻さない。増えるのは、手の押下が位置に反映された時と、条件の内容が変わっていて条件の位置に戻した時。Agent のプロセスが終われば捨てる。`source` が `none` の間は 0 |

- 手で直した位置は、ライブを止めて始め直しても持つ（開発用の画面と同じ）。`state-idle` の見本は、前のライブで手で直した位置を持ったまま止まっている形
- `serial` を `compositeFrame` の `placementSerial` と突き合わせると、手の刻みが絵に出たかが分かる。`placementSerial` が `serial` より小さい間は、絵が今の位置を映していない
- 手の刻みの可否の表は持たない。範囲の端・継ぎ目が重なりの外に出る・解けない量は、押下を受けた後の結果として、帯の `handNotice` 行の文で言う（開発用の画面は押す前にボタンを止めず、押した後に確かめて文で断る。それと同じ動きにするため）

#### `stepPosition`

```json
{ "cameras": [ { "alias": "CAM-B", "text": "右側の映像" } ] }
```

動かせるカメラに付ける位置の言葉。`cameras` は `hello` の `stepPosition.cameras` と同じ alias を同じ順に並べ、1 件は `{alias, text}` の 2 項目。`text` は画面に出す位置の言葉（空にできない・alias を書かない・512 バイトまで）で、Agent が条件のカメラの並びから作る。条件のカメラの並びが読めていない間は左右を言わず、登録の順で言う固定の言葉（「2 台目の映像」）にする。client は alias から言葉を作らない。`level[].position` と同じ約束の言葉で、同じ関数（`WpdAgentV2PositionWord`。文の規則のヘッダ）から作る。`hello` は条件を引数に取らず、登録済みの alias と刻みの文だけから作る（`MakeWpdAgentV2Hello`）ので、条件を読む前と別の条件を読んだ後で `hello` のバイトは変わらない。言い回しは仮で、仕上げは位置の言葉の部品の票で行う。

#### `level`

カメラごとに 1 件、`cameras` と同じ順。

```json
[
  { "alias": "CAM-A", "position": "左側のカメラ", "mark": "bodyUnverified", "text": "水準器: 左右 1.0° / 前後 -2.0°　本体の値の1秒の平均です。精度は未検証。" },
  { "alias": "CAM-B", "position": "右側のカメラ", "mark": "collecting", "text": "水準器: 値を集めています（1秒の平均）" }
]
```

| `mark` | いつ | `text` |
| --- | --- | --- |
| `bodyUnverified` | 本体の値が新しく、前後が測れている | 開発用の画面と同じ書式で、左右と前後の値と、注記（本体の値の 1 秒の平均・精度は未検証） |
| `collecting` | 前後が測れているが、1 秒の平均がまだ | 「水準器: 値を集めています（1秒の平均）」 |
| `none` | それ以外のすべて（前後が測れない＝レンズが下を向いている、値が無い、ライブが止まっているか遅れている） | どの場合も同じ固定の 1 文: 「本体の水準器: 値は出ていません（本体の値は、カメラが水平に近い時だけ出します）」 |

- `position` は、その行がどのカメラの物かを画面が見出しとして出す言葉。Agent が条件のカメラの並び（左右）から作り、画面はバイトのまま出す。`text` には入れない（`text` は場合ごとに固定の文で、位置の言葉を足すと `none` の文が 1 つの固定の文でなくなる）
- 条件のカメラの並びが読めていない間は、左右を言わず登録の順で言う固定の言葉にする（「1 台目のカメラ」「2 台目のカメラ」…）
- 言葉は `hello` の動かせるカメラの位置の言葉と、同じ条件の間は同じ並びで作る。`position` の文の約束は、ほかの表示の文と同じ（alias を書かない・空にしない・512 バイトまで）

- 段 2 は、`AGENTS.md` の #342・#440 の項の (1)（本体の水準器）だけを運ぶ。写真から測るテーブルに対する傾き (2) は、この schema に無い
- 本体の値からは「水平」「平行」「合っている」「通った」と言わない。`none` の文の括弧の中はアプリの決まりだけを言い、今の向き・理由・量・向き・平行のどれにも触れず、場合で変わらない（試験は、`none` の文が 1 つの固定の文である事、数字・矢印・「平行」「水平です」「合って」「通った」を含まない事を見る）
- 本体の生の値（固定小数の語）は運ばない。Agent が判断して、`mark` と `text` にして渡す

### `press`

押下を頼む。`payload` の項目の組は `press` ごとに決まる。

| `press` | `payload` の項目 |
| --- | --- |
| `StartLive`・`StopLive` | `press`・`pressId`（v1 と同じ） |
| `StepPosition` | `press`・`pressId`・`cameraAlias`・`direction`・`size`・`seenSerial` |

```json
{
  "press": "StepPosition",
  "pressId": "efefefefefefefefefefefefefefefef",
  "cameraAlias": "CAM-B",
  "direction": "right",
  "size": "fine",
  "seenSerial": 0
}
```

成功（`PressAccepted`）の `payload` は、要求の `payload` をそのまま返す。

- `seenSerial` は、押した時に画面に出ていた絵（`compositeFrame` の `placementSerial`）の番号。client は画面に絵が出ている時にだけ `StepPosition` を送る（※仮定）。codec が見るのは型と範囲（0 から 2,147,483,647 の整数）だけ。大小の判断は Agent の手の係が次の規則で行う（Agent の中の約束。この schema の項目にはならない）
  - 手の係は、手以外の出来事で位置を最後に変えた時の `serial`（段 2 では、条件の内容が変わって条件の位置に戻した時だけ）を持つ
  - `seenSerial` がそれより小さい（その出来事より前の絵に対する押下）時は、量を足さず `serial` も変えず、`PressAccepted` で受けて `handNotice` の文で言う
  - `seenSerial` が今の `serial` より大きい時も、同じく量を足さず、`PressAccepted` で受けて `handNotice` の文で言う（正しい client では起きない。ログには別の符号を出す）
  - それ以外（手以外の出来事の `serial` 以上で、今の `serial` 以下）は、待たせて量を足し合わせる。同じ条件でライブを止めて始め直しても `serial` は変わらないので、その後の押下は断らない
- `PressAccepted` は「受けて、手順に入った」ことを表す。位置が変わったことは表さない。結果は `state` の `placement.serial` と、帯の `handNotice` 行で見る
- 範囲の端・継ぎ目が重なりの外に出る・解けない量・確かめの途中の押下・画面の絵が古い（`seenSerial` が、位置を最後に手以外の出来事で変えた時より前の絵を指す）時も、`PressAccepted` で受ける。結果は `handNotice` の文（開発用の画面と同じ文）で言う。確かめの途中の押下は、拒まず、待たせて量を足し合わせる（開発用の画面と同じ）
- `PressNotAllowed` で拒むのは「今は受けられない」時だけ。ライブが動いていない、条件が無いか読めない、止まりかけ
- 応答が来なくても、同じ押下を送り直さない（v1 と同じ）

### `frame`

v1 と同じ。拒否の `LiveViewFrameUnavailable` も同じ。

### `compositeFrame`

つないだ映像（合成 C）の最新の 1 枚を返す。要求の `payload` は `{}`。見本は `composite-frame`・`composite-frame-unavailable`。

成功（`CompositeFrame`）の `payload`:

```json
{
  "frameNumber": 12,
  "placementSerial": 2,
  "width": 32,
  "height": 16,
  "frameBytes": 644,
  "frameBase64": "<base64>"
}
```

| 項目 | 内容 |
| --- | --- |
| `frameNumber` | 合成の通し番号（1 以上）。同じ絵を続けて頼むと同じ番号が返る。`state.composite.frameNumber` と同じ数え方 |
| `placementSerial` | その絵を描いた位置の通し番号。`state.placement.serial` と同じ数え方 |
| `width`・`height` | 1 以上 1,024 以下 |
| `frameBytes` | base64 にする前の JPEG のバイト数。1 以上 262,144（256 KiB）以下 |
| `frameBase64` | v1 の `frame` と同じ書き方 |

絵の約束:

- JPEG の約束（Agent の WIC の復号に通った物・先頭が SOI・末尾が EOI・`frameBytes` と base64 を戻した長さの一致・メモリにだけ置く）は v1 の `frame` と同じ。client が全画素を作る前に確かめる事も同じ
- 絵は、条件の位置と手の刻みで、開発用の画面と同じ C++ の部品が描いた物。WPF は描き直さない。絵に文字は重ねない（未確認の札と数は `composite.rows` の文で出す。※要確認）
- 今の位置で作れなかった時（`composite.status` が `notBuilt`）と、手の押下の後で焼き直しが済むまでの間は、直前に作れた絵を返し、`placementSerial` は `state.placement.serial` より小さくなる。client はこの差で、絵が今の位置を映していないことを知る

絵が無い時は `CompositeFrameUnavailable` で拒否する。`payload` は他の拒否と同じく `detail` だけで、理由の符号は付けない。描けない理由は `state.composite`（`status` が `unavailable`）と、帯の `status` 行の文で言う。拒否でもライブは止まらない。絵が 262,144 バイトを超えた時は `CompositeFrameTooLarge`。

## 要求の検査と拒否

Agent は上から順に評価し、最初に当たった物で答える。v1 の順 0〜6 は同じで、`operation` の表が 5 つになる。順 7 以降は、押下ごとの項目の組を扱うために次のとおり組み直す。

| 順 | 条件 | `resultCode` | 応答の `requestId` |
| --- | --- | --- | --- |
| 0 | 要求が 65,536 バイトを超える（中身は解析しない） | `RequestTooLarge` | `rejected` |
| 1 | JSON として読めない、object でない、深さが 32 を超える | `MalformedEnvelope` | `rejected` |
| 2 | 封筒の項目が足りない、または余分にある | `UnexpectedField` | 読めて形が正しければ要求のもの |
| 3 | 封筒の項目の型が違う | `InvalidFieldType` | 同上 |
| 4 | `schemaVersion` が v2 でない、`simulation` が `true`、`marker` が違う | `WpdDualProtocolRequired` | 同上 |
| 5 | `requestId` の形が不正 | `InvalidRequestId` | `rejected` |
| 6 | `operation` が 5 つのどれでもない（`payload` の中身は見ない） | `UnsupportedOperation` | 要求のもの |
| 7 | `press` 以外の操作で、`payload` の項目が足りない、または余分にある（型の誤りは `InvalidFieldType`）。`press` では、`payload` に `press` が無い（型の誤りは `InvalidFieldType`） | `UnexpectedField` | 要求のもの |
| 8 | `press` が表に無い | `UnknownPress` | 要求のもの |
| 9 | `press` の `payload` の項目の組が、その押下の組と違う（型の誤りは `InvalidFieldType`。`seenSerial` が整数でない場合を含む） | `UnexpectedField` | 要求のもの |
| 10 | 値の形が不正。この順で見る: `pressId` → `InvalidPressId`、`cameraAlias`（形が alias でない、または `hello` の一覧に無い。大文字小文字も区別する）→ `UnknownCameraAlias`、`direction` が表に無い → `UnknownDirection`、`size` が表に無い → `UnknownStepSize` | 左の符号 | 要求のもの |
| 11 | 同じ `pressId` を、この Agent がすでに受けている | `PressAlreadySeen` | 要求のもの |
| 11 | 受けた `pressId` を覚える表が満杯。`StartLive` は制御の押下の表（1,024 件）、`StepPosition` は手の刻みの表（65,536 件）。`StopLive` は表が満杯でもこの順では断らず、印を覚えずに次の判断へ進む（下の「押下の印の表」）。※仮の値 | `PressIdTableFull` | 要求のもの |
| 11 | `StepPosition` の `cameraAlias` が基準のカメラ（`cameras` の先頭） | `CameraNotMovable` | 要求のもの |
| 11 | 押下が今は受けられない（`StepPosition` は、ライブが動いていない・条件が無いか読めない・止まりかけ） | `PressNotAllowed` | 要求のもの |
| 11 | `frame` の frame が無い | `LiveViewFrameUnavailable` | 要求のもの |
| 11 | `frame` の frame が 262,144 バイトを超える | `LiveViewFrameTooLarge` | 要求のもの |
| 11 | `compositeFrame` の絵が無い | `CompositeFrameUnavailable` | 要求のもの |
| 11 | `compositeFrame` の絵が 262,144 バイトを超える | `CompositeFrameTooLarge` | 要求のもの |
| 12 | 想定外の例外 | `AgentFailure` | 要求のもの |

- 順 11 は、封筒と `payload` の形が全部正しい要求にだけ当てる。順 11 の中は上から順に見る。押下（`PressAlreadySeen`・`PressIdTableFull`・`CameraNotMovable`・`PressNotAllowed`）の順は codec の 1 つの関数（`WpdAgentV2JudgePress`）だけが持ち、Agent の係は押下をこの関数でしか判断しない（押下の許しはセッションの状態に依るので、前の 2 段を通った時だけ呼ばれる述語として渡す）。拒否した要求は状態を変えない。ただし `pressId` は、形が正しく新しい物なら、許された押下でも順 11 の拒否（`CameraNotMovable`・`PressNotAllowed`）を受けた押下でも覚える（同じ要求を 2 回送って違う答えを返さないため。※要確認）
- 拒否の `payload` は、すべて `detail` だけ。`detail` は `resultCode` ごとに決まった英語の 1 文。v1 にある符号の文は v1 と同じで、増える符号は次のとおり

| `resultCode` | `detail` |
| --- | --- |
| `CameraNotMovable` | `the camera is the reference camera and is not moved` |
| `UnknownDirection` | `the direction is not in the direction table` |
| `UnknownStepSize` | `the step size is not in the size table` |
| `CompositeFrameUnavailable` | `no composite frame is available` |
| `CompositeFrameTooLarge` | `the composite frame is larger than the limit` |

## 押下の印の表

Agent が受けた `pressId` を覚える表は 2 つに分ける。どの `pressId` も、どちらの表でも、どの押下でも、2 度は使えない（`PressAlreadySeen`）。

| 表 | 入れる押下 | 上限 | 満杯の時 |
| --- | --- | --- | --- |
| 制御の表 | `StartLive`・`StopLive` | 1,024 件（※仮の値） | `StartLive` は `PressIdTableFull` で断る（fail closed）。`StopLive` は印を覚えずに、断らず次の判断（`PressNotAllowed` など）へ進む。止める向きなので、同じ `StopLive` を重ねて受けても害は無い。満杯の表が、ライブを止める押下まで効かなくしてはならない |
| 手の刻みの表 | `StepPosition` | 65,536 件（※仮の値。1 件 16 バイト程度で約 1 MiB。1 秒に 1 回押しても満杯まで約 18 時間 ※推定） | `StepPosition` だけを `PressIdTableFull` で断る。ほかの押下は制御の表で判断し、影響を受けない |

- 手の刻みの表は古い印を捨てない。捨てた `pressId` を送り直されると、`seenSerial` が今の `serial` と同じなら刻みがもう 1 回効くため。長い作業でも断る形で足りる上限にする
- 拒否した押下（`CameraNotMovable`・`PressNotAllowed` など）の `pressId` も、形が正しく新しい物は覚える（同じ要求を 2 回送って違う答えを返さないため）
- この約束は codec（`WpdAgentV2PressLedger`。押下の判定の関数と同じヘッダ）の型に入れた。押下を受ける Agent の係（dispatcher）は、押下ごとにこの表を引き、制御の表が満杯の時の `StopLive` は覚えずに判断して、ログに固定の行を 1 行出す（`wpd_camera_agent_v2_dispatcher.hpp`）
- 送り直しでも `pressId` を使い回さない。制御の表が満杯の時、覚えなかった `StopLive` の `pressId` を送り直すと、1 回目が効いていても、もう一度判断される。client は押下ごとに新しい `pressId` を作り、答えが取れなかった `StopLive` の後に `PressNotAllowed` が来た時は、効いたかもしれないと読んで `state` を見る

## 押下

- 押下の表は `StartLive`・`StopLive`・`StepPosition` の 3 つで、Agent のコードに固定する。ファイル・環境変数・引数・パイプの要求から受けない
- `StartLive`・`StopLive` の扱いは v1 と同じ（印の表は上の「押下の印の表」）。ただし `StartLive` は、前のセッションが終わり切るまで許さない（#457）: 手の確かめがまだ走っている・待っている押下がある、または合成のレーン（C の描画と焼き直し）が終わっていない間。`state` の `StartLive` の行は許さず、理由は 1 段目の「ライブを停止しています。終わるまでお待ちください」。押下は 1 段目に渡す前に `PressNotAllowed`（v3 は `liveRunning`）で断る。何も始めず・送らず、Agent が自分で送り直す事もしない。確かめとレーンが終われば自然に許される。項目・コード・文は増やさない
- `StepPosition` は、Agent が押下を受けた時に、自分の進行役の錠の中でもう一度判断する。WPF のボタンが押せたことも、`state` の `allowed` が `true` だったことも根拠にしない。判断が許さなければ `PressNotAllowed`
- 動かせるのは `hello` の `stepPosition.cameras` のカメラだけ。基準のカメラ（`cameras` の先頭）を動かす頼みは `CameraNotMovable`
- 刻みの量・調整できる範囲・継ぎ目が重なりの外に出る場合の扱いは Agent が決める（#437 の項に従う）。client は量を送らず、範囲を計算しない
- 1 回の押下で動くのは 1 つのカメラの 1 つの刻み。長押しや連打の間引きは client の変更で決める（※要確認）
- WPF は、答えが来ない押下を送り直さない。送り直したくなったら、`state` を読み、新しい `pressId` で人の操作としてやり直す
- 手の位置調整はカメラの操作ではなく、Agent の中の位置の更新。コマンドライン・自動操作の入口は無く、人の操作から送る（`AGENTS.md` の ADR-0050 の項）

## 本体に触れる場面

- `hello`・`state`・`frame`・`compositeFrame` は、カメラを開かず、カメラに何も送らない。`StepPosition` もカメラに何も送らない（位置を更新して、絵を描き直すだけ）
- カメラの本体を開く処理は、v1 と同じく `StartLive` の押下を受けた処理の中だけ
- Agent は、起動しただけではライブを始めない。条件ファイルは、ライブを始める時に Agent が自分で決まった場所から読む。パイプの要求・引数・環境変数から受けない（※要確認）

## パスと識別子

v1 と同じ。応答の中身は、alias・状態の符号・数・パスを含まない文・JPEG の base64 だけ。ファイルやフォルダの場所、WPD の機体 ID、シリアルとその digest、PC 名・ユーザー名・年月日・時刻を含めない。条件ファイルの場所と名前も文に書かない。見本はこれらを含まず、試験は応答の全種類にこれらの針が無いことを確かめる。

## client の検証

C++ の答えの読み手（試験が使う client の模型）は、どの答えを読む時も、頼みの操作と要求 ID を渡される。渡し忘れた時の既定値は無く、操作ごとに必要な物を全部渡す作り方だけがある（初回の `hello`・2 回目以降の `hello`・`state`・`press`・`frame`・`compositeFrame`・拒否だけを読む場合）。要求 ID が要求 ID の形でない、`state` を読むのに登録済みの alias の一覧が空、`press` で送った押下の写しが無い、`frame` で頼んだカメラが空か登録済みの一覧に無い、の時は答えを読まずに断る。C# の読み手も同じで、要求 ID の形が違う・`frame` のカメラの形が違うか一覧に無い・送った押下の ID の形が違う呼び出しは、答えを見る前に引数の誤りとして断る（Agent を信用しない扱いにはしない）。

client は応答を受けたら、封筒と `payload` の項目の過不足に加えて、次を確かめ、1 つでも合わなければ不正な応答として扱う。

- `hello`: `stepPosition.cameras` が `cameras` の先頭を除いた物と同じ順。向きと刻みの表が固定の順。`stage` が 2 でない `hello` は `WpdDualProtocolRequired` として扱う（この取り決めの Agent ではない）
- 拒否: `detail` が、その `resultCode` の決まった 1 文と同じ。違う文（頼みの中身を写した文を含む）は不正な応答
- `state`: `cameras`・`presses`・`level` が `hello` の順で、`stepPosition.cameras` の `alias` が `cameras` の先頭を除いた物と同じ順。`composite.unconfirmed` が `true`、`rows` の 1 行目が `unconfirmed`、同じ `kind` が 2 度出ない。`composite.frameNumber` が 0 であるのは `status` が `unavailable` の時だけ。`placement.source` が `none` なら `serial` は 0。`allowed` と `reason` の関係
- `compositeFrame`: v1 の `frame` と同じ確かめに加えて、`frameNumber` が 1 以上、`placementSerial` が 0 以上
- 文: 帯の行・水準器の行とその `position`・刻みの量・位置の言葉・押下の理由が、v1 と同じ文の約束に加えて alias を書いていない。`level[].position` は空でもない

## 見本

`tests/fixtures/wpd-camera-agent-v2/` に置く。C++ の試験と C# の試験が同じ見本を読む（v1 と同じ置き方）。値はすべて作り物で、実機の値・識別子・日付を含まない。JPEG は 32×16 の作り物（JFIF の 644 バイト）で、`frame` と `compositeFrame` の見本が同じバイト列を使う。`index.json` の項目は v1 と同じで、`movableAliases`・`directions`・`sizes`・`v1Codec` と、前提の `initial`・`liveStepped`・`liveNotBuilt`・`liveChecking` が増える（`tests/fixtures/wpd-camera-agent-v2/README.md`）。

| ファイル | 内容 |
| --- | --- |
| `index.json` | 見本の一覧。限度の値、alias、事例（頼み・答え・符号・前提）、v1 の codec への確かめ |
| `hello`・`state`・`press-start`・`press-stop`・`press-step`・`press-step-at-edge`・`press-step-while-checking`・`frame`・`composite-frame` の `*.request.json` と `*.response.json` | 成功の頼みと答え。`state` の答えは `state-initial`・`state-idle`・`state-live`・`state-live-stepped`・`state-live-hand-refused`・`state-live-not-built`・`state-failed` |
| `frame-unavailable.response.json`・`composite-frame-unavailable.response.json` | 絵が無い時の拒否の答え |
| `refuse-*.request.json`・`refuse-*.response.json` | 拒否される頼みと、その答え |
| `v1-codec-refuses-v2-hello.response.json` | 今の v1 の codec に v2 の `hello` を渡した時の答え |

受けて、結果を帯の文で言う見本: `press-step-at-edge`（範囲の端。`PressAccepted`）の後の `state-live-hand-refused`（`serial` は変わらず、`handNotice` 行が「これ以上は動かせません（調整できる範囲の端です）」）。`press-step-while-checking` は、確かめの途中の押下が拒まれず `PressAccepted` になる見本。`state-live-not-built` は、`placement.serial` が `compositeFrame` の `placementSerial` より進んだ形（`composite-frame` と同じ番号の絵）。

拒否の見本:

| 事例 | 何を確かめるか | `resultCode` |
| --- | --- | --- |
| `refuse-unknown-operation` | 知らない操作 | `UnsupportedOperation` |
| `refuse-unknown-press` | 表に無い押下の符号 | `UnknownPress` |
| `refuse-unknown-field` | `StartLive` の余分な項目 | `UnexpectedField` |
| `refuse-start-with-step-field` | `StartLive` に `StepPosition` の項目 | `UnexpectedField` |
| `refuse-step-missing-field` | `StepPosition` に `size` が無い | `UnexpectedField` |
| `refuse-step-missing-seen-serial` | `StepPosition` に `seenSerial` が無い | `UnexpectedField` |
| `refuse-step-seen-serial-type` | `seenSerial` が文字列 | `InvalidFieldType` |
| `refuse-composite-frame-unknown-field` | `compositeFrame` の余分な項目 | `UnexpectedField` |
| `refuse-too-large` | 上限を 1 バイト超える要求（上限ちょうどの `state-at-limit` は成功） | `RequestTooLarge` |
| `refuse-step-alias-case` | 大文字小文字だけ違う alias（`cam-b`） | `UnknownCameraAlias` |
| `refuse-step-reference-camera` | 基準のカメラ（`CAM-A`）を動かす頼み | `CameraNotMovable` |
| `refuse-step-unknown-direction`・`refuse-step-direction-case` | 表に無い向き（`forward`）・大文字小文字だけ違う向き（`Left`） | `UnknownDirection` |
| `refuse-step-unknown-size` | 表に無い刻み（`medium`） | `UnknownStepSize` |
| `refuse-step-not-allowed` | ライブが動いていない時の `StepPosition` | `PressNotAllowed` |
| `refuse-press-reuse` | 同じ `pressId` の 2 回目 | `PressAlreadySeen` |
| `refuse-wrong-marker` | 別の schema の marker | `WpdDualProtocolRequired` |
| `refuse-v1-schema-hello`・`refuse-v1-schema-step`・`refuse-v1-schema-composite-frame` | v1 の schema の封筒（v1 の操作・段 2 の押下・段 2 の操作） | `WpdDualProtocolRequired` |

## 段 3・4 に向けた余地

- 欄を足す時は v1 と同じく schema の版を改める（v3）。v3 は v2 の欄を意味の上で全部含む形にして、読み手のコードを共有しやすくする。封筒の版で厳密に分けるので、v3 の Agent は v2 の要求を拒み（v2 が v1 を拒むのと同じ）、線の上で v2 と v3 を読み合うことはしない
- 版を改めずに足せる物: 押下（押下の名前と、押下ごとの `payload` の項目の組）、帯の行の `kind`（撮影後の継ぎ目や警告の行、校正の状態の行）、拒否の符号。撮影・撮り直す・出力する・校正を始めるは、新しい押下として足せる形になっている
- 版を改める物: `state` に撮影や校正の状態を運ぶ新しい欄、撮影後の確認の絵を運ぶ新しい操作、`level` の `mark` の値（写真から測る傾きなど）
- 段 3・4 の欄・押下・操作の名前と形は、この文書では決めない

## 実機で確かめていない点

見本は codec（C++・C#）の試験で当てている。カメラには当てていない（※未検証）。ライブの実機での動きは、段 2 の実機の初回で確かめる。下の表の状態は、表を書いた時の物で、今のコードと照らし直していない行がある（※要確認）。

| 点 | 状態 |
| --- | --- |
| 今の v1 の codec が v2 の頼みと答えを拒むこと（`hello` は `WpdDualProtocolRequired`・v1 の封筒・要求の `requestId`） | v1 の codec（C++・C#）をそのまま呼ぶ試験で確かめる（C++ と C# の v2 の試験）。結果は変更の報告に書く |
| 画面の絵が古い押下（`seenSerial`）を `PressAccepted` で受けて `handNotice` で言う形 | ※仮定。設計の「窓と同じ規則」を、押下を拒まない形で写した。実装の変更で確かめる |
| `status` 行と `handNotice` 行の文、`position` 行の言い回し（手の量の書き方） | ※仮の文。文は C++ の側で 1 度だけ決め、窓と Agent が同じ関数を呼ぶ |
| 水準器の行の頭に位置の言葉（「左側のカメラ」など）を付けるか。付けるなら `text` に入れるか、WPF の見出しにするか | ※要確認。`none` の文は固定の 1 文のまま位置の言葉を持たない。見本の `bodyUnverified`・`collecting` の文にも付けていない |
| `bodyUnverified` の文の書式（ラベルと注記のつなぎ方） | ※仮。窓から移す部品が出す書式に合わせる。見本の数は作り物 |
| `none` の固定の文が、`AGENTS.md` の #342・#440 の項の「本体の値から作った物を出さない」に当たらないこと | ※要確認（読みを頼む） |
| 絵に文字を重ねない（未確認の札と数は行の文で出す） | ※要確認 |
| 条件ファイルを Agent が決まった場所から、ライブを始めるたびに読むこと | ※要確認 |
| 位置の言葉（「右側の映像」など）を Agent が条件の左右の並びから作ること。2 台に固定した表は作らない | ※要確認。見本の言葉は案 |
| 押下の印の表の分け方（制御 1,024・手の刻み 65,536）と、`StopLive` を満杯でも判断する約束 | codec の型（`WpdAgentV2PressLedger`）と試験は入れた。Agent の係（dispatcher）にもつないだ。実機では※未検証 |
| 手の刻みで拒否した押下の `pressId` も覚えること | ※要確認 |
| 押下の間引き（長押し・連打） | ※未決 |
| 押下の印の表の 1,024 件（制御）・65,536 件（手の刻み）、`cameras` の 8 台、文の 512 バイト、帯の行の 16 行、合成の絵の 256 KiB と 1,024 px | ※仮の値 |
| schema 名と marker（`WpdDual`） | ※案名 |
