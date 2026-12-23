#pragma once

#include "CoreMinimal.h"
#include "IronveilMapMaterialGraph.h"

class UMaterial;
class UTexture;
class UTexture2D;
class UTexture2DArray;

/** What the small map's ground (IronveilMapGround.cpp) and its roads (IronveilMapGroundRoads.cpp) share. */
namespace IronveilMapGroundDetail
{
	/** The alpha a card's texel is cut out at. */
	inline constexpr float GrassClip = 0.33f;

	/** The textures under ArtRoot, imported once a run. */
	struct FTextures
	{
		/** The ground's layers: dry turf, green turf, earth, gravel, leaves, needles, chaff, moss. Colour with height in alpha; and normal X, Y, roughness, occlusion. */
		UTexture2DArray* Colours = nullptr;
		UTexture2DArray* Relief = nullptr;
		UTexture2D* Grass = nullptr;
		/** R patches, G cracks, B stains, A how much paint is left: 6.5 m across and 13 m along a road. */
		UTexture2D* RoadWear = nullptr;
		UTexture2D* Asphalt = nullptr;
		UTexture2D* AsphaltRelief = nullptr;
		UTexture2D* KerbConcrete = nullptr;
		UTexture2D* Macro = nullptr;
		UTexture2D* NoDetail = nullptr;
		UTexture2D* NoMix = nullptr;

		bool IsComplete() const
		{
			return Colours && Relief && Grass && RoadWear && Asphalt && AsphaltRelief && KerbConcrete && Macro && NoDetail && NoMix;
		}
	};
	const FTextures& Textures();

	/** Smooth value noise in 0..1 over integer cells of P, one lattice per Seed. */
	double Noise(const FVector2D& P, int32 Seed);

	/** A texture for a Custom node's code, swappable by instances with Parameter. */
	FIronveilMaterialPin TexturePin(FIronveilMaterialGraph& Graph, UTexture* Texture, FName Parameter = NAME_None);

	/** M_SL_Road: asphalt with its repairs, cracks, stains and worn paint, frayed into gravel where it has no kerb. */
	UMaterial* RoadMaterial();
	/** M_SL_Kerb: the kerb stones' concrete. */
	UMaterial* KerbMaterial();
}
