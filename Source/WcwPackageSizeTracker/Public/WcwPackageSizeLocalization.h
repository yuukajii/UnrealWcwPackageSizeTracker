// Copyright (c) 2026 WinterCrownWORKS. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class WCWPACKAGESIZETRACKER_API FWcwPackageSizeLoc
{
public:
	/** Resolve "en" | "ja" | "zh" | "ko" for Editor menus and toast messages. */
	static FString ResolveEditorLangCode();

	/** Resolve viewer defaultLang ("auto" | "en" | "ja" | "zh" | "ko") from CLI override or Project Settings. */
	static FString ResolveViewerConfigLangCode(const FString& CliOverrideLang);

	static FText GetSubMenuLabel();
	static FText GetSubMenuTooltip();
	static FText GetEstimatePreCookLabel();
	static FText GetEstimatePreCookTooltip();
	static FText GetCollectCookedLabel();
	static FText GetCollectCookedTooltip();
	static FText GetOpenViewerLabel();
	static FText GetOpenViewerTooltip();

	static FText FormatReportUpdatedToast(const FString& HtmlPath);
	static FText FormatReportFailedToast(const FString& ErrorMsg);
	static FText FormatViewerMissingToast(const FString& ExpectedHtmlPath);
};
