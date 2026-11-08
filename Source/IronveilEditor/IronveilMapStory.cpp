#include "IronveilMapStory.h"
#include "IronveilMapShowcase.h"

#include "IronveilEditorAssets.h"
#include "IronveilMapGeography.h"
#include "IronveilMapKit.h"
#include "IronveilMapLayout.h"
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
	const FVector2D RadioMastSpot(1000.0, 1280.0);
	const FVector2D WaterTowerSpot(690.0, 1050.0);
	/** Between the river and the palace, where the paddy was: tents for the families the storm left homeless. */
	const FVector2D ReliefCampSpot(540.0, 775.0);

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

	/** A 48 m lattice radio mast, red and white, on the tea gardens' highest hill, fenced round its equipment hut. */
	void RadioMast(FIronveilMapKit& Kit, const FVector2D* At = nullptr)
	{
		// Where it stands on the map, or At (the showcase).
		FVector2D P = At ? *At : FVector2D::ZeroVector;
		if (!At && !FindNear(Kit, TEXT("radio mast"), RadioMastSpot, 0.f, 7.0, 7.0, 3.0, 70.0, P, 0.45f))
		{
			return;
		}
		float Lowest = 0.f;
		const float Highest = GroundUnder(Kit, P, 0.f, 1400.f, 1400.f, Lowest);
		const FVector2D World = FGeo::ToWorld2D(P);
		const FMapFrame Frame(FVector(World.X, World.Y, Highest), 0.f);
		Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(0.f, 0.f, -(Highest - Lowest + 60.f) * 0.5f + 10.f), FVector(1400.f, 1400.f, Highest - Lowest + 60.f));
		constexpr int32 Sections = 8;
		constexpr float SectionHeight = 600.f;
		for (int32 Section = 0; Section < Sections; ++Section)
		{
			const float Bottom = Section * SectionHeight;
			const float HalfLow = FMath::Lerp(180.f, 45.f, Section / static_cast<float>(Sections));
			const float HalfHigh = FMath::Lerp(180.f, 45.f, (Section + 1) / static_cast<float>(Sections));
			const EMapSurface Paint = Section % 2 ? EMapSurface::PaintWhite : EMapSurface::CanvasRed;
			for (const FVector2D& Corner : { FVector2D(-1, -1), FVector2D(1, -1), FVector2D(1, 1), FVector2D(-1, 1) })
			{
				const FVector From(Corner.X * HalfLow, Corner.Y * HalfLow, Bottom);
				const FVector To(Corner.X * HalfHigh, Corner.Y * HalfHigh, Bottom + SectionHeight);
				const FVector Leg = To - From;
				Kit.Box(Frame, Paint, (From + To) * 0.5f, FVector(14.f, 14.f, Leg.Size() + 4.f), FRotationMatrix::MakeFromZ(Leg.GetSafeNormal()).ToQuat(), EMapCollision::Block, EMapCull::Never);
			}
			// A cross brace on each face.
			for (int32 Face = 0; Face < 4; ++Face)
			{
				const float Half = (HalfLow + HalfHigh) * 0.5f;
				const FQuat FaceTurn(FVector::UpVector, Face * UE_HALF_PI);
				const FVector Middle = FaceTurn.RotateVector(FVector(Half, 0.f, Bottom + SectionHeight * 0.5f));
				const float Diagonal = FMath::Sqrt(FMath::Square(Half * 2.f) + FMath::Square(SectionHeight));
				const float Angle = FMath::Atan2(Half * 2.f, SectionHeight);
				Kit.Box(Frame, Paint, Middle, FVector(8.f, 8.f, Diagonal), FaceTurn * FQuat(FVector::ForwardVector, Angle), EMapCollision::None, EMapCull::Building);
			}
		}
		const float Top = Sections * SectionHeight;
		for (int32 Dish = 0; Dish < 3; ++Dish)
		{
			const FQuat Facing = FQuat(FVector::UpVector, Dish * UE_TWO_PI / 3.f) * FQuat(FVector::RightVector, UE_HALF_PI);
			Kit.Cylinder(EMapSurface::PaintWhite, Frame.World(FQuat(FVector::UpVector, Dish * UE_TWO_PI / 3.f).RotateVector(FVector(90.f, 0.f, Top - 500.f - Dish * 300.f))), 170.f, 30.f, Facing,
				EMapCollision::None, EMapCull::Never);
		}
		Kit.Box(Frame, EMapSurface::Metal, FVector(0.f, 0.f, Top + 300.f), FVector(16.f, 16.f, 600.f), FQuat::Identity, EMapCollision::None, EMapCull::Never);
		Kit.Box(Frame, EMapSurface::CanvasRed, FVector(0.f, 0.f, Top + 620.f), FVector(40.f, 40.f, 40.f), FQuat::Identity, EMapCollision::None, EMapCull::Never);
		// The equipment hut and a fence round the compound with a gate on the south.
		Kit.Box(Frame, EMapSurface::Concrete, FVector(380.f, 380.f, 130.f), FVector(360.f, 280.f, 260.f));
		Kit.Box(Frame, EMapSurface::TinGrey, FVector(380.f, 380.f, 270.f), FVector(400.f, 320.f, 20.f));
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const FQuat Turn(FVector::UpVector, Side * UE_HALF_PI);
			const bool bGate = Side == 3;
			for (const float Along : { -400.f, 0.f, 400.f })
			{
				if (bGate && Along == 0.f)
				{
					continue;
				}
				Kit.Box(Frame, EMapSurface::Metal, Turn.RotateVector(FVector(Along, 640.f, 100.f)), FVector(400.f, 6.f, 200.f), Turn, EMapCollision::Block, EMapCull::Prop);
			}
		}
		FRandomStream Random(7401);
		Kit.Loot(Frame.World(FVector(380.f, 170.f, 0.f)), ELootTier::Good, Random);
		Kit.Footprint(P, FVector2D(7.0, 7.0), 0.f, LandmarkMark);
	}

	/** The village's water tower on four concrete legs, 19 m to the top of its tank. */
	void WaterTower(FIronveilMapKit& Kit, const FVector2D* At = nullptr)
	{
		// Where it stands on the map, or At (the showcase).
		FVector2D P = At ? *At : FVector2D::ZeroVector;
		if (!At && !FindNear(Kit, TEXT("water tower"), WaterTowerSpot, 0.f, 5.0, 5.0, 4.0, 50.0, P))
		{
			return;
		}
		const FMapFrame Frame(Kit.Geography.GroundAt(P), 0.f);
		for (const FVector2D& Leg : { FVector2D(-260, -260), FVector2D(260, -260), FVector2D(260, 260), FVector2D(-260, 260) })
		{
			Kit.Box(Frame, EMapSurface::Concrete, FVector(Leg.X, Leg.Y, 700.f), FVector(55.f, 55.f, 1440.f), FQuat::Identity, EMapCollision::Block, EMapCull::Never);
		}
		for (const float Height : { 450.f, 950.f })
		{
			Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, -260.f, Height), FVector(520.f, 30.f, 30.f), FQuat::Identity, EMapCollision::None, EMapCull::Building);
			Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, 260.f, Height), FVector(520.f, 30.f, 30.f), FQuat::Identity, EMapCollision::None, EMapCull::Building);
		}
		Kit.Cylinder(EMapSurface::Concrete, Frame.World(FVector(0.f, 0.f, 1680.f)), 860.f, 480.f, FQuat::Identity, EMapCollision::Block, EMapCull::Never);
		Kit.Cylinder(EMapSurface::ConcreteDark, Frame.World(FVector(0.f, 0.f, 1940.f)), 900.f, 40.f, FQuat::Identity, EMapCollision::Block, EMapCull::Never);
		Kit.Cylinder(EMapSurface::PaintBlack, Frame.World(FVector(0.f, 0.f, 1700.f)), 870.f, 60.f, FQuat::Identity, EMapCollision::None, EMapCull::Building);
		Kit.Footprint(P, FVector2D(3.2, 3.2), 0.f, LandmarkMark);
	}

	/** The army's relief camp: a handful of tarp and army tents, a water tank, supply crates and two sandbag posts. */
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
		// Pitched where there was room, each its own size, cloth and turn: blue relief tarps, a white one, an army tent.
		struct FTent { FVector Middle; float Turn; float Length; EMapSurface Cloth; };
		const FTent Tents[] = {
			{ { -1100.f, -950.f, 0.f }, 4.f, 520.f, EMapSurface::CanvasBlue },
			{ { 150.f, -1050.f, 0.f }, -9.f, 680.f, EMapSurface::PaintWhite },
			{ { 1150.f, -700.f, 0.f }, 82.f, 460.f, EMapSurface::CanvasBlue },
			{ { -1000.f, 900.f, 0.f }, 12.f, 760.f, EMapSurface::PaintGreen },
			{ { 1050.f, 1000.f, 0.f }, -4.f, 560.f, EMapSurface::CanvasYellow },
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
		for (int32 Crate = 0; Crate < 5; ++Crate)
		{
			const FVector Spot(Random.FRandRange(-300.f, 300.f), Random.FRandRange(250.f, 400.f), 55.f);
			Kit.Box(Camp, Crate % 2 ? EMapSurface::TinGreen : EMapSurface::Wood, Spot, FVector(110.f), FQuat(FVector::UpVector, Random.FRandRange(-0.3f, 0.3f)), EMapCollision::Block, EMapCull::Prop);
		}
		SandbagArc(Kit, Camp, FVector(-1700.f, -1300.f, 0.f), 220.f, 7, -135.f);
		SandbagArc(Kit, Camp, FVector(1700.f, 1300.f, 0.f), 220.f, 7, 45.f);
		Kit.Reserve(P, FVector2D(19.0, 16.0), 0.f, 1.0);
		Kit.Marks.AddRect(P, FVector2D(15.0, 12.0), 0.f, FLinearColor(0.42f, 0.52f, 0.62f));
	}

	/** An army checkpoint across a road: staggered concrete barriers, sandbag posts on both shoulders, a booth. */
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
			SandbagArc(Kit, Frame, FVector(Side * 350.f, Side * (Half + 320.f), 0.f), 200.f, 6, Side > 0.f ? 0.f : 180.f);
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

	/** The evacuation that never got out: trucks and buses left at angles across a road. */
	int32 AbandonedTraffic(FIronveilMapKit& Kit, const TArray<FVector2D>& Spots, int32 Seed)
	{
		FRandomStream Random(Seed);
		int32 Index = 0;
		for (const FVector2D& Near : Spots)
		{
			FVector2D P;
			FVector2D Along;
			double Width = 8.0;
			if (!NearestRoad(Kit.Geography, Near, P, Along, Width))
			{
				continue;
			}
			const FVector2D Across(Along.Y, -Along.X);
			// On the road itself, which is kept clear of everything else, so only the water needs checking.
			const FVector2D Spot = P + Across * Width * Random.FRandRange(0.15, 0.3) * (Index % 2 ? 1.0 : -1.0);
			if (Kit.Geography.IsWater(Spot, 40.f))
			{
				continue;
			}
			const float Yaw = YawAlong(Along) + Random.FRandRange(-32.f, 32.f) + (Random.FRand() < 0.5f ? 180.f : 0.f);
			Vehicle(Kit, Kit.Geography.GroundAt(Spot), Yaw, Random.FRand() < 0.3f, Seed + Index);
			Kit.Reserve(Spot, FVector2D(4.5, 1.6), Yaw, 0.5);
			++Index;
		}
		return Index;
	}

	/** Wooden power poles along every road, every 60 m; the storm left one in five leaning and some down across the verge. */
	int32 PowerLines(FIronveilMapKit& Kit)
	{
		// Far enough apart that a road is not lined with copies of the same pole.
		constexpr double PoleSpacing = 60.0;
		FRandomStream Random(7601);
		int32 Poles = 0;
		for (const FIronveilMapGeography::FRoad& Road : Kit.Geography.GetRoads())
		{
			double Carried = 0.0;
			for (int32 Index = 0; Index + 1 < Road.Points.Num(); ++Index)
			{
				const FVector2D A = Road.Points[Index];
				const FVector2D B = Road.Points[Index + 1];
				const double Length = FVector2D::Distance(A, B);
				const FVector2D Along = (B - A) / FMath::Max(Length, 0.01);
				const FVector2D Across(Along.Y, -Along.X);
				for (double At = PoleSpacing - Carried; At < Length; At += PoleSpacing)
				{
					// Just beyond the strip kept clear along a paved road (ReserveRoads keeps 3 m past its edge), and clear of
					// every other road (on the inside of a bend the road itself comes back close).
					const FVector2D P = A + Along * At + Across * (Road.Width * 0.5 + 4.0);
					if (Kit.Geography.IsWater(P, 40.f) || !Kit.IsFree(P, 0.3) || Kit.Geography.RoadDistance(P) < 3.0 || Kit.NearKeepClear(P, 2.5))
					{
						continue;
					}
					// The storm pushed poles over away from the road, into the fields: never across it. A pole only goes
					// down where there is open ground to lie on.
					const float Roll = Random.FRand();
					float Lean = Roll < 0.08f ? 84.f : (Roll < 0.24f ? Random.FRandRange(14.f, 30.f) : Random.FRandRange(-2.f, 2.f));
					const FVector2D Away = (Across + Along * Random.FRandRange(-0.35, 0.35)).GetSafeNormal();
					if (Lean > 80.f)
					{
						for (const double Out : { 3.0, 6.0, 9.0 })
						{
							const FVector2D Lying = P + Away * Out;
							if (!Kit.IsFree(Lying, 0.5) || Kit.Geography.RoadDistance(Lying) < 2.0 || Kit.Geography.IsWater(Lying, 20.f))
							{
								Lean = 22.f;
							}
						}
					}
					// Never leaning into the clear space before a door or window.
					if (Lean > 5.f && Lean < 80.f && Kit.NearKeepClear(P + Away * (9.2 * FMath::Sin(FMath::DegreesToRadians(Lean))), 1.5))
					{
						Lean = Random.FRandRange(-2.f, 2.f);
					}
					const float Yaw = Lean > 5.f ? YawAlong(Away) : YawAlong(Across) + Random.FRandRange(-20.f, 20.f);
					const FMapFrame Pole(FTransform(FRotator(0.f, Yaw, 0.f).Quaternion() * FQuat(FVector::RightVector, FMath::DegreesToRadians(Lean)), Kit.Geography.GroundAt(P, -20.f)));
					Kit.Box(Pole, EMapSurface::WoodDark, FVector(0.f, 0.f, 460.f), FVector(24.f, 24.f, 920.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
					Kit.Box(Pole, EMapSurface::WoodDark, FVector(0.f, 0.f, 840.f), FVector(14.f, 190.f, 14.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
					for (const float Side : { -80.f, 0.f, 80.f })
					{
						Kit.Box(Pole, EMapSurface::PaintWhite, FVector(0.f, Side, 862.f), FVector(10.f, 10.f, 24.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
					}
					Kit.Reserve(P, FVector2D(0.4, 0.4), 0.f, 0.6);
					++Poles;
				}
				Carried = FMath::Fmod(Carried + Length, PoleSpacing);
			}
		}
		return Poles;
	}

	/** Fishing boats the flood left in the fields, heeled over in the mud. */
	void StrandedBoats(FIronveilMapKit& Kit)
	{
		FRandomStream Random(7701);
		const FVector2D Spots[] = { { 470.0, 1050.0 }, { 1040.0, 1060.0 }, { 975.0, 230.0 }, { 620.0, 280.0 }, { 360.0, 700.0 } };
		for (const FVector2D& Near : Spots)
		{
			for (int32 Attempt = 0; Attempt < 25; ++Attempt)
			{
				const FVector2D P = Near + FVector2D(Random.FRandRange(-25.0, 25.0), Random.FRandRange(-25.0, 25.0));
				const float Yaw = Random.FRandRange(0.f, 360.f);
				if (Kit.Geography.IsWater(P, -40.f) || !Kit.IsFree(P, 8.0) || Kit.Geography.RoadDistance(P) < 4.0)
				{
					continue;
				}
				const FVector2D World = FGeo::ToWorld2D(P);
				const FTransform Boat(FRotator(Random.FRandRange(-4.f, 4.f), Yaw, Random.FRandRange(14.f, 26.f) * (Random.FRand() < 0.5f ? 1.f : -1.f)),
					FVector(World.X, World.Y, Kit.Geography.HeightAt(P) - 50.f), FVector(0.11f, 0.12f, 0.13f));
				Kit.Mesh(EMapMesh::Hull, Boat, EMapCollision::Block, EMapCull::Prop, Kit.Art.Surface(EMapSurface::WoodDark));
				Kit.Reserve(P, FVector2D(7.0, 1.6), Yaw, 1.0);
				Kit.Marks.AddRect(P, FVector2D(6.5, 1.2), 90.f - Yaw, FLinearColor(0.45f, 0.34f, 0.24f));
				break;
			}
		}
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Cover for open ground.

	void RockOutcrop(FIronveilMapKit& Kit, const FVector2D& P, FRandomStream& Random)
	{
		const int32 Rocks = Random.RandRange(2, 4);
		for (int32 Rock = 0; Rock < Rocks; ++Rock)
		{
			const FVector2D Spot = P + FVector2D(Random.FRandRange(-3.0, 3.0), Random.FRandRange(-3.0, 3.0));
			const float Scale = Random.FRandRange(1.1f, 2.1f) * (Rock == 0 ? 1.2f : 1.f);
			Kit.Mesh(EMapMesh::Rock, FTransform(FRotator(Random.FRandRange(-12.f, 12.f), Random.FRandRange(0.f, 360.f), 0.f), Kit.Geography.GroundAt(Spot, -30.f),
				FVector(Scale, Scale, Scale * Random.FRandRange(0.7f, 1.1f))), EMapCollision::Block, EMapCull::Prop);
			Kit.Marks.AddDot(Spot, 1.4f * Scale, RockMark);
		}
		Kit.Reserve(P, FVector2D(4.5, 4.5), 0.f, 1.0);
	}

	/** What is left of a brick boundary wall: two broken runs at a corner, some low enough to vault, rubble at the end. */
	void BrokenWall(FIronveilMapKit& Kit, const FVector2D& P, float Yaw, FRandomStream& Random)
	{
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
	}

	/** A field's brick pump house: a door, a window, a flat roof and sometimes something worth having inside. */
	void PumpHouse(FIronveilMapKit& Kit, const FVector2D& P, float Yaw, FRandomStream& Random)
	{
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
	}

	void Haystacks(FIronveilMapKit& Kit, const FVector2D& P, FRandomStream& Random)
	{
		const int32 Stacks = Random.RandRange(2, 3);
		for (int32 Stack = 0; Stack < Stacks; ++Stack)
		{
			const FVector2D Spot = P + FVector2D(Random.FRandRange(-3.5, 3.5), Random.FRandRange(-3.5, 3.5));
			const float Size = Random.FRandRange(260.f, 340.f);
			Haystack(Kit, Kit.Geography.GroundAt(Spot, -10.f), Size);
			Kit.Marks.AddDot(Spot, Size / 200.f, FLinearColor(0.7f, 0.62f, 0.4f));
		}
		Kit.Reserve(P, FVector2D(5.0, 5.0), 0.f, 0.5);
	}

	/** A tree the storm brought down: the trunk lying in the grass, its root plate standing up, a broken stump. */
	void FallenTree(FIronveilMapKit& Kit, const FVector2D& P, float Yaw, FRandomStream& Random)
	{
		const FMapFrame Frame(Kit.Geography.GroundAt(P, -15.f), Yaw);
		const float Length = Random.FRandRange(900.f, 1300.f);
		const float Girth = Random.FRandRange(70.f, 95.f);
		const FQuat Lying(FVector::RightVector, UE_HALF_PI);
		Kit.Cylinder(EMapSurface::WoodDark, Frame.World(FVector(Length * 0.5f, 0.f, Girth * 0.45f)), Girth, Length, Frame.Rotation(Lying), EMapCollision::Block, EMapCull::Prop);
		Kit.Cylinder(EMapSurface::Earth, Frame.World(FVector(-20.f, 0.f, 120.f)), 300.f, 70.f, Frame.Rotation(Lying), EMapCollision::Block, EMapCull::Prop);
		for (int32 Branch = 0; Branch < 4; ++Branch)
		{
			const float At = Length * Random.FRandRange(0.5f, 0.95f);
			const float Side = Branch % 2 ? 1.f : -1.f;
			Kit.Box(Frame, EMapSurface::WoodDark, FVector(At, Side * 160.f, 70.f), FVector(24.f, 340.f, 24.f), FQuat(FRotator(0.f, Side * Random.FRandRange(20.f, 50.f), Random.FRandRange(-20.f, 20.f))),
				EMapCollision::None, EMapCull::Small);
		}
		Kit.Reserve(P + AlongYaw(Yaw) * Length / 200.0, FVector2D(Length / 200.0 + 1.0, 2.0), Yaw, 0.5);
		Kit.Marks.AddRect(P + AlongYaw(Yaw) * Length / 200.0, FVector2D(Length / 200.0, 0.5), 90.f - Yaw, FLinearColor(0.32f, 0.26f, 0.2f));
	}

	/** A car burnt out at the roadside, wheels and glass gone. */
	void BurntCar(FIronveilMapKit& Kit, const FVector2D& P, float Yaw)
	{
		const FMapFrame Frame(Kit.Geography.GroundAt(P, -8.f), Yaw);
		Kit.Box(Frame, EMapSurface::RustDark, FVector(0.f, 0.f, 70.f), FVector(430.f, 180.f, 90.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::PaintBlack, FVector(-30.f, 0.f, 145.f), FVector(230.f, 165.f, 60.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		for (const FVector2D& Wheel : { FVector2D(-140, -88), FVector2D(140, -88), FVector2D(-140, 88), FVector2D(140, 88) })
		{
			Kit.Cylinder(EMapSurface::PaintBlack, Frame.World(FVector(Wheel.X, Wheel.Y, 25.f)), 60.f, 22.f, Frame.Rotation(FQuat(FVector::ForwardVector, UE_HALF_PI)), EMapCollision::None, EMapCull::Small);
		}
		Kit.Reserve(P, FVector2D(2.4, 1.2), Yaw, 0.8);
		Kit.Marks.AddRect(P, FVector2D(2.2, 0.9), 90.f - Yaw, WreckMark);
	}

	/**
	 * Cover over the open ground, one chance a 46 m square, only where nothing stands within 14 m: outcrops on slopes
	 * and hills, wrecks and sandbags by the roads, broken walls, pump houses, haystacks and fallen trees in the fields.
	 * About half the squares get something, so the fields stay open between pieces.
	 */
	int32 OpenGroundCover(FIronveilMapKit& Kit)
	{
		using IronveilMapLayout::On;
		FRandomStream Random(7801);
		constexpr double Cell = 46.0;
		int32 Pieces = 0;
		for (double Y = Cell * 0.5; Y < FGeo::MapSize; Y += Cell)
		{
			for (double X = Cell * 0.5; X < FGeo::MapSize; X += Cell)
			{
				const FVector2D P(X + Random.FRandRange(-14.0, 14.0), Y + Random.FRandRange(-14.0, 14.0));
				const float Chance = Random.FRand();
				const float Yaw = Random.FRandRange(0.f, 360.f);
				const float Kind = Random.FRand();
				if (Chance > 0.22f || P.X < 30.0 || P.Y < 30.0 || P.X > FGeo::MapSize - 30.0 || P.Y > FGeo::MapSize - 30.0)
				{
					continue;
				}
				if (Kit.Geography.IsWater(P, 80.f) || Kit.Geography.SeaDistance(P) > -25.0 || Kit.Geography.RiverDistance(P) < 12.0 || !Kit.IsFree(P, 14.0))
				{
					continue;
				}
				const double Road = Kit.Geography.RoadDistance(P);
				const float Slope = Kit.Geography.SlopeAt(P);
				const bool bTea = FGeo::RectangleWeight(P, FVector2D(1100.0, 1183.0), FVector2D(95.0, 100.0), 10.0) > 0.5;
				if (Road < 5.0 || Slope > 0.45f)
				{
					continue;
				}
				// Rock on the hillsides and up the eastern upland.
				if (bTea || Slope > 0.1f || Kit.Geography.HeightAt(P) > 2200.f)
				{
					RockOutcrop(Kit, P, Random);
				}
				else if (Road < 30.0)
				{
					if (Kind < 0.5f)
					{
						BurntCar(Kit, P, Yaw);
					}
					else
					{
						BrokenWall(Kit, P, Yaw, Random);
					}
				}
				else if (Kind < 0.3f)
				{
					BrokenWall(Kit, P, Yaw, Random);
				}
				else if (Kind < 0.48f)
				{
					if (!IsOpenGround(Kit, P, Yaw, 2.2, 2.0, 5.0, 0.2f))
					{
						continue;
					}
					PumpHouse(Kit, P, Yaw, Random);
				}
				else if (Kind < 0.66f)
				{
					Haystacks(Kit, P, Random);
				}
				else if (Kind < 0.88f)
				{
					FallenTree(Kit, P, Yaw, Random);
				}
				else
				{
					RockOutcrop(Kit, P, Random);
				}
				++Pieces;
			}
		}
		return Pieces;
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
	const EMapSurface Looks[] = { EMapSurface::Stone, EMapSurface::PlasterCream, EMapSurface::BrickOld, EMapSurface::BrickRed, EMapSurface::PlasterWhite };
	const EMapSurface Look = Looks[Random.RandRange(0, 4)];
	constexpr float T = 25.f;
	// Each wall broken into pieces about 2.5 m wide at uneven heights (a corner standing two floors high, the rest
	// low enough to climb or vault), a quarter of them gone altogether.
	const auto BrokenSide = [&](const FMapFrame& SideFrame, float Length, float Y)
	{
		const int32 Pieces = FMath::Max(2, FMath::RoundToInt(Length / 260.f));
		const float PieceLength = Length / Pieces;
		for (int32 Piece = 0; Piece < Pieces; ++Piece)
		{
			if (Random.FRand() < 0.25f)
			{
				continue;
			}
			const float Height = Random.FRand() < 0.3f ? Random.FRandRange(480.f, 640.f) : Random.FRandRange(70.f, 300.f);
			const float X = -Length * 0.5f + PieceLength * (Piece + 0.5f);
			Kit.Box(SideFrame, Look, FVector(X, Y, Height * 0.5f), FVector(PieceLength + 2.f, T, Height));
			if (Height > 200.f && Random.FRand() < 0.5f)
			{
				Kit.Box(SideFrame, Look, FVector(X + Random.FRandRange(-60.f, 60.f), Y, Height + 40.f), FVector(PieceLength * 0.45f, T, 80.f));
			}
		}
	};
	BrokenSide(Frame, W, -D * 0.5f + T * 0.5f);
	BrokenSide(Frame, W, D * 0.5f - T * 0.5f);
	const FMapFrame Across = Frame.Child(FVector::ZeroVector, 90.f);
	BrokenSide(Across, D - 2.f * T, W * 0.5f - T * 0.5f);
	BrokenSide(Across, D - 2.f * T, -W * 0.5f + T * 0.5f);
	// The floor above came down: a slab sloping from a wall to the ground, and rubble inside and out.
	Kit.Box(Frame, EMapSurface::Concrete, FVector(W * 0.12f, D * 0.05f, 150.f), FVector(W * 0.55f, D * 0.6f, 22.f), FQuat(FRotator(-20.f, 0.f, Random.FRandRange(-6.f, 6.f))));
	Rubble(Kit, Frame, FVector(-W * 0.25f, -D * 0.15f, 0.f), 260.f, Look, Random);
	Rubble(Kit, Frame, FVector(Random.FRandRange(-W, W) * 0.4f, -D * 0.5f - 150.f, 0.f), 220.f, Look, Random);
	Kit.Loot(Frame.World(FVector(-W * 0.3f, D * 0.25f, 0.f)), ELootTier::Medium, Random);
}

void IronveilMapStory::ClockTower(FIronveilMapKit& Kit, const FVector2D& Center)
{
	const FVector Ground = Kit.Geography.GroundAt(Center);
	const FMapFrame Frame(Ground, 0.f);
	Kit.Footprint(Center, FVector2D(4.0, 4.0), 0.f, LandmarkMark);
	Kit.Box(Frame, EMapSurface::BrickOld, FVector(0.f, 0.f, 10.f), FVector(760.f, 760.f, 140.f), FQuat::Identity, EMapCollision::Block, EMapCull::Never);
	Kit.Box(Frame, EMapSurface::BrickRed, FVector(0.f, 0.f, 80.f + 1000.f), FVector(560.f, 560.f, 2000.f), FQuat::Identity, EMapCollision::Block, EMapCull::Never);
	for (const float Band : { 700.f, 1400.f })
	{
		Kit.Box(Frame, EMapSurface::PlasterCream, FVector(0.f, 0.f, Band), FVector(600.f, 600.f, 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
	}
	// The clock stage, its four faces stopped at ten past four, the hour the surge came.
	Kit.Box(Frame, EMapSurface::PlasterCream, FVector(0.f, 0.f, 2330.f), FVector(640.f, 640.f, 500.f), FQuat::Identity, EMapCollision::Block, EMapCull::Never);
	for (int32 Face = 0; Face < 4; ++Face)
	{
		const FQuat Turn(FVector::UpVector, Face * UE_HALF_PI);
		const FVector Out = Turn.RotateVector(FVector(325.f, 0.f, 0.f));
		const FVector Middle = FVector(0.f, 0.f, 2330.f) + Out;
		Kit.Cylinder(EMapSurface::PaintWhite, Frame.World(Middle), 400.f, 10.f, Turn * FQuat(FVector::RightVector, UE_HALF_PI), EMapCollision::None, EMapCull::Never);
		const FVector Front = Out.GetSafeNormal() * 10.f;
		// Hour hand at four (120 degrees round from twelve), minute hand at two (60 degrees).
		for (const TPair<float, float>& Hand : { TPair<float, float>(120.f, 110.f), TPair<float, float>(60.f, 170.f) })
		{
			const float Angle = FMath::DegreesToRadians(Hand.Key);
			const FVector Pointing = Turn.RotateVector(FVector(0.f, FMath::Sin(Angle), FMath::Cos(Angle)));
			Kit.Box(Frame, EMapSurface::PaintBlack, Middle + Front + Pointing * Hand.Value * 0.5f, FVector(16.f, 16.f, Hand.Value), FRotationMatrix::MakeFromZX(Pointing, Out).ToQuat(),
				EMapCollision::None, EMapCull::Building);
		}
	}
	// A stepped roof in weathered copper and a spire.
	for (int32 Step = 0; Step < 4; ++Step)
	{
		const float Size = 680.f - Step * 150.f;
		Kit.Box(Frame, EMapSurface::TinGreen, FVector(0.f, 0.f, 2600.f + Step * 130.f), FVector(Size, Size, 130.f), FQuat::Identity, EMapCollision::Block, EMapCull::Never);
	}
	Kit.Box(Frame, EMapSurface::Metal, FVector(0.f, 0.f, 3300.f), FVector(20.f, 20.f, 420.f), FQuat::Identity, EMapCollision::None, EMapCull::Never);
	// Low planters round the square with gaps between them: cover in the open, and seats.
	FRandomStream Random(7901);
	for (int32 Planter = 0; Planter < 8; ++Planter)
	{
		const float Angle = UE_TWO_PI * (Planter + 0.5f) / 8.f;
		const FVector Spot(FMath::Cos(Angle) * 1300.f, FMath::Sin(Angle) * 1300.f, 0.f);
		const FVector Floor = Kit.Geography.GroundAt(FGeo::FromWorld2D(FVector2D(Frame.World(Spot))));
		Kit.Box(EMapSurface::Concrete, Floor + FVector(0.f, 0.f, 45.f), FVector(380.f, 110.f, 90.f), FQuat(FVector::UpVector, Angle + UE_HALF_PI), EMapCollision::Block, EMapCull::Prop);
		Kit.Box(EMapSurface::Earth, Floor + FVector(0.f, 0.f, 92.f), FVector(350.f, 80.f, 8.f), FQuat(FVector::UpVector, Angle + UE_HALF_PI), EMapCollision::None, EMapCull::Small);
	}
	Kit.Loot(Frame.World(FVector(500.f, 500.f, 0.f)), ELootTier::Good, Random, ELootTheme::Commercial);
}

void IronveilMapStory::Build(FIronveilMapKit& Kit)
{
	StrandedShip(Kit);
	CrashSite(Kit);
	Lighthouse(Kit);
	RadioMast(Kit);
	WaterTower(Kit);
	ReliefCamp(Kit);
	// The army's cordon holds the two bridges to the island, one end each, on the straight just off the deck, and the
	// highway east of the palace.
	Checkpoint(Kit, FVector2D(249.0, 905.0), 7011);
	Checkpoint(Kit, FVector2D(398.0, 598.0), 7012);
	Checkpoint(Kit, FVector2D(845.0, 881.0), 7013);
	// The evacuation's last jam along the highway past the palace, on the south road and toward Old Town.
	int32 Vehicles = AbandonedTraffic(Kit, { { 545.0, 868.0 }, { 625.0, 880.0 }, { 800.0, 888.0 } }, 7020);
	Vehicles += AbandonedTraffic(Kit, { { 545.0, 586.0 }, { 700.0, 587.0 } }, 7030);
	Vehicles += AbandonedTraffic(Kit, { { 950.0, 840.0 }, { 990.0, 820.0 }, { 850.0, 1101.0 } }, 7040);
	StrandedBoats(Kit);
	const int32 Poles = PowerLines(Kit);
	const int32 Cover = OpenGroundCover(Kit);
	UE_LOG(LogIronveilContent, Display, TEXT("Story: the ship, the crash site, four landmarks, three checkpoints, %d abandoned vehicles, %d power poles and %d pieces of cover in the open."),
		Vehicles, Poles, Cover);
}

void IronveilMapStory::AddPlaces(TArray<FIronveilMapPlace>& Places)
{
	struct FEntry { const TCHAR* Name; FVector2D Center; double Radius; };
	const FEntry Entries[] = {
		{ TEXT("Stranded Ship"), StrandedShipSpot, 60.0 },
		{ TEXT("Crash Site"), CrashSiteSpot, 40.0 },
		{ TEXT("Lighthouse"), LighthouseSpot, 40.0 },
		{ TEXT("Radio Hill"), RadioMastSpot, 60.0 },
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
	Out.Add({ TEXT("Landmarks"), TEXT("Clock tower and its planters"), FVector2D(20.0, 20.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { ClockTower(Kit, Center); } });
	Out.Add({ TEXT("Towers and masts"), TEXT("Lighthouse and keeper's house"), FVector2D(24.0, 20.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { Lighthouse(Kit, &Center); } });
	Out.Add({ TEXT("Towers and masts"), TEXT("Radio mast"), FVector2D(18.0, 18.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { RadioMast(Kit, &Center); } });
	Out.Add({ TEXT("Towers and masts"), TEXT("Water tower"), FVector2D(10.0, 10.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { WaterTower(Kit, &Center); } });
	Out.Add({ TEXT("Landmarks"), TEXT("Relief camp"), FVector2D(38.0, 34.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { ReliefCamp(Kit, &Center); } });
	Out.Add({ TEXT("Vehicles, boats and aircraft"), TEXT("Crashed helicopter"), FVector2D(26.0, 16.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { CrashSite(Kit, &Center); } });
	Out.Add({ TEXT("Landmarks"), TEXT("Stranded coaster"), FVector2D(80.0, 40.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { StrandedShip(Kit, &Center); } });
	Out.Add({ TEXT("Buildings"), TEXT("Ruined building"), FVector2D(18.0, 10.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { Ruin(Kit, Center, FaceWalk, 1600.f, 700.f, 6701); } });
	Out.Add({ TEXT("Sheds and huts"), TEXT("Pump house"), FVector2D(6.0, 6.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		FRandomStream Random(6702);
		PumpHouse(Kit, Center, FaceWalk, Random);
	} });
	Out.Add({ TEXT("Vehicles, boats and aircraft"), TEXT("Burnt-out car"), FVector2D(6.0, 3.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { BurntCar(Kit, Center, 0.f); } });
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
	PowerLines(Kit);
	Checkpoint(Kit, Near, 6790);
}
