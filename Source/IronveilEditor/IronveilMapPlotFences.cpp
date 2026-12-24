#include "IronveilMapPlotFences.h"

#include "IronveilMapBarriers.h"
#include "IronveilMapBench.h"

namespace IronveilMapPlotFencesDetail
{
	using namespace IronveilMapBench;
	using FGeo = FIronveilMapGeography;

	enum class EKind : uint8
	{
		/** Three sawn rails on square posts. */
		Rails,
		/** Two split rails on split posts, none of it straight. */
		Split,
		/** Three slack wires on stakes. */
		Wire,
	};

	enum class EWay : uint8
	{
		/** A field gate standing open into the plot. */
		Gate,
		/** Two posts and nothing between them. */
		Open,
		/** A length that has come down and lies in the grass. */
		Down,
	};

	struct FWay
	{
		/** Its middle (map metres) and how wide it is. */
		FVector2D At;
		double Width;
		EWay Kind;
	};

	struct FFence
	{
		const TCHAR* Name;
		EKind Kind;
		/** Corner to corner (map metres), the plot it closes on the left, where its gates swing. */
		TArray<FVector2D> Corners;
		TArray<FWay> Ways;
		/** Whether its ground is kept from what is laid after it: not where a hedgerow's trees grow up through it. */
		bool bKeeps = true;
	};

	const TArray<FFence>& Fences()
	{
		static const TArray<FFence> All = {
			// The grazing: along the road from hedge to hedge, and behind along the lane to the pen in its corner.
			{ TEXT("GrazingFront"), EKind::Rails, { { 607.6, 719.6 }, { 625.0, 721.4 }, { 648.6, 723.4 } }, { { { 641.5, 722.8 }, 3.6, EWay::Gate }, { { 619.0, 720.8 }, 2.2, EWay::Down } } },
			{ TEXT("GrazingBack"), EKind::Split, { { 637.6, 756.4 }, { 625.0, 757.9 }, { 612.2, 758.6 } }, { { { 628.0, 757.6 }, 2.4, EWay::Down } } },
			// The kitchen ground: wire, against hares, along the road and the lane.
			{ TEXT("Kitchen"), EKind::Wire, { { 658.6, 751.6 }, { 658.4, 721.6 }, { 675.0, 722.9 }, { 690.4, 724.0 } }, { { { 658.5, 742.5 }, 3.4, EWay::Gate }, { { 683.0, 723.5 }, 2.4, EWay::Open } } },
			// The rough ground between the silage clamp and the ruin: its west side, and the farm track's bank.
			{ TEXT("RuinWest"), EKind::Rails, { { 742.4, 797.6 }, { 742.0, 783.2 } }, {} },
			{ TEXT("TrackBank"), EKind::Split, { { 747.0, 779.2 }, { 773.6, 798.6 } }, { { { 754.4, 784.6 }, 4.4, EWay::Open }, { { 766.0, 793.0 }, 2.4, EWay::Down } } },
			// The orchard, between the burnt saloon and the eastern hedge.
			{ TEXT("Orchard"), EKind::Split, { { 857.6, 693.4 }, { 857.0, 711.9 }, { 835.0, 710.4 }, { 813.6, 709.2 }, { 813.4, 700.4 } }, { { { 827.0, 709.9 }, 3.4, EWay::Gate }, { { 848.0, 711.3 }, 2.2, EWay::Down } } },
			// The rank strip south of the road, from the lane's hedge to the pump house's path.
			{ TEXT("Strip"), EKind::Rails, { { 707.4, 691.8 }, { 706.6, 703.0 }, { 684.0, 702.2 }, { 658.6, 701.6 } }, { { { 664.2, 701.8 }, 3.6, EWay::Gate }, { { 687.0, 702.3 }, 2.4, EWay::Down } } },
			// The hay ground below the road, west of the lane: open where the beasts' path goes through it.
			{ TEXT("Hay"), EKind::Rails, { { 649.6, 673.4 }, { 650.4, 685.0 }, { 650.6, 699.8 }, { 630.0, 695.8 }, { 608.4, 693.4 }, { 607.4, 674.0 } },
				{ { { 650.5, 688.0 }, 3.6, EWay::Open }, { { 641.5, 698.0 }, 3.6, EWay::Gate }, { { 617.0, 694.4 }, 2.4, EWay::Down }, { { 607.8, 681.0 }, 2.6, EWay::Open } } },
			// The stubble by the farm track: the board fence there turns the corner to the hut, and goes on to the tower's pen.
			{ TEXT("FieldFoot"), EKind::Rails, { { 752.0, 760.0 }, { 768.2, 757.0 } }, { { { 759.0, 758.7 }, 3.6, EWay::Gate } } },
			{ TEXT("FieldHead"), EKind::Wire, { { 809.8, 782.0 }, { 786.0, 789.0 } }, { { { 798.0, 785.5 }, 3.2, EWay::Open } } },
			// East of the hedge gate, along the plough's headland to where the hedgerow's trees begin.
			{ TEXT("HedgeGate"), EKind::Rails, { { 782.0, 690.2 }, { 763.4, 690.9 } }, {}, false },
		};
		return All;
	}

	/** Lays one straight leg of a fence, its local X running along it. */
	struct FLeg
	{
		FIronveilMapKit& Kit;
		FRandomStream& Random;
		FVector2D From;
		float Yaw;
		FBench Bench;

		FLeg(FIronveilMapKit& InKit, FRandomStream& InRandom, const FVector2D& InFrom, const FVector2D& Way)
			: Kit(InKit), Random(InRandom), From(InFrom), Yaw(static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Way.X, Way.Y)))), Bench{ InKit, FMapFrame(FVector(FGeo::ToWorld2D(InFrom), 0.0), Yaw) }
		{
		}
		FVector2D Map(float X, float Y) const { return At(From, Yaw, X / 100.0, Y / 100.0); }
		/** A point Lift over the ground at local X, Y (cm). */
		FVector On(float X, float Y, float Lift = 0.f) const { return FVector(X, Y, Kit.Geography.HeightAt(Map(X, Y)) + Lift); }

		void Post(EKind Kind, float X) const
		{
			const FVector Foot = On(X, 0.f);
			const FVector Deep(0.f, 0.f, 40.f);
			if (Kind == EKind::Rails)
			{
				Bench.Beam(EMapSurface::BoardGrey, Foot - Deep, Foot + FVector(Random.FRandRange(-3.f, 3.f), Random.FRandRange(-4.f, 4.f), Random.FRandRange(118.f, 126.f)), 13.f, 9.f, true);
			}
			else if (Kind == EKind::Split)
			{
				Bench.Beam(EMapSurface::WoodDark, Foot - Deep, Foot + FVector(Random.FRandRange(-6.f, 6.f), Random.FRandRange(-7.f, 7.f), Random.FRandRange(98.f, 118.f)), Random.FRandRange(14.f, 18.f),
					Random.FRandRange(9.5f, 12.f), true);
			}
			else
			{
				Bench.Tube(EMapSurface::WoodDark, Foot - Deep, Foot + FVector(Random.FRandRange(-9.f, 9.f), Random.FRandRange(-12.f, 12.f), Random.FRandRange(108.f, 124.f)), 7.8f, true);
			}
		}

		/** What hangs between the posts at A and at B (cm along). */
		void Bay(EKind Kind, float A, float B) const
		{
			if (Kind == EKind::Rails)
			{
				for (const float Height : { 34.f, 68.f, 104.f })
				{
					// The odd one off its nails at one end.
					const bool bLoose = Height < 100.f && Random.FRand() < 0.09f;
					Bench.Beam(EMapSurface::BoardGrey, On(A - 8.f, -6.6f, Height + Random.FRandRange(-2.f, 2.f)), On(B + 8.f, -6.6f, bLoose ? 5.f : Height + Random.FRandRange(-2.f, 2.f)), 3.6f, 10.5f);
				}
			}
			else if (Kind == EKind::Split)
			{
				for (const float Height : { 44.f, 86.f })
				{
					Bench.Tube(EMapSurface::BoardGrey, On(A - 9.f, Random.FRandRange(-3.f, 3.f), Height + Random.FRandRange(-5.f, 5.f)), On(B + 9.f, Random.FRandRange(-3.f, 3.f), Height + Random.FRandRange(-5.f, 5.f)),
						Random.FRandRange(6.6f, 7.9f));
				}
			}
			else
			{
				for (const float Height : { 38.f, 70.f, 102.f })
				{
					const float Sag = Random.FRandRange(3.f, 9.f);
					const float Middle = (A + B) * 0.5f;
					Bench.Beam(EMapSurface::RustDark, On(A, 0.f, Height), On(Middle, 0.f, Height - Sag), 0.7f, 0.7f);
					Bench.Beam(EMapSurface::RustDark, On(Middle, 0.f, Height - Sag), On(B, 0.f, Height), 0.7f, 0.7f);
				}
			}
			const FVector Low = On(A, 0.f);
			const FVector Way = On(B, 0.f) - Low;
			Kit.Box(Bench.Frame, EMapSurface::Metal, Low + Way * 0.5f + FVector(0.f, 0.f, 54.f), FVector(Way.Size(), 7.f, 108.f), FRotationMatrix::MakeFromX(Way).ToQuat(), EMapCollision::Railing, EMapCull::Prop);
		}

		/** A length that has come down: the posts snapped at the ground, their rails in the grass under them. */
		void Fallen(EKind Kind, float A, float B) const
		{
			if (Kind == EKind::Wire)
			{
				return;
			}
			for (const float X : { FMath::Lerp(A, B, 0.33f), FMath::Lerp(A, B, 0.7f) })
			{
				Bench.Beam(EMapSurface::BoardGrey, On(X, 0.f, -20.f), On(X + 2.f, 2.f, 12.f), 12.f, 9.f);
			}
			Bench.Beam(EMapSurface::BoardGrey, On(FMath::Lerp(A, B, 0.4f), 22.f, 5.f), On(FMath::Lerp(A, B, 0.4f) + 16.f, 128.f, 7.f), 12.f, 9.f);
			for (int32 Rail = 0; Rail < 2; ++Rail)
			{
				Bench.Beam(EMapSurface::BoardGrey, On(A + 6.f, 44.f + Rail * 36.f, 6.f), On(B + 12.f, 34.f + Rail * 40.f + Random.FRandRange(-14.f, 14.f), 7.f), 10.f, 3.6f);
			}
		}

		void Lay(const FFence& Fence, float A, float B) const
		{
			const int32 Bays = FMath::Max(1, FMath::RoundToInt((B - A) / (Fence.Kind == EKind::Wire ? 300.f : 215.f)));
			for (int32 Index = 0; Index <= Bays; ++Index)
			{
				Post(Fence.Kind, FMath::Lerp(A, B, static_cast<float>(Index) / Bays));
				if (Index < Bays)
				{
					Bay(Fence.Kind, FMath::Lerp(A, B, static_cast<float>(Index) / Bays), FMath::Lerp(A, B, static_cast<float>(Index + 1) / Bays));
				}
			}
			if (Fence.bKeeps)
			{
				Kit.Reserve(Map((A + B) * 0.5f, 0.f), FVector2D((B - A) / 200.0, 0.25), Yaw, 0.2);
			}
		}
	};

	void Lay(FIronveilMapKit& Kit, const FFence& Fence, FRandomStream& Random)
	{
		for (int32 Index = 1; Index < Fence.Corners.Num(); ++Index)
		{
			const FVector2D From = Fence.Corners[Index - 1];
			const FVector2D Along = (Fence.Corners[Index] - From).GetSafeNormal();
			const float Length = static_cast<float>(FVector2D::Distance(From, Fence.Corners[Index]) * 100.0);
			const FLeg Leg(Kit, Random, From, Along);
			TArray<FWay> Ways = Fence.Ways.FilterByPredicate([&](const FWay& Way)
			{
				const FVector2D Off = Way.At - From;
				const double On = FVector2D::DotProduct(Off, Along);
				return On > 0.0 && On * 100.0 < Length && FMath::Abs(FVector2D::CrossProduct(Along, Off)) < 1.5;
			});
			Ways.Sort([&](const FWay& A, const FWay& B) { return FVector2D::DotProduct(A.At - From, Along) < FVector2D::DotProduct(B.At - From, Along); });
			float Start = 0.f;
			for (const FWay& Way : Ways)
			{
				const float Middle = static_cast<float>(FVector2D::DotProduct(Way.At - From, Along) * 100.0);
				const float Half = static_cast<float>(Way.Width * 50.0);
				if (Middle - Half - Start > 60.f)
				{
					Leg.Lay(Fence, Start, Middle - Half);
				}
				if (Way.Kind == EWay::Gate)
				{
					// Hung on the far post and thrown right back into the plot, which lies to the left.
					IronveilMapBarriers::FieldGate(Kit, Leg.Map(Middle + Half - 14.f, 0.f), Leg.Yaw - 78.f, Way.Width * 100.f - 24.f);
				}
				else if (Way.Kind == EWay::Down)
				{
					Leg.Fallen(Fence.Kind, Middle - Half, Middle + Half);
				}
				Start = Middle + Half;
			}
			if (Length - Start > 60.f)
			{
				Leg.Lay(Fence, Start, Length);
			}
		}
	}
}

double IronveilMapPlotFences::Distance(const FVector2D& P, double Far)
{
	using namespace IronveilMapPlotFencesDetail;
	static const TArray<FBox2D> Bounds = []()
	{
		TArray<FBox2D> Out;
		for (const FFence& Fence : Fences())
		{
			Out.Emplace(Fence.Corners);
		}
		return Out;
	}();
	double Nearest = Far;
	for (int32 Index = 0; Index < Bounds.Num(); ++Index)
	{
		if (!Bounds[Index].ExpandBy(Nearest).IsInside(P))
		{
			continue;
		}
		const TArray<FVector2D>& Corners = Fences()[Index].Corners;
		for (int32 Corner = 1; Corner < Corners.Num(); ++Corner)
		{
			const FVector2D Leg = Corners[Corner] - Corners[Corner - 1];
			const double T = FMath::Clamp(FVector2D::DotProduct(P - Corners[Corner - 1], Leg) / FMath::Max(Leg.SizeSquared(), 1.0e-6), 0.0, 1.0);
			Nearest = FMath::Min(Nearest, FVector2D::Distance(P, Corners[Corner - 1] + Leg * T));
		}
	}
	return Nearest;
}

void IronveilMapPlotFences::Build(FIronveilMapKit& Kit, const FString& MergeRoot)
{
	using namespace IronveilMapPlotFencesDetail;
	// Its own stream, so nothing placed after it changes its picks.
	FRandomStream Random(2071);
	double Length = 0.0;
	for (const FFence& Fence : Fences())
	{
		Merged(Kit, MergeRoot, *FString::Printf(TEXT("SL_Plot_%s"), Fence.Name), [&]() { Lay(Kit, Fence, Random); });
		for (int32 Index = 1; Index < Fence.Corners.Num(); ++Index)
		{
			Length += FVector2D::Distance(Fence.Corners[Index - 1], Fence.Corners[Index]);
		}
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d fences round the plots, %.0f m of them."), Fences().Num(), Length);
}

TArray<IronveilMapPlotFences::FWalk> IronveilMapPlotFences::Walks()
{
	return {
		{ TEXT("Plots: the grazing, in at its gate, up to the pen and out by the lane"), { { 641.5, 717.5 }, { 641.4, 728.0 }, { 647.6, 742.0 }, { 648.2, 756.5 }, { 646.0, 760.4 } } },
		{ TEXT("Plots: the kitchen ground, in off the lane and out toward the road"), { { 655.0, 742.5 }, { 663.0, 742.5 }, { 676.0, 729.6 }, { 683.0, 727.0 }, { 683.0, 719.6 } } },
		{ TEXT("Plots: over the High Field's plough and through its ditch"), { { 697.0, 757.6 }, { 692.0, 766.0 }, { 684.0, 771.0 }, { 676.0, 783.0 }, { 676.0, 796.0 }, { 668.0, 806.0 }, { 655.0, 806.0 } } },
		{ TEXT("Plots: the rough ground, in off the farm track and round to the ruin"), { { 759.0, 778.6 }, { 754.4, 784.6 }, { 752.0, 796.0 }, { 753.0, 806.0 }, { 760.0, 812.5 } } },
		{ TEXT("Plots: the orchard, in at its gate and over the ditch"), { { 827.0, 714.0 }, { 827.0, 705.5 }, { 831.6, 700.8 }, { 829.0, 695.5 }, { 828.0, 687.0 } } },
		{ TEXT("Plots: the rank strip, in at its gate and out where the rails are down"), { { 664.2, 706.0 }, { 664.2, 700.2 }, { 678.0, 700.2 }, { 687.0, 698.5 }, { 687.0, 705.5 } } },
		{ TEXT("Plots: the hay below the road, in at its gate and out on to the lane"), { { 641.5, 703.0 }, { 641.5, 698.0 }, { 638.5, 690.0 }, { 644.0, 685.6 }, { 650.5, 688.0 }, { 653.6, 688.4 } } },
		{ TEXT("Plots: the stubble by the track, in at the foot and out at the head"), { { 757.0, 754.5 }, { 758.7, 758.7 }, { 758.4, 764.0 }, { 772.0, 768.0 }, { 794.0, 780.0 }, { 798.0, 785.5 }, { 798.0, 792.0 } } },
	};
}
