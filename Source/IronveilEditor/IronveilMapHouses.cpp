#include "IronveilMapHouses.h"
#include "IronveilMapShowcase.h"

#include "IronveilMapGeography.h"

namespace
{
	using FGeo = FIronveilMapGeography;
	using namespace IronveilMapBuild;

	const FLinearColor TileMark(0.62f, 0.3f, 0.22f);
	const FLinearColor SlateMark(0.3f, 0.32f, 0.36f);

	const EMapSurface Plasters[] = { EMapSurface::PlasterWhite, EMapSurface::PlasterCream, EMapSurface::PlasterOchre, EMapSurface::PlasterPink, EMapSurface::PlasterTerracotta };
	const EMapSurface Shutters[] = { EMapSurface::PaintGreen, EMapSurface::PaintBlue, EMapSurface::WoodDark, EMapSurface::PaintWhite };

	template <typename T, SIZE_T N>
	T Pick(FRandomStream& Random, const T (&Options)[N])
	{
		return Options[Random.RandRange(0, static_cast<int32>(N) - 1)];
	}

	/** A point LocalX cm along the house's width and LocalY cm toward its back, from Center (metres). */
	FVector2D Offset(const FVector2D& Center, float Yaw, float LocalX, float LocalY)
	{
		const double Radians = FMath::DegreesToRadians(Yaw);
		const FVector2D AxisX(FMath::Sin(Radians), FMath::Cos(Radians));
		const FVector2D AxisY(AxisX.Y, -AxisX.X);
		return Center + AxisX * (LocalX / 100.0) + AxisY * (LocalY / 100.0);
	}

	/** The frame a building of this footprint stands in: its ground floor level, as IronveilMapBuild::Building finds it. */
	FMapFrame FloorFrame(const FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, float Width, float Depth)
	{
		float Lowest = 0.f;
		const float Floor0 = GroundUnder(Kit, Center, Yaw, Width, Depth, Lowest) + 25.f;
		const FVector2D World = FGeo::ToWorld2D(Center);
		return FMapFrame(FVector(World.X, World.Y, Floor0), Yaw);
	}

	FBuildingSpec BaseSpec(const FVector2D& Center, float Yaw, float Width, float Depth, int32 Floors, ELootTier Loot, int32 Seed)
	{
		FBuildingSpec Spec;
		Spec.Center = Center;
		Spec.Yaw = Yaw;
		Spec.Width = Width;
		Spec.Depth = Depth;
		Spec.Floors = Floors;
		Spec.FloorHeight = 300.f;
		Spec.Trim = EMapSurface::Trim;
		Spec.FloorLook = EMapSurface::Stone;
		Spec.RoofKind = FBuildingSpec::ERoof::Gable;
		Spec.Loot = Loot;
		Spec.Seed = Seed;
		// A paved landing at the foot of the steps, running on to a street close in front: stone flags unless the
		// design says otherwise.
		Spec.Frontage = FBuildingSpec::EFrontage::Landing;
		Spec.FrontageLook = EMapSurface::Stone;
		return Spec;
	}

	/** Garden walls are only built while this is on (IronveilMapHouses::Build's bGarden). */
	bool GGardenWanted = true;

	/**
	 * A low wall round the front garden: along the front, Depth cm out, and back along both sides to the house, with
	 * the gate opposite the door, a second gap in the front by one corner and a gap in one side, so the garden is never a
	 * pen with one way in. Knee to waist high, so it is cover to crouch behind and easy to vault.
	 */
	void FrontGarden(FIronveilMapKit& Kit, const FMapFrame& Frame, float Width, float Depth, float GardenDepth, float DoorX, EMapSurface Look, float Height)
	{
		if (!GGardenWanted)
		{
			return;
		}
		const float HalfW = Width * 0.5f + 100.f;
		const float FrontY = -Depth * 0.5f - GardenDepth;
		const float CornerGap = DoorX > 0.f ? 160.f : 2.f * HalfW - 160.f;
		Wall(Kit, Frame, Look, Look, -HalfW, 2.f * HalfW, FrontY, -45.f, Height + 20.f, { { DoorX + HalfW, 150.f, 0.f, Height + 20.f, false }, { CornerGap, 120.f, 0.f, Height + 20.f, false } },
			-1.f, 12.f);
		// In through the gate from the street.
		auto Ground = [&](float Y)
		{
			const FVector World = Frame.World(FVector(DoorX, Y, 0.f));
			return FVector(World.X, World.Y, Kit.Geography.HeightAt(FIronveilMapGeography::FromWorld2D(FVector2D(World))));
		};
		Kit.Route(FString::Printf(TEXT("Garden gate (%.0f, %.0f)"), FIronveilMapGeography::FromWorld2D(FVector2D(Frame.World(FVector::ZeroVector))).X,
			FIronveilMapGeography::FromWorld2D(FVector2D(Frame.World(FVector::ZeroVector))).Y), { Ground(FrontY - 150.f), Ground(FrontY + 120.f) });
		const FMapFrame Side = Frame.Child(FVector::ZeroVector, 90.f);
		// Turned 90 degrees the side runs along the building's depth (from the front, -Y, back to the house).
		Wall(Kit, Side, Look, Look, FrontY, GardenDepth, HalfW, -45.f, Height + 20.f, { { GardenDepth * 0.55f, 140.f, 0.f, Height + 20.f, false } }, 1.f, 12.f);
		Wall(Kit, Side, Look, Look, FrontY, GardenDepth, -HalfW, -45.f, Height + 20.f, {}, -1.f, 12.f);
	}

	void Cottage(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		// The cottage stands at the back of its garden: the house's middle is 2 m behind the footprint's.
		const FVector2D House = Offset(Center, Yaw, 0.f, 200.f);
		FBuildingSpec Spec = BaseSpec(House, Yaw, 800.f, 650.f, 1, Loot, Seed);
		Spec.FloorHeight = 310.f;
		Spec.Wall = Pick(Random, { EMapSurface::PlasterWhite, EMapSurface::PlasterCream, EMapSurface::Stone });
		Spec.Roof = EMapSurface::RoofTile;
		Spec.RoofPitch = 42.f;
		Spec.Chimneys = 1;
		Spec.bShutters = true;
		Spec.ShutterLook = Pick(Random, Shutters);
		Spec.bDoorCanopy = true;
		Spec.DoorAt = 0.4f;
		Spec.MapColor = TileMark;
		// Flagstones from the steps through the garden gate.
		if (GGardenWanted)
		{
			Spec.Frontage = FBuildingSpec::EFrontage::Path;
			Spec.FrontageDepth = 415.f;
		}
		Spec.FrontageLook = EMapSurface::Stone;
		Building(Kit, Spec);
		FrontGarden(Kit, FloorFrame(Kit, House, Yaw, Spec.Width, Spec.Depth), Spec.Width, Spec.Depth, 400.f, Spec.Width * (Spec.DoorAt - 0.5f), EMapSurface::Stone, 75.f);
	}

	void Farmhouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Spec = BaseSpec(Center, Yaw, 1500.f, 700.f, 1, Loot, Seed);
		Spec.FloorHeight = 330.f;
		Spec.Wall = EMapSurface::Stone;
		Spec.Roof = EMapSurface::RoofSlate;
		Spec.RoofPitch = 44.f;
		Spec.Chimneys = 2;
		Spec.bShutters = true;
		Spec.ShutterLook = Pick(Random, { EMapSurface::WoodDark, EMapSurface::PaintGreen });
		Spec.DoorAt = 0.4f;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = SlateMark;
		Spec.FrontageLook = EMapSurface::Stone;
		Building(Kit, Spec);
	}

	void FamilyHouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		const FVector2D House = Offset(Center, Yaw, 0.f, 175.f);
		FBuildingSpec Spec = BaseSpec(House, Yaw, 1200.f, 900.f, 2, Loot, Seed);
		Spec.FrontageLook = EMapSurface::BrickOld;
		Spec.Wall = Pick(Random, Plasters);
		Spec.Roof = Random.FRand() < 0.7f ? EMapSurface::RoofTile : EMapSurface::RoofSlate;
		Spec.RoofPitch = 38.f;
		Spec.Chimneys = 1;
		Spec.bShutters = Random.FRand() < 0.5f;
		Spec.ShutterLook = Pick(Random, Shutters);
		Spec.bDoorCanopy = true;
		// The front door in the middle of the front of the stair's room, the west one of its two (the garden gate on
		// its line).
		Spec.DoorAt = 0.26f;
		Spec.MapColor = Spec.Roof == EMapSurface::RoofTile ? TileMark : SlateMark;
		// Paving from the steps through the garden gate.
		if (GGardenWanted)
		{
			Spec.Frontage = FBuildingSpec::EFrontage::Path;
			Spec.FrontageDepth = 365.f;
		}
		Building(Kit, Spec);
		FrontGarden(Kit, FloorFrame(Kit, House, Yaw, Spec.Width, Spec.Depth), Spec.Width, Spec.Depth, 350.f, Spec.Width * (Spec.DoorAt - 0.5f), EMapSurface::BrickOld, 70.f);
	}

	void Townhouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Spec = BaseSpec(Center, Yaw, 760.f, 1100.f, 2, Loot, Seed);
		Spec.Wall = Pick(Random, Plasters);
		Spec.Roof = EMapSurface::RoofTile;
		Spec.RoofPitch = 45.f;
		Spec.bRidgeAlongDepth = true;
		// One balcony, on the upper floor in the middle of the front.
		Spec.bBalconies = true;
		Spec.bSingleMiddleBalcony = true;
		// A narrow town house: the stair down one side, one room a floor.
		Spec.Plan = FBuildingSpec::EPlan::SideHall;
		Spec.bShutters = Random.FRand() < 0.6f;
		Spec.ShutterLook = Pick(Random, Shutters);
		Spec.bShopFront = Random.FRand() < 0.3f;
		Spec.DoorAt = 0.5f;
		Spec.LootSpotsPerFloor = 1;
		Spec.MapColor = TileMark;
		Building(Kit, Spec);
	}

	void Apartments(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Spec = BaseSpec(Center, Yaw, 1800.f, 1100.f, 2, Loot, Seed);
		Spec.FrontageLook = EMapSurface::Concrete;
		Spec.FloorHeight = 310.f;
		Spec.Wall = Pick(Random, { EMapSurface::PlasterWhite, EMapSurface::PlasterCream, EMapSurface::BrickRed });
		Spec.Trim = EMapSurface::Concrete;
		Spec.Roof = EMapSurface::Concrete;
		Spec.FloorLook = EMapSurface::Concrete;
		Spec.RoofKind = FBuildingSpec::ERoof::Flat;
		Spec.bRoofAccess = true;
		Spec.bBalconies = true;
		Spec.DoorAt = 0.5f;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = FLinearColor(0.7f, 0.69f, 0.66f);
		Building(Kit, Spec);
	}

	void Bungalow(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		constexpr float W = 1300.f;
		constexpr float D = 900.f;
		constexpr float Veranda = 250.f;
		const FVector2D House = Offset(Center, Yaw, 0.f, Veranda * 0.5f);
		FBuildingSpec Spec = BaseSpec(House, Yaw, W, D, 1, Loot, Seed);
		// A red brick path, laid flat the way village paths are across the delta.
		Spec.FrontageLook = EMapSurface::BrickRed;
		Spec.Wall = Pick(Random, { EMapSurface::PlasterWhite, EMapSurface::PlasterCream, EMapSurface::PlasterOchre });
		Spec.Trim = EMapSurface::WoodDark;
		Spec.Roof = EMapSurface::RoofTile;
		Spec.RoofPitch = 22.f;
		Spec.Chimneys = 1;
		Spec.DoorAt = 0.5f;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = TileMark;
		Spec.Porch = Veranda;
		Spec.Label = TEXT("Bungalow");
		Building(Kit, Spec);
		// The veranda: a timber deck along the front, posts, and its own shallow roof from the wall's top.
		const FMapFrame Frame = FloorFrame(Kit, House, Yaw, W, D);
		Kit.Box(Frame, EMapSurface::Wood, FVector(0.f, -D * 0.5f - Veranda * 0.5f, -8.f), FVector(W, Veranda, 16.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		// Posts at the ends, between, and well clear either side of the steps (none in front of the door).
		for (const float X : { -W * 0.5f + 40.f, -W * 0.28f, -165.f, 165.f, W * 0.28f, W * 0.5f - 40.f })
		{
			Kit.Box(Frame, EMapSurface::WoodDark, FVector(X, -D * 0.5f - Veranda + 20.f, 130.f), FVector(16.f, 16.f, 260.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		const float Slope = FMath::DegreesToRadians(12.f);
		Kit.Box(Frame, RoofLookAlong(EMapSurface::RoofTile, Frame), FVector(0.f, -D * 0.5f - Veranda * 0.5f + 10.f, 278.f), FVector(W + 60.f, Veranda / FMath::Cos(Slope) + 40.f, 10.f),
			FQuat(FVector::ForwardVector, Slope), EMapCollision::Block, EMapCull::Building);
		// The veranda is open along its front, low enough to step on to anywhere, the steps at the door.
	}

	void Villa(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		const EMapSurface Walls = Pick(Random, { EMapSurface::PlasterWhite, EMapSurface::PlasterCream });
		const EMapSurface Shutter = Pick(Random, { EMapSurface::PaintBlue, EMapSurface::PaintGreen });
		FBuildingSpec Main = BaseSpec(Center, Yaw, 1100.f, 1000.f, 2, Loot, Seed);
		Main.FrontageLook = EMapSurface::Cobble;
		Main.Wall = Walls;
		Main.Roof = EMapSurface::RoofSlate;
		Main.RoofPitch = 35.f;
		Main.Chimneys = 2;
		Main.bShutters = true;
		Main.ShutterLook = Shutter;
		Main.bDoorCanopy = true;
		// The front door in the middle of the front of the stair's room, the west one of its two (the terrace wall open
		// on its line).
		Main.DoorAt = 0.26f;
		Main.LootSpotsPerFloor = 2;
		Main.MapColor = SlateMark;
		Building(Kit, Main);
		// A stone terrace wall across the front of the house, open at the steps.
		const FMapFrame Frame = FloorFrame(Kit, Main.Center, Yaw, Main.Width, Main.Depth);
		Wall(Kit, Frame, EMapSurface::Stone, EMapSurface::Stone, -Main.Width * 0.5f, Main.Width, -Main.Depth * 0.5f - 300.f, -45.f, 115.f, { { Main.Width * Main.DoorAt, 180.f, 0.f, 115.f, false } }, -1.f, 30.f);
	}

	void CornerShop(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Spec = BaseSpec(Offset(Center, Yaw, 0.f, 80.f), Yaw, 1200.f, 900.f, 2, Loot, Seed);
		Spec.FrontageLook = EMapSurface::Concrete;
		Spec.FloorHeight = 320.f;
		Spec.Wall = Pick(Random, { EMapSurface::BrickRed, EMapSurface::PlasterOchre, EMapSurface::PlasterCream });
		Spec.Roof = EMapSurface::RoofTile;
		Spec.RoofPitch = 32.f;
		Spec.Chimneys = 1;
		Spec.bShopFront = true;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = TileMark;
		Building(Kit, Spec);
		// A striped awning over the shop window.
		const FMapFrame Frame = FloorFrame(Kit, Spec.Center, Yaw, Spec.Width, Spec.Depth);
		const EMapSurface Canvas = Pick(Random, { EMapSurface::CanvasRed, EMapSurface::CanvasBlue, EMapSurface::PaintGreen });
		const float Slope = FMath::DegreesToRadians(22.f);
		Kit.Box(Frame, Canvas, FVector(0.f, -Spec.Depth * 0.5f - 75.f, 300.f), FVector(Spec.Width - 80.f, 170.f, 6.f), FQuat(FVector::ForwardVector, Slope), EMapCollision::None, EMapCull::Prop);
		Kit.Box(Frame, Canvas, FVector(0.f, -Spec.Depth * 0.5f - 155.f, 262.f), FVector(Spec.Width - 80.f, 6.f, 30.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
	}

	void BarnHouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Spec = BaseSpec(Center, Yaw, 1200.f, 1000.f, 2, Loot, Seed);
		Spec.FloorHeight = 310.f;
		Spec.Wall = Pick(Random, { EMapSurface::Wood, EMapSurface::WoodDark, EMapSurface::CanvasRed });
		Spec.Trim = EMapSurface::PaintWhite;
		Spec.Roof = EMapSurface::RoofSlate;
		Spec.RoofKind = FBuildingSpec::ERoof::Gambrel;
		Spec.RoofPitch = 24.f;
		Spec.bRidgeAlongDepth = true;
		Spec.DoorAt = 0.5f;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = SlateMark;
		// A converted barn: one great room through the ground floor (living, dining and kitchen), two bedrooms above.
		Spec.Plan = FBuildingSpec::EPlan::GreatRoom;
		// A farm building: a stone landing on to the yard.
		Spec.FrontageLook = EMapSurface::Stone;
		Building(Kit, Spec);
	}

	/**
	 * A small two-storey village house, its upper floor a home of its own reached by a stair outside: the flight runs
	 * up the front from beside the front door to a landing at the upper floor's door, railed on its open side. Each
	 * floor a living room (its door's) and a bedroom beside it.
	 */
	void OutsideStairHouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		constexpr float W = 1100.f;
		constexpr float D = 800.f;
		constexpr float FH = 300.f;
		FBuildingSpec Spec = BaseSpec(Center, Yaw, W, D, 2, Loot, Seed);
		Spec.FloorHeight = FH;
		Spec.Wall = Pick(Random, { EMapSurface::PlasterOchre, EMapSurface::PlasterMint, EMapSurface::PlasterCream });
		Spec.Trim = EMapSurface::PlasterWhite;
		Spec.RoofKind = FBuildingSpec::ERoof::Flat;
		Spec.bRoofTanks = true;
		Spec.bOutsideStair = true;
		Spec.bDoorCanopy = true;
		Spec.DoorAt = 0.2f;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = FLinearColor(0.72f, 0.7f, 0.66f);
		// The stair against the front wall, from beside the front door's steps up to the landing at the east end; built
		// first and marked as standing there, so the windows behind it are left out.
		const FMapFrame Frame = FloorFrame(Kit, Center, Yaw, W, D);
		constexpr float StairWidth = 160.f;
		const float StairY = -D * 0.5f - StairWidth * 0.5f;
		constexpr float StartX = -150.f;
		const FVector FootWorld = Frame.World(FVector(StartX - 40.f, StairY, 0.f));
		const float Foot = Kit.Geography.HeightAt(FGeo::FromWorld2D(FVector2D(FootWorld))) - Frame.World(FVector::ZeroVector).Z;
		const float Run = Stairs(Kit, Frame, FVector(StartX, StairY, Foot), FH - Foot, StairWidth, EMapSurface::Concrete, 20.f, 28.f, EStairRail::Right, EMapSurface::Metal,
			ERailStyle::Posts);
		const float LandingStart = StartX + Run;
		const float LandingEnd = W * 0.5f;
		Kit.Box(Frame, EMapSurface::Concrete, FVector((LandingStart + LandingEnd) * 0.5f, StairY, FH - 10.f), FVector(LandingEnd - LandingStart, StairWidth, 20.f));
		// Posts under the landing's outer corners down into the ground.
		for (const float X : { LandingStart + 15.f, LandingEnd - 15.f })
		{
			const float Height = FH - Foot + 40.f;
			Kit.Box(Frame, EMapSurface::Concrete, FVector(X, StairY - StairWidth * 0.5f + 15.f, FH - 20.f - Height * 0.5f), FVector(24.f, 24.f, Height));
		}
		const float Edge = StairY - StairWidth * 0.5f + 4.f;
		Railing(Kit, Frame, FVector(LandingStart, Edge, FH), FVector(LandingEnd - 3.f, Edge, FH), EMapSurface::Metal);
		Railing(Kit, Frame, FVector(LandingEnd - 3.f, Edge, FH), FVector(LandingEnd - 3.f, -D * 0.5f - 2.f, FH), EMapSurface::Metal);
		const FVector2D StairMiddle = FGeo::FromWorld2D(FVector2D(Frame.World(FVector((StartX + LandingEnd) * 0.5f, StairY, 0.f))));
		Kit.Footprint(StairMiddle, FVector2D((LandingEnd - StartX) / 200.0, StairWidth / 200.0), Yaw, FLinearColor(0.7f, 0.7f, 0.68f));
		const float DoorX = (LandingStart + LandingEnd) * 0.5f;
		Kit.Route(FString::Printf(TEXT("House with an outside stair (%.0f, %.0f): up the stair to the upper floor"), Center.X, Center.Y),
			{ Frame.World(FVector(StartX - 60.f, StairY, Foot)), Frame.World(FVector(StartX + Run * 0.5f, StairY, (Foot + FH) * 0.5f)), Frame.World(FVector(DoorX, StairY, FH)),
			  Frame.World(FVector(DoorX, -D * 0.5f + 160.f, FH)) });
		Spec.UpperDoors.Add({ 1, DoorX, StairWidth });
		Building(Kit, Spec);
	}

	/** A village home of corrugated tin on a brick plinth: one floor, its living room and its bedroom. */
	void TinHouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Spec = BaseSpec(Center, Yaw, 1050.f, 800.f, 1, Loot, Seed);
		Spec.Wall = EMapSurface::TinGreen;
		Spec.Trim = EMapSurface::PaintWhite;
		Spec.FloorLook = EMapSurface::Concrete;
		Spec.Roof = EMapSurface::TinRed;
		Spec.RoofPitch = 24.f;
		Spec.bDoorCanopy = true;
		// The door in the middle of the living room's front.
		Spec.DoorAt = 0.25f;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = FLinearColor(0.35f, 0.5f, 0.38f);
		Spec.FrontageLook = EMapSurface::BrickRed;
		Building(Kit, Spec);
	}

	/**
	 * A village home of earth walls on a raised earth plinth, one floor under a tin roof: the veranda along its front on
	 * bamboo posts under a lean-to of the same tin, the door's steps down from its edge.
	 */
	void MudHouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		constexpr float W = 1200.f;
		constexpr float D = 700.f;
		constexpr float Veranda = 220.f;
		const FVector2D House = Offset(Center, Yaw, 0.f, Veranda * 0.5f);
		FBuildingSpec Spec = BaseSpec(House, Yaw, W, D, 1, Loot, Seed);
		Spec.FloorHeight = 290.f;
		Spec.Wall = EMapSurface::Earth;
		Spec.Trim = EMapSurface::Bamboo;
		Spec.FloorLook = EMapSurface::Earth;
		Spec.Roof = EMapSurface::TinGrey;
		Spec.RoofPitch = 28.f;
		Spec.DoorAt = 0.25f;
		Spec.Porch = Veranda;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = FLinearColor(0.55f, 0.42f, 0.3f);
		Spec.FrontageLook = EMapSurface::Earth;
		Building(Kit, Spec);
		const FMapFrame Frame = FloorFrame(Kit, House, Yaw, W, D);
		Kit.Box(Frame, EMapSurface::Earth, FVector(0.f, -D * 0.5f - Veranda * 0.5f, -10.f), FVector(W, Veranda, 20.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		// Posts at the ends and between, none in front of the door (3 m west of the middle).
		for (const float X : { -W * 0.5f + 40.f, -60.f, 250.f, W * 0.5f - 40.f })
		{
			Kit.Box(Frame, EMapSurface::Bamboo, FVector(X, -D * 0.5f - Veranda + 20.f, 125.f), FVector(14.f, 14.f, 250.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		// Its low edge clear above the windows' heads behind it.
		const float Slope = FMath::DegreesToRadians(10.f);
		Kit.Box(Frame, EMapSurface::TinGrey, FVector(0.f, -D * 0.5f - Veranda * 0.5f + 10.f, 272.f), FVector(W + 60.f, Veranda / FMath::Cos(Slope) + 40.f, 8.f),
			FQuat(FVector::ForwardVector, Slope), EMapCollision::Block, EMapCull::Building);
	}

	/** A village home of two floors in old brick under a tin roof: the day rooms below, two bedrooms above, a balcony. */
	void BrickTinHouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Spec = BaseSpec(Center, Yaw, 1100.f, 900.f, 2, Loot, Seed);
		Spec.Wall = EMapSurface::BrickOld;
		Spec.Trim = EMapSurface::Concrete;
		Spec.FloorLook = EMapSurface::Concrete;
		Spec.Roof = EMapSurface::TinBlue;
		Spec.RoofPitch = 26.f;
		Spec.bBalconies = true;
		Spec.bShutters = true;
		Spec.ShutterLook = EMapSurface::PaintGreen;
		Spec.DoorAt = 0.25f;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = FLinearColor(0.5f, 0.42f, 0.45f);
		Spec.FrontageLook = EMapSurface::BrickRed;
		Building(Kit, Spec);
	}

	/** A small village hut of woven bamboo on an earth plinth under a steep thatch-coloured roof: one room. */
	void BambooHouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Spec = BaseSpec(Center, Yaw, 900.f, 700.f, 1, Loot, Seed);
		Spec.FloorHeight = 280.f;
		Spec.Wall = EMapSurface::Bamboo;
		Spec.Trim = EMapSurface::WoodDark;
		Spec.FloorLook = EMapSurface::Earth;
		Spec.Roof = EMapSurface::Bamboo;
		Spec.RoofPitch = 38.f;
		Spec.DoorAt = 0.5f;
		Spec.LootSpotsPerFloor = 1;
		Spec.MapColor = FLinearColor(0.62f, 0.55f, 0.35f);
		Spec.FrontageLook = EMapSurface::Earth;
		Building(Kit, Spec);
	}

	void Manor(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		constexpr float W = 2600.f;
		constexpr float D = 1400.f;
		const FVector2D House = Offset(Center, Yaw, 0.f, 165.f);
		FBuildingSpec Spec = BaseSpec(House, Yaw, W, D, 3, ELootTier::Best, Seed);
		Spec.FrontageLook = EMapSurface::Cobble;
		Spec.FloorHeight = 340.f;
		Spec.Wall = EMapSurface::Stone;
		Spec.Trim = EMapSurface::PlasterWhite;
		Spec.Roof = EMapSurface::RoofSlate;
		Spec.RoofPitch = 36.f;
		Spec.Chimneys = 2;
		Spec.DoorAt = 0.5f;
		Spec.LootSpotsPerFloor = 3;
		Spec.MapColor = SlateMark;
		Spec.Label = TEXT("Manor");
		// A double-height hall behind the portico, a gallery round it upstairs, the formal rooms either side.
		Spec.Plan = FBuildingSpec::EPlan::GreatHall;
		// One of the map's two landmarks: three floors.
		Spec.bLandmark = true;
		// The portico's stone floor reaches 3.4 m out; the steps up to it, as wide as the portico, go down from there.
		Spec.Porch = 340.f;
		Spec.FrontStepsWidth = 500.f;
		// A forecourt centred on the portico, as wide as the space between the wings allows with room either side, for
		// the drive that ends on it.
		Spec.Frontage = FBuildingSpec::EFrontage::Court;
		Spec.FrontageWidth = 2000.f;
		Spec.FrontageDepth = 1200.f;
		// A door from the top floor out on to the portico's roof, level with it (two floors up, 6.8 m).
		Spec.UpperDoors.Add({ 2, 0.f, 300.f });
		Building(Kit, Spec);
		// The portico: four white columns, an entablature and a pediment over the door, and steps up to it.
		const FMapFrame Frame = FloorFrame(Kit, House, Yaw, W, D);
		const float PorchY = -D * 0.5f - 300.f;
		for (const float X : { -330.f, -110.f, 110.f, 330.f })
		{
			Kit.Cylinder(EMapSurface::PaintWhite, Frame.World(FVector(X, PorchY, 300.f)), 60.f, 600.f, Frame.Rotation(), EMapCollision::Block, EMapCull::Building);
		}
		Kit.Box(Frame, EMapSurface::PlasterWhite, FVector(0.f, PorchY + 140.f, 640.f), FVector(860.f, 340.f, 80.f));
		// Its roof is a balcony off the top floor through the door over the portico (level with that floor, 6.8 m up), a
		// stone balustrade round its three open sides.
		const float BalconyFront = PorchY + 140.f - 165.f;
		Railing(Kit, Frame, FVector(-425.f, BalconyFront, 680.f), FVector(425.f, BalconyFront, 680.f), EMapSurface::Stone, ERailStyle::Solid);
		for (const float Side : { -1.f, 1.f })
		{
			Railing(Kit, Frame, FVector(Side * 425.f, BalconyFront, 680.f), FVector(Side * 425.f, -D * 0.5f - 4.f, 680.f), EMapSurface::Stone, ERailStyle::Solid);
		}
		Kit.Box(Frame, EMapSurface::Stone, FVector(0.f, PorchY + 140.f, -6.f), FVector(900.f, 360.f, 12.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		// A dressed-stone band at each floor line and quoins up the corners make the stone read as a grand house.
		for (const float X : { -W * 0.5f - 6.f, W * 0.5f + 6.f })
		{
			for (int32 Block = 0; Block < 14; ++Block)
			{
				Kit.Box(Frame, EMapSurface::PlasterWhite, FVector(X, -D * 0.5f + (Block % 2 ? 30.f : 45.f), 40.f + Block * 72.f), FVector(16.f, Block % 2 ? 60.f : 90.f, 60.f), FQuat::Identity,
					EMapCollision::None, EMapCull::Prop);
			}
		}
	}
}

FVector2D IronveilMapHouses::HalfSize(EHouseDesign Design)
{
	switch (Design)
	{
	case EHouseDesign::Cottage: return FVector2D(5.0, 5.5);
	case EHouseDesign::Farmhouse: return FVector2D(7.75, 3.75);
	case EHouseDesign::FamilyHouse: return FVector2D(7.0, 6.25);
	case EHouseDesign::Townhouse: return FVector2D(3.8, 5.5);
	case EHouseDesign::Apartments: return FVector2D(9.0, 6.0);
	case EHouseDesign::Bungalow: return FVector2D(6.5, 5.75);
	case EHouseDesign::Villa: return FVector2D(5.75, 6.5);
	case EHouseDesign::CornerShop: return FVector2D(6.0, 5.3);
	case EHouseDesign::BarnHouse: return FVector2D(6.0, 5.0);
	case EHouseDesign::Manor: return FVector2D(13.5, 8.7);
	case EHouseDesign::OutsideStairHouse: return FVector2D(5.75, 5.75);
	case EHouseDesign::TinHouse: return FVector2D(5.25, 4.5);
	case EHouseDesign::MudHouse: return FVector2D(6.0, 4.6);
	case EHouseDesign::BrickTinHouse: return FVector2D(5.5, 5.0);
	case EHouseDesign::BambooHouse: return FVector2D(4.5, 3.75);
	default: return FVector2D(5.0);
	}
}

const TCHAR* IronveilMapHouses::Name(EHouseDesign Design)
{
	switch (Design)
	{
	case EHouseDesign::Cottage: return TEXT("Cottage");
	case EHouseDesign::Farmhouse: return TEXT("Farmhouse");
	case EHouseDesign::FamilyHouse: return TEXT("Family House");
	case EHouseDesign::Townhouse: return TEXT("Townhouse");
	case EHouseDesign::Apartments: return TEXT("Apartments");
	case EHouseDesign::Bungalow: return TEXT("Bungalow");
	case EHouseDesign::Villa: return TEXT("Villa");
	case EHouseDesign::CornerShop: return TEXT("Corner Shop");
	case EHouseDesign::BarnHouse: return TEXT("Barn House");
	case EHouseDesign::Manor: return TEXT("Manor");
	case EHouseDesign::OutsideStairHouse: return TEXT("House with an Outside Stair");
	case EHouseDesign::TinHouse: return TEXT("Tin House");
	case EHouseDesign::MudHouse: return TEXT("Mud House");
	case EHouseDesign::BrickTinHouse: return TEXT("Two-Storey Brick House");
	case EHouseDesign::BambooHouse: return TEXT("Bamboo House");
	default: return TEXT("House");
	}
}

void IronveilMapHouses::Build(FIronveilMapKit& Kit, EHouseDesign Design, const FVector2D& Center, float Yaw, ELootTier Loot, int32 Seed, bool bGarden)
{
	// One of each design on the map: the first place to build it keeps it.
	if (!Kit.Allow(FString::Printf(TEXT("House %s"), Name(Design))))
	{
		return;
	}
	// A house design is one object: its buildings are not recorded on their own for the showcase.
	IronveilMapShowcase::FScopedPartOf PartOfDesign;
	FRandomStream Random(Seed);
	GGardenWanted = bGarden;
	ON_SCOPE_EXIT
	{
		GGardenWanted = true;
	};
	switch (Design)
	{
	case EHouseDesign::Cottage: Cottage(Kit, Center, Yaw, Loot, Random, Seed); break;
	case EHouseDesign::Farmhouse: Farmhouse(Kit, Center, Yaw, Loot, Random, Seed); break;
	case EHouseDesign::FamilyHouse: FamilyHouse(Kit, Center, Yaw, Loot, Random, Seed); break;
	case EHouseDesign::Townhouse: Townhouse(Kit, Center, Yaw, Loot, Random, Seed); break;
	case EHouseDesign::Apartments: Apartments(Kit, Center, Yaw, Loot, Random, Seed); break;
	case EHouseDesign::Bungalow: Bungalow(Kit, Center, Yaw, Loot, Random, Seed); break;
	case EHouseDesign::Villa: Villa(Kit, Center, Yaw, Loot, Random, Seed); break;
	case EHouseDesign::CornerShop: CornerShop(Kit, Center, Yaw, Loot, Random, Seed); break;
	case EHouseDesign::BarnHouse: BarnHouse(Kit, Center, Yaw, Loot, Random, Seed); break;
	case EHouseDesign::Manor: Manor(Kit, Center, Yaw, Loot, Random, Seed); break;
	case EHouseDesign::OutsideStairHouse: OutsideStairHouse(Kit, Center, Yaw, Loot, Random, Seed); break;
	case EHouseDesign::TinHouse: TinHouse(Kit, Center, Yaw, Loot, Random, Seed); break;
	case EHouseDesign::MudHouse: MudHouse(Kit, Center, Yaw, Loot, Random, Seed); break;
	case EHouseDesign::BrickTinHouse: BrickTinHouse(Kit, Center, Yaw, Loot, Random, Seed); break;
	case EHouseDesign::BambooHouse: BambooHouse(Kit, Center, Yaw, Loot, Random, Seed); break;
	default: break;
	}
}

void IronveilMapHouses::AddShowcaseItems(FIronveilShowcaseList& Out)
{
	// Every design once, as it stands on the map.
	for (int32 Index = 0; Index < static_cast<int32>(EHouseDesign::Count); ++Index)
	{
		const EHouseDesign Design = static_cast<EHouseDesign>(Index);
		const FVector2D Size = HalfSize(Design) * 2.0 + FVector2D(2.0, 4.0);
		Out.Add({ TEXT("Houses"), Name(Design), Size, [Design, Index](FIronveilMapKit& Kit, const FVector2D& Center)
		{
			Build(Kit, Design, Center, IronveilMapShowcase::FaceWalk, Design == EHouseDesign::Manor ? ELootTier::Best : ELootTier::Basic, 9000 + Index * 7);
		} });
	}
}
