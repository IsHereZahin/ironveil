#include "IronveilMapAirfieldParts.h"

#include "Algo/BinarySearch.h"
#include "Algo/Reverse.h"
#include "Engine/StaticMesh.h"
#include "IronveilMapGroundDetail.h"
#include "IronveilMapKit.h"
#include "IronveilMapTreeCards.h"
#include "IronveilMeshBuilder.h"
#include "Materials/MaterialInterface.h"

/**
 * The land the airfield lies in: mown grass on the level, meadows with hedges and copses beyond, a rim of low hills with
 * woods on them, and behind it the slice's two ranges of far hills, so that the ground ends in land from the height of the
 * climb too. Low and open under the way in from the east and the way out to the west. The far trees are pictures on cards
 * (IronveilMapTreeCards), one mesh for each eighth of the round.
 */
namespace IronveilMapAirfieldDetail
{
	namespace
	{
		/** The airfield's own level ground (m); past it the land begins to roll. */
		const FBox2D LevelGround(FVector2D(-95.0, -560.0), FVector2D(190.0, 560.0));
		/** The rim of hills, by the distance from the level's middle (m): where it rises, its crest, and where it has fallen away behind. */
		constexpr double RimFoot = 560.0;
		constexpr double RimCrest = 880.0;
		constexpr double RimBack = 930.0;
		constexpr double RimEnd = 1180.0;
		/** There it lies this low (m), over the foot of the far hills, and ends out of sight behind their slopes. */
		constexpr double LandEnd = -7.0;
		constexpr double LandReach = 1350.0;
		/** The far hills' height against Brackenford's own, and how they are turned: lowest in the east, where the transport comes from. */
		constexpr double FarHillScale = 0.7;
		constexpr double FarHillTurn = 117.0;

		/** The rim's crest (m) by compass bearing: low under the way in and the way out, and where the road goes over it. */
		const FVector2D RimCrests[] = { { 0.0, 40.0 }, { 30.0, 30.0 }, { 50.0, 24.0 }, { 62.0, 18.0 }, { 72.0, 9.0 }, { 96.0, 9.0 }, { 110.0, 22.0 }, { 125.0, 32.0 }, { 150.0, 36.0 },
			{ 180.0, 45.0 }, { 204.0, 34.0 }, { 216.0, 17.0 }, { 228.0, 31.0 }, { 246.0, 36.0 }, { 258.0, 26.0 }, { 267.0, 12.0 }, { 284.0, 12.0 }, { 294.0, 28.0 }, { 312.0, 34.0 },
			{ 336.0, 44.0 }, { 360.0, 40.0 } };

		/** Woods on the rim: from one bearing to another, and how near to the airfield they come down (m). */
		struct FWood
		{
			double From;
			double To;
			double Inner;
		};
		const FWood Woods[] = { { -46.0, 20.0, 690.0 }, { 30.0, 54.0, 740.0 }, { 110.0, 148.0, 700.0 }, { 166.0, 206.0, 650.0 }, { 224.0, 256.0, 710.0 }, { 297.0, 314.1, 720.0 } };

		/** A copse: its middle and reach (m), and how much of it is broadleaved. */
		struct FCopse
		{
			FVector2D Middle;
			double Reach;
			double Leafy;
		};
		/** None under the way in, none nearer than 85 m to the way the transport climbs out: closer by, a picture of a tree is seen for one. */
		const FCopse Copses[] = { { { -112.0, -96.0 }, 16.0, 0.25 }, { { -130.0, 26.0 }, 20.0, 0.7 }, { { -86.0, 132.0 }, 14.0, 0.45 }, { { -30.0, -200.0 }, 17.0, 0.35 }, { { -24.0, -306.0 }, 16.0, 0.8 },
			{ { 198.0, -62.0 }, 16.0, 0.3 }, { { 230.0, 72.0 }, 20.0, 0.55 }, { { 186.0, 200.0 }, 14.0, 0.75 }, { { 262.0, -196.0 }, 18.0, 0.2 }, { { 206.0, -430.0 }, 19.0, 0.5 }, { { -64.0, -470.0 }, 20.0, 0.4 },
			{ { 254.0, -560.0 }, 22.0, 0.3 }, { { 252.0, 330.0 }, 20.0, 0.35 }, { { -40.0, 330.0 }, 17.0, 0.6 }, { { -156.0, 262.0 }, 20.0, 0.3 }, { { -250.0, 20.0 }, 22.0, 0.5 } };

		/**
		 * The hedges between the meadows (m), broken here and there, a tree in them now and then. None nearer than 110 m to the
		 * waiting players or to the transport's way out: closer by, two crossed cards are no bush.
		 */
		const TArray<TArray<FVector2D>>& Hedges()
		{
			static const TArray<TArray<FVector2D>> Lines = {
				{ { 206.0, -640.0 }, { 210.0, -440.0 }, { 204.0, -270.0 }, { 212.0, -110.0 } },
				{ { 208.0, -30.0 }, { 204.0, 120.0 }, { 212.0, 300.0 }, { 206.0, 480.0 } },
				{ { 300.0, -700.0 }, { 292.0, -430.0 }, { 306.0, -180.0 }, { 296.0, 60.0 }, { 310.0, 250.0 }, { 300.0, 420.0 } },
				{ { 430.0, -560.0 }, { 440.0, -250.0 }, { 424.0, 40.0 }, { 446.0, 330.0 } },
				{ { 212.0, -110.0 }, { 250.0, -116.0 }, { 302.0, -108.0 }, { 434.0, -116.0 } },
				{ { 212.0, 300.0 }, { 250.0, 292.0 }, { 308.0, 300.0 }, { 444.0, 290.0 } },
				{ { 210.0, -440.0 }, { 250.0, -404.0 }, { 293.0, -426.0 }, { 432.0, -410.0 } },
				{ { 110.0, -612.0 }, { 206.0, -640.0 }, { 300.0, -700.0 } },
				{ { 60.0, -580.0 }, { 10.0, -606.0 }, { -66.0, -640.0 } },
				{ { -40.0, -380.0 }, { -66.0, -520.0 }, { -56.0, -640.0 } },
				{ { -132.0, -160.0 }, { -170.0, -230.0 }, { -150.0, -360.0 }, { -66.0, -420.0 } },
				{ { -172.0, -26.0 }, { -168.0, 100.0 }, { -152.0, 220.0 }, { -166.0, 420.0 } },
				{ { -310.0, -40.0 }, { -306.0, 120.0 }, { -296.0, 330.0 } },
				{ { -168.0, 110.0 }, { -236.0, 122.0 }, { -306.0, 116.0 } },
				{ { -90.0, 330.0 }, { 0.0, 420.0 }, { 20.0, 560.0 } } };
			return Lines;
		}

		/** The road from the apron through the gate and over the hills, and the gravel track round the runway's west end (m). */
		const FVector2D RoadWay[] = { { -30.3, RoadY }, { -46.0, RoadY }, { -62.0, RoadY }, { -96.0, -41.0 }, { -180.0, -70.0 }, { -260.0, -150.0 }, { -330.0, -270.0 }, { -420.0, -380.0 }, { -560.0, -470.0 },
			{ -700.0, -560.0 }, { -850.0, -620.0 }, { -1000.0, -700.0 }, { -1130.0, -790.0 } };
		const FVector2D TrackWay[] = { { -70.0, -42.8 }, { -69.0, -56.0 }, { -68.0, -88.0 }, { -58.0, -103.0 }, { -20.0, -104.0 }, { 30.0, -110.0 }, { 55.0, -140.0 }, { 60.0, -250.0 }, { 57.0, -360.0 },
			{ 60.0, -446.0 }, { 74.0, -468.0 }, { 90.0, -464.0 }, { 92.0, -450.0 } };

		/** Ground worn by feet and wheels: its middle and reach (m), how bare it is and how much gravel lies on it. */
		struct FWorn
		{
			FVector2D Middle;
			double Reach;
			double Earth;
			double Gravel;
		};
		const FWorn WornGround[] = { { { -37.0, -40.0 }, 9.0, 0.5, 0.35 }, { { -57.0, -44.0 }, 8.5, 0.55, 0.3 }, { { -34.0, -19.0 }, 7.0, 0.5, 0.1 }, { { -34.0, -5.0 }, 7.0, 0.45, 0.25 },
			{ { -42.0, 38.0 }, 9.0, 0.45, 0.3 }, { { -7.0, 41.0 }, 7.0, 0.4, 0.2 }, { { 37.0, -58.0 }, 7.5, 0.45, 0.35 }, { { 62.0, -54.0 }, 5.0, 0.35, 0.1 }, { { -68.0, -44.0 }, 8.0, 0.5, 0.45 } };

		/** The trees near enough to be real ones: by the gate, and behind the hangar (m). */
		struct FNearTree
		{
			EMapMesh Kind;
			FVector2D At;
			float Yaw;
			float Scale;
		};
		const FNearTree NearTrees[] = { { EMapMesh::PineOld, { -78.0, -64.0 }, 40.f, 1.f }, { EMapMesh::TallPine2, { -86.0, -57.0 }, 200.f, 1.05f }, { EMapMesh::Birch2, { -76.0, -76.0 }, 110.f, 0.95f },
			{ EMapMesh::TreeRain, { -58.0, 74.0 }, 20.f, 1.05f }, { EMapMesh::Fir2, { -70.0, 82.0 }, 130.f, 1.f }, { EMapMesh::Fir, { -61.0, 89.0 }, 260.f, 0.9f }, { EMapMesh::TreeBroad, { -73.0, 66.0 }, 300.f, 0.95f } };

		double BearingOf(const FVector2D& At)
		{
			const double Degrees = FMath::RadiansToDegrees(FMath::Atan2(At.Y, At.X));
			return Degrees < 0.0 ? Degrees + 360.0 : Degrees;
		}

		/** The rim's crest toward a bearing (m). */
		double RimToward(double Bearing)
		{
			int32 Next = 1;
			while (Next + 1 < UE_ARRAY_COUNT(RimCrests) && RimCrests[Next].X < Bearing)
			{
				++Next;
			}
			return FMath::Lerp(RimCrests[Next - 1].Y, RimCrests[Next].Y, FMath::SmoothStep(RimCrests[Next - 1].X, RimCrests[Next].X, Bearing));
		}

		/** How thickly a place on the rim is wooded, 0 to 1, with a ragged edge. */
		double WoodAt(const FVector2D& At)
		{
			const double Range = At.Size();
			if (Range < RimFoot || Range > RimEnd)
			{
				return 0.0;
			}
			const double Bearing = BearingOf(At);
			const double Ragged = (Patches(At, 120.0, 21) - 0.5) * 2.0;
			double Best = 0.0;
			for (const FWood& Wood : Woods)
			{
				const double Middle = (Wood.From + Wood.To) * 0.5;
				const double Aside = (Wood.To - Wood.From) * 0.5 - FMath::Abs(FMath::FindDeltaAngleDegrees(Middle, Bearing)) + Ragged * 5.0;
				Best = FMath::Max(Best, FMath::Min(FMath::SmoothStep(0.0, 4.0, Aside), FMath::SmoothStep(-25.0, 25.0, Range - Wood.Inner + Ragged * 80.0)));
			}
			return Best;
		}

		/** From here on along an axis (m) the grass is cut this often: finely by the apron, where worn ground shows, coarsely over the hills. */
		struct FCuts
		{
			double From;
			double Step;
		};
		const FCuts CutsNorth[] = { { -LandReach, 50.0 }, { -600.0, 25.0 }, { -100.0, 6.25 }, { -75.0, 3.125 }, { -25.0, 6.25 }, { 125.0, 25.0 }, { 600.0, 50.0 }, { LandReach, 50.0 } };
		const FCuts CutsEast[] = { { -LandReach, 50.0 }, { -600.0, 25.0 }, { -125.0, 6.25 }, { -62.5, 3.125 }, { 62.5, 6.25 }, { 125.0, 25.0 }, { 600.0, 50.0 }, { LandReach, 50.0 } };

		/** Where the grass is cut along an axis (0 is X), the paving's edges among them; none of the others close to those. */
		TArray<double> CutLand(TConstArrayView<FCuts> Steps, TConstArrayView<double> Edges)
		{
			TArray<double> Cuts(Edges);
			for (int32 Part = 1; Part < Steps.Num(); ++Part)
			{
				for (double At = Steps[Part - 1].From; At < Steps[Part].From; At += Steps[Part - 1].Step)
				{
					const double Room = Steps[Part - 1].Step * 0.3;
					if (!Edges.ContainsByPredicate([At, Room](double Edge) { return FMath::Abs(Edge - At) < Room; }))
					{
						Cuts.Add(At);
					}
				}
			}
			Cuts.Add(LandReach);
			Cuts.Sort();
			return Cuts;
		}

		const TArray<double>& LandCuts(int32 Axis)
		{
			const double TaxiY = WayIn().TaxiY;
			static const TArray<double> North = CutLand(CutsNorth, { Apron.Min.X + 1.0, Apron.Max.X - 1.0, RunwayMiddle - RunwayHalf + 1.0, RunwayMiddle + RunwayHalf - 1.0 });
			static const TArray<double> East = CutLand(CutsEast, { 1.0 - RunwayEnd, Apron.Min.Y + 1.0, TaxiY - TaxiHalf + 1.0, TaxiY + TaxiHalf - 1.0, Apron.Max.Y - 1.0, RunwayEnd - 1.0 });
			return Axis == 0 ? North : East;
		}

		/** Whether a cell of the land lies wholly under the paving, and is left out. */
		bool IsUnderPaving(const FVector2D& Middle)
		{
			const bool bRunway = FMath::Abs(Middle.X - RunwayMiddle) < RunwayHalf - 1.0 && FMath::Abs(Middle.Y) < RunwayEnd - 1.0;
			const bool bTaxiway = Middle.X > Apron.Max.X - 1.0 && Middle.X < RunwayMiddle && FMath::Abs(Middle.Y - WayIn().TaxiY) < TaxiHalf - 1.0;
			return bRunway || bTaxiway || Apron.ExpandBy(-1.0).IsInside(Middle);
		}

		/** What the ground is made of, as the terrain's material reads it: bare earth, gravel and the woods' litter over the turf. */
		FLinearColor LandWeights(const FVector2D& At)
		{
			double Earth = 0.0;
			double Gravel = 0.0;
			for (const FWorn& Place : WornGround)
			{
				const double Worn = 1.0 - FMath::SmoothStep(0.3, 1.0, FVector2D::Distance(At, Place.Middle) / Place.Reach + (Patches(At, 7.0, 31) - 0.5) * 0.5);
				Earth = FMath::Max(Earth, Place.Earth * Worn);
				Gravel = FMath::Max(Gravel, Place.Gravel * Worn);
			}
			// Under the trees, and as far on the side away from the sun as their shade would lie: they cast none.
			double Litter = 0.7 * WoodAt(At);
			for (const FCopse& Copse : Copses)
			{
				const FVector2D Shade = Copse.Middle + FVector2D(1.0, 0.0).GetRotated(IronveilMapArt::SunRotation.Yaw) * 5.0;
				Litter = FMath::Max(Litter, 0.8 * (1.0 - FMath::SmoothStep(0.8, 1.3, FVector2D::Distance(At, Shade) / Copse.Reach)));
			}
			return FLinearColor(static_cast<float>(Earth), static_cast<float>(Gravel), static_cast<float>(Litter), 0.f);
		}

		/** How dry its turf is, greener where it is mown inside the fence, and how far it is hidden under the woods' tops. */
		FVector2f LandData(const FVector2D& At)
		{
			const FBox2D Mown(FVector2D(-62.0, -500.0), FVector2D(150.0, 500.0));
			const double Outside = FMath::SmoothStep(0.0, 50.0, FMath::Sqrt(Mown.ComputeSquaredDistanceToPoint(At)));
			const double Dry = FMath::Lerp(0.14, 0.42, Outside) + (Patches(At, 110.0, 41) - 0.5) * FMath::Lerp(0.2, 0.7, Outside);
			return FVector2f(static_cast<float>(FMath::Clamp(Dry, 0.0, 1.0)), static_cast<float>(WoodAt(At)));
		}

		int32 AddLandVertex(FIronveilMeshBuilder& Mesh, int32 Section, const FVector2D& At)
		{
			const FVector Place(At * 100.0, IronveilDeparture::GroundHeight + LandHeight(At) - TurfDrop);
			const int32 Vertex = Mesh.AddVertex(FVector3f(Place), LandNormal(At), LandWeights(At), FVector2f(At / 100.0));
			Mesh.SetTangent(Vertex, FVector3f::ForwardVector);
			Mesh.SetData(Vertex, LandData(At));
			return Vertex;
		}

		/** The grass in five meshes: the airfield's own, and a quarter of the land beyond in each of the others. */
		bool BuildTurf(const IronveilMapArt::FLibrary& Art, TArray<UStaticMesh*>& Out)
		{
			const TArray<double>& CutsX = LandCuts(0);
			const TArray<double>& CutsY = LandCuts(1);
			constexpr int32 Pieces = 5;
			FIronveilMeshBuilder Meshes[Pieces];
			TMap<FIntPoint, int32> Corners[Pieces];
			for (int32 X = 1; X < CutsX.Num(); ++X)
			{
				for (int32 Y = 1; Y < CutsY.Num(); ++Y)
				{
					const FVector2D Middle(FVector2D(CutsX[X - 1] + CutsX[X], CutsY[Y - 1] + CutsY[Y]) * 0.5);
					if (Middle.Size() > LandReach || IsUnderPaving(Middle))
					{
						continue;
					}
					const bool bOwn = Middle.X > -100.0 && Middle.X < 200.0 && FMath::Abs(Middle.Y) < 475.0;
					const int32 Piece = bOwn ? 0 : 1 + (Middle.X > 0.0 ? 1 : 0) + (Middle.Y > 0.0 ? 2 : 0);
					auto Corner = [&](int32 CutX, int32 CutY)
					{
						const FIntPoint Key(CutX, CutY);
						const int32* const Before = Corners[Piece].Find(Key);
						return Before ? *Before : Corners[Piece].Add(Key, AddLandVertex(Meshes[Piece], 0, FVector2D(CutsX[CutX], CutsY[CutY])));
					};
					Meshes[Piece].AddQuad(0, Corner(X - 1, Y - 1), Corner(X, Y - 1), Corner(X, Y), Corner(X - 1, Y), FVector3f::UpVector);
				}
			}
			int32 Triangles = 0;
			for (int32 Piece = 0; Piece < Pieces; ++Piece)
			{
				Triangles += Meshes[Piece].NumTriangles();
				Out.Add(IronveilMeshAssets::SaveStaticMesh(FString(AirfieldRoot) / FString::Printf(TEXT("SM_HA_Land_%d"), Piece), { &Meshes[Piece] }, { 1.f }, { Art.Terrain }, EIronveilMeshCollision::None));
			}
			UE_LOG(LogIronveilContent, Display, TEXT("Airfield: the land has %d triangles."), Triangles);
			return !Out.Contains(nullptr);
		}

		/** A way's corners cut off again and again until it runs smoothly, its two ends kept. */
		TArray<FVector2D> Smoothed(TConstArrayView<FVector2D> Way)
		{
			TArray<FVector2D> Line(Way);
			for (int32 Pass = 0; Pass < 3; ++Pass)
			{
				TArray<FVector2D> Finer = { Line[0] };
				for (int32 Index = 1; Index < Line.Num(); ++Index)
				{
					Finer.Add(FMath::Lerp(Line[Index - 1], Line[Index], 0.25));
					Finer.Add(FMath::Lerp(Line[Index - 1], Line[Index], 0.75));
				}
				Finer.Add(Line.Last());
				Line = MoveTemp(Finer);
			}
			return Line;
		}

		/** Points along a way about Step apart (m), with the direction to its right hand and the distance along it. */
		struct FWayPoint
		{
			FVector2D At;
			FVector2D Right;
			double Along;
		};
		TArray<FWayPoint> PointsAlong(TConstArrayView<FVector2D> Way, double Step)
		{
			const TArray<FVector2D> Line = Smoothed(Way);
			double Length = 0.0;
			for (int32 Index = 1; Index < Line.Num(); ++Index)
			{
				Length += FVector2D::Distance(Line[Index - 1], Line[Index]);
			}
			const int32 Steps = FMath::CeilToInt32(Length / Step);
			TArray<FWayPoint> Points;
			int32 Index = 1;
			double Passed = 0.0;
			for (int32 Point = 0; Point <= Steps; ++Point)
			{
				const double Along = Length * Point / Steps;
				while (Index + 1 < Line.Num() && Passed + FVector2D::Distance(Line[Index - 1], Line[Index]) < Along)
				{
					Passed += FVector2D::Distance(Line[Index - 1], Line[Index]);
					++Index;
				}
				const FVector2D Piece = Line[Index] - Line[Index - 1];
				const FVector2D Ahead = Piece.GetSafeNormal();
				Points.Add({ Line[Index - 1] + Ahead * FMath::Min(Along - Passed, Piece.Size()), FVector2D(-Ahead.Y, Ahead.X), Along });
			}
			// Across a bend the direction is the mean of the pieces before and after it, or the inner edge would fold.
			TArray<FWayPoint> Turning = Points;
			for (int32 Point = 1; Point + 1 < Points.Num(); ++Point)
			{
				Turning[Point].Right = (Points[Point - 1].Right + Points[Point].Right + Points[Point + 1].Right).GetSafeNormal();
			}
			return Turning;
		}

		/** The highest grass (cm over the flat ground) within Reach metres of a place: what lies on the coarse land must clear its folds. */
		double HighestLand(const FVector2D& At, double Reach)
		{
			double Highest = DrawnLand(At);
			for (int32 Around = 0; Around < 8; ++Around)
			{
				Highest = FMath::Max(Highest, DrawnLand(At + FVector2D(Reach, 0.0).GetRotated(Around * 45.0)));
			}
			return Highest;
		}

		enum ERoadSection : int32
		{
			RoadTarmac,
			RoadGround,
			RoadSectionCount
		};

		/** How high the road lies (cm over the flat ground): level with the apron, and on a low bank over the rolling land. */
		double RoadLevel(const FVector2D& At)
		{
			const double Bank = 9.0 * FMath::SmoothStep(-LevelGround.Min.X, -LevelGround.Min.X + 40.0, -At.X);
			// Its first row lies a hair under the slabs it runs out from, so that no gap shows between them.
			return HighestLand(At, RoadHalf + 0.6) + Bank - (At.X > Apron.Min.X - 0.4 ? 0.5 : 0.0);
		}

		/** The country road in the slice's asphalt, plain and unmarked, with its gravel. */
		void AddRoad(FIronveilMeshBuilder& Mesh)
		{
			const TArray<FWayPoint> Way = PointsAlong(RoadWay, 5.0);
			constexpr double Rim = 0.05;
			constexpr double Columns[] = { -RoadHalf - Rim, 0.0, RoadHalf + Rim };
			TArray<int32> Vertices;
			for (const FWayPoint& Point : Way)
			{
				const double Level = RoadLevel(Point.At);
				for (const double Across : Columns)
				{
					const FVector2D At = Point.At + Point.Right * Across;
					const int32 Vertex = Mesh.AddVertex(FVector3f(FVector(At * 100.0, IronveilDeparture::GroundHeight + Level)), LandNormal(Point.At), FLinearColor(0.f, 0.f, 0.f, 0.f),
						FVector2f(static_cast<float>(Across), static_cast<float>(Point.Along)));
					Mesh.SetTangent(Vertex, FVector3f::ForwardVector);
					// How far out from its edge, and far from any mouth, where its material would paint a stop line and an arrow.
					Mesh.SetData(Vertex, FVector2f(static_cast<float>(FMath::Abs(Across) - RoadHalf), 60.f));
					Vertices.Add(Vertex);
				}
			}
			constexpr int32 NumColumns = UE_ARRAY_COUNT(Columns);
			for (int32 Point = 1; Point < Way.Num(); ++Point)
			{
				for (int32 Column = 1; Column < NumColumns; ++Column)
				{
					const int32 Here = Point * NumColumns + Column;
					Mesh.AddQuad(RoadTarmac, Vertices[Here - NumColumns - 1], Vertices[Here - NumColumns], Vertices[Here], Vertices[Here - 1], FVector3f::UpVector);
				}
			}
			// Its two edges, each with the grass to the left hand: the one gone along outward, the other back. The first point of the
			// one and the last of the other lie on the apron's edge and give the corner there the same mitre as the apron's gravel has.
			for (const double Side : { 1.0, -1.0 })
			{
				const FVector2D Corner(Apron.Min.X - PavingRim, RoadY + Side * RoadHalf);
				TArray<FVector2D> Edge = { Corner + FVector2D(0.0, Side * 10.0), Corner };
				for (int32 Point = 1; Point < Way.Num(); ++Point)
				{
					Edge.Add(Way[Point].At - Way[Point].Right * Side * RoadHalf);
				}
				if (Side < 0.0)
				{
					Algo::Reverse(Edge);
				}
				AddVerge(Mesh, RoadGround, VergeAlong(Edge, 6.0), 0.6, [&Way](const FVector2D& At)
				{
					// As high as the road's middle is beside it.
					const FWayPoint* Nearest = &Way[0];
					for (const FWayPoint& Point : Way)
					{
						Nearest = FVector2D::DistSquared(Point.At, At) < FVector2D::DistSquared(Nearest->At, At) ? &Point : Nearest;
					}
					return RoadLevel(Nearest->At);
				});
			}
		}

		/** A gravel track of two ruts with grass between them, let into the turf. */
		void AddTrack(FIronveilMeshBuilder& Mesh)
		{
			/** Across the track (m), its height over the flat ground (cm), and how much gravel and bare earth lies there. */
			struct FColumn
			{
				double Across;
				double Up;
				float Gravel;
				float Earth;
			};
			const FColumn Columns[] = { { -2.2, -10.0, 0.f, 0.f }, { -1.5, -4.0, 0.2f, 0.3f }, { -0.95, -5.0, 0.85f, 0.6f }, { -0.4, -4.0, 0.25f, 0.35f }, { 0.4, -3.5, 0.2f, 0.3f }, { 0.95, -5.0, 0.85f, 0.6f },
				{ 1.5, -4.0, 0.2f, 0.3f }, { 2.2, -10.0, 0.f, 0.f } };
			constexpr int32 NumColumns = UE_ARRAY_COUNT(Columns);
			const TArray<FWayPoint> Way = PointsAlong(TrackWay, 5.0);
			TArray<int32> Vertices;
			for (const FWayPoint& Point : Way)
			{
				for (const FColumn& Column : Columns)
				{
					const FVector2D At = Point.At + Point.Right * Column.Across;
					const float Left = static_cast<float>(0.75 + 0.5 * Patches(At, 6.0, 51));
					const int32 Vertex = Mesh.AddVertex(FVector3f(FVector(At * 100.0, IronveilDeparture::GroundHeight + Column.Up)), FVector3f::UpVector,
						FLinearColor(FMath::Min(Column.Earth * Left, 1.f), FMath::Min(Column.Gravel * Left, 1.f), 0.f, 0.f), FVector2f(At / 100.0));
					Mesh.SetTangent(Vertex, FVector3f::ForwardVector);
					Mesh.SetData(Vertex, LandData(At));
					Vertices.Add(Vertex);
				}
			}
			for (int32 Point = 1; Point < Way.Num(); ++Point)
			{
				for (int32 Column = 1; Column < NumColumns; ++Column)
				{
					const int32 Here = Point * NumColumns + Column;
					Mesh.AddQuad(RoadGround, Vertices[Here - NumColumns - 1], Vertices[Here - NumColumns], Vertices[Here], Vertices[Here - 1], FVector3f::UpVector);
				}
			}
		}

		UStaticMesh* BuildRoadAndTrack(const IronveilMapArt::FLibrary& Art)
		{
			UMaterialInterface* const Tarmac = LoadSaved<UMaterialInterface>(FString(IronveilMapArt::SliceArtRoot) / TEXT("M_SL_Road"));
			if (!Tarmac)
			{
				return nullptr;
			}
			FIronveilMeshBuilder Mesh(RoadSectionCount);
			AddRoad(Mesh);
			AddTrack(Mesh);
			return IronveilMeshAssets::SaveStaticMesh(FString(AirfieldRoot) / TEXT("SM_HA_Road"), { &Mesh }, { 1.f }, { Tarmac, Art.Terrain }, EIronveilMeshCollision::None, FIronveilMeshCollisionShapes(), -1, true);
		}

		// ---------------------------------------------------------------------------------------------------------------
		// Trees.

		using FCell = IronveilMapTreeCards::FCell;

		/** They cast no shadow and none falls on them: their feet are painted dark instead, as the slice's are. */
		constexpr float FootShade = 0.4f;
		/** How the trees' pictures lie in the slice's atlas (IronveilMapConifers): texels, each picture inside a margin. */
		constexpr float AtlasSize = 2048.f;
		constexpr int32 AtlasMargin = 6;
		constexpr int32 AtlasLeafyLeft = 1024;
		constexpr int32 AtlasLastRow = 1536;
		constexpr int32 AtlasCell = 256;
		/** A stand's picture: so far to each side and so high (cm). */
		constexpr float StandHalf = 2200.f;
		constexpr float StandHeight = 1750.f;

		/** The pictures of trees the slice last saved. */
		struct FPictures
		{
			UMaterialInterface* Material = nullptr;
			/** Each conifer's two crossed cards, as its own last level has them. */
			TArray<FIronveilMeshBuilder> Conifers;
			TArray<FCell> Broadleaves;
			/** Some 40 m of wood each: two of conifers, two with broadleaves among them. */
			TArray<FCell> Stands;
		};
		constexpr int32 ConiferCardLevel = 3;
		constexpr int32 ConiferCardSection = 2;

		FCell PictureAt(int32 Left, int32 Top, int32 Wide, float HalfWidth, float Foot, float Height)
		{
			FCell Cell;
			Cell.UV = FBox2f(FVector2f(Left + AtlasMargin, Top + AtlasMargin) / AtlasSize, FVector2f(Left + Wide - AtlasMargin, Top + AtlasCell - AtlasMargin) / AtlasSize);
			Cell.HalfWidth = HalfWidth;
			Cell.Foot = Foot;
			Cell.Top = Height;
			for (FVector2f& Reach : Cell.Reach)
			{
				Reach = FVector2f(HalfWidth, HalfWidth);
			}
			return Cell;
		}

		bool LoadPictures(const IronveilMapArt::FLibrary& Art, FPictures& Out)
		{
			Out.Material = LoadSaved<UMaterialInterface>(FString(IronveilMapArt::SliceArtRoot) / TEXT("M_BD_TreeCards"));
			for (const EMapMesh Kind : { EMapMesh::Fir, EMapMesh::Fir2, EMapMesh::Fir3, EMapMesh::FirThin, EMapMesh::TallPine2, EMapMesh::PineOld })
			{
				FIronveilMeshBuilder Cards;
				if (!IronveilMapTreeCards::ReadMesh(Art.Mesh(Kind), Cards, ConiferCardLevel) || Cards.GetSectionIndices(ConiferCardSection).IsEmpty())
				{
					UE_LOG(LogIronveilContent, Error, TEXT("Airfield: a conifer's far level could not be read."));
					return false;
				}
				Out.Conifers.Add(MoveTemp(Cards));
			}
			// The maple, the great oak, the birch and the oak, in the atlas's order.
			int32 Left = AtlasLeafyLeft;
			for (const EMapMesh Kind : { EMapMesh::TreeBroad, EMapMesh::Banyan, EMapMesh::Birch2, EMapMesh::TreeRain })
			{
				const FBox Box = Art.Mesh(Kind)->GetBoundingBox();
				Out.Broadleaves.Add(PictureAt(Left, AtlasLastRow, AtlasCell, static_cast<float>(FMath::Max(-Box.Min.X, Box.Max.X)), -20.f, static_cast<float>(Box.Max.Z)));
				Left += AtlasCell;
			}
			for (int32 Stand = 0; Stand < 4; ++Stand)
			{
				Out.Stands.Add(PictureAt(Stand % 2 * 2 * AtlasCell, AtlasLastRow + Stand / 2 * AtlasCell, 2 * AtlasCell, StandHalf, 0.f, StandHeight));
			}
			return Out.Material != nullptr;
		}

		/** The far trees as they are gathered: one mesh for each eighth of the round, as a view sees two or three of them. */
		struct FFarTrees
		{
			static constexpr int32 Sectors = 8;
			const FPictures& Pictures;
			FIronveilMeshBuilder Meshes[Sectors];
			FRandomStream Random{ 4099 };

			explicit FFarTrees(const FPictures& InPictures) : Pictures(InPictures) {}

			FIronveilMeshBuilder& MeshAt(const FVector2D& At) { return Meshes[FMath::Min(static_cast<int32>(BearingOf(At) / 360.0 * Sectors), Sectors - 1)]; }
			/** A place on the grass (cm), sunk so that nothing stands on air where the land is cut coarsely. */
			FVector3f FootAt(const FVector2D& At, double Sunk) const { return FVector3f(FVector(At * 100.0, IronveilDeparture::GroundHeight + DrawnLand(At) - TurfDrop - Sunk)); }
			FLinearColor Shade(float Least)
			{
				const float Light = Random.FRandRange(Least, 1.f);
				const float Warm = Random.FRandRange(-0.05f, 0.05f);
				return FLinearColor(Light * (1.f + Warm), Light, Light * (1.f - Warm));
			}

			void Conifer(const FVector2D& At, float Scale)
			{
				const FIronveilMeshBuilder& Cards = Pictures.Conifers[Random.RandRange(0, Pictures.Conifers.Num() - 1)];
				const FTransform3f Place(FQuat4f(FVector3f::UpVector, Random.FRandRange(0.f, 2.f * UE_PI)), FootAt(At, 40.0), FVector3f(Scale * Random.FRandRange(0.85f, 1.25f), Scale, Scale));
				const FLinearColor Tint = Shade(0.8f);
				const float Top = Cards.GetBounds().Max.Z;
				FIronveilMeshBuilder& Mesh = MeshAt(At);
				TMap<int32, int32> Known;
				auto Corner = [&](int32 Index)
				{
					if (const int32* const Before = Known.Find(Index))
					{
						return *Before;
					}
					const FIronveilMeshBuilder::FVertex& Vertex = Cards.GetVertices()[Index];
					const FLinearColor Lit = Tint * (1.f - FootShade * (1.f - FMath::Clamp(Vertex.Position.Z / Top, 0.f, 1.f)));
					const int32 Added = Mesh.AddVertex(Place.TransformPosition(Vertex.Position), Place.GetRotation().RotateVector(Vertex.Normal), FLinearColor(Lit.R, Lit.G, Lit.B, 0.f), Vertex.UV);
					Mesh.SetTangent(Added, Place.GetRotation().RotateVector(Vertex.Tangent), Vertex.BinormalSign);
					return Known.Add(Index, Added);
				};
				const TArray<int32>& Corners = Cards.GetSectionIndices(ConiferCardSection);
				for (int32 First = 0; First + 2 < Corners.Num(); First += 3)
				{
					const int32 A = Corner(Corners[First]);
					const int32 B = Corner(Corners[First + 1]);
					const int32 C = Corner(Corners[First + 2]);
					// A copy: the vertices may move as others are added.
					const FVector3f Facing = Mesh.GetVertices()[A].Normal;
					Mesh.AddTriangle(0, A, B, C, Facing);
				}
			}

			/** A broadleaf on two crossed cards: a tree, or, low and wide and sunk to its crown, a bush. */
			void Broadleaf(const FVector2D& At, float Scale, bool bBush)
			{
				const FCell& Picture = Pictures.Broadleaves[Random.RandRange(0, Pictures.Broadleaves.Num() - 1)];
				const FVector3f Foot = FootAt(At, bBush ? 340.0 * Scale : 40.0);
				const float Yaw = Random.FRandRange(0.f, UE_PI);
				const bool bMirror = Random.FRand() < 0.5f;
				const FLinearColor Tint = Shade(0.8f);
				const float Wide = bBush ? 2.2f : 1.f;
				IronveilMapTreeCards::AddCard(MeshAt(At), 0, Picture, Foot, Yaw, Scale, bMirror, Tint, 0.f, Wide, FootShade);
				IronveilMapTreeCards::AddCard(MeshAt(At), 0, Picture, Foot, Yaw + UE_HALF_PI, Scale, !bMirror, Tint, 0.f, Wide, FootShade);
			}

			/** Trees spread evenly over it, the smaller ones and the broadleaves toward its edge, with bushes round their feet. */
			void AddCopse(const FCopse& Copse)
			{
				const int32 Trees = FMath::RoundToInt32(UE_DOUBLE_PI * FMath::Square(Copse.Reach) / 27.0);
				for (int32 Tree = 0; Tree < Trees; ++Tree)
				{
					const double Out = FMath::Sqrt((Tree + 0.5) / Trees);
					const double Angle = Tree * 2.39996 + Random.FRandRange(-0.35, 0.35);
					const double Reach = Copse.Reach * Out * (0.8 + 0.4 * Patches(FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * 2.0 + Copse.Middle, 1.0, 61));
					const FVector2D At = Copse.Middle + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Reach;
					const float Scale = static_cast<float>(FMath::Lerp(1.12, 0.82, Out)) * Random.FRandRange(0.9f, 1.1f);
					if (Random.FRand() < Copse.Leafy * (0.6 + 0.6 * Out))
					{
						Broadleaf(At, Scale, false);
					}
					else
					{
						Conifer(At, Scale);
					}
				}
				const int32 Bushes = FMath::RoundToInt32(2.0 * UE_DOUBLE_PI * Copse.Reach / 3.6);
				for (int32 Bush = 0; Bush < Bushes; ++Bush)
				{
					const double Angle = (Bush + Random.FRandRange(-0.3, 0.3)) * 2.0 * UE_DOUBLE_PI / Bushes;
					Broadleaf(Copse.Middle + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Copse.Reach * Random.FRandRange(0.8, 1.02), Random.FRandRange(0.22f, 0.36f), true);
				}
			}

			void AddHedge(const TArray<FVector2D>& Line)
			{
				for (const FWayPoint& Point : PointsAlong(Line, 3.0))
				{
					const FVector2D At = Point.At + FVector2D(Random.FRandRange(-1.0, 1.0), Random.FRandRange(-1.0, 1.0));
					if (Patches(At, 34.0, 63) < 0.3 || WoodAt(At) > 0.3)
					{
						continue;
					}
					// None tall under the way in and the way out.
					const bool bTree = Random.FRand() < 0.05f && FMath::Abs(At.X - RunwayMiddle) > 70.0;
					Broadleaf(At, bTree ? Random.FRandRange(0.75f, 1.1f) : Random.FRandRange(0.22f, 0.4f), !bTree);
				}
			}

			/** The rim's woods, whole stands on one card each, in rows that close behind one another. */
			void AddWoods()
			{
				for (double Out = 640.0; Out < RimBack + 30.0; Out += 18.0)
				{
					const double Turn = 27.0 / Out;
					for (double Angle = Random.FRandRange(0.0, Turn); Angle < 2.0 * UE_DOUBLE_PI; Angle += Turn * Random.FRandRange(0.8, 1.2))
					{
						const FVector2D At = FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * (Out + Random.FRandRange(-7.0, 7.0));
						const double Wood = WoodAt(At);
						if (Wood <= 0.15 || Random.FRand() > Wood)
						{
							continue;
						}
						// The card's right as it is seen from the airfield, and how the ground climbs along it.
						const FVector2D Right(-FMath::Sin(Angle), FMath::Cos(Angle));
						const float Climb = static_cast<float>((LandHeight(At + Right * 15.0) - LandHeight(At - Right * 15.0)) / 3000.0);
						const bool bAutumn = Patches(At, 140.0, 65) > 0.52;
						IronveilMapTreeCards::AddCard(MeshAt(At), 0, Pictures.Stands[(bAutumn ? 2 : 0) + Random.RandRange(0, 1)], FootAt(At, 120.0), static_cast<float>(Angle) + UE_HALF_PI + Random.FRandRange(-0.15f, 0.15f),
							Random.FRandRange(0.9f, 1.25f), Random.FRand() < 0.5f, Shade(0.8f), Climb, 1.f, FootShade);
					}
				}
			}
		};

		bool AddFarTrees(FIronveilMapKit& Kit)
		{
			FPictures Pictures;
			if (!LoadPictures(Kit.Art, Pictures))
			{
				return false;
			}
			FFarTrees Trees(Pictures);
			for (const FCopse& Copse : Copses)
			{
				Trees.AddCopse(Copse);
			}
			for (const TArray<FVector2D>& Hedge : Hedges())
			{
				Trees.AddHedge(Hedge);
			}
			Trees.AddWoods();
			int32 Triangles = 0;
			for (int32 Sector = 0; Sector < FFarTrees::Sectors; ++Sector)
			{
				Triangles += Trees.Meshes[Sector].NumTriangles();
				UStaticMesh* const Saved = IronveilMeshAssets::SaveStaticMesh(FString(AirfieldRoot) / FString::Printf(TEXT("SM_HA_Trees_%d"), Sector), { &Trees.Meshes[Sector] }, { 1.f }, { Pictures.Material }, EIronveilMeshCollision::None);
				if (!Saved)
				{
					return false;
				}
				Kit.Clump(Saved, FTransform::Identity, EMapCull::Never, false);
			}
			UE_LOG(LogIronveilContent, Display, TEXT("Airfield: the far trees have %d triangles in %d meshes."), Triangles, FFarTrees::Sectors);
			return true;
		}

		/** Brackenford's own two ranges of far hills once more, lower and turned another way. */
		bool AddFarHills(FIronveilMapKit& Kit)
		{
			const FTransform Place(FRotator(0.0, FarHillTurn, 0.0), FVector(0.0, 0.0, IronveilDeparture::GroundHeight), FVector(1.0, 1.0, FarHillScale));
			for (int32 Range = 0; Range < 2; ++Range)
			{
				for (int32 Sector = 0; Sector < 8; ++Sector)
				{
					UStaticMesh* const Hills = LoadSaved<UStaticMesh>(FString::Printf(TEXT("/Game/Maps/Slice/FarTrees/SM_SL_BackHills_%d%d"), Range, Sector));
					if (!Hills)
					{
						return false;
					}
					Kit.Clump(Hills, Place, EMapCull::Never, false);
				}
			}
			return true;
		}
	}

	double Patches(const FVector2D& At, double Size, int32 Seed)
	{
		return IronveilMapGroundDetail::Noise(At / Size, Seed);
	}

	double LandHeight(const FVector2D& At)
	{
		const double Outside = FMath::Sqrt(LevelGround.ComputeSquaredDistanceToPoint(At));
		if (Outside <= 0.0)
		{
			return 0.0;
		}
		const double Range = At.Size();
		const double Falls = FMath::SmoothStep(RimBack, RimEnd, Range);
		const double Rolls = FMath::SmoothStep(0.0, 160.0, Outside) * ((Patches(At, 420.0, 11) - 0.5) * 11.0 + (Patches(At, 170.0, 12) - 0.5) * 4.5);
		const double Rim = FMath::SmoothStep(RimFoot, RimCrest, Range) * RimToward(BearingOf(At)) * (0.82 + 0.36 * Patches(At, 230.0, 13));
		return FMath::Lerp(Rolls + Rim, LandEnd, Falls) * 100.0;
	}

	FVector3f LandNormal(const FVector2D& At)
	{
		constexpr double Step = 4.0;
		const double Up = (LandHeight(At + FVector2D(Step, 0.0)) - LandHeight(At - FVector2D(Step, 0.0))) / (Step * 200.0);
		const double Across = (LandHeight(At + FVector2D(0.0, Step)) - LandHeight(At - FVector2D(0.0, Step))) / (Step * 200.0);
		return FVector3f(FVector(-Up, -Across, 1.0).GetSafeNormal());
	}

	double DrawnLand(const FVector2D& At)
	{
		FVector2D Low;
		FVector2D High;
		for (int32 Axis = 0; Axis < 2; ++Axis)
		{
			const TArray<double>& Cuts = LandCuts(Axis);
			const int32 Next = FMath::Clamp(Algo::UpperBound(Cuts, At[Axis]), 1, Cuts.Num() - 1);
			Low[Axis] = Cuts[Next - 1];
			High[Axis] = Cuts[Next];
		}
		const FVector2D Share = (At - Low) / (High - Low);
		const double A = LandHeight(Low);
		const double C = LandHeight(High);
		// Each cell is two triangles, parted along the line between these two corners (FIronveilMeshBuilder::AddQuad).
		if (Share.X >= Share.Y)
		{
			const double B = LandHeight(FVector2D(High.X, Low.Y));
			return A + (B - A) * Share.X + (C - B) * Share.Y;
		}
		const double D = LandHeight(FVector2D(Low.X, High.Y));
		return A + (D - A) * Share.Y + (C - D) * Share.X;
	}

	bool BuildLand(const IronveilMapArt::FLibrary& Art, TArray<UStaticMesh*>& Out)
	{
		const bool bTurf = BuildTurf(Art, Out);
		Out.Add(BuildRoadAndTrack(Art));
		return bTurf && Out.Last();
	}

	bool AddLand(FIronveilMapKit& Kit)
	{
		for (const FNearTree& Tree : NearTrees)
		{
			const FVector Foot(Tree.At * 100.0, IronveilDeparture::GroundHeight - TurfDrop - 4.0);
			Kit.Mesh(Tree.Kind, FTransform(FRotator(0.0, Tree.Yaw, 0.0), Foot, FVector(Tree.Scale)), EMapCollision::None, EMapCull::Tree);
		}
		return AddFarTrees(Kit) && AddFarHills(Kit);
	}
}
