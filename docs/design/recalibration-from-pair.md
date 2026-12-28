# 撮影の 1 組から校正を取り直す（#434）

カメラの間隔を変えた時に、レンズの校正を最初からやり直さず、1 組の撮影だけで CAM-B の写像を取り直して新しい条件の改訂を足す。この文書は計算の部分（`src/m2/fixed_composite_recalibration.*`）の設計と決まりを書く。画面と確定の書き込みは別の層の仕事で、ここでは扱わない。書式は `fixed-composite-registration-formats.md`、profile の欄は `rig-profile-v2.md` の `/calibration` の注、改訂の種類は `fixed-composite-registration.md` の 11.19.3。

## 1. 何を変え、何を変えないか

- 変えない: レンズ（K と 5 係数）、CAM-A の写像、撮影の経路、方針ファイルの値、`seam_gate.*`、前の改訂と前の profile（消さない・上書きしない）
- 変える: CAM-B の「文書 → 画像」の写像だけ。両台で撮った 1 組から B の姿勢 p-hat（6 自由度）を求め、`PoseModel(B).CameraHomography(p-hat)` を B の `documentToImage` にした新しい draft profile を作る。A のブロックは親のまま。新しい profile では p_b = 0
- 新しい条件は改訂として 1 つ足す（種類 `recalibrated`）。profile・出力ラスタ・継ぎ目の列を親と変えてよい唯一の種類

p_b に大きな値を入れずに profile を作り直す理由: p_b は「校正から範囲の内」が撮影とライブの読み手の決まりで、範囲を超える移動を p_b に入れるとこの決まりを崩す。profile に焼き込めば決まりはそのままで、範囲も新しい位置が中心になる。写像としては同じ（H0 · G(p-hat) = H(p-hat)）。

前提: 間隔を変える時、レンズ（焦点距離・ピント）と A の向きは変えない。広げるのは B を基線の向きへ動かすこと。これが崩れた時（B が振れた、高さやズームを変えた）は 5 節の線で確定させない。

## 2. 流れ

| 段 | 関数 | 中身 |
|---|---|---|
| R1 広く探す | `EstimateWideStart` | 原画像 2 枚で重なりを広く探す（`EstimateOverlapSimilarity`。重なりが幅の 10〜90 %）。合意したタイルの点を A・B それぞれの校正の写像の逆で文書の mm へ移し、文書面の剛体のずれ（tx, ty, rz）を最小二乗で求めて初期の姿勢 p0 とする。半回転の取付は画像を回してから探し、点を保存順へ戻す。重なりが決まらない時だけ `no-overlap`（理由は R1 の理由）。R1 が決めた p0 の動き（左右・上下・回り）は、R2 の姿勢が無い断りでも「目安」として画面と報告に出す |
| R2 細かい合わせ | `ProposeRecalibration` の内 | `EstimateRegistration` を 6 自由度（紙面なし）で、base_pose = p0、条件の範囲・閾値・幾何で回す。`verified` が要る。出力ラスタは p0 で 3 節の決め方で決め、継ぎ目の列はその p0 での重なりの帯の中央（`keep_previous` なら親の列）。ラスタか帯が取れなければ R2 は回らない（`band-uncovered`・`range-collapsed`） |
| R3 焼き込み | `ReanchoredProfileText` | 新しい draft profile の文字列。`RigProfileV2::Parse` を通す |
| R4 作る時の検査 | `ProposeFromPose` | 出力ラスタ（`ProposeRaster`。右端は B の動きに合わせ、上下は B が写る行まで縮める。3 節）と継ぎ目を決め、親の値を詰めた要求で `MakeFixedCompositeConditionV3`（ファイルを読まない純粋な関数）を呼び、`MakeFixedCompositeCreationCheckV3` を通す。検査の判定と文は変えない |
| 確かめ | `VerifyCandidate` | 新しい profile で製品と同じ設定の推定をもう一度回し、継ぎ目の列の上のずれを測る（5 節の 3） |
| R5 見本 | `SelectionOfCandidate` | 候補をメモリの中の selection にする。合成は既存の関数（撮影の経路が使う `ComposePairWithSelection`）に渡す |

`ProposeRecalibration` は R1 から確かめまでをつなぐ。ファイルを読まず、書かない。時刻、SHA-256 の提供、推定器の設計定数、停止の合図は呼び手が渡す。

## 3. 継ぎ目の列と出力の範囲

どちらも切り替えられる作りで、既定は所有者が選んだ側（継ぎ目は重なりの真ん中、範囲は B に合わせる）。A と B を同時に動かして間隔を広げる使い方もあるので、画面と案内の文は「B を動かした時」と決め打ちせず、「カメラの間隔を変えた時」「A に対する B の位置」と書く。

| 選ぶ物 | 既定 | もう一方 |
|---|---|---|
| 継ぎ目（`SeamPlacement`） | `band_center`: 新しい profile での重なりの帯の中央。origin は `band-center-provisional`。撮るたびの合わせ込みが一番効く | `keep_previous`: 親の列（図面の上で同じ位置）。origin は `operator`。重なりの端に近くなると検査 (a) で落ちて確定させない |
| 出力の範囲（`RasterPlacement`） | `follow_camera_b`: 左端と DPI は親のまま。右端は B の覆いの右端が動いた量だけ動かし（広げた分だけ広げる）、上端と下端は B が写る行まで縮める（広げない）。決め方は 3.2。マットの道で継ぎ目も `band_center` の時は、先に範囲を 2 台に写っている所から決め直す（3.3。#470） | `keep`: 親のまま（広げた分は合成に入らない）。上下にずれて B が写っていない行が出る時は `band-uncovered` で断る |

### 3.1 所有者の決定（#439）

次の 6 つは所有者が決めた。変えるには所有者の決定が要る。

1. 校正を取り直した時、カメラが上下にずれていた分までは、合成の範囲の高さが縮んでよい。縮んだ量は mm で必ず画面と報告に出す。確定のボタンは今のまま（高さが縮む時も、確認の段は増やさない）
2. 見せ方は、画面の「合成の画像の大きさ」の行に、高さの前と後と、「図面の下（または上）の約 N mm は合成に入りません」を足す。判定の行（1 行目）には添えない
3. `follow_camera_b`（範囲は B に合わせる）に上下の追従も含める。別の設定は足さない。`keep` は今のまま
4. #439 は、手元の main を公開する前に入れる。校正の報告の書式は v1 のままにする（6 節）
5. カメラが回って、継ぎ目のあたりで B の写る端が動いた分も、上下にずれた分と同じに数え、その分まで合成の範囲の高さを縮めてよい
6. 左右に大きく離し、さらに上下にもずれた組で、ずれた分より多く削らないと作る時の検査を通らない時は、余分に削って通さず「この校正は使えません」で止める（直し方は画面の案内のとおり、間隔か上下の位置を元に近づけて撮り直す）。追記（#470）: これは 1 組の道の話として残る。マットの道は、止まる前に範囲を決め直し（3.3）、合わせ込みの幅も狭めて試す。幅を狭めて通った時は警告つきで出す（ADR-0048 の「所有者の要件と決定」の 11〜13）

### 3.2 範囲の決め方（設計が決めた細部）

3.1 の決定を実現するために設計が決めた。所有者の決定そのものではなく、実装と試験で守る。

- **縮めるだけで、広げない**（親の範囲に付いていく決め方の話。範囲を決め直す時は 3.3）: 上端と下端は親の外へ広げない。A の覆いは動かないので、親の上下の外は A が写る保証が無い。縮む量の下限は置かない（線を置く時は所有者の決定が要る）。左端と DPI は親のまま。ただし、図面の写真から作り直した仮の条件から始める時（並びへ運んだ仮の条件を作れず、マットの組がある時。#463）は、その仮の条件の範囲が出発点になり、左端は左のカメラが見える所まで内側へ寄る。寄せた幅は結果の行に mm で出し、止めない（ADR-0051 決定 5 の追記）
- **今の流れが通る組は今のまま（門 1）**: 親の全行で帯が取れ、その中央の列で、作る時の検査が名指しで断る条件（全行・基準の姿勢と範囲の軸の両端で、継ぎ目の列が A と B の両方に写り、A が継ぎ目から混ぜ幅の半分先の列まで写る）が成り立つ組は、上下を動かさず、右端だけを下の「右端」の決め方で動かす。どの行も B の覆いが B の右の辺で終わる組（左右だけ動かした組の多く）では、結果（範囲・継ぎ目・B の写像・候補の文字列とハッシュ）がビットで今と同じになる。門 1 は検査の必要条件で、十分条件ではない。門 1 を通って削らない組を、検査が範囲の頂点を数えて断る事がある（9 節）
- **門 1 の継ぎ目の列**: 候補と作る時の検査が使う関数（`FixedCompositeProvisionalSeamColumn`。右端だけを動かした範囲と B の新しい写像）で出す。全行の帯が取れずにこの関数が投げる時は門 1 を飛ばす（その範囲は作る時の検査が断る）。継ぎ目を親の列に置く時は親の列
- **削る量は、B がずれた分まで**: 削ってよい量は、継ぎ目の列の上で B が写る上の端と下の端が、親から新しい位置へ動いた分。親は親の姿勢と親の継ぎ目の列、新しい位置は新しい姿勢と、新しい継ぎ目が来うる一番左の列（継ぎ目を親の列に置く時は親の列）で、どちらも範囲の頂点を足さない名目の姿勢で求める。端は真ん中の行から外へ探し、範囲の外は 1 範囲の高さまで探す（削る量は範囲の高さを超えないので、それより先は答えを変えない。合格の線ではない）。行数は切り捨て。B が回って継ぎ目のあたりで写る端が動いた分も、上下のずれと同じに数える（3.1 の 5）。左右だけ動かした組は、検査が通るなら門 1 で削らない。門 1 を通らない組でも、削ってよい量は継ぎ目の列で B の端が動いた分だけなので、左右に広げすぎた分を高さで払わない（今と同じ `creation-check-failed` で断る）。B が左右にも上下にも動いた組では、継ぎ目の列と B の中心の距離が変わって検査の届きが親と違い、ずれた分だけ削っても検査が断る事がある。その時も、ずれた分を超えて削らない。新しい継ぎ目の列は親の位置で写るかを見ないので、B が左へ動いた組（重なりが広がる）も止めない。新しい条件では、作る時の検査が撮るたびの範囲全体で継ぎ目の列を保つ。そのため削る行には、B の写る端が動いた分に加えて範囲の取り分が入りうる。削る量の上限は、B の写る端が動いた分のまま
- **残す行**: 継ぎ目が来うる列の左右（混ぜ幅の半分と浮きの上限を足した幅）の上で、作る時の検査と同じ範囲の頂点の全部で B が写る行の共通部分（真ん中の行を含む 1 続きの区間）。共通部分が空なら削らず、後の段（帯の検査か作る時の検査）が断る。作る時の検査のもう 1 つの条件（範囲の最後の列が A か B に写る。紙面の範囲は含まない）も同じ形で見る: 見る列は新しい範囲の最後の列（残す行で右端を決めた幅の最後の列）で、A がその列を残す行の全部で写さない時は、範囲の頂点（紙面なし）の全部で B がその列を写す行に絞る。この絞り込みは 1 回だけで、それでも条件が成り立たない範囲は作る時の検査が断る。範囲の右端が B の右の辺に近く、真ん中の行でもどれかの頂点で B がその列を写さない時は、この条件では行を選べないので絞らない（作る時の検査が決める）。頂点は検査が強制する範囲（円盤）に外接するうえ、検査は線形の予測が外れた所でしか頂点を数えないので、頂点で選んだ行は検査が要る行より少なくなりうる。最後に、削る量が上の「B がずれた分」を超える側を、その分まで外へ戻す（上の端の行は残す行の上端と上で削ってよい行数の小さい方、下の端の行は残す行の下端と「全行の最後の行 − 下で削ってよい行数」の大きい方）。全行に戻った時は削らず、右端だけを動かした範囲を返す。最後は作る時の検査が全行・全範囲で見て決める。範囲の頂点の一覧と、軸の両端の点（検査が継ぎ目の列を写さない行を名指しで断る点）は、`fixed_composite_creation_v3` から公開して使い、定義は 1 か所に置く。継ぎ目が来うる列の幅は、重なりのある行の帯から決める（左端は全行の最小、右端は残す行の最大。継ぎ目を前の列に置く時はその列）。行は、右端だけを動かした範囲ではなく、今の改訂の範囲の上で選ぶ（右端を全行で決めた範囲は、回りがあると極端に狭くなりうるため）。門 1 だけが、右端だけを動かした範囲を見る。A の縁で欠ける行は削る理由にしない（作る時の検査を通った親では、A は全行を写す）
- **上下の端の丸め**: μm の整数で、どちらも内側へ丸める。画素数は `ValidateOutputRaster` の式
- **右端**: 親の位置と新しい位置を、残した同じ行（削らない時は全行）で比べて決める。各行の右端は B のセンサーの横の端（保存した画素の x が 0 以上・センサーの幅未満。y は見ない）だけで求めるので、回りで斜めになった B の上下の辺が行を横切る所では決まらない。回りでは、残した行の端で B の右の辺が引っ込んだ分だけ幅が狭まる（B が実際に写さなくなった分。量は画面と報告に出る）。この取付の 2 つ（通常・半回転）では、センサーの横が図面の横になる。これを親の姿勢の真ん中の行で確かめ（覆い全部の右端と横の端だけの右端が一致する事）、一致しない時は今の式（覆い全部の右端の、全行の最小）で右端だけを動かし、削らない。どの行も B の右の辺で終わる組（左右だけ動かした組）では、二つの式は同じ数になる。4 台の 2×2 で縦向きの取付が出たら見直す。範囲の右下の角を B が写すかは、上の最後の列の条件と作る時の検査が見る。幅が 1 画素未満になる時は `range-collapsed`、描画の限界を超える時は `raster-too-large`
- **継ぎ目の列**: 既定（帯の中央）は新しい範囲の帯の中央。上下を削ると帯の左端が下がり、列が今より左へ寄る事がある。`keep_previous` は親の列
- **新しい閾値は作らない**: 使う数は条件の範囲、混ぜ幅の設計定数、浮きの上限だけ（どれも作る時の検査が使う物）
- **ライブと JPEG**: どちらも同じ条件のファイルを読む。範囲の変化は条件の側にだけあり、読み手のコードは変えない。上端と高さが親と違う条件で、ライブの写像と JPEG の写像が 1e-6 ライブ画素以内で一致する事を試験で固定する（ADR-0046）
- **範囲の大きさの変化は、計画ができた時に出す**: 新しい範囲で計画ができた時、幅・高さ・上下右の端の前後を、画面・報告・CLI・ログに出す（4 節、6 節）。計画ができる前に止まった時（帯が取れない `band-uncovered` など）は新しい側の値が無いので、前の値だけを出す（報告の新しい側の欄は null）
- **R1 に残差の検査は足さない**: R1 の p0 は R2 の始めの見当にしか使われず、確定には R2 と確かめの推定が要る。残差の線は新しい閾値になるので、別の課題（#304）で扱う。R2 の前の範囲は p0 で選ぶので、p0 が外れていると R2 は縮めすぎた範囲で回りうる。候補の範囲は R2 の姿勢で選び直すので、確定まで進む道は増えない
- **マットの道では、R1 の始めの見当を方眼が確かめる**（#468）: R1 は試した始めの見当のうち、合意したタイルが一番多い物を選ぶ。繰り返しの多い紙では、違う見当が勝つ事がある。選んだ見当の姿勢でマットのマスの番号が決まらない時（または R1 が何も選べなかった時）は、R1 が試した見当を全部出し（`EstimateOverlapSimilarityAttempts`、`WideStartsOn`）、姿勢でマスの番号が決まる見当を使う（`MatAgreedStart`）。番号が決まる見当が 2 つ以上あって番号が食い違う時は、どれも使わず、今までどおり断る。選んだ見当で番号が決まる時は、この道を通らない。1 組の道（`ProposeRecalibration`）は変えない。

### 3.3 範囲を決め直す（#470）

所有者の決定（2026-12-25・2026-12-27。ADR-0048 の「所有者の要件と決定」の 13）: 使えるのに削らない。カメラを 90° 回した並びでも、回していない並び（横置き）でも、出力の範囲は 2 台のカメラに写っている所まで取る。下は、それを実現するために設計が決めた細部。

- **いつ**: マットの道で、範囲が `follow_camera_b`、継ぎ目が `band_center` の時（校正の既定。`RasterMayBeDecidedAnew` の 1 か所）。並びと向きに依らない。1 組の道と、`keep`・`keep_previous` を選んだ時は 3.2 のまま
- **土台**: 用紙ではなく、文書の平面のうち 2 台のカメラに写っている所（`AnewBase::cameras`）。左・上・右・下のすべてを決め直す。用紙の枠の外へ出てよい。カメラが点を写すと数えるのは、センサーの辺から 24 画素より内側だけ（つないだ映像の計画がいつも立つように）
- **だめな時の順**: 土台を `cameras` にして、確かめを通った候補が出ない時は、右の端だけ用紙の内に収めた土台（`AnewBase::right_in_sheet`）でもう 1 回決め直す。それでも出ない時は、3.2 の「親の範囲に付いていく」決め方でも計算する。そちらが確かめを通った候補を出すか、決め直した範囲に候補が 1 つも残っていない時は、そちらを出す。どちらでもない時は、決め直した範囲で確かめに落ちて残った候補を出す（次の項の比べで逆になる時を除く）。位置合わせの範囲の割合 1 つにつき、計算は最大 3 本になる（割合を縮める探しと、線を超えた時のやり直しで、本数はさらに増える）
- **行と端を守る**: 決め直した範囲が、3.2 の決め方なら残る行や端を 5 mm より多く失う時（`kRangeAnewGivesUpToleranceMm`。仮の値。※案、所有者の代わりに決めた）は、3.2 の決め方でも計算し、そちらが実際に 5 mm より多く残す時に、3.2 の範囲を出す（比べるのは、確かめを通った候補どうしか、どちらも確かめに落ちて残った候補どうし）。この比べをするのは、どのカメラも奇数回の 90° で回っていない並びだけ（`raster_anew_keeps_rows`）。並びの中か、ディスクの上の改訂に対して、奇数回回ったカメラがある時は比べない（形の違う範囲に、前の改訂の行は付いていけないため）
- **用紙の外**: 決め直した範囲は負の座標と用紙の外を取りうる。固定の合成条件 v3・v4、撮影の報告、レンズの報告の読み手はこれを読む。rig profile の「置き場所で読む」検査（`ValidateCalibrationForEvaluationInSides`）は、用紙の外へ各辺 1 枚分までを通す。承認済みの profile 自身の領域、評価のゲート、条件 v2 は用紙の内側のまま。描画の限界（`raster-too-large`）は変えない
- **右の端の確かめ**: 右の端がマットの方眼の外まで広がった時は、右の端を方眼で測れないので `right-edge-not-confirmed`（警告つき・未確認のまま使う）になる
- **並びを変えた直後の仮の条件**: 親の範囲に付いていく範囲が、用紙にも親の範囲にも収まらない時（`profile-over-raster`）は、同じ決め方で範囲を決め直して仮の条件を作る（`ProvisionalFromCamerasOrAnew`）。つないだ映像と撮影が使う仮の条件（`MakeProvisionalConditionForView`）だけは、奇数回の 90° で回ったカメラがある並び（`RasterIsDecidedAnew`）で、収まるかどうかを待たず先に決め直し、作れなければ上の順に戻る。校正の起点の仮の条件（`MakeProvisionalCondition`）は、どの並びでも上の順のまま。決め直しても作れない時と、`keep`・`keep_previous` の時は、今までどおり理由を出して断る。図面の写真から仮の条件を作る道では、左のカメラが範囲の行を写さない時（`left-edge-unseen`）と、内側へ寄せる左の端が継ぎ目を越える時（`left-edge-past-seam`）に決め直す
- **試験**: `recalibration_rig_layout_contracts`（どの並びでも決め直す事、行を守る事、仮の条件の 6 つの場面）。実機と横置きの実物の写真では未確認（※未検証）

## 4. 画面に出す数

`Proposal::display`。確定できない時も、出せる所まで埋める。

- A に対する B の位置の変化（図面の座標の言葉。`OutputFrameOf` を通すので取付が 180° でも向きは逆にならない。左右と上下を分けて出す）と、位置・回り・傾き・高さの大きさ
- 細かい合わせの姿勢が無い断りでは、広く探す段（R1）が決めた A に対する B の位置の変化（左右・上下・回り）を「目安」として出す。R1 は傾きと高さを測らないので、そう書く。R2 の姿勢がある時は、R2 の値の行だけを出す
- 重なりの幅（新しいラスタの全行の最も狭い所、mm）
- 継ぎ目の列と図面の上の位置（新旧）、ラスタの大きさ（新旧）。ラスタの大きさの行に、幅・高さの前後と、右端が動いた量、上端と下端が動いた量を出す。上下が縮む時は「図面の下（または上）の約 N mm は合成に入りません」と書く
- 範囲の上か下の行を B が写していない時（`band-uncovered`）は、写していない行の数と mm を、上と下に分けて出す。数える行は、A と B の両方に写る所が無い行で、端から内へ、最初に写る行まで数える
- 継ぎ目が写真の端からどれだけの所か（A の右端と B の左端への距離。画素と幅に対する割合）。校正が確かな範囲の外へ寄ると、レンズの外挿が効いて誤差が出やすい（`rig-profile-v2.md`）ので、校正の画面に必ず出す
- 推定の質: B の画素での当てはめの残差（`ProfileFit`）、確かめの推定が残したずれ

## 5. 確定させない線

新しい閾値は作らない。線はすべて条件の欄か、推定器の既存の判定。確定させないとき `Proposal::refusals` に符号が入る（`RefusalCode`）。

1. 重なりが一つに決まり、その位置で出力の範囲が作れる。落ちる所で符号が違う
   - R1 で重なりが一つに決まる（`no-overlap`）。重なりが幅の 10 % を割るほど広げた組はここで落ちる。`no-overlap` は R1 が重なりを見つけられなかった時だけに使い、所見の理由に R1 の理由を入れる
   - 範囲の上か下の行を B が写していない、または A と B の両方に写る列が全行に共通しない（`band-uncovered`）。R1 が重なりを見つけた後の断り。カメラが上下にずれた、または回った組で出る
   - 範囲の幅が無くなる（`range-collapsed`）
2. R2 が `verified`（`estimate-not-verified`。理由は推定の `reasons`）。R2 が `undetermined` で、理由に「目印が足りない」の組（下の `AssessEvidenceShortage`）の外が 1 つでもある時は、符号を `estimate-doubtful` にして、理由を最初の外の理由にする（#456。扱いは `estimate-not-verified` と同じで何も作れず、文だけが「足りない」と「合わない・終わらなかった」で分かれる）
3. 確かめの推定が `verified` で、継ぎ目の列の上で適用するずれ（姿勢と、紙面を推定した時はその平面）が `registration.limits.convergencePx` 以下（`reestimate-not-verified`、`reestimate-displacement`）。焼き込んだ profile を製品と同じ経路でもう一度推定して、ほぼ 0 になる事を実行時に確かめる。R2 の始めを大きな p_b で回す経路の取り違えもここで捕まる
4. R2 の傾き |(rx, ry)| が `registration.envelope.tiltDeg` 以下、高さ |tz| が `heightPercent` 以下（`tilt-exceeded`、`height-exceeded`）。超えるのは「動かした」でなく「向きや高さが変わった」で、チャートでの校正が要る
5. 作る時の検査 (a)〜(d)（`creation-check-failed`。検査の文は `detail` に入る）
6. 出力ラスタが描画の限界以下（`raster-too-large`）。profile の用紙の外に出る分は断らず、右と下の端を用紙の端で切る（#468。切った幅を結果の行に出す。親の範囲に付いていく決め方では、切る線は用紙の端。ただし親の範囲がすでに用紙の外まである時（範囲を決め直した改訂の次の校正）は、親の端が線になり、親が持っていた分は削らない。範囲を決め直した時は用紙の外へ出てよい。3.3。`raster-outside-sheet` は出なくなった符号で、読み手のために残す）
7. 位置の計算が成り立つ（`estimate-failed`）。推定器が設定を断った、または例外を返した時
8. 新しい profile と記録が読み手を通る（`profile-invalid`）
9. 呼び手の中止の合図（`stopped`）。R1 と作る時の検査は合図を見ないので、待ちが数十秒になる事がある。合図には利用者の中止だけをつなぐ（期限をつなぐと `stopped` と誤って出る）

### 断りの下位の理由

符号の下に、閉じた集合の下位の理由を持つものがある。所見の `reason` と報告に入る（文やパスは入らない）。

| 符号 | どこで | 下位の理由 | 報告に出す数 |
|---|---|---|---|
| `no-overlap` | R1 が決まらない。図面から仮の条件を作り直す時の R1 が決まらない場合も含む（ステージングを作る前。報告に `wideSearch` は出さず、ログの 1 行が合意したタイルの数を出す） | R1 の理由: `prior-rejected`・`no-tiles`・`insufficient-tiles`・`outside-image`・`tied-starts`・`no-correspondence`・`fit-failed`。縦横が違う 2 枚（片方のカメラが奇数回・もう片方が偶数回の 90° 回し）は、同じ大きさの窓を切り出して探す（窓に重なりが入らない時は `prior-rejected`） | `wideSearch`（合意したタイルと対応の数） |
| `placement-unusable` | 今の並び・向きで校正を始められない。ステージングを作る前に止まる（#463） | `uncovered`・`invalid`（並びへ運んだ仮の条件を作れない。`MakeProvisionalCondition` の断り）。図面から作り直す時の断りも同じ符号で、`uncovered`（`left-edge-unseen`・`left-edge-past-seam` ほか）・`invalid`（`wide-input`・`moved-matrix` ほか） | 出さない（ログの 1 行: `recalibration_provisional_refused` は仮の条件の断りと詳しい理由を出す。図面から作り直した時の断りは `recalibration_provisional_from_drawing_refused`、作り直せた時は `recalibration_provisional_from_drawing=1`） |
| `band-uncovered` | 範囲に B が写らない行がある、または範囲に共通の列が無い。始めの姿勢 p0 と、R2 の姿勢 p-hat のどちらでも出る | `top`・`bottom`・`top-and-bottom`（その端の行を B が写していない）、`all-rows`（どの行にも写っていない）、`no-common-column`（どの行にも重なりはあるが、上から下まで共通の列が無い） | `display.targetCoverShortfall`（どちらの姿勢か、上と下の行数と mm） |
| `range-collapsed` | 範囲の右端が左端を越える | `no-width` | 新しい側の値は出さない（`display.widthNewPx` は null） |

推定器の理由にも、同じ文字列の `no-overlap` がある（`content_registration` の理由。報告 v8 の書式に入っているので変えない）。画面の文は符号で先に分けるので、2 つは混ざらない。

### 確かめられなかった時の扱い（所有者の決定）

上の符号は、呼び手（`recalibration_job_core.hpp`）が分ける。「確かめられなかった」は、目印が足りなくて測れなかっただけで、合っていない印が何も見つかっていない時に限る。合っていない疑いの印が 1 つでもある校正は、区分の上では「確定させない」側に入る。ここから下は区分の決め方の話で、候補がある時の扱いは下の表の 2 行目のとおり（`OfferedWhenFoundWrong` の符号は「確かめられなかった」に読み替えて、警告つきで出す。#470）。見本の継ぎ目が線に届かない時（測れた超過と、線の近くの点を確かめられなかった時）だけは、2 つの位置の確かめ（確かめの推定と見本の推定）がどちらも `verified` なら、数を出して人が決める（下の「線に届かない」の区分。所有者の決定）。

| 区分 | 符号 | 扱い |
|---|---|---|
| 何も作れなかった | `no-overlap`、`band-uncovered`、`range-collapsed`、`estimate-failed`、`estimate-not-verified`、`estimate-doubtful`、`stopped`。マットの道の `mat-grid-unavailable`（方眼を読む部品が渡されていない）、`mat-pair-decode-failed`・`mat-pair-hash-mismatch`・`mat-pair-size-mismatch`（マットだけの組を読めない・照合が合わない・大きさが違う） | 確定させない |
| 確かめて合っていなかった・疑いがある | `tilt-exceeded`、`height-exceeded`、`creation-check-failed`、`raster-too-large`、`profile-invalid`、`reestimate-displacement`（1 組の道。マットの道では下の「確かめられなかった」の行）、`reestimate-not-verified`（確かめの推定が範囲の外と出た時）、`reestimate-doubtful`（確かめの推定が `undetermined` で、理由に「目印が足りない」の組の外が 1 つでもある時）、マットの道の `mat-refused`（マットの段が断った。所見の `reason` にマットの段の符号 `mat-...` が入る。符号の一覧は `recalibration_mat.cpp` の `RefusalCode`。どれも測った上での断りで、目印の不足には数えない）と `mat-grid-not-measured`（どちらかのカメラで方眼を測れなかった）、見本の推定が範囲の外（`sample-estimate-out-of-envelope`）、見本の推定が `undetermined` で理由に組の外がある時（`sample-estimate-doubtful`）、見本のゲートが `fail` で原因が `lift`・`pose`・`displacement` で、下の「線に届かない」に入らない時（`gate-fail`）、ゲートの `transition-outside-band`（`gate-transition-outside-band`）、ゲートの知らない符号と、状態が `pass` でないのに符号が無い時、知らない状態（`gate-unknown`）、ゲートの `gate-undetermined`（継ぎ目のずれを測る設定の食い違い。確かめる仕組みの故障で、目印の量の話ではない。文は「技術担当へ知らせてください」）、見本のゲートが `not_run`（`gate-not-run`。時間が足りなかった時も、処理が止まった時も、区分は確定させない側。理由は finding の reason に入り、文だけが変わる。時間切れは「撮り直す」を押して撮り直す案内（続けて起きる時は技術担当へ）、処理の停止は技術担当への案内） | 候補がある時は、`OfferedWhenFoundWrong` の符号（`reestimate-not-verified`・`reestimate-out-of-range`・`reestimate-doubtful`・`sample-estimate-doubtful`・`sample-estimate-out-of-envelope`・`gate-not-run`・`gate-fail`・`gate-undetermined`・`gate-unconfirmed-content`・`gate-one-sided-content`・`gate-transition-outside-band`・`gate-unknown`）を「確かめられなかった」に読み替え、理由と警告を付けて出す。人が見本を見て「未確認のまま使う」で確定できる（所有者の決定 2026-12-25、#470。`kRecalibrationFoundWrongPolicy`＝`offer_with_warning`。`reject` にすると前の動きに戻る）。それ以外の符号と、候補が無い時は確定させない |
| 確かめられなかった | マットの道で、候補が作る時の検査まで通った後の確かめ（#468）: 右の端をマットの方眼から測れなかった時（`right-edge-not-confirmed`。理由にマットの段の符号 `mat-right-edge-too-few-nodes`・`mat-right-edge-unmeasurable`。測れて線を超えた時は `right-edge-over-line`（下の「目安の線」。`kRecalibrationFoundWrongPolicy` が `reject` の時は `mat-refused`））と、確かめの推定が `verified` で継ぎ目のずれが線を超えた時（`reestimate-displacement`。理由にずれの画素数。候補を残して数を出す）。`reestimate-not-verified`（確かめの推定が `undetermined` で、理由のすべてが「目印が足りない」の組）、見本の推定が `undetermined` で理由のすべてが同じ組（`sample-estimate-undetermined`）、見本のゲートの `nothing-measured`・`content-unmeasured`・`dx-unmeasured`・`placement-unverified`（符号ごとに `gate-nothing-measured` などの文）、マットの道で図面を置いた組から紙のずれを測れなかった時（`paper-shift-not-measured`。新しい profile での確かめの推定が `verified` で線の内の時は、候補はマットの段が作ったまま使える。紙のずれが測れず（`measured` でない。線を超えたか疑いがあって校正に入れなかった時も同じ）、確かめの推定も `verified` にならなかった時は、番号を確かめる物が何も無い。この時も候補を残し、`numbering-not-confirmed` の警告つきで出す（#470。それまでは候補を残さずに `mat-refused`、理由 `mat-paper-shift-not-measured` で断っていた。`JudgeMatCheck` と `recalibration_job_core.hpp` の同じ判定）。紙のずれが `measured` で確かめが目印の不足だけの時は、これまでどおり `reestimate-not-verified` で警告つき） | 既定は、警告を見たうえで人が確定できる。定数 `kRecalibrationUnverifiedPolicy` で確定させない側にも切り替えられる。目安の線（カメラの傾き 3.5°・図面の下が削られる幅 3.5 cm・右の端の食い違い 3 mm。値は `mat::kRecalibrationStopLines`）を超えた時もこの行に入る: `tilt-over-line`（境目も同じ符号）・`bottom-cut-over-line`・`right-edge-over-line`。測った数を文に入れ、止めない（所有者の決定 2026-12-27、#470）。下の削れと右の端の線を超えた校正は、線の内側の校正がどの探し方でも作れなかった時にだけ出す |
| 線に届かない（所有者の決定） | 見本のゲートが継ぎ目のずれの超過を測った（`gate-line-not-met`）。測れた超過と言える時に限る（`MeasuredExcess`: 原因が `lift`・`pose`・`displacement`、ゲートの理由に `seam-misalignment` があり、`predicted-misalignment`・`global-placement-mismatch`・`transition-outside-band`・知らない理由が無く、最大が測った値）。超過の横にゲート自身の所見がある時（測れない所があった、線の近くの点を確かめられなかった）は、所見を 1 つずつ別の所見として並べ（`ClassifyGateFinding`。`unconfirmed-content` は `gate-line-unconfirmed`）、数と測れなかった所を出して人が決める（#468）。並んだ所見に確定させない物（`one-sided-content`、`transition-outside-band`、`gate-undetermined`、知らない符号）が 1 つでもあれば、今までどおり `gate-fail`。見本のゲートが原因 `unmeasurable` で、線の近くか上の点が測り直しで確かめられなかった（`unconfirmed-content` を `gate-line-unconfirmed` として扱う） | どちらも、確かめの推定（`CandidateCheckVerified`）と見本の推定がともに `verified` の時だけこの区分に入る。画面に線と測れた最大の数、または「確かめられていません」を出した上で、人が「未確認のまま使う」で確定できる（「確かめられなかった」と同じく `kRecalibrationUnverifiedPolicy` にも従う）。所見が `gate-line-not-met` だけの時、確定の文と確定の記録の種類は「線に届いていない校正」（`line-not-met`）になり、ほかは「未確認の校正」（`unchecked`）になる（`RecalibrationUnverifiedKindOf`）。線の数字（継ぎ目の 1 px など）とゲートの判定は変えない。どちらかの推定が `verified` でない時は、測れた超過は `gate-fail`、`unconfirmed-content` は下の「測ったら怪しかった」のまま。定数 `kRecalibrationLineNotMetPolicy`（既定 `allow_with_warning`）を `reject` にすると、前の扱い（`gate-fail` で確定させない）に戻る |
| 測ったら怪しかった | 見本のゲートの `unconfirmed-content`（基準を超えた点が測り直しで確かめられなかった。上の「線に届かない」に入らない時）、`one-sided-content`（片方のカメラにだけ写る所がある。「線に届かない」には入らない） | 区分は「確定させない」側（`gate-unconfirmed-content`、`gate-one-sided-content`。定数 `kRecalibrationSuspectContentPolicy` は `reject`）。ただし候補がある時は、どちらの符号も上の 2 行目の読み替えの対象なので、既定（`kRecalibrationFoundWrongPolicy`＝`offer_with_warning`）では警告つきで出し、人が確定できる（#470） |

計算の側の断りで、区分として「確かめられなかった」に入るのは、「確かめの推定が目印の不足だけで測れなかった」時（`reestimate-not-verified` が 1 つだけ）と、マットの道で確かめの推定が `verified` のまま継ぎ目のずれが線を超え、候補が残った時（`reestimate-displacement` が 1 つだけ。#468）の 2 つ（見本の側の区分は上の表のとおり）。マットの道では、それ以外の確かめの断り（`reestimate-not-verified` の範囲の外、`reestimate-doubtful`）でも、計算が候補を残していれば、上の表の 2 行目の読み替えで警告つきで出す（#470）。1 組の道では、確かめに落ちた候補は今までどおり残さない。`band-uncovered` と `range-collapsed` は幾何の断りで、目印の量には依らず、候補ができる前に止まるので、この区分には入らない。範囲を超えた結果を丸めて合格にしない事も変わらない。

推定（R2 の推定、確かめの推定、見本の推定）の「目印が足りない」の組は、`content_registration::AssessEvidenceShortage` が 1 か所で決める。R2 の推定、確かめの推定、見本の推定、画面の文がこの関数だけを通る。理由は複数並ぶので、全部がこの組に入る時だけ「確かめられなかった」で、1 つでも外があれば疑いの区分になる（候補がある時の扱いは上の表の 2 行目）。理由が空の `undetermined` と、知らない符号も疑い。`unique-blocks` は推定器の 2 か所（粗い段と V2）から同じ符号で出る。`too-few-points` は細かい段で点が足りずに止まった符号で、この時は V2 が走らない。どちらも粗い段の数（一意の塊・一致した塊・目印の塊・一致した目印の塊・票で勝った位置と別の位置を指した目印の有無）で分け、数は推定のメモリ上の診断から渡す。別の位置を指した目印の数は、渡されなければ疑いになる値を持つ。v8 の報告は目印と票の数を持たないので、読み戻した記録では分けない。

| 区分 | 理由の符号 |
|---|---|
| 目印が足りない | `coarse-no-unique-blocks`、`repeating-only`、`too-few-points`（粗い段が何も数えていない時。数えた時は、その数が V2 を通る形か、下の `unique-blocks` の 2 つ目と同じく目印の数だけで落ちる形の時だけ）、`prediction-uncertain`、`too-dark`、`unique-blocks`（粗い段が塊の数で止まった時＝目印の塊が 1 以上、一意の塊が最小数未満で、一致の数がまだ数えられていない時。または V2 が目印の数だけで落ちた時＝目印の塊が 1 以上・最小数未満で、その全部が当てはめと一致し、一致した塊が最小数以上かつ使った塊の半分以上の時。どちらも、票で勝った位置と別の位置を指した目印が 1 つも無い時に限る） |
| 合っていない疑い | `coarse-ambiguous`、`coarse-inconsistent`、`fit-failed`、`not-converged`、`residual-shape`、`starts-disagree`、`no-overlap`、`estimate-failed`、`displacement-failed`、`time-budget`、`brown-lowe`（測った点が全部合っていても V1 を通らない数＝`points·(1−β) ≤ α` で、かつ `0 < inliers ≤ points` の時だけは目印が足りない側。点の数だけで落ちている時に限る。α・β は条件の `registration.limits` の値で新しい閾値ではない。α が有限で 0 以上、β が有限で 0 以上 1 未満でない時、`points` が 0 の時、`inliers` が 0 の時、`inliers` が `points` を超える時は疑い。今の値 α8・β0.3、点の最小数 12 では `points·(1−β)` は 8.4 以上なので起きず、`brown-lowe` は常に疑いになる）、`unique-blocks`（上の 2 つ以外。票で勝った位置と別の位置を指した目印が 1 つでもある時（粗い段が止まった時も、V2 で落ちた時も）、一意の塊の半分を超える数が当てはめと食い違った時、最小数以上あった目印が除かれて最小数を割った時、目印が 1 つでも除かれた時、目印の塊が 0 の時、数が欠けている・食い違う時、塊の最小数が設定されていない時。位置だけの推定では数えた塊はすべて目印なので、V2 から出る `unique-blocks` は常に疑い）、`too-few-points`（粗い段が数えた時で、上の場合以外。使った塊の半分を超える数が当てはめと食い違った時、目印が除かれて一致した目印が最小数を割った時、最小数未満の目印のうち 1 つでも除かれたか別の位置を指した時、目印の塊が 0 の時、数が食い違う時、塊の最小数が設定されていない時）、知らない符号 |

上の表で `too-few-points` が「目印が足りない」に入るのは、さらに次を両方満たす時だけ。細かい段が 1 回目の測りで止まった（繰り返しの回数が 1）。粗い段が何も数えていない時も、票で勝った位置と別の位置を指した目印が無い。2 回目以降の点不足は、前の回で最小数以上を測って当てはめた後に崩れた形で、目印の量の話ではないので疑いにする。繰り返しの回数や、別の位置を指した目印の数が渡されなければ疑い。細かい段の早い戻り、繰り返しの回数、2 つ目の始点の扱い、V1 の α・β、点の最小数を変える時は、この分け方も同じ commit で見直し、セキュリティの確かめを通す。

位置が決まらなかった時の理由ごとの文（#456。所有者が 2026-12-15 に承認した文。画面と記録の文は `recalibration_text.hpp` の `RecalibrationEstimateReasonSentence` と `RecalibrationDoubtfulReasonSentence` の 2 つの表が 1 か所で持つ）。「理由／次にする事」の 2 つ組で、画面には「理由。次にする事」の 1 行で出る。

| 理由 | 出る符号と理由の符号 | 理由の文 | 次にする事 |
|---|---|---|---|
| 計算が時間内に終わらなかった | 疑いの符号（`estimate-doubtful`、`reestimate-doubtful`、`sample-estimate-doubtful`）と `time-budget` | 位置の計算が時間内に終わりませんでした | もう一度撮ってください。続く時は技術担当へ知らせてください |
| 計算が途中で失敗した | 同じ符号と `estimate-failed` | 位置の計算が途中で失敗しました | もう一度撮ってください。続く時は技術担当へ知らせてください |
| 測れた点そのものが少ない | `estimate-not-verified` と `brown-lowe`（目印が足りない側＝`points·(1−β) ≤ α`） | 位置を測れた点が少なく、確かな値になりません | 文字や図形が多い紙で撮り直してください |
| 測った点の多くが外れていた | 疑いの符号と `brown-lowe`（疑い側） | 位置を測った点の多くが外れていて、確かな値になりません（文は変えない） | 紙を替えて撮り直してください |
| 模様どうしが互いに合わなかった | 疑いの符号と `unique-blocks`・`too-few-points`（疑い側）。ただし `estimate-doubtful` の `too-few-points` は除く（次の段落） | 位置を決める模様どうしが、互いに合いませんでした | 撮り直してください。続く時は技術担当へ知らせてください |

疑いの符号の文は、`reestimate-doubtful` が「新しい校正で確かめたところ、合っていない疑いが見つかりました（理由の文）」、`sample-estimate-doubtful` が「見本の合成で、位置の推定に食い違いの印が見つかりました（理由の文）。継ぎ目のずれが基準内でも、位置が合っていないかもしれません」と、理由の文を括弧に入れる（既定の、警告つきで出す時の文。#470。`kRecalibrationFoundWrongPolicy` が `reject` の時は、終わりが「この校正は使えません」になる）。`estimate-doubtful` は括弧を付けず、理由の文をそのまま出す。ただし `estimate-doubtful` の理由が `too-few-points`（細かい段が 2 回目以降の測りで点が足りずに止まった）の時は「模様どうしが、互いに合いませんでした」とは言わず、#456 の前と同じ `estimate-not-verified` の文（位置を測れる点が足りません）を出す（符号は `estimate-doubtful` のまま）。`reestimate-doubtful` と `sample-estimate-doubtful` の `too-few-points` は文を変えない。細かい段の時間切れは、細かい段の中で `stopped`（「中止しました」）に変わるので、`time-budget` の文が出るのは見本の推定の側の疑いの符号になる。※括弧に入った時の「合っていない疑い」「食い違いの印」と、時間切れ・途中失敗の文の取り合わせは読み心地が悪い（未解決）。`brown-lowe` の「目印が足りない側」は条件の今の値（α8・β0.3、点の最小数 12）では起きないので、画面に出るのは疑い側の文になる。

見本のゲートは状態でなく、ゲートの `gate_findings` の符号で分ける（`ClassifyGateFinding`）。状態が `fail` で原因が `unmeasurable` の時と `undetermined` の時が対象で、符号が複数あれば 1 つずつ分け、1 つでも確定させない符号があれば、区分は確定させない側になる（候補がある時の扱いは上の表の 2 行目）。基準を超えた（`lift`・`pose`・`displacement`）時は、測れた超過（`MeasuredExcess`）で 2 つの推定がともに `verified` で、`kRecalibrationLineNotMetPolicy` が許す時は `gate-line-not-met`。その時は所見の符号も 1 つずつ分けて後ろに並べ、確定させない符号が 1 つでもあれば全体を `gate-fail` にする（#468）。それ以外は `gate-fail`。原因が `unmeasurable` の `unconfirmed-content` は、同じ 2 つの条件で `gate-line-unconfirmed` になる。

画面の継ぎ目のずれの行は、測れた値（最大・基準・測れた行の割合）だけを書き、確かめられたかどうかは書かない。それは findings の文が言う。見本の推定だけが疑いでゲートが `pass` の時は、`sample-estimate-doubtful` の文が「継ぎ目のずれが基準内でも、位置が合っていないかもしれません」と添える（`reject` の時は「この校正は使えません」）。α・β・点の最小数・塊の最小数は開発用の仮の値で、値が変われば「目印が足りない」に入る組が出る（式はコードに残してある）。

確かめられないまま確定した改訂は、条件 v3 の書式に印を置く場所が無いので、校正の報告（`recalibration-report.json`）と確定の記録（`confirmation.json`）とログに残る。画面は「未確認の校正」と出す。見本のゲート（GΩ）は確かめの独立した守りなので、結果（測れたか、ずれの値と基準、測れた行の割合）を必ず画面と報告に並べる。

### 範囲の外に出た手直しから始める

有効な改訂の手直し（`manual-adjustment`）の基準の姿勢が範囲の外に出ていると、読み手は `pose_outside_envelope` で断り、「校正をやり直してください」と案内する。校正のやり直しはこの状態からも始められる。呼び手は、改訂の列を範囲を見ずに読み直し（`LoadActiveFixedCompositeRevisionV3`。列・profile・単一の出どころは範囲を見る前に検査済み）、有効な改訂を親にする。出力ラスタの決め方と「位置の変化」の基準は、親の基準の姿勢でなく profile の姿勢（0）にする（`Display::previous_outside_envelope` が立ち、画面に「前の手直しは範囲の外だったため、校正の位置からの変化を出します」と出る）。確定した `recalibrated` は基準の姿勢が 0 なので範囲の内になる。列が壊れている・profile が無い・違う・v1/v2 が並ぶ時は、これまでどおり断る。

継ぎ目のずれのゲートによる確かめ（GΩ）は見本の合成の側（呼び手）で行う。計算の側の確かめ（`VerifyCandidate`）は同じ組での焼き込みの確かめで、精度の独立な確かめではない。

## 6. 記録

- 推定の記録 `a0.pair-recalibration-estimate.v1`（`Proposal::estimate_record_text`）: 撮影の組の識別（`pairId`・`measuredAt`）、基準と対象のカメラ、組の 2 枚の原画像の SHA-256、親の改訂・profile の SHA-256 と fingerprint と `provenanceId` と `toolId`（`reanchoredBefore` は親がすでに取り直した物か）、R1 の結果、R2 の結果（姿勢・各成分の標準偏差・事前分布の標準偏差・最後の当てはめの条件数・点と inlier の数・対象のカメラの画素での残差 `estimate.targetResidualPx`）。パスを持たない。改訂の `reportSha256` はこの記録の SHA-256
- 新しい profile の `provenanceId` は `pair-reanchor-` ＋ この記録の SHA-256 の先頭 16 桁
- 確かめの結果、表示の数は `Proposal` に持つだけで記録のハッシュには入れない（記録を指す profile と循環しないため）。呼び手の校正の報告に載せる
- 推定の記録は #439 では変えない。そのハッシュは条件の `reportSha256` と profile の `provenanceId` に入るので、変えると左右だけ動かした組の候補のバイト列まで変わる

推定の記録の欄（書く側 `src/m2/fixed_composite_recalibration.cpp` の `EstimateRecord` の並びのとおり）:

| 欄 | 中身 |
|---|---|
| `schema` | `a0.pair-recalibration-estimate.v1` |
| `pairId`、`measuredAt` | 撮影の組の識別と、測った時刻（呼び手が渡した値） |
| `referenceCamera`、`targetCamera` | 基準と対象のカメラの alias（下の「カメラを書く欄」） |
| `originalSha256` | 組の 2 枚の原画像の SHA-256。alias を鍵にしたオブジェクト |
| `parent.revisionSequence`、`parent.revisionSha256` | 親の改訂の番号と SHA-256 |
| `parent.profileFileSha256`、`parent.profileFingerprintSha256` | 親の profile のファイルの SHA-256 と fingerprint |
| `parent.profileProvenanceId`、`parent.profileToolId` | 親の profile の `provenanceId` と `toolId` |
| `parent.reanchoredBefore` | 親の profile の `toolId` がこの道の物なら `true`（親がすでに取り直した物） |
| `mountOrientation` | 取り付けの向き |
| `wideSearch` | R1 の結果。`tilesAgreed`、`correspondences`、`txMm`、`tyMm`、`rzDeg`、`residualRmsMm`、`residualMaxMm` |
| `estimate.state`、`estimate.reasons` | R2 の状態の符号と理由の並び |
| `estimate.pose`、`estimate.poseSigma`、`estimate.priorSigma` | 姿勢、各成分の標準偏差、事前分布の標準偏差（設計の係数 × 条件の許す幅） |
| `estimate.informationConditionNumber` | 最後の当てはめの条件数 |
| `estimate.points`、`estimate.inliers`、`estimate.outerIterations`、`estimate.uniqueBlocks`、`estimate.anchorBlocks` | 点・inlier・外側の繰り返し・ブロックの数 |
| `estimate.residualRmsPx`、`estimate.residualP95Px` | R2 の残差の RMS と 95 パーセント点 |
| `estimate.secondStart` | 2 つ目の出発点の結果の符号 |
| `estimate.targetResidualPx` | 対象のカメラの画素での残差。`rms`、`max`、`points` |

### カメラを書く欄

記録 3 種（推定の記録、校正の報告 `a0.pair-recalibration-report.v1`、確定の記録 `a0.pair-recalibration-confirmation.v1`）は、同じ形でカメラを書く（ADR-0045 の決定 4）。

- `referenceCamera`（基準のカメラ。この校正で動かさない側）と `targetCamera`（対象のカメラ。写像を取り直す側）を、`pairId` の直後（推定の記録は `measuredAt` の直後）に書く。値は alias で、この校正では `CAM-A` と `CAM-B`。値は `fixed_composite_recalibration.hpp` の定数 `kReferenceCamera`・`kTargetCamera` からだけ書き、書き手に alias を直書きしない
- カメラごとの値は alias を鍵にしたオブジェクトで、鍵は役の順ではなく alias の順（`CAM-A`、`CAM-B`）に並べる。今の 2 台では基準の `CAM-A` が先になる（`fixed_composite_recalibration.hpp` の `static_assert` が、基準の alias が対象の alias より前である事を確かめる）。該当する欄は、推定の記録と校正の報告の `originalSha256`（組の 2 枚の原画像の SHA-256）と、校正の報告の `display.edgeShare`（継ぎ目から基準の右端・対象の左端までの距離の、写真の幅に対する割合）。撮影の報告の `pointSource.edgeShare`（探索の端に当たった点の割合。`fixed-composite-registration-formats.md` の 4.8.1）とは名前が同じだけで、別の値
- `originalSha256` の値: 推定の記録は 2 枚とも原画像と照らした後に作るので、原画像の SHA-256 が入る。校正の報告は、呼び手が渡したハッシュか、呼び手が渡さなかった側を原画像から取ったハッシュが入り、原画像と照らした値とは限らない。原画像を読めずに止まった時（`decode-failed`）は原画像と照らしていない値が、照合が合わなかった時（`hash-mismatch`）は照らして合わなかった値が入りうる。呼び手がハッシュを渡さず、その側の原画像を読む前に止まった時は空の文字列（`tests/recalibration_job_tests.cpp` の `hash-mismatch` の試験が、CAM-A に渡した値、CAM-B に空の文字列が入る事を固定する）
- 対象のカメラだけの値は名前を役で始める（`estimate.targetResidualPx`）。欄の名前に A・B の記号を埋めない
- 基準の姿勢に対する対象の姿勢など、2 台の関係を表す値（`wideSearch`・`estimate.pose`・`display.motion*` など）は、役の欄のとおり基準 `CAM-A` に対する対象 `CAM-B` の値
- 記録の文字列は位置合わせの値（B の写像・出力のラスタ・継ぎ目の列・基準の姿勢）を作る計算に入らない。入るのは推定の記録の SHA-256 だけで、それを通して改訂の `reportSha256`、新しい profile の `provenanceId`、その profile のファイル名と SHA-256・fingerprint、改訂の SHA-256 が変わる。記録の書き方を変えると、新しく作る校正のこれらのハッシュの値は変わるが、ライブの合成にも保存する JPEG の合成にも影響しない

### 校正の報告に足した欄（#439）

校正の報告 `a0.pair-recalibration-report.v1`（呼び手の `recalibration-report.json`）に、次の欄を足した。公開する前に足したので v1 のままで、形は ADR-0045 の決定 4 に従う（基準と対象の 2 台の関係の値は基準 `CAM-A` に対する対象 `CAM-B` の値、対象のカメラだけの値は名前を役で始める、欄の名前に A・B の記号を埋めない）。

| 欄 | 型 | 中身 |
|---|---|---|
| `wideSearch` | null か object | R1 が走らなかった時 null。`determined`・`reason`（決まった時は空）・`tilesAgreed`・`correspondences`・`txMm`・`tyMm`・`rzDeg`・`residualRmsMm`・`residualMaxMm`。数は R1 が姿勢を決めなかった時 null |
| `fineFitRaster` | null か object | 細かい合わせ（R2）に使った範囲: `widthPx`・`heightPx`・`topMm`・`bottomMm`・`rightMm`。R2 の前に止まった時 null |
| `display.hasStartMotion` | bool | R1 が姿勢を決めた時 true |
| `display.startMotionRightMm`・`startMotionDownMm`・`startRotationClockwiseDeg` | number か null | R1 の姿勢から見た動き（図面の座標）。`hasStartMotion` が false の時 null |
| `display.heightPreviousPx`・`heightNewPx` | int、int か null | 範囲の高さの前と後。後は `hasNew` が false の時 null |
| `display.topPreviousMm`・`bottomPreviousMm`・`topNewMm`・`bottomNewMm` | number、number か null | 範囲の上端と下端の前と後。後は `hasNew` が false の時 null |
| `display.targetCoverShortfall` | null か object | `band-uncovered` の時だけ。`pose`（`start` か `estimate`）・`rowsTop`・`rowsBottom`・`topMm`・`bottomMm` |
| `verification.diagnostics` | object | 確かめの再推定が終わった時の推定器の診断の写し。`outerIterations`（渡されていない時 null）・`converged`・`lastChangePx`・`changeHistoryPx`（反復ごとの変化。当てはめが早く止まった時は反復の数より 1 つ短い）・`secondStart`（二つ目の始めの結果の符号）・`secondStartDifferencePx`・`fitWindow`（`grown`・`leftPx`・`rightPx`・`leftAvailablePx`・`rightAvailablePx`・`leftCut`・`rightCut`・`corePoints`・`refusedPoints`）。当てはめが走らなかった時は既定の値。判定・候補のバイト・推定の記録には入らない |
| `sample.beyondEnvelopeApplied` | bool か null | 見本の撮影が条件の範囲の外の補正を当てた時 true、当てなかった時 false。見本を合成できなかった時 null。判定は変えない。範囲の外の補正の理由の内訳（推定・紙面・層 2）は撮影の記録に欄が無いので出さない |

所見（`findings`）の `reason` には、`no-overlap`・`band-uncovered`・`range-collapsed` の下位の理由が入る（5 節）。CLI（版の決まりの無い開発用の出力）には、同じ値の `wide`・`start_motion`・`target_cover_shortfall`・`fine_fit_raster` の行と、`seam` の行の上下の端の前後が出る。ログには、範囲の幅・高さ・上下の端が今の改訂と違う候補で `recalibration_raster width_px=a->b height_px=a->b top_mm=a->b bottom_mm=a->b` の行が付く。確かめを行った時は、確かめの状態・ずれと上の診断を 1 行にした `recalibration_verification` の行が付く（渡されていない反復の数は `-`）。

### 版の決まり

3 種の記録の版は v1 のままで、公開の main に入った後に、欄を足す・除く、欄の名前・型・意味を変える時は新しい版（v2）にする。#439 の欄は、記録が公開の main に入る前に足したので、v1 のまま足した。確定の記録の読み手（`RecalibrationRecordedAsUnchecked`）は、その時も v1 を読み続ける（起動し直した後の「未確認の校正」の印のため）。公開する前に書かれた記録（option を ON にした開発のビルドで書いた物）は、欄を足す・名前を改める前の形があっても、古い形を読む仕組みを持たない。条件 v3・報告 v8 の決まり（`fixed-composite-registration-formats.md` の 1 節の決まり 8）はこの 3 種には及ばない。

## 7. 書き込む順（呼び手の仕事）

確定の時だけ、設定のフォルダに次の順で書く。計算の時にメモリに持った物を書く（校正用のフォルダに書いた写しを読み戻さない）。

1. 有効な改訂を読み直し、その SHA-256 が `parentSha256` と同じか確かめる
2. profile の写しを書く（`CopyFixedCompositeProfile`。名前は内容の hash）
3. 改訂を書く（`WriteFixedCompositeConditionV3`。排他の `.partial`、読み直し、置き換えなしの改名）
4. 読み直して、有効な改訂の SHA-256 が候補と同じか確かめる

2 の後で 3 が失敗すると profile の写しだけが残る。名前が内容なので害はなく、有効な改訂は前のまま。

## 8. 読み手への影響

`recalibrated` を知らない読み手（#434 より前）は改訂の列全体を拒否する。C を描かず、撮影は原画像だけを残し、合成しない。前の改訂へは倒れない。後から `values` や `rollback` を足しても古い読み手は読めないままなので、校正をやり直した後は新しい版のアプリだけを使う。

## 9. 限界と未検証

- 間隔を広げると、重なりが約 1 mm ごとに 1 mm 減る。必要な重なりは範囲の項（位置・回転・高さ・傾き・紙面・浮き）と混ぜ幅で決まり、作る時の検査が判定する。広げるほど厚い冊子の視差は間隔に比例して大きくなる
- 帯は縦に細長いので、基線の向きの平行移動 tx、高さ tz、縦軸まわりの傾き ry は帯の中でほぼ区別できない。推定器はこれを承知して、見えない向きを弱い事前分布で p_b（ここでは p0。tx, ty, rz だけ）へ引く。B が平行に動いた前提が崩れた時の台形のゆがみは継ぎ目から遠い所に残り、継ぎ目のゲートは見ない。5 節の 3 と 4 が実行時の守りで、継ぎ目から遠い所の寸法は実機で定規などを置いて確かめる
- 取り直しを重ねても、見える向きは毎回図面から決め直し、見えない向きは p0 に留まるので誤差は積み上がらない（※推定）
- A を動かした時（向きが変わった時）は、この流れでは気づけない。A を付け直した組で、1 組で正しく合わせ直せるのは、A の傾きと高さが範囲の内に戻っていて、A の面内のずれ（図面が出力の中で動く）を受け入れる時に限る。向きが範囲を超えた時は `tilt-exceeded` などで断り、チャートでの校正が要る（A の向きを 1 組から作り直す事はしない。1 組からでは、A が傾いたのか B が傾いたのかを区別できない）
- カメラが上下にずれた時は、範囲の高さが縮む（3.2）。縮んだ分は合成に入らないので、画面と報告の数で確かめる。縮められない（B が写る行が残らない、継ぎ目の列が上から下まで写らない）時は、向きと量を出して断る（1 組の道。マットの道は、先に 3.3 の決め直しを試す）。削る量は B の写る端が継ぎ目の列で動いた分までで、回りで動いた分も含む。右端は B の右の辺で決めるので、回りでは残した行の端で右の辺が引っ込んだ分だけ幅が狭まる（量は画面と報告に出る）
- 上下に少しだけずれた組で、門 1 は通って削らないが、作る時の検査が範囲の頂点を数えて断る帯がある（合成の組では上へ 5.5〜6.0 mm。それより少なければ削らずに通り、多ければ削って通る）。断る時の案内（カメラを元に近づける）で通る。直す案は別の課題（#304）で扱う
- 削ってよい量は継ぎ目の列で測る。B が回って、範囲の右の端で B の下の辺が継ぎ目より多く上がる（上の辺が多く下がる）と、右下（右上）の角を B が写さず、作る時の検査が断る
- 画面の「位置の変化」の上下の量は B の視野の中心での平行移動で、縮んだ量は継ぎ目の列で測った B の端の動き（回りの分を含む）なので、少し違う事がある
- 実機の K と公称の K の差が大きな移動でどう効くかは、合成の組では確かめた範囲だけ（試験の欄）。実機は未検証
