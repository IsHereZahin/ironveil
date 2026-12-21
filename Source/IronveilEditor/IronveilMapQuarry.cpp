#include "IronveilMapQuarry.h"
#include "IronveilMapShowcase.h"

#include "IronveilEditorAssets.h"
#include "IronveilMapGeography.h"
#include "IronveilMapKit.h"
#include "IronveilMapLayout.h"
#include "IronveilMapProps.h"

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

	/** A gravel heap (EMapMesh::GravelHeap) Radius round its foot and Height high, sunk a little so its toe meets the ground; turned by where it stands. */
	void Heap(FIronveilMapKit& Kit, const FVector& Base, float Radius, float Height)
	{
		const float Turn = FMath::Frac(FMath::Abs(Base.X * 0.0013f + Base.Y * 0.0007f)) * 360.f;
		Kit.Mesh(EMapMesh::GravelHeap, FTransform(FRotator(0.f, Turn, 0.f), Base - FVector(0.f, 0.f, 8.f), FVector(Radius / 100.f, Radius / 100.f, Height / IronveilMapProps::GravelHeapHeight)),
			EMapCollision::Block, EMapCull::Building);
	}

	/**
	 * A conveyor from A to B (frame-local, the belt's line): a steel truss of two chords a side with diagonals between
	 * them, the belt on its idlers on top and its return rollers underneath, a drum at each end and an A-frame of legs to
	 * the floor every 5 m or so; Load, when set, is the gravel riding on the belt.
	 */
	void Conveyor(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& A, const FVector& B, float Width, const EMapSurface* Load)
	{
		const FVector Span = B - A;
		const float Length = Span.Size();
		const FVector Along = Span / Length;
		const FVector Side = FVector::CrossProduct(FVector::UpVector, Along).GetSafeNormal();
		const FVector Down = FVector::CrossProduct(Side, Along);
		constexpr float Depth = 60.f;
		for (const float S : { -1.f, 1.f })
		{
			const FVector Edge = Side * S * Width * 0.5f;
			Beam(Kit, Frame, EMapSurface::RustDark, A + Edge, B + Edge, 8.f, 22.f, EMapCollision::Block, EMapCull::Building);
			Beam(Kit, Frame, EMapSurface::RustDark, A + Edge + Down * Depth, B + Edge + Down * Depth, 8.f, 12.f, EMapCollision::None, EMapCull::Prop);
			const int32 Panels = FMath::Max(2, FMath::RoundToInt(Length / 150.f));
			for (int32 Panel = 0; Panel < Panels; ++Panel)
			{
				const FVector From = A + Along * (Length * Panel / Panels) + Edge + (Panel % 2 ? Down * Depth : FVector::ZeroVector);
				const FVector To = A + Along * (Length * (Panel + 1) / Panels) + Edge + (Panel % 2 ? FVector::ZeroVector : Down * Depth);
				Beam(Kit, Frame, EMapSurface::RustDark, From, To, 6.f, 6.f, EMapCollision::None, EMapCull::Small);
			}
		}
		// The belt, troughed over its idlers, and the rollers it comes back on.
		const FQuat Lay = FRotationMatrix::MakeFromXY(Along, Side).ToQuat();
		Kit.Box(Frame, EMapSurface::PaintBlack, (A + B) * 0.5f - Down * 14.f, FVector(Length, Width - 18.f, 4.f), Lay, EMapCollision::None, EMapCull::Prop);
		if (Load)
		{
			Kit.Box(Frame, *Load, (A + B) * 0.5f - Down * 18.f, FVector(Length * 0.94f, Width * 0.45f, 6.f), Lay, EMapCollision::None, EMapCull::Small);
		}
		const FQuat AcrossBelt = Frame.Rotation(FQuat::FindBetweenNormals(FVector::UpVector, Side));
		for (float At = 60.f; At < Length - 30.f; At += 240.f)
		{
			Kit.Cylinder(EMapSurface::Metal, Frame.World(A + Along * At + Down * (Depth - 12.f)), 12.f, Width - 14.f, AcrossBelt, EMapCollision::None, EMapCull::Small);
		}
		for (const FVector& End : { A, B })
		{
			Kit.Cylinder(EMapSurface::Metal, Frame.World(End - Down * 4.f), 44.f, Width - 10.f, AcrossBelt, EMapCollision::None, EMapCull::Prop);
		}
		// Legs: an A-frame to the floor wherever the truss is over 1.5 m up, every 5 m or so.
		for (float At = 250.f; At < Length - 150.f; At += 500.f)
		{
			const FVector Point = A + Along * At + Down * Depth;
			if (Point.Z < 150.f)
			{
				continue;
			}
			for (const float S : { -1.f, 1.f })
			{
				Beam(Kit, Frame, EMapSurface::RustDark, Point + Side * S * Width * 0.5f, FVector(Point.X, Point.Y, 0.f) + Side * S * (Width * 0.5f + 40.f), 12.f, 12.f,
					EMapCollision::Block, EMapCull::Prop);
			}
		}
	}

	/**
	 * The crusher: a jaw crusher on a braced steel tower under its hopper, a platform with railings round the hopper's
	 * mouth, a truss conveyor climbing to it from the floor and another carrying gravel out to its heap. Since the
	 * 2026-12-21 look-and-feel audit modelled to read as plant: the crusher's body with its two flywheels and the motor
	 * driving them through a belt guard, the hopper a flaring funnel of plate, the conveyors trusses with rollers, and
	 * conical heaps at gravel's angle of repose.
	 */
	void Crusher(FIronveilMapKit& Kit, const FMapFrame& Frame)
	{
		constexpr float Top = 650.f;
		constexpr float Leg = 260.f;
		// The tower: four legs, ties round it at two heights, and crossed braces on its two closed sides.
		for (const FVector2D& Corner : { FVector2D(-Leg, -Leg), FVector2D(Leg, -Leg), FVector2D(-Leg, Leg), FVector2D(Leg, Leg) })
		{
			Kit.Box(Frame, EMapSurface::RustDark, FVector(Corner.X, Corner.Y, Top * 0.5f), FVector(30.f, 30.f, Top), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		}
		for (const float Z : { 180.f, 430.f })
		{
			for (const float S : { -1.f, 1.f })
			{
				Kit.Box(Frame, EMapSurface::RustDark, FVector(0.f, S * Leg, Z), FVector(Leg * 2.f, 14.f, 20.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				Kit.Box(Frame, EMapSurface::RustDark, FVector(S * Leg, 0.f, Z), FVector(14.f, Leg * 2.f, 20.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
		}
		for (const float S : { -1.f, 1.f })
		{
			Beam(Kit, Frame, EMapSurface::RustDark, FVector(-Leg, S * Leg, 430.f), FVector(Leg, S * Leg, Top), 8.f, 8.f, EMapCollision::None, EMapCull::Small);
			Beam(Kit, Frame, EMapSurface::RustDark, FVector(Leg, S * Leg, 430.f), FVector(-Leg, S * Leg, Top), 8.f, 8.f, EMapCollision::None, EMapCull::Small);
		}
		// The jaw crusher on its beams: the body, a flywheel each side, the motor and its belt guard.
		Kit.Box(Frame, EMapSurface::RustDark, FVector(0.f, 0.f, 180.f), FVector(330.f, 330.f, 24.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::CraneYellow, FVector(0.f, 0.f, 300.f), FVector(240.f, 200.f, 220.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		Kit.Box(Frame, EMapSurface::CraneYellow, FVector(-90.f, 0.f, 430.f), FVector(60.f, 200.f, 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		const FQuat AxleAcross = Frame.Rotation(FQuat(FVector::ForwardVector, UE_HALF_PI));
		for (const float S : { -1.f, 1.f })
		{
			Kit.Cylinder(EMapSurface::PaintBlack, Frame.World(FVector(-30.f, S * 125.f, 340.f)), 170.f, 22.f, AxleAcross, EMapCollision::Block, EMapCull::Prop);
			Kit.Cylinder(EMapSurface::Metal, Frame.World(FVector(-30.f, S * 140.f, 340.f)), 40.f, 12.f, AxleAcross, EMapCollision::None, EMapCull::Small);
		}
		Kit.Box(Frame, EMapSurface::PaintGreen, FVector(110.f, 190.f, 245.f), FVector(110.f, 70.f, 70.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Beam(Kit, Frame, EMapSurface::CraneYellow, FVector(150.f, 150.f, 250.f), FVector(-30.f, 150.f, 340.f), 14.f, 50.f, EMapCollision::None, EMapCull::Prop);
		// The hopper (a funnel of plate flaring from the crusher's mouth to a rim 5.6 m square) on the platform.
		constexpr float Mouth = IronveilMapProps::HopperMouth;
		constexpr float Rim = IronveilMapProps::HopperRim;
		constexpr float Rise = IronveilMapProps::HopperRise;
		Kit.Mesh(EMapMesh::Hopper, FTransform(Frame.Rotation(), Frame.World(FVector(0.f, 0.f, Top))), EMapCollision::Block, EMapCull::Building);
		// The chute from the hopper's mouth down into the crusher's jaws.
		Kit.Box(Frame, EMapSurface::Rust, FVector(0.f, 0.f, 545.f), FVector(220.f, 200.f, 190.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		// The platform at the hopper's foot, its railing on three sides, open where the feed conveyor arrives.
		Slab(Kit, Frame, EMapSurface::Galvanised, FVector2D(-Leg - 60.f, -Leg - 60.f), FVector2D(Leg + 60.f, Leg + 60.f), Top, FBox2D(FVector2D(-Mouth, -Mouth), FVector2D(Mouth, Mouth)), 10.f);
		const float Edge = Leg + 55.f;
		// Each railing as the middle of its line and whether it runs along Y.
		const TPair<FVector2D, bool> Railings[] = { { FVector2D(Edge, 0.f), true }, { FVector2D(0.f, Edge), false }, { FVector2D(0.f, -Edge), false } };
		for (const TPair<FVector2D, bool>& Railing : Railings)
		{
			const FVector2D& Middle = Railing.Key;
			const bool bAlongY = Railing.Value;
			const FVector Size = bAlongY ? FVector(5.f, Edge * 2.f, 5.f) : FVector(Edge * 2.f, 5.f, 5.f);
			for (const float Z : { 55.f, 105.f })
			{
				Kit.Box(Frame, EMapSurface::Galvanised, FVector(Middle.X, Middle.Y, Top + Z), Size, FQuat::Identity, EMapCollision::None, EMapCull::Small);
			}
			for (const float At : { -1.f, -0.33f, 0.33f, 1.f })
			{
				const FVector Post = bAlongY ? FVector(Middle.X, At * Edge, Top + 52.f) : FVector(At * Edge, Middle.Y, Top + 52.f);
				Kit.Box(Frame, EMapSurface::Galvanised, Post, FVector(5.f, 5.f, 105.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
			}
		}
		// The conveyors: one up to the hopper's rim from the floor, one out from under the crusher to the heap.
		Conveyor(Kit, Frame, FVector(-1700.f, 0.f, 90.f), FVector(-Rim - 40.f, 0.f, Top + Rise + 20.f), 100.f, nullptr);
		const EMapSurface Gravel = EMapSurface::Gravel;
		Conveyor(Kit, Frame, FVector(150.f, 0.f, 110.f), FVector(1450.f, 0.f, 500.f), 90.f, &Gravel);
		// Its heaps at gravel's angle of repose (the heap's own 33 degrees, kept by scaling height with radius).
		Heap(Kit, Frame.World(FVector(1700.f, 0.f, 0.f)), 520.f, 520.f * 0.57f);
		Heap(Kit, Frame.World(FVector(1150.f, -480.f, 0.f)), 240.f, 240.f * 0.57f);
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

	// The crusher in the floor's south half, its gravel heap toward the floor's west edge.
	Crusher(Kit, Frame.Child(FVector(-1600.f, 600.f, 0.f), -90.f));

	// A cut block waiting to go, a second stacked on it (cover to crouch and stand behind), clear of the crusher.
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
		Kit.Box(Frame, EMapSurface::Stone, Spot + FVector(30.f, -10.f, Size.Z + 50.f), Size * FVector(0.7f, 0.8f, 0.7f), Turn, EMapCollision::Block, EMapCull::Prop);
		break;
	}

	// The site office: a cabin by the way in.
	FBuildingSpec Office;
	Office.Center = Center + FVector2D(-28.0, -26.0);
	Office.Label = TEXT("Quarry office");
	Office.Yaw = ToWest;
	Office.Width = 1000.f;
	Office.Depth = 560.f;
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
	UE_LOG(LogIronveilContent, Display, TEXT("Quarry: floor at %.1f m under its face, the ramp, the crusher, a cut block and the office."), Ground.Z / 100.f);
}

void IronveilMapQuarry::AddShowcaseItems(FIronveilShowcaseList& Out)
{
	using namespace IronveilMapQuarryDetail;
	auto Frame = [](const FIronveilMapKit& Kit, const FVector2D& Center) { return FMapFrame(Kit.Geography.GroundAt(Center), IronveilMapShowcase::FaceWalk); };
	Out.Add({ TEXT("Landmarks"), TEXT("Stone crusher and conveyors"), FVector2D(24.0, 12.0), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { Crusher(Kit, Frame(Kit, Center)); } });
	Out.Add({ TEXT("Rocks"), TEXT("Gravel heap"), FVector2D(10.0, 10.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { Heap(Kit, Kit.Geography.GroundAt(Center), 450.f, 450.f * 0.57f); } });
}
