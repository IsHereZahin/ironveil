#pragma once

#include "CoreMinimal.h"
#include "IronveilMapArt.h"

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
	Invisible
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
	/** An upright cylinder Diameter across and Height tall, centred at Center (turned by Rotation). */
	void Cylinder(EMapSurface Look, const FVector& Center, float Diameter, float Height, const FQuat& Rotation = FQuat::Identity,
		EMapCollision Collision = EMapCollision::Block, EMapCull Cull = EMapCull::Building);
	/** A generated mesh with its own material (or Look's), at Transform. */
	void Mesh(EMapMesh Kind, const FTransform& Transform, EMapCollision Collision, EMapCull Cull, UMaterialInterface* Material = nullptr, bool bCastShadow = true);

	void Pickup(const FVector& FloorLocation, TSubclassOf<UItemDefinition> Item, int32 Count);
	/** One to three items for the tier and the kind of place, spread a little round FloorLocation. */
	void Loot(const FVector& FloorLocation, ELootTier Tier, FRandomStream& Random, ELootTheme Theme = ELootTheme::Auto);
	void Spawn(const FVector& FloorLocation, float Yaw, FName Tag);

	/** Keeps trees and scattered props out of a footprint (map metres; Yaw as for parts). */
	void Reserve(const FVector2D& CenterMetres, const FVector2D& HalfSizeMetres, float Yaw, double Clearance = 2.0);
	bool IsFree(const FVector2D& Metres, double Clearance = 0.0) const;
	/** Reserves the footprint and draws it on the map picture. */
	void Footprint(const FVector2D& CenterMetres, const FVector2D& HalfSizeMetres, float Yaw, const FLinearColor& MapColor);

	/** Creates the instanced components, pickups and spawn points in World. */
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
		FIntPoint Cell;

		bool operator==(const FGroupKey& Other) const
		{
			return Mesh == Other.Mesh && Material == Other.Material && Collision == Other.Collision && Cull == Other.Cull && bCastShadow == Other.bCastShadow && Cell == Other.Cell;
		}
		friend uint32 GetTypeHash(const FGroupKey& Key)
		{
			return HashCombine(HashCombine(GetTypeHash(Key.Mesh), GetTypeHash(Key.Material)),
				HashCombine(GetTypeHash(Key.Cell), static_cast<uint32>(Key.Collision) * 31u + static_cast<uint32>(Key.Cull) * 7u + (Key.bCastShadow ? 1u : 0u)));
		}
	};
	void Add(const FGroupKey& Key, const FTransform& Transform);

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
	};

	TMap<FGroupKey, TArray<FTransform>> Groups;
	TArray<FPickupPlacement> Pickups;
	TArray<FSpawnPlacement> Spawns;
	TArray<FReserved> Reserved;
	/** Reserved footprints bucketed by 50 m cell. */
	TMap<FIntPoint, TArray<int32>> ReservedCells;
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
	float Yaw = 0.f;
	float Width = 1000.f;
	float Depth = 800.f;
	int32 Floors = 1;
	float FloorHeight = 320.f;
	EMapSurface Wall = EMapSurface::PlasterCream;
	EMapSurface Trim = EMapSurface::PlasterWhite;
	EMapSurface Roof = EMapSurface::Concrete;
	EMapSurface FloorLook = EMapSurface::ConcreteDark;
	ERoof RoofKind = ERoof::Flat;
	/** Pitch of a gable roof (or a gambrel's upper slopes), in degrees: European houses run 35 to 45. */
	float RoofPitch = 20.f;
	/** The ridge runs front to back, so a gable end faces the street, instead of side to side. */
	bool bRidgeAlongDepth = false;
	/** Brick chimneys standing through a pitched roof at the ends of its ridge (0 to 2). */
	int32 Chimneys = 0;
	/** Painted shutters beside the windows on the front and back. */
	bool bShutters = false;
	EMapSurface ShutterLook = EMapSurface::PaintGreen;
	/** A small pitched canopy over the front door, and a frame round it. */
	bool bDoorCanopy = false;
	/** Where the front door stands, as a share of the width; below 0 it is chosen at random. */
	float DoorAt = -1.f;
	/** A back door on wide buildings (off for a terrace house or half of a pair, whose back is shared). */
	bool bBackDoor = true;
	bool bEnterable = true;
	/** Stairs on to a flat roof (a little stair house on top). */
	bool bRoofAccess = false;
	/** Ground floor opened to the street with a shutter (Old Town shops). */
	bool bShopFront = false;
	/** Balconies on the upper floors' front. */
	bool bBalconies = false;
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
	 * openings (positions from Start). Outward (+1 or -1 along local Y) is the side its sills stand out on.
	 */
	void Wall(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapSurface Look, EMapSurface Trim, float Start, float Length, float Y, float Z0, float Height,
		TArray<FMapOpening> Openings, float Outward, float Thickness = 20.f);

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
	 * meeting at a ridge along X, overhanging the walls, with triangular gable ends in WallLook filling the ends.
	 */
	void PitchedRoof(FIronveilMapKit& Kit, const FMapFrame& Frame, float Length, float Span, float Top, float PitchDegrees, EMapSurface RoofLook, EMapSurface WallLook, float WallThickness);

	/** The roof look whose tile courses follow a ridge along Frame's X (see EMapSurface::RoofTileTurned). */
	EMapSurface RoofLookAlong(EMapSurface Roof, const FMapFrame& Frame);

	/**
	 * A square tower Height tall with stairs climbing round its inside to a lookout with a parapet and a roof
	 * (cantonment watchtowers, the Sundarbans tower).
	 */
	void StairTower(FIronveilMapKit& Kit, const FVector2D& CenterMetres, float Yaw, float Height, EMapSurface Walls, EMapSurface Roof, ELootTier Loot, int32 Seed);

	/** A straight stair of solid steps from Bottom (local) rising along local +X to Rise, Width wide. */
	void Stairs(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& Bottom, float Rise, float Width, EMapSurface Look, float StepHeight = 20.f, float StepDepth = 28.f);

	/** A stalled truck or bus (box-built, for cover) at Location facing Yaw. */
	void Vehicle(FIronveilMapKit& Kit, const FVector& Location, float Yaw, bool bBus, int32 Seed);
	/** A cycle rickshaw. */
	void Rickshaw(FIronveilMapKit& Kit, const FVector& Location, float Yaw, int32 Seed);
	/** A shipping container (6 m) at Center, its base at Center.Z. */
	void Container(FIronveilMapKit& Kit, const FVector& Base, float Yaw, EMapSurface Look);
}
