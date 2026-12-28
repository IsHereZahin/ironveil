#pragma once

#include "CoreMinimal.h"

class UWorld;
struct FCollisionQueryParams;

/**
 * The picture after the player's own death: from where the camera was, back and up over the body until all of it is seen, and
 * then round it as the player looks round.
 *
 * It looks down on the ground the body lies on, not on the level: where a hill climbs behind the camera it goes up over it. With
 * a wall, a trunk or a roof in the way it takes a steeper look, or one from beside, rather than come near. Chosen for where the
 * body will lie while it still falls, so the camera moves once; only its place gives way at once to what stands before it.
 */
class IRONVEIL_API FIronveilDeathView
{
public:
	/** Where the body lies, or will, and which way is up from the ground under it. */
	struct FLying
	{
		FVector Hips = FVector::ZeroVector;
		FVector Head = FVector::ZeroVector;
		FVector Feet = FVector::ZeroVector;
		FVector Up = FVector::UpVector;
	};

	struct FStart
	{
		/** The last picture of the living. */
		FVector Eye = FVector::ZeroVector;
		FRotator Look = FRotator::ZeroRotator;
		/** What the camera turned about, and the speed it went along at. */
		FVector Pivot = FVector::ZeroVector;
		FVector Going = FVector::ZeroVector;
		/** Set for a body that falls on through the air: where its hips are. The camera then falls with it, and first waits so long as it is (seconds). */
		TOptional<FVector> FallingHips;
		float Waits = 0.f;
	};
	void Begin(const FStart& Start);
	bool HasBegun() const { return bBegun; }

	/** One picture on. Hips: where they are now. Aim: the way the player looks; the picture turns with it, but never up from the body. */
	void Update(const UWorld& World, const FCollisionQueryParams& Params, const FVector& Hips, const FLying& Lying, const FRotator& Aim, float DeltaSeconds);

	const FVector& GetEye() const { return Eye; }
	const FRotator& GetLook() const { return Look; }

private:
	/** A way to look at the body: turned so far from the player's own, and so much steeper than it has to be (degrees). */
	struct FWay
	{
		double Turn = 0.0;
		double Steeper = 0.0;
	};

	static FVector OverHips(const FVector& Hips);
	/** The look along Way, Yaw being the player's own. */
	static FRotator LookAlong(const FWay& Way, const FRotator& Aim, const FVector& Up);
	/** What is wrong with it, 0 with nothing: turned far, near, the head or the feet hidden, something on the way there from the picture now. */
	double Weigh(const UWorld& World, const FCollisionQueryParams& Params, const FVector& Pivot, const FLying& Lying, const FRotator& Aim, const FWay& Way) const;
	/** Whether the others had to be weighed as well. */
	bool Choose(const UWorld& World, const FCollisionQueryParams& Params, const FLying& Lying, const FRotator& Aim);
	/** Where the search for room can set out: At, or just over it if that is too near to something. */
	static FVector FindClear(const UWorld& World, const FCollisionQueryParams& Params, const FVector& At, const FVector& Else);

	/** Where the look will be in a moment if it goes on turning round as it did since YawBefore. */
	FRotator GetSoon(double YawBefore, float DeltaSeconds) const;
	/** Lets the camera as far out toward Wished as there is room, in before what will be in the way of Soon. */
	void KeepRoom(const UWorld& World, const FCollisionQueryParams& Params, const FVector& Wished, const FVector& Soon, float DeltaSeconds);

	FStart From;
	/** The camera from the pivot, in its own picture. */
	FVector FromPivot = FVector::ZeroVector;
	bool bBegun = false;
	bool bFirst = true;
	/** Seconds since, less the wait. */
	float Age = 0.f;

	FWay Chosen;
	/** On its way to Chosen. */
	FWay Shown;
	FWay ShownSpeed;
	float ChooseIn = 0.f;

	FVector Clear = FVector::ZeroVector;
	/** How far out the camera is, whether something holds it in there; the room there will be, and how long it is kept to. */
	double Room = 0.0;
	double Coming = 0.0;
	bool bHeldIn = false;
	float StaysIn = 0.f;

	FVector Eye = FVector::ZeroVector;
	FRotator Look = FRotator::ZeroRotator;
};
