#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "IronveilItemsCommandlet.generated.h"

/**
 * Builds a model for every item that lies on the ground (Content/Items/Models), all generated from code:
 *
 *   UnrealEditor-Cmd.exe Ironveil.uproject -run=IronveilItems -unattended -nullrhi
 *
 *  - SM_Item_*: ammunition boxes in each calibre's colour, helmets, vests and backpacks of three levels, bandages and
 *    kits, the energy drink, the four grenades and every attachment, each lying as it would be left (pivot on the
 *    floor, length along X), at its real size;
 *  - SM_Gun_*: the SMG, shotgun, DMR and sniper rifle, held like Epic's rifle (grip at the pivot, barrel along +Y)
 *    and sized against it;
 *  - M_Item: the one material they share, coloured by their vertex colours (alpha marks bare metal).
 */
UCLASS()
class UIronveilItemsCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UIronveilItemsCommandlet();

	virtual int32 Main(const FString& Params) override;
};
