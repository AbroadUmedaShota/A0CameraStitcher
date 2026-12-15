# 両台撮影・未校正JPEG Merge・静止結果の確認 (#334)

> #396 で方針変更（ADR-0037 Accepted、[固定の合成の設計](design/fixed-composite.md)）。仮Merge保存の幾何はCの値でなく固定の合成条件（#399）から取る。**#400 で切り替え済み**（「仮Merge保存を固定の合成条件で行う (#400)」の節、報告は v6）。以下の各節のうち、Cの値・撮影ごとの相似・seam-cut の道筋から幾何を決める記述は、切り替え前の経緯と、v1〜v5 の報告・StillReview の手動の再Merge の説明として残す。

所有者の「いい感じ」「開発を続けて」と「図面撮る前提だから今はある程度」という指示に基づく開発用の接続。仮配置のC表示に対する良好な感触を、最終図面の文字・直線・継ぎ目・色の受入へ読み替えない。承認済みrig profileを作ったり既存の製品用StitchJobの信頼ゲートを回避したりしない。

「両台撮影 → 仮Merge保存」は、現在のCの幅・高さ・重なり・B上下移動・revisionを保存してから両Liveをdrain/Stop/Closeする。撮影の手順は「両台の事前確認（非撮影のpreflightとClose）→ A/B両方のWPDセッションを開いて撮影直前の状態を再確認 → Aのシャッター → Bのシャッター → Aの取り込みとPC検証 → Bの取り込みとPC検証 → 両方Close」で、これを一つの180秒transactionとして扱う（#389。ABの間に原稿が動く時間を減らすため、画像の取り込みを両方のシャッターの後に回す。セッションの持ち方と理由は [WPD_STILL_CAPTURE.md](WPD_STILL_CAPTURE.md) の「両台撮影の順番とセッション」）。Bのシャッターは、Aのシャッターの受付を確認した後にだけ送る。二つのシャッターを送った時刻の差を `shutter_gap_ms` としてログに残す。同時露光は保証しない。Aのシャッターが通らなければBは撮らない。Bのシャッターが通らない、またはどちらかの取り込みが失敗しても、取得済みの原画像は失わない（Bが露光済みなら、Aの取り込みが失敗してもBは一回だけ取り込む。再試行ではない）。自動再撮影・旧画像の補充は行わない。停止要求は未送信のシャッターだけを止め、送信済みの取り込みと保存は続ける。停止要求時から原画像二枚・合成JPEG・確認レポートの検証まで、共通180秒deadlineを使う。別カメラごとの180秒へ延長しない。従来の単独撮影ボタンも残す。

JPEGの幾何は `dx = round((previewWidth-overlap)*jpegWidth/previewWidth)`、`dy = round(vertical*jpegHeight/previewHeight)` とする仮の正規化座標変換。二台のJPEG寸法一致が必要で、上下は両画像が存在する高さにcropする。既存の純粋M2 rendererでfull-size BGRを合成する。ライブビューとJPEGの厳密な画角対応、回転・倍率・台形・レンズ・色・物理DPIは未検証であり、この式は校正結果ではない。誤差を閾値へclampして合格と扱わない。

原画像は `%LOCALAPPDATA%/A0CameraStitcher/wpd-captures` に個別保持し、結果は別の `wpd-pair-reviews/<run>/review/uncalibrated-review.jpg` と `uncalibrated-review.json` に保存する。入力はCAM-A/CAM-Bのcanonical original.jpgと、今回の捕捉結果のSHA-256で結び付ける。相互に同じphysical file、alias違い、hash違い、寸法違い、既存出力directoryは拒否する。入力とancestorをpinし、sourceをwrite/delete禁止のread handleで保持する。

JPEGはCREATE_NEWの所有handleへencodeし、flush、候補identity/size/hash/dimensions検証、handleによる置換禁止rename、保存後の全画素復号とsize/hash再読込を行う。独立した確認レポートもpartial/flush/置換禁止rename/再読込を行い、入力両方のpath/hash/size、pair ID、Cの元条件、実際のJPEG translationと寸法、出力hashを記録する。reportは `productQualityAccepted=false`、`physicalScaleVerified=false`、`liveToStillFieldOfViewVerified=false`。画像・EXIF・private pathをGitHubやリポジトリへ取り込まない。失敗時は取得済みoriginalと出力partialを保持する。

保存したJPEGから復号した縮小画像を、画面下段へ「撮影JPEGの合成結果（静止画／未校正・確認用）」として表示する。A/Bは再開し、「ライブCに戻す」「撮影結果を見る」で切り替える。静止結果を現在のライブ映像と表示しない。手動位置合わせを操作した場合もライブCへ戻る。通常起動に自動撮影はない。`--seconds 60 --pair-smoke` は一回の自動位置候補→実際の両台撮影UI command→原画像/合成JPEG保存→静止表示→両Live再開/終了を行う明示実機テスト。前提は、その PC で固定の合成条件が使える事。使えない時は合成を飛ばして原画像だけを保存する（`pair_composite_skipped=1`）ので、仮Merge の数（1 件）が足りず、試験は `FAIL` で終わる。

本entryは開発previewを明示有効にしたbuildだけでcompileする。既存の承認済みprofile用 `StitchCanonicalPair` / `StitchCanonicalPairV2` は変更していない。人工JPEGのgeometry/feather/保存/再読込/原画像不変/誤hash・alias・same-file拒否/期限・途中partial保持を `still_review_contracts`、二つのシャッターが取り込みより前に続けて送られる順序・共通deadline・停止要求・失敗時の原画像保持を `still_pair_contracts`（手順）と `wpd_still_pair_contracts`（偽channelで実際に送るコマンド列とallowlist）で検証する。実機結果は開発状況記録を参照。最終図面の校正受入は別工程。

## 保存結果の拡大・微調整・再Merge (#336)

両台撮影・Merge保存後の「拡大確認・再Merge」で、保存したJPEGを独立画面に開く。過去の結果は `scripts/Open-StillReview.ps1 -Report '<選択したuncalibrated-review.jsonの絶対パス>'` で明示的に開ける。最新ファイルの自動選択や別pairの原画像補充はしない。カメラ接続・電源は不要で、カメラ制御libraryへlinkしない。この画面でシャッターやフォーカス命令は送らない。

同じ報告を、継ぎ目の上・中・下の 3 枚から始めて開くには `A0CameraStitcher.StillReview --report '<選択したuncalibrated-review.jsonの絶対パス>' --open-seam-crops` とする（#418 の続き）。旗が変えるのは最初の表示だけで、手で合わせる道具は何も有効にしない。継ぎ目の列が報告に無い保存結果では、全体表示で始め、その旨を状態の行に出す。窓の引数は `src/phase0/include/a0/phase0/experimental/still_review_launch.hpp` の 1 か所で読み、試験の形（`--smoke`・`--seam-crops-smoke`・`--resume-smoke`）かどうかは旗で決める。引数の数では決めないので、この旗だけを付けた起動は試験の形にならない。

「全体表示」「100%（等倍）」「200%」で表示倍率を選び、画像内をドラッグして移動する。「継ぎ目へ」で現在の重なり領域の中央を表示する。100%は保存JPEGの1pxを実画面1pxで表示し、Windows側のbitmap拡大を避けるためper-monitor DPI aware v2で起動する。表示計算は保存データを変更しない。200%は1pxを2×2pxに表示する。fit表示は画面に収め、余白は黒にする。

「Bを左/右/上/下へ1px」とX/Y入力は、縮小ライブCではなく原画像のpx単位。XはBの右方向、Yは下方向を正とする。入力変更だけでは表示画像は変わらず、「再Merge・別保存」で反映する。Xは1以上・原画像幅未満、Yの絶対値は原画像高さ未満で、既存rendererのcanvas/pixel予算も満たす必要がある。この数学的な範囲を光学品質の許容範囲とは解釈しない。「調整値を戻す」は表示中の保存結果の値へ戻す。

再Mergeは元のA/B original.jpgから一回だけ行い、Live由来の元geometry/revisionは来歴として保持する。実際のtranslationは新しい `a0.uncalibrated-still-review.v2` レポートへ記録する。`geometryBasis=manual-still-pixels`、元pair ID、入力二枚のhash/size/path、直前の親レポートのpath/hash、出力JPEGのhash/size/dimensionsを記録し、受入フラグ三つはfalseのまま。v1の初期結果も引き続き開ける。親の即時リンクのみを検証し、無制限の再帰的履歴走査はしない。

既存の結果folderを上書きせず、pairの下の新しい `revision-<id>` へ保存する。元画像・既存結果はread-only handleで検証し、新しい結果もCREATE_NEW/partial/flush/置換禁止rename/再読込を行う。各再Mergeに独立した180秒deadlineを与え、失敗時は現在の表示・入力・既存結果と診断partialを保持する。ファイル処理中も拡大・移動はでき、再保存やパラメーター変更は無効にする。閉じる要求時には開始済み保存の終了を待ち、強制終了や自動再実行を行わない。

読み込みはschema、重複/未知/欠損field、固定名・alias、絶対local path、reparse、品質フラグ、hash/size/dimensions、translationと出力canvas、即時親のpair/入力/geometryを照合する。異なるpair・改変・不完全なレポートを正常表示として扱わない。`still_review_contracts` でv1/v2互換、再revision、誤親・誤pair・不正値・改変拒否と保存不変を、`review_viewport_contracts` で等倍・2倍・fit余白・pan境界と描画pixelを検査する。

`A0CameraStitcher.StillReview --report '<選択レポート>' --smoke` は明示的なfile-only試験。実際のUI commandで倍率・drag・1px調整・再Mergeを行い、同時保存の重複要求を拒否し、GDI実描画のpixelを確認して終了する。実画像、EXIF、private pathは引き続きLocalAppData/ignoredログに留める。

## 仮配置での比較・回転・倍率・条件の復元 (#338)

現在の机上配置は実際の吊り下げ環境と異なるため、本画面は操作・処理の検証用とする。ここで図面の最終精度・物理DPI・校正値を承認せず、最終設置後に校正と実図面の評価を行う。

保存済みJPEGの表示に加え、「半透明50%」「差分」「Aのみ」「Bのみ」を切り替えられる。同じ原画像組を検証・全画素復号し、A基準へ写したBと比較する。半透明は重なり部分を等分に表示する。差分は対応位置の8-bit BGR絶対差で、重なりがない部分は格子を表示し、差ゼロの黒と区別する。比較表示はメモリ内だけで、原画像や保存JPEGを書き換えない。100%/200%とpanは全モードで使用可能。

X/Yは従来どおり原画像px単位の整数。回転はBの画像中心を軸にした角度（正が時計回り）で、ボタンは0.05度刻み、直接入力も可能。倍率欄は倍数（1が100%、1.01が101%）で、ボタンは0.01%相当の0.0001刻み。角度±180度、有限・正の倍率、既存canvas/pixel予算と被覆可能な重なりを検査する。これは数値・資源上の制約で、光学的な許容誤差ではない。自由なhomography推定・最終profile学習は行わない。

比較モードではボタンの調整を即座に表示する。直接入力後は「入力値をプレビュー反映」で半透明表示へ反映する。「保存JPEG」は直前に保存された結果を表示し、未保存の調整プレビューと区別する。「再Merge・条件保存」で原画像から合成し、新しいJPEGとレポートを別保存する。

回転/倍率で画像のない角が生じるため、B内部に収まる保守的な矩形とAとの和で被覆される出力範囲へ切り取る。非identity時はBの入力境界から1px内側を使い浮動小数点境界を避ける。結果寸法が小さくなる場合があり、最終図面の内容欠損の受入とは扱わない。製品rendererの未被覆拒否は変更しない。初期translationおよびrotation=0/scale=1では従来のcrop/出力を維持する。

回転または倍率を変更した保存結果は `a0.uncalibrated-still-review.v3`。`geometryBasis=manual-still-similarity`、`adjustment`（anchor=image-center、rotationDegrees、scale）と、union canvasからの四辺cropを追加する。元pair/入力hash/preview geometry/親report hashと三つのfalseフラグは維持する。実際の中心移動をtranslationへ記録し、行列のtranslation項と混同しない。doubleは17桁で保存し、読み込み時はschemaと幾何・crop・出力寸法を再計算して照合する。v1/v2も読める。

「保存条件を読込」で同じpairのレポートを明示選択し、X/Y・回転・倍率を調整プレビューへ復元できる。pair ID、A/Bの原画像path/hash、寸法が違えば拒否する。倍率は倍数のまま数値を往復させ、表示丸めで条件を変えない。別pair全体を開く場合は従来の `--report` または `Open-StillReview.ps1` を使う。別原稿への共通校正profileの使い回しは最終環境の別工程。

`review_alignment_contracts` は既知の中心回転・倍率、正負角度/倍率の被覆、独立した座標rampでの正しい補正の差分ゼロ・誤補正の非ゼロ、半透明と比較不能表示を検査する。`still_review_contracts` はv3保存/復元と角度/倍率/anchor/crop/承認flagの改変拒否を追加した。file-only `--smoke` は全比較モードの実GDI描画、回転/倍率、重複保存拒否、保存条件の正確な復元も検査する（ファイル選択ダイアログだけは明示テスト中に保存したレポートへ固定する）。

## 対応点でずれを測り、調整候補を確認する (#339)

「対応点を追加」を押し、A画像の目印、続いてB画像の同じ目印を左クリックする。共通して写っている線の交点や文字の角などを選ぶ。選択中は100%/200%の切替と右ドラッグで拡大・移動できる。点選択を終えた後は従来の左ドラッグも使える。画像外・格子・黒い余白は指定できない。選択途中の取消、完成した直前の点の取消、全点消去を用意し、最大32組とする。原画像の同じ座標を繰り返して追加することは拒否する。

点は表示座標ではなくA/B各原画像の座標で画面内に保持する。crop・表示倍率・pan・Bの回転倍率を逆変換して求めるので、表示の拡大や手動調整後も同じ観測点を使える。比較表示では緑のA、橙のBと番号を重ね、右側に各点のdx/dy/距離と用途別のRMS・最大距離を表示する（用途分離は#340）。残差は「Bを変換した位置 − Aの指定位置」、単位はA原画像px。保存JPEG表示時も右側の数値は調整値での測定であり、点の描画は調整プレビュー側だけに出す。

異なる2組以上の調整点を選んで「候補を計算」を押すと、反転なしの最小二乗similarityでX/Y・回転・倍率の候補を求め、適用前後のRMS・最大残差を示す。計算だけでは調整値を変更しない。「候補を適用」で初めてプレビューへ反映し、手動微調整後に「再Merge・条件保存」で既存どおり別revisionへ保存する。X/Yは既存画面と同じ整数に丸め、その実際に適用される条件で残差を計算する。点や調整値の変更・条件読込・保存で古くなった候補は再計算が必要。選択途中の点がある間は調整/条件変更/保存を拒否する。

RMSは指定した点の距離二乗の平均の平方根で、学習に使った点に対する当てはまりである。2組だけではほぼ一致しやすいため、離れた位置に3組以上を選び、指定していない場所の直線や文字も確認する。小さい残差だけで図面全体の合格や物理精度を保証しない。奥行きのある現在の被写体、台形・レンズ歪みをsimilarityだけで解消できるとは扱わない。数値不正、退化、既存の被覆crop/canvas制約違反は拒否し、自由homographyや校正profile学習はしない。

対応点は通常は画面内の記録で、#341の「作業を保存」で明示保存すると復元できる。未適用候補は保存せず、残差は復元後に再計算する。調整条件と合成JPEGの保存形式v1/v2/v3、元画像/以前の結果の保持、hash/親report来歴とfalseの承認フラグは維持する。この測定は校正レポートの代替ではない。`--smoke` の対応点は既知の表示座標ずれを人工的に指定する処理検証で、実被写体の精度測定には使用しない。

## 候補計算から外した検証点で確認する (#340)

対応点に「調整用」と「検証用」の用途を追加した。初期値は調整用。「次の点: 調整用／検証用」ボタンで次に追加する用途を切り替え、従来どおりA→Bと目印を選ぶ。「直前の点の用途変更」で最後に完成した点を切り替えられる。点の選択途中は用途変更できないため、完成させるか取消してから操作する。全32組の制限、画像外/重複/不正値拒否は両用途を通して維持する。

候補の計算は調整点だけで行い、異なる調整点が2組以上必要。検証点は何組あっても調整点の不足を補わず、候補計算に影響しない。用途を変更したり点を追加/取消した後の古い候補は適用できない。計算・確認・適用・手動微調整・別保存の流れは維持する。

右欄は調整点と検証点それぞれの点数、RMS、最大残差を分けて表示する。検証点が0組なら「未検証（検証点なし）」とし、RMS=0の成功表示にはしない。候補を計算すると現在の調整値と未適用候補の数値を同じ欄に表示する。各点のdx/dy/距離は現在の調整値に対する数値で、用途も表示する。マーカーのFは調整点、Vは検証点。A緑/B橙の色と番号は従来どおり。

調整点と別の場所にも検証点を置き、候補の改善がそちらでも確認できるかを見る。調整点でずれが0でも、検証点に5pxのずれが残る場合を区別できる。検証点は「今回の候補計算から外した点」という意味で、選び方の統計的な独立性や図面全域の品質合格を保証しない。閾値による自動合格は追加せず、最終環境の校正・実図面の確認は別工程とする。

点と用途は画面内に保持し、#341の明示操作で別の作業ファイルへ保存/復元できる。保存JPEGの条件は従来と同じgeometryと来歴で、作業ファイルを承認済み校正レポートとは扱わない。元画像、旧結果、未承認flags、カメラを開かないリンク隔離は維持する。人工座標のテストとnative `--smoke` は、検証点をずらしても候補が変わらないこと、用途変更での古い候補拒否、未検証表示と別保存を確認する。

## 対応点・用途・調整値の作業保存と再開 (#341)

画面を閉じる前に「作業を保存」を押すと、現在のX/Y・回転・倍率、完成済み対応点の原画像座標と調整/検証の用途、次の点の用途を保存する。JPEGの再Mergeは行わず、現在の画像と過去の結果も変更しない。選択途中のAだけの点は保存しないため、完成させるか取消してから保存する。未適用候補は保存対象に含めず、復元後に必要なら「候補を計算」で作り直す。

作業ファイルはpairの下の新しい `session-<id>/review-session.json`。画面下部に保存先を表示する。自動保存は行わない。保存中は変更/再保存/読込を無効化し、閉じる要求があれば開始した保存の終了を待つ。保存先の上書きをせず、CREATE_NEW、partial/flush/置換禁止rename/再読込で検証し、180秒deadlineと失敗時のpartial保持を適用する。

「作業を読込」で明示的に `review-session.json` を選択すると、現在と同じ原画像組の状態を復元する。pair ID、原画像path/hash/bytes、寸法を照合し、別の組なら変更せず拒否する。保存時に参照していたJPEG/レポートを保存JPEGの基準として開き直し、その上へ保存した調整値をプレビュー表示する。各点と用途、次の点の用途を戻し、残差は原座標と現在の計算から再計算する。

画面を閉じた後は `scripts/Open-StillReview.ps1 -Session '<明示したreview-session.json>'` または `A0CameraStitcher.StillReview --session '<明示したreview-session.json>'` で再開できる。従来の `-Report` / `--report` 起動も維持する。最新ファイルや別pairの原画像を自動選択しない。作業を保存していない点は閉じると破棄する。表示倍率・pan位置・未完了の点・未適用候補の復元は今回の対象外。

形式は `a0.still-review-session.v1`。参照reviewの絶対local path/SHA-256、pair ID、A/Bのalias/hash/bytes、原寸法、中心基準の調整値、次の点の用途、0～32組の点と用途を記録する。三つの品質受入flagsはfalse。既存の合成レポートv1/v2/v3は変更しない。残差を保存した数値として信用せず、読込後に再計算する。原画像を変更せず、校正profileや製品の成功レポートへ昇格しない。

読込時は256KiB上限、schema/重複/未知/欠損field、有限数値/用途/座標/重複/点数/被覆crop、参照reviewのhash、入力と参照JPEGのhash/bytes/寸法、即時親リンクを検証する。固定名・絶対local参照path・reparse拒否も従来と同じ。保存中は参照review・入力・基準JPEGと即時親をimmutable handleで保持し、変更された参照へ作業を結び付けない。

native `--report ... --smoke` は作業の明示保存、点/用途/調整値の変更、失敗読込での現在状態保持、作業の復元から再Merge/条件復元まで確認する。`--session ... --resume-smoke` は直前の明示smokeで保存した3点の作業を別プロセスで開き、調整2/検証1、原座標/用途/細かい調整値と再計算した検証残差5px、GDI描画と候補の自動再計算なしを確認して終了する。両方ともfile-onlyでカメラ操作は行わない。ファイル選択ダイアログだけはsmoke中に明示保存したファイルへ固定する。

## 二組の撮影フロー検証と合焦拒否の診断 (#343)

`--seconds 180 --pair-cycle-smoke` は同じwindow/leaseで最大二組を確認する明示試験。各組は既存の「両台撮影」commandを通り、各組の静止結果が実描画され、再開後のA/Bが新しく取得・描画され、さらに「ライブCに戻す」で新しいCの描画を確認してから次組へ進む。二組完了で終了し、一度でも失敗すれば次組へ進めず再撮影しない。通常起動に自動撮影はない。`--pair-smoke` と同じく、その PC で固定の合成条件が使える事が前提。使えない時は合成を飛ばすので、仮Merge の数（2 件）が足りず、試験は `FAIL` で終わる。

`PairCycleProbe` は試験だけの純粋な進行判定。session/pair/saved数、busy/失敗状態、現在のLive/merge鮮度と、前組の静止/C描画数を使う。以前の描画数で再開を成功にせず、一つの段階からcapture commandを重複送信しない。撮影コマンドや保存処理、校正/承認APIには触れない。実機結果が揃うまでは二組の成功と扱わない。

初回のA shutter受付成功後に画像通知が得られず、別の読み取り診断とAF-only操作でAのOutOfFocus（0xA002）を確認した（※未検証: 実行日・コマンド・出力の控えなし）。撮影前と受付後のDeviceReadyでこの拒否を検出し、typedな理由をUIまで渡す。受付成功だけを画像到着・合焦の成功とせず、自動AFやシャッター再送は行わない。両台撮影ではAの受付後のDeviceReadyを、Bのシャッターの後（Aの取り込みの先頭）に確認する。そのためAがOutOfFocusでもBのシャッターは既に送られているが、撮影前に両台のDeviceReadyを確認するので、起きるのは撮影前から受付後の間に状態が変わった場合に限る。合焦拒否時も既存原画像や診断partialを保持し、撮影失敗後のライブ自動再開は無効のままとする。

`--capture-diagnostics` は登録A/BのreadinessとLive状態・禁止理由、露出時間（0x500D）・フォーカスモード（0x500A）・電池（0x5001）を読むだけの診断。既存のLive AFモードも読む。aliasを再確認し、hardware leaseと12秒の停滞watchdogを使って各sessionをCloseする。Start/AF/シャッター/設定writeは行わず、raw値をprivateログへ記録する。追加識別子は[公開PTP header](https://github.com/gphoto/libgphoto2/blob/v2.5.31/camlibs/ptp2/ptp.h)の数値事実を参照し、SDK資料は利用しない。

`--seconds 20 --af-prepare-smoke` は、別途承認済みのA/BのAF buttonを各一回だけ実行する準備確認。撮影・近遠drive・AFモードwriteは0で、両側の完了応答とLive終了を確認する。これは撮影処理への自動AF追加ではなく、光学的な合焦や図面品質の保証でもない。AFも拒否される場合は被写体の距離・明るさ・模様を確認し、撮影の再試行を進めない。

`--capture-event-diagnostics` は既存の読み取り状態診断に、Live offで各側四回のイベント読取を加える。通知コード/件数だけを記録し、storage ID/object handle/画像は出さない。イベント読取専用gateはCheckEvent/READ/ENDのみ。原画像のdownload・撮影・設定変更・Live開始・AFは行わず、通知を消費したことを画像帰属や撮影許可に置き換えない。最新の成功系列と別系列の拒否は [継続開発時開発状況](DEVELOPMENT_STATUS_20261019.md) に区別して記録する。

## 保存ペアから位置・色補正評価へ接続する (#352)

`scripts/Invoke-StillPairCorrection.ps1` は、明示選択した保存reviewの原画像二枚を、既存のdraft校正・幾何補正・任意の色補正評価へ渡すカメラ不要の開発用入口。PowerShell 7.2以上を使用する。撮影やLive Viewを開始せず、通常の撮影画面の動作も変更しない。元の手動translation/回転/倍率はreviewの来歴として保持し、この評価では明示したdraft profileと補正jobを適用する。

最初に `A0CameraStitcher.StillReview --report <絶対パス> --evaluation-inputs` を実行する。既存strict readerでv1〜v3とv5〜v13（v4は読まない）のschema、品質未承認flags、A/B alias、原画像/保存JPEGのsize・hash・寸法と直前の親revisionを検証する。画面は作らず、失敗時にもdialogを出さない。戻る `a0.saved-review-evaluation-inputs.v1` JSONはローカルの橋渡し専用で、実ファイルの絶対パスを含むため公開しない。

scriptはreview・保存JPEG・親report・原画像・profile・jobのfile/ancestorを読み取り用に保持して検証し、既存 `StitchEval` を一度だけ呼ぶ。profile、幾何job、出力ラスタ、resampling、未使用の出力directoryと、既存評価CLIの除外対象product rootをすべて明示する。色jobは任意。人工fixtureのpolicyを実写用の承認値として自動採用しない。

```powershell
# 各変数は利用者が明示した通常local固定drive上の絶対パス、または評価条件。
pwsh -NoProfile -File scripts/Invoke-StillPairCorrection.ps1 `
  -Report $reviewReport -Inspector $stillReviewExe -Evaluator $stitchEvalExe `
  -ProfileFile $draftProfile -CorrectionJob $geometryJob -ColorJob $colorJob `
  -ProductRoot $excludedProductRoot -OutputDirectory $newEvaluationDirectory `
  -LeftUm $left -TopUm $top -RightUm $right -BottomUm $bottom `
  -Dpi $dpi -WidthPixels $width -HeightPixels $height -Resampling $resampling
```

幾何補正だけの評価では `-ColorJob` を省略する。`StitchEval` と `StillReview` はSDKなしで `A0_BUILD_STITCH_EVAL=ON` / `A0_BUILD_WPD_DUAL_PREVIEW=ON` を明示した開発buildから指定する。

| exit | 結果 |
| --- | --- |
| 0 | 既存の評価JPEG/report/manifestを保存・照合し、元reviewへのbindingも確定 |
| 3 | 幾何または色補正の数値的拒否。診断reportと拒否bindingを保持し、成功JPEG/manifestなし |
| 2 | review・引数・入力・子process・保存/照合等の失敗。既存入力と生成済みの診断候補を保持 |

最終 `review-evaluation-binding.json` は別の `a0.saved-review-evaluation-binding.v1`。選択したpair ID、review/reportと保存JPEGのhash、A/B原画像hash/size、profile/各jobのhash、実際の成果物の相対名/hash/sizeを結ぶ。実ファイルの絶対パスは書かない。`productApproved=false` / `quality=not-evaluated` のまま。既存の評価manifest形式は変更しない。評価条件を保存する時（`-SaveConditions`）と、保存した評価条件を再読する時（`-ConditionsFile`）は、版が `a0.saved-review-evaluation-binding.v2` になり、その条件ファイルの hash と size を持つ `conditionSet` が付く（[M2_SAVED_EVALUATION_CONDITIONS.md](M2_SAVED_EVALUATION_CONDITIONS.md)）。

bindingはCREATE_NEWのpartialを保持handleでflushし、置換禁止rename・同handleでの再読を行って最後に確定する。exit0と最終bindingの両方を確認して初めて、この保存ペアに結び付いた評価成功と扱う。子のJPEG/manifestだけを見て本接続の成功としない。既存directory・原画像・過去review・profile・jobは上書きせず、自動再試行や最新画像の探索もしない。

`saved_review_evaluation_contracts` は製品renderer/readerをlinkしないprocess-only harnessから、実StillReview・実script・実StitchEvalを呼ぶ。人工7360×4912 JPEG、独立に記述したreview、空白/日本語を含むpathで幾何のみ/色併用の成功、直接CLIと同一JPEG、幾何/色の拒否、改変/誤pair/誤hash、既存出力、子の形式拒否、原画像と条件の不変を確認する。strict readerの既存試験も追加入口に適用する。実図面品質・承認profile・通常画面への組込・映像Cの校正反映は後続工程。

## 取り付けの向きと保存結果・再Merge (#361)

ライブCで `rotated-180`（設定は [WPD_PREVIEW_MERGE.md](WPD_PREVIEW_MERGE.md) の #361 の節）を選んで「両台撮影 → 仮Merge保存」すると、A/Bの `original.jpg` は撮ったまま保存し、撮影時のhashで結び付ける。合成JPEGを作るときだけ、復号したメモリ上のA/Bを180°回してからAを左に並べる。translation、crop、回転・倍率、対応点はすべて回した後の座標で表す。原画像ファイルの回転・書き換えはしない。

確認レポートv1/v2/v3には、`rotated-180` のときだけ `"mountOrientation":"rotated-180"` を加える。`normal` では欄を書かないので、従来と同じバイト列になる。欄の無い既存レポートは `normal` として読む。`"normal"` を明示した欄、未知の値、文字列以外、重複は拒否する。同じ状態を二通りのhashで表さないためで、schema名は進めていない。この欄を知らない旧版のreaderは未知欄として拒否するので、回したレポートを `normal` と取り違えない。向きの記録はレポートの欄だけで、出力JPEGの画素から向きを検証し直すことはしない。

再Merge（手動改訂）は親と同じ向きでなければ保存前に拒否し、出力folderも作らない。読込時も即時親と向きが違えば拒否する。StillReviewはレポートの向きで原画像を復号後に回し、半透明・差分・Aのみ・Bのみの表示と再Mergeに使う。画面上部の数値行の末尾に「取付: 180°回転（A/Bを回して表示・合成）」または「取付: 通常」を出す。「保存条件を読込」と「作業を読込」は向きの違うものを拒否する。作業ファイル `a0.still-review-session.v1` の形式は変えない。点の座標は参照レポートの向きで回した後の原画像pxで、`normal` では従来どおり原画像そのままの座標。

補正評価への受け渡し `a0.saved-review-evaluation-inputs.v1` には `mountOrientation`（`normal` か `rotated-180`）を常に加える。`Invoke-StillPairCorrection.ps1` はこの欄が二値のどちらかであることを確かめるだけで、StitchEvalには従来どおり回していない原画像を渡す。draft profileの射影変換が取り付けの向きを吸収するため、評価の画素は回さない。bindingの形式は変えず、向きはreview reportのhashを通じて結び付く。

`still_review_contracts` は左右で色の違う人工原画像を使い、`rotated-180` の合成の両端が元のAの右側・元のBの左側になること、`normal` では従来どおりAの左側が左端になること、レポートの記録と再読、欄の無い旧レポート、明示normal・未知値・重複・未知欄の拒否、親と違う向きの改訂の拒否（書込時・読込時）、原画像のbyte列とhashの不変を検査する。`saved_review_evaluation_contracts` は受け渡しの向きと、`rotated-180` のreviewから作った評価JPEGが回していない直接評価と同じhashになることを確認する。

## 撮影JPEGでの相似の推定と補正 (#365)

> #396 で方針変更（ADR-0037 Accepted、[固定の合成の設計](design/fixed-composite.md)）。撮影ごとの相似のうち平行移動と回転は合成に当てず、固定の合成条件（#399）で合成し、推定は診断として報告に残す。倍率だけは、左右の差が上限以内なら撮影ごとに当てる（上限を超えたら当てずに不合格。回転は固定の値に縛り、補正の中心は B の画像の中心を固定の写像で出力へ移した点に置き、推定できない時は当てずにゲートに任せる。所有者の決定（2026-11-04、#396））。#400 で切り替え済み（倍率の部分だけを上限以内で当て、ほかは診断。詳細は「仮Merge保存を固定の合成条件で行う (#400)」の節）。この節は切り替え前の経緯と、v5 の報告の説明として残す。

「両台撮影 → 仮Merge保存」は、Cの重なり・上下をJPEG画素に直した平行移動を初期値にして、向きを当てた後の復号済みA/Bで相似（平行移動・回転・倍率）を推定し、方針ファイルに従って未校正Mergeの幾何を決める。推定と判定は合成の前に一度だけ行う。原画像は回さず、書き換えない。StillReviewの再Merge（手動の改訂）では推定しない。設計の元は [M2_AUTO_OVERLAP.md](M2_AUTO_OVERLAP.md) の5.4節の6・7、7.2節、8.3・8.4節。

### 推定器

`EstimateOverlapSimilarity`（`a0_m2_overlap_estimation`）はカメラ・ファイル・時計に依存しない。

- 段: 最も粗い段が約920 px幅になる数だけ1/2にする。7360幅では4段。タイルは粗い段で32 px角、探索は±25 px。7360幅では256 px角・±200 px
- タイル: 初期値で決まる重なり帯に、最大4列×10行を等間隔に置く。AとBの両方で探索範囲が画像の内側に収まる位置だけを使う
- 照合: 勾配の強さの正規化相関を、#364と同じ部品（勾配・1/2縮小・平均を引いた相関）で多段に探す。粗い段の極大を8個、細かい2段では2個まで残す。端数は最良点と上下左右の相関の放物線で求める
- 検証（数値の閾値なし）: 最良点が唯一である。窓や範囲の端に無い。Bのタイルから範囲を同じにしてAを探し直し、同じ整数位置に戻る（往復照合）。Aのタイルの構造テンソルの二つの固有値がどちらも0でない（模様が二方向にある）
- 合議: 検証に通ったタイルのすべての二つ組で相似を作り、残差の二乗の中央値が最も小さいもの（最小メディアン法）を選ぶ。その相似から頑健な標準偏差（残差の中央値×1.4826）の2.5倍以内のタイルを「一致」とし、一致したタイルで最小二乗をやり直す。やり直した相似で標準偏差を求め直して一致を選び直し、選ぶタイルが変わらなくなるまで繰り返す（上限10回）。Bの端のレンズの歪みで最初の広がりが大きくても、外れたタイルを残さないため。1.4826と2.5は統計の定数で、画素の許容値や合否の値ではない。机の格子のような繰り返し模様で周期がずれたまま往復照合を通ったタイルや、別の深さの帯は、ここで外れる
- 成立の条件: 一致が3個以上で、2行以上にまたがる。足りなければ `insufficient-tiles`
- 開始位置: ライブの初期値に加え、長辺640 px以下に縮小した画像に#364の推定器を当てた上位2候補からも同じ手順を回す。一致の数が多い方、同数なら相似の残差RMSが小さい方を採る。完全に同点で結果が違えば `tied-starts`。初期値が探索範囲の外にずれると、偶然そろった少数のタイルでも相似が作れてしまうため、開始位置どうしを競わせる
- 乱数は使わない。同じ入力からは同じ結果を出す
- 当てはめは3通りを同じ一致タイルで出す。相似（4自由度）、倍率を1に固めた当てはめ（回転は相似のatan2の角度のまま、平行移動だけを最小二乗で求め直す。報告では `rigid`）、平行移動だけ。どれを当てるかは判定が決めるので、3通りとも整数のB中心で描けることを確かめ、どれかが描けなければ `outside-image` にする

### 判定

方針ファイルの値だけを使い、コードには既定値を持たない。回転と倍率をそれぞれの上限と比べる。

| 推定の結果 | 合成の幾何 | `geometryBasis` | `decision` | `scaleDecision` |
|---|---|---|---|---|
| \|回転\| ≤ 回転の上限、倍率の差 ≤ 倍率の上限 | 推定した相似（回転・倍率を含む） | `auto-still-similarity` | `corrected` | `corrected` |
| \|回転\| ≤ 回転の上限、倍率の差 > 倍率の上限 | 回転だけ当て、倍率は1。平行移動は倍率1で求め直した値（`rigid`） | `auto-still-rotation` | `corrected` | `scale-exceeded` |
| \|回転\| ≤ 回転の上限、方針ファイルに倍率の上限なし | 同上（倍率は1） | `auto-still-rotation` | `corrected` | `no-scale-policy` |
| \|回転\| > 回転の上限 | 推定した平行移動だけ。上限で切った部分的な補正はしない | `auto-still-translation` | `rotation-exceeded` | `scale-exceeded`・`no-scale-policy`・`not-applied`（倍率は上限の内側だが回転が超えたので当てない） |
| 方針ファイルなし | 推定した平行移動だけ。回転・倍率は記録と表示だけ | `auto-still-translation` | `no-policy` | `no-policy` |
| 推定できない | ライブから引き継いだ平行移動（#334と同じ合成） | `live-preview` | `undetermined` | `undetermined` |

- 上限と等しい値は補正する。回転は絶対値、倍率は「倍率を%にした値と100の差の絶対値」（1.01も0.99も差1%）を比べる
- 倍率が上限を超えた時に回転だけ当てるのは、回転の上限は所有者が別に置いた値で、倍率の超過は回転の補正の可否と関係しないため（#365のレビューの差し戻しで決めた）。回転を当てて倍率を1に固めた時は、倍率1のまま重なり帯に合うよう平行移動を求め直す。相似のB中心をそのまま使うと、倍率の差の分だけ重なり帯がずれる
- 倍率が上限を超えたら、回転の判定に関わらず `scale-exceeded` を記録して警告する。超えた項目は全部記録する
- 相似の後の残差（一致したタイルの最大）が方針ファイルの警告値を超えたら `fit-residual-exceeded` を記録して警告する。台形（傾き）かレンズの歪みの疑いで、合成は止めない。警告値が無ければ値を表示するだけ
- 推定した回転はBに当てる回転で、正が合成画面で見て時計回り。警告は「Bを合成画面で見て時計回り（反時計回り）にθ°戻す向き」と出す。カメラ本体をどちらへ回すかは取り付けで決まるので、設置手順で一度確かめる（※要確認）
- 回転の目標（設計案のN12）は置かない。上限の内側はすべて補正する（#362の※仮定）
- 回転が上限を超えた時も、撮影JPEGで推定した平行移動で合成する。設計案10節はライブの値で合成する案だが、上限の対象は回転と倍率なので平行移動は使う（※要確認）

### 方針ファイル

カメラ登録 `camera-map-wpd.json` と同じフォルダ（`%LOCALAPPDATA%\A0CameraStitcher\phase0`）の `wpd-merge-policy.json`。管理者が手で書く。

```json
{"schema":"a0.wpd-merge-policy.v1","rotationAutoCorrectionMaxDegrees":2,"scaleAutoCorrectionMaxPercent":1}
```

- `rotationAutoCorrectionMaxDegrees`（必須、度、0〜180）: これ以下の回転を補正する。2°は#362の所有者の決定による暫定値で、コードには入れていない
- `scaleAutoCorrectionMaxPercent`（任意、%、0以上）: 倍率の差がこれ以下なら、回転と一緒に倍率も補正する。欄が無ければ倍率は補正せず、値を表示するだけ。1%は#362の所有者の決定による当面の値で、コードには入れていない。0にすると倍率がちょうど1の時だけ補正する扱いになり、実際にはほぼ補正しない
- `similarityResidualMaxWarningPixels`（任意、JPEGの画素、0以上）: 相似の後の残差の警告値。値は未決定なので、決まるまでは書かない
- 未知の欄、重複、型の違い、nullの値、schemaの違い、4096 byte超、通常ファイル以外は起動を拒否し、hardware leaseやカメラのopenに進まない。先頭のUTF-8 BOMだけは許す。値は起動時に一度だけ読む。書き換えたらプレビューを起動し直す。消せば補正しない状態に戻る
- 倍率の欄は任意の欄として足したのでschemaは `a0.wpd-merge-policy.v1` のまま。欄の無い既存のファイルはそのまま読め、倍率を補正しない
- ログに `merge_policy=settings sha256=<hash> rotation_max_degrees=<値> scale_max_percent=<値|none> residual_warning_pixels=<値|none>` か `merge_policy=none rotation_correction=0 scale_correction=0` を残す。報告にはファイルのhashと値を記録する
- 作成例（PowerShell 7。Windows PowerShell 5.1の `-Encoding UTF8` はBOMを付けるが、BOMは許す）:

```powershell
Set-Content -LiteralPath (Join-Path $env:LOCALAPPDATA 'A0CameraStitcher\phase0\wpd-merge-policy.json') -Value '{"schema":"a0.wpd-merge-policy.v1","rotationAutoCorrectionMaxDegrees":2,"scaleAutoCorrectionMaxPercent":1}' -Encoding utf8NoBOM
```

### 報告 `a0.uncalibrated-still-review.v5`

- 判定の規則か推定器の出力を変えたら、報告のschemaの版と推定器のidを上げる。v5（推定器 `a0.overlap-similarity.v2`）は倍率の上限を足した時に上げた。v4（推定器v1、倍率の上限なし）は公開前の作業用の版で、読まない
- v1の欄に `geometryBasis` と `automaticAlignment` を足す。`decision` が `corrected`（`auto-still-similarity` か `auto-still-rotation`）の時だけ、v3と同じ形の `adjustment`（anchor=image-center・rotationDegrees・scale）と `crop` を持つ。`adjustment` は実際に当てた値で、倍率を1に固めた時の `scale` は1。推定値は `automaticAlignment.similarity` に残る。`translation` は実際に合成したB中心の整数位置
- `automaticAlignment`: `estimator`（`a0.overlap-similarity.v2`）、`status`（`estimated-not-judged`／`undetermined`）、`reason`（`none`・`no-tiles`・`insufficient-tiles`・`outside-image`・`tied-starts`）、`initialPosition`（`live-preview`／`still-wide-search`）、`tiles`（searched・matched・agreed）、`similarity`（x・y・rotationDegrees・scale）、`rigid`（x・y。回転は `similarity` と同じで倍率は1）、`translationOnly`（x・y）、`residualPixels`（similarityRms・similarityMax・rigidRms・rigidMax・translationOnlyRms・translationOnlyMax）、`decision`、`scaleDecision`、`warnings`（`rotation-exceeded`・`scale-exceeded`・`fit-residual-exceeded` の順）、`policy`（sha256・rotationAutoCorrectionMaxDegrees・scaleAutoCorrectionMaxPercent・similarityResidualMaxWarningPixels。任意の欄が方針ファイルに無ければnull）。推定できない時は `similarity`・`rigid`・`translationOnly`・`residualPixels` がnull、方針ファイルが無い時は `policy` がnull
- 読込時は記録した値から判定をやり直し、`decision`・`scaleDecision`・`warnings`・`geometryBasis`・`translation`・`adjustment` が合わなければ拒否する。品質の三つのfalseと向きの欄（#361）の扱いはv1〜v3と同じ。v1〜v3は従来どおり読める
- 手動の再Merge（v2/v3）はv5を親にでき、子はv5の欄を持たない
- 推定にも両台撮影の180秒の期限が掛かる。推定の後にも期限を確かめる

### 表示

- 両台撮影の後、保存先に続けて結果を一行で出す（補正した値、上限超えの警告と戻す向き、倍率を補正しなかった理由、方針ファイルなし、推定できず）。倍率が上限を超えたら「倍率が上限を超えたため倍率は補正していません」と倍率・100%との差・上限を出す。一行の末尾に一致タイルの数と、当てた幾何の残差RMSを付ける。ログに `pair_review_alignment`（状態・判定・倍率の判定・相似・`rigid`・当てた値・タイル数・残差・方針のhashと倍率の上限・時間ms・`quality_accepted=0`）を残す
- StillReviewは右欄の先頭に推定の詳細（補正の有無と倍率を当てたか、一致タイル、推定値と当てた値、3通りの残差、開始位置、方針、警告）を出す。手動調整の入力欄の初期値は、開いた報告に保存されている幾何（実際に当てた値）。方針が補正しなかった推定値（方針なし・上限超え・倍率を1に固めた）も自動では入れない。推定値は「推定値を入力欄へ」を押した時だけ入力欄に入れ、調整プレビューに切り替えて状態欄に「推定値を入れました（未保存）」と出す。推定値の無い報告（v1〜v3、推定できなかったv5、手動の子）ではこのボタンを押せない。「作業を読込」は作業ファイルの調整値を、「保存条件を読込」は条件の報告に保存されている幾何を入れ、どちらも推定値は入れない。保存JPEGの表示は変えない。「調整値を戻す」は表示中のJPEGの値に戻す (#382)

### 時間と確認

- 7360×4912の推定は、操作PC-1のReleaseで開始位置3つを回して数秒。復号・合成・保存を足しても180秒の期限に収まる。Debugでは数十倍かかる
- `m2_overlap_similarity_contracts`: 7360×4912の人工画像で、正負の小さい回転と倍率を戻し、相似の後の残差が平行移動だけの時より小さいこと。推定倍率1.0015で、倍率の上限が無い方針・0.1%の方針では当てる倍率が1、回転は相似と同じ角度で、`rigid` の残差が相似以上・平行移動だけ未満になること。1%の方針では推定倍率を当てること。小さい画像で、初期値のずれを広い探索の開始位置で拾うこと、別の深さの帯が合議で外れること、同じ入力で同じ結果、模様の無い画像と一方向の縞では推定しないこと、不正な入力の拒否
- `still_review_contracts`: 方針ファイルの厳格な読込（倍率の欄の有無・null・負・型違い・重複・綴り違い）、上限ちょうど（倍率1.01と0.99は1%の内側、その次の倍精度の値は外側）・符号・上限超え・残差の警告の判定、回転が超えた時の倍率の判定と警告の並び、人工JPEG（倍率1.004）での倍率の上限あり（1%、`corrected`）・なし（`no-scale-policy`、倍率1）・超え（0.2%、`scale-exceeded`、倍率1）・回転超え・`no-policy`・`undetermined`（従来のv1と同じJPEGのbyte列になる）、継ぎ目の差が相似・`rigid`・平行移動だけの順に小さいこと、手動の子の改訂、書き換えたv5（倍率の判定・方針の倍率の値・当てた倍率・`rigid`・警告）とv4・推定器v1の拒否、`rotated-180`、原画像の不変
- 吊り下げリグで撮った保存ペア2組（`rotated-180`）に当てると、どちらも回転は約1°で、相似の後の残差は平行移動だけの時より小さかった。Bの端に近い列のタイルは合議から外れやすく、レンズの歪みが疑われる（※推定）。推定した倍率は2組とも100%との差が1%より小さく、倍率の上限1%の方針では倍率も補正した（上限を置く前と同じ合成）。倍率の上限が無い方針では倍率を1に固め、残差RMSは相似より少し大きく、平行移動だけより小さかった。実画像と細かい値は公開しない

## 設置ごとの固定の合成条件 (#399)

#396 の決定。合成の幾何（B を A に重ねる写像）は撮影ごとに変えず、設置ごとに一度決めた値をすべての撮影で使う。承認済みの rig profile がまだ無いので、開発経路では「固定の合成条件（未承認）」として扱う。この記録は rig profile ではなく、承認を表す欄も持たない。読む側は JPEG の経路（#400）と C の経路（#401）で、今回は書式、検証、作る関数、読み書きの関数と試験までを入れた。

### 作り方と置き場所

- 人が設置の時に明示して一度だけ作る。撮影ごとには作らない。保存済みの review の報告（`LoadSavedStillReview` が通るもの）を渡し、`MakeFixedCompositeCondition(review, 時刻, 倍率補正の上限)` が、その報告が実際に使った幾何を取り出して記録にする。自動の相似（#365）の報告は、推定値ではなく適用された相似（回転が上限超えなら平行移動だけ）。手動の報告（v2・v3）はその値。v1 の報告と、推定できなかった v5 の報告はライブの平行移動
- ファイルは `wpd-fixed-composite-condition.json`。`wpd-merge-policy.json` と同じフォルダ（`%LOCALAPPDATA%\A0CameraStitcher\phase0`）に置く想定。`LoadFixedCompositeCondition(ファイル, ハッシュ関数)` は、ファイルが無ければ「固定の合成条件が無い」（`std::nullopt`）を返し、あるのに読めない・厳密に読めない時は例外にする（壊れたファイルを「無い」と取り違えない）。戻り値にはファイルのバイト列の SHA-256 も付く（#400・#401 が報告に残す用）
- 書き込みの `WriteFixedCompositeCondition` は新しいファイルとしてだけ書く。検証、`.partial` への排他的な作成、書き戻して読み直し、置き換えなしの rename の順で、既にあるファイルは上書きしない（同じ内容でも拒否）。親のフォルダは作らない。既存の `.partial` があれば拒否し、消さない。失敗した時はこの呼び出しが作った `.partial` だけを消す。v1 は最初の記録の書式。記録を変えて保存し直す時（継ぎ目の列の変更など）は、#396 の決定（A3）のとおり、前の記録を消さずに残し、新しい記録が前の記録の SHA-256 を持つ。その親の欄を持つ書式と、どの記録を有効にするかは #403 で足す（v1 は親の欄を持たない）

### 書式 `a0.fixed-composite-condition.v1`

```json
{"schema":"a0.fixed-composite-condition.v1","approval":"unapproved","createdUtc":"2026-11-04T12:34:56Z","source":{"reviewReportSha256":"<64 桁の小文字 16 進>","pairId":"pair-1","method":"live-preview"},"mountOrientation":"normal","sourceDimensions":{"width":64,"height":48},"mapping":{"translation":{"x":32,"y":4},"rotationDegrees":0,"scale":1,"anchor":"image-center","crop":{"left":0,"top":4,"right":0,"bottom":4}},"output":{"width":96,"height":44},"scaleAutoCorrectionMaxPercent":1,"seam":{"column":48,"origin":"band-center-provisional"}}
```

数値は書式の説明用の人工の値で、実測値ではない。

| 欄 | 意味 |
|---|---|
| `approval` | 常に `unapproved`。ほかの値は読めない。`approved` に当たる値は持てない |
| `createdUtc` | 作った時刻（UTC、秒）。実在する日付と時刻だけ |
| `source.reviewReportSha256` / `pairId` | 元にした review の報告のバイト列の SHA-256 と pairId。パスは持たない（報告が移動しても記録は読める） |
| `source.method` | 写像の作り方。報告の `geometryBasis` と同じ名前: `live-preview`（v1、推定できなかった v5）、`manual-still-pixels`（v2）、`manual-still-similarity`（v3）、`auto-still-translation`・`auto-still-rotation`・`auto-still-similarity`（v5）。写像と食い違う名前（平行移動だけの方式で回転が 0 でない、など）は読めない |
| `mountOrientation` | `normal` か `rotated-180`。報告と違い、`normal` も省かず書く |
| `sourceDimensions` | 撮影画像の原寸の幅と高さ（A と B は同じ大きさ） |
| `mapping` | B の画像中心を A に対して `translation`（原寸の画素、整数）へ置き、`rotationDegrees`（度）と `scale` で中心まわりに回して拡大する。座標は向き（`mountOrientation`）を当てた後の原寸の画素。`crop` は出力の切り取りで、写像から求まる「覆われた長方形」と一致しなければ読めない |
| `output` | crop 後の合成の大きさ。写像から求まる値と一致しなければ読めない |
| `scaleAutoCorrectionMaxPercent` | 撮影ごとに倍率だけ補正してよい差の上限（%）。回転と平行移動は固定のままで、超えたらゲートで不合格にする（#396 の決定）。必須。所有者の決定: 1%（初期値）。値は記録を作る時に方針ファイル `wpd-merge-policy.json` の `scaleAutoCorrectionMaxPercent` から写す。コードの既定値にはしていない（記録を作る関数は引数で受け取る）。実機で測った後に見直す前提で、承認された光学的な閾値ではない。範囲は方針ファイルと同じ（有限、0 以上）。倍率の推定と補正そのものは #400 |
| `seam` | 継ぎ目の列。次節 |

`mapping` から `PairRenderParameters` を作る `FixedCompositeRenderParameters` は原寸用で、報告が描いたものと同じ行列と crop を返す。ライブビューの大きさへ縮める関数はここには無い（#398 の `ScaleFixedSeamCondition` を #401 が使う）。

### 継ぎ目の列

継ぎ目は縦にまっすぐな 1 本で、列は記録が持つ（#396 の再改定）。すべての撮影で同じ列を使い、人が C の画面でドラッグして変える（#403、設計待ち）。

- `seam.column`: crop 後の出力の画素の列（0 以上、`output.width` 未満）
- `seam.origin`: `band-center-provisional`（仮。帯の中央）か `operator`（人が動かした）。仮のときは `column` が帯の中央と一致していなければ読めない。人が動かしたら `operator` にする
- 帯は A と B が全出力行で覆っている列の範囲（列の全体が覆われた列だけ数える）。`FixedCompositeOverlapBand(写像, 幅, 高さ)` が写像と crop だけから計算し（画像は読まない）、`ProvisionalSeamColumn` が `(最初の列 + 最後の列の次) / 2`（切り捨て）を返す。例: 帯が 32〜63 列なら 48
- 検証は出力の幅の中にあることまで。混ぜ幅の半分を含めて帯に収まるかは、合成する側（#398 の `RenderPairFixedSeam`、`CanRenderFixedSeam`）が確かめる

### 読めない記録

壊れた JSON、重複キー、違う schema、足りない欄・余計な欄（どの階層でも）、型の違い、有限でない数・範囲外の数（`1e999` を含む）、整数の欄の小数や指数表記、大きさ 0、撮影画像を覆えない写像、未知の向き・方式・出どころ、`approved` などの承認の値、4096 byte 超、通常ファイル以外は、すべて同じ例外で拒否する。先頭の UTF-8 BOM だけは許す。

### 範囲外と将来

- 校正（#374）から作る場合の欄は、この版では持たない。校正由来の出どころが決まったら、その欄を足した新しい schema 名で出す（この版の reader は知らない欄を拒否するので、混ざらない）
- JPEG の経路の切り替えは #400（次の節で入れた）、C の経路の切り替えは #401（[WPD_PREVIEW_MERGE.md](WPD_PREVIEW_MERGE.md) の「固定の合成条件で描くC」）。継ぎ目の列を人が動かす操作と保存し直し方（#403）は含まない
- 記録を作る入口は #400 の開発用 CLI（`StillReview --make-fixed-composite-condition`）。C の画面から作り直す入口は #403 で作る

### 確認

- `m2_fixed_composite_condition_contracts`（`tests/fixed_composite_condition_tests.cpp`、カメラ・実ファイル不要）: 書式の全文、往復、方式ごとの作成（v1・v2・v3・v5 の各判定を人工の値で）、各拒否、帯の計算（回転・倍率つきの写像で、帯の列が全行で覆われ、外側の列が覆われないことを画素ごとに）、仮の継ぎ目と `operator` の扱い、倍率の上限の範囲（方針ファイルの検証と同じ受理）、一時フォルダでの書き込み・読み込み・上書きの拒否
- `still_review_contracts`: 実際に書いた v1・v2・v3・v5 の報告（回転のみ、倍率が上限超え、回転が上限超え、推定なし、`rotated-180`、seam-cut を含む）を `LoadSavedStillReview` で読み、記録の写像・crop・出力の大きさが報告と一致し、保存して読み直せること

## レンズの歪みを含む固定の合成条件 v2 (#405 W1・W6、親 #396)

設計は [固定の合成条件（レンズの歪みを含む）](design/fixed-composite-lens.md)。v1 は B を A に重ねる相似（平行移動・回転・倍率）だけで、レンズの歪みを表せない。v2 は、校正（#374）が書く rig profile 2.0.0 の校正済み draft を参照し、その写像で合成する。この節は記録そのもの（書式、検証、読み書き、作る関数）と、作る入口（W6: 作る時の検査、倍率の写像、CLI）まで。合成の関数は W2（次の節）。倍率の撮影ごとの推定と補正は W3（その後の節）。JPEG の経路は W4（「v2 の JPEG の経路」の節）で v2 に切り替えた。C の経路は W5 で v2 に切り替えた（[WPD_PREVIEW_MERGE.md](WPD_PREVIEW_MERGE.md) の「レンズの歪みを含む固定の合成条件（v2）で描くC」）。

v1 と同じく、承認を表す欄を持たず、`unapproved` 以外は読めない。profile も承認しないし、書き換えない。

### v1 との並存

- ファイル名は v1 と同じ `wpd-fixed-composite-condition.json` の 1 つだけ。中の `schema` で版を分ける。`LoadFixedCompositeConditionAny(ファイル, ハッシュ関数)` が `schema` を見て、v1 なら `ParseFixedCompositeCondition`（v1 の reader そのもの。同じバイト列に同じ関数を当てる）、v2 なら v2 の reader に渡し、`std::variant` で返す。ファイルが無ければ `std::nullopt`、それ以外で読めなければ例外（v1 と同じ）
- v1 の reader・writer・書式・試験は変えていない。v1 の `LoadFixedCompositeCondition` に v2 のファイルを渡すと、schema が違うので例外になる。つまり v1 しか知らない経路は v2 のファイルを黙って読まず、使えない側に倒れる
- v1 から v2 への切り替えは人が行う。v1 のファイルを別の名前へ移してから v2 を書く（`WriteFixedCompositeConditionV2` は既存のファイルを上書きしない。v1 のファイルの上にも書けない）。どの記録を有効にするかの仕組みは #403

### 書式 `a0.fixed-composite-condition.v2`

```json
{"schema":"a0.fixed-composite-condition.v2","approval":"unapproved","createdUtc":"2026-11-04T12:34:56Z","revision":{"parentSha256":null},"source":{"profileFile":"wpd-fixed-composite-profile-0123456789abcdef.json","profileFileSha256":"<64 桁の小文字 16 進>","profileFingerprintSha256":"<64 桁の小文字 16 進>"},"mountOrientation":"normal","outputRaster":{"regionUm":{"left":100000,"top":100000,"right":110000,"bottom":108000},"dpi":254,"widthPixels":100,"heightPixels":80},"scaleAutoCorrectionMaxPercent":1,"seam":{"column":50,"origin":"band-center-provisional"}}
```

数値は書式の説明用の人工の値で、実測値ではない。

| 欄 | 意味 |
|---|---|
| `approval` | 常に `unapproved` |
| `createdUtc` | 作った時刻（UTC、秒） |
| `revision.parentSha256` | 前の記録のファイルの SHA-256（64 桁の小文字 16 進）。最初の記録は `null`（#396 の A3）。この欄は形だけを検証する。親をたどる・どの記録を有効にするかは #403 |
| `source.profileFile` | 参照する profile のファイル名。条件と同じフォルダの中だけで探す。名前だけで、フォルダの区切り・親のフォルダ・ドライブ名・`..`・Windows のデバイス名・条件自身の名前は拒否（6〜96 文字の `A-Za-z0-9._-`、先頭は英数字、末尾は `.json`）。作る入口が写す時の名前は `wpd-fixed-composite-profile-<ファイル SHA-256 の先頭 16 桁>.json`（`FixedCompositeProfileFileName`）。この形は記録には要求しない（識別は次の hash が担う） |
| `source.profileFileSha256` | profile のファイルのバイト列の SHA-256。読む時に照合する |
| `source.profileFingerprintSha256` | ADR-0034 の fingerprint（`RigProfileV2::FingerprintSha256`）。読む時に計算し直して照合する |
| `mountOrientation` | 校正した時の取り付けの向き（`normal` か `rotated-180`）。今の向きとの照合は経路の側（v1 と同じ） |
| `outputRaster` | 開発用の出力ラスタ。文書の面の `regionUm`（マイクロメートル、整数）、整数の `dpi`、`widthPixels`・`heightPixels`。画素数は領域と DPI から切り上げで決まる値と一致しなければ読めない（ADR-0034）。所有者の決定（`HG-0001`）ではなく、人が作る時に指定した未承認の値。コードの既定値は無い |
| `scaleAutoCorrectionMaxPercent` | 撮影ごとに倍率だけ補正してよい差の上限（%）。v1 と同じ意味と範囲（有限、0 以上）。必須で、コードの既定値は無い。v2 の reader は作る側と同じく 100 未満だけ受け付ける |
| `seam` | 継ぎ目の列（v1 と同じ意味）。`column` は出力ラスタの画素の列（0 以上、`widthPixels` 未満）、`origin` は `band-center-provisional` か `operator` |

写像の値（内部パラメータ、歪みの係数、文書→画像の射影）は記録に写さず、profile だけが持つ。撮影画像の大きさ（profile の `cameraModel` が固定）、補間の種類、有効期限も持たない。v1 の `source.reviewReportSha256`・`pairId`・`method` は v2 には無い（保存済みの review ではなく校正から作るため）。

### 読む時と作る時の検査

読む時（`LoadFixedCompositeConditionAny`、JPEG の経路では撮影のたびに期限の中で）:

1. 書式（`ParseFixedCompositeConditionV2`）: 欄の過不足、重複キー、型、整数の表記（小数・指数・`-0` を拒否）、範囲、`approved`、BOM と空白以外の前後のデータ、4096 byte 超
2. profile を同じフォルダから読む（無い・通常ファイルでない・256 KiB 超は例外）。バイト列の SHA-256 が `profileFileSha256` と一致すること。一致しなければ profile を解釈しない
3. profile が rig profile 2.0.0 として読め、fingerprint が `profileFingerprintSha256` と一致すること
4. profile が校正済みの draft であること（approved や、校正の欄が空の雛形は拒否）。`cameraOrder` が A 左・B 右であること。2 台の射影が記録の出力ラスタの上で有効なこと（`ValidateCalibrationForEvaluation`。領域が用紙の中にあること、歪みの単調性、射影の分母の符号を含む）

fingerprint は空白やメンバーの順序に影響されないので、空白だけ違う profile は fingerprint が同じでもファイルの SHA-256 で拒否される。

作る時（`MakeFixedCompositeConditionV2`、純粋な関数でファイルは読み書きしない）: 上の 1〜4 に加えて、設計の 3.9 節の 3〜5（倍率の上限の範囲のどの倍率でも出力が A か B で覆われること、継ぎ目の列と混ぜ幅の半分がすべての行で重なりに入ること、仮の列が帯の中央と一致すること）を確かめる。この 3 つは写像で合成する関数（W2）が要るので、検査そのものは `FixedCompositeCreationCheck` として外から受け取る。**検査が渡されない時は記録を作らない**（覆いと継ぎ目を確かめないまま記録を作らないため）。検査の実装は次の「作る時の検査（W6）」、入口は「v2 の条件を作る入口（W6）」。

### 範囲外

- 倍率の撮影ごとの推定と当てはめは W3（「倍率の撮影ごとの推定と補正」の節）。報告の新しい版（v7）と JPEG の経路は W4（「v2 の JPEG の経路」の節）。C の写像と格子は W5（[WPD_PREVIEW_MERGE.md](WPD_PREVIEW_MERGE.md) の「レンズの歪みを含む固定の合成条件（v2）で描くC」）
- 継ぎ目の列を人が動かす操作と保存し直しの手順（#403）

### 確認

- `m2_fixed_composite_condition_v2_contracts`（`tests/fixed_composite_condition_v2_tests.cpp`、カメラ・実ファイル不要。共有の rig profile v2 の fixture と一時フォルダだけを使う）: 書式の全文と往復（親の hash あり・なし）、profile の名前の検査、作る関数の拒否（approved・雛形・上下の配置・ラスタの不一致・領域が用紙の外・上限と継ぎ目の範囲・検査が無い・検査が拒否）、書式の拒否、profile の SHA-256 と fingerprint の不一致（空白だけ違う profile を含む）、一時フォルダでの書き込み・上書きの拒否・版を区別した読み込み（v1 の読み込みが v1 の関数と同じ結果、v1 のファイルの上に v2 を書けないこと、profile が無い・差し替え・巨大・フォルダ、名前が親のフォルダを指す記録）
- `m2_fixed_composite_condition_contracts`: v1 の既存の試験。変更なしで通る

### 作る時の検査（W6）

`MakeFixedCompositeCreationCheck()`（`experimental/fixed_composite_creation.hpp`）が、設計 3.9 節の 3〜5 を `MakeFixedCompositeConditionV2` に渡す `FixedCompositeCreationCheck` として実装する。カメラ・ファイル・画像は使わない。検査には 7360×4912 の空の枠（中身は見ない）を A・B の両方に渡し、W2 の `CanRenderMappedFixedSeam`・`MappedFixedSeamBand` をそのまま呼ぶ。つまり継ぎ目の列が検査を通るのは、合成の関数がその列を受けるとき、そのときに限る。

倍率の範囲は、方針ファイルから写した上限 L（%）に対して `1−L/100`・`1`・`1+L/100` の 3 通り（L=0 なら 1 だけ。L が 100 以上なら倍率にならないので作らない）。各倍率で B の写像を次の形にして、同じ検査を回す。

- 3. 覆い（`RequireFixedCompositeCoverage`）: どの行でも、A が先頭の列から続けて覆い、B が最後の列まで続けて覆い、2 つが接するか重なる。つまり出力のすべての標本が A か B に覆われ、A が左のカメラである。覆いは `render::SampleBilinear` と同じ（枠の [0,w)×[0,h)）。違反は行と列の範囲を例外の文に入れる
- 4. 継ぎ目（`RequireFixedCompositeSeam`）: 継ぎ目の列と混ぜ幅の半分（`kSeamBlendDesign.width_pixels` が 8 なので 3 列）が、すべての行で A と B の両方に入る。重なりが無い行、1 続きでない行も失敗
- 5. 仮の列（倍率 1 の帯の中央）: `origin` が `band-center-provisional` の記録だけ。帯は全行で A と B の両方が覆う列 `[最大の first, 最小の end)`（`FixedCompositeBandOfRows`）、中央は v1 と同じ `(first+end)/2` の切り捨て（`FixedCompositeBandCenter`）。`operator` の列は中央に縛られず、4 だけが掛かる

どれかが外れると例外の文に倍率（例 `at scale 0.99 of camera B`）が入る。

### 倍率の写像（W6 が置き、W3 が使う）

`experimental/fixed_composite_maps.hpp`。設計 4.1 節の「B に倍率を入れる所は 1 か所」をここに置いた。W3 の推定・JPEG・C・ゲートは、倍率 k を入れた B の写像をここから作る（重複して作らない）。

- `ScaledDocumentOutputToCamera(ラスタ, カメラ, 中心 P, k)`: 出力の標本の文書の点を P まわりに 1/k 倍（`P + (X−P)/k`）してから、内部パラメータ・歪み・射影をそのまま通す。k=1 は `render::DocumentOutputToCamera` とビット単位で同じ。profile の値は変えない
- `ScaledDocumentMappedFixedSeamInput(パラメータ, k)`: `DocumentMappedFixedSeamInput` の B だけを上の写像にした対。A はそのまま
- `FixedCompositeScaleCenterMm(B)`: 中心 P。B の画素の格子の中心 `((w−1)/2, (h−1)/2)`（7360×4912 なので (3679.5, 2455.5)）を、B の固定の写像の逆で文書へ移した点（設計 5.2 節）。主点が格子の中心にあれば閉じた式 H⁻¹(中心) と一致し、無ければ歪みの逆（`calibration::lens_detail::UndistortPixel`、数値の打ち切りだけの規則）を解く。画像の中心と主点のどちらを使うかが割れる校正は、まだ所有者に確認していない（設計 15 節の 2）
- `TryDocumentPointOfRawPixel(カメラ, 生画素, 文書の点)`: `TryProjectDocument` の逆。W3 の推定が、合意したタイルの点を文書の mm へ移すのに使う
- `FixedCompositeCapturePixelsPerMm(カメラ, 文書の点)`: 文書の 1 mm あたりの撮影画素（射影のヤコビアン、±0.5 mm の中心差分）。25.4 を掛けると、出力 1 画素が撮影 1 画素になる DPI の目安。記録には書かない

### v2 の条件を作る入口（W6）

```
A0CameraStitcher.StillReview --make-fixed-composite-condition-v2 <draft rig profile> --settings-folder <フォルダ> --region-um <left,top,right,bottom> --dpi <整数> [--dry-run]
```

実装は `MakeFixedCompositeConditionV2File`（`fixed_composite_tool_v2.hpp`）。人が設置の時に一度、明示して実行する。自動では作らない。ウィンドウもカメラも使わない（`camera_operations=0`）。

- 入力: 平置き校正（#374）が書く校正済みの draft rig profile（場所は問わない）、設定のフォルダ、出力ラスタの領域（文書の面のマイクロメートル、整数）と整数の DPI。**領域・DPI・倍率の上限に既定値は無く**、渡されない・読めない時は作らない。領域と DPI は所有者の決定（`HG-0001`）ではなく、人が選ぶ開発用の未承認の値。DPI は撮影画像と同じ程度の細かさ（継ぎ目のあたりで出力 1 画素が撮影 1 画素）にすると v1 と比べやすい。`--dry-run` の詳細に、領域の中央でその DPI が A・B それぞれ出る（`capture_equivalent_dpi_a`・`_b`）
- 倍率の上限: フォルダの `wpd-merge-policy.json` の `scaleAutoCorrectionMaxPercent` を記録に写す。ファイルが無い、読めない、その欄が無い時は作らない（v1 と同じ）
- 取り付けの向き: フォルダの `wpd-mount-orientation.json`（無ければ `normal`、ライブのプレビューと同じ約束）を記録する
- 上書きしない: `wpd-fixed-composite-condition.json` が既にあれば作らない。**v1 の条件がある時は作らず、人が v1 のファイルを別の名前へ移してから作り直すよう案内する**（所有者の決定。どの記録を有効にするかは #403）
- profile の写し: 条件と同じフォルダへ `wpd-fixed-composite-profile-<ファイル SHA-256 の先頭 16 桁>.json` として写す（`CopyFixedCompositeProfile`。新しいファイルとして書き、読み戻して照合してから移す）。同じ名前で同じバイト列のファイルがあれば写さずに使い、違うバイト列なら作らない。条件の書き込みに失敗した時は profile の写しだけが残る（内容が名前になっているので害は無い）
- 仮の継ぎ目: 倍率 1 の帯の中央（`band-center-provisional`）。上の検査を通らなければ作らない
- `--dry-run`: 条件を作る手前までの全部（profile の検証、検査 3〜5）を行い、何も書かない。通れば終了コード 0
- 終了コード: 作った 0、dry-run で通った 0、作らなかった 1、引数が足りない・不正 2。標準出力の 1 行目は `fixed_composite_condition_v2_made=… checked=… dry_run=… camera_operations=0`、続けて理由か結果の文（日本語）と、`key=value` の事実（profile_id、出力の DPI と画素数、検査した倍率、帯の列と継ぎ目の列、上記の DPI の目安）。実測の値は出さない

### 確認（W6）

- `m2_fixed_composite_creation_contracts`（`tests/fixed_composite_creation_tests.cpp`、fixture の draft だけ）: 検査する倍率、生画素から文書の点への逆（歪み・主点のずれ・傾きのある人工のカメラで往復）、中心 P（閉じた式、歪みと主点のずれがある場合は順の射影が格子の中心に戻る）、倍率 1 が文書の写像とビット単位で同じなこと、P が倍率によらず動かないこと、帯と中央の計算、検査 3（上限を大きくしすぎて覆えない、A が左でない）・4（帯の端の列、倍率の端でだけ外れる列）・5（中央でない仮の列）、上限 0 だと倍率 1 だけ見ること、歪みのある draft
- `m2_fixed_composite_tool_v2_contracts`（`tests/fixed_composite_tool_v2_tests.cpp`、一時フォルダ）: 方針ファイル・向きの設定・profile・領域・DPI の各拒否（何も書かない）、dry-run、作った記録と profile の写しを `LoadFixedCompositeConditionAny` で読み直して全欄と作る検査を再実行、再実行・v1 のファイル・部分ファイル・同名の別の profile で上書きしない、同じ内容の写しの再利用、`rotated-180` の記録、SHA-256 の既知の値

## 倍率の撮影ごとの推定と補正 (#405 W3)

v2 の写像の上で、撮影ごとに変える倍率 k だけを推定して決める。設計は [レンズの歪みを含む固定の合成条件](design/fixed-composite-lens.md) の 5.2・5.3 節。実装は `DecideFixedScaleV2`（`experimental/fixed_scale_correction_v2.hpp`、カメラ・ファイル・時計を使わない決定的な関数）。v1 の `DecideFixedScale` と報告は変えていない。JPEG の経路（W4）はこの関数を呼ぶ（次の節）。C の経路（W5）は倍率を補正しないので呼ばない。

- 式: 中心 P（`FixedCompositeScaleCenterMm(B)`、B の画素の格子の中心を B の固定の写像の逆で文書へ移した点）のまわりに、A の文書の点 X_a と B の文書の点 X_b が `X_a = P + k (X_b − P) + d` で結ばれるとして、k と d を最小二乗で当てはめる。q = X_b − P、t = X_a − P として `k = Σ(q−q̄)·(t−t̄) / Σ|q−q̄|²`、`d = t̄ − k q̄`。回転は固定（文書の面では A と B が同じ座標なので 0）、平行移動 d は推定の中だけ自由にして、倍率でないずれ（手ぶれ、模様の 1 周期）が k に混ざらないようにする。当てるのは k だけで、d は「倍率で説明できなかったずれ」として mm と出力の画素（`d / (25.4/DPI)`）の両方で返す。残差（rms と最大）も同じ 2 つの単位で返す
- 入力: #365 の推定器（`EstimateOverlapSimilarity`）が返す合意したタイル。推定器は向きを当てた（`rotated-180` なら画素の並びを逆にした）A 左・B 右の 7360×4912 の画像で走らせる。`DecideFixedScaleV2` は画像の大きさ（profile が固定する 7360×4912 でなければ例外）と、条件・profile の対応（fingerprint が合わなければ例外）を確かめる
- 座標の合わせ方: 推定器のタイルの座標は画素の角が原点（画素 i の中心が i+0.5。`overlap_similarity.cpp` の `tile.a_x += 0.5` と、相似の中心が `width/2`）。v2 の写像は保存した順の画素で、画素 i の中心が整数 i（ADR-0034、設計 3.7 節）。そこでタイルの座標 c を `c − 0.5` に直し、`rotated-180` では x を `7359 − (c − 0.5)`、y を `4911 − (c − 0.5)` に戻す（`FixedScaleRawPixelOfTile`）。こうして得た A と B それぞれの生画素を `TryDocumentPointOfRawPixel` で文書の mm へ移す（歪みの逆と文書→画像の逆）。歪みを除いた座標で当てはめるので、端のタイルの歪みが k に混ざらない（試験で、同じタイルを歪みの無い profile で読むと k が 1.00438 になり、真値 1.005 から外れる）
- 使うタイル: 合意に入っていて、2 つの文書の点が解け、2 点の距離が推定器の探索半径（画素）をその点の撮影画素/mm（`FixedCompositeCapturePixelsPerMm`）で割った値以下のもの。1 周期ずれた一致はここで落ちる。3 点以上で 2 行以上が要り、足りなければ推定できない（`too-few-tiles-near-fixed-mapping`）。広がりが 0 か k が正でない時は `degenerate-fit`。使った行の数と最初・最後の行（`used_rows`・`first_used_row`・`last_used_row`）を返すので、縦の広がりを後から確かめられる
- 判定は v1 と同じ: `|100k − 100|` が条件の上限以下なら当てる（ちょうど上限は当てる）、超えたら当てずに `exceeded`、推定できなければ当てずに `not-estimated`（理由は v1 と同じ符号）。上限は条件の記録の値で、コードに既定値は無い
- 当て方: 当てる倍率の写像は W6 の `ScaledDocumentOutputToCamera` だけを通す（`ScaledDocumentMappedFixedSeamInput(profile.parameters, applied_scale)`）。この関数は自前で倍率を掛けない。出力の大きさ（条件のラスタ）は撮影ごとに計算し直さない。上限の範囲のどの倍率でも覆えて継ぎ目が重なりに入ることは、条件を作る時に確かめてある（W6）。当てた後の継ぎ目の確かめ（`RequireFixedCompositeSeam`）は全行を評価するので、この関数では行わず、呼ぶ側（W4・W5）が必要なら行う。`seam_outside_overlap` はこの関数では付かない
- 中心の報告: `center_mm`（文書の mm）と `center_output_pixels`（出力ラスタの画素。`(X − 左上)/ピッチ − 0.5`、`ScaledDocumentOutputToCamera` が標本を取る座標）
- 試験（`m2_fixed_scale_correction_v2_contracts`、`tests/fixed_scale_correction_v2_tests.cpp`、人工のタイルだけ。歪みの無い写像と、2 台に歪みの係数を入れた写像の両方で、`normal` と `rotated-180`）: B を P のまわりに 0.5%・−0.5% 拡大した組で k が真値に戻り d が 0、平行移動だけのずれで k が 1 のまま d に出る、倍率とずれの両方、上限超え・ちょうど上限（測った差をそのまま上限にして、等しいと当てる・直前の値だと当てない）・上限 0、推定できない場合（推定器の理由 5 通り、タイル 2 点、1 行だけ、合意の外、1 周期ずれ、解けない点、広がり 0、符号の反転）、補正後に継ぎ目の列に沿った A と B の位置の差が補正前より小さい（0.5% 拡大で 22.3 px から 1e-10 px 未満。ずれが残る組では残りがずれの分だけ）、座標の合わせ方を閉じた式で独立に読んだ結果との一致、中心 P、決定性、不正な入力の拒否

## v2 の JPEG の経路 (#405 W4)

両台撮影の仮Merge保存（`SavePairReview`）が、条件ファイルの版を見て合成を分ける。設計は [レンズの歪みを含む固定の合成条件](design/fixed-composite-lens.md) の 3.7・5・9 節。撮影の手順（シャッター、取り込み、180秒のdeadline、原画像の保存とhash）は変えていない。C の経路（W5）は [WPD_PREVIEW_MERGE.md](WPD_PREVIEW_MERGE.md) に書き、条件の読み方と「合成しない理由」はこの節と同じものを使う。

### どの版で合成するか

- 条件ファイルは撮影のたびに `SelectFixedComposite`（`experimental/fixed_composite_selection.hpp`。C の経路も `LoadFixedPreviewSource` を通して同じ関数で読む）で読む。ファイル名は v1 と同じ1つで、`schema` が v1 なら今までの #400 の経路（報告は v6）、v2 ならこの節の経路（報告は v7）
- v1 の経路の出力は変えていない。同じ人工の入力で6通り（線形 feather、seam-cut、自動の推定、固定の合成条件で倍率を当てた場合と上限を超えた場合、手動の再Merge）を、この変更の前の版（82e3448）と後の版のビルドでそれぞれ書き、出力 JPEG と報告の SHA-256 がすべて一致することを確かめた（2026-11-04、使い捨ての確認用プログラム。リポジトリには入れていない）
- 合成しない時は、原画像2枚を残して理由を画面と記録に出す（#400 と同じ）。理由の符号は `condition-absent`・`condition-invalid`・`profile-absent`（条件が参照する校正ファイルが条件と同じフォルダに無い）・`profile-differs`（校正ファイルがあるが、条件の SHA-256・fingerprint と違う、校正済み draft として使えない、フォルダや巨大なファイル、共有違反やアクセス拒否で読めない）・`orientation-differs`・`size-differs`（原画像が profile の 7360×4912 でない、または条件の出力に A・B のどちらにも写らない画素がある。手で直した条件で起きる。C も同じ理由で描かない）・`seam-outside-overlap`。`profile-absent` と `profile-differs` は `FixedCompositeProfileError`（`std::invalid_argument` の派生）の種類から決める。C の経路は同じ判定を `SelectFixedComposite` から受け取り、同じ符号をログに出す
- v1 から v2 への切り替えは人が行う（v1 のファイルを別の名前に移してから v2 を作る）。途中で版を混ぜて描かない

### 写像と出力

- 出力は条件の出力ラスタ（文書の µm の領域、DPI、画素数）で、撮影ごとに変わらない。v1 の経路は倍率を当てると出力の窓が変わるが、v2 は変えない。上限の範囲のどの倍率でも覆えることは条件を作る時に確かめてある
- B の写像は `ScaledDocumentMappedFixedSeamInput(profile.parameters, k)` だけが作り、`RenderMappedFixedSeam`（#398 の混ぜる部分を写像の対で動かしたもの）に渡す。継ぎ目は条件の列（縦一直線）、明るさの比は撮影ごと。resampling は生画素から1回
- 写像は保存した順の画素（EXIF の向きを当てない）に対して定義される。取り付けが `rotated-180` の時、推定器にはメモリの中で半回転した A/B（A 左・B 右）を渡し、推定の後でもう一度半回転して保存した順に戻してから合成する。半回転は画素の並べ替えで標本化ではない。設計 3.7 節は写像の側で `u = w−1−u′` に戻す案だったが、それだと被覆の判定（`[0,w)`）が画像の端で最大1画素ずれて、条件を作る時の検査と合成の判定がずれる。画像を戻す方は、検査と同じ座標で判定できる。出力は文書の向きで、取り付けの向きでは変わらない

### 撮影ごとの手順（`WriteUncalibratedStillReview`、`StillReviewRequest::fixed_composite_lens`）

1. 要求の検査: 条件・校正の束縛（`LoadFixedCompositeConditionAny` が返すもの）・条件の hash があり、v1 の固定の合成・手動・自動・seam-cut と同時に指定しない。校正の束縛が条件の hash・fingerprint・ラスタと合わない時は何も作らず `profile-differs`
2. 取り付けの向きと原画像の大きさの検査（合わなければ何も作らない）
3. 被覆の確認（倍率 1）: `RequireFixedCompositeCoverage`。出力のどの画素も A か B に写らなければ、推定せずに `size-differs`。続けて継ぎ目の確認（`CanRenderMappedFixedSeam`）。継ぎ目の列と混ぜ幅の半分が全行で重なりに入らなければ、推定せずに `seam-outside-overlap`
4. 推定の初期位置: B の格子の中心（`FixedCompositeScaleCenterMm`）を A の生画素へ写した位置から、向きを当てた画像での平行移動を作る（半回転では符号を反転）。推定器が受け付けない位置なら、推定せずに `outside-image`
5. #365 の推定器（`EstimateOverlapSimilarity`）を、向きを当てた画像で走らせる。合意したタイルを `DecideFixedScaleV2` に渡す（タイルの座標は W3 の約束どおり保存した順の画素へ直される）
6. 上限以内で当てる場合は、当てた後の写像で被覆と `CanRenderMappedFixedSeam` を確かめる。外れたら倍率 1 のまま、状態を、被覆が欠けるなら `output-uncovered`、継ぎ目が重なりの外なら `seam-outside-overlap` にする（推定は残す）。合成の呼び出しが `std::invalid_argument` で拒否した時も `size-differs` に包み、出力を作る前に止める。条件を作る検査で上限の範囲の両端と 1 を確かめてあるので、ここで外れるのは検査を飛ばした条件か壊れた記録だけ
7. 合成（`RenderMappedFixedSeam`）、JPEG の書き出しと読み直し、原画像の hash の再確認、報告の書き出し

### 報告 `a0.uncalibrated-still-review.v7`

v6 に v2 の情報を足すのではなく、新しい版にした。v6 は相似の写像（translation・adjustment・crop）を前提にした欄を必須とし、v6 の reader は v2 の欄を知らないので、混ぜると「v1 の条件で書いた v6」を変えずに済ませる線が曖昧になる。v1 の条件で書く v6 は変えていない。v7 は `translation`・`adjustment`・`crop` を持たない（写像は profile のもの）。共通の欄（`pairId`、受入フラグ3つ=false、`inputs`、`previewGeometry`、任意の `mountOrientation`、`sourceDimensions`、`output`、`blend`）は v6 と同じ形。

- `geometryBasis`: `fixed-composite-lens`
- `fixedCompositeLens`:
  - `condition.sha256`: 使った条件ファイルの SHA-256
  - `profile`: `file`（条件が記す名前）、`fileSha256`、`fingerprintSha256`、`profileId`（無ければ null）
  - `raster`: `regionUm`（left・top・right・bottom）、`dpi`、`widthPixels`、`heightPixels`
  - `seam`: `column`、`origin`（`band-center-provisional`／`operator`）
  - `scaleCorrection`: `status`（`applied`・`exceeded`・`not-estimated`・`seam-outside-overlap`・`output-uncovered`）、`reason`、`limitPercent`（条件の記録の値）、`estimatedScale`、`differencePercent`、`appliedScale`、`center`（`mm` と `outputPixels`）、`usedTiles`、`usedRows`（`count`・`first`・`last`）、`residual`（`mm` と `outputPixels` に `rms`・`maximum`。推定がなければ null）、`unexplainedShift`（d。`mm` と `outputPixels`。推定がなければ null）、`notice`
  - `policyLimit`: v6 と同じ（方針ファイルとの照合。合成は常に条件の値）
  - `estimate`: 推定器の概要（`estimator`・`status`・`reason`・`initialPosition`・`tiles` の searched・matched・agreed）。推定器自身の相似の当てはめは記録しない（使っていない）
- `blend`: v6 と同じ `fixed-seam`（継ぎ目の列は `fixedCompositeLens.seam` に1回だけ）

読む時（`LoadSavedStillReview`）は、欄の過不足、重複、型、受入フラグ、alias・hash・寸法に加えて、導ける値を書き込みと同じ式で計算し直して照合する。食い違えば拒否する: 出力ラスタの µm・DPI と画素数、JPEG の大きさと画素数、継ぎ目の列が幅の内にあること、`differencePercent`、状態と上限・理由の関係、推定器の状態と理由の組、使ったタイルが合意したタイル以下であること・行の範囲、中心・残差・d の出力画素値（mm とピッチから）、方針ファイルとの照合の分類と注意文、原画像の大きさが profile の 7360×4912 であること。報告だけでは確かめられない値（profile の hash・fingerprint・識別子、ラスタ、中心 P、仮の継ぎ目が帯の中央であること）は、`VerifySavedFixedCompositeLens(報告, 校正の束縛)` が profile と照合する。

v7 は相似の写像を持たないので、相似を前提にする道具は拒否する: `SavedStillReviewRenderParameters`、`--blend-compare`（`CompareStillReviewBlends`）、v1 の条件を作る `MakeFixedCompositeCondition`、再Merge・手動の調整・対応点・作業の保存と復元（画面ではボタンを使えなくする）。

### 表示

- 画面の状態行: 「固定の合成条件（校正の写像・未承認）で合成: 継ぎ目の列 N（…、桃色の縦線）」と倍率の補正の結果（補正した倍率、100% との差、上限）。補正しない時は理由の注意文
- StillReview で v7 を開くと、保存JPEGと継ぎ目の線（「継ぎ目を表示」）と、右の欄に条件・校正ファイルの SHA-256、校正の識別子、出力の領域・DPI・画素数、補正の中心 P、推定した倍率、使ったタイルと行、倍率で説明できなかったずれ d（mm と出力画素）、一致タイルの数が出る。位置・回転・倍率の調整と再Merge は使えない
- 時間の計測結果は報告に書く。この文書には書かない

### 確認

- `still_review_lens_contracts`（`tests/still_review_lens_tests.cpp`。カメラ不要。7360×4912 の合成画像2枚を JPEG に書き、本物の推定器を通す。引数に StillReview の実行ファイルを渡すと v7 の報告を `--smoke` で開く）:
  - 条件の選択: v1・v2、ファイルなし、壊れた記録・未知の schema・approved・未知の欄、profile なし・差し替え・途中で切れた・フォルダ
  - 3種類の取り付け（歪みなし、歪みあり、歪みありで `rotated-180`）で、B に既知の倍率と平行移動を入れた組から、倍率が戻る（許容 6e-4）、d が入れた平行移動に戻る、補正した合成が世界に近く補正なしより近い、元画像が変わらない
  - 上限以内・ちょうど（測った差をそのまま上限にして当てる）・直前の値（当てない）・補正なし（上限 0）
  - 推定できない（模様のない組）、補正すると継ぎ目が重なりの外に出る（検査を飛ばした条件）、倍率 1 でも継ぎ目が外れる（推定せずに合成しない）
  - 内容の違う2組で、写像・出力ラスタ・継ぎ目の列・中心 P が同じ
  - 条件が無い・壊れている・profile が差し替わっている・向きや大きさが違う時に合成せず、原画像と出力先が変わらない
  - 報告の往復（書いた値が読み戻る）と改ざんの拒否（改ざんしていない対照を含む）、profile との照合
  - 画面の文
- `still_review_contracts`、`m2_fixed_composite_condition_contracts` など v1 の既存の試験は変更なしで通る
- `A0CameraStitcher.StillReview --report <v7> --smoke`: 保存JPEG、継ぎ目の線の画素、倍率の欄、ボタンの配置を確かめる

### 時間

原寸（7360×4912 の2枚、出力は撮影画像と同じ程度の細かさ）で、推定・合成・保存を人工の画像で計測した（`still_review_lens_tests <fixture> --measure`）。数値は公開しない。

## 仮Merge保存を固定の合成条件で行う (#400、親 #396)

「両台撮影 → 仮Merge保存」の合成は、Cの値でも撮影ごとの推定でもなく、固定の合成条件（#399）で決める。撮影の手順（シャッター、取り込み、180秒のdeadline、原画像の保存とhash）は変えていない。ライブのC（`RenderPreviewMerge`）はこの変更では触らず、#401 で切り替える。

### 何が固定で、何が撮影ごとに変わるか

| | 決め方 |
|---|---|
| 写像（平行移動・回転・基本の倍率） | 固定の合成条件。撮影ごとに変えない |
| 継ぎ目の列 | 固定の合成条件の列（縦一直線）。出どころ（`band-center-provisional`／`operator`）も報告に残す |
| 明るさの比 | 撮影ごとに、継ぎ目に沿って測って B に掛ける（#398 の関数の中。計算は #368 と同じ） |
| 倍率の補正 | 撮影ごとに、左右の倍率の差が上限以内なら B にだけ当てる（次の節）。回転と平行移動は直さない |

合成は `RenderPairFixedSeam`（#398）で行う。継ぎ目の左は A、右は B で、混ぜるのは継ぎ目を中心とした 8 px（`kSeamBlendDesign`、承認値ではない）だけ。

### 倍率の補正（ADR-0037 決定6、#396 の B7）

所有者の決定（2026-11-04、#396）: (1) 回転は固定の値に縛り、撮影ごとに変えるのは倍率だけ。(2) 倍率の補正の中心は、B の画像の中心を固定の写像で出力へ移した点に置く（最初の決定「継ぎ目の列の上」を同じ日に置き換えた。どちらでも継ぎ目の線は動かない）。(3) 倍率を推定できない時は補正せず、固定の写像のまま合成する（ゲートの判定に任せる）。以下はこの決定の実装で、当てはめの方法（回転を縛る方法、使うタイルの条件）は #400 の設計。

- **モデル**: 固定の写像 H に、1 つの係数 k を点 P を中心に掛ける。`x_A = P + k (H(b) − P)`。P は **B の画像の中心（原寸の (幅/2, 高さ/2)。写像の `anchor:"image-center"` と同じ取り方）を、固定の写像で出力へ移した点**（`FixedScaleCenter`。所有者の決定 2026-11-04、#396、所有者の言葉「B の中心に改める」。同日の最初の決定の「継ぎ目の列上」を置き換える）。ピントや高さの変化は B の光学中心のまわりにかかるので、この中心なら倍率だけの変化にずれが残らない。継ぎ目の線は動かない: 継ぎ目は出力の列で決まり、補正後の窓も左端を保つので、B をどこを中心に拡大しても列は変わらない。回転は H のまま、平行移動は H のまま（P を中心にした拡大が生む移動だけが加わる）。報告の `scaleCorrection.center` は、この P（A の画素）
- **推定**: #365 の推定器（`EstimateOverlapSimilarity`）を、固定の平行移動を初期位置にして走らせる。推定器の相似の当てはめは回転と平行移動も自由に動かすので、その倍率をそのまま使うと、回転や位置のずれが倍率に混ざる。そこで推定器が返した「合意したタイル」（A の点とそれに合う B の点）だけを使い、回転は H に縛ったまま、推定の中だけ平行移動を自由にして k を求め直す。`q = H(b) − P`、`t = a − P` として `t = k q + d`、`k = Σ(q−q̄)·(t−t̄) / Σ|q−q̄|²`、`d = t̄ − k q̄`（`DecideFixedScale`）。平行移動を縛ったまま `t = k q` を解くと、倍率でないずれ（揺れ、1 周期のずれ）がタイルの偏りに応じて k に混ざるため（#400 のレビュー H1）。**当てるのは k だけ**で、`d`（倍率で説明できなかったずれ、P（B の画像の中心を移した点）を原点にした量）は `scaleCorrection.unexplainedShift` に診断として残し、合成には使わない。当てはめが退化する判定は `Σ|q−q̄|² > 0`（使えるタイルが 3 つ以上・2 行以上の条件は従来どおり）。補正の中心 P は `FixedScaleCenter` の 1 か所で決めている（B の画像の中心を固定の写像で移した点。所有者の決定 2026-11-04、#396）。B の中心のまわりの純粋な拡大なら `d` はほぼ 0 になり、`d` が大きい時は B が動いた（揺れ、1 周期のずれ）か、倍率の中心が B の中心でない。推定器自身の相似の値は診断として報告に残すだけで、合成には使わない
- **使うタイル**: 推定器の合意に入っていて、かつ一致の位置が「H が置く位置」から推定器の探索半径以内のもの。繰り返し模様で 1 周期ずれて一致したタイルは、数 % の倍率では説明できない距離にあるので使わない。使えるタイルが 3 つ未満、または 2 行未満なら「推定できない」（`too-few-tiles-near-fixed-mapping`）
- **判定**: `|k×100 − 100|`（`StillScaleDifferencePercent`、#365 と同じ比べ方）が、固定の合成条件の `scaleAutoCorrectionMaxPercent` 以下なら補正する。**ちょうど上限は補正する**。上限を超えたら補正せず（k=1、上限で切った部分的な補正はしない）、報告と画面に「倍率の差が上限を超えた。ピントか高さを確かめてください」を残す。ゲートでの不合格は WP-04 でつなぐ（今回は報告と画面の案内まで）。推定できない時（推定器が決められない、タイルが足りない、当てはめが退化する）は補正せず、理由を報告に残す。補正すると継ぎ目が重なりの外に出る時も補正せず、`seam-outside-overlap` と残す
- **補正した時の範囲**: 拡大した B から覆える窓を計算し直す（`FixedCompositeScaledGeometry`）。窓の左端は固定の条件と同じなので、継ぎ目の列の意味は変わらない。出力の大きさは、k に応じて右端と上下が少し変わる
- 値の出どころ: 上限は固定の合成条件の記録が持つ値。コードには 1% も既定値も入れていない。この節の判定に承認された閾値は無い（上限は所有者の初期値で、実機で測った後に見直す前提）

### 倍率の上限は記録の値が正

倍率の上限は、方針ファイル（`wpd-merge-policy.json`）と固定の合成条件の記録の 2 か所にある。**合成で使うのは記録の値**（設置の時に写した値）で、撮影ごとに方針ファイルの値へ切り替えない。上限を変えたい時は、方針ファイルを直してから固定の合成条件を作り直す（既存の記録は上書きしないので、新しい記録として作る）。

方針ファイルとの照合は分類して報告に残すだけで、合成の結果は変わらない（`policyLimit.check`）。

| `check` | 意味 | 画面と報告 |
|---|---|---|
| `same` | 方針ファイルの値が記録と同じ | 注記なし |
| `differs` | 値が違う | 「方針ファイルの倍率の上限が固定の合成条件と違います。固定の合成条件を作り直してください」と、方針ファイルの値と記録の値を両方出す。合成は記録の値で行う |
| `policy-absent`／`policy-unreadable`／`policy-without-scale-limit` | 方針ファイルが無い・読めない・倍率の上限の欄が無い | 「方針ファイルの倍率の上限を確かめられないため、固定の合成条件の記録の値で判定しました」。合成は止めない |

WpdDualPreview は方針ファイルを起動時に一度読む（読めない内容なら起動しない、#365 から変わらない）ので、撮影時に出るのは `same`／`differs`／`policy-absent`／`policy-without-scale-limit` の 3 通りと考えてよい（`policy-unreadable` は報告の書式が表せる値として持つ）。

### 合成しない時

固定の合成条件が無い、壊れている、取り付けの向きや原寸の大きさが撮影と合わない、継ぎ目の列がその撮影の重なりの外にある、のどれかなら**合成しない**。この時も原画像 2 枚の保存、hash、180 秒の期限は今までどおりで、合成のJPEGと報告（`uncalibrated-review.*`）は作らない。理由は、画面（撮影の状態欄）、ログ（`pair_composite_skipped`）、撮影の記録（`OriginalsSavedCompositeSkipped` と理由の符号）に出す。

| 理由の符号 | 画面の文 |
|---|---|
| `condition-absent` | 固定の合成条件がありません。設置の時に作ってください |
| `condition-invalid` | 固定の合成条件を読めません（内容が正しくありません）。設置の時に作り直してください |
| `orientation-differs` | 固定の合成条件の取り付けの向きが、この撮影と合いません |
| `size-differs` | 固定の合成条件の画像の大きさが、この撮影と合いません |
| `seam-outside-overlap` | 固定の合成条件の継ぎ目の列が、この撮影の重なりの外にあります |

壊れた条件は例外で撮影を止めず、合成しない側に倒す（原画像は保存済み）。

### 報告 `a0.uncalibrated-still-review.v6`

v1〜v5 の reader と書き出しのバイト列は変えていない。`LoadSavedStillReview` は v6 も読む。v6 の形は固定で、`blend` は必須。

- 共通の欄: `schema`、`pairId`、`state`、品質の三つの false、`automaticRetryCount`、`inputs`、`previewGeometry`、`mountOrientation`（`rotated-180` の時だけ）、`sourceDimensions`、`output`
- `translation`・`adjustment`（`rotationDegrees`・`scale`）: **固定の写像**。`geometryBasis` は `fixed-composite`
- `crop`: 実際に描いた窓（倍率を当てた時は計算し直した値）
- `fixedComposite.condition.sha256`: 使った条件ファイルのバイト列の SHA-256
- `fixedComposite.seam`: `column`（crop 後の出力画素）、`origin`（`band-center-provisional`／`operator`）
- `fixedComposite.scaleCorrection`: `status`（`applied`／`exceeded`／`not-estimated`／`seam-outside-overlap`）、`reason`、`limitPercent`、`estimatedScale`、`differencePercent`、`appliedScale`、`center`（補正の中心 P: B の画像の中心を固定の写像で移した点、A の画素）、`usedTiles`、`residualPixels`、`unexplainedShift`、`notice`（`exceeded` などの案内文。`applied` は空）
- `fixedComposite.policyLimit`: `check`、`policyPercent`、`conditionPercent`、`notice`
- `fixedComposite.diagnostic`: #365 の推定（`status`、`reason`、`initialPosition`＝`fixed-mapping`／`still-wide-search`、`tiles`、`similarity`、`residualPixels`）と、固定の写像からの動き `deltaFromFixed`（平行移動 x・y、回転、倍率の比）。**合成の幾何には使っていない**
- `blend`: `method` は `fixed-seam`。`widthPixels`、`edgeMarginPixels`、`differenceMean`、`differenceMaximum`、`brightness`（`ratioMinimum`・`ratioMaximum`・`saturationLimitedPixels` ほか）。継ぎ目の列は `fixedComposite.seam` に一度だけ書く

reader は、導けるものを全部計算し直して照合する（`status` と `reason` と数値の整合、`difference` の再計算、中心の位置、窓の crop と出力の大きさ、継ぎ目の列が帯の中、`band-center-provisional` なら帯の中央、`notice` の文、`deltaFromFixed`）。食い違う報告、知らない欄、余分な欄は拒否する。

#368 の道筋を選ぶ seam-cut を通した診断は、報告に入れていない。撮影のdeadline（180秒）の中で、推定と合成に加えてもう一度、重なりの全行で道筋を探す描画を走らせることになり、実機の撮影サイズで測れていないため。同じ診断は、保存した報告から `A0CameraStitcher.StillReview --report <報告> --blend-compare <出力の接頭辞>`（期限なし、ファイルだけ）で得られる。v6 の報告にも使え、固定の写像と倍率の補正を当てた後の幾何で比べる。

### 固定の合成条件を作る入口（開発用）

```
A0CameraStitcher.StillReview --make-fixed-composite-condition <保存済みの報告> --settings-folder <フォルダ>
```

- 保存済みの報告（`uncalibrated-review.json`）を明示して、設置の時に一度、人が実行する。自動では作らない
- フォルダ内の `wpd-merge-policy.json` の `scaleAutoCorrectionMaxPercent` を記録に写す。方針ファイルが無い、読めない、その欄が無い時は作らず、理由を出す（コードの既定値は無い）
- `wpd-fixed-composite-condition.json` が既にあれば作らない（#399 の書き込みのとおり上書きしない）。固定の合成条件で作った報告からは作れない（設置の時の報告を指定する）
- 実装は `MakeFixedCompositeConditionFile`（`fixed_composite_tool.hpp`）。保存場所は引数で明示し、既定のフォルダには触れない

### 表示

- WpdDualPreview: 撮影の状態欄に、継ぎ目の列と出どころ、倍率の補正、方針ファイルとの照合、注記を 1 行で出す。撮影結果の画像（表示用の縮小コピー。保存したJPEGには描かない）には、継ぎ目の列に桃色の縦線を重ねる
- StillReview: 倍率の補正を当てた報告では、入力欄と「調整値での残差」は固定の写像で計算されるため、状態欄とパネルに「倍率の補正 ×k は入力欄に含まれません」と出す。横のパネルに、条件の SHA-256、継ぎ目の列と出どころ、倍率の補正、方針ファイルとの照合、診断（固定の位置からの動き）を出す。「継ぎ目を表示」で、保存JPEGに継ぎ目の縦線を桃色で重ねる（v6 は `blend` が固定の継ぎ目として読まれるので、既存の表示がそのまま使える）。表示の入切は既存のボタン
- StillReview の手動の再Merge（#336・#338）は、保存済みの組を調べる道具として残す。v6 の報告を親にして再Mergeすると、固定の写像（倍率の補正なし）を初期値にした手動の改訂（v2／v3）が親を残した別保存になる

### 試験

- `m2_fixed_scale_correction_contracts`（`tests/fixed_scale_correction_tests.cpp`）: 倍率を当てた写像の性質（回転が同じ、拡大が k 倍、P が動かない、継ぎ目の線上の点が縦線のまま）、厳密なモデルでの判定（ちょうど上限は補正、上限をわずかに下げると不合格、0.78125% など 2 進で正確な値）、推定できない各場合（推定器が決められない、タイル不足、1 行だけ、1 周期ずれ、合意の外、中心にしか無い、反転）、方針ファイルの分類、生成した画像での推定（上限以内・以下側・ちょうど 1・上限超え）と、補正後に継ぎ目の列が動かず食い違いが縮むこと、内容の違う 2 組で中心と回転が同じこと
- `still_review_contracts`: v6 を実際に書いて読む往復、改ざんした報告の拒否、倍率の上限超えと案内文、方針ファイル 3 通り（同じ・違う・無い）、内容の違う組で写像と継ぎ目の列が同じ、条件の無い・壊れた・向きや大きさが違う・継ぎ目が重なりの外の各場合に合成せず出力フォルダも作らず原画像が残ること、他の指定との排他、条件を作る入口（方針ファイルの上限が写る、上書きしない、方針ファイルが無い／上限が無い時は作らない）、v6 を親にした手動の再Merge

### 未検証

- 実機の撮影サイズ（D810 の約 3600 万画素）での所要時間。推定と合成は #365・#368 と同じ量の処理だが、180 秒の期限内に収まるかは未測定
- 繰り返し模様での誤推定。探索半径を使った除外は 1 周期が半径より大きい時だけ効く。周期が半径以内の模様では、倍率が誤って推定されうる。推定の残差（`scaleCorrection.residualPixels`）を報告に残しているが、これで弾く閾値は決めていない（※要確認）
- 吊り下げのままの撮影で B が組ごとに動く場合は、固定の写像からのずれとして `deltaFromFixed` に出る。ゲート（#385）でどう扱うかは WP-04

## 継ぎ目を1本の道筋にした合成と、継ぎ目に沿った明るさ合わせ (#368)

> #396 で方針変更（ADR-0037 Accepted、[固定の合成の設計](design/fixed-composite.md)）。書き出す合成は、行ごとに曲がる道筋でなく縦一直線の継ぎ目（#398。列は固定の合成条件に保存した列を使い、報告に記録する。列の操作は #403）で行う。明るさの比の計算は同じものを使う。#400 で切り替え済み（v6 の報告）。この節の seam-cut は、StillReview の手動の再Merge と `--blend-compare` に残る。

#367 の段1。未校正Mergeの混ぜ方を、重なった帯の全域を半々に混ぜる線形featherから、継ぎ目で切り替える方式（`seam-cut`）に変える。幾何（平行移動、#365の相似）とcropは変えず、画素の混ぜ方と明るさだけが違う。線形featherは残し、報告の欄で区別する。レンズの歪み・傾きの校正（段2）、継ぎ目のそばの局所的な変形（段3）、品質の合否（段4）、ライブのC、製品経路の合成は対象外。

### 継ぎ目の道筋

`RenderPairSeamCut`（`a0_m2_seam_blend`、カメラ・ファイル・時計に依存しない）は、`RenderPair` と同じ入力（向きを当てたA/B、変換、crop）から、出力の各行に1列ずつの継ぎ目を求める。

- 帯: AとBの両方が写る出力画素。行ごとにその範囲を求め、左右の端から余裕（下の表）を取った内側だけを継ぎ目の候補にする
- 費用: 輝度 L（0.114B+0.587G+0.299R）を ln(1+L) にし、(1) AとBの対数輝度の差から、その場所の差の平均（64 px角のブロックの平均を双一次で補間）を引いた絶対値、(2) AとBの対数輝度の勾配の大きさの差の絶対値、の和。重みは1:1。対数にして局所の平均を引くのは、AとBの明るさの比があっても、紙の上の差が濃い線の上の差より大きく見えて継ぎ目が線に寄るのを防ぐため
- 道筋: 上の行から下の行へ、各行で左右±1 px まで動ける動的計画法で費用の合計が最小の道筋を1本選ぶ。同じ費用ならまっすぐ、左、右の順。最後の行で同点なら候補の中央に近い方、さらに同点なら左。乱数は使わず、同じ入力から同じ道筋を出す
- 位置がずれている所では、線や文字はAとBで別の場所にあるので費用が大きい。継ぎ目は余白を通り、線を横切る回数が少なくなる。帯を横切る線は必ずどこかで横切るので、そこには位置の残差の分の段違いが残る（二重写りにはならない）

### 合成

- 継ぎ目の左はAだけ、右はBだけを使う。継ぎ目を中心に混ぜる幅の中だけ、Bの重みを0から1へ直線で変える
- 帯の外（Aだけ・Bだけの所）は `RenderPair` と同じ画素になる（Bの明るさの補正を除く）

### 明るさ

- 各行で、継ぎ目を中心とする幅（半幅32 px）の窓のA/Bの輝度の和を求め、行方向に箱型の和（半径128行）を2回取ってから比 A/B を出す。比の和で取るので紙の明るい画素が効き、残差より広い窓なので同じ線がA・B両方の窓に入る
- 比はBに掛ける（Aが基準。#362・M2_AUTO_OVERLAP.md 11節の10）。継ぎ目で全量、そこから出力の右端へ向けて直線で1に戻す。継ぎ目から離れたBの中央を明るくしすぎず、白い紙の8 bitの飽和を継ぎ目の近くに限るため
- 3チャンネルに同じ倍率を掛けるので色の比は変えない（#362で色の比はほぼ同じと記録）。ある画素で倍率を掛けると255を超えるチャンネルがあれば、その画素だけ倍率を「最大のチャンネルが255になる値」（1未満にはしない）に下げる。1チャンネルだけを切り詰めて色が変わるのを避けるため。下げた画素の数を記録する
- 帯の中で比が変わる分（周辺減光）は、行ごとの比が継ぎ目の位置に追従する範囲で吸収する。全体に1つの値は掛けない

### 設計定数（承認値ではない）

コードの `kSeamBlendDesign` に置き、報告に毎回記録する。合否や信用の判定には使わない。読込側は記録として範囲だけを確かめる。

| 定数 | 値 | 理由 |
|---|---|---|
| 混ぜる幅 | 8 px | 道筋が1行に1 px動く段とJPEGの8×8ブロックの境目を目立たせない最小限の幅。位置の残差（#367で平均8〜16 px）より狭いので、残差があっても二重写りは幅の中に収まり、線は段違いとして出る。合成画像の2 pxがA0上で約0.2 mmの換算で、約1 mm弱 |
| 帯の端からの余裕 | 64 px | 帯の両端はどちらも画像の端で、双一次補間の端、レンズの歪み、周辺減光が最も大きい。明るさの窓と混ぜる幅が帯の外に出ないよう、窓の半幅の2倍にした。帯の幅（7360 px幅の撮影で数千 px）に比べて小さい |
| 明るさの窓の半幅 | 32 px | 残差より広いので、ずれていても同じ紙と線がAとBの窓に入る。継ぎ目から離れた所の比を混ぜない程度に狭い。費用の局所平均のブロック（64 px）にも使う |
| 行方向のなめらかさ | 半径128行の箱型を2回 | 周辺減光は数千行の幅で変わるので、線や文字の有無による行ごとのばらつきだけを消す |

### 報告 `blend`

読める版（v1〜v3・v5）のどれにも、`seam-cut` の時だけ `blend` を足す。欄の無い報告は線形featherで、従来と同じバイト列になる。schema名は進めていない（#361の `mountOrientation` と同じ扱い）。v5では `automaticAlignment` の後ろ、報告の末尾に置く。この欄を知らない旧版のreaderは未知欄として拒否するので、方式を取り違えない。

```json
"blend":{"method":"seam-cut","widthPixels":8,"edgeMarginPixels":64,
  "seam":{"startX":…,"steps":"0+-…","xMinimum":…,"xMaximum":…,"xMean":…,"differenceMean":…,"differenceMaximum":…},
  "brightness":{"windowHalfWidthPixels":32,"smoothingRows":128,"ratioMinimum":…,"ratioMaximum":…,"saturationLimitedPixels":…}}
```

- 座標は出力JPEGの画素。`steps` は2行目以降の各行の動き（`-`・`0`・`+`）で、長さは出力の高さ−1。道筋そのものを持つので、StillReviewは画像を作り直さずに継ぎ目を表示できる
- `differenceMean`・`differenceMaximum`: 各行の継ぎ目の画素での |A − 比×B| の輝度（8 bitの段）。品質の値ではない
- `ratioMinimum`・`ratioMaximum`: 継ぎ目で掛けた比の範囲
- 読込時は、`method` が `seam-cut` であること（`linear-feather` の明示は拒否。同じ状態を二通りのhashで表さない）、欄の過不足、`steps` の文字・長さ・画像の内側、`xMinimum`・`xMaximum`・`xMean` が道筋から計算し直した値と一致すること、設定値の範囲、比が正で最小≦最大、差が0以上で平均≦最大を確かめる。品質の三つのfalse、向き、v4の判定のやり直しは従来どおり
- 方式の記録は報告の欄だけで、出力JPEGの画素から方式を検証し直すことはしない

### 使う所

- （#400 まで）「両台撮影 → 仮Merge保存」は `seam-cut` で合成していた。#400 以降は固定の継ぎ目（v6）で、`seam-cut` は StillReview の手動の再Merge と `--blend-compare` に残る。ログに `pair_review_blend`（継ぎ目のxの範囲、比の範囲、下げた画素数、時間ms、`quality_accepted=0`）を残す
- StillReviewの再Mergeは「合成: 継ぎ目」「合成: 線形」を切り替えて選ぶ。初期値は開いた報告の方式。切り替えても入力欄の幾何は変わらないので、方式だけを変えて再Mergeした子は親と同じ幾何になる。「保存条件を読込」は条件の方式も読み込む。作業ファイル `a0.still-review-session.v1` の形式は変えず、方式は保存しない
- StillReviewの「継ぎ目を表示」は、保存JPEGの表示に継ぎ目を桃色の線で重ねる（既定は表示しない）。調整プレビュー（半透明・差分・Aのみ・Bのみ）には重ねない。線形featherの報告では線は無い。「継ぎ目へ」は `seam-cut` の報告では中央の行の継ぎ目を表示する。右欄の先頭に方式・継ぎ目のxの範囲・混ぜる幅・比の範囲・次の再Mergeの方式を出す
- 開発用の比較: `A0CameraStitcher.StillReview --report <報告> --blend-compare <新しい出力の接頭辞>` は、報告と同じ幾何で線形featherと `seam-cut` を作り、`<接頭辞>-feather.jpg`・`-seam.jpg` と、中央の行の継ぎ目を中心にした原寸1600×1000の切り出し `-feather-crop.jpg`・`-seam-crop.jpg` を新しいファイルとして書く（既存は上書きせず失敗する）。継ぎ目のxの範囲、比の範囲、時間、継ぎ目のそばの位置のずれの目安（下記）を1行に出す。線形featherの出力が保存JPEGと同じhashになるかも出す
- 位置のずれの目安（`ProbeSeamDisplacement`、診断のみ）: 出力の高さを24等分した行ごとに、継ぎ目を中心とするAの128 px角の勾配の強さを、配置したBの中で±32 pxの範囲で探す。最良が唯一で探索の端に無く、Bで見つけた所からAを探し戻して元の位置に戻る（往復照合、数値の閾値なし）ものだけを数える。継ぎ目は余白を通るので、模様の少ない所では数えられないことが多い。合否には使わない

### 時間と確認

- 7360×4912の撮影2枚で、Releaseの合成は線形featherの約1.5〜2倍、10秒前後。#365の推定（数秒）と復号・保存を足しても両台撮影の180秒の期限に収まる。合成の後にも期限を確かめる（従来どおり）
- `m2_seam_blend_contracts`: 道筋の符号化と復元・範囲外と不正な文字の拒否、既知のずれを入れた縦線の図で継ぎ目が曲がった空白の通り道を通ること、図面風の人工画像で既知のずれ（4, 2 px）を入れた時に継ぎ目がAとBの片方にだけ線のある画素を横切る数が、帯の中央の直線の半分以下で、同じ制約の最小値に近いこと、端の余裕、同じ入力で同じ出力、行方向に変わるゲインを入れた時に継ぎ目の両側の段差が消え比がゲインに追従すること、色の比と飽和、右端で比が1に戻ること、1°の回転と上下のずれ、位置の合ったペアで比が1・帯の外が `RenderPair` と同じ画素、位置のずれの目安が既知のずれを返すこと、上下配置・重なり無し・不正な設定と画素数の拒否
- `still_review_contracts`: 人工JPEGで `seam-cut` の報告の書込と再読、幾何と判定がfeatherの報告と同じこと、同じ入力で同じJPEGと報告のバイト列、featherの報告に `blend` が無いこと、手動の再Mergeでの方式の変更（親は不変）、`rotated-180`、未知の方式の拒否、書き換えた `blend`（`linear-feather` の明示、未知欄、`steps` の長さ・文字、`xMinimum`・`xMean`、負の比、幅0、品質のtrue）の拒否、比較の出力と上書きの拒否、原画像の不変
- `StillReview --smoke` は再Mergeを `seam-cut` で行い、保存JPEGに継ぎ目の線が実際に描かれたことをGDIの画素で確かめる
- 入力欄の初期値（#382）: `still_review_contracts` は人工JPEGの `rotation-exceeded`・`scale-exceeded`・`no-policy`・`corrected`・推定なしの報告で、入力欄の初期値が保存されている幾何、推定値が相似の値（描けない値と推定なしは無し）になること、保存されている幾何で方式だけ変えた子が親と同じ幾何、推定値で作った子が推定値を持つことを確かめる。`StillReview --smoke` は既存の段の前に、開いた直後の入力欄が保存されている幾何であること、方式だけを切り替えた再Mergeの子が親と同じ幾何になること、作業の読込で親に戻ってから「推定値を入力欄へ」を押して再Mergeした子に推定値が手動として入ること（推定値の無い報告ではボタンの拒否）を確かめる
- 吊り下げリグで撮った保存ペア3組（平行移動だけ2組、相似の補正つき1組。`rotated-180`）を作り直して比べると、線形featherで帯の全体に出ていた二重写りが消え、継ぎ目の両側の明るさの段は目で分からなかった。継ぎ目を横切る線には位置の残差の分の段違いが残る（段2で扱う）。実画像と細かい値は公開しない

## B を A の色に合わせる (#415、親 #396・#417)

固定の継ぎ目の合成（`RenderPairFixedSeam`・`RenderMappedFixedSeam`・`RenderDocumentFixedSeam`）は、明るさの比 1 つ（輝度）を B に掛けるだけだった。A の WB が手動、B がオートだと、継ぎ目の左右で紙の色が違って見える（実機で比 1.28〜1.52、A が黄色っぽく B が青っぽい灰色）。所有者の決定（#415）は「左右の色の違いは NG、A を基準に B を合わせる」。`ColorMatch`（`experimental/seam_blend.hpp`）の既定は、B にチャンネルごと（B・G・R）の比を 2 段で掛ける形になった。

- 大域の比 G: A を基準に、重なりの帯の**紙の画素だけ**で A/B をチャンネルごとに測り、B の全体に定数で掛ける。右端へ 1 に戻さない（戻すと B の右半分が B 自身の色に戻り、ページの半分が違う色に見えるため）
- 局所の比 L(y): 継ぎ目の窓（半幅 `brightness_half_width_pixels`）で、紙の画素の A と、G を掛けた後の B の和の比を行ごとにチャンネルごとに求め、行方向に #368 と同じ箱を 2 回かけてならす。継ぎ目で全量、右端へ向けて 1 に戻す（#368 の当て方）。G を掛けた後の残りだけを直す
- 継ぎ目での B の比は G×L(y)。`SeamBlendResult::row_gain` に行ごと・チャンネルごとに残す。`row_ratio` と `ratio_minimum/maximum` は、この比を B の紙の輝度で重みづけた輝度の比（従来の欄と同じ意味）
- 紙の画素（`kPaperSelectionDesign`、設計定数で承認値ではない）: 両方のカメラで、(1) 暗くない: 輝度がそのカメラの帯の 0.9 分位の 0.4 倍以上（線・文字・影は下回る。面の色は問わない。2 台の応答が線形に近い範囲では、チャンネルごとの比は面の色によらないため）、(2) 平ら: 対数輝度の勾配が帯の勾配の中央値以下（線の縁・アンチエイリアス・位置がずれた線は外れる）、(3) 白飛びなし: どのチャンネルも 254.5 未満、(4) 一致: チャンネルごとの A/B が、(1)〜(3) を満たす画素の中央値の 1/1.25〜1.25 倍以内（片方のカメラだけに写る物、貼り紙・手・反射は外れる）。閾値は帯のデータから取る（分位と中央値）。画素値の固定の閾値は置かない。分位と中央値は、約 2^20 セルの固定の刻みの標本から取り、全画面でも作業用のメモリを抑える
- 紙の画素が帯の両カメラに写るセルの 1/64 に満たない、または白飛びで測れない時は、G を測らない。**その描画は従来の輝度の比で描く**（`kColorMatchLuminanceRatio` を渡した時と、画素・`row_ratio`・差と比の欄がバイト一致。色のゲインは掛けず、`row_gain` は空）。報告には `globalMeasured:false` と `fallback:"luminance-ratio"` を書き、StillReview の画面は「測れませんでした…色は合わせず、明るさの比だけで合わせています」と出す。比を何も掛けない形（B が自分の明るさと色のまま出る）にしなかったのは、A のチャンネルが 255 に張り付いた組で、従来の輝度の比より A との差が大きくなるため（#415 の統合前レビューの指摘）。ライブの C は毎 frame 測るので、測れる frame と測れない frame が混じっても、測れない frame は従来の輝度の比で描かれる。黙って捨てない
- 比の上限（#396 の B5）: 値は所有者の決定待ちで、コードに既定値を置かない（ADR-0034）。`ColorMatch::gain_limit`（`std::optional<double>`）が受け口で、渡した値 m に対して継ぎ目での B の比 G×L を [1/m, m] に収める（G を収め、L は G を掛けた積が収まる範囲に収める）。**渡さない時は上限なし**で、測った比をそのまま当てる。これは従来の輝度の比にも上限がなかったのと同じで、新しい種類の危険を足さない。「上限がなければ記録だけ」にしなかったのは、所有者の要件が「色の違いは NG」で、当てない形では効果が出ないため。測れずに輝度の比で描いた時（上の `fallback`）は、この上限は今は掛からない。報告の `gainLimit` には渡した値が残る（`m2_seam_color_match_contracts` が固定している）。その時にも掛けるかは、上限の値を決める時（#396 の B5）に決める。上限を渡す経路（StillReview の要求・ライブ C の計画）はまだ無く、値が決まった時に `ColorMatch` をそこから渡す（※スコープ外）
- B の白飛び: B の画素にゲインを掛けるといずれかのチャンネルが 255 を超える時は、3 チャンネルのゲインをまとめて下げる（255/最大）。色相は A に合わせたまま、明るさだけが下がる。#368 の 1 チャンネル版（ゲインを 1 へ向けて下げる）の一般化で、一様なゲインでは同じ値になる。数は `saturation_limited_pixels` に数える
- `kColorMatchLuminanceRatio` を渡すと従来の輝度の比（#398・#405 W2 のバイト列のまま）。`RenderPairSeamCut`（道筋を探す #368）は常に従来の輝度の比
- A と B が同じ画像の整数ずれの組（色の偏りが無い）では、G と L がちょうど 1 になり、出力は従来と同じバイト列、差は 0
- 報告: 固定の継ぎ目の `blend` オブジェクト（v6・v7）に、任意の `colorMatch` オブジェクトを足した（`mode`、`gainLimit`（なしは null）、`globalMeasured`、`fallback`（輝度の比で描いた時は `"luminance-ratio"`、色を合わせた時は null）、`paperCells`、`coveredCells`、`measuredGainBgr`、`globalGainBgr`、`globalLimited`、`localMinimumBgr`、`localMaximumBgr`、`localLimitedRows`）。**版は上げない**。欄は任意で、無い報告は従来の輝度の比として読む（`blend` が無い報告が線形 feather として読まれるのと同じ作り方）ので、#415 より前の報告はそのまま読め、ハッシュも変わらない。#415 以後に書いた報告を古い読み手が読むと未知の欄で拒否される（黙って読み違えない側）。読み手は、書き手が出せない値（`fallback` と `globalMeasured` が食い違う、`fallback` があるのに比・範囲が 1 でない・制限された行がある、`globalMeasured` が真なのに `paperCells` が測る条件（`coveredCells` の 1/64、最低 1）に満たない、上限なしで `globalLimited` が真・`globalGainBgr` が `measuredGainBgr` と違う・`localLimitedRows` が非ゼロ、上限を超える比、`paperCells` が `coveredCells` より多い、など）を拒否する。#417 の P2 で報告 v8 を作る時は、この欄をそのまま持ち込める
- ライブの C: 同じ関数を縮小画面で通す（`RenderFixedPreview`）。比は毎 frame 測る。分位と中央値は割合なので縮尺によらない。従来の輝度の比より 1 frame が重くなる。1 frame の時間は `fixed_composite_preview_v2_tests --measure` に出る（測った値はこの文書に書かない）
- 試験: `m2_seam_color_match_contracts`（人工のページを A は黄色寄り・B は青寄りの 2 台で見た組）。継ぎ目をまたぐ紙の色の段、B の右半分の色、線・文字が多く B の位置が 3 列ずれた帯、片方だけに写る貼り紙、色の偏りが無い組、上限、白飛び、測れない帯（従来の輝度の比とバイト一致で描かれ、報告に `fallback` が残ること。`still_review_contracts` は報告の往復と、書き手が出せない組の拒否）。固定の SHA-256 の試験（`m2_seam_blend_contracts`）は従来の輝度の比を明示して呼び、値は変わらない

## 縦一直線の継ぎ目の合成関数 (#398、親 #396)

`RenderPairFixedSeam`（`a0_m2_seam_blend`、カメラ・ファイル・時計に依存しない）は、#368 と同じ混ぜ方・明るさ合わせで、道筋を探さずに、呼び出し側が渡した出力の列を全行の継ぎ目にして合成する。**この節の時点では JPEG と C の経路は切り替えていなかった**（JPEG は #400、C は #401 で、それぞれの節に書いた）。この関数は新しい入口を足しただけで、`RenderPairSeamCut` と既存の経路の出力は変わらない。

- 入力: 向きを当てたA/B、`PairRenderParameters`（写像とcrop）、継ぎ目の列（crop後の出力画素）、`SeamBlendSettings`。列は呼び出し側が渡す（#399 の設置ごとの固定の合成条件の列。人が C の画面で変える #403）。関数は列を動かさないので、同じ列を渡せば画像の内容が変わっても継ぎ目はその列のまま
- 合成: `RenderPairSeamCut` と同じ内部処理を共有する。継ぎ目の左はA、右はB、混ぜる幅の中だけ線形。明るさは継ぎ目の周りの窓でAとBの比を行ごとに求め、行方向にならしてBに掛け、右端へ向けて1へ戻す。`RenderPairSeamCut` は処理の前半（帯の測定と道筋の探索）だけが違い、後半（明るさの測定と混ぜ）は同じ関数を通る。分割の前後で出力が同じことは、固定した6通りの入力のハッシュ（画像・継ぎ目・行ごとの比）で確かめる
- 失敗: 混ぜ幅の重みが0と1の間になる列（継ぎ目の列±(ceil(幅/2)−1)）が、どこかの行でAとBの両方に写らない、または帯の外に出る時は `std::invalid_argument` で合成しない。`edge_margin_pixels` はこの関数では使わない（値は報告にそのまま写す）。余裕は道筋の探索を帯の縁から離すための値で、渡された列は重なりそのものに対して確かめるため。縁からの余裕を見たい場合は、列を決める側（#399・#403）が決める
- `CanRenderFixedSeam`: 同じ入力で、その列なら合成できるかを、画像を作らずに返す（帯の標本化だけ）。#403 のドラッグできる範囲の計算など、列を決める側が先に確かめるために使える。レイアウト・バッファ・設定の不正は例外のまま
- 報告の欄: `SeamBlendRecord::fixed_seam`（この関数だけが真）。`seam_x` は全行が同じ列。報告の書式は #400 で決めた（v6、`method` は `fixed-seam`）
- 縮尺: `ScaleFixedSeamCondition` は、撮影画像の画素で表した条件（写像・crop・継ぎ目の列）を、ライブビューの大きさへ縮める。写像は S·H·S⁻¹（S は幅・高さの比）で、Bの置き場所は縮尺の比のまま厳密に対応する。cropの端と継ぎ目は全体の座標で縮尺の比を掛けて整数画素に丸める。継ぎ目は縮めた画素の0.5以内、cropの端は内側へ丸め、キャンバスの端で止めるので、動く量は縮めた画素の2未満で、縮めた撮影窓の外へは出ない。ライブビューが撮影と同じ視野を縮めたものという対応は正規化座標の仮定で、光学的には未検証（#334）。C側の使い方は #401 で決める
- 試験（`m2_seam_blend_contracts`）: 平らな合成画像で左はAだけ・右はBだけ・混ぜ幅の中だけ混ざる、模様をずらしても同じ列のまま・Bの置き場所が変わらない、B全体を0.8倍にした登録済みの図で比が窓の和の比（行方向に2回ならす）に一致し継ぎ目の段が消える、同じ入力で同じバイト列、重なりの端が行ごとに動く回転ペアで重なりから外れる列と混ぜ幅の半分がはみ出す列が失敗、`CanRenderFixedSeam` が合成の成否と一致、探索の結果が真っすぐな時にその列を渡すと `RenderPairSeamCut` と同じ出力、縮めた条件の写像・継ぎ目・窓が縮尺の比で対応

## 写像の対で動く固定の継ぎ目の合成 (#405 W2)

縦一直線の継ぎ目の合成（#398）を、B を A に重ねる相似（3×3）だけでなく、出力の画素から A・B それぞれの生画素への写像の対 `render::OutputToCamera` で動くように一般化した（設計は [レンズの歪みを含む固定の合成条件 v2](design/fixed-composite-lens.md) の 4 節）。**この節の時点では JPEG と C の経路は v2 に切り替えていなかった**（その後 W4 と W5 で切り替えた）。v1 の条件では今までどおり `RenderPairFixedSeam`（相似）で描く。切り替えは同設計の W4（JPEG）と W5（C）で、条件の v2 の記録は W1、倍率の推定と補正は W3（「倍率の撮影ごとの推定と補正」の節）。

- 入口（`a0_m2_seam_blend`、`experimental/seam_blend.hpp`）: `RenderMappedFixedSeam` / `CanRenderMappedFixedSeam` / `MappedFixedSeamBand` は `MappedFixedSeamInput`（出力の大きさと A・B の写像）を受ける。`PairMappedFixedSeamInput` は v1 の `PairRenderParameters` を、`DocumentMappedFixedSeamInput` は #374 の文書の面→各カメラの生画素（内部パラメータ・歪みの係数・文書→画像の射影、`render::DocumentOutputToCamera`）を、それぞれ写像の対にする。後者を直接描く `RenderDocumentFixedSeam` / `CanRenderDocumentFixedSeam` もある。継ぎ目の列は出力ラスタの列
- 混ぜ方は #398 と同じ内部処理を共有する（帯の標本化、#368 と同じ明るさの比、継ぎ目に沿った合成）。標本化は生画素に 1 回だけ（bilinear）で、中間の画像は作らない。ゲートの `SeamGateGeometry` も同じ形の写像の対を持つので、合成に使った対をそのままゲートに渡せる
- v1 の出力は変えない。`RenderPairSeamCut` と `RenderPairFixedSeam` は写像を型で持ち、呼び出しの重さと計算の順は一般化の前と同じ。一般化の前に、画像・報告の全欄・行ごとの比を SHA-256 で固定した 18 通りの入力（平らな図・図面風・ノイズ・回転と倍率つき・飽和・重なりの縁・縮めた条件）が、一般化の後も同じ値になる（`m2_seam_blend_contracts`、Debug と Release で同じ値）
- 失敗（`std::invalid_argument`）: 継ぎ目の列と混ぜ幅の半分が、どこかの行で A と B の両方に写らない。重なりが 1 続きでない行。写像が無い・非有限の位置を返す・A も B も写らない出力画素。文書の入口は、上下配置、bilinear 以外の補間、射影の分母が出力ラスタの全域で正でないカメラも拒否する
- 重なりの求め方: 行ごとに、粗い走査（8 列おき、見つからない行は全列）で最初の両方が写る列を探し、その列から両端へ歩く。ゲートの `OverlapBand` と同じ考え方だが、コードは共有していない（共有するかは W3 以降）
- 試験（`m2_seam_blend_mapped_contracts`、人工の画像と人工の歪みだけ）: v1 の写像を写像の対にしたものが `RenderPairFixedSeam` とバイト列・報告・行ごとの比まで一致、歪み 0 の文書の写像が相似と同じ配置になる、歪みの違う 2 台のカメラが見た紙で、真のレンズの写像は継ぎ目に沿った A/B の位置の差がほぼ 0、相似は上下の端で 1 px を超えて残る、係数に誤差のある推定でも相似より端で小さい、縮めた出力（ライブビューの形）が原寸の出力を縮めたものと継ぎ目の近くで一致し 1 画素のずれは見分けられる、決定的、上の失敗。ライブビューと撮影画像の対応 `S` は試験の中の仮置きで、C の経路での確かめは W5

## 継ぎ目の上・中・下を原寸で並べる (#418 段 0)

継ぎ目合わせ（#413・#417）の確認用に、保存した合成JPEGの継ぎ目の上・中・下を、1 画素＝画面の 1 画素で同時に並べる。#418（撮影後の確認画面）の段 0 で、開発用の StillReview だけに足した。本番の `src/m3`、合成・ゲート・推定の計算、報告の書式、色合わせ、WpdDualPreview は変えていない。カメラは触らない。

### 画面の入口

- ボタン「継ぎ目の上・中・下」（ボタン群の下、画像の表示領域の上の右端。要約・説明の行より下で、対応点の説明の行の右）。押すと表示領域が 3 つに分かれ、左から上・中・下の切り出しを原寸で出す。もう一度押す（ボタンは「全体表示に戻る」）と、これまでの全体・100%・200% の表示に戻る。キーの割り当ては、StillReview に既存のキー操作が無いので足していない
- 各切り出しの上に、その行の範囲と中央の列を出す。中央の列は報告に記録された継ぎ目の列（v6・v7・v8・v9 は固定の列、`seam-cut` は切り出しの中央の行での列）
- 切り出しは保存JPEGから切る。半透明・差分・A のみ・B のみの調整プレビューは切らない。切り出しの大きさは表示領域に合わせて変わるが、拡大も縮小もしない。幅は継ぎ目の列が真ん中になる奇数で、画像の端の近くでは左右同じ画素数だけ狭くする。高さは、有効な行の範囲より高くならない
- 継ぎ目の線は既存のボタン「継ぎ目を表示」「継ぎ目を隠す」に従う（既定は隠す）。入れると桃色の 1 画素の線が各切り出しの継ぎ目の列に重なる。線は表示だけで、JPEG にも切り出しの画素にも書かない
- 切り出し中はドラッグでの移動を受け付けない。対応点の指定中は切り替えられない。再Merge・作業保存の最中も切り替えられる（表示だけなので）
- 切り出し中にほかの操作（全体表示・100%・200%・継ぎ目へ、半透明・差分・A のみ・B のみ、B の移動・回転・倍率、対応点の追加・取消・候補、再Merge、作業の保存・読込など）を押すと、まず全体表示に戻してからその操作を行う。切り出しの上に全体表示の操作が隠れて効く状態を作らないため。「継ぎ目を表示」「継ぎ目を隠す」「合成: 線形／継ぎ目」と、このボタン自身は切り出しのまま効く。なお、切り出し中に対応点の指定が始まっていても（コードの上では起きない）、クリックでは点を記録しない
- 継ぎ目の列が報告に無い保存結果（線形 feather）では、理由を状態行に出して切り替えない

### 写像が固定の報告（v7・v8・v9）を窓で開く

StillReview の窓は、写像が固定の報告（v7、v8、v9。画素の位置は校正の profile の写像で決まり、手で合わせる物が無い）を、見るだけの画面として開く。v8 と v9 は同じ読み手の道（`fixed_composite_registration`）に入る。v9 は #437 段 2 の撮影が書く版で、手で直した位置（段 `confirmed`）の撮影も、位置を渡されない撮影（今までの段）も、この道で開く。見せる物は保存したJPEGそのもので、画面のために合成を描き直さない。合成の計算、報告の書式、保存するJPEGは変えていない。

- 判定は `UsesFixedMapping(record)` の 1 か所（`fixed_composite_lens` か `fixed_composite_registration` を持つ報告）。v7 だけの文や値（倍率の補正、A/B を回して合成、`FixedCompositeLensLine`・`FixedCompositeLensDetails`）は v7 の報告にだけ当てる。v8 と v9 に当てない
- 原画像 2 枚は復号しない（保存したJPEGだけを復号する）。実寸の出力では約 217 MB の確保が要らなくなる。smoke の出力 `original_decodes` が復号した原画像の数（手で合わせる報告は 2、写像が固定の報告は 0）
- 手で合わせる道具は使えない。「全体表示・100%・200%・継ぎ目へ」「継ぎ目を表示」「継ぎ目の上・中・下」以外のボタン（B の移動・回転・倍率、調整値を戻す、再Merge・条件保存、保存JPEG・半透明・差分・A のみ・B のみ、保存条件を読込、対応点、作業の保存・読込、合成の切り替え、推定値）と 4 つの入力欄は無効にし、命令が届いても断る（例外にして何も始めない。再Merge は新しい `revision-*` を作らない）。作業の復元（`--session`）も断る
- v8 と v9 の窓の文は、報告の値から、開発用プレビューが撮影の後に出す文を作る関数（`DescribeRegistrationReview`）で作る。右の欄に位置合わせの段とその理由、B の姿勢と紙面、継ぎ目のズレの状態と最大、位置合わせの確認と警告の件数、警告の全件。状態行に段とゲートの文。要約の行は「保存JPEG（校正の写像）」、大きさ、段（G1〜G4、v9 では「確定した位置」も）。取付が 180° の時は「取付: 180°回転」（v8 と v9 は原画像を保存の向きのまま使い、向きは profile の写像が持つので、v7 の「A/Bを回して表示・合成」とは言わない）。ゲートと位置の出どころの文を窓の側で作り直さない
- v9 で、撮影が位置を渡された報告（`confirmedPosition`・`confirmedPositionCheck` がある）は、右の欄の状態の文のうち 2 行目（段の文の次）に位置の文（`ConfirmedPositionText`。例「手で直した位置で JPEG を作りました（撮った写真から測った位置とは、継ぎ目で最大 3.5 px、約 0.35 mm 違います）」。数字は `tests/fixed_composite_registration_text_tests.cpp` の文の試験が使う値）が出る。手で直した位置を JPEG が使った時（段 `confirmed`）は、状態の文を全部出した後に、手で直した量の文（`LiveHandSumText`。ライブの状態の行と同じ関数。例「手で直しました（Bの絵の動きの合計: 左右 右へ 12 px・上下 上へ 4 px・回り 時計回りに 0.05°。px は撮影の JPEG の画素です）。」）が 1 行出る。その後に空行と警告が続く。位置が条件の位置のままの撮影や、位置を使わなかった撮影は、手で直した量を出さない（位置の文は、位置を使わなかった理由を言う時に出る）。どちらの文も報告の値から作る
- 継ぎ目の上・中・下は、v8・v9 でも同じ関数（`ExtractSeamCrops`）で、保存JPEGを読み直した画素から切る。中央の列は報告の `fixedCompositeRegistration.seam.column`、行は今は合成の全行（ゲートが測れない行を除く扱いは別の段）

### 確認（v8・v9）

`seam_crops_contracts` は、fixtures の rig-profile-v2 を第 2 引数に受け、実際の書き手（`WriteUncalibratedStillReview`、`tests/registered_review_fixture.hpp`）で報告を作る。書き手が書くのは v9。通常の取付と 180° の取付のそれぞれで、次の 3 つを開く。

- v9・位置を渡さない撮影（段は今までの G1〜G4。`confirmedPosition` は null）
- v9・手で直した位置の撮影（段 `confirmed`。位置を渡した撮影で、保存JPEGは位置なしの撮影と違う画素）
- v8 の形（上の位置なしの報告から、スキーマの文字列と 2 つの null の欄だけを戻した物。#437 段 2 より前に撮った報告）

以下は 3 つのどれにも当てる（1 バイトの試験だけは別で、その項に書く）。

- `--export-seam-crops` の PNG の 3 枚の全画素が、試験の側で復号した保存JPEG（WIC を直接使う）の同じ座標の画素と一致する。中心の列が報告の `seam.column`、行は先頭・中央・末尾。1 画素左右にずらす・1 行下げると一致しない。窓が切り出す元の画素（読み手の復号）も、試験の側の復号と同じ
- `--report <報告> --seam-crops-smoke` と `--smoke` が、窓を開く（`review_loaded=1 ui_window_visible=1`、`invalid review similarity` を出さない）。窓の smoke の出力で、原画像を復号しない（`original_decodes=0`）、手の道具は全部無効で全部断られる（`manual_tools_enabled=0`、`manual_tools_refused` が `manual_tools` と同じ数）、v7 の文が出ない・ゲートの文が出る
- 窓が持つ絵と描いた絵を、窓の外の復号と比べる。窓の smoke の `fixed_mapping_window=1 …` の行に、窓が持つ絵の `image_width`・`image_height`・`image_sha256`（`current.image` の SHA-256）が出る。`--seam-crops-smoke` は最後に切り出し 3 枚の行（`seam_crop index=… left top width height seam_column drawn_sha256 crop_sha256`）を出す。`drawn_sha256` は、切り出しを描いた後の裏の描画先から全画素を読み戻した（GDI の `GetDIBits`。描画の変換で色が変わる所があれば一致しない）画素の SHA-256、`crop_sha256` は描く前の切り出しの画素のもの。試験は、WIC で直接復号した保存JPEGの SHA-256 と、同じ位置（`left`・`top`・`width`・`height`）の切り出しの SHA-256 を自分で取って、どちらも一致する事を見る。位置は、中央の列が報告の `seam.column`、幅は中央から左右に等しい、行は先頭・中央・末尾（`DecideSeamCropRows`）である事も見る。以前の「切り出しの 3 画素を画面から読み戻す」検査（`crop_pixel_failures`）は窓の内部の確認として残り、保証の根拠にはしない
- 窓の右の欄の文は、欄が実際に出した行を `panel_line=` として UTF-8 のまま出力し、試験が記録から作った文と比べる。状態の文は `DescribeRegistrationReview` が作る文と同じ並び、手で直した位置の撮影では、続けて `LiveHandSumText(記録の manual_entered)` の 1 行、位置の文は `ConfirmedPositionText(記録)` が 1 行だけ、空行の後に警告が同じ並び。位置を渡さない撮影と v8 の形には、位置の文も手で直した量の文も無い。窓が自分で数える欄（`status_lines_shown`・`confirmed_position_text_shown`・`hand_sum_shown`）は残るが、保証の根拠にはしない
- 窓を開く前後（`--export-seam-crops`、`--seam-crops-smoke`、`--smoke` を走らせた後）で、報告・保存JPEG・原画像・設定フォルダ（rig profile の写しを含む）・fixtures のファイルの SHA-256 が同じ
- 位置を渡さない撮影と手で直した位置の撮影のそれぞれ（通常の取付の v9 の 2 件。180° の取付と v8 の形では行わない）で、保存JPEGを 1 バイト変えると、窓が開かず（`review_loaded=1` が出ない）、`--export-seam-crops` も PNG を作らない。断った理由が、報告の検証に落ちた時の理由（`saved uncalibrated review failed validation`）である事を、読み手・書き出し・窓の標準エラーで見る。変えていない写しは開く
- `--seam-crops-smoke` の出力に、切り出しの段の結果（`crops_stages_passed`）と窓の配置の検査（`layout_failed`）を別々に出す。配置の検査で落ちた時も、切り出しの段は最後まで進める（合否は配置の検査も含めて今までどおり。落ちた時の終了コードは 1 のまま）
- 窓の配置の検査（ボタンの右端が窓の中に収まる）は、窓の中の幅が 1180 画素以上必要（ボタンの右端が 1180。窓の最小は外枠で 1240×720）。それより狭い画面では v7・v8・v9・`seam-cut` のどの報告でも `button_layout_failure` で落ち、終了コード 1 になる。報告が開けたかどうかは、上の出力で画面の幅に依らず判定する
- v8・v9 の窓は、手で合わせる道具のボタンと入力欄を隠し、見えるのは「全体表示・100%・200%・継ぎ目へ」「継ぎ目を表示」「継ぎ目の上・中・下」だけにする（隠しても無効のままで、命令が来れば断る）。表示領域は窓の幅いっぱいに取り、右の欄は表示領域の下に置く。外形の幅 960・高さ 720 まで小さくでき、作る時の大きさは画面の作業領域（`SPI_GETWORKAREA`）の幅と高さを超えない。そのため縦長の狭い画面でも、v8・v9 の窓は配置の検査に通る。v7 以前の窓は今のまま。1 つ上の項目の「窓の中の幅 1180 画素以上」「窓の最小は外枠で 1240×720」「v7・v8・v9・`seam-cut` のどの報告でも狭い画面で `button_layout_failure` で落ちる」は v7 以前の窓に当たる値で、v8・v9 の窓には当たらない（v8・v9 の窓が `button_layout_failure` で落ちるのは退行）。`still_review_open_contracts`（`seam_crops_contracts` と同じ実行ファイルに第 3 引数 `open` を渡し、この節だけを流す）は、v8・v9 の窓を外形の幅 960・1000・作る時の大きさにして、配置の検査、窓が作業領域に収まること、欄が窓の中にあり 3 枚の領域と重ならないこと、3 枚の読み戻しが保存JPEGの同じ場所の画素と一致することを見る。`--seam-crops-smoke` の出力は、幅ごとの値を `layout_step`、そのとき描いた 3 枚を `layout_step_crop` に出す
- `still_review_launch_contracts`（`tests/still_review_launch_tests.cpp`）は、窓の引数の読み（`StillReviewArgsOf`、`SmokeKindOf`）と、窓を起こすコマンドラインの作り（`InspectorCommandLineOf`）を、窓もファイルも使わずに見る。受け付ける 7 つの形、usage の例外になる形、作ったコマンドラインを `CommandLineToArgvW` で読み戻した引数が元のパスと一致する往復（空白・日本語・`&` `^` `%` `(` `)`・260 字を超える長さ・空白を含む実行ファイルの場所）、空・相対・引用符を含む・報告の名前でないパスの拒否
- `still_review_open_contracts` は、窓を本番の形（`InspectorCommandLineOf` の出力そのまま、試験の旗なし、起動時に窓を隠す指定）で起こし、`window_mode smoke=0 open_seam_crops=1` の行が出て試験の形にならないこと、試験が窓を閉じると終わることを見る。試験の旗を足した形（`--open-seam-crops --seam-crops-smoke`）では、最初に描くのが 3 枚であること（`opened_with_seam_crops=1 first_paint=crops`）、3 枚の全画素・右の欄の文・道具の断りが `--seam-crops-smoke` と同じに通ることを見る。空白と日本語を含むフォルダ、180° の取付、手で直した位置の報告でも見る
- 窓の smoke は、手で合わせる道具の見え方を窓の部品から読んで `window_tools manual_buttons_shown=… edits_shown=… button_right_edge=… edit_labels_drawn=…` の 1 行に出す（どの報告でも出る）。見えている手の道具のボタンの数、見えている入力欄の数、見えているボタンの右端、最後の描画で描いた入力欄の見出し（X・Y・回転・倍率）の数。v7 以前の窓は 28・4・1180・4、v8・v9 の窓は見出しを描かず 0。
- 窓が起動時に出す行: `review_loaded=1 …` の次の `window_mode smoke=<0|1> open_seam_crops=<0|1>`（窓が引数から読んだ値）。`--open-seam-crops --seam-crops-smoke` では、最初の描画の後、ほかの命令の前に `opened_with_seam_crops=` と `first_paint=`（`crops` か `whole`）を出す
- v8・v9 の窓の題は「A0 保存JPEGの確認（継ぎ目・原寸）」に、記録の `pair_id` を付けた形にする。プレビューの撮影結果の見出しと同じく「未校正」と言わず、「合格」と言わず、使えない道具（再Merge・位置/回転/倍率）を案内しない。説明の行と対応点の説明の行も、この窓が保存JPEGの確認用であることと、継ぎ目の線・表示の切り替えだけを言う。v7 以前の窓の題・説明は今のまま
- 手で直した位置が渡された撮影で、その位置を JPEG が使わなかった報告（同じ条件の手の位置で、条件の位置そのものでなく、`confirmedPositionCheck.used` が偽。段は G4）では、題に「この JPEG は手で直した位置を使っていません」を `pair_id` より前に入れる。右の欄は手で直した量の文を出さず、位置の文（「手で直した位置では…、JPEG は条件の位置で作りました。ライブは手で直した位置のままです」）をちょうど 1 行出す。ライブと JPEG が食い違う状態なので、窓の題と欄の両方がそう言う。smoke の出力 `window_title=`・`help_line=` を試験が固定の文と比べる

### 行の決め方（※仮定）

`DecideSeamCropRows(valid, requested_height)`（`seam_crops.hpp`）の 1 か所で決める。有効な行の範囲を `[first, end)` とし、切り出しの高さ h = min(要求の高さ, end − first) として、上は `first` から、下は `end − h` から（範囲の下端に接する）、中は `first + (end − first − h) / 2`（余りの 1 行は中より下）。範囲が空、または要求の高さが 0 なら切り出さない。

有効な行の範囲は `SeamValidRows(record)` が返す。**※仮定**: #404（遷移帯 Ω）と #413（区画）がまだ main に無いので、今は合成JPEGの全行とする。根拠は、固定の継ぎ目の合成（`RenderPairFixedSeam`・`RenderMappedFixedSeam`）が、継ぎ目の列と混ぜ幅の半分の範囲がどの出力行でも A と B の両方に写らないと書き出さない（例外にする）こと、`seam-cut` も両方が写る画素が無い行があると書き出さないこと。つまり書き出せた合成は、継ぎ目の列でどの行も両方の画素を持つ。#404・#413 が入ったら、`SeamValidRows` の中身（と、#413 の区画に合わせるなら `DecideSeamCropRows`）だけを差し替える。呼び出し側は変えない。

### 画像ファイルへの書き出し（`--export-seam-crops`）

```
A0CameraStitcher.StillReview --export-seam-crops <結果のフォルダ> <出力の .png>
```

画面を開かず、同じ 3 枚を左から上・中・下の順に 1 枚の PNG に並べる。ファイルだけを扱い、カメラは触らない。

- 結果のフォルダは、`uncalibrated-review.json` があるフォルダ、またはその `review` フォルダを持つフォルダ（撮影ごとの実行フォルダ）。明示した 1 つだけを読み、新しいものを探さない
- 各切り出しは最大 481 × 640 画素（原寸）、切り出しの間は 8 画素の濃い灰色。画素は劣化させないよう PNG だけ（JPEG は書かない）
- 出力は `<出力>.partial` に書いてから、既存を置き換えない改名で完成させる。出力または `.partial` が既にあれば（リンクも「ある」と数える）何も書かずに失敗し、`.partial` が残っている時はそれを名指しして、消してから再実行するよう伝える（他の書き出しが作った `.partial` は消さない）。`.partial` は「新規作成のみ・リンクを辿らない・ディスクへ書き通す」で開き、書き終えてフラッシュしてから、`MOVEFILE_WRITE_THROUGH` で改名する（撮影の証跡ファイルと同じ書き方）。PNG は先にメモリへ符号化し、1 回で書く。失敗した時は自分が作った `.partial` を消す。拡張子が .png でない、出力のフォルダが無い、報告に継ぎ目の列が無い場合も失敗する
- 標準出力に、切り出しの大きさと、各切り出しの先頭の行と継ぎ目の列を数字だけで出す（パスは出さない）。終了コードは成功 0、失敗 1。保存結果は変えない

### 確認

- `seam_crops_contracts`（`tests/seam_crops_tests.cpp`、人工の画像と人工の報告だけ）:
  - 行の決め方: 上端・下端・中央、余りの 1 行、範囲がちょうど要求の高さ・要求より狭い・1 行・空・逆順・要求 0。範囲と要求の高さを多数振って、上が先頭・下が末尾・中が中央（±1 行）になること
  - 列の決め方: 中央、偶数の要求、画像の左右の端、列が画像の外、要求 0
  - 画素: 3 枚の画素がすべて合成の同じ座標の画素と一致すること、中心の列が報告の継ぎ目の列（v6・v7・`seam-cut` の行ごとの列）と一致すること、1 画素ずらすと一致しないこと、継ぎ目の列が無い報告・画像と報告の大きさが違う場合
  - PNG: 書き出した画素が並べた画素と一致すること、既存と `.partial` を上書きしないこと、拡張子・フォルダ・空の画像の拒否
  - 実際に書いた `seam-cut` の報告を読み直した切り出しと書き出し、`StillReview --export-seam-crops` の成功・上書き拒否・報告が無いフォルダの拒否
  - `StillReview --report <報告> --seam-crops-smoke`: 初期は全体表示、押すと 3 枚が並び、各枚の (0,0)・(幅−1, 高さ−1)・中心の 3 点の画素を画面（GDI）から読み戻して一致すること、全画素が合成と一致すること、継ぎ目の線が切り出しに描かれること、戻すと全体表示になること、ボタンが窓に収まり、要約・説明・対応点の説明の行（最も長い形）がどのボタンの下にも潜らないこと、切り出し中に「対応点を追加」・100%・差分・継ぎ目へを押すとそれぞれ全体表示に戻ること（対応点の追加ではその後のクリックが全体表示の画面として扱われる）、切り出し中のクリックでは点を記録しないこと
- 未検証: 実機の撮影サイズ（出力が数千画素の合成）の保存結果での見え方と、拡大率の違う画面（DPI 125%・150%）での 1 画素＝1 画素。Windows のスケール設定は per-monitor DPI aware v2 で解除している（既存の StillReview と同じ）

## 固定の合成条件 v3 を作る・改訂する入口 (#417 SRV)

新しい合わせ方（撮影ごとの推定・紙面の高さと傾き・継ぎ目沿いの補正）は、設定のフォルダに条件 v3 の記録があるときだけ働く。v2 の条件しかないフォルダでは働かない。その v3 を、開発者が StillReview のコマンドラインから作る・改訂する。画面（ボタン）は増やしていない。ウィンドウもカメラも使わず（`camera_operations=0`）、人が明示して実行したときだけ動く。設計は [固定の合成条件 v3 の設計](design/fixed-composite-registration.md) の追補 11.19（改訂）・11.20（方針ファイル）・11.23（作る時の検査）、欄は [書式](design/fixed-composite-registration-formats.md) の 3 節。道具の本体は `MakeFixedCompositeConditionV3File`（`fixed_composite_tool_v3.hpp`）で、コマンドラインの読み取りと出力は `fixed_composite_cli_v3.hpp`。

### 書き方

```
A0CameraStitcher.StillReview --make-fixed-composite-condition-v3 <種類> --settings-folder <フォルダ> [種類ごとの引数] [層 2 の引数] [--dry-run]
```

| 種類 | 何をするか | 種類ごとの引数 |
|---|---|---|
| `created` | draft の rig profile から r000001 を作る | `--profile <draft rig profile> --region-um <left,top,right,bottom> --dpi <整数>` |
| `migrated-from-v2` | 今の v2 の条件と、それが指す profile から r000001 を作る | `--v2-condition <人が別の名前へ移した v2 の条件ファイル>` |
| `values` | 方針ファイルを読み直し、範囲と線を入れ替えた次の改訂を書く | なし |
| `manual-adjustment` | 面内の 3 成分の手直し（基準の姿勢を動かす）を次の改訂に書く | `--seam-dx-px <数> --seam-dy-px <数> --rotation-deg <数>` |
| `rollback` | 前の改訂の中身をそのまま写した次の改訂を書く | `--restore-sequence <戻す先の改訂の番号>` |
| `saved-estimate` | 報告 v8 の推定の姿勢を基準にする。**今は断る**（報告 v8 の読み手が撮影の経路の側に出るまで） | `--report <保存した報告>` |

- 層 2 の引数: `--layer-two-falloff-px <L>` と `--layer-two-max-strain <s_max>`（2 つ一緒に渡す。片方だけは引数の誤り）。方針ファイルが層 2（`parallax`）を有効にしているとき、作る時の検査（ひずみの上限 (π/2)·cap/L ≤ s_max）に要る設計定数。コードに既定値は無く、渡されなければ作らない。値は層 2 の設計定数 `kParallaxDesignDraft`（`parallax_correction.hpp`、案）の `weight_falloff_px`（L）と `maximum_strain`（s_max）を使う。案は L = 192、s_max = 0.1。層 2 を無効にした方針（`"parallax": null`）では要らない
- `--dry-run`: 記録を書く手前まで（方針ファイルの読み込み、profile と領域の検証、作る時の検査）の全部を行い、何も書かない。通れば終了コード 0
- 引数は 1 回ずつ。その種類に属さない引数、足りない引数、数として読めない値（`nan`・`inf`・先頭の `+`・余分な文字）は終了コード 2 で、理由とこの書き方を出す
- `manual-adjustment` の `--seam-dx-px`・`--seam-dy-px` は、新しい基準の姿勢が引き起こす B の動き（出力 px、x は右、y は下）を継ぎ目の列の真ん中の行で測った値。符号は「B がどちらへ動くか」（※仮定: 画面の入口 #418 段 2 で操作者の言葉に合わせて見直す）。**量に上限は無い**（所有者の決定 9）。新しい基準の姿勢が校正から範囲（`registration.envelope`）の外に出ても、手直しは書く（所有者の決定）。ただし範囲の外の基準の姿勢は、撮影とライブの C には使われない（条件を読む側が `condition_invalid` で断る）。rollback か新しい校正で内に戻す
- `rollback` は前の改訂の中身（基準の姿勢と、範囲・線の値、写した方針の hash）を、新しい番号の改訂として書き直す。ファイルは消さず、変えず、名前も変えない。履歴は番号の列そのもの
- 上書きしない: 同じ番号が既にあれば作らない。`created`・`migrated-from-v2` は改訂が 1 つでもあれば作らない。設定のフォルダに v1・v2 の条件ファイルがあるときも作らない（出どころを 2 つにしないため）。**v2 から切り替えるときは、人が v2 の `wpd-fixed-composite-condition.json` を別の名前へ移してから `migrated-from-v2` を実行し、移した先を `--v2-condition` で渡す**。移した v2 のファイルは読むだけで変えない

### 方針ファイル `wpd-registration-policy.json`

作る・改訂するときの範囲と線は、設定のフォルダの `wpd-registration-policy.json`（`"schema": "a0.wpd-registration-policy.v1"`）から条件 v3 へ写す。撮影の経路はこのファイルを読まない（設計 11.20.1）。値を変えるには、ファイルを書き換えてから `values` の改訂を 1 つ書く。改訂は履歴に残り、`rollback` で前へ戻せる。**値はコードの既定にしない**。ファイルに人が書く。`wpd-merge-policy.json`（v2 の倍率の上限）とは別のファイルで、v3 は倍率の上限を持たない。

厳格な読み手で、16 KiB まで。欄の重複・未知の欄・欠けた欄・型の違いは断る（作らない）。ひな形は [`docs/examples/wpd-registration-policy.example.json`](examples/wpd-registration-policy.example.json)。次の表の「値の例」はひな形の値で、「所有者」と書いてあるものは所有者が決めた値、「開発の仮の値」は未承認の案。

| 欄 | 意味・単位 | 値の例 |
|---|---|---|
| `registration.envelope.positionMm` | B の位置（tx, ty）の範囲。基準の姿勢からの距離の上限（mm） | 10（所有者） |
| `registration.envelope.rotationDeg` | B の回転 rz の範囲（度） | 2（所有者） |
| `registration.envelope.tiltDeg` | B の傾き（rx, ry）の範囲（度） | 1（所有者） |
| `registration.envelope.heightPercent` | B の高さ tz の範囲（%） | 1（所有者） |
| `registration.surfaceEnvelope.heightMm` | 紙面の高さの範囲（mm）。`surfaceEnvelope` が `null` なら層 1（紙面の高さと傾き）を当てない | 40（設計の案。厚い冊子が入る値。所有者の決定 6） |
| `registration.surfaceEnvelope.tiltDeg` | 紙面の傾きの範囲（度） | 8（同上） |
| `registration.parallax.maxLiftMm` | 紙の浮き（層 2）の警告の線（mm）。`parallax` が `null` なら層 2 を当てない | 1.0（所有者の決定 3） |
| `registration.applyBeyondEnvelope` | 範囲を超えても推定が確かなら当てる | true（所有者の決定 2。超えた分は警告で出す） |
| `registration.surfaceScaleWarnPercent` | 縮尺の狂いの警告の線（%）。`null` で警告なし | null（所有者の決定 10） |
| `registration.live` | ライブの C の閾値。ライブの C の担当が使うまで予約 | null |
| `seamGate.limitPx` | 継ぎ目の合格線（出力 px） | 1.0（所有者） |
| `seamGate.guardBandPx` | 守りの幅（出力 px） | 0.2（所有者） |
| `revisionRules.manualAdjustmentMaxSeamPx` | 手直しの上限（出力 px）。`null` で上限なし | null（所有者の決定 9。上限で断る処理は無い） |
| `registration.limits` | 推定の検査 V1〜V6 の閾値 9 値（`brownLoweAlpha`・`brownLoweBeta`・`minimumUniqueBlocks`・`maximumPredictionSigmaPx`・`maximumResidualRmsPx`・`maximumResidualP95Px`・`maximumBinBiasPx`・`convergencePx`・`startAgreementPx`。出力 px、`minimumUniqueBlocks` は個数） | 開発の仮の値（未承認）。ひな形は `registration_probe_main.cpp` の開発用の値（草稿の校正が残す誤差に合わせて緩い） |
| `registration.geometry` | 遷移帯 Ω の余白 `omegaMarginPx`・Ω から推定の点までの間隔 `guardPx`・帯の半幅 `bandHalfWidthPx`（出力 px、整数）。混ぜ幅は合成の設計 `kSeamBlendDesign` から取り、報告に記録する | 開発の仮の値（未承認）。帯の半幅は重なりの全幅が入る広さ（※仮定） |

- 範囲（`envelope`）の意味: 条件の記録に基準の姿勢 `basePose`（校正に対する 6 自由度。`created`・`migrated-from-v2` は全部 0）を持ち、撮影ごとの推定値と基準の差をこの範囲に当てる（追補 11.19.2）。基準の姿勢そのものも校正からこの範囲の内でなければならず、外なら改訂を作らない（手直しの書き込みを除く。範囲の外の手直しは書くが、条件を使う読み手が理由 `pose-outside-envelope` で断る）
- 紙面の範囲（`surfaceEnvelope`）は、粗の段の探索の半径と作る時の検査の大きさを決める。大きくすると推定の時間と周期の模様の取り違えが増える（追補 11.20.3）。範囲を超えた紙面も、推定が確かなら当てて警告する（`applyBeyondEnvelope` = true）
- `registration.limits` と `geometry` は撮影の経路の合否の線ではなく、推定器が自分の結果を信用する条件。承認された値ではなく、実写の分析（M1）と所有者の確認を経て置き換える。置き換えは方針ファイルを書き換えて `values` で改訂する

### 作る時の検査と時間

どの種類でも、記録を書く前に、範囲の端の姿勢のすべてで継ぎ目と外周が保てるかを調べる（追補 11.23）。(a) 継ぎ目の左右に混ぜ幅の半分を足した範囲が、すべての行で A と B の両方に入る。(b) 出力のすべての画素が A か B に覆われる。(c) 層 2 のひずみの最大 (π/2)·cap/L が s_max 以下。(d) 基準の姿勢が校正から範囲の内（手直しの書き込みを除く）。紙面の範囲の端で出力の外周が欠ける画素の数は拒否の理由にせず、詳細に数だけ出す。

- 領域の大きさと範囲によって数十秒から数分かかる。検査に入るとき `check_started=1 note=…` を出し、30 秒ごとに `check_running seconds=<経過秒>` を出す。終わると `check_seconds=<秒>` を出す
- 落ちたときは、どの成分のどの端かが文に出る（日本語の前置きに英語の理由が続く）。端の姿勢の 1 つで継ぎ目が覆われないときは `row <行>: … when <成分> is at the <+|-> end of its range (<+|-><量> <単位> from the base pose)`。成分は the x position・the y position（mm）、the x tilt・the y tilt・the rotation（度）、the height（%）、the paper height（mm）、the paper slope in x / y（傾きの tan）。頂点での判定で落ちたときは `row <行>: <検査の名前> does not hold over the range (margin <px> px) at the vertex x position … mm, y position … mm, x tilt … deg, …`（基準の姿勢からのずれ。紙面の欄は紙面の範囲があるときだけ）。ひずみの上限に落ちたときは、計算した値と s_max を並べて出す
- 直し方: 落ちた成分の範囲（`envelope`・`surfaceEnvelope`・`maxLiftMm`）を狭める、出力の領域（`--region-um`）を内側へ寄せる、層 2 を使うなら L を大きくするか `maxLiftMm` を小さくする。方針ファイルの値は人が決める値で、この道具は自動で変えない

### 出力と終了コード

標準出力に `key=value` の事実を 1 行ずつ出す（パスと機体の識別子は出さない。profile の写しの名前も出さない）。

```
fixed_composite_condition_v3_made=<0|1> checked=<0|1> dry_run=<0|1> camera_operations=0
<結果の文（日本語）>
revision=<番号> kind=<種類>
revision_file=r000001.json              （書いたときだけ。ファイル名のみ）
condition_sha256=<書いた記録の SHA-256>   （書いたときだけ）
parent_sha256=<親の改訂の SHA-256>        （r000001 以外）
policy_sha256=<写した方針ファイルの SHA-256>
check_seconds=<検査の秒数>
<検査の事実の行（k_px_per_mm=…、raster_dpi=…、pose_and_surface_range=…、surface_range_outer_edge_uncovered=… など）>
```

終了コード: 書いた 0、`--dry-run` で検査が通った 0、書かなかった 1、引数の誤り 2（`fixed_composite_condition_v3_made=0` の行、`error=<理由>`、書き方の順）。書いたファイルは `<設定のフォルダ>/wpd-fixed-composite-revisions/r<6 桁>.json` と、`created`・`migrated-from-v2` のときの profile の写し（設定のフォルダ）。

### 確認

- `still_review_condition_v3_contracts`（`tests/still_review_condition_v3_tests.cpp`、一時フォルダだけ。第 1 引数は共有の rig profile v2 の fixture、第 2 引数は StillReview の exe、第 3 引数はひな形）: 引数の読み取り（全種類の成功、足りない・余分・重複・別の種類の引数、数と領域と DPI の不正、層 2 の片方だけ、手直しの大きな値を断らないこと）、ひな形が厳格な読み手で通り所有者の値と一致すること、進みの出力（30 秒ごとの行が出て、止めた後は出ないこと）、報告の中身（made・checked・dry-run、revision・kind・SHA-256 が書いたファイルと一致すること、パスや profile の名前が出ないこと）、`created` → 再実行の拒否 → `values`（同じ方針は書くものが無い）→ `manual-adjustment`（大きい値は通る。校正の範囲を出る値も書くが、条件を使う読み手は断る）→ `rollback`（無い番号と有効な改訂は断る）→ `saved-estimate` の拒否、層 2 の設計定数が無いときの拒否、v2 から切り替える流れ（移していない v2・移した先が無い v2 の拒否、移した v2 を変えないこと）、範囲が広すぎる方針で落ちた成分と端の文、方針ファイルが無い・壊れている・欄が足りないときの拒否と何も書かないこと、そして実際の StillReview の exe を起こして同じ流れ（ウィンドウは開かない）
- 既存の `m2_fixed_composite_tool_v3_contracts`・`m2_fixed_composite_condition_v3_contracts` は試験のコードを変えずに通る（作る時の検査の拒否の文に、落ちた成分・端・頂点を足した）
- 未検証: ひな形の値で、個々の設置の領域と DPI の検査が通るか。領域・DPI ごとに、本物の設定のフォルダとは別の候補のフォルダでこの道具を実行して確かめる（通らないときは上の「直し方」）

## 条件 v3 の両台撮影の保存の流れとログ (#417 J8w)

> 設計は [固定の合成条件に紙面と姿勢を足す設計](design/fixed-composite-registration.md) の 11.9（JPEG の経路の順）、追補の 11.19.4（改訂の置き方）・11.25（180 秒の期限）。開発用プレビューの「両台撮影」（`SavePairReview`）が、設定のフォルダに条件 v3 の改訂があるとき、報告 v9 を書く経路に入る（#437 段 2 より前は v8）。v9 は、窓がライブの確定した位置を渡した時にその位置と使い方を記録する版で、欄は [書式の文書](design/fixed-composite-registration-formats.md) の 4.13（`confirmedPosition`・`confirmedPositionCheck`・段 `confirmed`）。撮影の手順（シャッター、取り込み、180 秒の期限、原画像の保存と hash）は変えていない。

### どの条件で合成するか

撮影のたびに `SelectFixedComposite`（`experimental/fixed_composite_selection.hpp`）が設定のフォルダを読む。条件 v3 は `wpd-fixed-composite-revisions\r<6 桁>.json` の改訂の列で、**有効な改訂**（番号の最も大きい改訂。`r000001` から途切れず、各改訂の `parentSha256` が 1 つ前のファイルの SHA-256 と一致する）が使われる。`LoadFixedCompositeConditionAny` は `wpd-fixed-composite-condition.json` を指されたとき、このフォルダを先に見る（`kLoadAnyReturnsV3` が `true`）。

| 設定のフォルダの状態 | 撮影の結果 |
|---|---|
| 有効な改訂だけ | 新しい経路。報告は v9（位置を渡されない撮影の v9 は、v8 にスキーマの文字列と、`confirmedPosition`・`confirmedPositionCheck` の 2 つの null を足した物） |
| v2 の条件だけ | 今までの経路。報告は v7（動作・ログ・報告のバイトは変えていない） |
| v1 の条件だけ | 今までの経路。報告は v6（同上） |
| 条件が無い（改訂のフォルダが無い、または改訂が 1 つも無い） | 合成しない。原画像 2 枚を残す。理由 `condition-absent` |
| v1 または v2 の条件と、改訂が両方ある | 合成しない。原画像 2 枚を残す。理由 `condition-invalid`（出どころが 2 つ）。ログに `pair_fixed_composite_condition_unusable reason=condition-invalid detail=…` |
| 改訂の番号の途切れ、親の hash の不一致、改訂でない名前のファイル、書式の誤り | 同じく `condition-invalid`（推測しない。`.partial` で終わる名前は数えない） |
| 改訂が指す profile が設定のフォルダに無い・一致しない | 合成しない。`profile-absent` / `profile-differs` |
| 範囲（`registration.envelope`）の外の手直し（`manual-adjustment`）が有効な改訂 | 合成しない。原画像 2 枚を残す。理由 `pose-outside-envelope`（条件は壊れていない）。画面の文は「固定の合成条件の手直しが、範囲の外です。校正をやり直してください」（ライブの C は後ろに「。Cを描きません」）。手直しを書いた道具の出力も同じ事を言う（「範囲の外のため、撮影とライブの C には使われません。rollback で戻せます」。`--dry-run` なら「書いても」）。断る・断らないの判断は変えていない |
| 取付の向きが撮影と違う、原画像が profile の大きさでない、継ぎ目が重なりの外 | 合成しない。それぞれ `orientation-differs` / `size-differs` / `seam-outside-overlap`（v7 と同じ符号。書き手が何も作る前に断る） |
| どの段も推定できない | 合成する。G4（条件のままの写像）。理由と警告が行とログに出る |

v2 から v3 への切り替えは人が行う: v2 のファイルを別の名前へ移してから、道具（`StillReview --make-fixed-composite-condition-v3`）で `r000001` を作る。戻すには、改訂のフォルダを別の名前へ移し、v2 のファイルを元の名前に戻す。

### 保存の流れ（v3）

1. 両台のシャッター、原画像の取り込みと保存（変わらない）。
2. 条件を読む（上の表）。使えなければ、原画像 2 枚を残して理由を画面とログに出して終わる。
3. 原画像 2 枚を同時に復号する。ゲートが終わるまで持ち続ける（7360×4912 の 2 枚で約 217 MB）。
4. 姿勢と紙面の推定 → 層 2 → 段（G1〜G4。窓が確定した位置を渡した時は、その出どころで候補の順が変わり `confirmed` も入る。書式の文書 4.13.3）の選び → 合成 → 符号化・JPEG の書き込みと読み直し → Ω のゲート → 報告 v9（追補 11.25 の順。合成を先に書き、ゲートは後）。
5. **基準外でも合成は保存する**。警告は画面の状態の行・ログ・報告に出るが、「書き出せません」とは言わない。

**期限は延ばさない。** 期限は撮影の要求から 180 秒（`RequestCapture`）で、そのままの時刻を書き手の `StillReviewRequest::deadline` に渡す。書き手は復号の後に残りの時間を測り、`PlanReviewStages` が回す段を決める（落とす順は追補 11.25.3: 広い探索の診断 → 帯の全域の測定 → 層 2 → 折り目の当て直し → 細の段と当てはめ → 粗の段 → ゲート。合成・符号化・書き込み・報告は落とさない）。落とした段は報告の `timeBudget`・状態の行・ログに出る。時刻で変わるのは回す段だけで、回した段の値は時刻に依らない。合成の JPEG を保存して検証した後に期限を過ぎても、出来上がった JPEG と報告は消さない（所有者の決定）。ゲートが始まる前に過ぎていれば `not-run` として報告を書き、状態の行に「制限時間（180秒）を過ぎましたが、合成は作れています」を足す。

### 画面の状態の行

保存した後、状態の行（画面の中ほど。4 行まで）に、保存した JPEG の道筋の下へ 1 文ずつ並ぶ。文は `fixed_composite_registration_text.hpp` が報告の値から作る。

```
保存済み: <JPEG のパス>
位置合わせを G1（姿勢・紙面・紙の浮きを補正）で行いました
B の傾き 0.4°（許容 1°）、回転 0.8°（許容 2°）、高さ +3 mm（許容 ±10 mm）、位置 2 mm（許容 5 mm）。紙面の高さ 1.5 mm、傾き 0.3°
継ぎ目のズレ: 基準内（最大 0.4 px）。二方向の点の最大 0.4 px
位置合わせの確認: 基準外の項目があります。警告 2 件（基準外 1、確かめられていません 0、お知らせ 1）。【基準外】…（全件は記録とログにあります）
時間が足りなかったため、次の処理を省きました: 細かい位置合わせ        ← 省いた段があるときだけ
```

上は文の形の例で、数値は説明用。G2 以下では 2 行目の後ろに理由（「上の段に必要な推定が確かでないか、使えなかったため」など）が付く。長い文は折り返され、4 行を超えた分は画面では切れる。全文はログと報告にある。確認画面（#418）が警告の一覧を出す。v9 で確定した位置を渡された撮影では、段の文の次の行に位置の文が入る（例「手で直した位置で JPEG を作りました（撮った写真から測った位置とは、継ぎ目で最大 3.5 px、約 0.35 mm 違います）」「ライブで決めた位置で作りました（撮った写真から測った位置とは、継ぎ目で最大 3.5 px、約 0.35 mm 違います）」）。位置で作れずに条件の位置で作った時（「手で直した位置では継ぎ目が重なりの外に出るため、JPEG は条件の位置で作りました。ライブは手で直した位置のままです」など）と、撮影の前に条件が変わって位置を使わなかった時も、そう言う。位置が条件の位置の時は「ライブで見ていた条件の位置で作りました（…）」と言い、段の文は、原寸の推定が使えた時は「位置合わせを G4（固定の合成条件のまま）で行いました。理由: ライブで見ていた位置（条件の位置）で作る決まりのため」、使えなかった時だけ「上の段に必要な推定が確かでないか、使えなかったため」になる。位置を渡されなかった撮影と、撮影の後に位置を動かしていた前の形の報告で原寸の推定を使った物には、この行は無い。

### ログの読み方

ログ（標準出力）の行は `key=value` で、機体の識別子と道筋は出さない（警告の文にも含まれない）。条件 v3 の撮影（報告 v8・v9）では次の行が `pair_review_saved` と `pair_review_blend method=fixed-seam` の後に続く。v9 の撮影では、どの行も書いた直後にファイルから読み直した報告から書く。

| 行の先頭 | 中身 |
|---|---|
| `pair_review_registration level=G1` | 段（`G1`〜`G4`、v9 では `confirmed` も）、`estimate=`（姿勢の推定の状態: `verified`・`out_of_envelope`・`undetermined`）、`surface=`（`estimated`・`not-estimated`・`disabled`）、`layer2=`（`applied`・`not-applied`・`disabled`）、`applied_pose/surface/parallax=`（その段で写像に入れた物）、`gate=`（`pass`・`fail`・`undetermined`・`not-run`）と `gate_cause=`、`gate_maximum_px=`（ゲートの最大。無ければ `none`）、`assessment=`（`within-criteria`・`outside-criteria`・`not-judged`）、警告の数（`warnings=`、うち `exceeded=`・`unverified=`・`notices=`）、`condition_sequence=`（使った改訂の番号）、`geometry_hash=`、`quality_accepted=0` |
| `pair_review_confirmed_position` | 窓が渡した確定した位置（v9）。位置を渡された時は `given=1 serial=… source=… base_source=…|none reference_camera=CAM-A target_camera=CAM-B <9 数>`、続けて手の位置なら `manual_seam_dx_px=… manual_seam_dy_px=… manual_rotation_deg=…`（手でない時は `manual_entered=none`）、`condition_sha256=… condition_matches=0|1 used=0|1 seam_difference_px=<数>|none level=… quality_accepted=0`。渡されなかった時は `given=0 used=0 quality_accepted=0`。9 数・2 台の名前・手の量は、ライブの行 `C live_placement` と同じ関数で書くので、欄の名前ごとに字面で突き合わせられる（欄の並びは違う。書式の文書 4.13.6） |
| `pair_review_registration_pose` | 推定した姿勢の 4 成分を `成分=値/許容`（許容を超えたものは末尾に `!`）と、`surface_height_mm=`・`surface_tilt_deg=`（紙面）、`text=`（画面と同じ文） |
| `pair_review_registration_gate text=` | ゲートの状態と最大の文 |
| `pair_review_registration_warning index=N class=… code=…` | 警告 1 件ごと。`class=` は `exceeded`・`unverified`・`notice`、`code=` は報告の符号、`applied=` は補正を写像に入れたか、`text=` が画面と同じ文（基準外、確かめられていません、お知らせの順は報告の符号の順） |
| `pair_review_registration_ms estimate_ms=…` | 段ごとの時間（ミリ秒。ログだけで、報告には書かない）。`estimate_ms` は推定・層 2、`composite_ms` は合成。回した段だけ `<段>_ms=` が並ぶ。`planned=` は回すと決めた段、`skipped=` は時間の都合で落とした段（無ければ `none`） |

読み方の目安: 時間が足りないと `skipped=` に `fine-and-fit` などが並び、`level=` が G3 か G4 に下がる。`gate=not-run` で `skipped=` に `gate` が出ていれば、ゲートまで時間が届かなかった。`level=G4` で `estimate=undetermined` なら、推定が確かでなかった（理由は `pair_review_registration_pose` の `text=`）。

### 結果の画面での作り直し（撮影用アプリ、#445）

撮影用アプリのカメラ用プログラムは、両台撮影の合成を上と同じ書き手で作り、run のフォルダ（記録の置き場の `pairs\<runId>\`）に置く。撮影そのものの合成（版 1）は今までどおり `review\`（または `review-fallback\`）に 1 回だけ書く。結果の画面で人が位置を手で直して［作り直す］を押した時だけ、保存した 2 枚の原画像から合成を作り直し、版ごとに別のフォルダへ書く。決まりは `docs/DECISIONS.md` の ADR-0050 の「所有者の要件と決定」の 17、画面と取り決めは `docs/OPERATOR_UI_SPEC.md` と `docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md` の「結果の画面の手直し」。開発用プレビューには、この入口は無い。

run のフォルダの中（作り直しで増える物だけ）:

```
pairs\<runId>\
  capture\<alias>\original.jpg       元の写真（読むだけ。書き換えない）
  review\                            版 1（撮影の合成と報告。書き換えない）
  review-fallback\                   版 1 の置き場のもう 1 つ（今までどおり）
  review-r0002\                      版 2 の合成と報告
    uncalibrated-review.jpg
    uncalibrated-review.json         報告 v13
  review-r0003\                      版 3 …（review-r0999 まで）
  state\revision-0002.json           版 2 の意図の記録
  state\revision-0003.json           …
```

- 版のフォルダ: 名前は `review-r` と 4 桁の版の番号（2〜999）。`review\`・`review-fallback\` と同じ所に並ぶ。作るのは記録の置き場の入口 `CreateRevisionReviewExclusive`（`src/phase0/record_store/agent_records.cpp`。番号は `ReviewRevisionNumber`、道は `RevisionReviewPath`）だけで、空のフォルダを排他で作る。もう在れば作らず、その版の作り直しを断る（番号は使った事にして次へ進む）。`RunPart` の列挙は増やしていない
- 版の番号: 結果ごとに 1 つずつ増え、使い直さない。失敗した版のフォルダと意図の記録も残す。報告の無い合成の扱いは、撮影の合成と同じ決まり（`RemoveReportlessComposite`）に従う
- 意図の記録 `state\revision-NNNN.json`: 版のフォルダを作った直後、合成より前に、記録の置き場の `WriteRunFileExclusive` で書く（在れば書かない）。何を作り直そうとしたかを残すための記録で、Agent は読まない。書式は [書式の文書](design/fixed-composite-registration-formats.md) の 4.16.2（schema `a0.wpd-result-revision.v1`）
- 書き手（`WriteUncalibratedStillReview`）に渡す物: 版の位置（`fixed_composite_registration` の `confirmed_position`）と、版 1 の報告の絶対の道とその SHA-256（`StillReviewRequest::prior_stages`）。期限は押した時刻から 180 秒で、過ぎても合成と報告は保存し、警告を出す
- 書き手が親（版 1 の報告）と照らす物: schema が v11、v12、v13 のどれか、`fixedCompositeRegistration` がある、pair ID、元の写真の道とハッシュ、幾何、条件の SHA-256、profile のファイルと中身の SHA-256、継ぎ目の列、ラスタ、配置。1 つでも違えば作り直さずに断る。親は版 n−1 ではなく、いつも版 1 の報告（手の量は撮影の時の位置からの合計で持ち、版をつないで重ねない）。`prior_stages` だけで `confirmed_position` が無い要求と、`manual_revision` と同時の要求は `std::invalid_argument` で断る
- 推定はやり直さない: 推定の段 1〜3（粗の段・細の段と当てはめ・層 2・折り目の当て直し）は版 1 の報告から写し（`PrepareCaptureRegistrationFromPrior`）、段 4〜5（段の選び・合成）とゲートを回す。撮影の道と作り直しの道は段 4〜5 を同じ関数（`FinishFromStages`）で回す
- 報告: 版 2 以上も撮影と同じ報告 v13（書式は変えない）。親が v13 より前の報告なら、帯の幅（`layout.bandMeasureHalfWidthPx`）は null、`anchorBlocks` は 0 のまま写る（親が書いていない物）。手で直した版は `confirmedPosition` の `source` が `manual`、`manualEntered` が撮影の時の手の量と結果の画面の量の合計で、警告 `position-by-hand` が付く。合計が 0 の版は、根の位置の出どころのまま
- 消さない・書き換えない物: `review\`、前の版の `review-rNNNN\`、元の写真、条件、profile、止めの記録、校正の印。作り直しが新しく作るのは、版のフォルダと意図の記録だけ
- ログ: 作り直し 1 回ごとに `pair_review_revision_ms revision=<n> total_ms=<> composite_ms=<> gate_ms=<>` の 1 行。run ID も道も書かない

撮影用アプリの画面が合成を確かめる所（`src/m3/Foundation/Transactions/WpdPairReviewFiles.cs` の `VerifyAsync(runId, revision, …)`）:

| 版 | 見る所 |
| --- | --- |
| 1 | 今までどおり `review\uncalibrated-review.jpg` と `review-fallback\uncalibrated-review.jpg`。両方で当たれば、どちらか決められないとして断る |
| 2〜999 | `review-rNNNN\uncalibrated-review.jpg` だけ。`review\` と `review-fallback\` は見ない（版 2 以上に予備の置き場は無い） |
| それ以外 | `InvalidDataException` で断る |

元の写真は、どの版でも `capture\<alias>\original.jpg` を見る。画面の確認記録は版ごとに分け、版 1 は今までの形（Version 2）、版 2 以上は Version 3（`TransactionId` は runId、`ResultId` は `<runId>-r<4 桁>`、`Revision` は版の番号）。前の版の記録は確認待ちのまま残し、消さない。

状態: 書き手と速い道（m2）、記録の置き場の入口、画面の確かめは書いた。カメラ用プログラムの作り直しの係も実装済みで、この節は継ぎ目の取り決めを正として書いた。組み立てと試験は未実行（※未検証）。実機では確かめていない（※要確認）。

## カメラの間隔を変えた後の校正のやり直し（開発用の入口、#434）

設計は `docs/design/recalibration-from-pair.md`。CMake の option `A0_BUILD_WPD_RECALIBRATION`（既定 OFF）を ON にしたビルドの StillReview だけが、次の入口を持つ。OFF のビルドにこのコマンドは無い（ソースを入れず、ライブラリも結ばない）。

```
A0CameraStitcher.StillReview --recalibrate-from-pair --camera-a <JPEG> --camera-b <JPEG> --settings-folder <フォルダ> --staging <新しいフォルダ>
    [--seam center|keep] [--raster follow-b|keep] [--unverified confirm|refuse] [--pair-id <識別子>] [--measured-at <UTC>]
```

保存済みの両台の原画像と設定フォルダから、B の位置を取り直した新しい校正を計算し、見本を合成して結果を出す。**設定フォルダは読むだけで、確定はしない。** 書くのは `--staging` の新しいフォルダ（既にあれば断る）だけで、カメラには触らない。標準出力にパスと機体の識別子は出ない。

| 引数 | 意味 | 既定 |
|---|---|---|
| `--camera-a` `--camera-b` | 原画像（保存順のまま）。`CAM-A/original.jpg` の形でなければ、見本の合成のために staging へ写す | なし（必須） |
| `--settings-folder` | 有効な条件 v3 のある設定フォルダ（読むだけ） | なし（必須） |
| `--staging` | 記録を書く新しいフォルダ | なし（必須） |
| `--seam` | `center` は新しい重なりの真ん中、`keep` は前の継ぎ目の列 | `center`（所有者の決定） |
| `--raster` | `follow-b` は合成の範囲を B の動きに合わせる（右端は B が動いた分だけ広げ、上端と下端は B が写る行まで縮める。縮んだ量は結果に出る）、`keep` は前のまま | `follow-b`（所有者の決定） |
| `--unverified` | 確かめられなかった時に、警告を見たうえで人が確定できる（`confirm`）か、確定させない（`refuse`） | `confirm`（所有者の決定） |
| `--pair-id` `--measured-at` | 改訂に書く組の識別子と撮影の時刻（UTC）。無ければ画像のハッシュと現在の時刻から作る | |

三つの既定は `recalibration_job_core.hpp` の定数（`kRecalibrationSeamPlacement`・`kRecalibrationRasterPlacement`・`kRecalibrationUnverifiedPolicy`）1 か所にある。

### 結果の読み方

最初の行 `recalibration_done=1 verdict=… unverified=… confirmed=0 camera_operations=0 settings_written=0` に判定が出る。

| `verdict` | 意味 | 終了コード |
|---|---|---|
| `usable` | 確かめられた。確定してよい | 0 |
| `usable-unverified` | 確かめられなかったが、合っていないとも分かっていない。画面は「未確認の校正」と出し、人が警告を見て確定する | 3 |
| `unusable` | 作れなかった、または確かめて合っていなかった。確定させない | 1 |

引数の誤りは 2。続く `finding class=… code=… [reason=…]` の行が理由で、`class` は `no-candidate`（位置が決まらず、何も作れなかった）、`rejected`（作って確かめたら合っていなかった）、`unverified`（確かめられなかった）のどれか。`gate state=… maximum_px=… limit_px=… measured_row_share=…` は見本の継ぎ目のずれ（GΩ）で、測れたかどうかとずれの値が出る。ゲートが `fail` でも原因が `unmeasurable`（測れなかった）なら `unverified`、ずれを測って基準を超えた時（`lift`・`pose`・`displacement`）は `rejected`。`screen …` の行は画面に出す文と同じ。

理由の下の行は、止まった所を分けて出す。`wide determined=… reason=… tiles_agreed=… correspondences=… tx_mm=… ty_mm=… rz_deg=… residual_rms_mm=…` は広く探す段（R1）の結果（姿勢が決まらなかった時、数は `none`）、`start_motion right_mm=… down_mm=… rotation_clockwise_deg=…` は R1 が見た A に対する B の位置の変化の目安（図面の座標。傾きと高さは測っていない）、`target_cover_shortfall pose=start|estimate rows_top=… rows_bottom=… top_mm=… bottom_mm=…` は範囲の上と下で B が写っていない行の数と mm（`band-uncovered` の時）、`fine_fit_raster width_px=… height_px=… top_mm=… bottom_mm=…` は細かい合わせに使った範囲（その段が始まらなかった時は出ない）。`seam` の行には、範囲の上端と下端の前後（`raster_top_mm=…->…`、`raster_bottom_mm=…->…`）が付く。候補の範囲の幅・高さ・上下の端が今の改訂と違う時は、ログの行 `log recalibration_raster width_px=…->… height_px=…->… top_mm=…->… bottom_mm=…->…` が付く（カメラが上下にずれた時は、B が写さなくなった上下の行が削られ、高さと上端か下端が変わる）。`no-overlap` は R1 が重なりを見つけなかった時だけで、`reason` は R1 の理由。範囲に B が写らない行がある時は `band-uncovered`（`reason` は `top`・`bottom`・`top-and-bottom`・`all-rows`・`no-common-column`）、範囲の幅が無くなる時は `range-collapsed`（`reason` は `no-width`）。どれも `no-candidate` で、確定させない。

staging には `estimate-record.json`・`candidate-profile.json`・`candidate-revision.json`（確定したら書かれる物そのもの）、`review/`（見本の合成と v8 の報告）、`seam-crops.png`（継ぎ目の上・中・下の原寸）、`recalibration-report.json`（`a0.pair-recalibration-report.v1`: 判定、理由の符号、基準と対象のカメラ、ゲートの結果、広く探す段の結果（`wideSearch`）、細かい合わせに使った範囲（`fineFitRaster`）、表示の数（範囲の高さと上下の端の前後を含む）、各ハッシュ。パスと文は入らない）が並ぶ。確定した時は `confirmation.json`（`a0.pair-recalibration-confirmation.v1`）が加わり、未確認のまま確定したかどうかが残る。3 種の記録（`estimate-record.json`・`recalibration-report.json`・`confirmation.json`）は、基準と対象のカメラを `referenceCamera`・`targetCamera`（値は alias）で書き、カメラごとの値（原画像の SHA-256 `originalSha256`、継ぎ目から写真の端までの割合 `display.edgeShare`）は alias を鍵にしたオブジェクトで書く。版は v1 のままで、公開した後に形を変える時は v2 にする（`docs/design/recalibration-from-pair.md` の 6 節）。条件 v3 の書式に未確認の印を置く場所は無く、変えていない。

### 確定と前の校正に戻す道

確定（`ConfirmRecalibration`）はこのコマンドには無く、プレビューの画面だけが呼ぶ。順は、有効な改訂が候補の親と同じか確かめる → 校正の印（`wpd-recalibration-marks/<profile の SHA-256 の先頭 16 桁>.json`。確かめた校正にも書く。同じ名前に同じバイト列があれば済み、違えば確定しない）→ profile の写し → 改訂 → 読み直し → 確定の記録。印は改訂より先に置くので、改訂だけが入って印が無い状態は作らない（印だけが残る失敗はあり、害は無い）。改訂を書く段より前の失敗（`condition-changed`、印と profile の写しの `write-failed`）では、前の改訂が有効なまま残る。改訂を書いた後の読み直しの失敗（`readback-failed`）では、新しい改訂がもう書かれている事がある。改訂を書く段そのものが `write-failed` で止まった時に改訂のファイルが残るかは、書き手（sink）ごとの作りによる（※未確認）。画面の題と C の欄の札は、この印を共有の読み手（カメラ用プログラムと同じ）で読んで出す。印が無い・読めない時は `unknown` で、未確認として札が出る。決めた後（この校正を使う・未確認のまま使う・やめる）は、撮影した組を有効な条件で合成して撮影の結果として画面に出す。確定した改訂へ `rollback` で戻す道は、既存の道具の決まりどおり同じ profile の改訂の間だけで、再校正の前の改訂へは戻せない（profile が違うため）。再校正の前に戻したい時は、元の間隔に直してもう一度この校正をやり直す。
