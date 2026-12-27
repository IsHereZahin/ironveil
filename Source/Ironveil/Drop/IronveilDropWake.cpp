#include "Drop/IronveilDropWake.h"

#include "Algo/Find.h"
#include "Components/StaticMeshComponent.h"
#include "Drop/IronveilDropClock.h"
#include "Drop/IronveilDropWorks.h"

namespace IronveilDropWakeDetail
{
	using namespace IronveilDropData;

	/** Where dust leaves the ground, in the aircraft's space, and the way it is blown there (cm, cm/s; back and outward, but out of the hall). */
	struct FSource
	{
		FVector2D From;
		FVector2D Blown;
	};

	/** A part of the clock in which dust is stirred up, each puff in turn from the next source. */
	struct FStir
	{
		double From;
		double Until;
		/** Between two puffs. A puff lasts until its cards are needed again: WakePuffCount times as long. */
		double Every;
		float Size;
		FSource Sources[WakePuffCount];
	};

	/** Between two puffs while it stands or rolls: the same for both, so that those blown out of the hall live on as it moves off. */
	constexpr double RollEvery = 0.45;
	constexpr double RunEvery = 0.17;

	/** Left and right in turn, or it would come from one side for a while. */
	const FStir Stirs[] = {
		// The engines' wind has nowhere to go but round by the walls and out through the gate.
		{ IronveilDropClock::EnginesFrom + 0.8, IronveilDropClock::RollsFrom, RollEvery, 1.f,
			{ { { 1050.0, -520.0 }, { 190.0, -20.0 } }, { { 1000.0, 640.0 }, { 170.0, 40.0 } }, { { 700.0, -980.0 }, { 230.0, 30.0 } }, { { 750.0, 1050.0 }, { 210.0, -20.0 } },
				{ { 1100.0, 1300.0 }, { 180.0, 30.0 } }, { { 1000.0, -760.0 }, { 200.0, -30.0 } }, { { 780.0, 560.0 }, { 220.0, 40.0 } }, { { 900.0, -1250.0 }, { 200.0, -30.0 } } } },
		// Beside the main wheels, and where the wind of the propellers meets the ground behind them. None as it slows down: the last has gone when it stands.
		{ IronveilDropClock::RollsFrom, IronveilDropClock::Stands - RollEvery * WakePuffCount, RollEvery, 1.f,
			{ { { 260.0, -420.0 }, { -30.0, -110.0 } }, { { -200.0, 900.0 }, { -110.0, 120.0 } }, { { -140.0, -1300.0 }, { -90.0, -90.0 } }, { { 240.0, 430.0 }, { -30.0, 120.0 } },
				{ { -260.0, -820.0 }, { -120.0, -120.0 } }, { { -120.0, 1360.0 }, { -90.0, 80.0 } }, { { 160.0, -560.0 }, { -50.0, -130.0 } }, { { -300.0, 640.0 }, { -120.0, 100.0 } } } },
		// At full power, close behind it, wider and sooner gone.
		{ IronveilDropClock::RunBegins, IronveilDropClock::LiftsOff, RunEvery, 1.4f,
			{ { { -900.0, -420.0 }, { 300.0, -120.0 } }, { { -1000.0, 760.0 }, { 260.0, 130.0 } }, { { -950.0, -960.0 }, { 240.0, -140.0 } }, { { -900.0, 380.0 }, { 300.0, 120.0 } },
				{ { -1050.0, -700.0 }, { 260.0, -130.0 } }, { { -950.0, 1000.0 }, { 240.0, 150.0 } }, { { -1000.0, -300.0 }, { 300.0, -110.0 } }, { { -1050.0, 600.0 }, { 270.0, 130.0 } } } },
	};

	/** How soon the still air stops what is blown (a share of its speed lost in a puff's life; M_DropDust has it alike). */
	constexpr double Held = 2.5;

	const FStir* StirAt(double Seconds)
	{
		return Algo::FindByPredicate(Stirs, [Seconds](const FStir& Stir) { return Stir.From <= Seconds && Seconds < Stir.Until; });
	}

	/** The latest there was before this time; its last puffs may still be in the air. */
	const FStir* LatestStir(double Seconds)
	{
		const FStir* Latest = nullptr;
		for (const FStir& Stir : Stirs)
		{
			Latest = Stir.From <= Seconds ? &Stir : Latest;
		}
		return Latest && Seconds < Latest->Until + Latest->Every * WakePuffCount ? Latest : nullptr;
	}

	/** The way it points over the ground, and nothing of its nose's rise or its wings' roll. */
	FTransform Level(const FTransform& Aircraft)
	{
		return FTransform(FRotator(0.0, Aircraft.Rotator().Yaw, 0.0), Aircraft.GetLocation());
	}

	/** A puff that left the ground at Born: its place on it Since seconds later. */
	FVector PlaceOf(const FIronveilDropSite& Site, const FSource& Source, double Born, double Since, double Lasts)
	{
		const FTransform Then = Level(Site.AircraftAt(Born).Place);
		const double Gone = Lasts * (1.0 - FMath::Exp(-Held * Since / Lasts)) / Held;
		FVector Spot = Then.TransformPositionNoScale(FVector(Source.From + Source.Blown * Gone, 0.0));
		Spot.Z = Site.GroundUnder(Spot, Then.GetUnitAxis(EAxis::X)).Height;
		return Spot;
	}
}

void IronveilDropWake::Show(UStaticMeshComponent& Wake, const FIronveilDropSite& Site, double Seconds)
{
	using namespace IronveilDropWakeDetail;

	const FStir* const Now = LatestStir(Seconds);
	Wake.SetVisibility(Now != nullptr);
	if (!Now)
	{
		return;
	}
	FTransform Ground = Level(Site.AircraftAt(Seconds).Place);
	Ground.SetTranslation(FVector(Ground.GetLocation().X, Ground.GetLocation().Y, Site.GroundUnder(Ground.GetLocation(), Ground.GetUnitAxis(EAxis::X)).Height));
	Wake.SetWorldTransform(Ground);

	float Data[WakeCount] = {};
	const double Lasts = Now->Every * WakePuffCount;
	const int64 Last = FMath::FloorToInt64(Seconds / Now->Every);
	for (int32 Back = 0; Back < WakePuffCount; ++Back)
	{
		const int64 Turn = Last - Back;
		const double Born = Turn * Now->Every;
		const int32 Slot = static_cast<int32>(Turn % WakePuffCount);
		float* const Puff = &Data[WakePuffs + Slot * WakePuffSize];
		// One that was never thrown up is as old as one that is gone.
		Puff[3] = 1.f;
		if (const FStir* const Stir = StirAt(Born))
		{
			const FVector3f Where(Ground.InverseTransformPositionNoScale(PlaceOf(Site, Stir->Sources[Slot], Born, Seconds - Born, Lasts)));
			Puff[0] = Where.X;
			Puff[1] = Where.Y;
			Puff[2] = Where.Z;
			Puff[3] = static_cast<float>((Seconds - Born) / Lasts);
		}
	}
	Data[WakeSize] = Now->Size;
	Wake.SetCustomPrimitiveDataFloatArray(0, MakeArrayView(Data));
}
