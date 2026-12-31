# KuniVRCPhotEditor 開発ガイド

[概要](../README.md) ｜ [利用ガイド](USER_GUIDE.md) ｜ [簡易手順](../Stable/readme.md)

v0.31.0の変更・保存仕様と確認範囲は[GUI改修実装記録](GUI_REDESIGN_IMPLEMENTATION.md)を参照してください。対象限定 --gui-redesign-test はDebug EXEから個別実行します。5カテゴリ×2テーマ×右／下×960×540の20組とプリセットの保存・復旧を確認し、結果はEXE配下 self-test-data/gui-redesign-result.txt に記録します。build.cmd Release Test の全体試験へ自動追加していません。全回帰・性能計測は別途指示時のみです。

v0.31.1は境界ドラッグの配置後、描画抑制の外で親／子を同期再描画する対象修正。個別確認は --splitter-redraw-test。結果はDebug EXE配下self-test-data/splitter-redraw-result.txt。前面化できない環境では同期メッセージによる経路確認へ限定し、実入力・可視残像の改善確認とは区別する。[改修案と反映状況](SPLITTER_REDRAW_FIX_PLAN.md)。

試験の対象選び、合格条件、計測する指標は[テスト項目一覧](TEST_CHECKLIST.md)を参照してください。

v0.31.2の対象確認はDebugの `--display-reuse-test` を個別実行。仮一覧の画像要求抑止、検索→分類のソート1回、表示済みスロット再利用、画像変更・古い結果・取消を確認する。ログはself-test-data/display-reuse-result.txt。[実装記録](DISPLAY_REUSE_IMPLEMENTATION.md)。全体試験には自動追加していない。

現行ソースはv0.35.0、最新のStable収録版はv0.34.2です。初の正式版は保留中です。[リファクタリング案](REFACTORING_PLAN.md) · [候補版の移行確認記録](UPDATELOG.md#v100候補)

起動時の `--` オプションは一度だけ判定します。未認識のオプション、引数の過不足、必須引数の空欄は、設定読込み前に終了コード2と診断を返します。個別試験オプションとログ名は試験対応ビルドで維持します。

配布用Releaseは試験本体と試験専用引数を含みません。個別試験にはDebug、または `build.cmd Release TestBuild` で生成する最適化済みの `x64/Release/KuniVRCPhotEditor_vN.M.X-tests.exe` を使います。`verify.cmd Release` は試験用EXEを選びます。試験用Releaseの製品名は `KuniVRCPhotEditor Test` です。自己更新とマイリスト画像デコードに使う内部コマンド、および画面から使うOCRのテストキャプチャは配布用にも含まれます。

人物記録の設定画面と監視・バックアップだけを確認するときは `--recording-settings-test` を使います。ジャーナルの容量超過や復旧は `--stage3-journal-test` で確認できます。

上書き中断時の原本と記録の保全は `--overwrite-recovery-test` で確認できます。隔離した試験フォルダーで子プロセスを終了させ、記録確定直後、原本改名直後、編集ファイル移動直後の状態を確認します。

v0.34.6以降の開発用試験は毎回 `self-test-data/r-<PID>-<時刻>` に隔離します。古い試験記録に出てくる固定パスは当時の配置です。EXEの標準出力は今回のフォルダーを返し、詳細ログと `test-result.txt` がそこに保存されます。結果は成功0、失敗1、試験全体のスキップ3です。明示的なパスを受け取る `--stage3-evaluate` の詳細レポートは指定先に出力します。

`verify.cmd` は起動ごとに返されたフォルダーから今回のログを読み、終了コードと結果を確認します。外部アプリ・ネット接続を伴う確認は該当するオプションで明示的に実行します。既設のWindowsフォトがない環境で `--photos-test` を実行すると、理由を記録してスキップします。

サムネイル上限・メモリ警告の対象確認はDebugの `--thumbnail-limit-test` を個別実行します。ログは `self-test-data/thumbnail-limit-result.txt` です。[判定条件と確認範囲](THUMBNAIL_LIMIT_AND_MEMORY_PLAN.md)

従来GUIの対応表：[GUI刷新の操作・移設対応表・確認範囲](GUI_RENEWAL_IMPLEMENTATION.md)。変更対象の簡易確認は`--shell-ui-test`。詳細計測や全回帰は含みません。

別途ユーザー指示による[v0.23.1の実測と過去比較（2026-12-12）](APP_RUNTIME_COMPARISON_2026-12-12.md)を実施。Release v0.23.1で実写真823枚と既存専用ベンチを確認した。823件のマイリスト登録時刻幅4.374→6.409秒、高／最高の直接デコード約16ms増などを追跡候補として記録。全体の一覧処理時間は標準・最高で短縮、高で同等。実操作の観察上限と内部計時、保持状態によるRAM差を区別し、全機能・長期負荷の保証にはしない。

サムネイル空白修正の対象確認は`--thumbnail-recovery-test`。本番設定のLoadSettingsを通さず、EXE/self-test-data/thumbnail-recovery-*に隔離する。720枚のPNG／JPEG／WebP＋不正PNGでA／B各3往復、旧結果と新要求の競合、登録3段階の失敗・再試行・打切りを確認する。Debugで103項目ALL PASSED、ネイティブの選択状態を含む復帰と保存画面を確認。[実装・確認条件](THUMBNAIL_RECOVERY_IMPLEMENTATION.md)。全回帰・詳細性能計測ではない。

画像アプリ起動はWindowsフォト→既定アプリ→指定EXEの段階方式。設定はData/settings.jsonのimageViewerセクションへ統合し、ジョブにEXEをスナップショットしてワーカーへ渡す。起動失敗時の設定はUIスレッドで開き、同じ画像でEXE段階だけを再試行する。[仕様と初期案の置換](PHOTOS_LAUNCH_FALLBACK_PLAN_2026-12-12.md)。Debugの対象限定`--image-viewer-launch-test`は36項目ALL PASSED。差替え関数による分岐と隔離設定・ダイアログを確認し、実インストール済みアプリを起動する組合せ試験や全回帰は行っていない。

ディスクキャッシュ＋ABの共有容量はx64で最大16 GiB。初期値2 GiB・旧保存値・保存形式は維持する。容量候補／読込み／バックエンドの定義はCacheCapacity.hを共用。対象確認`--cache-capacity-test`はLoadSettingsより前に分岐し、EXE/self-test-data内で設定ファイル往復、旧設定引継ぎ、4／8／16 GiBへの変更と既存キャッシュの再開、上下限を確認する。v0.22.0のDebugで34項目ALL PASSED。大容量の実体は作成せず、ダイアログの実操作・満杯時性能・全回帰は対象外。

MDB表示切替・低優先度構築の対象確認は`--mdb-scheduling-test`。要求世代、画像単位トランザクション、背景待機／再開・前景結果再利用を確認する。詳細計測・全回帰は行わない。[実装仕様と確認範囲](MDB_BUILD_SCHEDULING_IMPLEMENTATION.md)。

GUI整理前の資料：[v0.17.0の画面・ダイアログ機能一覧と呼出し階層（2026-12-06）](GUI_FUNCTION_MAP_2026-12-06.md)。

アプリのC++ソース・ヘッダー・リソース定義は `Src` に格納しています。ソリューション／プロジェクトとビルド用スクリプトは直下、アイコンは `Assets`、外部ライブラリーは `third_party` にあります。

開発時のビルド用フォルダーは標準の `x64/Debug` と `x64/Release` だけを使用します。新機能追加・改修はDebugでビルドし、変更箇所の最低限の確認を済ませてからReleaseへ反映します。別名の検証用ビルドフォルダーや、別の出力先を指定するOutDir／IntDirは使用しません。

配布用ZIPと対応するSHA-256チェックサムの作成・`Stable/` への格納は、ユーザーが明示的に指示したときだけ行います。

機能追加・改修時のテストは変更箇所の最低限に限定します。全体テスト・全回帰・詳細計測・広範な反復試験は、ユーザーから指示がある場合のみ実行します。ビルドや対象確認に失敗した場合は修正に必要な再確認を行います。

VS2022でリポジトリ直下の `KuniVRCPhotEditor.sln` を開き、Debug／x64を選びます。Ctrl＋Shift＋Bでビルド、Ctrl＋F5で起動します。

`build.cmd Debug` と `build.cmd Release` でx64を生成します。出力は構成別に `x64\Debug` と `x64\Release` 配下の `KuniVRCPhotEditor_vN.M.X.exe` です。ディスクキャッシュの起動時走査と、手動追加・共有・AB保存の集計中の動作は `--disk-startup-test` で確認できます。索引の再利用、差分、破損からの復旧は `--disk-index-test` で確認できます。build.cmdはこの開発PCのVS2022 Community配置を使用します。

全体テストの指示がある場合に使用する `build.cmd Release Test` は、試験用Release x64をビルドした後、`verify.cmd` を呼び出します。マイリスト（処理・UI）、サムネイルキャッシュ、キャッシュ交換（処理・UI）、自己試験、UI試験、即時終了試験（3回）を実行します。第3引数に `Photos` を指定した場合は、最後に `--photos-test` も実行します。Debugも同じ範囲です。

次の対象限定試験は、ビルド済みEXEに引数を付けて個別に実行します。

| 引数 | 既存のRelease x64確認結果 |
| --- | --- |
| `--viewer-polish-test` | v0.25.0で14項目成功。色設定の保存、狭幅時のシンプル表示、通常閲覧のスライドショウ、カテゴリ切替、MDB自動登録率を確認。 |
| `--folder-refresh-test` | v0.24.0で18項目成功。通常間隔の確定・保存、追加表示、検索・MDB分類、移動時の結果破棄を確認。記録状態は模擬。 |

`--viewer-polish-test` はまず `x64/Debug` のEXEから実行し、その配下の `self-test-data` へ試験用データとログを保存します。`--folder-refresh-test` はEXE配下の `self-test-data/folder-refresh-*` に保存します。両試験の既存記録では、性能・実VRChat・全回帰は未確認です。[確認結果の履歴](../work_logs/KuniVRCPhotEditor_history.md) ｜ [フォルダー自動更新の設計と運用条件](FOLDER_AUTO_REFRESH_PLAN.md)

統合キャッシュ設定の画面仕様、容量単位、無効化・再有効化の動作は[統合仕様](CACHE_SETTINGS_PLAN.md)を参照してください。v0.6.12の既存記録ではDebug／Releaseビルド、観測・設定移行・v062統合設定・キャッシュ・MDB対象試験、各3回終了試験が成功しています。全体UI・実環境の大量データ移行は未検証です。詳細は[引継ぎ履歴](../work_logs/KuniVRCPhotEditor_history.md)を参照してください。一覧サムネイルはメモリ、ディスク、原画像の順に取得します。通常のディスク追加条件と明示的な［キャッシュする］の条件は[利用ガイド](USER_GUIDE.md#オプション注意点)に記載しています。

- [既存MDBの互換性・0表示調査（2026-12-11）](MDB_COMPATIBILITY_INVESTIGATION_2026-12-11.md)
- [MDBが削除・初期化される条件（2026-12-11）](MDB_DELETION_CONDITIONS_INVESTIGATION_2026-12-11.md)
- [更新履歴](UPDATELOG.md)
- [v0.23.1 動作・メモリ計測と過去比較（2026-12-12）](APP_RUNTIME_COMPARISON_2026-12-12.md)
- [v0.15.0 実写真823枚・全体動作とメモリ計測](APP_RUNTIME_MEASUREMENT_2026-12-04.md)
- [MDBリサイズの計測・Release版比較](RESIZE_SORT_MEASUREMENT_2026-11-29.md)
- [可変UI・並べ替えの性能調査計画](RESIZE_SORT_PERFORMANCE_PLAN.md)
- [複数PC間のキャッシュ・MDB流用調査](MULTI_PC_CACHE_REUSE_STUDY_2026-12-03.md)
- [閲覧要件](VIEWER_REQUIREMENTS.md)
- [メタデータ編集・保持方針](STAGE2_IMPLEMENTATION.md)
- [人物記録・OCRの実装状況](STAGE3_IMPLEMENTATION.md)
- [Stage4：今後の機能・検証計画](KuniVRCPhotEditor_Stage4.md)
- [Stage5：MDB・写真カテゴライズ仕様](KuniVRCPhotEditor_Stage5.md)
- [v0.5.8：ID・表示名対応表／Import・Export仕様](V0.5.8_PLAN.md)
- [v0.5.9：選択画像から対応表への反映](V0.5.9_PLAN.md)
- [第三者ライセンス通知](THIRD_PARTY_NOTICES.md)
- [Stable向け簡易手順](../Stable/readme.md)

## UI継承・実装後確認の規則

新規画面は、通常閲覧画面のデザイン・配色・操作体系・コンポーネントを原則継承する。画像一覧、サムネイル描画／キャッシュ、テーマ、メニュー、ステータス表示を優先して再利用し、独自のUI部品を必要以上に新設しない。

実装後の機能試験は変更箇所の最低限に限定する。詳細な計測、広範な回帰、反復試験は、別途ユーザーから指示された場合のみ実施する。個別に指定された画面比較等は実施し、失敗や修正に伴う必要な再確認は行う。

## 版管理

版番号の更新条件は[版管理規則](VERSIONING_RULES.md)に従う。次回の製品改修から適用し、既存の採番は維持する。

## 主な保存先

以下はEXEの配置フォルダーを基準とする標準保存先です。

| データ | 保存先 |
| --- | --- |
| 閲覧・観測・OCR・記録設定 | Data/settings.json |
| メタデータキャッシュ | Data/MetadataDB |
| ディスクサムネイル | Data/ThumbnailDiskCache |
| 観測イベント | Data/observation-events.txt |
| ID・表示名対応表などの管理JSON | Data配下の用途別ファイル |
| プリセット背景の管理コピー | Data/UiPresets（設定と参照を確認して不要コピーのみ整理） |
| 背景画像の管理コピー | EXE配置フォルダー直下（直近3件の保持ルール） |
| 写真のAB_バックアップ本体 | autobackup（v0.6.13以降の新規作成分）。旧保存分は元写真側に残り、明示移行で切替 |

旧MetadataDB・ThumbnailDiskCacheとObservation/events.txtは移動前後の識別情報を照合して切り替えます。競合・使用中・アクセス不可時は旧保存先を固定して利用し、次回起動で再判定します。新旧を自動上書き・結合せず、キャッシュ設定のタイトルへ旧保存先の利用を通知します。設定の移行条件は次節を参照してください。独立した色設定ファイルは作成せず、settings.jsonのobservationColorsへ標準／ナイト各10行の#RRGGBB配列を保存します。v0.6.11～12のData統合では写真バックアップや背景画像の管理コピーは移動しません。v0.6.13の新規ABはautobackupへ保存し、共有上限を適用します。

## 設定ファイルの配置（v0.6.12）

標準保存先はEXE配下のData/settings.json。旧EXE直下のsettings.jsonは起動時に移行し、閲覧・観測・OCR・記録設定を同じファイルで保持する。移行先が既に存在するなどの競合時は旧設定を保全して利用し、保存先統合の警告をキャッシュ設定のタイトルへ表示する。新旧を自動上書き・結合しない。Dataが重複して入れ子にならないよう、他のデータ保存先はアプリ基準フォルダーから求める。

## 画像エクスポートの検証

`--export-test`はself-test-dataへPNG／WebPの合成配置を作り、ZIP／フォルダーのバイト保持、同名・重複、CRC、上限判定、キャンセル、競合保全、右クリックと進捗を検査する。ZIPはImageExport.cppで非圧縮格納し、追加DLLは不要。ZIP64は未対応。[仕様と検証記録](IMAGE_EXPORT_PLAN.md)参照。

## 7-Zip連携

SevenZip.cppで既存settings.jsonのexportセクションへ設定を保持し、パスワードは起動中のメモリのみで管理する。標準入力パイプで渡し、コマンドラインへ含めない。起動した子プロセスは専用Jobで終了管理する。`--sevenzip-test`は本開発環境のE:\UserApplications\7-Zip\7z.exeを使い、合成画像・設定をself-test-dataで検証する。[設定仕様・検証記録](EXPORT_SETTINGS_PLAN.md)参照。

## サイドビュー・設定画面の対象検証（v0.6.16）

`--side-refresh-test`で下部プレビューの追従、MDB切替時の観測選択、全配置の外側スクロール非表示とログのホイール、フォントの色見本・無効入力・最小サイズ・固定フッター・フォーカス追従、エクスポート設定の配色を検査する。合成データと画像はself-test-data内へ保存する。既存の観測・サイドビュー・フォント・7-Zip対象試験も使用する。実施結果と未検証範囲は[改修記録](BOTTOM_SIDEVIEW_FONT_PLAN.md)を参照。

## 自己更新の検証

SelfUpdate.cppの更新専用モードは通常設定の読込みより前に分岐します。更新後の--updated起動は通常の設定移行・常駐・観測自動開始の対象です。--self-update-testはEXE/self-test-dataだけに親・ヘルパー・新版の専用コピーを作成し、実プロセス間で導入・起動確認・復旧を検査します。結果はself-test-data/self-update-result.txtへ保存します。

公開Stableを用いた実更新と、専用コピーの試験を区別します。試験のためにStableや本番設定を差し替えないでください。

## サムネイルキャッシュ（v0.10.0）

--thumbnail-cache-testは本番設定の読込み前に分岐し、self-test-dataだけを使用する。原画像SHA照合、同名同サイズ同時刻の別内容拒否、RAM単独再利用、旧形式、再起動時索引、4ワーカー、Clear世代、破損拒否、設定往復、拡縮前後の画素一致を検査し、温キャッシュの処理中央値を記録する。--disk-options-testは設定と実ワーカーのRAM／ディスク再利用・重複保存防止も検査する。詳細と結果は[性能改修記録](THUMBNAIL_CACHE_PERFORMANCE_PLAN_2026-12-03.md)へ記載する。

.dtcの旧magic 0x31435444は従来どおり画素SHAを検証する。新magic 0x32435444はキーの直後に原画像SHA32バイトを加え、ヘッダーSHAはその32バイト＋PBGRA画素を検証する。ファイル名・パスキーは従来と共通。原画像を保護してハッシュと生成を行う場合だけ対応情報を登録し、旧画素へ後付けしない。名前＋サイズの索引は保存ファイルから再構築し、専用の外部索引ファイルを増やさない。キャッシュは再生成可能な派生データで、新版は旧形式を読める。

ディスクGetはio下でファイルハンドルと項目世代を取得してから、読込みとSHAを排他外で行い、返却前に項目・設定世代を再確認する。利用時刻はLRUへ即時反映し、ファイルへの反映は背景で約250ms単位に集約する（通常終了時も反映）。メモリGetは共有された不変画素を保持してから排他外でコピーする。返却Pixelsは独立したままとする。

## 初期設定（v0.10.1）

アプリ初期値はViewerSettingsの定数を正とし、ランタイムの初期状態とJSON省略時の補完にも用いる。ディスクON・共有2GiB・60分以内に2回・AB表示OFF。保存済みの明示値は変更しない。--initial-theme-test内で新規／version 1～4の省略・明示設定／保存往復／その他初期値の維持を検査する。UI回帰試験の既存OFF・512MiB等の設定は、保存済み利用者の条件を検査する専用fixtureとして維持する。

2026-12-03：Debug／Release x64のビルド、初期設定対象・自己試験、各3回終了試験が成功。製品版0.10.1／ファイル版0.10.1.0／正式EXE名を確認。各EXE/self-test-data/initial-defaults-v0101-result.txt、result.txt、build-v0101.logへ記録。本番のsettings.jsonやユーザー画像は変更していない。


## v0.11.0 キャッシュ移送

`CacheExchange.cpp`が専用SQLite形式／単一エントリーZIP、全体検証、相対パスと原画像SHA照合を担当し、`CacheExchangeUi.cpp`が非同期の進捗・中止・モーダル終了を管理します。保存元は固定スナップショット、取込み先は既存APIでローカル登録します。MDB補助表`photo_content`は既存`photos`の外部キーで削除に追従し、既存7列とuser_version=1を維持します。日時位置はSHAと一緒に保持し、取込み先の日時だけを補正します。

`--cache-exchange-test`は重複排除・異なる保存先・SHA不一致・容量・破損・既存保持・中止を検証し、`--cache-exchange-ui-test`はライト／ナイト、10pt／24pt、最小サイズ、非同期操作と終了を確認します。結果はEXE配下self-test-dataの`cache-exchange-result.txt`／`cache-exchange-ui-result.txt`です。形式・制限・未検証範囲は[実装記録](CACHE_EXCHANGE_IMPLEMENTATION.md)参照。


## v0.12.0 マイリスト

MyListStore.cppが専用DB・原寸キャッシュ・復旧、MyListMemory.cppが共通RAM予約と縮小デコード、MyListDecodeProcess.cppがJob制限付きデコード子プロセス、MyListArchive.cppがZIP64／manifest・取込み検証、SevenZipStream.cppがテキスト・バイナリ・診断の分離、MyListUi.cpp／MyListBulk.cppが管理・再生・一括指定を担当する。主な保存先はData/MyListsで、共通設定はsettings.jsonのmylistへ集約する。

`--mylist-test`はコア・復旧・ZIP・導入済み7-Zip連携を、`--mylist-ui-test`は管理・再生・分離・一括指定・統合キャッシュ設定を試験する。結果はEXE配下self-test-dataのmylist-result.txt／mylist-ui-result.txtへ保存する。専用ワーカーの`--mylist-decode-worker`はアプリ内部用で、出力先をEXE配下の専用stage（試験時はself-test-data配下）に限定する。[詳細](MYLIST_IMPLEMENTATION.md)

<a id="image-decode-v0141"></a>

## 画像読込みの共通化（v0.14.1）

`Src/ImageDecode.h`／`.cpp`を入口とし、ファイルのヘッダー確認・出力寸法・予算適合・キャンセル／世代確認・失敗種別を共有する。PNG／JPEGはWICの遅延Frame→Fant→32bpp PBGRA、WebPは既存libwebpの静止縮小／合成先頭フレームを使用する。libpng／zlibは追加していない。

一覧・通常プレビュー・原寸表示・背景・キャッシュ移送は`Load`、既存WIC Frameの互換入口は`FromWicFrame`、埋込みUI素材は`LoadMemory`。メタデータだけの要求は画素を生成しない。JPEGの情報取得と画素生成には同じWIC decoder／frameを再利用する。OCRのウィンドウキャプチャ、メタデータ編集／再保存はこの改修の対象外。

| 形式 | 作業量モデル（出力とは別） |
| --- | --- |
| 通常PNG | `min(元画素数×8, max(16MiB, 元画像幅×64bytes))` |
| Adam7 PNG | 従来の保守的な`元画素数×8` |
| JPEG | `1MiB＋元画像幅×64bytes` |
| WebP | 入力全体＋元画素数×12、総量は入力容量×3以上 |

出力は最大指定寸法以内・拡大なしの幅×高さ×4bytes。残量に応じて出力寸法を半減し、それでも作業量が入らなければ設定不足とする。通常8K（7680×4320）PNGはFHDで23.91MiB、WQHDで30.06MiB、4Kで47.64MiBの論理予約。これは実測した全アプリRAM／ハード上限ではない。WIC内部の割当はOS・入力に依存し、大きいメタデータ等で実確保に失敗する可能性は残る。

マイリストの前景・先読み、一括参照、参照先変更、ZIP検証／復旧は共通見積りから必要量だけRAM予約を得る（子プロセスの最低予算1MiB）。親UIはソース保持と予約を所有し、画素をmoveで受け取る。先読みの残量半分ルール、通常表示64M画素／WebPアニメ16M画素の上限、マイリストの予算基準、マイリストの黒背景は維持。設定不足・実確保失敗・不正入力・非対応・中止・IO・コーデック失敗を区別し、子プロセスの私有出力も構造化して伝達する。設定増加を促すのは設定不足のみ。Jobのプロセス制限は引き続き予算＋128MiBの実行基盤余裕で、共有画像RAM予約とは区別する。

GPU転送後のRAMはGDI代替描画・デバイスロスト再生成に使用するため保持する。原画像・メタデータ、保存／キャッシュの外部形式、キャッシュキーは変更しない。通常PNGの小さい出力にも原寸2枚分を一律要求していた判定を修正したもので、コーデックそのものを高速化した結果ではない。

専用検証は`--image-decode-test`。設定読込み前に実行し、EXE配下self-test-dataの一意なフォルダーだけへ生成する。8K RGB／16bit RGBA／Adam7、FHD／WQHD／4Kの旧WIC実装との画素一致、300MB共有設定・30MiB以内の子プロセス表示、出力縮小、CRC不正・不足・中止、最小予算、8K画像の参照先変更／ZIP取込み、WebP既存回帰を確認する。最新の試験記録は引継ぎ履歴を参照。別OS・実GPUロスト・全PNG形式／巨大メタデータの網羅は未検証。

### v0.14.1の検証結果（2026-12-04）

Debug／Release x64のビルド、製品版0.14.1／ファイル版0.14.1.0、専用`--image-decode-test`が成功した。生成8K RGBのFHD／WQHD／4K、16bit RGBAとAdam7のFHDは旧WIC Fant/PBGRAと画素一致。64MiB共有枠で8Kの参照先変更・ZIP検証／取込みが成功し、通常PNGの作業量判定が経路間で一致することを確認した。通常RGBの30MiB以下の子プロセス表示、300MB共有設定、最小予算、CRC破損、構造化した不足・中止も成功した。

両構成で`--mylist-test`、`--mylist-ui-test`、`--thumbnail-cache-test`、`--cache-exchange-test`、`--cache-exchange-ui-test`、`--export-test`、`--disk-options-test`、`--mdb-test`、`--backdrop-test`が成功し、`--shutdown-test`は各構成3回成功した。WebP静止のlossy／lossless・alpha・アニメ合成先頭フレーム・破損・LRUは画像専用試験から既存試験を実行して成功。全体UI試験は実施していない。

全自己試験`--self-test`は両構成ともバックアップのごみ箱整理検査（`backup cap recycles oldest managed files and preserves changed or unmanaged files`）で停止した。Debugの変更前v0.14.0も新しいoverwrite-testsフィクスチャで同じ失敗を再現した。画像処理変更前からの失敗であり、今回の全自己試験を成功扱いにはしない。原因確定・バックアップの修正は未実施。比較ログはDebug/self-test-dataのimage-decode-selftest-v0140.txt／v0141.txt、Release/self-test-dataのimage-decode-selftest-v0141.txt。

Releaseの私有デコードワーカーを直接起動してPeakPagedMemorySize64／PeakWorkingSet64を標本取得した。下表は**プロセス全体の観測ピーク**で、作業用の論理予約や親UIを含む全アプリRAMとは異なる。10ms待ち＋PowerShell取得時間を伴い、数～数十標本の各1回測定。終了直前のピークを取り逃す可能性がある。時間は起動・デコード・SHA・私有画素ファイル出力までを含み、純デコード時間やUI応答時間ではない。

| 入力／表示 | 予約MiB | 観測ピークコミットMiB | 観測ピークWS MiB | プロセス所要ms |
| --- | ---: | ---: | ---: | ---: |
| 合成RGB8／1920×1080 | 23.91 | 10.96 | 18.50 | 174 |
| 合成RGB8／2560×1440 | 30.06 | 17.27 | 24.71 | 191 |
| 合成RGB8／3840×2160 | 47.64 | 35.13 | 42.38 | 232 |
| 合成RGBA16／1920×1080 | 23.91 | 12.61 | 18.93 | 683 |
| 合成Adam7 RGB8／1920×1080 | 261.04 | 58.55 | 66.04 | 227 |
| 実写真コピーRGB8／1920×1080 | 23.91 | 10.94 | 18.51 | 333 |
| 実写真コピーRGB8／2560×1440 | 30.06 | 17.25 | 24.70 | 385 |
| 実写真コピーRGB8／3840×2160 | 47.64 | 35.13 | 42.39 | 422 |
| 合成Adam7 RGBA16／1920×1080 | 261.04 | 139.50 | 145.55 | 1487 |

生データはRelease/self-test-dataのimage-decode-process-measurement.csv／image-decode-photo-measurement.csv。小さい基準画像は初回標本前に終了しピークを取得できなかったため、差引きによる作業メモリの算定は行っていない。実写真コピーの3解像度とAdam7 RGBA16のFHDは、前回診断で保存した旧WIC出力ともバイト一致し、入力SHA不変を確認した。ユーザー原画像・本番設定・Stableへ書き込んでいない。別OSでのモデル妥当性、大量の連続再生、前景・先読み・旧フレームを含む親UIの定常RAM再測定は未実施。

<a id="performance-v0150"></a>

## パフォーマンス設定（v0.15.0）

### 実装契約

- `Performance.cpp`：Windows APIによるアクティブな物理コア／全グループの論理数取得、モード上限、優先順位付きの共通入場制御、実行／待機／RAM待ちの状態を管理する。物理取得失敗時は保守的に1、論理取得失敗時はhardware_concurrency／最低1へフォールバックする。
- `PerformanceUi.cpp`：設定ダイアログ、適用・保存・取消し、ワーカーの追加と上限外ワーカーの待機、専用UI試験・ベンチマーク。既存ワーカーを毎回破棄せず、上限を増やすと追加し、下げると新規取出しを停止する。OSスレッドの生存数と同時実行数は区別する。
- 保存は従来の統合`Data/settings.json`内の閲覧設定に`performanceMode`（0／1／2）を追加。省略時は0。CPU数は保存せず起動先で再取得する。設定保存に失敗した場合はモードを反映しない。保存データの形式・既存項目を破壊しない。
- 入場単位は画像処理1件。通常ファイル読込み／既存Frame経由／キャッシュ読込み、背景、移送の画像検証、マイリスト子プロセスが共通の上限を使う。子は親の1枠で数え、子側で二重取得しない。信頼済み埋込みUI素材、メタデータ編集・保存、監視、OCRエンジン、DB専用処理・コーデック内部スレッドは対象外。
- 既存RAMプールを拡張し、予約を一時使用と表示保持に区別する。入場に必要なRAMが他の一時処理で使用中なら待機し、RAM待ちで並列枠を占有しない。画像の出力・UI受渡し待ちも予約を保持する。表示へ渡したものは保持枠へ移し、解放・設定変更で待機者を通知する。最小1件分も保持枠差引き後に入らない場合は既存のBudget失敗とする。
- 通常RAMキャッシュにコピーする画素は出力側の予約を共有しない。キャッシュの容量計算と出力予約を分け、動的な残容量変更ではキャッシュ世代を毎回無効にしない。明示的なRAM設定変更では従来の無効化を維持する。
- 優先順位は選択・ユーザー操作、表示範囲、画面外、先読み。上位要求が待機していれば実行可能な上位を先に入れる。走り始めたWIC CopyPixelsを強制中断せず、中止確認地点と結果破棄で対処する。画面外になった一覧画像には中止フラグを通知する。永続的に表示保持された画像が作業領域を圧迫する場合は、際限なく待つ代わりに不足として扱う。
- 前景・表示範囲は通常、背景・先読みはBELOW_NORMALのCPUスレッド優先度。マイリストの背景デコード子にもBELOW_NORMAL_PRIORITY_CLASSを渡す。プロセス全体を高優先度へ変更せず、アフィニティも指定しない。OSのI/Oスケジューリング優先度は変更しない。
- 上限減少時は稼働中を継続するので、一時的に新上限を超えることがある。新規開始は現稼働数が新上限を下回るまで待機する。終了時には入場待ち・RAM待ち・仕事待ちの全てを解除し、既存の終了joinへ合流する。

### 検証方法と制限

`--performance-test`は設定読込み前に、CPU上限、旧設定、保存往復、共通上限、前景優先、RAM待機／中止／不足、低RAMでの並列削減、稼働数を超える上限引下げ、終了解除を試験する。生成8K PNGを48個の別パスへ複製し、アプリキャッシュを通さない3モード×3回の読込みも記録する。出力はEXE/self-test-dataの一意なperformance-{GUID}配下のみ。

`--performance-ui-test`は専用設定・通常／ナイト画面・適用／保存／取消しを確認し、上記フィクスチャを使って一覧49枚（元の生成PNGを含む）を3モード各3回ロードする。毎回アプリのRAMキャッシュを消し、ディスクキャッシュはOFF、原画像を事前走査してWindowsファイルキャッシュを温間に揃える。RAM設定512MB（488.28MiB）、サイドビューOFF、1180×800、10pt。`--performance-dialog-test`は画面確認だけの再検査用。試験用ファイル以外を変更しない。

全件完了は一覧49枚の登録完了と対象画像処理の終了、初回は最初のサムネイル登録まで。UI遅延は25ms間隔で投稿する専用メッセージの処理待ち時間で、実際の入力操作の完了時間ではない。GetTickCount64の時間分解能の影響を受ける。CPUは本体プロセス時間を24論理全体で正規化。今回の一覧処理は子プロセスを使わない。RAMは本体PrivateUsage／WorkingSetSizeの標本最大。画像用の論理予約と全アプリRAMは区別する。

プロセス読込み転送量と、PDHのPhysicalDisk(_Total)読込みbytes/secを取得する。後者は他プロセスのI/Oも含み、画像ファイルだけの物理読込み速度ではない。取得失敗は-1。温間条件ではほぼ0であり、SSD／HDD／NAS帯域の評価には使えない。再起動後等の冷間条件、混在実写真、別CPU・Windows 10の64論理超グループ環境、他アプリ同時負荷、実高DPIは未測定。アフィニティを変更しないため、Windows 10の単一グループ制約下では取得した全論理数を同時に活用できる保証はない。

### Releaseの温間計測（2026-12-04）

物理12コア／論理24。このPCの同一49枚、各3回。中央値を基本とし、RAMは3回の標本最大値。生成写真の条件に限った結果であり、一般のフォルダー速度への保証ではない。

| モード | 上限／観測最大 | 全件完了ms | 初回ms | CPU平均% | Private最大MiB | WS最大MiB | UI遅延p95の中央値ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 標準 | 4／4 | 1063 | 141 | 14.07 | 47.70 | 47.08 | 16 |
| 高 | 12／12 | 469 | 141 | 33.18 | 50.63 | 50.13 | 16 |
| 最高 | 24／24 | 422 | 203 | 55.85 | 57.68 | 56.61 | 16 |

プロセス読込み転送量は各回約35.54MB。システムディスク読込み中央値は標準約0.047MB/s、高0、最高約0.072MB/sで、主にファイルキャッシュから供給された条件。RAM待ちの観測最大は全モード0。最高では並列枠待ちが最大24件あった。

全件処理時間の中央値は、標準に対して高で約56%、最高で約60%短縮した。一方、最高の初回表示は標準141msから203msへ遅くなった。UIプローブp95は各モード中央値16msで、UI停止やRAM待ちの増加を示していない。原画像供給が温間で、RAM待ち0・CPU負荷増加・単体読込みベンチでも初回が遅くなる点から、同時デコード開始時のCPU競合・コーデック初期化／内部処理の競合が候補と推測する。関数別の待ち時間／ハードウェアカウンターまでは取得しておらず、原因を確定した記述にはしない。全件速度の逆転は今回の条件では発生していない。既定を標準とし、初回の速さも含めて用途に応じて選択する。

生データ：両構成のself-test-data/performance-ui-benchmark.csv、各performance-{GUID}/benchmark.csv。集計はRelease/self-test-data/performance-summary.json。通常／ナイト画面はperformance-light.png／performance-night.png。画面の文字色は保存画像を確認して修正済み。

### v0.15.0 最終確認

Debug／Release x64のビルド、製品版0.15.0／ファイル版0.15.0.0を確認。両構成で--performance-test、--performance-ui-test、描画調整後の--performance-dialog-testが成功。低RAMによる同時数1への削減、8件稼働から4へ下げたときの排出待ち、前景の追越し、待機の中止と終了解除を確認した。UIベンチマークは画面の文字色修正前後で再実施し、開発ガイドには保存したReleaseの3回分を採用している。通常／ナイトの保存画面を確認し、背景読込みの受渡し予約も表示確定時へ移すよう整理した。

両構成で--image-decode-test、--mylist-test、--mylist-ui-test、--thumbnail-cache-test、--cache-exchange-test、--cache-exchange-ui-test、--export-test、--disk-options-test、--mdb-test、--backdrop-testが成功。--shutdown-testは各構成3回成功。背景の予約移譲を調整した後も両構成の--backdrop-testが成功した。

全体--self-testは両構成とも既知のバックアップごみ箱整理検査（backup cap recycles oldest managed files and preserves changed or unmanaged files）で停止した。v0.14.0／v0.14.1でも確認済みの項目で、今回の成功試験へ含めない。ログは各self-test-data/performance-selftest-v0150.txt。全体--ui-test、冷間I/O、実写真の異種混在、多数のマイリスト子プロセスを含む性能比較は未実施。原画像・ユーザーの本番設定・Stableを変更せず、commit／pushも行っていない。

終了処理の追補：背景画像は描画・設定更新を呼ばない専用のメモリ解放で破棄する。両構成の--performance-shutdown-testで、背景のRAM予約と全ワーカーが解放され、保存済み背景パス・モード・背景コピーが保持されることを確認。変更後の背景試験と各3回の即時終了試験も成功した。

### 実写真による全体計測の追補（2026-12-04午後）

Release v0.15.0を独立配置し、実写真PNG823枚・画像メモリ100MBで約30分の実操作を実施した。表示範囲の再読込み3回中央値は標準5.412／高4.138／最高4.904秒（入力・状態取得を含む観測上限）。8Kプレビュー・6枚再生、マイリスト823件登録、MDB初回分類、明示キャッシュ、正常終了を確認。本体＋子WS最大205.3MiB／Private最大203.3MiB。初回MDB待ち、待機CPU、最大化スライドの画質は調査候補。全件処理・物理I/O・連続リサイズ・長時間リーク・全機能負荷の検証とは区別する。[報告書・条件・raw](APP_RUNTIME_MEASUREMENT_2026-12-04.md)参照。

`--mylist-registration-test`は登録進捗の対象限定確認です。合成画像を使い、通常／ナイトのダイアログ、登録・重複・失敗の件数と100%到達、自動キャッシュの別段階表示、中止時の既登録保持を確認します。結果はEXE配下self-test-data/mylist-registration-result.txtへ出力します。全体試験・性能計測は含みません。

`--mylist-category-test`はカテゴリ操作の対象限定確認です。OFF時の共通操作ボタンと選択対応・再生、ON時の名前変更、通常／ナイトの点滅、カテゴリ移動／折り畳みでの点滅停止、新規リスト下書きと取消、ファイルカテゴリへの通常一覧復帰を合成データで確認します。結果はEXE配下self-test-data/mylist-category-result.txtへ出力します。全回帰・ZIP全経路・詳細計測は含みません。

`--mylist-title-test`はマイリスト名のタイトル表示だけを確認します。未選択・OFF／ON・200文字名・リスト切替・名前変更・削除・新規下書き・カテゴリ往復を合成データで確認し、EXE配下self-test-data/mylist-title-result.txtへ記録します。Windowsの幅別見切れの目視確認や全体試験は含みません。

`--side-redraw-test`は画像情報の軽量化に限定した確認です。合成ログで、非表示タブの配置／書式設定の省略、保留内容の表示時反映、幅変更時の色再設定省略、境界ドラッグ終了時の配置と選択保持、下部配置を確認します。結果はEXE/self-test-data/side-redraw-result.txtです。全体試験・実VRChat・詳細性能計測は含みません。
