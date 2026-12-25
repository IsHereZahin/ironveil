#include "IronveilWeaponSoundsContent.h"

#include "IronveilSoundCraft.h"

namespace
{
	using IronveilSoundCraft::FSynth;
	using IronveilSoundCraft::Rustle;

	const FString SoundsRoot = TEXT("/Game/Weapons/Sounds");

	/**
	 * A gunshot: a bright crack of a few milliseconds, the blast (noise up to BodyCut Hz), a low thump gliding down, and
	 * the echo off the surroundings, squashed together by saturation.
	 */
	FSynth Gunshot(int32 Seed, float Seconds, float BodyCut, float BodyDecay, float ThumpStart, float ThumpEnd, float ThumpDecay,
		float EchoDecay, float EchoLevel, float Drive)
	{
		FSynth Shot(Seconds, Seed);
		Shot.NoiseBurst(0.f, 0.0003f, 0.0035f, 1500.f, 16000.f, 1.f);
		Shot.NoiseBurst(0.f, 0.0005f, BodyDecay, 120.f, BodyCut, 0.9f);
		Shot.Tone(0.f, ThumpStart, ThumpEnd, 0.04f, ThumpDecay, 0.9f);
		Shot.NoiseBurst(0.004f, 0.012f, EchoDecay, 80.f, 1400.f, EchoLevel);
		Shot.Saturate(Drive);
		return Shot;
	}

	/** A small metal click (a catch, a trigger): a tick of noise and a short ring. */
	void Click(FSynth& Sound, float At, float Ring, float Level)
	{
		Sound.NoiseBurst(At, 0.0002f, 0.0025f, 2000.f, 12000.f, Level * 0.8f);
		Sound.Tone(At, Ring, Ring * 0.97f, 0.01f, 0.018f, Level * 0.6f);
		Sound.Tone(At, Ring * 2.7f, Ring * 2.6f, 0.01f, 0.008f, Level * 0.3f);
	}

	/** A heavier clack (a magazine seating, a slide or bolt slamming home): a click with weight under it. */
	void Clack(FSynth& Sound, float At, float Level)
	{
		Click(Sound, At, 1300.f, Level);
		Sound.Tone(At, 220.f, 150.f, 0.02f, 0.05f, Level * 0.5f);
		Sound.NoiseBurst(At, 0.0005f, 0.03f, 200.f, 2500.f, Level * 0.4f);
	}

	USoundAttenuation* MakeAttenuation(const FString& Name, float Inner, float Falloff, bool bMuffle)
	{
		return IronveilSoundCraft::MakeAttenuation(SoundsRoot / Name, Inner, Falloff, bMuffle);
	}

	USoundConcurrency* MakeConcurrency(const FString& Name, int32 MaxVoices)
	{
		return IronveilSoundCraft::MakeConcurrency(SoundsRoot / Name, MaxVoices);
	}

	bool SaveWeaponSound(const FString& Name, FSynth& Sound, USoundAttenuation* Attenuation, USoundConcurrency* Concurrency)
	{
		return IronveilSoundCraft::SaveSound(SoundsRoot / Name, Sound, Attenuation, Concurrency);
	}
}

bool IronveilWeaponSoundsContent::Build()
{
	USoundAttenuation* Gunfire = MakeAttenuation(TEXT("SA_Gunfire"), 500.f, 14000.f, /*bMuffle*/ true);
	USoundAttenuation* Handling = MakeAttenuation(TEXT("SA_Handling"), 200.f, 2500.f, /*bMuffle*/ false);
	USoundAttenuation* Impacts = MakeAttenuation(TEXT("SA_Impact"), 200.f, 4000.f, /*bMuffle*/ true);
	USoundConcurrency* GunfireVoices = MakeConcurrency(TEXT("SC_Gunfire"), 12);
	if (!Gunfire || !Handling || !Impacts || !GunfireVoices)
	{
		return false;
	}

	bool bOk = true;
	FSynth RifleShot = Gunshot(11, 1.f, 3200.f, 0.032f, 150.f, 52.f, 0.1f, 0.3f, 0.26f, 1.6f);
	bOk &= SaveWeaponSound(TEXT("S_Rifle_Fire"), RifleShot, Gunfire, GunfireVoices);
	FSynth SMGShot = Gunshot(12, 0.7f, 4200.f, 0.02f, 170.f, 65.f, 0.065f, 0.2f, 0.2f, 1.5f);
	bOk &= SaveWeaponSound(TEXT("S_SMG_Fire"), SMGShot, Gunfire, GunfireVoices);
	FSynth PistolShot = Gunshot(13, 0.8f, 4800.f, 0.022f, 190.f, 72.f, 0.07f, 0.22f, 0.22f, 1.5f);
	bOk &= SaveWeaponSound(TEXT("S_Pistol_Fire"), PistolShot, Gunfire, GunfireVoices);

	FSynth DryFire(0.2f, 21);
	Click(DryFire, 0.f, 2900.f, 0.8f);
	Click(DryFire, 0.04f, 2100.f, 0.5f);
	bOk &= SaveWeaponSound(TEXT("S_DryFire"), DryFire, Handling, nullptr);

	// Magazine release, the old one sliding out, the new one seated, the bolt or slide sent home.
	FSynth RifleReload(1.9f, 22);
	Click(RifleReload, 0.12f, 2300.f, 0.6f);
	Rustle(RifleReload, 0.18f, 0.25f, 0.35f);
	Clack(RifleReload, 0.95f, 0.9f);
	Click(RifleReload, 1.4f, 2600.f, 0.7f);
	Clack(RifleReload, 1.52f, 0.7f);
	bOk &= SaveWeaponSound(TEXT("S_Rifle_Reload"), RifleReload, Handling, nullptr);
	FSynth PistolReload(1.35f, 23);
	Click(PistolReload, 0.08f, 2600.f, 0.6f);
	Rustle(PistolReload, 0.12f, 0.18f, 0.3f);
	Clack(PistolReload, 0.7f, 0.85f);
	Click(PistolReload, 1.05f, 2900.f, 0.6f);
	Clack(PistolReload, 1.12f, 0.6f);
	bOk &= SaveWeaponSound(TEXT("S_Pistol_Reload"), PistolReload, Handling, nullptr);

	FSynth Draw(0.45f, 24);
	Rustle(Draw, 0.f, 0.25f, 0.55f);
	Click(Draw, 0.26f, 2200.f, 0.5f);
	bOk &= SaveWeaponSound(TEXT("S_Draw"), Draw, Handling, nullptr);
	FSynth Holster(0.4f, 25);
	Rustle(Holster, 0.f, 0.22f, 0.5f);
	Holster.Tone(0.24f, 180.f, 120.f, 0.02f, 0.05f, 0.4f);
	Holster.NoiseBurst(0.24f, 0.001f, 0.03f, 100.f, 1200.f, 0.4f);
	bOk &= SaveWeaponSound(TEXT("S_Holster"), Holster, Handling, nullptr);

	// A bullet striking something hard: a crack, a ring, a spray of debris. Striking a body: a dull thud.
	FSynth SurfaceHit(0.35f, 26);
	SurfaceHit.NoiseBurst(0.f, 0.0002f, 0.006f, 1500.f, 14000.f, 1.f);
	SurfaceHit.Tone(0.f, 900.f, 650.f, 0.02f, 0.025f, 0.5f);
	SurfaceHit.NoiseBurst(0.003f, 0.004f, 0.09f, 200.f, 4000.f, 0.35f);
	bOk &= SaveWeaponSound(TEXT("S_Impact_Surface"), SurfaceHit, Impacts, nullptr);
	FSynth BodyHit(0.3f, 27);
	BodyHit.NoiseBurst(0.f, 0.001f, 0.045f, 60.f, 700.f, 1.f);
	BodyHit.Tone(0.f, 140.f, 80.f, 0.03f, 0.06f, 0.8f);
	bOk &= SaveWeaponSound(TEXT("S_Impact_Body"), BodyHit, Impacts, nullptr);

	// A spent case landing: bright brass rings.
	FSynth CaseBounce(0.25f, 28);
	CaseBounce.NoiseBurst(0.f, 0.0001f, 0.002f, 3000.f, 14000.f, 0.4f);
	CaseBounce.Tone(0.f, 5200.f, 5150.f, 0.02f, 0.05f, 0.6f);
	CaseBounce.Tone(0.f, 7350.f, 7300.f, 0.02f, 0.035f, 0.4f);
	CaseBounce.Tone(0.f, 3100.f, 3080.f, 0.02f, 0.06f, 0.3f);
	bOk &= SaveWeaponSound(TEXT("S_Case_Bounce"), CaseBounce, Handling, nullptr);

	// A grenade: the blast's crack, a deep boom gliding down, a long rumble and a patter of debris, heard far away.
	USoundAttenuation* Blasts = MakeAttenuation(TEXT("SA_Explosion"), 900.f, 22000.f, /*bMuffle*/ true);
	FSynth Explosion(2.6f, 29);
	Explosion.NoiseBurst(0.f, 0.0005f, 0.012f, 800.f, 16000.f, 1.f);
	Explosion.NoiseBurst(0.f, 0.002f, 0.22f, 60.f, 2400.f, 1.f);
	Explosion.Tone(0.f, 95.f, 32.f, 0.12f, 0.45f, 1.f);
	Explosion.NoiseBurst(0.02f, 0.08f, 0.9f, 30.f, 400.f, 0.7f);
	Explosion.NoiseBurst(0.25f, 0.05f, 0.5f, 1500.f, 7000.f, 0.12f);
	Explosion.Saturate(2.2f);
	bOk &= Blasts && SaveWeaponSound(TEXT("S_Explosion"), Explosion, Blasts, nullptr);
	// The pin pulled and the spoon flicking free.
	FSynth GrenadePin(0.45f, 30);
	Click(GrenadePin, 0.f, 3400.f, 0.7f);
	Rustle(GrenadePin, 0.02f, 0.12f, 0.25f);
	GrenadePin.Tone(0.2f, 4100.f, 4000.f, 0.02f, 0.09f, 0.35f);
	Click(GrenadePin, 0.2f, 2600.f, 0.5f);
	bOk &= SaveWeaponSound(TEXT("S_Grenade_Pin"), GrenadePin, Handling, nullptr);
	// A heavy metal body knocking on the ground.
	FSynth GrenadeBounce(0.3f, 31);
	GrenadeBounce.NoiseBurst(0.f, 0.0003f, 0.008f, 400.f, 6000.f, 0.8f);
	GrenadeBounce.Tone(0.f, 620.f, 540.f, 0.02f, 0.04f, 0.6f);
	GrenadeBounce.Tone(0.f, 1450.f, 1400.f, 0.02f, 0.025f, 0.3f);
	bOk &= SaveWeaponSound(TEXT("S_Grenade_Bounce"), GrenadeBounce, Impacts, nullptr);
	return bOk;
}
