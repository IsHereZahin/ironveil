#include "World/BlockoutWorldSubsystem.h"

#include "Core/IronveilLog.h"
#include "Core/IronveilSettings.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "World/TestRangeBlockout.h"

bool UBlockoutWorldSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UBlockoutWorldSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (!GetDefault<UIronveilSettings>()->IsBlockoutMap(&InWorld))
	{
		return;
	}

	// An authored copy of the blockout (placed in the map and possibly edited) takes precedence.
	if (TActorIterator<ATestRangeBlockout> Existing(&InWorld); Existing)
	{
		return;
	}

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SpawnParameters.ObjectFlags |= RF_Transient;

	if (!InWorld.SpawnActor<ATestRangeBlockout>(ATestRangeBlockout::StaticClass(), FTransform::Identity, SpawnParameters))
	{
		UE_LOG(LogIronveil, Error, TEXT("Failed to spawn the test range blockout in %s."), *InWorld.GetMapName());
	}
}
