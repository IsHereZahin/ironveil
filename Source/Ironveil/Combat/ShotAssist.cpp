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
		const AIronveilCharacter* Target = nullptr;
		/** The point of the torso nearest the aim line: the bend goes the shortest way onto the body. */
		FVector Point = FVector::ZeroVector;
		float Distance = 0.f;
		float Angle = 0.f;
		float Cone = 0.f;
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
	bool IsInSight(UWorld& World, const AIronveilCharacter& Shooter, const FVector& Origin, const FCandidate& Candidate)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilShotAssistSight), /*bTraceComplex*/ false, &Shooter);
		FHitResult Hit;
		return World.LineTraceSingleByChannel(Hit, Origin, Candidate.Point, IronveilCollision::Weapon, Params) && Hit.GetActor() == Candidate.Target;
	}

	/** The unassisted shot hits the target already, anywhere on it: a headshot is never pulled down to the body. */
	bool AimAlreadyHits(UWorld& World, const AIronveilCharacter& Shooter, const FVector& Origin, const FVector& Aim, const FCandidate& Candidate)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilShotAssistAim), /*bTraceComplex*/ false, &Shooter);
		FHitResult Hit;
		const FVector End = Origin + Aim * (Candidate.Distance + AimCheckOvershoot);
		return World.LineTraceSingleByChannel(Hit, Origin, End, IronveilCollision::Weapon, Params) && Hit.GetActor() == Candidate.Target;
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

FVector IronveilShotAssist::BendAim(const AIronveilCharacter& Shooter, const FVector& Origin, const FVector& Aim, float WeaponRange,
	float WeaponScale, FShotAssistMemory& InOutMemory)
{
	const FShotAssistSettings& Settings = GetDefault<UIronveilSettings>()->ShotAssist;
	UWorld* World = Shooter.GetWorld();
	const FVector AimDirection = Aim.GetSafeNormal();
	if (!World || !Settings.bEnabled || CVarShotAssist.GetValueOnGameThread() == 0 || WeaponScale <= 0.f || AimDirection.IsNearlyZero())
	{
		return Aim;
	}

	const float Range = FMath::Min(Settings.MaxRange, WeaponRange);
	const double Now = World->GetTimeSeconds();
	const bool bRemembers = Now - InOutMemory.LastTime <= Settings.StickySeconds;

	// Every living enemy whose torso is inside the capture cone: wide up close, narrowing to CaptureRadius at range.
	TArray<FCandidate, TInlineAllocator<8>> Candidates;
	for (TActorIterator<AIronveilCharacter> It(World); It; ++It)
	{
		const AIronveilCharacter* Target = *It;
		if (Target == &Shooter || !Target->IsAlive() || !AIronveilPlayerState::AreHostile(&Shooter, Target))
		{
			continue;
		}
		FVector TorsoLow;
		FVector TorsoHigh;
		Target->GetTorsoLine(TorsoLow, TorsoHigh);

		FCandidate Candidate;
		Candidate.Target = Target;
		if (Settings.bHeadPull)
		{
			// The body as one line from the hips up through the chest to the head: a miss that passes nearest the line
			// above the top of the chest (over the shoulders, beside the neck) goes to the head's middle.
			const FVector Head = Target->GetHeadCentre();
			const FVector Body = Head - TorsoLow;
			const double BodySquared = FMath::Max(Body.SizeSquared(), 1.0);
			const FVector Nearest = ClosestPointOnSegmentToLine(TorsoLow, Head, Origin, AimDirection);
			const double NearestShare = ((Nearest - TorsoLow) | Body) / BodySquared;
			const double ChestTopShare = ((TorsoHigh - TorsoLow) | Body) / BodySquared;
			Candidate.Point = NearestShare > ChestTopShare ? Head : Nearest;
		}
		else
		{
			Candidate.Point = ClosestPointOnSegmentToLine(TorsoLow, TorsoHigh, Origin, AimDirection);
		}
		const FVector ToPoint = Candidate.Point - Origin;
		Candidate.Distance = ToPoint.Size();
		const double Along = ToPoint | AimDirection;
		if (Candidate.Distance < 1.f || Candidate.Distance > Range || Along <= 0.0)
		{
			continue;
		}
		Candidate.Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Along / Candidate.Distance, -1.0, 1.0)));
		Candidate.Cone = FMath::Min(Settings.MaxAngle, FMath::RadiansToDegrees(FMath::Atan2(Settings.CaptureRadius, Candidate.Distance)));
		if (Candidate.Angle >= Candidate.Cone)
		{
			continue;
		}
		Candidate.Rank = Candidate.Angle / Candidate.Cone + RangeRankWeight * Candidate.Distance / Range;
		if (bRemembers && InOutMemory.LastTarget.Get() == Target)
		{
			Candidate.Rank *= StickyRankFactor;
		}
		Candidates.Add(Candidate);
	}
	Candidates.Sort([](const FCandidate& A, const FCandidate& B) { return A.Rank < B.Rank; });

	for (int32 Index = 0; Index < FMath::Min(Candidates.Num(), MaxSightChecks); ++Index)
	{
		const FCandidate& Candidate = Candidates[Index];
		if (!IsInSight(*World, Shooter, Origin, Candidate))
		{
			UE_LOG(LogIronveil, VeryVerbose, TEXT("Shot assist: %s is in the cone but not in sight."), *GetNameSafe(Candidate.Target));
			continue;
		}
		InOutMemory.LastTarget = Candidate.Target;
		InOutMemory.LastTime = Now;
		if (AimAlreadyHits(*World, Shooter, Origin, AimDirection, Candidate))
		{
			UE_LOG(LogIronveil, VeryVerbose, TEXT("Shot assist: %s's shot already hits %s; not bent."), *Shooter.GetName(), *GetNameSafe(Candidate.Target));
			return Aim;
		}

		const float Pull = FMath::Clamp(Settings.Strength * WeaponScale, 0.f, 1.f)
			* EdgeFalloff(Candidate.Angle / Candidate.Cone, Settings.EdgeSmoothing)
			* RangeFalloff(Candidate.Distance, Settings.FullStrengthRange, Range);
		const float Correction = FMath::Min(Candidate.Angle * Pull, Settings.MaxCorrection);
		if (Correction <= UE_KINDA_SMALL_NUMBER)
		{
			return Aim;
		}
		const FVector TargetDirection = (Candidate.Point - Origin) / Candidate.Distance;
		const FQuat FullTurn = FQuat::FindBetweenNormals(AimDirection, TargetDirection);
		const FVector Bent = FQuat::Slerp(FQuat::Identity, FullTurn, Correction / Candidate.Angle).RotateVector(AimDirection);
		UE_LOG(LogIronveil, VeryVerbose, TEXT("Shot assist: %s's shot bent %.2f of %.2f deg toward %s at %.0f cm (cone %.2f deg)."),
			*Shooter.GetName(), Correction, Candidate.Angle, *GetNameSafe(Candidate.Target), Candidate.Distance, Candidate.Cone);
#if ENABLE_DRAW_DEBUG
		if (CVarDrawShotAssist.GetValueOnGameThread() != 0)
		{
			DrawDebugLine(World, Origin, Origin + AimDirection * Candidate.Distance, FColor::Red, false, 3.f, 0, 0.5f);
			DrawDebugLine(World, Origin, Origin + Bent * Candidate.Distance, FColor::Green, false, 3.f, 0, 0.5f);
			DrawDebugPoint(World, Candidate.Point, 8.f, FColor::Yellow, false, 3.f);
		}
#endif
		return Bent * Aim.Size();
	}
	return Aim;
}
