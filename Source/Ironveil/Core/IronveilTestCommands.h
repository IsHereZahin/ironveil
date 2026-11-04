#pragma once

#include "CoreMinimal.h"

class APlayerController;

/**
 * Development builds only: timed console commands, so sessions can be played and screenshotted unattended. Each
 * script is 'Seconds:Command;...', for example "1:Input.+key W;4:Input.-key W;5:Shot showui". The
 * ironveil.PlaceTestTarget command parks a bot in front of the player for aim tests. Compiled out of Shipping builds.
 */
namespace IronveilTestCommands
{
	enum class EScript : uint8
	{
		/** ironveil.TestCommands: run by the local player after each spawn in a match. */
		Match,
		/** ironveil.HUDTestCommands: run when the main menu or a match HUD opens, before any spawn (pre-match screens). */
		HUD
	};

	void Schedule(APlayerController* Controller, EScript Script);
}
