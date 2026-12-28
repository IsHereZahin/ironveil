#include "Characters/IronveilAnimInstance.h"

#include "Animation/AnimMontage.h"
#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "Characters/IronveilMovementTuning.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/IronveilLog.h"
#include "Drop/IronveilBoardingSteps.h"
#include "Drop/IronveilWayAboard.h"
#include "EngineUtils.h"
#include "GameModes/IronveilGameState.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/ThrowComponent.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/WeaponCarryComponent.h"
#include "Weapons/WeaponDefinition.h"

namespace
{
	constexpr float MovingSpeedThreshold = 5.f;

	/** How quickly the upper body takes up and lets go of the view's pitch as the weapon comes up and goes down (per second). */
	constexpr float AimUpInterpSpeed = 45.f;
	constexpr float AimDownInterpSpeed = 18.f;
	/** The hold hands over to a clip that has the whole body and takes over again, and the hips square to the way, evenly (a second for all of it). */
	constexpr float WholeBodyBlendSpeed = 12.5f;
	/** The graph has eased away from the upright legs for certain after this long, and no longer moves them along (seconds). */
	constexpr float GraphForgetsAfter = 0.12f;
	/** The left hand lets go for such a clip (per second). */
	constexpr float LetGoInterpSpeed = 30.f;
	/** Faster than this (cm/s) the legs step. */
	constexpr float StepsFrom = 60.f;
	/** Standing still, one breath for the whole of the steps' cycle (a second). */
	constexpr float BreathCadence = 0.31f;
	/** The left hand's time on the wall, in the clip over it. */
	const FVector2f WallHandComes(0.08f, 0.2f);
	const FVector2f WallHandGoes(0.55f, 0.68f);
	/** The wrist over the palm. */
	constexpr float WristAbovePalm = 7.f;
	/** A crouch seen for longer than this after a vault is the player's own (seconds). */
	constexpr float VaultTuckLasts = 0.4f;

	/** A run starts with the left foot under the body, pushing. */
	constexpr float StartPhase = 0.1f;
	/** The left foot is pushing or was the last to, up to here in the run's cycle from half a cycle before. */
	constexpr float LeftPushesUntil = 0.47f;

	/** Who has the seat beside this body's in the transport, or null. */
	const FIronveilBoarder* FindSeatNeighbour(const AIronveilCharacter& Character)
	{
		const int32 Beside = FIronveilSeated::GetNeighbour(Character.GetBoarder().Seat);
		for (TActorIterator<AIronveilCharacter> It(Character.GetWorld()); Beside != INDEX_NONE && It; ++It)
		{
			if (It->GetBoarder().Seat == Beside)
			{
				return &It->GetBoarder();
			}
		}
		return nullptr;
	}
}

const FName UIronveilAnimInstance::UnarmedHoldStyle = TEXT("Unarmed");
const FName UIronveilAnimInstance::CrouchedSlot = TEXT("Crouched");
const FName UIronveilAnimInstance::WholeBodySlot = TEXT("WholeBody");

bool FIronveilAnimInstanceProxy::Evaluate(FPoseContext& Output)
{
	EvaluateAnimationNode(Output);
	BodyLayer.Apply(Output.Pose, BodyTouch);
	Twist.Apply(Output.Pose);
	return true;
}

FAnimInstanceProxy* UIronveilAnimInstance::CreateAnimInstanceProxy()
{
	return new FIronveilAnimInstanceProxy(this);
}

void UIronveilAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy)
{
	delete static_cast<FIronveilAnimInstanceProxy*>(InProxy);
}

void UIronveilAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	// Starts on a real grip, so the left hand never slides in from the right hand on the first frames.
	if (HoldStyleLeftHandGrips.IsValidIndex(HoldStyleIndex))
	{
		LeftHandGrip = HoldStyleLeftHandGrips[HoldStyleIndex];
	}
}

void UIronveilAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	const AIronveilCharacter* Character = Cast<AIronveilCharacter>(TryGetPawnOwner());
	if (!Character)
	{
		return;
	}

	// Velocity, crouch and view pitch all replicate, so simulated proxies and spectators get the same pose as the owner.
	const FIronveilBodyFacing& Facing = Character->GetBodyFacing();
	const FVector Velocity = Character->GetVelocity();
	Speed = Velocity.Size2D();
	if (Speed > MovingSpeedThreshold)
	{
		const FVector LocalVelocity = FRotator(0.f, Facing.GetYaw(), 0.f).UnrotateVector(Velocity);
		Direction = FMath::RadiansToDegrees(FMath::Atan2(LocalVelocity.Y, LocalVelocity.X));
	}
	UpdateStance(*Character, DeltaSeconds);
	const int32 LegsBefore = Legs;
	UpdateRun(*Character, DeltaSeconds);
#if !UE_BUILD_SHIPPING
	if (Legs != LegsBefore && Character->IsLocallyControlled() && Character->IsPlayerControlled() && UIronveilCharacterMovementComponent::IsMoveLogOn())
	{
		UE_LOG(LogIronveil, Log, TEXT("MoveLog|pose|%llu|legs|%d"), static_cast<uint64>(GFrameCounter), Legs);
	}
#endif
	const bool bHoldWasHidden = UpperBodyWeight <= 0.f;
	UpdateEasing(DeltaSeconds);
	// Carrying the weapon low, the back does not bend with the view; else it does as far as the body faces it.
	const float TowardView = FMath::Cos(FMath::DegreesToRadians(FMath::FindDeltaAngleDegrees(Facing.GetYaw(), Character->GetActorRotation().Yaw)));
	// Unseen until now, it need not ease (an interpolation at no speed is there at once).
	const float AimInterpSpeed = bHoldWasHidden ? 0.f : bIsCarrying ? AimDownInterpSpeed : AimUpInterpSpeed;
	AimPitchShare = FMath::FInterpTo(AimPitchShare, bIsCarrying ? 0.f : FMath::Max(TowardView, 0.f), DeltaSeconds, AimInterpSpeed);
	AimPitchNormalized = FMath::Clamp(FRotator::NormalizeAxis(Character->GetBaseAimRotation().Pitch) / 90.f, -1.f, 1.f) * AimPitchShare;

	AimLayer = FMath::FInterpTo(AimLayer, bIsCarrying ? 0.f : 1.f, DeltaSeconds, AimInterpSpeed);
	AimOffsetWeight = AimLayer * UpperBodyWeight;

	UpdateWeaponHold(*Character, DeltaSeconds);
	UpdateBodyTouch(*Character, DeltaSeconds);
}

void UIronveilAnimInstance::UpdateEasing(float DeltaSeconds)
{
	const bool bLegsShown = IsOnFeet() && !bIsInAir && !bIsCrouched;
	const bool bLegsBack = bLegsShown && LegsHiddenFor > GraphForgetsAfter;
	LegsHiddenFor = bLegsShown ? 0.f : LegsHiddenFor + DeltaSeconds;
	LegsEase = bLegsBack ? 0.f : LegsEaseSeconds;
	SettleEase = bLegsBack ? 0.f : SettleEaseSeconds;
	ReadyEase = bLegsBack ? 0.f : WeaponDownSeconds;

	WeaponDownEase = UpperBodyWeight <= 0.f ? 0.f : WeaponDownSeconds;
	UpperBodyWeight = FMath::FInterpConstantTo(UpperBodyWeight, IsOnFeet() && !IsVaultShown() ? 1.f : 0.f, DeltaSeconds, WholeBodyBlendSpeed);
}

float UIronveilAnimInstance::GetRunCadence(float RunSpeed) const
{
	if (RunCycles.IsEmpty())
	{
		return 0.f;
	}
	// Only below the slowest cycle and past the fastest are the steps themselves made slower and quicker.
	const float Shown = FMath::Clamp(RunSpeed, RunCycles[0].X, RunCycles.Last().X);
	float Pace = RunCycles[0].X * RunCycles[0].Y;
	for (int32 Index = 1; Index < RunCycles.Num(); ++Index)
	{
		const FVector2f& Slower = RunCycles[Index - 1];
		const FVector2f& Faster = RunCycles[Index];
		if (Shown > Slower.X)
		{
			Pace = FMath::GetMappedRangeValueClamped(FVector2f(Slower.X, Faster.X), FVector2f(Slower.X * Slower.Y, Faster.X * Faster.Y), Shown);
		}
	}
	return Shown / Pace * FMath::Clamp(RunSpeed / Shown, 0.4f, MaxMovePlayRate);
}

float UIronveilAnimInstance::GetCrouchCadence(float CrouchedSpeed) const
{
	// Slower, the steps are shorter, not fewer.
	return FMath::Clamp(CrouchedSpeed / GetDefault<UIronveilMovementTuning>()->CrouchSpeed, 1.f, MaxMovePlayRate) / CrouchCycleSeconds;
}

float UIronveilAnimInstance::GetCrawlCadence(float ProneSpeed) const
{
	return FMath::Clamp(ProneSpeed / GetDefault<UIronveilMovementTuning>()->ProneSpeed, 1.f, MaxMovePlayRate) / CrawlCycleSeconds;
}

float UIronveilAnimInstance::GetCadence() const
{
	if (Stance == static_cast<int32>(EStance::Prone) && Speed > MovingSpeedThreshold)
	{
		return GetCrawlCadence(Speed);
	}
	const bool bRuns = Legs == static_cast<int32>(ELegs::Run);
	if (Speed < StepsFrom && !(bRuns && !bIsCrouched))
	{
		return BreathCadence;
	}
	if (bIsCrouched)
	{
		return GetCrouchCadence(Speed);
	}
	return GetRunCadence(!bRuns && !RunCycles.IsEmpty() ? FMath::Max(RunPoseSpeed, RunCycles[0].X) : RunPoseSpeed);
}

float UIronveilAnimInstance::GetStepPhase(float Before, float DeltaSeconds) const
{
	const USkeletalMeshComponent* Body = GetSkelMeshComponent();
	const AIronveilCharacter* Character = Cast<AIronveilCharacter>(TryGetPawnOwner());
	if (Character && Character->GetDropStage() == EIronveilDropStage::Boarding && Character->GetBoarder().IsSet())
	{
		// Along the transport's hold the legs show a walk by the ground they cover (FIronveilDropPoses); the run goes on unseen under it.
		const double Along = Character->GetIronveilMovement()->GetBoardingPose().Along;
		const int32 Seat = Character->GetBoarder().Seat;
		if (IronveilBoardingSteps::GetWalkShare(Seat, Along) > 0.f)
		{
			return FMath::Frac(IronveilBoardingSteps::GetWalkPhase(Seat, Along));
		}
	}
	if (!Body || !Character || Body->bRecentlyRendered)
	{
		return RunPhase;
	}
	const float GroundSpeed = Character->GetVelocity().Size2D();
	const float Cadence = Character->bIsCrouched ? GetCrouchCadence(GroundSpeed) : GetRunCadence(GroundSpeed);
	return FMath::Frac(Before + Cadence * DeltaSeconds);
}

void UIronveilAnimInstance::UpdateStance(const AIronveilCharacter& Character, float DeltaSeconds)
{
	const UIronveilCharacterMovementComponent* Movement = Character.GetIronveilMovement();
	// Tucked to pass over a wall is no crouch, and the body runs on out of it. Standing up again may take a moment to
	// reach another machine.
	const bool bWasCrouched = bIsCrouched;
	const bool bOver = Movement && Movement->IsGoingOver();
	TuckedFor = bOver ? 0.f : TuckedFor + DeltaSeconds;
	const bool bPlayersOwn = Movement && Character.IsLocallyControlled() && Movement->bWantsToCrouch;
	bVaultTuck = bOver || (bVaultTuck && Character.bIsCrouched && !bPlayersOwn && TuckedFor < VaultTuckLasts);
	bIsCrouched = Character.bIsCrouched && !bVaultTuck;

	const bool bLies = Character.IsProne();
	const EStance Was = static_cast<EStance>(Stance);
	EStance Now = Was;
	StanceTime += DeltaSeconds;
	if (!bStanceKnown)
	{
		Now = bLies ? EStance::Prone : EStance::OnFeet;
		bStanceKnown = true;
	}
	else if (bLies != (Was == EStance::Prone || Was == EStance::LyingDown))
	{
		Now = bLies ? EStance::LyingDown : EStance::GettingUp;
		// Changing one's mind half way, back from where the body is.
		const bool bHalfWay = Was == EStance::LyingDown || Was == EStance::GettingUp;
		const float Done = FMath::Clamp(StanceTime / (Was == EStance::LyingDown ? LieDownSeconds : GetUpSeconds), 0.f, 1.f);
		StanceTime = bHalfWay ? (1.f - Done) * (bLies ? LieDownSeconds : GetUpSeconds) : (bLies && bWasCrouched ? LieDownFromKnees : 0.f);
	}
	else if (Was == EStance::LyingDown && StanceTime >= LieDownSeconds)
	{
		Now = EStance::Prone;
	}
	else if (Was == EStance::GettingUp && StanceTime >= (bIsCrouched ? GetUpToCrouch : (Speed > StopFrom ? GetUpToRun : GetUpSeconds)))
	{
		Now = EStance::OnFeet;
	}
	Stance = static_cast<int32>(Now);
	bCrawlsLow = Now == EStance::Prone && Speed > (bCrawlsLow ? CrawlsLowUntil : CrawlsLowFrom) && !Character.IsFighting();
}

float UIronveilAnimInstance::GetVaultTime(const UIronveilCharacterMovementComponent& Movement, float Before, float DeltaSeconds)
{
	if (!Movement.IsVaulting())
	{
		// Down at 1, whatever is still to fall: he lands on his feet, and runs only from there.
		return FMath::Min(FMath::Max(Before, VaultPast) + DeltaSeconds * (1.f - VaultPast) / UIronveilCharacterMovementComponent::VaultDownSeconds, 1.f);
	}
	const float Progress = Movement.GetVaultProgress();
	const float Now = Progress < 1.f ? Progress * VaultTop
		: Progress < 2.f ? FMath::Lerp(VaultTop, VaultPast, Progress - 1.f)
		: FMath::Lerp(VaultPast, 1.f, Progress - 2.f);
	return FMath::Max(Before, Now);
}

float UIronveilAnimInstance::GetVaultHips(float Time)
{
	constexpr int32 Last = UE_ARRAY_COUNT(VaultHips) - 1;
	int32 Next = 1;
	while (Next < Last && VaultHips[Next].Time < Time)
	{
		++Next;
	}
	auto Slope = [](int32 To) { return (VaultHips[To].Height - VaultHips[To - 1].Height) / (VaultHips[To].Time - VaultHips[To - 1].Time); };
	// Every height but the last is passed at the mean of the slopes either side, never so steep that it overshoots (as the clip is written).
	auto Through = [&Slope](int32 Key)
	{
		const float Before = Slope(Key);
		const float After = Slope(Key + 1);
		const float Least = FMath::Min(FMath::Abs(Before), FMath::Abs(After));
		return Before * After <= 0.f ? 0.f : FMath::Sign(After) * FMath::Min(FMath::Abs(Before + After) * 0.5f, 3.f * Least);
	};
	const FVaultHips& From = VaultHips[Next - 1];
	const FVaultHips& To = VaultHips[Next];
	const float Seconds = To.Time - From.Time;
	const float Leaving = Next > 1 ? Through(Next - 1) : Slope(Next);
	const float Arriving = Next < Last ? Through(Next) : Slope(Next);
	return FMath::CubicInterp(From.Height, Leaving * Seconds, To.Height, Arriving * Seconds, FMath::Clamp((Time - From.Time) / Seconds, 0.f, 1.f));
}

void UIronveilAnimInstance::UpdateVault(const UIronveilCharacterMovementComponent& Movement, bool bBegins, float DeltaSeconds)
{
	const float Before = bBegins ? 0.f : VaultTime;
	// Over, with the ground farther down: the clip goes on, reaching for it. The view waits at 1.
	VaultTime = Before >= 1.f ? FMath::Min(Before + DeltaSeconds, 1.f + VaultReachSeconds) : GetVaultTime(Movement, Before, DeltaSeconds);
	const UIronveilCharacterMovementComponent::FVaultState& Vault = Movement.GetVaultState();
	const USkeletalMeshComponent* Body = GetSkelMeshComponent();
	WallHandAlpha = 0.f;
	if (Body && !Vault.Palm.IsZero())
	{
		WallHandAlpha = FMath::SmoothStep(WallHandComes.X, WallHandComes.Y, VaultTime) * (1.f - FMath::SmoothStep(WallHandGoes.X, WallHandGoes.Y, VaultTime));
		WallHand = Body->GetComponentTransform().InverseTransformPosition(Vault.Palm + FVector(0.f, 0.f, WristAbovePalm));
	}
}

float UIronveilAnimInstance::GetFallTime(float Before, float DeltaSeconds)
{
	const float Now = Before + DeltaSeconds;
	return Now < FallBegun ? Now : FallBegun + FMath::Fmod(Now - FallBegun, FallRound);
}

FVector2f UIronveilAnimInstance::GetLandedDip(float Down)
{
	const float Hard = FMath::GetMappedRangeValueClamped(FVector2f(JumpLandedUpTo, HardLandedFrom), FVector2f(0.f, 1.f), Down);
	const float Jumped = FMath::Clamp(Down / AirClipDown, 0.5f, 1.f) * MostLandedDip;
	return FVector2f(FMath::Lerp(LandedDipSeconds, HardLandedDipSeconds, Hard), FMath::Lerp(Jumped, HardLandedDip, Hard));
}

bool UIronveilAnimInstance::UpdateAir(const AIronveilCharacter& Character, float DeltaSeconds)
{
	const UIronveilCharacterMovementComponent* Movement = Character.GetIronveilMovement();
	const bool bWasInAir = bIsInAir;
	// Sent aboard in the middle of a jump, that jump still ends on the ground.
	const bool bEndsJump = Movement && Movement->GetDropStage() == EIronveilDropStage::Boarding && Movement->GetBoardingPose().bInAir;
	bIsInAir = Movement && (Movement->IsFalling() || Movement->IsGoingOver() || IsOverTheLand(Movement->GetDropStage()) || bEndsJump);
	if (!bIsInAir)
	{
		WallHandAlpha = 0.f;
		// Out of its canopy the body has a landing of its own (FIronveilTouchdown).
		return bWasInAir && !bHung && DownSpeed > LandedFrom;
	}
	bHung = Movement->GetDropStage() == EIronveilDropStage::Canopy;

	const float Up = static_cast<float>(Character.GetVelocity().Z);
	const bool bWasOver = bWasInAir && AirClip == static_cast<int32>(EAir::Vault);
	if (Movement->IsGoingOver())
	{
		AirClip = static_cast<int32>(EAir::Vault);
		UpdateVault(*Movement, !bWasOver, DeltaSeconds);
		bJumped = false;
		DownSpeed = -Up;
		return false;
	}
	WallHandAlpha = 0.f;
	const bool bWasJumped = bJumped && bWasInAir;
	bJumped = bWasJumped || Up > JumpedFrom;
	DownSpeed = -Up;
	// Off an edge there is no push off and no tuck: the legs reach down at once.
	AirTime = bJumped ? FMath::GetMappedRangeValueClamped(FVector2f(AirClipUp, -AirClipDown), FVector2f(0.f, 1.f), Up) : 1.f;
	if (!bWasInAir || bWasOver || bJumped != bWasJumped)
	{
		// A jump goes off the foot that is pushing or last did; off an edge, the next foot reaches down.
		const bool bLeft = bJumped ? RunPhase < LeftPushesUntil || RunPhase >= LeftPushesUntil + 0.5f : RunPhase >= 0.5f;
		const bool bLeaps = Character.GetBodyFacing().IsRunningFree() && !bIsCrouched && Speed > LeapsFrom;
		AirClip = static_cast<int32>(!bLeaps ? EAir::OnTheSpot : bLeft ? EAir::LeapLeft : EAir::LeapRight);
	}
	if (IsFallShown())
	{
		FallTime = GetFallTime(FallTime, DeltaSeconds);
	}
	else if (AirTime >= 1.f && !IsOverTheLand(Movement->GetDropStage()))
	{
		// The clip has come to its end and the ground has not: the fall's begins with the same picture.
		const EAir Ended = static_cast<EAir>(AirClip);
		AirClip = static_cast<int32>(Ended == EAir::LeapLeft ? EAir::FallLeft : Ended == EAir::LeapRight ? EAir::FallRight : EAir::Fall);
		FallTime = 0.f;
	}
	return false;
}

void UIronveilAnimInstance::UpdateRun(const AIronveilCharacter& Character, float DeltaSeconds)
{
	const FIronveilBodyFacing& Facing = Character.GetBodyFacing();
	const bool bWasInAir = bIsInAir;
	const bool bWasRunning = Legs == static_cast<int32>(ELegs::Run) && !bWasInAir;
	const bool bLanded = UpdateAir(Character, DeltaSeconds);
	const bool bUpright = !bIsCrouched && !Character.IsProne();
	bIsCarrying = !Facing.IsFacingView() && bUpright;

	const bool bStanding = !bIsInAir && bUpright;
	if (bIsSettling)
	{
		SettleTime += DeltaSeconds;
		const bool bStop = SettleTime < LandFrom;
		// The stop waits at its end for the last of the speed to go.
		const bool bPlays = bStop ? !Facing.IsFacingView() && (SettleTime < StopSeconds || Facing.IsRunningFree()) : SettleTime < LandFrom + LandSeconds;
		SettleTime = bStop ? FMath::Min(SettleTime, StopSeconds) : SettleTime;
		bIsSettling = bStanding && Facing.IsLettingGo() && bPlays;
	}
	else if (bStanding && bWasRunning && !Facing.IsFacingView() && Facing.IsLettingGo() && Facing.GetCarriedSpeed() > StopFrom)
	{
		bIsSettling = true;
		SettleTime = 0.f;
	}
	else if (bStanding && bLanded && Speed < LandedStanding)
	{
		bIsSettling = true;
		SettleTime = LandFrom;
	}
	const ELegs NewLegs = bIsSettling ? ELegs::Settle : Facing.IsRunningFree() ? ELegs::Run : bIsCarrying ? ELegs::Ready : ELegs::FacingView;
	Legs = static_cast<int32>(NewLegs);

	const bool bMoving = Speed > StepsFrom || NewLegs == ELegs::Run;
	const bool bSetsOff = bMoving && !bWasMoving && !bIsInAir;
	RunPoseSpeed = Facing.IsLettingGo() ? Speed : FMath::Max(Speed, RunPoseSpeed - RunPoseSlowing * DeltaSeconds);
	if (bLanded && AirClip != static_cast<int32>(EAir::OnTheSpot) && AirClip != static_cast<int32>(EAir::Fall))
	{
		// Down on the foot the leap or the fall reached with.
		RunPhase = AirClip == static_cast<int32>(EAir::LeapLeft) || AirClip == static_cast<int32>(EAir::FallLeft) ? 0.f : 0.5f;
	}
	else if (bSetsOff)
	{
		RunPhase = StartPhase;
	}
	else if (!bIsInAir)
	{
		// One rhythm whatever the legs do, so that a shot or a crouch does not break the stride.
		RunPhase = FMath::Frac(RunPhase + GetCadence() * BoardingHaste / BoardingStride * DeltaSeconds);
	}
	if (const TOptional<FIronveilTouchdown::FStep> Step = Character.GetTouchdown().GetStep(); Step.IsSet() && !bIsInAir)
	{
		// Out of the canopy into the run: on the foot it comes down with, or opens to its new way with.
		RunPhase = FMath::Frac((Step->bLeft ? 0.f : 0.5f) - GetCadence() * Step->In);
	}
	TimeBoardingRun(Character, bSetsOff);
	bWasMoving = bMoving || bIsInAir;

	LandedFor = FMath::Max(LandedFor - DeltaSeconds, 0.f);
	if (bLanded)
	{
		const FVector2f Dip = AirClip == static_cast<int32>(EAir::Vault) ? FVector2f(LandedDipSeconds, VaultLandedDip) : GetLandedDip(DownSpeed);
		LandedFor = Dip.X;
		LandedDip = Dip.Y;
	}
	RunDip = FMath::FInterpConstantTo(RunDip, FMath::Max(LandedFor > 0.f ? LandedDip : 0.f, Facing.GetPush() * PushDip), DeltaSeconds, RunDipSpeed);
}

void UIronveilAnimInstance::TimeBoardingRun(const AIronveilCharacter& Character, bool bSetsOff)
{
	const AIronveilGameState* const State = GetWorld()->GetGameState<AIronveilGameState>();
	if (Character.GetDropStage() != EIronveilDropStage::Boarding || !Character.GetBoarder().IsSet() || bIsInAir || !State)
	{
		bBoardingTimed = false;
		BoardingHaste = 1.f;
		BoardingStride = 1.f;
		return;
	}
	BoardingStride = IronveilBoardingSteps::GetStride(Character.GetIronveilMovement()->GetBoardingPose().Along);
	if (bSetsOff || (!bBoardingTimed && Speed > StepsFrom))
	{
		const FIronveilWayAboard Way(State->GetDeparture(), Character.GetBoarder());
		const IronveilBoardingSteps::FRun Timed = IronveilBoardingSteps::TimeRun(Way, Character.GetBoarder().Seat, State->GetDepartureSeconds(), RunPhase, bSetsOff, [this](float RunSpeed) { return GetRunCadence(RunSpeed); });
		RunPhase = Timed.Phase;
		BoardingHaste = Timed.Haste;
		bBoardingTimed = true;
	}
}

FIronveilBodyTouch UIronveilAnimInstance::GetBoardingTouch(const AIronveilCharacter& Character)
{
	const UIronveilCharacterMovementComponent* const Movement = Character.GetIronveilMovement();
	const USkeletalMeshComponent* const Body = GetSkelMeshComponent();
	const AIronveilGameState* const State = GetWorld()->GetGameState<AIronveilGameState>();
	const FIronveilBoarder& Boarder = Character.GetBoarder();
	if (!Body || !State || !Boarder.IsSet() || Movement->GetBoardingPose().Feet.IsZero())
	{
		return FIronveilBodyTouch();
	}
	if (!Movement->GetBoardingPose().bAboard)
	{
		return IronveilBoardingSteps::GetTouch(IronveilDeparture::AircraftOnStand(State->GetDeparture().Site), Boarder.Seat, Body->GetComponentTransform());
	}
	if (!Seated.IsPlanned())
	{
		Seated.Plan(State->GetDeparture(), Boarder, FindSeatNeighbour(Character));
	}
	return Seated.Update(State->GetDeparture(), State->GetDepartureSeconds());
}

void UIronveilAnimInstance::UpdateBodyTouch(const AIronveilCharacter& Character, float DeltaSeconds)
{
	FIronveilBodyTouch& Shown = GetProxyOnGameThread<FIronveilAnimInstanceProxy>().BodyTouch;
	const bool bWasStanding = !Shown.bOff && !Shown.bInAir;
	const bool bBoards = Character.GetDropStage() == EIronveilDropStage::Boarding;
	FIronveilBodyTouch Touch = bBoards ? GetBoardingTouch(Character) : Character.GetDropTouch();
	if (Touch.bOff && Shown.bOff)
	{
		return;
	}
	if (!bBoards && !Touch.bInAir)
	{
		// On the ground the hands take the weapon at once, wherever the bent body carries it: where it was last drawn.
		const UWeaponCarryComponent* const Carry = Character.GetWeaponCarry();
		const float Free = Carry && (Carry->IsSwitching() || Carry->GetWeaponInHand()) ? 0.f : 1.f;
		FreeRightHand = bWasStanding ? FMath::FInterpConstantTo(FreeRightHand, Free, DeltaSeconds, LeftHandIKInterpSpeed) : Free;
		Touch.RightHand.Share *= FreeRightHand;
		Touch.RightHand.Stays = RightHandReachAlpha;
	}
	Shown = Touch;
}

void UIronveilAnimInstance::UpdateWeaponHold(const AIronveilCharacter& Character, float DeltaSeconds)
{
	const UWeaponCarryComponent* Carry = Character.GetWeaponCarry();
	const bool bChangingWeapon = Carry && Carry->IsSwitching();

	// The hold follows the weapon in the right hand. Between putting one away and taking the next it keeps the last.
	const AIronveilWeapon* Held = Carry ? Carry->GetWeaponInHand() : nullptr;
	if (!Held && !bChangingWeapon)
	{
		const UEquipmentComponent* Equipment = Character.GetEquipment();
		Held = Equipment ? Equipment->GetActiveWeapon() : nullptr;
	}
	// Nothing in hand once a change is over: every weapon was put away.
	const UWeaponDefinition* Definition = Held ? Held->GetDefinition() : nullptr;
	const FName StyleName = Definition ? Definition->Presentation.HoldStyle : (bChangingWeapon ? NAME_None : UnarmedHoldStyle);
	const int32 Style = HoldStyles.IndexOfByKey(StyleName);
	HoldStyleIndex = Style != INDEX_NONE ? Style : HoldStyleIndex;

	const bool bWasOnGrip = LeftHandIKAlpha > UE_KINDA_SMALL_NUMBER;
	// A grenade throw takes the left hand off the weapon (the throw montage moves it).
	const UThrowComponent* Throw = Character.GetThrow();
	const bool bThrowing = Throw && Throw->IsThrowPoseActive();
	// So does going down, getting up, crawling on the forearms and passing a wall: it takes the weight.
	const bool bHandOnGround = IsVaultShown() || bCrawlsLow || Stance == static_cast<int32>(EStance::LyingDown) || Stance == static_cast<int32>(EStance::GettingUp);
	const bool bHandIsBusy = bThrowing || AreHandsBusy(Held, bChangingWeapon);
	bTakesGripBack = !bHandIsBusy && (bCrawlsLow || (bTakesGripBack && LeftHandIKAlpha < 0.99f));
	LeftHandIKAlpha = FMath::FInterpTo(LeftHandIKAlpha, bHandIsBusy || bHandOnGround ? 0.f : 1.f, DeltaSeconds,
		bHandOnGround || bTakesGripBack ? LetGoInterpSpeed : (bThrowing ? LeftHandIKInterpSpeed * 2.f : LeftHandIKInterpSpeed));
	LeftArmWeaponWeight = FMath::FInterpTo(LeftArmWeaponWeight, bChangingWeapon ? 0.f : 1.f, DeltaSeconds, LeftHandIKInterpSpeed);
	LeftArmLayerWeight = LeftArmWeaponWeight * UpperBodyWeight;
	const USkeletalMeshComponent* Body = GetSkelMeshComponent();
	// With no weapon in hand the last grip stays, so the hand leaves it from where it was.
	if (Held && Body && HoldStyleLeftHandGrips.IsValidIndex(HoldStyleIndex))
	{
		// Off the grip, the hand can take the new weapon's grip at once; on it, it slides there.
		const FVector Grip = HoldStyleLeftHandGrips[HoldStyleIndex] + Held->GetLeftHandShift(*Body);
		LeftHandGrip = bWasOnGrip ? FMath::VInterpTo(LeftHandGrip, Grip, DeltaSeconds, LeftHandIKInterpSpeed) : Grip;
	}

	FTransform Hand;
	FVector Elbow = FVector::ZeroVector;
	RightHandReachAlpha = Carry ? Carry->GetHandReach(Hand, Elbow) : 0.f;
	if (RightHandReachAlpha > 0.f)
	{
		RightHandReachLocation = Hand.GetLocation();
		RightHandReachRotation = Hand.Rotator();
		RightElbowReachHint = Elbow;
	}
}

bool UIronveilAnimInstance::AreHandsBusy(const AIronveilWeapon* Held, bool bChangingWeapon) const
{
	if (bChangingWeapon || !Held)
	{
		return true;
	}
	const UWeaponDefinition* Definition = Held ? Held->GetDefinition() : nullptr;
	const UAnimMontage* Playing = GetCurrentActiveMontage();
	return Playing && Definition && Playing == Definition->Presentation.ReloadMontage.Get();
}
