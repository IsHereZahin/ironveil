#include "IronveilMapRiver.h"
#include "IronveilMapShowcase.h"

#include "IronveilEditorAssets.h"
#include "IronveilMapGeography.h"
#include "IronveilMapKit.h"

// Helpers in a named namespace: the editor module builds in unity mode, where the map's other files keep helpers of
// the same names in their anonymous namespaces.
namespace IronveilMapRiverDetail
{
	using FGeo = FIronveilMapGeography;
	using namespace IronveilMapBuild;

	/** A box from A to B (local), turned to lie along it, Thickness by Height across. */
	void Beam(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapSurface Look, const FVector& A, const FVector& B, float Thickness, float Height, EMapCollision Collision,
		EMapCull Cull = EMapCull::Building)
	{
		const FVector Span = B - A;
		const float Length = Span.Size();
		if (Length < 1.f)
		{
			return;
		}
		Kit.Box(Frame, Look, (A + B) * 0.5f, FVector(Length, Thickness, Height), FRotationMatrix::MakeFromX(Span).ToQuat(), Collision, Cull);
	}

	/**
	 * The frame a bridge is built in: X along its deck (east, from its west end), Y across, Z up from the road surface
	 * at its middle. The decks run east-west over the river.
	 */
	FMapFrame BridgeFrame(const FGeo::FBridge& Bridge)
	{
		const FVector2D Middle = FGeo::ToWorld2D(Bridge.Middle());
		return FMapFrame(FVector(Middle.X, Middle.Y, Bridge.DeckHeight), 90.f);
	}

	/** The ground under a point of the deck (local X, Y), in local height. */
	float GroundUnder(const FIronveilMapKit& Kit, const FMapFrame& Frame, float X, float Y)
	{
		const FVector World = Frame.World(FVector(X, Y, 0.f));
		return Kit.Geography.HeightAt(FGeo::FromWorld2D(FVector2D(World))) - Frame.World(FVector::ZeroVector).Z;
	}

	/**
	 * A solid abutment under each end of a deck: from the road down into the bank, so the deck never stands clear of the
	 * ground where it begins. Reach is how far in from each end it holds the deck (cm).
	 */
	void Abutments(FIronveilMapKit& Kit, const FMapFrame& Frame, float Length, float Width, float Reach, EMapSurface Look)
	{
		for (const float End : { -1.f, 1.f })
		{
			const float X = End * (Length * 0.5f - Reach * 0.5f);
			float Lowest = 0.f;
			for (float Along = -Reach * 0.5f; Along <= Reach * 0.5f; Along += Reach * 0.25f)
			{
				for (const float Y : { -Width * 0.5f, 0.f, Width * 0.5f })
				{
					Lowest = FMath::Min(Lowest, GroundUnder(Kit, Frame, X + Along, Y));
				}
			}
			const float Bottom = Lowest - 150.f;
			Kit.Box(Frame, Look, FVector(X, 0.f, (Bottom - 30.f) * 0.5f), FVector(Reach, Width + 80.f, -Bottom - 30.f));
		}
	}

	/**
	 * The Arch Bridge: the highway over the river on a concrete deck hung from two white steel arches, footpaths
	 * outside the arches behind steel balustrades, lamp posts, and the evacuation's last cars stalled on it for cover.
	 */
	void ArchBridge(FIronveilMapKit& Kit, const FGeo::FBridge& Bridge, int32 Seed)
	{
		FRandomStream Random(Seed);
		const FMapFrame Frame = BridgeFrame(Bridge);
		const float Length = static_cast<float>((Bridge.DeckEnd - Bridge.DeckStart) * 100.0);
		const float Width = Bridge.Width;
		constexpr float Footpath = 210.f;
		constexpr float Kerb = 18.f;
		const float RibY = Width * 0.5f - Footpath - 30.f;
		// The deck: a concrete box girder, the carriageway's asphalt, a raised footpath each side behind a kerb.
		Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, 0.f, -85.f), FVector(Length, Width, 150.f), FQuat::Identity, EMapCollision::Block, EMapCull::Never);
		Kit.Box(Frame, EMapSurface::Asphalt, FVector(0.f, 0.f, -5.f), FVector(Length, RibY * 2.f - 60.f, 10.f), FQuat::Identity, EMapCollision::Block, EMapCull::Never);
		for (const float Side : { -1.f, 1.f })
		{
			Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, Side * (Width * 0.5f - Footpath * 0.5f), Kerb * 0.5f - 10.f), FVector(Length, Footpath, Kerb + 20.f),
				FQuat::Identity, EMapCollision::Block, EMapCull::Building);
			// The ribs' plinth between the road and the footpath.
			Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(0.f, Side * RibY, 20.f), FVector(Length, 60.f, 60.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
			Railing(Kit, Frame, FVector(-Length * 0.5f, Side * (Width * 0.5f - 8.f), Kerb), FVector(Length * 0.5f, Side * (Width * 0.5f - 8.f), Kerb), EMapSurface::Metal);
		}
		// The centre line, dashed.
		for (float X = -Length * 0.5f + 300.f; X < Length * 0.5f - 300.f; X += 900.f)
		{
			Kit.Box(Frame, EMapSurface::PaintWhite, FVector(X, 0.f, 1.f), FVector(300.f, 15.f, 2.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		}
		// Under the deck, a girder down each side and cross-beams.
		for (const float Side : { -1.f, 1.f })
		{
			Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(0.f, Side * (Width * 0.5f - 120.f), -220.f), FVector(Length, 90.f, 140.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		}
		for (float X = -Length * 0.5f + 500.f; X < Length * 0.5f - 400.f; X += 1000.f)
		{
			Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(X, 0.f, -200.f), FVector(60.f, Width - 200.f, 100.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		}

		// The arches: a parabola 24 m over the deck from springings near each bank, in boxed steel segments, braced to
		// each other across the road where they are high enough to clear it, hangers down to the deck every 5 m.
		const float Half = Length * 0.5f - 550.f;
		constexpr float Rise = 2400.f;
		auto ArchZ = [&](float X) { return Rise * (1.f - FMath::Square(X / Half)); };
		constexpr int32 Segments = 28;
		for (const float Side : { -1.f, 1.f })
		{
			for (int32 Index = 0; Index < Segments; ++Index)
			{
				const float X0 = -Half + 2.f * Half * Index / Segments;
				const float X1 = -Half + 2.f * Half * (Index + 1) / Segments;
				Beam(Kit, Frame, EMapSurface::PaintWhite, FVector(X0, Side * RibY, ArchZ(X0) + 40.f), FVector(X1, Side * RibY, ArchZ(X1) + 40.f), 80.f, 120.f, EMapCollision::Block);
			}
			for (float X = -Half + 500.f; X < Half - 400.f; X += 500.f)
			{
				const float Top = ArchZ(X);
				if (Top > 260.f)
				{
					Kit.Box(Frame, EMapSurface::Metal, FVector(X, Side * RibY, (50.f + Top) * 0.5f), FVector(9.f, 9.f, Top - 50.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
				}
			}
			// The springings: concrete blocks the arch rises from.
			for (const float End : { -1.f, 1.f })
			{
				Kit.Box(Frame, EMapSurface::Concrete, FVector(End * Half, Side * RibY, 90.f), FVector(220.f, 140.f, 180.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
			}
		}
		for (int32 Index = 2; Index < Segments - 1; Index += 3)
		{
			const float X = -Half + 2.f * Half * Index / Segments;
			if (ArchZ(X) > 560.f)
			{
				Kit.Box(Frame, EMapSurface::PaintWhite, FVector(X, 0.f, ArchZ(X) + 40.f), FVector(60.f, RibY * 2.f, 60.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
			}
		}
		// Lamp posts on the footpaths, alternate sides.
		int32 Lamp = 0;
		for (float X = -Length * 0.5f + 800.f; X < Length * 0.5f - 600.f; X += 1600.f, ++Lamp)
		{
			const float Side = Lamp % 2 ? 1.f : -1.f;
			const float Y = Side * (Width * 0.5f - 40.f);
			Kit.Box(Frame, EMapSurface::PaintBlack, FVector(X, Y, Kerb + 400.f), FVector(16.f, 16.f, 800.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			Kit.Box(Frame, EMapSurface::PaintBlack, FVector(X, Y - Side * 70.f, Kerb + 790.f), FVector(20.f, 160.f, 12.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			Kit.Box(Frame, EMapSurface::PaintWhite, FVector(X, Y - Side * 130.f, Kerb + 776.f), FVector(40.f, 50.f, 14.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		}
		Abutments(Kit, Frame, Length, Width, 600.f, EMapSurface::Concrete);

		// The evacuation's last bus, stalled across the lanes (the map's one): cover on the way over, and what it carried.
		struct FStall { float X; float Y; float Turn; };
		const FStall Stalls[] = { { -1100.f, 260.f, -9.f } };
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Stalls); ++Index)
		{
			const FStall& Stall = Stalls[Index];
			if (FMath::Abs(Stall.X) > Length * 0.5f - 900.f)
			{
				continue;
			}
			Bus(Kit, Frame.World(FVector(Stall.X, Stall.Y, 0.f)), Frame.Rotation().Rotator().Yaw + Stall.Turn, Seed + 10 + Index);
			Kit.Loot(Frame.World(FVector(Stall.X + 300.f, -Stall.Y * 0.4f, 0.f)), ELootTier::Medium, Random);
		}
		Kit.Route(FString::Printf(TEXT("%s: across"), Bridge.Name), { Frame.World(FVector(-Length * 0.5f + 150.f, 0.f, 0.f)), Frame.World(FVector(-Length * 0.25f, -60.f, 0.f)),
			Frame.World(FVector(Length * 0.25f, 60.f, 0.f)), Frame.World(FVector(Length * 0.5f - 150.f, 0.f, 0.f)) });
		Kit.Route(FString::Printf(TEXT("%s: along the footpath"), Bridge.Name), { Frame.World(FVector(-Length * 0.5f + 150.f, Width * 0.5f - 100.f, Kerb)),
			Frame.World(FVector(Length * 0.5f - 150.f, Width * 0.5f - 100.f, Kerb)) });
	}

	/**
	 * The Old Timber Bridge: a plank deck on a trestle of braced timber bents standing in the river, timber railings,
	 * lanterns on posts and a little roofed rest in the middle, as the delta's old bridges were built.
	 */
	void TimberBridge(FIronveilMapKit& Kit, const FGeo::FBridge& Bridge, int32 Seed)
	{
		FRandomStream Random(Seed);
		const FMapFrame Frame = BridgeFrame(Bridge);
		const float Length = static_cast<float>((Bridge.DeckEnd - Bridge.DeckStart) * 100.0);
		const float Width = Bridge.Width;
		// The deck: planking in lengths of slightly different timber, on three stringers.
		int32 Board = 0;
		for (float X = -Length * 0.5f; X < Length * 0.5f - 1.f; X += 400.f, ++Board)
		{
			const float Piece = FMath::Min(400.f, Length * 0.5f - X);
			const EMapSurface Look = Board % 3 == 1 ? EMapSurface::WoodDark : EMapSurface::Wood;
			Kit.Box(Frame, Look, FVector(X + Piece * 0.5f, 0.f, -9.f), FVector(Piece + 2.f, Width, 18.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		}
		for (const float Y : { -Width * 0.33f, 0.f, Width * 0.33f })
		{
			Kit.Box(Frame, EMapSurface::WoodDark, FVector(0.f, Y, -45.f), FVector(Length, 32.f, 54.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		}
		// The bents: four posts (the outer pair leaning in) from the bed or the bank up to a cap, girts and cross-braces
		// between them every 3.5 m of height.
		for (float X = -Length * 0.5f + 600.f; X < Length * 0.5f - 300.f; X += 600.f)
		{
			float Ground = 0.f;
			for (const float Y : { -Width * 0.6f, 0.f, Width * 0.6f })
			{
				Ground = FMath::Min(Ground, GroundUnder(Kit, Frame, X, Y));
			}
			const float Bottom = Ground - 60.f;
			if (Bottom > -120.f)
			{
				continue;
			}
			const float CapZ = -90.f;
			Kit.Box(Frame, EMapSurface::WoodDark, FVector(X, 0.f, CapZ), FVector(40.f, Width + 120.f, 36.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
			for (const float Side : { -1.f, 1.f })
			{
				Beam(Kit, Frame, EMapSurface::WoodDark, FVector(X, Side * Width * 0.18f, Bottom), FVector(X, Side * Width * 0.18f, CapZ), 30.f, 30.f, EMapCollision::Block);
				Beam(Kit, Frame, EMapSurface::WoodDark, FVector(X, Side * (Width * 0.5f + 140.f), Bottom), FVector(X, Side * (Width * 0.5f + 20.f), CapZ), 30.f, 30.f, EMapCollision::Block);
			}
			for (float Z = Bottom + 300.f; Z < CapZ - 150.f; Z += 350.f)
			{
				const float Spread = Width * 0.5f + 140.f - 120.f * (Z - Bottom) / (CapZ - Bottom);
				Kit.Box(Frame, EMapSurface::Wood, FVector(X, 0.f, Z), FVector(22.f, Spread * 2.f, 22.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				const float Next = FMath::Min(Z + 350.f, CapZ - 30.f);
				Beam(Kit, Frame, EMapSurface::Wood, FVector(X, -Spread + 10.f, Z), FVector(X, Spread - 10.f, Next), 16.f, 18.f, EMapCollision::Block, EMapCull::Prop);
				Beam(Kit, Frame, EMapSurface::Wood, FVector(X, Spread - 10.f, Z), FVector(X, -Spread + 10.f, Next), 16.f, 18.f, EMapCollision::Block, EMapCull::Prop);
			}
		}
		// Railings both sides, and a lantern on a tall post every 18 m, alternating.
		for (const float Side : { -1.f, 1.f })
		{
			Railing(Kit, Frame, FVector(-Length * 0.5f, Side * (Width * 0.5f - 6.f), 0.f), FVector(Length * 0.5f, Side * (Width * 0.5f - 6.f), 0.f), EMapSurface::WoodDark);
		}
		int32 Lantern = 0;
		for (float X = -Length * 0.5f + 900.f; X < Length * 0.5f - 600.f; X += 1800.f, ++Lantern)
		{
			const float Y = (Lantern % 2 ? 1.f : -1.f) * (Width * 0.5f - 6.f);
			Kit.Box(Frame, EMapSurface::WoodDark, FVector(X, Y, 120.f), FVector(14.f, 14.f, 240.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			Kit.Box(Frame, EMapSurface::WoodDark, FVector(X, Y, 246.f), FVector(36.f, 36.f, 6.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			Kit.Box(Frame, EMapSurface::CanvasYellow, FVector(X, Y, 228.f), FVector(22.f, 22.f, 30.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		}
		// The rest in the middle: a tiled roof on four posts over benches along both sides.
		{
			constexpr float ShelterLength = 640.f;
			for (const float X : { -ShelterLength * 0.5f + 20.f, ShelterLength * 0.5f - 20.f })
			{
				for (const float Side : { -1.f, 1.f })
				{
					Kit.Box(Frame, EMapSurface::WoodDark, FVector(X, Side * (Width * 0.5f - 14.f), 130.f), FVector(18.f, 18.f, 260.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				}
			}
			for (const float Side : { -1.f, 1.f })
			{
				Kit.Box(Frame, EMapSurface::WoodDark, FVector(0.f, Side * (Width * 0.5f - 14.f), 264.f), FVector(ShelterLength, 20.f, 20.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				Kit.Box(Frame, EMapSurface::Wood, FVector(0.f, Side * (Width * 0.5f - 45.f), 23.f), FVector(ShelterLength - 120.f, 40.f, 46.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
			const FMapFrame Roof = Frame.Child(FVector(0.f, 0.f, 0.f), 0.f);
			PitchedRoof(Kit, Roof, ShelterLength, Width, 274.f, 32.f, EMapSurface::RoofTile, EMapSurface::WoodDark, 14.f, false, false, false, false, EMapSurface::WoodDark, false);
		}
		Abutments(Kit, Frame, Length, Width, 500.f, EMapSurface::Stone);
		Kit.Loot(Frame.World(FVector(150.f, 0.f, 0.f)), ELootTier::Basic, Random);
		Kit.Route(FString::Printf(TEXT("%s: across"), Bridge.Name), { Frame.World(FVector(-Length * 0.5f + 150.f, 0.f, 0.f)), Frame.World(FVector(-200.f, 60.f, 0.f)),
			Frame.World(FVector(200.f, -60.f, 0.f)), Frame.World(FVector(Length * 0.5f - 150.f, 0.f, 0.f)) });
	}
}

void IronveilMapRiver::BuildBridges(FIronveilMapKit& Kit)
{
	using namespace IronveilMapRiverDetail;
	int32 Seed = 4800;
	for (const FGeo::FBridge& Bridge : Kit.Geography.GetBridges())
	{
		if (Bridge.Style == FGeo::FBridge::EStyle::Arch)
		{
			ArchBridge(Kit, Bridge, Seed);
		}
		else
		{
			TimberBridge(Kit, Bridge, Seed);
		}
		const FVector2D Middle = Bridge.Middle();
		const double HalfLength = (Bridge.DeckEnd - Bridge.DeckStart) * 0.5;
		Kit.Marks.AddRect(Middle, FVector2D(HalfLength, Bridge.Width / 200.0), 0.f, Bridge.Style == FGeo::FBridge::EStyle::Arch ? FLinearColor(0.86f, 0.86f, 0.84f) : FLinearColor(0.55f, 0.42f, 0.28f));
		Kit.Reserve(Middle, FVector2D(HalfLength + 4.0, Bridge.Width / 200.0 + 4.0), 90.f, 2.0);
		Seed += 100;
	}
}

void IronveilMapRiver::BuildBanks(FIronveilMapKit& Kit)
{
	using namespace IronveilMapRiverDetail;
	// Along both banks every few metres: boulders out of the ledges and the bank tops (cover to fight from at every
	// height), rocks at the bank's foot, where the beach's sand ends, and driftwood along the beach's top, where a flood
	// would leave it (the sand itself stays bare, as in the user's reference of 2026-12-14). Only where nothing is built
	// or kept clear.
	FRandomStream Random(6100);
	int32 Rocks = 0;
	int32 Logs = 0;
	for (double Y = 482.0; Y < 1040.0; Y += 7.0)
	{
		for (const double Side : { -1.0, 1.0 })
		{
			const double Center = FGeo::RiverCenter(Y);
			const double Edge = Center + Side * FGeo::RiverHalf(Y);
			// Walk out from the water, noting where the beach's slope ends, where its sand ends, where the bank's ledge is
			// and where its top is.
			double BeachTopAt = -1.0;
			double FootAt = -1.0;
			double LedgeAt = -1.0;
			double TopAt = -1.0;
			const float Land = Kit.Geography.HeightAt(FVector2D(Center + Side * (FGeo::RiverHalf(Y) + 70.0), Y));
			for (double Out = 3.0; Out < 60.0; Out += 0.5)
			{
				const FVector2D P(Edge + Side * Out, Y);
				const float Height = Kit.Geography.HeightAt(P);
				const float Slope = Kit.Geography.SlopeAt(P);
				if (BeachTopAt < 0.0 && Height >= FGeo::RiverBeachTop)
				{
					BeachTopAt = Out;
				}
				if (FootAt < 0.0 && Kit.Geography.GroundWeights(P).G < 0.05f)
				{
					FootAt = Out;
				}
				if (LedgeAt < 0.0 && Height > 220.f && Height < Land - 300.f && Slope < 0.08f)
				{
					LedgeAt = Out;
				}
				if (TopAt < 0.0 && Height > Land - 120.f)
				{
					TopAt = Out;
					break;
				}
			}
			auto Place = [&](double Out, float Scale, bool bLog)
			{
				const FVector2D P(Edge + Side * Out + Random.FRandRange(-1.0, 1.0), Y + Random.FRandRange(-2.5, 2.5));
				if (!Kit.IsFree(P, 1.5) || Kit.Geography.RoadDistance(P) < 4.0)
				{
					return;
				}
				if (bLog)
				{
					// Washed up along the beach's top, lying along the river so it rests level across the slope.
					const float Yaw = 90.f + Random.FRandRange(-12.f, 12.f);
					const FVector Ground = Kit.Geography.GroundAt(P, 2.f);
					Kit.Cylinder(EMapSurface::WoodDark, Ground, Random.FRandRange(30.f, 45.f), Random.FRandRange(380.f, 620.f), FQuat(FRotator(0.f, Yaw, 90.f)), EMapCollision::Block, EMapCull::Prop);
					Kit.Reserve(P, FVector2D(3.0, 0.6), Yaw, 0.5);
					++Logs;
					return;
				}
				Kit.Mesh(EMapMesh::Rock, FTransform(FRotator(Random.FRandRange(-8.f, 8.f), Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(P, -30.f * Scale), FVector(Scale)),
					EMapCollision::Block, EMapCull::Prop);
				Kit.Marks.AddDot(P, 1.2f * Scale, FLinearColor(0.5f, 0.5f, 0.48f));
				Kit.Reserve(P, FVector2D(1.3 * Scale), 0.f, 0.5);
				++Rocks;
			};
			const float Roll = Random.FRand();
			if (LedgeAt > 0.0 && Roll < 0.22f)
			{
				Place(LedgeAt + Random.FRandRange(1.5, 4.0), Random.FRandRange(1.0f, 1.9f), false);
			}
			else if (TopAt > 0.0 && Roll < 0.3f)
			{
				Place(TopAt + Random.FRandRange(0.5, 3.0), Random.FRandRange(0.9f, 1.7f), false);
			}
			else if (FootAt > 0.0 && Roll < 0.36f)
			{
				Place(FootAt + Random.FRandRange(1.0, 2.5), Random.FRandRange(0.7f, 1.2f), false);
			}
			else if (BeachTopAt > 0.0 && Roll < 0.4f)
			{
				Place(BeachTopAt + Random.FRandRange(0.5, 1.0), 1.f, true);
			}
		}
	}
	UE_LOG(LogIronveilContent, Display, TEXT("River banks: %d boulders and rocks, %d pieces of driftwood."), Rocks, Logs);
}

void IronveilMapRiver::AddShowcaseItems(FIronveilShowcaseList& Out)
{
	using namespace IronveilMapRiverDetail;
	// Each bridge as it spans the river, its deck along the row, standing over the flat ground at the height of a bank.
	auto Bridge = [](FGeo::FBridge::EStyle Style, const FVector2D& Center, double Length, float Width, float Rise)
	{
		FGeo::FBridge Out;
		Out.Name = Style == FGeo::FBridge::EStyle::Arch ? TEXT("Arch Bridge") : TEXT("Old Timber Bridge");
		Out.Style = Style;
		Out.bAlongY = false;
		Out.Cross = Center.Y;
		Out.RampStart = Center.X - Length * 0.5;
		Out.DeckStart = Out.RampStart + 6.0;
		Out.RampEnd = Center.X + Length * 0.5;
		Out.DeckEnd = Out.RampEnd - 6.0;
		Out.Width = Width;
		Out.DeckHeight = Rise;
		return Out;
	};
	Out.Add({ TEXT("Bridges and waterside"), TEXT("Arch bridge"), FVector2D(76.0, 18.0), [Bridge](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		ArchBridge(Kit, Bridge(FGeo::FBridge::EStyle::Arch, Center, 72.0, 1300.f, Kit.Geography.HeightAt(Center) + 25.f), 6601);
	} });
	Out.Add({ TEXT("Bridges and waterside"), TEXT("Old timber bridge"), FVector2D(72.0, 14.0), [Bridge](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		TimberBridge(Kit, Bridge(FGeo::FBridge::EStyle::Timber, Center, 68.0, 900.f, Kit.Geography.HeightAt(Center) + 25.f), 6602);
	} });
}
