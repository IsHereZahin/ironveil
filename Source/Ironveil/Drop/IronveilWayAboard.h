#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDeparture.h"

/** The numbers of the ways aboard, for who works them out and for who plans them. */
namespace IronveilWaysAboard
{
	/** Nobody is planned faster than this on the straight. */
	inline constexpr double Run = 720.0;
	/** Going faster than this (cm/s) as it began: to a stand first, in one of these times, or round into the way as they go. */
	inline constexpr double GoingFrom = 150.0;
	inline constexpr double Stops[] = { 0.0, 0.07, 0.12, 0.2, 0.3 };
	/** From a stand to the run's pace. */
	inline constexpr double SetsOffOver = 0.36;

	/** What somebody is doing as they are called: where, going where, coming down from a jump or not. The standing aircraft's own space. */
	struct FCalled
	{
		FVector2D From;
		FVector2D Went;
		double Lands;
		bool bGoing;

		FCalled(const FTransform& Aircraft, const FIronveilBoarder& Boarder, double Ground);
		/** Where their feet come down, and where they stand after a stop of so many seconds. */
		FVector2D GetDown() const { return From + Went * Lands; }
		FVector2D GetStand(double Stop) const { return GetDown() + (bGoing ? Went * (Stop * 0.5) : FVector2D::ZeroVector); }
		/** Where they are if they set off no more. */
		FVector2D GetAt(double Since, double Stop) const;
	};

	/** The straight way from a place to the bend, and what is left from there. */
	struct FLane
	{
		/** The bend's radius, the speed round it, the angles it begins and ends at. */
		double Radius;
		double Speed;
		double From;
		double Until;
		/** Where it begins, the way it goes there, and how far that is. */
		FVector2D Begins;
		FVector2D Way;
		double Far;
		/** Over the last of the straight they come down to the bend's speed. */
		double Slows;
		/** The time in line before the ramp, and that from the bend's beginning to the ramp's foot. */
		double InLine;
		double Rest;

		/** The seat says which file they go in, and how fast they come to the ramp. */
		FLane(const FVector2D& Place, int32 Seat);
		/** The straight at a pace; and the pace for a time. */
		double TimeAt(double Pace) const;
		double PaceFor(double Seconds) const;
	};

	/** Round into the way without a stop: none where the turn is too much. */
	struct FRound
	{
		FVector2D Reached;
		double Takes;
		double Pace;
	};
	TOptional<FRound> RoundInto(const FCalled& Called, int32 Seat, double RampAt);

	/** Over the ramp's hinge, and down on the seat, for a foot on the ramp's foot at a time. */
	double HingeAt(double RampAt, int32 Seat);
	double SitsAt(double RampAt, int32 Seat);
	/** From this place along the transport on whoever goes to that seat goes no faster than at a walk. */
	double WalksFrom(int32 Seat);
}

/**
 * One player's whole way from the call to their seat, made again by every machine from the little that is sent: a stop or a
 * landing first if they were on the run or in a jump, straight to a bend behind the tail, never before the propellers,
 * round it to the ramp, up in two files, along the hold and round into the seat. Worked out once and asked for any moment.
 */
class IRONVEIL_API FIronveilWayAboard
{
public:
	/** A point someone passes: when (seconds after the call), where and how fast (the standing aircraft's own space, height left out). */
	struct FPass
	{
		double Time;
		FVector2D At;
		FVector2D Velocity;
	};

	FIronveilWayAboard(const FIronveilDeparture& InDeparture, const FIronveilBoarder& InBoarder);

	/** Where they are, on the departure's clock, from the call until the flight is over the land. */
	FIronveilBoarderPose At(double Seconds) const;

	const FIronveilDeparture& GetDeparture() const { return Departure; }
	const FIronveilBoarder& GetBoarder() const { return Boarder; }
	/** When their foot is on the ramp's foot, on the departure's clock; long ago for who came late. */
	double GetRampAt() const { return IronveilDropClock::BoardingFrom + Boarder.GetRampSeconds(); }
	/** When they begin to sit down, on the departure's clock. */
	double GetSitsAt() const { return IronveilDropClock::BoardingFrom + Sits; }

	// What the plan looks at (IronveilBoardingPlan): seconds after the call, the standing aircraft's own space.

	/** Where they are over the ground, and how fast. */
	FVector2D Follow(double Since, FVector2D& OutVelocity) const;
	/** The pace of the straight run (cm/s). */
	double GetPace() const { return Pace; }

private:
	/** Down from a jump, to a stand, or round into the way: everything until the run is at its pace. Returns the way from there. */
	IronveilWaysAboard::FLane SetOff();
	/** On to the seat. */
	void RunAndSit(const IronveilWaysAboard::FLane& Lane);
	FTransform GetSeat() const { return IronveilDeparture::SeatInAircraft(Boarder.Seat); }

	FIronveilDeparture Departure;
	FIronveilBoarder Boarder;
	FTransform Aircraft;
	/** -1 the left file and wall, 1 the right. */
	double Side = 1.0;
	double Pace = 0.0;
	/** How a jump they were in ends: up or down (cm/s) and how high (cm) at the call. */
	double Up = 0.0;
	double High = 0.0;
	double Lands = 0.0;
	double SetsOff = 0.0;
	/** The bend begins, they are in under the hold's roof, stand beside the seat, sit down. */
	double AtBend = 0.0;
	double IsIn = 0.0;
	double Beside = 0.0;
	double Sits = 0.0;
	TArray<FPass, TInlineAllocator<28>> Passes;
};
