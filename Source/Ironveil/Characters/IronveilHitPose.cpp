#include "Characters/IronveilHitPose.h"

#include "Characters/IronveilAnimInstance.h"
#include "Characters/IronveilHitPlaces.h"

namespace
{
	using FTimes = UIronveilAnimInstance;

	/** How long the graph eases between its clips (IronveilContentCommandlet), where the anim instance does not say. */
	constexpr float HoldStyleEase = 0.25f;
	constexpr float AirEase = 0.07f;
	constexpr float StanceEase = 0.07f;
	constexpr float CrouchEase = 0.1f;
	constexpr float WeaponLowLyingEase = 0.1f;
	constexpr float WeaponUpEase = 0.05f;
}

void FIronveilHitPose::Update(const FIronveilHitStyle& Style, const FInput& Input, float DeltaSeconds)
{
	const EClip ClipBefore = Clip;
	const bool bHeldUpBefore = bHeldUp;
	UpdateStance(Input, DeltaSeconds);
	UpdateAir(Input, DeltaSeconds);
	UpdateRun(Input, DeltaSeconds);
	Clip = FindClip(Input);
	bHeldUp = Input.bFacesView;

	const FVector3f Now = FindSkull(Style, Input);
	const bool bOtherStyle = StyleName != Style.Name;
	StyleName = Style.Name;
	if (bPlaced && (bOtherStyle || Clip != ClipBefore || bHeldUp != bHeldUpBefore))
	{
		EasedFrom = Skull - Now;
		EaseSeconds = bOtherStyle ? HoldStyleEase : GetEase(ClipBefore);
		EaseLeft = EaseSeconds;
	}
	EaseLeft = FMath::Max(EaseLeft - DeltaSeconds, 0.f);
	Skull = EaseLeft > 0.f ? Now + EasedFrom * (EaseLeft / EaseSeconds) : Now;

	const FIronveilHitPath& Way = Clip == EClip::Vault ? Style.Vault : Clip == EClip::GetUp ? Style.GetUp : Style.LieDown;
	// Lying is where the way down ends.
	const float Time = Clip == EClip::Vault ? VaultTime : Clip == EClip::Lie ? Way.Seconds : StanceTime;
	Neck = Way.At(Way.Neck, Time);
	Hips = Way.At(Way.Hips, Time);
	bPlaced = true;
}

bool FIronveilHitPose::GetTrunk(FVector& OutNeck, FVector& OutHips) const
{
	OutNeck = FVector(Neck);
	OutHips = FVector(Hips);
	return bPlaced && (Clip == EClip::Vault || Clip == EClip::LieDown || Clip == EClip::GetUp);
}

const TCHAR* FIronveilHitPose::GetClipName() const
{
	static const TCHAR* const Names[] = { TEXT("fight"), TEXT("run"), TEXT("ready"), TEXT("settle"), TEXT("crouch"), TEXT("lie"), TEXT("crawl low"), TEXT("lie down"), TEXT("get up"), TEXT("air"), TEXT("vault") };
	static_assert(UE_ARRAY_COUNT(Names) == static_cast<int32>(EClip::Count));
	return Names[static_cast<int32>(Clip)];
}

void FIronveilHitPose::UpdateStance(const FInput& Input, float DeltaSeconds)
{
	const bool bHalfWay = bGoesDown || bGetsUp;
	const bool bChanges = bPlaced && Input.bLies != bDown;
	bDown = Input.bLies;
	StanceTime += DeltaSeconds;
	if (bChanges)
	{
		const float Done = bHalfWay ? FMath::Clamp(StanceTime / (bGoesDown ? FTimes::LieDownSeconds : FTimes::GetUpSeconds), 0.f, 1.f) : 1.f;
		// Changing one's mind half way, back from where the body is.
		StanceTime = bHalfWay ? (1.f - Done) * (Input.bLies ? FTimes::LieDownSeconds : FTimes::GetUpSeconds)
			: Input.bLies && Clip == EClip::Crouch ? FTimes::LieDownFromKnees : 0.f;
		bGoesDown = Input.bLies;
		bGetsUp = !Input.bLies;
	}
	else if (bGoesDown)
	{
		bGoesDown = StanceTime < FTimes::LieDownSeconds;
	}
	else if (bGetsUp)
	{
		bGetsUp = StanceTime < (Input.bCrouched ? FTimes::GetUpToCrouch : Input.Speed > FTimes::StopFrom ? FTimes::GetUpToRun : FTimes::GetUpSeconds);
	}
	bCrawlsLow = Input.bLies && !bGoesDown && !Input.bFights && Input.Speed > (bCrawlsLow ? FTimes::CrawlsLowUntil : FTimes::CrawlsLowFrom);
}

void FIronveilHitPose::UpdateAir(const FInput& Input, float DeltaSeconds)
{
	const bool bWasInAir = bInAir;
	bInAir = Input.bFalls || Input.bGoesOver;
	bLanded = bWasInAir && !bInAir && DownSpeed > FTimes::LandedFrom;
	VaultTime = Input.bGoesOver ? Input.VaultTime : 0.f;
	const bool bFellOn = bFallsOn;
	bFallsOn = false;
	if (!bInAir)
	{
		return;
	}
	DownSpeed = -Input.Up;
	if (Input.bGoesOver)
	{
		bWasOver = true;
		bJumped = false;
		return;
	}
	const bool bBegins = !bWasInAir || bWasOver;
	const bool bWasJumped = bJumped && bWasInAir;
	bJumped = bWasJumped || Input.Up > FTimes::JumpedFrom;
	AirTime = bJumped ? FMath::GetMappedRangeValueClamped(FVector2f(FTimes::AirClipUp, -FTimes::AirClipDown), FVector2f(0.f, 1.f), Input.Up) : 1.f;
	if (bBegins || bJumped != bWasJumped)
	{
		bLeaps = Input.bRunsFree && !Input.bCrouched && Input.Speed > FTimes::LeapsFrom;
	}
	bFallsOn = AirTime >= 1.f;
	FallTime = bFallsOn && bFellOn ? FTimes::GetFallTime(FallTime, DeltaSeconds) : 0.f;
	bWasOver = false;
}

void FIronveilHitPose::UpdateRun(const FInput& Input, float DeltaSeconds)
{
	const bool bStands = !bInAir && !Input.bCrouched && !Input.bLies;
	if (bSettles)
	{
		SettleTime += DeltaSeconds;
		const bool bStop = SettleTime < FTimes::LandFrom;
		const bool bPlays = bStop ? !Input.bFacesView && (SettleTime < FTimes::StopSeconds || Input.bRunsFree) : SettleTime < FTimes::LandFrom + FTimes::LandSeconds;
		SettleTime = bStop ? FMath::Min(SettleTime, FTimes::StopSeconds) : SettleTime;
		bSettles = bStands && Input.bLetsGo && bPlays;
	}
	else if (bStands && Clip == EClip::Run && !Input.bFacesView && Input.bLetsGo && Input.CarriedSpeed > FTimes::StopFrom)
	{
		bSettles = true;
		SettleTime = 0.f;
	}
	else if (bStands && bLanded && Input.Speed < FTimes::LandedStanding)
	{
		bSettles = true;
		SettleTime = FTimes::LandFrom;
	}

	RunSpeed = Input.bLetsGo ? Input.Speed : FMath::Max(Input.Speed, RunSpeed - FTimes::RunPoseSlowing * DeltaSeconds);
	LandedFor = FMath::Max(LandedFor - DeltaSeconds, 0.f);
	if (bLanded)
	{
		const FVector2f Dip = bWasOver ? FVector2f(FTimes::LandedDipSeconds, FTimes::VaultLandedDip) : FTimes::GetLandedDip(DownSpeed);
		LandedFor = Dip.X;
		LandedKnees = Dip.Y;
	}
	Knees = FMath::FInterpConstantTo(Knees, FMath::Max(LandedFor > 0.f ? LandedKnees : 0.f, Input.Push * FTimes::PushDip), DeltaSeconds, FTimes::RunDipSpeed);
}

FIronveilHitPose::EClip FIronveilHitPose::FindClip(const FInput& Input) const
{
	if (bInAir)
	{
		return Input.bGoesOver ? EClip::Vault : EClip::Air;
	}
	if (bGoesDown || bGetsUp)
	{
		return bGoesDown ? EClip::LieDown : EClip::GetUp;
	}
	if (Input.bLies)
	{
		return bCrawlsLow ? EClip::CrawlLow : EClip::Lie;
	}
	if (Input.bCrouched)
	{
		return EClip::Crouch;
	}
	return bSettles ? EClip::Settle : Input.bFacesView ? EClip::Fight : Input.bRunsFree ? EClip::Run : EClip::Ready;
}

FVector3f FIronveilHitPose::FindSkull(const FIronveilHitStyle& Style, const FInput& Input) const
{
	// Under a raised weapon the head goes up and down with the view as it does standing.
	auto Along = [this, &Style, &Input](const FIronveilHitPath& Path, float Time)
	{
		return Input.bFacesView && !Path.HeldUp.IsEmpty() ? Path.At(Path.HeldUp, Time) + Style.Standing.At(Input.Pitch, 0.f, 0.f) - Style.Standing.At(0.f, 0.f, 0.f)
			: Path.At(Path.Skull, Time);
	};
	switch (Clip)
	{
	case EClip::Fight:
		return Style.Standing.At(Input.Pitch, RunSpeed, Input.Direction);
	case EClip::Run:
		return Style.RunAt(RunSpeed, Knees);
	case EClip::Settle:
		return Along(Style.Settle, SettleTime);
	case EClip::Crouch:
		return Style.Crouched.At(Input.Pitch, Input.Speed, Input.Direction);
	case EClip::Lie:
		return Style.Lying.At(0.f, Input.Speed, Input.Direction);
	case EClip::CrawlLow:
		return Style.CrawlingLow.At(0.f, Input.Speed, Input.Direction);
	case EClip::LieDown:
		return Along(Style.LieDown, StanceTime);
	case EClip::GetUp:
		return Along(Style.GetUp, StanceTime);
	case EClip::Air:
		return bFallsOn ? Along(bLeaps ? Style.LeapFall : Style.Fall, FallTime) : Along(bLeaps ? Style.Leap : Style.Air, AirTime);
	case EClip::Vault:
		return Along(Style.Vault, VaultTime);
	default:
		return Style.Ready;
	}
}

float FIronveilHitPose::GetEase(EClip From) const
{
	auto Either = [this, From](EClip One) { return Clip == One || From == One; };
	if (Clip == From)
	{
		return bHeldUp ? WeaponUpEase : FTimes::WeaponDownSeconds;
	}
	if (Either(EClip::Air) || Either(EClip::Vault))
	{
		return AirEase;
	}
	if (Clip == EClip::CrawlLow || From == EClip::CrawlLow)
	{
		return Clip == EClip::CrawlLow ? WeaponLowLyingEase : WeaponUpEase;
	}
	if (Either(EClip::Lie) || Either(EClip::LieDown) || Either(EClip::GetUp))
	{
		return StanceEase;
	}
	if (Either(EClip::Crouch))
	{
		return CrouchEase;
	}
	return Clip == EClip::Fight ? WeaponUpEase : Clip == EClip::Ready ? FTimes::WeaponDownSeconds : Clip == EClip::Settle ? FTimes::SettleEaseSeconds : FTimes::LegsEaseSeconds;
}
