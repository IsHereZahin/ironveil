#include "Characters/IronveilFallGround.h"

#include "Engine/HitResult.h"
#include "Engine/World.h"

namespace
{
	/** No steeper than this (the normal's height, about 45 degrees): all that the movement walks on. */
	constexpr double SteepestNormalZ = 0.7;
	/** Nowhere further from the plane than so many cm: a stair's edges and the ground's own bumps, not a kerb or a wall. */
	constexpr double MostUneven = 12.0;
	/** The body gives so much where it touches. */
	constexpr double SinksIn = 3.0;

	/** The ground is asked for in so many rows from the feet to the far end, each to the left, in the middle and to the right. */
	constexpr int32 LieRows = 5;
	constexpr double LieHalfWidth = 30.0;
	/** Over and under the feet; on a slope or a stair's edge they are that far off what is right under them. */
	constexpr double FeetSearch = 30.0;

	/** Nothing stands where a ball of this size goes from the feet to the far end, this high over the ground. */
	constexpr double RoomRadius = 30.0;
	constexpr double RoomHeight = 45.0;

	FCollisionObjectQueryParams GetSolid()
	{
		return FCollisionObjectQueryParams(ECC_WorldStatic);
	}

	bool TraceGround(const UWorld& World, const FVector& Near, double Search, const FCollisionQueryParams& Params, FHitResult& Hit)
	{
		const FVector Up(0.0, 0.0, Search);
		return World.LineTraceSingleByObjectType(Hit, Near + Up, Near - Up, GetSolid(), Params) && !Hit.bStartPenetrating;
	}
}

TOptional<FIronveilFallGround> FIronveilFallGround::Find(const UWorld& World, const FVector& Feet, float Yaw, float Reach, const FCollisionQueryParams& Params)
{
	const FRotationMatrix Facing(FRotator(0.f, Yaw, 0.f));
	const FVector Ahead = Facing.GetScaledAxis(EAxis::X);
	const FVector Right = Facing.GetScaledAxis(EAxis::Y);
	const double RowApart = Reach / (LieRows - 1);

	// Each search sets out from the ground found before: from the feet's height a long fall's far end is out of reach on a steep slope.
	double Heights[LieRows][3];
	double Near = Feet.Z;
	for (int32 Row = 0; Row < LieRows; ++Row)
	{
		for (const int32 Side : { 0, -1, 1 })
		{
			const double Search = Side != 0 ? LieHalfWidth + MostUneven : Row == 0 ? FeetSearch : FMath::Abs(RowApart) + MostUneven;
			FVector Spot = Feet + Ahead * (RowApart * Row) + Right * (LieHalfWidth * Side);
			Spot.Z = Near;
			FHitResult Hit;
			if (!TraceGround(World, Spot, Search, Params, Hit))
			{
				return {};
			}
			Heights[Row][Side + 1] = Hit.ImpactPoint.Z;
			Near = Side == 0 ? Hit.ImpactPoint.Z : Near;
		}
	}

	// The plane nearest to all of them: its height in their middle, and how it climbs ahead and to the right.
	double Middle = 0.0;
	double Climb = 0.0;
	double Tilt = 0.0;
	double ClimbOver = 0.0;
	double TiltOver = 0.0;
	const auto GetFar = [RowApart](int32 Row) { return RowApart * (Row - (LieRows - 1) * 0.5); };
	for (int32 Row = 0; Row < LieRows; ++Row)
	{
		for (const int32 Side : { -1, 0, 1 })
		{
			const double Height = Heights[Row][Side + 1] - Feet.Z;
			Middle += Height / (LieRows * 3);
			Climb += Height * GetFar(Row);
			Tilt += Height * LieHalfWidth * Side;
			ClimbOver += FMath::Square(GetFar(Row));
			TiltOver += FMath::Square(LieHalfWidth * Side);
		}
	}
	Climb /= ClimbOver;
	Tilt /= TiltOver;
	double Highest = 0.0;
	double Lowest = 0.0;
	for (int32 Row = 0; Row < LieRows; ++Row)
	{
		for (const int32 Side : { -1, 0, 1 })
		{
			const double Off = Heights[Row][Side + 1] - Feet.Z - Middle - Climb * GetFar(Row) - Tilt * LieHalfWidth * Side;
			Highest = FMath::Max(Highest, Off);
			Lowest = FMath::Min(Lowest, Off);
		}
	}

	FIronveilFallGround Ground;
	Ground.Normal = (FVector::UpVector - Ahead * Climb - Right * Tilt).GetSafeNormal();
	Ground.Rise = Middle + Climb * GetFar(0) + FMath::Max(Highest - SinksIn, 0.0);
	if (Ground.Normal.Z < SteepestNormalZ || FMath::Max(Highest, -Lowest) > MostUneven || FMath::Abs(Ground.Rise) > FeetSearch)
	{
		return {};
	}

	const FVector Along = Ahead * Reach + FVector(0.0, 0.0, Climb * Reach);
	const FVector From = Feet + FVector(0.0, 0.0, Ground.Rise) + Ground.Normal * RoomHeight;
	const FVector To = From + Along - Along.GetSafeNormal() * RoomRadius;
	if (World.SweepTestByObjectType(From, To, FQuat::Identity, GetSolid(), FCollisionShape::MakeSphere(static_cast<float>(RoomRadius)), Params))
	{
		return {};
	}
	return Ground;
}

FIronveilFallGround FIronveilFallGround::FindUnder(const UWorld& World, const FVector& Feet, const FCollisionQueryParams& Params)
{
	FIronveilFallGround Ground;
	FHitResult Hit;
	if (TraceGround(World, Feet, FeetSearch, Params, Hit))
	{
		Ground.Normal = Hit.ImpactNormal.Z < SteepestNormalZ ? FVector::UpVector : FVector(Hit.ImpactNormal);
		Ground.Rise = Hit.ImpactPoint.Z - Feet.Z;
	}
	return Ground;
}

double FIronveilFallGround::GetLift(const FQuat& Turned, TConstArrayView<FPart> Parts) const
{
	double OnPlane = -UE_BIG_NUMBER;
	double OnLevel = -UE_BIG_NUMBER;
	for (const FPart& Part : Parts)
	{
		// Higher than it is thick, a part needs nothing under it.
		const double Needs = FMath::Min(Part.Place.Z, Part.Thickness);
		OnPlane = FMath::Max(OnPlane, Needs - (Turned.RotateVector(Part.Place) | Normal));
		OnLevel = FMath::Max(OnLevel, Needs - Part.Place.Z);
	}
	return Parts.IsEmpty() ? 0.0 : (OnPlane - OnLevel) / Normal.Z;
}
