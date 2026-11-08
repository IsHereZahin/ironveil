#include "IronveilMapPlaces.h"

#include "Engine/StaticMesh.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapCompounds.h"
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

	/**
	 * A fence from A to B in 4 m panels, with a gate GateWidth metres wide GateAt metres from A (none if GateWidth is 0).
	 * bWall: a waist-high wall with posts and two rails over it (a base's perimeter); otherwise a kerb with posts and
	 * wire rails close enough that nobody gets through but bullets and eyes do (a yard's), a panel or two sagged flat.
	 */
	void FenceLine(FIronveilMapKit& Kit, const FVector2D& A, const FVector2D& B, double GateAt, double GateWidth, bool bWall, FRandomStream* Sagging = nullptr)
	{
		const double Length = FVector2D::Distance(A, B);
		const FVector2D Along = (B - A) / Length;
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Along.X, Along.Y));
		for (double S = 0.0; S + 0.1 < Length; S += 4.0)
		{
			const double Piece = FMath::Min(4.0, Length - S);
			const double Mid = S + Piece * 0.5;
			if (GateWidth > 0.0 && FMath::Abs(Mid - GateAt) < GateWidth * 0.5)
			{
				continue;
			}
			const FVector2D P = A + Along * Mid;
			const FMapFrame Frame(Kit.Geography.GroundAt(P), Yaw);
			const float Span = static_cast<float>(Piece * 100.0);
			Kit.Box(Frame, EMapSurface::Metal, FVector(-Span * 0.5f, 0.f, 130.f), FVector(10.f, 10.f, 260.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			if (bWall)
			{
				Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, 0.f, 50.f), FVector(Span, 25.f, 120.f));
				Kit.Box(Frame, EMapSurface::Metal, FVector(0.f, 0.f, 190.f), FVector(Span, 5.f, 5.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				Kit.Box(Frame, EMapSurface::Metal, FVector(0.f, 0.f, 260.f), FVector(Span, 5.f, 5.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				continue;
			}
			Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, 0.f, 8.f), FVector(Span, 20.f, 26.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			if (Sagging && Sagging->FRand() < 0.06f)
			{
				continue;
			}
			for (const float Z : { 45.f, 95.f, 145.f, 195.f, 245.f })
			{
				Kit.Box(Frame, EMapSurface::Metal, FVector(0.f, 0.f, Z), FVector(Span, 3.f, 3.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
			}
		}
		Kit.Marks.AddRect((A + B) * 0.5, FVector2D(Length * 0.5, 0.4), 90.f - Yaw, FLinearColor(0.45f, 0.45f, 0.43f));
		Kit.Reserve((A + B) * 0.5, FVector2D(Length * 0.5, 0.3), Yaw, 1.5);
	}

	/** A striped boom across a gate, Span cm long along the frame's X, on a post at each end. */
	void GateBoom(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, float Span)
	{
		const FMapFrame Frame(Kit.Geography.GroundAt(Center), Yaw);
		Kit.Box(Frame, EMapSurface::Concrete, FVector(-Span * 0.5f - 30.f, 0.f, 60.f), FVector(40.f, 40.f, 120.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::Concrete, FVector(Span * 0.5f + 25.f, 0.f, 45.f), FVector(30.f, 30.f, 90.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		const int32 Stripes = FMath::Max(2, FMath::RoundToInt(Span / 100.f));
		for (int32 Stripe = 0; Stripe < Stripes; ++Stripe)
		{
			const float X = -Span * 0.5f + (Stripe + 0.5f) * Span / Stripes;
			Kit.Box(Frame, Stripe % 2 ? EMapSurface::CanvasRed : EMapSurface::PaintWhite, FVector(X, 0.f, 105.f), FVector(Span / Stripes + 1.f, 10.f, 10.f), FQuat::Identity,
				EMapCollision::None, EMapCull::Small);
		}
	}

	/**
	 * A dome Diameter cm across on a drum, set on a roof whose top is at Base: the drum is tall enough to hold the lower
	 * half of the sphere, so nothing of it shows inside the building. A finial on top.
	 */
	void DomeOn(FIronveilMapKit& Kit, const FVector& Base, float Diameter, EMapSurface Look)
	{
		const float Drum = Diameter * 0.55f;
		Kit.Cylinder(Look, Base + FVector(0.f, 0.f, Drum * 0.5f), Diameter * 1.03f, Drum);
		Kit.Cylinder(EMapSurface::BrickRed, Base + FVector(0.f, 0.f, Drum - 10.f), Diameter * 1.08f, 20.f, FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Kit.Mesh(EMapMesh::Dome, FTransform(FRotator::ZeroRotator, Base + FVector(0.f, 0.f, Drum), FVector(Diameter / 100.f)), EMapCollision::Block, EMapCull::Building, Kit.Art.Surface(Look));
		Kit.Cylinder(EMapSurface::Metal, Base + FVector(0.f, 0.f, Drum + Diameter * 0.5f + 50.f), 14.f, 120.f, FQuat::Identity, EMapCollision::None, EMapCull::Small);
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
		Kit.Box(Frame, EMapSurface::TinGreen, FVector(0.f, 0.f, 248.f), FVector(200.f, 200.f, 8.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Footprint(Center, FVector2D(0.9), Yaw, FLinearColor(0.75f, 0.75f, 0.72f));
	}

	// ---------------------------------------------------------------------------------------------------------------
	// The places.

	void BuildVillage(FIronveilMapKit& Kit)
	{
		// In map metres. A Bengal village is homesteads in clusters (paras), each round a shared yard on its raised
		// ground with a pond and a grove, the haat (market) where the lanes cross, a school and a mosque, and the
		// paddy fields all round.
		FRandomStream Random(1101);
		const EMapSurface Roofs[] = { EMapSurface::TinRust, EMapSurface::TinGrey, EMapSurface::TinRed, EMapSurface::TinGreen, EMapSurface::TinBlue };
		const EMapSurface Goods[] = { EMapSurface::CanvasYellow, EMapSurface::CanvasRed, EMapSurface::PlasterMint, EMapSurface::PlasterOchre };

		// The haat: four stalls round the lanes' crossing, under a great rain tree.
		struct FStall { FVector2D Center; float Yaw; };
		const FStall Stalls[] = { { { 279.0, 1253.0 }, FaceSouth }, { { 246.0, 1255.0 }, FaceSouth }, { { 280.0, 1225.0 }, FaceNorth }, { { 245.0, 1226.0 }, FaceNorth } };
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
				Kit.Loot(Base, ELootTier::Basic, Random, ELootTheme::Commercial);
			}
		}
		const FVector2D BigTree(247.0, 1272.0);
		Kit.Mesh(EMapMesh::TreeRain, FTransform(FRotator(0.f, 40.f, 0.f), Kit.Geography.GroundAt(BigTree, -15.f), FVector(1.45f)), EMapCollision::Block, EMapCull::Tree);
		Kit.Marks.AddDot(BigTree, 9.f, TreeMark);
		Kit.Reserve(BigTree, FVector2D(1.5), 0.f, 0.5);

		// The school: two floors round its yard, a flag in front.
		FBuildingSpec School;
		School.Center = FVector2D(214.0, 1208.0);
		School.Yaw = FaceNorth;
		School.Width = 2000.f;
		School.Depth = 800.f;
		School.Floors = 2;
		School.Wall = EMapSurface::PlasterOchre;
		School.Trim = EMapSurface::PlasterWhite;
		School.RoofKind = FBuildingSpec::ERoof::Flat;
		School.bRoofAccess = true;
		School.bBalconies = true;
		School.Loot = ELootTier::Medium;
		School.LootTheme = ELootTheme::Commercial;
		School.LootSpotsPerFloor = 2;
		School.Seed = 1102;
		Building(Kit, School);
		const FVector FlagFoot = Kit.Geography.GroundAt(FVector2D(214.0, 1222.0));
		Kit.Box(EMapSurface::Metal, FlagFoot + FVector(0.f, 0.f, 400.f), FVector(10.f, 10.f, 800.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Kit.Box(EMapSurface::PaintGreen, FlagFoot + FVector(0.f, 60.f, 740.f), FVector(4.f, 110.f, 70.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);

		// The mosque: a prayer hall with a slender minaret at its corner.
		FBuildingSpec Mosque;
		Mosque.Center = FVector2D(312.0, 1213.0);
		Mosque.Yaw = FaceNorth;
		Mosque.Width = 1300.f;
		Mosque.Depth = 1000.f;
		Mosque.FloorHeight = 420.f;
		Mosque.Wall = EMapSurface::PlasterWhite;
		Mosque.Trim = EMapSurface::PaintGreen;
		Mosque.RoofKind = FBuildingSpec::ERoof::Flat;
		Mosque.Loot = ELootTier::Basic;
		Mosque.LootTheme = ELootTheme::Residential;
		Mosque.Seed = 1103;
		Building(Kit, Mosque);
		const FVector Minaret = Kit.Geography.GroundAt(FVector2D(319.0, 1219.0));
		Kit.Cylinder(EMapSurface::PlasterWhite, Minaret + FVector(0.f, 0.f, 750.f), 220.f, 1500.f);
		Kit.Cylinder(EMapSurface::PaintGreen, Minaret + FVector(0.f, 0.f, 1540.f), 260.f, 80.f);
		Kit.Cylinder(EMapSurface::PlasterWhite, Minaret + FVector(0.f, 0.f, 1680.f), 120.f, 200.f);

		// The paras: each a few homes of different designs facing their shared yard, a grove round them.
		struct FHome { FVector2D Offset; float Yaw; EHouseDesign Design; };
		struct FPara { FVector2D Yard; FHome Homes[3]; };
		const FPara Paras[] = {
			{ { 168.0, 1293.0 }, { { { -22.0, 2.0 }, FaceEast, EHouseDesign::Farmhouse }, { { 2.0, 19.0 }, FaceSouth, EHouseDesign::Cottage }, { { 23.0, 4.0 }, FaceWest, EHouseDesign::Villa } } },
			{ { 291.0, 1353.0 }, { { { -21.0, 2.0 }, FaceEast, EHouseDesign::Bungalow }, { { 2.0, 18.0 }, FaceSouth, EHouseDesign::BarnHouse }, { { 22.0, 1.0 }, FaceWest, EHouseDesign::FamilyHouse } } },
			{ { 352.0, 1270.0 }, { { { -19.0, 3.0 }, FaceEast, EHouseDesign::SemiDetached }, { { 3.0, 19.0 }, FaceSouth, EHouseDesign::Cottage }, { { 21.0, 1.0 }, FaceWest, EHouseDesign::Farmhouse } } },
		};
		int32 Built = 0;
		for (int32 ParaIndex = 0; ParaIndex < UE_ARRAY_COUNT(Paras); ++ParaIndex)
		{
			const FPara& Para = Paras[ParaIndex];
			for (int32 HomeIndex = 0; HomeIndex < 3; ++HomeIndex)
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
			const FVector Well = Kit.Geography.GroundAt(Para.Yard + FVector2D(-3.0, -6.0));
			Kit.Cylinder(EMapSurface::PaintGreen, Well + FVector(0.f, 0.f, 50.f), 14.f, 90.f, FQuat::Identity, EMapCollision::None, EMapCull::Small);
			const FVector Hay = Kit.Geography.GroundAt(Para.Yard + FVector2D(6.0, -9.0), -10.f);
			Kit.Cylinder(EMapSurface::Bamboo, Hay + FVector(0.f, 0.f, 120.f), 300.f, 240.f, FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			Kit.Cylinder(EMapSurface::Bamboo, Hay + FVector(0.f, 0.f, 280.f), 190.f, 90.f, FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			const EMapMesh Grove[] = { EMapMesh::Bamboo, EMapMesh::Banana, EMapMesh::Palm, EMapMesh::TreeBroad2, EMapMesh::Banana, EMapMesh::Palm2, EMapMesh::TreeBroad, EMapMesh::Bamboo };
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Grove); ++Index)
			{
				const double Angle = UE_TWO_PI * (Index + Random.FRandRange(0.f, 0.6f)) / UE_ARRAY_COUNT(Grove) + ParaIndex;
				const FVector2D Tree = Para.Yard + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Random.FRandRange(34.0, 42.0);
				if (Kit.IsFree(Tree, 1.5) && !Kit.Geography.IsWater(Tree, 20.f) && Kit.Geography.RoadDistance(Tree) > 2.5 && !FGeo::IsPaddy(Tree))
				{
					const bool bSolid = Grove[Index] != EMapMesh::Banana;
					Kit.Mesh(Grove[Index], FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(Tree, -15.f), FVector(Random.FRandRange(0.85f, 1.1f))),
						bSolid ? EMapCollision::Block : EMapCollision::None, bSolid ? EMapCull::Tree : EMapCull::Small, nullptr, bSolid);
					Kit.Marks.AddDot(Tree, 3.5f, TreeMark);
					Kit.Reserve(Tree, FVector2D(1.0, 1.0), 0.f, 0.5);
				}
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Village: %d homes in three paras, the haat, the school and the mosque."), Built);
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
		// A bamboo ramp at each end, from the bank up onto the deck, so the way on is a walk and not a jump.
		const float EndDeck = FMath::Max(Kit.Geography.HeightAt(From), Kit.Geography.HeightAt(To)) + 60.f;
		for (const double Sign : { -1.0, 1.0 })
		{
			const FVector2D End = Sign < 0.0 ? From : To;
			const FVector2D Foot = End + Along * Sign * 2.6;
			const float Ground = Kit.Geography.HeightAt(Foot);
			const float Rise = EndDeck - Ground;
			const float Pitch = FMath::Atan2(Rise, 260.f) * static_cast<float>(-Sign);
			const FVector2D Middle = FGeo::ToWorld2D((End + Foot) * 0.5);
			const FMapFrame Ramp(FTransform(FQuat(FRotator(0.f, Yaw, 0.f)) * FQuat(FVector::RightVector, -Pitch), FVector(Middle.X, Middle.Y, Ground + Rise * 0.5f - 5.f)));
			Kit.Box(Ramp, EMapSurface::Bamboo, FVector::ZeroVector, FVector(FMath::Sqrt(260.f * 260.f + Rise * Rise) + 10.f, 130.f, 10.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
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
		// In the cantonment's design: a compact base on its plateau above the Padma, nothing in it without a use. The
		// avenue runs in from the east gate on the west road to the parade ground; the barracks, the mess and the
		// headquarters face it from the north, the hangar, the motor pool and the helipad from the south; the quarter
		// guard and the armoury stand by the gates, the officers' houses in the north-west corner, a tower over the fence
		// at each corner. Rain trees line the avenue.
		FRandomStream Random(1201);
		const FVector2D Center(450.0, 1373.0);
		const FVector2D Half(115.0, 80.0);
		const FVector2D SW = Center - Half;
		const FVector2D NE = Center + Half;
		FenceLine(Kit, FVector2D(SW.X, NE.Y), NE, 185.0, 11.0, true);
		FenceLine(Kit, SW, FVector2D(NE.X, SW.Y), 0.0, 0.0, true);
		FenceLine(Kit, SW, FVector2D(SW.X, NE.Y), 0.0, 0.0, true);
		FenceLine(Kit, FVector2D(NE.X, SW.Y), NE, Half.Y, 13.0, true);
		// The gates: a striped boom across each road, a sentry box outside.
		GateBoom(Kit, FVector2D(NE.X + 2.5, Center.Y), FaceWest, 640.f);
		SentryBox(Kit, FVector2D(NE.X + 5.0, Center.Y - 8.0), FaceEast);
		GateBoom(Kit, FVector2D(520.0, NE.Y + 2.5), FaceNorth, 580.f);
		SentryBox(Kit, FVector2D(529.0, NE.Y + 5.0), FaceNorth);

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
			Kit.Box(Dais, EMapSurface::TinGreen, FVector(0.f, 0.f, 346.f), FVector(680.f, 380.f, 8.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			Kit.Box(Dais, EMapSurface::Metal, FVector(420.f, 0.f, 600.f), FVector(12.f, 12.f, 1200.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			Kit.Box(Dais, EMapSurface::PaintGreen, FVector(420.f, -70.f, 1130.f), FVector(4.f, 130.f, 80.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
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
			{ { 492.0, 1430.0 }, FaceSouth, 1600.f, 1000.f, 2, EMapSurface::PlasterWhite, EMapSurface::PaintGreen, EMapSurface::TinGrey, FBuildingSpec::ERoof::Flat, ELootTier::Best, 2 },
			{ { 545.0, 1385.0 }, FaceSouth, 900.f, 600.f, 1, EMapSurface::PlasterCream, EMapSurface::PaintGreen, EMapSurface::TinRed, FBuildingSpec::ERoof::Flat, ELootTier::Good, 1 },
			{ { 548.0, 1420.0 }, FaceWest, 1000.f, 800.f, 1, EMapSurface::ConcreteDark, EMapSurface::PaintGreen, EMapSurface::TinGrey, FBuildingSpec::ERoof::Flat, ELootTier::Best, 2 },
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
		// The officers' houses in their corner, each its own design.
		IronveilMapHouses::Build(Kit, EHouseDesign::Bungalow, FVector2D(365.0, 1437.0), FaceSouth, ELootTier::Medium, 3010);
		IronveilMapHouses::Build(Kit, EHouseDesign::Villa, FVector2D(400.0, 1435.0), FaceSouth, ELootTier::Medium, 3011);

		// South of the avenue: the hangar, its door to the avenue; the motor pool on its apron at the north road's end;
		// the helipad and the supply depot in the south-west.
		BigShed(Kit, FVector2D(460.0, 1340.0), FaceNorth, 4000.f, 2500.f, 1000.f, EMapSurface::TinGrey, EMapSurface::TinGrey, 1400.f, 750.f, true, ELootTier::Best, 4, 3200, ELootTheme::Military);
		Vehicle(Kit, Kit.Geography.GroundAt(FVector2D(452.0, 1359.0)), FaceNorth + 84.f, false, 3201);
		Kit.Reserve(FVector2D(452.0, 1359.0), FVector2D(1.5, 3.5), 0.f, 1.0);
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
			Kit.Box(Shed, EMapSurface::TinGreen, FVector(0.f, 0.f, 470.f), FVector(1500.f, 860.f, 10.f), FQuat(FVector::ForwardVector, 0.05f));
			Kit.Footprint(Pool, FVector2D(22.0, 10.0), FaceNorth, RoofColor(EMapSurface::TinGreen));
			Vehicle(Kit, Shed.World(FVector(-350.f, 0.f, 0.f)), FaceNorth, false, 3203);
			Vehicle(Kit, Shed.World(FVector(350.f, 0.f, 0.f)), FaceNorth - 3.f, false, 3204);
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
			Container(Kit, Kit.Geography.GroundAt(FVector2D(405.0, 1306.0)), FaceNorth, EMapSurface::ContainerGreen);
			Container(Kit, Kit.Geography.GroundAt(FVector2D(405.0, 1306.0)) + FVector(0.f, 0.f, 259.f), FaceNorth + 3.f, EMapSurface::ContainerGrey);
			Container(Kit, Kit.Geography.GroundAt(FVector2D(418.0, 1314.0)), FaceNorth - 4.f, EMapSurface::ContainerGreen);
			Kit.Reserve(FVector2D(411.0, 1310.0), FVector2D(12.0, 5.0), FaceNorth, 1.0);
			Kit.Loot(Kit.Geography.GroundAt(FVector2D(411.0, 1301.0)), ELootTier::Good, Random, ELootTheme::Military);
		}
		Bunker(Kit, FVector2D(460.0, 1301.0), FaceSouth, 3300);
		for (const FVector2D& Corner : { FVector2D(343.0, 1445.0), FVector2D(557.0, 1445.0), FVector2D(343.0, 1301.0), FVector2D(557.0, 1301.0) })
		{
			const bool bNorth = Corner.Y > Center.Y;
			StairTower(Kit, Corner, 0.f, bNorth ? 1100.f : 1200.f, EMapSurface::Concrete, bNorth ? EMapSurface::TinGreen : EMapSurface::TinRust, bNorth ? ELootTier::Best : ELootTier::Good,
				3401 + static_cast<int32>(Corner.X + Corner.Y));
		}
		// Sandbag walls inside the gates, waist high: the first cover through either.
		for (const FVector2D& Nest : { FVector2D(552.0, 1360.0), FVector2D(552.0, 1386.0), FVector2D(508.0, 1442.0) })
		{
			const FMapFrame Frame(Kit.Geography.GroundAt(Nest), Nest.Y > 1440.0 ? FaceNorth : FaceWest);
			for (int32 Row = 0; Row < 3; ++Row)
			{
				Kit.Box(Frame, EMapSurface::Sandbag, FVector(0.f, 0.f, 15.f + Row * 30.f), FVector(420.f, 60.f, 30.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
			Kit.Reserve(Nest, FVector2D(2.2, 0.5), Nest.Y > 1440.0 ? FaceNorth : FaceWest, 0.5);
		}
		// Rain trees along the avenue and mango trees round the officers' houses.
		for (double X = 424.0; X < 560.0; X += 16.0)
		{
			for (const double Y : { 1364.0, 1382.0 })
			{
				const FVector2D P(X + Random.FRandRange(-1.0, 1.0), Y);
				if (Kit.IsFree(P, 2.0) && Kit.Geography.RoadDistance(P) > 2.0)
				{
					Kit.Mesh(Y < Center.Y ? EMapMesh::TreeRain : EMapMesh::TreeBroad, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(P, -15.f),
						FVector(Random.FRandRange(0.75f, 0.9f))), EMapCollision::Block, EMapCull::Tree);
					Kit.Marks.AddDot(P, 4.f, TreeMark);
					Kit.Reserve(P, FVector2D(1.0), 0.f, 0.5);
				}
			}
		}
		for (int32 Index = 0; Index < 5; ++Index)
		{
			const FVector2D P(352.0 + Index * 14.0 + Random.FRandRange(-2.0, 2.0), 1423.0 + Random.FRandRange(-2.0, 2.0));
			if (Kit.IsFree(P, 2.0) && Kit.Geography.RoadDistance(P) > 2.0)
			{
				Kit.Mesh(Index % 2 ? EMapMesh::TreeBroad2 : EMapMesh::TreeBroad, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(P, -15.f)),
					EMapCollision::Block, EMapCull::Tree);
				Kit.Marks.AddDot(P, 4.f, TreeMark);
				Kit.Reserve(P, FVector2D(1.0), 0.f, 0.5);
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
		// Green bricks drying in long waist-high lines and fired bricks in head-high stacks, 12 m apart with lanes
		// between: cover to crouch behind that can be seen and shot over, and stacks to stand behind. Every row has its
		// own length and height and only some are roofed, so the yard reads as a working yard, not a grid of copies.
		int32 Rows = 0;
		int32 Stacks = 0;
		for (double Y = 846.0; Y < 972.0; Y += 12.0)
		{
			for (double X = 330.0; X < 590.0; X += 27.0)
			{
				const FVector2D P(X + Random.FRandRange(4.0, 14.0), Y + Random.FRandRange(-2.5, 2.5));
				const bool bStack = Random.FRand() < 0.35f;
				const float Length = bStack ? Random.FRandRange(300.f, 520.f) : Random.FRandRange(900.f, 2000.f);
				const float Width = bStack ? Random.FRandRange(180.f, 280.f) : 110.f;
				const float Height = bStack ? Random.FRandRange(150.f, 210.f) : Random.FRandRange(70.f, 115.f);
				const float Yaw = bStack ? FaceNorth + Random.FRandRange(-20.f, 20.f) : FaceNorth + Random.FRandRange(-4.f, 4.f);
				if (Random.FRand() < 0.12f || !CanPlace(Kit, P, Yaw, Length / 200.0, Width / 200.0, 3.0))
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

		// A compact old town on a grid of streets inside a ring street (paved roads, FIronveilMapGeography): four by four
		// blocks of 48 by 42 m, houses fronting the streets on both sides of each. The four middle blocks are built up
		// close, the blocks round them with more gardens and empty lots, the corners most, so the town has a dense core
		// and thins out to the country. No two neighbours share a design, none is over three floors.
		const FVector2D Square(TownX0 + TownBlockW * 1.5, TownY0 + TownBlockD * 1.5);
		IronveilMapStory::ClockTower(Kit, Square);
		Kit.Reserve(Square, FVector2D(TownBlockW * 0.5 - 2.0, TownBlockD * 0.5 - 2.0), 0.f, 0.0);
		Kit.Box(EMapSurface::Cobble, FVector(FGeo::ToWorld2D(Square), 400.f + 2.f - 10.f), FVector(TownBlockD * 100.f - 480.f, TownBlockW * 100.f - 480.f, 20.f));
		Kit.Marks.AddRect(Square, FVector2D(TownBlockW * 0.5 - 3.0, TownBlockD * 0.5 - 3.0), 0.f, FLinearColor(0.7f, 0.66f, 0.6f));

		// The town mosque fills the block west of the square, its front to the square's street.
		FBuildingSpec Mosque;
		Mosque.Center = FVector2D(TownX0 + TownBlockW * 0.5 + 2.0, TownY0 + TownBlockD * 1.5);
		Mosque.Yaw = FaceEast;
		Mosque.Width = 2000.f;
		Mosque.Depth = 1500.f;
		Mosque.FloorHeight = 520.f;
		Mosque.Wall = EMapSurface::PlasterWhite;
		Mosque.Trim = EMapSurface::PaintGreen;
		Mosque.RoofKind = FBuildingSpec::ERoof::Flat;
		Mosque.Loot = ELootTier::Medium;
		Mosque.LootTheme = ELootTheme::Commercial;
		Mosque.LootSpotsPerFloor = 2;
		Mosque.Seed = 4700;
		Building(Kit, Mosque);
		for (const float Side : { -1.f, 1.f })
		{
			const FVector Foot = Kit.Geography.GroundAt(Mosque.Center + FVector2D(8.5, Side * 6.0));
			Kit.Cylinder(EMapSurface::PlasterWhite, Foot + FVector(0.f, 0.f, 900.f), 240.f, 1800.f);
			Kit.Cylinder(EMapSurface::PaintGreen, Foot + FVector(0.f, 0.f, 1840.f), 280.f, 80.f);
			Kit.Cylinder(EMapSurface::PlasterWhite, Foot + FVector(0.f, 0.f, 1990.f), 130.f, 220.f);
		}

		int32 Built = 0;
		int32 Ruined = 0;
		// Fronts stand back from the street's middle: its half width (2 to 3 m on the main street), the pavement kept
		// clear along it (1 m) and a step to the door.
		constexpr double HalfStreet = 5.6;
		EHouseDesign Last = EHouseDesign::Count;
		for (int32 BlockY = 0; BlockY < TownBlocks; ++BlockY)
		{
			for (int32 BlockX = 0; BlockX < TownBlocks; ++BlockX)
			{
				const bool bOuterX = BlockX == 0 || BlockX == TownBlocks - 1;
				const bool bOuterY = BlockY == 0 || BlockY == TownBlocks - 1;
				// The square and the mosque's block are taken.
				if ((BlockX == 1 && BlockY == 1) || (BlockX == 0 && BlockY == 1))
				{
					continue;
				}
				const bool bCorner = bOuterX && bOuterY;
				const bool bInner = !bOuterX && !bOuterY;
				const double X0 = TownX0 + BlockX * TownBlockW + HalfStreet;
				const double X1 = TownX0 + (BlockX + 1) * TownBlockW - HalfStreet;
				const double Y0 = TownY0 + BlockY * TownBlockD + HalfStreet;
				const double Y1 = TownY0 + (BlockY + 1) * TownBlockD - HalfStreet;
				for (const int32 Row : { 0, 1 })
				{
					// Every block faces a street on both sides now the ring street runs round the town; the corners and
					// the ring keep more gardens and empty lots between their houses.
					const float Yaw = Row == 0 ? FaceSouth : FaceNorth;
					double Cursor = X0 + Random.FRandRange(0.0, 3.0);
					for (;;)
					{
						EHouseDesign Design = PickTownDesign(Random, bInner);
						for (int32 Try = 0; Try < 4 && Design == Last; ++Try)
						{
							Design = PickTownDesign(Random, bInner);
						}
						const FVector2D Half = IronveilMapHouses::HalfSize(Design);
						if (Cursor + 2.0 * Half.X > X1)
						{
							break;
						}
						const FVector2D P(Cursor + Half.X, Row == 0 ? Y0 + Half.Y : Y1 - Half.Y);
						Cursor += 2.0 * Half.X + (bInner ? Random.FRandRange(2.5, 5.0) : Random.FRandRange(5.0, 9.0));
						// Gardens, yards and empty lots between them, more of them toward the edge of town.
						if (Random.FRand() < (bInner ? 0.08f : (bCorner ? 0.35f : 0.16f)) || !CanBuild(Kit, P, Yaw, Half.X + 0.5, Half.Y + 0.5, 1.5))
						{
							continue;
						}
						// The surge reached the south of town: a lot there can be a ruin.
						if (BlockY == 0 && Random.FRand() < 0.2f)
						{
							IronveilMapStory::Ruin(Kit, P, Yaw, FMath::Max(Half.X * 200.f - 200.f, 600.f), FMath::Max(Half.Y * 200.f - 200.f, 600.f), 4800 + Ruined);
							++Ruined;
							continue;
						}
						IronveilMapHouses::Build(Kit, Design, P, Yaw, bInner ? ELootTier::Medium : ELootTier::Basic, 4000 + Built * 13);
						Last = Design;
						++Built;
					}
				}
			}
		}
		// Cars parked at the kerbs of the town's streets, each its own paint.
		int32 Cars = 0;
		const double Streets[] = { TownX0 + TownBlockW, TownX0 + TownBlockW * 2.0, TownX0 + TownBlockW * 3.0 };
		for (int32 Attempt = 0; Attempt < 40 && Cars < 6; ++Attempt)
		{
			const bool bNorthSouth = Random.FRand() < 0.5f;
			const double Line = bNorthSouth ? Streets[Random.RandRange(0, 2)] : TownY0 + TownBlockD * Random.RandRange(1, 3);
			const double Along = Random.FRandRange(6.0, (bNorthSouth ? TownBlockD : TownBlockW) * TownBlocks - 6.0);
			const double Kerb = (Random.FRand() < 0.5f ? -1.0 : 1.0) * 1.4;
			const FVector2D P = bNorthSouth ? FVector2D(Line + Kerb, TownY0 + Along) : FVector2D(TownX0 + Along, Line + Kerb);
			// On the street itself, clear of the junctions.
			const double ToJunction = FMath::Abs(FMath::Fmod(Along, bNorthSouth ? TownBlockD : TownBlockW) - (bNorthSouth ? TownBlockD : TownBlockW) * 0.5);
			if (Kit.Geography.RoadDistance(P) > -0.4 || ToJunction > 14.0)
			{
				continue;
			}
			ParkedCar(Kit, P, (bNorthSouth ? FaceNorth : FaceEast) + (Random.FRand() < 0.5f ? 0.f : 180.f), Random);
			++Cars;
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Old Town: %d buildings, %d ruins, the mosque, the bazaar and the clock tower square, %d parked cars."), Built, Ruined, Cars);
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

		// Outside the gate, the forecourt the road ends on, an old cannon either side of the way in.
		const FVector2D Forecourt(1506.0, 1250.0);
		Kit.Box(EMapSurface::Cobble, Kit.Geography.GroundAt(Forecourt, -14.f), FVector(1800.f, 1800.f, 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		Kit.Footprint(Forecourt, FVector2D(9.0), FaceNorth, FLinearColor(0.66f, 0.6f, 0.52f));
		for (const double Flank : { -7.0, 7.0 })
		{
			Cannon(Kit, Forecourt + FVector2D(-2.0, Flank), FaceWest);
		}
		// Inside, a garden: a cobbled walk from the gate to the hall and one across it, low hedges along them, a shade
		// tree in each lawn and a well.
		Kit.Box(EMapSurface::Cobble, Kit.Geography.GroundAt(FVector2D(1548.5, 1250.0), -10.f), FVector(500.f, 5300.f, 32.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		Kit.Box(EMapSurface::Cobble, Kit.Geography.GroundAt(FVector2D(1548.0, 1245.0), -11.f), FVector(7000.f, 400.f, 32.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		Kit.Marks.AddRect(FVector2D(1548.5, 1250.0), FVector2D(26.5, 2.5), 0.f, FLinearColor(0.66f, 0.6f, 0.52f));
		int32 Hedge = 0;
		for (double X = 1527.0; X < 1573.0; X += 3.2)
		{
			if (FMath::Abs(X - 1548.0) < 4.0)
			{
				continue;
			}
			for (const double Y : { 1246.0, 1254.0 })
			{
				Kit.Mesh(Hedge++ % 3 == 0 ? EMapMesh::Bush2 : EMapMesh::Bush, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(FVector2D(X, Y), -10.f),
					FVector(Random.FRandRange(0.7f, 0.85f))), EMapCollision::None, EMapCull::Small, nullptr, false);
			}
		}
		const struct { FVector2D P; EMapMesh Kind; float Scale; } GardenTrees[] = {
			{ { 1533.0, 1271.0 }, EMapMesh::TreeBroad2, 0.95f }, { { 1564.0, 1273.0 }, EMapMesh::TreeBroad, 1.f },
			{ { 1534.0, 1228.0 }, EMapMesh::TreeRain, 0.75f }, { { 1565.0, 1227.0 }, EMapMesh::TreeBroad3, 0.85f },
			{ { 1528.0, 1290.0 }, EMapMesh::Palm, 1.f }, { { 1528.0, 1210.0 }, EMapMesh::Palm2, 1.f },
		};
		for (const auto& Tree : GardenTrees)
		{
			Kit.Mesh(Tree.Kind, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(Tree.P, -15.f), FVector(Tree.Scale)), EMapCollision::Block, EMapCull::Tree);
			Kit.Marks.AddDot(Tree.P, 4.f, TreeMark);
		}
		{
			const FVector Well = Kit.Geography.GroundAt(FVector2D(1600.0, 1230.0));
			Kit.Cylinder(EMapSurface::BrickOld, Well + FVector(0.f, 0.f, 40.f), 320.f, 80.f, FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			Kit.Cylinder(EMapSurface::PaintBlack, Well + FVector(0.f, 0.f, 70.f), 250.f, 4.f, FQuat::Identity, EMapCollision::None, EMapCull::Small);
		}
		// The tomb in the north-east: a closed block with a turret at each corner and a dome on a drum, the fort's mark on
		// the skyline.
		{
			FBuildingSpec Tomb;
			Tomb.Center = FVector2D(1622.0, 1280.0);
			Tomb.Yaw = FaceWest;
			Tomb.Width = 1000.f;
			Tomb.Depth = 1000.f;
			Tomb.FloorHeight = 650.f;
			Tomb.Wall = EMapSurface::PlasterCream;
			Tomb.Trim = EMapSurface::BrickRed;
			Tomb.RoofKind = FBuildingSpec::ERoof::Flat;
			Tomb.bEnterable = false;
			Tomb.Loot = ELootTier::Basic;
			Tomb.Seed = 3810;
			Tomb.MapColor = FLinearColor(0.85f, 0.8f, 0.7f);
			Building(Kit, Tomb);
			const FVector Roof = Kit.Geography.GroundAt(Tomb.Center) + FVector(0.f, 0.f, 25.f + Tomb.FloorHeight - 5.f);
			DomeOn(Kit, Roof, 680.f, EMapSurface::PlasterCream);
			const FMapFrame TombFrame(Kit.Geography.GroundAt(Tomb.Center), Tomb.Yaw);
			for (const FVector2D& Corner : { FVector2D(-1, -1), FVector2D(1, -1), FVector2D(1, 1), FVector2D(-1, 1) })
			{
				const FVector Foot = TombFrame.World(FVector(Corner.X * 480.f, Corner.Y * 480.f, 0.f));
				Kit.Cylinder(EMapSurface::PlasterCream, Foot + FVector(0.f, 0.f, 450.f), 110.f, 900.f);
				Kit.Mesh(EMapMesh::Dome, FTransform(FRotator::ZeroRotator, Foot + FVector(0.f, 0.f, 900.f), FVector(1.1f)), EMapCollision::Block, EMapCull::Prop,
					Kit.Art.Surface(EMapSurface::PlasterCream));
			}
		}
		// The fort's mosque in the south-east, its door to the east, three domes over its prayer hall.
		{
			FBuildingSpec Mosque;
			Mosque.Center = FVector2D(1620.0, 1222.0);
			Mosque.Yaw = FaceEast;
			Mosque.Width = 1600.f;
			Mosque.Depth = 900.f;
			Mosque.FloorHeight = 500.f;
			Mosque.Wall = EMapSurface::PlasterWhite;
			Mosque.Trim = EMapSurface::BrickRed;
			Mosque.RoofKind = FBuildingSpec::ERoof::Flat;
			Mosque.Loot = ELootTier::Medium;
			Mosque.LootTheme = ELootTheme::Military;
			Mosque.LootSpotsPerFloor = 2;
			Mosque.Seed = 3820;
			Building(Kit, Mosque);
			const float RoofZ = Kit.Geography.HeightAt(Mosque.Center) + 25.f + Mosque.FloorHeight - 5.f;
			for (const double Offset : { -5.0, 0.0, 5.0 })
			{
				const FVector2D At = Mosque.Center + FVector2D(0.0, Offset);
				DomeOn(Kit, FVector(FGeo::ToWorld2D(At), RoofZ), Offset == 0.0 ? 440.f : 320.f, EMapSurface::PlasterWhite);
			}
		}
		// What is left of the old barracks along the walls.
		IronveilMapStory::Ruin(Kit, FVector2D(1545.0, 1288.0), FaceSouth, 2000.f, 700.f, 3830);
		IronveilMapStory::Ruin(Kit, FVector2D(1590.0, 1212.0), FaceNorth, 1600.f, 700.f, 3831);
		for (const FVector2D& Spot : { FVector2D(1540.0, 1262.0), FVector2D(1560.0, 1236.0), FVector2D(1610.0, 1244.0), FVector2D(1600.0, 1283.0) })
		{
			Kit.Loot(Kit.Geography.GroundAt(Spot), ELootTier::Medium, Random, ELootTheme::Military);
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
		// The yard: an apron just big enough for the container blocks, the warehouse and the office.
		Kit.Box(EMapSurface::Concrete, FVector(FGeo::ToWorld2D(FVector2D(1535.0, 398.0)), 300.f + 2.f - 10.f), FVector(31000.f, 29000.f, 20.f));
		Kit.Marks.AddRect(FVector2D(1535.0, 398.0), FVector2D(145.0, 155.0), 0.f, FLinearColor(0.7f, 0.7f, 0.68f));
		// A wire fence round the landward sides: the coast road in at the west gate, the road from the fort at the east
		// one, the lighthouse track out of a side gate; booms across the road gates and a sentry box at each.
		FenceLine(Kit, FVector2D(1380.0, 543.0), FVector2D(1540.0, 543.0), 92.0, 12.0, false, &Random);
		FenceLine(Kit, FVector2D(1540.0, 543.0), FVector2D(1690.0, 543.0), 68.0, 11.0, false, &Random);
		FenceLine(Kit, FVector2D(1380.0, 262.0), FVector2D(1380.0, 543.0), 0.0, 0.0, false, &Random);
		FenceLine(Kit, FVector2D(1690.0, 262.0), FVector2D(1690.0, 543.0), 148.0, 8.0, false, &Random);
		for (const double GateX : { 1472.0, 1608.0 })
		{
			GateBoom(Kit, FVector2D(GateX, 545.0), FaceNorth, 700.f);
			SentryBox(Kit, FVector2D(GateX + 9.0, 538.0), FaceWest);
		}
		const EMapSurface Colors[] = { EMapSurface::ContainerRed, EMapSurface::ContainerBlue, EMapSurface::ContainerGreen, EMapSurface::ContainerOrange, EMapSurface::ContainerGrey };
		int32 Containers = 0;
		// The stacking yard: blocks of two rows of four end to end, 16 m lanes between the rows and 9 m between the
		// blocks, stacks one to three high, a block now and then empty. The lanes from the two gates down to the quay stay
		// open, the trucks' way in. A maze to fight through, not a field to cross.
		for (double BandY = 330.0; BandY < 470.0; BandY += 16.0)
		{
			for (double BlockX = 1400.0; BlockX < 1650.0; BlockX += 34.0)
			{
				if (Random.FRand() < 0.22f || FMath::Abs(BlockX + 12.4 - 1472.0) < 20.0 || FMath::Abs(BlockX + 12.4 - 1608.0) < 20.0)
				{
					continue;
				}
				for (int32 Slot = 0; Slot < 8; ++Slot)
				{
					if (Random.FRand() < 0.12f)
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
					const int32 Height = Stack < 0.55f ? 1 : (Stack < 0.9f ? 2 : 3);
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
							Kit.Box(Frame, EMapSurface::Wood, FVector(-200.f, 122.f + 60.f + Step * 100.f, 40.f * (Step + 1)), FVector(110.f, 100.f, 80.f * (Step + 1)), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
						}
					}
					if (Random.FRand() < 0.14f)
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
		// The warehouse between the two gates, the port office by the west one, fuel tanks at the east end.
		BigShed(Kit, FVector2D(1560.0, 527.0), FaceSouth, 5000.f, 2400.f, 900.f, EMapSurface::TinGrey, EMapSurface::TinBlue, 1000.f, 600.f, false, ELootTier::Medium, 5, 4600, ELootTheme::Warehouse);
		FBuildingSpec Office;
		Office.Center = FVector2D(1430.0, 528.0);
		Office.Yaw = FaceSouth;
		Office.Width = 1600.f;
		Office.Depth = 1000.f;
		Office.Floors = 2;
		Office.Wall = EMapSurface::PlasterWhite;
		Office.Trim = EMapSurface::PaintBlue;
		Office.RoofKind = FBuildingSpec::ERoof::Flat;
		Office.bRoofAccess = true;
		Office.bBalconies = true;
		Office.Loot = ELootTier::Good;
		Office.LootTheme = ELootTheme::Commercial;
		Office.LootSpotsPerFloor = 2;
		Office.Seed = 4605;
		Building(Kit, Office);
		for (const FVector2D& Tank : { FVector2D(1652.0, 520.0), FVector2D(1665.0, 504.0) })
		{
			const FVector Ground = Kit.Geography.GroundAt(Tank);
			Kit.Cylinder(EMapSurface::PaintWhite, Ground + FVector(0.f, 0.f, 450.f), 1000.f, 900.f);
			Kit.Cylinder(EMapSurface::Metal, Ground + FVector(0.f, 0.f, 920.f), 980.f, 40.f);
			Kit.Footprint(Tank, FVector2D(5.0), 0.f, FLinearColor(0.85f, 0.85f, 0.82f));
		}
		// Trucks waiting in the lanes.
		for (int32 Index = 0; Index < 3; ++Index)
		{
			const FVector2D P(1440.0 + Index * 85.0, 490.0 + Random.FRandRange(-6.0, 6.0));
			if (Kit.IsFree(P, 3.0))
			{
				Vehicle(Kit, Kit.Geography.GroundAt(P), 90.f + Random.FRandRange(-12.f, 12.f), false, 4610 + Index);
				Kit.Reserve(P, FVector2D(3.5, 1.3), 0.f, 0.5);
			}
		}
		// Floodlight masts along the quay.
		for (double X = 1420.0; X < 1690.0; X += 90.0)
		{
			Kit.Box(EMapSurface::Metal, Kit.Geography.GroundAt(FVector2D(X, 300.0), 750.f), FVector(30.f, 30.f, 1500.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
			Kit.Box(EMapSurface::PaintWhite, Kit.Geography.GroundAt(FVector2D(X, 300.0), 1500.f), FVector(120.f, 60.f, 30.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		}
	}

	void BuildBridge(FIronveilMapKit& Kit, const FGeo::FBridge& Bridge, int32 Seed)
	{
		FRandomStream Random(Seed);
		// The ramps start level with the road's surface, which lies about 10 cm over the land levelled under it.
		const float StartRoad = Kit.Geography.HeightAt(Bridge.At(Bridge.RampStart)) + 10.f;
		const float EndRoad = Kit.Geography.HeightAt(Bridge.At(Bridge.RampEnd)) + 10.f;
		auto DeckHeight = [&](double Along)
		{
			if (Along < Bridge.DeckStart)
			{
				return FMath::Lerp(StartRoad, Bridge.DeckHeight, static_cast<float>((Along - Bridge.RampStart) / (Bridge.DeckStart - Bridge.RampStart)));
			}
			if (Along > Bridge.DeckEnd)
			{
				return FMath::Lerp(Bridge.DeckHeight, EndRoad, static_cast<float>((Along - Bridge.DeckEnd) / (Bridge.RampEnd - Bridge.DeckEnd)));
			}
			return Bridge.DeckHeight;
		};
		// The frame's X runs along the deck: east for a bridge along x, north for one along y.
		const FQuat Heading = Bridge.bAlongY ? FQuat::Identity : FQuat(FVector::UpVector, PI * 0.5f);
		const FVector Across = Bridge.bAlongY ? FVector(0.f, 1.f, 0.f) : FVector(1.f, 0.f, 0.f);
		const float Width = Bridge.Width;
		constexpr double Segment = 10.0;
		for (double Along = Bridge.RampStart; Along < Bridge.RampEnd - 0.1; Along += Segment)
		{
			const double Next = FMath::Min(Along + Segment, Bridge.RampEnd);
			const float Z0 = DeckHeight(Along);
			const float Z1 = DeckHeight(Next);
			const FVector2D Middle = Bridge.At((Along + Next) * 0.5);
			const FVector2D World = FGeo::ToWorld2D(Middle);
			const float Rise = Z1 - Z0;
			const float Length = static_cast<float>((Next - Along) * 100.0);
			const float Pitch = FMath::Atan2(Rise, Length);
			const FMapFrame Frame(FTransform(Heading * FQuat(FVector::RightVector, -Pitch), FVector(World.X, World.Y, (Z0 + Z1) * 0.5f)));
			const float Span = FMath::Sqrt(Length * Length + Rise * Rise) + 4.f;
			Kit.Box(Frame, EMapSurface::Asphalt, FVector(0.f, 0.f, -30.f), FVector(Span, Width, 60.f), FQuat::Identity, EMapCollision::Block, EMapCull::Never);
			Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, 0.f, -100.f), FVector(Span, Width - 200.f, 80.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
			for (const float Side : { -1.f, 1.f })
			{
				Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, Side * (Width * 0.5f - 15.f), 50.f), FVector(Span, 30.f, 100.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
			}
			if (Bridge.bTraffic)
			{
				// The highway's centre line; the local roads' bridges are unmarked like their roads.
				Kit.Box(Frame, EMapSurface::PaintWhite, FVector(0.f, 0.f, 1.f), FVector(Span * 0.4f, 15.f, 2.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			}
			// Piers under the deck, deep into the river, and lamp posts on alternate sides.
			const int32 Index = FMath::RoundToInt((Along - Bridge.RampStart) / Segment);
			if (Index % 3 == 1)
			{
				const float Ground = Kit.Geography.HeightAt(Middle);
				const float Top = (Z0 + Z1) * 0.5f - 140.f;
				const float Bottom = FMath::Min(Ground, 0.f) - 200.f;
				const FVector Centre(World.X, World.Y, (Top + Bottom) * 0.5f);
				if (Top - Bottom > 100.f)
				{
					for (const float Side : { -1.f, 1.f })
					{
						Kit.Cylinder(EMapSurface::Concrete, Centre + Across * Side * (Width * 0.3f), 200.f, Top - Bottom, FQuat::Identity, EMapCollision::Block, EMapCull::Never);
					}
				}
				const float Side = (Index / 3) % 2 ? 1.f : -1.f;
				Kit.Box(EMapSurface::Metal, FVector(World.X, World.Y, (Z0 + Z1) * 0.5f + 450.f) + Across * Side * (Width * 0.5f - 40.f), FVector(20.f, 20.f, 900.f), FQuat::Identity,
					EMapCollision::Block, EMapCull::Prop);
			}
		}
		const FVector2D Middle = Bridge.Middle();
		const double HalfLength = (Bridge.RampEnd - Bridge.RampStart) * 0.5;
		Kit.Marks.AddRect(Middle, FVector2D(HalfLength, Width / 200.0), Bridge.bAlongY ? 90.f : 0.f, FLinearColor(0.82f, 0.82f, 0.8f));
		Kit.Reserve(Middle, FVector2D(HalfLength, Width / 200.0 + 1.0), Bridge.bAlongY ? FaceWest : FaceNorth, 2.0);
		if (!Bridge.bTraffic)
		{
			return;
		}
		// Stalled traffic for cover, and loot among it.
		struct FStall { double Along; double Lane; float Turn; bool bBus; };
		// Along is metres from the middle of the deck.
		const FStall Traffic[] = { { -45.0, -3.5, 4.f, false }, { -22.0, 3.0, -8.f, true }, { 0.0, -2.0, 15.f, false }, { 22.0, 3.5, 3.f, false }, { 44.0, -3.0, -5.f, true } };
		const double DeckMiddle = (Bridge.DeckStart + Bridge.DeckEnd) * 0.5;
		const FVector2D Side = Bridge.bAlongY ? FVector2D(1.0, 0.0) : FVector2D(0.0, 1.0);
		const float Facing = Bridge.bAlongY ? FaceWest : FaceNorth;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Traffic); ++Index)
		{
			const FStall& Stall = Traffic[Index];
			const FVector2D P = Bridge.At(DeckMiddle + Stall.Along) + Side * Stall.Lane;
			const FVector2D World = FGeo::ToWorld2D(P);
			const float Deck = DeckHeight(DeckMiddle + Stall.Along);
			Vehicle(Kit, FVector(World.X, World.Y, Deck), Facing + Stall.Turn, Stall.bBus, Seed + 10 + Index);
			const FVector2D LootSpot = FGeo::ToWorld2D(P + Side * 2.5);
			Kit.Loot(FVector(LootSpot.X, LootSpot.Y, Deck), ELootTier::Medium, Random);
		}
		Rickshaw(Kit, FVector(FGeo::ToWorld2D(Bridge.At(DeckMiddle - 12.0) + Side), Bridge.DeckHeight), 30.f, Seed + 20);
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
				// A verge kept clear along the highway (3 m) and the local roads (2 m); in Old Town only a pavement, the houses
				// fronting the street.
				const FVector2D Middle = (A + B) * 0.5;
				const bool bTownStreet = FGeo::RectangleWeight(Middle, IronveilMapLayout::On(IronveilMapLayout::OldTown, { 1201.0, 1240.0 }), FVector2D(100.0, 92.0), 1.0) > 0.5;
				const double Clearance = bTownStreet || Road.Kind == FGeo::FRoad::EKind::Street ? 1.0 : (Road.Kind == FGeo::FRoad::EKind::Highway ? 3.0 : 2.0);
				Kit.Reserve(Middle, FVector2D(FVector2D::Distance(A, B) * 0.5, Road.Width * 0.5), FMath::RadiansToDegrees(FMath::Atan2(Along.X, Along.Y)), Clearance);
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

	/** Inside a place's built-up ground, where the scattered trees and cover stay out (each place plants its own). */
	bool IsInBuiltUpArea(const FVector2D& P)
	{
		using namespace IronveilMapLayout;
		struct FArea { FVector2D Center; FVector2D Half; };
		const FArea Areas[] = {
			{ On(OldTown, { 1201.0, 1240.0 }), { 112.0, 104.0 } },
			{ On(Coast, { 1535.0, 400.0 }), { 160.0, 172.0 } },
			{ On(Cantonment, { 450.0, 1373.0 }), { 125.0, 90.0 } },
			{ On(BrickFields, { 420.0, 900.0 }), { 195.0, 112.0 } },
			{ On(BrickFields, { 680.0, 930.0 }), { 45.0, 35.0 } },
			{ { 890.0, 300.0 }, { 165.0, 165.0 } },
			{ { 255.0, 1255.0 }, { 130.0, 100.0 } },
			{ On(Fort, { 1580.0, 1250.0 }), { 66.0, 56.0 } },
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
	 * Trees along the roads, as the delta plants them: broad shade trees and rain trees at intervals on both verges of
	 * the paved roads, palms nearer the sea, a palm, a bamboo clump or a banana now and then along the tracks. Not in
	 * the built-up places, on the bridges, in the water or on the fields.
	 */
	int32 BuildRoadsideTrees(FIronveilMapKit& Kit, FRandomStream& Random)
	{
		int32 Planted = 0;
		for (const FGeo::FRoad& Road : Kit.Geography.GetRoads())
		{
			const double Spacing = Road.bPaved ? 19.0 : 27.0;
			const float Chance = Road.bPaved ? 0.7f : 0.4f;
			double Carried = Random.FRandRange(0.0, Spacing);
			for (int32 Index = 0; Index + 1 < Road.Points.Num(); ++Index)
			{
				const FVector2D A = Road.Points[Index];
				const FVector2D B = Road.Points[Index + 1];
				const double Length = FVector2D::Distance(A, B);
				const FVector2D Along = (B - A) / FMath::Max(Length, 0.01);
				const FVector2D Side(Along.Y, -Along.X);
				for (double At = Carried; At < Length; At += Spacing)
				{
					for (const double Sign : { -1.0, 1.0 })
					{
						const FVector2D P = A + Along * At + Side * Sign * (Road.Width * 0.5 + Random.FRandRange(4.0, 6.5));
						if (Random.FRand() > Chance || IsInBuiltUpArea(P) || FGeo::IsPaddy(P) || Kit.Geography.IsWater(P, 40.f) || Kit.Geography.RiverDistance(P) < 6.0
							|| Kit.Geography.RoadDistance(P) < 3.0 || !Kit.IsFree(P, 2.0) || Kit.Geography.SlopeAt(P) > 0.35f)
						{
							continue;
						}
						const double Sea = Kit.Geography.SeaDistance(P);
						const float Roll = Random.FRand();
						EMapMesh Kind;
						if (!Road.bPaved)
						{
							Kind = Roll < 0.4f ? EMapMesh::Palm : (Roll < 0.7f ? EMapMesh::Bamboo : EMapMesh::Banana);
						}
						else if (Sea > -200.0)
						{
							Kind = Roll < 0.7f ? EMapMesh::Palm : EMapMesh::TreeBroad;
						}
						else
						{
							Kind = Roll < 0.45f ? EMapMesh::TreeBroad : (Roll < 0.8f ? EMapMesh::TreeRain : EMapMesh::Palm);
						}
						const bool bTree = Kind != EMapMesh::Banana;
						Kit.Mesh(PlantVariant(Kind, P), FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(P, -15.f), FVector(Random.FRandRange(0.8f, 1.15f))),
							bTree ? EMapCollision::Block : EMapCollision::None, bTree ? EMapCull::Tree : EMapCull::Small, nullptr, bTree);
						Kit.Marks.AddDot(P, Kind == EMapMesh::TreeRain ? 6.f : 4.f, TreeMark);
						Kit.Reserve(P, FVector2D(1.0), 0.f, 1.0);
						++Planted;
					}
				}
				Carried = FMath::Fmod(Carried - Length, Spacing);
				if (Carried < 0.0)
				{
					Carried += Spacing;
				}
			}
		}
		return Planted;
	}

	/** Trees, palms, bamboo, mangroves, bushes and rocks over the open land, by region. */
	void BuildFoliage(FIronveilMapKit& Kit)
	{
		FRandomStream Random(2201);
		const int32 Roadside = BuildRoadsideTrees(Kit, Random);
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
				const bool bTown = IsInBuiltUpArea(P);
				if (bTea || bTown)
				{
					continue;
				}
				const double North = FGeo::MapSize - P.Y;
				const double West = P.Y > 460.0 ? P.X : 1.0e6;
				const double East = P.Y > 640.0 ? FGeo::MapSize - P.X : 1.0e6;
				const bool bRidge = FMath::Min3(North, West, East) < 80.0;
				const bool bVillage = FGeo::RectangleWeight(P, FVector2D(255.0, 1255.0), FVector2D(200.0, 170.0), 20.0) > 0.5;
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
					// Open country: a lone tree or a bush here and there; the trees stand along the roads and round the
					// homesteads, the fields stay open.
					Kind = Roll < 0.015 ? EMapMesh::TreeRain : (Roll < 0.03 ? EMapMesh::TreeBroad : (Roll < 0.06 ? EMapMesh::Bush : (Roll < 0.066 ? EMapMesh::Palm : EMapMesh::Count)));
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
		UE_LOG(LogIronveilContent, Display, TEXT("Foliage: %d trees along the roads, %d plants and rocks over the land."), Roadside, Placed);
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
		const FVector2D Places[] = { { 255.0, 1230.0 }, On(Cantonment, { 450.0, 1373.0 }), On(BrickFields, { 420.0, 900.0 }), On(Sundarbans, { 420.0, 540.0 }),
			On(TeaGardens, { 1420.0, 1640.0 }), On(OldTown, { 1201.0, 1240.0 }), On(Coast, { 1535.0, 420.0 }), On(Coast, { 1180.0, 470.0 }), { 845.0, 600.0 },
			{ 1214.0, 1040.0 } };
		// Teams: west of the river at the brick fields, east of it in Old Town.
		AddSpawns(Kit, On(BrickFields, { 600.0, 880.0 }), 40.0, 8, TeamATag, 5100);
		AddSpawns(Kit, On(OldTown, { 1150.0, 1150.0 }), 40.0, 8, TeamBTag, 5101);
		// Co-op: the players in the village, the bots spread over the places.
		AddSpawns(Kit, FVector2D(262.0, 1205.0), 20.0, 2, PlayerTag, 5200);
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
	for (int32 Index = 0; Index < Kit.Geography.GetBridges().Num(); ++Index)
	{
		BuildBridge(Kit, Kit.Geography.GetBridges()[Index], 4800 + Index * 100);
	}
	BuildVillage(Kit);
	// Bamboo footbridges: the other ways across, each far from the road bridges so a team cut off at one has another:
	// over the Padma in the west, the Jamuna at its ghat in the north, the lower river by the rice mill.
	BambooBridge(Kit, FVector2D(150.0, 690.0), FVector2D(150.0, 750.0));
	FootbridgeAcross(Kit, FVector2D(650.0, 1424.0), FVector2D(1.0, 0.0));
	FootbridgeAcross(Kit, FVector2D(648.0, 300.0), FVector2D(1.0, 0.0));
	IronveilMapCompounds::BuildPaddyPaths(Kit);
	IronveilMapCompounds::Build(Kit);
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
	const FEntry Entries[] = {
		{ TEXT("Village"), { 255.0, 1255.0 }, 140.0, true },
		{ TEXT("Cantonment"), On(Cantonment, { 450.0, 1373.0 }), 130.0, true },
		{ TEXT("Brick Fields"), On(BrickFields, { 420.0, 900.0 }), 190.0, true },
		{ TEXT("Garment Factory"), On(BrickFields, { 680.0, 930.0 }), 40.0, false },
		{ TEXT("Sundarbans"), { 280.0, 195.0 }, 230.0, true },
		{ TEXT("Tea Gardens"), On(TeaGardens, { 1460.0, 1700.0 }), 320.0, true },
		{ TEXT("Old Town"), On(OldTown, { 1201.0, 1240.0 }), 105.0, true },
		{ TEXT("Manor"), On(TeaGardens, { 1452.0, 1745.0 }), 40.0, false },
		{ TEXT("Fort"), On(Fort, { 1580.0, 1250.0 }), 75.0, true },
		{ TEXT("Ship-Breaking Yard"), { 890.0, 300.0 }, 170.0, true },
		{ TEXT("Port"), On(Coast, { 1535.0, 400.0 }), 170.0, true },
		{ TEXT("Bridge Market"), { 845.0, 605.0 }, 40.0, false },
		{ TEXT("Rice Mill"), { 548.0, 395.0 }, 35.0, false },
		{ TEXT("Jamuna Ghat"), { 600.0, 1415.0 }, 35.0, false },
		{ TEXT("Fishing Hamlet"), { 1408.0, 610.0 }, 35.0, false },
		{ TEXT("Clinic"), { 986.0, 986.0 }, 25.0, false },
		{ TEXT("Police Post"), { 1072.0, 793.0 }, 25.0, false },
		{ TEXT("Launch Ghat"), { 700.0, 759.0 }, 25.0, false },
		// The road bridges (FIronveilMapGeography::GetBridges), where the rivers can be crossed on a road.
		{ TEXT("Big Bridge"), { 654.0, 560.0 }, 90.0, false },
		{ TEXT("North Bridge"), { 649.0, 1180.0 }, 70.0, false },
		{ TEXT("Padma Bridge"), { 330.0, 703.0 }, 70.0, false },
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
	/** How far a road flares out to its bridge's deck before it reaches the ramp (metres). */
	constexpr double BridgeFlareLength = 25.0;

	/** One cross-section of a road's mesh. */
	struct FRoadRow
	{
		FVector2D Point;
		FVector2D Direction;
		float Height = 0.f;
		double Half = 0.0;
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
	 * How far a road's surface sits over the land levelled under it (cm). Where two meet, the one with the right of way
	 * lies a little higher, so the one giving way runs under its edge rather than fighting it for the same depth. The
	 * verges dip 14 cm, so even the highest stays under the land at its edges.
	 */
	float RoadLift(const FGeo::FRoad& Road, int32 RoadCount)
	{
		const float Class = Road.bPaved ? (Road.Width >= 7.5 ? 8.5f : (Road.Width >= 5.5 ? 7.5f : 6.5f)) : (Road.Width >= 3.5 ? 5.f : 4.5f);
		return Class + 0.4f * (1.f - static_cast<float>(Road.Rank) / FMath::Max(RoadCount, 1));
	}

	/**
	 * How far P lies outside the tarmac of the nearest road with right of way over Road (metres, negative on it), or a
	 * large number if there is none near.
	 */
	double DepthUnderRightOfWay(const TArray<FGeo::FRoad>& Roads, const FGeo::FRoad& Road, const FVector2D& P)
	{
		using EEnd = FGeo::FRoad::EEnd;
		double Nearest = 1.0e6;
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
				Nearest = FMath::Min(Nearest, Outside);
			}
		}
		return Nearest;
	}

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
		Stations.Sort();

		TArray<FRoadRow> Rows;
		auto AddRow = [&](const FVector2D& Point, const FVector2D& Direction, float Height, double Half, double V)
		{
			// On the other road's tarmac this one is left out; just off it, it dips 2 cm so that where the two overlap
			// (a flare's edge, a crossing's side) the road with right of way is always the one on top.
			const double Depth = DepthUnderRightOfWay(Roads, Road, Point);
			FRoadRow& Row = Rows.AddDefaulted_GetRef();
			Row.Point = Point;
			Row.Direction = Direction;
			Row.Height = Height - 2.f * static_cast<float>(1.0 - FMath::SmoothStep(1.0, 4.0, Depth));
			Row.Half = Half;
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

bool IronveilMapPlaces::BuildRoadMeshes(const FIronveilMapGeography& Geography, UMaterialInterface* Highway, UMaterialInterface* Local, UMaterialInterface* Track,
	TArray<IronveilMapTerrain::FTile>& OutMeshes)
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
		// A ribbon a few centimetres over the levelled ground, its edges dipping into it so no gap shows. Where it lies
		// on a road with the right of way it is left out, so only one surface and one set of markings shows there.
		const TArray<FRoadRow> Rows = RoadRows(Roads, Road);
		const FVector2D Origin = FGeo::ToWorld2D(Road.Points[0]);
		const float Lift = RoadLift(Road, Roads.Num());
		FIronveilMeshBuilder Mesh;
		TArray<int32> Previous;
		bool bPreviousBuried = true;
		for (const FRoadRow& Row : Rows)
		{
			const FVector2D Across(-Row.Direction.Y, Row.Direction.X);
			// The verges (U 0 and 1) show the road's crumbled edge, not more road.
			const double Offsets[] = { -(Row.Half + 0.35), -Row.Half, 0.0, Row.Half, Row.Half + 0.35 };
			const float Us[] = { 0.f, 0.f, 0.5f, 1.f, 1.f };
			TArray<int32> Vertices;
			for (int32 Column = 0; Column < UE_ARRAY_COUNT(Offsets); ++Column)
			{
				const bool bVerge = Column == 0 || Column == UE_ARRAY_COUNT(Offsets) - 1;
				const FVector2D World = FGeo::ToWorld2D(Row.Point + Across * Offsets[Column]) - Origin;
				Vertices.Add(Mesh.AddVertex(FVector3f(World.X, World.Y, Row.Height + Lift - (bVerge ? 14.f : 0.f)), FVector3f::UpVector, FLinearColor::White,
					FVector2f(Us[Column], static_cast<float>(Row.V))));
			}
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
		const FString Name = FString::Printf(TEXT("/Game/Maps/BengalDelta/Roads/SM_BD_Road_%02d"), RoadIndex);
		UMaterialInterface* Material = Road.Kind == FGeo::FRoad::EKind::Highway ? Highway : (Road.bPaved ? Local : Track);
		UStaticMesh* Saved = IronveilMeshAssets::SaveStaticMesh(Name, { &Mesh }, { 1.f }, { Material }, EIronveilMeshCollision::None,
			FIronveilMeshCollisionShapes(), -1, /*bFullPrecisionUVs*/ true);
		bOk &= Saved != nullptr;
		OutMeshes.Add({ Saved, FVector(Origin.X, Origin.Y, 0.0), true });
	}
	return bOk;
}
