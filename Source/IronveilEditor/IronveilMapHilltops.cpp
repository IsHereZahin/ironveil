#include "IronveilMapHilltops.h"
#include "IronveilMapShowcase.h"

#include "IronveilEditorAssets.h"
#include "IronveilMapFoliage.h"
#include "IronveilMapGeography.h"
#include "IronveilMapKit.h"
#include "IronveilMapLayout.h"
#include "World/IronveilMapInfo.h"

// Helpers in a named namespace: the editor module builds in unity mode, where the map's other files keep helpers of
// the same names in their anonymous namespaces.
namespace IronveilMapHilltopsDetail
{
	using FGeo = FIronveilMapGeography;
	using namespace IronveilMapBuild;

	/** Frames turned this way have local X north and local Y east. */
	constexpr float ToWest = 0.f;
	constexpr float ToSouth = -90.f;

	const FLinearColor ConcreteMark(0.64f, 0.64f, 0.62f);

	/** A frame on the ground at a point of the map (metres), local X north. */
	FMapFrame GroundFrame(const FIronveilMapKit& Kit, const FVector2D& Center)
	{
		return FMapFrame(Kit.Geography.GroundAt(Center), ToWest);
	}

	/** The ground under a local point of Frame (world height). */
	float GroundUnderLocal(const FIronveilMapKit& Kit, const FMapFrame& Frame, float X, float Y)
	{
		return Kit.Geography.GroundAt(FGeo::FromWorld2D(FVector2D(Frame.World(FVector(X, Y, 0.f))))).Z;
	}

	/**
	 * A low wall along local X from A to B (cm) of Frame, in pieces about 2.5 m long, each standing on the ground under
	 * it and reaching into it, so it follows the ground without hanging in the air.
	 */
	void LowWall(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector2D& A, const FVector2D& B, float Height, float Thickness, EMapSurface Look)
	{
		const FVector2D Span = B - A;
		const float Length = static_cast<float>(Span.Size());
		if (Length < 10.f)
		{
			return;
		}
		const int32 Pieces = FMath::Max(1, FMath::RoundToInt(Length / 250.f));
		const FQuat Turn = Frame.Rotation(FQuat(FVector::UpVector, FMath::Atan2(Span.Y, Span.X)));
		for (int32 Piece = 0; Piece < Pieces; ++Piece)
		{
			const FVector2D Middle = A + Span * ((Piece + 0.5f) / Pieces);
			const FVector Base = Frame.World(FVector(Middle, 0.f));
			const float Ground = GroundUnderLocal(Kit, Frame, static_cast<float>(Middle.X), static_cast<float>(Middle.Y));
			Kit.Box(Look, FVector(Base.X, Base.Y, Ground + Height * 0.5f - 20.f), FVector(Length / Pieces + 2.f, Thickness, Height + 40.f), Turn, EMapCollision::Block, EMapCull::Prop);
		}
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Signal Hill's relay station.

	/** The big dish on its plinth: a steel column, the dish turned up to the sky, its feed arm. */
	void Dish(FIronveilMapKit& Kit, const FMapFrame& Frame)
	{
		Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(0.f, 0.f, 15.f), FVector(340.f, 340.f, 110.f));
		Kit.Cylinder(EMapSurface::Metal, Frame.World(FVector(0.f, 0.f, 190.f)), 60.f, 260.f, Frame.Rotation(), EMapCollision::Block, EMapCull::Prop);
		// Tipped back 50 degrees toward the north-east, where the satellite was.
		const FQuat Tilt = Frame.Rotation(FQuat(FRotator(-50.f, 35.f, 0.f)));
		const FVector Middle = Frame.World(FVector(0.f, 0.f, 380.f));
		Kit.Mesh(EMapMesh::Sphere, FTransform(Tilt, Middle, FVector(6.2f, 6.2f, 1.3f)), EMapCollision::Block, EMapCull::Building, Kit.Art.Surface(EMapSurface::PaintWhite));
		const FVector Up = Tilt.RotateVector(FVector::UpVector);
		Kit.Cylinder(EMapSurface::Metal, Middle + Up * 160.f, 14.f, 300.f, Tilt, EMapCollision::None, EMapCull::Prop);
		Kit.Box(EMapSurface::PaintBlack, Middle + Up * 310.f, FVector(40.f, 40.f, 50.f), Tilt, EMapCollision::None, EMapCull::Prop);
	}

	/** A wooden cable drum lying on its side, chest high: cover in the yard. */
	void CableDrum(FIronveilMapKit& Kit, const FMapFrame& Frame)
	{
		const FQuat OnSide = Frame.Rotation(FQuat(FVector::ForwardVector, UE_HALF_PI));
		for (const float Side : { -55.f, 55.f })
		{
			Kit.Cylinder(EMapSurface::Wood, Frame.World(FVector(0.f, Side, 90.f)), 180.f, 14.f, OnSide, EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Cylinder(EMapSurface::PaintBlack, Frame.World(FVector(0.f, 0.f, 90.f)), 120.f, 100.f, OnSide, EMapCollision::Block, EMapCull::Prop);
	}

	/** A fuel tank lying on two concrete saddles, the generator's. */
	void FuelTank(FIronveilMapKit& Kit, const FMapFrame& Frame)
	{
		for (const float X : { -130.f, 130.f })
		{
			Kit.Box(Frame, EMapSurface::Concrete, FVector(X, 0.f, 20.f), FVector(40.f, 150.f, 80.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Cylinder(EMapSurface::TinGreen, Frame.World(FVector(0.f, 0.f, 135.f)), 160.f, 420.f, Frame.Rotation(FQuat(FVector::RightVector, UE_HALF_PI)), EMapCollision::Block, EMapCull::Prop);
	}

	/**
	 * The relay station on Signal Hill's flat top, round Center (map metres): the equipment building (two floors and a
	 * roof terrace over the middle of the map), the generator shed and its fuel tank, the dish, a cable drum, inside a low
	 * concrete wall broken open on every side.
	 */
	void RelayStation(FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(15000);
		const FMapFrame Yard = GroundFrame(Kit, Center);

		FBuildingSpec Station;
		Station.Center = Center + FVector2D(-6.0, 2.0);
		Station.Label = TEXT("Relay station");
		Station.Yaw = ToSouth;
		Station.Width = 1400.f;
		Station.Depth = 1000.f;
		Station.Floors = 2;
		Station.FloorHeight = 330.f;
		Station.Wall = EMapSurface::PlasterWhite;
		Station.Trim = EMapSurface::PaintBlue;
		Station.RoofKind = FBuildingSpec::ERoof::Flat;
		Station.bRoofAccess = true;
		Station.Plan = FBuildingSpec::EPlan::CentralHall;
		Station.Use = FBuildingSpec::EUse::Office;
		Station.DoorAt = 0.5f;
		Station.Loot = ELootTier::Good;
		Station.LootTheme = ELootTheme::Military;
		Station.LootSpotsPerFloor = 2;
		Station.Seed = 15001;
		Station.MapColor = FLinearColor(0.78f, 0.78f, 0.76f);
		Building(Kit, Station);
		// Short aerials on its roof (no mast: the map has one tower, the lighthouse).
		{
			const FMapFrame Roof(Kit.Geography.GroundAt(Station.Center), ToWest);
			for (const FVector2D& Spot : { FVector2D(250.f, -500.f), FVector2D(-250.f, -420.f) })
			{
				const FVector Base = Roof.World(FVector(Spot, 0.f));
				Kit.Cylinder(EMapSurface::Metal, FVector(Base.X, Base.Y, Base.Z + 2 * 330.f + 200.f), 10.f, 400.f, FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
		}

		// The generator shed east of it, its tank beside it.
		OpenShed(Kit, Center + FVector2D(14.0, 9.0), ToSouth, 640.f, 460.f, 270.f, EMapSurface::TinGrey, EMapSurface::Metal, EShedUse::Workshop, 15002);
		FuelTank(Kit, FMapFrame(Kit.Geography.GroundAt(Center + FVector2D(17.5, 1.0)), ToWest));
		Kit.Footprint(Center + FVector2D(17.5, 1.0), FVector2D(1.0, 2.4), 0.f, FLinearColor(0.4f, 0.5f, 0.38f));
		Kit.Reserve(Center + FVector2D(17.5, 1.0), FVector2D(1.4, 2.8), 0.f, 0.5);
		// The dish in the south-east corner, the drum in the south-west.
		Dish(Kit, FMapFrame(Kit.Geography.GroundAt(Center + FVector2D(12.0, -9.0)), ToWest));
		Kit.Footprint(Center + FVector2D(12.0, -9.0), FVector2D(1.8, 1.8), 0.f, FLinearColor(0.86f, 0.86f, 0.84f));
		Kit.Reserve(Center + FVector2D(12.0, -9.0), FVector2D(3.2, 3.2), 0.f, 0.5);
		CableDrum(Kit, FMapFrame(Kit.Geography.GroundAt(Center + FVector2D(-14.0, -8.0), -10.f), 20.f));
		Kit.Reserve(Center + FVector2D(-14.0, -8.0), FVector2D(1.2, 1.2), 0.f, 0.5);

		// The yard's wall, waist high, open on every side (local X north, Y east, cm from the middle of the yard).
		constexpr float WallHeight = 105.f;
		const FVector2D Walls[][2] = {
			{ { 1600.f, -2100.f }, { 1600.f, -700.f } }, { { 1600.f, 400.f }, { 1600.f, 2100.f } },
			{ { -1600.f, -2100.f }, { -1600.f, -500.f } }, { { -1600.f, 500.f }, { -1600.f, 1200.f } },
			{ { -1300.f, 2100.f }, { -300.f, 2100.f } }, { { 500.f, 2100.f }, { 1600.f, 2100.f } },
			{ { -1600.f, -2100.f }, { -800.f, -2100.f } }, { { -100.f, -2100.f }, { 1600.f, -2100.f } },
		};
		for (const auto& Wall : Walls)
		{
			LowWall(Kit, Yard, Wall[0], Wall[1], WallHeight, 30.f, EMapSurface::Concrete);
		}
		Kit.Loot(Yard.World(FVector(-650.f, 1300.f, 0.f)), ELootTier::Medium, Random, ELootTheme::Military);
		Kit.Loot(Yard.World(FVector(-500.f, -1500.f, 0.f)), ELootTier::Medium, Random, ELootTheme::Industrial);
		// In at the gaps: from the south slope to just before the station's door (its front 3 m south of the yard's
		// middle), and from the west.
		Kit.Route(TEXT("Signal Hill: in through the yard wall's south gap to the station"),
			{ Kit.Geography.GroundAt(FGeo::FromWorld2D(FVector2D(Yard.World(FVector(-2400.f, 0.f, 0.f))))), Yard.World(FVector(-1600.f, 0.f, 0.f)), Yard.World(FVector(-650.f, -600.f, 0.f)) });
		Kit.Route(TEXT("Signal Hill: in through the yard wall's west gap"),
			{ Kit.Geography.GroundAt(FGeo::FromWorld2D(FVector2D(Yard.World(FVector(-200.f, -2900.f, 0.f))))), Yard.World(FVector(-450.f, -2100.f, 0.f)), Yard.World(FVector(-450.f, -1200.f, 0.f)) });
		Kit.Marks.AddRect(Center, FVector2D(21.0, 16.0), 0.f, FLinearColor(0.7f, 0.68f, 0.62f));
		Kit.Reserve(Center, FVector2D(22.0, 17.0), 0.f, 0.5);
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Lookout Hill's gun post.

	/**
	 * A six-sided concrete pillbox, Radius (cm) to its corners, its door (1.5 x 2.5 m) in the side facing local +Y and a
	 * firing slit at chest height in each of the other five, a round slab over it.
	 */
	void Pillbox(FIronveilMapKit& Kit, const FMapFrame& Frame, float Radius)
	{
		constexpr float Height = 300.f;
		constexpr float Thick = 40.f;
		constexpr float SlitBottom = 125.f;
		constexpr float SlitTop = 160.f;
		constexpr float SlitWidth = 160.f;
		const float Apothem = Radius * FMath::Cos(FMath::DegreesToRadians(30.f));
		Kit.Cylinder(EMapSurface::ConcreteDark, Frame.World(FVector(0.f, 0.f, -40.f)), Radius * 2.f + 40.f, 100.f, Frame.Rotation(), EMapCollision::Block, EMapCull::Building);
		for (int32 Side = 0; Side < 6; ++Side)
		{
			// Side 1 faces local +Y (90 degrees): the door.
			const float Angle = 30.f + 60.f * Side;
			const FMapFrame Panel = Frame.Child(FVector(FMath::Cos(FMath::DegreesToRadians(Angle)) * (Apothem - Thick * 0.5f), FMath::Sin(FMath::DegreesToRadians(Angle)) * (Apothem - Thick * 0.5f), 0.f),
				Angle + 90.f);
			const float Length = Radius + Thick * 0.6f;
			if (Side == 1)
			{
				const float Jamb = (Length - 150.f) * 0.5f;
				for (const float Sign : { -1.f, 1.f })
				{
					Kit.Box(Panel, EMapSurface::Concrete, FVector(Sign * (75.f + Jamb * 0.5f), 0.f, Height * 0.5f), FVector(Jamb, Thick, Height));
				}
				Kit.Box(Panel, EMapSurface::Concrete, FVector(0.f, 0.f, 250.f + (Height - 250.f) * 0.5f), FVector(150.f, Thick, Height - 250.f));
				continue;
			}
			Kit.Box(Panel, EMapSurface::Concrete, FVector(0.f, 0.f, SlitBottom * 0.5f), FVector(Length, Thick, SlitBottom));
			Kit.Box(Panel, EMapSurface::Concrete, FVector(0.f, 0.f, SlitTop + (Height - SlitTop) * 0.5f), FVector(Length, Thick, Height - SlitTop));
			const float Cheek = (Length - SlitWidth) * 0.5f;
			for (const float Sign : { -1.f, 1.f })
			{
				Kit.Box(Panel, EMapSurface::Concrete, FVector(Sign * (SlitWidth * 0.5f + Cheek * 0.5f), 0.f, (SlitBottom + SlitTop) * 0.5f), FVector(Cheek, Thick, SlitTop - SlitBottom));
			}
		}
		Kit.Cylinder(EMapSurface::ConcreteDark, Frame.World(FVector(0.f, 0.f, Height + 17.f)), Radius * 2.f + 70.f, 34.f, Frame.Rotation(), EMapCollision::Block, EMapCull::Building);
	}

	/** An old coastal gun in its round pit: a waist-high wall open on one side (local -X), the gun on its pedestal. */
	void GunPit(FIronveilMapKit& Kit, const FMapFrame& Frame, float Radius)
	{
		constexpr int32 Pieces = 14;
		for (int32 Piece = 0; Piece < Pieces; ++Piece)
		{
			const float Angle = 360.f * (Piece + 0.5f) / Pieces;
			// The way in, two pieces wide, on the local -X side.
			if (FMath::Abs(FMath::UnwindDegrees(Angle - 180.f)) < 26.f)
			{
				continue;
			}
			const float Radians = FMath::DegreesToRadians(Angle);
			const FMapFrame Piece2 = Frame.Child(FVector(FMath::Cos(Radians) * Radius, FMath::Sin(Radians) * Radius, 0.f), Angle + 90.f);
			Kit.Box(Piece2, EMapSurface::Concrete, FVector(0.f, 0.f, 45.f), FVector(2.f * PI * Radius / Pieces + 6.f, 40.f, 130.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Cylinder(EMapSurface::ConcreteDark, Frame.World(FVector(0.f, 0.f, -5.f)), Radius * 2.f - 20.f, 20.f, Frame.Rotation(), EMapCollision::Block, EMapCull::Prop);
		// The gun: a pedestal, the mount and its shield, the barrel laid toward the sea (local +X), a little raised.
		Kit.Cylinder(EMapSurface::RustDark, Frame.World(FVector(0.f, 0.f, 50.f)), 110.f, 100.f, Frame.Rotation(), EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::PaintGreen, FVector(0.f, 0.f, 135.f), FVector(160.f, 120.f, 70.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::PaintGreen, FVector(90.f, 0.f, 175.f), FVector(16.f, 210.f, 150.f), FQuat(FVector::RightVector, FMath::DegreesToRadians(-10.f)), EMapCollision::Block, EMapCull::Prop);
		const FQuat Barrel = Frame.Rotation(FQuat(FVector::RightVector, FMath::DegreesToRadians(90.f - 8.f)));
		Kit.Cylinder(EMapSurface::PaintBlack, Frame.World(FVector(300.f, 0.f, 190.f)), 30.f, 520.f, Barrel, EMapCollision::Block, EMapCull::Prop);
	}

	/**
	 * The gun post on Lookout Hill round Center (map metres): the pillbox, the gun pit toward the sea, and a trench
	 * between them walled chest high on both sides.
	 */
	void GunPost(FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(15100);
		const FMapFrame Post = GroundFrame(Kit, Center);
		// Local X north, Y east (cm from the middle of the post).
		const FVector2D PillboxAt(250.f, -550.f);
		const FVector2D PitAt(-350.f, 650.f);
		constexpr float PillboxRadius = 400.f;
		constexpr float PitRadius = 330.f;
		const FMapFrame Box(FVector(Post.World(FVector(PillboxAt, 0.f)).X, Post.World(FVector(PillboxAt, 0.f)).Y, GroundUnderLocal(Kit, Post, PillboxAt.X, PillboxAt.Y)), ToWest);
		Pillbox(Kit, Box, PillboxRadius);
		const FVector2D Way = (PitAt - PillboxAt).GetSafeNormal();
		// The pit's way in (its local -X side) toward the pillbox, its gun laid away from it.
		const float PitYaw = FMath::RadiansToDegrees(FMath::Atan2(Way.Y, Way.X));
		const FMapFrame Pit(FVector(Post.World(FVector(PitAt, 0.f)).X, Post.World(FVector(PitAt, 0.f)).Y, GroundUnderLocal(Kit, Post, PitAt.X, PitAt.Y)), PitYaw);
		GunPit(Kit, Pit, PitRadius);
		// The trench: from in front of the pillbox's door to the pit's way in, a wall either side.
		const FVector2D Door = PillboxAt + FVector2D(0.f, PillboxRadius * 0.866f + 60.f);
		const FVector2D PitWay = PitAt - Way * (PitRadius + 60.f);
		const FVector2D Across(-Way.Y, Way.X);
		for (const float Side : { -1.f, 1.f })
		{
			LowWall(Kit, Post, Door + Across * (Side * 110.f) + Way * 60.f, PitWay + Across * (Side * 110.f), 125.f, 30.f, EMapSurface::Concrete);
		}
		Kit.Loot(Box.World(FVector(-120.f, -60.f, 0.f)), ELootTier::Good, Random, ELootTheme::Military);
		Kit.Loot(Pit.World(FVector(-160.f, 120.f, 0.f)), ELootTier::Medium, Random, ELootTheme::Military);
		// The way to the door from the open ground: the 2 m gap between the pillbox's corner and the start of the trench's
		// north-east wall (the trench walls close the door in on its other sides).
		const FVector2D Corner = PillboxAt + FVector2D(PillboxRadius * 0.5f, PillboxRadius * 0.866f);
		const FVector2D WallStart = Door - Across * 110.f + Way * 60.f;
		const FVector2D Gap = (Corner + WallStart) * 0.5f;
		const FVector2D Out = FVector2D((WallStart - Corner).Y, -(WallStart - Corner).X).GetSafeNormal();
		Kit.Route(TEXT("Lookout Hill: in at the pillbox's door"), { Post.World(FVector(Gap + Out * 250.f, 0.f)), Post.World(FVector(Gap, 0.f)), Post.World(FVector(Door, 0.f)),
			Box.World(FVector(0.f, 0.f, 0.f)) });
		Kit.Route(TEXT("Lookout Hill: along the trench into the gun pit"), { Post.World(FVector(Door + Way * 80.f, 0.f)), Post.World(FVector(PitWay, 0.f)),
			Pit.World(FVector(-120.f, 0.f, 0.f)) });
		Kit.Footprint(FGeo::FromWorld2D(FVector2D(Box.World(FVector::ZeroVector))), FVector2D(PillboxRadius / 100.f), 0.f, ConcreteMark);
		Kit.Marks.AddDot(FGeo::FromWorld2D(FVector2D(Pit.World(FVector::ZeroVector))), PitRadius / 100.f, ConcreteMark);
		Kit.Reserve(Center, FVector2D(12.0, 11.0), 0.f, 0.5);
	}

	// ---------------------------------------------------------------------------------------------------------------
	// The timber camp on the north-east summit.

	/** A sawn log's radius and length (EMapMesh::Log, Log2, Pole, LogRound). */
	float LogRadius(EMapMesh Kind)
	{
		return Kind == EMapMesh::Log2 ? 22.f : (Kind == EMapMesh::Pole ? 10.f : (Kind == EMapMesh::LogRound ? 21.f : 19.f));
	}
	float LogLength(EMapMesh Kind)
	{
		return Kind == EMapMesh::Log2 ? 460.f : (Kind == EMapMesh::Pole ? 500.f : (Kind == EMapMesh::LogRound ? 46.f : 420.f));
	}

	/** A log of Kind at Local of Frame, its length along Direction (local), turned its own way about it, Scale long. */
	void PlaceLog(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapMesh Kind, const FVector& Local, const FVector& Direction, float Thick, float Long, FRandomStream& Random)
	{
		const FQuat Along = FQuat::FindBetweenNormals(FVector::ForwardVector, Direction.GetSafeNormal());
		const FQuat Roll(FVector::ForwardVector, Random.FRandRange(0.f, 2.f * PI));
		Kit.Mesh(Kind, FTransform(Frame.Rotation(Along * Roll), Frame.World(Local), FVector(Long, Thick, Thick)), EMapCollision::Block, EMapCull::Prop);
	}

	/**
	 * A pile of sawn logs of Kind along local X of Frame, on two thin logs laid across as bearers: Rows rows, Bottom
	 * logs in the lowest and one fewer in each row above, each row in the hollows of the one below; every log a little
	 * off its neighbours' line and turned its own way about its length, so no two cut ends read alike.
	 */
	void LogPile(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapMesh Kind, int32 Bottom, int32 Rows, FRandomStream& Random)
	{
		const float Radius = LogRadius(Kind);
		const float Length = LogLength(Kind);
		constexpr float BearerThick = 0.5f;
		const float BearerRadius = LogRadius(EMapMesh::Log) * BearerThick;
		const float Width = Bottom * Radius * 2.f;
		for (const float X : { -0.3f, 0.3f })
		{
			const FVector Across(Random.FRandRange(-0.06f, 0.06f), 1.f, 0.f);
			PlaceLog(Kit, Frame, EMapMesh::Log, FVector(X * Length, 0.f, BearerRadius * 0.7f), Across, BearerThick, (Width + 50.f) / LogLength(EMapMesh::Log), Random);
		}
		const float Base = BearerRadius * 1.7f + Radius;
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			const int32 Count = Bottom - Row;
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const FVector Local(Random.FRandRange(-22.f, 22.f), (Index - (Count - 1) * 0.5f) * Radius * 2.02f, Base + Row * Radius * 1.75f);
				// Butts and tops laid either way, as logs come off the trailer.
				PlaceLog(Kit, Frame, Kind, Local, FVector(Random.FRand() < 0.5f ? 1.f : -1.f, Random.FRandRange(-0.03f, 0.03f), 0.f), 1.f, Random.FRandRange(0.96f, 1.04f), Random);
			}
		}
		Kit.Marks.AddRect(FGeo::FromWorld2D(FVector2D(Frame.World(FVector::ZeroVector))), FVector2D(Length / 200.f, Width / 200.f), 90.f - static_cast<float>(Frame.Rotation().Rotator().Yaw),
			FLinearColor(0.55f, 0.42f, 0.28f));
	}

	/**
	 * A heap of the limbs trimmed off the felled pines at Frame, dragged together along its X: thin poles each of its own
	 * girth and length, lying roughly one way as they were thrown down, the first few on the ground and the rest low over
	 * them.
	 */
	void BrushPile(FIronveilMapKit& Kit, const FMapFrame& Frame, FRandomStream& Random)
	{
		constexpr int32 Limbs = 11;
		constexpr int32 OnGround = 5;
		for (int32 Limb = 0; Limb < Limbs; ++Limb)
		{
			const float Thick = Random.FRandRange(0.25f, 0.42f);
			const float Long = Random.FRandRange(0.34f, 0.62f);
			const float Turn = FMath::DegreesToRadians(Random.FRandRange(-32.f, 32.f));
			const bool bLow = Limb < OnGround;
			const float Lift = (Random.FRand() < 0.5f ? -1.f : 1.f) * (bLow ? Random.FRandRange(0.f, 0.03f) : Random.FRandRange(0.04f, 0.14f));
			const float Radius = LogRadius(EMapMesh::Pole) * Thick;
			const FVector Middle(Random.FRandRange(-70.f, 70.f), Random.FRandRange(-40.f, 40.f), Radius + (bLow ? 0.f : Random.FRandRange(1.4f, 2.6f) * Radius));
			PlaceLog(Kit, Frame, EMapMesh::Pole, Middle, FVector(FMath::Cos(Turn), FMath::Sin(Turn), Lift), Thick, Long, Random);
		}
		Kit.Marks.AddDot(FGeo::FromWorld2D(FVector2D(Frame.World(FVector::ZeroVector))), 1.2f, FLinearColor(0.5f, 0.4f, 0.28f));
	}

	/**
	 * The camp's shelter in Frame (local X along it, its open sides facing ±Y): four pine posts stood on end, log plates
	 * along the tops of its long sides and tie beams across its ends, a rusted tin roof, and a plank table between two
	 * log benches on short stumps.
	 */
	void CampShelter(FIronveilMapKit& Kit, const FMapFrame& Frame, FRandomStream& Random)
	{
		constexpr float Length = 520.f;
		constexpr float Span = 360.f;
		constexpr float Top = 255.f;
		const float PostRadius = LogRadius(EMapMesh::Log) * 0.6f;
		for (const float X : { -1.f, 1.f })
		{
			for (const float Y : { -1.f, 1.f })
			{
				// From 15 cm in the ground to the plates.
				const float Tall = Top + 15.f;
				PlaceLog(Kit, Frame, EMapMesh::Log, FVector(X * (Length * 0.5f - 15.f), Y * (Span * 0.5f - 15.f), Top - Tall * 0.5f), FVector::UpVector, 0.6f,
					Tall / LogLength(EMapMesh::Log), Random);
			}
		}
		// Poles for the plates and tie beams, near their own length, so their bark is not stretched.
		const float BeamRadius = LogRadius(EMapMesh::Pole);
		for (const float Y : { -1.f, 1.f })
		{
			PlaceLog(Kit, Frame, EMapMesh::Pole, FVector(0.f, Y * (Span * 0.5f - 15.f), Top - BeamRadius), FVector::ForwardVector, 1.f, (Length + 30.f) / LogLength(EMapMesh::Pole), Random);
		}
		for (const float X : { -1.f, 1.f })
		{
			PlaceLog(Kit, Frame, EMapMesh::Pole, FVector(X * (Length * 0.5f - 15.f), 0.f, Top - BeamRadius * 1.6f), FVector::RightVector, 1.f, (Span + 30.f) / LogLength(EMapMesh::Pole),
				Random);
		}
		PitchedRoof(Kit, Frame, Length, Span, Top, 24.f, EMapSurface::TinRust, EMapSurface::WoodDark, 12.f, false, false, false, false, EMapSurface::WoodDark, false);
		// The table, and a log bench either side on two short stumps.
		FurnitureTable(Kit, Frame.Child(FVector::ZeroVector, 0.f), 180.f, 80.f);
		constexpr float SeatStump = 0.6f;
		const float BenchRadius = LogRadius(EMapMesh::Log2) * 0.5f;
		for (const float Y : { -1.f, 1.f })
		{
			for (const float X : { -60.f, 60.f })
			{
				Kit.Mesh(EMapMesh::Stump, FTransform(Frame.Rotation(FQuat(FVector::UpVector, Random.FRandRange(0.f, 2.f * PI))), Frame.World(FVector(X, Y * 80.f, -4.f)),
					FVector(SeatStump, SeatStump, SeatStump)), EMapCollision::Block, EMapCull::Prop);
			}
			PlaceLog(Kit, Frame, EMapMesh::Log2, FVector(0.f, Y * 80.f, 48.f * SeatStump - 4.f + BenchRadius * 0.8f), FVector::ForwardVector, 0.5f, 170.f / LogLength(EMapMesh::Log2),
				Random);
		}
	}

	/**
	 * The timber camp on the north-east summit round Center (map metres), after the user's reference: a trodden yard on
	 * the summit's west shoulder with two piles of sawn pine logs on bearers, loose logs and a stack of crates; the
	 * stumps of the pines felled for them up the grassy slope behind; and on the summit's knoll, at Shelter, the timber
	 * shelter under a line of standing pines along the crest.
	 */
	void TimberCamp(FIronveilMapKit& Kit, const FVector2D& Center, const FVector2D& Shelter)
	{
		FRandomStream Random(16100);
		// The log track up from the main road is the map's alone: the showcase has no track.
		const bool bOnMap = Center.Equals(IronveilMapLayout::TimberCampCenter);
		const FMapFrame Yard = GroundFrame(Kit, Center);
		// Local X north, Y east (cm from the yard's middle), each piece on the ground under it.
		auto At = [&](float X, float Y, float Yaw)
		{
			const FVector World = Yard.World(FVector(X, Y, 0.f));
			return FMapFrame(FVector(World.X, World.Y, GroundUnderLocal(Kit, Yard, X, Y)), Yaw);
		};
		auto Ground = [&](float X, float Y) { return At(X, Y, 0.f).World(FVector::ZeroVector); };
		// The piles: the big one along the yard's west side, the smaller one across its north-east corner.
		const FMapFrame BigPile = At(-150.f, -550.f, 6.f);
		LogPile(Kit, BigPile, EMapMesh::Log, 6, 4, Random);
		const FMapFrame SmallPile = At(300.f, 400.f, 78.f);
		LogPile(Kit, SmallPile, EMapMesh::Log2, 5, 3, Random);
		// Loose logs dragged down from the slope, not yet stacked, on the yard's level ground (the bank up to the shelter
		// would leave a log's end in the air).
		for (const FVector& Loose : { FVector(-480.f, 280.f, 25.f), FVector(450.f, -520.f, -30.f), FVector(-450.f, 700.f, 100.f) })
		{
			const FMapFrame Here = At(Loose.X, Loose.Y, Loose.Z);
			const EMapMesh Kind = Loose.Z > 0.f ? EMapMesh::Log2 : EMapMesh::Log;
			PlaceLog(Kit, Here, Kind, FVector(0.f, 0.f, LogRadius(Kind) - 4.f), FVector::ForwardVector, 1.f, 1.f, Random);
		}
		FurnitureCrates(Kit, At(-720.f, 60.f, 14.f));
		// Sawn rounds: a chopping block with two more stood by it, and one left lying.
		for (const FVector& Round : { FVector(820.f, 520.f, 0.f), FVector(880.f, 600.f, 0.f), FVector(760.f, 610.f, 0.f) })
		{
			PlaceLog(Kit, At(Round.X, Round.Y, 0.f), EMapMesh::LogRound, FVector(0.f, 0.f, 23.f), FVector::UpVector, 1.f, 1.f, Random);
		}
		PlaceLog(Kit, At(700.f, 480.f, 30.f), EMapMesh::LogRound, FVector(0.f, 0.f, LogRadius(EMapMesh::LogRound) - 3.f), FVector::ForwardVector, 1.f, 1.f, Random);
		// The stumps of the felled pines up the slope between the yard and the knoll, each its own size and turn.
		const FVector2D Stumps[] = { { 450.f, 950.f }, { 900.f, 260.f }, { 1150.f, 900.f }, { 650.f, 1450.f }, { 1250.f, 300.f }, { 1700.f, 900.f }, { 150.f, 1350.f },
			{ 1900.f, 1500.f }, { 1100.f, 2050.f }, { -250.f, 950.f }, { 1500.f, 2300.f } };
		for (const FVector2D& Stump : Stumps)
		{
			const float Size = Random.FRandRange(0.85f, 1.3f);
			Kit.Mesh(EMapMesh::Stump, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Ground(Stump.X, Stump.Y) - FVector(0.f, 0.f, 4.f), FVector(Size)), EMapCollision::Block,
				EMapCull::Prop);
		}
		// The limbs trimmed off them, heaped where they fell, clear of the way up to the shelter; and two more stumps
		// where the log track was cut through to the yard. Their own stream, so the rest of the camp keeps its draws.
		{
			FRandomStream Trimmed(16110);
			for (const FVector2D& Heap : { FVector2D(1750.f, 1150.f), FVector2D(450.f, 1950.f) })
			{
				BrushPile(Kit, At(Heap.X, Heap.Y, Trimmed.FRandRange(0.f, 360.f)), Trimmed);
			}
			// The firewood split off the rounds, stacked by the chopping block.
			Kit.Mesh(EMapMesh::WoodStack, At(1000.f, 400.f, 20.f).Transform, EMapCollision::Block, EMapCull::Prop);
			// The track's stumps stand west of the yard, outside the showcase's slot, so only the map has them.
			if (bOnMap)
			{
				for (const FVector2D& Stump : { FVector2D(300.f, -1800.f), FVector2D(-800.f, -3800.f) })
				{
					const FVector Foot = Ground(Stump.X, Stump.Y) - FVector(0.f, 0.f, 4.f);
					Kit.Mesh(EMapMesh::Stump, FTransform(FRotator(0.f, Trimmed.FRandRange(0.f, 360.f), 0.f), Foot, FVector(Trimmed.FRandRange(0.9f, 1.2f))),
						EMapCollision::Block, EMapCull::Prop);
					Kit.Reserve(FGeo::FromWorld2D(FVector2D(Foot)), FVector2D(0.5, 0.5), 0.f, 0.5);
				}
			}
		}
		// The shelter on the knoll, its open side toward the yard.
		const FVector2D ShelterLocal = FVector2D(Shelter.Y - Center.Y, Shelter.X - Center.X) * 100.0;
		const float ToYard = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(-ShelterLocal.Y, -ShelterLocal.X)));
		const float HutYaw = ToYard + 90.f;
		const FMapFrame Hut = At(static_cast<float>(ShelterLocal.X), static_cast<float>(ShelterLocal.Y), HutYaw);
		CampShelter(Kit, Hut, Random);
		Kit.Footprint(Shelter, FVector2D(3.0, 2.3), HutYaw, FLinearColor(0.55f, 0.36f, 0.24f));
		// The pines left standing along the crest behind it.
		const FVector2D Pines[] = { { 2250.f, 2150.f }, { 2750.f, 1700.f }, { 3150.f, 1150.f }, { 1700.f, 2650.f }, { 2550.f, 2700.f }, { 300.f, 2550.f } };
		for (const FVector2D& Pine : Pines)
		{
			const FVector Foot = Ground(Pine.X, Pine.Y) - FVector(0.f, 0.f, 15.f);
			Kit.Mesh(EMapMesh::Pine, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Foot, FVector(Random.FRandRange(0.95f, 1.12f))), EMapCollision::Block, EMapCull::Tree);
			Kit.Marks.AddDot(FGeo::FromWorld2D(FVector2D(Foot)), 4.f, FLinearColor(0.36f, 0.5f, 0.32f));
		}
		// Loot by the piles, the crates and in the shelter. The yard is not dead level, so each pile's loot sits on the
		// ground under it, not at the height of the pile's middle.
		auto GroundUnder = [&](const FVector& World) { return Kit.Geography.GroundAt(FGeo::FromWorld2D(FVector2D(World))); };
		Kit.Loot(GroundUnder(BigPile.World(FVector(0.f, 260.f, 0.f))), ELootTier::Medium, Random);
		Kit.Loot(GroundUnder(SmallPile.World(FVector(0.f, -230.f, 0.f))), ELootTier::Basic, Random);
		Kit.Loot(Ground(-560.f, 40.f), ELootTier::Basic, Random);
		Kit.Loot(Hut.World(FVector(-180.f, 0.f, 0.f)), ELootTier::Medium, Random);
		// The walks: from the yard up the slope into the shelter, and along the yard between the piles.
		Kit.Route(TEXT("Timber Camp: from the yard up the slope into the shelter"), { Ground(0.f, 0.f), Ground(-60.f, 720.f), Ground(800.f, 900.f), Hut.World(FVector(0.f, -330.f, 0.f)),
			Hut.World(FVector(-180.f, 0.f, 0.f)) });
		Kit.Route(TEXT("Timber Camp: along the yard between the log piles"), { Ground(-450.f, -120.f), Ground(-100.f, -150.f), Ground(150.f, -20.f), Ground(650.f, -20.f) });
		// On the map, up its log track from the main road, along both reaches across the slope, to where it ends in the
		// yard by the big pile.
		if (bOnMap)
		{
			Kit.Route(TEXT("Timber Camp: up the log track from the main road into the yard"), { Kit.Geography.GroundAt(FVector2D(1150.5, 1028.2)),
				Kit.Geography.GroundAt(FVector2D(1165.0, 1036.0)), Kit.Geography.GroundAt(FVector2D(1189.0, 1046.0)), Kit.Geography.GroundAt(FVector2D(1207.0, 1031.0)),
				Ground(-100.f, -900.f) });
		}
		// The yard and the slope stay clear of the woods and the open ground's cover; the crest's pines are the camp's own.
		Kit.Reserve(Center + FVector2D(10.0, 12.0), FVector2D(19.0, 20.0), 0.f, 0.5);
	}

	/**
	 * The dry hillside (the user's reference photo_3): the Lookout spur's sun-facing south flank, from above the ring
	 * road's arc up to the crest east of the gun post (IronveilMapLayout::DryHillsideCenter). Its straw-burnt grass and
	 * its pale worn earth come from the terrain and grass materials and the ground's weights; here, the bedrock showing
	 * through the turf in low pale slabs, boulders lodged down the slope in ones and twos with a big one on the brow, and
	 * groups of broad trees along the crest with open gaps between: the skyline anyone on the road below sees, and cover
	 * over it. The map's scattered trees keep off the slope (IronveilMapPlaces). Loot by the brow's boulder and under the
	 * crest's trees; a walk up from the road to the crest.
	 */
	void DryHillside(FIronveilMapKit& Kit)
	{
		FRandomStream Random(16300);
		const FIronveilMapGeography& Geo = Kit.Geography;
		const FLinearColor StoneMark(0.62f, 0.6f, 0.55f);
		// The turn that stands a thing's up square to the ground at P (world X runs north, world Y east).
		auto Tilt = [&Geo](const FVector2D& P)
		{
			const double North = (Geo.HeightAt(P + FVector2D(0.0, 1.0)) - Geo.HeightAt(P - FVector2D(0.0, 1.0))) / 200.0;
			const double East = (Geo.HeightAt(P + FVector2D(1.0, 0.0)) - Geo.HeightAt(P - FVector2D(1.0, 0.0))) / 200.0;
			return FQuat::FindBetweenNormals(FVector::UpVector, FVector(-North, -East, 1.0).GetSafeNormal());
		};
		auto Open = [&](const FVector2D& P, double Room) { return Kit.IsFree(P, Room) && Geo.RoadDistance(P) > 8.0; };
		// Bedrock breaking through the turf: two or three low slabs together, lying with the slope and a hand's height
		// proud of it, their bedded edges showing.
		const FVector2D Outcrops[] = { { 884.0, 497.0 }, { 902.0, 481.0 }, { 916.0, 506.0 }, { 931.0, 490.0 }, { 948.0, 501.0 }, { 959.0, 483.0 }, { 973.0, 508.0 },
			{ 925.0, 466.0 }, { 941.0, 519.0 }, { 896.0, 520.0 } };
		for (const FVector2D& Outcrop : Outcrops)
		{
			const FVector2D Middle = Outcrop + FVector2D(Random.FRandRange(-2.0, 2.0), Random.FRandRange(-2.0, 2.0));
			if (!Open(Middle, 2.5))
			{
				continue;
			}
			const float Grain = Random.FRandRange(0.f, 360.f);
			const int32 Count = Random.RandRange(2, 3);
			for (int32 Slab = 0; Slab < Count; ++Slab)
			{
				// Split along the bedrock's grain: one way, a metre or so apart.
				const double Along = (Slab - (Count - 1) * 0.5) * Random.FRandRange(1.1, 1.6);
				const FVector2D P = Middle + FVector2D(FMath::Sin(FMath::DegreesToRadians(Grain)), FMath::Cos(FMath::DegreesToRadians(Grain))) * Along
					+ FVector2D(Random.FRandRange(-0.4, 0.4), Random.FRandRange(-0.4, 0.4));
				const FQuat Turn = Tilt(P) * FQuat(FVector::UpVector, FMath::DegreesToRadians(Grain + Random.FRandRange(-20.f, 20.f)));
				const FVector Scale(Random.FRandRange(0.9f, 1.4f), Random.FRandRange(0.75f, 1.1f), Random.FRandRange(0.38f, 0.5f));
				Kit.Mesh(EMapMesh::RockSlab, FTransform(Turn, Geo.GroundAt(P, -14.f), Scale), EMapCollision::Block, EMapCull::Prop);
			}
			Kit.Marks.AddDot(Middle, 1.8f, StoneMark);
			Kit.Reserve(Middle, FVector2D(2.5), 0.f, 0.3);
		}
		// Boulders lodged down the slope, sunk deep into it, a smaller one beside some.
		const FVector2D Boulders[] = { { 892.0, 509.0 }, { 938.0, 477.0 }, { 963.0, 521.0 }, { 909.0, 462.0 }, { 981.0, 492.0 }, { 921.0, 528.0 } };
		const EMapMesh Shapes[] = { EMapMesh::Rock, EMapMesh::RockTall, EMapMesh::Rock };
		for (const FVector2D& Boulder : Boulders)
		{
			if (!Open(Boulder, 3.0))
			{
				continue;
			}
			const int32 Stones = Random.FRand() < 0.5f ? 2 : 1;
			for (int32 Stone = 0; Stone < Stones; ++Stone)
			{
				const double Angle = Random.FRandRange(0.0, 2.0 * UE_DOUBLE_PI);
				const FVector2D Spot = Boulder + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * (Stone == 0 ? 0.0 : Random.FRandRange(2.4, 3.2));
				const float Scale = Stone == 0 ? Random.FRandRange(1.1f, 1.6f) : Random.FRandRange(0.5f, 0.75f);
				Kit.Mesh(Shapes[Random.RandRange(0, 2)], FTransform(FRotator(Random.FRandRange(-12.f, 12.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-10.f, 10.f)),
					Geo.GroundAt(Spot, -35.f * Scale), FVector(Scale, Scale * Random.FRandRange(0.8f, 1.1f), Scale * Random.FRandRange(0.75f, 1.f))), EMapCollision::Block,
					Scale >= 1.f ? EMapCull::Building : EMapCull::Prop);
				Kit.Marks.AddDot(Spot, 1.1f * Scale, StoneMark);
			}
			Kit.Reserve(Boulder, FVector2D(3.0), 0.f, 0.5);
		}
		// The big boulder on the brow, tipped toward the slope.
		const FVector2D Brow(946.0, 536.0);
		Kit.Mesh(EMapMesh::RockTall, FTransform(FRotator(-8.f, 205.f, 4.f), Geo.GroundAt(Brow, -40.f), FVector(1.7f, 1.5f, 1.45f)), EMapCollision::Block, EMapCull::Building);
		Kit.Marks.AddDot(Brow, 2.2f, StoneMark);
		Kit.Reserve(Brow, FVector2D(3.0), 0.f, 0.5);
		// The crest's trees, in three or four groups along the brow with open gaps between: one to three trees in each a
		// few metres apart, a crown or two bigger than the rest, their trunks on the brow or just behind it, so from the
		// road they stand on the skyline. Most of their cover stays behind the brow.
		const EMapMesh Kinds[] = { EMapMesh::TreeBroad, EMapMesh::TreeRain2, EMapMesh::TreeBroad2, EMapMesh::TreeRain };
		TArray<FVector2D> Crest;
		for (double GroupX = 878.0 + Random.FRandRange(0.0, 6.0); GroupX < 978.0;)
		{
			const int32 Members = Random.RandRange(1, 3);
			double X = GroupX;
			for (int32 Member = 0; Member < Members && X < 984.0; ++Member, X += Random.FRandRange(7.6, 10.0))
			{
				// The brow climbs a little toward the east.
				const FVector2D P(X, 533.0 + (X - 874.0) * 0.07 + Random.FRandRange(-4.0, 4.0));
				const EMapMesh Kind = Kinds[Random.RandRange(0, 3)];
				const float Scale = Random.FRandRange(0.8f, 1.25f);
				const double Crown = IronveilMapFoliage::CrownRadius(Kind) * Scale;
				if (!Open(P, 1.5) || !Kit.ClearOfStructures(P, Crown * 0.8) || !Kit.HasRoomForTree(P, Crown))
				{
					continue;
				}
				Kit.Mesh(Kind, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Geo.GroundAt(P, -15.f), FVector(Scale)), EMapCollision::Block, EMapCull::Tree, nullptr,
					true);
				Kit.Marks.AddDot(P, static_cast<float>(Crown * 0.8), FLinearColor(0.36f, 0.5f, 0.32f));
				Kit.Reserve(P, FVector2D(1.0), 0.f, 1.0);
				Crest.Add(P);
			}
			GroupX = X + Random.FRandRange(20.0, 30.0);
		}
		// Loot by the brow's boulder and under two of the crest's trees.
		Kit.Loot(Geo.GroundAt(Brow + FVector2D(-1.2, -2.6)), ELootTier::Medium, Random);
		for (int32 Index = 1; Index < Crest.Num(); Index += FMath::Max(1, Crest.Num() / 2))
		{
			Kit.Loot(Geo.GroundAt(Crest[Index] + FVector2D(1.4, -1.6)), ELootTier::Basic, Random);
		}
		// The walk: off the ring road, up the slope between the slabs and boulders to the brow.
		Kit.Route(TEXT("Lookout Hill: up the dry south slope from the ring road to the crest"), { Geo.GroundAt(FVector2D(912.0, 393.0)), Geo.GroundAt(FVector2D(915.0, 440.0)),
			Geo.GroundAt(FVector2D(919.0, 480.0)), Geo.GroundAt(FVector2D(927.0, 512.0)), Geo.GroundAt(Brow + FVector2D(-4.0, -3.0)) });
	}
}

void IronveilMapHilltops::Build(FIronveilMapKit& Kit)
{
	using namespace IronveilMapHilltopsDetail;
	RelayStation(Kit, IronveilMapLayout::SignalHillCenter);
	GunPost(Kit, IronveilMapLayout::LookoutHillCenter);
	TimberCamp(Kit, IronveilMapLayout::TimberCampCenter, IronveilMapLayout::TimberCampShelter);
	DryHillside(Kit);
	UE_LOG(LogIronveilContent, Display, TEXT("Hilltops: the relay station on Signal Hill (%.1f m up), the gun post on Lookout Hill (%.1f m up), the timber camp's yard and shelter (%.1f m, %.1f m up)."),
		Kit.Geography.HeightAt(IronveilMapLayout::SignalHillCenter) / 100.f, Kit.Geography.HeightAt(IronveilMapLayout::LookoutHillCenter) / 100.f,
		Kit.Geography.HeightAt(IronveilMapLayout::TimberCampCenter) / 100.f, Kit.Geography.HeightAt(IronveilMapLayout::TimberCampShelter) / 100.f);
}

void IronveilMapHilltops::AddPlaces(TArray<FIronveilMapPlace>& Places)
{
	struct FEntry { const TCHAR* Name; FVector2D Center; double Radius; bool bMajor; };
	const FEntry Entries[] = {
		{ TEXT("Signal Hill"), IronveilMapLayout::SignalHillCenter, 60.0, true },
		{ TEXT("Lookout Hill"), IronveilMapLayout::LookoutHillCenter, 50.0, true },
		{ TEXT("Timber Camp"), IronveilMapLayout::TimberCampCenter + FVector2D(10.0, 12.0), 28.0, false },
	};
	for (const FEntry& Entry : Entries)
	{
		FIronveilMapPlace& Place = Places.AddDefaulted_GetRef();
		Place.Name = FText::FromString(Entry.Name);
		Place.Location = FIronveilMapGeography::MapToWorld2D(Entry.Center);
		Place.Radius = static_cast<float>(Entry.Radius * 100.0);
		Place.bMajor = Entry.bMajor;
	}
}

void IronveilMapHilltops::AddShowcaseItems(FIronveilShowcaseList& Out)
{
	using namespace IronveilMapHilltopsDetail;
	Out.Add({ TEXT("Landmarks"), TEXT("Relay station (Signal Hill)"), FVector2D(48.0, 38.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { RelayStation(Kit, Center); } });
	Out.Add({ TEXT("Landmarks"), TEXT("Gun post (Lookout Hill)"), FVector2D(26.0, 24.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { GunPost(Kit, Center); } });
	Out.Add({ TEXT("Landmarks"), TEXT("Timber camp (north-east summit)"), FVector2D(40.0, 42.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		// The camp reaches from its yard up to the pines on the crest: its middle 10 m east and 12 m north of the yard's.
		const FVector2D Yard = Center - FVector2D(10.0, 12.0);
		TimberCamp(Kit, Yard, Yard + (IronveilMapLayout::TimberCampShelter - IronveilMapLayout::TimberCampCenter));
	} });
	Out.Add({ TEXT("Props"), TEXT("Log pile"), FVector2D(6.0, 4.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(16200);
		LogPile(Kit, GroundFrame(Kit, Center), EMapMesh::Log, 6, 4, Random);
	} });
	Out.Add({ TEXT("Props"), TEXT("Tree stump"), FVector2D(2.0, 2.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Kit.Mesh(EMapMesh::Stump, FTransform(Kit.Geography.GroundAt(Center, -4.f)), EMapCollision::Block, EMapCull::Prop);
	} });
	Out.Add({ TEXT("Props"), TEXT("Satellite dish"), FVector2D(7.0, 7.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { Dish(Kit, GroundFrame(Kit, Center)); } });
	Out.Add({ TEXT("Props"), TEXT("Cable drum"), FVector2D(3.0, 3.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { CableDrum(Kit, GroundFrame(Kit, Center)); } });
	Out.Add({ TEXT("Props"), TEXT("Fuel tank on saddles"), FVector2D(5.0, 3.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { FuelTank(Kit, GroundFrame(Kit, Center)); } });
}
