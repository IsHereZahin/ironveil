#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDeparture.h"
#include "Drop/IronveilOpeningSounds.h"
#include "GameFramework/Actor.h"
#include "IronveilAircraftBunker.generated.h"

class UAudioComponent;
class UBoxComponent;
class UPoseableMeshComponent;
class UStaticMeshComponent;

/** What the bunker's materials read from its parts (custom primitive data). */
namespace IronveilBunkerData
{
	/** On the body and the gate: how bright the hall's lamps are, and how far the gate stands open and lets the day in, 0 to 1. */
	inline constexpr int32 HallLamps = 0;
	inline constexpr int32 GateOpen = 1;
	/** On the lamps: the hall's again, then how bright the red warning lamps are and how far they have turned (turns, 0 to 1). */
	inline constexpr int32 WarningLamps = 1;
	inline constexpr int32 WarningTurn = 2;
}

/** How the gate moves by the start's clock: whatever shows it or sounds of it asks here. */
namespace IronveilBunkerGate
{
	/** The bolts have fallen, and a jolt runs through the leaves before they part. */
	inline constexpr double JoltAt = IronveilDropClock::GateOpens + 0.6;
	/** How far the leaves go (cm): the inner ones, which meet in the middle, and the outer ones behind them. */
	inline constexpr double InnerGoes = 1750.0;
	inline constexpr double OuterGoes = 875.0;

	/** How far it stands open at a time of the start, 0 to 1. */
	IRONVEIL_API double GetShare(double Seconds);
}

/**
 * The aircraft bunker a match opens at, one asset for any place on any map: hill, portal, hall and gate, the apron before it
 * and the strip beyond. Its origin is the middle of its threshold, on the floor, and X leads out of the gate: the space
 * IronveilDeparture works in. The map's generator sets it down and gives it its strip, made for the land there.
 *
 * At rest its gate is shut and the small doors in it stand open. A match's start makes it move by the server's clock on
 * every machine, so nothing is sent: AIronveilGameState tells it which one.
 */
UCLASS(NotBlueprintable)
class IRONVEIL_API AIronveilAircraftBunker : public AActor
{
	GENERATED_BODY()

public:
	AIronveilAircraftBunker();

	/** Where a match opens: by chance where the map has several, null where it has none. */
	static const AIronveilAircraftBunker* Choose(const UWorld& World);
	/** The one that stands there, or null. */
	static AIronveilAircraftBunker* FindAt(const UWorld& World, const FIronveilDepartureSite& Site);

	FIronveilDepartureSite GetSite() const;

	/** Its gate, lamps and the ring round the waiting players go by this start from now on; one that is not planned leaves it at rest. */
	void Follow(const FIronveilDeparture& InDeparture);

	virtual void Tick(float DeltaSeconds) override;

	/** What the players call it. */
	UPROPERTY(EditAnywhere, Category = "Bunker")
	FText PlaceName;

	/** How the strip rises beyond the level apron: height for length, below 0 where it falls. */
	UPROPERTY(EditAnywhere, Category = "Bunker")
	float StripRise = 0.f;

	/** Hill, portal, hall, everything on and before it, and the apron: the same everywhere. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Body;

	/** The strip, on the land it lies on. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Strip;

	/** Four leaves and two small doors on bones of their own: one mesh, one draw. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UPoseableMeshComponent> Gate;

	/** Closes the strip where the land of the map ends, once nothing takes off there any more. The generator sets it down in its place. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Barrier;

	/** Never drawn: what stops a player but no shot, no look and no camera (railings, fence, the mast's lattice). */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Rails;

	/** The glow of all its lamps. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Lamps;

	/** The horn on the wall on the waiting players' side, and the gate from its bolts to its stop. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UAudioComponent> HornSound;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UAudioComponent> GateSound;

protected:
	virtual void BeginPlay() override;

private:
	UStaticMeshComponent* AddPart(const TCHAR* Name);
	UBoxComponent* AddWall(const TCHAR* Name, const FBox& Box, FName Profile);
	UAudioComponent* AddVoice(const TCHAR* Name, const FVector& Place, float Loudness);

	/** Everything as it stands then, on the departure's clock; long after it, at rest. */
	void Stand(double Seconds);
	void MoveGate(double Share, double DoorsOpen);

	/** The shut gate as bodies and shots meet it, with the way through its small doors left free. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TArray<TObjectPtr<UBoxComponent>> GateWalls;

	/** Unseen, round where the players wait: until they have flown, off the aircraft's way. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TArray<TObjectPtr<UBoxComponent>> WaitingWalls;

	FIronveilDeparture Departure;
	FIronveilOpeningVoice HornVoice;
	FIronveilOpeningVoice GateVoice;
};
