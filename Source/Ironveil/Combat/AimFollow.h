#pragma once

#include "Combat/ShotAssist.h"

/**
 * The view turns to the enemy as a thumb fires (FAimFollowSettings): quickly as the button goes down, then softly after them
 * while rounds go on leaving the gun, as Free Fire's does. It picks the enemy shot assistance would bend the shot to, along
 * the same body line, so a thumb that drags up still finds the head.
 *
 * The player's own machine only, and only for touch: it does what the player's other thumb would. Shots, their bend and what
 * the server makes of them know nothing of it, and the first round never waits for it.
 */
class FIronveilAimFollow
{
public:
	/** The fire button went down under a thumb, and up again. */
	void Press();
	void Release() { bHeld = false; }

	/**
	 * How far the view turns in this frame. ViewLocation: the camera. TouchSpeed: how fast a thumb is turning the view by itself
	 * (screen heights a second); quick enough, it is let go.
	 */
	FRotator Update(const AIronveilCharacter& Shooter, const FVector& ViewLocation, const FRotator& View, float TouchSpeed, float DeltaTime);

private:
	FShotAssistMemory Memory;
	bool bHeld = false;
	/** How much longer it turns quickly: a tap is over before the view has got there. */
	float CatchLeft = 0.f;
};
