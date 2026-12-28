#include "Drop/IronveilDropView.h"

#include "Engine/World.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "UObject/SoftObjectPath.h"

namespace
{
	/**
	 * From round the plane to behind the body: most of the way in the first two pictures, so the button is felt at once, and
	 * the rest eased. A cut there lost the eye its place (drop gate 2, 2026-12-27).
	 */
	constexpr float GoesOverSeconds = 0.18f;
	/** Looked at from farther round than this off its flight (degrees), the way over would lead through the plane: there it stays a cut. */
	constexpr float GoesOverWithin = 110.f;

	/**
	 * The arm draws back while the bundle runs up on its lines, or the opening is lost over the picture's upper edge. By the
	 * clock from the frame of the press, fast at first: easing toward its length it had come little more than halfway by then.
	 */
	constexpr float DrawBackSeconds = 0.3f;

	/**
	 * From the landing to the shoulder (seconds). A body that lands at a run falls from 14 to 6 m/s within two pictures: the
	 * eye brought in by a curve of half a second fell with it, to 12 m/s, and then rushed on at 23 (2026-12-25). With the 8 m/s
	 * the body loses for a start, and slowing evenly, the 5.6 m take this long.
	 */
	constexpr float ComesInSeconds = 1.4f;
	/** A player who aims or shoots has the shoulder's view so soon. */
	constexpr float HurriedSeconds = 0.4f;
	/** For so long after the first touch of the ground the speed the body loses is the landing's, not the player's own doing. */
	constexpr float LandingTakes = 0.2f;
	/** Never faster than the fastest canopy: a body the server puts somewhere else has not lost that speed. */
	constexpr float ComesInMost = 1500.f;
	/** Where the body lost none, the eye sets off by itself, gathering speed so quickly (cm/s in a second). */
	constexpr float ComesInGathers = 2500.f;
	/** Of its way in, so much leads over the ground at the least: from straight over the body it can take no speed along. */
	constexpr double ComesInLevel = 0.3;

	/**
	 * The wing over its wearer (IronveilCanopyModel): an arc about the shoulders, 50 degrees to either side, its cloth from a
	 * little before them to far behind them. From the shoulders it so hides a strip of the sky, given as how far along the
	 * flight for each length away; and so far round from straight over them (degrees), a little more than the arc itself.
	 */
	const FVector2D WingAlong(-0.45, 0.22);
	const FVector2D WingRound(49.0, 53.0);
	/** Between its nose and its tail: past this the other way out is the nearer one, with some to spare or it would waver. */
	constexpr double WingMiddle = -0.11;
	constexpr double WingWaver = 0.08;
	/** That much rather the way out that takes the wearer up the picture: they hang low in it, and the other would lose them under its edge. */
	constexpr double WingUpward = 0.25;
	/**
	 * How quickly the eye gets out from behind it (per second), and never faster than so (cm/s). While the player looks round
	 * for themselves it hardly does, and only by and by again after that: their look must not be snatched at.
	 */
	constexpr float WingAsideRate = 10.f;
	constexpr float WingAsideMost = 700.f;
	constexpr float WingAsideOwnRate = 1.5f;
	constexpr float WingAsideWaits = 0.4f;

	/** The shake at its most (degrees), and the speeds it grows over (cm/s). */
	constexpr float ShakeMost = 0.3f;
	const FVector2f ShakeSpeeds(500.f, 5800.f);

	/** Two waves out of step, -1 to 1; their beats a second. */
	float ShakeWave(double Seconds, double Slow, double Fast)
	{
		return static_cast<float>(0.6 * FMath::Sin(UE_DOUBLE_TWO_PI * Slow * Seconds) + 0.4 * FMath::Sin(UE_DOUBLE_TWO_PI * Fast * Seconds));
	}
}

void FIronveilDropView::Leave(const FVector& Plane, const FRotator& View, const FVector& Flight)
{
	FromBody = Plane;
	bGoesOver = FMath::Abs(FRotator::NormalizeAxis(View.Yaw - Flight.ToOrientationRotator().Yaw)) < GoesOverWithin;
}

FVector FIronveilDropView::GetStillBehind(float Seconds, const FRotator& View, float Farther) const
{
	if (!bGoesOver || Seconds >= GoesOverSeconds)
	{
		return FVector::ZeroVector;
	}
	const double Left = FMath::Cube(1.0 - Seconds / GoesOverSeconds);
	return (FromBody - View.Vector() * Farther) * Left;
}

void FIronveilDropView::Open(float InArm, const FVector& InOffset)
{
	OpenedArm = InArm;
	OpenedOffset = InOffset;
	WingPast = 0.f;
	WingAside = FVector::ZeroVector;
	WingSide = 0;
}

bool FIronveilDropView::DrawBack(float Seconds, float& Arm, FVector& Offset) const
{
	if (Seconds >= DrawBackSeconds)
	{
		return false;
	}
	const float Share = 1.f - FMath::Square(1.f - Seconds / DrawBackSeconds);
	Arm = FMath::Lerp(OpenedArm, Arm, Share);
	Offset = FMath::Lerp(OpenedOffset, Offset, Share);
	return true;
}

void FIronveilDropView::NoteFlight(const FVector& Body, float DeltaSeconds)
{
	BodyWent = DeltaSeconds > 0.f ? (Body - BodyWas) / DeltaSeconds : FVector::ZeroVector;
	BodyWas = Body;
	ComesInFor = 0.f;
	CameIn = 0.f;
	ComesInAt = 0.f;
}

float FIronveilDropView::ComeIn(const FVector& Body, const FVector& Way, const FRotator& View, bool bHurried, float DeltaSeconds)
{
	const float Whole = static_cast<float>(Way.Size());
	if (DeltaSeconds <= 0.f || ComesInFor >= ComesInSeconds || Whole < 1.f)
	{
		CameIn = DeltaSeconds > 0.f ? 1.f : CameIn;
		return CameIn;
	}
	const FVector WentBefore = BodyWent;
	BodyWent = (Body - BodyWas) / DeltaSeconds;
	BodyWas = Body;
	const FVector Along = View.RotateVector(Way / Whole);
	const double Level = Along.Size2D();
	if (ComesInFor < LandingTakes && Level > ComesInLevel)
	{
		const double Lost = FVector::DotProduct(WentBefore - BodyWent, Along.GetSafeNormal2D()) / Level;
		ComesInAt = FMath::Clamp(ComesInAt + static_cast<float>(Lost), 0.f, ComesInMost);
	}
	if (bHurried)
	{
		ComesInFor = FMath::Max(ComesInFor, ComesInSeconds - HurriedSeconds);
	}
	// Slowing evenly it covers half of what its speed would take it: at the least so fast that it is there in time.
	const float Far = Whole * (1.f - CameIn);
	const float Least = 2.f * Far / FMath::Max(ComesInSeconds - ComesInFor, DeltaSeconds);
	ComesInAt = FMath::Max(ComesInAt, bHurried ? Least : FMath::Min(Least, ComesInAt + ComesInGathers * DeltaSeconds));
	ComesInFor += DeltaSeconds;
	const float Step = ComesInAt * DeltaSeconds;
	if (Step >= Far || ComesInFor >= ComesInSeconds)
	{
		ComesInFor = ComesInSeconds;
		CameIn = 1.f;
		return CameIn;
	}
	CameIn += Step / Whole;
	ComesInAt -= FMath::Min(FMath::Square(ComesInAt) / (2.f * Far) * DeltaSeconds, ComesInAt);
	return CameIn;
}

FVector FIronveilDropView::KeepWingAside(const FTransform& Wing, const FVector& Eye, const FRotator& View, float LookLeftFor, float DeltaSeconds)
{
	const FVector FromWearer = Wing.InverseTransformPositionNoScale(Eye);
	const double Out = FMath::Max(FMath::Sqrt(FMath::Square(FromWearer.Y) + FMath::Square(FromWearer.Z)), 1.0);
	const double Round = FMath::RadiansToDegrees(FMath::Atan2(FMath::Abs(FromWearer.Y), FromWearer.Z));
	const double Along = FromWearer.X / Out;
	const FVector Flight = Wing.GetUnitAxis(EAxis::X);
	double Want = 0.0;
	if (Round < WingRound.Y && Along > WingAlong.X && Along < WingAlong.Y)
	{
		const double Middle = WingMiddle + WingUpward * FVector::DotProduct(Flight, View.RotateVector(FVector::UpVector)) - WingSide * WingWaver;
		WingSide = Along > Middle ? 1 : -1;
		Want = ((WingSide > 0 ? WingAlong.Y : WingAlong.X) - Along) * Out * (1.0 - FMath::SmoothStep(WingRound.X, WingRound.Y, Round));
	}
	else
	{
		WingSide = 0;
	}
	const float Rate = FMath::Lerp(WingAsideOwnRate, WingAsideRate, FMath::Min(LookLeftFor / WingAsideWaits, 1.f));
	const float Step = FMath::FInterpTo(WingPast, static_cast<float>(Want), DeltaSeconds, Rate) - WingPast;
	WingPast += FMath::Clamp(Step, -WingAsideMost * DeltaSeconds, WingAsideMost * DeltaSeconds);
	WingAside = View.UnrotateVector(Flight * WingPast);
	return WingAside;
}

FRotator FIronveilDropView::GetShake(double Seconds, float Speed)
{
	const float Much = ShakeMost * FMath::SmoothStep(ShakeSpeeds.X, ShakeSpeeds.Y, Speed);
	return FRotator(ShakeWave(Seconds, 6.7, 10.9) * Much, ShakeWave(Seconds, 5.3, 9.1) * Much * 0.8f, ShakeWave(Seconds, 4.1, 7.3) * Much * 0.5f);
}

void FIronveilDropView::TellLeaves(UWorld& World, const FVector& Body, const FVector& Eye, const FRotator& View, bool bFollows)
{
	if (!bFollows && !bLeavesTold)
	{
		return;
	}
	// A leap (a spectator's next player, a new match) is no motion.
	constexpr double Leap = 300.0;
	const bool bFollowed = bLeavesTold && bFollows && FVector::DistSquared(Eye, ToldEye) < FMath::Square(Leap);
	// The eye goes round the body on its arm, a metre and more to the side in a tenth of a second: a shrub that bowed by that
	// to the picture dropped flat and sprang back (plant review 6). The plants follow it a breath later, and never so far behind
	// that one would still stand before the body after a flick.
	constexpr float BowsWithin = 0.12f;
	constexpr double MostLag = 60.0;
	const FVector Way = Body - Eye;
	const FVector WayWas = bFollowed ? ToldWay : Way;
	const FVector BowedWas = bFollowed ? BowedWay : Way;
	const FVector Lag = ((BowedWas - Way) * FMath::Exp(-World.GetDeltaSeconds() / BowsWithin)).GetClampedToMaxSize(MostLag);
	const FVector LagWas = BowedWas - WayWas;
	ToldEye = Eye;
	ToldWay = Way;
	BowedWay = Way + Lag;
	bLeavesTold = bFollows;
	if (!bLookedForSight)
	{
		bLookedForSight = true;
		Sight = Cast<UMaterialParameterCollection>(FSoftObjectPath(IronveilSight::Asset).TryLoad());
	}
	UMaterialParameterCollectionInstance* const Shown = Sight.IsValid() ? World.GetParameterCollectionInstance(Sight.Get()) : nullptr;
	if (Shown)
	{
		const FVector Seen = View.UnrotateVector(Way);
		Shown->SetVectorParameterValue(IronveilSight::Player,
			bFollows ? FLinearColor(static_cast<float>(Seen.Y), static_cast<float>(Seen.Z), static_cast<float>(FMath::Max(Seen.X, 1.0)), LeavesClear) : FLinearColor(0.f, 0.f, 0.f, 0.f));
		const float Followed = bFollows ? 1.f : 0.f;
		Shown->SetVectorParameterValue(IronveilSight::Way, FLinearColor(FVector4f(FVector3f(BowedWay), Followed)));
		Shown->SetVectorParameterValue(IronveilSight::WayWas, FLinearColor(FVector4f(FVector3f(BowedWas), Followed)));
		Shown->SetVectorParameterValue(IronveilSight::Lag, FLinearColor(FVector4f(FVector3f(Lag), 0.f)));
		Shown->SetVectorParameterValue(IronveilSight::LagWas, FLinearColor(FVector4f(FVector3f(LagWas), 0.f)));
	}
}
