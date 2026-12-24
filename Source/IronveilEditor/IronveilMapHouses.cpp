#include "IronveilMapHouses.h"
#include "IronveilMapRooms.h"
#include "IronveilMapShowcase.h"

#include "IronveilMapGeography.h"
#include "IronveilMapHouseParts.h"

namespace
{
	using FGeo = FIronveilMapGeography;
	using namespace IronveilMapBuild;
	using IronveilMapHouseParts::FenceLength;

	const FLinearColor TileMark(0.62f, 0.3f, 0.22f);
	const FLinearColor SlateMark(0.3f, 0.32f, 0.36f);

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

	/**
	 * What every house starts from (2026-12-14: no more cut stone anywhere on a house): boarded floors on a grey render
	 * plinth and socle, glazed casements, panelled doors, lime-white rooms with a dark skirting, a lamp in each room,
	 * and a landing of concrete flags at the foot of its steps. Each design then gives itself its own identity.
	 */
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
		Spec.FloorLook = EMapSurface::FloorBoards;
		Spec.Socle = EMapSurface::RenderGrey;
		Spec.SocleHeight = 35.f;
		Spec.Interior = EMapSurface::PlasterWhite;
		Spec.Fittings = FBuildingSpec::EFittings::Pendant;
		Spec.RoofKind = FBuildingSpec::ERoof::Gable;
		Spec.Loot = Loot;
		Spec.Seed = Seed;
		Spec.Frontage = FBuildingSpec::EFrontage::Landing;
		Spec.FrontageLook = EMapSurface::Paving;
		return Spec;
	}

	/** Garden walls and fences are only built while this is on (IronveilMapHouses::Build's bGarden). */
	bool GGardenWanted = true;

	/** How a front garden is closed: a fence of the house parts' sections, or a low wall in a look. */
	enum class EGardenEdge : uint8
	{
		Picket,
		Rail,
		Bamboo,
		Wall
	};

	/**
	 * A fence of Kind's 2 m sections from A to B (local, on the ground under each), stretched a little to fit, with a
	 * post closing its far end (each section has its own at its start).
	 */
	void FenceRun(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapMesh Kind, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D Along = B - A;
		const float Length = static_cast<float>(Along.Size());
		if (Length < 60.f)
		{
			return;
		}
		const int32 Sections = FMath::Max(1, FMath::RoundToInt(Length / FenceLength));
		const float Yaw = FMath::Atan2(static_cast<float>(Along.Y), static_cast<float>(Along.X));
		const FQuat Turn = Frame.Rotation(FQuat(FVector::UpVector, Yaw));
		auto Ground = [&](const FVector2D& Local)
		{
			const FVector World = Frame.World(FVector(Local, 0.f));
			return FVector(World.X, World.Y, Kit.Geography.HeightAt(FGeo::FromWorld2D(FVector2D(World))));
		};
		for (int32 Index = 0; Index < Sections; ++Index)
		{
			// Set a little into the ground, so a slope never shows daylight under it.
			Kit.Mesh(Kind, FTransform(Turn, Ground(A + Along * ((Index + 0.5) / Sections)) - FVector(0.f, 0.f, 4.f), FVector(Length / Sections / FenceLength, 1.f, 1.f)), EMapCollision::Block,
				EMapCull::Prop);
		}
		const bool bPicket = Kind == EMapMesh::FencePicket;
		const float PostHeight = bPicket ? IronveilMapHouseParts::PicketHeight + 15.f
			: (Kind == EMapMesh::FenceRail ? IronveilMapHouseParts::RailFenceHeight + 8.f : IronveilMapHouseParts::BambooFenceHeight);
		const EMapSurface PostLook = bPicket ? EMapSurface::PaintWhite : (Kind == EMapMesh::FenceRail ? EMapSurface::Wood : EMapSurface::Bamboo);
		const FVector End = Ground(B);
		Kit.Box(PostLook, End + FVector(0.f, 0.f, PostHeight * 0.5f - 4.f), FVector(bPicket ? 10.f : 13.f, bPicket ? 10.f : 13.f, PostHeight), Turn, EMapCollision::Block, EMapCull::Prop);
	}

	/**
	 * A front garden's edge: along the front, GardenDepth out, and back along both sides to the house, with the gate
	 * opposite the door, a second gap in the front by one corner and a gap in one side, so the garden is never a pen with
	 * one way in. Knee to waist high, so it is cover to crouch behind and easy to vault. A wall has piers at its gate and
	 * corners.
	 */
	void FrontGarden(FIronveilMapKit& Kit, const FMapFrame& Frame, float Width, float Depth, float GardenDepth, float DoorX, EGardenEdge Edge, EMapSurface Look = EMapSurface::Count,
		float Height = 70.f)
	{
		if (!GGardenWanted)
		{
			return;
		}
		const float HalfW = Width * 0.5f + 100.f;
		const float FrontY = -Depth * 0.5f - GardenDepth;
		const float CornerGap = DoorX > 0.f ? 160.f : 2.f * HalfW - 160.f;
		const float SideGap = GardenDepth * 0.55f;
		// In through the gate from the street.
		auto Ground = [&](float Y)
		{
			const FVector World = Frame.World(FVector(DoorX, Y, 0.f));
			return FVector(World.X, World.Y, Kit.Geography.HeightAt(FIronveilMapGeography::FromWorld2D(FVector2D(World))));
		};
		Kit.Route(FString::Printf(TEXT("Garden gate (%.0f, %.0f)"), FIronveilMapGeography::FromWorld2D(FVector2D(Frame.World(FVector::ZeroVector))).X,
			FIronveilMapGeography::FromWorld2D(FVector2D(Frame.World(FVector::ZeroVector))).Y), { Ground(FrontY - 150.f), Ground(FrontY + 120.f) });
		const FMapFrame Side = Frame.Child(FVector::ZeroVector, 90.f);
		if (Edge == EGardenEdge::Wall)
		{
			Wall(Kit, Frame, Look, Look, -HalfW, 2.f * HalfW, FrontY, -45.f, Height + 20.f, { { DoorX + HalfW, 150.f, 0.f, Height + 20.f, false }, { CornerGap, 120.f, 0.f, Height + 20.f, false } },
				-1.f, 12.f);
			// Turned 90 degrees the side runs along the building's depth (from the front, -Y, back to the house).
			Wall(Kit, Side, Look, Look, FrontY, GardenDepth, HalfW, -45.f, Height + 20.f, { { SideGap, 140.f, 0.f, Height + 20.f, false } }, 1.f, 12.f);
			Wall(Kit, Side, Look, Look, FrontY, GardenDepth, -HalfW, -45.f, Height + 20.f, {}, -1.f, 12.f);
			// Square piers a little taller than the wall at the gate and the front corners, each under a white cap.
			const float PierHeight = Height + 20.f + 12.f;
			for (const float X : { DoorX - 92.f, DoorX + 92.f, -HalfW, HalfW })
			{
				Kit.Box(Frame, Look, FVector(X, FrontY, -45.f + PierHeight * 0.5f), FVector(34.f, 34.f, PierHeight));
				Kit.Box(Frame, EMapSurface::Trim, FVector(X, FrontY, -45.f + PierHeight + 3.f), FVector(42.f, 42.f, 6.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
			return;
		}
		const EMapMesh Kind = Edge == EGardenEdge::Picket ? EMapMesh::FencePicket : (Edge == EGardenEdge::Rail ? EMapMesh::FenceRail : EMapMesh::FenceBamboo);
		// The front, left to right, round its two gaps; then the sides from the front back to the house.
		TArray<FVector2D> Gaps = { FVector2D(DoorX - 80.f, DoorX + 80.f), FVector2D(-HalfW + CornerGap - 65.f, -HalfW + CornerGap + 65.f) };
		Gaps.Sort([](const FVector2D& A, const FVector2D& B) { return A.X < B.X; });
		float Cursor = -HalfW;
		for (const FVector2D& Gap : Gaps)
		{
			FenceRun(Kit, Frame, Kind, FVector2D(Cursor, FrontY), FVector2D(Gap.X, FrontY));
			Cursor = static_cast<float>(Gap.Y);
		}
		FenceRun(Kit, Frame, Kind, FVector2D(Cursor, FrontY), FVector2D(HalfW, FrontY));
		FenceRun(Kit, Frame, Kind, FVector2D(-HalfW, FrontY), FVector2D(-HalfW, FrontY + SideGap - 75.f));
		FenceRun(Kit, Frame, Kind, FVector2D(-HalfW, FrontY + SideGap + 75.f), FVector2D(-HalfW, -Depth * 0.5f));
		FenceRun(Kit, Frame, Kind, FVector2D(HalfW, FrontY), FVector2D(HalfW, -Depth * 0.5f));
	}

	/**
	 * A yard thing at (X, Y) in a house's floor frame, turned Yaw: on the ground there, or on the floor (a veranda's)
	 * with bOnFloor. Left out where it would stand in a door's or a window's kept-clear space. Solid ones are cover.
	 */
	bool YardThing(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapMesh Kind, float X, float Y, float Yaw, bool bSolid, bool bOnFloor = false)
	{
		const FVector World = Frame.World(FVector(X, Y, 0.f));
		const FVector2D Metres = FGeo::FromWorld2D(FVector2D(World));
		if (Kit.NearKeepClear(Metres, bSolid ? 1.0 : 0.4))
		{
			return false;
		}
		const float Z = bOnFloor ? static_cast<float>(World.Z) : Kit.Geography.HeightAt(Metres);
		const bool bPlaced = Kit.Mesh(Kind, FTransform(Frame.Rotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(Yaw))), FVector(World.X, World.Y, Z)),
			bSolid ? EMapCollision::Block : EMapCollision::None, EMapCull::Small);
		if (bPlaced && bSolid)
		{
			Kit.Reserve(Metres, FVector2D(0.7, 0.5), static_cast<float>(Frame.Rotation().Rotator().Yaw) + Yaw, 0.0);
		}
		return bPlaced;
	}

	/** Clay water pots in a group of three at (X, Y). */
	void Pots(FIronveilMapKit& Kit, const FMapFrame& Frame, float X, float Y, float Yaw, bool bOnFloor = false)
	{
		YardThing(Kit, Frame, EMapMesh::ClayPots, X, Y, Yaw, false, bOnFloor);
	}

	/**
	 * Washing out on a line between two poles on the ground, from (X, Y) along the frame's X: the line 1.85 m over the
	 * higher pole's foot, each pole down into the ground at its own foot. Left out where a pole would stand in a door's
	 * or a window's kept-clear space.
	 */
	void WashingLine(FIronveilMapKit& Kit, const FMapFrame& Frame, float X, float Y)
	{
		const float Floor = static_cast<float>(Frame.World(FVector::ZeroVector).Z);
		const float Xs[2] = { X, X + IronveilMapHouseParts::WashingLength };
		float Feet[2];
		for (int32 Index = 0; Index < 2; ++Index)
		{
			const FVector2D Metres = FGeo::FromWorld2D(FVector2D(Frame.World(FVector(Xs[Index], Y, 0.f))));
			if (Kit.NearKeepClear(Metres, 0.4))
			{
				return;
			}
			Feet[Index] = Kit.Geography.HeightAt(Metres) - Floor;
		}
		const float LineZ = FMath::Max(Feet[0], Feet[1]) + 185.f;
		for (int32 Index = 0; Index < 2; ++Index)
		{
			const float Bottom = Feet[Index] - 15.f;
			const float Height = LineZ + 8.f - Bottom;
			Kit.Box(Frame, EMapSurface::Metal, FVector(Xs[Index], Y, Bottom + Height * 0.5f), FVector(5.f, 5.f, Height), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		}
		Kit.Mesh(EMapMesh::Washing, FTransform(Frame.Rotation(), Frame.World(FVector(X, Y, LineZ))), EMapCollision::None, EMapCull::Prop);
	}

	/** A whitewashed country cottage on a tar-black base: green or blue louvred shutters, a red tile roof, a picket-fenced garden. */
	void Cottage(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		// The cottage stands at the back of its garden: the house's middle is 2 m behind the footprint's.
		const FVector2D House = Offset(Center, Yaw, 0.f, 200.f);
		FBuildingSpec Spec = BaseSpec(House, Yaw, 800.f, 650.f, 1, Loot, Seed);
		Spec.FloorHeight = 310.f;
		Spec.Wall = Pick(Random, { EMapSurface::PlasterWhite, EMapSurface::PlasterCream });
		Spec.Socle = EMapSurface::PaintBlack;
		Spec.SocleHeight = 30.f;
		Spec.StepLook = EMapSurface::RenderGrey;
		Spec.Roof = EMapSurface::RoofTile;
		Spec.RoofPitch = 42.f;
		Spec.Eave = 35.f;
		Spec.Chimneys = 1;
		Spec.FrameLook = EMapSurface::PaintWhite;
		Spec.bShutters = true;
		Spec.ShutterLook = Pick(Random, { EMapSurface::PaintGreen, EMapSurface::PaintBlue });
		Spec.DoorLook = Spec.ShutterLook;
		Spec.bDoorCanopy = true;
		Spec.bDoorLamp = true;
		Spec.bCurtains = true;
		Spec.CurtainLook = EMapSurface::CanvasRed;
		Spec.DoorAt = 0.4f;
		// The finished kit where the house is drawn as one mesh; laid piece by piece it would cost an instance a bracket.
		Spec.bGlazed = Kit.IsMerging();
		Spec.bFittings = Kit.IsMerging();
		if (Kit.IsMerging())
		{
			Spec.Furnish = IronveilMapRooms::Cottage;
			// Neither the farmhouse's red across the lane nor the flat's blue over the shop: no two homes hang the same cloth.
			Spec.CurtainLook = EMapSurface::PlasterCream;
			Spec.Interior = EMapSurface::PaperStripe;
			Spec.FloorLook = EMapSurface::FloorQuarry;
		}
		Spec.MapColor = TileMark;
		// A brick path from the steps through the garden gate.
		if (GGardenWanted)
		{
			Spec.Frontage = FBuildingSpec::EFrontage::Path;
			Spec.FrontageDepth = 415.f;
		}
		Spec.FrontageLook = EMapSurface::BrickRed;
		Building(Kit, Spec);
		const FMapFrame Frame = FloorFrame(Kit, House, Yaw, Spec.Width, Spec.Depth);
		const float DoorX = Spec.Width * (Spec.DoorAt - 0.5f);
		FrontGarden(Kit, Frame, Spec.Width, Spec.Depth, 400.f, DoorX, EGardenEdge::Picket);
		if (GGardenWanted)
		{
			// Pots either side of the gate inside, a bench facing the lane in the far corner, firewood along the side fence.
			const float FrontY = -Spec.Depth * 0.5f - 400.f;
			Pots(Kit, Frame, DoorX - 130.f, FrontY + 45.f, 0.f);
			Pots(Kit, Frame, DoorX + 120.f, FrontY + 45.f, 140.f);
			const float Far = DoorX > 0.f ? 1.f : -1.f;
			YardThing(Kit, Frame, EMapMesh::GardenBench, -Far * 300.f, FrontY + 75.f, 0.f, true);
			YardThing(Kit, Frame, EMapMesh::WoodStack, Far * 440.f, FrontY + 140.f, 90.f, true);
		}
	}

	/** A long farmhouse limewashed ochre on a brick base: oxblood board shutters and plank doors, timber lintels, slate. */
	void Farmhouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Spec = BaseSpec(Center, Yaw, 1500.f, 700.f, 1, Loot, Seed);
		Spec.FloorHeight = 330.f;
		Spec.Wall = EMapSurface::PlasterOchre;
		Spec.Socle = EMapSurface::BrickOld;
		Spec.SocleHeight = 45.f;
		Spec.StepLook = EMapSurface::BrickOld;
		Spec.Hood = FBuildingSpec::EHood::Lintel;
		Spec.FrameLook = EMapSurface::WoodDark;
		Spec.Trim = EMapSurface::Wood;
		Spec.bShutters = true;
		Spec.bBoardShutters = true;
		Spec.ShutterLook = EMapSurface::PaintRed;
		Spec.Doors = FBuildingSpec::EDoors::Plank;
		Spec.DoorLook = EMapSurface::PaintRed;
		Spec.Roof = EMapSurface::RoofSlate;
		Spec.RoofPitch = 44.f;
		Spec.Eave = 30.f;
		Spec.Chimneys = 2;
		Spec.FloorLook = EMapSurface::FloorQuarry;
		Spec.Dado = EMapSurface::DadoGreen;
		Spec.bCurtains = true;
		Spec.CurtainLook = EMapSurface::PlasterCream;
		Spec.DoorAt = 0.4f;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = SlateMark;
		Spec.FrontageLook = EMapSurface::BrickOld;
		Building(Kit, Spec);
	}

	/** The brick-below, render-above family house: red brick, a cream upper floor, white surrounds, a blue door under a tiled hood. */
	void FamilyHouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		const FVector2D House = Offset(Center, Yaw, 0.f, 175.f);
		FBuildingSpec Spec = BaseSpec(House, Yaw, 1200.f, 900.f, 2, Loot, Seed);
		Spec.FrontageLook = EMapSurface::BrickOld;
		Spec.Wall = EMapSurface::BrickRed;
		Spec.UpperWall = Pick(Random, { EMapSurface::PlasterCream, EMapSurface::PlasterWhite });
		Spec.Socle = EMapSurface::BrickOld;
		Spec.SocleHeight = 30.f;
		Spec.BandLook = EMapSurface::PaintWhite;
		Spec.Hood = FBuildingSpec::EHood::Surround;
		Spec.HoodLook = EMapSurface::PlasterWhite;
		Spec.FrameLook = EMapSurface::PaintWhite;
		Spec.bCurtains = true;
		Spec.CurtainLook = EMapSurface::PlasterCream;
		Spec.DoorLook = EMapSurface::PaintBlue;
		Spec.bDoorLamp = true;
		Spec.bDish = true;
		Spec.Roof = Random.FRand() < 0.7f ? EMapSurface::RoofTile : EMapSurface::RoofSlate;
		Spec.RoofPitch = 38.f;
		Spec.Eave = 40.f;
		Spec.Chimneys = 1;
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
		const FMapFrame Frame = FloorFrame(Kit, House, Yaw, Spec.Width, Spec.Depth);
		const float DoorX = Spec.Width * (Spec.DoorAt - 0.5f);
		FrontGarden(Kit, Frame, Spec.Width, Spec.Depth, 350.f, DoorX, EGardenEdge::Wall, EMapSurface::BrickRed, 70.f);
		if (GGardenWanted)
		{
			const float FrontY = -Spec.Depth * 0.5f - 350.f;
			YardThing(Kit, Frame, EMapMesh::GardenBench, 420.f, FrontY + 75.f, 0.f, true);
			Pots(Kit, Frame, DoorX + 140.f, FrontY + 45.f, 30.f);
		}
	}

	/** A narrow dusty-rose or ochre town house: white pilasters and surrounds, a balcony, sometimes a shop below. */
	void Townhouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Spec = BaseSpec(Center, Yaw, 760.f, 1100.f, 2, Loot, Seed);
		Spec.Wall = Pick(Random, { EMapSurface::PlasterPink, EMapSurface::PlasterOchre });
		Spec.Corners = FBuildingSpec::ECorners::Pilaster;
		Spec.CornerLook = EMapSurface::PlasterWhite;
		Spec.BandLook = EMapSurface::PlasterWhite;
		Spec.Hood = FBuildingSpec::EHood::Surround;
		Spec.HoodLook = EMapSurface::PlasterWhite;
		Spec.FrameLook = EMapSurface::PaintWhite;
		Spec.Interior = EMapSurface::PlasterCream;
		Spec.Roof = EMapSurface::RoofTile;
		Spec.RoofPitch = 45.f;
		Spec.Eave = 25.f;
		Spec.bRidgeAlongDepth = true;
		// One balcony, on the upper floor in the middle of the front.
		Spec.bBalconies = true;
		Spec.bSingleMiddleBalcony = true;
		// A narrow town house: the stair down one side, one room a floor.
		Spec.Plan = FBuildingSpec::EPlan::SideHall;
		Spec.bShutters = Random.FRand() < 0.6f;
		Spec.ShutterLook = EMapSurface::PaintGreen;
		Spec.DoorLook = EMapSurface::PaintGreen;
		Spec.bDoorLamp = true;
		Spec.WallUnits = 1;
		Spec.bShopFront = Random.FRand() < 0.3f;
		if (Spec.bShopFront)
		{
			// The shop's floor in terrazzo, its ground floor rendered grey up to the band.
			Spec.UpperWall = Spec.Wall;
			Spec.Wall = EMapSurface::RenderGrey;
			Spec.FloorLook = EMapSurface::Terrazzo;
		}
		Spec.DoorAt = 0.5f;
		Spec.LootSpotsPerFloor = 1;
		Spec.MapColor = TileMark;
		Building(Kit, Spec);
	}

	/** A post-war walk-up: a concrete ground floor and slab bands, render above, steel windows under sunshades, AC units. */
	void Apartments(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Spec = BaseSpec(Center, Yaw, 1800.f, 1100.f, 2, Loot, Seed);
		Spec.FrontageLook = EMapSurface::Concrete;
		Spec.FloorHeight = 310.f;
		Spec.Wall = EMapSurface::RenderGrey;
		Spec.UpperWall = Pick(Random, { EMapSurface::PlasterWhite, EMapSurface::PlasterBlue });
		Spec.Trim = EMapSurface::PlasterWhite;
		Spec.Socle = EMapSurface::ConcreteDark;
		Spec.SocleHeight = 40.f;
		Spec.StepLook = EMapSurface::RenderGrey;
		Spec.FloorBand = FBuildingSpec::EFloorBand::SlabEdge;
		Spec.BandLook = EMapSurface::PlasterWhite;
		Spec.Windows = FBuildingSpec::EWindows::SteelOut;
		Spec.FrameLook = EMapSurface::Metal;
		Spec.Hood = FBuildingSpec::EHood::Chajja;
		Spec.HoodLook = EMapSurface::PlasterWhite;
		Spec.bCurtains = true;
		Spec.Doors = FBuildingSpec::EDoors::Glazed;
		Spec.DoorLook = EMapSurface::Metal;
		Spec.FloorLook = EMapSurface::Terrazzo;
		Spec.Skirting = EMapSurface::ConcreteDark;
		Spec.Fittings = FBuildingSpec::EFittings::Fan;
		Spec.WallUnits = 4;
		Spec.bDish = true;
		Spec.Roof = EMapSurface::Concrete;
		Spec.RoofKind = FBuildingSpec::ERoof::Flat;
		Spec.bRoofAccess = true;
		Spec.bRoofTanks = true;
		Spec.bBalconies = true;
		Spec.DoorAt = 0.5f;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = FLinearColor(0.7f, 0.69f, 0.66f);
		Building(Kit, Spec);
		// Washing out on a line along the roof's front, on two posts.
		const FMapFrame Frame = FloorFrame(Kit, Center, Yaw, Spec.Width, Spec.Depth);
		const float Roof = Spec.Floors * Spec.FloorHeight;
		const float LineY = -Spec.Depth * 0.5f + 110.f;
		for (const float X : { -560.f, -560.f + IronveilMapHouseParts::WashingLength })
		{
			Kit.Box(Frame, EMapSurface::Metal, FVector(X, LineY, Roof + 95.f), FVector(5.f, 5.f, 190.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		}
		Kit.Mesh(EMapMesh::Washing, FTransform(Frame.Rotation(), Frame.World(FVector(-560.f, LineY, Roof + 185.f))), EMapCollision::None, EMapCull::Prop);
	}

	/** A colonial bungalow: lime-white walls on a red-oxide plinth, green shutters, a white-posted veranda, fans in its rooms. */
	void Bungalow(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		constexpr float W = 1300.f;
		constexpr float D = 900.f;
		constexpr float Veranda = 250.f;
		const FVector2D House = Offset(Center, Yaw, 0.f, Veranda * 0.5f);
		FBuildingSpec Spec = BaseSpec(House, Yaw, W, D, 1, Loot, Seed);
		// A red brick path, laid flat the way village paths are across the delta.
		Spec.FrontageLook = EMapSurface::BrickRed;
		Spec.Wall = Pick(Random, { EMapSurface::PlasterWhite, EMapSurface::PlasterCream });
		Spec.Trim = EMapSurface::PaintWhite;
		Spec.Socle = EMapSurface::RedOxide;
		Spec.SocleHeight = 40.f;
		Spec.FrameLook = EMapSurface::PaintGreen;
		Spec.bShutters = true;
		Spec.ShutterLook = EMapSurface::PaintGreen;
		Spec.DoorLook = EMapSurface::PaintGreen;
		Spec.FloorLook = EMapSurface::RedOxide;
		Spec.Skirting = EMapSurface::RedOxide;
		Spec.Fittings = FBuildingSpec::EFittings::Fan;
		Spec.Roof = EMapSurface::RoofTile;
		Spec.RoofPitch = 22.f;
		Spec.Eave = 70.f;
		Spec.DoorAt = 0.5f;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = TileMark;
		Spec.Porch = Veranda;
		Spec.Label = TEXT("Bungalow");
		Building(Kit, Spec);
		// The veranda: a red oxide deck along the front, white posts, and its own shallow roof from the wall's top.
		const FMapFrame Frame = FloorFrame(Kit, House, Yaw, W, D);
		Kit.Box(Frame, EMapSurface::RedOxide, FVector(0.f, -D * 0.5f - Veranda * 0.5f, -8.f), FVector(W, Veranda, 16.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		// Posts at the ends, between, and well clear either side of the steps (none in front of the door), each on a base
		// block under a capital.
		for (const float X : { -W * 0.5f + 40.f, -W * 0.28f, -165.f, 165.f, W * 0.28f, W * 0.5f - 40.f })
		{
			const float Y = -D * 0.5f - Veranda + 20.f;
			Kit.Box(Frame, EMapSurface::PaintWhite, FVector(X, Y, 130.f), FVector(18.f, 18.f, 260.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			Kit.Finish(Frame, EMapSurface::PaintWhite, FVector(X, Y, 252.f), FVector(26.f, 26.f, 10.f));
			Kit.Finish(Frame, EMapSurface::RedOxide, FVector(X, Y, 6.f), FVector(26.f, 26.f, 12.f));
		}
		const float Slope = FMath::DegreesToRadians(12.f);
		RoofPanel(Kit, Frame, EMapSurface::RoofTile, FVector(0.f, -D * 0.5f - Veranda * 0.5f + 10.f, 278.f), FVector(W + 60.f, Veranda / FMath::Cos(Slope) + 40.f, 10.f), Slope);
		// The veranda is open along its front, low enough to step on to anywhere, the steps at the door; pots at its ends.
		Pots(Kit, Frame, -W * 0.5f + 70.f, -D * 0.5f - 60.f, 20.f, true);
		Pots(Kit, Frame, W * 0.5f - 90.f, -D * 0.5f - 60.f, 200.f, true);
	}

	/** The officer's villa: apricot stucco with cream pilasters and surrounds, blue or green shutters, a rendered terrace wall. */
	void Villa(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Main = BaseSpec(Center, Yaw, 1100.f, 1000.f, 2, Loot, Seed);
		Main.FrontageLook = EMapSurface::Paving;
		Main.Wall = EMapSurface::PlasterTerracotta;
		Main.Corners = FBuildingSpec::ECorners::Pilaster;
		Main.CornerLook = EMapSurface::PlasterCream;
		Main.BandLook = EMapSurface::PlasterCream;
		Main.Hood = FBuildingSpec::EHood::Surround;
		Main.HoodLook = EMapSurface::PlasterCream;
		Main.FrameLook = EMapSurface::PaintWhite;
		Main.bShutters = true;
		Main.ShutterLook = Pick(Random, { EMapSurface::PaintBlue, EMapSurface::PaintGreen });
		Main.DoorLook = EMapSurface::VeneerDark;
		Main.bDoorCanopy = true;
		Main.bDoorLamp = true;
		Main.FloorLook = EMapSurface::FloorQuarry;
		Main.Roof = EMapSurface::RoofTile;
		Main.RoofPitch = 30.f;
		Main.Eave = 55.f;
		Main.Chimneys = 2;
		// The front door in the middle of the front of the stair's room, the west one of its two (the terrace wall open
		// on its line).
		Main.DoorAt = 0.26f;
		Main.LootSpotsPerFloor = 2;
		Main.MapColor = TileMark;
		Building(Kit, Main);
		// A rendered terrace wall across the front of the house, open at the steps, under a cream coping.
		const FMapFrame Frame = FloorFrame(Kit, Main.Center, Yaw, Main.Width, Main.Depth);
		const float WallY = -Main.Depth * 0.5f - 300.f;
		const float GateX = Main.Width * Main.DoorAt;
		Wall(Kit, Frame, Main.Wall, Main.Wall, -Main.Width * 0.5f, Main.Width, WallY, -45.f, 115.f, { { GateX, 180.f, 0.f, 115.f, false } }, -1.f, 30.f);
		for (const FVector2D Run : { FVector2D(-Main.Width * 0.5f, -Main.Width * 0.5f + GateX - 90.f), FVector2D(-Main.Width * 0.5f + GateX + 90.f, Main.Width * 0.5f) })
		{
			Kit.Box(Frame, EMapSurface::PlasterCream, FVector((Run.X + Run.Y) * 0.5f, WallY, 74.f), FVector(Run.Y - Run.X + 6.f, 38.f, 8.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		Pots(Kit, Frame, -Main.Width * 0.5f + GateX - 140.f, WallY + 50.f, 0.f);
		Pots(Kit, Frame, -Main.Width * 0.5f + GateX + 140.f, WallY + 50.f, 90.f);
	}

	/** The neighbourhood store: ochre or cream render on a bottle-green tiled base, white bands and surrounds, the flat above. */
	void CornerShop(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Spec = BaseSpec(Offset(Center, Yaw, 0.f, 80.f), Yaw, 1200.f, 900.f, 2, Loot, Seed);
		Spec.FrontageLook = EMapSurface::Concrete;
		Spec.FloorHeight = 320.f;
		Spec.Wall = Pick(Random, { EMapSurface::PlasterOchre, EMapSurface::PlasterCream });
		Spec.Socle = EMapSurface::DadoGreen;
		Spec.SocleHeight = 60.f;
		Spec.StepLook = EMapSurface::RenderGrey;
		Spec.BandLook = EMapSurface::PlasterWhite;
		Spec.Hood = FBuildingSpec::EHood::Surround;
		Spec.HoodLook = EMapSurface::PlasterWhite;
		Spec.FrameLook = EMapSurface::PaintWhite;
		Spec.bCurtains = true;
		Spec.Doors = FBuildingSpec::EDoors::Glazed;
		Spec.DoorLook = EMapSurface::PaintGreen;
		Spec.FloorLook = EMapSurface::Terrazzo;
		Spec.Fittings = FBuildingSpec::EFittings::Fan;
		Spec.WallUnits = 1;
		Spec.bDish = true;
		Spec.Roof = EMapSurface::RoofTile;
		Spec.RoofPitch = 32.f;
		Spec.Eave = 40.f;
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
		// Gas bottles waiting by the shop's corner.
		YardThing(Kit, Frame, EMapMesh::GasBottle, Spec.Width * 0.5f + 40.f, -Spec.Depth * 0.5f + 60.f, 0.f, false);
		YardThing(Kit, Frame, EMapMesh::GasBottle, Spec.Width * 0.5f + 45.f, -Spec.Depth * 0.5f + 100.f, 70.f, false);
	}

	/** A converted barn in barn-red or tarred board-and-batten: white corner boards and frames, plank doors, a gambrel roof. */
	void BarnHouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Spec = BaseSpec(Center, Yaw, 1200.f, 1000.f, 2, Loot, Seed);
		Spec.FloorHeight = 310.f;
		const bool bRed = Random.FRand() < 0.6f;
		Spec.Wall = bRed ? EMapSurface::BoardRed : EMapSurface::BoardNatural;
		Spec.Trim = EMapSurface::PaintWhite;
		Spec.Corners = FBuildingSpec::ECorners::Boards;
		Spec.CornerLook = EMapSurface::PaintWhite;
		Spec.FloorBand = FBuildingSpec::EFloorBand::SlabEdge;
		Spec.BandLook = EMapSurface::PaintWhite;
		Spec.Socle = EMapSurface::RenderGrey;
		Spec.SocleHeight = 40.f;
		Spec.FrameLook = EMapSurface::PaintWhite;
		Spec.Doors = FBuildingSpec::EDoors::Plank;
		Spec.DoorLook = bRed ? EMapSurface::PaintWhite : EMapSurface::WoodDark;
		Spec.bDoorLamp = true;
		Spec.Interior = EMapSurface::Wood;
		Spec.Roof = EMapSurface::RoofSlate;
		Spec.RoofKind = FBuildingSpec::ERoof::Gambrel;
		Spec.RoofPitch = 24.f;
		Spec.bRidgeAlongDepth = true;
		Spec.DoorAt = 0.5f;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = SlateMark;
		// A converted barn: one great room through the ground floor (living, dining and kitchen), two bedrooms above.
		Spec.Plan = FBuildingSpec::EPlan::GreatRoom;
		// A farm building: a concrete landing on to the yard.
		Spec.FrontageLook = EMapSurface::Concrete;
		Building(Kit, Spec);
	}

	/**
	 * A Bengal two-family pakka house in faded pistachio or ochre on red oxide: white frame columns and slab bands, teal
	 * steel windows under a sunshade each, its upper floor a home of its own reached by a stair outside: the flight runs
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
		Spec.Wall = Pick(Random, { EMapSurface::PlasterMint, EMapSurface::PlasterOchre });
		Spec.Trim = EMapSurface::PlasterWhite;
		Spec.Socle = EMapSurface::RedOxide;
		Spec.SocleHeight = 45.f;
		Spec.FloorBand = FBuildingSpec::EFloorBand::SlabEdge;
		Spec.BandLook = EMapSurface::PlasterWhite;
		Spec.Corners = FBuildingSpec::ECorners::Columns;
		Spec.CornerLook = EMapSurface::PlasterWhite;
		Spec.Windows = FBuildingSpec::EWindows::SteelOut;
		Spec.FrameLook = EMapSurface::Teal;
		Spec.Hood = FBuildingSpec::EHood::Chajja;
		Spec.HoodLook = EMapSurface::PlasterWhite;
		Spec.bCurtains = true;
		Spec.CurtainLook = EMapSurface::CanvasYellow;
		Spec.DoorLook = EMapSurface::Teal;
		Spec.FloorLook = EMapSurface::Terrazzo;
		Spec.Interior = EMapSurface::PlasterBlue;
		Spec.Dado = EMapSurface::DadoGreen;
		Spec.Skirting = EMapSurface::RedOxide;
		Spec.Fittings = FBuildingSpec::EFittings::Fan;
		Spec.bDish = true;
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
		const float Run = Stairs(Kit, Frame, FVector(StartX, StairY, Foot), FH - Foot, StairWidth, EMapSurface::RedOxide, 20.f, 28.f, EStairRail::Right, EMapSurface::Metal,
			ERailStyle::Posts);
		const float LandingStart = StartX + Run;
		const float LandingEnd = W * 0.5f;
		Kit.Box(Frame, EMapSurface::RenderGrey, FVector((LandingStart + LandingEnd) * 0.5f, StairY, FH - 10.f), FVector(LandingEnd - LandingStart, StairWidth, 20.f));
		// Posts under the landing's outer corners down into the ground.
		for (const float X : { LandingStart + 15.f, LandingEnd - 15.f })
		{
			const float Height = FH - Foot + 40.f;
			Kit.Box(Frame, EMapSurface::PlasterWhite, FVector(X, StairY - StairWidth * 0.5f + 15.f, FH - 20.f - Height * 0.5f), FVector(24.f, 24.f, Height));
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
		// Pots on the landing by the upper door.
		Pots(Kit, Frame, LandingEnd - 60.f, StairY - 20.f, 30.f, true);
	}

	/** A bright tin house on a raised cement plinth: white corner flashings, plank shutters under tin hoods, a contrasting roof. */
	void TinHouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Spec = BaseSpec(Center, Yaw, 1050.f, 800.f, 1, Loot, Seed);
		Spec.Wall = Pick(Random, { EMapSurface::TinGreen, EMapSurface::TinBlue });
		Spec.Trim = EMapSurface::PaintWhite;
		Spec.Corners = FBuildingSpec::ECorners::Boards;
		Spec.CornerLook = EMapSurface::PaintWhite;
		Spec.Socle = EMapSurface::RenderGrey;
		Spec.SocleHeight = 60.f;
		Spec.FloorLook = EMapSurface::RenderGrey;
		Spec.Interior = EMapSurface::Weave;
		Spec.Skirting = EMapSurface::RedOxide;
		Spec.Windows = FBuildingSpec::EWindows::Board;
		Spec.ShutterLook = EMapSurface::PaintWhite;
		Spec.Hood = FBuildingSpec::EHood::TinHood;
		Spec.HoodLook = EMapSurface::TinRed;
		Spec.Doors = FBuildingSpec::EDoors::Plank;
		Spec.DoorLook = EMapSurface::Teal;
		Spec.Fittings = FBuildingSpec::EFittings::Fan;
		Spec.Roof = EMapSurface::TinRed;
		Spec.RoofPitch = 24.f;
		Spec.Eave = 60.f;
		Spec.bDoorCanopy = true;
		// The door in the middle of the living room's front.
		Spec.DoorAt = 0.25f;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = FLinearColor(0.35f, 0.5f, 0.38f);
		Spec.FrontageLook = EMapSurface::BrickRed;
		Building(Kit, Spec);
	}

	/**
	 * A thick-walled mud homestead house on a red-earth base under a tin roof: smoothed earth plaster inside and out, plank
	 * shutters and doors, the veranda along its front on bamboo posts under a lean-to of the same tin, the door's steps
	 * down from its edge.
	 */
	void MudHouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		constexpr float W = 1200.f;
		constexpr float D = 700.f;
		constexpr float Veranda = 220.f;
		const FVector2D House = Offset(Center, Yaw, 0.f, Veranda * 0.5f);
		FBuildingSpec Spec = BaseSpec(House, Yaw, W, D, 1, Loot, Seed);
		Spec.FloorHeight = 290.f;
		Spec.Wall = EMapSurface::MudPlaster;
		Spec.Trim = EMapSurface::WoodDark;
		Spec.Socle = EMapSurface::RedOxide;
		Spec.SocleHeight = 50.f;
		Spec.StepLook = EMapSurface::MudPlaster;
		Spec.FloorLook = EMapSurface::MudPlaster;
		Spec.Interior = EMapSurface::MudPlaster;
		Spec.Skirting = EMapSurface::Count;
		Spec.Windows = FBuildingSpec::EWindows::Board;
		Spec.ShutterLook = EMapSurface::Wood;
		Spec.Doors = FBuildingSpec::EDoors::Plank;
		Spec.DoorLook = EMapSurface::Wood;
		Spec.Fittings = FBuildingSpec::EFittings::None;
		Spec.Roof = EMapSurface::TinGrey;
		Spec.RoofPitch = 28.f;
		Spec.Eave = 60.f;
		Spec.DoorAt = 0.25f;
		Spec.Porch = Veranda;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = FLinearColor(0.55f, 0.42f, 0.3f);
		Spec.FrontageLook = EMapSurface::MudPlaster;
		Building(Kit, Spec);
		const FMapFrame Frame = FloorFrame(Kit, House, Yaw, W, D);
		Kit.Box(Frame, EMapSurface::MudPlaster, FVector(0.f, -D * 0.5f - Veranda * 0.5f, -10.f), FVector(W, Veranda, 20.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		// The veranda's edge coated in red earth like the house's base.
		Kit.Finish(Frame, EMapSurface::RedOxide, FVector(0.f, -D * 0.5f - Veranda - 1.f, -12.f), FVector(W, 3.f, 24.f), EMapCull::Building);
		// Posts at the ends and between, none in front of the door (3 m west of the middle).
		for (const float X : { -W * 0.5f + 40.f, -60.f, 250.f, W * 0.5f - 40.f })
		{
			Kit.Box(Frame, EMapSurface::Bamboo, FVector(X, -D * 0.5f - Veranda + 20.f, 125.f), FVector(14.f, 14.f, 250.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		// Its low edge clear above the windows' heads behind it.
		const float Slope = FMath::DegreesToRadians(10.f);
		RoofPanel(Kit, Frame, EMapSurface::TinGrey, FVector(0.f, -D * 0.5f - Veranda * 0.5f + 10.f, 272.f), FVector(W + 60.f, Veranda / FMath::Cos(Slope) + 40.f, 8.f), Slope);
		// Water pots and a drum at the veranda's ends.
		Pots(Kit, Frame, W * 0.5f - 80.f, -D * 0.5f - 60.f, 40.f, true);
		YardThing(Kit, Frame, EMapMesh::WaterDrum, -W * 0.5f + 70.f, -D * 0.5f - 55.f, 0.f, true, true);
	}

	/**
	 * A village house built in stages, two floors in exposed red brick on a grey concrete frame (its columns and slab
	 * edges showing), green steel windows under sunshades, a blue tin roof: the day rooms below, two bedrooms above.
	 */
	void BrickTinHouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Spec = BaseSpec(Center, Yaw, 1100.f, 900.f, 2, Loot, Seed);
		Spec.Wall = EMapSurface::BrickRed;
		Spec.Trim = EMapSurface::RenderGrey;
		Spec.Socle = EMapSurface::RenderGrey;
		Spec.SocleHeight = 45.f;
		Spec.Corners = FBuildingSpec::ECorners::Columns;
		Spec.CornerLook = EMapSurface::RenderGrey;
		Spec.FloorBand = FBuildingSpec::EFloorBand::SlabEdge;
		Spec.BandLook = EMapSurface::RenderGrey;
		Spec.Windows = FBuildingSpec::EWindows::SteelOut;
		Spec.FrameLook = EMapSurface::PaintGreen;
		Spec.Hood = FBuildingSpec::EHood::Chajja;
		Spec.HoodLook = EMapSurface::RenderGrey;
		Spec.bCurtains = true;
		Spec.CurtainLook = EMapSurface::CanvasBlue;
		Spec.DoorLook = EMapSurface::VeneerDark;
		Spec.FloorLook = EMapSurface::RedOxide;
		Spec.Dado = EMapSurface::DadoGreen;
		Spec.Skirting = EMapSurface::RedOxide;
		Spec.Fittings = FBuildingSpec::EFittings::Fan;
		Spec.Roof = EMapSurface::TinBlue;
		Spec.RoofPitch = 26.f;
		Spec.Eave = 50.f;
		Spec.bBalconies = true;
		Spec.DoorAt = 0.25f;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = FLinearColor(0.5f, 0.42f, 0.45f);
		Spec.FrontageLook = EMapSurface::BrickRed;
		Building(Kit, Spec);
	}

	/** A woven bamboo (bera) hut on an earth plinth under a thick golden thatch: its frame showing, woven flaps over its windows. */
	void BambooHouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Spec = BaseSpec(Center, Yaw, 900.f, 700.f, 1, Loot, Seed);
		Spec.Wall = EMapSurface::Weave;
		Spec.Trim = EMapSurface::Bamboo;
		Spec.Corners = FBuildingSpec::ECorners::Boards;
		Spec.CornerLook = EMapSurface::Bamboo;
		Spec.Socle = EMapSurface::MudPlaster;
		Spec.SocleHeight = 50.f;
		Spec.StepLook = EMapSurface::MudPlaster;
		Spec.FloorLook = EMapSurface::MudPlaster;
		Spec.Interior = EMapSurface::Weave;
		Spec.Skirting = EMapSurface::Count;
		Spec.Windows = FBuildingSpec::EWindows::Flap;
		Spec.Doors = FBuildingSpec::EDoors::Plank;
		Spec.DoorLook = EMapSurface::Bamboo;
		Spec.Fittings = FBuildingSpec::EFittings::None;
		// Thatch: the straw stack's own look, deep eaves.
		Spec.Roof = EMapSurface::Straw;
		Spec.RoofPitch = 38.f;
		Spec.Eave = 50.f;
		Spec.DoorAt = 0.5f;
		Spec.LootSpotsPerFloor = 1;
		Spec.MapColor = FLinearColor(0.62f, 0.55f, 0.35f);
		Spec.FrontageLook = EMapSurface::MudPlaster;
		Building(Kit, Spec);
	}

	/**
	 * A hillside house in bright red brick, two floors banded in white at the floor line and along the parapet's coping,
	 * white sills and heads, steel windows painted white, quarry-tiled floors, a stair hut on its flat roof so the roof is
	 * a lookout over the lane. Washing on a line behind it, a drum and pots by the door.
	 */
	void BandedBrickHouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Spec = BaseSpec(Center, Yaw, 1000.f, 850.f, 2, Loot, Seed);
		Spec.Label = IronveilMapHouses::Name(EHouseDesign::BandedBrickHouse);
		Spec.Wall = EMapSurface::BrickRed;
		Spec.Trim = EMapSurface::PlasterWhite;
		Spec.Socle = EMapSurface::RenderGrey;
		Spec.SocleHeight = 40.f;
		Spec.FloorBand = FBuildingSpec::EFloorBand::Cornice;
		Spec.BandLook = EMapSurface::PlasterWhite;
		Spec.Windows = FBuildingSpec::EWindows::SteelOut;
		Spec.FrameLook = EMapSurface::PaintWhite;
		Spec.bCurtains = true;
		Spec.CurtainLook = EMapSurface::CanvasRed;
		Spec.Doors = FBuildingSpec::EDoors::Glazed;
		Spec.DoorLook = EMapSurface::PaintWhite;
		Spec.bDoorCanopy = true;
		Spec.FloorLook = EMapSurface::FloorQuarry;
		Spec.Interior = EMapSurface::PlasterCream;
		Spec.Fittings = FBuildingSpec::EFittings::Fan;
		Spec.WallUnits = 1;
		Spec.RoofKind = FBuildingSpec::ERoof::Flat;
		Spec.bRoofAccess = true;
		Spec.DoorAt = 0.5f;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = FLinearColor(0.62f, 0.36f, 0.3f);
		Building(Kit, Spec);
		const FMapFrame Frame = FloorFrame(Kit, Center, Yaw, Spec.Width, Spec.Depth);
		const float DoorX = Spec.Width * (Spec.DoorAt - 0.5f);
		WashingLine(Kit, Frame, -Spec.Width * 0.5f + 100.f, Spec.Depth * 0.5f + 160.f);
		YardThing(Kit, Frame, EMapMesh::WaterDrum, Spec.Width * 0.5f + 55.f, -Spec.Depth * 0.5f + 70.f, 0.f, true);
		Pots(Kit, Frame, DoorX + 150.f, -Spec.Depth * 0.5f - 45.f, 20.f);
	}

	/**
	 * A family house grown in two goes: the ground floor in red brick, the upper floor rendered pale blue over it, a white
	 * slab band between them, white surrounds, blue casements and doors, a balcony in the middle of the front over the
	 * door, black tanks and a dish on the flat roof. Two rooms a floor, the stair in the front door's.
	 */
	void BrickRenderHouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		FBuildingSpec Spec = BaseSpec(Center, Yaw, 1300.f, 800.f, 2, Loot, Seed);
		Spec.Label = IronveilMapHouses::Name(EHouseDesign::BrickRenderHouse);
		Spec.Wall = EMapSurface::BrickRed;
		Spec.UpperWall = EMapSurface::PlasterBlue;
		Spec.Trim = EMapSurface::PlasterWhite;
		Spec.Socle = EMapSurface::RenderGrey;
		Spec.SocleHeight = 45.f;
		Spec.FloorBand = FBuildingSpec::EFloorBand::SlabEdge;
		Spec.BandLook = EMapSurface::PlasterWhite;
		Spec.Hood = FBuildingSpec::EHood::Surround;
		Spec.HoodLook = EMapSurface::PlasterWhite;
		Spec.FrameLook = EMapSurface::PaintBlue;
		Spec.DoorLook = EMapSurface::PaintBlue;
		// One balcony, over the room away from the front door: its two rooms a floor meet on a wall down the middle.
		Spec.bBalconies = true;
		Spec.FloorLook = EMapSurface::Terrazzo;
		Spec.Interior = EMapSurface::PlasterWhite;
		Spec.Dado = EMapSurface::PlasterBlue;
		Spec.DadoHeight = 100.f;
		Spec.Skirting = EMapSurface::RedOxide;
		Spec.Fittings = FBuildingSpec::EFittings::Fan;
		Spec.bDish = true;
		Spec.RoofKind = FBuildingSpec::ERoof::Flat;
		Spec.bRoofTanks = true;
		// The door toward one end: on a hillside lane, the end where the lane runs highest, so its steps stay short.
		Spec.DoorAt = 0.72f;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = FLinearColor(0.6f, 0.66f, 0.72f);
		Spec.FrontageLook = EMapSurface::Concrete;
		Building(Kit, Spec);
		// A bench by the front, gas bottles at a corner, pots beside the steps.
		const FMapFrame Frame = FloorFrame(Kit, Center, Yaw, Spec.Width, Spec.Depth);
		YardThing(Kit, Frame, EMapMesh::GardenBench, -Spec.Width * 0.5f + 160.f, -Spec.Depth * 0.5f - 110.f, 0.f, true);
		YardThing(Kit, Frame, EMapMesh::GasBottle, Spec.Width * 0.5f + 40.f, Spec.Depth * 0.5f - 60.f, 0.f, false);
		YardThing(Kit, Frame, EMapMesh::GasBottle, Spec.Width * 0.5f + 45.f, Spec.Depth * 0.5f - 100.f, 60.f, false);
		Pots(Kit, Frame, -120.f, -Spec.Depth * 0.5f - 50.f, 70.f);
	}

	/**
	 * A one-floor cottage in old, darker brick under a red tile roof and a chimney: a course of bricks on end over each
	 * opening, green casements and a green plank door, a front garden behind a low brick wall with piers at its gate.
	 */
	void BrickCottage(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		constexpr float W = 950.f;
		constexpr float D = 750.f;
		constexpr float Garden = 350.f;
		// The cottage stands at the back of its garden.
		const FVector2D House = Offset(Center, Yaw, 0.f, Garden * 0.5f);
		FBuildingSpec Spec = BaseSpec(House, Yaw, W, D, 1, Loot, Seed);
		Spec.Label = IronveilMapHouses::Name(EHouseDesign::BrickCottage);
		Spec.Wall = EMapSurface::BrickOld;
		Spec.Trim = EMapSurface::RenderGrey;
		Spec.SocleHeight = 35.f;
		Spec.Windows = FBuildingSpec::EWindows::Casement;
		Spec.FrameLook = EMapSurface::PaintGreen;
		Spec.Hood = FBuildingSpec::EHood::BrickLintel;
		Spec.HoodLook = EMapSurface::BrickRed;
		Spec.Doors = FBuildingSpec::EDoors::Plank;
		Spec.DoorLook = EMapSurface::PaintGreen;
		Spec.Roof = EMapSurface::RoofTile;
		Spec.RoofPitch = 32.f;
		Spec.Eave = 40.f;
		Spec.Chimneys = 1;
		Spec.Interior = EMapSurface::PlasterWhite;
		Spec.FloorLook = EMapSurface::RedOxide;
		Spec.Skirting = EMapSurface::Count;
		Spec.Fittings = FBuildingSpec::EFittings::Fan;
		Spec.DoorAt = 0.35f;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = TileMark;
		// A brick path from the steps through the garden's gate.
		if (GGardenWanted)
		{
			Spec.Frontage = FBuildingSpec::EFrontage::Path;
			Spec.FrontageDepth = Garden + 15.f;
		}
		Spec.FrontageLook = EMapSurface::BrickRed;
		Building(Kit, Spec);
		const FMapFrame Frame = FloorFrame(Kit, House, Yaw, W, D);
		const float DoorX = W * (Spec.DoorAt - 0.5f);
		FrontGarden(Kit, Frame, W, D, Garden, DoorX, EGardenEdge::Wall, EMapSurface::BrickOld, 60.f);
		if (GGardenWanted)
		{
			// Pots inside the gate, firewood stacked along the far side wall.
			const float FrontY = -D * 0.5f - Garden;
			Pots(Kit, Frame, DoorX + 125.f, FrontY + 50.f, 30.f);
			YardThing(Kit, Frame, EMapMesh::WoodStack, -DoorX > 0.f ? W * 0.5f - 60.f : -W * 0.5f + 60.f, FrontY + 120.f, 90.f, true);
		}
	}

	/**
	 * The hamlet's store: one room of red brick under a rusty tin shed roof, its whole front opened with a shutter and
	 * shaded by a tin canopy on two posts, its name board along the canopy's edge, a concrete forecourt where the lane
	 * ends, crates and gas bottles by its sides.
	 */
	void HamletStore(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		constexpr float W = 900.f;
		constexpr float D = 750.f;
		constexpr float Court = 700.f;
		constexpr float Canopy = 220.f;
		// The store stands at the back of its forecourt.
		const FVector2D Store = Offset(Center, Yaw, 0.f, (Court + 80.f) * 0.5f);
		FBuildingSpec Spec = BaseSpec(Store, Yaw, W, D, 1, Loot, Seed);
		Spec.Label = IronveilMapHouses::Name(EHouseDesign::HamletStore);
		Spec.FloorHeight = 320.f;
		Spec.Wall = EMapSurface::BrickRed;
		Spec.Trim = EMapSurface::RenderGrey;
		Spec.SocleHeight = 45.f;
		Spec.Windows = FBuildingSpec::EWindows::SteelOut;
		Spec.FrameLook = EMapSurface::PaintGreen;
		Spec.Hood = FBuildingSpec::EHood::TinHood;
		Spec.HoodLook = EMapSurface::TinRust;
		Spec.Doors = FBuildingSpec::EDoors::Plank;
		Spec.DoorLook = EMapSurface::PaintGreen;
		// One room, the shop: its counters and shelves (a store building's use would leave its windows bare holes).
		Spec.bShopFront = true;
		Spec.Plan = FBuildingSpec::EPlan::Open;
		Spec.LootTheme = ELootTheme::Commercial;
		Spec.FloorLook = EMapSurface::RenderGrey;
		Spec.Interior = EMapSurface::PlasterWhite;
		Spec.Fittings = FBuildingSpec::EFittings::Fan;
		Spec.Roof = EMapSurface::TinRust;
		Spec.RoofKind = FBuildingSpec::ERoof::Shed;
		Spec.LootSpotsPerFloor = 2;
		Spec.MapColor = FLinearColor(0.55f, 0.38f, 0.3f);
		Spec.Frontage = FBuildingSpec::EFrontage::Court;
		Spec.FrontageWidth = 1200.f;
		Spec.FrontageDepth = Court;
		Spec.FrontageLook = EMapSurface::Concrete;
		Building(Kit, Spec);
		const FMapFrame Frame = FloorFrame(Kit, Store, Yaw, W, D);
		// The canopy falls toward the forecourt, its outer edge 2.6 m up, clear over the shutter's opening (2.7 m) where it
		// meets the wall higher up.
		const float Slope = FMath::DegreesToRadians(12.f);
		const float FrontY = -D * 0.5f;
		// Its inner edge sits just inside the wall (20 cm thick), 3.15 m up.
		const float PanelDepth = Canopy / FMath::Cos(Slope) + 30.f;
		const FVector2D Half(PanelDepth * 0.5f * FMath::Cos(Slope), PanelDepth * 0.5f * FMath::Sin(Slope));
		const FVector PanelCenter(0.f, FrontY + 8.f - Half.X, 315.f - Half.Y);
		RoofPanel(Kit, Frame, EMapSurface::TinRust, PanelCenter, FVector(W + 40.f, PanelDepth, 8.f), Slope);
		const float EdgeY = PanelCenter.Y - Half.X;
		const float EdgeZ = PanelCenter.Z - Half.Y;
		// Two timber posts under its outer corners, outside the opening's width, down through the forecourt.
		for (const float Side : { -1.f, 1.f })
		{
			const float Bottom = -80.f;
			const float Top = EdgeZ - 6.f;
			Kit.Box(Frame, EMapSurface::WoodDark, FVector(Side * (W * 0.5f - 15.f), EdgeY + 20.f, (Bottom + Top) * 0.5f), FVector(14.f, 14.f, Top - Bottom), FQuat::Identity,
				EMapCollision::Block, EMapCull::Prop);
		}
		// The name board along the canopy's edge, blue with a white rule.
		Kit.Box(Frame, EMapSurface::PaintBlue, FVector(0.f, EdgeY - 4.f, EdgeZ - 12.f), FVector(W + 40.f, 4.f, 34.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::PaintWhite, FVector(0.f, EdgeY - 7.f, EdgeZ - 24.f), FVector(W - 40.f, 2.f, 3.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		// Crates by one side, gas bottles by the other, clear of the forecourt.
		YardThing(Kit, Frame, EMapMesh::Crate, -W * 0.5f - 50.f, FrontY + 90.f, 10.f, true);
		YardThing(Kit, Frame, EMapMesh::Crate, -W * 0.5f - 55.f, FrontY + 160.f, -8.f, true);
		YardThing(Kit, Frame, EMapMesh::GasBottle, W * 0.5f + 40.f, FrontY + 70.f, 0.f, false);
		YardThing(Kit, Frame, EMapMesh::GasBottle, W * 0.5f + 42.f, FrontY + 112.f, 50.f, false);
	}

	/** The landmark: a red-brick manor with white quoins, bands and surrounds, a white portico, a slate roof and tall stacks. */
	void Manor(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, ELootTier Loot, FRandomStream& Random, int32 Seed)
	{
		constexpr float W = 2600.f;
		constexpr float D = 1400.f;
		const FVector2D House = Offset(Center, Yaw, 0.f, 165.f);
		FBuildingSpec Spec = BaseSpec(House, Yaw, W, D, 3, ELootTier::Best, Seed);
		Spec.FrontageLook = EMapSurface::Paving;
		Spec.FloorHeight = 340.f;
		Spec.Wall = EMapSurface::BrickRed;
		Spec.Trim = EMapSurface::PlasterWhite;
		Spec.Socle = EMapSurface::PlasterWhite;
		Spec.SocleHeight = 60.f;
		Spec.StepLook = EMapSurface::Paving;
		Spec.Corners = FBuildingSpec::ECorners::Quoins;
		Spec.CornerLook = EMapSurface::PlasterWhite;
		Spec.BandLook = EMapSurface::PlasterWhite;
		Spec.Hood = FBuildingSpec::EHood::Surround;
		Spec.HoodLook = EMapSurface::PlasterWhite;
		Spec.FrameLook = EMapSurface::PaintWhite;
		Spec.bCurtains = true;
		Spec.CurtainLook = EMapSurface::CanvasRed;
		Spec.DoorLook = EMapSurface::PaintBlack;
		Spec.bDoorLamp = true;
		Spec.Dado = EMapSurface::DadoGreen;
		Spec.DadoHeight = 100.f;
		Spec.Roof = EMapSurface::RoofSlate;
		Spec.RoofPitch = 36.f;
		Spec.Eave = 60.f;
		Spec.Chimneys = 2;
		Spec.DoorAt = 0.5f;
		Spec.LootSpotsPerFloor = 3;
		Spec.MapColor = SlateMark;
		Spec.Label = TEXT("Manor");
		// A double-height hall behind the portico, a gallery round it upstairs, the formal rooms either side.
		Spec.Plan = FBuildingSpec::EPlan::GreatHall;
		// One of the map's two landmarks: three floors.
		Spec.bLandmark = true;
		// The portico's floor reaches 3.4 m out; the steps up to it, as wide as the portico, go down from there.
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
		// rendered balustrade round its three open sides.
		const float BalconyFront = PorchY + 140.f - 165.f;
		Railing(Kit, Frame, FVector(-425.f, BalconyFront, 680.f), FVector(425.f, BalconyFront, 680.f), EMapSurface::PlasterWhite, ERailStyle::Solid);
		for (const float Side : { -1.f, 1.f })
		{
			Railing(Kit, Frame, FVector(Side * 425.f, BalconyFront, 680.f), FVector(Side * 425.f, -D * 0.5f - 4.f, 680.f), EMapSurface::PlasterWhite, ERailStyle::Solid);
		}
		Kit.Box(Frame, EMapSurface::Paving, FVector(0.f, PorchY + 140.f, -6.f), FVector(900.f, 360.f, 12.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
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
	case EHouseDesign::BandedBrickHouse: return FVector2D(5.5, 6.0);
	case EHouseDesign::BrickRenderHouse: return FVector2D(7.0, 5.2);
	case EHouseDesign::BrickCottage: return FVector2D(6.0, 5.6);
	case EHouseDesign::HamletStore: return FVector2D(6.0, 7.7);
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
	case EHouseDesign::BandedBrickHouse: return TEXT("Banded Brick House");
	case EHouseDesign::BrickRenderHouse: return TEXT("Brick and Render House");
	case EHouseDesign::BrickCottage: return TEXT("Brick Cottage");
	case EHouseDesign::HamletStore: return TEXT("Hamlet Store");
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
	case EHouseDesign::BandedBrickHouse: BandedBrickHouse(Kit, Center, Yaw, Loot, Random, Seed); break;
	case EHouseDesign::BrickRenderHouse: BrickRenderHouse(Kit, Center, Yaw, Loot, Random, Seed); break;
	case EHouseDesign::BrickCottage: BrickCottage(Kit, Center, Yaw, Loot, Random, Seed); break;
	case EHouseDesign::HamletStore: HamletStore(Kit, Center, Yaw, Loot, Random, Seed); break;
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
