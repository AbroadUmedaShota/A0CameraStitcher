# WPD A/B 同時ライブビュー開発用表示 (#330)

開発時の本人指示「いちいち止めないで良いので、2台同時ライブビューまで走りきってください」を本工程の実機実施承認とする。既存のA/B登録を使い、同一PC上のD810二台に独立したWPD接続を持つ開発用プレビューに限定する。従来の一台Live制限およびWPD session上限はこの工程だけ二台へ拡張する。ADR-0036全体の承認、映像Cの合成、製品への統合、撮影、設定書き込み、カード操作を意味しない。Nikon SDKは使わない。

ADR-0038で改定（Accepted、#416）: この開発用プレビューの中で、CAM-Aの露出の設定（露出モードをMにする・ISO感度自動制御をOFFにする・ISO感度・シャッター速度・絞り）をCAM-Bへ写す書き込みを、ADR-0038の段Bとして認める。書き込みはライブビューのgateを広げず、専用のgateだけが通す。ADR-0038の段Bの前提条件は、実装と偽の本体の試験を始める前、mainに入れる前、実機に書く前の3つの時点に分かれている。書き込みの経路は`A0_BUILD_WPD_DUAL_PREVIEW`とは別の既定OFFのbuild optionの内側に置き、実機に書く前の前提条件（AGENTS.mdの改定、段Aの実機の読み取りでのcodeの確定ほか）が揃うまで、このプレビューは実機の設定を書かない。段Bの節（gate、記録、撮影の停止と解除）は実装の変更で足す。

SDKなしの既存buildに `-DA0_BUILD_WPD_DUAL_PREVIEW=ON` を指定し、`cmake --build build/reference --config Release --target A0CameraStitcher.WpdDualPreview --parallel 1` でビルドする。BUILD_TESTINGも必要。既定はOFF。

実行例: `build/reference/Release/A0CameraStitcher.WpdDualPreview.exe --seconds 60`。`--seconds 0` はウィンドウを閉じるまで表示する。Escまたは閉じる操作で両側停止処理を始める。描画は各側の最新フレームだけ、2秒以上更新が途切れた映像は非表示とする。

再起動用に `powershell -ExecutionPolicy Bypass -File scripts/Start-WpdDualLivePreview.ps1` も用意した（既定は閉じるまで表示）。取り付けの向きは `-MountOrientation normal|rotated-180` で選べる（[WPD_PREVIEW_MERGE.md](WPD_PREVIEW_MERGE.md) の #361 の節）。実カメラ制御アプリを同時起動しないこと。

operator-session-wide HardwareProcessLeaseを列挙開始前から両workerの終了まで保持する。列挙順でA/Bを割り当てず、既存のWPD serial digest登録に照合し、実接続後にも再確認する。workerごとにCOM MTA / IPortableDeviceFTM / WIC decoderを持つ。WPD送信直前にStart(0x9201)/Frame(0x9203)/Stop(0x9202)およびREAD/ENDだけを許可し、取得は#329の上限・最終MTP応答検証を使う。D810の384byteヘッダー後のJPEGを厳密に検査し、WICで最大2048x2048へ制限してメモリ内で復号する。実画像ファイルは書かない。

一方が失敗したら両方を止め、自動再接続しない。Startの結果が不明でもStopを一度だけ試み、Closeを確認する。同期SendCommandの12秒停滞時は別threadからCancelし、workerが閉じるまでleaseを解放しない。WPDのOpen/identity取得とCancel自体が返らないドライバー障害には強制killで安全を偽らず、プロセスがleaseを保持したまま残る限界がある。captureへの切り替え機能は含まない。

匿名ログに取得数、実際に描画した更新数、画像内容が変化した回数、fps、両映像取得期間の重なり、Start/Stop/Closeの成否を残す。単なる転送成功や静止画像表示を二台ライブ成功と扱わない。実機結果は開発状況記録へ追記する。

開始前に読み取り専用GetDevicePropValue(0x1015)でLiveViewStatus(0xD1A2)およびLiveViewProhibitCondition(0xD1A4)だけを診断する例外を送信allowlistへ追加。任意のproperty読み取りや書き込みは許可しない。両台のidentityと事前状態確認が済むまで、どちらのStartも送らない。0x20は公開MIT実装のbit 5（最小絞り警告）に対応する。初回実機ではBがこの理由で拒否し、本人による絞りリング調整後に解除された。ニコン公式の[fEE案内](https://nij.nikon.com/support/faq/products/article?articleNo=000059982)も参照。

開発時、30秒実機run 3合格: A=755取得 / 456描画 / 約25.80fps、B=747取得 / 458描画 / 約25.56fps、同時取得期間29.190秒。両側Start/Stopの最終MTP=0x2001、両側Close成功、exit 0。A/B両方で内容変化も観測した。取得画像は保存せず、匿名ログはignored build/reference配下だけに保存。これは開発用ネイティブpreviewの達成であり、既存OperatorShell製品UIへの統合や映像Cの合成は未実装。

最終ビルドの15秒run 4も合格（A358/B356取得、A223/B220描画、同時期間14.151秒、Stop/Close成功）。Release/Debugの3/3関連CTestも合格。自動計測はGDI描画更新と転送・復号成功を証明し、画面の目視受入や長時間耐久を代替しない。

## 開発時 次工程の追加

所有者の次の依頼に基づき、この初期表示に [A/B撮影・PC保存](WPD_STILL_CAPTURE.md) と [未校正C・自動候補・手動微調整](WPD_PREVIEW_MERGE.md) を追加した。上記の初期版の「撮影/Cなし」という制限は履歴であり、追加した開発用経路の範囲は各文書に従う。通常起動で自動撮影/自動フォーカスは行わない。最終製品の承認profileゲートは変更しない。正常停止は送信済みの一枚を元のdeadline内でdrainし、新規frameを開始しない。最新実機結果・未達は開発状況記録を参照。

### #337 開始前readinessと再起動時の拒否

Start前にも既存のDeviceReady（0x90C8）を、Startと共通の10秒deadline内で確認する。準備応答は匿名の `start_ready` へ記録し、0x2001以外ではStartを送らない。問い合わせるのはreadinessのみで、Start本体を再送せず、設定write・撮影・focus・自動再接続も行わない。参照先は既存NOTICEと同じ固定commitの [NikonBase.StartLiveView](https://github.com/dukus/digiCamControl/blob/a95ee52bbc1e192a7d1da038f3af6561b185d312/CameraControl.Devices/Nikon/NikonBase.cs#L1758-L1774)。

今回の再起動では両側の事前status/prohibitionが0、両側readinessも0x2001だったが、CAM-AのStartだけ0x2019を返した。したがってreadiness追加だけで問題が解消したとは扱わない。CAM-B Startと両側Stop/Closeは成功、取得/描画/撮影/focusは0。両側を閉じた状態でA本体のLv表示可否を所有者に確認しており、現在のA/B/C起動は未達。これを#335の約10分後の終了と同じ原因とは断定しない。

### #437 狭い窓でのボタンの並べ方

窓の幅に合わせてボタンを折り返す。幅 約 1000 px の縦長の画面でも、既定の構成の全ボタン・状態の欄・映像（A・B・C）が client 幅 1000 で見えて、互いに重ならない。幅 1400 以上では、ボタンの並びと位置は固定の座標で並べていた時と同じで、下半分のボタンの行だけ 36 px 下がる（点検の状態の欄に専用の高さを取ったため）。

- 並べ方は `a0/phase0/experimental/preview_button_layout.hpp` の純粋な関数 `FlowButtons` が決める（窓・時計・ファイルを持たない）。ボタンの一覧（幅と前のボタンとの間隔）を渡すと、左から並べて入らなければ次の行へ移り、右寄せのボタンは右端から別の行に並べる。ボタンを足す時は、その組の一覧（`PaneButtonItems`、`LowerButtonItems`）に 1 項目と、窓を動かす `LayoutButtons` に 1 行を足す。
- 各 Live 欄（A・B）は「AF・近くへ・遠くへ・撮影」の 4 つ。欄の幅が足りなければ撮影のボタンが 2 行目になり、その下の状態の文・水準器・映像が 34 px 下がる（`top_shift`）。映像の矩形は `PanePictureRect` 1 つで、描画（`Paint`）と AF 枠のクリックの当たり判定が同じ値を使う。
- 窓の下半分のボタンは「重なり・上下・自動位置合わせ」の 5 つ、「両台撮影」「撮影結果を見る」「継ぎ目の線」、右寄せの 3 つ（拡大確認・ライブ停止・設定を読む）。条件 v3 のライブの合成の位置合わせが動いている時（窓が runtime を持つ時）は、重なり・上下の 4 つ（300〜303）を隠して場所も取らず、5 つ目は「自動調整」の名前で残し、手のボタン 7 つ（320〜326。下の #437 段 2 の節）をほかのボタンの後ろに新しい行から並べる（`LowerButtonItems` の `hand_controls`）。幅が足りなければ行が増え、増えた行の分だけ題・注記・C・撮影結果・設定の表が下がる（`lower_shift`、1 行 36 px）。右寄せの 3 つの左に題が入る余地が無い幅では、題はボタンの全ての行の下に置く。
- C の題の下の注記と、条件 v3 の C の状態の行は、今の窓の幅で文が要る高さまで伸びて折り返す（`PlanLowerRows`。高さは窓が `Paint` と同じ字体で測る）。注記は 28 px、状態の行は 21 px より低くしない。伸びた分だけ向きの行と C の絵が下がり、文が短ければ前と同じ位置に置く。状態の行は省略記号で切らない。
- 点検の状態の欄（下半分の上端から 4〜86 px、高さ 82 px）は、最初のボタンの行（上端から 88 px）より上に収まり、ボタンと縦に重ならない。幅 1000 でも 4 行に収まることは lifecycle の smoke（`worst_height`）が確かめる。
- オプションを有効にした構成（探り `A0_BUILD_WPD_LIVE_CAPTURE_PROBE`、設定の書き込み `A0_BUILD_WPD_SETTINGS_WRITE`）のボタンも同じ仕組みで置く。設定の書き込みの確認・結果の画面（題と各行）は、設定の表と同じく下半分の移動の分だけ下がり、確認の全行が入る最小の窓の高さもその分だけ高くなる（全行が入らない窓では、これまでどおり確認のボタンを出さない）。設定のパネルは上半分にあり、最小幅 1240 以上では各欄のボタンが折り返さないので動かさない。窓なしの検査（`RunSettingsWriteUiSmoke`）が、確認の題・各行・パネルと、見えているボタンが重ならないことを幅 1240〜1920 で確かめる。
- 試験: 配置の計算は `preview_button_layout_contracts`（窓なし、幅 900〜3000。手のボタンがある並びと、`PlanLowerRows` の行の高さも見る）。窓の側は各 smoke の最後に client 幅 1000・1024・1056・1400・1920 で実際のボタンを置き、窓の外・ボタン同士の重なり・映像や文との重なり・状態の欄との重なり・クリックが届くことを確かめる。手のボタンがある並びと無い並びの両方で確かめ、縦長の窓の大きさ 1 つ（題の下の注記が状態の行に重なっていた大きさ）も足した。長い校正名の注記と 3 文の状態の行を `Paint` と同じ字体で測り、箱が文の高さより低くない事、行が重ならない事、C の絵が窓の内にある事も見る（`CheckButtonLayoutAt`）。環境変数 `A0_LAYOUT_SHOT_DIR` に人が置き場を指定すると、その幅の画面の写しを `<幅>.bmp` で保存する。

### #437 段 1 ライブのCの位置を 1 つにし、推定は開始時とボタンの時だけにする

条件 v3 の C（`registration.live` がある時）は、B の位置を 1 つだけ持つ。B の姿勢 6 数と紙面 3 数で、層 2 は含まない。C はこの位置で描き、位置が変わる時は必ず B の表を焼き直してから切り替える（動きが小さくても省かない）。

- 推定が走るのは 2 つの時だけ。窓で最初にライブを始めた時（条件のファイルが前と違う時も 1 回）と、「自動位置合わせ」ボタンを押した時（段 2 から、条件 v3 の時のボタンの名前は「自動調整」）。以前の約 0.5 秒ごとの追従・変化の検出・保てる時間（3 秒）が過ぎると条件の位置へ戻る動き・推定が決まらない時の再試行は無い。推定が決まらなければ位置はそのままで、理由を文に出す。
- 位置が変わるのは 3 つの時だけ。頼んだ推定が確かな位置を返して焼き直しが通った時、条件が変わった時（条件の位置に戻って推定を 1 回頼む）、撮影が JPEG を作った時。映像の内容や時間では変わらない。ライブを手で止めて再開した時は、位置を保ち、新しい推定は頼まない。推定の途中で止めた時だけ、残した頼みを再開の時に 1 回続ける。
- 状態の行（C の上の 1 行目）の文: 「自動合成中です…」→「位置を確定しました（自動・開始時／ボタン）」。決まらなければ「位置を決められませんでした（理由: …）。前の位置のままです（出どころ: …）。模様のある所で「自動調整」を押してください」（段 2 で、文の中のボタンの名前を条件 v3 の時の名前に替えた）。C は目安として描くので、基準内とは書かない。`registration.live` が無い条件では推定を頼まず、ボタンは今までどおり位置の要求として受け付けない。
- 撮影の後、ライブの C はその JPEG が当てた写像（記録の `geometryLevel` の水準の写像、層 2 は除く）で描く。したがって撮影の後のライブの C は JPEG と同じ位置で、残る差は層 2（局所の補正）だけ。作り手との一致は、B の表を `RegisteredDocumentOutputToCamera`（JPEG の B 側を作る関数）に S を掛けた値と比べる試験（`preview_live_registration_runtime_contracts` の `AfterCapture`、`--pair-v3-ui-smoke` で本物の撮影結果を窓の関数に渡した時）で見る。窓が撮影の結果に何をしたかは `C ui_apply_capture source=after-capture level=… <9 数> condition_sha256=… layer_two_dropped=0|1 layer_two_max_px=<数>|unknown applied_to_live=0|1 quality_accepted=0` の 1 行に書く（段 1 の `pair_review_placement` の行の名前を替えた）。9 数は、書いた直後にファイルから読み直した報告の `level.mapping` から、ライブの行 `C live_placement` と同じ関数 `LivePlacementFields` で書く。撮影の側の行（`pair_review_*`）も読み直した報告から書く（下の段 2 の節）。段 1 では JPEG の位置は変えなかった。段 2 で、JPEG がライブの確定した位置を使う場合ができた。
- 撮影の後の文は、ライブの C が撮影の前の位置から動いた量を言う（G1・G2 の時「撮影の後の自動調整で位置を確定しました（G1）。撮影の前のライブの位置から継ぎ目で最大 N px（JPEGの画素）動かしました。今のライブのCはJPEGと同じ位置です」。N が 0.05 未満なら「撮影の前のライブの位置から動いていません」）。N は撮影の前に描いていた位置と今の位置の継ぎ目での距離で、今のライブの C と JPEG の差ではない。測り方は報告 v9 の `seamDifferencePx` と同じ 1 つの関数 `SeamDifferencePx`（`a0/m2/experimental/confirmed_position.hpp`。出力の継ぎ目の列で、行 0・32・64… と最後の行の、2 つの写像の距離の最大、出力 px）。層 2 があれば「JPEGの局所の補正（最大 M px）はライブのCには出ません」を足す。M は記録の `registration.parallax.summary.max_shift_px`（層 2 の出力 px での最大の移動量）で、層 2 を持つ写像の時だけ使い、数が使えない時と 0.05 px 未満の時は数を出さずに「局所の補正はライブのCには出ません」とだけ言う。水準が G3・G4 の時は「撮影の後の自動調整では確かな位置が出ませんでした。JPEGは目安の位置（G3）で作りました。ライブのCもその位置へ移しました」（G4 は「条件の位置」）と言い、動いた量は括弧に入れる。水準が `confirmed` の時は「ライブで決めていた位置で JPEG を作りました（撮影の後の自動調整では位置を決められませんでした）。ライブの位置は変えていません」と言う（下の段 2 の節）。N と M はログにも出る（ライブ: `C live_placement_after_capture … seam_difference_px=N`、層 2 は撮影の側の行と同じ書き方の `layer_two_dropped=0|1 layer_two_max_px=<数>|unknown`）。ログの数は報告と同じ書き方（`LivePlacementNumber`。有効数字 17 桁、有限でない数だけ `nan`）。別の条件で作った JPEG の写像は、ライブの位置にしない。
- 保証できない事: ライブの 1 画素は撮影の画素より粗く、ライブで合って見えても JPEG の継ぎ目の細かいずれは見えない。撮影の前のライブの位置と JPEG の位置は、原寸の推定が確かなら違い、撮影の後のライブの C はその JPEG の位置へ動く（撮影の後の文が動いた量を出す）。撮影の後に残る差は層 2 だけ。ライブの映像と撮影画像の対応（S）は ※未検証（#309）のまま。
- C の位置を条件・プロファイル・継ぎ目の列に書き戻さない。段 1 では JPEG の合成の写像にも渡さなかった。段 2 から、条件 v3 の両台撮影は、窓が描いている位置を JPEG の段の候補として値で受け取る（書き戻しではない。下の段 2 の節）。
- 位置を持つ純粋な部品は `a0/phase0/experimental/live_placement.hpp`（窓・時計・ファイルを持たない）。ワーカー（`live_registration_runtime.hpp`）はそれを動かし、焼き直しと文を扱う。`live_registration_tracker.hpp` は本番の経路から使われなくなった（単独の部品としては残してあり、試験もある）。
- 試験: `preview_live_placement_contracts`（部品。時間・フレームで動かない事、頼んだ回数だけ頼まれる事、撮影の結果が写像と同じ事）、`preview_live_registration_runtime_contracts`（ワーカー。推定の呼び出しが開始時とボタンの回数に等しい事、位置の切り替えで必ず焼き直す事、撮影の後の B の表が JPEG の写像と一致する事）、`preview_live_registration_estimator_contracts`、`preview_live_registration_display_contracts`、`preview_live_c_ui_contracts`（窓の流れ: 開始 → 確定、ボタン、撮影の後、再開、条件の変更）。

### #437 段 2 ライブの確定した位置を JPEG にも使い、手で動かせるようにする

条件 v3 の C を描いている B の位置（確定した位置。B の姿勢 6 数と紙面 3 数、層 2 は含まない）を、両台撮影の JPEG の合成にも渡す。手で直した位置は、JPEG にも同じだけ効く。決まりは `docs/DECISIONS.md` の ADR-0046、報告 v9 の欄は `docs/design/fixed-composite-registration-formats.md` の 4.13。

- 位置が変わるのは 4 つの時だけ。頼んだ推定の結果が描けた時、手の押下が描けた時、撮影が JPEG を作った時、条件が変わった時。映像の内容や時間では変わらない。推定を頼む時は段 1 のまま（開始時と「自動調整」のボタン）。
- 手で動かせるのは面内の 3 つ（継ぎ目に沿う左右、上下、光軸まわりの回り）。量は撮影の出力の画素と度で、刻みは左右・上下が 12 px と 4 px、回りが 0.2° と 0.05°。傾き・高さ・紙面は動かさない。手の位置は、手で直す前の位置に、入れた量の合計を 1 回で解いて足した物で、押すたびに前の値へ積み上げない。量は最小の刻み（4 px・0.05°）の整数の数で持ち、「ちょうど 0」はその数で決める。`registration.live` が無い条件 v3 でも手で動かせる（手の押下は推定を使わない）。
- 手の押下を断る時（位置は変えない）: 結果の姿勢が条件の `registration.envelope`（位置・回り・傾き・高さ）の外（端の値に丸めて通す事はしない。紙面の範囲は見ない）、結果の写像が安い検査（継ぎ目が重なりの内、出力の端が覆われる）に落ちる、式が解けない、ライブがこの位置で描けていない（止めている間、止める途中、焼き直しが済む前、焼き直しが落ちた後）、両台撮影を頼んでから結果を当てるまで。範囲の外の自動の位置からは、結果が範囲の内に入る押下だけを受け付ける。
- 手の押下は、走っている推定の結果と、残していた推定の頼み（ライブを止めた時に残した物を含む）を取り消す。押下を確かめている間に推定の結果が届き、描かれるのを待っていても、押下が勝ち、その結果は捨てる。確かめの間に P か、描かれるのを待つ手の位置が変わった時だけ、押下は古い扱い（`stale`）で断る。手の位置は、撮影の後も自動では動かない。入れた量の合計が 3 つとも 0 に戻ると「手で直していない」に戻り、出どころも手で直す前の物に戻る（手で直す前が範囲の外の自動の位置でも戻る）。条件が変わると、手の位置を捨てて新しい条件の位置に戻し、推定を 1 回頼む。
- ライブの推定の結果も、描く前に手の押下と同じ安い検査に当て、落ちた時は決まらなかった扱いにする（理由 `seam-outside-overlap`・`output-uncovered`、検査が投げた時は `position-check-failed`）。ライブを止めた後に終わった推定の結果は、安い検査に当てず、描かず、頼みとして残す（再開の時に 1 回続ける）。ライブを始めた時は、残した頼みの推定より先に、確定した位置で B の表を焼く。
- 両台撮影は、画面に出ている C の絵を描いた表が確定した位置で焼いた表である時だけ受け付ける。受け付けた時は、焼き直しを待っている位置（推定の結果・手の押下）と走っている推定の結果を捨て、描いている位置（機械の `Placement()`・`Serial()`）を値で撮影に渡す。結果を当てるまで、手の押下と「自動調整」のボタンを断る。片方だけの撮影は位置を渡さず、ライブを止めた時と同じ扱いにする。条件のためにライブの C に絵が無い時は今のまま受け付け、位置を渡さない。
- JPEG の段は、渡された位置の出どころで候補が変わる（条件の位置: G1・G2・G3・G4、自動の位置: G1・G2・`confirmed`・G4、手の位置: `confirmed`・G4）。`confirmed` の写像は渡された位置そのもの（層 2 なし）。原寸の推定は自動の位置の時は今までどおり先に使い、手の位置の時は使わずに差を測るだけ。撮影の推定の始め・事前分布・範囲の基準は条件の p_b のままで、渡された位置は入らない。位置の条件の SHA-256 が撮影の時に読んだ条件と違えば、位置は使わない。
- 撮影の後の位置: 段が `confirmed` なら位置も出どころも通し番号もそのまま。手の位置で G4 に下がった時も手のまま。自動の位置で G1・G2・G4 なら JPEG の写像（層 2 を除く、出どころ `after-capture`）。
- 報告は v9。`confirmedPosition`（9 数、出どころ、手で直す前の出どころ、通し番号、条件の SHA-256、手で入れた量）と `confirmedPositionCheck`（`used` と、原寸の推定が当たった時の継ぎ目での差 `seamDifferencePx`）を持つ。撮影した原画像から測った B の位置が範囲の外なのに確定した位置で作った撮影は、警告 `estimate-beyond-envelope`（unverified）が付き、判定は「基準内」にならない（not-judged）。手で直した事、ライブで決めた事は、品質の証拠にも不合格の理由にもしない。報告は書いた直後にファイルから読み直し、撮影の後の状態の行・撮影の側のログ・撮影の後の位置は読み直した記録から作る。読み直せない報告は合成が作れなかった扱いで、報告の無い JPEG を消し、原画像は残し、位置は当てない。
- 継ぎ目での差の測り方は 1 つ（`SeamDifferencePx`）。画面の撮影の後の N、ライブのログの `seam_difference_px=`、報告の `seamDifferencePx` は、どれもこの関数から出す。ログの 9 数と差は、報告と同じ書き方（有効数字 17 桁）。
- 保証できない事: ライブの C の 1 画素は撮影の出力の約 11.5 px（ライブの枠の幅を 640 とした時。※仮定）で、ライブで合って見えても JPEG では約 6 px までずれうる（※推定）。4 px の刻みはライブの約 0.35 画素で、押してもライブではほとんど動いて見えない。1 px の精度を言えるのは原寸のゲートだけ。ライブの映像と撮影画像の対応（S）は ※未検証（#309）のまま。
- 窓のボタン: 条件 v3 でライブの合成の位置合わせを始められた時（窓が runtime を持つ時。`registration.live` が無い条件も含む）は、下半分のボタンの後ろに新しい行から手のボタン 7 つを出す。320「← Bを左へ」、321「Bを右へ →」、322「↑ Bを上へ」、323「Bを下へ ↓」、324「↺ 反時計回り」、325「時計回り ↻」、326 は刻みの切り替えで、押すたびに「刻み: 粗い（12 px・0.2°）」と「刻み: 細かい（4 px・0.05°）」が入れ替わる（始めは粗い）。矢印と言葉は、C の上で B の絵が動く向き。この時、未校正の合成の重なり・上下の 4 つ（300〜303）は隠し、推定のボタン（304）は「自動調整」の名前で残す（条件 v3 を読んだ時の名前。条件が無い時・v1・v2 は「自動位置合わせ」のまま）。手のボタンを押せるのは、ライブが動いていて、C が登録済みの合成で描かれている時だけ（`HandControlsUsable`）。定義は `live_placement_controls_ui.hpp`。
- 撮影を始める所: 両台撮影を受け付けると、窓はライブを止めた後に `StartCaptureWorker`（`wpd_dual_preview_ui.hpp`）で撮影の働き手を始め、頼んだ時に描いていた位置を値で渡す。片方だけの撮影と校正の見本の撮影には位置を渡さず、そこで位置の凍結を解く。撮影の結果は `ApplyOrEndCapture` が当てる。
- 押下の流れ: 押下を窓のスレッドでは確かめない。確かめ（範囲と安い検査）は原寸の出力の全体を調べるので、押してから C が動くまで少し間がある。確かめは枠（原寸の画像）を確保せず、複数のスレッドで出力を調べる（数は `live_placement_controls_ui.hpp` の `kWindowCheckScanThreads`。答えはスレッドの数によらない）。確かめは別のスレッドで 1 本ずつ走り、ライブの推定の結果の確かめと同じ門を通るので、同時に 2 本は走らない。確かめの途中に来た押下は捨てずに量を足しておき、確かめが通ってその位置が画面に描かれた後に、足した合計を 1 回だけ確かめる。窓が通した手の位置がまだ画面に描けていない間（描く順番を待つ間と、確定した位置に置き換わって絵がまだ追い付いていない間）に来た押下も同じで、確かめを始めずに待たせる（窓は「窓が通した手の位置がまだ描けていない」印を持ち、確かめが通った時に立て、描けた時・両台撮影の頼み・「自動調整」の受け付け・セッションの始めで下ろす）。待たせるのはこの間だけで、推定の結果・撮影の結果・セッションの始め・表の置き直しなど手の押下ではない理由で画面が確定した位置で描けていない間は、待たせず機械が「描いている途中です」で断る（前の絵を見て押した量を、見ていない位置の上に積まないため）。描かれるのを待つのは 5 秒まで。描かれなければ、足した分は入れずに理由を言う。確かめが断った時は、足していた分も入れない。押している間に位置（P か、描かれるのを待つ手の位置）が変わって断られた確かめは、量を足し直して 3 回まで確かめ直す（確かめの間に推定の結果が届いただけなら断られない。描けていない絵に当たって断られた確かめのうち、確かめを始めた時に画面が P で描けていなかった物と、その間に P が別の物に替わった物は、確かめ直さず断る）。「自動調整」は、確かめが走っている間・押下が待っている間・窓が通した手の位置がまだ画面に描けていない間（描く順番を待つ間と、確定した位置に置き換わって絵がまだ追い付いていない間。焼き直しが落ちている時を除く）は受け付けず、「手で動かしている途中です。動き終わってから押してください」と言う（押した分は全部入り、推定は頼まない）。この文は、手の動きが終わる（確かめが済み、その位置で画面が描ける。焼き直しが落ちた時は、描けていなくても終わった扱い）まで残す。ライブを止めた時は、足していた分を捨て、そう言う（止めた行にも数を足す）。両台撮影を頼んだ時は、確かめの途中の押下と足していた分と、確かめが通って描かれるのを待つ押下を撮影に入れず、画面に描かれている位置ですぐ撮る。その数は、ボタンの上の状態の文（`capture_status`。ライブを止めている間も描かれる）に、頼んだ時と撮影の結果の行の先頭に出す。片方だけの撮影を頼んだ時も、待っていた押下は入れず、その数を同じ行に出す。片方だけの撮影は位置を凍結しないので、走っている確かめの押下は入る。両台撮影は確かめの終わりを待たず、画面に描かれている位置を渡す。待つ時間と確かめ直す回数は `live_placement_controls_ui.hpp` の `kHandRunWaitLimit`・`kHandStaleRetries`。
- 状態の行（C の上の 1 行目。長い時は折り返す）: 手の位置は「手で直しました（Bの絵の動き 左右 右へ 12 px・上下 0 px・回り 0°、撮影の画素。合計）。この位置で撮影します。自動で測り直すには「自動調整」を押してください（手で直した位置は置き換わります）」の形で、続けて「ライブの 1 画素は撮影の約 N 画素に当たります。細かく合わせる時は、撮影してから「拡大確認・再Merge」で見てください」（N は描いている表から出す）。確かめの間は「押したことを受け付けました。位置を確かめています…」（続けて押した時は「（続けて押した N 回分は、確かめが終わってからまとめて入れます）」を足す）。確かめが走っておらず、窓が通した手の位置が画面にまだ描けていない間［描く順番を待っている間と、確定した位置に置き換わって絵がまだ追い付いていない間］に押した分は、確かめを始めずに「押したことを受け付けました。前の位置を描き終えてから、まとめて入れます（N 回分）」と言って待たせ、画面が確定した位置で描けてから、待った分の合計を 1 回で確かめる。手の押下ではない理由で確定した位置で描けていない間と、描けない状態が続く間［焼き直しが落ちた時］は待たせず、機械の断りの文を出す。描くのを待つ間は「手で直した位置を描いています…」。合計が 0 に戻った時は「手で動かした量が 0 に戻ったので、手で直す前の位置に戻しました。撮影の後の自動調整で位置が変わることがあります」、条件が変わって手の位置を捨てた時は前に「固定の合成条件が変わったので、手で直した位置を捨て、新しい条件の位置に戻しました。自動調整を 1 回行います。」を付ける（新しい条件に `registration.live` が無い時は「自動調整を 1 回行います。」を付けない）。撮影中は「撮影中は位置を動かせません。撮影が終わると動かせます」。画面がまだ確定した位置で描けていない時は前に「ライブの合成は、まだ確定した位置で描けていません。描き終わるまで、撮影と手の操作は少し待ってください」を付ける。焼き直しが落ちた時は「推定した位置ではCを描けませんでした。直前に描けた位置のまま表示しています」（手の位置では「手で直した位置ではCを描けませんでした。直前に描けた位置のまま表示しています」、撮影の JPEG の位置では「撮影JPEGの位置ではCを描けませんでした。直前に描けた位置のまま表示しています」）。
- 撮影の後の状態の行: 手の位置で作った時は「手で直した位置で JPEG を作りました。ライブは手で直した位置のままです」、手の位置が安い検査に落ちて G4 で作った時は「手で直した位置では継ぎ目が重なりの外に出るか出力の端が覆われないため、JPEG は条件の位置で作りました。ライブは手で直した位置のままです」、自動の位置で `confirmed` の時は「ライブで決めていた位置で JPEG を作りました（撮影の後の自動調整では位置を決められませんでした）。ライブの位置は変えていません」。撮影の側の状態の行（保存した JPEG の下の行）は報告から作り、「手で直した位置で JPEG を作りました（自動で測ると継ぎ目で最大 N px 違います）」（測れなければ「（自動では測れませんでした）」）、「ライブで決めた位置で作りました（撮影の後の自動調整では位置を決められませんでした）」などを言う（`docs/WPD_STILL_REVIEW.md` の画面の状態の行）。
- 断った時の文: 断りの文と、押下・撮影の知らせは、状態の行の前に付ける。次に確かめを始める押下、両台撮影の頼み、「自動調整」の押下で置き換わるまで残し、ライブのセッションを始めた時に消す。描いている途中の 2 つの断り（手の押下の「位置を画面に描いている途中です。描き終わるまで少し待ってから押してください」と、両台撮影の「ライブの合成がまだ確定した位置で描けていないので、撮影できません。少し待ってからもう一度押してください」）は、画面が確定した位置で描けた時にも消す。推定が頼まれている間か走っている間に「自動調整」を押した時は、知らせを足さず、前の知らせも残す（状態の行が「自動合成中です…」と言う）。推定を取り消して通った押下の知らせは「自動調整の途中だったので、その結果は使いません。手で直した位置を優先します」、結果が条件の位置になった押下の知らせは「手で動かした結果が条件の位置に戻ったので、手で直した印は消えます」。範囲の端は「範囲の端です。これ以上は動かせません（超える項目: …）。設置が動いた時は、校正の取り直しが要ります。位置は変えていません」、範囲の外の自動の位置からは「今の位置は範囲の外で、この押し方では範囲の内に入りません。範囲の外の位置を直すのは「自動調整」か校正の取り直しです。位置は変えていません」、継ぎ目は「この位置では継ぎ目が重なりの外に出るため、動かせません。位置は変えていません」、描いている途中は「位置を画面に描いている途中です。描き終わるまで少し待ってから押してください」、焼き直しが落ちたままは「ライブの合成がまだ確定した位置で描けていないので、位置を動かせません。「自動調整」を押すか、ライブを止めて再開してください」。続けて押した分も反映しなかった時は、断りの文に「。続けて押した N 回分も反映していません」を足し（待たせた押下をまとめた確かめが断られた時は、その確かめが持っていた分も数える）、撮影の頼みで捨てた時は「撮影を頼んだので、確かめの途中だった手の押下は捨てました。位置は撮影の前のままです」。待たせた押下を確かめる前に捨てた時は、ライブを止めた時・描けるのが 5 秒の内に間に合わなかった時・セッションを始めた時が「押した N 回分は反映していません。この分では位置を変えていません」（ライブを止めた時は「。「ライブ再開」を押してから、もう一度押してください」を足し、止めた行にも同じ文を足す。間に合わなかった時は前に「位置を画面に描いている途中です。描き終わるまで少し待ってから押してください。」を付ける）。「自動調整」を、確かめが走っている間・押下が待っている間・窓が通した手の位置がまだ画面に描けていない間に押した時は受け付けず、「手で動かしている途中です。動き終わってから押してください」と言う（待った押下は捨てず、確かめが終わってから全部入る。推定は頼まない。焼き直しが落ちている時は、落ちた時の文が「自動調整」を押すよう案内するので受け付ける）。この文は、手の動きが終わる（確かめが走っておらず、待つ押下も描かれるのを待つ位置も無く、画面が確定した位置で描けている。焼き直しが落ちた時は、描けていなくてもここで消える）まで残し、その間に通った確かめは知らせを替えない。文が出ている間にもう一度「自動調整」を押した時は、文をそのままにしてログだけを書く（動きが終わった時に出す知らせも消さない）。通った確かめが言うはずだった知らせ（推定を取り消した・条件の位置に戻った）は、動きが終わった時に出す。「自動調整」を受け付けた後に押した物は、今まで通り通れば推定を取り消す。両台撮影を頼んだ時に、まだ位置に入っていない手の押下（確かめの途中・待っている・描かれるのを待つ位置）があれば、撮影に入れずに画面に描けている位置で撮り、ボタンの上の状態の文に、頼んだ時は「（撮影の直前に押した手の押下 N 回分は、入れずに撮ります）」、撮影の結果の行の先頭に「撮影の直前に押した手の押下 N 回分は入っていません。JPEG とライブは、撮影の前の位置のままです」を出す。片方だけの撮影では、頼んだ時の行は同じで、結果の行の先頭は「撮影の直前に押した手の押下 N 回分は入っていません」だけ（片方の撮影は位置を使わず、走っていた確かめの押下は入るため）。撮影の間にライブの停止が捨てた押下も、この数に足す。撮影が位置を持っていて確かめがまだ走っている間の押下は、待たせず「撮影中は位置を動かせません。撮影が終わると動かせます」で断る。待たせる合計が数の範囲を超える押下は、「これ以上は動かせません（入れた量が大きすぎます）。位置は変えていません」を出す（前はログだけだった）。両台撮影の断りは「ライブの合成がまだ確定した位置で描けていないので、撮影できません。少し待ってからもう一度押してください」（焼き直しが落ちたままなら「…撮影できません。「自動調整」を押すか、ライブを止めて再開してください」）。文の正本は `live_registration_display.hpp`。
- ログ: 押下ごとに `C ui_live_hand button=left|right|up|down|turn-counter-clockwise|turn-clockwise step=coarse|fine delta_seam_dx_counts=… delta_seam_dy_counts=… delta_rotation_counts=… check_running=0|1 awaiting_draw=0|1（窓が通した手の位置が画面に描けていない） route=start|queue|refuse-capturing queued=… quality_accepted=0`（待たせた時は `queued=` が待っている回数、範囲で断った時は `queued=refused-range`、撮影中に断った時は `queued=refused-capturing`）、待たせた押下の合計を扱う時は `C ui_live_hand_queue_run presses=… delta_*_counts=… sum_is_zero=0|1 quality_accepted=0`（合計が 0 なら確かめず、`sum_is_zero=1`）、確かめが描く前の絵に当たって断られ入れ直す時は `C ui_live_hand_overtaken result=stale|not-drawn presses=… retry=… quality_accepted=0`、確かめを始めずに捨てた時や断られた確かめが数の分だけ持っていた時は `C ui_live_hand_presses_dropped reason=live-stopped|capture|not-drawn-in-time|session-begin|<断りの符号> presses=… quality_accepted=0`（`capture` は、両台撮影に入れなかった確かめの途中の押下・待っていた押下・描かれるのを待つ位置の押下の数、片方だけの撮影では待っていた押下の数）、刻みの切り替えで `C ui_live_hand_step_size=coarse|fine`。確かめの結果は `C live_hand_step result=accepted|not-configured|capturing|stopped|not-drawn|zero|range|envelope|cover|unsolvable|error|stale delta_*_counts=… total_*_counts=… … quality_accepted=0`（受け付けた時は `returned_to_base=` `condition_position=` `withdrew_estimate=`、範囲で断った時は `exceeded=`、安い検査で断った時は `seam_covered=` `output_covered=`）。撮影の頼みは `C live_capture_request admission=accepted|not-configured|already-capturing|not-drawn`（受け付けた時は `serial=` `source=` `dropped_pending=0|1` `dropped_estimate=0|1`）、「自動調整」は `C ui_live_estimate_requested=1 result=accepted|capturing|busy|hand-busy`（`hand-busy` は確かめが走っているか押下が待っているか窓が通した手の位置がまだ画面に描けていない時で、`presses_waiting=` `awaiting_draw=0|1`（窓が通した手の位置がまだ画面に描けていない）を続ける）。位置の行は `C live_placement serial=… source=… <9 数> condition_sha256=… drawn=1 reference_camera=CAM-A target_camera=CAM-B`（手の位置の時は続けて `base_source=… manual_seam_dx_px=… manual_seam_dy_px=… manual_rotation_deg=…`）。撮影の側の行 `pair_review_confirmed_position …` は読み直した報告から書き、欄の並びはライブの行と違う（書式の文書 4.13.6）ので、突き合わせは欄の名前で行う。`delta_*_counts` は最小の刻みの数、`manual_*` は出力 px と度の値で、どちらも条件の手直し（`manual-adjustment`）と同じ符号: 画面の向きとは逆で、`manual_seam_dx_px` が正なら C の上で B の絵は左へ、`manual_seam_dy_px` が正なら上へ、`manual_rotation_deg` が正なら反時計回りに動く。報告 v9 の `confirmedPosition.manualEntered`（`seamDxPx`・`seamDyPx`・`rotationDeg`）も同じ符号で、画面で「左右 右へ 12 px」と出た量は、ログの `manual_seam_dx_px` と報告の `seamDxPx` では −12。ログの文字列の欄は制御文字を空白にして書く（`LiveLogSafeText`）。
- 窓の試験: `--live-c-ui-smoke`（`preview_live_c_ui_contracts`。描いた絵で各ボタンの向きを、取付が通常の時と 180° 回した時の両方で、刻みの切り替えと文、合計が 0 に戻る流れ、確かめが同時に 2 本走らない事、続けて押した分を 1 回でまとめて確かめる事、前の押下が画面に描けるまでに押した分（描く順番を待つ間・置き換わって絵が追い付かない間・確かめが走る間）を待たせて 14 回の連打がビットで合計と同じ位置になる事、撮影の結果を当てた後の描く前の押下が待たされず断りの文で断られ描いた後も効かない事、「自動調整」が確かめの間・待ちの間・描かれるのを待つ間・手の位置に置き換わって絵が追い付かない間に受け付けられず押下が全部入って推定が頼まれない事（窓のボタンの道で、画面の鍵を持ったまま固まらない事を含む）とその断りの文が手の動きが終わるまで残る事（もう一度押しても、動きが終わった時の知らせが消えない事）、待たせた押下がライブの停止・両台撮影・片方だけの撮影・セッションの開始・条件の変更の後に効かない事とその時の文・ログ・撮影（頼んだ時・成功・失敗・安全な終了を確認できない時の結果の行）とライブ停止の行、確かめの途中に機械が動かされて断られた確かめが入れ直される事（描けていない絵に向けて始めた確かめは入れ直さない事）、断られた確かめが足した分も捨てる事、確かめの途中の撮影の頼みが確かめを待たずに位置を渡す事（確かめは試験が止めておき、時間ではなく窓の状態で見る）、確かめの途中のライブの停止と再開、描けていない間の両台撮影の断り、描かれるのを待つ押下を撮影が捨てた時の文とその後の押下の断りの文、知らせが消える時と足さない時、手の押下の検査とライブの推定の検査が同じ門を 1 本ずつ通る事、推定の位置に本物の安い検査が繋がっている事）、`--pair-v3-ui-smoke <rig profile v2 の fixture のフォルダ>`（`preview_pair_v3_ui_contracts`。手の位置での撮影を `StartCaptureWorker` から `ApplyOrEndCapture` まで通し、段が `confirmed`、ファイルの報告の位置が頼んだ時に描いていた位置とビットで同じ、手の確かめの途中に頼んだ撮影でも報告の位置が頼んだ時の位置で、その押下が位置を動かさない事と、撮影の働き手を始めた時の行が入れなかった押下の数を言う事、ライブの行と撮影の側の行の `serial`・`source`・`base_source`・2 台の名前・9 数・手の量 3 つ・`condition_sha256` の字面の一致、窓の写しから撮影の行を書かない事、読み直せない報告の扱い）。
- 位置を持つ純粋な部品は `a0/phase0/experimental/live_placement.hpp`（手の押下、撮影の間の凍結、撮影の結果の当て方）。手の式・範囲の検査・差の測り方は m2 の `a0/m2/experimental/confirmed_position.hpp` と `confirmed_position_check.hpp`。安い検査は、手の押下・ライブの推定の結果・撮影の候補のどれも `a0/m2/experimental/fixed_composite_creation_v3.hpp` の `CheckRegisteredMappingCover` 1 つで、画素を読まず、枠を確保しない（継ぎ目の覆いは原寸の大きさだけで調べる `CanRenderMappedFixedSeamBySize`）。窓のボタンと、窓が runtime に渡す確かめは `live_placement_controls_ui.hpp`。試験: `preview_live_placement_contracts`、`preview_live_registration_runtime_contracts`、`preview_live_registration_display_contracts`（状態の行の文が機械の状態に合う事）、`preview_button_layout_contracts`、`m2_confirmed_position_contracts`、`pair_review_cover_check_contracts`（押下の時・ライブの推定の時・撮影の時の安い検査が同じ答え。枠を確保していた前の作りとも同じ答えで、スレッドの数によらない）、`m2_seam_blend_mapped_contracts`（継ぎ目の覆いの、枠を受ける版と大きさだけを受ける版が同じ答え）、`m2_capture_registration_contracts`、`still_review_registration_contracts`、`pair_review_registration_contracts`、`m2_fixed_composite_registration_text_contracts`、`preview_live_c_ui_contracts`、`preview_pair_v3_ui_contracts`。

### #342 A/B水準器表示

所有者の表示実装指示で、AF操作欄の下に左右/前後の整数参考角度と左右の傾き目盛りを追加した。停止/更新切れ/利用不可時は数値を隠し、精度未検証と大きな前後傾斜の制限を表示する。既存Live Viewヘッダーだけを読み、追加命令・設定変更はない。詳細とカメラなしの描画テストは[水準器表示](WPD_PREVIEW_LEVEL.md)を参照。上記#337は過去の失敗記録で、最新の起動/受信結果は開発状況記録に追記する。

### #335/#337 終了理由の保持と明示的な停止・再開

通常の `--seconds 0` では、カメラ側の終了や開始拒否が起きても両台を停止・切断した後に画面を残す。左右の映像と水準器は非表示となり、中央欄に理由を表示する。有限秒数の試験は従来どおり失敗終了し、CIで待ち続けない。時間の近さだけでタイムアウトと決めず、明示されたMTP 0xA00Bだけを「カメラ側でライブビューが終了」と分類する。HRESULT/command status不成功や不正な型の数値を同じ理由に変換しない。

「ライブ停止」は撮影やウィンドウ終了を伴わず、送信済みフレームをdrainして両Stop/Closeへ進む。「ライブ再開」は両workerのjoin後、開いた全sessionのCloseと試行した各Startに対するStop成功を確認できた場合だけ有効になる。片側でも未確認、撮影/保存中、撮影失敗後、終了処理中は無効。開始前に拒否された場合も、Open済みならCloseの確認が必要になる。

再開のクリックでは、同じhardware leaseの下で登録A/Bを再照合し、新しいCamera/channelで開始する。引退済みchannel・古い映像/角度・古いWPD IDの列挙順は使わない。Cの手動位置条件と保存済みJPEGの確認情報は保持する。自動再接続/Start本体の再送/撮影の再試行はしない。過去に失敗したrunは、その後の手動再開が成功しても最終集計で失敗履歴を残す。

`d810_preview_contracts` は明示応答の分類と再開許可条件を確認する。`preview_lifecycle_ui_contracts`（`--lifecycle-ui-smoke`）はカメラを列挙・接続せず、人工的な終了状態を自分の非表示windowへ与え、画面/理由の保持、再開buttonの有効/無効、有限試験の終了を実Win32 eventで確認する。人工のframes等のログを実機実績に数えない。

明示試験 `--seconds 30 --restart-smoke` は、同じbutton経路で二回の停止/手動再開を試す。三sessionそれぞれでA/B取得・描画とStop/Closeを確認する。通常起動では実行しない。撮影/AF/レンズ駆動は0。

所有者が両台の本体c4「ライブビュー」を10分と確認した。過去の598秒台の終了との対応から自動終了設定が有力だが、設定を変えた対照試験前に原因確定や長時間合格とは扱わない。アプリからc4を書き換える処理はない。本体操作で設定を変更する場合は、本人の確認と試験結果を開発状況記録へ残す。

その後の本人の選択は「設定は10分のままで進めてほしい」。したがって本工程は10分設定を維持して、終了理由を確認し明示的に再開する運用とする。無中断表示のための設定変更や自動Startは追加しない。10分後のカメラ側終了は起こり得るものとして扱い、停止・切断の未確認を成功へ変換しない。

`--seconds 720 --camera-end-restart-smoke` は、その実機確認のための明示非撮影試験。単なる経過時間ではなく明示的な0xA00Bを待ち、両workerのjoin・Stop/Close確認後に同じ再開buttonを一度だけ通す。新A/Bと新ライブCの描画で完了する。通常起動にこの動作はない。通信/cleanupの別の失敗なら止め、Startを再送しない。終了した取得sessionの `final_result=FAIL` を残し、別の `camera_end_restart_test_result` と `acquisition_history_passed=0` で復旧試験の結果を区別する。試験中の撮影/AFボタン操作も受け付けない。

Windows WPDの `E_WPD_DEVICE_NOT_OPEN` は、明示的なdispatch/command HRESULTに出た場合だけ通信session切断として表示する。カメラ側の0xA00Bや10分設定とは別に分類し、物理USB抜去・電池等の直接原因を断定しない。停止未確認なら再開は無効のまま。数値の根拠はローカルWindows SDK `PortableDevice.h` の公開identifierであり、Nikon専有資料は使用していない。

Windowsの `HRESULT_FROM_WIN32(ERROR_NO_SUCH_DEVICE)`（0x800701B1）は、別の「Windowsがカメラを利用できない」理由として表示する。明示的なdispatch失敗、または成功dispatch後のcommand失敗だけを分類し、ENDの結果は実際にENDを試行した場合に限る。成功transferやMTP拒否を同じ理由に変換しない。公開Windows SDK `winerror.h` の定数を用い、USB抜去・電池・自動終了等の直接原因や復旧成功を推定しない。従来のStop/Closeと再開禁止条件を維持し、自動再接続や命令再送は追加しない。

Start/Stopは受付ACK後にも同じ10秒deadline内でDeviceReadyを確認し、完了してからstarted/stoppedを公開する。[公開NikonBase](https://github.com/dukus/digiCamControl/blob/a95ee52bbc1e192a7d1da038f3af6561b185d312/CameraControl.Devices/Nikon/NikonBase.cs#L1758-L1785)の前後Readyという順序を照合した限定改善で、Start本体は再送しない。Stopの既存cleanup規則（OutOfFocusはfocusの状態として許容）を維持する。片側の開始失敗に伴って他方の準備待ちを中断した場合は、別の通信故障や期限切れとは区別して `start_interrupted_by_stop=1` を残し、Stop/Closeへ進む。原因がこれで修復したとは扱わず、実機結果を別に記録する。

### #346 通信ライフサイクルの時刻記録

`Log` の既存行の末尾へ `log_sequence`（プロセス内連番）、`log_mono_ms`（Windows起動後のms）、`log_utc_unix_ms`（UTC Unix時刻ms）を追加する。採時と出力を同じmutex内で行い、両workerとwatchdogの記録順を照合する。これはホストで記録した時刻であり、カメラ内の発生時刻や撮影同期ではない。UTCはOSイベントとの照合用だけで、deadlineや停止判定には使わない。以前のログに時刻を後付けしない。

Live workerではOpen、Close、watchdog Cancelの開始・完了とClose/CancelのHRESULTを記録する。送信直前gateを通過したStart/Stopのdispatch開始、および既存の応答検査で失敗したSendCommand境界にはcommand ID・opcode・dispatch/command HRESULT・MTP応答を記録する。成功した毎フレームの追加記録、transfer context・画像・device IDの出力は行わない。既存の通常集計と失敗履歴を保持する。診断専用の別Open/Close経路にLive workerの境界ログがあるとは扱わない。

新しいカメラ命令・再接続・retry・設定writeはない。追加ログは次回の切り分け用であり、既存のDeviceBusyや通信切断の根本原因修正・実機復旧の証拠ではない。

### #337 A単独の開始切り分け

明示 `--isolated-a-start-diagnostics` は、Bとの開始処理の重なりがなくてもAが拒否するか調べる非撮影診断。両登録機の読み取り診断でLive offとCloseを先に確認し、Bのsessionを閉じたままAだけを再Open・identity再確認する。AのLive off/prohibition=0を再確認して既存ControlでStartを一回試みる。BのStart、撮影、focus、設定write、画像保存、自動retryはない。leaseを全Closeまで保持する。通常の二台表示や単眼運用への自動切り替えとは接続しない。

Startが明示0x2019だった場合に限り、Startと同じ10秒deadline内でReadyとLive/prohibitionを読み取る。公開 [libgphoto2のNikon preview処理](https://github.com/gphoto/libgphoto2/blob/v2.5.31/camlibs/ptp2/library.c#L3458-L3465) にはBusy後にも待機する処理がある一方、既存参照のNikonBaseはStart応答を検査している。本ツールはBusyを受付成功にせず、Start再送やフレーム再試行も採用しない。直後の状態観測だけを独自の診断に使い、失敗はFAILのまま保持する。

Start ACK/Ready/Live onをすべて確認できた場合だけ、既存の転送・D810 envelope・WIC検証で一枚のpreviewをメモリ内で復号する。描画/保存や二台Liveの受入には数えない。この成功経路は今回実機未検証。いずれの結果でも試行したStartに対しStopを一度試みCloseし、watchdog/停止未確認を成功に変換しない。継続開発時の初回診断ではAだけのStartでも0x2019、直後Ready=0x2001/Live=0/prohibition=0で、A Stop/Close成功・診断FAIL。根本原因は未確定。

### #337 追加の読み取り状態診断

`--camera-state-diagnostics` は両登録機を再照合し、Live offを要求する。従来の状態に加え、表示エラーD1B2・application mode D1F0・Live selector D1A6・recording media D10Bを各UINT8、露出program 500EをUINT16として読み、Closeする。送信gateはスカラーreadのみを追加許可し、0x1016のproperty writeは拒否する。数値の出典は [PTP_PROTOCOL_REFERENCES.md](../third_party/PTP_PROTOCOL_REFERENCES.md)。エラー/禁止値0でもStart可能の証明にはならない。

単独診断のBusy後観測は元の10秒deadline内で最大約3秒、100ms間隔のLive/prohibition読み取りに限る。Live=0のままという観測と即座のStopを区別するための診断で、Startの再送や成功への変換はない。

継続開発時の独立比較では、別のmanaged WPD clientとWIA `IWiaItemExtras::Escape` 経由でもA Start=0x2019、Ready/Stop=0x2001だった。WIAの通信STALL解除はAPI成功でも直後の通常dual Startを修復しなかった。WPD Common ResetはE_NOTIMPLで未実行。各比較はprivate probeに隔離し、両WPD preflight/Close、登録Aの物理identity照合、同じleaseの下で実施した。WPD/WIAを重ねず、撮影0。Windowsの別APIでも再現するが、カメラ/driver/設定等の根本原因は未確定。

PC-control mode 0/1の明示比較（mode 1後は0復元確認）とWPD event subscriptionの比較も改善しなかった。これらの専用mode、90C2の許可、callbackは通常ソースから撤去し、private証拠だけ保持した。通常アプリへWIA/Reset/control-mode/自動復旧の依存を追加していない。0x90C2はパラメータ0/1とも通常gateで拒否する。

### #337 Busy後に一度だけframeを調べる診断

`--isolated-a-busy-frame-diagnostics` は前記単独診断の明示的な追加実験。両登録機Live off/CloseとA再照合後、A Start一回がtransport成功のMTP Busyだった場合だけ、元の10秒deadline内でReadyを確認してframeを最大一回取得する。根拠は公開 [libgphoto2のNikon preview経路](https://github.com/gphoto/libgphoto2/blob/92171a382f185f617e95cb9acecf2d43688b19ab/camlibs/ptp2/library.c#L3607-L3622) がBusy後もframe取得へ進むという事実であり、そのretry/restart実装は採用していない。

既存のpayload/chunk/read回数制限、END検証、D810 envelope/WIC検証、watchdog、leaseを維持する。データはメモリ内だけ。Start拒否はframeが復号できてもFAILのままとし、通常のStart成功条件を変更しない。channel retired後の追加readを禁止し、Stop/Closeを試みる。撮影/AF/設定write・B Start・画像保存・Start/frame再送はない。

初回実機ではStart2019、Ready2001でもframeは0bytes、END応答がA00B。channel retired、A Stop/Ready/Close成功でFAILだった。したがってこの系列は表示だけの問題ではなく、実際に非Liveという応答が確認できた。新旧exe比較で後にLiveが復帰した系列とは分けて保存する。

### #335/#337 相手側の自動終了をまたぐ停止候補

片側でtransport成功の明示A00Bを得た場合、両workerのtransfer drain後に、まだ正常でstarted・自分は未終了・data channel未retireの相手だけがStop前に自分のLive statusを確認する。未知の通信障害や自動終了応答のない通常停止には適用しない。新sessionは全join後に観測flagをresetする。

新readの受付を最大2秒に制限する一方、各scalar transferとそのcleanupは元のStop 10秒deadline内に収め、より短い期限で正常data phaseを途中Cancelしない。Live0を観測したら待機を終える。Live1なら最大50ms間隔で再確認する。期間を超えたら従来のStop cleanupへ進み、未知値/read失敗は失敗として残す。元deadlineを延長せず、最後は従来のReady→一回Stop→Ready、全Stop barrier後Closeを維持する。追加のStart/自動再開/設定writeはない。

修正前の実機ではB自動終了→相手A再開拒否と、A自動終了→相手B再開拒否が対応し、自動終了したAだけの再開は成功した。これはタイマー境界の競合仮説を支持するが内部原因の証明ではない。候補の実機結果は安定性報告の末尾へ記録する。

### #416 読むだけの設定の表示（段A）

左右の明るさ・色がそろわない原因を、本体を触らずに見るための表示。**読むだけ**で、設定の書き込み（0x1016）・「Aの設定をBへ写す」は含まない。実装は実機未確認（合成の本体での試験のみ）。

**入口**

- `--settings-read-diagnostics`: lease → Discover → A を開く（identityを登録と照合し直す）→ 読む → Close → B を同じ手順。両台を同時には開かない。`settings_read_diagnostics=1 shutter_commands=0 setting_writes=0 live_start_commands=0` を出し、項目ごとに `CAM-B settings_desc code=0x500d mtp=0x2001 type=0x0006 getset=1 form=2 count=N current=0x… first=0x… last=0x…` の形の行を出す。読めない項目は `unavailable reason=<token> mtp=0x…`（本体が返した型が分かれば `type=0x…` も付く）。最後に `settings_compare` 行（項目ごとの値と差）と `settings_read_diagnostics_result=PASS|FAIL` を出す。識別子・device ID・transfer context・生のbytesは出さない。読み取りの表の最後の行（0xD16A）でsessionが止まっても、後ろに「読んでいない行」が残らないので停止の理由は空のままになり、完了（`complete`）と判定されて PASS が出うる（この段Aの読み取りの今の動き。0xD100は0xD16Aの前に読む）。書き込みの経路の読み取りは、最後の行で止まった時もsessionの状態を見て完了としない。
- 画面の「両台の設定を読む」ボタン: 両台のLiveが停止・切断済みで再開できる状態の時だけ有効。押した処理の中でも同じ条件（`CanReadSettings`）を見直す。読み取り中は Live の再開・撮影・フォーカス操作・ほかの設定操作を受け付けない。結果はCAM-A／CAM-Bを並べた表（項目、Aの値、Bの値、差あり／同じ／比較不可）で、Cの表示の場所に出る。「ライブ再開」で表は消える。

**読む項目**（`kD810SettingSpecs`。出典と型の照合は [PTP_PROTOCOL_REFERENCES.md](../third_party/PTP_PROTOCOL_REFERENCES.md)）

| 表示 | code | 型 |
| --- | --- | --- |
| 露出モード | 0x500E | UINT16 |
| シャッター速度 | 0x500D | UINT32 |
| 絞り | 0x5007 | UINT16 |
| ISO | 0x500F | UINT16 |
| ISO感度自動制御 | 0xD054 | UINT8 |
| ホワイトバランス | 0x5005 | UINT16 |
| 測光 | 0x500B | UINT16 |
| 露出補正 | 0x5010 | INT16 |
| ピクチャーコントロール | 0xD200 | UINT16（digiCamControl。本体での型は※未照合） |
| アクティブD-ライティング | 0xD14E | UINT8 |
| （#427で追加）色空間 | 0xD032 | UINT8 |
| （#427で追加）ヴィネットコントロール | 0xD0F7 | UINT8 |
| （#427で追加）自動ゆがみ補正 | 0xD0F8 | UINT8 |
| （#427で追加）高感度ノイズ低減 | 0xD070 | UINT8 |
| （#427で追加）長秒時ノイズ低減 | 0xD06B | UINT8 |
| （#427で追加）HDR | 0xD130 | UINT8（digiCamControl は符号付き。型が違う本体では `type_mismatch`） |
| （診断の行だけ）ISO自動の候補 | 0xD16A | UINT8 |
| （診断の行だけ）Nikon のシャッター速度 | 0xD100 | UINT32 |

名前を付けるのは公開資料で値の意味を確かめたものだけ（露出モード1〜4、WB 1〜7と0x8010〜0x8013、測光1〜4、ISO自動0/1、ピクチャーコントロール1〜6、色空間0/1、長秒時ノイズ低減とHDRの0/1）。それ以外は `raw 0x…` で出す。アクティブD-ライティング、ヴィネットコントロール、自動ゆがみ補正、高感度ノイズ低減は、値の表が本体の系統で違うか出典が1つなので名前を付けない。同じかどうかは、名前でなく生の値で決める。シャッター速度の分数は1/10000秒の値から丸めた表示用の値で、値が10未満の時は分数にせず `n/10000 s` と出す。文字列型の項目は表に入れない。

**#427 比べる項目の広げ方（読むだけ）**

- 行は3種類。固定の10行（`in_table`。書き込みの経路も読む）、広げた6行（`extended`。比べて表に出すが、書き込みの経路は読まず、書かない）、診断だけの2行（0xD100、0xD16A）。表の並びも読む順もこの順で、10行の読み方は今までと同じ。0xD16A は今までどおり最後。
- 足す code は、D810 が返した property の一覧（libgphoto2 の `cameras/nikon-d810.txt`）にある物だけ。code ごとの型・値の出典と、足さなかった code の理由は [PTP_PROTOCOL_REFERENCES.md](../third_party/PTP_PROTOCOL_REFERENCES.md) の「#427」の節。一覧にない code は読まない（本体が知らない property は、sizeが0のbeginの後にENDを拒否してsessionを止めうるため）。
- 1項目が読めない時（型の不一致、begin の拒否、空の答え、END の拒否＝`mtp_rejected_at_end`）は、その行だけが `unavailable` になり、ほかの行と終わり方は変わらない。本体が知らない property のときの形（size 0 の begin のあとに END の拒否）だけは、その行で止まり、後ろの行は `not_read` になる。再送はしない。広げた6行は10行の後ろにあるので、10行はこの場合も今までどおり読める。
- 要約は「一致 N／違う M／読めない K」（画面の状態行と `settings_compare same=N different=M unreadable=K all_match=0|1`）。どちらかの台で読めない行は K に数え、一致に数えない。「左右が全部一致」は、M と K がどちらも 0、両台の読み取りが最後まで終わり、両台を正常に閉じた時だけ出す。読めなかった行が1つでもあれば出ない。
- 比べているのは表の行だけ。色温度（K）の値（WB の行が色温度の種類で両台同じなら、K の値が違っても行は「同じ」になる。K は読んでいない）、ピクチャーコントロールの調整値（輪郭強調・コントラストなど）、プリセットWBの中身、WBの微調整は、この読み取りでは見えず、比べていない（全部一致の文にも書く）。
- 表の行が増えたので、窓の高さに収まらない時は行の高さを詰め、それでも収まらなければ2ブロックに分けて並べる（`LayoutSettingsTable`）。

**送信gate**（`D810SettingsReadGate`。既存の `AllowedD810PreviewRequest` などは広げていない）

- 構造上書けない。0x1016、WITH_DATA_TO_WRITE、WRITE_DATA は形の検査で常に拒否し、書き込みの分岐は置いていない。
- 通すのは 0x90C8（データ相なし・引数なし）、0x1015（引数は 0xD1A2 の1個だけ）、0x1014（引数1個で表のcode）、自分が開いた転送の context に限った READ_DATA と END_DATA_TRANSFER だけ。operation 番号と引数は32 bit全体で比べ、命令の種類（データ相なし／読み取り）も operation ごとに固定する。0x90C7 は通さない。
- 転送が開いている間は、その転送の READ_DATA／END だけを通す（context は gate が begin の応答から持つ）。別の begin、DeviceReady、END の後の READ_DATA は拒否する。transportが例外を返した後は、開いている転送の END を除いて何も通さない。READ_DATA を1回も受けていない、または受けた応答がすべて0 bytes の転送で、END が MTP の応答コードで明示的に拒否された時だけ、gate は Idle に戻る（本体が知らない code の問い合わせで起きる形）。「明示的な拒否」は、dispatch・command とも成功で、応答コードが 16 bit に収まり 0x2002〜0x2FFF または 0xA000〜0xAFFF の範囲にあるもの。0x2019（DeviceBusy）は転送が閉じたとはみなせないので含めない。範囲外の値（0、0xFFFFFFFF、16 bit を超える値など）と、データを1 byte でも受けた後の拒否、HRESULT の失敗、応答コードの欠落、transport の例外では Closed のまま。**END の拒否コードで転送が閉じたとみなすのは推定で、実機では未確認**（実機で END の拒否の後に次の項目の begin が通るかを確かめるまで、この Idle への復帰は仮の扱い）。

**PropDescの解析**（`ParseD810PropDesc`）: PTP標準の構造（code u16、型u16、GetSet u8、既定値、現在値、FormFlag u8、Range=min・max・step／Enum=個数u16と値）、little-endian。長さは計算した値と完全一致（不足・余りとも拒否）、上限4 KiB（※仮）。code は要求と一致、型は表の型と一致（違えば unavailable。合わせ込まない）。文字列型・配列型・64 bit以上は拒否。GetSet は0/1、FormFlag は0/1/2だけ。Range は min ≤ max（符号付きで比較）、step=0 は「書けない」扱い、Enum の個数は1〜1024（※仮）。

**読み取りの流れ**（`WpdSettingsReadSession::ReadAll`）: DeviceReady（Busy 0x2019 の間は50ms間隔で期限まで）→ Live状態 0xD1A2 を読み、0以外なら止める（`live_view_on`）→ 表の全項目の 0x1014。次へ進むのは、本体が明示のMTP応答コードで答えた項目と、空の答えを END が受け入れた項目だけで、`unavailable` として残す。(1) begin の拒否（dispatch・command とも成功で、応答コードが上の「明示的な拒否」の範囲）は `mtp_rejected`。範囲外のコードと 0x2019 は拒否として数えず、止める。(2) begin は成功して context が返り、READ_DATA を1回以上送っても受け取った bytes が0のまま END を送り、その応答が「明示的な拒否」だった場合は `mtp_rejected_at_end`（行に END のコードを残す）。READ_DATA を1回も送っていない場合（大きさの上限超過など）はこれに含めない。(3) 大きさ不明の転送で READ_DATA が0 bytes を返し、END が 0x2001 で成功した場合は `empty_payload`（行の mtp は END の 0x2001）。(4) 大きさの上限超過（`too_large`）は END が成功した時。それ以外の転送の失敗はそのsessionでこれ以上送らない（残りの行は `not_read`、停止の理由は `not_read_after_failure`）。begin のWPD HRESULT の失敗（コマンド応答の HRESULT、session切断など）は `command_failed` の行を残して止める。SendCommand 自体の HRESULT の失敗（dispatch）は `transfer_failed_6` になる。データを途中まで受けた後の拒否、END の応答コードの欠落、transportの例外も止める。止めた行の `mtp` は、失敗した命令の応答コードがあればそれ、無ければ END の応答コード。直後の行 `settings_stop code=0x…` に END の `end_dispatch`・`end_command`・`end_mtp`（Live と同じ書き方）と、`end_error` の番号（EndRejected なら 12）を残す。期限・停止要求の後は開いている転送のENDとCloseだけで、各命令は1回だけ送る（再送しない）。`ReadAll` は1つのsessionで1回だけで、2回目は何も送らず `already_read` の理由で全項目を `not_read` にする。

**期限と停止**: 1回の読み取りに30秒（※仮）を1つ、I/Oが12秒止まったら `Cancel`（`StillLane` と同じ）。停止の旗は読み取り1回ごとの専用のもので、立てるだけで戻さない。ウィンドウを閉じる時（WM_CLOSE、有限実行の終了）は旗を立て、読み取りの終わりとCloseを待ってから窓とleaseを手放す。Closeできなかった時は読み直しも Live の再開も出さず、窓を閉じて本体・USB接続を確認する。

**試験**: `d810_settings_contracts`（解析の境界、整形、比較、gateの掃引、転送の順序、偽の本体での読み取り）、`preview_settings_ui_contracts`（`--settings-ui-smoke`。合成のbackend）。既存の `d810_preview_contracts` にはWRITE_DATAと0x1016の拒否を足した。

**実機で確かめること**（`--settings-read-diagnostics`）: 0x1014 の応答が `mtp=0x2001` か、0x500E／0x500D／0x5007 の getset と一覧（form=2 の first／last）、ISO感度自動制御が 0xD054 と 0xD16A のどちらに答えるか、0xD100 の有無、0xD200 の型（UINT16 の見込み）、広げた6行がすべて読めるか（`type_mismatch` が出た行は、行の `type=0x…` で本体の型を見る）、ISO・シャッター速度・WB・測光が本体の表示（EXIF）と一致するか、Live中は読まず `live_view_on` で止まること。`reason=mtp_rejected_at_end` や `empty_payload` が出た時は、その次の項目の 0x1014 が通ったか（END の拒否で転送が閉じたという推定の確認）。途中で止まった時は、行の `mtp` と直後の `settings_stop` の行（END のコード）を保存する。

### #416 設定の書き込み（段B、ADR-0038）

CAM-Aの露出の5項目（露出モード・ISO感度自動制御・ISO・シャッター速度・絞り）をCAM-Bへ写す書き込み。部品と、ONのbuildの画面（下の「画面」）まで入っている。**既定のbuildでは何も書けない**。書ける行を決めるのはリポジトリの中の固定の表だけで、その表で有効な行は、CAM-BのISO・シャッター速度・絞り・ホワイトバランス（WB）・測光の5行と、選んだ値の経路だけが使うCAM-Aの行（段ごとに開く。下の「書ける行を決める物」）。ISO感度自動制御は番号（code）を確定してあるが、行は無効のまま。ONのbuildでは画面の「写す」が押せ、確定の画面で「書き込む（1回だけ）」を押した時に限り、表で有効な項目をCAM-Bに書く（項目ごとに1回）。実機では、CAM-BのISOを1回書き、読み戻しの一致、読み直しで止めが残らない事、その後の二台撮影で両方の原画像のEXIFのISOが同じ事までを見た（値は本書に書かない）。ほかの項目（WB・測光・絞り・シャッター速度）の実機の記録は、次の段落に書く。

ホワイトバランス（WB）と測光モードを「写す」対象に足す改訂は、所有者が項目に足すと決めた（ADR-0038の改訂、`docs/DECISIONS.md`。#416への記録の形は※要確認）。計画・確定の画面・読み戻しの照合・gateは7項目で動き、**製品の表ではCAM-BのWBと測光の行を有効にした**（定数`kD810Adr38RevisionAccepted`を真にしたレビュー付きのcommit。段1）。絞りの行は段2、シャッター速度の行は段3で有効にした。**段3（シャッター速度）は、実機で「本体の表示とPCの値を見比べる確認」と「0xD100を読むだけの確認」を済ませてからmainへ入れた**（所有者の指示）。本体のX250は0x500Dでは1/250秒と同じ値で返るので、表示と照合では普通の1/250秒と区別できない。コピーはCAM-Aに書かない（CAM-Aの行は選んだ値の経路だけが使う）。WBがプリセットの時の扱いは保留で、写さない側に倒してある（下の「計画」）。WB・測光・絞り・シャッター速度は、実機で1項目ずつ書き、読み戻しが一致した。

**build option**: `A0_BUILD_WPD_SETTINGS_WRITE`（既定OFF。`A0_BUILD_WPD_DUAL_PREVIEW` とは別）。OFFの間は、`wpd_settings_write.hpp` をプレビューに入れるとコンパイルが止まる（`#error`）。だから、書き込みのchannelも「写す」のボタンもOFFのbuildには入らない（`preview_settings_write_binary_contracts` がOFFのexeに書き込みの文字列が無いことを確かめる）。ONにすると、configureでWARNINGが出て、起動時のログの最初の行に `settings_write_build=1` が出て（続けて `enabled_rows=<数>` と、表の段の印 `chosen_values=<0|1> cam_a_rows=<数> cam_a_version=<0|1>` を出す。版の文字列は出さない。段の違うexeの取り違えは、hashとこの行で見分ける）、窓の題名に「設定の書き込みあり（開発用・#416 段B）」が付く。実機に向けるbuildは、AGENTS.mdの例外が人の手で入るまでOFFのままにする。書き込みのコマンドラインの入口は作らない（ONのbuildにある `--settings-write-ui-smoke` は、製品の表と一時のフォルダの記録で画面を確かめるだけで、カメラを開かない）。

**部品**（`d810_settings_write.hpp` は純粋な関数、`wpd_settings_write.hpp` はWPD・ファイル・画面から呼ぶ入口）

- `kD810WriteItems`: 書く可能性のある項目の表。露出モード（0x500E、Mだけ）、ISO感度自動制御（0xD054か0xD16A、OFFだけ）、ISO（0x500F）、シャッター速度（0x500Dか0xD100）、絞り（0x5007）、ADR-0038の改訂の項目のWB（0x5005）・測光（0x500B）、露出補正（0x5010、INT16。ADR-0041の項目に入らず、無効のまま）。表の順が書く順。ピクチャーコントロールとアクティブD-ライティングは型が確定していないので載せない。画質・画像サイズ・フォーカス・記録先・ほかのプロパティは表に無く、どこからも書けない。WBのManual（1）・One-push Automatic（3）・色温度（0x8012）・Preset（0x8013）は本体の別の中身（測って登録した白、別のプロパティの色温度）に頼る値なので書かず、「写す」でも写さず、止めを解く比較でも「不明」として扱う。WBで書いてよいのは、公開の表で名前を確かめた種類だけ（Automatic・Daylight・Fluorescent・Tungsten・Flash・Cloudy・Shade）。種類ごとの微調整、Automaticの時の型（0xD141）、Fluorescentの時の型（0xD14F）は写らない（AutomaticとFluorescentは一覧に残すが、同じ種類でも型が違えば色が違いうる。D810がこの2つを持つか・どう答えるかは確かめていない。※未検証）。測光は値1〜4だけ。画面と確定の画面に出す名前はNikon用の表のもの（2 Center-weighted・3 Multi-pattern・4 Spot。1は名前が無いので値のまま。汎用の表の名前はCenter Weighted・Multi Spot・Center Spotで、3と4は名前が食い違う。本体の呼び名との照合は未確認）。名前を確かめていない値（WBの0x8014以降など）は、本体が広告していても書かない。項目ごとの由来は`kD810WriteItems`の`scope`（`Adr38`＝承認済みの5項目、`Adr38Revision`＝WBと測光、`Adr41`＝それ以外）。出典は[PTP_PROTOCOL_REFERENCES.md](../third_party/PTP_PROTOCOL_REFERENCES.md)の末尾の節。
- `D810WriteTable` と `kD810ProductWriteTable`: 項目×カメラの行（確定したcode、有効・無効）、計画の種類（写す／値を選ぶ）、確かめた機種とfirmwareの版。
- `D810SettingsWriteGate`: 書き込み専用のgate。`WpdSettingsWriteSession`: 1台分のsession。`D810SettingsWriteController`: 画面から呼ぶ入口。
- `D810SettingsReadGate` と `AllowedD810PreviewRequest` は1行も変えていない。今までどおり0x1016・WITH_DATA_TO_WRITE・WRITE_DATAを拒否する。

**書ける行を決める物**（固定の表だけ）

- 有効にする手段は、表を変えるcommit（レビュー付き）だけ。実行時のファイル・環境変数・レジストリ・コマンドラインの引数では、行を有効にすることも、codeを確定することも、計画の種類を足すこともできない。実行時の物は止める方向にだけ効く。
- `static_assert` で縛る: 製品の表で有効にできるのはCAM-B×（ADR-0038の5項目と、定数`kD810Adr38RevisionAccepted`が真の間のWB・測光）に、定数`kD810Adr41Accepted`が真の間だけ、CAM-A×（選べる5項目。露出モードとISO感度自動制御は除く）を加えたものだけ。追加の項目の行はコンパイルが通らない。「値を選ぶ」のスイッチ（`chosen_values`）は`kD810Adr41Accepted`が真の間だけ置け、CAM-Aの行はそのスイッチと、CAM-Aの版の欄がある時だけ置ける。どの行を開けるかは、次の段の集合の `static_assert` が決める（ADR-0038の不変条件2「Aには書かない」は、CAM-Aの行が無い段ではコンパイル時に成り立つ）。有効な行がちょうどCAM-BのISO・シャッター速度・絞り・WB・測光の5行とCAM-Aの5行であること、CAM-Aの版の欄がCAM-Bの欄と同じ物であること（`D810ProductTableEnables`。次の段で行を開くcommitは、この集合を書き換える同じcommitで行う）、ISO感度自動制御のcodeが0xD054・シャッター速度のcodeが0x500Dであること、確かめた機種と版の文字列が空でないこと、`kD810Adr38RevisionAccepted` が真であることも `static_assert` にしてある（ほかの行を有効にする・機種か版を空にする、のどれでもbuildが通らない）。
- ISO感度自動制御のcodeは0xD054、シャッター速度のcodeは0x500Dに確定してある（段Aの実機の読み取りで決めた。0xD16Aと0xD100は使わない）。ISO感度自動制御の行はcodeを持つが無効のままで、書かない（Aの条件とBの前提を読むために使う）。シャッター速度の行は、写す経路の段3でCAM-Bの行を有効にし、値を選ぶ経路の段T3でCAM-Aの行も有効にした（CAM-Aに書くのは選んだ値の計画だけで、写す経路はCAM-Aに書かない）。Aのシャッター速度がBulb・Time・0・1秒超なら計画を作らず、書く値にも同じ拒否をかける（Bulb・Time・1秒超は書かない）。実行時に候補を探したり切り替えたりはしない。0xD100はBulb・Timeの符号化と単位の出典が無いので、表に確定させられない（`static_assert`）。
- 書き込みの経路の読み取り（計画の読み取り・送る前の読み直し・読み直しの3つ）が読むのは、段Aの読み取りの表のうち`in_table`の10件（`kD810WriteReadSpecs`）だけ。候補のcodeの0xD16Aと0xD100は読まない。0xD16Aは、実機の読み取りでbeginの失敗とENDの0x200Aで答えた（大きさ0は推定）。0xD100は実機ではまだ読めていない（未確認）。0xD16Aで読み取りのsessionが止まるので、この2つは書き込みの経路では読まない。段Aの全件の読み取りをそのまま使うと、計画の読み取りが毎回`read_incomplete`で終わり、表を有効にしても書けず、撮影の止めが残った時に画面から解けなかった。製品の表が確定したcodeがこの10件に入っていることは`static_assert`で固定してある（0xD16Aか0xD100を確定すると、読めない値を使う事になるので、build が通らない）。段Aの読み取りのgateとsessionは変えていない。
- 確かめた機種とfirmwareの版を表に持たせる（表は機種と、段Aの読み取りでCAM-Bが報告した版を持つ。最初の実機の書き込みで、CAM-Bの報告と一致した）。書く相手の本体がidentityで報告する機種と版が表と違えば、1件も送らない。表の機種か版が空の時、本体の機種か版が読めずに空の時は、どちらも一致とは数えない（`D810CheckBody`）。この照合は計画の読み取り（`ReadForPlan`）の時にも行う: CAM-Bが表と違えば、CAM-Bには1つも要求を送らずに閉じ、確定の画面を出さずに `body_not_verified:CAM-B` で止める（送信0）。表にCAM-Aの有効な行がある時は、CAM-Aも同じ照合をする。CAM-Aの項目を含む計画は、CAM-Aが一致した時だけ作り、一致しなければCAM-Bの項目を含めて計画ごと作らず、確定の画面を出さずに `body_not_verified:CAM-A` で止める（送信0）。CAM-Aの照合の結果は読み取りを止めず、計画を作る前にログで分かる。表にCAM-Aの有効な行が1つも無い時は、CAM-Aは読むだけなので照合しない。「設定を読み直す」も読むだけなので照合で止めない。ログには値ではなく真偽だけを出す（`CAM-B settings_write_body_check model_match=0|1 firmware_match=0|1 setting_writes=0`。CAM-Aの有効な行がある表では、同じ形の `CAM-A settings_write_body_check …` の行も出る）。機種と版の文字列は記録にもログにも書かない。
- 表で有効でも、書く直前にそのsessionで読み直したPropDescで毎回確かめる: 型が表と一致、GetSet=1、FormFlagがEnum（値あり）かRange（stepが正）、書く値がその一覧・範囲にある。段Aの `D810PropDesc::Writable()` はFormFlagがNoneでも真を返すので、書き込みの判定には使わず、`D810DescWritable` を使う。

**計画**（`PlanCopy`、`PlanChosen`）

- 写す（ADR-0038）: Aが M・ISO自動OFF・シャッター速度がBulb／Time／0でなく1秒以下（`kD810MaxWritableExposureUnits`、※仮）の時だけ作る。差のある項目だけを書く。値はAから読んだ値（露出モードはM、ISO自動はOFFの固定値）。Bがその値を広告していなければ計画を作らない。行が無効な項目と、操作者が外した項目（`only`）は `skipped` に理由と一緒に載り、書かない（値を別の値に置き換えることはない）。「1項目だけ」はこの外し方で行う。WBと測光（ADR-0038の改訂）は、行が有効な表では5項目の後に計画へ入る。行が無効の表（試験用の表など）では5項目と同じ扱いで、AとBの値が違う時だけ短い理由`row_disabled`で`skipped`に載り、同じ数なら載らない（値による理由は、行が有効な時だけ先に見る）。この2項目は計画全体を拒否させない: Aの値が写せない種類（WBのManual・One-push・色温度・Preset、または名前のない値）の時は、Bが何を読んでいても（同じ数でも）`skipped`に`value_content_dependent`／`value_not_listed`で載せ、Bの値はそのままにする（同じ数でも白の中身が同じとは限らないため）。Bがその値を広告していない・書けない・読めない時も、`skipped`に理由を載せて、ほかの項目の計画は作る。Aの本体にある登録した白の中身を写す手段は、公開の資料では確かめられていない（出典の末尾の節）。Bの露出モードがMでなく、露出モードを書けない時は、計画を作らず「本体でMにしてください」の理由（`exposure_mode_not_manual_set_on_body`）を返す（決定14）。
- 値を選ぶ（ADR-0041、Accepted。表の行は段ごとに開く。`PlanChosen`）: 台ごとに選んだ値（`D810PanelDraft::Choices()`）から、controller が最後に作った完全な読み取り（`ReadForPlan`）で計画を作る。`PlanChosen(read, choices)` は渡された読み取りを番号としてだけ使い、その番号が最後の読み取りと同じ時だけ受ける（古い・未完了・別の controller の読み取り、実行や読み直しで古くなった読み取りは `read_not_current` で全部拒否）。台ごとの照合の旗と読み取りの中身は controller が持つ物を使い、呼ぶ側が渡した物は信用しない。CAM-Bの項目が先、CAM-Aの項目が最後（`D810PlanProblem` が順と重複を確かめる）。現在値と同じ選びは書かない。「CAM-Aと同じ」は計画を作る時に、CAM-Aの選び（無ければ読んだ今の値）で解く。1つでも拒否があれば計画全体を拒否する（一部だけ通さない）。製品の表では `chosen_values` が真で、段ごとに開いた行（どの行が開いているかは、下の「#416 カメラごとに値を選んで書く画面」の段の説明を見る）に当たる選びだけが通り、開いていない行に当たる選びは計画全体の拒否になる。画面は下の「#416 カメラごとに値を選んで書く画面」。
- 計画は `Confirm` で確定した物だけを `Execute` できる。確定は1回限りで、実行すると消える。

**実行**（`Execute`）

1. 撮影の止めが「不明」「未確認」「記録が読めない」の間は始めない（先に「読み直す」）。
2. カメラの持ち主（なし／Live／撮影／設定）を1つのatomicでcompare-and-swapし、なしから設定に移れなければ送信0。
3. 記録に計画と各項目の前の値を書いてflushする。書けなければ送信0。
4. 計画が頼る全部のカメラを、読むだけのsession（段Aの `WpdSettingsReadSession`）で開いて読み直し、閉じる。値が1つでも計画と違う、または書く相手の機種・版が表と違えば、送信0で止める。
5. 書く相手ごとに（Bが先、Aがあれば最後にA）、書き込みのsessionを開き、項目ごとに: Liveの状態（0xD1A2が0）→露出モード→ISO自動（必要な項目だけ）→その項目のPropDescを読み直し、前の値が計画どおりか確かめる→Arm→begin（0x1016）→WRITE_DATA→END→読み戻し→一致／不一致／不明。期限は両台の残りの項目の全部で数え、足りなければbeginを渡さない。
6. 一致以外、送る前の拒否、途中の停止で、その操作の残りは送らない。操作の掛け金（`D810OperationLatch`）が落ち、もう片方のカメラは書き込みで開かない。再送しない。前の値に戻さない（「元に戻す」機能は作らない）。

**gateの状態機械**（`D810SettingsWriteGate`、1つのsessionに1つ）

| 状態（ADR-0038決定9の呼び名） | 受け付ける物 | 次 |
|---|---|---|
| Idle | 0x90C8（引数なし）、0x1015（0xD1A2だけ）、0x1014（計画のcodeと0x500E・確定したISO自動のcode）、Armした組の0x1016 | 各状態へ |
| ReadyPending | 0x90C8の応答の待ち（ほかの命令は通さない） | 0x2001か0x2019（DeviceBusy、「まだ」）ならIdle。それ以外の拒否・HRESULTの失敗はRetired |
| ReadBegun／ReadOpen／ReadEnding（ReadOpen） | 自分が開いた読み取りのREAD_DATAとEND | beginの拒否・HRESULTの失敗はRetired。ENDが0x2001でデータがきれいならIdle（読んだ値を今の世代に記録）。それ以外はRetired |
| WriteBegun／WriteOpen（WriteBegun） | 応答の後、そのcontextのWRITE_DATAを1回だけ（NUM_BYTES_TO_WRITE・要素数・中身が計画の値の符号化と完全一致） | 応答にcontextが無ければRetired |
| WriteSent／WriteEnding（WriteSent） | WRITE_DATAの応答の後、そのcontextのENDだけ | ENDが0x2001でWRITE_DATAが全部書けていればIdle（世代を進める）。どんな拒否もRetired |
| Retired | 開いていた転送のENDを1回だけ（watchdogのCancelの後は何も。ENDも送らない） | なし |

- watchdog（I/Oが12秒止まったら `Cancel`、※仮）のthreadは、旗（`D810CancelFlag`、`std::atomic<bool>`）を立てて本体の `Cancel` を呼ぶだけで、gateにもsessionにも触らない。sessionはI/Oのthreadで、各命令の前とtransportが返った後に旗を見て、立っていればgateをcleanupなしのRetiredにする。だからCancelの後は、開いている転送のENDも送らない（段Aの読み取りはCancelの後もENDを送る作りで、ここは違う）。Cancelの後に返ってきた応答は信じない。その項目の結果は「不明」になり、撮影が止まる。
- `D810SettingsWriteController` は排他していない。呼び出しは重ならない（1つのthreadから。workerに渡した呼び出しは、futureで結果を受け取るまで、ほかの呼び出しをしない）。画面（`D810SettingsWriteScreen`）はこれを守る。

- Armの鍵は（宛先、code、値）。Armできるのは、計画にある組、そのcodeをまだ書いていない、今の世代でLiveの0を読んだ、今の世代でそのcodeのPropDescを読んで値が書ける、前提（露出・ISO自動）を今の世代で読んだ時だけ。
- beginをtransportに渡す前に、Armを消費して世代を進める。「送った」はこの時点で数え、beginが例外で終わっても送ったに数える。
- 読み取りのgateの「明示の拒否ならIdleに戻る」は持ち込んでいない。拒否の判定の関数（`IsExplicitMtpRejection`）も使っていない。本体の拒否、応答の欠落、例外、watchdogは、どれも結果を「不明」にする。
- 通るopcodeは0x90C8・0x1014・0x1015・0x1016だけで、0x9207・0x90C2ほかのvendor operationを送る道は無い。

**記録と撮影の止め**

- 置き場所: `SHGetKnownFolderPath(FOLDERID_LocalAppData)` の下の `A0CameraStitcher\settings-write\journal.txt`。取れなければ書かない（cwdやtempに逃げない）。親のフォルダの各段がフォルダでreparse pointでないこと、記録が通常のファイルであることを毎回確かめる。各行はwrite-throughで書いてflushする。
- 行: 計画（操作の番号・時刻・種類・項目の数）、項目（alias・項目・code・前の値・書く値）、結果（読み戻しの値・一致／不一致／不明）、終わり（結果・送った数・理由）、読み直し（一致／不一致）。操作の番号は乱数で、機体とは結び付かない。device ID・serial・digest・機種・版・transferのcontext・生のbytesは書かない（ADR-0038決定11）。欄の数が合わない行は読めない行として扱い、撮影を止める。
- 止め（`Block()`）: 記録のディスクの中身が正本。不一致・不明で終わった操作、終わりの行の無い操作（未確認）、読めない行（未確認）、読めない記録（読めない）の間は撮影を止める。プロセスの再起動、Controllerの作り直しでは解けない。後の操作が一致で終わっても解けない。
- 解き方: 「読み直す」（`Reread`）。読むだけのsessionで両台を読み、止めの対象の項目（5項目と、有効にした追加の項目。製品の表ではWBと測光を足した7項目）がすべてAとBで一致した時だけ、読み直しの一致の行を書いて解く。読み直して違いがあれば、止めは「不一致」のまま（「不明」「未確認」は「不一致」に変わり、次の計画を作れるようになる）。記録が読めない時は解けないので、人が記録を確かめる（記録のファイルは消さない・動かさない。消すか退避すると記録が無い状態になり、両台を確かめないまま止めが外れるため。所有者が退避を決めた時は、撮影の前に必ず「設定を読み直す」で両台を確かめる）。
- 記録のファイルを消すと止めは解ける（※段Cの前提条件(b)の論点。段Cで別の場所にも未解決の印を持つ）。

**画面**（`A0_BUILD_WPD_SETTINGS_WRITE` をONにしたbuildだけ）

判断は `D810SettingsWriteScreen`（`d810_settings_write_screen.hpp`。窓のコードを持たず、試験のtargetからも動かせる）にあり、窓とカメラを開く所は `src/phase0/experimental/wpd_settings_write_ui.hpp` にある。`wpd_dual_preview_ui.hpp` には `#if` の差し込みだけを置いた。Controllerは製品の入口（表を受け取らないconstructor）だけで作る。ONのbuildの画面のTUで、表を受け取るconstructorが無いことと `kD810ControllerTestTables` が偽であることを `static_assert` で確かめる。

- 置き場所: 両台のLiveが止まり切断を確かめた後（「両台の設定を読む」が押せる時と同じ条件）に、窓の下の行に「A の設定を B に写す」「設定を読み直す」が出る。その上の行に、押せない理由か、押すと何をするかを出す。押すと何をするかの文は、読む物（両台の露出の5項目とWB・測光）と書く物（表でCAM-Bの行が有効な項目だけ。`D810CopyWritableItems` が表から作る）を分けて出す。
- 「A の設定を B に写す」: workerのthreadで、読むだけのsessionでAを読んで閉じ、Bを読んで閉じる（読む段、30秒、※仮）。結果から計画を作り、確定の画面をCの場所に出す。確定の画面には、題のすぐ後に「自動では元に戻りません」と「書き込みは項目ごとに 1 回だけです。失敗しても再送しません」を出し、そのあとに項目ごとの「CAM-B の今の値 → 書く値」と、外した項目（`skipped`）とその理由を出す。WBの行には「種類だけを写します。微調整・自動の型・蛍光灯の型は写りません」を同じ行に足し（行数は増やさない。一番長い行が窓の最小の幅に収まる事は、確定の画面のsmokeが全項目の最長の値で測る）、写せないWBは外した項目に「本体に登録した内容…に頼る値のため、写せません。…色が揃わない事があります。B の本体で合わせてください」と出す。行数は最大で、書く7項目＋案内3行＋最後の1行の11行（外した項目があれば見出しと合わせて最大12行）。窓は12行が入る大きさ（クライアント領域で幅1240・高さ931 px）より小さくできない。作業領域がそれより小さい画面で行が入らない時は、窓を大きくするよう出して書き込みを押せない（何も書かない側）。ボタンの上の行にも「自動では元に戻りません」を出す。「書き込む（1回だけ）」を押せるのは、確定の画面の題と全部の行を、直前の描画（`WM_PAINT` で画面への転送まで通った1回）が切れずに描き終えた時だけ（`D810ConfirmPressable`）。加えて、窓の高さに全部の行が入る（`D810WriteViewVisibleLines`）・どの行も右端で「…」に切れない・ボタンが窓の中にある、のどれかが欠けても押せず、窓を大きくするよう出す。押せない時に押しても何も書かず、ログに `settings_write_ui_confirm_refused=1 reason=not_shown` を1行出す。確定の画面が替わった時（別の計画が出た・捨てた）は、前の画面を描いた事は数えない。**確定の画面が入る最小の大きさ**: 行は1行22 px、高さは「（高さ−84）−（高さ÷2＋118）」が22×行数以上。3項目（7行）で約711 px、書く7項目の最大12行で約931 px（クライアント領域）。窓の最小の大きさ（`WM_GETMINMAXINFO`）はクライアント領域で幅1240 px・高さ931 pxで、画面の作業領域より大きくはしない。作業領域がこれより小さい画面（高さ768 px級など）では、窓を最大にしても項目が多いと確定を押せない（何も書かない側）。撮影結果の表示（「撮影結果を見る」）は確定の画面にも結果の画面にも隠されない側に倒してある（確定の画面と結果の画面を先に描き、その間は「撮影結果を見る」を押せない。計画や結果が出た時に撮影結果の表示は閉じる）。確定を待つ間、sessionは開いていない。
- 「書き込む（1回だけ）」: Controllerの `Confirm` を呼ぶのはこのボタンだけ。押すとworkerのthreadで `Execute` を1回だけ走らせる（書く段、60秒、※仮）。結果は一致／不一致／不明と、項目ごとの結果、止めた理由。再送と前の値への書き戻しはしない。「やめる」は計画を捨てる（何も書かない）。
- 「設定を読み直す」: 読むだけで両台を読み、止めの対象の項目が両台で同じなら撮影の止めを解く。
- 撮影の止め: 撮影の起動点（A・Bの撮影と両台撮影のボタンの処理、`RequestCapture`、`--capture-a`／`--capture-b`）で、記録を読み直して `CaptureAllowed()` を確かめる。止まっている時は撮影を始めず、理由を状態の行に出す。止まっている間はボタンも押せない。起動時に記録を読み、前回の未確認・不一致・不明が残っていれば止めたまま始まる。書き込み・読み直しの最中は、Liveの再開・撮影・AF・「両台の設定を読む」も受け付けない（`StartPreview` は投げ、`CanFocus` は偽、撮影のworkerを起動する所（`AdvanceCapture`）も、起動の直前にもう一度「書き込み・読み直しの最中でないか、止めが無いか」を確かめて、あれば撮影を捨てる）。`--capture-a`／`--capture-b` は、止めの確認とシャッターを1つの関数（`RunCaptureOnce`）にまとめてあり、確認が先に走って、止まっていれば1を返しシャッターを呼ばない。この呼び出しを消すと撮らなくなる（安全側）。書き込み・読み直しの途中で窓を閉じても、終わるまで窓が残る。閉じる要求から90秒（※仮。書く段の期限60秒とwatchdogの12秒を超える値）たっても終わらない時は、窓の題と状態の行を「応答がありません。タスクマネージャーでこのプログラムを終わらせてから、本体の電源を入れ直してください。次の起動では撮影が止まったまま始まる事があります。…」に切り替えてログに1行出す（要点は、撮影は止まったまま始まる事がある事と、読み直して一致を確かめるまで撮らない事）。強制的に閉じるボタンは作らない（leaseがworkerより先に外れるため）。2回目以降の閉じる要求でも題は元の文に戻らない。
- 表に有効な行が1つも無い間は「写す」は押せず、理由（ISO感度自動制御とシャッター速度の番号が本体で未確定、書く本体の機種・版も未確認）を出す。製品の表にはCAM-Bの有効な行（ISO・シャッター速度・絞り・WB・測光）があるので、この道は通らない（行の無い試験用の表だけが通る）。
- カメラを開く: `D810SettingsCameraAccess` の実装は、開く時に登録済みのidentityと照合し直し、合わなければ何も渡さない。Controllerに渡すのはtransportの関数と機種・版の文字列とwatchdogの旗だけで、`IPortableDevice` は渡さない。identityの読み取り（serial・機種・版、device objectのproperty）のほかにContent・Properties・ResourcesのAPIを使わない。AとBを同時に開かない（2つ目のOpenは拒む）。leaseの下で使う。
- 窓を閉じる時: 停止の旗を立て、workerの終わり（その中でBのClose）を待ってから、leaseを手放す（`RunPreviewWindow` が返る前に待つ）。書き込み・読み直しが動いている間は窓も消えず、題と状態の行に「USB を抜かず、本体の電源を切らないでください」と出す。Closeできなかった時は、段Aと同じく、読み直し・写す・Liveの再開を出さない。
- 記録は `OpenProductD810SettingsJournal()`。置き場所が取れなければ、書けない記録として扱い、撮影を止める。持ち主の `D810CameraOwnership` は、計画の読み取り・書き込み・読み直しの間だけ設定が取る。Liveと撮影の経路はまだこれを取らず、画面の条件（Liveの停止と切断、撮影の待ちが無いこと、workerが無いこと）で同時に動かないようにしている（※未対応。段Cの前提条件の(a)・(f)で1か所にまとめる）。

**試験**: `d810_settings_write_contracts`（WBと測光の分は試験用の表（7行有効）で、計画に載る・差が無ければ載らない・写せない種類や名前のない値は理由つきで外す・Bが広告しない／書けない／読めない時は計画を拒否せず外す・書く順・1回だけ送る・読み戻しの不一致で残りを送らず撮影を止める・gateが写せない値をArmしない・確定の画面が7項目（11行）と12行で収まる境（クライアントの高さ887 px／931 px）・製品の表で有効なのは、CAM-BのISO・シャッター速度・絞り・WB・測光の5行と、段の定義（`tests/d810_product_stage.hpp`）が開くCAM-Aの行だけ（ほかの行は有効にできない）、を確かめる。そのほか、表と値、製品の表、承認らしいファイルを置いても何も有効にならない、計画、gateの掃引（Armしたgateは全opcode×命令の種類×引数、ほかの状態は関係するopcodeと上位bitを立てた読み取りのopcode。Armは全code×値。命令の7種類×5つの状態×自分と他人のcontext）、読み取りのbeginとDeviceReadyの拒否・HRESULTの失敗でRetired、Armの条件、転送の順序と失敗、偽の本体での実行、記録と止め、読み直し、期限の余裕の桁あふれ、watchdogの旗（WRITE_DATAの途中で別のthreadから立てる）、書き込みのsessionの中の「0 bytes→ENDで0x200A」、画面の通しの流れ（計画→確定→実行→読み戻し→止め／解け、外した項目の表示、片方だけの失敗、Cancel、窓を閉じる時の停止の旗））。試験の表と偽の本体はこのtargetだけにあり、製品のexeには選ぶ入口が無い。`preview_settings_write_ui_contracts`（ONのbuildだけ。`--settings-write-ui-smoke`。製品の表で「写す」が押せる状態になり、行の無い表の理由の文は出ず、確定は押さずカメラも開かないこと、一時のフォルダに置いた前回の未確認の記録で起動時から撮影が止まること、`--capture-a`／`--capture-b` の止め（`RunCaptureOnce`。数えるだけのシャッターを渡し、止まっている時は1が返りシャッターが0回、止まっていない時は1回）、窓の最小の大きさ、窓を閉じる要求を繰り返しても題が戻らない事と、終わらない時の文の切り替え、終わらない読み直し（Openが待つ偽のaccess）の間にLiveの再開・「両台の設定を読む」・`StartPreview`・AF・撮影・撮影のworkerの起動がすべて拒まれること、その間に窓を閉じても終わるまで窓が残ること、カメラを開かないこと）。確定の画面の7項目・12行の境は、有効な項目が5つまでの製品の表では作れない。そのため、窓の描画・押せる条件・描画の順は、表を受け取るcontrollerを持つ試験専用のtarget `a0_preview_settings_write_confirm_tests`（ctestの `preview_settings_write_confirm_contracts`。ONのbuildだけに作られ、`--settings-write-confirm-smoke` 以外の引数では何も開かずに終わる。インストールしない）で確かめる。ここでは、窓自身のPaint・`WM_PAINT`・タイマー・ボタンの処理を通し、確定の画面を描く前・描いた後・窓が低い／狭い／描けないほど小さい・別の確定の画面に替わった直後・撮影結果の表示が開いている時（確定の画面と結果の画面の両方）に、ボタンが押せるか、押した時に拒むかを見る。カメラの本体は偽の読み取り結果（transportを持たないaccess）で、何も開かず書かない。純関数 `D810ConfirmPressable` と窓の最小の大きさの計算は `d810_settings_write_contracts` で確かめる。`preview_settings_write_binary_contracts`（OFFのexeに書き込みの文字列が無いこと、ONのexeには有ること。製品のexeには確定の画面の試験用の入口の文字列が無いこと）と `preview_settings_write_test_binary_contracts`（試験用のexeには有ること）。`preview_settings_write_capture_once_source_contracts` は、一発撮影（`--capture-a`／`--capture-b`）の呼び出しが `RunCaptureOnce` を通ることをソースの行で確かめる（呼び出しを消して直接 `SaveStillOnce` を呼ぶ変更は、どのsmokeにも見えないため）。確定の画面のsmokeの `wait_idle` は約2秒で、負荷の高い時に偽の失敗が出うる（#304）。計画の読み取りの照合は `PlanReadChecksTheBody`（コントローラ。機種だけ・版だけ・両方・読めずに空、の違いと、CAM-Bに要求が届かないこと、ログが真偽だけであること、読み直しは止めないこと）と `ScreenBodyNotVerified`（画面。確定の画面が出ない）で確かめる。製品の表のシャッター速度・絞り・WB・測光は、`ProductRun`（有効な5項目をCAM-Bの自分のcodeへ1回ずつ、表の順に書く・Aは読むだけ・どの項目の失敗や不明でも次を送らず撮影を止める）、`ProductRevisionItems`（写せない種類と名前のない値は書かず理由つきで外す・Bが広告しない値や書けない状態は外してほかの項目の計画は残る・止めを解く比較が7項目）、`ProductAperture`（絞り: Bが広告しない値・書けない・別の型・Aが読めない時は計画全体を拒否して何も送らない、計画の後にBが値を外したら送信0）、`ProductStage`（製品の表の段: 有効な行・スイッチ・CAM-Aの版の欄が、段の定義（`tests/d810_product_stage.hpp`）と同じである事、段が開く項目だけが1回ずつ書かれ開かない項目は計画ごと拒否される事、鍵が段のとおりに開閉する事、CAM-Aの本体の版が表と違う時はCAM-Aにもそれを含む計画のCAM-Bにも送らない事、表が名指す版の文字列が表のヘッダに1回だけある事）、`ProductShutter`（シャッター速度: AがBulb・Time・0・1秒超なら計画を作らない、1秒ちょうどは1回書ける、Bが広告しない値や書けない状態は計画全体を拒否、計画の後にAが変われば送信0、0xD100を含む表は無効でAの行は有効にできない）、`ScreenProductRows`（確定の画面の注記はWBの行に1回・行数は上限以内）で確かめる。確定の画面のsmokeの窓は、`ShowWindow(SW_SHOWNOACTIVATE)` してから描く（一度も表示しない窓は、リモート接続の画面の状態によって `BitBlt` が失敗し、「描いた」ことを要するcheckが偽の失敗になった事がある。製品の挙動は変えない）。

### #416 カメラごとに値を選んで書く画面（ADR-0041、Accepted。部品と画面まで。表の行は段ごとに開く）

台ごとに値を選び、「N 件を書き込む」を1回押して書く画面。ONのbuild（`A0_BUILD_WPD_SETTINGS_WRITE`）だけにある。**実機の記録**: T1は、選んだ値の経路でCAM-Bの1項目（ISO）を1回書き、読み戻しが一致し、読み直しで撮影の止めが残らず、CAM-Aへの書き込みは無かった。T2は、CAM-Aの本体の照合（機種と版）が表と一致し、選んだ値の経路でCAM-Aの1項目（ISO）を1回書き、読み戻しが一致し、読み直しで撮影の止めが残らず、CAM-Bへの書き込みは無かった。その後、CAM-Bの残り4項目（シャッター速度・絞り・WBの種類・測光）を選んだ値の経路で1回の確定で書き、4項目とも読み戻しが一致し、読み直しで撮影の止めが残らず、CAM-Aへの書き込みは無かった。T3は、CAM-Aの同じ4項目を1回の確定で表の順に書き、4項目とも読み戻しが一致し、読み直しで撮影の止めが残らず、CAM-Bへの書き込みは無かった。4項目は書く段の期限に余裕を持って収まった。続けて、両台に3項目（ISO・シャッター速度・測光）を、CAM-B、CAM-Aの順に台ごとに1回の確定で書き、どちらも一致した。確定と設定の画面の操作は所有者が行った（値は本書に書かない）。**実機でまだ試していないのは**、CAM-BとCAM-Aの項目を1回の確定に混ぜた計画、5項目すべてを1回の確定で書く計画、途中で不一致になった時の実機での止まり方（偽のaccessでの試験だけ）。**段T3まで開けてある**: 製品の表の `chosen_values` と `kD810Adr41Accepted` は真で、CAM-BとCAM-Aの5行ずつ（ISO・シャッター速度・絞り・WBの種類・測光）を選んだ値で書ける。CAM-Aの版の欄はCAM-Bの欄を参照で持ち、有効な行の集合は `static_assert` が見張る。だから製品のbuildでは、画面は両台のセルを選べ（CAM-Aは、本体が表の機種・版と一致した時だけ。一致しない時は理由を出して選べない）、「N 件を書き込む…」は両台の項目で押せる。決まりの文（AGENTS.mdの例外とADR-0041）は所有者が承認したが、承認は有効にすることではない。有効にするのは、ADR-0041の「有効にする順」（T1 CAM-Bに選んだ値 → T2 CAM-AのISOとCAM-Aの版の欄 → T3 CAM-Aの残り4項目）の段ごとに、前の段が実機で一致してから使う、表を開く別のcommitだけ。この節の画面の文と部品は、表を開くcommitでは変えない。CAM-Aの版の欄は、T2でCAM-Bの欄を参照で入れる（版の文字列を増やさない）。所有者がCAM-Aを読んだ時のログ `CAM-A settings_write_body_check model_match=… firmware_match=…` で同じか違うかが分かり、違えばCAM-Aには何も送られない（その時だけ、OFFのbuildで読んで表の1行に入れる元の手順に戻す）。T3は、CAM-Aの最初の1項目（ISO）が単独で一致した後で、かつ、表のCAM-Aの版の欄がCAM-Bの欄の参照のままで、T2の読み取りでCAM-Aの本体の照合が一致した時だけ、CAM-Aの4項目を1回の確定で書く（書く順は表の順。途中で一致以外になれば、その項目で止まり、残りは送らない）。版が違う時（CAM-Aの版の欄をCAM-Bと違う物に変えた時）は、1回にまとめず、CAM-Aの行を1段に1行ずつ開く。計画はCAM-Aだけの4項目でCAM-Bの項目を混ぜず、両台に同じ型のレンズが付いている事、WBは自動・蛍光灯以外の名前のある種類にする事（自動・蛍光灯の型は書かないので色まで揃うとは限らない。計画にWBがあれば、確定の画面の「項目:」の行にも注記を出す）が、T3の承認の条件（ADR-0041の「有効にする順」）。

**部品**

- `d810_settings_choice.hpp`: 選べる5項目（ISO・シャッター速度・絞り・WBの種類・測光）、台ごとの選べる値の一覧（`BuildD810ChoiceOptions`。その台が広告した値のうち、`D810WriteValueRefusal` を通り、名前と幅を確かめた値だけ）、表示名（`D810ChoiceLabel`。WBと測光は名前を確かめるまで生の値を併記）、パネルのセル（`D810PanelCell`。選べない理由 `locked_reason` を持つ）、下書き（`D810PanelDraft`。選んだ値と「Aと同じ」を持つだけで、カメラには何も送らない）。
- `d810_settings_plan_chosen.hpp`: 下書きの選びと新しい読み取りから計画を作る（`BuildD810PerCameraPlan`。上の「計画」の「値を選ぶ」）。
- `D810SettingsWriteScreen`（`d810_settings_write_screen.hpp`）: パネルのモデルと下書きを持つ。開く（`RequestPanelOpen`）・読み直す（`RequestPanelReread`）・閉じる（`ClosePanel`）・選ぶ（`PanelPick`、`PanelPickSameAsA`）・取り消す（`PanelCancelAll`）・書き込みを頼む（`RequestChosen`）。窓のコードは持たない。
- `wpd_settings_write_ui.hpp`: ドロップダウン（`CBS_DROPDOWNLIST`。自由入力は無い）・ボタン・描画。ドロップダウンの通知（`CBN_SELCHANGE`）の処理は下書きの更新だけで、カメラへ送る呼び出しにつながらない。

**画面**

- 開く: 下の行の「カメラの設定」。パネルは窓のライブの領域（左右のライブの絵の場所）に入れ替わる。Liveが動いている時に押すと、「ライブ停止」と同じ停止・切断をして、止まったら両台を読み（読み取りのみ）、パネルを出す。撮影の止めが掛かっている時、撮影の失敗の後、切断に失敗した後、窓を閉じる途中は、パネルのためにLiveを自動では止めない（先に手で「ライブ停止」を押せば、止まった状態から開ける）。パネルを開いている間は、AF・撮影・「ライブ再開」・「両台の設定を読む」は押せない。
- 一覧（ドロップダウンの項目は項目データで値と結ぶ。項目を足せなかったセルは使えなくする。CAM-B を「A と同じ」にしたあとで CAM-A の値を CAM-B が受け付けない値に変えると、「A と同じ」を外して一覧の下の行に知らせる）: 行は、露出モードとISO感度自動制御（読むだけ。MでもOFFでもない時は「本体を M に」「本体で OFF に」と出す）、ISO感度・シャッター速度・絞り・ホワイトバランス・測光（台ごとのドロップダウン）。列は、項目｜CAM-A｜差（`=`・`≠`・`?`）｜CAM-B｜「A と同じにする」（CAM-Bの列）。選んだセルの右に「＊変更予定」。選べないセルは無効にして、右に理由（「この版では選べません」「本体を M に」「本体が未確認です」など）を出す。今の値が選べない値（WBのPresetなど）の時は、セルにその値だけが立ち、選べる値は選べる。
- 選んでも何も送らない。「変更を取り消す」で下書きを全部捨てる。ドロップダウンを閉じたままホイールや矢印キーで値を変えても、下書きが変わるだけ。
- 「設定を読み直す」とパネルを閉じる操作は、下書きを捨てる（新しいモデルに入れ替える前に件数を数える）。「書いていない変更 N 件を捨てました」を状態の行（読み直しは結果の画面にも）に出す。「A の設定を B に写す」を押して書き込みが走ると、パネルの値は古くなり（「書き込みのあとです。「設定を読み直す」を…」）、下書きは捨てる。窓を閉じる時に下書きが残っていれば、ログに件数を残す。
- 「N 件を書き込む…」（N＝変更の数）: 変更が0件の時、パネルの値が古い時、止めが「不明」「未確認」「読めない」の時、読み取りや書き込みの途中は押せない。押すと、新しく両台を読み（読み取りのみ。A を閉じてから B）、その読み取りと台ごとの照合の結果で計画を作り、確定の画面を出す。ここまでは何も書かない。計画が拒否されれば確定の画面は出さず、理由を出して、下書きはそのまま残る。
- 確定の画面（パネルの下、Cの場所）: 「自動では元に戻りません」「書き込みは項目ごとに 1 回だけ。失敗しても再送しません」「書く順: CAM-B の項目を先に、CAM-A の項目を最後に書きます。どれかが失敗したら、残りは送りません」「項目: CAM-B の今の値 → 書く値 ／ CAM-A の今の値 → 書く値」、そのあと項目ごとに1行（`  ISO感度: CAM-B 100 → 200 ／ CAM-A 変えない`。行は計画の項目の並びで、並べ替えない）。今の値がこのアプリでは選べない値（WBのPresetなど）の項目は、行の終わりに「元の値は本体でしか戻せません」。CAM-Aに書く項目がある時は「CAM-A は合成と校正の基準のカメラです。承認済みの撮影の設定と違う値になると、撮影の前の照合で止まります」。パネルを開いた後に本体の値が変わった項目がある時は、その旨の1行。最後に「書き込む（1回だけ）」「やめる」の案内。行数は最大12（5項目＋固定の行）で、窓の最小の大きさ（クライアント 幅1240・高さ931）に収まる。ボタンが押せる条件は「写す」の確定と同じ（`D810ConfirmPressable`: 描き終えた番号、全部の行が窓に入る、ボタンが窓の中）。確定の画面が出ている間、パネルは動かせない（選ぶ・閉じるは押せない）。「やめる」は下書きを残してパネルに戻る。
- 結果の画面: 項目ごとに1行（`  ISO感度: CAM-B 一致（読み戻し 200） ／ CAM-A 書いていません`）。送らなかった台は「書いていません」。止めた理由、「再送も、前の値への書き戻しもしていません」を続ける。
- 閉じる: 下の行のボタン。パネルが自分でLiveを止めた時だけ「閉じてライブに戻る」という名前になり、閉じるとLiveを「ライブ再開」と同じ道で再開する（再開の前にログへ `settings_write_ui_panel_live_restart=1` を残す）。手で「ライブ停止」を押してから開いた時は名前は「設定の画面を閉じる」のままで、Liveは止まったまま（「ライブ再開」で再開できると出す）。撮影の止めが掛かっている時、撮影の失敗の後、切断に失敗した後、窓を閉じる途中、パネルの最後のカメラ操作（「N 件を書き込む…」や「A の設定を B に写す」の読み取り、読み直し、書き込みの worker の例外）が終わらなかった時、実行が理由つきで何も送らずに終わった時も、自動では再開しない。パネルのためにLiveを止めたあと、停止が30秒を超えて終わらなければ、パネルを開くのを諦めて理由を出す。ライブの再開（どの道でも）で、この待ちと「自分で止めた」印は消える。再開しない時の文は、「ライブ再開」が押せない場合（切断の失敗、撮影の失敗）にはそのボタンを案内しない。手で止めてから開いた時は「この画面を開く前から止まっていたため、自動では再開しません」と出す。
- 撮影の止めと読み直しの文: 記録が「値を選ぶ計画」を含む履歴の時、止めの文は「書いた値が、読み戻しで確かめられていません」（「CAM-B が CAM-A と合っていません」は「写す」の履歴だけ）。「設定を読み直す」の結果も、各台が書いた値のまま読めたかを台と項目ごとに出し、AとBを比べない。解けるのは、各台が計画した値をそのまま返した時だけ。差の符号ごとの文: 計画した値と違う／本体の別の中身に頼る値／読めない（項目と台つき）、露出モードがMでない・読めない、ISO自動がOFFでない・読めない（台つき）、操作の記録を読めない（「記録のファイルは消さない・動かさないで、人が確かめてください」）、書く予定だった値が記録に無い。知らない符号は符号のまま出す。計画の値で比べるのは、記録に「値を選ぶ計画」があり、記録の一部が壊れていない時（`chosen_unresolved` かつ `history_damaged` でない時）だけ。それ以外（「写す」だけの履歴、記録の一部が壊れている時）は従来のAとBの比較で、差分は項目名で出る。壊れている時は、止めの文と読み直しの文に「操作の記録の一部を読めないので、両台の止めの対象の項目を本体で同じにしてから読み直してください」を足す。記録を全く読めない時は解けず、「記録のファイルは消さない・動かさないで、人が確かめてください」と出す。「写す」の履歴の文と動きは変えていない。
- 拒否の理由の文: 値を選ぶ計画の拒否は、CAM-Aにも通じる言い方にした（「CAM-B が」と決め打たない）。

**試験**

- `d810_settings_write_contracts`: パネルの開閉・選択・下書き・件数・読み直しと閉じる時の件数・製品の表で、段が開く行のセルだけが選べること・版が違う本体のロック・Mでない本体のロック・コピーの後にパネルが古くなること（`ScreenPanel*`）、計画から確定・実行・結果・止めの文・読み直し・拒否・12行・並び（`ScreenChosen*`）。偽の本体への要求の順（CAM-Bの全部→CAM-Aの全部）も見る。
- `preview_settings_write_chosen_contracts`（ONのbuildだけ。試験専用のtarget `a0_preview_settings_write_confirm_tests` の `--settings-write-chosen-smoke`）: 窓自身のコードで、ドロップダウンの通知・ボタンの状態・描画・確定の画面が描き終えるまで押せないこと・窓が低い／狭い時に押せないこと・最も長い行の幅・結果の画面・閉じた時のLiveの再開と、それをしない場合（撮影の止め・撮影の失敗・窓を閉じる途中・切断の失敗）を確かめる。製品の表（`InitSettingsWrite`）でも同じ窓を通し、CAM-Aを未確認として読ませた時はCAM-Aのセルがすべて選べないこと、CAM-Aを一致として読ませた時は表で有効な行のセルだけが選べて無効な行のセルでは選んでも何も起きないこと（製品の表と、CAM-AのISOだけを開いた試験用の表の両方）を見る。読み取りは偽の結果を渡す（カメラを開かない）。
- `preview_settings_write_ui_contracts`（`--settings-write-ui-smoke`）: 製品のexeで、パネルを頼んでも読めなければ開かず、Liveが動いている時は撮影の止めがあれば自動では止めず、止めが無ければ停止してから読み、撮影の失敗・窓を閉じる途中では読まずに諦めること。
- 製品のexeには、試験用の表も、`--settings-write-chosen-smoke` の入口も入らない（`preview_settings_write_binary_contracts` と `preview_settings_write_test_binary_contracts`）。AIは、この画面の値の選択と確定のボタンを、UIの自動操作では押さない（偽の本体の試験の中だけ）。

**※未検証**: ドロップダウンを閉じたままホイールや矢印キーで値を変えた時に、実際の窓が変更の通知を出すか（出ても下書きが変わるだけに作ってあるが、実際の窓では確かめていない）、実機のPropDescが列挙か範囲か（範囲で1024件を超えると、その項目は選べる値が無い扱い）、ISOのLo・Hiの符号化、日本語の表示名（名前を確かめるまで生の値を併記）、書く段の期限（6項目以上で120秒、※仮）、実機での書き込みのうち上の「実機の記録」に無い計画（CAM-BとCAM-Aの項目を混ぜた確定、5項目を1回で書く確定、途中で不一致になった時の止まり方）。

### #432 窓の題と「両台撮影」ボタンの名前が、読んだ校正に従う

窓の題は「A0 A/B Live + C（…） / 撮影・PC保存」で、括弧の中をライブの開始のたび（条件を読み直す所）に付け直す。起動した時の題が「仮Merge（未校正）」のまま変わらず、校正のある合成を見ているのに未校正と読める、という食い違いを直した（`preview_window_title.hpp`。どのビルドでも効く）。

| 読んだ条件 | 括弧の中 | 「両台撮影」ボタン |
|---|---|---|
| 条件 v3（改訂） | 校正あり・改訂 N | 両台撮影 → 合成を保存 |
| 条件 v2 / v1 | 校正あり・v2 / 校正あり・v1 | 両台撮影 → 合成を保存 |
| 条件のファイルが無い | 校正なし・仮Merge | 両台撮影 → 仮Merge保存 |
| 条件があるが読めない | 校正を読めません | 両台撮影 → 仮Merge保存 |

ビルドの印（探りのビルドの「探りbuild」、設定の書き込みのビルドの「設定の書き込みあり」）は題を作る関数にコンパイル時の定数として入っていて、ライブの開始のたび・条件を読み直すたびに、校正の状態と一緒に題に残る（印の文字列は、その機能を入れたビルドにだけ入る）。撮影結果を見る画面の見出しも、校正のある合成には「校正あり」、無い合成には「未校正」と出す。

試験: `preview_fixed_c_ui_contracts`（v1・v2・読めない・無い）と `preview_live_c_ui_contracts`（v3）が、窓の題とボタンの名前を窓から読み戻して確かめる（ビルドの印が付いている事も）。探りの `preview_live_capture_probe_ui_contracts`・設定の書き込みの `preview_settings_write_ui_contracts` も、ライブの開始の後の題に印と校正の状態の両方がある事を確かめる。`preview_pair_v3_ui_contracts` は、校正のある合成の見出しに「未校正」と出ない事を確かめる。

### #434 校正をやり直すボタン（`A0_BUILD_WPD_RECALIBRATION`、既定 OFF）

カメラの間隔を変えた時に、撮影の 1 組から CAM-B の校正を取り直して、新しい条件の改訂を足す。計算・確定・文は `recalibration_job.hpp`・`recalibration_text.hpp`（設計は [撮影の 1 組から校正を取り直す](design/recalibration-from-pair.md)）。ここは画面の側。OFF のビルドには入口も文字列も入らない（`preview_recalibration_binary_contracts` が exe の中を探す）。校正は「カメラの間隔を変えた時だけ」行う物で、撮影のたびには要らない。

**流れ**

1. 「校正をやり直す」（下半分の状態の行の右端。探りのボタンと同じ場所で、同じ配置の部品 `FlowButtons` で置く。ボタンの行を増やさない）。ライブが動いていて、両台撮影が押せる時に押せる。押すと C の場所に案内が出る（ライブは動いたまま。AF は使える）。案内は、いつ使うか・カメラを動かす時は平行に（高さ・ピント・ズームは触らない）・いつも図面を置く面に線や模様の多い薄い紙を平らに置く（置いた面が新しい基準の面になる。面の場所は特定しない）・紙の 4 条件。
2. 「撮影して校正する」。「両台撮影」と同じ入口・同じ期限（180 秒）・同じ失敗の扱いで 1 組を撮り、原画像だけを保存する（合成はしない。記録の種類は `wpd-recalibration-pair`）。撮影の道のコードは変えていない。撮影が失敗したら校正は始まらず、撮影の失敗の扱い（再撮影しない）がそのまま働く。
3. 計算。ライブは止めたまま（セッションを開かない、自動で開始し直さない）。段の名前と経過秒を出す。「中止」で止められる（何も書かない）。計算の間、AF・撮影・AF 枠・設定の読み取り・書き込み・ライブの再開は始められない。
4. 結果。画面は 3 通りに分かれる。上半分に見本（新しい校正で合成した縮小画像。桃色が新しい継ぎ目、灰色の点線が前の継ぎ目）と継ぎ目の切り出し、下半分に判定・理由・数の行。
   - 確かめて合っていた: 「この校正を使う」
   - 確かめられなかった: 「未確認の校正です」と、何が確かめられなかったか・継ぎ目のずれの結果を見せ、「未確認のまま使う」で人が選べる。既定のボタンにはしない（Enter では押されない）。押した後は「未確認の校正」と窓の題と C の欄に出し続ける
   - 確かめたら合っていなかった・何も作れなかった: 保存できない。理由と次にする事を出す。「撮り直す」「やめる（前の校正のまま）」だけ
5. 決めた後にライブを開始し直す（新しい改訂を読む。窓の題に番号が出る）。「撮り直す」は案内へ戻る（マットの道の結果からは、図面を外してマットだけの撮影（1/2）からやり直す案内になる）。

**マットの方眼で 2 台を校正する（2 回撮る入口）**: 案内には「撮影して校正する」と並んで「マットで校正（1/2）」がある（`wpd_recalibration_ui.hpp` の冒頭の注）。

1. 図面を外してマットだけにし、「マットで校正（1/2）」を押す。「撮影して校正する」と同じ撮影の入口・期限・失敗の扱いで 1 組を撮り、原画像を保存する（合成はしない）。計算は始めず、ライブを開始し直して案内に戻る（ログ `recalibration_ui mat_shot_saved=1 ... job_started=0`）。案内は「校正をやり直す（マット 2/2）」に変わり、図面をマットの真ん中に置いてカメラに触らない事を案内する。ボタンは「図面を置いて撮る（2/2）」と「やめる」だけになる。
2. 図面を置いて「図面を置いて撮る（2/2）」を押す。2 組目を同じ入口で撮り、1 組目をマットだけの組として渡して計算を始める（ログ `recalibration_ui job_started=1 mat_pair=1`）。計算・結果・決める操作（「この校正を使う」／「未確認のまま使う」／「撮り直す」／「やめる（前の校正のまま）」）は上の 3〜5 と同じ。マットの道が断った時の符号は、設計の 5 節の表（`mat-refused` ほか）。

途中でやめた時と失敗した時:

- 2/2 の前に「やめる」を押すと、マットだけの組は使わずに捨て、前の校正のままになる（状態の行「校正をやめました。マットだけの撮影は使いません。前の校正のままです。」）。撮った原画像はその撮影の記録のフォルダに残り、消さない。
- 1/2 か 2/2 の撮影が失敗した時、撮影が始まらなかった時、窓を閉じた時も、マットだけの組を捨て、校正は始まらない。撮影の失敗の扱い（再撮影しない）はそのまま働く。
- 計算の「中止」は上の 3 と同じで、何も書かない。

撮り直した時: 結果の画面で「撮り直す」を押すと、マットだけの組は持ち越さず、最初の案内（「撮影して校正する」「マットで校正（1/2）」）に戻る。マットの道は 1/2（マットだけの撮影）から撮り直す。※要確認: 結果の理由の文のうち、図面の向きや紙のずれで断った時の文は「図面を置いて撮るところからやり直してください」と案内するが、今の画面ではマットだけの組を持ち越さないので、1/2 から撮り直す事になる。

確定の前の画面に「確定すると、前の校正へは今はボタンで戻せません（もう一度校正が要ります）」と出す。profile が違う改訂へは今の `rollback` で戻れないため（戻すボタンは作っていない。できない事を約束しない。道具に戻す道ができたら、この文と一緒にボタンを足す）。

**1000 画素の幅**: 足したボタンは client 幅 1000 画素で全部見えて押せる（入口は状態の行の右端で、状態の文はその分だけ狭くなる。流れのボタンは下半分の C の場所で、ボタンの行が折り返して下がった分（`PreviewLowerShift`）だけ下に置き、狭ければ次の行へ折り返す。見本と切り出しは上半分で、`PreviewTopShift` だけ下に置く。文は折り返す）。

**組み合わせ**: 探り（`A0_BUILD_WPD_LIVE_CAPTURE_PROBE`）または設定の書き込み（`A0_BUILD_WPD_SETTINGS_WRITE`）と同時に ON にすると、CMake の configure が止まる。探りは設定の書き込みと同じ理由（別の原因を観察に混ぜない）。設定の書き込みは窓の最小幅を決めるため、校正の画面を検査する幅（1000・500）が窓に作れず、校正の smoke の 2 つの check が通らない（組み合わせで実際にビルドして確かめた）。

**一つの仕組み**: 結果の画面の見本は、撮影が使う合成の関数（`ComposePairWithSelection`）に、確定で書く改訂そのものを渡した物。確定の後にライブの C と次の保存 JPEG が読むのは、その書いた改訂（同じ SHA-256）と同じ profile。画面用に別の計算や別の値は持たない。

**未確認の印**: 条件の書式に印を置く場所が無い。確定したプログラムの実行の間は必ず出す。起動し直した後は、確定の時に撮影の記録のフォルダへ書かれる `confirmation.json` が、有効な改訂の SHA-256 を名指しして `unverified` が真の時だけ出す（読めない・無い時は出さずログに 1 行）。読む欄は `schema`・`revisionSha256`・`unverified` の 3 つだけで、基準と対象のカメラの欄は読まない。確定の後に手直しの改訂が重なると、SHA-256 が変わるので出ない。

**入口の注**: 撮影のあとで合成が置けない・位置合わせの警告に位置の超過がある・推定が決まらず G4・ゲートの原因が pose、のどれかなら、状態の行に 1 行（「カメラの位置が大きく変わったようです。…「校正をやり直す」を押してください」）を足す。基準の姿勢が範囲の外（手直しの結果）の時は、案内を出すがボタンは押せない（条件が読めないため）。

**試験**: `preview_recalibration_ui_contracts`（`--recalibration-ui-smoke <rig profile v2 の fixture> [<画面の写しを置くフォルダ>]`。カメラ・ロック・機械の設定フォルダは使わず、一時フォルダ。計算は即座に返す作り物、job と確定は本物）。窓の幅 1000 での位置、案内・撮影・計算・結果の 3 通り・確定・やめる・撮り直す・中止・撮影の失敗・窓を閉じる、を通す。

### #309 段 1a 両台撮影の時のライブの 1 コマの保存（`A0_BUILD_WPD_LIVE_FRAME_RECORD`、既定 OFF）

ライブの枠の画素と撮影画像の画素の対応（ADR-0036 決定1の2・4 の S）を、机の上で測るための記録。「両台撮影」を押した時に PC がもう持っているライブの最後の 1 コマ（A・B）を、その撮影の非公開の記録の置き場へ残す。カメラへの命令は 1 つも増えない。ライブ・撮影・設定・校正の順序と gate は変えない。

**作り方**: 専用の build フォルダで `-DA0_BUILD_WPD_LIVE_FRAME_RECORD=ON`。`build/reference` では configure が止まり、ON の configure は警告を出す。校正（`A0_BUILD_WPD_RECALIBRATION`）とは一緒に作れる（校正の組は記録しない）。OFF の build にはヘッダが読まれず、入口もログの文字列も入らない（ヘッダ自身が、macro なしの compile を `#error` で止める）。実機で使う前に、体・回数・止める条件についての所有者の了承が要る。

**いつ何を写すか**
- 押した時（`RequestCapture` の両台撮影の道で、`merged.mutex` を抜けた後・ライブを止める前）に、カメラごとに自分の mutex だけを取って、最後にデコードしたコマ（`pixels`。保存の向き、回していない、縮めていない）を BGR に写す。コマ数、そのコマの古さ（ms）、本体の頭の語（使える時だけ）も一緒に持つ。どちらかのカメラにコマが無ければ何も持たず、ログに `reason=no_frame` を 1 行出す。
- 書くのは撮影の worker で、原画像 2 枚の保存を確かめた直後（合成の前）。合成が飛ばされても失敗しても、記録はそのまま残る。
- 1 台だけの撮影・校正の組では写さない・書かない。

**置き場と名前**（実行時の相対。`<撮影の記録の置き場>` は合成の `review` の親）
- `<撮影の記録の置き場>\live-frames\CAM-A.png`、`CAM-B.png`: ライブの 1 コマの可逆な BGR コピー。
- `<撮影の記録の置き場>\live-frames\live-frames.json`: 形式 `a0.dev.live-frame-pair/1`、目的、`notOriginal: true`、`stitchInput: false`、取り付けの向き、条件ファイルの SHA-256（読めた時だけ。無ければ null）、押してから原画像の保存までの ms、カメラごとの別名・ファイル名・幅・高さ・向き（`stored`）・コマ数・押した時の古さ・頭の大きさ（ライブと撮影画像。使えなければ null）・同じ撮影の原画像の SHA-256。パス・機体の識別子・PC の名前は書かない。
- 上書きしない。3 つのどれかが（`.partial` も含めて）既にあれば、何も書かずに `exists` を返す。PNG は `WriteBgrPngNoOverwrite`、JSON は `.partial` に書いてから rename。途中で失敗しても、書けた分は消さず上書きもしない。

**ログ**（1 行。パスなし・別名は A・B）
- 書けた時: `live_frame_record saved=2 frames=A:<n>,B:<n> age_ms=A:<n>,B:<n> press_to_originals_ms=<n> not_original=1 stitch_input=0`
- 書けなかった時: `live_frame_record saved=0 reason=<札>`。札は `no_frame`・`no_run_folder`・`exists`・`invalid_input`・`refused`・`write_failed`・`error`。

**失敗の扱い**: 書けなくても撮影は成功のまま、合成も今どおり作る。再試行しない。

**使い方の決まり**: 保存したコマは測るためだけに使う。原画像ではなく、合成・推定・確定した位置・profile の入力にならず、アプリのどこでも読み戻さない。書き出さず、公開のリポにも入れない。測りは、2 枚と同じ撮影の原画像（JSON の SHA-256 で対応を確かめる）を製品の画素の約束で縮めて、区画ごとに比べ、カメラごとに横と縦の倍率とずれの 4 つの数（`StillToLiveMapping` と同じ意味）を当てる。その道具はリポの外に置く。押してから原画像の保存までに時間がかかる（`pressToOriginalsMs` に残る）ので、場面が静止している時にだけ使える。

**試験**: `live_frame_record_contracts`（書いた PNG の読み戻しがビット一致・JSON の欄・パスを含まない・2 回目は上書きしない・置き場が無い時は投げずに札を返す・ログ行。カメラ無し）、`preview_live_frame_record_source_contracts`（OFF の build に入口が無い事を source で確かめる）。ON の build の `preview_pair_v3_ui_contracts` は、本物の `SavePairReview` を通して記録が書かれる事と、コマが渡されない時の `no_frame` の行も確かめる。

### #309 段 2 ライブの枠と撮影画像の対応 S を、raw からライブの画素への 1 段に入れる（`A0_WPD_LIVE_VIEW_MAP_A`・`A0_WPD_LIVE_VIEW_MAP_B`、既定は空）

ライブの枠の画素と撮影画像の画素の対応 S（ADR-0036 決定1の2）を、カメラごと（CAM-A・CAM-B）の値として C の計算に入れる口。S は `live = scale * raw + offset`（x と y それぞれ）。raw は撮影画像の保存の向きの画素の番号、live はライブの枠の保存の向きの画素の番号で、暗黙の半画素のずれは無い（型は `StillToLiveMapping`）。向きを変える（取り付けが 180 度回転の時）のは S を当てた後。

**1 か所**: raw からライブの画素への 1 段は `LiveViewOfRaw`（`fixed_composite_preview.hpp`）だけ。A の表、B の表、推定器が使う登録済みの B の写像、B の表の焼き直し（`RebakePreviewB`）は全部これを通る。以前は同じ式が 2 か所にあった。

**値の出どころ**: `LiveViewMapsFor(view_width, view_height)`（`live_view_frame_map.hpp`）だけ。ライブの枠が 640x424 で、値の入った build の時だけ、その値（`measured`）。値の無い build と 640x424 以外の枠は、名目の S（倍率 = 枠の大きさ / 7360 と 4912、ずれ 0。測る前の仮定そのもの、`nominal`）。計画（`FixedPreviewPlan::view_maps`）が、表を作った S と出どころを持つ。

**値の入れ方**: 開発用プレビューの build の CMake の cache 値 2 つ。それぞれ `scale_x,scale_y,offset_x,offset_y`（カンマ区切り、空白なし）。2 つとも空（既定）か、2 つとも入っているか。
- 数の形（符号・整数部・小数部・指数）は configure が確かめ、違えば止まる。止まる時も値は表示しない。
- 値が入っている時だけ、`A0CameraStitcher.WpdDualPreview` に compile definition として渡る（数 8 つと、2 つの文字列の SHA-256 の頭 8 桁）。試験の binary にも、ファイルにも渡さない。`build/reference` では止まる。
- configure の出力は「値あり（値は出さない）」と 8 桁の札だけ。
- 値はこのリポジトリに書かない（コード・試験・文書・commit・Issue のどこにも）。操作 PC で configure する時のコマンドラインの値としてだけ持つ。試験は合成の値だけを使う。
- 入れた値の形の検査（有限、倍率が名目の ±1 %、ずれが ±3 ライブ画素）は compile の時に行い、外れると build が止まる。黙って名目に戻さない。
- 本体を替えたら測り直す。

**ログ**: 描き方の決定の行（`C composite mode=fixed-composite ...`）の終わりに、`live_view_map=measured live_view_map_id=<8 桁>` か `live_view_map=nominal` を足す（v2・v3 の C のみ）。値そのものは出さない。

**変えない物**: C の格子の刻み・継ぎ目の列・混ぜ幅は名目の倍率のまま（紙面をどれだけ細かく標本にするかで、位置の正しさには効かない）。JPEG の経路は S を使わない。推定器・範囲・`applyBeyondEnvelope`・止める線・画面の文（「未確認」の表示）は変えない。ライブの推定が S の誤りを h0 などで埋めていた分は、S を入れると写真の推定に寄る見込み（※実機での確かめは別）。

**試験**: `preview_fixed_composite_v2_contracts`（A と B で違う S の計画の表が、全出力画素で `LiveViewOfRaw` とビット一致・両方の取り付けの向き・値の無い build は名目で出どころが `nominal`）、`preview_fixed_composite_v3_contracts`（登録済みの B の表と焼き直しも同じ）、`preview_live_view_frame_map_contracts`（値のある build の出どころ。合成の値を自分で持つ小さな試験）、`m2_live_capture_agreement_contracts`（製品の写像を通らない縮め方で、S のある枠を作り、S のある計画では写真の推定と線の内で合い、名目の計画では合わない）。
