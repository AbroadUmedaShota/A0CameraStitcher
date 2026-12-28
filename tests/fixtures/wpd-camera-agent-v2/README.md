# WPD dual Camera Agent v2 共通試験ベクトル（案）（#351）

`a0.camera-agent.wpd-dual.v2` の頼みと答えの見本。取り決めは `docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V2.md`（案）。v1 の見本（`tests/fixtures/wpd-camera-agent-v1/`）は変えない。v2 の C++ の codec の試験と C# の codec の試験が、この見本を同じ index から読み、同じ符号で判断する。

すべて合成データ。実機の値・機器の識別子・パス・PC 名・日付を含まない。数（水準器の `1.0°`・`-2.0°`、手で入れた量の `+8 px` など）は切りのよい作り物の値で、測った値ではない。刻みの量（`4 px・0.05°`・`12 px・0.2°`・`1 px・0.05°`）と継ぎ目の線の数（`約 0.11 mm（1 px）`）は、公開の決まりの数をそのまま使った。`pressId` は、v1 の決めで 32 桁の 16 進数なので、`abab…`・`cdcd…` のように 2 文字を繰り返した、見て分かる作り物にした（数字を含まない）。押下ごとに別の値で、`refuse-press-reuse` だけが `press-step` と同じ値を使う。

`frame.response.json` と `composite-frame.response.json` の JPEG は、同じ 32×16 の作り物（644 バイト。左半分と右半分を別の灰色で塗っただけ。JFIF のみで、EXIF・ICC・注記なし）で、写真ではない。2 つの答えは同じバイト列を持つ。

`index.json` が一覧で、事例ごとに頼み・答え・`resultCode`・Agent の前提を持つ。v1 の `index.json` に加えて次の項目がある。

| 項目 | 意味 |
| --- | --- |
| `movableAliases` | 動かせるカメラの alias。`hello` の `cameras` の先頭（基準のカメラ）を除いた物。`hello` の `stepPosition.cameras` は、この alias だけの並び。画面に出す位置の言葉は条件で変わるので `hello` に置かず、`state` の `stepPosition.cameras` に `{alias, text}`（`text` は alias を書かない）で置く。`state` の `level[].position` も同じ約束の言葉 |
| `directions`・`sizes` | 手で動かす向きと刻みの表（順も固定）。刻みは `fine`・`coarse`・`pixel` の 3 つ（`pixel` は #471 で後ろに足した最小の刻み） |
| `limits` | v1 の限度に、合成の絵・文・行の数の限度を足した物 |
| `preconditions` | `initial`（起動直後）・`idle`（前のライブで手で直した位置を持ったまま停止）・`live`・`liveStepped`（手の刻みを使った後）・`liveNotBuilt`（今の位置の絵を作れない）・`liveChecking`（手の確かめの途中）・`failed` |
| `refusalDetails` | `refusal-details.json`。21 個の拒む符号と、符号ごとに決まった 1 文（`detail`）の一覧。見本の拒む答えが無い符号も含む。C++ の codec と C# の codec の試験が、それぞれの表をこの一覧と全件突き合わせる |
| `v1Codec` | 今の v1 の codec に v2 の頼みを渡した時の答え。`accept` の頼みはどれも、v1 の封筒の `WpdDualProtocolRequired` で拒まれ、答えの `requestId` は頼みのもの |

64 KiB を超える頼みはファイルに置かず、`requestSynthesis` で `state.request.json` の末尾に空白を足して作る（v1 と同じ）。

組になっている見本:

- `state-live-stepped.response.json` の `composite.frameNumber`・`placement.serial` は、`composite-frame.response.json` の `frameNumber`・`placementSerial` と同じ値（同じ時点）
- `press-step-at-edge`（範囲の端の押下。`PressAccepted`）の後の `state-live-hand-refused`: `placement.serial` は変わらず、`handNotice` 行が結果を言う
- `state-live-not-built`: `placement.serial` が 3 で、絵は `composite-frame` と同じ番号（serial 2）のまま
