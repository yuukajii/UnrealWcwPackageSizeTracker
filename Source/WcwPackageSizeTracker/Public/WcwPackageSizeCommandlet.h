// Copyright (c) 2026 WinterCrownWORKS. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "WcwPackageSizeCommandlet.generated.h"

/**
 * CI / Headless Commandlet for WCW Package Size Tracker.
 *
 * Usage (Post-Cook / IoStore actual size tracking):
 *   UnrealEditor-Cmd.exe YourProject.uproject -run=WcwPackageSize -Platform=Windows -CL=10588 -OutDir="\\nas\share\Viewer\Windows" -unattended -nop4 -nosplash
 *
 * Usage (Zero-LoadObject Pre-Cook fast estimation):
 *   UnrealEditor-Cmd.exe YourProject.uproject -run=WcwPackageSize -PreCook -Platform=Windows -BuildId=PRECOOK_10588 -unattended -nop4 -nosplash
 */
UCLASS()
class WCWPACKAGESIZETRACKER_API UWcwPackageSizeCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UWcwPackageSizeCommandlet();

	virtual int32 Main(const FString& Params) override;
};
