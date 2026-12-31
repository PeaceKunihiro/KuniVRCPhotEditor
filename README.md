# KuniVRCPhotEditor

VRChatの写真を閲覧・整理し、メタデータを編集するWindows用アプリです。VRChatログから同室者情報を記録し、OCRでモデル候補を取得できます。

| 版 | 利用案内 |
| --- | --- |
| **開発版 v0.35.0** | 上書き中断時の原本保全と手動復旧の案内を追加。[利用ガイド](Documents/USER_GUIDE.md)を参照 |
| **Stable収録版 v0.35.0** | [ZIP](Stable/KuniVRCPhotEditor_v0.35.0.zip) · [SHA-256](Stable/KuniVRCPhotEditor_v0.35.0.zip.sha256) · [EXE](Stable/KuniVRCPhotEditor_v0.35.0.exe) · [簡易手順](Stable/readme.md) |

## 初めて使う

1. このリポジトリから[最新版のZIP](Stable/KuniVRCPhotEditor_v0.35.0.zip)をダウンロードし、書き込み可能なフォルダーに展開してEXEを実行します。
2. 右上の［ファイル］→［フォルダー］から画像フォルダーを選ぶと、画像の読み込みが始まります。
3. 画像を選択し、［画像情報］の［シンプル］または［詳細］で内容を確認します。編集する場合は［詳細］→［編集］を開きます。
4. 人物記録を使う場合は、VRChatの［Logging］を［Full］、カメラの［Save Metadata］をONにします。本アプリの［設定］→［記録・OCR］→［記録設定…］でログと写真フォルダーを確認・設定します。［適用して閉じる］で保存してから、［ファイル］の［記録開始］を押します。対象の新規PNG／JPEGは、AB_バックアップを作成してから原画像のメタデータに情報を追記します。

対応OSはWindows 10 1903以降またはWindows 11（x64）です。設定はEXE配下の `Data/settings.json` に保存されます。ReleaseにはWebPデコーダーが組み込まれており、OCRにはWindowsの対応言語モデルが必要です。配布時は `THIRD_PARTY_NOTICES.md`、`libwebp-COPYING.txt`、`libwebp-PATENTS.txt` を同梱します。ライセンスは［設定］→［ヘルプ・バージョン情報］→［ライセンス情報…］で確認できます。

## 開発版 v0.35.0でできること

- PNG／JPEG／WebPのサムネイル閲覧、プレビュー、メタデータ編集、検索、MDB分類。
- フォルダーへ追加した画像の自動表示、マイリスト、画像一覧の右クリックからのスライドショウ。
- 選択画像のZIP・新規フォルダーへのエクスポートと、既存フォルダーへの直接コピー。同名への上書きは長押しで確定。
- ［設定］→［外観設定］→［フォント…］からの文字・UI配色設定と、背景を含むユーザープリセット10件の保存・適用。
- VRChatログを使った人物記録・観測、OCR、バックアップ、キャッシュの管理と共有。
- 上書き保存が中断したときは、［設定］→［保存・バックアップ］→［上書き中断の確認…］で原本などの保存場所と照合結果を確認できます。復旧と後片付けは手動で行います。

写真やプレビューをダブルクリックすると、Windowsフォト、画像形式の既定アプリ、指定EXEの順に起動を試みます。Windowsフォトを開く際は、取得できた同じフォルダー内の近隣画像情報も渡します。前後移動の可否はWindowsフォト側に依存し、現行環境での動作は未確認です。必要に応じて本アプリの一覧で画像を選び直してください。

## GUIサンプル（v0.30.0）

v0.31.0ではカテゴリ内の操作を見出しと可変列で整理し、アイコンにカテゴリ名を併記しました。[変更内容と確認範囲](Documents/GUI_REDESIGN_IMPLEMENTATION.md)を参照してください。以下は差し替え保留のv0.30.0参考実画面です。表示は撮影時の設定によります。ファイル画面のアドレス欄はぼかしています。

![v0.30.0 ファイルカテゴリ・通常表示（アドレス欄をぼかし処理）](Images/gui-v0.30.0/file-path-blurred.png)

<details>
<summary>マイリスト編集と画像情報の画面</summary>

マイリスト編集：リスト名のタイトル表示、登録順、名前変更と各種操作。

![v0.30.0 マイリスト編集](Images/gui-v0.30.0/mylist.webp)

画像情報：ナイトモードのプレビューとシンプル表示。

![v0.30.0 画像情報・ナイトモード](Images/gui-v0.30.0/image-information.webp)

</details>

[6種類の画面一覧（表示・設定・背景カスタマイズを含む）](Documents/GUI_SAMPLES.md) ｜ [旧版の参考画面](Documents/GUI_RENEWAL_IMPLEMENTATION.md#保存画面)

## 開発時のビルドとGit管理

変更箇所を `build.cmd Debug` で確認してから `build.cmd Release` で配布用をビルドします。出力先はそれぞれ `x64/Debug` と `x64/Release` です。

Gitでは `Stable/` の配布用EXEを管理します。ローカルの `x64/`、`.codex-attachments/`、`build-debug.tmp`、`build-release.tmp` は除外しています。

## 関連資料

- [更新履歴](Documents/UPDATELOG.md)
- [v0.23.1の実測と過去比較（2026-12-12）](Documents/APP_RUNTIME_COMPARISON_2026-12-12.md)
- [開発ガイド](Documents/DEVELOPMENT.md)
