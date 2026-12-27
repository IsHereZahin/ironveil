#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UObjectGlobals.h"
#include "IronveilMapPreloader.generated.h"

class UPackage;

/**
 * Loads a match map in the background while the lobby counts down, so Start never freezes the screen.
 *
 * Opening a map that is not in memory blocks the game thread while it loads from disk; on a phone that is seconds of a
 * frozen picture. This starts the same package loading asynchronously (as seamless travel does) and holds it here, on
 * the game instance, so the garbage collection inside UEngine::LoadMap keeps it. LoadMap then finds the package
 * already in memory and skips the disk load; only setting the world up remains. The hold is dropped once the map has
 * opened, or when the lobby cancels.
 */
UCLASS()
class IRONVEIL_API UIronveilMapPreloader : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static UIronveilMapPreloader* Get(const UObject* WorldContextObject);

	/** Starts loading Map's package in the background, unless it is already loading or held. */
	void Preload(const FSoftObjectPath& Map);

	/** True once Map's package has loaded, or failed to (opening it then reports the error the usual way). */
	bool IsFinished(const FSoftObjectPath& Map) const;

	/** 0 to 1 while Map loads; asked for every frame while somebody watches. It never goes back. */
	float AdvanceProgress(const FSoftObjectPath& Map, float DeltaSeconds);

	/** Lets go of the loaded package (and forgets a load in flight), so memory can be reclaimed. */
	void Release();

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

private:
	void HandlePackageLoaded(const FName& PackageName, UPackage* Package, EAsyncLoadingResult::Type Result);
	void HandlePostLoadMap(UWorld* OpenedWorld);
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

	FDelegateHandle PostLoadMapHandle;
};
