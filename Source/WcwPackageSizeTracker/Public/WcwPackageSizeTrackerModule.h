// Copyright (c) 2026 WinterCrownWORKS. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Misc/DateTime.h"
#include "Modules/ModuleInterface.h"

class UToolMenu;

class FWcwPackageSizeTrackerModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	void RegisterMenus();
	void PopulateSubMenu(UToolMenu* SubMenu);

	void OnRunPreCookEstimation();
	void OnRunCookedCollection();
	void OnOpenExistingHtmlViewer();

	void OpenHtmlViewerInBrowser(const FString& HtmlPath) const;
	void ShowToastNotification(const FText& Message, bool bSuccess) const;

	void InitializeAutoWatchBaseline();
	bool OnEditorAutoWatchTick(float DeltaTime);
	bool ComputeLatestBuildArtifactTimestamp(const FString& PlatformName, FDateTime& OutLatestUtc, TArray<FString>& OutContainerFiles) const;
	bool IsAnyPackagerProcessRunning() const;
	bool AreContainerFilesUnlocked(const TArray<FString>& ContainerFiles) const;

private:
	FTSTicker::FDelegateHandle AutoWatchTickerHandle;
	FDateTime LastRecordedArtifactUtc = FDateTime::MinValue();
	FDateTime PendingArtifactUtc = FDateTime::MinValue();
	double PendingLastChangeRealTime = 0.0;
	bool bAutoWatchBaselineInitialized = false;
};
