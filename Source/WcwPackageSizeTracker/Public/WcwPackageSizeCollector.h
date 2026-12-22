// Copyright (c) 2026 WinterCrownWORKS. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Misc/AES.h"
#include "Misc/Guid.h"

struct WCWPACKAGESIZETRACKER_API FWcwAssetSizeEntry
{
	FString PackagePath;
	FString AssetClass;
	FString ParentFolder;
	FString SubFolder;
	FString ChunkLabel;
	int64 SizeBytes = 0;
};

struct WCWPACKAGESIZETRACKER_API FWcwCollectOptions
{
	FString PlatformName;
	FString Changelist;
	FString BuildId;
	FString OverrideReportOutDir;
	FString OverrideCookedMetadataDir;
	FString OverrideStagedDir;
	FString OverrideViewerLanguage;
	bool bIsPreCookEstimation = false;
	bool bForceOverwriteHtml = false;
};

class WCWPACKAGESIZETRACKER_API FWcwPackageSizeCollector
{
public:
	static bool ExecuteAndWriteReport(const FWcwCollectOptions& Options, FString& OutIndexHtmlPath, FString& OutError);

	static int32 LoadCryptoKeysFromDefaultIni(TMap<FGuid, FAES::FAESKey>& OutDecryptionKeys);
	static FString ParseChunkLabelFromContainerFilename(const FString& ContainerPath);
	static FString ResolveDirectoryPath(const FString& RawSettingPath, const FString& PlatformName);
	static void SplitFolderHierarchy(const FString& PackagePath, int32 MaxDepth, FString& OutParentFolder, FString& OutSubFolder);
	static FString ConvertFsPathToPackagePath(const FString& InPath);
	static int32 LoadIoStoreCsvSizes(const FString& MetadataDir, TMap<FString, int64>& OutPackageToCompressedBytes);

	static bool CollectPostCookAssets(
		const FString& CookedDir,
		const FString& MetadataDir,
		const FString& StagedDir,
		const TArray<FString>& IgnorePrefixes,
		int32 FolderDepth,
		bool bReadCryptoIni,
		TArray<FWcwAssetSizeEntry>& OutAssets,
		TMap<FString, int64>& OutByChunkFromUtocFiles,
		FString& OutSourceMode,
		int64& OutTotalRawCookedBytes);

	static void ScanStagedDirectory(
		const FString& StagedDir,
		TMap<FString, int64>& OutByContainer,
		TMap<FString, int64>& OutStagedChunkContainerBytes,
		TArray<FWcwAssetSizeEntry>& OutNonAssetEntries,
		int64& OutTotalStagedBytes);

	static bool CollectPreCookEstimatedAssets(
		const FString& TargetPlatformName,
		const TArray<FString>& IgnorePrefixes,
		bool bRespectPackagingNeverCookDirs,
		bool bExcludeEditorOnlyPluginsAndClasses,
		int32 FolderDepth,
		float CompressionFactor,
		TArray<FWcwAssetSizeEntry>& OutAssets,
		FString& OutSourceMode,
		int64& OutEstimatedUncompressedBytes);

	static bool WriteViewerAndJsFiles(
		const FString& ReportDir,
		bool bForceOverwriteHtml,
		const FString& BuildId,
		const FString& Changelist,
		const FString& PlatformName,
		const FString& SourceMode,
		const FString& ViewerDefaultLang,
		int64 TotalEffectiveStagedBytes,
		int64 TotalCookedBytes,
		const TMap<FString, int64>& ByContainer,
		const TMap<FString, int64>& StagedChunkContainerBytes,
		TArray<FWcwAssetSizeEntry>& AllEntries,
		FString& OutIndexHtmlPath,
		FString& OutError);

	template <typename ChunkArrayType>
	static FString FormatChunkLabelFromIds(const ChunkArrayType& ChunkIds)
	{
		if (ChunkIds.Num() <= 0)
		{
			return TEXT("Chunk 0");
		}
		int32 SelectedId = ChunkIds[0];
		for (int32 Id : ChunkIds)
		{
			if (Id > 0)
			{
				SelectedId = Id;
				break;
			}
		}
		return FString::Printf(TEXT("Chunk %d"), FMath::Max(0, SelectedId));
	}
};
