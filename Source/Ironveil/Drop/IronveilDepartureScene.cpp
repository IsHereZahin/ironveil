#include "Drop/IronveilDepartureScene.h"

#include "Components/PrimitiveComponent.h"
#include "ContentStreaming.h"
#include "Core/IronveilLog.h"
#include "Drop/IronveilDeparture.h"
#include "Drop/IronveilFlight.h"
#include "Engine/Level.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameModes/IronveilGameState.h"
#include "Misc/PackageName.h"

namespace
{
	const TCHAR* const AirfieldPath = TEXT("/Game/Maps/L_Airfield");
	/** The same on every machine, so that what players stand on has one name for the server and its clients. */
	const TCHAR* const AirfieldName = TEXT("L_Airfield_Departure");
	/** How long before the flight comes over the land its textures are asked for, and how long they are kept (seconds). */
	constexpr double LandSentForBefore = 9.0;
	constexpr float LandKeptFor = 12.f;
}

AIronveilDepartureScene::AIronveilDepartureScene()
{
	PrimaryActorTick.bCanEverTick = true;
	SetReplicates(false);
}

bool AIronveilDepartureScene::Exists()
{
	return FPackageName::DoesPackageExist(AirfieldPath);
}

void AIronveilDepartureScene::BringIn()
{
	if (Airfield)
	{
		return;
	}
	bool bFound = false;
	Airfield = ULevelStreamingDynamic::LoadLevelInstance(GetWorld(), AirfieldPath, IronveilDeparture::Origin, FRotator::ZeroRotator, bFound, AirfieldName);
	if (!bFound)
	{
		UE_LOG(LogIronveil, Warning, TEXT("No airfield: %s is missing."), AirfieldPath);
	}
}

void AIronveilDepartureScene::BeThere()
{
	BringIn();
	if (Airfield && !Airfield->IsLevelVisible())
	{
		const double Began = FPlatformTime::Seconds();
		GetWorld()->FlushLevelStreaming();
		UE_LOG(LogIronveil, Log, TEXT("Airfield: waited %.0f ms for it."), (FPlatformTime::Seconds() - Began) * 1000.0);
	}
}

void AIronveilDepartureScene::ShowLand(APlayerController& Viewer, bool bShow)
{
	if (bShow)
	{
		const TSet<TWeakObjectPtr<UPrimitiveComponent>> Ours(Land);
		Viewer.HiddenPrimitiveComponents.RemoveAll([&Ours](const TWeakObjectPtr<UPrimitiveComponent>& Hidden) { return Ours.Contains(Hidden); });
		LandHiddenFrom.Reset();
		return;
	}
	if (Land.IsEmpty())
	{
		for (const AActor* Actor : GetWorld()->PersistentLevel->Actors)
		{
			// The map's own things: whatever a match makes as it goes (players, the plane) is wanted here too.
			if (!Actor || !Actor->IsNetStartupActor())
			{
				continue;
			}
			TInlineComponentArray<UPrimitiveComponent*> Parts(Actor);
			for (UPrimitiveComponent* Part : Parts)
			{
				// Only the sky's domes are drawn at any distance.
				if (!Part->bNeverDistanceCull)
				{
					Land.Add(Part);
				}
			}
		}
	}
	Viewer.HiddenPrimitiveComponents.Append(Land);
	LandHiddenFrom = &Viewer;
	UE_LOG(LogIronveil, Log, TEXT("Airfield: %d parts of the land left out of the picture."), Land.Num());
}

void AIronveilDepartureScene::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const AIronveilGameState* State = GetWorld()->GetGameState<AIronveilGameState>();
	if (!State)
	{
		return;
	}
	if (!State->IsBeforeFlight())
	{
		if (Airfield)
		{
			Airfield->SetIsRequestingUnloadAndRemoval(true);
		}
		UE_LOG(LogIronveil, Log, TEXT("Airfield: gone."));
		Destroy();
		return;
	}
	APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
	if (!Viewer || !Viewer->IsLocalController())
	{
		return;
	}
	Steps.Update(*State, DeltaSeconds);
	if (LandHiddenFrom != Viewer)
	{
		ShowLand(*Viewer, false);
	}
	const FIronveilFlight& Flight = State->GetFlight();
	if (!bSentForLand && Flight.IsSet() && State->GetDepartureSeconds() > IronveilDeparture::Ends - LandSentForBefore)
	{
		// Three kilometres off, the land has only its smallest textures: without this it would sharpen under the players' eyes.
		bSentForLand = true;
		IStreamingManager::Get().AddViewLocation(Flight.Start, 1.f, /*bOverrideLocation*/ false, LandKeptFor);
	}
}

void AIronveilDepartureScene::EndPlay(const EEndPlayReason::Type Reason)
{
	if (APlayerController* Viewer = LandHiddenFrom.Get())
	{
		ShowLand(*Viewer, true);
	}
	Super::EndPlay(Reason);
}
