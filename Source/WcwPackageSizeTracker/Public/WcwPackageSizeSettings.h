// Copyright (c) 2026 WinterCrownWORKS. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "WcwPackageSizeSettings.generated.h"

UENUM(BlueprintType)
enum class EWcwPackageSizeLanguage : uint8
{
	Auto UMETA(DisplayName = "Auto (Follow Editor / Browser)"),
	English UMETA(DisplayName = "English (EN)"),
	Japanese UMETA(DisplayName = "Japanese (日本語)"),
	SimplifiedChinese UMETA(DisplayName = "Simplified Chinese (简体中文)"),
	Korean UMETA(DisplayName = "Korean (한국어)")
};

USTRUCT(BlueprintType)
struct WCWPACKAGESIZETRACKER_API FWcwNonAssetCategoryRule
{
	GENERATED_BODY()

	UPROPERTY(Config, EditAnywhere, Category = "Rule")
	FString CategoryName;

	UPROPERTY(Config, EditAnywhere, Category = "Rule")
	TArray<FString> Extensions;
};

/**
 * Configure Pre-Cook package size estimation, Post-Cook / IoStore (.utoc) history tracking, Initial Required Chunk budgets, and standalone HTML viewer output.
 */
UCLASS(Config = Editor, DefaultConfig, meta = (DisplayName = "Wcw Package Size Tracker"))
class WCWPACKAGESIZETRACKER_API UWcwPackageSizeSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UWcwPackageSizeSettings();

	// UDeveloperSettings interface
	virtual FName GetCategoryName() const override { return FName(TEXT("Plugins")); }

	// ---- General ----

	/** Master enable/disable switch for Wcw Package Size Tracker. */
	UPROPERTY(Config, EditAnywhere, Category = "General", meta = (DisplayName = "Enable Package Size Tracker"))
	bool bEnablePackageSizeTracker;

	/** UI language for Editor menus/notifications and exported HTML viewer default. */
	UPROPERTY(Config, EditAnywhere, Category = "General", meta = (DisplayName = "Language"))
	EWcwPackageSizeLanguage Language;

	/** Default target platform used when -Platform is not specified on the command line. */
	UPROPERTY(Config, EditAnywhere, Category = "General", meta = (DisplayName = "Default Target Platform", GetOptions = "GetTargetPlatformOptions"))
	FString DefaultTargetPlatform;

	/** Automatically read primary and secondary AES decryption keys from Config/DefaultCrypto.ini when reading encrypted .utoc files. */
	UPROPERTY(Config, EditAnywhere, Category = "General", meta = (DisplayName = "Auto Read Crypto Keys from Ini"))
	bool bAutoReadCryptoKeysFromIni;

	// ---- Output ----

	/** Output directory for index.html, manifest_summary.js, and history/detail_*.js. Supports {Platform} and {Project} tokens. */
	UPROPERTY(Config, EditAnywhere, Category = "Output", meta = (DisplayName = "Default Report Output Dir"))
	FString DefaultReportOutputDir;

	/** Copy Resources/ViewerTemplate/index.html into the report output directory. */
	UPROPERTY(Config, EditAnywhere, Category = "Output", meta = (DisplayName = "Copy Viewer Html"))
	bool bCopyViewerHtml;

	/** Always overwrite index.html on every report update. Even if false, version/hash mismatches still auto-update index.html. */
	UPROPERTY(Config, EditAnywhere, Category = "Output", meta = (DisplayName = "Always Overwrite Viewer Html", EditCondition = "bCopyViewerHtml"))
	bool bAlwaysOverwriteViewerHtml;

	/** Maximum number of build snapshots kept in manifest_summary.js before rotating out the oldest snapshots. */
	UPROPERTY(Config, EditAnywhere, Category = "Output", meta = (DisplayName = "Max History Count", ClampMin = "1", UIMin = "10", UIMax = "1000"))
	int32 MaxHistoryCount;

	/** Maximum number of top-sized assets written into each per-build history/detail_*.js file. */
	UPROPERTY(Config, EditAnywhere, Category = "Output", meta = (DisplayName = "Max Detail Assets", ClampMin = "100", UIMin = "500", UIMax = "50000"))
	int32 MaxDetailAssets;

	// ---- Chunk Budget ----

	/** Chunk labels counted toward the Initial Required Chunks KPI (initial download / mandatory patch footprint). */
	UPROPERTY(Config, EditAnywhere, Category = "Chunk Budget", meta = (DisplayName = "Initial Required Chunks"))
	TArray<FString> InitialRequiredChunks;

	/** Optional budget cap in MB for Initial Required Chunks (0 = disabled). */
	UPROPERTY(Config, EditAnywhere, Category = "Chunk Budget", meta = (DisplayName = "Initial Required Budget MB", ClampMin = "0"))
	int32 InitialRequiredBudgetMB;

	// ---- Editor Auto Hook ----

	/** Watch local Editor Cook / Package completion and automatically append a size snapshot once container locks release. */
	UPROPERTY(Config, EditAnywhere, Category = "Editor Auto Hook", meta = (DisplayName = "Auto Collect on Editor Cook or Package"))
	bool bAutoCollectOnEditorCookOrPackage;

	/** Automatically open index.html in the default browser after an Editor Auto Hook collection completes. */
	UPROPERTY(Config, EditAnywhere, Category = "Editor Auto Hook", meta = (DisplayName = "Auto Open Browser on Auto Collect", EditCondition = "bAutoCollectOnEditorCookOrPackage"))
	bool bAutoOpenBrowserOnAutoCollect;

	/** Build ID prefix used for snapshots recorded automatically by Editor Auto Hook (e.g., PKG -> PKG_1220_2159). */
	UPROPERTY(Config, EditAnywhere, Category = "Editor Auto Hook", meta = (DisplayName = "Editor Auto Build Id Prefix", EditCondition = "bAutoCollectOnEditorCookOrPackage"))
	FString EditorAutoBuildIdPrefix;

	/** Optional extra process names to wait for before triggering Editor Auto Hook collection. */
	UPROPERTY(Config, EditAnywhere, Category = "Editor Auto Hook", meta = (DisplayName = "Additional Packager Process Names", EditCondition = "bAutoCollectOnEditorCookOrPackage"))
	TArray<FString> AdditionalPackagerProcessNames;

	// ---- Grouping ----

	/** Subfolder depth used when grouping package paths in Section 2 Folder Tree. */
	UPROPERTY(Config, EditAnywhere, Category = "Grouping", meta = (DisplayName = "Folder Grouping Depth", ClampMin = "2", ClampMax = "8", UIMin = "2", UIMax = "6"))
	int32 FolderGroupingDepth;

	/** Package path prefixes excluded during Post-Cook collection. */
	UPROPERTY(Config, EditAnywhere, Category = "Grouping", meta = (DisplayName = "Ignore Package Prefixes"))
	TArray<FString> IgnorePackagePrefixes;

	/** File extensions categorized as Binaries / Executables when scanning StagedBuilds. */
	UPROPERTY(Config, EditAnywhere, Category = "Grouping", meta = (DisplayName = "Binary Extensions"))
	TArray<FString> BinaryExtensions;

	/** Rules mapping staged non-pak file extensions (Movies, AudioBanks, Shaders, etc.) into dedicated categories. */
	UPROPERTY(Config, EditAnywhere, Category = "Grouping", meta = (DisplayName = "Non Asset Rules"))
	TArray<FWcwNonAssetCategoryRule> NonAssetRules;

	// ---- Pre Cook Estimation ----

	/** Package path prefixes excluded during Pre-Cook size estimation. */
	UPROPERTY(Config, EditAnywhere, Category = "Pre Cook Estimation", meta = (DisplayName = "Pre Cook Ignore Prefixes"))
	TArray<FString> PreCookIgnorePrefixes;

	/** Automatically exclude DirectoriesToNeverCook configured in Project Packaging Settings. */
	UPROPERTY(Config, EditAnywhere, Category = "Pre Cook Estimation", meta = (DisplayName = "Respect Packaging Never Cook Dirs"))
	bool bRespectPackagingNeverCookDirs;

	/** Automatically exclude pure Editor-only plugin content mounts and Editor-only asset classes. */
	UPROPERTY(Config, EditAnywhere, Category = "Pre Cook Estimation", meta = (DisplayName = "Exclude Editor Only Plugins and Classes"))
	bool bExcludeEditorOnlyPluginsAndClasses;

	/** Expected IoStore / Oodle compression multiplier applied to raw platform size estimates during Pre-Cook estimation. */
	UPROPERTY(Config, EditAnywhere, Category = "Pre Cook Estimation", meta = (DisplayName = "Pre Cook Compression Factor", ClampMin = "0.1", ClampMax = "1.0", UIMin = "0.2", UIMax = "1.0"))
	float PreCookCompressionFactor;

	UFUNCTION()
	static TArray<FString> GetTargetPlatformOptions();
};
