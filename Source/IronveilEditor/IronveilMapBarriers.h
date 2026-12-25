#pragma once

#include "CoreMinimal.h"

namespace IronveilMapArt
{
	struct FLibrary;
}

class FIronveilMapKit;
class FIronveilMeshBuilder;
enum class EMapSurface : uint8;
struct FIronveilShowcaseItem;

/**
 * The walls, fences, huts and power lines of the temperate countryside (2026-12-21, the owner's gameplay reference): a
 * weathered board fence, a precast concrete wall with razor wire along its top, chain-link, concrete jersey barriers, an
 * arched corrugated hut, a greenhouse tunnel, and timber power poles with their wires. Each is a modelled mesh at its
 * true size (EMapMesh::FenceBoard and the kinds after it), shaded in its vertex colours over the surface it is drawn in,
 * with a plainer stand-in for far off; the runs, huts and lines below set them out on the ground.
 */
namespace IronveilMapBarriers
{
	/** One section of each run, along X from its middle, standing on Z = 0. */
	inline constexpr float BoardFenceLength = 200.f;
	/** Just under the height a player vaults (UIronveilCharacterMovementComponent::VaultMaxHeight, 140 cm). */
	inline constexpr float BoardFenceHeight = 136.f;
	inline constexpr float PrecastWallLength = 300.f;
	/** The top of the precast wall's coping, where its razor wire sits. */
	inline constexpr float PrecastWallHeight = 246.f;
	inline constexpr float ChainLinkLength = 300.f;
	inline constexpr float ChainLinkHeight = 210.f;
	inline constexpr float JerseyBarrierLength = 300.f;
	/** The rendered garden wall: 2.5 m panels between piers, waist high to the top of its coping. */
	inline constexpr float GardenWallLength = 500.f;
	inline constexpr float GardenWallHeight = 110.f;
	/** The arched hut: 12 m long, a half circle 7.6 m across. */
	inline constexpr float ArchHutLength = 1200.f;
	inline constexpr float ArchHutRadius = 380.f;
	/** The greenhouse tunnel: 15 m long, a half circle 6 m across. */
	inline constexpr float GreenhouseLength = 1500.f;
	inline constexpr float GreenhouseRadius = 300.f;

	/** A power pole's height over its foot, to the insulator on its top. */
	inline constexpr float PolePowerHeight = 940.f;

	/** Builds the meshes into Out. False if any could not be saved. */
	bool Build(IronveilMapArt::FLibrary& Out);

	/**
	 * A straight square bar of a mesh that wears the wires' material (M_BD_Wire) or thin steel's (M_BD_ThinSteel), which
	 * keep it from being drawn narrower than a pixel. Radius: half its width over its corners (cm). Red: its colour's, as
	 * its material reads it. Closed: its ends are seen.
	 */
	void AddThinBar(FIronveilMeshBuilder& Mesh, const FVector3f& From, const FVector3f& To, float Radius, float Red = 1.f, bool bClosed = false);

	enum class ERun : uint8
	{
		/** Grey weathered boards on two rails, chest high: cover that hides and can be vaulted. */
		BoardFence,
		/** Precast concrete panels between posts, 2.5 m: a compound's wall, not to be climbed (razor wire on top). */
		PrecastWall,
		/** Galvanised posts and chain-link: stops players, not eyes or bullets. */
		ChainLink,
		/** Concrete barriers end to end: waist-high cover. */
		JerseyBarriers,
		/** A rendered block wall with a concrete coping and piers, waist high: a house's garden wall on the road side. */
		GardenWall,
	};

	/** An opening in a run: where along it (metres from its start) and how wide. */
	struct FGap
	{
		double At;
		double Width;
	};

	/**
	 * A run from A to B (map metres) in sections stretched a little to fit it, each on the ground under it, a post closing
	 * it wherever it stops; no section in a gap or across a road. bRazorWire tops a precast wall with coiled razor wire.
	 * MissingChance leaves the odd section out (fallen or taken away), a way through. Laid into a merge
	 * (FIronveilMapKit::BeginMerge) a board fence is nailed up board by board and a garden wall built course by course,
	 * each post and stone a little off the last.
	 */
	void Run(FIronveilMapKit& Kit, ERun Kind, const FVector2D& A, const FVector2D& B, const TArray<FGap>& Gaps, int32 Seed, bool bRazorWire = false,
		float MissingChance = 0.f);

	/**
	 * A garden gate standing open: ledged and braced palings on strap hinges, from Hinge (map metres) along Yaw (as for
	 * parts), Width cm wide, in a painted or a weathered look. Solid.
	 */
	void GardenGate(FIronveilMapKit& Kit, const FVector2D& Hinge, float Yaw, float Width, EMapSurface Look);
	/** A field gate of galvanised tube on its hanging post, laid out as a garden gate: stops players, not eyes or bullets. */
	void FieldGate(FIronveilMapKit& Kit, const FVector2D& Hinge, float Yaw, float Width);

	/**
	 * The arched hut with its middle at Center (map metres), its length along the frame's X turned by Yaw: on a concrete
	 * floor, a door at each end with steps down to the ground, shelving, crates and a bench inside, and loot.
	 */
	void ArchHut(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, int32 Seed);

	/** The greenhouse tunnel, laid out as the arched hut is: a doorway at each end, two soil beds either side of its path. */
	void Greenhouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, int32 Seed);

	/**
	 * A farm's water tower with its middle at Center (map metres): a tank about 20 m up on four splayed lattice legs, braced
	 * in X between girts, with a ladder up one face, a railed deck round the tank and a vent on its roof. A landmark that
	 * breaks the skyline from every side; its legs stop players, the bracing does not.
	 */
	void WaterTower(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, int32 Seed);

	/**
	 * Power lines along the paved roads between places: timber poles 40 m apart beyond one verge (every seventh with a
	 * transformer), three wires sagging between them; a line breaks where a pole would stand on something built, in a
	 * doorway's way or in water, and no span runs over a building or across a road.
	 */
	void PowerLines(FIronveilMapKit& Kit);

	/** Each of them, for the asset showcase (IronveilMapShowcase). */
	void AddShowcaseItems(TArray<FIronveilShowcaseItem>& Out);
}
