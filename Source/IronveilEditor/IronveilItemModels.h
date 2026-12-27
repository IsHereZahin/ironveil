#pragma once

#include "CoreMinimal.h"

/**
 * Brings in the guns, the items and the drop's plane (its canopy is IronveilCanopyModel's) that Tools/BuildWeapons.py, Tools/BuildItems.py and
 * Tools/BuildDrop.py model and paint (Local/Sources/Made/Items):
 * Content/Items/Models/SM_Gun_*, SM_Item_* and SM_Drop_* with their sockets and three levels of detail, a colour, a normal and a mask
 * sheet for every group of them (Content/Items/Sheets), and the two materials they share; what moves on the plane and its
 * inside are IronveilDropAircraft's. Without the sources (a fresh
 * checkout) the saved assets stay as they are.
 */
namespace IronveilItemModels
{
	/** Every sheet and its models, or only the sheet named: the others and the materials they share stay as saved. */
	bool Build(const FString& OnlySheet = FString());
}
