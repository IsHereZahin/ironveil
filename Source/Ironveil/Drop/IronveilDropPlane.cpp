#include "Drop/IronveilDropPlane.h"

#include "Components/AudioComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Sound/SoundBase.h"
#include "UObject/SoftObjectPath.h"

namespace
{
	/** It flies on past the land this long after its door has shut, until nobody can still be looking at it. */
	constexpr double SecondsPastTheLand = 25.0;
	constexpr float EngineLoudness = 0.7f;
	constexpr float EngineFadeSeconds = 2.f;

	/**
	 * Degrees a second the blades are drawn turning. Slower than they would: past half the gap between two of the five
	 * (36 degrees) from one picture to the next, at 30 a second, they would seem to turn back. The rest is the blur's.
	 */
	constexpr float PropellerTurn = 1000.f;
	/** The second turns the other way, half a gap between two blades on from the first: alike, they looked stopped. */
	constexpr float PropellerStagger = 36.f;

	/** A heavy thing on moving air: it rolls, nods and rides up and down a little, each in its own time (degrees, cm, seconds). */
	constexpr double RollBy = 1.5;
	constexpr double RollSeconds = 5.3;
	constexpr double NodBy = 0.5;
	constexpr double NodSeconds = 4.1;
	constexpr double RideBy = 30.0;
	constexpr double RideSeconds = 6.0;

	double Swing(double Time, double Seconds)
	{
		return FMath::Sin(Time * UE_DOUBLE_TWO_PI / Seconds);
	}

	UStaticMesh* Model(const TCHAR* Name)
	{
		return Cast<UStaticMesh>(FSoftObjectPath(FString::Printf(TEXT("/Game/Items/Models/%s.%s"), Name, Name)).TryLoad());
	}
}

AIronveilDropPlane::AIronveilDropPlane()
{
	PrimaryActorTick.bCanEverTick = true;
	SetReplicates(false);
	Hull = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Hull"));
	SetRootComponent(Hull);
	IronveilPlaceholderArt::MakeCosmetic(Hull);
	for (const TCHAR* Name : { TEXT("PropLeft"), TEXT("PropRight") })
	{
		UStaticMeshComponent* Propeller = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		// The hull's sockets carry the same names.
		Propeller->SetupAttachment(Hull, Name);
		IronveilPlaceholderArt::MakeCosmetic(Propeller);
		Propellers.Add(Propeller);
	}
	Engines = CreateDefaultSubobject<UAudioComponent>(TEXT("Engines"));
	Engines->SetupAttachment(Hull);
	Engines->bAutoActivate = false;
	Engines->SetVolumeMultiplier(EngineLoudness);
}

void AIronveilDropPlane::Fly(const FIronveilFlight& InFlight)
{
	Flight = InFlight;
	Hull->SetStaticMesh(Model(TEXT("SM_Drop_Plane")));
	for (UStaticMeshComponent* Propeller : Propellers)
	{
		Propeller->SetStaticMesh(Model(TEXT("SM_Drop_Propeller")));
	}
	SetActorHiddenInGame(false);
	SetActorTickEnabled(true);
	Engines->SetSound(Cast<USoundBase>(FSoftObjectPath(TEXT("/Game/Items/Sounds/S_Drop_Plane.S_Drop_Plane")).TryLoad()));
	Engines->Play();
}

void AIronveilDropPlane::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const AGameStateBase* State = GetWorld()->GetGameState();
	if (!State || !Flight.IsSet())
	{
		return;
	}
	const double Now = State->GetServerWorldTimeSeconds();
	SetActorLocationAndRotation(Flight.GetLocation(Now) + FVector(0.0, 0.0, RideBy * Swing(Now, RideSeconds)),
		FRotator(NodBy * Swing(Now, NodSeconds), Flight.Heading, RollBy * Swing(Now, RollSeconds)));
	const double Turned = FMath::Fmod(Now * PropellerTurn, 360.0);
	for (int32 Index = 0; Index < Propellers.Num(); ++Index)
	{
		Propellers[Index]->SetRelativeRotation(FRotator(0.0, 0.0, Index % 2 == 0 ? Turned : PropellerStagger - Turned));
	}
	if (Now > Flight.StartTime + Flight.DoorCloses + SecondsPastTheLand)
	{
		SetActorHiddenInGame(true);
		SetActorTickEnabled(false);
		Engines->FadeOut(EngineFadeSeconds, 0.f);
	}
}
