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
				{ FLine({ { 659.0, 752.5 }, { 690.0, 752.5 } }, 73, 1.6), 30.0, 1.5, 0.0, 0.0, 0.0, 0.2, 701 },
				// The High Field's two halves: a wet ditch, its spoil on the south.
				{ FLine({ { 658.0, 788.0 }, { 704.0, 787.5 } }, 74, 2.4), 0.0, 1.5, 46.0, 0.0, 0.0, 0.2, 702 },
				{ FLine({ { 659.0, 785.2 }, { 681.0, 785.0 } }, 74, 2.4), 20.0, 1.5, 0.0, 0.0, 0.0, 0.5, 703 },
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
				{ Hedge({ { 657.0, 700.0 }, { 657.5, 660.0 }, { 655.0, 646.0 } }), 38.0, 1.5, 0.0, 0.0, 0.0, 0.4, 715 },
				{ Hedge({ { 606.0, 668.0 }, { 653.0, 671.0 } }), 0.0, 1.5, 34.0, 2.3, 0.0, 0.2, 716 },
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
				// The field lane from the country road up to the wood, and its other half south to the belt.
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
				// The pump house, down the baulk to the belt; off it to the bales.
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
			{ { 637.0, 741.0 }, 6.4, 0.95, 0.5 }, { { 744.5, 811.0 }, 3.4, 0.6, 0.0 }, { { 741.5, 776.0 }, 6.2, 0.9, 0.3 }, { { 672.0, 696.0 }, 4.4, 0.9, 0.3 }, { { 832.0, 741.0 }, 3.2, 0.9, 0.5 },
			// Where a trailer is swung round beside the barn's drive.
			{ { 807.0, 735.0 }, 2.6, 0.75, 0.0 },
			// The lee of the High Field's tree, where the sheep lie up.
			{ { 690.0, 776.0 }, 4.6, 0.7, 0.0 },
		};

		/** Rank growth the mower has gone round: beside the barn's drive, the shop's back and the back lane's bend. The middle, and how far out. */
		struct FRank
		{
			FVector2D Center;
			double Reach;
		};

		const FRank Ranks[] = { { { 793.5, 729.5 }, 3.4 }, { { 809.5, 727.5 }, 3.0 }, { { 796.5, 735.0 }, 2.2 }, { { 768.5, 747.0 }, 2.4 }, { { 705.6, 761.8 }, 3.0 }, { { 703.2, 755.6 }, 2.2 } };

		/** 1 inside a plot, its edges wandering two metres either way and feathered over a metre and a half. */
		double Inside(const FVector2D& P, double West, double South, double East, double North)
		{
			const double Out = FMath::Max3(West - P.X, P.X - East, FMath::Max(South - P.Y, P.Y - North)) + 5.0 * (Noise(P / 9.0, 720) - 0.5) + 1.6 * (Noise(P / 2.4, 721) - 0.5);
			return 1.0 - Ramp(-0.8, 0.8, Out);
		}

		/** The wall from (780.1, 756) to (780.1, 765.6), built in IronveilMapFarmland. */
		const FVector2D YardWallMiddle(780.1, 760.8);
		constexpr double YardWallHalf = 4.8;
		const FVector2D ClampAt(672.0, 735.0);
		constexpr double ClampHalf = 4.2;
		/** Tipped at the ploughed plot's headland beside its track, for the spring. */
		const FVector2D MuckAt(769.5, 661.0);
		constexpr double MuckHalf = 3.4;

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
			const double Roots = Inside(P, 658.5, 724.0, 690.0, 750.5);
			const double Hay = Inside(P, 612.5, 774.0, 648.0, 814.5);
			const double Rushy = Inside(P, 658.0, 790.0, 704.5, 814.0);
			const double Paddock = Inside(P, 709.5, 775.5, 729.5, 810.0);
			const double Rough = Inside(P, 737.5, 783.0, 768.0, 822.0);
			const double East = Inside(P, 821.0, 733.0, 844.5, 767.0);
			// Out in the common grass: rank stands 3 to 6 m across, and scrapes, most of them by the ways.
			// Worn through only at their hearts and grass standing in islands all over them, running out thin over some metres: filled
			// to a drawn edge they lay on the land like a map's countries (2026-12-24).
			const double Islands = 0.6 * Noise(Spun(P, 33.0) / 1.45, 746) + 0.4 * Noise(P / 0.6, 747);
			double Stand = 0.9 * Ramp(0.545, 0.655, Broad + 0.12 * (Islands - 0.5));
			auto Worn = [Islands](double Low, double High, double Value) { return FMath::Clamp(0.92 * Ramp(Low, High, Value) - 0.62 * Ramp(0.44, 0.7, Islands), 0.0, 1.0); };
			double Scrape = Worn(0.525, 0.78, Other + 0.07 * Ragged - 0.065 + 0.12 * Near);
			double Dry = 0.0;
			double Damp = 0.0;

			Stand = FMath::Lerp(Stand, 0.0, Grazed);
			Scrape = FMath::Lerp(Scrape, Worn(0.49, 0.75, Other + 0.07 * Ragged), Grazed);
			Dry = FMath::Lerp(Dry, -0.25, Grazed);

			// Ridges 1.5 m apart up and down the slope, weeds closing over half of them.
			const double Ridge = 0.5 + 0.5 * FMath::Cos(UE_DOUBLE_TWO_PI * (P.X + 0.5 * (Noise(P / 6.0, 734) - 0.5)) / 1.5);
			const double Weedy = Ramp(0.44, 0.6, Broad);
			Stand = FMath::Lerp(Stand, 0.75 * Weedy * Ramp(0.5, 0.62, Other), Roots);
			Scrape = FMath::Lerp(Scrape, 0.92 * FMath::Max(1.0 - Weedy, Ramp(0.35, 0.75, Ridge)), Roots);
			Damp = FMath::Lerp(Damp, 0.42 * (1.0 - 0.7 * Ridge) + 0.1, Roots);
			Dry = FMath::Lerp(Dry, -0.2, Roots);

			// Mown in swathes 3.6 m wide, a row of hay left down the middle of some.
			const double Swathe = (Spun(P, -8.0).X + 0.9 * (Noise(P / 9.0, 735) - 0.5)) / 3.6;
			const double Band = Ramp(-0.35, 0.35, FMath::Sin(UE_DOUBLE_PI * Swathe));
			const double Row = 1.0 - Ramp(0.05, 0.13, FMath::Abs(FMath::Frac(Swathe) - 0.5) + 0.07 * Ragged);
			Stand = FMath::Lerp(Stand, 0.0, Hay);
			Scrape = FMath::Lerp(Scrape, 0.6 * Scrape, Hay);
			Dry = FMath::Lerp(Dry, FMath::Lerp(-0.4, 0.4, Band), Hay);
			Out.Straw = Hay * 0.85 * Row * Ramp(0.4, 0.6, Noise(FVector2D(FMath::FloorToDouble(Swathe) * 3.7, P.Y / 7.0), 736));

			Stand = FMath::Lerp(Stand, 0.95 * Ramp(0.45, 0.56, Broad), Rushy);
			Scrape = FMath::Lerp(Scrape, Worn(0.53, 0.8, Other + 0.07 * Ragged), Rushy);
			Damp = FMath::Lerp(Damp, 0.6 * Ramp(0.42, 0.62, Other), Rushy);
			Dry = FMath::Lerp(Dry, -0.3, Rushy);

			Stand = FMath::Lerp(Stand, 0.0, Paddock);
			Scrape = FMath::Lerp(Scrape, Worn(0.24, 0.52, Broad + 0.08 * Ragged), Paddock);
			Damp = FMath::Lerp(Damp, 0.55 * Ramp(0.58, 0.68, Other), Paddock);

			Stand = FMath::Lerp(Stand, 0.95 * Ramp(0.47, 0.55, Broad), Rough);
			Dry = FMath::Lerp(Dry, 0.3, Rough);

			Stand = FMath::Lerp(Stand, 0.9 * Ramp(0.52, 0.6, Broad), East);
			Scrape = FMath::Lerp(Scrape, Worn(0.5, 0.77, Other + 0.07 * Ragged), East);
			Dry = FMath::Lerp(Dry, 0.15, East);

			// The Long Field's baulk, and its western half with the clover coming through the stubble.
			const double OnField = (1.0 - Ramp(684.0, 687.0, P.Y)) * Ramp(641.0, 645.0, P.Y);
			Out.Unsown = OnField * (1.0 - Ramp(1.7, 2.6, FMath::Abs(P.X - 708.4) + 1.4 * (Noise(P / 5.0, 737) - 0.5)));
			const double Clover = OnField * Ramp(660.0, 663.0, P.X) * (1.0 - Ramp(705.0, 707.0, P.X));
			Dry = FMath::Lerp(Dry, -0.55, Clover);
			Scrape = FMath::Lerp(Scrape, 0.0, OnField * Ramp(660.0, 663.0, P.X) * (1.0 - Ramp(755.0, 758.0, P.X)));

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
			Out.Kept = FMath::Max(FMath::Max(Grazed, Roots), FMath::Max(Hay, Paddock));
			Out.Hay = Hay;
			Out.Dug = Roots;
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
			FBox2D(MuckAt - FVector2D(1.0, MuckHalf - 0.7), MuckAt + FVector2D(1.0, MuckHalf - 0.7)) };
		return All;
	}
}
