#include "IronveilMapQuarry.h"
#include "IronveilMapShowcase.h"

#include "IronveilEditorAssets.h"
#include "IronveilMapGeography.h"
#include "IronveilMapKit.h"
#include "IronveilMapLayout.h"

// Helpers in a named namespace: the editor module builds in unity mode, where the map's other files keep helpers of
// the same names in their anonymous namespaces.
namespace IronveilMapQuarryDetail
{
	using FGeo = FIronveilMapGeography;
	using namespace IronveilMapBuild;

	/** Local X runs north, local Y east toward the rock face. */
	constexpr float ToWest = 0.f;
	/** The quarry floor's half size (cm): its levelled ground (IronveilMapGeography). */
	const FVector2D FloorHalf(3500.f, 4000.f);

	void Beam(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapSurface Look, const FVector& A, const FVector& B, float Thickness, float Height, EMapCollision Collision,
		EMapCull Cull = EMapCull::Prop)
	{
		const FVector Span = B - A;
		const float Length = Span.Size();
		if (Length > 1.f)
		{
			Kit.Box(Frame, Look, (A + B) * 0.5f, FVector(Length, Thickness, Height), FRotationMatrix::MakeFromX(Span).ToQuat(), Collision, Cull);
		}
	}

	/** The ground under a local point of Frame, in local height. */
	float LocalGround(const FIronveilMapKit& Kit, const FMapFrame& Frame, float X, float Y)
	{
		const FVector World = Frame.World(FVector(X, Y, 0.f));
		return Kit.Geography.HeightAt(FGeo::FromWorld2D(FVector2D(World))) - Frame.World(FVector::ZeroVector).Z;
	}

	/** A tracked excavator, its arm raised over the floor. */
	void Excavator(FIronveilMapKit& Kit, const FMapFrame& Frame)
	{
		for (const float Side : { -1.f, 1.f })
		{
			Kit.Box(Frame, EMapSurface::PaintBlack, FVector(0.f, Side * 140.f, 50.f), FVector(460.f, 80.f, 100.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		const FMapFrame Body = Frame.Child(FVector(0.f, 0.f, 100.f), 25.f);
		Kit.Box(Body, EMapSurface::CraneYellow, FVector(-40.f, 0.f, 80.f), FVector(340.f, 260.f, 160.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Body, EMapSurface::CraneYellow, FVector(90.f, 80.f, 230.f), FVector(150.f, 100.f, 140.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Body, EMapSurface::Window, FVector(90.f, 80.f, 240.f), FVector(156.f, 104.f, 70.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		const FVector Shoulder(140.f, -40.f, 190.f);
		const FVector Elbow(520.f, -40.f, 520.f);
		const FVector Wrist(700.f, -40.f, 160.f);
		Beam(Kit, Body, EMapSurface::CraneYellow, Shoulder, Elbow, 50.f, 60.f, EMapCollision::Block);
		Beam(Kit, Body, EMapSurface::CraneYellow, Elbow, Wrist, 40.f, 45.f, EMapCollision::Block);
		Kit.Box(Body, EMapSurface::RustDark, Wrist + FVector(20.f, 0.f, -40.f), FVector(110.f, 120.f, 90.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
	}

	/** A gravel heap: stacked rings of earth, wide at the foot, rounded on top. */
	void Heap(FIronveilMapKit& Kit, const FVector& Base, float Radius, float Height)
	{
		constexpr int32 Rings = 5;
		for (int32 Ring = 0; Ring < Rings; ++Ring)
		{
			const float T = static_cast<float>(Ring) / Rings;
			Kit.Cylinder(EMapSurface::Earth, Base + FVector(0.f, 0.f, Height * (T + 0.5f / Rings) - 10.f), Radius * 2.f * (1.f - T * 0.85f), Height / Rings + 20.f, FQuat::Identity,
				EMapCollision::Block, EMapCull::Prop);
		}
	}

	/**
	 * The crusher: a hopper on four legs over the crushing box, a conveyor climbing to it from the floor, another
	 * carrying gravel out to its heap.
	 */
	void Crusher(FIronveilMapKit& Kit, const FMapFrame& Frame)
	{
		constexpr float Top = 650.f;
		for (const FVector2D& Leg : { FVector2D(-220.f, -220.f), FVector2D(220.f, -220.f), FVector2D(-220.f, 220.f), FVector2D(220.f, 220.f) })
		{
			Kit.Box(Frame, EMapSurface::RustDark, FVector(Leg.X, Leg.Y, Top * 0.5f), FVector(36.f, 36.f, Top), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		}
		for (const float Z : { 200.f, 430.f })
		{
			Kit.Box(Frame, EMapSurface::RustDark, FVector(0.f, -220.f, Z), FVector(470.f, 20.f, 20.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			Kit.Box(Frame, EMapSurface::RustDark, FVector(0.f, 220.f, Z), FVector(470.f, 20.f, 20.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Box(Frame, EMapSurface::CraneYellow, FVector(0.f, 0.f, 230.f), FVector(300.f, 300.f, 220.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		// The hopper: a box flaring out on top.
		Kit.Box(Frame, EMapSurface::Rust, FVector(0.f, 0.f, Top + 110.f), FVector(520.f, 520.f, 220.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		// The conveyors: belts on frames, one up to the hopper, one out to the heap.
		Beam(Kit, Frame, EMapSurface::PaintBlack, FVector(-1700.f, 0.f, 90.f), FVector(-260.f, 0.f, Top + 200.f), 90.f, 25.f, EMapCollision::Block, EMapCull::Building);
		Beam(Kit, Frame, EMapSurface::PaintBlack, FVector(160.f, 0.f, 200.f), FVector(1500.f, 0.f, 560.f), 80.f, 25.f, EMapCollision::Block, EMapCull::Building);
		for (const float X : { -1300.f, -800.f })
		{
			const float Z = FMath::GetMappedRangeValueClamped(FVector2f(-1700.f, -260.f), FVector2f(90.f, Top + 200.f), X);
			Kit.Box(Frame, EMapSurface::RustDark, FVector(X, 0.f, Z * 0.5f), FVector(16.f, 70.f, Z), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Box(Frame, EMapSurface::RustDark, FVector(900.f, 0.f, 210.f), FVector(16.f, 70.f, 420.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Heap(Kit, Frame.World(FVector(1700.f, 0.f, -20.f)), 520.f, 520.f);
	}
}

void IronveilMapQuarry::Build(FIronveilMapKit& Kit)
{
	using namespace IronveilMapQuarryDetail;
	FRandomStream Random(14000);
	const FVector2D Center = IronveilMapLayout::QuarryCenter;
	const FVector Ground = Kit.Geography.GroundAt(Center);
	const FMapFrame Frame(Ground, ToWest);
	Kit.Footprint(Center, FVector2D(FloorHalf.X, FloorHalf.Y) / 100.0, ToWest, FLinearColor(0.62f, 0.58f, 0.5f));
	Kit.Marks.AddRect(Center, FVector2D(FloorHalf.Y, FloorHalf.X) / 100.0, 0.f, FLinearColor(0.66f, 0.62f, 0.54f));

	// Broken rock at the foot of the face, fallen from it.
	for (float X = -FloorHalf.X + 300.f; X < FloorHalf.X - 300.f; X += 520.f)
	{
		const float Scale = Random.FRandRange(0.9f, 1.8f);
		const FVector Spot = Frame.World(FVector(X + Random.FRandRange(-150.f, 150.f), FloorHalf.Y - Random.FRandRange(150.f, 450.f), -30.f * Scale));
		Kit.Mesh(EMapMesh::Rock, FTransform(FRotator(Random.FRandRange(-10.f, 10.f), Random.FRandRange(0.f, 360.f), 0.f), Spot, FVector(Scale)), EMapCollision::Block, EMapCull::Prop);
	}

	// The haul ramp up the face along the quarry's north side: from the floor east and up to the land above it.
	{
		const float RampX = FloorHalf.X - 500.f;
		const float StartY = -1200.f;
		const float EndY = FloorHalf.Y + 1100.f;
		const float Rise = LocalGround(Kit, Frame, RampX, EndY);
		if (Rise > 300.f)
		{
			const int32 Pieces = FMath::CeilToInt((EndY - StartY) / 500.f);
			for (int32 Piece = 0; Piece < Pieces; ++Piece)
			{
				const float Y0 = StartY + (EndY - StartY) * Piece / Pieces;
				const float Y1 = StartY + (EndY - StartY) * (Piece + 1) / Pieces;
				const float Z0 = Rise * Piece / Pieces;
				const float Z1 = Rise * (Piece + 1) / Pieces;
				Beam(Kit, Frame, EMapSurface::Rock, FVector(RampX, Y0, Z0 - 60.f), FVector(RampX, Y1, Z1 - 60.f), 700.f, 120.f, EMapCollision::Block, EMapCull::Building);
				// A kerb of boulders along its open (south) edge.
				if (Piece % 2 == 0)
				{
					const FVector Kerb = Frame.World(FVector(RampX - 330.f, (Y0 + Y1) * 0.5f, (Z0 + Z1) * 0.5f));
					Kit.Box(EMapSurface::Rock, Kerb + FVector(0.f, 0.f, 20.f), FVector(90.f, 140.f, 70.f), Frame.Rotation(FQuat(FVector::UpVector, Random.FRandRange(-0.3f, 0.3f))),
						EMapCollision::Block, EMapCull::Prop);
				}
			}
			Kit.Route(TEXT("Quarry: up the haul ramp to the top of the face"), { Frame.World(FVector(RampX, StartY - 300.f, 0.f)), Frame.World(FVector(RampX, (StartY + EndY) * 0.5f, Rise * 0.5f)),
				Frame.World(FVector(RampX, EndY + 200.f, LocalGround(Kit, Frame, RampX, EndY + 200.f))) });
			Kit.Reserve(FGeo::FromWorld2D(FVector2D(Frame.World(FVector(RampX, (StartY + EndY) * 0.5f, 0.f)))), FVector2D((EndY - StartY) / 200.0, 4.0), 90.f, 0.5);
		}
	}

	// The crusher in the floor's south half, its gravel heap toward the floor's west edge; a second heap.
	Crusher(Kit, Frame.Child(FVector(-1600.f, 600.f, 0.f), -90.f));
	Heap(Kit, Frame.World(FVector(-2900.f, -700.f, -20.f)), 420.f, 380.f);

	// Cut blocks waiting to go: some single, some stacked two high (cover to crouch and stand behind).
	for (int32 Index = 0; Index < 9; ++Index)
	{
		const FVector Spot(Random.FRandRange(-2600.f, 1800.f), Random.FRandRange(-3000.f, 1800.f), 0.f);
		if (FMath::Abs(Spot.X + 1600.f) < 900.f && FMath::Abs(Spot.Y - 600.f) < 2200.f)
		{
			continue;
		}
		const FVector Size(Random.FRandRange(160.f, 300.f), Random.FRandRange(120.f, 200.f), Random.FRandRange(110.f, 160.f));
		const FQuat Turn(FVector::UpVector, Random.FRandRange(-0.4f, 0.4f));
		Kit.Box(Frame, EMapSurface::Stone, Spot + FVector(0.f, 0.f, Size.Z * 0.5f - 5.f), Size, Turn, EMapCollision::Block, EMapCull::Prop);
		if (Index % 3 == 0)
		{
			Kit.Box(Frame, EMapSurface::Stone, Spot + FVector(30.f, -10.f, Size.Z + 50.f), Size * FVector(0.7f, 0.8f, 0.7f), Turn, EMapCollision::Block, EMapCull::Prop);
		}
	}
	Excavator(Kit, Frame.Child(FVector(800.f, 2200.f, 0.f), 200.f));
	Vehicle(Kit, Frame.World(FVector(-200.f, -1200.f, 0.f)), Frame.Rotation().Rotator().Yaw + 70.f, false, 14001);

	// The site office: a cabin by the way in.
	FBuildingSpec Office;
	Office.Center = Center + FVector2D(-28.0, -26.0);
	Office.Label = TEXT("Quarry office");
	Office.Yaw = ToWest;
	Office.Width = 1000.f;
	Office.Depth = 450.f;
	Office.FloorHeight = 290.f;
	Office.Wall = EMapSurface::TinGrey;
	Office.Trim = EMapSurface::RustDark;
	Office.Roof = EMapSurface::TinRust;
	Office.RoofKind = FBuildingSpec::ERoof::Shed;
	Office.Loot = ELootTier::Medium;
	Office.LootTheme = ELootTheme::Industrial;
	Office.LootSpotsPerFloor = 2;
	Office.Seed = 14002;
	Office.MapColor = FLinearColor(0.6f, 0.6f, 0.6f);
	Building(Kit, Office);
	Kit.Loot(Frame.World(FVector(-400.f, 1400.f, 0.f)), ELootTier::Good, Random, ELootTheme::Industrial);
	Kit.Loot(Frame.World(FVector(1800.f, -900.f, 0.f)), ELootTier::Medium, Random, ELootTheme::Industrial);
	UE_LOG(LogIronveilContent, Display, TEXT("Quarry: floor at %.1f m under its face, the ramp, the crusher, the excavator and the office."), Ground.Z / 100.f);
}

void IronveilMapQuarry::AddShowcaseItems(FIronveilShowcaseList& Out)
{
	using namespace IronveilMapQuarryDetail;
	auto Frame = [](const FIronveilMapKit& Kit, const FVector2D& Center) { return FMapFrame(Kit.Geography.GroundAt(Center), IronveilMapShowcase::FaceWalk); };
	Out.Add({ TEXT("Vehicles, boats and aircraft"), TEXT("Tracked excavator"), FVector2D(10.0, 6.0), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { Excavator(Kit, Frame(Kit, Center)); } });
	Out.Add({ TEXT("Landmarks"), TEXT("Stone crusher and conveyors"), FVector2D(24.0, 12.0), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { Crusher(Kit, Frame(Kit, Center)); } });
	Out.Add({ TEXT("Rocks"), TEXT("Gravel heap"), FVector2D(10.0, 10.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { Heap(Kit, Kit.Geography.GroundAt(Center), 450.f, 300.f); } });
}
