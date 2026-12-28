#include "IronveilMapSlice.h"

#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapBarriers.h"
#include "IronveilMapBunker.h"
#include "IronveilMapConifers.h"
#include "IronveilMapFoliage.h"
#include "IronveilMapGround.h"
#include "IronveilMapGroundPlots.h"
#include "IronveilMapHouseParts.h"
#include "IronveilMapFarmland.h"
#include "IronveilMapHamlet.h"
#include "IronveilMapHouses.h"
#include "IronveilMapKit.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMapPhotos.h"
#include "IronveilMapPlotFences.h"
#include "IronveilMapProps.h"
#include "IronveilMapRooms.h"
#include "IronveilMapScans.h"
#include "IronveilMapStripLand.h"
#include "IronveilMeshBuilder.h"

#include "Algo/AnyOf.h"
#include "Algo/Count.h"
#include "Algo/Find.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Misc/Paths.h"
#include "World/IronveilMapInfo.h"

// Helpers in a named namespace: the editor module builds in unity mode, where the map's other files keep helpers of the
// same names in their anonymous namespaces.
namespace IronveilMapSliceDetail
{
	using FGeo = FIronveilMapGeography;
	using FRoad = FGeo::FRoad;
	using namespace IronveilMapBuild;

	/** Smooth value noise in 0..1 over integer cells of P, one lattice per Seed. */
	double Noise(const FVector2D& P, int32 Seed)
	{
		auto Hash = [Seed](int32 X, int32 Y)
		{
			uint32 H = static_cast<uint32>(X) * 374761393u + static_cast<uint32>(Y) * 668265263u + static_cast<uint32>(Seed) * 2246822519u;
			H = (H ^ (H >> 13)) * 1274126177u;
			return static_cast<double>((H ^ (H >> 16)) & 0xFFFFFFu) / static_cast<double>(0xFFFFFF);
		};
		const int32 X = FMath::FloorToInt(P.X);
		const int32 Y = FMath::FloorToInt(P.Y);
		const double FX = P.X - X;
		const double FY = P.Y - Y;
		const double SX = FX * FX * (3.0 - 2.0 * FX);
		const double SY = FY * FY * (3.0 - 2.0 * FY);
		return FMath::Lerp(FMath::Lerp(Hash(X, Y), Hash(X + 1, Y), SX), FMath::Lerp(Hash(X, Y + 1), Hash(X + 1, Y + 1), SX), SY);
	}

	/** P turned by Degrees about the origin: a noise read through it has no rows along the map's axes. */
	FVector2D Turned(const FVector2D& P, double Degrees)
	{
		const double Radians = FMath::DegreesToRadians(Degrees);
		return FVector2D(P.X * FMath::Cos(Radians) - P.Y * FMath::Sin(Radians), P.X * FMath::Sin(Radians) + P.Y * FMath::Cos(Radians));
	}

	/** The way up the valley side: north-north-east, towards the wood edge. */
	const FVector2D Uphill = FVector2D(0.55, 0.835).GetSafeNormal();

	/**
	 * The land (cm): the valley side rising about 4 m in 100 m to the north-north-east, more steeply up to the wood edge;
	 * a bank where the country road cuts across the slope east of the shop; swells and a little unevenness underfoot; and
	 * beyond the playable square hills that close the view on every side and fade into the haze.
	 */
	double Relief(const FVector2D& P)
	{
		const FVector2D D = P - IronveilMapSlice::Center;
		const double Along = FVector2D::DotProduct(D, Uphill);
		double Height = 1200.0 + 4.0 * Along + 600.0 * FMath::SmoothStep(55.0, 150.0, Along);
		Height += 120.0 * FMath::SmoothStep(719.0, 731.0, P.Y) * FMath::SmoothStep(770.0, 790.0, P.X) * (1.0 - FMath::SmoothStep(880.0, 920.0, P.X));
		Height += 150.0 * (Noise(P / 70.0, 1) - 0.5) + 35.0 * (Noise(P / 17.0, 2) - 0.5);
		// Two swells out in the open, about 2 m high and 25 m across, well clear of the roads and the buildings (slice
		// review 11, 2026-12-22: the ground read flat everywhere; at 1 m and 15 m across they showed in no view, round 12).
		// A third, in the kitchen ground, lay on the slope like a tipped heap (gate 3, 2026-12-25).
		for (const FVector3d& Mound : { FVector3d(838.0, 747.0, 170.0), FVector3d(868.0, 699.0, 220.0) })
		{
			Height += Mound.Z * FMath::Exp(-FVector2D::DistSquared(P, FVector2D(Mound.X, Mound.Y)) / (2.0 * 8.5 * 8.5));
		}
		const double Out = D.Size();
		Height += FMath::SmoothStep(170.0, 520.0, Out) * (1800.0 + 2200.0 * Noise(P / 260.0, 3));
		Height += FMath::SmoothStep(450.0, 1100.0, Out) * 4500.0 * Noise(P / 420.0, 4);
		return Height;
	}

	// The layout (map metres). The country road runs east and west across the valley side, bending gently through the
	// hamlet; RoadY is its line at the junction.
	constexpr double RoadY = 715.0;
	constexpr double RoadWidth = 6.5;
	constexpr double SideRoadX = 745.0;
	constexpr double SideRoadWidth = 5.5;
	constexpr double SideRoadEnd = 752.0;
	/**
	 * The shop with the flat over it, on the junction's north-east corner, its front to the country road across a 6 m
	 * forecourt (its landing, paved on to the road).
	 */
	const FVector2D ShopCenter(761.0, 730.5);
	constexpr float ShopWidth = 1000.f;
	constexpr float ShopDepth = 1200.f;
	/** The farmhouse's plot on the north-west corner: walled on the roads' sides, fenced behind. */
	const FBox2D FarmPlot(FVector2D(712.0, 722.5), FVector2D(740.0, 752.0));
	const FVector2D FarmhouseCenter(724.0, 741.0);
	const FVector2D TowerCenter(816.0, 776.0);
	/** The allotment west of the farm: a greenhouse tunnel in a fenced plot. */
	const FBox2D Allotment(FVector2D(692.0, 726.0), FVector2D(707.0, 750.0));
	/** The Quonset store behind the shop, between the side road and the field. */
	const FVector2D HutCenter(773.0, 750.0);
	/** The barn between the hut and the water tower, its front and roller door to the country road. */
	const FVector2D BarnCenter(798.0, 751.0);
	/** The shed at the High Field's corner, by the path out of the farm's back gate. */
	const FVector2D ShedCenter(709.5, 766.0);
	/** The High Field's near half, north-west of the farm and south of its ditch: ploughed for the winter, all round the great tree that stands in it. */
	const FBox2D HighPlough(FVector2D(661.0, 764.5), FVector2D(700.5, 783.5));
	const FVector2D HighTree(690.0, 777.0);
	/** The cottage across the country road from the shop, facing it, its garden running back to the hedgerow. */
	const FVector2D CottageCenter(790.0, 704.0);
	/** The line of the cottage's picket fence across the front of its garden (map y): 4 m in front of the house. */
	constexpr double CottageGardenFront = 709.25;
	/** The pasture south of the country road: its hedgerow 24 m off the road, the gate in it. */
	constexpr double HedgeY = 690.5;
	constexpr double HedgeGateX = 760.0;
	/** Spawn points round the hamlet, in the open: by the roads, the yards and the fields; trees keep clear of them. */
	const FVector2D Spawns[] = { { 700.0, 721.0 }, { 790.0, 728.0 }, { 767.0, 704.0 }, { 728.0, 700.0 }, { 776.0, 763.0 }, { 704.0, 760.0 }, { 820.0, 742.0 },
		{ 684.0, 734.0 } };

	/**
	 * The country road's corners, west to east, each rounded over RoadBend. Past the hamlet it swings behind the wooded
	 * hills on both sides and runs on 150 to 200 m out of sight, so nobody in the playable square sees either end of it
	 * (gate 2, 2026-12-24: from the open land its strip and markings stopped on the skyline). From the plane both ends still
	 * showed, cut off square in open grass (drop review, 2026-12-25): it runs on to 800 m out, each end round a last bend
	 * inside a wood of its own (Woodland's last two). Its west end lies where the poles, set every 40 m from it, stand in the
	 * hamlet as they did.
	 */
	const FVector2D RoadCorners[] = { { -52.42, 943.25 }, { 0.0, 885.0 }, { 100.0, 905.0 }, { 190.0, 858.0 }, { 300.0, 862.0 }, { 391.84, 812.19 }, { 455.0, 737.0 }, { 535.0, 693.0 }, { 625.0, 706.0 }, { 745.0, RoadY }, { 875.0, 723.0 }, { 975.0, 758.0 },
		{ 1065.0, 708.0 }, { 1160.0, 640.0 }, { 1262.0, 612.0 }, { 1375.0, 640.0 }, { 1490.0, 610.0 }, { 1595.0, 640.0 }, { 1640.0, 590.0 } };
	constexpr double RoadBend = 45.0;

	/** The country road's line (map y) at X, between its corners (the rounding at each corner is left out). */
	double RoadYAt(double X)
	{
		for (int32 Index = 1; Index < UE_ARRAY_COUNT(RoadCorners); ++Index)
		{
			if (X <= RoadCorners[Index].X)
			{
				const double T = (X - RoadCorners[Index - 1].X) / (RoadCorners[Index].X - RoadCorners[Index - 1].X);
				return FMath::Lerp(RoadCorners[Index - 1].Y, RoadCorners[Index].Y, FMath::Clamp(T, 0.0, 1.0));
			}
		}
		return RoadCorners[UE_ARRAY_COUNT(RoadCorners) - 1].Y;
	}

	/** The country road as it is laid. */
	FGeo::FRoad CountryRoad()
	{
		return FGeo::MakeRoad(FGeo::FRoad::EKind::Highway, RoadWidth, TArray<FVector2D>(RoadCorners, UE_ARRAY_COUNT(RoadCorners)), RoadBend);
	}

	/**
	 * The pasture's three plots between the hedgerow and the south copses, either side of the farm track down from the hedge gate:
	 * stubble west of it (the bales stand on it), ploughed earth east of it, and stubble again past the ploughed plot. Grass
	 * margins a few metres wide between them. Their south ends lie apart: on one line they were four boards side by side
	 * (2026-12-25).
	 */
	const FBox2D StubblePlot(FVector2D(662.0, 645.0), FVector2D(756.0, 685.5));
	const FBox2D PloughedPlot(FVector2D(764.0, 649.0), FVector2D(806.0, 685.5));
	const FBox2D EastPlot(FVector2D(812.0, 652.0), FVector2D(862.0, 685.5));
	/** The board fence along the farm track's east side, from the junction's corner up towards the wood edge. */
	const FVector2D FieldFenceA(SideRoadX + 7.0, SideRoadEnd + 8.0);
	const FVector2D FieldFenceB(786.0, 789.0);

	/**
	 * A wood, or a part of one: a strip of land from A to B (map metres), reaching WideA metres to either side at A and WideB
	 * at B. Leaves and Pines lean what stands in it from what the noise gives: more stands of broadleaves, and more of pines
	 * (above 0) or of firs (below 0).
	 */
	struct FWood
	{
		FVector2D A;
		FVector2D B;
		double WideA;
		double WideB;
		double Leaves = 0.0;
		double Pines = 0.0;
		/** The share of its outermost firs and pines left out; where there is one, the wood's firs and pines are of every size. */
		double Loose = 0.0;
	};

	/**
	 * Every wood there is, each for a reason (Local/Design/Brackenford_Tree_Plan.md). One wood filled the north-east, a belt
	 * the whole south and copses the ring round both, so no view ended in anything but a wall of trees (the owner, 2026-12-24).
	 * Now they stand behind one another as seen from the hamlet, and between them the land lies open to the hills.
	 */
	const FWood Woodland[] = {
		// The High Wood, the one deep wood: the flank round the north-east, and the hill's dark side. It runs on up the hill.
		{ { 814.0, 838.0 }, { 864.0, 862.0 }, 27.0, 31.0, 0.0, 0.12 },
		{ { 864.0, 862.0 }, { 930.0, 950.0 }, 31.0, 50.0 },
		// The Tower Copse, birch and maple: the way in on the barn and the water tower from the east road.
		{ { 851.0, 779.0 }, { 866.0, 784.0 }, 11.0, 10.0, 0.45 },
		// The Top Copse, tall pines on the skyline over the farm: the landmark, and the step between the lane and the High Wood.
		{ { 708.0, 873.0 }, { 726.0, 880.0 }, 11.0, 13.0, 0.0, 0.35 },
		// The Lane Spinney, a clump of firs at the field lane's end.
		{ { 642.0, 886.0 }, { 650.0, 889.0 }, 10.0, 9.0, 0.0, -0.35 },
		// The south side's three, with the Long Field's end open between them: the West Covert, where the south lane ends; the
		// Gate Copse, oaks and maples at the foot of the pasture's track; the Corner Copse behind the eastern stubble.
		{ { 642.0, 618.0 }, { 662.0, 613.0 }, 12.0, 12.0, 0.1 },
		{ { 758.0, 623.0 }, { 776.0, 616.0 }, 12.0, 14.0, 0.6 },
		{ { 850.0, 618.0 }, { 864.0, 624.0 }, 9.0, 10.0, 0.2, 0.2 },
		// Past the square. The country road goes out of sight behind the West Hanger's middle clump and the Corner Spinney, and
		// behind the East Gate and the East Hanger's middle clump: without them its two ends show (RoadCorners). Each hanger is
		// three clumps with 25 to 60 m of open land between: in one piece they closed the horizon like a wall
		// (plant review, 2026-12-25).
		{ { 536.0, 724.0 }, { 528.0, 731.0 }, 12.0, 13.0 },
		{ { 446.0, 790.0 }, { 440.0, 818.0 }, 27.0, 29.0 },
		{ { 470.0, 880.0 }, { 480.0, 892.0 }, 17.0, 17.0 },
		{ { 539.0, 677.0 }, { 562.0, 650.0 }, 11.0, 12.0, 0.2 },
		// The East Gate, seen side on from the road: a straight front of firs of one height looked planted.
		{ { 928.0, 787.0 }, { 994.0, 788.0 }, 17.0, 18.0, 0.15, 0.0, 0.33 },
		{ { 1005.0, 714.0 }, { 1014.0, 707.0 }, 14.0, 16.0 },
		{ { 1100.0, 672.0 }, { 1116.0, 650.0 }, 25.0, 26.0 },
		{ { 1066.0, 604.0 }, { 1072.0, 592.0 }, 17.0, 17.0 },
		{ { 1100.0, 735.0 }, { 1160.0, 700.0 }, 14.0, 22.0 },
		// And five on the first slopes, each behind one of the square's copses. The first ends well short of 300 m from the hamlet,
		// where the planted trees do: a third of it lay past them as floor and shade with hardly a tree (2026-12-28).
		{ { 590.0, 550.0 }, { 587.0, 532.0 }, 12.0, 9.0, 0.3 },
		{ { 782.0, 512.0 }, { 790.0, 488.0 }, 12.0, 18.0, 0.2 },
		{ { 948.0, 545.0 }, { 985.0, 505.0 }, 16.0, 30.0 },
		{ { 690.0, 1000.0 }, { 684.0, 1030.0 }, 18.0, 24.0 },
		{ { 566.0, 985.0 }, { 545.0, 1010.0 }, 18.0, 28.0 },
		// Where the country road ends, far out: it goes in among the trees and bends, so no view from the air reaches its end.
		{ { 78.0, 900.0 }, { -58.0, 925.0 }, 34.0, 58.0 },
		{ { 1512.0, 618.0 }, { 1645.0, 610.0 }, 34.0, 58.0 },
	};

	/** An opening cut into the woods: a strip from A to B, kept clear Half metres to either side. */
	struct FOpening
	{
		FVector2D A;
		FVector2D B;
		double Half;
	};

	/** The way up the High Wood's ride from the farm track's end: the first two stretches in line with the barn and the tower, then bent. */
	const FVector2D WoodRide[] = { { 812.0, 812.0 }, { 821.0, 838.0 }, { 824.0, 868.0 }, { 840.0, 905.0 } };

	/**
	 * The High Wood's openings. Trunks lean out up to 3 m over an edge and their crowns as much again, so anything under
	 * 9 m to a side closes at eye height; these show sky and hill between the trees from the barn and the water tower.
	 */
	const FOpening WoodOpenings[] = {
		// The ride. Its bend hides its far end from the tower: a lane to cross by, not one to be shot down from end to end.
		{ WoodRide[0], WoodRide[1], 9.5 },
		{ WoodRide[1], WoodRide[2], 9.5 },
		{ WoodRide[2], WoodRide[3], 8.0 },
		// The bay, pasture reaching up into the wood from the south.
		{ { 849.0, 812.0 }, { 858.0, 852.0 }, 12.0 },
		// The cross ride, which parts the wood by the hamlet from the one that runs on up the hill.
		{ { 844.0, 904.0 }, { 878.0, 889.0 }, 8.0 },
		{ { 878.0, 889.0 }, { 914.0, 862.0 }, 8.0 },
	};

	double SegmentGap(const FVector2D& P, const FVector2D& A, const FVector2D& B);

	/** How far a point lies inside the woods' edge (metres; below 0 out in the open), its line wandering several metres in and out; and which part of Woodland is nearest. */
	double WoodDepth(const FVector2D& At, const FWood** OutWood = nullptr)
	{
		double Depth = -1.0e6;
		for (const FWood& Wood : Woodland)
		{
			const FVector2D Along = Wood.B - Wood.A;
			const double T = FMath::Clamp(FVector2D::DotProduct(At - Wood.A, Along) / Along.SizeSquared(), 0.0, 1.0);
			const double Inside = FMath::Lerp(Wood.WideA, Wood.WideB, T) - FVector2D::Distance(At, Wood.A + Along * T);
			if (Inside > Depth)
			{
				Depth = Inside;
				if (OutWood)
				{
					*OutWood = &Wood;
				}
			}
		}
		// Out of an edge's reach nothing asks for its wandering, and most of the land is.
		if (Depth < -40.0)
		{
			return Depth;
		}
		Depth += 13.0 * (Noise(At / 24.0, 11) - 0.5) + 5.0 * (Noise(At / 9.0, 12) - 0.5);
		for (const FOpening& Opening : WoodOpenings)
		{
			Depth = FMath::Min(Depth, SegmentGap(At, Opening.A, Opening.B) - Opening.Half - 5.0 * (Noise(At / 11.0, 17) - 0.5));
		}
		return Depth;
	}

	/** How far a point lies outside a plot (metres; below 0 inside), its sides bowing a metre and a half in and out over some 20 m. */
	double PlotOutside(const FVector2D& P, const FBox2D& Plot)
	{
		const FVector2D From = (P - Plot.GetCenter()).GetAbs() - Plot.GetExtent();
		return FMath::Max(From.X, From.Y) + 3.0 * (Noise(P / 19.0, 54) - 0.5);
	}

	/** 1 inside a plot, its edge feathered over about a metre and wavering, so no field edge is ruled. */
	double PlotWeight(const FVector2D& P, const FBox2D& Plot)
	{
		return 1.0 - FMath::SmoothStep(-0.5, 0.8, PlotOutside(P, Plot) + 1.2 * (Noise(P / 6.0, 31) - 0.5));
	}

	/**
	 * The field east of the farm track, cut to stubble: from 3 m off its board fence to short of the hut's yard, the
	 * water tower's pen and the wire across its head (IronveilMapPlotFences).
	 */
	double EastFieldWeight(const FVector2D& P)
	{
		const FVector2D Along = (FieldFenceB - FieldFenceA).GetSafeNormal();
		const double OffFence = FVector2D::DotProduct(P - FieldFenceA, FVector2D(Along.Y, -Along.X));
		const double PastHead = FVector2D::DotProduct(P - FieldFenceB, FVector2D(0.282, 0.959));
		const double Inside = FMath::Min(FMath::Min(OffFence - 3.0, P.Y - 761.0), FMath::Min(TowerCenter.X - 9.0 - P.X, -PastHead - 2.0));
		return FMath::SmoothStep(-0.5, 0.8, Inside + 1.2 * (Noise(P / 6.0, 32) - 0.5));
	}

	/** How much of a point lies under the plough (0 to 1): the two ploughed plots, a round of turf left at the great tree's foot. */
	double Ploughed(const FVector2D& P)
	{
		return FMath::Max(PlotWeight(P, PloughedPlot), PlotWeight(P, HighPlough) * FMath::SmoothStep(3.0, 4.0, FVector2D::Distance(P, HighTree) + 1.4 * (Noise(P / 1.9, 112) - 0.5)));
	}

	/** How far P lies from a segment (metres). */
	double SegmentGap(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D AB = B - A;
		const double T = FMath::Clamp(FVector2D::DotProduct(P - A, AB) / FMath::Max(AB.SizeSquared(), 1e-6), 0.0, 1.0);
		return FVector2D::Distance(P, A + AB * T);
	}

	/** How far P lies outside a rectangle (metres), 0 inside. */
	double BoxGap(const FVector2D& P, const FVector2D& Center, const FVector2D& Half)
	{
		return FVector2D(FMath::Max(FMath::Abs(P.X - Center.X) - Half.X, 0.0), FMath::Max(FMath::Abs(P.Y - Center.Y) - Half.Y, 0.0)).Size();
	}

	/** How far P lies from the nearest house, shop, barn or shed (metres). */
	double BuildingGap(const FVector2D& P)
	{
		double Near = 1.0e6;
		const FVector2D Boxes[][2] = { { ShopCenter, { 5.0, 6.0 } }, { FarmhouseCenter, { 6.0, 4.0 } }, { BarnCenter, { 7.0, 4.5 } }, { ShedCenter, { 1.5, 1.25 } } };
		for (const auto& Box : Boxes)
		{
			Near = FMath::Min(Near, BoxGap(P, Box[0], Box[1]));
		}
		return Near;
	}

	/** How far P lies from the arched hut or the greenhouse, which stand on slabs of their own (metres). */
	double ShelterGap(const FVector2D& P)
	{
		return FMath::Min(BoxGap(P, HutCenter, { 4.3, 6.0 }), BoxGap(P, Allotment.GetCenter() + FVector2D(0.5, 1.0), { 3.5, 7.5 }));
	}

	/** How far P lies from the nearest garden wall or fence (metres). */
	double FenceGap(const FVector2D& P)
	{
		double Near = 1.0e6;
		const FVector2D SW = FarmPlot.Min;
		const FVector2D NE = FarmPlot.Max;
		const FVector2D Lo = TowerCenter - FVector2D(6.0, 6.0);
		const FVector2D Hi = TowerCenter + FVector2D(6.0, 6.0);
		const FVector2D Runs[][2] = { { SW, { NE.X, SW.Y } }, { { NE.X, SW.Y }, NE }, { NE, { SW.X, NE.Y } }, { { SW.X, NE.Y }, SW },
			{ Allotment.Min, { Allotment.Max.X, Allotment.Min.Y } }, { Allotment.Min, { Allotment.Min.X, Allotment.Max.Y } }, { { Allotment.Min.X, Allotment.Max.Y }, Allotment.Max },
			{ FieldFenceA, FieldFenceB }, { { 780.1, 756.0 }, { 780.1, 765.6 } }, { Lo, { Hi.X, Lo.Y } }, { { Hi.X, Lo.Y }, Hi }, { Hi, { Lo.X, Hi.Y } }, { { Lo.X, Hi.Y }, Lo } };
		for (const auto& Run : Runs)
		{
			Near = FMath::Min(Near, SegmentGap(P, Run[0], Run[1]));
		}
		return FMath::Min(Near, IronveilMapPlotFences::Distance(P, 8.0));
	}

	/**
	 * Earth trodden bare at the foot of everything built (2026-12-22 slice review 3: every wall rose straight out of the
	 * lawn): within about a metre of each building, gone by 2 m; a narrower strip along garden walls and fences (at a
	 * building's width either side of a fence it read as a ditch dug along it). 1 at the foot.
	 */
	double FootWear(const FVector2D& P)
	{
		// Lighter along fences and round the slabbed huts, so it breaks into patches there rather than tracing their
		// outline at one width (slice review 5, 2026-12-22: a trench by the fence, a frame round the hut).
		// Along the fences in lengths only (2026-12-24: from the air it framed every yard).
		return FMath::Max3(1.0 - FMath::SmoothStep(0.8, 2.0, BuildingGap(P)), 0.5 * (1.0 - FMath::SmoothStep(0.25, 0.95, FenceGap(P))) * FMath::SmoothStep(0.5, 0.7, Noise(P / 3.6, 56)),
			0.35 * (1.0 - FMath::SmoothStep(0.3, 1.2, ShelterGap(P))));
	}

	/**
	 * The ground people, stock and barrows use round a building, worn from one to five metres out in lobes, thin between
	 * them (0 to 1; drop review, 2026-12-25: from the air every house stood in clean lawn). Never one width all round: that
	 * reads as a frame. Round the houses only where the lawn is walked down. Laid too thin for the ground's threshold it did not
	 * show at all, and round the hut, the workshop, the garage and the bale shelter there was none (drop's world, round 3).
	 */
	double YardWear(const FVector2D& P)
	{
		const double Homes = FMath::Min(BoxGap(P, CottageCenter, { 4.0, 3.25 }), BoxGap(P, FarmhouseCenter, { 6.0, 4.0 })) + 1.0;
		// The barn, the shop, the shed, the arched hut, the workshop, the garage and the open shelter of bales.
		const double Gap = FMath::Min3(Homes, FMath::Min3(BoxGap(P, BarnCenter, { 7.0, 4.5 }), BoxGap(P, ShopCenter, { 5.0, 6.0 }), BoxGap(P, ShedCenter, { 1.5, 1.25 }) + 1.0),
			FMath::Min3(BoxGap(P, HutCenter, { 4.3, 6.0 }), BoxGap(P, { 757.2, 745.0 }, { 2.1, 2.9 }), FMath::Min(BoxGap(P, { 773.2, 702.2 }, { 1.7, 2.7 }), BoxGap(P, { 797.5, 766.0 }, { 5.4, 3.6 })) + 0.5));
		if (Gap > 6.5)
		{
			return 0.0;
		}
		const double Reach = 1.0 + 4.8 * FMath::SmoothStep(0.3, 0.7, 0.7 * Noise(P / 4.6, 140) + 0.3 * Noise(Turned(P, 33.0) / 1.9, 141));
		const double Lobes = 1.0 - FMath::SmoothStep(-1.3, 0.5, Gap - Reach + 1.1 * (Noise(P / 0.9, 142) - 0.5));
		return Lobes * FMath::Lerp(0.66, 1.0, Noise(Turned(P, -18.0) / 2.4, 143));
	}

	/**
	 * The floors of the hamlet's yards (0 to 1): the ground between its buildings where wheels turn and everybody crosses, worn
	 * right through from one door to the next, its edge wandering by a metre or two. Worn only round the walls and along thin
	 * paths, the hamlet had no yard at all from the air: houses set down on a lawn (drop review 2, 2026-12-27).
	 */
	double YardFloor(const FVector2D& P)
	{
		struct FYard { FVector2D Middle; FVector2D Half; };
		static const FYard Yards[] = {
			// The barn's forecourt and the ground round its east end; from there past the lean-to to the arched hut's doors, the lorry
			// and the shop's back door, and on behind the shop to the workshop and the side road's end.
			{ { 798.5, 741.9 }, { 8.6, 4.4 } }, { { 807.8, 741.0 }, { 3.2, 2.3 } }, { { 781.5, 738.8 }, { 12.0, 3.9 } }, { { 769.9, 736.2 }, { 3.0, 5.4 } },
			{ { 763.0, 740.2 }, { 6.6, 2.6 } }, { { 754.6, 750.2 }, { 4.4, 1.9 } }, { { 788.4, 749.0 }, { 2.4, 6.6 } },
			// The farmyard from its side gate to where the pickup stands, and along the back of the house.
			{ { 735.3, 738.2 }, { 2.8, 6.8 } }, { { 729.0, 747.7 }, { 8.4, 1.9 } },
			// Where the car stands between the cottage and its garage, and from there round to the garage's door.
			{ { 780.5, 700.6 }, { 1.8, 2.9 } }, { { 777.4, 705.4 }, { 3.6, 1.7 } } };
		constexpr double Rounded = 1.5;
		double Gap = 1.0e6;
		for (const FYard& Yard : Yards)
		{
			const FVector2D Off = (P - Yard.Middle).GetAbs() - Yard.Half + FVector2D(Rounded, Rounded);
			Gap = FMath::Min(Gap, FVector2D(FMath::Max(Off.X, 0.0), FMath::Max(Off.Y, 0.0)).Size() - Rounded);
		}
		return Gap > 3.0 ? 0.0 : 1.0 - FMath::SmoothStep(-0.8, 0.9, Gap + 2.8 * (Noise(P / 5.1, 150) - 0.5) + 1.2 * (Noise(Turned(P, 27.0) / 1.3, 151) - 0.5));
	}

	/**
	 * Where wheels swing through a gate or turn on a yard (0 to 1): pairs of ruts 1.7 m apart on a bend, each worn in some
	 * lengths more than in others, fading out at both ends.
	 */
	double TyreArcs(const FVector2D& P)
	{
		/** The bend's middle, its radius to the middle of the pair, and where it starts and ends (degrees, east 0, north 90). */
		struct FArc { FVector2D Middle; double Radius; double From; double To; };
		static const FArc Arcs[] = {
			// Off the country road into the pasture's track, from both sides, and through its gate into the stubble and round the plough.
			{ { HedgeGateX - 7.5, RoadYAt(HedgeGateX) - 9.6 }, 7.5, -8.0, 84.0 }, { { HedgeGateX + 7.5, RoadYAt(HedgeGateX) - 9.6 }, 7.5, 96.0, 188.0 },
			{ { HedgeGateX - 7.0, 682.0 }, 7.0, -96.0, 6.0 }, { { HedgeGateX - 9.5, 671.0 }, 9.5, -88.0, 4.0 }, { { HedgeGateX + 6.5, 655.0 }, 6.5, 176.0, 262.0 },
			// Out of the farmyard's side gate on to the side road, and turning before the barn's doors.
			{ { 739.0, 749.5 }, 5.0, -95.0, -10.0 }, { { BarnCenter.X - 4.5, BarnCenter.Y - 13.0 }, 7.0, 2.0, 96.0 }, { { BarnCenter.X + 9.0, BarnCenter.Y - 14.5 }, 6.5, 92.0, 176.0 },
			// On the end of the side road, where whoever has gone wrong turns round.
			{ { SideRoadX + 6.0, SideRoadEnd + 1.0 }, 5.5, 95.0, 205.0 } };
		double Worn = 0.0;
		for (const FArc& Arc : Arcs)
		{
			const FVector2D Off = P - Arc.Middle;
			const double Out = FMath::Abs(FMath::Abs(Off.Size() - Arc.Radius) - 0.85);
			if (Out > 0.7)
			{
				continue;
			}
			// Measured on from the bend's start, so none of them is cut where the angle turns over.
			const double Along = FRotator3d::ClampAxis(FMath::RadiansToDegrees(FMath::Atan2(Off.Y, Off.X)) - Arc.From);
			const double Whole = Arc.To - Arc.From;
			const double Ends = FMath::SmoothStep(0.0, 16.0, Along) * (1.0 - FMath::SmoothStep(Whole - 16.0, Whole, Along));
			const double Rut = 1.0 - FMath::SmoothStep(0.08, 0.36, Out + 0.34 * (Noise(P / 1.1, 144) - 0.5));
			Worn = FMath::Max(Worn, Rut * Ends * FMath::Lerp(0.45, 1.0, FMath::SmoothStep(0.35, 0.6, Noise(P / 2.8, 145))));
		}
		return Worn;
	}

	double PathWear(const FVector2D& P);
	double DriveWear(const FVector2D& P);
	double Mown(const FVector2D& P);

	/** How much of a cut field's stubble lies at P (0 to 1), parted by the Long Field's baulk. */
	double CutField(const FVector2D& P)
	{
		const double Field = FMath::Max3(PlotWeight(P, StubblePlot), PlotWeight(P, EastPlot), EastFieldWeight(P));
		return Field > 0.0 ? Field * (1.0 - IronveilMapPlots::At(P).Unsown) : 0.0;
	}

	/** How much of the plots' ground (IronveilMapPlots) shows at P: none in the yards, the woods and the plough. */
	double OpenLand(const FVector2D& P)
	{
		const double Wander = 5.0 * (Noise(P / 6.0, 55) - 0.5);
		const double Wood = FMath::SmoothStep(-5.0, 0.0, WoodDepth(P) + Wander);
		return (1.0 - Mown(P)) * (1.0 - Wood) * (1.0 - Ploughed(P));
	}

	/**
	 * Long grass and weeds where neither feet nor the plough reach (slice review 4, 2026-12-22: tufts sprinkled evenly
	 * over the fields read as generated): a band just beyond the trodden foot of every wall and fence, broken into lengths
	 * with gaps, and nothing round the open fields nor along the farm's tracks, where it stood out as single yellow tufts (the
	 * owner, 2026-12-25); none on the worn paths and yards, the barn's drive or its forecourt (slice review 7, 2026-12-22: a
	 * band of it stood across the barn's doors).
	 */
	double EdgeGrass(const FVector2D& P)
	{
		const double Gap = FMath::Min(BuildingGap(P), ShelterGap(P));
		const double Fence = FenceGap(P);
		double Grass = FMath::Max(FMath::SmoothStep(0.5, 1.0, Gap) * (1.0 - FMath::SmoothStep(1.6, 2.8, Gap)),
			FMath::SmoothStep(0.2, 0.5, Fence) * (1.0 - FMath::SmoothStep(1.0, 2.0, Fence)));
		Grass *= FMath::SmoothStep(0.4, 0.62, 0.7 * Noise(P / 7.0, 27) + 0.3 * Noise(Turned(P, 23.0) / 2.3, 57));
		Grass *= 1.0 - FMath::SmoothStep(0.1, 0.35, FMath::Max(FMath::Max(PathWear(P), DriveWear(P)), Grass > 0.0 ? FMath::Max(YardWear(P), YardFloor(P)) : 0.0));
		// The open land's stands and the rank foot of its banks, off the cut fields and the verge the flail keeps down.
		const double Stand = IronveilMapPlots::At(P).Stand;
		return Stand <= Grass ? Grass : FMath::Max(Grass, Stand * OpenLand(P) * (1.0 - 0.9 * CutField(P)) * FMath::SmoothStep(5.8, 8.0, FMath::Abs(P.Y - RoadYAt(P.X))));
	}

	/**
	 * The ways people walk, worn into the grass a metre wide: the farmyard from its side gate to the lean-to, the shop's
	 * back door to the hut, the hut's far door to the bales, and the farm's back gate past the shed to the back lane.
	 */
	double FootPath(const FVector2D& P)
	{
		const FVector2D Paths[][2] = { { { 740.0, 744.5 }, { 733.0, 746.8 } }, { { 733.0, 746.8 }, { 726.0, 748.3 } }, { { 762.0, 737.0 }, { 772.5, 743.6 } },
			{ { 773.0, 756.5 }, { 766.0, 765.5 } }, { { 727.0, 752.5 }, { 724.5, 762.0 } }, { { 724.5, 762.0 }, { 713.0, 769.0 } }, { { 713.0, 769.0 }, { 708.6, 771.6 } },
			// Through the farm's gates and the allotment's, out to the roads.
			{ { 724.0, 724.0 }, { 724.0, 716.5 } }, { { 740.0, 744.5 }, { 743.0, 744.5 } }, { { 699.5, Allotment.Min.Y + 1.0 }, { 699.5, Allotment.Min.Y - 3.0 } } };
		double Near = 1.0e6;
		for (const auto& Path : Paths)
		{
			Near = FMath::Min(Near, SegmentGap(P, Path[0], Path[1]));
		}
		return 1.0 - FMath::SmoothStep(0.45, 0.9, Near);
	}

	/** Every trodden way (0 to 1): those paths, and the lanes and paths between the plots of the open land (IronveilMapPlots). */
	double PathWear(const FVector2D& P)
	{
		return FMath::Max(FootPath(P), IronveilMapPlots::At(P).Trodden);
	}

	/**
	 * The pickup's drive off the country road to the barn's roller door: two wheel ruts 0.4 m wide and 1.7 m apart worn
	 * to bare earth all along, the strip between them and a step on either side part worn, 2.6 m in all, so that it shows from the
	 * air as well (drop review 2, 2026-12-27: thin pairs of lines), the ruts flaring out over the last 4 m to the road where
	 * the wheels swing in off it; and before the doors the forecourt it turns on, a metre past each of the barn's corners
	 * and 9 m deep, worn nearly bare (slice review 6, 2026-12-22: thinner and broken by the noise, the ruts came and went
	 * in the grass).
	 */
	double DriveWear(const FVector2D& P)
	{
		const double DriveX = BarnCenter.X + 2.5;
		const double Door = BarnCenter.Y - 4.5;
		const double RoadEdge = RoadYAt(P.X) + 3.0;
		const double Along = FMath::SmoothStep(-1.0, 0.0, Door - P.Y) * FMath::SmoothStep(-1.0, 0.0, P.Y - RoadEdge);
		const double Flare = 1.0 - FMath::SmoothStep(0.0, 4.0, P.Y - RoadEdge);
		const double Half = 0.85 + 0.8 * Flare;
		const double Off = FMath::Abs(P.X - DriveX);
		// Their edges trodden in and grown over, never ruled (2026-12-24).
		const double Edge = 0.32 * (Noise(P / 1.3, 110) - 0.5) + 0.24 * (Noise(P / 0.5, 111) - 0.5);
		const double Rut = 1.0 - FMath::SmoothStep(0.12 + 0.3 * Flare, 0.42 + 0.5 * Flare, FMath::Abs(Off - Half) + Edge);
		const double Strip = 0.46 * (1.0 - FMath::SmoothStep(Half + 0.2, Half + 0.6, Off + Edge));
		// Across the barn's whole front, only its edge wandering: deep enough that no cell of the cover grid (3.125 m) with
		// long grass lies on it, as one did when it was 6 m deep and the noise thinned its middle too (slice reviews 7 and
		// 8, 2026-12-22: a band of long grass still stood across the doors).
		const FVector2D Reach = (P - FVector2D(BarnCenter.X + 0.5, Door - 4.5)).GetAbs() - FVector2D(8.5, 4.5);
		const double Outside = FVector2D(FMath::Max(Reach.X, 0.0), FMath::Max(Reach.Y, 0.0)).Size() + FMath::Min(FMath::Max(Reach.X, Reach.Y), 0.0);
		const double Ragged = 1.6 * (Noise(P / 2.2, 43) - 0.5);
		const double Forecourt = 0.9 * (1.0 - FMath::SmoothStep(-0.6, 0.9, Outside + Ragged));
		return FMath::Max(FMath::Max(Rut, Strip) * Along, Forecourt);
	}

	/** Where the country road has its ditch (0 to 1): west of the allotment and east of the barn, filled in where a lane or a path leaves the road. */
	double RoadDitch(double X)
	{
		auto Between = [X](double From, double To) { return FMath::SmoothStep(From, From + 7.0, X) * (1.0 - FMath::SmoothStep(To - 7.0, To, X)); };
		return FMath::Max(Between(600.0, 705.0), Between(818.0, 900.0)) * FMath::SmoothStep(2.0, 3.8, FMath::Abs(X - 654.5)) * FMath::SmoothStep(1.0, 2.6, FMath::Abs(X - 857.5));
	}

	/**
	 * What is dug out of the land and heaped on it (cm; FFlatGround::Carve; gap G21, 2026-12-23: the land read as one flat
	 * table): a ditch along the country road's north side, fields side, west of the allotment and east of the barn; the bank
	 * the road was cut through east of the barn and the one the farm track was cut into on its uphill side; the earth berm
	 * by the barn's yard; the banks, ditches and lanes between the plots (IronveilMapPlots); and the unevenness of any
	 * ground a plough or hooves have been over. The slopes stay under 36 degrees, so every one of them is walked.
	 */
	double Carve(const FVector2D& P)
	{
		auto Between = [](double X, double From, double To, double Fade) { return FMath::SmoothStep(From, From + Fade, X) * (1.0 - FMath::SmoothStep(To - Fade, To, X)); };
		double Height = 18.0 * (Noise(P / 8.0, 90) - 0.5) + 8.0 * (Noise(Turned(P, 27.0) / 3.5, 91) - 0.5);
		const double North = P.Y - RoadYAt(P.X) - RoadWidth * 0.5;
		const double Ditched = RoadDitch(P.X);
		Height -= Ditched * (1.0 - FMath::SmoothStep(0.0, 1.7, FMath::Abs(North - 2.75))) * (40.0 + 18.0 * (Noise(FVector2D(P.X / 9.0, 0.5), 92) - 0.5));
		// What was dug out of it thrown up on its far side.
		Height += Ditched * 16.0 * FMath::Exp(-FMath::Square((North - 5.3) / 1.1)) * Noise(FVector2D(P.X / 6.0, 1.5), 93);
		const double Wander = 1.2 * (Noise(P / 3.0, 94) - 0.5);
		Height += 105.0 * Between(P.X, 823.0, 853.0, 6.0) * FMath::SmoothStep(5.0, 8.1, North + Wander) * (1.0 - FMath::SmoothStep(10.0, 24.0, North));
		// The farm track climbs from (748, 772) to (780, 796); uphill is to its left.
		const FVector2D From = P - FVector2D(748.0, 772.0);
		const double Along = FVector2D::DotProduct(From, FVector2D(0.8, 0.6));
		const double Up = FVector2D::DotProduct(From, FVector2D(-0.6, 0.8));
		Height += 95.0 * Between(Along, 9.0, 36.0, 7.0) * FMath::SmoothStep(2.2, 5.0, Up + 0.7 * Wander) * (1.0 - FMath::SmoothStep(7.0, 17.0, Up));
		Height += 115.0 * Between(P.Y, 740.5, 761.5, 5.0) * FMath::Exp(-FMath::Square((P.X - 784.0 - 0.8 * Wander) / 1.9));
		return Height + IronveilMapPlots::At(P).Carve;
	}

	/** The soil laid open on the cut banks' steep faces and in broken patches along the ditch's foot (0 to 1). */
	double CutEarth(const FVector2D& P)
	{
		const double North = P.Y - RoadYAt(P.X) - RoadWidth * 0.5;
		const double Ragged = 1.4 * (Noise(P / 2.6, 95) - 0.5) + 0.7 * (Noise(P / 0.8, 96) - 0.5);
		auto Face = [Ragged](double Across, double Low, double High) { return FMath::SmoothStep(Low - 0.3, Low + 0.3, Across + Ragged) * (1.0 - FMath::SmoothStep(High - 0.3, High + 0.3, Across + Ragged)); };
		double Earth = Face(North, 5.4, 7.6) * FMath::SmoothStep(824.0, 829.0, P.X) * (1.0 - FMath::SmoothStep(846.0, 851.0, P.X));
		const FVector2D From = P - FVector2D(748.0, 772.0);
		const double Along = FVector2D::DotProduct(From, FVector2D(0.8, 0.6));
		Earth = FMath::Max(Earth, Face(FVector2D::DotProduct(From, FVector2D(-0.6, 0.8)), 2.5, 4.6) * FMath::SmoothStep(11.0, 16.0, Along) * (1.0 - FMath::SmoothStep(29.0, 34.0, Along)));
		return Earth * (0.75 + 0.25 * Noise(P / 1.3, 97));
	}

	/**
	 * How much of its height the kerb stands (FFlatGround::Kerb): through the hamlet on both sides of the country road and
	 * up the side road, dropped to a couple of centimetres before the shop's forecourt and wherever wheels or feet cross.
	 */
	double KerbHeight(const FVector2D& P)
	{
		auto Drop = [](double At, double Center, double Half) { return 1.0 - 0.85 * (1.0 - FMath::SmoothStep(Half, Half + 0.9, FMath::Abs(At - Center))); };
		double Kerb = FMath::SmoothStep(706.0, 708.5, P.X) * (1.0 - FMath::SmoothStep(804.0, 806.5, P.X)) * (1.0 - FMath::SmoothStep(746.0, 748.5, P.Y));
		if (P.Y < RoadYAt(P.X))
		{
			return Kerb * Drop(P.X, HedgeGateX, 3.2) * Drop(P.X, CottageCenter.X, 1.2);
		}
		if (P.Y < RoadYAt(P.X) + RoadWidth * 0.5 + 1.5)
		{
			return Kerb * Drop(P.X, 761.0, 5.5) * Drop(P.X, FarmhouseCenter.X, 1.3) * Drop(P.X, BarnCenter.X + 2.5, 2.4);
		}
		return Kerb * (P.X < SideRoadX ? Drop(P.Y, 744.5, 1.8) : Drop(P.Y, 745.3, 3.0));
	}

	double Rough(const FVector2D& P);

	/** The ground before the cottage's log store, where wood is split (0 to 1). */
	double ChoppingGround(const FVector2D& P)
	{
		const FVector2D From = (P - FVector2D(799.9, 702.4)) / FVector2D(2.3, 2.7);
		return 1.0 - FMath::SmoothStep(0.72, 1.12, From.Size() + 0.5 * (Noise(P / 1.7, 124) - 0.5) + 0.25 * (Noise(P / 0.6, 125) - 0.5));
	}

	/** The ground trodden round the foot of each pole of the power line (0 to 1): a pole every 40 m, set out as IronveilMapBarriers sets them. */
	double PoleFoot(const FVector2D& P)
	{
		static const TArray<FVector2D> Feet = []()
		{
			TArray<FVector2D> Out;
			const TArray<FVector2D> Line = CountryRoad().Points;
			double Next = 12.0;
			for (int32 Index = 1; Index < Line.Num(); ++Index)
			{
				const FVector2D Leg = Line[Index] - Line[Index - 1];
				const double Length = Leg.Size();
				const FVector2D Way = Leg / FMath::Max(Length, 1.0e-6);
				for (; Next < Length; Next += 40.0)
				{
					Out.Add(Line[Index - 1] + Way * Next + FVector2D(-Way.Y, Way.X) * (RoadWidth * 0.5 + 4.0));
				}
				Next -= Length;
			}
			return Out;
		}();
		double Near = 4.0;
		for (const FVector2D& Foot : Feet)
		{
			Near = FMath::Min(Near, FVector2D::DistSquared(P, Foot));
		}
		return Near >= 4.0 ? 0.0 : 1.0 - FMath::SmoothStep(0.35, 0.95, FMath::Sqrt(Near) + 0.7 * (Noise(P / 0.8, 126) - 0.5));
	}

	/** The farmyard behind the house (0 to 1), where the pickup turns, wood is split and hens are fed: stone, wet and straw over its earth. */
	double WorkYard(const FVector2D& P)
	{
		const FVector2D From = (P - FVector2D(732.5, 747.5)).GetAbs() - FVector2D(7.0, 3.5);
		return 1.0 - FMath::SmoothStep(-1.2, 0.4, FMath::Max(From.X, From.Y) + 1.8 * (Noise(P / 3.0, 104) - 0.5));
	}

	/** How far P lies from the middle of the country road, its bends as they are laid (metres; no more than Far). */
	double RoadDistance(const FVector2D& P, double Far)
	{
		static const TArray<FVector2D> Line = CountryRoad().Points;
		static const FBox2D Bounds(Line);
		if (!Bounds.ExpandBy(Far).IsInside(P))
		{
			return Far;
		}
		double Nearest = Far * Far;
		for (int32 Index = 1; Index < Line.Num(); ++Index)
		{
			const FVector2D Along = Line[Index] - Line[Index - 1];
			const double T = FMath::Clamp(FVector2D::DotProduct(P - Line[Index - 1], Along) / FMath::Max(Along.SizeSquared(), UE_DOUBLE_SMALL_NUMBER), 0.0, 1.0);
			Nearest = FMath::Min(Nearest, FVector2D::DistSquared(P, Line[Index - 1] + Along * T));
		}
		return FMath::Sqrt(Nearest);
	}

	/** A field past the playable square, as FarPlotAt parts the land, in the parting's own bent metres. */
	struct FFarPlot
	{
		FBox2D Box;
		/** Where the point lies in its block. */
		FVector2D In;
		/** The field's own number, for its draws. */
		FVector2D Key;
		/** The nearest boundary: how far it is (metres), how far along it the point lies, 1 on its upper side and -1 on its lower, and its own draw (0 to 1). */
		double Edge = 1.0e6;
		double Along = 0.0;
		double Side = 1.0;
		double Bound = 0.0;
		/** How far the nearest gate is (metres), and where the one in the field's last cut stands. */
		double ToGate = 1.0e6;
		FVector2D Gate;
	};

	/**
	 * The farmland past the square laid out as farms divide their land: blocks of 236 m cut in two across their longer side again
	 * and again, never in the middle, and all of it read bent, so fields of 40 to 150 m lie in no rows. Each cut has a gate near one end.
	 */
	FFarPlot FarPlotAt(const FVector2D& P)
	{
		constexpr double Block = 236.0;
		const FVector2D Bent = Turned(P, 14.0) + FVector2D(Noise(P / 85.0, 130) - 0.5, Noise(P / 85.0, 131) - 0.5) * 30.0
			+ FVector2D(Noise(P / 260.0, 134) - 0.5, Noise(P / 260.0, 135) - 0.5) * 90.0;
		// The noise at whole numbers is its lattice's own: one draw for each block, cut and field.
		const double Row = FMath::FloorToDouble(Bent.Y / Block);
		const double Shifted = Bent.X / Block + Noise(FVector2D(Row, 0.0), 136);
		const double Column = FMath::FloorToDouble(Shifted);
		FFarPlot Plot;
		Plot.In = FVector2D((Shifted - Column) * Block, Bent.Y - Row * Block);
		Plot.Box = FBox2D(FVector2D::ZeroVector, FVector2D(Block, Block));
		Plot.Key = FVector2D(Column * 8.0, Row * 8.0);
		// Each side's draw, the same for the fields on both sides of it.
		FVector2D Low(Noise(FVector2D(Column, Row), 789), Noise(FVector2D(Row, 0.0), 790));
		FVector2D High(Noise(FVector2D(Column + 1.0, Row), 789), Noise(FVector2D(Row + 1.0, 0.0), 790));
		for (double Bit = 4.0; Bit >= 1.0; Bit *= 0.5)
		{
			if (Bit == 1.0 && Noise(Plot.Key, 138) < 0.3)
			{
				break;
			}
			const FVector2D Size = Plot.Box.GetSize();
			const int32 Axis = Size.X + (Noise(Plot.Key, 137) - 0.5) * 60.0 > Size.Y ? 0 : 1;
			const double Cut = Plot.Box.Min[Axis] + Size[Axis] * (0.36 + 0.28 * Noise(Plot.Key, 139));
			const double Drawn = Noise(Plot.Key, 791);
			Plot.Gate[Axis] = Cut;
			Plot.Gate[1 - Axis] = Plot.Box.Min[1 - Axis] + Size[1 - Axis] * (Noise(Plot.Key, 780) < 0.5 ? 0.13 : 0.87);
			// Worn further into the fields than along the boundary.
			Plot.ToGate = FMath::Min(Plot.ToGate, FVector2D((Plot.In[Axis] - Cut) / 1.35, Plot.In[1 - Axis] - Plot.Gate[1 - Axis]).Size());
			if (Plot.In[Axis] > Cut)
			{
				Plot.Box.Min[Axis] = Cut;
				Low[Axis] = Drawn;
				Plot.Key[Axis] += Bit;
			}
			else
			{
				Plot.Box.Max[Axis] = Cut;
				High[Axis] = Drawn;
			}
		}
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const int32 Axis = Side / 2;
			const bool bLow = Side % 2 == 0;
			const double Gap = bLow ? Plot.In[Axis] - Plot.Box.Min[Axis] : Plot.Box.Max[Axis] - Plot.In[Axis];
			if (Gap < Plot.Edge)
			{
				Plot.Edge = Gap;
				Plot.Along = Plot.In[1 - Axis];
				Plot.Side = bLow ? 1.0 : -1.0;
				Plot.Bound = bLow ? Low[Axis] : High[Axis];
			}
		}
		return Plot;
	}

	/** Whether a field reaches into the painted square: common land, as the sward inside is. Ploughed or cut, it ended on the square's sides, four straight edges in the middle of the country. */
	bool IsCommon(const FFarPlot& Plot)
	{
		static const TArray<FVector2D> Common = []()
		{
			TArray<FVector2D> Keys;
			const FBox2D Square = IronveilMapSlice::PaintedSquare();
			for (double Y = Square.Min.Y; Y <= Square.Max.Y; Y += 3.0)
			{
				for (double X = Square.Min.X; X <= Square.Max.X; X += 3.0)
				{
					Keys.AddUnique(FarPlotAt(FVector2D(X, Y)).Key);
				}
			}
			return Keys;
		}();
		return Common.Contains(Plot.Key);
	}

	/** How far (m) from the players' land the hedges on the far fields begin: from there two crossed cards pass for a bush. */
	constexpr double FarHedgesPast = 140.0;

	/** How far a point lies past the players' land (m), below 0 on it. */
	double PastTheirLand(const FVector2D& P)
	{
		const FBox2D Land = IronveilMapSlice::PlayableArea();
		return ((P - Land.GetCenter()).GetAbs() - Land.GetExtent()).GetMax();
	}

	/** One of the fields past the painted square and what is done and worn on it at a point, as FarFieldAt has them. */
	struct FFarField
	{
		/** How much of it is ploughed or in stubble at the point (0 to 1). */
		double Plough = 0.0;
		double Stubble = 0.0;
		/** The plough's share of the land round the point (SharesRound), where the land's vertices carry the fields; 0 elsewhere. */
		double PloughRound = 0.0;
		/** How rough its grass grows (FFlatGround::Data's X), and how much of the common sward that takes over (0 to 1). */
		double Grown = 0.35;
		double Share = 0.0;
		/** Worn through to earth (0 to 1): in the gates, in the wheel marks along the edges, on the beasts' way to their trough. */
		double Worn = 0.0;
		/** Dead grass along its banks (0 to 1). */
		double Straw = 0.0;
		/** How much drier its grass is than Grown has it, below 0 greener. */
		double Dry = 0.0;
		double Damp = 0.0;
		/** How bright the ground is: the field's own shade among its neighbours, its ditches, the tractor's lines (1 in the open). */
		double Light = 1.0;
	};

	/**
	 * The meadows of the square itself that no plot of its own takes up, where whoever comes down under a canopy saw 40 to 80 m of
	 * one soft green (drop's world, round 3, 2026-12-27): each cut once, swath beside swath with a turning strip at both ends,
	 * greener than what was left standing along its edge, the tractor's wheels down one side. All of it paint: no grass, no crop
	 * and no way through.
	 */
	FFarField CutMeadowAt(const FVector2D& P)
	{
		/** Skew: how much wider the far end is than the near one, of the half width; no field here is a true rectangle. */
		struct FCut
		{
			FVector2D Middle;
			double HalfLong;
			double HalfWide;
			double Turn;
			double Skew;
		};
		// North between the lanes and the Long Wood, east below the round wood, and the two corners by the west and the south edge.
		static const FCut Cuts[] = { { { 771.0, 858.0 }, 29.0, 12.5, 84.0, 0.22 }, { { 868.0, 746.5 }, 18.0, 11.5, 5.0, -0.2 }, { { 630.0, 652.5 }, 21.0, 11.0, 4.0, 0.16 }, { { 812.0, 621.0 }, 17.0, 11.0, -5.0, 0.2 } };
		constexpr double Swathe = 7.2;
		constexpr double TurningStrip = 6.0;
		FFarField Field;
		for (const FCut& Cut : Cuts)
		{
			const FVector2D Off = Turned(P - Cut.Middle, Cut.Turn);
			const double HalfHere = Cut.HalfWide * (1.0 + Cut.Skew * FMath::Clamp(Off.X / Cut.HalfLong, -1.0, 1.0));
			const FVector2D Past(FMath::Abs(Off.X) - Cut.HalfLong, FMath::Abs(Off.Y) - HalfHere);
			if (Past.GetMax() > 4.0)
			{
				continue;
			}
			const double Ragged = 0.6 * Noise(P / 0.95, 722) + 0.4 * Noise(P / 0.34, 723) - 0.5;
			const double Wander = 1.4 * (Noise(P / 9.0, 785) - 0.5) + 0.8 * (Noise(P / 3.1, 788) - 0.5);
			const double Edge = FMath::Max(Past.X, Past.Y) + Wander;
			const double Open = OpenLand(P);
			const double Mowed = Open * (1.0 - FMath::SmoothStep(-0.5, 0.2, Edge + 0.6 * Ragged));
			const double Left = Open * (1.0 - Mowed) * (1.0 - FMath::SmoothStep(1.2, 2.6, Edge + Ragged)) * FMath::SmoothStep(0.35, 0.65, Noise(P / 5.5, 796));
			// The swaths run straight whatever the edge does; the grass lies the other way in every second one and on the turning strips.
			const double Swath = 0.5 + 0.5 * FMath::Cos(UE_DOUBLE_TWO_PI * (Off.Y + 0.35 * Wander) / Swathe);
			const double Laid = FMath::Lerp(FMath::SmoothStep(0.3, 0.7, Swath), 0.3, FMath::SmoothStep(-0.5, 0.5, Past.X + TurningStrip + 1.6 * Ragged));
			const double Wheels = Off.Y > 0.0 ? 1.0 - FMath::SmoothStep(0.1, 0.5, FMath::Abs(FMath::Abs(Past.Y + 3.2 + 0.4 * Wander) - 0.85) + 0.35 * Ragged) : 0.0;
			Field.Worn = 0.68 * Mowed * Wheels * FMath::SmoothStep(0.4, 0.6, Noise(P / 13.0, 787));
			Field.Dry = Mowed * (0.09 * Laid - 0.2) + 0.4 * Left;
			Field.Light = 1.0 - Mowed * (0.05 + 0.07 * (1.0 - Laid)) - 0.07 * Left;
			break;
		}
		return Field;
	}

	/**
	 * Where a boundary of the country runs on into the square until something ends it (0 to 1): two from the west, to the old hedge
	 * and to the corner of the fence at that hedge's foot, and one from the east to the wood. Let go where the square's sward
	 * begins, they lay on the meadow as dark strokes that led nowhere (2026-12-28).
	 */
	double RunsIn(const FVector2D& P)
	{
		const FBox2D Ways[] = { { { 580.0, 790.0 }, { 608.5, 812.0 } }, { { 580.0, 708.0 }, { 609.5, 738.0 } }, { { 890.0, 832.0 }, { 920.0, 843.0 } } };
		double In = 0.0;
		for (const FBox2D& Way : Ways)
		{
			In = FMath::Max(In, 1.0 - FMath::SmoothStep(-2.0, 0.0, ((P - Way.GetCenter()).GetAbs() - Way.GetExtent()).GetMax()));
		}
		return In;
	}

	/** What a far field is under, by its own draw; common land runs on into the square as it lies. */
	enum class ECrop : uint8 { Common, Plough, Stubble, Mown, Grazed };

	ECrop CropOf(const FFarPlot& Plot)
	{
		const double Kind = Noise(Plot.Key, 132);
		return IsCommon(Plot) ? ECrop::Common : (Kind < 0.18 ? ECrop::Plough : (Kind < 0.42 ? ECrop::Stubble : (Kind < 0.55 ? ECrop::Mown : ECrop::Grazed)));
	}

	/** How rough a far field's grass grows: most of it is green, for a tan plain behind the near pasture looked like the end of the map. */
	double GrownOn(const FFarPlot& Plot)
	{
		const double Kind = Noise(Plot.Key, 132);
		return Kind < 0.78 ? 0.0 : (Kind < 0.86 ? 1.0 : 0.2);
	}

	/** How far (m) in from its boundary a far field's own ground begins, in the middle of the edge. */
	constexpr double FieldBegins = 2.3;

	/**
	 * How much of the land round a point is ploughed, in stubble and in a field's own grass: the mean over a square of 25 m, two
	 * cells of the vertices that carry it past the country's textures, so each share runs evenly from nothing to all across a
	 * field's edge and is a half on it. There the terrain's material finds the edge again (TerrainLayers). Taken at the vertices
	 * alone it ran in teeth as wide as their cells (opening's review, 2026-12-28).
	 */
	FFarField SharesRound(const FVector2D& P)
	{
		constexpr int32 Reach = 2;
		constexpr double Apart = 5.0;
		constexpr double Each = 1.0 / ((2 * Reach + 1) * (2 * Reach + 1));
		FFarField Shares;
		double Grown = 0.0;
		for (int32 Y = -Reach; Y <= Reach; ++Y)
		{
			for (int32 X = -Reach; X <= Reach; ++X)
			{
				// Along the fields' own sides, and each point's edge as wide as the points lie apart, so that they add up to one slope.
				const FVector2D At = P + Turned(FVector2D(X, Y) * Apart, -14.0);
				const FFarPlot Plot = FarPlotAt(At);
				const double Own = Each * FMath::Clamp((FMath::Min(Plot.Edge, RoadDistance(At, 30.0) - 6.5) - FieldBegins) / Apart + 0.5, 0.0, 1.0);
				switch (CropOf(Plot))
				{
				case ECrop::Plough:  Shares.Plough += Own; break;
				case ECrop::Stubble: Shares.Stubble += Own; break;
				case ECrop::Mown:
				case ECrop::Grazed:  Shares.Share += Own; Grown += Own * GrownOn(Plot); break;
				default:             break;
				}
			}
		}
		Shares.Grown = Shares.Share > 0.0 ? Grown / Shares.Share : 0.0;
		return Shares;
	}

	/**
	 * The farmland the woods left open past the playable square (2026-12-24): some fields ploughed, some in stubble, the rest grazed
	 * green, mown, rank or common sward, so from the hamlet the slopes are patchwork, not one lawn. The square's own sward runs out
	 * into the fields that reach into it (IsCommon), as far as their boundaries.
	 * Who glides down over it at 40 to 110 m sees it from as near as the plots of the square, and it was soft clouds of green and tan
	 * without an edge or a sign of use (drop's world, round 3, 2026-12-27). So each boundary is a ditch, a bank or a strip nobody
	 * mows; the tractor's wheels go along it, gates are trodden bare, beasts have a way to their trough, and what is worked shows its
	 * lines, round the edge first and then up and down. All paint, and no way leaves its field: no road, no track.
	 */
	FFarField FarFieldAt(const FVector2D& P)
	{
		const double Past = (P - IronveilMapSlice::Center).GetAbs().GetMax() - 150.0;
		const double Runs = RunsIn(P);
		if (Past <= 0.0 && Runs <= 0.0)
		{
			return CutMeadowAt(P);
		}
		FFarField Field;
		const FFarPlot Plot = FarPlotAt(P);
		// Sharp where the ground's wide textures carry it; past them, where the land's vertices do, 12.5 m apart, as shares and without the marks.
		const FBox2D Country = IronveilMapSlice::CountryArea();
		const double Fine = FMath::SmoothStep(0.0, 50.0, FMath::Min((P - Country.Min).GetMin(), (Country.Max - P).GetMin()));
		const double Ragged = 0.6 * Noise(P / 0.95, 722) + 0.4 * Noise(P / 0.34, 723) - 0.5;
		const double Wander = 1.4 * (Noise(P / 9.0, 785) - 0.5) + 0.8 * (Noise(P / 3.1, 788) - 0.5);
		// The country road is a boundary too: its verge is nobody's field.
		const double Road = RoadDistance(P, 30.0);
		const double Edge = FMath::Min(Plot.Edge, Road - 6.5);
		const double In = Edge + 0.5 * Wander;
		const ECrop Crop = CropOf(Plot);
		const bool bCommon = Crop == ECrop::Common;
		const double Clear = 1.0 - FMath::SmoothStep(FMath::Lerp(-8.0, -6.0, Fine), -2.0, WoodDepth(P) + 3.0 * Fine * Ragged);
		const double Begins = Clear * (bCommon ? FMath::SmoothStep(3.0, 11.0, Past + 10.0 * (Noise(P / 40.0, 771) - 0.5)) : 1.0);
		const double Full = Begins * FMath::SmoothStep(1.9, 2.7, In + 0.5 * Ragged);
		const bool bPlough = Crop == ECrop::Plough;
		const bool bStubble = Crop == ECrop::Stubble;
		const bool bMown = Crop == ECrop::Mown;
		const bool bGrazed = Crop == ECrop::Grazed;
		Field.Plough = bPlough ? Full : 0.0;
		Field.Stubble = bStubble ? 0.9 * Full : 0.0;
		Field.Grown = GrownOn(Plot);
		Field.Share = bMown || bGrazed ? Begins : 0.0;
		if (Fine < 1.0)
		{
			const FFarField Shares = SharesRound(P);
			// The roughness is only seen through its share.
			const double Grown = FMath::Lerp(Shares.Share * Shares.Grown, Field.Share * Field.Grown, Fine);
			Field.PloughRound = 0.9 * Clear * Shares.Plough;
			Field.Plough = FMath::Lerp(Field.PloughRound, Field.Plough, Fine);
			Field.Stubble = FMath::Lerp(0.9 * Clear * Shares.Stubble, Field.Stubble, Fine);
			Field.Share = FMath::Lerp(Clear * Shares.Share, Field.Share, Fine);
			Field.Grown = Field.Share > 0.0 ? FMath::Min(Grown / Field.Share, 1.0) : 0.0;
		}
		if (Fine <= 0.0)
		{
			return Field;
		}

		// Along the boundary: the ditch on its lower side, the bank on its upper, one or both, coming and going in lengths, and grass
		// that is never cut on either; all of it trodden away in a gate.
		const double Line = Fine * FMath::Max(Begins, Clear * Runs) * FMath::SmoothStep(2.2, 4.2, Plot.ToGate) * FMath::SmoothStep(6.8, 8.5, Road);
		const double Off = Plot.Side * Plot.Edge + Wander;
		const double Lengths = Noise(FVector2D(Plot.Along / 14.0, 50.0 * Plot.Bound), 786);
		const double Bank = FMath::Exp(-FMath::Square((Off - 0.7) / 0.85)) * Line * (1.0 - FMath::SmoothStep(0.62, 0.74, Plot.Bound)) * (0.6 + 0.4 * Lengths);
		const double Ditch = (1.0 - FMath::SmoothStep(0.25, 1.15, FMath::Abs(Off + 0.8) + 0.5 * Ragged)) * Line * FMath::SmoothStep(0.3, 0.42, Plot.Bound) * FMath::SmoothStep(0.12, 0.45, Lengths + 0.25 * Ragged);
		const double Rank = (1.0 - FMath::SmoothStep(1.3, 2.7, In + 1.2 * Ragged)) * Line;
		// Under the hedges on it (FarTrees), so their bushes stand on one dark band.
		const double Hedge = PastTheirLand(P) > FarHedgesPast - 10.0 ? (1.0 - FMath::SmoothStep(1.6, 3.2, In + 0.8 * Ragged)) * Line * FMath::SmoothStep(0.33, 0.39, Noise(Turned(P, 9.0) / 46.0, 133)) : 0.0;

		// What feet and wheels have worn, grass left standing in islands over it.
		const double Broken = 1.0 - 0.55 * FMath::SmoothStep(0.45, 0.7, 0.6 * Noise(P / 1.45, 746) + 0.4 * Noise(P / 0.6, 747));
		const double Wheels = bPlough ? 0.0 : (1.0 - FMath::SmoothStep(0.1, 0.55, FMath::Abs(FMath::Abs(In - 4.8 + Wander) - 0.85) + 0.35 * Ragged)) * FMath::SmoothStep(0.38, 0.62, Noise(P / 21.0, 787));
		const double Gate = (1.0 - FMath::SmoothStep(1.2, 5.2, Plot.ToGate + 1.8 * Ragged + 2.4 * (Noise(P / 3.1, 788) - 0.5))) * FMath::SmoothStep(5.0, 8.0, Road);
		const FVector2D Size = Plot.Box.GetSize();
		double Way = 0.0;
		double Trough = 0.0;
		if (bGrazed)
		{
			const FVector2D Stands = Plot.Box.Min + Size * FVector2D(0.3 + 0.4 * Noise(Plot.Key, 781), 0.3 + 0.4 * Noise(Plot.Key, 782));
			const FVector2D Strayed = Plot.In + FVector2D(Noise(P / 17.0, 783) - 0.5, Noise(P / 17.0, 784) - 0.5) * 5.0;
			Way = 1.0 - FMath::SmoothStep(0.2, 0.8, SegmentGap(Strayed, Plot.Gate, Stands) + 0.4 * Ragged);
			Trough = 1.0 - FMath::SmoothStep(0.6, 4.6, FVector2D::Distance(Plot.In, Stands) + 1.6 * Ragged + 2.4 * (Noise(P / 3.1, 788) - 0.5));
		}
		// The sprayer's two wheels up and down the stubble, every 13.5 m. Straight, however the field's sides bend: rows that bend with
		// them read as ripples in sand.
		const double Across = Turned(P, 14.0)[Size.X > Size.Y ? 1 : 0];
		const double Drive = bStubble ? (1.0 - FMath::SmoothStep(0.1, 0.45, FMath::Abs(FMath::Abs(FMath::Frac(Across / 13.5) - 0.5) * 13.5 - 0.9) + 0.25 * Ragged)) * Full * FMath::SmoothStep(7.0, 8.0, Edge)
			* FMath::SmoothStep(0.3, 0.6, Noise(P / 16.0, 794)) : 0.0;
		const double Lines = FMath::Cos(UE_DOUBLE_TWO_PI * ((Edge < 8.0 ? Edge : Across) + 0.5 * Wander) / (bMown ? 7.2 : 3.6));

		Field.Worn = FMath::Max3(Fine * Begins * Broken * FMath::Max(FMath::Max(0.85 * Wheels, 0.9 * Gate), FMath::Max(0.85 * Way, 0.85 * Trough)), 0.5 * Fine * Drive,
			0.5 * Bank * FMath::SmoothStep(0.5, 0.75, Noise(P / 6.0, 795) + 0.3 * Ragged));
		Field.Straw = 0.25 * Bank;
		Field.Dry = Fine * Field.Share * 0.36 * (Noise(Plot.Key, 792) - 0.5) + 0.4 * Bank + 0.5 * Rank * (Noise(P / 2.3, 796) - 0.35) - 0.35 * Ditch + (bMown ? 0.04 * Fine * Full * Lines : 0.0);
		Field.Damp = FMath::Max3(Field.Plough * (0.6 + 0.1 * Lines), 0.3 * Ditch, Fine * Begins * FMath::Max(0.4 * Trough, 0.25 * FMath::Max3(Gate, Wheels, Way)));
		const double Worked = bPlough ? 0.045 : (bStubble ? 0.035 : (bMown ? 0.02 : 0.0));
		// Common land has a shade of its own as well, from where the square's sward has run out into it.
		const double Own = 0.24 * Noise(Plot.Key, 793) * (bCommon ? Begins * FMath::SmoothStep(4.0, 32.0, Past + 14.0 * (Noise(P / 26.0, 799) - 0.5)) : Field.Share);
		Field.Light = (1.0 - Fine * (Worked * Full * (1.0 - Lines) + Own)) * (1.0 - 0.42 * Ditch) * (1.0 - 0.13 * Rank * (1.0 - Bank)) * (1.0 - 0.22 * Hedge);
		return Field;
	}

	/**
	 * The rest of the ground's make-up (FFlatGround::Mix): stone laid on the barn's drive; grass greener where it is mown
	 * and in the ditch, dry and pale in the rank patches; needles under the firs and leaves under the broadleaves; damp in
	 * the ditch's bottom and in the furrows of the plough.
	 */
	FLinearColor Makeup(const FVector2D& P)
	{
		const FFarField Far = FarFieldAt(P);
		const double Grown = FMath::Lerp(Rough(P), Far.Grown, Far.Share);
		double Dry = Grown < 0.35 ? FMath::Lerp(0.42, 0.64, Grown / 0.35) : FMath::Lerp(0.64, 1.0, (Grown - 0.35) / 0.65);
		// A lawn cut all summer is bleached in patches too (gate 2, 2026-12-24: each was one dark green to the foot of its fence).
		Dry += 0.42 * Mown(P) * FMath::SmoothStep(0.5, 0.64, 0.6 * Noise(Turned(P, 19.0) / 2.5, 114) + 0.4 * Noise(P / 1.0, 115));
		const double North = P.Y - RoadYAt(P.X) - RoadWidth * 0.5;
		const double InDitch = RoadDitch(P.X) * (1.0 - FMath::SmoothStep(0.4, 1.8, FMath::Abs(North - 2.75)));
		Dry -= 0.45 * InDitch;
		const IronveilMapPlots::FLand Land = IronveilMapPlots::At(P);
		const double Open = OpenLand(P);
		Dry += 0.6 * Land.Dry * Open * (1.0 - 0.6 * Far.Share);
		// A touch greener past the square, as the land's vertices carry it on from there.
		Dry += Far.Dry - 0.07 * FMath::SmoothStep(150.0, 190.0, (P - IronveilMapSlice::Center).GetAbs().GetMax());
		// Dead grass and chips past the chopping ground's bare middle, not the green of the cottage's lawn.
		Dry = FMath::Lerp(Dry, 0.8, ChoppingGround(P));
		// Thick where the drive leaves the road, then only what the wheels have carried in, coming and going over several metres
		// (2026-12-24: patches a metre across switched it on and off in bands).
		const double Laid = 0.22 + 0.42 * FMath::SmoothStep(0.2, 0.85, 0.7 * Noise(P / 6.5, 98) + 0.3 * Noise(P / 2.6, 99));
		const double Yard = WorkYard(P);
		// Where the side road's tarmac breaks up and the farm track takes over, and carried on down the ruts from there.
		const double Ran = FMath::SmoothStep(746.5, 749.0, P.Y) * (1.0 - FMath::SmoothStep(3.0, 7.5, P.Y - SideRoadEnd + 3.0 * (Noise(P / 1.9, 122) - 0.5)));
		const double RoadEnd = 0.95 * Ran * (1.0 - FMath::SmoothStep(2.6, 4.2, FMath::Abs(P.X - SideRoadX - 0.12 * (P.Y - SideRoadEnd)) + 1.6 * (Noise(P / 1.3, 123) - 0.5)));
		const double Gravel = FMath::Max3(RoadEnd, DriveWear(P) * FMath::Lerp(0.85, Laid, FMath::SmoothStep(1.0, 7.0, North)), 0.6 * Yard * FMath::SmoothStep(0.46, 0.7, 0.7 * Noise(P / 3.3, 105) + 0.3 * Noise(P / 0.9, 106)));
		// The same stands the woods' broadleaves are planted in (Trees).
		const FWood* Wood = nullptr;
		const double Leaning = WoodDepth(P, &Wood) > -6.0 ? Wood->Leaves : 0.0;
		const double Needles = 1.0 - 0.85 * FMath::Min(1.0, FMath::SmoothStep(0.5, 0.62, Noise(P / 24.0, 73)) + Leaning);
		const double Furrow = 0.5 + 0.5 * FMath::Cos(UE_DOUBLE_TWO_PI * (P.Y + 0.35 * (Noise(P / 7.0, 100) - 0.5)) / 0.85);
		// The yards' earth is dark with what is spilled and carried on to it: a quarter darker and browner than a path's, which
		// from the air is as light as the turf and does not show beside it (drop review 2, 2026-12-27).
		const double Spilled = FMath::Max(0.62 * YardFloor(P), 0.55 * YardWear(P)) * FMath::Lerp(0.75, 1.25, Noise(P / 4.8, 152));
		const double Damp = FMath::Max3(0.5 * InDitch * FMath::SmoothStep(0.35, 0.6, Noise(P / 3.4, 101)), 0.62 * Ploughed(P) * Furrow * (0.4 + 0.6 * FMath::SmoothStep(0.15, 0.45, Noise(P / 5.0, 102))),
			FMath::Max(Far.Damp, FMath::Max3(Land.Damp * FMath::Max(Open, Land.Trodden), 0.6 * Yard * FMath::SmoothStep(0.55, 0.72, Noise(P / 2.6, 107)), Spilled)));
		return FLinearColor(static_cast<float>(Gravel), static_cast<float>(FMath::Clamp(Dry, 0.0, 1.0)), static_cast<float>(Needles), static_cast<float>(Damp));
	}

	/** A world location on the ground at a map point, Lift cm over it. */
	FVector OnGround(const FIronveilMapKit& Kit, const FVector2D& Map, float Lift = 0.f)
	{
		return Kit.Geography.GroundAt(Map, Lift);
	}

	/** The world yaw that turns a building's front (its local -Y) to face Facing (a map direction). */
	float YawFacing(const FVector2D& Facing)
	{
		return FMath::RadiansToDegrees(FMath::Atan2(Facing.Y, -Facing.X));
	}

	/** The world yaw a player looks along to face Facing (a map direction): world X is map north, world Y map east. */
	float ViewYaw(const FVector2D& Facing)
	{
		return FMath::RadiansToDegrees(FMath::Atan2(Facing.X, Facing.Y));
	}

	/**
	 * The woods' glades, 0 to 1: patches 2 to 6 m across over about a tenth of the floor where light gets in and grass
	 * grows through the litter (vegetation review 10, 2026-12-22: the grass patches came from the material's 4 m noise and lay in a
	 * grid of cobbles), their edges ragged by a finer, turned read (slice review 10: one read made a lawn 10 m across with
	 * one smooth edge), and by a third at a stride's length (2026-12-23: they still lay on the litter like cut-out lawns).
	 * Read by both the wear and the litter.
	 */
	double Glade(const FVector2D& P)
	{
		return FMath::SmoothStep(0.6, 0.76, 0.54 * Noise(P / 6.5, 46) + 0.29 * Noise(Turned(P, 31.0) / 2.2, 47) + 0.17 * Noise(Turned(P, -14.0) / 0.8, 62));
	}

	/**
	 * How far in from a wood's edge, the edge wandering up to 4 m either way: in lobes 6 to 12 m long,
	 * ragged at a metre or two (slice review 10; review 11, 2026-12-22: at a metre and a half it still read as a straight
	 * line from the ground).
	 */
	double RaggedDepth(double Depth, const FVector2D& P)
	{
		return Depth + 3.0 * (Noise(P / 3.5, 48) - 0.5) + 5.0 * (Noise(Turned(P, 19.0) / 12.0, 49) - 0.5);
	}

	/**
	 * The hamlet's paving (IronveilMapHamlet): the shop's forecourt, the workshop's apron and its ramp, the garage's ramp and
	 * the two strips of its drive. Bare earth under it and a hand's breadth round it, so no tuft grows through a slab: the
	 * grass reads this at 15 cm.
	 */
	double PavingWear(const FVector2D& P)
	{
		const FBox2D Paved[] = { { { 756.1, 718.0 }, { 765.9, 724.5 } }, { { 747.9, 742.2 }, { 753.1, 748.5 } }, { { 752.9, 742.4 }, { 754.4, 748.3 } }, { { 770.7, 705.2 }, { 773.7, 706.5 } },
			{ { 771.15, 706.3 }, { 771.8, 712.8 } }, { { 772.6, 706.3 }, { 773.25, 712.8 } } };
		double Outside = 1.0e6;
		for (const FBox2D& Box : Paved)
		{
			const FVector2D Off = (P - Box.GetCenter()).GetAbs() - Box.GetExtent();
			Outside = FMath::Min(Outside, FMath::Max(Off.X, Off.Y));
		}
		return 1.0 - FMath::SmoothStep(0.02, 0.3, Outside);
	}

	/**
	 * The ground's own wear (R: bare earth): the pasture gate where the tractor turns off the road and through the hedge,
	 * the bale stand, the yard gate, the allotment's gate, the tower's pen and the wheel-worn pull-off on the junction's
	 * corner; each broken up by noise so no edge runs straight.
	 */
	FLinearColor Wear(const FVector2D& P)
	{
		// A worn patch: an ellipse whose edge wanders with the noise, fading out over Feather metres.
		auto Patch = [&P](const FVector2D& Center, const FVector2D& Half, double Feather)
		{
			const FVector2D Scaled((P.X - Center.X) / Half.X, (P.Y - Center.Y) / Half.Y);
			const double Gap = (Scaled.Size() - 1.0) * FMath::Min(Half.X, Half.Y) + 4.0 * (Noise(P / 8.0, 22) - 0.5);
			return 1.0 - FMath::SmoothStep(0.0, Feather, Gap);
		};
		const double Broken = FMath::SmoothStep(0.3, 0.65, 0.6 * Noise(P / 4.0, 21) + 0.4 * Noise(P / 1.5, 23));
		double Worn = 0.0;
		Worn = FMath::Max(Worn, Patch(FVector2D(HedgeGateX, 701.0), FVector2D(3.5, 7.0), 6.0) * 0.6);
		Worn = FMath::Max(Worn, Patch(FVector2D(722.0, 676.0), FVector2D(5.0, 4.0), 6.0) * 0.5);
		Worn = FMath::Max(Worn, Patch(FVector2D(742.5, 744.5), FVector2D(2.5, 2.5), 4.0) * 0.6);
		Worn = FMath::Max(Worn, Patch(FVector2D(737.0, 709.0), FVector2D(4.5, 2.0), 5.0) * 0.45);
		Worn = FMath::Max(Worn, Patch(FVector2D(Allotment.GetCenter().X, Allotment.Min.Y - 1.5), FVector2D(2.0, 2.5), 4.0) * 0.5);
		Worn = FMath::Max(Worn, Patch(TowerCenter + FVector2D(-7.0, -2.0), FVector2D(3.0, 3.0), 6.0) * 0.5);
		// The farmyard trodden between its side gate and the lean-to, and where the car stands.
		Worn = FMath::Max(Worn, Patch(FVector2D(731.0, 747.5), FVector2D(7.0, 3.0), 4.0) * 0.7);
		Worn = FMath::Max(Worn, Patch(FVector2D(735.0, 732.5), FVector2D(3.0, 1.8), 3.0) * 0.75);
		// Where the tracks leave the road and the side road, wheels swinging on and off them; round the trailer and in front
		// of the lean-to (slice review 11, 2026-12-22: the tracks met the tarmac on clean lawn).
		Worn = FMath::Max(Worn, Patch(FVector2D(HedgeGateX, RoadYAt(HedgeGateX) - 5.5), FVector2D(4.0, 2.5), 4.0) * 0.75);
		Worn = FMath::Max(Worn, Patch(FVector2D(SideRoadX + 1.0, SideRoadEnd + 2.5), FVector2D(4.0, 3.0), 4.0) * 0.6);
		Worn = FMath::Max(Worn, Patch(FVector2D(809.5, 740.5), FVector2D(2.2, 3.5), 3.0) * 0.6);
		Worn = FMath::Max(Worn, Patch(FVector2D(777.5, 732.8), FVector2D(3.0, 1.6), 3.0) * 0.65);
		double Dirt = Worn * (0.55 + 0.45 * Broken);
		// Where the logs are split, all round the block and the shed: chips and trodden earth.
		Dirt = FMath::Max(Dirt, 0.85 * ChoppingGround(P));
		Dirt = FMath::Max(Dirt, 0.7 * PoleFoot(P));
		// Strong enough that the ground texture's threshold (M_BD_TerrainDetail) shows earth at every foot and along every
		// path, broken only at its edges (slice review 4, 2026-12-22: at 0.65 and 0.55 they came out a faint tint).
		const double Fine = 0.8 + 0.2 * Noise(P / 1.5, 25);
		Dirt = FMath::Max(Dirt, FootWear(P) * 0.9 * Fine);
		Dirt = FMath::Max(Dirt, FootPath(P) * 0.8 * Fine);
		Dirt = FMath::Max3(Dirt, 0.9 * YardWear(P), 0.8 * TyreArcs(P));
		Dirt = FMath::Max(Dirt, YardFloor(P) * FMath::Lerp(0.7, 0.92, Noise(Turned(P, -18.0) / 2.4, 143)));
		// The headland round each ploughed plot, where the tractor turns and has dragged earth out on to the grass.
		const double Headland = FMath::Min(PlotOutside(P, PloughedPlot), PlotOutside(P, HighPlough));
		if (Headland > -1.0 && Headland < 5.0)
		{
			const double Dragged = 1.0 - FMath::SmoothStep(0.4, 1.0 + 2.8 * Noise(P / 5.2, 146), Headland + 1.2 * (Noise(P / 1.0, 147) - 0.5));
			const double Wheeled = 1.0 - FMath::SmoothStep(0.1, 0.42, FMath::Abs(FMath::Abs(Headland - 2.5) - 0.9) + 0.3 * (Noise(P / 1.2, 148) - 0.5));
			Dirt = FMath::Max3(Dirt, 0.72 * Dragged, 0.62 * Wheeled * FMath::SmoothStep(0.42, 0.62, Noise(P / 8.0, 149)));
		}
		// The plots' lanes and paths run on into the woods and through the yards' corners; the rest of their earth does not, and
		// little of it shows on the road's verge, where only feet cross.
		const double Verge = FMath::Lerp(0.1, 1.0, FMath::SmoothStep(6.5, 10.5, FMath::Abs(P.Y - RoadYAt(P.X))));
		const IronveilMapPlots::FLand Land = IronveilMapPlots::At(P);
		const FFarField Far = FarFieldAt(P);
		Dirt = FMath::Max(Dirt, Land.Earth > 0.0 ? Land.Earth * (1.0 - 0.6 * Far.Share) * (1.0 - Far.Stubble) * FMath::Max(OpenLand(P) * Verge * (1.0 - 0.8 * CutField(P)), Land.Trodden) : 0.0);
		Dirt = FMath::Max(Dirt, DriveWear(P));
		Dirt = FMath::Max(Dirt, CutEarth(P));
		Dirt = FMath::Max(Dirt, PavingWear(P));
		// The woods' floor, needles and leaf litter over bare earth under the crowns, broken by grass in patches a few
		// metres across where the canopy lets light in (slice review 8, 2026-12-22: mown lawn between the trunks).
		const double Wooded = RaggedDepth(WoodDepth(P), P);
		const double Floor = FMath::SmoothStep(-3.0, 3.0, Wooded) * (0.74 - 0.1 * FMath::SmoothStep(4.0, 12.0, Wooded));
		// Mostly floor, the grass kept to the lighter glades (slice review 9, 2026-12-22: lawn patches all through the woods).
		Dirt = FMath::Max(Dirt, Floor * (0.82 + 0.4 * Noise(P / 6.0, 24)) * (1.0 - 0.5 * Glade(P)));
		// The ploughed plots; and the lawns, worn thin in patches a stride or two across.
		Dirt = FMath::Max(Dirt, 0.9 * Ploughed(P));
		Dirt = FMath::Max(Dirt, 0.56 * Mown(P) * FMath::SmoothStep(0.62, 0.72, 0.6 * Noise(Turned(P, -31.0) / 2.1, 116) + 0.4 * Noise(P / 0.8, 117)));
		// The combine's wheelings over the cut fields, a pair every 15 m or so, open earth in a few lengths and wandering as the
		// driver did (2026-12-25: they ran across the fields like ruled lines); and the straw thin in patches where the weeds
		// have come through it.
		const double Cut = CutField(P);
		const double Pass = (P.Y + 9.0 * (Noise(P / 34.0, 58) - 0.5) + 1.6 * (Noise(P / 7.0, 60) - 0.5)) / 15.0;
		const double Wheel = 1.0 - FMath::SmoothStep(0.05, 0.5, FMath::Abs(FMath::Abs(FMath::Frac(Pass) - 0.5) * 15.0 - 0.95) + 0.35 * (Noise(P / 0.9, 61) - 0.5));
		Dirt = FMath::Max(Dirt, 0.7 * Cut * Wheel * FMath::SmoothStep(0.52, 0.76, Noise(FVector2D(P.X / 9.0, FMath::FloorToDouble(Pass)), 59)));
		const double Thin = FMath::SmoothStep(0.56, 0.74, 0.7 * Noise(Turned(P, 21.0) / 10.0, 63) + 0.3 * Noise(P / 2.8, 64));
		const double Field = FMath::Max(Cut * (1.0 - 0.45 * Thin), FMath::Max(Land.Straw, 0.75 * WorkYard(P) * FMath::SmoothStep(0.56, 0.7, 0.6 * Noise(P / 2.1, 108) + 0.4 * Noise(P / 0.6, 109))));
		Dirt = FMath::Max3(Dirt, Far.Plough, Far.Worn);
		// There is no sand here: past the country's textures that channel tells the plough from the earth that lies bare on steep slopes.
		return FLinearColor(static_cast<float>(Dirt), static_cast<float>(Far.PloughRound), 0.f, static_cast<float>(FMath::Max3(Field, Far.Stubble, Far.Straw)));
	}

	/**
	 * How much of the woods' bare floor (Wear) is fallen leaves and needles rather than earth: nearly all of it, a little
	 * thinner in patches a couple of metres across, and none on the trodden paths and the log track (slice review 9,
	 * 2026-12-22: the wood floor read as bare brown earth; 2026-12-23: still a pale one, where a wood's is dark with litter).
	 */
	double Litter(const FVector2D& P)
	{
		const double Floor = FMath::SmoothStep(-3.0, 2.0, RaggedDepth(WoodDepth(P), P));
		const double Patches = FMath::SmoothStep(0.3, 0.5, 0.7 * Noise(P / 2.5, 44) + 0.3 * Noise(P / 0.9, 45));
		return Floor * (0.74 + 0.26 * Patches) * (1.0 - 0.55 * Glade(P)) * (1.0 - FMath::SmoothStep(0.15, 0.45, FMath::Max(PathWear(P), DriveWear(P))));
	}

	/** The cottage's front garden, inside its picket fence and round the house. */
	const FBox2D CottageGarden(FVector2D(783.5, 696.0), FVector2D(796.5, CottageGardenFront + 0.25));

	/** How closely the grass is mown at P (0 to 1): the farmyard, the cottage's garden and the allotment. */
	double Mown(const FVector2D& P)
	{
		double Most = 0.0;
		for (const FBox2D& Yard : { FarmPlot, CottageGarden, Allotment })
		{
			// Left longer toward the fence and run out 2 to 4 m past it (gate 2, 2026-12-24: the lawn was still a rectangle cut
			// off at its fence); a corner is rounded off.
			const FVector2D From = (P - Yard.GetCenter()).GetAbs() - Yard.GetExtent() + FVector2D(2.0, 2.0);
			const double Outside = FVector2D(FMath::Max(From.X, 0.0), FMath::Max(From.Y, 0.0)).Size() + FMath::Min(FMath::Max(From.X, From.Y), 0.0) - 2.0;
			Most = FMath::Max(Most, 1.0 - FMath::SmoothStep(-2.6, 3.8, Outside + 3.4 * (Noise(P / 3.4, 53) - 0.5) + 1.2 * (Noise(P / 1.1, 118) - 0.5)));
		}
		return Most;
	}

	/**
	 * How rough the grass grows (FFlatGround::Data's X): mown in the farmyard, the cottage's garden and the allotment
	 * (0), the common sward elsewhere (0.35), and dry, rank patches 10 to 30 m across over about a third of the open
	 * ground (1), drawn from two noise reads that never line up (slice review 11, 2026-12-22: every lawn one olive-yellow
	 * with tufts spread evenly over it). The terrain material turns the patches to straw; the ground cover gathers its
	 * tufts into them and keeps them off the mown ground.
	 */
	double Rough(const FVector2D& P)
	{
		// A third, 4 m read raggeds their edges (round 12, 2026-12-22: from the air they were smooth blobs).
		const double Patches = 0.5 * Noise(P / 22.0, 50) + 0.3 * Noise(Turned(P, 27.0) / 9.0, 51) + 0.2 * Noise(Turned(P, -41.0) / 4.0, 52);
		const double Rank = 0.35 + 0.65 * FMath::SmoothStep(0.53, 0.63, Patches);
		// The plots that are cut, dug and grazed never grow rank.
		return Rank * (1.0 - Mown(P)) * (1.0 - 0.7 * IronveilMapPlots::At(P).Kept);
	}

	/**
	 * Where the hills stay open right up to their crest (0 to 1): the ways between the woods as seen from the hamlet, each a
	 * bearing and half its width (degrees), its sides wandering.
	 */
	double OpenView(const FVector2D& P)
	{
		const FVector2D Off = P - IronveilMapSlice::Center;
		const double Bearing = FMath::RadiansToDegrees(FMath::Atan2(Off.X, Off.Y)) + 8.0 * (Noise(P / 60.0, 64) - 0.5);
		double Open = 0.0;
		// North up the saddle, north-east between the tower and the East Gate, south-east, down the valley, south-west along the
		// pylons, and north-west.
		for (const FVector2D& View : { FVector2D(4.0, 12.0), FVector2D(37.0, 8.0), FVector2D(118.0, 8.0), FVector2D(196.0, 15.0), FVector2D(236.0, 11.0), FVector2D(302.0, 13.0) })
		{
			Open = FMath::Max(Open, 1.0 - FMath::SmoothStep(View.Y - 5.0, View.Y + 5.0, FMath::Abs(FMath::FindDeltaAngleDegrees(View.X, Bearing))));
		}
		return Open;
	}

	/** The far woods' trees are planted this far out (m from the hamlet); past them the land runs on open to the back hills. */
	constexpr double FarWoodsEnd = 940.0;

	/**
	 * The woods past the playable square (0 to 1): Woodland's own running on from where the planted trees end (about 290 m
	 * from the hamlet), and beyond them blocks of forest a few hundred metres across on the hills, about a tenth of the
	 * land, none in the open views. They closed every skyline from end to end (the owner, 2026-12-24: too many trees
	 * showing); now it is wood, field and bare crest by turns. A cut along the country road. They end with their trees:
	 * painted on past them, they lay on the bare hills as dark patches with nothing to throw them (drop review, 2026-12-25).
	 */
	double FarForest(const FVector2D& P)
	{
		const double Out = FVector2D::Distance(P, IronveilMapSlice::Center);
		if (Out < 284.0)
		{
			return 0.0;
		}
		const double Blocks = 0.7 * Noise(P / 160.0, 60) + 0.3 * Noise(Turned(P, 33.0) / 55.0, 61);
		double Forest = FMath::SmoothStep(0.53, 0.61, Blocks) * FMath::SmoothStep(380.0, 470.0, Out) * (1.0 - 0.95 * OpenView(P));
		// Fields 80 to 200 m across cleared in the forest, so the skyline is woods and open land rather than one wall of
		// trees (round 12, 2026-12-22).
		Forest *= 1.0 - FMath::SmoothStep(0.6, 0.68, Noise(Turned(P, 61.0) / 110.0, 62));
		// None where the aircraft takes off and climbs out.
		Forest *= FMath::SmoothStep(40.0, 60.0, IronveilMapBunker::FlightGap(IronveilMapSlice::Bunker(), P));
		Forest = FMath::Max(Forest, FMath::SmoothStep(-4.0, 4.0, WoodDepth(P)));
		return Forest * FMath::SmoothStep(284.0, 304.0, Out) * (1.0 - FMath::SmoothStep(FarWoodsEnd - 40.0, FarWoodsEnd, Out)) * FMath::SmoothStep(9.0, 14.0, RoadDistance(P, 14.0));
	}

	/** Where trees throw shade, 0 to 1: in the far woods and in the planted ones, up to their very edge. */
	double Shades(const FVector2D& P)
	{
		return FMath::SmoothStep(0.05, 0.45, FMath::Max(FarForest(P), FMath::SmoothStep(-4.0, 4.0, WoodDepth(P)) * FMath::SmoothStep(9.0, 14.0, RoadDistance(P, 14.0))));
	}

	/**
	 * The terrain's extra data (FFlatGround::Data): the grass's roughness, and the far woods' canopy under their cards, with
	 * the shade the woods throw beside them away from the sun: the far ones cast none, and the planted ones' ends 400 m from
	 * the eye, where the terrain's material shows this instead (drop review 2, 2026-12-27: woods without a shadow).
	 */
	FVector2D GroundData(const FVector2D& P)
	{
		// As long as their real shade is on the ground, and as dark; thinner at its end, where only single tops throw it.
		constexpr double TreeHeight = 14.0;
		constexpr double ShadeShares[] = { 0.65, 0.65, 0.62, 0.5 };
		// World X is map north, world Y map east.
		const FVector Sun = IronveilMapArt::SunRotation.Vector();
		const FVector2D Falls = FVector2D(Sun.Y, Sun.X) * (TreeHeight / FMath::Max(-Sun.Z, 0.1));
		double Forest = FarForest(P);
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(ShadeShares); ++Index)
		{
			Forest = FMath::Max(Forest, ShadeShares[Index] * Shades(P - Falls * (Index / 3.0)));
		}
		const FFarField Far = FarFieldAt(P);
		return FVector2D(FMath::Lerp(Rough(P), Far.Grown, Far.Share), Forest);
	}

	/**
	 * A pad levelled into the relief at its own middle's height, still leaning a little with the valley side (Lean of
	 * its fall, 0 to 1) so it does not read as a cut shelf.
	 */
	FGeo::FLevelledArea Pad(const FVector2D& Center, const FVector2D& HalfSize, double Feather, float Worn, float Lean, float Raise = 0.f)
	{
		FGeo::FLevelledArea Area;
		Area.Center = Center;
		Area.HalfSize = HalfSize;
		Area.Height = static_cast<float>(Relief(Center)) + Raise;
		Area.Feather = Feather;
		Area.Worn = Worn;
		Area.Tilt = Uphill * (4.0 * Lean);
		return Area;
	}

	/** Where the slice's own meshes and materials are saved. */
	const TCHAR* const SliceArt = TEXT("/Game/Maps/Slice");

	/**
	 * One of the slice's painted textures (Tools/BuildSliceTextures.py paints them into Local/Sources/Slice), imported
	 * at most Width wide, or the copy saved last time when the painting is not on this machine.
	 */
	UTexture2D* Painted(const TCHAR* File, const TCHAR* SavedName, int32 Width)
	{
		return IronveilMapPhotos::ImportFile(FPaths::ProjectDir() / TEXT("Local/Sources/Slice") / File, SavedName, Width, IronveilMapPhotos::EUse::Color);
	}

	/** M_SL_<Name>: a painting shown as it is on its mesh's own UVs. */
	UMaterialInterface* PaintedMaterial(const TCHAR* Name, UTexture2D* Painting, float Roughness)
	{
		UMaterial* const Material = Painting ? IronveilMapMaterials::New(SliceArt, Name) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		FIronveilMaterialGraph Graph(*Material);
		Graph.Output(Graph.Texture(Painting, Graph.TexCoord(0)), MP_BaseColor);
		Graph.Output(Graph.Scalar(Roughness), MP_Roughness);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/**
	 * The shop's name on a panel for its sign board (FBuildingSpec::SignArt; slice review 7, 2026-12-22: a blank band
	 * read as a blockout): a 100 cm square facing -Y, its painting reading left to right to a player in front (whose
	 * right is the panel's -X). Null when there is no painting.
	 */
	UStaticMesh* ShopSign()
	{
		// Kept whole in memory (128 KB): on a panel stretched nine times its width the streamer judged it a far texture
		// and dropped it to a blur.
		UTexture2D* const Painting = Painted(TEXT("shop_sign.png"), TEXT("T_SL_ShopSign"), 2048);
		if (Painting && !Painting->NeverStream)
		{
			Painting->NeverStream = true;
			Painting->PostEditChange();
			IronveilEditorAssets::SaveAsset(Painting);
		}
		UMaterialInterface* const Material = PaintedMaterial(TEXT("M_SL_ShopSign"), Painting, 0.55f);
		if (!Material)
		{
			return nullptr;
		}
		FIronveilMeshBuilder Panel;
		const FVector3f Facing(0.f, -1.f, 0.f);
		const int32 TopLeft = Panel.AddVertex(FVector3f(50.f, 0.f, 50.f), Facing, FLinearColor::White, FVector2f(0.f, 0.f));
		const int32 TopRight = Panel.AddVertex(FVector3f(-50.f, 0.f, 50.f), Facing, FLinearColor::White, FVector2f(1.f, 0.f));
		const int32 FootRight = Panel.AddVertex(FVector3f(-50.f, 0.f, -50.f), Facing, FLinearColor::White, FVector2f(1.f, 1.f));
		const int32 FootLeft = Panel.AddVertex(FVector3f(50.f, 0.f, -50.f), Facing, FLinearColor::White, FVector2f(0.f, 1.f));
		Panel.AddQuad(0, TopLeft, TopRight, FootRight, FootLeft, Facing);
		return IronveilMeshAssets::SaveStaticMesh(FString(SliceArt) / TEXT("SM_SL_ShopSign"), { &Panel }, { 1.f }, { Material }, EIronveilMeshCollision::None);
	}

	void Shop(FIronveilMapKit& Kit)
	{
		FBuildingSpec Spec;
		Spec.Label = TEXT("Corner shop");
		Spec.Center = ShopCenter;
		Spec.Yaw = YawFacing(FVector2D(0.0, -1.0));
		Spec.Width = ShopWidth;
		Spec.Depth = ShopDepth;
		Spec.Floors = 2;
		Spec.FloorHeight = 330.f;
		// Off-white render on a grey plinth, the slab edges showing, steel windows: the restrained concrete look of the
		// reference's roadside blocks. The stair inside runs on up to a stair house on the parapeted roof, the corner's
		// high point over both roads. Its coping and cornice grey, so the parapet's line shows against the render (slice
		// review 8, 2026-12-22: white on white read as a bare parapet).
		Spec.Wall = EMapSurface::PlasterWhite;
		Spec.Trim = EMapSurface::RenderGrey;
		Spec.Roof = EMapSurface::Concrete;
		Spec.RoofKind = FBuildingSpec::ERoof::Flat;
		Spec.Use = FBuildingSpec::EUse::Store;
		Spec.bShopFront = true;
		Spec.SignLook = EMapSurface::CanvasBlue;
		Spec.SignArt = ShopSign();
		Spec.bRoofAccess = true;
		Spec.Doors = FBuildingSpec::EDoors::Glazed;
		Spec.DoorLook = EMapSurface::PaintBlue;
		Spec.Windows = FBuildingSpec::EWindows::SteelOut;
		Spec.FrameLook = EMapSurface::ConcreteDark;
		Spec.Hood = FBuildingSpec::EHood::Surround;
		Spec.HoodLook = EMapSurface::RenderGrey;
		Spec.FloorBand = FBuildingSpec::EFloorBand::SlabEdge;
		Spec.BandLook = EMapSurface::RenderGrey;
		// A dark concrete base round the foot of the walls (a green one read as grass growing up them); the fascia and the
		// doors carry the shop's one colour, a deep blue against the autumn woods.
		Spec.Socle = EMapSurface::ConcreteDark;
		Spec.SocleHeight = 60.f;
		// Clay tiles below, boards in the flat over it, the stair between them of concrete.
		Spec.FloorLook = EMapSurface::FloorQuarry;
		Spec.UpperFloorLook = EMapSurface::FloorBoards;
		Spec.StairLook = EMapSurface::Concrete;
		Spec.Furnish = IronveilMapRooms::Shop;
		// Cream over a green dado: bare white walls all round read as a room nobody had painted.
		Spec.Interior = EMapSurface::PlasterCream;
		Spec.UpperInterior = EMapSurface::PaperSprig;
		Spec.Dado = EMapSurface::DadoGreen;
		Spec.Fittings = FBuildingSpec::EFittings::Pendant;
		Spec.bGlazed = true;
		Spec.bFittings = true;
		Spec.AwningLook = EMapSurface::CanvasBlue;
		// Curtains and blinds in the flat's windows over the shop, a render pilaster up each corner (slice review 7,
		// 2026-12-22: bare holes into white rooms and knife-sharp corners read as a blockout).
		Spec.bCurtains = true;
		Spec.bBlinds = true;
		Spec.Corners = FBuildingSpec::ECorners::Pilaster;
		Spec.CornerLook = EMapSurface::RenderGrey;
		Spec.WallUnits = 2;
		Spec.bRoofTanks = true;
		Spec.FrontageLook = EMapSurface::Concrete;
		Spec.bDoorLamp = true;
		// Its forecourt is laid stone by stone (IronveilMapHamlet).
		Spec.Frontage = FBuildingSpec::EFrontage::None;
		Spec.FrontStepsWidth = 420.f;
		Spec.Loot = ELootTier::Good;
		Spec.MapColor = FLinearColor(0.82f, 0.8f, 0.76f);
		Building(Kit, Spec);

		// Beside the shop on its east side, where the van unloads: a skip and pallets, chest-high cover off the forecourt.
		const double Front = ShopCenter.Y - ShopDepth / 200.0;
		const double East = ShopCenter.X + ShopWidth / 200.0;
		Kit.Mesh(EMapMesh::Dumpster, FTransform(FRotator(0.f, 94.f, 0.f), OnGround(Kit, FVector2D(East + 1.8, Front + 2.0))), EMapCollision::Block, EMapCull::Prop);
		Kit.Mesh(EMapMesh::PalletStack, FTransform(FRotator(0.f, 81.f, 0.f), OnGround(Kit, FVector2D(East + 1.6, Front + 5.6))), EMapCollision::Block, EMapCull::Prop);
		// A litter bin on the forecourt beside the steps (the shop's own ground, so no free-ground test) and crates along
		// the east wall past the skip: a shop in use (slice review 9, 2026-12-22: the hamlet's yards bare).
		const double West = ShopCenter.X - ShopWidth / 200.0;
		const FVector2D Bin(West + 0.7, Front - 0.9);
		Kit.Mesh(EMapMesh::LitterBin, FTransform(FRotator(0.f, 180.f, 0.f), OnGround(Kit, Bin)), EMapCollision::Block, EMapCull::Small);
		Kit.Reserve(Bin, FVector2D(0.35, 0.35), 0.f, 0.3);
		for (int32 Crate = 0; Crate < 2; ++Crate)
		{
			const FVector2D At(East + 1.2, Front + 8.4 + Crate * 0.75);
			Kit.Mesh(EMapMesh::Crate, FTransform(FRotator(0.f, Crate == 0 ? 6.f : -9.f, 0.f), OnGround(Kit, At)), EMapCollision::Block, EMapCull::Prop);
			Kit.Reserve(At, FVector2D(0.4, 0.4), 0.f, 0.3);
		}
	}

	void Farmhouse(FIronveilMapKit& Kit, FRandomStream& Random)
	{
		FBuildingSpec Spec;
		Spec.Label = TEXT("Farmhouse");
		Spec.Center = FarmhouseCenter;
		Spec.Yaw = YawFacing(FVector2D(0.0, -1.0));
		Spec.Width = 1200.f;
		Spec.Depth = 800.f;
		Spec.Floors = 1;
		Spec.FloorHeight = 320.f;
		// Cream render on an oxide-red base under a red tin roof, white frames, a plank door: a working farm's house.
		Spec.Wall = EMapSurface::PlasterCream;
		Spec.Trim = EMapSurface::PaintWhite;
		Spec.FrameLook = EMapSurface::PaintWhite;
		Spec.Doors = FBuildingSpec::EDoors::Plank;
		Spec.DoorLook = EMapSurface::WoodDark;
		Spec.FloorLook = EMapSurface::FloorBoards;
		Spec.Furnish = IronveilMapRooms::Farmhouse;
		Spec.Interior = EMapSurface::PlasterWhite;
		Spec.Dado = EMapSurface::MatchBoard;
		Spec.DadoHeight = 112.f;
		Spec.Fittings = FBuildingSpec::EFittings::Pendant;
		Spec.bGlazed = true;
		Spec.bFittings = true;
		Spec.FrontageLook = EMapSurface::Paving;
		Spec.Roof = EMapSurface::TinRed;
		Spec.RoofKind = FBuildingSpec::ERoof::Gable;
		Spec.RoofPitch = 18.f;
		Spec.Socle = EMapSurface::RedOxide;
		Spec.SocleHeight = 50.f;
		Spec.Frontage = FBuildingSpec::EFrontage::Path;
		Spec.FrontageDepth = static_cast<float>((FarmhouseCenter.Y - 4.0 - FarmPlot.Min.Y) * 100.0);
		Spec.DoorAt = 0.5f;
		// One room the width of the house, the door in the middle of its front with a window either side, and a canopy over
		// the door (a two-room plan moved the door into one room's front and left one window).
		Spec.Plan = FBuildingSpec::EPlan::SideHall;
		// Curtains and a blind half down in each window, so they read as a lived-in house's and not as holes (slice
		// review 8, 2026-12-22); the openings stay open to see and shoot through.
		Spec.bCurtains = true;
		Spec.bBlinds = true;
		Spec.bDoorCanopy = true;
		Spec.bDoorLamp = true;
		Spec.bGableVents = true;
		Spec.Loot = ELootTier::Medium;
		Spec.MapColor = FLinearColor(0.85f, 0.84f, 0.8f);
		Building(Kit, Spec);

		// The farm's pickup stands in the yard too: see Yards.
		{
			// Firewood stacked against the house's east end, by the yard (slice review 9, 2026-12-22: bare yards).
			for (const double Along : { 0.9, 2.2 })
			{
				const FVector2D Woodpile(FarmhouseCenter.X + 6.75, FarmhouseCenter.Y + Along);
				if (Kit.IsFree(Woodpile, 0.5))
				{
					Kit.Mesh(EMapMesh::WoodStack, FTransform(FRotator(0.f, Along > 1.0 ? 2.f : -1.f, 0.f), OnGround(Kit, Woodpile)), EMapCollision::Block, EMapCull::Prop);
					Kit.Reserve(Woodpile, FVector2D(0.35, 0.65), 0.f, 0.2);
				}
			}
		}

		// The plot's walls and fences in meshes of their own, so each is thinned out by its own distance.
		const FString Buildings = FString(SliceArt) / TEXT("Buildings");
		Kit.EndMerge();
		Kit.BeginMerge(Buildings, TEXT("SL_FarmWalls"));
		using IronveilMapBarriers::ERun;
		using IronveilMapBarriers::FGap;
		const FVector2D SW = FarmPlot.Min;
		const FVector2D NE = FarmPlot.Max;
		const FVector2D SE(NE.X, SW.Y);
		const FVector2D NW(SW.X, NE.Y);
		// The garden wall on the roads' sides: a gate in front of the door, a wide one for the pickup off the side road.
		IronveilMapBarriers::Run(Kit, ERun::GardenWall, SW, SE, { FGap{ FarmhouseCenter.X - SW.X, 1.6 } }, 301);
		IronveilMapBarriers::Run(Kit, ERun::GardenWall, SE, NE, { FGap{ 22.0, 3.6 } }, 302);
		// The garden's gate stands open on to the path, the yard's back against the wall.
		IronveilMapBarriers::GardenGate(Kit, FVector2D(FarmhouseCenter.X - 0.78, SW.Y + 0.1), 5.f, 148.f, EMapSurface::PaintWhite);
		IronveilMapBarriers::FieldGate(Kit, FVector2D(SE.X - 0.2, SE.Y + 23.7), -82.f, 330.f);
		Kit.EndMerge();
		Kit.BeginMerge(Buildings, TEXT("SL_FarmFences"));
		// Board fences behind, the odd board gone.
		IronveilMapBarriers::Run(Kit, ERun::BoardFence, SW, NW, {}, 303, false, 0.05f);
		IronveilMapBarriers::Run(Kit, ERun::BoardFence, NW, NE, { FGap{ 727.0 - NW.X, 3.0 } }, 304, false, 0.05f);
		Kit.EndMerge();
		Kit.BeginMerge(Buildings, TEXT("SL_FarmYard"));

		// The garden path from the foot of the door's steps to the gate, in lengths that follow the ground (the frontage's
		// own paving runs from the gate out to the road; slice review 4, 2026-12-22: lawn between the door and the gate).
		{
			const double From = FarmhouseCenter.Y - 5.0;
			const double To = FarmPlot.Min.Y + 0.1;
			constexpr int32 Lengths = 4;
			for (int32 Piece = 0; Piece < Lengths; ++Piece)
			{
				// Each length tilted to the ground at its two ends (the garden falls toward the gate), so they meet end to end.
				const double Near = FMath::Lerp(From, To, static_cast<double>(Piece) / Lengths);
				const double Far = FMath::Lerp(From, To, static_cast<double>(Piece + 1) / Lengths);
				const float NearZ = static_cast<float>(OnGround(Kit, FVector2D(FarmhouseCenter.X, Near)).Z);
				const float FarZ = static_cast<float>(OnGround(Kit, FVector2D(FarmhouseCenter.X, Far)).Z);
				const float Length = static_cast<float>(FMath::Abs(Far - Near) * 100.0);
				const FVector Mid = OnGround(Kit, FVector2D(FarmhouseCenter.X, (Near + Far) * 0.5));
				const FMapFrame Slab(FVector(Mid.X, Mid.Y, (NearZ + FarZ) * 0.5f), 0.f);
				// The frame's X runs north, from the far (gate) end to the near (door) end.
				const float Pitch = FMath::RadiansToDegrees(FMath::Atan2(NearZ - FarZ, Length));
				Kit.Box(Slab, EMapSurface::Paving, FVector(0.f, 0.f, -13.f), FVector(Length + 4.f, 120.f, 30.f), FRotator(Pitch, 0.f, 0.f).Quaternion(), EMapCollision::Block,
					EMapCull::Prop);
			}
			Kit.Reserve(FVector2D(FarmhouseCenter.X, (From + To) * 0.5), FVector2D(0.7, FMath::Abs(From - To) * 0.5), 0.f, 0.2);
		}

		// The yard beside the house, off the side road's gate: pallets and drums; a washing line and a bench in the front garden.
		{
			const FVector Foot = OnGround(Kit, FVector2D(714.5, 729.0));
			const FMapFrame Line(Foot, 0.f);
			for (const float X : { 0.f, IronveilMapHouseParts::WashingLength })
			{
				Kit.Box(Line, EMapSurface::Metal, FVector(X, 0.f, 95.f), FVector(5.f, 5.f, 205.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
			Kit.Mesh(EMapMesh::Washing, FTransform(Line.Rotation(), Line.World(FVector(0.f, 0.f, 185.f))), EMapCollision::None, EMapCull::Prop);
			Kit.Mesh(EMapMesh::GardenBench, FTransform(FRotator(0.f, YawFacing(FVector2D(0.0, 1.0)), 0.f), OnGround(Kit, FVector2D(730.5, 734.5))), EMapCollision::Block,
				EMapCull::Prop);
		}
		Kit.Mesh(EMapMesh::PalletStack, FTransform(FRotator(0.f, 12.f, 0.f), OnGround(Kit, FVector2D(737.5, 749.5))), EMapCollision::Block, EMapCull::Prop);
		Kit.Mesh(EMapMesh::Pallet, FTransform(FRotator(0.f, 63.f, 0.f), OnGround(Kit, FVector2D(734.6, 750.2))), EMapCollision::Block, EMapCull::Prop);
		for (int32 Drum = 0; Drum < 3; ++Drum)
		{
			Kit.Mesh(EMapMesh::WaterDrum, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), OnGround(Kit, FVector2D(714.0 + Drum * 0.75, 750.6 - (Drum % 2) * 0.6))),
				EMapCollision::Block, EMapCull::Prop);
		}

		// A lean-to against the back fence: a tin roof on four posts over firewood and crates.
		const FVector LeanTo = OnGround(Kit, FVector2D(721.0, 749.8));
		const FMapFrame Shed(LeanTo, YawFacing(FVector2D(0.0, -1.0)));
		for (const float X : { -230.f, 230.f })
		{
			for (const float Y : { -110.f, 110.f })
			{
				const float PostHeight = Y > 0.f ? 230.f : 195.f;
				Kit.Box(Shed, EMapSurface::BoardGrey, FVector(X, Y, PostHeight * 0.5f), FVector(12.f, 12.f, PostHeight), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
		}
		// The roof falls to the front (local +Y is the back, at the fence): a turn about local X lifts +Y for a positive angle.
		Kit.Box(Shed, EMapSurface::TinRust, FVector(0.f, 0.f, 216.f), FVector(520.f, 270.f, 3.f), FQuat(FVector::ForwardVector, FMath::DegreesToRadians(9.f)),
			EMapCollision::Block, EMapCull::Prop);
		for (int32 Row = 0; Row < 3; ++Row)
		{
			Kit.Box(Shed, EMapSurface::WoodDark, FVector(-80.f, 60.f, 25.f + Row * 38.f), FVector(260.f, 90.f, 36.f), FQuat(FVector::ForwardVector, FMath::DegreesToRadians(Row * 2.f)),
				EMapCollision::Block, EMapCull::Prop);
		}
		IronveilMapBuild::FurnitureCrates(Kit, Shed.Child(FVector(150.f, 30.f, 0.f), 8.f));
		// The loot in front of the firewood, clear of the crates.
		Kit.Loot(Shed.World(FVector(-150.f, -60.f, 0.f)), ELootTier::Basic, Random);
	}

	/**
	 * The barn: ribbed teal cladding on a dark concrete plinth under a grey tin roof, open inside (a store), a plank side
	 * door and beside it the closed roller door the tractor backs up to. Returns its apron's middle, on its top.
	 */
	FVector Barn(FIronveilMapKit& Kit)
	{
		FBuildingSpec Spec;
		Spec.Label = TEXT("Barn");
		Spec.Center = BarnCenter;
		Spec.Yaw = YawFacing(FVector2D(0.0, -1.0));
		Spec.Width = 1400.f;
		Spec.Depth = 900.f;
		Spec.Floors = 1;
		Spec.FloorHeight = 480.f;
		Spec.Wall = EMapSurface::CladTeal;
		Spec.Trim = EMapSurface::Galvanised;
		Spec.Roof = EMapSurface::TinGrey;
		Spec.RoofKind = FBuildingSpec::ERoof::Gable;
		Spec.RoofPitch = 15.f;
		Spec.Socle = EMapSurface::ConcreteDark;
		Spec.SocleHeight = 40.f;
		Spec.Use = FBuildingSpec::EUse::Store;
		Spec.Plan = FBuildingSpec::EPlan::Open;
		Spec.Windows = FBuildingSpec::EWindows::None;
		Spec.Doors = FBuildingSpec::EDoors::Plank;
		Spec.DoorLook = EMapSurface::WoodDark;
		Spec.DoorAt = 0.78f;
		// Trodden dark: raw concrete under an open door outshone everything standing on it.
		Spec.FloorLook = EMapSurface::ConcreteDark;
		Spec.Furnish = IronveilMapRooms::Barn;
		Spec.Interior = EMapSurface::CladTeal;
		Spec.OpenWindows = FBuildingSpec::EOpenWindows::Mixed;
		Spec.Fittings = FBuildingSpec::EFittings::Pendant;
		Spec.bFittings = true;
		Spec.Frontage = FBuildingSpec::EFrontage::Landing;
		Spec.FrontageLook = EMapSurface::Concrete;
		Spec.Loot = ELootTier::Good;
		Spec.MapColor = FLinearColor(0.3f, 0.42f, 0.4f);
		// The roller door, closed: its slats in a steel frame on the front wall east of the side door, its box over it.
		constexpr float DoorX = -250.f;
		constexpr float DoorWidth = 400.f;
		constexpr float DoorHeight = 390.f;
		Spec.FrontBlanks.Add(FVector2f(DoorX, DoorWidth + 30.f));
		Building(Kit, Spec);
		const FMapFrame Front(OnGround(Kit, BarnCenter), Spec.Yaw);
		const float WallY = -Spec.Depth * 0.5f;
		Kit.Box(Front, EMapSurface::Shutter, FVector(DoorX, WallY - 3.f, DoorHeight * 0.5f), FVector(DoorWidth, 6.f, DoorHeight), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		for (const float Side : { -1.f, 1.f })
		{
			Kit.Box(Front, EMapSurface::Galvanised, FVector(DoorX + Side * (DoorWidth * 0.5f + 6.f), WallY - 6.f, DoorHeight * 0.5f + 10.f), FVector(12.f, 12.f, DoorHeight + 20.f),
				FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		}
		Kit.Box(Front, EMapSurface::TinGrey, FVector(DoorX, WallY - 16.f, DoorHeight + 28.f), FVector(DoorWidth + 30.f, 32.f, 36.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		// Mud splashed up its foot, and the concrete apron the tractor stands on in front of it, a hand's breadth proud of
		// the ground (slice review 4, 2026-12-22: lawn ran right up to a clean white door).
		Kit.Box(Front, EMapSurface::Earth, FVector(DoorX, WallY - 6.5f, 15.f), FVector(DoorWidth - 4.f, 1.f, 30.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		// The apron reaches past the levelled pad on to ground that still rises toward the road, so its top is set a few
		// centimetres over the highest ground under it and its foot under the lowest (slice review 5, 2026-12-22: laid
		// level with the barn's floor it was buried but for a sliver at the door).
		constexpr float ApronLength = 600.f;
		constexpr float ApronDepth = 400.f;
		const float ApronY = WallY - ApronDepth * 0.5f;
		float High = -UE_BIG_NUMBER;
		float Low = UE_BIG_NUMBER;
		for (const float AlongX : { -0.5f, 0.f, 0.5f })
		{
			for (const float AlongY : { -0.5f, 0.f, 0.5f })
			{
				const FVector World = Front.World(FVector(DoorX + AlongX * ApronLength, ApronY + AlongY * ApronDepth, 0.f));
				const float Z = static_cast<float>(OnGround(Kit, FIronveilMapGeography::FromWorld2D(FVector2D(World))).Z - World.Z);
				High = FMath::Max(High, Z);
				Low = FMath::Min(Low, Z);
			}
		}
		const float Top = High + 8.f;
		const float Foot = Low - 20.f;
		Kit.Box(Front, EMapSurface::Concrete, FVector(DoorX, ApronY, (Top + Foot) * 0.5f), FVector(ApronLength, ApronDepth, Top - Foot), FQuat::Identity, EMapCollision::Block,
			EMapCull::Prop);

		// The loft door high in the west gable end (the frame's +X), shut, in a plank frame, the hoist beam over it (slice
		// review 6, 2026-12-22: the barn's blank ends read as a blockout).
		const float EndX = Spec.Width * 0.5f;
		constexpr float LoftFoot = 310.f;
		constexpr float LoftWidth = 140.f;
		constexpr float LoftHeight = 125.f;
		Kit.Box(Front, EMapSurface::WoodDark, FVector(EndX + 3.f, 0.f, LoftFoot + LoftHeight * 0.5f), FVector(6.f, LoftWidth, LoftHeight), FQuat::Identity, EMapCollision::None,
			EMapCull::Prop);
		for (const float Side : { -1.f, 1.f })
		{
			Kit.Box(Front, EMapSurface::BoardGrey, FVector(EndX + 5.f, Side * (LoftWidth * 0.5f + 5.f), LoftFoot + LoftHeight * 0.5f + 4.f), FVector(8.f, 10.f, LoftHeight + 18.f),
				FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		}
		Kit.Box(Front, EMapSurface::BoardGrey, FVector(EndX + 5.f, 0.f, LoftFoot + LoftHeight + 8.f), FVector(8.f, LoftWidth + 30.f, 10.f), FQuat::Identity, EMapCollision::None,
			EMapCull::Prop);
		Kit.Box(Front, EMapSurface::BoardGrey, FVector(EndX + 7.f, 0.f, LoftFoot - 4.f), FVector(12.f, LoftWidth + 30.f, 8.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Kit.Box(Front, EMapSurface::WoodDark, FVector(EndX + 35.f, 0.f, LoftFoot + LoftHeight + 45.f), FVector(70.f, 14.f, 16.f), FQuat::Identity, EMapCollision::None,
			EMapCull::Prop);

		// Pallets and drums stacked against the west end: cover between the hut and the barn (slice review 6).
		const FVector2D West(BarnCenter.X - Spec.Width / 200.0 - 1.6, BarnCenter.Y - 1.5);
		Kit.Mesh(EMapMesh::PalletStack, FTransform(FRotator(0.f, 84.f, 0.f), OnGround(Kit, West)), EMapCollision::Block, EMapCull::Prop);
		Kit.Mesh(EMapMesh::WaterDrum, FTransform(FRotator(0.f, 25.f, 0.f), OnGround(Kit, West + FVector2D(0.3, 2.6))), EMapCollision::Block, EMapCull::Prop);
		Kit.Mesh(EMapMesh::WaterDrum, FTransform(FRotator(0.f, 160.f, 0.f), OnGround(Kit, West + FVector2D(-0.4, 3.3))), EMapCollision::Block, EMapCull::Prop);

		// The drive kept clear from the road to the forecourt, so the lawn's tufts (on the cover map's 3.125 m cells,
		// coarser than the ruts) stop short of it and no band of them hides the ruts' end (slice reviews 7 and 8,
		// 2026-12-22).
		const double DriveFrom = RoadYAt(BarnCenter.X + 2.5) + 3.0;
		const double DriveTo = BarnCenter.Y - 4.5 - 8.0;
		Kit.Reserve(FVector2D(BarnCenter.X + 2.5, (DriveFrom + DriveTo) * 0.5), FVector2D(2.2, (DriveTo - DriveFrom) * 0.5), 0.f, 0.5);
		return Front.World(FVector(DoorX, ApronY, Top));
	}

	/** A board shed with a rusty tin roof, shut (not enterable): the fields' tools. */
	void Shed(FIronveilMapKit& Kit)
	{
		FBuildingSpec Spec;
		Spec.Label = TEXT("Shed");
		Spec.Center = ShedCenter;
		Spec.Yaw = YawFacing(FVector2D(1.0, 0.0));
		Spec.Width = 300.f;
		Spec.Depth = 250.f;
		Spec.Floors = 1;
		Spec.FloorHeight = 240.f;
		Spec.Wall = EMapSurface::BoardGrey;
		Spec.Trim = EMapSurface::WoodDark;
		Spec.Roof = EMapSurface::TinRust;
		Spec.RoofKind = FBuildingSpec::ERoof::Gable;
		Spec.RoofPitch = 20.f;
		Spec.Socle = EMapSurface::ConcreteDark;
		Spec.SocleHeight = 20.f;
		Spec.Doors = FBuildingSpec::EDoors::Plank;
		Spec.DoorLook = EMapSurface::WoodDark;
		Spec.Windows = FBuildingSpec::EWindows::Board;
		Spec.Frontage = FBuildingSpec::EFrontage::None;
		Spec.bEnterable = false;
		Spec.bFittings = true;
		Spec.bBackDoor = false;
		Spec.LootSpotsPerFloor = 0;
		Spec.MapColor = FLinearColor(0.5f, 0.48f, 0.44f);
		Building(Kit, Spec);
	}

	/** A range of hills standing round the valley: where its crest runs, how high, how far down it reaches. */
	struct FRange
	{
		double Crest;
		double Wander;
		double Low;
		double High;
		double Front;
		/** How much larger than life its trees are drawn. */
		float TreeScale;
		/** Rows of tree stands down its face, the last at about a tenth of the way for each past the second. */
		int32 StandRows;
		int32 Seed;
	};

	/**
	 * Two ranges of wooded hills behind the far woods, 1.6 and 3.2 km out (gate 0, 2026-12-23: the far woods' tops drew one
	 * level line under the sky): the haze over them deepens range by range, so the valley has a distance. Each a ridge
	 * falling to the front, coloured as mixed wood, with rows of tree stands (IronveilMapConifers' pictures) down its face
	 * and along its crest, so its skyline is tree tops; about a third of it cleared to pasture a few hundred metres at
	 * a time, over the crest too, so tree tops and bare hill take turns under the sky. In eight sectors a range; no collision, no shadow.
	 */
	void BackHills(FIronveilMapKit& Kit, const IronveilMapConifers::FFarWoods& Far)
	{
		UMaterial* const Slope = IronveilMapMaterials::New(SliceArt, TEXT("M_SL_BackHills"));
		if (!Slope)
		{
			return;
		}
		// Kit.Clump places it as an instance; without this the phone and PC draw the engine's grey grid instead.
		IronveilMapMaterials::UseOnInstances(Slope);
		{
			FIronveilMaterialGraph Graph(*Slope);
			Graph.Output(Graph.Mask(Graph.VertexColor(), true, true, true), MP_BaseColor);
			Graph.Output(Graph.Scalar(1.f), MP_Roughness);
			Graph.Output(Graph.Scalar(0.f), MP_Specular);
			if (!IronveilMapMaterials::Finish(Slope, Graph))
			{
				return;
			}
		}
		const FRange Ranges[] = {
			{ 1600.0, 160.0, 70.0, 205.0, 520.0, 1.3f, 11, 81 },
			{ 3200.0, 260.0, 150.0, 430.0, 900.0, 2.2f, 9, 91 } };
		constexpr int32 Sectors = 8;
		constexpr int32 StepsPerSector = 24;
		constexpr int32 Rows = 11;
		const FVector Origin = FVector(FIronveilMapGeography::ToWorld2D(IronveilMapSlice::Center), 0.0);
		FRandomStream Random(2053);
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Ranges); ++Index)
		{
			const FRange& Range = Ranges[Index];
			// Round the compass on a circle through the noise, so the range closes on itself without a seam.
			auto Round = [&Range](double Angle, double Bumps, int32 Seed) { return Noise(FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Bumps + FVector2D(50.0, 50.0), Range.Seed + Seed); };
			auto HeightAt = [&](double Angle)
			{
				const double Peaks = 0.6 * Round(Angle, 1.7, 0) + 0.28 * Round(Angle, 4.6, 1) + 0.12 * Round(Angle, 13.0, 2);
				return FMath::Lerp(Range.Low, Range.High, FMath::SmoothStep(0.22, 0.8, Peaks));
			};
			// Metres from the hamlet and up, Down of the way from the crest (0) to the foot (1); past the crest (below 0) it
			// falls away behind.
			auto PointAt = [&](double Angle, double Down)
			{
				const double Crest = Range.Crest + Range.Wander * (2.0 * Round(Angle, 2.3, 3) - 1.0);
				// Broad spurs that lean as they come down: narrower than the mesh's own steps and straight from crest to foot, they
				// stood on the slope as bars of light and shade.
				const double Spur = (Round(Angle, 8.0 - 3.0 * Down, 4) - 0.5) * 2.0 * FMath::Sin(UE_DOUBLE_PI * FMath::Clamp(Down, 0.0, 1.0));
				const double Out = Crest - Range.Front * Down + Range.Front * 0.13 * Spur;
				const double Up = HeightAt(Angle) * (Down < 0.0 ? 1.0 + Down : FMath::Lerp(1.0 - Down, FMath::Square(1.0 - Down), 0.45)) - 12.0;
				return FVector3f(FMath::Cos(Angle) * Out * 100.0, FMath::Sin(Angle) * Out * 100.0, Up * 100.0);
			};
			// The same round the compass and down the slope at once: seen from the plane, a colour that only changed along the
			// ridge ran down it in stripes.
			auto Patches = [&Round](double Angle, double Down, double Bumps, int32 Seed) { return Round(Angle, Bumps - 4.5 * Down, Seed); };
			// How far the wood is cleared, 0 to 1: about a quarter of the slope and never far along at a time, or in the haze it
			// is one bare smooth slope that looks like snow. Fields as long down the slope as along it: cleared from crest to foot
			// they hung on the hills like curtains of light (drop review, 2026-12-25). Hardly any at the foot: seen from the
			// air they were pale blots there, too close together for the mesh to give them an edge (drop gate 2, 2026-12-27).
			auto Cleared = [&Patches](double Angle, double Down)
			{
				return FMath::SmoothStep(0.6, 0.67, 0.55 * Patches(Angle, Down, 15.0, 14) + 0.45 * Patches(Angle, Down, 26.0, 15)) * (1.0 - 0.85 * FMath::SmoothStep(0.4, 0.6, Down));
			};
			for (int32 Sector = 0; Sector < Sectors; ++Sector)
			{
				const double From = 2.0 * UE_DOUBLE_PI * Sector / Sectors;
				const double Turn = 2.0 * UE_DOUBLE_PI / Sectors;
				FIronveilMeshBuilder Mesh(2);
				TArray<int32> Grid;
				for (int32 Step = 0; Step <= StepsPerSector; ++Step)
				{
					const double Angle = From + Turn * Step / StepsPerSector;
					for (int32 Row = 0; Row < Rows; ++Row)
					{
						const double Down = Row == 0 ? -0.3 : static_cast<double>(Row - 1) / (Rows - 2);
						const FVector3f Along = PointAt(Angle + 0.01, Down) - PointAt(Angle - 0.01, Down);
						const FVector3f Fall = PointAt(Angle, Down + 0.05) - PointAt(Angle, Down - 0.05);
						FVector3f Normal = FVector3f::CrossProduct(Along, Fall).GetSafeNormal();
						Normal = Normal.Z < 0.f ? -Normal : Normal;
						// Dark, as wooded land is: the plane looks down on the ground between the stands.
						const double Autumn = FMath::SmoothStep(0.52, 0.66, Patches(Angle, Down, 30.0, 5));
						const FLinearColor Wood = FMath::Lerp(FLinearColor(0.002f, 0.004f, 0.002f), FLinearColor(0.012f, 0.006f, 0.003f), static_cast<float>(0.55 * Autumn));
						const FLinearColor Pasture = FMath::Lerp(FLinearColor(0.009f, 0.013f, 0.004f), FLinearColor(0.022f, 0.018f, 0.008f), static_cast<float>(FMath::SmoothStep(0.45, 0.55, Patches(Angle, Down, 26.0, 20))));
						Grid.Add(Mesh.AddVertex(PointAt(Angle, Down), Normal, FMath::Lerp(Wood, Pasture, static_cast<float>(Cleared(Angle, Down)))));
					}
				}
				for (int32 Step = 0; Step < StepsPerSector; ++Step)
				{
					for (int32 Row = 0; Row + 1 < Rows; ++Row)
					{
						const int32 A = Step * Rows + Row;
						Mesh.AddQuad(0, Grid[A], Grid[A + 1], Grid[A + Rows + 1], Grid[A + Rows], FVector3f::UpVector);
					}
				}
				// Whole stands (IronveilMapConifers' pictures, 37 m of trees to a card), row below row to the foot, or on the far
				// range to where the near one hides it from the plane: they ended halfway down, where the near woods hide the slope
				// from the ground, and from the air its bare lower half was a dark band round the land. Along the crest close behind
				// each other, so no sky shows between their trunks, then wider.
				for (int32 Row = 0; Row < Range.StandRows; ++Row)
				{
					const double AngleStep = (Row < 3 ? 22.0 : 30.0) * Range.TreeScale / Range.Crest;
					for (double Angle = From; Angle < From + Turn; Angle += AngleStep * Random.FRandRange(0.6, 1.2))
					{
						const double Down = Row < 3 ? 0.016 * Row + Random.FRandRange(0.0, 0.012) : FMath::Clamp(0.11 * (Row - 2) + Random.FRandRange(-0.05, 0.05), 0.0, 1.0);
						const float Scale = Range.TreeScale * Random.FRandRange(0.8f, 1.3f);
						// Cleared land stays bare: rows of trees a third the wood's height, strewn over it one by one, hung there as dark
						// dashes (drop review 2, 2026-12-27).
						if (Random.FRand() < Cleared(Angle, Down))
						{
							continue;
						}
						const FVector3f Foot = PointAt(Angle, Down) - FVector3f(0.f, 0.f, 150.f * Scale);
						// The card's right as seen from the valley, and how the crest climbs along it.
						const float Yaw = static_cast<float>(Angle) + UE_HALF_PI;
						const FVector3f Next = PointAt(Angle + 0.004, Down) - PointAt(Angle - 0.004, Down);
						const float Climb = static_cast<float>(Next.Z / FMath::Max(FVector2f(Next.X, Next.Y).Size(), 1.f));
						const bool bAutumn = Random.FRand() < FMath::SmoothStep(0.5, 0.64, Round(Angle, 30.0, 6 + Row));
						const float Light = Random.FRandRange(0.78f, 1.f);
						IronveilMapTreeCards::AddCard(Mesh, 1, Far.Stands[(bAutumn ? 2 : 0) + Random.RandRange(0, 1)], Foot, Yaw + Random.FRandRange(-0.12f, 0.12f), Scale, Random.FRand() < 0.5f, FLinearColor(Light, Light, Light), Climb);
					}
				}
				UStaticMesh* const Saved = IronveilMeshAssets::SaveStaticMesh(FString(SliceArt) / FString::Printf(TEXT("FarTrees/SM_SL_BackHills_%d%d"), Index, Sector), { &Mesh }, { 1.f },
					{ Slope, Far.Material }, EIronveilMeshCollision::None);
				if (Saved)
				{
					Kit.Clump(Saved, FTransform(Origin), EMapCull::Never, false);
				}
			}
		}
	}

	/**
	 * The woods on the hills round the slice, past the planted trees (FarForest): from 285 m out single trees, each two
	 * crossed cards with the near trees' own pictures (IronveilMapConifers); from 430 m, where no two trunks can be told
	 * apart, whole stands 37 m long on one card, facing the hamlet (those near the strip half to its lens) and following the
	 * slope, in rows that close behind each other into one forest; and along the far fields' boundaries (FarPlotAt) hedges with
	 * a tree here and there. Merged into twelve meshes, one for each 30-degree sector round the hamlet, so they cost a handful
	 * of draw calls; no shadows, drawn at any distance.
	 */
	void FarTrees(FIronveilMapKit& Kit)
	{
		const IronveilMapConifers::FFarWoods& Far = IronveilMapConifers::FarWoods();
		if (!Far.Material || Far.Conifers.Num() == 0 || Far.Stands.Num() < 4)
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("Brackenford: no pictures of the trees for the far woods."));
			return;
		}
		constexpr int32 Sectors = 12;
		constexpr double Inner = 285.0;
		constexpr double Singles = 430.0;
		constexpr double Outer = FarWoodsEnd;
		// They cast no shadow and none falls on them: their feet are painted dark instead (drop review, 2026-12-25: flat cut-outs).
		constexpr float FootShade = 0.4f;
		TArray<FIronveilMeshBuilder> Meshes;
		Meshes.SetNum(Sectors);
		TArray<FVector> Origins;
		for (int32 Sector = 0; Sector < Sectors; ++Sector)
		{
			const double Angle = (Sector + 0.5) * 2.0 * UE_DOUBLE_PI / Sectors - UE_DOUBLE_PI;
			Origins.Add(OnGround(Kit, IronveilMapSlice::Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * 600.0));
		}
		auto SectorOf = [](const FVector2D& D) { return FMath::Clamp(static_cast<int32>((FMath::Atan2(D.Y, D.X) + UE_DOUBLE_PI) / (2.0 * UE_DOUBLE_PI) * Sectors), 0, Sectors - 1); };
		// Broadleaves in stands of their own 40 to 60 m across, never one alone (picked one by one they speckled the skyline).
		auto Leafy = [](const FVector2D& At) { return FMath::SmoothStep(0.6, 0.66, Noise(Turned(At, 17.0) / 55.0, 63)); };
		FRandomStream Random(2041);
		// How broad each is for its height, on a stream of its own: the same dozen pictures, but no row of one narrow cone.
		FRandomStream Breadths(2043);
		int32 Trees = 0;
		int32 Stands = 0;
		constexpr double Step = 8.0;
		for (double Y = IronveilMapSlice::Center.Y - Singles; Y <= IronveilMapSlice::Center.Y + Singles; Y += Step)
		{
			for (double X = IronveilMapSlice::Center.X - Singles; X <= IronveilMapSlice::Center.X + Singles; X += Step)
			{
				const FVector2D At = FVector2D(X, Y) + FVector2D(Random.FRandRange(-3.4, 3.4), Random.FRandRange(-3.4, 3.4));
				const FVector2D D = At - IronveilMapSlice::Center;
				const double Forest = D.Size() < Inner || D.Size() > Singles ? 0.0 : FarForest(At);
				if (Forest <= 0.02 || Random.FRand() > Forest)
				{
					continue;
				}
				const int32 Sector = SectorOf(D);
				// The foot sunk half a metre, so on the far ground's coarse triangles no tree stands on air.
				const FVector3f Foot(OnGround(Kit, At, -50.f) - Origins[Sector]);
				const float Light = Random.FRandRange(0.8f, 1.f);
				const float Warm = Random.FRandRange(-0.05f, 0.05f);
				const FLinearColor Tint(Light * (1.f + Warm), Light, Light * (1.f - Warm));
				const float Yaw = Random.FRandRange(0.f, UE_PI);
				const bool bMirror = Random.FRand() < 0.5f;
				// Firs between them even in the thick of a stand: closed ones lay on the hills as long pale strips.
				if (Far.Broadleaves.Num() && Random.FRand() < 0.62 * Leafy(At))
				{
					const IronveilMapTreeCards::FCell& Picture = Far.Broadleaves[Random.RandRange(0, Far.Broadleaves.Num() - 1)];
					const float Scale = Random.FRandRange(0.9f, 1.25f);
					IronveilMapTreeCards::AddCard(Meshes[Sector], 0, Picture, Foot, Yaw, Scale, bMirror, Tint, 0.f, 1.f, FootShade);
					IronveilMapTreeCards::AddCard(Meshes[Sector], 0, Picture, Foot, Yaw + UE_HALF_PI, Scale, !bMirror, Tint, 0.f, 1.f, FootShade);
				}
				else
				{
					const auto& Picture = Far.Conifers[Random.RandRange(0, Far.Conifers.Num() - 1)];
					const float Scale = Random.FRandRange(0.85f, 1.25f);
					const float Wide = Breadths.FRandRange(0.82f, 1.3f);
					IronveilMapTreeCards::AddCard(Meshes[Sector], 0, Picture.Key, Foot, Yaw, Scale, bMirror, Tint, 0.f, Wide, FootShade);
					IronveilMapTreeCards::AddCard(Meshes[Sector], 0, Picture.Value, Foot, Yaw + UE_HALF_PI, Scale, bMirror, Tint, 0.f, Wide, FootShade);
				}
				++Trees;
			}
		}
		// Where the lens beside the strip stands (IronveilDepartureView::OperatorAt): it saw two of the stands facing the hamlet at under a
		// third of their width, their trees squeezed into thin dark columns (plant review 8). Those near it face halfway between the two.
		const FVector2D StripLens = IronveilMapSlice::Bunker().ToMap(FVector2D(270.0, -18.5));
		for (double Out = Singles - 6.0; Out < Outer; Out += 18.0)
		{
			const double Turn = 27.0 / Out;
			for (double Angle = Random.FRandRange(0.0, Turn); Angle < 2.0 * UE_DOUBLE_PI; Angle += Turn * Random.FRandRange(0.8, 1.2))
			{
				const FVector2D D = FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * (Out + Random.FRandRange(-7.0, 7.0));
				const FVector2D At = IronveilMapSlice::Center + D;
				const double Forest = FarForest(At);
				if (Forest <= 0.1 || Random.FRand() > Forest)
				{
					continue;
				}
				const int32 Sector = SectorOf(D);
				const FVector3f Foot(OnGround(Kit, At, -120.f) - Origins[Sector]);
				const FVector2D Inward = -D.GetSafeNormal();
				// A card is as good from behind, so it never turns by more than 45 degrees.
				FVector2D ToLens = (StripLens - At).GetSafeNormal();
				ToLens *= FVector2D::DotProduct(ToLens, Inward) < 0.0 ? -1.0 : 1.0;
				const FVector2D Facing = (Inward + ToLens * (1.0 - FMath::SmoothStep(450.0, 650.0, FVector2D::Distance(StripLens, At)))).GetSafeNormal();
				// The card's right as seen from where it faces: world X is map north, world Y map east.
				const FVector2D Right(-Facing.Y, Facing.X);
				const float Yaw = static_cast<float>(FMath::Atan2(Right.X, Right.Y));
				// Heights are centimetres, the 30 m between them 3,000.
				const float Climb = static_cast<float>((Kit.Geography.HeightAt(At + Right * 15.0) - Kit.Geography.HeightAt(At - Right * 15.0)) / 3000.0);
				const float Light = Random.FRandRange(0.8f, 1.f);
				const bool bAutumn = Random.FRand() < 0.5 * Leafy(At);
				IronveilMapTreeCards::AddCard(Meshes[Sector], 0, Far.Stands[(bAutumn ? 2 : 0) + Random.RandRange(0, 1)], Foot, Yaw + Random.FRandRange(-0.15f, 0.15f), Random.FRandRange(0.9f, 1.25f),
					Random.FRand() < 0.5f, FLinearColor(Light, Light, Light), Climb, 1.f, FootShade);
				++Stands;
			}
		}
		// The hedges, on a stream of their own: a broadleaf's picture a third its size and sunk to its crown is a bush.
		FRandomStream Hedging(2093);
		// Close enough to run together into a line. From 75 m past the players' land they were flat dark boards to whoever stood at its
		// edge (2026-12-25). Nor any where the aircraft takes off: the long lens beside the strip draws what stands behind it three times
		// nearer, and 35 m off they filled the picture as black boards (plant review 7). Real trees stand there (Trees).
		constexpr double OffTheStrip = 150.0;
		constexpr double Hedged = 560.0;
		constexpr double Apart = 3.2;
		int32 Hedges = 0;
		auto Bush = [&](const FVector2D& At, FRandomStream& Draws)
		{
			// None in a gate.
			const FFarPlot Plot = FarPlotAt(At);
			if (Plot.Edge > 1.9 || Plot.ToGate < 3.5 || Noise(Turned(At, 9.0) / 46.0, 133) < 0.36 || WoodDepth(At) > -4.0 || FarForest(At) > 0.1 || RoadDistance(At, 14.0) < 13.0)
			{
				return;
			}
			const int32 Sector = SectorOf(At - IronveilMapSlice::Center);
			const bool bTree = Draws.FRand() < 0.06f;
			const float Scale = bTree ? Draws.FRandRange(0.75f, 1.15f) : Draws.FRandRange(0.24f, 0.44f);
			const IronveilMapTreeCards::FCell& Picture = Far.Broadleaves[Draws.RandRange(0, Far.Broadleaves.Num() - 1)];
			const FVector3f Foot(OnGround(Kit, At, bTree ? -50.f : -340.f * Scale) - Origins[Sector]);
			const float Light = Draws.FRandRange(0.85f, 1.05f);
			const FLinearColor Tint(Light, Light, Light);
			const float Yaw = Draws.FRandRange(0.f, UE_PI);
			const bool bMirror = Draws.FRand() < 0.5f;
			const float Wide = bTree ? 1.f : 2.2f;
			IronveilMapTreeCards::AddCard(Meshes[Sector], 0, Picture, Foot, Yaw, Scale, bMirror, Tint, 0.f, Wide, FootShade);
			IronveilMapTreeCards::AddCard(Meshes[Sector], 0, Picture, Foot, Yaw + UE_HALF_PI, Scale, !bMirror, Tint, 0.f, Wide, FootShade);
			++Hedges;
		};
		for (double Y = IronveilMapSlice::Center.Y - Hedged; Far.Broadleaves.Num() && Y <= IronveilMapSlice::Center.Y + Hedged; Y += Apart)
		{
			for (double X = IronveilMapSlice::Center.X - Hedged; X <= IronveilMapSlice::Center.X + Hedged; X += Apart)
			{
				const FVector2D At = FVector2D(X, Y) + FVector2D(Hedging.FRandRange(-1.4, 1.4), Hedging.FRandRange(-1.4, 1.4));
				const FVector2D D = At - IronveilMapSlice::Center;
				if (PastTheirLand(At) < FarHedgesPast || D.Size() > Hedged || IronveilMapBunker::FlightGap(IronveilMapSlice::Bunker(), At) < OffTheStrip)
				{
					continue;
				}
				Bush(At, Hedging);
			}
		}
		// On along the fields the aircraft climbs out over at the match's start, which had no boundary to be seen (opening's review, 2026-12-28).
		const FBox2D UnderClimb(FVector2D(480.0, -160.0), FVector2D(940.0, 240.0));
		// Where the lens ends, looking down on them from 60 m off, crossed cards would show as crosses: real bushes stand there (UnderTheFlight).
		const FBox2D BelowLens(FVector2D(688.0, -5.0), FVector2D(735.0, 40.0));
		// The lens beside the strip looks along it and to its west only, never east of where it stands itself: there they may stand as near
		// to the aircraft's way as leaves them off the ground right under it.
		constexpr double EastOfTheLens = 732.0;
		constexpr double OffTheWay = 35.0;
		FRandomStream Climbing(2094);
		for (double Y = UnderClimb.Min.Y; Far.Broadleaves.Num() && Y <= UnderClimb.Max.Y; Y += Apart)
		{
			for (double X = UnderClimb.Min.X; X <= UnderClimb.Max.X; X += Apart)
			{
				const FVector2D At = FVector2D(X, Y) + FVector2D(Climbing.FRandRange(-1.4, 1.4), Climbing.FRandRange(-1.4, 1.4));
				const double Kept = At.X > EastOfTheLens ? OffTheWay : OffTheStrip;
				if (FVector2D::Distance(At, IronveilMapSlice::Center) > Hedged && !BelowLens.IsInside(At) && IronveilMapBunker::FlightGap(IronveilMapSlice::Bunker(), At) >= Kept)
				{
					Bush(At, Climbing);
				}
			}
		}
		int32 Triangles = 0;
		for (int32 Sector = 0; Sector < Sectors; ++Sector)
		{
			if (Meshes[Sector].NumTriangles() == 0)
			{
				continue;
			}
			Triangles += Meshes[Sector].NumTriangles();
			UStaticMesh* const Saved = IronveilMeshAssets::SaveStaticMesh(FString(SliceArt) / FString::Printf(TEXT("FarTrees/SM_SL_FarTrees_%02d"), Sector), { &Meshes[Sector] },
				{ 1.f }, { Far.Material }, EIronveilMeshCollision::None);
			if (Saved)
			{
				Kit.Clump(Saved, FTransform(Origins[Sector]), EMapCull::Never, false);
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d far trees, %d stands and %d bushes and trees in hedges on the hills round it, %d triangles in %d sectors."), Trees, Stands, Hedges, Triangles, Sectors);
		BackHills(Kit, Far);
	}

	/** Where a pylon's three pairs of arms end, in heights of the pylon out from its middle and up from its foot. */
	constexpr int32 PylonArms = 3;
	FVector2f PylonArm(int32 Arm)
	{
		return Arm == 0 ? FVector2f(0.165f, 0.68f) : Arm == 1 ? FVector2f(0.21f, 0.79f) : FVector2f(0.145f, 0.9f);
	}
	/** How far below an arm's end its cable hangs. */
	constexpr float PylonInsulator = 0.035f;
	/** Half a pylon's width, and the mast's, at Y of its height. */
	float PylonHalf(float Y)
	{
		return Y < 0.58f ? FMath::Lerp(0.085f, 0.027f, Y / 0.58f) : FMath::Lerp(0.027f, 0.f, FMath::Max(Y - 0.94f, 0.f) / 0.06f) * FMath::Lerp(1.f, 0.52f, FMath::Min((Y - 0.58f) / 0.36f, 1.f));
	}
	float MastHalf(float Y)
	{
		return FMath::Lerp(0.062f, 0.019f, FMath::Min(Y / 0.66f, 1.f));
	}

	/**
	 * A tower of steel bars on the horizon, in heights of itself: X to its right, Y the way it fronts, Z up. Its bars are
	 * in the poles' wire material (M_BD_Wire), solid and never thinner than a pixel. As a see-through picture on four cards
	 * the lattice broke up into specks whenever the camera moved (seen beside the cables, 2026-12-25).
	 */
	struct FSteelTower
	{
		FIronveilMeshBuilder& Mesh;
		FVector3f Foot;
		FVector3f Right;
		FVector3f Front;
		float Tall;

		FVector3f At(const FVector3f& Place) const { return Foot + (Right * Place.X + Front * Place.Y + FVector3f::UpVector * Place.Z) * Tall; }

		/** Width: across the bar, in heights. Bare 0: painted red. Closed: its ends are seen. */
		void Bar(const FVector3f& From, const FVector3f& To, float Width, float Bare = 1.f, bool bClosed = false) const
		{
			IronveilMapBarriers::AddThinBar(Mesh, At(From), At(To), Width * Tall * 0.58f, Bare, bClosed);
		}

		/** One of its four corners, in turn round it, Half out. */
		static FVector3f Corner(int32 Index, float Half, float Z)
		{
			const int32 Turn = Index % 4;
			return FVector3f(Turn == 0 || Turn == 3 ? -Half : Half, Turn < 2 ? Half : -Half, Z);
		}

		/** The braces of its four sides between two levels: crossed, or one, leaning the other way on the next side. */
		void Braces(TFunctionRef<float(float)> Half, float Low, float High, int32 Level, bool bCrossed, float Width, float Bare = 1.f) const
		{
			for (int32 Face = 0; Face < 4; ++Face)
			{
				const bool bTurn = (Level + Face) % 2 == 0;
				Bar(Corner(bTurn ? Face : Face + 1, Half(Low), Low), Corner(bTurn ? Face + 1 : Face, Half(High), High), Width, Bare);
				if (bCrossed)
				{
					Bar(Corner(bTurn ? Face + 1 : Face, Half(Low), Low), Corner(bTurn ? Face : Face + 1, Half(High), High), Width, Bare);
					Bar(Corner(Face, Half(High), High), Corner(Face + 1, Half(High), High), Width, Bare);
				}
			}
		}
	};

	/** Weathered nearly black, its bars twice their true width: at 300 to 500 m in the valley's haze true ones were hairlines. */
	void Pylon(const FSteelTower& Tower, bool bNear)
	{
		constexpr float Brace = 0.0046f;
		const float Legs[] = { 0.f, 0.58f, 0.94f, 1.f };
		const float LegWidths[] = { 0.009f, 0.008f, 0.0065f };
		for (int32 Leg = 0; Leg < 12; ++Leg)
		{
			const int32 Part = Leg / 4;
			Tower.Bar(FSteelTower::Corner(Leg, PylonHalf(Legs[Part]), Legs[Part]), FSteelTower::Corner(Leg, PylonHalf(Legs[Part + 1]), Legs[Part + 1]), LegWidths[Part]);
		}
		// Far off, or up where it is narrow, crossed braces would fill it in: one to a side leaves the sky between them.
		const float NearLevels[] = { 0.f, 0.15f, 0.28f, 0.39f, 0.48f, 0.55f, 0.61f, 0.67f, 0.73f, 0.79f, 0.85f, 0.9f, 0.94f };
		const float FarLevels[] = { 0.f, 0.2f, 0.37f, 0.5f, 0.6f, 0.7f, 0.82f, 0.94f };
		const TConstArrayView<float> Levels = bNear ? MakeConstArrayView(NearLevels) : MakeConstArrayView(FarLevels);
		for (int32 Level = 0; Level + 1 < Levels.Num(); ++Level)
		{
			Tower.Braces(PylonHalf, Levels[Level], Levels[Level + 1], Level, bNear && Levels[Level] < 0.5f, Brace);
		}
		for (int32 Arm = 0; Arm < PylonArms; ++Arm)
		{
			for (const float Side : { -1.f, 1.f })
			{
				const FVector2f End = PylonArm(Arm);
				const FVector3f Tip(Side * End.X, 0.f, End.Y);
				const float Half = PylonHalf(End.Y);
				auto Root = [&](float Deep, float Rise) { return FVector3f(Side * Half, Deep, End.Y + Rise); };
				for (const float Deep : { -Half, Half })
				{
					if (bNear || Deep > 0.f)
					{
						Tower.Bar(Root(bNear ? Deep : 0.f, -0.012f), Tip, 0.0062f);
						Tower.Bar(Root(bNear ? Deep : 0.f, 0.034f), Tip, 0.0054f);
					}
				}
				for (const float Along : { 0.3f, 0.6f })
				{
					if (bNear)
					{
						Tower.Bar(FMath::Lerp(Root(0.f, -0.012f), Tip, Along), FMath::Lerp(Root(0.f, 0.034f), Tip, Along), 0.0036f);
					}
				}
				// The strings of insulators the cables hang from.
				Tower.Bar(Tip, Tip - FVector3f(0.f, 0.f, PylonInsulator), 0.0055f);
			}
		}
	}

	/** A radio mast with three railed platforms, dishes on their rails and aerials over them; its head in the airmen's bands. */
	void RadioMast(const FSteelTower& Tower)
	{
		/** How far out from its middle the platforms reach. */
		constexpr float Deck = 0.04f;
		auto Bare = [](float Z) { return Z > 0.66f && FMath::FloorToInt32((Z - 0.66f) / 0.11f) % 2 == 0 ? 0.f : 1.f; };
		const float Legs[] = { 0.f, 0.66f, 0.77f, 0.88f };
		for (int32 Leg = 0; Leg < 12; ++Leg)
		{
			const float Low = Legs[Leg / 4];
			const float High = Legs[Leg / 4 + 1];
			Tower.Bar(FSteelTower::Corner(Leg, MastHalf(Low), Low), FSteelTower::Corner(Leg, MastHalf(High), High), Low < 0.5f ? 0.0085f : 0.0075f, Bare(0.5f * (Low + High)));
		}
		const float Joints[] = { 0.f, 0.115f, 0.215f, 0.3f, 0.375f, 0.44f, 0.5f, 0.555f, 0.608f, 0.66f, 0.715f, 0.77f, 0.825f, 0.88f };
		for (int32 Joint = 0; Joint + 1 < UE_ARRAY_COUNT(Joints); ++Joint)
		{
			Tower.Braces(MastHalf, Joints[Joint], Joints[Joint + 1], Joint, Joint < 5, 0.0042f, Bare(0.5f * (Joints[Joint] + Joints[Joint + 1])));
		}
		constexpr float Rail = 0.015f;
		for (const float Floor : { 0.66f, 0.77f, 0.88f })
		{
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				const FVector3f Rim = FSteelTower::Corner(Corner, Deck, Floor);
				const FVector3f Next = FSteelTower::Corner(Corner + 1, Deck, Floor);
				const FVector3f Up(0.f, 0.f, Rail);
				Tower.Bar(Rim, Next, 0.007f);
				Tower.Bar(Rim + Up, Next + Up, 0.003f);
				Tower.Bar(Rim, Rim + Up, 0.0035f);
				Tower.Bar(FSteelTower::Corner(Corner, MastHalf(Floor), Floor - 0.022f), Rim, 0.004f);
			}
		}
		for (const FVector4f& Dish : { FVector4f(0.03f, Deck, 0.8f, 0.022f), FVector4f(-0.034f, -Deck, 0.69f, 0.026f), FVector4f(Deck, 0.012f, 0.695f, 0.018f), FVector4f(-Deck, -0.022f, 0.905f, 0.016f) })
		{
			const FVector3f Middle(Dish.X, Dish.Y, Dish.Z);
			Tower.Bar(Middle - FVector3f(0.f, 0.f, Dish.W * 0.4f), Middle + FVector3f(0.f, 0.f, Dish.W * 0.4f), Dish.W * 0.8f, 1.f, true);
		}
		Tower.Bar(FVector3f(0.f, 0.f, 0.88f), FVector3f(0.f, 0.f, 0.96f), 0.008f, 0.f);
		Tower.Bar(FVector3f(0.f, 0.f, 0.96f), FVector3f::UpVector, 0.0045f, 0.f);
		Tower.Bar(FVector3f(0.03f, 0.f, 0.88f), FVector3f(0.03f, 0.f, 0.945f), 0.0035f);
	}

	/**
	 * What people have set on the horizon (gate 1, 2026-12-23: past the water tower nothing did): a line of pylons that
	 * comes over the road and the pasture west of the hamlet, its nearest 280 m off, and a radio mast on the high ground
	 * north-east of it. The cables hang between the pylons' arms, round and in the poles' wire material: as blended ribbons
	 * thinner than a pixel they broke into dashes that came and went with every step (the owner's phone, 2026-12-25).
	 * Three draw calls, no collision, no shadow.
	 */
	void Skyline(FIronveilMapKit& Kit)
	{
		const FVector2D Center = IronveilMapSlice::Center;
		const FVector Origin = OnGround(Kit, Center);
		UMaterialInterface* const Steel = Kit.Art.Mesh(EMapMesh::PowerWire)->GetMaterial(0);
		// A map direction in the world: world X is map north, world Y map east.
		auto ToWorld = [](const FVector2D& Way) { return FVector3f(static_cast<float>(Way.Y), static_cast<float>(Way.X), 0.f); };
		// Tall high (cm) on the ground at At, its front square to the map direction Front.
		auto Tower = [&](FIronveilMeshBuilder& Mesh, const FVector2D& At, float Tall, const FVector2D& Front)
		{
			const FVector3f Out = ToWorld(Front);
			return FSteelTower{ Mesh, FVector3f(OnGround(Kit, At, -100.f) - Origin), FVector3f::CrossProduct(Out, FVector3f::UpVector), Out, Tall };
		};
		auto Save = [&](const TCHAR* Name, FIronveilMeshBuilder& Mesh)
		{
			if (UStaticMesh* const Saved = IronveilMeshAssets::SaveStaticMesh(FString(SliceArt) / TEXT("FarTrees") / Name, { &Mesh }, { 1.f }, { Steel }, EIronveilMeshCollision::None))
			{
				Kit.Clump(Saved, FTransform(Origin), EMapCull::Never, false);
			}
		};

		constexpr int32 Pylons = 7;
		constexpr float PylonTall = 5200.f;
		/** Past this (metres from the hamlet) a pylon has fewer braces. */
		constexpr double PylonNear = 480.0;
		const FVector2D First = Center + FVector2D(-520.0, -560.0);
		const FVector2D Last = Center + FVector2D(-30.0, 700.0);
		const FVector2D Way = (Last - First).GetSafeNormal();
		FIronveilMeshBuilder Line;
		TArray<TArray<FVector3f>> Hung;
		double Nearest = UE_BIG_NUMBER;
		for (int32 Index = 0; Index < Pylons; ++Index)
		{
			// Set out where the ground allows, not to the metre.
			const FVector2D At = FMath::Lerp(First, Last, (Index + 0.14 * FMath::Sin(Index * 2.4)) / (Pylons - 1));
			const FVector2D Inward = (Center - At).GetSafeNormal();
			const double Away = FVector2D::Distance(At, Center);
			Nearest = FMath::Min(Nearest, Away);
			// Its arms square to the line, but where that sets them end on to the hamlet turned until they show: without them it
			// is no pylon to look at.
			FVector2D Front = FVector2D::DotProduct(Way, Inward) < 0.0 ? -Way : Way;
			constexpr double Shown = 0.75;
			for (int32 Turn = 0; Turn < 12 && FVector2D::DotProduct(Front, Inward) < Shown; ++Turn)
			{
				Front = (Front + Inward * 0.12).GetSafeNormal();
			}
			const FSteelTower Steelwork = Tower(Line, At, PylonTall, Front);
			Pylon(Steelwork, Away < PylonNear);
			// Its right turned to run the same way along the whole line, or the cables would cross.
			const float Same = FVector3f::DotProduct(Steelwork.Right, ToWorld(FVector2D(Way.Y, -Way.X))) < 0.f ? -1.f : 1.f;
			TArray<FVector3f>& Ends = Hung.AddDefaulted_GetRef();
			for (int32 Arm = 0; Arm < PylonArms; ++Arm)
			{
				for (const float Side : { -Same, Same })
				{
					Ends.Add(Steelwork.At(FVector3f(Side * PylonArm(Arm).X, 0.f, PylonArm(Arm).Y - PylonInsulator)));
				}
			}
			Ends.Add(Steelwork.At(FVector3f::UpVector));
		}
		constexpr int32 Pieces = 10;
		constexpr int32 CableSides = 6;
		constexpr float CableRadius = 8.f;
		/** Two pixels across, as the power wires (WireBlunt); a little more, for seen level its six sides show the narrow way. */
		constexpr float CableBlunt = 0.5f;
		FIronveilMeshBuilder Cables;
		for (int32 Span = 0; Span + 1 < Pylons; ++Span)
		{
			for (int32 Cable = 0; Cable < Hung[Span].Num(); ++Cable)
			{
				const FVector3f A = Hung[Span][Cable];
				const FVector3f B = Hung[Span + 1][Cable];
				const float Sag = FVector3f::Distance(A, B) * (Cable + 1 == Hung[Span].Num() ? 0.02f : 0.032f);
				const FVector3f Across = FVector3f::CrossProduct(B - A, FVector3f::UpVector).GetSafeNormal();
				TArray<int32> Behind;
				for (int32 Piece = 0; Piece <= Pieces; ++Piece)
				{
					const float T = static_cast<float>(Piece) / Pieces;
					const FVector3f Middle = FMath::Lerp(A, B, T) - FVector3f::UpVector * (Sag * 4.f * T * (1.f - T));
					auto OutAt = [&](float Side) { return Across * FMath::Cos(2.f * PI * Side / CableSides) + FVector3f::UpVector * FMath::Sin(2.f * PI * Side / CableSides); };
					TArray<int32> Ring;
					for (int32 Side = 0; Side < CableSides; ++Side)
					{
						Ring.Add(Cables.AddVertex(Middle + OutAt(Side) * CableRadius, OutAt(Side), FLinearColor::White, FVector2f(CableRadius, CableBlunt)));
					}
					for (int32 Side = 0; Side < CableSides && Piece > 0; ++Side)
					{
						const int32 Next = (Side + 1) % CableSides;
						Cables.AddQuad(0, Behind[Side], Behind[Next], Ring[Next], Ring[Side], OutAt(Side + 0.5f));
					}
					Behind = MoveTemp(Ring);
				}
			}
		}
		Save(TEXT("SM_SL_PylonCables"), Cables);
		Save(TEXT("SM_SL_Pylons"), Line);

		// The highest ground between north-east and east of the hamlet, over the wood, where the road looks along to it.
		FVector2D Summit = Center + FVector2D(300.0, 300.0);
		double Highest = -UE_BIG_NUMBER;
		for (double Out = 380.0; Out <= 460.0; Out += 10.0)
		{
			for (double Angle = 12.0; Angle <= 66.0; Angle += 2.0)
			{
				const FVector2D At = Center + Turned(FVector2D(Out, 0.0), Angle);
				const double Height = Kit.Geography.HeightAt(At);
				if (Height > Highest)
				{
					Highest = Height;
					Summit = At;
				}
			}
		}
		FIronveilMeshBuilder Mast;
		RadioMast(Tower(Mast, Summit, 7600.f, (Center - Summit).GetSafeNormal()));
		Save(TEXT("SM_SL_Mast"), Mast);
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d pylons west of it, the nearest %.0f m off, a mast at %.0f, %.0f, %.0f m off on ground %.0f m high."), Pylons, Nearest, Summit.X, Summit.Y,
			FVector2D::Distance(Summit, Center), Highest / 100.0);
	}

	/** Whether a footprint Half (metres) round Center, turned by the world yaw Yaw, stands on free ground off the roads. */
	bool FootprintFree(const FIronveilMapKit& Kit, const FVector2D& Center, const FVector2D& Half, float Yaw)
	{
		const double Radians = FMath::DegreesToRadians(Yaw);
		// A world yaw's axes in map terms: world X is map north (map Y), world Y map east (map X).
		const FVector2D Along(FMath::Sin(Radians), FMath::Cos(Radians));
		const FVector2D Side(Along.Y, -Along.X);
		for (const FVector2D Corner : { FVector2D(0.0, 0.0), FVector2D(1.0, 1.0), FVector2D(1.0, -1.0), FVector2D(-1.0, 1.0), FVector2D(-1.0, -1.0) })
		{
			const FVector2D P = Center + Along * Half.X * Corner.X + Side * Half.Y * Corner.Y;
			if (!Kit.IsFree(P, 0.3) || Kit.Geography.RoadDistance(P) < 1.0)
			{
				return false;
			}
		}
		return true;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Photo scans (IronveilMapScans): rocks, dead wood, plants and yard things.

	using FScans = IronveilMapScans::FLibrary;

	/** The turn that lays something down on the ground's slope at a map point, facing Yaw, the slope read Reach metres round it. */
	FQuat OnSlope(const FIronveilMapKit& Kit, const FVector2D& At, float Yaw, double Reach, double Follow = 1.0)
	{
		// World X is map north (map Y), world Y map east (map X).
		const double North = (Kit.Geography.HeightAt(At + FVector2D(0.0, Reach)) - Kit.Geography.HeightAt(At - FVector2D(0.0, Reach))) / (200.0 * Reach);
		const double East = (Kit.Geography.HeightAt(At + FVector2D(Reach, 0.0)) - Kit.Geography.HeightAt(At - FVector2D(Reach, 0.0))) / (200.0 * Reach);
		const FVector Up = FVector(-North * Follow, -East * Follow, 1.0).GetSafeNormal();
		return FQuat::FindBetweenNormals(FVector::UpVector, Up) * FRotator(0.f, Yaw, 0.f).Quaternion();
	}

	double OpenWalkGap(const FVector2D& P);

	/**
	 * Whether a piece with these bounds, set down at Place, would lie in one of the ways over the open land, or leave a player
	 * no room past it. Measured down its whole length: a hedge's trunk reached into a way its middle was 3 m clear of (2026-12-25).
	 */
	bool StandsInWalk(const FBox& Bounds, const FTransform& Place)
	{
		constexpr double Room = 0.6;
		const FVector Extent = Bounds.GetExtent() * Place.GetScale3D() / 100.0;
		const double Thin = FMath::Max(0.1, FMath::Min(Extent.X, Extent.Y));
		const double Long = FMath::Max(0.0, FMath::Max(Extent.X, Extent.Y) - Thin);
		const FVector Middle = Place.TransformPosition(Bounds.GetCenter());
		const FVector Axis = Place.TransformVectorNoScale(Extent.X > Extent.Y ? FVector::ForwardVector : FVector::RightVector);
		const int32 Steps = FMath::CeilToInt(2.0 * Long / Thin);
		for (int32 Step = 0; Step <= Steps; ++Step)
		{
			const double Along = Steps > 0 ? Long * (2.0 * Step / Steps - 1.0) : 0.0;
			if (OpenWalkGap(FIronveilMapGeography::MapFromWorld2D(FVector2D(Middle + Axis * Along * 100.0))) < Thin + Room)
			{
				return true;
			}
		}
		return false;
	}

	/**
	 * A scan set down on the ground's slope, Lift centimetres over it, turned a little more by Lean in its own axes. A solid stone,
	 * trunk or stump is left out where it would stand in a walked way.
	 */
	bool LayScan(FIronveilMapKit& Kit, const FScans& Scans, EMapScan Kind, const FVector2D& At, float Yaw, float Scale = 1.f, float Lift = 0.f, EMapCollision Collision = EMapCollision::Block,
		EMapCull Cull = EMapCull::Prop, const FRotator& Lean = FRotator::ZeroRotator, bool bCastShadow = true)
	{
		UStaticMesh* const Mesh = Scans.Mesh(Kind);
		if (!Mesh)
		{
			return false;
		}
		const FVector Extent = Mesh->GetBoundingBox().GetExtent();
		const double Reach = FMath::Max(0.3, FMath::Max(Extent.X, Extent.Y) * Scale / 100.0);
		// The big trunk was scanned lying on its root end with the other a foot off the ground, and the low shrubs' sprays begin a
		// hand over their foot: both hung in the air (gate 3, 2026-12-24).
		const bool bBigTrunk = Kind == EMapScan::TrunkB;
		const bool bLowShrub = Kind == EMapScan::ShrubOliveSmall || Kind == EMapScan::ShrubRustSmall;
		const float Sunk = (bBigTrunk ? 5.f : (bLowShrub ? 9.f : 0.f)) * Scale;
		const FQuat Dip = bBigTrunk ? FRotator(-5.f, 0.f, 0.f).Quaternion() : FQuat::Identity;
		const FTransform Place(OnSlope(Kit, At, Yaw, Reach) * Lean.Quaternion() * Dip, OnGround(Kit, At, Lift - Sunk), FVector(Scale));
		const bool bWild = Kind <= EMapScan::RootBank;
		if (bWild && Collision == EMapCollision::Block && StandsInWalk(Mesh->GetBoundingBox(), Place))
		{
			return false;
		}
		return Kit.Prop(Mesh, Place, Collision, Cull, bCastShadow);
	}

	/** The thin trunk brought down across something whose back at At stands Back centimetres high: its foot in the grass, its head up over it and a step beyond, towards Yaw. */
	void LeanTrunk(FIronveilMapKit& Kit, const FScans& Scans, const FVector2D& At, float Yaw, float Scale, double Back)
	{
		const UStaticMesh* const Mesh = Scans.Mesh(EMapScan::TrunkA);
		if (!Mesh)
		{
			return;
		}
		// How far under the grass the middle of its foot lies: the bark's underside just in the soil.
		constexpr double Buried = 14.0;
		const double Half = Mesh->GetBoundingBox().GetExtent().X * Scale;
		const double Rest = 0.6 * Half;
		const double Rise = FMath::Min((Back + Buried) / (Half + Rest), 0.5);
		const FVector2D Head(FMath::Sin(FMath::DegreesToRadians(Yaw)), FMath::Cos(FMath::DegreesToRadians(Yaw)));
		const FVector2D Middle = At - Head * (Rest * FMath::Sqrt(1.0 - Rise * Rise) / 100.0);
		LayScan(Kit, Scans, EMapScan::TrunkA, Middle, Yaw, Scale, static_cast<float>(Rise * Half - Buried), EMapCollision::Block, EMapCull::Prop,
			FRotator(FMath::RadiansToDegrees(FMath::Asin(Rise)), 0.0, 0.0));
	}

	/**
	 * Stones as they lie: a big one, and two to four from a quarter to six tenths of it round its foot, touching it or a
	 * step off, each turned and leaned its own way and sunk to its ground line (the scan's own origin).
	 */
	void RockGroup(FIronveilMapKit& Kit, const FScans& Scans, FRandomStream& Random, const FVector2D& Spot, TConstArrayView<EMapScan> Big, TConstArrayView<EMapScan> Small, float Biggest,
		double LeastHeight = 0.0)
	{
		const int32 Count = Random.RandRange(3, 5);
		double Angle = Random.FRandRange(0.0, 2.0 * UE_DOUBLE_PI);
		double Core = 0.0;
		for (int32 Stone = 0; Stone < Count; ++Stone)
		{
			const TConstArrayView<EMapScan> Kinds = Stone == 0 ? Big : Small;
			const EMapScan Kind = Kinds[Random.RandRange(0, Kinds.Num() - 1)];
			float Scale = Stone == 0 ? Biggest * Random.FRandRange(0.92f, 1.08f) : Biggest * Random.FRandRange(0.3f, 0.68f);
			const float Yaw = Random.FRandRange(0.f, 360.f);
			const FRotator Lean(Random.FRandRange(-9.f, 9.f), 0.f, Random.FRandRange(-9.f, 9.f));
			const double Gap = Random.FRandRange(0.62, 1.05);
			Angle += Random.FRandRange(0.8, 2.3);
			const UStaticMesh* const Mesh = Scans.Mesh(Kind);
			if (!Mesh)
			{
				continue;
			}
			const FVector Extent = Mesh->GetBoundingBox().GetExtent();
			Scale = Stone == 0 ? FMath::Max(Scale, static_cast<float>(LeastHeight / Mesh->GetBoundingBox().Max.Z)) : Scale;
			const double Reach = (Extent.X + Extent.Y) * 0.5 * Scale / 100.0;
			const FVector2D At = Stone == 0 ? Spot : Spot + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * (Core + Reach) * Gap;
			Core = Stone == 0 ? Reach : Core;
			LayScan(Kit, Scans, Kind, At, Yaw, Scale, -4.f, EMapCollision::Block, Stone == 0 ? EMapCull::Building : EMapCull::Prop, Lean);
		}
	}

	/** The map direction the ground runs level in at a point, along its contour; Fallback where it lies flat. */
	FVector2D Contour(const FIronveilMapKit& Kit, const FVector2D& At, const FVector2D& Fallback)
	{
		constexpr double Reach = 4.0;
		const FVector2D Rise(Kit.Geography.HeightAt(At + FVector2D(Reach, 0.0)) - Kit.Geography.HeightAt(At - FVector2D(Reach, 0.0)),
			Kit.Geography.HeightAt(At + FVector2D(0.0, Reach)) - Kit.Geography.HeightAt(At - FVector2D(0.0, Reach)));
		return Rise.Size() > 0.02 * 200.0 * Reach ? FVector2D(-Rise.Y, Rise.X).GetSafeNormal() : Fallback;
	}

	/**
	 * Whether a stone lying along Along at P touches no fence, wall or thing set down before it. The whole of it is asked, not
	 * its corners: a fence is so thin that it slipped between them and ran through a boulder (2026-12-25).
	 */
	bool StoneStandsClear(const FIronveilMapKit& Kit, const FVector2D& P, const FVector2D& Along, const FVector2D& Half)
	{
		constexpr double Step = 0.5;
		const FVector2D Side(-Along.Y, Along.X);
		const FIntPoint Count(FMath::CeilToInt(Half.X / Step), FMath::CeilToInt(Half.Y / Step));
		for (int32 X = -Count.X; X <= Count.X; ++X)
		{
			for (int32 Y = -Count.Y; Y <= Count.Y; ++Y)
			{
				const FVector2D Under = P + Along * (Half.X * X / FMath::Max(Count.X, 1)) + Side * (Half.Y * Y / FMath::Max(Count.Y, 1));
				if (FenceGap(Under) < 0.35 || !Kit.IsFree(Under, 0.0))
				{
					return false;
				}
			}
		}
		return true;
	}

	/** The nearest place to Spot where a stone lies clear, up to four metres off; false where there is none. */
	bool MoveStoneClear(const FIronveilMapKit& Kit, FVector2D& Spot, const FVector2D& Along, const FVector2D& Half)
	{
		for (double Out = 0.0; Out <= 4.0; Out += 0.5)
		{
			for (int32 Turn = 0; Turn < (Out > 0.0 ? 16 : 1); ++Turn)
			{
				const double Angle = Turn * UE_DOUBLE_PI / 8.0;
				const FVector2D P = Spot + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Out;
				// Where it was meant to lie, the road, the ways and the trees have been asked already.
				const bool bOpen = Out == 0.0 || (Kit.Geography.RoadDistance(P) > Half.X + 1.5 && PathWear(P) < 0.1 && DriveWear(P) < 0.1 && Kit.DistanceToTree(P, 4.0) > 1.2 && !Kit.NearKeepClear(P, Half.X + 1.3));
				if (bOpen && StoneStandsClear(Kit, P, Along, Half))
				{
					Spot = P;
					return true;
				}
			}
		}
		return false;
	}

	/**
	 * Rock breaking through the turf (2026-12-23: stones of one size at even distances read as strewn by a machine): two to
	 * five stones of one bed, all lying and dipping the same way in a line along Along. The biggest stands Show centimetres
	 * out of the ground with a third to nearly a half of it under; the next is half as high and leans on its end, the
	 * others are small and lie a step off.
	 */
	void Outcrop(FIronveilMapKit& Kit, const FScans& Scans, FRandomStream& Random, FVector2D Spot, const FVector2D& Along, TConstArrayView<EMapScan> Big, TConstArrayView<EMapScan> Small,
		double Show, int32 Count)
	{
		const double Heights[] = { 1.0, 0.54, 0.3, 0.2, 0.15 };
		const FVector2D Side(-Along.Y, Along.X);
		const float Bed = ViewYaw(Along) + Random.FRandRange(-14.f, 14.f);
		const FRotator Dip(Random.FRandRange(-6.f, 6.f), 0.f, Random.FRandRange(3.f, 11.f));
		double Ends[] = { 0.0, 0.0 };
		for (int32 Stone = 0; Stone < FMath::Min(Count, static_cast<int32>(UE_ARRAY_COUNT(Heights))); ++Stone)
		{
			const TConstArrayView<EMapScan> Kinds = Stone == 0 ? Big : Small;
			const EMapScan Kind = Kinds[Random.RandRange(0, Kinds.Num() - 1)];
			// The scans end a quarter under their own ground line already; this much more of what is left goes under.
			const double Sunk = Stone == 0 ? Random.FRandRange(0.14, 0.3) : Random.FRandRange(0.15, 0.45);
			const double Height = Show * Heights[Stone] * Random.FRandRange(0.88, 1.12);
			const float Turn = Stone == 0 ? 0.f : Random.FRandRange(-24.f, 24.f);
			const double Apart = Random.FRandRange(0.6, Stone == 1 ? 0.8 : 1.7);
			const double Aside = Random.FRandRange(-0.55, 0.55);
			const UStaticMesh* const Mesh = Scans.Mesh(Kind);
			if (!Mesh)
			{
				continue;
			}
			const FVector Extent = Mesh->GetBoundingBox().GetExtent();
			const double Top = Mesh->GetBoundingBox().Max.Z;
			const float Scale = FMath::Clamp(static_cast<float>(Height / (Top * (1.0 - Sunk))), 0.2f, 2.3f);
			const double Reach = FMath::Max(Extent.X, Extent.Y) * Scale / 100.0;
			// Sunk, it shows somewhat less than its whole length and breadth.
			const FVector2D Half = FVector2D(Reach, FMath::Min(Extent.X, Extent.Y) * Scale / 100.0) * 0.85;
			if (Stone == 0 && !MoveStoneClear(Kit, Spot, Along, Half))
			{
				UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: no room for the rock at (%.1f, %.1f)."), Spot.X, Spot.Y);
				return;
			}
			double& End = Ends[Stone % 2];
			const double Out = Stone == 0 ? 0.0 : End + Reach * Apart;
			const FVector2D At = Spot + Along * (Stone % 2 ? Out : -Out) + Side * (Stone == 0 ? 0.0 : Aside * Ends[1 - Stone % 2]);
			if (Stone > 0 && !StoneStandsClear(Kit, At, Along, Half))
			{
				continue;
			}
			if (Stone == 0)
			{
				Ends[0] = Ends[1] = Reach * 0.8;
			}
			else
			{
				End = Out + Reach * 0.8;
			}
			LayScan(Kit, Scans, Kind, At, Bed + Turn + (Extent.Y > Extent.X ? 90.f : 0.f), Scale, static_cast<float>(-Top * Scale * Sunk), EMapCollision::Block,
				Stone == 0 ? EMapCull::Building : EMapCull::Prop, Dip);
		}
	}

	/** Where a vehicle's wheels go (cm on its origin), as Tools/VehicleModels.py cuts its arches; Twin the step in to a second one behind, 0 for single tyres. */
	struct FWheelPlan
	{
		double Front;
		double Back;
		double Out;
		double Hub;
		EMapScan Wheel = EMapScan::Wheel;
		float Size = 1.f;
		double Twin = 0.0;
		float Lock = 0.f;
		/** How far its own weight has let it into the ground. */
		float Sunk = 1.f;
	};

	FWheelPlan WheelsOf(EMapScan Body)
	{
		switch (Body)
		{
		case EMapScan::Wreck:
			return { 130.0, -126.0, 71.0, 21.0, EMapScan::Rim, 1.f, 0.0, 0.f, 4.f };
		case EMapScan::Lorry:
			return { 165.0, -125.0, 86.0, 39.0, EMapScan::Wheel, 1.1f, 23.0, -6.f, 5.f };
		default:
			return { 148.0, -146.0, 82.0, 35.5, EMapScan::Wheel, 1.f, 0.0, 9.f };
		}
	}

	/** Where a vehicle stands with its four wheels on the ground at a map point: on the plane they agree on, let down by most of what uneven ground would leave a wheel in the air. */
	FTransform OnWheels(const FIronveilMapKit& Kit, const FVector2D& At, float Yaw, const FWheelPlan& Plan)
	{
		const double Radians = FMath::DegreesToRadians(Yaw);
		const FVector2D Ahead(FMath::Sin(Radians), FMath::Cos(Radians));
		const FVector2D Right(Ahead.Y, -Ahead.X);
		auto Height = [&](double X, double Y) { return OnGround(Kit, At + (Ahead * X + Right * Y) / 100.0).Z; };
		const double FrontLeft = Height(Plan.Front, -Plan.Out);
		const double FrontRight = Height(Plan.Front, Plan.Out);
		const double BackLeft = Height(Plan.Back, -Plan.Out);
		const double BackRight = Height(Plan.Back, Plan.Out);
		const double Rise = (FrontLeft + FrontRight - BackLeft - BackRight) / (2.0 * (Plan.Front - Plan.Back));
		const double Bank = (FrontRight + BackRight - FrontLeft - BackLeft) / (4.0 * Plan.Out);
		const double Twist = FMath::Abs(FrontLeft + BackRight - FrontRight - BackLeft) * 0.25;
		FVector Origin = OnGround(Kit, At);
		Origin.Z = (FrontLeft + FrontRight + BackLeft + BackRight) * 0.25 - Rise * (Plan.Front + Plan.Back) * 0.5 - Twist * 0.7 - Plan.Sunk;
		const FQuat Turn = FRotator(0.f, Yaw, 0.f).Quaternion();
		return FTransform(FQuat::FindBetweenNormals(FVector::UpVector, Turn.RotateVector(FVector(-Rise, -Bank, 1.0).GetSafeNormal())) * Turn, Origin);
	}

	/**
	 * A vehicle on the ground's slope, its wheels on their hubs, each stopped at a turn of its own: the farm's pickup and
	 * the shop's lorry, the front wheels left a little on the lock, or the burnt-out saloon down on its bare rims.
	 */
	FTransform Vehicle(FIronveilMapKit& Kit, const FScans& Scans, FRandomStream& Random, EMapScan Body, const FVector2D& At, float Yaw)
	{
		const FWheelPlan Plan = WheelsOf(Body);
		const FTransform Stand = OnWheels(Kit, At, Yaw, Plan);
		if (!Kit.Prop(Scans.Mesh(Body), Stand, EMapCollision::Block, EMapCull::Prop))
		{
			return Stand;
		}
		for (int32 Corner = 0; Corner < 4; ++Corner)
		{
			const bool bFront = Corner < 2;
			const double Side = Corner % 2 ? 1.0 : -1.0;
			const FQuat Turn = FRotator(0.f, (Side > 0.0 ? 0.f : 180.f) + (bFront ? Plan.Lock : 0.f), 0.f).Quaternion() * FQuat(FVector::RightVector, Random.FRandRange(0.f, 2.f * PI));
			for (int32 Tyre = 0; Tyre < (!bFront && Plan.Twin > 0.0 ? 2 : 1); ++Tyre)
			{
				Kit.Prop(Scans.Mesh(Plan.Wheel), FTransform(Turn, FVector(bFront ? Plan.Front : Plan.Back, Side * (Plan.Out - Tyre * Plan.Twin), Plan.Hub), FVector(Plan.Size)) * Stand,
					EMapCollision::Block, EMapCull::Prop);
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Vehicle|%s|%.2f %.2f|%.0f up|yaw %.0f"), *Scans.Mesh(Body)->GetName(), At.X, At.Y, Stand.GetLocation().Z, Yaw);
		return Stand;
	}

	/** The scans each kind of group picks from: pale granite in the fields, mossy and lichened stone in the woods. */
	const EMapScan FieldBoulders[] = { EMapScan::BoulderA, EMapScan::BoulderB, EMapScan::BoulderC };
	/**
	 * Those that lie broad and low. Sunk until they stand only chest high, the others are lumps two metres across. The mossy
	 * scans are as broad, but carry a third of the granite's detail a metre: beside the road one was a black smear (2026-12-25).
	 */
	const EMapScan BroadBoulders[] = { EMapScan::BoulderB, EMapScan::BoulderA };
	const EMapScan FieldStones[] = { EMapScan::BoulderA, EMapScan::StoneD, EMapScan::StoneA, EMapScan::StoneB, EMapScan::BoulderC };
	const EMapScan WoodBoulders[] = { EMapScan::MossRockA, EMapScan::MossRockB, EMapScan::MossRockD, EMapScan::MossRockE, EMapScan::MossRockF, EMapScan::StoneF };
	const EMapScan WoodStones[] = { EMapScan::StoneA, EMapScan::StoneB, EMapScan::StoneC, EMapScan::StoneE, EMapScan::StoneG, EMapScan::MossRockC };

	/** The biggest stone of an outcrop: what it is picked from, and how far it stands out of the ground (cm). */
	struct FBigStone
	{
		TConstArrayView<EMapScan> Kinds;
		double Show;
	};

	/** Mostly a broad back chest high, else a round one as high as a man: small round ones looked tipped out (2026-12-25). */
	FBigStone BigStone(FRandomStream& Random)
	{
		const bool bBroad = Random.FRand() < 0.6f;
		return { bBroad ? TConstArrayView<EMapScan>(BroadBoulders) : TConstArrayView<EMapScan>(FieldBoulders), bBroad ? Random.FRandRange(100.0, 130.0) : Random.FRandRange(145.0, 180.0) };
	}

	/** Cordwood stacked between stakes to be hauled out, 2.1 m along Yaw and chest high; the drawn stack grown to it where the scans are not there. */
	void Cordwood(FIronveilMapKit& Kit, const FScans& Scans, const FVector2D& At, float Yaw)
	{
		if (!LayScan(Kit, Scans, EMapScan::Cordwood, At, Yaw))
		{
			Kit.Mesh(EMapMesh::WoodStack, FTransform(FRotator(0.f, Yaw, 0.f), OnGround(Kit, At), FVector(1.8, 1.6, 1.7)), EMapCollision::Block, EMapCull::Prop);
			return;
		}
		// Dark wood behind the logs' ends: from far off, with fewer sides to a log, the field showed through the stack.
		const FQuat Turn = OnSlope(Kit, At, Yaw, 1.1);
		Kit.Box(EMapSurface::WoodDark, OnGround(Kit, At) + Turn.RotateVector(FVector(0.0, 0.0, 42.0)), FVector(172.0, 78.0, 68.0), Turn, EMapCollision::None, EMapCull::Prop);
	}

	/**
	 * Cast concrete barriers in a row from A to B, one mould to a row, set down by a crane: a hand apart, each a few
	 * degrees and centimetres out of line. The drawn ones where the scans are not there: the cover never goes missing.
	 */
	void BarrierRow(FIronveilMapKit& Kit, const FScans& Scans, const FVector2D& A, const FVector2D& B, int32 Seed)
	{
		FRandomStream Random(Seed);
		const EMapScan Kind = Seed % 2 ? EMapScan::BarrierA : EMapScan::BarrierB;
		if (!Scans.Mesh(Kind))
		{
			IronveilMapBarriers::Run(Kit, IronveilMapBarriers::ERun::JerseyBarriers, A, B, {}, Seed);
			return;
		}
		constexpr double Piece = 1.68;
		const double Length = FVector2D::Distance(A, B);
		const FVector2D Along = (B - A) / FMath::Max(Length, 1.e-3);
		const FVector2D Side(Along.Y, -Along.X);
		// The world yaw whose X axis runs along the row.
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Along.X, Along.Y));
		const int32 Count = FMath::Max(1, FMath::FloorToInt(Length / Piece));
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FVector2D At = A + Along * ((Index + 0.5) * Length / Count + Random.FRandRange(-0.05, 0.05)) + Side * Random.FRandRange(-0.09, 0.09);
			const bool bRoad = Kit.Geography.RoadDistance(At) < 1.0;
			const float Turn = Yaw + Random.FRandRange(-5.f, 5.f) + (Random.FRand() < 0.5f ? 180.f : 0.f);
			if (!bRoad)
			{
				LayScan(Kit, Scans, Kind, At, Turn, 1.f, -3.f);
			}
		}
		Kit.Reserve((A + B) * 0.5, FVector2D(Length * 0.5, 0.4), Yaw, 0.8);
	}

	/**
	 * The yards' work, each group about one job (gate 0, 2026-12-23: the yards read as bare lawn with one of each prop):
	 * the farm's tyres, generator and cans in its corner by the pallets, its gas and rubbish against the house's blind end;
	 * the shop's bins and its meter cabinet; the hut's and the barn's stores; water butts in the allotment. Each keeps
	 * clear of the doors, the windows and the gates and leaves the paths open. Returns where they stand (map metres), so
	 * nothing is planted into them.
	 */
	TArray<FVector2D> Yards(FIronveilMapKit& Kit, const FScans& Scans)
	{
		FRandomStream Picks(2041);
		TArray<FVector2D> Stood;
		int32 Skipped = 0;
		// One thing standing on its own feet; what stands against a building's wall does not ask for free ground there.
		auto Put = [&](EMapScan Kind, const FVector2D& At, float Yaw, float Lift = 0.f, float Scale = 1.f)
		{
			if (Kit.NearKeepClear(At, 0.35) || Kit.Geography.RoadDistance(At) < 0.8)
			{
				UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: yard thing %d left out at (%.1f, %.1f)."), static_cast<int32>(Kind), At.X, At.Y);
				++Skipped;
				return false;
			}
			const UStaticMesh* const Mesh = Scans.Mesh(Kind);
			const bool bPlaced = Mesh && Kit.Prop(Scans.Mesh(Kind), FTransform(FRotator(0.f, Yaw, 0.f), OnGround(Kit, At, Lift - 1.f), FVector(Scale)), EMapCollision::Block, EMapCull::Prop);
			if (bPlaced && Lift <= 0.f)
			{
				const FVector Extent = Mesh->GetBoundingBox().GetExtent() * Scale / 100.0;
				Kit.Reserve(At, FVector2D(Extent.X, Extent.Y), Yaw, 0.15);
			}
			if (bPlaced)
			{
				Stood.Add(At);
			}
			return bPlaced;
		};
		// Old tyres stacked anyhow, one more leaning on or lying by the stack.
		auto Tyres = [&](const FVector2D& At, int32 Count, const FVector2D& Beside)
		{
			for (int32 Tyre = 0; Tyre < Count; ++Tyre)
			{
				Put(EMapScan::Tyre, At + FVector2D(Picks.FRandRange(-0.05, 0.05), Picks.FRandRange(-0.05, 0.05)), Picks.FRandRange(0.f, 360.f), Tyre * 18.6f);
			}
			Put(EMapScan::Tyre, At + Beside, Picks.FRandRange(0.f, 360.f));
		};
		auto Bags = [&](const FVector2D& At, int32 Count)
		{
			for (int32 Bag = 0; Bag < Count; ++Bag)
			{
				const double Angle = Bag * 2.2 + Picks.FRandRange(-0.4, 0.4);
				Put(EMapScan::TrashBag, At + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * (Bag == 0 ? 0.0 : 0.52), Picks.FRandRange(0.f, 360.f), -2.f, Picks.FRandRange(0.92f, 1.2f));
			}
		};
		// The farm's pickup, in from the side road's gate and left in the yard, a crate and the spare in its bed: cover, and
		// a sign someone lives here.
		{
			const FVector2D Parked(735.0, 732.5);
			constexpr float Yaw = 4.f;
			const FTransform Stand = Vehicle(Kit, Scans, Picks, EMapScan::Pickup, Parked, Yaw);
			auto Load = [&](EMapScan Kind, const FVector& Local, const FRotator& Turn)
			{
				Kit.Prop(Scans.Mesh(Kind), FTransform(Turn, Local) * Stand, EMapCollision::Block, EMapCull::Small);
			};
			Load(EMapScan::Crate, FVector(-206.f, 26.f, 66.f), FRotator(0.f, 84.f, 0.f));
			Load(EMapScan::Wheel, FVector(-128.f, -18.f, 76.f), FRotator(0.f, 20.f, 90.f));
			Load(EMapScan::JerryCan, FVector(-222.f, -44.f, 66.f), FRotator(0.f, 12.f, 0.f));
			Kit.Reserve(Parked, FVector2D(2.6, 1.05), Yaw, 0.5);
			Stood.Add(Parked + FVector2D(0.0, 1.5));
			Stood.Add(Parked - FVector2D(0.0, 1.5));
		}
		// The farmyard's north-east corner: tyres, the generator with its cans, a red drum of oil by the pallets.
		Tyres(FVector2D(739.0, 748.6), 4, FVector2D(0.1, 0.78));
		Put(EMapScan::Generator, FVector2D(733.1, 750.7), YawFacing(FVector2D(0.2, -1.0)));
		Put(EMapScan::JerryCan, FVector2D(732.35, 750.9), 82.f);
		Put(EMapScan::JerryCan, FVector2D(732.3, 750.6), 101.f);
		Put(EMapScan::DrumRed, FVector2D(738.7, 750.9), 40.f);
		// The house's west end, out of the garden's sight: gas bottles and the week's bags.
		const double HouseWest = FarmhouseCenter.X - 6.0;
		Put(EMapScan::GasTank, FVector2D(HouseWest - 0.35, 742.9), 20.f);
		Put(EMapScan::GasTank, FVector2D(HouseWest - 0.4, 743.35), 200.f);
		Bags(FVector2D(HouseWest - 0.6, 738.9), 3);
		// The shop: bags by the skip, the supply's cabinet on its blind side by the pole, a drum round the back.
		const double ShopEast = ShopCenter.X + ShopWidth / 200.0;
		const double ShopWest = ShopCenter.X - ShopWidth / 200.0;
		Bags(FVector2D(ShopEast + 1.9, 728.75), 3);
		Put(EMapScan::UtilityBoxB, FVector2D(ShopWest - 0.35, 734.6), YawFacing(FVector2D(-1.0, 0.0)));
		Put(EMapScan::DrumPlastic, FVector2D(ShopEast + 0.5, 735.6), 75.f);
		// A ladder left leaning on that blind wall, where the ground kept clear under its windows leaves room.
		for (const double Along : { 732.7, 728.6, 733.3, 727.4, 735.6, 726.4 })
		{
			const FVector2D Foot(ShopWest - 0.03, Along);
			if (!Kit.NearKeepClear(Foot, 0.4))
			{
				// Its feet are on the mesh's +Y: turned like a front, it leant out of the shop's inside through the wall.
				Put(EMapScan::LeaningLadder, Foot, YawFacing(FVector2D(1.0, 0.0)));
				break;
			}
		}
		// By the junction, clear of the tarmac: the roadside cabinet.
		Put(EMapScan::UtilityBoxA, FVector2D(749.6, 727.6), YawFacing(FVector2D(-1.0, 0.05)));
		// The hut's front: army-green crates stacked by the pallets, a red drum with the steel ones.
		Put(EMapScan::ArmyCrate, HutCenter + FVector2D(-6.3, -6.6), 96.f);
		Put(EMapScan::ArmyCrate, HutCenter + FVector2D(-6.25, -6.55), 88.f, 44.f);
		Put(EMapScan::DrumRed, HutCenter + FVector2D(6.4, -8.1), 210.f);
		Tyres(HutCenter + FVector2D(6.2, -5.6), 3, FVector2D(0.72, 0.2));
		// The barn's east end, over the drive from the trailer: crates, oil drums, gas for the brooder.
		const double BarnEast = BarnCenter.X + 7.0;
		Put(EMapScan::ArmyCrate, FVector2D(BarnEast + 0.75, 748.4), 3.f);
		// (Clear of the end wall's window: it is a way in.)
		Put(EMapScan::Crate, FVector2D(BarnEast + 0.75, 747.35), 94.f);
		Put(EMapScan::DrumRed, FVector2D(BarnEast + 0.6, 753.2), 130.f);
		Put(EMapScan::DrumSteel, FVector2D(BarnEast + 0.7, 752.4), 15.f);
		Put(EMapScan::DrumPlastic, FVector2D(BarnEast + 1.3, 752.1), 260.f);
		Put(EMapScan::GasTank, FVector2D(BarnCenter.X - 7.45, 753.9), 0.f);
		Put(EMapScan::GasTank, FVector2D(BarnCenter.X - 7.5, 754.35), 120.f);
		// The allotment's water butts under the tunnel's end, a crate of tools.
		Put(EMapScan::DrumPlastic, FVector2D(Allotment.Max.X - 0.7, Allotment.Min.Y + 1.1), 30.f);
		Put(EMapScan::DrumPlastic, FVector2D(Allotment.Max.X - 0.75, Allotment.Min.Y + 1.85), 190.f);
		Put(EMapScan::Crate, FVector2D(Allotment.Min.X + 0.8, Allotment.Min.Y + 1.4), 88.f);
		// The water tower's supply, inside the pen's far corner.
		Put(EMapScan::UtilityBoxB, TowerCenter + FVector2D(2.6, 5.1), YawFacing(FVector2D(0.0, -1.0)));
		// A car laid up under its cover: beside the garage, else at the cottage's far side or by the workshop.
		{
			struct FBay
			{
				FVector2D At;
				float Yaw;
			};
			const FBay Bays[] = { { FVector2D(767.6, 701.5), 3.f }, { FVector2D(767.0, 699.0), 6.f }, { FVector2D(780.4, 700.5), 3.f }, { FVector2D(782.0, 697.0), 8.f },
				{ FVector2D(804.0, 704.0), 4.f }, { FVector2D(757.5, 751.0), 91.f }, { FVector2D(764.2, 747.0), 3.f } };
			const FVector2D Half(2.3, 1.0);
			bool bParked = false;
			for (const FBay& Bay : Bays)
			{
				if (FootprintFree(Kit, Bay.At, Half, Bay.Yaw) && LayScan(Kit, Scans, EMapScan::CoveredCar, Bay.At, Bay.Yaw, 1.f, -1.f))
				{
					Kit.Reserve(Bay.At, Half, Bay.Yaw, 0.5);
					Stood.Add(Bay.At + FVector2D(0.0, 1.3));
					Stood.Add(Bay.At - FVector2D(0.0, 1.3));
					UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: the covered car stands at (%.1f, %.1f)."), Bay.At.X, Bay.At.Y);
					bParked = true;
					break;
				}
			}
			Skipped += bParked ? 0 : 1;
		}
		// The cottage's back wall: a gas bottle and a bag.
		Put(EMapScan::GasTank, FVector2D(CottageCenter.X - 4.4, CottageCenter.Y - 1.2), 60.f);
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d things laid in the yards, %d left out."), Stood.Num(), Skipped);
		return Stood;
	}

	/**
	 * The hamlet's work vehicles where their work left them: the farm's tractor nosed out on the barn's apron (Apron: its
	 * middle, on its top), the shop's lorry backed up beside the shop, its nose to the road, with part of a load still on the bed.
	 * Each is cover; neither stands in a door, on a road or on a path.
	 */
	void WorkVehicles(FIronveilMapKit& Kit, const FScans& Scans, const FVector& Apron)
	{
		FRandomStream Picks(2057);
		{
			// Its tyres are 3.5 m from end to end on a 4 m apron: forward of its middle, so the hitch stays a hand off the shut roller door.
			const float Yaw = 188.f;
			const FRotator Turn(0.f, Yaw, 0.f);
			const FVector Stand = Apron + Turn.RotateVector(FVector(12.f, 0.f, -0.8f));
			Kit.Prop(Scans.Mesh(EMapScan::Tractor), FTransform(Turn, Stand), EMapCollision::Block, EMapCull::Prop);
			const FVector2D At = FIronveilMapGeography::FromWorld2D(FVector2D(Stand));
			Kit.Reserve(At, FVector2D(2.2, 1.2), Yaw, 0.3);
			UE_LOG(LogIronveilContent, Display, TEXT("Vehicle|SM_SC_Tractor|%.2f %.2f|%.0f up|yaw %.0f"), At.X, At.Y, Apron.Z, Yaw);
		}
		struct FBay
		{
			FVector2D At;
			float Yaw;
		};
		const FBay Bays[] = { { FVector2D(769.2, 735.8), 177.f }, { FVector2D(769.7, 735.8), 177.f }, { FVector2D(770.2, 735.7), 176.f }, { FVector2D(770.6, 735.6), 176.f }, { FVector2D(751.3, 732.6), 181.f } };
		const FVector2D Half(3.0, 1.15);
		const FBay* const Bay = Algo::FindByPredicate(Bays, [&](const FBay& Each) { return FootprintFree(Kit, Each.At, Half, Each.Yaw); });
		if (!Bay || !Scans.Mesh(EMapScan::Lorry))
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("Brackenford: no room for the shop's lorry."));
			return;
		}
		const FTransform Stand = Vehicle(Kit, Scans, Picks, EMapScan::Lorry, Bay->At, Bay->Yaw);
		// Its bed is 100 cm up, from the tailboard at -286 to the headboard at 87.
		auto Load = [&](EMapScan Kind, const FVector& Local, float Turn, float Scale = 1.f)
		{
			Kit.Prop(Scans.Mesh(Kind), FTransform(FRotator(0.f, Turn, 0.f), FVector(Local.X, Local.Y, Local.Z + 100.f), FVector(Scale)) * Stand, EMapCollision::Block, EMapCull::Small);
		};
		Load(EMapScan::ArmyCrate, FVector(44.f, -44.f, 0.f), 3.f);
		Load(EMapScan::Crate, FVector(40.f, 52.f, 0.f), 93.f);
		Load(EMapScan::Pallet, FVector(-92.f, 10.f, 0.f), 91.f);
		for (int32 Bag = 0; Bag < 5; ++Bag)
		{
			const int32 Course = Bag / 2;
			const FVector Step = Course % 2 ? FVector(Bag % 2 ? 23.f : -23.f, 0.f, 0.f) : FVector(0.f, Bag % 2 ? 23.f : -23.f, 0.f);
			Load(EMapScan::CementBag, FVector(-92.f, 10.f, 14.4f + Course * 16.5f) + Step, (Course % 2 ? 90.f : 0.f) + Picks.FRandRange(-5.f, 5.f));
		}
		Load(EMapScan::JerryCan, FVector(-176.f, -74.f, 0.f), 14.f);
		Load(EMapScan::JerryCan, FVector(-178.f, -52.f, 0.f), -9.f);
		Kit.Reserve(Bay->At, Half, Bay->Yaw, 0.5);
	}

	/**
	 * The two-wheeled farm trailer (Tools/BuildVehicles.py), its drawbar down on its jack toward the road (local -X): grey
	 * boards between rusted stakes, one gone from its off side. Its deck stands TrailerDeck centimetres over the ground.
	 */
	constexpr float TrailerDeck = 80.f;

	void Trailer(FIronveilMapKit& Kit, const FScans& Scans, const FMapFrame& Frame)
	{
		Kit.Prop(Scans.Mesh(EMapScan::Trailer), FTransform(Frame.Rotation(), Frame.World(FVector::ZeroVector)), EMapCollision::Block, EMapCull::Prop);
		for (const float Side : { -1.f, 1.f })
		{
			// The scanned wheel is 71 cm across: grown to the trailer's 84.
			Kit.Prop(Scans.Mesh(EMapScan::Wheel), FTransform(Frame.Rotation(FRotator(Side * 35.f, Side > 0.f ? 0.f : 180.f, 0.f).Quaternion()), Frame.World(FVector(-10.f, Side * 116.f, 42.f)), FVector(84.f / 71.f)),
				EMapCollision::Block, EMapCull::Prop);
		}
	}

	/**
	 * An open lean-to of posts and tin, its back and west side boarded, open to the south (local -Y; local +X is map
	 * west): 5 m by 3 m, its roof falling from 2.6 m at the back to 2.1 m at the front. Merged (SL_LeanTo).
	 */
	void LeanTo(FIronveilMapKit& Kit, const FMapFrame& Frame)
	{
		constexpr float Width = 500.f;
		constexpr float Depth = 300.f;
		constexpr float Front = 210.f;
		constexpr float Back = 260.f;
		auto RoofAt = [&](float Y) { return FMath::Lerp(Front, Back, (Y + Depth * 0.5f) / Depth); };
		for (const float X : { -Width * 0.5f + 8.f, 0.f, Width * 0.5f - 8.f })
		{
			for (const float Y : { -Depth * 0.5f + 8.f, Depth * 0.5f - 8.f })
			{
				const float Height = RoofAt(Y) - 6.f;
				Kit.Box(Frame, EMapSurface::WoodDark, FVector(X, Y, Height * 0.5f), FVector(13.f, 13.f, Height));
			}
		}
		// The back and the west side, boards on rails, a hand's breadth off the ground (in grey boards they read as
		// concrete block: round 12, 2026-12-22).
		Kit.Box(Frame, EMapSurface::BoardNatural, FVector(0.f, Depth * 0.5f - 1.f, (Back - 6.f) * 0.5f + 8.f), FVector(Width, 4.f, Back - 22.f));
		Kit.Box(Frame, EMapSurface::BoardNatural, FVector(Width * 0.5f - 1.f, 0.f, Front * 0.5f + 4.f), FVector(4.f, Depth - 16.f, Front - 12.f));
		// The wall plates and purlins under the tin, the tin over them, overhanging all round.
		const float Slope = FMath::Atan((Back - Front) / Depth);
		for (const float Y : { -Depth * 0.5f + 8.f, 0.f, Depth * 0.5f - 8.f })
		{
			Kit.Box(Frame, EMapSurface::Wood, FVector(0.f, Y, RoofAt(Y) - 4.f), FVector(Width + 20.f, 9.f, 9.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		}
		// Corrugated sheets, rusted (a flat box read as a plank: round 12), and a fascia board along the low eave.
		RoofPanel(Kit, Frame, EMapSurface::TinRust, FVector(0.f, 0.f, (Front + Back) * 0.5f + 1.5f), FVector(Width + 50.f, Depth / FMath::Cos(Slope) + 40.f, 2.f), Slope);
		Kit.Box(Frame, EMapSurface::WoodDark, FVector(0.f, -Depth * 0.5f - 12.f, Front - 6.f), FVector(Width + 50.f, 3.f, 16.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
	}

	/**
	 * Cover every 15 to 25 m along the road and round the yards (slice review 11, 2026-12-22: runs of 40 m and more of
	 * open verge and yard with nothing to get behind): a trailer with drums on it east of the barn, a lean-to of stores
	 * between the shop and the barn, a pair of barriers at the junction, cordwood where the pasture track leaves the
	 * road, and down both verges by turns bales, pallets, a gravel heap, cordwood and barriers, the north side's beyond
	 * the power poles. Laid after the poles, each only where its ground is free; its own random stream, so nothing after
	 * it changes its picks.
	 */
	void FarmCover(FIronveilMapKit& Kit, const FScans& Scans)
	{
		FRandomStream Picks(2033);
		const FString Buildings = FString(SliceArt) / TEXT("Buildings");
		int32 Laid = 0;
		int32 Skipped = 0;
		auto Free = [&](const TCHAR* Name, const FVector2D& Center, const FVector2D& Half, float Yaw)
		{
			if (FootprintFree(Kit, Center, Half, Yaw))
			{
				++Laid;
				return true;
			}
			UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: no room for the %s at (%.1f, %.1f)."), Name, Center.X, Center.Y);
			++Skipped;
			return false;
		};
		auto Put = [&](EMapMesh Kind, const FVector2D& At, float Yaw, const FVector& Scale = FVector::OneVector, float Lift = 0.f)
		{
			Kit.Mesh(Kind, FTransform(FRotator(0.f, Yaw, 0.f), OnGround(Kit, At, Lift), Scale), EMapCollision::Block, EMapCull::Prop);
		};

		// The trailer, east of the barn's apron, run back off the drive with its drawbar toward the road.
		{
			const FVector2D At(809.5, 741.5);
			const float Yaw = 8.f;
			if (Free(TEXT("trailer"), At + FVector2D(0.0, -0.7), FVector2D(3.4, 1.6), Yaw))
			{
				const FMapFrame Frame(OnGround(Kit, At), Yaw);
				Trailer(Kit, Scans, Frame);
				// Two bales on the deck, lying across it (drums there read as stacked tyres), and a stack of pallets on the
				// ground by the tailgate.
				for (const float X : { -88.f, 88.f })
				{
					Kit.Mesh(EMapMesh::RoundBale, FTransform(Frame.Rotation(FQuat(FVector::UpVector, Picks.FRandRange(-0.06f, 0.06f))), Frame.World(FVector(X, 0.f, TrailerDeck))),
						EMapCollision::Block, EMapCull::Prop);
				}
				Put(EMapMesh::PalletStack, At + FVector2D(2.6, 3.4), Yaw + 12.f);
				Kit.Reserve(At + FVector2D(0.0, -0.7), FVector2D(3.4, 1.6), Yaw, 0.5);
				Kit.Reserve(At + FVector2D(2.6, 3.4), FVector2D(0.8, 0.8), 0.f, 0.3);
			}
		}
		// The lean-to between the shop and the barn, open to the road, crates and pallets under it.
		{
			const FVector2D At(777.5, 735.5);
			const float Yaw = YawFacing(FVector2D(0.0, -1.0));
			if (Free(TEXT("lean-to"), At, FVector2D(2.7, 1.7), Yaw))
			{
				const FMapFrame Frame(OnGround(Kit, At, -8.f), Yaw);
				Kit.BeginMerge(Buildings, TEXT("SL_LeanTo"));
				LeanTo(Kit, Frame);
				Kit.EndMerge();
				Kit.Mesh(EMapMesh::PalletStack, FTransform(Frame.Rotation(FQuat(FVector::UpVector, 0.1f)), Frame.World(FVector(150.f, 70.f, 0.f))), EMapCollision::Block, EMapCull::Prop);
				FurnitureCrates(Kit, Frame.Child(FVector(-110.f, 95.f, 0.f), 90.f));
				Kit.Mesh(EMapMesh::GasBottle, FTransform(Frame.Rotation(), Frame.World(FVector(30.f, 115.f, 0.f))), EMapCollision::Block, EMapCull::Small);
				// Cement stacked crosswise, two to a course, the top course one short; an oil can by it.
				for (int32 Bag = 0; Bag < 7; ++Bag)
				{
					const int32 Course = Bag / 2;
					const float Turn = Course % 2 ? 90.f : 0.f;
					const FVector Step = Course % 2 ? FVector((Bag % 2 ? 23.f : -23.f), 0.f, 0.f) : FVector(0.f, (Bag % 2 ? 23.f : -23.f), 0.f);
					Kit.Prop(Scans.Mesh(EMapScan::CementBag), FTransform(Frame.Rotation(FRotator(0.f, Turn + Picks.FRandRange(-4.f, 4.f), 0.f).Quaternion()),
						Frame.World(FVector(-30.f, -40.f, 0.f) + Step + FVector(0.f, 0.f, Course * 16.5f))), EMapCollision::Block, EMapCull::Small);
				}
				Kit.Prop(Scans.Mesh(EMapScan::JerryCan), FTransform(Frame.Rotation(FQuat(FVector::UpVector, 0.5f)), Frame.World(FVector(28.f, -30.f, 0.f))), EMapCollision::Block, EMapCull::Small);
				Kit.Reserve(At, FVector2D(2.7, 1.7), Yaw, 0.5);
			}
		}
		// Along the road: a run of barriers on the junction's south verge, cordwood at the pasture track's mouth, and the
		// verges' cover west and east of the hamlet, every 18 to 20 m by turns on the north side (+, past the power line)
		// and the south (-).
		auto RoadYaw = [](double X) { return ViewYaw(FVector2D(2.0, RoadYAt(X + 1.0) - RoadYAt(X - 1.0))); };
		{
			// Facing the junction where the verge has room beside the bus shelter and the garage, the nearest to it first.
			double Middle = 0.0;
			for (const double X : { 746.0, 750.0, 742.0, 754.0, 758.0, 738.0, 762.0, 722.0, 718.0 })
			{
				if (FootprintFree(Kit, FVector2D(X, RoadYAt(X) - 7.5), FVector2D(3.4, 0.6), RoadYaw(X)))
				{
					Middle = X;
					break;
				}
			}
			if (Middle > 0.0)
			{
				++Laid;
				BarrierRow(Kit, Scans, FVector2D(Middle - 3.0, RoadYAt(Middle - 3.0) - 7.5), FVector2D(Middle + 3.0, RoadYAt(Middle + 3.0) - 7.5), 319);
				UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: the junction's barriers stand at x %.0f."), Middle);
			}
			else
			{
				++Skipped;
				UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: no room for the junction's barriers."));
			}
		}
		enum class EPile : uint8 { Gravel, Wood, Bales, Pallets, Barriers };
		struct FSpot
		{
			double X;
			double Off;
			EPile Pile;
		};
		// The south side's 8 m out, clear of the ground kept along the tarmac; the north side's 12 m, clear of the ground
		// kept under the power line's wires (2.4 m either side of them).
		const FSpot Spots[] = { { 612.0, 12.0, EPile::Gravel }, { 630.0, -8.0, EPile::Wood }, { 647.0, 12.0, EPile::Bales }, { 765.0, -8.0, EPile::Wood }, { 835.0, -8.0, EPile::Pallets }, { 856.0, 12.0, EPile::Bales }, { 872.0, -8.0, EPile::Wood },
			{ 890.0, 12.0, EPile::Barriers } };
		// Each pile's footprint: its middle out from the spot, and its half size along and across the road.
		auto Footprint = [](EPile Pile, double& OutShift, FVector2D& OutHalf)
		{
			switch (Pile)
			{
			case EPile::Gravel:
				OutShift = 0.8;
				OutHalf = FVector2D(2.6, 2.2);
				break;
			case EPile::Bales:
				OutShift = 0.6;
				OutHalf = FVector2D(2.4, 1.6);
				break;
			case EPile::Wood:
				OutShift = 0.0;
				OutHalf = FVector2D(1.4, 0.8);
				break;
			case EPile::Pallets:
				OutShift = 0.0;
				OutHalf = FVector2D(1.6, 1.0);
				break;
			default:
				OutShift = 0.0;
				OutHalf = FVector2D(3.2, 0.6);
				break;
			}
		};
		const TCHAR* const Names[] = { TEXT("gravel heap"), TEXT("cordwood"), TEXT("bales"), TEXT("pallets"), TEXT("barriers") };
		for (const FSpot& Spot : Spots)
		{
			const float Yaw = RoadYaw(Spot.X);
			const FVector2D Out(0.0, Spot.Off > 0.0 ? 1.0 : -1.0);
			double Shift = 0.0;
			FVector2D Half;
			Footprint(Spot.Pile, Shift, Half);
			// Stepped out from the road up to 3 m where its first spot is taken (the wires swing north with the road's bend
			// east of the hamlet).
			FVector2D At = FVector2D::ZeroVector;
			bool bRoom = false;
			for (double Step = 0.0; !bRoom && Step <= 3.0; Step += 1.5)
			{
				At = FVector2D(Spot.X, RoadYAt(Spot.X) + Spot.Off) + Out * Step;
				bRoom = FootprintFree(Kit, At + Out * Shift, Half, Yaw);
			}
			if (!bRoom)
			{
				UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: no room for the %s at (%.1f, %.1f)."), Names[static_cast<int32>(Spot.Pile)], At.X, At.Y);
				++Skipped;
				continue;
			}
			++Laid;
			Kit.Reserve(At + Out * Shift, Half, Yaw, 0.5);
			switch (Spot.Pile)
			{
			case EPile::Gravel:
				// Road stone tipped for the verges, a pair of barriers pushed against it.
			{
				const float Turn = Picks.FRandRange(0.f, 360.f);
				if (!LayScan(Kit, Scans, EMapScan::GravelHeap, At + Out * 0.8, Yaw + (Turn < 180.f ? 0.f : 180.f), 1.f, -5.f))
				{
					Kit.Mesh(EMapMesh::GravelHeap, FTransform(FRotator(0.f, Turn, 0.f), OnGround(Kit, At + Out * 0.8, -8.f), FVector(2.3, 2.0, 125.0 / IronveilMapProps::GravelHeapHeight)),
						EMapCollision::Block, EMapCull::Prop);
				}
			}
				BarrierRow(Kit, Scans, At + FVector2D(3.2, -0.4), At + FVector2D(6.6, -0.2), 320);
				break;
			case EPile::Wood:
				Cordwood(Kit, Scans, At, Yaw + Picks.FRandRange(-6.f, 6.f));
				LayScan(Kit, Scans, EMapScan::TrunkA, At + Out * 1.4 + FVector2D(Picks.FRandRange(-0.8, 0.8), 0.0), Yaw + Picks.FRandRange(-20.f, 20.f), 1.2f, -2.f);
				break;
			case EPile::Bales:
			{
				for (int32 Bale = 0; Bale < 2; ++Bale)
				{
					Put(EMapMesh::RoundBale, At + FVector2D(Bale * 1.85 - 0.9, 0.0), Yaw + 90.f + Picks.FRandRange(-25.f, 25.f));
				}
				break;
			}
			case EPile::Pallets:
				Put(EMapMesh::PalletStack, At, Yaw + Picks.FRandRange(-10.f, 10.f));
				Put(EMapMesh::WaterDrum, At + FVector2D(1.4, 0.2), Picks.FRandRange(0.f, 360.f));
				LayScan(Kit, Scans, EMapScan::DrumRed, At + FVector2D(1.5, -0.6), Picks.FRandRange(0.f, 360.f), 1.f, -1.f);
				LayScan(Kit, Scans, EMapScan::Tyre, At + FVector2D(-1.35, 0.1), Picks.FRandRange(0.f, 360.f), 1.f, -1.f);
				LayScan(Kit, Scans, EMapScan::Tyre, At + FVector2D(-1.3, 0.05), Picks.FRandRange(0.f, 360.f), 1.f, 17.5f);
				break;
			case EPile::Barriers:
				BarrierRow(Kit, Scans, At - FVector2D(3.0, 0.2), At + FVector2D(3.0, 0.2), 321);
				break;
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d cover pieces laid round the hamlet, %d left out for want of room."), Laid, Skipped);
	}

	/** Roots over the ground round the trees that stand in the open and in the woods, so no trunk stands on the floor like a post. */
	void TreeRoots(FIronveilMapKit& Kit)
	{
		// The broadleaves (IronveilMapBroadleaves) have roots of their own, and a dead tree's have sunk back into the earth.
		TMap<EMapMesh, UStaticMesh*> Meshes;
		for (const EMapMesh Kind : { EMapMesh::Fir, EMapMesh::TallPine })
		{
			Meshes.Add(Kind, IronveilMapConifers::BuildRoots(Kind));
		}
		// The other grown firs and pines have the same feet, seen only where they stand in the open: in the wood the undergrowth
		// hides them, and there they would cost more than the trees' own trunks.
		for (const EMapMesh Kind : { EMapMesh::Fir2, EMapMesh::Fir3, EMapMesh::FirForest2, EMapMesh::FirHalfDead, EMapMesh::FirHalfDead2 })
		{
			Meshes.Add(Kind, Meshes.FindRef(EMapMesh::Fir));
		}
		for (const EMapMesh Kind : { EMapMesh::TallPine2, EMapMesh::PineOld, EMapMesh::PineOld2 })
		{
			Meshes.Add(Kind, Meshes.FindRef(EMapMesh::TallPine));
		}
		FRandomStream Picks(2055);
		int32 Placed = 0;
		int32 Uneven = 0;
		const FBox2D Area = IronveilMapSlice::PlayableArea();
		// How far the ground sinks under the plane the roots are laid on, at the most, within Reach metres of P (cm).
		auto Falls = [&Kit](const FVector2D& P, double Reach)
		{
			const double Here = Kit.Geography.HeightAt(P);
			double Most = 0.0;
			for (int32 Turn = 0; Turn < 4; ++Turn)
			{
				const FVector2D Off = Turned(FVector2D(Reach, 0.0), 45.0 * Turn);
				Most = FMath::Max(Most, Here - 0.5 * (Kit.Geography.HeightAt(P + Off) + Kit.Geography.HeightAt(P - Off)));
			}
			return Most;
		};
		Kit.EachTree([&](const FVector2D& World, EMapMesh Kind, float Scale)
		{
			const FVector2D P(World.Y / 100.0 + FIronveilMapGeography::MapSize * 0.5, World.X / 100.0 + FIronveilMapGeography::MapSize * 0.5);
			const float Yaw = Picks.FRandRange(0.f, 360.f);
			UStaticMesh* const Mesh = Meshes.FindRef(Kind);
			if (!Mesh || Scale < 0.55f || !Area.IsInside(P) || !Kit.ClearOfStructures(P, 1.0) || Kit.Geography.RoadDistance(P) < 1.5
				|| (Kind != EMapMesh::Fir && Kind != EMapMesh::TallPine && Kit.TreesWithin(P, 8.0) > 5))
			{
				return;
			}
			// On a hump their ends would stand clear of the soil.
			if (Falls(P, 1.4) > 8.0)
			{
				++Uneven;
				return;
			}
			Kit.Clump(Mesh, FTransform(OnSlope(Kit, P, Yaw, 1.2), OnGround(Kit, P, 0.f), FVector(Scale * IronveilMapConifers::FootRadius(Kind) / IronveilMapConifers::RootTrunk)));
			++Placed;
		});
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: roots round %d trees, %d more on ground too uneven for them."), Placed, Uneven);
	}

	/**
	 * What still stands in the plots (gate 2, 2026-12-24: the open land was one pasture): the kitchen ground's greens in rows
	 * down its ridges, gaps where they were cut and the eastern third cleared, walked and shot through. No crop and no reeds
	 * stand anywhere (the owner, 2026-12-25). Their own random stream.
	 */
	void PlotCrops(FIronveilMapKit& Kit)
	{
		UStaticMesh* const Greens = IronveilMapGround::BuildGreens();
		if (!Greens)
		{
			return;
		}
		FRandomStream Picks(2073);
		int32 Heads = 0;
		// The ridges as the ground has them: 1.5 m apart, wandering by the same noise.
		for (int32 Ridge = 441; Ridge <= 459; ++Ridge)
		{
			for (double Y = 727.0; Y < 750.0; Y += 0.52)
			{
				const FVector2D On(1.5 * Ridge, Y);
				const FVector2D P(1.5 * Ridge - 0.5 * (Noise(On / 6.0, 734) - 0.5) + Picks.FRandRange(-0.07, 0.07), Y + Picks.FRandRange(-0.12, 0.12));
				const float Chance = Picks.FRand();
				const float Size = Picks.FRandRange(0.72f, 1.2f);
				const float Yaw = Picks.FRandRange(0.f, 360.f);
				// Whole lengths of a row cut, and the rest thinning out toward the cleared end.
				const double Left = FMath::SmoothStep(0.2, 0.3, Noise(FVector2D(Ridge * 3.7, Y / 4.5), 119)) * (1.0 - FMath::SmoothStep(676.0, 684.0, P.X + 5.0 * (Noise(P / 5.0, 120) - 0.5)));
				// A third of what grew is picked, here a few heads and there a whole length, so no row runs on unbroken (gate 3, 2026-12-25).
				const double Picked = FMath::SmoothStep(0.36, 0.66, 0.6 * Noise(P / 1.9, 127) + 0.4 * Noise(P / 0.8, 128));
				if (Chance > FMath::Lerp(0.92, 0.26, Picked) * Left || IronveilMapPlots::At(P).Dug < 0.7 || PathWear(P) > 0.2 || !Kit.IsFree(P, 0.3) || Kit.DistanceToTree(P, 3.0) < 1.4
					|| IronveilMapPlots::Heaps().ContainsByPredicate([&P](const FBox2D& Heap) { return Heap.ExpandBy(1.3).IsInside(P); }))
				{
					continue;
				}
				Kit.Clump(Greens, FTransform(OnSlope(Kit, P, Yaw, 0.6), OnGround(Kit, P, -1.f), FVector(Size)), EMapCull::Small);
				++Heads;
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d greens in the kitchen ground."), Heads);
	}

	/**
	 * Long grass and weeds where no mower or foot reaches (slice review 6, 2026-12-22: every wall and fence still rose
	 * out of clean ground): clumps along the foot of each building and either side of each wall and fence, 0.3 to 0.8 m
	 * out, in runs with longer gaps between them, and every 6 to 10 m of them a taller weed; clear of the doors,
	 * the gates, the paths, the drive and the roads. Set down one by one: the cover map's cells (3.125 m) are far too
	 * coarse for a strip this narrow.
	 */
	void WallGrowth(FIronveilMapKit& Kit, const FScans& Scans, TConstArrayView<FVector2D> Stores, FRandomStream& Random)
	{
		const TArray<UStaticMesh*>& Cover = Kit.Art.GroundCover;
		const int32 TallIndex = static_cast<int32>(IronveilMapFoliage::ECover::TallGrass);
		if (!Cover.IsValidIndex(TallIndex))
		{
			return;
		}
		UStaticMesh* const Tall = Cover[TallIndex];
		// Doors, gates and what stands against the walls, each kept clear to Reach metres.
		struct FOpening
		{
			FVector2D At;
			double Reach;
		};
		const FVector2D BarnWest(BarnCenter.X - 8.6, BarnCenter.Y - 1.5);
		const FOpening Openings[] = { { { 762.0, ShopCenter.Y + 6.0 }, 1.8 }, { { 767.8, 726.5 }, 1.6 }, { { 767.6, 730.1 }, 1.6 }, { { FarmhouseCenter.X, FarmhouseCenter.Y - 4.0 }, 2.0 },
			{ { FarmhouseCenter.X, FarmPlot.Min.Y }, 2.3 }, { { FarmPlot.Max.X, FarmPlot.Min.Y + 22.0 }, 3.3 }, { { 727.0, FarmPlot.Max.Y }, 3.0 },
			{ { Allotment.Min.X + 7.5, Allotment.Min.Y }, 2.2 }, { { TowerCenter.X - 6.0, TowerCenter.Y - 1.0 }, 2.7 }, { { ShedCenter.X + 1.5, ShedCenter.Y }, 1.8 },
			{ BarnWest, 0.6 }, { BarnWest + FVector2D(0.0, 3.0), 0.6 }, { { 789.2, CottageGardenFront }, 1.6 }, { { 793.4, CottageGardenFront }, 1.3 },
			{ { 785.0, CottageGardenFront - 2.2 }, 1.3 } };
		auto Clear = [&](const FVector2D& P)
		{
			for (const FOpening& Opening : Openings)
			{
				if (FVector2D::Distance(P, Opening.At) < Opening.Reach)
				{
					return false;
				}
			}
			return PathWear(P) < 0.25 && DriveWear(P) < 0.2 && Kit.Geography.RoadDistance(P) > 1.5;
		};
		auto Place = [&](const FVector2D& P, float Scale)
		{
			const FRotator Turn(Random.FRandRange(-6.f, 6.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-6.f, 6.f));
			Kit.Clump(Tall, FTransform(Turn, OnGround(Kit, P, -3.f), FVector(Scale)));
		};
		int32 Placed = 0;
		// Along A to B on the side Out (a unit map direction): runs 2 to 5 m long with 5 to 11 m between them, a clump every
		// 0.45 m or so in a run, by turns 0.3 and 0.6 m out from the face, so they merge into a band (vegetation review,
		// Round 7, 2026-12-22: single tufts at random read as a dotted row); every 6 to 10 m a taller weed.
		auto Strip = [&](const FVector2D& A, const FVector2D& B, const FVector2D& Out)
		{
			const double Length = FVector2D::Distance(A, B);
			const FVector2D Along = (B - A) / FMath::Max(Length, 1.e-3);
			double NextWeed = Random.FRandRange(6.0, 10.0);
			double At = Random.FRandRange(0.0, 2.0);
			while (At < Length)
			{
				const double RunEnd = FMath::Min(At + Random.FRandRange(2.0, 5.0), Length);
				bool bNear = Random.FRand() < 0.5f;
				for (; At < RunEnd; At += Random.FRandRange(0.38, 0.52))
				{
					const FVector2D P = A + Along * At + Out * ((bNear ? 0.3 : 0.6) + Random.FRandRange(-0.08, 0.08));
					bNear = !bNear;
					if (!Clear(P))
					{
						continue;
					}
					const bool bWeed = At >= NextWeed;
					NextWeed = bWeed ? At + Random.FRandRange(6.0, 10.0) : NextWeed;
					Place(P, bWeed ? Random.FRandRange(1.25f, 1.45f) : Random.FRandRange(0.75f, 1.15f));
					++Placed;
				}
				At = RunEnd + Random.FRandRange(5.0, 11.0);
			}
		};
		// Shrubs seeded at the same feet (gate 0, 2026-12-23: every wall and fence met mown lawn): a bunch every 4 to 7 m on
		// Share of its places, a shrub with one or two lower weeds against it, standing clear of the face by most of its
		// own reach. Never by a door, a gate or a window one climbs through, nor in the yards' stores. From a stream of
		// their own, so the grass keeps its picks.
		FRandomStream Shoots(2042);
		int32 Shrubs = 0;
		auto Grows = [&](const FVector2D& P, double Radius)
		{
			for (const FOpening& Opening : Openings)
			{
				if (FVector2D::Distance(P, Opening.At) < Opening.Reach + Radius * 0.7)
				{
					return false;
				}
			}
			for (const FVector2D& Store : Stores)
			{
				if (FVector2D::Distance(P, Store) < Radius + 0.6)
				{
					return false;
				}
			}
			return Clear(P) && !Kit.NearKeepClear(P, Radius + 0.5);
		};
		auto Plant = [&](EMapScan Kind, const FVector2D& P, float Scale)
		{
			const FRotator Lean(Shoots.FRandRange(-4.f, 4.f), 0.f, Shoots.FRandRange(-4.f, 4.f));
			const float Yaw = Shoots.FRandRange(0.f, 360.f);
			const UStaticMesh* const Mesh = Scans.Mesh(Kind);
			if (Mesh && Grows(P, Mesh->GetBoundingBox().GetExtent().X * Scale * 0.01))
			{
				const bool bShrub = Kind >= EMapScan::ShrubOliveSmall && Kind <= EMapScan::FirTall;
				LayScan(Kit, Scans, Kind, P, Yaw, Scale, -1.f, EMapCollision::None, bShrub ? EMapCull::Small : EMapCull::Grass, Lean, bShrub);
				++Shrubs;
				return true;
			}
			return false;
		};
		const EMapScan Leaders[] = { EMapScan::ShrubOliveSmall, EMapScan::ShrubOlive, EMapScan::ShrubRustSmall, EMapScan::ShrubOliveSmall, EMapScan::ShrubRust, EMapScan::ShrubOliveSmall,
			EMapScan::SeedHeads, EMapScan::ShrubOlive };
		// No ferns, which want the wood's shade: out in the grass one stood like a little palm. No nettles, dark single weeds
		// in the pale grass: they grow at the wood's edge.
		const EMapScan Followers[] = { EMapScan::ShrubRustSmall, EMapScan::SeedHeads, EMapScan::SeedHeads, EMapScan::ShrubOliveSmall, EMapScan::SeedHeads };
		auto Bunches = [&](const FVector2D& A, const FVector2D& B, const FVector2D& Out, float Share)
		{
			const double Length = FVector2D::Distance(A, B);
			const FVector2D Along = (B - A) / FMath::Max(Length, 1.e-3);
			for (double At = Shoots.FRandRange(0.8, 4.5); At < Length - 0.5; At += Shoots.FRandRange(4.0, 7.0))
			{
				const float Roll = Shoots.FRand();
				const EMapScan Kind = Leaders[Shoots.RandRange(0, UE_ARRAY_COUNT(Leaders) - 1)];
				const float Scale = Shoots.FRandRange(0.85f, 1.2f);
				const UStaticMesh* const Mesh = Scans.Mesh(Kind);
				if (Roll > Share || !Mesh)
				{
					continue;
				}
				const double Radius = Mesh->GetBoundingBox().GetExtent().X * Scale * 0.01;
				const FVector2D Foot = A + Along * At + Out * (0.2 + Radius * 0.85);
				if (!Plant(Kind, Foot, Scale))
				{
					continue;
				}
				double Side = Shoots.FRand() < 0.5f ? -1.0 : 1.0;
				for (int32 Beside = Shoots.RandRange(1, 2); Beside > 0; --Beside, Side = -Side)
				{
					Plant(Followers[Shoots.RandRange(0, UE_ARRAY_COUNT(Followers) - 1)], Foot + Along * Side * (Radius + Shoots.FRandRange(0.1, 0.5)) - Out * Shoots.FRandRange(-0.15, 0.25),
						Shoots.FRandRange(0.8f, 1.15f));
				}
			}
		};
		// A building's sides (Half its half size in metres), all but those whose bits Skip sets (1 south, 2 east, 4 north,
		// 8 west).
		auto Foot = [&](const FVector2D& Center, const FVector2D& Half, uint8 Skip)
		{
			const FVector2D SW = Center - Half;
			const FVector2D NE = Center + Half;
			const FVector2D Corners[] = { SW, { NE.X, SW.Y }, NE, { SW.X, NE.Y } };
			const FVector2D Outs[] = { { 0.0, -1.0 }, { 1.0, 0.0 }, { 0.0, 1.0 }, { -1.0, 0.0 } };
			for (int32 Side = 0; Side < 4; ++Side)
			{
				if (!(Skip & (1 << Side)))
				{
					Strip(Corners[Side], Corners[(Side + 1) % 4], Outs[Side]);
					Bunches(Corners[Side], Corners[(Side + 1) % 4], Outs[Side], 0.9f);
				}
			}
		};
		// The shop's forecourt, the farmhouse's yard behind it, the barn's front with its drive and the hut's doored ends.
		Foot(ShopCenter, { 5.0, 6.0 }, 1);
		Foot(FarmhouseCenter, { 6.0, 4.0 }, 4);
		Foot(BarnCenter, { 7.0, 4.5 }, 1);
		Foot(ShedCenter, { 1.5, 1.25 }, 0);
		Foot(HutCenter, { 4.3, 6.0 }, 1 | 4);
		// The cottage (the house 2 m behind its footprint's middle) but for its front, and its picket-fenced front garden.
		Foot(CottageCenter - FVector2D(0.0, 2.0), { 4.0, 3.25 }, 4);
		// Walls and fences, both sides.
		auto Fence = [&](const FVector2D& A, const FVector2D& B)
		{
			const FVector2D Along = (B - A).GetSafeNormal();
			const FVector2D Out(Along.Y, -Along.X);
			Strip(A, B, Out);
			Strip(A, B, -Out);
			Bunches(A, B, Out, 0.6f);
			Bunches(A, B, -Out, 0.6f);
		};
		const FVector2D SW = FarmPlot.Min;
		const FVector2D NE = FarmPlot.Max;
		Fence(SW, { NE.X, SW.Y });
		Fence({ NE.X, SW.Y }, NE);
		Fence(NE, { SW.X, NE.Y });
		Fence({ SW.X, NE.Y }, SW);
		Fence(Allotment.Min, { Allotment.Max.X, Allotment.Min.Y });
		Fence({ Allotment.Min.X, Allotment.Max.Y }, Allotment.Min);
		Fence(Allotment.Max, { Allotment.Min.X, Allotment.Max.Y });
		Fence(FieldFenceA, FieldFenceB);
		const FVector2D Lo = TowerCenter - FVector2D(6.0, 6.0);
		const FVector2D Hi = TowerCenter + FVector2D(6.0, 6.0);
		Fence(Lo, { Hi.X, Lo.Y });
		Fence({ Hi.X, Lo.Y }, Hi);
		Fence(Hi, { Lo.X, Hi.Y });
		Fence({ Lo.X, Hi.Y }, Lo);
		Fence({ 785.0, CottageGardenFront }, { 795.0, CottageGardenFront });
		Fence({ 785.0, CottageGardenFront }, { 785.0, CottageGardenFront - 4.0 });
		Fence({ 795.0, CottageGardenFront }, { 795.0, CottageGardenFront - 4.0 });

		// The verges the flail does not reach, both sides of the country road: every 8 to 14 m a bunch of a shrub or two and
		// the weeds round it, 2 to 4 m off the tarmac, the shrubs knee to waist high so no one stands hidden at the roadside.
		for (const double Side : { -1.0, 1.0 })
		{
			for (double X = 602.0 + Shoots.FRandRange(0.0, 6.0); X < 900.0; X += Shoots.FRandRange(8.0, 14.0))
			{
				const FVector2D Middle(X, RoadYAt(X) + Side * (RoadWidth * 0.5 + Shoots.FRandRange(2.1, 3.8)));
				const int32 Count = Shoots.RandRange(3, 6);
				bool bLed = false;
				for (int32 Index = 0; Index < Count; ++Index)
				{
					const double Angle = Shoots.FRandRange(0.f, 2.f * PI);
					const FVector2D At = Middle + FVector2D(FMath::Cos(Angle) * 1.7, FMath::Sin(Angle) * 0.8) * (Index == 0 ? 0.0 : FMath::Sqrt(Shoots.FRandRange(0.25f, 1.f)));
					const bool bShrub = Index == 0 || (Index == 1 && Count > 4);
					const EMapScan Kind = bShrub ? Leaders[Shoots.RandRange(0, UE_ARRAY_COUNT(Leaders) - 1)] : Followers[Shoots.RandRange(0, UE_ARRAY_COUNT(Followers) - 1)];
					const float Scale = Shoots.FRandRange(0.8f, 1.15f);
					bool bClear = Kit.IsFree(At, 0.4) && Kit.DistanceToTree(At, 3.0) > 1.0;
					for (const FVector2D& Spawn : Spawns)
					{
						bClear &= FVector2D::Distance(At, Spawn) > 3.0;
					}
					// The weeds only round a shrub that found room: alone in the grass each reads as a thing set down.
					if (bClear && (Index == 0 || bLed))
					{
						const bool bStood = Plant(Kind, At, Scale);
						bLed |= Index == 0 && bStood;
					}
				}
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d clumps of long grass and weeds at the walls' and fences' feet, %d shrubs there and on the verges."), Placed, Shrubs);
	}

	/** The widest open ground left (map metres): its middle, and how far from there the nearest cover stands. */
	struct FOpenGround
	{
		FVector2D At = FVector2D::ZeroVector;
		double Reach = 0.0;
	};

	/** Whether a map point is rough grass a bush may stand on: no yard, field, trodden way or road, clear of the trunks, the doors and the spawns. */
	bool IsRoughGround(const FIronveilMapKit& Kit, const FVector2D& At)
	{
		for (const FBox2D& Yard : { FarmPlot, CottageGarden, Allotment })
		{
			if (Yard.ExpandBy(1.5).IsInside(At))
			{
				return false;
			}
		}
		for (const FBox2D& Plot : { StubblePlot, PloughedPlot, EastPlot, HighPlough })
		{
			if (PlotWeight(At, Plot) > 0.15)
			{
				return false;
			}
		}
		for (const FVector2D& Spawn : Spawns)
		{
			if (FVector2D::Distance(At, Spawn) < 4.0)
			{
				return false;
			}
		}
		return WoodDepth(At) < 0.5 && EastFieldWeight(At) < 0.15 && PathWear(At) < 0.15 && DriveWear(At) < 0.15 && Kit.Geography.RoadDistance(At) > 4.5 && Kit.IsFree(At, 0.7)
			&& Kit.DistanceToTree(At, 4.0) > 1.2 && !Kit.NearKeepClear(At, 1.6);
	}

	/** The ways over the open land and round the woods that the walk check takes and nobody has trodden. */
	const TArray<IronveilMapPlotFences::FWalk>& OpenWalks()
	{
		static const TArray<IronveilMapPlotFences::FWalk> All = []()
		{
			TArray<IronveilMapPlotFences::FWalk> Walks = {
				{ TEXT("Open land: across the kitchen ground"), { { 671.0, 729.0 }, { 671.0, 735.0 }, { 671.0, 741.0 } } },
				{ TEXT("Open land: over the muck heap"), { { 779.0, 661.0 }, { 784.0, 661.0 }, { 789.5, 661.0 } } },
				{ TEXT("Open land: through the High Field's ditch"), { { 676.0, 781.0 }, { 676.0, 795.0 } } },
				{ TEXT("Open land: over the root ground's bank"), { { 682.0, 748.0 }, { 682.0, 756.0 } } },
				{ TEXT("Open land: down the step under the north hedge"), { { 692.0, 823.0 }, { 692.0, 810.0 } } },
				{ TEXT("Open land: through the eastern stubble's ditch"), { { 828.0, 698.0 }, { 828.0, 687.0 } } },
				{ TEXT("Woods: the High Wood's ride"), TArray<FVector2D>(WoodRide, UE_ARRAY_COUNT(WoodRide)) },
				{ TEXT("Woods: up the saddle"), { { 757.0, 806.0 }, { 752.0, 840.0 }, { 748.0, 893.0 } } },
				{ TEXT("Woods: round the Tower Copse"), { { 833.0, 772.0 }, { 838.0, 798.0 }, { 874.0, 806.0 }, { 893.0, 792.0 } } },
			};
			Walks.Append(IronveilMapPlotFences::Walks());
			return Walks;
		}();
		return All;
	}

	/** How far a map point lies from the nearest of those ways (metres), so neither a trunk nor a boulder comes to stand in one. */
	double OpenWalkGap(const FVector2D& P)
	{
		double Nearest = MAX_dbl;
		for (const IronveilMapPlotFences::FWalk& Walk : OpenWalks())
		{
			for (int32 Index = 1; Index < Walk.Points.Num(); ++Index)
			{
				Nearest = FMath::Min(Nearest, SegmentGap(P, Walk.Points[Index - 1], Walk.Points[Index]));
			}
		}
		return Nearest;
	}

	/** Whether something solid, Half across, can be set down in the open at a map point, out of everyone's way. */
	bool HasRoomForCover(const FIronveilMapKit& Kit, const FVector2D& At, double Half)
	{
		for (const FVector2D& Spawn : Spawns)
		{
			if (FVector2D::Distance(At, Spawn) < 6.0)
			{
				return false;
			}
		}
		// Nor with a corner in a trodden way.
		for (int32 Side = 0; Side < 8; ++Side)
		{
			const double Angle = Side * UE_DOUBLE_PI / 4.0;
			if (PathWear(At + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Half) > 0.25)
			{
				return false;
			}
		}
		// A big trunk lies out some 2 m past its Half.
		return FootprintFree(Kit, At, FVector2D(Half, Half), 0.f) && Kit.Geography.RoadDistance(At) > 4.5 && PathWear(At) < 0.1 && DriveWear(At) < 0.1
			&& !Kit.NearKeepClear(At, Half + 1.3) && OpenWalkGap(At) > Half + 2.4;
	}

	/**
	 * What is left of the farm's old field hedges (map metres), along the margins its fields and pastures still show: round
	 * the High Field and across the meadow to the wood's foot, the pasture's sides and the hedgerow behind the road. Their
	 * banks lie under them (IronveilMapPlots).
	 */
	const TArray<FVector2D> OldHedges[] = {
		{ { 650.0, 717.0 }, { 651.5, 760.0 }, { 651.0, 812.0 }, { 646.0, 872.0 } },
		{ { 612.0, 822.0 }, { 655.0, 816.5 }, { 706.0, 816.5 }, { 733.0, 812.0 } },
		{ { 607.0, 724.0 }, { 611.0, 775.0 }, { 604.0, 846.0 } },
		{ { 615.0, 771.0 }, { 647.0, 766.0 } },
		{ { 610.0, 872.0 }, { 656.0, 860.0 }, { 692.0, 853.0 } },
		{ { 731.0, 771.0 }, { 734.0, 806.0 } },
		{ { 657.0, 700.0 }, { 657.5, 660.0 }, { 655.0, 646.0 } },
		{ { 606.0, 668.0 }, { 653.0, 671.0 } },
		{ { 866.0, 708.0 }, { 867.0, 680.0 }, { 865.0, 648.0 } },
		{ { 809.0, 685.0 }, { 809.0, 656.0 } },
		{ { 846.0, 731.0 }, { 849.0, 752.0 }, { 845.0, 763.0 } },
		{ { 664.0, 690.0 }, { 752.0, 690.0 } },
		{ { 812.0, 690.0 }, { 862.0, 690.0 } },
		{ { 659.5, 761.4 }, { 689.0, 761.2 }, { 697.0, 764.4 }, { 701.2, 770.0 }, { 702.6, 777.0 } },
		{ { 776.0, 801.4 }, { 763.0, 807.6 }, { 751.0, 813.4 } },
		{ { 883.0, 713.0 }, { 885.0, 690.0 }, { 882.0, 664.0 }, { 880.0, 646.0 } },
		// And on past the square, so its fields do not end where the walking does.
		{ { 817.0, 598.0 }, { 822.0, 562.0 }, { 838.0, 526.0 } },
		{ { 598.0, 667.0 }, { 574.0, 674.0 } },
		{ { 603.0, 847.0 }, { 593.0, 880.0 }, { 592.0, 924.0 } },
		{ { 764.0, 903.0 }, { 757.0, 938.0 }, { 746.0, 978.0 } },
		{ { 800.0, 913.0 }, { 832.0, 924.0 }, { 862.0, 951.0 } },
		{ { 903.0, 689.0 }, { 934.0, 686.0 }, { 962.0, 692.0 } },
	};

	/** The old hedges one crosses open ground by, from one place to the next: these keep their cover close together. */
	const TArray<FVector2D> CrossingHedges[] = {
		// Those that came to light with the woods' clearing (2026-12-24): along the foot of the pasture east of the Gate Copse;
		// north of the road up the east field, past the Tower Copse; and up the saddle between the Top Copse and the High Wood.
		{ { 798.0, 638.0 }, { 836.0, 636.0 } },
		{ { 884.0, 729.0 }, { 889.0, 752.0 }, { 886.0, 780.0 }, { 889.0, 808.0 } },
		{ { 765.0, 822.0 }, { 761.0, 850.0 }, { 764.0, 897.0 } },
		// By the old lane from the meadow up to the Top Copse, on over the saddle's head to the High Wood's ride, and round the two
		// southern corners.
		{ { 724.0, 820.0 }, { 727.0, 842.0 }, { 724.0, 862.0 } },
		{ { 772.0, 897.0 }, { 798.0, 893.0 }, { 824.0, 896.0 } },
		{ { 604.0, 642.0 }, { 609.0, 620.0 }, { 606.0, 598.0 } },
		{ { 880.0, 641.0 }, { 884.0, 622.0 }, { 879.0, 600.0 } },
		{ { 888.0, 637.0 }, { 906.0, 631.0 }, { 934.0, 628.0 } },
	};

	/**
	 * How much of a plot's margin P lies on (0 to 1): on its bank, by its fence, before the wood. Stones, trunks and thickets
	 * belong there and nowhere else: evenly spaced over the open grass they read as sown (gate 2, 2026-12-24).
	 */
	double Margin(const FVector2D& P)
	{
		const IronveilMapPlots::FLand Land = IronveilMapPlots::At(P);
		const bool bWoodFoot = Land.Plot < 0.5 && WoodDepth(P) > -13.0;
		return bWoodFoot ? 1.0 : FMath::Max(Land.Edge, 1.0 - FMath::SmoothStep(1.6, 3.4, FenceGap(P)));
	}

	/**
	 * An old hedge along Line, long since let go: stubs with gaps to run and shoot through, each a few thickets that rise from
	 * weeds at their ends to bushes over a man's head, olive and rust by turns. In it lies what stopped the plough, chest high: a trunk down
	 * along it, one off its stump, a stone too big to shift. Only that is solid. The bushes are drawn as far as the stones, so
	 * from the hills it stays a hedge.
	 * On a field's margin the stubs run to 40 m with gaps as long, and what lies in one is mostly timber or mostly stone, here
	 * close together and there far apart: stubs of one length, each with its bush, boulder and log, read as one group set down
	 * over and over (gate 3, 2026-12-24). One crossed along (bCrossing) has short gaps and something solid every 7 to 13 m.
	 */
	void OldHedge(FIronveilMapKit& Kit, const FScans& Scans, FRandomStream& Random, TConstArrayView<FVector2D> Line, bool bCrossing, int32& Bushes, int32& Solids)
	{
		double Length = 0.0;
		for (int32 Index = 1; Index < Line.Num(); ++Index)
		{
			Length += FVector2D::Distance(Line[Index - 1], Line[Index]);
		}
		// The line's point and direction so far along it, wandering a metre or so off the ruled one.
		auto Along = [&Line](double S, FVector2D& Way)
		{
			for (int32 Index = 1; Index < Line.Num(); ++Index)
			{
				const double Leg = FVector2D::Distance(Line[Index - 1], Line[Index]);
				if (S <= Leg || Index == Line.Num() - 1)
				{
					Way = (Line[Index] - Line[Index - 1]) / Leg;
					const FVector2D On = Line[Index - 1] + Way * S;
					return On + FVector2D(-Way.Y, Way.X) * 3.2 * (Noise(On / 11.0, 72) - 0.5);
				}
				S -= Leg;
			}
			return Line.Last();
		};
		auto ToNext = [&Random, bCrossing]()
		{
			if (bCrossing)
			{
				return Random.FRandRange(7.0, 12.5);
			}
			return Random.FRand() < 0.3f ? Random.FRandRange(5.0, 8.0) : Random.FRandRange(16.0, 26.0);
		};
		for (double Start = Random.FRandRange(0.0, bCrossing ? 6.0 : 14.0); Start < Length - 5.0;)
		{
			const double Stub = FMath::Min(bCrossing ? Random.FRandRange(13.0, 28.0) : Random.FRandRange(18.0, 40.0), Length - Start);
			const bool bTimber = Random.FRand() < 0.5f;
			TArray<FVector2D> Stones;
			FVector2D Way;
			for (double S = Start + Random.FRandRange(2.5, 4.5); S < Start + Stub - 1.5; S += ToNext())
			{
				const FVector2D At = Along(S, Way);
				if (!HasRoomForCover(Kit, At, 1.2) || PlotWeight(At, StubblePlot) + PlotWeight(At, EastPlot) + PlotWeight(At, PloughedPlot) > 0.3 || Kit.DistanceToTree(At, 4.0) < 2.2)
				{
					continue;
				}
				const float Yaw = ViewYaw(Way) + Random.FRandRange(-12.f, 12.f);
				++Solids;
				// A broad stone wants more room than a trunk, which lies where there is none.
				if (Random.FRand() >= (bTimber ? 0.8f : 0.15f) && HasRoomForCover(Kit, At, 1.9))
				{
					Outcrop(Kit, Scans, Random, At, Way, BroadBoulders, FieldStones, Random.FRandRange(90.0, 125.0), Random.RandRange(1, 3));
					Stones.Add(At);
					Kit.DarkFoot(At, 1.9);
				}
				// The thin trunk hides nobody: only where cover is not counted on.
				else if (bCrossing || Random.FRand() < 0.65f)
				{
					LayScan(Kit, Scans, EMapScan::TrunkB, At, Yaw, Random.FRandRange(1.5f, 1.75f), -5.f);
				}
				else
				{
					LayScan(Kit, Scans, EMapScan::TrunkA, At, Yaw + 14.f, Random.FRandRange(1.4f, 1.6f), -5.f);
					LayScan(Kit, Scans, EMapScan::StumpB, At + Way * 2.9, Yaw, Random.FRandRange(1.f, 1.3f), -3.f);
				}
				Kit.Reserve(At, FVector2D(1.3, 0.9), ViewYaw(Way), 0.2);
			}
			const EMapScan Tall[] = { EMapScan::ShrubOliveTall, EMapScan::ShrubRustTall };
			const EMapScan Middling[] = { EMapScan::ShrubOlive, EMapScan::ShrubRust };
			const EMapScan Low[] = { EMapScan::ShrubOliveSmall, EMapScan::ShrubRustSmall };
			const EMapScan Weeds[] = { EMapScan::LowBramble, EMapScan::ShrubOliveSmall, EMapScan::SeedHeads, EMapScan::ShrubRustSmall, EMapScan::LowBramble };
			auto Set = [&](EMapScan Kind, const FVector2D& At, bool bShrub)
			{
				const float Scale = Random.FRandRange(0.85f, 1.22f);
				const float Yaw = Random.FRandRange(0.f, 360.f);
				const FRotator Lean(Random.FRandRange(-6.f, 6.f), 0.f, Random.FRandRange(-6.f, 6.f));
				const bool bInStone = Stones.ContainsByPredicate([&At](const FVector2D& Stone) { return FVector2D::Distance(At, Stone) < 1.3; });
				if (!bInStone && IsRoughGround(Kit, At) && LayScan(Kit, Scans, Kind, At, Yaw, Scale, -1.f, EMapCollision::None, bShrub ? EMapCull::Building : EMapCull::Small, Lean, bShrub))
				{
					++Bushes;
					if (bShrub)
					{
						const FVector Half = Scans.Mesh(Kind)->GetBoundingBox().GetExtent() * Scale / 100.0;
						Kit.DarkFoot(At, FMath::Max(Half.X, Half.Y) + 0.7);
					}
				}
			};
			// Drawn together into thickets with a gap to the next, some 8 m on a margin and 5 where one crosses: at one even step
			// they stood like a nursery's row once no crop hid their feet (2026-12-25), and in clumps of two or three a couple of
			// metres apart they still made one thin line from the air (drop review 2, 2026-12-27). No two are of one length, nor evenly set.
			// As many plants in two thirds as many thickets, 5 to 8 m long and as far apart: the shorter ones still ran in a dotted line
			// (drop's world, round 3).
			const int32 Thickets = FMath::Max(1, FMath::RoundToInt32(Stub / (bCrossing ? 10.0 : 15.0)));
			const double Reach = Stub / Thickets;
			for (double S = Start; S < Start + Stub; S += Random.FRand() < 0.68f ? Random.FRandRange(0.65, 1.0) : Random.FRandRange(2.3, 3.6))
			{
				const int32 Thicket = FMath::Min(FMath::FloorToInt32((S - Start) / Reach), Thickets - 1);
				// Where in its thicket the plant stands, end to end.
				const double Share = FMath::Clamp((S - Start) / Reach - Thicket, 0.0, 1.0);
				const FVector2D Own(Line[0].X + Line[0].Y, Start + 7.3 * Thicket);
				const double Drawn = FMath::Lerp(0.34, 0.56, Noise(Own, 76));
				const double Middle = 0.5 + 0.4 * (Noise(Own, 77) - 0.5);
				const FVector2D At = Along(Start + (Thicket + Middle + (Share - 0.5) * Drawn) * Reach, Way);
				const FVector2D Side(-Way.Y, Way.X);
				// Highest in the thicket's middle, broken by a noise and sagging for metres at a time; the leaf's colour in runs of some 8 m.
				const double Rise = FMath::Sqrt(FMath::Sin(UE_DOUBLE_PI * Share)) * (0.7 + 0.6 * Noise(At / 3.1, 73)) * (0.7 + 0.45 * Noise(At / 12.0, 75));
				const int32 Leaf = Noise(At / 8.0, 74) > 0.56 ? 1 : 0;
				Set(Rise > 0.88 ? Tall[Leaf] : (Rise > 0.52 ? Middling[Leaf] : Low[Leaf]), At + Side * Random.FRandRange(-1.3, 1.3), true);
				for (const double Foot : { -1.0, 1.0 })
				{
					const double Out = Random.FRandRange(1.2, 2.1);
					const EMapScan Weed = Weeds[Random.RandRange(0, UE_ARRAY_COUNT(Weeds) - 1)];
					if (Random.FRand() < 0.38f)
					{
						Set(Weed, At + Side * Foot * Out, false);
					}
				}
			}
			Start += Stub + (bCrossing ? Random.FRandRange(7.0, 13.0) : Random.FRandRange(18.0, 38.0));
		}
	}

	/**
	 * Unseen walls round the playable square. The land goes on past it as scenery one cannot stand on: whoever walked out fell
	 * through it and died (2026-12-25). They stop players only; shots, sight and the camera pass.
	 */
	void EdgeWalls(FIronveilMapKit& Kit)
	{
		// Half a metre of solid ground is left outside a wall's near face, and it stands higher than anyone gets by a jump off a tree or rock.
		constexpr double Inside = 0.5;
		constexpr double Thick = 1.5;
		constexpr double Over = 40.0;
		constexpr double Under = 5.0;
		const FBox2D Area = IronveilMapSlice::PlayableArea();
		const FVector2D Corners[] = { Area.Min, FVector2D(Area.Max.X, Area.Min.Y), Area.Max, FVector2D(Area.Min.X, Area.Max.Y) };
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const FVector2D A = Corners[Side];
			const FVector2D B = Corners[(Side + 1) % 4];
			const FVector2D Along = (B - A).GetSafeNormal();
			// The corners run anticlockwise, so the square lies to the left.
			const FVector2D Out(Along.Y, -Along.X);
			const double Length = FVector2D::Distance(A, B);
			double Low = 1.e9;
			double High = -1.e9;
			for (double On = 0.0; On <= Length; On += 2.0)
			{
				const double Height = Kit.Geography.HeightAt(A + Along * On);
				Low = FMath::Min(Low, Height);
				High = FMath::Max(High, Height);
			}
			Low -= Under * 100.0;
			High += Over * 100.0;
			const FVector2D Middle = FIronveilMapGeography::ToWorld2D((A + B) * 0.5 + Out * (Thick * 0.5 - Inside));
			const float Yaw = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Along.X, Along.Y)));
			Kit.Box(EMapSurface::Concrete, FVector(Middle, (Low + High) * 0.5), FVector((Length + 2.0 * Thick) * 100.0, Thick * 100.0, High - Low), FRotator(0.f, Yaw, 0.f).Quaternion(), EMapCollision::Railing,
				EMapCull::Never);
		}
	}

	/**
	 * Cover for the open approaches: the ground of the square round the hamlet measured on a 2 m grid from what stands on it as built
	 * (Kit.CoverOnGround, chest high while crouched). First the old hedges, which take most of it; then, while more than
	 * MostBare per cent of the ground still lies over 10 m from any, one place at a time for the widest hole, moved to where
	 * such a thing would be: rock on the slopes, at the fields' margins and the wood's foot, a windfall near trees, bales
	 * left on the stubble. Left alone are the roads, the paths, the yards and
	 * the ground by a door or a spawn, and the bunker, a place with cover of its own. Its own random stream.
	 */
	void OpenCover(FIronveilMapKit& Kit, const FScans& Scans)
	{
		FRandomStream Picks(2045);
		constexpr double Grid = 2.0;
		constexpr double Reach = 10.0;
		constexpr double LeastHeight = 80.0;
		constexpr double MostBare = 12.0;
		constexpr int32 Most = 28;
		TArray<FOpenGround> Ground;
		const FBox2D Area = IronveilMapSlice::PaintedSquare();
		for (double Y = Area.Min.Y; Y <= Area.Max.Y; Y += Grid)
		{
			for (double X = Area.Min.X; X <= Area.Max.X; X += Grid)
			{
				const FVector2D P(X, Y);
				FGeo::FOverlay Laid;
				if (WoodDepth(P) <= 3.0 && !Kit.Geography.OverlayAt(P, Laid))
				{
					Ground.Add({ P, 0.0 });
				}
			}
		}
		if (Ground.IsEmpty())
		{
			return;
		}
		// From what stands there, not from what was meant to.
		auto Measure = [&]()
		{
			TArray<FBox2D> Standing = Kit.CoverOnGround(LeastHeight);
			// Earth, so not among them.
			Standing.Append(IronveilMapPlots::Heaps());
			for (FOpenGround& Spot : Ground)
			{
				double Nearest = 1.e6;
				for (const FBox2D& Box : Standing)
				{
					Nearest = FMath::Min(Nearest, Box.ComputeSquaredDistanceToPoint(Spot.At));
				}
				Spot.Reach = FMath::Sqrt(Nearest);
			}
		};
		auto Widest = [&Ground]()
		{
			int32 Best = 0;
			for (int32 Index = 1; Index < Ground.Num(); ++Index)
			{
				Best = Ground[Index].Reach > Ground[Best].Reach ? Index : Best;
			}
			return Best;
		};
		auto Share = [&Ground]() { return 100.0 * Algo::CountIf(Ground, [](const FOpenGround& Spot) { return Spot.Reach > Reach; }) / Ground.Num(); };
		auto Report = [&](const TCHAR* When)
		{
			const FOpenGround& Hole = Ground[Widest()];
			UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: open ground %s: %.1f%% more than %.0f m from any cover, the widest %.0f m across at (%.0f, %.0f)."), When, Share(), Reach, 2.0 * Hole.Reach,
				Hole.At.X, Hole.At.Y);
		};
		Measure();
		Report(TEXT("before its own cover"));
		int32 Bushes = 0;
		int32 Solids = 0;
		for (const TArray<FVector2D>& Line : CrossingHedges)
		{
			OldHedge(Kit, Scans, Picks, Line, true, Bushes, Solids);
		}
		for (const TArray<FVector2D>& Line : OldHedges)
		{
			OldHedge(Kit, Scans, Picks, Line, false, Bushes, Solids);
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d plants and %d solid pieces in the old hedges."), Bushes, Solids);
		int32 Laid = 0;
		// The first of the outcrops in the middle of the High Field's far half: 28 m from its ditch to the north hedge and 55 from
		// the lane to the paddock's bank, with nothing to go down behind since its reeds went (2026-12-25).
		for (const FVector2D& Spot : { FVector2D(679.5, 801.0), FVector2D(682.5, 801.5), FVector2D(680.0, 804.5), FVector2D(686.0, 800.5) })
		{
			if (Laid == 0 && HasRoomForCover(Kit, Spot, 2.8))
			{
				Outcrop(Kit, Scans, Picks, Spot, Contour(Kit, Spot, FVector2D(1.0, 0.0)), BroadBoulders, FieldStones, 130.0, 3);
				Kit.Reserve(Spot, FVector2D(2.4, 2.4), 0.f, 0.4);
				++Laid;
			}
		}
		Measure();
		Report(TEXT("with the old hedges"));

		// The wet ditch counts as one: no stone is left lying in it.
		auto Field = [](const FVector2D& P) { return FMath::Max(FMath::Max3(CutField(P), Ploughed(P), IronveilMapPlots::At(P).Wet), FMath::Max(IronveilMapPlots::At(P).Hay, IronveilMapPlots::At(P).Dug)); };
		auto Straw = [](const FVector2D& P) { return FMath::Max(CutField(P), IronveilMapPlots::At(P).Hay); };
		// How likely a stone or a trunk is to have been left at P: on a slope, on a field's margin, before the wood.
		auto Natural = [&](const FVector2D& P)
		{
			const double Slope = FVector2D(Kit.Geography.HeightAt(P + FVector2D(3.0, 0.0)) - Kit.Geography.HeightAt(P - FVector2D(3.0, 0.0)),
				Kit.Geography.HeightAt(P + FVector2D(0.0, 3.0)) - Kit.Geography.HeightAt(P - FVector2D(0.0, 3.0))).Size() / 600.0;
			double Beside = 0.0;
			for (const FVector2D& Step : { FVector2D(4.0, 0.0), FVector2D(-4.0, 0.0), FVector2D(0.0, 4.0), FVector2D(0.0, -4.0) })
			{
				Beside = FMath::Max(Beside, Field(P + Step));
			}
			const double Wood = WoodDepth(P);
			// Thrown on the banks between the plots most of all, where nobody ploughs or mows.
			return FMath::Min(3.0 * Slope, 0.6) + (Field(P) < 0.1 ? 0.5 * Beside : -0.4) + (Wood > -14.0 && Wood < -1.0 ? 0.5 : 0.0) + 1.2 * IronveilMapPlots::At(P).Edge;
		};
		TArray<FVector2D> Left;
		for (int32 Turn = 0; Turn < 4 * Most && Laid < Most && Share() > MostBare; ++Turn)
		{
			const FOpenGround Hole = Ground[Widest()];
			if (Hole.Reach <= Reach)
			{
				break;
			}
			// Bales on the stubble and the hay, not rock in the middle of a field.
			const bool bStraw = Straw(Hole.At) > 0.5;
			FVector2D At = Hole.At;
			double Best = -1.e6;
			for (double Out = 0.0; Out <= FMath::Min(10.0, Hole.Reach - 3.0); Out += 2.0)
			{
				for (int32 Step = 0; Step < (Out > 0.0 ? 12 : 1); ++Step)
				{
					const double Angle = Step * UE_DOUBLE_PI / 6.0 + Out;
					const FVector2D P = Hole.At + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Out;
					// Bales stay on their stubble, anywhere on it.
					const double Fit = (bStraw ? Straw(P) : Natural(P)) - Out / 20.0;
					// No stone or trunk in a worked plot, nor a bale off its straw: a hole there stays one, but for what its edges give.
					if (Fit > Best && (bStraw ? Straw(P) > 0.3 : Field(P) < 0.1 && Margin(P) > 0.4) && HasRoomForCover(Kit, P, bStraw ? 2.2 : 2.8))
					{
						Best = Fit;
						At = P;
					}
				}
			}
			if (Best < -1.e5)
			{
				// Nowhere to put anything: the ground round it counts as settled, and is named in the log.
				Left.Add(Hole.At);
				for (FOpenGround& Spot : Ground)
				{
					Spot.Reach = FVector2D::Distance(Spot.At, Hole.At) < 6.0 ? FMath::Min(Spot.Reach, Reach) : Spot.Reach;
				}
				continue;
			}
			const float Yaw = Picks.FRandRange(0.f, 360.f);
			const FVector2D Beside(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw)));
			if (bStraw)
			{
				// One, two or three, as the baler dropped them.
				const int32 Bales = 1 + (Laid * 7 + 3) % 3;
				for (int32 Bale = 0; Bale < Bales; ++Bale)
				{
					const FVector2D Spot = At + Beside * (Bale * 1.9 - 0.95 * (Bales - 1)) + FVector2D(-Beside.Y, Beside.X) * Picks.FRandRange(-0.5, 0.5);
					Kit.Mesh(EMapMesh::RoundBale, FTransform(FRotator(0.f, Yaw + Picks.FRandRange(-35.f, 35.f), 0.f), OnGround(Kit, Spot)), EMapCollision::Block, EMapCull::Prop);
				}
			}
			else if (Kit.DistanceToTree(At, 16.0) < 15.0 && Laid % 2 == 1)
			{
				// A windfall long since down: a thin trunk leaning over a big one, chest high where they cross, its stump by them.
				const float Big = Picks.FRandRange(1.5f, 1.7f);
				LayScan(Kit, Scans, EMapScan::TrunkB, At, Yaw, Big, -6.f);
				float Over = Yaw + Picks.FRandRange(50.f, 80.f);
				const FVector2D Head(FMath::Sin(FMath::DegreesToRadians(Over)), FMath::Cos(FMath::DegreesToRadians(Over)));
				// Its foot on the side where there is room for it.
				Over += HasRoomForCover(Kit, At - Head * 2.6, 0.7) ? 0.f : 180.f;
				LeanTrunk(Kit, Scans, At, Over, Picks.FRandRange(1.2f, 1.4f), 60.0 * Big - 6.0);
				LayScan(Kit, Scans, EMapScan::StumpA, At + Beside * 2.6, Yaw, Picks.FRandRange(1.0f, 1.35f), -3.f);
			}
			else
			{
				const FBigStone Big = BigStone(Picks);
				const int32 Count = Picks.RandRange(2, 5);
				Outcrop(Kit, Scans, Picks, At, Contour(Kit, At, Beside), Big.Kinds, FieldStones, Big.Show, Count);
				// The scythe goes round it: rough grass and a bush or two at its foot.
				const EMapScan Rough[] = { EMapScan::ShrubOliveSmall, EMapScan::SeedHeads, EMapScan::SeedHeads, EMapScan::ShrubOliveSmall, EMapScan::ShrubRustSmall, EMapScan::WillowB, EMapScan::SeedHeads };
				for (int32 Plant = 0; Plant < 9; ++Plant)
				{
					const double Angle = Picks.FRandRange(0.0, 2.0 * UE_DOUBLE_PI);
					const FVector2D Spot = At + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Picks.FRandRange(1.5, 3.1);
					const float Size = Picks.FRandRange(0.8f, 1.15f);
					const EMapScan Kind = Rough[Plant % UE_ARRAY_COUNT(Rough)];
					if (IsRoughGround(Kit, Spot))
					{
						LayScan(Kit, Scans, Kind, Spot, Picks.FRandRange(0.f, 360.f), Size, -1.f, EMapCollision::None, EMapCull::Small, FRotator::ZeroRotator, false);
					}
				}
			}
			Kit.Reserve(At, FVector2D(2.4, 2.4), 0.f, 0.4);
			++Laid;
			for (FOpenGround& Spot : Ground)
			{
				Spot.Reach = FMath::Min(Spot.Reach, FMath::Max(0.0, FVector2D::Distance(Spot.At, At) - 1.0));
			}
		}
		FString Named;
		for (const FVector2D& Spot : Left)
		{
			Named += FString::Printf(TEXT(" (%.0f, %.0f)"), Spot.X, Spot.Y);
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d outcrops, windfalls and bales set in the open; no room at%s."), Laid, Left.Num() > 0 ? *Named : TEXT(" none"));
		Measure();
		Report(TEXT("as it stands"));
	}

	/** The legs of the checked walks that run outside the buildings (map metres), those over the open land aside (OpenWalkGap). */
	TArray<TPair<FVector2D, FVector2D>> WalksOutdoors(const FIronveilMapKit& Kit)
	{
		TArray<TPair<FVector2D, FVector2D>> Legs;
		for (const FIronveilWalkRoute& Walk : Kit.GetRoutes())
		{
			for (int32 Index = 1; Index < Walk.Points.Num(); ++Index)
			{
				const FVector2D From = FIronveilMapGeography::MapFromWorld2D(FVector2D(Walk.Points[Index - 1]));
				const FVector2D To = FIronveilMapGeography::MapFromWorld2D(FVector2D(Walk.Points[Index]));
				if (Kit.ClearOfStructures(From, 0.0) || Kit.ClearOfStructures(To, 0.0))
				{
					Legs.Emplace(From, To);
				}
			}
		}
		return Legs;
	}

	/**
	 * What lies about by itself on the land of the strip, south of the painted square: rock where the hill's foot and the pasture's
	 * bank come up through the turf, an old hedge going on down the eastern slope from the one above it, bales on its corner of
	 * stubble. The rest of the cover there was built (IronveilMapStripLand). Kinds that lie in the hamlet already; its own
	 * random stream.
	 */
	void StripCover(FIronveilMapKit& Kit, const FScans& Scans)
	{
		FRandomStream Picks(2063);
		struct FRock
		{
			FVector2D At;
			/** How far its biggest stone stands out of the ground (cm), and how many lie there. */
			double Show;
			int32 Stones;
		};
		// Of few kinds: none lies in this part of the map yet, and each is a draw of its own.
		const EMapScan Backs[] = { EMapScan::BoulderB };
		const EMapScan Beside[] = { EMapScan::BoulderA, EMapScan::StoneD };
		const FRock Rocks[] = { { { 636.5, 592.0 }, 165.0, 4 }, { { 649.5, 582.0 }, 112.0, 2 }, { { 771.0, 588.0 }, 128.0, 5 } };
		int32 Laid = 0;
		for (const FRock& Rock : Rocks)
		{
			if (HasRoomForCover(Kit, Rock.At, 2.4))
			{
				Outcrop(Kit, Scans, Picks, Rock.At, Contour(Kit, Rock.At, FVector2D(1.0, 0.0)), Backs, Beside, Rock.Show, Rock.Stones);
				Kit.Reserve(Rock.At, FVector2D(2.4, 2.4), 0.f, 0.4);
				++Laid;
			}
		}
		int32 Bushes = 0;
		int32 Solids = 0;
		const FVector2D Hedge[] = { { 879.0, 598.0 }, { 873.0, 574.0 }, { 878.0, 545.0 }, { 872.0, 516.0 } };
		OldHedge(Kit, Scans, Picks, Hedge, false, Bushes, Solids);
		// Two where the baler dropped them, one that rolled off to the bank.
		const TPair<FVector2D, float> Bales[] = { { FVector2D(668.0, 524.0), 62.f }, { FVector2D(669.9, 523.1), 81.f }, { FVector2D(628.0, 524.0), 8.f } };
		for (const TPair<FVector2D, float>& Bale : Bales)
		{
			if (HasRoomForCover(Kit, Bale.Key, 0.8))
			{
				Kit.Mesh(EMapMesh::RoundBale, FTransform(FRotator(0.f, Bale.Value, 0.f), OnGround(Kit, Bale.Key)), EMapCollision::Block, EMapCull::Prop);
				++Laid;
			}
		}
		for (const TPair<FVector2D, float>& Bale : Bales)
		{
			Kit.Reserve(Bale.Key, FVector2D(1.0, 1.0), 0.f, 0.4);
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d of %d rocks and bales on the strip's land, %d plants and %d solid pieces in its hedge."), Laid,
			static_cast<int32>(UE_ARRAY_COUNT(Rocks) + UE_ARRAY_COUNT(Bales)), Bushes, Solids);
	}

	/**
	 * What still lies about in the yards once everything else has its place (drop's world, round 3, 2026-12-27: from 90 m the
	 * hamlet was clean roofs on a clean lawn): wood, pallets, road stone, drums and crates, each by the building it belongs to,
	 * mostly against a wall without a door or a window.
	 * Only kinds that stand in the hamlet already, in the same cell of the map, so they are drawn with those: no draw more.
	 * Laid last, and only where the whole of a store lies on free ground: clear of doors, windows, paths, plants, what stands
	 * there already and the ways that are walked. Where its place is taken it moves to the nearest free one beside it: tried at
	 * its middle alone, and nowhere else, twelve of the fourteen found no room (2026-12-28).
	 */
	void YardStores(FIronveilMapKit& Kit, const FScans& Scans)
	{
		enum class EStore : uint8 { Cordwood, Pallets, RoadStone, Bale, Drums, Crates, Tyres };
		struct FStore
		{
			EStore Kind;
			FVector2D At;
			float Yaw;
		};
		const FStore Stores[] = {
			// The workshop's timber and old tyres, and what the shop has had delivered.
			{ EStore::Cordwood, { 757.2, 740.55 }, 90.f }, { EStore::Tyres, { 761.0, 749.3 }, 90.f }, { EStore::Pallets, { 764.2, 752.4 }, 14.f },
			// Along the arched hut, and between it and the barn: the stone for the yard, crates under the maple.
			{ EStore::Crates, { 767.8, 750.1 }, 0.f }, { EStore::Drums, { 778.2, 750.1 }, 0.f }, { EStore::RoadStone, { 785.0, 756.6 }, 24.f }, { EStore::Crates, { 785.4, 742.0 }, 20.f },
			// Behind the barn, between its two windows, and by the hay shelter's open end.
			{ EStore::Pallets, { 795.8, 756.45 }, 93.f }, { EStore::Bale, { 789.9, 763.2 }, 35.f }, { EStore::Bale, { 790.0, 768.8 }, 80.f },
			// Against the blind walls of the farmhouse, the garage and the cottage.
			{ EStore::Cordwood, { 717.1, 741.1 }, 3.f }, { EStore::Drums, { 731.0, 741.3 }, 0.f }, { EStore::Drums, { 769.1, 700.2 }, 90.f }, { EStore::Pallets, { 785.05, 700.6 }, 4.f }
		};
		// Half of what each kind covers (metres), along its yaw and across it, in the order of EStore.
		const FVector2D Halves[] = { { 1.15, 0.6 }, { 0.75, 0.65 }, { 2.8, 2.35 }, { 0.8, 0.65 }, { 0.7, 0.7 }, { 0.72, 0.72 }, { 0.5, 0.8 } };
		/** Metres to a wall and to what already stands there: close enough to have been put against it. */
		constexpr double Gap = 0.2;
		/** Lower than this (cm) nothing is in the way: a slab, a kerb, a step. */
		constexpr double LeastHeight = 30.0;
		const TArray<FBox2D> Standing = Kit.CoverOnGround(LeastHeight);
		const TArray<TPair<FVector2D, FVector2D>> Ways = WalksOutdoors(Kit);
		auto IsClear = [&](const FVector2D& P)
		{
			return Kit.IsFree(P, Gap, true) && Kit.Geography.RoadDistance(P) > 1.0 && !Kit.NearKeepClear(P, 0.5) && Kit.DistanceToTree(P, 1.0) > 0.6 && OpenWalkGap(P) > 1.0
				&& FMath::Max(PathWear(P), DriveWear(P)) < 0.25
				&& !Standing.ContainsByPredicate([&](const FBox2D& Box) { return Box.ExpandBy(Gap).IsInside(P); })
				&& !Ways.ContainsByPredicate([&](const TPair<FVector2D, FVector2D>& Leg) { return SegmentGap(P, Leg.Key, Leg.Value) < 0.9; })
				&& !Algo::AnyOf(Spawns, [&](const FVector2D& Spawn) { return FVector2D::Distance(P, Spawn) < 3.0; });
		};
		// The whole of a footprint, a point every 30 cm or less: nothing that stands is so thin that it slips between them.
		auto Fits = [&](const FVector2D& At, const FVector2D& Along, const FVector2D& Side, const FVector2D& Half)
		{
			const int32 Rows = FMath::CeilToInt32(Half.X / 0.15);
			const int32 Columns = FMath::CeilToInt32(Half.Y / 0.15);
			for (int32 Point = 0; Point < (Rows + 1) * (Columns + 1); ++Point)
			{
				const double Row = 2.0 * (Point / (Columns + 1)) / Rows - 1.0;
				const double Column = 2.0 * (Point % (Columns + 1)) / Columns - 1.0;
				if (!IsClear(At + Along * Half.X * Row + Side * Half.Y * Column))
				{
					return false;
				}
			}
			return true;
		};
		// The wanted place or the nearest that is free, in rings a quarter of a metre apart: never so far that it leaves its building.
		auto FindRoom = [&](FVector2D& At, const FVector2D& Along, const FVector2D& Side, const FVector2D& Half)
		{
			constexpr int32 Rings = 6;
			constexpr int32 Turns = 16;
			for (int32 Try = 0; Try <= Rings * Turns; ++Try)
			{
				const double Out = Try == 0 ? 0.0 : 0.25 * ((Try - 1) / Turns + 1);
				const double Angle = Try * UE_DOUBLE_TWO_PI / Turns;
				const FVector2D Spot = At + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Out;
				if (Fits(Spot, Along, Side, Half))
				{
					At = Spot;
					return true;
				}
			}
			return false;
		};
		FRandomStream Picks(2063);
		int32 Laid = 0;
		for (const FStore& Store : Stores)
		{
			const double Radians = FMath::DegreesToRadians(Store.Yaw);
			const FVector2D Along(FMath::Sin(Radians), FMath::Cos(Radians));
			const FVector2D Side(Along.Y, -Along.X);
			const FVector2D& Half = Halves[static_cast<int32>(Store.Kind)];
			FVector2D At = Store.At;
			if (!FindRoom(At, Along, Side, Half))
			{
				UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: no room for the yard's store at (%.1f, %.1f)."), Store.At.X, Store.At.Y);
				continue;
			}
			if (At != Store.At)
			{
				UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: the yard's store at (%.1f, %.1f) moved to (%.1f, %.1f)."), Store.At.X, Store.At.Y, At.X, At.Y);
			}
			// One piece of a store, X along it and Y across it from its middle.
			auto Piece = [&](EMapScan Kind, double X, double Y, float Yaw, float Lift = -1.f)
			{
				LayScan(Kit, Scans, Kind, At + Along * X + Side * Y, Yaw, 1.f, Lift);
			};
			auto AnyWay = [&Picks]() { return Picks.FRandRange(0.f, 360.f); };
			switch (Store.Kind)
			{
			case EStore::Cordwood:
				Cordwood(Kit, Scans, At, Store.Yaw);
				break;
			case EStore::Pallets:
				Kit.Mesh(EMapMesh::PalletStack, FTransform(FRotator(0.f, Store.Yaw, 0.f), OnGround(Kit, At)), EMapCollision::Block, EMapCull::Prop);
				break;
			case EStore::RoadStone:
				Piece(EMapScan::GravelHeap, 0.0, 0.0, Store.Yaw, -5.f);
				break;
			case EStore::Bale:
				Kit.Mesh(EMapMesh::RoundBale, FTransform(FRotator(0.f, Store.Yaw, 0.f), OnGround(Kit, At)), EMapCollision::Block, EMapCull::Prop);
				break;
			case EStore::Drums:
				Piece(EMapScan::DrumRed, -0.33, 0.2, AnyWay());
				Piece(EMapScan::DrumPlastic, 0.33, 0.36, AnyWay());
				Piece(EMapScan::DrumPlastic, 0.05, -0.36, AnyWay());
				break;
			case EStore::Crates:
				Piece(EMapScan::Crate, 0.0, 0.36, Store.Yaw + Picks.FRandRange(-6.f, 6.f));
				Piece(EMapScan::ArmyCrate, 0.02, -0.36, Store.Yaw + Picks.FRandRange(-4.f, 4.f));
				break;
			case EStore::Tyres:
				for (int32 Tyre = 0; Tyre < 3; ++Tyre)
				{
					Piece(EMapScan::Tyre, Picks.FRandRange(-0.04, 0.04), Picks.FRandRange(-0.4, -0.32), AnyWay(), Tyre * 18.6f - 1.f);
				}
				Piece(EMapScan::Tyre, 0.1, 0.42, AnyWay());
				break;
			}
			Kit.Reserve(At, Half, Store.Yaw, 0.3);
			++Laid;
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d of %d stores laid about the yards."), Laid, static_cast<int32>(UE_ARRAY_COUNT(Stores)));
	}

	/** The open land's ways for the walk check: every lane and path between the plots from end to end, and over its ditches, its banks and the muck heap. */
	void LandRoutes(FIronveilMapKit& Kit)
	{
		auto Walk = [&Kit](const FString& Name, TConstArrayView<FVector2D> Along)
		{
			TArray<FVector> Points;
			for (const FVector2D& Point : Along)
			{
				// The square ends in a drop: the ways run on past it only to the eye.
				if (IronveilMapSlice::PlayableArea().ExpandBy(-3.0).IsInside(Point))
				{
					Points.Add(OnGround(Kit, Point));
				}
			}
			Kit.Route(Name, MoveTemp(Points));
		};
		int32 Number = 0;
		for (const TArray<FVector2D>& Way : IronveilMapPlots::Ways())
		{
			Walk(FString::Printf(TEXT("Open land: way %d from (%.0f, %.0f) to (%.0f, %.0f)"), ++Number, Way[0].X, Way[0].Y, Way.Last().X, Way.Last().Y), Way);
		}
		for (const IronveilMapPlotFences::FWalk& Open : OpenWalks())
		{
			Walk(Open.Name, Open.Points);
		}
	}

	/**
	 * What the match's start is filmed over south of the players' land (IronveilDepartureView): a few low tufts and stones where the
	 * lens stands beside the strip and where it leaves the strip's end, and under the climb round bales on the stubble, bushes and a
	 * boulder along its far boundary (opening's review, 2026-12-28: flat, blurred and empty). Nobody gets there, so nothing of it is
	 * solid; and all of it lies further from the players' land than it is drawn.
	 */
	void UnderTheFlight(FIronveilMapKit& Kit, const FScans& Scans)
	{
		const IronveilMapBunker::FSite& Site = IronveilMapSlice::Bunker();
		FRandomStream Random(2095);

		/** A drift of tufts in the bunker's space (m), thicker away from the paving. */
		struct FDrift
		{
			FVector2D Middle;
			FVector2D Half;
			int32 Tufts;
		};
		// The long lens at (270, -18.5) sees the turf between the paving and y -20 only, from 50 m off at first and nearer as it widens.
		const FDrift Drifts[] = { { { 171.0, -15.6 }, { 4.0, 1.5 }, 4 }, { { 182.0, -18.3 }, { 4.0, 1.2 }, 4 }, { { 190.0, -14.3 }, { 3.0, 0.8 }, 3 }, { { 199.0, -17.3 }, { 3.5, 1.6 }, 5 },
			{ { 208.0, -19.2 }, { 3.0, 1.0 }, 3 }, { { 214.0, -14.7 }, { 2.5, 1.0 }, 4 }, { { 222.0, -17.6 }, { 2.6, 1.4 }, 5 }, { { 229.0, -14.1 }, { 1.8, 0.7 }, 3 },
			{ { 236.0, -17.2 }, { 2.0, 1.2 }, 4 }, { { 243.0, -14.5 }, { 1.6, 0.8 }, 3 }, { { 250.0, -16.4 }, { 1.6, 1.0 }, 4 }, { { 257.0, -14.2 }, { 1.6, 0.4 }, 2 },
			{ { 363.0, -14.3 }, { 3.5, 0.8 }, 5 }, { { 371.2, -6.0 }, { 0.6, 4.0 }, 3 }, { { 371.4, 5.0 }, { 0.6, 3.0 }, 2 } };
		const TArray<UStaticMesh*>& Cover = Kit.Art.GroundCover;
		const int32 TallIndex = static_cast<int32>(IronveilMapFoliage::ECover::TallGrass);
		int32 Tufts = 0;
		for (const FDrift& Drift : Drifts)
		{
			for (int32 Index = 0; Cover.IsValidIndex(TallIndex) && Index < Drift.Tufts; ++Index)
			{
				const double Angle = Random.FRandRange(0.0, 2.0 * UE_DOUBLE_PI);
				const double Out = FMath::Sqrt((Index + Random.FRandRange(0.2, 0.8)) / Drift.Tufts);
				const FVector2D At = Site.ToMap(Drift.Middle + Drift.Half * FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Out);
				// 34 to 57 cm high, the lower ones outside.
				const float Scale = FMath::Lerp(Random.FRandRange(0.58f, 0.7f), Random.FRandRange(0.42f, 0.55f), static_cast<float>(Out));
				const FRotator Turn(Random.FRandRange(-6.f, 6.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-6.f, 6.f));
				Kit.Clump(Cover[TallIndex], FTransform(Turn, OnGround(Kit, At, -4.f), FVector(Scale)), EMapCull::Small);
				++Tufts;
			}
		}

		struct FThing
		{
			EMapScan Kind;
			FVector2D At;
			float Yaw;
			float Scale;
		};
		// The country is drawn there in flat triangles 12.5 m wide, up to 6 cm under its own height at these places.
		constexpr float Sunk = -6.f;
		auto Lay = [&](const FThing& Thing, const FVector2D& At, EMapCull Cull)
		{
			return LayScan(Kit, Scans, Thing.Kind, At, Thing.Yaw, Thing.Scale, Sunk, EMapCollision::None, Cull) ? 1 : 0;
		};
		int32 Things = 0;
		// In the bunker's space, beside the lens at the strip.
		const FThing Stones[] = { { EMapScan::StoneD, { 204.6, -15.3 }, 34.f, 0.6f }, { EMapScan::StoneA, { 206.0, -16.2 }, 121.f, 0.4f }, { EMapScan::StoneB, { 226.4, -16.0 }, 76.f, 0.55f },
			{ EMapScan::StoneC, { 240.0, -15.8 }, 205.f, 0.4f } };
		for (const FThing& Stone : Stones)
		{
			Things += Lay(Stone, Site.ToMap(Stone.At), EMapCull::Small);
		}
		// On the map: the bales as the baler dropped them down the swaths, clear of the lens's own way off the strip's end.
		const FThing Fields[] = { { EMapScan::Bale, { 668.0, 182.0 }, 21.f, 1.f }, { EMapScan::Bale, { 688.0, 170.0 }, 63.f, 1.f }, { EMapScan::Bale, { 652.5, 165.0 }, 348.f, 1.f },
			{ EMapScan::Bale, { 675.5, 152.0 }, 95.f, 1.f }, { EMapScan::Bale, { 698.5, 146.0 }, 12.f, 1.f }, { EMapScan::Bale, { 645.0, 140.5 }, 40.f, 1.f }, { EMapScan::Bale, { 664.5, 129.0 }, 156.f, 1.f },
			{ EMapScan::Bale, { 687.0, 124.5 }, 28.f, 1.f }, { EMapScan::Bale, { 689.0, 123.7 }, 44.f, 1.f }, { EMapScan::Bale, { 640.5, 117.0 }, 82.f, 1.f }, { EMapScan::Bale, { 709.0, 112.5 }, 5.f, 1.f },
			{ EMapScan::ShrubOliveTall, { 666.5, 98.4 }, 40.f, 1.35f }, { EMapScan::ShrubRustTall, { 669.6, 97.6 }, 170.f, 1.2f }, { EMapScan::ShrubOlive, { 673.0, 98.3 }, 95.f, 1.4f },
			{ EMapScan::ShrubOliveTall, { 688.5, 96.6 }, 280.f, 1.25f }, { EMapScan::ShrubOliveTall, { 691.8, 97.3 }, 15.f, 1.45f }, { EMapScan::ShrubRust, { 695.0, 96.2 }, 200.f, 1.35f },
			{ EMapScan::ShrubRustTall, { 709.5, 96.3 }, 130.f, 1.3f }, { EMapScan::ShrubOliveTall, { 726.0, 95.8 }, 66.f, 1.4f }, { EMapScan::ShrubOlive, { 729.4, 96.4 }, 310.f, 1.3f },
			{ EMapScan::ShrubOliveTall, { 721.6, 88.5 }, 222.f, 1.3f }, { EMapScan::ShrubRust, { 719.8, 84.6 }, 77.f, 1.4f }, { EMapScan::ShrubOliveTall, { 717.4, 71.5 }, 145.f, 1.45f },
			{ EMapScan::ShrubRustTall, { 716.8, 55.0 }, 18.f, 1.25f }, { EMapScan::ShrubOliveTall, { 717.0, 28.6 }, 98.f, 1.4f }, { EMapScan::ShrubOliveTall, { 691.0, 14.6 }, 250.f, 1.4f },
			{ EMapScan::ShrubRust, { 698.2, 12.4 }, 33.f, 1.4f }, { EMapScan::ShrubRustTall, { 711.0, 10.2 }, 190.f, 1.45f }, { EMapScan::ShrubOliveTall, { 714.6, 12.6 }, 310.f, 1.35f },
			{ EMapScan::ShrubOlive, { 721.8, 6.8 }, 120.f, 1.45f }, { EMapScan::BoulderB, { 716.2, 94.0 }, 58.f, 0.8f }, { EMapScan::StoneD, { 718.6, 92.8 }, 8.f, 0.75f } };
		for (const FThing& Thing : Fields)
		{
			Things += Lay(Thing, Thing.At, EMapCull::Prop);
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d tufts, and %d stones, bales and bushes under the flight's start."), Tufts, Things);
	}

	/**
	 * Scrub in the open grass (the reference's meadows are rough with waist-high bushes; ours ran bare from the hamlet to the
	 * wood): thickets four to nine plants strong, the tallest in the middle and weeds round it, longer than they are deep,
	 * gathered where the scythe gives up: in drifts some 30 m wide and before the wood, the meadow between them clean
	 * (2026-12-23: a thicket every 16 m read as sown). Soft cover to cross the meadows by, never on a field, in a yard, on a
	 * trodden way or by a spawn, and never out in the middle of a plot: on the plots' margins, and before the wood. Its own
	 * random stream.
	 */
	void MeadowScrub(FIronveilMapKit& Kit, const FScans& Scans)
	{
		FRandomStream Picks(2044);
		constexpr double Reach = 200.0;
		constexpr double Step = 11.0;
		const EMapScan Middles[] = { EMapScan::ShrubOliveTall, EMapScan::ShrubOlive, EMapScan::ShrubRust, EMapScan::ShrubOlive, EMapScan::WillowA, EMapScan::ShrubOliveTall, EMapScan::ShrubRustTall };
		const EMapScan Rounds[] = { EMapScan::ShrubOliveSmall, EMapScan::SeedHeads, EMapScan::ShrubRustSmall, EMapScan::SeedHeads, EMapScan::ShrubOliveSmall, EMapScan::WillowB, EMapScan::ShrubOlive, EMapScan::SeedHeads };
		// On the plots' margins and before the wood; none out in a plot.
		auto Open = [&Kit](const FVector2D& At) { return Margin(At) > 0.35 && IsRoughGround(Kit, At); };
		int32 Thickets = 0;
		int32 Plants = 0;
		for (double Y = IronveilMapSlice::Center.Y - Reach; Y <= IronveilMapSlice::Center.Y + Reach; Y += Step)
		{
			for (double X = IronveilMapSlice::Center.X - Reach; X <= IronveilMapSlice::Center.X + Reach; X += Step)
			{
				const FVector2D Middle = FVector2D(X, Y) + FVector2D(Picks.FRandRange(-5.5, 5.5), Picks.FRandRange(-5.5, 5.5));
				const float Roll = Picks.FRand();
				const int32 Count = Picks.RandRange(4, 9);
				const double Turn = Picks.FRandRange(0.f, 2.f * PI);
				const double Length = Picks.FRandRange(1.8, 3.6);
				const double Drift = FMath::SmoothStep(0.6, 0.7, Noise(Turned(Middle, 41.0) / 34.0, 71));
				const double Share = FMath::Max(0.9 * Drift, 0.16 * FMath::SmoothStep(-16.0, -8.0, WoodDepth(Middle)));
				if (Roll > Share || FVector2D::Distance(Middle, IronveilMapSlice::Center) > Reach || !Open(Middle))
				{
					continue;
				}
				++Thickets;
				const FVector2D Along(FMath::Cos(Turn), FMath::Sin(Turn));
				const FVector2D Side(-Along.Y, Along.X);
				for (int32 Index = 0; Index < Count; ++Index)
				{
					const bool bMiddle = Index < 1 + Count / 5;
					const double Angle = Picks.FRandRange(0.f, 2.f * PI);
					const double Out = Index == 0 ? 0.0 : (bMiddle ? 0.45 : FMath::Sqrt(Picks.FRandRange(0.25f, 1.f)));
					const FVector2D At = Middle + Along * FMath::Cos(Angle) * Out * Length + Side * FMath::Sin(Angle) * Out * 1.3;
					const EMapScan Kind = bMiddle ? Middles[Picks.RandRange(0, UE_ARRAY_COUNT(Middles) - 1)] : Rounds[Picks.RandRange(0, UE_ARRAY_COUNT(Rounds) - 1)];
					const float Scale = Picks.FRandRange(0.85f, 1.2f);
					const float Yaw = Picks.FRandRange(0.f, 360.f);
					const FRotator Lean(Picks.FRandRange(-5.f, 5.f), 0.f, Picks.FRandRange(-5.f, 5.f));
					if (Open(At))
					{
						const bool bShrub = Kind >= EMapScan::ShrubOliveSmall && Kind <= EMapScan::FirTall;
						LayScan(Kit, Scans, Kind, At, Yaw, Scale, -1.f, EMapCollision::None, bShrub ? (bMiddle ? EMapCull::Building : EMapCull::Prop) : EMapCull::Small, Lean, bShrub);
						++Plants;
					}
				}
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d thickets in the meadows, %d plants."), Thickets, Plants);
	}

	/** Whether Kind is one of the grown firs. */
	bool IsFir(EMapMesh Kind)
	{
		switch (Kind)
		{
		case EMapMesh::Fir:
		case EMapMesh::Fir2:
		case EMapMesh::Fir3:
		case EMapMesh::FirForest2:
		case EMapMesh::FirThin:
		case EMapMesh::FirThin2:
		case EMapMesh::FirHalfDead2:
			return true;
		default:
			return false;
		}
	}

	/**
	 * How far a tree is set into the ground (cm, below 0), so its roots sit in it on a slope. Firs a hand deeper: the black
	 * tips of their roots showed on the grass (gate 3, 2026-12-24).
	 */
	float TreeFoot(EMapMesh Kind, float Scale)
	{
		return -15.f - (IsFir(Kind) ? 12.f * Scale : 0.f);
	}

	/**
	 * Plant a tree of Kind at a map point if it has room (clear of buildings, roads and spawn points), turned and sized at
	 * random.
	 */
	bool PlantTree(FIronveilMapKit& Kit, FRandomStream& Random, EMapMesh Kind, const FVector2D& At, float MinScale = 0.88f, float MaxScale = 1.12f,
		double MinGap = FIronveilMapKit::MinTreeGap)
	{
		if (!Kit.IsFree(At, 1.5) || Kit.Geography.RoadDistance(At) < 5.0 || !Kit.HasRoomForTree(At, 2.5, MinGap))
		{
			return false;
		}
		for (const FVector2D& Spawn : Spawns)
		{
			if (FVector2D::Distance(Spawn, At) < 4.0)
			{
				return false;
			}
		}
		const float Scale = Random.FRandRange(MinScale, MaxScale);
		// Each leaning a degree or three its own way, so no two trunks stand parallel.
		const FRotator Turn(Random.FRandRange(-3.f, 3.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-3.f, 3.f));
		return Kit.Mesh(Kind, FTransform(Turn, OnGround(Kit, At, TreeFoot(Kind, Scale)), FVector(Scale)), EMapCollision::Block, EMapCull::Tree);
	}

	/**
	 * What lies along the woods' edges, here and there: granite breaking through in twos to fours, a log left from the last
	 * thinning with a stump by it, a pair of stumps, and the one tree the wind brought down (one to a map), lying along the
	 * High Wood's foot where the farm track comes up to it. Cover in front of the woods, and no edge left a clean line of
	 * trunks.
	 */
	void EdgeClutter(FIronveilMapKit& Kit, const FScans& Scans, FRandomStream& Random)
	{
		// Straight out of the wood from a point by its edge.
		auto Outward = [](const FVector2D& P)
		{
			return -FVector2D(WoodDepth(P + FVector2D(2.0, 0.0)) - WoodDepth(P - FVector2D(2.0, 0.0)), WoodDepth(P + FVector2D(0.0, 2.0)) - WoodDepth(P - FVector2D(0.0, 2.0))).GetSafeNormal();
		};
		// Granite breaking through, chest high or more at its highest.
		auto Granite = [&](const FVector2D& Spot, const FVector2D& Along)
		{
			const FBigStone Big = BigStone(Random);
			const int32 Count = Random.RandRange(2, 5);
			Outcrop(Kit, Scans, Random, Spot, Contour(Kit, Spot, Along), Big.Kinds, FieldStones, Big.Show, Count);
		};
		int32 Groups = 0;
		TArray<FVector2D> Taken;
		FVector2D Foot(791.0, 822.0);
		for (int32 Step = 0; Step < 4; ++Step)
		{
			Foot += Outward(Foot) * WoodDepth(Foot);
		}
		const bool bFallen = Kit.IsFree(Foot, 3.0) && Kit.Geography.RoadDistance(Foot) > 6.0 && Kit.Allow(TEXT("Fallen tree"));
		if (bFallen)
		{
			// The bank its roots tore open at Foot, the big trunk lying on from it along the edge, a second one down over its
			// end: scans all three (the drawn tree's root plate showed as an orange lump).
			const FVector2D Out = Outward(Foot);
			const FVector2D Across(-Out.Y, Out.X);
			const float AlongEdge = ViewYaw(Across);
			const float Scale = Random.FRandRange(1.85f, 2.05f);
			const double Length = 3.6 * Scale;
			LayScan(Kit, Scans, EMapScan::RootBank, Foot - Across * 1.6, AlongEdge + 90.f, 0.62f, -14.f);
			LayScan(Kit, Scans, EMapScan::TrunkB, Foot + Across * Length * 0.5, AlongEdge + 4.f, Scale, -10.f);
			LayScan(Kit, Scans, EMapScan::TrunkA, Foot + Across * (Length * 0.86) + Out * 0.9, AlongEdge + 41.f, 1.6f, -6.f);
			Kit.Reserve(Foot + Across * Length * 0.5, FVector2D(Length * 0.5 + 1.8, 2.2), AlongEdge, 0.5);
			Taken.Add(Foot);
			++Groups;
		}
		constexpr int32 Most = 13;
		for (int32 Try = 0; Try < 6000 && Groups < Most; ++Try)
		{
			// Just in front of the trunks or just in among them.
			const FVector2D Spot = IronveilMapSlice::Center + FVector2D(Random.FRandRange(-146.0, 146.0), Random.FRandRange(-146.0, 146.0));
			const double Depth = WoodDepth(Spot);
			if (Depth < -4.0 || Depth > 3.0 || Taken.ContainsByPredicate([&Spot](const FVector2D& Other) { return FVector2D::Distance(Spot, Other) < 24.0; })
				|| Kit.Geography.RoadDistance(Spot) < 6.0 || PathWear(Spot) > 0.1 || IronveilMapPlots::At(Spot).Dug > 0.1 || !Kit.IsFree(Spot, 3.0))
			{
				continue;
			}
			++Groups;
			Taken.Add(Spot);
			const FVector2D Out = Outward(Spot);
			const FVector2D Across(-Out.Y, Out.X);
			const float AlongEdge = ViewYaw(Across);
			const float Pick = Random.FRand();
			if (Pick < 0.45f)
			{
				Granite(Spot, Across);
			}
			else if (Pick < 0.75f)
			{
				// A trunk lying roughly along the edge, a stump by it.
				LayScan(Kit, Scans, Random.FRand() < 0.6f ? EMapScan::TrunkB : EMapScan::TrunkA, Spot, AlongEdge + Random.FRandRange(-35.f, 35.f), Random.FRandRange(1.f, 1.3f), -5.f);
				LayScan(Kit, Scans, EMapScan::StumpA, Spot - Out * 2.5 + Across * Random.FRandRange(-2.0, 2.0), Random.FRandRange(0.f, 360.f), Random.FRandRange(0.9f, 1.3f), -3.f);
			}
			else
			{
				for (int32 Stump = 0; Stump < 2; ++Stump)
				{
					LayScan(Kit, Scans, Stump == 0 ? EMapScan::StumpB : EMapScan::StumpA, Spot + Across * (Stump * 3.0 - 1.5) + Out * Random.FRandRange(-1.0, 1.0), Random.FRandRange(0.f, 360.f),
						Random.FRandRange(0.85f, 1.3f), -3.f);
				}
			}
			Kit.Reserve(Spot, FVector2D(3.0, 3.0), 0.f, 0.5);
		}
		// Two outcrops in the corners of plots: past the farm track's hedge, and at the end of the tower field's wire.
		for (const FVector2D& Spot : { FVector2D(770.5, 807.4), FVector2D(825.0, 765.5) })
		{
			if (Kit.IsFree(Spot, 3.5) && Kit.Geography.RoadDistance(Spot) >= 6.0)
			{
				Granite(Spot, FVector2D(Uphill.Y, -Uphill.X));
				Kit.Reserve(Spot, FVector2D(3.5, 3.5), 0.f, 0.5);
				++Groups;
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d groups along the wood edge and in the fields%s."), Groups, bFallen ? TEXT(", the fallen tree among them") : TEXT(""));
	}

	/**
	 * Under the woods' canopy (gate 0, 2026-12-23: trunks on a bare floor against the reference's shoulder-high undergrowth):
	 * what grows and lies between the trunks, wherever the woods' own planting has put them; the young trees are the woods'.
	 * It stands in drifts, as each kind finds its light and its wet: a noise picks what leads over some 9 m of floor (ferns,
	 * nettles, shrubs, dead wood and stones) and about two in three there are of it; another closes the drifts to thickets
	 * and opens ways a few metres wide between them, to move and to shoot along. The outer 10 m, where the light comes in,
	 * and the first few metres of grass in front are mostly shrubs, so the wood's edge closes to a green and rust skirt; past the playable square there is under half as
	 * much, for nobody gets there and a second full layer would cost too much.
	 * Each shrub is as big as its patch is old, from knee high to well over a man, and keeps its own room: shrubs of one
	 * size set down on top of each other made one level row of mounds as far as one could see (gate 2, 2026-12-24).
	 * Nothing here is solid but the logs, stumps and stones, a stump by some. Its own random stream, so the trees and the
	 * wall growth keep their picks.
	 */
	void Undergrowth(FIronveilMapKit& Kit, const FScans& Scans)
	{
		FRandomStream Picks(2032);
		constexpr double Reach = 220.0;
		auto Share = [](const FVector2D& At) { return 1.0 - 0.6 * FMath::SmoothStep(160.0, 175.0, (At - IronveilMapSlice::Center).GetAbs().GetMax()); };
		int32 Logs = 0;
		constexpr double LogStep = 11.5;
		for (double Y = IronveilMapSlice::Center.Y - Reach; Y <= IronveilMapSlice::Center.Y + Reach; Y += LogStep)
		{
			for (double X = IronveilMapSlice::Center.X - Reach; X <= IronveilMapSlice::Center.X + Reach; X += LogStep)
			{
				const FVector2D At = FVector2D(X, Y) + FVector2D(Picks.FRandRange(-5.0, 5.0), Picks.FRandRange(-5.0, 5.0));
				const float Roll = Picks.FRand();
				const float Yaw = Picks.FRandRange(0.f, 360.f);
				const float Pick = Picks.FRand();
				const bool bStump = Picks.FRand() < 0.45f;
				const float Size = Picks.FRandRange(0.9f, 1.25f);
				const FVector2D Along(FMath::Sin(FMath::DegreesToRadians(Yaw)), FMath::Cos(FMath::DegreesToRadians(Yaw)));
				if (Roll > 0.5 * Share(At) || FVector2D::Distance(At, IronveilMapSlice::Center) > Reach || WoodDepth(At) < 2.0 || !Kit.IsFree(At, 2.5)
					|| Kit.Geography.RoadDistance(At) < 5.0 || Kit.DistanceToTree(At, 4.0) < 1.3 || Kit.DistanceToTree(At + Along * 1.8, 4.0) < 1.0
					|| Kit.DistanceToTree(At - Along * 1.8, 4.0) < 1.0)
				{
					continue;
				}
				// A trunk down across the floor, a boulder group, or (a few on the whole floor) a bank the roots hold together.
				if (Pick < 0.34f)
				{
					RockGroup(Kit, Scans, Picks, At, WoodBoulders, WoodStones, Picks.FRandRange(0.5f, 0.95f));
				}
				else if (Pick < 0.4f && Kit.Allow(TEXT("Root bank"), 3))
				{
					LayScan(Kit, Scans, EMapScan::RootBank, At, Yaw, Picks.FRandRange(0.85f, 1.05f), -12.f);
				}
				else
				{
					LayScan(Kit, Scans, Pick < 0.7f ? EMapScan::TrunkB : EMapScan::TrunkA, At, Yaw, Pick < 0.7f ? Size : Size * 1.25f, -5.f);
				}
				const FVector2D Side(Along.Y, -Along.X);
				if (bStump && Kit.DistanceToTree(At + Side * 2.4, 3.0) > 1.4 && Kit.Geography.RoadDistance(At + Side * 2.4) > 4.0)
				{
					LayScan(Kit, Scans, Yaw < 180.f ? EMapScan::StumpA : EMapScan::StumpB, At + Side * 2.4, Yaw, Size, -3.f);
				}
				Kit.Reserve(At, FVector2D(1.9, 1.9), 0.f, 0.2);
				++Logs;
			}
		}

		// What leads over a patch of floor; one of Kinds is taken at random (some more than once, to weigh them).
		struct FDrift
		{
			TArray<EMapScan> Kinds;
		};
		// Nearly all the bracken gone over, as in late October: the few still green stand out as it is.
		const FDrift Ferns{ { EMapScan::FernBronze, EMapScan::FernB, EMapScan::FernBronze, EMapScan::LowBramble, EMapScan::FernB } };
		const FDrift Rank{ { EMapScan::Nettles, EMapScan::SeedHeads, EMapScan::SeedHeads, EMapScan::LowBramble, EMapScan::FernB } };
		const FDrift OliveShrubs{ { EMapScan::ShrubOliveSmall, EMapScan::ShrubOlive, EMapScan::ShrubOliveTall, EMapScan::LowBramble, EMapScan::BareBush } };
		const FDrift RustShrubs{ { EMapScan::ShrubRustSmall, EMapScan::ShrubRust, EMapScan::ShrubRustTall, EMapScan::LowBramble, EMapScan::ShrubOlive } };
		const FDrift TallShrubs{ { EMapScan::ShrubOliveTall, EMapScan::BareBush, EMapScan::ShrubRustTall, EMapScan::ShrubOliveTall, EMapScan::LowBramble } };
		const FDrift Brambles{ { EMapScan::LowBramble, EMapScan::LowBramble, EMapScan::BareBush, EMapScan::FernB, EMapScan::ShrubOliveSmall } };
		const FDrift Thin{ { EMapScan::WillowA, EMapScan::WillowB, EMapScan::BareBush, EMapScan::ShrubOliveSmall } };
		// What is left on the open ways: shin high at most, so the floor is covered and the way stays open.
		const FDrift Low{ { EMapScan::FernBronze, EMapScan::FernB, EMapScan::LowBramble, EMapScan::BranchA, EMapScan::FernA, EMapScan::BranchC } };
		const FDrift Dead{ { EMapScan::BranchA, EMapScan::BranchB, EMapScan::BranchC, EMapScan::BareBush, EMapScan::StoneA, EMapScan::StoneC } };
		const FDrift* const Inside[] = { &Ferns, &OliveShrubs, &Dead, &Brambles, &TallShrubs, &Ferns, &RustShrubs, &Ferns };
		const FDrift* const AtEdge[] = { &OliveShrubs, &RustShrubs, &Rank, &Brambles, &TallShrubs, &OliveShrubs, &Thin, &Ferns };
		// The shrubs set down so far (where, and in Z the room each keeps, metres) by squares no plant's room reaches across.
		constexpr double Square = 2.5;
		TMap<FIntPoint, TArray<FVector, TInlineAllocator<4>>> Shrubs;
		auto SquareOf = [](const FVector2D& P) { return FIntPoint(FMath::FloorToInt32(P.X / Square), FMath::FloorToInt32(P.Y / Square)); };
		auto Crowded = [&Shrubs, &SquareOf](const FVector2D& P, double Room)
		{
			const FIntPoint Mine = SquareOf(P);
			for (int32 Next = 0; Next < 9; ++Next)
			{
				for (const FVector& Shrub : Shrubs.FindOrAdd(Mine + FIntPoint(Next % 3 - 1, Next / 3 - 1)))
				{
					if (FVector2D::Distance(P, FVector2D(Shrub)) < FMath::Max(Shrub.Z, Room))
					{
						return true;
					}
				}
			}
			return false;
		};
		int32 Plants = 0;
		int32 Bushes = 0;
		constexpr double Step = 1.4;
		// The low plants are drawn no farther than this (EMapCull::Grass): farther out than that nobody on the players' land sees one.
		constexpr double LowPlantsSeen = 50.0;
		auto Sow = [&](const FVector2D& Middle, double Far, FRandomStream& Draws)
		{
			for (double Y = Middle.Y - Far; Y <= Middle.Y + Far; Y += Step)
			{
				for (double X = Middle.X - Far; X <= Middle.X + Far; X += Step)
				{
					const FVector2D At = FVector2D(X, Y) + FVector2D(Draws.FRandRange(-0.9, 0.9), Draws.FRandRange(-0.9, 0.9));
					const float Roll = Draws.FRand();
					const float Lead = Draws.FRand();
					const int32 Other = Draws.RandRange(0, 7);
					const float Which = Draws.FRand();
					const float Vary = Draws.FRand();
					const float Yaw = Draws.FRandRange(0.f, 360.f);
					const FRotator Lean(Draws.FRandRange(-5.f, 5.f), 0.f, Draws.FRandRange(-5.f, 5.f));
					// Out in front of the outermost trunks, thinning into the grass: a copse without that foot stood like a block cut
					// out and set down on a lawn. None of it in a crop.
					const double Depth = WoodDepth(At);
					if (Depth < -6.0 || FVector2D::Distance(At, Middle) > Far || IronveilMapPlots::At(At).Dug > 0.1
						|| (Depth < 0.5 && (CutField(At) > 0.2 || Ploughed(At) > 0.2)))
					{
						continue;
					}
					const double Full = Share(At) * FMath::SmoothStep(-6.0, -1.0, Depth);
					// Thickets some 8 m across with ways between them, thin on the glades' grass, none on the trodden ways.
					const double InGlade = Glade(At);
					const double Cover = FMath::SmoothStep(0.4, 0.54, Noise(Turned(At, 27.0) / 8.0, 61)) * (1.0 - 0.6 * InGlade) * Full;
					const bool bLow = Roll > Cover;
					// Out on the grass only the thickets: one low plant alone there read as a spray with no stem (gate 3, 2026-12-24).
					if ((bLow && Depth < 0.5) || Roll > FMath::Max(Cover, 0.34 * (1.0 - InGlade) * Full) || PathWear(At) > 0.12 || DriveWear(At) > 0.12 || Kit.Geography.RoadDistance(At) < 3.5 || !Kit.IsFree(At, 0.35) || Kit.DistanceToTree(At, 4.0) < 0.85)
					{
						continue;
					}
					// The noise's middle is far likelier than its ends, so it is stretched before it is cut into eighths.
					const double Ground = FMath::Clamp((Noise(Turned(At, 13.0) / 9.0, 62) - 0.5) * 1.5 + 0.5, 0.0, 0.999);
					const int32 Here = FMath::FloorToInt(Ground * 8.0);
					const FDrift& Drift = bLow ? Low : *(Depth < 10.0 ? AtEdge : Inside)[Lead < 0.66f ? Here : Other];
					const EMapScan Kind = Drift.Kinds[FMath::Min(FMath::FloorToInt(Which * Drift.Kinds.Num()), Drift.Kinds.Num() - 1)];
					const UStaticMesh* const Mesh = Scans.Mesh(Kind);
					if (!Mesh)
					{
						continue;
					}
					const bool bStone = Kind >= EMapScan::StoneA && Kind <= EMapScan::StoneG;
					const bool bShrub = Kind >= EMapScan::ShrubOliveSmall && Kind <= EMapScan::FirTall;
					const bool bFern = Kind >= EMapScan::FernA && Kind <= EMapScan::FernBronze;
					// How long this patch has been left to grow, 0 to 1, over some 6 m; then each plant older or younger than it.
					const double Age = FMath::Clamp((Noise(Turned(At, 41.0) / 6.5, 63) - 0.5) * 1.7 + 0.5, 0.0, 1.0);
					const float Grown = static_cast<float>(FMath::Lerp(0.4, 1.6, FMath::Pow(0.6 * Age + 0.4 * Vary, 1.1)));
					// Stones no higher than a shin here, and dead branches: stepped over, never a stop in the dark of the wood.
					// The ferns up to a man's thigh, as they are where nothing grazes them.
					const float Size = bStone ? FMath::Lerp(0.29f, 0.44f, Vary) : (bShrub || bFern ? (bLow ? FMath::Min(Grown, 0.8f) : Grown) : FMath::Lerp(0.75f, 1.2f, Vary));
					// The bramble under 70 cm, no higher than a man's thigh: more would hide one who crouches or crawls too well.
					const float Scale = bFern ? Size * 1.2f : (Kind == EMapScan::LowBramble ? FMath::Min(Size, 1.f) : Size);
					if (bShrub || bFern)
					{
						const FBox Box = Mesh->GetBoundingBox();
						const double Room = Box.GetExtent().Size2D() * 0.707 * Scale / 100.0 * (bShrub ? 0.62 : 0.3);
						if (Crowded(At, Room))
						{
							continue;
						}
						if (bShrub)
						{
							Shrubs.FindOrAdd(SquareOf(At)).Add(FVector(At, Room));
							++Bushes;
						}
					}
					const bool bTall = Mesh->GetBoundingBox().Max.Z * Scale > 80.0;
					if (!bTall && PastTheirLand(At) > LowPlantsSeen)
					{
						continue;
					}
					LayScan(Kit, Scans, Kind, At, Yaw, Scale, bStone ? -2.f : -1.f, EMapCollision::None, bTall ? EMapCull::Small : EMapCull::Grass, Lean, bShrub && bTall);
					++Plants;
				}
			}
		};
		Sow(IronveilMapSlice::Center, Reach, Picks);
		// The near side of the wood on the players' southern border, whose floor lay bare (2026-12-28), with draws of its own so that all
		// the others stay as they stand; it takes about half as many plants as were left out where nobody sees them.
		FRandomStream SouthernPicks(2033);
		Sow(FVector2D(783.0, 512.0), 17.0, SouthernPicks);
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d plants (%d of them shrubs) and %d trunks and stones under the woods."), Plants, Bushes, Logs);
	}

	/** The kinds of wood a group of trees can be. */
	enum class EStand : uint8
	{
		Firs,
		Pines,
		Mixed,
		Leafy
	};

	/**
	 * The woods, planted as they seed themselves: in groups of three to nine trunks a few metres apart, one or two old
	 * trees with younger ones crowding round them, and lanes and small glades between the groups to move and shoot along.
	 *  - The edge is layered: saplings out in the grass, then young firs and firs grown in the open, green to the ground,
	 *    with an autumn stand here and there; a gap now and then shows the dark behind.
	 *  - Inside stand the forest's own trees on long bare stems, some dying, some dead; saplings only where a glade lets
	 *    the light down.
	 *  - Kinds keep to stands of their own: firs, pines, both, and broadleaves along the edges.
	 * Each wood leans to its own kinds (FWood). Full as far as anyone can walk and for the first 20 m elsewhere, thinner
	 * deeper in, where the edge hides it. Dead trunks stand along the edges, and strays out in the grass before them.
	 * Broadleaf picks a broadleaf for a place, drawing from the stream it is given.
	 */
	void Woods(FIronveilMapKit& Kit, TFunctionRef<EMapMesh(const FVector2D&, FRandomStream&)> Broadleaf)
	{
		// Each square of the grid the groups are laid out on draws from a stream of its own, and each trunk from its place: a wood
		// cut or a crown grown wider changes the trees that stand there and no others. With one stream for all, every change
		// planted every copse anew (2026-12-25).
		constexpr uint32 Seed = 3962;
		FRandomStream Random(Seed);
		auto FromPlace = [](uint32 Stream, const FVector2D& At)
		{
			return FRandomStream(static_cast<int32>(HashCombine(HashCombine(Stream, static_cast<uint32>(FMath::RoundToInt32(At.X * 100.0))), static_cast<uint32>(FMath::RoundToInt32(At.Y * 100.0)))));
		};
		constexpr double Reach = 300.0;
		constexpr double Step = 11.0;
		// Where a player can get to, and what stands in sight past it.
		const FBox2D Walked = IronveilMapSlice::PlayableArea().ExpandBy(25.0);
		auto Pick = [&Random](std::initializer_list<TPair<float, EMapMesh>> Kinds)
		{
			float Roll = Random.FRand();
			EMapMesh Last = EMapMesh::Fir;
			for (const TPair<float, EMapMesh>& Kind : Kinds)
			{
				Last = Kind.Value;
				Roll -= Kind.Key;
				if (Roll <= 0.f)
				{
					break;
				}
			}
			return Last;
		};
		// Which tree stands at a depth in a group: its first is the group's old one.
		auto Tree = [&](EStand Stand, double Inside, bool bFirst, const FVector2D& At)
		{
			if (Stand == EStand::Leafy)
			{
				// The haze turns orange pink a hundred metres off (gate 1): one stand of maples in three stays, for the red against
				// the firs, the others are oaks and birches, russet and gold.
				const EMapMesh Leaf = Broadleaf(At, Random);
				const bool bMaple = Leaf == EMapMesh::TreeBroad || Leaf == EMapMesh::TreeBroad4;
				return bMaple && Noise(At / 48.0, 97) > 0.42 ? Pick({ { 0.72f, EMapMesh::TreeRain }, { 0.28f, EMapMesh::Birch2 } }) : Leaf;
			}
			const bool bPine = Stand == EStand::Pines ? Random.FRand() < 0.78f : (Stand == EStand::Mixed ? Random.FRand() < 0.4f : false);
			if (bPine)
			{
				return Inside < 9.0 || Random.FRand() < 0.12f ? Pick({ { 0.3f, EMapMesh::PineOld }, { 0.3f, EMapMesh::PineOld2 }, { 0.4f, EMapMesh::TallPine2 } }) : EMapMesh::TallPine2;
			}
			if (Inside < 9.0)
			{
				return bFirst ? Pick({ { 0.55f, EMapMesh::Fir }, { 0.45f, EMapMesh::Fir2 } })
					: Pick({ { 0.2f, EMapMesh::Fir }, { 0.16f, EMapMesh::Fir2 }, { 0.26f, EMapMesh::FirThin2 }, { 0.22f, EMapMesh::FirThin }, { 0.16f, EMapMesh::FirForest2 } });
			}
			return bFirst ? Pick({ { 0.55f, EMapMesh::Fir3 }, { 0.45f, EMapMesh::FirForest2 } })
				: Pick({ { 0.28f, EMapMesh::Fir3 }, { 0.27f, EMapMesh::FirForest2 }, { 0.21f, EMapMesh::FirThin }, { 0.09f, EMapMesh::FirThin2 }, { 0.1f, EMapMesh::FirHalfDead2 },
					{ 0.03f, EMapMesh::Snag }, { 0.02f, EMapMesh::Snag2 } });
		};
		auto Clear = [&](const FVector2D& At, double Room, double OffRoad)
		{
			// Nor on dug ground.
			if (!Kit.IsFree(At, Room) || Kit.Geography.RoadDistance(At) < OffRoad || IronveilMapPlots::At(At).Dug > 0.1 || OpenWalkGap(At) < 1.1)
			{
				return false;
			}
			for (const FVector2D& Spawn : Spawns)
			{
				if (FVector2D::Distance(Spawn, At) < 4.0)
				{
					return false;
				}
			}
			return true;
		};
		// The trunks are planted once all of them are known, for which fir stands somewhere depends on how many stand round it.
		struct FPlanned
		{
			FVector2D At;
			EMapMesh Kind;
			float Scale;
			FRotator Turn;
			double Crown;
		};
		TArray<FPlanned> Trunks;
		TArray<TPair<FVector2D, bool>> Seedlings;
		// Room among the trees already standing (HasRoomForTree) and among those planned, by the same rule.
		auto HasRoom = [&](const FVector2D& At, double Crown, double MinGap)
		{
			constexpr double CrownShare = 0.65;
			return Kit.HasRoomForTree(At, Crown, MinGap) && !Trunks.ContainsByPredicate([&](const FPlanned& Other)
			{
				return FVector2D::DistSquared(At, Other.At) < FMath::Square(FMath::Max(MinGap, (Crown + Other.Crown) * CrownShare));
			});
		};
		int32 Planted = 0;
		int32 Young = 0;
		int32 Groups = 0;
		// A sapling is walked through, gives way to any trunk, and stands within reach of one: a little cone alone on the grass
		// looked like a toy (gate 3, 2026-12-24).
		constexpr double FromParent = 5.5;
		auto Sapling = [&](const FVector2D& At, bool bPine)
		{
			if (!Clear(At, 0.6, 4.0) || !Kit.HasRoomForTree(At, 0.0, 1.3) || Kit.DistanceToTree(At, FromParent) >= FromParent)
			{
				return;
			}
			const EMapMesh Kind = bPine ? EMapMesh::PineSapling : Pick({ { 0.42f, EMapMesh::FirSapling }, { 0.34f, EMapMesh::FirSapling2 }, { 0.24f, EMapMesh::FirSapling3 } });
			const FRotator Turn(Random.FRandRange(-3.f, 3.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-3.f, 3.f));
			Young += Kit.Mesh(Kind, FTransform(Turn, OnGround(Kit, At, -4.f), FVector(Random.FRandRange(0.75f, 1.25f))), EMapCollision::None, EMapCull::Prop) ? 1 : 0;
		};
		constexpr int32 Squares = static_cast<int32>(2.0 * Reach / Step) + 1;
		for (int32 Row = 0; Row < Squares; ++Row)
		{
			for (int32 Column = 0; Column < Squares; ++Column)
			{
				Random.Initialize(static_cast<int32>(HashCombine(HashCombine(Seed, static_cast<uint32>(Row)), static_cast<uint32>(Column))));
				const double East = Column * Step - Reach + Random.FRandRange(-4.0, 4.0);
				const double North = Row * Step - Reach + Random.FRandRange(-4.0, 4.0);
				const FVector2D Middle = IronveilMapSlice::Center + FVector2D(East, North);
				const double Out = FVector2D::Distance(Middle, IronveilMapSlice::Center);
				const FWood* Wood = nullptr;
				const double Inside = WoodDepth(Middle, &Wood);
				if (Out > Reach || Inside < -2.0)
				{
					continue;
				}
				// The edge seen from the hamlet closes up, and so does what stands by the players' land; elsewhere glades open it. By the
				// hamlet's distance alone the copse west of the strip was mostly glade, eight trees on a whole wood's floor (2026-12-28).
				const bool bSeen = Inside < 25.0 && (Out < 230.0 || Walked.IsInside(Middle));
				if (Noise(Middle / 17.0, 18) < (bSeen ? 0.2 : 0.34))
				{
					if (Random.FRand() < 0.5f)
					{
						const int32 Count = Random.RandRange(2, 4);
						for (int32 Index = 0; Index < Count; ++Index)
						{
							Seedlings.Emplace(Middle + FVector2D(Random.FRandRange(-2.6, 2.6), Random.FRandRange(-2.6, 2.6)), false);
						}
					}
					continue;
				}
				if (Inside > 20.0 && !Walked.IsInside(Middle) && Random.FRand() > 0.55f)
				{
					continue;
				}
				const double Species = Noise(Turned(Middle, 41.0) / 38.0, 91);
				const double Autumn = FMath::SmoothStep(0.5, 0.62, Noise(Middle / 24.0, 73));
				const EStand Stand = Random.FRand() < (Inside < 12.0 ? 0.06 + 0.6 * Autumn : 0.02 + 0.16 * Autumn) + Wood->Leaves ? EStand::Leafy
					: (Species + Wood->Pines < 0.47 ? EStand::Firs : (Species + Wood->Pines < 0.57 ? EStand::Mixed : EStand::Pines));
				const int32 Count = Stand == EStand::Leafy ? Random.RandRange(2, 4) : Random.RandRange(3, 9);
				const double Spread = (Stand == EStand::Leafy ? 3.4 : 2.0) + 0.55 * Count;
				++Groups;
				// Two tries for each trunk: the group's own trees crowd the later ones out.
				const int32 Tries = Count * 2;
				for (int32 Index = 0, Standing = 0; Index < Tries && Standing < Count; ++Index)
				{
					const double Angle = Random.FRandRange(0.0, 2.0 * UE_DOUBLE_PI);
					const FVector2D At = Middle + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * (Index == 0 ? 0.0 : Spread * FMath::Sqrt(Random.FRand()));
					const double Depth = WoodDepth(At);
					// The trees keep off the roads by a distance that changes along them, so no road is lined: the farm's tracks run
					// in under them, the country road and its wires never.
					if (Depth < -3.0 || !Clear(At, 1.8, 6.5 + 7.0 * Noise(At / 15.0, 93)) || RoadDistance(At, 14.0) < 14.0)
					{
						continue;
					}
					const EMapMesh Kind = Tree(Stand, Depth, Index == 0, At);
					if (!HasRoom(At, Stand == EStand::Leafy ? 2.0 : 0.0, Random.FRandRange(2.3, 3.4)))
					{
						continue;
					}
					const bool bLoose = Wood->Loose > 0.0 && Stand != EStand::Leafy;
					const float Scale = Stand == EStand::Leafy ? Random.FRandRange(0.8f, 1.12f)
						: (Index == 0 ? Random.FRandRange(bLoose ? 0.78f : 0.98f, 1.18f) : Random.FRandRange(bLoose ? 0.56f : 0.76f, bLoose ? 1.14f : 1.08f));
					const FRotator Turn(Random.FRandRange(-3.f, 3.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-3.f, 3.f));
					// One left out keeps its place in the group, so no other fills it.
					if (!bLoose || Depth > 6.0 || Random.FRand() >= Wood->Loose)
					{
						Trunks.Add({ At, Kind, Scale, Turn, IronveilMapFoliage::CrownRadius(Kind) * Scale });
					}
					++Standing;
				}
				// Young ones on the group's light side at the edge; under the closed wood a few that will never grow up.
				const bool bEdge = Inside < 10.0;
				if (bEdge || Random.FRand() < 0.3f)
				{
					const FVector2D Slope(WoodDepth(Middle + FVector2D(3.0, 0.0)) - WoodDepth(Middle - FVector2D(3.0, 0.0)), WoodDepth(Middle + FVector2D(0.0, 3.0)) - WoodDepth(Middle - FVector2D(0.0, 3.0)));
					const FVector2D Outward = -Slope.GetSafeNormal();
					const FVector2D Along(Outward.Y, -Outward.X);
					// A stand of broadleaves has its own young at its foot, two thirds grown, and few firs: half grown their crowns hung before a player's eyes.
					const bool bLeafyEdge = bEdge && Stand == EStand::Leafy;
					for (int32 Index = bLeafyEdge ? Random.RandRange(0, 2) : 3; Index < 3; ++Index)
					{
						const FVector2D At = Middle + Outward * Random.FRandRange(0.5, 1.0) * (Spread + 4.0) + Along * Random.FRandRange(-1.0, 1.0) * Spread;
						if (WoodDepth(At) > -9.0 && Clear(At, 1.2, 8.0) && RoadDistance(At, 14.0) >= 14.0 && HasRoom(At, 0.0, 2.2))
						{
							const EMapMesh Kind = Broadleaf(At, Random);
							const float Scale = Random.FRandRange(0.6f, 0.78f);
							Trunks.Add({ At, Kind, Scale, FRotator(Random.FRandRange(-3.f, 3.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-3.f, 3.f)), IronveilMapFoliage::CrownRadius(Kind) * Scale });
						}
					}
					const int32 Saplings = !bEdge ? Random.RandRange(1, 3) : (bLeafyEdge ? Random.RandRange(1, 2) : Random.RandRange(3, 7));
					for (int32 Index = 0; Index < Saplings; ++Index)
					{
						const FVector2D At = Middle + Outward * (bEdge ? Random.FRandRange(0.4, 1.0) * (Spread + 4.0) : Random.FRandRange(-4.0, 4.0)) + Along * Random.FRandRange(-1.1, 1.1) * Spread;
						Seedlings.Emplace(At, Stand == EStand::Pines && Random.FRand() < 0.7f);
					}
				}
			}
		}
		// The strays: a tree or two that seeded itself out in the grass 6 to 17 m before an edge and grew broad there, so no
		// wood ends on a line. None on worked land or a trodden way. Their own stream.
		FRandomStream Straying(2091);
		constexpr int32 MostStrays = 18;
		TArray<FVector2D> Strays;
		for (int32 Try = 0; Try < 6000 && Strays.Num() < MostStrays; ++Try)
		{
			const FVector2D Spot = IronveilMapSlice::Center + FVector2D(Straying.FRandRange(-175.0, 175.0), Straying.FRandRange(-175.0, 175.0));
			const double Inside = WoodDepth(Spot);
			if (Inside > -6.0 || Inside < -17.0 || CutField(Spot) > 0.1 || Ploughed(Spot) > 0.1
				|| Strays.ContainsByPredicate([&Spot](const FVector2D& Other) { return FVector2D::Distance(Spot, Other) < 26.0; }))
			{
				continue;
			}
			const int32 Together = Straying.FRand() < 0.4f ? 2 : 1;
			const float Shape = Straying.FRand();
			bool bStands = false;
			for (int32 Index = 0; Index < Together; ++Index)
			{
				const FVector2D At = Spot + (Index == 0 ? FVector2D::ZeroVector : Turned(FVector2D(Straying.FRandRange(4.5, 6.5), 0.0), Straying.FRandRange(0.0, 360.0)));
				const EMapMesh Kind = Shape < 0.3f ? (Index == 0 ? EMapMesh::TreeRain : EMapMesh::Thorn2) : (Shape < 0.55f ? EMapMesh::Birch2
					: (Shape < 0.72f ? EMapMesh::Thorn2 : (Shape < 0.86f ? (Index == 0 ? EMapMesh::Fir : EMapMesh::Fir2) : (Index == 0 ? EMapMesh::PineOld : EMapMesh::PineOld2))));
				const float Scale = Straying.FRandRange(0.85f, 1.1f);
				const FRotator Turn(Straying.FRandRange(-3.f, 3.f), Straying.FRandRange(0.f, 360.f), Straying.FRandRange(-3.f, 3.f));
				if (WoodDepth(At) < -4.0 && PathWear(At) < 0.1 && DriveWear(At) < 0.1 && Clear(At, 2.5, 8.0) && RoadDistance(At, 16.0) >= 16.0 && HasRoom(At, 3.0, 4.0))
				{
					Trunks.Add({ At, Kind, Scale, Turn, IronveilMapFoliage::CrownRadius(Kind) * Scale });
					bStands = true;
				}
			}
			if (bStands)
			{
				Strays.Add(Spot);
			}
		}
		// The dead ones standing so far (world cm). In twos and threes they stood like posts (plant review, 2026-12-25).
		TArray<FVector2D> Snags;
		auto IsSnag = [](EMapMesh Kind) { return Kind == EMapMesh::Snag || Kind == EMapMesh::Snag2; };
		auto SnagWithin = [&Snags](const FVector2D& At, double Metres)
		{
			const FVector2D World = FIronveilMapGeography::ToWorld2D(At);
			return Snags.ContainsByPredicate([&World, Metres](const FVector2D& Other) { return FVector2D::Distance(World, Other) < 100.0 * Metres; });
		};
		Kit.EachTree([&Snags, &IsSnag](const FVector2D& World, EMapMesh Kind, float)
		{
			if (IsSnag(Kind))
			{
				Snags.Add(World);
			}
		});
		// Two trees of one design side by side must not be the same tree twice: the later one is turned by thirds until it faces
		// away from the others, and made a tenth smaller if it is of their size.
		TArray<FPlanned> Stood;
		auto SetApart = [&Stood](FPlanned& Trunk)
		{
			constexpr double Beside = 14.0;
			const double Own = Trunk.Turn.Yaw;
			double Farthest = -1.0;
			bool bSameSize = false;
			for (int32 Third = 0; Third < 3; ++Third)
			{
				double Nearest = 180.0;
				for (const FPlanned& Other : Stood)
				{
					if (Other.Kind == Trunk.Kind && FVector2D::DistSquared(Other.At, Trunk.At) < FMath::Square(Beside))
					{
						Nearest = FMath::Min(Nearest, FMath::Abs(FMath::FindDeltaAngleDegrees(Own + 120.0 * Third, Other.Turn.Yaw)));
						bSameSize |= FMath::Abs(Other.Scale / Trunk.Scale - 1.f) < 0.07f;
					}
				}
				if (Nearest > Farthest)
				{
					Farthest = Nearest;
					Trunk.Turn.Yaw = Own + 120.0 * Third;
				}
			}
			Trunk.Scale *= bSameSize ? 0.9f : 1.f;
		};
		int32 Opened = 0;
		int32 Near = 0;
		for (const FPlanned& Trunk : Trunks)
		{
			// Each planned tree's breadth for its height, on a stream of their own: no two firs of a row the same cone.
			FRandomStream Shapes = FromPlace(2063, Trunk.At);
			EMapMesh Kind = Trunk.Kind;
			float Broad = 1.f;
			if (IronveilMapConifers::IsConifer(Kind))
			{
				Broad = IsSnag(Kind) ? Shapes.FRandRange(0.85f, 1.1f) : Shapes.FRandRange(0.84f, 1.22f);
				// The kinds kept cost more close up than the ones they took over from (2026-12-25), so a few fewer of them stand.
				const bool bFewer = (Kind == EMapMesh::TallPine2 || Kind == EMapMesh::FirHalfDead2) && Shapes.FRand() < 0.06f;
				if (bFewer || (IsSnag(Kind) && SnagWithin(Trunk.At, 22.0)))
				{
					continue;
				}
				// A forest tree with hardly a neighbour never had to reach for the light: it is one grown in the open, green to
				// the ground, not a bare stem with a tuft on it (vegetation review 1).
				const bool bForestFir = Kind == EMapMesh::Fir3 || Kind == EMapMesh::FirForest2;
				if (bForestFir || Kind == EMapMesh::TallPine2)
				{
					int32 Beside = -1;
					for (const FPlanned& Other : Trunks)
					{
						Beside += FVector2D::DistSquared(Trunk.At, Other.At) < FMath::Square(8.0) ? 1 : 0;
					}
					const float Shape = Shapes.FRand();
					if (Beside < 4 && (bForestFir || Shape < 0.6f))
					{
						Kind = bForestFir ? (Shape < 0.5f ? EMapMesh::Fir : EMapMesh::Fir2) : (Shape < 0.3f ? EMapMesh::PineOld : EMapMesh::PineOld2);
						++Opened;
					}
				}
			}
			else
			{
				// A stand of oaks alone was a row of one yellow crown over and over: every fifth tree is gone from a stand, and of
				// three oaks one is a birch, a red maple or an ash. The gaps and the strangers have a stream of their own.
				FRandomStream Leaves = FromPlace(2087, Trunk.At);
				const float Stranger = Leaves.FRand();
				Broad = Leaves.FRandRange(0.88f, 1.1f);
				if (Stranger < 0.2f)
				{
					continue;
				}
				if (Kind == EMapMesh::TreeRain && Stranger < 0.5f)
				{
					Kind = Stranger < 0.36f ? EMapMesh::Birch2 : (Stranger < 0.43f ? EMapMesh::TreeBroad4 : EMapMesh::OldAsh2);
				}
			}
			FPlanned Standing = Trunk;
			Standing.Kind = Kind;
			SetApart(Standing);
			if (Kit.Mesh(Kind, FTransform(Standing.Turn, OnGround(Kit, Standing.At, TreeFoot(Kind, Standing.Scale)), FVector(Standing.Scale * Broad, Standing.Scale * Broad, Standing.Scale)), EMapCollision::Block,
				EMapCull::Tree))
			{
				++Planted;
				Near += IronveilMapSlice::PlayableArea().IsInside(Standing.At) ? 1 : 0;
				if (IsSnag(Kind))
				{
					Snags.Add(FIronveilMapGeography::ToWorld2D(Standing.At));
				}
				Stood.Add(MoveTemp(Standing));
			}
		}
		// Dead trunks along the woods' edges, as in every wood the valley's wind gets into: one here and there in front of the
		// green or just inside it, leaning its own way, never two in sight of each other.
		FRandomStream Dead(2069);
		constexpr int32 DeadTrunks = 6;
		int32 Bare = 0;
		for (int32 Try = 0; Try < 6000 && Bare < DeadTrunks; ++Try)
		{
			const FVector2D At = IronveilMapSlice::Center + FVector2D(Dead.FRandRange(-146.0, 146.0), Dead.FRandRange(-146.0, 146.0));
			const double Inside = WoodDepth(At);
			if (Inside < -5.0 || Inside > 4.0 || SnagWithin(At, 45.0) || !Clear(At, 1.8, 7.0) || !Kit.HasRoomForTree(At, 0.0, 2.4))
			{
				continue;
			}
			const EMapMesh Kind = Dead.FRand() < 0.55f ? EMapMesh::Snag : EMapMesh::Snag2;
			const FRotator Turn(Dead.FRandRange(-6.f, 6.f), Dead.FRandRange(0.f, 360.f), Dead.FRandRange(-6.f, 6.f));
			const float Tall = Dead.FRandRange(0.88f, 1.18f);
			const float Broad = Tall * Dead.FRandRange(0.88f, 1.05f);
			if (Kit.Mesh(Kind, FTransform(Turn, OnGround(Kit, At, -20.f), FVector(Broad, Broad, Tall)), EMapCollision::Block, EMapCull::Tree))
			{
				Snags.Add(FIronveilMapGeography::ToWorld2D(At));
				++Bare;
			}
		}
		// The young ones' own stream: the squares' last one ends wherever its groups did.
		Random.Initialize(2058);
		for (const TPair<FVector2D, bool>& Seedling : Seedlings)
		{
			Sapling(Seedling.Key, Seedling.Value);
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d dead trunks along the woods' edges, %d trees with room round them grown in the open."), Bare, Opened);
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d trees in %d groups in the woods (%d of them in the square) with %d strays before them, %d saplings."), Planted, Groups, Near, Strays.Num(), Young);

		// For the vegetation review: where to look at each conifer and each broadleaf, the one of its kind near the hamlet
		// that is seen from furthest off on its sunny side (walking up to it with yaw 35), then the one with the most room.
		struct FSpecimen
		{
			FVector2D World = FVector2D::ZeroVector;
			double Room = 0.0;
			float Scale = 1.f;
			double Open = 0.0;
		};
		const FVector2D SunnySide(-FMath::Cos(FMath::DegreesToRadians(35.0)), -FMath::Sin(FMath::DegreesToRadians(35.0)));
		TArray<FVector2D> Everyone;
		Kit.EachTree([&Everyone](const FVector2D& World, EMapMesh, float) { Everyone.Add(World); });
		TMap<EMapMesh, FSpecimen> Specimens;
		Kit.EachTree([&](const FVector2D& World, EMapMesh Kind, float Scale)
		{
			// The reviewer walks up to it, so the tree and the way to it lie on the land that can be walked, 150 m round the hamlet.
			const FVector2D FromHamlet = World - FIronveilMapGeography::ToWorld2D(IronveilMapSlice::Center);
			if (FromHamlet.GetAbsMax() > 14500.0)
			{
				return;
			}
			double Room = MAX_dbl;
			double Open = FMath::Min3(8000.0, (14500.0 + FromHamlet.X) / -SunnySide.X, (14500.0 + FromHamlet.Y) / -SunnySide.Y);
			for (const FVector2D& Other : Everyone)
			{
				const FVector2D Offset = Other - World;
				const double Gap = Offset.Size();
				if (Gap > 1.0)
				{
					Room = FMath::Min(Room, Gap);
					const double Ahead = FVector2D::DotProduct(Offset, SunnySide);
					// A crown is some 3 m wide each way; what stands closer to the line of sight than that hides the tree.
					Open = Ahead > 0.0 && FMath::Abs(FVector2D::CrossProduct(Offset, SunnySide)) < 300.0 ? FMath::Min(Open, Ahead) : Open;
				}
			}
			FSpecimen& Best = Specimens.FindOrAdd(Kind);
			if (Open > Best.Open + 100.0 || (Open > Best.Open - 100.0 && Room > Best.Room))
			{
				Best = { World, Room, Scale, Open };
			}
		});
		for (const TPair<EMapMesh, FSpecimen>& Specimen : Specimens)
		{
			const FVector2D Metres(Specimen.Value.World.Y / 100.0 + 750.0, Specimen.Value.World.X / 100.0 + 750.0);
			UE_LOG(LogIronveilContent, Display, TEXT("%s|%s|%.1f|%.1f|%.0f|scale %.2f|room %.1f m|open %.0f m"), IronveilMapConifers::IsConifer(Specimen.Key) ? TEXT("Specimen") : TEXT("Broadleaf"), *GetNameSafe(Kit.Art.Mesh(Specimen.Key)), Metres.X, Metres.Y, OnGround(Kit, Metres).Z,
				Specimen.Value.Scale, Specimen.Value.Room / 100.0, Specimen.Value.Open / 100.0);
		}
	}

	void Trees(FIronveilMapKit& Kit)
	{
		// The woods' own stream, so nothing placed before them reshuffles which tree stands where.
		FRandomStream Random(2047);
		// One species at a time over a stand 25 to 40 m across, as they seed themselves: maples from gold to deep red, small
		// groups of birches between, then oaks with a thorn here and there and, rarely, an old ash.
		auto Broadleaf = [](const FVector2D& At, FRandomStream& Draws)
		{
			const double Stand = Noise(At / 32.0, 71);
			const float Shape = Draws.FRand();
			if (Stand < 0.44)
			{
				return Shape < 0.62f ? EMapMesh::TreeBroad : EMapMesh::TreeBroad4;
			}
			if (Stand < 0.52)
			{
				return EMapMesh::Birch2;
			}
			return Shape < 0.84f ? EMapMesh::TreeRain : (Shape < 0.93f ? EMapMesh::Thorn2 : EMapMesh::OldAsh2);
		};
		auto Fir = [&Random]()
		{
			const float Shape = Random.FRand();
			// Only those grown in the open: a forest fir's bare stem has no business in a hedge.
			return Shape < 0.5f ? EMapMesh::Fir : EMapMesh::Fir2;
		};

		// In the hamlet: a red maple by the shop's side yard, another across the country road, and a birch on the verge to the
		// west. The one between the garage and the cottage (9 m apart) is the narrow maple, clear of both: an oak's boughs lay on
		// the cottage's gable.
		PlantTree(Kit, Random, EMapMesh::TreeBroad4, FVector2D(786.0, 744.0));
		PlantTree(Kit, Random, EMapMesh::TreeBroad4, FVector2D(781.4, 706.4), 0.9f, 0.98f);
		PlantTree(Kit, Random, EMapMesh::Birch2, FVector2D(673.2, 725.8), 0.8f, 0.9f, 2.4);
		// Single trees on a stream of their own, each at the first free spot within a few metres: a maple in the farmhouse's front
		// garden, the old ash alone on the rise by the road, a great field oak and two thorns out in the pasture, and an oak on
		// the grass past the cottage's log store. Then the marks on the land the woods gave up: an old pine in the saddle, a maple in
		// the east field and one by the meadow's hedge; and past the square a few on the boundaries that run out of it.
		FRandomStream Singles(2053);
		struct FSingle
		{
			EMapMesh Kind;
			FVector2D At;
			float Size = 1.f;
		};
		const FSingle Alone[] = { { EMapMesh::TreeBroad, { 713.8, 731.8 } }, { EMapMesh::OldAsh2, { 818.0, 736.0 } }, { EMapMesh::Banyan, { 690.0, 777.0 } },
			{ EMapMesh::Thorn2, { 705.0, 790.0 } }, { EMapMesh::Thorn2, { 709.5, 792.5 }, 0.8f }, { EMapMesh::TreeRain, { 808.0, 700.5 } },
			{ EMapMesh::PineOld, { 755.0, 876.0 } }, { EMapMesh::TreeBroad, { 897.0, 764.0 } }, { EMapMesh::TreeBroad4, { 621.0, 832.0 } },
			{ EMapMesh::OldAsh2, { 826.0, 556.0 } }, { EMapMesh::Birch2, { 929.0, 691.0 } }, { EMapMesh::TreeBroad, { 753.0, 946.0 } }, { EMapMesh::Thorn2, { 590.0, 892.0 } } };
		for (const FSingle& Single : Alone)
		{
			bool bStands = false;
			for (int32 Try = 0; Try < 17 && !bStands; ++Try)
			{
				const double Angle = Try * UE_DOUBLE_PI / 4.0;
				const FVector2D At = Single.At + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * (((Try + 7) / 8) * 1.8);
				bStands = PlantTree(Kit, Singles, Single.Kind, At, 0.92f * Single.Size, 1.08f * Single.Size, 3.5);
				if (bStands)
				{
					UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: single %s at %.1f, %.1f."), *GetNameSafe(Kit.Art.Mesh(Single.Kind)), At.X, At.Y);
				}
			}
			if (!bStands)
			{
				UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: no room for the single %s."), *GetNameSafe(Kit.Art.Mesh(Single.Kind)));
			}
		}
		// What is left of a hedge where the aircraft leaves the ground: every match sees it over the strip, and from beside the
		// aircraft as it climbs, so real trees, and few. On a field's boundary (FarPlotAt), and too far off to be drawn for anybody
		// on the players' land. Their own stream.
		FRandomStream ByTheStrip(2099);
		for (const FSingle& Left : { FSingle{ EMapMesh::TreeBroad, { 647.5, 188.0 } }, FSingle{ EMapMesh::Thorn2, { 644.4, 180.4 } }, FSingle{ EMapMesh::TreeRain, { 641.5, 172.8 } } })
		{
			if (!PlantTree(Kit, ByTheStrip, Left.Kind, Left.At, 0.95f, 1.08f, 6.0))
			{
				UE_LOG(LogIronveilContent, Warning, TEXT("Brackenford: no room for the %s past the strip's end."), *GetNameSafe(Kit.Art.Mesh(Left.Kind)));
			}
		}
		// The orchard in the strip between the road and the eastern stubble: two rows of low old fruit trees, one gone from each,
		// let grow into thorns since they were last pruned. Their own stream.
		{
			FRandomStream Fruit(2072);
			int32 Bearing = 0;
			for (int32 Row = 0; Row < 2; ++Row)
			{
				for (int32 Place = 0; Place < 5; ++Place)
				{
					if ((Row == 0 && Place == 3) || (Row == 1 && Place == 1))
					{
						continue;
					}
					const FVector2D At(819.5 + 8.1 * Place + 2.4 * Row + Fruit.FRandRange(-0.5, 0.5), 698.4 + 7.6 * Row + 0.09 * 8.1 * Place + Fruit.FRandRange(-0.4, 0.4));
					// Old green ones and young rusty ones by turns: all of one kind they were a row of one burnt orange (2026-12-25).
					const bool bOlder = (Row + Place) % 2 == 0;
					Bearing += PlantTree(Kit, Fruit, bOlder ? EMapMesh::TreeRain : EMapMesh::Thorn2, At, bOlder ? 0.42f : 0.76f, bOlder ? 0.52f : 0.9f, 5.0) ? 1 : 0;
				}
			}
			UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d trees in the orchard."), Bearing);
		}
		// A dead tree standing in the east field behind the Tower Copse.
		PlantTree(Kit, Random, EMapMesh::Snag, FVector2D(866.0, 806.0));

		// The hedgerow along the pasture's near side, trees in clumps broken by gaps and the gate; then the woods (Woods).
		int32 Planted = 0;
		// The hedgerow: trees a few metres apart in clumps of three to five, open gaps between, none at the gate.
		for (double X = 642.0; X < 868.0; X += Random.FRandRange(5.5, 7.5))
		{
			if (FMath::Abs(X - HedgeGateX) < 7.0 || Noise(FVector2D(X / 40.0, 3.5), 15) < 0.45)
			{
				continue;
			}
			const FVector2D At(X, HedgeY + 2.0 * (Noise(FVector2D(X / 20.0, 7.5), 14) - 0.5) + Random.FRandRange(-0.8, 0.8));
			const float Pick = Random.FRand();
			// Thorns are the hedge's own trees.
			const EMapMesh Kind = Pick < 0.22f ? EMapMesh::Thorn2 : (Pick < 0.55f ? Broadleaf(At, Random) : (Pick < 0.85f ? Fir() : EMapMesh::TallPine2));
			// One fir less by the goods wagon: fir, oak and fir stood there at even distances like a planted row (plant review, 2026-12-25).
			if (IsFir(Kind) && FMath::Abs(X - 669.0) < 3.0)
			{
				continue;
			}
			const bool bConifer = IsFir(Kind) || Kind == EMapMesh::TallPine2;
			Planted += PlantTree(Kit, Random, Kind, At, IsFir(Kind) ? 0.75f : (bConifer ? 1.05f : 0.82f), bConifer ? 1.35f : 1.12f, 6.0) ? 1 : 0;
		}
		// The hedge's one old ash: the woods pick it so seldom that a map can go without. It stands in a gap
		// the hedge left, the nearest to the cottage, on the single trees' stream so nothing else is reshuffled.
		bool bAsh = false;
		for (int32 Try = 0; Try < 40 && !bAsh; ++Try)
		{
			const FVector2D At(784.0 + (Try % 2 == 0 ? 1.0 : -1.0) * ((Try + 1) / 2) * 2.0, HedgeY);
			bAsh = FMath::Abs(At.X - HedgeGateX) > 9.0 && PlantTree(Kit, Singles, EMapMesh::OldAsh2, At, 0.92f, 1.04f, 8.0);
			if (bAsh)
			{
				UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: the hedge's old ash at %.1f, %.1f."), At.X, At.Y);
			}
		}
		if (!bAsh)
		{
			UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: no room for the hedge's old ash."));
		}
		Woods(Kit, Broadleaf);
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d trees in the hedgerow."), Planted);
	}
}

double IronveilMapSlice::Glade(const FVector2D& Metres)
{
	return IronveilMapSliceDetail::Glade(Metres);
}

double IronveilMapSlice::GroundLight(const FVector2D& Metres)
{
	using namespace IronveilMapSliceDetail;
	// Along the square's own banks, ditches and fences the rank foot lies dark from end to end, its crown bleached: with only the
	// ground under each thicket darkened, the old hedges were rows of dots from the air (drop's world, round 3, 2026-12-27).
	const IronveilMapPlots::FLand Land = IronveilMapPlots::At(Metres);
	const double Foot = Land.Edge > 0.0 ? FMath::SmoothStep(0.45, 0.9, Land.Edge + 0.5 * (Noise(Metres / 1.7, 797) - 0.5)) * (0.5 + 0.5 * Noise(Metres / 7.0, 798)) * (1.0 - Land.Trodden) * OpenLand(Metres) : 0.0;
	return FarFieldAt(Metres).Light * (1.0 - 0.26 * Foot * (1.0 - 0.6 * FMath::Clamp(Land.Dry, 0.0, 1.0)));
}

FBox2D IronveilMapSlice::CountryArea()
{
	return FBox2D(Center - FVector2D(450.0, 450.0), Center + FVector2D(450.0, 450.0));
}

FBox2D IronveilMapSlice::PaintedSquare()
{
	return FBox2D(Center - FVector2D(150.0, 150.0), Center + FVector2D(150.0, 150.0));
}

FBox2D IronveilMapSlice::PlayableArea()
{
	FBox2D Area = PaintedSquare();
	Area.Min.Y = SouthEnd;
	return Area;
}

FBox2D IronveilMapSlice::PictureSquare()
{
	const FVector2D Half(200.0, 200.0);
	const FVector2D Middle = PlayableArea().GetCenter();
	return FBox2D(Middle - Half, Middle + Half);
}

const IronveilMapBunker::FSite& IronveilMapSlice::Bunker()
{
	// Its floor at the height the pasture's foot has there, so the least is dug or heaped; the strip rises with the valley side. The
	// barrier stands just inside the end of the players' land, of which its blocks take up a metre.
	static const FVector2D Mouth(710.0, 592.0);
	static const IronveilMapBunker::FSite Site{ TEXT("Harrow Bunker"), Mouth, 180.f, 660.0, 0.036f, Mouth.Y - SouthEnd - 1.8 };
	return Site;
}

FIronveilMapGeography::FFlatGround IronveilMapSlice::Ground()
{
	using namespace IronveilMapSliceDetail;
	using EKind = FRoad::EKind;
	FGeo::FFlatGround Ground;
	Ground.Relief = &Relief;
	// The country road, in from the west over a low rise and out to the east round a bend, both ends lost in woods; the
	// side road north from the junction, running on into the farm track up past the fields to the wood edge.
	// Both its ends run on out of sight over the first hills.
	FRoad Main = CountryRoad();
	Main.Start.Kind = FRoad::EEnd::Continue;
	Main.End.Kind = FRoad::EEnd::Continue;
	Ground.Roads.Add(Main);
	FRoad Side = FGeo::MakeRoad(EKind::Local, SideRoadWidth, { { SideRoadX, RoadY }, { SideRoadX, SideRoadEnd } });
	Side.End.Kind = FRoad::EEnd::Continue;
	Ground.Roads.Add(Side);
	Ground.Roads.Add(FGeo::MakeRoad(EKind::Track, 3.0, { { SideRoadX, SideRoadEnd }, { 748.0, 772.0 }, { 780.0, 796.0 }, { 812.0, 812.0 } }, 10.0));
	// The pasture's track, off the country road through the hedge gate and down between the plots to the Gate Copse.
	Ground.Roads.Add(FGeo::MakeRoad(EKind::Track, 3.0, { { HedgeGateX, RoadYAt(HedgeGateX) }, { HedgeGateX, HedgeY }, { HedgeGateX, 668.0 }, { HedgeGateX - 1.0, 645.0 } }, 10.0));
	// The pads: the shop and its forecourt, the farmhouse plot, the water tower's berm.
	Ground.Levelled.Add(Pad(ShopCenter - FVector2D(0.0, 2.0), FVector2D(7.0, 9.0), 5.0, 0.2f, 0.3f));
	// The farmyard laid level with the road at its gate (15 cm over it), cut into the rising ground behind: its path runs
	// out through the gate on to the road without a ramp.
	const float YardRaise = static_cast<float>(Relief(FVector2D(FarmhouseCenter.X, RoadY + RoadWidth * 0.5)) - Relief(FarmPlot.GetCenter())) + 15.f;
	Ground.Levelled.Add(Pad(FarmPlot.GetCenter(), FarmPlot.GetExtent() + FVector2D(0.5, 0.5), 4.0, 0.12f, 0.f, YardRaise));
	Ground.Levelled.Add(Pad(Allotment.GetCenter(), Allotment.GetExtent(), 4.0, 0.2f, 0.3f));
	Ground.Levelled.Add(Pad(HutCenter, FVector2D(5.5, 7.5), 4.0, 0.3f, 0.f));
	Ground.Levelled.Add(Pad(CottageCenter, FVector2D(6.0, 5.5), 4.0, 0.1f, 0.3f));
	Ground.Levelled.Add(Pad(TowerCenter, FVector2D(4.5, 4.5), 4.0, 0.4f, 0.f, 50.f));
	Ground.Levelled.Add(Pad(BarnCenter - FVector2D(0.0, 1.0), FVector2D(8.0, 6.0), 4.0, 0.25f, 0.2f));
	Ground.Levelled.Add(Pad(ShedCenter, FVector2D(2.5, 2.2), 3.0, 0.2f, 0.3f));
	// The small buildings of the hamlet (IronveilMapHamlet): garage, workshop, pump house, log store, hen house and hay shelter.
	Ground.Levelled.Add(Pad(FVector2D(773.2, 702.2), FVector2D(3.6, 3.6), 3.0, 0.2f, 0.3f));
	Ground.Levelled.Add(Pad(FVector2D(757.2, 745.0), FVector2D(3.4, 4.0), 3.0, 0.2f, 0.2f));
	Ground.Levelled.Add(Pad(FVector2D(714.0, RoadYAt(714.0) - RoadWidth * 0.5 - 5.6), FVector2D(2.4, 1.6), 2.0, 0.3f, 0.3f));
	Ground.Levelled.Add(Pad(FVector2D(798.9, 702.6), FVector2D(1.8, 1.3), 2.0, 0.3f, 0.3f));
	Ground.Levelled.Add(Pad(FVector2D(719.0, 757.4), FVector2D(2.9, 2.1), 2.5, 0.4f, 0.3f));
	Ground.Levelled.Add(Pad(FVector2D(797.5, 766.0), FVector2D(3.6, 5.3), 3.0, 0.5f, 0.2f));
	Ground.Weights = &Wear;
	Ground.Tall = &EdgeGrass;
	Ground.Litter = &Litter;
	Ground.Data = &GroundData;
	Ground.Carve = &Carve;
	Ground.Kerb = &KerbHeight;
	Ground.Mix = &Makeup;
	Ground.Burnt = [](const FVector2D& P) { return IronveilMapPlots::At(P).Burnt; };
	IronveilMapBunker::Lay(Ground, Bunker(), PlayableArea());
	return Ground;
}

void IronveilMapSlice::Build(FIronveilMapKit& Kit)
{
	using namespace IronveilMapSliceDetail;
	IronveilMapBunker::Claim(Kit, Bunker());
	FRandomStream Random(2026);
	// The photo scans, and what they stand in for wherever the houses and barriers lay it: the same size, the real thing's look.
	IronveilMapScans::FLibrary Scans;
	IronveilMapScans::Build(Scans);
	// The broadleaved set's shrubs (IronveilMapBroadleaves): a low mound, a thorn bush and a tall vase, each in olive and in rust.
	const TPair<EMapScan, EMapMesh> Shrubs[] = { { EMapScan::ShrubOliveSmall, EMapMesh::Bush }, { EMapScan::ShrubOlive, EMapMesh::Bramble }, { EMapScan::ShrubOliveTall, EMapMesh::Bush2 },
		{ EMapScan::ShrubRustSmall, EMapMesh::MoundRust }, { EMapScan::ShrubRust, EMapMesh::BrambleRust }, { EMapScan::ShrubRustTall, EMapMesh::VaseRust },
		{ EMapScan::BareBush, EMapMesh::BareBush }, { EMapScan::LowBramble, EMapMesh::LowBramble } };
	for (const TPair<EMapScan, EMapMesh>& Shrub : Shrubs)
	{
		Scans.Meshes[static_cast<int32>(Shrub.Key)] = Kit.Art.Mesh(Shrub.Value);
	}
	Kit.Substitute(EMapMesh::WaterDrum, Scans.Mesh(EMapScan::DrumSteel));
	Kit.Substitute(EMapMesh::GasBottle, Scans.Mesh(EMapScan::GasTank));
	Kit.Substitute(EMapMesh::ACUnit, Scans.Mesh(EMapScan::AirCon));
	Kit.Substitute(EMapMesh::Crate, Scans.Mesh(EMapScan::Crate));
	Kit.Substitute(EMapMesh::Generator, Scans.Mesh(EMapScan::Generator));
	Kit.Substitute(EMapMesh::Pallet, Scans.Mesh(EMapScan::Pallet));
	Kit.Substitute(EMapMesh::PalletStack, Scans.Mesh(EMapScan::PalletStack));
	Kit.Substitute(EMapMesh::RoundBale, Scans.Mesh(EMapScan::Bale));
	Kit.Substitute(EMapMesh::WoodStack, Scans.Mesh(EMapScan::Firewood));
	Kit.Substitute(EMapMesh::Dumpster, Scans.Mesh(EMapScan::Skip));
	// Each building drawn as one merged mesh, bevelled and weathered from its own shape (slice review D6, 2026-12-22:
	// the buildings read as instanced cubes).
	const FString Buildings = FString(SliceArt) / TEXT("Buildings");
	Kit.BeginMerge(Buildings, TEXT("SL_Shop"));
	Shop(Kit);
	Kit.EndMerge();
	Kit.BeginMerge(Buildings, TEXT("SL_Farmhouse"));
	Farmhouse(Kit, Random);
	Kit.EndMerge();
	Kit.BeginMerge(Buildings, TEXT("SL_Barn"));
	const FVector Apron = Barn(Kit);
	Kit.EndMerge();
	Kit.BeginMerge(Buildings, TEXT("SL_Shed"));
	Shed(Kit);
	Kit.EndMerge();

	using IronveilMapBarriers::ERun;
	// The field east of the track, fenced along it from the junction's corner up towards the wood edge.
	Kit.BeginMerge(Buildings, TEXT("SL_FieldFence"));
	IronveilMapBarriers::Run(Kit, ERun::BoardFence, FieldFenceA, FieldFenceB, {}, 305, false, 0.08f);
	Kit.EndMerge();
	Kit.BeginMerge(Buildings, TEXT("SL_WaterTower"));
	IronveilMapBarriers::WaterTower(Kit, TowerCenter, 18.f, 306);
	Kit.EndMerge();
	// Round bales by the field gate and a pair of jersey barriers someone left at the road's edge: cover along the track.
	Kit.Mesh(EMapMesh::RoundBale, FTransform(FRotator(0.f, 30.f, 0.f), OnGround(Kit, FVector2D(764.0, 768.0))), EMapCollision::Block, EMapCull::Prop);
	Kit.Mesh(EMapMesh::RoundBale, FTransform(FRotator(0.f, 112.f, 0.f), OnGround(Kit, FVector2D(766.2, 766.4))), EMapCollision::Block, EMapCull::Prop);
	BarrierRow(Kit, Scans, FVector2D(808.0, RoadYAt(808.0) + 6.5), FVector2D(814.5, RoadYAt(814.5) + 6.8), 307);
	using IronveilMapBarriers::FGap;
	// The water tower's pen: chain-link round its legs, the gate on the track's side.
	{
		const FVector2D Lo = TowerCenter - FVector2D(6.0, 6.0);
		const FVector2D Hi = TowerCenter + FVector2D(6.0, 6.0);
		Kit.BeginMerge(Buildings, TEXT("SL_TowerPen"));
		IronveilMapBarriers::Run(Kit, ERun::ChainLink, Lo, FVector2D(Hi.X, Lo.Y), {}, 309);
		IronveilMapBarriers::Run(Kit, ERun::ChainLink, FVector2D(Hi.X, Lo.Y), Hi, {}, 310);
		IronveilMapBarriers::Run(Kit, ERun::ChainLink, Hi, FVector2D(Lo.X, Hi.Y), {}, 311);
		IronveilMapBarriers::Run(Kit, ERun::ChainLink, FVector2D(Lo.X, Hi.Y), Lo, { FGap{ 7.0, 2.4 } }, 312);
		Kit.EndMerge();
		Kit.Mesh(EMapMesh::WaterDrum, FTransform(FRotator(0.f, 40.f, 0.f), OnGround(Kit, TowerCenter + FVector2D(-8.0, -3.0))), EMapCollision::Block, EMapCull::Prop);
		Kit.Mesh(EMapMesh::PalletStack, FTransform(FRotator(0.f, 8.f, 0.f), OnGround(Kit, TowerCenter + FVector2D(-8.5, 1.0))), EMapCollision::Block, EMapCull::Prop);
	}
	// The allotment: a greenhouse tunnel inside a board fence, its gate on the road's side.
	Kit.BeginMerge(Buildings, TEXT("SL_Allotment"));
	IronveilMapBarriers::Greenhouse(Kit, Allotment.GetCenter() + FVector2D(0.5, 1.0), 0.f, 313);
	IronveilMapBarriers::Run(Kit, ERun::BoardFence, Allotment.Min, FVector2D(Allotment.Max.X, Allotment.Min.Y), { FGap{ 7.5, 1.4 } }, 314, false, 0.05f);
	IronveilMapBarriers::Run(Kit, ERun::BoardFence, FVector2D(Allotment.Min.X, Allotment.Max.Y), Allotment.Min, {}, 315, false, 0.05f);
	IronveilMapBarriers::Run(Kit, ERun::BoardFence, Allotment.Max, FVector2D(Allotment.Min.X, Allotment.Max.Y), {}, 316, false, 0.05f);
	IronveilMapBarriers::GardenGate(Kit, Allotment.Min + FVector2D(6.84, 0.08), 8.f, 128.f, EMapSurface::BoardGrey);
	Kit.EndMerge();
	// The Quonset store behind the shop, its doors to the side road's end and the field, pallets and drums at its door.
	Kit.BeginMerge(Buildings, TEXT("SL_ArchHut"));
	IronveilMapBarriers::ArchHut(Kit, HutCenter, 0.f, 317);
	Kit.EndMerge();
	Kit.Mesh(EMapMesh::PalletStack, FTransform(FRotator(0.f, 33.f, 0.f), OnGround(Kit, HutCenter + FVector2D(-5.6, -8.4))), EMapCollision::Block, EMapCull::Prop);
	Kit.Mesh(EMapMesh::WaterDrum, FTransform(FRotator(0.f, 0.f, 0.f), OnGround(Kit, HutCenter + FVector2D(5.2, -8.0))), EMapCollision::Block, EMapCull::Prop);
	Kit.Mesh(EMapMesh::WaterDrum, FTransform(FRotator(0.f, 120.f, 0.f), OnGround(Kit, HutCenter + FVector2D(5.9, -7.3))), EMapCollision::Block, EMapCull::Prop);
	// The cottage across the road, facing the shop, in its own fenced garden.
	Kit.BeginMerge(Buildings, TEXT("SL_Cottage"));
	IronveilMapHouses::Build(Kit, EHouseDesign::Cottage, CottageCenter, YawFacing(FVector2D(0.0, 1.0)), ELootTier::Medium, 318, true);
	Kit.EndMerge();
	// The pasture south of the road: a gate in the hedgerow, a stand of round bales and pallets by the far gate, a
	// burnt-out car pushed off the road into the grass. Cover across the open ground between the road and the copses.
	Kit.BeginMerge(Buildings, TEXT("SL_HedgeGate"));
	// Out of the end of the hedge's bank to the gate's post.
	IronveilMapBarriers::Run(Kit, ERun::BoardFence, FVector2D(HedgeGateX - 9.6, HedgeY - 0.3), FVector2D(HedgeGateX - 2.0, HedgeY + 0.3), {}, 308);
	IronveilMapBarriers::FieldGate(Kit, FVector2D(HedgeGateX - 1.7, HedgeY + 0.3), 162.f, 330.f);
	Kit.EndMerge();
	// The hamlet's smaller buildings, before anything is strewn about, so the clutter and the trees go round them.
	IronveilMapHamlet::Build(Kit, Buildings, ShopCenter - FVector2D(0.0, ShopDepth / 200.0), ShopWidth / 200.0, [](double X) { return RoadYAt(X); });
	// And what farming left standing on the land round it.
	IronveilMapFarmland::Build(Kit, Buildings, Scans);
	IronveilMapPlotFences::Build(Kit, Buildings);
	// Round the bunker's apron, and on the land beside its strip.
	IronveilMapStripLand::Apron(Kit, Buildings, IronveilMapSlice::Bunker());
	IronveilMapStripLand::Fields(Kit, Buildings);
	for (int32 Bale = 0; Bale < 2; ++Bale)
	{
		const FVector2D At(719.0 + Bale * 1.9, 676.0);
		Kit.Mesh(EMapMesh::RoundBale, FTransform(FRotator(0.f, 90.f + Bale * 7.f, 0.f), OnGround(Kit, At)), EMapCollision::Block, EMapCull::Prop);
	}
	Kit.Mesh(EMapMesh::PalletStack, FTransform(FRotator(0.f, 27.f, 0.f), OnGround(Kit, FVector2D(726.5, 673.5))), EMapCollision::Block, EMapCull::Prop);
	{
		// Its own stream: the hamlet's trees keep their picks.
		FRandomStream Wheels(2043);
		Vehicle(Kit, Scans, Wheels, EMapScan::Wreck, IronveilMapPlots::WreckAt, IronveilMapPlots::WreckYaw);
		LayScan(Kit, Scans, EMapScan::Tyre, FVector2D(809.3, 698.6), 40.f, 1.f, -3.f);
	}
	Kit.Mesh(EMapMesh::RoundBale, FTransform(FRotator(0.f, 75.f, 0.f), OnGround(Kit, FVector2D(682.0, 664.0))), EMapCollision::Block, EMapCull::Prop);
	for (const FVector2D& Spot : { FVector2D(722.0, 676.0), IronveilMapPlots::WreckAt, FVector2D(682.0, 664.0) })
	{
		Kit.Reserve(Spot, FVector2D(4.0, 4.0), 0.f, 0.5);
	}
	// More cover over the pasture's open plots, so no run of bare stubble or plough is much over 20 m (slice review 7,
	// 2026-12-22): bales left in twos on the stubble, stones picked off the plough and heaped at its margins, a pile of
	// cordwood at the stubble's foot. Nothing on the plough itself (2026-12-24: no farmer leaves a boulder there).
	{
		// The last four in the middle of the eastern stubble, 13 to 25 m from each other and from the hedges round it: it was
		// crossed through standing wheat until the phone could not carry it (2026-12-25).
		const FVector2D Bales[] = { { 742.0, 663.0 }, { 743.9, 661.6 }, { 700.0, 677.5 }, { 671.0, 656.0 }, { 672.6, 654.4 }, { 822.0, 661.5 }, { 833.0, 671.5 }, { 834.8, 670.3 }, { 847.5, 659.5 } };
		for (int32 Bale = 0; Bale < UE_ARRAY_COUNT(Bales); ++Bale)
		{
			Kit.Mesh(EMapMesh::RoundBale, FTransform(FRotator(0.f, 25.f + Bale * 41.f, 0.f), OnGround(Kit, Bales[Bale])), EMapCollision::Block, EMapCull::Prop);
			Kit.Reserve(Bales[Bale], FVector2D(2.0, 2.0), 0.f, 0.5);
		}
		Cordwood(Kit, Scans, FVector2D(706.0, 648.5), 3.f);
		Kit.Reserve(FVector2D(706.0, 648.5), FVector2D(3.0, 2.0), 0.f, 0.5);
		// Their own stream: drawn from the hamlet's, they shifted every tree's pick after them (slice review 8,
		// 2026-12-22: the autumn trees by the houses came out green).
		FRandomStream Picks(2031);
		// A heap of field stones: the biggest in the middle, the rest leaning on it.
		auto Heap = [&](const FVector2D& Spot, float Biggest)
		{
			RockGroup(Kit, Scans, Picks, Spot, FieldBoulders, FieldStones, Biggest);
			Kit.Reserve(Spot, FVector2D(2.5, 2.5), 0.f, 0.5);
		};
		Heap(FVector2D(809.0, 652.5), 0.75f);
		Heap(FVector2D(768.5, 688.3), 0.65f);
	}

	IronveilMapBarriers::PowerLines(Kit);
	const TArray<FVector2D> Stores = Yards(Kit, Scans);
	WorkVehicles(Kit, Scans, Apron);
	FarmCover(Kit, Scans);
	EdgeClutter(Kit, Scans, Random);
	Trees(Kit);
	FarTrees(Kit);
	Skyline(Kit);
	Undergrowth(Kit, Scans);
	PlotCrops(Kit);
	TreeRoots(Kit);
	WallGrowth(Kit, Scans, Stores, Random);
	OpenCover(Kit, Scans);
	StripCover(Kit, Scans);
	MeadowScrub(Kit, Scans);
	UnderTheFlight(Kit, Scans);
	IronveilMapBunker::Bushes(Kit, Scans, IronveilMapSlice::Bunker());
	YardStores(Kit, Scans);
	LandRoutes(Kit);
	EdgeWalls(Kit);

	const FName Tag(TEXT("FFA"));
	for (const FVector2D& Spot : Spawns)
	{
		if (Kit.IsFree(Spot, 1.0))
		{
			Kit.Spawn(OnGround(Kit, Spot), ViewYaw(IronveilMapSlice::Center - Spot), Tag);
		}
	}
}

TArray<FIronveilMapPlace> IronveilMapSlice::Places()
{
	struct FNamed
	{
		const TCHAR* Name;
		FVector2D At;
		/** How far round it a player is still said to be there (m). */
		float Reach;
		/** The places a player goes to first, named larger on the full map. */
		bool bMain = false;
	};
	const FNamed Named[] = {
		{ TEXT("Stores"), { 761.0, 731.0 }, 16.f, true },
		{ TEXT("Farmhouse"), { 724.5, 730.5 }, 20.f, true },
		{ TEXT("Barn"), { 798.0, 739.0 }, 22.f },
		{ TEXT("Water Tower"), { 816.0, 787.0 }, 20.f },
		{ TEXT("Cottage"), { 789.0, 695.5 }, 18.f },
		{ TEXT("High Field"), { 680.0, 786.0 }, 36.f },
		{ TEXT("Long Field"), { 708.0, 667.0 }, 40.f },
		// Of the woods (Woodland) the deep one, and the two copses that are stops on the way round: north and south.
		{ TEXT("High Wood"), { 848.0, 850.0 }, 50.f, true },
		{ TEXT("Top Copse"), { 717.0, 877.0 }, 22.f },
		{ TEXT("Gate Copse"), { 767.0, 621.0 }, 22.f },
		// Before its gate.
		{ TEXT("Harrow Bunker"), { 710.0, 584.0 }, 48.f, true },
	};
	TArray<FIronveilMapPlace> Out;
	for (const FNamed& Part : Named)
	{
		FIronveilMapPlace& Place = Out.AddDefaulted_GetRef();
		Place.Name = FText::FromString(Part.Name);
		Place.Location = FIronveilMapGeography::ToWorld2D(Part.At);
		Place.Radius = Part.Reach * 100.f;
		Place.bMajor = Part.bMain;
	}
	return Out;
}

FVector2D IronveilMapSlice::StartSpot()
{
	return FVector2D(700.0, 709.0);
}

float IronveilMapSlice::StartYaw()
{
	// Looking east along the country road towards the junction (world yaw 90 is map east).
	return 90.f;
}
