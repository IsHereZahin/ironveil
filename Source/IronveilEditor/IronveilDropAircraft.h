#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UTexture2D;

/**
 * The meshes of the drop's transport that are more than a still model (Tools/BuildDrop.py, Local/Sources/Made/Items):
 * SK_Drop_Works, everything on it that moves (wheels, legs, doors, flaps, blades, rams) on bones that the game sets itself
 * (IronveilDropWorks), so that all of it is one draw; SM_Drop_Hold, the inside, whose light is worked out by the builder
 * and lies in its colours (M_DropHold), so that it needs no lamp of the engine; and its lamps' glow (IronveilDropLamps).
 */
namespace IronveilDropAircraft
{
	/** Works: the aircraft's own sheet on a master made for bones. Lining: the hold's colour, its small shapes shaded in. */
	bool Build(const FString& SourceFolder, UMaterialInterface* Works, UTexture2D* Lining);
}
