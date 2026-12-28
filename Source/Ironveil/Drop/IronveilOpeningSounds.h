#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDropClock.h"

class UAudioComponent;
class USoundBase;

/**
 * A sound of the match's opening that is made to go by its clock: every moment of it lies where what is heard happens. Made
 * from the same times (-run=IronveilContent -DropSoundsOnly): when IronveilDropClock.h or the gate's motion changes, make them anew.
 */
struct FIronveilOpeningSound
{
	/** Its asset in /Game/Items/Sounds. */
	const TCHAR* Name;
	/** When it begins (seconds on the departure's clock), and how long it is. */
	double From;
	double Lasts;

	USoundBase* Load() const;
};

namespace IronveilOpeningSounds
{
	/** Two calls as the red lamps begin to turn, over before the bolts fall, and what hall and hills give back of them. */
	inline constexpr FIronveilOpeningSound Horn = { TEXT("S_Gate_Horn"), IronveilDropClock::GateOpens - 1.0, 2.7 };
	/** From the first bolt until the open leaves have rung out. */
	inline constexpr FIronveilOpeningSound Gate = { TEXT("S_Gate_Opens"), IronveilDropClock::GateOpens, IronveilDropClock::GateOpen - IronveilDropClock::GateOpens + 2.2 };
	/** All the engines' starts, each until the engines' loop has taken it over. */
	inline constexpr FIronveilOpeningSound EngineStarts = { TEXT("S_Plane_Starts"), IronveilDropClock::EnginesFrom, 6.6 };
}

/**
 * Plays one of them by the clock: from its beginning for whoever is there, from the middle for whoever comes later, and anew
 * from the right place when the clock is set or a picture has hung.
 */
class FIronveilOpeningVoice
{
public:
	/** Once a frame. Seconds: on the departure's clock. */
	void Follow(UAudioComponent& Voice, const FIronveilOpeningSound& Sound, double Seconds);

private:
	/** The world's real time at which the sound, as it is playing, began or would have begun. */
	TOptional<double> Began;
};

/** How a sound in the bunker's hall, or on its way out of it, reaches somebody's ear. */
struct FIronveilHallHearing
{
	/** 1 with nothing between; less the more of it has to come through steel and round the leaves. */
	float Loudness = 1.f;
	/** What is higher than this (Hz) stays in the hall. */
	float HighCut = 20000.f;
	/** How much the hall makes of a deep hum, on top of Loudness: 1 out in the open. */
	float Boom = 1.f;
};

namespace IronveilOpeningSounds
{
	/** From and Ear: in the bunker's own space (cm). GateShare: how far the gate stands open, 0 to 1. */
	FIronveilHallHearing HearFromHall(const FVector& From, const FVector& Ear, double GateShare);
}
