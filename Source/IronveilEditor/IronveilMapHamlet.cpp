#include "IronveilMapHamlet.h"

#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapBarriers.h"
#include "IronveilMapBench.h"
#include "IronveilMapFittings.h"
#include "IronveilMapFurniture.h"
#include "IronveilMapGeography.h"
#include "IronveilMapKit.h"
#include "IronveilMapRooms.h"
#include "IronveilMapWallArt.h"

// Helpers in a named namespace: the editor module builds in unity mode, where the map's other files keep helpers of
// the same names.
namespace IronveilMapHamletDetail
{
	using namespace IronveilMapBuild;
	using namespace IronveilMapBench;
	using FGeo = FIronveilMapGeography;

	/** Slabs laid by hand from one point to the next, each following the ground, none quite in line or level with the last. */
	void Slabs(FIronveilMapKit& Kit, const FVector2D& From, const FVector2D& To, float Width, float Pitch, EMapSurface Look, FRandomStream& Random)
	{
		const double Length = FVector2D::Distance(From, To) * 100.0;
		const int32 Count = FMath::Max(1, FMath::RoundToInt(Length / Pitch));
		const FVector2D Along = (To - From).GetSafeNormal();
		const float Yaw = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Along.X, Along.Y)));
		const double Step = Length / Count;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FVector2D Middle = From + Along * ((Index + 0.5) * Step / 100.0);
			const double Half = Step / 200.0;
			const float Rise = Kit.Geography.HeightAt(Middle + Along * Half) - Kit.Geography.HeightAt(Middle - Along * Half);
			const FMapFrame Frame(Ground(Kit, Middle), Yaw);
			const FRotator Lie(FMath::RadiansToDegrees(FMath::Atan2(Rise, static_cast<float>(Step))) + Random.FRandRange(-0.25f, 0.25f), Random.FRandRange(-0.9f, 0.9f), Random.FRandRange(-0.35f, 0.35f));
			// Thick, so no dip in the ground beside one shows its underside.
			Kit.Box(Frame, Look, FVector(0.f, Random.FRandRange(-1.5f, 1.5f), -9.f + Random.FRandRange(-0.4f, 0.4f)), FVector(Step - Random.FRandRange(1.5f, 3.f), Width + Random.FRandRange(-2.f, 2.f), 24.f),
				Lie.Quaternion(), EMapCollision::None, EMapCull::Prop);
		}
		Kit.Reserve((From + To) * 0.5, FVector2D(Length / 200.0, Width / 200.0), Yaw, 0.2);
	}

	/** A pair of ledged doors shut across an opening on a wall's outer face at local Y = FaceY (facing -Y), framed, with their straps and a bar. */
	void ShutDoors(const FBench& Bench, float X, float Width, float Height, float FaceY, EMapSurface Look, EMapSurface FrameLook, bool bGlazed)
	{
		for (const float Side : { -1.f, 1.f })
		{
			Bench.Box(FrameLook, FVector(X + Side * (Width * 0.5f + 5.f), FaceY - 5.f, (Height + 6.f) * 0.5f), FVector(10.f, 12.f, Height + 6.f));
			const float Leaf = Width * 0.5f - 0.6f;
			const float Middle = X + Side * Width * 0.25f;
			const float BoardsTop = bGlazed ? Height * 0.66f : Height - 2.f;
			const int32 Boards = FMath::Max(4, FMath::RoundToInt(Leaf / 14.f));
			for (int32 Index = 0; Index < Boards; ++Index)
			{
				Bench.Box(Look, FVector(Middle - Leaf * 0.5f + (Index + 0.5f) * Leaf / Boards, FaceY - 3.f, (BoardsTop + 4.f) * 0.5f), FVector(Leaf / Boards - 0.7f, 3.f, BoardsTop - 4.f));
			}
			// Dark behind the boards: the wall they shut off showed its brick through the gaps between them.
			Bench.Box(EMapSurface::PaintBlack, FVector(Middle, FaceY - 3.9f, (BoardsTop + 4.f) * 0.5f), FVector(Leaf - 1.f, 0.7f, BoardsTop - 5.f));
			// The leaf's own frame proud of its boards: stiles, a foot, a middle and a head rail, a brace down to the hinges.
			for (const float Stile : { -1.f, 1.f })
			{
				Bench.Box(Look, FVector(Middle + Stile * (Leaf * 0.5f - 5.f), FaceY - 5.6f, Height * 0.5f + 1.f), FVector(10.f, 2.6f, Height - 6.f));
			}
			for (const float Z : { 14.f, BoardsTop - 5.f, Height - 8.f })
			{
				Bench.Box(Look, FVector(Middle, FaceY - 5.4f, Z), FVector(Leaf - 20.f, 2.4f, 13.f));
			}
			Bench.Beam(Look, FVector(Middle + Side * (Leaf * 0.5f - 12.f), FaceY - 5.2f, 22.f), FVector(Middle - Side * (Leaf * 0.5f - 12.f), FaceY - 5.2f, BoardsTop - 14.f), 2.2f, 10.f);
			if (bGlazed)
			{
				const float Low = BoardsTop + 2.f;
				const float High = Height - 14.f;
				Bench.Box(EMapSurface::PaintBlack, FVector(Middle, FaceY - 0.6f, (Low + High) * 0.5f), FVector(Leaf - 18.f, 1.f, High - Low));
				Bench.Kit.Mesh(EMapMesh::Cube, FTransform(Bench.Frame.Rotation(), Bench.Frame.World(FVector(Middle, FaceY - 3.f, (Low + High) * 0.5f)), FVector(Leaf - 18.f, 0.8f, High - Low) / 100.f),
					EMapCollision::None, EMapCull::Prop, IronveilMapWallArt::Pane(), false);
				for (const float Bar : { -1.f, 1.f })
				{
					Bench.Box(Look, FVector(Middle + Bar * (Leaf - 20.f) / 6.f, FaceY - 4.4f, (Low + High) * 0.5f), FVector(2.4f, 2.4f, High - Low));
				}
			}
			for (const float Z : { 32.f, Height - 30.f })
			{
				Bench.Box(EMapSurface::RustDark, FVector(X + Side * (Width * 0.5f - 30.f), FaceY - 7.2f, Z), FVector(56.f, 0.8f, 4.4f));
				Bench.Kit.Cylinder(EMapSurface::RustDark, Bench.Frame.World(FVector(X + Side * (Width * 0.5f + 1.f), FaceY - 7.6f, Z)), 3.f, 9.f, Bench.Frame.Rotation(), EMapCollision::None, EMapCull::Prop);
			}
		}
		Bench.Box(FrameLook, FVector(X, FaceY - 5.f, Height + 6.f), FVector(Width + 20.f, 12.f, 12.f));
		Bench.Box(FrameLook, FVector(X, FaceY - 9.f, Height + 13.5f), FVector(Width + 32.f, 20.f, 3.f));
		Bench.Box(EMapSurface::RustDark, FVector(X, FaceY - 8.f, Height * 0.46f), FVector(34.f, 2.f, 5.f));
		Bench.Box(EMapSurface::Metal, FVector(X + 10.f, FaceY - 9.6f, Height * 0.46f - 6.f), FVector(5.f, 2.2f, 7.f));
		Bench.Box(EMapSurface::Concrete, FVector(X, FaceY - 14.f, -1.f), FVector(Width + 16.f, 30.f, 7.f));
	}

	// -----------------------------------------------------------------------------------------------------------------

	/** A cage of gas bottles for sale, locked, its back to a wall or the open: chest-high cover. */
	void GasCage(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, FRandomStream& Random)
	{
		constexpr float W = 156.f;
		constexpr float D = 56.f;
		constexpr float H = 128.f;
		const FBench Bench{ Kit, FMapFrame(Ground(Kit, Center, 3.f), Yaw) };
		Bench.Box(EMapSurface::Concrete, FVector(0.f, 0.f, -8.f), FVector(W + 24.f, D + 24.f, 20.f));
		for (const float Z : { 5.f, 66.f, H - 2.f })
		{
			for (const float Side : { -1.f, 1.f })
			{
				Bench.Box(EMapSurface::Galvanised, FVector(0.f, Side * (D * 0.5f - 2.f), Z), FVector(W, 4.f, 4.f));
				Bench.Box(EMapSurface::Galvanised, FVector(Side * (W * 0.5f - 2.f), 0.f, Z), FVector(4.f, D, 4.f));
			}
		}
		for (const float Z : { 6.f, 65.f })
		{
			Bench.Box(EMapSurface::Metal, FVector(0.f, 0.f, Z), FVector(W - 8.f, D - 8.f, 2.f));
		}
		constexpr int32 Bars = 15;
		for (int32 Bar = 0; Bar <= Bars; ++Bar)
		{
			const float X = FMath::Lerp(-W * 0.5f + 2.f, W * 0.5f - 2.f, static_cast<float>(Bar) / Bars);
			const float Thick = Bar % 5 == 0 ? 4.f : 1.2f;
			for (const float Side : { -1.f, 1.f })
			{
				Bench.Box(EMapSurface::Galvanised, FVector(X, Side * (D * 0.5f - 2.f), H * 0.5f), FVector(Thick, Thick, H));
			}
		}
		for (const float Side : { -1.f, 1.f })
		{
			for (int32 Bar = 1; Bar < 5; ++Bar)
			{
				Bench.Box(EMapSurface::Galvanised, FVector(Side * (W * 0.5f - 2.f), -D * 0.5f + D * Bar / 5.f, H * 0.5f), FVector(1.2f, 1.2f, H));
			}
		}
		// Its roof of sheet, falling to the back, the price on a plate and the padlock on its hasp.
		Bench.Box(EMapSurface::Galvanised, FVector(0.f, 0.f, H + 4.f), FVector(W + 12.f, D + 14.f, 1.6f), FQuat(FVector::ForwardVector, -0.05f));
		Bench.Box(EMapSurface::TinRed, FVector(-W * 0.24f, -D * 0.5f - 0.6f, 96.f), FVector(44.f, 0.8f, 26.f));
		Bench.Box(EMapSurface::Film, FVector(-W * 0.24f, -D * 0.5f - 1.2f, 96.f), FVector(36.f, 0.6f, 7.f));
		Bench.Box(EMapSurface::CraneYellow, FVector(8.f, -D * 0.5f - 2.4f, 62.f), FVector(6.f, 3.f, 8.f));
		const EMapSurface Colors[] = { EMapSurface::TinRed, EMapSurface::TinBlue, EMapSurface::CraneYellow };
		for (int32 Shelf = 0; Shelf < 2; ++Shelf)
		{
			for (int32 Index = 0; Index < 4; ++Index)
			{
				if (Shelf == 1 && Index == 2)
				{
					continue;
				}
				const FVector Foot(-W * 0.5f + 22.f + Index * 37.f + Random.FRandRange(-1.5f, 1.5f), Random.FRandRange(-3.f, 3.f), Shelf == 0 ? 7.f : 66.f);
				const EMapSurface Look = Colors[(Index + Shelf * 2) % 3 == 0 ? 0 : (Shelf == 0 ? 1 : 2)];
				Bench.Tube(Look, Foot, Foot + FVector(0.f, 0.f, 40.f), 30.f);
				Bench.Tube(Look, Foot + FVector(0.f, 0.f, 40.f), Foot + FVector(0.f, 0.f, 45.f), 22.f);
				Bench.Tube(EMapSurface::Metal, Foot + FVector(0.f, 0.f, 45.f), Foot + FVector(0.f, 0.f, 50.f), 5.f);
				for (const float Side : { -1.f, 1.f })
				{
					Bench.Box(Look, Foot + FVector(Side * 8.f, 0.f, 47.f), FVector(1.6f, 8.f, 8.f));
				}
				Bench.Tube(Look, Foot + FVector(0.f, 0.f, 50.f), Foot + FVector(0.f, 0.f, 52.f), 18.f);
			}
		}
		Kit.Solid(Bench.Frame, FVector(0.f, 0.f, H * 0.5f), FVector(W, D, H + 6.f));
		Kit.Reserve(Center, FVector2D(0.9, 0.45), Yaw, 0.2);
	}

	/**
	 * A cast concrete forecourt, one plane from a building down to the road on its south or west (bRoadWest): bays with a dark
	 * joint between each, cast against a dropped kerb. Stones laid one by one to the ground's every dip overlapped at angles,
	 * and one left out let its neighbour stand alone in the gravel (gate 1, 2026-12-23). Returns the height of its top at the
	 * map point Ask (world cm), for what meets it.
	 */
	double Forecourt(FIronveilMapKit& Kit, const FBox2D& Area, bool bRoadWest = false, const FVector2D& Ask = FVector2D::ZeroVector)
	{
		constexpr int32 Lines = 7;
		const FVector2D Size = Area.GetSize();
		// The plane that lies closest to the ground (z over east and north from the middle), then lifted clear of all of it.
		double Mean = 0.0;
		FVector2D Slope = FVector2D::ZeroVector;
		FVector2D Spread = FVector2D::ZeroVector;
		TArray<FVector> Under;
		for (int32 I = 0; I < Lines; ++I)
		{
			for (int32 J = 0; J < Lines; ++J)
			{
				const FVector2D Off((static_cast<double>(I) / (Lines - 1) - 0.5) * Size.X, (static_cast<double>(J) / (Lines - 1) - 0.5) * Size.Y);
				const double Z = Kit.Geography.HeightAt(Area.GetCenter() + Off);
				Under.Add(FVector(Off, Z));
				Mean += Z / (Lines * Lines);
				Slope += Off * Z;
				Spread += Off * Off;
			}
		}
		Slope /= Spread;
		double Lift = -UE_BIG_NUMBER;
		for (const FVector& Point : Under)
		{
			Lift = FMath::Max(Lift, Point.Z - Mean - FVector2D::DotProduct(Slope, FVector2D(Point)));
		}
		Lift = FMath::Min(Lift, 7.0) + 1.5;
		const FVector East = FVector(0.0, 100.0, Slope.X).GetSafeNormal();
		const FVector South = FVector(-100.0, 0.0, -Slope.Y).GetSafeNormal();
		const FQuat Lie = FRotationMatrix::MakeFromXY(East, South).ToQuat();
		const FVector Up = Lie.GetUpVector();
		auto On = [&](const FVector2D& Off)
		{
			const FVector2D World = FGeo::ToWorld2D(Area.GetCenter() + Off);
			return FVector(World.X, World.Y, Mean + Lift + FVector2D::DotProduct(Slope, Off));
		};
		constexpr double Kerb = 0.14;
		constexpr double Joint = 1.4;
		constexpr double Thick = 34.0;
		// Laid out along the road and away from it, whichever side of the area that is.
		const double Front = bRoadWest ? Size.Y : Size.X;
		const double Back = bRoadWest ? Size.X : Size.Y;
		auto Off = [bRoadWest](double Along, double Away) { return bRoadWest ? FVector2D(Away, Along) : FVector2D(Along, Away); };
		auto Extent = [bRoadWest, Thick](double Along, double Away) { return bRoadWest ? FVector(Away, Along, Thick) : FVector(Along, Away, Thick); };
		const int32 Across = FMath::Max(1, FMath::RoundToInt(Front / 2.6));
		const int32 Deep = FMath::Max(1, FMath::RoundToInt((Back - Kerb) / 2.2));
		const FVector2D Bay(Front / Across, (Back - Kerb) / Deep);
		for (int32 X = 0; X < Across; ++X)
		{
			for (int32 Y = 0; Y < Deep; ++Y)
			{
				const FVector2D Middle = Off((X + 0.5) * Bay.X - Front * 0.5, Kerb + (Y + 0.5) * Bay.Y - Back * 0.5);
				Kit.Box(EMapSurface::Concrete, On(Middle) - Up * (Thick * 0.5), Extent(Bay.X * 100.0 - Joint, Bay.Y * 100.0 - Joint), Lie, EMapCollision::Block, EMapCull::Prop);
			}
		}
		// What lies in the joints: earth and grit, a finger down.
		Kit.Box(EMapSurface::Earth, On(Off(0.0, Kerb * 0.5)) - Up * (Thick * 0.5 + 1.1), Extent(Front * 100.0 - 4.0, (Back - Kerb) * 100.0 - 4.0), Lie, EMapCollision::None, EMapCull::Prop);
		const int32 Stones = FMath::Max(1, FMath::RoundToInt(Front / 0.915));
		for (int32 Stone = 0; Stone < Stones; ++Stone)
		{
			const FVector2D Middle = Off((Stone + 0.5) * Front / Stones - Front * 0.5, Kerb * 0.5 - Back * 0.5);
			Kit.Box(EMapSurface::Paving, On(Middle) - Up * (Thick * 0.5 - 0.3), Extent(Front * 100.0 / Stones - 0.8, Kerb * 100.0 - 1.0), Lie, EMapCollision::Block, EMapCull::Prop);
		}
		return On(Ask - Area.GetCenter()).Z;
	}

	/**
	 * The shop's forecourt and what a village shop puts out on it: a gas cage at one side, a chest of ices and a stand of
	 * fruit under the windows, a board by the road and three posts that keep cars off. Door: on the shop's front wall;
	 * HalfWidth: the front's (metres).
	 */
	void ShopYard(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Door, double HalfWidth, double RoadEdge, FRandomStream& Random)
	{
		const float Yaw = Facing(FVector2D(0.0, -1.0));
		Merged(Kit, Root, TEXT("SL_ShopYard"), [&]()
		{
			// Run in under the wall's own face: short of it by a hand, a strip of grass grew between the two.
			Forecourt(Kit, FBox2D(FVector2D(Door.X - HalfWidth + 0.1, RoadEdge), FVector2D(Door.X + HalfWidth - 0.1, Door.Y + 0.04)));
			GasCage(Kit, FVector2D(Door.X - HalfWidth + 0.55, Door.Y - 3.1), Facing(FVector2D(1.0, 0.0)), Random);
			// The ices: a white chest on a dark foot, a blue band round it, its two glass lids in a steel rim.
			{
				const FVector2D At(Door.X + HalfWidth - 1.5, Door.Y - 0.5);
				const FBench Chest{ Kit, FMapFrame(Ground(Kit, At, 4.f), Yaw) };
				Chest.Box(EMapSurface::PaintBlack, FVector(0.f, 0.f, 4.f), FVector(126.f, 56.f, 10.f));
				Chest.Box(EMapSurface::Film, FVector(0.f, 0.f, 45.f), FVector(134.f, 64.f, 72.f), FQuat::Identity, true);
				Chest.Box(EMapSurface::CarBlue, FVector(0.f, -32.4f, 56.f), FVector(134.4f, 1.f, 24.f));
				Chest.Box(EMapSurface::Film, FVector(-18.f, -33.2f, 57.f), FVector(58.f, 0.6f, 8.f));
				Chest.Box(EMapSurface::PaintBlack, FVector(44.f, -32.4f, 20.f), FVector(34.f, 1.f, 13.f));
				Chest.Box(EMapSurface::PaintBlack, FVector(0.f, 0.f, 81.4f), FVector(122.f, 52.f, 1.f));
				for (const float Side : { -1.f, 1.f })
				{
					Chest.Box(EMapSurface::Metal, FVector(0.f, Side * 29.5f, 83.f), FVector(134.f, 5.f, 5.f));
					Chest.Box(EMapSurface::Metal, FVector(Side * 64.5f, 0.f, 83.f), FVector(5.f, 64.f, 5.f));
					Kit.Mesh(EMapMesh::Cube, FTransform(Chest.Frame.Rotation(), Chest.Frame.World(FVector(Side * 31.f, 0.f, 83.6f + Side * 0.7f)), FVector(64.f, 54.f, 0.8f) / 100.f), EMapCollision::None, EMapCull::Prop,
						IronveilMapWallArt::Pane(), false);
					Chest.Box(EMapSurface::PaintBlack, FVector(Side * 31.f, -24.f, 85.4f), FVector(16.f, 2.4f, 2.4f));
				}
				Kit.Reserve(At, FVector2D(0.7, 0.35), 0.f, 0.2);
			}
			// Fruit and packets on a trestle, a cloth over its front.
			{
				const FVector2D At(Door.X - HalfWidth + 2.2, Door.Y - 0.55);
				const FBench Stand{ Kit, FMapFrame(Ground(Kit, At, 4.f), Yaw) };
				for (const float Side : { -1.f, 1.f })
				{
					for (const float Leg : { -1.f, 1.f })
					{
						Stand.Beam(EMapSurface::Wood, FVector(Side * 56.f, Leg * 22.f, -4.f), FVector(Side * 56.f, Leg * 10.f, 46.f), 6.f, 4.f);
					}
					Stand.Box(EMapSurface::Wood, FVector(Side * 56.f, 0.f, 20.f), FVector(3.f, 34.f, 6.f));
				}
				Stand.Box(EMapSurface::Wood, FVector(0.f, 0.f, 48.f), FVector(136.f, 54.f, 4.f), FQuat::Identity, true);
				Stand.Box(EMapSurface::CanvasCream, FVector(0.f, -27.6f, 42.f), FVector(136.f, 0.8f, 16.f));
				IronveilMapFittings::Stock(Kit, Stand.Frame, IronveilMapFittings::FruitCrates, FVector(0.f, 0.f, 50.f));
				Kit.Reserve(At, FVector2D(0.75, 0.35), 0.f, 0.2);
			}
			// A folding board by the way in, chalked.
			{
				const FVector2D At(Door.X + 2.7, RoadEdge + 1.7);
				const FBench Board{ Kit, FMapFrame(Ground(Kit, At, 4.f), Facing(FVector2D(-0.4, -1.0).GetSafeNormal())) };
				Kit.Clump(IronveilMapFurniture::PieceMesh(TEXT("ChalkBoard")), FTransform(Board.Frame.Rotation(), Board.Frame.World(FVector::ZeroVector)), EMapCull::Prop, true);
				Board.Solid(FVector(0.f, 0.f, 50.f), FVector(62.f, 36.f, 100.f));
			}
			for (const double X : { -3.9, -2.4, 4.3 })
			{
				const FVector2D At(Door.X + X, RoadEdge + 0.7);
				const FBench Post{ Kit, FMapFrame(Ground(Kit, At), Yaw) };
				Post.Tube(EMapSurface::PaintBlack, FVector(0.f, 0.f, -20.f), FVector(0.f, 0.f, 88.f), 11.f, true);
				Post.Tube(EMapSurface::Film, FVector(0.f, 0.f, 66.f), FVector(0.f, 0.f, 76.f), 11.6f);
				Post.Tube(EMapSurface::PaintBlack, FVector(0.f, 0.f, 88.f), FVector(0.f, 0.f, 92.f), 8.f);
				Kit.Reserve(At, FVector2D(0.15, 0.15), 0.f, 0.2);
			}
		});
		Kit.Reserve(FVector2D(Door.X, (Door.Y + RoadEdge) * 0.5), FVector2D(HalfWidth, (Door.Y - RoadEdge) * 0.5), 0.f, 0.1);
	}

	/**
	 * The bus shelter on the south verge by the junction: a timber frame on a low brick wall, boarded behind, clear panes
	 * at its ends and a slate roof, a bench along its back; the timetable in its case, and the stop's own pole at the kerb.
	 */
	bool BusShelter(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Center, FRandomStream& Random)
	{
		const float Yaw = Facing(FVector2D(0.0, 1.0));
		if (!Free(Kit, TEXT("bus shelter"), Center, Yaw, FVector2D(2.3, 1.5)) || !Kit.Allow(TEXT("Bus shelter")))
		{
			return false;
		}
		constexpr float Width = 360.f;
		constexpr float Depth = 165.f;
		constexpr float Eaves = 226.f;
		constexpr float WallTop = 62.f;
		float Lowest = 0.f;
		const float Highest = GroundUnder(Kit, Center, Yaw, 430.f, 270.f, Lowest);
		const FVector2D World = FGeo::ToWorld2D(Center);
		const FBench Bench{ Kit, FMapFrame(FVector(World.X, World.Y, Highest + 9.f), Yaw) };
		Kit.Footprint(Center, FVector2D(Width, Depth) / 200.0, Yaw, FLinearColor(0.45f, 0.43f, 0.42f));
		Merged(Kit, Root, TEXT("SL_BusShelter"), [&]()
		{
			const float Base = Highest + 9.f - Lowest + 30.f;
			Bench.Box(EMapSurface::Concrete, FVector(0.f, -18.f, -Base * 0.5f), FVector(Width + 50.f, Depth + 74.f, Base), FQuat::Identity, true);
			// The kerb the bus stops at, stone by stone.
			for (int32 Stone = 0; Stone < 5; ++Stone)
			{
				Bench.Box(EMapSurface::Precast, FVector(-164.f + Stone * 82.f, -Depth * 0.5f - 62.f, -Base * 0.5f + 1.5f), FVector(80.8f, 15.f, Base), FQuat::Identity, true);
			}
			const float X = Width * 0.5f - 6.f;
			const float Y = Depth * 0.5f - 6.f;
			// The brick foot round three sides under its capping, the posts standing on it at the back and on pads in front.
			Bench.Box(EMapSurface::BrickOld, FVector(0.f, Y, WallTop * 0.5f), FVector(Width, 12.f, WallTop), FQuat::Identity, true);
			Bench.Box(EMapSurface::RenderGrey, FVector(0.f, Y, WallTop + 1.5f), FVector(Width + 6.f, 19.f, 4.f));
			for (const float Side : { -1.f, 1.f })
			{
				Bench.Box(EMapSurface::BrickOld, FVector(Side * X, 14.f, WallTop * 0.5f), FVector(12.f, Depth - 40.f, WallTop), FQuat::Identity, true);
				Bench.Box(EMapSurface::RenderGrey, FVector(Side * X, 14.f, WallTop + 1.5f), FVector(19.f, Depth - 36.f, 4.f));
				Bench.Box(EMapSurface::WoodDark, FVector(Side * X, -Y, Eaves * 0.5f), FVector(11.f, 11.f, Eaves), FQuat::Identity, true);
				Bench.Box(EMapSurface::Metal, FVector(Side * X, -Y, 3.f), FVector(16.f, 16.f, 7.f));
				Bench.Box(EMapSurface::WoodDark, FVector(Side * X, Y, (Eaves + WallTop) * 0.5f), FVector(11.f, 11.f, Eaves - WallTop));
				// A curved brace in two lengths from each front post to the plate.
				Bench.Beam(EMapSurface::WoodDark, FVector(Side * X, -Y, Eaves - 58.f), FVector(Side * (X - 24.f), -Y, Eaves - 22.f), 8.f, 8.f);
				Bench.Beam(EMapSurface::WoodDark, FVector(Side * (X - 21.f), -Y, Eaves - 26.f), FVector(Side * (X - 58.f), -Y, Eaves - 4.f), 8.f, 8.f);
				// The end's glazing in its frame, clear, so the road is seen from the bench.
				const float Low = WallTop + 6.f;
				const float High = Eaves - 26.f;
				for (const float End : { -0.5f, 0.5f })
				{
					Bench.Box(EMapSurface::WoodDark, FVector(Side * X, 14.f + End * (Depth - 46.f), (Low + High) * 0.5f), FVector(6.f, 6.f, High - Low));
				}
				for (const float Z : { Low, High })
				{
					Bench.Box(EMapSurface::WoodDark, FVector(Side * X, 14.f, Z), FVector(7.f, Depth - 40.f, 6.f));
				}
				Bench.Box(EMapSurface::WoodDark, FVector(Side * X, 14.f, Low + 44.f), FVector(4.f, Depth - 50.f, 4.f));
				Kit.Mesh(EMapMesh::Cube, FTransform(Bench.Frame.Rotation(), Bench.Frame.World(FVector(Side * X, 14.f, (Low + High) * 0.5f)), FVector(1.f, Depth - 50.f, High - Low) / 100.f), EMapCollision::Block,
					EMapCull::Prop, IronveilMapWallArt::Pane(), false);
			}
			// The back boarded over the wall, weathered, its boards' edges shadowed on rails.
			Bench.Box(EMapSurface::BoardNatural, FVector(0.f, Y, (WallTop + 4.f + Eaves) * 0.5f), FVector(Width - 24.f, 5.f, Eaves - WallTop - 6.f), FQuat::Identity, true);
			for (const float Z : { 96.f, 168.f })
			{
				Bench.Box(EMapSurface::WoodDark, FVector(0.f, Y - 5.f, Z), FVector(Width - 24.f, 5.f, 9.f));
			}
			for (const float Side : { -1.f, 1.f })
			{
				Bench.Box(EMapSurface::WoodDark, FVector(0.f, Side * Y, Eaves - 4.f), FVector(Width + 30.f, 11.f, 13.f));
			}
			PitchedRoof(Kit, Bench.Frame, Width, Depth, Eaves + 3.f, 28.f, EMapSurface::RoofSlate, EMapSurface::BoardNatural, 8.f, false, false, false, false, EMapSurface::WoodDark, true, 26.f);
			// The bench: four slats on iron legs, a back rail.
			for (int32 Slat = 0; Slat < 4; ++Slat)
			{
				Bench.Box(EMapSurface::Wood, FVector(0.f, Y - 14.f - Slat * 10.5f, 46.f + (Slat == 0 ? 0.8f : 0.f)), FVector(Width - 60.f, 9.2f, 3.4f));
			}
			for (const float Leg : { -120.f, 0.f, 120.f })
			{
				Bench.Box(EMapSurface::PaintBlack, FVector(Leg, Y - 30.f, 43.f), FVector(4.f, 42.f, 3.f));
				Bench.Box(EMapSurface::PaintBlack, FVector(Leg, Y - 46.f, 21.f), FVector(4.f, 4.f, 43.f));
			}
			Kit.Solid(Bench.Frame, FVector(0.f, Y - 28.f, 24.f), FVector(Width - 60.f, 44.f, 48.f));
			// The timetable's case on the back wall: a frame, a sheet, its ruled lines.
			Bench.Box(EMapSurface::PaintBlack, FVector(-92.f, Y - 5.f, 152.f), FVector(64.f, 5.f, 82.f));
			Bench.Box(EMapSurface::PaintWhite, FVector(-92.f, Y - 8.f, 152.f), FVector(55.f, 1.f, 73.f));
			Bench.Box(EMapSurface::PaintBlue, FVector(-92.f, Y - 8.8f, 180.f), FVector(51.f, 0.6f, 11.f));
			for (int32 Row = 0; Row < 9; ++Row)
			{
				const float Long = Random.FRandRange(18.f, 27.f);
				Bench.Box(EMapSurface::RenderGrey, FVector(-116.f + Long * 0.5f, Y - 8.7f, 168.f - Row * 5.6f), FVector(Long, 0.5f, 1.4f));
				Bench.Box(EMapSurface::RenderGrey, FVector(-80.f, Y - 8.7f, 168.f - Row * 5.6f), FVector(20.f, 0.5f, 1.4f));
			}
			// The stop's pole: a post in the kerb, its flag a blue panel with a bus on it.
			const FVector Pole(Width * 0.5f + 16.f, -Depth * 0.5f - 40.f, 0.f);
			Bench.Tube(EMapSurface::Galvanised, Pole, Pole + FVector(0.f, 0.f, 268.f), 6.f, true);
			Bench.Tube(EMapSurface::Galvanised, Pole + FVector(0.f, 0.f, 268.f), Pole + FVector(0.f, 0.f, 270.f), 7.f);
			const FVector Flag = Pole + FVector(-25.f, 0.f, 238.f);
			Bench.Box(EMapSurface::PaintBlue, Flag, FVector(44.f, 2.f, 50.f));
			for (const float Face : { -1.f, 1.f })
			{
				Bench.Box(EMapSurface::PaintWhite, Flag + FVector(0.f, Face * 1.3f, 3.f), FVector(32.f, 0.8f, 19.f));
				Bench.Box(EMapSurface::PaintBlue, Flag + FVector(0.f, Face * 1.7f, 6.f), FVector(27.f, 0.8f, 6.5f));
				for (const float Wheel : { -9.f, 9.f })
				{
					Bench.Tube(EMapSurface::PaintWhite, Flag + FVector(Wheel, Face * 0.9f, -7.f), Flag + FVector(Wheel, Face * 1.8f, -7.f), 7.f);
				}
			}
		});
		const FVector2D Front = At(Center, Yaw, 0.0, -2.1);
		Kit.Route(TEXT("Bus shelter: in off the road"), { Ground(Kit, Front), Bench.Frame.World(FVector(0.f, -20.f, 0.f)) });
		Kit.Mesh(EMapMesh::LitterBin, FTransform(Bench.Frame.Rotation(FQuat(FVector::UpVector, UE_PI)), Bench.Frame.World(FVector(-Width * 0.5f - 14.f, -52.f, 0.f))), EMapCollision::Block, EMapCull::Small);
		Kit.Reserve(Center, FVector2D(2.4, 1.6), Yaw, 0.6);
		return true;
	}

	/** The cottage's garage: red brick under tiles, its gable to the road, green doors shut on the car, a side door, a workshop's clutter in. */
	void Garage(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Center, double RoadEdge, FRandomStream& Random)
	{
		const float Yaw = Facing(FVector2D(0.0, 1.0));
		if (!Free(Kit, TEXT("garage"), Center, Yaw, FVector2D(3.3, 3.4)))
		{
			return;
		}
		FBuildingSpec Spec;
		Spec.Label = TEXT("Garage");
		Spec.Center = Center;
		Spec.Yaw = Yaw;
		Spec.Width = 620.f;
		Spec.Depth = 610.f;
		Spec.FloorHeight = 270.f;
		Spec.Wall = EMapSurface::BrickRed;
		Spec.Trim = EMapSurface::PaintWhite;
		Spec.FrameLook = EMapSurface::PaintWhite;
		Spec.Roof = EMapSurface::RoofTile;
		Spec.RoofKind = FBuildingSpec::ERoof::Gable;
		Spec.bRidgeAlongDepth = true;
		Spec.RoofPitch = 34.f;
		Spec.Eave = 28.f;
		Spec.Socle = EMapSurface::BrickOld;
		Spec.SocleHeight = 22.f;
		Spec.StepLook = EMapSurface::Concrete;
		Spec.FloorLook = EMapSurface::ConcreteDark;
		Spec.Interior = EMapSurface::BrickPainted;
		Spec.OpenWindows = FBuildingSpec::EOpenWindows::Broken;
		Spec.Plan = FBuildingSpec::EPlan::Open;
		Spec.Use = FBuildingSpec::EUse::Store;
		Spec.Doors = FBuildingSpec::EDoors::Plank;
		Spec.DoorLook = EMapSurface::PaintGreen;
		Spec.DoorAt = 0.83f;
		Spec.Windows = FBuildingSpec::EWindows::Casement;
		Spec.bGlazed = true;
		Spec.bFittings = true;
		Spec.Fittings = FBuildingSpec::EFittings::Pendant;
		Spec.Hood = FBuildingSpec::EHood::BrickLintel;
		Spec.bBackDoor = false;
		Spec.bDoorLamp = true;
		Spec.Frontage = FBuildingSpec::EFrontage::None;
		Spec.LootTheme = ELootTheme::Industrial;
		Spec.Loot = ELootTier::Basic;
		Spec.Seed = 611;
		Spec.Furnish = IronveilMapRooms::Garage;
		Spec.MapColor = FLinearColor(0.62f, 0.36f, 0.28f);
		constexpr float DoorX = -100.f;
		constexpr float DoorWidth = 270.f;
		Spec.FrontBlanks.Add(FVector2f(DoorX, DoorWidth + 40.f));
		Merged(Kit, Root, TEXT("SL_Garage"), [&]()
		{
			Building(Kit, Spec);
			float Lowest = 0.f;
			const float Floor = GroundUnder(Kit, Center, Yaw, Spec.Width, Spec.Depth, Lowest) + 25.f;
			const FVector2D World = FGeo::ToWorld2D(Center);
			const FBench Bench{ Kit, FMapFrame(FVector(World.X, World.Y, Floor - 6.f), Yaw) };
			ShutDoors(Bench, DoorX, DoorWidth, 226.f, -Spec.Depth * 0.5f, EMapSurface::PaintGreen, EMapSurface::PaintWhite, true);
			// The ramp up to them, then two strips of slabs to the road, grass left between.
			const float RampFoot = Kit.Geography.HeightAt(At(Center, Yaw, DoorX / 100.0, -Spec.Depth / 200.0 - 1.1)) - (Floor - 6.f);
			Bench.Beam(EMapSurface::Concrete, FVector(DoorX, -Spec.Depth * 0.5f - 6.f, -7.f), FVector(DoorX, -Spec.Depth * 0.5f - 118.f, RampFoot - 4.f), DoorWidth + 24.f, 12.f, true);
			for (const double Strip : { -0.72, 0.72 })
			{
				Slabs(Kit, At(Center, Yaw, DoorX / 100.0 + Strip, -Spec.Depth / 200.0 - 1.25), FVector2D(At(Center, Yaw, DoorX / 100.0 + Strip, 0.0).X, RoadEdge), 58.f, 74.f, EMapSurface::Concrete, Random);
			}
		});
		// The drive between the strips kept clear of tufts and props.
		const double Middle = At(Center, Yaw, DoorX / 100.0, 0.0).X;
		const double Front = Center.Y + Spec.Depth / 200.0;
		Kit.Reserve(FVector2D(Middle, (Front + RoadEdge) * 0.5), FVector2D(1.3, FMath::Max(RoadEdge - Front, 0.5) * 0.5), 0.f, 0.2);
	}

	/** The cottage's logs under a lean-to of their own by the garden fence: slatted ends and back, split rounds to the rafters. */
	void LogStore(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Center, FRandomStream& Random)
	{
		const float Yaw = Facing(FVector2D(1.0, 0.0));
		if (!Free(Kit, TEXT("log store"), Center, Yaw, FVector2D(1.7, 0.75)) || !Kit.Allow(TEXT("Log store")))
		{
			return;
		}
		constexpr float Width = 310.f;
		constexpr float Depth = 96.f;
		constexpr float Low = 158.f;
		constexpr float High = 188.f;
		float Lowest = 0.f;
		const float Highest = GroundUnder(Kit, Center, Yaw, Width, Depth, Lowest);
		const FVector2D World = FGeo::ToWorld2D(Center);
		const FBench Bench{ Kit, FMapFrame(FVector(World.X, World.Y, (Highest + Lowest) * 0.5f), Yaw) };
		const float Down = Highest - Lowest + 25.f;
		Kit.Footprint(Center, FVector2D(Width, Depth) / 200.0, Yaw, FLinearColor(0.5f, 0.42f, 0.32f));
		Merged(Kit, Root, TEXT("SL_LogStore"), [&]()
		{
			const float X = Width * 0.5f - 5.f;
			const float Y = Depth * 0.5f - 5.f;
			for (const float Post : { -1.f, 0.f, 1.f })
			{
				Bench.Box(EMapSurface::WoodDark, FVector(Post * X, -Y, (Low - Down) * 0.5f), FVector(8.f, 8.f, Low + Down));
				Bench.Box(EMapSurface::WoodDark, FVector(Post * X, Y, (High - Down) * 0.5f), FVector(8.f, 8.f, High + Down));
				Bench.Box(EMapSurface::Wood, FVector(Post * X, 0.f, 12.f), FVector(6.f, Depth, 10.f));
			}
			// The floor off the damp, and slats with gaps for the wind down the back and the ends.
			for (int32 Board = 0; Board < 6; ++Board)
			{
				Bench.Box(EMapSurface::Wood, FVector(0.f, -Y + 6.f + Board * 15.6f, 18.f), FVector(Width - 4.f, 12.f, 2.6f));
			}
			for (int32 Slat = 0; Slat < 11; ++Slat)
			{
				const float Z = 26.f + Slat * 14.f;
				Bench.Box(EMapSurface::BoardGrey, FVector(0.f, Y + 5.f, Z), FVector(Width + Random.FRandRange(-2.f, 3.f), 2.f, 10.5f), FRotator(Random.FRandRange(-0.25f, 0.25f), 0.f, 0.f).Quaternion());
				if (Z < Low - 6.f)
				{
					for (const float Side : { -1.f, 1.f })
					{
						Bench.Box(EMapSurface::BoardGrey, FVector(Side * (X + 5.f), 0.f, Z), FVector(2.f, Depth + Random.FRandRange(-2.f, 2.f), 10.5f));
					}
				}
			}
			// The rounds, laid ends out in rows that settle into each other, higher at one side where fewer have been burnt.
			for (const float Bay : { -1.f, 1.f })
			{
				const float From = Bay < 0.f ? -X + 6.f : 6.f;
				const float To = Bay < 0.f ? -6.f : X - 6.f;
				const float Full = Bay < 0.f ? Low - 22.f : 88.f;
				float Z = 20.f;
				for (int32 Row = 0; Z < Full; ++Row)
				{
					const float Size = Random.FRandRange(13.f, 16.5f);
					for (float Along = From + Size * (Row % 2 ? 0.85f : 0.5f); Along < To - Size * 0.4f;)
					{
						const float Round = Size * Random.FRandRange(0.82f, 1.06f);
						const float Off = Random.FRandRange(-5.f, 4.f);
						Bench.Tube(Random.FRand() < 0.72f ? EMapSurface::Wood : EMapSurface::BoardNatural, FVector(Along, -Y + 6.f + Off, Z + Round * 0.5f),
							FVector(Along + Random.FRandRange(-1.5f, 1.5f), Y - 8.f, Z + Round * 0.5f + Random.FRandRange(-1.f, 1.f)), Round);
						Along += Round * 0.99f;
					}
					Z += Size * 0.88f;
				}
				Kit.Solid(Bench.Frame, FVector((From + To) * 0.5f, 2.f, Full * 0.5f + 4.f), FVector(To - From + 14.f, Depth - 8.f, Full + 8.f));
			}
			// Rafters, battens and a tin roof, its fall to the front.
			const float Slope = FMath::Atan((High - Low) / (2.f * Y));
			for (const float Rafter : { -1.f, -0.33f, 0.33f, 1.f })
			{
				Bench.Beam(EMapSurface::WoodDark, FVector(Rafter * (X + 2.f), -Y - 26.f, Low + 3.f - 26.f * FMath::Tan(Slope)), FVector(Rafter * (X + 2.f), Y + 14.f, High + 3.f + 14.f * FMath::Tan(Slope)), 5.f, 8.f);
			}
			RoofPanel(Kit, Bench.Frame, EMapSurface::TinGreen, FVector(0.f, -6.f, (Low + High) * 0.5f + 8.f - 6.f * FMath::Tan(Slope)), FVector(Width + 36.f, (Depth + 44.f) / FMath::Cos(Slope), 2.f), Slope);
			Bench.Box(EMapSurface::WoodDark, FVector(0.f, -Y - 27.f, Low - 4.f), FVector(Width + 30.f, 2.6f, 13.f));
			// The block and the axe left in it, on the grass in front.
			const FVector Block(Width * 0.5f - 40.f, -Depth * 0.5f - 75.f, 0.f);
			const float BlockZ = static_cast<float>(Ground(Kit, At(Center, Yaw, Block.X / 100.0, Block.Y / 100.0)).Z - Bench.Frame.Transform.GetLocation().Z);
			Bench.Tube(EMapSurface::Wood, Block + FVector(0.f, 0.f, BlockZ - 8.f), Block + FVector(0.f, 0.f, BlockZ + 42.f), 46.f, true);
			{
				// The axe: a wedge whose edge runs the way its haft does, bitten into the block, its poll behind the eye.
				const FVector Haft = FVector(-0.8f, 0.17f, 0.52f).GetSafeNormal();
				const FVector Bite = (FVector::DownVector - Haft * FVector::DotProduct(FVector::DownVector, Haft)).GetSafeNormal();
				const FVector Eye = Block + FVector(5.f, -3.f, BlockZ + 51.f);
				const FQuat Lie = FRotationMatrix::MakeFromXZ(Haft, Bite).ToQuat();
				Kit.Mesh(EMapMesh::Prism, FTransform(Bench.Frame.Rotation(Lie), Bench.Frame.World(Eye + Bite * 1.5f), FVector(11.5f, 3.2f, 11.f) / 100.f), EMapCollision::None, EMapCull::Prop,
					Kit.Art.Surface(EMapSurface::Metal));
				Bench.Box(EMapSurface::Metal, Eye - Bite * 1.f, FVector(7.4f, 3.4f, 5.6f), Lie);
				Bench.Box(EMapSurface::RustDark, Eye - Bite * 4.6f, FVector(5.6f, 3.2f, 2.4f), Lie);
				const FVector Bend = Eye + Haft * 34.f - Bite * 1.6f;
				Bench.Beam(EMapSurface::Wood, Eye - Haft * 4.4f, Bend, 2.6f, 3.8f);
				Bench.Beam(EMapSurface::Wood, Bend - Haft * 0.8f, Eye + Haft * 62.f + Bite * 0.6f, 2.4f, 3.4f);
				Bench.Beam(EMapSurface::Wood, Eye + Haft * 61.f + Bite * 0.6f, Eye + Haft * 67.f + Bite * 2.4f, 2.8f, 4.6f);
				// What it has split, lying where it fell.
				for (int32 Split = 0; Split < 5; ++Split)
				{
					const float Way = 0.7f + Split * 1.25f;
					const FVector Off(FMath::Cos(Way) * (38.f + Split * 5.f), FMath::Sin(Way) * -(36.f + (Split % 2) * 12.f), 0.f);
					const FVector2D Spot = At(Center, Yaw, (Block.X + Off.X) / 100.0, (Block.Y + Off.Y) / 100.0);
					const float SpotZ = static_cast<float>(Ground(Kit, Spot).Z - Bench.Frame.Transform.GetLocation().Z);
					Kit.Mesh(EMapMesh::Prism, FTransform(Bench.Frame.Rotation(FQuat(FVector::UpVector, Way * 2.3f)), Bench.Frame.World(FVector(Block.X + Off.X, Block.Y + Off.Y, SpotZ - 0.8f)),
						FVector(34.f, 13.f + Split, 8.5f) / 100.f), EMapCollision::None, EMapCull::Prop, Kit.Art.Surface(Split % 2 ? EMapSurface::Wood : EMapSurface::BoardNatural));
				}
			}
		});
		Kit.Reserve(Center, FVector2D(1.9, 1.4), Yaw, 0.4);
	}

	/** A joiner's workshop behind the shop, off the side road: stained boards on brick, a green tin roof, wide doors shut and a side door in. */
	void Workshop(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Center, double RoadEdge, FRandomStream& Random)
	{
		const float Yaw = Facing(FVector2D(-1.0, 0.0));
		if (!Free(Kit, TEXT("workshop"), Center, Yaw, FVector2D(3.6, 3.2)))
		{
			return;
		}
		FBuildingSpec Spec;
		Spec.Label = TEXT("Workshop");
		Spec.Center = Center;
		Spec.Yaw = Yaw;
		Spec.Width = 700.f;
		Spec.Depth = 580.f;
		Spec.FloorHeight = 300.f;
		Spec.Wall = EMapSurface::BoardNatural;
		Spec.Trim = EMapSurface::PaintWhite;
		Spec.FrameLook = EMapSurface::PaintWhite;
		Spec.Roof = EMapSurface::TinGreen;
		Spec.RoofKind = FBuildingSpec::ERoof::Gable;
		Spec.RoofPitch = 27.f;
		Spec.Eave = 34.f;
		Spec.Socle = EMapSurface::BrickRed;
		Spec.SocleHeight = 46.f;
		Spec.StepLook = EMapSurface::Concrete;
		Spec.FloorLook = EMapSurface::FloorBoards;
		// The backs of its own boards inside, as built.
		Spec.Interior = EMapSurface::BoardNatural;
		Spec.OpenWindows = FBuildingSpec::EOpenWindows::Swung;
		Spec.Plan = FBuildingSpec::EPlan::Open;
		Spec.bWorkTables = true;
		Spec.Doors = FBuildingSpec::EDoors::Plank;
		Spec.DoorLook = EMapSurface::PaintWhite;
		Spec.DoorAt = 0.84f;
		Spec.Corners = FBuildingSpec::ECorners::Boards;
		Spec.bGlazed = true;
		Spec.bFittings = true;
		Spec.bGableVents = true;
		Spec.Fittings = FBuildingSpec::EFittings::Pendant;
		Spec.bBackDoor = false;
		Spec.bDoorLamp = true;
		Spec.Frontage = FBuildingSpec::EFrontage::None;
		Spec.LootTheme = ELootTheme::Industrial;
		Spec.Loot = ELootTier::Medium;
		Spec.Seed = 612;
		Spec.Furnish = IronveilMapRooms::Workshop;
		Spec.MapColor = FLinearColor(0.5f, 0.38f, 0.26f);
		constexpr float DoorX = -95.f;
		constexpr float DoorWidth = 280.f;
		Spec.FrontBlanks.Add(FVector2f(DoorX, DoorWidth + 40.f));
		Merged(Kit, Root, TEXT("SL_Workshop"), [&]()
		{
			Building(Kit, Spec);
			float Lowest = 0.f;
			const float Floor = GroundUnder(Kit, Center, Yaw, Spec.Width, Spec.Depth, Lowest) + 25.f;
			const FVector2D World = FGeo::ToWorld2D(Center);
			const FBench Bench{ Kit, FMapFrame(FVector(World.X, World.Y, Floor - 6.f), Yaw) };
			ShutDoors(Bench, DoorX, DoorWidth, 240.f, -Spec.Depth * 0.5f, EMapSurface::PaintWhite, EMapSurface::WoodDark, false);
			const double Front = Spec.Depth / 200.0;
			// One level apron cast in bays from the side road across both doors (gate 2, 2026-12-24: slabs laid one by one lay
			// about like spilled tiles), a ramp from it up to the wide ones.
			const FVector2D RampAt = At(Center, Yaw, DoorX / 100.0, -Front - 1.3);
			const double ApronTop = Forecourt(Kit, FBox2D(FVector2D(RoadEdge, Center.Y - 2.75), FVector2D(RampAt.X, Center.Y + 3.4)), true, RampAt);
			const float RampFoot = static_cast<float>(ApronTop) - (Floor - 6.f);
			Bench.Beam(EMapSurface::Concrete, FVector(DoorX, -Spec.Depth * 0.5f - 6.f, -7.f), FVector(DoorX, -Spec.Depth * 0.5f - 135.f, RampFoot - 5.4f), DoorWidth + 40.f, 12.f, true);
			// The stove's flue up the back wall, on brackets, past the eaves to its cowl.
			const float FlueY = Spec.Depth * 0.5f + 20.f;
			Bench.Tube(EMapSurface::RustDark, FVector(180.f, Spec.Depth * 0.5f - 4.f, 128.f), FVector(180.f, FlueY, 128.f), 15.f);
			Bench.Tube(EMapSurface::RustDark, FVector(180.f, FlueY, 112.f), FVector(180.f, FlueY, 470.f), 16.f);
			IronveilMapFittings::FlueCap(Kit, Bench.Frame, FVector(180.f, FlueY, 470.f), 16.f, EMapSurface::RustDark);
			for (const float Z : { 170.f, 262.f })
			{
				Bench.Tube(EMapSurface::Galvanised, FVector(180.f, FlueY, Z), FVector(180.f, FlueY, Z + 4.f), 18.f);
				Bench.Box(EMapSurface::Galvanised, FVector(180.f, Spec.Depth * 0.5f + 6.f, Z + 2.f), FVector(4.f, 14.f, 3.f));
			}
			// Sawn planks stacked on bearers along the north end, weathering before use.
			const float EndX = Spec.Width * 0.5f + 62.f;
			const float EndZ = static_cast<float>(Ground(Kit, At(Center, Yaw, EndX / 100.0, 0.4)).Z - Bench.Frame.Transform.GetLocation().Z);
			for (const float Bearer : { -90.f, 40.f, 170.f })
			{
				Bench.Box(EMapSurface::WoodDark, FVector(EndX, Bearer, EndZ + 4.f), FVector(70.f, 9.f, 12.f));
			}
			for (int32 Course = 0; Course < 7; ++Course)
			{
				for (int32 Plank = 0; Plank < 3; ++Plank)
				{
					const float Long = Random.FRandRange(285.f, 320.f);
					Bench.Box(Random.FRand() < 0.6f ? EMapSurface::Wood : EMapSurface::BoardNatural, FVector(EndX - 21.f + Plank * 21.f + Random.FRandRange(-1.f, 1.f), 40.f + Random.FRandRange(-9.f, 9.f),
						EndZ + 13.f + Course * 6.6f), FVector(19.f, Long, 4.2f), FRotator(0.f, Random.FRandRange(-0.8f, 0.8f), 0.f).Quaternion());
				}
				if (Course < 6)
				{
					for (const float Spacer : { -80.f, 45.f, 165.f })
					{
						Bench.Box(EMapSurface::Wood, FVector(EndX, Spacer, EndZ + 16.3f + Course * 6.6f), FVector(62.f, 3.f, 2.4f));
					}
				}
			}
			Kit.Solid(Bench.Frame, FVector(EndX, 40.f, EndZ + 28.f), FVector(68.f, 300.f, 60.f));
		});
		const double Middle = At(Center, Yaw, DoorX / 100.0, 0.0).Y;
		const double Front = Center.X - Spec.Depth / 200.0;
		Kit.Reserve(FVector2D((Front + RoadEdge) * 0.5, Center.Y + 0.33), FVector2D(FMath::Max(Front - RoadEdge, 0.5) * 0.5, 3.1), 90.f, 0.2);
		Kit.Reserve(At(Center, Yaw, 4.1, 0.4), FVector2D(0.6, 1.8), Yaw, 0.3);
	}

	/** The farm's hens: a boarded house on legs with a ramp and a nest box, and a wired run in front of it, straw on the ground. */
	void HenHouse(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Center, FRandomStream& Random)
	{
		const float Yaw = Facing(FVector2D(0.0, -1.0));
		if (!Free(Kit, TEXT("hen house"), Center, Yaw, FVector2D(2.8, 2.0)) || !Kit.Allow(TEXT("Hen house")))
		{
			return;
		}
		constexpr float RunWidth = 520.f;
		constexpr float RunDepth = 360.f;
		constexpr float RunHeight = 150.f;
		const FVector2D World = FGeo::ToWorld2D(Center);
		const FBench Bench{ Kit, FMapFrame(FVector(World.X, World.Y, 0.f), Yaw) };
		auto GroundAt = [&](float X, float Y) { return Kit.Geography.HeightAt(At(Center, Yaw, X / 100.0, Y / 100.0)); };
		Kit.Footprint(Center, FVector2D(RunWidth, RunDepth) / 200.0, Yaw, FLinearColor(0.56f, 0.5f, 0.4f));
		Merged(Kit, Root, TEXT("SL_HenHouse"), [&]()
		{
			// The house, in the run's back corner.
			constexpr float W = 190.f;
			constexpr float D = 135.f;
			constexpr float Leg = 48.f;
			constexpr float Wall = 96.f;
			const FVector House(RunWidth * 0.5f - W * 0.5f - 12.f, RunDepth * 0.5f - D * 0.5f - 12.f, GroundAt(RunWidth * 0.5f - W * 0.5f, RunDepth * 0.5f - D * 0.5f));
			const FBench Hut{ Kit, Bench.Frame.Child(House, 0.f) };
			for (const float X : { -1.f, 1.f })
			{
				for (const float Y : { -1.f, 1.f })
				{
					Hut.Box(EMapSurface::WoodDark, FVector(X * (W * 0.5f - 6.f), Y * (D * 0.5f - 6.f), (Leg - 25.f) * 0.5f), FVector(9.f, 9.f, Leg + 25.f));
				}
				Hut.Box(EMapSurface::WoodDark, FVector(X * (W * 0.5f - 1.f), 0.f, Leg + Wall * 0.5f), FVector(6.f, D + 5.f, 6.f));
				for (const float Y : { -1.f, 1.f })
				{
					Hut.Box(EMapSurface::PaintWhite, FVector(X * (W * 0.5f + 0.6f), Y * (D * 0.5f + 0.6f), Leg + Wall * 0.5f), FVector(6.f, 6.f, Wall + 2.f));
				}
			}
			Hut.Box(EMapSurface::Wood, FVector(0.f, 0.f, Leg + 1.f), FVector(W + 6.f, D + 6.f, 5.f));
			Hut.Box(EMapSurface::BoardRed, FVector(0.f, 0.f, Leg + 2.f + Wall * 0.5f), FVector(W, D, Wall));
			Kit.Solid(Hut.Frame, FVector(0.f, 0.f, (Leg + Wall) * 0.5f), FVector(W, D, Leg + Wall));
			PitchedRoof(Kit, Hut.Frame, W, D, Leg + Wall + 1.f, 26.f, EMapSurface::TinGrey, EMapSurface::BoardRed, 6.f, false, false, false, false, EMapSurface::PaintWhite, false, 14.f);
			// The pop hole with its slide drawn up, the ramp and its treads; the nest box and its lid on the end.
			const float Face = -D * 0.5f;
			Hut.Box(EMapSurface::PaintBlack, FVector(-45.f, Face - 0.8f, Leg + 22.f), FVector(30.f, 1.4f, 38.f));
			for (const float Side : { -1.f, 1.f })
			{
				Hut.Box(EMapSurface::PaintWhite, FVector(-45.f + Side * 18.f, Face - 2.f, Leg + 42.f), FVector(5.f, 4.f, 80.f));
			}
			Hut.Box(EMapSurface::Wood, FVector(-45.f, Face - 2.4f, Leg + 62.f), FVector(31.f, 2.f, 38.f));
			Hut.Beam(EMapSurface::Wood, FVector(-45.f, Face - 2.f, Leg + 1.f), FVector(-45.f, Face - 112.f, 3.f), 30.f, 2.6f);
			for (int32 Tread = 0; Tread < 7; ++Tread)
			{
				const float Down = (Tread + 0.7f) / 7.5f;
				Hut.Box(EMapSurface::WoodDark, FVector(-45.f, Face - 2.f - 110.f * Down, FMath::Lerp(Leg + 3.4f, 5.4f, Down)), FVector(29.f, 2.6f, 2.6f));
			}
			Hut.Box(EMapSurface::PaintBlack, FVector(42.f, Face - 0.8f, Leg + 62.f), FVector(48.f, 1.4f, 26.f));
			for (int32 Bar = 0; Bar < 7; ++Bar)
			{
				Hut.Tube(EMapSurface::Galvanised, FVector(21.f + Bar * 7.f, Face - 2.2f, Leg + 48.f), FVector(21.f + Bar * 7.f, Face - 2.2f, Leg + 76.f), 0.9f);
			}
			for (const float Z : { Leg + 47.f, Leg + 77.f })
			{
				Hut.Box(EMapSurface::PaintWhite, FVector(42.f, Face - 2.2f, Z), FVector(58.f, 4.f, 4.6f));
			}
			const float EndX = W * 0.5f;
			Hut.Box(EMapSurface::BoardRed, FVector(EndX + 17.f, 8.f, Leg + 27.f), FVector(34.f, 96.f, 34.f), FQuat::Identity, true);
			Hut.Box(EMapSurface::TinGrey, FVector(EndX + 17.f, 8.f, Leg + 49.f), FVector(42.f, 104.f, 2.4f), FRotator(-14.f, 0.f, 0.f).Quaternion());

			// The run: sawn posts, rails top and foot, wire stretched over them, its foot boarded against the fox.
			struct FSide { FVector2D From; FVector2D To; };
			const FVector2D Half(RunWidth * 0.5, RunDepth * 0.5);
			const FSide Sides[] = { { { -Half.X, -Half.Y }, { Half.X, -Half.Y } }, { { Half.X, -Half.Y }, Half }, { Half, { -Half.X, Half.Y } }, { { -Half.X, Half.Y }, { -Half.X, -Half.Y } } };
			for (const FSide& Side : Sides)
			{
				const double Length = FVector2D::Distance(Side.From, Side.To);
				const int32 Bays = FMath::RoundToInt(Length / 175.0);
				for (int32 Bay = 0; Bay < Bays; ++Bay)
				{
					const FVector2D A = FMath::Lerp(Side.From, Side.To, static_cast<double>(Bay) / Bays);
					const FVector2D B = FMath::Lerp(Side.From, Side.To, static_cast<double>(Bay + 1) / Bays);
					const FVector FootA(A.X, A.Y, GroundAt(A.X, A.Y));
					const FVector FootB(B.X, B.Y, GroundAt(B.X, B.Y));
					const FVector Up(0.f, 0.f, 1.f);
					Bench.Beam(EMapSurface::WoodDark, FootA - Up * 25.f, FootA + FVector(Random.FRandRange(-2.f, 2.f), Random.FRandRange(-2.f, 2.f), RunHeight + 4.f), 7.f, 7.f, true);
					for (const float Z : { 80.f, RunHeight })
					{
						Bench.Beam(EMapSurface::Wood, FootA + Up * Z, FootB + Up * (Z + Random.FRandRange(-1.f, 1.f)), 3.6f, 6.f);
					}
					Bench.Beam(EMapSurface::BoardGrey, FootA + Up * 10.f, FootB + Up * 10.f, 2.4f, 19.f);
					// The wire: the chain-link's own fabric between its two rails, at a third of the size.
					const FVector Middle = (FootA + FootB) * 0.5f;
					const FQuat Turn = FRotationMatrix::MakeFromX(FVector(FootB.X - FootA.X, FootB.Y - FootA.Y, 0.0)).ToQuat();
					Kit.Mesh(EMapMesh::ChainLink, FTransform(Bench.Frame.Rotation(Turn), Bench.Frame.World(Middle), FVector(Length / Bays / IronveilMapBarriers::ChainLinkLength, 0.4f,
						RunHeight / IronveilMapBarriers::ChainLinkHeight)), EMapCollision::None, EMapCull::Prop, nullptr, false);
					Kit.Box(Bench.Frame, EMapSurface::Metal, Middle + FVector(0.f, 0.f, RunHeight * 0.5f), FVector(Length / Bays, 5.f, RunHeight), Turn, EMapCollision::Railing, EMapCull::Prop);
				}
			}
			// Straw thrown down, a trough and a drinker in the run.
			for (int32 Wisp = 0; Wisp < 9; ++Wisp)
			{
				const float X = Random.FRandRange(-Half.X + 60.f, Half.X - 60.f);
				const float Y = Random.FRandRange(-Half.Y + 50.f, 10.f);
				Bench.Box(EMapSurface::Straw, FVector(X, Y, GroundAt(X, Y) + 0.4f), FVector(Random.FRandRange(60.f, 120.f), Random.FRandRange(50.f, 90.f), 2.4f), FRotator(0.f, Random.FRandRange(0.f, 180.f), 0.f).Quaternion());
			}
			const FVector Trough(-120.f, -60.f, GroundAt(-120.f, -60.f));
			Bench.Box(EMapSurface::Galvanised, Trough + FVector(0.f, 0.f, 4.f), FVector(110.f, 20.f, 3.f));
			for (const float Lip : { -1.f, 1.f })
			{
				Bench.Box(EMapSurface::Galvanised, Trough + FVector(0.f, Lip * 11.f, 9.f), FVector(110.f, 2.f, 13.f), FRotator(0.f, 0.f, Lip * 14.f).Quaternion());
				Bench.Box(EMapSurface::Galvanised, Trough + FVector(Lip * 55.f, 0.f, 8.f), FVector(2.f, 24.f, 13.f));
			}
		});
		Kit.Reserve(Center, FVector2D(2.9, 2.1), Yaw, 0.5);
	}

	/** The parish's pump house beside the road: a rendered box under a slab, a steel door, louvres, and its pipes and valve outside. */
	void PumpHouse(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Center, double RoadEdge, FRandomStream& Random)
	{
		const float Yaw = Facing(FVector2D(0.0, 1.0));
		if (!Free(Kit, TEXT("pump house"), Center, Yaw, FVector2D(2.6, 1.7)) || !Kit.Allow(TEXT("Pump house")))
		{
			return;
		}
		constexpr float W = 300.f;
		constexpr float D = 250.f;
		constexpr float H = 236.f;
		float Lowest = 0.f;
		const float Highest = GroundUnder(Kit, Center, Yaw, W + 170.f, D + 40.f, Lowest);
		const FVector2D World = FGeo::ToWorld2D(Center);
		const FBench Bench{ Kit, FMapFrame(FVector(World.X, World.Y, Highest + 10.f), Yaw) };
		const float Down = Highest + 10.f - Lowest + 30.f;
		Kit.Footprint(Center, FVector2D(W, D) / 200.0, Yaw, FLinearColor(0.66f, 0.66f, 0.63f));
		Merged(Kit, Root, TEXT("SL_PumpHouse"), [&]()
		{
			Bench.Box(EMapSurface::Concrete, FVector(38.f, 0.f, -Down * 0.5f), FVector(W + 150.f, D + 60.f, Down), FQuat::Identity, true);
			Bench.Box(EMapSurface::BrickOld, FVector(0.f, 0.f, 14.f), FVector(W + 5.f, D + 5.f, 28.f));
			Bench.Box(EMapSurface::RenderGrey, FVector(0.f, 0.f, H * 0.5f), FVector(W, D, H), FQuat::Identity, true);
			// The roof slab with a drip under its edge and an upstand round it.
			Bench.Box(EMapSurface::Concrete, FVector(0.f, 0.f, H + 8.f), FVector(W + 44.f, D + 44.f, 16.f), FQuat::Identity, true);
			Bench.Box(EMapSurface::Concrete, FVector(0.f, 0.f, H + 18.f), FVector(W + 30.f, D + 30.f, 5.f));
			Bench.Tube(EMapSurface::Galvanised, FVector(60.f, 40.f, H + 18.f), FVector(60.f, 40.f, H + 56.f), 12.f);
			Bench.Tube(EMapSurface::Galvanised, FVector(60.f, 40.f, H + 56.f), FVector(60.f, 40.f, H + 66.f), 24.f);
			// The steel door: its frame, two pressed panels, hinges, a hasp and a warning plate with a bolt of lightning.
			const float Face = -D * 0.5f;
			const float DoorX = -60.f;
			for (const float Side : { -1.f, 1.f })
			{
				Bench.Box(EMapSurface::Metal, FVector(DoorX + Side * 48.f, Face - 3.f, 103.f), FVector(8.f, 9.f, 206.f));
			}
			Bench.Box(EMapSurface::Metal, FVector(DoorX, Face - 3.f, 206.f), FVector(104.f, 9.f, 8.f));
			Bench.Box(EMapSurface::PaintGreen, FVector(DoorX, Face - 2.f, 102.f), FVector(88.f, 4.f, 200.f));
			for (const float Z : { 54.f, 150.f })
			{
				for (const float Side : { -1.f, 1.f })
				{
					Bench.Box(EMapSurface::PaintGreen, FVector(DoorX + Side * 32.f, Face - 4.8f, Z), FVector(3.4f, 2.f, 78.f));
				}
				for (const float End : { -1.f, 1.f })
				{
					Bench.Box(EMapSurface::PaintGreen, FVector(DoorX, Face - 4.8f, Z + End * 37.5f), FVector(67.f, 2.f, 3.4f));
				}
				Bench.Tube(EMapSurface::Metal, FVector(DoorX - 44.f, Face - 6.f, Z - 8.f), FVector(DoorX - 44.f, Face - 6.f, Z + 8.f), 3.4f);
			}
			Bench.Box(EMapSurface::Metal, FVector(DoorX + 36.f, Face - 6.f, 102.f), FVector(16.f, 2.4f, 5.f));
			Bench.Box(EMapSurface::Metal, FVector(DoorX + 38.f, Face - 7.6f, 95.f), FVector(5.f, 2.4f, 7.f));
			Bench.Box(EMapSurface::CraneYellow, FVector(DoorX, Face - 4.6f, 150.f), FVector(24.f, 0.8f, 24.f));
			Bench.Beam(EMapSurface::PaintBlack, FVector(DoorX + 3.f, Face - 5.2f, 159.f), FVector(DoorX - 3.f, Face - 5.2f, 149.f), 0.6f, 2.6f);
			Bench.Beam(EMapSurface::PaintBlack, FVector(DoorX + 4.f, Face - 5.2f, 151.f), FVector(DoorX - 3.f, Face - 5.2f, 141.f), 0.6f, 2.6f);
			Bench.Box(EMapSurface::Concrete, FVector(DoorX, Face - 34.f, 1.f), FVector(120.f, 60.f, 6.f));
			IronveilMapFittings::FFace Front;
			Front.In = Bench.Frame;
			Front.FaceY = Face;
			Front.Outward = -1.f;
			IronveilMapFittings::BulkheadLamp(Kit, Front, DoorX, 224.f);
			IronveilMapFittings::Louvre(Kit, Front, 78.f, 158.f, 74.f, 60.f, EMapSurface::PaintGreen);
			IronveilMapFittings::FFace End;
			End.In = Bench.Frame.Child(FVector::ZeroVector, 90.f);
			End.FaceY = W * 0.5f;
			End.Outward = 1.f;
			IronveilMapFittings::FFace Pipes = End;
			Pipes.FaceY = -W * 0.5f;
			Pipes.Outward = -1.f;
			IronveilMapFittings::MeterBox(Kit, End, -40.f, 128.f);
			IronveilMapFittings::Pipe(Kit, End, EMapSurface::Galvanised, -40.f, 160.f, 232.f, 3.f);

			// The main, out through the wall, over its flanges and down: a wheel valve on it, a gauge, a saddle under it.
			const float X0 = W * 0.5f;
			constexpr float MainY = 20.f;
			constexpr float MainZ = 62.f;
			const EMapSurface Water = EMapSurface::PaintBlue;
			Bench.Tube(Water, FVector(X0 - 4.f, MainY, MainZ), FVector(X0 + 76.f, MainY, MainZ), 17.f);
			Bench.Tube(Water, FVector(X0 + 76.f, MainY, MainZ + 8.5f), FVector(X0 + 76.f, MainY, -12.f), 17.f);
			for (const float X : { X0 + 2.f, X0 + 24.f, X0 + 29.f, X0 + 55.f, X0 + 60.f })
			{
				Bench.Tube(Water, FVector(X, MainY, MainZ), FVector(X + 3.4f, MainY, MainZ), 28.f);
			}
			for (int32 Bolt = 0; Bolt < 6; ++Bolt)
			{
				const float Angle = UE_TWO_PI * Bolt / 6.f;
				const FVector Ring(0.f, FMath::Cos(Angle) * 11.4f, FMath::Sin(Angle) * 11.4f);
				Bench.Tube(EMapSurface::Metal, FVector(X0 + 22.f, MainY, MainZ) + Ring, FVector(X0 + 35.f, MainY, MainZ) + Ring, 2.4f);
				Bench.Tube(EMapSurface::Metal, FVector(X0 + 53.f, MainY, MainZ) + Ring, FVector(X0 + 66.f, MainY, MainZ) + Ring, 2.4f);
			}
			Bench.Tube(Water, FVector(X0 + 44.f, MainY, MainZ - 13.f), FVector(X0 + 44.f, MainY, MainZ + 15.f), 23.f);
			Bench.Tube(Water, FVector(X0 + 44.f, MainY, MainZ + 15.f), FVector(X0 + 44.f, MainY, MainZ + 34.f), 9.f);
			Bench.Tube(EMapSurface::Metal, FVector(X0 + 44.f, MainY, MainZ + 34.f), FVector(X0 + 44.f, MainY, MainZ + 50.f), 3.2f);
			constexpr int32 Rim = 12;
			for (int32 Part = 0; Part < Rim; ++Part)
			{
				const float A = UE_TWO_PI * Part / Rim;
				const float B = UE_TWO_PI * (Part + 1) / Rim;
				const FVector Hub(X0 + 44.f, MainY, MainZ + 46.f);
				Bench.Tube(EMapSurface::PaintRed, Hub + FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * 17.f, Hub + FVector(FMath::Cos(B), FMath::Sin(B), 0.f) * 17.f, 2.8f);
				if (Part % 3 == 0)
				{
					Bench.Tube(EMapSurface::PaintRed, Hub, Hub + FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * 17.f, 2.f);
				}
			}
			Bench.Box(EMapSurface::Concrete, FVector(X0 + 44.f, MainY, 24.f), FVector(20.f, 34.f, 50.f), FQuat::Identity, true);
			Bench.Tube(Water, FVector(X0 + 76.f, MainY, 0.f), FVector(X0 + 76.f, MainY, 4.f), 29.f);
			Bench.Tube(EMapSurface::Galvanised, FVector(X0 - 2.f, MainY + 52.f, 40.f), FVector(X0 + 14.f, MainY + 52.f, 40.f), 7.f);
			Bench.Tube(EMapSurface::Galvanised, FVector(X0 + 12.f, MainY + 52.f, 43.f), FVector(X0 + 12.f, MainY + 52.f, -6.f), 7.f);
			Kit.Solid(Bench.Frame, FVector(X0 + 42.f, MainY, 40.f), FVector(88.f, 30.f, 80.f));
			Slabs(Kit, At(Center, Yaw, DoorX / 100.0, -D / 200.0 - 0.75), FVector2D(At(Center, Yaw, DoorX / 100.0, 0.0).X, RoadEdge), 74.f, 66.f, EMapSurface::Paving, Random);
		});
		Kit.Reserve(Center, FVector2D(2.6, 1.7), Yaw, 0.6);
	}

	/**
	 * The open steel shelter over the barn: six posts on concrete pads, trussed frames and purlins under a rusting tin
	 * roof, its weather end sheeted, bales stacked to the eaves in one half and the other left to drive in.
	 */
	void HayShelter(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Center, float Yaw, FRandomStream& Random)
	{
		if (!Free(Kit, TEXT("hay shelter"), Center, Yaw, FVector2D(5.3, 3.5)) || !Kit.Allow(TEXT("Hay shelter")))
		{
			return;
		}
		constexpr float Length = 1000.f;
		constexpr float Span = 620.f;
		constexpr float Eaves = 400.f;
		constexpr float Rise = 74.f;
		float Lowest = 0.f;
		const float Highest = GroundUnder(Kit, Center, Yaw, Length, Span, Lowest);
		const FVector2D World = FGeo::ToWorld2D(Center);
		const FBench Bench{ Kit, FMapFrame(FVector(World.X, World.Y, Highest), Yaw) };
		auto GroundAt = [&](float X, float Y) { return Kit.Geography.HeightAt(At(Center, Yaw, X / 100.0, Y / 100.0)) - Highest; };
		Kit.Footprint(Center, FVector2D(Length, Span) / 200.0, Yaw, FLinearColor(0.55f, 0.36f, 0.28f));
		Merged(Kit, Root, TEXT("SL_HayShelter"), [&]()
		{
			const float Y = Span * 0.5f - 12.f;
			const float Slope = FMath::Atan(Rise / (Span * 0.5f));
			// Rolled sections: two flanges and a web.
			auto Section = [&](const FVector& From, const FVector& To, float Deep, float Wide, bool bSolid)
			{
				const FQuat Turn = FRotationMatrix::MakeFromXY(To - From, FVector::ForwardVector).ToQuat();
				const FVector Middle = (From + To) * 0.5f;
				const float Long = (To - From).Size();
				for (const float Side : { -1.f, 1.f })
				{
					Bench.Box(EMapSurface::PaintRed, Middle + Turn.RotateVector(FVector(0.f, 0.f, Side * (Deep * 0.5f - 0.7f))), FVector(Long, Wide, 1.4f), Turn);
				}
				Bench.Box(EMapSurface::PaintRed, Middle, FVector(Long, 1.2f, Deep - 2.f), Turn);
				if (bSolid)
				{
					Kit.Solid(Bench.Frame, Middle, FVector(Long, Wide, Deep), Turn);
				}
			};
			for (const float X : { -Length * 0.5f + 12.f, 0.f, Length * 0.5f - 12.f })
			{
				for (const float Side : { -1.f, 1.f })
				{
					const float Foot = GroundAt(X, Side * Y);
					Bench.Box(EMapSurface::Concrete, FVector(X, Side * Y, Foot - 12.f), FVector(52.f, 52.f, 44.f), FRotator(0.f, Random.FRandRange(-4.f, 4.f), 0.f).Quaternion(), true);
					Bench.Box(EMapSurface::RustDark, FVector(X, Side * Y, Foot + 11.f), FVector(32.f, 32.f, 2.4f));
					Section(FVector(X, Side * Y, Foot + 10.f), FVector(X, Side * Y, Eaves), 17.f, 14.f, true);
					// The rafter up to the ridge and the haunch under it.
					Section(FVector(X, Side * (Y + 34.f), Eaves - 34.f * FMath::Tan(Slope)), FVector(X, 0.f, Eaves + Rise - 5.f), 15.f, 11.f, false);
					Bench.Beam(EMapSurface::PaintRed, FVector(X, Side * (Y - 6.f), Eaves - 62.f), FVector(X, Side * (Y - 76.f), Eaves + 10.f), 8.f, 8.f);
				}
				// The tie and its hangers.
				Bench.Tube(EMapSurface::PaintRed, FVector(X, -Y, Eaves - 8.f), FVector(X, Y, Eaves - 8.f), 3.4f);
				for (const float Hang : { -0.42f, 0.f, 0.42f })
				{
					Bench.Tube(EMapSurface::PaintRed, FVector(X, Hang * Y, Eaves - 8.f), FVector(X, Hang * Y, Eaves + Rise * (1.f - FMath::Abs(Hang)) - 6.f), 2.4f);
				}
			}
			for (const float Side : { -1.f, 1.f })
			{
				for (const float Out : { 0.06f, 0.36f, 0.68f, 1.06f })
				{
					Bench.Box(EMapSurface::Galvanised, FVector(0.f, Side * Out * Y, Eaves + Rise - Out * Y * FMath::Tan(Slope) + 6.f), FVector(Length + 44.f, 6.f, 10.f), FQuat(FVector::ForwardVector, -Side * Slope));
				}
				const float Across = (Span * 0.5f + 34.f) / FMath::Cos(Slope);
				const float MidY = Side * (Span * 0.5f + 34.f) * 0.5f;
				RoofPanel(Kit, Bench.Frame, EMapSurface::TinRust, FVector(0.f, MidY, Eaves + Rise + 13.f - FMath::Abs(MidY) * FMath::Tan(Slope)), FVector(Length + 70.f, Across, 2.f), -Side * Slope);
				// The gutter's board and the wind braces between the end posts.
				Bench.Box(EMapSurface::Galvanised, FVector(0.f, Side * (Span * 0.5f + 36.f), Eaves - 4.f), FVector(Length + 66.f, 2.f, 14.f));
				const float X0 = -Length * 0.5f + 12.f;
				Bench.Tube(EMapSurface::PaintRed, FVector(X0, Side * Y, Eaves - 20.f), FVector(-20.f, Side * Y, 140.f), 2.6f);
				Bench.Tube(EMapSurface::PaintRed, FVector(X0, Side * Y, 140.f), FVector(-20.f, Side * Y, Eaves - 20.f), 2.6f);
			}
			Bench.Box(EMapSurface::Galvanised, FVector(0.f, 0.f, Eaves + Rise + 16.f), FVector(Length + 70.f, 34.f, 2.4f));
			// The weather end sheeted from a metre up, a row of light left under the roof; the gable over the open end.
			const float EndX = Length * 0.5f - 1.f;
			Bench.Box(EMapSurface::CladOlive, FVector(EndX, 0.f, (Eaves + 96.f) * 0.5f), FVector(4.f, Span - 6.f, Eaves - 96.f), FQuat::Identity, true);
			for (const float Z : { 118.f, 250.f, Eaves - 20.f })
			{
				Bench.Box(EMapSurface::Galvanised, FVector(EndX - 7.f, 0.f, Z), FVector(8.f, Span - 30.f, 6.f));
			}
			for (const float End : { -1.f, 1.f })
			{
				Kit.Mesh(EMapMesh::Prism, FTransform(Bench.Frame.Rotation(), Bench.Frame.World(FVector(End * EndX, 0.f, Eaves + 1.f)), FVector(4.f, Span + 20.f, Rise + 4.f) / 100.f), EMapCollision::None,
					EMapCull::Building, Kit.Art.Surface(EMapSurface::CladOlive));
			}
		});
		// Round bales, on their sides under the sheeted end: three, two and one, and a couple rolled loose by them.
		constexpr float Bale = 128.f;
		for (int32 Row = 0; Row < 2; ++Row)
		{
			for (int32 Tier = 0; Tier < 3; ++Tier)
			{
				for (int32 Place = 0; Place < 3 - Tier; ++Place)
				{
					const float X = Length * 0.5f - 105.f - Row * 134.f + Random.FRandRange(-4.f, 4.f);
					const float Y = (Place - (2 - Tier) * 0.5f) * (Bale + 6.f) + Random.FRandRange(-3.f, 3.f);
					const float Z = GroundAt(X, Y) + Tier * Bale * 0.86f;
					Kit.Mesh(EMapMesh::RoundBale, FTransform(Bench.Frame.Rotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(Random.FRandRange(-4.f, 4.f)))), Bench.Frame.World(FVector(X, Y, Z))),
						EMapCollision::Block, EMapCull::Prop);
				}
			}
		}
		Kit.Mesh(EMapMesh::RoundBale, FTransform(Bench.Frame.Rotation(FQuat(FVector::UpVector, 1.2f)), Bench.Frame.World(FVector(-20.f, 170.f, GroundAt(-20.f, 170.f)))), EMapCollision::Block, EMapCull::Prop);
		Kit.Mesh(EMapMesh::PalletStack, FTransform(Bench.Frame.Rotation(FQuat(FVector::UpVector, 0.15f)), Bench.Frame.World(FVector(-330.f, 205.f, GroundAt(-330.f, 205.f)))), EMapCollision::Block, EMapCull::Prop);
		Kit.Loot(Bench.Frame.World(FVector(-250.f, 60.f, GroundAt(-250.f, 60.f))), ELootTier::Medium, Random, ELootTheme::Industrial);
		Kit.Loot(Bench.Frame.World(FVector(30.f, -170.f, GroundAt(30.f, -170.f))), ELootTier::Basic, Random, ELootTheme::Industrial);
		const FVector2D Out = At(Center, Yaw, -6.6, 0.0);
		const FVector2D In = At(Center, Yaw, -2.0, -0.6);
		Kit.Route(TEXT("Hay shelter: in at the open end"), { Ground(Kit, Out), Ground(Kit, In) });
		Kit.Reserve(Center, FVector2D(5.4, 3.6), Yaw, 0.6);
	}
}

void IronveilMapHamlet::Build(FIronveilMapKit& Kit, const FString& MergeRoot, const FVector2D& ShopDoor, double ShopHalf, TFunctionRef<double(double)> RoadYAt)
{
	using namespace IronveilMapHamletDetail;
	// Their own stream: drawn from the hamlet's, they would shift every pick after them.
	FRandomStream Random(2047);
	constexpr double RoadHalf = 3.25;
	constexpr double SideRoadEdge = 747.75;
	ShopYard(Kit, MergeRoot, ShopDoor, ShopHalf, RoadYAt(ShopDoor.X) + RoadHalf + 0.35, Random);
	// Where the verge by the junction is free, the nearest to the farm's gate first.
	for (const double X : { 731.0, 727.0, 735.5, 739.5, 723.0 })
	{
		if (BusShelter(Kit, MergeRoot, FVector2D(X, RoadYAt(X) - RoadHalf - 2.4), Random))
		{
			break;
		}
	}
	PumpHouse(Kit, MergeRoot, FVector2D(714.0, RoadYAt(714.0) - RoadHalf - 5.6), RoadYAt(714.0) - RoadHalf - 0.2, Random);
	Garage(Kit, MergeRoot, FVector2D(773.2, 702.2), RoadYAt(773.2) - RoadHalf - 0.2, Random);
	LogStore(Kit, MergeRoot, FVector2D(798.9, 702.6), Random);
	Workshop(Kit, MergeRoot, FVector2D(757.2, 745.0), SideRoadEdge + 0.2, Random);
	HenHouse(Kit, MergeRoot, FVector2D(719.0, 757.4), Random);
	HayShelter(Kit, MergeRoot, FVector2D(797.5, 766.0), 90.f + 180.f, Random);
}
