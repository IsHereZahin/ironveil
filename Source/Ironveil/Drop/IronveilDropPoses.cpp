#include "Drop/IronveilDropPoses.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Drop/IronveilBoardingSteps.h"
#include "Engine/World.h"
#include "UObject/SoftObjectPath.h"

namespace
{
	const FName LeavePoses[] = { TEXT("AM_Drop_Leave"), TEXT("AM_Drop_LeaveBack"), TEXT("AM_Drop_LeaveHead") };
	const FName FlarePose = TEXT("AM_Drop_Flare");
	const FName TurnLeftPose = TEXT("AM_Drop_TurnLeft");
	const FName TurnRightPose = TEXT("AM_Drop_TurnRight");
	const FName FastPose = TEXT("AM_Drop_Fast");
	const FName FallPose = TEXT("AM_Drop_Fall");
	const FName DivePose = TEXT("AM_Drop_Dive");
	const FName HangPose = TEXT("AM_Drop_Hang");
	const FName BrakePose = TEXT("AM_Drop_Brake");
	const FName RollPose = TEXT("AM_Drop_Roll");

	/** Under the canopy, going on slower than this is braking (3 m/s at the hardest, 10 with nothing held). */
	constexpr float BrakeUnder = 550.f;
	constexpr float BrakeUntil = 750.f;
	/** Going down faster than this under it is hurrying (9 m/s with nothing held, 13 with the button). */
	constexpr float FastFrom = 1150.f;
	constexpr float FastUntil = 1020.f;
	/** Leaning over this far is a turn, until it is nearly upright again (degrees); the swing alone never reaches it. */
	constexpr float TurnFrom = 15.f;
	constexpr float TurnUntil = 9.f;
	constexpr double JerkSeconds = 1.1;
	/** Off the clock by more than this, a body on its way to its seat is put right: its feet would be seen to slide (seconds). */
	constexpr float OutOfTime = 0.02f;
	/** Seated, each breathes and looks about a little faster or slower than the others. */
	const FVector2f SitsAtRate(0.94f, 1.06f);
	/** Off the ramp and over once (IronveilDropAnimations). */
	constexpr double LeaveSeconds = 0.9;
	/** On the ground the moves of the air are let go within this long, and the roll for the weapon (it ends in the run by itself). */
	constexpr float LandBlend = 0.1f;
	constexpr float RollBlend = 0.12f;
}

int32 IronveilSitting::GetWay(int32 Seat)
{
	return (Seat / 2 + (Seat % 2 == 0 ? 0 : Ways / 2)) % Ways;
}

FName IronveilSitting::GetMontage(bool bLeftWall, int32 Way)
{
	static const FName Left[] = { TEXT("AM_Board_Sit_Left1"), TEXT("AM_Board_Sit_Left2"), TEXT("AM_Board_Sit_Left3"), TEXT("AM_Board_Sit_Left4") };
	static const FName Right[] = { TEXT("AM_Board_Sit_Right1"), TEXT("AM_Board_Sit_Right2"), TEXT("AM_Board_Sit_Right3"), TEXT("AM_Board_Sit_Right4") };
	static_assert(UE_ARRAY_COUNT(Left) == Ways && UE_ARRAY_COUNT(Right) == Ways);
	return (bLeftWall ? Left : Right)[Way];
}

FName FIronveilDropPoses::GetFalling(const FIronveilDropMotion& Motion) const
{
	return Motion.bDiving ? DivePose : Motion.bFlaring ? FlarePose : FallPose;
}

FName FIronveilDropPoses::GetHanging(const FIronveilDropMotion& Motion, double Now) const
{
	if (Now - OpenedAt < JerkSeconds)
	{
		return HangPose;
	}
	const FName TurnPose = Motion.Bank < 0.f ? TurnLeftPose : TurnRightPose;
	if (FMath::Abs(Motion.Bank) > (Showing == TurnPose ? TurnUntil : TurnFrom))
	{
		return TurnPose;
	}
	if (Motion.Velocity.Size2D() < (Showing == BrakePose ? BrakeUntil : BrakeUnder))
	{
		return BrakePose;
	}
	return -Motion.Velocity.Z > (Showing == FastPose ? FastUntil : FastFrom) ? FastPose : HangPose;
}

void FIronveilDropPoses::Update(UAnimInstance& Body, EIronveilDropStage Stage, const FIronveilDropMotion& Motion)
{
	const EIronveilDropStage Before = LastStage;
	LastStage = Stage;
	const UWorld* World = Body.GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	switch (Stage)
	{
	case EIronveilDropStage::FreeFall:
		LeavingUntil = Before == EIronveilDropStage::Aboard ? Now + LeaveSeconds : LeavingUntil;
		if (Now < LeavingUntil)
		{
			Show(Body, LeavePoses[Motion.Seed % UE_ARRAY_COUNT(LeavePoses)]);
		}
		else if (Show(Body, GetFalling(Motion)))
		{
			const UAnimMontage* Move = Moves.FindRef(Showing);
			Body.Montage_SetPosition(Move, FRandomStream(Motion.Seed).FRand() * Move->GetPlayLength() * 0.95f);
		}
		break;
	case EIronveilDropStage::Canopy:
		OpenedAt = Before != Stage ? Now : OpenedAt;
		if (Show(Body, GetHanging(Motion, Now)) && Showing == HangPose && Now - OpenedAt >= JerkSeconds)
		{
			// Back to hanging, not through the opening's jerk again.
			Body.Montage_JumpToSection(TEXT("Loop"), Moves.FindRef(HangPose));
		}
		break;
	case EIronveilDropStage::Boarding:
		Load();
		if (Motion.Seat != INDEX_NONE && Motion.SitsIn < IronveilSitting::Lead)
		{
			TakeSeat(Body, Motion);
		}
		else if (Motion.Seat != INDEX_NONE && IronveilBoardingSteps::GetWalkShare(Motion.Seat, Motion.Along) > 0.f)
		{
			Walk(Body, Motion);
		}
		break;
	case EIronveilDropStage::Aboard:
		Load();
		Stop(Body, 0.f);
		break;
	default:
		if (Before == EIronveilDropStage::Canopy && Motion.bRolls)
		{
			Show(Body, RollPose);
		}
		else if (IsOverTheLand(Before))
		{
			Finish(Body, LandBlend);
		}
		else if (Showing == RollPose && !Motion.bRolls)
		{
			Finish(Body, RollBlend);
		}
		break;
	}
}

void FIronveilDropPoses::Walk(UAnimInstance& Body, const FIronveilDropMotion& Motion)
{
	Show(Body, IronveilSitting::WalkMontage);
	if (const UAnimMontage* const Move = Moves.FindRef(IronveilSitting::WalkMontage))
	{
		// Each foot stays where it came down, however fast the body goes. The montage goes on by this frame's time before it is drawn.
		const float Cadence = static_cast<float>(Motion.Velocity.Size2D()) / IronveilSitting::WalkStride;
		Body.Montage_SetPlayRate(Move, Cadence * IronveilSitting::WalkSeconds);
		const float Phase = IronveilBoardingSteps::GetWalkPhase(Motion.Seat, Motion.Along) - Cadence * Motion.DeltaSeconds;
		const float Off = FMath::Wrap(Body.Montage_GetPosition(Move) / IronveilSitting::WalkSeconds - Phase, -0.5f, 0.5f);
		if (FMath::Abs(Off) * IronveilSitting::WalkSeconds > OutOfTime)
		{
			Body.Montage_SetPosition(Move, FMath::Frac(Phase) * IronveilSitting::WalkSeconds);
		}
	}
}

void FIronveilDropPoses::TakeSeat(UAnimInstance& Body, const FIronveilDropMotion& Motion)
{
	const FName Name = IronveilSitting::GetMontage(Motion.Seat % 2 == 0, IronveilSitting::GetWay(Motion.Seat));
	const bool bBegins = Show(Body, Name);
	const UAnimMontage* const Move = Moves.FindRef(Name);
	if (!Move)
	{
		return;
	}
	const float Time = IronveilSitting::Lead - Motion.SitsIn;
	if (Time < IronveilSitting::LoopFrom)
	{
		// The montage goes on by this frame's time before the body is drawn.
		const float Position = FMath::Max(Time - Motion.DeltaSeconds, 0.f);
		if (FMath::Abs(Body.Montage_GetPosition(Move) - Position) > OutOfTime)
		{
			Body.Montage_SetPosition(Move, Position);
		}
		return;
	}
	const FRandomStream Own(Motion.Seat);
	Body.Montage_SetPlayRate(Move, FMath::Lerp(SitsAtRate.X, SitsAtRate.Y, Own.FRand()));
	if (bBegins)
	{
		// Seen only now: it has been sitting there for a while.
		Body.Montage_SetPosition(Move, FMath::Lerp(IronveilSitting::LoopFrom, Move->GetPlayLength(), Own.FRand()));
	}
}

void FIronveilDropPoses::Load()
{
	if (Moves.IsEmpty())
	{
		TArray<FName> Names = { LeavePoses[0], LeavePoses[1], LeavePoses[2], FallPose, DivePose, FlarePose, HangPose, TurnLeftPose, TurnRightPose, FastPose, BrakePose, RollPose, IronveilSitting::WalkMontage };
		for (int32 Way = 0; Way < IronveilSitting::Ways; ++Way)
		{
			Names.Append({ IronveilSitting::GetMontage(true, Way), IronveilSitting::GetMontage(false, Way) });
		}
		for (const FName& Name : Names)
		{
			Moves.Add(Name, Cast<UAnimMontage>(FSoftObjectPath(FString::Printf(TEXT("/Game/Characters/Animations/%s.%s"), *Name.ToString(), *Name.ToString())).TryLoad()));
		}
	}
}

bool FIronveilDropPoses::Show(UAnimInstance& Body, FName Name)
{
	if (Showing == Name)
	{
		return false;
	}
	// Seen by a machine that joined, or came near, after the jump.
	Load();
	Showing = Name;
	UAnimMontage* const Move = Moves.FindRef(Name);
	return Move && Body.Montage_Play(Move) > 0.f;
}

void FIronveilDropPoses::Stop(UAnimInstance& Body, float BlendOut)
{
	if (UAnimMontage* Move = Moves.FindRef(Showing))
	{
		Body.Montage_Stop(BlendOut, Move);
	}
	Showing = NAME_None;
}

void FIronveilDropPoses::Finish(UAnimInstance& Body, float BlendOut)
{
	Stop(Body, BlendOut);
	Moves.Reset();
}
