#include "IronveilMapBunkerShowcase.h"

#include "IronveilMapSlice.h"

namespace IronveilMapBunkerShowcaseDetail
{
	/** The floor's height (world cm), high enough that the land may fall from there for as far as it is seen. */
	constexpr double Level = 3000.0;
	/** The land lies so much over the floor at the gate (cm): what is cut there is filled where the land has fallen under the level apron. */
	constexpr double Over = 80.0;
	/** How the land falls out of the gate, and across that to the right (height for length). */
	constexpr double Fall = -0.02;
	constexpr double Lean = -0.008;

	double Swell(const FVector2D& P, double Across, double High) { return High * FMath::PerlinNoise2D(P / Across); }

	/** A meadow at the foot of a low ridge (cm): it falls out before the gate, evens out far off, and hills stand round it. */
	double Land(const FVector2D& P)
	{
		const IronveilMapBunker::FSite& Site = IronveilMapBunkerShowcase::Bunker();
		const FVector2D At = Site.ToLocal(P);
		// The fall as far as the strip and the climb-out go, and then less and less of it.
		constexpr double Even = 700.0;
		const double Out = FMath::Clamp(At.X, -Even, Even);
		const double Aside = FMath::Clamp(At.Y, -Even, Even);
		const double Ridge = 1000.0 * FMath::SmoothStep(60.0, 210.0, -At.X + 0.25 * FMath::Abs(At.Y));
		// None before the gate, where the aircraft climbs out.
		const double Hills = 5200.0 * FMath::SmoothStep(380.0, 1300.0, (P - Site.Mouth).Size()) * (1.0 - 0.8 * FMath::SmoothStep(0.80, 0.97, At.X / FMath::Max(At.Size(), 1.0)));
		return Level + Over + (Fall * Out + Lean * Aside) * 100.0 + Ridge + Hills + Swell(P, 71.0, 70.0) + Swell(P, 23.0, 14.0) + Swell(P, 210.0, 0.25 * Hills);
	}
}

const IronveilMapBunker::FSite& IronveilMapBunkerShowcase::Bunker()
{
	// Out of the gate to the south-east, across the length of the players' land; the barrier just inside its eastern end.
	static const IronveilMapBunker::FSite Site{ TEXT("Second Bunker"), FVector2D(700.0, 800.0), 135.f, IronveilMapBunkerShowcaseDetail::Level, static_cast<float>(IronveilMapBunkerShowcaseDetail::Fall), 262.0 };
	return Site;
}

FBox2D IronveilMapBunkerShowcase::PlayableArea()
{
	return FBox2D(FVector2D(600.0, 500.0), FVector2D(900.0, 900.0));
}

FBox2D IronveilMapBunkerShowcase::PaintedSquare()
{
	return IronveilMapSlice::PaintedSquare();
}

FBox2D IronveilMapBunkerShowcase::CountryArea()
{
	return IronveilMapSlice::CountryArea();
}

FIronveilMapGeography::FFlatGround IronveilMapBunkerShowcase::Ground()
{
	FIronveilMapGeography::FFlatGround Ground;
	Ground.Relief = &IronveilMapBunkerShowcaseDetail::Land;
	IronveilMapBunker::Lay(Ground, Bunker(), PlayableArea());
	return Ground;
}
