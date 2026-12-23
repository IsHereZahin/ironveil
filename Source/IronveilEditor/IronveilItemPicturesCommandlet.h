#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "IronveilItemPicturesCommandlet.generated.h"

/**
 * Photographs every item's own model for the bag, the loot list and the loot box (Content/Items/Pictures/T_*). Run it
 * again whenever the models change (after IronveilItems); it needs a graphics card, but opens no window:
 *
 *   UnrealEditor-Cmd.exe Ironveil.uproject -run=IronveilItemPictures -unattended -AllowCommandletRendering -RenderOffscreen -notexturestreaming
 *
 * With -png=<folder> each one is also written there as a .png, to look at.
 *
 * Each model is lit by one key light, a rim light from behind and a soft sky, seen three-quarter on (weapons side on,
 * the muzzle to the right as in their pictograms), cut out on its silhouette and evenly exposed, so a black pistol and a
 * white first aid kit both read on a dark tile.
 */
UCLASS()
class UIronveilItemPicturesCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UIronveilItemPicturesCommandlet();

	virtual int32 Main(const FString& Params) override;
};
