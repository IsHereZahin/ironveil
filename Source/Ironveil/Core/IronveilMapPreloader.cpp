#include "Core/IronveilMapPreloader.h"

#include "Core/IronveilLog.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "UObject/Package.h"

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

float UIronveilMapPreloader::GetProgress(const FSoftObjectPath& Map) const
{
	if (IsFinished(Map))
	{
		return 1.f;
	}
	const FName PackageName = GetPackageName(Map);
	const float Percent = PackageName == RequestedPackage ? GetAsyncLoadPercentage(PackageName) : -1.f;
	return Percent >= 0.f ? FMath::Clamp(Percent / 100.f, 0.f, 1.f) : 0.f;
}

void UIronveilMapPreloader::Release()
{
	LoadedPackage = nullptr;
	LoadedWorld = nullptr;
	RequestedPackage = NAME_None;
	bFinished = false;
}

void UIronveilMapPreloader::HandlePostLoadMap(UWorld* OpenedWorld)
{
	// The map that opened is held by the engine now (or a different one opened); either way this hold is done.
	Release();
}
