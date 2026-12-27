#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "IronveilMapCommandlet.generated.h"

/**
 * Builds the battle-royale map /Game/Maps/L_BengalDelta and everything it uses (/Game/Maps/BengalDelta), all generated
 * from code (Local/Design/Bengal_Delta_Map_Spec.md), and the lobby scene /Game/Maps/L_Lobby from the same art:
 *
 *   UnrealEditor-Cmd.exe Ironveil.uproject -run=IronveilMap -unattended -nullrhi [-NoNavigation]
 *
 *  - a 2 km square of terrain (100 m static mesh tiles with four LODs) inside a ring of hills and sea, its rivers
 *    waist-deep under one water surface, with beaches, mangrove mud, paddy fields and tea-garden hills;
 *  - the art (IronveilMapArt), the places, roads, bridge and foliage (IronveilMapPlaces), all instanced;
 *  - the sun, sky and fog of the engine's Template_Default, made fully dynamic;
 *  - an AIronveilMapInfo with the top-down map picture, the place names and the water level;
 *  - spawn points for every mode, loot, an invisible barrier round the playable area, and a navmesh.
 *
 * With -AirfieldOnly it builds just /Game/Maps/L_Airfield, where a match opens (IronveilMapAirfield), and changes no other asset
 * than that level and /Game/Maps/Airfield.
 */
UCLASS()
class UIronveilMapCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UIronveilMapCommandlet();

	virtual int32 Main(const FString& Params) override;
};
