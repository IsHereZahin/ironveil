#pragma once

#include "CoreMinimal.h"

struct FIronveilHitStyle;

/**
 * Where a body's head is for the shots at it: it follows which clip the body's graph (ABP_IronveilBody) is in and how far,
 * and reads the place from what was measured of that clip (UIronveilHitPlaces), eased from one to the next in the graph's
 * own time. It goes only by what every machine knows of the character, and draws and poses nothing, so the server has the
 * head where the shooter saw it; the rewind for late shots (ULagCompensationComponent) then goes back over the same places.
 *
 * One thing it cannot follow: which foot is down. That runs free on every machine (UIronveilAnimInstance::RunPhase) and
 * stands still for a body out of the picture, so a run is the middle of its stride.
 */
struct FIronveilHitPose
{
	struct FInput
	{
		/** Over the ground (cm/s), and which way: to the right of where the body faces (degrees). */
		float Speed = 0.f;
		float Direction = 0.f;
		/** Going up (cm/s). */
		float Up = 0.f;
		/** How far the raised weapon looks up (degrees). */
		float Pitch = 0.f;
		/** FIronveilBodyFacing's: whether the weapon is up or carried, and how the run goes. */
		bool bFacesView = false;
		bool bRunsFree = false;
		bool bLetsGo = false;
		float CarriedSpeed = 0.f;
		float Push = 0.f;
		/** On bent knees by the player's own wish, not tucked for a wall. */
		bool bCrouched = false;
		bool bLies = false;
		/** Something to shoot at: he crawls with the weapon up. */
		bool bFights = false;
		bool bFalls = false;
		/** Over a wall, and how far in that clip (seconds). */
		bool bGoesOver = false;
		float VaultTime = 0.f;
	};

	/** Style: the weapon in hand's. */
	void Update(const FIronveilHitStyle& Style, const FInput& Input, float DeltaSeconds);

	bool IsPlaced() const { return bPlaced; }

	/** The middle of the skull, as UIronveilHitPlaces counts places. */
	const FVector3f& GetSkull() const { return Skull; }

	/** The trunk's ends on the way down to the ground, up from it and over a wall. False where it is upright or lies. */
	bool GetTrunk(FVector& OutNeck, FVector& OutHips) const;

	/** Lying behind a weapon the trunk is askew: how far to the right the hips lie (cm). */
	float GetHipsAside() const { return Clip == EClip::Lie ? Hips.Y : 0.f; }

	float GetVaultTime() const { return VaultTime; }

	/** The clip it is in, for the log. */
	const TCHAR* GetClipName() const;

private:
	enum class EClip : uint8
	{
		/** The legs under a raised weapon. */
		Fight,
		Run,
		Ready,
		Settle,
		Crouch,
		Lie,
		CrawlLow,
		LieDown,
		GetUp,
		Air,
		Vault,
		Count,
	};

	/** Each as the function of the same name in UIronveilAnimInstance. */
	void UpdateStance(const FInput& Input, float DeltaSeconds);
	void UpdateAir(const FInput& Input, float DeltaSeconds);
	void UpdateRun(const FInput& Input, float DeltaSeconds);

	EClip FindClip(const FInput& Input) const;
	FVector3f FindSkull(const FIronveilHitStyle& Style, const FInput& Input) const;
	/** In how long the graph eases into the clip it is in now (seconds). */
	float GetEase(EClip From) const;

	bool IsInAir() const { return Clip == EClip::Air || Clip == EClip::Vault; }

	EClip Clip = EClip::Ready;
	bool bPlaced = false;
	bool bHeldUp = false;
	FName StyleName;

	/** Lying, or on the way to it or up from it, and for how long that has gone on (seconds). */
	bool bDown = false;
	bool bGoesDown = false;
	bool bGetsUp = false;
	float StanceTime = 0.f;
	bool bCrawlsLow = false;

	bool bInAir = false;
	bool bWasOver = false;
	bool bLanded = false;
	bool bJumped = false;
	bool bLeaps = false;
	float AirTime = 1.f;
	/** Past the end of that clip, in the fall's. */
	bool bFallsOn = false;
	float FallTime = 0.f;
	float DownSpeed = 0.f;
	float VaultTime = 0.f;

	bool bSettles = false;
	float SettleTime = 0.f;
	float RunSpeed = 0.f;
	float Knees = 0.f;
	float LandedFor = 0.f;
	float LandedKnees = 0.f;

	FVector3f Skull = FVector3f::ZeroVector;
	FVector3f Neck = FVector3f::ZeroVector;
	FVector3f Hips = FVector3f::ZeroVector;
	/** What is left of the clip before: how far from this one's place, and for how long still. */
	FVector3f EasedFrom = FVector3f::ZeroVector;
	float EaseSeconds = 0.f;
	float EaseLeft = 0.f;
};
