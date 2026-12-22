#include "WcwPackageSizeCollector.h"
#include "WcwPackageSizeSettings.h"
#include "WcwPackageSizeLocalization.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/AssetRegistryState.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Texture.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureLODSettings.h"
#include "HAL/FileManager.h"
#include "IO/IoDispatcher.h"
#include "IO/PackageId.h"

#if __has_include("IO/IoChunkId.h")
#include "IO/IoChunkId.h"
#endif

#if __has_include("IO/IoStore.h")
#include "IO/IoStore.h"
#define WCW_HAS_IOSTORE_READER 1
#else
#define WCW_HAS_IOSTORE_READER 0
#endif

#include "Interfaces/IPluginManager.h"
#include "ModuleDescriptor.h"
#include "PluginDescriptor.h"
#include "Interfaces/ITargetPlatform.h"
#include "Interfaces/ITargetPlatformManagerModule.h"
#include "Misc/App.h"
#include "Misc/Base64.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "PixelFormat.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"
#include "Serialization/Archive.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

DEFINE_LOG_CATEGORY_STATIC(LogWcwPackageSize, Log, All);

namespace WcwPackageSizeInternal
{
	struct FUtocPackageSizeResult
	{
		int64 CompressedBytes = 0;
		FString PrimaryChunkLabel;
		int64 PrimaryChunkBytes = 0;
	};

	static FString SanitizeFileId(const FString& InStr)
	{
		FString Result;
		Result.Reserve(InStr.Len());
		for (TCHAR Ch : InStr)
		{
			if (FChar::IsAlnum(Ch) || Ch == TEXT('_') || Ch == TEXT('-') || Ch == TEXT('.'))
			{
				Result.AppendChar(Ch);
			}
			else
			{
				Result.AppendChar(TEXT('_'));
			}
		}
		return Result.IsEmpty() ? TEXT("BUILD") : Result;
	}

	static uint32 ComputeFnv1a32(const FString& InText)
	{
		uint32 Hash = 2166136261u;
		for (TCHAR Ch : InText)
		{
			Hash ^= static_cast<uint32>(Ch);
			Hash *= 16777619u;
		}
		return Hash;
	}

	static bool StartsWithAnyPrefix(const FString& Path, const TArray<FString>& Prefixes)
	{
		for (const FString& Prefix : Prefixes)
		{
			if (!Prefix.IsEmpty() && Path.StartsWith(Prefix, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		return false;
	}

	static bool DecodeBase64ToAesKey(const FString& Base64KeyStr, FAES::FAESKey& OutKey)
	{
		const FString Trimmed = Base64KeyStr.TrimStartAndEnd().TrimQuotes();
		if (Trimmed.IsEmpty())
		{
			return false;
		}
		TArray<uint8> DecodedBytes;
		if (!FBase64::Decode(Trimmed, DecodedBytes) || DecodedBytes.Num() < FAES::FAESKey::KeySize)
		{
			return false;
		}
		FMemory::Memcpy(OutKey.Key, DecodedBytes.GetData(), FAES::FAESKey::KeySize);
		return true;
	}

	static ITargetPlatform* FindTargetPlatformByName(const FString& PlatformName)
	{
		ITargetPlatformManagerModule& TPM = GetTargetPlatformManagerRef();
		const TArray<ITargetPlatform*>& Platforms = TPM.GetTargetPlatforms();

		for (ITargetPlatform* Plat : Platforms)
		{
			if (Plat && Plat->PlatformName().Equals(PlatformName, ESearchCase::IgnoreCase))
			{
				return Plat;
			}
		}
		for (ITargetPlatform* Plat : Platforms)
		{
			if (Plat && !Plat->HasEditorOnlyData() && Plat->PlatformName().StartsWith(PlatformName, ESearchCase::IgnoreCase))
			{
				return Plat;
			}
		}
		return TPM.GetRunningTargetPlatform();
	}

	static void BuildTextureGroupLookupMap(TMap<FString, int32>& OutMap)
	{
		OutMap.Reset();
		if (const UEnum* TexGroupEnum = FindFirstObject<UEnum>(TEXT("TextureGroup"), EFindFirstObjectOptions::NativeFirst))
		{
			const int32 Count = TexGroupEnum->NumEnums() - 1; // exclude _MAX
			for (int32 i = 0; i < Count; ++i)
			{
				const int64 Val = TexGroupEnum->GetValueByIndex(i);
				if (Val >= 0 && Val < TEXTUREGROUP_MAX)
				{
					const FString FullName = TexGroupEnum->GetNameStringByIndex(i);
					OutMap.Add(FullName.ToLower(), static_cast<int32>(Val));
					if (FullName.StartsWith(TEXT("TEXTUREGROUP_"), ESearchCase::IgnoreCase))
					{
						OutMap.Add(FullName.Mid(13).ToLower(), static_cast<int32>(Val));
					}
				}
			}
		}
	}

	static void AppendPackagingNeverCookPrefixes(TArray<FString>& InOutIgnorePrefixes)
	{
		if (!GConfig)
		{
			return;
		}
		TArray<FString> RawEntries;
		GConfig->GetArray(TEXT("/Script/UnrealEd.ProjectPackagingSettings"), TEXT("DirectoriesToNeverCook"), RawEntries, GGameIni);
		for (const FString& Entry : RawEntries)
		{
			FString ParsedPath;
			if (FParse::Value(*Entry, TEXT("Path="), ParsedPath))
			{
				ParsedPath = ParsedPath.TrimStartAndEnd().TrimQuotes();
				const int32 CloseParen = ParsedPath.Find(TEXT(")"));
				if (CloseParen != INDEX_NONE)
				{
					ParsedPath.LeftInline(CloseParen);
					ParsedPath = ParsedPath.TrimQuotes();
				}
				if (!ParsedPath.IsEmpty())
				{
					if (!ParsedPath.EndsWith(TEXT("/")))
					{
						ParsedPath += TEXT("/");
					}
					InOutIgnorePrefixes.AddUnique(ParsedPath);
				}
			}
		}
	}

	/**
	 * Append mount prefixes for enabled Plugins that have NO Runtime/Client modules (pure Editor / UncookedOnly / DeveloperTool / Program plugins),
	 * as well as internal "/UnitTests/" and "/PreviewContent/" paths inside Engine plugins that are stripped during Game Cook.
	 */
	static void AppendEditorOnlyPluginMountPrefixes(TArray<FString>& InOutIgnorePrefixes)
	{
		const TArray<TSharedRef<IPlugin>> EnabledPlugins = IPluginManager::Get().GetEnabledPluginsWithContent();
		for (const TSharedRef<IPlugin>& Plugin : EnabledPlugins)
		{
			FString MountRoot = Plugin->GetMountedAssetPath();
			if (MountRoot.IsEmpty() || MountRoot.Equals(TEXT("/Game/"), ESearchCase::IgnoreCase))
			{
				continue;
			}
			if (!MountRoot.EndsWith(TEXT("/")))
			{
				MountRoot += TEXT("/");
			}

			const FPluginDescriptor& Desc = Plugin->GetDescriptor();
			bool bIsPureEditorPlugin = false;

			if (Desc.Modules.Num() > 0)
			{
				bool bHasAnyCookedRuntimeModule = false;
				for (const FModuleDescriptor& Mod : Desc.Modules)
				{
					switch (Mod.Type)
					{
					case EHostType::Runtime:
					case EHostType::RuntimeNoCommandlet:
					case EHostType::RuntimeAndProgram:
					case EHostType::CookedOnly:
					case EHostType::ClientOnly:
					case EHostType::ClientOnlyNoCommandlet:
						bHasAnyCookedRuntimeModule = true;
						break;
					default:
						break;
					}
					if (bHasAnyCookedRuntimeModule)
					{
						break;
					}
				}
				bIsPureEditorPlugin = !bHasAnyCookedRuntimeModule;
			}
			else
			{
				// Content-only plugin without C++ modules: check if explicitly marked Editor category or Editor-named engine tool
				const FString PlugName = Plugin->GetName();
				if (Plugin->GetType() == EPluginType::Engine &&
					(PlugName.EndsWith(TEXT("Editor"), ESearchCase::IgnoreCase) ||
					 PlugName.Contains(TEXT("UnitTest"), ESearchCase::IgnoreCase)))
				{
					bIsPureEditorPlugin = true;
				}
			}

			if (bIsPureEditorPlugin)
			{
				InOutIgnorePrefixes.AddUnique(MountRoot);
			}
			else if (Plugin->GetType() == EPluginType::Engine)
			{
				// Exclude internal unit-test / editor-preview folders inside Engine runtime plugins (e.g. /MeshPartition/UnitTests/, /Landmass/PreviewContent/)
				InOutIgnorePrefixes.AddUnique(MountRoot + TEXT("UnitTests/"));
				InOutIgnorePrefixes.AddUnique(MountRoot + TEXT("UnitTest/"));
				InOutIgnorePrefixes.AddUnique(MountRoot + TEXT("PreviewContent/"));
			}
		}
	}

	static bool IsEditorOnlyAssetClass(const FString& ClassName)
	{
		if (ClassName.StartsWith(TEXT("EditorUtility"), ESearchCase::IgnoreCase) ||
			ClassName == TEXT("ActorFolder") ||
			ClassName == TEXT("ConcertAssetContainer") ||
			ClassName == TEXT("TaggedAssetBrowserConfiguration") ||
			ClassName == TEXT("MoviePipelineMasterConfig") ||
			ClassName == TEXT("MovieGraphConfig") ||
			ClassName == TEXT("NiagaraScript") ||
			ClassName == TEXT("NiagaraParameterDefinitions") ||
			(ClassName.EndsWith(TEXT("Pipeline"), ESearchCase::IgnoreCase) && ClassName.StartsWith(TEXT("Interchange"), ESearchCase::IgnoreCase)))
		{
			return true;
		}
		return false;
	}

	/**
	 * Estimate unloaded Texture2D / TextureCube / VolumeTexture platform size purely from AssetRegistry tags
	 * (Dimensions, CompressionSettings, HasAlphaChannel, LODGroup, LODBias, MaxTextureSize, MipGenSettings, Format)
	 * combined with target platform UTextureLODSettings and package DiskSize bounds (including power-of-two UDIM grids
	 * like 8x8 1K = 8192x8192 or 4x4 4K = 16384x16384, and LongLat HDRI TextureCubes), without triggering LoadObject.
	 */
	static int64 EstimateUnloadedTextureBytesFromTags(
		const FAssetData& Asset,
		const FString& ClassName,
		int64 PackageDiskBytes,
		const UTextureLODSettings* LODSettings,
		const TMap<FString, int32>& TexGroupLookup,
		bool bIsAstcMobilePlatform)
	{
		FString DimensionsStr;
		if (!Asset.GetTagValue(FName(TEXT("Dimensions")), DimensionsStr) || DimensionsStr.IsEmpty())
		{
			return 0;
		}

		TArray<FString> DimParts;
		DimensionsStr.ParseIntoArray(DimParts, TEXT("x"), true);
		if (DimParts.Num() < 2)
		{
			return 0;
		}

		const int32 SourceW = FCString::Atoi(*DimParts[0].TrimStartAndEnd());
		const int32 SourceH = FCString::Atoi(*DimParts[1].TrimStartAndEnd());
		const int32 SourceD = (DimParts.Num() >= 3) ? FMath::Max(1, FCString::Atoi(*DimParts[2].TrimStartAndEnd())) : 1;
		if (SourceW <= 0 || SourceH <= 0)
		{
			return 0;
		}

		// 1. Resolve TextureGroup & Platform LODSettings (LODBias + MaxLODSize)
		int32 ResolvedGroupIdx = static_cast<int32>(TEXTUREGROUP_World);
		FString LodGroupTag;
		if (Asset.GetTagValue(FName(TEXT("LODGroup")), LodGroupTag) && !LodGroupTag.IsEmpty())
		{
			if (const int32* FoundIdx = TexGroupLookup.Find(LodGroupTag.TrimStartAndEnd().ToLower()))
			{
				ResolvedGroupIdx = *FoundIdx;
			}
		}

		int32 AssetLodBias = 0;
		FString LodBiasTag;
		if (Asset.GetTagValue(FName(TEXT("LODBias")), LodBiasTag) && !LodBiasTag.IsEmpty())
		{
			AssetLodBias = FCString::Atoi(*LodBiasTag);
		}

		int32 ExplicitMaxTexSize = 0;
		FString MaxTexSizeTag;
		if (Asset.GetTagValue(FName(TEXT("MaxTextureSize")), MaxTexSizeTag) && !MaxTexSizeTag.IsEmpty())
		{
			ExplicitMaxTexSize = FMath::Max(0, FCString::Atoi(*MaxTexSizeTag));
		}

		int32 EffectiveMaxSize = ExplicitMaxTexSize;
		int32 GroupLodBias = 0;
		if (LODSettings && ResolvedGroupIdx >= 0 && ResolvedGroupIdx < TEXTUREGROUP_MAX)
		{
			const FTextureLODGroup& GroupInfo = LODSettings->GetTextureLODGroup(static_cast<TextureGroup>(ResolvedGroupIdx));
			GroupLodBias = GroupInfo.LODBias;
			if (GroupInfo.MaxLODSize > 0 && (EffectiveMaxSize <= 0 || GroupInfo.MaxLODSize < EffectiveMaxSize))
			{
				EffectiveMaxSize = GroupInfo.MaxLODSize;
			}
		}

		FString VtTag;
		const bool bIsVirtualTex =
			(Asset.GetTagValue(FName(TEXT("VirtualTextureStreaming")), VtTag) || Asset.GetTagValue(FName(TEXT("Virtual Texture Streaming")), VtTag)) &&
			VtTag.Equals(TEXT("True"), ESearchCase::IgnoreCase);

		const bool bIsExplicitMultiTileCanvas =
			ClassName == TEXT("Texture2D") &&
			(SourceW > 16384 || SourceH > 16384 ||
			 (bIsVirtualTex && (!FMath::IsPowerOfTwo(SourceW) || !FMath::IsPowerOfTwo(SourceH))));

		// 2. Resolve Bits Per Pixel (BPP) from CompressionSettings & HasAlphaChannel tags
		FString CompTag;
		Asset.GetTagValue(FName(TEXT("CompressionSettings")), CompTag);
		const FString CompLower = CompTag.ToLower();

		FString AlphaTag;
		const bool bHasAlpha = Asset.GetTagValue(FName(TEXT("HasAlphaChannel")), AlphaTag) &&
			AlphaTag.Equals(TEXT("True"), ESearchCase::IgnoreCase);

		double BitsPerPixel = 8.0;
		if (CompLower.Contains(TEXT("hdr_f32")))
		{
			BitsPerPixel = 128.0;
		}
		else if (CompLower.Contains(TEXT("hdr_compressed")) || CompLower.Contains(TEXT("bc6")))
		{
			BitsPerPixel = 8.0;
		}
		else if (CompLower.Contains(TEXT("hdr")))
		{
			BitsPerPixel = (ClassName == TEXT("TextureCube") && !bIsAstcMobilePlatform) ? 16.0 : 64.0;
		}
		else if (CompLower.Contains(TEXT("vectordisplacement")) ||
				 CompLower.Contains(TEXT("editoricon")) ||
				 CompLower.Contains(TEXT("userinterface2d")))
		{
			BitsPerPixel = 32.0; // Uncompressed BGRA8 / RGBA8
		}
		else if (CompLower.Contains(TEXT("singlefloat")))
		{
			BitsPerPixel = 32.0; // R32F
		}
		else if (CompLower.Contains(TEXT("halffloat")))
		{
			BitsPerPixel = 16.0; // R16F
		}
		else if (CompLower.Contains(TEXT("bc7")) || CompLower.Contains(TEXT("normalmap")))
		{
			BitsPerPixel = 8.0; // BC7 / BC5 (or ASTC 4x4)
		}
		else if (CompLower.Contains(TEXT("alpha")))
		{
			BitsPerPixel = 4.0; // BC4
		}
		else if (CompLower.Contains(TEXT("grayscale")) || CompLower.Contains(TEXT("distancefieldfont")) || CompLower.Contains(TEXT("displacementmap")))
		{
			BitsPerPixel = 8.0; // G8 / R8
		}
		else if (CompLower.Contains(TEXT("masks")))
		{
			BitsPerPixel = bHasAlpha ? 8.0 : (bIsAstcMobilePlatform ? 5.12 : 4.0);
		}
		else
		{
			if (bIsAstcMobilePlatform)
			{
				BitsPerPixel = bHasAlpha ? 6.4 : 3.56;
			}
			else
			{
				BitsPerPixel = bHasAlpha ? 8.0 : 4.0;
			}
		}

		const int32 TotalLodBias = FMath::Max(0, AssetLodBias + GroupLodBias);

		// Helper lambda to estimate real occupied Virtual Texture bytes from .uasset DiskSize
		auto CalcDiskBasedVtEstimate = [&]() -> int64
		{
			FString SrcFmtTag;
			Asset.GetTagValue(FName(TEXT("Format")), SrcFmtTag);
			double SourceRatioToCooked = (BitsPerPixel <= 4.5) ? 0.45 : ((BitsPerPixel <= 8.5) ? 0.80 : 1.15);
			if (SrcFmtTag.Contains(TEXT("16"), ESearchCase::IgnoreCase))
			{
				SourceRatioToCooked *= 0.55;
			}
			if (TotalLodBias > 0)
			{
				SourceRatioToCooked /= static_cast<double>(1 << FMath::Min(6, TotalLodBias * 2));
			}
			return FMath::Max<int64>(1024, static_cast<int64>(static_cast<double>(PackageDiskBytes) * SourceRatioToCooked));
		};

		// 3. Special handling for TextureCube (Equirectangular 2:1 LongLat HDRI vs Cubemap faces)
		if (ClassName == TEXT("TextureCube"))
		{
			int32 FaceExtent = SourceH;
			if (SourceW >= SourceH * 2)
			{
				// UE ComputeLongLatCubemapExtents defaults LongLat cubemap face extent to 512 when MaxTextureSize == 0
				const int32 DefaultCubeCap = (ExplicitMaxTexSize > 0) ? ExplicitMaxTexSize : 512;
				const int32 UnclampedFace = 1 << FMath::FloorLog2(FMath::Max(1, SourceW / 2));
				FaceExtent = FMath::Clamp(UnclampedFace >> TotalLodBias, 16, DefaultCubeCap);
			}
			else
			{
				FaceExtent = FMath::Max(1, FaceExtent >> TotalLodBias);
			}

			if (EffectiveMaxSize > 0 && FaceExtent > EffectiveMaxSize)
			{
				FaceExtent = EffectiveMaxSize;
			}

			const double CubeTopBytes = (static_cast<double>(FaceExtent) * static_cast<double>(FaceExtent) * 6.0 * BitsPerPixel) / 8.0;
			const int64 CubeTotal = FMath::Max<int64>(64, static_cast<int64>(CubeTopBytes * 1.3334));
			if (PackageDiskBytes > 0)
			{
				return FMath::Min<int64>(CubeTotal, FMath::Max<int64>(16 * 1024 * 1024, PackageDiskBytes * 2));
			}
			return CubeTotal;
		}

		// 4. Special handling for UDIM / Sparse Virtual Textures (non-power-of-two OR >16K UDIM canvas)
		if (bIsExplicitMultiTileCanvas && PackageDiskBytes > 0)
		{
			const int64 DiskBasedVtBytes = CalcDiskBasedVtEstimate();
			const int32 VtEffW = FMath::Max(1, SourceW >> TotalLodBias);
			const int32 VtEffH = FMath::Max(1, SourceH >> TotalLodBias);
			const int64 DenseCanvasBytes = static_cast<int64>(((static_cast<double>(VtEffW) * static_cast<double>(VtEffH) * BitsPerPixel) / 8.0) * 1.3334);
			return FMath::Min<int64>(DenseCanvasBytes, DiskBasedVtBytes);
		}

		// 5. Standard Texture2D / VolumeTexture calculation
		int32 EffW = FMath::Max(1, SourceW >> TotalLodBias);
		int32 EffH = FMath::Max(1, SourceH >> TotalLodBias);
		if (!bIsVirtualTex && EffectiveMaxSize > 0)
		{
			while ((EffW > EffectiveMaxSize || EffH > EffectiveMaxSize) && (EffW > 1 || EffH > 1))
			{
				EffW = FMath::Max(1, EffW >> 1);
				EffH = FMath::Max(1, EffH >> 1);
			}
		}

		FString MipGenTag;
		Asset.GetTagValue(FName(TEXT("MipGenSettings")), MipGenTag);
		bool bHasMips = true;
		if (MipGenTag.Contains(TEXT("NoMipmaps"), ESearchCase::IgnoreCase))
		{
			bHasMips = false;
		}
		else if (ResolvedGroupIdx == TEXTUREGROUP_UI ||
				 ResolvedGroupIdx == TEXTUREGROUP_Pixels2D ||
				 ResolvedGroupIdx == TEXTUREGROUP_ColorLookupTable ||
				 ResolvedGroupIdx == TEXTUREGROUP_Bokeh ||
				 ResolvedGroupIdx == TEXTUREGROUP_IESLightProfile)
		{
			if (MipGenTag.IsEmpty() || MipGenTag.Contains(TEXT("FromTextureGroup"), ESearchCase::IgnoreCase))
			{
				bHasMips = false;
			}
		}
		else if (!bIsVirtualTex && (!FMath::IsPowerOfTwo(EffW) || !FMath::IsPowerOfTwo(EffH)))
		{
			bHasMips = false;
		}

		const double TopMipBytes = (static_cast<double>(EffW) * static_cast<double>(EffH) * static_cast<double>(SourceD) * BitsPerPixel) / 8.0;
		const int64 ComputedBytes = FMath::Max<int64>(64, static_cast<int64>(bHasMips ? (TopMipBytes * 1.3334) : TopMipBytes));

		// 6. Catch Power-of-Two UDIM grids <= 16384px (e.g. 8x8 UDIM of 1K = 8192x8192, 4x4 UDIM of 4K = 16384x16384, 4x2 UDIM of 4K = 16384x8192)!
		// If a large Virtual Texture (>= 8192px) has a dense canvas estimate > 2.2x its .uasset DiskSize, it is almost certainly a sparse UDIM sheet.
		if (bIsVirtualTex && PackageDiskBytes > 0 && (SourceW >= 8192 || SourceH >= 8192) && ComputedBytes > (PackageDiskBytes * 22 / 10))
		{
			return FMath::Min<int64>(ComputedBytes, CalcDiskBasedVtEstimate());
		}

		return ComputedBytes;
	}

	/** Class-aware Editor .uasset -> Cooked uncompressed payload ratio for unloaded non-texture packages */
	static double GetNonTextureEditorToCookRatio(const FString& ClassName, const FString& PackagePath)
	{
		if (ClassName == TEXT("SoundWave"))
		{
			return 0.25;
		}
		if (ClassName == TEXT("StaticMesh") || ClassName == TEXT("SkeletalMesh") || ClassName == TEXT("GeometryCache"))
		{
			return 0.48;
		}
		if (ClassName == TEXT("AnimSequence") || ClassName == TEXT("AnimMontage"))
		{
			return 0.45;
		}
		// Blueprint / RigVM / Niagara / PCG / Material Editor graph packages strip their heavy Editor EdGraph AST during Cook
		if (ClassName.EndsWith(TEXT("Blueprint"), ESearchCase::IgnoreCase) ||
			ClassName == TEXT("NiagaraEmitter") ||
			ClassName == TEXT("PCGGraph") ||
			ClassName == TEXT("Material") ||
			ClassName.StartsWith(TEXT("MaterialFunction"), ESearchCase::IgnoreCase))
		{
			return 0.20;
		}
		// World Partition One-File-Per-Actor (__ExternalActors__) packages have heavy per-file Editor header/NameMap overhead
		// that gets merged into streaming cell packages during Cook (except HLOD / MiniMap payloads).
		if (PackagePath.Contains(TEXT("/__ExternalActors__/"), ESearchCase::IgnoreCase) &&
			ClassName != TEXT("WorldPartitionHLOD") &&
			ClassName != TEXT("WorldPartitionMiniMap"))
		{
			return 0.30;
		}
		return 0.65;
	}

	static int64 EstimateTexturePlatformBytes(UTexture2D* Tex2D, int64 PackageDiskBytes, const UTextureLODSettings* LODSettings)
	{
		if (!Tex2D)
		{
			return 0;
		}

		const int32 SourceWidth = Tex2D->GetSizeX();
		const int32 SourceHeight = Tex2D->GetSizeY();
		if (SourceWidth <= 0 || SourceHeight <= 0)
		{
			return Tex2D->CalcTextureMemorySizeEnum(TMC_AllMips);
		}

		int32 LODBias = Tex2D->LODBias;
		int32 MaxLODSize = Tex2D->MaxTextureSize;
		if (LODSettings)
		{
			LODBias = LODSettings->CalculateLODBias(Tex2D, true);
			const FTextureLODGroup& GroupInfo = LODSettings->GetTextureLODGroup(Tex2D->LODGroup);
			if (GroupInfo.MaxLODSize > 0 && (MaxLODSize <= 0 || GroupInfo.MaxLODSize < MaxLODSize))
			{
				MaxLODSize = GroupInfo.MaxLODSize;
			}
		}

		const EPixelFormat PixFmt = Tex2D->GetPixelFormat();
		const bool bHasMips = (Tex2D->GetNumMips() > 1) && (Tex2D->MipGenSettings != TMGS_NoMipmaps);

#if WITH_EDITORONLY_DATA
		// For loaded multi-block UDIM textures, sum ONLY the actually occupied FTextureSourceBlocks instead of the sparse virtual bounding box!
		if (Tex2D->Source.IsValid() && Tex2D->Source.GetNumBlocks() > 1 && PixFmt != PF_Unknown && GPixelFormats[PixFmt].BlockBytes > 0)
		{
			const int32 BlockW = FMath::Max<int32>(1, static_cast<int32>(GPixelFormats[PixFmt].BlockSizeX));
			const int32 BlockH = FMath::Max<int32>(1, static_cast<int32>(GPixelFormats[PixFmt].BlockSizeY));
			int64 OccupiedTopMipBytes = 0;

			const int32 NumUdimBlocks = Tex2D->Source.GetNumBlocks();
			for (int32 BlockIdx = 0; BlockIdx < NumUdimBlocks; ++BlockIdx)
			{
				FTextureSourceBlock SourceBlock;
				Tex2D->Source.GetBlock(BlockIdx, SourceBlock);
				if (SourceBlock.SizeX > 0 && SourceBlock.SizeY > 0)
				{
					const int32 TileW = FMath::Max(1, SourceBlock.SizeX >> FMath::Max(0, LODBias));
					const int32 TileH = FMath::Max(1, SourceBlock.SizeY >> FMath::Max(0, LODBias));
					const int64 Bx = FMath::Max<int64>(1, FMath::DivideAndRoundUp<int32>(TileW, BlockW));
					const int64 By = FMath::Max<int64>(1, FMath::DivideAndRoundUp<int32>(TileH, BlockH));
					OccupiedTopMipBytes += Bx * By * static_cast<int64>(GPixelFormats[PixFmt].BlockBytes);
				}
			}

			if (OccupiedTopMipBytes > 0)
			{
				return bHasMips ? static_cast<int64>(OccupiedTopMipBytes * 1.3334) : OccupiedTopMipBytes;
			}
		}
#endif

		int32 EffWidth = FMath::Max(1, SourceWidth >> FMath::Max(0, LODBias));
		int32 EffHeight = FMath::Max(1, SourceHeight >> FMath::Max(0, LODBias));
		if (!Tex2D->VirtualTextureStreaming && MaxLODSize > 0)
		{
			while ((EffWidth > MaxLODSize || EffHeight > MaxLODSize) && (EffWidth > 1 || EffHeight > 1))
			{
				EffWidth = FMath::Max(1, EffWidth >> 1);
				EffHeight = FMath::Max(1, EffHeight >> 1);
			}
		}

		int64 TopMipBytes = 0;
		if (PixFmt != PF_Unknown && GPixelFormats[PixFmt].BlockBytes > 0)
		{
			const int32 BlockW = FMath::Max<int32>(1, static_cast<int32>(GPixelFormats[PixFmt].BlockSizeX));
			const int32 BlockH = FMath::Max<int32>(1, static_cast<int32>(GPixelFormats[PixFmt].BlockSizeY));
			const int64 BlocksX = FMath::Max<int64>(1, FMath::DivideAndRoundUp<int32>(EffWidth, BlockW));
			const int64 BlocksY = FMath::Max<int64>(1, FMath::DivideAndRoundUp<int32>(EffHeight, BlockH));
			TopMipBytes = BlocksX * BlocksY * static_cast<int64>(GPixelFormats[PixFmt].BlockBytes);
		}
		else
		{
			TopMipBytes = static_cast<int64>(EffWidth) * static_cast<int64>(EffHeight);
		}

		const int64 DenseBytes = bHasMips ? static_cast<int64>(TopMipBytes * 1.3334) : TopMipBytes;
		if (Tex2D->VirtualTextureStreaming && PackageDiskBytes > 0 && (SourceWidth >= 8192 || SourceHeight >= 8192) && DenseBytes > PackageDiskBytes * 2)
		{
			return FMath::Min<int64>(DenseBytes, FMath::Max<int64>(1024, static_cast<int64>(PackageDiskBytes * 0.80)));
		}
		return DenseBytes;
	}

#if !WCW_HAS_IOSTORE_READER
	// Fallback binary .utoc TOC parser if IO/IoStore.h is unavailable in a future custom engine build
	static bool ParseUtocBinaryFallback(
		const FString& UtocPath,
		const FString& ChunkLabel,
		const TMap<uint64, FName>& PkgIdToNameMap,
		TMap<FName, FUtocPackageSizeResult>& InOutResults)
	{
		TUniquePtr<FArchive> Ar(IFileManager::Get().CreateFileReader(*UtocPath));
		if (!Ar || Ar->TotalSize() < 144)
		{
			return false;
		}

		uint8 HeaderBytes[144];
		Ar->Serialize(HeaderBytes, 144);

		static const char ExpectedMagic[16] = { '-','=','=','-','-','=','=','-','-','=','=','-','-','=','=','-' };
		if (FMemory::Memcmp(HeaderBytes, ExpectedMagic, 16) != 0)
		{
			return false;
		}

		const uint8 Version = HeaderBytes[16];
		uint32 TocHeaderSize = 0;
		uint32 TocEntryCount = 0;
		uint32 BlockEntryCount = 0;
		uint32 BlockEntrySize = 0;
		uint32 CompressionBlockSize = 0;
		uint32 PerfectHashSeedsCount = 0;
		uint32 ChunksWithoutPerfectHashCount = 0;

		FMemory::Memcpy(&TocHeaderSize, HeaderBytes + 20, 4);
		FMemory::Memcpy(&TocEntryCount, HeaderBytes + 24, 4);
		FMemory::Memcpy(&BlockEntryCount, HeaderBytes + 28, 4);
		FMemory::Memcpy(&BlockEntrySize, HeaderBytes + 32, 4);
		FMemory::Memcpy(&CompressionBlockSize, HeaderBytes + 44, 4);
		const uint8 ContainerFlags = HeaderBytes[80];
		FMemory::Memcpy(&PerfectHashSeedsCount, HeaderBytes + 84, 4);
		FMemory::Memcpy(&ChunksWithoutPerfectHashCount, HeaderBytes + 96, 4);

		if (TocHeaderSize != 144 || BlockEntrySize != 12 || CompressionBlockSize == 0 || TocEntryCount == 0)
		{
			return false;
		}

		// Skip signature section if Signed flag (1 << 2) is active
		if ((ContainerFlags & (1 << 2)) != 0)
		{
			int32 HashSize = 0;
			Ar->Serialize(&HashSize, sizeof(int32));
			if (HashSize < 0 || HashSize > 4096) return false;
			const int64 SigSkip = static_cast<int64>(HashSize) * 2 + static_cast<int64>(BlockEntryCount) * 20;
			Ar->Seek(Ar->Tell() + SigSkip);
		}

		TArray<uint8> RawChunkIds;
		RawChunkIds.SetNumUninitialized(static_cast<int64>(TocEntryCount) * 12);
		Ar->Serialize(RawChunkIds.GetData(), RawChunkIds.Num());

		TArray<uint8> RawOffsetLengths;
		RawOffsetLengths.SetNumUninitialized(static_cast<int64>(TocEntryCount) * 10);
		Ar->Serialize(RawOffsetLengths.GetData(), RawOffsetLengths.Num());

		if (Version >= 5)
		{
			const int64 HashTableBytes = (static_cast<int64>(PerfectHashSeedsCount) + static_cast<int64>(ChunksWithoutPerfectHashCount)) * 4;
			Ar->Seek(Ar->Tell() + HashTableBytes);
		}
		else if (Version == 4)
		{
			Ar->Seek(Ar->Tell() + static_cast<int64>(PerfectHashSeedsCount) * 4);
		}

		TArray<uint8> RawBlocks;
		RawBlocks.SetNumUninitialized(static_cast<int64>(BlockEntryCount) * 12);
		if (Ar->Tell() + RawBlocks.Num() > Ar->TotalSize())
		{
			return false;
		}
		Ar->Serialize(RawBlocks.GetData(), RawBlocks.Num());

		for (uint32 Idx = 0; Idx < TocEntryCount; ++Idx)
		{
			uint64 RawPkgId = 0;
			FMemory::Memcpy(&RawPkgId, RawChunkIds.GetData() + static_cast<int64>(Idx) * 12, sizeof(uint64));
			const FName* MatchedPkg = PkgIdToNameMap.Find(RawPkgId);
			if (!MatchedPkg)
			{
				continue;
			}

			const uint8* OL = RawOffsetLengths.GetData() + static_cast<int64>(Idx) * 10;
			const uint64 UncompOffset =
				(static_cast<uint64>(OL[4]) << 0)  |
				(static_cast<uint64>(OL[3]) << 8)  |
				(static_cast<uint64>(OL[2]) << 16) |
				(static_cast<uint64>(OL[1]) << 24) |
				(static_cast<uint64>(OL[0]) << 32);
			const uint64 UncompLength =
				(static_cast<uint64>(OL[9]) << 0)  |
				(static_cast<uint64>(OL[8]) << 8)  |
				(static_cast<uint64>(OL[7]) << 16) |
				(static_cast<uint64>(OL[6]) << 24) |
				(static_cast<uint64>(OL[5]) << 32);

			if (UncompLength == 0)
			{
				continue;
			}

			const uint64 FirstBlock = UncompOffset / CompressionBlockSize;
			const uint64 LastBlock = (UncompOffset + UncompLength - 1) / CompressionBlockSize;
			if (LastBlock >= BlockEntryCount)
			{
				continue;
			}

			int64 ChunkCompBytes = 0;
			for (uint64 B = FirstBlock; B <= LastBlock; ++B)
			{
				const uint8* Blk = RawBlocks.GetData() + static_cast<int64>(B) * 12;
				const uint32 CompBlockSize =
					static_cast<uint32>(Blk[5]) |
					(static_cast<uint32>(Blk[6]) << 8) |
					(static_cast<uint32>(Blk[7]) << 16);
				ChunkCompBytes += static_cast<int64>(CompBlockSize);
			}

			if (ChunkCompBytes > 0)
			{
				FUtocPackageSizeResult& Res = InOutResults.FindOrAdd(*MatchedPkg);
				Res.CompressedBytes += ChunkCompBytes;
				if (ChunkCompBytes > Res.PrimaryChunkBytes || Res.PrimaryChunkLabel.IsEmpty())
				{
					Res.PrimaryChunkBytes = ChunkCompBytes;
					Res.PrimaryChunkLabel = ChunkLabel;
				}
			}
		}

		return true;
	}
#endif

	static int32 LoadIoStoreUtocCompressedSizes(
		const FString& StagedDir,
		bool bReadCryptoIni,
		const TSet<FName>& TargetPackageNames,
		TFunctionRef<FString(const FString&)> ChunkLabelParser,
		TMap<FName, FUtocPackageSizeResult>& OutPackageResults,
		TMap<FString, int64>& OutByChunkContainerBytes)
	{
		OutPackageResults.Reset();
		OutByChunkContainerBytes.Reset();

		if (StagedDir.IsEmpty() || !IFileManager::Get().DirectoryExists(*StagedDir))
		{
			return 0;
		}

		TArray<FString> UtocFiles;
		IFileManager::Get().FindFilesRecursive(UtocFiles, *StagedDir, TEXT("*.utoc"), true, false);
		if (UtocFiles.Num() == 0)
		{
			return 0;
		}

		TMap<FGuid, FAES::FAESKey> DecryptionKeys;
		if (bReadCryptoIni)
		{
			FWcwPackageSizeCollector::LoadCryptoKeysFromDefaultIni(DecryptionKeys);
		}

#if WCW_HAS_IOSTORE_READER
		struct FUtocReaderContext
		{
			TSharedPtr<FIoStoreReader> Reader;
			FString ChunkLabel;
		};

		TArray<FUtocReaderContext> Contexts;
		for (const FString& UtocPath : UtocFiles)
		{
			const FString ContainerBasePath = FPaths::ChangeExtension(UtocPath, TEXT(""));
			const FString ChunkLabel = ChunkLabelParser(UtocPath);

			int64 ContainerPairBytes = FMath::Max<int64>(0, IFileManager::Get().FileSize(*UtocPath));
			const FString UcasPath = ContainerBasePath + TEXT(".ucas");
			const int64 UcasBytes = IFileManager::Get().FileSize(*UcasPath);
			if (UcasBytes > 0)
			{
				ContainerPairBytes += UcasBytes;
			}
			OutByChunkContainerBytes.FindOrAdd(ChunkLabel) += ContainerPairBytes;

			TSharedPtr<FIoStoreReader> Reader = MakeShared<FIoStoreReader>();
			const FIoStatus Status = Reader->Initialize(*ContainerBasePath, DecryptionKeys);
			if (Status.IsOk())
			{
				FUtocReaderContext Ctx;
				Ctx.Reader = Reader;
				Ctx.ChunkLabel = ChunkLabel;
				Contexts.Add(MoveTemp(Ctx));
			}
			else
			{
				UE_LOG(LogWcwPackageSize, Warning, TEXT("FIoStoreReader failed opening %s: %s"), *UtocPath, *Status.ToString());
			}
		}

		if (Contexts.Num() == 0)
		{
			return 0;
		}

		const EIoChunkType PackageChunkTypes[] = {
			EIoChunkType::ExportBundleData,
			EIoChunkType::BulkData,
			EIoChunkType::OptionalBulkData,
			EIoChunkType::MemoryMappedBulkData
		};

		for (const FName& PkgName : TargetPackageNames)
		{
			const FPackageId PkgId = FPackageId::FromName(PkgName);
			FUtocPackageSizeResult Res;

			for (EIoChunkType ChunkType : PackageChunkTypes)
			{
				for (uint16 ChunkIdx = 0; ChunkIdx < 8; ++ChunkIdx)
				{
					const FIoChunkId ChunkId = CreateIoChunkId(PkgId.Value(), ChunkIdx, ChunkType);
					bool bFoundAnyAtIdx = false;

					for (const FUtocReaderContext& Ctx : Contexts)
					{
						TIoStatusOr<FIoStoreTocChunkInfo> ChunkInfo = Ctx.Reader->GetChunkInfo(ChunkId);
						if (ChunkInfo.IsOk())
						{
							const int64 CompSize = static_cast<int64>(ChunkInfo.ValueOrDie().CompressedSize);
							Res.CompressedBytes += CompSize;
							if (CompSize > Res.PrimaryChunkBytes || Res.PrimaryChunkLabel.IsEmpty())
							{
								Res.PrimaryChunkBytes = CompSize;
								Res.PrimaryChunkLabel = Ctx.ChunkLabel;
							}
							bFoundAnyAtIdx = true;
						}
					}

					if (!bFoundAnyAtIdx)
					{
						break;
					}
				}
			}

			if (Res.CompressedBytes > 0)
			{
				OutPackageResults.Add(PkgName, MoveTemp(Res));
			}
		}

		return Contexts.Num();
#else
		TMap<uint64, FName> PkgIdToNameMap;
		PkgIdToNameMap.Reserve(TargetPackageNames.Num());
		for (const FName& PkgName : TargetPackageNames)
		{
			PkgIdToNameMap.Add(FPackageId::FromName(PkgName).Value(), PkgName);
		}

		int32 ParsedContainers = 0;
		for (const FString& UtocPath : UtocFiles)
		{
			const FString ContainerBasePath = FPaths::ChangeExtension(UtocPath, TEXT(""));
			const FString ChunkLabel = ChunkLabelParser(UtocPath);

			int64 ContainerPairBytes = FMath::Max<int64>(0, IFileManager::Get().FileSize(*UtocPath));
			const FString UcasPath = ContainerBasePath + TEXT(".ucas");
			const int64 UcasBytes = IFileManager::Get().FileSize(*UcasPath);
			if (UcasBytes > 0)
			{
				ContainerPairBytes += UcasBytes;
			}
			OutByChunkContainerBytes.FindOrAdd(ChunkLabel) += ContainerPairBytes;

			if (ParseUtocBinaryFallback(UtocPath, ChunkLabel, PkgIdToNameMap, OutPackageResults))
			{
				++ParsedContainers;
			}
		}
		return ParsedContainers;
#endif
	}
}

int32 FWcwPackageSizeCollector::LoadCryptoKeysFromDefaultIni(TMap<FGuid, FAES::FAESKey>& OutDecryptionKeys)
{
	const FString CryptoIniPath = FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("DefaultCrypto.ini"));
	if (!IFileManager::Get().FileExists(*CryptoIniPath))
	{
		return 0;
	}

	FConfigFile CryptoConfig;
	CryptoConfig.Read(CryptoIniPath);

	const TCHAR* CryptoSection = TEXT("/Script/CryptoKeys.CryptoKeysSettings");
	int32 LoadedCount = 0;

	// 1. Primary EncryptionKey (registered under default zero FGuid)
	FString PrimaryKeyB64;
	if (CryptoConfig.GetString(CryptoSection, TEXT("EncryptionKey"), PrimaryKeyB64))
	{
		FAES::FAESKey PrimaryAes;
		if (WcwPackageSizeInternal::DecodeBase64ToAesKey(PrimaryKeyB64, PrimaryAes))
		{
			OutDecryptionKeys.Add(FGuid(), PrimaryAes);
			++LoadedCount;
		}
	}

	// 2. SecondaryEncryptionKeys (check both stripped and raw '+' key names from FConfigFile::Read)
	TArray<FString> SecondaryEntries;
	CryptoConfig.GetArray(CryptoSection, TEXT("SecondaryEncryptionKeys"), SecondaryEntries);
	TArray<FString> PlusSecondaryEntries;
	CryptoConfig.GetArray(CryptoSection, TEXT("+SecondaryEncryptionKeys"), PlusSecondaryEntries);
	SecondaryEntries.Append(PlusSecondaryEntries);

	for (const FString& Entry : SecondaryEntries)
	{
		FString GuidStr;
		FString KeyB64;
		FParse::Value(*Entry, TEXT("Guid="), GuidStr);
		FParse::Value(*Entry, TEXT("Key="), KeyB64);

		GuidStr = GuidStr.TrimStartAndEnd().TrimQuotes();
		const int32 CommaIdx = GuidStr.Find(TEXT(","));
		if (CommaIdx != INDEX_NONE)
		{
			GuidStr.LeftInline(CommaIdx);
		}
		GuidStr.ReplaceInline(TEXT(")"), TEXT(""));

		FGuid ParsedGuid;
		FAES::FAESKey SecondaryAes;
		if (FGuid::Parse(GuidStr, ParsedGuid) && WcwPackageSizeInternal::DecodeBase64ToAesKey(KeyB64, SecondaryAes))
		{
			OutDecryptionKeys.Add(ParsedGuid, SecondaryAes);
			++LoadedCount;
		}
	}

	if (LoadedCount > 0)
	{
		UE_LOG(LogWcwPackageSize, Display, TEXT("Loaded %d AES decryption key(s) from DefaultCrypto.ini"), LoadedCount);
	}
	return LoadedCount;
}

FString FWcwPackageSizeCollector::ParseChunkLabelFromContainerFilename(const FString& ContainerPath)
{
	const FString RawBase = FPaths::GetBaseFilename(ContainerPath);
	const FString BaseName = RawBase.ToLower();

	if (BaseName == TEXT("global") || BaseName.StartsWith(TEXT("global_")) || BaseName.StartsWith(TEXT("global-")))
	{
		return TEXT("Global");
	}

	const int32 PakChunkIdx = BaseName.Find(TEXT("pakchunk"));
	if (PakChunkIdx != INDEX_NONE)
	{
		int32 DigitStart = PakChunkIdx + 8;
		int32 DigitEnd = DigitStart;
		while (DigitEnd < BaseName.Len() && FChar::IsDigit(BaseName[DigitEnd]))
		{
			++DigitEnd;
		}
		if (DigitEnd > DigitStart)
		{
			const FString NumStr = BaseName.Mid(DigitStart, DigitEnd - DigitStart);
			const bool bIsOptional = BaseName.Mid(DigitEnd).StartsWith(TEXT("optional"));
			return bIsOptional
				? FString::Printf(TEXT("Chunk %s (Optional)"), *NumStr)
				: FString::Printf(TEXT("Chunk %s"), *NumStr);
		}
	}

	// Non-chunked builds name the main container "<ProjectName>-<Platform>.utoc/.pak" (e.g. MyGame-Windows.utoc) -> treat as Chunk 0
	const FString ProjLower = FString(FApp::GetProjectName()).ToLower();
	if (!ProjLower.IsEmpty() && (BaseName == ProjLower || BaseName.StartsWith(ProjLower + TEXT("-")) || BaseName.StartsWith(ProjLower + TEXT("_"))))
	{
		const bool bIsOptional = BaseName.Contains(TEXT("optional"));
		return bIsOptional ? TEXT("Chunk 0 (Optional)") : TEXT("Chunk 0");
	}

	return RawBase;
}

FString FWcwPackageSizeCollector::ResolveDirectoryPath(const FString& RawSettingPath, const FString& PlatformName)
{
	FString Formatted = RawSettingPath.Replace(TEXT("{Platform}"), *PlatformName, ESearchCase::IgnoreCase);
	Formatted = Formatted.Replace(TEXT("{Project}"), FApp::GetProjectName(), ESearchCase::IgnoreCase);

	if (FPaths::IsRelative(Formatted))
	{
		const FString FullProjectDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
		Formatted = FPaths::ConvertRelativePathToFull(FullProjectDir, Formatted);
	}
	FPaths::CollapseRelativeDirectories(Formatted);
	FPaths::NormalizeDirectoryName(Formatted);
	return Formatted;
}

void FWcwPackageSizeCollector::SplitFolderHierarchy(const FString& PackagePath, int32 MaxDepth, FString& OutParentFolder, FString& OutSubFolder)
{
	FString Clean = PackagePath;
	Clean.ReplaceInline(TEXT("\\"), TEXT("/"));

	TArray<FString> Parts;
	Clean.ParseIntoArray(Parts, TEXT("/"), true);

	if (Parts.Num() <= 1)
	{
		OutParentFolder = TEXT("/Root");
		OutSubFolder = TEXT("/Root");
		return;
	}

	const int32 DirCount = Parts.Num() - 1;
	const int32 TopCount = FMath::Min(2, DirCount);
	const int32 SubCount = FMath::Min(FMath::Max(2, MaxDepth), DirCount);

	OutParentFolder.Reset();
	for (int32 i = 0; i < TopCount; ++i)
	{
		OutParentFolder += TEXT("/") + Parts[i];
	}

	OutSubFolder.Reset();
	for (int32 i = 0; i < SubCount; ++i)
	{
		OutSubFolder += TEXT("/") + Parts[i];
	}
}

FString FWcwPackageSizeCollector::ConvertFsPathToPackagePath(const FString& InPath)
{
	FString P = InPath;
	P.ReplaceInline(TEXT("\\"), TEXT("/"));
	while (P.StartsWith(TEXT("/")) || P.StartsWith(TEXT("./")) || P.StartsWith(TEXT("../")))
	{
		if (P.StartsWith(TEXT("/"))) P.RightChopInline(1);
		else if (P.StartsWith(TEXT("./"))) P.RightChopInline(2);
		else if (P.StartsWith(TEXT("../"))) P.RightChopInline(3);
	}

	const int32 DotIdx = P.Find(TEXT("."), ESearchCase::IgnoreCase, ESearchDir::FromEnd);
	const int32 SlashIdx = P.Find(TEXT("/"), ESearchCase::IgnoreCase, ESearchDir::FromEnd);
	if (DotIdx != INDEX_NONE && (SlashIdx == INDEX_NONE || DotIdx > SlashIdx))
	{
		P.LeftInline(DotIdx);
	}

	const FString ProjectContentPrefix = FString::Printf(TEXT("%s/Content/"), FApp::GetProjectName());
	if (P.StartsWith(ProjectContentPrefix, ESearchCase::IgnoreCase))
	{
		return TEXT("/Game/") + P.Mid(ProjectContentPrefix.Len());
	}
	if (P.StartsWith(TEXT("Content/"), ESearchCase::IgnoreCase))
	{
		return TEXT("/Game/") + P.Mid(8);
	}
	if (P.StartsWith(TEXT("Engine/Content/"), ESearchCase::IgnoreCase))
	{
		return TEXT("/Engine/") + P.Mid(15);
	}
	if (P.StartsWith(TEXT("Game/"), ESearchCase::IgnoreCase))
	{
		return TEXT("/") + P;
	}

	const int32 ContentMarker = P.Find(TEXT("/Content/"), ESearchCase::IgnoreCase);
	if (ContentMarker != INDEX_NONE && P.Contains(TEXT("Plugins/"), ESearchCase::IgnoreCase))
	{
		const FString LeftPart = P.Left(ContentMarker);
		const FString RightPart = P.Mid(ContentMarker + 9);
		int32 LastSlash = INDEX_NONE;
		LeftPart.FindLastChar(TEXT('/'), LastSlash);
		const FString PluginName = (LastSlash != INDEX_NONE) ? LeftPart.Mid(LastSlash + 1) : LeftPart;
		return FString::Printf(TEXT("/%s/%s"), *PluginName, *RightPart);
	}

	return TEXT("/") + P;
}

int32 FWcwPackageSizeCollector::LoadIoStoreCsvSizes(const FString& MetadataDir, TMap<FString, int64>& OutPackageToCompressedBytes)
{
	OutPackageToCompressedBytes.Reset();

	const FString IoStoreDir = FPaths::Combine(MetadataDir, TEXT("IoStore"));
	if (!IFileManager::Get().DirectoryExists(*IoStoreDir))
	{
		return 0;
	}

	TArray<FString> CsvFiles;
	IFileManager::Get().FindFiles(CsvFiles, *(IoStoreDir / TEXT("*.csv")), true, false);
	int32 LoadedCsvCount = 0;

	for (const FString& CsvName : CsvFiles)
	{
		const FString FullCsvPath = FPaths::Combine(IoStoreDir, CsvName);
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *FullCsvPath) || Lines.Num() < 2)
		{
			continue;
		}

		TArray<FString> Headers;
		Lines[0].ParseIntoArray(Headers, TEXT(","), false);

		int32 NameCol = INDEX_NONE;
		int32 CompressedCol = INDEX_NONE;
		for (int32 ColIdx = 0; ColIdx < Headers.Num(); ++ColIdx)
		{
			FString H = Headers[ColIdx].TrimStartAndEnd().TrimQuotes().ToLower();
			if (NameCol == INDEX_NONE && (H == TEXT("filename") || H == TEXT("name") || H == TEXT("package") || H == TEXT("chunkname")))
			{
				NameCol = ColIdx;
			}
			if (CompressedCol == INDEX_NONE && (H == TEXT("compressedsize") || H == TEXT("sizeondisk") || H == TEXT("disksize") || H == TEXT("size")))
			{
				CompressedCol = ColIdx;
			}
		}

		if (NameCol == INDEX_NONE || CompressedCol == INDEX_NONE)
		{
			continue;
		}

		++LoadedCsvCount;
		for (int32 LineIdx = 1; LineIdx < Lines.Num(); ++LineIdx)
		{
			if (Lines[LineIdx].IsEmpty()) continue;

			TArray<FString> Cols;
			Lines[LineIdx].ParseIntoArray(Cols, TEXT(","), false);
			if (!Cols.IsValidIndex(NameCol) || !Cols.IsValidIndex(CompressedCol))
			{
				continue;
			}

			const FString RawPath = Cols[NameCol].TrimStartAndEnd().TrimQuotes();
			FString RawSizeStr = Cols[CompressedCol].TrimStartAndEnd().TrimQuotes();
			RawSizeStr.ReplaceInline(TEXT(","), TEXT(""));

			if (RawPath.IsEmpty() || !RawSizeStr.IsNumeric())
			{
				continue;
			}

			const int64 ChunkBytes = FCString::Atoi64(*RawSizeStr);
			if (ChunkBytes > 0)
			{
				const FString PkgPath = ConvertFsPathToPackagePath(RawPath);
				OutPackageToCompressedBytes.FindOrAdd(PkgPath) += ChunkBytes;
			}
		}
	}

	return LoadedCsvCount;
}

bool FWcwPackageSizeCollector::CollectPostCookAssets(
	const FString& CookedDir,
	const FString& MetadataDir,
	const FString& StagedDir,
	const TArray<FString>& IgnorePrefixes,
	int32 FolderDepth,
	bool bReadCryptoIni,
	TArray<FWcwAssetSizeEntry>& OutAssets,
	TMap<FString, int64>& OutByChunkFromUtocFiles,
	FString& OutSourceMode,
	int64& OutTotalRawCookedBytes)
{
	OutAssets.Reset();
	OutByChunkFromUtocFiles.Reset();
	OutTotalRawCookedBytes = 0;

	const FString BinPath = FPaths::Combine(MetadataDir, TEXT("DevelopmentAssetRegistry.bin"));
	if (!IFileManager::Get().FileExists(*BinPath))
	{
		UE_LOG(LogWcwPackageSize, Warning, TEXT("DevelopmentAssetRegistry.bin not found at: %s"), *BinPath);
		return false;
	}

	FAssetRegistryState RegistryState;
	FAssetRegistryLoadOptions LoadOptions;
	if (!FAssetRegistryState::LoadFromDisk(*BinPath, LoadOptions, RegistryState))
	{
		UE_LOG(LogWcwPackageSize, Error, TEXT("Failed loading DevelopmentAssetRegistry.bin: %s"), *BinPath);
		return false;
	}

	const TSet<FName> EmptySkipSet;
	TSet<FName> CandidatePackages;
	RegistryState.EnumerateAllAssets(EmptySkipSet, [&](const FAssetData& AssetData) -> bool
	{
		if (!AssetData.PackageName.IsNone() &&
			!WcwPackageSizeInternal::StartsWithAnyPrefix(AssetData.PackageName.ToString(), IgnorePrefixes))
		{
			CandidatePackages.Add(AssetData.PackageName);
		}
		return true;
	});

	// 1. Direct .utoc reading (with optional AES decryption from DefaultCrypto.ini)
	TMap<FName, WcwPackageSizeInternal::FUtocPackageSizeResult> UtocResults;
	const int32 UtocContainerCount = WcwPackageSizeInternal::LoadIoStoreUtocCompressedSizes(
		StagedDir,
		bReadCryptoIni,
		CandidatePackages,
		&FWcwPackageSizeCollector::ParseChunkLabelFromContainerFilename,
		UtocResults,
		OutByChunkFromUtocFiles);
	const bool bHasUtocDirect = (UtocContainerCount > 0 && UtocResults.Num() > 0);

	// 2. Fallback: Metadata/IoStore/*.csv
	TMap<FString, int64> IoStoreCsvMap;
	const int32 IoCsvCount = bHasUtocDirect ? 0 : LoadIoStoreCsvSizes(MetadataDir, IoStoreCsvMap);
	const bool bHasIoCsv = (!bHasUtocDirect && IoCsvCount > 0 && IoStoreCsvMap.Num() > 0);

	if (bHasUtocDirect)
	{
		OutSourceMode = FString::Printf(TEXT("AssetRegistry.bin + IoStore .utoc Direct (%d containers)"), UtocContainerCount);
	}
	else if (bHasIoCsv)
	{
		OutSourceMode = FString::Printf(TEXT("AssetRegistry.bin + IoStore CSV (%d files)"), IoCsvCount);
	}
	else
	{
		OutSourceMode = TEXT("DevelopmentAssetRegistry.bin (Cooked Package DiskSize)");
	}

	struct FPackageAggInfo
	{
		FString RepresentativeClass;
		FString ChunkLabel;
		int64 RawCookedBytes = 0;
		int64 EffectiveBytes = 0;
	};
	TMap<FName, FPackageAggInfo> PackageMap;

	RegistryState.EnumerateAllAssets(EmptySkipSet, [&](const FAssetData& AssetData) -> bool
	{
		const FName PkgName = AssetData.PackageName;
		if (PkgName.IsNone() || PackageMap.Contains(PkgName))
		{
			return true;
		}

		const FString PkgStr = PkgName.ToString();
		if (WcwPackageSizeInternal::StartsWithAnyPrefix(PkgStr, IgnorePrefixes))
		{
			return true;
		}

		int64 RawDiskSize = 0;
		if (const FAssetPackageData* PkgData = RegistryState.GetAssetPackageData(PkgName))
		{
			RawDiskSize = PkgData->DiskSize;
		}

		if (RawDiskSize <= 0 && PkgStr.StartsWith(TEXT("/Game/")))
		{
			const FString BaseFs = FPaths::Combine(CookedDir, TEXT("Content"), PkgStr.Mid(6));
			const TCHAR* Exts[] = { TEXT(".uasset"), TEXT(".umap"), TEXT(".uexp"), TEXT(".ubulk"), TEXT(".uptnl") };
			for (const TCHAR* Ext : Exts)
			{
				const int64 S = IFileManager::Get().FileSize(*(BaseFs + Ext));
				if (S > 0) RawDiskSize += S;
			}
		}

		int64 FinalBytes = RawDiskSize;
		FString ChunkLabel = FormatChunkLabelFromIds(AssetData.GetChunkIDs());

		if (bHasUtocDirect)
		{
			if (const WcwPackageSizeInternal::FUtocPackageSizeResult* UtocRes = UtocResults.Find(PkgName))
			{
				FinalBytes = UtocRes->CompressedBytes;
				if (!UtocRes->PrimaryChunkLabel.IsEmpty())
				{
					ChunkLabel = UtocRes->PrimaryChunkLabel;
				}
			}
		}
		else if (bHasIoCsv)
		{
			if (const int64* FoundCsv = IoStoreCsvMap.Find(PkgStr))
			{
				FinalBytes = *FoundCsv;
			}
		}

		if (FinalBytes > 0 || RawDiskSize > 0)
		{
			FPackageAggInfo Info;
			Info.RepresentativeClass = AssetData.AssetClassPath.GetAssetName().ToString();
			Info.ChunkLabel = ChunkLabel;
			Info.RawCookedBytes = (RawDiskSize > 0) ? RawDiskSize : FinalBytes;
			Info.EffectiveBytes = (FinalBytes > 0) ? FinalBytes : RawDiskSize;
			PackageMap.Add(PkgName, MoveTemp(Info));
		}
		return true;
	});

	OutAssets.Reserve(PackageMap.Num());
	for (const TPair<FName, FPackageAggInfo>& Pair : PackageMap)
	{
		FWcwAssetSizeEntry Entry;
		Entry.PackagePath = Pair.Key.ToString();
		Entry.AssetClass = Pair.Value.RepresentativeClass;
		Entry.ChunkLabel = Pair.Value.ChunkLabel;
		Entry.SizeBytes = Pair.Value.EffectiveBytes;
		SplitFolderHierarchy(Entry.PackagePath, FolderDepth, Entry.ParentFolder, Entry.SubFolder);

		OutTotalRawCookedBytes += Pair.Value.RawCookedBytes;
		OutAssets.Add(MoveTemp(Entry));
	}

	return true;
}

void FWcwPackageSizeCollector::ScanStagedDirectory(
	const FString& StagedDir,
	TMap<FString, int64>& OutByContainer,
	TMap<FString, int64>& OutStagedChunkContainerBytes,
	TArray<FWcwAssetSizeEntry>& OutNonAssetEntries,
	int64& OutTotalStagedBytes)
{
	OutByContainer.Reset();
	OutStagedChunkContainerBytes.Reset();
	OutNonAssetEntries.Reset();
	OutTotalStagedBytes = 0;

	if (!IFileManager::Get().DirectoryExists(*StagedDir))
	{
		return;
	}

	const UWcwPackageSizeSettings* Settings = GetDefault<UWcwPackageSizeSettings>();
	TMap<FString, FString> ExtToCategory;
	for (const FWcwNonAssetCategoryRule& Rule : Settings->NonAssetRules)
	{
		for (const FString& Ext : Rule.Extensions)
		{
			ExtToCategory.Add(Ext.ToLower(), Rule.CategoryName);
		}
	}

	TSet<FString> BinaryExtSet;
	for (const FString& BinExt : Settings->BinaryExtensions)
	{
		FString CleanExt = BinExt.TrimStartAndEnd().ToLower();
		if (!CleanExt.IsEmpty())
		{
			if (!CleanExt.StartsWith(TEXT(".")))
			{
				CleanExt = TEXT(".") + CleanExt;
			}
			BinaryExtSet.Add(CleanExt);
		}
	}

	TArray<FString> FoundFiles;
	IFileManager::Get().FindFilesRecursive(FoundFiles, *StagedDir, TEXT("*"), true, false);

	for (const FString& FullPath : FoundFiles)
	{
		const int64 FileBytes = IFileManager::Get().FileSize(*FullPath);
		if (FileBytes <= 0)
		{
			continue;
		}

		OutTotalStagedBytes += FileBytes;
		const FString Ext = FPaths::GetExtension(FullPath, true).ToLower();

		if (Ext == TEXT(".ucas") || Ext == TEXT(".utoc"))
		{
			OutByContainer.FindOrAdd(TEXT("IoStore (.ucas/.utoc)")) += FileBytes;
			const FString ChunkLabel = ParseChunkLabelFromContainerFilename(FullPath);
			OutStagedChunkContainerBytes.FindOrAdd(ChunkLabel) += FileBytes;
		}
		else if (Ext == TEXT(".pak"))
		{
			OutByContainer.FindOrAdd(TEXT("Pak (.pak)")) += FileBytes;
			const FString ChunkLabel = ParseChunkLabelFromContainerFilename(FullPath);
			OutStagedChunkContainerBytes.FindOrAdd(ChunkLabel) += FileBytes;
		}
		else if (const FString* NonAssetCat = ExtToCategory.Find(Ext))
		{
			OutByContainer.FindOrAdd(*NonAssetCat) += FileBytes;
			const FString NonAssetChunkLabel = FString::Printf(TEXT("Non-Pak (%s)"), **NonAssetCat);
			OutStagedChunkContainerBytes.FindOrAdd(NonAssetChunkLabel) += FileBytes;

			if (FileBytes >= 64 * 1024)
			{
				FString RelPath = FullPath;
				FPaths::MakePathRelativeTo(RelPath, *(StagedDir + TEXT("/")));
				RelPath.ReplaceInline(TEXT("\\"), TEXT("/"));

				FWcwAssetSizeEntry NonAsset;
				NonAsset.PackagePath = TEXT("/") + RelPath;
				NonAsset.AssetClass = *NonAssetCat;
				NonAsset.ParentFolder = TEXT("/Staged");
				NonAsset.SubFolder = TEXT("/Staged/") + *NonAssetCat;
				NonAsset.ChunkLabel = NonAssetChunkLabel;
				NonAsset.SizeBytes = FileBytes;
				OutNonAssetEntries.Add(MoveTemp(NonAsset));
			}
		}
		else if (BinaryExtSet.Contains(Ext))
		{
			OutByContainer.FindOrAdd(TEXT("Binaries / Executables")) += FileBytes;
			OutStagedChunkContainerBytes.FindOrAdd(TEXT("Non-Pak (Binaries)")) += FileBytes;
		}
		else
		{
			OutByContainer.FindOrAdd(TEXT("Other Staged Files")) += FileBytes;
			OutStagedChunkContainerBytes.FindOrAdd(TEXT("Non-Pak (Other)")) += FileBytes;
		}
	}
}

bool FWcwPackageSizeCollector::CollectPreCookEstimatedAssets(
	const FString& TargetPlatformName,
	const TArray<FString>& IgnorePrefixes,
	bool bRespectPackagingNeverCookDirs,
	bool bExcludeEditorOnlyPluginsAndClasses,
	int32 FolderDepth,
	float CompressionFactor,
	TArray<FWcwAssetSizeEntry>& OutAssets,
	FString& OutSourceMode,
	int64& OutEstimatedUncompressedBytes)
{
	OutAssets.Reset();
	OutEstimatedUncompressedBytes = 0;

	TArray<FString> EffectiveIgnorePrefixes = IgnorePrefixes;
	if (bRespectPackagingNeverCookDirs)
	{
		WcwPackageSizeInternal::AppendPackagingNeverCookPrefixes(EffectiveIgnorePrefixes);
	}
	if (bExcludeEditorOnlyPluginsAndClasses)
	{
		WcwPackageSizeInternal::AppendEditorOnlyPluginMountPrefixes(EffectiveIgnorePrefixes);
	}

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();
	AssetRegistry.WaitForCompletion();

	ITargetPlatform* TargetPlat = WcwPackageSizeInternal::FindTargetPlatformByName(TargetPlatformName);
	const UTextureLODSettings* LODSettings = TargetPlat ? &TargetPlat->GetTextureLODSettings() : nullptr;
	const FString ResolvedPlatName = TargetPlat ? TargetPlat->PlatformName() : TargetPlatformName;
	const bool bIsAstcMobilePlatform =
		ResolvedPlatName.Contains(TEXT("ASTC"), ESearchCase::IgnoreCase) ||
		ResolvedPlatName.Contains(TEXT("Android"), ESearchCase::IgnoreCase) ||
		ResolvedPlatName.Contains(TEXT("IOS"), ESearchCase::IgnoreCase);

	TMap<FString, int32> TexGroupLookup;
	WcwPackageSizeInternal::BuildTextureGroupLookupMap(TexGroupLookup);

	OutSourceMode = FString::Printf(TEXT("Pre-Cook Tag & LOD Estimate (Target: %s, Factor: %.2f)"), *ResolvedPlatName, CompressionFactor);

	TArray<FAssetData> AllAssetData;
	AssetRegistry.GetAllAssets(AllAssetData, true);

	// Select the primary asset per package (matching Package short name and skipping ObjectRedirectors)
	TMap<FName, int32> PackageToBestAssetIdx;
	PackageToBestAssetIdx.Reserve(AllAssetData.Num());

	for (int32 Idx = 0; Idx < AllAssetData.Num(); ++Idx)
	{
		const FAssetData& Asset = AllAssetData[Idx];
		const FName PkgName = Asset.PackageName;
		if (PkgName.IsNone())
		{
			continue;
		}

		const FString ClsName = Asset.AssetClassPath.GetAssetName().ToString();
		if (ClsName == TEXT("ObjectRedirector"))
		{
			continue;
		}

		const int32* ExistingIdx = PackageToBestAssetIdx.Find(PkgName);
		if (!ExistingIdx)
		{
			PackageToBestAssetIdx.Add(PkgName, Idx);
		}
		else
		{
			const FString PkgShortName = FPackageName::GetShortName(PkgName);
			if (Asset.AssetName.ToString().Equals(PkgShortName, ESearchCase::IgnoreCase))
			{
				PackageToBestAssetIdx[PkgName] = Idx;
			}
		}
	}

	OutAssets.Reserve(PackageToBestAssetIdx.Num());

	for (const TPair<FName, int32>& Pair : PackageToBestAssetIdx)
	{
		const FName PkgName = Pair.Key;
		const FString PkgStr = PkgName.ToString();
		if (WcwPackageSizeInternal::StartsWithAnyPrefix(PkgStr, EffectiveIgnorePrefixes))
		{
			continue;
		}

		const FAssetData& Asset = AllAssetData[Pair.Value];
		const FString ClassName = Asset.AssetClassPath.GetAssetName().ToString();
		if (bExcludeEditorOnlyPluginsAndClasses && WcwPackageSizeInternal::IsEditorOnlyAssetClass(ClassName))
		{
			continue;
		}

		int64 PackageDiskBytes = 0;
		if (TOptional<FAssetPackageData> OptPkg = AssetRegistry.GetAssetPackageDataCopy(PkgName))
		{
			PackageDiskBytes = OptPkg->DiskSize;
		}

		int64 RawEstimatedBytes = 0;
		const bool bIsTextureClass =
			(ClassName == TEXT("Texture2D") || ClassName == TEXT("TextureCube") || ClassName == TEXT("VolumeTexture"));

		if (ClassName == TEXT("Texture2D") && Asset.IsAssetLoaded())
		{
			if (UTexture2D* LoadedTex = Cast<UTexture2D>(Asset.GetAsset()))
			{
				RawEstimatedBytes = WcwPackageSizeInternal::EstimateTexturePlatformBytes(LoadedTex, PackageDiskBytes, LODSettings);
			}
		}

		if (RawEstimatedBytes <= 0 && bIsTextureClass)
		{
			RawEstimatedBytes = WcwPackageSizeInternal::EstimateUnloadedTextureBytesFromTags(
				Asset, ClassName, PackageDiskBytes, LODSettings, TexGroupLookup, bIsAstcMobilePlatform);
		}

		if (RawEstimatedBytes <= 0 && PackageDiskBytes > 0)
		{
			const double StripRatio = WcwPackageSizeInternal::GetNonTextureEditorToCookRatio(ClassName, PkgStr);
			RawEstimatedBytes = static_cast<int64>(static_cast<double>(PackageDiskBytes) * StripRatio);
		}

		if (RawEstimatedBytes <= 0)
		{
			continue;
		}

		OutEstimatedUncompressedBytes += RawEstimatedBytes;
		const int64 CompressedEstimate = FMath::Max<int64>(1, static_cast<int64>(static_cast<double>(RawEstimatedBytes) * CompressionFactor));

		FWcwAssetSizeEntry Entry;
		Entry.PackagePath = PkgStr;
		Entry.AssetClass = ClassName;
		Entry.ChunkLabel = FormatChunkLabelFromIds(Asset.GetChunkIDs());
		Entry.SizeBytes = CompressedEstimate;
		SplitFolderHierarchy(Entry.PackagePath, FolderDepth, Entry.ParentFolder, Entry.SubFolder);
		OutAssets.Add(MoveTemp(Entry));
	}

	return OutAssets.Num() > 0;
}

bool FWcwPackageSizeCollector::WriteViewerAndJsFiles(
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
	FString& OutError)
{
	const UWcwPackageSizeSettings* Settings = GetDefault<UWcwPackageSizeSettings>();
	IFileManager& FM = IFileManager::Get();

	if (!FM.MakeDirectory(*ReportDir, true))
	{
		OutError = FString::Printf(TEXT("Failed creating output directory: %s"), *ReportDir);
		return false;
	}

	TSharedPtr<IPlugin> ThisPlugin = IPluginManager::Get().FindPlugin(TEXT("WcwPackageSizeTracker"));
	const FString PluginVersion = (ThisPlugin.IsValid() && !ThisPlugin->GetDescriptor().VersionName.IsEmpty())
		? ThisPlugin->GetDescriptor().VersionName
		: TEXT("0.1.0");

	OutIndexHtmlPath = FPaths::Combine(ReportDir, TEXT("index.html"));
	if (Settings->bCopyViewerHtml && ThisPlugin.IsValid())
	{
		const FString BaseTemplateHtml = FPaths::Combine(ThisPlugin->GetBaseDir(), TEXT("Resources/ViewerTemplate/index.html"));
		FString TemplateHtmlContent;
		if (FM.FileExists(*BaseTemplateHtml) && FFileHelper::LoadFileToString(TemplateHtmlContent, *BaseTemplateHtml))
		{
			const uint32 TemplateHash = WcwPackageSizeInternal::ComputeFnv1a32(TemplateHtmlContent);
			const FString ExpectedStamp = FString::Printf(TEXT("%s-%08x"), *PluginVersion, TemplateHash);
			const FString ExpectedMetaTag = FString::Printf(TEXT("<meta name=\"wcw-plugin-version\" content=\"%s\" />"), *ExpectedStamp);

			bool bVersionMismatch = true;
			if (FM.FileExists(*OutIndexHtmlPath))
			{
				FString ExistingHtml;
				if (FFileHelper::LoadFileToString(ExistingHtml, *OutIndexHtmlPath))
				{
					bVersionMismatch = !ExistingHtml.Contains(ExpectedMetaTag, ESearchCase::CaseSensitive);
				}
			}

			const bool bShouldWriteHtml = bForceOverwriteHtml || Settings->bAlwaysOverwriteViewerHtml || bVersionMismatch || !FM.FileExists(*OutIndexHtmlPath);
			if (bShouldWriteHtml)
			{
				FString StampedHtml = TemplateHtmlContent;
				StampedHtml.ReplaceInline(
					TEXT("<meta name=\"wcw-plugin-version\" content=\"__WCW_PLUGIN_STAMP__\" />"),
					*ExpectedMetaTag,
					ESearchCase::CaseSensitive);
				StampedHtml.ReplaceInline(
					TEXT("__WCW_PLUGIN_VERSION__"),
					*PluginVersion,
					ESearchCase::CaseSensitive);

				const FString HtmlTmpPath = OutIndexHtmlPath + TEXT(".tmp");
				if (FFileHelper::SaveStringToFile(StampedHtml, *HtmlTmpPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
					&& FM.Move(*OutIndexHtmlPath, *HtmlTmpPath, true, true))
				{
					UE_LOG(LogWcwPackageSize, Display, TEXT("Exported viewer HTML (v%s, stamp=%s) -> %s"), *PluginVersion, *ExpectedStamp, *OutIndexHtmlPath);
				}
				else
				{
					FM.Delete(*HtmlTmpPath, false, true, true);
					FM.Copy(*OutIndexHtmlPath, *BaseTemplateHtml, true, true);
				}
			}
		}
	}

	TMap<FString, int64> ByClass;
	TMap<FString, int64> ByParentFolder;
	TMap<FString, int64> ByFolder;
	TMap<FString, int64> ByChunkFromAssets;

	for (const FWcwAssetSizeEntry& E : AllEntries)
	{
		ByClass.FindOrAdd(E.AssetClass) += E.SizeBytes;
		ByParentFolder.FindOrAdd(E.ParentFolder) += E.SizeBytes;
		ByFolder.FindOrAdd(E.SubFolder) += E.SizeBytes;
		ByChunkFromAssets.FindOrAdd(E.ChunkLabel.IsEmpty() ? TEXT("Chunk 0") : E.ChunkLabel) += E.SizeBytes;
	}

	const TMap<FString, int64>& EffectiveByChunk = (StagedChunkContainerBytes.Num() > 0) ? StagedChunkContainerBytes : ByChunkFromAssets;

	AllEntries.Sort([](const FWcwAssetSizeEntry& A, const FWcwAssetSizeEntry& B)
	{
		if (A.SizeBytes != B.SizeBytes)
		{
			return A.SizeBytes > B.SizeBytes;
		}
		return A.PackagePath < B.PackagePath;
	});

	const FString NowStr = FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M"));
	const FString SafeFileId = WcwPackageSizeInternal::SanitizeFileId(BuildId);
	const FString DetailRelFile = FString::Printf(TEXT("history/detail_%s.js"), *SafeFileId);
	const FString DetailFullPath = FPaths::Combine(ReportDir, DetailRelFile);
	FM.MakeDirectory(*FPaths::GetPath(DetailFullPath), true);

	// Write history/detail_<BuildId>.js
	{
		TSharedRef<FJsonObject> DetailRoot = MakeShared<FJsonObject>();
		DetailRoot->SetStringField(TEXT("pluginVersion"), PluginVersion);
		DetailRoot->SetStringField(TEXT("buildId"), BuildId);
		DetailRoot->SetStringField(TEXT("cl"), Changelist);
		DetailRoot->SetStringField(TEXT("date"), NowStr);
		DetailRoot->SetStringField(TEXT("platform"), PlatformName);
		DetailRoot->SetStringField(TEXT("sourceMode"), SourceMode);
		DetailRoot->SetNumberField(TEXT("totalAssetsCount"), AllEntries.Num());

		const int32 LimitCount = FMath::Min(AllEntries.Num(), FMath::Max(100, Settings->MaxDetailAssets));
		TArray<TSharedPtr<FJsonValue>> AssetsJsonArray;
		AssetsJsonArray.Reserve(LimitCount);

		for (int32 i = 0; i < LimitCount; ++i)
		{
			const FWcwAssetSizeEntry& Item = AllEntries[i];
			TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetStringField(TEXT("path"), Item.PackagePath);
			Obj->SetStringField(TEXT("cls"), Item.AssetClass);
			Obj->SetStringField(TEXT("folder"), Item.SubFolder);
			Obj->SetStringField(TEXT("parentFolder"), Item.ParentFolder);
			Obj->SetStringField(TEXT("chunk"), Item.ChunkLabel.IsEmpty() ? TEXT("Chunk 0") : Item.ChunkLabel);
			Obj->SetNumberField(TEXT("bytes"), static_cast<double>(Item.SizeBytes));
			AssetsJsonArray.Add(MakeShared<FJsonValueObject>(Obj));
		}
		DetailRoot->SetArrayField(TEXT("assets"), AssetsJsonArray);

		FString DetailJsonStr;
		TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&DetailJsonStr);
		FJsonSerializer::Serialize(DetailRoot, Writer);

		const FString EscapedKey = BuildId.ReplaceCharWithEscapedChar();
		const FString DetailJsContent = FString::Printf(
			TEXT("// Auto-generated by WcwPackageSizeTracker\nwindow.COOK_DETAILS = window.COOK_DETAILS || {};\nwindow.COOK_DETAILS[\"%s\"] = %s;\n"),
			*EscapedKey,
			*DetailJsonStr);

		const FString DetailTmpPath = DetailFullPath + TEXT(".tmp");
		if (!FFileHelper::SaveStringToFile(DetailJsContent, *DetailTmpPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
			|| !FM.Move(*DetailFullPath, *DetailTmpPath, true, true))
		{
			OutError = FString::Printf(TEXT("Failed writing detail JS: %s"), *DetailFullPath);
			return false;
		}
	}

	// BEGIN WCW (yuu_kajii@winter-crown-works.com): Robust manifest_summary.js merge + history/detail_*.js salvage
	const FString ManifestFullPath = FPaths::Combine(ReportDir, TEXT("manifest_summary.js"));
	TArray<TSharedPtr<FJsonValue>> HistoryArray;

	auto ExtractJsonAfterMarker = [](const FString& JsText, const TCHAR* MarkerStr, TCHAR OpenCh, TCHAR CloseCh, FString& OutJsonSlice) -> bool
	{
		const int32 MarkerPos = JsText.Find(MarkerStr, ESearchCase::CaseSensitive);
		if (MarkerPos == INDEX_NONE)
		{
			return false;
		}
		const int32 EqPos = JsText.Find(TEXT("="), ESearchCase::CaseSensitive, ESearchDir::FromStart, MarkerPos);
		if (EqPos == INDEX_NONE)
		{
			return false;
		}

		int32 OpenPos = INDEX_NONE;
		for (int32 i = EqPos + 1; i < JsText.Len(); ++i)
		{
			if (JsText[i] == OpenCh)
			{
				OpenPos = i;
				break;
			}
		}
		if (OpenPos == INDEX_NONE)
		{
			return false;
		}

		// Bracket-depth scan respecting JSON string quotes and escapes
		int32 Depth = 0;
		bool bInString = false;
		bool bEscaped = false;
		for (int32 i = OpenPos; i < JsText.Len(); ++i)
		{
			const TCHAR Ch = JsText[i];
			if (bInString)
			{
				if (bEscaped)
				{
					bEscaped = false;
				}
				else if (Ch == TEXT('\\'))
				{
					bEscaped = true;
				}
				else if (Ch == TEXT('"'))
				{
					bInString = false;
				}
				continue;
			}

			if (Ch == TEXT('"'))
			{
				bInString = true;
			}
			else if (Ch == OpenCh)
			{
				++Depth;
			}
			else if (Ch == CloseCh)
			{
				--Depth;
				if (Depth == 0)
				{
					OutJsonSlice = JsText.Mid(OpenPos, i - OpenPos + 1);
					return true;
				}
			}
		}
		return false;
	};

	auto MapToSortedJsonObject = [](const TMap<FString, int64>& InMap) -> TSharedRef<FJsonObject>
	{
		TArray<TPair<FString, int64>> Pairs = InMap.Array();
		Pairs.Sort([](const TPair<FString, int64>& A, const TPair<FString, int64>& B)
		{
			if (A.Value != B.Value) return A.Value > B.Value;
			return A.Key < B.Key;
		});

		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		for (const TPair<FString, int64>& P : Pairs)
		{
			Obj->SetNumberField(P.Key, static_cast<double>(P.Value));
		}
		return Obj;
	};

	// 1. Load existing window.COOK_HISTORY from manifest_summary.js
	if (FM.FileExists(*ManifestFullPath))
	{
		FString ExistingJs;
		if (FFileHelper::LoadFileToString(ExistingJs, *ManifestFullPath))
		{
			bool bParsedHistory = false;
			FString JsonSlice;
			if (ExtractJsonAfterMarker(ExistingJs, TEXT("window.COOK_HISTORY"), TEXT('['), TEXT(']'), JsonSlice))
			{
				TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonSlice);
				TArray<TSharedPtr<FJsonValue>> ParsedArray;
				if (FJsonSerializer::Deserialize(Reader, ParsedArray))
				{
					HistoryArray = MoveTemp(ParsedArray);
					bParsedHistory = true;
				}
			}

			if (!bParsedHistory && !ExistingJs.TrimStartAndEnd().IsEmpty())
			{
				const FString BackupPath = ManifestFullPath + TEXT(".bak");
				FFileHelper::SaveStringToFile(ExistingJs, *BackupPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
				UE_LOG(LogWcwPackageSize, Warning,
					TEXT("[WCW] Failed parsing existing %s; backed up to %s"),
					*ManifestFullPath, *BackupPath);
			}
		}
	}

	// Track already registered buildIds
	TSet<FString> KnownBuildIds;
	for (const TSharedPtr<FJsonValue>& Val : HistoryArray)
	{
		const TSharedPtr<FJsonObject>* ObjPtr = nullptr;
		if (Val.IsValid() && Val->TryGetObject(ObjPtr) && ObjPtr)
		{
			FString ExistingId;
			if ((*ObjPtr)->TryGetStringField(TEXT("buildId"), ExistingId) && !ExistingId.IsEmpty())
			{
				KnownBuildIds.Add(ExistingId);
			}
		}
	}

	// 2. Salvage any orphaned history/detail_*.js files in ReportDir/history/ that are missing from manifest_summary.js
	{
		const FString HistoryDir = FPaths::Combine(ReportDir, TEXT("history"));
		TArray<FString> DetailFiles;
		FM.FindFiles(DetailFiles, *(HistoryDir / TEXT("detail_*.js")), true, false);

		for (const FString& DetailFileName : DetailFiles)
		{
			const FString CandidateRel = FString::Printf(TEXT("history/%s"), *DetailFileName);
			if (CandidateRel.Equals(DetailRelFile, ESearchCase::IgnoreCase))
			{
				continue; // Current build will be added below with exact full summary
			}

			const FString CandidateFull = FPaths::Combine(HistoryDir, DetailFileName);
			FString DetailJsText;
			if (!FFileHelper::LoadFileToString(DetailJsText, *CandidateFull))
			{
				continue;
			}

			FString DetailObjSlice;
			if (!ExtractJsonAfterMarker(DetailJsText, TEXT("window.COOK_DETAILS["), TEXT('{'), TEXT('}'), DetailObjSlice))
			{
				continue;
			}

			TSharedPtr<FJsonObject> DetailObj;
			TSharedRef<TJsonReader<>> DetailReader = TJsonReaderFactory<>::Create(DetailObjSlice);
			if (!FJsonSerializer::Deserialize(DetailReader, DetailObj) || !DetailObj.IsValid())
			{
				continue;
			}

			FString OrphanId;
			if (!DetailObj->TryGetStringField(TEXT("buildId"), OrphanId) || OrphanId.IsEmpty() || OrphanId == BuildId || KnownBuildIds.Contains(OrphanId))
			{
				continue;
			}

			FString OrphanCl, OrphanDate, OrphanPlat, OrphanSrcMode;
			DetailObj->TryGetStringField(TEXT("cl"), OrphanCl);
			DetailObj->TryGetStringField(TEXT("date"), OrphanDate);
			DetailObj->TryGetStringField(TEXT("platform"), OrphanPlat);
			DetailObj->TryGetStringField(TEXT("sourceMode"), OrphanSrcMode);

			double OrphanTotalAssets = 0.0;
			DetailObj->TryGetNumberField(TEXT("totalAssetsCount"), OrphanTotalAssets);

			TMap<FString, int64> RecByClass, RecByChunk, RecByParentFolder, RecByFolder, RecByContainer;
			int64 RecSumBytes = 0;

			const TArray<TSharedPtr<FJsonValue>>* AssetsArr = nullptr;
			if (DetailObj->TryGetArrayField(TEXT("assets"), AssetsArr) && AssetsArr)
			{
				for (const TSharedPtr<FJsonValue>& AVal : *AssetsArr)
				{
					const TSharedPtr<FJsonObject>* AObj = nullptr;
					if (!AVal.IsValid() || !AVal->TryGetObject(AObj) || !AObj) continue;

					double BytesD = 0.0;
					(*AObj)->TryGetNumberField(TEXT("bytes"), BytesD);
					const int64 B = static_cast<int64>(BytesD);
					RecSumBytes += B;

					FString Cls, Fld, PFld, Chk;
					(*AObj)->TryGetStringField(TEXT("cls"), Cls);
					(*AObj)->TryGetStringField(TEXT("folder"), Fld);
					(*AObj)->TryGetStringField(TEXT("parentFolder"), PFld);
					(*AObj)->TryGetStringField(TEXT("chunk"), Chk);

					if (!Cls.IsEmpty()) RecByClass.FindOrAdd(Cls) += B;
					if (!Fld.IsEmpty()) RecByFolder.FindOrAdd(Fld) += B;
					if (!PFld.IsEmpty()) RecByParentFolder.FindOrAdd(PFld) += B;
					RecByChunk.FindOrAdd(Chk.IsEmpty() ? TEXT("Chunk 0") : Chk) += B;
				}
			}

			const bool bOrphanPreCook =
				OrphanId.StartsWith(TEXT("PRECOOK_"), ESearchCase::IgnoreCase) ||
				OrphanId.StartsWith(TEXT("EST_"), ESearchCase::IgnoreCase) ||
				OrphanSrcMode.StartsWith(TEXT("Pre-Cook"), ESearchCase::IgnoreCase);

			RecByContainer.Add(
				bOrphanPreCook ? TEXT("Estimated IoStore/Pak (Pre-Cook)") : TEXT("Recovered from detail_*.js (Top-N)"),
				RecSumBytes);

			int64 RecReqBytes = 0;
			for (const TPair<FString, int64>& ChunkPair : RecByChunk)
			{
				for (const FString& ReqLabel : Settings->InitialRequiredChunks)
				{
					if (!ReqLabel.IsEmpty() && ChunkPair.Key.Equals(ReqLabel.TrimStartAndEnd(), ESearchCase::IgnoreCase))
					{
						RecReqBytes += ChunkPair.Value;
						break;
					}
				}
			}

			TSharedRef<FJsonObject> RecSummary = MakeShared<FJsonObject>();
			RecSummary->SetStringField(TEXT("buildId"), OrphanId);
			RecSummary->SetStringField(TEXT("cl"), OrphanCl);
			RecSummary->SetStringField(TEXT("date"), OrphanDate);
			RecSummary->SetStringField(TEXT("platform"), OrphanPlat.IsEmpty() ? PlatformName : OrphanPlat);
			RecSummary->SetStringField(TEXT("sourceMode"), OrphanSrcMode);
			RecSummary->SetStringField(TEXT("measureMode"), bOrphanPreCook ? TEXT("precook") : TEXT("cooked"));
			RecSummary->SetNumberField(TEXT("totalStagedBytes"), static_cast<double>(RecSumBytes));
			RecSummary->SetNumberField(TEXT("totalCookedBytes"), static_cast<double>(RecSumBytes));
			RecSummary->SetNumberField(TEXT("initialRequiredBytes"), static_cast<double>(RecReqBytes));
			RecSummary->SetNumberField(TEXT("assetCount"), OrphanTotalAssets > 0 ? OrphanTotalAssets : (AssetsArr ? AssetsArr->Num() : 0));
			RecSummary->SetStringField(TEXT("detailFile"), CandidateRel);
			RecSummary->SetObjectField(TEXT("byContainer"), MapToSortedJsonObject(RecByContainer));
			RecSummary->SetObjectField(TEXT("byChunk"), MapToSortedJsonObject(RecByChunk));
			RecSummary->SetObjectField(TEXT("byClass"), MapToSortedJsonObject(RecByClass));
			RecSummary->SetObjectField(TEXT("byParentFolder"), MapToSortedJsonObject(RecByParentFolder));
			RecSummary->SetObjectField(TEXT("byFolder"), MapToSortedJsonObject(RecByFolder));

			HistoryArray.Add(MakeShared<FJsonValueObject>(RecSummary));
			KnownBuildIds.Add(OrphanId);
			UE_LOG(LogWcwPackageSize, Display, TEXT("[WCW] Salvaged orphaned detail file into COOK_HISTORY: %s (%s)"), *OrphanId, *CandidateRel);
		}
	}

	// Compute Initial Required Chunks sum based on configured InitialRequiredChunks list
	int64 InitialRequiredBytes = 0;
	for (const TPair<FString, int64>& ChunkPair : EffectiveByChunk)
	{
		for (const FString& ReqLabel : Settings->InitialRequiredChunks)
		{
			if (!ReqLabel.IsEmpty() && ChunkPair.Key.Equals(ReqLabel.TrimStartAndEnd(), ESearchCase::IgnoreCase))
			{
				InitialRequiredBytes += ChunkPair.Value;
				break;
			}
		}
	}

	TSharedRef<FJsonObject> SummaryEntry = MakeShared<FJsonObject>();
	SummaryEntry->SetStringField(TEXT("pluginVersion"), PluginVersion);
	SummaryEntry->SetStringField(TEXT("buildId"), BuildId);
	SummaryEntry->SetStringField(TEXT("cl"), Changelist);
	SummaryEntry->SetStringField(TEXT("date"), NowStr);
	SummaryEntry->SetStringField(TEXT("platform"), PlatformName);
	SummaryEntry->SetStringField(TEXT("sourceMode"), SourceMode);
	const bool bIsPreCookMode =
		BuildId.StartsWith(TEXT("PRECOOK_"), ESearchCase::IgnoreCase) ||
		BuildId.StartsWith(TEXT("EST_"), ESearchCase::IgnoreCase) ||
		SourceMode.StartsWith(TEXT("Pre-Cook"), ESearchCase::IgnoreCase);
	SummaryEntry->SetStringField(TEXT("measureMode"), bIsPreCookMode ? TEXT("precook") : TEXT("cooked"));
	SummaryEntry->SetNumberField(TEXT("totalStagedBytes"), static_cast<double>(TotalEffectiveStagedBytes));
	SummaryEntry->SetNumberField(TEXT("totalCookedBytes"), static_cast<double>(TotalCookedBytes));
	SummaryEntry->SetNumberField(TEXT("initialRequiredBytes"), static_cast<double>(InitialRequiredBytes));
	SummaryEntry->SetNumberField(TEXT("assetCount"), AllEntries.Num());
	SummaryEntry->SetStringField(TEXT("detailFile"), DetailRelFile);
	SummaryEntry->SetObjectField(TEXT("byContainer"), MapToSortedJsonObject(ByContainer));
	SummaryEntry->SetObjectField(TEXT("byChunk"), MapToSortedJsonObject(EffectiveByChunk));
	SummaryEntry->SetObjectField(TEXT("byClass"), MapToSortedJsonObject(ByClass));
	SummaryEntry->SetObjectField(TEXT("byParentFolder"), MapToSortedJsonObject(ByParentFolder));
	SummaryEntry->SetObjectField(TEXT("byFolder"), MapToSortedJsonObject(ByFolder));

	// 3. Upsert current BuildId & prune entries whose detailFile was manually deleted
	TArray<TSharedPtr<FJsonValue>> CleanedHistory;
	CleanedHistory.Reserve(HistoryArray.Num() + 1);
	bool bReplaced = false;

	for (int32 Idx = 0; Idx < HistoryArray.Num(); ++Idx)
	{
		const TSharedPtr<FJsonObject>* ExistingObj = nullptr;
		if (!HistoryArray[Idx].IsValid() || !HistoryArray[Idx]->TryGetObject(ExistingObj) || !ExistingObj)
		{
			continue;
		}

		FString ExistingId;
		if (!(*ExistingObj)->TryGetStringField(TEXT("buildId"), ExistingId) || ExistingId.IsEmpty())
		{
			continue;
		}

		if (ExistingId == BuildId)
		{
			if (!bReplaced)
			{
				CleanedHistory.Add(MakeShared<FJsonValueObject>(SummaryEntry));
				bReplaced = true;
			}
			continue;
		}

		FString ExistingDetailRel;
		if ((*ExistingObj)->TryGetStringField(TEXT("detailFile"), ExistingDetailRel) && !ExistingDetailRel.IsEmpty())
		{
			const FString ExistingDetailAbs = FPaths::Combine(ReportDir, ExistingDetailRel);
			if (!FM.FileExists(*ExistingDetailAbs))
			{
				UE_LOG(LogWcwPackageSize, Display, TEXT("[WCW] Pruned history entry with missing detail file: %s (%s)"), *ExistingId, *ExistingDetailRel);
				continue;
			}
		}

		CleanedHistory.Add(HistoryArray[Idx]);
	}

	if (!bReplaced)
	{
		CleanedHistory.Add(MakeShared<FJsonValueObject>(SummaryEntry));
	}
	HistoryArray = MoveTemp(CleanedHistory);

	// 4. Sort chronologically BEFORE enforcing MaxHistoryCount so oldest entries are trimmed first
	HistoryArray.Sort([](const TSharedPtr<FJsonValue>& A, const TSharedPtr<FJsonValue>& B)
	{
		const TSharedPtr<FJsonObject>* ObjA = nullptr;
		const TSharedPtr<FJsonObject>* ObjB = nullptr;
		const bool bValidA = A.IsValid() && A->TryGetObject(ObjA) && ObjA != nullptr;
		const bool bValidB = B.IsValid() && B->TryGetObject(ObjB) && ObjB != nullptr;
		if (!bValidA || !bValidB) return bValidA;

		FString DateA, DateB, IdA, IdB;
		(*ObjA)->TryGetStringField(TEXT("date"), DateA);
		(*ObjB)->TryGetStringField(TEXT("date"), DateB);
		if (DateA != DateB) return DateA < DateB;

		(*ObjA)->TryGetStringField(TEXT("buildId"), IdA);
		(*ObjB)->TryGetStringField(TEXT("buildId"), IdB);
		return IdA < IdB;
	});

	const int32 MaxHist = Settings->MaxHistoryCount;
	if (MaxHist > 0 && HistoryArray.Num() > MaxHist)
	{
		const int32 RemoveCount = HistoryArray.Num() - MaxHist;
		for (int32 i = 0; i < RemoveCount; ++i)
		{
			const TSharedPtr<FJsonObject>* OldObj = nullptr;
			if (HistoryArray[i].IsValid() && HistoryArray[i]->TryGetObject(OldObj) && OldObj)
			{
				FString OldDetailRel;
				if ((*OldObj)->TryGetStringField(TEXT("detailFile"), OldDetailRel) && !OldDetailRel.IsEmpty())
				{
					const FString OldDetailAbs = FPaths::Combine(ReportDir, OldDetailRel);
					if (FM.FileExists(*OldDetailAbs))
					{
						FM.Delete(*OldDetailAbs, false, true, true);
					}
				}
			}
		}
		HistoryArray.RemoveAt(0, RemoveCount);
	}

	// 5. Serialize and atomically write manifest_summary.js via .tmp
	FString ManifestJsonArrayStr;
	TSharedRef<TJsonWriter<>> PrettyWriter = TJsonWriterFactory<>::Create(&ManifestJsonArrayStr);
	FJsonSerializer::Serialize(HistoryArray, PrettyWriter);

	TSharedRef<FJsonObject> ViewerConfigObj = MakeShared<FJsonObject>();
	ViewerConfigObj->SetStringField(TEXT("pluginVersion"), PluginVersion);
	ViewerConfigObj->SetStringField(TEXT("defaultLang"), ViewerDefaultLang.IsEmpty() ? TEXT("auto") : ViewerDefaultLang);
	TArray<TSharedPtr<FJsonValue>> ReqChunksJson;
	for (const FString& ReqChunk : Settings->InitialRequiredChunks)
	{
		const FString Trimmed = ReqChunk.TrimStartAndEnd();
		if (!Trimmed.IsEmpty())
		{
			ReqChunksJson.Add(MakeShared<FJsonValueString>(Trimmed));
		}
	}
	ViewerConfigObj->SetArrayField(TEXT("initialRequiredChunks"), ReqChunksJson);
	const int64 BudgetBytes = static_cast<int64>(FMath::Max(0, Settings->InitialRequiredBudgetMB)) * 1024LL * 1024LL;
	ViewerConfigObj->SetNumberField(TEXT("initialRequiredBudgetBytes"), static_cast<double>(BudgetBytes));

	FString ViewerConfigJsonStr;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> ConfigWriter =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&ViewerConfigJsonStr);
	FJsonSerializer::Serialize(ViewerConfigObj, ConfigWriter);

	const FString ManifestJsContent = FString::Printf(
		TEXT("// Auto-generated by WcwPackageSizeTracker v%s (file:// CORS-free loader)\nwindow.WCW_VIEWER_CONFIG = %s;\nwindow.COOK_HISTORY = %s;\n"),
		*PluginVersion,
		*ViewerConfigJsonStr,
		*ManifestJsonArrayStr);

	const FString ManifestTmpPath = ManifestFullPath + TEXT(".tmp");
	if (!FFileHelper::SaveStringToFile(ManifestJsContent, *ManifestTmpPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
		|| !FM.Move(*ManifestFullPath, *ManifestTmpPath, true, true))
	{
		FM.Delete(*ManifestTmpPath, false, true, true);
		OutError = FString::Printf(TEXT("Failed writing manifest JS: %s"), *ManifestFullPath);
		return false;
	}

	// Clean up stale .bak if parse/write succeeded cleanly
	const FString StaleBackupPath = ManifestFullPath + TEXT(".bak");
	if (HistoryArray.Num() > 1 && FM.FileExists(*StaleBackupPath))
	{
		FM.Delete(*StaleBackupPath, false, true, true);
	}
	// END WCW

	UE_LOG(LogWcwPackageSize, Display, TEXT("[OK] Updated %s (Entries: %d, Current: %.2f GB)"),
		*ManifestFullPath,
		HistoryArray.Num(),
		static_cast<double>(TotalEffectiveStagedBytes) / (1024.0 * 1024.0 * 1024.0));

	return true;
}

bool FWcwPackageSizeCollector::ExecuteAndWriteReport(const FWcwCollectOptions& Options, FString& OutIndexHtmlPath, FString& OutError)
{
	const UWcwPackageSizeSettings* Settings = GetDefault<UWcwPackageSizeSettings>();
	if (!Settings->bEnablePackageSizeTracker)
	{
		UE_LOG(LogWcwPackageSize, Warning, TEXT("WcwPackageSizeTracker is disabled in ProjectSettings (bEnablePackageSizeTracker=false). Skipping."));
		return true;
	}

	const FString PlatformName = Options.PlatformName.IsEmpty() ? Settings->DefaultTargetPlatform : Options.PlatformName;
	const FString ReportDir = Options.OverrideReportOutDir.IsEmpty()
		? ResolveDirectoryPath(Settings->DefaultReportOutputDir, PlatformName)
		: ResolveDirectoryPath(Options.OverrideReportOutDir, PlatformName);

	FString Changelist = Options.Changelist;
	if (Changelist.IsEmpty())
	{
		Changelist = Options.bIsPreCookEstimation
			? FDateTime::Now().ToString(TEXT("EST_%H%M"))
			: FPlatformMisc::GetEnvironmentVariable(TEXT("P4_CHANGELIST"));
		if (Changelist.IsEmpty())
		{
			Changelist = FDateTime::Now().ToString(TEXT("LOCAL_%H%M"));
		}
	}

	const FString BuildId = Options.BuildId.IsEmpty()
		? (Options.bIsPreCookEstimation ? FString::Printf(TEXT("PRECOOK_%s"), *Changelist) : FString::Printf(TEXT("CL%s"), *Changelist))
		: Options.BuildId;

	TArray<FWcwAssetSizeEntry> Assets;
	TMap<FString, int64> ByContainer;
	TMap<FString, int64> StagedChunkContainerBytes;
	FString SourceMode;
	int64 TotalEffectiveBytes = 0;
	int64 TotalCookedOrRawBytes = 0;

	if (Options.bIsPreCookEstimation)
	{
		if (!CollectPreCookEstimatedAssets(
			PlatformName,
			Settings->PreCookIgnorePrefixes,
			Settings->bRespectPackagingNeverCookDirs,
			Settings->bExcludeEditorOnlyPluginsAndClasses,
			Settings->FolderGroupingDepth,
			Settings->PreCookCompressionFactor,
			Assets,
			SourceMode,
			TotalCookedOrRawBytes))
		{
			OutError = TEXT("No project assets found for Pre-Cook estimation.");
			return false;
		}

		for (const FWcwAssetSizeEntry& E : Assets)
		{
			TotalEffectiveBytes += E.SizeBytes;
		}
		ByContainer.Add(TEXT("Estimated IoStore/Pak (Pre-Cook)"), TotalEffectiveBytes);
	}
	else
	{
		// Auto-resolve Windows vs WindowsClient (or IniPlatformName vs PlatformName) under Saved/Cooked and Saved/StagedBuilds
		FString SavedBaseFull = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
		FPaths::CollapseRelativeDirectories(SavedBaseFull);

		FString EffectiveCookPlatDir = PlatformName;
		if (!IFileManager::Get().DirectoryExists(*FPaths::Combine(SavedBaseFull, TEXT("Cooked"), EffectiveCookPlatDir)))
		{
			const FString ClientVariant = PlatformName + TEXT("Client");
			if (IFileManager::Get().DirectoryExists(*FPaths::Combine(SavedBaseFull, TEXT("Cooked"), ClientVariant)))
			{
				EffectiveCookPlatDir = ClientVariant;
			}
			else if (PlatformName.EndsWith(TEXT("Client"), ESearchCase::IgnoreCase))
			{
				const FString BaseVariant = PlatformName.LeftChop(6);
				if (IFileManager::Get().DirectoryExists(*FPaths::Combine(SavedBaseFull, TEXT("Cooked"), BaseVariant)))
				{
					EffectiveCookPlatDir = BaseVariant;
				}
			}
		}

		FString EffectiveStagePlatDir = PlatformName;
		if (!IFileManager::Get().DirectoryExists(*FPaths::Combine(SavedBaseFull, TEXT("StagedBuilds"), EffectiveStagePlatDir)))
		{
			if (IFileManager::Get().DirectoryExists(*FPaths::Combine(SavedBaseFull, TEXT("StagedBuilds"), EffectiveCookPlatDir)))
			{
				EffectiveStagePlatDir = EffectiveCookPlatDir;
			}
			else if (IFileManager::Get().DirectoryExists(*FPaths::Combine(SavedBaseFull, TEXT("StagedBuilds"), PlatformName + TEXT("Client"))))
			{
				EffectiveStagePlatDir = PlatformName + TEXT("Client");
			}
		}

		const FString CookedDir = FPaths::Combine(SavedBaseFull, TEXT("Cooked"), EffectiveCookPlatDir, FApp::GetProjectName());

		const FString MetadataDir = Options.OverrideCookedMetadataDir.IsEmpty()
			? FPaths::Combine(CookedDir, TEXT("Metadata"))
			: ResolveDirectoryPath(Options.OverrideCookedMetadataDir, PlatformName);

		const FString StagedDir = Options.OverrideStagedDir.IsEmpty()
			? FPaths::Combine(SavedBaseFull, TEXT("StagedBuilds"), EffectiveStagePlatDir)
			: ResolveDirectoryPath(Options.OverrideStagedDir, PlatformName);

		TMap<FString, int64> UtocChunkBytes;
		if (!CollectPostCookAssets(
			CookedDir,
			MetadataDir,
			StagedDir,
			Settings->IgnorePackagePrefixes,
			Settings->FolderGroupingDepth,
			Settings->bAutoReadCryptoKeysFromIni,
			Assets,
			UtocChunkBytes,
			SourceMode,
			TotalCookedOrRawBytes))
		{
			OutError = FString::Printf(TEXT("Failed collecting cooked assets from MetadataDir: %s"), *MetadataDir);
			return false;
		}

		TArray<FWcwAssetSizeEntry> NonAssets;
		int64 StagedTotal = 0;
		ScanStagedDirectory(StagedDir, ByContainer, StagedChunkContainerBytes, NonAssets, StagedTotal);

		Assets.Append(MoveTemp(NonAssets));

		if (StagedTotal > 0)
		{
			TotalEffectiveBytes = StagedTotal;
		}
		else
		{
			for (const FWcwAssetSizeEntry& E : Assets)
			{
				TotalEffectiveBytes += E.SizeBytes;
			}
			ByContainer.Add(TEXT("Cooked Assets (Stage Not Found)"), TotalEffectiveBytes);
		}
	}

	const FString ViewerDefaultLang = FWcwPackageSizeLoc::ResolveViewerConfigLangCode(Options.OverrideViewerLanguage);

	return WriteViewerAndJsFiles(
		ReportDir,
		Options.bForceOverwriteHtml,
		BuildId,
		Changelist,
		PlatformName,
		SourceMode,
		ViewerDefaultLang,
		TotalEffectiveBytes,
		TotalCookedOrRawBytes,
		ByContainer,
		StagedChunkContainerBytes,
		Assets,
		OutIndexHtmlPath,
		OutError);
}
