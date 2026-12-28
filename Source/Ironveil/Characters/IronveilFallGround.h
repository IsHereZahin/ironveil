#pragma once

#include "CoreMinimal.h"

class UWorld;
struct FCollisionQueryParams;

/**
 * The ground a dead body lies on, as one plane: as steep as anybody can walk, up, down or across, and over a stair's edges.
 * It lies on the highest of what is under it, so nothing of the body ends in the ground.
 *
 * Found only from the solid ground and from where the body stood and faced, so every machine finds the same.
 */
struct IRONVEIL_API FIronveilFallGround
{
	FVector Normal = FVector::UpVector;
	/** Where the plane passes the feet: so far straight over them, or under them (below 0), as on a slope, where the capsule's round end holds them up. */
	double Rise = 0.0;

	FQuat GetSlope() const { return FQuat::FindBetweenNormals(FVector::UpVector, Normal); }

	/** For a body that reaches so far ahead of Feet, looking toward Yaw (behind them, Reach below 0). None where it would not lie flat, or not have the room. */
	static TOptional<FIronveilFallGround> Find(const UWorld& World, const FVector& Feet, float Yaw, float Reach, const FCollisionQueryParams& Params);
	/** Only what the feet stand on; level where that is nothing. */
	static FIronveilFallGround FindUnder(const UWorld& World, const FVector& Feet, const FCollisionQueryParams& Params);

	/** A part of the body that may come to touch the ground: where it is over level ground, from the feet, and how thick it is. */
	struct FPart
	{
		FVector Place = FVector::ZeroVector;
		double Thickness = 0.0;
	};
	/**
	 * How far straight up the body has to be moved while it is turned only by Turned, short of the plane or past it, for its
	 * lowest part to be as near to the plane as it is to level ground. Nothing once it is turned all the way.
	 */
	double GetLift(const FQuat& Turned, TConstArrayView<FPart> Parts) const;
};
