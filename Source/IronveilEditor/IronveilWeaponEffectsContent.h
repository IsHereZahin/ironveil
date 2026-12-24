#pragma once

#include "CoreMinimal.h"

/**
 * The weapon effects' own art, drawn in code so nothing third-party is needed: textures and materials for the muzzle
 * flash, impact puffs and sparks, bullet holes and a grenade's burst, in /Game/Weapons/Effects. Run by IronveilContent.
 */
namespace IronveilWeaponEffectsContent
{
	bool Build();
}
