#pragma once

#include "CoreMinimal.h"

/**
 * Which way a character's body faces, apart from where its player looks. Free on its feet, the body turns to where its
 * player steers and throws itself that way, whatever the camera does, and stays facing that way when it stops; to fight
 * (aiming, just after a shot, throwing) or in any stance that follows the view, it turns to the view at once.
 *
 * Nothing in the movement reads it: the capsule keeps facing the view, so input, prediction and corrections are the
 * same as without it. Every machine works it out from what it already knows of the character (steering, velocity, aim,
 * shots), so it needs no message of its own; the server does too, for the head hitbox.
 */
struct FIronveilBodyFacing
{
	struct FInput
	{
		/** Where the capsule faces: the player's view (degrees). */
		float ViewYaw = 0.f;
		FVector Velocity = FVector::ZeroVector;
		/**
		 * The way the player steers, zero with the stick let go. The body turns on it a few frames before the velocity
		 * has come round. Another machine's player, whose stick is not known here, steers the way it goes.
		 */
		FVector Steering = FVector::ZeroVector;
		/** The speeds the lean grows over: none standing, RunLean at RunSpeed, SprintLean at SprintSpeed. */
		float RunSpeed = 1.f;
		float SprintSpeed = 1.f;
		/** Fighting, or in a stance that follows the view. */
		bool bFaceView = false;
		/** Only because it lies down, with nothing to shoot at: it comes round to the view on its way to the ground instead of at once. */
		bool bLiesAtEase = false;
		/** On bent knees, whose steps are made upright: their trunk has its own lean, and more would put the front foot in the ground. */
		bool bCrouched = false;
		bool bInAir = false;
		/** On the way down from the plane, which has poses of its own: the body leans into nothing. */
		bool bDropping = false;
		/** Going over a wall, straight across it whatever the view and the stick do, in a pose with its own lean. */
		bool bGoingOver = false;
		float OverYaw = 0.f;
		/** Led along a way of its own (aboard the transport): it faces this (degrees) and runs or stands as it goes. */
		TOptional<float> LedYaw;
	};

	void Update(const FInput& Input, float DeltaSeconds);

	/** Where the body faces in the world (degrees). */
	float GetYaw() const { return Yaw; }
	/** How it stands in the world, over its feet: its facing, leaning into the run and into every change of it. */
	FRotator GetRotation() const { return FRotator(-Lean, Yaw, Bank); }
	/** Running where it faces rather than fighting: the weapon is carried, not held up to aim. */
	bool IsRunningFree() const { return bRunningFree; }
	bool IsFacingView() const { return bFacingView; }
	/** Neither held to a way nor going on by itself: it slows down or stands. */
	bool IsLettingGo() const { return bLettingGo; }
	/** The speed the body still has in it, a moment behind the velocity (cm/s). */
	float GetCarriedSpeed() const { return static_cast<float>(Carried.Size()); }
	/** How hard the run is being changed, 0 to 1: a start or a turn, not a steady run. */
	float GetPush() const { return Push; }
	/** Just down from the air and run another way than it came, it comes round on its feet: how far still (degrees, to its right), and in how long (seconds). 0 else. */
	float GetTurnLeft() const { return TurnLeft; }
	float GetTurnsIn() const { return TurnsIn; }

	/** How far a run at Speed leans forward (degrees). The run's own clips are made to stand level under it. */
	static IRONVEIL_API float LeanAt(float Speed, float RunSpeed, float SprintSpeed);

private:
	/** Toward the way it runs. */
	void TurnToRun(float Way, float DeltaSeconds);
	/** Toward the view, at once to fight. */
	void TurnToView(const FInput& Input, float DeltaSeconds);

	float Yaw = 0.f;
	/** Forward, and to the right (degrees). */
	float Lean = 0.f;
	float Bank = 0.f;
	/** The same lean over the ground, whichever way the body has turned under it. */
	FVector2D LeanOverGround = FVector2D::ZeroVector;
	/** The velocity, followed a moment late: what the body's weight still does. */
	FVector2D Carried = FVector2D::ZeroVector;
	float Push = 0.f;
	float LastSpeed = 0.f;
	/** How long it has been too slow to run. */
	float SlowFor = 0.f;
	/** Since it was last on its way down from the plane (seconds). */
	float DownFor = 1000.f;
	float TurnLeft = 0.f;
	float TurnsIn = 0.f;
	float TurnSeconds = 0.f;
	/** Going down on the ground: how fast it comes round to the view (degrees a second), and 0 once it has. */
	float LyingTurnRate = 0.f;
	bool bWasAtEase = false;
	/** Led along a way: how far it still faces off it, from where it faced when that began (degrees). */
	float LedOff = 0.f;
	bool bLed = false;
	bool bRunningFree = false;
	bool bFacingView = false;
	bool bLettingGo = true;
	bool bPlaced = false;
};
