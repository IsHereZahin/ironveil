#pragma once

#include "CoreMinimal.h"

/**
 * Brings in the canopy that Tools/BuildCanopy.py models and paints (Local/Sources/Made/Canopy): the mesh
 * Content/Items/Models/SM_Drop_Canopy in three levels, its two sheets, and M_DropCloth, the material that packs and fills the
 * wing, ripples it, pulls its rear edge down with the brakes and keeps every line on both of its ends
 * (UIronveilCanopyComponent says when). Without the sources (a fresh checkout) the saved assets stay as they are.
 */
namespace IronveilCanopyModel
{
	bool Build();
}
