#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilBodyLayer.h"

/**
 * A body coming down on the ground out of its canopy: the legs reach for it and the hands pull the canopy up short, the
 * knees take the fall down to a deep crouch with one hand on the ground, and up again. Or into a run: only the knees give, or
 * it goes over in a roll (FIronveilDropPoses); run another way than it came, one foot pushes off where it came down and the
 * other opens to the new way, while the body comes round over them (FIronveilBodyFacing). It is a look over a body that already runs, aims and fires: whatever its
 * player does with it lets go of all this at once.
 */
class FIronveilTouchdown
{
public:
	/** What the player does with the body. */
	struct FDoing
	{
		bool bMoves = false;
		/** Turned to the view with the weapon up, or in any stance or move but standing. */
		bool bFights = false;
		/** It comes round to the way it runs: so far still (degrees, to its right), for so long (seconds; 0 else). */
		float TurnLeft = 0.f;
		float TurnsIn = 0.f;
	};

	/** Where the body stands on the ground, and which way it faces (degrees). */
	struct FPlace
	{
		FVector2D Feet = FVector2D::ZeroVector;
		float Yaw = 0.f;
	};

	/** A foot that comes down in the run, and in how long (seconds). */
	struct FStep
	{
		bool bLeft = false;
		float In = 0.f;
	};

	/**
	 * Every frame under the canopy: how far the feet are over the ground (cm), and how fast they come down (cm/s; no longer
	 * known once the ground has stopped the player). Own: anything of this body's own, for no two to land alike.
	 */
	void ComeDown(float Height, float InDownSpeed, uint32 InOwn, float DeltaSeconds);
	/** The feet are down. */
	void Land(bool bInRunsOn);
	/** Every frame since. Ground: the way up from it, in the body's space. */
	void Stand(const FDoing& Doing, const FPlace& InPlace, const FVector& InGround, float DeltaSeconds);

	/** 0 to 1: how far the body has straightened up to land. */
	float GetReach() const { return Reach; }
	/** It came down fast and at a run, and its player does not fight. */
	bool IsRolling() const { return bRolls; }
	bool RunsOn() const { return bRunsOn; }
	/** The feet are down, and for how long (seconds). */
	bool IsDown() const { return Age >= 0.f; }
	float GetAge() const { return Age; }
	/** How fast they came down (cm/s). */
	float GetDownSpeed() const { return DownSpeed; }

	FIronveilBodyTouch GetTouch() const;
	/** The step the run is to be in time with; unset when that is the run's own affair. */
	TOptional<FStep> GetStep() const;

private:
	/** How far down into the crouch it would be, so long after the feet: 0 to 1. */
	float GetDown(float Seconds) const;
	FIronveilBodyTouch GetReaching(float Share) const;
	void PullBrakes(FIronveilBodyTouch& Touch, float Share) const;
	void GiveWay(FIronveilBodyTouch& Touch) const;
	void PutHandDown(FIronveilBodyTouch& Touch) const;
	void PlaceFeet(FIronveilBodyTouch& Touch) const;
	void RunOff(FIronveilBodyTouch& Touch) const;
	void StepRound(FIronveilBodyTouch& Touch) const;
	bool IsLeftBehind() const { return Own.X < 0.5f; }

	/** 0 to 1 each: which foot is behind, how deep, how long, and how far out the hand goes. */
	FVector4f Own = FVector4f(0.f, 0.f, 0.f, 0.f);

	bool bComesDown = false;
	float DownSpeed = 0.f;
	float Reach = 0.f;
	/** Seconds since the feet are down; below 0 before. */
	float Age = -1.f;
	bool bRunsOn = false;
	bool bRolls = false;
	/** How much lower the hips go (cm), how soon they are there, when they come up again and in how long (seconds). */
	float Depth = 0.f;
	float DownBy = 0.f;
	float UpFrom = 0.f;
	float UpWithin = 1.f;
	/** What is left of it: of the hands, the feet and the bent back, and of the bent knees. 1 until the player does something. */
	float Holds = 0.f;
	float Sinks = 0.f;
	/** The back is straight for the weapon. */
	float Bows = 0.f;
	FVector Ground = FVector::UpVector;

	/** Where it came down, and where it is now. */
	FPlace CameDown;
	FPlace Place;
	bool bJustDown = false;
	/** Round to the way it runs with a step: how much of that is shown, since when, how long it takes, and what is left of the turn. */
	bool bStepsRound = false;
	bool bOpensLeft = false;
	float Rounds = 0.f;
	float RoundFor = 0.f;
	float RoundSeconds = 1.f;
	float TurnLeft = 0.f;
	/** Where the body was as the inner foot came down on the new way, and what was left of the turn then; until then, where it is. */
	FPlace OpenedAt;
	float OpenedOff = 0.f;
};
