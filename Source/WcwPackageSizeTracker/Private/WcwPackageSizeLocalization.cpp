// Copyright (c) 2026 WinterCrownWORKS. All Rights Reserved.

#include "WcwPackageSizeLocalization.h"
#include "WcwPackageSizeSettings.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"

namespace WcwPackageSizeLocInternal
{
	static FString NormalizeExplicitLang(const FString& Raw)
	{
		const FString S = Raw.TrimStartAndEnd().ToLower();
		if (S.IsEmpty())
		{
			return FString();
		}
		if (S == TEXT("auto"))
		{
			return TEXT("auto");
		}
		if (S.StartsWith(TEXT("ja")) || S == TEXT("jp"))
		{
			return TEXT("ja");
		}
		if (S.StartsWith(TEXT("zh")))
		{
			return TEXT("zh");
		}
		if (S.StartsWith(TEXT("ko")) || S == TEXT("kr"))
		{
			return TEXT("ko");
		}
		if (S.StartsWith(TEXT("en")))
		{
			return TEXT("en");
		}
		return FString();
	}

	static FText Pick4(const TCHAR* En, const TCHAR* Ja, const TCHAR* Zh, const TCHAR* Ko)
	{
		const FString Lang = FWcwPackageSizeLoc::ResolveEditorLangCode();
		if (Lang == TEXT("ja")) return FText::FromString(Ja);
		if (Lang == TEXT("zh")) return FText::FromString(Zh);
		if (Lang == TEXT("ko")) return FText::FromString(Ko);
		return FText::FromString(En);
	}
}

FString FWcwPackageSizeLoc::ResolveEditorLangCode()
{
	const UWcwPackageSizeSettings* Settings = GetDefault<UWcwPackageSizeSettings>();
	if (Settings)
	{
		switch (Settings->Language)
		{
		case EWcwPackageSizeLanguage::English:           return TEXT("en");
		case EWcwPackageSizeLanguage::Japanese:          return TEXT("ja");
		case EWcwPackageSizeLanguage::SimplifiedChinese: return TEXT("zh");
		case EWcwPackageSizeLanguage::Korean:            return TEXT("ko");
		case EWcwPackageSizeLanguage::Auto:
		default:
			break;
		}
	}

	const FCultureRef Culture = FInternationalization::Get().GetCurrentLanguage();
	const FString Iso2 = Culture->GetTwoLetterISOLanguageName().ToLower();
	if (Iso2 == TEXT("ja")) return TEXT("ja");
	if (Iso2 == TEXT("zh")) return TEXT("zh");
	if (Iso2 == TEXT("ko")) return TEXT("ko");
	return TEXT("en");
}

FString FWcwPackageSizeLoc::ResolveViewerConfigLangCode(const FString& CliOverrideLang)
{
	const FString NormCli = WcwPackageSizeLocInternal::NormalizeExplicitLang(CliOverrideLang);
	if (!NormCli.IsEmpty())
	{
		return NormCli;
	}

	const UWcwPackageSizeSettings* Settings = GetDefault<UWcwPackageSizeSettings>();
	if (!Settings)
	{
		return TEXT("auto");
	}

	switch (Settings->Language)
	{
	case EWcwPackageSizeLanguage::English:           return TEXT("en");
	case EWcwPackageSizeLanguage::Japanese:          return TEXT("ja");
	case EWcwPackageSizeLanguage::SimplifiedChinese: return TEXT("zh");
	case EWcwPackageSizeLanguage::Korean:            return TEXT("ko");
	case EWcwPackageSizeLanguage::Auto:
	default:
		return TEXT("auto");
	}
}

FText FWcwPackageSizeLoc::GetSubMenuLabel()
{
	return FText::FromString(TEXT("Wcw Package Size"));
}

FText FWcwPackageSizeLoc::GetSubMenuTooltip()
{
	return WcwPackageSizeLocInternal::Pick4(
		TEXT("Pre-Cook package size estimation and Post-Cook/IoStore history viewer"),
		TEXT("Pre-Cook パッケージサイズ高速推定および Post-Cook / IoStore 履歴ビューア"),
		TEXT("Pre-Cook 包体大小预估与 Post-Cook / IoStore 历史查看器"),
		TEXT("Pre-Cook 패키지 크기 추정 및 Post-Cook / IoStore 히스토리 뷰어"));
}

FText FWcwPackageSizeLoc::GetEstimatePreCookLabel()
{
	return WcwPackageSizeLocInternal::Pick4(
		TEXT("Estimate Pre-Cook Size (Open Viewer)"),
		TEXT("Pre-Cook サイズ推定を実行 (ビューアを開く)"),
		TEXT("预估 Pre-Cook 包体大小 (打开查看器)"),
		TEXT("Pre-Cook 크기 추정 실행 (뷰어 열기)"));
}

FText FWcwPackageSizeLoc::GetEstimatePreCookTooltip()
{
	return WcwPackageSizeLocInternal::Pick4(
		TEXT("Estimate target platform package size without running Cook, and open the HTML report"),
		TEXT("Cookを実行せずに対象プラットフォームのパッケージ容量を高速推定し、HTMLレポートを開きます"),
		TEXT("无需执行 Cook 即可预估目标平台包体大小并打开 HTML 报告"),
		TEXT("Cook을 실행하지 않고 대상 플랫폼 패키지 크기를 추정하여 HTML 리포트를 엽니다"));
}

FText FWcwPackageSizeLoc::GetCollectCookedLabel()
{
	return WcwPackageSizeLocInternal::Pick4(
		TEXT("Collect Local Cooked/Staged Size (Open Viewer)"),
		TEXT("ローカル Cook/Stage 実績を集計 (ビューアを開く)"),
		TEXT("收集本地 Cooked/Staged 实际大小 (打开查看器)"),
		TEXT("로컬 Cooked/Staged 실제 크기 집계 (뷰어 열기)"));
}

FText FWcwPackageSizeLoc::GetCollectCookedTooltip()
{
	return WcwPackageSizeLocInternal::Pick4(
		TEXT("Collect actual package and IoStore (.utoc) sizes from Saved/Cooked and Saved/StagedBuilds, and open the HTML report"),
		TEXT("Saved/Cooked と Saved/StagedBuilds から IoStore (.utoc) 圧縮後サイズを集計し、HTMLレポートを開きます"),
		TEXT("从 Saved/Cooked 与 Saved/StagedBuilds 收集实际 IoStore (.utoc) 压缩大小并打开 HTML 报告"),
		TEXT("Saved/Cooked 및 Saved/StagedBuilds에서 실제 IoStore (.utoc) 압축 크기를 집계하고 HTML 리포트를 엽니다"));
}

FText FWcwPackageSizeLoc::GetOpenViewerLabel()
{
	return WcwPackageSizeLocInternal::Pick4(
		TEXT("Open Existing HTML Viewer"),
		TEXT("出力済みの HTML ビューアを開く"),
		TEXT("打开现有 HTML 查看器"),
		TEXT("기존 HTML 뷰어 열기"));
}

FText FWcwPackageSizeLoc::GetOpenViewerTooltip()
{
	return WcwPackageSizeLocInternal::Pick4(
		TEXT("Open the existing index.html report in your default browser without re-running collection"),
		TEXT("再集計を行わず、既に出力されている index.html をブラウザで開きます"),
		TEXT("不重新收集，直接在默认浏览器中打开已生成的 index.html"),
		TEXT("재집계 없이 이미 생성된 index.html 리포트를 기본 브라우저에서 엽니다"));
}

FText FWcwPackageSizeLoc::FormatReportUpdatedToast(const FString& HtmlPath)
{
	const FString Lang = ResolveEditorLangCode();
	if (Lang == TEXT("ja"))
	{
		return FText::FromString(FString::Printf(TEXT("[WcwPackageSize] レポートを更新しました:\n%s"), *HtmlPath));
	}
	if (Lang == TEXT("zh"))
	{
		return FText::FromString(FString::Printf(TEXT("[WcwPackageSize] 报告已更新:\n%s"), *HtmlPath));
	}
	if (Lang == TEXT("ko"))
	{
		return FText::FromString(FString::Printf(TEXT("[WcwPackageSize] 리포트 업데이트 완료:\n%s"), *HtmlPath));
	}
	return FText::FromString(FString::Printf(TEXT("[WcwPackageSize] Report updated:\n%s"), *HtmlPath));
}

FText FWcwPackageSizeLoc::FormatReportFailedToast(const FString& ErrorMsg)
{
	const FString Lang = ResolveEditorLangCode();
	if (Lang == TEXT("ja"))
	{
		return FText::FromString(FString::Printf(TEXT("[WcwPackageSize] 集計失敗:\n%s"), *ErrorMsg));
	}
	if (Lang == TEXT("zh"))
	{
		return FText::FromString(FString::Printf(TEXT("[WcwPackageSize] 收集失败:\n%s"), *ErrorMsg));
	}
	if (Lang == TEXT("ko"))
	{
		return FText::FromString(FString::Printf(TEXT("[WcwPackageSize] 집계 실패:\n%s"), *ErrorMsg));
	}
	return FText::FromString(FString::Printf(TEXT("[WcwPackageSize] Collection failed:\n%s"), *ErrorMsg));
}

FText FWcwPackageSizeLoc::FormatViewerMissingToast(const FString& ExpectedHtmlPath)
{
	const FString Lang = ResolveEditorLangCode();
	if (Lang == TEXT("ja"))
	{
		return FText::FromString(FString::Printf(TEXT("[WcwPackageSize] index.html がまだ生成されていません:\n%s"), *ExpectedHtmlPath));
	}
	if (Lang == TEXT("zh"))
	{
		return FText::FromString(FString::Printf(TEXT("[WcwPackageSize] 尚未生成 index.html:\n%s"), *ExpectedHtmlPath));
	}
	if (Lang == TEXT("ko"))
	{
		return FText::FromString(FString::Printf(TEXT("[WcwPackageSize] index.html이 아직 생성되지 않았습니다:\n%s"), *ExpectedHtmlPath));
	}
	return FText::FromString(FString::Printf(TEXT("[WcwPackageSize] index.html not found yet:\n%s"), *ExpectedHtmlPath));
}
