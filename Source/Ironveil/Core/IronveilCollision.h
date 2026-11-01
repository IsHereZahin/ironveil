#pragma once

#include "Engine/EngineTypes.h"

namespace IronveilCollision
{
	/**
	 * Weapon traces (declared in DefaultEngine.ini). World geometry blocks it by default; characters only
	 * block it with their hitboxes so a shot's hit zone is always the hitbox that was struck.
	 */
	inline constexpr ECollisionChannel Weapon = ECC_GameTraceChannel1;
}
