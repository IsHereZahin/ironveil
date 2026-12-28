#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "IronveilItemsCommandlet.generated.h"

/**
 * Brings in a model for every item that lies on the ground (Content/Items/Models):
 *
 *   python -E -P Tools/BuildWeapons.py, then Tools/BuildItems.py (when a model changes)
 *   UnrealEditor-Cmd.exe Ironveil.uproject -run=IronveilItems -unattended -nullrhi
 *   then -run=IronveilItemPictures, for the pictures the interface shows of them
 *
 *  - SM_Item_*: ammunition in each calibre's own packing, helmets, vests and backpacks of three levels, bandages and kits,
 *    the energy drink, the four grenades, every attachment and the supply box, each lying as it would be left (pivot on
 *    the floor, length along X), at its real size;
 *  - SM_Gun_*: the SMG, shotgun, DMR and sniper rifle, held like the rifle (grip at the pivot, barrel along +Y).
 *
 * See IronveilItemModels.h for the sheets, the materials and the sockets. -Sheet=<name> brings in one sheet's models alone, and
 * -Sheet=Bunker, only when asked for so, the aircraft bunker (IronveilBunkerModel.h).
 */
UCLASS()
class UIronveilItemsCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UIronveilItemsCommandlet();

	virtual int32 Main(const FString& Params) override;
};
