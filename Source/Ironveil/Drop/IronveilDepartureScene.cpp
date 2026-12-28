#include "Drop/IronveilDepartureScene.h"

#include "Components/PrimitiveComponent.h"
#include "ContentStreaming.h"
#include "Core/IronveilLog.h"
#include "Drop/IronveilDeparture.h"
#include "Drop/IronveilFlight.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameModes/IronveilGameState.h"

namespace
{
	/** The hill's back foot, in the bunker's space (cm): only what lies wholly behind it is left out. */
	constexpr double BehindHill = -5800.0;
	/** When a part of it comes back: every one while the view is in the hold. */
	constexpr double ComesBack[] = { 46.0, 48.0, 50.0, 52.0 };
	constexpr int32 PartCount = UE_ARRAY_COUNT(ComesBack);
	static_assert(ComesBack[0] > IronveilDropClock::BoardingFrom && ComesBack[PartCount - 1] < IronveilDropClock::SeenFromStrip);
	/** How long before the flight comes over the land its textures are asked for, and how long they are kept (seconds). */
	constexpr double LandSentForBefore = 9.0;
	constexpr float LandKeptFor = 12.f;

	/**
	 * Whether all of a part (its box in the bunker's space) is hidden by the hill from anywhere in the place they wait in: behind its
	 * foot, and between the lines of sight past its two flanks.
	 */
	bool IsBehindHill(const FBox& Part)
	{
		return Part.Max.X < BehindHill && Part.Max.Y < 2000.0 + 0.3 * (Part.Min.X + 5000.0) && Part.Min.Y > 1.8 * (Part.Max.X + 1300.0) - 3800.0;
	}
}

const FName AIronveilDepartureScene::LeftOutTag(TEXT("LeftOutBehindBunker"));

AIronveilDepartureScene::AIronveilDepartureScene()
{
	PrimaryActorTick.bCanEverTick = true;
	SetReplicates(false);
}

void AIronveilDepartureScene::FindLeftOut(const FTransform& Bunker)
{
	bFound = true;
	for (const AActor* Actor : GetWorld()->PersistentLevel->Actors)
	{
		if (!Actor)
		{
			continue;
		}
		TInlineComponentArray<UPrimitiveComponent*> Parts(Actor);
		for (UPrimitiveComponent* Part : Parts)
		{
			if (Part->ComponentHasTag(LeftOutTag) && IsBehindHill(Part->Bounds.GetBox().InverseTransformBy(Bunker)))
			{
				LeftOut.Add(Part);
			}
		}
	}
	const FVector Middle = Bunker.GetLocation();
	LeftOut.Sort([&Middle](const TWeakObjectPtr<UPrimitiveComponent>& A, const TWeakObjectPtr<UPrimitiveComponent>& B)
	{
		return FVector::DistSquared(A->Bounds.Origin, Middle) < FVector::DistSquared(B->Bounds.Origin, Middle);
	});
	UE_LOG(LogIronveil, Log, TEXT("Opening: %d parts behind the hill are left out of the picture."), LeftOut.Num());
}

void AIronveilDepartureScene::ShowParts(APlayerController& Viewer, int32 Back)
{
	LeftOutFor = &Viewer;
	PartsBack = Back;
	const TSet<TWeakObjectPtr<UPrimitiveComponent>> Ours(LeftOut);
	Viewer.HiddenPrimitiveComponents.RemoveAll([&Ours](const TWeakObjectPtr<UPrimitiveComponent>& Hidden) { return Ours.Contains(Hidden); });
	const int32 Shown = LeftOut.Num() * Back / PartCount;
	Viewer.HiddenPrimitiveComponents.Append(LeftOut.GetData() + Shown, LeftOut.Num() - Shown);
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
		Destroy();
		return;
	}
	APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
	if (!Viewer || !Viewer->IsLocalController())
	{
		return;
	}
	Steps.Update(*State, DeltaSeconds);
	if (!bFound)
	{
		FindLeftOut(State->GetDeparture().Site.GetWorld());
	}
	const double Seconds = State->GetDeparture().IsSet() ? State->GetDepartureSeconds() : 0.0;
	int32 Back = 0;
	for (const double When : ComesBack)
	{
		Back += Seconds >= When ? 1 : 0;
	}
	if (LeftOutFor != Viewer || Back != PartsBack)
	{
		ShowParts(*Viewer, Back);
	}
	const FIronveilFlight& Flight = State->GetFlight();
	if (!bSentForLand && Flight.IsSet() && Seconds > IronveilDropClock::Ends - LandSentForBefore)
	{
		// From down here much of the land has only its smallest textures: without this it would sharpen under the players' eyes.
		bSentForLand = true;
		IStreamingManager::Get().AddViewLocation(Flight.Start, 1.f, /*bOverrideLocation*/ false, LandKeptFor);
	}
}

void AIronveilDepartureScene::EndPlay(const EEndPlayReason::Type Reason)
{
	if (APlayerController* Viewer = LeftOutFor.Get())
	{
		ShowParts(*Viewer, PartCount);
	}
	Super::EndPlay(Reason);
}
