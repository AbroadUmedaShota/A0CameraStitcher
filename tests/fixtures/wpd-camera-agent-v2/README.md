# WPD dual Camera Agent v2 共通試験ベクトル（案）（#351）

`a0.camera-agent.wpd-dual.v2` の頼みと答えの見本。取り決めは `docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V2.md`（案）。v1 の見本（`tests/fixtures/wpd-camera-agent-v1/`）は変えない。v2 の C++ の codec の試験と C# の codec の試験が、この見本を読む予定（codec はまだ無い）。

すべて合成データ。実機の値・機器の識別子・パス・PC 名・日付を含まない。数（継ぎ目の `1.0 px`・`2.0 px`、水準器の `1.0°`・`-2.0°`、刻みの `1 px`・`4 px`）は切りのよい作り物の値で、測った値ではない。`pressId` は `abab…`・`cdcd…` のように 2 文字を繰り返した見て分かる作り物で、押下ごとに別の値にしてある。

`frame.response.json` と `composite-frame.response.json` の JPEG は、同じ 32×16 の作り物（644 バイト。左半分と右半分を別の灰色で塗っただけ。JFIF のみで、EXIF・ICC・注記なし）で、写真ではない。2 つの答えは同じバイト列を持つ。

`index.json` が一覧で、事例ごとに頼み・答え・`resultCode`・Agent の前提を持つ。v1 の `index.json` に加えて次の項目がある。

| 項目 | 意味 |
| --- | --- |
| `movableAliases` | 動かせるカメラ。`hello` の `cameras` の先頭（基準のカメラ）を除いた物 |
| `directions`・`sizes` | 手で動かす向きと刻みの表（順も固定） |
| `limits` | v1 の限度に、合成の絵・文・行の数の限度を足した物 |
| `preconditions` | v1 の `idle`・`live`・`failed` に、`liveStepped`（手の刻みを使った後）を足した物 |
| `v1Codec` | 今の v1 の codec に v2 の頼みを渡した時の答え。`accept` の頼みはどれも、v1 の封筒の `WpdDualProtocolRequired` で拒まれ、答えの `requestId` は頼みのもの |

64 KiB を超える頼みはファイルに置かず、`requestSynthesis` で `state.request.json` の末尾に空白を足して作る（v1 と同じ）。

`state-live-stepped.response.json` の `composite.frameNumber`・`placement.serial` は、`composite-frame.response.json` の `frameNumber`・`placementSerial` と同じ値にしてある（同じ時点の見本）。
