#include "IronveilMapStory.h"
#include "IronveilMapShowcase.h"

#include "IronveilEditorAssets.h"
#include "IronveilMapGeography.h"
#include "IronveilMapKit.h"
#include "IronveilMapLayout.h"
#include "IronveilMapProps.h"
#include "World/IronveilMapInfo.h"

namespace
{
	using FGeo = FIronveilMapGeography;
	using namespace IronveilMapBuild;

	const FLinearColor WreckMark(0.36f, 0.34f, 0.32f);
	const FLinearColor RubbleMark(0.55f, 0.52f, 0.48f);
	const FLinearColor ArmyMark(0.42f, 0.45f, 0.32f);
	const FLinearColor LandmarkMark(0.82f, 0.78f, 0.7f);
	const FLinearColor RockMark(0.5f, 0.5f, 0.48f);

	// Where the story's set pieces stand (map metres, x east and y north); each is moved to the nearest free ground.
	const FVector2D StrandedShipSpot(975.0, 300.0);
	const FVector2D CrashSiteSpot(820.0, 1010.0);
	/** On the west island's northern point, over the river's mouth and the sea. */
	const FVector2D LighthouseSpot = IronveilMapLayout::LighthouseCenter;
	/** On the low ground between the river and Signal Hill: tents for the families the storm left homeless. */
	const FVector2D ReliefCampSpot(485.0, 820.0);

	/** Map metres along a yaw (a frame's local X), as the map kit lays footprints. */
	FVector2D AlongYaw(float Yaw)
	{
		const double Radians = FMath::DegreesToRadians(Yaw);
		return FVector2D(FMath::Sin(Radians), FMath::Cos(Radians));
	}

	float YawAlong(const FVector2D& Direction)
	{
		return FMath::RadiansToDegrees(FMath::Atan2(Direction.X, Direction.Y));
	}

	/** Dry, gentle ground with nothing on it under a footprint (metres), off the roads by RoadClearance. */
	bool IsOpenGround(const FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, double HalfX, double HalfY, double RoadClearance, float MaxSlope = 0.3f)
	{
		const FVector2D AxisX = AlongYaw(Yaw);
		const FVector2D AxisY(AxisX.Y, -AxisX.X);
		// The whole footprint every 1.5 m, not only its corners: a long piece must not lie across a narrow track.
		const int32 StepsX = FMath::Max(1, FMath::CeilToInt(HalfX * 2.0 / 1.5));
		const int32 StepsY = FMath::Max(1, FMath::CeilToInt(HalfY * 2.0 / 1.5));
		for (int32 IX = 0; IX <= StepsX; ++IX)
		{
			for (int32 IY = 0; IY <= StepsY; ++IY)
			{
				const FVector2D P = Center + AxisX * HalfX * (-1.0 + 2.0 * IX / StepsX) + AxisY * HalfY * (-1.0 + 2.0 * IY / StepsY);
				if (Kit.Geography.IsWater(P, 60.f) || Kit.Geography.RoadDistance(P) < RoadClearance || !Kit.IsFree(P, 1.0) || Kit.Geography.SlopeAt(P) > MaxSlope)
				{
					return false;
				}
			}
		}
		return true;
	}

	/** The free spot nearest to Wanted, searched outward in rings up to Reach metres. */
	bool FindNear(const FIronveilMapKit& Kit, const TCHAR* What, const FVector2D& Wanted, float Yaw, double HalfX, double HalfY, double RoadClearance, double Reach, FVector2D& Out,
		float MaxSlope = 0.3f)
	{
		constexpr double RingStep = 6.0;
		for (double Ring = 0.0; Ring <= Reach; Ring += RingStep)
		{
			const int32 Steps = Ring <= 0.0 ? 1 : FMath::Max(6, FMath::RoundToInt(UE_TWO_PI * Ring / RingStep));
			for (int32 Step = 0; Step < Steps; ++Step)
			{
				const double Angle = UE_TWO_PI * Step / Steps;
				const FVector2D P = Wanted + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Ring;
				if (IsOpenGround(Kit, P, Yaw, HalfX, HalfY, RoadClearance, MaxSlope))
				{
					Out = P;
					return true;
				}
			}
		}
		UE_LOG(LogIronveilContent, Warning, TEXT("Story: no free ground for the %s near (%.0f, %.0f)."), What, Wanted.X, Wanted.Y);
		return false;
	}

	/** The closest point of any road to P, the road's direction there and its width; false beyond 80 m. */
	bool NearestRoad(const FIronveilMapGeography& Geography, const FVector2D& P, FVector2D& OutPoint, FVector2D& OutAlong, double& OutWidth)
	{
		double Best = TNumericLimits<double>::Max();
		for (const FIronveilMapGeography::FRoad& Road : Geography.GetRoads())
		{
			for (int32 Index = 0; Index + 1 < Road.Points.Num(); ++Index)
			{
				const FVector2D& A = Road.Points[Index];
				const FVector2D& B = Road.Points[Index + 1];
				const FVector2D Closest = FMath::ClosestPointOnSegment2D(P, A, B);
				const double Distance = FVector2D::DistSquared(P, Closest);
				if (Distance < Best)
				{
					Best = Distance;
					OutPoint = Closest;
					OutAlong = (B - A).GetSafeNormal();
					OutWidth = Road.Width;
				}
			}
		}
		return Best < FMath::Square(80.0);
	}

	/** A heap of broken masonry in Look: lumps and a slab broken from a floor leaning in it, waist to chest high. */
	void Rubble(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& Local, float Size, EMapSurface Look, FRandomStream& Random)
	{
		UMaterialInterface* Material = Kit.Art.Surface(Look);
		for (int32 Piece = 0; Piece < 5; ++Piece)
		{
			const FVector Offset(Random.FRandRange(-0.5f, 0.5f) * Size, Random.FRandRange(-0.5f, 0.5f) * Size, -25.f);
			const float Scale = Random.FRandRange(0.35f, 0.6f) * Size / 300.f;
			const FQuat Turn = Frame.Rotation(FQuat(FRotator(Random.FRandRange(-20.f, 20.f), Random.FRandRange(0.f, 360.f), 0.f)));
			Kit.Mesh(EMapMesh::Rock, FTransform(Turn, Frame.World(Local + Offset), FVector(Scale, Scale, Scale * 0.6f)), EMapCollision::Block, EMapCull::Prop, Material);
		}
		Kit.Box(Frame, EMapSurface::Concrete, Local + FVector(Random.FRandRange(-0.3f, 0.3f) * Size, 0.f, Size * 0.18f), FVector(Size * 0.9f, Size * 0.6f, 18.f),
			FQuat(FRotator(Random.FRandRange(12.f, 28.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-10.f, 10.f))), EMapCollision::Block, EMapCull::Prop);
	}

	/** The ground (world) under a point of a frame, raised by Lift: for pieces set down on a slope one by one. */
	FVector OnGround(const FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& Local, float Lift = 0.f)
	{
		return Kit.Geography.GroundAt(FGeo::FromWorld2D(FVector2D(Frame.World(Local))), Lift);
	}

	// ---------------------------------------------------------------------------------------------------------------
	// The set pieces.

	/** A coaster the surge carried 250 m inland: heeled over in the field, a plank up to its deck and loot on top. */
	void StrandedShip(FIronveilMapKit& Kit, const FVector2D* At = nullptr)
	{
		constexpr float Yaw = 28.f;
		constexpr float Roll = -12.f;
		constexpr float Scale = 0.62f;
		// The hull mesh is 120 m long, 20 m in the beam and 16 m deep at scale 1.
		constexpr float Length = 12000.f * Scale;
		constexpr float Beam = 2000.f * Scale;
		constexpr float Deck = 1600.f * Scale;
		// Where it stands on the map, or At (the showcase).
		FVector2D P = At ? *At : FVector2D::ZeroVector;
		if (!At && !FindNear(Kit, TEXT("stranded ship"), StrandedShipSpot, Yaw, Length / 200.0 + 4.0, Beam / 200.0 + 4.0, 8.0, 80.0, P))
		{
			return;
		}
		FRandomStream Random(7101);
		const FVector2D World = FGeo::ToWorld2D(P);
		const FVector Base(World.X, World.Y, Kit.Geography.HeightAt(P) - 180.f);
		const FQuat Heel(FRotator(0.f, Yaw, Roll));
		Kit.Mesh(EMapMesh::Hull, FTransform(Heel, Base, FVector(Scale)), EMapCollision::Block, EMapCull::Never);
		const FMapFrame Ship(FTransform(Heel, Base));
		// A deck over the hold, the white bridge house and funnel at the stern, a mast forward.
		Kit.Box(Ship, EMapSurface::RustDark, FVector(-Length * 0.06f, 0.f, Deck - 20.f), FVector(Length * 0.74f, Beam * 0.9f, 30.f));
		Kit.Box(Ship, EMapSurface::PaintWhite, FVector(-Length * 0.38f, 0.f, Deck + 400.f), FVector(900.f, Beam * 0.8f, 800.f));
		Kit.Box(Ship, EMapSurface::PaintWhite, FVector(-Length * 0.39f, 0.f, Deck + 950.f), FVector(700.f, Beam * 0.95f, 300.f));
		Kit.Box(Ship, EMapSurface::Window, FVector(-Length * 0.39f + 355.f, 0.f, Deck + 980.f), FVector(10.f, Beam * 0.85f, 110.f), FQuat::Identity, EMapCollision::None, EMapCull::Building);
		Kit.Cylinder(EMapSurface::ContainerRed, Ship.World(FVector(-Length * 0.44f, 0.f, Deck + 1350.f)), 300.f, 500.f, Ship.Rotation());
		Kit.Box(Ship, EMapSurface::RustDark, FVector(Length * 0.28f, 0.f, Deck + 600.f), FVector(50.f, 50.f, 1200.f));
		Kit.Box(Ship, EMapSurface::RustDark, FVector(Length * 0.28f, 0.f, Deck + 1000.f), FVector(50.f, 800.f, 35.f));
		Kit.Reserve(P, FVector2D(Length / 200.0, Beam / 200.0 + 1.0), Yaw, 2.0);
		Kit.Marks.AddRect(P, FVector2D(Length / 200.0, Beam / 200.0), 90.f - Yaw, FLinearColor(0.42f, 0.3f, 0.24f));
		// The plank on the low side, from the field up to the deck rail at about 30 degrees.
		const FVector EdgeA = Ship.World(FVector(0.f, -Beam * 0.5f, Deck));
		const FVector EdgeB = Ship.World(FVector(0.f, Beam * 0.5f, Deck));
		const FVector Top = EdgeA.Z < EdgeB.Z ? EdgeA : EdgeB;
		const FVector2D Outward = (FVector2D(Top) - FVector2D(EdgeA.Z < EdgeB.Z ? EdgeB : EdgeA)).GetSafeNormal();
		const float GroundBelow = Kit.Geography.HeightAt(FGeo::FromWorld2D(FVector2D(Top) + Outward * 1200.f));
		const float Rise = FMath::Max(Top.Z - GroundBelow, 100.f);
		const FVector Bottom(FVector2D(Top) + Outward * (Rise / FMath::Tan(FMath::DegreesToRadians(30.f))), GroundBelow);
		const FVector Run = Top - Bottom;
		const FQuat Plank = FRotationMatrix::MakeFromXZ(Run.GetSafeNormal(), FVector::UpVector).ToQuat();
		Kit.Box(EMapSurface::WoodDark, (Top + Bottom) * 0.5f, FVector(Run.Size() + 60.f, 160.f, 20.f), Plank, EMapCollision::Block, EMapCull::Prop);
		const FVector2D PlankFoot = FGeo::FromWorld2D(FVector2D(Bottom));
		const FVector2D PlankTop = FGeo::FromWorld2D(FVector2D(Top));
		// Up the plank from the field and on to the deck.
		Kit.Route(TEXT("Stranded ship: up the plank to the deck"), { Kit.Geography.GroundAt(PlankFoot - (PlankTop - PlankFoot).GetSafeNormal() * 2.0), Bottom,
			Top + FVector(0.f, 0.f, 10.f), Ship.World(FVector(0.f, 0.f, Deck)) });
		Kit.Reserve((PlankFoot + PlankTop) * 0.5, FVector2D(FVector2D::Distance(PlankFoot, PlankTop) * 0.5 + 1.0, 1.5), YawAlong(PlankTop - PlankFoot), 0.5);
		// Its cargo spilled over the field: containers on their sides and ends, and loot worth the climb on deck.
		const EMapSurface Colors[] = { EMapSurface::ContainerBlue, EMapSurface::ContainerOrange, EMapSurface::ContainerGrey, EMapSurface::ContainerRed };
		for (int32 Index = 0; Index < 7; ++Index)
		{
			const FVector2D Spot = P + AlongYaw(Yaw + 90.f) * Random.FRandRange(14.0, 40.0) * (Index % 2 ? 1.0 : -1.0) + AlongYaw(Yaw) * Random.FRandRange(-35.0, 35.0);
			if (!IsOpenGround(Kit, Spot, 0.f, 3.5, 3.5, 3.0))
			{
				continue;
			}
			const FQuat Tumble(FRotator(Random.FRandRange(-6.f, 6.f), Random.FRandRange(0.f, 360.f), Random.FRand() < 0.5f ? 90.f : Random.FRandRange(-4.f, 4.f)));
			Kit.Box(Colors[Index % 4], Kit.Geography.GroundAt(Spot, 110.f), FVector(606.f, 244.f, 259.f), Tumble, EMapCollision::Block, EMapCull::Prop);
			Kit.Reserve(Spot, FVector2D(3.4, 3.4), 0.f, 0.5);
			Kit.Marks.AddRect(Spot, FVector2D(3.0, 1.3), 0.f, FLinearColor(0.5f, 0.42f, 0.36f));
		}
		for (const float Along : { -0.2f, 0.05f, 0.22f })
		{
			Kit.Loot(Ship.World(FVector(Length * Along, Random.FRandRange(-200.f, 200.f), Deck)), ELootTier::Best, Random);
		}
	}

	/** A relief helicopter down on its side, its tail broken off, its rotor scattered and its crates thrown about. */
	void CrashSite(FIronveilMapKit& Kit, const FVector2D* At = nullptr)
	{
		constexpr float Yaw = 62.f;
		// Where it stands on the map, or At (the showcase).
		FVector2D P = At ? *At : FVector2D::ZeroVector;
		if (!At && !FindNear(Kit, TEXT("crash site"), CrashSiteSpot, Yaw, 12.0, 7.0, 8.0, 60.0, P))
		{
			return;
		}
		FRandomStream Random(7201);
		const FMapFrame Frame(Kit.Geography.GroundAt(P, -10.f), Yaw);
		const FQuat OnSide(FRotator(4.f, 0.f, 24.f));
		Kit.Box(Frame, EMapSurface::PaintWhite, FVector(0.f, 0.f, 150.f), FVector(1100.f, 300.f, 290.f), OnSide);
		Kit.Box(Frame, EMapSurface::CanvasRed, FVector(0.f, 0.f, 150.f), FVector(1110.f, 310.f, 40.f), OnSide, EMapCollision::None, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::Window, FVector(620.f, 0.f, 140.f), FVector(200.f, 250.f, 190.f), OnSide, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::PaintBlack, FVector(80.f, -60.f, 330.f), FVector(220.f, 120.f, 90.f), OnSide, EMapCollision::Block, EMapCull::Prop);
		// The tail boom lies broken off behind, its fin up.
		const FMapFrame Tail = Frame.Child(FVector(-1350.f, 280.f, 0.f), 24.f);
		Kit.Box(Tail, EMapSurface::PaintWhite, FVector(0.f, 0.f, 55.f), FVector(800.f, 80.f, 100.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Tail, EMapSurface::CanvasRed, FVector(-380.f, 0.f, 190.f), FVector(160.f, 18.f, 240.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		// Rotor blades: one bent over the cabin, the rest thrown into the grass.
		Kit.Box(Frame, EMapSurface::PaintBlack, FVector(-100.f, 150.f, 360.f), FVector(760.f, 40.f, 8.f), FQuat(FRotator(-14.f, 30.f, 0.f)), EMapCollision::None, EMapCull::Prop);
		for (int32 Blade = 0; Blade < 3; ++Blade)
		{
			const float Angle = Random.FRandRange(0.f, 360.f);
			const FVector Spot(FMath::Cos(FMath::DegreesToRadians(Angle)) * 1100.f, FMath::Sin(FMath::DegreesToRadians(Angle)) * 900.f, 10.f);
			Kit.Box(Frame, EMapSurface::PaintBlack, Spot, FVector(700.f, 40.f, 8.f), FQuat(FRotator(Random.FRandRange(-4.f, 4.f), Angle + 90.f, 0.f)), EMapCollision::None, EMapCull::Small);
		}
		// The relief cargo: crates under blue tarps, some burst open, with the good loot among them.
		for (int32 Crate = 0; Crate < 9; ++Crate)
		{
			const FVector Spot(Random.FRandRange(-1400.f, 1400.f), Random.FRandRange(-900.f, 900.f) + (Crate % 2 ? 700.f : -700.f), 0.f);
			const float Size = Random.FRandRange(90.f, 130.f);
			const FVector Ground = OnGround(Kit, Frame, Spot, -8.f);
			Kit.Box(Crate % 3 == 0 ? EMapSurface::TinGreen : EMapSurface::Wood, Ground + FVector(0.f, 0.f, Size * 0.5f), FVector(Size),
				Frame.Rotation(FQuat(FRotator(0.f, Random.FRandRange(0.f, 90.f), Random.FRandRange(-8.f, 8.f)))), EMapCollision::Block, EMapCull::Prop);
			if (Crate % 3 == 1)
			{
				Kit.Box(EMapSurface::CanvasBlue, Ground + FVector(0.f, 0.f, Size + 2.f), FVector(Size + 30.f, Size + 30.f, 4.f), Frame.Rotation(), EMapCollision::None, EMapCull::Prop);
			}
		}
		for (int32 Spot = 0; Spot < 3; ++Spot)
		{
			Kit.Loot(OnGround(Kit, Frame, FVector(Random.FRandRange(-900.f, 900.f), Spot % 2 ? 450.f : -450.f, 0.f)), ELootTier::Good, Random);
		}
		Kit.Reserve(P, FVector2D(15.0, 10.0), Yaw, 1.0);
		Kit.Marks.AddRect(P, FVector2D(6.0, 1.6), 90.f - Yaw, WreckMark);
	}

	/** A red and white lighthouse on the coast with its keeper's house: the landmark the whole south can see. */
	void Lighthouse(FIronveilMapKit& Kit, const FVector2D* At = nullptr)
	{
		// Where it stands on the map, or At (the showcase).
		FVector2D P = At ? *At : FVector2D::ZeroVector;
		if (!At && !FindNear(Kit, TEXT("lighthouse"), LighthouseSpot, 0.f, 6.0, 6.0, 4.0, 60.0, P))
		{
			return;
		}
		const FVector Ground = Kit.Geography.GroundAt(P);
		Kit.Cylinder(EMapSurface::Concrete, Ground + FVector(0.f, 0.f, 20.f), 950.f, 140.f, FQuat::Identity, EMapCollision::Block, EMapCull::Never);
		constexpr int32 Bands = 8;
		constexpr float BandHeight = 400.f;
		for (int32 Band = 0; Band < Bands; ++Band)
		{
			const float Diameter = FMath::Lerp(640.f, 430.f, Band / static_cast<float>(Bands - 1));
			Kit.Cylinder(Band % 2 ? EMapSurface::PaintWhite : EMapSurface::CanvasRed, Ground + FVector(0.f, 0.f, 90.f + BandHeight * (Band + 0.5f)), Diameter, BandHeight + 2.f,
				FQuat::Identity, EMapCollision::Block, EMapCull::Never);
		}
		const float Top = 90.f + BandHeight * Bands;
		Kit.Cylinder(EMapSurface::PaintBlack, Ground + FVector(0.f, 0.f, Top + 20.f), 640.f, 40.f, FQuat::Identity, EMapCollision::Block, EMapCull::Never);
		Kit.Cylinder(EMapSurface::Window, Ground + FVector(0.f, 0.f, Top + 190.f), 330.f, 300.f, FQuat::Identity, EMapCollision::Block, EMapCull::Never);
		Kit.Cylinder(EMapSurface::CanvasRed, Ground + FVector(0.f, 0.f, Top + 390.f), 380.f, 100.f, FQuat::Identity, EMapCollision::Block, EMapCull::Never);
		Kit.Cylinder(EMapSurface::PaintBlack, Ground + FVector(0.f, 0.f, Top + 520.f), 40.f, 160.f, FQuat::Identity, EMapCollision::None, EMapCull::Never);
		Kit.Footprint(P, FVector2D(4.8, 4.8), 0.f, LandmarkMark);

		FVector2D House;
		if (FindNear(Kit, TEXT("keeper's house"), P + FVector2D(-14.0, 6.0), 0.f, 5.0, 4.0, 2.0, 30.0, House))
		{
			FBuildingSpec Spec;
			Spec.Center = House;
			Spec.Width = 900.f;
			Spec.Depth = 700.f;
			Spec.Wall = EMapSurface::PlasterWhite;
			Spec.Trim = EMapSurface::PlasterCream;
			Spec.Roof = EMapSurface::TinRed;
			Spec.RoofKind = FBuildingSpec::ERoof::Gable;
			Spec.Loot = ELootTier::Good;
			Spec.Seed = 7301;
			Spec.MapColor = FLinearColor(0.66f, 0.3f, 0.25f);
			Building(Kit, Spec);
		}
	}

	/** The army's relief camp: a relief tent, a water tank and supply crates. */
	void ReliefCamp(FIronveilMapKit& Kit, const FVector2D* At = nullptr)
	{
		// Where it stands on the map, or At (the showcase).
		FVector2D P = At ? *At : FVector2D::ZeroVector;
		if (!At && !FindNear(Kit, TEXT("relief camp"), ReliefCampSpot, 0.f, 18.0, 16.0, 4.0, 70.0, P, 0.2f))
		{
			return;
		}
		FRandomStream Random(7501);
		const FMapFrame Camp(Kit.Geography.GroundAt(P), 0.f);
		// The relief tent, pitched by the water tank.
		struct FTent { FVector Middle; float Turn; float Length; EMapSurface Cloth; };
		const FTent Tents[] = {
			{ { 150.f, -1050.f, 0.f }, -9.f, 680.f, EMapSurface::PaintWhite },
		};
		for (const FTent& Spec : Tents)
		{
			const FVector Ground = Kit.Geography.GroundAt(FGeo::FromWorld2D(FVector2D(Camp.World(Spec.Middle))));
			const FMapFrame Tent(Ground, Spec.Turn);
			// Two sheets leaning together to a ridge 2.6 m up, open at both ends.
			for (const float Side : { -1.f, 1.f })
			{
				// Turned about the tent's length so its top leans in toward the ridge over the middle.
				Kit.Box(Tent, Spec.Cloth, FVector(0.f, Side * 115.f, 130.f), FVector(Spec.Length, 8.f, 320.f), FQuat(FVector::ForwardVector, Side * FMath::DegreesToRadians(38.f)),
					EMapCollision::Block, EMapCull::Prop);
			}
			Kit.Box(Tent, EMapSurface::Wood, FVector(0.f, 0.f, 262.f), FVector(Spec.Length + 40.f, 10.f, 10.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			if (Random.FRand() < 0.6f)
			{
				Kit.Loot(Tent.World(FVector(Random.FRandRange(-150.f, 150.f), 0.f, 0.f)), ELootTier::Medium, Random, ELootTheme::Medical);
			}
		}
		Kit.Cylinder(EMapSurface::PaintWhite, Camp.World(FVector(0.f, 0.f, 90.f)), 260.f, 180.f, FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		for (int32 Crate = 0; Crate < 2; ++Crate)
		{
			const FVector Spot(Random.FRandRange(-300.f, 300.f), Random.FRandRange(250.f, 400.f), 55.f);
			Kit.Box(Camp, Crate % 2 ? EMapSurface::TinGreen : EMapSurface::Wood, Spot, FVector(110.f), FQuat(FVector::UpVector, Random.FRandRange(-0.3f, 0.3f)), EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Reserve(P, FVector2D(19.0, 16.0), 0.f, 1.0);
		Kit.Marks.AddRect(P, FVector2D(15.0, 12.0), 0.f, FLinearColor(0.42f, 0.52f, 0.62f));
	}

	/** An army checkpoint across a road: staggered concrete barriers, a raised boom, a booth. */
	void Checkpoint(FIronveilMapKit& Kit, const FVector2D& Near, int32 Seed)
	{
		FVector2D P;
		FVector2D Along;
		double Width = 8.0;
		if (!NearestRoad(Kit.Geography, Near, P, Along, Width))
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("Story: no road for a checkpoint near (%.0f, %.0f)."), Near.X, Near.Y);
			return;
		}
		FRandomStream Random(Seed);
		const float Yaw = YawAlong(Along);
		const FMapFrame Frame(Kit.Geography.GroundAt(P, -5.f), Yaw);
		const float Half = static_cast<float>(Width) * 50.f;
		// A chicane of barriers, waist high: each from one edge of the road to past its middle, the next from the other
		// edge, so traffic (and anyone on foot) weaves through the lanes left between them; cover across the road.
		const float Reach = Half * 1.25f;
		for (const FVector2D& Spot : { FVector2D(-700.f, -1.f), FVector2D(0.f, 1.f), FVector2D(700.f, -1.f) })
		{
			const float Y = Spot.Y * (Half - Reach * 0.5f);
			Kit.Box(Frame, EMapSurface::Concrete, FVector(Spot.X, Y, 40.f), FVector(60.f, Reach, 80.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			Kit.Box(Frame, EMapSurface::Concrete, FVector(Spot.X, Y, 95.f), FVector(30.f, Reach, 30.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		// Through the lanes: past each barrier in the middle of the lane it leaves open, which lies half a barrier's
		// length from the middle of the road.
		const float Open = Reach * 0.5f;
		Kit.Route(FString::Printf(TEXT("Checkpoint (%.0f, %.0f): through the chicane"), P.X, P.Y),
			{ Frame.World(FVector(-950.f, 0.f, 5.f)), Frame.World(FVector(-700.f, Open, 5.f)), Frame.World(FVector(0.f, -Open, 5.f)), Frame.World(FVector(700.f, Open, 5.f)),
			  Frame.World(FVector(950.f, 0.f, 5.f)) });
		for (const float Side : { -1.f, 1.f })
		{
			Kit.Box(Frame, EMapSurface::PaintWhite, FVector(-1100.f, Side * (Half + 40.f), 50.f), FVector(20.f, 20.f, 100.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		}
		// The boom: red and white, raised on its post.
		Kit.Box(Frame, EMapSurface::Metal, FVector(-1100.f, -Half - 80.f, 60.f), FVector(30.f, 30.f, 120.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		for (int32 Stripe = 0; Stripe < 6; ++Stripe)
		{
			const float Out = Stripe * Half * 0.32f;
			const FQuat Raised(FVector::ForwardVector, FMath::DegreesToRadians(-62.f));
			const FVector Local = FVector(-1100.f, -Half - 80.f, 120.f) + Raised.RotateVector(FVector(0.f, Out + Half * 0.16f, 0.f));
			Kit.Box(Frame, Stripe % 2 ? EMapSurface::PaintWhite : EMapSurface::CanvasRed, Local, FVector(14.f, Half * 0.32f, 14.f), Raised, EMapCollision::Block, EMapCull::Prop);
		}
		// The guard booth and its crates, on the ground where the booth stands (off the road, the verge may rise or fall).
		const FMapFrame Booth(OnGround(Kit, Frame, FVector(-300.f, Half + 520.f, 0.f), -6.f), Yaw);
		Kit.Box(Booth, EMapSurface::TinGreen, FVector(0.f, 0.f, 120.f), FVector(220.f, 220.f, 240.f));
		Kit.Box(Booth, EMapSurface::Window, FVector(0.f, -112.f, 160.f), FVector(160.f, 6.f, 70.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Kit.Box(Booth, EMapSurface::TinGrey, FVector(0.f, 0.f, 250.f), FVector(260.f, 260.f, 16.f));
		Kit.Box(EMapSurface::TinGreen, OnGround(Kit, Booth, FVector(260.f, 60.f, 0.f), 41.f), FVector(110.f, 70.f, 90.f), Booth.Rotation(), EMapCollision::Block, EMapCull::Prop);
		Kit.Loot(OnGround(Kit, Booth, FVector(260.f, -80.f, 0.f)), ELootTier::Good, Random);
		Kit.Reserve(P, FVector2D(13.0, Half / 100.0 + 7.0), Yaw, 0.5);
		// Its barriers across the road: the road walks go round it (the chicane has a walk of its own).
		Kit.AddRoadObstacle(P, FVector2D(13.0, Half / 100.0 + 7.0), Yaw);
		Kit.Marks.AddRect(P, FVector2D(9.0, Half / 100.0 + 3.0), 90.f - Yaw, ArmyMark);
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Cover for open ground.

	/**
	 * A cluster of boulders to fight from: one big stone a player can stand behind (a tall boulder or a big rock), a slab
	 * or two beside it to crouch behind, and smaller stones round them, in all three rock shapes, sunk into the ground
	 * so none sits on it like a pebble. On a slope they lie across it, as stones come to rest. Size grows the cluster:
	 * 1 in the fields, about 1.3 up on the high ground, up to 1.8 for a tor on a hilltop that can be seen from afar.
	 * The big stones are drawn as far as buildings are, so hills keep their rocks seen from across the map.
	 */
	void RockOutcrop(FIronveilMapKit& Kit, const FVector2D& P, FRandomStream& Random, float Size = 1.f)
	{
		const bool bBig = Size > 1.1f;
		const int32 Rocks = Random.RandRange(3, bBig ? 7 : 5);
		const float Turn = Random.FRandRange(0.f, 360.f);
		for (int32 Rock = 0; Rock < Rocks; ++Rock)
		{
			// The big stone in the middle, the rest round it on one side more than the other.
			const double Angle = FMath::DegreesToRadians(Turn + Rock * 97.0 + Random.FRandRange(-30.0, 30.0));
			const double Out = Rock == 0 ? 0.0 : Random.FRandRange(2.2, 4.0) * Size;
			const FVector2D Spot = P + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Out;
			EMapMesh Kind = EMapMesh::Rock;
			float Scale = 1.f;
			if (Rock == 0)
			{
				Kind = Random.FRand() < 0.55f ? EMapMesh::RockTall : EMapMesh::Rock;
				Scale = Kind == EMapMesh::RockTall ? Random.FRandRange(1.0f, 1.35f) : Random.FRandRange(1.5f, 2.0f);
				Scale *= Size;
			}
			else if (Rock <= 2)
			{
				Kind = EMapMesh::RockSlab;
				Scale = Random.FRandRange(0.8f, 1.25f) * FMath::Sqrt(Size);
			}
			else
			{
				Kind = Random.FRand() < 0.5f ? EMapMesh::Rock : EMapMesh::RockSlab;
				Scale = Random.FRandRange(0.45f, 0.8f);
			}
			const float Squash = Random.FRandRange(0.8f, 1.1f);
			Kit.Mesh(Kind, FTransform(FRotator(Random.FRandRange(-10.f, 10.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-8.f, 8.f)),
				Kit.Geography.GroundAt(Spot, -25.f * Scale), FVector(Scale, Scale * Random.FRandRange(0.85f, 1.1f), Scale * Squash)), EMapCollision::Block,
				Scale >= 1.f ? EMapCull::Building : EMapCull::Prop);
			Kit.Marks.AddDot(Spot, 1.2f * Scale, RockMark);
		}
		Kit.Reserve(P, FVector2D(5.0 * Size), 0.f, 1.0);
	}

	/**
	 * What is left of a brick boundary wall: two broken runs at a corner, some low enough to vault, rubble at the end.
	 * The map has one; false when it already stands.
	 */
	bool BrokenWall(FIronveilMapKit& Kit, const FVector2D& P, float Yaw, FRandomStream& Random)
	{
		if (!Kit.Allow(TEXT("Broken wall")))
		{
			return false;
		}
		const FMapFrame Frame(Kit.Geography.GroundAt(P, -10.f), Yaw);
		const float Lengths[] = { Random.FRandRange(420.f, 650.f), Random.FRandRange(250.f, 400.f) };
		for (int32 Run = 0; Run < 2; ++Run)
		{
			const FMapFrame RunFrame = Frame.Child(FVector::ZeroVector, Run * 90.f);
			const int32 Pieces = FMath::Max(2, FMath::RoundToInt(Lengths[Run] / 160.f));
			for (int32 Piece = 0; Piece < Pieces; ++Piece)
			{
				if (Piece > 0 && Random.FRand() < 0.2f)
				{
					continue;
				}
				const float Height = Random.FRand() < 0.4f ? Random.FRandRange(70.f, 120.f) : Random.FRandRange(140.f, 200.f);
				const float Length = Lengths[Run] / Pieces;
				Kit.Box(RunFrame, EMapSurface::BrickOld, FVector(Length * (Piece + 0.5f), 0.f, Height * 0.5f), FVector(Length + 2.f, 28.f, Height + 10.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
		}
		Rubble(Kit, Frame, FVector(Lengths[0] + 80.f, 60.f, 0.f), 160.f, EMapSurface::BrickOld, Random);
		Kit.Reserve(P + AlongYaw(Yaw) * 2.5, FVector2D(4.0, 3.0), Yaw, 1.0);
		Kit.Marks.AddRect(P + AlongYaw(Yaw) * Lengths[0] / 200.0, FVector2D(Lengths[0] / 200.0, 0.3), 90.f - Yaw, RubbleMark);
		return true;
	}

	/** A field's brick pump house (the map has one): a door, a window, a flat roof, sometimes something inside. */
	bool PumpHouse(FIronveilMapKit& Kit, const FVector2D& P, float Yaw, FRandomStream& Random)
	{
		if (!Kit.Allow(TEXT("Pump house")))
		{
			return false;
		}
		constexpr float W = 320.f;
		constexpr float D = 280.f;
		constexpr float H = 240.f;
		constexpr float T = 20.f;
		float Lowest = 0.f;
		const float Highest = GroundUnder(Kit, P, Yaw, W, D, Lowest);
		const FVector2D World = FGeo::ToWorld2D(P);
		const FMapFrame Frame(FVector(World.X, World.Y, Highest + 10.f), Yaw);
		Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(0.f, 0.f, -(Highest + 10.f - Lowest + 40.f) * 0.5f), FVector(W + 30.f, D + 30.f, Highest + 10.f - Lowest + 40.f));
		Wall(Kit, Frame, EMapSurface::BrickRed, EMapSurface::Concrete, -W * 0.5f, W, -D * 0.5f + T * 0.5f, 0.f, H, { { W * 0.5f, 100.f, 0.f, 205.f, false } }, -1.f, T);
		Wall(Kit, Frame, EMapSurface::BrickRed, EMapSurface::Concrete, -W * 0.5f, W, D * 0.5f - T * 0.5f, 0.f, H, { { W * 0.5f, 70.f, 110.f, 170.f, true } }, 1.f, T);
		const FMapFrame Side = Frame.Child(FVector::ZeroVector, 90.f);
		Wall(Kit, Side, EMapSurface::BrickRed, EMapSurface::Concrete, -D * 0.5f + T, D - 2.f * T, W * 0.5f - T * 0.5f, 0.f, H, {}, 1.f, T);
		Wall(Kit, Side, EMapSurface::BrickRed, EMapSurface::Concrete, -D * 0.5f + T, D - 2.f * T, -W * 0.5f + T * 0.5f, 0.f, H, {}, -1.f, T);
		Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, 0.f, H + 10.f), FVector(W + 40.f, D + 40.f, 20.f));
		Kit.Cylinder(EMapSurface::RustDark, Frame.World(FVector(W * 0.5f + 40.f, 0.f, 30.f)), 22.f, 60.f, Frame.Rotation(FQuat(FVector::RightVector, UE_HALF_PI)), EMapCollision::None, EMapCull::Small);
		if (Random.FRand() < 0.35f)
		{
			Kit.Loot(Frame.World(FVector(0.f, 40.f, 0.f)), ELootTier::Basic, Random);
		}
		Kit.Footprint(P, FVector2D(W, D) / 200.0, Yaw, FLinearColor(0.62f, 0.36f, 0.28f));
		return true;
	}

	/** A haystack in a field, if the map does not have its one already. */
	bool FieldHaystack(FIronveilMapKit& Kit, const FVector2D& P, FRandomStream& Random)
	{
		const float Size = Random.FRandRange(260.f, 340.f);
		if (!Haystack(Kit, Kit.Geography.GroundAt(P, -10.f), Size))
		{
			return false;
		}
		Kit.Marks.AddDot(P, Size / 200.f, FLinearColor(0.7f, 0.62f, 0.4f));
		Kit.Reserve(P, FVector2D(2.5, 2.5), 0.f, 0.5);
		return true;
	}

	/** A tree the storm brought down (the map has one): the trunk in the grass, its root plate standing up. */
	bool FallenTree(FIronveilMapKit& Kit, const FVector2D& P, float Yaw, FRandomStream& Random)
	{
		if (!Kit.Allow(TEXT("Fallen tree")))
		{
			return false;
		}
		// Set a little into the ground, so the trunk lies in the grass on any slope.
		const FMapFrame Frame(Kit.Geography.GroundAt(P, -12.f), Yaw);
		const float Scale = Random.FRandRange(0.95f, 1.12f);
		const float Length = 800.f * Scale;
		Kit.Mesh(EMapMesh::FallenTree, FTransform(Frame.Rotation(), Frame.World(FVector::ZeroVector), FVector(Scale)), EMapCollision::Block, EMapCull::Prop);
		Kit.Reserve(P + AlongYaw(Yaw) * Length / 200.0, FVector2D(Length / 200.0 + 1.0, 2.0), Yaw, 0.5);
		Kit.Marks.AddRect(P + AlongYaw(Yaw) * Length / 200.0, FVector2D(Length / 200.0, 0.5), 90.f - Yaw, FLinearColor(0.32f, 0.26f, 0.2f));
		return true;
	}

	/**
	 * Cover over the open ground (2026-11-13: no field may be a shooting gallery): a chance in every 40 m square where
	 * nothing stands within 12 m, so whoever crosses open country always has the next piece of cover within a short run.
	 * Boulder clusters everywhere, bigger and more often up on the high ground and on slopes; in the fields now and then
	 * the broken wall, the pump house, the haystack or the fallen tree (one of each on the map) where each first fits.
	 */
	int32 OpenGroundCover(FIronveilMapKit& Kit)
	{
		FRandomStream Random(7801);
		constexpr double Cell = 40.0;
		int32 Pieces = 0;
		for (double Y = Cell * 0.5; Y < FGeo::MapSize; Y += Cell)
		{
			for (double X = Cell * 0.5; X < FGeo::MapSize; X += Cell)
			{
				const FVector2D P(X + Random.FRandRange(-13.0, 13.0), Y + Random.FRandRange(-13.0, 13.0));
				const float Chance = Random.FRand();
				const float Yaw = Random.FRandRange(0.f, 360.f);
				const float Kind = Random.FRand();
				if (P.X < 30.0 || P.Y < 30.0 || P.X > FGeo::MapSize - 30.0 || P.Y > FGeo::MapSize - 30.0)
				{
					continue;
				}
				if (Kit.Geography.IsWater(P, 80.f) || Kit.Geography.SeaDistance(P) > -25.0 || Kit.Geography.RiverDistance(P) < 12.0 || !Kit.IsFree(P, 12.0))
				{
					continue;
				}
				const double Road = Kit.Geography.RoadDistance(P);
				const float Slope = Kit.Geography.SlopeAt(P);
				const float Height = Kit.Geography.HeightAt(P);
				if (Road < 5.0 || Slope > 0.5f)
				{
					continue;
				}
				// The high ground (the eastern ridge and the north-east summit, above 32 m).
				const bool bHighGround = Height > 3200.f;
				const bool bRocky = bHighGround || Slope > 0.12f;
				if (Chance > (bHighGround ? 0.6f : (bRocky ? 0.5f : 0.36f)))
				{
					continue;
				}
				bool bPlaced = false;
				if (!bRocky && Road > 12.0 && Kind < 0.3f)
				{
					// One of the map's one-of-a-kind pieces, where each first fits.
					const float Which = Random.FRand();
					if (Which < 0.25f)
					{
						bPlaced = BrokenWall(Kit, P, Yaw, Random);
					}
					else if (Which < 0.5f)
					{
						bPlaced = IsOpenGround(Kit, P, Yaw, 2.2, 2.0, 5.0, 0.2f) && PumpHouse(Kit, P, Yaw, Random);
					}
					else if (Which < 0.75f)
					{
						bPlaced = FieldHaystack(Kit, P, Random);
					}
					else
					{
						bPlaced = FallenTree(Kit, P, Yaw, Random);
					}
				}
				if (!bPlaced)
				{
					// Up on the high ground bigger clusters, now and then a tor.
					RockOutcrop(Kit, P, Random, bHighGround ? (Kind > 0.75f ? 1.8f : 1.3f) : 1.f);
				}
				++Pieces;
			}
		}
		return Pieces;
	}
}

namespace
{
	/**
	 * Stones lodged on the steep ground of the hills' faces and the ridge's flanks (26 to 60 degrees), one or two to an
	 * 18 m square, sunk deep into the slope: crags breaking a face up, and cover for whoever climbs it.
	 */
	int32 FaceBoulders(FIronveilMapKit& Kit)
	{
		FRandomStream Random(7901);
		constexpr double Cell = 18.0;
		const EMapMesh Shapes[] = { EMapMesh::Rock, EMapMesh::RockSlab, EMapMesh::RockTall };
		int32 Placed = 0;
		for (double Y = Cell * 0.5; Y < FGeo::MapSize; Y += Cell)
		{
			for (double X = Cell * 0.5; X < FGeo::MapSize; X += Cell)
			{
				const FVector2D P(X + Random.FRandRange(-6.0, 6.0), Y + Random.FRandRange(-6.0, 6.0));
				const float Chance = Random.FRand();
				const float Slope = Kit.Geography.SlopeAt(P);
				if (Chance > 0.45f || Slope < 0.1f || Slope > 0.5f || Kit.Geography.IsWater(P, 40.f) || Kit.Geography.SeaDistance(P) > -8.0
					|| Kit.Geography.RiverDistance(P) < 8.0 || Kit.Geography.RoadDistance(P) < 4.0 || !Kit.IsFree(P, 4.0))
				{
					continue;
				}
				const int32 Stones = Random.FRand() < 0.4f ? 2 : 1;
				for (int32 Stone = 0; Stone < Stones; ++Stone)
				{
					const FVector2D Spot = P + FVector2D(Random.FRandRange(-2.5, 2.5), Random.FRandRange(-2.5, 2.5)) * Stone;
					const float Scale = Random.FRandRange(0.9f, 2.f) * (Stone == 0 ? 1.f : 0.6f);
					Kit.Mesh(Shapes[Random.RandRange(0, 2)], FTransform(FRotator(Random.FRandRange(-15.f, 15.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-12.f, 12.f)),
						Kit.Geography.GroundAt(Spot, -45.f * Scale), FVector(Scale, Scale * Random.FRandRange(0.8f, 1.1f), Scale * Random.FRandRange(0.7f, 1.f))), EMapCollision::Block,
						Scale >= 1.f ? EMapCull::Building : EMapCull::Prop);
					Kit.Marks.AddDot(Spot, 1.1f * Scale, RockMark);
				}
				Kit.Reserve(P, FVector2D(3.0), 0.f, 0.5);
				++Placed;
			}
		}
		return Placed;
	}
}

void IronveilMapStory::Ruin(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, float W, float D, int32 Seed)
{
	FRandomStream Random(Seed);
	float Lowest = 0.f;
	const float Highest = GroundUnder(Kit, Center, Yaw, W, D, Lowest);
	const FVector2D World = FGeo::ToWorld2D(Center);
	const FMapFrame Frame(FVector(World.X, World.Y, Highest + 20.f), Yaw);
	Kit.Footprint(Center, FVector2D(W, D) / 200.0, Yaw, RubbleMark);
	const float Plinth = Highest + 20.f - Lowest + 50.f;
	Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(0.f, 0.f, -Plinth * 0.5f), FVector(W + 20.f, D + 20.f, Plinth));

	// A two-storey concrete frame left shelled (2026-12-21 look-and-feel audit 1, where it had been plain blocks of wall):
	// pale columns on a grid of bays about 4 m, downstand beams between them, the first floor's slab over most bays, one
	// bay's slab come down into a ramp up to it, broken columns and stubs above the slab with their bars bent out, low
	// broken infill walls round the ground floor, and rubble heaped where it fell.
	constexpr float Storey = 330.f;
	constexpr float Column = 34.f;
	constexpr float SlabThick = 22.f;
	constexpr EMapSurface Bare = EMapSurface::Precast;
	const int32 BaysX = FMath::Max(2, FMath::RoundToInt(W / 420.f));
	const int32 BaysY = FMath::Max(1, FMath::RoundToInt(D / 380.f));
	const float BayX = (W - Column) / BaysX;
	const float BayY = (D - Column) / BaysY;
	const auto GridX = [&](int32 I) { return -W * 0.5f + Column * 0.5f + I * BayX; };
	const auto GridY = [&](int32 J) { return -D * 0.5f + Column * 0.5f + J * BayY; };
	// The bay that fell rises toward +X onto the next bay's slab (37 to 41 degrees: under the 44 a player can walk up), so
	// the first floor can be reached; it falls inside the frame where there are bays enough, so its foot is on the floor.
	const int32 FallenX = BaysX >= 3 ? Random.RandRange(1, BaysX - 2) : 0;
	const int32 FallenY = Random.RandRange(0, BaysY - 1);
	const auto Bars = [&](const FVector& Local, const FVector& Out, int32 Count)
	{
		for (int32 Bar = 0; Bar < Count; ++Bar)
		{
			const FVector Offset(Random.FRandRange(-10.f, 10.f), Random.FRandRange(-10.f, 10.f), 0.f);
			const FRotator Bent(Random.FRandRange(-30.f, 30.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-30.f, 30.f));
			const FQuat Along = FQuat::FindBetweenNormals(FVector::UpVector, Out) * FQuat(Bent);
			const float Length = Random.FRandRange(30.f, 80.f);
			Kit.Box(EMapSurface::RustDark, Frame.World(Local + Offset) + Frame.Rotation(Along).RotateVector(FVector(0.f, 0.f, Length * 0.5f)), FVector(2.5f, 2.5f, Length),
				Frame.Rotation(Along), EMapCollision::None, EMapCull::Small);
		}
	};

	// Columns: most full height with a stub of the next storey over the slab, a fifth snapped short; those at the fallen
	// bay's low edge crushed to stumps under it.
	for (int32 I = 0; I <= BaysX; ++I)
	{
		for (int32 J = 0; J <= BaysY; ++J)
		{
			const bool bUnderFall = I == FallenX && (J == FallenY || J == FallenY + 1);
			const bool bSnapped = bUnderFall || Random.FRand() < 0.2f;
			const bool bStub = !bSnapped && Random.FRand() < 0.5f;
			const float Height = bUnderFall ? Random.FRandRange(30.f, 60.f) : (bSnapped ? Random.FRandRange(110.f, 280.f) : Storey + (bStub ? Random.FRandRange(70.f, 220.f) : 0.f));
			const FVector Foot(GridX(I), GridY(J), 0.f);
			Kit.Box(Frame, Bare, Foot + FVector(0.f, 0.f, Height * 0.5f), FVector(Column, Column, Height));
			if (bSnapped || bStub)
			{
				Bars(Foot + FVector(0.f, 0.f, Height - 4.f), FVector::UpVector, 4);
			}
		}
	}

	// The first floor: a slab over each bay but the fallen one, a third of them gone, the bay the ramp climbs to always
	// there; bars bent out of a slab's edge where the next bay is gone.
	TArray<bool> Slabs;
	Slabs.Init(false, BaysX * BaysY);
	for (int32 I = 0; I < BaysX; ++I)
	{
		for (int32 J = 0; J < BaysY; ++J)
		{
			const bool bFallen = I == FallenX && J == FallenY;
			const bool bLanding = I == FallenX + 1 && J == FallenY;
			Slabs[I * BaysY + J] = !bFallen && (bLanding || Random.FRand() > 0.33f);
		}
	}
	for (int32 I = 0; I < BaysX; ++I)
	{
		for (int32 J = 0; J < BaysY; ++J)
		{
			if (!Slabs[I * BaysY + J])
			{
				continue;
			}
			const FVector Middle((GridX(I) + GridX(I + 1)) * 0.5f, (GridY(J) + GridY(J + 1)) * 0.5f, Storey + SlabThick * 0.5f);
			Kit.Box(Frame, Bare, Middle, FVector(BayX + Column, BayY + Column, SlabThick));
			for (const FIntPoint& Step : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) })
			{
				const int32 NI = I + Step.X;
				const int32 NJ = J + Step.Y;
				const bool bOpen = NI < 0 || NJ < 0 || NI >= BaysX || NJ >= BaysY || !Slabs[NI * BaysY + NJ];
				if (bOpen && NI >= 0 && NJ >= 0 && NI < BaysX && NJ < BaysY)
				{
					const FVector Edge = Middle + FVector(Step.X * BayX * 0.5f, Step.Y * BayY * 0.5f, 0.f);
					Bars(Edge, FVector(Step.X, Step.Y, -0.4f).GetSafeNormal(), 3);
				}
			}
		}
	}
	// Downstand beams along the grid lines under the slab, a few broken out.
	for (int32 J = 0; J <= BaysY; ++J)
	{
		for (int32 I = 0; I < BaysX; ++I)
		{
			if (Random.FRand() > 0.15f && !(I == FallenX && (J == FallenY || J == FallenY + 1)))
			{
				Kit.Box(Frame, Bare, FVector((GridX(I) + GridX(I + 1)) * 0.5f, GridY(J), Storey - 20.f), FVector(BayX, 26.f, 40.f));
			}
		}
	}
	for (int32 I = 0; I <= BaysX; ++I)
	{
		for (int32 J = 0; J < BaysY; ++J)
		{
			if (Random.FRand() > 0.15f && I != FallenX)
			{
				Kit.Box(Frame, Bare, FVector(GridX(I), (GridY(J) + GridY(J + 1)) * 0.5f, Storey - 20.f), FVector(26.f, BayY, 40.f));
			}
		}
	}
	// The fallen slab, from the ground at its low edge up onto the next bay's slab.
	{
		const float Run = BayX + Column * 0.5f;
		const float Rise = Storey + SlabThick;
		const float Pitch = FMath::RadiansToDegrees(FMath::Atan2(Rise, Run));
		const FVector Low(GridX(FallenX) - Column * 0.5f, (GridY(FallenY) + GridY(FallenY + 1)) * 0.5f, 0.f);
		const FVector Middle = Low + FVector(Run * 0.5f, 0.f, Rise * 0.5f - SlabThick * 0.5f);
		Kit.Box(Frame, Bare, Middle, FVector(FMath::Sqrt(Run * Run + Rise * Rise) + 10.f, BayY - 10.f, SlabThick), FQuat(FRotator(Pitch, 0.f, Random.FRandRange(-3.f, 3.f))));
		const FVector Landing((GridX(FallenX + 1) + GridX(FallenX + 2)) * 0.5f, Low.Y, Storey + SlabThick);
		Kit.Route(TEXT("Ruined building: up the fallen slab on to the first floor"), { Frame.World(Low - FVector(FallenX > 0 ? BayX * 0.5f : -10.f, 0.f, 0.f)),
			Frame.World(Middle + FVector(0.f, 0.f, SlabThick)), Frame.World(Landing) });
	}

	// Ground floor infill: a low broken wall in about half the spans round the edge, cover to crouch behind.
	const EMapSurface Infills[] = { EMapSurface::BrickOld, EMapSurface::PlasterCream, EMapSurface::RenderGrey };
	const EMapSurface Infill = Infills[Random.RandRange(0, 2)];
	const auto Span = [&](const FVector& A, const FVector& B)
	{
		if (Random.FRand() < 0.5f)
		{
			return;
		}
		const FVector Along = B - A;
		const float Length = Along.Size() - Column;
		const float Height = Random.FRandRange(90.f, 240.f);
		const FQuat Turn = FQuat(FVector::UpVector, FMath::Atan2(Along.Y, Along.X));
		Kit.Box(Frame, Infill, (A + B) * 0.5f + FVector(0.f, 0.f, Height * 0.5f), FVector(Length, 20.f, Height), Turn);
	};
	for (int32 I = 0; I < BaysX; ++I)
	{
		Span(FVector(GridX(I), GridY(0), 0.f), FVector(GridX(I + 1), GridY(0), 0.f));
		Span(FVector(GridX(I), GridY(BaysY), 0.f), FVector(GridX(I + 1), GridY(BaysY), 0.f));
	}
	for (int32 J = 0; J < BaysY; ++J)
	{
		// The ramp's foot stays open where it meets the edge.
		if (!(FallenX == 0 && J == FallenY))
		{
			Span(FVector(GridX(0), GridY(J), 0.f), FVector(GridX(0), GridY(J + 1), 0.f));
		}
		Span(FVector(GridX(BaysX), GridY(J), 0.f), FVector(GridX(BaysX), GridY(J + 1), 0.f));
	}

	// Rubble heaped where it fell (the gravel heap in broken concrete): in an open bay inside, and against the walls
	// outside on the ground; loose blocks by the far wall. The loot in a bay of its own, clear of the ramp and the rubble.
	UMaterialInterface* Broken = Kit.Art.Surface(Bare);
	const auto Heap = [&](const FVector& Base, float Radius, float Height)
	{
		const float Scale = Radius / 100.f;
		Kit.Mesh(EMapMesh::GravelHeap, FTransform(Frame.Rotation(FQuat(FVector::UpVector, Random.FRandRange(0.f, 2.f * PI))), Base - FVector(0.f, 0.f, 8.f),
			FVector(Scale, Scale * Random.FRandRange(0.75f, 1.f), Height / IronveilMapProps::GravelHeapHeight)), EMapCollision::Block, EMapCull::Building, Broken);
	};
	const auto BayMiddle = [&](int32 I, int32 J) { return FVector((GridX(I) + GridX(I + 1)) * 0.5f, (GridY(J) + GridY(J + 1)) * 0.5f, 0.f); };
	// Not in the fallen bay's row, where the way up the slab starts.
	FIntPoint Rubbled(-1, -1);
	for (int32 I = 0; I < BaysX && Rubbled.X < 0; ++I)
	{
		for (int32 J = 0; J < BaysY; ++J)
		{
			if (!Slabs[I * BaysY + J] && J != FallenY)
			{
				Rubbled = FIntPoint(I, J);
				break;
			}
		}
	}
	if (Rubbled.X >= 0)
	{
		const float Radius = FMath::Min(BayX, BayY) * 0.32f;
		Heap(Frame.World(BayMiddle(Rubbled.X, Rubbled.Y)), Radius, Radius * 0.75f);
	}
	Heap(OnGround(Kit, Frame, FVector(Random.FRandRange(-0.35f, 0.35f) * W, -D * 0.5f - 110.f, 0.f)), 220.f, 115.f);
	Heap(OnGround(Kit, Frame, FVector(Random.FRandRange(-0.35f, 0.35f) * W, D * 0.5f + 100.f, 0.f)), 170.f, 85.f);
	Rubble(Kit, Frame, FVector(W * 0.5f + 160.f, Random.FRandRange(-0.3f, 0.3f) * D, OnGround(Kit, Frame, FVector(W * 0.5f + 160.f, 0.f, 0.f)).Z - Frame.World(FVector::ZeroVector).Z), 200.f,
		Infill, Random);
	FIntPoint Loot((FallenX >= BaysX / 2) ? 0 : BaysX - 1, FallenY);
	if (Loot == Rubbled)
	{
		Loot.Y = (Loot.Y + 1) % BaysY;
	}
	Kit.Loot(Frame.World(BayMiddle(Loot.X, Loot.Y) + FVector(0.f, BayY * 0.2f, 0.f)), ELootTier::Medium, Random);
}

void IronveilMapStory::Build(FIronveilMapKit& Kit)
{
	StrandedShip(Kit);
	CrashSite(Kit);
	Lighthouse(Kit);
	ReliefCamp(Kit);
	// The army's checkpoint holds the Arch Bridge's island end, on the straight just off the deck.
	Checkpoint(Kit, FVector2D(249.0, 905.0), 7011);
	const int32 Cover = OpenGroundCover(Kit);
	const int32 Crags = FaceBoulders(Kit);
	UE_LOG(LogIronveilContent, Display, TEXT("Story: the ship, the crash site, the lighthouse, the relief camp, the checkpoint, %d pieces of cover in the open and %d crags on the steep faces."),
		Cover, Crags);
}

void IronveilMapStory::AddPlaces(TArray<FIronveilMapPlace>& Places)
{
	struct FEntry { const TCHAR* Name; FVector2D Center; double Radius; };
	const FEntry Entries[] = {
		{ TEXT("Stranded Ship"), StrandedShipSpot, 60.0 },
		{ TEXT("Crash Site"), CrashSiteSpot, 40.0 },
		{ TEXT("Lighthouse"), LighthouseSpot, 40.0 },
		{ TEXT("Relief Camp"), ReliefCampSpot, 40.0 },
	};
	for (const FEntry& Entry : Entries)
	{
		FIronveilMapPlace& Place = Places.AddDefaulted_GetRef();
		Place.Name = FText::FromString(Entry.Name);
		Place.Location = FGeo::MapToWorld2D(Entry.Center);
		Place.Radius = static_cast<float>(Entry.Radius * 100.0);
		Place.bMajor = false;
	}
}

void IronveilMapStory::AddShowcaseItems(FIronveilShowcaseList& Out)
{
	using IronveilMapShowcase::FaceWalk;
	Out.Add({ TEXT("Towers and masts"), TEXT("Lighthouse and keeper's house"), FVector2D(24.0, 20.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { Lighthouse(Kit, &Center); } });
	Out.Add({ TEXT("Landmarks"), TEXT("Relief camp"), FVector2D(38.0, 34.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { ReliefCamp(Kit, &Center); } });
	Out.Add({ TEXT("Vehicles, boats and aircraft"), TEXT("Crashed helicopter"), FVector2D(26.0, 16.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { CrashSite(Kit, &Center); } });
	Out.Add({ TEXT("Landmarks"), TEXT("Stranded coaster"), FVector2D(80.0, 40.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { StrandedShip(Kit, &Center); } });
	Out.Add({ TEXT("Buildings"), TEXT("Ruined building"), FVector2D(18.0, 10.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { Ruin(Kit, Center, FaceWalk, 1600.f, 700.f, 6701); } });
	Out.Add({ TEXT("Sheds and huts"), TEXT("Pump house"), FVector2D(6.0, 6.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(6702);
		PumpHouse(Kit, Center, FaceWalk, Random);
	} });
	Out.Add({ TEXT("Stairs, railings, walls and fences"), TEXT("Broken brick wall"), FVector2D(8.0, 5.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(6703);
		BrokenWall(Kit, Center, 0.f, Random);
	} });
	Out.Add({ TEXT("Rocks"), TEXT("Rock outcrop"), FVector2D(8.0, 8.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(6704);
		RockOutcrop(Kit, Center, Random);
	} });
	Out.Add({ TEXT("Trees and plants"), TEXT("Fallen tree"), FVector2D(16.0, 8.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(6705);
		FallenTree(Kit, Center, 0.f, Random);
	} });
	Out.Add({ TEXT("Rocks"), TEXT("Masonry rubble"), FVector2D(5.0, 5.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(6706);
		Rubble(Kit, FMapFrame(Kit.Geography.GroundAt(Center), 0.f), FVector::ZeroVector, 160.f, EMapSurface::BrickOld, Random);
	} });
}

void IronveilMapStory::AddShowcaseRoadside(FIronveilMapKit& Kit, const FVector2D& Near)
{
	Checkpoint(Kit, Near, 6790);
}
