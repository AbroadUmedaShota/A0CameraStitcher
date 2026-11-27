# WPD Dual Camera Agent v2 — 撮影用アプリの合成表示・手の位置調整・本体の水準器の取り決め（案）

Status: 案。取り決めと見本だけ。codec（C++・C#）と Agent は未実装・未ビルド（※未検証）。この文書は決まりを定めない。`AGENTS.md` と `docs/DECISIONS.md` は変えていない
Schema: `a0.camera-agent.wpd-dual.v2`（※案名。名前と marker は実装の票で変えてよい。変えたら見本も同時に直す）
Issue: #351（ADR-0050 の段 2）· 土台: `docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V1.md`

撮影用のアプリ（WPF）と、WPD で 2 台のカメラのライブを動かす Camera Agent（C++、Nikon SDK を読み込まない）の間で、名前付きパイプに流す JSON の取り決めの、段 2 の版。読者は Agent と WPF の client を実装・保守する開発者で、v1 の文書を読んである前提で書く。v1 と同じ所は繰り返さず、差だけを書く。

## v1 との関係

- v1 の文書・見本（`tests/fixtures/wpd-camera-agent-v1/`）・codec・Agent は変えない。v2 は新しい schema で、見本は `tests/fixtures/wpd-camera-agent-v2/` に置く
- 今の Agent（v1）は v2 を知らない。v2 の要求は、v1 の検査の順 4 で `WpdDualProtocolRequired`（v1 の封筒）で拒まれる。見本: `v1-codec-refuses-v2-hello.response.json`。v2 の Agent も、v1 の要求を同じ符号（v2 の封筒）で拒む
- どの版で話すかは client が決める。v2 の client は、最初に v2 の `hello` を送る。v1 の封筒の `WpdDualProtocolRequired` が返れば、相手は段 1 の Agent なので、段 2 の頼み（`StepPosition`・`compositeFrame`）は送らない。そのあと v1 で話し直すか止まるかは client の票で決める（※要確認）
- 段 2 の Agent が `hello` で `stage` に `2` を返すのは、段 2 を開く変更が main に入った後だけ。その前の Agent は v2 を知らないままで、この schema は効かない

## 目的と範囲

この schema が運ぶのは次の 5 つ。

| 操作 | 向き | v1 からの差 |
| --- | --- | --- |
| `hello` | WPF → Agent | `stage` が 2。押下の表に `StepPosition` が増え、その引数の表（`stepPosition`）が付く |
| `state` | WPF → Agent | 合成の状態と数の行（`composite`）、位置の出どころと手の刻みの可否（`placement`）、水準器の行（`level`）が増える |
| `press` | WPF → Agent | `StepPosition`（手で位置を動かす）が増える。押下ごとに `payload` の項目の組が決まる |
| `frame` | WPF → Agent | 変更なし（1 台の最新の frame） |
| `compositeFrame` | WPF → Agent | 新しい操作。つないだ映像（合成 C）の最新の 1 枚を受け取る |

- 操作の一覧と押下の表はコードに固定する。足す時は schema の版を改め、見本も改める
- 位置は、条件に書いてある位置と、手の刻みだけで決まる。ライブの映像から位置を推定して動かす操作、「自動で合わせる」「自動に戻す」は、この schema に無い
- 撮影、AF、校正、カメラの設定の読み書き、写真から測る傾きは、この schema に無い
- 画面に出す文（帯の行・理由・水準器の行・刻みの量）は C++ の側で作る。WPF は受けた文をそのまま出し、作り直さない（ADR-0050 決定 2）

## v1 との差の一覧

| 場所 | v1 | v2 |
| --- | --- | --- |
| `schemaVersion` | `a0.camera-agent.wpd-dual.v1` | `a0.camera-agent.wpd-dual.v2` |
| `hello.stage` | `1` | `2` |
| `hello.presses` | `StartLive`・`StopLive` | 末尾に `StepPosition` |
| `hello.stepPosition` | 無い | 動かせるカメラ・向きの表・刻みの表（量の文付き） |
| `state.presses` | 2 件 | 3 件（`StepPosition` が増える） |
| `state.composite`・`placement`・`level` | 無い | 増える |
| `press` の `payload` | 常に `press`・`pressId` | `StepPosition` だけ、`cameraAlias`・`direction`・`size` が増える |
| `compositeFrame` | 無い | 増える。答えの符号は `CompositeFrame` |
| 拒否の `resultCode` | v1 の一覧 | `CompositeFrameUnavailable`・`CompositeFrameTooLarge`・`CameraNotMovable`・`UnknownDirection`・`UnknownStepSize` が増える |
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
| `size` | `fine`・`coarse` のどれか。この順に固定。大文字小文字を区別する |
| `kind`（帯の行の種類） | 英字 1〜32 文字。列挙ではない。client は知らない `kind` の行も、受けた順にそのまま出す |
| `composite.status` | `unavailable`・`condition`・`handStepped`・`notBuilt` のどれか |
| `placement.source` | `condition`・`hand` のどれか |
| `level[].mark` | `none`・`bodyUnverified` のどれか |
| 文 | v1 と同じ（UTF-8 で 512 バイトまで・制御文字なし・パスと識別子なし）。空にできない欄は下に書く |

## 操作

### `hello`

押下の表、手の位置調整の表、登録済みの alias を返す。カメラは開かない。要求の `payload` は `{}`。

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
      { "size": "fine", "text": "1 px・0.01°" },
      { "size": "coarse", "text": "4 px・0.05°" }
    ]
  }
}
```

| 項目 | 内容 |
| --- | --- |
| `stage` | `2` だけ |
| `cameras` | v1 と同じ。1〜8 個、重複なし。先頭が基準のカメラ（位置を動かさない側） |
| `presses` | `["StartLive", "StopLive", "StepPosition"]` の順に固定 |
| `stepPosition.cameras` | 動かせるカメラ。`cameras` から先頭を除いた物と同じ（順も同じ）。0〜7 個 |
| `stepPosition.directions` | 6 つの向きを上の順に |
| `stepPosition.sizes` | 刻みの表。`size` は `fine`・`coarse` の順、`text` はその刻みの量を表す文（空でない）。量は Agent の定数で、client は量を送らない |

### `state`

今の状態を返す。カメラは開かない。要求の `payload` は `{}`。見本は `state-idle`・`state-live`・`state-live-stepped`・`state-failed`。

`payload` は `cameras`・`presses`・`composite`・`placement`・`level` の 5 項目。

`cameras` は v1 と同じ。`presses` は `hello` の `presses` と同じ 3 件を同じ順に、`{press, allowed, reason}` で返す（`allowed` と `reason` の関係は v1 と同じ）。`StepPosition` の `allowed` は「今、手の位置調整を受けられる状態か」（ライブが動いていて、処理中でない）。個々の向き・刻みの可否は `placement.moves` を見る。

#### `composite`

```json
{
  "status": "condition",
  "unconfirmed": true,
  "frameNumber": 7,
  "rows": [
    { "kind": "unconfirmed", "text": "未確認: この合成はまだ確かめていません（校正が正式ではありません）" },
    { "kind": "status", "text": "校正の時の位置のまま表示しています" },
    { "kind": "seamVideo", "text": "継ぎ目のずれ（映像）: 測れていません" },
    { "kind": "seamCalibration", "text": "校正の時の継ぎ目: 線 1.0 px に届いていません（最大 2.0 px）" },
    { "kind": "seamStill", "text": "継ぎ目の線（撮影）: まだ撮影していません" }
  ]
}
```

| 項目 | 内容 |
| --- | --- |
| `status` | `unavailable`: つないだ映像を出せない（ライブが動いていない、片方の映像が止まっている、条件が無い、など）。`condition`: 条件の位置のまま描いている。`handStepped`: 手の刻みを使った位置で描いている。`notBuilt`: 今の位置では作れなかったので、直前に作れた絵のまま |
| `unconfirmed` | 常に `true`。v2 に「未確認」を外す道は無い（ADR-0050 (b)） |
| `frameNumber` | 今取れる最新の合成の通し番号。取れる絵が無ければ `0`（`compositeFrame` が `CompositeFrameUnavailable` を返す時） |
| `rows` | 帯の行。1〜16 行。1 行目は常に `kind` が `unconfirmed` の行。行は `{kind, text}` の 2 項目で、`text` は空にできない |

行の約束:

- 段 2 で出る `kind` は `unconfirmed`・`status`・`seamVideo`・`seamCalibration`・`seamStill`。どれを出すかは Agent の状態で決まり、client は行を足し引きしない
- 数がある行は、数を文の中に書く。数だけを別の欄で運ばない（文を C++ の側で作るため）
- 届いていない線は、その線の行に「届いていません」と書き、行を省かない。測れなかった値は「測れていません」、まだ測っていない値は「まだ測っていません」と書く。合格・良好などの語は使わない
- 段 2 では、ライブの映像の継ぎ目のずれ（`seamVideo`）は測れないので、行の文は「測れていません」になる。校正の時に記録した継ぎ目の数（`seamCalibration`）と、撮影の継ぎ目（`seamStill`、段 2 では「まだ撮影していません」）が数の行になる（※要確認）
- 文は受けたまま出す。言い換え・切り詰め・前後の空白の除去をしない

#### `placement`

```json
{
  "source": "hand",
  "serial": 2,
  "moves": [
    { "alias": "CAM-B", "direction": "left", "size": "fine", "allowed": true, "reason": "" },
    { "alias": "CAM-B", "direction": "right", "size": "coarse", "allowed": false, "reason": "これ以上は動かせません（調整できる範囲の端です）" }
  ]
}
```

| 項目 | 内容 |
| --- | --- |
| `source` | 今描いている位置の出どころ。`condition`: 条件に書いてある位置。`hand`: 手の刻みを 1 回以上使った位置 |
| `serial` | 位置の通し番号。0 以上。描く位置が変わるたびに 1 増える。`compositeFrame` の `placementSerial` と突き合わせて、手の刻みが絵に出たかを見る（※要確認: ライブを始め直した時に 0 に戻す） |
| `moves` | 手の刻みごとの可否。`stepPosition.cameras` の順に、カメラごとに向き 6 つ × 刻み 2 つの順で、全部並べる（動かせるカメラが 1 台なら 12 件）。`allowed` と `reason` の関係は `presses` と同じ |

`moves[].allowed` が `false` の理由は、ライブが動いていない・処理中・調整できる範囲の端・継ぎ目が重なりの外に出る、などで、文は Agent が作る。

#### `level`

カメラごとに 1 件、`cameras` と同じ順。

```json
[
  { "alias": "CAM-A", "mark": "bodyUnverified", "text": "左右 1.0°・前後 -2.0°（本体の値・未確認）" },
  { "alias": "CAM-B", "mark": "none", "text": "まだ測っていません" }
]
```

| `mark` | 意味 |
| --- | --- |
| `none` | 出せる値が無い。本体が傾きの量を返さない（レンズが下を向いている時を含む）、値が無い、ライブが止まっている・遅れている、など。`text` は量・向き・平行について何も書かない（「まだ測っていません」など） |
| `bodyUnverified` | 本体の水準器の値を出す。カメラが水平に近い時だけ。`text` に左右と前後の値を書き、未確認であると書く。水平・平行・合格とは書かない |

- 段 2 は、`AGENTS.md` の #342・#440 の項の (1)（本体の水準器）だけを運ぶ。写真から測るテーブルに対する傾き (2) は、この schema に無い
- 本体の生の値（固定小数の語）は運ばない。Agent が判断して、`mark` と `text` にして渡す

### `press`

押下を頼む。`payload` の項目の組は `press` ごとに決まる。

| `press` | `payload` の項目 |
| --- | --- |
| `StartLive`・`StopLive` | `press`・`pressId`（v1 と同じ） |
| `StepPosition` | `press`・`pressId`・`cameraAlias`・`direction`・`size` |

```json
{
  "press": "StepPosition",
  "pressId": "efefefefefefefefefefefefefefefef",
  "cameraAlias": "CAM-B",
  "direction": "right",
  "size": "fine"
}
```

成功（`PressAccepted`）の `payload` は、要求の `payload` をそのまま返す。

- `PressAccepted` は「受けて、手順に入った」ことを表す。位置が変わったことは表さない。結果は `state` の `placement.serial` と、`compositeFrame` の `placementSerial` で見る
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
- 今の位置で作れなかった時（`composite.status` が `notBuilt`）は、直前に作れた絵を返し、`placementSerial` は `state.placement.serial` より小さくなる。client はこの差で、絵が今の位置を映していないことを知る

絵が無い時は `CompositeFrameUnavailable` で拒否する。`payload` は `detail` と `reason`（拒否の中で、この 1 つだけ `reason` を持つ）。

| `reason` | 意味 |
| --- | --- |
| `NotLive` | ライブが動いていない |
| `NoFrame` | どちらかのカメラの最初の frame がまだ来ていない |
| `NoCondition` | 条件が無い |
| `ConditionInvalid` | 条件が読めない・壊れている |
| `FrameSizeMismatch` | frame の大きさが条件と合わない |

拒否でもライブは止まらない。絵が 262,144 バイトを超えた時は `CompositeFrameTooLarge`。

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
| 9 | `press` の `payload` の項目の組が、その押下の組と違う（型の誤りは `InvalidFieldType`） | `UnexpectedField` | 要求のもの |
| 10 | 値の形が不正。この順で見る: `pressId` → `InvalidPressId`、`cameraAlias`（形が alias でない、または `hello` の一覧に無い。大文字小文字も区別する）→ `UnknownCameraAlias`、`direction` が表に無い → `UnknownDirection`、`size` が表に無い → `UnknownStepSize` | 左の符号 | 要求のもの |
| 11 | 同じ `pressId` を、この Agent がすでに受けている | `PressAlreadySeen` | 要求のもの |
| 11 | 受けた `pressId` を覚える表が満杯（1,024 件、※仮の値） | `PressIdTableFull` | 要求のもの |
| 11 | `StepPosition` の `cameraAlias` が基準のカメラ（`cameras` の先頭） | `CameraNotMovable` | 要求のもの |
| 11 | 押下が今の状態で許されない（`moves` で `allowed` が `false` の手の刻みを含む） | `PressNotAllowed` | 要求のもの |
| 11 | `frame` の frame が無い | `LiveViewFrameUnavailable` | 要求のもの |
| 11 | `frame` の frame が 262,144 バイトを超える | `LiveViewFrameTooLarge` | 要求のもの |
| 11 | `compositeFrame` の絵が無い | `CompositeFrameUnavailable` | 要求のもの |
| 11 | `compositeFrame` の絵が 262,144 バイトを超える | `CompositeFrameTooLarge` | 要求のもの |
| 12 | 想定外の例外 | `AgentFailure` | 要求のもの |

- 順 11 は、封筒と `payload` の形が全部正しい要求にだけ当てる。順 11 の中は上から順に見る。拒否した要求は状態を変えない。ただし `pressId` は、形が正しく新しい物なら、許された押下でも順 11 の拒否（`CameraNotMovable`・`PressNotAllowed`）を受けた押下でも覚える（同じ要求を 2 回送って違う答えを返さないため。※要確認）
- 拒否の `detail` は `resultCode` ごとに決まった英語の 1 文。v1 にある符号の文は v1 と同じで、増える符号は次のとおり。`CompositeFrameUnavailable` だけは `reason` が付く

| `resultCode` | `detail` |
| --- | --- |
| `CameraNotMovable` | `the camera is the reference camera and is not moved` |
| `UnknownDirection` | `the direction is not in the direction table` |
| `UnknownStepSize` | `the step size is not in the size table` |
| `CompositeFrameUnavailable` | `no composite frame is available` |
| `CompositeFrameTooLarge` | `the composite frame is larger than the limit` |

## 押下

- 押下の表は `StartLive`・`StopLive`・`StepPosition` の 3 つで、Agent のコードに固定する。ファイル・環境変数・引数・パイプの要求から受けない
- `StartLive`・`StopLive` の扱いは v1 と同じ
- `StepPosition` は、Agent が押下を受けた時に、自分の進行役の錠の中でもう一度判断する。WPF のボタンが押せたことも、`state` の `allowed` が `true` だったことも根拠にしない。判断が許さなければ `PressNotAllowed`
- 動かせるのは `hello` の `stepPosition.cameras` のカメラだけ。基準のカメラ（`cameras` の先頭）を動かす頼みは `CameraNotMovable`
- 刻みの量・調整できる範囲・継ぎ目が重なりの外に出る場合の扱いは Agent が決める（#437 の項に従う）。client は量を送らず、範囲を計算しない。範囲の端では、その向き・刻みの `moves[].allowed` が `false` になり、理由の文が付く
- 1 回の押下で動くのは 1 つのカメラの 1 つの刻み。長押しや連打の間引きは client の票で決める（※要確認）
- WPF は、答えが来ない押下を送り直さない。送り直したくなったら、`state` を読み、新しい `pressId` で人の操作としてやり直す
- 手の位置調整はカメラの操作ではなく、Agent の中の位置の更新。コマンドライン・自動操作の入口は無く、人の操作から送る（`AGENTS.md` の ADR-0050 の項）

## 本体に触れる場面

- `hello`・`state`・`frame`・`compositeFrame` は、カメラを開かず、カメラに何も送らない。`StepPosition` もカメラに何も送らない（位置を更新して、絵を描き直すだけ）
- カメラの本体を開く処理は、v1 と同じく `StartLive` の押下を受けた処理の中だけ
- Agent は、起動しただけではライブを始めない。条件ファイルは、ライブを始める時に Agent が自分で決まった場所から読む。パイプの要求・引数・環境変数から受けない（※要確認）

## パスと識別子

v1 と同じ。応答の中身は、alias・状態の符号・数・パスを含まない文・JPEG の base64 だけ。ファイルやフォルダの場所、WPD の機体 ID、シリアルとその digest、PC 名・ユーザー名・年月日・時刻を含めない。条件ファイルの場所と名前も文に書かない。見本はこれらを含まず、試験は応答の全種類にこれらの針が無いことを確かめる。

## client の検証

client は応答を受けたら、封筒と `payload` の項目の過不足に加えて、次を確かめ、1 つでも合わなければ不正な応答として扱う。

- `hello`: `stepPosition.cameras` が `cameras` の先頭を除いた物と同じ。向きと刻みの表が固定の順
- `state`: `cameras`・`presses`・`level` が `hello` の順。`moves` が決まった順と件数。`composite.unconfirmed` が `true`、`rows` の 1 行目が `unconfirmed`。`allowed` と `reason` の関係
- `compositeFrame`: v1 の `frame` と同じ確かめに加えて、`frameNumber` が 1 以上

## 見本

`tests/fixtures/wpd-camera-agent-v2/` に置く。C++ の試験と C# の試験が同じ見本を読む（v1 と同じ置き方）。値はすべて作り物で、実機の値・識別子・日付を含まない。JPEG は 32×16 の作り物（JFIF の 644 バイト）で、`frame` と `compositeFrame` の見本が同じバイト列を使う。`index.json` の項目は v1 と同じで、`movableAliases`・`directions`・`sizes`・`v1Codec` と、前提の `liveStepped` が増える（`tests/fixtures/wpd-camera-agent-v2/README.md`）。

| ファイル | 内容 |
| --- | --- |
| `index.json` | 見本の一覧。限度の値、alias、事例（頼み・答え・符号・前提）、v1 の codec への確かめ |
| `hello`・`state`・`press-start`・`press-stop`・`press-step`・`frame`・`composite-frame` の `*.request.json` と `*.response.json` | 成功の頼みと答え。`state` の答えは `state-idle`・`state-live`・`state-live-stepped`・`state-failed` |
| `frame-unavailable.response.json`・`composite-frame-unavailable.response.json` | 絵が無い時の拒否の答え |
| `refuse-*.request.json`・`refuse-*.response.json` | 拒否される頼みと、その答え |
| `v1-codec-refuses-v2-hello.response.json` | 今の v1 の codec に v2 の `hello` を渡した時の答え |

拒否の見本:

| 事例 | 何を確かめるか | `resultCode` |
| --- | --- | --- |
| `refuse-unknown-operation` | 知らない操作 | `UnsupportedOperation` |
| `refuse-unknown-press` | 表に無い押下の符号 | `UnknownPress` |
| `refuse-unknown-field` | `StartLive` の余分な項目 | `UnexpectedField` |
| `refuse-start-with-step-field` | `StartLive` に `StepPosition` の項目 | `UnexpectedField` |
| `refuse-step-missing-field` | `StepPosition` に `size` が無い | `UnexpectedField` |
| `refuse-composite-frame-unknown-field` | `compositeFrame` の余分な項目 | `UnexpectedField` |
| `refuse-too-large` | 上限を 1 バイト超える要求（上限ちょうどの `state-at-limit` は成功） | `RequestTooLarge` |
| `refuse-step-alias-case` | 大文字小文字だけ違う alias（`cam-b`） | `UnknownCameraAlias` |
| `refuse-step-reference-camera` | 基準のカメラ（`CAM-A`）を動かす頼み | `CameraNotMovable` |
| `refuse-step-unknown-direction`・`refuse-step-direction-case` | 表に無い向き（`forward`）・大文字小文字だけ違う向き（`Left`） | `UnknownDirection` |
| `refuse-step-unknown-size` | 表に無い刻み（`medium`） | `UnknownStepSize` |
| `refuse-step-not-allowed` | 閉じている時の `StepPosition` | `PressNotAllowed` |
| `refuse-step-range-edge` | 調整できる範囲の端で `allowed` が `false` の手の刻み | `PressNotAllowed` |
| `refuse-press-reuse` | 同じ `pressId` の 2 回目 | `PressAlreadySeen` |
| `refuse-wrong-marker` | 別の schema の marker | `WpdDualProtocolRequired` |
| `refuse-v1-schema-hello`・`refuse-v1-schema-step`・`refuse-v1-schema-composite-frame` | v1 の schema の封筒（v1 の操作・段 2 の押下・段 2 の操作） | `WpdDualProtocolRequired` |

## 段 3・4 に向けた余地

- 欄を足す時は v1 と同じく schema の版を改める（v3）。v3 は v2 の欄を全部含む形にして、v2 の見本が v3 の codec でも読めるようにする。段の定数（`hello` の `stage`）と版は、Agent に入れる変更が決める
- 版を改めずに足せる物: 押下（押下の名前と、押下ごとの `payload` の項目の組）、帯の行の `kind`（撮影後の継ぎ目や警告の行、校正の状態の行）、拒否の符号。撮影・撮り直す・出力する・校正を始めるは、新しい押下として足せる形になっている
- 版を改める物: `state` に撮影や校正の状態を運ぶ新しい欄、撮影後の確認の絵を運ぶ新しい操作、`level` の `mark` の値（写真から測る傾きなど）
- 段 3・4 の欄・押下・操作の名前と形は、この文書では決めない

## 実機で確かめていない点

この文書と見本は、コードにもカメラにも当てていない（※未検証）。codec と Agent の実装、およびライブの実機での動きは、段 2 の実装の票と実機の初回で確かめる。

| 点 | 状態 |
| --- | --- |
| 今の v1 の codec が v2 の `hello` を `WpdDualProtocolRequired`（v1 の封筒・要求の `requestId`）で拒むこと | ※未実行。v1 の検査の順をソースで読んだだけ。codec の試験で確かめる |
| `composite.rows` に出す数の種類（映像の継ぎ目のずれが測れないこと、校正の時の継ぎ目の数を出すこと） | ※要確認 |
| 位置の通し番号をライブの始め直しで 0 に戻すか、手の刻みの位置をライブをまたいで持つか | ※要確認（見本は始め直しで 0 に戻す形） |
| 絵に文字を重ねない（未確認の札と数は行の文で出す） | ※要確認 |
| 条件ファイルを Agent が決まった場所から、ライブを始めるたびに読むこと | ※要確認 |
| 手の刻みの量・刻みの上限・押下の間引き | ※未決。見本の量（`1 px・0.01°`・`4 px・0.05°`）は作り物 |
| `PressIdTableFull` の 1,024 件、`cameras` の 8 台、文の 512 バイト、帯の行の 16 行、合成の絵の 256 KiB と 1,024 px | ※仮の値 |
| 手の刻みで拒否した押下の `pressId` も覚えること | ※要確認 |
| schema 名と marker（`WpdDual`） | ※案名 |
