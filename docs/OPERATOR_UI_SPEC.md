# 操作者画面・警告・失敗復旧仕様

## 2026-09-23 修正版のローカル確認用候補

clean commit `c415668bbae4a858402960678aa529fc4e3857e6` から `software-c415668-01` を新規生成しexit 0（候補系列4/5）。完成manifest SHA-256は `F620F54BE5903057B1CB143908D4BF5E5AB84AFF1A64DBFF1F98E717CEE35752`。SDK root空の専用native build、本体/CLI publish、同梱apphostのdescribe v3、23ファイルのsize/hashを照合した。旧v2/v3候補のmanifest hashも不変で、上書きはしていない。

新候補のAgent pathを指定した表示/起動拒否契約は1回PASS（当該系列累計3/5）。新候補のmanifestをsoftware-onlyと認識し、fake VMの未取得表示を確認。候補23ファイルのhashは試験前後で不変。これは実GUIのクリック・表示受入ではなく、SDKをロードする試験でもない。Computer Useの接続失敗により本体GUI起動は行っていない。SDK非同梱・framework-dependent・clean PC未検証・実機/品質/配布未承認を維持する。実機preview枠は3/5のまま。独立レビューの台数/設定値の未照会表示指摘は修正され、最終PASS、追加の表示契約もexit 0。

## 2026-09-23 SDK非同梱候補の実機開始拒否と未取得表示

実行ファイルの存在を緑色の接続確認として扱わない。launcherは `candidate/app/<agent>.exe` の一段上にある `candidate.manifest.json` を最大64KiBで読取り、schemaVersion 1・local-software-candidate・sdkIncluded falseなら「SDK非同梱のソフトウェア確認用候補。カメラ未照会」と表示してSingleCamera開始を無効化する。直接 `--hardware-single` の引数経路にも同じ拒否を適用し、クリック時にはmanifestを再確認する。manifestの追加fieldsは許容するが不正JSON・重複・型/数値overflow・過大・読取不能・reparse等は開始不可。manifest欠落やSDK同梱宣言trueも「SDK・実機接続は未確認」であり、既存のfail-closed readiness画面に進めるだけである。このmetadata確認はSDKをロードせず、カメラやAgentも起動しない。

readinessのSDK未提供・読込み失敗は台数を未取得と表示する。未提供だけを未照会とし、読込み失敗から「カメラへ一切触れていない」とは推測しない。その他の失敗も、既存sdkStatusProbed/identity-boundまたは台数列挙後の固定binding結果がない限り既定0/0を接続0台と表示しない。spoolInspectedがfalseのカードは未照会、sdkStatusProbedがfalseの設定値等は未取得とする。撮影可否・設定・retry・protocol schemaは変更していない。

検証: 最新OperatorShellTests Release buildはexit 0、warning 0/error 0。`--software-candidate-launch <software-a1aa215-01のAgent絶対path>` は2回ともPASS（新規表示/起動拒否系列2/5、2回目はレビューで修正した設定要約の未取得表示も検査）。実物の多field manifest認識、software-onlyの直接引数拒否、SDK宣言true/欠落の未確認表示、不正/重複/overflow/過大拒否を確認。fake VMでSDK未提供・読込み失敗・profile不正・readiness例外を未取得とし、確定したcamera_count_mismatchの0/0とは区別、撮影/LV呼出し0を確認した。最初のSDK-free native再buildは既存C4819警告24件、error 0。アクセス拒否/reparseの実環境故障注入、視覚的GUI受入、実機受入は未実施。旧凍結候補を変更していない。

画面確認はComputer Useの `list_apps` がtimeoutとなり、2秒後の同一読取り再試行とkernel reset後の最終読取りも失敗したため中止。アプリ起動・GUI入力・SDK操作は行わず、GUI合格とはしない。ソフト検証後のA0関連processは0だった。

## 2026-09-22 契約v3のローカル候補

clean commit `a1aa21565661fc80db97d5f89e52dbab44cc062e` から `scripts/New-LocalSoftwareCandidate.ps1 -CandidateName software-a1aa215-01` を1回実行しexit 0（候補系列累計3/5）。新規専用native buildをSDK root空で構成し、本体/CLIを別publish、23ファイルのsize/hash、両Foundation一致、同梱apphostのdescribe v3/build/source一致を確認した。既存native C4819警告あり。manifest SHA-256は `5EC8B1230779E10FD3A773BC78ACB65F947C36BE48FACC831EE1F2162561054E`。旧v2候補は上書きせず、旧manifest hashも不変だった。

同梱CLI DLLを指定してOperatorStatusTestsを1回実行しexit 0（状態照会系列累計5/5、初回compile failureを含む）。実pipeで別CLI processから合成状態の照会、instanceの正規形式/起動時刻違い、未知命令/過大要求拒否、拒否後の継続、終了を確認し、候補23ファイルは試験前後でhash不変。保存結果検証系列は既に5/5のため再実行していない。SDK/WPD/GUI操作/実機操作は0回。試験hostは合成observerであり、本体MainWindowや異セッションからの実接続、視覚的GUI受入、clean PC、二台実機の証拠ではない。新候補もSDK非同梱・GUI/実機未受入・配布未承認のまま。機械操作入口はこのv3候補を固定指定するよう更新した。

## 2026-09-22 本体状態の正規読取り経路（開発ソースv3）

ReviewCli契約v3に `gui-status --instance <PID-UTC起動ticks>` を追加した。MainWindowのバージョンダイアログでinstanceを提示し、GUIと同じDispatcher上からUiState/busy/live-view/撮影可否/履歴可否/終了中を観測する。照会はCommandを呼ばない。Launcher/HardwareSingleは対象外。固定prefix pipe、CurrentUserOnly、client/server双方の同一Windows session、process開始時刻と保持handle、OS pipe server PIDを照合する。5秒の協調deadline・要求256/応答4096 bytes、status固定命令だけ。停止したinstanceへ再接続/fallback/自動再試行しない。観測された可否は業務承認ではなく、撮影・採用の命令は追加していない。

server契約version/buildと観測時刻を返し、CLI自身のbuildと区別する。通信障害でカメラ状態を変更しない。終了時は既存のSDK/Agent終了確認を先に維持し、その後status endpointを閉じる。終了確認が失敗して本体が残る場合、そのまま観測可能とし、lease解放やカメラ強制終了を行わない。具体的手順・限界は [機械操作入口](MACHINE_OPERATION.md) を参照。

検証（実機0回）: 新OperatorStatusTests系列は4/5消費（初回compile error CS9135、修正後実pipe/CLI試験3回PASS。追加ごとにserver version/oversized拒否/同sessionサーバー検証を確認）。実CLI子processから明示instanceの値を取得し、非正規ID/開始時刻違い/未知命令/サイズ超過を拒否、拒否後endpoint継続、Dispose完了を確認した。WPF最新buildはexit 0、warning 0/error 0。新試験をM3ソリューションへ登録し、初回はDualCameraFlowTestsのassets未復元でNETSDK1004、当該projectを復元後のsolution buildはexit 0、warning 0/error 0。既存verify-review native統合をv3で1回回帰確認しPASS（当該系列累計5/5、以後根拠なく再実行しない）。独立read-onlyレビューPASS。

実GUIに表示されたinstanceからの照会、異Windows session拒否の実行試験、実GUI通常終了後の拒否、最新v3の梱包は未検証。合成observerを用いた実pipe試験を実GUI/実機証拠にしない。既存凍結候補 `software-f9cafd4-01` は契約v2のまま保持し変更していない。GUI操作、対象結果表示、採用認可、撮影/次の準備への外部AI命令は未完で、roadmap stage 5はpartial。

## 2026-09-22 別コンテキストからのCLI発見

READMEから [正規機械操作の入口](MACHINE_OPERATION.md) へ接続した。対象を固定候補 `software-f9cafd4-01` とし、記録されたmanifest hash/source commit/23ファイルのsize・hashを照合した後に同梱CLIのdescribeへ進む。Windowsローカル・同一利用者の読取り権限、対応version、保存先を推測しないこと、空結果/観測不能の区別、非対応のGUI操作/撮影/採用を明記した。

2026-09-22 22:08 JST頃、会話履歴を渡さない独立担当がREADMEから文書を発見し、文書中の照合手順を実行して全件一致を確認。その後のdescribeは一回のみ、exit 0、appId `a0-camera-stitcher-review-cli`、version 2、build `1.0.0+f9cafd4e2b01f90e484ec20c949b0d33a8ea3779`、environment `Windows-local standalone read-only`、operations `describe/reviews/verify-review` を取得した（発見系列1/5）。実データ照会・GUI操作・実機操作は0回。これで当該候補の静的配置/読取り契約発見は確認したが、起動中GUI instance発見・業務更新・AI採用認可・製品全体の機械操作適合は未完。新しい候補を自動選択する機能は設けていない。

## 2026-09-22 SDK非同梱ローカル候補

GUI確認追記（新規GUI候補系列1/5、実機0回）: `software-f9cafd4-01/app/A0CameraStitcher.M3.OperatorShell.exe` を引数なしで一度起動。起動モード選択の実ウィンドウとaccessibility treeを取得し、明示SIMULATED選択、HardwarePending表示、選択前にカメラ操作を開始しない案内を確認した。ただしSIMULATEDボタン入力は `coordinate input geometry is unavailable`、再観測後の前面化は `failed to activate captured window`。起動画面のままで履歴操作へ未到達、GUI受入はInconclusive。画面取得はアプリ描画を示さず、OS上にLockAppあり（存在だけではロック確定の証拠ではない）。追加入力を停止し、操作者のデスクトップ確認を待つ。OperatorShell PID 19656の起動画面を残した。CameraAgent/DualCameraAgentプロセスはその時点で検出されず、候補23ファイルのSHA-256は全件manifestと一致。採用・撮影・SDK/WPD操作を実施していない。起動検出を履歴導線・正常終了・実機受入の合格へ読み替えない。

`scripts/New-LocalSoftwareCandidate.ps1` はcleanなcommitから本体とReviewCli v2を新規候補へpublishする。既存候補・native buildの再利用は禁止。候補専用の新規native buildをSDK root明示空・VS2022 x64でconfigure/buildし、同梱ファイルを許可リストで限定する。開始/終了時のsource状態を確認し、commit・recipe SHA-256・全同梱ファイルのsize/hashを完成manifestへ記録する。失敗時は未完成候補を残し、上書き・自動再試行しない。

ソフトウェア候補 `build/local-software-candidates/software-f9cafd4-01` をsource commit `f9cafd4` から1回で生成しexit 0。既存nativeソースのC4819警告あり。完成manifest SHA-256は `2A284F550F0AC68070E9333466407301D642C92728FB7A4D7218845D7BBE0117`。23ファイルのsize/hashを照合した。同梱apphostのdescribe v2成功、同梱CLI DLLと同梱native adapterを使う `ReviewCliTests ... --packaged` はexit 0（verify-review系列累計4/5）。正常結果、種別/ID、不正metadata、原画像欠落/改変、採用拒否を合成fixtureで検証し、候補23ファイルのhashが前後不変だった。既存候補名での再実行は生成前に拒否されmanifest不変（候補系列2/5、生成1回＋拒否確認1回）。テストproject buildはwarning 0/error 0、初回の誤ったproject名はMSB1009でテスト未実行、訂正後build成功。独立レビューの既存native出力再利用とdirty出所の指摘は修正済み。

本候補はSDK・撮影画像を含まないソフトウェア確認用であり、実機用候補・GUI受入・配布承認・releaseではない。.NET 10 Windows Desktop runtimeとnative runtime依存があり、clean PC未検証。ライセンス文書2件は同梱するが再配布審査を代替しない。稼働中GUIへの外部AI操作、AI採用代行、新セッションからの配置発見、実GUI導線、二台同時Live View、撮影/品質の受入は引き続き未完。今回実機操作0回、preview枠2/5のまま。

## 2026-09-22 正規CLIの保存結果検証（契約v2）

`ReviewCli`に `verify-review --product-root <固定ローカルdriveの既存product root絶対path> --result-id <空でない小文字GUID N> --expected-kind <Product|Simulated>` を追加した。`describe`が入力・出力・制限・権限を返す。`reviews`のrootはoperator-reviewディレクトリ、`verify-review`のproduct-rootはその親であり区別する。契約versionは2。従来のmetadata一覧とJSON envelope形状は維持するが、呼出側はversionとoperationsを確認する。

検証対象は既存Pendingの1結果のみ。確認記録を読み、GUIと同じ `VerifyHistoricalReviewAsync` でmanifest・左右原画像・合成をnative decode/hash検証し、最後に確認記録を読み直して途中変更がないことを確かめる。CLIが実行できるのは配置ディレクトリ直下の固定名 `A0CameraStitcher.M2Adapter.exe` のみ。任意exe引数・環境変数上書き・shell経由を設けない。exeと祖先のreparse/UNC/device/ADS/非固定driveを拒否し、exe read-lockを保ちながらhash取得・起動する。既存directory・lockがなければ作らず観測不能を返す。同じWindows利用者のfilesystem読取り権限を使用し、昇格しない。

結果は対象fingerprint、結果ID/撮影ID、宣言されたreviewKind、manifest hash、合成とCAM-A/Bの相対path/hash/寸法、原画像size、adapter hash、metadataの更新時刻/観測時刻を返す。絶対path・画像bytes・SDK個体情報・自由文例外は返さない。reviewKindは保存記録の種別であり、機材の実在やhardware acceptanceの証明ではない。観測後にファイルが変わらない保証や採用の許可にはならず、採用はその時点で再検証する。

`invalid_input`、`invalid_metadata`、`invalid_artifacts`、`access_denied`、`observation_unavailable`、`observation_timeout`を区別する。対象画像ファイルの欠落/改変はinvalid_artifacts、固定adapterの欠落はobservation_unavailable。verifyには40秒の協調deadline（内部artifact検証30秒）があり、自動再試行なし。OS同期I/Oの強制停止を保証しない。SDK/WPD/CameraAgent・撮影・採用・削除・再合成は実行せず、`accept`/`capture`は非公開のまま。

この段階で確認したのはテスト用の独立CLI配置＋自製M2adapterによる正規read-only経路である。実配布候補への同梱、新セッションからの発見、稼働中GUI instanceへの認可済み業務操作、AIの採用代行承認、実GUI/実機受入は残件。CLIの成功を主要業務全体の機械操作適合にしない。

統合検証: ReviewCliのRelease buildはexit 0（warning 0/error 0）。`dotnet run --project tests/m3/ReviewCliTests/A0CameraStitcher.M3.ReviewCliTests.csproj -c Release --no-restore -- <ReviewCli.dll絶対path> <M2Adapter.exe絶対path>` は、検証項目追加に合わせた3回すべてexit 0（新規系列3/5）。実CLI＋native子processでdescribe v2、ID/種別分離、adapter不足、原画像欠落・改変、不正JSON、未知/重複引数、非公開採用拒否を確認。返された相対path/hash/寸法と実fixtureを照合し、製品保存root内の全ファイルSHA-256が読取り前後で不変であること、JSON文字列を展開して絶対path漏れがないことを確認した。従来のmetadata CLI契約もDLLを1回実行してexit 0（系列累計2/5）。独立レビューの欠落分類指摘を修正しPASS。実機操作0回、GUI受入・実配布確認なし。

## 2026-09-22 過去Pendingの明示採用

本節は次節の閲覧のみの導線を更新する。「ファイル → 未採用の履歴」で、保存結果を再検証し、合成/CAM-A/CAM-Bを選んで詳細表示できる。確認状況の件数は案内であり、3枚すべての表示や追加のチェックボックスを採用の必須条件にしない。選択した結果を詳細表示した後、人が「採用を記録」を一回押すことで採用を開始する。画像表示だけでは採用・撮影しない。

採用時はもう一度nativeのmanifest検証・JPEG decodeとmanaged hash照合を行う。表示時と同じ結果ID・撮影ID・運用種別・manifest hash・原画像/合成のhash/path/寸法/profileか確認し、左右原画像・合成・manifestのread-lockを保存完了まで保持する。既存確認記録のlockを取得し、`.partial`なし・期待したPendingと全フィールド一致を確認してから、Acceptedを`.partial`→flush→atomic rename→再読取りで記録する。確認記録のroot/lockがない場合は作らない。変更済み・採用済み・不完全な記録は拒否し、自動再試行しない。

保存結果不明時は当該採用操作を再送しない。明示的に履歴を読み直して状態を確認する。採用中の「閉じる」は保存処理へcancelを送らず、結果確定まで本体の操作ゲートとwindowを維持する。閉じる要求があっても、失敗・timeout・不明の場合は警告を表示したwindowを残し、操作者の次の判断を待つ。元の結果を削除・変更せず、保存結果が不明な間は「撮り直しの準備へ」を無効化して結果画面を維持する。状態を解決するために許すのは同じ結果への明示的な採用操作だけであり、採用成功後も次の撮影は自動開始しない。本体で現在確認中の同じ結果を履歴から採用した場合は、採用状態だけを本体へ反映する。

統合後のsoftware-only確認（2026-09-23、commit `5d9d0ea`）: `dotnet run --project tests/m3/OperatorShellTests/A0CameraStitcher.M3.OperatorShellTests.csproj -c Release --no-restore -- --review-ux` を1回実行し、対象の採用保存不明・同一結果への明示再操作を含む5件すべてPASS、exit 0。初回はCMakeがPATHに無くbuild前にexit 9009となったため、Visual Studio Build Tools同梱CMakeを一時PATHに追加した。これはfake/ローカル確認であり、実GUIの目視・外部AIによる採用・実機撮影の受入ではない。

これは合成結果の人による採用であり、rig承認・実機成立・品質の自動合格を意味しない。正規外部AI操作、実GUI操作の受入、二台同時Live Viewおよび撮影/品質の実機確認は未完了。roadmap stage 5はpartialのまま。

統合検証（実機0回）:

- `dotnet run --project tests/m3/HistoricalReviewTests/A0CameraStitcher.M3.HistoricalReviewTests.csproj -c Release --no-restore -- <build/worker-selection-stub/Release/A0CameraStitcher.M2Adapter.exeの絶対path> --acceptance` は1回目でexit 0。実native子processと合成fixtureで、既存storage必須、manifest/原画像変更、古いPending、cancel、partial、重複採用の拒否、保持中4ファイルの書込み拒否、manifest open失敗時のlock解放、採用の再読取りと原画像保持を確認した。
- 同じHistoricalReviewTests DLLを従来の読取り検証引数で1回実行しexit 0（当該系列累計4/5）。従来のv1/v2、欠落・改変・ID不一致の拒否を回帰確認した。
- `dotnet run --project tests/m3/OperatorShellTests/A0CameraStitcher.M3.OperatorShellTests.csproj -c Release --no-restore -- --historical-review-window` は今回3回ともexit 0（前回compile失敗を含む系列累計5/5、追加実行なし）。採用開始は一回の明示操作のみ、表示後は未採用維持、結果変更で表示件数をリセット、結果不明時の再送禁止、成功時の候補除去、起動時Pending一覧の採用後更新、撮影0を検証した。

独立レビューで、採用中の閉じるによるpartial誘発、古いPending表示、失敗時にclose要求へ従って警告が消える問題を修正した。最後のclose条件修正は上限到達後のため同系列を再実行せず、`dotnet build tests/m3/OperatorShellTests/A0CameraStitcher.M3.OperatorShellTests.csproj -c Release --no-restore -v quiet`（exit 0、warning 0/error 0、47.06秒）と独立コードレビュー（確定blockerなし）で確認した。実windowの終了競合操作・描画受入は未検証であり、ソフトテストを実GUI/実機受入へ読み替えない。

## 2026-09-22 過去Pendingの本体閲覧導線（7a55fc2時点の検証記録）

本体の「ファイル → 未採用の履歴（閲覧のみ）」から、同じproduct rootの確認記録を25件単位で読み取る。ページ内のPendingかつ運用種別一致（Product/Simulated）のみを開く対象にし、採用済みだけのページでも次ページへ進める。OriginalsOnlyはこの画面の対象外。明示選択した合成/CAM-A/CAM-Bの1枚を、保存済みmanifest・左右原画像・合成画像の再検証後に詳細表示する。画像を開く際にも同じread-lock付きstreamでSHA-256照合とdecodeを行う。SIMULATED表示は実機受入へ読み替えない。

起動確認前・起動失敗・撮影/復旧/AF/Live View中・カメラ状態不明時は入場不可。binding ReadyにもSDK所有が残り得るため、この版はbinding開始前のみ許可する。履歴modal中は本体をbusyにし、復旧経路を含む撮影も明示的に禁止する。閉じると元の結果確認状態を維持し、確認記録の採用・再撮影・再合成・設定変更・SDK/WPD操作を実行しない。再検証timeoutは表示を中止し自動再試行しない。

この導線は閲覧のみ。履歴からの明示採用、正規外部AI操作、実GUIの操作受入は別の残件であり、roadmap stage 5を完了扱いにしない。

統合検証: `dotnet build tests/m3/OperatorShellTests/A0CameraStitcher.M3.OperatorShellTests.csproj -c Release --no-restore -v quiet` はexit 0（既存native文字コード警告18件、error 0）。追加した初期化失敗テストのconstructor引数不足で最初の`dotnet run ... -- --historical-review-window`はcompile失敗となった。引数を修正した2回目はbuildを含めexit 0、`PASS historical review window gates, paging and same-stream image verification; hardwareOperations=0`。この新規系列は2/5回（試験実行は1回）で、実機preview枠は2/5のまま。実ファイルの27件ページング、初期化前/失敗後・Live View/終了不明時の入場拒否、履歴中の操作禁止、同一streamでの画像hash照合・変更拒否をソフト試験で確認した。Windowを人が操作した受入ではない。独立コードレビューの指摘（復旧経路ゲート・重複例外処理）を修正しPASSを取得した。

## 2026-09-22 実つなぎ目への移動

合成時の実レンダリングで、両原画像が寄与する領域（0 < feather weight < 1）から50% blendに最も近い代表点を選び、crop後の出力pixel座標をmanifest v2へ記録する。画面の「つなぎ目へ移動」はその点を100%表示で中央付近へスクロールする。画像全体の中央を代用しない。viewport端ではscroll可能範囲に収めるが、記録座標を別点に変更しない。

v1/記録なし/重複JSONキー/型不正/範囲外/出力size・SHA-256不一致/実bitmap寸法不一致ではボタンを無効にする。v1 manifestはnative側の既存結果読込を維持し、つなぎ目情報のみ「なし」とする。原画像とrig profileを変更せず、品質合格や人の採用を自動判定しない。

親による統合確認（今回実機0回）:

- `dotnet build src/m3/OperatorShell/A0CameraStitcher.M3.OperatorShell.csproj --no-restore -c Release -p:M2AdapterBuildDirectory=.../build/seam-navigation-wpf` はexit 0、warning 0/error 0、18.08秒。画面を実際に開いた受入ではない。
- 非対称cropの回帰試験を追加し、出力幅22に対してseam X=9（画像中央X=11ではない）を確認。`ctest --test-dir build/seam-navigation-native -C Release -R '^m2_offline_stitcher_contracts$' --output-on-failure` は1/1 PASS、3.73秒、exit 0。合成・v2保存・再読込・元画像保持の実nativeコードを合成fixtureで検証した。
- FoundationTestsをRelease再ビルドして同worktreeのDLLに `--seam-navigation` を指定し、1/1 PASS、exit 0。型不正・重複座標・旧schema・範囲外・同サイズ別内容の画像を拒否する。実機画像や実WPF scroll/DPIの操作確認は未実施。

先行並行担当のWPF build 2本は終了コードを回収できず合格扱いしない。親がOSで両プロセスの非残存を確認してから上記1回を実行・回収した。native buildで一度誤ったtarget名を指定しMSB1009になったが、CMake記載の `m2_offline_stitcher_contracts` へ訂正してbuild exit 0を確認してから試験した。新機能の合格根拠は上記の最終統合結果とし、これらの失敗/結果不明をPASSへ読み替えない。

## 2026-09-22 統合確認

`d500cac` の統合先で既存依存をlocked restoreし、`dotnet build tests/m3/OperatorShellTests/A0CameraStitcher.M3.OperatorShellTests.csproj --no-restore -c Release` はexit 0（既存native文字コード警告26件、error 0）。生成した同worktreeのDLLを `--hardware-single-history` で1回実行し、`PASS hardware single historical review is read-only and fail-closed`、exit 0を回収した。ページ送り・未採用で閉じる・撮影ID不一致拒否を含むfake operationsの試験で、実機GUI/SDK/WPD受入ではない。

先行buildには資産情報不足、CMake検索path不足、既存CMake cacheのplatform不一致があり、合格扱いしない。旧buildの観測handle消失時も成否を推定せず、関連process非残存を確認した後に上記の実行結果を取得した。実機追加操作0回、preview枠2/5のまま。

## 2026-09-21 改訂設計：撮影ごとの詳細確認

本人合意により、標準運用を「位置合わせ → 撮影 → 詳細確認 → 採用 → 次の原稿」とする。本節は以下の既存画面仕様のうち、ステージ自動切替・撮影後の戻り先・主操作の配置について優先する。実装済みを表すものではない。機体照合、保存、失敗時の安全契約は維持する。

### 導線

```mermaid
flowchart TD
    A[起動・接続確認] --> B[映像を確認して左右を割り当て]
    B --> C[位置合わせ・撮影準備]
    C -->|撮影する：明示操作| D[全ライブ停止・接続終了を確認]
    D --> E[左を撮影・原画像保存 → 右を撮影・原画像保存]
    E --> F[合成・結果の検証]
    F --> G[詳細確認：自動でこの画面へ移動]
    G -->|採用して次へ| H[採用状態を記録・保存確認]
    H --> C
    G -->|撮り直しの準備へ| I[旧画像を保持・新しい撮影を準備]
    I --> C
    D -->|失敗| J[失敗工程・保持画像・次の対応を表示]
    E -->|失敗| J
    F -->|失敗| J
    J -->|安全に終了したことを確認後の明示操作| I
```

次の撮影は準備画面の「撮影する」を押すまで始めない。採用・撮り直し・画面復帰による自動撮影、自動再試行は行わない。接続・機体照合が有効なら毎回の再割当は不要。接続変更やbinding失効時は接続確認へ戻し、割当を再確認する。

### 設計図A：位置合わせ・撮影準備

```text
┌─────────────────────────────────────────────────────────────────┐
│ A0 Camera Stitcher   準備 > 位置合わせ > 撮影 > 結果確認           │
│ 運用モード / 保存先 / 総合状態                                   │
├───────────────────────────────┬─────────────────────────────────┤
│ 左：カメラA                   │ 右：カメラB                     │
│ 接続 / Live・停止 / 更新時刻  │ 接続 / Live・停止 / 更新時刻    │
│                               │                                 │
│          ライブ映像           │          ライブ映像             │
│       原稿範囲・重なりガイド   │       原稿範囲・重なりガイド     │
│                               │                                 │
│ ISO / シャッター / 絞り       │ ISO / シャッター / 絞り         │
├───────────────────────────────┴─────────────────────────────────┤
│ 設定差 / カード / 保存先 / 撮影できない理由                       │
│ [設定を確認] [保存先を開く]                         [撮影する]   │
└─────────────────────────────────────────────────────────────────┘
```

- 二台同時ライブはFR-LV-003 / ADR-0031の技術ゲート通過後の目標配置。現在の一台選択表示を、二台ともLiveと偽装しない。未対応時はその旨と動作中の一台を明示する。
- 左右表示はリアルタイム合成ではない。重なりガイドも実際の合成成功を保証しない。フレームの厳密な時刻同期は保証しない。
- 数値は実測値と取得時刻を表示し、未取得を0や正常値で埋めない。電池残量は追加実装・実機検証待ち。ISO等は読み取り専用とする。
- 映像未確認の候補は割当確定不可。映像停止時は最終画像に「映像停止」を重ねる。
- 撮影中は工程・進捗を中央に表示し、二重開始や競合操作を無効化する。

### 設計図B：詳細確認（撮影後の標準画面）

```text
┌─────────────────────────────────────────────────────────────────┐
│ 結果確認   撮影ID / 確認待ち                                      │
├────────────────────────────────────────────┬────────────────────┤
│ [合成結果] [左原画像] [右原画像]            │ 処理・保存状態     │
│                                            │ 原画像：保存済み   │
│                                            │ 合成：完了・失敗等 │
│            選択画像を大きく表示            │ 人の確認：未確認   │
│                                            ├────────────────────┤
│                                            │ 確認の目安         │
│                                            │ ・原稿の欠け       │
│                                            │ ・ピント           │
│                                            │ ・明るさ           │
│                                            │ ・つなぎ目         │
├────────────────────────────────────────────┴────────────────────┤
│ [全体] [100%] [つなぎ目] [保存先を開く / 書き出す]                 │
│ [撮り直しの準備へ]                              [採用して次へ]   │
└─────────────────────────────────────────────────────────────────┘
```

- 全体表示、100%表示、パン、つなぎ目への移動を用意する。「100%」は画像1pixelを表示1pixelで確認する操作とし、元画像を書き換えない。
- 撮影終了時は自動で結果確認へ移動し、時間経過やライブ復帰で結果画面を閉じない。通常時の手動表示切替の規則に対する明示例外とする。
- 原画像は採用前に自動保存する。「採用」は画像保存ボタンではなく、人の確認結果を記録する操作。自動判定の合格、原画像保存、合成完了、人の採用を別状態にする。
- 採用対象の撮影ID・結果IDと確認日時をローカルに保持する。記録成功後だけ次へ進む。再起動しても未確認・採用済みを区別できること。記録方法は既存保存契約に合わせて実装時に決め、延期済みの汎用ReviewRecord artifact化を本変更の必須条件にしない。
- 未確認のまま終了した結果は未確認として保持する。撮り直し準備で旧画像を削除・上書き・自動採用しない。同じ撮影IDの再実行は禁止。
- 確認項目は案内であり、毎回複数の必須チェックボックスを押させない。採用は明示操作一回とする。
- CaptureRecoveryOnlyでは合成を「未実施（撮影・原画像保存のみ）」と表示し、原画像を初期表示する。操作名は「原画像を確認して次へ」とし、合成・A0品質の採用と混同しない。SingleCameraでは右画像・合成・つなぎ目操作を非表示または理由付き無効にする。
- 合成を描けなかった結果は採用させない。基準を超えた合成と、省いた段のある合成は、警告と数を見せた上で採用（出力）できる。どれも通ったとは表示しない。残った原画像の閲覧・書き出しは検証済みのものだけ許可する（ADR-0046の改定案2）。WPDの両台の撮影用アプリの結果の画面は、合成がある結果だけに「出力する」を出し、警告があっても消さない。合成が無い結果には出さない（カメラ用プログラムが結果に付ける選び `WpdAgentV3Choice` の `Output`）。原画像だけの結果の閲覧・書き出しの画面は※要確認。ほかの画面は、原画像保存・合成に失敗した結果を正常結果として採用させない今の形のまま。
- 撮影ボタンを押した後の流れ（ADR-0046の改定案2。合成の部品（C++）の側の「渡された位置で描く → 判定 →（直す時だけ）写真の推定の写像で描き直す → 選んだ合成を1回だけ保存」は実装済み。WPDの両台の撮影用アプリの撮影もこの道を通る。合成はカメラ用プログラムの中で同じ共有の部品が行い（`wpd_camera_agent_v3_capture.hpp`、写真からの直しを使う宣言 `agent_live_takes_photo_correction`）、画面は結果の行・「確かめられなかった事」の枠・ボタンをカメラ用プログラムの物のまま出す。実機では確かめていない（※要確認））: 原画像2枚を保存した後は、材料がそろわない時を除き、合成を必ず1つ作って詳細確認に出す。継ぎ目のずれが警告の許容を超えた時（許容を選ぶまでは判定の線）、判定が測れなかった時、手順の一部を省いて作った時は「ずれているかもしれません」と数を出し、「撮り直す」と「出力する」を選ばせる（#443から、WPDの両台の撮影用アプリでは「出力する」を1回押すと採用を記録し、続けて命名ルールの名前で保存先へ書き出す。Windowsの保存の窓で場所と名前を選ぶ「書き出す」は予備として残る。下の「命名ルールのカードと［出力する］での書き出し」の節）。使う人が選ぶまで、出力も削除も撮り直しもしない。基準を超えたまま採用した時は、確認記録にそう残す。
- 材料がそろわない4つの時（写真が撮れなかった、保存先に書けない、合成の条件が無い・読めない、カメラに写る範囲が継ぎ目に届かない）は、合成を作らない。残せた原画像（片方だけ撮れた時はその1枚）を残し、作れなかった理由を出し（例「原画像は保存しました。つないだ画像は作れませんでした」と次の行の理由）、出す操作は「撮り直す」だけにする。条件が無い・読めない時は、「撮り直す」に加えて「校正」を出す。合成の無い結果は採用（出力）できない（ADR-0046の改定案2）。WPDの両台の撮影用アプリには入っている。文はカメラ用プログラムの物（`capture_stage_text.hpp`）、選びは `WpdAgentV3Choice`（いつも `Retake`、条件が無い・読めない時は `Calibrate` も）。「校正」を押すと「校正は開発用の画面で行ってください」と出る（校正はまだこの画面に載っていない）。

### 失敗時・AI操作・受入条件

履歴成果物のmanaged接続（2026-09-22）: `M2OfflineStitcherProcessAdapter.VerifyHistoricalReviewAsync` は明示されたPending/ProductまたはSimulated記録のN形式job/transaction IDからcanonical pathを組み立て、manifestと合成画像、CAM-A/B原画像を読取りlockで保持する。実M2Adapterの `verify-published-stitch` 応答を照合し、左右それぞれのsize/SHA-256/JPEG寸法とnative全画素decode、合成画像のsize/hash/寸法を再確認して `HistoricalReviewArtifacts` を返す。未知alias・別ID・欠落・改変・reparseを拒否し、30秒協調cancel、再試行・撮影・再合成・書込みなし。read lockはAPI完了時に解放されるため、このsnapshotを将来の採用時点までの不変保証には使わない。ReviewKindとprofile ID/versionは記録由来の情報として保持し、実機証明・rig承認・品質承認には昇格しない。GUI一覧・明示選択・閲覧・採用直前再検証は引き続き未接続。

初回の実process統合試験でnative manifest readerの不要なDELETE権限がmanaged読取りlockと競合しWin32 32でFAIL。`ManifestFileHandle` をreadとrename用途に分け、publisherだけDELETEを要求する修正を行った。読取り側の保護は緩和していない。二回目は拒否が正しく返したInvalidDataExceptionをtest helperが捕捉しない不備でFAIL、helperの型判定を修正。三回目の `dotnet run --project tests/m3/HistoricalReviewTests/A0CameraStitcher.M3.HistoricalReviewTests.csproj -c Release -- <M2Adapter.exe絶対path>` はexit 0、`historicalReviewArtifacts=passed`。v1/v2の正常、破損v2 seam、Accepted/不正ID/別transaction、precancel、左右原画像改変/欠落、合成画像改変、正常照会前後のfile hash不変を確認。fixture画像生成のみで実機操作0回。独立レビューのv2不足指摘をこの追加試験で解消した。

native変更後のM2Adapterと `a0_published_stitch_command_tests` build exit 0、`published_stitch_command_contracts` は1/1 PASS（0.27秒、当series累計3回）。manifestのpublish/renameとread-only照合を同じfixtureで確認した。実機preview枠は2/5消費・残り3回を維持。

独立再レビューはrename専用DELETE権限と通常readerの読取り権限分離、およびv2正常/範囲外seam拒否の追加を確認し、この変更範囲の残存blockerなし。GUI復元・実画像の品質・製品受入を合格範囲へ含めない。

二台Pending履歴の復元準備（2026-09-22）: 既存VMはPendingを列挙して未対応と表示するだけで、`RecoverAndStitchAsync` は再合成を伴うため閲覧には使わない。M2Adapterへ `verify-published-stitch --job-directory <absolute-local-directory> --stitch-job-id <id> --capture-transaction-id <id>` を追加。既存 `VerifyPublishedStitchJob` によりmanifest schema/出力size/hash/job IDを照合し、capture ID、WICによるJPEG全画素decodeと寸法、decode後hashを確認する。root ancestorと対象fileのreparseを拒否し、撮影・再合成・保存・削除なし。stdoutは `result=verified-published-stitch` と正規化済み `manifestJson` のみ。これは合成出力の読取り時点の検証であり、左右原画像・実行環境・rig承認・品質受入の検証ではない。原画像照合・managed adapter・履歴選択UI・採用直前の再検証接続は残件。

検証: M2Adapter/専用fixture target build exit 0。専用CTestの初回は生成helperへstitched.jpgを渡したfixture準備不備でFAIL（製品検証へ未到達）。生成をoriginal.jpgで行いexact synthetic fixtureのみrenameする修正後、二回目は `published_stitch_command_contracts` 1/1 PASS（0.37秒、exit 0）。同じwmain入口をprocess内で呼び、正常、別job ID、別capture ID、出力改変、manifest欠落を確認。正常/ID拒否照会前後でmanifest/画像hash不変を確認。独立レビューでも同じfixture不備を指摘し修正した。別processでのmanaged接続や実ユーザー画像による受入は未実施、カメラ操作0回、実機preview予算2/5のまま。

実装追跡（2026-09-21）: `FileOperatorReviewStore` は `Pending` → `Accepted` のローカルmetadataを原画像と別に保存する。未知項目、破損JSON、未publishの `.partial`、競合書込み、別対象への差替えを拒否し、AcceptedからPendingへ戻さない。未完了metadataを自動削除しない。公開後の再読込検証はキャンセルされても完遂する。これはreview保存の部品であり、画像確認・実機GUI受入の完了を意味しない。

追記（#469、2026-12-28）: 撮影用アプリの組の確認の記録では、前の書き込みが残した書きかけの記録（`.partial`）があっても、ほかの結果の保存と読み出しを止めない。書きかけの物は読まず、消さない。記録そのものは1回の置き換えで書く。ほかの記録の置き場は、今までどおり断る。

追記（#469、2026-12-28。PC の空きの文）: 次の 4 つの文はカメラ用プログラムが作り、画面はそのまま出す（文の定数は画面の側に無い）。出力の側の 2 つの文は、下の「理由の文」の表にある。

| 出る時と場所 | 文 |
| --- | --- |
| 写真を置く PC のドライブの空きが 1 組分に足りないと分かっている間。［撮影］と［CAM-x だけ撮影・保存］の押せない理由 | PC の保存先の空きが足りないため、撮影できません。PC の空きを増やしてください。 |
| 同じ状態で、校正の撮影を押した時。校正の断りの行 | PC の保存先の空きが足りないため、撮影しませんでした。シャッターは送っていません。PC の空きを増やしてから、校正の画面に戻って、もう一度撮影してください。 |
| 空きが少ない時（撮影は止めない）。撮影の行（`capture.rows` の種類 `captureRoomLow`）と、両台撮影・片台撮影の結果の行 | PC の保存先の空きが少なくなっています。あと約 N 組で保存できなくなります。PC の空きを増やしてください。 |
| 空きが 1 組分に足りない時。同じ種類の行（ほかの理由で撮影を断っている間の撮影の行と、撮影の結果の行。保存できなかった撮影の結果にも出る） | PC の保存先の空きが足りなくなりました。このままでは次の撮影はできません。PC の空きを増やしてください。 |

今回の実装範囲は `MainWindow` と `HardwareSingleCameraWindow` の撮影結果導線。`AcceptReviewCommand` は現在の撮影ID・結果ID・原画像/合成画像hashを照合し、Pending保存済みの成功結果だけを採用できる。Hardware SingleもCamera Agentのcanonical run/transaction/alias pathから原画像を再検証してからPendingを復元し、採用直前にも再検証する。採用保存失敗では画面を維持し、自動再送しない。`PrepareNewCaptureCommand` は未採用でも旧画像を保持した撮り直し準備を許し、撮影を開始しない。結果画像は保存済みartifactからのみ表示し、`ReviewImageWindow` で全体・実ピクセル100%・中央の拡大とスクロールを提供する。中央移動は実際のseam位置の自動検出ではない。

Hardware Singleは、`Pending`かつ`OriginalsOnly`の既存review recordを新しい順に25件ずつ一覧表示でき、前後のページ送りで古い記録にも到達できる。未採用のまま「新しい撮影を準備」で履歴表示を閉じても、Pending記録と原画像は保持し、自動撮影しない。操作者が一件を明示選択した時だけ、その撮影IDでCamera Agentへread-only `get-transaction-result` を照会する。返答の撮影ID一致、完了状態、canonical原画像の既存path/size/SHA-256再検証が揃った時だけ確認画面へ入る。撮影・Live View・未確定transaction中は開けない。journal欠落・破損・別ID・未完了・原画像改変・Agent未検出では結果を開かず、撮影・再試行・削除を行わない。追加のartifact indexやファイル走査は使わない。

残件: 実seam位置への移動、実機GUI受入。二台同時ライブの技術gateと外部機械操作経路は別に残る。

2026-09-22 software verification: `dotnet restore A0CameraStitcher.M3.slnx --locked-mode`（既存依存のみ）は成功。`dotnet build tests\\m3\\OperatorShellTests\\A0CameraStitcher.M3.OperatorShellTests.csproj --no-restore -c Release` は0 warning / 0 errorで成功した。追加した `--hardware-single-review` は3.1秒で `hardware single review records explicit acceptance` と `hardware single review restores pending results and rejects changed originals` の2件がPASSした。先行した包括 `--review-ux` は時間上限前に上記を含む4件のPASSを出力したが終了コードを回収できなかったため、suite PASSの証拠にはしない。実機・SDK/WPD・GUI受入は実行していない。

機械操作標準の段階対応: 今回のUI commandと安定したUI識別子はGUI受入用の補助経路。外部AIが起動中アプリの特定結果を照会・採用する認可済みCLI/IPCは未接続であり、内部VMの試験を正式な外部API受入に代用しない。採用対象ID・環境・副作用・再送結果を確認できる正規経路の追加と実接続受入を残件として維持する。

2026-09-22の段階実装（以下は契約v1時点の記録。現行は冒頭のv2節を参照）: `src/m3/ReviewCli/A0CameraStitcher.M3.ReviewCli.csproj` をWindowsローカルの保存済みreview metadata読取り専用CLIとして追加した。`describe` と `reviews --root <既存operator-review絶対path> [--offset 0] [--limit 25]` のみを公開し、GUIが使用する `FileOperatorReviewStore` の検証を共有する。rootは同一Windows利用者が読める固定drive上の既存directory、ancestor reparse/UNC/device pathは拒否。アプリinstanceには接続せず、権限昇格・camera agent起動・画像読込み・撮影・採用・削除はしない。明示的なroot指定は観測対象を指定するだけで、採用の業務承認にはならない。

出力はstdout JSON、requestId/契約version/build/環境/観測時刻/status/data/errorCodeを含む。対象pathは直接返さず正規化pathのSHA-256 fingerprintを返す。成功0件と `observation_unavailable`・`invalid_metadata`・`access_denied`・`observation_timeout` を区別し、異常時のexitは2、成功は0。自由文例外・未知の入力operationは反射しない。既存 `.review.lock` を読取りで排他Openし、directory/lockを新規作成しない。未初期化は0件にせず観測不能、`.partial`や破損記録は推測せず拒否する。最大1000記録を検証、返却25件まで、offset 0..1000。10秒の協調cancelがあり、自動再試行なし。OSの同期file I/Oの強制停止保証ではない。

各ページは独立したlock内snapshotであり、ページ間のGUI更新があればoffset位置は変わり得る。metadataのAcceptedは画像検証・品質承認・release受入の証拠ではない。元画像hash照合、稼働中GUIへの明示対象操作、AIによる採用認可、主要業務のend-to-end機械操作受入は未完である。

独立read-onlyレビューはstandalone metadata照会の範囲でblocking findingなし。既存lockの非作成、reparse/partial拒否、scan/page上限、自由文抑制、画像検証を保証しない出力を確認。GUI採用や実画像整合性をレビュー合格へ含めない。

検証: CLI/testのRelease build成功（警告0、error0）。`dotnet run --project tests/m3/ReviewCliTests/A0CameraStitcher.M3.ReviewCliTests.csproj -c Release -- <ReviewCli.dll絶対path>` を1回実行、exit 0、`reviewCliContracts=passed`。実CLI子processでdescribe、27件のページ送り、正常0件、未初期化/欠落/重複引数/上限超過/非公開accept/partial拒否を確認。読み取り前後の全fixture fileのSHA-256一致を確認した。合成metadataのみで実カメラ/実画像/実ユーザーreview保存先への操作は0回。既存GUIの実機受入を代替しない。

エラーは「何が失敗したか」「何が保存されたか」「次にできる操作」を通常表示し、SDKコードやログは技術詳細へ分ける。原因未確定のエラーを電池不足と断定しない。

人とAIは同一の状態・操作可否判定を使う。撮影開始、状態照会、画像表示、採用、次の準備を別操作とし、安定した操作ID、対象撮影ID、完了結果、拒否理由を提供する。AIによる採用代行は別の明示依頼がある場合に限り、既定では人の確認を待つ。結果照会やタイムアウトを理由に撮影・採用を再送しない。

実装受入では、①撮影後の結果画面への遷移、②確認中の非自動復帰、③採用前の原画像保存、④採用記録失敗時に画面を維持し次の準備を無効化、⑤撮り直し時の旧画像保持、⑥未確認状態の再起動復元、⑦モード別表示、⑧片側停止・取得不能・失敗工程の明示、⑨キーボードとAI操作でも同じ安全ゲート、を確認する。二台同時ライブの実機受入は別ゲートであり、本設計更新で完了扱いにしない。

## 適用範囲

本仕様は`FR-UI-001`〜`FR-UI-003`の画面契約である。WPFには`模擬動作（実機未接続）`のmode-aware shellと、明示起動する`HardwareSingleCamera`画面がある。後者はCamera Agent protocol、local pending state、canonical original再検証、明示exportまでsoftware boundaryを実装するが、実D810、WPD/SDK、actual JPEG、実画面操作の受入証拠はまだない。

## 画面表記

画面に出す文字は操作者の言葉で書き、開発者語をそのまま置かない。内部の識別子・enum・ログは英語のままでよいが、画面表記は次に統一する。

| 内部の呼び方 | 画面表記 |
| --- | --- |
| Live View | ライブ表示 |
| canonical original | 原画像 |
| fixed-local export | このPCのフォルダへ保存 |
| identity | 機体照合 |
| card | カード |
| focus lock | ピント固定 |
| watchdog | 制限時間 |
| transaction | 撮影ID |
| `FailedPartial` | 撮影失敗（再開不可） |
| `Degraded` | 警告確認 |
| `NotApplicable` | なし |
| `SIMULATED` | 模擬動作（実機未接続） |

`Blocker`／`Caution`／`Info` の3語だけは英字のまま残す。色に依存せず重大度を文字で併記するアクセシビリティ要件が、この3語の同一性を前提にしているためである。

二台のライブ表示（#291）の画面には「同時」「同期」と書かない。2台の画像は別々の瞬間に取った静止画またはLive Viewで、同じ瞬間のものと読める言葉を避けるため。試験は、ステージの全文言と読み上げ名の走査と、markupの該当範囲の走査で確かめる。

支援技術向けの`AutomationProperties.Name`も同じ表記に合わせる。読み上げだけが別語彙になると、画面を見ている人と読み上げを聞いている人の間で会話が成立しなくなる。

## 画面構成

日常操作は`撮影ダッシュボード`一画面に集約する。画面は 1920×1080 を基準のキャンバスとして構成し、ウィンドウ側では等比の拡大縮小を行う。キャンバスの大きさはウィンドウの縦横比に合わせて変える。窓が 16:9 より横長なら高さ 1080 のまま幅を、縦長なら幅 1920 のまま高さを広げる。文字とボタンの大きさは窓の短いほうの辺に合わせて従来どおり縮み、広がった分はステージ・映像の場所が受け取る。右カラム（372px）とタイトルバー・メニューバー・ステータスバーの高さは変えない。16:9 の窓では 1920×1080 のままで、最小の窓（1280×720）も変えない。キャンバスの大きさは整数に丸めるため、1 単位に満たない端数（画面上で 1〜2 画素まで）が片方の辺に残る事があるが、キャンバスの後ろはキャンバスと同じ色で塗り、別の色の線としては見せない。窓の幅÷高さが 0.5 から 4 の範囲を超える時の残りの余白も同じ色になる。スクロールは発生させない。

縦は タイトルバー40px ／ メニューバー30px ／ コンテンツ ／ ステータスバー28px の4層とする。タイトルバーはOS標準クロムではなく自前で描き、アプリ名・運用構成・総合状態・`模擬動作（実機未接続）`・設置プロファイル・ウィンドウ操作を載せる。ステータスバーには撮影ID・原画像・合成・占有状態を常時置く。コンテンツは左カラムのステージと、右カラム372px（フォーカスパネル、撮影、アクションゾーン）からなる2カラムで構成する。撮影用アプリの2台の道（`--hardware-dual-wpd`）では、右カラムにフォーカスパネル（見出し・カメラの選択・AF／近くへ／遠くへ）を出さない。AFはCtrl+Fで行う（「フォーカス操作」節。#444、ADR-0050の「所有者の要件と決定」の16）。片方のカメラだけのAFは、#455から「位置合わせ」のカードの矢印の十字の真ん中の［左AF］［右AF］で行う（「カメラごとの AF のボタン（#455）」節。ADR-0050の「所有者の要件と決定」の22）。同じ道の撮影の画面では、右カラムに「位置合わせ」のカード（準備の画面の時だけ）を置き、設置判定のカードと運用カメラの選びは出さない（#452。「ステージ」の下の「撮影の画面の位置合わせの置き場所（#452）」）。ほかの道の右カラムは変えない。左ナビゲーションは設置せず、低頻度のグローバル操作はメニューバーへ集約する。`設置・校正`、`カメラ設定`、`保存・診断`はメニューから到達する保守画面とし、active transaction中は該当メニュー項目を無効化して移動を禁止する。カメラ設定はread-onlyで、実機write契約が承認されるまで変更ボタンを提供しない。フォーカス操作の扱いは「フォーカス操作」節に定める。

ADR-0038で改定（Accepted、#416）: ADR-0038の段C（本番の画面での書き込み）では、`DualCamera`にCAM-Aの露出の5項目をCAM-Bへ写す「写す」操作だけを置く。値を選ぶ入力と、ほかの項目の変更ボタンは置かない。置き場所（`カメラ設定`の保守画面か撮影ダッシュボードか）は段Cの設計で決める（※要確認）。段Cの前提条件が揃うまでは今の文面が効く。本文の書き換えは段Cを始める変更で行う。

ADR-0050で改定（2026-12-07の所有者の決定、#351・#416。ADR-0050の「所有者の要件と決定」の11、決定9の追記。撮影用アプリには、書き込みを組み込んだ専用のbuildの時だけ入っている。実機では未使用）: 前の段落の「写す」操作だけを置き値を選ぶ入力を置かない事と、上の「カメラ設定はread-onlyで…変更ボタンを提供しない」は、WPDの両台の撮影用アプリについて所有者が改めた。撮影用アプリの`設置・校正`から、開発用プレビューと同じ「カメラの設定」を使えるようにする。

- 書けるのは、左右それぞれのISO・シャッター速度（1秒まで）・絞り・ホワイトバランス（晴天・曇天などの種類だけ）・測光の5つ。カメラが受け付けると答えた値の中から選ぶだけで、数を打ち込む欄は置かない。露出モード・画質・記録先・カードなどは書かない。
- 書くのは、ライブを止めている間に、確認の画面で［書き込む（1回だけ）］を押した時だけ。撮影中・記録先の準備中・ピント合わせの途中は書けない。CAM-B を先に、CAM-A を最後に書き（どちらが左でも同じ）、各項目は1回だけ送り、送り直しや元に戻す事はしない。
- 書いた後はカメラから読み直して確かめる。違っていた・確かめられなかった時はそこで止めて残りは送らず、［設定を読み直す］で合っていると分かるまで撮影を止める（アプリを閉じても止めたまま）。
- 設定が変わると前の［この設定で承認］は使えなくなるので、次の撮影の前にもう一度承認を求める。左右で値が違う時は、今と同じく警告を出して撮影できる。
  - 2026-12-16 の所有者の決定（#458）で改めた: 承認が無い・承認と違う設定でも、2台の撮影は止めない。承認の記録は左右の決まりが通った後に1回読むだけで、書かない。カメラに送る命令は承認の有無で変わらない。シャッターを送った撮影で承認と合っていなかった時は、結果に種類 `settingsUnapproved` の行「警告　承認していない撮影の設定で撮りました。設置・校正の画面で設定を確かめ、よければ『この設定で承認』を押してください」を足す（`capture_stage_text.hpp` の `kSettingsUnapprovedRowText`）。行は削られない行（`IsKeptResultRowKind`）の直後に置き、作り直した版にも持ち越す。撮影・合成・出力は承認がある時と同じ。
  - シャッターの前に止めるのは、左右の決まりに合わない時（`SettingsMismatch`）、登録が変わった時か設定の書き込みの確かめが済んでいない時（`RegistrationOrWriteHold`。理由の行は「設定の書き込みの確かめが済んでいません。［設置・校正］を開いて設定の確かめを済ませてから、もう一度［撮影］を押してください」（#466 の文。2026-12-28 に所有者が承認。押せない時の理由 `settingsWriteHold` の文は変わらない）、記録の理由は `registration_or_settings_hold`）、記録先の時。前の `SettingsNotApproved`（`settings_not_approved`）は無くなった。
  - 文: 確認の窓は「読んだ撮影の設定を承認しますか。承認した後に設定が変わった時は、撮影の結果に警告が出ます。」、承認前の知らせの行は「この設定はまだ承認されていません。撮影はできますが、結果に警告が出ます。よければ『この設定で承認』を押してください。」。
  - 1台だけの撮影は承認の記録を読まず、承認の警告も出さない（下の「片台撮影」）。
  - 実装の状態: 枝に入った。ビルドと試験は未実行、画面と実機でも確かめていない（※未検証）。
- 表とボタンの名前は開発用プレビューと同じ（［カメラの設定］［A の設定を B に写す］［N 件を書き込む…］［書き込む（1回だけ）］［やめる］［変更を取り消す］［A と同じにする］［設定を読み直す］［設定の画面を閉じる］／［閉じてライブに戻る］）。
- 書く処理はカメラ用プログラムの中で、開発用プレビューと同じ共有の部品で動く。画面は表示と押下の受け渡しだけで、設定の値そのものをカメラ用プログラムへ送らない。送るのは、どの台の・どの項目の・一覧の何番目か、だけで、番号を値に戻すのはカメラ用プログラムが自分でカメラから読んだ一覧。
- 既定のbuildには書き込みの処理を入れず、専用のbuildの時だけ入れる。専用のbuildは、CMakeのoption `A0_BUILD_WPD_CAMERA_AGENT_SETTINGS_WRITE`（既定OFF。WPDのCamera Agentのbuild `A0_BUILD_WPD_CAMERA_AGENT` の時だけ指定できる）で組んだカメラ用プログラム。既定のbuildのカメラ用プログラムは設定の画面を持たず（空の境界 `wpd_agent_settings_write_disabled.cpp`）、問い合わせを `UnsupportedOperation` で断る。撮影用アプリはその時、`設置・校正`に「カメラの設定」の欄もボタンも出さない（読むだけの表も出さない。`WpdCameraSettingsPanelViewModel.IsAvailable`）。
- mainへ入れるのは、securityのレビュー（実装を読みHIGH 0）を通り、開発用プレビューと撮影用アプリが同じ読みと同じ選択から同じ計画・同じ書き込み・同じ文になる事の試験が通った変更から。実機で初めて使う時期は別に決めてあり、まだ使っていない。
- `SingleCamera`での撮影設定writeの禁止（「常時禁止」の節）と、`カメラ設定`の保守画面の文は、この決定では変えていない。`設置・校正`の中の置き場所: 右の列の［この設定で承認］と［PCへ取り込む準備］の下に、カメラ用プログラムの文とボタン（`WpdCaptureStage_CameraSettingsControls`）。表と確認の行は、`設置・校正`の題の下の欄で、読んだ撮影の設定の行（と記録先の準備の結果の行）の下に、別の表として出す（`WpdCaptureStage_CameraSettings`）。画面では確かめていない（※要確認）。

ダッシュボードは次を常時表示する。

- 明示選択した`SingleCamera`または`DualCamera`、required aliases、総合状態、起動セッションの排他同意、profile ID・版・期限、保存先
- タイトルバーのバッジとして、選択中mode、総合状態、`模擬動作（実機未接続）`
- modeが要求するcameraの接続、identity、read-only設定整合、card、Live View。`SingleCamera`では非required cameraの不在をBlockerにしない
- 一台選択式Live Viewと「非原画像・非合成入力」の表示
- 設置判定、予定自動補正、必要な物理調整（撮影用アプリの2台の道`--hardware-dual-wpd`の撮影の段では、予定自動補正と必要な物理調整の行は出さない。設置の判定をしておらず、同じカードに［自動で合わせる］と「手で直す」があるため。2026-12-10の所有者の決定。#452（2026-12-11）からは、この画面では設置判定のカードそのものを出さない。札が「設置の判定は、まだしていません」のまま動かないため）
- ライブ表示停止、required cameraの撮影・保存、および`DualCamera`だけの合成進捗。`SingleCamera`では合成を`なし`と表示
- 撮影、保持原画像、合成、保存を分離した共通結果領域
- `Blocker`／`Caution`／`Info` の3段と、展開式のerror code・ログ情報

### メニューバー

メニューバーは`ファイル`、`カメラ`、`表示`、`ツール`、`ヘルプ`の5項目で構成する。`編集`は設置しない。原画像を無加工・byte-identicalで保存する契約のため画像編集機能は設計上存在せず、慣習で空メニューを置かない。

| メニュー | 内容 |
| --- | --- |
| `ファイル` | 保存先（このPC内のフォルダ）の指定、このPCのフォルダへ保存、終了 |
| `カメラ` | 運用構成（`SingleCamera`／`DualCamera`）の選択、カメラ設定のread-only表示、観測値の30日profile承認、identity状態、readiness再検査 |
| `表示` | オーバーレイ（グリッド、トンボ、重複帯、安全マージン）のトグル、拡大エリアの倍率、傾き読み値の表示切替。WPDの2台の道では「継ぎ目の線」と、その下の「重なりの範囲」（#454。下の「つないだ映像の重なりの範囲（#454）」）。同じ道で「マス目」と「マス目の設定…」（#459。下の「ライブの映像のマス目（#459）」） |
| `ツール` | 設置・校正（WPDの両台の撮影用アプリでは、書き込みを組み込んだ専用のbuildの時だけ「カメラの設定」の書き込みを含む。「画面構成」のADR-0050の改定の段落）、別jobでの再合成、保存・診断 |
| `ヘルプ` | 技術情報（error code、ログ位置）、バージョン |

メニューバー右端には構図グリッドの分割指定と表示設定のリセットを置く。リセットは1回目を確認待ち、2回目の押下で確定し、3秒放置で解除する。誤操作で構図やピント表示が消えると撮り直しになるためである。

全メニュー項目の有効・無効は`OperatorActionAvailability`に連動する。`Capturing`・`Stitching`中は競合操作を一括無効化し、mode変更はactive transaction外だけで有効とする。メニュー経由の保存先変更・設定操作を状態ゲートの例外にしない。

### ステージ

ステージは左カラムを占め、次の表示モードを手動で切り替える。自動切替と自動交互表示は行わない。

| 表示モード | 内容 |
| --- | --- |
| `CAM-A live`／`CAM-B live` | 選択中カメラの素のフルフレーム表示 |
| 合成プレビュー | 両カメラをA0レイアウトへマッピングした全体表示。ライブ側は選択中カメラのLive View、非ライブ側は最終取得frameの静止画。重複帯を帯と幅pxで示す |

現行の合成プレビューはLive Viewを一台だけ開き、非ライブ側は静止画を表示する。非ライブ側には鮮度バッジ（`静止画 N秒前`）を併記し、静止画であることを明示する。

将来の二台同時Live ViewはADR-0031のSDK capability・安全性gateを通過した後だけ有効化する。横長ステージをCAM-A（左）とCAM-B（右）の二つの独立paneに分け、各paneに`Live`または`映像停止`、最終frame受信時刻、aliasを常時表示する。二つのpaneは同一時刻のframeを保証せず、画像をつなげた合成プレビューに見せない。gate未達時に同時表示のトグルや成功表示を出さない。

ADR-0036で改定（Proposed、#307）: 所有者の決定（2026-10-14、#306）により、操作者の画面は2台の映像を合成した1枚（C）にし、CAM-A・CAM-Bの個別の表示は技術担当者向けに残す案。Cは承認済みのrig profileだけで描き、承認済みのprofileが無い間は操作者の画面に出さない。Cは表示専用で、保存せず、撮影・保存の合成の入力にもしない。上の表示モードと二paneの記述は、承認までこのまま効く。

ADR-0036決定1で改定（Accepted、2026-11-04、#396）: 上の案のうち、操作者の画面をCにすること、A・Bを技術担当者向けに残すこと、Cを承認済みのprofileだけで描き表示専用にすることは承認された。Cは写像と縦一直線の継ぎ目の列を固定で描く（列は人がCの画面でドラッグして決め、固定の合成条件に保存する。操作の設計は#403、※未決）。明るさはframeごとに継ぎ目に沿って合わせる（[固定の合成の設計](design/fixed-composite.md)）。承認済みのprofileはまだ無いので、操作者の画面は上の記述のまま。本文の書き換えは技術担当者向けの表示の置き場所（※未決）とあわせて後の変更で行う。

ADR-0050・ADR-0036決定2で改定（Accepted、#351）: いつもの撮影用アプリには、開発用プレビューと同じ部品を段ごとに載せる（ADR-0050の「載せる順」）。段1は2台とも動く映像（製品のライブのgateとchannel、それを通して送るCamera Agent（パイプと組み立てを含む）がsecurityのレビューを通った後）、段2は「未確認」と数付きのC・自動調整・位置のボタン・水準器、段3は両台撮影と保存、段4はワンボタン校正。承認済みのprofileが無い間も、固定の合成条件で描いたCは「未確認」と数付きで出す（ADR-0050の決定4）。本文は各段の変更で書き換える。それまでは上の記述が今の画面を表す。ADR-0046の改定案2（Accepted、#437）で、段2の「自動調整」は「自動に戻す」に替わる。いつもの撮影用アプリはライブの映像からの推定で位置を動かさず、位置が動くのは両台撮影の後の写真からの直し・手の刻み・「自動に戻す」・条件の変化だけ（ADR-0050の決定5の追記）。追記（#351・#437、2026-12-07の所有者の決定。ADR-0050の決定5の追記2）: 前の2文のうち、撮影用アプリがライブの映像からの推定で位置を動かさない事は、所有者が改めた。撮影用アプリにも、開発用プレビューと同じ［自動調整］を入れ、「自動に戻す」も残す（段3の載せる物）。WPDの両台の撮影用アプリには両方とも入っている（ボタン［自動調整］`WpdAutoAdjust` と［自動の位置に戻す］、カメラ用プログラムの押下 `AutoAdjust`）。実機では確かめていない（※要確認）。中身は下の段2のステージの節の［自動調整］の項。

`Capturing`・`Stitching`中はステージ全面を覆う進捗オーバーレイ（`ライブ表示は停止中（撮影を実行しています）`・段階ストリップ・制限時間）へ置き換え、黒画面のまま放置しない。この間に触れる操作がないことを面で示す。`Review`ではステージを合成結果ビューアへ切り替え、検証済み原本由来の表示として`合成結果`バッジを付ける。

ライブ表示の全表示モードで「非原画像・非合成入力」の注記を常設する。

#### 実機の二台構成のステージ（#291、ADR-0035）

実機の二台構成（`HardwareDual`）の主画面は、上の表示モードの切り替えを使わず、次の固定配置のステージを出す。模擬画像は出さない。

- 配置: CAM-Aを左、CAM-Bを右に固定する。選択で左右を入れ替えない。設置時の構図合わせで、画面の左右と原稿台の左右を一致させるため。重複帯は2つのpaneの間に置く。
- 見分け方: Liveの側は`Live`のバッジと実線の枠、静止画の側は`静止画 時刻・経過`のバッジと破線の枠にする。文字・枠の線種・位置の組で分け、色だけに頼らない（WCAG 1.4.1）。静止画の画像は減光や彩度落としをしない。ピントと構図を見る画像の画素を変えないため。
- pane見出しとフッター: Liveの側のフッターは`最終受信 時刻`（毎frame更新）。静止画の側のフッターは`ライブ表示に切り替える`ボタン。Live中の側にはこのボタンを出さない。ボタンの読み上げ名にはカメラ名を含め、同じ名前のボタンを2つ置かない。
- 「両方を更新」: ステージの見出し行の右端に置く。押すと、CAM-A、CAM-Bの順に1 frameずつ取り直し、選んでいた側のLive Viewに戻る。押した1回で1度だけ動き、自動の繰り返しはしないので、上の「自動切替と自動交互表示は行わない」に当たらない。Live中の側の直近のframe（受け取ってから3秒以内）はその側の取り直しとして使い、SDKを開く回数は2回にする。押せないときは理由を画面に出す（機体照合が未完了／切り替え中／撮影中／撮影できる残り時間が足りない／撮影後は機体照合のやり直しが必要、など）。
- 撮影できる残り時間: 見出し行に`撮影できる残り m:ss`を出す。Agentの起動時刻＋600秒−185秒から数え、Agentが応答に載せた値のほうが短ければそちらを使う。60秒以下で注意の表示にし、30秒を切ると「両方を更新」を出さず（※仮、実測で置き換える）、0になるとLive Viewを止めて閉じ、機体照合のやり直しを案内する。起動時刻が分からないときは「撮影できる残り時間を確認できません」と出し、切り替えと「両方を更新」を押せなくする。照合そのものには期限が無い。
- 失敗: 途中で失敗したら、両方のpaneをLive成功と見せない。frameの取得失敗・空のframeが10秒続く・Live中に3秒新しいframeが来ない場合は、Live Viewを閉じて確認し（確認できなければ照合を失効させる）、そのpaneを`映像停止`にして、操作者の操作を待つ。自動でLiveに戻さず、自動の再試行もしない。SDKエラー・USBの切断・接続台数や構成の変化は照合を失効させ、両方のpaneを`映像停止`にして、照合のやり直しを案内する。
- 撮影の前: 撮影の主ボタンを押したら、撮影のtransaction IDを作る前にLive ViewとSDK sourceが閉じたことを確かめる。確かめられなければ試行に数えず、撮影を始めない。一度もLive Viewを開いていなければ、Agentへ何も送らない。
- 撮影の後: 前半の間は、撮影の後のLive Viewを出さず「撮影後は機体照合のやり直しが必要です」を出す（撮影の後のLive Viewは#295）。古い静止画の警告（撮影前の原稿が写っている可能性）も#295で足す。
- 文言: 画面に「同時」「同期」と書かない。2台の画像は撮った時刻が違うことを、常設の注記で伝える（`確認用の表示のみ・原画像／合成には使いません。2 台の画像は撮った時刻が違います`）。
- 将来: 二台とも動く映像（#292）では、静止画のpaneがLiveに変わるだけにする。左右の配置とpaneの見出しは共通にする。
- ADR-0036で改定（Proposed、#307）: この固定配置のステージは、承認後に技術担当者向けの表示へ移し、主画面を合成C（承認済みのprofileがある時だけ）にする案。半分は「左側／右側」など位置の言葉で呼び、古い半分は画素を変えない重ね表示で示す。技術担当者向けの表示の置き場所は未決。承認までは上の記述が効く。
- ADR-0036決定1で改定（Accepted、2026-11-04、#396）: 上の案は承認された。承認済みのprofileが出るまでは主画面にCを出さないので、上の記述がそのまま効く。技術担当者向けの表示の置き場所は※未決のまま。

#### いつもの撮影用アプリの段2のステージ（ADR-0050、#351）

この節は、ADR-0050の載せる順の段2（つないだ映像・手で位置を動かすボタン・水準器）を撮影用アプリで有効にする変更から効く。決まりはADR-0050の決定4・7の追記と「範囲外と未決」の表示の切り替えの追記、`AGENTS.md`のADR-0050の項。取り決めは`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V2.md`。段2を有効にした後、WPDの道（`--hardware-dual-wpd`）のステージはこの画面だけになり、2台それぞれの映像は下の「カメラごと」で見る。

画面の並び:

- ステージの欄の見出しは「つないだ映像」（「カメラごと」の間は「カメラごとのライブ表示」）。見出しの行の右に、表示の切り替えとライブの主ボタン（`ライブ開始`／`ライブ停止` など）を置く。
- 絵の右に「手で直す」の欄、絵の下に帯、その下に水準器の行と常設の注記を置く。
- 画面に出すカメラ用プログラムの文（帯の行・水準器の行・動かす映像の言葉・押下を受けない理由）は、受けた文をそのまま出し、WPFで作り直さない（ADR-0050決定2）。

表示の切り替え:

- 選びは「つないだ映像」と「カメラごと」の2つ（読み上げ名「表示の切り替え」）。起動のたびに「つないだ映像」から始まる。
- 切り替わるのは人が選んだ時だけ。つないだ映像が出せない時も、自動では切り替えない（上の「自動切替と自動交互表示は行わない」と同じ）。
- 切り替えはカメラ用プログラムに押下を送らず、ファイル・設定・レジストリに残さない。1回の読みで頼む絵は、選んでいる表示の分だけ（つないだ映像なら合成の絵、カメラごとなら各カメラのframe）。
- 「カメラごと」: 登録したカメラの映像を、カメラ用プログラムが答えた登録の順に左から並べる（2台に固定しない）。欄ごとにalias、`Live`などのバッジ、最終受信の時刻を出す。aliasを出すのは技術担当者向けの表示だから（ADR-0036決定1の6）。帯は出さず（帯はつないだ映像の物）、水準器の行は出す（設置で向きを合わせる時に使う）。
- 「カメラごと」の間は手の刻みを押せない。理由「カメラごとの表示の間は、位置は動かせません。つないだ映像に切り替えてください」を出す。つないだ映像に戻して絵が出ると押せる。
- 「カメラごと」の各欄に、片台撮影のボタン（［CAM-A だけ撮影・保存］［CAM-B だけ撮影・保存］）を出す（下の「片台撮影」の節）。

つないだ映像の欄:

- 絵はカメラ用プログラムが描いた物をそのまま出す。絵に文字を重ねない。
- 撮影用アプリでは、つないだライブ映像の継ぎ目に紫色の縦線を重ねる。「表示」の「継ぎ目の線」は最初はオン。線はその映像と一緒に届いた画素列の中央を通り、映像と同じ比率で拡大・縮小する。線を消しても合成位置は動かない。撮影結果と保存画像には線を入れない。例外は撮影結果の［詳細確認（継ぎ目・原寸）］の窓で「継ぎ目を表示」を押した時だけ。線は画面に重ねるだけで、はじめは出さず、保存する画像と出力する画像には入れない（下の「撮影結果の［詳細確認（継ぎ目・原寸）］の窓」、ADR-0050の「所有者の要件と決定」の12）。ライブ停止中、カメラごとの表示中、合成映像の到着待ちにはメニューを無効にし、理由を表示する。
- 重なりの範囲（#454）: 「表示」の「重なりの範囲」をオンにすると、つないだライブ映像の上に、左右のカメラの両方が写っている帯を水色の半透明で塗り、左右の端に細い線を引く。初めはオフで、選びは保存しない。重なる順は映像 → 帯 → 継ぎ目の線 → AF枠（#459からは帯と継ぎ目の線の間にマス目が入る）。帯はクリックを取らない。撮影結果・保存画像・出力する画像・カメラごとの表示・拡大の吹き出しには出さない。詳しくは下の「つないだ映像の重なりの範囲（#454）」。
- マス目（#459）: ［マス目］のボタン・キーボードのG・「表示」の「マス目」でオンにすると、ライブの映像（つないだ映像とカメラごとの映像）の上に、映像を等分する横と縦の線を引く。撮影結果・出力するJPEG・拡大の吹き出しには出さない。詳しくは下の「ライブの映像のマス目（#459）」。
- 帯には、少なくとも「未確認」の札、位置の出どころと手で動かした量、「継ぎ目のずれ（映像）: この画面では測りません」、「継ぎ目の線 約 0.11 mm（1 px）: まだ撮影していません」を出す。映像と写真の位置の対応（`S`）が名目の値か試験の値の時は、その行も出す（ADR-0050決定4の追記）。
- 撮影結果の画面でも、合成の画像を見せている間は「未確認」が出る。右の列の結果の行の2行目（結果の文の次）に、帯の先頭と同じ文「未確認　正式の校正がまだ無いため、品質の保証には使えません」が、種類 `unconfirmed` の行として並ぶ（`AGENTS.md`のADR-0050の項の(b)）。文と行はカメラ用プログラムが作り、アプリは行をそのまま出して読み上げる。合成の画像が無い結果（原本だけ・失敗・設定で止めた）には出ない（#351）。
- 「手で直す」: 動かす映像（位置の言葉。例「右側の映像」）、`左へ`・`右へ`・`上へ`・`下へ`・`左に回す`・`右に回す` の6つのボタン、刻みの2つの選び（量の文はカメラ用プログラムが渡す物）。1回押すと1回だけ送り、答えが来なくても送り直さない。この欄は最初の段（`WpdCompositeStage`）の物で、ボタンの文は「← 左へ」などのまま（#452でも変えない）。撮影の画面の位置合わせは、下の「撮影の画面の位置合わせの置き場所（#452）」。
- 水準器: カメラごとに1行で、行の頭は位置の言葉（「左側のカメラ」など）。本体が水平に近い時だけ左右と前後の数を出す。吊り下げの台でレンズが下を向いている時は「本体の水準器: 値は出ていません（本体の値は、カメラが水平に近い時だけ出します）」だけになる（ADR-0050決定7の段2の追記）。
- 写真から測った傾き（段3、決まりの文の承認後）: 水準器の各行の下に、カメラ用プログラムが作った2行以内の文と、その右に64×64の図を置く。図は輪が2つ（内側が「平行」、外側が「補正できる範囲」の境）で、平行は輪の中の点、傾きはレンズが傾いている側（映像の上下左右の8方向）への矢印。矢の長さは、補正できる範囲の内は2つの輪の中ほど、外は外側の輪まで（開発用プレビューのように傾きに比例させない。取り決めは数を渡さない）。外は矢の頭を塗って注意の色、古い値は灰色で輪を点線にする。値が無い時は輪だけで、状態が `none`（文が空）の行には画面の固定の文「傾き: まだ出していません」「撮影の後に、写真から測ってここに出します。」を出す。文を作るのはカメラ用プログラムで、WPFは角度も文も作り直さない。表示だけで、撮影してよいかの判定にも合成にも使わない。
- ［自動調整］（ADR-0050の決定5の追記2、`AGENTS.md`のADR-0050の項の(c)。WPDの両台の撮影用アプリに入っている。推定の入口はカメラ用プログラムの起動時にいつもつなぐ（`wpd_camera_agent_main.cpp` の `live_estimate`））: 前の決め（「自動で合わせる」のボタンを段2の画面に出さず、撮影用アプリはライブの映像から位置を推定しない）は、2026-12-07に所有者が改めた。撮影用アプリにも、開発用プレビューと同じ［自動調整］を入れる。
  - アプリでいちばん最初にライブを始めた時と、校正を変えた後に最初にライブを始めた時に1回、映像からカメラの位置を合わせる。あとは［自動調整］を押した時だけ合わせ、勝手には動かない。
  - 手で直した後でも、［自動調整］を押すと映像から合わせた位置に置き換わる（開発用プレビューと同じ）。
  - 合わせている途中に撮影を押すと、合わせる前の位置で撮る。途中でライブを止めた時は、次にライブを始めた時に1回だけ続ける。
  - 撮影の後に写真でずれを直す働きと「自動に戻す」は、今のまま。カメラに送る命令は増えない。
  - 推定はカメラ用プログラムの中で、開発用プレビューと同じ共有の部品で行う。画面は押下をカメラ用プログラムに送り、返ってきた文をそのまま出すだけで、位置も文も作り直さない（ADR-0050決定2）。
  - mainへ入れるのは、ADR-0050の決定5の追記2の条件（securityのレビューでHIGH 0、ライブで決めた位置がそのまま写真の合成に使われる事と、開発用プレビューと撮影用アプリが同じ映像で同じ位置になる事の試験）を満たす変更から。ボタンの置き場所と画面の動きは、次の項のとおり。
- ［自動調整］の画面での形（段3の画面、#437）: 撮影の準備の画面の「位置合わせ」の欄のいちばん上、題のすぐ下に、幅いっぱいのボタン「自動調整」を置く。欄は#452から右カラムのカード（下の「撮影の画面の位置合わせの置き場所（#452）」。それまでは映像の横の列）。動かす映像の選択・刻み・矢印の6つより先にあり、Tabでも先に届く。読み上げのIDは `WpdAutoAdjust`。
  - 押すとカメラ用プログラムに `AutoAdjust` を1回だけ送る。答えが来なくても送り直さず、次の状態を読むまでは押せない。送る直前に、その時読めている状態の許可で確かめ直す。映像から位置を合わせるのはカメラ用プログラムで、WPFは位置も文も作らない。
  - ボタンは隠さない。押せない間は、理由をボタンの下の文・ツールチップ・読み上げの補足（HelpText）に同じ文で出す。理由はカメラ用プログラムの押下の行（`presses[]` の `AutoAdjust` の `reason`）をそのまま出す。画面が足すのは、カメラ用プログラムに見えない事を言う既存の固定の文だけ（「カメラごと」の間の「カメラごとの表示の間は、位置は動かせません。つないだ映像に切り替えてください」、状態を読み直している間の「カメラ用のプログラムの状態を読み直しています」、つないだ映像がまだ出ていない間の「表示を更新しています」）。
  - 進み具合と結果（「自動合成中です…」「位置を確定しました（自動・ボタン）」「映像からは位置を合わせ直せませんでした（理由: …）」など）は、帯の行にカメラ用プログラムの文をそのまま出す。画面に新しい欄は作らない。
  - 撮影結果の画面と設置・校正の画面には出さない。「自動の位置に戻す」と撮影の後の写真からの直しは変えない。
  - 実機ではまだ確かめていない（※要確認）。
- 写真からの直しに合わせた名前と働きは、撮影と保存を載せる段3で決める（※要確認）。

常設の注記（#29の「非原画像・非合成入力」の文の段2の形）:

- つないだ映像: `つないだ映像は確認用です。保存せず、撮影にも使いません。この映像はまだ確かめていません`
- カメラごと: `ライブの映像は確認用です。保存せず、撮影にも合成にも使いません。カメラごとの映像は撮った時刻が違います`
- 段2には撮影が無いので、手で動かした位置が写真の合成に使われる事（ADR-0050の「#29の設計原則のうち置き換わる文」の表）は、まだ注記に書かない。その文は撮影と保存を載せる段3の変更で決める（※要確認）。

信用できない時・連絡が切れた時:

- 読めない状態（カメラ用プログラムが最初に答えた登録の一覧と合わないなど）は、信用できないカメラ用プログラムと同じに扱う。読みを止め、押下が届いた後なら止めを1回だけ送る。押す前なら何も送らない。
- 信用できない・連絡が切れた・答えが来なかった間は、カメラ用プログラムの言葉と絵を1つも出さない（絵・帯・水準器の行・動かす映像の言葉・カメラの失敗の文）。出るのは画面の固定の文だけ。知らせ、絵の場所の `表示を閉じました。カメラが止まったかは確かめていません`、水準器の場所の `いまは出していません（カメラ用のプログラムの状態を読めた時に出します）`、常設の注記。「カメラごと」の欄も閉じる。
- その間、手の刻みは押せない。主ボタンは前の状態から決めない。信用できない時は押せず、連絡が切れた時は `状態を読み直す` だけ。帯と水準器の行が戻るのは、その後に読めた新しい状態からだけ。

※要確認: 右カラムの「ライブ表示（2 台同時）」の欄は、運用カメラの選び（押せない）で、表示の切り替えではない。文に「同時」を含み、「画面表記」の節の「二台のライブ表示の画面には『同時』『同期』と書かない」と食い違う。段2の画面で直すかは決めていない。#452（2026-12-11）で、2台の道の撮影の画面ではこの札と選び、運用モードの説明の1文を出さなくした。最初の段（`WpdCompositeStage`）と、1台の道・SIMULATEDの道には残るので、この※要確認は最初の段について残る。

操作結果の通知はステージ上端中央へ出し、3.2秒で自然に消す。操作した直後の視線の先で気づけるようにするためで、確認操作は要求しない。

#### 撮影の画面の位置合わせの置き場所（#452）

所有者の要望（2026-12-11、原文）: 「ちなみに、アプリの画面内に移ってる位置合わせとか水準器とか。水準器は良いとして、それ以外のって右カラム内に入れられない？　文字とかも極力減らして（例えば←左へ　とかは別に←　これだけでわかるんだよね）」

この節は、撮影用アプリの2台の道（`--hardware-dual-wpd`）の撮影の画面（`IsWpdCaptureStageVisible` が真の画面）だけの物。最初の段（`WpdCompositeStage`、上の段2のステージの節）、1台の道、SIMULATEDの道は変えない。状態（2026-12-11）: 画面（`MainWindow.xaml`）・ViewModel（`WpdCaptureStageViewModel`）・試験（`tests/m3/OperatorShellTests/WpdCaptureStageContracts.RightColumn.cs`、入口 `--wpd-right-column`）は書いた。組み立ては0エラー・0警告。試験は2026-12-11に1回流した（`A0CameraStitcher.M3.OperatorShellTests.exe --wpd-right-column` が `PASS`、窓を開く試験（`--wpd-capture-screen`）は2026-12-11に1回流して `exit=0`・`PASS`（`hardwareOperations=0`））。画面と実機では確かめていない（※要確認）。

何を・どこへ:

| 物 | #452より前 | #452から |
| --- | --- | --- |
| 題「位置合わせ」、［自動調整］とその理由、動かす映像と刻みの選び、矢印6つ、［自動の位置に戻す］、手で動かせない理由 | 映像の横の列 | 右カラムの「位置合わせ」のカード |
| AFの案内「Ctrl+F: 枠（□）の位置で 2 台とも AF」と各カメラのAFの文 | 映像の下 | 同じカードの下のまとまり |
| つないだ映像ではAF枠を動かせないという案内、つないだ映像のAF枠の行 | 映像の横の列 | 同じカードの下のまとまり |
| 「水平」と水準器の行 | 映像の横の列（幅226） | 映像の横の列に残す（幅176） |
| 帯（`CompositeRows`） | 映像の下 | 映像の下に残す |

なぜ: 所有者の要望（上）。映像の横には水準器だけを残し、操作は右カラムにまとめる。映像の横の列が細くなった分、映像の場所が広がる（どれだけ広がるかは窓の試験で測る。※未検証）。

右カラムの「位置合わせ」のカード（`WpdCaptureStage_PositionCard`）:

- 置き場所: 右カラムの題「撮影」の下。設置判定のカードと同じ行で、この画面では設置判定のカードを出さないので重ならない。準備の画面の時だけ出し（`IsPreparationVisible`）、結果の画面と設定の画面では出さない。
- 中の順（上から）:
  1. 題「位置合わせ」
  2. ［自動調整］（幅いっぱい。読み上げのIDは `WpdAutoAdjust`）
  3. ［自動調整］を押せない理由（`AutoAdjustReason`）。文がある時だけ出し、空の時は行ごと出さない。
  4. 選び2つを横に並べる。左が動かす映像、右が刻み。見出しの文は置かず、ツールチップと読み上げの名前を「動かす映像」「刻み」にする（#452より前の読み上げの名前は「動かす映像の選択」「位置合わせの刻み」）。項目の文はカメラ用プログラムの文のまま。
  5. 矢印の十字（3×3で、真ん中のマスは空き。1個は48×34）と、その右に［自動の位置に戻す］（出る条件は今までどおり、手で直した位置がある時だけ）。#455から、真ん中のマスに［左AF］［右AF］を横に並べる（下の「カメラごとの AF のボタン（#455）」）。#456から、その2つの間に［両方AF］（幅64）を足して3つにする。十字の幅が広がり、［自動の位置に戻す］が右に収まらなくなるため、［自動の位置に戻す］は十字の右でなく、十字の下の行（左寄せ）に置く。
  6. 手で動かせない理由（`StepReason`）。押せない時で、文がある時だけ出す。
  7. 区切りの線とAFのまとまり。上から、Ctrl+Fの案内、各カメラのAFの文（`FocusLines`）、つないだ映像ではAF枠を動かせないという案内（`MergedAfHint`）、つないだ映像のAF枠の行（`JoinedAfLines`、`JoinedAfCameraRows`。カメラごとの行は別名と文を1行に並べ、理由は文がある時だけ）。出す文が1つも無い時は、区切りの線ごと出さない。
- 十字の並び（#452の形）:

```text
 ↺  ↑  ↻
 ←      →
     ↓
```

- #455からの十字の並び（真ん中の列が広がる分、↑ と ↓ も同じ幅に広げる）:

```text
[ ↺ ] [      ↑      ] [ ↻ ]
[ ← ] [左AF] [右AF] [ → ]
      [      ↓      ]
```

- #456からの十字の並び（真ん中の2つの間に［両方AF］が入る。↑ と ↓ は3つ分の幅（168）になり、↺ ← → ↻ は今までの位置から外へ動く）:

```text
[ ↺ ] [          ↑          ] [ ↻ ]
[ ← ] [左AF][両方AF][右AF] [ → ]
      [          ↓          ]
```

- 矢印の文は記号だけ（← → ↑ ↓ ↺ ↻）。向きの言葉（「左へ」「右へ」「上へ」「下へ」「左に回す」「右に回す」）は、ツールチップ（押せない時も出す）と読み上げの名前に残す。押せない理由は、矢印の読み上げの補足（`AutomationProperties.HelpText`、`StepReason`）にも付ける。
- キーボードの順: ［自動調整］→ 動かす映像 → 刻み → ↺ → ↑ → ↻ → ← → → → ↓ →［自動の位置に戻す］。`TabIndex` は付けず、並びの順で決める。#455からは ← と → の間に［左AF］［右AF］が入り、#456からは［左AF］と［右AF］の間に［両方AF］が入って、十字の中は ↺ ↑ ↻ ← 左AF 両方AF 右AF → ↓ の順になる。
- 押下・送る物・押せる判定・カメラ用プログラムの文は変えない（上の［自動調整］の項と「手で直す」の項のとおり）。試験が名前で探す部品（`WpdCaptureStage_AutoAdjust`、`WpdCaptureStage_AutoAdjustReason`、`WpdCaptureStage_FocusGuide`、`WpdCaptureStage_FocusLines`、`WpdCaptureStage_MergedAfHint`）の名前も変えない。

映像の横の列（`WpdCaptureStage_LevelColumn`）:

- 「水平」と水準器の行だけ。幅は226から176に細くした。
- 各行の並びは、位置の名前、本体の水準器の文、写真から測った傾きの文、傾きの図（64×64）。図は文の右ではなく、文の下に置く（上の「写真から測った傾き」の項の「その右に64×64の図」は、この画面では「文の下」と読む）。

この画面だけで出さない物（最初の段・1台の道・SIMULATEDの道には残る）:

- 設置判定のカード（見出し「設置判定」と札「設置の判定は、まだしていません」）。この画面では設置の判定をしておらず、札が動かないため。
- 運用カメラの選びの行（札「ライブ表示（2 台同時）」とCAM-A／CAM-Bの選び）。選びは押せず、カードの中身が命名ルールなので札と食い違うため。
- 運用モードの説明の1文「2 台の写真から作った合成画像を確認します。」
- これで、同じカードの先頭は「命名ルール」になる（下の「命名ルールのカードと［出力する］での書き出し（#443）」）。「保存したファイル」の一覧は、この画面では高さ78までで、それを超える時は一覧の中で送る。

結果の画面の手直しの矢印: 下の「撮影結果の位置の手直しと、保存した2枚からの作り直し（#445）」の矢印6つも、準備の画面と同じ十字・同じ大きさ・記号だけにした。向きの言葉はツールチップと読み上げの名前に残す。読み上げのID（`WpdAdjustLeft` など6つ）、押下、押せる条件、欄の中の順は変えない。刻みの選びのツールチップと読み上げの名前は「刻み」。

#### 撮影結果の［詳細確認（継ぎ目・原寸）］の窓（ADR-0050、#351・#418）

この節は、窓がどこから開くかと、継ぎ目の線の決まりだけを書く。決まりはADR-0050の「所有者の要件と決定」の12。窓が受け取る答えの欄は`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「原寸で継ぎ目を見る」。

- 入口: WPDの両台の撮影用アプリの撮影結果の右の列で、結果の行・「確かめられなかった事」の枠・保留の行の下、［撮り直す］の上に［詳細確認（継ぎ目・原寸）］を置く（読み上げのIDは `WpdSeamReview`）。ボタンの文はカメラ用プログラムの答えの `labels.open`。出すのは、カメラ用プログラムが `seamView` に答え、答えの `runId`・`jpegSha256`・大きさが今の撮影結果と合う時だけ。押すと別の窓が開き、閉じるまで撮影の画面は操作できない。
- 窓が見せるのは、撮影結果の画面が確かめて持っている合成の画像（保存JPEG）。位置も合成も変えず、窓には保存・書き出し・写しの操作を置かない。
- 継ぎ目の線: 撮影用アプリで撮影結果に継ぎ目の線を出せるのは、この窓の中だけ。線ははじめは出さず、窓で「継ぎ目を表示」を押した時だけ画面に重ねる。保存する画像にも出力する画像にも線は入れない。線の列はカメラ用プログラムの答えの `seam.column`（上中下の時は各範囲の `seamIndex`）で、WPFは列を作り直さない。継ぎ目で見られない答え（`seam.available` が偽）の時は線を出せない。
- 線の描き方は、色・太さ・切り替えを開発用の確認の窓（StillReview）に合わせる。色は桃色（#FF00FF）、太さは画面の1画素。線を出したまま倍率や表示を切り替えても線は残り、上中下を出している間も「継ぎ目を表示」「継ぎ目を隠す」を押せて上中下はそのまま。ボタンの文と押した時の案内はカメラ用プログラムの答えの `labels`・`notices`。
- この節の言葉: 窓の表示には2つの軸がある。倍率は［全体表示］（画面に収める）・［100%（等倍）］・［200%］のボタンで選ぶ（答えの `labels` の `fit`・`actual`・`twice`）。見る範囲は、画像全体を出している時（以下「画像全体の表示」）と、［継ぎ目の上・中・下］で上・中・下の升を原寸で出している時（以下「上中下の升」）の2つ。この節で「全体表示」と書く時は、倍率のボタンの［全体表示］だけを指す。上中下の升から戻すボタンの文は［全体表示に戻る］（`labels.cropsBack`）だが、これは画像全体の表示に戻すもので、倍率は変えない（`src/m3/OperatorShell/ViewModels/WpdSeamReviewViewModel.cs` の `LeaveCrops`）。
- 線の位置: 撮影用アプリの線は、カメラ用プログラムの答えの列（画像全体の表示では `seam.column`、上中下の升では各範囲の `seamIndex`）の画素の上に出る。置き方は、その列の画素の中央を通る位置を画像と同じ拡大・縮小の層の中に置くもので、倍率（［全体表示］・［100%（等倍）］・［200%］）やDPIが変わっても画像と一緒に拡大・縮小し、1画素の太さで描く（画素の境にまたがらずにじまないかは※要目視検証）。この位置は試験で、絵の幅に対する割合（列の中央÷画像の幅）と、線の下の画素が答えの列である事に結び付けて固定する。
- StillReviewとの違い:
  - 画像全体の表示での線の形: StillReviewは行ごとの継ぎ目を折れ線でたどる。固定の継ぎ目（この窓が出る組）は全行が同じ列なので、同じ縦線になる。
  - ［100%（等倍）］で画像全体を出している時の位置: StillReviewは線のxを`lround`で丸めるため、線が答えの列の1列右の画素に乗る。撮影用アプリの線は答えの列の画素に出るので、［100%（等倍）］で画像全体を出している時は、2つの窓の線が画面で1画素ずれる。これはコードを読んだ結論で、2つの窓を並べて1画素のずれを画面で確かめてはいない（※要目視検証）。上中下の升と、［200%］で画像全体を出している時は、2つの窓の線は同じ画素の中に出る（200%では1画素が画面の2画素で、線の乗る列が1つ違うことはありうる）。撮影用アプリの線は答えの列どおりに出す。StillReviewの線はこの節では変えない。
- 上の「つないだ映像の欄」のライブ映像の線（「表示」の「継ぎ目の線」）と、開発用プレビュー・StillReviewの今の決まりは、この節では変えない。
- 実装の状態: 入口・窓・倍率・継ぎ目へ・上中下・「継ぎ目を表示／隠す」のボタンと線を書いた。窓を開き直した時（入口が窓を出す前にモデルを戻す）と結果が変わった時は、線のない状態に戻る。ビルドと試験は未実行（※未検証）。実機では確かめていない（※要確認）。拡大200%や非整数DPIで線が画素の境にまたがらないかは、画面での確認が要る（※要目視検証）。

#### 撮影結果の位置の手直しと、保存した2枚からの作り直し（#445）

決まりはADR-0050の「所有者の要件と決定」の17と、`AGENTS.md`の#437の項・ADR-0050の項の(b)・(f)。取り決め（操作 `resultAdjust`・押下 `AdjustResult`・結果の欄 `revision`）は`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「結果の画面の手直し」。

- 位置づけ: 位置合わせは自動が基本で、この欄はふだん使わない。自動で合わなかった1枚のつなぎ目を、人が直すための予備の入口。直した量はその1枚の作り直しだけに使い、次の撮影には持ち越さない。ライブの位置（確定した位置・出どころ・`serial`）と、ライブで手で入れた量は変えない。固定の合成条件も改めない（#418の決定2の改訂は別の入口）。
- 置き場所: WPDの両台の撮影用アプリの撮影結果の右の列のいちばん下。結果の行・「確かめられなかった事」の枠・［詳細確認（継ぎ目・原寸）］・［撮り直す］・［出力する］・［書き出す］・［校正］の下に、折りたたみの欄（Expander）を1つ置く。
- ふだんの形: 閉じたまま、見出しの1行だけを出す。見出しの文はカメラ用プログラムの答えの `rows` の1行目（今は「つなぎ目が合っていない時だけ、位置を手で直して作り直せます」）で、読み上げの名前も同じ文。新しい結果が来た時と［撮り直す］の後は閉じた形に戻る。
- 開いた時のいちばん上（#456）: 手直しの効く範囲の文（`rows` の2行目。「この手直しは、この 1 枚だけに使います。次の撮影には使いません」。［この位置を校正に入れる］が使えるカメラ用プログラムでは「この手直しは、この 1 枚だけに使います。次の撮影とライブの映像にも使う時は、［この位置を校正に入れる］を押してください」）を、見出しの下・下の1の入れた量の文より上に置く。画面（`WpdCaptureStageViewModel` の `AdjustScopeNote`、`MainWindow.xaml` の `WpdCaptureStage_ResultAdjustScopeNote`）は、出せる答えの `rows` を位置だけで受ける（1行目=見出し、2行目=この文、3行目から=ほかの文）。`rows` の各行には種類を示す欄が無く、画面は文の中身を比べない。2行目が無い答え（この文を書かないカメラ用プログラム）では、この文は出ず、見出しだけが出る。出せない答え（`available` が偽）の `rows` は全部が理由の文で、この文には数えない。なお、この文を書かない古いカメラ用プログラムが、見出しの次の行に確かめ中・失敗などの文を書く場合は、その文がこの位置に出る（※古いカメラ用プログラムとの組み合わせは未検証）。
- 開いた時の並び（上から）:
  0. 手直しの効く範囲の文（`rows` の2行目。上の項）。
  1. 入れた量の文（答えの `entered`）。量が無い時は「手直し: なし」、ある時は「手直し: 」に続けて、ライブの手の量と同じ言い方（`LiveHandMovesText`。左右・上下・回り）。
  2. カメラ用プログラムのほかの文（`rows` の3行目から。矢印の確かめ中・確かめで断られた理由・作り直しの進み・失敗）。
  3. 刻みの選択（ツールチップと読み上げ名「刻み」。#452より前の読み上げ名は「位置合わせの刻み」）。選択肢の文は `hello` の刻みの表。準備の画面の位置合わせと同じ選択（ViewModelの `StepSize`）を使うので、片方で変えるともう片方も変わる。
  4. 6つの矢印を、準備の画面の位置合わせと同じ十字（3×3、真ん中は空き。上の段が［↺］［↑］［↻］、中の段が［←］と［→］、下の段が［↓］）に置く。ボタンの文は記号だけで、向きの言葉（左へ・右へ・上へ・下へ・左に回す・右に回す）はツールチップと読み上げの名前に残す（#452。それより前は2列で［← 左へ］［右へ →］［↑ 上へ］［下へ ↓］［↺ 左に回す］［右に回す ↻］）。読み上げのIDは `WpdAdjustLeft`・`WpdAdjustRight`・`WpdAdjustUp`・`WpdAdjustDown`・`WpdAdjustRotateCcw`・`WpdAdjustRotateCw` のまま。
  5. ［元に戻す］（`WpdAdjustReset`）。入れた量を0に戻す。
  6. ［作り直す］（`WpdAdjustRemake`）。保存した2枚の写真から、入れた量で合成を作り直す。
  7. ［この位置を校正に入れる］（`WpdAdjustKeep`、#471、ADR-0052）。画面の位置を条件の新しい改訂として書かせる押下（`AdjustResult` の `keep`）を送る。押せるかどうかは答えの `allowed.keep` に従い、文はカメラ用プログラムの `rows` をそのまま出す。この欄は、校正を決めた後に出る合成にも出す。刻みの選びは `hello` の表のとおり3つ（粗い・細かい・最小）。
- 押した時: 1回押すと押下 `AdjustResult` を1回だけ送る。答えが来なくても送り直さない。送る直前に、その時読めている答えの許可で確かめ直す。矢印を押しても合成の画像は動かない（作り直す前の下見は無い）。量は［作り直す］の後の新しい版で見る。この2文は#446で変わり、欄を開いている間はつなぎ目の3か所の下見が押すたびに動く。続けて押した矢印は送り直さずに画面の待ちに入れて順に送る（下の「手直しの下見と、続けて押した矢印」）。
- 押せる時: カメラ用プログラムの答えの `allowed`（`step`・`reset`・`remake`）。画面が足すのは、状態の読み直し中・押下の送信中・撮影中・校正の流れの間・操作を受けない画面の時と、答えが今出ている結果と版を名指していない時に押させない事だけ。
- 作り直しの間（`status` が `remaking`）: 欄は自動で開く。進みの文は「保存した 2 枚の写真から作り直しています（カメラは使いません）… N 秒」。欄のボタンはどれも押せず、［出力する］と［撮り直す］も押せない。この間だけ、`resultAdjust` を1秒ほどの間隔で読む。
- 作り直しに失敗した時（`status` が `failed`）: 欄は自動で開き、「作り直せませんでした（理由: …）。前の合成はそのまま残っています」を出す。理由の語は4つだけ（「保存した写真か記録が撮影の時と違います」「合成を作れませんでした」「記録を書けませんでした」「内部のエラーです（詳細はログ）」）。画面には前の版が残る。
- 矢印が断られた時: ライブの位置合わせが同じ断りに出す文を、欄の文として出す（量は変わらない）。確かめの間は「押したことを受け付けました。位置を確かめています…」で、どのボタンも押せない。#446からは、確かめの間も矢印は押せ、［元に戻す］と［作り直す］は押せないままになる。確かめの文の後には、待っている数があれば「（続けて押した N 回分は、確かめが終わってからまとめて入れます）」が続く（ライブの手の押下と同じ文 `LiveHandBusyText`。下の節）。
- 使えない時:
  - カメラ用プログラムがこの部品を持たない（`resultAdjust` が `UnsupportedOperation`）: 欄も文も出さない。
  - 合成の無い結果（原画像だけ・撮れなかった・片台撮影・校正の撮影）: 欄も文も出さない（答えの `rows` が空）。
  - 手直しの対象外の合成（撮影の時に位置が決まっていなかった合成など）と、校正が撮影の時と変わった合成: 折りたたみの欄を出さず、カメラ用プログラムの文を薄い色の文で出すだけにする。文は「この合成は手直しの対象外です（撮影の時に位置が決まっていなかったため）。撮り直す前に、ライブの映像で位置を直してください」と「校正が撮影の時と変わったため、作り直せません。撮り直してください」。
- 新しい版: 作り直しが済むと、カメラ用プログラムの結果に版の番号（`revision`。2〜999）が付き、結果の行の「未確認　正式の校正がまだ無いため、品質の保証には使えません」のすぐ後に「保存した 2 枚の写真から作り直した合成です（版 N）」が出る。手で直した位置の文は、今までの位置合わせの行（`registration`）が言う。画面は結果を `runId` と版の組で採り、版が変わったら、その版の合成を確かめ直してから出す（版2以上は `review-rNNNN` のフォルダだけを見る。`docs/WPD_STILL_REVIEW.md` の「結果の画面での作り直し」）。［出力する］は画面に出ている版を書き出し、採用の記録は版ごとに分ける（前の版の記録は確認待ちのまま残す）。書き出しの名前は命名ルールのまま（版の印は付けない。上書きは今の命名ルールが断る）。
- 文はすべてカメラ用プログラムが作る（`wpd_camera_agent_v3_result_adjust.hpp` の `result_adjust_text`、版の行は `capture_stage_text.hpp` の `AgentRevisionRowText`）。WPFは量を計算せず、文も作らず、答えをそのまま出す（ADR-0050決定2）。
- 担当（AI）は、実機がつながっていてもいなくても、この欄の矢印・［元に戻す］・［作り直す］・［この位置を校正に入れる］を、画面の自動操作・合成した窓メッセージ・スクリプトで押さない。カメラ無しの試験だけが合成した入力を送る。
- 実装の状態: 画面とViewModelは書いた。カメラ用プログラムの側（押下の判定・作り直しの係）も実装済みで、細かい動きは継ぎ目の取り決めに合わせて書いた。ビルドと試験は未実行（※未検証）。実機では確かめていない（※要確認）。作り直し1回にかかる時間とライブへの影響は、実機で測る（※要確認）。

#### 手直しの下見と、続けて押した矢印（#446）

決まりはADR-0050の「所有者の要件と決定」の18と、`AGENTS.md`の#437の項（#446の文）。取り決め（操作 `resultPreview`）は`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「結果の画面の手直しの下見」と「続けて押した矢印」。状態（2026-12-11）: 画面（`MainWindow.xaml`・新しい `Themes/SeamCrops.xaml`）・ViewModel（`WpdCaptureStageViewModel`）・カメラ用プログラムの側は書き、ビルドは通った（C#はFoundationTestsとOperatorShellTestsまで。エラー0）。窓の試験は未実行（※未検証）。カメラ用プログラムの側の試験は結果待ち（※未検証）。実機では確かめていない（※要確認）。下の2か所（文と3枚を同じ番号の組で出す所、Agentに断られた時に画面の待ちも捨てる所）は、レビューを受けて画面の側で直している最中で、この節は決めた形を書いた（※要確認。直しが済んだら中身と突き合わせる）。

- 何が変わるか: 手直しの欄を開いている間、矢印を押すたびに、つなぎ目の3か所（上・中・下）がその場で描き直される（下見）。合成の全体・保存・出力は今までどおり［作り直す］の後の版で変わる。［作り直す］の名前は変えない。
- 置き場所: 欄を開いている間は、撮影結果の大きな画像（`ResultImage`）の所を、カメラ用プログラムの下見の文と、つなぎ目の3か所の並びに替える（`WpdCaptureStage_ResultSeamCrops`）。欄を閉じると全体の画像に戻り、読んだ下見は捨てる。3か所の並べ方・ラベルは、［詳細確認（継ぎ目・原寸）］の窓の［継ぎ目の上・中・下］の升と同じ部品（`Themes/SeamCrops.xaml` の `SeamCropRowPanel`・`SeamCropCellTemplate`。窓もこの部品に替えた）を使い、新しい見た目は作らない。原寸で出し、入らない時だけ縮める。ここでの原寸は画面の座標の単位（WPFの論理単位）で1画素で、機器の画素ではない（画面の拡大率が100%でない時は、機器の上では拡大か縮小されて見える）。つなぎ目の線は、この欄の切り抜きには出さない（窓では今までどおり出せる）。
- 何を出すか:
  - 答えの `status` が `none` か `failed` の時: 保存した版の切り抜き（［詳細確認（継ぎ目・原寸）］と同じ範囲。窓とは別に同じ絵から切り出した組）を出す。
  - `loading`・`drawing`・`shown` で、前に受け取った下見の3枚がある時: その3枚を出す。新しい3枚は、同じ番号（`previewSerial`）の物がそろってから、その番号の文と一緒に一度に替える。3枚がそろう前に新しい番号の文だけを先に出す事はしない。そろうまでは前の3枚と、それと同じ組の文を残す。
  - 下見の3枚をまだ受け取っていない時: 保存した版の切り抜きを出す。
  - 3枚は、同じ番号・同じslot・画面の結果と版を名指し、JPEGを開いた大きさが切り抜きの大きさと同じ時だけ受け取る。1枚でも違えばその組は使わず、次の読みでまた頼む。

文はカメラ用プログラムが作り、画面は出すだけ。所有者が承認した文で、言い換えない。

| 場面 | 文 |
| --- | --- |
| 下見を出している | 下見です。まだ保存していません（出力されるのは版 N のままです）。［作り直す］を押すと、この位置で合成を作って保存します |
| 初めて描いている | 下見を描いています… |
| 描き直している（前の下見が出ている） | 下見を描き直しています。いま見えているのは前の位置の下見です |
| 写真を読み込んでいる | 保存した 2 枚の写真を読み込んでいます（初めの 1 回だけ）… |
| 描けなかった | 下見を描けませんでした（理由: ○○）。保存した合成はそのままです |
| 保存した版を見ている | 保存した合成（版 N）のつなぎ目です |
| 作り直すと写真からの直しが働く位置 | この位置で作り直すと写真からの直しが働くため、下見と少し違う合成になることがあります |
| 続けて押した分を捨てた | （今の矢印の断りの文の後に）（続けて押した残りの N 回は入れていません） |

描けなかった時の理由は3つだけ: 「保存した写真が撮影の時と違います」「メモリが足りません」「内部のエラーです（詳細はログ）」。校正が変わった時は今の「校正が撮影の時と変わったため、作り直せません。撮り直してください」を使う。確かめの途中の文（今のライブの手の押下と同じ待ちの文、待ちの数つき）は、下見の文の所ではなく、手直しの欄の文（`resultAdjust` の `rows`）に出る。合成の無い結果と撮影の最中は、下見の文は出ない。

- 続けて押した時:
  - 矢印を送っている途中に押した矢印は、画面の待ち（最大10。`StepClickQueueMax`）に、押した時の向きと刻みで入れ、前の答えが来たらすぐ次を送る。押した時に画面に出ていた答えの番号（`adjustSerial`）を、押した時に控えておき、送る時にそれを付ける（Q11。送る時に読んでいる番号ではない）。1回の押下は1回だけ送り、送り直さない。待ちが10ある時の押下は入れない。
  - カメラ用プログラムも、確かめている矢印の後ろに受けた矢印を最大10まで待たせ、1つずつ順に確かめる。範囲を超えた所（または確かめで断られた所）で残りを捨て、端に寄せない。捨てた回数は上の文で出る。
  - 画面の待ちを捨てる時: ［元に戻す］か［作り直す］を押した時、結果（runか版）が変わった時、送った矢印が送れなかったか、押下そのものが断られた時（`PressNotAllowed` など）。捨てた矢印は送らない。カメラ用プログラムが押下を受けた後の確かめで矢印を断った時（自分の待ちを捨て、文に「（続けて押した残りの N 回は入れていません）」を足す時）は、画面は文を読んで判定せず、画面の待ちの矢印も送るのをやめない。送った矢印は、断りの答えより前の番号を名指しているので、カメラ用プログラムが「断りが見える前に押された物」として入れずに数え、文の N に足す（Q11。2026-12-15 の所有者の答え。取り決めに欄も操作も足さない）。文の N は、断られた矢印の後ろに押された矢印のうち入らなかった回数を、カメラ用プログラムが1回ずつ数えた物で、画面は数を作らず、足さず、答えをそのまま出す。画面の待ちに入れられなかった押下（待ちが10ある時）は送らず、数えない。断りの答えを画面が読んだ後に押した矢印は、新しい押下として入る。
  - ［元に戻す］は、矢印の送信が1つだけ動いている間も押せ（カメラ用プログラムの `allowed.reset` が出ている時）、画面の待ちを捨てて、その矢印の答えの後に、最後に読んだ答えの番号を付けて送る。
  - ［作り直す］が押せるのは、矢印を送っていず画面の待ちも空で、カメラ用プログラムが `allowed.remake` を出している時だけ。送る番号は、押した時に画面に出ていた答えの番号（見ていた量で作るため）。
  - 矢印を送っている間と画面の待ちがある間は、［出力する］［書き出す］［撮り直す］を押せない（まだ送っていない量が残っているため）。
- 読む間隔: `resultPreview` は、欄を開いていて手直しが提供され、保存した版の3か所が分かっている間、状態の読みの回ごとに1回（`slot` 無し）読む。3枚の画像は、`shown` で番号がまだ受け取っていない物の時だけ読む。`resultAdjust` は、矢印を送っているか画面の待ちがある間、答えの番号が動いている間（カメラ用プログラムが矢印を受けているか確かめている間）、下見が読み込み中か描いている間は状態の読みの回ごとに読み、それ以外は今の1秒のまま。
- 使えない時: カメラ用プログラムがこの部品を持たない（`resultPreview` が `UnsupportedOperation`）時は、#445の形のまま（欄を開いても大きな画像の所は替えない）。最初の答えで持たないと分かったら、その後は頼まない。
- 分かっている限り（※要確認）: カメラ用プログラムは、画面が欄を閉じている時や、下見を読まない古い画面がつながっている時も、受けた矢印ごとに写真の読み込み（約200MB ※推定）と描画を行う（#304に送る）。切り抜きのJPEGが256KiBを超えると、画質を下げずに「描けませんでした（理由: 内部のエラーです（詳細はログ））」になる。下見が出るまでの秒数と作り直しの秒数は実機で測っていない。
- 下見は表示にだけ使う。保存も書き出しもせず、記録にも残らない。［出力する］が書き出すのは、画面に出ている保存した版だけ。
- 担当（AI）は、下見のためにも矢印・［元に戻す］・［作り直す］を画面の自動操作・合成した窓メッセージ・スクリプトで押さない（上の節と同じ）。

#### 撮影結果の画面の間のライブ（#449）

決まりはADR-0050の「所有者の要件と決定」の19、変更表の`FR-LV-002`の行の追記（#449）、`AGENTS.md`のADR-0050の項の(a)と操作の列。取り決め（押下 `DismissResult`・結果の行の種類 `liveHeld`）は`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「結果の画面の間のライブ」。状態（2026-12-11）: 実装・組み立て・カメラなしの試験は済んだ（流した試験と結果は同じ節の状態の行）。窓を開く試験（`--wpd-capture-screen`）は2026-12-11に1回流して `exit=0`・`PASS`（`hardwareOperations=0`）。実機は※未検証。

- 何が変わるか: カメラの熱を抑えるため、撮影結果の画面が出ている間は2台ともライブを止めたままにする。撮り終えた時にライブを戻していた1回は、カメラ用プログラムが持ち、人が［撮り直す］で結果を片付けた時か、結果から［校正］を開いて校正を始めた時に送る。開発用プレビューは変えない。
- 新しいボタンは無い。見た目も変えない。
- 結果の行: カメラ用プログラムの種類 `liveHeld` の行を、結果の行の最後にそのまま出す。文は「確認の間はカメラを止めています。［撮り直す］で映像に戻ります。」（所有者が承認した文で、言い換えない）。行はカメラ用プログラムがその結果のライブの1回を持っている間だけ来る。失敗・期限・止め・結果の分からない組の結果には来ない。
- ［撮り直す］: 今どおり結果をその場で片付けて準備の画面に戻り、そのあと押下 `DismissResult` を1回だけ送る。送り直さない。ライブを始めるかどうかは画面で決めず、結果の種類（成功・失敗・片台）でも送るかどうかを分けない（ADR-0050決定2）。答えを待つ1往復の間は、ほかの押下と同じく操作を受けない。カメラ用プログラムが部品を持たない（1回目の答えが `UnknownPress`）時は、その接続では以後送らず、文も出さない。
- 結果から［校正］を開いた時: 送るのは今どおり校正の `open` だけで、`DismissResult` は送らない。撮らずに戻って同じ run の結果を出し直す時は、結果の行だけをカメラ用プログラムの今の行に取り替え（`liveHeld` が残らないように）、記録・画像・選び・版は替えない。
- 片付けた後: ライブが上がるまでは、準備の画面に今の文（「ライブを開始しています。しばらくお待ちください」「ライブを始めています。カメラを開いています」）が出る。新しい文は無い。ライブが戻らなかった時は、準備の画面の［ライブを始める］が今どおり押せる。
- 変えない物: 手直し・下見・作り直し・［詳細確認（継ぎ目・原寸）］・［出力する］・［書き出す］（どれもカメラを使わない）。出力は止めない。
- 分かっている限り（※要確認）: ［撮り直す］を押してから映像が出るまで数秒待つ（秒数は実機で測っていない。※未計測）。図面を替えた後の［自動調整］は、映像が戻るまで動かないので、その分遅れる。熱がどれだけ下がるかは測っていない（※未計測）。結果の画面の間は、ほかの頁（設置・校正など）の映像や水準器も止まって見える（※要確認）。結果から校正を開いて撮らずに戻ると、結果の画面の間もライブが動いている（止め直す押下は作らない）。古い画面と新しいカメラ用プログラムの組み合わせでは、結果の行は出るが［撮り直す］はライブを始めないので、人が準備の画面の［ライブを始める］を押す（同じ出力で配るので起きない見込み。※要確認）。
- 担当（AI）は、実機がつながっていてもいなくても、結果の画面の［撮り直す］を画面の自動操作・合成した窓メッセージ・スクリプトで押さない（ライブを始めうるため。`AGENTS.md`のADR-0050の項の操作の列）。カメラ無しの試験だけが合成した入力を送る。

#### 結果の片付けの確かめと、カメラ用プログラムの終わり（#451）

点検（#450）のHIGH 4件の直し。所有者の言葉は「HIGHの4件から直していって」。決まりはADR-0050の「所有者の要件と決定」の20と`AGENTS.md`のADR-0050の項（どちらも所有者に見せてから入れた）。取り決め（任意の読み`readSendsEnded`）は`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「撮影の画面の Agent の終わりと閉じ方」。状態（2026-12-11）: 実装済み（`450666ec`）。試験: 2026-12-11に、変えた所に当たる試験だけを1回流した。C#は `A0CameraStitcher.M3.FoundationTests.exe` が `Foundation tests: 250/250 passed.`、`A0CameraStitcher.M3.OperatorShellTests.exe` の `--wpd-result-put-away`・`--wpd-agent-restart`・`--wpd-close-when-sends-ended`・`--wpd-result-live-hold`・`--wpd-agent-lifecycle` がどれも `PASS`（`hardwareOperations=0`）。C++は `ctest -C Release -R` で1本ずつ流した14本（`wpd_camera_agent_protocol_v3_contracts`・`agent_stage3_session_contracts`・`wpd_camera_agent_source_contracts`・`wpd_camera_agent_session_contracts`・`wpd_camera_agent_session_behavior_contracts`・`wpd_camera_agent_dispatcher_contracts`・`wpd_camera_agent_fixes_contracts`・`agent_stage3_fixture_agreement_contracts`・`agent_stage3_capture_contracts`・`agent_stage3_capture_agreement_contracts`・`agent_stage4_session_contracts`・`agent_stage4_recalibration_contracts`・`agent_stage4_live_agreement_contracts`・`capture_stage_text_contracts`）がどれも `Passed`。窓を開く試験（`--wpd-capture-screen`）も同じ日に1回流して `exit=0`・`PASS`（`hardwareOperations=0`）。実機は※未検証（所有者が確かめる）。

下の文（T1・T2・T3・T6）は所有者が2026-12-11に認めた文で、実装の定数と同じ（T1・T2・T3は`src/m3/OperatorShell/ViewModels/WpdCaptureStageViewModel.cs`の`RetakeConfirmation`・`CloseConfirmation`・`AgentEndedReason`、T6は`src/m3/OperatorShell/Hardware/WpdCameraAgentLifecycle.cs`の`LifetimeEndedCause`・`LifetimeEndedAction`）。文を変える時は、実装とこの節と`docs/OPERATOR_GUIDE.md`の該当の所を一緒に直す。

- 何が変わるか:
  - H-1: 出力していない結果を［撮り直す］か窓の×で片付ける時だけ、確かめの窓を1回出す。
  - H-2: カメラ用プログラムが終わったら、撮影の画面に終わった理由と［カメラ用のプログラムを起動する］を出す。押すのは人。押してもライブは始めない。
  - H-3: 起動から12時間でカメラ用プログラムが終わった時（終了コード0）の文を直す。12時間は変えない。
  - H-4: カメラ用プログラムが「どのカメラにももう何も送らない」と答えた時は、StartLiveが許されていなくても×で閉じる。強制終了はしない。新しい文は無い。
- 新しいボタンは［カメラ用のプログラムを起動する］の1つ（ライブの段・合成の段にある物と同じ文）。ほかに見た目は変えない。

##### 出力していない結果の確かめ（H-1）

- 出力していない結果: 結果の選択肢に「出力」があり、表示中の版を［出力する］でも［書き出す］でも保存していない結果（※仮定。所有者の物差しの「出力」に合わせた）。［書き出す］は、書けた時だけ「出力した」とみなし、書けなかった時は出力していないままにする。作り直しなどで版が変わると、また「出力していない」になる。
- 「出力」の選択肢が無い結果（失敗・片台撮影など）、出力した結果、結果が無い時は聞かない。
- 窓は今の確認の窓（題は「確認」）を使う。「戻る」は取り消しのボタンで、Escと確認の窓の×も「戻る」と同じ。

| 場面 | 本文 | ボタン |
| --- | --- | --- |
| T1 ［撮り直す］ | この結果はまだ出力していません。撮り直すと、この結果はもう表示できません。 | ［撮り直す］［戻る］ |
| T2 窓の× | この結果はまだ出力していません。アプリを閉じると、この結果はもう表示できません。 | ［閉じる］［戻る］ |

- ［撮り直す］で「撮り直す」: 今どおり結果をその場で片付け、`DismissResult`を1回送る（#449の形のまま）。
- ［撮り直す］で「戻る」: 結果はそのまま、ライブも止まったまま。何も送らない。
- 確かめの窓が出ている間に表示中の結果（版）が変わったら、「撮り直す」を選んでも片付けず、何も送らない。
- ×で「閉じる」: 今の閉じる手順へ（ライブを止めてカメラ用プログラムを閉じる）。閉じる手順が止まって窓が残った後、同じ版の結果のままもう一度×を押した時は聞き直さない。
- ×で「戻る」: 窓は開いたまま。監視も操作も今のまま。
- 一度片付けた結果は、撮影用アプリの2台の道では開き直せない（履歴の入口が無い）。保存した原画像と記録は消さない。止めの記録と記録も片付けで解かない（今のまま）。

##### カメラ用プログラムが終わった時の帯と［カメラ用のプログラムを起動する］（H-2・H-3）

- 置き場所: 撮影の画面の操作の欄の中身のいちばん上（送らなくても最初に見える場所。知らせの行（Notice）より上）に帯を1つ。結果の画面の間も見える（※要確認。XAMLの入れ子で確かめる）。
- 帯の中身: 終わった理由の文（撮影用アプリの寿命の文。ライブの段・合成の段と同じ文）と、出せる時だけボタン［カメラ用のプログラムを起動する］（読み上げのID `WpdRestartAgent`）。
- 理由の欄（［撮影］の下の押せない理由など）: 終わった後は「カメラ用のプログラムの状態を読み直しています」に替えて、T3「カメラ用のプログラムが終了しています」を出す。詳しい文とボタンは帯が持つ。
- ボタンを出す時: 終わり方がExited（どの終了コードでも）か起動の失敗の時。出さない時: Blocked（前のカメラ用プログラムが止まったと確かめられない。今のBlockedの文だけを出す）、閉じている途中、答えを信じられなくなった後（今の「アプリを閉じて、開き直してください」のまま）、押した後の起動の途中。
- 押した時: 新しいカメラ用プログラムを起動してつなぎ直す。カメラへは何も送らない（読みだけ）。ライブは始めない。人が準備の画面の［ライブを始める］を押す。#449のライブの1回は引き継がない。
- 起動し直しに失敗した時: 帯に起動の失敗の文を出し、ボタンは残す。
- 自動では起動し直さない（`AGENTS.md`の「Normal launch never auto-restarts」と同じ考え）。
- 起動し直した後に残る物: 表示中の結果（出力と［書き出す］はできる。手直し・作り直し・下見・［詳細確認（継ぎ目・原寸）］は出ない）、止めの記録（解かない）。消える物: 確かめた位置・手で合わせた位置（カメラ用プログラムの中にあるため）。起動し直した後は、アプリを開き直した時と同じ扱い（所有者が認めた）。位置は校正の位置に戻り、手で合わせた分は消え、最初の［ライブを始める］で映像からの推定が1回走る。
- 起動し直した後に前の結果を［撮り直す］で片付けた時は、画面で片付けるだけで`DismissResult`は送らない。準備の画面に戻り、ライブは止まったまま。
- 寿命の文（H-3）: 終了コード0の時の文を次にする。帯には「カメラ用のプログラムが終了しました。」「映像の表示は止まりました。」と組んで出る。

| 部分 | 文 |
| --- | --- |
| T6 原因 | 起動してから決まった時間がたったため、決まりどおり終わりました（終了コード 0）。 |
| T6 すること | 続けるには、[カメラ用のプログラムを起動する] を押してください。 |

- 文に「12時間」は入れない。数はカメラ用プログラムの定数1か所にだけ置き、案内書（`docs/OPERATOR_GUIDE.md`）で12時間と書く。
- 今の終了コード0の文（「終了コード 0。」「もう一度始めても同じなら、この終了コードを添えて連絡してください。」）は使わなくなる。ライブの段・合成の段で終了コード0が出た時も同じ新しい文になる（文は寿命の文1か所の持ち物のため）。
- 終わりの予告（残り時間の表示）は入れない。

##### ×で閉じる時（H-4）

- 今の条件（撮影が無いか終わっている・カメラがすべて止まっている・StartLiveが許されているか校正が結果の頁で待っている）がそろえば今のまま閉じる。
- そろわない時、撮影が無いか終わっていてカメラがすべて止まっているか失敗していれば、カメラ用プログラムに「もう何も送らないか」を1回読む。はいなら閉じる。いいえ・部品を持たないカメラ用プログラムなら、今のまま閉じずに「A0 Camera Stitcher — カメラ用のプログラムを閉じられません」の箱を出す。
- 新しい文は無い。閉じられた時は窓が消えるだけ。
- 記録先の準備中・設定の書き込み中・撮影中・校正の計算や書き込みの最中は、今のまま閉じない。終わってからの×で閉じる。
- 強制終了はしない。閉じた後、カメラ用プログラムは自分で終わる（終了コード10）。次にアプリを開いた時に終了コード6の文（「カメラを別のアプリが使っている可能性があります」）が出る見込み（※要確認）。

##### 変えない物と担当（AI）

- 変えない物: #449の形（結果の表示中はライブを止めたまま、［撮り直す］はライブを1回始める、結果を先に片付けて`DismissResult`は後に1回）。出力・書き出しの手順と文。12時間と、撮影を断る時間（終わりの3分45秒前から）。ライブの段・合成の段の起動し直し。
- 担当（AI）は、実機がつながっていてもいなくても、［カメラ用のプログラムを起動する］を画面の自動操作・合成した窓メッセージ・スクリプトで押さない（`AGENTS.md`のADR-0050の項の操作の列）。確かめの窓（T1）の［撮り直す］も、今の［撮り直す］の決まり（上の節）のとおり押さない。カメラ無しの試験だけが合成した入力を送る。

#### 点検（#450）の残りの直しで画面の動きが変わる物（#453）

点検（#450）のMEDIUMの直しのうち、文も決まりも変えずに直せる物（1本目）で、画面の動きが変わる所。M-14とM-18を含め、この節の物はすべて撮影用アプリに入れた（画面の側は`src/m3/OperatorShell/ViewModels/WpdCaptureStageViewModel.cs`・`MainWindow.xaml`・`WpdCalibrationViewModel.cs`・`WpdCameraSettingsPanelViewModel.cs`）。手引き（`docs/OPERATOR_GUIDE.md`）は、この節の動きに合わせた。

状態（2026-12-11。作業木の版は画面の側の直しの後に試験の片付けを直した物）:

- 組み立て: `dotnet build A0CameraStitcher.M3.slnx -c Release -m:1 -nodeReuse:false -p:UseSharedCompilation=false … -p:A0EnableWpdDualPath=true` → `0 エラー`（2026-12-11）。
- 窓なしの試験（`A0CameraStitcher.M3.OperatorShellTests.exe <入口>`）: `--wpd-read-guard`・`--wpd-result-verify`・`--wpd-agent-restart`・`--wpd-result-put-away`・`--wpd-result-live-hold`・`--wpd-close-when-sends-ended`・`--wpd-right-column`・`--wpd-agent-lifecycle`。どれも最後の行が`PASS …; hardwareOperations=0`で、終了コード0（2026-12-11）。`--wpd-read-guard`は、1回目は試験の片付けがフォルダを消す所で`IOException`になり、片付けを直して流し直した2回目で5本とも出てPASS。
- 窓の試験 `--wpd-capture-screen`: 1回目は赤（終了コード1）。落ちたのは前からある［自動調整］の窓の試験の1か所で、待つ押しが片付く前に理由の文を読む揺れ（今夜の変更の外）。同じバイナリの2回目は緑（終了コード0、最後の行 `PASS the Stage 3 capture, review, export and camera hold surface; hardwareOperations=0`）（2026-12-11）。
- カメラ用プログラムの側（C++）の試験の結果は`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「#453 の 1 本目の直し」の状態に書く。
- 画面で人が見て確かめる事と、実機: ※未検証。

- どの直しも、カメラ用プログラムへ送る押下を増やさない。自動で押す入口を足さない。読み直しと確かめ直しは、状態の読みと手元のファイルの読みだけ。
- 新しい文・新しいボタンは無い。出す文は今ある文だけ。
- 出力は止めない。強制終了しない。

##### 状態の読みが想定外の失敗をした時（M-1）

- 今: 状態の読みが、取り決め違反・相手違い・IO・時間切れ以外の例外で失敗すると、読みの輪が黙って止まる。映像と表示が止まり、文は出ない。カメラ用プログラムを起動し直した直後の最初の読みで起きると、輪が始まらず、帯もボタンも出ない。
- 変えた後: 想定外の失敗も、ほかの読みの失敗と同じ扱いにする。輪は続ける。映像を消し、理由の欄は今ある「カメラ用のプログラムの状態を読み直しています」。5回続いたら、今ある知らせ「カメラ用のプログラムと連絡が取れません。映像の表示は止めました。カメラが止まったかは確かめていません」を出す。次の読みが通れば、知らせは今どおり消える。起動し直しの直後の最初の読みで起きた時も輪は始め、帯は出さない（カメラ用プログラムは動いているため）。
- 読みの間隔は今の決まりのまま。

##### 結果の手直しの間の読みの間隔（M-8）

- 今: 結果の画面の間はライブが止まるので（#449）、状態の読みが500 msおきになり、手直しの下見（#446）が最大で約1秒遅れる。
- 変えた後: 結果の画面で、手直しの欄が開いている間と、作り直しの間は、ライブが動いている時と同じ間隔（100 ms）で読む。欄を畳んでいる時と、結果を見ているだけの時は500 msのまま。
- 変わるのは読みの間隔だけ。押下は増えない。

##### 合成の画像を別スレッドで開く（M-9）

- 今: 結果の合成のJPEG（等倍）と、片台撮影の1枚を、UIスレッドで開く。開く間、画面が固まる恐れがある（固まる長さは※未検証）。
- 変えた後: 開く所だけを別スレッドに移す。開く時の大きさは変えない（結果の合成は縮めない。［詳細確認（継ぎ目・原寸）］と手直しの下見は、同じ絵から等倍で切るため）。開いている間に結果が替わった時は、開いた絵を使わない。
- ライブの映像は今どおりUIスレッドで開く（大きさに上限がある）。

##### 合成の確かめ直し（M-4）

- 今: 結果の合成を出力の前に確かめるのは1回だけ。失敗すると「合成画像を確かめられませんでした」が出て、［出力する］が押せないまま、確かめ直す道が無い。この文は次の押下で消える。作り直した版で失敗すると、二度と確かめず、画面は前の版のままになる。
- 変えた後: 確かめは、結果が来た時の最初の1回と、その後の状態の読みで2回まで（合わせて3回。結果の版ごとに数える。`MaxReviewAttempts`）。確かめが失敗した後は、確かめの最中を除き、ほかの知らせが無い時に「合成画像を確かめられませんでした」を出し続ける（押下で消さない。`ReviewProblem`）。途中で通れば、今どおり出力できる。
- 作り直した版（新しい版）: 同じく最初の1回と2回の確かめ直しで、3回目の失敗までは画面が「遅れている」扱い（`ShownVersionBehind`）で、その間は［出力する］［書き出す］［撮り直す］を押せない。画面には前の版がそのまま出ている。3回目が失敗した時はその版を断り、「合成画像を確かめられませんでした」を知らせに1回出す（この知らせは次の押下で消える）。その後は今どおり前の版（確かめ済み）を出力できる。
- 最初の版が3回とも確かめられない時は、出す物が無いまま理由の文を出し続け、［撮り直す］を残す。人が確かめ直すボタンは無い（新しいボタンなので、この直しには入れない）。2本目で［もう一度確かめる］を足した（下の「画面の文の新設・変更と、隠す物・新しい入口（#453 の 2 本目）」）。
- 確かめ直しは手元のファイルの読みだけで、カメラ用プログラムには何も送らない。押下の最中は確かめ直さない。カメラ用プログラムへの継ぎ目の読み（`seamView`）は、今どおり確かめが通った後に1回だけ。

##### 知らせを結果の欄に出す（M-14）

- 前: 知らせの行（`Notice`。［出力する］の成否などの文）は、操作の欄のいちばん下にあった。結果の画面では手直しの欄の下になり、見落としやすかった。
- 今: 知らせの行は2か所あり、どちらか一方にだけ出る。結果の欄が出ている間は、［出力する］［書き出す］［校正］のすぐ下（手直しの欄の上）の行（`WpdCaptureStage_ResultNotice`。`ShowNoticeInResult`）に出し、いちばん下の行は隠す。結果の欄が無い時は、いちばん下の行（`WpdCaptureStage_Notice`。`ShowNoticeBelow`）に出す。知らせが空の時はどちらも出ない。同じ文を2か所に同時に出さない。
- 出す文は今ある知らせの文の全部で、変えない。どちらの行も読み上げは今どおり（`LiveSetting`が`Polite`）。

##### 撮影の間、映像の場所に進みの行を出す（M-18）

- 前: 撮影の間は、つないだ映像の場所が空白になった。進みは操作の欄の小さい1行だけだった。
- 今: 「つないだ映像」の表示で映像が無く、撮影の状態がライブ停止中・撮影中・合成中の間だけ、映像の場所の真ん中に文を出す（`LivePlaceholderText`。部品は`WpdCaptureStage_LivePlaceholder`）。文はカメラ用プログラムの進みの行（撮影の欄の行と同じ。今は「ライブを止めています」「2 台に撮影を送っています」「つないだ画像を作っています」「1 台に撮影を送っています」）。進みの行が無い時は、今ある状態の文（ライブ停止中・撮影中は「撮影処理中」、合成中は「合成処理中」）。「カメラごと」の表示では、新しい映像が来ていない欄に、同じ進みの行を出す（#426。画面では※未検証）。ライブを開いたまま撮る版では、準備の間の進みの行は「映像を一時止めて、撮影の準備をしています」。「つないだ映像」の表示で最後の映像が残っている間は、真ん中には出さず、撮影の欄の行だけに出す（※要確認）。
- 文は映像の拡大の外に置き、映像の場所のセルの大きさを変えない。クリックは取らない。読み上げは`Polite`。
- ライブを始めている間・止まっている間の文と経過の秒は、新しい文なので、この直しには入れない。3 つ目の束で入れた（下の「映像の場所の待ちの文と、図面を入れ替えた時のすすめ（#453 の 3 つ目の束）」。その後は、撮影の 3 状態以外でも映像の場所に文が出る）。撮影の間の秒は今も入っていない。

##### 閉じる時に、飛んでいる読みを取り消さない（M-3の画面の側）

- 前: 窓を閉じ始めると、読みの輪の札で、カメラ用プログラムへ出ていた状態の読みも取り消していた。読みの答えが受け取られないと、カメラ用プログラムが終わる恐れがあった（カメラ用プログラムの側の取り決めは`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「答えが受け取られなかった時（#453・M-2・M-3）」）。
- 今: 読みの輪の札は、鍵の待ちと読みの間の待ちだけを終わらせる。出た読み（`PollOnceAsync`の状態の読み）には、窓を閉じる時（`Close()`）にだけ取り消される札を使い、答えは受け取ってから今の閉じ方に進む。押下の扱いは変えない。
- カメラ用プログラムを起動し直して、読みが鍵を待つ間につなぎ先が替わった時は、その読みは古いつなぎ先を読まない。

##### 畳んだ手直しの欄を開き直さない（L-7）

- 前: 手直しの欄は、作り直しの最中や失敗の間、状態を読むたびに画面が開き直していた。人が畳んでも、次の読みで開いた。
- 今: 画面が欄を開くのは、カメラ用プログラムの答えの状態が「何もしていない」以外の状態に替わった時だけ。同じ状態が続く間は、人が畳んだ欄は畳んだまま。答えが無かった読みでは、印を変えない。

##### 確かめの窓は1枚ずつ

- 確かめの窓（止めを解く、［この設定で承認］、［PCへ取り込む準備］、閉じる時、まだ出力していない結果を［撮り直す］で片付ける時）は、同時に1枚しか開かない。窓が開いている間も画面は状態を読み続けるので、閉じる時の確かめなどが2度目に来る事がある。窓が開いている間に来た2枚目は「戻る」として扱い、何も片付けず、何も送らない。

##### 新しいカメラ用プログラムに、校正と設定を聞き直す

- ［カメラ用のプログラムを起動する］で新しいカメラ用プログラムにつないだ時、前のカメラ用プログラムが校正（`calibration`）と「カメラの設定」（`cameraSettings`）を持っていたかは、前のカメラ用プログラムの事実として忘れる。画面が持っていた校正の流れと読んだ設定も捨てる。新しいカメラ用プログラムには、最初につないだ時と同じように1回ずつ聞き直す。

#### 画面の文の新設・変更と、隠す物・新しい入口（#453 の 2 本目）

点検（#450）の残りのうち、画面に出る文が増える・変わる物と、隠す物・入口を足す物。画面の側は`src/m3/OperatorShell/ViewModels/WpdCaptureStageViewModel.cs`・`WpdExportNamingViewModel.cs`・`MainWindow.xaml`・`MainWindow.xaml.cs`、出力先のフォルダの検査は`src/m3/Foundation/Transactions/WpdPairReviewFiles.cs`・`WpdPairReviewService.cs`。カメラ用プログラムが作る文（結果の行`liveStopped`、写真の2回目からの読み込みの文、閉じを確かめられなかった後の記録先の準備の理由）は`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「#453 の 2 本目」に書く。手引き（`docs/OPERATOR_GUIDE.md`）は、この節に合わせた。

状態（2026-12-12。作業木 wt-result-preview、実機なし）:

- 文の表は所有者に見せ、書いたとおりに入れると決まった（2026-12-12）。作業木（枝`claude/issue-453-tier2-texts`）にだけあり、main には入っていない。
- 組み立て: `dotnet build A0CameraStitcher.M3.slnx -c Release` → 警告0・エラー0（2026-12-12）。
- 窓なしの試験（`A0CameraStitcher.M3.OperatorShellTests.exe <入口>`）: `--wpd-second-bundle`・`--wpd-result-verify`・`--wpd-result-put-away`・`--wpd-read-guard`・`--wpd-right-column`・`--wpd-result-live-hold`。どれも終了コード0・`hardwareOperations=0`（2026-12-12）。
- 窓の試験 `--wpd-capture-screen`: 終了コード0・`hardwareOperations=0`（2026-12-12）。
- Foundation の試験 `A0CameraStitcher.M3.FoundationTests.exe --wpd-export-naming`: `Foundation tests: 13/13 passed.`（2026-12-12）。
- カメラ用プログラムの側（C++）の試験の結果は`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「#453 の 2 本目」の状態に書く。
- 画面で人が見て確かめる事と、実機: ※未検証。

- カメラ用プログラムへ送る押下は増えない。［もう一度確かめる］と設定の欄の［校正］は、何も送らない。自動で押す入口は足さない。
- 出力は止めない。出力・書き出しはファイルを上書きしない（今のまま）。
- 表の M-18 のうち、ライブを始めている間・止まっている間の文と経過の秒は、この束には入っていない。3 つ目の束で入れた（下の「映像の場所の待ちの文と、図面を入れ替えた時のすすめ（#453 の 3 つ目の束）」）。撮影の間の秒は、3 つ目の束にも入っていない。

##### 文の表

文はソースの定数のとおり。「定数」の列は`WpdCaptureStageViewModel`（`Stage.`）か`WpdExportNamingViewModel`（`Naming.`）の名前。

| 件 | 出る時と場所 | 文 | 定数 |
| --- | --- | --- | --- |
| M-15 | 押した結果を確かめられなかった時など（知らせの行）。［PCへ取り込む準備］を押した後の理由の欄にも出る | 操作の結果を確かめられませんでした。画面の表示が変わるまで数秒待ち、変わらなければもう一度押してください | `Stage.UnconfirmedOperation` |
| M-15 | 押しが断られ、カメラ用プログラムの理由の文が無い時（印の表が満杯の時を除く。知らせの行） | この操作は受け付けられませんでした。表示が変わるのを待ってから、もう一度押してください | `Stage.OperationRefused` |
| M-15・M-4 | 合成画像を確かめられなかった時（知らせの行） | 合成画像を確かめられませんでした。［もう一度確かめる］を押すか、［撮り直す］で撮り直してください | `Stage.ReviewUnavailable` |
| M-15・M-4 | 手直しで作り直した版を 3 回確かめても通らなかった時。画面に出ているのは前の版で、［もう一度確かめる］は出ない（知らせの行。#456 の Q14。所有者の承認 2026-12-15） | 手直しした画像を確かめられませんでした。前の画像のまま［出力する］か、［撮り直す］を押してください | `Stage.ReviewNewVersionUnavailable` |
| M-15・M-4 | ［出力する］で、合成画像の採用の記録を書けず、何も出力しなかった時（知らせの行。書き出しには進まない。#456 の Q14。所有者の承認 2026-12-15） | この合成画像を採用できず、出力していません。もう一度［出力する］を押してください | `Stage.ReviewNotAdoptedText` |
| M-15 | ［PCへ取り込む準備］を押した後、結果が分からなかった時。上の M-15 の1行目の文（「もう一度押してください」）は、押す物が無いので、この場面ではこの文に替える（知らせの行と理由の欄。#456 の Q15。所有者の承認 2026-12-15） | ［PCへ取り込む準備］の結果を確かめられませんでした。もう一度押すには、アプリを閉じて開き直してください | `Stage.RecordingDestinationUnconfirmed` |
| M-15 | 片台だけで撮った結果で、その 1 枚の写真を確かめられなかった時。押すボタンは［撮り直す］だけ（知らせの行。#456 の Q15。所有者の承認 2026-12-15） | このカメラの写真を確かめられなかったため、表示していません。要る時は［撮り直す］で撮り直してください | `Stage.OneCameraUnconfirmed` |
| L-4 | ［撮り直す］の答えが来なかった時。上の M-15 の1行目の文をこの文に替える（知らせの行） | ［撮り直す］の結果を確かめられませんでした。ライブが始まらない時は［ライブを始める］を押してください | `Stage.RetakeUnconfirmed` |
| M-24 | Ctrl+F で、2台目の AF を画面が送らなかった時（状態の読みが間に合わない・カメラ用プログラムが許さなくなった）。ほかの押下か窓を閉じる事で終わった時は出さない。知らせの行に足す | {カメラの名前} の AF は送りませんでした。ピントを確かめ、要るならもう一度 Ctrl+F を押してください（{カメラの名前}は2台目のカメラの名前。今は CAM-B） | `Stage.FocusNotSentText` |
| L-17 | ［出力する］で保存先に出した後、同じ結果の間（［出力する］の下。`WpdCaptureStage_OutputDoneReason`） | この結果は出力済みです。もう 1 枚残す時は［書き出す］を使ってください | `Stage.OutputDoneText` |
| L-15 | ［出力する］で書き出せた時（知らせの行）。前は「書き出しました: {名前}」。［書き出す］の成功の文「書き出しました」は変えない | 出力しました: {名前} | `Stage.OutputDoneNotice` |
| L-15 | 止めがある時（止めの記録が読めている時）の、［PCへ取り込む準備］の理由。前は「カメラの状態を確認し、撮影の準備画面で保留を解消してください」。止めの記録が読めない時は、下の次の行（#456 の Q17） | カメラの状態を確認し、撮影の準備画面で止めを解いてください | `Stage.ReleaseHoldInstruction` |
| L-15 | 撮影を止める記録が読めず、［PCへ取り込む準備］が押せない時の理由。記録が読めないと、準備の画面にも止めを解くボタンが出ないので、そこへ向かわせる文は出さない（#456 の Q17。所有者の承認 2026-12-15） | 撮影を止める記録が読めないため、準備できません。技術担当へ知らせてください | `Stage.HoldRecordUnreadableText` |
| #456 Q7 | ［左AF］［右AF］［両方AF］が、カメラ用プログラムの行は許すのに押せない時で、理由を知っているのが画面だけの時（前の押しの答えを待っている・Ctrl+F の待ち・校正の押しの最中）。ボタンの上のマウスと読み上げに出す。カメラ用プログラムの理由の文があるカメラの行では、その文を使う | 前の操作が終わるまで待ってください | `Stage.AfWaitForPreviousText` |
| #456 Q7 | 同じで、撮影の途中（`StoppingLive`・`Capturing`・`Composing`）の時 | 撮影中です | `Stage.AfCaptureRunningText` |
| #456 F3 | 閉じる途中で、カメラ用プログラムが止まったことを確かめられなかった時の、「A0 Camera Stitcher — カメラ用のプログラムを閉じられません」の箱の本文。撮影用アプリの 2 台の道だけ。ほかの道の文と、起動し直しの時にも使う共通の文は替えない。閉じる流れは替えない | カメラ用のプログラムが止まったことを確かめられませんでした。アプリはまだ閉じていません。この画面では、もう撮影できません。しばらく待ってから、もう一度 × で閉じてください。続く時は技術担当へ知らせてください | `Stage.CloseNotConfirmedText` |
| #456 F3 | 上の箱が出た後、撮影の画面の理由の欄（状態を読み直している間の「カメラ用のプログラムの状態を読み直しています」の代わり）。閉じられなかった時に立てる印がある間だけ出す。ふつうに閉じている間は出さない | アプリを閉じる途中です。もう一度 × で閉じてください | `Stage.CloseUnderWayReason` |
| #456 M-2 | アプリの × で、撮影の途中（ライブを止めている間・ライブを開いたまま撮る版で撮影の準備をしている間・シャッターを送っている間・写真を取り込んでいる間。`StoppingLive`・`Capturing`と、押したが状態にまだ出ていない撮影）。確認の窓（題は「確認」。ボタンは［閉じる］［戻る］）。［閉じる］は今までの閉じ方のまま、［戻る］は何も変えない。出力していない結果の確かめより先に聞く。カメラ用プログラムに送る事は替えない | 撮影の途中です。今閉じると、まだ押していないシャッターは押さず、この撮影の結果は表示できません。終わるまで待つ時は［戻る］を押してください。 | `Stage.CloseDuringCaptureConfirmation` |
| #456 M-2 | 同じで、つないだ画像を作っている間（`Composing`） | つないだ画像を作っている途中です。撮った写真は保存してあります。今閉じると、この撮影の結果は表示できません。終わるまで待つ時は［戻る］を押してください。 | `Stage.CloseDuringComposeConfirmation` |
| M-21 | ライブの押下が`StopLive`で、撮影の状態がライブ停止中（`StoppingLive`）か撮影中（`Capturing`）の間の、ライブのボタンの札。それ以外は今どおり「ライブを止める」「ライブを始める」。押下と押せる条件はカメラ用プログラムのまま | 撮影を止める | `Stage.LiveActionStopCapture` |
| L-11 | ［書き出す］で、選んだ名前のファイル（かフォルダ）がもうある時。書かずにこの文を出す。確かめた後・書く前にできたファイルで書けなかった時も同じ文（知らせの行） | 同じ名前のファイルがあります。上書きはしません。別の名前を選んで、もう一度［書き出す］を押してください | `Stage.ExportNameTakenText` |
| L-12 | 名前の決まり（保存先・接頭辞・接尾辞・種類・桁数・次番）を保存できなかった時。次に保存できるまで出す（命名ルールのカードの下。`WpdCaptureStage_NamingSaveProblem`） | 名前の決まりを保存できませんでした。アプリを閉じるまでは今の決まりで出力します。開き直すと前の決まりに戻ります | `Naming.SaveProblemText` |
| M-19 | 本体が連番で、見本の名前のファイル（かフォルダ）が保存先にもうある時（見本の下。押す前に出る） | 保存先に同じ名前のファイルがあります。次番を変えてください | `Naming.NameTakenInFolderSequenceText` |
| M-19 | 本体が日付で、同じ時（見本の下） | 保存先に同じ名前のファイルがあります。本体が「日付」なので、同じ日の 2 枚目は同じ名前になります。本体を「日付+時間」にするか、接頭辞か接尾辞を変えてください | `Naming.NameTakenInFolderDateText` |
| M-19 | ［出力する］で名前が重なった時、本体が日付（「この合成画像を採用しましたが、書き出せませんでした。」の後）。連番の時は今の文「同じ名前のファイルがあります。名前か次番を変えて、もう一度［出力する］を押してください」のまま | 同じ名前のファイルがあります。上書きはしません。本体を「日付+時間」にするか、接頭辞か接尾辞を変えて、もう一度［出力する］を押してください | `Naming.NameTakenByClockText` |
| M-19 | 同じで、本体が日付+時間の時。本体はもう「日付+時間」なので、その案内は出さない（#456 の Q16。所有者の承認 2026-12-15） | 同じ名前のファイルがあります。上書きはしません。接頭辞か接尾辞を変えて、もう一度［出力する］を押してください | `Naming.NameTakenByDateTimeText` |
| M-20 | 保存先のフォルダまでの道に、ほかの場所を指すリパースポイント（シンボリックリンク・ジャンクション・マウントポイント）がある時。［変更］で選んだ時（保存先の下）と、［出力する］の時（書き出せなかった理由）。前は「書き出しを完了できませんでした」。#458 で文から OneDrive を外した（同期されるフォルダは警告つきで通す。下の「保存先」） | このフォルダには出力できません。ほかの場所につないだフォルダ（リンクやジャンクション）は使えません。ほかのフォルダを選んでください | `Naming.ReparsePointText` |
| M-20 | 保存先が、アプリとカメラ用のプログラムが使う記録や設定のフォルダの中の時。［変更］で選んだ時（保存先の下）と、［出力する］の時（書き出せなかった理由）。断るフォルダは今までと同じ 3 つ（カメラ用のプログラムの記録、アプリの結果の記録、アプリの設定）で、増やさない（#456 の Q2。所有者の承認 2026-12-15） | このフォルダには出力できません。アプリとカメラ用のプログラムが使う記録や設定のフォルダです。ほかのフォルダを選んでください | `Naming.OwnFolderText` |
| M-20 | ［書き出す］で、同じ 3 つのフォルダの中のファイルを選んだ時（知らせの行。何も書かない） | このフォルダには書き出せません。アプリとカメラ用のプログラムが使う記録や設定のフォルダです。ほかのフォルダを選んでください | `Naming.OwnFolderExportText` |

- M-19 の見本の下の文: 本体が日付+時間の時は出さない（名前が時計で進むため）。ファイルがあるかは、カードを変えた時・保存先を選んだ時・状態を読むたび（見本を作り直す時）に見る。名前に問題がある時・保存先が未選択の時・フォルダを見られない時は「無い」扱い。名前の問題の文（使えない文字など）がある時は、そちらを出す。
- M-20: #458 で、OneDrive などの PC の外へ同期されるフォルダは断らず、警告「保存先は PC の外へ同期されるフォルダです」を出して通す形にした。同期されるフォルダが実際にその警告に当たるかは確かめていない（※未検証）。［書き出す］で選んだ場所がリパースポイントの下の時は、今どおり「書き出しを完了できませんでした」（※要確認: この束では変えていない）。
- L-12 の文は注意の色（`CautionBrush`）で、読み上げは`Polite`。止める色にしないのは、出力は今の決まりのまま続けられるため。

##### 部品

- `WpdCaptureStage_RecheckReview`（読み上げのID `WpdRecheckReview`）: 札「もう一度確かめる」。結果の欄の［出力する］の下。出す時: 窓を閉じていない・閉じる途中でない・押下の最中でない、かつ「合成画像を確かめられませんでした」の理由（`ReviewProblem`）が出ている間（`ShowRecheckReview`）。押せる時: 出す時のうち、作り直した版を受け取っている最中でない時。押すと、手元のファイルから合成をもう一度確かめる。自動の確かめの数（`MaxReviewAttempts`）を数え直し、続く状態の読みでの確かめ直しは、最初の確かめの後と同じように続く。カメラ用プログラムへ押下は送らない。確かめが通った後の継ぎ目の読み（`seamView`）は、状態の読みの時と同じく、カメラ用プログラムの鍵の下で1回。答えを信じられない時は、今どおり止める。上の「合成の確かめ直し（M-4）」の「人が確かめ直すボタンは無い」は、この束で足した。
- `WpdCaptureStage_OutputDoneReason`: ［出力する］の下、［書き出す］の上。`MutedTextStyle`。出す時: ［出力する］が出ていて、採用済みで、この結果を［出力する］で保存先に出した後（`HasOutputDoneReason`）。
- `WpdCaptureStage_NamingSaveProblem`: 命名ルールのカードの、保存先の文の下。出す時: 最後の保存が失敗した間（`HasSaveProblem`）。次の保存が通ると消える。
- `WpdCaptureStage_SettingsCalibration`（読み上げのID `WpdCalibrationFromSettings`）: 札「校正」（結果の欄の［校正］と同じ札）。設定の欄の［撮影の準備に戻る］の上。出す時: 設定の欄が出ていて、カメラ用プログラムが校正を持つ時（`ShowCalibrationPageButton`。束縛先が無い時は出さない）。押せる時: 押下の最中でない、シェルが校正のページを出せる、設定の欄が画面を押さえていない時。押すと、校正を持つ「設置・校正」のページを開くだけ。何も送らない。校正を始めるのは、そのページで人が押す［校正をやり直す］。
- ［書き出す］の保存の窓: Windows の「上書きしますか」を出さない（`OverwritePrompt = false`。「はい」を押しても上書きしないため）。既にある名前を選んだ時は、上の L-11 の文。

##### 2台の道の撮影の画面がある時に隠す物

撮影の画面がある時（`IsWpdCaptureStageVisible`が真）だけ。ほかの道は今のまま。

| 要素 | する事 | 理由 |
| --- | --- | --- |
| `TitleBar_ProfileText` | 題の帯の文（「設置の条件は使っていません（ライブ表示のみ）」）を隠す | この道では文が合わない |
| `Menu_CameraSettings` | カメラのメニューの項目「カメラ設定を表示（read-only）」を隠す | 行き先の頁が模擬の表示（SIMULATED） |
| `SetupPage_Title` | 「設置・校正」のページの題を「設置・校正（模擬動作）」から「設置・校正」に替える | 模擬の部分を隠すため |
| `SetupPage_Simulated` | 同じページの模擬の部分（説明の1文「承認済みプロファイルの閾値を使い、…」・「表示シナリオ」とその選び・判定の箱）を隠す | 模擬の表示で、この道の判定ではない |

- 2台の道で判定の箱が出していた文（「設置の判定は、まだしていません」「自動補正は行いません」「位置合わせは、この画面ではまだ使えません」）も、箱ごと隠れる。

#### 映像の場所の待ちの文と、図面を入れ替えた時のすすめ（#453 の 3 つ目の束）

点検（#450）の残りのうち M-18（ライブを始めている間・止まっている間の文）と M-6 の案 A（図面を入れ替えた時のすすめ）。文はどれもカメラ用プログラムが作る（`capture.rows` の種類 `liveStarting`・`liveIdle`・`drawingSwap`、位置の行の後ろの文）。出る条件・秒の数え方・文の定数は`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「#453 の 3 つ目の束」に書く。画面の側は`src/m3/OperatorShell/ViewModels/WpdCaptureStageViewModel.cs`（`CaptureRows`・`LivePlaceholderText`・`LivePlaceholderAnnounceKey`）・`src/m3/OperatorShell/Controls/LiveRegion.cs`（`AnnounceKey`）・`MainWindow.xaml`（`WpdCaptureStage_LivePlaceholder`）。手引き（`docs/OPERATOR_GUIDE.md`）は、この節に合わせた。

状態（2026-12-12。作業木 wt-result-preview、実機なし）:

- 映像の場所の 2 つの文と、図面の入れ替えのすすめの 2 つの文（A-1・A-2）の表は所有者に見せ、書いたとおりに入れると決まった（2026-12-12）。作業木（枝`claude/issue-453-tier2-texts`）にだけあり、main には入っていない。
- 所有者の決定（2026-12-12）: 図面を入れ替えた時、アプリは自分では自動調整しない。すすめる文だけを出す。決まりは変えない。
- 組み立て: `dotnet build A0CameraStitcher.M3.slnx -c Release` → 警告0・エラー0（2026-12-12）。
- 窓なしの試験（`A0CameraStitcher.M3.OperatorShellTests.exe <入口>`）: `--wpd-live-wait-rows`（この束で足した。`tests/m3/OperatorShellTests/WpdCaptureStageContracts.LiveWaitRows.cs`）・`--wpd-second-bundle`・`--wpd-result-verify`・`--wpd-result-put-away`・`--wpd-result-live-hold`・`--wpd-agent-restart`・`--wpd-close-when-sends-ended`。どれも`PASS`・`hardwareOperations=0`（2026-12-12）。
- Foundation の試験 `A0CameraStitcher.M3.FoundationTests.exe`（引数なし）: `Foundation tests: 250/250 passed.`（2026-12-12）。
- 窓の試験 `--wpd-capture-screen`（2026-12-12、同じプログラムで 3 回）: 1 回目と 2 回目は赤（終了コード 1。どちらも拡大の吹き出しの窓の試験の「カーソルが来る前は何も出ていない」の 1 か所）、3 回目は終了コード 0・`hardwareOperations=0`。吹き出しを出すのはマウスの移動だけで、この束はそこに触れていないが、赤の原因は突き止めていない（※未検証。#304）。
- カメラ用プログラムの側（C++）の試験の結果は`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「#453 の 3 つ目の束」の状態に書く。
- 読み: 承認、HIGH 0件（2026-12-12）。MEDIUM・LOW は #304。
- 画面で人が見て確かめる事と、実機: ※未検証。

画面の仕様:

- 映像の場所（`LivePlaceholderText`）: 「つないだ映像」の表示で、映像の絵が無い時だけ文を出す。「カメラごと」の表示と、絵がある時は出さない。
  - 撮影の状態がライブ停止中・撮影中・合成中の間は、今までどおり進みの行（無ければ今ある状態の文。上の「撮影の間、映像の場所に進みの行を出す（M-18）」）。
  - それ以外の状態の時は、いつでも、今持っている状態の`capture.rows`の最初の`liveStarting`か`liveIdle`の行の文をそのまま出す。無ければ何も出さない。撮影が終わった後（撮影の状態が`ended`のまま）でも、行が来れば出す。行を出すかどうかを決めるのはカメラ用プログラムだけで、画面は条件を組み合わせない。前の読みの行は残さない。
- 準備の欄の撮影の行の一覧（`CaptureRows`）: つないだ映像の表示の時だけ、`liveStarting`と`liveIdle`の行を除く（映像の場所と同じ文を2度出さないため）。カメラごとの表示の時は、映像の場所にその文を出さないので、この2つの行も一覧に残す（#456 の Q12）。表示を替えると一覧を作り直す。`drawingSwap`の行を含め、ほかの行はカメラ用プログラムの順のまま出す。一覧は今持っている状態から作り、状態が替わるたびに作り直す。
- 読み上げ: 映像の場所の文は今までどおり`Polite`の読み上げの対象（`LiveRegion.Announce`）。この束で`LiveRegion`に`AnnounceKey`を足し、映像の場所の部品に`LivePlaceholderAnnounceKey`を結んだ。
  - `LivePlaceholderAnnounceKey`は、待ちの行を出している間はその行の種類（`liveStarting`か`liveIdle`）、ほかの時は文そのもの。そのため、秒だけが変わる間は読み上げ直さず、種類が変わった時と、進みの文が変わった時（今までどおり）に読み上げる。
  - `AnnounceKey`を付けた部品は、値が前の判断から変わった時だけ知らせる。付けない部品は今までどおり文が変わるたびに知らせる。文が空になった時は前の鍵を消すので、空を挟んで同じ種類が戻った時はもう一度読み上げる。
  - 読み上げソフトで、この読み上げ方が期待どおりに聞こえるかは※要確認。
- 画面は文も秒も持たない。3つの文の定数も、秒の数え方も画面の側には無い（`--wpd-live-wait-rows`がソースを見て確かめる）。カメラ用プログラムへ送る押下は増えない。自動で押す入口は足さない。
- `drawingSwap`の行と、位置の行の後ろの文（A-1）は、すすめるだけ。画面もカメラ用プログラムも、それで推定を頼まず、位置を動かさない。［自動調整］は人が押す。
- ［自動調整］が断られる間（ライブが動いていない・条件に`registration.live`が無い・推定を頼めない時など）は、カメラ用プログラムが`drawingSwap`の行を出さない（所有者の答え、2026-12-12）。判断は［自動調整］の押下と同じ（`state.presses`の`AutoAdjust`の行）。画面は何も足さない。
- 撮影の間の秒（設計の表の「{進みの文}（{n} 秒）」）は入っていない。

| 件 | 出る時と場所 | 文 |
| --- | --- | --- |
| M-18 | ライブを始めている間（どれかのカメラが`starting`）。映像の場所 | ライブを始めています（{経過}）。{経過}は「12 秒」「1 分 5 秒」の形で、カメラ用プログラムが数える |
| M-18 | 2台とも止まっていて、撮影が無いか、結果を［撮り直す］で片付けた後で、［ライブを始める］が押せる時。映像の場所 | ライブは止まっています。［ライブを始める］で始まります |
| M-6 A-2 | 両台撮影の結果を［撮り直す］で片付けた後、［自動調整］・手で動かす・次の撮影・条件の変化のどれも無い間（手で直した位置の時は出ない）。準備の欄の撮影の行 | 図面を入れ替えた時は、手を離してから［自動調整］を押し、それから撮影してください |
| M-6 A-1 | 位置の行の後ろ（今までと同じ時。条件に`registration.live`がある時）。前は「。紙を替えた時は「自動調整」を押してください」 | 。図面を入れ替えた時は［自動調整］を押してください |

- ※要確認: 2つ目の行（`liveIdle`）は、結果を［撮り直す］で片付けた後にも出るよう、出る時を広げた（設計では撮影が一度も無い時だけ）。

#### つないだ映像の重なりの範囲（#454）

つないだライブ映像の上に、左右のカメラの両方が写っている範囲を色で出す。範囲の形はカメラ用プログラムが作り、任意の読み `compositeOverlap` で渡す。取り決め（欄・約束・断り・上限）とカメラ用プログラムの側は`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「#454 つないだ映像の重なりの範囲」に書く。手引きは`docs/OPERATOR_GUIDE.md`の「ライブの開始と停止、表示の切り替え」。

状態（2026-12-12。作業木 wt-result-preview、枝`claude/issue-454-live-overlap-band`、実機なし）: 書いて、組み立てと当たる試験は通った（下の記録）。main には入っていない。画面で人が見て確かめる事と、実機: ※未検証。

記録（2026-12-12、カメラなし）: `dotnet build A0CameraStitcher.M3.slnx -c Release` は警告 0・エラー 0。`A0CameraStitcher.M3.OperatorShellTests.exe --wpd-overlap-band` は `PASS`（`hardwareOperations=0`）。同じ画面の `--wpd-right-column`・`--wpd-agent-restart`・`--wpd-agent-lifecycle`・`--wpd-live-wait-rows` も `PASS`。Foundation の試験は `260/260 passed`。窓ごしの試験 `--wpd-capture-screen`（中に `OverlapBandWindowAsync`）は `PASS`（`hardwareOperations=0`）。1 回目は、帯がクリックを取らない事の確かめが `VisualTreeHelper.HitTest`（クリックを取らない印を見ない）を使っていて赤になり、マウスと同じ当たり方の `InputHitTest` に直して通った。カメラ用プログラムの側の記録は `docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md` の「#454 つないだ映像の重なりの範囲」。

所有者の言葉（2026-12-12、原文のまま）:

- 「画面上でどこからどこまでが重なっているのか色でわかりやすくしたいんだけどできる？（オンオフは勿論できるように）」
- 「ライブだけでok　まずはプランモードでプランからお願いします」

決めた事（計画は所有者が承認、2026-12-12）: 出すのはつないだライブ映像だけ。メニューでオン・オフでき、初めはオフ。出力する画像には入れない。画面の文（下の表）は所有者に見せて決まった。字を変えない。

画面の仕様:

- メニュー「表示」の「継ぎ目の線」の下に、印を付けられる項目「重なりの範囲」を置く。初めはオフ。選びはメモリにだけ持ち、起動のたびにオフに戻る。ファイル・レジストリ・環境変数・コマンドラインからは入れられない。
- オンの間、つないだライブ映像の上に、両方のカメラが写っている帯を水色の半透明で塗り、帯の左右の端に細い線を引く。帯は行ごとの形のまま塗り、長方形に丸めない。映像の上に文字は重ねず、帯の幅などの数も出さない。
- 色: 水色の半透明。色の定数は`Themes/Tokens.xaml`に置く。不透明度は25%ほどから始め、実機で見て変える（※仮定）。
- 重なる順: 映像 → 帯 → 継ぎ目の線（紫）→ AF枠（#459からは帯と継ぎ目の線の間にマス目が入る。下の「ライブの映像のマス目（#459）」）。帯は絵の上の別の層にし、クリックを取らない（`IsHitTestVisible=False`）。絵の大きさ・位置・変換は変えない。つないだ映像のクリックで送る`MoveAfAreaJoined`の`x`・`y`・`frameWidth`・`frameHeight`が、帯のオン・オフで同じ事を、カメラ無しの試験で確かめる（`A0CameraStitcher.M3.OperatorShellTests.exe --wpd-overlap-band`）。
- 出すのはつないだライブ映像だけ。カメラごとの表示・撮影の後の結果の画面・出力するJPEG・拡大の吹き出し・撮影結果の［詳細確認（継ぎ目・原寸）］の窓には出さない。
- 塗りは保存・書き出し・クリップボード・記録・技術情報の文・ログに入れない。帯の行の値を画面に数字で出さない。帯は塗る以外に使わない（AFの点の置き換え・位置の推定・撮影の判断に使わない）。
- 画面は受け取った範囲を塗るだけで、範囲を計算しない。合成の絵・位置・出力・撮影の流れは変わらず、カメラ用プログラムへ送る押下も増えない。
- 読むのは、メニューがオンで、つないだ映像の表示中・ライブ中・絵が画面にある間だけ。状態の読み1回につき1回。
- 塗るのは、答えの`placementSerial`・`width`・`height`・`seamColumn`が、画面に出している絵と全部同じ時だけ。1つでも違えば塗らない。
- `UnsupportedOperation`以外の断り（`CompositeFrameUnavailable`・`CompositeFrameTooLarge`など）は、塗りを消すだけ。メニューの印はそのまま。失敗の回数に数えず、カメラ用プログラムへの信頼も落とさない。
- `UnsupportedOperation`を一度受けたら、そのカメラ用プログラムには二度と聞かず、項目を押せなくする（下の4つ目の理由）。カメラ用プログラムを起動し直すと、覚えを消してもう一度聞く。
- 上の「設置ガイドオーバーレイと傾き読み値」の重複帯（rig profile由来の帯と幅px。模擬の画面の物）とは別の物。

押せない時の理由（項目のツールチップと読み上げの補足（HelpText）に同じ文。「継ぎ目の線」と同じ出し方）:

| 押せない時 | 文 |
| --- | --- |
| 「カメラごと」の表示の間 | つないだ映像を表示している時だけ、重なりの範囲を出せます |
| ライブが止まっている間 | ライブが止まっているので、重なりの範囲は出せません |
| つないだ映像がまだ届いていない間 | つないだ映像がまだ出ていないので、重なりの範囲は出せません |
| カメラ用プログラムがこの読みを持たない（`UnsupportedOperation`を受けた） | このカメラ用プログラムでは、重なりの範囲は出せません |

- 2つ以上に当たる時は、表の上の文から先に出す（つないだ映像を表示していない → ライブが止まっている → 絵がまだ無い → カメラ用プログラムがこの読みを持たない）。

読み上げの名前:

| 部品 | 名前 |
| --- | --- |
| メニューの項目 | 表示 重なりの範囲表示切替 |
| 塗り | 重なりの範囲（両方のカメラが写っている所） |

- これ以外の新しい画面の文は作らない。

#### ライブの映像のマス目（#459）

撮影用アプリの2台の道（`--hardware-dual-wpd`）で、ライブの映像の上に、映像を等分する格子の線（マス目）を出す。図面がまっすぐ置けているかを目で確かめるための目安。手引きは`docs/OPERATOR_GUIDE.md`の「ライブの開始と停止、表示の切り替え」。

状態: 実装済み（カメラなしの試験は通過、2026-12-16）。実機では未確認。カメラなしの試験は `A0CameraStitcher.M3.OperatorShellTests.exe --wpd-live-grid`（画面）と `A0CameraStitcher.M3.FoundationTests.exe --wpd-display-preferences`（設定の保存）。実装の場所: 線を引く部品 `src/m3/OperatorShell/Controls/GridLinesOverlay.cs`（模擬の画面の方眼グリッドと同じ部品に、画面の上の太さ・対角線・映像の範囲だけに引く指定を足した）、スイッチと設定 `src/m3/OperatorShell/ViewModels/LiveGridViewModel.cs`、覚えるファイル `src/m3/Foundation/Transactions/WpdDisplayPreferencesStore.cs`、画面 `src/m3/OperatorShell/MainWindow.xaml`、Gキー `src/m3/OperatorShell/MainWindow.xaml.cs`。実機で線の見え方・色・初めの本数が図面の上で使えるかは※要確認。

所有者の言葉（原文のまま）:

- 「こんな感じで画面にマス目を出してまっすぐ置けてるかな　みたいな確認ができる使用にできる？」
- 「こっちが設定画面。　簡単に表示非表示ができるようにしてほしい。プランモードで検討し、Issueを立ててから作業したい」

決めた事（計画は所有者が承認）: 出すのはライブの映像だけ。表示・非表示は3通りの入口で同じスイッチを切り替える。本数・太さ・色・対角線と表示のオン・オフを覚え、次の起動でも同じにする。出力するJPEGには入れない。マス目は目安で、撮影・出力・判定には使わない。

画面の仕様:

- 出す場所: ライブの映像。つないだ映像と、カメラごとの映像の両方。カメラごとの表示では、各カメラの映像をそれぞれ等分する（※仮定: 「映像を等分する」を各カメラの映像に当てた読み）。撮影の後の結果の画面・出力するJPEG・撮影結果の［詳細確認（継ぎ目・原寸）］の窓には出さない。
- 線: 映像を等分する横の線と縦の線。N本の線でN+1等分する（初めの値の横7本・縦11本なら、横に8段・縦に12列）。対角線（映像の四隅を結ぶ2本）は「対角線を表示」がオンの時だけ引く。
- 線の太さは画面の上の太さで決め、映像の拡大・縮小では変わらない。
- 重なる順: 映像 → 重なりの範囲（#454）→ マス目 → 継ぎ目の線 → AF枠。マス目は絵の上の別の層にし、クリックを取らない。映像のクリック（AF枠の移動）は、マス目のオン・オフで変わらない。絵の大きさ・位置・変換も変えない。
- 拡大の吹き出し（下の「ライブの映像の拡大の吹き出し」）にはマス目を入れない。
- 映像の上に文字や数は重ねない。
- 絵がまだ無い間（ライブを止めている・映像の到着を待っている）: 3つの入口は撮影の画面で押せて、オン・オフは切り替わる（覚える値も変わる）。線は映像がある時だけ映像の上に出し、映像が無い間は何も描かない。映像が来ると、その時のオン・オフどおりに出る。

表示・非表示の入口（3通りとも同じスイッチ。どれで切り替えても、ほかの2つの見た目もそろう）:

| 入口 | 置き場所と動き |
| --- | --- |
| ［マス目］のボタン | 映像の上、「つないだ映像／カメラごと」の切り替えと同じ段の右寄せ（隣に［設定］）。押すたびにオンとオフが入れ替わる。オンの間は枠が強調色 |
| キーボードのG | 撮影の画面が出ている間だけ効く。修飾キー（Ctrl・Shift・Alt）なしの時だけ。押しっぱなしでも1回だけ切り替わる（キーの繰り返しは取らない）。文字の入力中（命名ルールの接頭辞・接尾辞の欄、マス目の設定の数の欄など）は効かない |
| メニュー「表示」の「マス目」 | 印を付けられる項目。印の有無がオン・オフ。メニュー「表示」は撮影の画面が出ている間だけ出る |

設定:

- 入口は2つ: ［マス目］のボタンの隣の［設定］と、メニュー「表示」の「マス目の設定…」。
- ［設定］は押すと開き、もう一度押すと閉じる（開いている間は枠が強調色）。
- メニュー「表示」の「マス目の設定…」は、撮影の準備の画面が出ている間だけ押せる（撮影の後の結果の画面が出ている間は押せない）。メニューが閉じてから設定の窓を開く。
- 設定の窓は［設定］のボタンの下に開く小さい窓（吹き出し）。題は「マス目の設定」。
- 窓の外をクリックすると閉じる。閉じるボタンは無い。開いているかどうかは覚えない。
- 変えるとすぐ線が変わる（窓を閉じなくても変わる）。
- 数（横の線の数・縦の線の数・線の太さ）は入力欄に打つ。打つたびに値になる。範囲の外の数は範囲の中へ丸め（例: 0は1、100は99）、欄にも丸めた数を出す。
- 数でない文字を打った時は値を変えない（欄の見え方は※要確認）。
- 対角線はチェックボックス、線の色は一覧から選ぶ。

| 項目 | 範囲 | 初めの値 |
| --- | --- | --- |
| 横の線の数 | 1〜99 | 7 |
| 縦の線の数 | 1〜99 | 11 |
| 線の太さ | 1〜10 | 1 |
| 対角線を表示 | オン・オフ | オフ |
| 線の色 | 白・黒・赤・水色・黄緑 | 黄緑 |

- ［初めの値に戻す］: 横の線の数・縦の線の数・線の太さ・対角線・線の色を、上の表の初めの値に戻す。表示のオン・オフは変えない（出ているマス目は出たまま、消えているマス目は消えたまま）。どれかの値が変わった時だけ、戻した後に1回書く。

覚える物:

- 表示のオン・オフ・横の線の数・縦の線の数・線の太さ・対角線・線の色を覚え、次の起動でも同じにする。初めての時は非表示で、上の表の初めの値。
- 値が変わるたびに書く（窓を閉じるのを待たない）。設定の窓が開いているかどうかは覚えない。
- 置き場所は、出力の名前付けの設定と同じアプリ自身のフォルダ（下の「命名ルールのカードと［出力する］での書き出し（#443）」の「覚えておく物」と同じ `operator-wpd-preferences`）。ファイルの名前は `display-preferences.json`、schema は `a0.operator-wpd.display-preferences.v1`。
- 中身はschemaと、`gridShown`・`horizontalLines`・`verticalLines`・`thickness`・`diagonals`・`color`（`white`・`black`・`red`・`lightBlue`・`yellowGreen`）の7つの名前だけ。名前の過不足・重なり・型の違い・範囲の外の数・4 KiBを超える大きさのどれかがあると、ファイル全体を読めない物として扱う。
- 読めない・壊れている・範囲の外の値がある時は、初めの値で動く（非表示で始まる）。
- 書く時は別の名前で書いてから1回で置き換える。書けなかった時は前のファイルがそのまま残る。
- 書くのはWPF（C#）の側。カメラ用プログラム（Agent）の記録の根 `operator-wpd` の下には置かない。
- 書けなかった時は、画面に何も出さない。マス目はそのまま使える。次の起動では、前に書けた値か（一度も書けていなければ）初めの値になる。

マス目は目安:

- 撮影・出力・判定（継ぎ目の確かめ・撮影してよいかの判断・位置の推定）には使わない。出ていても、どの操作も止まらない。
- 画面だけの物。カメラ用プログラムには何も送らず、取り決め（v3）の押下と読みは増えない。合成の絵・位置・撮影・出力は変わらない。
- 線は保存・書き出し・クリップボード・記録・ログに入れない。
- 上の「設置ガイドオーバーレイと傾き読み値」の方眼グリッド（模擬の画面の物。列×行1〜24・プリセット）とは別の物で、そちらは今のまま（線を引く部品 `GridLinesOverlay` は同じ物を使う。マス目のための指定が無い時の描き方は変えていない）。

新しい画面の文（字を変えない）:

| 部品 | 文 |
| --- | --- |
| ボタン | マス目 |
| ボタン | 設定 |
| メニュー「表示」の項目 | マス目 |
| メニュー「表示」の項目 | マス目の設定… |
| 設定の窓の題 | マス目の設定 |
| 設定の項目 | 横の線の数 |
| 設定の項目 | 縦の線の数 |
| 設定の項目 | 線の太さ |
| 設定の項目 | 対角線を表示 |
| 設定の項目 | 線の色 |
| 数の欄の横の範囲 | (1〜99)・(1〜10) |
| 線の色の選び | 白・黒・赤・水色・黄緑 |
| 設定のボタン | 初めの値に戻す |

ツールチップ（字を変えない）:

| 部品 | ツールチップ |
| --- | --- |
| ［マス目］のボタン・メニュー「表示」の「マス目」 | マス目を出す・消す（G キー） |
| ［設定］のボタン・メニュー「表示」の「マス目の設定…」 | マス目の設定を開く |

読み上げの名前（字を変えない）:

| 部品 | 読み上げの名前 |
| --- | --- |
| ［マス目］のボタン | マス目の表示切替 |
| ［設定］のボタン | マス目の設定を開く |
| メニュー「表示」の「マス目」 | 表示 マス目の表示切替 |
| メニュー「表示」の「マス目の設定…」 | 表示 マス目の設定を開く |
| 映像の上の線（つないだ映像・カメラごとの映像） | マス目（まっすぐ置けているかの目安） |
| 横の線の数の欄 | 横の線の数 1から99 |
| 縦の線の数の欄 | 縦の線の数 1から99 |
| 線の太さの欄 | 線の太さ 1から10 |
| 対角線のチェックボックス | 対角線を表示 |
| 線の色の一覧 | 線の色 |
| ［初めの値に戻す］ | 初めの値に戻す |

#### カメラごとの AF のボタン（#455）

撮影用アプリの2台の道（`--hardware-dual-wpd`）の撮影準備の画面で、片方のカメラだけAFするボタンを、右カラムの「位置合わせ」のカードの矢印の十字の真ん中に置く。決まりは`AGENTS.md`のADR-0050の項の(f)の#455の文と、ADR-0050の「所有者の要件と決定」の22。取り決め（押下・欄・符号）は変えない（`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「フォーカスを組み込んだ Agent と、組み込んでいない Agent」の後の段落）。手引きは`docs/OPERATOR_GUIDE.md`の「ピント合わせ（Ctrl+F の AF と、拡大の吹き出し）」。

状態（2026-12-12。作業木 wt-result-preview、枝`claude/issue-454-live-overlap-band`、実機なし）: 書いて、組み立てと当たる試験は通った（下の記録）。main には入っていない。画面で人が見て確かめる事と、実機: ※未検証。

記録（2026-12-12、カメラなし）: `dotnet build A0CameraStitcher.M3.slnx -c Release` は警告 0・エラー 0。`A0CameraStitcher.M3.OperatorShellTests.exe --wpd-af-buttons` は `PASS`（`hardwareOperations=0`）、十字の並びを見る `--wpd-right-column` も `PASS`。カメラ用プログラムは変えていない。窓ごしの試験 `--wpd-capture-screen`（中に `AfButtonsWindowAsync`）は `PASS`。「左AF」「右AF」の字がボタンの幅に収まって見える事は、人が見て確かめる（※未検証）。

所有者の言葉（2026-12-12、原文のまま）:

- 「AFのボタン消えてね？　あれはそれぞれでやりたいケースがあるから、残しといて良かったんだけども」
- 「矢印の真ん中が空いてるからそこに入れてもいいよ」

経緯: #444（2026-12-10）でCtrl+F（2台ともAF）を入れた時に、2台の道の右の「フォーカス」（カメラの選び・［AF］・［近くへ］・［遠くへ］）を出さない形にした（下の「フォーカス操作」）。Ctrl+Fは2台まとめてなので、片方だけAFする入口が無くなっていた。

決めた事（2026-12-12）: 置き方の3つの案を見せ、所有者は「真ん中に左右 2 つ」を選んだ。`AGENTS.md`のADR-0050の項の(f)に足す1文に「はい」と答えた。

画面の仕様:

| 項目 | 決めた形 |
| --- | --- |
| 置き場所 | 「位置合わせ」のカードの矢印の十字の真ん中のマス。［左AF］［右AF］を横に並べる。真ん中の列が広がる分、↑ と ↓ も同じ幅に広げる（並びは上の「撮影の画面の位置合わせの置き場所（#452）」の#455の図） |
| ボタンの文 | 左AF、右AF |
| 押した時 | そのカメラだけ1回AFする。場所はその本体のAF枠の位置。左は状態の1台目（CAM-A）、右は2台目（CAM-B） |
| 送る押下 | 今あるAFの押下（カメラを名指しした`AutoFocus`）を1回だけ。答えが来なくても送り直さない |
| 押せる判定と文 | カメラ用プログラムが作る。判定は今あるAFの押下と同じ（`focus`の`AutoFocus`の欄）。画面は押下を渡して文を出すだけ |
| マウスを置いた時の文と読み上げの名前 | 左のカメラ（CAM-A）だけ AF／右のカメラ（CAM-B）だけ AF |
| 押せない時 | マウスを置くと、カメラ用プログラムの理由の文が出る（例: 本体・レンズのAF/MスイッチをAF側にしてください、前の操作が終わるまで待ってください、映像を待っています）。カメラ用プログラムの行は許すのに画面が押させない時（前の押しの答えを待っている・Ctrl+F の待ち・校正の押しの最中・撮影の途中）は、画面が持つ文「前の操作が終わるまで待ってください」「撮影中です」を出す（#456 の Q7。［両方AF］は、片方の行だけが断る時はこの画面の文、両方の行が断る時はその 2 つの理由） |
| 読み上げのID（AutomationId） | `WpdAfLeft`、`WpdAfRight` |
| キーボードの順 | 十字の中は ↺ ↑ ↻ ← 左AF 右AF → ↓ |
| 結果の文 | 今のAFと同じ。カメラ用プログラムの文を「CAM-A: …」「CAM-B: …」の形で、同じカードの下のまとまり（`FocusLines`）に出す |

- Ctrl+Fが2台目を待っている間（下の「フォーカス操作」の1秒の窓）に［左AF］［右AF］を押した時は、今の決まりのまま、その押下でCtrl+Fの待ちが終わる（2台目はCtrl+Fからは送らない）。押したボタンのAFは1回だけ送る。
- 押下の名前・欄・断りの符号・カメラ用プログラム（C++）は変えない。新しい画面の文は、ボタンの文2つと、マウスを置いた時の文2つだけ。
- 担当（AI）は、実機に対して［左AF］［右AF］を、画面の自動操作・合成した窓メッセージ・スクリプトで押さない。押すのは人だけ。カメラ無しの試験だけが合成した入力を送る。

#456（2026-12-12）の追加: ［両方AF］と、AFのボタンの出し方。

所有者の言葉（2026-12-12、原文のまま）:

- 「右左AFのボタンあるけど　両方のafボタンないのキモくない？」
- 「右左の真ん中に置くのじゃだめなの？」

決まりは`AGENTS.md`のADR-0050の項の(f)の#456の文。

| 項目 | 決めた形 |
| --- | --- |
| 置き場所 | ［左AF］と［右AF］の間（十字の真ん中のマスの3つのうちの真ん中）。幅64、高さ34。左右は今までどおり48 |
| ボタンの文 | 両方AF |
| 押した時 | Ctrl+Fを1回押したのと同じ。同じ命令（`WpdCaptureStageViewModel.FocusAtFramesCommand`）を、同じ道で渡す。左のカメラに1回、右のカメラに1回。2台目の渡し方の決まり（1台目の後の最初の状態の読みで、1秒以内で、条件が成り立ったまま）もCtrl+Fと同じ。ボタン専用の送り方・検査は持たない |
| 押せる判定 | Ctrl+Fが効く時と同じ（命令が同じ）。押せるのはカメラ用プログラムの行がAFを許し、画面の条件（撮影の準備の画面・撮影中でない・ほかの押下の途中でない など）が揃っている時 |
| 出す条件 | 左右どちらの側にもカメラの行がある時だけ出す。どちらかが無い時は隠す（`Visibility.Hidden`。場所は空いたままで、ほかのボタンは動かない）。`AfBothVisibility` |
| マウスを置いた時の文と読み上げの名前 | 今ある案内の文「Ctrl+F: 枠（□）の位置で 2 台とも AF」（`FocusGuideText`）。新しい文は作らない |
| 押せない時の文 | 左右の両方の行がAFを許さない時だけ、［左AF］と［右AF］のマウスを置いた時の文（カメラ用プログラムの理由）を改行でつないで、マウスを置いた時の文と読み上げの補足に出す（同じ文は1つにする）。片方だけ許す時は案内の文のまま。新しい文は作らない |
| 読み上げのID（AutomationId） | `WpdAfBoth` |
| キーボードの順 | 十字の中は ↺ ↑ ↻ ← 左AF 両方AF 右AF → ↓ |

- 押すのは人だけ。Ctrl+Fと同じく、担当（AI）は実機に対して［両方AF］を、画面の自動操作・合成した窓メッセージ・スクリプトで押さない。カメラ無しの試験だけが合成した入力を送る。
- Ctrl+Fが2台目を待っている間は、命令が同じなので［両方AF］も押せない（Ctrl+Fを重ねて押せないのと同じ）。
- 押下の名前・欄・断りの符号・カメラ用プログラム（C++）は変えない。新しい画面の文は、ボタンの文1つだけ。

AFのボタンの出し方（Q6）: ［左AF］［右AF］は、その側にカメラの行が無い時（最初の状態を読む前、AFの行が無い状態、右はカメラの行が1つだけの状態）は隠す。`AfLeftVisibility`、`AfRightVisibility`。隠すだけで、場所は空いたままにするので、十字のほかのボタンは動かない。

保存と作り直し（Q1）: 結果の画面の作り直しの間は、メニューと結果の画面の［このPCのフォルダへ保存］（シェルの`CanExport`）も押せない。段の［書き出す］と［出力する］は、前から押せない。

置き場所の変更（#456）: 十字の幅が広がる（真ん中の列が104から172になる）ため、［自動の位置に戻す］は十字の右から十字の下の行に移す。カードの幅（右の欄372）に、十字と［自動の位置に戻す］が横に並ばなくなるため。出る条件・文・命令は変えない。

変えない物:

- Ctrl+F（2台ともAF）と、その案内の文「Ctrl+F: 枠（□）の位置で 2 台とも AF」。
- 映像のクリックでのAF枠の移動（#426、#442）と、ダブルクリックでAFしない事（#444）。
- 拡大の吹き出し。
- ［近くへ］［遠くへ］は戻さない。2台の道には今も入口が無い。
- 位置の矢印6つの押下・押せる判定・文・読み上げのID。
- 結果の画面の手直しの十字（「撮影結果の位置の手直しと、保存した2枚からの作り直し（#445）」）。真ん中は空きのまま（※仮定。#455で決めたのは準備の画面の十字だけ）。

#### 片台撮影（ADR-0050の決定3の追記、#351）

決まりはADR-0050の決定3の追記と「所有者の要件と決定」の14、`AGENTS.md`のADR-0050の項の(a)。

- 置き場所: 「カメラごと」の表示の各カメラの欄に、そのカメラのボタンを1つ置く（読み上げのIDは `WpdCaptureOne`）。ボタンの文はカメラ用プログラムの `oneCameraCapture` の答えの文をそのまま出す（今は「CAM-A だけ撮影・保存」「CAM-B だけ撮影・保存」）。並びはカメラ用プログラムが答えた登録の順。答えに無いカメラの欄と、片台撮影を持たないカメラ用プログラムでは出さない。
- 押せる時: そのカメラのライブが動いていて、ライブを始めた時に見つかったカメラのライブが全部動いている時だけ。2台が見つかった時は、今までどおり両方のライブが動いている時だけ（#460。1台だけ見つかった時は下の「カメラが1台だけの時」）。押せるかどうかと押せない理由は、カメラ用プログラムがカメラごとに答える（`capture.allowed` と `capture.reason`）。理由はツールチップと読み上げの補足（HelpText）に出す。画面が足すのは、状態の読み直し中・押下の送信中・撮影中・校正の流れの間・操作を受けない画面の時に押させない事だけ。
- 決まりの文では押せる条件は［撮影］と同じ。今の実装は、「カメラごと」の表示の時だけ押せる事と、つないだ映像が今の位置で描けるのを待たない事が［撮影］と違う（実装の事実。※要確認、ADR-0050の「所有者の要件と決定」の14の末尾）。
- 押すと、そのカメラの `CaptureOne` を1回だけ送る。答えが来なくても送り直さない。シャッターは選んだカメラにだけ1回送り、もう1台には送らない。
- 結果: 原画像1枚だけの結果（`originalsOnly`）で、撮った1枚を出す。行は「（カメラの位置の言葉）だけを撮影して、原画像を保存しました」と「合成なし　1 台だけ撮ったので、つないだ画像は作っていません」（#458 で「この 1 枚は出力できません」を外した）。選べるのは［撮り直す］だけで、［出力する］・校正・継ぎ目の確かめ・写真から測る傾きは出さない。撮った1枚は、結果の欄の［元の画像を出力する］で保存先へ出せる（下の「合成の無い結果の元の画像の出力（#458）」）。
- 撮る前の確かめ（#458）: 撮らない側の本体も、撮る前に読むだけの確かめ（preflight）を開き、読み、閉じる（#426の借りる撮影では、開いているライブの接続で読み、返す）。撮影の設定は撮る側だけ読み、左右の決まりは当てず、承認の記録も読まない（`completion.settings` は空、承認の警告の行も足さない）。撮らない側の本体の状態だけ（`StillOneCameraOtherMayStay`: 準備中・ピント・ライブビュー・画質・サイズ・記録先）では止めず、その理由の行も出さない。撮らない側の知らせ（写真やカードの記録を含む）・接続の終了を確かめられない時・登録の変化・撮る側の断りは今までどおり止める。撮れなかった時と、撮れたか確かめられなかった時は、画像を出さずに理由の行だけを出す。文はカメラ用プログラムの `capture_stage_text.hpp` の `DescribeOneCameraResult` が作り、WPFは作り直さない（ADR-0050決定2）。
- 実装の状態: 撮影用アプリに組み込んだ。実機ではまだ確かめていない（※要確認）。

#### カメラが1台だけの時（#460）

所有者の決定（2026-12-16、#460）。登録は2台のまま、ライブを始めた時に1台だけ見つかった時は、その1台でライブ・AF・片台撮影・元の画像の出力をする。変えるのはカメラ用プログラムだけで、画面（WPF）とC#の読み手は変えない。取り決めの正は `docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md` の「#460 カメラが 1 台だけの時」。カメラ用プログラムの変更は書いている途中で、画面と実機は※未検証。

- 見つからなかったカメラは、カメラ用プログラムが `stopped`（失敗の文なし）と答える。画面は今どおり、そのカメラの欄を「停止」と出す（※要確認）。`oneCameraCapture` の答えにそのカメラが無いので、片台撮影のボタンも出ない（上の「答えに無いカメラの欄…では出さない」のまま）。
- 1台である事と押せない理由の文は、カメラ用プログラムが作り、画面はそのまま出す。準備の画面の撮影の状態の行（行の種類 `cameraMissing`）、つないだ映像の帯の行、見つからなかったカメラの水準器の行と AF の理由、［撮影］［自動調整］位置の矢印［自動の位置に戻す］の理由。文の字は取り決めの文書の表のとおり。
- つないだ映像は作らない。表示は自動で切り替えない。人が「カメラごと」に切り替える。
- Ctrl+F と［両方AF］は、今どおり左・右の順に AF の押下を渡す仕組みのまま。見つからなかったカメラの押下はカメラ用プログラムが断る（画面が押せない側を送らずに済ませるかは※要確認）。
- 2台に戻すのは、人が［ライブを止める］と［ライブを始める］を押した時だけ。自動ではつなぎ直さない。
- `DualCamera` のmodeのまま。接続台数でmodeを変えず、`SingleCamera` へ降格しない（下の「常時禁止」の項は変えない）。

#### 合成の無い結果の元の画像の出力（#458）

所有者の決定（2026-12-16、#458）。合成の無い結果（`originalsOnly`。1台だけの撮影、つないだ画像を作れなかった2台の撮影など。撮影の目的は問わない）で、保存した元の画像を命名ルールのカードの保存先へ出す。

- 出すかどうか、ボタンの名前と下の文は、カメラ用プログラムが決めて作る（`wpd_camera_agent_v3_result_originals.hpp` の `ResultOriginalsOf` と `result_originals_text`）。名前は「元の画像を出力する」、下の文は「撮ったままの元の画像を出力します。つないだ画像ではありません」。画面は答えをそのまま出し、作り直さない。
- 画面は答え（`resultOriginals`）を、画面の結果と同じ run で、各画像のカメラ・長さ・SHA-256 が結果の画像と一致する時だけ使う（`ResultOriginalsMatch`）。一致しない時は、1つの結果につき3回まで読み直す。答えを持たないカメラ用プログラム（`UnsupportedOperation`）には、同じつながりの間は聞き直さない。
- 置き場所: 結果の欄の［書き出す］の下（`WpdCaptureStage_ResultOriginals`、読み上げのID `WpdOutputOriginals`）。答えが無い時は何も出さない。
- 押せる時: 合成の［出力する］と同じ条件（撮影中・作り直し中・押下の最中でない）で、まだ出していない時。出した後は押せず、「元の画像は出力済みです」を出す。
- 名前: 命名ルールの名前の拡張子の前に `_` とカメラの名前の最後の文字を足す（`A0_0001_A.jpg`、`A0_0001_B.jpg`）。書く前に全部の名前を見て、1つでも使えない・既にある時は何も書かない。既にあるファイルは置き換えない。書いた物は読み直して確かめる（合成の出力と同じ `PublishVerifiedIntoFolderAsync`）。連番は1回の押下で1つ進める。
- 文（画面が作るのは2つだけ。`WpdCaptureStageViewModel.ResultOriginals.cs`）: 書けなかった時は「元の画像を書き出せませんでした。」の後に、合成の出力と同じ理由の文（`FailureText`）。書けた時は「出力しました: {名前}、{名前}」。1枚だけ書けた時は、その後の行に書けなかった理由。
- 記録: 出した事は画面が覚えるだけで、記録のファイルは書かない。結果を片付けると忘れる。技術情報に出すのは止まった段（`folder`・`images`・`names`・`verify`・`write`）だけで、道・run・digest は出さない。
- 実装の状態: 枝に入った。ビルドと試験は未実行、画面と実機でも確かめていない（※未検証）。

### ターゲット□と拡大エリア

ターゲット□は画面に常に1つとし、拡大エリアの照準とAF優先ポイントを兼ねる。移動はドラッグだけで行い、ステージ上のドラッグを粗い移動、拡大エリア内のドラッグを細かい移動とする。固定座標への5点プリセットは提供しない。実際の原稿四隅と一致しないためである。

ターゲット□は 92×92 の四隅ブラケットと中央十字で描き、ライブ側は明るい緑、非ライブ側は無彩色にする。AFできる側がどちらかを色で示すためである。

拡大エリアはステージ右下へ 236×236 で浮かせ、□周辺を等倍でクロップ表示する。右カラム常設ではなくステージ上に置くのは、撮影対象から視線を外さずにピントを見るためである。倍率は100%と200%を切り替える。拡大エリア内にも□の枠線を描画する。表示ソースはステージの表示モードに追従し、□が非ライブ側カメラの担当域にある場合はフリーズframeを表示して鮮度バッジを併記する。ライブ表示中でない状態（進捗中・結果確認）では拡大エリアを出さない。

### ライブの映像の拡大の吹き出し（撮影用アプリの2台の道）

撮影用アプリの2台の道では、ライブの映像（つないだ映像と、カメラごとの映像）にマウスを乗せると、カーソルの近くに 236×236 の吹き出しを出し、カーソルの下の部分を映像の画素の4倍で見せる（#444、ADR-0050の「所有者の要件と決定」の16）。4倍は仮の値で、画面で見て変える（※要確認）。吹き出しはカーソルの横に出し、収まらない時は反対の側に出す。マウスが映像から出ると消える。

- 拡大するのは映像だけで、AF枠・押した位置の□・継ぎ目の線・重なりの範囲の帯（#454）・マス目（#459）は吹き出しに入れない。
- 吹き出しはクリックを取らない。
- 表示だけで、カメラには何も送らない。窓の側だけの表示。
- 撮影後の結果の画像と、撮影結果の［詳細確認（継ぎ目・原寸）］の窓には出さない。
- 限り: ライブの映像そのもの（最大で幅1024画素）を伸ばすだけなので、カメラが送る映像より細かくは見えない。ピントの最終の確かめは、撮った写真で行う。
- 上の「拡大エリア」（模擬の画面のターゲット□の周りを出す物）とは別の表示。

実装の状態: 書きかけ（`src/m3/OperatorShell/Controls/WpdPictureMagnifier.cs`）。組み立てと試験は未実行で、実機では確かめていない（※要確認）。

### 設置ガイドオーバーレイと傾き読み値

この節は、模擬の表示で使う標準のステージの記述（画面では `IsStandardStageVisible` の時だけ出る。実機の二台構成と、撮影用アプリの 2 台の道（WPD の道）では出ない）。撮影用アプリの 2 台の道の水準器（本体の水準器と、写真から測った傾き）は、上の「いつもの撮影用アプリの段2のステージ（ADR-0050、#351）」と「撮影の画面の位置合わせの置き場所（#452）」を見る。

ステージへ重ねるオーバーレイは方眼グリッド、トンボ、重複帯（帯表示と幅px。値はrig profile由来）、安全マージンとし、個別にトグルする。方眼グリッドはステージ表示領域を列数×行数でちょうど等分し、列・行は1〜24で指定する。3×3／4×4／5×5のプリセットを併置する。原稿サイズや割り付けは案件ごとに違うため、分割数を固定しない。トンボは四隅の合わせマークとして描く。撮影用アプリの2台の道のライブの映像のマス目（#459）はこの方眼グリッドとは別の物で、この方眼グリッドの見た目と動きは変えない（線を引く部品 `GridLinesOverlay` は共通で、マス目のための指定を足しただけ。指定しない時は前と同じに描く。上の「ライブの映像のマス目（#459）」）。

傾き読み値はステージ下部の常駐行へ表示し、ライブ表示frameからの原稿エッジ検出による面内回転（`ROLL`）角と許容範囲チップを示す。撮影ダッシュボードでは表示のみとし、許容値の入力は保守画面（`設置・校正`）へ置く。判定に使わない値の入力欄を撮影導線へ置かないためである。許容値は設定値とし、本仕様では既定値を定めない。面外傾き（`PITCH`）は検出・表示しない。透視解析を要するためである。非ライブ側やframe未取得時は数値を出さず`検出不能`と表示する。

オーバーレイと傾き読み値はガイドであり、合否を判定しない。検出結果を撮影可否・自動補正へ接続しない。Go/NoGoは`ReadinessSnapshot`による設置判定が担う。

### フォーカス操作

撮影用アプリのWPD両台撮影（2台の道`--hardware-dual-wpd`）では、右の「フォーカス」を出さない（#444、ADR-0050の「所有者の要件と決定」の16）。AFは撮影準備の画面でCtrl+Fを押して行い、近くへ／遠くへは2台の道では押せない。「撮影」はAFを送らず、「撮影＋AF」は実機で使わない。#444より前は、右の「フォーカス」で対象を選び、「AF」「近くへ」「遠くへ」を押す形だった（ライブ中の対象カメラ1台に、1回につき1操作）。

片方のカメラだけAFする入口は、#455（2026-12-12、ADR-0050の「所有者の要件と決定」の22）で戻した。右の「フォーカス」の欄は出さないままで、「位置合わせ」のカードの矢印の十字の真ん中に［左AF］［右AF］を置く（上の「カメラごとの AF のボタン（#455）」）。2台の道のAFの入口は、Ctrl+F（2台とも）と、この2つのボタン（1台だけ）の2つになる。近くへ／遠くへは今も入口が無い。

Ctrl+F（2台の道の撮影準備の画面）:

- 1回押すと、WPFは今あるAFの押下（`AutoFocus`）を、左のカメラ（CAM-A）→右のカメラ（CAM-B）の順に1回ずつカメラ用プログラムへ渡す。送ってよいか・結果の文は、AFボタンの押下と同じ検査でカメラ用プログラムが1回ごとに決める（ADR-0036決定2の2-a）。
- 枠を動かしていなくても、本体が今持っている枠の位置でAFする。「つないだ映像」でも「カメラごと」の表示でも同じ。文字を入れる欄にカーソルがあっても効く。
- 2台目は、1台目の後の最初の状態の読みで、1秒以内で、AFの押下の条件が成り立ったままの時だけ渡す（1秒は※仮定の値。1台目のカメラの答えを受け取った時から数え、キーを押した時からではない。#456）。変わっていたら渡さず、ためない・やり直さない。
- 片方が断られても（例: その本体がMF）、もう片方はAFする。結果が分からない時は、今までどおり両方のライブを止める。
- AFの結果と断りの理由は、カメラ用プログラムの文を「CAM-A: …」「CAM-B: …」の形で出す。置き場所は#452から右カラムの「位置合わせ」のカードの下のまとまり（それまでは映像の下）。AFの完了後は、操作者が映像（下の拡大の吹き出し）で合焦を確認する。完了は光学的な合焦の保証ではない。

AF枠の移動は、専用の版（既定OFFのoption）の撮影用アプリと、開発画面で使える（#426、#442）。撮影用アプリでは、「カメラごと」の表示で映像を押すと、そのカメラの枠だけが動く。「つないだ映像」を1回押すと、両台の枠がその場所へ動く。その場所が写っていないカメラの枠は、同じ高さで一番近い写っている所へ動く。クリックは枠を動かすだけで、AFはしない。ダブルクリックの2回目・3回目は何も送らない（#442のダブルクリックのAFは、#444で取り下げた）。文と枠の位置はカメラ用プログラムが作り、WPFは描くだけ。製品での実機動作は※未確認。

枠の描き方（「つないだ映像」と「カメラごと」の表示で同じ）:

| 描く物 | 描き方 |
|---|---|
| 押した位置の□（つないだ映像の上） | 白の点線 |
| 押した位置の枠（「カメラごと」の表示の上） | 白の点線。つないだ映像の□とそろえる（※仮定） |
| 各カメラの本体が報告した枠・合焦の印が無い | 赤 |
| 各カメラの本体が報告した枠・合焦の印が有る | 緑 |
| 各カメラの本体が報告した枠・合焦の印が読めない | 灰 |

合焦の印は、ライブのframeのheaderのbyte 48の値が1でない時に「有る」と読む（`docs/WPD_PREVIEW_FOCUS.md`の#426の段1）。この印は本体の報告で、光学的にピントが合っている事の保証ではない。「カメラごと」の表示で押した位置（`afArea`の`requested`）は、つないだ映像とそろえて白の点線で描く（※仮定。所有者にはまだ聞いていない）。「カメラごと」の表示の枠の色は、カメラ用プログラムの読み`afAreaMarks`が返す印で決め、`afArea`と`afAreaMarks`で同じカメラの画像の番号が一致した時だけ塗る（`docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md`の「枠の色と、カメラごとの合焦の印」）。つないだ映像の上の□と枠は、上の「ターゲット□と拡大エリア」のターゲット□とは別の表示として扱う。

画面の文（カメラ用プログラムが作る。{左|右}はカメラの名前を画面に出さない決まりによる言い方で、写っていないカメラの側が入る）:

1. この場所は{左|右}のカメラに写っていないため、同じ高さの写っている端へ枠を置きます
2. この場所は{左|右}のカメラに写っていないため、枠は動かしません
3. つないだ映像の位置が変わったため、枠は動かしません。もう一度押してください
4. この版では、つないだ映像で動かせるのは枠だけです。AF は行いません
5. （案内）つないだ映像を押すと両台の AF 枠が動きます

4は、答えの`focus`欄（取り下げたダブルクリックの2回目の名残。いつも「押せない」）の理由の文で、画面は使わない。5は、つないだ映像の押下を組み込んだ版の案内（`mergedHint`）。ダブルクリックのAF（#442）は#444で取り下げ、#456でカメラ用プログラムの文（枠を動かした後にAFを送る・AFを送らない・直後のダブルクリックで行う・ダブルクリックでAFも行う案内）ごと取り除いた。

Ctrl+Fの案内（#444で足した画面の文。2台の道の撮影準備の画面で、AFの行がある時だけ出す。置き場所は#452から右カラムの「位置合わせ」のカードの下のまとまりで、それまでは映像の下。WPFが持つ）:

10. Ctrl+F: 枠（□）の位置で 2 台とも AF

キー操作:

| キー | 画面 | 動き |
|---|---|---|
| Ctrl+F | 撮影用アプリの2台の道の撮影準備の画面 | 2台ともAF（上の「Ctrl+F」）。文字を入れる欄にカーソルがあっても効く。片方だけのAFはキーでなく［左AF］［右AF］のボタン（#455）。Ctrl+Fと同じ事をするボタンは［両方AF］（#456） |
| Ctrl+Enter | 撮影用アプリの2台の道（`--hardware-dual-wpd`） | 「撮影」のボタンを押したのと同じ（同じcommand）。ボタンが押せる時だけ効き、押せない時は何も送らない。押しっぱなしの繰り返しは1回として扱う。文字を入れる欄や別のボタンにカーソルがあっても効く（そのボタンは押されない）。新しい画面の文は無い（#444、2026-12-10の所有者の要望「簡単にできるならCtrlエンターで撮影ボタンを押下するショートカットもいれといて」） |
| A・B・F（修飾キーなし） | 試験用の画面（`MainWindow.xaml.cs`の`Window_PreviewKeyDown`） | Aで表示カメラをCAM-A、BでCAM-Bに切り替え、FでAF。文字を入れる欄にカーソルがある間は何もしない。#444では変えない |

担当は、実機に対してCtrl+F・Ctrl+Enter・クリック・［左AF］［右AF］（#455）を、画面の自動操作・合成したキー・スクリプトで送らない。合成した入力を送るのは、カメラを使わない試験だけ（`AGENTS.md`の#426の項と、ADR-0050の項の操作の列）。

読み上げ用の名前（画面には出さず、読み上げソフトだけが読む。所有者の承認 2026-12-10「はいどうぞ」。描いている枠にだけ付ける。WPFが`src/m3/OperatorShell/ViewModels/WpdAfClickPixel.cs`の`WpdJoinedAfFrameLook`で持つ）:

| 対象 | 名前 |
|---|---|
| 左のカメラの枠・印が有る | 左のカメラの AF 枠（本体の合焦の印: あり） |
| 左のカメラの枠・印が無い | 左のカメラの AF 枠（本体の合焦の印: なし） |
| 左のカメラの枠・印が読めない | 左のカメラの AF 枠（本体の合焦の印: 読み取れません） |
| 右のカメラの枠 | 左と同じ形で「右のカメラの AF 枠（…）」 |
| 押した位置の枠 | クリックした位置の枠（白の点線） |

枠の色の意味（同じく読み上げだけ。色だけで印を伝えないため）:

| 枠の色 | 読む文 |
|---|---|
| 緑 | 緑の枠: 本体が合焦の印を出しています。 |
| 赤 | 赤の枠: 本体は合焦の印を出していません。 |
| 灰 | 灰色の枠: 本体の合焦の印を読み取れませんでした。 |

左右は、カメラ用プログラムの答えの順（`hello`の順）の0番目を左、ほかを右とする（※仮定。画面の文1・2の{左|右}と同じ決め方。実機のH1で確かめる）。名前にカメラの名前（alias）は入れない。

フォーカス操作（AF実行、AFエリア・優先フォーカスポイントの指定、MFドライブ）は、露出・WB等の撮影設定writeと区別し、撮影系操作として分類する。採用範囲と安全境界は次のとおりとする。

- UIとSIMULATED（fake backend）は先行して実装する
- 実機モードでは、承認までフォーカスパネルを無効表示とし、無効の理由を併記する（fail-closed）
- 実機へのAF・MFコマンド配線は、hardware-requiredの別Issueとhuman gate承認後にだけ有効化する
- 本分類だけでは実機へのフォーカス操作を許可しない

本分類は`SingleCamera`での撮影設定write禁止を含む既存の常時禁止を緩和しない。

SIMULATEDのフォーカスパネルは対象カメラ（Live View中のカメラ）、ターゲット□位置を用いたAF実行と合焦結果、MFステップ（粗・微）、フォーカスピーキングのON/OFF、カメラごとの固定状態チップを表示する。□が非ライブ側カメラの担当域にあるときはAFを実行せず、Live View切替の導線を表示する。自動切替は行わない。固定状態チップは撮影のハードゲートにせず、未固定はCautionの表示にとどめる。

フォーカス位置の絶対値スライダーは提供しない。SDKのフォーカス値はopaqueであり、絶対位置制御の裏付けがない。表示する場合はread-onlyの相対インジケータまでとする。PCからのMFドライブ可否はcapability定義に明記がなく未検証である。SDK調査で不可と判明した場合、MF操作系は提供しない。

### アクションゾーン

アクションゾーンは右カラム下部の単一領域とし、UI状態に応じて中身を入れ替える。フェーズナビ・ウィザードは採用しない。準備作業は順序自由であり、撮影から合成までは全自動のためである。

| UI状態 | 表示 |
| --- | --- |
| `NotReady`／`Ready`／`ReadyWithCorrection` | 設置判定カード（Go/NoGoと予定補正量。値は`ReadinessSnapshot`由来）と撮影ボタン2種 |
| `Capturing`／`Stitching` | ステージ全面の進捗オーバーレイ（ライブ表示停止→CAM-A撮影→CAM-A原画像の確認→CAM-B撮影→CAM-B原画像の確認→合成の現在位置と制限時間）。右カラム側は進行中である旨だけを示す |
| `Review`／`FailedPartial`／`Degraded` | 結果パネル（結果サマリ、`このPCのフォルダへ保存`、`撮影済み画像で再合成`、`新しい撮影を準備`） |

進捗ストリップのCAM-B段と自動合成段は`DualCamera`だけに現れる。`DualCamera`では主ボタン直下に処理順の説明（`A→Bの順に撮影し、完了後に合成へ進みます`）を表示する。撮影不可時は撮影ボタンを無効にし、直下へ最初のBlocker理由を表示する。Blockerはボタン直下、Infoはステージ下部の注記行へ配置し、色に依存せず`Blocker`／`Caution`／`Info`の文字を併記する既存規約を維持する。

保存したファイルの控えは右カラムに置き、保存が実際に成功したときだけ増やす。自動保存はしないので、控えが増えていれば操作者が保存したということになる。控えには実際の出力先をそのまま記録し、表示と実ファイルがずれないようにする。WPDの両台の撮影用アプリでは、控えは次の節の命名ルールのカードの「保存したファイル」で、［出力する］で書き出せた時だけ増える（#443）。

### 命名ルールのカードと［出力する］での書き出し（#443）

この節は、WPDの両台の撮影用アプリ（`--hardware-dual-wpd`）だけの物。一台の道、SDKの二台の道、SIMULATEDの保存の行と保存の操作は変えない。所有者の要望（#443）と答え（2026-12-10）: 名前の付け方は画面案どおり。保存先は最初の1回だけ選ぶ。同じ名前のファイルがある時は止めて知らせる。

置き場所と並び:

- 右の欄の「ライブ表示（2 台同時）」のカードの中の保存の行（保存先の表示と［選択…］）が、「命名ルール」のカードに置き換わる。#452から、撮影の画面ではこのカードの札「ライブ表示（2 台同時）」・運用カメラの選び・運用モードの説明の1文を出さないので、カードの先頭は「命名ルール」になる（「撮影の画面の位置合わせの置き場所（#452）」）。
- 見出しは「命名ルール」、その右に `.jpg`。
- 入力は接頭辞と接尾辞の2つの欄で、間に「＋本体＋」を出す。
- 本体の種類は「連番」「日付」「日付+時間」から選ぶ。
- 連番の時だけ、桁数（2〜6、初めは4）と次番（［−］［＋］、または数字をクリックして入力。1以上）を出す。数字をクリックすると全体が選ばれ、打った数字に置き換わる。1〜999,999,999 の数字だけがその場で次番になり、空・0・上限超え・数字でない物は使わず、欄を離れた時と Enter の時に今の次番の表示に戻す（#447）。
- 初めの値は、接頭辞 `A0_`、接尾辞は空、種類は連番。
- 見本「保存されるファイル名」には、実際に保存する名前をそのまま出す（例 `A0_0001.jpg`）。
- 「保存先」には選んだフォルダの道と［変更］を出す。選ぶまでは「保存先を選んでください」。
- 「保存したファイル」の一覧には、書き出せた時だけ、時刻と名前の行を1つ足す。一覧は高さ78までで、それを超える時は一覧の中で送る（#452）。
- 撮影の処理の間は、接頭辞・接尾辞・種類・桁数・次番の入力と［変更］を押せない。

名前の作り方:

名前は 接頭辞 + 本体 + 接尾辞 + `.jpg`。本体の時刻はPCの時計。

| 種類 | 本体 | 例（接頭辞 `A0_`・接尾辞 空） |
| --- | --- | --- |
| 連番 | 次番を桁数までゼロで埋めた数 | `A0_0001.jpg` |
| 日付 | `yyyyMMdd` | `A0_20261210.jpg` |
| 日付+時間 | `yyyyMMdd-HHmmss` | `A0_20261210-093015.jpg` |

- 見本と実際に保存する名前は、同じ関数で作る。画面に出した名前と違う名前では保存しない。
- 日付+時間の見本は時計に合わせて変わる。実際の名前は［出力する］を押した時刻で決まる。

［出力する］の動き:

1. 撮影結果の画面の［出力する］を1回押すと、採用を記録する（今までの［出力する］と同じ記録）。
2. 続けて、見本の名前で保存先へ合成のJPEGを書き出す。Windowsの保存の窓は開かない。
3. 書き出せたら「出力しました: {名前}」を出し（#453 の 2 本目で「書き出しました: {名前}」から替えた）、「保存したファイル」に行を足す。連番なら次番を1つ進める。

書き出せなかった時は「この合成画像を採用しましたが、書き出せませんでした。{理由}」を出す。採用は残り、次番は進めない。直してからもう一度［出力する］を押すと、書き出しだけを行う。{理由}に入る文は次のどれか。

| 理由の文 | 起きる時 |
| --- | --- |
| 保存先を選んでください | 保存先をまだ選んでいない |
| 同じ名前のファイルがあります。名前か次番を変えて、もう一度［出力する］を押してください | 保存先に同じ名前のファイルがある（本体が連番の時）。上書きせず、自動で名前も変えない |
| 同じ名前のファイルがあります。上書きはしません。本体を「日付+時間」にするか、接頭辞か接尾辞を変えて、もう一度［出力する］を押してください | 同じ。本体が日付の時（#453 の 2 本目） |
| 同じ名前のファイルがあります。上書きはしません。接頭辞か接尾辞を変えて、もう一度［出力する］を押してください | 同じ。本体が日付+時間の時（#456 の Q16） |
| このフォルダには出力できません。アプリとカメラ用のプログラムが使う記録や設定のフォルダです。ほかのフォルダを選んでください | 保存先が、カメラ用のプログラムの記録・アプリの結果の記録・アプリの設定のフォルダの中（#456 の Q2。今までは下の「書き出しを完了できませんでした」） |
| 名前に使えない文字があります（\ / : * ? " < > \|） | 接頭辞か接尾辞にその文字がある |
| この名前は Windows では使えません | Windowsがファイル名として受け付けない名前になった |
| 名前が長すぎます | 名前が長すぎて書けない |
| 保存先のフォルダが見つかりません。［変更］で選び直してください | 覚えていた保存先のフォルダが無い |
| この形の保存先は使えません。ドライブ（C:\ など）のフォルダか、ネットワークの共有（`\\コンピューター名\共有名`）のフォルダを選んでください | 保存先が `X:\…` の形でも `\\サーバー\共有\…` の形でもない（#458。前は「この PC の内蔵ドライブのフォルダだけ選べます」） |
| このフォルダには出力できません。ほかの場所につないだフォルダ（リンクやジャンクション）は使えません。ほかのフォルダを選んでください | 保存先までの道に、ほかの場所を指すリパースポイントがある（#453 の 2 本目。［変更］で選んだ時も同じ文。#458 で文から OneDrive を外した） |
| この PC 自身の共有を通したフォルダは使えません。ドライブ（C:\ など）から同じフォルダを選んでください | 保存先が、この PC 自身の共有を通したフォルダ（#458） |
| このフォルダには書き込めません。書き込みと削除の両方ができるフォルダを選んでください | 保存先に書き込みか削除の権限が無い（#458） |
| このフォルダには、書いた物を確かめる形で書き込めません。ほかのフォルダを選んでください | 書いた物を読み直して確かめる形で書けない保存先（#458） |
| 書いたファイルを読み直したところ、中身が合いませんでした。その名前のファイルは作っていません。もう一度［出力する］を押してください | 書いた物を読み直したら合成と合わなかった。その名前のファイルは作らない（#458） |
| 時間内に書き終わりませんでした。その名前のファイルは作っていません。保存先を確かめて、もう一度［出力する］を押してください | 書き込みが時間の上限の内に終わらなかった。その名前のファイルは作らない（#458） |
| 保存先の空きが足りません。その名前のファイルは作っていません。保存先の空きを増やすか、［変更］で別の保存先を選んでから、もう一度［出力する］を押してください | ［出力する］で、保存先のドライブに空きが無い（#469） |
| 保存先の空きが足りないため、書き出せませんでした。その名前のファイルは作っていません。保存先の空きを増やすか、別の保存先を選んでから、もう一度［書き出す］を押してください | ［書き出す］で、選んだ先のドライブに空きが無い（#469） |
| 書き出しを完了できませんでした | 上のどれにも当たらない失敗（今までの［書き出す］と同じ文。#443の実装では、カメラ用プログラムの記録のフォルダを選んだ時もこの文になる。※要確認） |

採用の記録が書けなかった時は、「この合成画像を採用できず、出力していません。もう一度［出力する］を押してください」を出し（#456 の Q14。前は「合成画像を確かめられませんでした」）、書き出しは行わない。

保存先:

- 2026-12-16 の所有者の決定（#458）で改めた。選べるのは、ドライブのフォルダ（`X:\…`）とネットワークの共有のフォルダ（`\\サーバー\共有\…`）。取り外せるドライブ・ネットワークの共有・PC の外へ同期されるフォルダは、断らずに保存先の下に警告を出して通す（`WpdCaptureStage_FolderWarning`。警告は出力を止めない）。文は `WpdExportNamingViewModel.cs` の定数のまま:
  - 取り外せるドライブ: 「保存先は取り外せるドライブです。出力が終わるまで抜かないでください」
  - ネットワークの共有: 「保存先はネットワークの先です。つながりが切れると出力できません」
  - PC の外へ同期されるフォルダ: 「保存先は PC の外へ同期されるフォルダです」
  - 確かめが時間内に答えなかった: 「保存先を時間内に確かめられませんでした。［出力する］を押した時にもう一度確かめます」
  - 取り外せるドライブかネットワークの共有の時は、アプリを開いてから初めての［出力する］の後に、「出力しました: {名前}」の次の行にも同じ文を1回出す（`TakeFirstOutputWarning`）。
- 断るのは、アプリ自身のフォルダ（カメラ用プログラムの記録・アプリの結果の記録・アプリの設定。名前とフォルダの同一性の両方で見る）、ほかの場所につないだフォルダ（リンク・ジャンクション・マウントポイント）、この PC 自身の共有を通したフォルダ。
- 書いた物は一時のファイルに書き、読み直して長さと SHA-256 を確かめてから、ファイルを置き換えない形で名前を付ける。合わない時・時間内に終わらない時は、その名前のファイルを作らない。［書き出す］で選んだファイルも同じ確かめと書き方を通る。
- 時間の上限（`WpdExportTimeouts`）: 保存先や名前を見る確かめは 5 秒、1 つのファイルの書き込みは 300 秒。どちらも開発の間の値で、操作 PC で見てから変える（※仮の値）。画面は確かめを 250 ミリ秒まで待ち、それより遅い答えは来た時に出す。
- 実装の状態: 枝に入った。ビルドと試験は未実行、画面と実機でも確かめていない（※未検証）。
- 選ぶ窓は、Windowsのフォルダを選ぶ窓。画面案にある専用の窓は作らない。
- 保存先を変えても次番はそのまま。

覚えておく物:

- 保存先・接頭辞・接尾辞・種類・桁数・次番を、アプリ自身のフォルダ `%LOCALAPPDATA%\A0CameraStitcher\operator-wpd-preferences\export-preferences.json`（schema `a0.operator-wpd.export-preferences.v1`）に保存し、次に開いた時に使う。
- 読めない・壊れている時は初めの値に戻り、保存先は未選択になる。
- カメラ用プログラム（Agent）の記録の根 `operator-wpd` の下には置かない。書くのはWPF（C#）の側で、Agent・パイプ・C++は変えない。合成のJPEGを書き出すのも、今までどおりC#の側。

変えない物:

- 予備の［書き出す］: 採用済みの時だけ出る。押すとWindowsの保存の窓（題「合成画像を書き出す」）が開き、場所と名前を選んで書き出す。今までの動きのまま。
- 警告つきの合成も同じ扱い。使う人が警告と数を見て［出力する］を押した時だけ書き出す。自動では書き出さない。警告があっても［出力する］は消さない（`AGENTS.md`のADR-0050の項の(b)、ADR-0046の改定案2）。
- 1台だけの撮影（片台撮影）は［出力する］では出さない。撮った1枚は［元の画像を出力する］で出す（上の「合成の無い結果の元の画像の出力（#458）」）。
- 開発用の画面（WpdDualPreview）には命名ルールのカードを足さない。

実装の状態: #443で撮影用アプリに入れた。ビルドと試験は未実行（※未検証）。画面と実機では確かめていない（※要確認）。書き出せた後は、同じ結果では［出力する］を押せない（同じ結果を2度書き出さない。#443の実装を読んだ事実で、画面では確かめていない）。

### Live View表示の実機縮退

ステージ、拡大エリア、フォーカスピーキング、原稿エッジ検出は継続Live View frameの供給を前提とする。SIMULATEDは`Simulated`透かしとタイムスタンプを持つ疑似frame sourceから供給する。

実機では継続Live View v2の受入が成立するまで、画面内previewを`hardware.v1`の有限frame probe表示へ縮退させ、継続streamが動作中とは表示しない。縮退中は継続frameを前提とする表示（拡大エリアの追従、ピーキング、傾き読み値の更新）が最後に取得したframeで固定されることを鮮度バッジで明示する。有限v1 probeは継続v2の受入へ読み替えない。

## 標準操作順

1. 起動時に未完了状態を検査し、新しい撮影を開始しない。SIMULATEDの残留journalは撮影を再実行せず`FailedPartial`へ閉じる。Hardwareではlocal pendingに固定した同じtransaction ID・required alias・profile ID/version/SHA/expiry・handoff intentで`get-transaction-result`だけを行う。既知のpre-dispatch状態だけは「撮影要求0回」として明示的に閉じられるが、dispatch済みの`TransactionNotFound`はpendingを保持してsupport-requiredとし、自動で新規撮影可能にしない。
2. 操作者は「物理シャッターを操作しない」「他のカメラアプリを使わない」に起動セッション単位で同意する。同意は起動時のモーダルで受け、2項目の両方にチェックが入るまで開始ボタンを押せない。読まずに流す操作を防ぐためである。見送った場合はモーダルを畳んで閲覧だけを許し、タイトルバーの未同意表示から開き直せる。同意は永続化せず、アプリ終了時に失効する。
3. 操作者はactive transaction外でmodeを明示選択する。mode変更時はreadinessを破棄して、接続、identity、profile、設置、card、保存先をread-onlyで再検査する。Blockerが一件でもあれば撮影ボタンを無効にし、直下へ最初の理由を表示する。
4. `Ready`または`ReadyWithCorrection`では、追加ダイアログなしに撮影ボタンの一回押下で開始する。後者は予定補正量を常時表示する。撮影ボタンは主従2種とし、序列を固定する。主ボタンは`撮影`（`DualCamera`では`2台を順次撮影する`）で、現在のフォーカス位置のまま撮影する。従ボタンは`撮影+AF`とする。原稿撮影は撮影前AF後に固定する運用方針のため、AF付きを主ボタンにしない。
5. `撮影+AF`は、modeが要求する各カメラの撮影直前へAF段を挿入する。Live View停止後に実行するため位相差AFとし、ターゲット□の位置は最寄りのAFポイントへ丸める。AFが失敗した場合はシャッターを実行しないままfail-closedで停止し、自動リトライしない。AF実行の有無と結果はjournalへ記録する。実機モードでは`撮影+AF`を実行不可とし、無効の理由を表示する。実機での有効化条件は「フォーカス操作」節に従う。
6. 直ちにmode変更を含む全競合操作をロックし、選択中Live Viewを停止してSDK session closeを確認する。停止できなければシャッター処理へ進まない。現`hardware.v1`の画面内previewは一回ごとに有限frameを取得して停止・closeするため、継続streamが動作中とは表示しない。
7. `SingleCamera`は選択alias一台だけを処理し、canonical original確定後にReviewへ進み、`StitchOutcome=NotApplicable`とする。`DualCamera`はCAM-A/Bを順次処理し、両PC原本の検証と明確な帰属が成立した場合だけ自動合成する。SIMULATED実装は同じ状態契約だけを検証する。
8. 結果を共通領域で確認し、操作者が`保存`を押した場合だけ出力する。実`SingleCamera`はcanonical originalを画像処理せず明示copyし、合成済みとは表示しない。SIMULATED版はJPEGに見せない`.simulated-export.txt`を一時フォルダへ出力する。
9. `新しい撮影を準備`はreadinessのread-only再検査だけを行う。過去の片側画像を再利用せず、次回押下時に新しいtransaction IDを生成する。

## UI状態遷移

| 状態 | 意味 | 撮影 |
| --- | --- | --- |
| `AwaitingSafetyAck` | 起動時同意待ち | 禁止 |
| `CheckingReadiness` | read-only状態検査中 | 禁止 |
| `NotReady` | Blockerあり | 禁止 |
| `Ready` | 補正不要 | 許可 |
| `ReadyWithCorrection` | 承認済み範囲内の補正予定 | 許可 |
| `Capturing` | Live View停止〜modeが要求する原本確定 | 禁止・mode変更を含む全競合操作をロック |
| `Stitching` | `DualCamera`自動合成中。`SingleCamera`では遷移しない | 禁止・全競合操作をロック |
| `Review` | 結果確認・明示保存待ち | 新規撮影は`新しい撮影を準備`後 |
| `FailedPartial` | 同じtransactionを再開しない終端失敗 | 新規撮影は`新しい撮影を準備`後 |
| `Degraded` | 結果は保持したがSDK/card状態要確認 | 安全再確認まで禁止 |

`OperatorReadinessEvaluator`が`ReadinessSnapshot`から警告とready状態を作り、`OperatorActionAvailability`が撮影、`撮影+AF`、Live View、フォーカス操作、保存、再合成、新規撮影準備、および全メニュー項目を含む保守画面移動の可否と理由を一元管理する。

## 警告

| レベル | 条件 | 動作 |
| --- | --- | --- |
| 赤 / Blocker | mode不一致、required camera不足、identity未登録、設定不整合、profile未承認・期限切れ、物理調整必要、card非empty/不明、保存先不正、active transaction、SDK/card要確認 | 撮影禁止。スクリーンリーダーへassertive通知 |
| 黄 / Caution | 自動補正範囲内、Live View停止予定、撮影後の有限probe失敗、cleanup異常、フォーカス未固定 | 予定処置を常時表示。安全な結果操作だけ許可 |
| 青 / Info | Live Viewは非原画像、PC原本を保持、実シャッター時刻差は非保証、設置ガイドと傾き読み値は判定に用いない、実機モードでフォーカス操作と`撮影+AF`が無効である理由 | 常時説明 |

操作者向け説明を先に出し、技術情報は展開領域へ分離する。色だけに依存せず`Blocker`、`Caution`、`Info`の文字を併記する。

## 失敗と戻り方

| 失敗点 | 保持 | 戻り方 |
| --- | --- | --- |
| Live View停止 | 原画像なし、シャッター未実行 | `FailedPartial`。安全停止確認後、新しいtransaction |
| `撮影+AF`の撮影直前AF | 当該カメラの原画像なし、シャッター未実行 | 自動リトライせず`FailedPartial`。AF実行の有無と結果をjournalへ記録する。確定済み原本がある場合の扱いは以下の各行に従う |
| `SingleCamera`原本確定前 | 原画像なし | `FailedPartial`。新しいsingle transaction |
| `DualCamera` CAM-A原本確定前 | 原画像なし | `FailedPartial`。両方を新規撮影 |
| `DualCamera` CAM-A確定後 | CAM-A保持 | 過去CAM-Aを再利用せず、両方を新規撮影 |
| 両原本確定後のcleanup | 左右原画像と合成結果を保持可能 | card状態を再確認するまで新規撮影禁止 |
| `DualCamera`自動合成 | 左右原画像を保持 | `再合成`を別stitch job IDで実行。撮影transactionは変更しない |
| `SingleCamera` | canonical originalを保持 | 合成・再合成を開始せず`NotApplicable`。明示保存だけを許可 |
| 明示保存 | 原画像・合成結果を保持 | 保存先を直して再度明示保存 |
| 撮影後Live View確認 | 撮影・合成結果を保持 | 現`hardware.v1`は有限一frame probe後に停止・SDK closeする。probe失敗は`FailedPartial`または`Degraded`として新規撮影を禁止し、継続stream再開の成功とは表示しない |
| アプリ終了・再起動 | 発見した確定原画像を保持 | 未完了journalを`FailedPartial`へ閉じ、自動再開しない |

## 常時禁止

- 同じtransactionの再試行・再開、過去の片側画像との自動ペア
- SDK/WPD session重複、ハードウェア同期の保証
- Live View previewの原画像・合成入力への採用
- ステージ表示モードの自動切替、ターゲット□位置によるLive Viewカメラの自動切替
- 原稿エッジ検出・傾き読み値による撮影可否の判定と自動補正への接続
- existing cardの削除、bulk delete、format、vendor operation `0x9207`
- PC原本の検証前のcamera-object削除
- identity未登録、未承認profile、補正上限超過での撮影
- hardware-required Issueとhuman gate承認前の、実機でのフォーカス操作と`撮影+AF`の実行
- active transaction中の設定、校正、保存先変更、保守操作
- active transaction中のmode変更、接続台数によるmode自動変更、`DualCamera`から`SingleCamera`への自動降格
- `SingleCamera`での撮影設定write、二台接続中の片方だけを使う初期運用（ただし、`DualCamera`で、そのカメラのライブと、ライブを始めた時に見つかった登録のカメラのライブが全部動いている時に（#460。2台が見つかった時は両方のライブ）、人が［CAM-A だけ撮影・保存］か［CAM-B だけ撮影・保存］を押して、その1台を1回だけ撮って保存する片台撮影（ADR-0050の決定3の追記）は除く）、単一原画像を合成済みと表示すること、片台撮影の原画像を合成・出力・校正・失敗した両台撮影の片方の穴埋めに使うこと
- 原画像の上書き、自動削除、自動再試行
- ADR-0036で改定（Proposed、#307）: 「Live View previewの原画像・合成入力への採用」は「保存する合成の入力への採用」に絞り、表示専用の合成Cを除く案。vendor operationはWPD経由のライブビューの3命令（開始・画像の取得・終了）だけを例外とする案で、`0x9207`の禁止は変えない。承認までは上の各項が効く。
- ADR-0036決定1で一部改定（Accepted、2026-11-04、#396）: 「保存する合成の入力への採用」に絞り表示専用の合成Cを除く部分は承認された。vendor operationの例外は決定2で保留（Proposed）で、上の各項がそのまま効く。
- ADR-0050・ADR-0036決定2・ADR-0039で改定（Accepted、#351）: vendor operationの例外は、ADR-0036決定2のライブビューの4命令（開始・画像の取得・終了・DeviceReady）とAF・固定小刻みの近遠（2-aの条件）、ADR-0039の撮影の命令（`0x90C0`・`0x90C8`・`0x90C7`）に限る。`0x9207`と、existing cardの削除・bulk delete・formatの禁止は変えない。撮影用アプリのフォーカスは、操作ごとの使い切りの許可を含むライブの送信口が安全のレビューを通った版で提供する。本文は各段の変更で書き換える。それまでは上の各項が今の画面を表す。

## 自動試験と受入境界

- 2026-08-10 fresh software検証: .NET 10 Release build 0 warning/0 error、Foundation 20/20、Operator Shell 17/17、`Test-M3Simulated.ps1` Pass。CAM-A-only、起動同意、no-auto-fallback、30日read-only profile承認、fixed-local保存先、active中の操作ロック、Singleのstitch `NotApplicable`と明示保存を確認した。
- Hardware Single headless contractは、起動時全操作gate、同一transactionの結果照会、profile/alias/expiry/handoff相関、pre-dispatchと曖昧dispatchの分離、no retry、CAM-A identity-v3、30日profile、fixed-local preference、same-file-identity byte-identical exportに加え、継続Live View v2のmemory-only frame、stop-before-capture、停止不明時capture 0、verified success後だけrestartを含み、Operator Shell 17/17で確認した。C++側もSDK-less／licensed-SDK-enabled Release CTest各7/7を要求するが、camera commandは送っていない。有限v1 probeはv2受入へ読み替えない。
- 一括検証は外部NuGetなし、SIMULATED常設表示、警告レベル、accessibility live region、Foundation facade以外のcamera API不使用を静的・headlessに確認する。2026-08-08のWindows UI Automationは旧Dual contractの履歴証拠であり、requirements 2.6.0のSingle実画面受入へ読み替えない。screen reader、キーボード、focus、実WPF Hardware Single操作、実Camera Agent/D810の各失敗点は未実施である。
- 撮影画面リデザイン（4層構成、メニューバー、ステージ表示モード、ターゲット□と拡大エリア、設置ガイドオーバーレイと傾き読み値、フォーカスパネル、アクションゾーン、模擬frame source、同意モーダル、通知バー、保存控え、構図グリッドの分割指定）はSIMULATED境界まで実装済みで、`Test-M3Simulated.ps1`の静的マーカーとheadless VM検証で担保している。実画面のscreen reader・キーボード・focus検証と、実機での受入証拠は未取得である。フォーカス操作と`撮影+AF`の受入範囲はSIMULATED契約までとし、実機でのAF・MF実行、PCからのMFドライブ可否、継続Live View v2は未検証である。
- WPDの両台の撮影用アプリ（`--hardware-dual-wpd`）には、ファイル名の命名ルールのカードを#443で入れた（「命名ルールのカードと［出力する］での書き出し」の節）。こちらは見本と実際の保存の名前を同じ関数で作り、書き出しもWPF（C#）の側で行う。ビルドと試験は未実行（※未検証）。次の文は、それ以外の`DualCamera`の合成フロー（`DualCameraProductFlow`を使う道。試験用の合成画像の道と`HardwareDual`の道）の話で、#443では変えていない。
- `DualCameraProductFlow`の道のファイル名の命名ルール（接頭辞・接尾辞・連番／日付・桁数）は**実装していない**。保存されるファイル名は現在`DualCameraProductFlow.ExportAsync`が`a0-stitched-{exportJobId:N}.jpg`として決めており、名前の所有者が合成フローの側にある。操作者が指定した名前を画面に出しながら別名で保存すると表示が事実と食い違うため、UIだけを先に作らない。実装するなら、`ExportAsync`へ操作者指定のファイル名を渡す口を開け、durable stateに記録する`destination`と実ファイルを一致させたうえで、画面へ命名ルールカードを追加する。保存先フォルダの指定と保存控えの表示は先行して実装済みである。

## 要件追跡

| 要件 | 仕様・実装 |
| --- | --- |
| `FR-UI-001` | 4層構成（タイトルバー／メニューバー／2カラム／ステータスバー）、タイトルバーのバッジ、メニューバー5項目、camera/setup/progress/result、`ReadinessSnapshot`、警告三段階 |
| `FR-UI-002` | 一回撮影と`撮影+AF`の主従2ボタン、状態駆動のアクションゾーン3表示、設置・校正、read-only設定と撮影系操作としてのフォーカス操作、別job再合成、明示保存、物理調整案内 |
| `FR-UI-003` | 一台選択式Live View、開始停止、非原画像表示、ステージ表示モードと合成プレビュー、ターゲット□と拡大エリア、設置ガイドオーバーレイと傾き読み値、停止失敗と撮影後有限probe失敗。継続stream再開は実機受入まで未検証で、実機では有限probe表示へ縮退する。実機の二台構成のステージ（選んだ側がLive、反対側は静止画、「両方を更新」、撮影できる残り時間）は#291でsoftware契約まで実装し、実機は未検証 |
