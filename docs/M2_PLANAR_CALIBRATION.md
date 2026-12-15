# 平置きのチャートだけから歪みと文書面の写像を求める（#374）

#367 の段 2（#351 R4）。吊り下げリグではカメラを動かせず、チャートを傾ける道具も無い。図面は常に机に平らに置くので、チャートも机に平らに置いたまま位置だけ変えて撮り、その写真から各カメラのレンズ歪みと「文書の面 → 画像」の写像を求める。出力は既存の rig profile v2 の draft と詳細な報告で、承認された校正（#45・#43）ではない。

撮影の手順は [校正撮影の手順](CALIBRATION_CAPTURE_PROCEDURE.md) の「平置きの手順」の節。傾ける手順（[レンズ推定](M2_CALIBRATION_LENS.md) と [固定文書写像](M2_REFERENCE_DOCUMENT_MAPPING.md)）は代替として残る。

## 1. モデル

カメラ c、view j のチャート点 (x, y) mm から画素 (u, v) まで:

```text
文書 (X, Y)        = R(θ_j) (x, y) + (tx_j, ty_j)          置き方 j の平面内の剛体変換
歪みなしの画素 (U, V) = H_c (X, Y, 1)                          3 × 3、h22 = 1
正規化 (x_n, y_n)  = ((U − cx) / fx, (V − cy) / fy)           K_nom
画素 (u, v)        = K_nom · BrownConrady(x_n, y_n)            既存の 5 係数の式
```

- 合成に要るのは文書の面から画像への写像で、奥行き方向の内部パラメータ（焦点距離そのもの）は要らない。K は推定しない
- K_nom は公称値から作る: fx = f × 幅 px / センサー幅 mm、fy = f × 高さ px / センサー高さ mm、主点は標本格子の中心 ((幅 − 1) / 2, (高さ − 1) / 2)、skew 0。歪みの式と物理性の検査は `calibration_lens_model.hpp` のものをそのまま使う
- 真の焦点距離と主点が公称値とずれると、係数はその分だけ別の値になるが、写像（文書 → 画素）は合う。係数を他のレンズや他の K と比べない
- 文書の座標は、重なる範囲に置いた置き方（両台に写る view）で決める。その置き方を T = I とし、チャートの座標（原点はチャートの用紙の左上の角、`chartPoints` の (0, 0)）とチャートの軸をそのまま文書の座標と軸にする。F-000-000 は原点ではなく、その節点の座標（A3 縦で (28.5, 20) mm）にある。2 台はこの置き方だけを共有する
- profile に書くときは、job の `overlapPlacement`（重なりのチャートが用紙のどこにあるか）で用紙の座標に移す

## 2. 未知数と最適化

| 未知数 | 数 |
| --- | --- |
| H_c（h22 = 1） | カメラごとに 8 |
| 歪み k1 k2 k3 p1 p2 | カメラごとに 5 |
| 置き方 (θ, tx, ty) | training の view ごとに 3（重なりの view は T = I で 0） |

2 台が共有するのは T = I に固定した重なりの置き方だけなので、2 台の問題は厳密に分かれる。カメラごとに 1 回の Levenberg–Marquardt で、H_c・5 係数・全 training view の置き方を同時に最小化する（raw 画素の再投影誤差の二乗和）。

- 初期値: 重なりの view の DLT（チャート → 画素、段階 2 と同じ Hartley 正規化と Jacobi）を H_c に、各 training view の DLT に H_c⁻¹ を掛けて最も近い剛体変換を置き方に、歪みは 0。乱数なし
- 反復: 既存のレンズ推定と同じ LM（`calibration_levenberg_marquardt.hpp` に切り出して共用。Marquardt の対角スケーリング、Cholesky、減衰 ×10 / ÷10）。止まる条件も同じ: コストの相対減少、ステップの相対の大きさ、反復の上限（試したステップを全部数える）、数値の失敗。ステップの大きさは H・5 係数・並進のノルムに対して測り、角度は入れない
- 物理性: 収束した値で 1 回だけ判定する。fit に使った点の範囲で `MinimumRadialSlope` > 0 と `DistortionJacobianDeterminant` > 0、H_c の行列式が厳密に 0 でないこと。落ちたら profile を出さない（`invalid-distortion`）
- validation の view は学習に使わない。H_c と 5 係数を固定して、`posePointIds` に置き方 (θ, tx, ty) だけを合わせ（初期値は歪みを除いた画素の DLT）、`measurementPointIds` の残差を測る
- 直線性: チャートの同じ行・同じ列の点（3 点以上）に、検出した画素と、推定した歪みを除いた画素のそれぞれで直線を当て、直線からの距離を出す。H は直線を直線に写すので、歪みを除いた後に曲がりが残れば歪みの推定が合っていない。validation の view では学習に使っていない点で確かめることになる

推定器は STL だけで、OpenCV・Win32・生成器・profile reader に依存しない（`a0_m2_planar_calibration`、CMake の依存検査あり）。

## 3. job（`a0.planar-calibration-job.v1`）

全キー必須（`distortionCoefficients` と `edgeMarginPixels` だけ任意）、未知キー・型違いを拒否し、数値の既定値を補わない。64 KiB、深さ 8 以下。例は [samples/public/planar-calibration-job.v1.example.json](../samples/public/planar-calibration-job.v1.example.json)（架空の値。実機の条件ではない）。

| キー | 中身 |
| --- | --- |
| `profileId`・`provenanceId`・`measuredAt` | 既存の draft job と同じ。`measuredAt` は session の観測確定時刻以降 |
| `documentPlane` | `orientation`（`landscape`/`portrait`）と `cameraOrder`（`CAM-A-left-CAM-B-right`/`CAM-A-top-CAM-B-bottom`） |
| `overlapViews` | `CAM-A`・`CAM-B` それぞれの重なりの view の ID。session で role が `reference` の view であること |
| `overlapPlacement` | 重なりのチャートの用紙上の位置。既存の `referencePlacement` と同じ向き: `chart = R(angleRadians) × document + (translationXMm, translationYMm)`。全部 0 なら用紙の座標 = 重なりのチャートの座標で、用紙の原点はチャートの用紙の左上の角（F-000-000 は A3 縦で (28.5, 20) mm）。`coplanarConfirmed`（真偽値）は、重なりのチャートを紙のまま文書の面（机）に直に置いたという申告で、`referencePlacement` の同名の欄と同じ。false なら profile を出さない（`overlap-placement-invalid`）。true にしても同じ平面にあることを証明したとは扱わない |
| `seamOutputDpi` | 報告の継ぎ目の食い違いを出力の画素に直す DPI（整数、1〜65535、`outputRaster.dpi` と同じ範囲）。報告にだけ使い、profile の `outputRaster` は null のまま |
| `nominalCameras` | カメラごとの `focalLengthMm`（レンズの公称値）、`sensorWidthMm`・`sensorHeightMm`（保存された向きの幅と高さ）。0 より大きく 10000 以下 |
| `numericalPolicy` | `minimumTrainingViews`（1〜128、重なりの view は数えない）、`maxIterations`（1〜1000）、`relativeCostTolerance`・`relativeStepTolerance`（0〜1 の開区間）、`initialDamping`（> 0）、`maxUndistortionIterations`（1〜1000）、`undistortionTolerancePixels`（> 0）。後の 2 つは直線性の検査で歪みを除くときにだけ使う |

| `distortionCoefficients`（任意） | 解く歪みの係数の名前の配列。`"k1"` `"k2"` `"k3"` `"p1"` `"p2"` を各 1 回まで、順序は問わない。`[]` は歪みを解かない。名前に無い係数は 0 に固定する（解かない）。2 台とも同じ選択。キーが無い、または 5 つ全部なら従来の 5 係数で、profile と報告のバイト列は選択の機能が入る前と同じ |
| `edgeMarginPixels`（任意） | 画像の縁から、この画素数より近い観測点を fit から外す（0 以上、100000 以下）。縁までの距離は、その view の画像の 4 辺のうち一番近い辺まで（画素の中心は 0〜幅−1、0〜高さ−1）で、この値より小さい点を外す。fit に使う training と重なりの view の `usedPointIds` だけに当てる。validation の view（`posePointIds`・`measurementPointIds`）、継ぎ目の測定、直線性の `heldOut` は全点のまま。外す点は「重みを下げる」ではなく「外す」だけ。2 台とも同じ値。キーが無い、または 0 なら、全点を使う従来の推定で、profile と報告のバイト列はこの機能が入る前と同じ |

選択で減らした模型でも profile の書式は変わらない（schema は 5 係数固定。固定した係数は 0 と書く）。解いていない係数があることは profile からは分からず、報告の `distortionModel` に残る（次節）。

数値 policy は停止条件で、光学の合格線ではない。既存の draft job の `relativeSingularCutoff`（段階 2 の閉じた式で使う）は、この推定器に段階 2 が無いので持たない。`rigMeasurements` も持たない（profile では null。公称の焦点距離は測った値ではないので `lensFocalLengthMm` に入れない）。

## 4. 出力

`A0CameraStitcher.DraftCalibrator.exe --session <session.json> --planar-job <job.json> --output <新しいフォルダ>` が、既存の reference-pair 経路（`--job`）と同じ書き方で `profile.json` と `calibration-report.json` を出す。`--job` と `--planar-job` は一方だけ。exit 0: draft、3: 報告だけ（profile なし）、2: 入力か IO の誤り。

### profile（既存の rig profile v2、`status: draft`）

| 欄 | 中身 |
| --- | --- |
| `cameras.*.projection.intrinsics` | K_nom |
| `cameras.*.projection.distortion` | 推定した 5 係数 |
| `cameras.*.projection.documentToImage` | H_c × (用紙 → 重なりのチャート)。用紙 mm → 歪みなしの画素、h22 = 1 |
| `calibration.method` | `chart-fiducial-planar`（v2 の定数） |
| `calibration.tool.toolId` | `a0-planar-calibrator`。この tool は常に公称の K を使う |
| `calibration.inputSha256` | 両台の重なりの view の画像ハッシュ（文書の座標を決めた画像） |
| `calibration.fitResidualPixels` | training と重なりの view の、fit に使った点の rms と max |
| `calibration.rigMeasurements`、`outputRaster`、`correctionEnvelope`、`qualityContract`、`approval`、`physicalIdentity` | null |

K が公称値であることを書く欄は profile v2 に無い。v2 の形（ADR-0034、[rig-profile-v2](design/rig-profile-v2.md)）を変えないため、profile では tool ID で区別し、詳細は報告に書く。v2 に欄を足すかは承認された profile（#45）を作るときに決める（※所有者判断）。

### 報告（`a0.planar-calibration-report.v1`）

`result`（`draft-produced`/`no-profile`）、`rejection`（`unsupported-image-dimensions`、`planar-calibration-unavailable`、`validation-not-evaluated`、`overlap-placement-invalid`、`profile-metadata-invalid`）、`profileFingerprintSha256`、`sessionSha256` と session そのもの、`numericalPolicy`、`model`、`distortionModel`（`distortionCoefficients` で係数を減らした時だけ。`solvedCoefficients` と `fixedToZeroCoefficients`）、`edgeMargin`（`edgeMarginPixels` が 0 より大きい時だけ。`marginPixels` と、カメラごとに外した fit の点の数 `excludedFitPoints`）、`intrinsicsSource: "nominal-not-estimated"`、`nominalCameras`（宣言値と、そこから作った K）、`overlapViews`、`overlapPlacement`、`documentPlane`、`quality: "not-assessed"`。

`cameras[]` はカメラごとに:

- `status`（`planar-calibration-estimated` ほか、ヘッダ `planar_calibration.hpp` の一覧）、`nominalIntrinsics`、`solver`（反復数、受け入れたステップ数、初期と最後のコスト、止まった理由）、`distortion`
- `overlapChartToImage`（重なりのチャート座標での H_c）と `documentToImage`（profile と同じ、用紙の座標）
- `distortionCheck`（fit した点の最大 r²、そこまでの半径方向の傾きの最小、歪みのヤコビアンの行列式の最小）
- `fitResidual`（training と重なり）、`overlapResidual`、`heldOutCoverage`、`heldOutResidual`（validation の `measurementPointIds`）
- `straightness.fit`・`straightness.heldOut` のそれぞれ `raw` と `undistorted`（rms、max、行と列の数、点の数）
- `views[]`: view ごとの role、重なりかどうか、`outcome`、置き方（重なりは 0, 0, 0）、残差、validation の LM の記録、直線性
- `coverage`: `imageCornerRadiusSquared`（画像の隅の画素の中心 (0, 0) を K_nom で正規化した r²。主点が画像の中心なので 4 隅で同じ）と `fitPointCells`（training と重なりの view の `usedPointIds` を、raw 画像を 4 × 4 に分けたセルごとに数えた 4 行 4 列。上の行から、各行は左から。列は floor(4 (u + 0.5) / 幅)、行は floor(4 (v + 0.5) / 高さ)）。`distortionCheck.maxRadiusSquared`（fit した点の r² の最大）が隅の r² より小さいほど、隅は外挿になる。ただし隅の r² は raw 画像の画素（歪みが乗った側）を正規化した値、`maxRadiusSquared` は歪みを除いた正規化点の値なので、そのままの大小は目安

`seam`（`overlapPlacement` は `coplanarConfirmed` も載せる）:

- 重なりの 2 つの view の両方で検出された節点ごとに、各カメラの画素から歪みを除き（K_nom、5 係数、policy の `maxUndistortionIterations`・`undistortionTolerancePixels`）、`overlapChartToImage` の逆で重なりのチャートの mm に戻し、A と B の位置の差の長さを取る
- `overlap`: 推定した写像そのもので測る。重なりの view は fit に入っているので、標本内の値
- `checkerboardHeldOut`: 重なりの view の節点を市松に分け（チャートの x_mm と y_mm の異なる値の順位の和が偶数か奇数か）、偶数の側だけを重なりの view の fit に使って 2 台を推定し直し（training と validation は同じ）、奇数の側で測る。この推定し直しは報告のためだけで、profile には使わない
- それぞれ `outcome`（`measured`、`camera-not-estimated`、`no-common-points`、`numerical-failure`）、`pointCount`、`meanMm`・`p95Mm`・`maxMm`（p95 は小さい方から ceil(0.95 n) 番目）、`meanOutputPixels`・`p95OutputPixels`・`maxOutputPixels`（mm × `outputDpi` / 25.4）。合否は付けない（#386 のゲート）

profile が出るのは、両台が `planar-calibration-estimated` で、両台の validation がすべて評価できたときだけ。残差・直線性にはどの合格線も当てない。合格線は所有者が決める（#367 段 4）。

## 5. 1 コマンドで流す

```powershell
pwsh -NoProfile -File scripts/Invoke-DraftCalibrationPipeline.ps1 -Planar `
  -DetectionJob <画像の隣にあるdetection-job.json> `
  -CalibrationJob <planar-calibration-job.json> `
  -DetectorExecutable build/reference/Release/A0CameraStitcher.FiducialDetector.exe `
  -CalibratorExecutable build/reference/Release/A0CameraStitcher.DraftCalibrator.exe `
  -OutputDirectory <親が存在する新規出力フォルダ>
```

`-Planar` を付けると、検出の後に `--planar-job` で推定し、報告の schema を `a0.planar-calibration-report.v1` として確かめる。`pipeline-report.json` の `calibrationKind` が `planar-nominal-k` になる。それ以外（読み取りロック、snapshot、ハッシュの一覧、exit code）は [校正コマンド](M2_CALIBRATION_COMMAND.md) と同じ。

出来た draft は `StitchEval --profile-file` で読める（既存の評価用の読み込みと同じ検査）。

## 6. 試験

```powershell
cmake -S . -B build/planar -G "Visual Studio 17 2022" -A x64 -DA0_BUILD_DRAFT_CALIBRATOR=ON -DA0_BUILD_STITCH_EVAL=ON -DBUILD_TESTING=ON
cmake --build build/planar --config Release --target m2_planar_calibration_contracts -- /m:1 /nodeReuse:false
ctest --test-dir build/planar -C Release -j 1 -R '^m2_planar_calibration_contracts$' --output-on-failure
```

`tests/planar_calibration_tests.cpp`。観測は人工の生成器（`a0_m2_synthetic_pair` の `ProjectDocumentPoint`、画像を描くのと同じ式）で作る。推定器は真の値を見ない。

- 構成: D810 の寸法、公称 50 mm・35.9 × 24.0 mm。2 台とも 90° 回した向きで約 7 px/mm、面内で少し回し（0.4°、−0.7°）、机に対して少し傾けた H。歪みは CAM-A (k1, k2, k3, p1, p2) = (−0.045, 0.09, −0.06, 1.5e−4, −2e−4)、CAM-B (−0.052, 0.11, −0.08, −1e−4, 1.2e−4)。チャートは 11 × 15 節点、ピッチ 20 mm。各カメラに training 5（範囲の中央と四隅、少しずつ回す）、validation 1、重なり 1（2 台で同じ置き方）。画像の縁から 20 px 以内の点は使わない
- 真の K = 公称の K、揺らぎなし: 5 係数が既知の値から 1e−6 以内、H と写像全体（文書 → raw 画素）が範囲内の約 2400 点で 1e−4 px 以内、validation の残差が 1 px 未満、歪みを除いた後の行と列が直線（1e−4 px）、profile v2 の読み込みと評価用の描画が通る、同じ入力で同じバイト列、`--planar-job` の exe が同じバイト列を書く
- 公称の K がずれた場合: 真の焦点距離を 1 % 長く、主点を (±12, −8) px ずらし、画素に ±0.1 px の決まった揺らぎを足す。係数は比べず、validation の残差と写像の差が 1 px 未満であることを確かめる
- 拒否: 未知のキー、欠けたキー、別の schema、不正な policy、文字列の数値、焦点距離 0、重なりの view が reference でない・別のカメラ・無い、training が足りない、validation が無い、`measuredAt` が観測より前、`coplanarConfirmed` が false・欠けている・文字列、`seamOutputDpi` が欠けている・0・65536・小数・文字列
- 継ぎ目と覆う範囲: 真の写像では `seam.overlap` と `seam.checkerboardHeldOut` がほぼ 0（1e−6 mm）で、点の数が両台で検出された節点（市松は奇数の側）の数と一致する。CAM-B の写像に既知のずれを入れて `MeasureOverlapSeam` で測ると、0.5 mm の平行移動はすべての点で 0.5 mm、原点まわりの 0.1 % の拡大は試験の中で節点の座標から求めた平均・p95・最大と一致する（1e−6 mm）。`fitPointCells` は試験の中で session から数えた値と一致し、合計が `fitResidual` の点の数と同じ。隅の r² は公称の K の式と一致する

- 係数の選択（`distortionCoefficients`）: 真のレンズが選んだ係数だけを持つ人工の観測（`k1,k2` / `k1` / `k1,k2,p1,p2`（指定順は `p2,k2,k1,p1`）/ `[]`）で、解いた係数が 1e−6 以内で戻り、解かない係数が厳密に 0 のまま、validation の残差が 1e−4 px 未満。5 係数のレンズに `k1` だけを選ぶと残りは 0 のままで、模型の誤りが fit の残差に出る。キー無しと 5 つ全部を並べた job が profile・報告ともに同じバイト列で、キー無しの報告に `distortionModel` が無い。未知の名前・重複・大文字・配列でない値・配列の中の数値・選択の隣の未知キーを拒否
- 縁の余白（`edgeMarginPixels`）: 0 とキー無しが profile・報告ともに同じバイト列で、キー無しの報告に `edgeMargin` が無い。正確な観測に 300 px を当てると、報告の `excludedFitPoints` が試験の中で session から数えた縁の点の数（カメラごと）と一致し、fit の点の数と 4 × 4 のセルの合計が使った点の数になり、係数は 1e−6 以内で戻る。training と重なりの view の縁から 150 px 以内の点だけを右へ 6 px・下へ 4 px ずらした観測では、余白なしだと fit の rms が 1.8 px 前後、170 px を当てると fit の rms が 1e−6 px 未満、validation の残差が 1e−4 px 未満で係数が戻る。余白が画像の半分を超えて全点を外すと profile の無い報告になる（落ちない）。負・文字列・配列・null・真偽値・100001・1e30 と、余白の隣の未知キーを拒否。2 つの任意キーは同時に指定できる

試験の閾値（1e−6、1e−4 px、1 px、0.1 mm）は試験の入力で、実写の合格線ではない。実行した結果（Release は 152 チェック・失敗 0（2026-11-10）。係数の選択の試験を足す前は 71、縁の余白の試験を足す前は 120。Debug は未実行）:

| 項目 | CAM-A | CAM-B |
| --- | --- | --- |
| 係数の差の最大（k3） | 3.6e−12 | 8.3e−12 |
| H の要素の相対差の最大 | 1.9e−13 | 2.0e−12 |
| 写像の差の最大（raw 画素、2491 点 / 2438 点） | 7.5e−12 px | 2.2e−11 px |
| validation の残差 rms | 2.0e−12 px | 5.2e−12 px |
| 直線性 rms（検出した画素 → 歪みを除いた画素） | 0.081 → 4.0e−11 px | 0.091 → 3.9e−11 px |
| 公称の K がずれた場合: validation の残差 rms / 写像の差の最大 | 0.071 px / 0.049 px | 0.072 px / 0.065 px |
| fit に使った点の 4 × 4 セル（上の行から） | 105 8 9 114 / 26 44 43 25 / 25 70 75 23 / 115 62 65 116 | 114 64 62 113 / 26 75 68 22 / 20 46 43 21 / 113 8 11 110 |
| 隅の r² / fit した点の r² の最大 | 0.186 / 0.182 | 0.186 / 0.182 |

| 継ぎ目の食い違い（2 台で共通） | 点の数 | 最大 |
| --- | --- | --- |
| `seam.overlap`（真の K） | 165 | 6.0e−13 mm |
| `seam.checkerboardHeldOut`（真の K） | 82 | 8.6e−13 mm |
| 公称の K がずれた場合: `overlap` / `checkerboardHeldOut` | 165 / 82 | 0.027 mm / 0.027 mm |

### 画像から StitchEval まで（手で流す確認）

試験の exe に `--write-fixture <新しいフォルダ>` を渡すと、上の構成の `session.json`・`job.json`、同じ真の 2 台で A0 の人工チャートを描く生成器の spec（`pair-spec.json`）、真の K・歪み・H を入れた profile（`truth-profile.json`）を書く。

```powershell
build/planar/Release/m2_planar_calibration_contracts.exe --write-fixture <f>
build/planar/Release/A0CameraStitcher.DraftCalibrator.exe --session <f>/session.json --planar-job <f>/job.json --output <d>
build/planar/Release/A0CameraStitcher.SyntheticPairGenerator.exe --spec <f>/pair-spec.json --output <p>
build/planar/Release/A0CameraStitcher.StitchEval.exe --profile-file <d>/profile.json --camera-a <p>/CAM-A/original.jpg --camera-b <p>/CAM-B/original.jpg `
  --product-root <空のフォルダ> --output-directory <e> --left-um 40000 --top-um 20000 --right-um 1150000 --bottom-um 820000 `
  --dpi 50 --width-pixels 2186 --height-pixels 1575 --resampling bilinear
```

推定した draft と `truth-profile.json` のそれぞれで StitchEval を流すと、どちらも exit 0（`result=evaluated`）で、`evaluation.jpg` の SHA-256 が一致した（同じバイト列）。用紙の全体（0〜1189 mm）を指定すると、この人工の構成では 2 台とも写さない左右の端が残り、真の profile でも `render-failed` になる。

## 7. 限界（※要確認）

- 人工の観測だけの結果。実写の検出誤差、紙の浮きとたわみ、印刷の倍率、ピントの位置による歪みの変化は入っていない。実写は #374 の検証方法（所有者の GO の後）で確かめる
- 机が平らでないと、置き方ごとに面がずれ、H と歪みに混ざる。紙は机に直に置く（板に貼ったチャートは厚みの分だけ面が変わるので使わない）
- 範囲の縁と隅に点が無いと、そこでの歪みは外挿になる。四隅の置き方が要る。どこに点が無いかは報告の `coverage` で見る
- 継ぎ目の食い違いは、重なりの view に写った範囲でしか測れない。`overlap` は fit に入った点での値で、`checkerboardHeldOut` も同じ view の隣の節点なので、継ぎ目の帯の上端と下端や、重なりの view が覆わない所の食い違いは表さない。帯の端にまたがせた置き方で測るのは #385 の撮り足し
- 物理性で落ちる（`invalid-distortion`）経路は、人工の正常な観測からは起きないので、この試験では通っていない。判定の式は既存のレンズ推定と同じものを使っている
- 公称の K を使うので、係数そのものは真のレンズの係数ではない。profile の K と係数は組で使う

## 8. 係数を減らした模型の比較（道具）

`scripts/Compare-PlanarDistortionModels.ps1`（PowerShell 7.5 以上）。同じ session と job に対して、`distortionCoefficients` を変えた模型ごとに `DraftCalibrator` を流し（`-EdgeMarginPixels` で全模型に縁の余白を足せる。外した点の数は模型ごとに `edgeExcludedFitPoints` に残る。`-ExcludeViews` は名指しした view を session から外してから流す）、報告から継ぎ目・残差・直線性・係数を表にする。模型の名前は解く係数をハイフンでつないだもの（`none`、`k1`、`k1-k2`、`k1-k2-k3`、`k1-k2-p1-p2`、`k1-k2-k3-p1-p2`。係数は k1 k2 k3 p1 p2 の順。5 つ全部の模型は選択キー無しで流す）。

```powershell
pwsh -NoProfile -File scripts/Compare-PlanarDistortionModels.ps1 -Session <session.json> -PlanarJob <planar-calibration-job.json> `
  -CalibratorExecutable <A0CameraStitcher.DraftCalibrator.exe> -OutputDirectory <git の作業ツリーの外のフォルダ>
```

出力は `<模型名>\draft\profile.json`・`calibration-report.json` と `comparison.json`。実写の session と報告を含むので、出力先が git の作業ツリーの中なら拒否する。設定フォルダには何も書かない。`comparison.json` には報告に無い次の 2 つが入る。合格線は付けない。

- `seamBand`: 両台の重なりの view で検出された節点を、帯の軸（`CAM-A-left-CAM-B-right` なら用紙の y）で等幅に `-Bands` 個（既定 3）に分け、各部分の点数・位置の平均・食い違い（平均・p95・最大、出力 px）・A から B を引いた符号付きの平均（dx・dy）を出す。計算は報告の `seam.overlap` と同じ式で、全体の平均・p95・最大の報告との差（`reportOverlapDifference`）を一緒に記録する。測れるのは重なりの view が写した範囲だけ
- `leaveOneOut`（`-SkipLeaveOneOut` で省略）: カメラごと・training の view ごとに、その view とそのカメラの validation の view の役割を入れ替え（validation だった view は検出した全点で training に、training だった view は検出した全点を市松で pose と measurement に分けて validation に）、同じ模型で当て直す。係数、入れ替えた view の held-out 残差、継ぎ目、写像の揺れ（画面全体の 9 × 7 の格子の raw 画素が用紙の上でどれだけ動くか。元の役割の当て直しとの差、出力 px）を記録し、`leaveOneOutSummary` に平均・最小・最大・幅を出す

試験は `tests/planar_model_compare_tests.ps1`（CTest 名 `m2_planar_model_compare`）。人工の観測（5 係数すべてを持つレンズ）で、5 係数の模型が既知の値に戻ること、帯の計算が報告の継ぎ目と一致すること、入れ替えた当て直しでも係数と写像が動かないこと、減らした模型で固定した係数が 0 のままで模型の誤りが残差に出ること、5 係数の模型の出力が選択なしの実行とバイト一致すること、不正な模型名と作業ツリーの中の出力先を拒否することを確かめる。
