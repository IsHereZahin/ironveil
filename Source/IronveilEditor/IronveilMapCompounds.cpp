#include "IronveilMapCompounds.h"
#include "IronveilMapShowcase.h"

#include "IronveilEditorAssets.h"
#include "IronveilMapFoliage.h"
#include "IronveilMapGeography.h"
#include "IronveilMapHouses.h"
#include "IronveilMapKit.h"

// Helpers in a named namespace: the editor module builds in unity mode, where the map's other files keep helpers of
// the same names in their anonymous namespaces.
namespace IronveilMapCompoundsDetail
{
	using FGeo = FIronveilMapGeography;
	using namespace IronveilMapBuild;

	// Yaws that turn a building's front (its local -Y side) to face a direction.
	constexpr float ToNorth = 90.f;
	constexpr float ToSouth = -90.f;
	constexpr float ToWest = 0.f;
	constexpr float ToEast = 180.f;

	const FLinearColor TreeDot(0.2f, 0.32f, 0.16f);
	const FLinearColor RoofDot(0.62f, 0.42f, 0.3f);

	/** A frame's local X in map metres for a yaw. */
	FVector2D AxisX(float Yaw)
	{
		const double Radians = FMath::DegreesToRadians(Yaw);
		return FVector2D(FMath::Sin(Radians), FMath::Cos(Radians));
	}

	/** The map point at local (X, Y) metres of a frame centred at Center turned by Yaw. */
	FVector2D LocalPoint(const FVector2D& Center, float Yaw, double X, double Y)
	{
		const FVector2D AX = AxisX(Yaw);
		return Center + AX * X + FVector2D(AX.Y, -AX.X) * Y;
	}

	void Tree(FIronveilMapKit& Kit, EMapMesh Kind, const FVector2D& P, float Scale, FRandomStream& Random)
	{
		const bool bSolid = Kind != EMapMesh::Bush && Kind != EMapMesh::Bush2;
		if (!Kit.IsFree(P, 1.5) || Kit.Geography.IsWater(P, 20.f) || Kit.Geography.RoadDistance(P) < 2.5
			|| (bSolid && (!Kit.ClearOfStructures(P, IronveilMapFoliage::CrownRadius(Kind) * Scale * 0.8) || !Kit.HasRoomForTree(P, IronveilMapFoliage::CrownRadius(Kind) * Scale))))
		{
			return;
		}
		Kit.Mesh(Kind, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(P, -15.f), FVector(Scale)),
			bSolid ? EMapCollision::Block : EMapCollision::None, bSolid ? EMapCull::Tree : EMapCull::Small, nullptr, bSolid);
		Kit.Marks.AddDot(P, Kind == EMapMesh::Palm || Kind == EMapMesh::Palm2 ? 3.f : 4.f, TreeDot);
		Kit.Reserve(P, FVector2D(1.0), 0.f, 0.5);
	}

	/** A homestead's grove round it: areca palms, a bamboo clump, bushes and a shade tree or two, never a ring of one kind. */
	void Grove(FIronveilMapKit& Kit, const FVector2D& Center, double Radius, int32 Count, FRandomStream& Random)
	{
		const EMapMesh Kinds[] = { EMapMesh::Bush2, EMapMesh::Palm, EMapMesh::Bamboo, EMapMesh::TreeBroad2, EMapMesh::Palm2, EMapMesh::TreeRain2, EMapMesh::TreeColumn2, EMapMesh::TreeBroad };
		const double Start = Random.FRandRange(0.0, UE_TWO_PI);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const double Angle = Start + UE_TWO_PI * Index / Count + Random.FRandRange(-0.25, 0.25);
			const FVector2D P = Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius * Random.FRandRange(0.85, 1.15);
			Tree(Kit, Kinds[(Index + Random.RandRange(0, 7)) % UE_ARRAY_COUNT(Kinds)], P, Random.FRandRange(0.95f, 1.12f), Random);
		}
	}

	/** A fuel station's canopy on four columns over two pump islands, in Frame (its apron is the caller's). */
	void FuelCanopy(FIronveilMapKit& Kit, const FMapFrame& Frame)
	{
		for (const FVector2D& Column : { FVector2D(-600, -350), FVector2D(600, -350), FVector2D(-600, 350), FVector2D(600, 350) })
		{
			Kit.Box(Frame, EMapSurface::PaintWhite, FVector(Column.X, Column.Y, 260.f), FVector(40.f, 40.f, 520.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Box(Frame, EMapSurface::PaintWhite, FVector(0.f, 0.f, 540.f), FVector(1500.f, 950.f, 40.f));
		Kit.Box(Frame, EMapSurface::CanvasRed, FVector(0.f, 0.f, 575.f), FVector(1520.f, 970.f, 30.f));
		for (const float X : { -300.f, 300.f })
		{
			Kit.Box(Frame, EMapSurface::Concrete, FVector(X, 0.f, 10.f), FVector(160.f, 520.f, 20.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			for (const float Y : { -160.f, 160.f })
			{
				Kit.Box(Frame, EMapSurface::PaintWhite, FVector(X, Y, 85.f), FVector(70.f, 50.f, 150.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				Kit.Box(Frame, EMapSurface::CanvasRed, FVector(X, Y, 150.f), FVector(74.f, 54.f, 20.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			}
		}
	}

	/** A grain silo 11 m tall at P, its cap on top. */
	void Silo(FIronveilMapKit& Kit, const FVector2D& P)
	{
		const FVector Ground = Kit.Geography.GroundAt(P);
		Kit.Cylinder(EMapSurface::Metal, Ground + FVector(0.f, 0.f, 550.f), 460.f, 1100.f);
		Kit.Cylinder(EMapSurface::TinGrey, Ground + FVector(0.f, 0.f, 1160.f), 300.f, 120.f);
		Kit.Footprint(P, FVector2D(2.4), 0.f, FLinearColor(0.7f, 0.7f, 0.68f));
	}

	/** Two or three haystacks round a pole, the shape they are built in across the delta. */
	void Haystacks(FIronveilMapKit& Kit, const FVector2D& Center, FRandomStream& Random)
	{
		const int32 Count = Random.RandRange(2, 3);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FVector2D P = Center + FVector2D(Index * 4.2, Random.FRandRange(-1.5, 1.5));
			const float Size = Random.FRandRange(240.f, 320.f);
			// Never on the track into the yard or beside it.
			if (Kit.Geography.RoadDistance(P) < Size / 200.0 + 1.0)
			{
				continue;
			}
			Haystack(Kit, Kit.Geography.GroundAt(P, -10.f), Size);
			Kit.Marks.AddDot(P, Size / 200.f, FLinearColor(0.7f, 0.62f, 0.4f));
		}
		Kit.Reserve(Center + FVector2D(4.0, 0.0), FVector2D(6.0, 3.0), 0.f, 0.5);
	}

	/**
	 * A low yard wall round a compound (local half sizes in metres), waist high so it can be vaulted and shot over:
	 * the way in on the front (local -Y), a gap in one side and one at the back where the farm folk cut through, and a
	 * few stretches fallen, so it can be walked into from more than one side.
	 */
	void YardWall(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, double HalfX, double HalfY, EMapSurface Look, FRandomStream& Random, double BackGapX = 0.0)
	{
		constexpr double Piece = 3.0;
		auto Run = [&](const FVector2D& From, const FVector2D& To, double GapAt, double GapWidth)
		{
			const double Length = FVector2D::Distance(From, To);
			const FVector2D Along = (To - From) / Length;
			const float RunYaw = FMath::RadiansToDegrees(FMath::Atan2(Along.X, Along.Y));
			for (double S = 0.0; S + 0.1 < Length; S += Piece)
			{
				const double Mid = S + Piece * 0.5;
				if ((GapWidth > 0.0 && FMath::Abs(Mid - Length * GapAt) < GapWidth * 0.5) || Random.FRand() < 0.12f)
				{
					continue;
				}
				const FVector2D P = From + Along * Mid;
				if (Kit.Geography.RoadDistance(P) < 1.0)
				{
					continue;
				}
				const float Height = Random.FRandRange(85.f, 115.f);
				const FMapFrame Frame(Kit.Geography.GroundAt(P, -10.f), RunYaw);
				Kit.Box(Frame, Look, FVector(0.f, 0.f, Height * 0.5f), FVector(Piece * 100.f + 2.f, 24.f, Height + 10.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
		};
		const FVector2D A = LocalPoint(Center, Yaw, -HalfX, -HalfY);
		const FVector2D B = LocalPoint(Center, Yaw, HalfX, -HalfY);
		const FVector2D C = LocalPoint(Center, Yaw, HalfX, HalfY);
		const FVector2D D = LocalPoint(Center, Yaw, -HalfX, HalfY);
		Run(A, B, 0.5, 6.0);
		Run(B, C, Random.FRandRange(0.35f, 0.65f), 4.0);
		// Behind the house (BackGapX metres along local X), wide enough for its back door wherever along the back it is,
		// so the door never opens on to the wall (12 m between the pieces' middles, 9 m clear at the least).
		Run(C, D, (HalfX - BackGapX) / (2.0 * HalfX), 12.0);
		Run(D, A, 0.5, 0.0);
	}

	/** Wooden country boats drawn up or moored, heeled a little. */
	void Boat(FIronveilMapKit& Kit, const FVector2D& P, float Yaw, float Heel, float Lift)
	{
		const FVector2D World = FGeo::ToWorld2D(P);
		const FTransform Hull(FRotator(0.f, Yaw, Heel), FVector(World.X, World.Y, FMath::Max(Kit.Geography.HeightAt(P), -20.f) + Lift), FVector(0.1f, 0.11f, 0.12f));
		Kit.Mesh(EMapMesh::Hull, Hull, EMapCollision::Block, EMapCull::Prop, Kit.Art.Surface(EMapSurface::WoodDark));
		Kit.Marks.AddRect(P, FVector2D(6.0, 1.1), 90.f - Yaw, FLinearColor(0.45f, 0.34f, 0.24f));
		Kit.Reserve(P, FVector2D(6.2, 1.3), Yaw, 0.5);
	}

	/** A jetty of planks on posts from the bank out over the water along Direction, Length metres. */
	void Jetty(FIronveilMapKit& Kit, const FVector2D& Bank, const FVector2D& Direction, double Length)
	{
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Direction.X, Direction.Y));
		const float Deck = FMath::Max(Kit.Geography.HeightAt(Bank), 60.f) + 20.f;
		// Where the bank lies lower than the deck, timber steps up on to it from the land behind.
		const FVector2D Land = Bank - Direction * 0.5;
		const float Rise = Deck - Kit.Geography.HeightAt(Land);
		double Back = 0.0;
		if (Rise > 26.f)
		{
			// The steps climb along their frame's X, which the yaw turns to Direction, and end where the planks begin.
			const float Run = StairRun(Rise, 18.f, 30.f);
			Back = Run / 100.0;
			const FVector2D Foot = FGeo::ToWorld2D(Bank - Direction * Back);
			const FMapFrame Steps(FVector(Foot.X, Foot.Y, Deck - Rise), Yaw);
			Stairs(Kit, Steps, FVector::ZeroVector, Rise, 200.f, EMapSurface::Wood, 18.f, 30.f);
			Kit.Box(Steps, EMapSurface::WoodDark, FVector(Run * 0.5f, 0.f, -40.f), FVector(Run, 200.f, 80.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Route(FString::Printf(TEXT("Jetty (%.0f, %.0f): out to its end"), Bank.X, Bank.Y),
			{ Kit.Geography.GroundAt(Bank - Direction * (Back + 1.5)), FVector(FGeo::ToWorld2D(Bank + Direction * (Length - 1.0)), Deck) });
		for (double S = 0.0; S < Length; S += 2.0)
		{
			const FVector2D P = Bank + Direction * (S + 1.0);
			const FVector2D World = FGeo::ToWorld2D(P);
			const FMapFrame Frame(FVector(World.X, World.Y, Deck), Yaw);
			Kit.Box(Frame, EMapSurface::Wood, FVector(0.f, 0.f, -5.f), FVector(206.f, 220.f, 10.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			const float Ground = FMath::Min(Kit.Geography.HeightAt(P), 0.f) - 100.f;
			for (const float Side : { -1.f, 1.f })
			{
				Kit.Box(Frame, EMapSurface::WoodDark, FVector(0.f, Side * 100.f, (Ground - Deck) * 0.5f), FVector(14.f, 14.f, Deck - Ground), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			}
		}
		Kit.Marks.AddRect(Bank + Direction * Length * 0.5, FVector2D(Length * 0.5, 1.2), 90.f - Yaw, FLinearColor(0.55f, 0.42f, 0.28f));
		Kit.Reserve(Bank + Direction * (Length - Back) * 0.5, FVector2D((Length + Back) * 0.5 + 0.5, 1.4), Yaw, 0.5);
	}

	/**
	 * Steps of a ghat down a river bank toward Direction, Width metres wide, into the water: an easy step each (18 cm
	 * up, 40 cm deep), every one solid down into the bank, so a wader climbs out as easily as they went in.
	 */
	FVector GhatSteps(FIronveilMapKit& Kit, const FVector2D& Top, const FVector2D& Direction, double Width)
	{
		constexpr float Riser = 18.f;
		constexpr double Tread = 0.4;
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Direction.X, Direction.Y));
		const float TopHeight = FMath::Max(Kit.Geography.HeightAt(Top), Kit.Geography.HeightAt(Top - Direction * 3.0) + 6.f);
		FVector Lowest = FVector(FGeo::ToWorld2D(Top), TopHeight);
		// Each tread down as many risers as the bank has fallen there, but never more than one below the last (a
		// flat tread where the bank is level, a step where it falls), so no tread lies buried in the bank.
		int32 Down = 0;
		for (int32 Step = 0; Step < 90; ++Step)
		{
			const FVector2D P = Top + Direction * (Step * Tread);
			const int32 Fallen = FMath::FloorToInt((TopHeight - FMath::Max(Kit.Geography.HeightAt(P), -80.f)) / Riser);
			Down = FMath::Clamp(Fallen, Down, Down + 1);
			const float StepTop = TopHeight - Down * Riser;
			if (StepTop < -60.f)
			{
				break;
			}
			const float Bottom = FMath::Min(Kit.Geography.HeightAt(P), StepTop) - 60.f;
			const FVector2D World = FGeo::ToWorld2D(P);
			const FMapFrame Frame(FVector(World.X, World.Y, StepTop), Yaw);
			Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, 0.f, (Bottom - StepTop) * 0.5f), FVector(Tread * 100.0 + 2.0, Width * 100.f, StepTop - Bottom), FQuat::Identity,
				EMapCollision::Block, EMapCull::Prop);
			Lowest = FVector(World, StepTop);
		}
		Kit.Route(FString::Printf(TEXT("Ghat (%.0f, %.0f): down the steps into the river"), Top.X, Top.Y), { Kit.Geography.GroundAt(Top - Direction * 3.0), Lowest });
		Kit.Reserve(Top + Direction * (Lowest - FVector(FGeo::ToWorld2D(Top), 0.f)).Size2D() * 0.005, FVector2D((Lowest - FVector(FGeo::ToWorld2D(Top), 0.f)).Size2D() * 0.005 + 1.0, Width * 0.5 + 0.5),
			FMath::RadiansToDegrees(FMath::Atan2(Direction.X, Direction.Y)), 0.5);
		return Lowest;
	}

	/** The last dry point walking from From along Direction (metres), where the water begins: a jetty's foot. */
	FVector2D WaterEdge(const FIronveilMapKit& Kit, const FVector2D& From, const FVector2D& Direction)
	{
		FVector2D P = From;
		for (int32 Step = 0; Step < 120 && !Kit.Geography.IsWater(P + Direction, 0.f); ++Step)
		{
			P += Direction;
		}
		return P;
	}

	/**
	 * A farmstead: the house at the back of its yard, a cattle shed or a barn to one side, haystacks, a tube well, a
	 * waist-high yard wall with its gap toward the track, and a grove round it all. Its front (local -Y) faces Yaw.
	 */
	void Farmstead(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, EHouseDesign Design, bool bBarn, EMapSurface WallLook, int32 Seed)
	{
		FRandomStream Random(Seed);
		const FVector2D Half = IronveilMapHouses::HalfSize(Design);
		IronveilMapHouses::Build(Kit, Design, LocalPoint(Center, Yaw, -15.0 + Half.X * 0.5, 16.0 - Half.Y), Yaw, ELootTier::Basic, Seed, /*bGarden*/ false);
		if (bBarn)
		{
			FBuildingSpec Barn;
			Barn.Center = LocalPoint(Center, Yaw, 13.0, 9.0);
			Barn.Yaw = Yaw + 90.f;
			Barn.Width = 1100.f;
			Barn.Depth = 800.f;
			Barn.FloorHeight = 460.f;
			Barn.Wall = Random.FRand() < 0.5f ? EMapSurface::WoodDark : EMapSurface::TinRust;
			Barn.Trim = EMapSurface::Wood;
			Barn.Roof = EMapSurface::TinGrey;
			Barn.RoofKind = FBuildingSpec::ERoof::Gable;
			Barn.Loot = ELootTier::Basic;
			Barn.LootTheme = ELootTheme::Residential;
			Barn.Seed = Seed + 1;
			Barn.MapColor = FLinearColor(0.6f, 0.45f, 0.32f);
			Barn.Plan = FBuildingSpec::EPlan::Open;
			Barn.Use = FBuildingSpec::EUse::Store;
			Building(Kit, Barn);
		}
		else
		{
			const float ShedFloor = OpenShed(Kit, LocalPoint(Center, Yaw, 13.0, 8.0), Yaw + 90.f, 900.f, 520.f, 260.f, EMapSurface::TinRust, EMapSurface::Bamboo, EShedUse::Cattle, Seed + 2);
			Kit.Loot(FVector(FGeo::ToWorld2D(LocalPoint(Center, Yaw, 13.0, 8.0)), ShedFloor), ELootTier::Basic, Random, ELootTheme::Residential);
		}
		Haystacks(Kit, LocalPoint(Center, Yaw, 6.0, -12.0), Random);
		TubeWell(Kit, Kit.Geography.GroundAt(LocalPoint(Center, Yaw, -2.0, -6.0)));
		YardWall(Kit, Center, Yaw, 22.0, 18.0, WallLook, Random, -15.0 + Half.X * 0.5);
		Grove(Kit, Center, 27.0, 7, Random);
	}

	/**
	 * The nearest spot to Wanted (searched outward to 30 m) that keeps Clearance metres off every road and clear of
	 * buildings: a parked vehicle never stands across a road or a track's mouth.
	 */
	FVector2D OffTheRoad(const FIronveilMapKit& Kit, const FVector2D& Wanted, double Clearance)
	{
		auto Fits = [&](const FVector2D& P) { return Kit.Geography.RoadDistance(P) >= Clearance && Kit.ClearOfStructures(P, 2.0) && !Kit.Geography.IsWater(P, 20.f); };
		if (Fits(Wanted))
		{
			return Wanted;
		}
		for (int32 Ring = 1; Ring <= 12; ++Ring)
		{
			for (int32 Step = 0; Step < 12; ++Step)
			{
				const double Angle = UE_TWO_PI * Step / 12.0;
				const FVector2D Try = Wanted + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * (Ring * 2.5);
				if (Fits(Try))
				{
					return Try;
				}
			}
		}
		return Wanted;
	}

	/** The fuel station, stalls and bus stop where the coast road meets Old Town's main street. */
	void BridgeMarket(FIronveilMapKit& Kit)
	{
		FRandomStream Random(8101);
		// The fuel station: a canopy on four columns over two pump islands, the kiosk behind, a tanker filling up.
		const FVector2D Canopy(826.0, 600.0);
		const FMapFrame Frame(Kit.Geography.GroundAt(Canopy), ToSouth);
		FuelCanopy(Kit, Frame);
		Kit.Box(EMapSurface::Concrete, Kit.Geography.GroundAt(Canopy, -6.f), FVector(1300.f, 1900.f, 20.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		Kit.Footprint(Canopy, FVector2D(7.5, 4.8), ToSouth, FLinearColor(0.82f, 0.4f, 0.36f));
		FBuildingSpec Kiosk;
		Kiosk.Center = FVector2D(826.0, 617.0);
		Kiosk.Yaw = ToSouth;
		Kiosk.Width = 1000.f;
		Kiosk.Depth = 650.f;
		Kiosk.Wall = EMapSurface::PlasterWhite;
		Kiosk.Trim = EMapSurface::CanvasRed;
		Kiosk.RoofKind = FBuildingSpec::ERoof::Flat;
		Kiosk.bShopFront = true;
		Kiosk.Loot = ELootTier::Basic;
		Kiosk.LootTheme = ELootTheme::Commercial;
		Kiosk.LootSpotsPerFloor = 2;
		Kiosk.Seed = 8102;
		Building(Kit, Kiosk);
		Vehicle(Kit, Kit.Geography.GroundAt(OffTheRoad(Kit, FVector2D(810.0, 597.0), 4.5)), 6.f, false, 8103);
		// A row of stalls facing the main street, each in its own cloth and tin.
		const EMapSurface Roofs[] = { EMapSurface::TinBlue, EMapSurface::TinRust, EMapSurface::TinGreen };
		for (int32 Stall = 0; Stall < 3; ++Stall)
		{
			const FVector2D P(857.0 + (Stall % 2) * 2.0, 600.0 + Stall * 9.5);
			const float Floor = OpenShed(Kit, P, ToEast, 480.f + Stall * 60.f, 360.f, 240.f, Roofs[Stall], Stall == 1 ? EMapSurface::WoodDark : EMapSurface::Bamboo, EShedUse::Stall, 8110 + Stall);
			const FMapFrame Stand(FVector(FGeo::ToWorld2D(P), Floor), ToEast);
			Kit.Loot(Stand.World(FVector(60.f, 40.f, 0.f)), ELootTier::Basic, Random, ELootTheme::Commercial);
		}
		// The bus stop on the highway, a bus waiting and rickshaws for hire.
		OpenShed(Kit, FVector2D(870.0, 587.0), ToSouth, 600.f, 220.f, 240.f, EMapSurface::TinGrey, EMapSurface::Metal, EShedUse::Shelter, 8119);
		Vehicle(Kit, Kit.Geography.GroundAt(OffTheRoad(Kit, FVector2D(808.0, 576.0), 6.5)), 92.f, true, 8104);
		Rickshaw(Kit, Kit.Geography.GroundAt(OffTheRoad(Kit, FVector2D(836.0, 589.0), 1.5)), 30.f, 8105);
		Rickshaw(Kit, Kit.Geography.GroundAt(OffTheRoad(Kit, FVector2D(838.0, 592.5), 1.5)), 210.f, 8106);
		Grove(Kit, FVector2D(830.0, 612.0), 30.0, 4, Random);
	}

	/** The rice mill: a tall shed, two silos, a drying yard with sacks, and its ghat on the lower river. */
	void RiceMill(FIronveilMapKit& Kit)
	{
		FRandomStream Random(8201);
		FBuildingSpec Mill;
		Mill.Center = FVector2D(536.0, 404.0);
		Mill.Yaw = ToSouth;
		Mill.Width = 2400.f;
		Mill.Depth = 1400.f;
		Mill.FloorHeight = 620.f;
		Mill.Wall = EMapSurface::TinGrey;
		Mill.Trim = EMapSurface::RustDark;
		Mill.Roof = EMapSurface::TinRust;
		Mill.RoofKind = FBuildingSpec::ERoof::Gable;
		Mill.Loot = ELootTier::Medium;
		Mill.LootTheme = ELootTheme::Industrial;
		Mill.LootSpotsPerFloor = 3;
		Mill.Seed = 8202;
		Mill.MapColor = FLinearColor(0.6f, 0.42f, 0.3f);
		Building(Kit, Mill);
		for (const FVector2D& At : { FVector2D(560.0, 414.0), FVector2D(567.0, 403.0) })
		{
			Silo(Kit, At);
		}
		// The drying yard and the sacks waiting for the boats.
		Kit.Box(EMapSurface::Concrete, Kit.Geography.GroundAt(FVector2D(546.0, 382.0), -4.f), FVector(1300.f, 2400.f, 16.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		for (int32 Stack = 0; Stack < 3; ++Stack)
		{
			const FVector2D P(560.0 + Stack * 4.0, 382.0 + (Stack % 2) * 5.0);
			const FMapFrame Frame(Kit.Geography.GroundAt(P), Random.FRandRange(-15.f, 15.f));
			const int32 Layers = Random.RandRange(2, 4);
			for (int32 Layer = 0; Layer < Layers; ++Layer)
			{
				Kit.Box(Frame, EMapSurface::Sandbag, FVector(0.f, 0.f, 20.f + Layer * 38.f), FVector(220.f - Layer * 30.f, 160.f, 38.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
		}
		Kit.Loot(Kit.Geography.GroundAt(FVector2D(552.0, 380.0)), ELootTier::Medium, Random, ELootTheme::Warehouse);
		GhatSteps(Kit, FVector2D(594.0, 381.0), FVector2D(1.0, 0.0), 6.0);
		const FVector2D Edge = WaterEdge(Kit, FVector2D(596.0, 390.0), FVector2D(1.0, 0.0));
		Jetty(Kit, Edge - FVector2D(1.0, 0.0), FVector2D(1.0, 0.0), 12.0);
		Boat(Kit, Edge + FVector2D(13.0, -4.0), 0.f, 6.f, -10.f);
		Boat(Kit, Edge + FVector2D(12.0, 6.0), 180.f, -8.f, -10.f);
		Grove(Kit, FVector2D(530.0, 395.0), 32.0, 5, Random);
	}

	/** The fishing hamlet on the east beach: huts, fish drying on bamboo racks, boats drawn up on the sand. */
	void FishingHamlet(FIronveilMapKit& Kit)
	{
		FRandomStream Random(8301);
		struct FHut { FVector2D Center; float Yaw; float Width; EMapSurface Wall; EMapSurface Roof; };
		const FHut Huts[] = {
			{ { 1392.0, 620.0 }, ToEast, 620.f, EMapSurface::TinRust, EMapSurface::TinBlue },
			{ { 1400.0, 604.0 }, ToEast, 540.f, EMapSurface::Bamboo, EMapSurface::TinRust },
			{ { 1388.0, 600.0 }, ToSouth, 700.f, EMapSurface::PlasterMint, EMapSurface::TinGrey },
		};
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Huts); ++Index)
		{
			FBuildingSpec Hut;
			Hut.Center = Huts[Index].Center;
			Hut.Yaw = Huts[Index].Yaw;
			Hut.Width = Huts[Index].Width;
			Hut.Depth = 450.f;
			Hut.FloorHeight = 280.f;
			Hut.Wall = Huts[Index].Wall;
			Hut.Trim = EMapSurface::WoodDark;
			Hut.Roof = Huts[Index].Roof;
			Hut.RoofKind = FBuildingSpec::ERoof::Shed;
			Hut.Loot = ELootTier::Basic;
			Hut.LootTheme = ELootTheme::Residential;
			Hut.Seed = 8310 + Index;
			Hut.MapColor = FLinearColor(0.55f, 0.48f, 0.4f);
			Building(Kit, Hut);
		}
		// Fish drying on bamboo racks, waist to head high.
		for (int32 Rack = 0; Rack < 2; ++Rack)
		{
			const FVector2D P(1415.0, 616.0 - Rack * 9.0);
			const FMapFrame Frame(Kit.Geography.GroundAt(P), ToNorth + Random.FRandRange(-8.f, 8.f));
			for (const float X : { -300.f, 0.f, 300.f })
			{
				Kit.Box(Frame, EMapSurface::Bamboo, FVector(X, 0.f, 80.f), FVector(10.f, 10.f, 160.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
			}
			for (const float Z : { 90.f, 150.f })
			{
				Kit.Box(Frame, EMapSurface::Bamboo, FVector(0.f, 0.f, Z), FVector(640.f, 120.f, 6.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
			}
		}
		Boat(Kit, FVector2D(1438.0, 612.0), 95.f, 12.f, -30.f);
		Boat(Kit, FVector2D(1442.0, 600.0), 80.f, -14.f, -30.f);
		Boat(Kit, FVector2D(1434.0, 590.0), 110.f, 9.f, -30.f);
		Kit.Loot(Kit.Geography.GroundAt(FVector2D(1420.0, 598.0)), ELootTier::Basic, Random, ELootTheme::Residential);
		Grove(Kit, FVector2D(1395.0, 612.0), 22.0, 4, Random);
	}

	/** The clinic on the road north of Old Town: two floors, a red cross on its front, an ambulance outside. */
	void Clinic(FIronveilMapKit& Kit)
	{
		FBuildingSpec Spec;
		Spec.Center = FVector2D(935.0, 965.0);
		Spec.Yaw = ToWest;
		Spec.Width = 1600.f;
		Spec.Depth = 1000.f;
		Spec.Floors = 2;
		Spec.Wall = EMapSurface::PlasterWhite;
		Spec.Trim = EMapSurface::PaintBlue;
		Spec.RoofKind = FBuildingSpec::ERoof::Flat;
		Spec.bRoofAccess = true;
		Spec.bRoofTanks = true;
		Spec.Loot = ELootTier::Good;
		Spec.LootTheme = ELootTheme::Medical;
		Spec.LootSpotsPerFloor = 2;
		Spec.Seed = 8401;
		Building(Kit, Spec);
		// The red cross on the front wall, over the door.
		const FMapFrame Front(Kit.Geography.GroundAt(Spec.Center), Spec.Yaw);
		Kit.Box(Front, EMapSurface::CanvasRed, FVector(0.f, -Spec.Depth * 0.5f - 6.f, 560.f), FVector(160.f, 6.f, 50.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Kit.Box(Front, EMapSurface::CanvasRed, FVector(0.f, -Spec.Depth * 0.5f - 6.f, 560.f), FVector(50.f, 6.f, 160.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Vehicle(Kit, Kit.Geography.GroundAt(FVector2D(935.0, 981.0)), 90.f, false, 8402);
		FRandomStream Random(8403);
		Grove(Kit, Spec.Center, 20.0, 4, Random);
	}

	/** The police post on the road east out of Old Town: one floor, a sandbagged front, a jeep. */
	void PolicePost(FIronveilMapKit& Kit)
	{
		FBuildingSpec Spec;
		Spec.Center = FVector2D(1072.0, 793.0);
		Spec.Yaw = ToSouth;
		Spec.Width = 1300.f;
		Spec.Depth = 850.f;
		Spec.Wall = EMapSurface::PlasterCream;
		Spec.Trim = EMapSurface::PaintBlue;
		Spec.RoofKind = FBuildingSpec::ERoof::Flat;
		Spec.bRoofAccess = true;
		Spec.Loot = ELootTier::Medium;
		Spec.LootTheme = ELootTheme::Military;
		Spec.LootSpotsPerFloor = 2;
		Spec.Seed = 8501;
		Spec.DoorAt = 0.5f;
		// An apron as wide as the post's front, its drive from the fort road ending on its middle.
		Spec.Frontage = FBuildingSpec::EFrontage::Court;
		Spec.FrontageWidth = 1300.f;
		Spec.FrontageDepth = 800.f;
		Spec.FrontageLook = EMapSurface::Concrete;
		Building(Kit, Spec);
		const FMapFrame Front(Kit.Geography.GroundAt(Spec.Center), Spec.Yaw);
		// Sandbags either side of the way in, clear of the door and the way out of it, and the flag at the corner.
		for (const float Side : { -1.f, 1.f })
		{
			SandbagWall(Kit, Front, FVector(Side * 125.f, -Spec.Depth * 0.5f - 160.f, 0.f), FVector(Side * 475.f, -Spec.Depth * 0.5f - 160.f, 0.f));
		}
		FlagPole(Kit, Front.Child(FVector(Spec.Width * 0.5f + 150.f, -Spec.Depth * 0.5f, 0.f), 0.f), 900.f, EMapSurface::PaintGreen);
		Vehicle(Kit, Kit.Geography.GroundAt(FVector2D(1058.0, 798.0)), 4.f, false, 8502);
	}

	/** The Jamuna ghat: a tea stall at the top of the bank, a jetty and boats where the footbridge crosses. */
	void JamunaGhat(FIronveilMapKit& Kit)
	{
		FRandomStream Random(8601);
		const float Floor = OpenShed(Kit, FVector2D(596.0, 1410.0), ToEast, 500.f, 360.f, 240.f, EMapSurface::TinBlue, EMapSurface::Bamboo, EShedUse::Stall, 8602);
		const FMapFrame Stall(FVector(FGeo::ToWorld2D(FVector2D(596.0, 1410.0)), Floor), ToEast);
		Kit.Loot(Stall.World(FVector(60.f, 40.f, 0.f)), ELootTier::Basic, Random, ELootTheme::Commercial);
		GhatSteps(Kit, FVector2D(602.0, 1420.0), FVector2D(1.0, 0.0), 4.0);
		const FVector2D Edge = WaterEdge(Kit, FVector2D(604.0, 1412.0), FVector2D(1.0, 0.0));
		Jetty(Kit, Edge - FVector2D(1.0, 0.0), FVector2D(1.0, 0.0), 10.0);
		Boat(Kit, Edge + FVector2D(11.0, -6.0), 2.f, 7.f, -10.f);
		Boat(Kit, Edge + FVector2D(9.0, 13.0), 176.f, -6.f, -10.f);
	}

	/**
	 * The launch ghat where Old Town's cross street comes down to the river: the landing the road ends on, steps down
	 * the bank, a pontoon out to the river launch moored alongside, the ticket office, a tea stall and rickshaws.
	 */
	void LaunchGhat(FIronveilMapKit& Kit)
	{
		FRandomStream Random(8801);
		const FVector2D Landing(700.5, 759.0);
		Kit.Box(EMapSurface::Concrete, Kit.Geography.GroundAt(Landing, -14.f), FVector(2400.f, 2300.f, 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		Kit.Footprint(Landing, FVector2D(11.5, 12.0), ToNorth, FLinearColor(0.7f, 0.7f, 0.68f));
		GhatSteps(Kit, FVector2D(688.5, 759.0), FVector2D(-1.0, 0.0), 10.0);
		const FVector2D Edge = WaterEdge(Kit, FVector2D(683.0, 751.0), FVector2D(-1.0, 0.0));
		Jetty(Kit, Edge + FVector2D(1.0, 0.0), FVector2D(-1.0, 0.0), 12.0);
		// The launch: a steel river ferry, two cabins and a funnel on a blue hull, moored off the jetty's end.
		{
			const FVector2D Launch(Edge.X - 21.5, 750.0);
			const FVector2D World = FGeo::ToWorld2D(Launch);
			Kit.Mesh(EMapMesh::Hull, FTransform(FRotator(0.f, 0.f, 2.f), FVector(World.X, World.Y, -150.f), FVector(0.2f, 0.19f, 0.2f)), EMapCollision::Block, EMapCull::Building,
				Kit.Art.Surface(EMapSurface::PaintBlue));
			const FMapFrame Deck(FTransform(FRotator(0.f, 0.f, 2.f), FVector(World.X, World.Y, 170.f)));
			Kit.Box(Deck, EMapSurface::PaintWhite, FVector(-150.f, 0.f, 120.f), FVector(1300.f, 300.f, 240.f));
			Kit.Box(Deck, EMapSurface::Window, FVector(-150.f, 0.f, 150.f), FVector(1310.f, 306.f, 70.f), FQuat::Identity, EMapCollision::None, EMapCull::Building);
			Kit.Box(Deck, EMapSurface::CanvasRed, FVector(-150.f, 0.f, 248.f), FVector(1340.f, 330.f, 16.f));
			Kit.Box(Deck, EMapSurface::PaintWhite, FVector(-450.f, 0.f, 340.f), FVector(700.f, 260.f, 180.f));
			Kit.Box(Deck, EMapSurface::Window, FVector(-120.f, 0.f, 360.f), FVector(20.f, 240.f, 70.f), FQuat::Identity, EMapCollision::None, EMapCull::Building);
			Kit.Cylinder(EMapSurface::PaintBlack, Deck.World(FVector(-700.f, 0.f, 520.f)), 80.f, 220.f);
			Kit.Marks.AddRect(Launch, FVector2D(2.0, 12.0), 0.f, FLinearColor(0.35f, 0.45f, 0.6f));
			Kit.Reserve(Launch, FVector2D(12.2, 2.0), 0.f, 0.5);
			// Moored off the jetty's end and not boarded: its cargo has been landed at the jetty's end.
			const float JettyDeck = FMath::Max(Kit.Geography.HeightAt(Edge + FVector2D(1.0, 0.0)), 60.f) + 20.f;
			Kit.Loot(FVector(FGeo::ToWorld2D(Edge - FVector2D(10.0, 0.0)), JettyDeck), ELootTier::Medium, Random, ELootTheme::Commercial);
		}
		FBuildingSpec Office;
		Office.Center = FVector2D(705.0, 767.0);
		Office.Yaw = ToSouth;
		Office.Width = 600.f;
		Office.Depth = 400.f;
		Office.FloorHeight = 320.f;
		Office.Wall = EMapSurface::PlasterBlue;
		Office.Trim = EMapSurface::PlasterWhite;
		Office.RoofKind = FBuildingSpec::ERoof::Flat;
		Office.Loot = ELootTier::Basic;
		Office.LootTheme = ELootTheme::Commercial;
		Office.Seed = 8802;
		Building(Kit, Office);
		const float Floor = OpenShed(Kit, FVector2D(699.0, 750.0), ToNorth, 500.f, 360.f, 240.f, EMapSurface::TinRust, EMapSurface::Bamboo, EShedUse::Stall, 8805);
		const FMapFrame Stall(FVector(FGeo::ToWorld2D(FVector2D(699.0, 750.0)), Floor), ToNorth);
		Kit.Loot(Stall.World(FVector(60.f, 40.f, 0.f)), ELootTier::Basic, Random, ELootTheme::Commercial);
		Rickshaw(Kit, Kit.Geography.GroundAt(FVector2D(708.0, 751.5)), 5.f, 8803);
		Rickshaw(Kit, Kit.Geography.GroundAt(FVector2D(711.0, 750.5)), 172.f, 8804);
		Tree(Kit, EMapMesh::TreeRain, FVector2D(718.0, 774.0), 1.f, Random);
	}

	/**
	 * The ship-breaking yard's loading apron, where its road ends and the track from the footbridge comes in: the yard
	 * office, a gantry over the loading bay, a truck taking on plate, cut plate waiting.
	 */
	void ShipyardApron(FIronveilMapKit& Kit)
	{
		FRandomStream Random(8901);
		const FVector2D Apron(893.0, 400.0);
		Kit.Box(EMapSurface::ConcreteDark, Kit.Geography.GroundAt(Apron, -14.f), FVector(2800.f, 4400.f, 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		Kit.Footprint(Apron, FVector2D(22.0, 14.0), ToNorth, FLinearColor(0.5f, 0.42f, 0.36f));
		FBuildingSpec Office;
		Office.Center = FVector2D(908.0, 392.0);
		Office.Yaw = ToWest;
		Office.Width = 900.f;
		Office.Depth = 600.f;
		Office.Wall = EMapSurface::TinGrey;
		Office.Trim = EMapSurface::RustDark;
		Office.Roof = EMapSurface::TinRust;
		Office.RoofKind = FBuildingSpec::ERoof::Shed;
		Office.Loot = ELootTier::Good;
		Office.LootTheme = ELootTheme::Industrial;
		Office.LootSpotsPerFloor = 2;
		Office.Seed = 8902;
		Office.MapColor = FLinearColor(0.6f, 0.42f, 0.3f);
		Building(Kit, Office);
		// The gantry: four legs and two beams over the bay, a hoist on its rail.
		const FVector Base = Kit.Geography.GroundAt(FVector2D(888.0, 398.0));
		const FMapFrame Gantry(Base, ToNorth);
		for (const FVector2D& Leg : { FVector2D(-1000, -800), FVector2D(1000, -800), FVector2D(-1000, 800), FVector2D(1000, 800) })
		{
			Kit.Box(Gantry, EMapSurface::CraneYellow, FVector(Leg.X, Leg.Y, 500.f), FVector(60.f, 60.f, 1000.f));
		}
		for (const float Y : { -800.f, 800.f })
		{
			Kit.Box(Gantry, EMapSurface::CraneYellow, FVector(0.f, Y, 1030.f), FVector(2120.f, 80.f, 80.f));
		}
		Kit.Box(Gantry, EMapSurface::CraneYellow, FVector(300.f, 0.f, 1000.f), FVector(160.f, 1700.f, 70.f));
		Kit.Box(Gantry, EMapSurface::Metal, FVector(300.f, 0.f, 700.f), FVector(10.f, 10.f, 560.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		Vehicle(Kit, Gantry.World(FVector(-100.f, 0.f, 0.f)), 0.f, false, 8903);
		for (int32 Pile = 0; Pile < 2; ++Pile)
		{
			const FVector2D P(873.0, 393.0 + Pile * 14.0);
			for (int32 Plate = 0; Plate < 5; ++Plate)
			{
				Kit.Box(EMapSurface::RustDark, Kit.Geography.GroundAt(P, 20.f + Plate * 22.f), FVector(Random.FRandRange(300.f, 500.f), Random.FRandRange(220.f, 320.f), 20.f),
					FQuat(FVector::UpVector, Random.FRandRange(-0.3f, 0.3f)), EMapCollision::Block, EMapCull::Prop);
			}
		}
		Kit.Loot(Kit.Geography.GroundAt(FVector2D(884.0, 410.0)), ELootTier::Good, Random, ELootTheme::Industrial);
	}

}

void IronveilMapCompounds::BuildPaddyPaths(FIronveilMapKit& Kit)
{
	// Raised earth paths every 30 m each way, on which the farmers walk the fields.
	for (const FBox2D& Field : FIronveilMapGeography::GetPaddyFields())
	{
		for (double X = Field.Min.X; X <= Field.Max.X + 0.1; X += 30.0)
		{
			for (double Y = Field.Min.Y; Y < Field.Max.Y; Y += 10.0)
			{
				const FVector2D P(X, Y + 5.0);
				if (!Kit.Geography.IsWater(P, 10.f) && Kit.Geography.RoadDistance(P) > 1.0)
				{
					Kit.Box(EMapSurface::Earth, Kit.Geography.GroundAt(P, 10.f), FVector(1000.f, 60.f, 40.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
				}
			}
		}
		for (double Y = Field.Min.Y; Y <= Field.Max.Y + 0.1; Y += 30.0)
		{
			for (double X = Field.Min.X; X < Field.Max.X; X += 10.0)
			{
				const FVector2D P(X + 5.0, Y);
				if (!Kit.Geography.IsWater(P, 10.f) && Kit.Geography.RoadDistance(P) > 1.0)
				{
					Kit.Box(EMapSurface::Earth, Kit.Geography.GroundAt(P, 10.f), FVector(60.f, 1000.f, 40.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
				}
			}
		}
		// The field itself stays open: no trees and no scattered cover on the young rice.
		Kit.Reserve(Field.GetCenter(), Field.GetExtent(), 90.f, 0.0);
	}
}

void IronveilMapCompounds::Build(FIronveilMapKit& Kit)
{
	using namespace IronveilMapCompoundsDetail;
	// Each is built in its own design's map metres and moved to where it stands on the island (map = design + shift).
	using FShift = FGeo::FScopedShift;
	{
		const FShift Shift(FVector2D(-385.0, 290.0));
		BridgeMarket(Kit);
	}
	// Five farmsteads, each a different house and wall, the yard's way in facing the track to it.
	Farmstead(Kit, FVector2D(630.0, 1295.0), ToSouth, EHouseDesign::Farmhouse, false, EMapSurface::BrickOld, 8701);
	Farmstead(Kit, FVector2D(545.0, 970.0), ToWest, EHouseDesign::Cottage, true, EMapSurface::Bamboo, 8702);
	Farmstead(Kit, FVector2D(455.0, 668.0), ToSouth, EHouseDesign::Bungalow, false, EMapSurface::BrickRed, 8703);
	Farmstead(Kit, FVector2D(1100.0, 1010.0), ToWest, EHouseDesign::BarnHouse, true, EMapSurface::Stone, 8704);
	Farmstead(Kit, FVector2D(880.0, 500.0), ToNorth, EHouseDesign::FamilyHouse, false, EMapSurface::PlasterCream, 8705);
	{
		// On the west island's bank, its ghat down into the river.
		const FShift Shift(FVector2D(-306.5, 131.0));
		RiceMill(Kit);
	}
	{
		// The island's ghat on the river's west bank, below the lighthouse track.
		const FShift Shift(FVector2D(-325.0, -450.0));
		JamunaGhat(Kit);
	}
	{
		// On the north-east shore below the tea hills.
		const FShift Shift(FVector2D(-202.0, 575.0));
		FishingHamlet(Kit);
	}
	Clinic(Kit);
	{
		const FShift Shift(FVector2D(68.0, -43.0));
		PolicePost(Kit);
	}
	{
		// On the mainland's high bank below the market, across from the island.
		const FShift Shift(FVector2D(-312.5, 0.0));
		LaunchGhat(Kit);
	}
	{
		// Behind the ship-breaking yard's hulls, between its two winch sheds.
		const FShift Shift(FVector2D(-93.0, -28.0));
		ShipyardApron(Kit);
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Compounds: the market, five farmsteads, the rice mill, the island ghat, the fishing hamlet, the clinic, the police post, the launch ghat and the ship-breaking yard's apron."));
}

void IronveilMapCompounds::AddShowcaseItems(FIronveilShowcaseList& Out)
{
	using namespace IronveilMapCompoundsDetail;
	using IronveilMapShowcase::FaceWalk;
	Out.Add({ TEXT("Props"), TEXT("Haystacks round a pole"), FVector2D(8.0, 8.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(6301);
		Haystacks(Kit, Center, Random);
	} });
	Out.Add({ TEXT("Stairs, railings, walls and fences"), TEXT("Farm yard wall"), FVector2D(24.0, 18.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(6302);
		YardWall(Kit, Center, FaceWalk, 11.0, 8.0, EMapSurface::BrickOld, Random);
	} });
	Out.Add({ TEXT("Sheds and huts"), TEXT("Fuel station canopy and pumps"), FVector2D(16.0, 11.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Kit.Box(EMapSurface::Concrete, Kit.Geography.GroundAt(Center, -6.f), FVector(1300.f, 1900.f, 20.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		FuelCanopy(Kit, FMapFrame(Kit.Geography.GroundAt(Center), FaceWalk));
	} });
	Out.Add({ TEXT("Towers and masts"), TEXT("Grain silo"), FVector2D(6.0, 6.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { Silo(Kit, Center); } });
	Out.Add({ TEXT("Vehicles, boats and aircraft"), TEXT("Country boat"), FVector2D(14.0, 4.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { Boat(Kit, Center, 0.f, 0.f, 10.f); } });
	Out.Add({ TEXT("Bridges and waterside"), TEXT("River jetty"), FVector2D(4.0, 14.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Jetty(Kit, Center + FVector2D(0.0, 6.0), FVector2D(0.0, -1.0), 12.0);
	} });
}
