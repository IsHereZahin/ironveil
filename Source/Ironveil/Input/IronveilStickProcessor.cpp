#include "Input/IronveilStickProcessor.h"

#include "Core/IronveilLog.h"
#include "CoreGlobals.h"

namespace
{
	/** Offsets smaller than this are ignored, so a resting thumb does not creep. */
	constexpr float StickDeadZone = 0.12f;
	/** From here out the stick runs at the stance's full speed; between the dead zone and here it walks. */
	constexpr float StickRunZone = 0.45f;
	/** The walk band's share of the stance's speed at its two ends (150 and 325 cm/s at a 600 run). */
	constexpr float StickWalkShareSlowest = 0.25f;
	constexpr float StickWalkShareFastest = 0.54f;

	/** Auto-sprint starts once the thumb has held this far out and this close to straight up for this long... */
	constexpr float AutoSprintStartDeflection = 0.85f;
	constexpr float AutoSprintStartDegrees = 50.f;
	constexpr double AutoSprintDelay = 0.08;
	/** ...and ends below this or past this, so a wobbling thumb does not flicker it on and off. */
	constexpr float AutoSprintKeepDeflection = 0.75f;
	constexpr float AutoSprintKeepDegrees = 60.f;
	/** Sprinting lowers the weapon, so none starts by itself this soon after a shot, the scope or a grenade. */
	constexpr double AutoSprintCombatCooldown = 0.8;

	const TCHAR* LexStickSprint(EIronveilStickSprint Sprint)
	{
		switch (Sprint)
		{
		case EIronveilStickSprint::Locked:  return TEXT("lock");
		case EIronveilStickSprint::Steered: return TEXT("steer");
		case EIronveilStickSprint::Auto:    return TEXT("auto");
		default:                            return TEXT("none");
		}
	}
}

float FIronveilStickProcessor::GetSpeedShare(float Deflection)
{
	if (Deflection < StickDeadZone)
	{
		return 0.f;
	}
	if (Deflection < StickRunZone)
	{
		// Careful steps over the first part of the throw, then a clear step up to the run.
		return FMath::Lerp(StickWalkShareSlowest, StickWalkShareFastest, (Deflection - StickDeadZone) / (StickRunZone - StickDeadZone));
	}
	return 1.f;
}

void FIronveilStickProcessor::SetSample(const FIronveilStickSample& NewSample)
{
	const bool bDown = NewSample.bHeld && !Sample.bHeld;
	const bool bLift = !NewSample.bHeld && Sample.bHeld;
	// A lift carries no position: the last held sample says whether the finger let go past the top.
	const bool bLockOnLift = bLift && Sample.bLockArmed;
	Sample = NewSample.bHeld ? NewSample : FIronveilStickSample();
	Sample.Deflection = Sample.Deflection.GetClampedToMaxSize(1.0);
	if (bDown)
	{
		// Paired with the move log's frame numbers: the body must answer in the frame the thumb lands.
		UE_LOG(LogIronveil, Verbose, TEXT("TouchStick|down|%llu|%.2f"), static_cast<uint64>(GFrameCounter), Sample.Deflection.Size());
		// Touching the stick takes a locked run back into the thumb's hands.
		SetSprint(EIronveilStickSprint::None);
	}
	else if (bLift)
	{
		UE_LOG(LogIronveil, Verbose, TEXT("TouchStick|up|%llu|%s"), static_cast<uint64>(GFrameCounter), bLockOnLift ? TEXT("lock") : TEXT("free"));
		// Any other lift ends the sprint the thumb was steering.
		SetSprint(bLockOnLift ? EIronveilStickSprint::Locked : EIronveilStickSprint::None);
	}
	if (bDown || bLift)
	{
		RimSince.Reset();
		bAutoSuppressed = false;
	}
}

FIronveilStickOutput FIronveilStickProcessor::Update(const FIronveilStickContext& Context)
{
	if (Context.bInCombat)
	{
		LastCombatTime = Context.Now;
	}
	UpdateAutoSprint(Context);

	FIronveilStickOutput Output;
	if (Sprint == EIronveilStickSprint::Locked)
	{
		Output.Move = FVector2D(0.f, 1.f);
		Output.bSprint = true;
		return Output;
	}
	const float Deflection = Sample.bHeld ? static_cast<float>(Sample.Deflection.Size()) : 0.f;
	if (Deflection < StickDeadZone)
	{
		// A thumb resting in the middle stands still, and a sprint the button asked for waits for it to steer again: a
		// sprint on the spot would only lower the weapon.
		return Output;
	}
	// A sprint goes at full speed wherever the thumb points; otherwise the curve picks a walk or a run.
	Output.bSprint = IsSprintRequested();
	const float Share = Output.bSprint ? 1.f : GetSpeedShare(Deflection);
	Output.Move = Sample.Deflection / Deflection * Share;
	return Output;
}

void FIronveilStickProcessor::UpdateAutoSprint(const FIronveilStickContext& Context)
{
	if (!IsAtRimTop(AutoSprintKeepDeflection, AutoSprintKeepDegrees))
	{
		// Off the rim's top: an automatic sprint ends, and the sprint button's "off" is forgotten.
		if (Sprint == EIronveilStickSprint::Auto)
		{
			SetSprint(EIronveilStickSprint::None);
		}
		RimSince.Reset();
		bAutoSuppressed = false;
		return;
	}
	const bool bCoolingDown = LastCombatTime.IsSet() && Context.Now - LastCombatTime.GetValue() < AutoSprintCombatCooldown;
	const bool bMayStart = Sprint == EIronveilStickSprint::None && !bAutoSuppressed && Context.bCanAutoSprint && !bCoolingDown
		&& IsAtRimTop(AutoSprintStartDeflection, AutoSprintStartDegrees);
	if (!bMayStart)
	{
		// The rest counts again from the moment it may start, so a run never begins the instant a shot or a heal ends.
		RimSince.Reset();
		return;
	}
	if (!RimSince.IsSet())
	{
		RimSince = Context.Now;
	}
	if (Context.Now - RimSince.GetValue() >= AutoSprintDelay)
	{
		SetSprint(EIronveilStickSprint::Auto);
	}
}

bool FIronveilStickProcessor::IsAtRimTop(float MinDeflection, float MaxDegrees) const
{
	if (!Sample.bHeld || Sample.Deflection.Size() < MinDeflection)
	{
		return false;
	}
	// The angle between the thumb's direction and straight up the screen (the camera's forward), to either side.
	const double DegreesOffForward = FMath::RadiansToDegrees(FMath::Atan2(FMath::Abs(Sample.Deflection.X), Sample.Deflection.Y));
	return DegreesOffForward <= MaxDegrees;
}

void FIronveilStickProcessor::ToggleSprint()
{
	if (Sprint == EIronveilStickSprint::Auto)
	{
		// The run began by itself a moment ago: whoever taps Run now means to run, and from here on keeps it off the rim's top as well.
		SetSprint(EIronveilStickSprint::Steered);
	}
	else if (IsSprintRequested())
	{
		// Turned off on purpose with the thumb still up: auto-sprint must not take it straight back.
		bAutoSuppressed = Sample.bHeld;
		SetSprint(EIronveilStickSprint::None);
	}
	else
	{
		SetSprint(Sample.bHeld ? EIronveilStickSprint::Steered : EIronveilStickSprint::Locked);
	}
	RimSince.Reset();
}

void FIronveilStickProcessor::CancelSprint()
{
	SetSprint(EIronveilStickSprint::None);
	RimSince.Reset();
}

void FIronveilStickProcessor::Reset()
{
	SetSprint(EIronveilStickSprint::None);
	Sample = FIronveilStickSample();
	RimSince.Reset();
	LastCombatTime.Reset();
	bAutoSuppressed = false;
}

void FIronveilStickProcessor::SetSprint(EIronveilStickSprint NewSprint)
{
	if (NewSprint != Sprint)
	{
		Sprint = NewSprint;
		UE_LOG(LogIronveil, Verbose, TEXT("TouchStick|sprint|%llu|%s"), static_cast<uint64>(GFrameCounter), LexStickSprint(NewSprint));
	}
}
