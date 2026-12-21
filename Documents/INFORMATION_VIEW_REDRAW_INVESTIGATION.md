# v0.30.0 画像情報カテゴリの再描画遅延調査

## 調査範囲と結論

対象は現行ソースv0.30.0と、ユーザー報告の「画像情報カテゴリでの領域変更」「観測タブ表示時」の遅延。今回はソース経路の調査のみで、コード変更・ビルド・アプリ起動・実操作計測は行っていない。以下の確定事項はコード上の動作であり、実環境での所要時間や主因の占有率を確定したものではない。

最も優先して修正すべき経路は、非表示の観測ログまで幅変更のたびに全文再書式設定する処理。画像情報カテゴリでは非表示タブも配置・更新しており、他カテゴリとの差を説明できる。観測タブを開くだけの遅延は、幅変更を伴わない場合もあるため、同じ主因だとはまだ断定できない。

## 確認した呼出経路

- 境界ドラッグ：ViewerUi.cppのWM_MOUSEMOVE → Layout → GuiShellLayout → カテゴリ4のみLayoutSideView。
- 通常のタブ選択：ViewerUi.cppのTCN_SELCHANGE → Layout → LayoutSideView。狭幅のプルダウン／下部の縦ボタンはSideView.cppからLayoutSideViewを直接呼ぶ。
- LayoutSideViewは選択に関係なくシンプル、詳細エディタ、OCR、MDB、観測の配置処理を呼ぶ。

## コード上で確認できた問題

| 優先 | 問題 | 根拠・影響 |
| --- | --- | --- |
| 高 | 非表示の観測ログを幅変更時に全文再書式設定 | SideView.cpp末尾のLayoutObservationは非表示でも呼ばれる。Observation.inlのLayoutObservationはvisible判定前に幅を比較し、変更時にUpdateObservationWrapを実行する。通常のシンプル／詳細を表示していても対象になる。 |
| 高 | 幅変更だけでも色分け・URL／ユーザーID検索を全件やり直す | UpdateObservationWrapは折り返しの有無に関係なくFormatObservationを呼ぶ。FormatObservationは全文の色設定、各行の日時／タグ／ID／URLの設定と検索、文字幅測定と段落インデント設定をUIスレッドで実行する。折り返しOFFでも実行される。 |
| 中 | 非表示シンプルの幅測定と配置 | SideView.cppでは選択タブに関係なく幅／フォント／dirtyを確認してLayoutSimpleを測定実行し、後段でもLayoutSimpleを呼ぶ。ViewerUi.cppでは値ごとの文字列取得・子ウィンドウ移動・行数取得を行う。後段には早期終了があるので、常に全計算が2回走るわけではない。 |
| 中 | 非表示OCR・MDB・詳細も配置・更新 | LayoutOcrUiはvisible=falseでも配置し、末尾でRefreshOcrUiを実行する。同関数は2秒以上経過時にウィンドウ候補を列挙する。LayoutMdbApplyUiも非表示でArrangePaneを実行し、サイズ変更時のWM_SIZEでもArrangePaneが呼ばれる。詳細エディタのPlaceも非表示でMoveWindowを行う。 |
| 低～中 | タブ選択肢を毎回作り直す | SideView.cppは毎回CB_RESETCONTENTとCB_ADDSTRINGを行う。タブ構成が変わらない領域変更でも再構築する。 |

ログ表示はReadObservationで最大2,000イベント、文字列が500,000文字を超えるまでを構築する。この判定はイベント追記後のため厳密な500,000文字上限ではない。長い動画URLが多い場合、短いログより書式・折り返し処理の負担が増える可能性がある。ログ保存容量と画面内の文字処理量は別のもの。

WM_SETREDRAWやUiRepaintBatchは描画をまとめるが、EM_SETCHARFORMAT／EM_SETPARAFORMAT、正規表現検索、文字幅計測、コントロール内部のレイアウト計算を省略する仕組みではない。見た目の再描画待ちに見えても、UIスレッドがその前段の計算に占有されている可能性がある。

## 観測タブ表示時の遅延の切り分け

確定しているのは、表示切替でも全タブの配置が走り、観測のRichEdit領域のサイズ・表示状態を更新すること。観測へ切り替えるとプレビューは非表示になり、プレビュー用の保持画像と要求状態を解除する。観測表示のために新しいPNG等をデコードする経路ではない。

ただし、LayoutObservationの全文再書式設定は幅変更時だけであり、観測タブを表示するたび必ず走るわけではない。幅が同じでログ更新もない切替の遅延は、RichEditの再配置・表示時の再レイアウト／描画、非表示タブの処理などを分けて測る必要がある。

ログ更新結果の反映では、RenderObservationが全文をEM_SETTEXTEXで置換してから再書式設定する。この処理は表示中か否かを条件にしていない。観測タブ表示と2秒／10秒の更新結果反映が重なっている可能性も未確認。

## 推奨改修順

1. 非表示タブは非表示化だけ行い、配置・測定・書式設定を保留する。タブを表示する際に最新の幅・内容を一度適用する。観測の収集・保存自体は継続する。
2. 観測の内容・色設定と、幅依存の段落／折り返し設定を分離する。幅変更では色分けとURL／ID検索を繰り返さない。折り返しOFFで幅に依存しない設定も再実行しない。
3. リサイズ中は直近のサイズへ処理を集約し、重い段落再計算を毎マウス移動で同期実行しない。終了時に最終サイズを確定する。スクロール位置・選択範囲を保持する。
4. シンプル／OCR／MDB／詳細の配置とタブ選択肢再構築を、必要なタブ・状態変更に限定する。記録・OCRのバックグラウンド機能は停止しない。
5. ログ更新時の全文置換も計測し、残る場合は追加・削除範囲だけの更新を検討する。まず上記の不要な処理を除去し、描画方式の全面置換は避ける。

## 最低限の確認案（今回は未実施）

同じ合成画像と合成ログをself-test-dataに置き、他カテゴリ／画像情報シンプル／観測の境界ドラッグとタブ切替を比較する。ログなし・短いログ・長いURLを含む多件ログ、折り返しON／OFFでLayoutSideView、LayoutSimple、LayoutObservation、UpdateObservationWrap、FormatObservation、RenderObservationの回数と時間を区別する。更新周期と重ならない表示切替も分ける。フレームの追従・最終配置、ログの色・折り返し・スクロール位置・非表示中の収集保存を確認する。全体テストや実VRChatの長時間試験は含めない。

## 主な参照ソース

- [SideView.cpp](../Src/SideView.cpp)：LayoutSideView、タブ選択、プレビュー表示条件。
- [Observation.inl](../Src/Observation.inl)：LayoutObservation、UpdateObservationWrap、FormatObservation、RenderObservation、ObservationTick。
- [GuiShell.inl](../Src/GuiShell.inl)：画像情報カテゴリだけのSideViewレイアウト呼出。
- [ViewerUi.cpp](../Src/ViewerUi.cpp)：境界ドラッグ、LayoutSimple、TCN_SELCHANGE。
- [OcrUi.cpp](../Src/OcrUi.cpp)、[MdbApplyUi.cpp](../Src/MdbApplyUi.cpp)、[MetadataEditorUi.cpp](../Src/MetadataEditorUi.cpp)：非表示タブの処理。
- [UiRepaint.cpp](../Src/UiRepaint.cpp)：描画の抑制と集約。

## 実装追記：v0.30.1

上記の調査を受け、表示中のタブだけを配置・測定する修正を実施。非表示の観測は表示内容と外観変更を保留し、表示時に一度反映する。収集・保存経路は継続する。観測の日時／タグ／URL／IDの色分けと段落設定を分離し、行頭の文字幅を内容・外観の更新時に保持。領域変更は必要なインデントだけを変更し、変更不要ならRichEditへの書式・折り返し設定を省略する。

境界ドラッグとウィンドウ拡縮中はサイド配置を33ms単位の目安で集約し、段落設定は120msの操作間隔または終了時に確定。シンプルの測定中のWM_SIZEによる重複計算、タブ選択肢の同一内容の再構築も抑制。これらの間隔は実装値であり、実測の応答時間やフレームレートを示すものではない。

Debugの対象限定 --side-redraw-test はALL PASSED。合成ログで、非表示時の移動・書式設定省略、更新・ナイト色の保留と表示時反映、幅変更時の色設定／全文置換省略、境界ドラッグ終了時の配置と選択範囲保持、下部配置、カテゴリ移動を確認。初回の対象確認でスクリーン座標に基づく非表示ウィンドウ位置比較が親の移動を含んでいたため、親相対座標の比較に修正して再確認した。

実環境の速度改善幅、長時間・大量ログの詳細計測、実VRChat、全体試験は未実施。Stable配下のEXEは更新しない。
