#include "IronveilMapSlice.h"

#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapBarriers.h"
#include "IronveilMapFoliage.h"
#include "IronveilMapHouseParts.h"
#include "IronveilMapHouses.h"
#include "IronveilMapKit.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMapPhotos.h"
#include "IronveilMapProps.h"
#include "IronveilMeshBuilder.h"

#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Misc/Paths.h"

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
		// Three swells out in the open, about 2 m high and 25 m across, well clear of the roads and the buildings (slice
		// review 11, 2026-12-22: the ground read flat everywhere; at 1 m and 15 m across they showed in no view, round 12).
		for (const FVector3d& Mound : { FVector3d(676.0, 742.0, 200.0), FVector3d(838.0, 747.0, 170.0), FVector3d(868.0, 699.0, 220.0) })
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
	/** The shed at the fallow plot's corner, by the path out of the farm's back gate. */
	const FVector2D ShedCenter(709.5, 766.0);
	/** The fallow plot north-west of the farm: last year's stubble gone to straw and weeds, earth showing through. */
	const FBox2D FallowPlot(FVector2D(656.0, 760.0), FVector2D(704.0, 812.0));
	/** The cottage across the country road from the shop, facing it, its garden running back to the hedgerow. */
	const FVector2D CottageCenter(790.0, 704.0);
	/** The line of the cottage's picket fence across the front of its garden (map y): 4 m in front of the house. */
	constexpr double CottageGardenFront = 709.25;
	/** The pasture south of the country road: its hedgerow 24 m off the road, the gate in it, the tree belt beyond. */
	constexpr double HedgeY = 690.5;
	constexpr double HedgeGateX = 760.0;
	constexpr double BeltY = 638.0;
	/** Spawn points round the hamlet, in the open: by the roads, the yards and the fields; trees keep clear of them. */
	const FVector2D Spawns[] = { { 700.0, 721.0 }, { 790.0, 728.0 }, { 767.0, 704.0 }, { 728.0, 700.0 }, { 776.0, 763.0 }, { 704.0, 760.0 }, { 820.0, 742.0 },
		{ 684.0, 734.0 } };

	/** The country road's line (map y) at X, between its corners (the rounding at each corner is left out). */
	double RoadYAt(double X)
	{
		const FVector2D Corners[] = { { 470.0, 686.0 }, { 625.0, 706.0 }, { 745.0, RoadY }, { 875.0, 723.0 }, { 1030.0, 778.0 } };
		for (int32 Index = 1; Index < UE_ARRAY_COUNT(Corners); ++Index)
		{
			if (X <= Corners[Index].X)
			{
				const double T = (X - Corners[Index - 1].X) / (Corners[Index].X - Corners[Index - 1].X);
				return FMath::Lerp(Corners[Index - 1].Y, Corners[Index].Y, FMath::Clamp(T, 0.0, 1.0));
			}
		}
		return Corners[UE_ARRAY_COUNT(Corners) - 1].Y;
	}

	/**
	 * The pasture's three plots between the hedgerow and the belt, either side of the farm track down from the hedge gate:
	 * stubble west of it (the bales stand on it), ploughed earth east of it, and stubble again past the ploughed plot with
	 * a band of standing crop not yet cut, the pasture's one tall cover. Grass margins a few metres wide between them.
	 */
	const FBox2D StubblePlot(FVector2D(662.0, 645.0), FVector2D(756.0, 685.5));
	const FBox2D PloughedPlot(FVector2D(764.0, 645.0), FVector2D(806.0, 685.5));
	const FBox2D EastPlot(FVector2D(812.0, 645.0), FVector2D(862.0, 685.5));
	const FBox2D CropBand(FVector2D(816.0, 664.0), FVector2D(850.0, 678.0));
	/** The board fence along the farm track's east side, from the junction's corner up towards the wood edge. */
	const FVector2D FieldFenceA(SideRoadX + 7.0, SideRoadEnd + 8.0);
	const FVector2D FieldFenceB(786.0, 789.0);

	/** How far a point lies inside the wood edge up the valley side (metres; below 0 out in the open), its line wavering. */
	double WoodDepth(const FVector2D& At)
	{
		const double Along = FVector2D::DotProduct(At - IronveilMapSlice::Center, Uphill);
		return Along - (70.0 + 30.0 * (Noise(At / 40.0, 11) - 0.5));
	}

	/** How far a point lies inside the tree belt across the pasture's far side (metres from its front; below 0 short of it). */
	double BeltDepth(const FVector2D& At)
	{
		return BeltY + 6.0 * (Noise(At / 30.0, 13) - 0.5) - At.Y;
	}

	/** 1 inside a plot, its edge feathered over about a metre and wavering, so no field edge is ruled. */
	double PlotWeight(const FVector2D& P, const FBox2D& Plot)
	{
		const FVector2D Half = Plot.GetExtent();
		const FVector2D From = P - Plot.GetCenter();
		const double Outside = FMath::Max(FMath::Abs(From.X) - Half.X, FMath::Abs(From.Y) - Half.Y) + 1.2 * (Noise(P / 6.0, 31) - 0.5);
		return 1.0 - FMath::SmoothStep(-0.5, 0.8, Outside);
	}

	/**
	 * The field east of the farm track, cut to stubble: from 3 m off its board fence to short of the hut's yard, the
	 * water tower's pen and the wood edge.
	 */
	double EastFieldWeight(const FVector2D& P)
	{
		const FVector2D Along = (FieldFenceB - FieldFenceA).GetSafeNormal();
		const double OffFence = FVector2D::DotProduct(P - FieldFenceA, FVector2D(Along.Y, -Along.X));
		const double Inside = FMath::Min(FMath::Min(OffFence - 3.0, P.Y - 761.0), FMath::Min(TowerCenter.X - 9.0 - P.X, -WoodDepth(P) - 6.0));
		return FMath::SmoothStep(-0.5, 0.8, Inside + 1.2 * (Noise(P / 6.0, 32) - 0.5));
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
			{ FieldFenceA, FieldFenceB }, { Lo, { Hi.X, Lo.Y } }, { { Hi.X, Lo.Y }, Hi }, { Hi, { Lo.X, Hi.Y } }, { { Lo.X, Hi.Y }, Lo } };
		for (const auto& Run : Runs)
		{
			Near = FMath::Min(Near, SegmentGap(P, Run[0], Run[1]));
		}
		return Near;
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
		return FMath::Max3(1.0 - FMath::SmoothStep(0.8, 2.0, BuildingGap(P)), 0.6 * (1.0 - FMath::SmoothStep(0.3, 0.9, FenceGap(P))),
			0.35 * (1.0 - FMath::SmoothStep(0.3, 1.2, ShelterGap(P))));
	}

	double PathWear(const FVector2D& P);
	double DriveWear(const FVector2D& P);

	/**
	 * Long grass and weeds where neither feet nor the plough reach (slice review 4, 2026-12-22: tufts sprinkled evenly
	 * over the fields read as generated): a band just beyond the trodden foot of every wall and fence, and the margins
	 * round the plots, broken into lengths with gaps; none on the worn paths, the barn's drive or its forecourt (slice
	 * review 7, 2026-12-22: a band of it stood across the barn's doors).
	 */
	double EdgeGrass(const FVector2D& P)
	{
		const double Gap = FMath::Min(BuildingGap(P), ShelterGap(P));
		const double Fence = FenceGap(P);
		double Grass = FMath::Max(FMath::SmoothStep(1.2, 2.2, Gap) * (1.0 - FMath::SmoothStep(3.5, 6.0, Gap)),
			FMath::SmoothStep(0.5, 1.0, Fence) * (1.0 - FMath::SmoothStep(2.5, 4.5, Fence)));
		for (const FBox2D& Plot : { StubblePlot, PloughedPlot, EastPlot, FallowPlot })
		{
			const FVector2D Half = Plot.GetExtent();
			const FVector2D From = P - Plot.GetCenter();
			const double Outside = FMath::Max(FMath::Abs(From.X) - Half.X, FMath::Abs(From.Y) - Half.Y);
			Grass = FMath::Max(Grass, FMath::SmoothStep(-1.5, 0.5, Outside) * (1.0 - FMath::SmoothStep(2.5, 4.5, Outside)));
		}
		Grass *= FMath::SmoothStep(0.3, 0.55, Noise(P / 7.0, 27));
		Grass *= 1.0 - FMath::SmoothStep(0.1, 0.35, FMath::Max(PathWear(P), DriveWear(P)));
		// Weeds gone to seed over about 40% of the fallow plot.
		return FMath::Max(Grass, PlotWeight(P, FallowPlot) * FMath::SmoothStep(0.5, 0.6, Noise(P / 5.0, 28)));
	}

	/**
	 * The ways people walk, worn into the grass a metre wide: the farmyard from its side gate to the lean-to, the shop's
	 * back door to the hut, the hut's far door to the bales, and the farm's back gate past the shed to the fallow plot.
	 */
	double PathWear(const FVector2D& P)
	{
		const FVector2D Paths[][2] = { { { 740.0, 744.5 }, { 733.0, 746.8 } }, { { 733.0, 746.8 }, { 726.0, 748.3 } }, { { 762.0, 737.0 }, { 772.5, 743.6 } },
			{ { 773.0, 756.5 }, { 766.0, 765.5 } }, { { 727.0, 752.5 }, { 724.5, 762.0 } }, { { 724.5, 762.0 }, { 713.0, 769.0 } }, { { 713.0, 769.0 }, { 704.0, 772.0 } } };
		double Near = 1.0e6;
		for (const auto& Path : Paths)
		{
			Near = FMath::Min(Near, SegmentGap(P, Path[0], Path[1]));
		}
		return 1.0 - FMath::SmoothStep(0.45, 0.9, Near);
	}

	/**
	 * The pickup's drive off the country road to the barn's roller door: two wheel ruts 0.4 m wide and 1.7 m apart worn
	 * to bare earth all along, the strip between them part worn, the ruts flaring out over the last 4 m to the road where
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
		const double Rut = 1.0 - FMath::SmoothStep(0.2 + 0.3 * Flare, 0.35 + 0.5 * Flare, FMath::Abs(Off - Half));
		const double Strip = 0.3 * (1.0 - FMath::SmoothStep(Half - 0.3, Half - 0.1, Off));
		// Across the barn's whole front, only its edge wandering: deep enough that no cell of the cover grid (3.125 m) with
		// long grass lies on it, as one did when it was 6 m deep and the noise thinned its middle too (slice reviews 7 and
		// 8, 2026-12-22: a band of long grass still stood across the doors).
		const FVector2D Reach = (P - FVector2D(BarnCenter.X + 0.5, Door - 4.5)).GetAbs() - FVector2D(8.5, 4.5);
		const double Outside = FVector2D(FMath::Max(Reach.X, 0.0), FMath::Max(Reach.Y, 0.0)).Size() + FMath::Min(FMath::Max(Reach.X, Reach.Y), 0.0);
		const double Ragged = 1.6 * (Noise(P / 2.2, 43) - 0.5);
		const double Forecourt = 0.9 * (1.0 - FMath::SmoothStep(-0.6, 0.9, Outside + Ragged));
		return FMath::Max(FMath::Max(Rut, Strip) * Along, Forecourt);
	}

	/** How far P lies inside the crop band's edges (metres; below 0 outside it). */
	double CropDepth(const FVector2D& P)
	{
		return FMath::Min(FMath::Min(P.X - CropBand.Min.X, CropBand.Max.X - P.X), FMath::Min(P.Y - CropBand.Min.Y, CropBand.Max.Y - P.Y));
	}

	/**
	 * The standing crop: the uncut band in the east plot, its stools close from its edges in over the crop body's sloping
	 * side to its top (CropBody), and half as close past that, where they only stand out of the body's top.
	 */
	double Crop(const FVector2D& P)
	{
		return PlotWeight(P, CropBand) * FMath::Lerp(1.0, 0.5, FMath::SmoothStep(3.3, 4.3, CropDepth(P)));
	}

	/**
	 * The crop body's top edge, inset from the band's edges, and the run of its sides beyond that (metres): steep, so a
	 * side stands as a wall of painted stalks (Round 8; at 1.5 m, smooth, it had to be low not to read as a bank).
	 */
	constexpr double CropBodyInset = 1.8;
	constexpr double CropBodySlope = 0.6;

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
	 * The woods' glades, 0 to 1: patches 3 to 8 m across over about 15% of the floor where light gets in and grass grows
	 * on the litter (vegetation review 10, 2026-12-22: the grass patches came from the material's 4 m noise and lay in a
	 * grid of cobbles), their edges ragged by a finer, turned read (slice review 10: one read made a lawn 10 m across with
	 * one smooth edge). Read by both the wear and the litter, so a glade is grass, not grass under leaves.
	 */
	double Glade(const FVector2D& P)
	{
		return FMath::SmoothStep(0.62, 0.7, 0.65 * Noise(P / 6.5, 46) + 0.35 * Noise(Turned(P, 31.0) / 2.2, 47));
	}

	/**
	 * How far in from a wood's or a field belt's edge, the edge wandering up to 4 m either way: in lobes 6 to 12 m long,
	 * ragged at a metre or two (slice review 10; review 11, 2026-12-22: at a metre and a half it still read as a straight
	 * line from the ground).
	 */
	double RaggedDepth(double Depth, const FVector2D& P)
	{
		return Depth + 3.0 * (Noise(P / 3.5, 48) - 0.5) + 5.0 * (Noise(Turned(P, 19.0) / 12.0, 49) - 0.5);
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
		// Strong enough that the ground texture's threshold (M_BD_TerrainDetail) shows earth at every foot and along every
		// path, broken only at its edges (slice review 4, 2026-12-22: at 0.65 and 0.55 they came out a faint tint).
		const double Fine = 0.8 + 0.2 * Noise(P / 1.5, 25);
		Dirt = FMath::Max(Dirt, FootWear(P) * 0.9 * Fine);
		Dirt = FMath::Max(Dirt, PathWear(P) * 0.8 * Fine);
		Dirt = FMath::Max(Dirt, DriveWear(P));
		// The woods' floor, needles and leaf litter over bare earth under the crowns, broken by grass in patches a few
		// metres across where the canopy lets light in; deep in, where the trees thin out, it is meadow again (slice
		// review 8, 2026-12-22: mown lawn between the trunks).
		auto Floor = [](double Depth)
		{
			return FMath::SmoothStep(-3.0, 3.0, Depth) * (0.74 - 0.1 * FMath::SmoothStep(4.0, 12.0, Depth)) * (1.0 - FMath::SmoothStep(70.0, 90.0, Depth));
		};
		const double Belt = BeltDepth(P) < 37.0 ? Floor(RaggedDepth(BeltDepth(P), P)) : 0.0;
		// Mostly floor, the grass kept to the lighter glades (slice review 9, 2026-12-22: lawn patches all through the woods).
		Dirt = FMath::Max(Dirt, FMath::Max(Floor(RaggedDepth(WoodDepth(P), P)), Belt) * (0.82 + 0.4 * Noise(P / 6.0, 24)) * (1.0 - 0.5 * Glade(P)));
		// The fallow plot: earth through the straw in rounded patches a few metres across, the noise read turned and in three
		// octaves (slice review 6, 2026-12-22: two square-on octaves drew worm-like rows from the air).
		const double Fallow = PlotWeight(P, FallowPlot);
		const FVector2D Across = Turned(P, 37.0);
		const double Patches = 0.5 * Noise(Across / 7.0, 26) + 0.3 * Noise(Turned(P, -23.0) / 3.1, 29) + 0.2 * Noise(Across / 1.4, 30);
		Dirt = FMath::Max(Dirt, Fallow * 0.9 * FMath::SmoothStep(0.5, 0.62, Patches));
		// The ploughed plot.
		Dirt = FMath::Max(Dirt, 0.9 * PlotWeight(P, PloughedPlot));
		const double Field = FMath::Max(FMath::Max3(PlotWeight(P, StubblePlot), PlotWeight(P, EastPlot), EastFieldWeight(P)), 0.85 * Fallow);
		return FLinearColor(static_cast<float>(Dirt), 0.f, 0.f, static_cast<float>(Field));
	}

	/**
	 * How much of the woods' bare floor (Wear) is fallen leaves rather than earth: nearly all of it under the crowns,
	 * thinning in patches a couple of metres across where the earth shows through, and none on the trodden paths and
	 * the log track (slice review 9, 2026-12-22: the wood floor read as bare brown earth).
	 */
	double Litter(const FVector2D& P)
	{
		auto Under = [](double Depth) { return FMath::SmoothStep(-3.0, 2.0, Depth) * (1.0 - FMath::SmoothStep(70.0, 90.0, Depth)); };
		const double Belt = BeltDepth(P) < 37.0 ? Under(RaggedDepth(BeltDepth(P), P)) : 0.0;
		const double Floor = FMath::Max(Under(RaggedDepth(WoodDepth(P), P)), Belt);
		const double Patches = FMath::SmoothStep(0.3, 0.5, 0.7 * Noise(P / 2.5, 44) + 0.3 * Noise(P / 0.9, 45));
		return Floor * (0.45 + 0.55 * Patches) * (1.0 - 0.85 * Glade(P)) * (1.0 - FMath::SmoothStep(0.15, 0.45, FMath::Max(PathWear(P), DriveWear(P))));
	}

	/**
	 * A band of long straw grass where no mower reaches, From to To, lying to the side Out from Near metres out (slice
	 * review 11, 2026-12-22; vegetation review 12: strips out in the mown verge read as planted).
	 */
	struct FStrawBand
	{
		FVector2D From;
		FVector2D To;
		FVector2D Out;
		double Near;
		int32 Seed;
	};

	/** The field side of the board fence up the farm track (the field lies east of it). */
	const FVector2D FieldEast = FVector2D(FieldFenceB.Y - FieldFenceA.Y, FieldFenceA.X - FieldFenceB.X).GetSafeNormal();

	/**
	 * The straw bands: the hedgerow's road side either side of the pasture gate, and the field side of the board fence
	 * past the bales by its gate.
	 */
	const FStrawBand StrawBands[] = { { { 648.0, HedgeY }, { 704.0, HedgeY }, { 0.0, 1.0 }, 2.0, 70 }, { { 806.0, HedgeY }, { 862.0, HedgeY }, { 0.0, 1.0 }, 2.0, 73 },
		{ FieldFenceA + (FieldFenceB - FieldFenceA) * 0.38, FieldFenceA + (FieldFenceB - FieldFenceA) * 0.72, FieldEast, 0.5, 76 } };

	/**
	 * How much of a straw stand covers P (0 to 1), and in OutBody how full the stand is there (its clumps' height share).
	 * A 4 m read along each band breaks it into stands 2 to 5 m long with gaps; two more vary its width (0.6 to 2.5 m)
	 * and wander it 0.8 m in and out; each band thins out over its last 4 m.
	 */
	double StrawStand(const FVector2D& P, double* OutBody = nullptr)
	{
		double Best = 0.0;
		double BestBody = 0.0;
		for (const FStrawBand& Band : StrawBands)
		{
			const FVector2D Run = Band.To - Band.From;
			const double Length = Run.Size();
			const FVector2D Along = Run / Length;
			const FVector2D Rel = P - Band.From;
			const double T = FVector2D::DotProduct(Rel, Along);
			if (T < 0.0 || T > Length)
			{
				continue;
			}
			const double Body = FMath::SmoothStep(0.42, 0.56, Noise(FVector2D(T / 4.0, 1.5 + Band.Seed), Band.Seed)) * FMath::SmoothStep(0.0, 4.0, FMath::Min(T, Length - T));
			if (Body <= 0.0)
			{
				continue;
			}
			const double Inner = Band.Near + 1.6 * (Noise(FVector2D(T / 5.0, 0.5 + Band.Seed), Band.Seed + 2) - 0.5);
			const double Wide = (0.6 + 1.9 * Noise(FVector2D(T / 4.0, 3.5 + Band.Seed), Band.Seed + 1)) * Body;
			const double From = FVector2D::DotProduct(Rel, Band.Out) - Inner;
			const double Inside = FMath::SmoothStep(-0.3, 0.2, From) * (1.0 - FMath::SmoothStep(Wide - 0.2, Wide + 0.3, From));
			if (Inside > Best)
			{
				Best = Inside;
				BestBody = Body;
			}
		}
		if (OutBody)
		{
			*OutBody = BestBody;
		}
		return Best;
	}

	/** The cottage's front garden, inside its picket fence and round the house. */
	const FBox2D CottageGarden(FVector2D(783.5, 696.0), FVector2D(796.5, CottageGardenFront + 0.25));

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
		double Mown = 0.0;
		for (const FBox2D& Yard : { FarmPlot, CottageGarden, Allotment })
		{
			const FVector2D From = (P - Yard.GetCenter()).GetAbs() - Yard.GetExtent();
			Mown = FMath::Max(Mown, 1.0 - FMath::SmoothStep(-1.5, 0.5, FMath::Max(From.X, From.Y)));
		}
		// The straw stands' ground turns straw with them.
		return FMath::Max(Rank * (1.0 - Mown), StrawStand(P));
	}

	/**
	 * The country road's line run on past both its ends (map y at X): where it goes out of sight over the first hills,
	 * a cut through the far woods keeps its way open.
	 */
	double RoadLineAt(double X)
	{
		if (X < 470.0)
		{
			return 686.0 + (X - 470.0) * (20.0 / 155.0);
		}
		if (X > 1030.0)
		{
			return 778.0 + (X - 1030.0) * (55.0 / 155.0);
		}
		return RoadYAt(X);
	}

	/**
	 * The woods past the playable square (0 to 1): blocks of forest a few hundred metres across over the hills, with
	 * open fields between and thicker toward the skyline; the wood up the valley side and the belt beyond the pasture
	 * running on into them; a cut along the country road. They begin where the planted trees thin out (about 290 m from
	 * the hamlet), so the hills that close every view are wooded rather than bare (slice review 11, 2026-12-22: beyond
	 * the wood the land was an empty olive plain up to a bare ridge).
	 */
	double FarForest(const FVector2D& P)
	{
		const double Out = FVector2D::Distance(P, IronveilMapSlice::Center);
		const double Blocks = 0.7 * Noise(P / 160.0, 60) + 0.3 * Noise(Turned(P, 33.0) / 55.0, 61);
		double Forest = FMath::SmoothStep(0.4, 0.5, Blocks);
		// Fields 80 to 200 m across cleared in the forest, so the skyline is woods and open land rather than one wall of
		// trees (round 12, 2026-12-22).
		Forest *= 1.0 - FMath::SmoothStep(0.6, 0.68, Noise(Turned(P, 61.0) / 110.0, 62));
		Forest = FMath::Max(Forest, FMath::SmoothStep(-10.0, 10.0, WoodDepth(P)));
		Forest = FMath::Max(Forest, FMath::SmoothStep(-6.0, 4.0, BeltDepth(P)) * (1.0 - FMath::SmoothStep(30.0, 50.0, BeltDepth(P))));
		const double Cut = FMath::Abs(P.Y - RoadLineAt(P.X));
		return Forest * FMath::SmoothStep(280.0, 340.0, Out) * FMath::SmoothStep(9.0, 14.0, Cut);
	}

	/** The terrain's extra data (FFlatGround::Data): the grass's roughness, and the far woods' canopy under their cards. */
	FVector2D GroundData(const FVector2D& P)
	{
		const double Out = FVector2D::Distance(P, IronveilMapSlice::Center);
		return FVector2D(Rough(P), FarForest(P) * FMath::SmoothStep(300.0, 360.0, Out));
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

	/** The width (cm) of the crop's side painting across, and of its painting from above, each way. */
	constexpr float StalksTileCm = 75.f;
	constexpr float HeadsTileCm = 60.f;

	/**
	 * M_SL_CropBody: the crop body painted as standing wheat (Tools/BuildSliceTextures.py; vegetation review, Round 7,
	 * 2026-12-22: a plain fill read as a flat plane between the stalks). Its sides wear the crop seen from the side, its
	 * foot at V 1 and the ears at V 0, U along the band; its top the ears seen from above, laid by the world's XY; the
	 * vertex alpha blends from one to the other (1 on the top), and the vertex red, at half, shades each vertex apart.
	 * Seen from the air (vegetation and slice reviews 8, 2026-12-22: a pale cushion with a bright rim, read as a straw
	 * mat): past about 30 m the top's painting covers the sides as well, so no rim of side-on ears rings it; looked down
	 * on, it darkens toward a deep ochre, as a crop does when the eye sees down between the ears into their shade; and
	 * it varies in broad patches about 12 m across, as a field ripens unevenly.
	 */
	UMaterialInterface* CropBodyMaterial(UTexture2D* Stalks, UTexture2D* Heads)
	{
		UMaterial* const Material = Stalks && Heads ? IronveilMapMaterials::New(SliceArt, TEXT("M_SL_CropBody")) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		FIronveilMaterialGraph Graph(*Material);
		const FIronveilMaterialPin World = Graph.WorldPosition();
		const FIronveilMaterialPin XY = Graph.Mask(World, true, true);
		const FIronveilMaterialPin Side = Graph.Texture(Stalks, Graph.TexCoord(0));
		const FIronveilMaterialPin Top = Graph.Texture(Heads, Graph.Div(XY, Graph.Scalar(HeadsTileCm)));
		const FIronveilMaterialPin Vertex = Graph.VertexColor();
		const FIronveilMaterialPin Range = Graph.Distance(Graph.CameraPosition(), World);
		const FIronveilMaterialPin Far = Graph.Saturate(Graph.Div(Graph.Sub(Range, Graph.Scalar(2000.f)), Graph.Scalar(2000.f)));
		const FIronveilMaterialPin Painting = Graph.Lerp(Side, Top, Graph.Max(FIronveilMaterialPin{ Vertex.Expression, 4 }, Far));
		// How steeply the eye looks down on the pixel: 0 along the ground, 1 straight down.
		const FIronveilMaterialPin Below = Graph.Mul(Graph.Mask(Graph.CameraRelativePosition(), false, false, true), Graph.Scalar(-1.f));
		const FIronveilMaterialPin Down = Graph.Saturate(Graph.Div(Below, Graph.Max(Range, Graph.Scalar(1.f))));
		const FIronveilMaterialPin Steep = Graph.Saturate(Graph.Div(Graph.Sub(Down, Graph.Scalar(0.12f)), Graph.Scalar(0.38f)));
		FIronveilMaterialPin Tone = Graph.Lerp(Graph.Color(FLinearColor::White), Graph.Color(FLinearColor(0.8f, 0.74f, 0.58f)), Steep);
		const FString MacroPath = IronveilMapArt::ArtRoot / TEXT("T_BD_Macro.T_BD_Macro");
		if (UTexture2D* const Macro = LoadObject<UTexture2D>(nullptr, *MacroPath))
		{
			const FIronveilMaterialPin Ripening = { Graph.Texture(Macro, Graph.Div(XY, Graph.Scalar(4800.f))).Expression, 1 };
			Tone = Graph.Mul(Tone, Graph.Lerp(Graph.Color(FLinearColor(0.8f, 0.78f, 0.74f)), Graph.Color(FLinearColor(1.12f, 1.1f, 1.f)), Ripening));
		}
		const FIronveilMaterialPin Shading = Graph.Mul(FIronveilMaterialPin{ Vertex.Expression, 1 }, Graph.Scalar(2.f));
		Graph.Output(Graph.Mul(Graph.Mul(Painting, Shading), Tone), MP_BaseColor);
		Graph.Output(Graph.Scalar(0.85f), MP_Roughness);
		return IronveilMapMaterials::Finish(Material, Graph);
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
		Spec.FloorLook = EMapSurface::Terrazzo;
		Spec.Interior = EMapSurface::PlasterWhite;
		Spec.Fittings = FBuildingSpec::EFittings::Pendant;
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
		Spec.Frontage = FBuildingSpec::EFrontage::Landing;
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
		Spec.Interior = EMapSurface::PlasterWhite;
		Spec.Fittings = FBuildingSpec::EFittings::Pendant;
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

		// The farm's car, in from the side road's gate and left in the yard: cover and a sign someone lives here (slice
		// review 8, 2026-12-22: empty yards).
		{
			const FVector2D Parked(735.0, 732.5);
			if (Kit.IsFree(Parked, 1.0))
			{
				Kit.Mesh(EMapMesh::Hatchback, FTransform(FRotator(0.f, 4.f, 0.f), OnGround(Kit, Parked)), EMapCollision::Block, EMapCull::Prop, Kit.Art.Surface(EMapSurface::CarSilver));
				Kit.Reserve(Parked, FVector2D(2.2, 1.0), 4.f, 0.5);
			}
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

		using IronveilMapBarriers::ERun;
		using IronveilMapBarriers::FGap;
		const FVector2D SW = FarmPlot.Min;
		const FVector2D NE = FarmPlot.Max;
		const FVector2D SE(NE.X, SW.Y);
		const FVector2D NW(SW.X, NE.Y);
		// The garden wall on the roads' sides: a gate in front of the door, a wide one for the pickup off the side road.
		IronveilMapBarriers::Run(Kit, ERun::GardenWall, SW, SE, { FGap{ FarmhouseCenter.X - SW.X, 1.6 } }, 301);
		IronveilMapBarriers::Run(Kit, ERun::GardenWall, SE, NE, { FGap{ 22.0, 3.6 } }, 302);
		// Board fences behind, the odd board gone.
		IronveilMapBarriers::Run(Kit, ERun::BoardFence, SW, NW, {}, 303, false, 0.05f);
		IronveilMapBarriers::Run(Kit, ERun::BoardFence, NW, NE, { FGap{ 727.0 - NW.X, 3.0 } }, 304, false, 0.05f);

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
	 * door and beside it the closed roller door the pickup backs up to.
	 */
	void Barn(FIronveilMapKit& Kit)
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
		Spec.FloorLook = EMapSurface::Concrete;
		Spec.Interior = EMapSurface::CladTeal;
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
		// Mud splashed up its foot, and the concrete apron the pickup stands on in front of it, a hand's breadth proud of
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
	}

	/** A board shed with a rusty tin roof, shut (not enterable): the fallow plot's tools. */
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
		Spec.bBackDoor = false;
		Spec.LootSpotsPerFloor = 0;
		Spec.MapColor = FLinearColor(0.5f, 0.48f, 0.44f);
		Building(Kit, Spec);
	}

	/**
	 * The standing crop's body: one mesh following the ground, its top 0.67 to 0.83 m up and rolling on a 6 m noise, its
	 * sides falling steeply over CropBodySlope to the ground, painted as wheat (CropBodyMaterial): the stalks from
	 * its foot up its sides to the ears, the ears from above over its top. Lit flat (every normal straight up) so it
	 * never shades as a curved solid (vegetation review, Round 7, 2026-12-22: a first body, steep and smooth, read as a
	 * hump; a dark one, as a pit), and drawn as far as props are, so the band still stands as crop from the air past the
	 * stools' 50 m, casting its own shadow there (vegetation and slice reviews 8, 2026-12-22: from the air it floated, no
	 * shadow at its foot, and its side away from the sun was lit as brightly as its top). Its outline rounded a metre at
	 * the corners, as a combine leaves them, and wandering half a metre, so no straight edge shows. It stands
	 * CropBodyInset in from the band's edges, behind the close edge stools, and the thinned stools inside stand out of
	 * its top, so the band reads as a dense crop at a fraction of the triangles (slice and vegetation reviews 7,
	 * 2026-12-22: 2 m boxes of straw read as a hay block). Walked and shot through, as the stools are.
	 */
	void CropBody(FIronveilMapKit& Kit)
	{
		UMaterialInterface* const Material =
			CropBodyMaterial(Painted(TEXT("wheat_stalks.png"), TEXT("T_SL_WheatStalks"), 512), Painted(TEXT("wheat_heads.png"), TEXT("T_SL_WheatHeads"), 256));
		if (!Material)
		{
			return;
		}
		const FBox2D Core(CropBand.Min + FVector2D(CropBodyInset, CropBodyInset), CropBand.Max - FVector2D(CropBodyInset, CropBodyInset));
		// Wide enough that the outline's wander (half a metre out) still comes down to the ground inside the mesh.
		const FBox2D Outer = Core.ExpandBy(CropBodySlope + 0.6);
		// Grid lines 0.25 m apart through its outer 3 m, fine enough that the steep sides follow the wandering outline
		// without steps, and a metre apart over the top between, which only rolls on a 6 m noise (vegetation review 8,
		// 2026-12-22: at 0.25 m throughout it came to about 13k triangles, most of them on the flat top).
		auto Lines = [](double Min, double Max)
		{
			constexpr double Fine = 0.25;
			constexpr int32 FineSteps = 12;
			const double InnerMin = Min + Fine * FineSteps;
			const double InnerMax = Max - Fine * FineSteps;
			TArray<double> Out;
			for (int32 Step = 0; Step < FineSteps; ++Step)
			{
				Out.Add(Min + Fine * Step);
			}
			const int32 CoarseSteps = FMath::Max(1, FMath::RoundToInt(InnerMax - InnerMin));
			for (int32 Step = 0; Step < CoarseSteps; ++Step)
			{
				Out.Add(FMath::Lerp(InnerMin, InnerMax, static_cast<double>(Step) / CoarseSteps));
			}
			for (int32 Step = 0; Step < FineSteps; ++Step)
			{
				Out.Add(InnerMax + Fine * Step);
			}
			Out.Add(Max);
			return Out;
		};
		const TArray<double> Xs = Lines(Outer.Min.X, Outer.Max.X);
		const TArray<double> Ys = Lines(Outer.Min.Y, Outer.Max.Y);
		const int32 Columns = Xs.Num() - 1;
		const int32 Rows = Ys.Num() - 1;
		const FVector BodyOrigin = OnGround(Kit, Outer.GetCenter());
		FRandomStream Random(2027);
		TArray<FVector3f> Points;
		TArray<float> Rise;
		Points.Reserve((Columns + 1) * (Rows + 1));
		Rise.Reserve((Columns + 1) * (Rows + 1));
		for (int32 Row = 0; Row <= Rows; ++Row)
		{
			for (int32 Column = 0; Column <= Columns; ++Column)
			{
				const FVector2D Map(Xs[Column], Ys[Row]);
				// How far inside the core's outline (a rectangle rounded a metre at its corners, wandering by the noise).
				constexpr double Round = 1.0;
				const FVector2D Corner = (Map - Core.GetCenter()).GetAbs() - (Core.GetExtent() - FVector2D(Round, Round));
				const double Outside = FVector2D(FMath::Max(Corner.X, 0.0), FMath::Max(Corner.Y, 0.0)).Size() + FMath::Min(FMath::Max(Corner.X, Corner.Y), 0.0) - Round;
				const double Inside = -Outside + 1.0 * (Noise(Map / 3.5, 42) - 0.5);
				const double Up = FMath::SmoothStep(-CropBodySlope, 0.0, Inside);
				const double Height = 0.75 + 0.08 * (2.0 * Noise(Map / 6.0, 41) - 1.0) + Random.FRandRange(-0.03f, 0.03f);
				// The foot on the ground: sunk into it, the crease drew a dark line along the band (vegetation review, Round 7).
				const float Lift = static_cast<float>(Up * Height * 100.0);
				Points.Add(FVector3f(OnGround(Kit, Map, Lift) - BodyOrigin));
				Rise.Add(static_cast<float>(Up));
			}
		}
		auto At = [Columns](int32 Column, int32 Row) { return Row * (Columns + 1) + Column; };
		FIronveilMeshBuilder Mesh;
		TArray<int32> Vertices;
		Vertices.SetNumUninitialized(Points.Num());
		for (int32 Row = 0; Row <= Rows; ++Row)
		{
			for (int32 Column = 0; Column <= Columns; ++Column)
			{
				// The side painting's ears just short of its top row (which the texture wraps to its foot), its foot at the
				// ground, its U along the side: by map X on the long north and south sides, by map Y on the ends (read
				// across both, it ran up the slope too and the stalks zigzagged). The painting from above over the top,
				// taking over as the side levels out.
				const float Up = Rise[At(Column, Row)];
				const FVector2D Map(Xs[Column], Ys[Row]);
				const FVector2D Reach = (Map - Core.GetCenter()).GetAbs() - Core.GetExtent();
				const double Along = Reach.X > Reach.Y ? Map.Y : Map.X;
				const FVector2f UV(static_cast<float>(Along * 100.0 / StalksTileCm), FMath::Lerp(0.98f, 0.06f, Up));
				// A little apart at each vertex; the broad patches are the material's.
				const float Tone = 0.5f * Random.FRandRange(0.94f, 1.06f);
				const FLinearColor Color(Tone, Tone, Tone, FMath::SmoothStep(0.8f, 1.f, Up));
				Vertices[At(Column, Row)] = Mesh.AddVertex(Points[At(Column, Row)], FVector3f::UpVector, Color, UV);
			}
		}
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				Mesh.AddQuad(0, Vertices[At(Column, Row)], Vertices[At(Column + 1, Row)], Vertices[At(Column + 1, Row + 1)], Vertices[At(Column, Row + 1)], FVector3f::UpVector);
			}
		}
		UStaticMesh* const Body = IronveilMeshAssets::SaveStaticMesh(FString(SliceArt) / TEXT("SM_SL_CropBody"), { &Mesh }, { 1.f }, { Material }, EIronveilMeshCollision::None);
		if (Body)
		{
			Kit.Clump(Body, FTransform(BodyOrigin), EMapCull::Prop, true);
		}
	}

	/**
	 * M_SL_FarTrees: the far woods' painted trees (Tools/BuildSliceTextures.py), cut out of their cards, greyed by the
	 * vertex alpha and times each tree's tint in its vertex colour (at half). Lit as from above and a little toward the eye whichever side of a card
	 * shows, so no card turns dark from behind; matte.
	 */
	UMaterialInterface* FarTreesMaterial(UTexture2D* Atlas)
	{
		UMaterial* const Material = Atlas ? IronveilMapMaterials::New(SliceArt, TEXT("M_SL_FarTrees")) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		Material->BlendMode = BLEND_Masked;
		Material->TwoSided = true;
		Material->OpacityMaskClipValue = 0.4f;
		Material->bTangentSpaceNormal = false;
		FIronveilMaterialGraph Graph(*Material);
		const FIronveilMaterialPin Painting = Graph.Texture(Atlas, Graph.TexCoord(0));
		const FIronveilMaterialPin Vertex = Graph.VertexColor();
		const FIronveilMaterialPin Tint = Graph.Mul(Graph.Mask(Vertex, true, true, true), Graph.Scalar(2.f));
		const FIronveilMaterialPin Painted = Graph.Mask(Painting, true, true, true);
		const FIronveilMaterialPin Greyed = Graph.Lerp(Painted, Graph.Dot(Painted, Graph.Color(FLinearColor(0.3f, 0.59f, 0.11f))), FIronveilMaterialPin{ Vertex.Expression, 4 });
		Graph.Output(Graph.Mul(Greyed, Tint), MP_BaseColor);
		const FIronveilMaterialPin ToEye = Graph.Normalize(Graph.Sub(Graph.CameraPosition(), Graph.WorldPosition()));
		Graph.Output(Graph.Normalize(Graph.Add(Graph.Color(FLinearColor(0.f, 0.f, 1.f)), Graph.Mul(ToEye, Graph.Scalar(0.6f)))), MP_Normal);
		Graph.Output(Graph.Scalar(1.f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.f), MP_Specular);
		Graph.Output({ Painting.Expression, 4 }, MP_OpacityMask);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/**
	 * The woods on the hills round the slice (slice review 11, 2026-12-22: past the wood the land was an empty olive plain
	 * up to a bare ridge): some 27,000 painted trees standing on the far ground (FarForest) from about 290 m out to 920 m,
	 * where no planted tree reaches, each two crossed cards. Most are conifers (two firs, a tall pine, a spruce), the rest
	 * autumn broadleaves, more of them along the woods' edges; each a little taller or shorter, lighter or darker.
	 * Merged into twelve meshes, one for each 30-degree sector round the hamlet, so they cost a handful of draw calls
	 * rather than one per instanced cell; no shadows, drawn at any distance.
	 */
	void FarTrees(FIronveilMapKit& Kit)
	{
		UMaterialInterface* const Material = FarTreesMaterial(Painted(TEXT("far_trees.png"), TEXT("T_SL_FarTrees"), 512));
		if (!Material)
		{
			return;
		}
		constexpr int32 Sectors = 12;
		constexpr double Inner = 285.0;
		constexpr double Outer = 920.0;
		constexpr double Step = 8.0;
		TArray<FIronveilMeshBuilder> Meshes;
		Meshes.SetNum(Sectors);
		TArray<FVector> Origins;
		for (int32 Sector = 0; Sector < Sectors; ++Sector)
		{
			const double Angle = (Sector + 0.5) * 2.0 * UE_DOUBLE_PI / Sectors - UE_DOUBLE_PI;
			Origins.Add(OnGround(Kit, IronveilMapSlice::Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * 600.0));
		}
		FRandomStream Random(2041);
		int32 Planted = 0;
		for (double Y = IronveilMapSlice::Center.Y - Outer; Y <= IronveilMapSlice::Center.Y + Outer; Y += Step)
		{
			for (double X = IronveilMapSlice::Center.X - Outer; X <= IronveilMapSlice::Center.X + Outer; X += Step)
			{
				const FVector2D At = FVector2D(X, Y) + FVector2D(Random.FRandRange(-3.2, 3.2), Random.FRandRange(-3.2, 3.2));
				const FVector2D D = At - IronveilMapSlice::Center;
				const double Out = D.Size();
				const double Forest = Out < Inner || Out > Outer ? 0.0 : FarForest(At);
				if (Forest <= 0.02 || Random.FRand() > Forest)
				{
					continue;
				}
				// Cells along the atlas's top row are conifers, along its bottom the broadleaves: in stands of tens 40 to 60 m
				// across, more of them toward the blocks' edges, never one alone (round 12, 2026-12-22: picked one by one their
				// crowns speckled the skyline like confetti).
				const double Stand = FMath::SmoothStep(0.6, 0.66, Noise(Turned(At, 17.0) / 55.0, 63));
				const bool bBroadleaf = Random.FRand() < Stand * (0.45 + 0.45 * (1.0 - FMath::SmoothStep(0.6, 0.95, Forest)));
				const float Pick = Random.FRand();
				const int32 Cell = bBroadleaf ? 4 + FMath::Min(3, static_cast<int32>(Pick * 4.f))
					: (Pick < 0.34f ? 0 : (Pick < 0.56f ? 1 : (Pick < 0.78f ? 2 : 3)));
				const float Scale = bBroadleaf ? Random.FRandRange(0.85f, 1.2f) : Random.FRandRange(0.8f, 1.35f);
				// The broadleaves' crowns below the conifers' tops: about 10 m to their 15-23 m.
				const float Width = (bBroadleaf ? 520.f : 850.f) * Scale;
				const float Height = Width * 2.f;
				const int32 Sector = FMath::Clamp(static_cast<int32>((FMath::Atan2(D.Y, D.X) + UE_DOUBLE_PI) / (2.0 * UE_DOUBLE_PI) * Sectors), 0, Sectors - 1);
				FIronveilMeshBuilder& Mesh = Meshes[Sector];
				// The foot sunk a metre and a half, so on the far ground's coarse triangles no tree stands on air.
				const FVector3f Foot(OnGround(Kit, At, -150.f) - Origins[Sector]);
				// The broadleaves a shade darker than they are painted, so they sit in the mass rather than glow out of it.
				const float Light = Random.FRandRange(0.86f, 1.1f) * (bBroadleaf ? 0.8f : 1.f);
				const float Warm = Random.FRandRange(-0.05f, 0.05f);
				// Alpha: how far the painting is greyed (a third for the broadleaves, so their red never fogs to pink).
				const FLinearColor Tint(0.5f * Light * (1.f + Warm), 0.5f * Light, 0.5f * Light * (1.f - Warm), bBroadleaf ? 0.35f : 0.f);
				const float U0 = (Cell % 4) * 0.25f + 0.002f;
				const float U1 = U0 + 0.246f;
				const float V0 = (Cell / 4) * 0.5f + 0.002f;
				const float V1 = V0 + 0.496f;
				const float Yaw = Random.FRandRange(0.f, PI);
				for (int32 Card = 0; Card < 2; ++Card)
				{
					const float CardYaw = Yaw + Card * PI * 0.5f;
					const FVector3f Across(FMath::Cos(CardYaw) * Width * 0.5f, FMath::Sin(CardYaw) * Width * 0.5f, 0.f);
					const FVector3f Up(0.f, 0.f, Height);
					const FVector3f Facing(-FMath::Sin(CardYaw), FMath::Cos(CardYaw), 0.f);
					const int32 FootLeft = Mesh.AddVertex(Foot - Across, FVector3f::UpVector, Tint, FVector2f(U0, V1));
					const int32 FootRight = Mesh.AddVertex(Foot + Across, FVector3f::UpVector, Tint, FVector2f(U1, V1));
					const int32 TopRight = Mesh.AddVertex(Foot + Across + Up, FVector3f::UpVector, Tint, FVector2f(U1, V0));
					const int32 TopLeft = Mesh.AddVertex(Foot - Across + Up, FVector3f::UpVector, Tint, FVector2f(U0, V0));
					Mesh.AddQuad(0, FootLeft, FootRight, TopRight, TopLeft, Facing);
				}
				++Planted;
			}
		}
		for (int32 Sector = 0; Sector < Sectors; ++Sector)
		{
			if (Meshes[Sector].NumTriangles() == 0)
			{
				continue;
			}
			UStaticMesh* const Saved = IronveilMeshAssets::SaveStaticMesh(FString(SliceArt) / FString::Printf(TEXT("FarTrees/SM_SL_FarTrees_%02d"), Sector), { &Meshes[Sector] },
				{ 1.f }, { Material }, EIronveilMeshCollision::None);
			if (Saved)
			{
				Kit.Clump(Saved, FTransform(Origins[Sector]), EMapCull::Never, false);
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d far trees on the hills round it."), Planted);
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

	/**
	 * A two-wheeled farm trailer, its drawbar down on its jack toward the road (local -X): an olive steel body with ribbed
	 * sides on a rusted deck and chassis (round 12, 2026-12-22: in red oxide it lit a toy's salmon pink, in galvanised or
	 * grey tin as white paint), black wheels under mudguards, tail lights. Merged (SL_Trailer), so it weathers with the
	 * buildings. Its deck stands Deck centimetres over the ground.
	 */
	constexpr float TrailerDeck = 80.f;

	void Trailer(FIronveilMapKit& Kit, const FMapFrame& Frame)
	{
		constexpr float Length = 420.f;
		constexpr float Width = 200.f;
		constexpr float SideHeight = 55.f;
		constexpr float Axle = 42.f;
		constexpr float WheelY = 116.f;
		const FQuat WheelTurn(FVector::XAxisVector, UE_HALF_PI);
		// Chassis rails and the axle, rust under the paint.
		for (const float Y : { -70.f, 70.f })
		{
			Kit.Box(Frame, EMapSurface::RustDark, FVector(0.f, Y, TrailerDeck - 14.f), FVector(Length + 20.f, 12.f, 16.f));
		}
		Kit.Box(Frame, EMapSurface::RustDark, FVector(-10.f, 0.f, Axle), FVector(14.f, 2.f * WheelY - 20.f, 12.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		// The deck and its sides: boards with ribs outside every 70 cm, a taller headboard at the front, the tailgate.
		Kit.Box(Frame, EMapSurface::RustDark, FVector(0.f, 0.f, TrailerDeck - 4.f), FVector(Length, Width, 8.f));
		for (const float Side : { -1.f, 1.f })
		{
			Kit.Box(Frame, EMapSurface::CladOlive, FVector(0.f, Side * (Width * 0.5f - 3.f), TrailerDeck + SideHeight * 0.5f), FVector(Length, 6.f, SideHeight));
			for (float X = -Length * 0.5f + 35.f; X < Length * 0.5f; X += 70.f)
			{
				Kit.Box(Frame, EMapSurface::Rust, FVector(X, Side * (Width * 0.5f + 1.5f), TrailerDeck + SideHeight * 0.5f - 2.f), FVector(6.f, 3.f, SideHeight + 4.f),
					FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
		}
		Kit.Box(Frame, EMapSurface::CladOlive, FVector(-Length * 0.5f - 3.f, 0.f, TrailerDeck + 38.f), FVector(6.f, Width, 76.f));
		Kit.Box(Frame, EMapSurface::CladOlive, FVector(Length * 0.5f + 3.f, 0.f, TrailerDeck + SideHeight * 0.5f), FVector(6.f, Width, SideHeight));
		Kit.Box(Frame, EMapSurface::RustDark, FVector(Length * 0.5f + 7.f, 0.f, TrailerDeck + SideHeight - 6.f), FVector(3.f, Width - 10.f, 5.f), FQuat::Identity,
			EMapCollision::None, EMapCull::Prop);
		// Wheels, hubs and mudguards.
		for (const float Side : { -1.f, 1.f })
		{
			Kit.Cylinder(EMapSurface::PaintBlack, Frame.World(FVector(-10.f, Side * WheelY, Axle)), 84.f, 26.f, Frame.Rotation(WheelTurn), EMapCollision::Block, EMapCull::Prop);
			Kit.Cylinder(EMapSurface::Galvanised, Frame.World(FVector(-10.f, Side * (WheelY + 14.f), Axle)), 30.f, 4.f, Frame.Rotation(WheelTurn), EMapCollision::None, EMapCull::Prop);
			Kit.Box(Frame, EMapSurface::Galvanised, FVector(-10.f, Side * WheelY, Axle + 50.f), FVector(104.f, 34.f, 4.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			for (const float End : { -1.f, 1.f })
			{
				Kit.Box(Frame, EMapSurface::Galvanised, FVector(-10.f + End * 50.f, Side * WheelY, Axle + 38.f), FVector(4.f, 34.f, 24.f), FQuat::Identity, EMapCollision::None,
					EMapCull::Prop);
			}
			// Tail lights on the rear cross member.
			Kit.Box(Frame, EMapSurface::PaintRed, FVector(Length * 0.5f + 8.f, Side * 78.f, TrailerDeck - 16.f), FVector(4.f, 16.f, 8.f), FQuat::Identity, EMapCollision::None,
				EMapCull::Small);
		}
		// The A-frame drawbar to the hitch eye, resting on its jack.
		constexpr float HitchX = -Length * 0.5f - 130.f;
		constexpr float HitchZ = 48.f;
		for (const float Side : { -1.f, 1.f })
		{
			const FVector From(-Length * 0.5f, Side * 62.f, TrailerDeck - 14.f);
			const FVector To(HitchX, 0.f, HitchZ);
			const FVector Run = To - From;
			const FQuat Turn = FRotationMatrix::MakeFromX(Run).ToQuat();
			Kit.Box(Frame, EMapSurface::RustDark, (From + To) * 0.5f, FVector(Run.Size(), 10.f, 10.f), Turn);
		}
		Kit.Box(Frame, EMapSurface::RustDark, FVector(HitchX - 10.f, 0.f, HitchZ), FVector(22.f, 8.f, 6.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Kit.Cylinder(EMapSurface::Galvanised, Frame.World(FVector(HitchX + 25.f, 0.f, HitchZ * 0.5f)), 7.f, HitchZ, Frame.Rotation(), EMapCollision::None, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::RustDark, FVector(HitchX + 25.f, 0.f, 2.f), FVector(20.f, 20.f, 4.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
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
	void FarmCover(FIronveilMapKit& Kit)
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
				Kit.BeginMerge(Buildings, TEXT("SL_Trailer"));
				Trailer(Kit, Frame);
				Kit.EndMerge();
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
				Kit.Reserve(At, FVector2D(2.7, 1.7), Yaw, 0.5);
			}
		}
		// Along the road: a run of barriers on the junction's south verge, cordwood at the pasture track's mouth, and the
		// verges' cover west and east of the hamlet, every 18 to 20 m by turns on the north side (+, past the power line)
		// and the south (-).
		auto RoadYaw = [](double X) { return ViewYaw(FVector2D(2.0, RoadYAt(X + 1.0) - RoadYAt(X - 1.0))); };
		{
			const FVector2D A(735.0, RoadYAt(735.0) - 7.5);
			const FVector2D B(741.0, RoadYAt(741.0) - 7.5);
			if (Free(TEXT("junction barriers"), (A + B) * 0.5, FVector2D(3.4, 0.6), RoadYaw(738.0)))
			{
				IronveilMapBarriers::Run(Kit, IronveilMapBarriers::ERun::JerseyBarriers, A, B, {}, 319);
				Kit.Reserve((A + B) * 0.5, FVector2D(3.4, 0.6), RoadYaw(738.0), 0.5);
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
		const FSpot Spots[] = { { 612.0, 12.0, EPile::Gravel }, { 630.0, -8.0, EPile::Wood }, { 650.0, 12.0, EPile::Bales }, { 668.0, -8.0, EPile::Pallets },
			{ 680.0, 12.0, EPile::Bales }, { 765.0, -8.0, EPile::Wood }, { 835.0, -8.0, EPile::Pallets }, { 856.0, 12.0, EPile::Bales }, { 872.0, -8.0, EPile::Wood },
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
				Kit.Mesh(EMapMesh::GravelHeap, FTransform(FRotator(0.f, Picks.FRandRange(0.f, 360.f), 0.f), OnGround(Kit, At + Out * 0.8, -8.f),
					FVector(2.3, 2.0, 125.0 / IronveilMapProps::GravelHeapHeight)), EMapCollision::Block, EMapCull::Prop);
				IronveilMapBarriers::Run(Kit, IronveilMapBarriers::ERun::JerseyBarriers, At + FVector2D(3.2, -0.4), At + FVector2D(6.6, -0.2), {}, 320);
				Kit.Reserve(At + FVector2D(4.9, -0.3), FVector2D(1.9, 0.6), Yaw, 0.5);
				break;
			case EPile::Wood:
				Put(EMapMesh::WoodStack, At, Yaw + Picks.FRandRange(-6.f, 6.f), FVector(1.8, 1.6, 1.7));
				Put(EMapMesh::Log, At + Out * 1.4 + FVector2D(Picks.FRandRange(-0.8, 0.8), 0.0), Yaw + Picks.FRandRange(-20.f, 20.f), FVector::OneVector, 15.f);
				break;
			case EPile::Bales:
			{
				const int32 Count = Spot.X < 690.0 && Spot.X > 670.0 ? 3 : 2;
				for (int32 Bale = 0; Bale < Count; ++Bale)
				{
					const FVector2D Place = At + FVector2D(Bale * 1.85 - 0.9, 0.0) + Out * (Bale == 2 ? 1.9 : 0.0);
					Put(EMapMesh::RoundBale, Place, Yaw + 90.f + Picks.FRandRange(-25.f, 25.f));
				}
				break;
			}
			case EPile::Pallets:
				Put(EMapMesh::PalletStack, At, Yaw + Picks.FRandRange(-10.f, 10.f));
				Put(EMapMesh::WaterDrum, At + FVector2D(1.4, 0.2), Picks.FRandRange(0.f, 360.f));
				Put(EMapMesh::WaterDrum, At + FVector2D(1.5, -0.6), Picks.FRandRange(0.f, 360.f));
				break;
			case EPile::Barriers:
				IronveilMapBarriers::Run(Kit, IronveilMapBarriers::ERun::JerseyBarriers, At - FVector2D(3.0, 0.2), At + FVector2D(3.0, 0.2), {}, 321);
				break;
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d cover pieces laid round the hamlet, %d left out for want of room."), Laid, Skipped);
	}

	/**
	 * Long grass gone to straw where no mower reaches, in the stands StrawStand draws (slice review 11, 2026-12-22: no
	 * golden margin anywhere): a clump every 0.3 square metres or so where a stand covers the ground, taller in its body;
	 * clear of the tarmac, the paths, the drive and the hedgerow's trunks. Set down one by one, like the wall growth.
	 */
	void StrawStrips(FIronveilMapKit& Kit)
	{
		UStaticMesh* const Straw = IronveilMapFoliage::BuildStrawGrass(Kit.Art.Macro, SliceArt);
		if (!Straw)
		{
			return;
		}
		FRandomStream Picks(2034);
		int32 Placed = 0;
		constexpr double Spacing = 0.55;
		for (const FStrawBand& Band : StrawBands)
		{
			const FVector2D Run = Band.To - Band.From;
			const double Length = Run.Size();
			const FVector2D Along = Run / Length;
			// The fence keeps its own line clear, where its straw grows right up to it.
			const bool bFree = Band.Near > 1.0;
			for (double T = 0.0; T < Length; T += Spacing)
			{
				for (double Across = Band.Near - 1.0; Across < Band.Near + 3.5; Across += Spacing)
				{
					const FVector2D P = Band.From + Along * (T + Picks.FRandRange(-0.2, 0.2)) + Band.Out * (Across + Picks.FRandRange(-0.2, 0.2));
					double Body = 0.0;
					if (Picks.FRand() > StrawStand(P, &Body) || PathWear(P) > 0.25 || DriveWear(P) > 0.2 || Kit.Geography.RoadDistance(P) < 1.5
						|| (bFree && !Kit.IsFree(P, 0.0)) || Kit.DistanceToTree(P, 2.0) < 0.9)
					{
						continue;
					}
					// Shorter toward a stand's ends, 1 to 1.4 m in its body.
					const float Scale = static_cast<float>(0.7 + 0.5 * Body) * Picks.FRandRange(0.9f, 1.1f);
					const FRotator Turn(Picks.FRandRange(-5.f, 5.f), Picks.FRandRange(0.f, 360.f), Picks.FRandRange(-5.f, 5.f));
					Kit.Clump(Straw, FTransform(Turn, OnGround(Kit, P, -3.f), FVector(Scale)));
					++Placed;
				}
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d straw clumps in the stands along the hedgerow and the field fence."), Placed);
	}

	/**
	 * Long grass and weeds where no mower or foot reaches (slice review 6, 2026-12-22: every wall and fence still rose
	 * out of clean ground): a clump every 0.7 m or so along the foot of each building and either side of each wall and
	 * fence, 0.3 to 0.8 m out, about two in three of them there and every 6 to 10 m a taller weed; clear of the doors,
	 * the gates, the paths, the drive and the roads. Set down one by one: the cover map's cells (3.125 m) are far too
	 * coarse for a strip this narrow. The fallow plot gets its weeds the same way, in small stands.
	 */
	void WallGrowth(FIronveilMapKit& Kit, FRandomStream& Random)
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
		// Along A to B on the side Out (a unit map direction): runs 2 to 5 m long with 1 to 3 m between them, a clump every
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
				At = RunEnd + Random.FRandRange(1.0, 3.0);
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

		// The fallow plot's weeds: stands of three to six clumps, one every 25 m^2 or so, where the earth shows through.
		const int32 Stands = FMath::RoundToInt(FallowPlot.GetArea() / 25.0);
		for (int32 Stand = 0; Stand < Stands; ++Stand)
		{
			const FVector2D Middle(Random.FRandRange(FallowPlot.Min.X + 1.5, FallowPlot.Max.X - 1.5), Random.FRandRange(FallowPlot.Min.Y + 1.5, FallowPlot.Max.Y - 1.5));
			if (!Clear(Middle) || !Kit.IsFree(Middle, 0.5))
			{
				continue;
			}
			const int32 Clumps = Random.RandRange(3, 6);
			for (int32 Clump = 0; Clump < Clumps; ++Clump)
			{
				Place(Middle + FVector2D(Random.FRandRange(-1.0, 1.0), Random.FRandRange(-1.0, 1.0)), Random.FRandRange(0.8f, 1.35f));
				++Placed;
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d clumps of long grass and weeds at the walls' and fences' feet and on the fallow plot."), Placed);
	}

	/**
	 * Plant a tree of Kind at a map point if it has room (clear of buildings, roads and spawn points), turned and sized at
	 * random, slightly sunk so its roots sit in the ground on a slope.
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
		return Kit.Mesh(Kind, FTransform(Turn, OnGround(Kit, At, -15.f), FVector(Scale)), EMapCollision::Block, EMapCull::Tree);
	}

	/**
	 * What lies along the wood edge every 20 to 30 m: granite breaking through in twos to fours, a log left from the last
	 * thinning with a stump by it, a pair of stumps, and the one tree the wind brought down (one to a map), lying along
	 * the edge where the track's view meets it. Cover in front of the wood, and no edge left a clean line of trunks.
	 */
	void EdgeClutter(FIronveilMapKit& Kit, FRandomStream& Random)
	{
		const FVector2D Across(Uphill.Y, -Uphill.X);
		const float AlongEdge = ViewYaw(Across);
		const EMapMesh Shapes[] = { EMapMesh::Rock, EMapMesh::RockTall, EMapMesh::Rock };
		// Granite breaking through: a boulder head high or more, smaller ones round it, each sunk a little.
		auto Granite = [&](const FVector2D& Spot)
		{
			const int32 Count = Random.RandRange(2, 4);
			for (int32 Stone = 0; Stone < Count; ++Stone)
			{
				const double Angle = Random.FRandRange(0.0, 2.0 * UE_DOUBLE_PI);
				const FVector2D At = Spot + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * (Stone == 0 ? 0.0 : Random.FRandRange(2.0, 3.4));
				const float Scale = Stone == 0 ? Random.FRandRange(1.7f, 2.3f) : Random.FRandRange(0.55f, 0.9f);
				Kit.Mesh(Shapes[Random.RandRange(0, 2)], FTransform(FRotator(Random.FRandRange(-10.f, 10.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-8.f, 8.f)),
					OnGround(Kit, At, -20.f * Scale), FVector(Scale, Scale * Random.FRandRange(0.8f, 1.1f), Scale * Random.FRandRange(0.7f, 1.f))), EMapCollision::Block, EMapCull::Prop);
			}
		};
		bool bFallen = false;
		int32 Groups = 0;
		for (double Offset = -190.0; Offset < 190.0; Offset += Random.FRandRange(20.0, 30.0))
		{
			// On the edge's wavering line (two steps settle it), then just in front of the trunks or just in among them.
			FVector2D Spot = IronveilMapSlice::Center + Across * Offset + Uphill * 70.0;
			Spot -= Uphill * WoodDepth(Spot);
			Spot -= Uphill * WoodDepth(Spot);
			Spot -= Uphill * Random.FRandRange(-3.0, 4.0);
			if (FVector2D::Distance(Spot, IronveilMapSlice::Center) > 210.0 || Kit.Geography.RoadDistance(Spot) < 6.0 || !Kit.IsFree(Spot, 3.0))
			{
				continue;
			}
			++Groups;
			if (!bFallen && Offset > -30.0 && Kit.Allow(TEXT("Fallen tree")))
			{
				// Its root plate torn up at Spot, the trunk lying on along the edge, a little into the grass.
				const float Scale = Random.FRandRange(0.95f, 1.12f);
				const double Length = 8.0 * Scale;
				const FMapFrame Frame(OnGround(Kit, Spot, -12.f), AlongEdge);
				Kit.Mesh(EMapMesh::FallenTree, FTransform(Frame.Rotation(), Frame.World(FVector::ZeroVector), FVector(Scale)), EMapCollision::Block, EMapCull::Prop);
				Kit.Reserve(Spot + Across * Length * 0.5, FVector2D(Length * 0.5 + 1.0, 2.0), AlongEdge, 0.5);
				bFallen = true;
				continue;
			}
			const float Pick = Random.FRand();
			if (Pick < 0.45f)
			{
				Granite(Spot);
			}
			else if (Pick < 0.75f)
			{
				// A log lying roughly along the edge (its middle on the axis, so lifted by most of its radius), a stump by it.
				const bool bThick = Random.FRand() < 0.5f;
				Kit.Mesh(bThick ? EMapMesh::Log2 : EMapMesh::Log, FTransform(FRotator(0.f, AlongEdge + Random.FRandRange(-35.f, 35.f), Random.FRandRange(0.f, 360.f)),
					OnGround(Kit, Spot, bThick ? 17.f : 15.f)), EMapCollision::Block, EMapCull::Prop);
				Kit.Mesh(EMapMesh::Stump, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), OnGround(Kit, Spot + Uphill * 2.5 + Across * Random.FRandRange(-2.0, 2.0), -4.f),
					FVector(Random.FRandRange(0.9f, 1.3f))), EMapCollision::Block, EMapCull::Prop);
			}
			else
			{
				for (int32 Stump = 0; Stump < 2; ++Stump)
				{
					Kit.Mesh(EMapMesh::Stump, FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), OnGround(Kit, Spot + Across * (Stump * 3.0 - 1.5) + Uphill * Random.FRandRange(-1.0, 1.0), -4.f),
						FVector(Random.FRandRange(0.85f, 1.3f))), EMapCollision::Block, EMapCull::Prop);
				}
			}
			Kit.Reserve(Spot, FVector2D(3.0, 3.0), 0.f, 0.5);
		}
		// Two outcrops out in the open, in front of the wood: one by the farm track, one in the tower's field.
		for (const FVector2D& Spot : { FVector2D(764.0, 798.0), FVector2D(832.0, 760.0) })
		{
			if (Kit.IsFree(Spot, 3.5) && Kit.Geography.RoadDistance(Spot) >= 6.0)
			{
				Granite(Spot);
				Kit.Reserve(Spot, FVector2D(3.5, 3.5), 0.f, 0.5);
				++Groups;
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d groups along the wood edge and in the fields%s."), Groups, bFallen ? TEXT(", the fallen tree among them") : TEXT(""));
	}

	/**
	 * Under the woods' canopy (slice review 8, 2026-12-22: trunks on a bare floor): thickets of young firs, five to
	 * nine a metre or two apart, where the noise gathers them and all along the wood's outer edge, so some stretches
	 * of floor are open and others close and the edge reads as one mass; and logs left lying, a stump by some. Only in
	 * the woods: in the field belts they stood in rows like a nursery (slice review 9). Young trees rather than
	 * shrubs: the map keeps to two big and two small bushes (the owner's rule). Its own random stream, so the trees and
	 * the wall growth keep their picks.
	 */
	void Undergrowth(FIronveilMapKit& Kit)
	{
		FRandomStream Picks(2032);
		constexpr double Reach = 220.0;
		auto InWood = [](const FVector2D& At)
		{
			const double Depth = WoodDepth(At);
			return Depth > 2.0 && Depth < 85.0;
		};
		int32 Saplings = 0;
		TArray<FVector2D> Thickets;
		for (double Y = IronveilMapSlice::Center.Y - Reach; Y <= IronveilMapSlice::Center.Y + Reach; Y += 9.0)
		{
			for (double X = IronveilMapSlice::Center.X - Reach; X <= IronveilMapSlice::Center.X + Reach; X += 9.0)
			{
				const FVector2D Middle = FVector2D(X, Y) + FVector2D(Picks.FRandRange(-3.5, 3.5), Picks.FRandRange(-3.5, 3.5));
				const float Roll = Picks.FRand();
				const int32 Count = Picks.RandRange(5, 9);
				const bool bEdge = WoodDepth(Middle) < 12.0;
				const float Chance = bEdge ? 0.55f : (Noise(Middle / 11.0, 19) > 0.52 ? 0.7f : 0.06f);
				if (Roll > Chance || FVector2D::Distance(Middle, IronveilMapSlice::Center) > Reach || !InWood(Middle))
				{
					continue;
				}
				Thickets.Add(Middle);
				for (int32 Index = 0; Index < Count; ++Index)
				{
					const double Angle = Picks.FRandRange(0.f, 2.f * PI);
					const FVector2D At = Middle + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * FMath::Sqrt(Picks.FRand()) * 3.5;
					const float Size = Picks.FRand();
					const float Yaw = Picks.FRandRange(0.f, 360.f);
					const float Wide = Picks.FRandRange(1.2f, 1.6f);
					const FRotator Lean(Picks.FRandRange(-3.5f, 3.5f), Yaw, Picks.FRandRange(-3.5f, 3.5f));
					// Not under a grown tree's crown (slice review 9): they gather where the light reaches, and a tall one
					// would push up into a fir's lowest boughs.
					double Crown = 0.0;
					if (!InWood(At) || !Kit.IsFree(At, 0.5) || Kit.Geography.RoadDistance(At) < 4.0 || Kit.DistanceToTree(At, 6.0, &Crown) < FMath::Max(Crown, 1.4))
					{
						continue;
					}
					// 1.2 to 4.5 m (a grown fir is 15 m), wider than a scaled-down grown one, and sunk so the lowest boughs,
					// which hang about 2 m clear of the ground on a grown fir, come down near the floor but stay off it (the
					// owner's rule: no leaves on the ground), uphill too. They cast shadows: in the low sun, beside the trunks'
					// long shadows, without one they looked pasted on (slice review 9).
					const float Height = FMath::Lerp(0.08f, 0.3f, Size * Size);
					const FVector Scale(Height * Wide, Height * Wide, Height);
					Kit.Mesh(EMapMesh::Fir, FTransform(Lean, OnGround(Kit, At, -170.f * Height), Scale), EMapCollision::None, EMapCull::Prop);
					++Saplings;
				}
			}
		}
		int32 Logs = 0;
		for (double Y = IronveilMapSlice::Center.Y - Reach; Y <= IronveilMapSlice::Center.Y + Reach; Y += 14.0)
		{
			for (double X = IronveilMapSlice::Center.X - Reach; X <= IronveilMapSlice::Center.X + Reach; X += 14.0)
			{
				const FVector2D At = FVector2D(X, Y) + FVector2D(Picks.FRandRange(-5.0, 5.0), Picks.FRandRange(-5.0, 5.0));
				const float Roll = Picks.FRand();
				const float Yaw = Picks.FRandRange(0.f, 360.f);
				const bool bThick = Picks.FRand() < 0.4f;
				const bool bStump = Picks.FRand() < 0.4f;
				const FVector2D Along(FMath::Sin(FMath::DegreesToRadians(Yaw)), FMath::Cos(FMath::DegreesToRadians(Yaw)));
				if (Roll > 0.3f || FVector2D::Distance(At, IronveilMapSlice::Center) > Reach || !InWood(At) || !Kit.IsFree(At, 2.5)
					|| Kit.Geography.RoadDistance(At) < 5.0 || Kit.DistanceToTree(At, 4.0) < 1.2 || Kit.DistanceToTree(At + Along * 1.8, 4.0) < 0.9
					|| Kit.DistanceToTree(At - Along * 1.8, 4.0) < 0.9
					|| Thickets.ContainsByPredicate([&At](const FVector2D& Thicket) { return FVector2D::Distance(At, Thicket) < 6.0; }))
				{
					continue;
				}
				// Lying on its side (its middle on the axis, so lifted by most of its radius), tipped to the ground under
				// its ends: lying level across the slope, one end hung in the air (slice review 9).
				const float Lift = bThick ? 17.f : 15.f;
				const FVector Front = OnGround(Kit, At + Along * 2.2, Lift);
				const FVector Back = OnGround(Kit, At - Along * 2.2, Lift);
				const float Pitch = FMath::RadiansToDegrees(FMath::Atan2(Front.Z - Back.Z, 440.0));
				Kit.Mesh(bThick ? EMapMesh::Log2 : EMapMesh::Log, FTransform(FRotator(Pitch, Yaw, Picks.FRandRange(0.f, 360.f)), (Front + Back) * 0.5),
					EMapCollision::Block, EMapCull::Prop);
				const FVector2D Side(Along.Y, -Along.X);
				if (bStump && Kit.DistanceToTree(At + Side * 2.2, 3.0) > 1.3 && Kit.Geography.RoadDistance(At + Side * 2.2) > 4.0)
				{
					Kit.Mesh(EMapMesh::Stump, FTransform(FRotator(0.f, Yaw, 0.f), OnGround(Kit, At + Side * 2.2, -4.f), FVector(Picks.FRandRange(0.85f, 1.2f))), EMapCollision::Block,
						EMapCull::Prop);
				}
				Kit.Reserve(At, FVector2D(2.2, 2.2), 0.f, 0.3);
				++Logs;
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d young trees and %d logs under the woods."), Saplings, Logs);
	}

	void Trees(FIronveilMapKit& Kit, FRandomStream& Random)
	{
		const EMapMesh Broadleaves[] = { EMapMesh::TreeBroad, EMapMesh::TreeBroad2, EMapMesh::TreeRain2, EMapMesh::TreeBroad3 };
		auto Broadleaf = [&]() { return Broadleaves[Random.RandRange(0, UE_ARRAY_COUNT(Broadleaves) - 1)]; };

		// In the hamlet: a tree in the farmhouse's back garden, one by the shop's side yard, two across the country road.
		PlantTree(Kit, Random, EMapMesh::TreeBroad, FVector2D(715.5, 746.5));
		PlantTree(Kit, Random, Broadleaf(), FVector2D(786.0, 744.0));
		PlantTree(Kit, Random, Broadleaf(), FVector2D(692.0, 705.0));
		PlantTree(Kit, Random, Broadleaf(), FVector2D(781.0, 706.0));
		// Two dead trees standing in the field past the track.
		PlantTree(Kit, Random, EMapMesh::Snag, FVector2D(792.0, 757.0));
		PlantTree(Kit, Random, EMapMesh::Snag, FVector2D(866.0, 806.0));

		// The woods, planted as a forester's would grow: tried on a jittered 5 m grid, so where trees are wanted they
		// close up to the trees' least spacing (FIronveilMapKit::MinTreeGap) and the crowns meet into one canopy.
		//  - The wood edge up the valley side: autumn broadleaves along the front, firs and tall pines behind, full for its
		//    first 70 m, thinner deeper in, with clearings.
		//  - The tree belt across the pasture's far side, south of the road, closing the view that way.
		//  - The hedgerow along the pasture's near side: trees in clumps, broken by gaps and the gate.
		//  - Copses round the rest of the playable square and over the first hills, where the roads go out of sight.
		// About 1,300 trees in all, half again the island's, and all of them within the trees' 600 m draw distance: to be
		// measured on a phone (the slice's Android budget) before the density spreads to the island.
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
			const EMapMesh Kind = Pick < 0.55f ? Broadleaf() : (Pick < 0.85f ? EMapMesh::Fir : EMapMesh::TallPine);
			const bool bConifer = Kind == EMapMesh::Fir || Kind == EMapMesh::TallPine;
			Planted += PlantTree(Kit, Random, Kind, At, Kind == EMapMesh::Fir ? 0.75f : (bConifer ? 1.05f : 0.7f), bConifer ? 1.35f : 1.3f, 6.0) ? 1 : 0;
		}
		constexpr double Step = 5.0;
		constexpr double WoodsReach = 300.0;
		for (double Y = IronveilMapSlice::Center.Y - WoodsReach; Y <= IronveilMapSlice::Center.Y + WoodsReach; Y += Step)
		{
			for (double X = IronveilMapSlice::Center.X - WoodsReach; X <= IronveilMapSlice::Center.X + WoodsReach; X += Step)
			{
				const FVector2D At = FVector2D(X, Y) + FVector2D(Random.FRandRange(-2.2, 2.2), Random.FRandRange(-2.2, 2.2));
				const FVector2D D = At - IronveilMapSlice::Center;
				const double Out = D.Size();
				if (Out > WoodsReach)
				{
					continue;
				}
				const double Depth = WoodDepth(At);
				const double Clearing = Noise(At / 45.0, 12);
				const double InBelt = BeltDepth(At);
				float Chance = 0.f;
				bool bFront = false;
				// The stretch of wood edge seen from the hamlet closes up into a wall: trees 6 m apart, no clearings.
				bool bWall = false;
				if (Depth > 0.0)
				{
					bWall = Depth < 25.0 && Out < 230.0;
					Chance = Clearing < 0.22 && Depth > 40.0 ? 0.f : (Depth < 70.0 ? 1.f : 0.2f);
					bFront = Depth < 12.0;
				}
				else if (InBelt > 0.0 && InBelt < 34.0)
				{
					Chance = Clearing < 0.2 ? 0.f : 1.f;
					bFront = InBelt < 8.0;
				}
				else if (Out > 190.0)
				{
					Chance = Noise(At / 50.0, 16) > 0.45 ? 0.35f : 0.f;
				}
				// Deep in the wood, the trees stand in groups of a few with glades between, not evenly over the floor (slice
				// review 8, 2026-12-22); the outer 30 m, the field belts and the wall of trunks seen from the hamlet stay
				// closed (thinned from 12 m, the edges lost their mass: slice review 9).
				const bool bBehind = Depth > 30.0 && !bWall;
				if (bBehind && Noise(At / 13.0, 18) < 0.36)
				{
					Chance *= 0.12f;
				}
				if (Chance <= 0.f || Random.FRand() > Chance)
				{
					continue;
				}
				// Mostly dark conifers, up to half again taller than the island's and varied, autumn broadleaves of every size as
				// accents along the front.
				const float Pick = Random.FRand();
				const EMapMesh Kind = bFront ? (Pick < 0.3f ? Broadleaf() : (Pick < 0.72f ? EMapMesh::Fir : (Pick < 0.95f ? EMapMesh::TallPine : EMapMesh::Snag)))
					: (Pick < 0.48f ? EMapMesh::Fir : (Pick < 0.8f ? EMapMesh::TallPine : (Pick < 0.95f ? Broadleaf() : EMapMesh::Snag)));
				const bool bConifer = Kind == EMapMesh::Fir || Kind == EMapMesh::TallPine;
				// A third of the wood edge's front row stands out in the field, alone or in pairs, so the edge is never a line.
				FVector2D Spot = At;
				double Gap = bWall ? 6.0 : FIronveilMapKit::MinTreeGap;
				if (bFront && Depth > 0.0 && Random.FRand() < 0.3f)
				{
					Spot -= Uphill * Random.FRandRange(5.0, 25.0);
					Gap = FIronveilMapKit::MinTreeGap;
				}
				// Young firs among the old, 10 m up to 24 (slice review 7, 2026-12-22: the firs stood all one height).
				const float Least = Kind == EMapMesh::Fir ? 0.65f : (bConifer ? 1.0f : 0.7f);
				Planted += PlantTree(Kit, Random, Kind, Spot, Least, bConifer ? 1.6f : 1.3f, Gap) ? 1 : 0;
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d trees in the woods."), Planted);
	}
}

double IronveilMapSlice::Glade(const FVector2D& Metres)
{
	return IronveilMapSliceDetail::Glade(Metres);
}

FBox2D IronveilMapSlice::PlayableArea()
{
	return FBox2D(Center - FVector2D(150.0, 150.0), Center + FVector2D(150.0, 150.0));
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
	FRoad Main = FGeo::MakeRoad(EKind::Highway, RoadWidth, { { 470.0, 686.0 }, { 625.0, 706.0 }, { 745.0, RoadY }, { 875.0, 723.0 }, { 1030.0, 778.0 } }, 45.0);
	Main.Start.Kind = FRoad::EEnd::Continue;
	Main.End.Kind = FRoad::EEnd::Continue;
	Ground.Roads.Add(Main);
	FRoad Side = FGeo::MakeRoad(EKind::Local, SideRoadWidth, { { SideRoadX, RoadY }, { SideRoadX, SideRoadEnd } });
	Side.End.Kind = FRoad::EEnd::Continue;
	Ground.Roads.Add(Side);
	Ground.Roads.Add(FGeo::MakeRoad(EKind::Track, 3.0, { { SideRoadX, SideRoadEnd }, { 748.0, 772.0 }, { 780.0, 796.0 }, { 812.0, 812.0 } }, 10.0));
	// The pasture's track, off the country road through the hedge gate and down between the plots to the belt.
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
	Ground.Weights = &Wear;
	Ground.Crop = &Crop;
	Ground.Tall = &EdgeGrass;
	Ground.Litter = &Litter;
	Ground.Data = &GroundData;
	return Ground;
}

void IronveilMapSlice::Build(FIronveilMapKit& Kit)
{
	using namespace IronveilMapSliceDetail;
	FRandomStream Random(2026);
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
	Barn(Kit);
	Kit.EndMerge();
	Kit.BeginMerge(Buildings, TEXT("SL_Shed"));
	Shed(Kit);
	Kit.EndMerge();
	// No car at the barn until there is a farm pickup to park there (slice review 5, 2026-12-22: the hatchback read as a
	// toy wherever it stood).

	using IronveilMapBarriers::ERun;
	// The field east of the track, fenced along it from the junction's corner up towards the wood edge.
	IronveilMapBarriers::Run(Kit, ERun::BoardFence, FieldFenceA, FieldFenceB, {}, 305, false, 0.08f);
	IronveilMapBarriers::WaterTower(Kit, TowerCenter, 18.f, 306);
	// Round bales by the field gate and a pair of jersey barriers someone left at the road's edge: cover along the track.
	Kit.Mesh(EMapMesh::RoundBale, FTransform(FRotator(0.f, 30.f, 0.f), OnGround(Kit, FVector2D(764.0, 768.0))), EMapCollision::Block, EMapCull::Prop);
	Kit.Mesh(EMapMesh::RoundBale, FTransform(FRotator(0.f, 112.f, 0.f), OnGround(Kit, FVector2D(766.2, 766.4))), EMapCollision::Block, EMapCull::Prop);
	IronveilMapBarriers::Run(Kit, ERun::JerseyBarriers, FVector2D(808.0, RoadYAt(808.0) + 6.5), FVector2D(814.5, RoadYAt(814.5) + 6.8), {}, 307);
	using IronveilMapBarriers::FGap;
	// The water tower's pen: chain-link round its legs, the gate on the track's side.
	{
		const FVector2D Lo = TowerCenter - FVector2D(6.0, 6.0);
		const FVector2D Hi = TowerCenter + FVector2D(6.0, 6.0);
		IronveilMapBarriers::Run(Kit, ERun::ChainLink, Lo, FVector2D(Hi.X, Lo.Y), {}, 309);
		IronveilMapBarriers::Run(Kit, ERun::ChainLink, FVector2D(Hi.X, Lo.Y), Hi, {}, 310);
		IronveilMapBarriers::Run(Kit, ERun::ChainLink, Hi, FVector2D(Lo.X, Hi.Y), {}, 311);
		IronveilMapBarriers::Run(Kit, ERun::ChainLink, FVector2D(Lo.X, Hi.Y), Lo, { FGap{ 7.0, 2.4 } }, 312);
		Kit.Mesh(EMapMesh::WaterDrum, FTransform(FRotator(0.f, 40.f, 0.f), OnGround(Kit, TowerCenter + FVector2D(-8.0, -3.0))), EMapCollision::Block, EMapCull::Prop);
		Kit.Mesh(EMapMesh::PalletStack, FTransform(FRotator(0.f, 8.f, 0.f), OnGround(Kit, TowerCenter + FVector2D(-8.5, 1.0))), EMapCollision::Block, EMapCull::Prop);
	}
	// The allotment: a greenhouse tunnel inside a board fence, its gate on the road's side.
	IronveilMapBarriers::Greenhouse(Kit, Allotment.GetCenter() + FVector2D(0.5, 1.0), 0.f, 313);
	IronveilMapBarriers::Run(Kit, ERun::BoardFence, Allotment.Min, FVector2D(Allotment.Max.X, Allotment.Min.Y), { FGap{ 7.5, 1.4 } }, 314, false, 0.05f);
	IronveilMapBarriers::Run(Kit, ERun::BoardFence, FVector2D(Allotment.Min.X, Allotment.Max.Y), Allotment.Min, {}, 315, false, 0.05f);
	IronveilMapBarriers::Run(Kit, ERun::BoardFence, Allotment.Max, FVector2D(Allotment.Min.X, Allotment.Max.Y), {}, 316, false, 0.05f);
	// The Quonset store behind the shop, its doors to the side road's end and the field, pallets and drums at its door.
	IronveilMapBarriers::ArchHut(Kit, HutCenter, 0.f, 317);
	Kit.Mesh(EMapMesh::PalletStack, FTransform(FRotator(0.f, 33.f, 0.f), OnGround(Kit, HutCenter + FVector2D(-5.6, -8.4))), EMapCollision::Block, EMapCull::Prop);
	Kit.Mesh(EMapMesh::WaterDrum, FTransform(FRotator(0.f, 0.f, 0.f), OnGround(Kit, HutCenter + FVector2D(5.2, -8.0))), EMapCollision::Block, EMapCull::Prop);
	Kit.Mesh(EMapMesh::WaterDrum, FTransform(FRotator(0.f, 120.f, 0.f), OnGround(Kit, HutCenter + FVector2D(5.9, -7.3))), EMapCollision::Block, EMapCull::Prop);
	// The cottage across the road, facing the shop, in its own fenced garden.
	Kit.BeginMerge(Buildings, TEXT("SL_Cottage"));
	IronveilMapHouses::Build(Kit, EHouseDesign::Cottage, CottageCenter, YawFacing(FVector2D(0.0, 1.0)), ELootTier::Medium, 318, true);
	Kit.EndMerge();
	// The pasture south of the road: a gate in the hedgerow, a stand of round bales and pallets by the far gate, a
	// burnt-out car pushed off the road into the grass. Cover across the open ground between the road and the belt.
	IronveilMapBarriers::Run(Kit, ERun::BoardFence, FVector2D(HedgeGateX - 5.5, HedgeY), FVector2D(HedgeGateX - 2.0, HedgeY + 0.3), {}, 308);
	for (int32 Bale = 0; Bale < 5; ++Bale)
	{
		const FVector2D At(719.0 + (Bale % 3) * 1.9, 676.0 + (Bale / 3) * 2.1);
		Kit.Mesh(EMapMesh::RoundBale, FTransform(FRotator(0.f, 90.f + Bale * 7.f, 0.f), OnGround(Kit, At)), EMapCollision::Block, EMapCull::Prop);
	}
	Kit.Mesh(EMapMesh::PalletStack, FTransform(FRotator(0.f, 27.f, 0.f), OnGround(Kit, FVector2D(726.5, 673.5))), EMapCollision::Block, EMapCull::Prop);
	Kit.Mesh(EMapMesh::CarWreck, FTransform(FRotator(0.f, 64.f, 0.f), OnGround(Kit, FVector2D(812.0, 697.0))), EMapCollision::Block, EMapCull::Prop);
	Kit.Mesh(EMapMesh::RoundBale, FTransform(FRotator(0.f, 12.f, 0.f), OnGround(Kit, FVector2D(809.0, 667.0))), EMapCollision::Block, EMapCull::Prop);
	Kit.Mesh(EMapMesh::RoundBale, FTransform(FRotator(0.f, 75.f, 0.f), OnGround(Kit, FVector2D(682.0, 664.0))), EMapCollision::Block, EMapCull::Prop);
	for (const FVector2D& Spot : { FVector2D(722.0, 676.0), FVector2D(812.0, 697.0), FVector2D(809.0, 667.0), FVector2D(682.0, 664.0) })
	{
		Kit.Reserve(Spot, FVector2D(4.0, 4.0), 0.f, 0.5);
	}
	// More cover over the pasture's open plots, so no run of bare stubble or plough is much over 20 m (slice review 7,
	// 2026-12-22): bales left in twos on the stubble, stones picked off the plough and heaped at its margins, the
	// boulder the plough goes round, a pile of cordwood where the stubble meets the belt.
	{
		const FVector2D Bales[] = { { 742.0, 663.0 }, { 743.9, 661.6 }, { 700.0, 677.5 }, { 671.0, 656.0 }, { 672.6, 654.4 } };
		for (int32 Bale = 0; Bale < UE_ARRAY_COUNT(Bales); ++Bale)
		{
			Kit.Mesh(EMapMesh::RoundBale, FTransform(FRotator(0.f, 25.f + Bale * 41.f, 0.f), OnGround(Kit, Bales[Bale])), EMapCollision::Block, EMapCull::Prop);
			Kit.Reserve(Bales[Bale], FVector2D(2.0, 2.0), 0.f, 0.5);
		}
		Kit.Mesh(EMapMesh::WoodStack, FTransform(FRotator(0.f, 3.f, 0.f), OnGround(Kit, FVector2D(706.0, 648.5))), EMapCollision::Block, EMapCull::Prop);
		Kit.Reserve(FVector2D(706.0, 648.5), FVector2D(3.0, 2.0), 0.f, 0.5);
		const EMapMesh Stones[] = { EMapMesh::Rock, EMapMesh::RockSlab, EMapMesh::Rock };
		// Their own stream: drawn from the hamlet's, they shifted every tree's pick after them (slice review 8,
		// 2026-12-22: the autumn trees by the houses came out green).
		FRandomStream Picks(2031);
		// A heap of field stones a metre or two across: the biggest in the middle, the rest leaning on it.
		auto Heap = [&](const FVector2D& Spot, float Biggest)
		{
			const int32 Count = Picks.RandRange(3, 5);
			for (int32 Stone = 0; Stone < Count; ++Stone)
			{
				const double Angle = Picks.FRandRange(0.0, 2.0 * UE_DOUBLE_PI);
				const FVector2D At = Spot + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * (Stone == 0 ? 0.0 : Picks.FRandRange(0.7, 1.5));
				const float Scale = Stone == 0 ? Biggest : Biggest * Picks.FRandRange(0.35f, 0.6f);
				Kit.Mesh(Stones[Picks.RandRange(0, 2)], FTransform(FRotator(Picks.FRandRange(-12.f, 12.f), Picks.FRandRange(0.f, 360.f), Picks.FRandRange(-10.f, 10.f)),
					OnGround(Kit, At, -18.f * Scale), FVector(Scale, Scale * Picks.FRandRange(0.8f, 1.1f), Scale * Picks.FRandRange(0.65f, 0.95f))), EMapCollision::Block,
					EMapCull::Prop);
			}
			Kit.Reserve(Spot, FVector2D(2.5, 2.5), 0.f, 0.5);
		};
		Heap(FVector2D(809.0, 652.5), 1.1f);
		Heap(FVector2D(766.5, 683.0), 0.9f);
		Heap(FVector2D(786.0, 666.5), 1.6f);
	}

	IronveilMapBarriers::PowerLines(Kit);
	FarmCover(Kit);
	EdgeClutter(Kit, Random);
	Trees(Kit, Random);
	FarTrees(Kit);
	Undergrowth(Kit);
	CropBody(Kit);
	WallGrowth(Kit, Random);
	StrawStrips(Kit);

	const FName Tag(TEXT("FFA"));
	for (const FVector2D& Spot : Spawns)
	{
		if (Kit.IsFree(Spot, 1.0))
		{
			Kit.Spawn(OnGround(Kit, Spot), ViewYaw(IronveilMapSlice::Center - Spot), Tag);
		}
	}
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
