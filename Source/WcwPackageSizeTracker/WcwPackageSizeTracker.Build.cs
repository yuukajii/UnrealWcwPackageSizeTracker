// Copyright (c) 2026 WinterCrownWORKS. All Rights Reserved.

using System.IO;
using UnrealBuildTool;

public class WcwPackageSizeTracker : ModuleRules
{
	public WcwPackageSizeTracker(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// UE 5.5+ moved IO/IoStore.h under Runtime/Core/Internal/IO
		PrivateIncludePaths.Add(Path.Combine(GetModuleDirectory("Core"), "Internal"));

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"DeveloperSettings"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Projects",
				"Json",
				"JsonUtilities",
				"AssetRegistry",
				"RenderCore",
				"TargetPlatform",
				"ApplicationCore",
				"Slate",
				"SlateCore",
				"UnrealEd",
				"ToolMenus"
			}
		);
	}
}
