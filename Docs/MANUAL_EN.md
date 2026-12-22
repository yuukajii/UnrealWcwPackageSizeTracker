# WCW Package Size Tracker Detailed Manual (v0.1.0)

> **[日本語マニュアル (MANUAL_JA.md)](./MANUAL_JA.md)** | **[PDF Manual (English)](./WCW_PackageSizeTracker_Manual_EN.pdf)** | **[Back to Root README](../README.md)**  
> **Demo Video (YouTube):** [https://www.youtube.com/watch?v=qGHeIQfBcto](https://www.youtube.com/watch?v=qGHeIQfBcto)

---

## 0. Core Operational Concept: Decoupling Collection (UE / CI) from Viewing (Browser Only)

The most important operational principle of **WCW Package Size Tracker** is that **reviewers never need to launch Unreal Engine once a report folder has been generated**.

### Team Role Separation
- **Collectors (CI Build Server / Nightly Batch / Lead TA's Editor)**
  - Run `-run=WcwPackageSize` after `BuildCookRun` (or run from the Editor menu) to write static report files (`index.html`, `manifest_summary.js`, and `history/detail_*.js`) to a shared network folder (NAS / SMB).
- **Viewers (Artists, Designers, Engineers, Leads, Producers, QA)**
  - **No Unreal Engine launch or installation required.**
  - Double-click **`index.html`** directly in Windows Explorer (`file://` protocol, zero web server, zero Python) or open a browser bookmark to inspect build size trends and pinpoint offending assets.

| Output Root (`index.html` + `manifest_summary.js`) | `history/` Folder (Lazy-Loaded on Demand) |
| :---: | :---: |
| ![Output Root](./Images/04_output_folder_root.png) | ![History Folder](./Images/05_output_folder_history.png) |

> **Sharing & Portability Rule**: When copying or zipping a report folder for teammates or clients, keep **`index.html`, `manifest_summary.js`, and the `history/` directory together** at the same folder level.

---

## 1. Installation & Editor Menu Navigation

### Setup
1. Place the plugin folder at `YourProject/Plugins/WcwPackageSizeTracker/`.
2. Compile your project's Editor target.
3. Open Unreal Editor and find **`Tools > Wcw Package Size`** in the top menu bar.

![Editor Tools Menu](./Images/01_editor_tools_menu.png)

### Menu Actions
1. **Estimate Pre-Cook Size (Open Viewer)**
   - Calculates estimated target platform package sizes in seconds without cooking—using `AssetRegistry` tags and target platform `UTextureLODSettings` with zero `LoadObject` calls—and opens `index.html`.
2. **Collect Local Cooked/Staged Size (Open Viewer)**
   - Inspects `Saved/Cooked` (`DevelopmentAssetRegistry.bin`) and `Saved/StagedBuilds` (`.utoc` / `.ucas` / `.pak` + non-asset movies/audio/shaders) to record actual compressed footprint and launch the viewer.
3. **Open Existing HTML Viewer**
   - Opens the already generated `index.html` without re-running collection (identical to double-clicking `index.html` in Explorer).

---

## 2. Project Settings Reference

Configure all options under **`Project Settings > Plugins > Wcw Package Size Tracker`** (saved to `Config/DefaultEditor.ini`).

### General / Output / Chunk Budget / Editor Auto Hook
![Project Settings General](./Images/02_project_settings_general.png)

| Category | Setting | Default | Purpose |
| :--- | :--- | :--- | :--- |
| **General** | `Enable Package Size Tracker` | `ON` | Master enable/disable switch |
| **General** | `Language` | `Auto` | Editor menu/toast language and default HTML viewer language (`Auto / EN / JA / ZH / KO`) |
| **General** | `Default Target Platform` | `Windows` | Default target platform when `-Platform=` is omitted (`Windows`, `Switch`, `PS5`, etc.) |
| **General** | `Auto Read Crypto Keys from Ini` | `ON` | Auto-loads primary and secondary AES keys from `Config/DefaultCrypto.ini` for encrypted `.utoc` containers |
| **Output** | `Default Report Output Dir` | `Saved/PackageSizeViewer/{Platform}` | Report directory (supports `{Platform}` and `{Project}` tokens; override via `-OutDir` in CI) |
| **Output** | `Copy Viewer Html` / `Always Overwrite` | `ON` | Exports `index.html` and auto-updates when plugin version or template hash changes |
| **Output** | `Max History Count` | `180` | Max build snapshots retained (oldest snapshots and `detail_*.js` files rotate out chronologically) |
| **Output** | `Max Detail Assets` | `5000` | Number of top-sized assets stored per `detail_*.js` file (summary charts/tables always sum 100% of assets) |
| **ChunkBudget** | `Initial Required Chunks` | `Global, Chunk 0, ...` | Chunks summed into the "Initial Required Chunks" KPI for download/patch budget tracking |
| **ChunkBudget** | `Initial Required Budget MB` | `0` (Disabled) | Optional budget cap in MB; enables usage bar and amber/red threshold alerts in the viewer |
| **EditorAutoHook** | `Auto Collect on Editor Cook or Package` | `ON` | Automatically records a snapshot once local Editor Cook/Stage completes and `.utoc` locks release |

### Grouping / Non Asset Rules / Pre Cook Estimation
![Project Settings PreCook](./Images/03_project_settings_precook.png)

| Category | Setting | Default | Purpose |
| :--- | :--- | :--- | :--- |
| **Grouping** | `Folder Grouping Depth` | `3` | Subfolder depth for Section ② hierarchy diffing (e.g., `/Game/Environment/RoofTop`) |
| **Grouping** | `Ignore Package Prefixes` | `/Engine/, /Script/` | Package prefixes excluded during Post-Cook collection |
| **Grouping** | `Non Asset Rules` | `Movies, AudioBanks, Shaders` | Extension rules mapping staged non-pak files (`.bk2`, `.mp4`, `.bnk`, `.ushaderbytecode`, etc.) |
| **PreCook** | `Pre Cook Ignore Prefixes` | `/Engine/, /Script/, /Game/Developers/, /Game/Collections/` | Prefixes excluded during Pre-Cook estimation |
| **PreCook** | `Respect Packaging Never Cook Dirs` | `ON` | Automatically honors `DirectoriesToNeverCook` from UE Project Packaging Settings |
| **PreCook** | `Exclude Editor Only Plugins and Classes` | `ON` | Automatically strips pure Editor plugins and Editor-only asset classes |
| **PreCook** | `Pre Cook Compression Factor` | `0.65` | Expected IoStore/Oodle compression multiplier applied to raw platform estimates |

---

## 3. Investigating Size Regressions in the HTML Viewer

![Viewer Overview](./Images/06_viewer_overview_by_folder.png)

### Step 1: Mode Tabs, Build Selectors & Multi-Language UI
- Filter snapshots by **`All` / `Pre-Cook Est` / `Cooked Actual`** (a warning badge appears automatically if comparing Pre-Cook vs. Cooked Actual).
- Switch UI language instantaneously between **`EN / JA / ZH / KO`** at the top-right corner.

![English Header](./Images/07_viewer_header_en.png)
![Japanese Header](./Images/08_viewer_header_ja.png)

### Step 2: ① Build Size Trend & Hover Breakdowns
- Click any stacked bar to select it as `Target` against the preceding `Base` snapshot.
- Switch breakdown axes (`By Chunk ID`, `By Folder`, `By Class`, `By Container`) and hover over bars to inspect exact byte contributions.

![Tooltip By Class](./Images/09_chart_tooltip_by_class.png)
![Tooltip By Folder](./Images/10_chart_tooltip_by_folder.png)

### Step 3: ② Folder Tree Filter -> ③ Asset Culprit Path Copy
1. In Section ② (`Folder Tree`), expand `/Game/Environment` showing `+71.9 MB` growth.
2. Locate `/Game/Environment/RoofTop` (`+71.9 MB`) and click **`Filter`** (button highlights as `Filtered ✓` and scrolls smoothly to Section ③).
3. Section ③ isolates the exact modified textures (`+48.5 MB` and `+23.3 MB`). Click **`Copy`** to copy the package path to your clipboard.

![Diff Table and Drilldown](./Images/11_diff_table_and_drilldown.png)

---

## 4. Daily Commandlet Collection Guide (CI / Nightly Automation)

### Recommended Production Setup
Run the commandlet on your CI build machine right after staging finishes, writing directly to a shared network directory. Team members simply bookmark `\\fileserver\share\PackageSizeViewer\Windows\index.html` in their browser.

#### 1. Nightly / Per-CL Post-Cook & IoStore Collection
```bat
UnrealEditor-Cmd.exe "D:\Workspace\YourProject\YourProject.uproject" ^
  -run=WcwPackageSize ^
  -Platform=Windows ^
  -CL=%P4_CHANGELIST% ^
  -OutDir="\\fileserver\share\PackageSizeViewer\Windows" ^
  -unattended -nop4 -nosplash
```

#### 2. Fast Scheduled Pre-Cook Sweeps (No Cook Needed)
```bat
UnrealEditor-Cmd.exe "D:\Workspace\YourProject\YourProject.uproject" ^
  -run=WcwPackageSize ^
  -PreCook ^
  -Platform=Windows ^
  -BuildId=PRECOOK_CL%P4_CHANGELIST% ^
  -OutDir="\\fileserver\share\PackageSizeViewer\Windows" ^
  -unattended -nop4 -nosplash
```

#### 3. Multi-Platform Dashboards
```bat
UnrealEditor-Cmd.exe "D:\Workspace\YourProject\YourProject.uproject" -run=WcwPackageSize -Platform=Switch -CL=%P4_CHANGELIST% -OutDir="\\fileserver\share\PackageSizeViewer\Switch" -unattended -nop4 -nosplash
UnrealEditor-Cmd.exe "D:\Workspace\YourProject\YourProject.uproject" -run=WcwPackageSize -Platform=PS5    -CL=%P4_CHANGELIST% -OutDir="\\fileserver\share\PackageSizeViewer\PS5"    -unattended -nop4 -nosplash
```

---

## 5. Troubleshooting & Notes

- **Viewer opens in `DEMO MODE`**
  - `manifest_summary.js` was not found next to `index.html`. Ensure `index.html`, `manifest_summary.js`, and `history/` remain in the same folder when copying reports.
- **Multiple manual Pre-Cook runs within the same minute show 1 bar**
  - Default manual Pre-Cook IDs use minute precision (`PRECOOK_EST_HHMM`), updating the same minute's snapshot in-place. Wait for the next minute or pass `-BuildId=<UniqueID>` via CLI.
- **Filtering a tiny asset class shows 0 rows in Section ③**
  - Each `detail_*.js` stores the top `MaxDetailAssets` (default 5,000) largest assets to keep viewer loading snappy, whereas Sections ① and ② aggregate all 150k+ assets. Increase `Max Detail Assets` in Project Settings if deeper tail coverage is needed.
- **Recovering from an accidentally deleted `manifest_summary.js`**
  - As long as `history/detail_*.js` files exist, the next collection run automatically salvages and merges them back into `window.COOK_HISTORY`.
