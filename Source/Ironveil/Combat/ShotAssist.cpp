#include "Combat/ShotAssist.h"

#include "Characters/IronveilCharacter.h"
#include "CollisionQueryParams.h"
#include "Core/IronveilCollision.h"
#include "Core/IronveilLog.h"
#include "Core/IronveilSettings.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Player/IronveilPlayerState.h"

namespace
{
	TAutoConsoleVariable<int32> CVarShotAssist(
		TEXT("ironveil.ShotAssist"),
		1,
		TEXT("1 (default): shot assistance as configured in Project Settings > Ironveil. 0: off, for comparison tests. Read where shots are resolved (the server) and predicted (the shooter)."),
		ECVF_Cheat);

#if ENABLE_DRAW_DEBUG
	TAutoConsoleVariable<int32> CVarDrawShotAssist(
		TEXT("ironveil.DrawShotAssist"),
		0,
		TEXT("1: draw each bent shot for a few seconds: the aim (red), the bent shot (green) and the torso point it bent toward."),
		ECVF_Cheat);
#endif

	/** Only the best few candidates get a line-of-sight trace; the rest are further from the crosshair anyway. */
	constexpr int32 MaxSightChecks = 3;
	/** Nearness to the crosshair decides the ranking; this much of it is range, so the nearer enemy wins a near-tie. */
	constexpr float RangeRankWeight = 0.2f;
	/** The remembered enemy's rank is multiplied by this: it keeps the pull unless another is clearly nearer the crosshair. */
	constexpr float StickyRankFactor = 0.6f;
	/** How far past the torso the "would it hit anyway" trace reaches. */
	constexpr float AimCheckOvershoot = 200.f;

	struct FCandidate
	{
		FAssistTarget Target;
		float Rank = 0.f;
	};

	/** The point of segment Low-High nearest the line through Origin along Direction (a unit vector). */
	FVector ClosestPointOnSegmentToLine(const FVector& Low, const FVector& High, const FVector& Origin, const FVector& Direction)
	{
		const FVector Segment = High - Low;
		const FVector FromOrigin = Low - Origin;
		const double A = Segment | Segment;
		const double B = Segment | Direction;
		const double D = Segment | FromOrigin;
		const double E = Direction | FromOrigin;
		const double Denominator = A - B * B;
		const double T = Denominator > UE_KINDA_SMALL_NUMBER ? FMath::Clamp((B * E - D) / Denominator, 0.0, 1.0) : 0.0;
		return Low + Segment * T;
	}

	/** The first thing a shot from Origin to the torso point would hit is the target itself: no wall, no one else. */
	bool IsInSight(UWorld& World, const AIronveilCharacter& Shooter, const FVector& Origin, const FAssistTarget& Target)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilShotAssistSight), /*bTraceComplex*/ false, &Shooter);
		FHitResult Hit;
		return World.LineTraceSingleByChannel(Hit, Origin, Target.Point, IronveilCollision::Weapon, Params) && Hit.GetActor() == Target.Enemy;
	}

	/** The unassisted shot hits the target already, anywhere on it: a headshot is never pulled down to the body. */
	bool AimAlreadyHits(UWorld& World, const AIronveilCharacter& Shooter, const FVector& Origin, const FVector& Aim, const FAssistTarget& Target)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilShotAssistAim), /*bTraceComplex*/ false, &Shooter);
		FHitResult Hit;
		const FVector End = Origin + Aim * (Target.Distance + AimCheckOvershoot);
		return World.LineTraceSingleByChannel(Hit, Origin, End, IronveilCollision::Weapon, Params) && Hit.GetActor() == Target.Enemy;
	}

	/** The share of the pull at Fraction of the way out to the cone's edge: all of it, then easing to none over the smoothed band. */
	float EdgeFalloff(float Fraction, float Smoothing)
	{
		if (Smoothing <= UE_KINDA_SMALL_NUMBER)
		{
			return Fraction < 1.f ? 1.f : 0.f;
		}
		return 1.f - FMath::SmoothStep(1.f - Smoothing, 1.f, Fraction);
	}

	/** The share of the pull at Distance: all of it up to FullRange, easing to none at MaxRange. */
	float RangeFalloff(float Distance, float FullRange, float MaxRange)
	{
		if (Distance <= FullRange)
		{
			return 1.f;
		}
		return 1.f - FMath::SmoothStep(FullRange, FMath::Max(MaxRange, FullRange + 1.f), Distance);
	}
}

bool IronveilShotAssist::IsOn()
{
	return GetDefault<UIronveilSettings>()->ShotAssist.bEnabled && CVarShotAssist.GetValueOnGameThread() != 0;
}

float IronveilShotAssist::GetEdgeShare(const FAssistTarget& Target)
{
	return EdgeFalloff(Target.Angle / Target.Cone, GetDefault<UIronveilSettings>()->ShotAssist.EdgeSmoothing);
}

float IronveilShotAssist::GetRangeShare(const FAssistTarget& Target, float WeaponRange)
{
	const FShotAssistSettings& Settings = GetDefault<UIronveilSettings>()->ShotAssist;
	return RangeFalloff(Target.Distance, Settings.FullStrengthRange, FMath::Min(Settings.MaxRange, WeaponRange));
}

bool IronveilShotAssist::FindTarget(const AIronveilCharacter& Shooter, const FVector& Eyes, const FVector& Origin, const FVector& Aim,
	float WeaponRange, float MaxAngle, FShotAssistMemory& InOutMemory, FAssistTarget& Out)
{
	const FShotAssistSettings& Settings = GetDefault<UIronveilSettings>()->ShotAssist;
	UWorld* World = Shooter.GetWorld();
	const float Range = FMath::Min(Settings.MaxRange, WeaponRange);
	const double Now = World->GetTimeSeconds();
	const bool bRemembers = Now - InOutMemory.LastTime <= Settings.StickySeconds;

	// Every living enemy whose torso is inside the capture cone: wide up close, narrowing to CaptureRadius at range.
	TArray<FCandidate, TInlineAllocator<8>> Candidates;
	for (TActorIterator<AIronveilCharacter> It(World); It; ++It)
	{
		const AIronveilCharacter* Enemy = *It;
		if (Enemy == &Shooter || !Enemy->IsAlive() || !AIronveilPlayerState::AreHostile(&Shooter, Enemy))
		{
			continue;
		}
		FVector TorsoLow;
		FVector TorsoHigh;
		Enemy->GetTorsoLine(TorsoLow, TorsoHigh);

		FCandidate Candidate;
		FAssistTarget& Target = Candidate.Target;
		Target.Enemy = Enemy;
		if (Settings.bHeadPull)
		{
			// The body as one line from the hips up through the chest to the head: a miss that passes nearest the line
			// above the top of the chest (over the shoulders, beside the neck) goes to the head's middle.
			const FVector Head = Enemy->GetHeadCentre();
			const FVector Body = Head - TorsoLow;
			const double BodySquared = FMath::Max(Body.SizeSquared(), 1.0);
			const FVector Nearest = ClosestPointOnSegmentToLine(TorsoLow, Head, Origin, Aim);
			const double NearestShare = ((Nearest - TorsoLow) | Body) / BodySquared;
			const double ChestTopShare = ((TorsoHigh - TorsoLow) | Body) / BodySquared;
			Target.Point = NearestShare > ChestTopShare ? Head : Nearest;
		}
		else
		{
			Target.Point = ClosestPointOnSegmentToLine(TorsoLow, TorsoHigh, Origin, Aim);
		}
		const FVector ToPoint = Target.Point - Origin;
		Target.Distance = ToPoint.Size();
		const double Along = ToPoint | Aim;
		if (Target.Distance < 1.f || Target.Distance > Range || Along <= 0.0)
		{
			continue;
		}
		Target.Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Along / Target.Distance, -1.0, 1.0)));
		Target.Cone = FMath::Min(MaxAngle, FMath::RadiansToDegrees(FMath::Atan2(Settings.CaptureRadius, Target.Distance)));
		if (Target.Angle >= Target.Cone)
		{
			continue;
		}
		Candidate.Rank = Target.Angle / Target.Cone + RangeRankWeight * Target.Distance / Range;
		if (bRemembers && InOutMemory.LastTarget.Get() == Enemy)
		{
			Candidate.Rank *= StickyRankFactor;
		}
		Candidates.Add(Candidate);
	}
	Candidates.Sort([](const FCandidate& A, const FCandidate& B) { return A.Rank < B.Rank; });

	for (int32 Index = 0; Index < FMath::Min(Candidates.Num(), MaxSightChecks); ++Index)
	{
		const FAssistTarget& Target = Candidates[Index].Target;
		if (!IsInSight(*World, Shooter, Eyes, Target))
		{
			UE_LOG(LogIronveil, VeryVerbose, TEXT("Shot assist: %s is in the cone but not in sight."), *GetNameSafe(Target.Enemy));
			continue;
		}
		InOutMemory.LastTarget = Target.Enemy;
		InOutMemory.LastTime = Now;
		Out = Target;
		return true;
	}
	return false;
}

FVector IronveilShotAssist::BendAim(const AIronveilCharacter& Shooter, const FVector& Origin, const FVector& Aim, float WeaponRange,
	float WeaponScale, FShotAssistMemory& InOutMemory)
{
	const FShotAssistSettings& Settings = GetDefault<UIronveilSettings>()->ShotAssist;
	UWorld* World = Shooter.GetWorld();
	const FVector AimDirection = Aim.GetSafeNormal();
	FAssistTarget Target;
	if (!World || !IsOn() || WeaponScale <= 0.f || AimDirection.IsNearlyZero()
		|| !FindTarget(Shooter, Origin, Origin, AimDirection, WeaponRange, Settings.MaxAngle, InOutMemory, Target))
	{
		return Aim;
	}
	if (AimAlreadyHits(*World, Shooter, Origin, AimDirection, Target))
	{
		UE_LOG(LogIronveil, VeryVerbose, TEXT("Shot assist: %s's shot already hits %s; not bent."), *Shooter.GetName(), *GetNameSafe(Target.Enemy));
		return Aim;
	}

	const float Pull = FMath::Clamp(Settings.Strength * WeaponScale, 0.f, 1.f) * GetEdgeShare(Target) * GetRangeShare(Target, WeaponRange);
	const float Correction = FMath::Min(Target.Angle * Pull, Settings.MaxCorrection);
	if (Correction <= UE_KINDA_SMALL_NUMBER)
	{
		return Aim;
	}
	const FVector TargetDirection = (Target.Point - Origin) / Target.Distance;
	const FQuat FullTurn = FQuat::FindBetweenNormals(AimDirection, TargetDirection);
	const FVector Bent = FQuat::Slerp(FQuat::Identity, FullTurn, Correction / Target.Angle).RotateVector(AimDirection);
	UE_LOG(LogIronveil, VeryVerbose, TEXT("Shot assist: %s's shot bent %.2f of %.2f deg toward %s at %.0f cm (cone %.2f deg)."),
		*Shooter.GetName(), Correction, Target.Angle, *GetNameSafe(Target.Enemy), Target.Distance, Target.Cone);
#if ENABLE_DRAW_DEBUG
	if (CVarDrawShotAssist.GetValueOnGameThread() != 0)
	{
		DrawDebugLine(World, Origin, Origin + AimDirection * Target.Distance, FColor::Red, false, 3.f, 0, 0.5f);
		DrawDebugLine(World, Origin, Origin + Bent * Target.Distance, FColor::Green, false, 3.f, 0, 0.5f);
		DrawDebugPoint(World, Target.Point, 8.f, FColor::Yellow, false, 3.f);
	}
#endif
	return Bent * Aim.Size();
}
