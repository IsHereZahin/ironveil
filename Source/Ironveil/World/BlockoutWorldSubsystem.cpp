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

	// Every machine spawns its own copy under the same name. Marking it net-addressable lets the server refer to it,
	// which character movement needs: players stand on it, and corrections are sent relative to what they stand on.
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.Name = TEXT("IronveilTestRangeBlockout");
	SpawnParameters.NameMode = FActorSpawnParameters::ESpawnActorNameMode::Required_ReturnNull;
	SpawnParameters.bDeferConstruction = true;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SpawnParameters.ObjectFlags |= RF_Transient;

	ATestRangeBlockout* Blockout = InWorld.SpawnActor<ATestRangeBlockout>(ATestRangeBlockout::StaticClass(), FTransform::Identity, SpawnParameters);
	if (!Blockout)
	{
		UE_LOG(LogIronveil, Error, TEXT("Failed to spawn the test range blockout in %s."), *InWorld.GetMapName());
		return;
	}
	Blockout->SetNetAddressable();
	Blockout->FinishSpawning(FTransform::Identity);
}
