#include "IronveilMapCompounds.h"
#include "IronveilMapShowcase.h"

#include "IronveilEditorAssets.h"
#include "IronveilMapBarriers.h"
#include "IronveilMapFoliage.h"
#include "IronveilMapGeography.h"
#include "IronveilMapHouses.h"
#include "IronveilMapKit.h"
#include "IronveilMapLayout.h"
#include "IronveilMapProps.h"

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
		if (!Kit.Mesh(Kind, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(P, -15.f), FVector(Scale)),
			bSolid ? EMapCollision::Block : EMapCollision::None, bSolid ? EMapCull::Tree : EMapCull::Small, nullptr, bSolid))
		{
			return;
		}
		Kit.Marks.AddDot(P, Kind == EMapMesh::Palm || Kind == EMapMesh::Palm2 ? 3.f : 4.f, TreeDot);
		Kit.Reserve(P, FVector2D(1.0), 0.f, 0.5);
	}

	/** A homestead's grove round it: coconut palms, a pine and a shade tree or two, never a ring of one kind. */
	void Grove(FIronveilMapKit& Kit, const FVector2D& Center, double Radius, int32 Count, FRandomStream& Random)
	{
		const EMapMesh Kinds[] = { EMapMesh::Palm, EMapMesh::Pine, EMapMesh::TreeRain2, EMapMesh::Palm2, EMapMesh::TreeRain };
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

	/** A haystack round its pole, the shape they are built in across the delta (the map has one: Haystack). */
	void Haystacks(FIronveilMapKit& Kit, const FVector2D& Center, FRandomStream& Random)
	{
		const float Size = Random.FRandRange(240.f, 320.f);
		// Never on the track into the yard or beside it.
		if (Kit.Geography.RoadDistance(Center) < Size / 200.0 + 1.0 || !Haystack(Kit, Kit.Geography.GroundAt(Center, -10.f), Size))
		{
			return;
		}
		Kit.Marks.AddDot(Center, Size / 200.f, FLinearColor(0.7f, 0.62f, 0.4f));
		Kit.Reserve(Center, FVector2D(2.0, 2.0), 0.f, 0.5);
	}

	/**
	 * A farmstead's yard fence of grey boards (local half sizes in metres), chest high so it can be vaulted and shot
	 * over: the way in on the front (local -Y), a gap in one side and one at the back where the farm folk cut through,
	 * and the odd stretch fallen, so it can be walked into from more than one side.
	 */
	void FencedYard(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, double HalfX, double HalfY, FRandomStream& Random, double BackGapX = 0.0)
	{
		using IronveilMapBarriers::ERun;
		const FVector2D A = LocalPoint(Center, Yaw, -HalfX, -HalfY);
		const FVector2D B = LocalPoint(Center, Yaw, HalfX, -HalfY);
		const FVector2D C = LocalPoint(Center, Yaw, HalfX, HalfY);
		const FVector2D D = LocalPoint(Center, Yaw, -HalfX, HalfY);
		const int32 Seed = Random.RandHelper(1 << 20);
		constexpr float Fallen = 0.05f;
		IronveilMapBarriers::Run(Kit, ERun::BoardFence, A, B, { { HalfX, 6.0 } }, Seed, false, Fallen);
		IronveilMapBarriers::Run(Kit, ERun::BoardFence, B, C, { { 2.0 * HalfY * Random.FRandRange(0.35f, 0.65f), 4.0 } }, Seed + 1, false, Fallen);
		// Behind the house (BackGapX metres along local X), wide enough for its back door wherever along the back it is,
		// so the door never opens on to the fence (12 m clear).
		IronveilMapBarriers::Run(Kit, ERun::BoardFence, C, D, { { HalfX - BackGapX, 12.0 } }, Seed + 2, false, Fallen);
		IronveilMapBarriers::Run(Kit, ERun::BoardFence, D, A, {}, Seed + 3, false, Fallen);
	}

	/** Whether a greenhouse tunnel fits at Center turned by Yaw: free of everything built, off the roads, dry and near level. */
	bool GreenhouseFits(const FIronveilMapKit& Kit, const FVector2D& Center, float Yaw)
	{
		const double HalfX = IronveilMapBarriers::GreenhouseLength / 200.0 + 1.5;
		const double HalfY = IronveilMapBarriers::GreenhouseRadius / 100.0 + 1.5;
		float Lowest = TNumericLimits<float>::Max();
		float Highest = TNumericLimits<float>::Lowest();
		for (const double X : { -HalfX, 0.0, HalfX })
		{
			for (const double Y : { -HalfY, 0.0, HalfY })
			{
				const FVector2D P = LocalPoint(Center, Yaw, X, Y);
				if (!Kit.IsFree(P, 1.0) || Kit.Geography.RoadDistance(P) < 3.0 || Kit.Geography.IsWater(P, 40.f))
				{
					return false;
				}
				const float Height = Kit.Geography.HeightAt(P);
				Lowest = FMath::Min(Lowest, Height);
				Highest = FMath::Max(Highest, Height);
			}
		}
		return Highest - Lowest < 120.f;
	}

	/**
	 * Greenhouse tunnels outside a farm's fence, side by side 8 m apart with a walk between them, their ends to the farm:
	 * a row of up to four behind it, or else two in front to one side, clear of the way in at the front's middle; one
	 * alone where no row fits.
	 */
	void GreenhouseRow(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, int32 Seed)
	{
		const TArray<TArray<FVector2D>> Rows = {
			{ FVector2D(-12.0, 32.0), FVector2D(-4.0, 32.0), FVector2D(4.0, 32.0), FVector2D(12.0, 32.0) },
			{ FVector2D(-20.0, -32.0), FVector2D(-12.0, -32.0) },
			{ FVector2D(12.0, -32.0), FVector2D(20.0, -32.0) },
		};
		const float TunnelYaw = Yaw + 90.f;
		TArray<FVector2D> Single;
		for (const TArray<FVector2D>& Row : Rows)
		{
			// Every tunnel is checked before any is built: a built one keeps the ground beside it clear.
			TArray<FVector2D> Spots;
			for (const FVector2D& Local : Row)
			{
				const FVector2D Spot = LocalPoint(Center, Yaw, Local.X, Local.Y);
				if (!GreenhouseFits(Kit, Spot, TunnelYaw))
				{
					break;
				}
				Spots.Add(Spot);
			}
			if (Spots.Num() >= 2)
			{
				for (int32 Index = 0; Index < Spots.Num(); ++Index)
				{
					IronveilMapBarriers::Greenhouse(Kit, Spots[Index], TunnelYaw, Seed + Index);
				}
				return;
			}
			if (Single.IsEmpty() && Spots.Num() == 1)
			{
				Single = Spots;
			}
		}
		if (!Single.IsEmpty())
		{
			IronveilMapBarriers::Greenhouse(Kit, Single[0], TunnelYaw, Seed);
		}
	}

	/**
	 * The wooden country boat under its bamboo hood, moored or drawn up and heeled Heel degrees: afloat at its draught on
	 * the water, or resting on the bank where there is none.
	 */
	void Boat(FIronveilMapKit& Kit, const FVector2D& P, float Yaw, float Heel)
	{
		const FVector2D World = FGeo::ToWorld2D(P);
		SmallBoat(Kit, EMapMesh::CountryBoat, FVector(World.X, World.Y, SmallBoatKeel(EMapMesh::CountryBoat, Kit.Geography.HeightAt(P))), Yaw, Heel);
		Kit.Marks.AddRect(P, FVector2D(4.5, 0.95), 90.f - Yaw, FLinearColor(0.45f, 0.34f, 0.24f));
		Kit.Reserve(P, FVector2D(4.7, 1.15), Yaw, 0.5);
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
	void Farmstead(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, EHouseDesign Design, bool bBarn, int32 Seed)
	{
		FRandomStream Random(Seed);
		const FVector2D Half = IronveilMapHouses::HalfSize(Design);
		IronveilMapHouses::Build(Kit, Design, LocalPoint(Center, Yaw, -15.0 + Half.X * 0.5, 16.0 - Half.Y), Yaw, ELootTier::Basic, Seed, /*bGarden*/ false);
		if (bBarn)
		{
			// The farm's store: an arched corrugated hut, a door to the yard and one to the field behind.
			IronveilMapBarriers::ArchHut(Kit, LocalPoint(Center, Yaw, 13.0, 9.0), Yaw + 90.f, Seed + 1);
		}
		else
		{
			const float ShedFloor = OpenShed(Kit, LocalPoint(Center, Yaw, 13.0, 8.0), Yaw + 90.f, 900.f, 520.f, 260.f, EMapSurface::TinRust, EMapSurface::Bamboo, EShedUse::Cattle, Seed + 2);
			Kit.Loot(FVector(FGeo::ToWorld2D(LocalPoint(Center, Yaw, 13.0, 8.0)), ShedFloor), ELootTier::Basic, Random, ELootTheme::Residential);
		}
		Haystacks(Kit, LocalPoint(Center, Yaw, 6.0, -12.0), Random);
		TubeWell(Kit, Kit.Geography.GroundAt(LocalPoint(Center, Yaw, -2.0, -6.0)));
		FencedYard(Kit, Center, Yaw, 22.0, 18.0, Random, -15.0 + Half.X * 0.5);
		GreenhouseRow(Kit, Center, Yaw, Seed + 5);
		Grove(Kit, Center, 27.0, 4, Random);
	}

	/** The fuel station, a stall and the bus stop where the coast road meets Old Town's main street. */
	void BridgeMarket(FIronveilMapKit& Kit)
	{
		FRandomStream Random(8101);
		// The fuel station: a canopy on four columns over two pump islands, the kiosk behind.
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
		// A tea stall facing the main street (the map's one).
		{
			const FVector2D P(857.0, 609.5);
			const float Floor = OpenShed(Kit, P, ToEast, 540.f, 360.f, 240.f, EMapSurface::TinBlue, EMapSurface::Bamboo, EShedUse::Stall, 8111);
			const FMapFrame Stand(FVector(FGeo::ToWorld2D(P), Floor), ToEast);
			Kit.Loot(Stand.World(FVector(60.f, 40.f, 0.f)), ELootTier::Basic, Random, ELootTheme::Commercial);
		}
		// The bus stop's shelter on the highway.
		OpenShed(Kit, FVector2D(870.0, 587.0), ToSouth, 600.f, 220.f, 240.f, EMapSurface::TinGrey, EMapSurface::Metal, EShedUse::Shelter, 8119);
		Grove(Kit, FVector2D(830.0, 612.0), 30.0, 3, Random);
	}

	/** The rice mill: a tall shed, a drying yard with its sacks, and its ghat on the lower river. */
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
		// The drying yard and the sacks waiting for the boat.
		Kit.Box(EMapSurface::Concrete, Kit.Geography.GroundAt(FVector2D(546.0, 382.0), -4.f), FVector(1300.f, 2400.f, 16.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		for (int32 Stack = 0; Stack < 1; ++Stack)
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
		// The map's one country boat, moored by the jetty.
		Boat(Kit, Edge + FVector2D(13.0, -4.0), 0.f, 3.f);
		Grove(Kit, FVector2D(530.0, 395.0), 32.0, 3, Random);
	}

	/** The fishing hamlet on the beach north of the village: a hut and fish drying on a bamboo rack. */
	void FishingHamlet(FIronveilMapKit& Kit)
	{
		FRandomStream Random(8301);
		struct FHut { FVector2D Center; float Yaw; float Width; EMapSurface Wall; EMapSurface Roof; };
		const FHut Huts[] = {
			{ { 1392.0, 612.0 }, ToEast, 700.f, EMapSurface::TinRust, EMapSurface::TinBlue },
		};
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Huts); ++Index)
		{
			FBuildingSpec Hut;
			Hut.Center = Huts[Index].Center;
			Hut.Yaw = Huts[Index].Yaw;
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
			Hut.Seed = 8310 + Index;
			Hut.MapColor = FLinearColor(0.55f, 0.48f, 0.4f);
			Building(Kit, Hut);
		}
		// Fish drying on a bamboo rack, waist to head high.
		for (int32 Rack = 0; Rack < 1; ++Rack)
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
		Kit.Loot(Kit.Geography.GroundAt(FVector2D(1420.0, 598.0)), ELootTier::Basic, Random, ELootTheme::Residential);
		Grove(Kit, FVector2D(1395.0, 612.0), 22.0, 3, Random);
	}

	/** The clinic on the road north of Old Town: two floors, a red cross on its front. */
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
		FRandomStream Random(8403);
		Grove(Kit, Spec.Center, 20.0, 3, Random);
	}

	/** The police post on the road east out of Old Town: one floor, sandbags beside its door. */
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
		// A sandbag wall beside the way in, clear of the door and the way out of it.
		SandbagWall(Kit, Front, FVector(-125.f, -Spec.Depth * 0.5f - 160.f, 0.f), FVector(-475.f, -Spec.Depth * 0.5f - 160.f, 0.f));
	}

	/** The Jamuna ghat: steps down the bank and a jetty where the footbridge crosses. */
	void JamunaGhat(FIronveilMapKit& Kit)
	{
		FRandomStream Random(8601);
		Kit.Loot(Kit.Geography.GroundAt(FVector2D(596.0, 1410.0)), ELootTier::Basic, Random, ELootTheme::Commercial);
		GhatSteps(Kit, FVector2D(602.0, 1420.0), FVector2D(1.0, 0.0), 4.0);
		const FVector2D Edge = WaterEdge(Kit, FVector2D(604.0, 1412.0), FVector2D(1.0, 0.0));
		Jetty(Kit, Edge - FVector2D(1.0, 0.0), FVector2D(1.0, 0.0), 10.0);
	}

	/**
	 * The launch ghat where Old Town's cross street comes down to the river: the landing the road ends on, steps down
	 * the bank, a pontoon out to the river launch moored alongside and the ticket office.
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
		Office.Width = 650.f;
		Office.Depth = 560.f;
		Office.FloorHeight = 320.f;
		Office.Wall = EMapSurface::PlasterBlue;
		Office.Trim = EMapSurface::PlasterWhite;
		Office.RoofKind = FBuildingSpec::ERoof::Flat;
		Office.Loot = ELootTier::Basic;
		Office.LootTheme = ELootTheme::Commercial;
		Office.Seed = 8802;
		Building(Kit, Office);
		Kit.Loot(Kit.Geography.GroundAt(FVector2D(699.0, 750.0)), ELootTier::Basic, Random, ELootTheme::Commercial);
		Tree(Kit, EMapMesh::TreeRain, FVector2D(718.0, 774.0), 1.f, Random);
	}

	/**
	 * The ship-breaking yard's loading apron: cut plate waiting to be loaded.
	 */
	void ShipyardApron(FIronveilMapKit& Kit)
	{
		FRandomStream Random(8901);
		const FVector2D Apron(893.0, 400.0);
		Kit.Box(EMapSurface::ConcreteDark, Kit.Geography.GroundAt(Apron, -14.f), FVector(2800.f, 4400.f, 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		Kit.Footprint(Apron, FVector2D(22.0, 14.0), ToNorth, FLinearColor(0.5f, 0.42f, 0.36f));
		{
			const FVector2D P(885.0, 398.0);
			for (int32 Plate = 0; Plate < 5; ++Plate)
			{
				Kit.Box(EMapSurface::RustDark, Kit.Geography.GroundAt(P, 20.f + Plate * 22.f), FVector(Random.FRandRange(300.f, 500.f), Random.FRandRange(220.f, 320.f), 20.f),
					FQuat(FVector::UpVector, Random.FRandRange(-0.3f, 0.3f)), EMapCollision::Block, EMapCull::Prop);
			}
		}
		Kit.Loot(Kit.Geography.GroundAt(FVector2D(884.0, 410.0)), ELootTier::Good, Random, ELootTheme::Industrial);
	}

	/**
	 * A house left half-built while the money comes in: the ground floor's red brick walls up to a concrete roof slab on
	 * a frame of columns, bare doorways and window holes under concrete lintels, rebar standing out of the columns' tops
	 * for the next floor, the upper walls' first courses laid along the back and the front half of one side (cover on the
	 * roof, stepped where the work stopped), and a concrete stair with no rail up that side to the roof. Cement bags,
	 * stacked bricks and planks inside and on the roof. Its front (local -Y) faces Yaw.
	 */
	void UnfinishedHouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, FRandomStream& Random)
	{
		if (!Kit.Allow(TEXT("Unfinished house")))
		{
			return;
		}
		constexpr float W = 900.f;
		constexpr float D = 800.f;
		constexpr float FH = 300.f;
		constexpr float SlabTop = FH + 20.f;
		constexpr float HalfW = W * 0.5f;
		constexpr float HalfD = D * 0.5f;
		const FString Name = FString::Printf(TEXT("Unfinished house (%.0f, %.0f)"), Center.X, Center.Y);
		float Lowest = 0.f;
		const float Floor = GroundUnder(Kit, Center, Yaw, W, D, Lowest) + 20.f;
		const FMapFrame Frame(FVector(FGeo::ToWorld2D(Center), Floor), Yaw);
		auto GroundZ = [&](float X, float Y) { return Kit.Geography.HeightAt(FGeo::FromWorld2D(FVector2D(Frame.World(FVector(X, Y, 0.f))))) - Floor; };
		// The plinth and floor: a concrete slab down into the ground at its lowest corner.
		const float PlinthDepth = Floor - Lowest + 40.f;
		Kit.Box(Frame, EMapSurface::RenderGrey, FVector(0.f, 0.f, -PlinthDepth * 0.5f), FVector(W + 30.f, D + 30.f, PlinthDepth));
		// The walls: the front's doorway and a window, two windows at the back, a window toward the front of the stair's
		// side, a second doorway toward the back of the other side.
		Wall(Kit, Frame, EMapSurface::BrickRed, EMapSurface::RenderGrey, -HalfW, W, -HalfD + 10.f, 0.f, FH, { { 300.f, 160.f, 0.f, 250.f, false }, { 680.f, 150.f, 95.f, 215.f, true } }, -1.f);
		Wall(Kit, Frame, EMapSurface::BrickRed, EMapSurface::RenderGrey, -HalfW, W, HalfD - 10.f, 0.f, FH, { { 250.f, 150.f, 95.f, 215.f, true }, { 650.f, 150.f, 95.f, 215.f, true } }, 1.f);
		// Turned 90 degrees, a side wall runs along the depth from the front (-Y) to the back; the turned frame's +Y is the
		// house's -X (the stair's side).
		const FMapFrame Side = Frame.Child(FVector::ZeroVector, 90.f);
		Wall(Kit, Side, EMapSurface::BrickRed, EMapSurface::RenderGrey, -HalfD + 20.f, D - 40.f, -HalfW + 10.f, 0.f, FH, { { 520.f, 160.f, 0.f, 250.f, false } }, -1.f);
		Wall(Kit, Side, EMapSurface::BrickRed, EMapSurface::RenderGrey, -HalfD + 20.f, D - 40.f, HalfW - 10.f, 0.f, FH, { { 130.f, 150.f, 95.f, 215.f, true } }, 1.f);
		// The frame: columns at the corners and the middles of the front and back, a little proud of the brick, the roof
		// slab on them, and four bars of rebar out of each column's top, splayed a little.
		const FVector2D Columns[] = { { -HalfW + 5.f, -HalfD + 5.f }, { HalfW - 5.f, -HalfD + 5.f }, { HalfW - 5.f, HalfD - 5.f }, { -HalfW + 5.f, HalfD - 5.f },
			{ 0.f, -HalfD + 5.f }, { 0.f, HalfD - 5.f } };
		for (const FVector2D& Column : Columns)
		{
			Kit.Box(Frame, EMapSurface::RenderGrey, FVector(Column, FH * 0.5f), FVector(34.f, 34.f, FH));
			for (const FVector2D& Bar : { FVector2D(-7.f, -7.f), FVector2D(7.f, -7.f), FVector2D(7.f, 7.f), FVector2D(-7.f, 7.f) })
			{
				const FQuat Splay(FVector(-Bar.Y, Bar.X, 0.f).GetSafeNormal(), FMath::DegreesToRadians(Random.FRandRange(2.f, 7.f)));
				Kit.Box(Frame, EMapSurface::RustDark, FVector(Column + Bar, SlabTop + 45.f), FVector(2.f, 2.f, 90.f), Splay, EMapCollision::None, EMapCull::Small);
			}
		}
		Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, 0.f, FH + 10.f), FVector(W + 24.f, D + 24.f, 20.f));
		// The upper walls' first courses, stepped down where the bricklayers stopped: along the back from the stair's
		// corner's far side, and along the stair's side over the front half.
		const float BackCourses[] = { 120.f, 120.f, 120.f, 115.f, 100.f, 80.f, 55.f };
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(BackCourses); ++Index)
		{
			const float X = HalfW - 50.f - Index * 100.f;
			Kit.Box(Frame, EMapSurface::BrickRed, FVector(X, HalfD - 10.f, SlabTop + BackCourses[Index] * 0.5f), FVector(100.f, 20.f, BackCourses[Index]));
		}
		const float SideCourses[] = { 120.f, 110.f, 95.f, 70.f };
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(SideCourses); ++Index)
		{
			const float Y = -HalfD + 50.f + Index * 100.f;
			Kit.Box(Frame, EMapSurface::BrickRed, FVector(-HalfW + 10.f, Y, SlabTop + SideCourses[Index] * 0.5f), FVector(20.f, 100.f, SideCourses[Index]));
		}
		// The stair up the outside of that side, from the front half to the roof's back corner, no rail.
		const FMapFrame StairFrame = Frame.Child(FVector(-HalfW - 80.f, 0.f, 0.f), 90.f);
		const float Foot = GroundZ(-HalfW - 80.f, -60.f);
		const float Run = StairRun(SlabTop - Foot);
		const float StairStart = HalfD - 40.f - Run;
		Stairs(Kit, StairFrame, FVector(StairStart, 0.f, Foot), SlabTop - Foot, 140.f, EMapSurface::Concrete);
		// A footing under it, so the steps never stand clear of falling ground.
		Kit.Box(StairFrame, EMapSurface::Concrete, FVector(StairStart + Run * 0.5f, 0.f, Foot - 30.f), FVector(Run, 140.f, 60.f), FQuat::Identity, EMapCollision::Block,
			EMapCull::Prop);
		// Steps at the doorways where the floor stands a step over the ground.
		DoorSteps(Kit, Frame, -150.f, -HalfD - 10.f, -1.f, 260.f, EMapSurface::Concrete);
		DoorSteps(Kit, Side, 140.f, -HalfW - 10.f, -1.f, 260.f, EMapSurface::Concrete);
		// The site's stores: cement bags and a brick stack inside, planks along the back wall, cement bags on the roof.
		SandbagStack(Kit, Frame, FVector(HalfW - 120.f, HalfD - 90.f, 0.f), 0.f, 3);
		SandbagStack(Kit, Frame, FVector(HalfW - 120.f, HalfD - 160.f, 0.f), 4.f, 2);
		Kit.Box(Frame, EMapSurface::BrickRed, FVector(-HalfW + 110.f, HalfD - 80.f, 38.f), FVector(110.f, 70.f, 76.f), FQuat(FVector::UpVector, 0.06f), EMapCollision::Block,
			EMapCull::Prop);
		for (int32 Plank = 0; Plank < 4; ++Plank)
		{
			Kit.Box(Frame, EMapSurface::Wood, FVector(-40.f + Plank * 4.f, HalfD - 40.f, 6.f + Plank * 5.f), FVector(320.f, 22.f, 4.f), FQuat(FVector::UpVector, Plank * 0.015f),
				EMapCollision::None, EMapCull::Small);
		}
		SandbagStack(Kit, Frame, FVector(120.f, -60.f, SlabTop), 90.f, 2);
		// Kept clear before both doorways, as a house's doors are.
		Kit.KeepClear(Name + TEXT(": front doorway"), Frame.World(FVector(-150.f, -HalfD - 110.f, 0.f)), FVector2D(120.f, 100.f), Yaw, Floor + 30.f, Floor + 210.f);
		Kit.KeepClear(Name + TEXT(": side doorway"), Side.World(FVector(140.f, -HalfW - 110.f, 0.f)), FVector2D(120.f, 100.f), Yaw + 90.f, Floor + 30.f, Floor + 210.f);
		Kit.Reserve(Center, FVector2D(W / 200.0 + 1.6, D / 200.0 + 1.2), Yaw, 0.5);
		Kit.Footprint(Center, FVector2D(W / 200.0, D / 200.0), Yaw, FLinearColor(0.6f, 0.4f, 0.34f));
		Kit.Loot(Frame.World(FVector(-180.f, 60.f, 0.f)), ELootTier::Medium, Random);
		Kit.Loot(Frame.World(FVector(150.f, 200.f, SlabTop)), ELootTier::Good, Random);
		// In at the front, out at the side; up the stair on to the roof.
		Kit.Route(Name + TEXT(": in at the front doorway and out at the side"), { Frame.World(FVector(-150.f, -HalfD - 220.f, GroundZ(-150.f, -HalfD - 220.f))),
			Frame.World(FVector(-150.f, -HalfD + 120.f, 0.f)), Frame.World(FVector(HalfW - 120.f, 140.f, 0.f)), Frame.World(FVector(HalfW + 220.f, 140.f, GroundZ(HalfW + 220.f, 140.f))) });
		Kit.Route(Name + TEXT(": up the outside stair on to the roof"), { StairFrame.World(FVector(StairStart - 80.f, 0.f, GroundZ(-HalfW - 80.f, StairStart - 80.f))),
			StairFrame.World(FVector(StairStart + Run * 0.5f, 0.f, (Foot + SlabTop) * 0.5f)), StairFrame.World(FVector(StairStart + Run - 20.f, 0.f, SlabTop)),
			Frame.World(FVector(-HalfW + 140.f, HalfD - 90.f, SlabTop)), Frame.World(FVector(0.f, 0.f, SlabTop)) });
	}

	/** How high the great tree's platform stands: two brick tiers, each a step up, under render tops. */
	constexpr float PlatformStep = 22.f;

	/**
	 * A great shade tree on a round platform of old brick in two tiers, the village's seat round its trunk: each tier a
	 * step up (22 cm) under a rendered top, the trunk rising through the upper one. Loot on the top.
	 */
	void TreePlatform(FIronveilMapKit& Kit, const FVector2D& At, FRandomStream& Random)
	{
		const FVector Ground = Kit.Geography.GroundAt(At);
		Kit.Mesh(EMapMesh::TreeRain2, FTransform(FRotator(0.f, 35.f, 0.f), Ground - FVector(0.f, 0.f, 15.f), FVector(1.05f)), EMapCollision::Block, EMapCull::Tree);
		Kit.Marks.AddDot(At, 4.f, TreeDot);
		struct FTier { float Diameter; float Top; };
		for (const FTier& Tier : { FTier{ 600.f, PlatformStep }, FTier{ 470.f, 2.f * PlatformStep } })
		{
			// From well under the ground, so a slight slope never shows a gap under it.
			const float Bottom = -25.f;
			Kit.Cylinder(EMapSurface::BrickOld, Ground + FVector(0.f, 0.f, (Bottom + Tier.Top - 4.f) * 0.5f), Tier.Diameter, Tier.Top - 4.f - Bottom, FQuat::Identity,
				EMapCollision::Block, EMapCull::Prop);
			Kit.Cylinder(EMapSurface::RenderGrey, Ground + FVector(0.f, 0.f, Tier.Top - 2.f), Tier.Diameter + 10.f, 4.f, FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Reserve(At, FVector2D(3.1, 3.1), 0.f, 0.5);
		Kit.Loot(Ground + FVector(160.f, -90.f, 2.f * PlatformStep), ELootTier::Basic, Random);
	}

	/**
	 * Redbrick Lane: a hamlet of brick houses up a street off the main road, on the ridge's west flank between Old Town
	 * and the fort, the police post at its foot. Each house fronts the lane square to the stretch before it, from its own
	 * terrace (FIronveilMapGeography's levelled ground): the brick cottage behind its garden wall where the lane leaves
	 * the main road, the banded house above it on the north side, the brick and render house at the bend, the store with
	 * its forecourt where the lane ends. The great tree on its platform shades the green beside the store, birches stand
	 * along the slope above the hamlet, shade trees and a palm in the yards.
	 */
	void RedbrickLane(FIronveilMapKit& Kit)
	{
		FRandomStream Random(8930);
		struct FHome { EHouseDesign Design; FVector2D Center; float Yaw; ELootTier Loot; };
		const FHome Homes[] = {
			{ EHouseDesign::BrickCottage, { 1130.9, 686.5 }, 85.f, ELootTier::Basic },
			{ EHouseDesign::BandedBrickHouse, { 1140.8, 710.2 }, -107.f, ELootTier::Medium },
			{ EHouseDesign::BrickRenderHouse, { 1172.4, 701.7 }, 58.f, ELootTier::Medium },
			{ EHouseDesign::HamletStore, { 1206.5, 763.9 }, -76.f, ELootTier::Basic },
		};
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Homes); ++Index)
		{
			const FHome& Home = Homes[Index];
			IronveilMapHouses::Build(Kit, Home.Design, Home.Center, Home.Yaw, Home.Loot, 8940 + Index * 7);
		}
		// Between the police post and the green, facing the green and the lane's bend: the house still being built.
		UnfinishedHouse(Kit, { 1171.0, 741.0 }, ToEast, Random);
		const FVector2D TreeAt(1191.0, 757.0);
		TreePlatform(Kit, TreeAt, Random);
		// Birches along the slope above, in a loose line up the flank like a field's old boundary.
		const FVector2D Birches[] = { { 1222.0, 771.0 }, { 1229.0, 760.0 }, { 1226.0, 749.0 }, { 1233.0, 739.0 }, { 1230.0, 728.0 }, { 1237.0, 718.0 }, { 1234.0, 707.0 } };
		for (const FVector2D& P : Birches)
		{
			Tree(Kit, EMapMesh::TreeBroad3, P, Random.FRandRange(0.92f, 1.1f), Random);
		}
		// The yards' trees: a palm by the cottage, shade trees behind the banded house and the brick and render house, a
		// spreading tree in the field between them.
		Tree(Kit, EMapMesh::Palm2, { 1141.0, 683.0 }, 1.f, Random);
		Tree(Kit, EMapMesh::TreeBroad2, { 1129.0, 719.0 }, 0.95f, Random);
		Tree(Kit, EMapMesh::TreeRain, { 1153.0, 684.0 }, 0.9f, Random);
		Tree(Kit, EMapMesh::TreeBroad, { 1183.0, 689.0 }, 1.f, Random);
		const FIronveilMapGeography& Geo = Kit.Geography;
		Kit.Route(TEXT("Redbrick Lane: up the lane from the main road to the store"), { Geo.GroundAt(FVector2D(1116.0, 694.5)), Geo.GroundAt(FVector2D(1132.0, 696.0)),
			Geo.GroundAt(FVector2D(1155.0, 703.0)), Geo.GroundAt(FVector2D(1176.0, 716.0)), Geo.GroundAt(FVector2D(1192.0, 731.0)), Geo.GroundAt(FVector2D(1203.0, 749.0)) });
		Kit.Route(TEXT("Redbrick Lane: from the lane up on to the great tree's platform"), { Geo.GroundAt(FVector2D(1201.0, 754.0)), Geo.GroundAt(TreeAt + FVector2D(5.0, -1.0)),
			Geo.GroundAt(TreeAt + FVector2D(1.7, -0.8)) + FVector(0.f, 0.f, 2.f * PlatformStep) });
		Kit.Route(TEXT("Redbrick Lane: from the store's forecourt up the slope among the birches"), { Geo.GroundAt(FVector2D(1209.0, 757.0)), Geo.GroundAt(FVector2D(1221.0, 753.0)),
			Geo.GroundAt(FVector2D(1231.0, 744.0)) });
	}

}

void IronveilMapCompounds::BuildPaddyPaths(FIronveilMapKit& Kit)
{
	// Raised earth bunds between the plots, every 30 m each way and round the far edges, on which the farmers walk; each
	// run laid in equal pieces of about a bund's length (the bund stretched to fit), so none overshoots its field and
	// each follows the ground. A run along the map's north (world X) is turned 0, along its east 90.
	auto Run = [&Kit](const FVector2D& From, const FVector2D& To)
	{
		const double Length = FVector2D::Distance(From, To) * 100.0;
		const int32 Pieces = FMath::Max(1, FMath::RoundToInt(Length / IronveilMapProps::FieldBundLength));
		const FVector2D Step = (To - From) / Pieces;
		const float Yaw = FMath::Abs(Step.Y) > FMath::Abs(Step.X) ? 0.f : 90.f;
		const float Stretch = static_cast<float>(Length / Pieces / IronveilMapProps::FieldBundLength);
		for (int32 Index = 0; Index < Pieces; ++Index)
		{
			const FVector2D P = From + Step * (Index + 0.5);
			if (!Kit.Geography.IsWater(P, 10.f) && Kit.Geography.RoadDistance(P) > 1.0)
			{
				Kit.Mesh(EMapMesh::FieldBund, FTransform(FRotator(0.f, Yaw, 0.f), Kit.Geography.GroundAt(P, -2.f), FVector(Stretch, 1.f, 1.f)), EMapCollision::None, EMapCull::Small);
			}
		}
	};
	for (const FBox2D& Field : FIronveilMapGeography::GetPaddyFields())
	{
		// Bunds along Y lie at fixed X (world Y) and run the field's length, the others across it.
		for (const double X : FIronveilMapGeography::PaddyBundLines(Field.Min.X, Field.Max.X))
		{
			Run(FVector2D(X, Field.Min.Y), FVector2D(X, Field.Max.Y));
		}
		for (const double Y : FIronveilMapGeography::PaddyBundLines(Field.Min.Y, Field.Max.Y))
		{
			Run(FVector2D(Field.Min.X, Y), FVector2D(Field.Max.X, Y));
		}
		// The field itself stays open: no trees and no scattered cover in the standing grain.
		Kit.Reserve(Field.GetCenter(), Field.GetExtent(), 90.f, 0.0);
	}
	// The cut plot's straw, stacked round its pole on the farms' side of the plot, as in the user's reference field
	// (2026-12-14). Built before the farms and the village yards, so the map's one straw stack stands here.
	const FBox2D Plot = FIronveilMapGeography::GetHarvestedPlot();
	const FVector2D StackAt(Plot.Min.X + 10.0, Plot.Min.Y + 9.0);
	if (IronveilMapBuild::Haystack(Kit, Kit.Geography.GroundAt(StackAt, -12.f), 330.f))
	{
		Kit.Marks.AddDot(StackAt, 1.7f, FLinearColor(0.7f, 0.62f, 0.4f));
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
	// Two farmsteads, each its own house design and wall, the yard's way in facing the track to it.
	Farmstead(Kit, FVector2D(630.0, 1295.0), ToSouth, EHouseDesign::Farmhouse, false, 8701);
	Farmstead(Kit, FVector2D(1100.0, 1010.0), ToWest, EHouseDesign::BarnHouse, true, 8704);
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
		// On the beach north of the village, where the land comes gently down to the sea.
		const FShift Shift(FVector2D(-922.0, 638.0));
		FishingHamlet(Kit);
	}
	Clinic(Kit);
	{
		const FShift Shift(FVector2D(68.0, -43.0));
		PolicePost(Kit);
	}
	RedbrickLane(Kit);
	{
		// On the mainland's high bank below the market, across from the island.
		const FShift Shift(FVector2D(-312.5, 0.0));
		LaunchGhat(Kit);
	}
	{
		// Behind the ship-breaking yard's hull on the south-west beach, below the brick fields.
		const FShift Shift(FVector2D(-373.0, -55.0));
		ShipyardApron(Kit);
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Compounds: the market, two farmsteads, the rice mill, the island ghat, the fishing hamlet, the clinic, the police post, Redbrick Lane, the launch ghat and the ship-breaking yard's apron."));
}

void IronveilMapCompounds::AddShowcaseItems(FIronveilShowcaseList& Out)
{
	using namespace IronveilMapCompoundsDetail;
	using IronveilMapShowcase::FaceWalk;
	Out.Add({ TEXT("Stairs, railings, walls and fences"), TEXT("Farm yard board fence"), FVector2D(24.0, 18.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(6302);
		FencedYard(Kit, Center, FaceWalk, 11.0, 8.0, Random);
	} });
	Out.Add({ TEXT("Sheds and huts"), TEXT("Fuel station canopy and pumps"), FVector2D(16.0, 11.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Kit.Box(EMapSurface::Concrete, Kit.Geography.GroundAt(Center, -6.f), FVector(1300.f, 1900.f, 20.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		FuelCanopy(Kit, FMapFrame(Kit.Geography.GroundAt(Center), FaceWalk));
	} });
	// The boats lie along their rows, bows east (yaw 90), their starboard sides to the walk.
	Out.Add({ TEXT("Vehicles, boats and aircraft"), TEXT("Country boat"), FVector2D(12.0, 3.5), [](FIronveilMapKit& Kit, const FVector2D& Center) { Boat(Kit, Center, 90.f, 0.f); } });
	for (const EMapMesh Kind : { EMapMesh::Speedboat, EMapMesh::EngineBoat })
	{
		const bool bSpeedboat = Kind == EMapMesh::Speedboat;
		Out.Add({ TEXT("Vehicles, boats and aircraft"), bSpeedboat ? TEXT("Passenger speedboat") : TEXT("Engine boat"), bSpeedboat ? FVector2D(10.0, 3.5) : FVector2D(12.0, 4.0),
			[Kind](FIronveilMapKit& Kit, const FVector2D& Center)
			{
				const FVector2D World = FIronveilMapGeography::ToWorld2D(Center);
				SmallBoat(Kit, Kind, FVector(World.X, World.Y, SmallBoatKeel(Kind, Kit.Geography.HeightAt(Center))), 90.f, 0.f);
			} });
	}
	Out.Add({ TEXT("Landmarks"), TEXT("Great tree on its brick platform (Redbrick Lane)"), FVector2D(14.0, 14.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(8931);
		TreePlatform(Kit, Center, Random);
	} });
	Out.Add({ TEXT("Bridges and waterside"), TEXT("River jetty"), FVector2D(4.0, 14.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Jetty(Kit, Center + FVector2D(0.0, 6.0), FVector2D(0.0, -1.0), 12.0);
	} });
}
