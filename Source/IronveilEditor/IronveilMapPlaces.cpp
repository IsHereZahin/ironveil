#include "IronveilMapPlaces.h"
#include "IronveilMapShowcase.h"

#include "Algo/NoneOf.h"
#include "Engine/StaticMesh.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapBarriers.h"
#include "IronveilMapCompounds.h"
#include "IronveilMapFoliage.h"
#include "IronveilMapGeography.h"
#include "IronveilMapHilltops.h"
#include "IronveilMapHouses.h"
#include "IronveilMapKit.h"
#include "IronveilMapLayout.h"
#include "IronveilMapPalace.h"
#include "IronveilMapQuarry.h"
#include "IronveilMapResort.h"
#include "IronveilMapRiver.h"
#include "IronveilMapStory.h"
#include "IronveilMeshBuilder.h"
#include "World/IronveilMapInfo.h"

namespace
{
	using FGeo = FIronveilMapGeography;
	using namespace IronveilMapBuild;

	// Yaws that turn a building's front (its local -Y side) to face a direction; its width then runs across it.
	constexpr float FaceNorth = 90.f;
	constexpr float FaceSouth = -90.f;
	constexpr float FaceWest = 0.f;
	constexpr float FaceEast = 180.f;

	const FName FreeForAllTag(TEXT("FFA"));
	const FName TeamATag(TEXT("TeamA"));
	const FName TeamBTag(TEXT("TeamB"));
	const FName PlayerTag(TEXT("Player"));
	const FName BotTag(TEXT("Bot"));

	const FLinearColor TreeMark(0.2f, 0.32f, 0.16f);

	FLinearColor RoofColor(EMapSurface Roof)
	{
		switch (Roof)
		{
		case EMapSurface::TinBlue: return FLinearColor(0.35f, 0.5f, 0.68f);
		case EMapSurface::TinRed: return FLinearColor(0.66f, 0.3f, 0.25f);
		case EMapSurface::TinGreen: return FLinearColor(0.35f, 0.55f, 0.38f);
		case EMapSurface::TinRust: return FLinearColor(0.6f, 0.42f, 0.3f);
		case EMapSurface::TinGrey: return FLinearColor(0.68f, 0.69f, 0.7f);
		case EMapSurface::Galvanised: return FLinearColor(0.6f, 0.62f, 0.63f);
		case EMapSurface::BrickRed: case EMapSurface::BrickOld: return FLinearColor(0.62f, 0.36f, 0.28f);
		case EMapSurface::RoofTile: case EMapSurface::RoofTileTurned: return FLinearColor(0.62f, 0.3f, 0.22f);
		case EMapSurface::RoofSlate: case EMapSurface::RoofSlateTurned: return FLinearColor(0.3f, 0.32f, 0.36f);
		default: return FLinearColor(0.72f, 0.7f, 0.66f);
		}
	}

	FVector2D DirectionOf(float Yaw)
	{
		const double Radians = FMath::DegreesToRadians(Yaw);
		return FVector2D(FMath::Sin(Radians), FMath::Cos(Radians));
	}

	/** Free ground for a footprint: dry, off the roads, not too steep and not taken. */
	bool CanBuild(const FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, double HalfX, double HalfY, double RoadClearance = 2.0)
	{
		const FVector2D AxisX = DirectionOf(Yaw);
		const FVector2D AxisY(-AxisX.Y, AxisX.X);
		for (const FVector2D& Corner : { FVector2D(-1, -1), FVector2D(1, -1), FVector2D(1, 1), FVector2D(-1, 1), FVector2D(0, 0), FVector2D(0, -1), FVector2D(0, 1), FVector2D(-1, 0), FVector2D(1, 0) })
		{
			const FVector2D P = Center + AxisX * HalfX * Corner.X + AxisY * HalfY * Corner.Y;
			if (Kit.Geography.IsWater(P, 40.f) || Kit.Geography.RoadDistance(P) < RoadClearance || !Kit.IsFree(P, 1.0) || Kit.Geography.SlopeAt(P) > 0.25f)
			{
				return false;
			}
		}
		return true;
	}

	/**
	 * Ground for one of a packed set of props (brick stacks, containers): dry, off the roads and flat enough under all of
	 * it, with its middle clear of other places' footprints. Its neighbours' own footprints are allowed to touch it.
	 */
	bool CanPlace(const FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, double HalfX, double HalfY, double RoadClearance)
	{
		const FVector2D AxisX = DirectionOf(Yaw);
		const FVector2D AxisY(-AxisX.Y, AxisX.X);
		if (!Kit.IsFree(Center, 0.0))
		{
			return false;
		}
		for (const FVector2D& Corner : { FVector2D(-1, -1), FVector2D(1, -1), FVector2D(1, 1), FVector2D(-1, 1), FVector2D(0, 0) })
		{
			const FVector2D P = Center + AxisX * HalfX * Corner.X + AxisY * HalfY * Corner.Y;
			if (Kit.Geography.IsWater(P, 40.f) || Kit.Geography.RoadDistance(P) < RoadClearance || Kit.Geography.SlopeAt(P) > 0.25f)
			{
				return false;
			}
		}
		return true;
	}

	/**
	 * Steel pallet racking along a shed's wall inside, its depth along the frame's X at X and its bays from Y0 to Y1: blue
	 * uprights, yellow beams at three levels, two pallets to a level, most of them loaded.
	 */
	void PalletRacks(FIronveilMapKit& Kit, const FMapFrame& Frame, float X, float Y0, float Y1, FRandomStream& Random)
	{
		constexpr float Bay = 250.f;
		constexpr float Depth = 110.f;
		constexpr float Top = 460.f;
		const int32 Bays = FMath::FloorToInt((Y1 - Y0) / Bay);
		if (Bays < 1)
		{
			return;
		}
		const float Start = (Y0 + Y1 - Bays * Bay) * 0.5f;
		for (int32 Index = 0; Index <= Bays; ++Index)
		{
			for (const float Side : { -1.f, 1.f })
			{
				Kit.Box(Frame, EMapSurface::PaintBlue, FVector(X + Side * (Depth * 0.5f - 4.f), Start + Index * Bay, Top * 0.5f), FVector(8.f, 8.f, Top), FQuat::Identity,
					EMapCollision::Block, EMapCull::Prop);
			}
		}
		for (int32 Index = 0; Index < Bays; ++Index)
		{
			const float Y = Start + (Index + 0.5f) * Bay;
			for (const float Level : { 15.f, 165.f, 315.f })
			{
				for (const float Side : { -1.f, 1.f })
				{
					Kit.Box(Frame, EMapSurface::CraneYellow, FVector(X + Side * (Depth * 0.5f - 4.f), Y, Level + 6.f), FVector(10.f, Bay - 8.f, 12.f), FQuat::Identity,
						EMapCollision::Block, EMapCull::Prop);
				}
				for (const float Along : { -0.25f, 0.25f })
				{
					if (Random.FRand() < 0.2f)
					{
						continue;
					}
					const FVector Pallet(X, Y + Along * Bay, Level + 19.f);
					Kit.Box(Frame, EMapSurface::Wood, Pallet, FVector(100.f, 110.f, 14.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
					const float Load = Random.FRandRange(70.f, 120.f);
					Kit.Box(Frame, Random.FRand() < 0.5f ? EMapSurface::Veneer : EMapSurface::WoodDark, Pallet + FVector(0.f, 0.f, 7.f + Load * 0.5f), FVector(96.f, 104.f, Load),
						FQuat::Identity, EMapCollision::Block, EMapCull::Small);
				}
			}
		}
	}

	/**
	 * A big single-storey shed (hangar, warehouse, factory hall): tall clad walls on a concrete plinth with a wide door in
	 * front and a small one behind, high windows, trimmed corners, a fascia and downpipes, a curved (Barrel) or pitched
	 * roof, goods inside (racking in a warehouse) and loot.
	 */
	void BigShed(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, float W, float D, float H, EMapSurface Walls, EMapSurface Roof, float DoorWidth, float DoorHeight,
		bool bBarrel, ELootTier Loot, int32 LootSpots, int32 Seed, ELootTheme Theme = ELootTheme::Auto)
	{
		FRandomStream Random(Seed);
		float Lowest = 0.f;
		const float Highest = GroundUnder(Kit, Center, Yaw, W, D, Lowest);
		const FVector2D World = FGeo::ToWorld2D(Center);
		const FMapFrame Frame(FVector(World.X, World.Y, Highest + 20.f), Yaw);
		Kit.Footprint(Center, FVector2D(W, D) / 200.0, Yaw, RoofColor(Roof));
		const float PlinthDepth = Highest + 20.f - (Lowest - 60.f);
		Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(0.f, 0.f, -PlinthDepth * 0.5f), FVector(W + 20.f, D + 20.f, PlinthDepth));
		const float T = 30.f;
		const TArray<FMapOpening> High = { { W * 0.25f, 300.f, H - 300.f, H - 120.f, false }, { W * 0.75f, 300.f, H - 300.f, H - 120.f, false } };
		TArray<FMapOpening> Front = { { W * 0.5f, DoorWidth, 0.f, DoorHeight, false } };
		Wall(Kit, Frame, Walls, Walls, -W * 0.5f, W, -D * 0.5f + T * 0.5f, 0.f, H, Front, -1.f, T);
		// The big door's roller shutter, run two-fifths of the way down inside the opening (head room left under it): its
		// slats and bottom bar, a guide either side and the drum's box over it.
		{
			const float Y = -D * 0.5f + T + 6.f;
			const float Bottom = DoorHeight * 0.58f;
			Kit.Box(Frame, EMapSurface::Shutter, FVector(0.f, Y, (Bottom + DoorHeight + 20.f) * 0.5f), FVector(DoorWidth + 10.f, 4.f, DoorHeight + 20.f - Bottom));
			Kit.Box(Frame, EMapSurface::Metal, FVector(0.f, Y, Bottom + 4.f), FVector(DoorWidth + 6.f, 8.f, 8.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			for (const float Side : { -1.f, 1.f })
			{
				Kit.Box(Frame, EMapSurface::Metal, FVector(Side * (DoorWidth * 0.5f + 6.f), Y, DoorHeight * 0.5f), FVector(10.f, 12.f, DoorHeight), FQuat::Identity, EMapCollision::Block,
					EMapCull::Prop);
			}
			Kit.Box(Frame, EMapSurface::TinGrey, FVector(0.f, Y + 26.f, DoorHeight + 34.f), FVector(DoorWidth + 50.f, 60.f, 62.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		TArray<FMapOpening> Back = High;
		Back.Add({ W * 0.2f, 140.f, 0.f, 240.f, false });
		Wall(Kit, Frame, Walls, Walls, -W * 0.5f, W, D * 0.5f - T * 0.5f, 0.f, H, Back, 1.f, T);
		// Outside: a concrete plinth half a metre up the walls (broken at the doors), white-trimmed corners, a fascia along
		// the eaves and a downpipe near each corner.
		{
			constexpr float Plinth = 50.f;
			constexpr float Proud = 6.f;
			auto PlinthRun = [&](const FMapFrame& Face, float From, float To, float Y, float Out, const TArray<FVector2D>& Gaps)
			{
				float Start = From;
				TArray<FVector2D> Sorted = Gaps;
				Sorted.Sort([](const FVector2D& A, const FVector2D& B) { return A.X < B.X; });
				Sorted.Add(FVector2D(To, To));
				for (const FVector2D& Gap : Sorted)
				{
					if (Gap.X - Start > 10.f)
					{
						Kit.Box(Face, EMapSurface::ConcreteDark, FVector((Start + Gap.X) * 0.5f, Y + Out * Proud * 0.5f, Plinth * 0.5f), FVector(Gap.X - Start, Proud, Plinth),
							FQuat::Identity, EMapCollision::None, EMapCull::Prop);
					}
					Start = Gap.Y;
				}
			};
			PlinthRun(Frame, -W * 0.5f - Proud, W * 0.5f + Proud, -D * 0.5f, -1.f, { FVector2D(-DoorWidth * 0.5f - 12.f, DoorWidth * 0.5f + 12.f) });
			PlinthRun(Frame, -W * 0.5f - Proud, W * 0.5f + Proud, D * 0.5f, 1.f, { FVector2D(-W * 0.3f - 75.f, -W * 0.3f + 75.f) });
			const FMapFrame SideFace = Frame.Child(FVector::ZeroVector, 90.f);
			for (const float Face : { 1.f, -1.f })
			{
				PlinthRun(SideFace, -D * 0.5f, D * 0.5f, Face * W * 0.5f, Face, { FVector2D(-75.f, 75.f) });
			}
			for (const float X : { -1.f, 1.f })
			{
				for (const float Y : { -1.f, 1.f })
				{
					Kit.Box(Frame, EMapSurface::PaintWhite, FVector(X * (W * 0.5f + 2.f), Y * (D * 0.5f + 2.f), H * 0.5f), FVector(26.f, 26.f, H), FQuat::Identity,
						EMapCollision::Block, EMapCull::Prop);
					Kit.Box(Frame, EMapSurface::Metal, FVector(X * (W * 0.5f - 90.f), Y * (D * 0.5f + 9.f), H * 0.5f), FVector(11.f, 11.f, H), FQuat::Identity,
						EMapCollision::None, EMapCull::Small);
				}
			}
			for (const float Y : { -1.f, 1.f })
			{
				Kit.Box(Frame, EMapSurface::PaintWhite, FVector(0.f, Y * (D * 0.5f + 3.f), H - 14.f), FVector(W + 10.f, 8.f, 28.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
		}
		const FMapFrame Side = Frame.Child(FVector::ZeroVector, 90.f);
		const TArray<FMapOpening> SideOpenings = { { (D - 2.f * T) * 0.5f, 140.f, 0.f, 240.f, false }, { (D - 2.f * T) * 0.2f, 300.f, H - 300.f, H - 120.f, false } };
		Wall(Kit, Side, Walls, Walls, -D * 0.5f + T, D - 2.f * T, W * 0.5f - T * 0.5f, 0.f, H, SideOpenings, 1.f, T);
		Wall(Kit, Side, Walls, Walls, -D * 0.5f + T, D - 2.f * T, -W * 0.5f + T * 0.5f, 0.f, H, SideOpenings, -1.f, T);
		// Steps up to every door from the ground outside, and a way in through each. The side frame's X runs along the
		// shed's depth and its Y toward the shed's -X, so the side doors face +Y (west wall) and -Y (east wall) in it.
		{
			const FString Name = FString::Printf(TEXT("Shed (%.0f, %.0f)"), Center.X, Center.Y);
			const float FrontRun = DoorSteps(Kit, Frame, 0.f, -D * 0.5f - 10.f, -1.f, DoorWidth + 40.f, EMapSurface::ConcreteDark);
			Kit.Route(Name + TEXT(": in at the big door"), { OutsideDoor(Kit, Frame, 0.f, -D * 0.5f - 10.f, -1.f, FrontRun), Frame.World(FVector(0.f, -D * 0.5f + 120.f, 0.f)) });
			const float BackX = -W * 0.3f;
			const float BackRun = DoorSteps(Kit, Frame, BackX, D * 0.5f + 10.f, 1.f, 180.f, EMapSurface::ConcreteDark);
			Kit.Route(Name + TEXT(": in at the back door"), { OutsideDoor(Kit, Frame, BackX, D * 0.5f + 10.f, 1.f, BackRun), Frame.World(FVector(BackX, D * 0.5f - 100.f, 0.f)) });
			for (const float Face : { 1.f, -1.f })
			{
				const float SideRun = DoorSteps(Kit, Side, 0.f, Face * (W * 0.5f + 10.f), Face, 180.f, EMapSurface::ConcreteDark);
				Kit.Route(Name + (Face > 0.f ? TEXT(": in at the west door") : TEXT(": in at the east door")),
					{ OutsideDoor(Kit, Side, 0.f, Face * (W * 0.5f + 10.f), Face, SideRun), Side.World(FVector(0.f, Face * (W * 0.5f - 100.f), 0.f)) });
			}
		}
		if (bBarrel)
		{
			// Seven panels round an arc across the depth.
			const float Half = D * 0.5f + 30.f;
			const float Spread = FMath::DegreesToRadians(55.f);
			const float Radius = Half / FMath::Sin(Spread);
			const float CenterZ = H - Radius * FMath::Cos(Spread);
			constexpr int32 Panels = 7;
			for (int32 Panel = 0; Panel < Panels; ++Panel)
			{
				const float Angle = -Spread + 2.f * Spread * (Panel + 0.5f) / Panels;
				const float Width = 2.f * Radius * FMath::Sin(Spread / Panels) + 40.f;
				RoofPanel(Kit, Frame, Roof, FVector(0.f, Radius * FMath::Sin(Angle), CenterZ + Radius * FMath::Cos(Angle)), FVector(W + 60.f, Width, 10.f), -Angle);
			}
			// The curved ends above the walls: a solid arch (the segment of a circle the roof follows), as thick as the wall.
			UMaterialInterface* WallMaterial = Kit.Art.Surface(Walls);
			for (const float End : { -1.f, 1.f })
			{
				Kit.Mesh(EMapMesh::ArchEnd, FTransform(Frame.Rotation(), Frame.World(FVector(End * (W * 0.5f - T * 0.5f), 0.f, CenterZ)), FVector(T / 100.f, Radius / 50.f, Radius / 50.f)),
					EMapCollision::Block, EMapCull::Building, WallMaterial);
			}
		}
		else
		{
			// Trimmed in the walls' own look: a works shed has no painted boards.
			PitchedRoof(Kit, Frame, W, D, H, 14.f, Roof, Walls, T, false, false, false, false, Walls, false);
		}
		if (Theme == ELootTheme::Warehouse)
		{
			// Racking down both long sides inside, clear of the side doors in their middles.
			const float RackX = W * 0.5f - T - 70.f;
			for (const float End : { -1.f, 1.f })
			{
				PalletRacks(Kit, Frame, End * RackX, -D * 0.5f + T + 60.f, -200.f, Random);
				PalletRacks(Kit, Frame, End * RackX, 200.f, D * 0.5f - T - 60.f, Random);
			}
		}
		// Crates for cover and the loot among them.
		// A stack or two of goods against the back wall: what a store holds, not crates strewn over its floor.
		TArray<FVector2D> Stacks;
		for (int32 Stack = 0; Stack < 2; ++Stack)
		{
			const FVector Spot(Random.FRandRange(-W * 0.35f, W * 0.35f), D * 0.5f - 160.f, 0.f);
			Stacks.Add(FVector2D(Spot));
			const int32 Height = Random.RandRange(1, 2);
			for (int32 Level = 0; Level < Height; ++Level)
			{
				Kit.Box(Frame, Level % 2 ? EMapSurface::WoodDark : EMapSurface::Wood, Spot + FVector(0.f, 0.f, 60.f + Level * 120.f), FVector(120.f), FQuat(FVector::UpVector, Random.FRandRange(-0.2f, 0.2f)),
					EMapCollision::Block, EMapCull::Prop);
			}
		}
		// Loot on the open floor, never inside a stack of crates.
		for (int32 Spot = 0; Spot < LootSpots; ++Spot)
		{
			for (int32 Attempt = 0; Attempt < 10; ++Attempt)
			{
				const FVector2D Where(Random.FRandRange(-W * 0.42f, W * 0.42f), Random.FRandRange(-D * 0.4f, D * 0.4f));
				if (!Stacks.ContainsByPredicate([&](const FVector2D& Stack) { return FMath::Abs(Stack.X - Where.X) < 130.f && FMath::Abs(Stack.Y - Where.Y) < 130.f; }))
				{
					Kit.Loot(Frame.World(FVector(Where, 0.f)), Loot, Random, Theme);
					break;
				}
			}
		}
	}

	/** A low concrete bunker with a firing slit in front, a door behind and sandbags. */
	void Bunker(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, int32 Seed)
	{
		FRandomStream Random(Seed);
		constexpr float W = 600.f;
		constexpr float D = 460.f;
		constexpr float H = 230.f;
		constexpr float T = 40.f;
		float Lowest = 0.f;
		const float Highest = GroundUnder(Kit, Center, Yaw, W, D, Lowest);
		const FVector2D World = FGeo::ToWorld2D(Center);
		const FMapFrame Frame(FVector(World.X, World.Y, Highest + 10.f), Yaw);
		Kit.Footprint(Center, FVector2D(W, D) / 200.0, Yaw, FLinearColor(0.55f, 0.55f, 0.52f));
		Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(0.f, 0.f, -(Highest + 10.f - Lowest + 50.f) * 0.5f), FVector(W, D, Highest + 10.f - Lowest + 50.f));
		Wall(Kit, Frame, EMapSurface::ConcreteDark, EMapSurface::ConcreteDark, -W * 0.5f, W, -D * 0.5f + T * 0.5f, 0.f, H, { { W * 0.5f, 360.f, 115.f, 160.f, false } }, -1.f, T);
		Wall(Kit, Frame, EMapSurface::ConcreteDark, EMapSurface::ConcreteDark, -W * 0.5f, W, D * 0.5f - T * 0.5f, 0.f, H, { { W * 0.7f, 120.f, 0.f, 215.f, false } }, 1.f, T);
		Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(-W * 0.5f + T * 0.5f, 0.f, H * 0.5f), FVector(T, D - 2.f * T, H));
		Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(W * 0.5f - T * 0.5f, 0.f, H * 0.5f), FVector(T, D - 2.f * T, H));
		Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, 0.f, H + 20.f), FVector(W + 60.f, D + 60.f, 40.f));
		// Steps down from the door behind, and the way in.
		const float DoorRun = DoorSteps(Kit, Frame, W * 0.2f, D * 0.5f + 10.f, 1.f, 160.f, EMapSurface::ConcreteDark);
		Kit.Route(FString::Printf(TEXT("Bunker (%.0f, %.0f): in at its door"), Center.X, Center.Y),
			{ OutsideDoor(Kit, Frame, W * 0.2f, D * 0.5f + 10.f, 1.f, DoorRun), Frame.World(FVector(W * 0.2f, D * 0.5f - T - 60.f, 0.f)), Frame.World(FVector(0.f, -40.f, 0.f)) });
		// A curved wall of sandbags in front.
		for (int32 Bag = 0; Bag < 14; ++Bag)
		{
			const float Angle = FMath::DegreesToRadians(-70.f + 140.f * Bag / 13.f);
			const FVector Spot(FMath::Sin(Angle) * 520.f, -D * 0.5f - FMath::Cos(Angle) * 220.f - 80.f, 0.f);
			SandbagStack(Kit, Frame, Spot, FMath::RadiansToDegrees(-Angle));
		}
		Kit.Loot(Frame.World(FVector(0.f, 40.f, 0.f)), ELootTier::Good, Random);
	}

	/** A rough spot on free open ground near Around, for spawns. */
	bool FindOpenSpot(const FIronveilMapKit& Kit, const FVector2D& Around, double Radius, FRandomStream& Random, FVector2D& Out)
	{
		for (int32 Attempt = 0; Attempt < 40; ++Attempt)
		{
			const FVector2D P = Around + FVector2D(Random.FRandRange(-Radius, Radius), Random.FRandRange(-Radius, Radius));
			if (!Kit.Geography.IsWater(P, 60.f) && Kit.IsFree(P, 2.5) && Kit.Geography.SlopeAt(P) < 0.2f && Kit.Geography.RoadDistance(P) > 1.0)
			{
				Out = P;
				return true;
			}
		}
		return false;
	}

	void AddSpawns(FIronveilMapKit& Kit, const FVector2D& Around, double Radius, int32 Count, FName Tag, int32 Seed)
	{
		FRandomStream Random(Seed);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FVector2D Spot;
			if (FindOpenSpot(Kit, Around, Radius, Random, Spot))
			{
				Kit.Spawn(Kit.Geography.GroundAt(Spot), Random.FRandRange(-180.f, 180.f), Tag);
			}
		}
	}

	/** Old Town's grid: its south-west corner, its blocks' size (metres) and how many each way, in the town's design. */
	constexpr double TownX0 = 1105.0;
	constexpr double TownY0 = 1150.0;
	constexpr double TownBlockW = 48.0;
	constexpr double TownBlockD = 42.0;
	constexpr int32 TownBlocks = 4;

	/** A small hatchback parked at the kerb, in one of a few everyday paints. */
	void ParkedCar(FIronveilMapKit& Kit, const FVector2D& P, float Yaw, FRandomStream& Random)
	{
		const EMapSurface Paints[] = { EMapSurface::PaintWhite, EMapSurface::PaintBlack, EMapSurface::CanvasRed, EMapSurface::PaintBlue, EMapSurface::ContainerGrey };
		const EMapSurface Paint = Paints[Random.RandRange(0, 4)];
		const FMapFrame Frame(Kit.Geography.GroundAt(P), Yaw);
		// Parked at the kerb, part of the street: the road walks go round it.
		Kit.AddRoadObstacle(P, FVector2D(2.3, 1.0), Yaw);
		Kit.Box(Frame, Paint, FVector(0.f, 0.f, 62.f), FVector(410.f, 175.f, 70.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, Paint, FVector(-20.f, 0.f, 120.f), FVector(230.f, 160.f, 50.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::Window, FVector(-20.f, 0.f, 122.f), FVector(236.f, 150.f, 36.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		for (const FVector2D& Wheel : { FVector2D(-130, -82), FVector2D(130, -82), FVector2D(-130, 82), FVector2D(130, 82) })
		{
			Kit.Cylinder(EMapSurface::PaintBlack, Frame.World(FVector(Wheel.X, Wheel.Y, 31.f)), 62.f, 22.f, Frame.Rotation(FQuat(FVector::ForwardVector, UE_HALF_PI)), EMapCollision::None, EMapCull::Small);
		}
		Kit.Reserve(P, FVector2D(2.2, 1.0), Yaw, 0.5);
		Kit.Marks.AddRect(P, FVector2D(2.0, 0.85), 90.f - Yaw, FLinearColor(0.5f, 0.5f, 0.52f));
	}

	/** Openings in a fence or wall: where along it (metres from its start) and how wide. */
	struct FFenceGap
	{
		double At;
		double Width;
	};

	/**
	 * A fence from A to B with its gates (FFenceGap). bWall: a base's perimeter, precast concrete with razor wire along
	 * its top; otherwise a yard's chain-link, which stops players but not eyes or shots, a panel or two gone (Sagging).
	 */
	void FenceLine(FIronveilMapKit& Kit, const FVector2D& A, const FVector2D& B, const TArray<FFenceGap>& Gaps, bool bWall, FRandomStream* Sagging = nullptr)
	{
		TArray<IronveilMapBarriers::FGap> Openings;
		for (const FFenceGap& Gap : Gaps)
		{
			Openings.Add({ Gap.At, Gap.Width });
		}
		const int32 Seed = Sagging ? Sagging->RandHelper(1 << 20) : FMath::RoundToInt(A.X * 31.0 + A.Y * 17.0 + B.X * 7.0 + B.Y * 3.0);
		IronveilMapBarriers::Run(Kit, bWall ? IronveilMapBarriers::ERun::PrecastWall : IronveilMapBarriers::ERun::ChainLink, A, B, Openings, Seed, bWall, Sagging ? 0.06f : 0.f);
	}

	/** A fence or wall with one gate (none if GateWidth is 0). */
	void FenceLine(FIronveilMapKit& Kit, const FVector2D& A, const FVector2D& B, double GateAt, double GateWidth, bool bWall, FRandomStream* Sagging = nullptr)
	{
		FenceLine(Kit, A, B, TArray<FFenceGap>{ { GateAt, GateWidth } }, bWall, Sagging);
	}

	/** A striped boom across a gate, Span cm long along the frame's X, on a post at each end. */
	void GateBoom(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, float Span)
	{
		const FMapFrame Frame(Kit.Geography.GroundAt(Center), Yaw);
		Kit.AddRoadObstacle(Center, FVector2D(Span / 200.0 + 0.6, 0.6), Yaw);
		Kit.Box(Frame, EMapSurface::Concrete, FVector(-Span * 0.5f - 30.f, 0.f, 60.f), FVector(40.f, 40.f, 120.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::Concrete, FVector(Span * 0.5f + 25.f, 0.f, 45.f), FVector(30.f, 30.f, 90.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		const int32 Stripes = FMath::Max(2, FMath::RoundToInt(Span / 100.f));
		for (int32 Stripe = 0; Stripe < Stripes; ++Stripe)
		{
			const float X = -Span * 0.5f + (Stripe + 0.5f) * Span / Stripes;
			Kit.Box(Frame, Stripe % 2 ? EMapSurface::CanvasRed : EMapSurface::PaintWhite, FVector(X, 0.f, 105.f), FVector(Span / Stripes + 1.f, 10.f, 10.f), FQuat::Identity,
				EMapCollision::Block, EMapCull::Small);
		}
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Old Town's garden (TownGarden).

	/** A garden path's paving top over the lawn, and how far its slab reaches down under it. */
	constexpr float PathTop = 14.f;
	constexpr float PathSlab = 44.f;

	/** The yaw (degrees) of a line heading from A toward B, as FMapFrame counts it (0 north, 90 east). */
	float YawFrom(const FVector2D& A, const FVector2D& B)
	{
		const FVector2D Direction = (B - A).GetSafeNormal();
		return static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Direction.X, Direction.Y)));
	}

	/** The ground under a point Along metres from A toward B and Side metres to its right. */
	FVector PathGround(FIronveilMapKit& Kit, const FVector2D& A, const FVector2D& B, double Along, double Side)
	{
		const FVector2D Direction = (B - A).GetSafeNormal();
		const FVector2D Right(Direction.Y, -Direction.X);
		return Kit.Geography.GroundAt(A + Direction * Along + Right * Side);
	}

	/** Where a garden path's brick edging leaves off for something meeting it: the side (-1 left, 1 right) and the stretch (metres from its start). */
	struct FPathOpening
	{
		int32 Side;
		double From;
		double To;
	};

	/**
	 * A garden path of red pavers in herringbone from A to B (metres), Width wide, its top PathTop over the lawn: laid in
	 * lengths of up to 4 m, each following the ground under it, and edged both sides with clay bricks on end. The edging
	 * leaves off where something meets the path (Open), and crosses the path's ends where bCapStart or bCapEnd ask (an
	 * end that meets the street or another path stays open). Its ground is kept: no grass through it.
	 */
	void GardenPath(FIronveilMapKit& Kit, const FVector2D& A, const FVector2D& B, double Width, TConstArrayView<FPathOpening> Open, bool bCapStart, bool bCapEnd)
	{
		const double Length = FVector2D::Distance(A, B);
		const float Yaw = YawFrom(A, B);
		const FVector2D Direction = (B - A).GetSafeNormal();
		const FVector2D Right(Direction.Y, -Direction.X);
		// A straight run from From to To (metres along the line Start..End, Offset metres to its right): a slab of paving
		// Across wide, or (bEdging) the edging, its outer face away from the path on the side it is on.
		auto Lay = [&](const FVector2D& Start, const FVector2D& End, double From, double To, double Offset, double Across, bool bEdging, bool bOuterRight)
		{
			const double Run = To - From;
			if (Run < 0.05)
			{
				return;
			}
			const int32 Pieces = FMath::Max(1, FMath::CeilToInt(Run / 4.0));
			const double Each = Run / Pieces;
			const float LineYaw = YawFrom(Start, End);
			for (int32 Piece = 0; Piece < Pieces; ++Piece)
			{
				const double P0 = From + Piece * Each;
				const double P1 = P0 + Each;
				const FVector G0 = PathGround(Kit, Start, End, P0, Offset);
				const FVector G1 = PathGround(Kit, Start, End, P1, Offset);
				const float Pitch = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(G1.Z - G0.Z, Each * 100.0)));
				if (!bEdging)
				{
					const FVector Middle = (G0 + G1) * 0.5 + FVector(0.0, 0.0, PathTop - PathSlab * 0.5f);
					Kit.Box(EMapSurface::Pavers, Middle, FVector(Each * 100.0 + 2.0, Across * 100.0, PathSlab), FQuat(FRotator(Pitch, LineYaw, 0.f)), EMapCollision::Block,
						EMapCull::Prop);
					continue;
				}
				// The edging mesh runs along its X with its face to -Y: on the right-hand side it is turned round, from the
				// piece's far end.
				const FVector Foot = (bOuterRight ? G1 : G0) + FVector(0.0, 0.0, PathTop);
				const FRotator Turn(bOuterRight ? -Pitch : Pitch, bOuterRight ? LineYaw + 180.f : LineYaw, 0.f);
				Kit.Mesh(EMapMesh::BrickEdging, FTransform(Turn, Foot, FVector(Each * 100.0 / 400.0, 1.0, 1.0)), EMapCollision::None, EMapCull::Small);
			}
		};
		Lay(A, B, 0.0, Length, 0.0, Width, false, false);
		const double Edge = Width * 0.5 + 0.05;
		for (const int32 Side : { -1, 1 })
		{
			TArray<FPathOpening> Gaps;
			for (const FPathOpening& Gap : Open)
			{
				if (Gap.Side == Side)
				{
					Gaps.Add(Gap);
				}
			}
			Gaps.Sort([](const FPathOpening& L, const FPathOpening& R) { return L.From < R.From; });
			// The edging runs a brick's depth past each capped end, so the corners close.
			double At = bCapStart ? -0.1 : 0.0;
			const double Last = bCapEnd ? Length + 0.1 : Length;
			for (const FPathOpening& Gap : Gaps)
			{
				Lay(A, B, At, FMath::Min(Gap.From, Last), Side * Edge, 0.0, true, Side > 0);
				At = FMath::Max(At, Gap.To);
			}
			Lay(A, B, At, Last, Side * Edge, 0.0, true, Side > 0);
		}
		// Across the ends: a run from the path's left edge to its right, facing out along it.
		const double Half = Width * 0.5;
		if (bCapStart)
		{
			const FVector2D Middle = A - Direction * 0.05;
			Lay(Middle + Right * Half, Middle - Right * Half, 0.0, Width, 0.0, 0.0, true, false);
		}
		if (bCapEnd)
		{
			const FVector2D Middle = B + Direction * 0.05;
			Lay(Middle - Right * Half, Middle + Right * Half, 0.0, Width, 0.0, 0.0, true, false);
		}
		Kit.Marks.AddRect((A + B) * 0.5, FVector2D(Length * 0.5, Width * 0.5), 90.f - Yaw, FLinearColor(0.62f, 0.34f, 0.26f));
		Kit.Reserve((A + B) * 0.5, FVector2D(Length * 0.5, Half + 0.1), Yaw, 0.0);
	}

	/**
	 * A garden's low wall along a street from A to B (metres): red brick 60 cm high under a concrete coping, in lengths of
	 * up to 4 m, each set to the ground at its middle and footed below its low end, broken by gateways (Gaps, as for a
	 * fence) with a brick pier capped in concrete either side. Waist-low: cover for a crouching player and no more.
	 */
	void GardenWall(FIronveilMapKit& Kit, const FVector2D& A, const FVector2D& B, TArray<FFenceGap> Gaps)
	{
		constexpr float High = 60.f;
		constexpr float Thick = 30.f;
		constexpr float Footing = 25.f;
		constexpr float Pier = 42.f;
		constexpr float PierHigh = 88.f;
		const double Length = FVector2D::Distance(A, B);
		const FVector2D Along = (B - A) / Length;
		const float Yaw = YawFrom(A, B);
		Gaps.Sort([](const FFenceGap& L, const FFenceGap& R) { return L.At < R.At; });
		TArray<TPair<double, double>> Runs;
		double At = 0.0;
		for (const FFenceGap& Gap : Gaps)
		{
			Runs.Add({ At, Gap.At - Gap.Width * 0.5 });
			At = Gap.At + Gap.Width * 0.5;
		}
		Runs.Add({ At, Length });
		for (const TPair<double, double>& Run : Runs)
		{
			const double Span = Run.Value - Run.Key;
			if (Span < 0.3)
			{
				continue;
			}
			const int32 Pieces = FMath::Max(1, FMath::CeilToInt(Span / 4.0));
			const double Each = Span / Pieces;
			for (int32 Piece = 0; Piece < Pieces; ++Piece)
			{
				const FMapFrame Frame(Kit.Geography.GroundAt(A + Along * (Run.Key + (Piece + 0.5) * Each)), Yaw);
				const float Long = static_cast<float>(Each * 100.0) + 1.f;
				Kit.Box(Frame, EMapSurface::BrickRed, FVector(0.f, 0.f, (High - Footing) * 0.5f), FVector(Long, Thick, High + Footing), FQuat::Identity, EMapCollision::Block,
					EMapCull::Prop);
				Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, 0.f, High + 3.f), FVector(Long + 1.f, Thick + 6.f, 6.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
			// A pier where the run meets a gateway.
			for (const double End : { Run.Key, Run.Value })
			{
				if (End < 0.01 || End > Length - 0.01)
				{
					continue;
				}
				const double Inset = End == Run.Key ? Pier / 200.0 : -Pier / 200.0;
				const FMapFrame Frame(Kit.Geography.GroundAt(A + Along * (End + Inset)), Yaw);
				Kit.Box(Frame, EMapSurface::BrickRed, FVector(0.f, 0.f, (PierHigh - Footing) * 0.5f), FVector(Pier, Pier, PierHigh + Footing), FQuat::Identity, EMapCollision::Block,
					EMapCull::Prop);
				Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, 0.f, PierHigh + 3.f), FVector(Pier + 8.f, Pier + 8.f, 6.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
			const FVector2D Middle = A + Along * ((Run.Key + Run.Value) * 0.5);
			Kit.Marks.AddRect(Middle, FVector2D(Span * 0.5, 0.2), 90.f - Yaw, FLinearColor(0.6f, 0.32f, 0.24f));
			Kit.Reserve(Middle, FVector2D(Span * 0.5, 0.2), Yaw, 0.2);
		}
	}

	/** The garden's notice board, facing its frame's X: a blue board in a white frame on two dark posts, under a little ridge. */
	void NoticeBoard(FIronveilMapKit& Kit, const FMapFrame& Frame)
	{
		for (const float Y : { -70.f, 70.f })
		{
			Kit.Box(Frame, EMapSurface::WoodDark, FVector(0.f, Y, 95.f), FVector(9.f, 9.f, 190.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Box(Frame, EMapSurface::Trim, FVector(0.f, 0.f, 135.f), FVector(6.f, 132.f, 86.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::PaintBlue, FVector(3.2f, 0.f, 135.f), FVector(1.f, 120.f, 74.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		Kit.Box(Frame, EMapSurface::WoodDark, FVector(0.f, 0.f, 186.f), FVector(22.f, 150.f, 4.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
	}

	/**
	 * The garden's feeder pillar at Foot (the ground), its door facing Yaw: a green steel cabinet on a concrete plinth,
	 * where the lights' supply comes in from under the street. With the power off, the generator's cable is plugged into
	 * its socket at the foot of the door and runs off over the grass to To (where it plugs in, Plug cm up), lifted over
	 * a garden path's paving where it crosses one. Waist-high: cover for a crouching player.
	 */
	void FeederPillar(FIronveilMapKit& Kit, const FVector& Foot, float Yaw, const FVector2D& To, float Plug)
	{
		const FMapFrame Frame(Foot, Yaw);
		Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, 0.f, 2.f), FVector(52.f, 84.f, 24.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::DadoGreen, FVector(0.f, 0.f, 72.f), FVector(36.f, 70.f, 116.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		// The lid, overhanging a little and falling to the back, the door's seam and handle, the warning plate.
		Kit.Box(Frame, EMapSurface::DadoGreen, FVector(-2.f, 0.f, 132.f), FVector(44.f, 78.f, 5.f), FQuat(FRotator(-4.f, 0.f, 0.f)), EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::PaintBlack, FVector(18.2f, 0.f, 72.f), FVector(0.6f, 0.8f, 104.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		Kit.Box(Frame, EMapSurface::Metal, FVector(19.f, 8.f, 80.f), FVector(2.f, 2.f, 12.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		Kit.Box(Frame, EMapSurface::PaintWhite, FVector(18.4f, -18.f, 104.f), FVector(0.4f, 16.f, 12.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		Kit.Box(Frame, EMapSurface::CanvasRed, FVector(18.7f, -18.f, 104.f), FVector(0.4f, 10.f, 3.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		// The cable: out of the socket by the door's foot, down to the grass, then off over it in a lazy curve.
		const FVector Start = Frame.World(FVector(19.f, -22.f, 26.f));
		const FVector Down = Frame.World(FVector(30.f, -22.f, 2.f));
		{
			const FVector Span = Down - Start;
			Kit.Box(EMapSurface::PaintBlack, (Start + Down) * 0.5, FVector(Span.Size() + 1.0, 2.0, 2.0), FQuat(FRotationMatrix::MakeFromX(Span).Rotator()), EMapCollision::None,
				EMapCull::Small);
		}
		const FVector2D From = FGeo::FromWorld2D(FVector2D(Down));
		const FVector2D Across = (To - From).GetSafeNormal();
		const FVector2D Side(Across.Y, -Across.X);
		const double Length = FVector2D::Distance(From, To);
		const int32 Steps = FMath::Max(2, FMath::CeilToInt(Length));
		FVector Last = Down;
		for (int32 Step = 1; Step <= Steps; ++Step)
		{
			const double T = static_cast<double>(Step) / Steps;
			const FVector2D P = FMath::Lerp(From, To, T) + Side * (0.6 * FMath::Sin(T * PI));
			FVector Here = Kit.Geography.GroundAt(P, 1.5f);
			if (!Kit.IsFree(P, 0.0))
			{
				// Over paving (or whatever stands there): lying on its top.
				Here.Z += PathTop;
			}
			if (Step == Steps)
			{
				Here.Z += Plug;
			}
			const FVector Middle = (Last + Here) * 0.5;
			const FVector Span = Here - Last;
			Kit.Box(EMapSurface::PaintBlack, Middle, FVector(Span.Size() + 1.0, 2.0, 2.0), FQuat(FRotationMatrix::MakeFromX(Span).Rotator()), EMapCollision::None, EMapCull::Small);
			Last = Here;
		}
		Kit.Marks.AddRect(FGeo::FromWorld2D(FVector2D(Foot)), FVector2D(0.26, 0.42), 90.f - Yaw, FLinearColor(0.3f, 0.4f, 0.34f));
		Kit.Reserve(FGeo::FromWorld2D(FVector2D(Foot)), FVector2D(0.3, 0.45), Yaw, 0.2);
	}

	/**
	 * The town garden on the lot between the bank's back and the guest house's (the user's reference park), round Center
	 * (TownGardenCenter on the map): raised paths of red herringbone pavers edged in bricks on end round three sides of
	 * a lawn under a great shade tree, a spur out to the east street and a paved terrace beside it with a white plastic
	 * table and chairs; black bollard lights along the paths, benches, a red and a blue litter bin at the gate. The power
	 * is off: the generator stands on the lawn, its cable run over the grass to the feeder pillar by the east wall. Low
	 * brick walls along the streets with a gateway where each path meets one, a notice board at the north gate and a
	 * tree in each corner for shade and cover, each its own kind. Grass grows on its lawn (IronveilMapFoliage): only what
	 * is built is kept from it.
	 */
	void TownGarden(FIronveilMapKit& Kit, const FVector2D& Center, FRandomStream& Random)
	{
		using IronveilMapLayout::TownGardenHalf;
		// The lot: the streets' fronts west and east, the bank's back to the south, the guest house's to the north.
		const FVector2D O = Center - IronveilMapLayout::TownGardenCenter;
		auto D = [&](double X, double Y) { return FVector2D(X, Y) + O; };
		const double West = IronveilMapLayout::TownGardenCenter.X - TownGardenHalf.X + O.X;
		const double East = IronveilMapLayout::TownGardenCenter.X + TownGardenHalf.X + O.X;
		const double South = IronveilMapLayout::TownGardenCenter.Y - TownGardenHalf.Y + O.Y;
		const double North = IronveilMapLayout::TownGardenCenter.Y + TownGardenHalf.Y + O.Y;
		constexpr double PathWidth = 2.4;
		const double Half = PathWidth * 0.5;
		const double SouthY = 1216.0 + O.Y;
		const double NorthY = 1252.0 + O.Y;
		const double EastX = 1233.5 + O.X;
		const double SpurY = 1234.0 + O.Y;
		const FVector2D Terrace = D(1238.0, 1244.5);
		const FVector2D TerraceHalf(3.3, 3.0);
		// The east path runs the whole height, past both corners; the others meet it.
		GardenPath(Kit, FVector2D(EastX, SouthY - Half), FVector2D(EastX, NorthY + Half), PathWidth,
			{ FPathOpening{ -1, 0.0, PathWidth }, FPathOpening{ -1, NorthY - SouthY, NorthY - SouthY + PathWidth },
				FPathOpening{ 1, SpurY - SouthY, SpurY - SouthY + PathWidth }, FPathOpening{ 1, Terrace.Y - TerraceHalf.Y - SouthY + Half, Terrace.Y + TerraceHalf.Y - SouthY + Half } },
			true, true);
		GardenPath(Kit, FVector2D(West, SouthY), FVector2D(EastX - Half, SouthY), PathWidth, {}, false, false);
		GardenPath(Kit, FVector2D(West, NorthY), FVector2D(EastX - Half, NorthY), PathWidth, {}, false, false);
		GardenPath(Kit, FVector2D(EastX + Half, SpurY), FVector2D(East, SpurY), PathWidth, {}, false, false);
		// The terrace: a wide square of the same paving against the east path, open to it.
		GardenPath(Kit, FVector2D(Terrace.X, Terrace.Y - TerraceHalf.Y), FVector2D(Terrace.X, Terrace.Y + TerraceHalf.Y), TerraceHalf.X * 2.0,
			{ FPathOpening{ -1, 0.0, TerraceHalf.Y * 2.0 } }, true, true);
		// The street walls, a gateway where each path comes in.
		constexpr double Gateway = 2.7;
		GardenWall(Kit, FVector2D(West - 0.15, South), FVector2D(West - 0.15, North), { { SouthY - South, Gateway }, { NorthY - South, Gateway } });
		GardenWall(Kit, FVector2D(East + 0.15, South), FVector2D(East + 0.15, North), { { SpurY - South, Gateway } });

		auto OnPaving = [&](const FVector2D& P) { return Kit.Geography.GroundAt(P, PathTop); };
		auto OnLawn = [&](const FVector2D& P) { return Kit.Geography.GroundAt(P); };
		auto Keep = [&](const FVector2D& P, double Radius) { Kit.Reserve(P, FVector2D(Radius, Radius), 0.f, 0.0); };
		// The table and its four chairs on the terrace, pulled out at odd angles.
		Kit.Mesh(EMapMesh::PlasticTable, FTransform(FRotator(0.f, 15.f, 0.f), OnPaving(Terrace)), EMapCollision::Block, EMapCull::Prop);
		for (int32 Chair = 0; Chair < 4; ++Chair)
		{
			const float Around = 30.f + Chair * 90.f + Random.FRandRange(-14.f, 14.f);
			const FVector2D Toward(FMath::Sin(FMath::DegreesToRadians(Around)), FMath::Cos(FMath::DegreesToRadians(Around)));
			const FVector2D At = Terrace + Toward * Random.FRandRange(0.78, 0.95);
			// Each faces the table, give or take.
			Kit.Mesh(EMapMesh::PlasticChair, FTransform(FRotator(0.f, Around + 180.f + Random.FRandRange(-20.f, 20.f), 0.f), OnPaving(At)), EMapCollision::Block, EMapCull::Prop);
		}
		// The bollard lights, a little off the paths' edges, on alternate sides.
		const FVector2D Bollards[] = { D(1213.0, 1217.65), D(1220.0, 1214.35), D(1227.0, 1217.65), D(1231.85, 1223.0), D(1235.15, 1228.0), D(1231.85, 1241.0),
			D(1231.85, 1247.5), D(1227.0, 1250.35), D(1220.0, 1253.65), D(1213.0, 1250.35), D(1239.5, 1232.35) };
		for (const FVector2D& Bollard : Bollards)
		{
			Kit.Mesh(EMapMesh::Bollard, FTransform(OnLawn(Bollard) - FVector(0.f, 0.f, 2.f)), EMapCollision::Block, EMapCull::Small);
			Keep(Bollard, 0.15);
		}
		// Benches on the lawn's side of the north path, looking over it, and one by the east path facing the shade tree.
		// (A bench's seat faces its -Y: yaw 270 looks south, 0 looks west.)
		const struct { FVector2D At; float Yaw; } Benches[] = { { D(1216.5, 1250.2), 270.f }, { D(1223.5, 1250.2), 270.f }, { D(1231.6, 1238.0), 0.f } };
		for (const auto& Bench : Benches)
		{
			Kit.Mesh(EMapMesh::GardenBench, FTransform(FRotator(0.f, Bench.Yaw, 0.f), OnLawn(Bench.At)), EMapCollision::Block, EMapCull::Prop);
			Kit.Reserve(Bench.At, FVector2D(0.8, 0.35), Bench.Yaw, 0.1);
		}
		// The litter bins: a red and a blue by the west gate, another red at the terrace.
		UMaterialInterface* Blue = Kit.Art.Surface(EMapSurface::CanvasBlue);
		const FVector2D Bins[] = { D(1208.6, 1217.75), D(1209.25, 1217.8), D(1235.2, 1247.95) };
		Kit.Mesh(EMapMesh::LitterBin, FTransform(FRotator(0.f, 180.f, 0.f), OnLawn(Bins[0])), EMapCollision::Block, EMapCull::Small);
		Kit.Mesh(EMapMesh::LitterBin, FTransform(FRotator(0.f, 170.f, 0.f), OnLawn(Bins[1])), EMapCollision::Block, EMapCull::Small, Blue);
		Kit.Mesh(EMapMesh::LitterBin, FTransform(FRotator(0.f, 90.f, 0.f), OnLawn(Bins[2])), EMapCollision::Block, EMapCull::Small);
		for (const FVector2D& Bin : Bins)
		{
			Keep(Bin, 0.3);
		}
		// The great spreading tree in the middle of the lawn; the generator on the grass by the east path, its cable run to
		// the feeder pillar.
		const FVector2D Shade = D(1221.5, 1235.0);
		Kit.Mesh(EMapMesh::TreeRain, FTransform(FRotator(0.f, 40.f, 0.f), OnLawn(Shade) - FVector(0.f, 0.f, 10.f)), EMapCollision::Block, EMapCull::Tree);
		Kit.Marks.AddDot(Shade, 5.f, FLinearColor(0.36f, 0.5f, 0.32f));
		Keep(Shade, 1.0);
		const FVector2D Generator = D(1231.2, 1231.0);
		Kit.Mesh(EMapMesh::Generator, FTransform(FRotator(0.f, 75.f, 0.f), OnLawn(Generator)), EMapCollision::Block, EMapCull::Prop);
		Keep(Generator, 0.6);
		FeederPillar(Kit, OnLawn(D(1241.4, 1227.0)), 270.f, Generator + FVector2D(0.15, 0.45), 30.f);
		// A tree in each corner of the lot, each its own kind.
		const struct { FVector2D At; EMapMesh Kind; float Scale; } Trees[] = { { D(1212.5, 1225.0), EMapMesh::TreeBroad, 0.95f }, { D(1213.0, 1244.0), EMapMesh::TreeBroad2, 0.9f },
			{ D(1239.5, 1221.5), EMapMesh::TreeBroad3, 1.1f }, { D(1239.8, 1255.6), EMapMesh::TreeColumn2, 1.f } };
		for (const auto& Tree : Trees)
		{
			Kit.Mesh(Tree.Kind, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), OnLawn(Tree.At) - FVector(0.f, 0.f, 10.f), FVector(Tree.Scale)), EMapCollision::Block,
				EMapCull::Tree);
			Kit.Marks.AddDot(Tree.At, 3.f, FLinearColor(0.36f, 0.5f, 0.32f));
			Keep(Tree.At, 0.8);
		}
		// The notice board inside the north gate, facing the path.
		const FVector2D Notice = D(1209.6, 1254.2);
		NoticeBoard(Kit, FMapFrame(OnLawn(Notice), 180.f));
		Kit.Reserve(Notice, FVector2D(0.2, 0.8), 0.f, 0.1);
		// Loot by the generator, on the terrace and by the notice board.
		Kit.Loot(OnLawn(Generator + FVector2D(-1.4, 0.0)), ELootTier::Medium, Random);
		Kit.Loot(OnPaving(Terrace + FVector2D(1.6, -1.8)), ELootTier::Basic, Random);
		Kit.Loot(OnLawn(D(1211.5, 1254.6)), ELootTier::Basic, Random);
		// The walks: in at the west gate, along the paths and out to the east street; and across the lawn.
		Kit.Route(TEXT("Old Town: through the garden from the west street to the east street"), { OnLawn(FVector2D(West - 2.0, SouthY)), OnPaving(FVector2D(West + 0.5, SouthY)),
			OnPaving(FVector2D(EastX, SouthY)), OnPaving(FVector2D(EastX, SpurY)), OnPaving(FVector2D(East - 0.5, SpurY)), OnLawn(FVector2D(East + 2.0, SpurY)) });
		Kit.Route(TEXT("Old Town: from the garden's north gate over the lawn to the terrace"), { OnLawn(FVector2D(West - 2.0, NorthY)), OnPaving(FVector2D(West + 1.0, NorthY)),
			OnLawn(D(1214.0, 1246.5)), OnLawn(D(1226.0, 1243.5)), OnPaving(FVector2D(EastX, 1243.5 + O.Y)), OnPaving(Terrace + FVector2D(-2.2, 2.2)) });
	}

	/**
	 * A bull's-trench brick kiln at P: a long oval of brick round a tall chimney, arches along both sides where the fired
	 * bricks are drawn out, a middle wall the fire runs round with gaps to cross through, loot by its ends.
	 */
	void BrickKiln(FIronveilMapKit& Kit, const FVector2D& P, float Yaw, FRandomStream& Random)
	{
		const float W = 5000.f;
		const float D = 2000.f;
		float Lowest = 0.f;
		const float Highest = GroundUnder(Kit, P, Yaw, W + 200.f, D + 200.f, Lowest);
		const FVector2D World = FGeo::ToWorld2D(P);
		const FMapFrame Frame(FVector(World.X, World.Y, Highest), Yaw);
		const float H = 260.f;
		TArray<FMapOpening> Arches;
		for (float X = 400.f; X < W - 300.f; X += 800.f)
		{
			Arches.Add({ X, 160.f, 0.f, 200.f, false });
		}
		Wall(Kit, Frame, EMapSurface::BrickOld, EMapSurface::BrickOld, -W * 0.5f, W, -D * 0.5f, -40.f, H + 40.f, Arches, -1.f, 120.f);
		Wall(Kit, Frame, EMapSurface::BrickOld, EMapSurface::BrickOld, -W * 0.5f, W, D * 0.5f, -40.f, H + 40.f, Arches, 1.f, 120.f);
		Kit.Box(Frame, EMapSurface::BrickOld, FVector(-W * 0.5f, 0.f, H * 0.5f - 20.f), FVector(120.f, D, H + 40.f));
		Kit.Box(Frame, EMapSurface::BrickOld, FVector(W * 0.5f, 0.f, H * 0.5f - 20.f), FVector(120.f, D, H + 40.f));
		// The middle wall the fire runs round, with gaps to cross through.
		Wall(Kit, Frame, EMapSurface::BrickOld, EMapSurface::BrickOld, -W * 0.5f + 300.f, W - 600.f, 0.f, -40.f, H, { { (W - 600.f) * 0.3f, 200.f, 0.f, H + 10.f, false }, { (W - 600.f) * 0.7f, 200.f, 0.f, H + 10.f, false } }, 1.f, 150.f);
		Kit.Mesh(EMapMesh::Chimney, FTransform(FRotator::ZeroRotator, Frame.World(FVector(0.f, 0.f, -40.f))), EMapCollision::Block, EMapCull::Never);
		Kit.Footprint(P, FVector2D(W, D) / 200.0, Yaw, FLinearColor(0.58f, 0.34f, 0.26f));
		Kit.Marks.AddDot(P, 2.5f, FLinearColor(0.3f, 0.15f, 0.1f));
		Kit.Loot(Frame.World(FVector(-W * 0.3f, -D * 0.25f, 0.f)), ELootTier::Medium, Random, ELootTheme::Industrial);
		Kit.Loot(Frame.World(FVector(W * 0.3f, D * 0.25f, 0.f)), ELootTier::Medium, Random, ELootTheme::Industrial);
	}

	/** An old muzzle-loading cannon on its wooden carriage, the barrel toward the frame's -Y. */
	void Cannon(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw)
	{
		const FMapFrame Frame(Kit.Geography.GroundAt(Center), Yaw);
		Kit.Box(Frame, EMapSurface::WoodDark, FVector(0.f, 20.f, 45.f), FVector(90.f, 170.f, 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		for (const float Side : { -1.f, 1.f })
		{
			// Wheels on an axle across the carriage (the cylinder's axis turned onto local X).
			Kit.Cylinder(EMapSurface::WoodDark, Frame.World(FVector(Side * 58.f, -20.f, 45.f)), 90.f, 14.f, Frame.Rotation(FQuat(FVector::RightVector, UE_HALF_PI)), EMapCollision::Block, EMapCull::Prop);
		}
		// The barrel along local Y, its muzzle raised a little.
		Kit.Cylinder(EMapSurface::PaintBlack, Frame.World(FVector(0.f, -40.f, 82.f)), 38.f, 280.f, Frame.Rotation(FQuat(FVector::ForwardVector, UE_HALF_PI - 0.1f)), EMapCollision::Block, EMapCull::Prop);
		Kit.Reserve(Center, FVector2D(1.0, 1.8), Yaw, 0.5);
	}

	/** A concrete sentry box open at the front (local -Y) above waist height, under a tin roof. */
	void SentryBox(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw)
	{
		const FMapFrame Frame(Kit.Geography.GroundAt(Center), Yaw);
		Kit.Box(Frame, EMapSurface::PlasterWhite, FVector(0.f, 70.f, 120.f), FVector(160.f, 12.f, 240.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		for (const float Side : { -1.f, 1.f })
		{
			Kit.Box(Frame, EMapSurface::PlasterWhite, FVector(Side * 74.f, 0.f, 120.f), FVector(12.f, 152.f, 240.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Box(Frame, EMapSurface::PlasterWhite, FVector(0.f, -70.f, 50.f), FVector(160.f, 12.f, 100.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		RoofPanel(Kit, Frame, EMapSurface::TinGreen, FVector(0.f, 0.f, 248.f), FVector(200.f, 200.f, 8.f), -0.05f, EMapCollision::Block, EMapCull::Prop);
		Kit.Footprint(Center, FVector2D(0.9), Yaw, FLinearColor(0.75f, 0.75f, 0.72f));
	}

	// ---------------------------------------------------------------------------------------------------------------
	// The places.

	void BuildVillage(FIronveilMapKit& Kit)
	{
		// In map metres. A Bengal village is homesteads in clusters (paras), each round a shared yard on its raised
		// ground with a grove, the haat (market) where the lanes cross, a school, a two-storey pakka house,
		// and the paddy fields all round.
		FRandomStream Random(1101);
		const EMapSurface Roofs[] = { EMapSurface::TinRust, EMapSurface::TinGrey, EMapSurface::TinRed, EMapSurface::TinGreen, EMapSurface::TinBlue };
		const EMapSurface Goods[] = { EMapSurface::CanvasYellow, EMapSurface::CanvasRed, EMapSurface::PlasterMint, EMapSurface::PlasterOchre };

		// The haat: a stall at the lanes' crossing, under the giant spreading tree.
		struct FStall { FVector2D Center; float Yaw; };
		const FStall Stalls[] = { { { 279.0, 1253.0 }, FaceSouth } };
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Stalls); ++Index)
		{
			const FVector Base = Kit.Geography.GroundAt(Stalls[Index].Center);
			const FMapFrame Frame(Base, Stalls[Index].Yaw);
			for (const FVector2D& Post : { FVector2D(-140, -110), FVector2D(140, -110), FVector2D(-140, 110), FVector2D(140, 110) })
			{
				Kit.Box(Frame, EMapSurface::Bamboo, FVector(Post.X, Post.Y, 120.f), FVector(10.f, 10.f, 240.f + (Post.Y < 0 ? 30.f : 0.f)), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
			Kit.Box(Frame, Roofs[(Index * 2) % 5], FVector(0.f, 0.f, 255.f), FVector(330.f, 270.f, 6.f), FQuat(FVector::ForwardVector, 0.12f));
			Kit.Box(Frame, EMapSurface::Wood, FVector(0.f, -40.f, 40.f), FVector(250.f, 100.f, 80.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			for (int32 Pile = 0; Pile < 3; ++Pile)
			{
				Kit.Box(Frame, Goods[(Index + Pile) % 4], FVector(-80.f + Pile * 80.f, -40.f, 95.f), FVector(55.f, 55.f, 30.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			}
			Kit.Footprint(Stalls[Index].Center, FVector2D(1.6, 1.3), Stalls[Index].Yaw, FLinearColor(0.7f, 0.55f, 0.35f));
			if (Index % 2 == 0)
			{
				Kit.Loot(Frame.World(FVector(0.f, 60.f, 0.f)), ELootTier::Basic, Random, ELootTheme::Commercial);
			}
		}
		const FVector2D BigTree(247.0, 1272.0);
		Kit.Mesh(EMapMesh::Banyan, FTransform(FRotator(0.f, 40.f, 0.f), Kit.Geography.GroundAt(BigTree, -15.f)), EMapCollision::Block, EMapCull::Tree);
		Kit.Marks.AddDot(BigTree, 10.f, TreeMark);
		Kit.Reserve(BigTree, FVector2D(1.5), 0.f, 0.5);

		// The school: two floors round its yard.
		FBuildingSpec School;
		School.Center = FVector2D(214.0, 1208.0);
		School.Yaw = FaceNorth;
		School.Width = 2000.f;
		School.Depth = 900.f;
		School.Floors = 2;
		School.Wall = EMapSurface::PlasterOchre;
		School.Trim = EMapSurface::PlasterWhite;
		School.RoofKind = FBuildingSpec::ERoof::Flat;
		School.bRoofAccess = true;
		School.bBalconies = true;
		School.Plan = FBuildingSpec::EPlan::CentralHall;
		School.Use = FBuildingSpec::EUse::School;
		School.Loot = ELootTier::Medium;
		School.LootTheme = ELootTheme::Commercial;
		School.LootSpotsPerFloor = 2;
		School.Seed = 1102;
		Building(Kit, School);

		// A two-storey village home in brick and render, a roof terrace with its water tanks over it.
		FBuildingSpec VillageHome;
		VillageHome.Label = TEXT("Village pakka house");
		VillageHome.Center = FVector2D(312.0, 1213.0);
		VillageHome.Yaw = FaceNorth;
		VillageHome.Width = 1200.f;
		VillageHome.Depth = 950.f;
		VillageHome.Floors = 2;
		VillageHome.FloorHeight = 310.f;
		VillageHome.Wall = EMapSurface::PlasterMint;
		VillageHome.Trim = EMapSurface::PlasterWhite;
		VillageHome.RoofKind = FBuildingSpec::ERoof::Flat;
		VillageHome.bRoofAccess = true;
		VillageHome.bRoofTanks = true;
		VillageHome.bDoorCanopy = true;
		VillageHome.DoorAt = 0.5f;
		VillageHome.Loot = ELootTier::Basic;
		VillageHome.LootTheme = ELootTheme::Residential;
		VillageHome.Seed = 1103;
		Building(Kit, VillageHome);

		// The para: three homes of different designs facing their shared yard, a grove round them. Each design stands
		// once on the map (IronveilMapHouses::Build).
		struct FHome { FVector2D Offset; float Yaw; EHouseDesign Design; };
		struct FPara { FVector2D Yard; TArray<FHome> Homes; };
		const FPara Paras[] = {
			{ { 291.0, 1353.0 }, { { { -21.0, 2.0 }, FaceEast, EHouseDesign::Bungalow }, { { 2.0, 18.0 }, FaceSouth, EHouseDesign::OutsideStairHouse },
				{ { 22.0, 1.0 }, FaceWest, EHouseDesign::Cottage } } },
			// The west para, where its lane ends: the tin house and the mud house.
			{ { 168.0, 1293.0 }, { { { -21.0, 2.0 }, FaceEast, EHouseDesign::TinHouse }, { { 2.0, 18.0 }, FaceSouth, EHouseDesign::MudHouse } } },
			// The east para up its track from the village road: the two-storey brick house and the bamboo house.
			{ { 352.0, 1270.0 }, { { { -19.0, 3.0 }, FaceEast, EHouseDesign::BrickTinHouse }, { { 3.0, 18.0 }, FaceSouth, EHouseDesign::BambooHouse } } },
		};
		int32 Built = 0;
		for (int32 ParaIndex = 0; ParaIndex < UE_ARRAY_COUNT(Paras); ++ParaIndex)
		{
			const FPara& Para = Paras[ParaIndex];
			for (int32 HomeIndex = 0; HomeIndex < Para.Homes.Num(); ++HomeIndex)
			{
				const FHome& Home = Para.Homes[HomeIndex];
				const FVector2D Half = IronveilMapHouses::HalfSize(Home.Design);
				const FVector2D P = Para.Yard + Home.Offset;
				if (!CanBuild(Kit, P, Home.Yaw, Half.X, Half.Y, 2.0))
				{
					UE_LOG(LogIronveilContent, Warning, TEXT("Village: no room for a %s at (%.0f, %.0f)."), IronveilMapHouses::Name(Home.Design), P.X, P.Y);
					continue;
				}
				IronveilMapHouses::Build(Kit, Home.Design, P, Home.Yaw, ELootTier::Basic, 2000 + ParaIndex * 31 + HomeIndex * 7);
				++Built;
			}
			// The yard between them: a tube well and a haystack.
			TubeWell(Kit, Kit.Geography.GroundAt(Para.Yard + FVector2D(-3.0, -6.0)));
			Haystack(Kit, Kit.Geography.GroundAt(Para.Yard + FVector2D(6.0, -9.0), -10.f), 300.f);
			const EMapMesh Grove[] = { EMapMesh::Palm, EMapMesh::Pine, EMapMesh::TreeRain2, EMapMesh::Bush2, EMapMesh::Palm2 };
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Grove); ++Index)
			{
				const double Angle = UE_TWO_PI * (Index + Random.FRandRange(0.f, 0.6f)) / UE_ARRAY_COUNT(Grove) + ParaIndex;
				const FVector2D Tree = Para.Yard + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Random.FRandRange(34.0, 42.0);
				if (Kit.IsFree(Tree, 1.5) && !Kit.Geography.IsWater(Tree, 20.f) && Kit.Geography.RoadDistance(Tree) > 2.5 && !FGeo::IsPaddy(Tree)
					&& Kit.ClearOfStructures(Tree, IronveilMapFoliage::CrownRadius(Grove[Index]) * 0.8))
				{
					const bool bSolid = Grove[Index] != EMapMesh::Bush2;
					if (Kit.Mesh(Grove[Index], FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(Tree, -15.f), FVector(Random.FRandRange(0.95f, 1.12f))),
						bSolid ? EMapCollision::Block : EMapCollision::None, bSolid ? EMapCull::Tree : EMapCull::Small, nullptr, bSolid))
					{
						Kit.Marks.AddDot(Tree, 3.5f, TreeMark);
						Kit.Reserve(Tree, FVector2D(1.0, 1.0), 0.f, 0.5);
					}
				}
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Village: %d homes in its three paras, the haat, the school and the pakka house."), Built);
	}

	void BuildCantonment(FIronveilMapKit& Kit)
	{
		// In the cantonment's design: a compact base on its plateau above the Padma, nothing in it without a use. The
		// avenue runs in from the east gate on the west road to the parade ground; the barracks, the mess and the
		// headquarters face it from the north, the hangar, the motor pool and the helipad from the south; the quarter
		// guard and the armoury stand by the gates, the officer's house in the north-west corner. Spreading trees line the
		// avenue.
		FRandomStream Random(1201);
		const FVector2D Center(450.0, 1373.0);
		const FVector2D Half(115.0, 80.0);
		const FVector2D SW = Center - Half;
		const FVector2D NE = Center + Half;
		FenceLine(Kit, FVector2D(SW.X, NE.Y), NE, TArray<FFenceGap>{ { 185.0, 11.0 }, { 60.0, 6.0 } }, true);
		FenceLine(Kit, SW, FVector2D(NE.X, SW.Y), TArray<FFenceGap>{ { 70.0, 7.0 }, { 165.0, 6.0 } }, true);
		FenceLine(Kit, SW, FVector2D(SW.X, NE.Y), TArray<FFenceGap>{ { 95.0, 7.0 } }, true);
		FenceLine(Kit, FVector2D(NE.X, SW.Y), NE, Half.Y, 13.0, true);
		// The main gate: a striped boom across the avenue, a sentry box outside (the map's one of each).
		GateBoom(Kit, FVector2D(NE.X + 2.5, Center.Y), FaceWest, 640.f);
		SentryBox(Kit, FVector2D(NE.X + 5.0, Center.Y - 8.0), FaceEast);
		// Jersey barriers lining the approach to the main gate either side of the road: cover for whoever holds it.
		IronveilMapBarriers::Run(Kit, IronveilMapBarriers::ERun::JerseyBarriers, FVector2D(NE.X + 1.5, Center.Y + 8.0), FVector2D(NE.X + 10.5, Center.Y + 8.0), {}, 1203);
		IronveilMapBarriers::Run(Kit, IronveilMapBarriers::ERun::JerseyBarriers, FVector2D(NE.X + 1.5, Center.Y - 11.5), FVector2D(NE.X + 10.5, Center.Y - 11.5), {}, 1204);

		// The parade ground at the avenue's end, the saluting dais and the flag on its far side.
		const FVector2D Parade(380.0, 1373.0);
		Kit.Box(EMapSurface::ConcreteDark, Kit.Geography.GroundAt(Parade, -14.f), FVector(8000.f, 6400.f, 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		Kit.Footprint(Parade, FVector2D(32.0, 40.0), FaceNorth, FLinearColor(0.58f, 0.58f, 0.56f));
		{
			const FMapFrame Dais(Kit.Geography.GroundAt(FVector2D(354.0, 1373.0)), FaceEast);
			Kit.Box(Dais, EMapSurface::Concrete, FVector(0.f, 0.f, 30.f), FVector(600.f, 300.f, 60.f));
			Kit.Box(Dais, EMapSurface::Concrete, FVector(0.f, -190.f, 15.f), FVector(240.f, 80.f, 30.f));
			for (const FVector2D& Post : { FVector2D(-270, -120), FVector2D(270, -120), FVector2D(-270, 120), FVector2D(270, 120) })
			{
				Kit.Box(Dais, EMapSurface::PaintWhite, FVector(Post.X, Post.Y, 200.f), FVector(16.f, 16.f, 280.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
			RoofPanel(Kit, Dais, EMapSurface::TinGreen, FVector(0.f, 0.f, 346.f), FVector(680.f, 380.f, 8.f), -0.04f, EMapCollision::Block, EMapCull::Prop);
			FlagPole(Kit, Dais.Child(FVector(420.f, 0.f, 0.f), 0.f), 1200.f, EMapSurface::PaintGreen);
		}

		// North of the avenue: two barracks of different ages (the old brick block and a shorter concrete one), the
		// mess and the headquarters behind them; by the gates the quarter guard and the armoury.
		struct FBlock
		{
			FVector2D Center;
			float Yaw;
			float Width;
			float Depth;
			int32 Floors;
			EMapSurface Wall;
			EMapSurface Trim;
			EMapSurface Roof;
			FBuildingSpec::ERoof RoofKind;
			ELootTier Loot;
			int32 Spots;
		};
		const FBlock Blocks[] = {
			{ { 455.0, 1395.0 }, FaceSouth, 3000.f, 900.f, 1, EMapSurface::BrickRed, EMapSurface::PlasterWhite, EMapSurface::TinGreen, FBuildingSpec::ERoof::Gable, ELootTier::Good, 3 },
			{ { 490.0, 1395.0 }, FaceSouth, 2200.f, 900.f, 1, EMapSurface::Concrete, EMapSurface::PaintGreen, EMapSurface::TinRust, FBuildingSpec::ERoof::Gable, ELootTier::Good, 3 },
			{ { 455.0, 1430.0 }, FaceSouth, 1800.f, 1000.f, 2, EMapSurface::PlasterCream, EMapSurface::PlasterWhite, EMapSurface::TinGrey, FBuildingSpec::ERoof::Flat, ELootTier::Medium, 2 },
			{ { 492.0, 1430.0 }, FaceSouth, 1700.f, 1100.f, 2, EMapSurface::PlasterWhite, EMapSurface::PaintGreen, EMapSurface::TinGrey, FBuildingSpec::ERoof::Flat, ELootTier::Best, 2 },
			{ { 545.0, 1385.0 }, FaceSouth, 900.f, 900.f, 1, EMapSurface::PlasterCream, EMapSurface::PaintGreen, EMapSurface::TinRed, FBuildingSpec::ERoof::Flat, ELootTier::Good, 1 },
			{ { 548.0, 1420.0 }, FaceWest, 1000.f, 900.f, 1, EMapSurface::ConcreteDark, EMapSurface::PaintGreen, EMapSurface::TinGrey, FBuildingSpec::ERoof::Flat, ELootTier::Best, 2 },
		};
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Blocks); ++Index)
		{
			const FBlock& Block = Blocks[Index];
			FBuildingSpec Spec;
			Spec.Center = Block.Center;
			Spec.Yaw = Block.Yaw;
			Spec.Width = Block.Width;
			Spec.Depth = Block.Depth;
			Spec.Floors = Block.Floors;
			Spec.Wall = Block.Wall;
			Spec.Trim = Block.Trim;
			Spec.Roof = Block.Roof;
			Spec.RoofKind = Block.RoofKind;
			Spec.bRoofAccess = Block.RoofKind == FBuildingSpec::ERoof::Flat;
			Spec.Loot = Block.Loot;
			Spec.LootTheme = ELootTheme::Military;
			Spec.LootSpotsPerFloor = Block.Spots;
			Spec.Seed = 3000 + Index;
			Spec.MapColor = RoofColor(Spec.Roof);
			Building(Kit, Spec);
		}
		// The officer's house in its corner.
		IronveilMapHouses::Build(Kit, EHouseDesign::Villa, FVector2D(400.0, 1435.0), FaceSouth, ELootTier::Medium, 3011);

		// South of the avenue: the hangar, its door to the avenue; the motor pool on its apron at the north road's end;
		// the helipad and the supply depot in the south-west.
		BigShed(Kit, FVector2D(460.0, 1340.0), FaceNorth, 4000.f, 2500.f, 1000.f, EMapSurface::CladOlive, EMapSurface::Galvanised, 1400.f, 750.f, true, ELootTier::Best, 4, 3200, ELootTheme::Military);
		{
			const FVector2D Pool(520.0, 1307.0);
			Kit.Box(EMapSurface::Concrete, Kit.Geography.GroundAt(Pool, -14.f), FVector(2000.f, 4400.f, 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
			const FMapFrame Shed(Kit.Geography.GroundAt(FVector2D(520.0, 1304.0)), FaceSouth);
			for (const float X : { -700.f, 0.f, 700.f })
			{
				for (const float Y : { -380.f, 380.f })
				{
					Kit.Box(Shed, EMapSurface::Metal, FVector(X, Y, 230.f), FVector(20.f, 20.f, 460.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				}
			}
			RoofPanel(Kit, Shed, EMapSurface::TinGreen, FVector(0.f, 0.f, 470.f), FVector(1500.f, 860.f, 10.f), 0.05f);
			Kit.Footprint(Pool, FVector2D(22.0, 10.0), FaceNorth, RoofColor(EMapSurface::TinGreen));
			Kit.Loot(Shed.World(FVector(0.f, 250.f, 0.f)), ELootTier::Good, Random, ELootTheme::Military);
		}
		{
			const FVector Pad = Kit.Geography.GroundAt(FVector2D(375.0, 1313.0));
			Kit.Cylinder(EMapSurface::ConcreteDark, Pad + FVector(0.f, 0.f, 4.f), 1600.f, 16.f, FQuat::Identity, EMapCollision::None, EMapCull::Building);
			Kit.Box(EMapSurface::PaintWhite, Pad + FVector(0.f, 0.f, 13.f), FVector(80.f, 600.f, 2.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			for (const float Side : { -1.f, 1.f })
			{
				Kit.Box(EMapSurface::PaintWhite, Pad + FVector(0.f, Side * 260.f, 13.f), FVector(500.f, 80.f, 2.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
			Kit.Footprint(FVector2D(375.0, 1313.0), FVector2D(8.0), 0.f, FLinearColor(0.5f, 0.52f, 0.5f));
		}
		{
			// The supply depot: the map's one shipping container.
			Container(Kit, Kit.Geography.GroundAt(FVector2D(405.0, 1306.0)), FaceNorth, EMapSurface::ContainerGreen);
			Kit.Reserve(FVector2D(405.0, 1306.0), FVector2D(4.0, 2.0), FaceNorth, 1.0);
			Kit.Loot(Kit.Geography.GroundAt(FVector2D(411.0, 1301.0)), ELootTier::Good, Random, ELootTheme::Military);
		}
		Bunker(Kit, FVector2D(460.0, 1301.0), FaceSouth, 3300);
		// A working base fills its yard (the 2026-12-21 reference): arched stores in pairs either side of the avenue's
		// east half, containers stacked two high, and a sandbagged post in each corner; each where the ground is free.
		{
			int32 Huts = 0;
			const FVector2D HutSpots[] = { { 488.0, 1322.0 }, { 501.0, 1322.0 }, { 545.0, 1342.0 }, { 545.0, 1355.0 }, { 512.0, 1405.0 }, { 512.0, 1418.0 },
				{ 520.0, 1446.0 }, { 395.0, 1405.0 } };
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(HutSpots) && Huts < 6; ++Index)
			{
				const float HutYaw = HutSpots[Index].X > 530.0 || HutSpots[Index].Y > 1440.0 ? 90.f : 0.f;
				if (CanBuild(Kit, HutSpots[Index], HutYaw, 7.6, 4.4))
				{
					IronveilMapBarriers::ArchHut(Kit, HutSpots[Index], HutYaw, 1210 + Index);
					++Huts;
				}
			}
			const EMapSurface Paints[] = { EMapSurface::ContainerGreen, EMapSurface::ContainerGrey, EMapSurface::ContainerRed, EMapSurface::ContainerBlue };
			const FVector2D Stacks[] = { { 532.0, 1388.0 }, { 532.0, 1393.0 }, { 480.0, 1356.0 }, { 559.0, 1300.0 }, { 360.0, 1300.0 } };
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Stacks); ++Index)
			{
				if (!CanBuild(Kit, Stacks[Index], FaceNorth, 3.6, 1.6))
				{
					continue;
				}
				const FVector Base = Kit.Geography.GroundAt(Stacks[Index], -4.f);
				Container(Kit, Base, FaceNorth, Paints[Index % 4]);
				if (Index % 2 == 0)
				{
					Container(Kit, Base + FVector(0.f, 0.f, 259.f), FaceNorth + Random.FRandRange(-3.f, 3.f), Paints[(Index + 1) % 4]);
				}
				Kit.Reserve(Stacks[Index], FVector2D(3.1, 1.3), FaceNorth, 1.0);
			}
			// The posts: a ring of sandbags three-quarters round, open toward the yard.
			const FVector2D Posts[] = { { 345.0, 1303.0 }, { 555.0, 1303.0 }, { 345.0, 1443.0 }, { 555.0, 1443.0 } };
			for (const FVector2D& Post : Posts)
			{
				if (!CanBuild(Kit, Post, 0.f, 3.0, 3.0))
				{
					continue;
				}
				const FVector2D Inward = (Center - Post).GetSafeNormal();
				const float Open = FMath::RadiansToDegrees(FMath::Atan2(Inward.X, Inward.Y));
				const FMapFrame Ring(Kit.Geography.GroundAt(Post), Open);
				for (int32 Bag = 0; Bag < 10; ++Bag)
				{
					const float Angle = FMath::DegreesToRadians(60.f + 240.f * Bag / 9.f);
					SandbagStack(Kit, Ring, FVector(FMath::Cos(Angle) * 220.f, FMath::Sin(Angle) * 220.f, 0.f), FMath::RadiansToDegrees(Angle) + 90.f);
				}
				Kit.Reserve(Post, FVector2D(2.6, 2.6), 0.f, 0.5);
				Kit.Loot(Ring.World(FVector::ZeroVector), ELootTier::Basic, Random, ELootTheme::Military);
			}
		}
		// Spreading trees along the avenue, well apart.
		for (double X = 424.0; X < 560.0; X += 34.0)
		{
			for (const double Y : { 1364.0, 1382.0 })
			{
				const FVector2D P(X + Random.FRandRange(-1.0, 1.0), Y);
				const EMapMesh Kind = Y < Center.Y ? EMapMesh::TreeRain2 : EMapMesh::TreeBroad;
				if (Kit.IsFree(P, 2.0) && Kit.Geography.RoadDistance(P) > 2.0 && Kit.ClearOfStructures(P, IronveilMapFoliage::CrownRadius(Kind) * 0.8))
				{
					Kit.Mesh(Kind, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(P, -15.f),
						FVector(Random.FRandRange(0.92f, 1.05f))), EMapCollision::Block, EMapCull::Tree);
					Kit.Marks.AddDot(P, 4.f, TreeMark);
					Kit.Reserve(P, FVector2D(1.0), 0.f, 0.5);
				}
			}
		}
	}

	void BuildBrickFields(FIronveilMapKit& Kit)
	{
		FRandomStream Random(1301);
		// One working yard round one bull's-trench kiln: a long oval of brick round a tall chimney, the fired bricks
		// stacked by its arches waiting for the trucks, the
		// workers' sheds and the tailoring workshop their families worked in. Nothing laid out for its own sake.
		BrickKiln(Kit, FVector2D(495.0, 898.0), FaceNorth, Random);
		// Fired bricks in a head-high stack by the kiln's arches, where they were drawn out and wait to be loaded: cover
		// to stand behind (the first spot with room).
		const FVector2D StackSpots[] = { { 453.0, 872.0 }, { 476.0, 866.0 }, { 501.0, 873.0 }, { 525.0, 867.0 }, { 541.0, 887.0 }, { 547.0, 907.0 }, { 448.0, 900.0 } };
		int32 Stacks = 0;
		for (const FVector2D& Spot : StackSpots)
		{
			if (Stacks > 0)
			{
				break;
			}
			const FVector2D P = Spot + FVector2D(Random.FRandRange(-2.0, 2.0), Random.FRandRange(-2.0, 2.0));
			const float Length = Random.FRandRange(320.f, 540.f);
			const float Width = Random.FRandRange(190.f, 280.f);
			const float Height = Random.FRandRange(150.f, 210.f);
			const float Yaw = FaceNorth + Random.FRandRange(-25.f, 25.f);
			if (!CanPlace(Kit, P, Yaw, Length / 200.0, Width / 200.0, 3.0))
			{
				continue;
			}
			const FMapFrame Frame(Kit.Geography.GroundAt(P), Yaw);
			Kit.Box(Frame, Random.FRand() < 0.5f ? EMapSurface::BrickOld : EMapSurface::BrickRed, FVector(0.f, 0.f, Height * 0.5f - 5.f), FVector(Length, Width, Height), FQuat::Identity,
				EMapCollision::Block, EMapCull::Prop);
			Kit.Marks.AddRect(P, FVector2D(Length, Width) / 200.0, 90.f - Yaw, FLinearColor(0.66f, 0.38f, 0.3f));
			Kit.Reserve(P, FVector2D(Length, Width) / 200.0, Yaw, 0.6);
			++Stacks;
		}
		Kit.Loot(Kit.Geography.GroundAt(FVector2D(497.0, 858.0)), ELootTier::Medium, Random, ELootTheme::Industrial);
		UE_LOG(LogIronveilContent, Display, TEXT("Brick fields: the kiln, %d stack of fired bricks, the clay pit, the workers' shed and the tailoring workshop."), Stacks);
		// The labour line: the kiln workers' hut.
		struct FHut { FVector2D Center; float Width; EMapSurface Wall; EMapSurface Roof; };
		const FHut Huts[] = {
			{ { 453.0, 849.0 }, 700.f, EMapSurface::BrickOld, EMapSurface::TinRust },
		};
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Huts); ++Index)
		{
			FBuildingSpec Hut;
			Hut.Center = Huts[Index].Center;
			Hut.Label = TEXT("Brick fields workers' hut");
			Hut.Yaw = FaceNorth;
			Hut.Width = Huts[Index].Width;
			// Its one room 5 m across or more, as every room is.
			Hut.Depth = 560.f;
			Hut.FloorHeight = 280.f;
			Hut.Wall = Huts[Index].Wall;
			Hut.Trim = EMapSurface::WoodDark;
			Hut.Roof = Huts[Index].Roof;
			Hut.RoofKind = FBuildingSpec::ERoof::Shed;
			Hut.Loot = ELootTier::Basic;
			Hut.LootTheme = ELootTheme::Residential;
			Hut.Seed = 3470 + Index;
			Hut.MapColor = RoofColor(Hut.Roof);
			Building(Kit, Hut);
		}
		// The workers' shed: an open timber shed with its benches and stacked timber.
		const FVector2D Sheds[] = { FVector2D(445.0, 935.0) };
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Sheds); ++Index)
		{
			const float Floor = OpenShed(Kit, Sheds[Index], FaceNorth, Index == 0 ? 1200.f : 900.f, 620.f, 280.f, EMapSurface::TinRust, Index == 0 ? EMapSurface::Bamboo : EMapSurface::WoodDark,
				EShedUse::Workshop, 3490 + Index);
			Kit.Loot(FVector(FGeo::ToWorld2D(Sheds[Index] + FVector2D(-2.0, 0.0)), Floor), ELootTier::Medium, Random, ELootTheme::Industrial);
		}
		// The tailoring workshop the brick fields' families worked in: two floors, a few work benches on each, a roof
		// reached by its stair house.
		FBuildingSpec Workshop;
		Workshop.Center = FVector2D(590.0, 918.0);
		Workshop.Label = TEXT("Tailoring Workshop");
		Workshop.Yaw = FaceNorth;
		Workshop.Width = 1600.f;
		Workshop.Depth = 1100.f;
		Workshop.Floors = 2;
		Workshop.FloorHeight = 330.f;
		Workshop.Wall = EMapSurface::PlasterCream;
		Workshop.Trim = EMapSurface::Trim;
		Workshop.RoofKind = FBuildingSpec::ERoof::Flat;
		Workshop.bRoofAccess = true;
		Workshop.bWorkTables = true;
		Workshop.bRoofTanks = true;
		Workshop.Loot = ELootTier::Medium;
		Workshop.LootTheme = ELootTheme::Industrial;
		Workshop.LootSpotsPerFloor = 2;
		Workshop.Seed = 3500;
		Building(Kit, Workshop);
	}

	/**
	 * Where the Sundarbans' mangrove forest grows (design metres): in the swamp, 25 to 37 m back from the sea (a ragged
	 * edge), so a bare mudflat lies between the forest and the water as it does at low tide; never in the creek.
	 */
	bool IsMangroveForest(const FIronveilMapKit& Kit, const FVector2D& Design)
	{
		const FVector2D Map = FGeo::Shifted(Design);
		const double Edge = 31.0 + 6.0 * FMath::PerlinNoise2D(FVector2D(Map.X / 18.0 + 4.3, Map.Y / 18.0 - 7.1));
		return FGeo::SwampWeight(Map, 15.0) > 0.5 && Kit.Geography.SeaDistance(Design) < -Edge && !Kit.Geography.IsWater(Design, 10.f);
	}

	/** How wide the concrete plinths of the jetty's lamp posts are, where the railings butt against them. */
	constexpr float JettyLampPost = 30.f;

	/**
	 * One of the jetty's lamp posts: a dark steel pole on a pale concrete plinth as tall as the railing, standing in its line
	 * at Foot (local), a bracket from the pole's head reaching in over the deck (toward local Y * Inward) to a slim lamp
	 * head with its glass lens underneath.
	 */
	void JettyLamp(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& Foot, float Inward)
	{
		constexpr float Plinth = 105.f;
		constexpr float PoleHeight = 480.f;
		constexpr float Head = Plinth + PoleHeight;
		Kit.Box(Frame, EMapSurface::Paving, Foot + FVector(0.f, 0.f, Plinth * 0.5f), FVector(JettyLampPost, JettyLampPost, Plinth), FQuat::Identity, EMapCollision::Block,
			EMapCull::Prop);
		Kit.Cylinder(EMapSurface::Metal, Frame.World(Foot + FVector(0.f, 0.f, Plinth + PoleHeight * 0.5f)), 14.f, PoleHeight, Frame.Rotation(), EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::Metal, Foot + FVector(0.f, Inward * 58.f, Head - 10.f), FVector(8.f, 116.f, 8.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::Metal, Foot + FVector(0.f, Inward * 112.f, Head - 20.f), FVector(28.f, 50.f, 12.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::Window, Foot + FVector(0.f, Inward * 112.f, Head - 27.f), FVector(22.f, 42.f, 2.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
	}

	/**
	 * The Sundarbans' jetty, built as the coast's heavy concrete jetties are (the one at Moheshkhali): a 6 m deck of cast
	 * concrete on two deep girders, carried every 12 m by a pier of two round columns under a cross-head; a kerb and a
	 * cast concrete railing along both sides, a lamp on a steel pole every third pier; weathered grey concrete throughout,
	 * stained green-grey up to the high-water line. It starts flush with a concrete apron on the land at Start (a stair up
	 * on to it where the land lies well below) and runs level along Direction, about 3 m over the mud, out over the water
	 * (at most MaxLength metres) to a platform 20 by 30 m whose back edge stands 4 m out from the shore, reaching further
	 * out to one side than the other: kerbed and railed round, a lamp at each corner, a tea kiosk, cargo waiting for the
	 * boats and benches on it, and a stair down its seaward side to a landing in the water where a passenger speedboat and
	 * an engine boat lie moored to its bollards. The mangroves keep back from it on both sides. Design metres throughout.
	 */
	void MangroveJetty(FIronveilMapKit& Kit, const FVector2D& Start, const FVector2D& Direction, double MaxLength, int32 Seed)
	{
		FRandomStream Random(Seed);
		constexpr float Width = 600.f;
		constexpr float Kerb = 20.f;
		constexpr float KerbWidth = 25.f;
		constexpr float RailY = Width * 0.5f - KerbWidth * 0.5f;
		constexpr float SlabDepth = 35.f;
		// The girders' and the piers' cross-heads' undersides (local, under the deck's top): shallow enough that a player
		// walks upright under the girders where the mud lies lowest.
		constexpr float GirderBottom = -95.f;
		constexpr float HeadBottom = -160.f;
		constexpr float SpanLength = 1200.f;
		// Pale bare concrete, the railing cast with the deck; the structure under it darker and weathered.
		constexpr EMapSurface Deck = EMapSurface::Paving;
		constexpr EMapSurface RailLook = EMapSurface::Paving;
		constexpr EMapSurface Structure = EMapSurface::ConcreteDark;
		constexpr double PlatformDepth = 20.0;
		constexpr float PlatformHalf = 1500.f;
		// The platform reaches 3 m further out on one side, so the jetty comes on to it off its middle, as there.
		constexpr float PlatformShift = 300.f;
		constexpr float StairWidth = 240.f;
		constexpr float EndPost = 40.f;
		// A railing's end panel stops at a lamp's plinth or a stair's post's face: its line ends this far short of the post.
		constexpr float LampClear = JettyLampPost * 0.5f + IronveilMapArt::RailPanelDepth * 0.5f;
		constexpr float PostClear = IronveilMapArt::RailPostWidth * 0.5f + IronveilMapArt::RailPanelDepth * 0.5f;
		const FLinearColor JettyMark(0.6f, 0.6f, 0.58f);
		const FVector2D Along = Direction.GetSafeNormal();
		const FVector2D Across(Along.Y, -Along.X);
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Along.X, Along.Y));
		auto At = [&](double AlongMetres, double AcrossMetres) { return Start + Along * AlongMetres + Across * AcrossMetres; };

		// Out to where the sea begins, the platform's back edge 4 m out over it so the whole platform stands in the water;
		// the deck a hand's height over the land it starts from and at least 2.8 m over the lowest mud or water it crosses.
		double Shore = -1.0;
		float Lowest = TNumericLimits<float>::Max();
		for (double S = 0.0; S <= MaxLength && Shore < 0.0; S += 1.0)
		{
			Lowest = FMath::Min(Lowest, FMath::Max(Kit.Geography.HeightAt(At(S, 0.0)), FGeo::WaterLevel));
			if (Kit.Geography.SeaDistance(At(S, 0.0)) > 0.0)
			{
				Shore = S;
			}
		}
		const double Front = Shore < 0.0 ? MaxLength : FMath::Min(Shore + 4.0 + PlatformDepth, MaxLength);
		const double Back = Front - PlatformDepth;
		const float StartGround = Kit.Geography.HeightAt(Start);
		const float Top = FMath::Max(StartGround + 10.f, Lowest + 280.f);
		const FVector2D StartWorld = FGeo::ToWorld2D(Start);
		// Local X along the jetty from its start, Y across it, Z = 0 the deck's top.
		const FMapFrame Frame(FVector(StartWorld.X, StartWorld.Y, Top), Yaw);
		auto LocalGround = [&](float X, float Y) { return Kit.Geography.HeightAt(At(X / 100.0, Y / 100.0)) - Top; };
		// A round column Diameter across from Foot up to Head (local), stained green-grey up to the high-water line.
		const float HighWater = FGeo::WaterLevel + 110.f - Top;
		auto ConcreteColumn = [&](float X, float Y, float Diameter, float Foot, float Head)
		{
			const float Stain = FMath::Clamp(HighWater, Foot, Head);
			if (Stain > Foot)
			{
				Kit.Cylinder(EMapSurface::ConcreteTidal, Frame.World(FVector(X, Y, (Foot + Stain) * 0.5f)), Diameter, Stain - Foot, Frame.Rotation(), EMapCollision::Block,
					EMapCull::Building);
			}
			if (Head > Stain)
			{
				Kit.Cylinder(Structure, Frame.World(FVector(X, Y, (Stain + Head) * 0.5f)), Diameter, Head - Stain, Frame.Rotation(), EMapCollision::Block, EMapCull::Building);
			}
		};

		// A stair's railings, from its first step up past its head (Beyond along it) to meet the deck's railing on its kerb:
		// StairFrame's X runs up the stair from its foot, the railings HalfWidth either side of its middle.
		auto StairRailings = [&](const FMapFrame& StairFrame, float Run, float Rise, float HalfWidth, float Beyond)
		{
			// From the first step's top, as Stairs' own railings start (it splits Rise into steps of about 20 cm).
			const float FirstStep = Rise / FMath::Max(1, FMath::RoundToInt(Rise / 20.f));
			for (const float Side : { -1.f, 1.f })
			{
				Railing(Kit, StairFrame, FVector(0.f, Side * HalfWidth, FirstStep), FVector(Run + Beyond, Side * HalfWidth, Rise + Kerb), RailLook, ERailStyle::Concrete);
			}
		};

		// The land end. Where the land lies well below the deck (the showcase's flat ground), a stair up on to it as wide as
		// the deck; otherwise a concrete apron 9 m back into the bank, flush with the deck and sunk into the ground, and two
		// square end posts where the railings start.
		const float StartRise = Top - StartGround;
		float StairBack = 0.f;
		if (StartRise > 30.f)
		{
			StairBack = StairRun(StartRise);
			const FMapFrame Up = Frame.Child(FVector(-StairBack, 0.f, -StartRise), 0.f);
			Stairs(Kit, Up, FVector::ZeroVector, StartRise, Width, Deck);
			StairRailings(Up, StairBack, StartRise, RailY, 0.f);
		}
		else
		{
			constexpr float ApronLength = 900.f;
			constexpr float ApronWidth = Width + 120.f;
			float Bottom = -SlabDepth;
			for (const float X : { -ApronLength, -ApronLength * 0.5f, 0.f })
			{
				for (const float Y : { -ApronWidth * 0.5f, 0.f, ApronWidth * 0.5f })
				{
					Bottom = FMath::Min(Bottom, LocalGround(X, Y) - 40.f);
				}
			}
			Kit.Box(Frame, Deck, FVector(-ApronLength * 0.5f, 0.f, Bottom * 0.5f), FVector(ApronLength, ApronWidth, -Bottom), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
			for (const float Side : { -1.f, 1.f })
			{
				Kit.Box(Frame, Structure, FVector(EndPost * 0.5f, Side * RailY, (Kerb + 105.f) * 0.5f), FVector(EndPost, EndPost, Kerb + 105.f), FQuat::Identity, EMapCollision::Block,
					EMapCull::Prop);
			}
		}

		// The walkway: its deck, kerbs and the two girders under it span by span; at the end of every span but the last (the
		// platform carries that) a pier of two round columns under a cross-head, a dark joint across the deck over it. Where
		// the ground comes up near the cross-head the pier is a solid wall instead, and there is none where the deck rests
		// on the land.
		const float Length = static_cast<float>(Back * 100.0);
		const int32 Bays = FMath::Max(1, FMath::RoundToInt(Length / SpanLength));
		const float BayLength = Length / Bays;
		for (int32 Bay = 0; Bay < Bays; ++Bay)
		{
			const float Mid = (Bay + 0.5f) * BayLength;
			Kit.Box(Frame, Deck, FVector(Mid, 0.f, -SlabDepth * 0.5f), FVector(BayLength + 2.f, Width, SlabDepth), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
			for (const float Side : { -1.f, 1.f })
			{
				Kit.Box(Frame, Deck, FVector(Mid, Side * RailY, Kerb * 0.5f), FVector(BayLength + 2.f, KerbWidth, Kerb), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				Kit.Box(Frame, Structure, FVector(Mid, Side * (Width * 0.5f - 70.f), (GirderBottom - SlabDepth) * 0.5f), FVector(BayLength + 2.f, 50.f, -SlabDepth - GirderBottom),
					FQuat::Identity, EMapCollision::Block, EMapCull::Building);
			}
		}
		constexpr float ColumnY = Width * 0.5f - 110.f;
		int32 Piers = 0;
		for (int32 Pier = 0; Pier < Bays; ++Pier)
		{
			const float X = FMath::Clamp(Pier * BayLength, 45.f, Length - 45.f);
			const float Ground = FMath::Max(LocalGround(X, -ColumnY), LocalGround(X, ColumnY));
			if (Ground > -55.f)
			{
				continue;
			}
			if (Pier > 0)
			{
				Kit.Box(Frame, Structure, FVector(X, 0.f, 0.4f), FVector(8.f, Width - KerbWidth * 2.f, 1.2f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			}
			++Piers;
			if (Ground > HeadBottom - 80.f)
			{
				const float Foot = FMath::Min(LocalGround(X, -ColumnY), LocalGround(X, ColumnY)) - 60.f;
				Kit.Box(Frame, Structure, FVector(X, 0.f, (Foot - SlabDepth) * 0.5f), FVector(90.f, Width - 40.f, -SlabDepth - Foot), FQuat::Identity, EMapCollision::Block,
					EMapCull::Building);
				continue;
			}
			Kit.Box(Frame, Structure, FVector(X, 0.f, (HeadBottom + GirderBottom) * 0.5f), FVector(90.f, Width + 40.f, GirderBottom - HeadBottom), FQuat::Identity, EMapCollision::Block,
				EMapCull::Building);
			for (const float Side : { -1.f, 1.f })
			{
				// Set 1 m into the mud.
				ConcreteColumn(X, Side * ColumnY, 80.f, LocalGround(X, Side * ColumnY) - 100.f, HeadBottom);
			}
		}
		// The railings run on to the platform's back kerb, where they turn the corners. A lamp stands in their line every
		// third pier, and each length of railing runs from one to the next, its end panels butting the plinths' faces; at
		// the land end it starts at the stair's head post or at the end post.
		const float BackX = Length + KerbWidth * 0.5f;
		TArray<float> Lamps;
		for (int32 Pier = 2; Pier < Bays - 1; Pier += 3)
		{
			Lamps.Add(Pier * BayLength);
			for (const float Side : { -1.f, 1.f })
			{
				JettyLamp(Kit, Frame, FVector(Pier * BayLength, Side * RailY, Kerb), -Side);
			}
		}
		for (int32 Stretch = 0; Stretch <= Lamps.Num(); ++Stretch)
		{
			const float StretchFrom = Stretch > 0 ? Lamps[Stretch - 1] + LampClear : (StairBack > 0.f ? PostClear : EndPost + IronveilMapArt::RailPanelDepth * 0.5f);
			const float StretchTo = Stretch < Lamps.Num() ? Lamps[Stretch] - LampClear : BackX;
			for (const float Side : { -1.f, 1.f })
			{
				Railing(Kit, Frame, FVector(StretchFrom, Side * RailY, Kerb), FVector(StretchTo, Side * RailY, Kerb), RailLook, ERailStyle::Concrete);
			}
		}

		// The platform: a slab on three deep cross-beams, each on four round columns, with girders under its sides; kerbed
		// and railed round but where the walkway comes on to it and where its stair goes down; a lamp at each corner.
		const float PX0 = Length;
		const float PX1 = static_cast<float>(Front * 100.0);
		const float PYMin = PlatformShift - PlatformHalf;
		const float PYMax = PlatformShift + PlatformHalf;
		const float PMidX = (PX0 + PX1) * 0.5f;
		constexpr float PlatformSlab = 40.f;
		Kit.Box(Frame, Deck, FVector(PMidX, PlatformShift, -PlatformSlab * 0.5f), FVector(PX1 - PX0, PYMax - PYMin, PlatformSlab), FQuat::Identity, EMapCollision::Block,
			EMapCull::Building);
		for (int32 Row = 0; Row < 3; ++Row)
		{
			const float X = PX0 + 140.f + Row * (PX1 - PX0 - 280.f) * 0.5f;
			Kit.Box(Frame, Structure, FVector(X, PlatformShift, (HeadBottom - PlatformSlab) * 0.5f), FVector(100.f, PYMax - PYMin - 40.f, -PlatformSlab - HeadBottom), FQuat::Identity,
				EMapCollision::Block, EMapCull::Building);
			for (int32 Column = 0; Column < 4; ++Column)
			{
				const float Y = PYMin + 220.f + Column * (PYMax - PYMin - 440.f) / 3.f;
				const float Foot = LocalGround(X, Y) - 100.f;
				if (Foot < HeadBottom - 20.f)
				{
					ConcreteColumn(X, Y, 90.f, Foot, HeadBottom);
				}
			}
		}
		// Dark joints over the beams and the column lines, so the slab reads as cast in bays rather than one sheet.
		for (int32 Row = 0; Row < 3; ++Row)
		{
			const float X = PX0 + 140.f + Row * (PX1 - PX0 - 280.f) * 0.5f;
			Kit.Box(Frame, Structure, FVector(X, PlatformShift, 0.4f), FVector(8.f, PYMax - PYMin - KerbWidth * 2.f, 1.2f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		}
		for (int32 Column = 0; Column < 4; ++Column)
		{
			const float Y = PYMin + 220.f + Column * (PYMax - PYMin - 440.f) / 3.f;
			Kit.Box(Frame, Structure, FVector(PMidX, Y, 0.4f), FVector(PX1 - PX0 - KerbWidth * 2.f, 8.f, 1.2f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		}
		for (const float Y : { PYMin + 40.f, PYMax - 40.f })
		{
			Kit.Box(Frame, Structure, FVector(PMidX, Y, (GirderBottom - PlatformSlab) * 0.5f), FVector(PX1 - PX0, 60.f, -PlatformSlab - GirderBottom), FQuat::Identity,
				EMapCollision::Block, EMapCull::Building);
		}
		// The kerb round its edge, open to the walkway (between the walkway's kerbs) and to the stair (between the posts
		// its railings end on); the railings on it, their lines through the kerb's middle, each stopping short of the
		// corner lamps and of the stair's head posts so its end panels butt their faces.
		const float StairY = PYMin + 500.f;
		const float StairRailY = StairWidth * 0.5f - KerbWidth * 0.5f;
		const float FrontX = PX1 - KerbWidth * 0.5f;
		const float SideY[] = { PYMin + KerbWidth * 0.5f, PYMax - KerbWidth * 0.5f };
		auto KerbOver = [&](float X0, float Y0, float X1, float Y1)
		{
			Kit.Box(Frame, Deck, FVector((X0 + X1) * 0.5f, (Y0 + Y1) * 0.5f, Kerb * 0.5f), FVector(X1 - X0, Y1 - Y0, Kerb), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		};
		KerbOver(PX0, PYMin, PX1, PYMin + KerbWidth);
		KerbOver(PX0, PYMax - KerbWidth, PX1, PYMax);
		KerbOver(PX0, PYMin + KerbWidth, PX0 + KerbWidth, -Width * 0.5f + KerbWidth);
		KerbOver(PX0, Width * 0.5f - KerbWidth, PX0 + KerbWidth, PYMax - KerbWidth);
		KerbOver(PX1 - KerbWidth, PYMin + KerbWidth, PX1, StairY - StairRailY + KerbWidth * 0.5f);
		KerbOver(PX1 - KerbWidth, StairY + StairRailY - KerbWidth * 0.5f, PX1, PYMax - KerbWidth);
		Railing(Kit, Frame, FVector(BackX, SideY[0] + LampClear, Kerb), FVector(BackX, -RailY, Kerb), RailLook, ERailStyle::Concrete);
		Railing(Kit, Frame, FVector(BackX, RailY, Kerb), FVector(BackX, SideY[1] - LampClear, Kerb), RailLook, ERailStyle::Concrete);
		Railing(Kit, Frame, FVector(FrontX, SideY[0] + LampClear, Kerb), FVector(FrontX, StairY - StairRailY - PostClear, Kerb), RailLook, ERailStyle::Concrete);
		Railing(Kit, Frame, FVector(FrontX, StairY + StairRailY + PostClear, Kerb), FVector(FrontX, SideY[1] - LampClear, Kerb), RailLook, ERailStyle::Concrete);
		for (const float Y : SideY)
		{
			Railing(Kit, Frame, FVector(BackX + LampClear, Y, Kerb), FVector(FrontX - LampClear, Y, Kerb), RailLook, ERailStyle::Concrete);
			for (const float X : { BackX, FrontX })
			{
				JettyLamp(Kit, Frame, FVector(X, Y, Kerb), Y < PlatformShift ? 1.f : -1.f);
			}
		}

		// A tea kiosk against the platform's far side, its serving hatch to the middle: a closed white box on a dark green
		// dado under a concrete slab with a dark green fascia all round, the hatch a shallow recess over a wooden counter,
		// tins on the shelves at its back; a locked door at one end and a shuttered window at the other. No way in (it is
		// cover on the open slab, too small to be a room); its loot lies in front of the counter.
		{
			const FMapFrame Kiosk = Frame.Child(FVector(PX0 + 520.f, PYMax - 200.f, 0.f), 0.f);
			constexpr float HalfX = 150.f;
			constexpr float HalfY = 110.f;
			constexpr float KioskHeight = 240.f;
			constexpr float Recess = 40.f;
			constexpr float HatchHalf = 116.f;
			constexpr float CounterTop = 100.f;
			constexpr float HatchTop = 200.f;
			constexpr EMapSurface Paint = EMapSurface::PaintGreen;
			const float FrontY = -HalfY + Recess * 0.5f;
			auto KioskWall = [&](const FVector& Center, const FVector& Size)
			{
				Kit.Box(Kiosk, EMapSurface::PlasterWhite, Center, Size, FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			};
			// The box behind the hatch, then its front round the hatch: under it (the counter's front), over it and beside it.
			KioskWall(FVector(0.f, Recess * 0.5f, KioskHeight * 0.5f), FVector(HalfX * 2.f, HalfY * 2.f - Recess, KioskHeight));
			KioskWall(FVector(0.f, FrontY, CounterTop * 0.5f), FVector(HalfX * 2.f, Recess, CounterTop));
			KioskWall(FVector(0.f, FrontY, (HatchTop + KioskHeight) * 0.5f), FVector(HalfX * 2.f, Recess, KioskHeight - HatchTop));
			for (const float Side : { -1.f, 1.f })
			{
				KioskWall(FVector(Side * (HalfX + HatchHalf) * 0.5f, FrontY, (CounterTop + HatchTop) * 0.5f), FVector(HalfX - HatchHalf, Recess, HatchTop - CounterTop));
			}
			Kit.Box(Kiosk, EMapSurface::Wood, FVector(0.f, -HalfY - 2.f, CounterTop + 3.f), FVector(HatchHalf * 2.f + 20.f, 34.f, 6.f), FQuat::Identity, EMapCollision::Block,
				EMapCull::Prop);
			// Two shelves across the back of the hatch, each with a row of tins under metal lids.
			const EMapSurface Tins[] = { EMapSurface::RustDark, EMapSurface::TinGrey, EMapSurface::PaintWhite, EMapSurface::PaintGreen };
			constexpr float TinDiameter = 22.f;
			constexpr float TinHeight = 24.f;
			const float ShelfY = -HalfY + Recess - 10.f;
			for (const float Shelf : { 135.f, 172.f })
			{
				Kit.Box(Kiosk, EMapSurface::Wood, FVector(0.f, ShelfY, Shelf), FVector(HatchHalf * 2.f - 10.f, 20.f, 4.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
				for (int32 Tin = 0; Tin < 4; ++Tin)
				{
					const FVector Foot(-80.f + Tin * 52.f, ShelfY, Shelf + 2.f);
					Kit.Cylinder(Tins[(Tin + (Shelf > 150.f ? 2 : 0)) % 4], Kiosk.World(Foot + FVector(0.f, 0.f, TinHeight * 0.5f)), TinDiameter, TinHeight, Kiosk.Rotation(),
						EMapCollision::None, EMapCull::Small);
					Kit.Cylinder(EMapSurface::Metal, Kiosk.World(Foot + FVector(0.f, 0.f, TinHeight + 1.5f)), TinDiameter + 1.f, 3.f, Kiosk.Rotation(), EMapCollision::None,
						EMapCull::Small);
				}
			}
			// The slab over it, a fascia round the slab's edge and a dado round the box's foot.
			constexpr float SlabHalfX = HalfX + 25.f;
			constexpr float SlabY0 = -HalfY - 25.f;
			constexpr float SlabY1 = HalfY + 15.f;
			Kit.Box(Kiosk, EMapSurface::ConcreteDark, FVector(0.f, (SlabY0 + SlabY1) * 0.5f, KioskHeight + 6.f), FVector(SlabHalfX * 2.f, SlabY1 - SlabY0, 12.f), FQuat::Identity,
				EMapCollision::Block, EMapCull::Prop);
			for (const float Y : { SlabY0 - 3.f, SlabY1 + 3.f })
			{
				Kit.Box(Kiosk, Paint, FVector(0.f, Y, KioskHeight + 2.f), FVector(SlabHalfX * 2.f, 6.f, 24.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
			for (const float Side : { -1.f, 1.f })
			{
				Kit.Box(Kiosk, Paint, FVector(Side * (SlabHalfX + 3.f), (SlabY0 + SlabY1) * 0.5f, KioskHeight + 2.f), FVector(6.f, SlabY1 - SlabY0 + 12.f, 24.f), FQuat::Identity,
					EMapCollision::None, EMapCull::Prop);
			}
			constexpr float Dado = 25.f;
			for (const float Side : { -1.f, 1.f })
			{
				Kit.Box(Kiosk, Paint, FVector(0.f, Side * (HalfY + 1.f), Dado * 0.5f), FVector(HalfX * 2.f + 4.f, 2.f, Dado), FQuat::Identity, EMapCollision::None, EMapCull::Small);
				Kit.Box(Kiosk, Paint, FVector(Side * (HalfX + 1.f), 0.f, Dado * 0.5f), FVector(2.f, HalfY * 2.f, Dado), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			}
			// The door at its landward end, a padlocked plank door; a shuttered window at the other end over a sill.
			Kit.Box(Kiosk, EMapSurface::WoodDark, FVector(-HalfX - 1.5f, 20.f, 100.f), FVector(3.f, 90.f, 200.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			Kit.Box(Kiosk, EMapSurface::Metal, FVector(-HalfX - 4.f, 55.f, 100.f), FVector(3.f, 5.f, 14.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			Kit.Box(Kiosk, EMapSurface::TinGrey, FVector(HalfX + 1.5f, 0.f, 150.f), FVector(3.f, 100.f, 70.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			Kit.Box(Kiosk, EMapSurface::Trim, FVector(HalfX + 4.f, 0.f, 112.5f), FVector(8.f, 110.f, 5.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			Kit.Loot(Kiosk.World(FVector(0.f, -HalfY - 70.f, 0.f)), ELootTier::Medium, Random, ELootTheme::Commercial);
		}
		// Cargo landed from the boats or waiting for them, near the stair's head: two plank crates, battened at the corners
		// and banded, and a pile of sacks three, two and one high; cover on the open slab.
		{
			const FMapFrame Cargo = Frame.Child(FVector(PX1 - 300.f, StairY + 450.f, 0.f), 12.f);
			auto Crate = [&](const FVector& Foot, const FVector& Size, float CrateYaw)
			{
				const FMapFrame Box = Cargo.Child(Foot, CrateYaw);
				Kit.Box(Box, EMapSurface::Wood, FVector(0.f, 0.f, Size.Z * 0.5f), Size, FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				for (const float SideX : { -1.f, 1.f })
				{
					for (const float SideY : { -1.f, 1.f })
					{
						Kit.Box(Box, EMapSurface::WoodDark, FVector(SideX * (Size.X * 0.5f - 3.f), SideY * (Size.Y * 0.5f - 3.f), Size.Z * 0.5f), FVector(8.f, 8.f, Size.Z + 1.f),
							FQuat::Identity, EMapCollision::None, EMapCull::Small);
					}
				}
				for (const double Z : { 14.0, Size.Z - 14.0 })
				{
					Kit.Box(Box, EMapSurface::WoodDark, FVector(0.f, 0.f, Z), FVector(Size.X + 2.f, Size.Y + 2.f, 8.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
				}
			};
			Crate(FVector::ZeroVector, FVector(110.f, 110.f, 100.f), 0.f);
			Crate(FVector(5.f, 115.f, 0.f), FVector(100.f, 100.f, 90.f), 11.f);
			const FVector SackSize(95.f, 58.f, 32.f);
			for (int32 Layer = 0; Layer < 3; ++Layer)
			{
				for (int32 Place = 0; Place < 3 - Layer; ++Place)
				{
					const float Y = 50.f + (Place - (2 - Layer) * 0.5f) * 58.f;
					const float Shift = Random.FRandRange(-6.f, 6.f);
					Sack(Kit, Cargo, FVector(-130.f + Shift, Y, 16.f + Layer * 26.f), SackSize, Random.FRandRange(-8.f, 8.f));
				}
			}
			Kit.Loot(Cargo.World(FVector(-60.f, -110.f, 0.f)), ELootTier::Medium, Random);
		}
		// Benches of bare concrete along the front railing, looking out over the water: a slab seat on two legs.
		for (const float Y : { 0.f, 900.f })
		{
			const FMapFrame Bench = Frame.Child(FVector(PX1 - 60.f, Y, 0.f), 0.f);
			Kit.Box(Bench, EMapSurface::Paving, FVector(0.f, 0.f, 41.f), FVector(42.f, 190.f, 8.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			for (const float Leg : { -70.f, 70.f })
			{
				Kit.Box(Bench, EMapSurface::Paving, FVector(0.f, Leg, 18.5f), FVector(34.f, 14.f, 37.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
		}

		// The stair down the platform's seaward side to a landing in the water and a step below that into the shallows,
		// their concrete stained green-grey by the tide.
		const FVector2D FootDesign = At((PX1 + 450.f) / 100.0, StairY / 100.0);
		const float LandingZ = FMath::Max(FGeo::WaterLevel, Kit.Geography.HeightAt(FootDesign)) + 35.f - Top;
		const float Rise = -LandingZ;
		const float Run = StairRun(Rise);
		const FMapFrame Down = Frame.Child(FVector(PX1 + Run, StairY, LandingZ), 180.f);
		Stairs(Kit, Down, FVector::ZeroVector, Rise, StairWidth, Deck);
		StairRailings(Down, Run, Rise, StairRailY, KerbWidth * 0.5f);
		constexpr float LandingHalf = 150.f;
		Kit.Box(Down, EMapSurface::ConcreteTidal, FVector(Run * 0.5f, 0.f, -60.f), FVector(Run, StairWidth, 120.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Down, EMapSurface::ConcreteTidal, FVector(-120.f, 0.f, -70.f), FVector(240.f, LandingHalf * 2.f, 140.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Down, EMapSurface::ConcreteTidal, FVector(-270.f, 0.f, -87.5f), FVector(60.f, LandingHalf * 2.f, 105.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		// The boats moored alongside the landing, bows in, each tied by a line from its bow cleat to a bollard on the
		// landing's edge: the passenger speedboat to one side and the engine boat to the other, their bows splayed a little
		// off the landing. Each lies afloat at its draught, or on the ground where there is no water.
		struct FMooring
		{
			EMapMesh Kind;
			float Side;
			float Yaw;
		};
		const FMooring Moorings[] = { { EMapMesh::Speedboat, 1.f, 3.f }, { EMapMesh::EngineBoat, -1.f, -4.f } };
		// The landing and the step below it reach this far out from the stair's foot; a boat lies this far clear of them.
		constexpr float LandingReach = 300.f;
		constexpr float Clearance = 18.f;
		for (const FMooring& Mooring : Moorings)
		{
			const IronveilMapArt::FBoatHull& Hull = IronveilMapArt::BoatHull(Mooring.Kind);
			// Its bow cleat abreast of the bollard, its side clear of the landing where the boat is widest beside it.
			const float CX = -60.f - Hull.X(SmallBoatBowCleatAt);
			const float NearU = FMath::Clamp((-LandingReach - CX) / Hull.Length + 0.5f, 0.f, 1.f);
			const float CY = Mooring.Side * (LandingHalf + Clearance + Hull.HalfBeam(NearU));
			const FVector World = Down.World(FVector(CX, CY, 0.f));
			const FVector2D Design = FGeo::FromWorld2D(FVector2D(World));
			const float BoatYaw = Yaw + 180.f + Mooring.Yaw;
			const float Keel = SmallBoatKeel(Mooring.Kind, Kit.Geography.HeightAt(Design));
			const FMapFrame Boat = SmallBoat(Kit, Mooring.Kind, FVector(World.X, World.Y, Keel), BoatYaw, 0.f);
			const FVector Bollard = Down.World(FVector(-45.f, Mooring.Side * (LandingHalf - 25.f), 0.f));
			Kit.Cylinder(EMapSurface::PaintBlack, Bollard + FVector(0.0, 0.0, 19.0), 22.f, 38.f, FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			Kit.Cylinder(EMapSurface::PaintBlack, Bollard + FVector(0.0, 0.0, 41.0), 30.f, 6.f, FQuat::Identity, EMapCollision::Block, EMapCull::Small);
			MooringLine(Kit, SmallBoatBowCleat(Boat, Mooring.Kind), Bollard + FVector(0.0, 0.0, 32.0));
			Kit.Marks.AddRect(Design, FVector2D(Hull.Length / 200.0, Hull.Beam / 200.0), 90.f - BoatYaw, FLinearColor(0.45f, 0.34f, 0.24f));
			Kit.Reserve(Design, FVector2D(Hull.Length / 200.0 + 0.1, Hull.Beam / 200.0 + 0.05), BoatYaw, 0.5);
		}

		// Loot on the walkway's deck (two spots), the rest on the platform with the kiosk and the cargo.
		for (const float Share : { 0.35f, 0.7f })
		{
			Kit.Loot(Frame.World(FVector(Length * Share, 0.f, 0.f)), ELootTier::Basic, Random);
		}
		Kit.Footprint(At(Back * 0.5, 0.0), FVector2D(Back * 0.5, Width / 200.0), Yaw, JettyMark);
		Kit.Footprint(At((Back + Front) * 0.5, PlatformShift / 100.0), FVector2D(PlatformDepth * 0.5, PlatformHalf / 100.0), Yaw, JettyMark);
		Kit.Reserve(At(Front + (Run + 300.f) / 200.0, StairY / 100.0), FVector2D((Run + 300.f) / 200.0, 1.6), Yaw, 0.5);
		// The mangroves keep back 12 m either side of the walkway past its first few metres (the bank's cover stays), so
		// the jetty stands clear in open mud as the real one does.
		if (Back > 8.0)
		{
			Kit.Reserve(At((Back + 4.0) * 0.5, 0.0), FVector2D((Back - 4.0) * 0.5, 12.0), Yaw, 0.0);
		}
		TArray<FVector> Way;
		// From the ground 2 m back from the stair's foot or the apron's back edge.
		Way.Add(Kit.Geography.GroundAt(At(-((StairBack > 0.f ? StairBack : 900.f) / 100.0 + 2.0), 0.0)));
		for (float X = 1500.f; X < Length; X += 2000.f)
		{
			Way.Add(Frame.World(FVector(X, 0.f, 0.f)));
		}
		Way.Add(Frame.World(FVector(PX0 + 300.f, 0.f, 0.f)));
		Way.Add(Frame.World(FVector(PX1 - 150.f, StairY, 0.f)));
		Way.Add(Down.World(FVector(-80.f, 0.f, 0.f)));
		Kit.Route(TEXT("Mangrove jetty: from the land out to its platform and down to the landing"), MoveTemp(Way));
		UE_LOG(LogIronveilContent, Display, TEXT("Mangrove jetty: a %.0f m walkway on %d piers, a %.0f by %.0f m platform, its deck %.1f m over the lowest mud or water."), Back, Piers,
			PlatformDepth, PlatformHalf / 50.f, (Top - Lowest) / 100.f);
	}

	void BuildSundarbans(FIronveilMapKit& Kit)
	{
		// The forest office on the land behind the mangroves, its door on to the forecourt the jetty starts from; the one
		// jetty out through the forest and across the mudflat to its platform over the water.
		FBuildingSpec Office;
		Office.Center = FVector2D(384.0, 595.0);
		Office.Label = TEXT("Forest office");
		Office.Yaw = FaceEast;
		Office.Width = 1200.f;
		Office.Depth = 800.f;
		Office.Wall = EMapSurface::PlasterCream;
		Office.Trim = EMapSurface::WoodDark;
		Office.Roof = EMapSurface::TinGreen;
		Office.RoofKind = FBuildingSpec::ERoof::Gable;
		Office.Loot = ELootTier::Basic;
		Office.LootSpotsPerFloor = 2;
		Office.Seed = 3600;
		Office.DoorAt = 0.5f;
		Office.FrontageLook = EMapSurface::BrickRed;
		Office.MapColor = RoofColor(Office.Roof);
		Building(Kit, Office);
		MangroveJetty(Kit, FVector2D(400.0, 586.0), FVector2D(0.0, -1.0), 240.0, 1401);
	}

	void BuildTeaGardens(FIronveilMapKit& Kit)
	{
		FRandomStream Random(1501);
		FBuildingSpec Factory;
		Factory.Center = FVector2D(1420.0, 1672.0);
		Factory.Label = TEXT("Tea Factory");
		Factory.Yaw = FaceSouth;
		Factory.Width = 2200.f;
		Factory.Depth = 1300.f;
		Factory.Floors = 2;
		Factory.FloorHeight = 400.f;
		Factory.Wall = EMapSurface::BrickRed;
		Factory.Trim = EMapSurface::PlasterWhite;
		Factory.Roof = EMapSurface::TinRed;
		Factory.RoofKind = FBuildingSpec::ERoof::Gable;
		Factory.Loot = ELootTier::Medium;
		Factory.LootTheme = ELootTheme::Industrial;
		Factory.LootSpotsPerFloor = 3;
		Factory.bWorkTables = true;
		Factory.Seed = 3700;
		Factory.MapColor = RoofColor(Factory.Roof);
		Building(Kit, Factory);

		// The planter's manor on its hill: the largest house on the map and the only one of its design.
		IronveilMapHouses::Build(Kit, EHouseDesign::Manor, FVector2D(1452.0, 1745.0), FaceSouth, ELootTier::Best, 3701);

		// The workers' home west of the factory, on the tea slope's bench with it.
		struct FWorkersHome { FVector2D Center; float Width; EMapSurface Wall; EMapSurface Roof; };
		const FWorkersHome WorkersHomes[] = {
			{ { 1392.0, 1712.0 }, 1000.f, EMapSurface::PlasterOchre, EMapSurface::TinBlue },
		};
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(WorkersHomes); ++Index)
		{
			const FVector2D P = WorkersHomes[Index].Center;
			if (!CanBuild(Kit, P, FaceSouth, WorkersHomes[Index].Width / 200.0 + 0.5, 3.0, 2.0))
			{
				continue;
			}
			FBuildingSpec Spec;
			Spec.Center = P;
			Spec.Yaw = FaceSouth;
			Spec.Width = WorkersHomes[Index].Width;
			Spec.Depth = 550.f;
			Spec.FloorHeight = 300.f;
			Spec.Wall = WorkersHomes[Index].Wall;
			Spec.Trim = EMapSurface::WoodDark;
			Spec.Roof = WorkersHomes[Index].Roof;
			Spec.RoofKind = FBuildingSpec::ERoof::Shed;
			Spec.Loot = ELootTier::Basic;
			Spec.Seed = 3710 + Index;
			Spec.MapColor = RoofColor(Spec.Roof);
			Building(Kit, Spec);
		}

		// The estate was abandoned years ago: its old shade trees stand over the slopes round the factory and the manor's
		// hill, well apart.
		int32 ShadeTrees = 0;
		for (double Y = 1600.0; Y < 1800.0; Y += 28.0)
		{
			for (double X = 1365.0; X < 1545.0; X += 28.0)
			{
				const FVector2D P(X + Random.FRandRange(-8.0, 8.0), Y + Random.FRandRange(-8.0, 8.0));
				const EMapMesh Kind = Random.FRand() < 0.5f ? EMapMesh::TreeRain : EMapMesh::TreeRain2;
				if (Random.FRand() < 0.12f && Kit.IsFree(P, 2.0) && Kit.Geography.RoadDistance(P) > 4.0 && !Kit.Geography.IsWater(P, 60.f)
					&& Kit.ClearOfStructures(P, IronveilMapFoliage::CrownRadius(Kind) * 0.8))
				{
					Kit.Mesh(Kind, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(P, -10.f),
						FVector(Random.FRandRange(0.95f, 1.12f))), EMapCollision::Block, EMapCull::Tree);
					Kit.Marks.AddDot(P, 6.f, TreeMark);
					Kit.Reserve(P, FVector2D(1.0), 0.f, 0.0);
					++ShadeTrees;
				}
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Tea gardens: the factory, the manor, the workers' home and %d shade trees."), ShadeTrees);
	}

	void BuildOldTown(FIronveilMapKit& Kit)
	{
		FRandomStream Random(1601);
		// The covered bazaar first: a 60 x 36 m roof on columns over rows of stalls, filling its block between the cross
		// street to the south and the north street, clear of both.
		const FVector2D Bazaar(1255.0, 1298.5);
		{
			const float W = 6000.f;
			const float D = 3600.f;
			// Its floor laid on the slope from the ground at the cross street to the ground at the north street, so it
			// stands a kerb's height over both instead of a step over the lower one. The town's ground rises north (1.1 cm
			// a metre, as the square's cobbles do), and each street levels the ground beside it to its own surface, a
			// little under that slope, so the slope between the two is measured rather than assumed. Local +Y is north.
			const FVector2D World = FGeo::ToWorld2D(Bazaar);
			const FMapFrame Flat(FVector(World, 0.f), FaceSouth);
			auto GroundBelow = [&](const FVector& Local) { return Kit.Geography.HeightAt(FGeo::FromWorld2D(FVector2D(Flat.World(Local)))); };
			const float StreetSide = D * 0.5f + 60.f;
			const float Rise = (GroundBelow(FVector(0.f, StreetSide, 0.f)) - GroundBelow(FVector(0.f, -StreetSide, 0.f))) / (2.f * StreetSide);
			// The highest and lowest ground under it, measured from that slope through its middle, about every 10 m. Its
			// floor clears the highest by 10 cm: the ground between is the town's even slope, lower only by the streets.
			float Floor = -1.0e9f;
			float Lowest = 1.0e9f;
			for (int32 Column = 0; Column <= 6; ++Column)
			{
				for (int32 Row = 0; Row <= 4; ++Row)
				{
					const FVector Local(W * (Column / 6.f - 0.5f), D * (Row / 4.f - 0.5f), 0.f);
					const float AboveSlope = GroundBelow(Local) - Rise * Local.Y;
					Floor = FMath::Max(Floor, AboveSlope);
					Lowest = FMath::Min(Lowest, AboveSlope);
				}
			}
			Floor += 10.f;
			const FMapFrame Frame(FTransform(FQuat(FRotator(0.f, FaceSouth, 0.f)) * FQuat(FVector::ForwardVector, FMath::Atan(Rise)), FVector(World, Floor)));
			Kit.Footprint(Bazaar, FVector2D(W, D) / 200.0, FaceSouth, FLinearColor(0.66f, 0.6f, 0.52f));
			Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(0.f, 0.f, -(Floor - Lowest + 50.f) * 0.5f), FVector(W + 20.f, D + 20.f, Floor - Lowest + 50.f));
			// How high its floor stands over the street-side ground along its south and north edges, at its corners and middle.
			float StepSouth = 0.f;
			float StepNorth = 0.f;
			for (const float Along : { -0.5f, 0.f, 0.5f })
			{
				for (const float Side : { -1.f, 1.f })
				{
					const FVector Edge(Along * W, Side * (D * 0.5f + 10.f), 0.f);
					float& Step = Side < 0.f ? StepSouth : StepNorth;
					Step = FMath::Max(Step, Frame.World(Edge).Z - GroundBelow(Edge + FVector(0.f, Side * 50.f, 0.f)));
				}
			}
			UE_LOG(LogIronveilContent, Display, TEXT("Old Town's bazaar: its floor stands at most %.0f cm over the ground at the cross street, %.0f cm at the north street."),
				StepSouth, StepNorth);
			// Columns about 10 m apart: enough to carry the roof without a forest of them.
			TArray<FBox2D> Taken;
			for (int32 ColumnX = 0; ColumnX <= 6; ++ColumnX)
			{
				for (int32 ColumnY = 0; ColumnY <= 4; ++ColumnY)
				{
					const float X = -W * 0.5f + 100.f + (W - 200.f) * ColumnX / 6.f;
					const float Y = -D * 0.5f + 100.f + (D - 200.f) * ColumnY / 4.f;
					Kit.Box(Frame, EMapSurface::Concrete, FVector(X, Y, 350.f), FVector(50.f, 50.f, 700.f));
					Taken.Add(FBox2D(FVector2D(X - 25.f, Y - 25.f), FVector2D(X + 25.f, Y + 25.f)));
				}
			}
			// A stair up to the roof between two rows of columns, railed both sides; the roof is open over its upper
			// part (where a head would meet the slab), with a railing round the opening and the top left clear.
			constexpr float Roof = 740.f;
			const float StairY = D * 0.5f - 100.f - (D - 200.f) / 8.f;
			constexpr float StairX = 1600.f;
			constexpr float StairWide = 180.f;
			const float Run = StairRun(Roof);
			Stairs(Kit, Frame.Child(FVector(StairX, StairY, 0.f), 0.f), FVector::ZeroVector, Roof, StairWide, EMapSurface::Concrete, 20.f, 28.f, EStairRail::Both, EMapSurface::Metal);
			const float OpenFrom = StairX + 20.f * 28.f;
			const FBox2D Opening(FVector2D(OpenFrom, StairY - StairWide * 0.5f), FVector2D(StairX + Run, StairY + StairWide * 0.5f));
			Slab(Kit, Frame, EMapSurface::Concrete, FVector2D(-W * 0.5f, -D * 0.5f), FVector2D(W * 0.5f, D * 0.5f), Roof, Opening, 40.f);
			for (const float Side : { -1.f, 1.f })
			{
				Railing(Kit, Frame, FVector(OpenFrom, StairY + Side * (StairWide * 0.5f + 3.f), Roof), FVector(StairX + Run, StairY + Side * (StairWide * 0.5f + 3.f), Roof), EMapSurface::Metal);
			}
			Railing(Kit, Frame, FVector(OpenFrom - 3.f, StairY - StairWide * 0.5f, Roof), FVector(OpenFrom - 3.f, StairY + StairWide * 0.5f, Roof), EMapSurface::Metal);
			Taken.Add(FBox2D(FVector2D(StairX - 120.f, StairY - StairWide), FVector2D(StairX + Run, StairY + StairWide)));
			Kit.Route(TEXT("Bazaar: up the stair to the roof"), { Frame.World(FVector(StairX - 150.f, StairY, 0.f)), Frame.World(FVector(StairX - 50.f, StairY, 0.f)),
				Frame.World(FVector(StairX + Run + 60.f, StairY, Roof)), Frame.World(FVector(StairX + Run + 60.f, 0.f, Roof)) });
			Kit.Box(Frame, EMapSurface::PlasterOchre, FVector(0.f, -D * 0.5f, 770.f), FVector(W, 30.f, 60.f));
			Kit.Box(Frame, EMapSurface::PlasterOchre, FVector(0.f, D * 0.5f, 770.f), FVector(W, 30.f, 60.f));
			Kit.Box(Frame, EMapSurface::PlasterOchre, FVector(-W * 0.5f, 0.f, 770.f), FVector(30.f, D, 60.f));
			Kit.Box(Frame, EMapSurface::PlasterOchre, FVector(W * 0.5f, 0.f, 770.f), FVector(30.f, D, 60.f));
			const EMapSurface Canvas[] = { EMapSurface::CanvasRed, EMapSurface::CanvasBlue, EMapSurface::CanvasYellow };
			// A gangway from street to street down the bay east of the middle columns, where no stall stands.
			const float GangwayX = -(W - 200.f) / 12.f;
			constexpr float GangwayHalf = 100.f;
			// Stalls left behind, some gone: each its own length, height and awning.
			for (float Y = -D * 0.25f; Y < D * 0.3f; Y += D * 0.5f)
			{
				for (float X = -W * 0.5f + 700.f; X < W * 0.5f - 600.f; X += 800.f)
				{
					if (Random.FRand() < 0.4f)
					{
						continue;
					}
					const float Length = Random.FRandRange(260.f, 460.f);
					const float Height = Random.FRandRange(80.f, 110.f);
					const float Shift = Random.FRandRange(-150.f, 150.f);
					if (FMath::Abs(X + Shift - GangwayX) < Length * 0.5f + GangwayHalf)
					{
						continue;
					}
					Kit.Box(Frame, Random.FRand() < 0.5f ? EMapSurface::Wood : EMapSurface::WoodDark, FVector(X + Shift, Y, Height * 0.5f), FVector(Length, 140.f, Height), FQuat::Identity,
						EMapCollision::Block, EMapCull::Prop);
					Taken.Add(FBox2D(FVector2D(X + Shift - Length * 0.5f, Y - 70.f), FVector2D(X + Shift + Length * 0.5f, Y + 70.f)));
					if (Random.FRand() < 0.7f)
					{
						Kit.Box(Frame, Canvas[Random.RandRange(0, 2)], FVector(X + Shift, Y + 30.f, Random.FRandRange(230.f, 270.f)), FVector(Length + 20.f, 220.f, 6.f),
							FQuat(FVector::ForwardVector, Random.FRandRange(0.08f, 0.2f)), EMapCollision::None, EMapCull::Prop);
					}
				}
			}
			// Loot in the aisles, never inside a stall, a column or on the stair.
			for (int32 Spot = 0; Spot < 6; ++Spot)
			{
				for (int32 Attempt = 0; Attempt < 10; ++Attempt)
				{
					const FVector2D Where(Random.FRandRange(-W * 0.45f, W * 0.45f), Random.FRandRange(-D * 0.45f, D * 0.45f));
					const FBox2D Box(Where - FVector2D(60.f), Where + FVector2D(60.f));
					if (!Taken.ContainsByPredicate([&](const FBox2D& Piece) { return Piece.Intersect(Box); }))
					{
						Kit.Loot(Frame.World(FVector(Where, 0.f)), ELootTier::Medium, Random);
						break;
					}
				}
			}
			// The walk through it: off the cross street, up the gangway and out onto the north street.
			const double GangwayDesignX = Bazaar.X - GangwayX / 100.0;
			Kit.Route(TEXT("Bazaar: through the hall from the cross street to the north street"), { Kit.Geography.GroundAt(FVector2D(GangwayDesignX, Bazaar.Y - D / 200.0 - 3.5)),
				Frame.World(FVector(GangwayX, -D * 0.5f + 150.f, 0.f)), Frame.World(FVector(GangwayX, D * 0.5f - 150.f, 0.f)),
				Kit.Geography.GroundAt(FVector2D(GangwayDesignX, Bazaar.Y + D / 200.0 + 4.0)) });
		}

		// A compact old town on a grid of streets inside a ring street (paved roads, FIronveilMapGeography): the cobbled
		// square in the middle, the flats west of it, the covered bazaar to the north-east and one house of each town
		// design round the square; gardens and open lots between, where the town meets the country.
		const FVector2D Square(TownX0 + TownBlockW * 1.5, TownY0 + TownBlockD * 1.5);
		Kit.Reserve(Square, FVector2D(TownBlockW * 0.5 - 2.0, TownBlockD * 0.5 - 2.0), 0.f, 0.0);
		// Laid on the town's ground, which rises gently north (its levelled ground's tilt, 1.1 cm a metre).
		Kit.Box(EMapSurface::Cobble, Kit.Geography.GroundAt(Square, 2.f - 10.f), FVector(TownBlockD * 100.f - 480.f, TownBlockW * 100.f - 480.f, 20.f),
			FQuat(FRotator(FMath::RadiansToDegrees(FMath::Atan(0.011f)), 0.f, 0.f)));
		Kit.Marks.AddRect(Square, FVector2D(TownBlockW * 0.5 - 3.0, TownBlockD * 0.5 - 3.0), 0.f, FLinearColor(0.7f, 0.66f, 0.6f));

		// A block of flats fills the block west of the square, its front to the square's street: two floors, a flat
		// either side of the stair on each, balconies staggered along the front, a roof terrace.
		FBuildingSpec Flats;
		Flats.Label = TEXT("Old Town flats");
		Flats.Center = FVector2D(TownX0 + TownBlockW * 0.5 + 2.0, TownY0 + TownBlockD * 1.5);
		Flats.Yaw = FaceEast;
		Flats.Width = 2000.f;
		Flats.Depth = 1200.f;
		Flats.Floors = 2;
		Flats.FloorHeight = 310.f;
		Flats.Wall = EMapSurface::PlasterOchre;
		Flats.Trim = EMapSurface::PlasterCream;
		Flats.RoofKind = FBuildingSpec::ERoof::Flat;
		Flats.bRoofAccess = true;
		Flats.bBalconies = true;
		Flats.bShutters = true;
		Flats.ShutterLook = EMapSurface::PaintBlue;
		Flats.DoorAt = 0.5f;
		Flats.Loot = ELootTier::Medium;
		Flats.LootTheme = ELootTheme::Residential;
		Flats.LootSpotsPerFloor = 2;
		Flats.Seed = 4700;
		Building(Kit, Flats);

		// One house of each town design round the square: the townhouse on its north side, the apartments across the
		// street south of it, the corner shop on the main street's corner south-east of it, the family house up the street
		// north-west of it. Each by its block (BlockX, BlockY), the block's south row (0, facing south) or north row (1,
		// facing north), and how far along the row (0 its west end, 1 its east end). Fronts stand back from the street's
		// middle: its half width, the pavement kept clear along it (1 m) and a step to the door.
		constexpr double HalfStreet = 5.6;
		struct FTownHome { int32 BlockX; int32 BlockY; int32 Row; double Along; EHouseDesign Design; };
		const FTownHome TownHomes[] = {
			{ 1, 2, 0, 0.5, EHouseDesign::Townhouse },
			{ 1, 0, 1, 0.5, EHouseDesign::Apartments },
			{ 2, 0, 1, 0.2, EHouseDesign::CornerShop },
			{ 0, 2, 1, 0.5, EHouseDesign::FamilyHouse },
		};
		int32 Built = 0;
		for (const FTownHome& Home : TownHomes)
		{
			const double X0 = TownX0 + Home.BlockX * TownBlockW + HalfStreet;
			const double X1 = TownX0 + (Home.BlockX + 1) * TownBlockW - HalfStreet;
			const double Y0 = TownY0 + Home.BlockY * TownBlockD + HalfStreet;
			const double Y1 = TownY0 + (Home.BlockY + 1) * TownBlockD - HalfStreet;
			const FVector2D Half = IronveilMapHouses::HalfSize(Home.Design);
			const float Yaw = Home.Row == 0 ? FaceSouth : FaceNorth;
			const FVector2D P(X0 + Half.X + (X1 - X0 - 2.0 * Half.X) * Home.Along, Home.Row == 0 ? Y0 + Half.Y : Y1 - Half.Y);
			if (!CanBuild(Kit, P, Yaw, Half.X + 0.5, Half.Y + 0.5, 1.5))
			{
				UE_LOG(LogIronveilContent, Warning, TEXT("Old Town: no room for the %s at (%.0f, %.0f)."), IronveilMapHouses::Name(Home.Design), P.X, P.Y);
				continue;
			}
			IronveilMapHouses::Build(Kit, Home.Design, P, Yaw, ELootTier::Medium, 4000 + Built * 13, Home.BlockX == 0);
			++Built;
		}
		// The town's other buildings, one of each, a block each round the square: the post office, the bank, a guest
		// house, a pharmacy over its shop, a motor workshop, a tea house, the library and a godown. Each faces the street
		// on its row's side (BlockX, BlockY and Row as for the houses), in the middle of its row where it fits, else to
		// one side, clear of the main street.
		auto TownBuilding = [&](int32 BlockX, int32 BlockY, int32 Row, FBuildingSpec Spec)
		{
			const double X0 = TownX0 + BlockX * TownBlockW + HalfStreet;
			const double X1 = TownX0 + (BlockX + 1) * TownBlockW - HalfStreet;
			const double Y0 = TownY0 + BlockY * TownBlockD + HalfStreet;
			const double Y1 = TownY0 + (BlockY + 1) * TownBlockD - HalfStreet;
			const FVector2D Half(Spec.Width / 200.0, Spec.Depth / 200.0);
			Spec.Yaw = Row == 0 ? FaceSouth : FaceNorth;
			for (const double Along : { 0.5, 0.3, 0.7, 0.1, 0.9 })
			{
				const FVector2D P(X0 + Half.X + (X1 - X0 - 2.0 * Half.X) * Along, Row == 0 ? Y0 + Half.Y : Y1 - Half.Y);
				if (CanBuild(Kit, P, Spec.Yaw, Half.X + 0.5, Half.Y + 0.5, 1.5))
				{
					Spec.Center = P;
					Building(Kit, Spec);
					++Built;
					return;
				}
			}
			UE_LOG(LogIronveilContent, Warning, TEXT("Old Town: no room for the %s in block (%d, %d)."), *Spec.Label, BlockX, BlockY);
		};
		auto TownSpec = [](const TCHAR* Label, float Width, float Depth, int32 Floors, int32 Seed)
		{
			FBuildingSpec Spec;
			Spec.Label = Label;
			Spec.Width = Width;
			Spec.Depth = Depth;
			Spec.Floors = Floors;
			Spec.FloorHeight = 320.f;
			Spec.Loot = ELootTier::Medium;
			Spec.LootTheme = ELootTheme::Commercial;
			Spec.LootSpotsPerFloor = 2;
			Spec.Seed = Seed;
			Spec.FrontageLook = EMapSurface::Concrete;
			return Spec;
		};
		{
			// The post office: two floors of cream render banded in red, a flat roof and its stair house, offices.
			FBuildingSpec Spec = TownSpec(TEXT("Post office"), 1400.f, 1000.f, 2, 4801);
			Spec.Wall = EMapSurface::PlasterCream;
			Spec.Trim = EMapSurface::CanvasRed;
			Spec.RoofKind = FBuildingSpec::ERoof::Flat;
			Spec.bRoofAccess = true;
			Spec.bDoorCanopy = true;
			Spec.DoorAt = 0.5f;
			Spec.Use = FBuildingSpec::EUse::Office;
			Spec.MapColor = FLinearColor(0.75f, 0.7f, 0.6f);
			TownBuilding(0, 0, 1, Spec);
		}
		{
			// The bank: two floors of lime render with pilasters and surrounds on a tall grey socle, flat-roofed, its offices
			// either side of the hall; the best loot in town.
			FBuildingSpec Spec = TownSpec(TEXT("Bank"), 1600.f, 1200.f, 2, 4802);
			Spec.FloorHeight = 340.f;
			Spec.Wall = EMapSurface::PlasterWhite;
			Spec.Corners = FBuildingSpec::ECorners::Pilaster;
			Spec.CornerLook = EMapSurface::PlasterCream;
			Spec.Hood = FBuildingSpec::EHood::Surround;
			Spec.HoodLook = EMapSurface::PlasterCream;
			Spec.SocleHeight = 60.f;
			Spec.Trim = EMapSurface::PlasterWhite;
			Spec.RoofKind = FBuildingSpec::ERoof::Flat;
			Spec.bRoofAccess = true;
			Spec.bDoorCanopy = true;
			Spec.bShutters = true;
			Spec.ShutterLook = EMapSurface::WoodDark;
			Spec.DoorAt = 0.5f;
			Spec.Use = FBuildingSpec::EUse::Office;
			Spec.Loot = ELootTier::Good;
			Spec.MapColor = FLinearColor(0.62f, 0.6f, 0.56f);
			TownBuilding(2, 1, 0, Spec);
		}
		{
			// The guest house: two floors under a tiled roof, the lounge and dining room below, guest rooms above.
			FBuildingSpec Spec = TownSpec(TEXT("Guest house"), 1800.f, 1100.f, 2, 4803);
			Spec.FloorHeight = 310.f;
			Spec.Wall = EMapSurface::PlasterPink;
			Spec.Trim = EMapSurface::PlasterWhite;
			Spec.Roof = EMapSurface::RoofTile;
			Spec.RoofKind = FBuildingSpec::ERoof::Gable;
			Spec.RoofPitch = 30.f;
			Spec.bBalconies = true;
			Spec.bShutters = true;
			Spec.ShutterLook = EMapSurface::PaintGreen;
			Spec.DoorAt = 0.5f;
			Spec.Use = FBuildingSpec::EUse::Hotel;
			Spec.LootTheme = ELootTheme::Residential;
			Spec.MapColor = FLinearColor(0.62f, 0.3f, 0.22f);
			TownBuilding(2, 2, 1, Spec);
		}
		{
			// The pharmacy: its shop below, the pharmacist's flat above, under a slate roof.
			FBuildingSpec Spec = TownSpec(TEXT("Pharmacy"), 1000.f, 900.f, 2, 4804);
			Spec.FloorHeight = 310.f;
			Spec.Wall = EMapSurface::PlasterMint;
			Spec.Trim = EMapSurface::PlasterWhite;
			Spec.Roof = EMapSurface::RoofSlate;
			Spec.RoofKind = FBuildingSpec::ERoof::Gable;
			Spec.RoofPitch = 32.f;
			Spec.bShopFront = true;
			Spec.Plan = FBuildingSpec::EPlan::CentralHall;
			Spec.MapColor = FLinearColor(0.3f, 0.32f, 0.36f);
			TownBuilding(3, 0, 1, Spec);
		}
		{
			// The motor workshop: one high floor of tin under a shed roof, its benches and the open floor for a car.
			FBuildingSpec Spec = TownSpec(TEXT("Motor workshop"), 1300.f, 1000.f, 1, 4805);
			Spec.FloorHeight = 400.f;
			Spec.Wall = EMapSurface::TinGrey;
			Spec.Trim = EMapSurface::RustDark;
			Spec.Roof = EMapSurface::TinRust;
			Spec.RoofKind = FBuildingSpec::ERoof::Shed;
			Spec.FloorLook = EMapSurface::ConcreteDark;
			Spec.bWorkTables = true;
			Spec.DoorAt = 0.5f;
			Spec.LootTheme = ELootTheme::Industrial;
			Spec.MapColor = FLinearColor(0.5f, 0.5f, 0.5f);
			TownBuilding(3, 1, 0, Spec);
		}
		{
			// The tea house: a shop front open to the street under a tin roof, one room behind it.
			FBuildingSpec Spec = TownSpec(TEXT("Tea house"), 900.f, 750.f, 1, 4806);
			Spec.FloorHeight = 300.f;
			Spec.Wall = EMapSurface::BrickRed;
			Spec.Trim = EMapSurface::PaintWhite;
			Spec.Roof = EMapSurface::TinRed;
			Spec.RoofKind = FBuildingSpec::ERoof::Gable;
			Spec.RoofPitch = 22.f;
			Spec.bShopFront = true;
			Spec.LootSpotsPerFloor = 1;
			Spec.MapColor = FLinearColor(0.62f, 0.38f, 0.3f);
			TownBuilding(3, 2, 1, Spec);
		}
		{
			// The library: one floor under a gambrel roof, its reading rooms either side of the door.
			FBuildingSpec Spec = TownSpec(TEXT("Library"), 1500.f, 900.f, 1, 4807);
			Spec.FloorHeight = 360.f;
			Spec.Wall = EMapSurface::PlasterBlue;
			Spec.Trim = EMapSurface::PlasterWhite;
			Spec.Roof = EMapSurface::RoofSlate;
			Spec.RoofKind = FBuildingSpec::ERoof::Gambrel;
			Spec.RoofPitch = 26.f;
			Spec.bDoorCanopy = true;
			Spec.DoorAt = 0.5f;
			Spec.Use = FBuildingSpec::EUse::Office;
			Spec.MapColor = FLinearColor(0.3f, 0.32f, 0.36f);
			TownBuilding(0, 3, 0, Spec);
		}
		{
			// The godown: one long floor of old brick under a shed roof, shelving and open floor.
			FBuildingSpec Spec = TownSpec(TEXT("Godown"), 1600.f, 1100.f, 1, 4808);
			Spec.FloorHeight = 420.f;
			Spec.Wall = EMapSurface::BrickOld;
			Spec.Trim = EMapSurface::Concrete;
			Spec.Roof = EMapSurface::TinGrey;
			Spec.RoofKind = FBuildingSpec::ERoof::Shed;
			Spec.FloorLook = EMapSurface::ConcreteDark;
			Spec.DoorAt = 0.5f;
			Spec.Plan = FBuildingSpec::EPlan::Open;
			Spec.Use = FBuildingSpec::EUse::Store;
			Spec.LootTheme = ELootTheme::Warehouse;
			Spec.MapColor = FLinearColor(0.5f, 0.45f, 0.42f);
			TownBuilding(1, 3, 0, Spec);
		}
		// The garden on the lot between the bank's back and the guest house's.
		{
			FRandomStream Garden(1650);
			TownGarden(Kit, IronveilMapLayout::TownGardenCenter, Garden);
		}
		// A car parked at the kerb of one of the town's streets.
		int32 Cars = 0;
		const double Streets[] = { TownX0 + TownBlockW, TownX0 + TownBlockW * 2.0, TownX0 + TownBlockW * 3.0 };
		for (int32 Attempt = 0; Attempt < 40 && Cars < 1; ++Attempt)
		{
			const bool bNorthSouth = Random.FRand() < 0.5f;
			const double Line = bNorthSouth ? Streets[Random.RandRange(0, 2)] : TownY0 + TownBlockD * Random.RandRange(1, 3);
			const double Along = Random.FRandRange(6.0, (bNorthSouth ? TownBlockD : TownBlockW) * TownBlocks - 6.0);
			const double Kerb = (Random.FRand() < 0.5f ? -1.0 : 1.0) * Random.FRandRange(0.6, 2.2);
			const FVector2D P = bNorthSouth ? FVector2D(Line + Kerb, TownY0 + Along) : FVector2D(TownX0 + Along, Line + Kerb);
			// On the street itself, clear of the junctions.
			const double ToJunction = FMath::Abs(FMath::Fmod(Along, bNorthSouth ? TownBlockD : TownBlockW) - (bNorthSouth ? TownBlockD : TownBlockW) * 0.5);
			// Parked at the kerb (its middle 0.5 to 1.2 m in from the street's edge, the lane beside it clear), never across a
			// house's door.
			const double InFromEdge = -Kit.Geography.RoadDistance(P);
			if (InFromEdge < 0.5 || InFromEdge > 1.2 || ToJunction > 14.0 || Kit.NearKeepClear(P, 2.5))
			{
				continue;
			}
			ParkedCar(Kit, P, (bNorthSouth ? FaceNorth : FaceEast) + (Random.FRand() < 0.5f ? 0.f : 180.f), Random);
			++Cars;
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Old Town: %d houses and public buildings round the square, the flats, the bazaar and %d parked car."), Built, Cars);
	}

	void BuildFort(FIronveilMapKit& Kit)
	{
		// A compact walled fort on the upland's saddle: brick walls two storeys high round an 80 by 64 m court, a
		// wall-walk behind merlons up a stair against the north and south walls, a round tower at each corner, the gate
		// in the west wall between its two towers (where the road ends), breaches in three walls; the keep in the court.
		FRandomStream Random(1701);
		const FVector2D Center(1560.0, 1250.0);
		const float W = 8000.f;
		const float D = 6400.f;
		const float H = 450.f;
		const float T = 300.f;
		const FVector2D World = FGeo::ToWorld2D(Center);
		const float Floor = Kit.Geography.HeightAt(Center);
		// Width east-west, the gate in the west wall.
		const FMapFrame Frame(FVector(World.X, World.Y, Floor), FaceNorth);
		Kit.Marks.AddRect(Center, FVector2D(W, D) / 200.0, 0.f, FLinearColor(0.7f, 0.5f, 0.4f));
		// The stairs up to the wall-walk: against the north and south walls, each arriving on a landing level with the
		// walk, where the walk's inner lip is left open.
		const float StairRun = IronveilMapBuild::StairRun(H);
		constexpr float StairWide = 180.f;
		constexpr float LandingLength = 180.f;
		auto FortWall = [&](const FMapFrame& Along, float Start, float Length, float Y, const TArray<FMapOpening>& Openings, float Outward, float LipGapAt = -1.f)
		{
			Wall(Kit, Along, EMapSurface::BrickRed, EMapSurface::BrickRed, Start, Length, Y, -60.f, H + 60.f, Openings, Outward, T);
			// A breastwork along the outer edge of the wall-walk with merlons standing up from it, so the gaps between
			// them are embrasures to shoot through, not doorways off the wall; a low lip on the inner edge. Neither runs
			// over an opening the wall's full height (the gate, a breach).
			TArray<FVector2D> Solid;
			{
				float Cursor = 0.f;
				TArray<FMapOpening> Sorted = Openings;
				Sorted.Sort([](const FMapOpening& A, const FMapOpening& B) { return A.Center < B.Center; });
				for (const FMapOpening& Opening : Sorted)
				{
					if (Opening.Top >= H)
					{
						Solid.Add(FVector2D(Cursor, Opening.Center - Opening.Width * 0.5f));
						Cursor = Opening.Center + Opening.Width * 0.5f;
					}
				}
				Solid.Add(FVector2D(Cursor, Length));
			}
			for (const FVector2D& Run : Solid)
			{
				if (Run.Y - Run.X > 1.f)
				{
					Kit.Box(Along, EMapSurface::BrickRed, FVector(Start + (Run.X + Run.Y) * 0.5f, Y + Outward * (T * 0.5f - 25.f), H + 25.f), FVector(Run.Y - Run.X, 50.f, 50.f), FQuat::Identity,
						EMapCollision::Block, EMapCull::Prop);
				}
			}
			for (float X = 60.f; X < Length - 30.f; X += 140.f)
			{
				bool bOverOpening = false;
				for (const FMapOpening& Opening : Openings)
				{
					bOverOpening |= Opening.Top >= H && FMath::Abs(X - Opening.Center) < Opening.Width * 0.5f;
				}
				if (!bOverOpening)
				{
					Kit.Box(Along, EMapSurface::BrickRed, FVector(Start + X, Y + Outward * (T * 0.5f - 25.f), H + 70.f), FVector(70.f, 52.f, 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				}
			}
			const float LipY = Y - Outward * (T * 0.5f - 15.f);
			auto Lip = [&](float From, float To)
			{
				if (To - From > 1.f)
				{
					Kit.Box(Along, EMapSurface::BrickRed, FVector((From + To) * 0.5f, LipY, H + 20.f), FVector(To - From, 30.f, 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				}
			};
			for (const FVector2D& Run : Solid)
			{
				if (LipGapAt >= Run.X && LipGapAt <= Run.Y)
				{
					Lip(Start + Run.X, Start + LipGapAt - LandingLength * 0.5f);
					Lip(Start + LipGapAt + LandingLength * 0.5f, Start + Run.Y);
				}
				else
				{
					Lip(Start + Run.X, Start + Run.Y);
				}
			}
			// Fallen brick at each breach's foot, inside and out, off to the sides of the way through.
			for (const FMapOpening& Opening : Openings)
			{
				if (Opening.Top >= H && Opening.Width < 550.f)
				{
					for (const float Side : { -1.f, 1.f })
					{
						for (const float Out : { -1.f, 1.f })
						{
							const FVector Spot(Start + Opening.Center + Side * (Opening.Width * 0.5f + 60.f), Y + Out * (T * 0.5f + 120.f), 40.f);
							Kit.Box(Along, EMapSurface::BrickRed, Spot, FVector(160.f, 120.f, 90.f), FQuat(FRotator(12.f * Side, 25.f * Out, 8.f)), EMapCollision::Block, EMapCull::Prop);
						}
					}
				}
			}
		};
		const FMapFrame Side = Frame.Child(FVector::ZeroVector, 90.f);
		// The north stair climbs east from a quarter in from the west end, the south one west from a quarter in from the
		// east end; each lands where the lip is open.
		const float NorthTop = -W * 0.25f + StairRun + LandingLength * 0.5f;
		const float SouthTop = W * 0.25f - StairRun - LandingLength * 0.5f;
		// Breaches: in the north wall near its east end, the south wall near its west end, and the east wall's middle.
		FortWall(Frame, -W * 0.5f, W, -D * 0.5f + T * 0.5f, { { W * 0.85f, 450.f, 0.f, H + 60.f, false } }, -1.f, NorthTop + W * 0.5f);
		FortWall(Frame, -W * 0.5f, W, D * 0.5f - T * 0.5f, { { W * 0.15f, 450.f, 0.f, H + 60.f, false } }, 1.f, SouthTop + W * 0.5f);
		// In the side frame, local Y = +W/2 is the fort's west (-X) wall, where the gate is.
		FortWall(Side, -D * 0.5f + T, D - 2.f * T, W * 0.5f - T * 0.5f, { { (D - 2.f * T) * 0.5f, 600.f, 0.f, H - 90.f, false } }, 1.f);
		FortWall(Side, -D * 0.5f + T, D - 2.f * T, -W * 0.5f + T * 0.5f, { { (D - 2.f * T) * 0.45f, 500.f, 0.f, H + 60.f, false } }, -1.f);
		for (const FVector2D& Corner : { FVector2D(-1, -1), FVector2D(1, -1), FVector2D(1, 1), FVector2D(-1, 1) })
		{
			const FVector Base = Frame.World(FVector(Corner.X * W * 0.5f, Corner.Y * D * 0.5f, -60.f));
			Kit.Cylinder(EMapSurface::BrickRed, Base + FVector(0.f, 0.f, 375.f), 700.f, 750.f);
			for (int32 Merlon = 0; Merlon < 8; ++Merlon)
			{
				const float Angle = 2.f * PI * Merlon / 8.f;
				Kit.Box(EMapSurface::BrickRed, Base + FVector(FMath::Cos(Angle) * 300.f, FMath::Sin(Angle) * 300.f, 795.f), FVector(80.f, 80.f, 90.f), FQuat(FVector::UpVector, Angle), EMapCollision::Block, EMapCull::Prop);
			}
		}
		// The gatehouse towers either side of the gate.
		for (const float Side2 : { -1.f, 1.f })
		{
			Kit.Cylinder(EMapSurface::BrickRed, Frame.World(FVector(-W * 0.5f - 100.f, Side2 * 520.f, 290.f)), 560.f, 700.f);
		}
		// The stairs, against the walls with a brick parapet on their open side, and a landing at the top joining the walk.
		for (const float Wallside : { -1.f, 1.f })
		{
			const FMapFrame Flight = Frame.Child(FVector(Wallside * W * 0.25f, Wallside * (D * 0.5f - T - StairWide * 0.5f - 2.f), 0.f), Wallside < 0.f ? 0.f : 180.f);
			Stairs(Kit, Flight, FVector::ZeroVector, H, StairWide, EMapSurface::BrickOld, 20.f, 28.f, EStairRail::Left, EMapSurface::BrickOld, ERailStyle::Solid);
			Kit.Box(Flight, EMapSurface::BrickOld, FVector(StairRun + LandingLength * 0.5f, 0.f, H * 0.5f), FVector(LandingLength, StairWide, H));
			Railing(Kit, Flight, FVector(StairRun, StairWide * 0.5f - 9.f, H), FVector(StairRun + LandingLength, StairWide * 0.5f - 9.f, H), EMapSurface::BrickOld, ERailStyle::Solid);
			Railing(Kit, Flight, FVector(StairRun + LandingLength - 9.f, StairWide * 0.5f, H), FVector(StairRun + LandingLength - 9.f, -StairWide * 0.5f, H), EMapSurface::BrickOld, ERailStyle::Solid);
			Kit.Route(FString::Printf(TEXT("Fort: up the %s stair to the wall-walk"), Wallside < 0.f ? TEXT("north") : TEXT("south")),
				{ Flight.World(FVector(-150.f, 0.f, 0.f)), Flight.World(FVector(-50.f, 0.f, 0.f)), Flight.World(FVector(StairRun + LandingLength * 0.5f, 0.f, H)),
				  Flight.World(FVector(StairRun + LandingLength * 0.5f, -StairWide * 0.5f - 130.f, H)), Flight.World(FVector(StairRun + LandingLength * 0.5f + 600.f, -StairWide * 0.5f - 130.f, H)) });
		}
		Kit.Reserve(Center, FVector2D(W, D) / 200.0, FaceNorth, 1.0);

		// The keep: two floors of brick facing the gate across the court, shuttered windows, balconies over its front, a
		// roof terrace.
		FBuildingSpec Keep;
		Keep.Label = TEXT("Fort keep");
		Keep.Center = Center + FVector2D(12.0, 0.0);
		Keep.Yaw = FaceWest;
		Keep.Width = 2000.f;
		Keep.Depth = 1400.f;
		Keep.Floors = 2;
		Keep.FloorHeight = 360.f;
		Keep.Wall = EMapSurface::BrickRed;
		Keep.Trim = EMapSurface::PlasterCream;
		Keep.RoofKind = FBuildingSpec::ERoof::Flat;
		Keep.bRoofAccess = true;
		Keep.bBalconies = true;
		Keep.bShutters = true;
		Keep.ShutterLook = EMapSurface::WoodDark;
		Keep.bDoorCanopy = true;
		Keep.DoorAt = 0.5f;
		// The garrison's offices off a corridor either side of the hall, its quarters above.
		Keep.Use = FBuildingSpec::EUse::Office;
		Keep.Loot = ELootTier::Good;
		Keep.LootTheme = ELootTheme::Military;
		Keep.LootSpotsPerFloor = 2;
		Keep.Seed = 3800;
		Keep.MapColor = RoofColor(EMapSurface::BrickRed);
		Building(Kit, Keep);

		// Outside the gate, the forecourt the road ends on, an old cannon beside the way in.
		const FVector2D Forecourt(1506.0, 1250.0);
		Kit.Box(EMapSurface::Cobble, Kit.Geography.GroundAt(Forecourt, -14.f), FVector(1800.f, 1800.f, 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		Kit.Footprint(Forecourt, FVector2D(9.0), FaceNorth, FLinearColor(0.66f, 0.6f, 0.52f));
		Cannon(Kit, Forecourt + FVector2D(-2.0, 7.0), FaceWest);
		// Inside, the court: a cobbled walk from the gate to the keep, a shade tree on each lawn, a palm behind the keep,
		// the well, and what is left of the old barracks along the south wall.
		Kit.Box(EMapSurface::Cobble, Kit.Geography.GroundAt(FVector2D(1542.5, 1250.0), -10.f), FVector(500.f, 4500.f, 32.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		Kit.Marks.AddRect(FVector2D(1542.5, 1250.0), FVector2D(22.5, 2.5), 0.f, FLinearColor(0.66f, 0.6f, 0.52f));
		const struct { FVector2D P; EMapMesh Kind; float Scale; } CourtTrees[] = {
			{ { 1531.0, 1268.0 }, EMapMesh::TreeRain2, 0.9f }, { { 1531.0, 1232.0 }, EMapMesh::TreeRain, 0.8f }, { { 1591.0, 1271.0 }, EMapMesh::Palm, 1.f },
		};
		for (const auto& Tree : CourtTrees)
		{
			Kit.Mesh(Tree.Kind, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(Tree.P, -15.f), FVector(Tree.Scale)), EMapCollision::Block, EMapCull::Tree);
			Kit.Marks.AddDot(Tree.P, 4.f, TreeMark);
		}
		{
			const FVector Well = Kit.Geography.GroundAt(FVector2D(1556.0, 1268.0));
			Kit.Cylinder(EMapSurface::BrickOld, Well + FVector(0.f, 0.f, 40.f), 320.f, 80.f, FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			Kit.Cylinder(EMapSurface::PaintBlack, Well + FVector(0.f, 0.f, 70.f), 250.f, 4.f, FQuat::Identity, EMapCollision::None, EMapCull::Small);
		}
		IronveilMapStory::Ruin(Kit, FVector2D(1589.0, 1231.0), FaceNorth, 1400.f, 600.f, 3831);
		for (const FVector2D& Spot : { FVector2D(1530.0, 1258.0), FVector2D(1552.0, 1240.0), FVector2D(1588.0, 1250.0), FVector2D(1586.0, 1266.0) })
		{
			Kit.Loot(Kit.Geography.GroundAt(Spot), ELootTier::Medium, Random, ELootTheme::Military);
		}
	}

	void BuildShipYard(FIronveilMapKit& Kit)
	{
		FRandomStream Random(1801);
		struct FHull { FVector2D Center; float Yaw; float Roll; bool bOpen; float Scale; };
		// The hull being cut open stands upright on the beach, walked into through the cut.
		const FHull Hulls[] = {
			{ { 1218.0, 280.0 }, 4.f, 0.f, true, 1.f },
		};
		for (const FHull& Hull : Hulls)
		{
			const float Ground = Kit.Geography.HeightAt(Hull.Center);
			const FVector2D World = FGeo::ToWorld2D(Hull.Center);
			// An open hull's floor (60 cm up inside it) lies just over the highest ground under the cut, so no mud
			// shows through it and the way in from the beach is level; a whole hull is sunk well into the mud.
			float Base = Ground - 140.f;
			if (Hull.bOpen)
			{
				const FMapFrame Flat(FVector(World.X, World.Y, 0.f), Hull.Yaw);
				float Highest = -1.0e9f;
				for (float X = -1000.f; X <= 1000.f; X += 250.f)
				{
					for (float Y = -820.f; Y <= 820.f; Y += 205.f)
					{
						Highest = FMath::Max(Highest, Kit.Geography.HeightAt(FGeo::FromWorld2D(FVector2D(Flat.World(FVector(X, Y, 0.f))))));
					}
				}
				Base = Highest + 3.f - 60.f;
			}
			const FTransform Transform(FRotator(0.f, Hull.Yaw, Hull.Roll), FVector(World.X, World.Y, Base), FVector(Hull.Scale));
			Kit.Mesh(Hull.bOpen ? EMapMesh::HullOpen : EMapMesh::Hull, Transform, EMapCollision::Block, EMapCull::Never);
			{
				// The accommodation block and funnel at the stern, half stripped, and a mast forward with a lookout platform
				// at its head (no yard across it: from the front a mast and yard read as a cross, and the map has no
				// religious symbols).
				const FMapFrame Ship(Transform);
				const EMapSurface Paint = Hull.Scale > 1.f ? EMapSurface::PaintWhite : EMapSurface::RustDark;
				Kit.Box(Ship, Paint, FVector(-4700.f, 0.f, 1600.f + 450.f), FVector(1500.f, 1500.f, 900.f));
				Kit.Box(Ship, Paint, FVector(-4800.f, 0.f, 1600.f + 1100.f), FVector(1000.f, 1700.f, 400.f));
				Kit.Box(Ship, EMapSurface::Window, FVector(-4290.f, 0.f, 1600.f + 1150.f), FVector(10.f, 1500.f, 120.f), FQuat::Identity, EMapCollision::None, EMapCull::Building);
				Kit.Box(Ship, EMapSurface::Window, FVector(-3940.f, 0.f, 1600.f + 600.f), FVector(10.f, 1300.f, 100.f), FQuat::Identity, EMapCollision::None, EMapCull::Building);
				Kit.Cylinder(EMapSurface::RustDark, Ship.World(FVector(-5200.f, 0.f, 1600.f + 1600.f)), 400.f, 700.f, Ship.Rotation());
				Kit.Box(Ship, EMapSurface::RustDark, FVector(3200.f, 0.f, 1600.f + 700.f), FVector(60.f, 60.f, 1400.f));
				Kit.Box(Ship, EMapSurface::RustDark, FVector(3200.f, 0.f, 1600.f + 1250.f), FVector(180.f, 180.f, 30.f));
			}
			Kit.Marks.AddRect(Hull.Center, FVector2D(60.0 * Hull.Scale, 10.0 * Hull.Scale), 90.f - Hull.Yaw, FLinearColor(0.45f, 0.3f, 0.22f));
			Kit.Reserve(Hull.Center, FVector2D(62.0 * Hull.Scale, 12.0 * Hull.Scale), Hull.Yaw, 2.0);
			if (Hull.bOpen)
			{
				// Inside the cut: stairs from the bottom floor to the half deck (which spans the far side, its open edge
				// at Y = 194), railed both sides, arriving on a landing joined to the deck; the deck's open edge railed
				// except there; and loot on both.
				const FMapFrame Frame(Transform);
				constexpr float DeckTop = 800.f;
				constexpr float DeckEdge = 194.f;
				// Clear of the end bulkhead at the cut's start (X = -1000), with a landing before the first step.
				constexpr float StairX = -800.f;
				constexpr float StairY = DeckEdge + 6.f + 90.f;
				constexpr float StairWide = 180.f;
				const float Top = StairX + Stairs(Kit, Frame, FVector(StairX, StairY, 60.f), DeckTop - 60.f, StairWide, EMapSurface::RustDark, 20.f, 28.f, EStairRail::Both, EMapSurface::RustDark);
				// As long as the stair is wide, so two can turn off it on to the deck together.
				constexpr float Landing = 200.f;
				Kit.Box(Frame, EMapSurface::RustDark, FVector(Top + Landing * 0.5f, (DeckEdge + StairY + StairWide * 0.5f) * 0.5f, DeckTop - 15.f),
					FVector(Landing, StairY + StairWide * 0.5f - DeckEdge + 10.f, 30.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				Railing(Kit, Frame, FVector(Top, StairY + StairWide * 0.5f - 4.f, DeckTop), FVector(Top + Landing, StairY + StairWide * 0.5f - 4.f, DeckTop), EMapSurface::RustDark);
				Railing(Kit, Frame, FVector(Top + Landing - 4.f, StairY + StairWide * 0.5f, DeckTop), FVector(Top + Landing - 4.f, DeckEdge, DeckTop), EMapSurface::RustDark);
				Railing(Kit, Frame, FVector(-990.f, DeckEdge - 3.f, DeckTop), FVector(Top, DeckEdge - 3.f, DeckTop), EMapSurface::RustDark);
				Railing(Kit, Frame, FVector(Top + Landing, DeckEdge - 3.f, DeckTop), FVector(990.f, DeckEdge - 3.f, DeckTop), EMapSurface::RustDark);
				// Steps up from the mud on the cut side to the floor (its edge at Y = 824), where the ground falls away
				// from under the hull; then in, up the stair and out on to the deck.
				const FMapFrame FloorFrame = Frame.Child(FVector(0.f, 0.f, 60.f), 0.f);
				// In through the cut well clear of the end bulkhead (X = -1000), two abreast.
				const float InX = StairX - 70.f;
				const float StepsRun = DoorSteps(Kit, FloorFrame, InX, 830.f, 1.f, 300.f, EMapSurface::RustDark);
				Kit.Route(FString::Printf(TEXT("Ship hull (%.0f, %.0f): in through the cut and up to the half deck"), Hull.Center.X, Hull.Center.Y),
					{ OutsideDoor(Kit, FloorFrame, InX, 830.f, 1.f, StepsRun), FloorFrame.World(FVector(InX, StairY, 0.f)), FloorFrame.World(FVector(StairX - 40.f, StairY, 0.f)),
					  Frame.World(FVector(Top + Landing * 0.5f, StairY, DeckTop)), Frame.World(FVector(Top + Landing * 0.5f, DeckEdge - 150.f, DeckTop)) });
				Kit.Loot(Frame.World(FVector(500.f, -300.f, 60.f)), ELootTier::Good, Random, ELootTheme::Industrial);
				Kit.Loot(Frame.World(FVector(-500.f, -500.f, 800.f)), ELootTier::Good, Random, ELootTheme::Industrial);
				Kit.Loot(Frame.World(FVector(600.f, -500.f, 800.f)), ELootTier::Good, Random, ELootTheme::Industrial);
			}
			else
			{
				Kit.Loot(Kit.Geography.GroundAt(Hull.Center + FVector2D(14.0, 0.0)), ELootTier::Good, Random, ELootTheme::Industrial);
			}
		}
		// A cut-off slab of hull plating stood on edge behind the hull, waiting for the cutters: cover on the mud.
		bool bSlab = false;
		for (int32 Try = 0; Try < 6 && !bSlab; ++Try)
		{
			const FVector2D P(Random.FRandRange(1170.0, 1260.0), Random.FRandRange(358.0, 405.0));
			if (CanBuild(Kit, P, 0.f, 5.0, 2.0, 3.0))
			{
				bSlab = true;
				const float Yaw = Random.FRandRange(0.f, 360.f);
				Kit.Box(EMapSurface::Rust, Kit.Geography.GroundAt(P, 180.f), FVector(800.f, 40.f, 400.f), FQuat(FRotator(0.f, Yaw, Random.FRandRange(-12.f, 12.f))));
				Kit.Footprint(P, FVector2D(4.0, 0.6), Yaw, FLinearColor(0.45f, 0.3f, 0.22f));
			}
		}
		// The winch shed behind the yard.
		const FVector2D ShedAt(1125.0, 440.0);
		if (CanBuild(Kit, ShedAt, FaceSouth, 6.0, 4.0, 3.0))
		{
			FBuildingSpec Spec;
			Spec.Center = ShedAt;
			Spec.Yaw = FaceSouth;
			Spec.Width = 1100.f;
			Spec.Depth = 700.f;
			Spec.Wall = EMapSurface::TinRust;
			Spec.Trim = EMapSurface::RustDark;
			Spec.Roof = EMapSurface::TinRust;
			Spec.RoofKind = FBuildingSpec::ERoof::Shed;
			Spec.Loot = ELootTier::Good;
			Spec.LootTheme = ELootTheme::Industrial;
			Spec.LootSpotsPerFloor = 2;
			Spec.Seed = 3900;
			Spec.MapColor = RoofColor(Spec.Roof);
			Building(Kit, Spec);
		}
	}

	/** Steel pipes landed at the quay on two timber bearers, three below and two in the hollows above: chest-high cover. */
	void PipeStack(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw)
	{
		if (!Kit.Allow(TEXT("Pipe stack")))
		{
			return;
		}
		const FMapFrame Frame(Kit.Geography.GroundAt(Center), Yaw);
		for (const float X : { -330.f, 330.f })
		{
			Kit.Box(Frame, EMapSurface::WoodDark, FVector(X, 0.f, 8.f), FVector(24.f, 240.f, 16.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
		}
		// Each pipe laid along the frame's X.
		const FQuat Lying = Frame.Rotation() * FQuat(FRotator(90.f, 0.f, 0.f));
		for (const FVector& Pipe : { FVector(0.f, -64.f, 48.f), FVector(0.f, 0.f, 48.f), FVector(0.f, 64.f, 48.f), FVector(0.f, -32.f, 102.f), FVector(0.f, 32.f, 102.f) })
		{
			Kit.Cylinder(EMapSurface::RustDark, Frame.World(Pipe), 31.f, 900.f, Lying, EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Reserve(Center, FVector2D(4.8, 1.4), Yaw, 0.5);
		Kit.Marks.AddRect(Center, FVector2D(4.5, 1.0), 90.f - Yaw, FLinearColor(0.42f, 0.3f, 0.24f));
	}

	/** Bundles of sawn timber on bearers, three below and two above: waist-high cover a player can climb. */
	void TimberStack(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw)
	{
		if (!Kit.Allow(TEXT("Timber stack")))
		{
			return;
		}
		const FMapFrame Frame(Kit.Geography.GroundAt(Center), Yaw);
		for (const float X : { -240.f, 0.f, 240.f })
		{
			Kit.Box(Frame, EMapSurface::WoodDark, FVector(X, 0.f, 6.f), FVector(20.f, 330.f, 12.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
		}
		for (const FVector& Bundle : { FVector(0.f, -110.f, 52.f), FVector(0.f, 0.f, 52.f), FVector(0.f, 110.f, 52.f), FVector(0.f, -55.f, 132.f), FVector(0.f, 55.f, 132.f) })
		{
			Kit.Box(Frame, EMapSurface::Wood, Bundle, FVector(600.f, 100.f, 80.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Reserve(Center, FVector2D(3.4, 1.9), Yaw, 0.5);
		Kit.Marks.AddRect(Center, FVector2D(3.0, 1.6), 90.f - Yaw, FLinearColor(0.55f, 0.42f, 0.28f));
	}

	void BuildPort(FIronveilMapKit& Kit)
	{
		FRandomStream Random(1901);
		// The quay: a concrete edge along the shore with bollards.
		const TArray<FVector2D> Shore = Kit.Geography.GetShoreline();
		for (const FVector2D& MapPoint : Shore)
		{
			const FVector2D Point = FGeo::Unshifted(MapPoint);
			if (Point.X < 1405.0 || Point.X > 1570.0 || Point.Y > 330.0)
			{
				continue;
			}
			const FVector2D World = FGeo::ToWorld2D(Point + FVector2D(0.0, -2.0));
			Kit.Box(EMapSurface::Concrete, FVector(World.X, World.Y, -60.f), FVector(800.f, 1010.f, 720.f));
			if (FMath::RoundToInt(Point.X) % 30 == 0)
			{
				Kit.Cylinder(EMapSurface::PaintBlack, FVector(World.X - 300.f, World.Y, 330.f), 40.f, 60.f, FQuat::Identity, EMapCollision::Block, EMapCull::Small);
			}
			// A kerb along the edge, and no stepping off it: the basin is 4 m deep, with no way back up the wall.
			Kit.Box(EMapSurface::ConcreteDark, FVector(World.X - 385.f, World.Y, 315.f), FVector(30.f, 1012.f, 30.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			Kit.Box(EMapSurface::Concrete, FVector(World.X - 392.f, World.Y, 450.f), FVector(16.f, 1012.f, 300.f), FQuat::Identity, EMapCollision::Railing, EMapCull::Prop);
			Kit.Reserve(Point + FVector2D(0.0, -2.0), FVector2D(4.0, 5.1), 0.f, 0.5);
		}
		Kit.Marks.AddRect(FVector2D(1487.0, 238.0), FVector2D(82.0, 5.0), 0.f, FLinearColor(0.68f, 0.68f, 0.66f));
		// The yard: an open apron behind the quay, the warehouse and the office at its back.
		Kit.Box(EMapSurface::Concrete, FVector(FGeo::ToWorld2D(FVector2D(1487.5, 296.0)), 300.f + 2.f - 10.f), FVector(11200.f, 15500.f, 20.f));
		Kit.Marks.AddRect(FVector2D(1487.5, 296.0), FVector2D(77.5, 56.0), 0.f, FLinearColor(0.7f, 0.7f, 0.68f));
		// A wire fence round the landward sides: the highway in at the west gate, the quarry road out of the east one,
		// gaps fallen here and there.
		FenceLine(Kit, FVector2D(1410.0, 352.0), FVector2D(1565.0, 352.0), TArray<FFenceGap>{ { 35.0, 12.0 }, { 120.0, 12.0 }, { 80.0, 6.0 } }, false, &Random);
		FenceLine(Kit, FVector2D(1410.0, 262.0), FVector2D(1410.0, 352.0), TArray<FFenceGap>{ { 30.0, 8.0 }, { 70.0, 7.0 } }, false, &Random);
		FenceLine(Kit, FVector2D(1565.0, 262.0), FVector2D(1565.0, 352.0), TArray<FFenceGap>{ { 28.0, 8.0 }, { 68.0, 8.0 } }, false, &Random);
		// The warehouse between the two gates, the port office by the west one, a fuel tank by the east one.
		BigShed(Kit, FVector2D(1487.0, 336.0), FaceSouth, 4000.f, 1600.f, 800.f, EMapSurface::CladTeal, EMapSurface::Galvanised, 1000.f, 600.f, false, ELootTier::Medium, 4, 4600, ELootTheme::Warehouse);
		FBuildingSpec Office;
		Office.Center = FVector2D(1424.0, 338.0);
		Office.Yaw = FaceSouth;
		Office.Width = 1600.f;
		Office.Depth = 1000.f;
		Office.Floors = 2;
		Office.Wall = EMapSurface::PlasterWhite;
		Office.Trim = EMapSurface::PaintBlue;
		Office.RoofKind = FBuildingSpec::ERoof::Flat;
		Office.bRoofAccess = true;
		Office.bBalconies = true;
		Office.Plan = FBuildingSpec::EPlan::CentralHall;
		Office.Use = FBuildingSpec::EUse::Office;
		Office.Loot = ELootTier::Good;
		Office.LootTheme = ELootTheme::Commercial;
		Office.LootSpotsPerFloor = 2;
		Office.Seed = 4605;
		Building(Kit, Office);
		{
			const FVector2D Tank(1553.0, 334.0);
			const FVector Ground = Kit.Geography.GroundAt(Tank);
			Kit.Cylinder(EMapSurface::PaintWhite, Ground + FVector(0.f, 0.f, 450.f), 1000.f, 900.f);
			Kit.Cylinder(EMapSurface::Metal, Ground + FVector(0.f, 0.f, 920.f), 980.f, 40.f);
			Kit.Footprint(Tank, FVector2D(5.0), 0.f, FLinearColor(0.85f, 0.85f, 0.82f));
		}
		// Out on the apron between the warehouse and the quay: the customs house, the cold store and the dock canteen,
		// the cargo last landed between them, so the open ground to the quay has cover across it.
		{
			FBuildingSpec Customs;
			Customs.Label = TEXT("Customs house");
			Customs.Center = FVector2D(1440.0, 300.0);
			Customs.Yaw = FaceSouth;
			Customs.Width = 1500.f;
			Customs.Depth = 1100.f;
			Customs.Floors = 2;
			Customs.FloorHeight = 330.f;
			Customs.Wall = EMapSurface::PlasterOchre;
			Customs.Trim = EMapSurface::PlasterWhite;
			Customs.Roof = EMapSurface::RoofTile;
			Customs.RoofKind = FBuildingSpec::ERoof::Gable;
			Customs.RoofPitch = 28.f;
			Customs.bShutters = true;
			Customs.ShutterLook = EMapSurface::PaintGreen;
			Customs.bDoorCanopy = true;
			Customs.DoorAt = 0.5f;
			Customs.Plan = FBuildingSpec::EPlan::CentralHall;
			Customs.Use = FBuildingSpec::EUse::Office;
			Customs.Loot = ELootTier::Good;
			Customs.LootTheme = ELootTheme::Commercial;
			Customs.LootSpotsPerFloor = 2;
			Customs.Seed = 4610;
			Building(Kit, Customs);
		}
		{
			FBuildingSpec Cold;
			Cold.Label = TEXT("Cold store");
			Cold.Center = FVector2D(1530.0, 300.0);
			Cold.Yaw = FaceWest;
			Cold.Width = 2000.f;
			Cold.Depth = 1200.f;
			Cold.FloorHeight = 450.f;
			Cold.Wall = EMapSurface::PaintWhite;
			Cold.Trim = EMapSurface::ConcreteDark;
			Cold.RoofKind = FBuildingSpec::ERoof::Flat;
			Cold.FloorLook = EMapSurface::ConcreteDark;
			Cold.DoorAt = 0.5f;
			Cold.Plan = FBuildingSpec::EPlan::Open;
			Cold.Use = FBuildingSpec::EUse::Store;
			Cold.Loot = ELootTier::Medium;
			Cold.LootTheme = ELootTheme::Warehouse;
			Cold.LootSpotsPerFloor = 3;
			Cold.Seed = 4611;
			Building(Kit, Cold);
		}
		{
			FBuildingSpec Canteen;
			Canteen.Label = TEXT("Dock canteen");
			Canteen.Center = FVector2D(1490.0, 270.0);
			Canteen.Yaw = FaceSouth;
			Canteen.Width = 1200.f;
			Canteen.Depth = 800.f;
			Canteen.FloorHeight = 310.f;
			Canteen.Wall = EMapSurface::TinBlue;
			Canteen.Trim = EMapSurface::PaintWhite;
			Canteen.Roof = EMapSurface::TinGrey;
			Canteen.RoofKind = FBuildingSpec::ERoof::Shed;
			Canteen.bShopFront = true;
			Canteen.Loot = ELootTier::Medium;
			Canteen.LootTheme = ELootTheme::Commercial;
			Canteen.LootSpotsPerFloor = 2;
			Canteen.Seed = 4612;
			Building(Kit, Canteen);
		}
		PipeStack(Kit, FVector2D(1468.0, 300.0), FaceNorth);
		TimberStack(Kit, FVector2D(1505.0, 300.0), FaceNorth);
	}

	/**
	 * Ways out of the water for the walk check: from the middle of every river and channel every 150 m to the land on
	 * each bank, from 25 m out at sea on to the beach every 200 m, and out of every pond (the map has none now), wherever nothing built or
	 * planted stands in the way (so what is checked is the bank itself).
	 */
	void BuildWaterRoutes(FIronveilMapKit& Kit)
	{
		int32 Count = 0;
		int32 NoWayUp = 0;
		auto Playable = [](const FVector2D& P) { return P.X > 15.0 && P.Y > 15.0 && P.X < 1485.0 && P.Y < 1485.0; };
		// Out of the water to dry land; with bClimb, on up the bank to its top (the river's banks are high), and only
		// where the whole bank can be walked up (a bluff is not a way out: there are others along the river).
		auto TryRoute = [&](const FVector2D& InWater, const FVector2D& Out, const TCHAR* What, bool bClimb = false)
		{
			if (!Playable(InWater) || Kit.Geography.SeaDistance(InWater) > 31.0)
			{
				return false;
			}
			FVector2D Shore = InWater;
			int32 Metres = 0;
			while (Kit.Geography.IsWater(Shore, 0.f) && Metres++ < 300)
			{
				Shore += Out;
			}
			if (Metres >= 300)
			{
				return false;
			}
			FVector2D Land = Shore + Out * 6.0;
			if (bClimb)
			{
				FVector2D Up = Shore;
				float Below = Kit.Geography.HeightAt(Up);
				for (int32 Step = 0; Step < 70; ++Step)
				{
					Up += Out;
					const float Height = Kit.Geography.HeightAt(Up);
					if (Step > 6 && Height < Below + 12.f)
					{
						break;
					}
					Below = Height;
				}
				Land = Up + Out * 3.0;
				for (double S = 0.0; S < FVector2D::Distance(Shore, Land); S += 0.5)
				{
					const FVector2D P = Shore + Out * S;
					if (Kit.Geography.SlopeAt(P) > 0.2f || Kit.Geography.HeightAt(P + Out * 0.5) - Kit.Geography.HeightAt(P) > 37.f)
					{
						return false;
					}
				}
			}
			if (!Playable(Land))
			{
				return false;
			}
			const double Length = FVector2D::Distance(InWater, Land);
			for (double S = 0.0; S <= Length; S += 1.0)
			{
				const FVector2D P = InWater + Out * S;
				const FVector2D Side(-Out.Y, Out.X);
				if (!Kit.IsFree(P, 0.5) || Kit.Geography.HeightAt(P) < -200.f || Kit.Geography.HeightAt(P + Side * 3.0) < -200.f || Kit.Geography.HeightAt(P - Side * 3.0) < -200.f)
				{
					return false;
				}
			}
			Kit.Route(FString::Printf(TEXT("%s (%.0f, %.0f): out of the water%s"), What, InWater.X, InWater.Y, bClimb ? TEXT(" and up the bank") : TEXT("")),
				{ Kit.Geography.GroundAt(InWater), Kit.Geography.GroundAt(Shore + Out * 1.5), Kit.Geography.GroundAt(Land) });
			++Count;
			return true;
		};
		for (int32 Way = 0; Way < Kit.Geography.GetWaterways().Num(); ++Way)
		{
			const TArray<FVector3d>& Waterway = Kit.Geography.GetWaterways()[Way];
			// The river (the first waterway) every 100 m, up its high banks; the swamp's channels every 150 m.
			const bool bRiver = Way == 0;
			const double Every = bRiver ? 100.0 : 150.0;
			double Since = Every * 0.5;
			for (int32 Index = 0; Index + 1 < Waterway.Num(); ++Index)
			{
				const FVector2D A(Waterway[Index].X, Waterway[Index].Y);
				const FVector2D B(Waterway[Index + 1].X, Waterway[Index + 1].Y);
				const double Length = FVector2D::Distance(A, B);
				if (Length < 1.0)
				{
					continue;
				}
				const FVector2D Along = (B - A) / Length;
				for (double S = 0.0; S < Length; S += 5.0)
				{
					Since += 5.0;
					const FVector2D Middle = A + Along * S;
					if (Since < Every || !Kit.Geography.IsWater(Middle, -30.f))
					{
						continue;
					}
					Since = 0.0;
					const FVector2D Across(-Along.Y, Along.X);
					for (const double Side : { 1.0, -1.0 })
					{
						// Straight out to this bank, or a little up or down the river where that stretch is a bluff.
						bool bOut = false;
						for (const double Shift : { 0.0, 10.0, -10.0, 20.0, -20.0 })
						{
							if (!bOut)
							{
								bOut = TryRoute(Middle + Along * Shift, Across * Side, bRiver ? TEXT("River") : TEXT("Channel"), bRiver);
							}
						}
						// A ghat's steps (their own route) are a way up too.
						const FVector2D Bank = Middle + Across * Side * FGeo::RiverHalf(Middle.Y);
						const bool bGhat = Kit.GetRoutes().ContainsByPredicate([&](const FIronveilWalkRoute& Route)
						{
							return Route.Name.StartsWith(TEXT("Ghat")) && Route.Points.Num() > 0
								&& FVector2D::Distance(FGeo::FromWorld2D(FVector2D(Route.Points.Last())), Bank) < 25.0;
						});
						if (!bOut && !bGhat && bRiver && Kit.Geography.SeaDistance(Middle) < -40.0)
						{
							++NoWayUp;
							UE_LOG(LogIronveilContent, Display, TEXT("River: no way up the %s bank within 20 m of (%.0f, %.0f)."), Side > 0.0 ? TEXT("east") : TEXT("west"), Middle.X, Middle.Y);
						}
					}
				}
			}
		}
		// The shoreline is sampled every 10 m.
		const TArray<FVector2D> Shoreline = Kit.Geography.GetShoreline();
		for (int32 Index = 1; Index + 1 < Shoreline.Num(); Index += 20)
		{
			const FVector2D Tangent = (Shoreline[Index + 1] - Shoreline[Index - 1]).GetSafeNormal();
			FVector2D Inland(-Tangent.Y, Tangent.X);
			if (Kit.Geography.SeaDistance(Shoreline[Index] + Inland * 5.0) > 0.0)
			{
				Inland = -Inland;
			}
			// Under the high ground the coast is rock falling into the sea, not a beach to walk out on to.
			if (Kit.Geography.IsRockCoast(Shoreline[Index] - Inland * 10.0))
			{
				continue;
			}
			TryRoute(Shoreline[Index] - Inland * 25.0, Inland, TEXT("Beach"));
		}
		for (const FVector3d& Pond : Kit.Geography.GetPonds())
		{
			TryRoute(FVector2D(Pond.X, Pond.Y), FVector2D(1.0, 0.0), TEXT("Pond"));
		}
		UE_LOG(LogIronveilContent, Display, TEXT("%d ways out of the water to walk (%d places on the river with no way up the bank within 20 m)."), Count, NoWayUp);
	}

	/**
	 * Logs what of the open map a player could not deal with: patches of ground too steep to walk up (the character
	 * climbs slopes up to about 45 degrees; a patch beside water is a bank a wader may not get out by), and water
	 * deeper than a player's chest inside the sea barrier, where they would walk along the bottom under the surface.
	 * Every 2 m over the map, outside buildings and roads. A check, which changes nothing.
	 */
	void AuditTerrain(const FIronveilMapKit& Kit)
	{
		// The walkable limit as the geography gives slope (1 - the normal's height): cos(44.76 degrees) = 0.71.
		constexpr float Steepest = 0.29f;
		constexpr float Deepest = 140.f;
		constexpr double Cell = 2.0;
		constexpr int32 Cells = 750;
		struct FPatch { FVector2D Center; int32 Size; bool bBank; };
		// Joins the marked cells into patches, largest first.
		auto Patches = [&](TArray<uint8>& Marked)
		{
			TArray<FPatch> Found;
			TArray<FIntPoint> Stack;
			for (int32 Start = 0; Start < Marked.Num(); ++Start)
			{
				if (Marked[Start] != 1)
				{
					continue;
				}
				FVector2D Sum = FVector2D::ZeroVector;
				int32 Size = 0;
				bool bBank = false;
				Stack.Reset();
				Stack.Add(FIntPoint(Start % Cells, Start / Cells));
				Marked[Start] = 2;
				while (Stack.Num() > 0)
				{
					const FIntPoint Here = Stack.Pop(EAllowShrinking::No);
					const FVector2D P((Here.X + 0.5) * Cell, (Here.Y + 0.5) * Cell);
					Sum += P;
					++Size;
					bBank |= Kit.Geography.IsWater(P + FVector2D(3.0, 0.0), 0.f) || Kit.Geography.IsWater(P - FVector2D(3.0, 0.0), 0.f) ||
						Kit.Geography.IsWater(P + FVector2D(0.0, 3.0), 0.f) || Kit.Geography.IsWater(P - FVector2D(0.0, 3.0), 0.f);
					for (const FIntPoint& Step : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) })
					{
						const FIntPoint Next = Here + Step;
						if (Next.X >= 0 && Next.Y >= 0 && Next.X < Cells && Next.Y < Cells && Marked[Next.Y * Cells + Next.X] == 1)
						{
							Marked[Next.Y * Cells + Next.X] = 2;
							Stack.Add(Next);
						}
					}
				}
				Found.Add({ Sum / Size, Size, bBank });
			}
			Found.Sort([](const FPatch& A, const FPatch& B) { return A.Size > B.Size; });
			return Found;
		};
		TArray<uint8> Steep;
		TArray<uint8> Deep;
		Steep.SetNumZeroed(Cells * Cells);
		Deep.SetNumZeroed(Cells * Cells);
		for (int32 Y = 0; Y < Cells; ++Y)
		{
			for (int32 X = 0; X < Cells; ++X)
			{
				const FVector2D P((X + 0.5) * Cell, (Y + 0.5) * Cell);
				const float Height = Kit.Geography.HeightAt(P);
				if (Height > FGeo::WaterLevel && Kit.Geography.SlopeAt(P) > Steepest && Kit.IsFree(P, 0.0) && Kit.Geography.RoadDistance(P) > 0.5)
				{
					Steep[Y * Cells + X] = 1;
				}
				// Inside the barrier 32 m out at sea (and away from the map's edges, where the land barrier stands).
				if (Height < FGeo::WaterLevel - Deepest && Kit.Geography.SeaDistance(P) < 31.0 && X > 8 && Y > 8 && X < Cells - 8 && Y < Cells - 8)
				{
					Deep[Y * Cells + X] = 1;
				}
			}
		}
		const TArray<FPatch> SteepPatches = Patches(Steep);
		int32 Banks = 0;
		for (const FPatch& Patch : SteepPatches)
		{
			Banks += Patch.bBank ? 1 : 0;
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Terrain: %d patches too steep to walk up (%d of them banks)."), SteepPatches.Num(), Banks);
		for (int32 Index = 0; Index < FMath::Min(SteepPatches.Num(), 40); ++Index)
		{
			const FPatch& Patch = SteepPatches[Index];
			UE_LOG(LogIronveilContent, Display, TEXT("Terrain: steep %s of %d m2 round (%.0f, %.0f)."), Patch.bBank ? TEXT("bank") : TEXT("ground"), Patch.Size * 4, Patch.Center.X, Patch.Center.Y);
		}
		const TArray<FPatch> DeepPatches = Patches(Deep);
		UE_LOG(LogIronveilContent, Display, TEXT("Terrain: %d stretches of water over %.0f cm deep inside the barrier."), DeepPatches.Num(), Deepest);
		for (int32 Index = 0; Index < FMath::Min(DeepPatches.Num(), 30); ++Index)
		{
			const FPatch& Patch = DeepPatches[Index];
			UE_LOG(LogIronveilContent, Display, TEXT("Terrain: deep water of %d m2 round (%.0f, %.0f), %.0f cm deep there."), Patch.Size * 4, Patch.Center.X, Patch.Center.Y,
				FGeo::WaterLevel - Kit.Geography.HeightAt(Patch.Center));
		}
	}

	/** Keeps trees and buildings off the roads and their verges (the markings are in the road material), and off the paths. */
	void ReserveRoads(FIronveilMapKit& Kit)
	{
		// A path only its tread and a hand's breadth beyond (0.4 m): trees, props and grass keep off it, the land either
		// side stays open to them.
		for (const FGeo::FPath& Path : Kit.Geography.GetPaths())
		{
			for (int32 Index = 0; Index + 1 < Path.Points.Num(); ++Index)
			{
				const FVector2D A = Path.Points[Index];
				const FVector2D B = Path.Points[Index + 1];
				const FVector2D Along = (B - A).GetSafeNormal();
				Kit.Reserve((A + B) * 0.5, FVector2D(FVector2D::Distance(A, B) * 0.5, Path.Width * 0.5), FMath::RadiansToDegrees(FMath::Atan2(Along.X, Along.Y)), 0.4);
			}
		}
		for (const FGeo::FRoad& Road : Kit.Geography.GetRoads())
		{
			if (!Road.bPaved)
			{
				continue;
			}
			for (int32 Index = 0; Index + 1 < Road.Points.Num(); ++Index)
			{
				const FVector2D A = Road.Points[Index];
				const FVector2D B = Road.Points[Index + 1];
				const FVector2D Along = (B - A).GetSafeNormal();
				// A verge kept clear along the highway (3 m) and the local roads (2 m); in Old Town only a pavement, the houses
				// fronting the street.
				const FVector2D Middle = (A + B) * 0.5;
				const bool bTownStreet = FGeo::RectangleWeight(Middle, IronveilMapLayout::On(IronveilMapLayout::OldTown, { 1201.0, 1240.0 }), FVector2D(100.0, 92.0), 1.0) > 0.5;
				const double Clearance = bTownStreet || Road.Kind == FGeo::FRoad::EKind::Street ? 1.0 : (Road.Kind == FGeo::FRoad::EKind::Highway ? 3.0 : 2.0);
				Kit.Reserve(Middle, FVector2D(FVector2D::Distance(A, B) * 0.5, Road.Width * 0.5), FMath::RadiansToDegrees(FMath::Atan2(Along.X, Along.Y)), Clearance);
			}
		}
	}

	/**
	 * One of a plant kind's two sizes (the big trees' three designs each come grown and young; the mangrove in two
	 * growths), picked by where it stands (so the scatter's own random sequence is unchanged).
	 */
	EMapMesh PlantVariant(EMapMesh Kind, const FVector2D& P)
	{
		const double Roll = FMath::Frac(FMath::Sin(P.X * 12.9898 + P.Y * 78.233) * 43758.5453);
		switch (Kind)
		{
		case EMapMesh::TreeBroad: return Roll < 0.55 ? EMapMesh::TreeBroad : EMapMesh::TreeBroad2;
		case EMapMesh::TreeRain: return Roll < 0.55 ? EMapMesh::TreeRain : EMapMesh::TreeRain2;
		case EMapMesh::TreeBroad3: return Roll < 0.5 ? EMapMesh::TreeBroad3 : EMapMesh::TreeColumn2;
		case EMapMesh::TallPine: return Roll < 0.5 ? EMapMesh::TallPine : EMapMesh::Fir;
		case EMapMesh::Bush: return Roll < 0.5 ? EMapMesh::Bush : EMapMesh::Bush2;
		case EMapMesh::Mangrove: return Roll < 0.5 ? EMapMesh::Mangrove : EMapMesh::Mangrove2;
		default: return Kind;
		}
	}

	/** On the west island (west of the river), outside the mangroves: where its Japanese garden trees grow. */
	bool IsOnIsland(const FVector2D& P)
	{
		return P.X < FGeo::RiverCenter(P.Y) - 20.0 && P.Y > 440.0;
	}

	/** Inside a place's built-up ground, where the scattered trees and cover stay out (each place plants its own). */
	bool IsInBuiltUpArea(const FVector2D& P)
	{
		using namespace IronveilMapLayout;
		struct FArea { FVector2D Center; FVector2D Half; };
		const FArea Areas[] = {
			{ On(OldTown, { 1201.0, 1240.0 }), { 112.0, 104.0 } },
			{ On(Port, { 1487.0, 296.0 }), { 85.0, 64.0 } },
			{ On(Cantonment, { 450.0, 1373.0 }), { 125.0, 90.0 } },
			{ On(BrickFields, { 520.0, 880.0 }), { 100.0, 70.0 } },
			{ On(ShipYard, { 1215.0, 342.0 }), { 115.0, 115.0 } },
			{ On(Village, { 255.0, 1255.0 }), { 130.0, 100.0 } },
			{ On(Fort, { 1580.0, 1250.0 }), { 66.0, 56.0 } },
			{ PalaceCenter, { 60.0, 53.0 } },
			{ ResortCenter, { 50.0, 85.0 } },
			{ QuarryCenter, { 45.0, 40.0 } },
			{ SignalHillCenter, { 24.0, 19.0 } },
			{ LookoutHillCenter, { 14.0, 12.0 } },
			{ DryHillsideCenter, DryHillsideHalf * 0.85 },
			{ RedbrickLaneCenter, RedbrickLaneHalf },
		};
		for (const FArea& Area : Areas)
		{
			if (FGeo::RectangleWeight(P, Area.Center, Area.Half, 1.0) > 0.5)
			{
				return true;
			}
		}
		return false;
	}

	/**
	 * Which tree a grove by a road grows where it stands (2026-12-21, temperate autumn country): the west island's pines
	 * and garden trees, the tracks' firs, golden slim trees and orange upright trees, tall pines near the sea, and inland
	 * the conifers mixed with the orange, red and green broadleaves.
	 */
	EMapMesh RoadGroveKind(const FGeo::FRoad& Road, const FVector2D& P, double Sea, float Roll)
	{
		if (IsOnIsland(P))
		{
			return Roll < 0.45f ? EMapMesh::Pine : (Roll < 0.75f ? EMapMesh::Cherry : EMapMesh::Maple);
		}
		if (!Road.bPaved)
		{
			return Roll < 0.4f ? EMapMesh::Fir : (Roll < 0.7f ? EMapMesh::TreeBroad3 : EMapMesh::TreeBroad);
		}
		if (Sea > -200.0)
		{
			return Roll < 0.6f ? EMapMesh::TallPine : EMapMesh::TreeBroad;
		}
		return Roll < 0.3f ? EMapMesh::Fir : (Roll < 0.45f ? EMapMesh::TallPine : (Roll < 0.65f ? EMapMesh::TreeBroad : (Roll < 0.82f ? EMapMesh::TreeRain : EMapMesh::TreeBroad3)));
	}

	/**
	 * One grove beside a road, on the side Sign gives (+1 its right, -1 its left): up to Count trees whose crowns meet,
	 * mostly of one kind, the first 9 to 14 m off the tarmac's edge and the rest round it, none nearer the tarmac than
	 * 6 m so no crown hangs over it. Returns how many it planted.
	 */
	int32 PlantRoadGrove(FIronveilMapKit& Kit, FRandomStream& Random, const FGeo::FRoad& Road, const FVector2D& Point, const FVector2D& Along, double Sign, int32 Count)
	{
		const FGeo& Geo = Kit.Geography;
		const FVector2D Side(Along.Y, -Along.X);
		const FVector2D Center = Point + Side * Sign * (Road.Width * 0.5 + Random.FRandRange(9.0, 14.0)) + Along * Random.FRandRange(-4.0, 4.0);
		const float DominantRoll = Random.FRand();
		TArray<FVector2D, TInlineAllocator<4>> Trunks;
		for (int32 Member = 0; Member < Count; ++Member)
		{
			for (int32 Attempt = 0; Attempt < 6; ++Attempt)
			{
				FVector2D P = Center;
				if (!Trunks.IsEmpty())
				{
					const double Angle = Random.FRandRange(0.0, 2.0 * UE_DOUBLE_PI);
					P = Trunks[Random.RandRange(0, Trunks.Num() - 1)] + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Random.FRandRange(7.8, 9.6);
				}
				else if (Attempt > 0)
				{
					P += FVector2D(Random.FRandRange(-3.0, 3.0), Random.FRandRange(-3.0, 3.0));
				}
				const double Sea = Geo.SeaDistance(P);
				const EMapMesh Kind = RoadGroveKind(Road, P, Sea, Random.FRand() < 0.7f ? DominantRoll : Random.FRand());
				const EMapMesh Variant = PlantVariant(FIronveilMapKit::ApprovedPlant(Kind), P);
				const float Scale = Random.FRandRange(0.88f, 1.12f);
				const double Crown = IronveilMapFoliage::CrownRadius(Variant) * Scale;
				if (IsInBuiltUpArea(P) || FGeo::IsPaddy(P) || Geo.IsWater(P, 40.f) || Geo.RiverDistance(P) < 6.0 || Geo.RoadDistance(P) < 6.0 || !Kit.IsFree(P, 2.0)
					|| Geo.SlopeAt(P) > 0.35f || !Kit.ClearOfStructures(P, Crown * 0.8) || !Kit.HasRoomForTree(P, Crown))
				{
					continue;
				}
				Kit.Mesh(Variant, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Geo.GroundAt(P, -15.f), FVector(Scale)), EMapCollision::Block, EMapCull::Tree,
					nullptr, true);
				Kit.Marks.AddDot(P, static_cast<float>(Crown * 0.8), TreeMark);
				Kit.Reserve(P, FVector2D(1.0), 0.f, 1.0);
				Trunks.Add(P);
				break;
			}
		}
		return Trunks.Num();
	}

	/**
	 * Trees by the roads, laid out for play rather than lining them (the user, 2026-12-14: no trees along the whole road;
	 * placed naturally and with purpose): groves of two to four trees whose crowns meet, set back off the verge so the
	 * tarmac stays open to the sky, where a player on the move wants cover. On the inside of a bend, as if the road had
	 * curved round old trees, so the corner is blind; a little short of a junction and of a bridge, cover before the
	 * crossing; and along an open straight one every 60 to 100 m, first one side then the other, so the next is never
	 * more than a short sprint away. An earth track has fewer and smaller ones. None in the built-up places (each plants
	 * its own), on the paddies, in the water or on a steep bank, and none crowding a tree already there.
	 */
	int32 BuildRoadGroves(FIronveilMapKit& Kit)
	{
		// Groves draw from their own sequence, so laying them out again leaves the land's scatter where it is.
		FRandomStream Random(2207);
		// A bend counts when the road turns this much over 15 m either side (radians: about 20 degrees).
		constexpr double BendTurn = 0.35;
		constexpr int32 BendReach = 3;
		int32 Planted = 0;
		int32 Groves = 0;
		for (const FGeo::FRoad& Road : Kit.Geography.GetRoads())
		{
			const TArray<FVector2D>& Points = Road.Points;
			if (Points.Num() < 2 * BendReach + 2)
			{
				continue;
			}
			const bool bTrack = !Road.bPaved;
			auto GroveSize = [&]()
			{
				const float Roll = Random.FRand();
				return bTrack ? (Roll < 0.5f ? 1 : 2) : (Roll < 0.35f ? 2 : (Roll < 0.8f ? 3 : 4));
			};
			auto NextGap = [&]() { return bTrack ? Random.FRandRange(90.0, 140.0) : Random.FRandRange(60.0, 100.0); };
			TArray<double> Along;
			Along.Add(0.0);
			for (int32 Index = 1; Index < Points.Num(); ++Index)
			{
				Along.Add(Along.Last() + FVector2D::Distance(Points[Index - 1], Points[Index]));
			}
			const double Length = Along.Last();
			// A grove a little way in from a junction or a bridge at either end; the first one along an open stretch
			// otherwise comes a full gap in.
			const bool bCoverStart = Road.Start.Kind == FGeo::FRoad::EEnd::Join || Road.Start.Kind == FGeo::FRoad::EEnd::Bridge;
			const bool bCoverEnd = Road.End.Kind == FGeo::FRoad::EEnd::Join || Road.End.Kind == FGeo::FRoad::EEnd::Bridge;
			double Gap = NextGap();
			double LastGrove = bCoverStart ? 25.0 - Gap : 0.0;
			double LastSign = Random.FRand() < 0.5f ? -1.0 : 1.0;
			bool bEndCovered = !bCoverEnd;
			auto TurnAt = [&](int32 Index)
			{
				if (Index < BendReach || Index + BendReach >= Points.Num())
				{
					return 0.0;
				}
				const FVector2D In = (Points[Index] - Points[Index - BendReach]).GetSafeNormal();
				const FVector2D Out = (Points[Index + BendReach] - Points[Index]).GetSafeNormal();
				return FMath::Atan2(In.X * Out.Y - In.Y * Out.X, FVector2D::DotProduct(In, Out));
			};
			for (int32 Index = BendReach; Index + BendReach < Points.Num(); ++Index)
			{
				const double S = Along[Index];
				const double Turn = TurnAt(Index);
				const bool bBendPeak = FMath::Abs(Turn) > BendTurn && FMath::Abs(Turn) >= FMath::Abs(TurnAt(Index - 1)) && FMath::Abs(Turn) >= FMath::Abs(TurnAt(Index + 1));
				double Sign = 0.0;
				if (!bEndCovered && S >= Length - 28.0)
				{
					// Short of the far junction or bridge, unless a grove already stands near it.
					bEndCovered = S - LastGrove < 30.0;
					Sign = bEndCovered ? 0.0 : -LastSign;
				}
				else if (bBendPeak && S - LastGrove >= 40.0 && S < Length - 15.0)
				{
					// The inside of the bend: a left turn has it on the left.
					Sign = Turn > 0.0 ? -1.0 : 1.0;
				}
				else if (S - LastGrove >= Gap && S < Length - 30.0)
				{
					Sign = Random.FRand() < 0.8f ? -LastSign : LastSign;
				}
				const FVector2D Direction = (Points[Index + BendReach] - Points[Index - BendReach]).GetSafeNormal();
				if (Sign == 0.0 || Direction.IsNearlyZero())
				{
					continue;
				}
				const int32 Count = PlantRoadGrove(Kit, Random, Road, Points[Index], Direction, Sign, GroveSize());
				if (Count > 0)
				{
					Planted += Count;
					++Groves;
					LastGrove = S;
					LastSign = Sign;
					Gap = NextGap();
					bEndCovered = bEndCovered || S >= Length - 28.0;
				}
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Road groves: %d trees in %d groves, at bends, junctions, bridge approaches and along the open straights."), Planted, Groves);
		return Planted;
	}

	/**
	 * Every road end to end as walk routes along its middle (a point every 10 m or so, on its surface), so the walk check
	 * runs each one as a player would: never held up by a lip, a kink or a step anywhere along it, at its ends or where
	 * it meets another. What stands on a road on purpose and keeps its ground (abandoned traffic, a checkpoint's
	 * barriers) splits it into stretches, walked on either side; it stops 3 m short of a yard's gate at a pad end.
	 */
	void BuildRoadRoutes(FIronveilMapKit& Kit)
	{
		const TArray<FGeo::FRoad>& Roads = Kit.Geography.GetRoads();
		static const TCHAR* const Kinds[] = { TEXT("highway"), TEXT("local road"), TEXT("street"), TEXT("track") };
		int32 Stretches = 0;
		double Walked = 0.0;
		double Total = 0.0;
		TArray<FString> Blocked;
		for (int32 Index = 0; Index < Roads.Num(); ++Index)
		{
			const FGeo::FRoad& Road = Roads[Index];
			if (Road.Points.Num() < 2)
			{
				continue;
			}
			TArray<double> Along;
			Along.Add(0.0);
			for (int32 Point = 1; Point < Road.Points.Num(); ++Point)
			{
				Along.Add(Along.Last() + FVector2D::Distance(Road.Points[Point - 1], Road.Points[Point]));
			}
			auto PointAt = [&](double S)
			{
				int32 Segment = 0;
				while (Segment + 2 < Road.Points.Num() && Along[Segment + 1] < S)
				{
					++Segment;
				}
				const double T = FMath::Clamp((S - Along[Segment]) / FMath::Max(Along[Segment + 1] - Along[Segment], 1.0e-6), 0.0, 1.0);
				return FMath::Lerp(Road.Points[Segment], Road.Points[Segment + 1], T);
			};
			const int32 Kind = FMath::Clamp(static_cast<int32>(Road.Kind), 0, static_cast<int32>(UE_ARRAY_COUNT(Kinds)) - 1);
			const double From = Road.Start.Kind == FGeo::FRoad::EEnd::Pad ? 3.0 : 0.0;
			const double To = Along.Last() - (Road.End.Kind == FGeo::FRoad::EEnd::Pad ? 3.0 : 0.0);
			TArray<FVector> Points;
			int32 Stretch = 0;
			double LastAdded = -1.0e9;
			bool bHaveFree = false;
			FVector LastFree = FVector::ZeroVector;
			auto Flush = [&]()
			{
				if (bHaveFree && (Points.IsEmpty() || !Points.Last().Equals(LastFree, 1.0)))
				{
					Points.Add(LastFree);
				}
				if (Points.Num() >= 2)
				{
					Kit.Route(FString::Printf(TEXT("Road %d (%s, %.1f m wide), stretch %d"), Index, Road.bPaved ? Kinds[Kind] : TEXT("track"), Road.Width, ++Stretch), MoveTemp(Points));
					++Stretches;
				}
				Points.Reset();
				bHaveFree = false;
				LastAdded = -1.0e9;
			};
			for (double S = From; S <= To + 0.01; S += 1.0)
			{
				const FVector2D P = PointAt(FMath::Min(S, To));
				Total += 1.0;
				if (Kit.IsRoadObstacle(P, 0.8))
				{
					if (bHaveFree)
					{
						const FVector2D World = FGeo::ToWorld2D(P);
						Blocked.Add(FString::Printf(TEXT("road %d at world (%.0f, %.0f)"), Index, World.X, World.Y));
					}
					Flush();
					continue;
				}
				Walked += 1.0;
				LastFree = Kit.Geography.GroundAt(P);
				bHaveFree = true;
				if (S - LastAdded >= 10.0)
				{
					Points.Add(LastFree);
					LastAdded = S;
				}
			}
			Flush();
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Road walks: %d stretches over %.0f of %.0f m of road; it stands on the road at %d places: %s."), Stretches, Walked, Total, Blocked.Num(),
			*FString::Join(Blocked, TEXT(", ")));
	}

	/**
	 * Every path end to end as a walk route (a point every 7.5 m on the ground: a path's ribbon has no collision, so the
	 * terrain it lies on is what is walked), and every metre of it checked against the structures' footprints so nothing
	 * built across a path goes unnoticed; a yard's own buildings are left out over the last 3 m at a pad.
	 */
	void BuildPathRoutes(FIronveilMapKit& Kit)
	{
		const TArray<FGeo::FPath>& Paths = Kit.Geography.GetPaths();
		double Total = 0.0;
		int32 BlockedPaths = 0;
		for (int32 Index = 0; Index < Paths.Num(); ++Index)
		{
			const FGeo::FPath& Path = Paths[Index];
			if (Path.Points.Num() < 2)
			{
				continue;
			}
			double Length = 0.0;
			for (int32 Point = 1; Point < Path.Points.Num(); ++Point)
			{
				Length += FVector2D::Distance(Path.Points[Point - 1], Path.Points[Point]);
			}
			const double CheckFrom = Path.Start.Kind == FGeo::FRoad::EEnd::Pad ? 3.0 : 0.0;
			const double CheckTo = Length - (Path.End.Kind == FGeo::FRoad::EEnd::Pad ? 3.0 : 0.0);
			TArray<FVector> Points;
			int32 Hits = 0;
			FVector2D FirstHit = FVector2D::ZeroVector;
			double S = 0.0;
			for (int32 Point = 0; Point + 1 < Path.Points.Num(); ++Point)
			{
				const FVector2D A = Path.Points[Point];
				const FVector2D B = Path.Points[Point + 1];
				const double Stretch = FVector2D::Distance(A, B);
				for (double Into = 0.0; Into < Stretch; Into += 1.0)
				{
					const FVector2D P = FMath::Lerp(A, B, Into / FMath::Max(Stretch, 0.01));
					if (S + Into >= CheckFrom && S + Into <= CheckTo && !Kit.ClearOfStructures(P, 0.4) && Hits++ == 0)
					{
						FirstHit = P;
					}
				}
				if (Point % 3 == 0)
				{
					Points.Add(Kit.Geography.GroundAt(A));
				}
				S += Stretch;
			}
			Points.Add(Kit.Geography.GroundAt(Path.Points.Last()));
			if (Hits > 0)
			{
				++BlockedPaths;
				UE_LOG(LogIronveilContent, Warning, TEXT("Path blocked: path %d has something built across it at %d places, the first at (%.1f, %.1f)."), Index, Hits, FirstHit.X,
					FirstHit.Y);
			}
			Total += Length;
			Kit.Route(FString::Printf(TEXT("Path %d (%.1f m wide)"), Index, Path.Width), MoveTemp(Points));
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Path walks: %d paths over %.0f m, %d blocked."), Paths.Num(), Total, BlockedPaths);
	}

	/**
	 * One or two smaller stones broken off beside a hillside rock (Scale its size) and half sunk into the slope, where the
	 * ground is free: an outcrop reads as a group, not one stone set down (2026-12-14). Drawn from where it stands, so the
	 * scatter's own draws, and every tree after it, stay where they were.
	 */
	void RockSatellites(FIronveilMapKit& Kit, const FVector2D& P, float Scale)
	{
		FRandomStream Stones(FMath::FloorToInt32(P.X * 73.0) * 7919 + FMath::FloorToInt32(P.Y * 31.0));
		const int32 Count = Stones.RandRange(1, 2);
		const float Turn = Stones.FRandRange(0.f, 360.f);
		for (int32 Stone = 0; Stone < Count; ++Stone)
		{
			const double Angle = FMath::DegreesToRadians(Turn + Stone * 130.0 + Stones.FRandRange(-25.0, 25.0));
			const FVector2D Spot = P + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * (Stones.FRandRange(1.6, 2.4) * Scale);
			const EMapMesh Kind = Stones.FRand() < 0.6f ? EMapMesh::RockSlab : EMapMesh::Rock;
			const float Size = Scale * Stones.FRandRange(0.3f, 0.5f);
			const FRotator Turned(Stones.FRandRange(-12.f, 12.f), Stones.FRandRange(0.f, 360.f), Stones.FRandRange(-10.f, 10.f));
			const float Squash = Stones.FRandRange(0.75f, 1.f);
			if (Kit.Geography.RoadDistance(Spot) < 3.0 || Kit.Geography.IsWater(Spot, 20.f) || !Kit.IsFree(Spot, 0.8))
			{
				continue;
			}
			Kit.Mesh(Kind, FTransform(Turned, Kit.Geography.GroundAt(Spot, -20.f * Size), FVector(Size, Size, Size * Squash)), EMapCollision::Block, EMapCull::Small);
		}
	}

	/**
	 * The reference's close conifer woods (2026-12-21 review 1: the map had copses but no closed stand anywhere): five
	 * stands of fir with a few tall pines and a dead snag, 60 to 75 m across, their crowns closing overhead, two up the
	 * ridge and the rest at the island's wild edge, well away from the roads and every place, so there is somewhere to move
	 * through unseen and fight at close range, unlike the open copses. Their edges are ragged, not round; trunks about
	 * 6 m apart, so a player still runs between them. Planted before the rest of the land's trees, which keep clear.
	 */
	int32 BuildConiferStands(FIronveilMapKit& Kit)
	{
		const FGeo& Geo = Kit.Geography;
		struct FCandidate
		{
			FVector2D Center;
			bool bRidge;
			float Order;
		};
		TArray<FCandidate> Candidates;
		for (double Y = 60.0; Y < FGeo::MapSize - 60.0; Y += 20.0)
		{
			for (double X = 60.0; X < FGeo::MapSize - 60.0; X += 20.0)
			{
				const FVector2D P(X, Y);
				const float Height = Geo.HeightAt(P);
				const double Sea = Geo.SeaDistance(P);
				const bool bRidge = Height > 3200.f;
				const bool bEdge = Sea > -260.0 && Sea < -110.0 && Height > 300.f;
				if ((!bRidge && !bEdge) || IsInBuiltUpArea(P) || IsOnIsland(P) || FGeo::SwampWeight(P, 15.0) > 0.1 || Geo.RoadDistance(P) < 40.0
					|| Geo.RiverDistance(P) < 40.0 || !Kit.IsFree(P, 45.0) || Geo.SlopeAt(P) > 0.3f)
				{
					continue;
				}
				Candidates.Add({ P, bRidge, static_cast<float>(FMath::Frac(FMath::Sin(X * 12.9898 + Y * 78.233) * 43758.5453)) });
			}
		}
		Candidates.Sort([](const FCandidate& A, const FCandidate& B) { return A.Order < B.Order; });
		// Five woods, each big enough to fight through (60 to 75 m across), far enough apart that open ground lies between.
		constexpr int32 MaxStands = 5;
		constexpr double StandsApart = 200.0;
		TArray<FCandidate> Chosen;
		// Two up the ridge first, then the island's edge, then wherever is left.
		for (const int32 Pass : { 0, 1, 2 })
		{
			for (const FCandidate& Candidate : Candidates)
			{
				const bool bWanted = Pass == 2 || (Pass == 0) == Candidate.bRidge;
				const bool bApart = Algo::NoneOf(Chosen, [&](const FCandidate& Other) { return FVector2D::Distance(Other.Center, Candidate.Center) < StandsApart; });
				if (Chosen.Num() < MaxStands && bWanted && bApart && (Pass > 0 || Chosen.Num() < 2))
				{
					Chosen.Add(Candidate);
				}
			}
		}
		FRandomStream Random(2231);
		int32 Planted = 0;
		for (const FCandidate& Stand : Chosen)
		{
			const double Radius = 28.0 + 10.0 * Random.FRand();
			const float Seed = Random.FRandRange(0.f, 100.f);
			int32 InStand = 0;
			constexpr double Spacing = 6.0;
			for (double DY = -Radius * 1.3; DY <= Radius * 1.3; DY += Spacing)
			{
				for (double DX = -Radius * 1.3; DX <= Radius * 1.3; DX += Spacing)
				{
					const FVector2D P = Stand.Center + FVector2D(DX + Random.FRandRange(-1.8, 1.8), DY + Random.FRandRange(-1.8, 1.8));
					const double Roll = Random.FRand();
					const float Scale = Random.FRandRange(0.85f, 1.15f);
					// A ragged edge: the stand's reach varies round it and is broken by small bays.
					const FVector2D Offset = P - Stand.Center;
					const float Reach = 0.8f + 0.35f * FMath::PerlinNoise2D(FVector2D(Offset.X / 14.0 + Seed, Offset.Y / 14.0 - Seed));
					if (Offset.Size() > Radius * Reach)
					{
						continue;
					}
					const float Height = Geo.HeightAt(P);
					if (Height < 100.f || Geo.RoadDistance(P) < 4.0 || !Kit.IsFree(P, 2.0) || Geo.SlopeAt(P) > 0.45f)
					{
						continue;
					}
					const EMapMesh Kind = Roll < 0.82 ? EMapMesh::Fir : (Roll < 0.95 ? EMapMesh::TallPine : EMapMesh::Snag);
					const EMapMesh Variant = PlantVariant(Kind, P);
					const double Crown = IronveilMapFoliage::CrownRadius(Variant) * Scale;
					if (!Kit.ClearOfStructures(P, Crown * 0.8) || !Kit.HasRoomForTree(P, Crown, 5.0))
					{
						continue;
					}
					Kit.Mesh(Variant, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), FVector(FGeo::ToWorld2D(P), Height - 15.f), FVector(Scale)), EMapCollision::Block,
						EMapCull::Tree, nullptr, true);
					Kit.Marks.AddDot(P, static_cast<float>(Crown * 0.8), TreeMark);
					++InStand;
				}
			}
			UE_LOG(LogIronveilContent, Display, TEXT("Foliage|Conifer stand|%.0f|%.0f|%s|%d trees"), Stand.Center.X, Stand.Center.Y, Stand.bRidge ? TEXT("ridge") : TEXT("edge"), InStand);
			Planted += InStand;
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Conifer stands: %d trees in %d stands (%d places they could stand)."), Planted, Chosen.Num(), Candidates.Num());
		return Planted;
	}

	/**
	 * Trees, palms, bamboo, mangroves, bushes and rocks over the open land, by region. Woods are laid out for play, not as
	 * a carpet: copses of three to six trees whose crowns meet (a noise at about 32 m, a quarter of a wood's ground), open
	 * ground between them with a lone tree or a bush, so there is cover to fight from, sight lines and ground to cross
	 * under fire; open country has small groves with open fields between them. The groves by the roads come first.
	 * Every tree keeps at least FIronveilMapKit::MinTreeGap from the next (more between big crowns). Fewer overlapping
	 * leaf cards also keeps phones fast.
	 */
	void BuildFoliage(FIronveilMapKit& Kit)
	{
		FRandomStream Random(2201);
		const int32 TreesBefore = Kit.TreeCount();
		const int32 Roadside = BuildRoadGroves(Kit);
		BuildConiferStands(Kit);
		int32 Placed = 0;
		int32 Crowded = 0;
		const FGeo& Geo = Kit.Geography;
		for (double Y = 4.0; Y < FGeo::MapSize - 4.0; Y += 8.0)
		{
			for (double X = 4.0; X < FGeo::MapSize - 4.0; X += 8.0)
			{
				const FVector2D P(X + Random.FRandRange(-3.5, 3.5), Y + Random.FRandRange(-3.5, 3.5));
				const double Roll = Random.FRand();
				const float Height = Geo.HeightAt(P);
				const bool bMangroves = FGeo::SwampWeight(P, 15.0) > 0.5;
				if ((Height < 25.f && !bMangroves) || Height < -60.f || Geo.RoadDistance(P) < 3.5 || !Kit.IsFree(P, 2.0) || Geo.SlopeAt(P) > 0.45f)
				{
					continue;
				}
				using namespace IronveilMapLayout;
				const FVector2D TeaMin = On(TeaGardens, { 1360.0, 1600.0 });
				const FVector2D TeaMax = On(TeaGardens, { 1490.0, 1800.0 });
				const bool bTea = P.X > TeaMin.X && P.X < TeaMax.X && P.Y > TeaMin.Y && P.Y < TeaMax.Y;
				const bool bTown = IsInBuiltUpArea(P);
				if (bTea || bTown)
				{
					continue;
				}
				using IronveilMapLayout::On;
				const bool bVillage = FGeo::RectangleWeight(P, On(IronveilMapLayout::Village, FVector2D(255.0, 1255.0)), FVector2D(160.0, 135.0), 20.0) > 0.5;
				const double Sea = Geo.SeaDistance(P);
				const double River = Geo.RiverDistance(P);
				const float Patch = FMath::PerlinNoise2D(FVector2D(P.X / 160.0, P.Y / 160.0));
				// The copses in every wood, and the open ground between them.
				const float Copse = FMath::PerlinNoise2D(FVector2D(P.X / 32.0 + 31.7, P.Y / 32.0 - 12.9));
				const bool bClearing = Copse < 0.15f;
				// The groves and copses of the lowland woods, the hills and the open country: twice the copse noise's size,
				// so each peak holds a group of three to six trees whose crowns meet, not one tree on its own.
				const float Grove = FMath::PerlinNoise2D(FVector2D(P.X / 64.0 - 7.3, P.Y / 64.0 + 21.1));
				// The high ground (the eastern ridge and the north-east summit, above 32 m): its woods thin toward the tops,
				// outcrops on the slopes.
				const bool bMountain = Height > 3200.f;

				EMapMesh Kind = EMapMesh::Count;
				float Scale = Random.FRandRange(0.92f, 1.15f);
				const bool bSlope = Geo.SlopeAt(P) > 0.1f;
				if ((bSlope || bMountain) && !bVillage && Roll > 0.93)
				{
					// Outcrops break through the turf on the hillsides.
					Kind = EMapMesh::Rock;
					Scale = Random.FRandRange(0.8f, 2.2f);
				}
				else if (bMangroves)
				{
					// The forest on the mud as close groves where the grove noise peaks, a lone tree now and then on the open
					// mud between them (2026-12-14: the user found too many trees round the jetty, and an even sprinkle reads
					// as dots, not a forest), none on the bare mudflat between it and the sea; the mangroves 0.95 to 1.35
					// times their size (the same draw, stretched).
					Kind = IsMangroveForest(Kit, P) && Roll < (Grove > 0.15f ? 0.95 : (Grove > 0.f ? 0.1 : 0.0)) ? EMapMesh::Mangrove : EMapMesh::Count;
					Scale = 0.95f + (Scale - 0.92f) * (0.4f / 0.23f);
				}
				else if (IsOnIsland(P))
				{
					// The west island: pines along the beach and its bluffs, groves inland (each kind as it is approved).
					if (Sea > -70.0)
					{
						Kind = Roll < 0.12 ? EMapMesh::Pine : (Roll < 0.17 ? EMapMesh::Bush : EMapMesh::Count);
					}
					else if (Patch > 0.05f && !bClearing)
					{
						Kind = Roll < 0.15 ? EMapMesh::Cherry : (Roll < 0.27 ? EMapMesh::Maple : (Roll < 0.38 ? EMapMesh::Pine : (Roll < 0.45 ? EMapMesh::Bush : EMapMesh::Count)));
					}
					else
					{
						Kind = Roll < 0.02 ? EMapMesh::Cherry : (Roll < 0.04 ? EMapMesh::Pine : (Roll < 0.05 ? EMapMesh::Maple : (Roll < 0.09 ? EMapMesh::Bush : EMapMesh::Count)));
					}
				}
				else if (bMountain)
				{
					// Conifer woods up the hills, firs and tall pines with a golden slim tree or an orange upright one among
					// them, in close copses, a lone pine or a dead snag now and then on the open slopes between (2026-12-14: an
					// even sprinkle of trees read as dots, not copses; 2026-12-21: the reference's dark hillside conifers).
					Kind = Grove > 0.3f ? (Roll < 0.34 ? EMapMesh::Fir : (Roll < 0.56 ? EMapMesh::TallPine : (Roll < 0.68 ? EMapMesh::TreeBroad3 : (Roll < 0.8 ? EMapMesh::TreeBroad : EMapMesh::Count))))
						: (Roll < 0.01 ? EMapMesh::TallPine : (Roll < 0.016 ? EMapMesh::Snag : EMapMesh::Count));
				}
				else if (bVillage)
				{
					// Round the homesteads: a fir, golden slim trees, tall pines and orange upright trees, now and then an old
					// dead snag.
					Kind = Roll < 0.05 ? EMapMesh::Fir
						: (Roll < 0.09 ? EMapMesh::TreeBroad3 : (Roll < 0.14 ? EMapMesh::TallPine : (Roll < 0.19 ? EMapMesh::TreeBroad : (Roll < 0.205 ? EMapMesh::Snag : EMapMesh::Count))));
				}
				else if (Sea > -120.0)
				{
					// Tall pines along the beaches; none on the Sundarbans' shore, bare mud between its forest and the sea.
					Kind = FGeo::IsMangroveCoast(P) ? EMapMesh::Count : (Roll < 0.1 ? EMapMesh::TallPine : (Roll < 0.15 ? EMapMesh::Bush : EMapMesh::Count));
				}
				else if (River < 30.0)
				{
					Kind = Roll < 0.05 ? EMapMesh::Fir : (Roll < 0.11 ? EMapMesh::TreeBroad3 : (Roll < 0.15 ? EMapMesh::TreeBroad : (Roll < 0.21 ? EMapMesh::Bush : EMapMesh::Count)));
				}
				else if (Patch > 0.15f)
				{
					// The lowland woods: close copses where the copse noise peaks, their crowns meeting, and a lone tree now
					// and then on the open ground between (2026-12-14: an even sprinkle of trees read as dots, not woods).
					// 2026-12-21: mixed woods, the dark conifers among the autumn broadleaves.
					Kind = Grove > 0.3f ? (Roll < 0.24 ? EMapMesh::Fir : (Roll < 0.38 ? EMapMesh::TallPine : (Roll < 0.54 ? EMapMesh::TreeBroad : (Roll < 0.68 ? EMapMesh::TreeRain : (Roll < 0.8 ? EMapMesh::TreeBroad3 : EMapMesh::Count)))))
						: (Roll < 0.008 ? EMapMesh::TreeRain : (Roll < 0.012 ? EMapMesh::Snag : EMapMesh::Count));
				}
				else
				{
					// Open country: a small grove where the copse noise peaks, now and then a lone spreading tree, the fields
					// between them left open (the user, 2026-12-14: trees placed naturally, not dotted evenly over the land).
					Kind = Grove > 0.41f ? (Roll < 0.18 ? EMapMesh::Fir : (Roll < 0.36 ? EMapMesh::TreeBroad : (Roll < 0.54 ? EMapMesh::TreeRain : (Roll < 0.7 ? EMapMesh::TreeBroad3 : EMapMesh::Count))))
						: (Roll < 0.004 ? EMapMesh::TreeRain : (Roll < 0.007 ? EMapMesh::Snag : EMapMesh::Count));
				}
				// The map's few bushes stand in its places. The wild land grows the approved trees, two in three of what it
				// would, so the woods are copses with open ground between them (2026-11-13: a little more than half, so open
				// country has trees to run between); none stands in the swamp's water.
				Kind = FIronveilMapKit::ApprovedPlant(Kind);
				if (Kind == EMapMesh::Count || Kind == EMapMesh::Bush || (Kind != EMapMesh::Rock && Random.FRand() < 0.32f) || (bMangroves && Height < 10.f))
				{
					continue;
				}
				const bool bTree = Kind != EMapMesh::Rock;
				const bool bSolid = bTree || Kind == EMapMesh::Rock;
				const EMapMesh Variant = PlantVariant(FIronveilMapKit::ApprovedPlant(Kind), P);
				if (bTree && !Kit.ClearOfStructures(P, IronveilMapFoliage::CrownRadius(Variant) * Scale * 0.8))
				{
					continue;
				}
				// A mangrove grove's small crowns close up, 5.5 m trunk to trunk.
				if (bTree && !Kit.HasRoomForTree(P, IronveilMapFoliage::CrownRadius(Variant) * Scale, Kind == EMapMesh::Mangrove ? 5.5 : FIronveilMapKit::MinTreeGap))
				{
					++Crowded;
					continue;
				}
				const FVector Base(FGeo::ToWorld2D(P), Height - 15.f);
				const float PlantYaw = Random.FRandRange(0.f, 360.f);
				// A mangrove leans up to 4 degrees on the soft mud, its own way (from where it stands, so it takes no draw of
				// its own), over its roots laid on the mud.
				const bool bMangroveTree = Kind == EMapMesh::Mangrove;
				const float LeanPitch = static_cast<float>(FMath::Frac(FMath::Sin(P.X * 39.346 + P.Y * 11.135) * 24634.6345) * 8.0 - 4.0);
				const float LeanRoll = static_cast<float>(FMath::Frac(FMath::Sin(P.X * 73.156 + P.Y * 52.235) * 13758.5453) * 8.0 - 4.0);
				const FRotator Turn = bMangroveTree ? FRotator(LeanPitch, PlantYaw, LeanRoll) : FRotator(0.f, PlantYaw, 0.f);
				Kit.Mesh(Variant, FTransform(Turn, Base, FVector(Scale)), bSolid ? EMapCollision::Block : EMapCollision::None, bTree ? EMapCull::Tree : EMapCull::Small, nullptr,
					bTree);
				if (bMangroveTree)
				{
					Kit.Mesh(EMapMesh::MangroveRoots, FTransform(FRotator(0.f, PlantYaw, 0.f), FVector(FGeo::ToWorld2D(P), Height), FVector(Scale)), EMapCollision::None, EMapCull::Small,
						nullptr, false);
				}
				if (Kind == EMapMesh::Rock)
				{
					RockSatellites(Kit, P, Scale);
				}
				const float Crown = bTree ? static_cast<float>(IronveilMapFoliage::CrownRadius(Variant) * 0.8) : (Kind == EMapMesh::Rock ? 1.5f : 1.2f);
				Kit.Marks.AddDot(P, Crown * Scale, Kind == EMapMesh::Rock ? FLinearColor(0.5f, 0.5f, 0.48f) : TreeMark);
				++Placed;
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Foliage: %d trees planted by the places, %d along the roads, %d plants and rocks over the land (%d trees left out, too close to another); %d trees in all."),
			TreesBefore, Roadside, Placed, Crowded, Kit.TreeCount());
	}

	/** Invisible walls 32 m out to sea all round the island's shore. */
	void BuildBarrier(FIronveilMapKit& Kit)
	{
		const TArray<FVector2D> Shore = Kit.Geography.GetShoreline();
		auto Seaward = [&](const FVector2D& P)
		{
			const double Step = 2.0;
			const FVector2D Gradient(Kit.Geography.SeaDistance(P + FVector2D(Step, 0.0)) - Kit.Geography.SeaDistance(P - FVector2D(Step, 0.0)),
				Kit.Geography.SeaDistance(P + FVector2D(0.0, Step)) - Kit.Geography.SeaDistance(P - FVector2D(0.0, Step)));
			return Gradient.GetSafeNormal();
		};
		auto Barrier = [&](const FVector2D& A, const FVector2D& B)
		{
			const double Length = FVector2D::Distance(A, B);
			if (Length < 0.1)
			{
				return;
			}
			const FVector2D Along = (B - A) / Length;
			const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Along.X, Along.Y));
			const FVector2D World = FGeo::ToWorld2D((A + B) * 0.5);
			Kit.Box(EMapSurface::Concrete, FVector(World.X, World.Y, 2000.f), FVector(Length * 100.0 + 150.0, 150.f, 6000.f), FQuat(FVector::UpVector, FMath::DegreesToRadians(Yaw)), EMapCollision::Invisible, EMapCull::Never);
		};
		// At the port's quay the water is deep at once, so the barrier stands right at its edge.
		auto Offshore = [&](const FVector2D& P) { return P + Seaward(P) * ((P.X > 1040.0 && P.X < 1215.0 && P.Y < 200.0) ? 1.5 : 32.0); };
		for (int32 Index = 0; Index + 1 < Shore.Num(); ++Index)
		{
			Barrier(Offshore(Shore[Index]), Offshore(Shore[Index + 1]));
		}
	}

	void BuildSpawns(FIronveilMapKit& Kit)
	{
		// Free-for-all: one in each 250 m square of the map that has open dry ground, at least 150 m from the others,
		// so nobody starts beside an enemy (the battle royale's plane will replace these).
		FRandomStream Random(5000);
		TArray<FVector2D> Taken;
		constexpr double Cell = 200.0;
		const int32 Cells = FMath::FloorToInt(FGeo::MapSize / Cell);
		for (int32 CellY = 0; CellY < Cells; ++CellY)
		{
			for (int32 CellX = 0; CellX < Cells; ++CellX)
			{
				const FVector2D Middle((CellX + 0.5) * Cell + (FGeo::MapSize - Cells * Cell) * 0.5, (CellY + 0.5) * Cell + (FGeo::MapSize - Cells * Cell) * 0.5);
				FVector2D Spot;
				if (!FindOpenSpot(Kit, Middle, 85.0, Random, Spot) || Spot.X < 60.0 || Spot.Y < 150.0 || Spot.X > FGeo::MapSize - 60.0 || Spot.Y > FGeo::MapSize - 60.0
					|| Kit.Geography.SeaDistance(Spot) > -40.0)
				{
					continue;
				}
				bool bFar = true;
				for (const FVector2D& Other : Taken)
				{
					bFar &= FVector2D::Distance(Spot, Other) > 130.0;
				}
				if (bFar)
				{
					Taken.Add(Spot);
					Kit.Spawn(Kit.Geography.GroundAt(Spot), Random.FRandRange(-180.f, 180.f), FreeForAllTag);
				}
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Free-for-all spawns: %d."), Taken.Num());
		using namespace IronveilMapLayout;
		const FVector2D Places[] = { On(Village, { 255.0, 1230.0 }), On(Cantonment, { 450.0, 1373.0 }), On(BrickFields, { 520.0, 880.0 }), On(Sundarbans, { 396.0, 600.0 }),
			On(TeaGardens, { 1420.0, 1640.0 }), On(OldTown, { 1201.0, 1240.0 }), On(Port, { 1487.0, 300.0 }), On(ShipYard, { 1215.0, 420.0 }), { 460.0, 900.0 },
			{ 1100.0, 1015.0 }, PalaceCenter + FVector2D(-25.0, -35.0), ResortCenter + FVector2D(35.0, 0.0) };
		// Teams: the brick fields in the south-west, Old Town in the east.
		AddSpawns(Kit, On(BrickFields, { 520.0, 880.0 }), 45.0, 8, TeamATag, 5100);
		AddSpawns(Kit, On(OldTown, { 1150.0, 1150.0 }), 40.0, 8, TeamBTag, 5101);
		// Co-op: the players in the village, the bots spread over the places.
		AddSpawns(Kit, On(Village, { 262.0, 1205.0 }), 20.0, 2, PlayerTag, 5200);
		for (int32 Index = 1; Index < UE_ARRAY_COUNT(Places); ++Index)
		{
			AddSpawns(Kit, Places[Index], 60.0, 1, BotTag, 5300 + Index);
		}
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Cover clutter (2026-12-21 reference review 1, gap 8): the odds and ends of a worked countryside, where they would
	// be and where a fight needs them.

	/** Map metres along a yaw (a part's local X), as the kit lays footprints. */
	FVector2D ClutterAxis(float Yaw)
	{
		const double Radians = FMath::DegreesToRadians(Yaw);
		return FVector2D(FMath::Sin(Radians), FMath::Cos(Radians));
	}

	/** The yaw that turns a part's local X to run along Direction (map metres). */
	float ClutterYaw(const FVector2D& Direction)
	{
		return static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Direction.X, Direction.Y)));
	}

	/** Where a part's local +Y points on the map at Yaw (the map's axes are the world's swapped, so not ClutterAxis turned left). */
	FVector2D ClutterSide(float Yaw)
	{
		const FVector2D Axis = ClutterAxis(Yaw);
		return FVector2D(Axis.Y, -Axis.X);
	}

	/** Whether a walk route passes within Reach metres of P (map metres): clutter must never stand in a player's way in. */
	bool NearWalkRoute(const FIronveilMapKit& Kit, const FVector2D& P, double Reach)
	{
		const FVector2D World = FIronveilMapGeography::MapToWorld2D(P);
		const double ReachCm = Reach * 100.0;
		for (const FIronveilWalkRoute& Route : Kit.GetRoutes())
		{
			for (int32 Index = 0; Index + 1 < Route.Points.Num(); ++Index)
			{
				const FVector2D A(Route.Points[Index]);
				const FVector2D B(Route.Points[Index + 1]);
				const FVector2D AB = B - A;
				const double T = AB.SizeSquared() > 1.0 ? FMath::Clamp(FVector2D::DotProduct(World - A, AB) / AB.SizeSquared(), 0.0, 1.0) : 0.0;
				if (FVector2D::DistSquared(World, A + AB * T) < ReachCm * ReachCm)
				{
					return true;
				}
			}
		}
		return false;
	}

	/**
	 * Whether a piece of clutter Half metres in size at P (map metres), turned Yaw, has its ground to itself: nothing
	 * reserved under it or within Clearance (the roads' verges, buildings and their margins, fences, poles, other
	 * clutter), no door's or window's clear space near, no walk route through it, and the ground dry and near level.
	 */
	bool ClutterFits(const FIronveilMapKit& Kit, const FVector2D& P, float Yaw, const FVector2D& Half, double Clearance, float MaxSlope)
	{
		const FGeo& Geo = Kit.Geography;
		const FVector2D AxisX = ClutterAxis(Yaw) * Half.X;
		const FVector2D AxisY = ClutterSide(Yaw) * Half.Y;
		for (const double U : { -1.0, 0.0, 1.0 })
		{
			for (const double V : { -1.0, 0.0, 1.0 })
			{
				const FVector2D Q = P + AxisX * U + AxisY * V;
				if (!Kit.IsFree(Q, Clearance) || Geo.IsWater(Q, 40.f) || Geo.SlopeAt(Q) > MaxSlope)
				{
					return false;
				}
			}
		}
		return !Kit.NearKeepClear(P, Half.GetMax() + 1.5) && !NearWalkRoute(Kit, P, Half.GetMax() + 1.0);
	}

	/**
	 * A burnt-out car at P (map metres), its front turned Yaw, settled on the ground under it (pitched and rolled as the
	 * verge lies) and sunk a little, as a wreck left for years sinks into the grass. Finish is its rust.
	 */
	void PlaceCarWreck(FIronveilMapKit& Kit, const FVector2D& P, float Yaw, UMaterialInterface* Finish)
	{
		const FGeo& Geo = Kit.Geography;
		const FVector2D Front = ClutterAxis(Yaw);
		const FVector2D Side = ClutterSide(Yaw);
		const FVector Ahead = Geo.GroundAt(P + Front * 1.8);
		const FVector Behind = Geo.GroundAt(P - Front * 1.8);
		const FVector Left = Geo.GroundAt(P - Side * 0.75);
		const FVector Right = Geo.GroundAt(P + Side * 0.75);
		const FQuat Settled = FRotationMatrix::MakeFromXY(Ahead - Behind, Right - Left).ToQuat();
		const FVector Base = (Ahead + Behind + Left + Right) * 0.25 - FVector(0.0, 0.0, 4.0);
		// Big, solid cover: drawn as far as the trees, so a player crouched behind one never seems to hide behind nothing.
		Kit.Mesh(EMapMesh::CarWreck, FTransform(Settled, Base), EMapCollision::Block, EMapCull::Tree, Finish);
		Kit.Reserve(P, FVector2D(2.2, 0.9), Yaw, 0.6);
		Kit.Marks.AddRect(P, FVector2D(2.1, 0.85), 90.f - Yaw, FLinearColor(0.36f, 0.27f, 0.2f));
	}

	/**
	 * Round bales at P (map metres), the row turned Yaw: three in a row, their sides touching, and when Stacked two more
	 * in the grooves on top (a 2.8 m stack to hide behind).
	 */
	void PlaceBaleStack(FIronveilMapKit& Kit, const FVector2D& P, float Yaw, bool bStacked)
	{
		const FMapFrame Frame(Kit.Geography.GroundAt(P, -6.f), Yaw);
		// Each bale lies with its axis across the row (the mesh's Y), 1.5 m across; 1.52 m apart along the row.
		for (const float X : { -152.f, 0.f, 152.f })
		{
			Kit.Mesh(EMapMesh::RoundBale, FTransform(Frame.Rotation(), Frame.World(FVector(X, 0.f, 0.f))), EMapCollision::Block, EMapCull::Tree);
		}
		if (bStacked)
		{
			// Resting in the grooves: 1.5 m from each bale under it, so 1.29 m up.
			for (const float X : { -76.f, 76.f })
			{
				Kit.Mesh(EMapMesh::RoundBale, FTransform(Frame.Rotation(), Frame.World(FVector(X, 0.f, 129.f))), EMapCollision::Block, EMapCull::Tree);
			}
		}
		Kit.Reserve(P, FVector2D(2.3, 0.65), Yaw, 0.8);
		Kit.Marks.AddRect(P, FVector2D(2.3, 0.6), 90.f - Yaw, FLinearColor(0.72f, 0.62f, 0.36f));
	}

	/** The yard clutter's half size (metres): with the skip, and without. */
	const FVector2D YardHalf(2.2, 0.85);
	const FVector2D YardHalfWithSkip(3.3, 0.85);

	/**
	 * A yard's odds and ends centred at P (map metres), turned Yaw, its -Y side toward the wall it stands off: a stack
	 * of six pallets, two loose ones, drums standing and one tipped over, and with a skip its back to the wall.
	 */
	void PlaceYardClutter(FIronveilMapKit& Kit, const FVector2D& P, float Yaw, bool bSkip, FRandomStream& Random)
	{
		const FMapFrame Frame(Kit.Geography.GroundAt(P, -2.f), Yaw);
		UMaterialInterface* const Drums[] = { Kit.Art.Surface(EMapSurface::PaintBlue), Kit.Art.Surface(EMapSurface::PaintRed), Kit.Art.Surface(EMapSurface::Rust) };
		auto Place = [&](EMapMesh Kind, const FVector& Local, const FQuat& Turn, UMaterialInterface* Material = nullptr)
		{
			Kit.Mesh(Kind, FTransform(Frame.Rotation(Turn), Frame.World(Local)), EMapCollision::Block, EMapCull::Prop, Material);
		};
		auto Yawed = [](float Degrees) { return FQuat(FVector::UpVector, FMath::DegreesToRadians(Degrees)); };
		// With a skip the rest moves along to make room for it.
		const float Shift = bSkip ? -110.f : 0.f;
		Place(EMapMesh::PalletStack, FVector(Shift - 150.f, -20.f, 0.f), Yawed(Random.FRandRange(-6.f, 6.f)));
		Place(EMapMesh::Pallet, FVector(Shift - 10.f, 12.f, 0.f), Yawed(Random.FRandRange(8.f, 20.f)));
		Place(EMapMesh::Pallet, FVector(Shift - 4.f, 16.f, 16.2f), Yawed(Random.FRandRange(-16.f, -4.f)));
		UMaterialInterface* Paint = Drums[Random.RandRange(0, 2)];
		Place(EMapMesh::WaterDrum, FVector(Shift + 92.f, -38.f, 0.f), FQuat::Identity, Paint);
		Place(EMapMesh::WaterDrum, FVector(Shift + 152.f, -30.f, 0.f), FQuat::Identity, Paint);
		// One tipped on its side and rolled out a little: lying along its turned X, its axis 29 cm up.
		const FQuat Tipped = Yawed(Random.FRandRange(-30.f, 5.f)) * FQuat(FVector::RightVector, FMath::DegreesToRadians(90.f));
		Place(EMapMesh::WaterDrum, FVector(Shift + 70.f, 40.f, 29.f), Tipped, Drums[2]);
		if (bSkip)
		{
			Place(EMapMesh::Dumpster, FVector(220.f, -6.f, 0.f), Yawed(180.f + Random.FRandRange(-4.f, 4.f)),
				Kit.Art.Surface(Random.FRand() < 0.5f ? EMapSurface::PaintGreen : EMapSurface::ContainerGrey));
		}
		Kit.Reserve(P, bSkip ? YardHalfWithSkip : YardHalf, Yaw, 0.3);
	}

	/**
	 * Cover clutter (2026-12-21 reference review 1, gap 8): cars burnt out and left on the paved roads' verges, round
	 * bales stacked at the fields' corners, and pallets, drums and skips in the big sheds' and warehouses' yards. Each
	 * kind is kept to a few, each one varied, so none reads as copied about the map.
	 */
	void BuildCoverClutter(FIronveilMapKit& Kit)
	{
		const FGeo& Geo = Kit.Geography;
		FRandomStream Random(4471);
		// Wrecks: along the roads between places, one every 260 to 420 m, on each side in turn, a little skewed, as left.
		// Rust, a white car's paint gone chalky under the soot, and darker rust: no two wrecks the same in a row.
		UMaterialInterface* const Finishes[] = { Kit.Art.Surface(EMapSurface::Rust), Kit.Art.Surface(EMapSurface::PaintWhite), Kit.Art.Surface(EMapSurface::RustDark) };
		constexpr int32 MaxWrecks = 8;
		int32 Wrecks = 0;
		int32 Tried = 0;
		for (const FGeo::FRoad& Road : Geo.GetRoads())
		{
			if (!Road.bPaved || Road.Kind == FGeo::FRoad::EKind::Street || Road.Points.Num() < 2)
			{
				continue;
			}
			// Off the tarmac, past the verge kept clear along it (ReserveRoads), with room for the car's half width.
			const double Offset = Road.Width * 0.5 + (Road.Kind == FGeo::FRoad::EKind::Highway ? 3.0 : 2.0) + 1.6;
			double Next = Random.FRandRange(80.0, 200.0);
			double Walked = 0.0;
			double Side = Random.FRand() < 0.5f ? -1.0 : 1.0;
			for (int32 Index = 0; Index + 1 < Road.Points.Num(); ++Index)
			{
				const FVector2D& From = Road.Points[Index];
				const FVector2D& To = Road.Points[Index + 1];
				const double Length = FVector2D::Distance(From, To);
				while (Wrecks < MaxWrecks && Length > UE_KINDA_SMALL_NUMBER && Walked + Length >= Next)
				{
					const FVector2D Along = (To - From) / Length;
					const FVector2D At = From + Along * (Next - Walked);
					const FVector2D P = At + FVector2D(-Along.Y, Along.X) * Side * Offset;
					const float Yaw = ClutterYaw(Along) + Random.FRandRange(-15.f, 15.f) + (Random.FRand() < 0.5f ? 180.f : 0.f);
					++Tried;
					// A wreck that does not fit is tried again 20 m on, so the roads keep their spacing.
					if (IsInBuiltUpArea(P) || Geo.RoadDistance(P) < 2.5 || !ClutterFits(Kit, P, Yaw, FVector2D(2.2, 0.9), 0.5, 0.12f))
					{
						Next += 20.0;
						continue;
					}
					Kit.Allow(TEXT("Car wreck"), MaxWrecks);
					PlaceCarWreck(Kit, P, Yaw, Finishes[Wrecks % UE_ARRAY_COUNT(Finishes)]);
					UE_LOG(LogIronveilContent, Display, TEXT("Cover clutter|wreck|%.1f|%.1f|%.0f"), P.X, P.Y, Yaw);
					++Wrecks;
					Next += Random.FRandRange(260.0, 420.0);
					Side = -Side;
				}
				Walked += Length;
			}
		}
		// Bales: at one corner of each field, just outside it, the row along the field's longer side.
		int32 Bales = 0;
		for (const FBox2D& Field : FGeo::GetPaddyFields())
		{
			const FVector2D Corners[] = { Field.Min, FVector2D(Field.Max.X, Field.Min.Y), Field.Max, FVector2D(Field.Min.X, Field.Max.Y) };
			const bool bAlongX = Field.GetExtent().X > Field.GetExtent().Y;
			const int32 First = Random.RandRange(0, 3);
			for (int32 Try = 0; Try < 4; ++Try)
			{
				const FVector2D Corner = Corners[(First + Try) % 4];
				const FVector2D Outward = Corner - Field.GetCenter();
				// Beside the field, 5 m off its edge, set in 6 m from the corner along the longer side.
				const FVector2D P = bAlongX ? Corner + FVector2D(-FMath::Sign(Outward.X) * 6.0, FMath::Sign(Outward.Y) * 5.0)
											: Corner + FVector2D(FMath::Sign(Outward.X) * 5.0, -FMath::Sign(Outward.Y) * 6.0);
				const float Yaw = ClutterYaw(bAlongX ? FVector2D(1.0, 0.0) : FVector2D(0.0, 1.0)) + Random.FRandRange(-8.f, 8.f);
				if (FGeo::IsPaddy(P) || Geo.RoadDistance(P) < 4.0 || !ClutterFits(Kit, P, Yaw, FVector2D(2.3, 0.75), 0.8, 0.15f))
				{
					continue;
				}
				PlaceBaleStack(Kit, P, Yaw, Random.FRand() < 0.6f);
				UE_LOG(LogIronveilContent, Display, TEXT("Cover clutter|bales|%.1f|%.1f|%.0f"), P.X, P.Y, Yaw);
				++Bales;
				break;
			}
		}
		// Yards: beside the big sheds and warehouses (250 to 2000 m^2), 2 m off a long wall, clear of its doors.
		constexpr int32 MaxYards = 10;
		int32 Yards = 0;
		for (const FIronveilMapKit::FStructureFootprint& Shed : Kit.GetStructureFootprints())
		{
			if (Yards >= MaxYards)
			{
				break;
			}
			const double Area = Shed.HalfSize.X * Shed.HalfSize.Y * 4.0;
			if (Area < 250.0 || Area > 2000.0 || IsOnIsland(Shed.Center))
			{
				continue;
			}
			const FVector2D AxisY(-Shed.AxisX.Y, Shed.AxisX.X);
			const bool bLongX = Shed.HalfSize.X >= Shed.HalfSize.Y;
			const FVector2D Along = bLongX ? Shed.AxisX : AxisY;
			const FVector2D Across = bLongX ? AxisY : Shed.AxisX;
			const double Reach = bLongX ? Shed.HalfSize.Y : Shed.HalfSize.X;
			const double Length = bLongX ? Shed.HalfSize.X : Shed.HalfSize.Y;
			const bool bSkip = Length > 12.0;
			const FVector2D Half = bSkip ? YardHalfWithSkip : YardHalf;
			const double First = Random.FRand() < 0.5f ? 1.0 : -1.0;
			for (const double Sign : { First, -First })
			{
				const FVector2D Out = Across * Sign;
				// Its -Y side to the wall: the part's +Y is Out.
				const float Yaw = ClutterYaw(FVector2D(-Out.Y, Out.X));
				// Past the 2 m the building keeps clear round it (Footprint), and the clutter's own depth.
				const FVector2D P = Shed.Center + Out * (Reach + 2.0 + Half.Y + 0.35) + Along * (Random.FRandRange(-0.35, 0.35) * FMath::Max(Length - Half.X, 0.0));
				if (Geo.RoadDistance(P) < 2.0 || !ClutterFits(Kit, P, Yaw, Half, 0.3, 0.15f))
				{
					continue;
				}
				Kit.Allow(TEXT("Yard clutter"), MaxYards);
				PlaceYardClutter(Kit, P, Yaw, bSkip, Random);
				UE_LOG(LogIronveilContent, Display, TEXT("Cover clutter|yard|%.1f|%.1f|%.0f"), P.X, P.Y, Yaw);
				++Yards;
				break;
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Cover clutter: %d wrecks on the verges (%d spots tried), %d bale stacks at the fields, %d yards of pallets and drums."), Wrecks,
			Tried, Bales, Yards);
	}
}

void IronveilMapPlaces::Build(FIronveilMapKit& Kit)
{
	// Roads and the bridge first so nothing is built on them; trees last, round everything else. Each place is built
	// in its design's coordinates, moved to its spot on the map (IronveilMapLayout).
	using namespace IronveilMapLayout;
	ReserveRoads(Kit);
	IronveilMapRiver::BuildBridges(Kit);
	// The fields before the village, so the harvested plot keeps the map's one straw stack.
	IronveilMapCompounds::BuildPaddyPaths(Kit);
	{
		const FGeo::FScopedShift Shift(Village);
		BuildVillage(Kit);
	}
	IronveilMapCompounds::Build(Kit);
	// The three new places: the palace in the middle, the resort on the island's beach, the quarry in the upland.
	IronveilMapPalace::Build(Kit);
	IronveilMapResort::Build(Kit);
	IronveilMapQuarry::Build(Kit);
	// The relay station on Signal Hill, the gun post on Lookout Hill.
	IronveilMapHilltops::Build(Kit);
	{
		const FGeo::FScopedShift Shift(Cantonment);
		BuildCantonment(Kit);
	}
	{
		const FGeo::FScopedShift Shift(BrickFields);
		BuildBrickFields(Kit);
	}
	{
		const FGeo::FScopedShift Shift(Sundarbans);
		BuildSundarbans(Kit);
	}
	{
		const FGeo::FScopedShift Shift(TeaGardens);
		BuildTeaGardens(Kit);
	}
	{
		const FGeo::FScopedShift Shift(OldTown);
		BuildOldTown(Kit);
	}
	{
		const FGeo::FScopedShift Shift(Fort);
		BuildFort(Kit);
	}
	{
		const FGeo::FScopedShift Shift(ShipYard);
		BuildShipYard(Kit);
	}
	{
		const FGeo::FScopedShift Shift(Port);
		BuildPort(Kit);
	}
	IronveilMapStory::Build(Kit);
	IronveilMapRiver::BuildBanks(Kit);
	BuildCrosswalks(Kit);
	// Power lines once everything is built, so their poles and wires keep clear of it; before the trees, which keep clear of them.
	IronveilMapBarriers::PowerLines(Kit);
	// The cover clutter round the poles and everything built, before the spawns and trees, which keep clear of it.
	BuildCoverClutter(Kit);
	BuildSpawns(Kit);
	BuildFoliage(Kit);
	BuildBarrier(Kit);
	BuildWaterRoutes(Kit);
	BuildRoadRoutes(Kit);
	BuildPathRoutes(Kit);
	UE_LOG(LogIronveilContent, Display, TEXT("%d routes for the walk check."), Kit.GetRoutes().Num());
	Kit.AuditKeepClear();
	AuditTerrain(Kit);
}

TArray<FIronveilMapPlace> IronveilMapPlaces::Places()
{
	struct FEntry { const TCHAR* Name; FVector2D Center; double Radius; bool bMajor; };
	using namespace IronveilMapLayout;
	const FEntry Entries[] = {
		{ TEXT("Village"), On(Village, { 255.0, 1255.0 }), 130.0, true },
		{ TEXT("Cantonment"), On(Cantonment, { 450.0, 1373.0 }), 120.0, true },
		{ TEXT("Brick Fields"), On(BrickFields, { 520.0, 880.0 }), 95.0, true },
		{ TEXT("Tailoring Workshop"), On(BrickFields, { 590.0, 918.0 }), 20.0, false },
		{ TEXT("Sundarbans"), On(Sundarbans, { 400.0, 490.0 }), 120.0, true },
		{ TEXT("Tea Gardens"), On(TeaGardens, { 1452.0, 1700.0 }), 105.0, true },
		{ TEXT("Old Town"), On(OldTown, { 1201.0, 1240.0 }), 105.0, true },
		{ TEXT("Manor"), On(TeaGardens, { 1452.0, 1745.0 }), 35.0, false },
		{ TEXT("Fort"), On(Fort, { 1580.0, 1250.0 }), 70.0, true },
		{ TEXT("Ship-Breaking Yard"), On(ShipYard, { 1215.0, 345.0 }), 110.0, true },
		{ TEXT("Port"), On(Port, { 1487.0, 296.0 }), 70.0, true },
		{ TEXT("Palace"), PalaceCenter, 65.0, true },
		{ TEXT("Blossom Bay"), ResortCenter, 85.0, true },
		{ TEXT("Quarry"), QuarryCenter, 50.0, true },
		{ TEXT("Market"), { 455.0, 893.0 }, 35.0, false },
		{ TEXT("Rice Mill"), { 239.0, 530.0 }, 30.0, false },
		{ TEXT("Island Ghat"), { 271.0, 962.0 }, 22.0, false },
		{ TEXT("Fishing Hamlet"), { 485.0, 1251.0 }, 30.0, false },
		{ TEXT("Clinic"), { 935.0, 965.0 }, 22.0, false },
		// The police post stands at the hamlet's foot: one name for both.
		{ TEXT("Redbrick Lane"), IronveilMapLayout::RedbrickLaneCenter, 55.0, false },
		{ TEXT("Launch Ghat"), { 388.0, 759.0 }, 22.0, false },
		// The bridges to the west island (FIronveilMapGeography::GetBridges).
		{ TEXT("Arch Bridge"), FVector2D(FGeo::RiverCenter(905.0), 905.0), 60.0, false },
		{ TEXT("Old Timber Bridge"), FVector2D(FGeo::RiverCenter(600.0), 600.0), 55.0, false },
	};
	TArray<FIronveilMapPlace> Places;
	for (const FEntry& Entry : Entries)
	{
		FIronveilMapPlace& Place = Places.AddDefaulted_GetRef();
		Place.Name = FText::FromString(Entry.Name);
		Place.Location = FGeo::ToWorld2D(Entry.Center);
		Place.Radius = static_cast<float>(Entry.Radius * 100.0);
		Place.bMajor = Entry.bMajor;
	}
	IronveilMapStory::AddPlaces(Places);
	IronveilMapHilltops::AddPlaces(Places);
	return Places;
}

namespace
{
	/** The road materials' markings repeat every this many metres along a road (a 3 m dash and a 6 m gap). */
	constexpr double RoadMarkingRepeat = 9.0;
	/**
	 * How far a road's verges dip under its edge (cm): down into the ground levelled 9 cm under the road (as the delta's
	 * roads ride a little over their shoulders), deep enough to stay under it where the terrain's 3.1 m triangles cut
	 * across a change of grade or the corner between two roads (up to about 20 cm), so no edge ever stands clear of the
	 * ground and casts a sliver of shadow.
	 */
	constexpr float RoadVergeDip = 34.f;
	/** How far a road flares out to its bridge's deck before it reaches the ramp (metres). */
	constexpr double BridgeFlareLength = 25.0;

	/** One cross-section of a road's mesh. */
	struct FRoadRow
	{
		FVector2D Point;
		FVector2D Direction;
		float Height = 0.f;
		/** Half-widths to the left (-Across) and right (+Across) of the middle. */
		double Left = 0.0;
		double Right = 0.0;
		double V = 0.0;
		/** On the tarmac of a road with right of way over this one, which is drawn there instead. */
		bool bBuried = false;
	};

	double RoadLineDistance(const FVector2D& P, const FVector2D& A, const FVector2D& B, double& OutT)
	{
		const FVector2D AB = B - A;
		const double LengthSquared = AB.SizeSquared();
		OutT = LengthSquared > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / LengthSquared, 0.0, 1.0) : 0.0;
		return FVector2D::Distance(P, A + AB * OutT);
	}

	/**
	 * The nearest road with right of way over Road at P: how far P lies outside its tarmac (metres, negative on it,
	 * a large number if there is none near) and the height of its surface there (cm, its lift included).
	 */
	double RightOfWayAt(const TArray<FGeo::FRoad>& Roads, const FGeo::FRoad& Road, const FVector2D& P, float& OutSurface)
	{
		using EEnd = FGeo::FRoad::EEnd;
		double Nearest = 1.0e6;
		OutSurface = 0.f;
		for (const FGeo::FRoad& Other : Roads)
		{
			if (Other.Rank >= Road.Rank)
			{
				continue;
			}
			const int32 Last = Other.Points.Num() - 1;
			const double Reach = FMath::Square(Other.Width + 10.0);
			for (int32 Segment = 0; Segment < Last; ++Segment)
			{
				if (FVector2D::DistSquared(P, Other.Points[Segment]) > Reach)
				{
					continue;
				}
				double T = 0.0;
				const double Outside = RoadLineDistance(P, Other.Points[Segment], Other.Points[Segment + 1], T) - Other.Width * 0.5;
				// Past a square end the other road does not cover the ground; past a rounded one it does.
				if ((Segment == 0 && T <= 0.0 && Other.Start.Kind != EEnd::Cap) || (Segment == Last - 1 && T >= 1.0 && Other.End.Kind != EEnd::Cap))
				{
					continue;
				}
				if (Outside < Nearest)
				{
					Nearest = Outside;
					OutSurface = FMath::Lerp(Other.Heights[Segment], Other.Heights[Segment + 1], static_cast<float>(T)) + FGeo::RoadLift(Other, Roads.Num());
				}
			}
		}
		return Nearest;
	}

	double DepthUnderRightOfWay(const TArray<FGeo::FRoad>& Roads, const FGeo::FRoad& Road, const FVector2D& P)
	{
		float Surface = 0.f;
		return RightOfWayAt(Roads, Road, P, Surface);
	}

	/**
	 * Where two roads meet at a narrow angle, the sliver of ground left between the edge of the one giving way and the
	 * other's tarmac: how far that side widens to reach under the other road's edge (fully where the gap is under a
	 * metre, easing back to the road's own edge as it opens to two, at most a metre and a half). Only between paved
	 * roads, and only where the other road comes in steeply from that side, so it is soon reached sideways; beside a
	 * road met square on, sideways runs along it and nothing is filled.
	 */
	double CloseTheGap(const TArray<FGeo::FRoad>& Roads, const FGeo::FRoad& Road, const FVector2D& Point, const FVector2D& Outward, double Half)
	{
		// An earth track beside a road keeps its strip of grass; a lane's tarmac does not leave a sliver.
		if (!Road.bPaved)
		{
			return 0.0;
		}
		const double Gap = DepthUnderRightOfWay(Roads, Road, Point + Outward * Half);
		if (Gap < -0.3 || Gap > 2.0)
		{
			return 0.0;
		}
		const double Limit = FMath::Min(1.6 * FMath::Max(Gap, 0.0) + 0.5, 1.5);
		for (double Extra = 0.25; Extra <= Limit; Extra += 0.25)
		{
			if (DepthUnderRightOfWay(Roads, Road, Point + Outward * (Half + Extra)) < -0.3)
			{
				return Extra * (1.0 - FMath::SmoothStep(1.0, 2.0, Gap));
			}
		}
		return 0.0;
	}

	/** A road's tarmac as drawn (quads between its rows), to find where another road's verge would lie on it. */
	struct FTarmac
	{
		int32 Rank = 0;
		FBox2D Bounds = FBox2D(ForceInit);
		TArray<FVector2D> Corners;

		/** Corners holds four per quad: left and right at one row, right and left at the next. */
		bool Covers(const FVector2D& P) const
		{
			if (!Bounds.IsInside(P))
			{
				return false;
			}
			for (int32 Quad = 0; Quad + 3 < Corners.Num(); Quad += 4)
			{
				bool bInside = true;
				for (int32 Edge = 0; Edge < 4 && bInside; ++Edge)
				{
					const FVector2D& A = Corners[Quad + Edge];
					const FVector2D& B = Corners[Quad + (Edge + 1) % 4];
					bInside = FVector2D::CrossProduct(B - A, P - A) >= 0.0;
				}
				if (bInside)
				{
					return true;
				}
			}
			return false;
		}
	};

	/**
	 * The half-width a road gains where it ends on a road it gives way to, Distance metres from that road's middle: a
	 * curb of Radius metres sweeping out into the other road's edge, as junctions are built.
	 */
	double JoinFlare(const FGeo::FRoad::FEnd& End, double Radius, double Distance)
	{
		if (End.Kind != FGeo::FRoad::EEnd::Join)
		{
			return 0.0;
		}
		const double Edge = End.JoinHalfWidth / End.JoinSine;
		if (Distance <= Edge)
		{
			return Radius;
		}
		if (Distance >= Edge + Radius)
		{
			return 0.0;
		}
		const double Into = Edge + Radius - Distance;
		return Radius - FMath::Sqrt(FMath::Max(Radius * Radius - Into * Into, 0.0));
	}

	/**
	 * A road's cross-sections, every point along it and closer where it flares: into a junction, out to a bridge's
	 * deck. A rounded end gets rows round a half circle beyond its last point.
	 */
	TArray<FRoadRow> RoadRows(const TArray<FGeo::FRoad>& Roads, const FGeo::FRoad& Road)
	{
		using EEnd = FGeo::FRoad::EEnd;
		const TArray<FVector2D>& Points = Road.Points;
		TArray<double> Along;
		Along.Add(0.0);
		for (int32 Index = 1; Index < Points.Num(); ++Index)
		{
			Along.Add(Along.Last() + FVector2D::Distance(Points[Index - 1], Points[Index]));
		}
		const double Length = Along.Last();
		const double BaseHalf = Road.Width * 0.5;
		const double Radius = Road.bPaved ? FMath::Clamp(Road.Width * 0.6, 2.5, 5.0) : 2.0;

		auto Locate = [&](double S, int32& OutSegment, double& OutT)
		{
			S = FMath::Clamp(S, 0.0, Length);
			int32 Segment = 0;
			while (Segment + 2 < Points.Num() && Along[Segment + 1] < S)
			{
				++Segment;
			}
			OutSegment = Segment;
			OutT = FMath::Clamp((S - Along[Segment]) / FMath::Max(Along[Segment + 1] - Along[Segment], 1.0e-6), 0.0, 1.0);
		};
		auto PointAt = [&](double S)
		{
			int32 Segment = 0;
			double T = 0.0;
			Locate(S, Segment, T);
			return FMath::Lerp(Points[Segment], Points[Segment + 1], T);
		};
		auto HeightAt = [&](double S)
		{
			int32 Segment = 0;
			double T = 0.0;
			Locate(S, Segment, T);
			return FMath::Lerp(Road.Heights[Segment], Road.Heights[Segment + 1], static_cast<float>(T));
		};
		auto DirectionAt = [&](double S) { return (PointAt(S + 1.0) - PointAt(S - 1.0)).GetSafeNormal(); };

		// Where the rows go: every point, and closer over a flare.
		TArray<double> Stations(Along);
		auto Densify = [&](const FGeo::FRoad::FEnd& End, bool bStart)
		{
			double Zone = 0.0;
			double Step = 1.0;
			if (End.Kind == EEnd::Join)
			{
				Zone = End.JoinHalfWidth / End.JoinSine + Radius + 1.0;
				Step = 0.75;
			}
			else if (End.Kind == EEnd::Bridge)
			{
				Zone = BridgeFlareLength;
				Step = 2.5;
			}
			for (double S = Step; S < FMath::Min(Zone, Length * 0.5); S += Step)
			{
				const double Station = bStart ? S : Length - S;
				bool bNearPoint = false;
				for (const double Existing : Along)
				{
					bNearPoint |= FMath::Abs(Existing - Station) < 0.3;
				}
				if (!bNearPoint)
				{
					Stations.Add(Station);
				}
			}
		};
		Densify(Road.Start, true);
		Densify(Road.End, false);
		// Where another road ends on this one: rows every 0.75 m across its mouth and flare, so this road's verge is
		// left out exactly where the other's tarmac lies.
		const int32 Self = static_cast<int32>(&Road - Roads.GetData());
		for (const FGeo::FRoad& Other : Roads)
		{
			for (const bool bStart : { true, false })
			{
				const FGeo::FRoad::FEnd& End = bStart ? Other.Start : Other.End;
				if (End.Kind != EEnd::Join || End.JoinRoad != Self || Other.Points.Num() < 2)
				{
					continue;
				}
				const FVector2D& At = bStart ? Other.Points[0] : Other.Points.Last();
				double Best = TNumericLimits<double>::Max();
				double Middle = 0.0;
				for (int32 Segment = 0; Segment + 1 < Points.Num(); ++Segment)
				{
					double T = 0.0;
					const double Distance = RoadLineDistance(At, Points[Segment], Points[Segment + 1], T);
					if (Distance < Best)
					{
						Best = Distance;
						Middle = FMath::Lerp(Along[Segment], Along[Segment + 1], T);
					}
				}
				const double OtherRadius = Other.bPaved ? FMath::Clamp(Other.Width * 0.6, 2.5, 5.0) : 2.0;
				const double Zone = Other.Width * 0.5 / End.JoinSine + OtherRadius + 2.0;
				for (double S = Middle - Zone; S <= Middle + Zone; S += 0.75)
				{
					if (S <= 0.0 || S >= Length)
					{
						continue;
					}
					bool bNearPoint = false;
					for (const double Existing : Stations)
					{
						bNearPoint |= FMath::Abs(Existing - S) < 0.3;
					}
					if (!bNearPoint)
					{
						Stations.Add(S);
					}
				}
			}
		}
		Stations.Sort();

		TArray<FRoadRow> Rows;
		auto AddRow = [&](const FVector2D& Point, const FVector2D& Direction, float Height, double Half, double V)
		{
			// On the other road's tarmac this one is left out (the vertices just off it are matched to the other
			// road's surface, a little under it, in BuildRoadMeshes); each side widens to meet a road it runs into.
			const double Depth = DepthUnderRightOfWay(Roads, Road, Point);
			const FVector2D Across(-Direction.Y, Direction.X);
			FRoadRow& Row = Rows.AddDefaulted_GetRef();
			Row.Point = Point;
			Row.Direction = Direction;
			Row.Height = Height;
			Row.Left = Half + CloseTheGap(Roads, Road, Point, -Across, Half);
			Row.Right = Half + CloseTheGap(Roads, Road, Point, Across, Half);
			Row.V = V;
			Row.bBuried = Depth < -0.6;
		};
		// A rounded end: rows round a half circle past the end, narrowing to its tip.
		constexpr int32 CapSteps = 6;
		auto AddCap = [&](bool bStart)
		{
			const double S = bStart ? 0.0 : Length;
			const FVector2D Direction = DirectionAt(S);
			const FVector2D Outward = bStart ? -Direction : Direction;
			for (int32 Step = 1; Step <= CapSteps; ++Step)
			{
				const int32 Ring = bStart ? CapSteps + 1 - Step : Step;
				const double Angle = UE_HALF_PI * Ring / CapSteps;
				const double Reach = BaseHalf * FMath::Sin(Angle);
				AddRow(PointAt(S) + Outward * Reach, Direction, HeightAt(S), FMath::Max(BaseHalf * FMath::Cos(Angle), 0.02), (bStart ? -Reach : Length + Reach) / RoadMarkingRepeat);
			}
		};
		if (Road.Start.Kind == EEnd::Cap)
		{
			AddCap(true);
		}
		for (const double S : Stations)
		{
			double Half = BaseHalf + JoinFlare(Road.Start, Radius, S) + JoinFlare(Road.End, Radius, Length - S);
			if (Road.Start.Kind == EEnd::Bridge)
			{
				Half = FMath::Lerp(Road.Start.BridgeWidth * 0.5, Half, FMath::SmoothStep(0.0, 1.0, S / BridgeFlareLength));
			}
			if (Road.End.Kind == EEnd::Bridge)
			{
				Half = FMath::Lerp(Road.End.BridgeWidth * 0.5, Half, FMath::SmoothStep(0.0, 1.0, (Length - S) / BridgeFlareLength));
			}
			AddRow(PointAt(S), DirectionAt(S), HeightAt(S), Half, S / RoadMarkingRepeat);
		}
		if (Road.End.Kind == EEnd::Cap)
		{
			AddCap(false);
		}
		return Rows;
	}
}

void IronveilMapPlaces::BuildCrosswalks(FIronveilMapKit& Kit)
{
	using FRoad = FGeo::FRoad;
	// Zebra stripes as painted on the reference's streets: 50 cm wide, 2.5 m long down the road, a metre apart.
	constexpr double StripeLength = 2.5;
	constexpr double StripeWidth = 0.5;
	constexpr double Pitch = 1.0;
	// Paint a few millimetres thick, just proud of the tarmac so it never flickers through it.
	constexpr float PaintThickness = 1.f;
	constexpr float PaintLift = 0.6f;
	int32 Crossings = 0;
	int32 Stripes = 0;
	for (const FRoad& Road : Kit.Geography.GetRoads())
	{
		if (Road.Kind != FRoad::EKind::Street || Road.Points.Num() < 2)
		{
			continue;
		}
		for (const bool bStart : { true, false })
		{
			const FRoad::FEnd& End = bStart ? Road.Start : Road.End;
			if (End.Kind != FRoad::EEnd::Join)
			{
				continue;
			}
			// Back past the road it joins and the flare of its mouth, so the crossing lies on this street's own tarmac:
			// found by walking in along the street's points (a few metres apart) from that end.
			const double Back = End.JoinHalfWidth / FMath::Max(End.JoinSine, 0.5) + 3.0 + StripeLength * 0.5;
			const int32 Last = Road.Points.Num() - 1;
			double Walked = 0.0;
			FVector2D Middle = FVector2D::ZeroVector;
			FVector2D Inward = FVector2D::ZeroVector;
			for (int32 Step = 0; Step < Last; ++Step)
			{
				const FVector2D& From = Road.Points[bStart ? Step : Last - Step];
				const FVector2D& To = Road.Points[bStart ? Step + 1 : Last - Step - 1];
				const double Length = FVector2D::Distance(From, To);
				if (Walked + Length >= Back && Length > UE_KINDA_SMALL_NUMBER)
				{
					Inward = (To - From) / Length;
					Middle = From + Inward * (Back - Walked);
					break;
				}
				Walked += Length;
			}
			if (Inward.IsZero())
			{
				continue;
			}
			const FVector2D Tip = Middle - Inward;
			const FVector2D Across(-Inward.Y, Inward.X);
			const FVector2D WorldInward = FGeo::ToWorld2D(Middle) - FGeo::ToWorld2D(Tip);
			const float Yaw = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(WorldInward.Y, WorldInward.X)));
			const int32 Count = FMath::FloorToInt32((Road.Width - 0.7) / Pitch) + 1;
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const FVector2D Center = Middle + Across * ((Index - (Count - 1) * 0.5) * Pitch);
				// Laid along the street's slope: its surface at each end of the stripe.
				double Edge = 0.0;
				float Near = 0.f;
				float Far = 0.f;
				if (!Kit.Geography.RoadSurfaceAt(Center - Inward * (StripeLength * 0.5), Edge, Near) || Edge > -0.1
					|| !Kit.Geography.RoadSurfaceAt(Center + Inward * (StripeLength * 0.5), Edge, Far) || Edge > -0.1)
				{
					continue;
				}
				const float Pitched = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Far - Near, StripeLength * 100.0)));
				Kit.Box(EMapSurface::PaintWhite, FVector(FGeo::ToWorld2D(Center), (Near + Far) * 0.5f + PaintLift),
					FVector(StripeLength * 100.0, StripeWidth * 100.0, PaintThickness), FRotator(Pitched, Yaw, 0.f).Quaternion(), EMapCollision::None, EMapCull::Prop);
				++Stripes;
			}
			++Crossings;
		}
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Crosswalks: %d over the town streets, %d stripes."), Crossings, Stripes);
}

bool IronveilMapPlaces::BuildRoadMeshes(const FIronveilMapGeography& Geography, UMaterialInterface* Highway, UMaterialInterface* Local, UMaterialInterface* Track,
	TArray<IronveilMapTerrain::FTile>& OutMeshes, const FString& PackagePrefix)
{
	bool bOk = true;
	const TArray<FGeo::FRoad>& Roads = Geography.GetRoads();
	TArray<TArray<FRoadRow>> AllRows;
	TArray<FTarmac> Tarmacs;
	for (const FGeo::FRoad& Road : Roads)
	{
		TArray<FRoadRow>& Rows = AllRows.AddDefaulted_GetRef();
		FTarmac& Tarmac = Tarmacs.AddDefaulted_GetRef();
		Tarmac.Rank = Road.Rank;
		if (Road.Points.Num() < 2)
		{
			continue;
		}
		Rows = RoadRows(Roads, Road);
		for (int32 Index = 0; Index + 1 < Rows.Num(); ++Index)
		{
			const FRoadRow& A = Rows[Index];
			const FRoadRow& B = Rows[Index + 1];
			if (A.bBuried && B.bBuried)
			{
				continue;
			}
			const FVector2D AcrossA(-A.Direction.Y, A.Direction.X);
			const FVector2D AcrossB(-B.Direction.Y, B.Direction.X);
			// Counter-clockwise: right then left at the near row, left then right at the far one.
			const FVector2D Quad[] = { A.Point + AcrossA * A.Right, B.Point + AcrossB * B.Right, B.Point - AcrossB * B.Left, A.Point - AcrossA * A.Left };
			const bool bFlipped = FVector2D::CrossProduct(Quad[1] - Quad[0], Quad[2] - Quad[0]) < 0.0;
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				const FVector2D& Point = Quad[bFlipped ? 3 - Corner : Corner];
				Tarmac.Corners.Add(Point);
				Tarmac.Bounds += Point;
			}
		}
	}
	// The check of every road's surface against the terrain's (HeightAt matches the terrain mesh exactly): the ground
	// never showing through the tarmac, the verges' outer edges never standing clear of the ground (a gap or a lip),
	// and the road's own profile with no grade too steep to read as a road and no sudden kink in it.
	struct FFault
	{
		int32 Count = 0;
		float Worst = 0.f;
		FVector2D Where = FVector2D::ZeroVector;
		void Add(float Amount, const FVector2D& At)
		{
			if (Count++ == 0 || Amount > Worst)
			{
				Worst = Amount;
				Where = At;
			}
		}
	};
	int32 Samples = 0;
	int32 RoadsWithFaults = 0;
	FFault AllSinks;
	FFault AllFloats;
	FFault AllSteep;
	FFault AllKinks;
	auto UnderGivingWay = [&](const FGeo::FRoad& Road, const FVector2D& P)
	{
		for (const FTarmac& Tarmac : Tarmacs)
		{
			if (Tarmac.Rank > Road.Rank && Tarmac.Covers(P))
			{
				return true;
			}
		}
		return false;
	};
	for (int32 RoadIndex = 0; RoadIndex < Roads.Num(); ++RoadIndex)
	{
		const FGeo::FRoad& Road = Roads[RoadIndex];
		if (Road.Points.Num() < 2)
		{
			continue;
		}
		// A ribbon a few centimetres over the levelled ground, its edges dipping into it so no gap shows. Where it lies
		// on a road with the right of way it is left out, so only one surface and one set of markings shows there.
		const TArray<FRoadRow>& Rows = AllRows[RoadIndex];
		const FVector2D Origin = FGeo::ToWorld2D(Road.Points[0]);
		const float Lift = FGeo::RoadLift(Road, Roads.Num());
		FIronveilMeshBuilder Mesh;
		TArray<int32> Previous;
		bool bPreviousBuried = true;
		FFault Sinks;
		FFault Floats;
		FFault Steep;
		FFault Kinks;
		TArray<FVector2D> PreviousPoints;
		TArray<float> PreviousHeights;
		// The road's own profile: its grade between rows a few metres apart, and how much it changes.
		const FRoadRow* ProfileFrom = nullptr;
		float LastGrade = 0.f;
		bool bHasGrade = false;
		// Within this far of a road with right of way, the surface eases to that road's (metres).
		const double MatchReach = Road.bPaved ? 6.0 : 4.0;
		for (const FRoadRow& Row : Rows)
		{
			const FVector2D Across(-Row.Direction.Y, Row.Direction.X);
			// The verges (U 0 and 1) show the road's crumbled edge, not more road.
			double Offsets[] = { -(Row.Left + 0.35), -Row.Left, 0.0, Row.Right, Row.Right + 0.35 };
			float Us[] = { 0.f, 0.f, 0.5f, 1.f, 1.f };
			// Where a side road's mouth meets this edge, the texture starts inside its crumbled band (a highway keeps
			// its edge line), so the two surfaces meet clean.
			const float MouthInset = Road.Kind == FGeo::FRoad::EKind::Highway ? 0.04f : (Road.bPaved ? 0.12f : 0.f);
			// No verge where it would lie on a road giving way to this one: across a side road's mouth the two meet
			// edge to edge instead of a strip of crumbled verge showing between them.
			bool bNoVerge[] = { false, false, false, false, false };
			for (const int32 Column : { 0, 4 })
			{
				if (UnderGivingWay(Road, Row.Point + Across * Offsets[Column]))
				{
					const int32 Edge = Column == 0 ? 1 : 3;
					Offsets[Column] = Offsets[Edge];
					bNoVerge[Column] = true;
					Us[Edge] = Column == 0 ? MouthInset : 1.f - MouthInset;
					Us[Column] = Us[Edge];
				}
			}
			TArray<int32> Vertices;
			TArray<FVector2D> Points;
			TArray<float> Heights;
			for (int32 Column = 0; Column < UE_ARRAY_COUNT(Offsets); ++Column)
			{
				const bool bVerge = (Column == 0 || Column == UE_ARRAY_COUNT(Offsets) - 1) && !bNoVerge[Column];
				const FVector2D Metres = Row.Point + Across * Offsets[Column];
				float Height = Row.Height + Lift;
				// Near a road with right of way, meet its surface where it is (it may slope along, or across this
				// road's mouth): a few millimetres under it at its edge, a little more on it, so it always lies on top
				// and no lip, step or gap shows between the two.
				float Surface = 0.f;
				const double Outside = RightOfWayAt(Roads, Road, Metres, Surface);
				if (Outside < MatchReach)
				{
					const float Under = 0.6f + 1.9f * static_cast<float>(1.0 - FMath::SmoothStep(-0.6, 0.0, Outside));
					const float Weight = static_cast<float>(1.0 - FMath::SmoothStep(0.0, MatchReach, Outside));
					Height = FMath::Lerp(Height, Surface - Under, Weight);
				}
				const FVector2D World = FGeo::ToWorld2D(Metres) - Origin;
				const float VertexHeight = Height - (bVerge ? RoadVergeDip : 0.f);
				Vertices.Add(Mesh.AddVertex(FVector3f(World.X, World.Y, VertexHeight), FVector3f::UpVector, FLinearColor::White,
					FVector2f(Us[Column], static_cast<float>(Row.V))));
				Points.Add(Metres);
				Heights.Add(VertexHeight);
				if (Row.bBuried)
				{
					continue;
				}
				const float Ground = Geography.HeightAt(Metres);
				++Samples;
				if (!bVerge && Ground > VertexHeight - 1.f)
				{
					Sinks.Add(Ground - VertexHeight, Metres);
				}
				else if (bVerge && VertexHeight - Ground > 0.5f)
				{
					Floats.Add(VertexHeight - Ground, Metres);
				}
			}
			// Between this row and the last, over the tarmac (columns 1 to 3): the terrain's triangles can rise
			// between the road's vertices.
			if (!Row.bBuried && !bPreviousBuried && PreviousPoints.Num() == Points.Num())
			{
				for (int32 Strip = 1; Strip + 1 < Points.Num() - 1; ++Strip)
				{
					for (const double Along : { 0.25, 0.5, 0.75 })
					{
						for (const double Side : { 0.25, 0.5, 0.75 })
						{
							const FVector2D Near = FMath::Lerp(PreviousPoints[Strip], PreviousPoints[Strip + 1], Side);
							const FVector2D Far = FMath::Lerp(Points[Strip], Points[Strip + 1], Side);
							const float NearHeight = FMath::Lerp(PreviousHeights[Strip], PreviousHeights[Strip + 1], static_cast<float>(Side));
							const float FarHeight = FMath::Lerp(Heights[Strip], Heights[Strip + 1], static_cast<float>(Side));
							const FVector2D At = FMath::Lerp(Near, Far, Along);
							const float Surface = FMath::Lerp(NearHeight, FarHeight, static_cast<float>(Along));
							const float Ground = Geography.HeightAt(At);
							++Samples;
							if (Ground > Surface - 1.f)
							{
								Sinks.Add(Ground - Surface, At);
							}
						}
					}
				}
			}
			if (!Row.bBuried)
			{
				if (!ProfileFrom)
				{
					ProfileFrom = &Row;
				}
				else
				{
					const double Run = FVector2D::Distance(ProfileFrom->Point, Row.Point);
					if (Run >= 3.0)
					{
						const float Grade = (Row.Height - ProfileFrom->Height) / static_cast<float>(Run * 100.0);
						if (FMath::Abs(Grade) > 0.22f)
						{
							Steep.Add(FMath::Abs(Grade), Row.Point);
						}
						if (bHasGrade && Run <= 8.0 && FMath::Abs(Grade - LastGrade) > 0.1f)
						{
							Kinks.Add(FMath::Abs(Grade - LastGrade), Row.Point);
						}
						LastGrade = Grade;
						bHasGrade = true;
						ProfileFrom = &Row;
					}
				}
			}
			PreviousPoints = Points;
			PreviousHeights = Heights;
			if (Previous.Num() == Vertices.Num() && !(bPreviousBuried && Row.bBuried))
			{
				for (int32 Strip = 0; Strip + 1 < Vertices.Num(); ++Strip)
				{
					Mesh.AddQuad(0, Previous[Strip], Previous[Strip + 1], Vertices[Strip + 1], Vertices[Strip], FVector3f::UpVector);
				}
			}
			Previous = Vertices;
			bPreviousBuried = Row.bBuried;
		}
		auto Report = [&](const FFault& Fault, FFault& All, const TCHAR* What, const TCHAR* Unit, float Scale)
		{
			if (Fault.Count == 0)
			{
				return;
			}
			const FVector2D World = FGeo::ToWorld2D(Fault.Where);
			double NearestEdge = 0.0;
			float NearestSurface = 0.f;
			Geography.RoadSurfaceAt(Fault.Where, NearestEdge, NearestSurface);
			UE_LOG(LogIronveilContent, Warning, TEXT("Road check: road %d %s at %d places, the worst %.1f %s at world (%.0f, %.0f) (map %.1f, %.1f; ground %.0f, nearest road surface %.0f, %.1f m from its edge)."),
				RoadIndex, What, Fault.Count, Fault.Worst * Scale, Unit, World.X, World.Y, Fault.Where.X, Fault.Where.Y, Geography.HeightAt(Fault.Where), NearestSurface, NearestEdge);
			All.Add(Fault.Worst, Fault.Where);
			All.Count += Fault.Count - 1;
		};
		Report(Sinks, AllSinks, TEXT("has the ground showing through its surface"), TEXT("cm"), 1.f);
		Report(Floats, AllFloats, TEXT("has a verge standing clear of the ground"), TEXT("cm"), 1.f);
		Report(Steep, AllSteep, TEXT("climbs steeper than a road should"), TEXT("%"), 100.f);
		Report(Kinks, AllKinks, TEXT("changes grade suddenly"), TEXT("% of grade"), 100.f);
		RoadsWithFaults += (Sinks.Count + Floats.Count + Steep.Count + Kinks.Count) > 0 ? 1 : 0;
		const FString Name = PackagePrefix + FString::Printf(TEXT("%02d"), RoadIndex);
		UMaterialInterface* Material = Road.Kind == FGeo::FRoad::EKind::Highway ? Highway : (Road.bPaved ? Local : Track);
		UStaticMesh* Saved = IronveilMeshAssets::SaveStaticMesh(Name, { &Mesh }, { 1.f }, { Material }, EIronveilMeshCollision::Exact,
			FIronveilMeshCollisionShapes(), -1, /*bFullPrecisionUVs*/ true);
		bOk &= Saved != nullptr;
		OutMeshes.Add({ Saved, FVector(Origin.X, Origin.Y, 0.0), true });
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Road check: %d roads, %d points on them against the ground: %d with faults; ground through the surface at %d, verges clear of the ground at %d, too steep at %d, sudden changes of grade at %d."),
		Roads.Num(), Samples, RoadsWithFaults, AllSinks.Count, AllFloats.Count, AllSteep.Count, AllKinks.Count);
	return bOk;
}

void IronveilMapPlaces::AddShowcaseItems(FIronveilShowcaseList& Out)
{
	using IronveilMapShowcase::FaceWalk;
	Out.Add({ TEXT("Sheds and huts"), TEXT("Hangar (barrel roof)"), FVector2D(42.0, 28.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		BigShed(Kit, Center, FaceWalk, 4000.f, 2500.f, 1000.f, EMapSurface::CladOlive, EMapSurface::Galvanised, 1400.f, 750.f, true, ELootTier::Best, 4, 6201, ELootTheme::Military);
	} });
	Out.Add({ TEXT("Sheds and huts"), TEXT("Warehouse (pitched roof)"), FVector2D(42.0, 19.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		BigShed(Kit, Center, FaceWalk, 4000.f, 1600.f, 800.f, EMapSurface::CladTeal, EMapSurface::Galvanised, 1000.f, 600.f, false, ELootTier::Medium, 4, 6202, ELootTheme::Warehouse);
	} });
	Out.Add({ TEXT("Sheds and huts"), TEXT("Bunker"), FVector2D(12.0, 10.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { Bunker(Kit, Center, FaceWalk, 6203); } });
	Out.Add({ TEXT("Sheds and huts"), TEXT("Sentry box"), FVector2D(3.0, 3.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { SentryBox(Kit, Center, FaceWalk); } });
	Out.Add({ TEXT("Stairs, railings, walls and fences"), TEXT("Gate boom"), FVector2D(8.0, 2.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { GateBoom(Kit, Center, 0.f, 640.f); } });
	Out.Add({ TEXT("Stairs, railings, walls and fences"), TEXT("Wire fence with a gate"), FVector2D(24.0, 2.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Sagging(6204);
		FenceLine(Kit, Center - FVector2D(12.0, 0.0), Center + FVector2D(12.0, 0.0), 0.5, 4.0, false, &Sagging);
	} });
	Out.Add({ TEXT("Stairs, railings, walls and fences"), TEXT("Wall and railing fence with a gate"), FVector2D(24.0, 2.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FenceLine(Kit, Center - FVector2D(12.0, 0.0), Center + FVector2D(12.0, 0.0), 0.5, 4.0, true);
	} });
	Out.Add({ TEXT("Bridges and waterside"), TEXT("Mangrove jetty and its platform"), FVector2D(62.0, 38.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		// A short length of the Sundarbans' jetty on dry ground: its walkway, the platform and the stair down off it.
		MangroveJetty(Kit, Center - FVector2D(26.0, 3.0), FVector2D(1.0, 0.0), 44.0, 6205);
	} });
	Out.Add({ TEXT("Landmarks"), TEXT("Brick kiln and chimney"), FVector2D(54.0, 24.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(6220);
		BrickKiln(Kit, Center, 0.f, Random);
	} });
	Out.Add({ TEXT("Landmarks"), TEXT("Town garden (Old Town)"), FVector2D(40.0, 52.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(6230);
		TownGarden(Kit, Center, Random);
	} });
	Out.Add({ TEXT("Stairs, railings, walls and fences"), TEXT("Garden wall with a gateway"), FVector2D(12.0, 2.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		GardenWall(Kit, Center - FVector2D(6.0, 0.0), Center + FVector2D(6.0, 0.0), { { 6.0, 2.7 } });
	} });
	Out.Add({ TEXT("Props"), TEXT("Generator"), FVector2D(2.0, 2.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Kit.Mesh(EMapMesh::Generator, FTransform(FRotator(0.f, FaceWalk, 0.f), Kit.Geography.GroundAt(Center)), EMapCollision::Block, EMapCull::Prop);
	} });
	Out.Add({ TEXT("Props"), TEXT("Bollard light"), FVector2D(1.0, 1.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Kit.Mesh(EMapMesh::Bollard, FTransform(Kit.Geography.GroundAt(Center)), EMapCollision::Block, EMapCull::Small);
	} });
	Out.Add({ TEXT("Props"), TEXT("Litter bins, red and blue"), FVector2D(2.0, 1.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Kit.Mesh(EMapMesh::LitterBin, FTransform(FRotator(0.f, FaceWalk, 0.f), Kit.Geography.GroundAt(Center - FVector2D(0.4, 0.0))), EMapCollision::Block, EMapCull::Small);
		Kit.Mesh(EMapMesh::LitterBin, FTransform(FRotator(0.f, FaceWalk, 0.f), Kit.Geography.GroundAt(Center + FVector2D(0.4, 0.0))), EMapCollision::Block, EMapCull::Small,
			Kit.Art.Surface(EMapSurface::CanvasBlue));
	} });
	Out.Add({ TEXT("Props"), TEXT("Feeder pillar and cable"), FVector2D(6.0, 3.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FeederPillar(Kit, Kit.Geography.GroundAt(Center - FVector2D(2.5, 0.0)), 90.f, Center + FVector2D(2.5, 0.0), 0.f);
	} });
	Out.Add({ TEXT("Props"), TEXT("Burnt-out car"), FVector2D(6.0, 3.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		PlaceCarWreck(Kit, Center, FaceWalk, Kit.Art.Surface(EMapSurface::Rust));
	} });
	Out.Add({ TEXT("Props"), TEXT("Round bales, stacked"), FVector2D(6.0, 3.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { PlaceBaleStack(Kit, Center, FaceWalk, true); } });
	Out.Add({ TEXT("Props"), TEXT("Pallets, drums and a skip"), FVector2D(8.0, 3.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		// Its open side to the walk: the side a wall would be at turned away.
		FRandomStream Random(6240);
		PlaceYardClutter(Kit, Center, FaceWalk + 180.f, true, Random);
	} });
	Out.Add({ TEXT("Furniture"), TEXT("Plastic table and chairs"), FVector2D(3.0, 3.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Kit.Mesh(EMapMesh::PlasticTable, FTransform(Kit.Geography.GroundAt(Center)), EMapCollision::Block, EMapCull::Prop);
		for (int32 Chair = 0; Chair < 2; ++Chair)
		{
			const float Around = 60.f + Chair * 180.f;
			const FVector2D At = Center + FVector2D(FMath::Sin(FMath::DegreesToRadians(Around)), FMath::Cos(FMath::DegreesToRadians(Around))) * 0.85;
			Kit.Mesh(EMapMesh::PlasticChair, FTransform(FRotator(0.f, Around + 180.f, 0.f), Kit.Geography.GroundAt(At)), EMapCollision::Block, EMapCull::Prop);
		}
	} });
	Out.Add({ TEXT("Props"), TEXT("Old cannon"), FVector2D(4.0, 3.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { Cannon(Kit, Center, FaceWalk); } });
	Out.Add({ TEXT("Props"), TEXT("Pipe stack"), FVector2D(10.0, 3.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { PipeStack(Kit, Center, FaceWalk); } });
	Out.Add({ TEXT("Props"), TEXT("Timber stack"), FVector2D(7.0, 4.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { TimberStack(Kit, Center, FaceWalk); } });
	Out.Add({ TEXT("Vehicles, boats and aircraft"), TEXT("Hatchback"), FVector2D(5.0, 3.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(6210);
		ParkedCar(Kit, Center, 0.f, Random);
	} });
}
