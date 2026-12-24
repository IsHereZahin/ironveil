#include "IronveilMapGroundPlots.h"

namespace IronveilMapSliceDetail
{
	/** The slice's own noise (IronveilMapSlice.cpp): the old hedges wander by it, and their banks must lie under them. */
	double Noise(const FVector2D& P, int32 Seed);
}

namespace IronveilMapPlots
{
	namespace
	{
		using IronveilMapSliceDetail::Noise;

		double Ramp(double Low, double High, double Value)
		{
			return FMath::SmoothStep(Low, High, Value);
		}

		FVector2D Spun(const FVector2D& P, double Degrees)
		{
			const double Angle = FMath::DegreesToRadians(Degrees);
			return FVector2D(P.X * FMath::Cos(Angle) - P.Y * FMath::Sin(Angle), P.X * FMath::Sin(Angle) + P.Y * FMath::Cos(Angle));
		}

		/** Where a point lies by a line: how far off, on which side (above 0 to its left) and how far along. */
		struct FHit
		{
			double Distance = 1.0e6;
			double Side = 1.0e6;
			double Along = 0.0;
			double Left = 0.0;
		};

		/**
		 * A line across the land through Corners (map metres), wandering a metre or so off the ruled one: by Seed's noise read
		 * 11 m apart, which for Seed 72 is how the old hedges wander (IronveilMapSlice), so a bank lies under its hedge.
		 */
		struct FLine
		{
			TArray<FVector2D> Points;
			FBox2D Bounds = FBox2D(ForceInit);

			FLine(TConstArrayView<FVector2D> Corners, int32 Seed, double Wander)
			{
				constexpr double Step = 2.0;
				for (int32 Index = 1; Index < Corners.Num(); ++Index)
				{
					const FVector2D Leg = Corners[Index] - Corners[Index - 1];
					const FVector2D Way = Leg.GetSafeNormal();
					const int32 Count = FMath::Max(1, FMath::RoundToInt(Leg.Size() / Step));
					for (int32 Part = Index == 1 ? 0 : 1; Part <= Count; ++Part)
					{
						const FVector2D On = FMath::Lerp(Corners[Index - 1], Corners[Index], static_cast<double>(Part) / Count);
						Points.Add(On + FVector2D(-Way.Y, Way.X) * Wander * (Noise(On / 11.0, Seed) - 0.5));
						Bounds += Points.Last();
					}
				}
				Bounds = Bounds.ExpandBy(9.0);
			}

			FHit Find(const FVector2D& P) const
			{
				FHit Hit;
				if (!Bounds.IsInside(P))
				{
					return Hit;
				}
				double Length = 0.0;
				double Best = 1.0e12;
				for (int32 Index = 1; Index < Points.Num(); ++Index)
				{
					const FVector2D AB = Points[Index] - Points[Index - 1];
					const FVector2D AP = P - Points[Index - 1];
					const double Leg = AB.Size();
					const double T = FMath::Clamp(FVector2D::DotProduct(AP, AB) / (Leg * Leg), 0.0, 1.0);
					const double Squared = (AP - AB * T).SizeSquared();
					if (Squared < Best)
					{
						Best = Squared;
						Hit.Along = Length + Leg * T;
						Hit.Side = FVector2D::CrossProduct(AB, AP) >= 0.0 ? 1.0 : -1.0;
					}
					Length += Leg;
				}
				Hit.Distance = FMath::Sqrt(Best);
				Hit.Side *= Hit.Distance;
				Hit.Left = FMath::Min(Hit.Along, Length - Hit.Along);
				return Hit;
			}
		};

		/** An edge between plots. Offsets are across the line, above 0 to the left of its direction. */
		struct FEdge
		{
			FLine Line;
			/** A bank on the line: its height (cm) and half width (m). */
			double Bank = 0.0;
			double Half = 1.7;
			/** A ditch beside it (cm deep), DitchAt metres across from the line. */
			double Ditch = 0.0;
			double DitchAt = 0.0;
			/** How much lower the land lies on the right of the line than on its left (cm), evened out 8 m from it. */
			double Step = 0.0;
			/** How much of the bank's or the step's face is scraped bare (0 to 1). */
			double Bare = 0.3;
			int32 Seed = 0;
		};

		const TArray<FEdge>& Edges()
		{
			auto Hedge = [](TConstArrayView<FVector2D> Corners) { return FLine(Corners, 72, 3.2); };
			static const TArray<FEdge> All = {
				// The lane's west side: the big bank with its ditch.
				{ Hedge({ { 650.0, 717.0 }, { 651.5, 760.0 }, { 651.0, 812.0 }, { 646.0, 872.0 } }), 45.0, 1.7, 36.0, 3.1, 0.0, 0.4, 700 },
				// The root ground's north side, under its old wire.
				{ FLine({ { 659.0, 752.5 }, { 690.0, 752.5 } }, 73, 1.6), 56.0, 1.6, 0.0, 0.0, 0.0, 0.3, 701 },
				// The plough's bank along the back lane, turning north with it round to the paddock.
				{ Hedge({ { 659.5, 761.4 }, { 689.0, 761.2 }, { 697.0, 764.4 }, { 701.2, 770.0 }, { 702.6, 777.0 } }), 60.0, 1.6, 0.0, 0.0, 0.0, 0.35, 718 },
				// The High Field's two halves: a wet ditch, its spoil on the south.
				{ FLine({ { 658.0, 788.0 }, { 704.0, 787.5 } }, 74, 2.4), 0.0, 1.5, 46.0, 0.0, 0.0, 0.2, 702 },
				{ FLine({ { 659.0, 785.2 }, { 702.0, 784.8 } }, 74, 2.4), 30.0, 1.4, 0.0, 0.0, 0.0, 0.5, 703 },
				// The paddock's west bank, with its two trees.
				{ FLine({ { 706.5, 775.0 }, { 707.5, 812.0 } }, 75, 1.6), 46.0, 1.6, 0.0, 0.0, 0.0, 0.7, 704 },
				// Its east: a ditch beside the hedge.
				{ Hedge({ { 731.0, 771.0 }, { 734.0, 806.0 } }), 0.0, 1.5, 36.0, -2.4, 0.0, 0.2, 705 },
				// The north sides: a step in the land under the hedge, ploughed down against it over the years.
				{ Hedge({ { 612.0, 822.0 }, { 655.0, 816.5 }, { 706.0, 816.5 }, { 733.0, 812.0 } }), 0.0, 1.5, 0.0, 0.0, 42.0, 0.55, 706 },
				{ Hedge({ { 607.0, 724.0 }, { 611.0, 775.0 }, { 604.0, 846.0 } }), 30.0, 1.6, 0.0, 0.0, 0.0, 0.2, 707 },
				{ Hedge({ { 615.0, 771.0 }, { 647.0, 766.0 } }), 36.0, 1.6, 0.0, 0.0, 0.0, 0.3, 708 },
				{ Hedge({ { 610.0, 872.0 }, { 656.0, 860.0 }, { 692.0, 853.0 } }), 28.0, 1.7, 0.0, 0.0, 0.0, 0.2, 709 },
				// South of the road.
				{ Hedge({ { 664.0, 690.0 }, { 752.0, 690.0 } }), 36.0, 1.5, 0.0, 0.0, 0.0, 0.3, 710 },
				{ Hedge({ { 812.0, 690.0 }, { 862.0, 690.0 } }), 0.0, 1.5, 40.0, 2.5, 0.0, 0.3, 711 },
				{ Hedge({ { 809.0, 685.0 }, { 809.0, 656.0 } }), 40.0, 1.4, 0.0, 0.0, 0.0, 0.6, 712 },
				{ Hedge({ { 846.0, 731.0 }, { 849.0, 752.0 }, { 845.0, 763.0 } }), 45.0, 1.7, 0.0, 0.0, 0.0, 0.5, 713 },
				{ Hedge({ { 866.0, 708.0 }, { 867.0, 680.0 }, { 865.0, 648.0 } }), 30.0, 1.6, 0.0, 0.0, 0.0, 0.3, 714 },
				{ Hedge({ { 883.0, 713.0 }, { 885.0, 690.0 }, { 882.0, 664.0 }, { 880.0, 646.0 } }), 48.0, 1.7, 0.0, 0.0, 0.0, 0.4, 766 },
				{ Hedge({ { 657.0, 700.0 }, { 657.5, 660.0 }, { 655.0, 646.0 } }), 38.0, 1.5, 0.0, 0.0, 0.0, 0.4, 715 },
				{ Hedge({ { 606.0, 668.0 }, { 653.0, 671.0 } }), 0.0, 1.5, 34.0, 2.3, 0.0, 0.2, 716 },
				// The rough ground's north side, from the farm track's bend to the ruin.
				{ Hedge({ { 776.0, 801.4 }, { 763.0, 807.6 }, { 751.0, 813.4 } }), 55.0, 1.6, 0.0, 0.0, 0.0, 0.4, 719 },
				// Under the orchard's fence, the rank strip's and the one at the head of the track's stubble.
				{ FLine({ { 813.6, 709.2 }, { 835.0, 710.4 }, { 857.0, 711.9 } }, 77, 0.6), 42.0, 1.4, 0.0, 0.0, 0.0, 0.3, 727 },
				{ FLine({ { 658.6, 701.6 }, { 684.0, 702.2 }, { 706.6, 703.0 } }, 77, 0.6), 34.0, 1.4, 0.0, 0.0, 0.0, 0.2, 728 },
				{ FLine({ { 787.0, 788.7 }, { 809.0, 782.2 } }, 77, 0.6), 50.0, 1.5, 0.0, 0.0, 0.0, 0.4, 729 },
				// The baulk down the middle of the Long Field.
				{ FLine({ { 707.6, 686.0 }, { 707.0, 646.0 } }, 76, 1.8), 22.0, 1.5, 0.0, 0.0, 0.0, 0.15, 717 },
			};
			return All;
		}

		/** The lanes: two wheel ruts and the grass between them. */
		const TArray<FLine>& Lanes()
		{
			static const TArray<FLine> All = {
				// The back lane, off the farm track behind the farm and the root ground to the western fields.
				FLine({ { 747.5, 768.0 }, { 736.0, 771.5 }, { 722.0, 773.0 }, { 709.0, 772.5 }, { 703.0, 767.0 }, { 698.0, 759.5 }, { 690.0, 757.0 }, { 672.0, 756.5 }, { 655.0, 758.5 }, { 640.0, 761.5 }, { 622.0, 762.5 },
					{ 597.0, 767.0 } }, 77, 1.8),
				// The field lane from the country road up to the wood, and its other half south to the fields' foot.
				FLine({ { 654.5, 711.5 }, { 654.6, 735.0 }, { 654.7, 760.0 }, { 654.3, 790.0 }, { 654.0, 812.0 }, { 652.0, 838.0 }, { 649.5, 868.0 } }, 72, 3.2),
				FLine({ { 653.5, 705.0 }, { 653.6, 690.0 }, { 653.3, 672.0 }, { 651.0, 650.0 }, { 649.5, 640.0 } }, 72, 3.2),
			};
			return All;
		}

		/** The ways people and beasts walk, a stride wide. */
		const TArray<FLine>& Paths()
		{
			static const TArray<FLine> All = {
				// The barn's apron to the water tower's gate, clear of what stands along the barn's end, and off it to the hay shelter.
				FLine({ { 807.8, 743.5 }, { 808.6, 751.0 }, { 808.9, 763.0 }, { 809.2, 774.5 } }, 80, 1.0),
				FLine({ { 808.8, 764.0 }, { 801.5, 759.5 }, { 797.0, 759.3 } }, 80, 0.8),
				// From the hedge gate behind the garage and the cottage round to the road.
				FLine({ { 760.5, 694.0 }, { 768.0, 695.2 }, { 777.0, 695.6 }, { 784.0, 693.8 }, { 797.0, 693.6 }, { 803.0, 698.0 }, { 806.0, 706.0 }, { 808.0, 715.0 } }, 81, 1.0),
				// The short cut from the gate to the bus shelter.
				FLine({ { 758.0, 692.3 }, { 748.0, 699.0 }, { 740.0, 704.2 }, { 736.2, 706.3 } }, 82, 1.4),
				// The pump house, down the baulk to the fields' foot; off it to the bales.
				FLine({ { 714.5, 702.0 }, { 711.5, 694.0 }, { 709.9, 688.0 }, { 709.6, 666.0 }, { 709.0, 640.0 } }, 83, 0.8),
				// From the shop's side, clear of its pallets, past the lean-to's low eave to the barn; and from the lean-to to the road.
				FLine({ { 769.6, 730.3 }, { 773.0, 730.0 }, { 777.0, 730.6 }, { 782.0, 732.0 }, { 785.6, 736.4 }, { 790.5, 739.5 } }, 84, 0.6),
				FLine({ { 778.5, 731.0 }, { 779.5, 720.0 } }, 84, 0.8),
				// The farm track over the rough meadow to the wood.
				FLine({ { 757.0, 780.0 }, { 748.0, 792.0 }, { 738.0, 806.0 }, { 727.0, 820.0 }, { 718.0, 838.0 }, { 712.0, 857.0 } }, 85, 2.2),
				// Beasts across the hay meadow, and from the south lane westward.
				FLine({ { 654.5, 759.0 }, { 640.0, 775.0 }, { 625.0, 792.0 }, { 612.0, 812.0 }, { 602.0, 828.0 } }, 86, 2.6),
				FLine({ { 653.8, 688.0 }, { 640.0, 684.0 }, { 622.0, 683.0 }, { 602.0, 680.0 } }, 86, 2.6),
				// The country road to the wood, through the eastern hedge.
				FLine({ { 857.5, 725.0 }, { 850.0, 741.0 }, { 842.0, 757.0 }, { 836.0, 769.0 } }, 87, 1.8),
				// From the allotment's gate slantwise to the road, and on along the tarmac: a path kept to the narrow verge lay as a
				// brown band before the farm's whole front (2026-12-24).
				FLine({ { 699.5, 722.5 }, { 703.5, 720.6 }, { 709.0, 718.6 } }, 88, 0.5),
				// The farm's back path on to the lane.
				FLine({ { 724.5, 762.0 }, { 723.0, 772.5 } }, 88, 0.6),
			};
			return All;
		}

		/** Ground worn bare where ways meet, beasts stand and wheels turn: the middle, how far out and how much. */
		struct FWorn
		{
			FVector2D Center;
			double Reach;
			double Share;
			double Damp;
		};

		const FWorn Spots[] = {
			{ { 654.4, 758.6 }, 3.4, 0.8, 0.35 }, { { 654.5, 714.0 }, 3.4, 0.85, 0.0 }, { { 653.5, 703.0 }, 3.2, 0.85, 0.0 }, { { 746.0, 768.4 }, 3.6, 0.8, 0.2 }, { { 709.6, 769.6 }, 2.2, 0.7, 0.0 },
			{ { 719.0, 761.0 }, 3.8, 0.75, 0.0 }, { { 808.3, 775.0 }, 2.6, 0.8, 0.0 }, { { 797.5, 760.2 }, 3.6, 0.8, 0.0 }, { { 759.5, 691.5 }, 3.8, 0.85, 0.3 }, { { 714.5, 702.0 }, 2.0, 0.8, 0.0 },
			{ { 779.0, 731.6 }, 3.2, 0.8, 0.0 }, { { 857.0, 727.0 }, 2.2, 0.7, 0.0 },
			// Round what stands in the plots: the pen's trough, the ruin, the clamp for silage, the field shelter, the old trough.
			{ { 641.5, 753.0 }, 4.4, 0.95, 0.5 }, { { 648.2, 752.6 }, 2.4, 0.85, 0.35 }, { { 744.5, 811.0 }, 3.4, 0.6, 0.0 }, { { 741.5, 776.0 }, 6.2, 0.9, 0.3 }, { { 672.0, 696.0 }, 4.4, 0.9, 0.3 }, { { 832.0, 741.0 }, 3.2, 0.9, 0.5 },
			// In the plots' gates, where every hoof and wheel goes through.
			{ { 641.5, 722.8 }, 2.6, 0.85, 0.2 }, { { 658.5, 742.5 }, 2.6, 0.85, 0.3 }, { { 754.4, 784.4 }, 2.4, 0.8, 0.0 }, { { 827.0, 709.6 }, 2.4, 0.8, 0.0 }, { { 664.2, 701.8 }, 2.4, 0.8, 0.0 },
			{ { 759.0, 758.7 }, 2.4, 0.8, 0.0 }, { { 798.0, 785.5 }, 2.2, 0.75, 0.0 }, { { 641.5, 698.0 }, 2.4, 0.8, 0.0 },
			// Where a trailer is swung round beside the barn's drive.
			{ { 807.0, 735.0 }, 2.6, 0.75, 0.0 },
			// The lee of the High Field's tree, where the sheep lie up.
			{ { 690.0, 776.0 }, 4.6, 0.7, 0.0 },
		};

		/** Rank growth the mower has gone round: beside the barn's drive, the shop's back, the back lane's bend and the waste ground by the bus shelter. The middle, and how far out. */
		struct FRank
		{
			FVector2D Center;
			double Reach;
		};

		const FRank Ranks[] = { { { 793.5, 729.5 }, 3.4 }, { { 809.5, 727.5 }, 3.0 }, { { 796.5, 735.0 }, 2.2 }, { { 768.5, 747.0 }, 2.4 }, { { 705.6, 761.8 }, 3.0 }, { { 703.2, 755.6 }, 2.2 },
			{ { 722.0, 697.5 }, 3.6 }, { { 729.5, 701.0 }, 2.6 }, { { 744.5, 694.8 }, 3.0 } };

		/** 1 inside a plot from how far outside it a point lies (metres, below 0 inside), its edge wandering a metre or so either way and feathered over a metre and a half. */
		double Within(const FVector2D& P, double Outside)
		{
			return 1.0 - Ramp(-0.8, 0.8, Outside + 3.0 * (Noise(P / 9.0, 720) - 0.5) + 1.6 * (Noise(P / 2.4, 721) - 0.5));
		}

		double Inside(const FVector2D& P, double West, double South, double East, double North)
		{
			return Within(P, FMath::Max3(West - P.X, P.X - East, FMath::Max(South - P.Y, P.Y - North)));
		}

		/** The rough ground between the silage clamp and the ruin: a corner cut off by the farm track's bank and by the hedge from the track's bend to the ruin. */
		double RoughCorner(const FVector2D& P)
		{
			const double Track = FVector2D::DotProduct(P - FVector2D(747.0, 779.2), FVector2D(0.589, -0.808));
			const double Hedge = FVector2D::DotProduct(P - FVector2D(776.0, 801.4), FVector2D(0.432, 0.902));
			return Within(P, FMath::Max3(742.6 - P.X, Track, Hedge));
		}

		/** The wall from (780.1, 756) to (780.1, 765.6), built in IronveilMapFarmland. */
		const FVector2D YardWallMiddle(780.1, 760.8);
		constexpr double YardWallHalf = 4.8;
		const FVector2D ClampAt(672.0, 735.0);
		constexpr double ClampHalf = 4.2;
		/** Tipped at the ploughed plot's headland beside its track, for the spring. */
		const FVector2D MuckAt(769.5, 661.0);
		constexpr double MuckHalf = 3.4;
		/** A dry pit in the corn, dug for marl long ago and ploughed round ever since: the only cover out in that field. */
		const FVector2D PitAt(716.0, 617.0);
		constexpr double PitHalf = 3.8;

		void Measure(const FVector2D& P, FLand& Out)
		{
			Out = FLand();
			const double Ragged = 0.6 * Noise(P / 0.95, 722) + 0.4 * Noise(P / 0.34, 723) - 0.5;

			// The ways.
			double Lane = 1.0e6;
			for (const FLine& Line : Lanes())
			{
				const FHit Hit = Line.Find(P);
				if (Hit.Distance > 9.0)
				{
					continue;
				}
				Lane = FMath::Min(Lane, Hit.Distance);
				// Soft lengths where both ruts are open earth, dry ones where the grass has nearly closed over them.
				const double Soft = Ramp(0.3, 0.6, Noise(FVector2D(Hit.Along / 9.0, 0.5), 724));
				// Run out over the last metres: a round of the line's end would join the two ruts in a loop.
				const double Ends = Ramp(0.0, 4.0, Hit.Left + 1.5 * Ragged);
				const double Rut = Ends * (1.0 - Ramp(0.08, 0.56, FMath::Abs(Hit.Distance - 0.8) + 0.5 * Ragged + 0.4 * (Noise(P / 1.8, 729) - 0.5)));
				const double Beside = Ends * (1.0 - Ramp(1.2, 2.0, Hit.Distance + 0.8 * Ragged)) * Ramp(0.42, 0.66, Noise(P / 2.6, 725));
				Out.Trodden = FMath::Max(Out.Trodden, FMath::Max(Rut, 0.8 * Beside));
				Out.Earth = FMath::Max(Out.Earth, FMath::Max(Rut * (0.66 + 0.34 * Soft), Beside * (0.45 + 0.4 * Soft)));
				Out.Damp = FMath::Max(Out.Damp, 0.4 * Rut * Soft * Ramp(0.5, 0.8, Noise(P / 5.0, 726)));
				// Sunk a little into the land by a hundred years of carts.
				Out.Carve -= 9.0 * FMath::Exp(-FMath::Square(Hit.Distance / 1.7));
				// Knee high along its sides, in lengths, where neither wheels nor the mower come.
				Out.Stand = FMath::Max(Out.Stand, 0.95 * Ends * Ramp(2.0, 2.7, Hit.Distance + 0.5 * Ragged) * (1.0 - Ramp(3.1, 4.4, Hit.Distance + 0.9 * Ragged)) * Ramp(0.48, 0.6, Noise(FVector2D(Hit.Along / 6.5, Hit.Side > 0.0 ? 3.5 : 7.5), 761)));
				// The grass on its crown and shoulders kept short and dry by dust and wheels.
				Out.Dry = FMath::Max(Out.Dry, 0.25 * (1.0 - Ramp(1.8, 3.2, Hit.Distance)));
			}
			double Path = 1.0e6;
			for (const FLine& Line : Paths())
			{
				const FHit Hit = Line.Find(P);
				if (Hit.Distance > 9.0)
				{
					continue;
				}
				Path = FMath::Min(Path, Hit.Distance);
				const double Wide = 0.22 + 0.22 * Noise(FVector2D(Hit.Along / 6.0, 0.5), 727);
				const double Tread = 1.0 - Ramp(Wide, Wide + 0.42, Hit.Distance + 0.4 * Ragged);
				Out.Trodden = FMath::Max(Out.Trodden, Tread);
				Out.Earth = FMath::Max(Out.Earth, Tread * (0.68 + 0.32 * Noise(FVector2D(Hit.Along / 5.0, 1.5), 728)));
				Out.Dry = FMath::Max(Out.Dry, 0.2 * (1.0 - Ramp(0.6, 1.6, Hit.Distance)));
			}

			// The edges. A lane goes through a bank on the level and a path has worn it half down.
			const double Kept = Ramp(1.5, 3.8, Lane) * (0.35 + 0.65 * Ramp(0.5, 2.0, Path));
			for (const FEdge& Edge : Edges())
			{
				const FHit Hit = Edge.Line.Find(P);
				if (Hit.Distance > 9.0)
				{
					continue;
				}
				const double Ends = Ramp(0.0, 3.5, Hit.Left);
				const double Long = Noise(FVector2D(Hit.Along / 8.0, 0.5), Edge.Seed);
				const double Fine = Noise(P / 1.9, Edge.Seed + 40) - 0.5;
				if (Edge.Bank > 0.0)
				{
					const double Rise = FMath::Exp(-FMath::Square(Hit.Distance / Edge.Half)) * Ends * Kept;
					Out.Carve += Edge.Bank * (0.75 + 0.5 * Long + 0.25 * Fine) * Rise;
					// Scraped by sheep and rabbits on its flanks, in lengths; dry grass along its crown.
					const double Flank = Ramp(0.4, 0.8, Hit.Distance + 0.5 * Ragged) * (1.0 - Ramp(1.5, 2.1, Hit.Distance + 0.7 * Ragged));
					Out.Earth = FMath::Max(Out.Earth, 0.9 * Flank * Ends * Ramp(1.0 - Edge.Bare, 1.15 - Edge.Bare, Noise(FVector2D(Hit.Along / 5.0, Hit.Side > 0.0 ? 2.5 : 5.5), Edge.Seed + 80) + 0.3 * Fine));
					Out.Dry = FMath::Max(Out.Dry, 0.55 * Rise);
				}
				if (Edge.Ditch > 0.0)
				{
					const double Off = FMath::Abs(Hit.Side - Edge.DitchAt);
					const double Deep = (1.0 - Ramp(0.0, 1.6, Off)) * Ends * Kept;
					Out.Carve -= Edge.Ditch * (0.8 + 0.4 * Long) * Deep;
					Out.Damp = FMath::Max(Out.Damp, 0.6 * (1.0 - Ramp(0.3, 1.1, Off + 0.5 * Ragged)) * Ends * Kept * Ramp(0.3, 0.6, Long));
					Out.Dry = FMath::Min(Out.Dry, -0.5 * Deep);
					Out.Stand = FMath::Max(Out.Stand, 0.9 * (1.0 - Ramp(0.7, 1.9, Off + 1.2 * Ragged)) * Ends * Kept * Ramp(0.32, 0.5, Noise(P / 3.0, Edge.Seed + 120)));
				}
				if (Edge.Step > 0.0)
				{
					const double Across = Hit.Side / 1.1;
					Out.Carve += 0.5 * Edge.Step * Across / FMath::Sqrt(1.0 + Across * Across) * FMath::Exp(-FMath::Square(Hit.Distance / 6.5)) * Ends * Kept;
					const double Face = 1.0 - Ramp(0.5, 1.2, Hit.Distance + 0.7 * Ragged);
					Out.Earth = FMath::Max(Out.Earth, 0.9 * Face * Ends * Kept * Ramp(1.0 - Edge.Bare, 1.15 - Edge.Bare, Noise(FVector2D(Hit.Along / 5.0, 2.5), Edge.Seed + 80) + 0.3 * Fine));
				}
				// Rank grass at the foot either side, in lengths with gaps.
				const double Foot = Ramp(1.0, 1.7, Hit.Distance + 0.6 * Ragged) * (1.0 - Ramp(2.4, 3.6, Hit.Distance + 1.2 * Ragged));
				Out.Stand = FMath::Max(Out.Stand, 0.95 * Foot * Ends * Ramp(0.4, 0.58, Noise(FVector2D(Hit.Along / 6.0, Hit.Side > 0.0 ? 8.5 : 11.5), Edge.Seed + 80)));
				Out.Edge = FMath::Max(Out.Edge, (1.0 - Ramp(1.0, 3.0, Hit.Distance)) * Ends);
			}

			// The plots' own grounds, their patches read through a wandering grid so that none has a straight side.
			const FVector2D Strayed = P + FVector2D(Noise(P / 3.4, 740) - 0.5, Noise(P / 3.4, 741) - 0.5) * 3.4 + FVector2D(Noise(P / 1.1, 742) - 0.5, Noise(P / 1.1, 743) - 0.5) * 0.9;
			const double Broad = 0.62 * Noise(Spun(Strayed, 17.0) / 7.5, 730) + 0.38 * Noise(Spun(Strayed, 49.0) / 2.9, 731);
			const double Other = 0.62 * Noise(Spun(Strayed, -28.0) / 8.5, 732) + 0.38 * Noise(Spun(Strayed, 9.0) / 2.5, 733);
			// Feet and wheels stray off a way before they take to open grass.
			const double Near = FMath::Max(1.0 - Ramp(1.5, 8.0, Path), 1.0 - Ramp(2.0, 9.0, Lane));
			const double Grazed = Inside(P, 611.0, 723.0, 647.5, 757.0);
			const double Roots = Inside(P, 660.0, 726.0, 689.5, 750.5);
			// Two hay grounds: the meadow behind the grazing, and the one below the road, whose north side follows its fence.
			const double FarHay = Inside(P, 612.5, 774.0, 648.0, 814.5);
			const double NearHay = Within(P, FMath::Max3(609.5 - P.X, P.X - 649.4, FMath::Max(674.8 - P.Y, FVector2D::DotProduct(P - FVector2D(630.0, 695.0), FVector2D(-0.15, 0.989)))));
			const double Hay = FMath::Max(FarHay, NearHay);
			const double Rushy = Inside(P, 658.0, 790.0, 704.5, 814.0);
			const double Paddock = Inside(P, 709.5, 775.5, 729.5, 810.0);
			const double Rough = RoughCorner(P);
			const double East = Inside(P, 821.0, 733.0, 844.5, 767.0);
			const double Orchard = Inside(P, 814.0, 694.8, 857.0, 709.0);
			const double Strip = Inside(P, 659.5, 692.0, 706.8, 701.6);
			// Laid open when the woods were cleared (2026-12-24): the pasture up the saddle, and the field below the Long Field.
			const double Saddle = Inside(P, 659.5, 822.0, 756.5, 872.0);
			const double FromPit = FVector2D((P.X - PitAt.X) / 1.25, P.Y - PitAt.Y).Size() + 1.5 * (Noise(P / 2.6, 769) - 0.5);
			const double Corn = Inside(P, 675.0, 603.0, 748.0, 634.5) * Ramp(5.6, 6.6, FromPit);
			// Out in the common grass: rank stands 3 to 6 m across, and scrapes, most of them by the ways.
			// Worn through only at their hearts and grass standing in islands all over them, running out thin over some metres: filled
			// to a drawn edge they lay on the land like a map's countries (2026-12-24).
			const double Islands = 0.6 * Noise(Spun(P, 33.0) / 1.45, 746) + 0.4 * Noise(P / 0.6, 747);
			double Stand = 0.9 * Ramp(0.545, 0.655, Broad + 0.12 * (Islands - 0.5));
			auto Worn = [Islands](double Low, double High, double Value) { return FMath::Clamp(0.92 * Ramp(Low, High, Value) - 0.62 * Ramp(0.44, 0.7, Islands), 0.0, 1.0); };
			double Scrape = Worn(0.525, 0.78, Other + 0.07 * Ragged - 0.065 + 0.12 * Near);
			double Dry = 0.0;
			double Damp = 0.0;

			// Bitten short between the tussocks the cattle leave, greener where they have dunged it.
			const double Tussock = 0.6 * Noise(Spun(P, 31.0) / 2.7, 755) + 0.4 * Noise(P / 1.15, 756);
			Stand = FMath::Lerp(Stand, 0.95 * Ramp(0.545, 0.625, Tussock), Grazed);
			Scrape = FMath::Lerp(Scrape, Worn(0.49, 0.75, Other + 0.07 * Ragged), Grazed);
			Dry = FMath::Lerp(Dry, FMath::Lerp(-0.3, 0.45, Ramp(0.42, 0.62, Broad)), Grazed);

			// Ridges 1.5 m apart up and down the slope, the greens on them (IronveilMapSlice), and weeds closing over those already cleared, to the east.
			const double Ridge = 0.5 + 0.5 * FMath::Cos(UE_DOUBLE_TWO_PI * (P.X + 0.5 * (Noise(P / 6.0, 734) - 0.5)) / 1.5);
			const double Weedy = Ramp(0.44, 0.6, Broad) * Ramp(676.0, 683.0, P.X + 6.0 * (Broad - 0.5));
			Stand = FMath::Lerp(Stand, 0.75 * Weedy * Ramp(0.5, 0.62, Other), Roots);
			Scrape = FMath::Lerp(Scrape, 0.92 * FMath::Max(1.0 - Weedy, Ramp(0.35, 0.75, Ridge)), Roots);
			Damp = FMath::Lerp(Damp, 0.3 + 0.36 * (1.0 - Ridge), Roots);
			Dry = FMath::Lerp(Dry, -0.2, Roots);

			// Mown in swathes 3.6 m wide, a row of hay left down the middle of some; below the road raked together wider, the rows still waiting for the cart.
			const bool bRaked = NearHay > FarHay;
			const double Swathe = (Spun(P, bRaked ? 13.0 : -8.0).X + 0.9 * (Noise(P / 9.0, 735) - 0.5)) / (bRaked ? 5.2 : 3.6);
			const double Band = Ramp(-0.35, 0.35, FMath::Sin(UE_DOUBLE_PI * Swathe));
			const double Row = 1.0 - Ramp(0.05, 0.13, FMath::Abs(FMath::Frac(Swathe) - 0.5) + 0.07 * Ragged);
			Stand = FMath::Lerp(Stand, 0.0, Hay);
			Scrape = FMath::Lerp(Scrape, 0.6 * Scrape, Hay);
			Dry = FMath::Lerp(Dry, FMath::Lerp(-0.4, 0.4, Band), Hay);
			const double Left = Noise(FVector2D(FMath::FloorToDouble(Swathe) * 3.7, P.Y / 7.0), 736);
			Out.Straw = Hay * 0.85 * Row * (bRaked ? Ramp(0.26, 0.38, Left) : Ramp(0.4, 0.6, Left));

			// Reeds in drifts, two ways waded through them, dark wet earth at their feet and rank grass in the bays between.
			const double Wade = FMath::Min(FMath::Abs(P.Y - 804.5 - 6.0 * (Noise(FVector2D(P.X / 10.0, 0.5), 759) - 0.5)), FMath::Abs(P.X - 677.0 - 6.0 * (Noise(FVector2D(P.Y / 9.0, 0.5), 760) - 0.5)));
			Out.Reeds = Rushy * Ramp(0.37, 0.46, 0.65 * Noise(Spun(P, -12.0) / 7.0, 757) + 0.35 * Noise(P / 2.1, 758)) * Ramp(0.5, 1.2, Wade + 0.4 * Ragged);
			Stand = FMath::Lerp(Stand, 0.8 * Ramp(0.42, 0.54, Broad) * (1.0 - Out.Reeds) * Ramp(0.6, 1.3, Wade), Rushy);
			Scrape = FMath::Lerp(Scrape, FMath::Max(0.72 * Out.Reeds, 0.55 * (1.0 - Ramp(0.3, 0.9, Wade + 0.5 * Ragged))), Rushy);
			Damp = FMath::Lerp(Damp, FMath::Max(0.66 * Out.Reeds, 0.5 * Ramp(0.42, 0.62, Other)), Rushy);
			Dry = FMath::Lerp(Dry, 0.1, Rushy);

			Stand = FMath::Lerp(Stand, 0.0, Paddock);
			Scrape = FMath::Lerp(Scrape, Worn(0.24, 0.52, Broad + 0.08 * Ragged), Paddock);
			Damp = FMath::Lerp(Damp, 0.55 * Ramp(0.58, 0.68, Other), Paddock);

			// Never cut: rank and gone to straw, more of it than not, open where the sheep lie.
			Stand = FMath::Lerp(Stand, 0.95 * Ramp(0.43, 0.52, Broad), Rough);
			Dry = FMath::Lerp(Dry, 0.5, Rough);

			// The orchard's turf, let grow in stands since the picking.
			Stand = FMath::Lerp(Stand, 0.9 * Ramp(0.55, 0.63, Broad), Orchard);
			Scrape = FMath::Lerp(Scrape, Worn(0.56, 0.82, Other + 0.07 * Ragged), Orchard);
			Dry = FMath::Lerp(Dry, FMath::Lerp(-0.25, 0.3, Ramp(0.4, 0.6, Other)), Orchard);

			// The strip nobody has a use for: tall and golden from end to end, a few bays in it.
			Stand = FMath::Lerp(Stand, 0.95 * Ramp(0.27, 0.37, Broad), Strip);
			Scrape = FMath::Lerp(Scrape, Worn(0.62, 0.86, Other + 0.07 * Ragged), Strip);
			Dry = FMath::Lerp(Dry, 0.75, Strip);

			Stand = FMath::Lerp(Stand, 0.9 * Ramp(0.52, 0.6, Broad), East);
			Scrape = FMath::Lerp(Scrape, Worn(0.5, 0.77, Other + 0.07 * Ragged), East);
			Dry = FMath::Lerp(Dry, 0.15, East);

			// Ploughed in strips for centuries and long back in grass: the ridges still lie in it, 8 m apart and bent as the teams
			// turned, dry on their backs, green and here and there rushy between them.
			const double Bent = Spun(P, 7.0).X + 3.2 * FMath::Sin(UE_DOUBLE_PI * (P.Y - 846.0) / 52.0) + 1.2 * (Noise(P / 14.0, 767) - 0.5);
			const double Back = 0.5 + 0.5 * FMath::Cos(UE_DOUBLE_TWO_PI * Bent / 8.2);
			Out.Carve += 28.0 * (Back - 0.5) * Saddle;
			Stand = FMath::Lerp(Stand, 0.9 * Ramp(0.78, 0.96, 1.0 - Back + 0.12 * Ragged) * Ramp(0.47, 0.57, Broad), Saddle);
			Scrape = FMath::Lerp(Scrape, Worn(0.56, 0.82, Other + 0.07 * Ragged), Saddle);
			Dry = FMath::Lerp(Dry, FMath::Lerp(-0.4, 0.42, Ramp(0.2, 0.8, Back + 0.3 * (Other - 0.5))), Saddle);

			// Winter corn a finger high: thin green lines on the brown, bare where it has not come up, and the wheelings through it.
			// Drilled due south, along the ground texture's own rows: aslant to them the lines broke into dashes from above.
			const double Drilled = P.X + 0.4 * (Noise(P / 11.0, 768) - 0.5);
			const double Wheels = 1.0 - Ramp(0.16, 0.46, FMath::Abs(12.6 * FMath::Abs(FMath::Frac(Drilled / 12.6) - 0.5) - 0.9) + 0.25 * Ragged);
			const double Soil = 0.46 - 0.3 * FMath::Cos(UE_DOUBLE_TWO_PI * Drilled / 1.56) + 0.5 * Ramp(0.6, 0.78, Broad) + 0.12 * Ragged;
			Stand = FMath::Lerp(Stand, 0.0, Corn);
			Scrape = FMath::Lerp(Scrape, FMath::Clamp(FMath::Max(Soil, 0.95 * Wheels), 0.0, 0.95), Corn);
			Damp = FMath::Lerp(Damp, 0.18 + 0.25 * Wheels, Corn);
			Dry = FMath::Lerp(Dry, -0.7, Corn);

			// The Long Field's baulk, and its western half with the clover coming through the stubble.
			const double OnField = (1.0 - Ramp(684.0, 687.0, P.Y)) * Ramp(641.0, 645.0, P.Y);
			Out.Unsown = OnField * (1.0 - Ramp(1.7, 2.6, FMath::Abs(P.X - 708.4) + 1.4 * (Noise(P / 5.0, 737) - 0.5)));
			const double Clover = OnField * Ramp(660.0, 663.0, P.X) * (1.0 - Ramp(705.0, 707.0, P.X));
			Dry = FMath::Lerp(Dry, -0.55, Clover);
			Scrape = FMath::Lerp(Scrape, 0.0, OnField * Ramp(660.0, 663.0, P.X) * (1.0 - Ramp(755.0, 758.0, P.X)));

			// Everywhere but on what is worked: patches 1 to 3 m across bleached to straw, and others the frost and the moles have
			// left half bare, so no turf lies in one even green (gate 2, 2026-12-24). They gather, a stretch of ground with many
			// next to one with hardly any: spread evenly they looked like a leopard's skin from the air.
			const double Turf = (1.0 - Roots) * (1.0 - Rushy) * (1.0 - OnField) * (1.0 - Corn);
			const double Bleached = 0.62 * Noise(Spun(P, 23.0) / 2.3, 753) + 0.38 * Noise(Spun(P, -37.0) / 0.95, 754);
			const double Thin = 0.62 * Noise(Spun(P, -19.0) / 2.0, 762) + 0.38 * Noise(P / 0.8, 763);
			const double Gathered = Ramp(0.3, 0.7, Noise(Spun(P, 31.0) / 15.0, 764));
			const double Pale = 0.68 - 0.17 * Ramp(0.3, 0.7, Noise(Spun(P, -11.0) / 19.0, 765));
			const double Threadbare = 0.8 - 0.21 * Gathered;
			Dry += 0.95 * Turf * Ramp(Pale, Pale + 0.11, Bleached);
			Scrape = FMath::Max(Scrape, 0.62 * Turf * Ramp(Threadbare, Threadbare + 0.1, Thin));

			for (const FRank& Rank : Ranks)
			{
				const double Off = FVector2D::Distance(P, Rank.Center) + 0.9 * Rank.Reach * (Noise(P / 2.4, 748) - 0.5) - Rank.Reach;
				const double Thick = 1.0 - Ramp(-1.0, 0.6, Off);
				Stand = FMath::Max(Stand, 0.9 * Thick);
				Scrape *= 1.0 - 0.85 * Thick;
			}
			for (const FWorn& Spot : Spots)
			{
				const double Off = FVector2D::Distance(P, Spot.Center) + 0.55 * Spot.Reach * (Noise(P / 3.1, 738) - 0.5) + 1.6 * Ragged - Spot.Reach;
				const double Bare = 1.0 - Ramp(-2.4, 1.6, Off);
				Scrape = FMath::Max(Scrape, Spot.Share * Bare * (1.0 - 0.7 * (1.0 - Bare) * Ramp(0.4, 0.62, Islands)));
				Stand *= 1.0 - Bare;
				Damp = FMath::Max(Damp, Spot.Damp * Bare * Ramp(0.45, 0.62, Other));
			}

			// The foot of the yard wall east of the arched hut: rain runs off the coping there and keeps a stride of it open and damp.
			const double FromWall = FVector2D(P.X - YardWallMiddle.X, FMath::Max(FMath::Abs(P.Y - YardWallMiddle.Y) - YardWallHalf, 0.0)).Size() + 0.45 * Ragged;
			if (FromWall < 1.0)
			{
				const double Foot = 1.0 - Ramp(0.35, 0.95, FromWall);
				Scrape = FMath::Max(Scrape, Foot * (0.68 + 0.3 * Noise(P / 1.7, 752)));
				Damp = FMath::Max(Damp, 0.45 * Foot);
				Stand *= 1.0 - Foot;
			}

			// The clamp: roots under straw under earth, half opened at its east end.
			const FVector2D By = P - ClampAt;
			const double Heap = FMath::Exp(-FMath::Square(By.Y / 1.9)) * (1.0 - Ramp(ClampHalf - 1.6, ClampHalf + 1.4, FMath::Abs(By.X)));
			Out.Carve += 125.0 * Heap;
			Scrape = FMath::Max(Scrape, 0.95 * Ramp(0.18, 0.5, Heap + 0.3 * Ragged));
			Stand *= 1.0 - Ramp(0.1, 0.4, Heap);
			Out.Straw = FMath::Max(Out.Straw, 0.8 * Heap * Ramp(2.4, 3.4, By.X + 0.8 * Ragged));

			// The muck heap: tipped load by load, so its back is uneven; dark, with straw in it.
			const FVector2D Off = Spun(P - MuckAt, 7.0);
			const double Muck = FMath::Exp(-FMath::Square(Off.X / 1.9)) * (1.0 - Ramp(MuckHalf - 1.6, MuckHalf + 1.5, FMath::Abs(Off.Y))) * (0.85 + 0.3 * Noise(P / 1.7, 744));
			if (Muck > 0.02)
			{
				const double Heaped = Ramp(0.1, 0.35, Muck + 0.2 * Ragged);
				Out.Carve += 118.0 * Muck;
				Out.Trodden = FMath::Max(Out.Trodden, Heaped);
				Out.Earth = FMath::Max(Out.Earth, 0.95 * Heaped);
				Out.Damp = FMath::Max(Out.Damp, 0.8 * Heaped);
				Out.Straw = FMath::Max(Out.Straw, 0.5 * Heaped * Ramp(0.55, 0.75, Noise(P / 0.9, 745)));
			}

			if (FromPit < 9.0)
			{
				// Its spoil in a low rim, rank grass on it and down its sides, the floor trodden by sheep.
				const double Rim = FMath::Exp(-FMath::Square((FromPit - 5.3) / 1.2));
				Out.Carve += 40.0 * Rim - 88.0 * (1.0 - Ramp(1.8, 4.7, FromPit));
				Stand = FMath::Max(Stand, 0.95 * Ramp(2.9, 3.6, FromPit) * (1.0 - Ramp(5.7, 6.8, FromPit)) * Ramp(0.36, 0.48, Noise(P / 2.2, 770)));
				Scrape = FMath::Max(Scrape, 0.85 * (1.0 - Ramp(2.0, 3.9, FromPit + 1.3 * Ragged)));
				Dry = FMath::Lerp(Dry, 0.4, Rim);
			}

			// Burnt black a stride round the saloon, further out here than there, and the grass killed brown for a metre or two past that.
			const FVector2D FromWreck = P - WreckAt;
			if (FromWreck.SizeSquared() < 49.0)
			{
				const double Facing = FMath::DegreesToRadians(static_cast<double>(WreckYaw));
				const FVector2D Ahead(FMath::Sin(Facing), FMath::Cos(Facing));
				const FVector2D Along(FMath::Abs(FVector2D::DotProduct(FromWreck, Ahead)), FMath::Abs(FVector2D::CrossProduct(FromWreck, Ahead)));
				const double Past = FVector2D(FMath::Max(Along.X - 2.15, 0.0), FMath::Max(Along.Y - 0.82, 0.0)).Size() + 1.1 * (Noise(P / 1.3, 750) - 0.5) + 0.45 * Ragged;
				const double Black = 1.0 - Ramp(0.5, 1.1, Past);
				const double Killed = 1.0 - Ramp(0.9, 2.7, Past);
				Out.Trodden = FMath::Max(Out.Trodden, Black);
				Out.Earth = FMath::Max(Out.Earth, Black);
				Out.Burnt = FMath::Max(Black * (0.86 + 0.14 * Noise(P / 0.5, 751)), 0.5 * Killed);
				Damp *= 1.0 - Killed;
				Dry += 1.6 * Killed;
			}

			const double Grown = 1.0 - Ramp(0.05, 0.4, Out.Trodden);
			Out.Stand = FMath::Max(Out.Stand, Stand) * Grown * (1.0 - Ramp(0.35, 0.75, Scrape));
			Out.Earth = FMath::Max(Out.Earth, Scrape);
			Out.Dry += Dry;
			Out.Kept = FMath::Max3(FMath::Max3(Grazed, Roots, Corn), FMath::Max3(Hay, Paddock, Saddle), FMath::Max(Orchard, Rushy));
			Out.Plot = FMath::Max3(Out.Kept, FMath::Max(Rough, Strip), East);
			Out.Hay = Hay;
			Out.Dug = FMath::Max(Roots, Corn);
			Out.Damp = FMath::Max(Out.Damp, Damp);
		}
	}

	const FLand& At(const FVector2D& P)
	{
		thread_local FVector2D Last(-1.0e9, -1.0e9);
		thread_local FLand Known;
		if (P != Last)
		{
			Measure(P, Known);
			Last = P;
		}
		return Known;
	}

	TArray<TArray<FVector2D>> Ways()
	{
		TArray<TArray<FVector2D>> Out;
		for (const TArray<FLine>* Lines : { &Lanes(), &Paths() })
		{
			for (const FLine& Line : *Lines)
			{
				TArray<FVector2D> Way;
				for (int32 Index = 0; Index < Line.Points.Num() - 2; Index += 4)
				{
					Way.Add(Line.Points[Index]);
				}
				Way.Add(Line.Points.Last());
				Out.Add(Way);
			}
		}
		return Out;
	}

	const TArray<FBox2D>& Heaps()
	{
		static const TArray<FBox2D> All = { FBox2D(ClampAt - FVector2D(ClampHalf - 0.6, 1.1), ClampAt + FVector2D(ClampHalf - 0.6, 1.1)),
			FBox2D(MuckAt - FVector2D(1.0, MuckHalf - 0.7), MuckAt + FVector2D(1.0, MuckHalf - 0.7)), FBox2D(PitAt - FVector2D(PitHalf, PitHalf), PitAt + FVector2D(PitHalf, PitHalf)) };
		return All;
	}
}
