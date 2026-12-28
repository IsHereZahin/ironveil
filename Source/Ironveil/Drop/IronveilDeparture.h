#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDropClock.h"
#include "Engine/NetSerialization.h"
#include "IronveilDeparture.generated.h"

/**
 * Where a match opens: at an aircraft bunker (AIronveilAircraftBunker), wherever it stands on its map. Everything of the
 * opening is worked out in the bunker's own space (cm: 0 the middle of its threshold, on the floor; X out of the gate, Y to
 * the right, Z up) and turned into the world here, at the end.
 */
USTRUCT()
struct IRONVEIL_API FIronveilDepartureSite
{
	GENERATED_BODY()

	UPROPERTY()
	FVector_NetQuantize Place = FVector::ZeroVector;

	/** The way out of the gate (degrees). */
	UPROPERTY()
	float Yaw = 0.f;

	/** How the strip rises beyond the level apron: height for length, below 0 where it falls. */
	UPROPERTY()
	float Rise = 0.f;

	FTransform GetWorld() const { return FTransform(FRotator(0.0, Yaw, 0.0), Place); }

	/** The ground's height on the aircraft's way, so far out of the gate, over the hall's floor; and how it rises there. */
	double GroundAt(double X) const;
	double SlopeAt(double X) const;

	/** Over the ground there, in the world. */
	FVector ToWorld(const FVector2D& Local, double Height = 0.0) const { return GetWorld().TransformPositionNoScale(FVector(Local, GroundAt(Local.X) + Height)); }
};

/**
 * The opening of a match that starts with a drop: everybody waits before an aircraft bunker, its gate opens, the transport
 * rolls out to them, they run aboard and sit down, and it takes off for the land they jump over. Sent in the game state;
 * every machine works out all of it from the server's clock (IronveilDropClock), so neither the gate nor the aircraft nor
 * the boarding sends anything more.
 */
USTRUCT()
struct IRONVEIL_API FIronveilDeparture
{
	GENERATED_BODY()

	/** The match is going to open this way. */
	UPROPERTY()
	bool bPlanned = false;

	/** Server time in seconds at which the players stand on the apron; 0 until they do. Below 0 when a test puts the clock ahead. */
	UPROPERTY()
	double StartTime = 0.0;

	UPROPERTY()
	FIronveilDepartureSite Site;

	/** When the ramp begins to rise: known for good once everybody has set off, as it waits for the last of them. */
	UPROPERTY()
	float RampCloses = static_cast<float>(IronveilDropClock::RampCloses);

	bool IsSet() const { return StartTime != 0.0; }
	/** Seconds since the players stood there; below 0 before. */
	double GetSeconds(double ServerTime) const { return ServerTime - StartTime; }
	double GetRampShut() const { return RampCloses + IronveilDropClock::RampShuts; }
};

/**
 * One player's way aboard: where they stood when boarding began, the seat they take, and what of the way was settled for
 * them so that nobody runs into anybody (IronveilBoardingPlan). Sent once a player; the rest every machine makes alike.
 */
USTRUCT()
struct IRONVEIL_API FIronveilBoarder
{
	GENERATED_BODY()

	/** The soles of their feet at the start (world cm). */
	UPROPERTY()
	FVector_NetQuantize From = FVector::ZeroVector;

	/** The way they looked then (degrees). */
	UPROPERTY()
	float FromYaw = 0.f;

	/** How fast they were going, and up or down (cm/s): a run or a jump goes on from there. */
	UPROPERTY()
	FVector_NetQuantize Speed = FVector::ZeroVector;

	/**
	 * INDEX_NONE until they are sent aboard. Even seats are along the left wall; the first are the farthest in. From
	 * SeatCount on there is none left for them: once inside they are not seen.
	 */
	UPROPERTY()
	int8 Seat = INDEX_NONE;

	/** Milliseconds after the call at which their foot is on the ramp's foot; below 0 for one who came late and sits there already. */
	UPROPERTY()
	int16 RampAt = 0;

	/** When they set off, in steps of SetsOffStep; RoundsIn for who runs already and turns into the way without a stop. */
	UPROPERTY()
	uint8 SetsOff = 0;

	/** Which of the plan's ways to come to a stand first, for who was running. */
	UPROPERTY()
	uint8 Stop = 0;

	/** How far their way bows to one side, in steps of BowStep. */
	UPROPERTY()
	int8 Bow = 0;

	static constexpr uint8 RoundsIn = 255;
	static constexpr double SetsOffStep = 0.02;
	static constexpr double BowStep = 3.0;

	bool IsSet() const { return Seat != INDEX_NONE; }
	bool IsLate() const { return RampAt < 0; }
	/** Seconds after the call at which their foot is on the ramp's foot. */
	double GetRampSeconds() const { return RampAt * 0.001; }
};

/** The aircraft at one moment of the opening. */
struct FIronveilAirPose
{
	/** Its middle (the drop plane's own origin) and its attitude, in the world. */
	FTransform Place;
	/** 0 folded away, 1 down. */
	float Gear = 1.f;
	float Flaps = 0.f;
	/** The ramp's fall below level (degrees); above it, below 0, it closes the hold. */
	float Ramp = 0.f;
	/** Power, 0 idling to 1. */
	float Throttle = 0.f;
	/** Over the ground (cm/s): what the wheels turn by. */
	float Speed = 0.f;
	/** How far the wheels have rolled (cm), for turning them. */
	double Rolled = 0.0;
	/** Its wheels stand on the ground. */
	bool bOnGround = true;
};

/** One boarding player at one moment. */
struct FIronveilBoarderPose
{
	/** The soles of the feet (in the seat: under it), and the way the body faces, in the world. */
	FVector Feet = FVector::ZeroVector;
	FQuat Facing = FQuat::Identity;
	FVector Velocity = FVector::ZeroVector;
	/** The way up from what they stand on: the paving, the ramp, the hold's floor. */
	FVector FloorUp = FVector::UpVector;
	/** 0 on the way there; from 0 to 1 while they sit down; 1 seated. */
	float Sitting = 0.f;
	/** Seconds until they begin to sit down; below 0 since then. */
	float SitsIn = 0.f;
	/** How far along the aircraft they are, from its middle to its nose (cm): on the way there below 0. */
	double Along = 0.0;
	/** How much of the run to the ramp is behind them, 0 to 1. */
	float RunDone = 0.f;
	/** The end of a jump they were in as it began: no foot on the ground yet. */
	bool bInAir = false;
	/** On the aircraft: carried by it. */
	bool bAboard = false;
	/** Inside, and without a seat: not to be drawn. */
	bool bUnseen = false;
};

/** Where everything of the opening is, at any time of its clock. */
namespace IronveilDeparture
{
	/** Seats, half along each wall. */
	inline constexpr int32 SeatCount = 22;

	/** In the bunker's space: where the aircraft's middle is in the hall, and where it stops before the players. */
	inline constexpr double HallX = -1700.0;
	inline constexpr double StandX = 4000.0;
	/** How high its middle stands over the ground on its wheels. */
	inline constexpr double StandsAt = 236.0;
	/** The paving: level so far out, then the strip, with a soft bend at first, and to here. */
	inline constexpr double ApronEnd = 7500.0;
	inline constexpr double StripBend = 4000.0;
	inline constexpr double StripEnd = 37000.0;

	/** Where the players wait: the paved box beside the apron, and a round in the middle of it for where they first stand. */
	inline const FBox2D WaitingBox(FVector2D(1700.0, 2200.0), FVector2D(4340.0, 5020.0));
	inline const FVector2D Waiting(3500.0, 3600.0);
	inline constexpr double WaitingRadius = 1000.0;

	/** The hold's floor in the aircraft's own space, the ramp's hinge, its length and how wide the way in is. */
	inline constexpr double FloorHeight = -142.0;
	inline constexpr double RampHinge = -380.0;
	inline constexpr double RampLength = 440.0;
	/** Shut, it lies along the belly; on the ground its lip touches the paving; in the air it is let down for the jump. */
	inline constexpr double RampShutAngle = -17.0;
	inline constexpr double RampGroundAngle = 12.3;
	inline constexpr double RampJumpAngle = 9.0;
	/** Where its lip then lies on the paving, in the aircraft's own space. */
	IRONVEIL_API double GetRampFoot();

	/** How far along the standing transport somebody at a place in its own space is: who runs past beside it is on the paving, and counts as still behind its ramp. */
	IRONVEIL_API double GetAlong(const FVector2D& Place);

	/** The aircraft at any time until Ends. */
	IRONVEIL_API FIronveilAirPose AircraftAt(const FIronveilDeparture& Departure, double Seconds);

	/** As it stands before the players, where everybody boards it. */
	IRONVEIL_API FTransform AircraftOnStand(const FIronveilDepartureSite& Site);

	/** A seat's place in the aircraft's own space: the floor under its front edge, and the way whoever sits there looks. */
	IRONVEIL_API FTransform SeatInAircraft(int32 Seat);

	/** The I-th of Count places to stand and wait, spread over the round, facing the gate. */
	IRONVEIL_API FTransform WaitingPlace(const FIronveilDepartureSite& Site, int32 Index, int32 Count);
}
