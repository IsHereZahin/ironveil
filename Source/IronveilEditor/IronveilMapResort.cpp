#include "IronveilMapResort.h"
#include "IronveilMapShowcase.h"

#include "IronveilEditorAssets.h"
#include "IronveilMapGeography.h"
#include "IronveilMapKit.h"
#include "IronveilMapLayout.h"

// Helpers in a named namespace: the editor module builds in unity mode, where the map's other files keep helpers of
// the same names in their anonymous namespaces.
namespace IronveilMapResortDetail
{
	using FGeo = FIronveilMapGeography;
	using namespace IronveilMapBuild;

	/** Turned so its front (local -Y) faces the sea in the west: local X runs north. */
	constexpr float ToWest = 0.f;

	/** A frame on the ground at a map point (the lowest of a few points round it), turned by Yaw. */
	FMapFrame OnGround(const FIronveilMapKit& Kit, const FVector2D& P, float Yaw, float Lift = 0.f)
	{
		return FMapFrame(Kit.Geography.GroundAt(P, Lift), Yaw);
	}

	/** A beach lounger: a low white frame with its back raised. */
	void Lounger(FIronveilMapKit& Kit, const FVector2D& P, float Yaw)
	{
		const FMapFrame Frame = OnGround(Kit, P, Yaw);
		Kit.Box(Frame, EMapSurface::PaintWhite, FVector(0.f, 0.f, 24.f), FVector(180.f, 66.f, 10.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
		Kit.Box(Frame, EMapSurface::PaintWhite, FVector(-75.f, 0.f, 48.f), FVector(60.f, 66.f, 8.f), FQuat(FVector::RightVector, 0.8f), EMapCollision::None, EMapCull::Small);
		for (const float X : { -80.f, 80.f })
		{
			Kit.Box(Frame, EMapSurface::Metal, FVector(X, 0.f, 10.f), FVector(6.f, 60.f, 20.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		}
	}

	/** An umbrella over a pair of loungers. */
	void UmbrellaPair(FIronveilMapKit& Kit, const FVector2D& P, FRandomStream& Random)
	{
		const float Yaw = Random.FRandRange(-12.f, 12.f);
		Kit.Mesh(EMapMesh::Umbrella, FTransform(FRotator(Random.FRandRange(-4.f, 4.f), Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(P, -20.f)), EMapCollision::None, EMapCull::Prop);
		Kit.Box(OnGround(Kit, P, 0.f), EMapSurface::Metal, FVector(0.f, 0.f, 100.f), FVector(6.f, 6.f, 200.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
		for (const double Side : { -1.0, 1.0 })
		{
			Lounger(Kit, P + FVector2D(-0.6, Side * 1.1), Yaw + 90.f);
		}
		Kit.Marks.AddDot(P, 1.3f, FLinearColor(0.8f, 0.3f, 0.25f));
		Kit.Reserve(P, FVector2D(2.0, 2.2), 0.f, 0.3);
	}

	/** A stone lantern of a Japanese garden: a base, a post, the light box and its little roof. */
	void StoneLantern(FIronveilMapKit& Kit, const FVector2D& P, float Yaw)
	{
		const FMapFrame Frame = OnGround(Kit, P, Yaw);
		Kit.Box(Frame, EMapSurface::Stone, FVector(0.f, 0.f, 15.f), FVector(70.f, 70.f, 30.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Cylinder(EMapSurface::Stone, Frame.World(FVector(0.f, 0.f, 75.f)), 28.f, 90.f, Frame.Rotation(), EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::Stone, FVector(0.f, 0.f, 140.f), FVector(50.f, 50.f, 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::Window, FVector(0.f, 0.f, 140.f), FVector(52.f, 30.f, 22.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		Kit.Mesh(EMapMesh::Prism, FTransform(Frame.Rotation(), Frame.World(FVector(0.f, 0.f, 160.f)), FVector(0.8f, 0.8f, 0.35f)), EMapCollision::Block, EMapCull::Prop,
			Kit.Art.Surface(EMapSurface::Stone));
		Kit.Reserve(P, FVector2D(0.6), 0.f, 0.3);
	}

	/** One of the cottages along the sand: one floor, a timber deck before it toward the sea, a pitched roof. */
	void Cottage(FIronveilMapKit& Kit, const FVector2D& P, EMapSurface Wall, EMapSurface Roof, int32 Seed)
	{
		// The cottage and its deck are one object for the showcase.
		IronveilMapShowcase::FScopedPartOf PartOfCottage;
		constexpr float W = 800.f;
		constexpr float D = 650.f;
		constexpr float Deck = 220.f;
		FBuildingSpec Spec;
		Spec.Center = P;
		Spec.Label = TEXT("Resort cottage");
		Spec.Yaw = ToWest;
		Spec.Width = W;
		Spec.Depth = D;
		Spec.FloorHeight = 310.f;
		Spec.Wall = Wall;
		Spec.Trim = EMapSurface::WoodDark;
		Spec.Roof = Roof;
		Spec.FloorLook = EMapSurface::Wood;
		Spec.RoofKind = FBuildingSpec::ERoof::Gable;
		Spec.RoofPitch = 30.f;
		Spec.bRidgeAlongDepth = true;
		Spec.Porch = Deck;
		Spec.DoorAt = 0.5f;
		Spec.Loot = ELootTier::Medium;
		Spec.LootTheme = ELootTheme::Residential;
		Spec.Seed = Seed;
		Spec.MapColor = FLinearColor(0.7f, 0.55f, 0.45f);
		Building(Kit, Spec);
		// The deck in front at the floor's level, open along its front edge where its steps come down.
		float Lowest = 0.f;
		const float Floor0 = GroundUnder(Kit, P, ToWest, W, D, Lowest) + 25.f;
		const FVector2D World = FGeo::ToWorld2D(P);
		const FMapFrame Frame(FVector(World.X, World.Y, Floor0), ToWest);
		Kit.Box(Frame, EMapSurface::Wood, FVector(0.f, -D * 0.5f - Deck * 0.5f, -8.f), FVector(W, Deck, 16.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		for (const float X : { -W * 0.5f + 15.f, W * 0.5f - 15.f })
		{
			Kit.Box(Frame, EMapSurface::WoodDark, FVector(X, -D * 0.5f - Deck + 15.f, (-Floor0 + Lowest) * 0.5f), FVector(14.f, 14.f, Floor0 - Lowest + 20.f), FQuat::Identity,
				EMapCollision::Block, EMapCull::Small);
		}
	}

	/**
	 * The drained pool on its deck: a concrete deck a metre high with the pool sunk in its middle, steps up on to the
	 * deck from the beach and from the hotel, steps down into the pool's shallow end. Cover to fight from, in and out.
	 */
	void Pool(FIronveilMapKit& Kit, const FVector2D& P, FRandomStream& Random)
	{
		// Local X runs north along the beach, local Y east toward the hotel.
		float Lowest = 0.f;
		const float Highest = GroundUnder(Kit, P, ToWest, 2600.f, 1500.f, Lowest);
		const FVector2D World = FGeo::ToWorld2D(P);
		const FMapFrame Frame(FVector(World.X, World.Y, Highest), ToWest);
		constexpr float DeckHeight = 100.f;
		const FBox2D PoolRect(FVector2D(-1000.f, -400.f), FVector2D(1000.f, 400.f));
		Slab(Kit, Frame, EMapSurface::Concrete, FVector2D(-1300.f, -750.f), FVector2D(1300.f, 750.f), DeckHeight, PoolRect, DeckHeight + Highest - Lowest + 20.f);
		Kit.Box(Frame, EMapSurface::PlasterBlue, FVector(0.f, 0.f, 2.f), FVector(2000.f, 800.f, 4.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		// A line of dark tiles at the old water line, and the pool's coping.
		Kit.Box(Frame, EMapSurface::PaintBlue, FVector(0.f, 0.f, DeckHeight + 2.f), FVector(2040.f, 840.f, 4.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		constexpr float StepRiser = 17.f;
		constexpr float StepTread = 30.f;
		const float Run = StairRun(DeckHeight, StepRiser, StepTread);
		// Into the shallow end: along the pool's north wall.
		Stairs(Kit, Frame.Child(FVector(1000.f - Run, 0.f, 0.f), 0.f), FVector::ZeroVector, DeckHeight, 300.f, EMapSurface::Concrete, StepRiser, StepTread);
		// On to the deck from the beach (west) and from the hotel (east).
		Stairs(Kit, Frame.Child(FVector(0.f, -750.f - Run, 0.f), 90.f), FVector(0.f, 0.f, Lowest - Highest), DeckHeight + Highest - Lowest, 500.f, EMapSurface::Concrete, StepRiser, StepTread);
		Stairs(Kit, Frame.Child(FVector(-600.f, 750.f + Run, 0.f), -90.f), FVector(0.f, 0.f, Lowest - Highest), DeckHeight + Highest - Lowest, 400.f, EMapSurface::Concrete, StepRiser, StepTread);
		Kit.Route(TEXT("Resort pool: up on to the deck from the beach and down into the pool"), { Frame.World(FVector(0.f, -750.f - Run - 150.f, Lowest - Highest)),
			Frame.World(FVector(0.f, -600.f, DeckHeight)), Frame.World(FVector(1150.f, -560.f, DeckHeight)), Frame.World(FVector(1150.f, 0.f, DeckHeight)),
			Frame.World(FVector(1000.f - Run - 80.f, 0.f, 0.f)), Frame.World(FVector(0.f, 0.f, 0.f)) });
		// Loungers along the deck's edges, a parasol or two.
		for (const float X : { -1150.f, -700.f, 600.f })
		{
			const FVector Spot = Frame.World(FVector(X, -560.f, DeckHeight));
			const FMapFrame Seat(Spot, Frame.Rotation().Rotator().Yaw);
			Kit.Box(Seat, EMapSurface::PaintWhite, FVector(0.f, 0.f, 24.f), FVector(66.f, 180.f, 10.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
		}
		Kit.Mesh(EMapMesh::Umbrella, FTransform(FRotator::ZeroRotator, Frame.World(FVector(-900.f, 600.f, DeckHeight - 20.f))), EMapCollision::None, EMapCull::Prop);
		Kit.Loot(Frame.World(FVector(-300.f, 0.f, 0.f)), ELootTier::Good, Random);
		Kit.Loot(Frame.World(FVector(400.f, 600.f, DeckHeight)), ELootTier::Medium, Random);
		Kit.Footprint(P, FVector2D(13.0 + Run / 100.0, 7.5 + Run / 100.0), ToWest, FLinearColor(0.72f, 0.72f, 0.7f));
		Kit.Marks.AddRect(P, FVector2D(4.0, 10.0), 0.f, FLinearColor(0.45f, 0.7f, 0.85f));
	}

	/** The lifeguard's tower on the sand: a timber platform on posts, a roof, steps up the back, a view of the bay. */
	void LifeguardTower(FIronveilMapKit& Kit, const FVector2D& P, FRandomStream& Random)
	{
		const FMapFrame Frame = OnGround(Kit, P, ToWest);
		constexpr float Deck = 300.f;
		for (const FVector2D& Post : { FVector2D(-140.f, -140.f), FVector2D(140.f, -140.f), FVector2D(-140.f, 140.f), FVector2D(140.f, 140.f) })
		{
			Kit.Box(Frame, EMapSurface::WoodDark, FVector(Post.X, Post.Y, (Deck + 280.f) * 0.5f - 30.f), FVector(16.f, 16.f, Deck + 280.f + 60.f), FQuat::Identity, EMapCollision::Block,
				EMapCull::Prop);
		}
		Kit.Box(Frame, EMapSurface::Wood, FVector(0.f, 0.f, Deck - 8.f), FVector(320.f, 320.f, 16.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::CanvasRed, FVector(0.f, 0.f, Deck + 270.f), FVector(380.f, 380.f, 8.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		// Rails on three sides; the steps arrive at the back (local +Y), down to the sand behind the tower.
		Railing(Kit, Frame, FVector(-152.f, -152.f, Deck), FVector(152.f, -152.f, Deck), EMapSurface::WoodDark);
		Railing(Kit, Frame, FVector(-152.f, -152.f, Deck), FVector(-152.f, 152.f, Deck), EMapSurface::WoodDark);
		Railing(Kit, Frame, FVector(152.f, -152.f, Deck), FVector(152.f, 152.f, Deck), EMapSurface::WoodDark);
		Railing(Kit, Frame, FVector(-152.f, 152.f, Deck), FVector(-96.f, 152.f, Deck), EMapSurface::WoodDark);
		Railing(Kit, Frame, FVector(96.f, 152.f, Deck), FVector(152.f, 152.f, Deck), EMapSurface::WoodDark);
		const float Base = Frame.World(FVector::ZeroVector).Z;
		float Rise = Deck;
		float Run = StairRun(Rise, 20.f, 26.f);
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			const FVector Foot = Frame.World(FVector(0.f, 160.f + Run + 60.f, 0.f));
			Rise = FMath::Max(Deck + Base - Kit.Geography.HeightAt(FGeo::FromWorld2D(FVector2D(Foot))), 60.f);
			Run = StairRun(Rise, 20.f, 26.f);
		}
		const FMapFrame Flight = Frame.Child(FVector(0.f, 160.f + Run, Deck - Rise), -90.f);
		Stairs(Kit, Flight, FVector::ZeroVector, Rise, 180.f, EMapSurface::Wood, 20.f, 26.f, EStairRail::Both, EMapSurface::WoodDark);
		Kit.Route(TEXT("Lifeguard tower: up the steps on to its platform"), { Flight.World(FVector(-150.f, 0.f, 0.f)), Frame.World(FVector(0.f, 0.f, Deck)) });
		Kit.Loot(Frame.World(FVector(0.f, -40.f, Deck)), ELootTier::Medium, Random);
		Kit.Footprint(P, FVector2D(2.0, 2.0 + Run / 200.0), ToWest, FLinearColor(0.7f, 0.3f, 0.25f));
	}

	/** A plank jetty from the beach out over the shallows, on posts. */
	void BeachJetty(FIronveilMapKit& Kit, const FVector2D& From, double Length)
	{
		const float Deck = FMath::Max(Kit.Geography.HeightAt(From), 40.f) + 30.f;
		for (double S = 0.0; S < Length; S += 2.0)
		{
			const FVector2D P = From + FVector2D(-S - 1.0, 0.0);
			const FVector2D World = FGeo::ToWorld2D(P);
			const FMapFrame Frame(FVector(World.X, World.Y, Deck), ToWest);
			Kit.Box(Frame, (static_cast<int32>(S) / 2) % 3 == 1 ? EMapSurface::WoodDark : EMapSurface::Wood, FVector(0.f, 0.f, -6.f), FVector(220.f, 204.f, 12.f), FQuat::Identity,
				EMapCollision::Block, EMapCull::Prop);
			const float Ground = FMath::Min(Kit.Geography.HeightAt(P), 0.f) - 80.f;
			for (const float Side : { -1.f, 1.f })
			{
				Kit.Box(Frame, EMapSurface::WoodDark, FVector(Side * 100.f, 0.f, (Ground - Deck) * 0.5f), FVector(14.f, 14.f, Deck - Ground), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			}
		}
		Kit.Route(FString::Printf(TEXT("Beach jetty (%.0f, %.0f): out to its end"), From.X, From.Y), { Kit.Geography.GroundAt(From + FVector2D(2.0, 0.0)),
			FVector(FGeo::ToWorld2D(From - FVector2D(Length - 1.0, 0.0)), Deck) });
		Kit.Marks.AddRect(From - FVector2D(Length * 0.5, 0.0), FVector2D(Length * 0.5, 1.1), 0.f, FLinearColor(0.55f, 0.42f, 0.28f));
		Kit.Reserve(From - FVector2D(Length * 0.5, 0.0), FVector2D(Length * 0.5 + 1.0, 1.4), 90.f, 0.5);
	}

	/** A garden pavilion: four posts under a tiled pyramid roof with upturned eaves, a bench inside. */
	void Pavilion(FIronveilMapKit& Kit, const FVector2D& P)
	{
		const FMapFrame Frame = OnGround(Kit, P, 45.f, 10.f);
		Kit.Box(Frame, EMapSurface::Stone, FVector(0.f, 0.f, -10.f), FVector(460.f, 460.f, 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		for (const FVector2D& Post : { FVector2D(-180.f, -180.f), FVector2D(180.f, -180.f), FVector2D(-180.f, 180.f), FVector2D(180.f, 180.f) })
		{
			Kit.Box(Frame, EMapSurface::CanvasRed, FVector(Post.X, Post.Y, 135.f), FVector(18.f, 18.f, 270.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Box(Frame, EMapSurface::WoodDark, FVector(0.f, 0.f, 280.f), FVector(420.f, 420.f, 20.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		// The roof: two prisms crossed make a pyramid, the eaves a thin wide slab.
		Kit.Box(Frame, EMapSurface::RoofSlate, FVector(0.f, 0.f, 296.f), FVector(560.f, 560.f, 12.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		for (const float Turn : { 0.f, 90.f })
		{
			Kit.Mesh(EMapMesh::Prism, FTransform(Frame.Rotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(Turn))), Frame.World(FVector(0.f, 0.f, 300.f)), FVector(4.2f, 4.2f, 1.6f)),
				EMapCollision::Block, EMapCull::Prop, Kit.Art.Surface(EMapSurface::RoofSlate));
		}
		Kit.Box(Frame, EMapSurface::Wood, FVector(0.f, 120.f, 22.f), FVector(260.f, 45.f, 44.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
		Kit.Footprint(P, FVector2D(2.6), 45.f, FLinearColor(0.4f, 0.4f, 0.42f));
	}
}

void IronveilMapResort::Build(FIronveilMapKit& Kit)
{
	using namespace IronveilMapResortDetail;
	FRandomStream Random(13000);
	const FVector2D Center = IronveilMapLayout::ResortCenter;

	// The hotel: three floors facing the sunset over the bay, balconies on every floor, a dark tiled roof.
	{
		FBuildingSpec Hotel;
		Hotel.Center = Center + FVector2D(33.0, 0.0);
		Hotel.Label = TEXT("Blossom Bay hotel");
		Hotel.Yaw = ToWest;
		Hotel.Width = 3600.f;
		Hotel.Depth = 1300.f;
		Hotel.Floors = 3;
		Hotel.FloorHeight = 320.f;
		Hotel.Wall = EMapSurface::PlasterWhite;
		Hotel.Trim = EMapSurface::WoodDark;
		Hotel.Roof = EMapSurface::RoofSlate;
		Hotel.FloorLook = EMapSurface::Stone;
		Hotel.RoofKind = FBuildingSpec::ERoof::Gable;
		Hotel.RoofPitch = 26.f;
		Hotel.bBalconies = true;
		// Guest rooms either side of a corridor, the lobby in the middle.
		Hotel.Plan = FBuildingSpec::EPlan::Corridor;
		Hotel.Use = FBuildingSpec::EUse::Hotel;
		Hotel.bDoorCanopy = true;
		Hotel.DoorAt = 0.5f;
		Hotel.Loot = ELootTier::Good;
		Hotel.LootTheme = ELootTheme::Commercial;
		Hotel.LootSpotsPerFloor = 3;
		Hotel.Seed = 13001;
		Hotel.MapColor = FLinearColor(0.36f, 0.38f, 0.42f);
		Building(Kit, Hotel);
	}
	// Cottages along the sand, each its own colour.
	Cottage(Kit, Center + FVector2D(4.0, -64.0), EMapSurface::PlasterPink, EMapSurface::RoofTile, 13011);
	Cottage(Kit, Center + FVector2D(6.0, -42.0), EMapSurface::PlasterBlue, EMapSurface::RoofSlate, 13012);
	Cottage(Kit, Center + FVector2D(6.0, 42.0), EMapSurface::PlasterMint, EMapSurface::RoofTile, 13013);
	Cottage(Kit, Center + FVector2D(4.0, 64.0), EMapSurface::PlasterCream, EMapSurface::RoofSlate, 13014);
	Pool(Kit, Center + FVector2D(8.0, 0.0), Random);

	// The beach: the bar under its thatch, the lifeguard's tower, umbrellas and loungers in loose groups, boats drawn
	// up, the jetty.
	const FVector2D BarAt(Center.X - 30.0, Center.Y + 22.0);
	const float BarFloor = OpenShed(Kit, BarAt, ToWest, 800.f, 500.f, 270.f, EMapSurface::Bamboo, EMapSurface::Bamboo, EShedUse::Stall, 13020);
	Kit.Loot(FVector(FGeo::ToWorld2D(BarAt + FVector2D(1.0, 0.5)), BarFloor), ELootTier::Medium, Random, ELootTheme::Commercial);
	LifeguardTower(Kit, FVector2D(Center.X - 42.0, Center.Y - 12.0), Random);
	BeachJetty(Kit, FVector2D(Center.X - 54.0, Center.Y - 30.0), 30.0);
	for (int32 Index = 0; Index < 7; ++Index)
	{
		const FVector2D P(Center.X - 38.0 - Random.FRandRange(0.0, 10.0), Center.Y - 75.0 + Index * 25.0 + Random.FRandRange(-5.0, 5.0));
		if (!Kit.IsFree(P, 2.0) || Kit.Geography.IsWater(P, 0.f))
		{
			continue;
		}
		UmbrellaPair(Kit, P, Random);
	}

	// The garden north of the hotel: a pavilion, stone lanterns along a gravel path, rocks set in raked gravel.
	const FVector2D Garden(Center.X + 5.0, Center.Y + 95.0);
	Kit.Box(EMapSurface::Cobble, Kit.Geography.GroundAt(Garden, 2.f), FVector(1600.f, 1600.f, 6.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
	Pavilion(Kit, Garden + FVector2D(2.0, 3.0));
	for (const FVector2D& Offset : { FVector2D(-6.0, -6.0), FVector2D(7.0, -5.0), FVector2D(-7.0, 7.0), FVector2D(8.0, 8.0) })
	{
		StoneLantern(Kit, Garden + Offset, Random.FRandRange(0.f, 90.f));
	}
	for (int32 Rock = 0; Rock < 3; ++Rock)
	{
		const FVector2D P = Garden + FVector2D(Random.FRandRange(-6.0, -2.0), Random.FRandRange(-1.0, 4.0)) + FVector2D(Rock * 2.5, 0.0);
		Kit.Mesh(EMapMesh::Rock, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(P, -25.f), FVector(Random.FRandRange(0.5f, 0.8f))), EMapCollision::Block,
			EMapCull::Prop);
	}
	Kit.Marks.AddRect(Garden, FVector2D(8.0, 8.0), 0.f, FLinearColor(0.72f, 0.7f, 0.64f));
	Kit.Reserve(Garden, FVector2D(8.5, 8.5), 0.f, 0.5);
	UE_LOG(LogIronveilContent, Display, TEXT("Blossom Bay: the hotel, four cottages, the pool, the beach bar, the lifeguard tower, the jetty and the garden."));
}

void IronveilMapResort::AddShowcaseItems(FIronveilShowcaseList& Out)
{
	using namespace IronveilMapResortDetail;
	Out.Add({ TEXT("Buildings"), TEXT("Resort cottage with its deck"), FVector2D(12.0, 12.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Cottage(Kit, Center, EMapSurface::PlasterWhite, EMapSurface::RoofTile, 6501);
	} });
	Out.Add({ TEXT("Landmarks"), TEXT("Drained pool on its deck"), FVector2D(22.0, 14.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(6502);
		Pool(Kit, Center, Random);
	} });
	Out.Add({ TEXT("Towers and masts"), TEXT("Lifeguard tower"), FVector2D(5.0, 5.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(6503);
		LifeguardTower(Kit, Center, Random);
	} });
	Out.Add({ TEXT("Bridges and waterside"), TEXT("Beach jetty"), FVector2D(24.0, 4.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		BeachJetty(Kit, Center + FVector2D(11.0, 0.0), 22.0);
	} });
	Out.Add({ TEXT("Sheds and huts"), TEXT("Garden pavilion"), FVector2D(7.0, 7.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { Pavilion(Kit, Center); } });
	Out.Add({ TEXT("Props"), TEXT("Beach umbrella and loungers"), FVector2D(5.0, 5.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(6504);
		UmbrellaPair(Kit, Center, Random);
	} });
	Out.Add({ TEXT("Furniture"), TEXT("Lounger"), FVector2D(2.5, 1.5), [](FIronveilMapKit& Kit, const FVector2D& Center) { Lounger(Kit, Center, 0.f); } });
	Out.Add({ TEXT("Props"), TEXT("Stone lantern"), FVector2D(2.0, 2.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { StoneLantern(Kit, Center, 0.f); } });
}
