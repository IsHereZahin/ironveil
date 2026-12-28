#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDropStage.h"
#include "IronveilDropPoses.generated.h"

class UAnimInstance;
class UAnimMontage;

/** The clips of walking along the transport's hold and taking a seat in it: IronveilBoardAnimations makes them, FIronveilDropPoses shows them. */
namespace IronveilSitting
{
	/** The walk: one cycle of steps, over and over, the left foot coming down as it begins, and the ground it covers (cm). */
	inline const FName WalkMontage = TEXT("AM_Board_Walk");
	inline constexpr float WalkSeconds = 0.8f;
	inline constexpr float WalkStride = 160.f;
	/** It takes over from the run within this long. */
	inline constexpr float WalkBlendSeconds = 0.25f;
	/** The foot toward the nose comes down for the last time in it this far before the seat's middle, along the hold (cm). */
	inline constexpr float LastStrideFrom = 122.f;

	/** The clips of sitting down begin this long before the body starts to (FIronveilBoarderPose::SitsIn): as it slows down for its last two steps. */
	inline constexpr float Lead = 0.7f + 16.f / 30.f;
	/** The walk is let go for them over this long. */
	inline constexpr float BlendSeconds = 0.15f;
	/** From here to a clip's end it sits, over and over. */
	inline constexpr float LoopFrom = 2.6f + 16.f / 30.f;
	/** The ways to sit, each made for both walls: one hand round the harness' strap, both on the thighs, bent forward with the hands together, one hand round the seat's frame. */
	inline constexpr int32 AtTheStrap = 0;
	inline constexpr int32 HandsOnThighs = 1;
	inline constexpr int32 BentForward = 2;
	inline constexpr int32 HoldingOn = 3;
	inline constexpr int32 Ways = 4;

	/**
	 * A hand round a shoulder strap of the pack (Tools/BuildPack.py), where its webbing is bare under the pad: the wrist, and
	 * the ways the elbow goes from the shoulder and the fingers and the thumb point; how far the fingers close. On the chest of
	 * the body at rest, for the left hand: X out, Y ahead, Z up. The clips have it there, and FIronveilSeated puts it there.
	 */
	inline const FVector StrapWrist(16.8, 11.0, 123.8);
	inline const FVector StrapElbow(5.0, -22.0, -40.0);
	inline const FVector StrapFingers(-0.70, 0.62, 0.30);
	inline const FVector StrapThumb(-0.05, -0.30, 0.95);
	inline constexpr float StrapGrip = 0.85f;

	/** Whose way it is: another than the neighbours' on both sides and the one across the hold. */
	IRONVEIL_API int32 GetWay(int32 Seat);
	IRONVEIL_API FName GetMontage(bool bLeftWall, int32 Way);
}

/** How a body moves on its way aboard or in the air, for its poses. */
struct FIronveilDropMotion
{
	FVector Velocity = FVector::ZeroVector;
	/** Leaning over to its right (degrees): into a turn under the canopy. */
	float Bank = 0.f;
	/** In free fall (FIronveilFalling): falling back against its own way, and head down. */
	bool bFlaring = false;
	bool bDiving = false;
	/** On the ground (FIronveilTouchdown): it goes over in a roll. */
	bool bRolls = false;
	/** Anything of the body's own, so that no two flutter in step or leave alike. */
	uint32 Seed = 0;
	/** On the way aboard: the seat (INDEX_NONE until it is known), how far along the transport they are (IronveilDeparture::GetAlong), and the seconds until they sit down; below 0 since then. */
	int32 Seat = INDEX_NONE;
	double Along = 0.0;
	float SitsIn = 0.f;
	float DeltaSeconds = 0.f;
};

/**
 * Which of the drop's moves (IronveilDropAnimations) a body shows, on every machine that draws it, from nothing but its
 * stage and how it moves: along the transport's hold, down on to its seat in one of four ways and sitting there, off the
 * plane's ramp in one of three, flat, head down or leaning back in the air, hanging, turning, braking or hurrying down
 * under the canopy, a roll on a hard landing at a run. What it does besides, and every other landing, is put on the pose
 * (FIronveilBodyLayer).
 */
USTRUCT()
struct FIronveilDropPoses
{
	GENERATED_BODY()

	void Update(UAnimInstance& Body, EIronveilDropStage Stage, const FIronveilDropMotion& Motion);
	/** All of the moves, before the first is needed. They are the opening's (FIronveilMatchAssets), and kept only until the last is over. */
	void Load();

private:
	FName GetFalling(const FIronveilDropMotion& Motion) const;
	FName GetHanging(const FIronveilDropMotion& Motion, double Now) const;
	/** Along the hold, its steps in time with the ground gone. */
	void Walk(UAnimInstance& Body, const FIronveilDropMotion& Motion);
	/** Round, down and sitting, in time with the clock that moves the body. */
	void TakeSeat(UAnimInstance& Body, const FIronveilDropMotion& Motion);
	/** Whether it has just begun. */
	bool Show(UAnimInstance& Body, FName Name);
	void Stop(UAnimInstance& Body, float BlendOut);
	/** On the ground for good: the last one is let go, and all of them forgotten. */
	void Finish(UAnimInstance& Body, float BlendOut);

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UAnimMontage>> Moves;

	/** The one that plays, or None. */
	FName Showing;
	EIronveilDropStage LastStage = EIronveilDropStage::None;
	/** Since the canopy opened: its jerk is played out before the hands pull the brakes. */
	double OpenedAt = 0.0;
	/** Until when the body is still tumbling off the ramp. */
	double LeavingUntil = 0.0;
};
