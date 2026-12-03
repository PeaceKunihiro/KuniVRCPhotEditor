# KuniVRCPhotEditor 開発ガイド

[概要](../README.md) ｜ [利用ガイド](USER_GUIDE.md) ｜ [簡易手順](../Stable/readme.md)

アプリのC++ソース・ヘッダー・リソース定義は `Src` に格納しています。ソリューション／プロジェクトとビルド用スクリプトは直下、アイコンは `Assets`、外部ライブラリーは `third_party` にあります。

VS2022でリポジトリ直下の `KuniVRCPhotEditor.sln` を開き、Debug／x64を選びます。Ctrl＋Shift＋Bでビルド、Ctrl＋F5で起動します。

`build.cmd Release` でRelease／x64を生成し、出力は `x64\Release\KuniVRCPhotEditor_vN.M.X.exe`（現在は `KuniVRCPhotEditor_v0.10.0.exe`）です。Debugも `x64\Debug` 配下に同じ版付き名称で生成します。build.cmdはこの開発PCのVS2022 Community配置を使用します。`build.cmd Debug Test`／`build.cmd Release Test` は自己・UI・終了試験を実行します。試験用書込み先はEXE配下のself-test-dataで、本番設定・参照写真は変更しません。試験成功は全要件や実VRChat精度の保証ではありません。

統合キャッシュ設定の画面仕様、容量単位、無効化・再有効化の動作は[統合仕様](CACHE_SETTINGS_PLAN.md)を参照してください。v0.6.12の既存記録ではDebug／Releaseビルド、観測・設定移行・v062統合設定・キャッシュ・MDB対象試験、各3回終了試験が成功しています。全体UI・実環境の大量データ移行は未検証です。詳細は[引継ぎ履歴](../work_logs/KuniVRCPhotEditor_history.md)を参照してください。一覧サムネイルはメモリ、ディスク、原画像の順に取得します。通常のディスク追加条件と明示的な［キャッシュする］の条件は[利用ガイド](USER_GUIDE.md#オプション注意点)に記載しています。

- [更新履歴](UPDATELOG.md)
- [MDBリサイズの計測・Release版比較](RESIZE_SORT_MEASUREMENT_2026-11-29.md)
- [可変UI・並べ替えの性能調査計画](RESIZE_SORT_PERFORMANCE_PLAN.md)
- [閲覧要件](VIEWER_REQUIREMENTS.md)
- [メタデータ編集・保持方針](STAGE2_IMPLEMENTATION.md)
- [人物記録・OCRの実装状況](STAGE3_IMPLEMENTATION.md)
- [Stage4：今後の機能・検証計画](KuniVRCPhotEditor_Stage4.md)
- [Stage5：MDB・写真カテゴライズ仕様](KuniVRCPhotEditor_Stage5.md)
- [v0.5.8：ID・表示名対応表／Import・Export仕様](V0.5.8_PLAN.md)
- [v0.5.9：選択画像から対応表への反映](V0.5.9_PLAN.md)
- [第三者ライセンス通知](THIRD_PARTY_NOTICES.md)
- [Stable向け簡易手順](../Stable/readme.md)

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
