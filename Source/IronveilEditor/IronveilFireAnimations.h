#pragma once

#include "CoreMinimal.h"

class USkeleton;

/**
 * What a shot of each gun of the starter set does to whoever fires it, laid over the hold: the weapon thrown back and its
 * muzzle up from both wrists, the shoulder and the chest giving way behind the stock, and everything back at rest before the
 * gun can fire again. The head stays with the sights.
 * The montages are named by the weapon's FWeaponPresentation::FireMontage and land in /Game/Characters/Animations.
 */
namespace IronveilFireAnimations
{
	/** After IronveilAimAnimations: the hold is taken from its clips. */
	bool Build(USkeleton* Skeleton);
}
