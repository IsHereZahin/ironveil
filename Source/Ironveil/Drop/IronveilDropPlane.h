#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDeparture.h"
#include "Drop/IronveilDropSite.h"
#include "Drop/IronveilFlight.h"
#include "GameFramework/Actor.h"
#include "IronveilDropPlane.generated.h"

class UAudioComponent;
class UPoseableMeshComponent;
class USoundBase;
class UStaticMeshComponent;

/**
 * The drop's transport, as this machine draws it: it rolls out to the players and goes up with them, then flies the
 * match's flight they jump from. All of it, down to its wheels, ramp and engines' note, is worked out from the server's
 * clock, so nothing is ever sent and whoever joins late sees what everybody sees. AIronveilGameState makes it. It carries
 * nobody: whoever is aboard rides the same clock themselves. What the eye cannot see of it is not drawn.
 */
UCLASS(NotPlaceable, Transient)
class IRONVEIL_API AIronveilDropPlane : public AActor
{
	GENERATED_BODY()

public:
	AIronveilDropPlane();

	/** Before the flight: out to the players, and up with them (IronveilDeparture::AircraftAt). */
	void Depart(const FIronveilDeparture& InDeparture);
	void Fly(const FIronveilFlight& InFlight);

	virtual void Tick(float DeltaSeconds) override;

private:
	/** Where the eye is against it. */
	struct FSight;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Hull;

	/** The inside, its light painted in. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Hold;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Ramp;

	/** Wheels, legs, doors, flaps, blades and the ramp's rams (IronveilDropWorks). */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UPoseableMeshComponent> Works;

	/** What the eye makes of the propellers as they turn, all four one draw. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Propellers;

	/** The air the wing tips leave spinning. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Trails;

	/** Its lamps' glow, all of them one draw. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Lamps;

	/** The dust it stirs up, on the ground under it (IronveilDropWake). */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Wake;

	/** The engines, heard over the whole land; on top of them their roar at full power; and the hold, for who sits in it. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UAudioComponent> Engines;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UAudioComponent> Roar;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UAudioComponent> Cabin;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> RampWhine;

	UStaticMeshComponent* AddPart(const TCHAR* Name);
	UAudioComponent* AddLoop(const TCHAR* Name);
	void LoadParts();
	void Prepare();

	bool IsDeparting(double ServerTime) const;
	/** Over the land: its wheels are in, its ramp comes down for the jump. */
	FIronveilAirPose PoseInFlight(double ServerTime) const;
	FSight LookAt(const FIronveilAirPose& Pose) const;

	/** Seconds on the departure's clock, over the land on the flight's. */
	void Draw(const FIronveilAirPose& Pose, const FSight& Sight, double Seconds, bool bOverLand);
	/** Seconds on the departure's clock. Over the land none are lit: nobody sees it from in front there, and it costs nothing. */
	void LightLamps(const FIronveilAirPose& Pose, double Seconds, bool bSeen);
	/** Running: how much of its engines turns already, 0 to 1. */
	void PlayLoops(const FIronveilAirPose& Pose, const FSight& Sight, float Running, bool bDeparting);
	/** What happens once, at its moment: passed since the last picture, or not at all. */
	void PlayMoments(double From, double Until, bool bDeparting);

	FIronveilDeparture Departure;
	FIronveilDropSite Site;
	FIronveilFlight Flight;
	bool bLoaded = false;
	/** When the last picture was, on the clock it went by: the departure's or, after it, the flight's. */
	TOptional<double> LastSeconds;
	bool bLastDeparting = false;
};
