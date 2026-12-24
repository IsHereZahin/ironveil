#pragma once

#include "CoreMinimal.h"

class UStaticMesh;

/** What the photo scans and the plants laid from scanned leaves give the slice (IronveilMapScans::Build). */
enum class EMapScan : uint8
{
	/** Granite boulders, 1.8 to 3 m across: the fields, the wood edge. */
	BoulderA,
	BoulderB,
	BoulderC,
	/** Mossy boulders 2 to 3.4 m across, and lichened stones 1.2 to 2.2 m: the woods. */
	MossRockA,
	MossRockB,
	MossRockC,
	MossRockD,
	MossRockE,
	MossRockF,
	StoneA,
	StoneB,
	StoneC,
	StoneD,
	StoneE,
	StoneF,
	StoneG,
	/** Sawn stumps in their own litter, fallen trunks along X (3 and 4 m), a bank of roots, dry branches along Y. */
	StumpA,
	StumpB,
	TrunkA,
	TrunkB,
	RootBank,
	BranchA,
	BranchB,
	BranchC,
	/**
	 * The farm's pickup, the shop's flatbed lorry, the burnt-out saloon (Tools/VehicleModels.py, front to +X) and the farm
	 * trailer (Tools/BuildVehicles.py, its drawbar to -X), of our own design, standing on the ground but for their wheels:
	 * Wheel and its bare Rim are centred on the hub, their outer face to +Y. The tractor stands on its own wheels.
	 */
	Pickup,
	Lorry,
	Tractor,
	Wreck,
	Trailer,
	Wheel,
	Rim,
	/** A pallet of weathered boards, and six of them stacked (97 cm high), in the drawn ones' places. */
	Pallet,
	PalletStack,
	/** A round bale lying on its side, its axis along Y (1.5 m across), wrapped in the ground's own scanned straw. */
	Bale,
	/**
	 * Yard things of our own on one sheet: cordwood between stakes (2.1 m along X, its sawn ends to -Y and +Y), split
	 * firewood and a skip in the drawn ones' places, road stone tipped in a heap (4.7 x 4 m, 1.25 m high), a ladder leaning
	 * to +Y (its top at Y = 0, 3.1 m up).
	 */
	Cordwood,
	Firewood,
	Skip,
	GravelHeap,
	LeaningLadder,
	/** A milk churn (Tools/ChurnModel.py), 33 cm across and 73 high, its lid on; and one open, its lid on the ground to -Y. */
	Churn,
	ChurnOpen,
	/** Yard things, each standing on the origin with its front to -Y and its length along X. */
	CoveredCar,
	DrumRed,
	DrumPlastic,
	DrumSteel,
	BarrierA,
	BarrierB,
	Tyre,
	GasTank,
	UtilityBoxA,
	UtilityBoxB,
	Crate,
	ArmyCrate,
	AirCon,
	TrashBag,
	CementBag,
	Generator,
	JerryCan,
	Ladder,
	/** Scanned plants: ferns green, half gone to gold and dead russet, a nettle patch, a stand of yellowed seed-heads, thin willow. */
	FernA,
	FernB,
	FernBronze,
	Nettles,
	SeedHeads,
	WillowA,
	WillowB,
	/** Shrubs of scanned leaves at 0.6, 1.1 and 1.8 m, olive and rust; young firs at 0.9, 1.5 and 2.3 m. */
	ShrubOliveSmall,
	ShrubOlive,
	ShrubOliveTall,
	ShrubRustSmall,
	ShrubRust,
	ShrubRustTall,
	/** The broadleaved set's own (IronveilMapBroadleaves): a bush nearly bare of leaves, and arching canes under the knee. */
	BareBush,
	LowBramble,
	FirSmall,
	Fir,
	FirTall,
	Count
};

/**
 * Photo scans (Poly Haven, CC0; Local/Sources/fetch_models.py downloads them into Local/Sources/CC0/PolyHaven) made into
 * phone-sized static meshes under /Game/Maps/Slice/Art/Scans: each model read from its glTF, reduced to three or four
 * LODs, its lost detail baked into the normal map (rocks and dead wood), its colour, light and roughness packed into one
 * texture and its maker's marks painted out; the plants re-meshed leaf by leaf as strips; the shrubs and young firs laid
 * from the trees' own scanned branchlets.
 *
 * A rock's origin is the ground's line on it, about a quarter of its height up, so it is set down sunk; a stump's and a
 * trunk's where its scan met the ground; everything else stands on its origin.
 *
 * What a scan was last made to is kept in Local/Sources/Imported; one whose recipe is the same and whose saved assets are
 * newer than its source files is loaded, not made again (the commandlet's -FreshScans makes all of them again). Where the
 * sources are not on the machine the saved assets are used as they are.
 */
namespace IronveilMapScans
{
	struct FLibrary
	{
		UStaticMesh* Meshes[static_cast<int32>(EMapScan::Count)] = {};

		UStaticMesh* Mesh(EMapScan Kind) const { return Meshes[static_cast<int32>(Kind)]; }
	};

	/** Makes or loads every scan. False where any is missing (its place is then left empty). Runs after the trees' art. */
	bool Build(FLibrary& Out);
}
