// Copyright (c) 2026 WinterCrownWORKS. All Rights Reserved.

#include "WcwPackageSizeTrackerModule.h"
#include "WcwPackageSizeCollector.h"
#include "WcwPackageSizeLocalization.h"
#include "WcwPackageSizeSettings.h"

#include "Framework/Notifications/NotificationManager.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/Archive.h"
#include "ToolMenus.h"
#include "Widgets/Notifications/SNotificationList.h"

DEFINE_LOG_CATEGORY_STATIC(LogWcwPackageSizeModule, Log, All);

void FWcwPackageSizeTrackerModule::StartupModule()
{
	if (IsRunningCommandlet())
	{
		return;
	}

	UToolMenus::RegisterStartupCallback(
		FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FWcwPackageSizeTrackerModule::RegisterMenus));

	InitializeAutoWatchBaseline();
	AutoWatchTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateRaw(this, &FWcwPackageSizeTrackerModule::OnEditorAutoWatchTick),
		2.5f);
}

void FWcwPackageSizeTrackerModule::ShutdownModule()
{
	if (AutoWatchTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(AutoWatchTickerHandle);
		AutoWatchTickerHandle.Reset();
	}

	if (UToolMenus::TryGet())
	{
		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::Get()->UnregisterOwner(this);
	}
}

void FWcwPackageSizeTrackerModule::RegisterMenus()
{
	FToolMenuOwnerScoped OwnerScoped(this);

	UToolMenu* ToolsMenu = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu.Tools"));
	if (!ToolsMenu)
	{
		return;
	}

	FToolMenuSection& Section = ToolsMenu->FindOrAddSection(
		TEXT("WcwPackageSize"),
		FText::FromString(TEXT("WCW Package Size")));

	Section.AddSubMenu(
		TEXT("WcwPackageSizeSubMenu"),
		TAttribute<FText>::CreateLambda([]() { return FWcwPackageSizeLoc::GetSubMenuLabel(); }),
		TAttribute<FText>::CreateLambda([]() { return FWcwPackageSizeLoc::GetSubMenuTooltip(); }),
		FNewToolMenuDelegate::CreateRaw(this, &FWcwPackageSizeTrackerModule::PopulateSubMenu));
}

void FWcwPackageSizeTrackerModule::PopulateSubMenu(UToolMenu* SubMenu)
{
	if (!SubMenu)
	{
		return;
	}

	FToolMenuSection& SubSec = SubMenu->AddSection(
		TEXT("PackageSizeTracker"),
		FText::FromString(TEXT("Package Size Tracker")));

	SubSec.AddMenuEntry(
		TEXT("EstimatePreCookSize"),
		TAttribute<FText>::CreateLambda([]() { return FWcwPackageSizeLoc::GetEstimatePreCookLabel(); }),
		TAttribute<FText>::CreateLambda([]() { return FWcwPackageSizeLoc::GetEstimatePreCookTooltip(); }),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateRaw(this, &FWcwPackageSizeTrackerModule::OnRunPreCookEstimation)));

	SubSec.AddMenuEntry(
		TEXT("CollectLocalCookedSize"),
		TAttribute<FText>::CreateLambda([]() { return FWcwPackageSizeLoc::GetCollectCookedLabel(); }),
		TAttribute<FText>::CreateLambda([]() { return FWcwPackageSizeLoc::GetCollectCookedTooltip(); }),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateRaw(this, &FWcwPackageSizeTrackerModule::OnRunCookedCollection)));

	SubSec.AddMenuEntry(
		TEXT("OpenExistingHtmlViewer"),
		TAttribute<FText>::CreateLambda([]() { return FWcwPackageSizeLoc::GetOpenViewerLabel(); }),
		TAttribute<FText>::CreateLambda([]() { return FWcwPackageSizeLoc::GetOpenViewerTooltip(); }),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateRaw(this, &FWcwPackageSizeTrackerModule::OnOpenExistingHtmlViewer)));
}

void FWcwPackageSizeTrackerModule::OnRunPreCookEstimation()
{
	FWcwCollectOptions Options;
	Options.bIsPreCookEstimation = true;

	FString HtmlPath;
	FString ErrorMsg;
	if (FWcwPackageSizeCollector::ExecuteAndWriteReport(Options, HtmlPath, ErrorMsg))
	{
		if (!HtmlPath.IsEmpty())
		{
			ShowToastNotification(FWcwPackageSizeLoc::FormatReportUpdatedToast(HtmlPath), true);
			OpenHtmlViewerInBrowser(HtmlPath);
		}
	}
	else
	{
		ShowToastNotification(FWcwPackageSizeLoc::FormatReportFailedToast(ErrorMsg), false);
	}
}

void FWcwPackageSizeTrackerModule::OnRunCookedCollection()
{
	FWcwCollectOptions Options;
	Options.bIsPreCookEstimation = false;

	FString HtmlPath;
	FString ErrorMsg;
	if (FWcwPackageSizeCollector::ExecuteAndWriteReport(Options, HtmlPath, ErrorMsg))
	{
		// Advance baseline so AutoWatch does not duplicate the manual collection
		const UWcwPackageSizeSettings* Settings = GetDefault<UWcwPackageSizeSettings>();
		FDateTime LatestUtc = FDateTime::MinValue();
		TArray<FString> DummyContainers;
		if (Settings && ComputeLatestBuildArtifactTimestamp(Settings->DefaultTargetPlatform, LatestUtc, DummyContainers))
		{
			LastRecordedArtifactUtc = LatestUtc;
			PendingArtifactUtc = FDateTime::MinValue();
		}

		if (!HtmlPath.IsEmpty())
		{
			ShowToastNotification(FWcwPackageSizeLoc::FormatReportUpdatedToast(HtmlPath), true);
			OpenHtmlViewerInBrowser(HtmlPath);
		}
	}
	else
	{
		ShowToastNotification(FWcwPackageSizeLoc::FormatReportFailedToast(ErrorMsg), false);
	}
}

void FWcwPackageSizeTrackerModule::OnOpenExistingHtmlViewer()
{
	const UWcwPackageSizeSettings* Settings = GetDefault<UWcwPackageSizeSettings>();
	const FString PlatformName = Settings ? Settings->DefaultTargetPlatform : TEXT("Windows");
	const FString RawOutDir = Settings ? Settings->DefaultReportOutputDir : TEXT("Saved/PackageSizeViewer/{Platform}");
	const FString ReportDir = FWcwPackageSizeCollector::ResolveDirectoryPath(RawOutDir, PlatformName);
	const FString HtmlPath = FPaths::Combine(ReportDir, TEXT("index.html"));

	if (IFileManager::Get().FileExists(*HtmlPath))
	{
		OpenHtmlViewerInBrowser(HtmlPath);
	}
	else
	{
		ShowToastNotification(FWcwPackageSizeLoc::FormatViewerMissingToast(HtmlPath), false);
	}
}

void FWcwPackageSizeTrackerModule::OpenHtmlViewerInBrowser(const FString& HtmlPath) const
{
	if (HtmlPath.IsEmpty() || !IFileManager::Get().FileExists(*HtmlPath))
	{
		return;
	}

	FString FullPath = FPaths::ConvertRelativePathToFull(HtmlPath);
	FPaths::CollapseRelativeDirectories(FullPath);

	if (!FPlatformProcess::LaunchFileInDefaultExternalApplication(*FullPath))
	{
		FString UrlPath = FullPath;
		UrlPath.ReplaceInline(TEXT("\\"), TEXT("/"));
		const FString FileUrl = UrlPath.StartsWith(TEXT("//"))
			? (TEXT("file:") + UrlPath)
			: (TEXT("file:///") + UrlPath);
		FPlatformProcess::LaunchURL(*FileUrl, nullptr, nullptr);
	}
}

void FWcwPackageSizeTrackerModule::ShowToastNotification(const FText& Message, bool bSuccess) const
{
	FNotificationInfo Info(Message);
	Info.ExpireDuration = bSuccess ? 5.0f : 8.0f;
	Info.bFireAndForget = true;
	Info.bUseLargeFont = false;

	TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info);
	if (Item.IsValid())
	{
		Item->SetCompletionState(bSuccess ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
	}
}

bool FWcwPackageSizeTrackerModule::ComputeLatestBuildArtifactTimestamp(
	const FString& PlatformName,
	FDateTime& OutLatestUtc,
	TArray<FString>& OutContainerFiles) const
{
	OutLatestUtc = FDateTime::MinValue();
	OutContainerFiles.Reset();

	FString SavedBaseFull = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
	FPaths::CollapseRelativeDirectories(SavedBaseFull);

	IFileManager& FM = IFileManager::Get();

	TArray<FString> CandidatePlats;
	CandidatePlats.Add(PlatformName);
	CandidatePlats.AddUnique(PlatformName + TEXT("Client"));
	if (PlatformName.EndsWith(TEXT("Client"), ESearchCase::IgnoreCase))
	{
		CandidatePlats.AddUnique(PlatformName.LeftChop(6));
	}

	bool bFoundMetadataBin = false;
	for (const FString& PlatDir : CandidatePlats)
	{
		const FString BinPath = FPaths::Combine(
			SavedBaseFull, TEXT("Cooked"), PlatDir, FApp::GetProjectName(), TEXT("Metadata"), TEXT("DevelopmentAssetRegistry.bin"));
		if (FM.FileExists(*BinPath))
		{
			const FDateTime Ts = FM.GetTimeStamp(*BinPath);
			if (Ts > OutLatestUtc)
			{
				OutLatestUtc = Ts;
			}
			bFoundMetadataBin = true;
		}
	}

	if (!bFoundMetadataBin)
	{
		return false;
	}

	for (const FString& PlatDir : CandidatePlats)
	{
		const FString StageDir = FPaths::Combine(SavedBaseFull, TEXT("StagedBuilds"), PlatDir);
		if (!FM.DirectoryExists(*StageDir))
		{
			continue;
		}

		TArray<FString> FoundUtocs;
		FM.FindFilesRecursive(FoundUtocs, *StageDir, TEXT("*.utoc"), true, false);
		TArray<FString> FoundUcas;
		FM.FindFilesRecursive(FoundUcas, *StageDir, TEXT("*.ucas"), true, false);
		TArray<FString> FoundPaks;
		FM.FindFilesRecursive(FoundPaks, *StageDir, TEXT("*.pak"), true, false);

		OutContainerFiles.Append(FoundUtocs);
		OutContainerFiles.Append(FoundUcas);
		OutContainerFiles.Append(FoundPaks);
	}

	for (const FString& ContainerPath : OutContainerFiles)
	{
		const FDateTime Ts = FM.GetTimeStamp(*ContainerPath);
		if (Ts > OutLatestUtc)
		{
			OutLatestUtc = Ts;
		}
	}

	return OutLatestUtc > FDateTime::MinValue();
}

bool FWcwPackageSizeTrackerModule::IsAnyPackagerProcessRunning() const
{
	static const TCHAR* DefaultProcNames[] = {
		TEXT("AutomationTool"),
		TEXT("AutomationTool.exe"),
		TEXT("UnrealPak"),
		TEXT("UnrealPak.exe")
	};

	for (const TCHAR* Proc : DefaultProcNames)
	{
		if (FPlatformProcess::IsApplicationRunning(Proc))
		{
			return true;
		}
	}

	if (const UWcwPackageSizeSettings* Settings = GetDefault<UWcwPackageSizeSettings>())
	{
		for (const FString& ExtraProc : Settings->AdditionalPackagerProcessNames)
		{
			const FString Trimmed = ExtraProc.TrimStartAndEnd();
			if (!Trimmed.IsEmpty() && FPlatformProcess::IsApplicationRunning(*Trimmed))
			{
				return true;
			}
		}
	}

	return false;
}

bool FWcwPackageSizeTrackerModule::AreContainerFilesUnlocked(const TArray<FString>& ContainerFiles) const
{
	IFileManager& FM = IFileManager::Get();
	for (const FString& FilePath : ContainerFiles)
	{
		TUniquePtr<FArchive> Reader(FM.CreateFileReader(*FilePath, FILEREAD_Silent));
		if (!Reader.IsValid())
		{
			return false;
		}
	}
	return true;
}

void FWcwPackageSizeTrackerModule::InitializeAutoWatchBaseline()
{
	const UWcwPackageSizeSettings* Settings = GetDefault<UWcwPackageSizeSettings>();
	const FString PlatformName = Settings ? Settings->DefaultTargetPlatform : TEXT("Windows");

	FDateTime InitialUtc = FDateTime::MinValue();
	TArray<FString> DummyContainers;
	if (ComputeLatestBuildArtifactTimestamp(PlatformName, InitialUtc, DummyContainers))
	{
		LastRecordedArtifactUtc = InitialUtc;
	}
	bAutoWatchBaselineInitialized = true;
}

bool FWcwPackageSizeTrackerModule::OnEditorAutoWatchTick(float DeltaTime)
{
	const UWcwPackageSizeSettings* Settings = GetDefault<UWcwPackageSizeSettings>();
	if (!Settings || !Settings->bEnablePackageSizeTracker || !Settings->bAutoCollectOnEditorCookOrPackage)
	{
		return true;
	}

	if (!bAutoWatchBaselineInitialized)
	{
		InitializeAutoWatchBaseline();
		return true;
	}

	FDateTime CurrentLatestUtc = FDateTime::MinValue();
	TArray<FString> ContainerFiles;
	if (!ComputeLatestBuildArtifactTimestamp(Settings->DefaultTargetPlatform, CurrentLatestUtc, ContainerFiles))
	{
		return true;
	}

	if (CurrentLatestUtc <= LastRecordedArtifactUtc)
	{
		return true;
	}

	const double NowSec = FPlatformTime::Seconds();
	if (CurrentLatestUtc != PendingArtifactUtc)
	{
		PendingArtifactUtc = CurrentLatestUtc;
		PendingLastChangeRealTime = NowSec;
		return true;
	}

	// Wait for external UAT / UnrealPak processes to finish and file writes to settle for at least 5 seconds
	if (IsAnyPackagerProcessRunning())
	{
		PendingLastChangeRealTime = NowSec;
		return true;
	}

	if ((NowSec - PendingLastChangeRealTime) < 5.0)
	{
		return true;
	}

	if (!AreContainerFilesUnlocked(ContainerFiles))
	{
		PendingLastChangeRealTime = NowSec;
		return true;
	}

	LastRecordedArtifactUtc = CurrentLatestUtc;
	PendingArtifactUtc = FDateTime::MinValue();

	FString Prefix = Settings->EditorAutoBuildIdPrefix.TrimStartAndEnd();
	if (Prefix.IsEmpty())
	{
		Prefix = TEXT("PKG");
	}

	FWcwCollectOptions Options;
	Options.bIsPreCookEstimation = false;
	Options.PlatformName = Settings->DefaultTargetPlatform;
	Options.BuildId = FString::Printf(TEXT("%s_%s"), *Prefix, *FDateTime::Now().ToString(TEXT("%m%d_%H%M")));

	FString HtmlPath;
	FString ErrorMsg;
	if (FWcwPackageSizeCollector::ExecuteAndWriteReport(Options, HtmlPath, ErrorMsg))
	{
		UE_LOG(LogWcwPackageSizeModule, Display, TEXT("[WcwPackageSize] Auto-collected package size (%s): %s"), *Options.BuildId, *HtmlPath);
		if (!HtmlPath.IsEmpty())
		{
			ShowToastNotification(FWcwPackageSizeLoc::FormatReportUpdatedToast(HtmlPath), true);
			if (Settings->bAutoOpenBrowserOnAutoCollect)
			{
				OpenHtmlViewerInBrowser(HtmlPath);
			}
		}
	}
	else
	{
		UE_LOG(LogWcwPackageSizeModule, Warning, TEXT("[WcwPackageSize] Auto-collect failed: %s"), *ErrorMsg);
	}

	return true;
}

IMPLEMENT_MODULE(FWcwPackageSizeTrackerModule, WcwPackageSizeTracker)
