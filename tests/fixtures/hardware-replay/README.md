# 実機応答の再生 fixture（Issue #231）

実機（Nikon D810）が実際に返した応答を匿名化して置き、アプリの保存経路と Agent の応答生成へ流すための golden fixture。#216（原画像フォルダ名）・#222（fileType を広告しない）・#224（bindingInvalidationReason の空文字）はどれも「fake と実機の応答の差」で、SDK なし構成の ctest と `Test-M3Simulated.ps1` では出なかった。ここの値は fake を作るときの正解として使う。

このフォルダの内容は公開される。実機の識別子（シリアル番号・WPD の機体 ID・PnP ID・ユーザー名・PC 名・ローカルの絶対パス）と撮影した原画像は置かない。守りは 2 段で、役割が違う。

| 段 | 何を見るか | どこで動くか | 保証できないこと |
| --- | --- | --- | --- |
| 形の検査 | 識別子の「形」 | 試験（C# の `HardwareReplayAnonymizationRules.Scan`）。`OperatorShellTests` の中にあるので、`Test-M3Simulated.ps1` を実行したときだけ動く。ctest には C# の試験が登録されていないため、ctest では動かない | 形が目立たない値（7 文字の本体シリアル、中立な名前の欄に入った承認 GUID など）は見つけられない |
| push 前のローカル照合 | 操作 PC 上の実値との一致 | 手元で `scripts/Test-ReplayFixtureLeak.ps1` を実行（下記）。CI では動かせない（実値が手元にしかない） | 実値を読めない PC では何も保証できない。本体シリアルの照合値が 1 件も取れない PC も同じで、どちらも検証不能で止まる |

形の検査が通っても、push してよい証拠にはならない。公開リポジトリへの push は取り消せないので、ローカル照合を通してから push する。

## 形の検査（`Test-M3Simulated.ps1` の試験が行う）

`HardwareReplayAnonymizationRules.Scan` が fixture の全ファイルに対して行う。

- ファイルの種類: `.md` `.json` `.jsonl` と、`images/*.jpg.b64`（`images/` 直下の `*.jpg.b64` だけ）のみ。実画像ファイルは置けない。`.b64` を他の場所・名前に置くと落ちる（検査を飛ばさない）
- ファイル名: 相対パス（ディレクトリ名を含む）にも、16 進の連なり・GUID・メールアドレス・エポック・日付・6 桁以上の数字列の規則と、実行している PC の名前・プロファイルの照合をかける。語の規則のうち、Windows の既定のホスト名（`DESKTOP-` など）・`XX-99-NOTE` 形の PC 名・PnP/USB の ID 形式も、ファイル名にかける。パスは push で公開される。失敗文には、規則に当たった部分（16 進の連なり・メールアドレス・エポック・日付・数字列・ホスト名・PC 名・USB の ID・PC の名前やプロファイル）を `***` に置き換えたパスを出す（ファイル名に入った値をログへ写さない）
- ダミー画像（全 `.b64`）: 復号して JPEG の構造を検査する。許可するセグメントは JFIF（E0）・注記（FE）・量子化表（DB）・フレームヘッダ（C0）・ハフマン表（C4）・スキャンヘッダ（DA）だけ。注記以外のセグメントは中身をダミーのものとバイト単位で照合する（表に 64 バイト以上の自由な領域があるため、長さだけでは値を隠せる）。同じセグメントの繰り返しも落ちる。EXIF（E1）・ICC・APPn・未知のマーカーは落ちる。COM（注記）は決まった全文（`A0 replay fixture: synthetic image, not a photograph (<ラベル>)`）と完全一致、画像データは 32 バイト以下、宣言サイズは 7360×4912。復号した中身にも下記のテキスト規則をかける。画像データは 32 バイト以下なら自由に書けるので、3 枚の SHA-256 を `HardwareReplayJpegContracts.PinnedSha256` に固定し、構造の検査を通っても 3 枚のどれとも一致しない画像は落ちる（画像を作り直したら、この値も更新する）
- JSON の文字列に入った base64（Agent 応答の `frameJpegBase64`・`frameBase64` など）: キー名が `Base64` で終わる値と、64 文字以上で base64 に見える文字列値（16 進だけの値は 16 進の規則で見る）は、復号してダミー JPEG の検査（上の項目）とテキスト規則を通るものだけ許す。復号できない値、ダミーでない画像、文字列でない値は落ちる。空文字は許す。`\/` などの JSON エスケープは戻して復号する。`data:image/jpeg;base64,` で始まる data URI は、後ろの base64 の部分を同じ基準で見る
- 絶対パス: 合成ルート `C:/a0-replay-fixture/` 以外は落ちる
- 16 進の連なり（16 桁以上）: 合成値の「形全体」か、ダミー画像の SHA-256 だけ許す。合成値の形は `f231` + 4 桁 + 0 の連なり + 2〜4 桁（32 桁または 64 桁）。`f231` で始まるだけの値は落ちる。ダッシュ付き GUID も同じ基準
- 日付: 2026 年 1 月だけ許す。`yyyy-MM-dd`・`yyyy/MM/dd`・`yyyy.MM.dd`・EXIF の `yyyy:MM:dd`・`yyyyMMdd`・和文の日付に加え、`yyyy-M-d`（1 桁）、`M/d/yyyy`・`d.M.yyyy`（月日どちらが先でも 1 月に読めるものだけ許す）、RFC 1123 や `Jan 15, 2026` のような月名の書式、`yyyyMMddHHmmss`（カメラのファイル名 `DSC_` + 14 桁の日時）に加え、月名を空白・`-`・`/`・`.` で区切った形（日・月名・年の順と月名・日・年の順。`d-MMM-yyyy` など）と、年が先で月名が続く形（年・月名・日の順。`yyyy-MMM-d` など）を見る
- エポック秒: 10 桁（秒）・13 桁（ミリ秒）・16 桁・19 桁
- メールアドレス
- 語の規則（README を除く）: `serial`・`appdata`・ユーザー領域のパス・PnP/USB の ID 形式・`XX-99-NOTE` 形の PC 名・Windows の既定のホスト名（`DESKTOP-` など。小文字・大小混在も。`win-x64` のようなランタイム識別子は別）・ホスト名やアカウント名や所有者の欄名・`artist`/`author`/`copyright`/`host`/`user` だけのキー・Windows の SID（`S-1-5-21-…`）・UNC パスのサーバ名（`\server\share`、`//server/share`）
- 中立な名前の欄に入った識別子風の値（README を除く）: 数字を含む英数字 5〜24 文字の文字列値、6 桁以上の数字。数字の連なりは、前後が数字のとき、または `.` の反対側にも数字があるとき（小数）だけ別物として扱う。`.` が拡張子や文末の点なら数字の連なりとして見る（`3012345.jpg` も落ちる。数字と `.` の後ろにあっても、後ろに `.` と英字が続く連なり、つまり `9.1234567.jpg` の形は小数でなく名前と見て落とす。`CAM-A-1234567`・`SN1234567` のように文字やハイフンに密着した本体シリアルも落ちる）。許可は `7360x4912` と、次の合成値を形全体で見たもの（明示のリスト）
  - run ID: `run-231###-#`、`hybrid-tx-231###-#`、`dual-leg-CAM-[AB]-run-231###-#`（前後に英数字やハイフンが付くと別物）
  - `sdkVersion` の値: 実機の Agent が書いた 2 つの文字列全体
- 試験を実行している PC の名前とユーザープロファイルのパス: 試験の実行時に `Environment` から読んで照合する。値はリポジトリに置かない

検査が効くことは、規則ごとに架空の値を入れた自己試験（`HardwareReplayRunner.cs` の `AnonymizationRulesRejectKnownBadShapes`・`AnonymizationRulesCloseTheKnownGaps`・`AnonymizationRulesCloseTheGapsOfTheSecondAudit`）で確かめる。失敗メッセージには値を出さず、位置（オフセット）だけを出す。

形の検査が画像として見るのは、JSON の文字列値に入った base64（data URI を含む）だけ。JSON の中に入れた JSON 文字列の中身、`.md` の地の文に置いた生の base64、README、空白区切りの hex は見ない。これらはローカル照合が受け持つ（hex と base64 の復号、hex ダンプ、画像の先頭の判定。下記）。守りは 2 段で足りるという前提なので、ローカル照合を通さない push は想定しない。

## push 前のローカル照合（必須）

この公開リポジトリへの push はすべて、push の前に **実値を持っている操作 PC で** 次を実行する。

```powershell
pwsh -NoProfile -File scripts/Test-ReplayFixtureLeak.ps1 -Base origin/main
```

- `-Base` は push の起点（既定は現在のブランチの upstream、無ければ `origin/main`）。`<Base>..HEAD` の **全 commit** を見る。履歴ごと公開されるので、途中の commit に入れて後で消した値も対象になる。範囲に commit が 1 つも無いとき（`-Base` に手元の `main` を渡した、など）は何も照合していないので、検証不能（`2`）にする
- 実値の読み込み元（実行時に読み、メモリ上だけで使う。ディスクにもリポジトリにも書かない）
  - `%LOCALAPPDATA%\A0CameraStitcher\` の記録（ID・ハッシュ・run ID・承認参照・サイズ・日付・パス）
  - 同フォルダの原画像と、記録に書かれた書き出し先フォルダ（`exportDirectory`）の写真の EXIF（所有者・シリアル・日付・固有 ID・メーカーノート）、SHA-256、サイズ。読み取りだけで、書き込まない。1 つのフォルダに 2000 枚を超える写真があるときは全部は読めないので、検証不能（`2`）にする
  - レジストリ（Nikon の USB と WPD の機器キー）、登録された所有者。USB・WPD 由来のシリアルは、先頭の 0 を除いた形も照合値にする（EXIF やカメラ画面のシリアルは 0 埋めされていないため）。本体シリアルとして数えるのは、EXIF の BodySerialNumber（A431）・メーカーノートのシリアル・USB と WPD のシリアルだけ。レンズのシリアル（EXIF A435、区分 `exif-lensserial`）と、`&` を含む USB・WPD のインスタンス名（Windows が付けた ID で、シリアルがない機器に付く。区分 `usb-instance`）も照合値にするが、本体の数には入れない
  - 環境（PC 名・ユーザープロファイルのパス）
  - ローカルの照合値ファイル `%LOCALAPPDATA%\A0CameraStitcher\leak-check-needles.txt`（git で追跡しない。UTF-8（BOM 付き UTF-16 も読める）、1 行に 1 値、`#` または全角の `＃` で始まる行と空行は読まない、前後の空白は除く。値の後ろにコメントは書けず、書けない値は「空白のすぐ後ろに `#` がある値」と「全角の `＃` を含む値」（`＃` はどこにあっても止める）。空白なしの半角 `#` は値の一部として読む（`usb#vid_…#…` のようなデバイス名）。区分 `local-list`）。記録にも環境にも無い値（ほかの PC の名前など）を足すために置く。このファイルは記録としては読まないので、コメント行に書いた日付や ID は照合値にならない。記録があるのに、ファイルが無いとき、または空・説明の行だけ・4 文字未満の値だけで 1 件も照合値に足せないときは、既定で検証不能（`2`）にする（空のファイルを置いても通らない。ほかの PC の名前を 1 行に 1 つ書いて置く）。ほかの PC が無い PC だけ、所有者の了承のうえで `-MissingLocalList Warn` を付けると警告を出して続ける（ほかの PC の名前は照合されないので、警告は要約の後にも出る）。`-MissingLocalList` に書ける値は綴りどおりの `Require` と `Warn` だけで、ほかの値は `2`（pwsh の引数エラーにはしない）。既定は `scripts/Test-ReplayFixtureLeak.ps1` の `$script:DefaultMissingLocalList` の 1 か所で決め、`Require` と `Warn` 以外の値が入っていたら `2`。ファイルがあるのに値を 1 件も足せないときだけの扱いは、同じファイルの `$script:EmptyLocalListAction`（出荷時は `Stop`）の 1 か所で決める（`Stop` = ファイルが無いときと同じ、`Warn` = 要約の後に警告を出して続ける）。優先の順は、コマンドラインで明示した `-MissingLocalList Require`（`EmptyLocalListAction` が `Warn` でも必ず止まる）、明示した `-MissingLocalList Warn`（続ける）、`-MissingLocalList` なしのときの `EmptyLocalListAction`（`Warn` なら値の無いファイルは続ける）、最後に既定。出力の `local list (leak-check-needles.txt):` の行は、`not found`・`empty (no value lines)`・`values=<読んだ件数> added=<足した件数> dropped=<捨てた件数> (too short=<4 文字未満>, repeated in the list=<ファイルの中で重複した件数（大文字小文字を区別しない）>), unreadable=<読めない件数>` のどれか。ほかの PC の名前を照合したいときは、`added` を見て確かめる。4 文字未満で外した値が 1 つでもあれば、止めずに、要約の後に警告を 1 行出す。読めない行（制御文字や目に見えない文字（ゼロ幅スペース・行区切り・補助面のタグ文字など。異体字セレクタ・補助面の漢字・普通の絵文字は読める）を含む行、値の後ろに空白（全角・ノーブレークスペースを含む）を置いて書いた `#` のコメントや、空白なしで続けた形も含む全角の `＃`、UTF-8 でも BOM 付き UTF-16 でもないファイル、UTF-32 のファイル（以前は読めたが、今は読まずに止める）。BOM の無い UTF-16 は NUL が入るので制御文字になる）があると、黙って照合から落とす代わりに検証不能（`2`）にする。止まったときの直し方は種類で違う。種類が `invisible or control character` の行は、その行を手で打ち直す（コピーした文字に見えない文字が付いてくる事がある。ファイルを保存し直しても見えない文字は残る）。絵文字を含む名前は、絵文字を除いた部分を書く。`comment after a value` の行は、説明を `#` で始まる別の行に移す。UTF-8 でないファイルと UTF-32 のファイルは、UTF-8 で保存し直す。出力は件数・種類・行番号だけで、値は出さない。読むのは `-SourceRoot` のフォルダの中なので、`-SourceRoot` を変えると既定のフォルダのファイルは読まない
  - `-SourceRoot` を既定の `%LOCALAPPDATA%\A0CameraStitcher\` から変えると、別のフォルダの記録で照合している旨を 1 行出す（パスは出さない）
  - 短い英字だけの名前（4 文字の所有者名など）は、アカウント名と同じ値か一般語（`user`・`admin` など）のときだけ除外し、それ以外は単語境界で大文字小文字を区別して照合する
- 照合範囲: commit メッセージ、作者・コミッタの名前とメールアドレス、各 commit が触るファイルのパス（改名は元のパスと先のパスの両方。`git diff-tree -r -M --name-status`）、追加行、追加行の中の hex と base64 の復号結果（`terminalResultHex` を含む）、`.b64` の復号結果。数字だけの値は、直前の数字がすべて 0 なら別の数字列と見なさない（0 埋めした形も見つかる）。各値は、そのまま・ダッシュ付き GUID・UTF-8 の hex・UTF-16LE の hex・base64 の 3 通りの桁合わせでも探す。ただし 6 文字未満の値は hex と base64 の形を作らず、6〜7 文字の値は base64 の桁合わせの一部を作らない。範囲内のバイナリファイルは一致として報告する。名前が `a0_live_view_map_values.hpp`（組み立ての置き場の configure が書く生成ヘッダ。実測の値が入る）のファイルは、中身にかかわらず名前だけで一致として報告する（区分 `generated-header-name`。どの深さでも・大文字小文字を問わず・改名の元のパスも・merge の解決分も対象。`-IncludeChangedFiles` の三点の範囲でも見る。`.gitignore` では `git add -f` や置き場の外への移動を防げないための補い。値の文字列そのものは針に使わない）。`-IncludeChangedFiles` を付けると、範囲が追加・変更したファイル（`git diff --no-renames <Base>...<Head>` の三点。Base だけが変えたファイルは含めない。`--no-renames` なので、改名と変更を同じ commit でしたファイルも追加として全文を読む）の全文も見る。読むのは HEAD の内容ではなく作業ツリーのファイルで、未コミットの変更を含む（HEAD と作業ツリーが違うとき、HEAD の内容は見ない）
- merge commit: 競合を手で直した分や、merge に足した変更を照合する。自動 merge の結果と、commit した merge の木の差分（`git show --remerge-diff`）を、ほかの commit の差分と同じ規則で読む（追加行・パス・バイナリ・`.b64`）。追加行の区分は `merge-resolution`。解決分が空の merge（競合が無い `--no-ff` など）は自動 merge と同じ木なので、一致を出さない。競合した範囲は親の行ごと解決分に入るので、親から持ってきた行も照合する。その行に公開済みの値が重なると、merge の一致として出ることがある（実値かどうかは人が見る）。merge のメッセージと作者・コミッタは、ほかの commit と同じく照合する。親が 3 つ以上の merge（octopus。git が解決分を出さない）、`--remerge-diff` が使えない git（2.36 より前）、`--remerge-diff` が失敗した場合（終了コードが 0 でも、git が stderr に何か書いたら失敗とみなす）は検証不能（`2`）
- 追加行を正規化した版も照合する: 区切り付きの hex（空白・カンマ・コロン・ハイフン）と `0x`・`\x` の配列を連結して UTF-8・Latin-1・UTF-16LE で復号したもの、JSON の `\u` と `\/`・URL の `%XX`・HTML の `&#NN;` と `&amp;` などの名前付き実体（`WebUtility.HtmlDecode`）を戻したもの、改行と字下げを除いて連結したもの（2 行に折り返した値や、76 桁で折り返した base64 も見つかる）。番地と文字欄が付いた hex ダンプ（`hexdump -C`・`xxd`・`Format-Hex`）は、番地と文字欄を外して続く行をつなげた 1 つの値として復号する。同じ幅で折り返した base64 の行の塊も、前後の行（見出しや囲み）から切り離して 1 つの文字列として復号する
- 画像: 32 バイト以上の hex や base64 の復号結果が画像の先頭（JPEG の `FF D8 FF`、PNG の `89 50 4E 47`、GIF、TIFF、WebP）で始まるときは一致として報告する。下限の 32 は、64 桁・76 桁で折り返した base64 の 1 行（48・57 バイト）より小さい。前後の行と連結すると画像の先頭がずれる場合でも、先頭の 1 行だけの復号結果で見つかる。画像として許すのは、C# の形の検査と同じ条件、つまり SHA-256 が固定した 3 枚（`HardwareReplayJpegContracts.PinnedSha256`）のどれかと一致し、かつ `tests/fixtures/hardware-replay/images/` 直下の `*.jpg.b64` に置かれたものだけ。スクリプトは 3 つのハッシュを `$script:PinnedImageSha256` に写して持ち（C# の試験が 2 か所の一致を確かめる。ダミー画像を作り直したら両方を更新する）、合成画像の注記や大きさでは許さない。それ以外の `.b64` は、画像でも画像でなくても報告する。範囲の HEAD の `tests/fixtures/hardware-replay/images/` 直下にある固定ハッシュの画像と SHA-256 が同じ画像は、JSON などに埋め込まれていても画像の一致から外す（値の照合は続ける。ダミー画像を `*Base64` の欄に入れた試験データで、誤検出に慣れないため）。固定ハッシュの一覧が空か壊れているときは検証不能（`2`）
- 固定ハッシュの一覧の変更: スクリプトの `$script:PinnedImageSha256` に、範囲の commit のどれかが新しいハッシュを足すと、一致として報告する（区分 `pinned-list-changed`）。C# 側の一覧（`PinnedSha256`）は push の前に必須でなく、両方の一覧を同じ commit で書き換えると C# の試験も通るため、スクリプトが自分の一覧の増加を見る。commit ごとに親の版と比べるので、足して次の commit で消しても見つかる。一覧を減らす変更、一覧以外の変更は報告しない。一覧が読めない版（開始行か閉じ行が無い）は `pinned-list-unreadable`、親にスクリプトが無い（または一覧が読めない）ときは足されたものとして扱う。ダミー画像を作り直すなど、増やす理由があるときは、ハッシュが 3 枚のダミーのものであることを確かめたうえで、理由を Issue かレビューに残す
- 出力はラベル（`カテゴリ#番号`）と場所（commit・ファイル・行）だけで、値は出さない。場所に出すパスのうち照合値に当たる部分は `***` にする（パス自体に値が入っていても写さない）。絶対パスと例外のメッセージも出さない（リポジトリ内の相対パス、例外は種類と固定の文だけ。git が失敗しても git の出力は出さない）
- 終了コード: `0` = 一致なし。`1` = 一致あり（push しない。ラベルから、どの種類の値がどこにあるか分かる）。`2` = 検証不能（実値の読み込み元が無い、**本体シリアルの照合値が 0 件**（写真の EXIF からも USB・WPD のレジストリからも取れない）、写真が多すぎて読み切れない、**記録から ID（32 桁・64 桁の 16 進、run ID、承認参照）が 1 件も取れない**、**二台構成の記録（`CAM-A` と `CAM-B`）なのに、本体シリアルの数が記録の本体数より少ない**、needle が作れない、**中身を読めない merge commit**（親が 3 つ以上、または `--remerge-diff` が失敗した）、**照合範囲に commit が 0 件**、**照合値ファイルの読めない行**、**記録があるのに照合値ファイルが無い、または有効な値を 1 件も足せない**（`-MissingLocalList Require`、既定。`-MissingLocalList` の値が `Require`・`Warn` 以外のときも `2`）、エラー）。**`2` は「問題なし」ではない。push しない**
- `-NoLocalSources` は `-SelfTest` の中だけで使える。通常の実行で指定すると `2` で止まる（実値を読まないで「問題なし」にする抜け道を作らない）
- 必要な PowerShell: 7.2 以上（`#Requires -Version 7.2`）。`git show` は `--no-textconv --no-ext-diff` で読み、git の呼び出しはすべて `--no-replace-objects` を付ける（リポジトリの設定や `refs/replace` で、照合が見る中身と push される中身が食い違わない）
- 一致の扱い: 実際の採取日が地の文に出た、などの誤検出はありうるが、実値かどうかは必ず人が見て判断する。実値なら、push 前の自分の commit を作り直して消す（消す commit を追加するだけでは履歴に残る）。誤検出のまま通す場合は、理由を Issue かレビューに残す
- 動作確認: `pwsh -NoProfile -File scripts/Test-ReplayFixtureLeak.ps1 -SelfTest`（架空の値だけの一時リポジトリで、一致する場合・しない場合・検証不能の場合を確かめる。操作 PC でなくても動く）。確かめる項目: パス・改名元・作者欄、`refs/replace`、三点の範囲、記録の ID 0 件と二台構成での `2`、`-SourceRoot` の注記、生成ヘッダ `a0_live_view_map_values.hpp` の名前（作り物の中身の追跡ファイルが、どの深さ・大文字小文字・改名の元・削除・merge の側の commit と解決分・三点の範囲で一致になること。似た名前は一致にならないこと）、位置のパスの伏せ字、0 埋めした数字、ダミー画像のハッシュとパスの一致（固定ハッシュ以外の注記入り小画像・4096 バイトを超える注記入り画像・`images/` 以外の置き場所・注記のない画像が固定の置き場所にある場合の埋め込み、固定ハッシュの一覧が壊れているときの `2`）、改名と変更を同じ commit でしたファイルの全文照合、レンズのシリアルと `&` 入りの USB インスタンス名を本体に数えないこと、パスに入った値の hex 形を出力に出さないこと、hex ダンプ、`&amp;`、前後に行がある折り返し base64、画像の埋め込み、hex・`0x`・UTF-16LE・エスケープ・折り返しの変形、先頭 0 の除去、本体シリアル 0 件で `2`、書き出し先フォルダの読み込み、ローカルの照合値ファイル（値の行が一致になること、コメント行と空行が照合値にならないこと、ファイルが無い・空・値があるの 3 つを出力で見分けること、読んだ値と捨てた値の件数、ファイルが無いとき・空・説明の行だけ・4 文字未満の値だけのときに `Require` で `2`・`Warn` で警告つきの `0`、4 文字未満の値の警告、既定の値や引数の値が `Require`・`Warn` 以外のときの `2`、値の後ろのコメント（全角空白・全角 `＃` を含む）・制御文字・目に見えない文字・BOM 無し UTF-16・UTF-8 でないバイト・UTF-32 で `2`、値の中の `#`・BOM 付き UTF-16・全角 `＃` で始まる説明の行は読めること）、照合範囲が 0 件のときの `2`、短い英字語の扱い、出力にパスが出ないこと、merge commit（競合の解決分に値がある場合・無い場合・競合の無い `--no-ff`、merge だけが足したファイルのパス・バイナリ・`.b64`、親が 3 つの merge と、git の中で失敗した remerge で `2`）
- 実値を持たない PC（CI を含む）では `2` になる。その PC からは push しない
- 見ないもの（既知の限界）
  - 桁区切りのカンマが入った数字（`1,234,567` のような書き方）と、配列に分けて並べた base64（文字列を短く割って複数の要素にしたもの）。復号の前提にしている連続した形ではないので見つからない
  - 空白で区切った base64（data URI の base64 の部分も同じ）と、`%XX` で書いたバイナリ（画像の先頭のバイト列を `%FF%D8%FF…` と書いたものなど）。base64 は連続した 16 文字以上の塊ごとにしか復号せず、区切られた画像は見つからないことがある。`%XX` は文字として戻して照合するが、バイナリとしては復号しない
  - 圧縮・暗号化したデータ（zip・gzip・暗号化した base64 など）。中身を読めないので、値も画像も見つからない。`.b64` 以外の場所に置いた、読めない塊は人が確かめる
  - Git LFS: commit されるのはポインタ（`oid` と `size` の数行）だけで、ポインタの文字列は追加行として照合するが、LFS に送る実体の中身は読まない。LFS で扱うファイルを足すときは別に確認する
  - annotated tag: タグのメッセージとタグ付けした人の名前・メールアドレスは照合の対象外（`<Base>..<Head>` の commit だけを見る）。タグを push するときは別に確認する
  - 署名付きのタグを merge した commit: git はタグの中身（タグ名、タグ付けした人の名前・メールアドレス、メッセージ、署名）を merge の commit の中に持たせる。スクリプトが commit から読むのは本文と作者・コミッタの欄だけで、この部分は読まない。署名付きのタグを merge したときは別に確認する
  - 実測値: 照合するのは、この PC の記録・環境・照合値ファイルから読んだ値と、生成ヘッダの名前だけ。測った数のように形に特徴の無い値は照合値に入らないので、機械では見つからない。人が見る
  - 照合値ファイルに書いていない別の PC の名前: 記録にも環境にも無い値は、照合値ファイルに書いた物だけを照合する。書いていない名前は見つからない
  - merge では、解決分の外にある親の変更は見ない。親の commit が範囲にあれば、その commit として照合する。範囲の外の親の変更は公開済みとみなす
- 自己試験が失敗したときだけは、例外の文とスタックトレース（絶対パスを含む）を出す。自己試験は架空の値だけを扱うので許している。通常の照合では例外の文も絶対パスも出さない

この手順は、変更の中身を問わず、この公開リポジトリへの push の前に必ず行う。Issue・PR に貼ってよいのは、カテゴリ別の件数と exit code だけ。一致の位置（commit・ファイル・行）や絶対パスは貼らない。

## 日付と、すでに公開されている値の扱い

- 日付を一律にずらすのは、時刻の間隔や 5 分の撮影開始スナップショットの期限を壊さず再現するための正規化で、**秘匿のためではない**。ずらし幅を上の表に書いているので、ずらした日付から実際の採取日は復元できる。日付を伏せたい値は fixture に入れない
- `main` に既に公開されている値（実日付・エポック・transaction ID・原画像の SHA-256・サイズ・profile ID・run ID。`docs/CURRENT_STATUS.md`、`docs/FEATURE_VERIFICATION_PLAN.md`、`docs/evidence/phase0/`、既存の試験などにある）は、取り消せない既知の露出として扱う。履歴は書き換えない。fixture にも文書にも再掲・追記しない。新しく足した行にそれらが出ると、ローカル照合が一致として報告する。Issue・PR・commit メッセージも同じ扱いで、PC は別名（例: 操作 PC-1）で書く
- PC 名: #410 で、現行ファイル（`docs/`・`.autodev/`・試験のコメント）に残っていた 4 台分の PC 名を、通常の commit で「操作 PC-1」〜「操作 PC-4」に置き換えた。操作 PC が「操作 PC-1」。置き換える前の履歴には残っているので、公開済みの値として扱う。照合では、操作 PC の名前は環境（`COMPUTERNAME`）から、ほかの 3 台の名前はローカルの照合値ファイル（上の `leak-check-needles.txt`）から読む。別名は読みやすさのための仮名で、**秘匿のためではない**（置き換えの commit の差分から、値と別名の対応は誰でも読める）。値そのものと、別名との対応は、新しく足す行・Issue・commit メッセージに書かない（操作 PC の照合値ファイルのコメント行に写しを持つだけ）
- 現行ファイルに残っている実値の扱い: PC 名は所有者の決定（#248・#410）で上のとおり置き換えた。日付・エポック・transaction ID・ハッシュ・サイズ・profile ID・run ID を通常の commit で合成値に置き換えるかどうかは ※要確認（#248 で未決。人が判断する）

## 元データの出所

操作 PC の app データフォルダに残っていた記録ファイルを、読み取り専用で写して匿名化した。

| 元の記録 | fixture での位置 | 中身 |
| --- | --- | --- |
| 一台撮影（V-1CAM-005 合格、#216 修正後のビルド） | `single-camera/` | Agent の transaction journal、event log、summary、アプリが保存した承認 profile |
| 二台撮影の 1 回目（#221、Failed / CaptureCameraA、シャッター 0 回） | `dual-camera/failed-cam-a/` | pair journal、CAM-A leg の診断 |
| 二台撮影の完了した 1 組（#221、Succeeded） | `dual-camera/succeeded/` | pair journal、CAM-A / CAM-B leg の診断 |
| 二台モードの operator 入力と app の永続状態 | `dual-camera/operator-inputs/`、`dual-camera/recovery-state/` | 承認 profile、identity proof のメモ、完了後の pending snapshot |

使っていないもの: 別の PC で採った 10-05 の一台撮影（この PC に無い）、WPD の camera map と一台用 identity ファイル（機体 ID のハッシュを含む）、保存先設定（ユーザー名入りのパス）、レビュー状態、ロックファイル、撮影した原画像。

## 匿名化規則（置換表）

| 元データの項目 | 識別子にあたるか | 置換 |
| --- | --- | --- |
| 絶対パス中のユーザープロファイル名 | あたる | パスのルートを `C:/a0-replay-fixture/` に置換（以降の相対構成は実物のまま） |
| transaction ID（3 個、32 桁 16 進） | 実機の記録を特定できる | `f231a001…a1`（一台）、`f231b002…b2`（二台 Succeeded）、`f231b003…b3`（二台 Failed）。`f231` で始まる合成値 |
| run ID・hybrid transaction ID・leg の run ID（13 桁のエポック ms を含む） | 撮影時刻を特定できる | `run-231001-1`、`hybrid-tx-231002-3`、`dual-leg-CAM-A-run-231002-2` など連番の合成値 |
| 原画像の SHA-256 とサイズ | 撮影した画像を特定できる | 合成ダミー JPEG（後述）の SHA-256 とサイズ |
| 承認 profile の ID（採取日入り）・承認参照・profile の SHA-256 | あたる | `single-cam-a-fixture`、`app:f231…`、`f231…f1` の合成値（SHA-256 は再計算していない） |
| 日付（`yyyy-MM-dd`） | 採取日 | 一律 278 日戻して 2026-01 内へ。時刻と相互の間隔（5 分の撮影開始スナップショットの期限、180 秒の watchdog など。定義は [二台の撮影にかかわる時間の定義](../../../docs/HARDWARE_CAMERA_AGENT_DUAL_BINDING_V1.md#二台の撮影にかかわる時間の定義)）は実物のまま。再現のための正規化で、秘匿のためではない（ずらした日付は実際の採取日ではない） |
| WPD の機体 ID のハッシュ、シリアル番号、PnP ID、PC 名 | あたる | ファイルごと使わない。fixture に一切現れない |
| カメラ機種名、画像形式、画像サイズ、firmware 欄（`unknown`） | あたらない | そのまま |
| 撮影した原画像 | あたる | 使わない。`images/*.jpg.b64`（下記）に置き換え |

合成ダミー JPEG（`images/single-cam-a.jpg.b64`、`images/dual-cam-a.jpg.b64`、`images/dual-cam-b.jpg.b64`）は 1×1 画素の JPEG の宣言サイズだけを 7360×4912 に書き換え、COM セグメントに「合成画像で写真ではない」と書いたもの（各 700 バイト前後）。アプリの原画像検査（SOI・EOI・SOF のサイズ）を通す最小限の形で、EXIF・撮影情報は持たない。リポジトリには画像ファイルとして置かず、base64 の文字列だけを置く（`.gitignore` が `*.jpg` を除外しているのと同じ理由）。

## 実物と再構成の区別

| ファイル | 区別 |
| --- | --- |
| `dual-camera/*/pair-journal.json` | 実物（匿名化後）。`terminalResultHex` は Agent が書いた terminal result の UTF-8 を 16 進にしたもの。匿名化後の JSON を同じ形式で符号化し直した |
| `dual-camera/*/terminal-result.decoded.json` | 上の `terminalResultHex` を復号しただけの写し（レビュー用）。試験が一致を検査する |
| `dual-camera/*/diagnostics-*.events.jsonl`・`*.summary.json` | 実物（匿名化後）。Persisted 行の bytes・sha256 はダミー JPEG の値 |
| `single-camera/events.jsonl`・`summary.json`・`hybrid-capture-summary.json`・`transaction.json` | 実物（匿名化後）。transaction.json の originalSizeBytes・originalSha256 はダミー JPEG の値 |
| `single-camera/approved-capture-profile.json` | 実物（匿名化後）。実機が返した 9 設定（fileType は未広告、focusMode は不透明値 1）を含む |
| `dual-camera/operator-inputs/*`・`dual-camera/recovery-state/*` | 実物（匿名化後） |
| `single-camera/agent-capture-response.json` | 再構成。Agent は応答の生バイトを保存していないため、実物の transaction.json を `SerializeHardwareCameraAgentResponse` の項目順に並べ直して作った。外側（`requestId` は `req-replay-1`、`resultCode`、`marker`）は合成。C++ 試験が「実物の journal を Agent に読ませると、この応答と一致する」ことを確かめている |

二台の Agent 応答の封筒（`schemaVersion`、`requestId`、`resultCode`）も保存されていないので、試験側が合成する。`result` の中身だけが実物（pair journal の terminal result）。

## 再生時に試験が行う置換

fixture は匿名化した値のまま置き、次の項目だけ試験が差し替える。それ以外のバイトは動かさない。

- transaction ID: アプリが撮影のたびに新しく作る ID に置換（`f231…` → アプリの ID）。原画像の置き場所もその ID のフォルダ
- ルートパス: `C:/a0-replay-fixture/…` を試験用の一時フォルダに置換
- 一台撮影の profile 期限: 準備の検査が実時計と比べるため、期限だけ 2099 年へ置換
- 二台撮影の時刻: 画面（shell）経由の再生だけ、アプリ自身が作る照合時刻・watchdog 時刻に合わせて Agent の応答内の時刻を置換（Agent 自身の時刻間隔は保つ）。ワークフロー直の再生は実物の時刻のまま、時計を固定して流す

## どの試験が使うか

- C#（`tests/m3/OperatorShellTests/HardwareReplayRunner.cs`、`HardwareReplayFixtures.cs`、`Program.cs` 末尾の 1 試験と 1 シナリオ。`--hardware-replay` で単独実行できる）
  - 匿名化の検査（形の検査。上の「形の検査」）。検査が効くことを、規則ごとに架空の値を使った例で確かめる
  - 実物の承認 profile から app の承認処理が同じ設定を作ること、一台撮影の保存（`HardwareSingleCameraViewModel`）、旧配置（`hybrid-tx-` フォルダ）の拒否
  - 二台撮影の Succeeded と Failed を `HardwareDualCaptureRecoveryOnlyWorkflow` と `HardwareOriginalExporter.ExportDualOriginalsAsync`、画面経由（`OperatorShellViewModel` の CaptureRecoveryOnly 保存）に流す
- C++（SDK なし構成の ctest）
  - `tests/dual_hardware_capture_backend_tests.cpp`: 実機の設定が二台のシャッター直前の検査（#222）を通る
  - `tests/hardware_camera_agent_tests.cpp`: 実物の event log・journal・応答と Agent の出力が一致する（#216）
  - `tests/dual_hardware_camera_agent_store_tests.cpp`: 実物の pair journal を読み戻し、同じ terminal result から同じバイト列を書く（#224 の空文字の書式）
  - `tests/wpd_dual_read_only_probe_tests.cpp`: firmware が異なる 2 台でも probe が通る

D810 の既知の性質と、fake の対応箇所の表は `docs/D810_PC_CONTROL_CAPABILITIES.md` にある。
