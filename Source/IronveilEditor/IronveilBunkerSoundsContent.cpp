#include "IronveilBunkerSoundsContent.h"

#include "Drop/IronveilOpeningSounds.h"
#include "IronveilSoundCraft.h"
#include "World/IronveilAircraftBunker.h"

namespace IronveilBunkerSoundsDetail
{
	using IronveilSoundCraft::FEcho;
	using IronveilSoundCraft::FNote;
	using IronveilSoundCraft::FSynth;

	constexpr double GateFrom = IronveilOpeningSounds::Gate.From;

	/** A time of the start's clock in the gate's sound. */
	constexpr float InGate(double Seconds) { return static_cast<float>(Seconds - GateFrom); }

	// -- The horn.

	/** How often a cog of its wheel strikes the plate (seconds, Hz): the motor runs up, holds, and runs down; twice. */
	const FVector2f Cogs[] = { { 0.f, 118.f }, { 0.05f, 215.f }, { 0.11f, 296.f }, { 0.18f, 318.f }, { 0.33f, 323.f }, { 0.4f, 282.f }, { 0.5f, 165.f }, { 0.54f, 150.f },
		{ 0.6f, 236.f }, { 0.67f, 304.f }, { 0.75f, 321.f }, { 0.92f, 326.f }, { 1.f, 286.f }, { 1.13f, 172.f }, { 1.3f, 110.f } };
	const FVector2f Calls[] = { { 0.f, 0.f }, { 0.03f, 0.3f }, { 0.12f, 0.9f }, { 0.2f, 1.f }, { 0.34f, 0.95f }, { 0.42f, 0.5f }, { 0.5f, 0.1f }, { 0.54f, 0.08f }, { 0.6f, 0.5f },
		{ 0.68f, 0.95f }, { 0.76f, 1.f }, { 0.93f, 0.95f }, { 1.02f, 0.45f }, { 1.14f, 0.08f }, { 1.24f, 0.f } };

	/** A tin horn's throat: it honks at these and lets little past beside them. */
	const FNote Throat[] = { { 480.f, 0.0011f, 0.9f }, { 905.f, 0.0012f, 1.f }, { 1540.f, 0.0009f, 0.7f }, { 2520.f, 0.0007f, 0.4f } };

	/** The walls beside the gate, the other horn across it, the hill's flanks, and the woods and slopes beyond the strip. */
	const FEcho HornComesBack[] = { { 0.043f, 0.3f, 2600.f }, { 0.107f, 0.34f, 2200.f }, { 0.171f, 0.16f, 1700.f }, { 0.39f, 0.13f, 1300.f }, { 0.56f, 0.1f, 1050.f }, { 0.83f, 0.11f, 850.f }, { 1.27f, 0.06f, 650.f } };

	/**
	 * An old klaxon: a motor drives a cogged wheel against a steel plate at the end of a horn. Its note is rough, comes up from
	 * below and sinks again as the wheel runs out, which no siren and no electronic alarm does.
	 */
	FSynth MakeHorn()
	{
		FSynth Horn(static_cast<float>(IronveilOpeningSounds::Horn.Lasts), 61);
		for (int32 Overtone = 1; Overtone <= 16; ++Overtone)
		{
			Horn.Glide(Cogs, static_cast<float>(Overtone), 0.5f / FMath::Pow(static_cast<float>(Overtone), 0.6f));
		}
		// The wheel has eleven cogs and does not run true: once round, some strike harder.
		for (const float Beside : { 1.f - 1.f / 11.f, 1.f + 1.f / 11.f, 2.f - 1.f / 11.f, 2.f + 1.f / 11.f, 3.f + 1.f / 11.f })
		{
			Horn.Glide(Cogs, Beside, 0.13f);
		}
		Horn.NoiseBed(500.f, 3000.f, 0.5f);
		Horn.Shape(Calls);
		Horn.Saturate(0.7f);
		Horn.Resonate(Throat, 0.1f);
		// What the uneven strokes leave far under its note no speaker plays.
		Horn.Thin(160.f);
		Horn.Dull(3600.f);
		Horn.Echo(HornComesBack);
		Horn.Room(1.5f, 0.045f, 1300.f);
		const FVector2f DiesAway[] = { { 2.25f, 1.f }, { 2.67f, 0.f } };
		Horn.Shape(DiesAway);
		return Horn;
	}

	// -- The gate.

	/** A leaf of ribbed plate ten metres high: many low notes close together, soon gone. */
	const FNote LeafNotes[] = { { 61.f, 0.09f, 0.8f }, { 97.f, 0.08f, 0.8f }, { 143.f, 0.07f, 0.9f }, { 212.f, 0.06f, 1.f }, { 317.f, 0.05f, 1.f }, { 468.f, 0.045f, 0.9f }, { 689.f, 0.035f, 0.7f },
		{ 1013.f, 0.025f, 0.5f }, { 1490.f, 0.018f, 0.3f } };

	/** Something of steel strikes the leaf or its rail: a blow of so much weight, as bright as that, drawn into Sound to be sent through the leaf. */
	void Strike(FSynth& Sound, float At, float Weight, float HighCut)
	{
		Sound.NoiseBurst(At, 0.0015f, 0.011f, 50.f, HighCut, 9.f * Weight);
		Sound.NoiseBurst(At, 0.004f, 0.045f, 40.f, 0.3f * HighCut, 5.f * Weight);
	}

	/** The three bolts of the lock on the middle leaves' edges, the upper one first: each is freed, and falls into its shoe. */
	void DropBolts(FSynth& Blows, FSynth& Rings)
	{
		struct FBolt
		{
			float At;
			float Weight;
			float Pitch;
		};
		const FBolt Bolts[] = { { 0.09f, 0.75f, 1.07f }, { 0.25f, 0.85f, 0.96f }, { 0.44f, 1.1f, 0.87f } };
		for (const FBolt& Bolt : Bolts)
		{
			Rings.NoiseBurst(Bolt.At - 0.055f, 0.001f, 0.006f, 700.f, 3600.f, 0.5f * Bolt.Weight);
			Strike(Blows, Bolt.At, Bolt.Weight, 1500.f);
			Rings.Tone(Bolt.At, 92.f * Bolt.Pitch, 64.f * Bolt.Pitch, 0.03f, 0.05f, 0.8f * Bolt.Weight);
			// The bar itself, as thick as an arm: no bell, but one hears that it is solid.
			for (const FNote& Note : { FNote{ 231.f, 0.075f, 0.24f }, FNote{ 402.f, 0.09f, 0.22f }, FNote{ 655.f, 0.08f, 0.17f }, FNote{ 1088.f, 0.055f, 0.1f }, FNote{ 1717.f, 0.035f, 0.05f } })
			{
				Rings.Tone(Bolt.At, Note.Pitch * Bolt.Pitch, Note.Pitch * Bolt.Pitch, 0.01f, Note.Rings, Note.Level * Bolt.Weight);
			}
		}
	}

	/** The jolt: the slack goes out of the drive, all four leaves give, and what is loose on them chatters. */
	void Jolt(FSynth& Blows, FSynth& Rings, FRandomStream& Random)
	{
		const float At = InGate(IronveilBunkerGate::JoltAt);
		Strike(Blows, At, 1.25f, 620.f);
		Strike(Blows, At + 0.035f, 0.7f, 500.f);
		Rings.Tone(At, 78.f, 47.f, 0.05f, 0.16f, 1.3f);
		for (int32 Tick = 0; Tick < 9; ++Tick)
		{
			Rings.NoiseBurst(At + 0.05f + 0.036f * Tick + Random.FRandRange(-0.012f, 0.012f), 0.0008f, 0.007f, 500.f, 2600.f, Random.FRandRange(0.15f, 0.5f) * (1.f - 0.09f * Tick));
		}
	}

	/** The gate's leaves: how many times as far as the others it goes, and where its two wheels stand while it is shut (cm from the middle). */
	struct FLeafWay
	{
		double Goes;
		double Wheels[2];
	};
	const FLeafWay Leaves[] = { { IronveilBunkerGate::InnerGoes, { 130.0, 745.0 } }, { -IronveilBunkerGate::InnerGoes, { -130.0, -745.0 } }, { IronveilBunkerGate::OuterGoes, { 1005.0, 1620.0 } },
		{ -IronveilBunkerGate::OuterGoes, { -1005.0, -1620.0 } } };
	/** The joints of the rails they run on, laid in lengths of about six metres (cm from the middle), one of the two rails' and the other's. */
	const double Joints[2][8] = { { -2210.0, -1610.0, -1010.0, -410.0, 190.0, 790.0, 1390.0, 1990.0 }, { -2480.0, -1905.0, -1300.0, -700.0, -80.0, 520.0, 1130.0, 1735.0 } };

	/** Every wheel over every joint, at the moment its leaf has brought it there. */
	void KnockAtJoints(FSynth& Blows, FSynth& Rings, FRandomStream& Random)
	{
		constexpr double Step = 0.004;
		constexpr double FullPace = 0.138;
		double Before = IronveilBunkerGate::GetShare(GateFrom);
		for (double Seconds = GateFrom + Step; Seconds < IronveilDropClock::GateOpen + Step; Seconds += Step)
		{
			const double Now = IronveilBunkerGate::GetShare(Seconds);
			const float Pace = static_cast<float>((Now - Before) / Step / FullPace);
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Leaves); ++Index)
			{
				for (const double Wheel : Leaves[Index].Wheels)
				{
					const double Was = Wheel + Leaves[Index].Goes * Before;
					const double Is = Wheel + Leaves[Index].Goes * Now;
					for (const double Joint : Joints[Index / 2])
					{
						if ((Was < Joint) != (Is < Joint))
						{
							// The outer leaves are half as fast, and further off.
							const float Weight = Random.FRandRange(0.5f, 1.f) * (Index < 2 ? 1.f : 0.65f) * (0.35f + 0.65f * FMath::Min(Pace, 1.f));
							const float At = InGate(Seconds);
							Strike(Blows, At, Weight, Random.FRandRange(800.f, 1300.f));
							Rings.Tone(At, 96.f, 71.f, 0.02f, 0.03f, 0.55f * Weight);
							const float Rail = Random.FRandRange(0.93f, 1.07f);
							Rings.Tone(At, 388.f * Rail, 386.f * Rail, 0.01f, 0.05f, 0.15f * Weight);
							Rings.Tone(At, 927.f * Rail, 924.f * Rail, 0.01f, 0.035f, 0.08f * Weight);
						}
					}
				}
			}
			Before = Now;
		}
	}

	/** A line by the leaves' pace (1 as fast as they get) to the power of Grows, times Level. */
	TArray<FVector2f> ByPace(float Grows, float Level)
	{
		constexpr double Step = 0.05;
		constexpr double FullPace = 0.138;
		TArray<FVector2f> Line;
		for (double Seconds = GateFrom; Seconds < IronveilDropClock::GateOpen + 0.2; Seconds += Step)
		{
			const double Pace = FMath::Max((IronveilBunkerGate::GetShare(Seconds + Step * 0.5) - IronveilBunkerGate::GetShare(Seconds - Step * 0.5)) / Step / FullPace, 0.0);
			// The jolt has a sound of its own.
			Line.Add(FVector2f(InGate(Seconds), Seconds < IronveilBunkerGate::JoltAt + 0.2 ? 0.f : Level * FMath::Pow(static_cast<float>(FMath::Min(Pace, 1.0)), Grows)));
		}
		Line.Add(FVector2f(InGate(IronveilDropClock::GateOpen + 0.25), 0.f));
		return Line;
	}

	/** The wheels on their rails: a rumble one feels, and over it the rolling steel, both as fast as the leaves are. */
	void Roll(FSynth& Gate)
	{
		const float Seconds = static_cast<float>(IronveilOpeningSounds::Gate.Lasts);
		FSynth Rumble(Seconds, 63);
		// Flat places on eight wheels that are not alike: it never beats evenly.
		Rumble.NoiseBed(35.f, 150.f, 2.f, 0.45f, 17);
		Rumble.NoiseBed(60.f, 260.f, 1.2f, 0.5f, 29);
		Rumble.Shape(ByPace(0.8f, 1.f));
		Gate.Mix(Rumble);

		FSynth Steel(Seconds, 64);
		Steel.NoiseBed(180.f, 900.f, 1.5f, 0.5f, 23);
		Steel.NoiseBed(500.f, 2600.f, 0.8f, 0.6f, 37);
		Steel.Resonate(LeafNotes, 0.35f);
		Steel.Shape(ByPace(1.3f, 0.42f));
		Gate.Mix(Steel);

		// The drive behind it: a geared motor that labours as it sets them going.
		FSynth Drive(Seconds, 65);
		const TArray<FVector2f> Turns = ByPace(0.7f, 1.f);
		TArray<FVector2f> Pitch;
		for (const FVector2f& Turn : Turns)
		{
			// The load on it is never the same for long.
			const float Labours = 1.f + 0.014f * FMath::Sin(4.1f * Turn.X) + 0.011f * FMath::Sin(9.7f * Turn.X);
			Pitch.Add(FVector2f(Turn.X, (64.f + 58.f * Turn.Y) * Labours));
		}
		for (const FNote& Note : { FNote{ 1.f, 0.f, 0.09f }, FNote{ 2.f, 0.f, 0.11f }, FNote{ 3.03f, 0.f, 0.07f }, FNote{ 5.f, 0.f, 0.055f }, FNote{ 7.96f, 0.f, 0.03f } })
		{
			Drive.Glide(Pitch, Note.Pitch, Note.Level);
		}
		Drive.Shape(ByPace(0.4f, 1.f));
		Gate.Mix(Drive);
	}

	/** Steel that sticks and slips under tons: a groan as they set off, a shorter one as they come to rest. */
	void Groan(FSynth& Gate, FRandomStream& Random)
	{
		const float Goes = InGate(IronveilBunkerGate::JoltAt + 0.3);
		const float Rests = InGate(IronveilDropClock::GateOpen);
		FSynth Steel(static_cast<float>(IronveilOpeningSounds::Gate.Lasts), 66);
		TArray<FVector2f> Pitch;
		for (float At = Goes; At < Rests; At += 0.07f)
		{
			// Up as they gather speed, down as they lose it; never quite steady.
			const float Up = FMath::Min((At - Goes) / 1.3f, (Rests - At) / 1.1f);
			Pitch.Add(FVector2f(At, (104.f + 62.f * FMath::Clamp(Up, 0.f, 1.f)) * Random.FRandRange(0.965f, 1.035f)));
		}
		for (int32 Overtone = 1; Overtone <= 9; ++Overtone)
		{
			Steel.Glide(Pitch, static_cast<float>(Overtone), 0.3f / FMath::Pow(static_cast<float>(Overtone), 0.5f));
		}
		Steel.NoiseBed(200.f, 1400.f, 0.5f);
		const FVector2f Loudness[] = { { Goes - 0.02f, 0.f }, { Goes + 0.12f, 0.75f }, { Goes + 0.4f, 0.5f }, { Goes + 0.62f, 0.95f }, { Goes + 1.f, 0.35f }, { Goes + 1.5f, 0.f },
			{ Rests - 1.05f, 0.f }, { Rests - 0.7f, 0.4f }, { Rests - 0.45f, 0.18f }, { Rests - 0.2f, 0.6f }, { Rests, 0.f } };
		Steel.Shape(Loudness);
		Steel.Resonate(LeafNotes, 0.2f);
		Gate.Mix(Steel, 0.f, 0.75f);
	}

	/** They stand open: both halves come up against their stops, the one a breath after the other, and the drive's brake falls in. */
	void Stop(FSynth& Blows, FSynth& Rings, FRandomStream& Random)
	{
		const float At = InGate(IronveilDropClock::GateOpen);
		Strike(Blows, At, 1.6f, 760.f);
		Strike(Blows, At + 0.085f, 1.1f, 640.f);
		Rings.Tone(At, 84.f, 44.f, 0.06f, 0.2f, 1.5f);
		Rings.Tone(At + 0.085f, 90.f, 52.f, 0.05f, 0.12f, 0.8f);
		for (int32 Tick = 0; Tick < 7; ++Tick)
		{
			Rings.NoiseBurst(At + 0.1f + 0.045f * Tick + Random.FRandRange(-0.015f, 0.015f), 0.0008f, 0.008f, 450.f, 2400.f, Random.FRandRange(0.15f, 0.45f) * (1.f - 0.12f * Tick));
		}
		Strike(Blows, At + 0.52f, 0.3f, 1500.f);
		Rings.Tone(At + 0.52f, 512.f, 509.f, 0.01f, 0.05f, 0.14f);
	}

	FSynth MakeGate()
	{
		const float Seconds = static_cast<float>(IronveilOpeningSounds::Gate.Lasts);
		FRandomStream Random(67);
		FSynth Gate(Seconds, 62);
		FSynth Blows(Seconds, 68);
		FSynth Rings(Seconds, 69);
		DropBolts(Blows, Rings);
		Jolt(Blows, Rings, Random);
		KnockAtJoints(Blows, Rings, Random);
		Stop(Blows, Rings, Random);
		Blows.Resonate(LeafNotes, 0.5f);
		Roll(Gate);
		Groan(Gate, Random);
		Gate.Mix(Blows);
		Gate.Mix(Rings);
		Gate.Saturate(0.6f);
		Gate.Dull(4200.f);
		// The hall behind it, more of which answers the further it stands open.
		Gate.Room(1.9f, 0.09f, 1500.f);
		const FVector2f DiesAway[] = { { Seconds - 0.7f, 1.f }, { Seconds - 0.02f, 0.f } };
		Gate.Shape(DiesAway);
		return Gate;
	}
}

bool IronveilBunkerSoundsContent::Build()
{
	using namespace IronveilBunkerSoundsDetail;

	const FString Root = TEXT("/Game/Items/Sounds");
	// As loud all over the apron as something seven metres high and thirty-five broad is; heard, if dully, a few hundred metres off.
	USoundAttenuation* const Fade = IronveilSoundCraft::MakeAttenuation(Root / TEXT("SA_Gate"), 4000.f, 40000.f, /*bMuffle*/ true);
	if (!Fade)
	{
		return false;
	}
	FSynth Horn = MakeHorn();
	bool bOk = IronveilSoundCraft::SaveSound(Root / IronveilOpeningSounds::Horn.Name, Horn, Fade, nullptr);
	FSynth Gate = MakeGate();
	bOk &= IronveilSoundCraft::SaveSound(Root / IronveilOpeningSounds::Gate.Name, Gate, Fade, nullptr);
	return bOk;
}
