#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilBodyLayer.h"

/**
 * How a body lies on the air, besides the clip it shows (FIronveilDropPoses): which way it faces, how it leans into where it
 * is steered, its arms and legs trimmed for that, and all of them shaken by the wind, each in its own time. Nothing here
 * moves the player: the way they go answers the stick at once, and the body leans into it before it has come round.
 */
class FIronveilFalling
{
public:
	struct FInput
	{
		FVector Velocity = FVector::ZeroVector;
		/** The stick in the world, its rim at 1. Not known of another machine's player: how they move tells it. */
		TOptional<FVector2D> Stick;
		/** Whether they hold the button to dive. Not known of another machine's player either. */
		TOptional<bool> bDives;
		/** Where the player looks (degrees). */
		float ViewYaw = 0.f;
	};

	/** Off the plane, or first seen in the air. Own: anything of this body's own, for no two to fall alike. */
	void Begin(float FacingYaw, uint32 Own);
	/** Every frame of the fall. */
	void Fall(const FInput& Input, float DeltaSeconds);
	/** Every frame under the canopy: it faces where that flies, and comes round to it from where the fall left it. */
	void Fly(float FlightYaw, float DeltaSeconds);

	/** Where it faces in the world (degrees). */
	float GetYaw() const { return Yaw; }
	/** Over that: nose up, right side down (degrees). */
	FRotator GetLean() const;
	/** Falling back against its view, chest up, rather than turned round to face the camera. */
	bool IsFlaring() const { return bFlaring; }
	/** Head down: from the press of the button on, not only once it has gathered the speed. */
	bool IsDiving() const { return bDiving; }
	/** The wind still has the limbs: in the fall, and for the moment the canopy takes to stop it. */
	bool IsBlown() const { return Wind > 0.f; }

	FIronveilBodyTouch GetTouch() const;

private:
	/** A value that sets off softly after another and comes to rest on it without passing it. */
	struct FTrim
	{
		float Value = 0.f;
		float Rate = 0.f;

		void Follow(float Target, float Seconds, float DeltaSeconds);
	};

	/** How one part is blown about, -1 to 1: two shakes and a slow drift, none in time with another's. */
	struct FGust
	{
		FVector2f ShakeHertz = FVector2f::ZeroVector;
		float DriftHertz = 0.f;
		FVector3f Phase = FVector3f::ZeroVector;
	};
	enum class EPart : uint8
	{
		LeftArm,
		RightArm,
		LeftLeg,
		RightLeg,
		Trunk,
		Count
	};
	/** The first of a part's two numbers, or the second. */
	float GetShake(EPart Part, int32 Number) const;
	float GetDrift(EPart Part, int32 Number) const;

	FIronveilBodyTouch::FLimb GetArm(bool bLeft, float Settled) const;
	FIronveilBodyTouch::FLimb GetLeg(bool bLeft, float Settled) const;

	FGust Gusts[static_cast<int32>(EPart::Count)];
	/** Which arm is held higher and by how much, and which knee is bent more: -1 to 1, the left one's side above 0. */
	float HighArm = 0.f;
	float BentKnee = 0.f;

	/** Seconds in this fall, and as the wind goes: longer the faster it is. How much of it there is, 0 to 1. */
	float Age = 0.f;
	double Blown = 0.0;
	float Wind = 1.f;

	float Yaw = 0.f;
	/** How fast what it still has to turn grows (degrees a second). */
	float LeftRate = 0.f;
	/** Where the canopy flew a frame ago, once there is one. */
	TOptional<float> LastFlightYaw;
	bool bFlaring = false;
	bool bDiving = false;
	/** Leaning into a turn, right side down (degrees). */
	FTrim Bank;
	/** 0 to 1: gliding the way it faces, leaning back against its view, head down. */
	FTrim Tracks;
	FTrim LeansBack;
	FTrim Dives;
};
