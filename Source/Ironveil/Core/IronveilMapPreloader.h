#pragma once

#include "Core/IronveilMatchAssets.h"
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UObjectGlobals.h"
#include "IronveilMapPreloader.generated.h"

class UPackage;
struct FActorsInitializedParams;

/**
 * Loads a match map, and what every match needs besides it, in the background while the lobby counts down, so Start never
 * freezes the screen.
 *
 * Opening a map that is not in memory blocks the game thread while it loads from disk; on a phone that is seconds of a
 * frozen picture. This starts the same package loading asynchronously (as seamless travel does) and holds it here, on
 * the game instance, so the garbage collection inside UEngine::LoadMap keeps it. LoadMap then finds the package
 * already in memory and skips the disk load; only setting the world up remains. The hold is dropped once the map has
 * opened, or when the lobby cancels.
 *
 * What a match needs besides its map (FIronveilMatchAssets) stays held through the match and into the next one, whichever
 * way it was opened: whatever of it is not there as its world is set up is waited for then, before the first picture. The
 * game state says when the opening is over and when the match is; the lobby has none of it.
 */
UCLASS()
class IRONVEIL_API UIronveilMapPreloader : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static UIronveilMapPreloader* Get(const UObject* WorldContextObject);

	/** Starts loading Map's package and what a match needs in the background, unless they are already loading or held. */
	void Preload(const FSoftObjectPath& Map);

	/** True once all of it has loaded, or failed to (opening the map then reports the error the usual way). */
	bool IsFinished(const FSoftObjectPath& Map) const;

	/** 0 to 1 while Map loads; asked for every frame while somebody watches. It never goes back. */
	float AdvanceProgress(const FSoftObjectPath& Map, float DeltaSeconds);

	/** Begins to read what a match needs besides its map, if it is not held; nothing on a dedicated server. */
	void HoldMatchAssets();
	/** Lets go of what only the opening shows: everybody is down. */
	void ReleaseOpening();

	/** Lets go of everything (and forgets a load in flight), so memory can be reclaimed. */
	void Release();

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

private:
	void HandlePackageLoaded(const FName& PackageName, UPackage* Package, EAsyncLoadingResult::Type Result);
	void HandlePreLoadMap(const FString& Map);
	void HandleActorsInitialized(const FActorsInitializedParams& Params);
	void HandlePostLoadMap(UWorld* OpenedWorld);
	void ReleaseMap();
	static FName GetPackageName(const FSoftObjectPath& Map);

	UPROPERTY(Transient)
	TObjectPtr<UPackage> LoadedPackage;

	/**
	 * The map's world. A package does not keep what is inside it alive, and outside the editor LoadMap's garbage
	 * collection would take the unreferenced world (and with it the whole map), so it is held here too.
	 */
	UPROPERTY(Transient)
	TObjectPtr<UWorld> LoadedWorld;

	/** The package loading or loaded, and whether its load has reported back. */
	FName RequestedPackage;
	bool bFinished = false;

	/** What AdvanceProgress last said, and the most packages it has seen waiting at once. */
	float Progress = 0.f;
	int32 MostWaiting = 0;

	FIronveilMatchAssets MatchAssets;

	FDelegateHandle PreLoadMapHandle;
	FDelegateHandle ActorsInitializedHandle;
	FDelegateHandle PostLoadMapHandle;
};
