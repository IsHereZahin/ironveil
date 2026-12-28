#include "IronveilMapStripLand.h"

#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapBench.h"
#include "IronveilMapBunker.h"
#include "IronveilMapGeography.h"
#include "IronveilMapKit.h"
#include "IronveilMapWallArt.h"
#include "IronveilMeshBuilder.h"

namespace IronveilMapStripLandDetail
{
	using namespace IronveilMapBench;
	using FGeo = FIronveilMapGeography;

	FQuat Leaned(float Pitch, float Yaw, float Roll)
	{
		return FRotator(Pitch, Yaw, Roll).Quaternion();
	}

	/** The highest ground under a footprint at Center (half sizes in metres along its frame's axes), and the lowest. */
	float HighestUnder(const FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, const FVector2D& Half, float& OutLowest)
	{
		return IronveilMapBuild::GroundUnder(Kit, Center, Yaw, static_cast<float>(Half.X * 200.0), static_cast<float>(Half.Y * 200.0), OutLowest);
	}

	// -----------------------------------------------------------------------------------------------------------------
	// The apron. All of it lies in the ground the bunker keeps clear (IronveilMapBunker::Claim), so nothing asks for room.

	/** A frame on the apron's level at a point of the bunker's own space (m), Turn from its way out. */
	FMapFrame OnApron(const FIronveilMapKit& Kit, const IronveilMapBunker::FSite& Site, const FVector2D& Local, float Turn)
	{
		return FMapFrame(Ground(Kit, Site.ToMap(Local)), Site.Yaw + Turn);
	}

	/** Wheeled steps to an engine's height, as crews have at a transport's wing: up them one looks over the wing walls' ends and the strip. */
	void ServicingSteps(FIronveilMapKit& Kit, const FMapFrame& Frame)
	{
		const FBench Bench{ Kit, Frame };
		constexpr int32 Risers = 10;
		constexpr float Riser = 23.f;
		constexpr float Tread = 25.f;
		constexpr float Width = 92.f;
		constexpr float Top = Riser * Risers;
		constexpr float Head = 50.f;
		constexpr float Back = 196.f;
		constexpr float Foot = Head - Tread * (Risers - 1);
		constexpr float Side = Width * 0.5f + 2.f;
		constexpr float StepRailHeight = 98.f;
		const EMapSurface Paint = EMapSurface::CraneYellow;
		const EMapSurface Zinc = EMapSurface::Galvanised;
		for (int32 Step = 1; Step < Risers; ++Step)
		{
			Bench.Box(Zinc, FVector(Foot + Tread * (Step - 0.5f), 0.f, Riser * Step - 2.f), FVector(Tread + 3.f, Width - 4.f, 4.f), FQuat::Identity, true);
		}
		Bench.Box(Zinc, FVector((Head + Back) * 0.5f, 0.f, Top - 2.f), FVector(Back - Head, Width, 4.f), FQuat::Identity, true);
		for (const float Y : { -Side, Side })
		{
			Bench.Beam(Paint, FVector(Foot - 4.f, Y, 3.f), FVector(Head + 3.f, Y, Top - 8.f), 4.f, 19.f);
			Bench.Box(Paint, FVector((Head + Back) * 0.5f, Y, Top - 8.f), FVector(Back - Head + 4.f, 5.f, 14.f));
			// The legs on their wheeled frame, braced.
			for (const float X : { Head + 6.f, Back - 6.f })
			{
				Bench.Tube(Paint, FVector(X, Y, 28.f), FVector(X, Y, Top - 12.f), 7.f);
			}
			Bench.Tube(Paint, FVector(Head + 6.f, Y, 34.f), FVector(Back - 6.f, Y, Top - 24.f), 4.f);
			Bench.Tube(Paint, FVector(Foot + 40.f, Y, 28.f), FVector(Back - 2.f, Y, 28.f), 8.f);
			for (const float X : { Foot + 62.f, Back - 22.f })
			{
				const float Out = FMath::Sign(Y);
				Bench.Tube(EMapSurface::PaintBlack, FVector(X, Y + Out * 5.f, 21.f), FVector(X, Y + Out * 17.f, 21.f), 42.f);
				Bench.Tube(Zinc, FVector(X, Y + Out * 4.f, 21.f), FVector(X, Y + Out * 18.f, 21.f), 15.f);
				Bench.Box(Paint, FVector(X, Y + Out * 2.f, 36.f), FVector(12.f, 8.f, 22.f));
			}
			// Rails up the flight and round the platform; the head stays open to the engine, with a chain across.
			const FVector Up(0.f, 0.f, StepRailHeight);
			const FVector Low(Foot + 8.f, Y, Riser);
			const FVector High(Head, Y, Top);
			const FVector End(Back - 2.f, Y, Top);
			Bench.Tube(Paint, Low + Up, High + Up, 4.4f);
			Bench.Tube(Paint, High + Up, End + Up, 4.4f);
			Bench.Tube(Paint, Low + Up * 0.52f, High + Up * 0.52f, 3.6f);
			Bench.Tube(Paint, High + Up * 0.52f, End + Up * 0.52f, 3.6f);
			for (const FVector& Post : { Low, (Low + High) * 0.5f, High, End })
			{
				Bench.Tube(Paint, Post - FVector(0.f, 0.f, 8.f), Post + Up, 4.4f);
			}
			// Players only: what is shot between two rails goes through.
			for (const TPair<FVector, FVector>& Length : { TPair<FVector, FVector>(Low, High), TPair<FVector, FVector>(High, End) })
			{
				const FVector Way = Length.Value - Length.Key;
				Kit.Box(Frame, Paint, (Length.Key + Length.Value + Up) * 0.5f, FVector(Way.Size(), 5.f, StepRailHeight), FRotationMatrix::MakeFromX(Way).ToQuat(), EMapCollision::Railing, EMapCull::Prop);
			}
		}
		for (const float Z : { 28.f, 112.f })
		{
			Bench.Tube(Paint, FVector(Back - 6.f, -Side, Z), FVector(Back - 6.f, Side, Z), 6.f);
		}
		// The chain, slack between its hooks.
		Bench.Tube(Zinc, FVector(Back - 2.f, -Side, Top + 92.f), FVector(Back - 1.f, 0.f, Top + 78.f), 2.2f);
		Bench.Tube(Zinc, FVector(Back - 1.f, 0.f, Top + 78.f), FVector(Back - 2.f, Side, Top + 92.f), 2.2f);
		// Its legs and braces are no wall; what stands in the way under it is the wheeled frame.
		Kit.Solid(Frame, FVector((Head + Back) * 0.5f, 0.f, 16.f), FVector(Back - Head, Width + 30.f, 40.f));
		Kit.Route(TEXT("Servicing steps"), { Frame.World(FVector(Foot - 130.f, 0.f, 0.f)), Frame.World(FVector(Foot + 14.f, 0.f, Riser)), Frame.World(FVector(Head + 30.f, 0.f, Top)), Frame.World(FVector(Back - 60.f, 0.f, Top)) });
	}

	/** A plank box framed in battens, a stay across its long sides, its foot at Foot, turned by Turn. */
	void Crate(const FBench& Bench, EMapSurface Look, const FVector& Foot, const FVector& Size, float Turn)
	{
		const FQuat Set = Leaned(0.f, Turn, 0.f);
		const FVector Middle = Foot + FVector(0.f, 0.f, Size.Z * 0.5f);
		constexpr float Wide = 9.f;
		constexpr float Proud = 2.2f;
		auto Batten = [&](const FVector& Off, const FVector& Length, float Tilt = 0.f)
		{
			Bench.Box(Look, Middle + Set.RotateVector(Off), Length, Set * FQuat(FVector::RightVector, Tilt));
		};
		Bench.Box(Look, Middle, Size, Set, true);
		for (const float Side : { -1.f, 1.f })
		{
			const float Y = Side * (Size.Y + Proud) * 0.5f;
			const float X = Side * (Size.X + Proud) * 0.5f;
			for (const float End : { -1.f, 1.f })
			{
				Batten(FVector(0.f, Y, End * (Size.Z - Wide) * 0.5f), FVector(Size.X + 2.f * Proud, Proud, Wide));
				Batten(FVector(End * (Size.X - Wide) * 0.5f, Y, 0.f), FVector(Wide, Proud, Size.Z - 2.f * Wide));
				Batten(FVector(X, 0.f, End * (Size.Z - Wide) * 0.5f), FVector(Proud, Size.Y, Wide));
			}
			const FVector2D Opening(Size.X - 2.f * Wide, Size.Z - 2.f * Wide);
			Batten(FVector(0.f, Y - Side * 0.4f, 0.f), FVector(static_cast<float>(Opening.Size()) - 6.f, Proud - 0.8f, Wide - 1.f), Side * static_cast<float>(FMath::Atan2(Opening.Y, Opening.X)));
		}
	}

	/** A skid of heavy boards on three bearers, as a truck's forks take it. Returns the height of its top. */
	float Skid(const FBench& Bench, const FVector& Foot, const FVector2D& Size, float Turn, FRandomStream& Random)
	{
		const FQuat Set = Leaned(0.f, Turn, 0.f);
		for (const float Y : { -0.44f, 0.f, 0.44f })
		{
			Bench.Box(EMapSurface::Wood, Foot + Set.RotateVector(FVector(0.f, Y * Size.Y, 5.f)), FVector(Size.X, 10.f, 12.f), Set);
		}
		constexpr int32 Boards = 7;
		const float Pitch = static_cast<float>(Size.X) / Boards;
		for (int32 Board = 0; Board < Boards; ++Board)
		{
			Bench.Box(EMapSurface::Wood, Foot + Set.RotateVector(FVector((Board + 0.5f - Boards * 0.5f) * Pitch, Random.FRandRange(-1.5f, 1.5f), 12.6f)), FVector(Pitch - 2.4f, Size.Y, 3.4f), Set);
		}
		return 14.3f;
	}

	/** Cargo set down at the apron's rim and never flown: boxes two high lashed to one skid, a long case for a propeller's blades on the other. */
	void CargoStand(FIronveilMapKit& Kit, const FMapFrame& Frame, FRandomStream& Random)
	{
		const FBench Bench{ Kit, Frame };
		{
			const FVector Place(-128.f, -6.f, 0.f);
			constexpr float Turn = -3.f;
			const float Deck = Skid(Bench, Place, FVector2D(214.0, 142.0), Turn, Random);
			const FQuat Set = Leaned(0.f, Turn, 0.f);
			Crate(Bench, EMapSurface::Wood, Place + Set.RotateVector(FVector(-53.f, 2.f, Deck)), FVector(98.f, 122.f, 92.f), Turn + 1.5f);
			Crate(Bench, EMapSurface::PaintGreen, Place + Set.RotateVector(FVector(52.f, -4.f, Deck)), FVector(96.f, 118.f, 88.f), Turn - 2.f);
			Crate(Bench, EMapSurface::Wood, Place + Set.RotateVector(FVector(-30.f, 4.f, Deck + 92.f)), FVector(112.f, 88.f, 66.f), Turn + 9.f);
			// Lashed down over the lower two with steel band, one of them burst.
			for (const float X : { -76.f, 74.f })
			{
				const float High = Deck + (X < 0.f ? 92.f : 88.f);
				for (const float Side : { -1.f, 1.f })
				{
					if (X < 0.f || Side < 0.f)
					{
						Bench.Box(EMapSurface::RustDark, Place + Set.RotateVector(FVector(X, Side * 65.f, (High + 6.f) * 0.5f)), FVector(3.6f, 1.f, High - 4.f), Set);
					}
				}
				Bench.Box(EMapSurface::RustDark, Place + Set.RotateVector(FVector(X, X < 0.f ? 0.f : -16.f, High + 0.9f)), FVector(3.6f, X < 0.f ? 131.f : 98.f, 1.f), Set);
			}
		}
		{
			const FVector Place(116.f, 14.f, 0.f);
			constexpr float Turn = 8.f;
			const float Deck = Skid(Bench, Place, FVector2D(214.0, 110.0), Turn, Random);
			const FQuat Set = Leaned(0.f, Turn, 0.f);
			Crate(Bench, EMapSurface::PaintGreen, Place + Set.RotateVector(FVector(6.f, -8.f, Deck)), FVector(232.f, 74.f, 84.f), Turn);
			for (const float X : { -64.f, 78.f })
			{
				for (const float Y : { -46.4f, 30.4f })
				{
					Bench.Box(EMapSurface::RustDark, Place + Set.RotateVector(FVector(X, Y, Deck + 42.f)), FVector(5.f, 1.2f, 84.f), Set);
				}
				Bench.Box(EMapSurface::RustDark, Place + Set.RotateVector(FVector(X, -8.f, Deck + 84.8f)), FVector(5.f, 78.f, 1.2f), Set);
			}
			Crate(Bench, EMapSurface::Wood, Place + FVector(24.f, 92.f, -1.f), FVector(62.f, 52.f, 46.f), 31.f);
		}
	}

	/** The low tractor that puts the transport back into its hall, left at the rim with the bar still on its hook. Its nose along local X. */
	void Tug(FIronveilMapKit& Kit, const FMapFrame& Frame)
	{
		const FBench Bench{ Kit, Frame };
		const EMapSurface Paint = EMapSurface::CraneYellow;
		const EMapSurface Black = EMapSurface::PaintBlack;
		const EMapSurface Steel = EMapSurface::RustDark;
		constexpr float Axle = 37.f;
		constexpr float WheelX = 96.f;
		// The frame between cast weights, the bonnet with its grille and lamps, the dash.
		Bench.Box(Paint, FVector(0.f, 0.f, 57.f), FVector(292.f, 100.f, 32.f), FQuat::Identity, true);
		Bench.Box(Steel, FVector(156.f, 0.f, 50.f), FVector(22.f, 148.f, 44.f), FQuat::Identity, true);
		Bench.Box(Steel, FVector(-155.f, 0.f, 54.f), FVector(20.f, 148.f, 36.f), FQuat::Identity, true);
		Bench.Box(Paint, FVector(90.f, 0.f, 92.f), FVector(108.f, 84.f, 40.f), FQuat::Identity, true);
		Bench.Box(Paint, FVector(88.f, 0.f, 114.f), FVector(100.f, 74.f, 5.f));
		Bench.Box(Black, FVector(144.4f, 0.f, 91.f), FVector(2.f, 56.f, 28.f));
		for (int32 Bar = 0; Bar < 4; ++Bar)
		{
			Bench.Box(Paint, FVector(145.8f, 0.f, 81.f + Bar * 6.8f), FVector(1.6f, 56.f, 2.f));
		}
		for (const float Y : { -34.f, 34.f })
		{
			Bench.Tube(Black, FVector(138.f, Y, 120.f), FVector(150.f, Y, 120.f), 15.f);
			Bench.Tube(Paint, FVector(140.f, Y, 107.f), FVector(140.f, Y, 114.f), 4.f);
		}
		for (const float Side : { -1.f, 1.f })
		{
			for (int32 Slot = 0; Slot < 4; ++Slot)
			{
				Bench.Box(Black, FVector(62.f + Slot * 14.f, Side * 42.4f, 95.f), FVector(4.f, 1.2f, 20.f), Leaned(-12.f, 0.f, 0.f));
			}
		}
		Bench.Tube(Steel, FVector(58.f, -30.f, 114.f), FVector(58.f, -30.f, 158.f), 6.f);
		Bench.Tube(Steel, FVector(58.f, -30.f, 156.f), FVector(48.f, -30.f, 166.f), 5.f);
		Bench.Box(Paint, FVector(29.f, 0.f, 98.f), FVector(14.f, 104.f, 58.f), FQuat::Identity, true);
		Bench.Box(Black, FVector(21.4f, 14.f, 114.f), FVector(2.f, 62.f, 18.f));
		// The driver's place: a floor between the guards, a bench with a split back, the wheel on its column.
		Bench.Box(Black, FVector(-10.f, 0.f, 74.4f), FVector(66.f, 104.f, 3.f));
		Bench.Box(Paint, FVector(-58.f, 0.f, 88.f), FVector(42.f, 104.f, 30.f), FQuat::Identity, true);
		Bench.Box(Black, FVector(-56.f, 0.f, 106.f), FVector(42.f, 98.f, 8.f), Leaned(2.f, 0.f, 0.f));
		for (const float Y : { -25.f, 25.f })
		{
			Bench.Box(Black, FVector(-83.f, Y, 128.f), FVector(8.f, 46.f, 34.f), Leaned(10.f, 0.f, 0.f));
		}
		Bench.Box(Paint, FVector(-112.f, 0.f, 82.f), FVector(66.f, 116.f, 18.f), FQuat::Identity, true);
		Bench.Box(Steel, FVector(-114.f, -8.f, 100.f), FVector(44.f, 78.f, 18.f), Leaned(0.f, 4.f, 0.f), true);
		const FVector Hub(-10.f, -26.f, 128.f);
		const FVector Column = FVector(-0.72f, 0.f, 0.69f).GetSafeNormal();
		Bench.Tube(Black, FVector(22.f, -26.f, 98.f), Hub, 4.f);
		const FVector Across = FVector::CrossProduct(Column, FVector::RightVector);
		constexpr int32 Rim = 10;
		for (int32 Part = 0; Part < Rim; ++Part)
		{
			const float A = UE_TWO_PI * Part / Rim;
			const float B = UE_TWO_PI * (Part + 1) / Rim;
			const FVector From = Hub + (FVector::RightVector * FMath::Cos(A) + Across * FMath::Sin(A)) * 19.f;
			Bench.Tube(Black, From, Hub + (FVector::RightVector * FMath::Cos(B) + Across * FMath::Sin(B)) * 19.f, 3.f);
			if (Part % 5 == 0 || Part == 7)
			{
				Bench.Tube(Black, From, Hub, 2.f);
			}
		}
		for (const float X : { -WheelX, WheelX })
		{
			for (const float Side : { -1.f, 1.f })
			{
				Bench.Tube(Black, FVector(X, Side * 51.f, Axle), FVector(X, Side * 75.f, Axle), Axle * 2.f, true);
				Bench.Tube(Paint, FVector(X, Side * 54.f, Axle), FVector(X, Side * 76.4f, Axle), 38.f);
				Bench.Tube(Steel, FVector(X, Side * 60.f, Axle), FVector(X, Side * 79.f, Axle), 14.f);
				// The guard: flat over the tyre, turned down before and behind it.
				Bench.Box(Paint, FVector(X, Side * 63.f, 82.f), FVector(76.f, 28.f, 4.f));
				Bench.Box(Paint, FVector(X + 44.f, Side * 63.f, 73.f), FVector(24.f, 28.f, 4.f), Leaned(-48.f, 0.f, 0.f));
				Bench.Box(Paint, FVector(X - 44.f, Side * 63.f, 73.f), FVector(24.f, 28.f, 4.f), Leaned(48.f, 0.f, 0.f));
			}
		}
		// The bar: from the hook down to its own pair of small wheels, the claw for the nose gear at the end.
		Bench.Box(Steel, FVector(-172.f, 0.f, 52.f), FVector(16.f, 14.f, 14.f));
		const FVector Hook(-176.f, 0.f, 50.f);
		const FVector Claw(-544.f, 46.f, 17.f);
		const FVector Way = Claw - Hook;
		Bench.Tube(Paint, Hook, Claw, 9.f);
		const FVector Wheels = Hook + Way * 0.8f;
		const FVector Beside = FVector::CrossProduct(FVector::UpVector, Way).GetSafeNormal();
		Bench.Tube(Steel, FVector(Wheels.X, Wheels.Y, 14.f) - Beside * 27.f, FVector(Wheels.X, Wheels.Y, 14.f) + Beside * 27.f, 4.f);
		for (const float Side : { -1.f, 1.f })
		{
			Bench.Tube(Black, FVector(Wheels.X, Wheels.Y, 14.f) + Beside * (Side * 25.f), FVector(Wheels.X, Wheels.Y, 14.f) + Beside * (Side * 33.f), 28.f);
			Bench.Beam(Steel, Claw + Beside * (Side * 15.f), Claw + Beside * (Side * 15.f) + Way.GetSafeNormal() * 30.f, 5.f, 10.f);
		}
		Bench.Beam(Steel, Claw - Beside * 18.f, Claw + Beside * 18.f, 10.f, 10.f);
	}

	// -----------------------------------------------------------------------------------------------------------------
	// The fields.

	/**
	 * The strip's fuel stand: a tank on two cradles inside a low blockwork wall that would hold what leaks, one corner of it
	 * knocked down long ago and the way in since; drums by its end. Its length along local X, the fallen corner at +X, -Y.
	 */
	void FuelStand(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Center, float Yaw, FRandomStream& Random)
	{
		constexpr float W = 840.f;
		constexpr float D = 440.f;
		constexpr float Thick = 22.f;
		constexpr float Course = 23.f;
		constexpr int32 Courses = 4;
		constexpr float High = Course * Courses;
		if (!Free(Kit, TEXT("fuel stand"), Center, Yaw, FVector2D(4.4, 2.4)) || !Kit.Allow(TEXT("Fuel stand")))
		{
			return;
		}
		float Lowest = 0.f;
		const float Floor = HighestUnder(Kit, Center, Yaw, FVector2D(4.3, 2.3), Lowest) + 5.f;
		const FVector2D World = FGeo::ToWorld2D(Center);
		const FBench Bench{ Kit, FMapFrame(FVector(World.X, World.Y, Floor), Yaw) };
		const float Down = Floor - Lowest + 25.f;
		Kit.Footprint(Center, FVector2D(W, D) / 200.0, Yaw, FLinearColor(0.6f, 0.6f, 0.57f));
		Merged(Kit, Root, TEXT("SL_FuelStand"), [&]()
		{
			Bench.Box(EMapSurface::Concrete, FVector(0.f, 0.f, -Down * 0.5f), FVector(W + 24.f, D + 24.f, Down), FQuat::Identity, true);
			// A length of the wall from A to B: whole up to Broken of it, from there stepped down course by course.
			auto Wall = [&](const FVector2D& A, const FVector2D& B, float Broken)
			{
				const FVector2D Way = (B - A).GetSafeNormal();
				const float Length = static_cast<float>(FVector2D::Distance(A, B));
				const FQuat Set = Leaned(0.f, static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Way.Y, Way.X))), 0.f);
				auto Row = [&](float Long, float Bottom, float Top)
				{
					Bench.Box(EMapSurface::RenderGrey, FVector(A + Way * (Long * 0.5f), (Bottom + Top) * 0.5f), FVector(Long, Thick, Top - Bottom), Set, true);
				};
				if (Broken >= 1.f)
				{
					Row(Length, 0.f, High);
				}
				else
				{
					float Long = Length;
					for (int32 Layer = 0; Layer < Courses; ++Layer)
					{
						Long -= Layer == 0 ? 0.f : (Layer % 2 ? 44.f : 22.f) + Random.FRandRange(0.f, 14.f);
						Row(Long, Layer * Course, (Layer + 1) * Course);
					}
				}
				const float Capped = Broken >= 1.f ? Length + 4.f : Length * Broken;
				Bench.Box(EMapSurface::Concrete, FVector(A + Way * (Capped * 0.5f - 2.f), High + 3.f), FVector(Capped, Thick + 7.f, 7.f), Set, true);
			};
			const float X = (W - Thick) * 0.5f;
			const float Y = (D - Thick) * 0.5f;
			Wall(FVector2D(-X, Y), FVector2D(X + Thick * 0.5f, Y), 1.f);
			Wall(FVector2D(-X, Y - Thick * 0.5f), FVector2D(-X, -Y - Thick * 0.5f), 1.f);
			Wall(FVector2D(-X + Thick * 0.5f, -Y), FVector2D(X - 176.f, -Y), 0.72f);
			Wall(FVector2D(X, Y - Thick * 0.5f), FVector2D(X, -Y + 96.f), 0.6f);
			// What fell lies about the corner.
			const FVector Fallen[] = { { X - 96.f, -Y - 26.f, 6.f }, { X - 34.f, -Y + 18.f, 10.f }, { X - 150.f, -Y + 44.f, 10.f }, { X + 34.f, -Y + 40.f, 2.f }, { X - 58.f, -Y - 74.f, 0.f }, { X - 22.f, -Y + 58.f, 28.f } };
			for (const FVector& Block : Fallen)
			{
				Bench.Box(EMapSurface::RenderGrey, Block, FVector(Random.FRand() < 0.3f ? 24.f : 44.f, 21.f, 21.f), Leaned(Random.FRandRange(-9.f, 9.f), Random.FRandRange(0.f, 180.f), Random.FRandRange(-12.f, 12.f)));
			}

			// The tank in its cradles: dished ends, bands, a manhole, a vent with its head turned down.
			constexpr float AxisZ = 148.f;
			constexpr float Half = 252.f;
			constexpr float TankX = -46.f;
			auto Along = [&](EMapSurface Look, float From, float To, float Diameter, bool bSolid = false)
			{
				Bench.Tube(Look, FVector(TankX + From, 0.f, AxisZ), FVector(TankX + To, 0.f, AxisZ), Diameter, bSolid);
			};
			const EMapSurface Paint = EMapSurface::TinGreen;
			const EMapSurface Steel = EMapSurface::RustDark;
			Along(Paint, -Half, Half, 180.f, true);
			Along(Paint, -Half - 11.f, Half + 11.f, 158.f);
			Along(Paint, -Half - 18.f, Half + 18.f, 112.f);
			for (const float Band : { -150.f, 150.f })
			{
				Along(Steel, Band - 4.f, Band + 4.f, 183.4f);
				Bench.Box(EMapSurface::Concrete, FVector(TankX + Band, 0.f, 37.f), FVector(38.f, 154.f, 76.f), FQuat::Identity, true);
				for (const float Side : { -1.f, 1.f })
				{
					Bench.Box(EMapSurface::Concrete, FVector(TankX + Band, Side * 66.f, 84.f), FVector(38.f, 26.f, 34.f), Leaned(0.f, 0.f, Side * -34.f));
				}
			}
			Bench.Tube(Paint, FVector(TankX + 40.f, 0.f, AxisZ + 84.f), FVector(TankX + 40.f, 0.f, AxisZ + 104.f), 58.f);
			Bench.Tube(Steel, FVector(TankX + 40.f, 0.f, AxisZ + 104.f), FVector(TankX + 40.f, 0.f, AxisZ + 109.f), 66.f);
			const FVector Vent(TankX - 178.f, 0.f, AxisZ + 86.f);
			Bench.Tube(Steel, Vent, Vent + FVector(0.f, 0.f, 78.f), 6.f);
			Bench.Tube(Steel, Vent + FVector(0.f, 0.f, 78.f), Vent + FVector(16.f, 0.f, 88.f), 6.f);
			Bench.Tube(Steel, Vent + FVector(16.f, 0.f, 88.f), Vent + FVector(28.f, 0.f, 74.f), 8.f);
			// The draw-off at its end: a stub, a valve with its wheel, a pipe down and out through the wall.
			const float EndX = TankX + Half + 16.f;
			Bench.Tube(Steel, FVector(EndX, 26.f, 88.f), FVector(EndX + 58.f, 26.f, 88.f), 9.f);
			Bench.Tube(Steel, FVector(EndX + 26.f, 26.f, 88.f), FVector(EndX + 26.f, 26.f, 112.f), 7.f);
			Bench.Tube(Steel, FVector(EndX + 26.f, 26.f, 112.f), FVector(EndX + 26.f, 26.f, 115.f), 27.f);
			Bench.Tube(Steel, FVector(EndX + 56.f, 26.f, 91.f), FVector(EndX + 56.f, 26.f, 12.f), 9.f);
			Bench.Tube(Steel, FVector(EndX + 56.f, 26.f, 14.f), FVector(X + 70.f, 26.f, 14.f), 9.f);
			// A ladder against its side.
			for (const float Rail : { -19.f, 19.f })
			{
				Bench.Tube(Steel, FVector(TankX + 40.f + Rail, -128.f, 1.f), FVector(TankX + 40.f + Rail, -60.f, 252.f), 4.f);
			}
			for (int32 Rung = 1; Rung < 8; ++Rung)
			{
				const float T = Rung / 8.f;
				Bench.Tube(Steel, FVector(TankX + 21.f, FMath::Lerp(-128.f, -60.f, T), 252.f * T), FVector(TankX + 59.f, FMath::Lerp(-128.f, -60.f, T), 252.f * T), 2.6f);
			}

			// Drums at the closed end outside: two on their feet, one on its side.
			auto Drum = [&](const FVector& Foot, const FQuat& Set)
			{
				const FVector Up = Set.RotateVector(FVector(0.f, 0.f, 88.f));
				Bench.Tube(Steel, Foot, Foot + Up, 57.f, true);
				for (const float Ring : { 0.02f, 0.34f, 0.66f, 0.98f })
				{
					Bench.Tube(Steel, Foot + Up * (Ring - 0.014f), Foot + Up * (Ring + 0.014f), 60.f);
				}
			};
			auto Below = [&](float LX, float LY) { return Kit.Geography.HeightAt(At(Center, Yaw, LX / 100.0, LY / 100.0)) - Floor; };
			const FVector2D Stand[] = { { -W * 0.5f - 52.f, -66.f }, { -W * 0.5f - 46.f, 2.f } };
			for (const FVector2D& Spot : Stand)
			{
				Drum(FVector(Spot, Below(Spot.X, Spot.Y) - 3.f), FQuat::Identity);
			}
			const FVector2D Rolled(-W * 0.5f - 138.f, 62.f);
			Drum(FVector(Rolled, Below(Rolled.X, Rolled.Y) + 25.f), Leaned(0.f, 63.f, 0.f) * FQuat(FVector::RightVector, UE_HALF_PI));
		});
		Kit.Loot(Bench.Frame.World(FVector(250.f, -140.f, 2.f)), ELootTier::Medium, Random, ELootTheme::Industrial);
		Kit.Route(TEXT("Fuel stand: in by its fallen corner and round the tank"),
			{ Ground(Kit, At(Center, Yaw, W / 200.0 + 0.6, -D / 200.0 - 1.4)), Bench.Frame.World(FVector(318.f, -150.f, 2.f)), Bench.Frame.World(FVector(-60.f, -152.f, 2.f)) });
		Kit.Reserve(Center - FVector2D(0.6, 0.0), FVector2D(5.2, 2.5), Yaw, 0.5);
	}

	/**
	 * Cast blocks that once shut the way across the fields to the strip, in a row along a field's margin since: one gone, one
	 * dragged aside for the tractor, the rest let into the ground and sunk each its own way. A player runs
	 * through between any two of them.
	 */
	void RoadBlocks(FIronveilMapKit& Kit, const FString& Root, const FVector2D& From, const FVector2D& To, FRandomStream& Random)
	{
		if (!Kit.Allow(TEXT("Row of road blocks")))
		{
			return;
		}
		constexpr int32 Count = 9;
		constexpr int32 Gone = 3;
		constexpr int32 Dragged = 4;
		const FVector2D Way = (To - From) / (Count - 1);
		const FVector2D Side = FVector2D(-Way.Y, Way.X).GetSafeNormal();
		const float Yaw = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Way.X, Way.Y)));
		Merged(Kit, Root, TEXT("SL_RoadBlocks"), [&]()
		{
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const bool bDragged = Index == Dragged;
				const FVector2D Spot = From + Way * Index + Side * (bDragged ? 2.3 : Random.FRandRange(-0.18f, 0.18f));
				const float Turn = Yaw + (bDragged ? 34.f : Random.FRandRange(-6.f, 6.f));
				if (Index == Gone || !Free(Kit, TEXT("road block"), Spot, Turn, FVector2D(0.7, 0.7)))
				{
					continue;
				}
				const FBench Bench{ Kit, FMapFrame(Ground(Kit, Spot), Turn) };
				const float High = Random.FRandRange(108.f, 126.f);
				const FQuat Lean = Leaned(Random.FRandRange(-4.f, 4.f), 0.f, bDragged ? 9.f : Random.FRandRange(-4.f, 4.f));
				constexpr float Broad = 122.f;
				constexpr float Under = 40.f;
				Bench.Box(EMapSurface::Concrete, Lean.RotateVector(FVector(0.f, 0.f, (High - Under) * 0.5f)), FVector(Broad, Broad, High + Under), Lean, true);
				Kit.Reserve(Spot, FVector2D(0.7, 0.7), Turn, 0.3);
				Kit.DarkFoot(Spot, 1.2);
			}
		});
	}

	/**
	 * The hut the strip was worked from: whitewashed brick under a slab with a kerb round it, a broad window to the strip and
	 * one down it, the wind sock hanging over its roof. One room of 5.8 by 5.2 m with two doors.
	 * Its front, local -Y, looks at the strip.
	 */
	void WatchHut(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Center, float Yaw, FRandomStream& Random)
	{
		using namespace IronveilMapBuild;
		constexpr float W = 624.f;
		constexpr float D = 564.f;
		constexpr float H = 272.f;
		constexpr float Thick = 22.f;
		constexpr float DoorWide = 150.f;
		constexpr float DoorHigh = 236.f;
		if (!Free(Kit, TEXT("watch hut"), Center, Yaw, FVector2D(4.0, 3.7)) || !Kit.Allow(TEXT("Watch hut")))
		{
			return;
		}
		float Lowest = 0.f;
		const float Floor = HighestUnder(Kit, Center, Yaw, FVector2D(3.3, 3.0), Lowest) + 9.f;
		const FVector2D World = FGeo::ToWorld2D(Center);
		const FBench Bench{ Kit, FMapFrame(FVector(World.X, World.Y, Floor), Yaw) };
		const FMapFrame Ends = Bench.Frame.Child(FVector::ZeroVector, 90.f);
		const float Down = Floor - Lowest + 30.f;
		const EMapSurface Brick = EMapSurface::BrickPainted;
		const EMapSurface Cast = EMapSurface::Concrete;
		const EMapSurface White = EMapSurface::Trim;
		const EMapSurface Black = EMapSurface::PaintBlack;
		// Local places of the two doors: at the back by the south end, and in the north end towards the hill.
		constexpr float BackDoorX = -170.f;
		constexpr float EndDoorY = 150.f;
		Kit.Footprint(Center, FVector2D(W, D) / 200.0, Yaw, FLinearColor(0.74f, 0.73f, 0.7f));
		FVector BackOut;
		FVector EndOut;
		Merged(Kit, Root, TEXT("SL_WatchHut"), [&]()
		{
			Bench.Box(Cast, FVector(0.f, 0.f, -Down * 0.5f), FVector(W + 34.f, D + 34.f, Down), FQuat::Identity, true);
			const float Y = (D - Thick) * 0.5f;
			const float X = (W - Thick) * 0.5f;
			auto Window = [](float Middle, float Width) { return FMapOpening{ Middle, Width, 96.f, 212.f, true }; };
			auto Door = [=](float Middle) { return FMapOpening{ Middle, DoorWide, 0.f, DoorHigh, false }; };
			Wall(Kit, Bench.Frame, Brick, White, -W * 0.5f, W, -Y, 0.f, H, { Window(W * 0.5f + 40.f, 330.f) }, -1.f, Thick, false);
			Wall(Kit, Bench.Frame, Brick, White, -W * 0.5f, W, Y, 0.f, H, { Door(W * 0.5f + BackDoorX) }, 1.f, Thick, false);
			// In the ends' frame local X runs to the back and local Y to the south end.
			const float Inner = D - 2.f * Thick;
			Wall(Kit, Ends, Brick, White, -Inner * 0.5f, Inner, X, 0.f, H, { Window(Inner * 0.5f - 60.f, 190.f) }, 1.f, Thick, false);
			Wall(Kit, Ends, Brick, White, -Inner * 0.5f, Inner, -X, 0.f, H, { Door(Inner * 0.5f + EndDoorY) }, -1.f, Thick, false);
			Kit.InsideRoom(Bench.Frame, FBox(FVector(-W * 0.5f + Thick, -D * 0.5f + Thick, 0.f), FVector(W * 0.5f - Thick, D * 0.5f - Thick, H)));
			// What is left in the windows, their glass long gone: the mullions, and a rail across that a grown man climbs in under.
			for (const float Bar : { -70.f, 40.f, 150.f })
			{
				Bench.Box(White, FVector(Bar, -Y, 154.f), FVector(6.f, 9.f, 114.f));
			}
			Bench.Box(White, FVector(40.f, -Y, 196.f), FVector(322.f, 7.f, 5.f));
			Kit.Box(Ends, White, FVector(-60.f, X, 154.f), FVector(6.f, 9.f, 114.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			Kit.Box(Ends, White, FVector(-60.f, X, 196.f), FVector(182.f, 7.f, 5.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			// The doors stand open against the wall outside, ledged and braced, each a little off its hinge.
			auto Leaf = [&](const FMapFrame& In, float HingeX, float FaceY, float Outward, float Away, float Open)
			{
				const FMapFrame Hung = In.Child(FVector(HingeX, FaceY + Outward * 5.f, 0.f), (Away > 0.f ? 0.f : 180.f) + Away * Outward * Open);
				const float Inside = Away * Outward;
				Kit.Box(Hung, EMapSurface::Wood, FVector(73.f, 0.f, 121.f), FVector(144.f, 4.f, 230.f), FQuat(FVector::RightVector, 0.012f), EMapCollision::None, EMapCull::Prop);
				for (const float Z : { 34.f, 122.f, 208.f })
				{
					Kit.Box(Hung, EMapSurface::Wood, FVector(73.f, Inside * 3.4f, Z), FVector(136.f, 3.f, 15.f), FQuat(FVector::RightVector, 0.012f), EMapCollision::None, EMapCull::Prop);
				}
				Kit.Box(Hung, EMapSurface::Wood, FVector(73.f, Inside * 3.2f, 78.f), FVector(150.f, 2.6f, 12.f), FQuat(FVector::RightVector, -0.5f), EMapCollision::None, EMapCull::Prop);
			};
			Leaf(Bench.Frame, BackDoorX + DoorWide * 0.5f, D * 0.5f, 1.f, 1.f, 9.f);
			Leaf(Ends, EndDoorY - DoorWide * 0.5f, -W * 0.5f, -1.f, -1.f, 14.f);

			// The slab, and set back on it a cast kerb that holds the rain, a zinc cap over that with its lip hanging out. In squares of
			// black and white, as such huts are painted, the edge read from the apron as a row of teeth (2026-12-28).
			constexpr float Eave = 36.f;
			constexpr float SlabTop = H + 16.f;
			constexpr float SetBack = 11.f;
			constexpr float KerbThick = 13.f;
			constexpr float KerbHigh = 20.f;
			constexpr float Lip = 4.f;
			Bench.Box(Cast, FVector(0.f, 0.f, H + 8.f), FVector(W + 2.f * Eave, D + 2.f * Eave, 16.f), FQuat::Identity, true);
			const FVector2D KerbOut(W * 0.5f + Eave - SetBack, D * 0.5f + Eave - SetBack);
			for (const float Side : { -1.f, 1.f })
			{
				const float Out = Side * (KerbOut.Y - KerbThick * 0.5f);
				const float Along = Side * (KerbOut.X - KerbThick * 0.5f);
				const float Between = 2.f * (KerbOut.Y - KerbThick);
				Bench.Box(Cast, FVector(0.f, Out, SlabTop + KerbHigh * 0.5f), FVector(2.f * KerbOut.X, KerbThick, KerbHigh), FQuat::Identity, true);
				Bench.Box(Cast, FVector(Along, 0.f, SlabTop + KerbHigh * 0.5f), FVector(KerbThick, Between, KerbHigh), FQuat::Identity, true);
				Bench.Box(EMapSurface::Galvanised, FVector(0.f, Out, SlabTop + KerbHigh + 1.f), FVector(2.f * (KerbOut.X + Lip), KerbThick + 2.f * Lip, 5.f));
				Bench.Box(EMapSurface::Galvanised, FVector(Along, 0.f, SlabTop + KerbHigh + 1.f), FVector(KerbThick + 2.f * Lip, Between - 2.f * Lip, 5.f));
			}

			// The mast at the back corner and the sock hanging in still air: drawn open by its hoop, falling from there.
			// Thick enough to be seen from where the players wait, 80 m off: from there a slighter one left the sock hanging on nothing.
			const FVector Mast(W * 0.5f - 34.f, D * 0.5f - 34.f, SlabTop);
			constexpr float Tall = 370.f;
			Bench.Tube(White, Mast, Mast + FVector(0.f, 0.f, Tall), 12.f);
			for (const float Band : { 90.f, 190.f, 290.f })
			{
				Bench.Tube(Black, Mast + FVector(0.f, 0.f, Band - 25.f), Mast + FVector(0.f, 0.f, Band + 25.f), 13.f);
			}
			Bench.Box(Black, Mast + FVector(0.f, 0.f, 5.f), FVector(26.f, 26.f, 10.f));
			const FVector2D Off = FVector2D(-0.6, -0.8);
			FVector From = Mast + FVector(Off * 28.0, Tall - 14.f);
			Bench.Tube(Black, Mast + FVector(0.f, 0.f, Tall - 6.f), From + FVector(0.f, 0.f, 16.f), 2.4f);
			constexpr float Falls[] = { 40.f, 58.f, 70.f, 77.f, 80.f };
			for (int32 Part = 0; Part < UE_ARRAY_COUNT(Falls); ++Part)
			{
				const float Fall = FMath::DegreesToRadians(Falls[Part]);
				const FVector To = From + FVector(Off * FMath::Cos(Fall), -FMath::Sin(Fall)) * 34.f;
				Bench.Tube(EMapSurface::CanvasRed, From, To, 46.f - Part * 5.5f);
				From = To - (To - From) * 0.12f;
			}

			// Inside: the long desk under the window with its set, a chair pushed back, shelves on the back wall, a board for the day's flights.
			const float FrontIn = -D * 0.5f + Thick;
			const float BackIn = D * 0.5f - Thick;
			const EMapSurface Plank = EMapSurface::Wood;
			Bench.Box(Plank, FVector(40.f, FrontIn + 34.f, 75.f), FVector(336.f, 64.f, 5.f), FQuat::Identity, true);
			for (const float Leg : { -120.f, 40.f, 200.f })
			{
				Bench.Box(Plank, FVector(Leg, FrontIn + 34.f, 36.f), FVector(5.f, 58.f, 73.f), FQuat::Identity, true);
			}
			Bench.Box(Black, FVector(136.f, FrontIn + 28.f, 93.f), FVector(58.f, 36.f, 31.f), Leaned(0.f, -8.f, 0.f), true);
			for (int32 Dial = 0; Dial < 3; ++Dial)
			{
				Bench.Tube(White, FVector(118.f + Dial * 16.f, FrontIn + 45.f, 98.f), FVector(118.f + Dial * 16.f, FrontIn + 48.4f, 98.f), Dial == 1 ? 11.f : 6.f);
			}
			Bench.Box(White, FVector(20.f, FrontIn + 36.f, 78.2f), FVector(42.f, 30.f, 1.6f), Leaned(0.f, 11.f, 0.f));
			Bench.Box(Plank, FVector(66.f, FrontIn + 112.f, 45.f), FVector(42.f, 42.f, 4.f), Leaned(0.f, 24.f, 0.f), true);
			for (int32 Leg = 0; Leg < 4; ++Leg)
			{
				const FVector Foot = Leaned(0.f, 24.f, 0.f).RotateVector(FVector(Leg % 2 ? 17.f : -17.f, Leg / 2 ? 17.f : -17.f, 0.f));
				Bench.Box(Plank, FVector(66.f, FrontIn + 112.f, 22.f) + Foot, FVector(4.f, 4.f, 43.f), Leaned(0.f, 24.f, 0.f));
			}
			Bench.Box(Plank, FVector(66.f, FrontIn + 112.f, 74.f) + Leaned(0.f, 24.f, 0.f).RotateVector(FVector(0.f, 19.f, 0.f)), FVector(40.f, 3.f, 34.f), Leaned(0.f, 24.f, -6.f));
			for (const float Z : { 40.f, 84.f, 128.f, 172.f })
			{
				Bench.Box(Plank, FVector(120.f, BackIn - 21.f, Z), FVector(180.f, 40.f, 3.f));
			}
			for (const float End : { 30.f, 210.f })
			{
				Bench.Box(Plank, FVector(End, BackIn - 21.f, 88.f), FVector(4.f, 42.f, 176.f));
			}
			Kit.Solid(Bench.Frame, FVector(120.f, BackIn - 21.f, 88.f), FVector(184.f, 42.f, 176.f));
			const FVector Stored[] = { { 62.f, 46.f, 34.f }, { 118.f, 38.f, 28.f }, { 176.f, 52.f, 30.f } };
			for (int32 Box = 0; Box < UE_ARRAY_COUNT(Stored); ++Box)
			{
				const FVector& One = Stored[Box];
				Bench.Box(Box == 1 ? Black : Plank, FVector(One.X, BackIn - 22.f, 41.5f + (Box % 2) * 44.f + One.Z * 0.5f), FVector(One.Y, 32.f, One.Z), Leaned(0.f, Random.FRandRange(-7.f, 7.f), 0.f));
			}
			Bench.Box(Black, FVector(-W * 0.5f + Thick + 2.f, 145.f, 146.f), FVector(3.f, 140.f, 92.f));
			for (const float Line : { 118.f, 137.f, 156.f, 175.f })
			{
				Bench.Box(White, FVector(-W * 0.5f + Thick + 3.8f, 145.f, Line), FVector(0.8f, 128.f, 1.2f));
			}
			BackOut = OutsideDoor(Kit, Bench.Frame, BackDoorX, D * 0.5f, 1.f, DoorSteps(Kit, Bench.Frame, BackDoorX, D * 0.5f, 1.f, DoorWide + 30.f, Cast));
			EndOut = OutsideDoor(Kit, Ends, EndDoorY, -W * 0.5f, -1.f, DoorSteps(Kit, Ends, EndDoorY, -W * 0.5f, -1.f, DoorWide + 30.f, Cast));
		});
		const FVector Back = Bench.Frame.World(FVector(BackDoorX, D * 0.5f + 80.f, 0.f));
		const FVector End = Bench.Frame.World(FVector(W * 0.5f + 80.f, EndDoorY, 0.f));
		Kit.KeepClear(TEXT("Watch hut's back door"), Back, FVector2D(100.0, 60.0), Yaw, Floor + 30.f, Floor + 200.f);
		Kit.KeepClear(TEXT("Watch hut's end door"), End, FVector2D(60.0, 100.0), Yaw, Floor + 30.f, Floor + 200.f);
		Kit.Loot(Bench.Frame.World(FVector(-40.f, 60.f, 2.f)), ELootTier::Good, Random, ELootTheme::Military);
		Kit.Loot(Bench.Frame.World(FVector(-210.f, -150.f, 2.f)), ELootTier::Medium, Random, ELootTheme::Military);
		Kit.Route(TEXT("Watch hut: through both doors"),
			{ BackOut, Bench.Frame.World(FVector(BackDoorX, D * 0.5f - 90.f, 2.f)), Bench.Frame.World(FVector(-20.f, 60.f, 2.f)), Bench.Frame.World(FVector(W * 0.5f - 90.f, EndDoorY - 20.f, 2.f)), EndOut });
		Kit.Reserve(Center, FVector2D(4.4, 4.1), Yaw, 0.6);
	}

	/** A spun concrete pipe along X with its socket at +X, its wall 11 cm; Sides round. */
	void BuildDrainPipe(FIronveilMeshBuilder& Mesh, int32 Sides)
	{
		struct FRing
		{
			float X;
			float Radius;
		};
		constexpr float End = 122.f;
		constexpr float In = 78.f;
		// Each pair of rings is one band of the outside: the barrel, the socket's shoulder, the socket.
		constexpr FRing Outside[] = { { -End, 89.f }, { End - 30.f, 89.f }, { End - 22.f, 98.f }, { End, 98.f } };
		auto Unit = [Sides](int32 Side) { const float Angle = UE_TWO_PI * Side / Sides; return FVector3f(0.f, FMath::Cos(Angle), FMath::Sin(Angle)); };
		auto Band = [&](const FRing& A, const FRing& B, float Facing, float Tone)
		{
			const FVector2f Slope = FVector2f(A.Radius - B.Radius, B.X - A.X).GetSafeNormal();
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				int32 Corners[4];
				for (int32 Corner = 0; Corner < 4; ++Corner)
				{
					const FRing& Ring = Corner == 0 || Corner == 3 ? A : B;
					const FVector3f Out = Unit(Side + (Corner >= 2 ? 1 : 0));
					// Darker inside, towards its middle.
					Corners[Corner] = Mesh.AddVertex(Out * Ring.Radius + FVector3f(Ring.X, 0.f, 0.f), (Out * Slope.Y + FVector3f(Slope.X, 0.f, 0.f)) * Facing, FLinearColor(Tone, Tone, Tone));
				}
				Mesh.AddQuad(0, Corners[0], Corners[1], Corners[2], Corners[3], (Unit(Side) + Unit(Side + 1)) * Facing + FVector3f(Slope.X * Facing, 0.f, 0.f));
			}
		};
		for (int32 Ring = 0; Ring + 1 < UE_ARRAY_COUNT(Outside); ++Ring)
		{
			Band(Outside[Ring], Outside[Ring + 1], 1.f, Ring == 1 ? 0.86f : 1.f);
		}
		Band({ -End, In }, { End, In }, -1.f, 0.62f);
		for (const float Way : { -1.f, 1.f })
		{
			const float Outer = Way < 0.f ? 89.f : 98.f;
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				const FVector3f Normal(Way, 0.f, 0.f);
				const FVector3f Middle(Way * End, 0.f, 0.f);
				const FVector3f A = Unit(Side);
				const FVector3f B = Unit(Side + 1);
				Mesh.AddQuad(0, Mesh.AddVertex(Middle + A * In, Normal), Mesh.AddVertex(Middle + A * Outer, Normal), Mesh.AddVertex(Middle + B * Outer, Normal), Mesh.AddVertex(Middle + B * In, Normal), Normal);
			}
		}
	}

	UStaticMesh* DrainPipe(const FIronveilMapKit& Kit, const FString& Root)
	{
		TArray<FIronveilMeshBuilder> Levels;
		for (const int32 Sides : { 24, 14, 8 })
		{
			FIronveilMeshBuilder Plain(1);
			BuildDrainPipe(Plain, Sides);
			Levels.Add(IronveilMapWallArt::Dressed(Plain, 1, [](const FIronveilMeshBuilder::FVertex& Vertex)
			{
				const bool bEnd = FMath::Abs(Vertex.Normal.X) > 0.9f;
				const float Angle = FMath::Atan2(Vertex.Position.Z, Vertex.Position.Y);
				IronveilMapWallArt::FPlace Place;
				Place.UV = bEnd ? FVector2f(Vertex.Position.Y, -Vertex.Position.Z) : FVector2f(Vertex.Position.X, -Angle * 89.f);
				Place.U = bEnd ? FVector3f::RightVector : FVector3f::ForwardVector;
				Place.V = bEnd ? FVector3f(0.f, 0.f, -1.f) : FVector3f(0.f, FMath::Sin(Angle), -FMath::Cos(Angle));
				Place.Below = 200.f;
				Place.Above = FMath::Max(0.f, Vertex.Position.Z + 98.f);
				return Place;
			}));
		}
		// Hollow for players and shots as well: its wall in twelve staves.
		FIronveilMeshCollisionShapes Shapes;
		constexpr int32 Staves = 12;
		for (int32 Stave = 0; Stave < Staves; ++Stave)
		{
			TArray<FVector3f>& Hull = Shapes.Hulls.AddDefaulted_GetRef();
			for (const int32 Edge : { Stave, Stave + 1 })
			{
				const float Angle = UE_TWO_PI * Edge / Staves;
				const FVector3f Out(0.f, FMath::Cos(Angle), FMath::Sin(Angle));
				for (const float Radius : { 78.f, 92.f })
				{
					Hull.Add(Out * Radius - FVector3f(122.f, 0.f, 0.f));
					Hull.Add(Out * Radius + FVector3f(122.f, 0.f, 0.f));
				}
			}
		}
		return IronveilMeshAssets::SaveStaticMesh(Root / TEXT("SM_SL_DrainPipe"), { &Levels[0], &Levels[1], &Levels[2] }, { 1.f, 0.2f, 0.06f }, { IronveilMapWallArt::Fitted(Kit.Art, EMapSurface::Precast) },
			EIronveilMeshCollision::Simple, Shapes, -1, /*bFullPrecisionUVs*/ false, /*ShadowLODs*/ 2);
	}

	/**
	 * Pipes for the strip's drain that were never laid: three side by side on timbers with a fourth on top, one that rolled
	 * off and one left where it was dropped. A crouched player goes through any of them. They lie along local X.
	 */
	void DrainPipes(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Center, float Yaw, FRandomStream& Random)
	{
		if (!Free(Kit, TEXT("drain pipes"), Center, Yaw, FVector2D(1.5, 3.1)) || !Kit.Allow(TEXT("Drain pipes")))
		{
			return;
		}
		UStaticMesh* const Pipe = DrainPipe(Kit, Root);
		if (!Pipe)
		{
			return;
		}
		constexpr float Radius = 89.f;
		constexpr float Socket = 98.f;
		constexpr float Apart = 2.f * Socket + 3.f;
		constexpr float Bearer = 13.f;
		float Lowest = 0.f;
		const float Floor = HighestUnder(Kit, Center, Yaw, FVector2D(1.3, 3.1), Lowest);
		const FVector2D World = FGeo::ToWorld2D(Center);
		const FBench Bench{ Kit, FMapFrame(FVector(World.X, World.Y, Floor), Yaw) };
		auto Lay = [&](const FVector& Middle, float Turn, bool bOtherWay)
		{
			// Each turned about its own length, so none shows its neighbour's stains.
			const FQuat Set = Leaned(0.f, Turn + (bOtherWay ? 180.f : 0.f), 0.f) * FQuat(FVector::ForwardVector, Random.FRandRange(0.f, UE_TWO_PI));
			Kit.Prop(Pipe, FTransform(Bench.Frame.Rotation(Set), Bench.Frame.World(Middle)), EMapCollision::Block, EMapCull::Prop);
		};
		const float Row = Bearer + Radius;
		for (int32 Index = -1; Index <= 1; ++Index)
		{
			Lay(FVector(Random.FRandRange(-9.f, 9.f), Index * Apart, Row), Random.FRandRange(-0.8f, 0.8f), Index == 0);
		}
		// In the hollow between two of them, on their barrels.
		Lay(FVector(6.f, Apart * 0.5f, Row + FMath::Sqrt(FMath::Square(2.f * Radius) - FMath::Square(Apart * 0.5f))), 0.6f, true);
		Merged(Kit, Root, TEXT("SL_PipeTimbers"), [&]()
		{
			const float Deep = Floor - Lowest + 12.f;
			for (const float X : { -74.f, 70.f })
			{
				Bench.Box(EMapSurface::Wood, FVector(X, 0.f, (Bearer - Deep) * 0.5f), FVector(16.f, Apart * 3.f + 26.f, Bearer + Deep), Leaned(0.f, Random.FRandRange(-1.5f, 1.5f), 0.f));
				for (const float Side : { -1.f, 1.f })
				{
					Bench.Box(EMapSurface::Wood, FVector(X, Side * (Apart + 62.f), Bearer + 8.f), FVector(15.f, 30.f, 15.f), Leaned(0.f, 0.f, Side * 24.f));
				}
			}
		});
		auto Loose = [&](const FVector2D& Off, float Turn)
		{
			const FVector2D Spot = At(Center, Yaw, Off.X, Off.Y);
			if (Free(Kit, TEXT("loose pipe"), Spot, Yaw + Turn, FVector2D(1.3, 1.0)))
			{
				const FVector Place = Ground(Kit, Spot, Radius - 7.f);
				Lay(Bench.Frame.Local(Place), Turn, false);
				Kit.Reserve(Spot, FVector2D(1.4, 1.1), Yaw + Turn, 0.4);
				Kit.DarkFoot(Spot, 1.6);
			}
		};
		Kit.Reserve(Center, FVector2D(1.6, 3.3), Yaw, 0.4);
		Kit.DarkFoot(Center, 3.4);
		Loose(FVector2D(0.7, 5.3), 19.f);
		Loose(FVector2D(-6.4, -3.6), 71.f);
	}

	/**
	 * The strip's gun post on the rise over it: eight sides of brick breast high round a cast floor, two of them open and one
	 * half fallen, the lockers for its shells against the wall and, where the gun turned, a ring of bolts and a sawn-off stump.
	 */
	void GunPost(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Center, float Yaw, FRandomStream& Random)
	{
		constexpr float Inner = 300.f;
		constexpr float Thick = 34.f;
		constexpr float High = 106.f;
		constexpr int32 Sides = 8;
		constexpr int32 Openings[] = { 0, 5 };
		constexpr int32 Fallen = 3;
		if (!Free(Kit, TEXT("gun post"), Center, Yaw, FVector2D(3.6, 3.6)) || !Kit.Allow(TEXT("Gun post")))
		{
			return;
		}
		float Lowest = 0.f;
		const float Floor = HighestUnder(Kit, Center, Yaw, FVector2D(2.7, 2.7), Lowest) + 7.f;
		const FVector2D World = FGeo::ToWorld2D(Center);
		const FBench Bench{ Kit, FMapFrame(FVector(World.X, World.Y, Floor), Yaw) };
		const float Down = Floor - Lowest + 45.f;
		const EMapSurface Brick = EMapSurface::BrickOld;
		const EMapSurface Cast = EMapSurface::Concrete;
		const EMapSurface Steel = EMapSurface::RustDark;
		Kit.Footprint(Center, FVector2D(3.4, 3.4), Yaw, FLinearColor(0.5f, 0.36f, 0.3f));
		TArray<FVector> Ways;
		Merged(Kit, Root, TEXT("SL_GunPost"), [&]()
		{
			Bench.Tube(Cast, FVector(0.f, 0.f, -Down), FVector::ZeroVector, 2.f * (Inner + Thick) + 14.f, true);
			// The ground's height at a point of a side's frame.
			auto Below = [&](const FMapFrame& Side, float X, float Y) { return Side.Local(Ground(Kit, FGeo::FromWorld2D(FVector2D(Side.World(FVector(X, Y, 0.f)))))).Z; };
			const float Half = (Inner + Thick * 0.5f) * FMath::Tan(UE_PI / Sides);
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				const float Turn = 360.f * Side / Sides;
				// Local Y of a side points out from the middle, local X along it.
				const FMapFrame Wall = Bench.Frame.Child(FVector::ZeroVector, Turn);
				const float Y = Inner + Thick * 0.5f;
				auto Run = [&](float From, float To, float Bottom, float Top)
				{
					Kit.Box(Wall, Brick, FVector((From + To) * 0.5f, Y, (Bottom + Top) * 0.5f), FVector(To - From, Thick, Top - Bottom), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				};
				auto Coping = [&](float From, float To)
				{
					Kit.Box(Wall, Cast, FVector((From + To) * 0.5f, Y, High + 4.f), FVector(To - From, Thick + 9.f, 9.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				};
				const float Reach = Half + 6.f;
				if (Side == Openings[0] || Side == Openings[1])
				{
					// A gap a player goes through with a stub at either hand.
					const float Gap = 74.f;
					Run(-Reach, -Gap, 0.f, High);
					Run(Gap, Reach, 0.f, High);
					Coping(-Reach, -Gap + 3.f);
					Coping(Gap - 3.f, Reach);
					const FVector Out(0.f, Inner + 170.f, 0.f);
					Ways.Add(Wall.World(Out));
					const float Drop = static_cast<float>(-Below(Wall, Out.X, Out.Y));
					if (Drop > 22.f)
					{
						Kit.Box(Wall, Cast, FVector(0.f, Inner + Thick + 32.f, -Drop * 0.5f - 20.f), FVector(138.f, 60.f, 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
					}
					continue;
				}
				if (Side == Fallen)
				{
					Run(-Reach, Reach, 0.f, 38.f);
					Run(-Reach, 22.f, 38.f, 61.f);
					Run(-Reach, -26.f, 61.f, 84.f);
					Run(-Reach, -58.f, 84.f, High);
					Coping(-Reach, -66.f);
					continue;
				}
				Run(-Reach, Reach, 0.f, High);
				Coping(-Reach, Reach);
			}
			// The bricks of the fallen side in the grass before it, and its coping stone.
			const FMapFrame Heap = Bench.Frame.Child(FVector::ZeroVector, 360.f * Fallen / Sides);
			for (int32 Lump = 0; Lump < 7; ++Lump)
			{
				const float X = Random.FRandRange(-20.f, 120.f);
				const float Y = Inner + Thick + 24.f + FMath::Square(Random.FRand()) * 90.f;
				Kit.Box(Heap, Brick, FVector(X, Y, Below(Heap, X, Y) + 4.f), FVector(Random.FRandRange(22.f, 48.f), 23.f, Random.FRandRange(15.f, 22.f)),
					Leaned(Random.FRandRange(-16.f, 16.f), Random.FRandRange(0.f, 180.f), Random.FRandRange(-16.f, 16.f)), EMapCollision::None, EMapCull::Prop);
			}
			Kit.Box(Heap, Cast, FVector(66.f, Inner + 78.f, Below(Heap, 66.f, Inner + 78.f) + 12.f), FVector(112.f, 43.f, 9.f), Leaned(-9.f, 24.f, 14.f), EMapCollision::None, EMapCull::Prop);

			// Two lockers against the wall, open to the middle: one door left, hanging.
			for (const int32 Side : { 2, 6 })
			{
				const FMapFrame Locker = Bench.Frame.Child(FVector::ZeroVector, 360.f * Side / Sides);
				constexpr float Wide = 132.f;
				constexpr float Deep = 46.f;
				constexpr float Tall = 78.f;
				const float Y = Inner - Deep * 0.5f;
				for (const float X : { -Wide * 0.5f + 5.f, 0.f, Wide * 0.5f - 5.f })
				{
					Kit.Box(Locker, Cast, FVector(X, Y, Tall * 0.5f), FVector(10.f, Deep, Tall), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
				}
				Kit.Box(Locker, Cast, FVector(0.f, Y - 3.f, Tall + 5.f), FVector(Wide + 12.f, Deep + 6.f, 10.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
				Kit.Solid(Locker, FVector(0.f, Y, Tall * 0.5f + 5.f), FVector(Wide, Deep, Tall + 10.f));
				if (Side == 2)
				{
					Kit.Box(Locker, Steel, FVector(-30.f, Inner - Deep - 14.f, Tall * 0.5f - 4.f), FVector(54.f, 2.f, Tall - 12.f), Leaned(0.f, -58.f, 5.f), EMapCollision::None, EMapCull::Prop);
				}
			}
			// The mounting.
			Bench.Tube(Cast, FVector(0.f, 0.f, 0.f), FVector(0.f, 0.f, 16.f), 176.f, true);
			Bench.Tube(Steel, FVector(0.f, 0.f, 16.f), FVector(0.f, 0.f, 20.f), 96.f);
			Bench.Tube(Steel, FVector(0.f, 0.f, 20.f), FVector(0.f, 0.f, 66.f), 34.f, true);
			Bench.Tube(Steel, FVector(0.f, 0.f, 52.f), FVector(0.f, 0.f, 58.f), 46.f);
			constexpr int32 Bolts = 8;
			for (int32 Bolt = 0; Bolt < Bolts; ++Bolt)
			{
				const float Angle = UE_TWO_PI * Bolt / Bolts;
				const FVector Ring(FMath::Cos(Angle) * 40.f, FMath::Sin(Angle) * 40.f, 20.f);
				Bench.Tube(Steel, Ring, Ring + FVector(0.f, 0.f, 6.f), 5.f);
			}
		});
		for (FVector& Way : Ways)
		{
			Way.Z = Kit.Geography.HeightAt(FGeo::FromWorld2D(FVector2D(Way)));
		}
		Kit.Loot(Bench.Frame.World(FVector(-120.f, -120.f, 2.f)), ELootTier::Good, Random, ELootTheme::Military);
		if (Ways.Num() == 2)
		{
			Kit.Route(TEXT("Gun post: in by one gap and out by the other"), { Ways[0], Bench.Frame.World(FVector(150.f, 60.f, 2.f)), Bench.Frame.World(FVector(60.f, -150.f, 2.f)), Ways[1] });
		}
		Kit.Reserve(Center, FVector2D(4.3, 4.3), Yaw, 0.4);
	}

	/** Trunks felled in the copse behind and rolled together for the timber lorry that did not come: nine on two bearers, chest high, one on the ground beside them. Along local X. */
	void LogDeck(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, FRandomStream& Random)
	{
		// EMapMesh::Log is 4.2 m long and 38 cm through; these are heavier timber.
		constexpr float Radius = 19.f;
		constexpr float Thick = 1.5f;
		constexpr float Long = 1.24f;
		if (!Free(Kit, TEXT("log deck"), Center, Yaw, FVector2D(2.7, 1.3)) || !Kit.Allow(TEXT("Log deck")))
		{
			return;
		}
		float Lowest = 0.f;
		const float Floor = HighestUnder(Kit, Center, Yaw, FVector2D(2.3, 1.0), Lowest);
		const FVector2D World = FGeo::ToWorld2D(Center);
		const FMapFrame Frame(FVector(World.X, World.Y, Floor), Yaw);
		auto Log = [&](const FVector& Place, const FQuat& Set, float Stretch, float Girth)
		{
			const FQuat Roll(FVector::ForwardVector, Random.FRandRange(0.f, UE_TWO_PI));
			Kit.Mesh(EMapMesh::Log, FTransform(Frame.Rotation(Set * Roll), Frame.World(Place), FVector(Stretch, Girth, Girth)), EMapCollision::Block, EMapCull::Prop);
		};
		for (const float X : { -150.f, 145.f })
		{
			Log(FVector(X, 0.f, 6.f), Leaned(0.f, 90.f, 0.f), 0.62f, 0.72f);
		}
		constexpr float Pitch = 2.f * Radius * Thick + 1.f;
		// Settled into the hollows of the row below, which taper.
		constexpr float Rise = 0.8f * Pitch;
		for (int32 Row = 0; Row < 3; ++Row)
		{
			for (int32 Index = 0; Index < 4 - Row; ++Index)
			{
				const float Y = (Index - (3 - Row) * 0.5f) * Pitch;
				// None as long as its neighbour, one butt this way and the next that way.
				Log(FVector(Random.FRandRange(-22.f, 22.f), Y, 17.f + Radius * Thick + Row * Rise), Leaned(0.f, (Index + Row) % 2 ? 180.f : 0.f, 0.f), Long * Random.FRandRange(0.92f, 1.06f),
					Thick * Random.FRandRange(0.93f, 1.f));
			}
		}
		const FVector2D Beside = At(Center, Yaw, 0.6, 2.4);
		Log(Frame.Local(Ground(Kit, Beside, Radius * Thick - 5.f)), Leaned(0.f, 13.f, 0.f), Long * 0.8f, Thick * 0.9f);
		Kit.Reserve(Center, FVector2D(2.9, 2.9), Yaw, 0.4);
		Kit.DarkFoot(Center, 2.4);
	}
}

void IronveilMapStripLand::Apron(FIronveilMapKit& Kit, const FString& Root, const IronveilMapBunker::FSite& Site)
{
	using namespace IronveilMapStripLandDetail;
	FRandomStream Random(2061);
	// On the far side from the waiting players, between the wing's tip and the paving's rim, its foot towards the hill.
	const FMapFrame Steps = OnApron(Kit, Site, FVector2D(29.0, -21.4), -6.f);
	Merged(Kit, Root, TEXT("SL_ServicingSteps"), [&]() { ServicingSteps(Kit, Steps); });
	// So far out that it hides nothing of the watch hut behind it from those who wait: before its front the green cases, in their own
	// shade, looked like the grass seen through under a wall on posts (2026-12-28).
	const FMapFrame Cargo = OnApron(Kit, Site, FVector2D(58.0, -19.4), 18.f);
	Merged(Kit, Root, TEXT("SL_CargoStand"), [&]() { CargoStand(Kit, Cargo, Random); });
	// Nose to the gate, its bar lying out towards the strip; behind the place the match's first picture is taken from
	// (IronveilGateView), which it filled from 57 m, and clear of the bunker's small stone there.
	const FMapFrame TugAt = OnApron(Kit, Site, FVector2D(68.5, 15.3), 174.f);
	Merged(Kit, Root, TEXT("SL_Tug"), [&]() { Tug(Kit, TugAt); });
}

void IronveilMapStripLand::Fields(FIronveilMapKit& Kit, const FString& Root)
{
	using namespace IronveilMapStripLandDetail;
	// Its own stream, so nothing placed after it changes its picks.
	FRandomStream Random(2062);
	// Beside the hard standing where the players wait, on the margin of the stubble; its fallen corner towards them.
	FuelStand(Kit, Root, FVector2D(647.5, 549.5), 90.f, Random);
	// Along the bank between the pasture and the stubble.
	RoadBlocks(Kit, Root, FVector2D(633.0, 566.0), FVector2D(619.5, 534.5), Random);
	WatchHut(Kit, Root, FVector2D(752.0, 538.5), Facing(FVector2D(-1.0, 0.0)), Random);
	DrainPipes(Kit, Root, FVector2D(787.0, 557.0), 64.f, Random);
	GunPost(Kit, Root, FVector2D(851.5, 563.0), 20.f, Random);
	// Left by the boundary to be hauled out.
	LogDeck(Kit, FVector2D(810.5, 527.5), 78.f, Random);
}
