#include "Core/IronveilMapPreloader.h"

#include "Core/IronveilLog.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "UObject/Package.h"

namespace
{
	constexpr float PreloadMaxProgressPerSecond = 0.6f;
	/** The last step belongs to the map itself. */
	constexpr float PreloadMostBeforeDone = 0.99f;
}

UIronveilMapPreloader* UIronveilMapPreloader::Get(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<UIronveilMapPreloader>() : nullptr;
}

void UIronveilMapPreloader::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &ThisClass::HandlePostLoadMap);
}

void UIronveilMapPreloader::Deinitialize()
{
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
	Release();
	Super::Deinitialize();
}

FName UIronveilMapPreloader::GetPackageName(const FSoftObjectPath& Map)
{
	return Map.IsNull() ? NAME_None : FName(*Map.GetLongPackageName());
}

void UIronveilMapPreloader::Preload(const FSoftObjectPath& Map)
{
	const FName PackageName = GetPackageName(Map);
	if (PackageName.IsNone() || PackageName == RequestedPackage)
	{
		return;
	}
	Release();
	RequestedPackage = PackageName;
	bFinished = false;

	// As seamless travel does: UWorld::PostLoad reads the world type from here, so the map loads as a game world.
	UWorld::WorldTypePreLoadMap.FindOrAdd(PackageName) = EWorldType::Game;
	UE_LOG(LogIronveil, Log, TEXT("Lobby: loading %s in the background."), *PackageName.ToString());
	LoadPackageAsync(PackageName.ToString(), FLoadPackageAsyncDelegate::CreateUObject(this, &ThisClass::HandlePackageLoaded), 0, PKG_ContainsMap);
}

void UIronveilMapPreloader::HandlePackageLoaded(const FName& PackageName, UPackage* Package, EAsyncLoadingResult::Type Result)
{
	UWorld::WorldTypePreLoadMap.Remove(PackageName);
	if (PackageName != RequestedPackage)
	{
		// Released (the lobby cancelled) while it loaded; nothing holds it, so the garbage collector may take it.
		return;
	}
	bFinished = true;
	UWorld* World = Package && Result == EAsyncLoadingResult::Succeeded ? UWorld::FindWorldInPackage(Package) : nullptr;
	if (World)
	{
		// Loaded as a game world, as LoadMap would; while it waits it is marked inactive, because LoadMap treats any
		// other game world without a world context as a leak (and crashes). LoadMap sets the type again as it opens it.
		World->WorldType = EWorldType::Inactive;
		LoadedPackage = Package;
		LoadedWorld = World;
		UE_LOG(LogIronveil, Log, TEXT("Lobby: %s is loaded and ready to open."), *PackageName.ToString());
	}
	else
	{
		UE_LOG(LogIronveil, Warning, TEXT("Lobby: background load of %s failed; opening it will load it again."), *PackageName.ToString());
	}
}

bool UIronveilMapPreloader::IsFinished(const FSoftObjectPath& Map) const
{
	const FName PackageName = GetPackageName(Map);
	return PackageName.IsNone() || (PackageName == RequestedPackage && bFinished);
}

float UIronveilMapPreloader::AdvanceProgress(const FSoftObjectPath& Map, float DeltaSeconds)
{
	if (IsFinished(Map))
	{
		return 1.f;
	}
	if (GetPackageName(Map) != RequestedPackage)
	{
		return 0.f;
	}
	// A packaged game's loader knows no percentage (GetAsyncLoadPercentage answers -1). What it does know is how many
	// packages are still on their way: they pile up as the map's needs are found, then grow fewer.
	const int32 Waiting = GetNumAsyncPackages();
	MostWaiting = FMath::Max(MostWaiting, Waiting);
	const float Loaded = MostWaiting > 0 ? 1.f - static_cast<float>(Waiting) / MostWaiting : 0.f;
	// The first few, seen before the pile has grown, must not count for much: it moves no faster than this.
	Progress = FMath::Max(Progress, FMath::Min3(Loaded, Progress + PreloadMaxProgressPerSecond * DeltaSeconds, PreloadMostBeforeDone));
	return Progress;
}

void UIronveilMapPreloader::Release()
{
	LoadedPackage = nullptr;
	LoadedWorld = nullptr;
	RequestedPackage = NAME_None;
	bFinished = false;
	Progress = 0.f;
	MostWaiting = 0;
}

void UIronveilMapPreloader::HandlePostLoadMap(UWorld* OpenedWorld)
{
	// The map that opened is held by the engine now (or a different one opened); either way this hold is done.
	Release();
}
