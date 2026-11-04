#pragma once

#include "CoreMinimal.h"

/**
 * The weapons' sounds, synthesized in code so nothing third-party is needed: gunshots, dry fire, reloads, drawing and
 * putting away, impacts and spent cases, with 3D attenuation (and a gunshot voice limit), in /Game/Weapons/Sounds.
 * Placeholders until recorded sounds replace them. Run by IronveilContent; also writes each sound as a .wav to
 * Saved/GeneratedSounds for listening.
 */
namespace IronveilWeaponSoundsContent
{
	bool Build();
}
