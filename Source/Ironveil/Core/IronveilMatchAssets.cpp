#include "Core/IronveilMatchAssets.h"

#include "Animation/AnimMontage.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Core/IronveilLog.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Misc/CoreDelegates.h"

namespace
{
	/** Everything in these is a match's own: guns, items and their cases, effects and sounds. All of it is small. */
	const FName Folders[] = { TEXT("/Game/Weapons/Effects"), TEXT("/Game/Weapons/Sounds"), TEXT("/Game/Items/Models"), TEXT("/Game/Items/Sounds") };
	/** Here only the moves that are asked for by name; the body's animation blueprint brings the rest itself. */
	const FName MovesFolder = TEXT("/Game/Characters/Animations");
	/** How a body falls (AIronveilCharacter). */
	const TCHAR* const Falls[] = { TEXT("/Game/Characters/Mannequins/Anims/Death/MM_Death_Front_01.MM_Death_Front_01"), TEXT("/Game/Characters/Mannequins/Anims/Death/MM_Death_Back_01.MM_Death_Back_01") };

#if !UE_BUILD_SHIPPING
	/** Before this the match itself is still coming into being (seconds). */
	constexpr double WatchedAfter = 5.0;
#endif
}

void FIronveilMatchAssets::Hold()
{
	if (Held)
	{
		return;
	}
	const IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	TArray<FAssetData> Found;
	Registry.GetAssetsByPaths(TArray<FName>(Folders, UE_ARRAY_COUNT(Folders)), Found);
	FARFilter Moves;
	Moves.PackagePaths.Add(MovesFolder);
	Moves.ClassPaths.Add(UAnimMontage::StaticClass()->GetClassPathName());
	Registry.GetAssets(Moves, Found);

	TArray<FSoftObjectPath> Paths;
	Paths.Reserve(Found.Num() + UE_ARRAY_COUNT(Falls));
	for (const FAssetData& Asset : Found)
	{
		Paths.Add(Asset.GetSoftObjectPath());
	}
	for (const TCHAR* const Fall : Falls)
	{
		Paths.Add(FSoftObjectPath(Fall));
	}
	UE_LOG(LogIronveil, Display, TEXT("Match assets: %d to hold."), Paths.Num());
	Held = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
#if !UE_BUILD_SHIPPING
	HeldSince = FPlatformTime::Seconds();
	Watching = FCoreDelegates::OnSyncLoadPackage.AddRaw(this, &FIronveilMatchAssets::Watch);
#endif
}

void FIronveilMatchAssets::Release()
{
#if !UE_BUILD_SHIPPING
	FCoreDelegates::OnSyncLoadPackage.Remove(Watching);
	Watching.Reset();
#endif
	if (Held)
	{
		Held->ReleaseHandle();
		Held.Reset();
	}
}

#if !UE_BUILD_SHIPPING
void FIronveilMatchAssets::Watch(const FString& Package) const
{
	const double Since = FPlatformTime::Seconds() - HeldSince;
	if (Since > WatchedAfter)
	{
		UE_LOG(LogIronveil, Display, TEXT("Match assets: %s was read at once, %.1f s into the match."), *Package, Since);
	}
}
#endif
