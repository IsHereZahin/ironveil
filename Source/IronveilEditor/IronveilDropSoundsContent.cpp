#include "IronveilDropSoundsContent.h"

#include "IronveilSoundCraft.h"

bool IronveilDropSoundsContent::Build()
{
	using namespace IronveilSoundCraft;

	const FString Root = TEXT("/Game/Items/Sounds");
	// The plane is heard over the whole land it flies across, a hum by the time it has gone; a canopy as far as it matters.
	USoundAttenuation* const Engines = MakeAttenuation(Root / TEXT("SA_Drop_Plane"), 3000.f, 60000.f, /*bMuffle*/ true);
	USoundAttenuation* const Near = MakeAttenuation(Root / TEXT("SA_Drop_Canopy"), 800.f, 14000.f, /*bMuffle*/ true);
	USoundAttenuation* const Feet = MakeAttenuation(Root / TEXT("SA_Drop_Land"), 250.f, 3000.f, /*bMuffle*/ false);
	USoundConcurrency* const Voices = MakeConcurrency(Root / TEXT("SC_Drop_Canopy"), 6);
	if (!Engines || !Near || !Feet || !Voices)
	{
		return false;
	}

	// Two five-bladed propellers a little out of step, so the hum beats slowly, over the rush of their exhausts.
	FSynth Plane(4.f, 41);
	for (const float Beat : { 82.f, 83.25f })
	{
		Plane.Hum(Beat, 0.5f);
		Plane.Hum(Beat * 2.f, 0.34f);
		Plane.Hum(Beat * 3.f, 0.2f);
		Plane.Hum(Beat * 4.f, 0.11f);
		Plane.Hum(Beat * 6.f, 0.05f);
	}
	Plane.NoiseBed(60.f, 420.f, 0.9f, 0.12f, 5);
	Plane.NoiseBed(500.f, 2600.f, 0.16f);
	Plane.Saturate(1.1f);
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
	return SaveSound(Root / TEXT("S_Drop_Land"), Land, Feet, nullptr) && bOk;
}
