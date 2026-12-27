#pragma once

#include "Engine/EngineTypes.h"

namespace IronveilCollision
{
	/**
	 * Weapon traces (declared in DefaultEngine.ini). World geometry blocks it by default; characters only
	 * block it with their hitboxes so a shot's hit zone is always the hitbox that was struck.
	 */
	inline constexpr ECollisionChannel Weapon = ECC_GameTraceChannel1;

	/**
	 * What fills a window's opening for the camera on the player's shoulder and for nothing else: everything ignores it by
	 * default, and it is of a kind of its own, so no search for solid things (loot, dust, the map's audit) meets it.
	 */
	inline constexpr ECollisionChannel CameraPane = ECC_GameTraceChannel2;
}
