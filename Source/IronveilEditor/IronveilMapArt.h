#pragma once

#include "CoreMinimal.h"

class FIronveilMaterialGraph;
class UMaterialInterface;
class UStaticMesh;
class UTexture2D;
struct FIronveilMaterialPin;

/** The looks of the Bengal Delta's built surfaces: world-projected patterns tinted per look (IronveilMapArt). */
enum class EMapSurface : uint8
{
	BrickRed,
	BrickOld,
	PlasterOchre,
	PlasterPink,
	PlasterBlue,
	PlasterMint,
	PlasterCream,
	PlasterWhite,
	PlasterTerracotta,
	Concrete,
	ConcreteDark,
	TinBlue,
	TinRed,
	TinGreen,
	TinRust,
	TinGrey,
	Rust,
	RustDark,
	Wood,
	WoodDark,
	Bamboo,
	ContainerRed,
	ContainerBlue,
	ContainerGreen,
	ContainerOrange,
	ContainerGrey,
	Window,
	Metal,
	CraneYellow,
	Sandbag,
	Earth,
	Asphalt,
	CanvasRed,
	CanvasBlue,
	CanvasYellow,
	PaintWhite,
	PaintBlack,
	Rock,
	/**
	 * Clay roof tiles and slates, with their courses along world X; the Turned ones run along world Y, for a ridge
	 * that runs that way (roof patterns are projected from above, so a roof picks the one whose rows follow its eaves).
	 */
	RoofTile,
	RoofTileTurned,
	RoofSlate,
	RoofSlateTurned,
	/** Cut stone blocks: farmhouses and the manor. */
	Stone,
	/** Old cobbles: the town square and its lanes. */
	Cobble,
	/** Painted timber: shutters and doors. */
	PaintGreen,
	PaintBlue,
	/** Window and door frames, sills and mouldings: off-white paint over a fine grain, never bright enough to glare. */
	Trim,
	/** Pale cast-concrete paving: the palace's compound, laid in slabs (their joints are placed as thin strips). */
	Paving,
	/** Azure emulsion on cast concrete, matt, the concrete's pores showing through: the coast's jetty railings. */
	PaintAzure,
	/** Painted timber, signal red: a wooden boat's band under its gunwale, a pennant. */
	PaintRed,
	/**
	 * Cast concrete stained dark and green by the tides: a jetty's columns below the high-water line, its landing and
	 * the stair's foot (ConcreteDark stays clean inland).
	 */
	ConcreteTidal,
	/** Stacked straw, golden with grey weathered stalks, its strands hanging down the sides: the field's straw stack. */
	Straw,
	/**
	 * Furniture veneer: a fine straight grain with soft growth-ring bands and no boards or joints, light (table and desk
	 * tops, a sideboard's top) and dark (cabinets, bed frames, legs).
	 */
	Veneer,
	VeneerDark,
	/** Cement render left grey, never painted: a house's socle and plinth, steps, slab edges, a builder's bare walls. */
	RenderGrey,
	/** Red oxide cement, polished: a village house's floors, plinth and steps, a bungalow's veranda. */
	RedOxide,
	/** Gloss paint on render, bottle green: a room's dado below the rail, a shop's tiled riser and fascia. */
	DadoGreen,
	/** Painted timber, teal: a village house's doors, window leaves and frames. */
	Teal,
	/** Indoor floors: honey pine boards, terracotta quarry tiles, terrazzo with brass strips (each drawn true to size). */
	FloorBoards,
	FloorQuarry,
	Terrazzo,
	/** Board-and-batten cladding, vertical: barn red and tarred brown. */
	BoardRed,
	BoardNatural,
	/** Woven split bamboo (bera), in a diagonal twill: a bamboo hut's walls, mats, screens and a tin house's lining. */
	Weave,
	/** Smoothed earth plaster with the hand's swirl marks: a mud house's walls, floors and its yard's oven. */
	MudPlaster,
	/** Red clay pavers in herringbone, sand in the joints: a town garden's paths and terrace. */
	Pavers,
	/**
	 * The temperate countryside's (2026-12-21): weathered grey boards for fences, galvanised steel for posts and arched
	 * huts, a greenhouse's white film, a roller door's horizontal slats, and pale cast concrete for precast walls and
	 * barriers (smooth, where Concrete's weathered photograph reads as rock).
	 */
	BoardGrey,
	Galvanised,
	Film,
	Shutter,
	Precast,
	/** Industrial cladding (2026-12-21): profiled steel sheet in wide level ribs, painted teal, blue or olive. */
	CladTeal,
	CladBlue,
	CladOlive,
	/** Cars' gloss paint (2026-12-21 look-and-feel audit 1), plain: no grain, ribs or render under it. */
	CarRed,
	CarBlue,
	CarSilver,
	/** Tipped gravel (2026-12-21): the ground's gravel photo, paler and greyer than the earth. */
	Gravel,
	/**
	 * The drained pool's (2026-12-21 look-and-feel audit 1): glazed tiles, pale for its lining and deep blue for the band
	 * at its water line, and fallen leaves over damp earth, drifted into its deep end.
	 */
	PoolTile,
	PoolTileBlue,
	LeafLitter,
	/**
	 * Window panes with a room drawn behind them (2026-12-22, slice review 7): a shop's, its shelves stocked, and a closed
	 * building's, a lived-in room. Opaque, so they stop players and shots as glass does.
	 */
	ShopWindow,
	RoomWindow,
	/**
	 * The insides of the hamlet's homes (gate 1, 2026-12-23: every room was the same plaster): a roller blind's linen, a
	 * sprigged and a striped wallpaper, tongue-and-groove boarding under pale gloss, brickwork under whitewash.
	 */
	Linen,
	PaperSprig,
	PaperStripe,
	MatchBoard,
	BrickPainted,
	/** An awning's pale stripes. */
	CanvasCream,
	/** Moss, on what stays damp: a ruin's broken tops and its foot. */
	Moss,
	Count
};

/** The generated meshes the map places (besides boxes and tubes). */
enum class EMapMesh : uint8
{
	Cube,
	Cylinder,
	Chimney,
	TreeBroad,
	TreeRain,
	Palm,
	Bamboo,
	Mangrove,
	Bush,
	Rock,
	Hull,
	HullOpen,
	Umbrella,
	/** A second of each design, so no two neighbours are the same: a young upright tree, a smaller spreading tree, a
	 * taller palm, and the tall shrub beside the low one. */
	TreeBroad2,
	TreeBroad3,
	TreeRain2,
	Palm2,
	Bush2,
	/** A triangular prism (base 100 cm wide along Y, 100 cm tall, 100 cm along X): gable ends and pediments. */
	Prism,
	/** A sphere 100 cm across centred on its origin (a statue's head). */
	Sphere,
	/**
	 * A right-angled wedge 100 cm along X and Y and 100 cm tall: its upright face at Y = -50, its slope falling to the
	 * floor at Y = +50. Fills the gap between a side wall and a single-pitch roof.
	 */
	Wedge,
	/**
	 * The map's trees (IronveilMapBroadleaves, saved by IronveilMapTrees): the maple (TreeBroad, a second TreeBroad2), the
	 * oak (TreeRain, a smaller one TreeRain2, the one giant Banyan), the birch (TreeBroad3), the small thorn tree
	 * (TreeColumn2); and the pine (Pine). Bush is the low shrub, Bush2 the tall one.
	 */
	TreeColumn2,
	/**
	 * The end of a barrel roof: the segment of a circle of radius 50 centred on the origin, above its chord 55 degrees
	 * either side of the top (100 cm thick along X). Scaled by the roof's radius / 50 it fills the arch over an end wall.
	 */
	ArchEnd,
	/** The west island's garden trees: a flowering cherry, a red Japanese maple and a Japanese black pine. */
	Cherry,
	Maple,
	Pine,
	/**
	 * Two more rock shapes beside Rock, so outcrops and boulder fields are not one stone repeated: a broad, low slab
	 * (2.8 x 2.2 m and 0.9 m high at scale 1) and a tall boulder (1.9 x 1.7 m and 1.9 m high), both over the origin.
	 */
	RockSlab,
	RockTall,
	/** The bazaar's giant spreading tree. */
	Banyan,
	/** A banana plant with its suckers and a bunch. */
	Banana,
	/**
	 * A cast-concrete railing post (IronveilMapArt::RailPostHeight tall from its foot at the origin): RailPostWidth
	 * square, its edges softened as cast concrete's are and its head sloped off all round, rising straight out of what
	 * it stands on. A stair's concrete railing stands on these, where a panel cannot follow the pitch.
	 */
	RailPost,
	/**
	 * A cast-concrete rail running RailBarLength along +X from the origin, centred on the X axis (RailBarWidth across,
	 * RailBarDepth deep), its long edges softened. Its ends are left open (they always lie inside a panel or a post), so
	 * it stretches along X to any length.
	 */
	RailBar,
	/**
	 * A cast-concrete railing panel, as on the coast's jetties: RailPanelWidth along X centred on its foot at the origin,
	 * RailPanelDepth across and RailPanelHeight tall, two uprights with a top, a middle and a bottom bar between them
	 * framing two openings one over the other, every edge softened. The rails run through its top and middle bars.
	 */
	RailPanel,
	/**
	 * The Sundarbans' mangrove (Mangrove, above), the low round-crowned baen of the coast's mud, in two growths: three
	 * stems (Mangrove) or two (Mangrove2) leaning out of one short trunk on pale grey-green bark. MangroveRoots is laid
	 * on the mud round a mangrove's foot as a mesh of its own, so a tree set down into the mud never buries it:
	 * pencil-thin breathing roots standing out of the mud and a few arching roots that leave the foot and dive back in.
	 */
	Mangrove2,
	MangroveRoots,
	/**
	 * Small boats, each a hull of its own (IronveilMapArt::BoatHull gives its lines, for the fittings placed in it): the
	 * passenger speedboat (white, a blue band, a raked bow and a wide transom for its outboards), the wooden engine boat
	 * (a high bow, a tarred hull under a red band, a narrow transom for its rudder) and the country boat (long and narrow,
	 * both its ends sweeping up to a point). Inside each, a floor above its waterline and a deck over the bow.
	 */
	Speedboat,
	EngineBoat,
	CountryBoat,
	/**
	 * The modelled props (IronveilMapProps), each shaped as the real thing is and shaded in its vertex colours. The straw
	 * stack: straw built up round a bamboo pole, swelling out over a flared foot and drawn in to a capped top, about 3 m
	 * across and 3.3 m tall at scale 1, its pole standing out of the top; its foot on the origin.
	 */
	StrawStack,
	/**
	 * An earth bund between a field's plots: a low ridge about 1.2 m across and 18 cm high, its top rounded and trodden,
	 * IronveilMapProps::FieldBundLength along X centred on the origin (stretched along X to fit a run).
	 */
	FieldBund,
	/**
	 * The furniture (IronveilMapProps), each with its back to +Y and its foot on the origin, at its real size: a sofa
	 * (2 x 0.88 m), a double bed (1.64 x 2.13 m, its head to +Y), a two-door wardrobe (1.15 m wide, 1.92 m tall), a
	 * sideboard (1.65 m wide, 90 cm tall), a steel shelving unit with goods (1.2 m wide, 2 m tall), the two kitchen
	 * base cabinets (60 cm wide, 86 cm tall) and the worktop over a run of them (1 m long, stretched to fit), a dining
	 * table (1.6 x 0.9 m) and a small table (1.2 x 0.7 m), both stretched to the size asked for, a desk (1.4 x 0.7 m) and
	 * a slatted crate (1.05 x 0.52 m, 55 cm high).
	 */
	Sofa,
	Bed,
	Wardrobe,
	Sideboard,
	ShelfUnit,
	CounterDoors,
	CounterDrawers,
	CounterTop,
	DiningTable,
	SmallTable,
	Desk,
	Crate,
	/** A filled sandbag, 1 m by 50 cm and 30 cm high, centred on the origin; its sewn end to -X, its tied end to +X. */
	Sandbag,
	/** The village's hand pump on its concrete apron (1.6 m square), the apron's top on the origin, its spout to -Y. */
	HandPump,
	/**
	 * The roofs' and walls' modelled parts (IronveilMapProps), each 100 cm along X centred on the origin and stretched
	 * along X to fit its run. One course of a tiled roof (clay tiles or slates) as laid on its deck: its upper edge on
	 * the origin, the course running down to +Y for its gauge (IronveilMapProps::TileGauge or SlateGauge) to its lower
	 * edge, which stands proud of the deck (+Z) as each course's lip stands over the one below; M_BD_Roof's instances
	 * draw its tiles at their true width however far it is stretched.
	 */
	RoofCourseTile,
	RoofCourseSlate,
	/** Half-round ridge tiles bedded in mortar along a ridge on the origin, the mortar running down into both pitches. */
	RidgeTile,
	RidgeSlate,
	/**
	 * One corrugated tin sheet (IronveilMapProps::TinSheetWidth across X centred on the origin, 1 m down +Y from its
	 * upper end on the origin, stretched to its length), its lower end lifted to ride over the sheet below; and the bent
	 * flashing capping a tin ridge on the origin, its flaps falling 20 degrees either side (stretched up for a steeper
	 * pitch). M_BD_Roof's tin instances paint them, one per tin look.
	 */
	TinSheet,
	TinRidge,
	/** A half-round gutter hung along an eave, its top rim on the origin, its back (against the fascia) to -Y. */
	Gutter,
	/**
	 * The top of a brick chimney 70 cm square, set on the stack's top at the origin: a corbelled course, a concrete cap
	 * with its sloped top and two clay pots.
	 */
	ChimneyTop,
	/** A parapet's coping: a concrete capping over a wall 20 cm thick, its foot on the origin, sloped and throated both sides. */
	Coping,
	/**
	 * A moulded band along a wall at a floor line: from the wall's face (Y = 0) out to -Y, centred on the origin's
	 * height, with a sloped top shedding the rain and a throated drip under it.
	 */
	Cornice,
	/** A sawn pine log 4.2 m long, 38 cm thick at its butt, along X and centred on the origin (end grain on its ends). */
	Log,
	/** A longer, thicker, more bowed pine log (4.6 m, 44 cm), for a pile's variety. */
	Log2,
	/** A felled pine's stump, its saw cut 48 cm up, its root buttresses running into the ground. */
	Stump,
	/** The tree the storm brought down: its root plate on end at the origin, the trunk lying 8 m along X. */
	FallenTree,
	/** A trimmed pine pole, 5 m along X and 10 cm in radius, centred on the origin: a shelter's plates and tie beams. */
	Pole,
	/** A sawn round of pine, 46 cm along X and 21 cm in radius, centred on the origin, straight: a chopping block. */
	LogRound,
	/**
	 * A house's dressing (IronveilMapHouseParts): a glazed casement leaf 75 x 165 hinged on its X = 0 edge (frame in
	 * slot 0, glass in slot 1); a louvred shutter of the same size; a panelled door leaf 75 x 250 (paint in slot 0)
	 * and a glazed one; a curtain drawn to one side; fence sections 2 m along X from their middle; yard things.
	 */
	WindowLeaf,
	LouvreShutter,
	DoorLeaf,
	DoorLeafGlazed,
	/** A ledged and braced plank leaf 75 x 250, hinged on X = 0: plank doors, and board shutters (scaled to a window). */
	DoorPlank,
	Curtain,
	FencePicket,
	FenceRail,
	FenceBamboo,
	GasBottle,
	WaterDrum,
	RoofTank,
	/** An air conditioner's outdoor unit, its back to a wall at +Y. */
	ACUnit,
	/** A satellite dish on its wall arm, the wall at Y = 0, the dish toward -Y. */
	SatelliteDish,
	GardenBench,
	WoodStack,
	ClayPots,
	/** Washing pegged along a sagging line from X = 0 to 2.6 m, the line at Z = 0, the cloths hanging below it. */
	Washing,
	/** A wall lantern, its plate on the wall at Y = 0, the lantern toward -Y. */
	WallLamp,
	/** A ceiling fan hanging from its rod (the ceiling at Z = 0), its blades 23 cm down. */
	CeilingFan,
	/** A 4 m run of a garden path's brick edging along X, bricks on end, their tops at Z = 0 and their face to -Y. */
	BrickEdging,
	/** A portable generator on its wheeled frame, 1 m long along X, its wheels at +X. */
	Generator,
	/** A garden's bollard light, 82 cm tall. */
	Bollard,
	/** A street litter bin, its lid's opening to -Y; red, or a placement's own paint. */
	LitterBin,
	/** A white plastic armchair facing +X. */
	PlasticChair,
	/** A round white plastic garden table. */
	PlasticTable,
	/**
	 * The temperate woods' conifers and their dead trees (IronveilMapTrees.cpp): the fir, a dense dark cone about 15 m
	 * high with boughs from 2.5 m; the tall pine, a bare trunk to about 7.5 m under flat needle clumps on stout limbs, about
	 * 15 m; the snag, a dead tree about 9 m high, bare broken limbs on weathered grey wood.
	 */
	Fir,
	TallPine,
	Snag,
	/**
	 * The temperate countryside's walls, fences and huts (IronveilMapBarriers): a board fence section (2 m), a precast
	 * concrete wall section (3 m) and the razor wire along its top, a chain-link section (3 m), a jersey barrier (3 m),
	 * the arched corrugated hut (12 x 7.6 m) and the greenhouse tunnel (15 x 6 m).
	 */
	FenceBoard,
	PrecastWall,
	RazorWire,
	ChainLink,
	JerseyBarrier,
	ArchHut,
	Greenhouse,
	/**
	 * A tarred timber power pole 9.4 m tall with its crossarm and insulators (another with a transformer on it), and the three
	 * wires of one span, a metre long, stretched from pole to pole (IronveilMapBarriers::PowerLines).
	 */
	PowerPole,
	PowerPoleTransformer,
	PowerWire,
	/**
	 * Cover clutter (IronveilMapProps): a round straw bale lying on its side, a pallet and a stack of six, a steel skip on
	 * castors and a burnt-out car on its rims.
	 */
	RoundBale,
	Pallet,
	PalletStack,
	Dumpster,
	CarWreck,
	/**
	 * Vehicles (IronveilMapProps, 2026-12-21 look-and-feel audit 1): a hatchback, the palace's saloon with its door open
	 * and a broken-down bus, each painted by the material it is placed with.
	 */
	Hatchback,
	Saloon,
	Bus,
	/**
	 * The quarry's gravel heap and crusher's hopper, and Signal Hill's satellite dish (IronveilMapProps, 2026-12-21
	 * look-and-feel audit 1). The heap is 1 m round its foot (IronveilMapProps::GravelHeapHeight high), scaled to each
	 * heap; placed with another material, it is rubble of that, or leaves.
	 */
	GravelHeap,
	Dish,
	Hopper,
	/**
	 * More shapes of the woods' trees, so no stand is one tree copied: a tall narrow and a broad old upright tree in
	 * autumn red beside TreeBroad2, a thinned narrow and a broad ragged fir beside Fir, and a second tall pine.
	 */
	TreeBroad4,
	TreeBroad5,
	Fir2,
	Fir3,
	TallPine2,
	/**
	 * The broadleaved set's second shapes and its other shrubs (IronveilMapBroadleaves, 2026-12-23): TreeRain, TreeRain2
	 * and Banyan are its oaks, TreeBroad, TreeBroad2 and TreeBroad4 its maples, TreeBroad3 its birch, TreeColumn2 its
	 * thorn tree, TreeBroad5 its half-bare old ash, Bush its low mound and Bush2 its tall vase. Retired 2026-12-25, one
	 * shape a species: TreeRain2, TreeBroad2, TreeBroad3, TreeColumn2 and TreeBroad5 now show the shape that was kept.
	 */
	Birch2,
	Thorn2,
	OldAsh2,
	Bramble,
	MoundRust,
	VaseRust,
	BrambleRust,
	/** A bush with most of its leaves down, chest to head high, and a bramble whose canes arch over and root again, under the knee. */
	BareBush,
	LowBramble,
	/**
	 * The conifers' other shapes (IronveilMapConifers, 2026-12-23): Fir and Fir2 are its firs grown in the open, Fir3 and
	 * FirForest2 those of the forest with a long bare stem, TallPine and TallPine2 its tall Scots pines, Snag its dead pole.
	 */
	FirForest2,
	FirThin,
	FirThin2,
	FirHalfDead,
	FirHalfDead2,
	PineOld,
	PineOld2,
	Snag2,
	/** Saplings 1.7, 2.9 and 4.6 m tall and a young pine: walked through, no collision. */
	FirSapling,
	FirSapling2,
	FirSapling3,
	PineSapling,
	/** Dead trunks beside Snag and Snag2: a tall one, leaning. */
	Snag3,
	Count
};

/**
 * The Bengal Delta's art, under /Game/Maps/BengalDelta/Art, made in code apart from the photographs:
 * - photographic textures (grass, moss, gravel, rock, brick, concrete, rust, wood, steel) from Epic's Starter Content,
 *   scaled down by IronveilMapPhotos, with drawn stand-ins should they be missing;
 * - tiling textures drawn per pixel (sand, mud, paddy, plaster, corrugated tin, asphalt, container ribs, the road
 *   markings and the tracks' ruts) and a water normal map;
 * - master materials: M_BD_Surface (a pattern projected in world space along the face's main axis, so boxes of any
 *   size show bricks at their real size; tinted per look by instances), M_BD_Terrain (photo grass and moss, gravel,
 *   sand, mud, paddy and rock on steep ground, blended by the terrain's vertex colours and slope, with normal maps),
 *   M_BD_Water (translucent, river-brown to sea-green by a mask), M_BD_Foliage (vertex colours, two-sided),
 *   M_BD_RoadPaved (asphalt with painted edge and centre lines), M_BD_RoadTrack (packed earth, ruts, grass between) and
 *   M_BD_Path (a footpath's one trodden band, its edges ragged with grass);
 * - meshes: a unit cube and cylinder for instanced building parts, a brick-kiln chimney, rocks, ship hulls (one cut
 *   open to fight inside), three small boats, a beach umbrella and a concrete railing's panel, post and rail; the plants
 *   and ground cover come from IronveilMapFoliage, the modelled props from IronveilMapProps.
 */
namespace IronveilMapArt
{
	struct FLibrary
	{
		UMaterialInterface* Surfaces[static_cast<int32>(EMapSurface::Count)] = {};
		UStaticMesh* Meshes[static_cast<int32>(EMapMesh::Count)] = {};
		/** What casts a mesh's shadow in its stead: a plain stand-in placed with every instance of it, which no view draws. */
		TMap<const UStaticMesh*, UStaticMesh*> ShadowCasters;
		UMaterialInterface* Terrain = nullptr;
		/** M_BD_TerrainDetail: a small map's terrain, its wear read from a ground texture (MakeGroundDetailInstance). */
		UMaterialInterface* TerrainDetail = nullptr;
		UMaterialInterface* Water = nullptr;
		/** The highway: asphalt with edge lines and a centre line. */
		UMaterialInterface* Road = nullptr;
		/** The local roads and town streets: older asphalt, unmarked, worn and crumbling at the edges. */
		UMaterialInterface* LocalRoad = nullptr;
		UMaterialInterface* DirtRoad = nullptr;
		/** The footpaths: one trodden band of earth, its edges ragged with grass. */
		UMaterialInterface* Path = nullptr;
		UMaterialInterface* Foliage = nullptr;
		/** The ground cover clumps, one per IronveilMapFoliage::ECover. */
		TArray<UStaticMesh*> GroundCover;
		/** The macro noise (T_BD_Macro) the ground, the grass and the plants vary by over tens of metres. */
		UTexture2D* Macro = nullptr;
		/** M_BD_Roof's instances: one course of clay tiles or of slates, and ridge tiles in clay and in grey. */
		UMaterialInterface* TileCourses = nullptr;
		UMaterialInterface* SlateCourses = nullptr;
		UMaterialInterface* ClayRidge = nullptr;
		UMaterialInterface* SlateRidge = nullptr;
		/** M_BD_Roof's instances painting the tin sheets, by tin look (EMapSurface::TinBlue and the others). */
		TMap<EMapSurface, UMaterialInterface*> TinSheets;
		/**
		 * The sky's clouds: photographed cumulus from horizon to zenith (SM_BD_SkyDome); or, where the project has no
		 * panorama, drawn ones over the whole map and out toward the horizon (SM_BD_CloudDome).
		 */
		UStaticMesh* CloudDome = nullptr;
		/** With the drawn clouds only (null with the photographed ones): a ring of side-on cumulus low over the far hills. */
		UStaticMesh* CloudBand = nullptr;
		/** The far shore (SM_BD_FarHills): two ranges of hazy hills round the sea, past the map's edge. */
		UStaticMesh* FarHills = nullptr;
		/** M_BD_ChainLink: galvanised wire in a diamond mesh, blended and two-sided, along a mesh's UVs. */
		UMaterialInterface* ChainLink = nullptr;
		/** M_BD_Skyline: one face of a power pylon (U 0 to 0.5) and of a radio mast (0.5 to 1), for the far skyline's towers. */
		UMaterialInterface* Skyline = nullptr;

		UMaterialInterface* Surface(EMapSurface Look) const { return Surfaces[static_cast<int32>(Look)]; }
		UStaticMesh* Mesh(EMapMesh Kind) const { return Meshes[static_cast<int32>(Kind)]; }
	};

	/**
	 * Where the generated art lives: the island's folder, or the slice's own when only the slice is made (SliceArtRoot),
	 * so working on the slice never changes the island. Set once, before anything is built.
	 */
	extern FString ArtRoot;
	extern const TCHAR* const SliceArtRoot;

	/**
	 * Where the pictured pylon's (FLibrary::Skyline) three pairs of arms end, in heights of the pylon out from its middle
	 * and up from its foot, and how far below an arm's end its cable hangs.
	 */
	inline constexpr int32 SkylineArms = 3;
	inline FVector2f SkylineArm(int32 Arm) { return Arm == 0 ? FVector2f(0.165f, 0.68f) : Arm == 1 ? FVector2f(0.21f, 0.79f) : FVector2f(0.145f, 0.9f); }
	inline constexpr float SkylineInsulator = 0.035f;
	/** Half the pictured pylon's width, and the mast's, at Y of its height; the towers' four faces lean in by it. */
	inline float SkylinePylonHalf(float Y) { return Y < 0.58f ? FMath::Lerp(0.085f, 0.027f, Y / 0.58f) : FMath::Lerp(0.027f, 0.014f, FMath::Min((Y - 0.58f) / 0.36f, 1.f)); }
	inline float SkylineMastHalf(float Y) { return FMath::Lerp(0.062f, 0.019f, FMath::Min(Y / 0.66f, 1.f)); }
	/** How far out from the mast's middle its platforms reach. */
	inline constexpr float SkylineMastDeck = 0.04f;

	/**
	 * The maps' sun as its light points (pitch, yaw): 27 degrees up in the south-west, low for long shadows. The sky
	 * dome turns its photographed clouds so their sun stands where this one does.
	 */
	inline const FRotator SunRotation(-27.f, 35.f, 0.f);

	/**
	 * The concrete railing's parts as modelled (cm): RailPanel's width, depth and height, and the heights over its foot
	 * of its top bar (from RailPanelTopBar up) and its middle bar (RailPanelMiddleBar to RailPanelMiddleBarTop), whose
	 * middles the two rails run through; RailPost's height and width; RailBar's length and section. The rail is
	 * slimmer than the panel's bars and the post, so it passes through them hidden and ends inside the last one.
	 */
	inline constexpr float RailPanelWidth = 100.f;
	inline constexpr float RailPanelDepth = 15.f;
	inline constexpr float RailPanelHeight = 95.f;
	inline constexpr float RailPanelTopBar = 80.f;
	inline constexpr float RailPanelMiddleBar = 42.f;
	inline constexpr float RailPanelMiddleBarTop = 56.f;
	inline constexpr float RailPostHeight = 90.f;
	inline constexpr float RailPostWidth = 16.f;
	inline constexpr float RailBarLength = 100.f;
	inline constexpr float RailBarWidth = 11.f;
	inline constexpr float RailBarDepth = 12.f;

	/**
	 * A small boat's lines (cm), as its hull mesh is drawn, for what is placed in and on it: bow toward +X, the keel's
	 * lowest point on Z = 0 under the origin, U running along it from the stern (0) to the stem (1). Its plan widens from
	 * the transom (or a pointed stern) to its widest at WidestAt and closes to the stem; its keel sweeps up to the stem
	 * (and to a pointed stern's post); its gunwale rises toward the ends by the sheer.
	 */
	struct FBoatHull
	{
		float Length = 800.f;
		float Beam = 230.f;
		/** Keel to gunwale where the gunwale is lowest. */
		float Depth = 95.f;
		/** How deep it floats (cm), always under the floor so the water never shows inside it. */
		float Draft = 30.f;
		/** The transom's width as a share of the beam; 0 for a pointed stern. */
		float Transom = 0.8f;
		float WidestAt = 0.45f;
		/** How full the plan stays toward the stem (and a pointed stern): 2 fine, 3 bluff. */
		float BowFullness = 2.f;
		float SternFullness = 2.f;
		/** Where (U) the gunwale is lowest, and how much higher it stands at the stem and at the stern. */
		float LowestAt = 0.5f;
		float SheerBow = 20.f;
		float SheerStern = 0.f;
		/**
		 * From where (U) the keel sweeps up to the stem, to StemDrop under the gunwale there: with StemPower as
		 * rise * t^StemPower (a raked stem), without it a quarter ellipse (upright at its head).
		 */
		float ForefootFrom = 0.55f;
		float StemDrop = 10.f;
		float StemPower = 0.f;
		/** A pointed stern's: to where (U) the keel sweeps up to the sternpost (a quarter ellipse), to SternDrop under the gunwale. */
		float AftfootTo = 0.f;
		float SternDrop = 10.f;
		/** The half-section from the keel (0, 0) out and up to the gunwale (1, 1), as shares of the half-beam and of the height. */
		TArray<FVector2f> Section;
		/** The section's points from this one up are rounded over (a round bilge); those below are hard chines. */
		int32 SmoothFrom = 0;
		/** The coloured band under the gunwale (0 for none), the shell's thickness, the floor's height over the keel. */
		float Band = 16.f;
		float Shell = 4.f;
		float FloorHeight = 40.f;
		/** The foredeck from DeckFrom to the stem, an aft deck from the stern to AftDeckTo (0 for none), and their camber (cm). */
		float DeckFrom = 0.8f;
		float AftDeckTo = 0.f;
		float Camber = 4.f;

		float X(float U) const { return (U - 0.5f) * Length; }
		float HalfBeam(float U) const;
		float Keel(float U) const;
		float Gunwale(float U) const;
		/** The deck's top over the middle at U (the gunwale raised by the camber). */
		float DeckTop(float U) const { return Gunwale(U) + Camber; }
		/** The half-section at U on the +Y side, keel to gunwale, as (Y, Z): the shell's outside, and its inside. */
		void SectionAt(float U, TArray<FVector2f>& Outside, TArray<FVector2f>& Inside) const;
		/** How far the inside of the shell stands from the middle at U and height Z (0 below its bottom). */
		float InsideHalfWidth(float U, float Z) const;
	};

	/** A small boat's lines (Kind: EMapMesh::Speedboat, EngineBoat or CountryBoat). */
	const FBoatHull& BoatHull(EMapMesh Kind);

	/**
	 * Builds every texture, material and mesh. WaterMask (sea 1, river 0 across the map, north up) tells the water
	 * material which colour to take where; it is made with the map's geography.
	 */
	bool Build(UTexture2D* WaterMask, float MapWorldSize, const FVector2D& MapWorldMin, FLibrary& Out);

	/** A texture saved under ArtRoot from linear colours (Size x Size, wrapping, with mips). */
	UTexture2D* SaveTexture(const FString& Name, int32 Size, const TArray<FLinearColor>& Pixels, bool bSRGB, bool bNormalMap, bool bWrap);

	/** M_BD_Terrain's scalar parameter: the world height (cm) of the water its ground meets, where it lays its wet band. */
	inline constexpr const TCHAR* TerrainWaterLevel = TEXT("WaterLevel");

	/**
	 * How far into the dry hillside a pixel lies, from its world position: 1 over the slope, 0 outside, the same oval
	 * edge as FIronveilMapGeography::DryHillsideWeight, broken by Noise (a 0..1 macro sample the material already takes,
	 * so no texture is added). The terrain and the grass both read it, so the ground and the grass on it dry together.
	 */
	FIronveilMaterialPin DryHillsideWeight(FIronveilMaterialGraph& Graph, const FIronveilMaterialPin& Noise);

	/** An instance of M_BD_Terrain saved under ArtRoot, for ground that meets water at another height than the map's. */
	UMaterialInterface* MakeTerrainInstance(UMaterialInterface* Terrain, const FString& Name, float WaterLevel);

	/** M_BD_TerrainDetail's parameters: its ground texture, and the world corner (cm) and side (cm) of the square it covers. */
	inline constexpr const TCHAR* TerrainGroundDetail = TEXT("GroundDetail");
	inline constexpr const TCHAR* TerrainDetailOriginX = TEXT("DetailOriginX");
	inline constexpr const TCHAR* TerrainDetailOriginY = TEXT("DetailOriginY");
	inline constexpr const TCHAR* TerrainDetailSize = TEXT("DetailSize");

	/**
	 * An instance of TerrainDetail saved as Package, laying Detail (IronveilMapTerrain::BuildGroundDetail) over Area
	 * (map metres, its larger side), for a small map's terrain tiles.
	 */
	UMaterialInterface* MakeGroundDetailInstance(UMaterialInterface* TerrainDetail, UTexture2D* Detail, const FBox2D& Area, const FString& Package);
}
