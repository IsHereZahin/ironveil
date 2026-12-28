#pragma once

#include "CoreMinimal.h"
#include "IronveilMapPlantTextures.h"

class FIronveilMeshBuilder;
struct FIronveilMeshCollisionShapes;

/**
 * The broadleaved trees and shrubs of the temperate set (2026-12-23), each species with a habit of its own: a spreading
 * oak, an upright maple, a slender birch, a small thorn, an old ash, and three shrubs. IronveilMapTrees saves
 * them with the barks and leaf sheets of IronveilMapPlantTextures.
 *
 * How one is made:
 * - The crown is laid out as separate leaf masses (FMass) with room between them, leaning a little one way. A limb is
 *   grown from the trunk, or from a limb before it, into every mass; twigs then grow through each mass toward the light
 *   that is left in it, each stopping where another has been (space colonization), so they fork, bend and thin out as
 *   real ones do and never cross.
 * - Every stem's girth comes from what it carries (the pipe model): long tapers, thin twigs, a trunk that swells into its
 *   limbs. The trunk flares into roots that run out over the ground, is fluted above them and carries burrs and the
 *   stubs of lost branches.
 * - On the twigs hang whole leafy branchlets (the sheets' cells), bent like shallow umbrellas, no two rolled alike.
 * - How much sky each leaf sees is measured through the crown itself. It darkens the inside and the undersides, and
 *   turns the colour: green in the shade, gold and rust where the light has been.
 */
namespace IronveilMapBroadleaves
{
	enum class EDesign : uint8
	{
		Oak,
		/** The oak at its broadest: the island's one great tree. */
		OakGreat,
		Maple,
		/** A maple gone deep red. */
		MapleRed,
		Birch,
		Thorn,
		/** An old ash: a great burred trunk, an open crown of light yellow leaf. */
		Ash,
		/** Shrubs: a low spreading mound (0.7 m), an upright vase of many stems (1.9 m), a rounded thorn bush (1.2 m); in olive, then in rust. */
		Mound,
		Vase,
		Bramble,
		MoundRust,
		VaseRust,
		BrambleRust,
		/** Undergrowth for between them (2026-12-24): a bush with most of its leaves down (1.4 m), and a bramble's arching canes (under 0.7 m). */
		BareBush,
		LowBramble,
		Count
	};

	/** How deep a planted tree is set into the ground (IronveilMapSlice's PlantTree), so its roots run over it. */
	constexpr float SetDown = 15.f;

	/**
	 * A limb's bark has -LimbMark (a shrub's stem twice that) and its girth (radius, cm) in the second UV channel, for the bark's material to draw it in where the
	 * camera runs into it. Thin wood drawn with the leaves has LimbMark there, or it would be taken for a leaf that lies flat, and go
	 * wherever it is seen from its own height. Without a second channel a mesh reads its first there, which never goes as low.
	 */
	constexpr float LimbMark = 64.f;
	/** A trunk's first ring over its foot has this share of -LimbMark: it narrows like a limb's, but is never gone. */
	constexpr float StaysMark = 0.75f;

	struct FBroadleafPlan;

	/** One plant planned once and drawn at every LOD from the same plan. */
	class FPlant
	{
	public:
		FPlant(EDesign Design, const IronveilMapPlantTextures::FSheet& Sheet, float BarkTile);
		~FPlant();

		/**
		 * Bark into section 0, leaves into section 1. The twigs of a tree near by, and all of a shrub's stems, go with the
		 * leaves: what the leaves' material thins away before the eye takes its twigs with it.
		 */
		void Build(FIronveilMeshBuilder& Mesh, int32 LOD) const;
		/** What casts its shadow in its stead (FLibrary::ShadowCasters), LODs 0 to 2: its stems, its main limbs and some of its branchlets, plain and grown. */
		void BuildShadow(FIronveilMeshBuilder& Mesh, int32 LOD) const;
		/** The trunk as upright capsules; none on a shrub. */
		FIronveilMeshCollisionShapes Collision() const;

		static IronveilMapPlantTextures::EBark Bark(EDesign Design);
		static IronveilMapPlantTextures::ESheet Sheet(EDesign Design);
		static const TCHAR* AssetName(EDesign Design);

	private:
		TUniquePtr<FBroadleafPlan> Plan;
	};
}
