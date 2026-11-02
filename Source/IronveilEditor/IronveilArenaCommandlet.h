#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "IronveilArenaCommandlet.generated.h"

/**
 * Builds the match map /Game/Maps/L_Arena, so it can be regenerated after a layout change here:
 *
 *   UnrealEditor-Cmd.exe Ironveil.uproject -run=IronveilArena -unattended -nullrhi
 *
 * It copies the engine's Template_Default (sun, sky, clouds and fog) without its floor and start, and adds:
 *  - the layout, as one AIronveilBlockoutGeometry: a 160 m walled field with a central courtyard and tower, four
 *    compounds with roofs reached by ramps, team bases at the east and west ends and cover everywhere between;
 *  - PlayerStarts for every mode ("Player"/"Bot" co-op, "TeamA"/"TeamB", "FFA"), each spawn with cover in front;
 *  - item pickups (weapons, ammo, armour, medkits) that respawn;
 *  - a navmesh over the whole field, built and saved with the map, which the bots walk on.
 * The result is an ordinary map: it can be opened and changed in the editor (select the geometry actor, edit Boxes).
 */
UCLASS()
class UIronveilArenaCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UIronveilArenaCommandlet();

	virtual int32 Main(const FString& Params) override;
};
