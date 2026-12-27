#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "IronveilDeparture.generated.h"

/**
 * The opening of a match that starts with a drop: everybody waits on the apron of a small airfield, the transport comes
 * out of the sky and lands for them, they run aboard and sit down, and it takes off for the land they jump over. Sent once
 * in the game state; every machine works out all of it from the server's clock (IronveilDeparture), so neither the
 * aircraft nor the boarding sends anything more. The times are in IronveilDeparture.
 */
USTRUCT()
struct IRONVEIL_API FIronveilDeparture
{
	GENERATED_BODY()

	/** The match is going to open this way: every machine brings the airfield in now. */
	UPROPERTY()
	bool bPlanned = false;

	/** Server time in seconds at which the players stand on the apron; 0 until they do. Below 0 when a test puts the clock ahead. */
	UPROPERTY()
	double StartTime = 0.0;

	bool IsSet() const { return StartTime != 0.0; }
	/** Seconds since the players stood there; below 0 before. */
	double GetSeconds(double ServerTime) const { return ServerTime - StartTime; }
};

/** One player's way aboard: where they stood when boarding began, and the seat they take. Sent once a player. */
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

	/** Seconds after boarding begins at which their foot is on the ramp's foot; below 0 for one who came late and sits there already. */
	UPROPERTY()
	float RampAt = 0.f;

	bool IsSet() const { return Seat != INDEX_NONE; }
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
	/** Its wheels stand on the runway. */
	bool bOnGround = true;
};

/** One boarding player at one moment. */
struct FIronveilBoarderPose
{
	/** The soles of the feet (in the seat: under it), and the way the body faces, in the world. */
	FVector Feet = FVector::ZeroVector;
	FQuat Facing = FQuat::Identity;
	FVector Velocity = FVector::ZeroVector;
	/** The way up from what they stand on: the tarmac, the ramp, the hold's floor. */
	FVector FloorUp = FVector::UpVector;
	/** 0 on the way there; from 0 to 1 while they sit down; 1 seated. */
	float Sitting = 0.f;
	/** Seconds until they begin to sit down; below 0 since then. */
	float SitsIn = 0.f;
	/** How much of the run to the ramp is behind them, 0 to 1. */
	float RunDone = 0.f;
	/** The end of a jump they were in as it began: no foot on the ground yet. */
	bool bInAir = false;
	/** On the aircraft: carried by it. */
	bool bAboard = false;
	/** Inside, and without a seat: not to be drawn. */
	bool bUnseen = false;
};

/** When everything happens (seconds after FIronveilDeparture::StartTime), and where everything is. */
namespace IronveilDeparture
{
	/** The transport's main wheels touch the runway; it has stopped on its stand; its ramp is down. */
	inline constexpr double TouchesDown = 22.0;
	inline constexpr double RampDown = 49.7;
	/** Everybody sets off for the ramp. The countdown the players see ends BoardingSeconds later. */
	inline constexpr double BoardingFrom = 50.0;
	inline constexpr double BoardingSeconds = 5.0;
	/** The ramp starts to close behind the last of them, and is shut. */
	inline constexpr double RampCloses = BoardingFrom + 8.3;
	inline constexpr double RampShut = BoardingFrom + 10.6;
	/** Unseen, the shut aircraft goes to the runway's end; the brakes are let go. */
	inline constexpr double RunBegins = BoardingFrom + 11.9;
	/** The view leaves the hold for the runway's side, and later flies along. */
	inline constexpr double SeenFromRunway = BoardingFrom + 15.0;
	inline constexpr double LiftsOff = RunBegins + 10.8;
	inline constexpr double SeenFromAir = LiftsOff + 1.6;
	/** The cloud closes over the view; the flight over the land begins under it, and the airfield goes. */
	inline constexpr double CloudFrom = SeenFromAir + 3.4;
	inline constexpr double Ends = CloudFrom + 0.9;
	/** So long after Ends the cloud is still whole, and so long it then takes to be gone. */
	inline constexpr double CloudStays = 0.65;
	inline constexpr double CloudOpens = 1.7;

	/** Seats, half along each wall. */
	inline constexpr int32 SeatCount = 22;

	/** The airfield level's middle in the world (cm): beyond the land's own hills, never seen from it. */
	inline const FVector Origin(-260000.0, -310000.0, 0.0);
	/** Its flat ground's height, and how high the aircraft's middle stands over it on its wheels. */
	inline constexpr double GroundHeight = 1500.0;
	inline constexpr double StandsAt = 236.0;
	/** The runway runs east and west (the world's Y) here, in the airfield's own space, this far to each side of its middle. */
	inline constexpr double RunwayX = 9200.0;
	inline constexpr double RunwayHalfLength = 45000.0;
	inline constexpr double RunwayHalfWidth = 1500.0;
	/** Where the transport stops, in the airfield's own space, and the way its nose then points. */
	inline const FVector2D Stand(2500.0, 0.0);
	inline constexpr double StandYaw = 40.0;
	/** Where the players wait: a round of flat ground behind its ramp, nothing on it. */
	inline const FVector2D Waiting(-120.0, -2180.0);
	inline constexpr double WaitingRadius = 1150.0;

	/** The hold's floor in the aircraft's own space, the ramp's hinge, its length and how wide the way in is. */
	inline constexpr double FloorHeight = -142.0;
	inline constexpr double RampHinge = -380.0;
	inline constexpr double RampLength = 440.0;
	/** Shut, it lies along the belly; on the ground its lip touches the tarmac; in the air it is let down for the jump. */
	inline constexpr double RampShutAngle = -17.0;
	inline constexpr double RampGroundAngle = 12.3;
	inline constexpr double RampJumpAngle = 9.0;

	/** The aircraft at any time from the players' first sight of it until Ends. */
	IRONVEIL_API FIronveilAirPose AircraftAt(double Seconds);

	/** A seat's place in the aircraft's own space: the floor under its front edge, and the way whoever sits there looks. */
	IRONVEIL_API FTransform SeatInAircraft(int32 Seat);

	/** Where someone on their way aboard is, at any time from BoardingFrom until Ends. */
	IRONVEIL_API FIronveilBoarderPose BoarderAt(const FIronveilBoarder& Boarder, double Seconds);

	/** How whoever sits there leans over their feet: toward the tail as the aircraft pulls away, and shaken with it. */
	IRONVEIL_API FRotator SwayInSeat(int32 Seat, double Seconds);

	/** Seats and turns on the ramp for all who board: nearest first, each as far in as they can be before the ramp shuts, left and right in turn. */
	IRONVEIL_API void PlanBoarding(TArrayView<FIronveilBoarder> Boarders);

	/** The I-th of Count places to stand and wait, spread over the round, facing where the transport comes from. */
	IRONVEIL_API FTransform WaitingPlace(int32 Index, int32 Count);

	/** The airfield's own space to the world. */
	inline FVector ToWorld(const FVector2D& Local, double Height = 0.0) { return Origin + FVector(Local, GroundHeight + Height); }
}
