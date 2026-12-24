#pragma once

#include "CoreMinimal.h"

/**
 * Brings in the guns and items Tools/BuildWeapons.py and Tools/BuildItems.py model and paint (Local/Sources/Made/Items):
 * Content/Items/Models/SM_Gun_* and SM_Item_* with their sockets and three levels of detail, a colour, a normal and a mask
 * sheet for every group of them (Content/Items/Sheets), and the two materials they share. Without the sources (a fresh
 * checkout) the saved assets stay as they are.
 */
namespace IronveilItemModels
{
	bool Build();
}
