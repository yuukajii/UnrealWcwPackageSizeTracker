// Copyright (c) 2026 WinterCrownWORKS. All Rights Reserved.

#include "WcwPackageSizeCommandlet.h"
#include "WcwPackageSizeCollector.h"
#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY_STATIC(LogWcwPackageSizeCmd, Log, All);

UWcwPackageSizeCommandlet::UWcwPackageSizeCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
	ShowErrorCount = true;
}

int32 UWcwPackageSizeCommandlet::Main(const FString& Params)
{
	FWcwCollectOptions Options;

	FParse::Value(*Params, TEXT("-Platform="), Options.PlatformName);
	FParse::Value(*Params, TEXT("-CL="), Options.Changelist);
	FParse::Value(*Params, TEXT("-BuildId="), Options.BuildId);
	FParse::Value(*Params, TEXT("-OutDir="), Options.OverrideReportOutDir);
	FParse::Value(*Params, TEXT("-MetadataDir="), Options.OverrideCookedMetadataDir);
	FParse::Value(*Params, TEXT("-StagedDir="), Options.OverrideStagedDir);
	FParse::Value(*Params, TEXT("-Lang="), Options.OverrideViewerLanguage);

	Options.PlatformName = Options.PlatformName.TrimStartAndEnd().TrimQuotes();
	Options.Changelist = Options.Changelist.TrimStartAndEnd().TrimQuotes();
	Options.BuildId = Options.BuildId.TrimStartAndEnd().TrimQuotes();
	Options.OverrideReportOutDir = Options.OverrideReportOutDir.TrimStartAndEnd().TrimQuotes();
	Options.OverrideCookedMetadataDir = Options.OverrideCookedMetadataDir.TrimStartAndEnd().TrimQuotes();
	Options.OverrideStagedDir = Options.OverrideStagedDir.TrimStartAndEnd().TrimQuotes();
	Options.OverrideViewerLanguage = Options.OverrideViewerLanguage.TrimStartAndEnd().TrimQuotes();

	Options.bIsPreCookEstimation = FParse::Param(*Params, TEXT("PreCook"));
	Options.bForceOverwriteHtml = FParse::Param(*Params, TEXT("OverwriteHtml"));

	UE_LOG(LogWcwPackageSizeCmd, Display,
		TEXT("[WcwPackageSize] Running Commandlet (Mode=%s, Platform=%s, CL=%s, BuildId=%s, OutDir=%s)"),
		Options.bIsPreCookEstimation ? TEXT("PreCook") : TEXT("PostCook"),
		Options.PlatformName.IsEmpty() ? TEXT("<Default>") : *Options.PlatformName,
		Options.Changelist.IsEmpty() ? TEXT("<Auto>") : *Options.Changelist,
		Options.BuildId.IsEmpty() ? TEXT("<Auto>") : *Options.BuildId,
		Options.OverrideReportOutDir.IsEmpty() ? TEXT("<Default>") : *Options.OverrideReportOutDir);

	FString IndexHtmlPath;
	FString ErrorMsg;
	if (!FWcwPackageSizeCollector::ExecuteAndWriteReport(Options, IndexHtmlPath, ErrorMsg))
	{
		UE_LOG(LogWcwPackageSizeCmd, Error, TEXT("[WcwPackageSize] Collection failed: %s"), *ErrorMsg);
		return 1;
	}

	UE_LOG(LogWcwPackageSizeCmd, Display, TEXT("[WcwPackageSize] Report ready: %s"), *IndexHtmlPath);
	return 0;
}
