# WPD dual Camera Agent v1 共通試験ベクトル（#351）

`a0.camera-agent.wpd-dual.v1` の頼みと答えの見本。取り決めは `docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V1.md`。C++ の codec の試験と C# の codec の試験が、同じ見本を読む。

すべて合成データ。実機の値・機器の識別子・パス・PC 名・日付を含まない。`frame.response.json` の JPEG は 16×16 の作り物（JFIF のみ、EXIF・ICC・注記なし）で、写真ではない。`pressId` は `1111…`・`2222…` のように見て分かる作り物の値にした。

`index.json` が一覧で、事例ごとに頼み・答え・`resultCode`・Agent の前提を持つ。64 KiB を超える頼みはファイルに置かず、`requestSynthesis` で `state.request.json` の末尾に空白を足して作る。
