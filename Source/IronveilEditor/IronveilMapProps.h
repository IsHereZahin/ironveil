#pragma once

#include "CoreMinimal.h"

namespace IronveilMapArt
{
	struct FLibrary;
}

/**
 * The map's modelled props and rocks (EMapMesh::StrawStack and the kinds after it, and the three rock shapes): each
 * shaped as the real thing is, with its swellings, rounded edges, breaks, seams and fittings, rather than put together
 * from boxes, tubes and blobs, and shaded in its vertex colours (darker in its hollows, under its overhangs and where it
 * meets the ground), which M_BD_Surface multiplies into its look. Each has a lighter stand-in for far off.
 */
namespace IronveilMapProps
{
	/** Builds the props' meshes into Out.Meshes (Out's surfaces must be made first); false if one could not be saved. */
	bool Build(IronveilMapArt::FLibrary& Out);

	/** How long one earth bund (EMapMesh::FieldBund) is at scale 1 (cm): a run is laid in pieces of about this. */
	inline constexpr float FieldBundLength = 500.f;
}
