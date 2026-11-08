#include "IronveilMapPalace.h"
#include "IronveilMapShowcase.h"

#include "IronveilEditorAssets.h"
#include "IronveilMapFoliage.h"
#include "IronveilMapGeography.h"
#include "IronveilMapKit.h"
#include "IronveilMapLayout.h"

// Helpers in a named namespace: the editor module builds in unity mode, where the map's other files keep helpers of
// the same names in their anonymous namespaces.
namespace IronveilMapPalaceDetail
{
	using FGeo = FIronveilMapGeography;
	using namespace IronveilMapBuild;

	// Yaws that turn a building's front (its local -Y side) to face a direction.
	constexpr float ToNorth = 90.f;
	constexpr float ToSouth = -90.f;
	constexpr float ToWest = 0.f;
	constexpr float ToEast = 180.f;

	/** The paved compound's extent (map metres): the palace's levelled ground (IronveilMapGeography). */
	const FVector2D CompoundHalf(75.0, 65.0);
	/** The podium the palace stands on: how high its terrace is over the compound (cm). */
	constexpr float PodiumRise = 165.f;
	constexpr float PalaceWidth = 4600.f;
	constexpr float PalaceDepth = 2400.f;
	/** The terrace round the palace on its podium (cm). */
	constexpr float Terrace = 700.f;

	const FLinearColor PavingMark(0.74f, 0.73f, 0.7f);

	/** A frame on the compound's paving at a map point, turned by Yaw. */
	FMapFrame OnPaving(const FIronveilMapKit& Kit, const FVector2D& P, float Yaw)
	{
		return FMapFrame(Kit.Geography.GroundAt(P, 5.f), Yaw);
	}

	/** One of the palace's own cars: a long saloon, left where it stood, a door open. */
	void PalaceCar(FIronveilMapKit& Kit, const FVector& Location, float Yaw, EMapSurface Paint)
	{
		const FMapFrame Frame(Location, Yaw);
		Kit.Box(Frame, Paint, FVector(0.f, 0.f, 62.f), FVector(520.f, 190.f, 68.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, Paint, FVector(-30.f, 0.f, 122.f), FVector(270.f, 172.f, 52.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::Window, FVector(-30.f, 0.f, 124.f), FVector(276.f, 162.f, 38.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::Metal, FVector(262.f, 0.f, 50.f), FVector(8.f, 180.f, 26.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		Kit.Box(Frame, EMapSurface::Metal, FVector(-262.f, 0.f, 50.f), FVector(8.f, 180.f, 26.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		// The driver's door swung open.
		Kit.Box(Frame, Paint, FVector(40.f, 140.f, 90.f), FVector(110.f, 5.f, 80.f), FQuat(FVector::UpVector, 0.7f), EMapCollision::Block, EMapCull::Small);
		for (const FVector2D& Wheel : { FVector2D(-170, -90), FVector2D(170, -90), FVector2D(-170, 90), FVector2D(170, 90) })
		{
			Kit.Cylinder(EMapSurface::PaintBlack, Frame.World(FVector(Wheel.X, Wheel.Y, 34.f)), 68.f, 24.f, Frame.Rotation(FQuat(FVector::ForwardVector, UE_HALF_PI)), EMapCollision::None,
				EMapCull::Small);
		}
		Kit.Marks.AddRect(FGeo::FromWorld2D(FVector2D(Location)), FVector2D(2.6, 0.95), 90.f - Yaw, FLinearColor(0.35f, 0.32f, 0.3f));
	}

	/**
	 * A roof pavilion on a roof whose top is at Base (world): four square piers and a flat slab with a moulded edge,
	 * Size cm square, shade and cover on the roof terrace.
	 */
	void RoofPavilion(FIronveilMapKit& Kit, const FVector& Base, float Size)
	{
		constexpr float Height = 260.f;
		const float Post = Size * 0.5f - 25.f;
		for (const FVector2D& Corner : { FVector2D(-1, -1), FVector2D(1, -1), FVector2D(1, 1), FVector2D(-1, 1) })
		{
			Kit.Box(EMapSurface::PlasterCream, Base + FVector(Corner.X * Post, Corner.Y * Post, Height * 0.5f), FVector(40.f, 40.f, Height));
		}
		Kit.Box(EMapSurface::Concrete, Base + FVector(0.f, 0.f, Height + 10.f), FVector(Size + 30.f, Size + 30.f, 20.f));
		Kit.Box(EMapSurface::Trim, Base + FVector(0.f, 0.f, Height + 26.f), FVector(Size + 40.f, Size + 40.f, 12.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
	}

	/**
	 * The palace: three storeys on a stone podium with a terrace all round, a portico of six columns two storeys tall
	 * over the front door carrying a balcony and a pediment, a cornice, a roof pavilion at each corner, and stairs
	 * up to the terrace on all four sides (the grand one at the front).
	 */
	void Palace(FIronveilMapKit& Kit, const FVector2D& Center, float Ground)
	{
		// The palace is one object: its building is not recorded on its own for the showcase.
		IronveilMapShowcase::FScopedPartOf PartOfPalace;
		const FVector2D World = FGeo::ToWorld2D(Center);
		// Local X along the palace's width (east), its front (local -Y) facing north over the forecourt.
		const FMapFrame Base(FVector(World.X, World.Y, Ground), ToNorth);
		const float W = PalaceWidth;
		const float D = PalaceDepth;
		// The podium: stone from the paving up to the terrace.
		Kit.Box(Base, EMapSurface::Stone, FVector(0.f, 0.f, (PodiumRise - 20.f) * 0.5f), FVector(W + 2.f * Terrace, D + 2.f * Terrace, PodiumRise + 20.f));
		Kit.Box(Base, EMapSurface::ConcreteDark, FVector(0.f, 0.f, PodiumRise - 6.f), FVector(W + 2.f * Terrace + 30.f, D + 2.f * Terrace + 30.f, 14.f), FQuat::Identity,
			EMapCollision::Block, EMapCull::Prop);
		Kit.Footprint(Center, FVector2D(W + 2.f * Terrace, D + 2.f * Terrace) / 200.0, ToNorth, FLinearColor(0.6f, 0.56f, 0.5f));

		// Stairs up to the terrace: the grand flight at the front, narrower ones at the back and both ends. Each is a
		// frame climbing along its X toward the palace.
		const float EdgeY = D * 0.5f + Terrace;
		const float EdgeX = W * 0.5f + Terrace;
		constexpr float Riser = 18.3f;
		constexpr float Tread = 32.f;
		const float Run = StairRun(PodiumRise, Riser, Tread);
		struct FFlight { FVector Foot; float Yaw; float Width; const TCHAR* Name; };
		const FFlight Flights[] = {
			{ FVector(0.f, -EdgeY - Run, 0.f), 90.f, 1600.f, TEXT("front") },
			{ FVector(0.f, EdgeY + Run, 0.f), -90.f, 800.f, TEXT("back") },
			{ FVector(-EdgeX - Run, 0.f, 0.f), 0.f, 500.f, TEXT("west end") },
			{ FVector(EdgeX + Run, 0.f, 0.f), 180.f, 500.f, TEXT("east end") },
		};
		for (const FFlight& Flight : Flights)
		{
			const FMapFrame Steps = Base.Child(Flight.Foot, Flight.Yaw);
			Stairs(Kit, Steps, FVector::ZeroVector, PodiumRise, Flight.Width, EMapSurface::Stone, Riser, Tread);
			// Stone cheeks either side, the height of the steps they flank.
			for (const float Side : { -1.f, 1.f })
			{
				Kit.Box(Steps, EMapSurface::Stone, FVector(Run * 0.5f, Side * (Flight.Width * 0.5f + 25.f), PodiumRise * 0.5f), FVector(Run, 50.f, PodiumRise + 30.f));
			}
			Kit.Route(FString::Printf(TEXT("Palace: up the %s steps to the terrace"), Flight.Name), { Steps.World(FVector(-180.f, 0.f, 0.f)), Steps.World(FVector(Run + 150.f, 0.f, PodiumRise)) });
		}
		// A low stone balustrade round the terrace's edge, open where each flight arrives.
		auto Balustrade = [&](const FVector& From, const FVector& To)
		{
			const FVector Span = To - From;
			const float Length = Span.Size();
			if (Length > 20.f)
			{
				Kit.Box(Base, EMapSurface::Stone, (From + To) * 0.5f + FVector(0.f, 0.f, PodiumRise + 40.f), FVector(Length, 30.f, 80.f), FRotationMatrix::MakeFromX(Span).ToQuat());
				Kit.Box(Base, EMapSurface::Trim, (From + To) * 0.5f + FVector(0.f, 0.f, PodiumRise + 85.f), FVector(Length + 4.f, 40.f, 10.f), FRotationMatrix::MakeFromX(Span).ToQuat(),
					EMapCollision::None, EMapCull::Prop);
			}
		};
		const float InY = EdgeY - 20.f;
		const float InX = EdgeX - 20.f;
		Balustrade(FVector(-InX, -InY, 0.f), FVector(-850.f, -InY, 0.f));
		Balustrade(FVector(850.f, -InY, 0.f), FVector(InX, -InY, 0.f));
		Balustrade(FVector(-InX, InY, 0.f), FVector(-450.f, InY, 0.f));
		Balustrade(FVector(450.f, InY, 0.f), FVector(InX, InY, 0.f));
		for (const float SideX : { -InX, InX })
		{
			Balustrade(FVector(SideX, -InY, 0.f), FVector(SideX, -300.f, 0.f));
			Balustrade(FVector(SideX, 300.f, 0.f), FVector(SideX, InY, 0.f));
		}

		// The palace itself on its podium.
		FBuildingSpec Spec;
		Spec.Center = Center;
		Spec.Label = TEXT("Palace");
		// A grand hall two floors high behind the portico, galleries round it, the state rooms either side.
		Spec.Plan = FBuildingSpec::EPlan::GreatHall;
		Spec.Yaw = ToNorth;
		Spec.Width = W;
		Spec.Depth = D;
		Spec.Floors = 3;
		Spec.FloorHeight = 400.f;
		Spec.FloorZ = Ground + PodiumRise;
		Spec.Wall = EMapSurface::PlasterOchre;
		Spec.Trim = EMapSurface::Trim;
		Spec.Roof = EMapSurface::Concrete;
		Spec.FloorLook = EMapSurface::Stone;
		Spec.RoofKind = FBuildingSpec::ERoof::Flat;
		Spec.bRoofAccess = true;
		Spec.bShutters = true;
		Spec.ShutterLook = EMapSurface::PaintGreen;
		Spec.DoorAt = 0.5f;
		Spec.LootSpotsPerFloor = 4;
		Spec.Loot = ELootTier::Best;
		Spec.LootTheme = ELootTheme::HighValue;
		Spec.Seed = 12001;
		Spec.MapColor = FLinearColor(0.78f, 0.62f, 0.4f);
		// A door from the second floor out on to the portico's roof (8 m up, 4.5 m deep), level with it.
		Spec.UpperDoors.Add({ 2, 0.f, 400.f });
		Building(Kit, Spec);

		const FMapFrame Floor(FVector(World.X, World.Y, Ground + PodiumRise), ToNorth);
		const float Top = 3.f * Spec.FloorHeight;
		// The cornice under the parapet and a band at each floor (the kit adds the floor bands).
		Kit.Box(Floor, EMapSurface::Trim, FVector(0.f, -D * 0.5f - 10.f, Top - 25.f), FVector(W + 60.f, 30.f, 34.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Kit.Box(Floor, EMapSurface::Trim, FVector(0.f, D * 0.5f + 10.f, Top - 25.f), FVector(W + 60.f, 30.f, 34.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		for (const float Side : { -1.f, 1.f })
		{
			Kit.Box(Floor, EMapSurface::Trim, FVector(Side * (W * 0.5f + 10.f), 0.f, Top - 25.f), FVector(30.f, D + 60.f, 34.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		}
		// The portico: six columns two storeys tall on bases, a flat roof over them railed round as a balcony off the top
		// floor (its top level with that floor, a door out on to it), and a pediment over its middle.
		const float PorticoY = -D * 0.5f - 380.f;
		constexpr float PorticoTop = 740.f;
		for (const float X : { -750.f, -450.f, -150.f, 150.f, 450.f, 750.f })
		{
			Kit.Box(Floor, EMapSurface::Stone, FVector(X, PorticoY, 20.f), FVector(100.f, 100.f, 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			Kit.Cylinder(EMapSurface::PlasterWhite, Floor.World(FVector(X, PorticoY, PorticoTop * 0.5f)), 70.f, PorticoTop, Floor.Rotation(), EMapCollision::Block, EMapCull::Building);
			Kit.Box(Floor, EMapSurface::Stone, FVector(X, PorticoY, PorticoTop - 15.f), FVector(95.f, 95.f, 30.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Box(Floor, EMapSurface::PlasterCream, FVector(0.f, (PorticoY - D * 0.5f) * 0.5f - 30.f, PorticoTop + 30.f), FVector(1760.f, 470.f, 60.f));
		const float BalconyFront = PorticoY - 60.f;
		Railing(Kit, Floor, FVector(-860.f, BalconyFront + 6.f, PorticoTop + 60.f), FVector(860.f, BalconyFront + 6.f, PorticoTop + 60.f), EMapSurface::Stone, ERailStyle::Solid);
		for (const float Side : { -1.f, 1.f })
		{
			Railing(Kit, Floor, FVector(Side * 860.f, BalconyFront + 6.f, PorticoTop + 60.f), FVector(Side * 860.f, -D * 0.5f - 6.f, PorticoTop + 60.f), EMapSurface::Stone, ERailStyle::Solid);
		}
		Kit.Mesh(EMapMesh::Prism, FTransform(Floor.Rotation(FQuat(FVector::UpVector, UE_HALF_PI)), Floor.World(FVector(0.f, -D * 0.5f - 20.f, Top + 80.f)), FVector(0.6f, 9.f, 2.2f)),
			EMapCollision::Block, EMapCull::Building, Kit.Art.Surface(EMapSurface::PlasterCream));
		// A roof pavilion at each corner of the roof terrace, clear of the parapet.
		for (const float SideX : { -1.f, 1.f })
		{
			for (const float SideY : { -1.f, 1.f })
			{
				RoofPavilion(Kit, Floor.World(FVector(SideX * (W * 0.5f - 260.f), SideY * (D * 0.5f - 260.f), Top)), 320.f);
			}
		}
		Kit.Marks.AddDot(Center, 3.5f, FLinearColor(0.45f, 0.55f, 0.48f));
	}

	/** The dry fountain in the forecourt: a ring of stone kerbs round a dry basin, a pedestal and a bowl. */
	void Fountain(FIronveilMapKit& Kit, const FVector2D& Center)
	{
		const FMapFrame Frame = OnPaving(Kit, Center, 0.f);
		constexpr int32 Segments = 14;
		constexpr float Radius = 650.f;
		for (int32 Index = 0; Index < Segments; ++Index)
		{
			const float Angle = UE_TWO_PI * (Index + 0.5f) / Segments;
			const FVector Middle(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, 30.f);
			Kit.Box(Frame, EMapSurface::Stone, Middle, FVector(60.f, 2.f * PI * Radius / Segments + 6.f, 60.f), FQuat(FVector::UpVector, Angle), EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Cylinder(EMapSurface::ConcreteDark, Frame.World(FVector(0.f, 0.f, -2.f)), 2.f * Radius - 40.f, 6.f, Frame.Rotation(), EMapCollision::None, EMapCull::Prop);
		Kit.Cylinder(EMapSurface::Stone, Frame.World(FVector(0.f, 0.f, 80.f)), 180.f, 160.f, Frame.Rotation(), EMapCollision::Block, EMapCull::Prop);
		Kit.Cylinder(EMapSurface::Stone, Frame.World(FVector(0.f, 0.f, 175.f)), 420.f, 30.f, Frame.Rotation(), EMapCollision::Block, EMapCull::Prop);
		Kit.Cylinder(EMapSurface::Stone, Frame.World(FVector(0.f, 0.f, 230.f)), 50.f, 90.f, Frame.Rotation(), EMapCollision::Block, EMapCull::Prop);
		Kit.Marks.AddDot(Center, Radius / 100.f, FLinearColor(0.62f, 0.6f, 0.56f));
		Kit.Reserve(Center, FVector2D(Radius / 100.f + 1.0), 0.f, 0.5);
	}

	/**
	 * The palace garage: a long, low concrete building with three wide bays open to the yard (one shutter half down),
	 * the palace's cars inside, a work bench, drums of fuel, a flat roof.
	 */
	void Garage(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, FRandomStream& Random)
	{
		constexpr float W = 3000.f;
		constexpr float D = 1200.f;
		constexpr float H = 380.f;
		constexpr float T = 25.f;
		const FMapFrame Frame = OnPaving(Kit, Center, Yaw);
		Kit.Footprint(Center, FVector2D(W, D) / 200.0, Yaw, FLinearColor(0.55f, 0.55f, 0.53f));
		constexpr float Bay = W / 3.f;
		TArray<FMapOpening> Doors;
		for (int32 Index = 0; Index < 3; ++Index)
		{
			Doors.Add({ Bay * (Index + 0.5f), 760.f, 0.f, 320.f, false });
		}
		Wall(Kit, Frame, EMapSurface::Concrete, EMapSurface::Trim, -W * 0.5f, W, -D * 0.5f + T * 0.5f, 0.f, H, Doors, -1.f, T);
		Wall(Kit, Frame, EMapSurface::Concrete, EMapSurface::Trim, -W * 0.5f, W, D * 0.5f - T * 0.5f, 0.f, H, { { W * 0.25f, 120.f, 170.f, 260.f, true }, { W * 0.75f, 120.f, 170.f, 260.f, true } }, 1.f, T);
		const FMapFrame Side = Frame.Child(FVector::ZeroVector, 90.f);
		// A side door at one end, so the garage is never only entered from the yard.
		// The side frame's +Y is the garage's -X end and its -Y the +X end (the empty bay's, by the work bench).
		Wall(Kit, Side, EMapSurface::Concrete, EMapSurface::Trim, -D * 0.5f + T, D - 2.f * T, -W * 0.5f + T * 0.5f, 0.f, H, { { (D - 2.f * T) * 0.5f, 110.f, 0.f, 230.f, false } }, -1.f, T);
		Wall(Kit, Side, EMapSurface::Concrete, EMapSurface::Trim, -D * 0.5f + T, D - 2.f * T, W * 0.5f - T * 0.5f, 0.f, H, { { (D - 2.f * T) * 0.5f, 120.f, 120.f, 250.f, true } }, 1.f, T);
		// Walls between the bays, short of the front, so the bays read as bays.
		for (const float X : { -Bay * 0.5f, Bay * 0.5f })
		{
			Kit.Box(Frame, EMapSurface::Concrete, FVector(X, D * 0.12f, H * 0.5f), FVector(20.f, D * 0.6f, H));
		}
		Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(0.f, 0.f, H + 12.f), FVector(W + 40.f, D + 40.f, 24.f));
		Kit.Box(Frame, EMapSurface::Trim, FVector(0.f, -D * 0.5f - 12.f, H + 30.f), FVector(W + 50.f, 10.f, 26.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		// The left bay's shutter is half down; the others were left open.
		Kit.Box(Frame, EMapSurface::TinGrey, FVector(-Bay, -D * 0.5f - 4.f, 240.f), FVector(760.f, 6.f, 160.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		const EMapSurface Paints[] = { EMapSurface::PaintBlack, EMapSurface::ContainerRed, EMapSurface::PaintWhite };
		for (int32 Index = 0; Index < 3; ++Index)
		{
			if (Index == 2)
			{
				continue;
			}
			PalaceCar(Kit, Frame.World(FVector(Bay * (Index - 1), D * 0.08f, 0.f)), Frame.Rotation().Rotator().Yaw + 90.f + Random.FRandRange(-4.f, 4.f), Paints[Index]);
		}
		// The empty bay: the work bench along its back wall, drums, a jack.
		Kit.Box(Frame, EMapSurface::WoodDark, FVector(Bay, D * 0.5f - 60.f, 80.f), FVector(500.f, 70.f, 8.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::Metal, FVector(Bay, D * 0.5f - 60.f, 38.f), FVector(480.f, 60.f, 76.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		for (int32 Drum = 0; Drum < 3; ++Drum)
		{
			Kit.Cylinder(EMapSurface::ContainerRed, Frame.World(FVector(Bay + 300.f + Drum * 65.f, D * 0.5f - 160.f - (Drum % 2) * 40.f, 45.f)), 58.f, 90.f, Frame.Rotation(), EMapCollision::Block,
				EMapCull::Prop);
		}
		Kit.Loot(Frame.World(FVector(Bay - 150.f, -100.f, 0.f)), ELootTier::Good, Random, ELootTheme::Industrial);
		Kit.Loot(Frame.World(FVector(-Bay - 250.f, -D * 0.25f, 0.f)), ELootTier::Medium, Random, ELootTheme::Industrial);
		Kit.Route(TEXT("Palace garage: in at the open bay and out at the side door"), { Frame.World(FVector(Bay, -D * 0.5f - 250.f, 0.f)), Frame.World(FVector(Bay, -100.f, 0.f)),
			Frame.World(FVector(W * 0.5f - 300.f, 0.f, 0.f)), Frame.World(FVector(W * 0.5f + 200.f, 0.f, 0.f)) });
	}

	/**
	 * The compound's wall along the paving's edge: waist-high stone with a coping, low enough to vault and shoot over,
	 * gate piers at the two gates, and broken open in several places, so the compound is entered from every side.
	 */
	void CompoundWall(FIronveilMapKit& Kit, const FVector2D& Center, FRandomStream& Random)
	{
		struct FGap { double At; double Width; };
		auto Run = [&](const FVector2D& From, const FVector2D& To, std::initializer_list<FGap> Gaps)
		{
			const double Length = FVector2D::Distance(From, To);
			const FVector2D Along = (To - From) / Length;
			const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Along.X, Along.Y));
			for (double S = 0.0; S + 0.1 < Length; S += 3.0)
			{
				const double Mid = S + 1.5;
				bool bGap = false;
				for (const FGap& Gap : Gaps)
				{
					bGap |= FMath::Abs(Mid - Gap.At) < Gap.Width * 0.5;
				}
				// A stretch fallen here and there.
				if (bGap || Random.FRand() < 0.08f)
				{
					continue;
				}
				const FVector2D P = From + Along * Mid;
				const FMapFrame Frame = OnPaving(Kit, P, Yaw);
				const float Height = Random.FRand() < 0.15f ? Random.FRandRange(40.f, 70.f) : 105.f;
				Kit.Box(Frame, EMapSurface::Stone, FVector(0.f, 0.f, Height * 0.5f - 10.f), FVector(302.f, 40.f, Height + 20.f));
				Kit.Box(Frame, EMapSurface::Trim, FVector(0.f, 0.f, Height + 4.f), FVector(304.f, 50.f, 8.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			}
			Kit.Marks.AddRect((From + To) * 0.5, FVector2D(Length * 0.5, 0.3), 90.f - Yaw, FLinearColor(0.5f, 0.48f, 0.44f));
		};
		const FVector2D H = CompoundHalf - FVector2D(2.0, 2.0);
		const FVector2D SW = Center + FVector2D(-H.X, -H.Y);
		const FVector2D SE = Center + FVector2D(H.X, -H.Y);
		const FVector2D NE = Center + FVector2D(H.X, H.Y);
		const FVector2D NW = Center + FVector2D(-H.X, H.Y);
		// North and south: the gates (12 m) on the approach roads and a breach to one side; east: the garage's service
		// gap and a breach; west: two breaches toward the market and the paddies.
		Run(NW, NE, { { H.X, 12.0 }, { H.X * 0.4, 5.0 } });
		Run(SW, SE, { { H.X, 12.0 }, { H.X * 1.6, 6.0 } });
		Run(SE, NE, { { H.Y * 0.38, 10.0 }, { H.Y * 1.45, 5.0 } });
		Run(SW, NW, { { H.Y * 0.7, 6.0 }, { H.Y * 1.5, 5.0 } });
		for (const double GateY : { -H.Y, H.Y })
		{
			for (const double Side : { -1.0, 1.0 })
			{
				const FMapFrame Pier = OnPaving(Kit, Center + FVector2D(Side * 6.6, GateY), 0.f);
				Kit.Box(Pier, EMapSurface::Stone, FVector(0.f, 0.f, 150.f), FVector(110.f, 110.f, 300.f));
				Kit.Box(Pier, EMapSurface::Trim, FVector(0.f, 0.f, 310.f), FVector(130.f, 130.f, 20.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
				Kit.Box(Pier, EMapSurface::Stone, FVector(0.f, 0.f, 335.f), FVector(90.f, 90.f, 30.f));
				Kit.Box(Pier, EMapSurface::Stone, FVector(0.f, 0.f, 360.f), FVector(60.f, 60.f, 20.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
		}
	}

	/** A raised stone planter with clipped shrubs, cover across the forecourt. */
	void Planter(FIronveilMapKit& Kit, const FVector2D& P, float Yaw, float Length, FRandomStream& Random)
	{
		const FMapFrame Frame = OnPaving(Kit, P, Yaw);
		Kit.Box(Frame, EMapSurface::Stone, FVector(0.f, 0.f, 35.f), FVector(Length, 180.f, 80.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(0.f, 0.f, 72.f), FVector(Length - 30.f, 150.f, 8.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		for (float X = -Length * 0.5f + 90.f; X < Length * 0.5f - 60.f; X += 140.f)
		{
			Kit.Mesh(Random.FRand() < 0.5f ? EMapMesh::Bush : EMapMesh::Bush2, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Frame.World(FVector(X, 0.f, 70.f)),
				FVector(Random.FRandRange(0.5f, 0.65f))), EMapCollision::None, EMapCull::Small, nullptr, false);
		}
		Kit.Reserve(P, FVector2D(Length / 200.0 + 0.5, 1.4), Yaw, 0.5);
	}

	/**
	 * The palace's old outer gardens on the flanks of its raised ground, long gone wild: clumps of mango and rain trees,
	 * overgrown hedges and broken stretches of garden wall, all round, so the compound can be reached under cover from
	 * every side and no one holds it unchallenged.
	 */
	int32 OuterGrounds(FIronveilMapKit& Kit, const FVector2D& Center, FRandomStream& Random)
	{
		int32 Placed = 0;
		for (int32 Attempt = 0; Attempt < 200 && Placed < 26; ++Attempt)
		{
			// Somewhere in the band 6 to 38 m outside the compound wall, on one of its four sides.
			const double Out = Random.FRandRange(6.0, 38.0);
			const double Along = Random.FRandRange(-1.0, 1.0);
			FVector2D P;
			switch (Random.RandRange(0, 3))
			{
			case 0: P = Center + FVector2D(Along * (CompoundHalf.X + Out), CompoundHalf.Y + Out); break;
			case 1: P = Center + FVector2D(Along * (CompoundHalf.X + Out), -CompoundHalf.Y - Out); break;
			case 2: P = Center + FVector2D(CompoundHalf.X + Out, Along * (CompoundHalf.Y + Out)); break;
			default: P = Center + FVector2D(-CompoundHalf.X - Out, Along * (CompoundHalf.Y + Out)); break;
			}
			if (!Kit.IsFree(P, 4.0) || Kit.Geography.RoadDistance(P) < 6.0 || Kit.Geography.IsWater(P, 40.f) || Kit.Geography.SlopeAt(P) > 0.2f)
			{
				continue;
			}
			const float Yaw = Random.FRandRange(0.f, 180.f);
			const FVector2D Dir(FMath::Sin(FMath::DegreesToRadians(Yaw)), FMath::Cos(FMath::DegreesToRadians(Yaw)));
			const float Roll = Random.FRand();
			if (Roll < 0.45f)
			{
				// One or two trees together, each its own kind and size, never crowding another.
				const EMapMesh Kinds[] = { EMapMesh::TreeBroad, EMapMesh::TreeBroad2, EMapMesh::TreeRain2, EMapMesh::TreeBroad3 };
				const int32 Trees = Random.RandRange(1, 2);
				for (int32 Tree = 0; Tree < Trees; ++Tree)
				{
					const FVector2D T = P + Dir * (Tree * 10.0) + FVector2D(Random.FRandRange(-1.5, 1.5), Random.FRandRange(-1.5, 1.5));
					const EMapMesh Kind = Kinds[Random.RandRange(0, 3)];
					const float Scale = Random.FRandRange(0.95f, 1.12f);
					if (!Kit.IsFree(T, 1.5) || Kit.Geography.RoadDistance(T) < 4.0 || !Kit.ClearOfStructures(T, IronveilMapFoliage::CrownRadius(Kind) * 0.8)
						|| !Kit.HasRoomForTree(T, IronveilMapFoliage::CrownRadius(Kind) * Scale))
					{
						continue;
					}
					Kit.Mesh(Kind, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(T, -15.f),
						FVector(Scale)), EMapCollision::Block, EMapCull::Tree, nullptr, true);
					Kit.Marks.AddDot(T, 4.f, FLinearColor(0.3f, 0.45f, 0.25f));
					Kit.Reserve(T, FVector2D(1.0), 0.f, 0.5);
				}
			}
			else if (Roll < 0.72f)
			{
				// An overgrown hedge, waist to head high: hides a crouching player, stops nothing.
				const int32 Bushes = Random.RandRange(4, 7);
				for (int32 Bush = 0; Bush < Bushes; ++Bush)
				{
					const FVector2D B = P + Dir * ((Bush - (Bushes - 1) * 0.5) * 1.6) + FVector2D(Random.FRandRange(-0.3, 0.3), Random.FRandRange(-0.3, 0.3));
					Kit.Mesh(Random.FRand() < 0.5f ? EMapMesh::Bush : EMapMesh::Bush2, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(B, -8.f),
						FVector(Random.FRandRange(1.0f, 1.3f))), EMapCollision::None, EMapCull::Small, nullptr, false);
					Kit.Marks.AddDot(B, 1.2f, FLinearColor(0.32f, 0.47f, 0.26f));
				}
				Kit.Reserve(P, FVector2D(Bushes * 0.8 + 0.5, 1.2), Yaw, 0.5);
			}
			else
			{
				// A stretch of the old garden wall, broken: waist-high stone with gaps, to vault and to shoot over. Each
				// piece stands on its own ground and reaches down into it.
				const int32 Pieces = Random.RandRange(2, 4);
				for (int32 Piece = 0; Piece < Pieces; ++Piece)
				{
					if (Piece > 0 && Random.FRand() < 0.3f)
					{
						continue;
					}
					const float Height = Random.FRandRange(80.f, 120.f);
					const FVector2D Q = P + Dir * ((Piece - (Pieces - 1) * 0.5) * 3.2);
					const FMapFrame Frame(Kit.Geography.GroundAt(Q, -10.f), Yaw);
					Kit.Box(Frame, EMapSurface::Stone, FVector(0.f, 0.f, Height * 0.5f - 10.f), FVector(300.f, 40.f, Height + 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
					Kit.Box(Frame, EMapSurface::Trim, FVector(0.f, 0.f, Height + 14.f), FVector(304.f, 50.f, 8.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
				}
				Kit.Reserve(P, FVector2D(Pieces * 1.6 + 0.5, 0.8), Yaw, 0.5);
				Kit.Marks.AddRect(P, FVector2D(Pieces * 1.6, 0.3), 90.f - Yaw, FLinearColor(0.5f, 0.48f, 0.44f));
			}
			++Placed;
		}
		return Placed;
	}

	/** A slab or two of fallen masonry and broken stone: the palace has stood empty a long time. */
	void Debris(FIronveilMapKit& Kit, const FVector2D& P, FRandomStream& Random)
	{
		const FMapFrame Frame = OnPaving(Kit, P, Random.FRandRange(0.f, 360.f));
		for (int32 Piece = 0; Piece < 4; ++Piece)
		{
			const FVector Size(Random.FRandRange(60.f, 160.f), Random.FRandRange(50.f, 120.f), Random.FRandRange(20.f, 45.f));
			Kit.Box(Frame, Piece % 2 ? EMapSurface::PlasterOchre : EMapSurface::Stone, FVector(Random.FRandRange(-150.f, 150.f), Random.FRandRange(-120.f, 120.f), Size.Z * 0.4f), Size,
				FQuat(FRotator(Random.FRandRange(-14.f, 14.f), Random.FRandRange(0.f, 180.f), Random.FRandRange(-10.f, 10.f))), EMapCollision::Block, EMapCull::Small);
		}
		Kit.Reserve(P, FVector2D(2.0), 0.f, 0.3);
	}
}

void IronveilMapPalace::Build(FIronveilMapKit& Kit)
{
	using namespace IronveilMapPalaceDetail;
	FRandomStream Random(12000);
	const FVector2D Center = IronveilMapLayout::PalaceCenter;
	const float Ground = Kit.Geography.HeightAt(Center);

	// Paved edge to edge in concrete over its raised ground, a darker band round the edge and down the middle.
	{
		const FVector2D World = FGeo::ToWorld2D(Center);
		// World X runs along the map's y, world Y along its x.
		Kit.Box(EMapSurface::Paving, FVector(World.X, World.Y, Ground - 10.f), FVector(CompoundHalf.Y * 200.0, CompoundHalf.X * 200.0, 30.f), FQuat::Identity, EMapCollision::Block,
			EMapCull::Never);
		// The joints between the slabs, every 4 m each way, and a darker kerb band round the edge.
		for (double Along = -CompoundHalf.X + 4.0; Along < CompoundHalf.X; Along += 4.0)
		{
			Kit.Box(EMapSurface::ConcreteDark, FVector(World.X, World.Y + Along * 100.0, Ground + 5.5f), FVector(CompoundHalf.Y * 200.0, 4.f, 1.f), FQuat::Identity, EMapCollision::None,
				EMapCull::Prop);
		}
		for (double Along = -CompoundHalf.Y + 4.0; Along < CompoundHalf.Y; Along += 4.0)
		{
			Kit.Box(EMapSurface::ConcreteDark, FVector(World.X + Along * 100.0, World.Y, Ground + 5.5f), FVector(4.f, CompoundHalf.X * 200.0, 1.f), FQuat::Identity, EMapCollision::None,
				EMapCull::Prop);
		}
		Kit.Marks.AddRect(Center, CompoundHalf, 0.f, PavingMark);
	}
	CompoundWall(Kit, Center, Random);

	// The palace in the middle of the southern half, its front over the forecourt to the north gate.
	const FVector2D PalaceAt = Center + FVector2D(0.0, -4.0);
	Palace(Kit, PalaceAt, Ground + 5.f);

	// The forecourt: the dry fountain on the way from the north gate, planters either side, lamp posts (one down),
	// and the cars left when the household fled.
	Fountain(Kit, Center + FVector2D(0.0, 36.0));
	for (const double Side : { -1.0, 1.0 })
	{
		Planter(Kit, Center + FVector2D(Side * 22.0, 30.0), 0.f, 900.f, Random);
		Planter(Kit, Center + FVector2D(Side * 22.0, 48.0), 0.f, 700.f, Random);
		for (const double Y : { 24.0, 40.0, 54.0 })
		{
			const bool bDown = Side > 0.0 && Y > 50.0;
			const FMapFrame Lamp = OnPaving(Kit, Center + FVector2D(Side * 11.0, Y), bDown ? 20.f : 0.f);
			if (bDown)
			{
				Kit.Box(Lamp, EMapSurface::PaintBlack, FVector(0.f, 230.f, 12.f), FVector(14.f, 460.f, 14.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				continue;
			}
			Kit.Box(Lamp, EMapSurface::PaintBlack, FVector(0.f, 0.f, 230.f), FVector(14.f, 14.f, 460.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			Kit.Box(Lamp, EMapSurface::PaintWhite, FVector(0.f, 0.f, 470.f), FVector(40.f, 40.f, 50.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		}
	}
	PalaceCar(Kit, Kit.Geography.GroundAt(Center + FVector2D(-13.0, 22.0), 5.f), 70.f, EMapSurface::PaintBlack);
	PalaceCar(Kit, Kit.Geography.GroundAt(Center + FVector2D(14.0, 56.0), 5.f), 196.f, EMapSurface::PaintWhite);
	Debris(Kit, Center + FVector2D(-30.0, 18.0), Random);
	Debris(Kit, Center + FVector2D(32.0, -30.0), Random);
	Debris(Kit, Center + FVector2D(-46.0, -52.0), Random);
	Debris(Kit, Center + FVector2D(40.0, 54.0), Random);
	// The open ground either side of the palace and behind it: statues on their plinths (two fallen), a broken
	// pergola, a lorry and a staff car left behind, and sandbags where the guard made a last stand at the south gate.
	for (const FVector2D& Offset : { FVector2D(-42.0, 8.0), FVector2D(42.0, 8.0), FVector2D(-42.0, -26.0), FVector2D(42.0, -22.0), FVector2D(-18.0, -48.0), FVector2D(22.0, -52.0) })
	{
		const FMapFrame Plinth = OnPaving(Kit, Center + Offset, 0.f);
		Kit.Box(Plinth, EMapSurface::Stone, FVector(0.f, 0.f, 70.f), FVector(160.f, 160.f, 140.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Plinth, EMapSurface::Trim, FVector(0.f, 0.f, 145.f), FVector(180.f, 180.f, 12.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		if (Offset.Y < -45.0)
		{
			// Fallen: the figure lies broken beside its plinth.
			Kit.Cylinder(EMapSurface::PlasterWhite, Plinth.World(FVector(150.f, 80.f, 35.f)), 70.f, 200.f, Plinth.Rotation(FQuat(FVector::RightVector, UE_HALF_PI)), EMapCollision::Block,
				EMapCull::Prop);
			continue;
		}
		Kit.Cylinder(EMapSurface::PlasterWhite, Plinth.World(FVector(0.f, 0.f, 250.f)), 60.f, 200.f, Plinth.Rotation(), EMapCollision::Block, EMapCull::Prop);
		Kit.Mesh(EMapMesh::Sphere, FTransform(FRotator::ZeroRotator, Plinth.World(FVector(0.f, 0.f, 370.f)), FVector(0.5f)), EMapCollision::Block, EMapCull::Prop,
			Kit.Art.Surface(EMapSurface::PlasterWhite));
		Kit.Reserve(Center + Offset, FVector2D(1.2), 0.f, 0.3);
	}
	{
		// The pergola over the rear walk, half its beams down.
		const FMapFrame Pergola = OnPaving(Kit, Center + FVector2D(0.0, -36.0), 0.f);
		for (const float X : { -500.f, 0.f, 500.f })
		{
			for (const float Y : { -180.f, 180.f })
			{
				Kit.Box(Pergola, EMapSurface::Stone, FVector(X, Y, 140.f), FVector(40.f, 40.f, 280.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
		}
		for (const float X : { -500.f, -250.f, 0.f })
		{
			Kit.Box(Pergola, EMapSurface::WoodDark, FVector(X, 0.f, 290.f), FVector(24.f, 440.f, 20.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Box(Pergola, EMapSurface::WoodDark, FVector(320.f, 60.f, 140.f), FVector(24.f, 440.f, 20.f), FQuat(FRotator(38.f, 10.f, 0.f)), EMapCollision::Block, EMapCull::Prop);
		Kit.Reserve(Center + FVector2D(0.0, -36.0), FVector2D(5.5, 2.5), 0.f, 0.3);
	}
	IronveilMapBuild::Vehicle(Kit, Kit.Geography.GroundAt(Center + FVector2D(-33.0, -55.0), 5.f), 15.f, false, 12040);
	PalaceCar(Kit, Kit.Geography.GroundAt(Center + FVector2D(44.0, -6.0), 5.f), 160.f, EMapSurface::ContainerRed);
	SandbagArc(Kit, OnPaving(Kit, Center + FVector2D(10.0, -CompoundHalf.Y + 14.0), 0.f), FVector::ZeroVector, 320.f, 7, 260.f);
	Kit.Loot(Kit.Geography.GroundAt(Center + FVector2D(4.0, 46.0), 5.f), ELootTier::Good, Random);

	// The staff's quarters along the west side, each its own build, facing the forecourt; the kitchen block on the
	// east; a gatehouse at each gate.
	struct FStaff { FVector2D Offset; float Width; float Depth; int32 Floors; FBuildingSpec::ERoof Roof; EMapSurface Wall; EMapSurface RoofLook; };
	const FStaff Staff[] = {
		{ { -60.0, 40.0 }, 1200.f, 850.f, 2, FBuildingSpec::ERoof::Flat, EMapSurface::PlasterCream, EMapSurface::Concrete },
		{ { -62.0, -4.0 }, 1000.f, 900.f, 2, FBuildingSpec::ERoof::Gable, EMapSurface::PlasterWhite, EMapSurface::RoofTile },
		{ { -60.0, -44.0 }, 1100.f, 750.f, 1, FBuildingSpec::ERoof::Gable, EMapSurface::PlasterOchre, EMapSurface::RoofTile },
	};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Staff); ++Index)
	{
		FBuildingSpec Spec;
		Spec.Center = Center + Staff[Index].Offset;
		Spec.Label = TEXT("Palace staff quarters");
		Spec.Yaw = ToEast;
		Spec.Width = Staff[Index].Width;
		Spec.Depth = Staff[Index].Depth;
		Spec.Floors = Staff[Index].Floors;
		Spec.FloorHeight = 310.f;
		Spec.Wall = Staff[Index].Wall;
		Spec.Roof = Staff[Index].RoofLook;
		Spec.RoofKind = Staff[Index].Roof;
		Spec.RoofPitch = 30.f;
		Spec.bRoofAccess = Staff[Index].Roof == FBuildingSpec::ERoof::Flat;
		Spec.bDoorCanopy = Index == 1;
		Spec.DoorAt = 0.5f;
		Spec.Loot = ELootTier::Medium;
		Spec.LootTheme = ELootTheme::Residential;
		Spec.LootSpotsPerFloor = 2;
		Spec.Seed = 12010 + Index;
		Spec.MapColor = FLinearColor(0.7f, 0.6f, 0.45f);
		Building(Kit, Spec);
	}
	{
		FBuildingSpec Kitchen;
		Kitchen.Center = Center + FVector2D(62.0, 26.0);
		Kitchen.Label = TEXT("Palace kitchens");
		Kitchen.Yaw = ToWest;
		Kitchen.Width = 1400.f;
		Kitchen.Depth = 900.f;
		Kitchen.FloorHeight = 340.f;
		Kitchen.Wall = EMapSurface::BrickRed;
		Kitchen.RoofKind = FBuildingSpec::ERoof::Flat;
		Kitchen.bRoofTanks = true;
		Kitchen.DoorAt = 0.4f;
		Kitchen.Loot = ELootTier::Medium;
		Kitchen.LootTheme = ELootTheme::Commercial;
		Kitchen.LootSpotsPerFloor = 2;
		Kitchen.Seed = 12020;
		Kitchen.MapColor = FLinearColor(0.62f, 0.38f, 0.3f);
		Kitchen.Plan = FBuildingSpec::EPlan::Open;
		Kitchen.Use = FBuildingSpec::EUse::Store;
		Building(Kit, Kitchen);
	}
	for (const double GateY : { -1.0, 1.0 })
	{
		FBuildingSpec Gatehouse;
		Gatehouse.Center = Center + FVector2D(-14.0, GateY * (CompoundHalf.Y - 9.0));
		Gatehouse.Label = TEXT("Palace gatehouse");
		Gatehouse.Yaw = ToEast;
		Gatehouse.Width = 600.f;
		Gatehouse.Depth = 500.f;
		Gatehouse.FloorHeight = 300.f;
		Gatehouse.Wall = EMapSurface::Stone;
		Gatehouse.RoofKind = FBuildingSpec::ERoof::Flat;
		Gatehouse.DoorAt = 0.5f;
		Gatehouse.Loot = ELootTier::Medium;
		Gatehouse.LootTheme = ELootTheme::Military;
		Gatehouse.Seed = 12030 + (GateY > 0.0 ? 1 : 0);
		Gatehouse.MapColor = FLinearColor(0.6f, 0.56f, 0.5f);
		Building(Kit, Gatehouse);
	}
	// The garage on the east side, its bays open to the yard by the south gate.
	Garage(Kit, Center + FVector2D(58.0, -42.0), ToWest, Random);
	const int32 Grounds = OuterGrounds(Kit, Center, Random);
	UE_LOG(LogIronveilContent, Display, TEXT("Palace: on its raised ground at (%.0f, %.0f), %.1f m up, paved, the palace on its podium, staff quarters, kitchens, gatehouses and garage; %d tree clumps, hedges and broken walls round it."),
		Center.X, Center.Y, Ground / 100.f, Grounds);
}

void IronveilMapPalace::AddShowcaseItems(FIronveilShowcaseList& Out)
{
	using namespace IronveilMapPalaceDetail;
	using IronveilMapShowcase::FaceWalk;
	Out.Add({ TEXT("Landmarks"), TEXT("Palace on its podium"), FVector2D(66.0, 52.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Palace(Kit, Center, Kit.Geography.HeightAt(Center));
	} });
	Out.Add({ TEXT("Sheds and huts"), TEXT("Palace garage"), FVector2D(18.0, 12.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(6401);
		Garage(Kit, Center, FaceWalk, Random);
	} });
	Out.Add({ TEXT("Props"), TEXT("Dry fountain"), FVector2D(16.0, 16.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { Fountain(Kit, Center); } });
	Out.Add({ TEXT("Props"), TEXT("Stone planter"), FVector2D(10.0, 3.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(6402);
		Planter(Kit, Center, 0.f, 900.f, Random);
	} });
	Out.Add({ TEXT("Props"), TEXT("Masonry debris"), FVector2D(6.0, 6.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(6403);
		Debris(Kit, Center, Random);
	} });
	Out.Add({ TEXT("Props"), TEXT("Roof pavilion"), FVector2D(5.0, 5.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { RoofPavilion(Kit, Kit.Geography.GroundAt(Center), 320.f); } });
	for (const EMapSurface Paint : { EMapSurface::PaintBlack, EMapSurface::PaintWhite, EMapSurface::ContainerRed })
	{
		Out.Add({ TEXT("Vehicles, boats and aircraft"), TEXT("Saloon car"), FVector2D(6.0, 3.0), [Paint](FIronveilMapKit& Kit, const FVector2D& Center)
		{
			PalaceCar(Kit, Kit.Geography.GroundAt(Center, 5.f), 0.f, Paint);
		} });
	}
}
