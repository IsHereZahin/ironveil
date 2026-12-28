#pragma once

#include "CoreMinimal.h"
#include "IronveilMapArt.h"
#include "World/IronveilMapInfo.h"

struct FIronveilShowcaseItem;

class FIronveilMapGeography;
class UItemDefinition;
class UMaterialInterface;
class UStaticMesh;
class UWorld;
struct FIronveilMapMarks;

/** How a placed piece collides. */
enum class EMapCollision : uint8
{
	/** Solid to everything (walls, floors, trunks). */
	Block,
	/** Decoration: walked and shot through. */
	None,
	/** Unseen but solid to players (the sea barrier and map edges). */
	Invisible,
	/**
	 * Unseen and solid to players only: the panel that keeps a player from slipping between a railing's posts.
	 * Shots and the camera pass through it, as they would between the posts.
	 */
	Railing,
	/** Unseen and solid to the shoulder camera only: it fills a window's opening. Players, shots, throwables and sight pass. */
	CameraPane,
	/** Unseen and solid to every camera and to nothing else: round what stands so far off a wall that a camera could hang in it. */
	CameraSolid
};

/** How far away a piece stops being drawn. */
enum class EMapCull : uint8
{
	/** Landmarks: always drawn. */
	Never,
	/** Building parts: 650 m. */
	Building,
	/** Trees: 320 m. */
	Tree,
	/** Furniture, vehicles and other props: 180 m. */
	Prop,
	/** Bushes, tea rows and small clutter: 110 m. */
	Small,
	/** Grass set down by hand: 50 m, as far as the long grass scattered round the player. */
	Grass,
	Count
};

/** How good the loot is somewhere (from the spec's places table). */
enum class ELootTier : uint8
{
	Basic,
	Medium,
	Good,
	Best
};

/**
 * What kind of place the loot lies in, which decides what it is: homes keep pistols, shotguns, bandages and light
 * gear; shops and offices a bit of everything; works and yards shotguns, frags and incendiaries; the army rifles,
 * scopes and heavy armour; the relief camp healing; warehouses and the port ammunition by the box, backpacks and
 * attachments; wrecks and crash sites the rare things. Auto follows the tier (basic homes up to high-value).
 */
enum class ELootTheme : uint8
{
	Auto,
	Residential,
	Commercial,
	Industrial,
	Military,
	Medical,
	Warehouse,
	HighValue
};

/**
 * A local frame for placing parts: a world origin and rotation, with local X along a building's width, Y along its
 * depth and Z up.
 */
struct FMapFrame
{
	FTransform Transform;

	FMapFrame() = default;
	FMapFrame(const FVector& Origin, float Yaw) : Transform(FRotator(0.f, Yaw, 0.f), Origin) {}
	explicit FMapFrame(const FTransform& InTransform) : Transform(InTransform) {}

	FVector World(const FVector& Local) const { return Transform.TransformPosition(Local); }
	FVector Local(const FVector& World) const { return Transform.InverseTransformPosition(World); }
	FQuat Rotation(const FQuat& Local = FQuat::Identity) const { return Transform.GetRotation() * Local; }
	FMapFrame Child(const FVector& LocalOrigin, float LocalYaw) const;
};

/**
 * Everything the Bengal Delta places besides its terrain: parts (boxes, cylinders and generated meshes) collected into
 * instanced mesh components per 200 m cell and look, so the whole map costs a few hundred draw calls; plus pickups,
 * spawn points, and the footprints that keep trees out of buildings and are drawn on the map picture.
 */
class FIronveilMapKit
{
public:
	FIronveilMapKit(const FIronveilMapGeography& InGeography, const IronveilMapArt::FLibrary& InArt, FIronveilMapMarks& InMarks);

	const FIronveilMapGeography& Geography;
	const IronveilMapArt::FLibrary& Art;
	FIronveilMapMarks& Marks;

	/** A box of Size (cm) centred at Center, turned by Rotation. */
	void Box(EMapSurface Look, const FVector& Center, const FVector& Size, const FQuat& Rotation = FQuat::Identity, EMapCollision Collision = EMapCollision::Block, EMapCull Cull = EMapCull::Building);
	void Box(const FMapFrame& Frame, EMapSurface Look, const FVector& LocalCenter, const FVector& Size, const FQuat& LocalRotation = FQuat::Identity,
		EMapCollision Collision = EMapCollision::Block, EMapCull Cull = EMapCull::Building);
	/**
	 * A thin finish laid over a built surface (a wall's lining, a skirting, a socle band): a box with no collision that
	 * casts no shadow, so it adds nothing to the physics or the shadow pass.
	 */
	void Finish(const FMapFrame& Frame, EMapSurface Look, const FVector& LocalCenter, const FVector& Size, EMapCull Cull = EMapCull::Prop);
	/** Something solid with nothing of its own to see: the body of a fence or a wall whose parts are drawn one by one. */
	void Solid(const FMapFrame& Frame, const FVector& LocalCenter, const FVector& Size, const FQuat& LocalRotation = FQuat::Identity, EMapCull Cull = EMapCull::Prop);
	/** Fills a window's opening for the shoulder camera alone (EMapCollision::CameraPane). */
	void CameraPane(const FMapFrame& Frame, const FVector& LocalCenter, const FVector& Size);
	/** Keeps cameras out of something players walk and shoot past (EMapCollision::CameraSolid). */
	void CameraSolid(const FMapFrame& Frame, const FVector& LocalCenter, const FVector& Size);
	/** An upright cylinder Diameter across and Height tall, centred at Center (turned by Rotation). */
	void Cylinder(EMapSurface Look, const FVector& Center, float Diameter, float Height, const FQuat& Rotation = FQuat::Identity,
		EMapCollision Collision = EMapCollision::Block, EMapCull Cull = EMapCull::Building);
	/**
	 * A generated mesh with its own material (or Look's), at Transform. A plant stands as its approved kind
	 * (ApprovedPlant), and a bush past the map's few is left out: false when nothing was placed.
	 */
	bool Mesh(EMapMesh Kind, const FTransform& Transform, EMapCollision Collision, EMapCull Cull, UMaterialInterface* Material = nullptr, bool bCastShadow = true);
	/**
	 * A ground cover clump (one of the library's GroundCover meshes, or a mesh in their material) set down at Transform,
	 * where the cover map's cells are too coarse to put it (a wall's foot): no collision, and by default no shadow and
	 * drawn as far as the clumps scattered round the player.
	 */
	void Clump(UStaticMesh* ClumpMesh, const FTransform& Transform, EMapCull Cull = EMapCull::Grass, bool bCastShadow = false);
	/**
	 * A mesh from outside the library (a photo scan) set down at Transform in its own materials, solid or not as Collision
	 * says; false, and nothing placed, where it is null. AuditKeepClear tests a solid one by its own box.
	 */
	bool Prop(UStaticMesh* PropMesh, const FTransform& Transform, EMapCollision Collision, EMapCull Cull, bool bCastShadow = true);
	/**
	 * A room's contents set down at Transform: nothing solid, no shadow, and (unlike Prop's) its box is not taken for
	 * something the walls round it stand against, whose hidden faces a merge leaves out.
	 */
	void Indoors(UStaticMesh* RoomMesh, const FTransform& Transform, EMapCull Cull);
	/** From here on Mesh lays StandIn, in its own materials, wherever Kind is asked for: the same pivot and box, a scan's look. */
	void Substitute(EMapMesh Kind, UStaticMesh* StandIn);
	/**
	 * The map's palette of plants: spreading, upright, slim and bushy trees, the pine, coconut palm, bamboo, banana,
	 * the mangrove (two growths) and two shrubs; the garden trees stand as the nearest of them.
	 */
	static EMapMesh ApprovedPlant(EMapMesh Kind);

	void Pickup(const FVector& FloorLocation, TSubclassOf<UItemDefinition> Item, int32 Count);

	/**
	 * Whether the map has room for one more object of Kind: it holds at most Limit of each (one of every design, as the
	 * user asked; one bus, two cars). Counts it when it does. Every builder asks before it builds, so the first place
	 * to build a design keeps it and no copy of it stands anywhere else.
	 */
	bool Allow(const FString& Kind, int32 Limit = 1);
	/**
	 * One to three items for the tier and the kind of place, up to Spread cm round FloorLocation along the world's axes,
	 * a weapon's ammunition Spread beyond it.
	 */
	void Loot(const FVector& FloorLocation, ELootTier Tier, FRandomStream& Random, ELootTheme Theme = ELootTheme::Auto, float Spread = 45.f);
	void Spawn(const FVector& FloorLocation, float Yaw, FName Tag);

	/** Keeps trees and scattered props out of a footprint (map metres; Yaw as for parts). */
	void Reserve(const FVector2D& CenterMetres, const FVector2D& HalfSizeMetres, float Yaw, double Clearance = 2.0);
	/**
	 * Whether a point lies at least Clearance metres off all ground that is kept. With bUpToWalls the open ground round a
	 * building counts as free, only the building itself does not: for what is stacked against its wall.
	 */
	bool IsFree(const FVector2D& Metres, double Clearance = 0.0, bool bUpToWalls = false) const;
	/**
	 * Something standing on a road on purpose (a vehicle, a gate's boom, a checkpoint's barriers), which the road walks go
	 * round: footprints in map metres, Yaw as for parts.
	 */
	void AddRoadObstacle(const FVector2D& CenterMetres, const FVector2D& HalfSizeMetres, float Yaw);
	bool IsRoadObstacle(const FVector2D& Metres, double Clearance) const;
	/** Reserves the footprint, draws it on the map picture and remembers it as a structure's. */
	void Footprint(const FVector2D& CenterMetres, const FVector2D& HalfSizeMetres, float Yaw, const FLinearColor& MapColor);
	/**
	 * Whether a point (design metres) is at least Clearance metres from every structure's footprint (buildings, sheds,
	 * towers, stalls): where a tree's crown can spread without growing through a wall or a roof. With StandingOn, the
	 * structures whose footprint holds that point are left out: the podium or the landing a building stands on.
	 */
	bool ClearOfStructures(const FVector2D& Metres, double Clearance, const FVector2D* StandingOn = nullptr) const;
	/** A structure's footprint as Footprint keeps it (map metres): its centre, its half size and the direction of its local X. */
	struct FStructureFootprint
	{
		FVector2D Center;
		FVector2D HalfSize;
		FVector2D AxisX;
	};
	/** Every structure's footprint so far, in the order they were built. */
	TArray<FStructureFootprint> GetStructureFootprints() const;
	/**
	 * Whether a tree whose crown reaches Crown metres can stand at Metres (design metres) and keep its distance from
	 * every tree already planted (every Mesh with EMapCull::Tree): at least MinTreeGap trunk to trunk, more for big
	 * crowns, so woods stand as groves a player can see and move through rather than one wall of leaves.
	 */
	bool HasRoomForTree(const FVector2D& Metres, double Crown, double MinGap = MinTreeGap) const;
	/** The least distance between two trees' trunks (metres). */
	static constexpr double MinTreeGap = 7.5;
	int32 TreeCount() const { return Trees.Num(); }
	/** Every tree planted so far: where its trunk stands (world cm), its kind and its scale. */
	void EachTree(TFunctionRef<void(const FVector2D& World, EMapMesh Kind, float Scale)> Visit) const;
	/**
	 * Logs the plants placed, kind by kind ("Plant mix|kind|count|same-kind neighbour %"): how many of each, and how
	 * often a tree's nearest neighbour is of its own kind, so a grove repeating one design shows in the log.
	 */
	void LogPlantMix() const;
	/** Every tree whose trunk stands within Reach metres (20 m or less) of a point (design metres): how far, its crown's reach (metres) and its kind. */
	void EachTreeNear(const FVector2D& Metres, double Reach, TFunctionRef<void(double Away, double Crown, EMapMesh Kind)> Visit) const;
	/**
	 * How far (metres) the nearest tree's trunk stands from a point (design metres), at most Reach (20 m or less), and
	 * that tree's crown reach (0 when none is that near) and kind (left as it is when none is).
	 */
	double DistanceToTree(const FVector2D& Metres, double Reach, double* OutCrown = nullptr, EMapMesh* OutKind = nullptr) const;
	/** How many trees' trunks stand within Reach metres (20 m or less) of a point (design metres): how wooded it is. */
	int32 TreesWithin(const FVector2D& Metres, double Reach) const;
	/** Something low and dense stands there, Reach metres round (a shrub, a stone among them; 4 m or less): the ground's own colour is darker under it. */
	void DarkFoot(const FVector2D& Metres, double Reach);
	/** How dark that makes the ground at Metres: 1 under such a thing, 0 from its Reach on. */
	double DarkFootAt(const FVector2D& Metres) const;
	/** How many of each kind of object the map holds (Allow), and how many more were asked for and left out. */
	const TMap<FString, int32>& GetAllowed() const { return Allowed; }
	const TMap<FString, int32>& GetRefused() const { return Refused; }
	/** Starts the counts again (the showcase builds each object as if it stood alone). */
	void ResetAllowed()
	{
		Allowed.Reset();
		Refused.Reset();
	}

	/**
	 * A way a player must be able to walk, through Points on the floor (world cm) in order: a building's entrance and
	 * stairs to its top, a bridge, a way out of a river. Development builds walk every one (`ironveil.WalkRoutes`).
	 */
	void Route(const FString& Name, TArray<FVector> Points);
	const TArray<FIronveilWalkRoute>& GetRoutes() const { return Routes; }

	/**
	 * Marks the space just outside a door or a window a player climbs through (world centre, half sizes along a frame
	 * turned by Yaw, from Bottom to Top in world cm): nothing solid may stand there. AuditKeepClear reports what does.
	 */
	void KeepClear(const FString& What, const FVector& Center, const FVector2D& HalfSize, float Yaw, float Bottom, float Top);
	/** Logs every solid piece standing in a door's or a window's clear space; returns how many there are. */
	int32 AuditKeepClear() const;
	/**
	 * What stands on the ground so far and is solid enough to get behind: every solid piece at least LeastHeight cm tall over
	 * the ground and half a metre long, as its box on the map (map metres); a tree by its trunk.
	 */
	TArray<FBox2D> CoverOnGround(double LeastHeight) const;
	/**
	 * What stands heavily on the ground in a building's shade, by its footprint (map metres), ToSun the way to the sun on the
	 * map: there it throws no shadow of its own, and seems to hover unless the ground under it is darkened.
	 */
	TArray<FStructureFootprint> HeavyInShade(const FVector2D& ToSun) const;
	/** Whether a point (map metres of the current design) lies within Radius metres of a door's or a window's clear space. */
	bool NearKeepClear(const FVector2D& Metres, double Radius) const;

	/**
	 * Builds what is laid between BeginMerge and EndMerge as one mesh (slice review D6, 2026-12-22: buildings read as
	 * instanced cubes): the boxes, finishes, cylinders and gable prisms in a walls' look (M_BD_Surface), their edges
	 * bevelled, and on every vertex the height of the top the rain runs off above it and its height over the ground,
	 * for the walls' streaks and dirty foot. What collides keeps its boxes, hidden. Saved as Root/SM_<Name>; everything
	 * else (glass, roofs, furniture, plants) stays instanced.
	 */
	void BeginMerge(const FString& Root, const FString& Name);
	/** Saves the merged mesh (and a plain far version) and starts placing parts one by one again. */
	void EndMerge();
	/** A room inside the building being merged (its box in In), so its walls are finished as a room's and the outer ones never are. */
	void InsideRoom(const FMapFrame& In, const FBox& Local, bool bUnderRoof = false);
	/** Whether parts laid now go into one mesh, so small ones (a rafter's end, a fence's every board) cost no instance each. */
	bool IsMerging() const { return bMerging; }

	/** Creates the instanced components, merged meshes, pickups and spawn points in World. */
	void Place(UWorld& World) const;
	int32 NumInstances() const;
	int32 NumPickups() const { return Pickups.Num(); }

private:
	struct FGroupKey
	{
		UStaticMesh* Mesh = nullptr;
		UMaterialInterface* Material = nullptr;
		EMapCollision Collision = EMapCollision::Block;
		EMapCull Cull = EMapCull::Building;
		bool bCastShadow = true;
		/** Collision only: the part is drawn in a merged mesh (BeginMerge). */
		bool bHidden = false;
		FIntPoint Cell;

		bool operator==(const FGroupKey& Other) const
		{
			return Mesh == Other.Mesh && Material == Other.Material && Collision == Other.Collision && Cull == Other.Cull && bCastShadow == Other.bCastShadow &&
				bHidden == Other.bHidden && Cell == Other.Cell;
		}
		friend uint32 GetTypeHash(const FGroupKey& Key)
		{
			return HashCombine(HashCombine(GetTypeHash(Key.Mesh), GetTypeHash(Key.Material)),
				HashCombine(GetTypeHash(Key.Cell), static_cast<uint32>(Key.Collision) * 31u + static_cast<uint32>(Key.Cull) * 7u + (Key.bCastShadow ? 1u : 0u) +
					(Key.bHidden ? 2u : 0u)));
		}
	};
	void Add(const FGroupKey& Key, const FTransform& Transform);
	void StopCameras(const FMapFrame& Frame, const FVector& LocalCenter, const FVector& Size, EMapCollision Collision);
	/** Takes a part into the merge under way, if it is one a merged mesh draws; its collision stays as a hidden part. */
	bool Merge(const FGroupKey& Key, const FTransform& Transform);

	/** A part taken into a merge: its shape (Cube, Cylinder or Prism), material and placing. */
	struct FMergePiece
	{
		EMapMesh Shape = EMapMesh::Cube;
		UMaterialInterface* Material = nullptr;
		FTransform Transform;
	};
	TArray<FMergePiece> MergePieces;
	/**
	 * The world boxes of the parts placed during a merge that it does not draw (a cornice, roof sheets, an arch's
	 * shell): ledges the rain drips from, and shelter over the walls under them.
	 */
	TArray<FBox> MergeOthers;
	struct FMergeRoom
	{
		FTransform Frame;
		FBox Box;
		bool bUnderRoof = false;
	};
	/** The rooms of what is being merged (InsideRoom). */
	TArray<FMergeRoom> MergeRooms;
	/** The meshes from outside the library that may be solid (Prop), and what stands in for a library mesh (Substitute). */
	TSet<UStaticMesh*> SolidProps;
	TMap<EMapMesh, UStaticMesh*> StandIns;
	bool bMerging = false;
	FString MergeRoot;
	FString MergeName;
	/** A merged mesh to place: its asset, where its origin stands, its name and how far it is drawn. */
	struct FMergedMesh
	{
		UStaticMesh* Mesh = nullptr;
		/** What casts its shadow, in one draw call (IronveilMapFar); null leaves the drawn mesh to cast it. */
		UStaticMesh* Shadow = nullptr;
		FVector Origin;
		FString Name;
	};
	TArray<FMergedMesh> MergedMeshes;

	struct FPickupPlacement
	{
		FVector Location;
		TSubclassOf<UItemDefinition> Item;
		int32 Count;
	};
	struct FSpawnPlacement
	{
		FVector Location;
		float Yaw;
		FName Tag;
	};
	struct FReserved
	{
		FVector2D Center;
		FVector2D HalfSize;
		double Cos;
		double Sin;
		/** How much of HalfSize is the open ground kept round a building (Footprint), in metres. */
		double Margin = 0.0;
	};

	TMap<FGroupKey, TArray<FTransform>> Groups;
	struct FClearZone
	{
		FString What;
		FVector2D Center;
		FVector2D Half;
		FVector2D AxisX;
		float Bottom;
		float Top;
	};
	TArray<FClearZone> ClearZones;
	TArray<FPickupPlacement> Pickups;
	TArray<FSpawnPlacement> Spawns;
	TArray<FReserved> Reserved;
	TArray<FIronveilWalkRoute> Routes;
	TMap<FString, int32> Allowed;
	TMap<FString, int32> Refused;
	/** Reserved footprints bucketed by 50 m cell. */
	TMap<FIntPoint, TArray<int32>> ReservedCells;
	/** Structures' footprints (Footprint), bucketed the same way. */
	TArray<FReserved> Structures;
	TMap<FIntPoint, TArray<int32>> StructureCells;
	TArray<FReserved> RoadObstacles;
	/** Every tree planted (world cm, and its crown's reach in metres at its scale), bucketed by 20 m cell. */
	struct FTreeSpot
	{
		FVector2D World;
		float Crown;
		EMapMesh Kind;
	};
	TArray<FTreeSpot> Trees;
	TMap<FIntPoint, TArray<int32>> TreeCells;
	/** Every DarkFoot, its Reach in Z (metres), bucketed by 4 m cell. */
	TMap<FIntPoint, TArray<FVector>> DarkFeet;
};

/** A room ready to be furnished by hand (FBuildingSpec::Furnish). */
struct FRoomSpace
{
	/** The building's own frame: local X along its front, the front at local -Y, its ground floor at zero. */
	FMapFrame Frame;
	/** The floor inside the room's walls, in that frame. */
	FBox2D Inner = FBox2D(ForceInit);
	float FloorZ = 0.f;
	float Height = 300.f;
	int32 Floor = 0;
	/** The stair core's walls, which stand in the room (not valid where it has none). */
	FBox2D Core = FBox2D(ForceInit);
	/** Whether a box of the floor is clear of doorways, windows used as ways in and the ways through. */
	TFunction<bool(const FBox2D&)> IsClear;
	/** The floor its pieces take: loot keeps clear of them. */
	TArray<FBox2D>* Taken = nullptr;
};

/** What a building generator needs; sizes in cm. */
struct FBuildingSpec
{
	enum class ERoof : uint8
	{
		Flat,
		Gable,
		Shed,
		/** Two pitches each side, steep below and shallow above (a Dutch barn's roof). */
		Gambrel
	};

	FVector2D Center;
	/**
	 * The ground floor's height (world cm) when the building stands on something built for it (a podium or terrace at
	 * that height all round its doors); 0 finds it from the ground under it.
	 */
	float FloorZ = 0.f;
	/** What it is ("Townhouse", "Barracks"), for the walk check's log. */
	FString Label = TEXT("Building");
	float Yaw = 0.f;
	float Width = 1000.f;
	float Depth = 800.f;
	int32 Floors = 1;
	float FloorHeight = 320.f;
	EMapSurface Wall = EMapSurface::PlasterCream;
	EMapSurface Trim = EMapSurface::Trim;
	EMapSurface Roof = EMapSurface::Concrete;
	EMapSurface FloorLook = EMapSurface::ConcreteDark;
	ERoof RoofKind = ERoof::Flat;
	/** Pitch of a gable roof (or a gambrel's upper slopes), in degrees: European houses run 35 to 45. */
	float RoofPitch = 20.f;
	/** The ridge runs front to back, so a gable end faces the street, instead of side to side. */
	bool bRidgeAlongDepth = false;
	/** Brick chimneys standing through a pitched roof at the ends of its ridge (0 to 2). */
	int32 Chimneys = 0;
	/** Painted shutters folded back flat beside the windows, where the wall beside each has room for them. */
	bool bShutters = false;
	EMapSurface ShutterLook = EMapSurface::PaintGreen;
	/** Louvred shutters, or ledged boards (a farm's). */
	bool bBoardShutters = false;

	// The dressing that makes a wall a house's (2026-12-14: walls read as one flat finish, inside and out, on cut stone).
	// A field left at Count takes the default its comment gives.

	/**
	 * A darker band round the foot of the walls, up to SocleHeight over the floor, and the plinth below it (and the steps
	 * outside its doors unless StepLook says otherwise): it grounds the house and hides where the wall meets the ground.
	 */
	EMapSurface Socle = EMapSurface::RenderGrey;
	float SocleHeight = 30.f;
	/** The steps, landings and balconies outside its doors (Count: the socle's). */
	EMapSurface StepLook = EMapSurface::Count;
	/** The upper floors' outer walls, gables and parapet (Count: Wall): brick below and render above. */
	EMapSurface UpperWall = EMapSurface::Count;
	/**
	 * The rooms' walls: a lining on the outer walls' inner faces, and the partitions (Count: lime white, or the wall itself
	 * where it is tin, timber, bamboo or earth, which show inside too).
	 */
	EMapSurface Interior = EMapSurface::Count;
	/** The rooms over the ground floor's, without the dado (Count: as on the ground floor): a flat papered over a shop. */
	EMapSurface UpperInterior = EMapSurface::Count;
	/** A dado up the rooms' walls to DadoHeight (Count: none), and the skirting along their foot (Count: none). */
	EMapSurface Dado = EMapSurface::Count;
	float DadoHeight = 110.f;
	EMapSurface Skirting = EMapSurface::WoodDark;
	/** What fills the windows. */
	enum class EWindows : uint8
	{
		/** Two glazed casement leaves opened into the room (European houses). */
		Casement,
		/** Two glazed leaves opened out flat against the wall (Bengal houses, flats). */
		SteelOut,
		/** Two plank shutters opened out flat, no glass (farms, tin and mud houses). */
		Board,
		/** A woven flap hinged at its head, propped out (a bamboo hut). */
		Flap,
		/** Bare openings (sheds, workshops). */
		None
	};
	EWindows Windows = EWindows::Casement;
	/** The casement or steel leaves' paint (Count: Trim). */
	EMapSurface FrameLook = EMapSurface::Count;
	/**
	 * Its windows glazed, their panes set back in the wall (IronveilMapFittings): players see and shoot through them but do
	 * not climb them. One window on each floor, at the back where there is one, stays open as the way in and out.
	 */
	bool bGlazed = false;
	/**
	 * What stands in the windows left open to climb through, in a merged building whose windows have no leaves of their own
	 * (EWindows::None): never a bare hole (gate 1, 2026-12-23).
	 */
	enum class EOpenWindows : uint8
	{
		/** Its two sashes swung out on their hinges. */
		Swung,
		/** Its glazing broken out, splinters left in the frame. */
		Broken,
		/** A plank shutter hinged at the head, propped out on a stick. */
		Propped,
		/** A barn's: propped shutters and broken windows by turns. */
		Mixed
	};
	EOpenWindows OpenWindows = EOpenWindows::Swung;
	/** Meters, pipes, vents, lamps and cables on its outer walls (IronveilMapFittings), by what it is used for. */
	bool bFittings = false;
	/** A striped awning over a shop front (Count: none). */
	EMapSurface AwningLook = EMapSurface::Count;
	/** Curtains drawn back beside each window inside (CurtainLook; Count: the furniture's fabric). */
	bool bCurtains = false;
	/** Held back by a band at two thirds of their height (a merged building's); else they hang free. */
	bool bTiedCurtains = true;
	EMapSurface CurtainLook = EMapSurface::Count;
	/** A roller blind in CurtainLook pulled part way down inside each window, its foot over a standing player's head. */
	bool bBlinds = false;
	/** What stands over the windows and doors outside (instead of the plain head moulding). */
	enum class EHood : uint8
	{
		None,
		/** A rendered architrave round three sides, its head deeper. */
		Surround,
		/** A concrete sunshade slab over every opening (the Bengal pakka house's chajja). */
		Chajja,
		/** A timber lintel over each opening. */
		Lintel,
		/** A brick lintel, a course of bricks on end. */
		BrickLintel,
		/** A tin sheet on two brackets. */
		TinHood
	};
	EHood Hood = EHood::None;
	/** The surround's or the chajja's look (Count: Trim). */
	EMapSurface HoodLook = EMapSurface::Count;
	/** What marks the floor lines outside. */
	enum class EFloorBand : uint8
	{
		Cornice,
		/** The slab's edge showing as a plain band (a concrete-framed house's). */
		SlabEdge,
		None
	};
	EFloorBand FloorBand = EFloorBand::Cornice;
	/** The band's look (Count: Trim). */
	EMapSurface BandLook = EMapSurface::Count;
	/** What dresses the four corners. */
	enum class ECorners : uint8
	{
		None,
		/** Dressed blocks, long and short in turn. */
		Quoins,
		/** A flat pilaster up each corner. */
		Pilaster,
		/** The concrete frame's columns showing at the corners (a Bengal pakka house's). */
		Columns,
		/** Timber corner boards (a clad house's). */
		Boards
	};
	ECorners Corners = ECorners::None;
	/** The corners' look (Count: Trim). */
	EMapSurface CornerLook = EMapSurface::Count;
	/** The leaves of its outer doors, folded back inside against the wall where it has room for them. */
	enum class EDoors : uint8
	{
		Panelled,
		/** Glazed above the lock rail (a flat's or a shop house's). */
		Glazed,
		/** Ledged and braced planks (a farm's, a village house's). */
		Plank,
		/** Open doorways. */
		None
	};
	EDoors Doors = EDoors::Panelled;
	EMapSurface DoorLook = EMapSurface::WoodDark;
	/** A lantern on the wall beside the front door. */
	bool bDoorLamp = false;
	/** Furnishes a room by hand and returns true, or leaves it to the usual furniture (IronveilMapRooms). */
	TFunction<bool(FIronveilMapKit&, const FRoomSpace&)> Furnish;
	/** The upper storeys' floors (Count: FloorLook), and what the stair's steps are of (Count: FloorLook). */
	EMapSurface UpperFloorLook = EMapSurface::Count;
	EMapSurface StairLook = EMapSurface::Count;
	/** What hangs from each room's ceiling. */
	enum class EFittings : uint8
	{
		None,
		/** A lamp with a shade on a short cord (European homes). */
		Pendant,
		/** A ceiling fan (Bengal homes, flats, shops). */
		Fan
	};
	EFittings Fittings = EFittings::None;
	/** How far a pitched roof's eaves and verges reach past the walls (cm). */
	float Eave = 45.f;
	/** Air conditioners' outdoor units on the back and side walls, between the windows (up to this many). */
	int32 WallUnits = 0;
	/** A satellite dish on a side wall up by the roof. */
	bool bDish = false;
	/** A small pitched canopy over the front door, and a frame round it. */
	bool bDoorCanopy = false;
	/** A louvred vent high in each free gable end of a gable roof, in the trim. */
	bool bGableVents = false;
	/**
	 * A deck this deep along the front at the floor's height, built by the caller (a bungalow's veranda): the front
	 * door's steps go down from its front edge instead of from the wall.
	 */
	float Porch = 0.f;
	/** How wide the steps up to the front door are (0: a little wider than the door). */
	float FrontStepsWidth = 0.f;
	/** What is laid on the ground in front of the front door, at the foot of its steps. */
	enum class EFrontage : uint8
	{
		/** Nothing (a building whose door gives straight on to a yard or a platform). */
		None,
		/**
		 * A paved landing as wide as the steps and a little more; where a road or lane lies a few metres in front, the
		 * paving runs on to it and meets its surface flush. The back door gets the same.
		 */
		Landing,
		/** A path the steps' width out to a garden gate FrontageDepth from the door's wall, and on to a road beyond it. */
		Path,
		/**
		 * A forecourt FrontageWidth by FrontageDepth, centred on the door, its top a little over the ground with a kerb
		 * round it, for a road that ends on it (the road's end runs just under its front edge).
		 */
		Court
	};
	EFrontage Frontage = EFrontage::Landing;
	float FrontageWidth = 0.f;
	float FrontageDepth = 0.f;
	EMapSurface FrontageLook = EMapSurface::Concrete;
	/** Where the front door stands, as a share of the width; below 0 it is chosen at random. */
	float DoorAt = -1.f;
	/**
	 * How its floors are planned (Local/Design/House_Architecture_Spec.md): rooms first, then the windows they need.
	 * Every room is 5 m across or more. A home has one room a floor, or two side by side with the stair in the front
	 * door's; Auto is a central hall.
	 */
	enum class EPlan : uint8
	{
		Auto,
		/**
		 * A hall from the front door to the stair, rooms either side of it (public at the front, service behind), side by
		 * side along a long building (a hotel, a school, offices); a home's two rooms either side of its middle.
		 */
		CentralHall,
		/** The stair along one side (the party wall's): a home's floors one room each. */
		SideHall,
		/** A double-height hall at the centre, galleries round its void upstairs, formal rooms either side. */
		GreatHall,
		/** One room a floor (a barn, a warehouse, a store). */
		Open,
		/** One great room through the ground floor (a barn conversion's living, dining and kitchen), bedrooms off a landing above. */
		GreatRoom
	};
	EPlan Plan = EPlan::Auto;
	/** What its rooms are for: a home's living rooms and bedrooms, a hotel's guest rooms, classrooms, offices. */
	enum class EUse : uint8
	{
		Home,
		Hotel,
		School,
		Office,
		/** An office at the front of the ground floor, bunk rooms behind and upstairs (barracks, a police post). */
		Barracks,
		/** Shelves along the walls and the floor left open (a warehouse, a barn, a store, a palace's kitchen block). */
		Store
	};
	EUse Use = EUse::Home;
	/**
	 * The left (-X) or right (+X) wall stands against another building (half of a pair, a terrace, a wing): the
	 * roof stops flush over it instead of overhanging into its neighbour.
	 */
	bool bFlushLeft = false;
	bool bFlushRight = false;
	/** A back door on wide buildings (off for a terrace house or half of a pair, whose back is shared). */
	bool bBackDoor = true;
	bool bEnterable = true;
	/** Stairs on to a flat roof (a little stair house on top). */
	bool bRoofAccess = false;
	/** Ground floor opened to the street with a shutter (Old Town shops). */
	bool bShopFront = false;
	/** The shop front's sign board over the shutter box (Count: one of a few at random). */
	EMapSurface SignLook = EMapSurface::Count;
	/**
	 * The shop's name painted on a panel laid over the sign board's face: a 100 cm square in the XZ plane facing -Y, its
	 * UVs over the whole of it, stretched to the board (null: the board left plain).
	 */
	UStaticMesh* SignArt = nullptr;
	/**
	 * Spans of the ground floor's front wall kept free of windows, each its centre (cm along the building's X from its
	 * centre) and width: where the caller fixes something to the wall outside, such as a barn's roller door.
	 */
	TArray<FVector2f> FrontBlanks;
	/** One of the map's two tall landmarks (the palace, the manor): the only buildings allowed a third floor. */
	bool bLandmark = false;
	/** Its upper floor reached by a stair outside, built by its design (a small village house): no stair core inside. */
	bool bOutsideStair = false;
	/**
	 * Balconies on the upper floors' front: one to a floor, each with a door from the room behind it level with the
	 * floor, their places along the front staggered floor by floor so none is ever over another.
	 */
	bool bBalconies = false;
	/** With bBalconies: just one, on the first upper floor, in the middle of the front (a narrow townhouse's). */
	bool bSingleMiddleBalcony = false;
	/**
	 * A door in an upper floor's front wall, X from the front's middle, level with that floor, out on to something the
	 * caller builds there (a portico's roof) reaching Reach (cm) out from the wall at the floor's height.
	 */
	struct FUpperDoor
	{
		int32 Floor = 1;
		float X = 0.f;
		float Reach = 150.f;
	};
	TArray<FUpperDoor> UpperDoors;
	/** Black water tanks on a flat roof. */
	bool bRoofTanks = false;
	/** Rows of tables (a garment factory's floors). */
	bool bWorkTables = false;
	int32 LootSpotsPerFloor = 1;
	ELootTier Loot = ELootTier::Medium;
	ELootTheme LootTheme = ELootTheme::Auto;
	int32 Seed = 0;
	FLinearColor MapColor = FLinearColor(0.62f, 0.6f, 0.58f);
};

/** A gap in a wall: its middle along the wall, its width, and its bottom and top above the wall's foot (cm). */
struct FMapOpening
{
	float Center = 0.f;
	float Width = 100.f;
	float Bottom = 0.f;
	float Top = 220.f;
	/** Windows get a sill. */
	bool bWindow = false;
};

namespace IronveilMapBuild
{
	/**
	 * A wall along the frame's local X from Start for Length, centred on local Y = Y, from Z0 for Height, with
	 * openings (positions from Start). Outward (+1 or -1 along local Y) is the side its sills stand out on. bHeadMould: a
	 * moulding over each window outside (off where the building's hood stands there instead).
	 */
	void Wall(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapSurface Look, EMapSurface Trim, float Start, float Length, float Y, float Z0, float Height,
		TArray<FMapOpening> Openings, float Outward, float Thickness = 20.f, bool bHeadMould = true);

	/** A slab over Min..Max (local XY) with its top at Top, leaving out Hole when it is valid. */
	void Slab(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapSurface Look, const FVector2D& Min, const FVector2D& Max, float Top, const FBox2D& Hole, float Thickness = 20.f);

	/** The highest ground under a footprint (and the lowest, in OutLowest). */
	float GroundUnder(const FIronveilMapKit& Kit, const FVector2D& CenterMetres, float Yaw, float Width, float Depth, float& OutLowest);

	/**
	 * A building on the ground at Spec.Center: plinth, walls with doors and windows, floors and stairs, roof, contents.
	 * Never more than three floors, so a town stays low enough to see across.
	 */
	void Building(FIronveilMapKit& Kit, const FBuildingSpec& Spec);

	/**
	 * A pitched roof over a box Length along the frame's X and Span across it, from walls topped at Top: two slopes
	 * meeting at a ridge along X, overhanging the walls, with triangular gable ends in WallLook filling the ends. A roof
	 * of clay tiles or slates (RoofPanel) also gets ridge tiles, barge boards along its verges and fascias along its
	 * eaves in TrimLook, and, with bGutters, gutters along its eaves with a downpipe from each down its wall. Overhang: how
	 * far the eaves and verges reach past the walls.
	 */
	void PitchedRoof(FIronveilMapKit& Kit, const FMapFrame& Frame, float Length, float Span, float Top, float PitchDegrees, EMapSurface RoofLook, EMapSurface WallLook, float WallThickness,
		bool bFlushMinX = false, bool bFlushMaxX = false, bool bFlushMinY = false, bool bFlushMaxY = false, EMapSurface TrimLook = EMapSurface::Trim, bool bGutters = true,
		float Overhang = 45.f);

	/**
	 * One flat pitch of a roof, placed as Kit.Box places a box: Size (X along its eaves, Y up and down the slope, Z its
	 * thickness) centred on LocalCenter, turned by Angle (radians) about the frame's X. Clay tiles and slates are laid on
	 * a timber deck as modelled courses from its low edge up to its high edge, the lowest lip and the courses' ends
	 * standing a little past the deck; painted tin as corrugated sheets in lapped rows; any other look covers the panel
	 * as it is.
	 */
	void RoofPanel(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapSurface Look, const FVector& LocalCenter, const FVector& Size, float Angle,
		EMapCollision Collision = EMapCollision::Block, EMapCull Cull = EMapCull::Building);

	/** The roof look whose tile courses follow a ridge along Frame's X (see EMapSurface::RoofTileTurned). */
	EMapSurface RoofLookAlong(EMapSurface Roof, const FMapFrame& Frame);

	/** Which long sides of a flight get a railing: the open side of a stair against a wall, or both of one standing free. */
	enum class EStairRail : uint8
	{
		None,
		/** The side at local +Y. */
		Left,
		/** The side at local -Y. */
		Right,
		Both
	};

	/**
	 * A railing's build: posts and rails (iron or timber), a solid wall a hand's width thick (brick, concrete), or
	 * Concrete: the cast railing of the coast's jetties, panels painted in the railing's look every 1.6 m or so, each
	 * framing two openings, with a top and a middle rail of bare concrete running through them (EMapMesh::RailPanel and
	 * RailBar); up a stair painted posts take the panels' place (RailPost), spaced evenly at most 1.8 m apart, the one at
	 * its head as tall as the panels it meets there.
	 */
	enum class ERailStyle : uint8
	{
		Posts,
		Solid,
		Concrete
	};

	/** How high a railing stands above what it guards. */
	inline constexpr float RailHeight = 95.f;

	/**
	 * A railing along From..To (local points on what it stands on; the line may climb a stair, where posts sink 40 cm into
	 * the steps and a solid wall steps with them): Posts or Concrete (see ERailStyle), with an unseen panel so no player
	 * slips through; or, Solid, a low wall.
	 */
	void Railing(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& From, const FVector& To, EMapSurface Look, ERailStyle Style = ERailStyle::Posts);

	/**
	 * A straight stair of solid steps from Bottom (local) rising along local +X to Rise, Width wide, with railings on
	 * the sides named, following the pitch of the steps. Returns how long it runs along X.
	 */
	float Stairs(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& Bottom, float Rise, float Width, EMapSurface Look, float StepHeight = 20.f, float StepDepth = 28.f,
		EStairRail Rails = EStairRail::None, EMapSurface RailLook = EMapSurface::Metal, ERailStyle RailStyle = ERailStyle::Posts);

	/**
	 * Steps from the ground up to a door's floor (the frame's Z = 0): the door Width wide at local X in a wall whose
	 * face is at local Y = FaceY, the outside toward Outward (+1 or -1 along Y). None where the floor stands within an
	 * easy step of the ground. Returns how far out from the face the steps reach.
	 */
	float DoorSteps(FIronveilMapKit& Kit, const FMapFrame& Frame, float X, float FaceY, float Outward, float Width, EMapSurface Look);

	/** The ground (world) a little in front of a door whose steps reach Run cm out: where a way in starts. */
	FVector OutsideDoor(const FIronveilMapKit& Kit, const FMapFrame& Frame, float X, float FaceY, float Outward, float Run);

	/** The run (along X) of a stair Stairs would build for Rise. */
	float StairRun(float Rise, float StepHeight = 20.f, float StepDepth = 28.f);

	/** What an open shed is used for, which decides its screens and what stands in it. */
	enum class EShedUse : uint8
	{
		/** A cattle shed: woven bamboo screens at the back and one end, a trough and hay. */
		Cattle,
		/** A tea or market stall: a counter at the front, shelves behind, a stove, a bench outside, a sign board. */
		Stall,
		/** A workers' shed: a work bench, stacked timber, a drum. */
		Workshop,
		/** A bus or ferry shelter: a back panel and a bench. */
		Shelter,
	};

	/**
	 * An open-sided shed built as one is built: a raised floor, posts with knee braces carrying wall plates, rafters
	 * under a single-pitch roof sheet with a fascia, and its use's screens and fittings. Width (local X) by Depth
	 * (local Y), the open front toward local -Y, Height to the eaves at the back (cm). Returns the floor's height (world
	 * cm): it stands on the highest ground under the shed, so anything set inside belongs on it.
	 */
	float OpenShed(FIronveilMapKit& Kit, const FVector2D& CenterMetres, float Yaw, float Width, float Depth, float Height, EMapSurface Roof, EMapSurface Posts, EShedUse Use, int32 Seed);

	/** The map's one bus (box-built, for cover) at Location facing Yaw; false when the map already has it. */
	bool Bus(FIronveilMapKit& Kit, const FVector& Location, float Yaw, int32 Seed);
	/** A shipping container (6 m) at Center, its base at Center.Z. */
	void Container(FIronveilMapKit& Kit, const FVector& Base, float Yaw, EMapSurface Look);

	/**
	 * A small boat (Kind: EMapMesh::Speedboat, EngineBoat or CountryBoat) with what it carries, its keel's lowest point
	 * at Keel (world), its bow toward Yaw, heeled Heel degrees: the speedboat's padded benches, helm, canopy on steel posts,
	 * twin outboards and fenders; the engine boat's cabin under an arched tin roof, its engine and exhaust, mast and
	 * rudder, sacks in its hold; the country boat's bamboo hood, thwarts, oars and steering oar. Returns its frame (X to
	 * the bow, Z = 0 at the keel), to tie it up by.
	 */
	FMapFrame SmallBoat(FIronveilMapKit& Kit, EMapMesh Kind, const FVector& Keel, float Yaw, float Heel);
	/** Where a small boat's keel lies over Ground (world cm): afloat at its draft where the water is deep enough, else on the bed or the bank. */
	float SmallBoatKeel(EMapMesh Kind, float Ground);
	/** Where along a small boat (0 at its stern, 1 at its bow) the cleat on its foredeck stands. */
	constexpr float SmallBoatBowCleatAt = 0.93f;
	/** The cleat on a small boat's foredeck (world), where its bow line is made fast. */
	FVector SmallBoatBowCleat(const FMapFrame& Boat, EMapMesh Kind);
	/** A rope from From to To (world), sagging a little at its middle: a mooring line. */
	void MooringLine(FIronveilMapKit& Kit, const FVector& From, const FVector& To);
	/** A full sack (a squashed sphere, Size cm across, its corners standing out at its middle) lying at Local in Frame, turned Yaw degrees. */
	void Sack(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& Local, const FVector& Size, float Yaw, EMapCollision Collision = EMapCollision::Block);

	/** A stack of sandbags Rows high (each bag 100 x 50 x 30 cm) standing at Local in Frame, turned by LocalYaw (degrees). */
	void SandbagStack(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& Local, float LocalYaw, int32 Rows = 3);
	/** A straight sandbag wall Rows high from From to To (local, on the floor), its bags end to end, every other row offset. */
	void SandbagWall(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& From, const FVector& To, int32 Rows = 3);
	/**
	 * Bags three high in an arc Radius round Local (a firing position), spanning 140 degrees about FacingYaw (local
	 * degrees), each stack on the ground where it stands.
	 */
	void SandbagArc(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& Local, float Radius, int32 Bags, float FacingYaw);
	/** A flagpole Height cm tall at the frame's origin, its flag of FlagLook flying toward local -Y. */
	void FlagPole(FIronveilMapKit& Kit, const FMapFrame& At, float Height, EMapSurface FlagLook);
	/**
	 * The map's straw stack (EMapMesh::StrawStack), about Size cm across, standing on Ground (world). False when the map
	 * already has it.
	 */
	bool Haystack(FIronveilMapKit& Kit, const FVector& Ground, float Size);
	/** The map's hand-pumped tube well on its little concrete apron, on Ground (world); one on the map. */
	void TubeWell(FIronveilMapKit& Kit, const FVector& Ground);

	/** Furniture, each piece in its own frame with its back (local +Y) to the wall it stands against. */
	void FurnitureTable(FIronveilMapKit& Kit, const FMapFrame& At, float Length, float Width);
	/** A sofa covered in Fabric (a canvas that goes with the room's walls). */
	void FurnitureSofa(FIronveilMapKit& Kit, const FMapFrame& At, EMapSurface Fabric = EMapSurface::CanvasBlue);
	/** A double bed, its blanket in Fabric. */
	void FurnitureBed(FIronveilMapKit& Kit, const FMapFrame& At, EMapSurface Fabric = EMapSurface::CanvasBlue);
	/** Wardrobes (Height 1.5 m and over) or a sideboard, Length long and Height tall. */
	void FurnitureCupboard(FIronveilMapKit& Kit, const FMapFrame& At, float Length, float Height);
	/** A run of steel shelving with goods on it, Length long and 2 m tall, for a store. */
	void FurnitureShelves(FIronveilMapKit& Kit, const FMapFrame& At, float Length);
	/** A run of kitchen cabinets under a worktop, Length long. */
	void FurnitureCounter(FIronveilMapKit& Kit, const FMapFrame& At, float Length);
	void FurnitureDesk(FIronveilMapKit& Kit, const FMapFrame& At);
	/** A stack of three crates, 1.1 m square and 1.1 m tall: chest-high cover in a store. */
	void FurnitureCrates(FIronveilMapKit& Kit, const FMapFrame& At);

	/**
	 * The objects above, for the asset showcase (IronveilMapShowcase): sheds, towers, vehicles, containers, stairs,
	 * railings, walls and furniture.
	 */
	void AddShowcaseItems(TArray<FIronveilShowcaseItem>& Out);
}
