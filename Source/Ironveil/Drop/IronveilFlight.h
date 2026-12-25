#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "IronveilFlight.generated.h"

/**
 * This match's flight over the map: a straight line at one height and speed, sent once in the game state. Every machine
 * works out where the plane is from the server's clock, so the plane itself sends nothing.
 */
USTRUCT()
struct IRONVEIL_API FIronveilFlight
{
	GENERATED_BODY()

	/** Where the plane is at StartTime (world cm). */
	UPROPERTY()
	FVector_NetQuantize Start = FVector::ZeroVector;

	/** The way it flies (degrees; 0 is the map's north). */
	UPROPERTY()
	float Heading = 0.f;

	UPROPERTY()
	float Speed = 0.f;

	/** How far over the land's lowest ground it flies (cm). */
	UPROPERTY()
	float Height = 0.f;

	/** Server time in seconds; 0 while there is no flight. */
	UPROPERTY()
	double StartTime = 0.0;

	/** Seconds after StartTime between which players may jump. Whoever is left at the end is put out of the door. */
	UPROPERTY()
	float DoorOpens = 0.f;

	UPROPERTY()
	float DoorCloses = 0.f;

	/** A random line over the land, its door open from one edge to the other. */
	static FIronveilFlight Plan(const FBox2D& Land, float LowestGround, double StartTime, FRandomStream& Random);

	bool IsSet() const { return StartTime > 0.0; }
	FVector GetDirection() const { return FRotator(0.f, Heading, 0.f).Vector(); }
	FVector GetLocation(double ServerTime) const { return Start + GetDirection() * (Speed * FMath::Max(ServerTime - StartTime, 0.0)); }
	FVector GetVelocity() const { return GetDirection() * Speed; }
	bool IsDoorOpen(double ServerTime) const { return IsSet() && ServerTime - StartTime >= DoorOpens; }
	bool IsOver(double ServerTime) const { return IsSet() && ServerTime - StartTime >= DoorCloses; }
	/** The server time at which the plane passes nearest to a place. */
	double GetTimeNear(const FVector& Location) const;
};
