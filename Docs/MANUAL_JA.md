# WCW Package Size Tracker 詳細マニュアル (v0.1.0)

> **[English Manual (MANUAL_EN.md)](./MANUAL_EN.md)** | **[PDF版マニュアル (日本語)](./WCW_PackageSizeTracker_Manual_JA.pdf)** | **[トップ README へ戻る](../README.md)**  
> **デモ動画 (YouTube):** [https://www.youtube.com/watch?v=qGHeIQfBcto](https://www.youtube.com/watch?v=qGHeIQfBcto)

---

## 0. 運用コンセプト：集計（UE / CI）と閲覧（ブラウザのみ）の完全分離

本プラグイン最大の運用上のメリットは、**「一度レポートファイル群が出力されれば、閲覧・分析するメンバーは Unreal Engine を一切起動しなくてよい」**点にあります。

### 役割分担モデル
- **集計・出力側（CIビルドサーバー / 夜間バッチ / TAのEditor）**
  - 日次ビルドやパッケージ作成時に、`index.html`・`manifest_summary.js`・`history/detail_*.js` を共有フォルダ（NAS / ファイルサーバー）へ出力します。
- **閲覧・原因調査側（アーティスト / 企画 / エンジニア / リード / PM / QA）**
  - UE5を起動する必要も、PCにUE5をインストールする必要もありません。
  - エクスプローラーから **`index.html` をダブルクリック（`file://` 直開き）**、またはブラウザのお気に入りから開くだけで、全履歴の推移比較と肥大化アセットの特定を行えます。

| 出力ルートフォルダ（`index.html` を開くだけ） | `history/` フォルダ（比較時に自動遅延ロード） |
| :---: | :---: |
| ![出力ルート](./Images/04_output_folder_root.png) | ![historyフォルダ](./Images/05_output_folder_history.png) |

> **共有・コピー時の注意**: レポートを別フォルダへ移動・ZIP共有する場合は、`index.html` 単体ではなく **`index.html` + `manifest_summary.js` + `history/` フォルダの3点セット**を同じ階層に保ったままコピーしてください。

---

## 1. プラグインの導入とエディタ導線

### インストール
1. `YourProject/Plugins/WcwPackageSizeTracker/` にフォルダ一式を配置します。
2. プロジェクトの Editor ターゲットをビルドします。
3. エディタ起動後、上部メニュー **`Tools > Wcw Package Size`** が追加されていることを確認します。

![Toolsメニュー](./Images/01_editor_tools_menu.png)

### メニュー項目の使い分け
1. **Estimate Pre-Cook Size (Open Viewer)**
   - Cookを実行せず、`AssetRegistry` タグと対象プラットフォームの `UTextureLODSettings` から数秒で予想パッケージサイズを算出し、ブラウザで `index.html` を開きます（`LoadObject` 不使用のためメモリスパイクが起きません）。
2. **Collect Local Cooked/Staged Size (Open Viewer)**
   - ローカルの `Saved/Cooked`（`DevelopmentAssetRegistry.bin`）および `Saved/StagedBuilds`（`.utoc` / `.ucas` / `.pak` ＋ ムービー等の非アセット）から圧縮後の実サイズを集計し、ビューアを開きます。
3. **Open Existing HTML Viewer**
   - 再集計を行わず、すでに出力済みの `index.html` を既定ブラウザで開きます（もちろんエクスプローラーから直接 `index.html` を開いても同じです）。

---

## 2. Project Settings（プロジェクト設定リファレンス）

**`Project Settings > Plugins > Wcw Package Size Tracker`**（`Config/DefaultEditor.ini` に保存）で全挙動を制御できます。

### General / Output / Chunk Budget / Editor Auto Hook
![Project Settings 上部](./Images/02_project_settings_general.png)

| カテゴリ | 設定項目 | 既定値 | 役割 |
| :--- | :--- | :--- | :--- |
| **General** | `Enable Package Size Tracker` | `ON` | プラグイン全体の有効／無効トグル |
| **General** | `Language` | `Auto` | エディタメニュー・通知およびHTML初期言語（`Auto / EN / JA / ZH / KO`） |
| **General** | `Default Target Platform` | `Windows` | 省略時に使用する対象プラットフォーム名（`Windows`, `Switch`, `PS5` 等） |
| **General** | `Auto Read Crypto Keys from Ini` | `ON` | `Config/DefaultCrypto.ini` から主・副AES鍵を自動読込し暗号化 `.utoc` を解析 |
| **Output** | `Default Report Output Dir` | `Saved/PackageSizeViewer/{Platform}` | レポート出力先（`{Platform}`, `{Project}` 置換対応・CIでは `-OutDir` で上書き可） |
| **Output** | `Copy Viewer Html` / `Always Overwrite` | `ON` | `index.html` の出力およびバージョンスタンプ連動の自動更新 |
| **Output** | `Max History Count` | `180` | 保持する最大ビルド履歴数（超過時は古い順から `detail_*.js` ごと自動ローテーション） |
| **Output** | `Max Detail Assets` | `5000` | 各ビルドの `detail_*.js` に収録する上位アセット件数（サマリ統計は全件合算） |
| **ChunkBudget** | `Initial Required Chunks` | `Global, Chunk 0, ...` | 初回配信・パッチ必須チャンクとして合算監視するチャンク名リスト |
| **ChunkBudget** | `Initial Required Budget MB` | `0` (無効) | 初回必須チャンクの容量予算（MB）。設定するとKPIカードに予算使用率バーと警告色を表示 |
| **EditorAutoHook** | `Auto Collect on Editor Cook or Package` | `ON` | エディタでのCook / Package完了と `.utoc` ロック解放を検知して自動集計 |

### Grouping / Non Asset Rules / Pre Cook Estimation
![Project Settings 下部](./Images/03_project_settings_precook.png)

| カテゴリ | 設定項目 | 既定値 | 役割 |
| :--- | :--- | :--- | :--- |
| **Grouping** | `Folder Grouping Depth` | `3` | サブフォルダ集計の階層深さ（例：`/Game/Environment/RoofTop`） |
| **Grouping** | `Ignore Package Prefixes` | `/Engine/, /Script/` | 実Cook集計時に除外するパッケージプレフィックス |
| **Grouping** | `Non Asset Rules` | `Movies, AudioBanks, Shaders` | `StagedBuilds` 内の非アセット拡張子（`.bk2`, `.mp4`, `.bnk`, `.ushaderbytecode` 等）の分類ルール |
| **PreCook** | `Pre Cook Ignore Prefixes` | `/Engine/, /Script/, /Game/Developers/, /Game/Collections/` | Pre-Cook推定時に除外する開発用パス |
| **PreCook** | `Respect Packaging Never Cook Dirs` | `ON` | UEパッケージング設定の `DirectoriesToNeverCook` を自動で除外対象に反映 |
| **PreCook** | `Exclude Editor Only Plugins and Classes` | `ON` | Runtimeモジュールを持たない純EditorプラグインやEditor専用クラスを自動除外 |
| **PreCook** | `Pre Cook Compression Factor` | `0.65` | Pre-Cook推定時のIoStore/Oodle圧縮見込み係数 |

---

## 3. HTMLビューアによる容量増加の原因特定フロー

![ビューア全体像](./Images/06_viewer_overview_by_folder.png)

### Step 1: ヘッダーでモード・比較ビルド・表示言語を選ぶ
- 左上のタブで **`すべて` / `Pre-Cook推定` / `実Cook実績`** をフィルタリングできます（異なる計測モード同士を比較した場合は注意バッジが表示されます）。
- 右上の言語メニューから **`JA / EN / ZH / KO`** をリアルタイムに切り替えられます。

![日本語ヘッダー](./Images/08_viewer_header_ja.png)
![英語ヘッダー](./Images/07_viewer_header_en.png)

### Step 2: ① ビルド履歴サイズ推移グラフで傾向と内訳を掴む
- 棒をクリックするとそのビルドが `比較先 (Target)`、1つ前が `比較元 (Base)` にセットされます。
- 右上の軸タブ（`Chunk ID別` / `フォルダ別` / `クラス別` / `コンテナ種別`）を切り替えてホバーすると、正確な内訳ツールチップが表示されます。

![クラス別ツールチップ](./Images/09_chart_tooltip_by_class.png)
![フォルダ別ツールチップ](./Images/10_chart_tooltip_by_folder.png)

### Step 3: ② 階層比較テーブルの「絞込」から ③ 原因アセットのパスをコピーする
1. ② `フォルダ階層 (折りたたみ)` で増加分（赤字、例：`+71.9 MB`）が出ている `/Game/Environment` をクリックして展開します。
2. サブフォルダ `/Game/Environment/RoofTop`（`+71.9 MB`）の右端にある **`絞込` ボタン**をクリックします（ボタンが `絞込中 ✓` にハイライトされ、③へスクロールします）。
3. ③ `アセット・ファイル単位の増減ドリルダウン` に原因アセット（`+48.5 MB` と `+23.3 MB` 増えたテクスチャ2件）が抽出されるので、**`Copy` ボタン**でパッケージパスをコピーします。

![階層比較とアセットドリルダウン](./Images/11_diff_table_and_drilldown.png)

---

## 4. 普段の Commandlet 自動収集ガイド（CI / 夜間バッチ）

### なぜ Commandlet 運用が推奨されるのか
チーム開発では **「ビルドサーバーが収集して共有NASに書き出す → 人間はブラウザで `index.html` を見るだけ」** にすることで、誰一人として容量調査のためにUEエディタを開く手間がかからなくなります。

### 代表的な3つの運用パターン

#### 1. 夜間・CLごとのパッケージビルド連動（実測 IoStore `.utoc` 追跡）
`RunUAT.bat BuildCookRun` で Cook & Stage が完了した直後のステップとして実行します。

```bat
UnrealEditor-Cmd.exe "D:\Workspace\YourProject\YourProject.uproject" ^
  -run=WcwPackageSize ^
  -Platform=Windows ^
  -CL=%P4_CHANGELIST% ^
  -OutDir="\\fileserver\share\PackageSizeViewer\Windows" ^
  -unattended -nop4 -nosplash
```

#### 2. 日中の軽量プリチェック（Cook不要の `-PreCook` 定期ジョブ）
フルCookを回さない時間帯でも、1〜2時間おきに `-PreCook` を回すことで、大容量アセットの誤コミットを即座にグラフ化できます。

```bat
UnrealEditor-Cmd.exe "D:\Workspace\YourProject\YourProject.uproject" ^
  -run=WcwPackageSize ^
  -PreCook ^
  -Platform=Windows ^
  -BuildId=PRECOOK_CL%P4_CHANGELIST% ^
  -OutDir="\\fileserver\share\PackageSizeViewer\Windows" ^
  -unattended -nop4 -nosplash
```

#### 3. プラットフォーム別フォルダへの振り分け出力
コンソール・PCのマルチプラットフォーム開発では、プラットフォームごとに出力フォルダを分けることで、`UTextureLODSettings`（MaxLODSize / LODBias）や圧縮方式の違いを正確に追跡できます。

```bat
UnrealEditor-Cmd.exe "D:\Workspace\YourProject\YourProject.uproject" -run=WcwPackageSize -Platform=Switch -CL=%P4_CHANGELIST% -OutDir="\\fileserver\share\PackageSizeViewer\Switch" -unattended -nop4 -nosplash
UnrealEditor-Cmd.exe "D:\Workspace\YourProject\YourProject.uproject" -run=WcwPackageSize -Platform=PS5    -CL=%P4_CHANGELIST% -OutDir="\\fileserver\share\PackageSizeViewer\PS5"    -unattended -nop4 -nosplash
```

---

## 5. トラブルシューティング・仕様上の補足

- **`index.html` を開いたら `DEMO MODE` と表示される**
  - `index.html` と同じ階層に `manifest_summary.js` が置かれていない場合にデモデータへフォールバックします。移動・共有時は必ず `index.html`・`manifest_summary.js`・`history/` をセットで配置してください。
- **短時間に手動で Pre-Cook 推定を複数回実行したら棒グラフが1本しか増えない**
  - BuildId省略時の手動Pre-Cook IDは分単位（`PRECOOK_EST_HHMM`）のため、同一分内の再実行は同じエントリの上書き更新になります。分をまたぐか、Commandletで明示的に `-BuildId=...` を指定すると別履歴として追加されます。
- **軽量クラスの「絞込」を押したときに③が0件になる**
  - ファイル肥大化を防ぐため、`history/detail_*.js` には各ビルドの上位 `MaxDetailAssets` 件（既定5,000件）のみが収録されます（①・②のサマリ合計値は全アセット15万件以上の正確な合算値です）。さらに下位まで詳細収録したい場合は Project Settings の `Max Detail Assets` を引き上げてください。
- **`manifest_summary.js` を誤って消してしまった場合**
  - `history/detail_*.js` が残っていれば、次回集計実行時に自動で孤立ファイルをスキャンして履歴へ復元（サルベージ）します。
