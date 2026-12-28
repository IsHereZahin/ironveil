// Killed on the ground: how AIronveilCharacter comes to lie. Shot out of the air it is FallFromAir (IronveilCharacterDrop.cpp).
#include "Characters/IronveilCharacter.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/IronveilLog.h"
#include "Engine/World.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/BodyInstance.h"
#include "TimerManager.h"

namespace
{
	/** Moving backwards faster than this when killed plays the backward fall, and forwards faster than this one out of a run. */
	constexpr double BackwardDeathSpeed = 50.0;
	constexpr double RunningDeathSpeed = 350.0;

	/** A fall as IronveilDeathAnimations makes it. */
	struct FDeathFall
	{
		/** The farthest from the feet that any of the body comes to lie, ahead of them or (below 0) behind. */
		float Reach;
		/** Where in the clip the hips are as low as a crouched body's (seconds): one on bent knees begins there. */
		float CrouchedFrom;
		/** The body turns to the ground's slope from when to when (seconds): done before the chest is down, and later the longer the feet still stand. */
		FVector2f Turns;
		/** How far ahead of the feet the hips, the head and the ankles come to rest. */
		float Hips;
		float Head;
		float Ankles;
	};
	const FDeathFall ForwardFall{ 158.f, 0.34f, { 0.1f, 0.6f }, 68.f, 135.f, -10.f };
	const FDeathFall RunningFall{ 230.f, 0.f, { 0.f, 0.35f }, 141.f, 208.f, 70.f };
	const FDeathFall BackwardFall{ -162.f, 0.28f, { 0.05f, 0.5f }, -52.f, -120.f, 33.f };
	const FDeathFall LyingFall{ 105.f, 0.f, { 0.f, 0.3f }, 8.f, 75.f, -76.f };
	/** So high over the ground the middle of each lies then. */
	constexpr float LyingHeight = 14.f;
	constexpr float LyingAnkles = 8.f;

	/** What of the body may come to touch the ground first, and how thick it is there. */
	struct FTouchingBone
	{
		const TCHAR* Name;
		double Thickness;
	};
	constexpr FTouchingBone TouchingBones[] = {
		{ TEXT("pelvis"), 14.0 }, { TEXT("spine_03"), 14.0 }, { TEXT("head"), 12.0 },
		{ TEXT("lowerarm_l"), 6.0 }, { TEXT("lowerarm_r"), 6.0 }, { TEXT("hand_l"), 3.0 }, { TEXT("hand_r"), 3.0 },
		{ TEXT("calf_l"), 8.0 }, { TEXT("calf_r"), 8.0 }, { TEXT("foot_l"), 7.0 }, { TEXT("foot_r"), 7.0 }, { TEXT("ball_l"), 3.0 }, { TEXT("ball_r"), 3.0 } };

	/** Found lying, the body is shown from here in the clip: at rest, and still inside it. */
	constexpr float LongDown = 0.99f;

	/** The run's lean goes out of the body as the clip's own comes in; and it comes off the capsule's round end onto the slope itself (seconds). */
	constexpr float FallUprightSeconds = 0.2f;
	constexpr float FallOntoGroundSeconds = 0.1f;

	// Without room the clip only begins the fall: the body's own weight finishes it.
	constexpr float FallClipSeconds = 0.25f;
	/** The way the clip was going, in cm a second at head height, less the lower down: a body topples over its feet. */
	constexpr float FallPush = 330.f;
	constexpr float FallHeadHeight = 170.f;
	constexpr float FallDamping = 0.1f;
	constexpr float FallTurnDamping = 0.6f;
	/** Enough to stay lying on all that can be walked on: with the engine's own it slid down a hill, away from what it carried. */
	constexpr float FallFriction = 1.3f;
}

void AIronveilCharacter::FallOver(const FVector& Going, bool bOnGround, bool bLongAgo)
{
	if (bLongAgo)
	{
		// Never drawn alive here, it has not faced any way yet.
		FIronveilBodyFacing::FInput Input;
		Input.ViewYaw = GetActorRotation().Yaw;
		BodyFacing.Update(Input, 0.f);
	}
	const FRotator Facing(0.f, BodyFacing.GetYaw(), 0.f);
	const double Ahead = Going | Facing.Vector();
	const bool bBackward = Ahead < -BackwardDeathSpeed;
	const bool bLies = IsProne();
	const TSoftObjectPtr<UAnimMontage>* Clips = bLies ? &DeathLyingAnimation : bBackward ? &DeathBackwardAnimation : &DeathForwardAnimation;
	const FDeathFall* Shape = bLies ? &LyingFall : bBackward ? &BackwardFall : &ForwardFall;

	const FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilGroundToLieOn), /*bTraceComplex*/ false, this);
	const float HalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector Feet = GetActorLocation() - FVector(0.f, 0.f, HalfHeight);
	const auto FindGround = [this, &Params, &Feet, &Facing](const FDeathFall& Of) { return FIronveilFallGround::Find(*GetWorld(), Feet, static_cast<float>(Facing.Yaw), Of.Reach, Params); };
	TOptional<FIronveilFallGround> Ground;
	if (bOnGround && !bLies && !bIsCrouched && Ahead > RunningDeathSpeed)
	{
		Ground = FindGround(RunningFall);
		if (Ground.IsSet())
		{
			Clips = &DeathRunningAnimation;
			Shape = &RunningFall;
		}
	}
	if (bOnGround && !Ground.IsSet())
	{
		Ground = FindGround(*Shape);
	}
	if (bOnGround && bLies && !Ground.IsSet())
	{
		// It lies there already.
		Ground = FIronveilFallGround::FindUnder(*GetWorld(), Feet, Params);
	}

	USkeletalMeshComponent* Body = GetMesh();
	UAnimInstance* Pose = Body->GetAnimInstance();
	UAnimMontage* Clip = Clips->LoadSynchronous();
	const float Length = Clip ? Clip->GetPlayLength() : 0.f;
	const bool bAtItsEnd = bLongAgo && Ground.IsSet();
	const float From = bAtItsEnd ? Length * LongDown : bIsCrouched && !bLies ? Shape->CrouchedFrom : 0.f;
	const bool bPlays = Pose && Clip && Pose->Montage_PlayWithBlendIn(Clip, bAtItsEnd ? FAlphaBlendArgs(0.f) : Clip->GetBlendInArgs(), 1.f, EMontagePlayReturnType::MontageLength, From) > 0.f;
	const bool bGoesLimp = !bPlays || !Ground.IsSet();
	// Every machine works this out for itself: the same place and the same way to face give the same body on the same ground.
	UE_LOG(LogIronveil, Verbose, TEXT("Fall|%s|%s|%s|yaw %.1f|going %.0f|%s"), GetNetMode() == NM_Client ? TEXT("client") : TEXT("server"), *GetName(), *Feet.ToCompactString(), Facing.Yaw, Ahead,
		bGoesLimp ? TEXT("limp") : *FString::Printf(TEXT("%s on %s, %.1f over the feet"), *Clip->GetName(), *Ground->Normal.ToCompactString(), Ground->Rise));
	if (bGoesLimp)
	{
		FTimerHandle FallTimer;
		GetWorldTimerManager().SetTimer(FallTimer, FTimerDelegate::CreateUObject(this, &ThisClass::FallLimp, bBackward ? -FallPush : FallPush), FallClipSeconds, false);
		if (!bOnGround)
		{
			return;
		}
		// Until then it begins to fall as on a slope, and hands none of itself to its weight that is in the ground.
		Ground = FIronveilFallGround::FindUnder(*GetWorld(), Feet, Params);
	}
	FFall& Down = Fall.Emplace();
	Down.Ground = Ground.GetValue();
	Down.Lasts = Length - From;
	Down.Age = bAtItsEnd ? Length : 0.f;
	// On bent knees the clip is already further on, and so is the turn.
	const float Skipped = bAtItsEnd ? 0.f : From;
	Down.Turns = FVector2f(FMath::Max(Shape->Turns.X - Skipped, 0.f), Shape->Turns.Y - Skipped);
	Down.From = GetBaseTranslationOffset().Z;
	Down.To = Down.Ground.Rise - HalfHeight;
	if (bGoesLimp)
	{
		return;
	}
	const auto Rest = [&Feet, &Facing, &Down](float Far, float Height) { return Feet + FVector(0.0, 0.0, Down.Ground.Rise) + Down.Ground.GetSlope().RotateVector(Facing.RotateVector(FVector(Far, 0.f, Height))); };
	Down.Rest = FIronveilDeathView::FLying{ Rest(Shape->Hips, LyingHeight), Rest(Shape->Head, LyingHeight), Rest(Shape->Ankles, LyingAnkles), Down.Ground.Normal };
	// Seen again later, a body that fell out of sight lies there and does not go down then.
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPose;
}

void AIronveilCharacter::UpdateFall(float DeltaSeconds)
{
	if (!Fall.IsSet())
	{
		return;
	}
	USkeletalMeshComponent* Body = GetMesh();
	FFall& Down = Fall.GetValue();
	Down.Age += DeltaSeconds;
	if (Down.Age > Down.Lasts)
	{
		Body->VisibilityBasedAnimTickOption = GetDefault<AIronveilCharacter>(GetClass())->GetMesh()->VisibilityBasedAnimTickOption;
	}
	const FQuat Upright = FRotator(0.f, BodyFacing.GetYaw(), 0.f).Quaternion();
	const FQuat Facing = FQuat::Slerp(BodyFacing.GetRotation().Quaternion(), Upright, FMath::SmoothStep(0.f, FallUprightSeconds, Down.Age)) * GetBaseRotationOffset();
	const FQuat Slope = FQuat::Slerp(LyingSlope, Down.Ground.GetSlope(), FMath::SmoothStep(Down.Turns.X, Down.Turns.Y, Down.Age));

	double SlopeLift = 0.0;
	if (Down.Age < Down.Turns.Y)
	{
		// Turned only in part it would be in the hill with its chest, or over it with its feet.
		TArray<FIronveilFallGround::FPart, TInlineAllocator<UE_ARRAY_COUNT(TouchingBones)>> Parts;
		for (const FTouchingBone& Bone : TouchingBones)
		{
			Parts.Add({ Facing.RotateVector(Body->GetSocketTransform(Bone.Name, RTS_Component).GetLocation()), Bone.Thickness });
		}
		SlopeLift = Down.Ground.GetLift(Slope, Parts);
	}
	const double Base = FMath::Lerp(Down.From, Down.To + SlopeLift, FMath::SmoothStep(0.0, static_cast<double>(FallOntoGroundSeconds), static_cast<double>(Down.Age)));
	// The engine still eases another machine's player to his last place, from this offset on.
	const FVector Moved(0.0, 0.0, Base - BaseTranslationOffset.Z);
	BaseTranslationOffset.Z = Base;
	Body->SetRelativeLocationAndRotation(Body->GetRelativeLocation() + Moved, GetActorQuat().Inverse() * Slope * Facing);
}

FIronveilDeathView::FLying AIronveilCharacter::GetLying() const
{
	if (Fall.IsSet() && Fall->Rest.IsSet())
	{
		return Fall->Rest.GetValue();
	}
	const USkeletalMeshComponent* Body = GetMesh();
	return { Body->GetBoneLocation(TEXT("pelvis")), Body->GetBoneLocation(TEXT("head")), Body->GetBoneLocation(TEXT("foot_l")), FVector::UpVector };
}

bool AIronveilCharacter::GoLimp()
{
	// Each machine's own, and only to look at: nothing in play touches a dead body.
	USkeletalMeshComponent* Body = GetMesh();
	if (!Body->GetPhysicsAsset())
	{
		return false;
	}
	Body->SetCollisionObjectType(ECC_PhysicsBody);
	Body->SetCollisionResponseToAllChannels(ECR_Ignore);
	Body->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Body->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
	Body->SetSimulatePhysics(true);
	Body->SetLinearDamping(FallDamping);
	Body->SetAngularDamping(FallTurnDamping);
	return true;
}

void AIronveilCharacter::FallLimp(float Push)
{
	// From here on nothing else may move it.
	Fall.Reset();
	if (!GoLimp())
	{
		return;
	}
	USkeletalMeshComponent* Body = GetMesh();
	Body->SetAllUseCCD(true);
	UPhysicalMaterial* Cloth = NewObject<UPhysicalMaterial>(this, NAME_None, RF_Transient);
	Cloth->Friction = FallFriction;
	Cloth->bOverrideFrictionCombineMode = true;
	Cloth->FrictionCombineMode = EFrictionCombineMode::Max;
	Body->SetPhysMaterialOverride(Cloth);
	// Pushed at the chest alone it folded at the waist and sank down in a heap.
	const FVector Way = FRotator(0.f, BodyFacing.GetYaw(), 0.f).Vector() * Push;
	const double Feet = Body->GetComponentLocation().Z;
	for (FBodyInstance* Part : Body->Bodies)
	{
		if (Part)
		{
			const double Height = FMath::Clamp((Part->GetCOMPosition().Z - Feet) / FallHeadHeight, 0.0, 1.0);
			Part->AddImpulse(Way * Height, /*bVelChange*/ true);
		}
	}
}
