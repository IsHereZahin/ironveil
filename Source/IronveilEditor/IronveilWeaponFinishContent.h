#pragma once

#include "CoreMinimal.h"

/**
 * The finish on the sample rifle and pistol: blued steel and worn black polymer in place of the samples' white panels
 * (2026-12-23), from the models' own colour and normal maps. Set on the static meshes themselves, so a weapon looks the
 * same in the hand, on the back, on the ground and in the lobby. The meshes also get the sockets the game reads
 * (Muzzle, SightMount, Grip, Sight), as the other weapons have. Run after IronveilItems, whose grain it uses.
 */
namespace IronveilWeaponFinishContent
{
	bool Build();
}
