#include "IronveilMapPlaces.h"

#include "Engine/StaticMesh.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapGeography.h"
#include "IronveilMapHouses.h"
#include "IronveilMapKit.h"
#include "IronveilMapLayout.h"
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
	 * A big single-storey shed (hangar, warehouse, factory hall): tall walls with a wide door in front and a small one
	 * behind, high windows, a curved (Barrel) or pitched roof, crates inside and loot.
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
		TArray<FMapOpening> Back = High;
		Back.Add({ W * 0.2f, 140.f, 0.f, 240.f, false });
		Wall(Kit, Frame, Walls, Walls, -W * 0.5f, W, D * 0.5f - T * 0.5f, 0.f, H, Back, 1.f, T);
		const FMapFrame Side = Frame.Child(FVector::ZeroVector, 90.f);
		const TArray<FMapOpening> SideOpenings = { { (D - 2.f * T) * 0.5f, 140.f, 0.f, 240.f, false }, { (D - 2.f * T) * 0.2f, 300.f, H - 300.f, H - 120.f, false } };
		Wall(Kit, Side, Walls, Walls, -D * 0.5f + T, D - 2.f * T, W * 0.5f - T * 0.5f, 0.f, H, SideOpenings, 1.f, T);
		Wall(Kit, Side, Walls, Walls, -D * 0.5f + T, D - 2.f * T, -W * 0.5f + T * 0.5f, 0.f, H, SideOpenings, -1.f, T);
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
				const float Width = 2.f * Radius * FMath::Sin(Spread / Panels) + 12.f;
				Kit.Box(Frame, Roof, FVector(0.f, Radius * FMath::Sin(Angle), CenterZ + Radius * FMath::Cos(Angle)), FVector(W + 60.f, Width, 10.f), FQuat(FVector::ForwardVector, -Angle));
			}
			// Fill the curved ends above the walls with stepped panels.
			for (const float End : { -1.f, 1.f })
			{
				for (int32 Step = 0; Step < 4; ++Step)
				{
					// Each step as wide as the arc at its middle height.
					const float Rise = Radius * (1.f - FMath::Cos(Spread));
					const float Middle = H + Rise * (Step + 0.5f) / 4.f;
					const float HalfWidth = FMath::Sqrt(FMath::Max(Radius * Radius - FMath::Square(Middle - CenterZ), 0.f));
					Kit.Box(Frame, Walls, FVector(End * (W * 0.5f - T * 0.5f), 0.f, Middle), FVector(T, HalfWidth * 2.f, Rise / 4.f));
				}
			}
		}
		else
		{
			const float Pitch = FMath::DegreesToRadians(14.f);
			const float Half = D * 0.5f + 40.f;
			const float Rise = D * 0.5f * FMath::Tan(Pitch);
			for (const float SideSign : { -1.f, 1.f })
			{
				Kit.Box(Frame, Roof, FVector(0.f, SideSign * Half * 0.5f, H + Rise - Half * 0.5f * FMath::Tan(Pitch) + 5.f), FVector(W + 80.f, Half / FMath::Cos(Pitch), 10.f), FQuat(FVector::ForwardVector, -SideSign * Pitch));
			}
			for (const float End : { -1.f, 1.f })
			{
				for (int32 Step = 0; Step < 3; ++Step)
				{
					const float HalfWidth = (D * 0.5f - T) * (1.f - (Step + 0.5f) / 3.f);
					Kit.Box(Frame, Walls, FVector(End * (W * 0.5f - T * 0.5f), 0.f, H + Rise * (Step + 0.5f) / 3.f), FVector(T, HalfWidth * 2.f, Rise / 3.f));
				}
			}
		}
		// Crates for cover and the loot among them.
		// A stack or two of goods against the back wall: what a store holds, not crates strewn over its floor.
		for (int32 Stack = 0; Stack < 2; ++Stack)
		{
			const FVector Spot(Random.FRandRange(-W * 0.35f, W * 0.35f), D * 0.5f - 160.f, 0.f);
			const int32 Height = Random.RandRange(1, 2);
			for (int32 Level = 0; Level < Height; ++Level)
			{
				Kit.Box(Frame, Level % 2 ? EMapSurface::WoodDark : EMapSurface::Wood, Spot + FVector(0.f, 0.f, 60.f + Level * 120.f), FVector(120.f), FQuat(FVector::UpVector, Random.FRandRange(-0.2f, 0.2f)),
					EMapCollision::Block, EMapCull::Prop);
			}
		}
		for (int32 Spot = 0; Spot < LootSpots; ++Spot)
		{
			Kit.Loot(Frame.World(FVector(Random.FRandRange(-W * 0.42f, W * 0.42f), Random.FRandRange(-D * 0.4f, D * 0.4f), 0.f)), Loot, Random, Theme);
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
		// A curved wall of sandbags in front.
		for (int32 Bag = 0; Bag < 14; ++Bag)
		{
			const float Angle = FMath::DegreesToRadians(-70.f + 140.f * Bag / 13.f);
			const FVector Spot(FMath::Sin(Angle) * 520.f, -D * 0.5f - FMath::Cos(Angle) * 220.f - 80.f, 0.f);
			for (int32 Row = 0; Row < 3; ++Row)
			{
				Kit.Box(Frame, EMapSurface::Sandbag, Spot + FVector(0.f, 0.f, 15.f + Row * 30.f), FVector(70.f, 40.f, 30.f), FQuat(FVector::UpVector, -Angle), EMapCollision::Block, EMapCull::Prop);
			}
		}
		Kit.Loot(Frame.World(FVector(0.f, 40.f, 0.f)), ELootTier::Good, Random);
	}

	/** Planks on posts a metre above the ground and water, with rails, from point to point. */
	void Walkway(FIronveilMapKit& Kit, const TArray<FVector2D>& Points, float Width, float Lift, EMapSurface Deck, EMapSurface Posts)
	{
		for (int32 Index = 0; Index + 1 < Points.Num(); ++Index)
		{
			const FVector2D A = Points[Index];
			const FVector2D B = Points[Index + 1];
			const double Length = FVector2D::Distance(A, B);
			const int32 Spans = FMath::Max(1, FMath::CeilToInt(Length / 4.0));
			const FVector2D Along = (B - A) / Length;
			const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Along.X, Along.Y));
			for (int32 Span = 0; Span < Spans; ++Span)
			{
				const FVector2D P = A + Along * (Length * (Span + 0.5) / Spans);
				const float Ground = Kit.Geography.HeightAt(P);
				const float Top = FMath::Max(Ground, FGeo::WaterLevel) + Lift;
				const FVector2D World = FGeo::ToWorld2D(P);
				const FMapFrame Frame(FVector(World.X, World.Y, Top), Yaw);
				Kit.Box(Frame, Deck, FVector(0.f, 0.f, -4.f), FVector(Length / Spans * 100.f + 4.f, Width, 8.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				for (const float Side : { -1.f, 1.f })
				{
					const float PostHeight = Top - Ground + 60.f + 90.f;
					Kit.Box(Frame, Posts, FVector(0.f, Side * (Width * 0.5f - 6.f), 90.f - PostHeight * 0.5f), FVector(12.f, 12.f, PostHeight), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
					Kit.Box(Frame, Posts, FVector(0.f, Side * (Width * 0.5f - 6.f), 88.f), FVector(Length / Spans * 100.f, 6.f, 6.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
				}
			}
			Kit.Marks.AddRect((A + B) * 0.5, FVector2D(Length * 0.5, Width / 200.0), 90.f - Yaw, FLinearColor(0.55f, 0.42f, 0.28f));
			Kit.Reserve((A + B) * 0.5, FVector2D(Length * 0.5, Width / 200.0), Yaw, 1.5);
		}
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

	/** A town house design: shops, townhouses, flats and terraces round the square, family houses and semis beyond. */
	EHouseDesign PickTownDesign(FRandomStream& Random, bool bInner)
	{
		const float Roll = Random.FRand();
		if (bInner)
		{
			return Roll < 0.3f ? EHouseDesign::Townhouse : (Roll < 0.52f ? EHouseDesign::CornerShop : (Roll < 0.67f ? EHouseDesign::Apartments
				: (Roll < 0.85f ? EHouseDesign::TerraceRow : EHouseDesign::FamilyHouse)));
		}
		return Roll < 0.25f ? EHouseDesign::FamilyHouse : (Roll < 0.48f ? EHouseDesign::SemiDetached : (Roll < 0.63f ? EHouseDesign::TerraceRow
			: (Roll < 0.78f ? EHouseDesign::Townhouse : (Roll < 0.9f ? EHouseDesign::Villa : EHouseDesign::CornerShop))));
	}

	/** A small hatchback parked at the kerb, in one of a few everyday paints. */
	void ParkedCar(FIronveilMapKit& Kit, const FVector2D& P, float Yaw, FRandomStream& Random)
	{
		const EMapSurface Paints[] = { EMapSurface::PaintWhite, EMapSurface::PaintBlack, EMapSurface::CanvasRed, EMapSurface::PaintBlue, EMapSurface::ContainerGrey };
		const EMapSurface Paint = Paints[Random.RandRange(0, 4)];
		const FMapFrame Frame(Kit.Geography.GroundAt(P), Yaw);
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

	// ---------------------------------------------------------------------------------------------------------------
	// The places.

	void BuildVillage(FIronveilMapKit& Kit)
	{
		FRandomStream Random(1101);
		const EMapSurface Walls[] = { EMapSurface::TinRust, EMapSurface::PlasterCream, EMapSurface::PlasterTerracotta, EMapSurface::TinGrey, EMapSurface::BrickOld };
		const EMapSurface Roofs[] = { EMapSurface::TinRust, EMapSurface::TinGrey, EMapSurface::TinRed, EMapSurface::TinGreen, EMapSurface::TinBlue };

		// The haat: two rows of open market stalls at the lanes' crossing.
		for (int32 Stall = 0; Stall < 4; ++Stall)
		{
			const FVector2D P(378.0 + (Stall % 4) * 9.0, 1624.0 + (Stall / 4) * 12.0);
			const float Yaw = Stall / 4 == 0 ? FaceNorth : FaceSouth;
			const FVector Base = Kit.Geography.GroundAt(P);
			const FMapFrame Frame(Base, Yaw);
			for (const FVector2D& Post : { FVector2D(-140, -110), FVector2D(140, -110), FVector2D(-140, 110), FVector2D(140, 110) })
			{
				Kit.Box(Frame, EMapSurface::Bamboo, FVector(Post.X, Post.Y, 120.f), FVector(10.f, 10.f, 240.f + (Post.Y < 0 ? 30.f : 0.f)), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
			Kit.Box(Frame, Roofs[Stall % 5], FVector(0.f, 0.f, 255.f), FVector(330.f, 270.f, 6.f), FQuat(FVector::ForwardVector, 0.12f));
			Kit.Box(Frame, EMapSurface::Wood, FVector(0.f, -40.f, 40.f), FVector(250.f, 100.f, 80.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			const EMapSurface Goods[] = { EMapSurface::CanvasYellow, EMapSurface::CanvasRed, EMapSurface::PlasterMint, EMapSurface::PlasterOchre };
			for (int32 Pile = 0; Pile < 3; ++Pile)
			{
				Kit.Box(Frame, Goods[(Stall + Pile) % 4], FVector(-80.f + Pile * 80.f, -40.f, 95.f), FVector(55.f, 55.f, 30.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			}
			Kit.Footprint(P, FVector2D(1.6, 1.3), Yaw, FLinearColor(0.7f, 0.55f, 0.35f));
			if (Stall % 3 == 0)
			{
				Kit.Loot(Base, ELootTier::Basic, Random, ELootTheme::Commercial);
			}
		}

		// Homes round the lanes, square to them, with gardens and a field's width between neighbours: cottages,
		// farmhouses, family houses, bungalows, a barn house, a pair of semis and one villa.
		const EHouseDesign VillageDesigns[] = { EHouseDesign::Cottage, EHouseDesign::Farmhouse, EHouseDesign::FamilyHouse, EHouseDesign::Bungalow,
			EHouseDesign::BarnHouse, EHouseDesign::Villa, EHouseDesign::Cottage, EHouseDesign::Farmhouse };
		int32 Built = 0;
		for (int32 Attempt = 0; Attempt < 500 && Built < UE_ARRAY_COUNT(VillageDesigns); ++Attempt)
		{
			const EHouseDesign Design = VillageDesigns[Built];
			const FVector2D Half = IronveilMapHouses::HalfSize(Design);
			const FVector2D P(Random.FRandRange(150.0, 560.0), Random.FRandRange(1500.0, 1810.0));
			const float Yaw = Random.RandRange(0, 3) * 90.f;
			// A field's width between neighbours: homes are farms and cottages apart, not a street.
			bool bClear = CanBuild(Kit, P, Yaw, Half.X + 14.0, Half.Y + 14.0, 4.0) && !FGeo::IsPaddy(P);
			for (const FVector3d& Pond : Kit.Geography.GetPonds())
			{
				bClear &= FVector2D::Distance(FGeo::Shifted(P), FVector2D(Pond.X, Pond.Y)) > Pond.Z + 12.0;
			}
			if (!bClear)
			{
				continue;
			}
			IronveilMapHouses::Build(Kit, Design, P, Yaw, ELootTier::Basic, 2000 + Built * 11);
			// A shade tree in the back garden.
			const FVector2D Tree = P + DirectionOf(Yaw + 90.f) * (Half.Y + 5.0) + DirectionOf(Yaw) * Random.FRandRange(-Half.X, Half.X);
			if (Kit.IsFree(Tree, 1.5) && !Kit.Geography.IsWater(Tree, 20.f))
			{
				Kit.Mesh(EMapMesh::TreeBroad, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(Tree, -15.f), FVector(Random.FRandRange(0.85f, 1.1f))),
					EMapCollision::Block, EMapCull::Tree);
				Kit.Marks.AddDot(Tree, 4.f, TreeMark);
				Kit.Reserve(Tree, FVector2D(1.0, 1.0), 0.f, 0.5);
			}
			++Built;
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Village: %d homes."), Built);

		// Raised earth paths between the paddies, every 30 m.
		struct FField { FVector2D Min; FVector2D Max; };
		const FField Fields[] = { { { 170, 1490 }, { 300, 1570 } }, { { 440, 1495 }, { 580, 1590 } }, { { 120, 1755 }, { 240, 1850 } }, { { 500, 1775 }, { 610, 1860 } } };
		for (const FField& Field : Fields)
		{
			for (double X = Field.Min.X; X <= Field.Max.X + 0.1; X += 30.0)
			{
				for (double Y = Field.Min.Y; Y < Field.Max.Y; Y += 10.0)
				{
					const FVector2D P(X, Y + 5.0);
					if (!Kit.Geography.IsWater(P, 10.f))
					{
						Kit.Box(EMapSurface::Earth, Kit.Geography.GroundAt(P, 10.f), FVector(1000.f, 60.f, 40.f), FQuat(FVector::UpVector, 0.f), EMapCollision::None, EMapCull::Small);
					}
				}
			}
			for (double Y = Field.Min.Y; Y <= Field.Max.Y + 0.1; Y += 30.0)
			{
				for (double X = Field.Min.X; X < Field.Max.X; X += 10.0)
				{
					const FVector2D P(X + 5.0, Y);
					if (!Kit.Geography.IsWater(P, 10.f))
					{
						Kit.Box(EMapSurface::Earth, Kit.Geography.GroundAt(P, 10.f), FVector(60.f, 1000.f, 40.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
					}
				}
			}
			Kit.Reserve((Field.Min + Field.Max) * 0.5, (Field.Max - Field.Min) * 0.5, FaceNorth, 0.0);
		}
	}

	/** A bamboo footbridge over a river at deck height above the water. */
	void BambooBridge(FIronveilMapKit& Kit, const FVector2D& From, const FVector2D& To)
	{
		const double Length = FVector2D::Distance(From, To);
		const FVector2D Along = (To - From) / Length;
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Along.X, Along.Y));
		const int32 Spans = FMath::CeilToInt(Length / 3.0);
		for (int32 Span = 0; Span < Spans; ++Span)
		{
			const double T = (Span + 0.5) / Spans;
			const FVector2D P = From + Along * Length * T;
			// Arching a little over the middle.
			const float Top = FMath::Max(Kit.Geography.HeightAt(From), Kit.Geography.HeightAt(To)) + 60.f + 80.f * FMath::Sin(PI * T);
			const FVector2D World = FGeo::ToWorld2D(P);
			const FMapFrame Frame(FVector(World.X, World.Y, Top), Yaw);
			Kit.Box(Frame, EMapSurface::Bamboo, FVector(0.f, 0.f, -5.f), FVector(Length / Spans * 100.f + 6.f, 130.f, 10.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			const float Ground = Kit.Geography.HeightAt(P);
			const float Post = Top - Ground + 100.f;
			Kit.Box(Frame, EMapSurface::Bamboo, FVector(0.f, -70.f, 100.f - Post * 0.5f), FVector(8.f, 8.f, Post), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			Kit.Box(Frame, EMapSurface::Bamboo, FVector(0.f, -70.f, 95.f), FVector(Length / Spans * 100.f, 6.f, 6.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		}
		Kit.Marks.AddRect((From + To) * 0.5, FVector2D(Length * 0.5, 0.8), 90.f - Yaw, FLinearColor(0.62f, 0.5f, 0.3f));
	}

	/** A bamboo footbridge across the water at Middle along Direction, from the first firm ground on each bank. */
	void FootbridgeAcross(FIronveilMapKit& Kit, const FVector2D& Middle, const FVector2D& Direction)
	{
		if (!Kit.Geography.IsWater(Middle))
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("Footbridge at (%.0f, %.0f) is not over water."), Middle.X, Middle.Y);
			return;
		}
		const auto Bank = [&](double Sign)
		{
			FVector2D P = Middle;
			for (int32 Step = 0; Step < 90 && Kit.Geography.IsWater(P, 60.f); ++Step)
			{
				P += Direction * Sign;
			}
			return P + Direction * Sign * 2.0;
		};
		const FVector2D From = Bank(-1.0);
		const FVector2D To = Bank(1.0);
		BambooBridge(Kit, From, To);
		Kit.Reserve((From + To) * 0.5, FVector2D(FVector2D::Distance(From, To) * 0.5 + 3.0, 1.5), FMath::RadiansToDegrees(FMath::Atan2(Direction.X, Direction.Y)), 1.0);
		UE_LOG(LogIronveilContent, Display, TEXT("Footbridge from (%.0f, %.0f) to (%.0f, %.0f), %.0f m."), From.X, From.Y, To.X, To.Y, FVector2D::Distance(From, To));
	}

	void BuildCantonment(FIronveilMapKit& Kit)
	{
		FRandomStream Random(1201);
		const FVector2D Center(450.0, 1330.0);
		const FVector2D Half(145.0, 105.0);
		// The fence: a low wall with posts and two rails above it, gates north and east.
		auto FenceSide = [&](const FVector2D& A, const FVector2D& B, double GateAt, double GateWidth)
		{
			const double Length = FVector2D::Distance(A, B);
			const FVector2D Along = (B - A) / Length;
			const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Along.X, Along.Y));
			for (double S = 0.0; S < Length; S += 4.0)
			{
				const double Mid = S + 2.0;
				if (GateWidth > 0.0 && FMath::Abs(Mid - GateAt) < GateWidth * 0.5)
				{
					continue;
				}
				const FVector2D P = A + Along * Mid;
				const FVector Base = Kit.Geography.GroundAt(P);
				const FMapFrame Frame(Base, Yaw);
				Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, 0.f, 50.f), FVector(400.f, 25.f, 120.f));
				Kit.Box(Frame, EMapSurface::Metal, FVector(-200.f, 0.f, 150.f), FVector(10.f, 10.f, 300.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				Kit.Box(Frame, EMapSurface::Metal, FVector(0.f, 0.f, 190.f), FVector(400.f, 5.f, 5.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				Kit.Box(Frame, EMapSurface::Metal, FVector(0.f, 0.f, 260.f), FVector(400.f, 5.f, 5.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
			Kit.Marks.AddRect((A + B) * 0.5, FVector2D(Length * 0.5, 0.4), 90.f - Yaw, FLinearColor(0.45f, 0.45f, 0.43f));
		};
		const FVector2D SW = Center - Half;
		const FVector2D NE = Center + Half;
		FenceSide(FVector2D(SW.X, NE.Y), NE, Half.X, 12.0);
		FenceSide(SW, FVector2D(NE.X, SW.Y), 0.0, 0.0);
		FenceSide(SW, FVector2D(SW.X, NE.Y), 0.0, 0.0);
		FenceSide(FVector2D(NE.X, SW.Y), NE, Half.Y, 10.0);

		// The parade ground, barracks along the north, the hangar south-east, an office, bunkers and towers.
		const FVector Parade = Kit.Geography.GroundAt(FVector2D(440.0, 1300.0));
		Kit.Box(EMapSurface::ConcreteDark, Parade + FVector(0.f, 0.f, -10.f), FVector(4000.f, 6000.f, 40.f));
		Kit.Footprint(FVector2D(440.0, 1300.0), FVector2D(30.0, 20.0), FaceNorth, FLinearColor(0.62f, 0.62f, 0.6f));
		// Two barracks of different ages, not a row of copies: the old brick block and a shorter concrete one.
		struct FBarracks { FVector2D Center; float Width; EMapSurface Wall; EMapSurface Trim; EMapSurface Roof; };
		const FBarracks Barracks[] = {
			{ { 370.0, 1405.0 }, 3000.f, EMapSurface::BrickRed, EMapSurface::PlasterWhite, EMapSurface::TinGreen },
			{ { 370.0, 1353.0 }, 2200.f, EMapSurface::Concrete, EMapSurface::PaintGreen, EMapSurface::TinRust },
		};
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Barracks); ++Index)
		{
			FBuildingSpec Spec;
			Spec.Center = Barracks[Index].Center;
			Spec.Yaw = FaceSouth;
			Spec.Width = Barracks[Index].Width;
			Spec.Depth = 900.f;
			Spec.Wall = Barracks[Index].Wall;
			Spec.Trim = Barracks[Index].Trim;
			Spec.Roof = Barracks[Index].Roof;
			Spec.RoofKind = FBuildingSpec::ERoof::Gable;
			Spec.Loot = ELootTier::Good;
			Spec.LootSpotsPerFloor = 3;
			Spec.Seed = 3000 + Index;
			Spec.MapColor = RoofColor(Spec.Roof);
			Building(Kit, Spec);
		}
		{
			FBuildingSpec Spec;
			Spec.Center = FVector2D(530.0, 1400.0);
			Spec.Yaw = FaceSouth;
			Spec.Width = 1600.f;
			Spec.Depth = 1000.f;
			Spec.Floors = 2;
			Spec.Wall = EMapSurface::PlasterCream;
			Spec.Trim = EMapSurface::PlasterWhite;
			Spec.RoofKind = FBuildingSpec::ERoof::Flat;
			Spec.bRoofAccess = true;
			Spec.Loot = ELootTier::Best;
			Spec.LootSpotsPerFloor = 2;
			Spec.Seed = 3100;
			Building(Kit, Spec);
		}
		BigShed(Kit, FVector2D(530.0, 1262.0), FaceNorth, 4000.f, 2500.f, 1000.f, EMapSurface::TinGrey, EMapSurface::TinGrey, 1400.f, 750.f, true, ELootTier::Best, 4, 3200, ELootTheme::Military);
		Vehicle(Kit, Kit.Geography.GroundAt(FVector2D(520.0, 1262.0)), 0.f, false, 3201);
		Vehicle(Kit, Kit.Geography.GroundAt(FVector2D(420.0, 1290.0)), 75.f, false, 3202);
		Bunker(Kit, FVector2D(330.0, 1245.0), FaceSouth, 3300);
		Bunker(Kit, FVector2D(590.0, 1330.0), FaceEast, 3302);
		StairTower(Kit, FVector2D(312.0, 1428.0), 0.f, 1100.f, EMapSurface::Concrete, EMapSurface::TinGreen, ELootTier::Best, 3401);
		StairTower(Kit, FVector2D(588.0, 1232.0), 0.f, 1200.f, EMapSurface::Concrete, EMapSurface::TinRust, ELootTier::Good, 3403);
		for (int32 Crate = 0; Crate < 6; ++Crate)
		{
			const FVector2D P(Random.FRandRange(330.0, 570.0), Random.FRandRange(1240.0, 1320.0));
			if (Kit.IsFree(P, 2.0))
			{
				Kit.Box(EMapSurface::Sandbag, Kit.Geography.GroundAt(P, 45.f), FVector(400.f, 60.f, 90.f), FQuat(FVector::UpVector, Random.FRand() * PI), EMapCollision::Block, EMapCull::Prop);
			}
		}
	}

	void BuildBrickFields(FIronveilMapKit& Kit)
	{
		FRandomStream Random(1301);
		// Bull's-trench kilns: a long oval of brick round a tall chimney.
		// Two, one a size smaller: a pair of the same kiln would read as a copy.
		struct FKiln { FVector2D Center; float Width; float Depth; };
		const FKiln Kilns[] = { { { 300.0, 820.0 }, 5000.f, 2000.f }, { { 545.0, 1012.0 }, 3600.f, 1600.f } };
		for (const FKiln& Kiln : Kilns)
		{
			const FVector2D P = Kiln.Center;
			const float Yaw = FaceNorth;
			const float W = Kiln.Width;
			const float D = Kiln.Depth;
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
		// Green bricks drying in waist-high rows and fired bricks in square stacks, scattered with wide lanes between:
		// cover to crouch behind that can be seen and shot over. Every row has its own length and height and only some
		// are roofed, so the yard reads as a working yard rather than a grid of copies.
		int32 Rows = 0;
		int32 Stacks = 0;
		for (double Y = 852.0; Y < 985.0; Y += 22.0)
		{
			for (double X = 372.0; X < 620.0; X += 42.0)
			{
				const FVector2D P(X + Random.FRandRange(6.0, 18.0), Y + Random.FRandRange(-4.0, 4.0));
				const bool bStack = Random.FRand() < 0.4f;
				const float Length = bStack ? Random.FRandRange(200.f, 380.f) : Random.FRandRange(800.f, 2000.f);
				const float Width = bStack ? Random.FRandRange(160.f, 260.f) : 110.f;
				const float Height = bStack ? Random.FRandRange(120.f, 180.f) : Random.FRandRange(70.f, 120.f);
				const float Yaw = bStack ? Random.FRandRange(0.f, 180.f) : FaceNorth + Random.FRandRange(-5.f, 5.f);
				if (Random.FRand() < 0.45f || !CanPlace(Kit, P, Yaw, Length / 200.0, Width / 200.0, 3.0))
				{
					continue;
				}
				const FMapFrame Frame(Kit.Geography.GroundAt(P), Yaw);
				const EMapSurface Look = bStack && Random.FRand() < 0.5f ? EMapSurface::BrickOld : EMapSurface::BrickRed;
				Kit.Box(Frame, Look, FVector(0.f, 0.f, Height * 0.5f - 5.f), FVector(Length, Width, Height), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				if (!bStack && Random.FRand() < 0.4f)
				{
					// A tin sheet over some rows against the rain.
					Kit.Box(Frame, EMapSurface::TinGrey, FVector(0.f, 0.f, Height + 2.f), FVector(Length + 40.f, 150.f, 4.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
				}
				Kit.Marks.AddRect(P, FVector2D(Length, Width) / 200.0, 90.f - Yaw, FLinearColor(0.66f, 0.38f, 0.3f));
				Kit.Reserve(P, FVector2D(Length, Width) / 200.0, Yaw, 0.4);
				if (bStack)
				{
					++Stacks;
				}
				else
				{
					++Rows;
				}
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brick fields: %d drying rows and %d stacks."), Rows, Stacks);
		// Open workers' sheds.
		for (const FVector2D& P : { FVector2D(250.0, 940.0), FVector2D(600.0, 870.0) })
		{
			const FVector Base = Kit.Geography.GroundAt(P);
			const FMapFrame Frame(Base, FaceNorth);
			for (const FVector2D& Post : { FVector2D(-600, -300), FVector2D(600, -300), FVector2D(-600, 300), FVector2D(600, 300), FVector2D(0, -300), FVector2D(0, 300) })
			{
				Kit.Box(Frame, EMapSurface::Bamboo, FVector(Post.X, Post.Y, 150.f), FVector(14.f, 14.f, 300.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
			Kit.Box(Frame, EMapSurface::TinRust, FVector(0.f, 0.f, 310.f), FVector(1300.f, 700.f, 6.f), FQuat(FVector::ForwardVector, 0.1f));
			Kit.Footprint(P, FVector2D(6.5, 3.5), FaceNorth, RoofColor(EMapSurface::TinRust));
			Kit.Loot(Base, ELootTier::Medium, Random, ELootTheme::Industrial);
		}
		// The garment factory: four open floors of work tables, stairs to the roof.
		FBuildingSpec Factory;
		Factory.Center = FVector2D(680.0, 930.0);
		Factory.Yaw = FaceNorth;
		Factory.Width = 5000.f;
		Factory.Depth = 3600.f;
		Factory.Floors = 4;
		Factory.FloorHeight = 340.f;
		Factory.Wall = EMapSurface::Concrete;
		Factory.Trim = EMapSurface::PaintWhite;
		Factory.RoofKind = FBuildingSpec::ERoof::Flat;
		Factory.bRoofAccess = true;
		Factory.bWorkTables = true;
		Factory.bRoofTanks = true;
		Factory.Loot = ELootTier::Medium;
		Factory.LootTheme = ELootTheme::Industrial;
		Factory.LootSpotsPerFloor = 3;
		Factory.Seed = 3500;
		Building(Kit, Factory);
	}

	void BuildSundarbans(FIronveilMapKit& Kit)
	{
		FRandomStream Random(1401);
		FBuildingSpec Office;
		Office.Center = FVector2D(420.0, 560.0);
		Office.Yaw = FaceSouth;
		Office.Width = 1200.f;
		Office.Depth = 800.f;
		Office.Wall = EMapSurface::PlasterCream;
		Office.Trim = EMapSurface::WoodDark;
		Office.Roof = EMapSurface::TinGreen;
		Office.RoofKind = FBuildingSpec::ERoof::Gable;
		Office.Loot = ELootTier::Basic;
		Office.LootSpotsPerFloor = 2;
		Office.Seed = 3600;
		Office.MapColor = RoofColor(Office.Roof);
		Building(Kit, Office);
		StairTower(Kit, FVector2D(250.0, 450.0), 15.f, 1500.f, EMapSurface::Wood, EMapSurface::TinGreen, ELootTier::Medium, 3601);
		Walkway(Kit, { { 420.0, 552.0 }, { 360.0, 530.0 }, { 300.0, 515.0 }, { 262.0, 462.0 } }, 160.f, 110.f, EMapSurface::Wood, EMapSurface::WoodDark);
		Walkway(Kit, { { 430.0, 552.0 }, { 500.0, 520.0 }, { 570.0, 480.0 } }, 160.f, 110.f, EMapSurface::Wood, EMapSurface::WoodDark);
		Walkway(Kit, { { 300.0, 515.0 }, { 330.0, 440.0 } }, 140.f, 100.f, EMapSurface::Wood, EMapSurface::WoodDark);
		for (const FVector2D& Spot : { FVector2D(360.0, 530.0), FVector2D(570.0, 480.0), FVector2D(330.0, 445.0) })
		{
			const float Ground = FMath::Max(Kit.Geography.HeightAt(Spot), FGeo::WaterLevel);
			Kit.Loot(FVector(FGeo::ToWorld2D(Spot), Ground + 110.f), ELootTier::Basic, Random);
		}
	}

	void BuildTeaGardens(FIronveilMapKit& Kit)
	{
		FRandomStream Random(1501);
		FBuildingSpec Factory;
		Factory.Center = FVector2D(1420.0, 1672.0);
		Factory.Yaw = FaceSouth;
		Factory.Width = 4000.f;
		Factory.Depth = 2400.f;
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

		// Workers' homes below the factory: three, each its own size and limewash.
		struct FWorkersHome { FVector2D Center; float Width; EMapSurface Wall; EMapSurface Roof; };
		const FWorkersHome Homes[] = {
			{ { 1330.0, 1612.0 }, 800.f, EMapSurface::PlasterMint, EMapSurface::TinRust },
			{ { 1354.0, 1616.0 }, 1000.f, EMapSurface::PlasterOchre, EMapSurface::TinBlue },
			{ { 1380.0, 1611.0 }, 700.f, EMapSurface::PlasterWhite, EMapSurface::TinRed },
		};
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Homes); ++Index)
		{
			const FVector2D P = Homes[Index].Center;
			if (!CanBuild(Kit, P, FaceSouth, Homes[Index].Width / 200.0 + 0.5, 3.0, 2.0))
			{
				continue;
			}
			FBuildingSpec Spec;
			Spec.Center = P;
			Spec.Yaw = FaceSouth;
			Spec.Width = Homes[Index].Width;
			Spec.Depth = 550.f;
			Spec.FloorHeight = 300.f;
			Spec.Wall = Homes[Index].Wall;
			Spec.Trim = EMapSurface::WoodDark;
			Spec.Roof = Homes[Index].Roof;
			Spec.RoofKind = FBuildingSpec::ERoof::Shed;
			Spec.Loot = ELootTier::Basic;
			Spec.Seed = 3710 + Index;
			Spec.MapColor = RoofColor(Spec.Roof);
			Building(Kit, Spec);
		}

		// Tea bushes in rows along the slopes, with shade trees here and there and unplanted patches.
		int32 Rows = 0;
		for (double Y = 1506.0; Y < 1880.0; Y += 3.0)
		{
			for (double X = 1106.0; X < 1820.0; X += 10.0)
			{
				const FVector2D P(X + Random.FRandRange(-1.0, 1.0), Y);
				if (Kit.Geography.RoadDistance(P) < 4.0 || !Kit.IsFree(P, 1.5) || Kit.Geography.IsWater(P, 60.f) || Kit.Geography.SlopeAt(P) > 0.4f)
				{
					continue;
				}
				// Bare and fallow patches between the planted blocks, so the slopes are not one carpet of the same row.
				const double Patch = FMath::PerlinNoise2D(FVector2D(X / 120.0, Y / 120.0));
				if (Patch < -0.02)
				{
					continue;
				}
				// Rows follow the contour: square to the slope's direction, east-west on the flat.
				const double Step = 3.0;
				const float DX = Kit.Geography.HeightAt(P + FVector2D(Step, 0.0)) - Kit.Geography.HeightAt(P - FVector2D(Step, 0.0));
				const float DY = Kit.Geography.HeightAt(P + FVector2D(0.0, Step)) - Kit.Geography.HeightAt(P - FVector2D(0.0, Step));
				float Yaw = 90.f;
				if (FMath::Abs(DX) + FMath::Abs(DY) > 8.f)
				{
					const FVector2D Contour = FVector2D(-DY, DX).GetSafeNormal();
					Yaw = FMath::RadiansToDegrees(FMath::Atan2(Contour.X, Contour.Y));
				}
				Kit.Mesh(EMapMesh::TeaRow, FTransform(FRotator(0.f, Yaw, 0.f), Kit.Geography.GroundAt(P, -8.f), FVector(Random.FRandRange(0.8f, 1.3f), Random.FRandRange(0.85f, 1.15f), Random.FRandRange(0.8f, 1.15f))),
					EMapCollision::None, EMapCull::Small, nullptr, false);
				Kit.Marks.AddDot(P, 1.3f, FLinearColor(0.32f, 0.5f, 0.24f));
				++Rows;
			}
		}
		for (double Y = 1520.0; Y < 1870.0; Y += 28.0)
		{
			for (double X = 1120.0; X < 1810.0; X += 28.0)
			{
				const FVector2D P(X + Random.FRandRange(-8.0, 8.0), Y + Random.FRandRange(-8.0, 8.0));
				if (Random.FRand() < 0.22f && Kit.IsFree(P, 2.0) && Kit.Geography.RoadDistance(P) > 4.0 && !Kit.Geography.IsWater(P, 60.f))
				{
					Kit.Mesh(EMapMesh::TreeRain, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(P, -10.f), FVector(Random.FRandRange(0.7f, 1.f))),
						EMapCollision::Block, EMapCull::Tree);
					Kit.Marks.AddDot(P, 6.f, TreeMark);
					Kit.Reserve(P, FVector2D(1.0), 0.f, 0.0);
				}
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Tea gardens: %d rows of bushes."), Rows);
	}

	void BuildOldTown(FIronveilMapKit& Kit)
	{
		FRandomStream Random(1601);
		// The covered bazaar first: a 60 x 40 m roof on columns over rows of stalls.
		const FVector2D Bazaar(1255.0, 1315.0);
		{
			const float W = 6000.f;
			const float D = 4000.f;
			float Lowest = 0.f;
			const float Floor = GroundUnder(Kit, Bazaar, FaceSouth, W, D, Lowest) + 20.f;
			const FVector2D World = FGeo::ToWorld2D(Bazaar);
			const FMapFrame Frame(FVector(World.X, World.Y, Floor), FaceSouth);
			Kit.Footprint(Bazaar, FVector2D(W, D) / 200.0, FaceSouth, FLinearColor(0.66f, 0.6f, 0.52f));
			Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(0.f, 0.f, -(Floor - Lowest + 50.f) * 0.5f), FVector(W + 20.f, D + 20.f, Floor - Lowest + 50.f));
			// Columns about 10 m apart: enough to carry the roof without a forest of them.
			for (int32 ColumnX = 0; ColumnX <= 6; ++ColumnX)
			{
				for (int32 ColumnY = 0; ColumnY <= 4; ++ColumnY)
				{
					const float X = -W * 0.5f + 100.f + (W - 200.f) * ColumnX / 6.f;
					const float Y = -D * 0.5f + 100.f + (D - 200.f) * ColumnY / 4.f;
					Kit.Box(Frame, EMapSurface::Concrete, FVector(X, Y, 350.f), FVector(50.f, 50.f, 700.f));
				}
			}
			Slab(Kit, Frame, EMapSurface::Concrete, FVector2D(-W * 0.5f, -D * 0.5f), FVector2D(W * 0.5f, D * 0.5f), 740.f, FBox2D(ForceInit), 40.f);
			Kit.Box(Frame, EMapSurface::PlasterOchre, FVector(0.f, -D * 0.5f, 770.f), FVector(W, 30.f, 60.f));
			Kit.Box(Frame, EMapSurface::PlasterOchre, FVector(0.f, D * 0.5f, 770.f), FVector(W, 30.f, 60.f));
			Kit.Box(Frame, EMapSurface::PlasterOchre, FVector(-W * 0.5f, 0.f, 770.f), FVector(30.f, D, 60.f));
			Kit.Box(Frame, EMapSurface::PlasterOchre, FVector(W * 0.5f, 0.f, 770.f), FVector(30.f, D, 60.f));
			// A stair up to the roof at one end.
			Stairs(Kit, Frame.Child(FVector(W * 0.5f - 1200.f, D * 0.5f - 150.f, 0.f), 0.f), FVector(0.f, 0.f, 0.f), 740.f, 140.f, EMapSurface::Concrete);
			const EMapSurface Canvas[] = { EMapSurface::CanvasRed, EMapSurface::CanvasBlue, EMapSurface::CanvasYellow };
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
					Kit.Box(Frame, Random.FRand() < 0.5f ? EMapSurface::Wood : EMapSurface::WoodDark, FVector(X + Shift, Y, Height * 0.5f), FVector(Length, 140.f, Height), FQuat::Identity,
						EMapCollision::Block, EMapCull::Prop);
					if (Random.FRand() < 0.7f)
					{
						Kit.Box(Frame, Canvas[Random.RandRange(0, 2)], FVector(X + Shift, Y + 30.f, Random.FRandRange(230.f, 270.f)), FVector(Length + 20.f, 220.f, 6.f),
							FQuat(FVector::ForwardVector, Random.FRandRange(0.08f, 0.2f)), EMapCollision::None, EMapCull::Prop);
					}
				}
			}
			for (int32 Spot = 0; Spot < 6; ++Spot)
			{
				Kit.Loot(Frame.World(FVector(Random.FRandRange(-W * 0.45f, W * 0.45f), Random.FRandRange(-D * 0.45f, D * 0.45f), 0.f)), ELootTier::Medium, Random);
			}
		}

		// A compact old town round its square: four by four blocks of 48 by 42 m with streets between, houses along
		// the streets with gardens and gaps between them, none over three floors, so a street can be seen down and
		// the square across. The surge came up from the sea, so a southern lot can be a ruin.
		const FVector2D Square(TownX0 + TownBlockW * 1.5, TownY0 + TownBlockD * 1.5);
		IronveilMapStory::ClockTower(Kit, Square);
		Kit.Reserve(Square, FVector2D(TownBlockW * 0.5 - 2.0, TownBlockD * 0.5 - 2.0), 0.f, 0.0);
		const FVector2D TownCenter(TownX0 + TownBlockW * TownBlocks * 0.5, TownY0 + TownBlockD * TownBlocks * 0.5);
		// Cobbles over the town's four middle blocks (world X runs north, along the map's Y).
		Kit.Box(EMapSurface::Cobble, FVector(FGeo::ToWorld2D(TownCenter), 400.f + 2.f - 10.f), FVector(TownBlockD * 2.f * 100.f + 1200.f, TownBlockW * 2.f * 100.f + 1200.f, 20.f));
		int32 Built = 0;
		int32 Ruined = 0;
		const double SurgeReachY = TownY0 + TownBlockD * 2.0;
		constexpr double HalfStreet = 5.0;
		for (int32 BlockY = 0; BlockY < TownBlocks; ++BlockY)
		{
			for (int32 BlockX = 0; BlockX < TownBlocks; ++BlockX)
			{
				const double X0 = TownX0 + BlockX * TownBlockW + HalfStreet;
				const double X1 = TownX0 + (BlockX + 1) * TownBlockW - HalfStreet;
				const double Y0 = TownY0 + BlockY * TownBlockD + HalfStreet;
				const double Y1 = TownY0 + (BlockY + 1) * TownBlockD - HalfStreet;
				// Only the four blocks round the square are built on: a small town, the country all round it.
				const bool bInner = BlockX >= 1 && BlockX <= 2 && BlockY >= 1 && BlockY <= 2;
				if (!bInner)
				{
					continue;
				}
				for (const int32 Row : { 0, 1 })
				{
					// The south row's fronts face the street to the south, the north row's the street to the north.
					const float Yaw = Row == 0 ? FaceSouth : FaceNorth;
					double Cursor = X0 + Random.FRandRange(0.0, 3.0);
					for (;;)
					{
						const EHouseDesign Design = PickTownDesign(Random, bInner);
						const FVector2D Half = IronveilMapHouses::HalfSize(Design);
						if (Cursor + 2.0 * Half.X > X1)
						{
							break;
						}
						const FVector2D P(Cursor + Half.X, Row == 0 ? Y0 + Half.Y : Y1 - Half.Y);
						Cursor += 2.0 * Half.X + Random.FRandRange(9.0, 15.0);
						// Gardens, yards and empty lots keep the blocks open, so no street is a wall of houses.
						if (Random.FRand() < 0.25f || !CanBuild(Kit, P, Yaw, Half.X + 0.5, Half.Y + 0.5, 1.5))
						{
							continue;
						}
						if (P.Y < SurgeReachY && Random.FRand() < 0.25f)
						{
							IronveilMapStory::Ruin(Kit, P, Yaw, FMath::Max(Half.X * 200.f - 200.f, 600.f), FMath::Max(Half.Y * 200.f - 200.f, 600.f), 4800 + Ruined);
							++Ruined;
							continue;
						}
						IronveilMapHouses::Build(Kit, Design, P, Yaw, ELootTier::Medium, 4000 + Built * 13);
						++Built;
					}
				}
			}
		}
		// Cars parked along the streets, square to the kerb.
		int32 Cars = 0;
		for (int32 Attempt = 0; Attempt < 60 && Cars < 4; ++Attempt)
		{
			const bool bNorthSouth = Random.FRand() < 0.5f;
			const int32 Line = Random.RandRange(1, TownBlocks - 1);
			const double Along = Random.FRandRange(0.0, bNorthSouth ? TownBlockD * TownBlocks : TownBlockW * TownBlocks);
			const double Kerb = (Random.FRand() < 0.5f ? -1.0 : 1.0) * 2.6;
			const FVector2D P = bNorthSouth ? FVector2D(TownX0 + Line * TownBlockW + Kerb, TownY0 + Along) : FVector2D(TownX0 + Along, TownY0 + Line * TownBlockD + Kerb);
			const float Yaw = bNorthSouth ? FaceNorth : FaceEast;
			if (!Kit.IsFree(P, 2.5))
			{
				continue;
			}
			ParkedCar(Kit, P, Yaw + (Random.FRand() < 0.5f ? 0.f : 180.f), Random);
			++Cars;
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Old Town: %d buildings and %d ruins round the square, %d parked cars."), Built, Ruined, Cars);
	}

	void BuildFort(FIronveilMapKit& Kit)
	{
		FRandomStream Random(1701);
		const FVector2D Center(1580.0, 1250.0);
		const float W = 12000.f;
		const float D = 10000.f;
		const float H = 600.f;
		const float T = 300.f;
		const FVector2D World = FGeo::ToWorld2D(Center);
		const float Floor = Kit.Geography.HeightAt(Center);
		// Width east-west, the gate in the west wall.
		const FMapFrame Frame(FVector(World.X, World.Y, Floor), FaceNorth);
		Kit.Marks.AddRect(Center, FVector2D(W, D) / 200.0, 0.f, FLinearColor(0.7f, 0.5f, 0.4f));
		auto FortWall = [&](const FMapFrame& Along, float Start, float Length, float Y, const TArray<FMapOpening>& Openings, float Outward)
		{
			Wall(Kit, Along, EMapSurface::BrickRed, EMapSurface::BrickRed, Start, Length, Y, -60.f, H + 60.f, Openings, Outward, T);
			// Merlons on the outer edge of the wall-walk, a low lip on the inner edge.
			for (float X = 60.f; X < Length - 30.f; X += 140.f)
			{
				bool bOverOpening = false;
				for (const FMapOpening& Opening : Openings)
				{
					bOverOpening |= Opening.Top >= H && FMath::Abs(X - Opening.Center) < Opening.Width * 0.5f;
				}
				if (!bOverOpening)
				{
					Kit.Box(Along, EMapSurface::BrickRed, FVector(Start + X, Y + Outward * (T * 0.5f - 25.f), H + 45.f), FVector(70.f, 50.f, 90.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				}
			}
			Kit.Box(Along, EMapSurface::BrickRed, FVector(Start + Length * 0.5f, Y - Outward * (T * 0.5f - 15.f), H + 20.f), FVector(Length, 30.f, 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		};
		const FMapFrame Side = Frame.Child(FVector::ZeroVector, 90.f);
		FortWall(Frame, -W * 0.5f, W, -D * 0.5f + T * 0.5f, {}, -1.f);
		FortWall(Frame, -W * 0.5f, W, D * 0.5f - T * 0.5f, {}, 1.f);
		// In the side frame, local Y = +W/2 is the fort's west (-X) wall, where the gate is.
		FortWall(Side, -D * 0.5f + T, D - 2.f * T, W * 0.5f - T * 0.5f, { { (D - 2.f * T) * 0.5f, 600.f, 0.f, 500.f, false } }, 1.f);
		FortWall(Side, -D * 0.5f + T, D - 2.f * T, -W * 0.5f + T * 0.5f, {}, -1.f);
		for (const FVector2D& Corner : { FVector2D(-1, -1), FVector2D(1, -1), FVector2D(1, 1), FVector2D(-1, 1) })
		{
			const FVector Base = Frame.World(FVector(Corner.X * W * 0.5f, Corner.Y * D * 0.5f, -60.f));
			Kit.Cylinder(EMapSurface::BrickRed, Base + FVector(0.f, 0.f, 480.f), 900.f, 960.f);
			for (int32 Merlon = 0; Merlon < 10; ++Merlon)
			{
				const float Angle = 2.f * PI * Merlon / 10.f;
				Kit.Box(EMapSurface::BrickRed, Base + FVector(FMath::Cos(Angle) * 400.f, FMath::Sin(Angle) * 400.f, 1005.f), FVector(90.f, 90.f, 90.f), FQuat(FVector::UpVector, Angle), EMapCollision::Block, EMapCull::Prop);
			}
		}
		// The gatehouse towers either side of the gate.
		for (const float Side2 : { -1.f, 1.f })
		{
			Kit.Cylinder(EMapSurface::BrickRed, Frame.World(FVector(-W * 0.5f - 100.f, Side2 * 520.f, 400.f)), 600.f, 920.f);
		}
		// Stairs up to the wall-walk against the north and south walls.
		Stairs(Kit, Frame.Child(FVector(-W * 0.25f, -D * 0.5f + T + 80.f, 0.f), 0.f), FVector(0.f, 0.f, 0.f), H, 150.f, EMapSurface::BrickOld);
		Stairs(Kit, Frame.Child(FVector(W * 0.25f, D * 0.5f - T - 80.f, 0.f), 180.f), FVector(0.f, 0.f, 0.f), H, 150.f, EMapSurface::BrickOld);
		Kit.Reserve(Center, FVector2D(W, D) / 200.0, FaceNorth, 1.0);

		FBuildingSpec Hall;
		Hall.Center = Center + FVector2D(10.0, 0.0);
		Hall.Yaw = FaceWest;
		Hall.Width = 1800.f;
		Hall.Depth = 3000.f;
		Hall.Floors = 2;
		Hall.FloorHeight = 400.f;
		Hall.Wall = EMapSurface::BrickRed;
		Hall.Trim = EMapSurface::PlasterCream;
		Hall.RoofKind = FBuildingSpec::ERoof::Flat;
		Hall.bRoofAccess = true;
		Hall.Loot = ELootTier::Good;
		Hall.LootTheme = ELootTheme::Military;
		Hall.LootSpotsPerFloor = 2;
		Hall.Seed = 3800;
		Hall.MapColor = RoofColor(EMapSurface::BrickRed);
		Building(Kit, Hall);
		for (int32 Palm = 0; Palm < 6; ++Palm)
		{
			const FVector2D P = Center + FVector2D(Random.FRandRange(-50.0, -20.0), Random.FRandRange(-40.0, 40.0));
			Kit.Mesh(EMapMesh::Palm, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(P)), EMapCollision::Block, EMapCull::Tree);
			Kit.Marks.AddDot(P, 3.f, TreeMark);
		}
		for (int32 Spot = 0; Spot < 4; ++Spot)
		{
			Kit.Loot(Kit.Geography.GroundAt(Center + FVector2D(Random.FRandRange(-50.0, 50.0), Random.FRandRange(-40.0, 40.0))), ELootTier::Medium, Random, ELootTheme::Military);
		}
	}

	void BuildShipYard(FIronveilMapKit& Kit)
	{
		FRandomStream Random(1801);
		struct FHull { FVector2D Center; float Yaw; float Roll; bool bOpen; float Scale; };
		const FHull Hulls[] = {
			{ { 1142.0, 300.0 }, 4.f, -5.f, true, 1.f },
			{ { 1225.0, 312.0 }, 12.f, 9.f, false, 1.1f },
			{ { 1305.0, 298.0 }, -3.f, -6.f, true, 1.f },
		};
		for (const FHull& Hull : Hulls)
		{
			const float Ground = Kit.Geography.HeightAt(Hull.Center);
			const FVector2D World = FGeo::ToWorld2D(Hull.Center);
			const FTransform Transform(FRotator(0.f, Hull.Yaw, Hull.Roll), FVector(World.X, World.Y, Ground - 140.f), FVector(Hull.Scale));
			Kit.Mesh(Hull.bOpen ? EMapMesh::HullOpen : EMapMesh::Hull, Transform, EMapCollision::Block, EMapCull::Never);
			{
				// The accommodation block and funnel at the stern, half stripped, and a mast forward.
				const FMapFrame Ship(Transform);
				const EMapSurface Paint = Hull.Scale > 1.f ? EMapSurface::PaintWhite : EMapSurface::RustDark;
				Kit.Box(Ship, Paint, FVector(-4700.f, 0.f, 1600.f + 450.f), FVector(1500.f, 1500.f, 900.f));
				Kit.Box(Ship, Paint, FVector(-4800.f, 0.f, 1600.f + 1100.f), FVector(1000.f, 1700.f, 400.f));
				Kit.Box(Ship, EMapSurface::Window, FVector(-4290.f, 0.f, 1600.f + 1150.f), FVector(10.f, 1500.f, 120.f), FQuat::Identity, EMapCollision::None, EMapCull::Building);
				Kit.Box(Ship, EMapSurface::Window, FVector(-3940.f, 0.f, 1600.f + 600.f), FVector(10.f, 1300.f, 100.f), FQuat::Identity, EMapCollision::None, EMapCull::Building);
				Kit.Cylinder(EMapSurface::RustDark, Ship.World(FVector(-5200.f, 0.f, 1600.f + 1600.f)), 400.f, 700.f, Ship.Rotation());
				Kit.Box(Ship, EMapSurface::RustDark, FVector(3200.f, 0.f, 1600.f + 700.f), FVector(60.f, 60.f, 1400.f));
				Kit.Box(Ship, EMapSurface::RustDark, FVector(3200.f, 0.f, 1600.f + 1100.f), FVector(60.f, 900.f, 40.f));
			}
			Kit.Marks.AddRect(Hull.Center, FVector2D(60.0 * Hull.Scale, 10.0 * Hull.Scale), 90.f - Hull.Yaw, FLinearColor(0.45f, 0.3f, 0.22f));
			Kit.Reserve(Hull.Center, FVector2D(62.0 * Hull.Scale, 12.0 * Hull.Scale), Hull.Yaw, 2.0);
			if (Hull.bOpen)
			{
				// Inside the cut: stairs from the bottom floor to the half deck, and loot on both.
				const FMapFrame Frame(Transform);
				Stairs(Kit, Frame, FVector(-1000.f, 255.f, 60.f), 740.f, 110.f, EMapSurface::RustDark);
				Kit.Loot(Frame.World(FVector(500.f, -300.f, 60.f)), ELootTier::Good, Random, ELootTheme::Industrial);
				Kit.Loot(Frame.World(FVector(-500.f, -500.f, 800.f)), ELootTier::Good, Random, ELootTheme::Industrial);
				Kit.Loot(Frame.World(FVector(600.f, -500.f, 800.f)), ELootTier::Good, Random, ELootTheme::Industrial);
			}
			else
			{
				Kit.Loot(Kit.Geography.GroundAt(Hull.Center + FVector2D(14.0, 0.0)), ELootTier::Good, Random, ELootTheme::Industrial);
			}
		}
		// Scrap: cut plates in heaps, a few big hull sections standing on the mud, winch sheds.
		for (int32 Heap = 0; Heap < 8; ++Heap)
		{
			const FVector2D P(Random.FRandRange(1020.0, 1340.0), Random.FRandRange(390.0, 660.0));
			if (!CanBuild(Kit, P, 0.f, 5.0, 5.0, 3.0))
			{
				continue;
			}
			for (int32 Plate = 0; Plate < 6; ++Plate)
			{
				Kit.Box(EMapSurface::RustDark, Kit.Geography.GroundAt(P + FVector2D(Random.FRandRange(-3.0, 3.0), Random.FRandRange(-3.0, 3.0)), 40.f + Plate * 25.f),
					FVector(Random.FRandRange(300.f, 700.f), Random.FRandRange(200.f, 400.f), Random.FRandRange(12.f, 30.f)),
					FQuat(FRotator(Random.FRandRange(-25.f, 25.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-25.f, 25.f))), EMapCollision::Block, EMapCull::Prop);
			}
			Kit.Footprint(P, FVector2D(3.5), 0.f, FLinearColor(0.5f, 0.35f, 0.25f));
		}
		// Cut-off slabs of hull plating stood on edge, waiting for the cutters: cover across the mud.
		for (int32 Slab = 0; Slab < 6; ++Slab)
		{
			const FVector2D P(Random.FRandRange(1030.0, 1330.0), Random.FRandRange(400.0, 560.0));
			if (CanBuild(Kit, P, 0.f, 5.0, 2.0, 3.0))
			{
				const float Yaw = Random.FRandRange(0.f, 360.f);
				Kit.Box(EMapSurface::Rust, Kit.Geography.GroundAt(P, 180.f), FVector(800.f, 40.f, 400.f), FQuat(FRotator(0.f, Yaw, Random.FRandRange(-12.f, 12.f))));
				Kit.Footprint(P, FVector2D(4.0, 0.6), Yaw, FLinearColor(0.45f, 0.3f, 0.22f));
			}
		}
		// Two winch sheds, one rusted tin and one painted, so they do not read as copies.
		for (int32 Shed = 0; Shed < 2; ++Shed)
		{
			const FVector2D P(1060.0 + Shed * 160.0, 600.0);
			if (!CanBuild(Kit, P, FaceSouth, 6.0, 4.0, 3.0))
			{
				continue;
			}
			FBuildingSpec Spec;
			Spec.Center = P;
			Spec.Yaw = FaceSouth;
			Spec.Width = Shed == 0 ? 1100.f : 1400.f;
			Spec.Depth = 700.f;
			Spec.Wall = Shed == 0 ? EMapSurface::TinRust : EMapSurface::TinGrey;
			Spec.Trim = EMapSurface::RustDark;
			Spec.Roof = Shed == 0 ? EMapSurface::TinRust : EMapSurface::TinBlue;
			Spec.RoofKind = FBuildingSpec::ERoof::Shed;
			Spec.Loot = ELootTier::Good;
			Spec.LootTheme = ELootTheme::Industrial;
			Spec.LootSpotsPerFloor = 2;
			Spec.Seed = 3900 + Shed;
			Spec.MapColor = RoofColor(Spec.Roof);
			Building(Kit, Spec);
		}
	}

	void BuildPort(FIronveilMapKit& Kit)
	{
		FRandomStream Random(1901);
		// The quay: a concrete edge along the shore with bollards.
		const TArray<FVector2D> Shore = Kit.Geography.GetShoreline();
		for (const FVector2D& MapPoint : Shore)
		{
			const FVector2D Point = FGeo::Unshifted(MapPoint);
			if (Point.X < 1372.0 || Point.X > 1688.0)
			{
				continue;
			}
			const FVector2D World = FGeo::ToWorld2D(Point + FVector2D(0.0, -2.0));
			Kit.Box(EMapSurface::Concrete, FVector(World.X, World.Y, -60.f), FVector(800.f, 1010.f, 720.f));
			if (FMath::RoundToInt(Point.X) % 30 == 0)
			{
				Kit.Cylinder(EMapSurface::PaintBlack, FVector(World.X - 300.f, World.Y, 330.f), 40.f, 60.f, FQuat::Identity, EMapCollision::Block, EMapCull::Small);
			}
		}
		Kit.Marks.AddRect(FVector2D(1530.0, 238.0), FVector2D(158.0, 5.0), 0.f, FLinearColor(0.68f, 0.68f, 0.66f));
		// Two gantry cranes on the quay, booms out over the water.
		for (const double X : { 1460.0, 1600.0 })
		{
			const FVector Base = Kit.Geography.GroundAt(FVector2D(X, 262.0));
			const FMapFrame Frame(Base, FaceNorth);
			for (const FVector2D& Leg : { FVector2D(-800, -600), FVector2D(800, -600), FVector2D(-800, 600), FVector2D(800, 600) })
			{
				Kit.Box(Frame, EMapSurface::CraneYellow, FVector(Leg.X, Leg.Y, 1500.f), FVector(120.f, 120.f, 3000.f));
			}
			Kit.Box(Frame, EMapSurface::CraneYellow, FVector(0.f, -600.f, 3050.f), FVector(1720.f, 160.f, 200.f));
			Kit.Box(Frame, EMapSurface::CraneYellow, FVector(0.f, 600.f, 3050.f), FVector(1720.f, 160.f, 200.f));
			Kit.Box(Frame, EMapSurface::CraneYellow, FVector(0.f, -1500.f, 3200.f), FVector(400.f, 4400.f, 180.f));
			Kit.Box(Frame, EMapSurface::PaintWhite, FVector(0.f, -300.f, 2800.f), FVector(300.f, 300.f, 260.f));
			Kit.Footprint(FVector2D(X, 262.0), FVector2D(8.6, 6.6), FaceNorth, FLinearColor(0.85f, 0.7f, 0.25f));
		}
		// The container maze, stacked one to three high, with crate steps up onto some stacks.
		Kit.Box(EMapSurface::Concrete, FVector(FGeo::ToWorld2D(FVector2D(1525.0, 465.0)), 300.f + 2.f - 10.f), FVector(36000.f, 34000.f, 20.f));
		const EMapSurface Colors[] = { EMapSurface::ContainerRed, EMapSurface::ContainerBlue, EMapSurface::ContainerGreen, EMapSurface::ContainerOrange, EMapSurface::ContainerGrey };
		int32 Containers = 0;
		// Blocks of two rows of four end to end, stacks one to three high, about a third of the blocks in use: the
		// yard keeps its lanes and open aprons between the blocks instead of a sea of boxes.
		for (double BandY = 335.0; BandY < 525.0; BandY += 30.0)
		{
			for (double BlockX = 1400.0; BlockX < 1650.0; BlockX += 50.0)
			{
				if (Random.FRand() < 0.62f)
				{
					continue;
				}
				for (int32 Slot = 0; Slot < 8; ++Slot)
				{
				if (Random.FRand() < 0.25f)
				{
					continue;
				}
				const FVector2D P(BlockX + 3.1 + (Slot % 4) * 6.2, BandY + (Slot / 4) * 2.5);
				const float Yaw = 90.f + Random.FRandRange(-1.f, 1.f);
				if (!CanPlace(Kit, P, Yaw, 3.0, 1.2, 2.0))
				{
					continue;
				}
				const FVector Base = Kit.Geography.GroundAt(P);
				const float Stack = Random.FRand();
				const int32 Height = Stack < 0.65f ? 1 : (Stack < 0.93f ? 2 : 3);
				for (int32 Level = 0; Level < Height; ++Level)
				{
					Container(Kit, Base + FVector(0.f, 0.f, Level * 259.f), Yaw + (Level > 0 ? Random.FRandRange(-3.f, 3.f) : 0.f), Colors[Random.RandRange(0, 4)]);
					++Containers;
				}
				Kit.Reserve(P, FVector2D(3.1, 1.3), Yaw, 0.5);
				if (Height >= 2 && Random.FRand() < 0.3f)
				{
					// Crates stepping up to the top: 80, 160 and 240 cm.
					const FMapFrame Frame(Base, Yaw);
					for (int32 Step = 0; Step < 3; ++Step)
					{
						Kit.Box(Frame, EMapSurface::Wood, FVector(-200.f + Step * 0.f, 122.f + 60.f + Step * 100.f, 40.f * (Step + 1)), FVector(110.f, 100.f, 80.f * (Step + 1)), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
					}
				}
				if (Random.FRand() < 0.12f)
				{
					Kit.Loot(Base + FVector(0.f, 0.f, Height * 259.f), ELootTier::Medium, Random, ELootTheme::Warehouse);
				}
				else if (Random.FRand() < 0.1f)
				{
					Kit.Loot(Kit.Geography.GroundAt(P + FVector2D(0.0, Slot < 4 ? -2.2 : 4.7)), ELootTier::Medium, Random, ELootTheme::Warehouse);
				}
				}
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Port: %d containers."), Containers);
		BigShed(Kit, FVector2D(1560.0, 640.0), FaceSouth, 5000.f, 3000.f, 900.f, EMapSurface::TinGrey, EMapSurface::TinBlue, 1000.f, 600.f, false, ELootTier::Medium, 5, 4600, ELootTheme::Warehouse);
		for (int32 Index = 0; Index < 3; ++Index)
		{
			const FVector2D P(1420.0 + Index * 90.0, 600.0 + Random.FRandRange(-20.0, 20.0));
			if (Kit.IsFree(P, 3.0))
			{
				Vehicle(Kit, Kit.Geography.GroundAt(P), Random.FRandRange(0.f, 360.f), false, 4610 + Index);
				Kit.Reserve(P, FVector2D(3.5, 1.3), 0.f, 0.5);
			}
		}
		for (double X = 1400.0; X < 1690.0; X += 60.0)
		{
			Kit.Box(EMapSurface::Metal, Kit.Geography.GroundAt(FVector2D(X, 300.0), 750.f), FVector(30.f, 30.f, 1500.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
			Kit.Box(EMapSurface::PaintWhite, Kit.Geography.GroundAt(FVector2D(X, 300.0), 1500.f), FVector(120.f, 60.f, 30.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		}
	}

	void BuildBigBridge(FIronveilMapKit& Kit)
	{
		FRandomStream Random(2101);
		const FGeo::FBridge& Bridge = Kit.Geography.GetBridge();
		const float WestRoad = Kit.Geography.HeightAt(FVector2D(Bridge.RampWestStart, Bridge.Y));
		const float EastRoad = Kit.Geography.HeightAt(FVector2D(Bridge.RampEastEnd, Bridge.Y));
		auto DeckHeight = [&](double X)
		{
			if (X < Bridge.DeckWest)
			{
				return FMath::Lerp(WestRoad, Bridge.DeckHeight, static_cast<float>((X - Bridge.RampWestStart) / (Bridge.DeckWest - Bridge.RampWestStart)));
			}
			if (X > Bridge.DeckEast)
			{
				return FMath::Lerp(Bridge.DeckHeight, EastRoad, static_cast<float>((X - Bridge.DeckEast) / (Bridge.RampEastEnd - Bridge.DeckEast)));
			}
			return Bridge.DeckHeight;
		};
		constexpr double Segment = 10.0;
		constexpr float Width = 1400.f;
		for (double X = Bridge.RampWestStart; X < Bridge.RampEastEnd - 0.1; X += Segment)
		{
			const double X1 = FMath::Min(X + Segment, Bridge.RampEastEnd);
			const float Z0 = DeckHeight(X);
			const float Z1 = DeckHeight(X1);
			const FVector2D Middle((X + X1) * 0.5, Bridge.Y);
			const FVector2D World = FGeo::ToWorld2D(Middle);
			const float Rise = Z1 - Z0;
			const float Length = static_cast<float>((X1 - X) * 100.0);
			const float Pitch = FMath::Atan2(Rise, Length);
			// Width east-west along the bridge: the frame's X points east, its pitch follows the ramp.
			const FMapFrame Frame(FTransform(FQuat(FVector::UpVector, PI * 0.5f) * FQuat(FVector::RightVector, -Pitch), FVector(World.X, World.Y, (Z0 + Z1) * 0.5f)));
			const float Span = FMath::Sqrt(Length * Length + Rise * Rise) + 4.f;
			Kit.Box(Frame, EMapSurface::Asphalt, FVector(0.f, 0.f, -30.f), FVector(Span, Width, 60.f), FQuat::Identity, EMapCollision::Block, EMapCull::Never);
			Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, 0.f, -100.f), FVector(Span, Width - 200.f, 80.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
			for (const float Side : { -1.f, 1.f })
			{
				Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, Side * (Width * 0.5f - 15.f), 50.f), FVector(Span, 30.f, 100.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
			}
			Kit.Box(Frame, EMapSurface::PaintWhite, FVector(0.f, 0.f, 1.f), FVector(Span * 0.4f, 15.f, 2.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			// Piers under the deck, deep into the river.
			const int32 Index = FMath::RoundToInt((X - Bridge.RampWestStart) / Segment);
			if (Index % 3 == 1)
			{
				const float Ground = Kit.Geography.HeightAt(Middle);
				const float Top = (Z0 + Z1) * 0.5f - 140.f;
				const float Bottom = FMath::Min(Ground, 0.f) - 200.f;
				if (Top - Bottom > 100.f)
				{
					for (const float Side : { -1.f, 1.f })
					{
						Kit.Cylinder(EMapSurface::Concrete, FVector(World.X + Side * 400.f, World.Y, (Top + Bottom) * 0.5f), 220.f, Top - Bottom, FQuat::Identity, EMapCollision::Block, EMapCull::Never);
					}
				}
				// Lamp posts on alternate sides.
				const float Side = (Index / 3) % 2 ? 1.f : -1.f;
				Kit.Box(EMapSurface::Metal, FVector(World.X + Side * (Width * 0.5f - 40.f), World.Y, (Z0 + Z1) * 0.5f + 450.f), FVector(20.f, 20.f, 900.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
		}
		const FVector2D Middle((Bridge.RampWestStart + Bridge.RampEastEnd) * 0.5, Bridge.Y);
		Kit.Marks.AddRect(Middle, FVector2D((Bridge.RampEastEnd - Bridge.RampWestStart) * 0.5, 7.0), 0.f, FLinearColor(0.82f, 0.82f, 0.8f));
		Kit.Reserve(Middle, FVector2D((Bridge.RampEastEnd - Bridge.RampWestStart) * 0.5, 8.0), FaceNorth, 2.0);
		// Stalled traffic for cover, and loot among it.
		struct FStall { double X; double Lane; float Turn; bool bBus; };
		// X is metres from the middle of the deck.
		const FStall Traffic[] = { { -45.0, -3.5, 4.f, false }, { -22.0, 3.0, -8.f, true }, { 0.0, -2.0, 15.f, false }, { 22.0, 3.5, 3.f, false }, { 44.0, -3.0, -5.f, true } };
		const double DeckMiddle = (Bridge.DeckWest + Bridge.DeckEast) * 0.5;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Traffic); ++Index)
		{
			const FStall& Stall = Traffic[Index];
			const FVector2D P(DeckMiddle + Stall.X, Bridge.Y + Stall.Lane);
			const FVector2D World = FGeo::ToWorld2D(P);
			Vehicle(Kit, FVector(World.X, World.Y, DeckHeight(P.X)), FaceNorth + Stall.Turn, Stall.bBus, 4800 + Index);
			Kit.Loot(FVector(World.X + 300.f, World.Y + 250.f, DeckHeight(P.X)), ELootTier::Medium, Random);
		}
		Rickshaw(Kit, FVector(FGeo::ToWorld2D(FVector2D(DeckMiddle - 12.0, Bridge.Y + 1.0)), Bridge.DeckHeight), 30.f, 4810);
	}

	/** Keeps trees and buildings off the roads and their verges (the markings are in the road material). */
	void ReserveRoads(FIronveilMapKit& Kit)
	{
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
				Kit.Reserve((A + B) * 0.5, FVector2D(FVector2D::Distance(A, B) * 0.5, Road.Width * 0.5), FMath::RadiansToDegrees(FMath::Atan2(Along.X, Along.Y)), 3.0);
			}
		}
	}

	/** One of a plant kind's builds, picked by where it stands (so the scatter's own random sequence is unchanged). */
	EMapMesh PlantVariant(EMapMesh Kind, const FVector2D& P)
	{
		const double Roll = FMath::Frac(FMath::Sin(P.X * 12.9898 + P.Y * 78.233) * 43758.5453);
		switch (Kind)
		{
		case EMapMesh::TreeBroad: return Roll < 0.4 ? EMapMesh::TreeBroad : (Roll < 0.75 ? EMapMesh::TreeBroad2 : EMapMesh::TreeBroad3);
		case EMapMesh::TreeRain: return Roll < 0.5 ? EMapMesh::TreeRain : EMapMesh::TreeRain2;
		case EMapMesh::Palm: return Roll < 0.55 ? EMapMesh::Palm : EMapMesh::Palm2;
		case EMapMesh::Bush: return Roll < 0.5 ? EMapMesh::Bush : EMapMesh::Bush2;
		default: return Kind;
		}
	}

	/** Trees, palms, bamboo, mangroves, bushes and rocks over the open land, by region. */
	void BuildFoliage(FIronveilMapKit& Kit)
	{
		FRandomStream Random(2201);
		int32 Placed = 0;
		const FGeo& Geo = Kit.Geography;
		for (double Y = 4.0; Y < FGeo::MapSize - 4.0; Y += 8.0)
		{
			for (double X = 4.0; X < FGeo::MapSize - 4.0; X += 8.0)
			{
				const FVector2D P(X + Random.FRandRange(-3.5, 3.5), Y + Random.FRandRange(-3.5, 3.5));
				const double Roll = Random.FRand();
				const float Height = Geo.HeightAt(P);
				const bool bMangroves = FGeo::RectangleWeight(P, FVector2D(280.0, 195.0), FVector2D(300.0, 110.0), 20.0) > 0.5;
				if ((Height < 25.f && !bMangroves) || Height < -60.f || Geo.RoadDistance(P) < 3.5 || !Kit.IsFree(P, 2.0) || Geo.SlopeAt(P) > 0.45f)
				{
					continue;
				}
				using namespace IronveilMapLayout;
				const FVector2D TeaMin = On(TeaGardens, { 1100.0, 1500.0 });
				const FVector2D TeaMax = On(TeaGardens, { 1820.0, 1880.0 });
				const bool bTea = P.X > TeaMin.X && P.X < TeaMax.X && P.Y > TeaMin.Y && P.Y < TeaMax.Y;
				const bool bTown = FGeo::RectangleWeight(P, On(OldTown, { 1240.0, 1275.0 }), FVector2D(220.0, 185.0), 1.0) > 0.5
					|| FGeo::RectangleWeight(P, On(Coast, { 1525.0, 470.0 }), FVector2D(180.0, 180.0), 1.0) > 0.5
					|| FGeo::RectangleWeight(P, On(Cantonment, { 450.0, 1330.0 }), FVector2D(150.0, 110.0), 1.0) > 0.5
					|| FGeo::RectangleWeight(P, On(BrickFields, { 420.0, 900.0 }), FVector2D(210.0, 160.0), 1.0) > 0.5
					|| FGeo::RectangleWeight(P, On(Coast, { 1175.0, 480.0 }), FVector2D(180.0, 190.0), 1.0) > 0.5;
				if (bTea || bTown)
				{
					continue;
				}
				const double North = FGeo::MapSize - P.Y;
				const double West = P.Y > 460.0 ? P.X : 1.0e6;
				const double East = P.Y > 640.0 ? FGeo::MapSize - P.X : 1.0e6;
				const bool bRidge = FMath::Min3(North, West, East) < 80.0;
				const bool bVillage = FGeo::RectangleWeight(P, On(Village, { 350.0, 1650.0 }), FVector2D(230.0, 180.0), 20.0) > 0.5;
				const double Sea = Geo.SeaDistance(P);
				const double River = Geo.RiverDistance(P);
				const float Patch = FMath::PerlinNoise2D(FVector2D(P.X / 160.0, P.Y / 160.0));

				EMapMesh Kind = EMapMesh::Count;
				float Scale = Random.FRandRange(0.8f, 1.2f);
				const bool bSlope = Geo.SlopeAt(P) > 0.035f && Height > 600.f;
				if (bSlope && !bVillage && Roll > 0.93)
				{
					// Outcrops break through the turf on the hillsides.
					Kind = EMapMesh::Rock;
					Scale = Random.FRandRange(0.8f, 2.2f);
				}
				else if (bMangroves)
				{
					Kind = Roll < 0.8 ? EMapMesh::Mangrove : EMapMesh::Count;
				}
				else if (bRidge)
				{
					Kind = Roll < 0.45 ? EMapMesh::TreeBroad : (Roll < 0.7 ? EMapMesh::TreeRain : (Roll < 0.76 ? EMapMesh::Rock : (Roll < 0.82 ? EMapMesh::Bush : EMapMesh::Count)));
				}
				else if (bVillage)
				{
					Kind = Roll < 0.08 ? EMapMesh::Bamboo : (Roll < 0.15 ? EMapMesh::Banana : (Roll < 0.22 ? EMapMesh::Palm : (Roll < 0.3 ? EMapMesh::TreeBroad : EMapMesh::Count)));
				}
				else if (Sea > -120.0 && P.X > 700.0)
				{
					Kind = Roll < 0.18 ? EMapMesh::Palm : (Roll < 0.22 ? EMapMesh::Bush : EMapMesh::Count);
				}
				else if (River < 25.0)
				{
					Kind = Roll < 0.12 ? EMapMesh::Palm : (Roll < 0.22 ? EMapMesh::Bamboo : (Roll < 0.3 ? EMapMesh::TreeBroad : EMapMesh::Count));
				}
				else if (Patch > 0.15f)
				{
					Kind = Roll < 0.5 ? EMapMesh::TreeBroad : (Roll < 0.62 ? EMapMesh::TreeRain : (Roll < 0.7 ? EMapMesh::Bush : EMapMesh::Count));
				}
				else
				{
					Kind = Roll < 0.035 ? EMapMesh::TreeRain : (Roll < 0.07 ? EMapMesh::TreeBroad : (Roll < 0.12 ? EMapMesh::Bush : (Roll < 0.135 ? EMapMesh::Palm : EMapMesh::Count)));
				}
				if (Kind == EMapMesh::Count)
				{
					continue;
				}
				const bool bTree = Kind != EMapMesh::Bush && Kind != EMapMesh::Banana && Kind != EMapMesh::Rock;
				const bool bSolid = bTree || Kind == EMapMesh::Rock;
				const float Tilt = Kind == EMapMesh::Palm ? Random.FRandRange(-6.f, 6.f) : 0.f;
				const float Sink = Kind == EMapMesh::Mangrove ? -10.f : -15.f;
				const FVector Base(FGeo::ToWorld2D(P), (Kind == EMapMesh::Mangrove ? FMath::Max(Height, -50.f) : Height) + Sink);
				Kit.Mesh(PlantVariant(Kind, P), FTransform(FRotator(Tilt, Random.FRandRange(0.f, 360.f), 0.f), Base, FVector(Scale)), bSolid ? EMapCollision::Block : EMapCollision::None,
					bTree ? EMapCull::Tree : EMapCull::Small, nullptr, bTree);
				const float Crown = Kind == EMapMesh::TreeRain ? 7.f : (Kind == EMapMesh::TreeBroad ? 4.5f : (Kind == EMapMesh::Mangrove ? 3.f : (Kind == EMapMesh::Palm ? 3.f : 1.5f)));
				Kit.Marks.AddDot(P, Crown * Scale, Kind == EMapMesh::Rock ? FLinearColor(0.5f, 0.5f, 0.48f) : TreeMark);
				++Placed;
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Foliage: %d plants and rocks."), Placed);
	}

	/** Invisible walls 32 m out to sea along the shore, and round the land edges. */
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
		auto Offshore = [&](const FVector2D& P) { return P + Seaward(P) * ((P.X > 1080.0 && P.X < 1400.0 && P.Y < 310.0) ? 1.5 : 32.0); };
		for (int32 Index = 0; Index + 1 < Shore.Num(); ++Index)
		{
			Barrier(Offshore(Shore[Index]), Offshore(Shore[Index + 1]));
		}
		constexpr double Edge = FGeo::MapSize - 4.0;
		Barrier(FVector2D(4.0, 60.0), FVector2D(4.0, Edge));
		Barrier(FVector2D(4.0, Edge), FVector2D(Edge, Edge));
		Barrier(FVector2D(Edge, Edge), FVector2D(Edge, 600.0));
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
		const FVector2D Places[] = { On(Village, { 350.0, 1650.0 }), On(Cantonment, { 450.0, 1330.0 }), On(BrickFields, { 420.0, 900.0 }), On(Sundarbans, { 420.0, 540.0 }),
			On(TeaGardens, { 1420.0, 1640.0 }), On(OldTown, { 1240.0, 1275.0 }), On(Coast, { 1525.0, 470.0 }), On(Coast, { 1180.0, 470.0 }) };
		// Teams: west of the river at the brick fields, east of it in Old Town.
		AddSpawns(Kit, On(BrickFields, { 600.0, 880.0 }), 40.0, 8, TeamATag, 5100);
		AddSpawns(Kit, On(OldTown, { 1150.0, 1150.0 }), 40.0, 8, TeamBTag, 5101);
		// Co-op: the players in the village, the bots spread over the places.
		AddSpawns(Kit, On(Village, { 380.0, 1600.0 }), 20.0, 2, PlayerTag, 5200);
		for (int32 Index = 1; Index < UE_ARRAY_COUNT(Places); ++Index)
		{
			AddSpawns(Kit, Places[Index], 60.0, 1, BotTag, 5300 + Index);
		}
	}
}

void IronveilMapPlaces::Build(FIronveilMapKit& Kit)
{
	// Roads and the bridge first so nothing is built on them; trees last, round everything else. Each place is built
	// in its design's coordinates, moved to its spot on the map (IronveilMapLayout).
	using namespace IronveilMapLayout;
	ReserveRoads(Kit);
	BuildBigBridge(Kit);
	{
		const FGeo::FScopedShift Shift(Village);
		BuildVillage(Kit);
	}
	// Bamboo footbridges over the Padma (to the cantonment) and the Jamuna (to the tea gardens).
	BambooBridge(Kit, FVector2D(180.0, 690.0), FVector2D(180.0, 750.0));
	BambooBridge(Kit, FVector2D(622.0, 1240.0), FVector2D(702.0, 1240.0));
	// Two more, so nobody walks the long way round: over the lower river by the ship-breaking yard (the Sundarbans to
	// the coast) and over the Padma from the brick fields' north road to the cantonment.
	FootbridgeAcross(Kit, FVector2D(648.0, 300.0), FVector2D(1.0, 0.0));
	FootbridgeAcross(Kit, FVector2D(562.0, 713.0), FVector2D(0.0, 1.0));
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
		BuildFort(Kit);
	}
	{
		const FGeo::FScopedShift Shift(Coast);
		BuildShipYard(Kit);
		BuildPort(Kit);
	}
	IronveilMapStory::Build(Kit);
	BuildSpawns(Kit);
	BuildFoliage(Kit);
	BuildBarrier(Kit);
}

TArray<FIronveilMapPlace> IronveilMapPlaces::Places()
{
	struct FEntry { const TCHAR* Name; FVector2D Center; double Radius; bool bMajor; };
	using namespace IronveilMapLayout;
	const FGeo::FBridge Bridge = FGeo::FBridge();
	const FEntry Entries[] = {
		{ TEXT("Village"), On(Village, { 350.0, 1650.0 }), 240.0, true },
		{ TEXT("Cantonment"), On(Cantonment, { 450.0, 1330.0 }), 165.0, true },
		{ TEXT("Brick Fields"), On(BrickFields, { 420.0, 900.0 }), 220.0, true },
		{ TEXT("Sundarbans"), { 280.0, 195.0 }, 230.0, true },
		{ TEXT("Tea Gardens"), On(TeaGardens, { 1460.0, 1700.0 }), 320.0, true },
		{ TEXT("Old Town"), On(OldTown, { 1201.0, 1240.0 }), 95.0, true },
		{ TEXT("Manor"), On(TeaGardens, { 1452.0, 1745.0 }), 40.0, false },
		{ TEXT("Fort"), On(OldTown, { 1580.0, 1250.0 }), 90.0, false },
		{ TEXT("Ship-Breaking Yard"), On(Coast, { 1140.0, 450.0 }), 200.0, true },
		{ TEXT("Port"), On(Coast, { 1575.0, 470.0 }), 190.0, true },
		{ TEXT("Big Bridge"), { 654.0, Bridge.Y }, 100.0, false },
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
	return Places;
}

namespace
{
	/** The road materials' markings repeat every this many metres along a road (a 3 m dash and a 6 m gap). */
	constexpr double RoadMarkingRepeat = 9.0;
}

bool IronveilMapPlaces::BuildRoadMeshes(const FIronveilMapGeography& Geography, UMaterialInterface* Paved, UMaterialInterface* Track, TArray<IronveilMapTerrain::FTile>& OutMeshes)
{
	bool bOk = true;
	const TArray<FGeo::FRoad>& Roads = Geography.GetRoads();
	for (int32 RoadIndex = 0; RoadIndex < Roads.Num(); ++RoadIndex)
	{
		const FGeo::FRoad& Road = Roads[RoadIndex];
		if (Road.Points.Num() < 2)
		{
			continue;
		}
		// A ribbon a few centimetres over the levelled ground, its edges dipping into it so no gap shows.
		const FVector2D Origin = FGeo::ToWorld2D(Road.Points[0]);
		FIronveilMeshBuilder Mesh;
		TArray<int32> Previous;
		double Travelled = 0.0;
		for (int32 Index = 0; Index < Road.Points.Num(); ++Index)
		{
			if (Index > 0)
			{
				Travelled += FVector2D::Distance(Road.Points[Index - 1], Road.Points[Index]);
			}
			const float V = static_cast<float>(Travelled / RoadMarkingRepeat);
			const FVector2D Before = Road.Points[FMath::Max(Index - 1, 0)];
			const FVector2D After = Road.Points[FMath::Min(Index + 1, Road.Points.Num() - 1)];
			const FVector2D Along = (After - Before).GetSafeNormal();
			const FVector2D Across(-Along.Y, Along.X);
			const float Height = Road.Heights[Index] + 6.f;
			TArray<int32> Row;
			for (const double Offset : { -0.5 - 0.35, -0.5, 0.0, 0.5, 0.5 + 0.35 })
			{
				const bool bEdge = FMath::Abs(Offset) > 0.6;
				const FVector2D P = Road.Points[Index] + Across * (bEdge ? FMath::Sign(Offset) * (Road.Width * 0.5 + 0.35) : Offset * Road.Width);
				const FVector2D World = FGeo::ToWorld2D(P) - Origin;
				// The verges dipping into the ground show the road's crumbled edge (U 0 and 1), not more road.
				const float U = static_cast<float>(FMath::Clamp(Offset + 0.5, 0.0, 1.0));
				Row.Add(Mesh.AddVertex(FVector3f(World.X, World.Y, bEdge ? Height - 14.f : Height), FVector3f::UpVector, FLinearColor::White, FVector2f(U, V)));
			}
			if (Previous.Num() == Row.Num())
			{
				for (int32 Strip = 0; Strip + 1 < Row.Num(); ++Strip)
				{
					Mesh.AddQuad(0, Previous[Strip], Previous[Strip + 1], Row[Strip + 1], Row[Strip], FVector3f::UpVector);
				}
			}
			Previous = Row;
		}
		const FString Name = FString::Printf(TEXT("/Game/Maps/BengalDelta/Roads/SM_BD_Road_%02d"), RoadIndex);
		UStaticMesh* Saved = IronveilMeshAssets::SaveStaticMesh(Name, { &Mesh }, { 1.f }, { Road.bPaved ? Paved : Track }, EIronveilMeshCollision::None,
			FIronveilMeshCollisionShapes(), -1, /*bFullPrecisionUVs*/ true);
		bOk &= Saved != nullptr;
		OutMeshes.Add({ Saved, FVector(Origin.X, Origin.Y, 0.0), true });
	}
	return bOk;
}
