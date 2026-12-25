#include "Drop/IronveilDropPoses.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Engine/World.h"
#include "UObject/SoftObjectPath.h"

namespace
{
	const FName LeavePose = TEXT("AM_Drop_Leave");
	const FName FallPose = TEXT("AM_Drop_Fall");
	const FName DivePose = TEXT("AM_Drop_Dive");
	const FName HangPose = TEXT("AM_Drop_Hang");
	const FName BrakePose = TEXT("AM_Drop_Brake");
	const FName StepPose = TEXT("AM_Drop_Step");
	const FName RollPose = TEXT("AM_Drop_Roll");

	/** Down speeds between a fall's (34 m/s) and a dive's (58): a pose is kept until the other's speed is reached. */
	constexpr float DiveFrom = 4500.f;
	constexpr float DiveUntil = 4000.f;
	/** Under the canopy, going on slower than this is braking (3 m/s at the hardest, 10 with nothing held). */
	constexpr float BrakeUnder = 550.f;
	constexpr float BrakeUntil = 750.f;
	constexpr double JerkSeconds = 1.1;
	/** Off the ramp and over once (IronveilDropAnimations). */
	constexpr double LeaveSeconds = 0.9;
	/** Coming down faster than this ends in a roll. */
	constexpr float RollFrom = 1100.f;
	/** A step is cut short as soon as the player runs. */
	constexpr float StepRunSpeed = 250.f;
	constexpr float StepAtLeast = 0.18f;
}

void FIronveilDropPoses::Update(UAnimInstance& Body, EIronveilDropStage Stage, const FVector& Velocity, uint32 Seed)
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
			Show(Body, LeavePose);
		}
		else if (Show(Body, -Velocity.Z > (Showing == DivePose ? DiveUntil : DiveFrom) ? DivePose : FallPose))
		{
			const UAnimMontage* Move = Moves.FindRef(Showing);
			Body.Montage_SetPosition(Move, FRandomStream(Seed).FRand() * Move->GetPlayLength() * 0.95f);
		}
		break;
	case EIronveilDropStage::Canopy:
		OpenedAt = Before != Stage ? Now : OpenedAt;
		DownSpeed = -Velocity.Z;
		Show(Body, Now - OpenedAt > JerkSeconds && Velocity.Size2D() < (Showing == BrakePose ? BrakeUntil : BrakeUnder) ? BrakePose : HangPose);
		break;
	case EIronveilDropStage::Aboard:
		Load();
		Stop(Body, 0.f);
		break;
	default:
		if (Before == EIronveilDropStage::Canopy)
		{
			Show(Body, DownSpeed > RollFrom ? RollPose : StepPose);
		}
		else if (Before == EIronveilDropStage::FreeFall)
		{
			Stop(Body, 0.15f);
		}
		else if (Showing == StepPose && Velocity.Size2D() > StepRunSpeed && Body.Montage_GetPosition(Moves.FindRef(Showing)) > StepAtLeast)
		{
			Stop(Body, 0.15f);
		}
		break;
	}
}

void FIronveilDropPoses::Load()
{
	if (Moves.IsEmpty())
	{
		for (const FName& Name : { LeavePose, FallPose, DivePose, HangPose, BrakePose, StepPose, RollPose })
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
