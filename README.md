# WCW Package Size Tracker (`WcwPackageSizeTracker`)

> **[English](#english)** | **[日本語 (Japanese)](#japanese)**  
> **Manuals (PDF):** [English Manual (PDF)](./Docs/WCW_PackageSizeTracker_Manual_EN.pdf) | [日本語マニュアル (PDF)](./Docs/WCW_PackageSizeTracker_Manual_JA.pdf)  
> **Manuals (Markdown):** [Detailed Manual (EN)](./Docs/MANUAL_EN.md) | [詳細マニュアル (JA)](./Docs/MANUAL_JA.md)

> **Demo Video (YouTube):** [Watch 1-Minute Walkthrough (EN/JA/ZH/KO)](https://www.youtube.com/watch?v=qGHeIQfBcto) / [デモ動画を見る (YouTube)](https://www.youtube.com/watch?v=qGHeIQfBcto)

[![Watch Demo Video on YouTube](./Docs/Images/06_viewer_overview_by_folder.png)](https://www.youtube.com/watch?v=qGHeIQfBcto)
*Click the image above to watch the walkthrough video on YouTube (https://www.youtube.com/watch?v=qGHeIQfBcto) / 画像クリックでYouTubeデモ動画を再生*

---

<a id="english"></a>

## [EN] WCW Package Size Tracker (v0.1.0)

An Unreal Engine 5 (5.6 / 5.7 / 5.8) Editor & CI plugin for **Zero-`LoadObject` Pre-Cook package size estimation** and **Post-Cook / IoStore (`.utoc`) CI size history tracking**, generating a standalone, zero-server (`file://`) multi-language HTML dashboard (**EN / JA / ZH / KO**).

> ### IMPORTANT: No Unreal Engine Launch Required to View Reports!
> **Once a report folder is generated (by a CI build server or a single developer's Editor), nobody else on the team needs to launch Unreal Engine—or even have UE5 installed—to inspect package sizes.**
> - **Collectors (CI Server / Nightly Commandlet / Lead TA):** Run `-run=WcwPackageSize` (or the Editor menu) to output static files (`index.html`, `manifest_summary.js`, and `history/detail_*.js`) to a shared folder (NAS / SMB / internal file share).
> - **Viewers (Artists, Designers, Engineers, Producers, QA):** Simply double-click **`index.html`** in Windows Explorer (`file://` direct open, zero web server, zero Python). Keep `index.html`, `manifest_summary.js`, and `history/` together in the same folder when copying or sharing.

| Output Root (`index.html` + `manifest_summary.js`) | Per-Build Lazy-Loaded Details (`history/detail_*.js`) |
| :---: | :---: |
| ![Output Root](./Docs/Images/04_output_folder_root.png) | ![Output History](./Docs/Images/05_output_folder_history.png) |

---

### Quick Navigation by Role (Where Should I Start?)

| Your Role | Do You Need UE5 Open? | Where to Go |
| :--- | :---: | :--- |
| **Artist / Designer / Lead / Producer** (Checking build size & culprits) | **No** | Double-click `index.html` in your team's shared report folder -> [How to Read the HTML Viewer](#en-viewer-guide) |
| **Developer / TA** (Installing plugin & running local estimates) | Yes (to collect) | Copy plugin to `Plugins/` -> `Tools > Wcw Package Size` -> [Quick Start (3 Steps)](#en-quickstart) |
| **Build / CI Engineer** (Automating daily / per-CL tracking) | Headless CLI only | Run `-run=WcwPackageSize` right after `BuildCookRun` -> [Daily Commandlet Collection Workflow](#en-commandlet) |

---

### Key Features

- **Zero-Server (`file://`) Multi-Language HTML Viewer**: Open `index.html` directly from a local drive or UNC network share (`\\fileserver\share\...`) without CORS errors, HTTP servers, or Python installations. Instant UI switching across **English (`en`)**, **Japanese (`ja`)**, **Simplified Chinese (`zh`)**, and **Korean (`ko`)**.
- **Direct IoStore (`.utoc`) Compressed Size Matching**: Uses `FIoStoreReader` (with a built-in binary TOC fallback) to join `DevelopmentAssetRegistry.bin` asset classes with real Oodle/LZ4 compressed chunk sizes inside `.utoc` containers. Automatically loads primary and secondary AES keys from `Config/DefaultCrypto.ini`.
- **Zero-`LoadObject` Pre-Cook Size Estimation**: Estimates target platform footprint across 150k-200k+ assets in seconds without loading assets into memory—evaluating `AssetRegistry` tags (`Dimensions`, `CompressionSettings`, `HasAlphaChannel`, `LODGroup`, `LODBias`, `MaxTextureSize`, `MipGenSettings`), target platform `UTextureLODSettings`, UDIM sparse sheets, and `DirectoriesToNeverCook`.
- **Chunk ID & Initial Required Chunk Budget**: Tracks `Chunk 0`, `Chunk 1`, `Global`, Optional chunks, and staged non-asset files (`Movies`, `AudioBanks`, `Shaders`, `Binaries`), with configurable `InitialRequiredChunks` and `InitialRequiredBudgetMB` threshold alerts.
- **Smart Editor Auto-Hook**: Watches local `Cook Content` / `Package Project` sessions in the background, waits until `.utoc` / `.ucas` / `.pak` writes stabilize and file locks release, and records a snapshot automatically.
- **Atomic History Merge, Salvage & Version Stamping**: Writes files atomically via `.tmp` + move, automatically salvages orphaned `history/detail_*.js` files if `manifest_summary.js` is ever lost, rotates old builds chronologically via `MaxHistoryCount`, and stamps `.uplugin` `VersionName` + template hash so viewer updates roll out seamlessly.

---

<a id="en-quickstart"></a>

### Quick Start (3 Steps for Plugin Setup)

1. **Install**: Copy `WcwPackageSizeTracker` into `YourProject/Plugins/WcwPackageSizeTracker/` and build your Editor target.
2. **Configure**: Open **Project Settings > Plugins > Wcw Package Size Tracker** to confirm `Default Target Platform` (e.g., `Windows`) and `Default Report Output Dir` (`Saved/PackageSizeViewer/{Platform}`).
3. **Run Once**: In Unreal Editor, select **`Tools > Wcw Package Size > Estimate Pre-Cook Size (Open Viewer)`** (or **`Collect Local Cooked/Staged Size`** after cooking). Once exported, anyone can reopen **`index.html`** directly without UE5.

![Editor Tools Menu](./Docs/Images/01_editor_tools_menu.png)

---

<a id="en-viewer-guide"></a>

### How to Read the HTML Viewer (Browser-Only Workflow)

- **Video Walkthrough:** [https://www.youtube.com/watch?v=qGHeIQfBcto](https://www.youtube.com/watch?v=qGHeIQfBcto)

1. **Header & KPI Cards**: Switch modes (`All` / `Pre-Cook Est` / `Cooked Actual`), choose `Base` and `Target` builds, inspect total delta (e.g., `+71.9 MB (+0.20%)`), check `Initial Required Chunks`, and switch language (`EN / JA / ZH / KO`) at top-right.
2. **① Build Size Trend**: Click any bar to set `Target` (and the previous build as `Base`). Switch stack breakdown across `By Chunk ID`, `By Folder`, `By Class`, and `By Container`, and hover bars for exact tooltips.
3. **② Category & Hierarchy Diff Table**: Expand folders in `Folder Tree (Collapsible)` (e.g., `/Game/Environment` -> `/Game/Environment/RoofTop`) and click **`Filter`** (`Filtered ✓`) to narrow down Section ③.
4. **③ Asset & File Level Drill-down**: Instantly spot increased/added assets (e.g., `+48.5 MB` and `+23.3 MB` uncompressed/full-color textures) and click **`Copy`** to copy the exact package path to your clipboard.

![Viewer Header EN](./Docs/Images/07_viewer_header_en.png)
![Chart Tooltip By Class](./Docs/Images/09_chart_tooltip_by_class.png)
![Diff Table and Asset Drill-down](./Docs/Images/11_diff_table_and_drilldown.png)

---

<a id="en-commandlet"></a>

### Daily Commandlet Collection Workflow (How Teams Use It in CI)

In day-to-day production, developers do **not** run manual collections in the Editor. Instead, your build server (Jenkins, Horde, TeamCity, GitHub Actions, or a nightly Windows Scheduled Task) runs a single commandlet step that updates a shared folder on your NAS:

```text
[CI / Nightly Build Server]
  1. RunUAT BuildCookRun (-cook -stage -pak -iostore)
  2. UnrealEditor-Cmd.exe -run=WcwPackageSize -OutDir="\\nas\share\PackageSizeViewer\Windows"
         │
         ▼  (Atomic update + auto-rotation up to MaxHistoryCount)
[Shared NAS Folder: \\nas\share\PackageSizeViewer\Windows\]
  ├── index.html               <-- Team members bookmark or double-click this! (No UE5 needed)
  ├── manifest_summary.js      <-- Lightweight build trend summary
  └── history/
      ├── detail_CL10525.js    <-- Lazy-loaded only when comparing builds
      └── detail_CL10588.js
```

#### Pattern A: Post-Cook / Stage CI Collection (Recommended Nightly / Per-CL Flow)
Run immediately after `RunUAT.bat BuildCookRun` finishes cooking and staging:

```bat
UnrealEditor-Cmd.exe "D:\Workspace\YourProject\YourProject.uproject" ^
  -run=WcwPackageSize ^
  -Platform=Windows ^
  -CL=%P4_CHANGELIST% ^
  -OutDir="\\fileserver\share\PackageSizeViewer\Windows" ^
  -unattended -nop4 -nosplash
```

#### Pattern B: Fast Pre-Cook Scheduled Check (Zero Cook Time)
When a full Cook takes hours, run `-PreCook` on a fast schedule (e.g., hourly or per checkin) to catch accidental 8K uncompressed texture imports in seconds:

```bat
UnrealEditor-Cmd.exe "D:\Workspace\YourProject\YourProject.uproject" ^
  -run=WcwPackageSize ^
  -PreCook ^
  -Platform=Windows ^
  -BuildId=PRECOOK_CL%P4_CHANGELIST% ^
  -OutDir="\\fileserver\share\PackageSizeViewer\Windows" ^
  -unattended -nop4 -nosplash
```

#### Commandlet CLI Arguments

| Argument | Description |
| :--- | :--- |
| `-Platform=<Name>` | Target platform (`Windows`, `WindowsClient`, `PS5`, `Switch`, `XSX`, etc.). Defaults to `DefaultTargetPlatform` in settings. |
| `-CL=<String>` | Changelist or commit ID (auto-reads `P4_CHANGELIST` environment variable if omitted). |
| `-BuildId=<ID>` | Explicit unique Build ID (defaults to `CL<Changelist>` or `PRECOOK_<Changelist>`). Same `BuildId` updates in-place. |
| `-OutDir="<Path>"` | Output folder for `index.html`, `manifest_summary.js`, and `history/detail_*.js` (supports UNC shared paths). |
| `-MetadataDir="<Path>"` | Optional override for Cooked `Metadata/` directory containing `DevelopmentAssetRegistry.bin`. |
| `-StagedDir="<Path>"` | Optional override for `StagedBuilds/<Platform>` directory. |
| `-Lang=auto\|en\|ja\|zh\|ko` | Default viewer UI language (`auto` follows each viewer's browser language). |
| `-PreCook` | Run Zero-`LoadObject` Pre-Cook estimation instead of Post-Cook collection. |
| `-OverwriteHtml` | Force overwrite `index.html` with `Resources/ViewerTemplate/index.html`. |

For full Project Settings descriptions and troubleshooting, see **[Docs/MANUAL_EN.md](./Docs/MANUAL_EN.md)** or **[Docs/WCW_PackageSizeTracker_Manual_EN.pdf](./Docs/WCW_PackageSizeTracker_Manual_EN.pdf)**.

---
---

<a id="japanese"></a>

## [JA] WCW Package Size Tracker (v0.1.0)

**[英語セクションへ戻る](#english)** | **[PDFマニュアル (日本語)](./Docs/WCW_PackageSizeTracker_Manual_JA.pdf)** | **[詳細マニュアル (Markdown)](./Docs/MANUAL_JA.md)**

Unreal Engine 5（5.6 / 5.7 / 5.8）向けの **Cook前（Pre-Cook）パッケージサイズ高速推定** および **Cook / Stage後（IoStore `.utoc`）のCIサイズ履歴トラッキング** を行うプラグインです。Webサーバーや外部Python環境を一切必要とせず、エクスプローラーから直接ダブルクリックで開ける（`file://` 対応）4言語スタンドアロンHTMLビューア（**日本語 / 英語 / 簡体字中国語 / 韓国語**）を出力します。

> ### 【最重要】レポートの閲覧・調査に Unreal Engine の起動は一切不要です！
> **一度レポートが出力されていれば、日々の容量確認や原因アセットの特定に「いちいちUEエディタを起動する」必要はありません（閲覧PCにUE5がインストールされていなくても動作します）。**
> - **集計・出力する側（CIビルドサーバー / 夜間バッチ / リードTAのEditor）**：Cook完了後や定期バッチで `index.html`・`manifest_summary.js`・`history/detail_*.js` を共有フォルダ（NAS / SMBファイルサーバー等）へ出力します。
> - **閲覧・確認する側（アーティスト / 企画 / エンジニア / PM / QA）**：共有フォルダ（またはローカル）に出力された **`index.html` をブラウザで直接開く（ダブルクリック／ブックマーク）だけ**で、全ビルドの推移グラフ・フォルダ別増減・原因アセットのパス特定まで完結します。
> - **共有・移動時のルール**：別フォルダや別環境へコピーして渡す場合は、`index.html` 単体ではなく **`index.html`・`manifest_summary.js`・`history/` フォルダの3点セットを同じ階層に保ったまま**丸ごと共有してください。

| 出力ルート（`index.html` を開くだけで閲覧可能） | ビルド別の遅延読込データ（`history/detail_*.js`） |
| :---: | :---: |
| ![出力フォルダ構成](./Docs/Images/04_output_folder_root.png) | ![historyフォルダ構成](./Docs/Images/05_output_folder_history.png) |

---

### 立場別・最短スタートガイド（どこから読めばいい？）

| あなたの役割 | UE5の起動は必要？ | 見るべき手順 |
| :--- | :---: | :--- |
| **アーティスト / 企画 / リード / PM**（サイズ推移や肥大化原因を見たい） | **不要（ブラウザのみ）** | 共有フォルダの `index.html` をダブルクリック → [HTMLビューアでの調査手順](#ja-viewer-guide) |
| **開発者 / TA**（プラグインを導入し、手元で推定・集計を試したい） | 集計時のみ必要 | `Plugins/` へ配置 → `Tools > Wcw Package Size` → [導入クイックスタート（3ステップ）](#ja-quickstart) |
| **ビルド / CI担当者**（夜間ビルド等で自動収集・共有フォルダ配信したい） | ヘッドレスCLIのみ | `BuildCookRun` 直後に `-run=WcwPackageSize` を1行追加 → [普段のCommandlet自動収集イメージ](#ja-commandlet) |

---

### 主な特徴

- **サーバー不要（`file://` 直開き）・4言語ワンクリック切替ビューア**: NASやローカルフォルダ上の `index.html` をそのままChrome / Edgeで開けます。ヘッダー右上から **日本語 (`ja`) / 英語 (`en`) / 簡体字中国語 (`zh`) / 韓国語 (`ko`)** を即座に切替可能です。
- **IoStore（`.utoc`）圧縮後サイズの直接突合 ＆ AES自動復号**: `FIoStoreReader`（＋バイナリTOC解析フォールバック）により、`DevelopmentAssetRegistry.bin` のクラス情報と `.utoc` 内のOodle等による圧縮後チャンクサイズを直接結合。`Config/DefaultCrypto.ini` の暗号化キーも自動読み込みします。
- **ゼロ `LoadObject` の高速 Pre-Cook サイズ推定**: 15万〜20万アセット超の大規模プロジェクト（CitySample等）でもアセットをメモリにロードせず、`AssetRegistry` タグと対象プラットフォームの `UTextureLODSettings`、`DirectoriesToNeverCook` 設定から数秒でサイズを概算します。
- **Chunk ID別集計 ＆ 初回必須チャンク予算監視**: `Chunk 0`、`Chunk 1`、`Global`、Optionalチャンクおよび非アセット（`Movies` / `AudioBanks` / `Shaders` / `Binaries`）を横断追跡し、`InitialRequiredChunks` と予算上限（`InitialRequiredBudgetMB`）による初回配信・パッチ容量監視に対応。
- **Stage完了待ち対応のEditor自動フック**: エディタからの `Cook Content` / `Package Project` をバックグラウンド監視し、`.utoc` / `.ucas` の書き出し完了とロック解放を確認してから自動で履歴を更新します。
- **堅牢な履歴マージ・自動サルベージ・バージョン自動刻印**: `.tmp` 経由のアトミック保存、時系列ソート後の `MaxHistoryCount` 自動ローテーション、`manifest_summary.js` 欠損時に `history/detail_*.js` から履歴を自動復元するサルベージ機能、`.uplugin` の `VersionName` 連動による `index.html` 自動更新を備えています。

---

<a id="ja-quickstart"></a>

### 導入クイックスタート（初回セットアップ 3ステップ）

1. **配置とビルド**: `YourProject/Plugins/WcwPackageSizeTracker/` に本プラグインを配置し、Editorターゲットをビルドします。
2. **初期設定の確認**: **`Project Settings > Plugins > Wcw Package Size Tracker`** を開き、`Default Target Platform`（例：`Windows`）と出力先 `Default Report Output Dir`（既定：`Saved/PackageSizeViewer/{Platform}`）を確認します。
3. **初回レポート生成**: メインメニューの **`Tools > Wcw Package Size > Estimate Pre-Cook Size (Open Viewer)`**（Cook/Stage済みなら **`Collect Local Cooked/Staged Size`**）を実行します。一度出力された後は、UEを閉じていても出力先の **`index.html`** を開くだけでいつでも閲覧できます。

![Toolsメニュー](./Docs/Images/01_editor_tools_menu.png)

---

<a id="ja-viewer-guide"></a>

### HTMLビューアでの調査手順（UE起動不要・ブラウザのみで完結）

- **デモ動画（YouTube・約1分）:** [https://www.youtube.com/watch?v=qGHeIQfBcto](https://www.youtube.com/watch?v=qGHeIQfBcto)

1. **ヘッダーとKPIカード**: モード切替（`すべて` / `Pre-Cook推定` / `実Cook実績`）や `比較元 (Base)` → `比較先 (Target)` を選択し、前回からの増減（例：`+71.9 MB (+0.20%)`）と初回必須チャンク合計を一目で把握します。
2. **① ビルド履歴サイズ推移**: 棒をクリックすると比較対象が切り替わります。右上のタブ（`Chunk ID別` / `フォルダ別` / `クラス別` / `コンテナ種別`）で積み上げ内訳を切り替え、マウスホバーで詳細ツールチップを確認できます。
3. **② カテゴリ別・階層別の増減比較テーブル**: `フォルダ階層 (折りたたみ)` で増えている親フォルダ（例：`/Game/Environment` → `/Game/Environment/RoofTop`）を展開し、右端の **`絞込`（`絞込中 ✓`）ボタン**をクリックして③へ連動させます。
4. **③ アセット・ファイル単位の増減ドリルダウン**: 容量が増えた原因アセット（例：フルカラー化で `+48.5 MB` / `+23.3 MB` 増加したテクスチャ2枚）が最上位に浮かび上がるので、右端の **`Copy` ボタン**でパッケージパスをコピーして担当者に共有・修正します。

![日本語ビューア上部](./Docs/Images/08_viewer_header_ja.png)
![フォルダ別ツールチップ](./Docs/Images/10_chart_tooltip_by_folder.png)
![階層比較とアセットドリルダウン](./Docs/Images/11_diff_table_and_drilldown.png)

---

<a id="ja-commandlet"></a>

### 普段の Commandlet 自動収集イメージ（CI / 夜間バッチ運用）

実運用では、各メンバーが自分のPCで毎回UEを起動して計測する必要はありません。**ビルドサーバー（Jenkins / Horde / GitHub Actions / TeamCity / タスクスケジューラ）が共有フォルダ（NAS）へ自動追記し、チーム全員はその `index.html` をブラウザで開くだけ**という運用が基本です。

```text
【CI / 夜間ビルドサーバー（自動実行）】
  1. RunUAT BuildCookRun で通常の Cook & Stage パッケージを作成
  2. 直後に UnrealEditor-Cmd.exe -run=WcwPackageSize -OutDir="\\nas\share\PackageSizeViewer\Windows" を実行
         │
         ▼ （アトミック更新・孤立detail自動サルベージ・MaxHistoryCount超過分の自動削除）
【共有NASフォルダ: \\nas\share\PackageSizeViewer\Windows\】
  ├── index.html               <-- チーム全員がブラウザでブックマークして開く！（UE起動不要）
  ├── manifest_summary.js      <-- 起動時に読まれる軽量な全ビルド推移データ
  └── history/
      ├── detail_CL10525.js    <-- 比較対象に選ばれたときだけ遅延ロードされる上位アセット内訳
      └── detail_CL10588.js
```

#### パターンA：夜間ビルド / CLビルドでの実測収集（Post-Cook + IoStore `.utoc`）
`RunUAT.bat BuildCookRun`（Cook & Stage）の直後に1行追加する標準フローです：

```bat
UnrealEditor-Cmd.exe "D:\Workspace\YourProject\YourProject.uproject" ^
  -run=WcwPackageSize ^
  -Platform=Windows ^
  -CL=%P4_CHANGELIST% ^
  -OutDir="\\fileserver\share\PackageSizeViewer\Windows" ^
  -unattended -nop4 -nosplash
```

#### パターンB：Cookを回さない高速定期チェック（`-PreCook` 推定収集）
フルCookに数時間かかる大規模タイトルでも、`-PreCook` なら数秒〜十数秒で完了するため、1日数回の軽量ジョブとして誤インポート（未圧縮8Kテクスチャ等）を早期検知できます：

```bat
UnrealEditor-Cmd.exe "D:\Workspace\YourProject\YourProject.uproject" ^
  -run=WcwPackageSize ^
  -PreCook ^
  -Platform=Windows ^
  -BuildId=PRECOOK_CL%P4_CHANGELIST% ^
  -OutDir="\\fileserver\share\PackageSizeViewer\Windows" ^
  -unattended -nop4 -nosplash
```

#### パターンC：マルチプラットフォーム別の定点観測
`-Platform=Windows` / `-Platform=PS5` / `-Platform=Switch` のように対象ごとに `-OutDir` を分けて出力することで、プラットフォーム別の `UTextureLODSettings` や圧縮形式ごとの容量推移を独立したダッシュボードとして管理できます。

Project Settings の全項目解説やトラブルシューティングは **[Docs/MANUAL_JA.md](./Docs/MANUAL_JA.md)** または **[Docs/WCW_PackageSizeTracker_Manual_JA.pdf](./Docs/WCW_PackageSizeTracker_Manual_JA.pdf)** を参照してください。

---

## License / ライセンス

Released under the [MIT License](./LICENSE).  
Developed by **[WinterCrownWORKS](https://winter-crown-works.com/)**.
