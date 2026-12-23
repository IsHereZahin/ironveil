#pragma once

#include "CoreMinimal.h"
#include "IronveilMapMerge.h"

class UStaticMesh;

/**
 * What a merged building costs from afar. Every finish of a mesh is a draw call in every pass, and a house wears twenty
 * of them, most on a hinge, a bracket or a trim no one can make out from across the street: past its first LOD those go
 * into one plain finish, each vertex carrying the colour its own finish has on average. And the shadow, which needs no
 * finish at all, is a mesh of its own in one section, so a cascade draws a building in one call.
 */
namespace IronveilMapFar
{
	/** Puts the finishes of the far LODs that cover too little to be made out into one (M_BD_Far). Call before the mesh is saved. */
	void Thin(IronveilMapMerge::FDrawn& Drawn);

	/** The drawn parts as one plain mesh, its first LOD the drawn mesh's second: what casts the building's shadow. Null when it cannot be saved. */
	UStaticMesh* SaveShadow(const FString& PackageName, const IronveilMapMerge::FDrawn& Drawn);
}
