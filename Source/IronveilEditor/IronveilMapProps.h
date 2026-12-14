#pragma once

#include "CoreMinimal.h"

namespace IronveilMapArt
{
	struct FLibrary;
}

/**
 * The map's modelled props, rocks and roof and wall parts (EMapMesh::StrawStack and the kinds after it, and the three
 * rock shapes): each shaped as the real thing is, with its swellings, rounded edges, breaks, seams and fittings, rather
 * than put together from boxes, tubes and blobs, and shaded in its vertex colours (darker in its hollows, under its
 * overhangs and where it meets the ground), which M_BD_Surface and M_BD_Roof multiply into its look. Each has a lighter
 * stand-in for far off.
 */
namespace IronveilMapProps
{
	/** Builds the props' meshes into Out.Meshes (Out's surfaces must be made first); false if one could not be saved. */
	bool Build(IronveilMapArt::FLibrary& Out);

	/** How long one earth bund (EMapMesh::FieldBund) is at scale 1 (cm): a run is laid in pieces of about this. */
	inline constexpr float FieldBundLength = 500.f;

	/** How far one course of clay tiles and one of slates runs down a roof (cm), and how far its lower edge stands proud. */
	inline constexpr float TileGauge = 32.f;
	inline constexpr float SlateGauge = 22.f;
	inline constexpr float TileLip = 3.2f;
	inline constexpr float SlateLip = 1.6f;
	/** How wide one corrugated tin sheet is (cm); the longest one laid (cm); how far its lower end rides over the next. */
	inline constexpr float TinSheetWidth = 90.f;
	inline constexpr float TinSheetLength = 240.f;
	inline constexpr float TinSheetLift = 2.2f;
}
