#pragma once

#include "CoreMinimal.h"

class UTexture2D;

/**
 * The broken cloud a jump goes through (UIronveilDropClouds): SM_Drop_Puffs, a block of air with heaps of cloud spread
 * through it, a card each, and M_DropPuffs, which lays that block over and over round the eye, turns every heap to it, lights
 * it by the map's sun and lets it go before it stands in the eye itself.
 */
namespace IronveilDropCloudModel
{
	/** Puffs: Tools/BuildDropClouds.py's picture of four heaps. */
	bool Build(UTexture2D* Puffs);
}
