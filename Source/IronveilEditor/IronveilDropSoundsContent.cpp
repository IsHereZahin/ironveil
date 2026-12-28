#include "IronveilDropSoundsContent.h"

#include "Drop/IronveilDepartureSteps.h"
#include "Drop/IronveilOpeningSounds.h"
#include "IronveilBunkerSoundsContent.h"
#include "IronveilSoundCraft.h"

#include "Sound/SoundAttenuation.h"

namespace
{
	using IronveilSoundCraft::FSynth;

	/** How often a blade of the plane's two outer propellers goes by (Hz): a little out of step, so that their hum beats slowly. */
	constexpr float LeftBlades = 82.f;
	constexpr float RightBlades = 83.25f;
	/** The same of the two inner ones, nearly in step. */
	constexpr float InnerBlades[] = { 82.4f, 82.9f };
	/**
	 * At full power the transport plays S_Drop_Plane so many times higher (EnginePitch of IronveilDropPlane.cpp). Its roar and
	 * its hold are made at the pitch the engines have then: left at the propellers' own, they would be out of tune with them.
	 */
	constexpr float FullPowerPitch = 1.15f;

	/** The transport is to be heard from 2.4 km on: its sounds are gone this far away (cm), well past that. */
	constexpr float PlaneGoneAt = 320000.f;

	/** The ramp comes down on the ground this long after it started: RampWhineSeconds of IronveilDropPlane.cpp. */
	constexpr float RampDownAt = 3.5f;

	/** Weight coming down: a stub of a low note, gone before the ear can call it one. */
	void Thump(FSynth& Sound, float At, float Pitch, float Level)
	{
		Sound.Tone(At, Pitch * 1.5f, Pitch, 0.012f, 0.013f, Level);
	}

	/**
	 * One outer propeller at full power, for the ear on its side. It lies over S_Drop_Plane, which has these blades' own note and
	 * its 2nd, 3rd, 4th and 6th overtone: these are the ones between and above, so that none is there twice and cancels itself.
	 */
	FSynth MakeRoar(float Blades, int32 Seed)
	{
		constexpr float Seconds = 5.f;
		FSynth Roar(Seconds, Seed);
		for (const float Overtone : { 5.f, 7.f, 8.f, 9.f, 10.f, 11.f, 12.f, 14.f, 16.f })
		{
			Roar.Hum(Blades * Overtone, 0.6f / FMath::Pow(Overtone, 0.8f));
		}
		// The air they tear: every blade that goes by chops the rush, which is what tells a propeller from a jet.
		const int32 Chops = FMath::RoundToInt(Blades * Seconds);
		Roar.NoiseBed(60.f, 190.f, 5.f, 0.7f, Chops);
		Roar.NoiseBed(180.f, 900.f, 1.7f, 0.85f, Chops);
		Roar.NoiseBed(700.f, 2600.f, 1.4f, 0.7f, Chops);
		Roar.NoiseBed(250.f, 1400.f, 0.5f, 0.35f, 3);
		// The turbine and its gears, a thin whine behind it all.
		for (const float Whine : { 30.f, 30.17f, 40.4f })
		{
			Roar.Hum(Blades * Whine, 0.02f);
		}
		Roar.Dull(3800.f);
		Roar.Saturate(1.1f);
		return Roar;
	}

	/** The transport at idle plays S_Drop_Plane this much lower (EnginePitch of IronveilDropPlane.cpp), and an engine takes this long to get there (EngineSpinsUp). */
	constexpr float IdlePitch = 0.75f;
	constexpr float SpinsUp = 2.5f;
	/** How high a turbine whines at idle (Hz), and how each of the four differs, from left to right. */
	constexpr float TurbineAtIdle = 2160.f;
	constexpr float EnginePitches[] = { 1.02f, 0.965f, 1.f, 1.045f };

	/** What makes one engine's start another than its neighbour's: how high it turns, when it coughs (seconds) and how hard, when it catches. */
	struct FStart
	{
		float Pitch;
		float Coughs[3];
		float Hard;
		float Catches;
	};

	/**
	 * The transport's engines at any power, near and far, played lower at less of it (EnginePitch of IronveilDropPlane.cpp). The
	 * outer propellers have the deep notes. A phone's speaker plays next to nothing of those, so what tells an aircraft there comes
	 * from the inner ones: the buzz of their blades' overtones and the air they chop. The turbines whine on where S_Plane_Starts
	 * leaves them.
	 */
	FSynth MakePlane()
	{
		constexpr float Seconds = 4.f;
		FSynth Plane(Seconds, 41);
		for (const float Beat : { LeftBlades, RightBlades })
		{
			Plane.Hum(Beat, 0.42f);
			Plane.Hum(Beat * 2.f, 0.32f);
			Plane.Hum(Beat * 3.f, 0.24f);
			Plane.Hum(Beat * 4.f, 0.15f);
			Plane.Hum(Beat * 6.f, 0.09f);
		}
		for (const float Beat : InnerBlades)
		{
			for (int32 Overtone = 4; Overtone <= 24; ++Overtone)
			{
				Plane.Hum(Beat * Overtone, 0.56f / FMath::Pow(static_cast<float>(Overtone), 0.9f));
			}
			const int32 Chops = FMath::RoundToInt(Beat * Seconds);
			Plane.NoiseBed(350.f, 1500.f, 0.55f, 0.75f, Chops);
			Plane.NoiseBed(1200.f, 4200.f, 0.3f, 0.6f, Chops);
		}
		Plane.NoiseBed(60.f, 420.f, 0.9f, 0.12f, 5);
		for (const float Engine : EnginePitches)
		{
			Plane.Hum(TurbineAtIdle / IdlePitch * Engine, 0.05f);
			Plane.Hum(TurbineAtIdle / IdlePitch * Engine * 0.5f, 0.03f);
		}
		Plane.Dull(5200.f);
		Plane.Saturate(1.1f);
		return Plane;
	}

	/**
	 * One engine from its starter to idle: the starter's whine climbs, fuel lights with a cough or two, it catches with a dull
	 * thump, and the blades gather speed until S_Drop_Plane goes on with them.
	 */
	FSynth MakeStart(const FStart& Start, int32 Seed)
	{
		constexpr float Seconds = 3.6f;
		FSynth Whine(Seconds, Seed);
		const FVector2f Turbine[] = { { 0.f, 90.f }, { 0.12f, 260.f }, { 0.5f, 760.f }, { Start.Catches, 1290.f }, { Start.Catches + 0.3f, 1620.f }, { 2.2f, 2050.f }, { 3.f, 2160.f } };
		for (const FVector2f& Note : { FVector2f(0.25f, 0.3f), FVector2f(0.5f, 0.16f), FVector2f(1.f, 0.4f), FVector2f(1.012f, 0.24f), FVector2f(1.53f, 0.13f), FVector2f(2.02f, 0.1f) })
		{
			Whine.Glide(Turbine, Note.X * Start.Pitch, Note.Y);
		}
		Whine.NoiseBed(600.f, 2600.f, 0.45f);
		const FVector2f WhineLoud[] = { { 0.f, 0.f }, { 0.1f, 0.2f }, { 0.5f, 0.42f }, { Start.Catches, 0.46f }, { Start.Catches + 0.25f, 0.24f }, { 2.f, 0.13f }, { 2.9f, 0.f } };
		Whine.Shape(WhineLoud);

		// The blades, as fast as they are seen turning (EngineSpeed of IronveilDropPlane.cpp).
		FSynth Blades(Seconds, Seed + 1);
		TArray<FVector2f> Turning;
		for (float At = 0.f; At <= Seconds; At += 0.125f)
		{
			Turning.Add(FVector2f(At, LeftBlades * IdlePitch * Start.Pitch * FMath::Square(FMath::Min(At / SpinsUp, 1.f))));
		}
		for (int32 Overtone = 1; Overtone <= 14; ++Overtone)
		{
			Blades.Glide(Turning, static_cast<float>(Overtone), 0.42f / FMath::Pow(static_cast<float>(Overtone), 0.45f));
		}
		Blades.NoiseBed(70.f, 420.f, 1.1f);
		Blades.NoiseBed(300.f, 1500.f, 0.35f);
		const FVector2f BladesLoud[] = { { Start.Catches + 0.05f, 0.f }, { Start.Catches + 0.35f, 0.3f }, { 1.8f, 0.42f }, { 2.1f, 0.38f }, { SpinsUp, 0.24f }, { 3.5f, 0.f } };
		Blades.Shape(BladesLoud);

		FSynth Whole(Seconds, Seed + 2);
		// The starter takes hold.
		Whole.NoiseBurst(0.02f, 0.002f, 0.02f, 200.f, 1600.f, 0.9f);
		Whole.Mix(Whine);
		Whole.Mix(Blades);
		for (const float Cough : Start.Coughs)
		{
			if (Cough > 0.f)
			{
				Thump(Whole, Cough, 82.f * Start.Pitch, 0.9f * Start.Hard);
				Whole.NoiseBurst(Cough, 0.006f, 0.04f, 70.f, 520.f, 4.4f * Start.Hard);
				Whole.NoiseBurst(Cough + 0.004f, 0.004f, 0.022f, 400.f, 1900.f, 1.9f * Start.Hard);
			}
		}
		// Lit: all of the burner at once.
		Whole.NoiseBurst(Start.Catches, 0.03f, 0.16f, 50.f, 380.f, 5.f);
		Whole.NoiseBurst(Start.Catches, 0.02f, 0.09f, 300.f, 1300.f, 2.f);
		return Whole;
	}

	/** All of them as they start in the hall, by the clock, in one sound: so they cost one voice, and the hall's answer is in it. */
	FSynth MakeStarts()
	{
		// From left to right, as IronveilDropClock::EngineStarts has them.
		const FStart Starts[] = { { EnginePitches[0], { 0.81f, 1.f, 0.f }, 0.8f, 1.17f }, { EnginePitches[1], { 0.72f, 0.f, 0.f }, 1.05f, 1.02f }, { EnginePitches[2], { 0.7f, 0.86f, 1.07f }, 1.f, 1.24f }, { EnginePitches[3], { 0.79f, 0.9f, 0.f }, 1.15f, 1.12f } };
		FSynth All(static_cast<float>(IronveilOpeningSounds::EngineStarts.Lasts), 53);
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Starts); ++Index)
		{
			All.Mix(MakeStart(Starts[Index], 80 + 3 * Index), static_cast<float>(IronveilDropClock::EngineStarts[Index] - IronveilOpeningSounds::EngineStarts.From));
		}
		All.Thin(45.f);
		All.Saturate(0.5f);
		All.Dull(4000.f);
		All.Room(2.1f, 0.13f, 1200.f);
		const FVector2f DiesAway[] = { { 5.9f, 1.f }, { 6.58f, 0.f } };
		All.Shape(DiesAway);
		return All;
	}

	/** A heavy tyre goes over one of the gate's rails: the tyre gives, the rail answers dully in its bed of concrete. */
	FSynth MakeRail()
	{
		FSynth Rail(0.42f, 57);
		Thump(Rail, 0.f, 74.f, 0.9f);
		Rail.NoiseBurst(0.f, 0.006f, 0.035f, 60.f, 420.f, 2.6f);
		Rail.NoiseBurst(0.002f, 0.003f, 0.014f, 400.f, 1700.f, 0.8f);
		for (const FVector2f& Note : { FVector2f(247.f, 0.2f), FVector2f(418.f, 0.2f), FVector2f(706.f, 0.13f), FVector2f(1122.f, 0.06f) })
		{
			Rail.Tone(0.004f, Note.X, Note.X * 0.995f, 0.02f, 0.055f, Note.Y);
		}
		Rail.Saturate(0.6f);
		Rail.Dull(3200.f);
		return Rail;
	}

	/** The same tyre over the joint between two slabs: a soft double pat, no more. */
	FSynth MakeJoint()
	{
		FSynth Joint(0.24f, 58);
		for (const FVector2f& Edge : { FVector2f(0.f, 0.7f), FVector2f(0.019f, 1.f) })
		{
			Thump(Joint, Edge.X, 88.f, 0.6f * Edge.Y);
			Joint.NoiseBurst(Edge.X, 0.005f, 0.018f, 90.f, 700.f, 2.f * Edge.Y);
			Joint.NoiseBurst(Edge.X, 0.004f, 0.01f, 500.f, 1800.f, 0.35f * Edge.Y);
		}
		Joint.Dull(2600.f);
		return Joint;
	}

	/** The brakes from BrakesSeconds (IronveilDropPlane.cpp) before it stands: discs that rub, moan low as it gets slow, and let go with a breath of air. */
	FSynth MakeBrakes()
	{
		constexpr float StandsThen = 3.f;
		constexpr float Seconds = 4.1f;
		FRandomStream Random(60);
		// They only moan once it is slow, lower and lower, and never hold a note: discs grip and slip.
		TArray<FVector2f> Moan;
		for (float At = 1.f; At <= StandsThen; At += 0.06f)
		{
			Moan.Add(FVector2f(At, (300.f + 100.f * FMath::Square((StandsThen - At) / 2.f)) * Random.FRandRange(0.96f, 1.04f)));
		}
		FSynth Brakes(Seconds, 59);
		for (const FVector2f& Note : { FVector2f(0.5f, 0.24f), FVector2f(1.f, 0.4f), FVector2f(1.017f, 0.3f), FVector2f(1.98f, 0.2f), FVector2f(2.03f, 0.14f), FVector2f(3.02f, 0.1f) })
		{
			Brakes.Glide(Moan, Note.X, 0.7f * Note.Y);
		}
		const FVector2f Moans[] = { { 1.2f, 0.f }, { 1.8f, 0.5f }, { 2.f, 0.35f }, { 2.4f, 0.9f }, { 2.75f, 1.f } };
		Brakes.Shape(Moans);
		Brakes.NoiseBed(350.f, 1800.f, 1.9f, 0.4f, 31);
		const FVector2f Rub[] = { { 0.f, 0.f }, { 0.5f, 0.16f }, { 1.3f, 0.3f }, { 1.8f, 0.42f }, { 2.f, 0.36f }, { 2.4f, 0.66f }, { 2.75f, 0.8f }, { StandsThen - 0.03f, 0.5f }, { StandsThen + 0.04f, 0.f } };
		Brakes.Shape(Rub);
		// It stands: tons settle back on their legs, and the valve lets the pressure go.
		Thump(Brakes, StandsThen, 66.f, 0.6f);
		Brakes.NoiseBurst(StandsThen, 0.01f, 0.05f, 60.f, 400.f, 1.4f);
		Brakes.NoiseBurst(StandsThen + 0.3f, 0.02f, 0.17f, 900.f, 3600.f, 0.75f);
		Brakes.Dull(2200.f);
		return Brakes;
	}

	/** One line of the pump's whine: how many times higher than its shaft turns, and how loud. */
	struct FPumpNote
	{
		float Overtone;
		float Level;
	};

	/** The pump's ten pistons and its shaft beside them; none of its notes is a clean one alone, or it would be a flute. */
	const FPumpNote PumpNotes[] = { { 2.f, 0.1f }, { 9.f, 0.17f }, { 10.f, 0.36f }, { 11.f, 0.14f }, { 19.f, 0.11f }, { 20.f, 0.26f },
		{ 21.f, 0.1f }, { 30.f, 0.16f }, { 31.f, 0.08f }, { 40.f, 0.08f }, { 50.f, 0.05f } };

	/** The hold's ramp on its rams: the lock lets go, the pump spins up and works, and the ramp comes down on the concrete. */
	FSynth MakeRamp()
	{
		FSynth Ramp(4.4f, 54);
		// How fast the pump's shaft turns (a second): up at once, down under the load half way, easing off at the end. It gives and
		// catches itself again all the way, as a pump at work does: along a straight line it would be an electric motor.
		const FVector2f Shaft[] = { { 0.06f, 12.f }, { 0.2f, 34.f }, { 0.45f, 48.f }, { 0.63f, 46.1f }, { 0.8f, 46.7f }, { 1.02f, 44.4f }, { 1.17f, 44.9f },
			{ 1.36f, 42.6f }, { 1.5f, 43.2f }, { 1.7f, 41.f }, { 1.84f, 41.8f }, { 2.02f, 41.3f }, { 2.2f, 43.4f }, { 2.33f, 43.f }, { 2.6f, 46.4f },
			{ 2.74f, 45.8f }, { 2.96f, 48.6f }, { 3.08f, 48.1f }, { 3.2f, 50.f }, { RampDownAt, 42.f }, { 3.95f, 14.f } };
		for (const FPumpNote& Note : PumpNotes)
		{
			Ramp.Glide(Shaft, Note.Overtone, Note.Level);
		}
		// The oil rushing through its valve, with every turn of the shaft.
		Ramp.NoiseBed(500.f, 2600.f, 1.6f, 0.6f, 203);
		// Well under the thud it ends in: it whines on while the last of them walk by it in the hold, and their boots are to be heard.
		const FVector2f Work[] = { { 0.05f, 0.f }, { 0.14f, 0.17f }, { 0.45f, 0.4f }, { 1.7f, 0.47f }, { 2.9f, 0.4f }, { 3.4f, 0.26f }, { 3.55f, 0.14f }, { 3.95f, 0.f } };
		Ramp.Shape(Work);
		// The lock on both sides.
		for (const float At : { 0.f, 0.05f })
		{
			Ramp.NoiseBurst(At, 0.001f, 0.012f, 300.f, 2600.f, 1.1f);
			Ramp.Tone(At, 330.f, 310.f, 0.02f, 0.03f, 0.3f);
		}
		// Down: the weight, the plate that rings under it, and its hinges settling.
		Thump(Ramp, RampDownAt, 74.f, 1.7f);
		Ramp.NoiseBurst(RampDownAt, 0.004f, 0.07f, 60.f, 500.f, 5.f);
		Ramp.NoiseBurst(RampDownAt, 0.003f, 0.03f, 400.f, 2200.f, 1.6f);
		for (const float Ring : { 151.f, 223.f, 338.f, 497.f, 722.f, 1040.f })
		{
			Ramp.Tone(RampDownAt, Ring, Ring * 0.99f, 0.05f, 0.13f - Ring * 0.00007f, 0.35f);
		}
		for (const float After : { 0.06f, 0.1f, 0.17f, 0.26f })
		{
			Ramp.NoiseBurst(RampDownAt + After, 0.001f, 0.01f, 900.f, 3200.f, 0.6f);
		}
		Ramp.Saturate(0.5f);
		Ramp.Dull(4500.f);
		return Ramp;
	}

	/** One side of the hold with the ramp shut: the propeller through the wall, its buzz too, a panel that shakes with it, air, and what rattles. */
	FSynth MakeCabin(float Blades, int32 Seed)
	{
		constexpr float Seconds = 6.f;
		FSynth Cabin(Seconds, Seed);
		for (int32 Overtone = 1; Overtone <= 14; ++Overtone)
		{
			Cabin.Hum(Blades * Overtone, 0.2f / FMath::Sqrt(static_cast<float>(Overtone)));
		}
		Cabin.NoiseBed(700.f, 2400.f, 0.9f, 0.95f, FMath::RoundToInt(Blades * Seconds));
		Cabin.NoiseBed(90.f, 420.f, 1.2f, 0.2f, 4);
		Cabin.NoiseBed(350.f, 1500.f, 0.9f, 0.25f, 7);
		// Four times a loop a jolt goes through the floor, and what is lashed down there chatters for a moment.
		FRandomStream Random(Seed);
		for (const float From : { 0.2f, 1.6f, 3.f, 4.4f })
		{
			const float At = From + Random.FRandRange(0.f, 0.8f);
			for (int32 Tick = 0; Tick < 7; ++Tick)
			{
				const float When = At + 0.043f * Tick + Random.FRandRange(-0.008f, 0.008f);
				const float Loud = Random.FRandRange(1.f, 3.2f) * (1.f - 0.1f * Tick);
				Cabin.NoiseBurst(When, 0.0008f, 0.007f, 900.f, 3200.f, Loud);
				Cabin.Tone(When, 1310.f, 1300.f, 0.02f, 0.018f, 0.14f * Loud);
				Cabin.Tone(When, 2170.f, 2150.f, 0.02f, 0.014f, 0.09f * Loud);
			}
		}
		Cabin.Saturate(1.f);
		Cabin.Dull(3400.f);
		return Cabin;
	}

	/** From the seed of one take of a step to the next: the first draws of seeds in a row are in a row as well, and the takes would be nearly one. */
	constexpr int32 TakesApart = 6151;

	/** A boot's sole comes down from the heel over the ball (at Ball seconds) to the toes: soft touches, no two steps alike. */
	void SetDownBoot(FSynth& Sound, FRandomStream& Random, float Ball, float HighCut)
	{
		// When (in parts of Ball) and how hard.
		const FVector2f Touches[] = { { 0.f, 0.75f }, { 0.35f, 0.4f }, { 1.f, 1.2f }, { 1.3f, 0.7f }, { 1.75f, 0.45f } };
		for (const FVector2f& Touch : Touches)
		{
			const float At = Ball * Touch.X * Random.FRandRange(0.9f, 1.1f);
			const float Level = Touch.Y * Random.FRandRange(1.2f, 2.f);
			const float Low = Random.FRandRange(150.f, 260.f);
			const float High = HighCut * Random.FRandRange(0.7f, 1.3f);
			Sound.NoiseBurst(At, 0.0025f, 0.009f, Low, High, Level);
		}
	}

	/** A boot at a run on the apron: the boot, the grit it grinds, and the toe pushing off. */
	FSynth MakeTarmacStep(int32 Take)
	{
		FRandomStream Random(610 + Take * TakesApart);
		FSynth Step(0.32f, 60 + Take);
		const float Pitch = Random.FRandRange(0.87f, 1.13f);
		const float Ball = Random.FRandRange(0.022f, 0.032f);
		const float Toe = Random.FRandRange(0.105f, 0.135f);
		Thump(Step, 0.f, 128.f * Pitch, 0.3f);
		Thump(Step, Ball, 98.f * Pitch, 0.55f);
		SetDownBoot(Step, Random, Ball, 1500.f);
		// Each grain a tick of its own, most of them at once under the heel.
		for (int32 Grain = 0; Grain < 34; ++Grain)
		{
			const float Late = Random.FRand();
			const float Loud = Random.FRandRange(0.15f, 0.9f);
			const float Size = Random.FRandRange(0.001f, 0.003f);
			Step.NoiseBurst(0.004f + 0.13f * Late * Late, 0.0005f, Size, 1300.f, 5200.f, Loud * (1.f - 0.75f * Late));
		}
		Step.NoiseBurst(Toe, 0.022f, 0.02f, 600.f, 3000.f, 0.3f);
		Step.Saturate(0.8f);
		Step.Dull(4600.f);
		return Step;
	}

	/** One of a floor plate's own notes. */
	struct FPlateNote
	{
		float Pitch;
		float Level;
		float Decay;
	};

	/** Many short ones close together, none much louder than the rest: a plate that is bolted down answers, but does not sing. */
	const FPlateNote PlateNotes[] = { { 183.f, 0.1f, 0.04f }, { 262.f, 0.14f, 0.05f }, { 391.f, 0.2f, 0.065f }, { 557.f, 0.2f, 0.065f },
		{ 803.f, 0.16f, 0.055f }, { 1130.f, 0.11f, 0.045f }, { 1580.f, 0.07f, 0.035f } };

	/** The same boot on the ramp and in the hold: the plate under it gives, rings dully and knocks in its frame. */
	FSynth MakeMetalStep(int32 Take)
	{
		FRandomStream Random(710 + Take * TakesApart);
		FSynth Step(0.44f, 70 + Take);
		const float Ball = Random.FRandRange(0.02f, 0.03f);
		const float Plate = Random.FRandRange(0.92f, 1.08f);
		Thump(Step, 0.f, 128.f * Plate, 0.25f);
		Thump(Step, Ball, 106.f * Plate, 0.4f);
		SetDownBoot(Step, Random, Ball, 1900.f);
		Step.NoiseBurst(Ball, 0.004f, 0.034f, 170.f, 900.f, 1.f);
		for (const FPlateNote& Note : PlateNotes)
		{
			const float Pitch = Note.Pitch * Plate * Random.FRandRange(0.97f, 1.03f);
			const float Level = Note.Level * Random.FRandRange(0.6f, 1.2f);
			Step.Tone(Ball, Pitch, Pitch, 0.05f, Note.Decay, Level);
		}
		for (int32 Knock = 0; Knock < 4; ++Knock)
		{
			const float At = Random.FRandRange(0.04f, 0.12f);
			const float Loud = Random.FRandRange(0.1f, 0.4f);
			Step.NoiseBurst(At, 0.0008f, 0.005f, 900.f, 3000.f, Loud);
		}
		Step.Saturate(0.8f);
		Step.Dull(3600.f);
		return Step;
	}

	/**
	 * How an aircraft fades over open country: as loud as it is within Full cm, then softer by DropPerDoubling decibels each
	 * time the distance doubles (6 for a point, less for something as wide as the transport), and duller until DullAt cm. The
	 * engine's natural curve goes down evenly with the distance instead: by it the transport would come in from 2 km unheard.
	 */
	FSoundAttenuationSettings MakeFarFade(float Full, float DropPerDoubling, float DullAt)
	{
		// From here on the curve leaves the law and goes down to nothing, so that the sound does not break off.
		constexpr float LastStretch = 0.85f;
		FSoundAttenuationSettings Fade = IronveilSoundCraft::MakeFade(Full, DullAt - Full, /*bMuffle*/ true);
		Fade.DistanceAlgorithm = EAttenuationDistanceModel::Custom;
		Fade.AttenuationShapeExtents = FVector::ZeroVector;
		Fade.FalloffDistance = PlaneGoneAt;
		FRichCurve& Curve = *Fade.CustomAttenuationCurve.GetRichCurve();
		Curve.Reset();
		Curve.AddKey(0.f, 1.f);
		for (float Distance = Full; Distance < PlaneGoneAt * LastStretch; Distance *= 1.25f)
		{
			Curve.AddKey(Distance / PlaneGoneAt, FMath::Pow(Full / Distance, DropPerDoubling / 6.02f));
		}
		Curve.AddKey(1.f, 0.f);
		return Fade;
	}

	/** What the transport has beside S_Drop_Plane, for IronveilDropPlane: its engines at full power and as they start, its wheels and brakes, its ramp and its hold. */
	bool SaveTransportSounds(const FString& Root)
	{
		// Wide: a propeller in each ear on board, and as far apart as the wings are long for those who see it go by.
		FSoundAttenuationSettings RoarFade = MakeFarFade(4000.f, 4.f, 120000.f);
		RoarFade.StereoSpread = 3000.f;
		RoarFade.NonSpatializedRadiusStart = 2000.f;
		RoarFade.NonSpatializedRadiusEnd = 900.f;
		RoarFade.NonSpatializedRadiusMode = ENonSpatializedRadiusSpeakerMapMode::Direct2D;
		// The hold is all round whoever is in it, and is not heard from outside: the hold ends some 9 m from the plane's middle.
		FSoundAttenuationSettings CabinFade = IronveilSoundCraft::MakeFade(900.f, 600.f, /*bMuffle*/ false);
		CabinFade.bSpatialize = false;

		USoundAttenuation* const Roaring = IronveilSoundCraft::MakeAttenuation(Root / TEXT("SA_Plane_Roar"), RoarFade);
		// For those who stand before it, all over the apron.
		USoundAttenuation* const Rolling = IronveilSoundCraft::MakeAttenuation(Root / TEXT("SA_Plane_Wheels"), 4000.f, 14000.f, /*bMuffle*/ false);
		USoundAttenuation* const Whining = IronveilSoundCraft::MakeAttenuation(Root / TEXT("SA_Plane_Ramp"), 2000.f, 16000.f, /*bMuffle*/ true);
		USoundAttenuation* const Inside = IronveilSoundCraft::MakeAttenuation(Root / TEXT("SA_Plane_Cabin"), CabinFade);
		USoundConcurrency* const RoarVoices = IronveilSoundCraft::MakeConcurrency(Root / TEXT("SC_Plane_Roar"), 2, 0.2f);
		USoundConcurrency* const WheelVoices = IronveilSoundCraft::MakeConcurrency(Root / TEXT("SC_Plane_Wheels"), 3, 0.05f);
		USoundConcurrency* const RampVoices = IronveilSoundCraft::MakeConcurrency(Root / TEXT("SC_Plane_Ramp"), 2, 0.2f);
		USoundConcurrency* const CabinVoices = IronveilSoundCraft::MakeConcurrency(Root / TEXT("SC_Plane_Cabin"), 1, 0.2f);
		if (!Roaring || !Rolling || !Whining || !Inside || !RoarVoices || !WheelVoices || !RampVoices || !CabinVoices)
		{
			return false;
		}

		FSynth Roar = MakeRoar(LeftBlades * FullPowerPitch, 51);
		Roar.PairWith(MakeRoar(RightBlades * FullPowerPitch, 52));
		bool bOk = IronveilSoundCraft::SaveSound(Root / TEXT("S_Plane_Roar"), Roar, Roaring, RoarVoices, /*bLooping*/ true);
		FSynth Starts = MakeStarts();
		bOk &= IronveilSoundCraft::SaveSound(Root / IronveilOpeningSounds::EngineStarts.Name, Starts, Roaring, nullptr);
		FSynth Rail = MakeRail();
		bOk &= IronveilSoundCraft::SaveSound(Root / TEXT("S_Plane_Rail"), Rail, Rolling, WheelVoices);
		FSynth Joint = MakeJoint();
		bOk &= IronveilSoundCraft::SaveSound(Root / TEXT("S_Plane_Joint"), Joint, Rolling, WheelVoices);
		FSynth Brakes = MakeBrakes();
		bOk &= IronveilSoundCraft::SaveSound(Root / TEXT("S_Plane_Brakes"), Brakes, Rolling, WheelVoices);
		FSynth Ramp = MakeRamp();
		bOk &= IronveilSoundCraft::SaveSound(Root / TEXT("S_Plane_Ramp"), Ramp, Whining, RampVoices);
		FSynth Cabin = MakeCabin(LeftBlades * FullPowerPitch, 55);
		Cabin.PairWith(MakeCabin(RightBlades * FullPowerPitch, 56));
		return IronveilSoundCraft::SaveSound(Root / TEXT("S_Plane_Cabin"), Cabin, Inside, CabinVoices, true) && bOk;
	}

	/** The boots of those who wait before the bunker and board: as many takes of each floor as FIronveilDepartureSteps plays. */
	bool SaveBoardingSteps(const FString& Root)
	{
		// Quick to fade, so that the nearest stand out of a crowd, faint at 30 m, and cut off where nobody could tell one from another.
		FSoundAttenuationSettings Fade = IronveilSoundCraft::MakeFade(400.f, 3000.f, /*bMuffle*/ false);
		Fade.dBAttenuationAtMax = -30.f;
		Fade.FalloffMode = ENaturalSoundFalloffMode::Silent;
		USoundAttenuation* const Near = IronveilSoundCraft::MakeAttenuation(Root / TEXT("SA_Step"), Fade);
		// Room for two steps of each of the few bodies FIronveilDepartureSteps lets be heard. The engine drops the farthest from the
		// camera, and does not know that one's own come first: with less room it is now and then those.
		USoundConcurrency* const Voices = IronveilSoundCraft::MakeConcurrency(Root / TEXT("SC_Step"), 8, 0.03f);
		if (!Near || !Voices)
		{
			return false;
		}

		bool bOk = true;
		for (int32 Take = 1; Take <= FIronveilDepartureSteps::TarmacTakes; ++Take)
		{
			FSynth Step = MakeTarmacStep(Take);
			bOk &= IronveilSoundCraft::SaveSound(Root / FString::Printf(TEXT("S_Step_Tarmac_%d"), Take), Step, Near, Voices);
		}
		for (int32 Take = 1; Take <= FIronveilDepartureSteps::MetalTakes; ++Take)
		{
			FSynth Step = MakeMetalStep(Take);
			bOk &= IronveilSoundCraft::SaveSound(Root / FString::Printf(TEXT("S_Step_Metal_%d"), Take), Step, Near, Voices);
		}
		return bOk;
	}
}

bool IronveilDropSoundsContent::Build()
{
	using namespace IronveilSoundCraft;

	const FString Root = TEXT("/Game/Items/Sounds");
	// The plane is heard over the whole land it flies across, a hum by the time it has gone; a canopy as far as it matters.
	USoundAttenuation* const Engines = MakeAttenuation(Root / TEXT("SA_Drop_Plane"), MakeFarFade(3000.f, 6.f, 63000.f));
	USoundAttenuation* const Near = MakeAttenuation(Root / TEXT("SA_Drop_Canopy"), 800.f, 14000.f, /*bMuffle*/ true);
	USoundAttenuation* const Feet = MakeAttenuation(Root / TEXT("SA_Drop_Land"), 250.f, 3000.f, /*bMuffle*/ false);
	USoundConcurrency* const Voices = MakeConcurrency(Root / TEXT("SC_Drop_Canopy"), 6);
	if (!Engines || !Near || !Feet || !Voices)
	{
		return false;
	}

	FSynth Plane = MakePlane();
	bool bOk = SaveSound(Root / TEXT("S_Drop_Plane"), Plane, Engines, nullptr, /*bLooping*/ true);

	// Air past the ears: a low roar with a hiss over it, in gusts that never fall on the same beat.
	FSynth Wind(6.f, 42);
	Wind.NoiseBed(90.f, 620.f, 1.f, 0.3f, 5);
	Wind.NoiseBed(500.f, 2400.f, 0.42f, 0.45f, 7);
	Wind.NoiseBed(2500.f, 7000.f, 0.1f, 0.6f, 11);
	bOk &= SaveSound(Root / TEXT("S_Drop_Wind"), Wind, nullptr, nullptr, true);

	// The canopy fills cell by cell: three snaps of cloth, a thump as the lines take the weight, and a last flutter.
	FSynth Crack(1.1f, 43);
	Crack.NoiseBurst(0.f, 0.02f, 0.07f, 500.f, 5000.f, 0.5f);
	for (const float At : { 0.12f, 0.19f, 0.29f })
	{
		Crack.NoiseBurst(At, 0.001f, 0.022f, 300.f, 7000.f, 1.f);
		Crack.NoiseBurst(At + 0.004f, 0.003f, 0.09f, 120.f, 1500.f, 0.8f);
	}
	Crack.Tone(0.29f, 105.f, 46.f, 0.05f, 0.14f, 0.9f);
	for (int32 Flap = 0; Flap < 6; ++Flap)
	{
		Crack.NoiseBurst(0.42f + 0.085f * Flap, 0.012f, 0.03f, 250.f, 2600.f, 0.34f - 0.05f * Flap);
	}
	Crack.Saturate(1.4f);
	bOk &= SaveSound(Root / TEXT("S_Drop_Open"), Crack, Near, Voices);

	// Under it: the cloth's edge trembling, soft.
	FSynth Cloth(3.f, 44);
	Cloth.NoiseBed(180.f, 1100.f, 0.7f, 0.85f, 31);
	Cloth.NoiseBed(140.f, 700.f, 0.6f, 0.5f, 4);
	bOk &= SaveSound(Root / TEXT("S_Drop_Cloth"), Cloth, nullptr, nullptr, true);

	// Two boots on turf, one a breath after the other, and the clothes after them.
	FSynth Land(0.6f, 45);
	for (const float At : { 0.f, 0.065f })
	{
		Land.Tone(At, 120.f, 58.f, 0.03f, 0.05f, 0.9f);
		Land.NoiseBurst(At, 0.001f, 0.035f, 150.f, 2200.f, 0.7f);
	}
	Rustle(Land, 0.06f, 0.3f, 0.3f);
	bOk &= SaveSound(Root / TEXT("S_Drop_Land"), Land, Feet, nullptr);

	bOk &= SaveTransportSounds(Root);
	bOk &= IronveilBunkerSoundsContent::Build();
	return SaveBoardingSteps(Root) && bOk;
}
