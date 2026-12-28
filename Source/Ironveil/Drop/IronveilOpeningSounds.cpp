#include "Drop/IronveilOpeningSounds.h"

#include "Components/AudioComponent.h"
#include "Core/IronveilLog.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "UObject/SoftObjectPath.h"
#include "World/IronveilAircraftBunker.h"

namespace IronveilOpeningSoundsDetail
{
	/** So far a sound may be from the clock before it is set right (seconds): less is not heard, and doing it is. */
	constexpr double OffBy = 0.25;
	/** Whoever comes later than this enters it in the middle, and softly, so that it does not click. */
	constexpr double LateFrom = 0.1;
	constexpr float EntersOver = 0.08f;
	constexpr float LeavesOver = 0.15f;

	/** The gate's leaves stand here on the way out, between their two rails (cm). */
	constexpr double GateX = -285.0;
	/** The engines are this far to each side, so the leaves uncover them for an ear a little at a time (cm). */
	constexpr double UncoverOver = 600.0;
	/** Over this stretch before and behind the gate what comes out of the hall is out (cm). */
	constexpr double ComesOutOver = 700.0;

	/** How free the way to the ear is, 0 to 1: with the gate shut, by an open gate that hides the engines still, and with them in sight in the hall. */
	constexpr double RoundTheLeaves = 0.4;
	constexpr double InSight = 0.72;
	/** What is left of the loudness and the pitches through the shut gate. */
	constexpr double ShutLoudness = 0.22;
	constexpr double ShutHighCut = 420.0;
	constexpr double OpenHighCut = 20000.0;
	/** The hall doubles what is as low as its own notes. */
	constexpr double BoomBy = 0.6;
}

USoundBase* FIronveilOpeningSound::Load() const
{
	USoundBase* const Sound = Cast<USoundBase>(FSoftObjectPath(FString::Printf(TEXT("/Game/Items/Sounds/%s.%s"), Name, Name)).TryLoad());
	if (Sound)
	{
		// Read from the disk as it is first heard, it would come late.
		UGameplayStatics::PrimeSound(Sound);
	}
	return Sound;
}

void FIronveilOpeningVoice::Follow(UAudioComponent& Voice, const FIronveilOpeningSound& Sound, double Seconds)
{
	using namespace IronveilOpeningSoundsDetail;

	const double Since = Seconds - Sound.From;
	if (Since < 0.0 || Since >= Sound.Lasts)
	{
		if (Began.IsSet() && Voice.IsPlaying())
		{
			Voice.FadeOut(LeavesOver, 0.f);
		}
		Began.Reset();
		return;
	}
	// A sound runs on by real time, whatever becomes of the picture and of the clock.
	const double Begins = Voice.GetWorld()->GetRealTimeSeconds() - Since;
	if (Began.IsSet() && FMath::Abs(Begins - Began.GetValue()) < OffBy)
	{
		return;
	}
	Began = Begins;
	if (!Voice.GetSound())
	{
		return;
	}
	const bool bLate = Since > LateFrom;
	Voice.FadeIn(bLate ? EntersOver : 0.f, 1.f, bLate ? static_cast<float>(Since) : 0.f);
	UE_LOG(LogIronveil, Verbose, TEXT("Opening sound: %s at %.2f s, entered %.2f s after its beginning."), Sound.Name, Seconds, bLate ? Since : 0.0);
}

FIronveilHallHearing IronveilOpeningSounds::HearFromHall(const FVector& From, const FVector& Ear, double GateShare)
{
	using namespace IronveilOpeningSoundsDetail;

	const double Out = FMath::SmoothStep(GateX - ComesOutOver, GateX + ComesOutOver, From.X);
	if (Out >= 1.0 || Ear.X <= GateX)
	{
		// Nothing between: the aircraft is out, or the ear is in the hall with it.
		return FIronveilHallHearing();
	}
	// Where the straight way to the ear goes through the gate, and whether a leaf still stands there.
	const double Through = FMath::Lerp(From.Y, Ear.Y, FMath::Clamp((GateX - From.X) / (Ear.X - From.X), 0.0, 1.0));
	const double Uncovered = IronveilBunkerGate::InnerGoes * GateShare - FMath::Abs(Through);
	const double Seen = GateShare * FMath::SmoothStep(-UncoverOver, UncoverOver, Uncovered);
	const double Free = FMath::Lerp(RoundTheLeaves * GateShare + (InSight - RoundTheLeaves) * Seen, 1.0, Out);

	FIronveilHallHearing Heard;
	Heard.Loudness = static_cast<float>(FMath::Lerp(ShutLoudness, 1.0, Free));
	// Pitches go by ratio.
	Heard.HighCut = static_cast<float>(OpenHighCut * FMath::Pow(ShutHighCut / OpenHighCut, 1.0 - Free));
	Heard.Boom = static_cast<float>(1.0 + BoomBy * (1.0 - Out));
	return Heard;
}
