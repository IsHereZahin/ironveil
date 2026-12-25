#include "Drop/IronveilFlight.h"

#include "Drop/IronveilDropTuning.h"

namespace
{
	/** The door shuts this far before the land ends, so the last one out still comes down on it. */
	constexpr double DoorShutsBeforeEdge = 3000.0;
}

FIronveilFlight FIronveilFlight::Plan(const FBox2D& Land, float LowestGround, double StartTime, FRandomStream& Random)
{
	const UIronveilDropTuning& Tuning = *GetDefault<UIronveilDropTuning>();
	const FVector2D Half = Land.GetExtent();
	const bool bSmall = Half.GetMax() * 2.0 <= Tuning.SmallMapSize;

	FIronveilFlight Flight;
	Flight.Heading = Random.FRandRange(-180.f, 180.f);
	Flight.Speed = bSmall ? Tuning.SmallMapPlaneSpeed : Tuning.LargeMapPlaneSpeed;
	Flight.Height = bSmall ? Tuning.SmallMapPlaneHeight : Tuning.LargeMapPlaneHeight;
	Flight.StartTime = StartTime;
	Flight.DoorOpens = Tuning.SecondsBeforeDoor;

	const FVector2D Way(Flight.GetDirection());
	const FVector2D Across(-Way.Y, Way.X);
	const FVector2D Through = Across * Random.FRandRange(-1.f, 1.f) * Tuning.LineOffsetShare * Half.GetMin();
	// How far along the line, before and after the point nearest the middle, it is over the land's square.
	double From = -TNumericLimits<double>::Max();
	double To = TNumericLimits<double>::Max();
	for (int32 Axis = 0; Axis < 2; ++Axis)
	{
		if (FMath::Abs(Way[Axis]) > UE_KINDA_SMALL_NUMBER)
		{
			const double A = (-Half[Axis] - Through[Axis]) / Way[Axis];
			const double B = (Half[Axis] - Through[Axis]) / Way[Axis];
			From = FMath::Max(From, FMath::Min(A, B));
			To = FMath::Min(To, FMath::Max(A, B));
		}
	}
	const double Length = FMath::Max(To - From - DoorShutsBeforeEdge, 1.0);
	Flight.DoorCloses = Flight.DoorOpens + static_cast<float>(Length / Flight.Speed);
	const FVector2D Begin = Land.GetCenter() + Through + Way * (From - Flight.DoorOpens * Flight.Speed);
	Flight.Start = FVector(Begin.X, Begin.Y, LowestGround + Flight.Height);
	return Flight;
}

double FIronveilFlight::GetTimeNear(const FVector& Location) const
{
	return StartTime + FVector::DotProduct(Location - Start, GetDirection()) / FMath::Max(Speed, 1.f);
}
