# GUI計測で負荷が増えた処理の調査

調査日：2026-12-26。[実操作計測](GUI_TIMING_RESULTS_2026-12-26.md)の作成日降順、構築済みMDB分類を主対象とし、スクロール・8K・待機も確認した。現行HEAD f5fa18cとv0.31.0（8edd817）のソース差分、既存のCPU／メモリ標本、試験専用DBを照合。製品コードの改修、ビルド、新たなアプリ起動・性能試験はしていない。

後続：ユーザー承認後、仮サムネイル要求抑止・二重ソート解消・表示スロット再利用をv0.31.2へ反映。[実装記録](DISPLAY_REUSE_IMPLEMENTATION.md)。以下は改修前の調査記録で、速度改善量を保証するものではない。

## 結論

**通常一覧の作り直しによるサムネイル再要求、分類準備中の仮一覧へのサムネイル要求、分類時の二重ソートを確認した。** 構築済みMDBも、全画像の変更確認と全分類項目のJSON展開を毎回行う。優先して削減を検討できる共通処理である。

これらはv0.31.0にも存在する。v0.31.1だけで負荷が増えた原因の確定とは区別する。今回追加された同期再描画は境界ドラッグ・解放／キャプチャ喪失時の経路で、ドラッグしていない並べ替えや分類から直接呼ばれる経路は確認できなかった。

| 対象 | ソースで確認した処理 | 評価 |
| --- | --- | --- |
| 作成日降順 | 全件の作成時刻取得→ソート→一覧全削除／挿入→サムネイル登録状態リセット→可視範囲と先読みを再要求 | ソート比較だけを高速化しても後半の画像処理は残る。保持済み画像の再利用を優先検討。 |
| MDB分類 | 検索結果ソート→仮の通常一覧を作成・画像要求→再ソート→全件MDB読出し→分類一覧を再作成 | 仮一覧の画像処理と二重ソートを避ける余地がある。最優先。 |
| 構築済みMDBの読出し | 823件の変更確認、全軸のJSON展開、利用履歴更新 | DBに存在することと、低負荷な分類切替であることは別。軸を限定した読出し等を次段階で検討。 |
| 境界ドラッグ | 全体Layoutと親・子の同期再描画。解放時は最終座標反映後にも再度Layout／描画 | 新版で増えた処理。ただし表示改善を維持し、先に同寸法の重複処理を絞る方向。 |

## 1. 作成日降順：並べ替え後に画像登録もやり直す

参照：[SearchController.cpp](../Src/SearchController.cpp) RequestSort（242行）、SortFiles（234行）、CommitDisplay（151行）、[ViewerUi.cpp](../Src/ViewerUi.cpp) Resultsのkind=12（433行）、ResetThumbnailTracking（273行）、ScheduleThumbnails（290行）。

経路は次のとおり。

1. RequestSortが対象パス一覧を検索ワーカーへ渡す。
2. SortFilesが823件それぞれにGetFileAttributesExWを呼び、作成時刻を取得してstable_sortする。昇順と降順は比較方向だけが異なり、降順専用の重い処理はない。
3. 結果を受けたUIがCommitDisplayを呼ぶ。通常の並べ替えではkeepView=false。
4. 一覧の全項目を削除・再挿入し、ResetThumbnailTrackingが全項目の完了／スロット／要求状態を初期化する。
5. ScheduleThumbnailsが可視範囲と最大32件ずつの先読み余白へ画像を要求する。
6. ワーカーがRAM→ディスク→画像デコードの順で取得し、UIがビットマップ生成・ImageList登録を行う。

RAMキャッシュ自体をこの操作で全消去するわけではない。ただし一覧の登録状態は引き継がず、RAMヒットでも画素のコピーとビットマップ／ImageListの再登録が必要。RAMミスかつ今回のようにディスクOFFなら原画像から再デコードになる。[BackgroundJobs.cpp](../Src/BackgroundJobs.cpp) 67～104行、[ThumbnailCache.h](../Src/ThumbnailCache.h) Get／Put、[ThumbnailFlow.inl](../Src/ThumbnailFlow.inl) AcceptThumbnailResult、[ImagePreview.cpp](../Src/ImagePreview.cpp) Thumbnail参照。

昇降順を交互にすると一覧の先頭に来る画像群が入れ替わる。100MB予算の一部がImageList等へ割り当てられるため、両端の全サムネイルがRAMに残る保証はない。キャッシュ命中状況でCPUが変わる構造を確認したが、前回は命中数・デコード数を操作別に採取しておらず、実際のミス数は不明。

既存標本では、旧版2回目は入力2～4秒付近、新版2回目も2～4秒付近に、壁時計1秒あたり約2.3～2.8 CPU秒の増加がある。複数スレッドの負荷と整合し、単一スレッドのstable_sortだけでは説明できない。一方、新版1回目は高負荷区間の開始が後方へずれている。処理全体の確認上限を比較ソートの時間として扱えない。

**改修候補：** パスと変更識別子を基にサムネイル登録を保持し、順序だけを変更する。既存keepView処理を参考にしつつ、並べ替え後のスクロール位置・選択復元と、古い処理結果を捨てる世代管理は維持する。ファイル属性の再利用は変更検出の設計を伴うため後順位とする。

## 2. MDB分類：完成前の仮一覧で画像処理が走り得る

参照：[MdbUi.cpp](../Src/MdbUi.cpp) RequestCategory（14行）、StartCategory（15行）、RunCategory（24行）、SetupMdbGroups（78行）、[SearchController.cpp](../Src/SearchController.cpp) StartSearch（150行）、CommitDisplay（153行）、SearchWorker（222～224行）。

前回の条件は空検索・作成日降順・タグ分類。ソース上の流れは以下。

1. RequestCategoryがStartSearchを呼ぶ。空検索でも対象823件を処理し、検索ワーカーの末尾でSortFilesを実行する。
2. 検索結果のCommitDisplayは分類が必要と判断し、categoryCommitting=true、mdbRowsを空にした状態でCommitDisplayを再帰呼出しする。
3. この仮コミットは通常と同様に一覧を作り直す。SetupMdbGroupsはmdbRowsが空なのでグループを作らず戻る。
4. 仮コミットの末尾でScheduleThumbnailsを呼ぶ。グループ表示ではないため、通常一覧の可視範囲・先読み画像を要求する。
5. その後StartCategoryが分類ジョブを開始。RunCategoryは同じファイル群を再びSortFilesし、各画像のMDBを読む。
6. 完成後に分類一覧を再コミットする。全閉ならここで可視画像要求は空になり、仮一覧の残存要求は取り消される。

サムネイルのCurrentJobはthumbnailGenerationと取消フラグ等を確認するが、検索世代は確認しない。StartCategoryのCancelSearchは検索・ソート・分類ジョブを消すだけでサムネイルを取り消さない。そのため、仮コミットで投入した画像処理は最終コミットによる取消まで動ける。[BackgroundJobs.cpp](../Src/BackgroundJobs.cpp) 5行、[SearchController.cpp](../Src/SearchController.cpp) CancelSearch参照。

**全グループを閉じた最終画面でも、途中のデコード・RAMコピー・ImageList登録がゼロとは限らない。** 実際に何枚処理したか、どの処理が何CPU秒を占めたかは前回ログから確定できない。

**改修候補（優先順）：**

- 最終的な分類結果が出るまで現行表示を維持し、仮一覧の全作成／サムネイル投入を省く。あるいは仮コミット時に画像要求を開始しない。
- 検索結果の並び順が保証される場合は、分類側の二回目のソートを省く。FolderRefresh等、別入口からのRunCategoryには必要なソートを残す。
- 分類完成時に一度だけ一覧を反映する。中止時は旧表示と既に確定保存したMDBを保持し、不完全な結果を反映しない。

## 3. 構築済みMDB：毎回全軸を展開し、共有ロック内で処理する

参照：[MdbStore.cpp](../Src/MdbStore.cpp) Decode（21行）、MdbRevision（23行）、ReadInternal（176行）、FlushTouches（126行）。

- RunCategoryは2つのワーカーで823件すべてにReadを呼ぶ。最高並列数の設定に連動して増える経路ではなく、この関数では2固定。
- MDBヒットでも変更識別子を読出し前と後の2回取得する。各MdbRevisionはサイズ／更新日時取得に加え、属性用ハンドルを開いて変更時刻・ファイルIDを確認する。全件ヒットならこの経路だけで最大1,646回の属性ハンドル開閉になる。変更検知のための処理で、単純削除は推奨しない。
- includeText=falseではbody本文はSQLで取得しない。しかしtermsのJSONは全軸をParseしてMdbRecordへ展開する。タグ分類で必要なのはaxis=0だが、人物・ワールド等も一度展開してから分類側で絞る。
- SELECT、JSON展開、後側の変更確認は共通ioロック内。2ワーカーでもDBヒット部は直列化される。
- 各ヒットで利用順序をtouchesに登録し、128件以上で保存処理を起こす。FlushTouchesは同じioロックを用いるので、読出しと履歴更新が競合し得る。履歴更新は退避対象の選択に必要で、取りやめは別仕様変更になる。

試験DBを読取り専用で集計した結果は両版同じ。

| 項目 | 件数／量 |
| --- | ---: |
| photos | 823件 |
| items全軸 | 36,592件 |
| タグaxis=0 | 429件 |
| 人物関連axis=1／2 | 各17,051件 |
| terms JSON文字数合計 | 2,231,528文字 |
| body文字数合計（今回の分類では未取得） | 9,289,765文字 |

新版だけ分類項目数やJSON量が増えた形跡はない。terms文字数だけならUTF-16で約4.26MiBだが、JSONオブジェクト・文字列・レコード・UI一覧等の一時領域が別にある。16.6MiBのPrivate差をこのJSON量だけに帰属させることはできない。

**改修候補：** まず仮一覧と二重ソートを省いた後、変更識別子を維持した分類軸限定読出しを検討。例えばitems側を軸指定で利用し、未保持／変更／旧形式は従来のReadへフォールバックする。SQL文再利用やJSON展開のロック外移動は、設定世代・ソース変更・DB寿命との整合性を保てる範囲で行う。速度未確認のままワーカー数だけ増やす案は優先しない。

## 4. ほかの増加候補

| 対象 | 確認事項と扱い |
| --- | --- |
| 下スクロール | ScheduleThumbnailsで新しい可視範囲＋先読みを要求し、範囲外は取消。RAMに残っている画像と未保持画像で処理量が変わる。両版共通で、新版固有の分岐追加はない。命中／ミス数なしでは0.078 CPU秒差の原因を確定できない。 |
| 8K大プレビュー | 選択時のメタデータ／1024pxプレビュー取得は、サムネイルRAM命中だけで省略されない。原寸要求や描画処理も別経路。Selected変更、予約待ち、デコード、描画を分ける必要がある。新版差分にデコーダー変更はなく、0.063 CPU秒差の原因は未確定。 |
| 待機 | 500msのRecordTimerで観測・更新・記録UI・プレビュー等のポーリングを継続。観測OFFでもタイマー全体は止まらない。版間でこの処理は変わらず、各40秒1回から常駐負荷の退行とはしない。 |
| 境界ドラッグ | MoveSplitterAtがLayout＋FlushSplitterPaintを呼ぶ。解放時もMoveSplitterAt後、LayoutSideView(true)、Layout、FlushSplitterPaintが走る。同じ座標でも再配置が起こり得る。こちらは新版固有の増加要因。ただし今回の短いドラッグでは固定区間CPUは減っており、実測の増加原因とは未確定。 |

参照：[ViewerController.cpp](../Src/ViewerController.cpp) Select、[SideView.cpp](../Src/SideView.cpp)、[ViewerUi.cpp](../Src/ViewerUi.cpp) RecordTimer／WM_LBUTTONUP、[GuiShell.inl](../Src/GuiShell.inl) MoveSplitterAt／FlushSplitterPaint。

## 5. 証拠の限界と次の確認

既存のCPU標本を入力から1秒刻みで再集計し、[時間帯別JSON](../x64/Release/self-test-data/gui-timing-prep/live-2026-12-25T19-57-26-630Z/load-investigation-bins.json)へ保存。各秒の直前標本を採用するため、正確な処理境界ではない。[試験DB集計](../x64/Release/self-test-data/gui-timing-prep/live-2026-12-25T19-57-26-630Z/load-investigation-db.json)も保存。

MDB分類中のPrivateは、例えば新版3回目では開始84.8MiB→5～6秒付近117.8MiB→8～9秒付近83.2MiBと戻る（1秒刻みの値。生の標本最大は135.9MiB）。一時領域の増減を示すが、どの所有者の領域かや、リークの有無は確定しない。

途中のアクセシビリティ採取には空の状態文字列が多く、ソート完了・DB読出し終了・デコード終了を時刻で分離できない。画面取得やUIアクセシビリティへの応答も本体CPUに含まれる。スタック／スレッド別CPUを取っていないため、各関数の寄与率や「v0.31.1で何故増えたか」は未確定。

改修に進む場合の最小確認は、(1)分類中の仮サムネイル要求数、(2)検索／分類ソート回数、(3)RAM／ディスク命中・実デコード数、(4)MDBヒット・直接解析数、(5)DB読出しと一覧反映の時間を区別すること。画像変更検出・中止／再選択・折り畳み状態・共通RAM予算を保つ対象確認に限定する。全体試験は別指示時のみ。

今回の変更は調査文書と既存標本の再集計だけ。試験DBはREADONLYで開き、本番設定／DB・元画像・実行中アプリ・配布物は操作していない。改修・ビルド・新規実機試験・コミット・pushなし。
