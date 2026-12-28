#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtrTemplates.h"

class AIronveilCharacter;
class APlayerController;
struct FIronveilDepartureFrame;

/**
 * What a player sees of the first half of a match's opening, until they are called aboard. It begins with the bunker's shut
 * gate from low on the apron, and the lens glides from there to their own shoulder. After that their view follows the gate and
 * then the transport by itself, as long as they have touched nothing, from a little farther to the right and through a longer
 * lens, so that the own body does not hide it: the first look or step ends all of this at once, for good.
 */
class FIronveilGateView
{
public:
	/** Every frame, with the own camera's picture in Frame. Returns true when this one does not follow from the last. */
	bool Film(APlayerController& Viewer, const AIronveilCharacter& Own, float DeltaSeconds, FIronveilDepartureFrame& Frame);
	/** Nothing of it to film now. */
	void End() { Target.Reset(); }

private:
	void Begin(const APlayerController& Viewer, const AIronveilCharacter& Own, double Seconds);
	bool IsTouched(const APlayerController& Viewer, const AIronveilCharacter& Own) const;
	void LeadView(APlayerController& Viewer, const AIronveilCharacter& Own, double Seconds, float DeltaSeconds);
	/** The own body to the left third, and the transport larger as it comes to its stand. */
	void StepAside(const AIronveilCharacter& Own, double Seconds, FIronveilDepartureFrame& Frame) const;

	TWeakObjectPtr<const AIronveilCharacter> Target;
	bool bTouched = false;
	/** For how long they have been here: at first the server still turns them toward the gate. */
	double HereFor = 0.0;
	/** The picture is their own by so much, 0 to 1. */
	double OwnShare = 1.0;
	/** The lens stands aside by so much, 0 to 1. */
	double AsideShare = 0.0;
	FRotator LastLooking = FRotator::ZeroRotator;
	/** How fast their view is being led (degrees a second). */
	double YawRate = 0.0;
	double PitchRate = 0.0;
};
