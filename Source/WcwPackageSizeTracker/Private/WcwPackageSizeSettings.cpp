// Copyright (c) 2026 WinterCrownWORKS. All Rights Reserved.

#include "WcwPackageSizeSettings.h"
#include "Interfaces/ITargetPlatform.h"
#include "Interfaces/ITargetPlatformManagerModule.h"

UWcwPackageSizeSettings::UWcwPackageSizeSettings()
	: bEnablePackageSizeTracker(true)
	, Language(EWcwPackageSizeLanguage::Auto)
	, DefaultTargetPlatform(TEXT("Windows"))
	, bAutoReadCryptoKeysFromIni(true)
	, DefaultReportOutputDir(TEXT("Saved/PackageSizeViewer/{Platform}"))
	, bCopyViewerHtml(true)
	, bAlwaysOverwriteViewerHtml(true)
	, MaxHistoryCount(180)
	, MaxDetailAssets(5000)
	, InitialRequiredBudgetMB(0)
	, bAutoCollectOnEditorCookOrPackage(true)
	, bAutoOpenBrowserOnAutoCollect(false)
	, EditorAutoBuildIdPrefix(TEXT("PKG"))
	, FolderGroupingDepth(3)
	, bRespectPackagingNeverCookDirs(true)
	, bExcludeEditorOnlyPluginsAndClasses(true)
	, PreCookCompressionFactor(0.65f)
{
	InitialRequiredChunks = {
		TEXT("Global"),
		TEXT("Chunk 0"),
		TEXT("Non-Pak (Shaders)"),
		TEXT("Non-Pak (Binaries)")
	};

	IgnorePackagePrefixes = {
		TEXT("/Engine/"),
		TEXT("/Script/")
	};

	BinaryExtensions = {
		TEXT(".exe"),
		TEXT(".dll"),
		TEXT(".pdb"),
		TEXT(".so"),
		TEXT(".dylib")
	};

	{
		FWcwNonAssetCategoryRule MoviesRule;
		MoviesRule.CategoryName = TEXT("Movies");
		MoviesRule.Extensions = { TEXT(".bk2"), TEXT(".mp4"), TEXT(".webm") };
		NonAssetRules.Add(MoveTemp(MoviesRule));
	}
	{
		FWcwNonAssetCategoryRule AudioRule;
		AudioRule.CategoryName = TEXT("AudioBanks");
		AudioRule.Extensions = { TEXT(".bnk"), TEXT(".wem"), TEXT(".pck"), TEXT(".bank") };
		NonAssetRules.Add(MoveTemp(AudioRule));
	}
	{
		FWcwNonAssetCategoryRule ShadersRule;
		ShadersRule.CategoryName = TEXT("Shaders");
		ShadersRule.Extensions = { TEXT(".ushaderbytecode"), TEXT(".upipelinecache") };
		NonAssetRules.Add(MoveTemp(ShadersRule));
	}

	PreCookIgnorePrefixes = {
		TEXT("/Engine/"),
		TEXT("/Script/"),
		TEXT("/Game/Developers/"),
		TEXT("/Game/Collections/")
	};
}

TArray<FString> UWcwPackageSizeSettings::GetTargetPlatformOptions()
{
	TArray<FString> Result;
	Result.Add(TEXT("Windows"));

	if (ITargetPlatformManagerModule* TPM = FModuleManager::GetModulePtr<ITargetPlatformManagerModule>(TEXT("TargetPlatform")))
	{
		for (ITargetPlatform* Plat : TPM->GetTargetPlatforms())
		{
			if (Plat && !Plat->HasEditorOnlyData())
			{
				Result.AddUnique(Plat->PlatformName());
			}
		}
	}

	const TCHAR* CommonPlatforms[] = {
		TEXT("Windows"),
		TEXT("WindowsClient"),
		TEXT("Switch"),
		TEXT("PS5"),
		TEXT("PS4"),
		TEXT("XSX"),
		TEXT("WinGDK"),
		TEXT("Android_ASTC"),
		TEXT("IOS"),
		TEXT("Linux"),
		TEXT("Mac")
	};
	for (const TCHAR* Name : CommonPlatforms)
	{
		Result.AddUnique(FString(Name));
	}

	return Result;
}
