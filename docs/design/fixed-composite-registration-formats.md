# 固定の合成条件 v3 と報告 v8・v9・v10・v11・v12・v13 の書式

Issue #417（撮影ごとに図面の中身で左右のカメラの継ぎ目を合わせる）で、複数の実装が同時に書く条件 v3 と報告 v8 の欄を 1 か所に固めた表。設計の正本は `fixed-composite-registration.md` の 11 節（11.9 の配線、11.17 の警告、11.19〜11.22、11.25、11.27）。この文書は欄の名前・型・単位・必須か・埋める担当・予約かを決めるだけで、処理の説明は設計に任せる。実測の値、機体の識別子、パス、作業の日付は書かない。

状態: 「v3 と v8 は main に入るまで凍結しない」は、v8 が main に入る前の決まり。v8 は main に入ったので、その後の変更は報告 v9（4.13）にした（#437。v8 の読み手は残す）。G1・G2 の写像の紙面の意味を変える変更は報告 v10（4.14）にした（#434。v8・v9 の読み手は残す）。写真の直しなどの欄を足す変更は報告 v11（4.15）にした（#437。v8〜v10 の読み手は残す）。警告の符号を 1 つ足す変更は報告 v12（4.17）、後から調べ直すための数を 3 つ足す変更は報告 v13（4.18）にした（#456。どちらも v8〜の読み手は残す）。今、撮影の道が書くのは v13。表の中身は、設計の追補（11.16 以降）と所有者の決定（12 項）に合わせてある。所有者の確認済み: 古い試し撮りの記録（この書式より前の v8）は読めなくてよい。版は上げず、欄を省略可にもしない。v3 の `basePose` が `registration.envelope` の内にあることは手直し（`manual-adjustment`）の書き込みと読み込みでは求めず、条件を撮影やライブの C に使う読み手が求める。

## 1. 欄を足す時の決まり

1. 欄を足す・変える時は、書き手、読み手、試験の組み立て関数（`tests/registration_fixtures.hpp`）、この文書を同じ commit で変える。統合は tech_lead が行う
2. 読み手は厳格。未知の欄、重複した欄、欠けた欄、型の違いを拒否する。欄は省かない。「当てない」「まだ無い」は null で書く。例外が 1 つある。条件 v3 の `registration.photoCorrection` は任意の欄で、無い時は欄ごと書かない（null では書かず、null は読み手が拒否する）。欄が無い事は「写真からの直しを働かせない」の意味。欄の無い条件は、この欄を足す前と同じバイトで読み書きする
3. 消費する担当が出た欄は、名前・型・単位の意味を変えない。意味を変える時は新しい名前の欄を足し、古い欄を同じ commit で全員から消す
4. 単位のある数の欄は名前に単位を付ける（`Mm`・`Px`・`Deg`・`Percent`）
5. 数は有限で、丸めない。書き方は 2 節
6. 符号（列挙）は kebab-case の文字列。符号を足す時は、書き手、読み手、TXT の文、試験を同じ commit で足す
7. 試験は v3・v8 の文字列を直書きせず、`registration_fixtures.hpp` の関数を通す
8. main に入った後の変更は新しい版（v4・v9）にし、古い読み手を残す。別の版を並べて作らない（設計 11.15 の「版の分かれ」）。例外として、閉じた符号の欄に符号を足すだけの変更は版を上げない。その時は次の 4 つを同じ commit で満たす。(a) 既にある欄の名前・型・単位・意味と、既にある符号の意味を変えない。新しい符号が使う欄は既にある欄だけ。(b) 古い読み手は知らない符号を拒否し、使う側は当てない・合成しない・原画像を残す側に倒れる。これを知らない符号を入れた試験の入力で確かめる。(c) 新しい読み手は今あるファイルを前と同じに読み、既存の試験が試験のコードを変えずに通る。(d) 足した符号と、それを読めない版の境目を表の注に書く。もう 1 つの例外として、任意の欄を 1 つ足すだけの変更は版を上げない。その時は次の 5 つを同じ commit で満たす。(a) 欄の無い今あるファイルを前と同じバイトで読み書きし、既存の試験が試験のコードを変えずに通る。(b) 既にある欄・符号の名前・型・単位・意味を変えない。(c) 足した欄を知らない読み手は、欄のあるファイルを丸ごと拒否し（誤って読まない）、使う側は当てない・合成しない・原画像を残す側に倒れる。条件 v3 では拒否が改訂の列全体に及び、合成そのものが止まる（符号を足す例外より強い倒れ方）。(d) 欄は親の改訂から子の改訂へ写し、欄を使う側は欄が無い時に何もしない。(e) 足した欄と、それを読めない版の境目を表の注に書く。欄のある改訂は、使う読み手が全部この欄を知っている事を確かめてから作る。この例外で足す欄は 1 つの変更で 1 つまでとし、足す理由を表の注に書く。今この例外で足した欄は `registration.photoCorrection` だけ

## 2. 書き方の共通事項

- 文字コードは UTF-8、BOM なし。条件は末尾の改行 1 つまで（v2 と同じ。書き手が最後に `\n` を付ける）。報告は v7 と同じ作り
- 空白を入れない 1 行の JSON。メンバーの並びはこの文書の表の上から下（正本の並び）。読み手は並びを問わないが、書き手は正本の並びで書き、読み直して同じ文字列になることを確かめる
- 数: 浮動小数は `std::ostringstream`、`std::locale::classic()`、`std::setprecision(17)` の既定の形式（`%.17g` 相当）。整数の欄は整数として書く。`-0` は書かず `0` と書く（※仮定: v2 の書き手と同じ扱い）。`NaN`・`inf` は書かない
- 真偽は `true`／`false`。null は `null`
- ハッシュは 64 桁の小文字 16 進。日時は `YYYY-MM-DDTHH:MM:SSZ`
- 単位つきの量は欄の名前の末尾で示す。`Px` は出力ラスタの画素、`Mm` は図面の mm、`Deg` は度、`Percent` は %

## 3. 条件 v3（`a0.fixed-composite-condition.v3`）

置き場所: 設定のフォルダの `wpd-fixed-composite-revisions/r<6 桁>.json`（設計 11.19.4）。大きさの上限は 16 KiB（`kMaximumFixedCompositeConditionV3Bytes`、※案）で、上限 + 1 byte を拒否する。型は `src/m2/include/a0/m2/experimental/fixed_composite_condition_v3.hpp` の `FixedCompositeConditionV3`。

「埋める担当」: C0＝この commit が固定値で書く、V3＝条件 v3 の担当、LC＝ライブの C の担当。

| JSON の名前 | C++ の名前 | 型 | 単位 | 必須 | 埋める担当 | 予約 |
|---|---|---|---|---|---|---|
| `schema` | `kFixedCompositeConditionSchemaV3` | 文字列（定数 `a0.fixed-composite-condition.v3`） | — | 必須 | C0 | |
| `approval` | （定数） | 文字列 `"unapproved"` のみ | — | 必須 | C0 | |
| `createdUtc` | `created_utc` | 日時 | — | 必須 | V3 | |
| `revision.sequence` | `revision.sequence` | 整数 1〜999999 | — | 必須 | V3 | |
| `revision.parentSha256` | `revision.parent_sha256` | ハッシュか null | — | 必須 | V3 | |
| `revision.change.kind` | `revision.change.kind` | `created`／`migrated-from-v2`／`saved-estimate`／`manual-adjustment`／`rollback`／`values`／`recalibrated` | — | 必須 | V3（`recalibrated` は #434） | |
| `revision.change.v2Sha256` | `change.v2_sha256` | ハッシュ | — | `migrated-from-v2` の時だけ | V3 | |
| `revision.change.reportSha256` | `change.report_sha256` | ハッシュ | — | `saved-estimate`・`recalibrated` の時だけ | V3 | `recalibrated` では取り直しの推定の記録（`a0.pair-recalibration-estimate.v1`）の SHA-256 |
| `revision.change.pairId` | `change.pair_id` | 文字列 | — | `saved-estimate`・`recalibrated` の時だけ | V3 | `recalibrated` では取り直しに使った撮影の組 |
| `revision.change.entered` | `change.entered` | `{seamDxPx, seamDyPx, rotationDeg}` 有限 | 出力 px・度 | `manual-adjustment` の時だけ | V3（画面の入口は #418 段 2） | |
| `revision.change.maximumSeamDisplacementPx` | `change.maximum_seam_displacement_px` | 有限 ≥ 0 | 出力 px | `manual-adjustment` の時だけ | V3 | |
| `revision.change.restoredSha256` | `change.restored_sha256` | ハッシュ | — | `rollback` の時だけ | V3 | |
| `source.profileFile` | `source.profile_file` | v2 と同じ | — | 必須 | V3 | |
| `source.profileFileSha256` | `source.profile_file_sha256` | ハッシュ | — | 必須 | V3 | |
| `source.profileFingerprintSha256` | `source.profile_fingerprint_sha256` | ハッシュ | — | 必須 | V3 | |
| `source.policySha256` | `source.policy_sha256` | ハッシュ（`wpd-registration-policy.json` の） | — | 必須 | V3 | |
| `mountOrientation` | `orientation` | `normal`／`rotated-180` | — | 必須 | V3 | |
| `outputRaster` | `raster` | v2 と同じ（`regionUm{left,top,right,bottom}`・`dpi`・`widthPixels`・`heightPixels`）。ただし v3 と v4 の `regionUm` は負の値と用紙の外も読む（ワンボタン校正が範囲を決め直した改訂。#470。v2 は用紙の内側のまま） | µm・DPI・px | 必須 | V3 | |
| `seam` | `seam` | v2 と同じ（`column`・`origin`） | 出力 px | 必須 | V3 | |
| `basePose` | `base_pose` | `{rxDeg, ryDeg, rzDeg, txMm, tyMm, tzPercent}` 有限 | 度・mm・% | 必須 | V3 | `registration.envelope` の内。手直しの記録は書く時も外を許し、条件を使う読み手が断る |
| `registration.envelope` | `registration.envelope` | `{positionMm, rotationDeg, tiltDeg, heightPercent}` 正の有限 | mm・度・度・% | 必須 | V3 | |
| `registration.limits` | `registration.limits` | 9 値（下の注） | 出力 px・個 | 必須 | V3 | |
| `registration.geometry` | `registration.geometry` | `{omegaMarginPx, guardPx, bandHalfWidthPx}` 整数 | 出力 px | 必須 | V3 | |
| `registration.surfaceEnvelope` | `registration.surface_envelope` | `{heightMm, tiltDeg}` 正の有限、か null | mm・度 | 必須（null 可） | V3 | |
| `registration.applyBeyondEnvelope` | `registration.apply_beyond_envelope` | 真偽 | — | 必須 | V3 | |
| `registration.surfaceScaleWarnPercent` | `registration.surface_scale_warn_percent` | 有限 ≥ 0、か null | % | 必須（null 可） | V3 | 値は予約（運用の値は null） |
| `registration.parallax` | `registration.parallax` | `{maxLiftMm}` 正の有限、か null | mm | 必須（null 可） | V3 | |
| `registration.live` | `registration.live` | `{limits}`（9 値、C の px）か null | C の px・個 | 必須（null 可） | V3 が書く、LC が使う | null の間はライブの推定は走らない（設計 11.21）。値を入れるかは所有者に確認中（設計 11.29 N4） |
| `registration.photoCorrection` | `registration.photo_correction` | `{minimumSeamDifferencePx}` 有限 ≥ 0（0 を含む。null・負・NaN・無限は拒否） | 出力 px | **任意**（無い時は欄ごと書かない。null は書かず、読まない。決まり 2 の唯一の例外） | V3 | 撮った写真から位置を直す下限（直す価値のある継ぎ目の差の下限）。欄が無い条件は写真からの直しを働かせず、欄を足す前と同じバイト列で読み書きする。コードに既定値は無い（下の注）。再校正と手直しの改訂は親の値をそのまま写し、`rollback` は戻す先の改訂の値を写す |
| `seamGate` | `seam_gate` | `{limitPx, guardBandPx}` 正の有限 | 出力 px | 必須 | V3 | |
| `revisionRules.manualAdjustmentMaxSeamPx` | `revision_rules.manual_adjustment_max_seam_px` | 正の有限か null | 出力 px | 必須（null 可） | V3 | 予約（運用の値は null＝上限なし） |

注:

- `registration.limits` の 9 値は `RegistrationLimits` の名前を camelCase にした `brownLoweAlpha`、`brownLoweBeta`、`minimumUniqueBlocks`（整数）、`maximumPredictionSigmaPx`、`maximumResidualRmsPx`、`maximumResidualP95Px`、`maximumBinBiasPx`、`convergencePx`、`startAgreementPx`。開発の仮の値。`registration.live.limits` も同じ 9 値
- 種類ごとの `revision.change` の欄の組は固定。`created` と `values` は `kind` だけ、`migrated-from-v2` は `kind`＋`v2Sha256`、`saved-estimate` と `recalibrated` は `kind`＋`reportSha256`＋`pairId`、`manual-adjustment` は `kind`＋`entered`＋`maximumSeamDisplacementPx`、`rollback` は `kind`＋`restoredSha256`。この順で書く
- `recalibrated` は撮影の 1 組から CAM-B の写像を取り直した改訂（#434）。番号 2 以上だけで、`basePose` は全部 0（B の姿勢は profile の中にある）。親から変えてよいのは `source` の profile の 3 欄（`profileFile`・`profileFileSha256`・`profileFingerprintSha256`）・`outputRaster`・`seam`・`basePose` だけで、`mountOrientation`・`source.policySha256`・`registration`・`seamGate`・`revisionRules` は親の値を写す（方針ファイルは読み直さない。値を変えるのは `values` の役で、1 つの改訂に 2 つの変更を混ぜない）。profile を変えてよい種類はこれだけ。`rollback` で profile の違う改訂へ戻すのは、今のまま作る道具が断る。決まり 8 の例外で版は上げていない。この符号を知らない読み手（#434 より前）は改訂の列全体を拒否し（`condition_invalid`）、C を描かず合成しない。前の改訂へは倒れない。原画像は残る。報告 v8 が条件について持つのは `condition{sha256, sequence}` だけで、種類は持たないので v8 は変わらない
- `recalibrated` が指す profile の `calibration` の意味は `rig-profile-v2.md` 7 節の注（`toolId` が `a0-pair-reanchor`）。状態は常に draft で、`profileId` は null、親の承認は引き継がない
- `revision.parentSha256` が null なのは `sequence` が 1 の時だけ
- `registration.geometry.guardPx` は、推定の細の段のパッチ（`kRegistrationDesignDraft.fine_patch_px`、案で 64 px）の半分より大きい。半分以下だと推定の点が Ω の画素を読み、ゲートが推定の材料を測る事になる。読む時と作る時に弾く（`condition_invalid`）
- `registration.parallax` が null でない時、Ω の半幅 `(混ぜ幅 + 1) / 2 + omegaMarginPx`（混ぜ幅は `kSeamBlendDesign.width_pixels`）は層 2 の a（`kParallaxDesignDraft.weight_flat_px`、案で 48 px）以下。超えると層 2 が毎回拒むので、読む時と作る時に弾く
- `registration.photoCorrection` は、方針ファイルにも同じ形で、あれば書く（無くてよい）。親の改訂に欄があるのに方針ファイルに無い `values` は、欄が黙って消えるため道具が断り（改訂を作らない。欄の名前を出す）、欄の無い改訂へ戻すには `rollback` を使う。親に欄が無ければ、方針ファイルに無いまま欄の無い改訂ができる
- 範囲、線、閾値にコードの既定値は置かない。欄が null の層は当てない（設計 11.13 の 6）
- v2 の `scaleAutoCorrectionMaxPercent` は v3 に残さない（倍率 k を使わない。設計 11.20.2）
- `registration.surfaceScaleWarnPercent` の欄は残すが、運用の値は null で、縮尺の狂いの警告は出さない（所有者の決定 10）。値が入っても警告の符号は無い
- `revisionRules.manualAdjustmentMaxSeamPx` の欄は残すが、運用の値は null で、手直しの量に上限は無い（所有者の決定 9）。上限で拒否する処理と警告は作らない
- `registration.photoCorrection.minimumSeamDifferencePx` は、撮った写真の推定と使っている位置の継ぎ目での差がこの値以下なら位置を直さない下限（ADR-0046 の改定案 2、設計 11.32）。`registration` の最後のメンバーとして `live` の直後に書く。決まり 2 と 8 の任意の欄の例外で、版は v3 のまま。方針ファイル（`wpd-registration-policy.json`）にも同じ名前で書ける。無い方針からは無い改訂ができ、ある方針からはある改訂ができる（親の改訂に欄があるのに方針ファイルに無い `values` は、道具が断る。上の注）。校正（`recalibrated`）・手直し・`rollback` は、親（`rollback` は戻す先）の欄をそのまま写す。この欄を知らない読み手は欄のある条件を `condition_invalid` で拒否し、その改訂の列全体を使わない。状態: この欄の読み書き（条件 v3 の読み手・書き手・道具）は実装済み。撮影の道は撮影ごとに写真からの直しを判定し、報告 v11 を書く（4.15）。欄の値を判定に渡すのは、呼び手が直した位置を受けると宣言した時（`live_takes_photo_correction` が真）だけで、宣言する呼び手は今は無い。それまで、欄があっても位置を直さない（位置を渡された撮影の `photoCorrection.outcome` は `kept-not-enabled`）

## 4. 報告 v8（`a0.uncalibrated-still-review.v8`）

型は `still_review.hpp` の `SavedFixedCompositeRegistration`（記録）、`capture_registration.hpp`、`registration_gate.hpp`、`parallax_correction.hpp`、`registration_mapping.hpp`。v7 と同じ書き方（`WriteFixedCompositeLensJson` の形）に合わせる。

### 4.1 最上位

| JSON の名前 | C++ の名前 | 型 | 必須 | 埋める担当 | 予約 |
|---|---|---|---|---|---|
| `schema` | （定数） | 文字列 `a0.uncalibrated-still-review.v8` | 必須 | C0 | |
| `pairId`・`state`・`productQualityAccepted`（常に false）・`physicalScaleVerified`・`liveToStillFieldOfViewVerified`・`automaticRetryCount`・`inputs`・`previewGeometry`・`mountOrientation`（`rotated-180` の時だけ）・`sourceDimensions`・`output` | v7 と同じ | v7 と同じ | v7 と同じ | J8 | |
| `geometryBasis` | | 文字列 `fixed-composite-registration` | 必須 | J8 | |
| `fixedCompositeRegistration` | `SavedFixedCompositeRegistration` | オブジェクト（4.2） | 必須 | J8 | |
| `blend` | `StillReviewResult::blend` | v7 と同じ（`WriteFixedSeamBlendJson`） | 必須 | J8 | |
| `warnings` | `warnings` | 4.4 の要素の列（空可） | 必須 | J8（導出は `DeriveRegistrationWarnings`） | |
| `assessment` | `assessment` | 4.5 | 必須 | J8（導出は `DeriveRegistrationAssessment`） | |

- `translation` は書かない（v7 と同じ）
- 最上位の並び: `schema`, `pairId`, `state`, `productQualityAccepted`, `physicalScaleVerified`, `liveToStillFieldOfViewVerified`, `automaticRetryCount`, `inputs`, `previewGeometry`, `mountOrientation`（あれば）, `sourceDimensions`, `output`, `geometryBasis`, `fixedCompositeRegistration`, `blend`, `warnings`, `assessment`
- `surface`・`parallax`・`folds`・`geometryLevel`・`gate` は最上位ではなく `fixedCompositeRegistration` の中に置く（追補の 11.27.2）

### 4.2 `fixedCompositeRegistration`

| JSON の名前 | C++ の名前 | 型 | 必須 | 埋める担当 | 予約 |
|---|---|---|---|---|---|
| `condition` | `condition_sha256`・`condition_sequence` | `{sha256, sequence}` | 必須 | J8 | |
| `profile` | `profile_file` ほか | v7 と同じ（`file`・`fileSha256`・`fingerprintSha256`・`profileId`） | 必須 | J8 | |
| `raster` | `raster` | v7 と同じ | 必須 | J8 | |
| `seam` | `seam_column`・`seam_origin` | v7 と同じ | 必須 | J8 | |
| `layout` | `layout`（`RegistrationGeometry`）、v13 は `registration.band_measure_half_width_px` も | `{mixingWidthPx, omegaMarginPx, guardPx, bandHalfWidthPx}` 整数。v13 は最後に `bandMeasureHalfWidthPx`（整数か null。4.18） | 必須 | J8 | |
| `basePose` | `base_pose` | 条件の写し（3 節と同じ 6 値） | 必須 | J8 | |
| `limits` | `limits`（`RegistrationLines`） | 判定に使った線の写し（4.3） | 必須 | J8 | |
| `registration` | `registration.registration`（`RegistrationResult`） | オブジェクト（4.6） | 必須 | EST（構造体）、J8（書く） | `design` の中身 |
| `surface` | `registration.surface`（`SurfaceEstimate`） | オブジェクト（4.7） | 必須 | EST、J8 | |
| `parallax` | `registration.parallax`（`ParallaxResult`） | オブジェクト（4.8） | 必須 | PX1（構造体）、J8 | |
| `folds` | `registration.parallax.folds` | 線の列（空可） | 必須 | PX1 | |
| `pointSource` | `registration.point_source` | null か オブジェクト（4.8.1） | 必須 | J8 | |
| `geometryLevel` | `registration.level` | オブジェクト（4.9） | 必須 | J8 | |
| `gate` | `registration.gate` | オブジェクト（4.10） | 必須 | GΩ（構造体）、J8 | |
| `timeBudget` | `registration.time_budget` | オブジェクト（4.11） | 必須 | J8 | |
| `geometryHash` | `registration.geometry_hash` | ハッシュ | 必須 | J8（関数の宣言は C0） | |

- この並びで書く。`geometryHash` は `gate.geometryHash` と一致する
- 型は `capture_registration.hpp` の `SavedFixedCompositeRegistration`。書き手は `FixedCompositeRegistrationJson`・`RegistrationWarningsJson`・`RegistrationAssessmentJson`、読み手は `ReadFixedCompositeRegistrationReport`（4.12）
- `layout`: その撮影の W・Ω・帯（条件の `registration.geometry` の 3 値と、合成の混ぜ幅）。Ω の半幅は `(mixingWidthPx + 1) / 2 + omegaMarginPx` で、幾何の hash に入る。StillReview の読み手は `mixingWidthPx` が `blend.widthPixels` と同じことを確かめる

### 4.3 `limits`

`{envelope{positionMm, rotationDeg, tiltDeg, heightPercent}, surfaceEnvelope{heightMm, tiltDeg}か null, applyBeyondEnvelope, surfaceScaleWarnPercent（数か null）, maxLiftMm（数か null）, seamGate{limitPx, guardBandPx}}`。条件の同じ名前の欄の写し。読み手は警告をこの値から作り直す。

### 4.4 警告の要素（`warnings`）

設計 11.17.2 の表。並びは `code`, `class`, `component`, `value`, `limit`, `unit`, `rowsPx`, `rowsMm`, `interpretations`, `remedy`, `remedyAmountMm`, `applied`, `source`。

| JSON の名前 | C++ の名前 | 型 |
|---|---|---|
| `code` | `code` | 5.1 の符号 |
| `class` | `warning_class` | `exceeded`／`unverified`／`notice` |
| `component` | `component` | 5.2 の符号 |
| `value` | `value` | 数（丸めない） |
| `limit` | `limit` | 数か null（`notice` は null がありうる） |
| `unit` | `unit` | `px`／`mm`／`deg`／`percent`／`rows`／`pixels` |
| `rowsPx` | `rows_px` | `{first, last}` か null（出力の行） |
| `rowsMm` | `rows_mm` | `{first, last}` か null（継ぎ目の上からの mm） |
| `interpretations` | `interpretations` | 文字列の列（読み方の符号。例 `surface-raised`・`camera-moved-along-baseline`） |
| `remedy` | `remedy` | 5.3 の符号 |
| `remedyAmountMm` | `remedy_amount_mm` | 数か null（`shift-drawing-horizontal` の時だけ数） |
| `applied` | `applied` | 真偽 |
| `source` | `source` | `condition`／`design` |

導き方（`DeriveRegistrationWarnings`。並びは 5.1 の符号の順、同じ符号の中は記録の順）:

- `camera-*`: 推定が確か（`verified`・`out-of-envelope`）な時の `components`（p̂ − p_b）が線を超えた成分。G3 では粗の段の平行移動 |(tx, ty)| を `camera-position` で見る。`applied` は段が G1・G2（G3 は true）
- `surface-height`・`surface-tilt`: 推定した紙面の |h0| と傾きが `surfaceEnvelope` を超えた時（exceeded）。G3 は粗の段の h0。`value` は h0（符号つき）
- `seam-lift`（notice）: G1 で `parallax.summary.maxShiftPx` が L を超えた時。`seam-lift-limit`（exceeded）: `parallax.lift.exceeded`（測った行の |−q / k| が `maxLiftMm` を超えた）。`value` は `lift.maximumMm`、`rowsPx` は超えた最初と最後の行、`applied` は段が G1 の時
- `fold-near-seam`: 折り目の線の `nearSeam`（`distanceFromSeamPx` が D_fold 以内）。`value` は符号つきの距離（線が継ぎ目の列の右なら正、横切るなら 0）、`limit` は D_fold、`remedyAmountMm` は |`shiftToClearPx`| × 画素の大きさ（無ければ null）
- `seam-displacement`: `gate.after.maximumPx` ＋ U が L を超えた時。`value` はその和、`limit` は L、`remedy` は `gate.cause` の直し方
- `seam-dx-unmeasured`（設計 11.30）: `gateFindings` に `dx-unmeasured` があれば unverified（`remedy` は `review-visually`）、無くても `gate.rows.unmeasured` があれば notice（`none`）。`value` は測れた行のうち基線の向きを測れなかった行の数（`rowsMeasured` − `rowsDxMeasured`、`rows`）、`rowsPx`・`rowsMm` は `unmeasured` の最初と最後。`seam-unmeasurable`: `gateFindings` に `unconfirmed-content`・`one-sided-content`・`nothing-measured`・`content-unmeasured` のどれかがあれば unverified（`interpretations` はその所見の列、`review-visually`）、無くても中身があるのに測れない行があれば notice（`interpretations` は空、`none`）。`value` は `rowsContentUnmeasured` ＋ `rowsUnconfirmed`、`rowsPx`・`rowsMm` は `contentUnmeasured` の最初と最後。ゲート本体の `unmeasurable-content`・`no-measurable-block`・`unpredicted-empty-block` からは出さない。`placement-unverified`: `gateFindings` の `placement-unverified` だけ（ゲート本体の `global-placement-unverified` からは出さない）。`placement-mismatch`: `findings` の `global-placement-mismatch`
- `gate-configuration`: `transition-outside-band`、または `pass` でないのに上のどれも出ない時（`interpretations` にゲート本体の所見の理由を並べる）。`gate-not-run`: `gate.state` が `not-run`（ゲートの段が例外で落ちた時は `interpretations` が `["gate-failed"]`）
- `seam-wide-search`: 広い探索の `offsetPx` がある時。`geometry-level`: 段が G1 でない時（推定か層 2 の段が例外で落ちた時は `interpretations` に `estimate-failed`・`layer-two-failed`）。`time-budget`: `gate` 以外の段が時間の予算で飛ばされた時（`reason` が `time-budget` の物だけ。`interpretations` に段の符号）
- 量の無い符号（`placement-*`、`gate-*`、`geometry-level`、`time-budget`）は `value` 0・`limit` null・`unit` `rows`
- まだ出さない符号（届く部品の担当と一緒に足す）: `surface-height` の notice（層 1 が継ぎ目で動かした量。紙面の推定の担当）、`output-edge-uncovered`（外周を塗る入口。11.23.3）、`gutter-in-band`（のどの線の帯の決め方。層 2 の担当）

### 4.5 `assessment`

`{state, exceeded[], unverified[], qualityAccepted, acceptanceEvidence}`。`state` は `within-criteria`／`outside-criteria`／`not-judged`。`exceeded`・`unverified` は警告の `code` の列。`qualityAccepted` と `acceptanceEvidence` は常に `false`。決め方は設計 11.17.1（`DeriveRegistrationAssessment`）。

### 4.6 `registration`

`{state, reasons[], hasEstimate, pose, poseSigma, covariance[36], components[], display, applied, design, diagnostics}`

- `state`: `verified`／`undetermined`／`out-of-envelope`（`RegistrationStateCode` の語）。`reasons`: 文字列の列
- `pose`・`poseSigma`: `{rxDeg, ryDeg, rzDeg, txMm, tyMm, tzPercent}`。推定が無い時（`hasEstimate` が false）は両方 null
- `covariance`: 36 個の数（行優先、順は rx ry rz tx ty tz）。推定が無い時は null
- `components`: `[{component, valueFromBase, limit, exceeded}]`。`component` は `position`／`rotation`／`tilt`／`height`、`valueFromBase` は p̂ − p_b から測った大きさ（`RegistrationComponentsFromBase`: |(Δtx, Δty)|、|Δrz|、|(Δrx, Δry)|、|Δtz|）。`exceeded` は値が線を超えた時だけ（等しいのは内）。推定が無い時は空。派生値（読み手が作り直す）
- `applied`: 段が G1 か G2 の時 true（派生値）
- `display`: `{positionMm, txMm, tyMm, rotationDeg, tiltDeg, rxDeg, ryDeg, heightPercent, heightMm, outputFrame}`（`PoseDisplay` の名前。p̂ − p_b）。`outputFrame` は null か `{cameraMotionMm{x, y}, lensDirection{x, y}, lensTiltDeg, rotationClockwiseDeg, surfaceHighSide{x, y}, baselineEquivalentMotionMm{x, y}}`（`OutputFrameDisplay`。図面の向き: x が右、y が下）
  - `cameraMotionMm`: B の中心が動いた向きと量（mm）。平行移動だけで B の視野の中心の図面が動いた量の逆
  - `lensDirection`・`lensTiltDeg`: B のレンズが傾いた向き（単位ベクトル、傾きが 0 なら 0）と |(rx, ry)|。傾きは pivot のまわりなので視野の中心は動かず、(rx, ry) だけで B の中心が動く向きの逆で決める
  - `rotationClockwiseDeg`: 画面で見た B の回り（x から y へ回る向きが正）
  - `surfaceHighSide`: 紙面の高い側（(g_x, g_y) の単位ベクトル、平らなら 0）
  - `baselineEquivalentMotionMm`: h0 と同じずれを平面の原点で作る B の動き（`surface-height` の 2 つ目の読み方）
- `applied`: 姿勢を合成に当てたか
- `design`: 推定器の設計定数。予約。決まるまで `{}`
- `diagnostics`: `{counts{outerIterations, points, inliers, gatePoints, uniqueBlocks, consistentBlocks}}`（`RegistrationDiagnostics` の整数。※仮）。v13 は `consistentBlocks` の後に `anchorBlocks`（`RegistrationDiagnostics::anchor_blocks`。推定が位置合わせの決め手にした模様の数。4.18）

### 4.7 `surface`

`{state, heightMm, slopeX, slopeY, tiltDeg, covariance[9], baselineEquivalentMm, scale{factor, minimum, maximum}, exceeded{height, tilt}, applied}`

- `state`: `estimated`／`not-estimated`／`disabled`（`disabled` は条件の `surfaceEnvelope` が null の時）
- `state` が `estimated` でない時、`heightMm`・`slopeX`・`slopeY`・`tiltDeg`・`baselineEquivalentMm`・`covariance`・`scale` は null、`exceeded` は両方 false、`applied` は false
- `scale` は推定した紙面の高さによる縮尺の目安（`factor` は継ぎ目の列の中央、`minimum`・`maximum` は出力全体）。縮尺の狂いの警告は出さないので、`exceeded` に `scale` は無い（追補の `exceeded{height, tilt, scale}` から外した。所有者の決定 10）

### 4.8 `parallax`

`{state, reasons[], baseline, kPxPerMm, design, grid, split, profile[], summary, lift, applied}`（型は `parallax_correction::ParallaxResult`）

- `state`: `applied`／`not-applied`／`disabled`。`reasons`: 文字列の列（5.4）
- `baseline`: `{x, y}`（e_b）、`kPxPerMm`: 数
- `design`: 層 2 の設計定数のうち、写像と警告が読む物 `{columnSpacingPx, columnRadiusPx, pointPatchPx, weightFlatPx, weightFalloffPx, maximumStrain, foldNearSeamPx}`（ほかの定数はコードの `kParallaxDesignDraft`）
- `grid`: `{seamColumn, firstRow, rowStep}`（ゲートの Ω の格子の行。`profile` の行 i は `firstRow + i × rowStep`）
- `split`: 検査用の行と直す用の行の分け方（設計 11.4・11.5）。`{mode, verifyPeriodRows, verifyPhase, rowsVerify, rowsCorrect, rowsWithHole, pointsExcluded}`。`mode` は `split`（`verifyPeriodRows` が 1 以上）か `hole`（0。分けない、全行が検査用で行ごとの穴）。`verifyPhase` は `verifyPeriodRows` 未満（`hole` の時は 0）。`rowsVerify`・`rowsCorrect`・`rowsWithHole` は派生値（`profile` の `role`・`hole` の数）、`pointsExcluded` は検査用の行の画素を読んだので層 2 のどの推定にも入れなかった点の数（`hole` の時は 0）
- `profile`: ゲートの行ごとに `[{y, qPx, sigmaPx, nEff, applied, points, liftMm, state, reason, role, hole}]`。`state` は `measured`／`filled`、`reason` は `filled` の理由か null。`liftMm` は −q / k。`role` は `verify`（検査用。ゲートが判定する）／`correct`（直す用。参考に測るだけ）で、読み手が行の番号 i から導き直す（i mod `verifyPeriodRows` = `verifyPhase` なら `verify`。`hole` の時は全行 `verify`）。`hole` はその行の推定が行ごとの穴を持ったか（`hole` の時は全行 true、`split` では継ぎ目の列の点が行を上下から挟まない縁の行だけ true）
- `summary`: `{maxShiftPx, maxShiftMm, atRow, maxStrain, columns{first, last}, points, pointsInput, pointsBaseline, rowsMeasured, rowsFilled, holeXPx, holeYPx, pointsCrossValidated, foldCandidates, foldResidualScalePx}`
- `lift`: `{limitMm（数か null）, maximumMm, atRow, exceeded, exceededRows, firstExceededRow, lastExceededRow}`（条件の `maxLiftMm` に対する、測った行の浮き）
- `baseline`・`kPxPerMm`・`grid`・`split`・`summary`・`lift` は `profile` に行がある時だけ値、無い時は null。`design` は行が無い時 `{}`
- 推定しない時（`UnestimatedParallax`）: 条件の `parallax` が null なら `state` が `disabled`・`reasons` が `["disabled"]`、推定が確かでなければ `not-applied`・`["pose-untrusted"]`、時間の予算で飛ばせば `not-applied`・`["time-budget"]`
- `applied` は段が G1 の時だけ true（派生値）
- G1 の `geometryLevel.mapping.parallax` は、この `profile` の `qPx`・`baseline`・`grid`・`design` の a と L から `ToParallaxProfile` で作った物と一致する（読み手が確かめる）
- `folds` の要素: `{kind, positionPx, angleDeg, stepSign, stepPx, stepMm, distanceFromSeamPx, crossesSeam, first{x, y}, last{x, y}, lengthPx, points, nearSeam, shiftToClearPx}`。`kind` は `fold`／`gutter`（今は全部 `fold`）、`stepSign` は −1・0・1、`shiftToClearPx` は数か null

### 4.8.1 `pointSource`

層 2 の点の出所（設計 11.31）。設計の定数が帯の測定の点（既定）の撮影では null。速い測定の点を選んだ撮影で層 2 を試した時だけオブジェクト。層 2 を試さなかった撮影（無効・推定が確かでない・時間の予算・段の失敗）は、選んでいても null。

`{fastMeasurerUsed, pointsUsed, edgeShare, edgeShareLine, fallbackReason}`

- `fastMeasurerUsed`: 層 2 に速い測定の点を渡したか。`pointsUsed`: 渡した点の数（渡さなかった時は 0）
- `edgeShare`: 内容のある点のうち、探索の端に当たった点の割合 [0, 1]。測定が例外を投げた時だけ null。`edgeShareLine`: その撮影が照らした線 [0, 1]（設計の `edge_share_line`）
- `fallbackReason`: 使わなかった理由。使った時は null。符号は 5.4
- 読み手が確かめる物: `fastMeasurerUsed` と `fallbackReason` の null は同値。使った時は `pointsUsed` が 1 以上で、`parallax.summary.pointsInput` と同じ（`parallax.profile` に行がある）、`edgeShare` が数で線以下。使わなかった時は `pointsUsed` が 0。`edge-share` は `edgeShare` が線を超えた時、`no-points` は線以下の時、`measurer-failed` は `edgeShare` が null の時だけ

### 4.9 `geometryLevel`

`{level, reasons[], applied{pose, surface, parallax}, beyondEnvelopeApplied, mapping, coarseShift}`。`level` は `G1`〜`G4`。

- `mapping`: その段で B の写像に当てた値。`{pose{rxDeg, ryDeg, rzDeg, txMm, tyMm, tzPercent}, surface{h0Mm, slopeX, slopeY}, parallax}`。`parallax` は null か `{baseline{x, y}, rowSpacingPx, firstRowPx, qPx[], aPx, lPx, seamColumn}`（`ParallaxProfile`）。合成とゲートはこの値で `RegisteredDocumentMappedFixedSeamInput` を作る
  - G1: `pose` が `registration.pose`、`surface` が推定した紙面（推定が無ければ 0）、`parallax` が層 2 の行から作った標本（当てない行は 0）。v10 の `surface` は推定した紙面そのものでなく、継ぎ目の線のまわりに回した紙面（4.14）
  - G2: G1 と同じで `parallax` が null
  - G3: `pose` が `basePose` に `coarseShift` の `translationXMm`・`translationYMm` を足した物、`surface` が `{coarseShift.surfaceHeightMm, 0, 0}`（条件の `surfaceEnvelope` が null なら h0 も 0）、`parallax` が null
  - G4: `pose` が `basePose`、`surface` が 0、`parallax` が null
- `coarseShift`: G3 の候補（粗の段の一様なずれ）。null か `{surfaceHeightMm, translationXMm, translationYMm}`。G3 以外の段でも、候補があれば書く
- `reasons`: `seam-outside-overlap-at-level`／`output-uncovered-at-level`（上の段の写像が安い検査に落ちた時）。v10 だけ `surface-rule-failed`（推定した紙面を回せず、G1・G2 が候補にならなかった時。4.14）
- `applied`（派生値）: `pose` は G1〜G3、`surface` は `mapping.surface` が 0 でない時、`parallax` は `mapping.parallax` がある時
- `beyondEnvelopeApplied`（派生値）: 当てた段の量に範囲を超えた物があるか（G1・G2 は姿勢の成分と紙面、G1 は層 2 の `maxLiftMm` も、G3 は粗の段の 2 自由度）

### 4.10 `gate`

`{state, findings[], gateFindings[], cause, remedy, lift, rows, maxima, before, after, corrected, anchors, placement, wideSearch, design, geometryHash, seamGate}`

- `state`: `pass`／`fail`／`undetermined`／`not-run`。埋め込みの `a0.seam-gate.v1` の状態ではない（設計 11.17.1）。`pass` の時、埋め込みの状態は `pass` か、`fail` で理由がすべて GΩ が決め直す物（`unmeasurable-content`・`no-measurable-block`・`unpredicted-empty-block`・`global-placement-unverified`）で、埋め込みの所見の理由が `findings` と同じ順で同じ。`fail` の時、埋め込みは `fail` か、`cause` が `unmeasurable` で `pass`（設計 11.30）
- `findings`: `[{reason, remedy}]`（`seam_gate::SeamGateFinding`。ゲート本体の所見をそのまま）
- `gateFindings`: `[{reason, remedy}]`（`registration_gate::GateFinding`。GΩ の所見を次の順に: `unconfirmed-content`、`one-sided-content`、`nothing-measured`、`content-unmeasured`、`dx-unmeasured`、`placement-unverified`、`transition-outside-band`、`gate-undetermined`。設計 11.30）
- `cause`: `none`／`lift`／`pose`／`displacement`／`unmeasurable`。`remedy`: `GateCauseRemedy(cause)` の符号
- `lift`: null か `{pointsExceeding, baselineShare, signAgreementShare, heightEstimateMm（数か null）}`
- `rows`: `{dxMeasuredShare, rowsWithContent, rowsDxMeasured, unmeasured[{first, last}], outsideMeasurable[{first, last}], rowsBlank, rowsMeasured, rowsContentUnmeasured, rowsOneSided, rowsUnconfirmed, contentUnmeasuredShare, blank[{first, last}], contentUnmeasured[{first, last}], rowsCorrected, corrected[{first, last}]}`（`registration_gate::GateRows`。設計 11.30 の行の分類）。層 2 が行を分けた時（`parallax.split.mode` が `split` で段が G1）、`rowsCorrected` と `corrected` 以外の数と範囲は検査用の行だけで数える。`rowsCorrected` は直す用の行のうち参考の測定が持つ格子の行の数、`corrected` はその出力の行。分けない時は 0 と `[]`。`rowsWithContent` = `rowsUnconfirmed` ＋ `rowsMeasured` ＋ `rowsContentUnmeasured`、`rowsDxMeasured` ≤ `rowsMeasured`、`rowsOneSided` ≤ `rowsContentUnmeasured`、`dxMeasuredShare` = `rowsDxMeasured` / `rowsWithContent`、`contentUnmeasuredShare` = `rowsContentUnmeasured` / `rowsWithContent`（中身のある行が無ければ 0）。読み手はこれを確かめる。`unmeasured` は測れた行のうち基線の向きを測れなかった行、`contentUnmeasured` は中身があるのに測れない行と未確認の行、`blank` は白い行。`not-run` の時は 2 つの割合が null
- `placement`: `{verifiedBy}`。`anchors`／`estimate`／`none`（`registration_gate::PlacementBasis`。設計 11.30）。`not-run` の時は `none`。v13 は `byEstimate` を足す（`{verifiedBy, byEstimate}`）。`byEstimate` は null か `{uniqueBlocks, consistentBlocks}`（`RegistrationGateResult::placement_by_estimate`。ゲートが B の置き場所を支える推定として渡された物の 2 つの数。記録だけ。4.18）
- `maxima`: `{twoDirectionalPx, oneDirectionalPx, oneDirectionalNormal, oneDirectionalComponent}`。数か null。`oneDirectionalNormal` は `{x, y}` か null、`oneDirectionalComponent` は `across-baseline`／`with-baseline` か null
- `before`・`after`: `{maximumPx, twoDirectionalPx, oneDirectionalPx}`。数か null。層 2 を当てない時は同じ値。行を分けた時は検査用の行の値（判定はこの値）
- `corrected`: 直す用の行を同じ対で参考に測った値。null か `{maximumPx, twoDirectionalPx, oneDirectionalPx, beforeMaximumPx, rowsWithContent, rowsMeasured, independent}`。数の 4 つは数か null、`independent` は常に false（層 2 がこの行の画素を読んだ点で直したので、独立に確かめた値ではない）。判定・所見・警告には入らない。ゲートが走り、段が G1 で `parallax.split.mode` が `split` の時だけ値（読み手が確かめる）。`rowsMeasured` ≤ `rowsWithContent` ≤ `rows.rowsCorrected`
- `anchors`: `{range}`。`range` は `{firstColumn, lastColumn}` か null
- `wideSearch`: null か `{radiusPx, blocks, uniqueBlocks, agreeingBlocks, offsetPx, offsetMm, rows}`。`offsetPx`・`offsetMm` は数か null、`rows` は `{first, last}` か null
- `design`: `not-run` の時は `{}`。それ以外は GΩ の設計定数 `{minimumBaselineComponent, liftRatio, liftShare, wideSearchRadiusPx, wideSearchHalfWidthPx, wideSearchBlockRows, wideSearchMinimumCorrelation, wideSearchSecondaryRatio, wideSearchConsistencyPx, wideSearchMinimumBlocks, wideSearchTriggerShare, maximumUnmeasuredContentShare}`（最後は [0, 1)。設計 11.30）
- `geometryHash`: `fixedCompositeRegistration.geometryHash` と同じ値
- `seamGate`: `a0.seam-gate.v1` のオブジェクト（`SeamGateReportJson`）か null（`not-run` の時は null）。メンバーは名前の順（JSON の読み手の正規の形）に並べ直して書く。読み手は `schema` と `state` だけを確かめ、中身は正規の形で持つ
- `not-run` の時は、`findings`・`gateFindings` が空、`maxima`・`before`・`after` の数と `anchors.range`・`lift`・`wideSearch`・`corrected` が null

### 4.11 `timeBudget`

`{plannedStages[], skipped[{stage, reason}], costModel{stageMs, tailReserveMs}}`。段の符号は 5.4。`reason` は `time-budget`（時間の予算で落とした）か `stage-failed`（段が例外を投げたので落として続けた。推定は G4、層 2 は G2 まで、ゲートは `not-run` で、ゲートと一緒に測る広い探索と、層 2 の前に測っていない帯も落とす。`std::bad_alloc` は落とさず呼び手へ）。`stageMs` は段の符号をメンバー名にした数（順は 5.4）。時刻の値（残りの時間、段ごとにかかった時間）は書かない（設計 11.25.4。v8 のバイトが段の選びだけで決まるように）。かかった時間は StillReview の結果（`StillReviewResult`）で呼び手に返し、ログに出す。

- 7 つの段のそれぞれが `plannedStages` か `skipped` のどちらかに 1 回だけ、5.4 の順に入る
- `gate` が `skipped` にあることと、`gate.state` が `not-run` であることは同じ

### 4.12 読み手の照合（`ReadFixedCompositeRegistrationReport`）

報告の文字列全体を受け取り、`fixedCompositeRegistration`・`warnings`・`assessment` の 3 つを読む（ほかの欄は StillReview の読み手が読む）。

1. 欄の名前・数・型・符号を厳格に読む（重複・未知・欠けた欄を拒否）
2. 段の写像が推定の値と合うこと（4.9 の G1〜G4）
3. 派生値を書き手と同じ関数で作り直し（`DeriveSavedFixedCompositeRegistration`: `components`、`surface.exceeded`・`surface.applied`、`geometryLevel.applied`・`beyondEnvelopeApplied`、`warnings`、`assessment`、2 つの `geometryHash`）、読んだ値と 1 つでも違えば拒否
4. 読んだ値を書き手で書き直した文字列が、読んだ文字列と（メンバーの並びを除いて）同じであること。数の字面（`16` と `16.0`、`-0` と `0`）が違っても拒否

書き手（`FixedCompositeRegistrationJson`）も 3 の派生値が合わない記録を書かない（`std::logic_error`）。

### 4.13 報告 v9（`a0.uncalibrated-still-review.v9`、#437 段 2）

開発用プレビューの窓が持つ「確定した位置」（ライブの合成と JPEG の合成が共有する CAM-B の位置。ADR-0046）を、撮影ごとに記録する版。条件 v3 の撮影の報告は、v10（4.14）が入るまでは v9 で書いた（v8 は書かない）。v8 の読み手は残し、v8 の報告を今までどおり読む。決まり 8 により、欄を足す変更なので版を上げた（既にある欄だけを使う符号の追加ではない: 出どころ・通し番号・手で入れた量に新しい欄が要る）。

v8 との差はこれだけで、ほかの欄は名前・型・単位・並びとも v8 のまま。

| JSON の名前 | C++ の名前 | 型 | 必須 | 埋める担当 |
|---|---|---|---|---|
| `schema` | （定数） | 文字列 `a0.uncalibrated-still-review.v9` | 必須 | J8 |
| `fixedCompositeRegistration.confirmedPosition`（`pointSource` の後、`geometryLevel` の前） | `registration.confirmed_position` | null か 4.13.1 のオブジェクト | 必須（null 可） | J8（窓が渡した値をそのまま） |
| `fixedCompositeRegistration.confirmedPositionCheck`（上の直後） | `registration.confirmed_check` | null か `{used, seamDifferencePx}` | 必須（null 可） | J8 |
| `geometryLevel.level` | `registration.level.level` | `G1`〜`G4` か `confirmed` | 必須 | J8 |

- `confirmedPosition` が null なのは、窓が位置を渡さなかった撮影（校正の取り直しの見本の合成、窓を持たない呼び手）。この時 `confirmedPositionCheck` も null で、撮影は位置が無かった時と同じ。2 つは両方 null か両方オブジェクト
- 位置を渡さない撮影の v9 のテキストは、v8 のテキストに、スキーマの文字列と、`,"confirmedPosition":null,"confirmedPositionCheck":null`（`,"geometryLevel":` の直前）を足した物と、1 字も違わない（試験で固定）
- `placement` を名前に使わない。v8 の `gate.placement`（大域的な配置の確かめ方）と警告 `placement-unverified`・`placement-mismatch` が別の意味で使っている

#### 4.13.1 `confirmedPosition`

`{referenceCamera, targetCamera, serial, source, baseSource, conditionSha256, pose, surface, manualEntered}`

- `referenceCamera`: 文字列 `CAM-A`、`targetCamera`: 文字列 `CAM-B`（ADR-0045。値は 2 台のまま。読み手は他の値を拒否）
- `serial`: 整数（0 以上）。窓が撮影の要求の時に持っていた、位置の変化の通し番号
- `source`: `fixed-condition`／`auto-start`／`auto-button`／`after-capture`／`manual`。ライブのログの `source=` と同じ語
- `baseSource`: `source` が `manual` の時だけ符号（手で直す前の出どころ。`manual` 以外の 4 つのどれか）、ほかは null
- `conditionSha256`: 位置が属する条件のファイルの SHA-256（64 桁の小文字 16 進）
- `pose`: 条件の `basePose` と同じ 6 値（CAM-A に対する CAM-B の姿勢）。`surface`: `{h0Mm, slopeX, slopeY}`（紙面。層 2 は無い）
- `manualEntered`: `source` が `manual` の時だけ `{seamDxPx, seamDyPx, rotationDeg}`（手で入れた量の合計。継ぎ目の列に沿って出力 px、継ぎ目を横切る向きに出力 px、光軸まわりの度）、ほかは null。値は最小の刻み（左右・上下は 1 px、回りは 0.05°）の整数の数から 1 回で作った値で、読み手は値から整数の数を戻し、同じ値になる事を確かめる（その数が 3 つとも 0 の記録は書かない: 合計が 0 に戻った位置は手で直した位置ではない）。左右・上下の最小の刻みは #471 で 4 px から 1 px になった。書く値（px と度）と報告の版は変わらず、前の版の報告はそのまま読める。逆に、この版より前の読み手は、4 px の倍数でない `seamDxPx`・`seamDyPx` を持つ報告を断る
- 数は 2 節の書き方（`FormatRecordNumber`）。ライブのログと撮影の側のログ（`LivePlacementFields`）の 9 数も同じ関数で書くので、報告の文字列とログの文字列が一致する

#### 4.13.2 `confirmedPositionCheck`

`{used, seamDifferencePx}`

- `used`: 位置で合成を作ったか。`geometryLevel.level` が `confirmed` である事と同値（読み手が確かめる）
- `seamDifferencePx`: 数か null。原寸の推定が当たる時（G1 か G2 の候補が安い検査に通った時。位置を渡された撮影では、その候補を使わずに確かめるだけ）、その写像（層 2 を除く）と位置の、継ぎ目の列に沿った差の最大（出力 px）。当たらない時、位置が別の条件の物の時は null。測り方は `SeamDifferencePx`（出力の上で、継ぎ目の列の行 0・32・64… と最後の行）の 1 つで、画面の撮影の後の文の数とライブのログの `seam_difference_px=` も同じ関数から出す。報告の読み手は値を作り直さず（作り直すには profile の写像が要る）、記録の値として読み、範囲（有限で 0 以上、位置と条件が同じで推定が確かな時だけ非 null）だけ確かめる

#### 4.13.3 段 `confirmed` と候補の順

位置は、条件の SHA-256 が撮影の時に読んだ条件と同じで、条件の位置（`basePose`・紙面 0、ビットで同じ。-0 と +0 は同じ）でない時だけ `confirmed` の候補になる。条件が同じで条件の位置の時は G4 だけ。位置が無い時と別の条件の位置の時は、候補は v8 のまま。

| 位置の出どころ | 候補の順（最初に安い検査を通った物） |
|---|---|
| 別の条件の位置、位置が無い | G1・G2・G3・G4（v8 のまま） |
| 条件の位置（出どころによらない） | G4（G1・G2 は確かめるだけで使わない。G3 は作らない） |
| `auto-start`・`auto-button`・`after-capture` | `confirmed`・G4（G1・G2 は確かめるだけで使わない。G3 は作らない） |
| `manual` | `confirmed`・G4（G1・G2 は確かめるだけで使わない） |

- `confirmed` の写像は、`confirmedPosition` の `pose`・`surface` とビットで同じで、層 2 は無い（`geometryLevel.mapping.parallax` は null。`applied.pose` は true）
- 位置が推定の始め・事前分布・範囲の基準に入る事は無い。`registration` は位置を渡さない時とビットで同じ
- `confirmed` の時、層 2 の帯は捨て、ゲートは自分の帯で測る
- 写像が安い検査に落ちた時は `reasons`（`seam-outside-overlap-at-level`・`output-uncovered-at-level`）を残して次へ下げる。手で直した位置が落ちた時は G4（位置は手のまま、窓の側の扱い）
- 撮影の入口で断る位置: 条件の SHA-256 が撮影の条件と同じで、条件の位置でない位置のうち、(1) 出どころが `manual` で姿勢の 4 成分（位置・回り・傾き・高さ。条件の `basePose` からの差）のどれかが `registration.envelope` の外（ちょうど端は内。紙面の範囲は見ない）、(2) 姿勢か紙面のどれかが範囲の外で、条件の `applyBeyondEnvelope` が false、(3) 出どころが `fixed-condition` なのに条件の位置でない。推定も描画も安い検査も始める前に `std::invalid_argument` で断り、JPEG は作らない（書き手が後で落ちて、報告の無い JPEG が残る事を無くす）。範囲の外の自動の位置は、条件が `applyBeyondEnvelope` を認める時だけ使い、`beyondEnvelopeApplied` と警告で言う
- ゲートの広い探索の診断（`wide_search`）は、`confirmed` でも G3・G4 と同じに走らせる（推定が裏に付かない段のため）

読み手が確かめる事（`geometryLevel` の写像に加えて）:

- `used` と level `confirmed` が同値。level `confirmed` は、位置があり、その条件が撮影の条件と同じで、条件の位置でなく、写像が位置とビットで同じ
- `source` が `fixed-condition` の位置は条件の位置（位置と条件が同じ時。上の範囲の決まりの (3)）
- 位置と条件が同じで条件の位置でない時、撮影の入口と同じ範囲の決まり（上の「撮影の入口で断る位置」の 3 つ）に合わない位置の記録は、どの level でも拒否する（書き手も読み手も）
- `seamDifferencePx` が非 null なら、位置と条件が同じで、推定が確か（`verified`・`out-of-envelope`）
- 位置と条件が同じで条件の位置でない時、手の位置の level は `confirmed` か G4、ほかの位置の level は G3 でない

#### 4.13.4 警告と符号（v9 だけ）

警告の符号 `position-by-hand`・`position-from-live`・`estimate-beyond-envelope`、成分の符号 `confirmed-position`。v8 の読み手は拒否する。

- `position-by-hand`（notice、`remedy` `none`、`applied` true）: level が `confirmed` で位置の出どころが `manual`
- `position-from-live`（notice、`none`、`applied` true）: level が `confirmed` で出どころが `manual` 以外
- `estimate-beyond-envelope`（**unverified**、`remedy` `check-camera-mount`、`applied` false、`interpretations` に超えた成分の符号 `camera-position`・`camera-rotation`・`camera-tilt`・`camera-height`、推定の紙面が範囲の外なら `surface-height`・`surface-tilt`）: level が `confirmed` で、原寸の推定が確か（`Trusted`）で、その姿勢の成分か紙面（推定した時の高さ・傾き）が線を超えた時。適用しなかった推定が範囲の外だった事（設置が動いたかもしれない事）を、位置の成分の警告から消さないため。unverified なので `assessment` は `not-judged` で、ゲートが通っても `within-criteria` にならない（所有者の決定。写真が言う設置の動きと、画面で決めた位置で作った JPEG の食い違いを「基準内」と言わない）。JPEG は今のまま確定した位置で作る
- どれも `value` 0・`limit` null・`unit` `rows`（量の無い符号）、`component` `confirmed-position`
- level `confirmed` の `camera-*`・`surface-*`（exceeded）は、推定でなく位置の成分から、G1・G2 の推定の成分と同じ導き方で作る（`applied` true）。`beyondEnvelopeApplied` も位置の成分と紙面で見る
- `assessment` の導き方は変えない。手で直した事・ライブで決めた事は品質の証拠にも不合格の理由にもしない

#### 4.13.5 例（数は例の値）

```
..."pointSource":null,"confirmedPosition":{"referenceCamera":"CAM-A","targetCamera":"CAM-B","serial":9,"source":"manual","baseSource":"auto-button","conditionSha256":"<64 桁>","pose":{"rxDeg":0.25,"ryDeg":-0.125,"rzDeg":0.0625,"txMm":1.5,"tyMm":-0.5,"tzPercent":0.25},"surface":{"h0Mm":1,"slopeX":0.0078125,"slopeY":-0.00390625},"manualEntered":{"seamDxPx":12,"seamDyPx":-4,"rotationDeg":0.20000000000000001}},"confirmedPositionCheck":{"used":true,"seamDifferencePx":1.5},"geometryLevel":{"level":"confirmed",...
```

#### 4.13.6 ログ（撮影の側）

撮影の側の行は、窓が写した値でなく、JPEG の作り手が書いた記録（報告を読み直した物）から書く: `pair_review_confirmed_position given=1 serial=<n> source=<符号> base_source=<符号か none> reference_camera=CAM-A target_camera=CAM-B <9 数> manual_seam_dx_px=<数> manual_seam_dy_px=<数> manual_rotation_deg=<数>（手でない時は manual_entered=none） condition_sha256=<hash> condition_matches=0|1 used=0|1 seam_difference_px=<数か none> level=<符号> quality_accepted=0`。位置が無かった時は `pair_review_confirmed_position given=0 used=0 quality_accepted=0`。9 数は `LivePlacementFields`、2 台の名前は `LivePlacementCameraFields`（ライブの行 `C live_placement serial=… source=… <9 数> condition_sha256=… drawn=1 reference_camera=CAM-A target_camera=CAM-B …` も同じ 2 関数）が書き、数の字面は報告と同じ。

### 4.14 報告 v10（`a0.uncalibrated-still-review.v10`、#434）

G1 と G2 の写像が当てる紙面を、推定した紙面そのものから、継ぎ目の線のまわりに回して継ぎ目をまたぐ傾きを無くした紙面に変えた版。条件 v3 の撮影の報告は、以後すべて v10 で書く（v9 は書かない）。v8 と v9 の読み手は残し、v8・v9 の報告を今までどおり読む。`mapping.surface` の意味が変わり、v9 の読み手は回した紙面の G1・G2 を拒否するので、同じ版には書けない。決まり 8 により版を上げた。

v9 との差はこれだけで、ほかの欄は名前・型・単位・並びとも v9 のまま。

| JSON の名前 | C++ の名前 | 型 | 必須 | 埋める担当 |
|---|---|---|---|---|
| `schema` | （定数） | 文字列 `a0.uncalibrated-still-review.v10` | 必須 | J8 |
| `fixedCompositeRegistration.geometryLevel.surfaceRule`（`coarseShift` の後。最後のメンバー） | `registration.seam_line_lambda` と定数の規則名 | `{rule, lambda}` | 必須（v10 のどの段でも書く） | J8 |
| `geometryLevel.reasons` の要素 | `registration.level.reasons` | 符号 `surface-rule-failed`（v10 だけ） | 条件つき | J8 |

- `surfaceRule.rule`: 文字列 `level-through-seam-line`（v10 が知っている規則はこの 1 つ。読み手は別の値を拒否）
- `surfaceRule.lambda`: 有限の数（2 節の書き方）。継ぎ目の線の λ で、カメラ A の校正した中心の x から紙面の原点の x を引いた値を、その中心の高さで割った物。紙面の原点は出力の raster と継ぎ目の列で決まり、λ は校正だけで決まる（推定には依らない）。撮影の準備（`PrepareCaptureRegistration`）が校正から 1 回だけ作り、段の選び・M0・層 2 の基線の高さ・記録が同じ値を使う。有限でなければ入口で `std::invalid_argument`
- 回した紙面: 推定した紙面（`surface` の欄の値。推定が無ければ 0）を `(h0, slopeX, slopeY)` として、`f = 1 - slopeX × λ`、回した紙面 `(h0 / f, 0, slopeY / f)`。`slopeX` が +0 でも -0 でも `f` は 1 で、`h0` と `slopeY` はビットで同じ。`f` が有限で正でない時（紙面が継ぎ目をまたいでカメラ A から背を向ける時）と、結果が有限でない時は回せない
- G1・G2 の `mapping.surface` は、この回した紙面と値で同じ（`slopeX` は +0）。読み手は推定した紙面と `lambda` から作り直して比べ、推定した紙面そのものや別の λ で回した紙面は拒否する。G1・G2 で回せない紙面の記録も拒否する。G3・G4・`confirmed` の `mapping` は v9 のまま（4.9・4.13.3）で、`lambda` は有限である事だけを確かめる。G1・G2 では `geometryHash` が v9 の同じ記録と違う値になり、G3・G4 では同じ
- 記録の `surface`（4.7）、範囲の比べ、警告は、推定した紙面のまま。回した紙面は G1・G2 の写像にだけ当てる
- v8 と v9 の文に `surfaceRule` があれば拒否し、v10 の文に無ければ拒否する。`surfaceRule` に欠けた・余分なメンバー、数でない・有限でない `lambda`、`null` があっても拒否する

#### 4.14.1 `surface-rule-failed`

推定した紙面を回せなかったために G1・G2 が候補にならなかった事を残す、段を下げた理由の符号（v10 だけ。v8・v9 の読み手は拒否）。

- 書き手が書く時: 推定が確かで、範囲の決め（超えていなければ、または `applyBeyondEnvelope` が true なら）で G1・G2 が候補になる場面で、推定した紙面が回せなかった時。G1・G2 を飛ばして次の候補（位置があれば `confirmed`、なければ G4。G3 は確かでない推定の候補なのでここでは作らない）に進み、`reasons` の先頭に 1 つ書く。手で直した位置（`manual`）では G1・G2 は確かめるだけなので書かない
- 読み手が確かめる事: 2 つ以上は拒否。推定が確かでない時、紙面が回せる時、段が G1・G2 の時に書いてあれば拒否
- 画面の文は、この符号を「推定した紙面の傾きが大きく、継ぎ目の線で水平にした紙面を作れなかったため」と言う（`fixed_composite_registration_text.hpp`）

#### 4.14.2 確定した位置（v10 だけ）

v10 は、`confirmedPosition.surface.slopeX` が 0 でない位置を書かず、読まない（値で比べる。-0 は 0）。位置の紙面は継ぎ目をまたぐ傾きを持たない紙面で、ライブの推定が決めた位置も、手で動かした位置も、条件の位置も、この形になる。

- 撮影の入口は、位置の `slopeX` が 0 でなければ、ほかの何かを作る前に `std::invalid_argument`（`confirmed position: position slope across the width`）で断る。ほかの条件の位置（記録だけで使わない物）も同じ
- 書き手と読み手は同じ検査を通る。v9 は今までどおり傾きのある位置を書き、読む。ほかの位置の検査（`PositionFault`）は変えない

#### 4.14.3 書き手と読み手の拒否

- 書き手: v10 の記録が上の決まりに合わない時（λ が無い・有限でない、G1・G2 の紙面が回した紙面でない、理由の置き方が合わない、傾きのある位置）は `std::logic_error`（文は `report v10 record ` で始まる。例: `report v10 record is not consistent: ...`）。v8 と v9 の書き手は λ を読まず、書く文は今までと同じ
- 読み手: すべて `std::invalid_argument`（文は `report v10: ` で始まる）。保存した報告を開く側は、v10 の schema を v8・v9 と同じ「登録済みの合成」として扱い、中身を上の読み手に渡す

#### 4.14.4 例（数は例の値）

```
..."geometryLevel":{"level":"G2","reasons":[],"applied":{...},"beyondEnvelopeApplied":false,"mapping":{...},"coarseShift":null,"surfaceRule":{"rule":"level-through-seam-line","lambda":-0.125}},"gate":{...
```

### 4.15 報告 v11（`a0.uncalibrated-still-review.v11`、#437）

撮影の後に位置を写真から直した結果（写真の直し）、いつもの道で描けなかった合成を最後の手で描いた理由、画面が警告を出す許容、撮影の入口が断った位置を記録する版。v10 との差はこれだけで、ほかの欄は名前・型・単位・並びとも v10 のまま。決まり 8 により版を上げた（欄と段の符号を足す。v10 の読み手は知らない欄を拒否する）。v8・v9・v10 の読み手は残し、今までどおり読む。

状態: この版の書式、書き手の関数（`FixedCompositeRegistrationJson` の `RegistrationReportFormat::v11`）、読み手（`ReadFixedCompositeRegistrationReport`）、文、試験を入れた。撮影の道は v11 を書いていた（写真の直しを撮影の道で判定する。`ApplyPhotoCorrection`）。今は v13（4.18）を書く。撮影の道が書くのは `compositeFallback` が null、`refusedPosition` が null、`warningTolerance` が `{線, seam-line}` の記録だけ（最後の砦と、入口が断った位置を運ぶ事は後の変更）。保存した報告を開く側は v11 の schema を v8 から v10 と同じ「登録済みの合成」として扱う。v8 から v10 の読み手は残し、前に保存した報告を今までどおり読む。

| JSON の名前 | C++ の名前 | 型 | 必須 | 埋める担当 |
|---|---|---|---|---|
| `schema` | （定数） | 文字列 `a0.uncalibrated-still-review.v11` | 必須 | J8 |
| `fixedCompositeRegistration.photoCorrection`（`confirmedPositionCheck` の後） | `registration.photo_correction` | オブジェクト（4.15.1） | 必須（null は書かず、読まない） | J8 |
| `fixedCompositeRegistration.compositeFallback`（上の直後） | `registration.composite_fallback` | 符号（4.15.3）か null | 必須（null 可） | J8 |
| `fixedCompositeRegistration.warningTolerance`（上の直後） | `registration.warning_tolerance` | `{px, source}`（4.15.4） | 必須（null は書かず、読まない） | J8 |
| `fixedCompositeRegistration.refusedPosition`（上の直後、`geometryLevel` の前） | `registration.refused_position` | `{position}`（4.15.5）か null | 必須（null 可） | J8 |
| `geometryLevel.level` | `registration.level.level` | 符号 `photo-corrected`（v11 だけ。4.15.6） | 条件つき | J8 |

- `fixedCompositeRegistration` の並び: ..., `pointSource`, `confirmedPosition`, `confirmedPositionCheck`, `photoCorrection`, `compositeFallback`, `warningTolerance`, `refusedPosition`, `geometryLevel`, `gate`, `timeBudget`, `geometryHash`
- `confirmedPosition` と `confirmedPositionCheck` の意味は変えない。`confirmedPosition` は渡されたままの位置で、写真の直しで位置が替わっても書き換えない。直した写像は `photoCorrection.correctedMapping` に別に持つ。`confirmedPositionCheck.used` は「合成を渡された位置で作ったか」で、`geometryLevel.level` が `confirmed` である事と同値のまま（`photo-corrected` の合成では false）
- 型は `capture_registration.hpp` の `PhotoCorrectionRecord`・`PhotoCorrectionGate`・`WarningToleranceRecord` と、`RefusedPositionRecord` と、`CaptureRegistration` の 4 つのメンバー（`photo_correction`・`composite_fallback`・`warning_tolerance`・`refused_position`）
- v8・v9・v10 の読み手は、この 4 つの欄がある文と、段 `photo-corrected` を拒否する。v8・v9・v10 の書き手は、この 4 つの欄のどれかがある記録と、段 `photo-corrected` の記録を書かない（`std::logic_error`。文は `report v10 record is not consistent: the record is v11's` の形）。schema が v8・v9・v10 の文にこの 4 つの欄があれば拒否し（欄が多い）、schema が v11 の文に無ければ拒否する（欄が足りない）
- v10 の書き手は、この版を入れる前と同じ文を書く（この 4 つのメンバーを読まない）。撮影の道は v10 を書かなくなった

#### 4.15.1 `photoCorrection`

`{outcome, minimumSeamDifferencePx, seamDifferencePx, givenGate, remadeGate, correctedMapping}`

| 名前 | 型 | いつ有るか |
|---|---|---|
| `outcome` | 12 個の符号のどれか（下の表）。大文字・空白・別の綴りは拒否 | いつも |
| `minimumSeamDifferencePx` | 有限 ≥ 0 か null。条件が持つ「直す下限」（出力 px） | 行 3 以降は数。行 2 は null（条件に下限が無い）。行 1 は null か数 |
| `seamDifferencePx` | 有限 ≥ 0 か null。写真から測った写像と渡された位置の、継ぎ目での差の最大（出力 px） | `confirmedPositionCheck.seamDifferencePx` と同じ値（両方 null か、同じ数）。数がある行は下の表 |
| `givenGate` | `{state, cause, maximumPx, placementMismatch}`（4.10 の `gate.state`・`gate.cause` の符号と、`gate.after.maximumPx` の値。`placementMismatch` は真偽で、継ぎ目のゲートの所見 `global-placement-mismatch` が有る事。警告 `placement-mismatch` と同じ式 `PlacementContradicted`）。最初に作った合成（渡された位置、または撮影が選んだ段）の継ぎ目の判定 | いつも。`state` が `not-run` の時の `maximumPx` は null、`placementMismatch` は偽 |
| `remadeGate` | 上と同じ形か null。写真から測った写像で作り直した合成の継ぎ目の判定 | 行 10・11・12 だけ。作り直しが投げた時は `state` が `not-run`・`cause` が `none`・`maximumPx` が null・`placementMismatch` が偽 |
| `correctedMapping` | `{pose, surface}`（`pose` は 6 値、`surface` は `{h0Mm, slopeX, slopeY}`。層 2 は無い）か null。直した写像 | 行 12 だけ |

`outcome` の 12 個の符号は、判定の表の上から下の順。上の行から順に見て、最初に当たった行が決める。位置が替わるのは行 12 だけ。

| 行 | 符号 | 意味 | この記録が持つ数 |
|---|---|---|---|
| 1 | `not-given` | 撮影が、自分の条件の位置を渡されなかった（位置が無い、別の条件の位置） | 渡された位置が無いか、別の条件の位置。差は null |
| 2 | `kept-not-enabled` | 撮影に直す下限が渡されなかった: 条件に下限が無い（下限の欄を持たない条件。値の改訂は、親にある欄を落とすと道具が断るので、欄が無くなるのは親にも無かった時と、欄の無い改訂へ戻す `rollback` の時）、または呼び手が直した位置を受けると宣言していない（`live_takes_photo_correction` が偽。既定） | 下限は null。位置は渡されている |
| 3 | `kept-by-hand` | 渡された位置は手で直した位置（出どころ `manual`） | 下限は数 |
| 4 | `kept-estimate-not-verified` | 推定が無い・確かでない（確かな推定は `verified` か `out-of-envelope`）、または確かな推定が範囲の内で写真から測った写像（候補）が無い | 差は null。確かな推定が範囲の外の記録は、この行にならない（行 5） |
| 5 | `kept-beyond-range` | 確かな推定が、条件の範囲の外（姿勢の成分、推定した紙面の高さ・傾き、推定器の `out-of-envelope` のどれか）。範囲の外を当てない条件では候補が作られないので、差は null になる。当てる条件では差が数のこともある | 推定は確か（`verified` か `out-of-envelope`）で範囲の外。差は数でも null でもよい |
| 6 | `kept-difference-within-band` | 差が下限以下 | 差 ≤ 下限。推定は `verified`、範囲の内、差は数 |
| 7 | `kept-gate-unmeasured` | 渡された位置の合成の継ぎ目の最大が無い | 差 > 下限。`givenGate.maximumPx` は null（線が使えない時も） |
| 8 | `kept-gate-within-line` | その最大が基準に届かず、配置の食い違いも無い | `givenGate.maximumPx` + 余裕 ≤ 線、かつ `givenGate.placementMismatch` が偽（`GateCallsForRemake` が偽） |
| 9 | `kept-time-budget` | 時間の計画に作り直しの段が入らない | `givenGate.maximumPx` + 余裕 > 線か、`givenGate.placementMismatch` が真（`GateCallsForRemake` が真。行 10〜12 も同じ）。`remadeGate` は null |
| 10 | `kept-remade-unmeasured` | 作り直した合成の最大が無い | `remadeGate.maximumPx` は null |
| 11 | `kept-no-improvement` | 作り直した合成の配置が食い違っているか、余裕より多くは良くなっていない | `remadeGate.placementMismatch` が真か、`givenGate.placementMismatch` が偽で `remadeGate.maximumPx` + 余裕 ≥ `givenGate.maximumPx`（`RemadeIsTaken` が偽） |
| 12 | `corrected` | 位置を写真から測った写像に替えた | `remadeGate.placementMismatch` が偽で、`givenGate.placementMismatch` が真か `remadeGate.maximumPx` + 余裕 < `givenGate.maximumPx`（`RemadeIsTaken` が真。直す前の合成に食い違いがある時は、2 つの最大を比べない）。`correctedMapping` が有り、段は `photo-corrected` |

線は `limits.seamGate.limitPx`、余裕は `limits.seamGate.guardBandPx`。「届く」の式は警告 `seam-displacement` の式と同じ（最大 + 余裕 > 線）。コードにこれらの数の既定値は無い。

#### 4.15.2 読み手と書き手が確かめる事

書き手（`FixedCompositeRegistrationJson`）と読み手は同じ関数で確かめる。書き手の拒否は `std::logic_error`（文は `report v11 record is not consistent: ` の後に下の名前）、読み手の拒否は `std::invalid_argument`（文は `report v11: ` の後に下の名前）。上の行から順に見て、最初に当たった物の名前を使う。

- `photo correction missing`・`warning tolerance missing`: 書き手が、3 つのメンバーのどれかが無い記録を断る（読み手は欄が足りない文を `members` で断る）
- `photo correction outcome`: 12 個以外の符号
- `photo correction lower limit`: 下限が有限で 0 以上でない、行 2 で下限が有る、行 3 以降で下限が無い
- `photo correction seam difference`・`photo correction seam difference against the check`: 差が有限で 0 以上でない、`confirmedPositionCheck.seamDifferencePx` と違う
- `photo correction against the position`: 行 1 は、渡された位置が無いか別の条件の位置の時だけ。ほかの行は、自分の条件の位置を渡された時だけ
- `photo correction against the hand position`: 行 3 は出どころが `manual` の時だけ。行 4 以降は `manual` でない時だけ
- `photo correction row 4`: 行 4 は差が null で、かつ「確かな推定が範囲の外」でない（そうなら行 5）
- `photo correction row 5`: 行 5 は確かな推定が範囲の外（範囲の外は、姿勢の成分・推定した紙面・推定器の状態のどれかで、記録の導き直した欄から言える。`PhotoCorrectionBeyondRange`）
- `photo correction range`: 行 6 以降は、推定が `verified` で、範囲の内で、差が数
- `photo correction row 6`・`photo correction row 7`: 行 6 は差 ≤ 下限、行 7 以降は差 > 下限（等しいのは行 6）
- `photo correction gate maximum`: `givenGate`・`remadeGate` の最大が有限で 0 以上でない、または `state` が `not-run` なのに最大が有る
- `photo correction gate placement`: `givenGate`・`remadeGate` の `state` が `not-run` なのに `placementMismatch` が真
- `photo correction row 7 gate`・`photo correction row 8 gate`・`photo correction row 8 line`・`photo correction row 9 line`: 行 7 は最大が無いか線が使えない（線 > 0、0 ≤ 余裕 < 線 を満たさない）時だけ。行 8 以降は最大が有り、線が使える。行 8 は最大 + 余裕 ≤ 線で `givenGate.placementMismatch` が偽、行 9 以降はそうでない（`GateCallsForRemake`）
- `photo correction remade gate`・`photo correction remade maximum`・`photo correction remade against the first`: `remadeGate` は行 10 以降だけ。最大は行 10 で無く、行 11・12 で有る。行 12 は `RemadeIsTaken` が真（作り直した `placementMismatch` が偽で、最初の `placementMismatch` が真か、作り直した最大 + 余裕 < 最初の最大）で、行 11 はそうでない
- `photo correction mapping`・`photo correction level`・`photo correction mapping against the level`: `correctedMapping` は行 12 だけ。段 `photo-corrected` も行 12 だけ。位置を渡された撮影で、位置を変えなかった行（2〜11。最後の手で作った合成を除く）の段は `confirmed` か G4 だけ（G1〜G3 は v11 では書かず、読まない）。直した写像は、推定の姿勢と、段の写像の紙面（推定した紙面を継ぎ目の線のまわりに回した物。4.14）にビットで同じで、層 2 が無く、段の `reasons` は空
- `refused position with a position`・`refused position outcome`・`refused position without a fallback`・`refused position condition`・`refused position not refused`: 4.15.5（位置の欄の確かめより前に見る）
- `composite fallback`・`composite fallback with a correction`・`composite fallback without the refused position`: 4.15.3
- `photo correction gate against the report's`: 報告の `gate` は、直した時は `remadeGate`、そうでない時は `givenGate` と、`state`・`cause`・`after.maximumPx` が同じで、`placementMismatch` が報告の `gate` の所見（`global-placement-mismatch` が有るか）と同じ（最後の手で作った合成は、自分の `gate` を持つので比べない）
- `warning tolerance`・`warning tolerance source`・`warning tolerance against the seam gate's line`: 4.15.4

読み手は、ほかの拒否（欄の欠け・余り・型の違い・符号・数の字面）も v10 と同じに行い、`photoCorrection` の中の欄の欠け・余りも拒否する。段の選び、時間の計画の段、候補の有無は記録に無いので確かめない（行 4・5・9 の「その行になる理由」が記録から言えない所は、確かめない）。

#### 4.15.3 `compositeFallback`

いつもの道で描けなかった合成を、最後の手で描いた時の理由の符号。いつもの道で描いた時は null。

| 符号 | 意味 |
|---|---|
| `position-refused` | 渡された位置を使えず、条件の位置で描いた |
| `condition-mapping-uncovered` | 条件の位置が安い検査に通らず、写真から測った写像（層 2 なし）で描いた |
| `base-pose-beyond-range` | 条件の位置が範囲の外だったが、条件の位置で描いた |
| `record-rederived` | 描いた後に記録が作れず、同じ写像で継ぎ目の判定を外した記録を作り直した |
| `redrawn` | 描く途中で投げ、推定を回さずに条件の位置で描き直した |

- 読み手と書き手が確かめる事: 5 つ以外の符号は `composite fallback`、行 12（位置を直した）と組む記録は `composite fallback with a correction`、`position-refused` で `refusedPosition` が無い記録は `composite fallback without the refused position`
- 最後の手で描いた合成は、自分の継ぎ目の判定を持つので、報告の `gate` と `givenGate` が違ってよい
- 符号ごとの段・渡された位置の欄・`used`・推定・判定・`outcome` の行の組み合わせは下の表。表の全列は、この符号を書く書き手と読み手（撮影の道が書き始める時）が守る。この版の読み手は、符号と欄（4.15.5）の決まりだけを見る

| 符号 | 段 | 渡された位置の欄 | `used` | 推定 | 報告の `gate` と `givenGate` | `outcome` の行 |
|---|---|---|---|---|---|---|
| null（いつもの道） | 位置を渡されて直していない: `confirmed` か G4。直した: `photo-corrected`。渡されていない: G1〜G4 | 渡されたまま。`refusedPosition` は null | 段が `confirmed` の時だけ真 | 何でも | 直した時は `remadeGate`、ほかは `givenGate` と同じ | 1〜12 |
| `position-refused` | G4 | `refusedPosition` が有る | （確かめの欄が無い） | 何でも | `givenGate` と同じ | 1 |
| `condition-mapping-uncovered` | G2（写真から測った写像。層 2 なし） | 渡されたまま（手の位置も含む）か `refusedPosition` | 偽 | 確かで、写像がある（範囲の外は、条件が当てる時だけ） | 報告の `gate` は写像の合成の物。`givenGate` は `not-run`・最大なし | `refusedPosition` が有れば 1、無ければ 2〜7 |
| `base-pose-beyond-range` | G4 | 渡されたままか `refusedPosition` | 偽 | 回さない（`has_estimate` が偽） | `givenGate` と同じ | 1〜4 |
| `record-rederived` | `confirmed`・G1〜G4（`refusedPosition` が有る時は G4 か G2） | 渡されたままか `refusedPosition` | 段が `confirmed` の時だけ真 | 何でも | 報告の `gate` も `givenGate` も `not-run` | 1〜7 |
| `redrawn` | G4 | 渡されたままか `refusedPosition` | 偽 | 記録に持たない | 報告の `gate` も `givenGate` も `not-run` | 1〜4 |

- どの符号でも `outcome` は `corrected` にならず、`remadeGate` は null。基準点（条件の位置）が範囲の外の記録は、符号が `base-pose-beyond-range`・`record-rederived`・`redrawn` のどれか

#### 4.15.4 `warningTolerance`

`{px, source}`。画面が継ぎ目のずれの警告を出す許容（出力 px）と、その出どころ。判定・書き出し・写真の直しの線ではない（それらは `limits.seamGate`）。

- `px`: 有限で 0 より大きい数
- `source`: `seam-line`（許容は継ぎ目の線そのもの。`px` は `limits.seamGate.limitPx` と同じ値）か `condition`（条件が持つ値。`px` は 0 より大きい任意の数。線より小さくてもよい）。ほかの符号は `warning tolerance source`、`seam-line` で線と違う値は `warning tolerance against the seam gate's line`、`px` が有限で 0 より大きくない値は `warning tolerance`
- 許容が使う人の選んだ値になる前は、いつも `seam-line` で線と同じ値を書く
- `condition` の許容は 0 より大きい有限の数で、線より小さくてもよい。警告と、撮り直すか出力するかの選びだけに効き、判定・書き出し・写真の直しの線は動かさない

#### 4.15.5 `refusedPosition`

`null`、または `{position}`。窓が渡した、自分の条件の位置を、撮影の入口が断った時だけ有る。断った位置は `confirmedPosition` に入れず、この欄に運ぶ（`confirmedPosition` は「使える位置」の欄で、位置の確かめと面の決まりはその上に立つ）。

- `position`: 4.13 の `confirmedPosition` と同じ形の位置か null。位置の確かめ（`position not finite` ほか。4.13）が空の時だけ書き、それ以外は null（運べない値は書かない）
- 有る時の決まり（名前は 4.15.2 の順に見る）: `confirmedPosition` と `confirmedPositionCheck` が無い（`refused position with a position`）、`photoCorrection.outcome` が `not-given`（`refused position outcome`）、`compositeFallback` が有る（`refused position without a fallback`）。`position` が有る時は、`conditionSha256` が記録の条件と同じ（`refused position condition`）で、入口が断る位置（範囲の確かめが空でない、または継ぎ目をまたぐ傾きが 0 でない）である事。入口が通す位置なら断る（`refused position not refused`）
- `compositeFallback` が `position-refused` なら、この欄が有る（`composite fallback without the refused position`）

#### 4.15.6 段 `photo-corrected`

写真の直しで位置を直した合成の段（`corrected` の時だけ）。写像は、`registration.pose` と、推定した紙面を継ぎ目の線のまわりに回した紙面（4.14。`slopeX` は +0）で、層 2 は無い（G2 と同じ形）。

- `applied` は姿勢が true、紙面は写像の紙面が 0 でなければ true、層 2 は false。`registration.applied` と `surface.applied` は段が G1・G2 の時と同じに true
- `reasons` は空。`beyondEnvelopeApplied` は G2 と同じ導き方
- `confirmedPosition` は渡された位置のまま、`confirmedPositionCheck.used` は false。手で直した位置（`manual`）では、この段は書かない
- `geometryHash` は段の符号が入る（G2 とは別の値）
- 警告の導き方は G2 と同じ（推定の成分の警告は `applied` が true）。`position-from-live`・`position-by-hand`・`estimate-beyond-envelope` は段 `confirmed` の時だけで、この段では出ない。段が G1 でないので `geometry-level`（notice）が出る

#### 4.15.7 文（画面と記録に出る日本語）

`fixed_composite_registration_text.hpp` が、記録から作る。符号だけが記録に有り、文は記録に入らない。所有者向けの語（「合格」ほか）は使わない。確かめていない事は言わない。画面の選び（撮り直す・出力する）と、まだ無いボタンは文に書かない。基準を超えている時は、直した後も「基準を超えています」と言う。

- `PhotoCorrectionText(record)`: 行 1 は空（今までの撮影と同じ）。ほかは 1 行。数は記録の物（出力 px、`Q` の桁）。`placementMismatch` が真の合成の最大は、数の前に「測れた所の」を付けて「以内」とは言わず、その合成の配置が食い違っている事を同じ文で言う（行 6・8・11・12。下の各行）
  - `kept-not-enabled`: 「写真で位置を直す設定が条件に無いか、この画面ではまだ使えないため、写真に合わせた直しはしていません」。理由が 2 つ（条件に下限が無い／呼び手がまだ直した位置を受けない）あるので、どちらでも偽にならない形にしている
  - `corrected`: 「写真に合わせて位置を直しました。この JPEG は直した位置で作りました（継ぎ目のずれ A → B、基準 L）」。直した後の最大 + 余裕 > 線なら「。直した後も継ぎ目のずれが基準を超えています」を足す
    - `givenGate` の `placementMismatch` が真: 「写真に合わせて位置を直しました。この JPEG は直した位置で作りました（直す前の合成は、図面の配置が、周りの模様から見た位置と食い違っていました。直した後の継ぎ目のずれ B、基準 L）」。直した後の最大 + 余裕 > 線なら、上と同じ句を足す
    - `remadeGate` の `placementMismatch` が真: 末尾に「。直した後の合成も、図面の配置が、周りの模様から見た位置と食い違っています」を足す
  - `kept-gate-within-line`: 行は最大だけで決まる（最大 + 余裕 ≤ 線）。行 8 では、測れたずれも見込みのずれも線の内なので、継ぎ目の判定が `fail` で原因が `unmeasurable` でない時に残る理由は、配置の食い違いと、ゲートの知らない理由だけ。測れない所がある時と判定できない時は、ゲートの文（`RegistrationGateStateText`）と同じ句を使う。「基準 L 以内」と言うのは、ゲートが確かめた範囲が線の内と言える時（`pass` と、下の 2 行目）だけ。どの場合も「基準内」「通りました」「合格」「基準を超えています」「別の理由」とは言わない
    - `pass`: 「位置はそのままです（継ぎ目のずれ A、基準 L 以内）」
    - `fail` で原因が `unmeasurable`（報告のゲートの `gateFindings` に `dx-unmeasured`・`placement-unverified`・`transition-outside-band` のどれも無い）: 「位置はそのままです（測れた所の継ぎ目のずれ A、基準 L 以内）。継ぎ目のズレを測れない所があります」
    - `fail` で原因が `unmeasurable`（上の 3 つのどれかがある。ゲートが `pass` を「判定できない」に落とすのと同じ 3 つ）: 「位置はそのままです（測れた所の継ぎ目のずれ A）。継ぎ目のズレを測れない所があります」に、最初のその所見の文（例「。図面の配置を確かめられませんでした」）を足す。`compositeFallback` がある記録では、報告のゲートが別の合成の物なので所見を読まず、所見の文を足さない（「以内」も言わない）
    - `fail` でほかの原因（`displacement`・`lift`・`pose`）: 「位置はそのままです（測れた所の継ぎ目のずれ A）。継ぎ目の確かめは基準を外れています」。「測れない所があります」とは言わない。`givenGate` の `placementMismatch` が真なら「。図面の配置が、周りの模様から見た位置と食い違っています」を足す
    - `undetermined`: 「位置はそのままです（測れた所の継ぎ目のずれ A）。継ぎ目のズレを判定できませんでした」。線は言わない。ゲートの確認の設定が合成と食い違っていて判定できなかった時（`transition-outside-band`）は、末尾に「（理由: 継ぎ目の確認の設定に問題があります）」を足す（最後の手段で作った合成は、報告のゲートが別の合成のものなので足さない）
  - `kept-difference-within-band`: 「位置はそのままです。撮った写真から測った位置との差は、継ぎ目で最大 D で、直す下限（F）以下です」。最初の最大が有れば「（継ぎ目のずれ A）」を足す
    - `givenGate` の `placementMismatch` が真: 足す句は「（測れた所の継ぎ目のずれ A。図面の配置が、周りの模様から見た位置と食い違っています）」
  - `kept-by-hand`: 「手で直した位置のままです（自動では直しません）」。差が有れば「。撮った写真から測った位置とは、継ぎ目で最大 D 違います」を足す
  - `kept-no-improvement`: 「撮った写真から測った位置で作り直しても継ぎ目のずれが小さくならないため、位置はそのままです（A → B）。小さくならない状態が続く時は、ワンボタン校正をやり直してください」
    - `remadeGate` の `placementMismatch` が真: 「撮った写真から測った位置で作り直した合成も、図面の配置が、周りの模様から見た位置と食い違っていたため、位置はそのままです（直す前の継ぎ目のずれ A、作り直した合成の測れた所の継ぎ目のずれ B）」。`givenGate` も真なら「直す前の継ぎ目のずれ」を「直す前の合成の測れた所の継ぎ目のずれ」にする。「小さくならない」とは言わない
    - `givenGate` の `placementMismatch` だけが真: 括弧の中を「直す前の合成は、図面の配置が、周りの模様から見た位置と食い違っています。作り直した合成の継ぎ目のずれ B」にする
  - `kept-estimate-not-verified`: 「撮った写真からずれを測れませんでした。位置は前のままです。続く時はワンボタン校正をやり直してください」
  - `kept-beyond-range`: 「撮った写真から測った位置か紙の面が、許される範囲より大きく動いています。設置が動いたかもしれません。位置は前のままです。ワンボタン校正をやり直してください」
  - `kept-gate-unmeasured`: 「継ぎ目のずれを確かめられませんでした。位置は前のままです。仕上がりを見て確かめてください」
  - `kept-remade-unmeasured`: 「撮った写真から測った位置で作り直した合成の継ぎ目のずれを確かめられませんでした。位置は前のままです。仕上がりを見て確かめてください」
  - `kept-time-budget`: 「時間が足りず、写真に合わせて直す処理を省きました。位置は前のままです」
  - 数が無い時は「不明」と書く（数にしない）。知らない符号は文にしない（空）
- `CompositeFallbackText(code)`・`CompositeFallbackText(record)`: 5 つの符号に 1 行ずつ。知らない符号は空
- `WarningToleranceText(record)`: 「ずれの警告を出す許容: 継ぎ目の基準と同じ（P）」（`seam-line`）、「ずれの警告を出す許容: 条件で選んだ値（P）」（`condition`）
- 段の名前（`GeometryLevelName`）: 「写真に合わせて直した位置（紙の浮きは補正しない）」。段の文（`GeometryLevelText`）は、この段に「理由: 上の段に必要な推定が確かでないか、使えなかったため」を付けない

#### 4.15.8 試験

`m2_capture_registration_contracts`（`ReportV11`）: 12 個の行のそれぞれの往復（書き手の文が、試験の組み立て関数 `ReportV11MembersJson` の独立した文と同じ位置に同じ字で入る、読み戻してビットで同じ）、v8・v9・v10 の文が今までどおり読める、v11 と v10 の schema の取り違えを断る、v8・v9・v10 の書き手が v11 の記録を断る、上の確かめの名前ごとの拒否（書き手と読み手の両方）。`m2_fixed_composite_registration_text_contracts`: 文。`still_review_registration_contracts`: 保存した報告を開く側が v11 を開く。

### 4.16 結果の画面からの作り直しの版と意図の記録（#445）

撮影用アプリの結果の画面で位置を手で直し、保存した 2 枚の写真から合成を作り直した版の置き場所と、版ごとの意図の記録。設計 11.19 の #445 の段落、`docs/WPD_STILL_REVIEW.md` の「結果の画面での作り直し」と組で読む。※未実装: 作り直しの流れはまだ作業中で、この節は作業中の実装（`wpd_camera_agent_v3_capture_job.hpp`・`wpd_camera_agent_v3_session.hpp`）から書いた。

#### 4.16.1 版のフォルダと報告

- 置き場所: run の下の `review-rNNNN/uncalibrated-review.{jpg,json}`。`NNNN` は 4 桁で `0002`〜`0999`（`record_store::ReviewRevisionNumber`）。版 1 は撮影の合成の `review/` で、作り直しは版 1 と前の版を書き換えない。フォルダは排他で作る（既に有れば作り直さない）
- 報告は v13（4.18。v11 以降のどの版でも親にできる）。版を表す欄は足さない（スキーマは変えない）。版の番号はフォルダの名前だけが持つ
- `confirmedPosition`: 手で入れた量の合計（版 1 の位置が持っていた量 + 結果の画面で入れた量）が 0 でなければ、`source` は `manual`、`baseSource` は元の位置の出どころ、`manualEntered` は合計。合計が 0 なら、元の位置の `pose`・`surface` と出どころをそのまま書き、`baseSource` と `manualEntered` は null（4.13.1 の「合計が 0 に戻った位置は手で直した位置ではない」と同じ）。`serial` は撮影に渡された位置の通し番号（無ければ 0）、`conditionSha256` は親の報告の条件の物
- 警告と文は 4.13〜4.15 の導き方のまま（作り直しのための符号は足さない）
- `timeBudget`（4.11）の意味は作り直した版で変わる。段 1〜3 の 4 つ（`coarse`・`fine-and-fit`・`parallax`・`fold-refit`）の `plannedStages`／`skipped` は、親の報告から写した物（最初の撮影でその段が走ったか、落とされたか）。残りの 3 つ（`wide-search-diagnostic`・`band-measurement`・`gate`）は、作り直しの時に、［作り直す］を押した時刻から 180 秒の残りで計画し直した物。7 つの段が 1 回ずつ 5.4 の順に入る事は v11 と同じ

#### 4.16.2 意図の記録（`state/revision-NNNN.json`、`a0.wpd-result-revision.v2`）

版のフォルダと一緒に、合成を作る前に排他で書く（`WpdAgentRevisionIntentText`）。Agent はこの記録を読まない（何を作り直そうとしたかを後から人と道具が見るための記録）。書けなかった時は作り直さず、結果の画面は失敗を出す。

UTF-8、改行なし、欄はこの順。

```json
{"schema":"a0.wpd-result-revision.v2","runId":"<runId>","revision":2,"shownRevision":1,"prior":{"path":"review/uncalibrated-review.json","sha256":"<64 桁>"},"conditionSha256":"<64 桁>","root":{"kind":"confirmed","baseSource":"auto-button","pose":{"rxDeg":0,"ryDeg":0,"rzDeg":0,"txMm":0,"tyMm":0,"tzPercent":0},"surface":{"h0Mm":0,"slopeX":0,"slopeY":0}},"counts":{"root":{"seamDx":0,"seamDy":0,"rotation":0},"delta":{"seamDx":4,"seamDy":0,"rotation":0},"total":{"seamDx":4,"seamDy":0,"rotation":0}}}
```

（数は例の値）

| 欄 | 型 | 中身 |
|---|---|---|
| `schema` | 文字列 | `a0.wpd-result-revision.v2` |
| `runId` | 文字列 | 撮影の run ID |
| `revision` | 整数 | この版の番号（2〜999） |
| `shownRevision` | 整数 | ［作り直す］を押した時に画面に出ていた版（版 1 なら 1） |
| `prior` | `{path, sha256}` | 親の報告。`path` はいつも `review/uncalibrated-review.json`、`sha256` はその SHA-256（64 桁の小文字 16 進） |
| `conditionSha256` | 文字列 | 条件のファイルの SHA-256 |
| `root.kind` | 符号 | 手で入れる量の起点。`photo-corrected`（撮影が写真で位置を直した）／`hand`（撮影に手で直した位置が渡された）／`confirmed`（手で直していない位置が渡され、それで合成した）／`condition`（条件の位置で合成した。段 G4） |
| `root.baseSource` | 符号 | 起点の出どころ。`fixed-condition`／`auto-start`／`auto-button`／`after-capture`（4.13.1 の `source` の語。`manual` は入らない） |
| `root.pose` | `{rxDeg, ryDeg, rzDeg, txMm, tyMm, tzPercent}` | 起点の姿勢。数は 2 節の書き方（`FormatRecordNumber`） |
| `root.surface` | `{h0Mm, slopeX, slopeY}` | 起点の紙面（層 2 は無い）。数は同上 |
| `counts.root`・`counts.delta`・`counts.total` | `{seamDx, seamDy, rotation}` の整数 | 起点が持っていた手の量、結果の画面で入れた量、その和。単位は最小の刻みの数（4.13.1 の `manualEntered` と同じ刻み。`seamDx`・`seamDy` は 1 が 1 px、`rotation` は 1 が 0.05°） |

v1 との差は `counts` の `seamDx`・`seamDy` の単位だけ。`a0.wpd-result-revision.v1` の記録では 1 が 4 px（v2 では 1 が 1 px、#471）。欄の名前・型・並びは同じなので、2 つの記録の数を比べる時は `schema` を見る。

### 4.17 報告 v12（`a0.uncalibrated-still-review.v12`、#456）

継ぎ目の合否に使わなかった行で、ずれが合否と同じ線を超えていた時の警告を足す版。v11 との差は警告の符号 1 つだけで、ほかの欄は名前・型・単位・並びとも v11 のまま。決まり 8 により版を上げた（警告の符号の集合が変わる）。

| JSON の名前 | C++ の名前 | 型 | 必須 | 埋める担当 |
|---|---|---|---|---|
| `schema` | （定数） | 文字列 `a0.uncalibrated-still-review.v12` | 必須 | J8 |
| `warnings[].code`・`assessment.exceeded[]` | `WarningCode::seam_unused_rows_beyond` | 符号 `seam-unused-rows-beyond`（v12 だけ） | 条件つき | J8 |

- 警告 `seam-unused-rows-beyond`: class `exceeded`、component `seam`、unit `px`、remedy `none`、`applied` false、`interpretations` は空。`value` は、記録の `gate.corrected.maximumPx`（紙の浮きの補正の側の行を同じ組で測った最大。判定には使っていない）に `limits.seamGate.guardBandPx` を足した値、`limit` は `limits.seamGate.limitPx`。`seam-displacement` と同じ式（`SeamLineExceeded`）で、同じ線と比べる
- 出す条件: `gate.state` が `pass` で、`gate.corrected.maximumPx` が測れていて、その値が線を超えている時だけ。合否に使った行（`gate.after`）が線を超えている時は `seam-displacement` が出るので、この警告は出ない。`gate.corrected` が無い（分けていない）記録には出ない。1 つの記録に 1 つまで
- 判定と文は変えない。ゲートの状態・原因・各警告・撮影の結果の選択肢（撮り直す・出力する）はそのまま。出力は止めない。class が `exceeded` なので `assessment.state` は `outside-criteria` になる
- 文（画面と結果の `warnings[].text`）: 「【基準外】継ぎ目の合否に使わなかった所で、ずれが基準を越えています（最大 約 N mm、基準 M mm）。継ぎ目がずれているかもしれません。合成を見て、撮り直すか出力するかを選んでください」。N は `value`、M は `limit` を画素の大きさで mm にした値（画素の大きさが無い時は px のまま）。直し方の 1 行は付けない（remedy `none`）
- v8・v9・v10・v11 の読み手は、この符号がある文（`warnings` と `assessment` のどちらでも）を拒否する（`warning code`・`assessment code`）。v8〜v11 の書き手は、この警告を持つ記録を書かない（`std::logic_error`。文は `report v11 record is not consistent: warnings` の形）
- v8〜v11 の読み手は、この警告を出す条件に当たる記録でも、この警告を除いた導き方と比べる（v12 より前に書かれた報告は、今までどおり読める）。v12 の読み手と書き手は、条件に当たるのにこの警告が無い記録を拒否する（`warnings`）
- 撮影の道は v12 を書いていた（今は v13。4.18）。結果のパイプの警告の符号にも同じ綴りを足した（`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`、26 個）

#### 4.17.1 試験

`m2_capture_registration_contracts`（`ReportV12`）: 線の内側（最大 0・0.5・線から余裕を引いた境の 0.75）では出ない、線を超える時だけ 1 つ出て `exceeded`・`outside-criteria`・値と線が `seam-displacement` と同じ形、v12 の往復、v11 の書き手と読み手の拒否、警告を除いた v11 の報告が今までどおり読める事。文は `fixed_composite_registration_text_tests`、パイプの符号は `wpd_camera_agent_protocol_v3_tests`・`agent_stage3_capture_tests`・C# の `WpdCameraAgentProtocolV3Tests`。

### 4.18 報告 v13（`a0.uncalibrated-still-review.v13`、#456）

後から調べ直すための数を 3 つ足す版（所有者の答え 2026-12-15「はい、足す」）。足すのは記録だけで、画面の見た目も、合成の結果も、ゲートや警告の判定も変えない。v12 との差はこの 3 つの欄だけで、ほかの欄は名前・型・単位・並びとも v12 のまま。決まり 8 により版を上げた（欄を足す。v12 以前の読み手は知らない欄を拒否する）。

| JSON の名前 | C++ の名前 | 型 | 必須 | 埋める担当 |
|---|---|---|---|---|
| `schema` | （定数） | 文字列 `a0.uncalibrated-still-review.v13` | 必須 | J8 |
| `fixedCompositeRegistration.layout.bandMeasureHalfWidthPx` | `CaptureRegistration::band_measure_half_width_px` | 整数（1 以上、`layout.bandHalfWidthPx` 以下）か null。`bandHalfWidthPx` の次（`layout` の最後） | 必須（v13 は欄が必ずある。値は null 可） | J8 |
| `fixedCompositeRegistration.registration.diagnostics.counts.anchorBlocks` | `RegistrationDiagnostics::anchor_blocks` | 整数。`consistentBlocks` の次（`counts` の最後） | 必須 | EST、J8 |
| `fixedCompositeRegistration.gate.placement.byEstimate` | `RegistrationGateResult::placement_by_estimate`（`PlacementByEstimate{unique_blocks, consistent_blocks}`） | null か `{uniqueBlocks, consistentBlocks}`（整数 2 つ）。`verifiedBy` の次（`placement` の最後） | 必須（値は null 可） | GΩ、J8 |

- `bandMeasureHalfWidthPx`: 層 2 の点を測った帯の半幅（px）。撮影の道は、設計の `band_measure_half_width_px`（0 は推定器の帯の意味）と推定器の帯 `layout.bandHalfWidthPx` の小さい方を書く（`RegistrationGateRequest::band_measure_half_width_px` の決め方と同じ。`MakeRegistrationGateLayout`）。帯の測定の段が走らなかった記録は null。値が 0 か `bandHalfWidthPx` より大きい記録は、書き手が `std::logic_error`（`report v13 record is not consistent: layer two band`）、読み手が `report v13: layer two band` で拒否する。作り直し（#445）は親の報告の値を写す（層 2 を写すのと同じ。親が v13 より前の報告なら null のまま）
- `anchorBlocks`: 推定が位置合わせの決め手にした模様の数（`RegistrationDiagnostics::anchor_blocks`）。`counts` に今まで無かった。v13 より前の報告から読んだ記録は 0（書かれていなかった。0 個だった事ではない）。`consistentAnchorBlocks` と `rivalAnchorSupport` は足さない（読み戻した記録では 0 のまま。`AssessEvidenceShortage` には撮影の道のメモリ上の推定を渡す）
- `byEstimate`: ゲートが B の置き場所を支える推定として渡された物の 2 つの数。ゲートに渡したのは G1・G2 で、推定が信頼でき、全体のずれの矛盾が 0 の時だけ（`MeasureGateStages`）。それ以外は null。目印がその置き場所を確かめた（`verifiedBy` が `anchors`）時も、渡した数は残る（`verifiedBy` が使ったかどうかを言う）。2 つの数は `registration.diagnostics.counts.uniqueBlocks`・`consistentBlocks` と同じ物（撮影の道は同じ場所から埋める）。**一致を書き手と読み手が確かめる**: 違う記録は `placement by estimate counts`、走っていないゲートに数がある記録は `placement by estimate of a gate not run`、`verifiedBy` が `estimate` なのに `byEstimate` が null の記録（ゲートは推定を渡された時だけ推定で確かめる）は `placement verified by estimate without one` で拒否する
- 読み方: v8〜v12 の読み手はこの 3 つの欄がある報告を拒否する（欄の名前が厳格）。v13 の読み手は欄が無い報告を拒否する。v8〜v12 の報告は今までどおり読め、読んだ記録の 3 つは空・0・空。v8〜v12 の書き手はこの 3 つを書かない（記録に値があっても落とす）。v12 の警告 `seam-unused-rows-beyond` の導き方は v13 でも v12 と同じ
- 警告との関係（`DropWarningsOfLaterVersions`・`IsWarningCodeOfV12`）: v13 は v12 の警告をそのまま持つ（v12 以降は同じ導き方）。理由の語 `patterns-disagree`（5.4）は v13 でも同じに書き、読む
- Python や生の経路にこの 3 つを書く物は無い（2026-12-15 に `src` と `tests` を `uniqueBlocks`・`anchorBlocks`・`bandMeasure`・`placement_by_estimate` で検索して確認。`fixed_composite_recalibration.cpp` が `uniqueBlocks`・`anchorBlocks` を書くのは別の記録）。C#（`src/m3`）は報告の schema の文字列も、この欄も読まない（同じ検索で一致なし）
- ログ（撮影の側、`pair_review_registration`）の 1 行目の末尾に `anchors=N band_measure_half_width_px=N|none placement_by_estimate=U/C|none` を足した。記録を見直すための文で、判定には使わない

#### 4.18.1 試験

- `m2_capture_registration_contracts`（`ReportV13`）: 3 つの欄の場所と往復、空の記録（null・0・null）、v12 の書き手が 3 つを落とす事と v12 の報告が今までどおり読める事、v8〜v12 の読み手が v13 の報告を拒否し v13 の読み手が欠けた報告を拒否する事、帯の幅 0 と 257・`byEstimate` の数の食い違い・`verifiedBy` が `estimate` で `byEstimate` が無い記録・走っていないゲートの `byEstimate` の拒否。`BandStageAnchors` の中で、撮影が書く帯の幅が設計と推定器の帯の小さい方（0 は推定器の帯）に等しい事と、置き場所を推定で確かめた時の `byEstimate` が推定の数に等しい事
- `still_review_registration_contracts`（`ReadsOlderReports`・`RemakeFromSavedPhotos`）: v12 と v11 の報告のファイル全体を `LoadSavedStillReview` が読む事と、それを親にした作り直し（#445）が推定を走らせずに v13 の親の作り直しと同じ JPEG と記録（v12 の形で）を作る事。作り直しが親の帯の幅・anchors を写す事
- `pair_review_registration_contracts`・`seam_crops_contracts`: 撮影の報告が v13 である事、ログの数

### 5.1 警告の符号（`code`）と `class`・`remedy`

設計 11.17.2 の 22 個から `surface-scale` を外した 21 個（所有者の決定 10）に、v9 の 3 個と v12 の 1 個を足して 25 個。`class` と `remedy` は設計の表のとおり。

| `code` | `class` | `remedy` |
|---|---|---|
| `camera-position` | exceeded | `check-camera-mount` |
| `camera-rotation` | exceeded | `check-camera-mount` |
| `camera-tilt` | exceeded | `check-camera-mount` |
| `camera-height` | exceeded | `check-camera-mount-or-focus` |
| `surface-height` | exceeded／notice | `place-drawing-again`（exceeded）／`none`（notice） |
| `surface-tilt` | exceeded | `place-drawing-again` |
| `output-edge-uncovered` | exceeded | `place-drawing-again` |
| `seam-lift` | notice | `none` |
| `seam-lift-limit` | exceeded | `shift-drawing-horizontal` か `place-drawing-again` |
| `fold-near-seam` | notice | `shift-drawing-horizontal` |
| `gutter-in-band` | notice | `shift-drawing-horizontal` |
| `seam-displacement` | exceeded | 原因で選ぶ（設計 11.22.3） |
| `seam-dx-unmeasured` | unverified／notice | `review-visually`（unverified）／`none`（notice）。設計 11.30 |
| `seam-unmeasurable` | unverified／notice | `review-visually`（unverified）／`none`（notice）。設計 11.30 |
| `placement-unverified` | unverified | `review-visually` |
| `placement-mismatch` | exceeded | `retake` |
| `gate-configuration` | unverified | `contact-technician` |
| `gate-not-run` | unverified | `review-visually` |
| `seam-wide-search` | notice | `none` |
| `geometry-level` | notice | `none` |
| `time-budget` | notice | `none` |
| `position-by-hand` | notice | `none`（v9 のみ。4.13.4） |
| `position-from-live` | notice | `none`（v9 のみ） |
| `estimate-beyond-envelope` | unverified | `check-camera-mount`（v9 のみ。4.13.4） |
| `seam-unused-rows-beyond` | exceeded | `none`（v12 のみ。4.17） |

### 5.2 成分の符号（`component`）

`camera-position`、`camera-rotation`、`camera-tilt`、`camera-height`、`surface-height`、`surface-tilt`、`output-edge`、`seam-lift`、`fold`、`gutter`、`seam`、`placement`、`gate`、`geometry-level`、`time-budget`（※仮。設計は例だけを挙げている）。v9 だけ `confirmed-position`。

### 5.3 直し方の符号（`remedy`）

`shift-drawing-horizontal`、`place-drawing-again`、`check-camera-mount`、`check-camera-mount-or-focus`、`retake`、`retake-then-recalibrate`、`review-visually`、`contact-technician`、`none`。紙を押さえる・平らにする・重しや板を使う符号は作らない（所有者の決定 5）。

### 5.4 その他

- 段（`level`）: `G1`／`G2`／`G3`／`G4`、v9 だけ `confirmed`（4.13.3）。段を下げた理由の符号は `seam-outside-overlap-at-level`、`output-uncovered-at-level`（設計 11.18）、v10 だけ `surface-rule-failed`（4.14）。符号を足す時は 1 節の 6
- 層 2 の理由の符号: `not-implemented`（層 2 が入る前の固定値。今は書かない）、`disabled`、`pose-untrusted`、`time-budget`、`baseline-unmeasured`、`too-few-points`、`beyond-lift-line`、`layer-two-failed`（層 2 か、その下の写像 M0・帯の測定が例外を投げた）（`parallax_correction.hpp` の注）。行の `reason` の符号も同じ注
- 推定の理由の符号に増えた物（`registration.reasons`）: `repeating-only`、`coarse-ambiguous`、`time-budget`（`content_registration.hpp` の注）、`estimate-failed`（推定か、その設定の検査が例外を投げた。撮影の経路が書く）、`patterns-disagree`（#456。模様はあったが互いに合わなかった事。`unique-blocks` が最初の理由で（`too-few-points` には足さない。点が少なすぎて止まった時は、前と同じ「測れた点が足りません」の側の文）、`AssessEvidenceShortage` が「目印が足りない」でなく疑いと言った時だけ、撮影の経路が推定の直後に理由の列の最後へ 1 つ足す。読み手は理由の列に何も制限をかけないので版は上げなかった（足した時の報告は v12。後の v13 は別の理由で、この符号は v13 でも同じに書き、読む）。境目: 足す前に書かれた報告はこの符号を持たず、前と同じ文で読まれる。この符号は 2 番目以降にだけ入り、最初の理由は変わらない。この符号を知らない読み手は最初の理由で文を選ぶので、前と同じ「足りない」側の文になり、位置を当てる・合成する事は変わらない。「食い違いました」の文が出るのは、この符号を知る読み手だけ）
- 折り目の種類: `fold`／`gutter`
- 層 2 の点の出所を使わなかった理由（`pointSource.fallbackReason`）: `edge-share`（探索の端に当たった点の割合が線を超えた）、`no-points`（止め方を通った点が無い）、`measurer-failed`（速い測定が例外を投げた）。符号を足す時は 1 節の 6
- 時間の予算の段（落とす順）: `wide-search-diagnostic`、`band-measurement`、`parallax`、`fold-refit`、`fine-and-fit`、`coarse`、`gate`（合成・符号化・書き込み・報告は落とさない）

## 6. 予約の欄

名前だけを決めて、中身を担当が決めるまで固定しない物。書式には出ても、中身は次の値で書く。

| 欄 | 今の書き方 | 決める担当 |
|---|---|---|
| 条件 `registration.live` | `null`（ライブの推定は接続済み。null の間は走らない） | 所有者（値の案は LC、設計 11.29 N4） |
| 条件 `revisionRules.manualAdjustmentMaxSeamPx` | `null`（上限なし） | 所有者の決定 9 により null のまま |
| 条件 `registration.surfaceScaleWarnPercent` の値 | `null`（警告なし） | 所有者の決定 10 により null のまま |
| 報告 `registration.design` | `{}` | 設計定数が決まった担当 |

前にこの表にあった報告の `parallax.design`・`gate.design`・`registration.display.outputFrame`・`parallax.profile` の要素・`folds` の要素・`gate.lift`・`gate.wideSearch` は、中身を決めた（4.6・4.8・4.10）。読み手はその中身を厳格に確かめる。

## 7. 設計・追補・依頼文との差

所有者の決定を優先した点。

- 縮尺の狂いの警告は出さない（決定 10）: 警告の符号 `surface-scale` を外し、`surface.exceeded` の `scale` を外した。条件の `surfaceScaleWarnPercent` と報告の `surface.scale` は残す
- 手直しの量に上限は設けない（決定 9）: `revisionRules.manualAdjustmentMaxSeamPx` は null＝上限なし。この値で拒否する入口、警告の符号は宣言しない。追補 11.19.3 の「null の間は `manual-adjustment` を受け付けない」は採らない
- 紙を押さえる運用はしない（決定 5）: 直し方の符号に当たる物は無い
- 合成の処理が 180 秒以上かかること自体が誤り（決定 11）: `timeBudget` は安全網として残す。「合成は未作成」を通常の状態として表す欄は無い
- 範囲を超えた推定は確かなら当てて警告（決定 2）、浮きの線は 1.0 mm（決定 3）: 条件の値であり、コードの既定値ではない

- 欄 `pointSource`（4.8.1）を v8 に足した。足したのは v8 が main に入る前で、その時の決まり（main に入るまで凍結しない。状態の節）により版は上げず、1 節の決まり 1（書き手・読み手・試験の組み立て・この文書を同じ commit で）に従った。この欄を持たない v8 の報告は、読み手が欠けた欄として拒否する。v8 が main に入った後に欄を足す変更は、v9〜v11（4.13〜4.15）のように版を上げている

追補と依頼文の食い違いで追補に合わせた点（関数名など）は、実装の報告に別に挙げる。
