#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilBodyLayer.h"

struct FIronveilBoarder;
struct FIronveilDeparture;

/**
 * What whoever sits in the transport does besides the clip of sitting down and sitting there (IronveilSitting), for
 * FIronveilBodyLayer to put on it: the weight that comes down on to the seat; the hips, the chest and the head giving
 * way to the aircraft one after the other, each later and softer; the lap belt done up; a nod to the neighbour, a look out
 * of the ramp while it closes, the harness pulled tight. When each does what follows from the departure's clock and the
 * seats alone.
 */
class FIronveilSeated
{
public:
	/** The seat beside this one with whose owner a nod is exchanged, or INDEX_NONE. */
	static int32 GetNeighbour(int32 OfSeat);

	/** How far the lap belt of a seat is across, 0 to 1, so long after whoever has it began to sit down (seconds): it comes with their hands (AIronveilDropPlane draws it). */
	static float GetBelt(int32 OfSeat, double Since);

	bool IsPlanned() const { return Seat != INDEX_NONE; }
	/** Once they sit down. Neighbour: who has that seat, or null. */
	void Plan(const FIronveilDeparture& Departure, const FIronveilBoarder& Boarder, const FIronveilBoarder* Neighbour);

	/** At this moment of the departure's clock: from the last on, the body goes on giving way. */
	FIronveilBodyTouch Update(const FIronveilDeparture& Departure, double Seconds);

private:
	/** Something that is pulled along, swings past and comes to rest. */
	struct FSpring
	{
		FVector Value = FVector::ZeroVector;
		FVector Rate = FVector::ZeroVector;

		void Follow(const FVector& Target, float DeltaSeconds, float Hertz, float Damping);
	};

	/** How a body is thrown by its seat's own movement: X forward, Y to the right, Z down on to the seat, as shares of its weight. */
	FVector GetThrow(const FIronveilDeparture& Departure, double Seconds) const;
	void GiveWay(const FIronveilDeparture& Departure, double Seconds);

	void KeepHands(FIronveilBodyTouch& Touch, double Since) const;
	void Buckle(FIronveilBodyTouch& Touch, double Since) const;
	void Greet(FIronveilBodyTouch& Touch, double Seconds) const;
	void LookOut(FIronveilBodyTouch& Touch, double Seconds) const;
	void PullStraps(FIronveilBodyTouch& Touch, double Seconds) const;

	int32 Seat = INDEX_NONE;
	/** Which way of sitting it is (IronveilSitting::GetWay), and the side the aircraft's tail is to: 1 the right, -1 the left. */
	int32 Way = 0;
	double Tail = 1.0;

	double SitsAt = 0.0;
	/** When each of these begins (seconds); far off if it is not done at all. */
	double GreetsAt = 0.0;
	double LooksOutAt = 0.0;
	double LooksBackAt = 0.0;
	double PullsAt = 0.0;
	double ToNeighbour = 1.0;

	/** How heavily they sit down and how far they give way, how quick they are to, and anything else of their own, 0 to 1. */
	float Weight = 1.f;
	float Quick = 1.f;
	float Own = 0.f;

	/** How far each has given way, in the terms of GetThrow: the hips to that, the chest to the hips, the head to the chest. */
	FSpring Hips;
	FSpring Chest;
	FSpring Head;
	double LastSeconds = 0.0;
	bool bSettled = false;
};
