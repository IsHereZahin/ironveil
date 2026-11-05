#include "IronveilWeaponSoundsContent.h"

#include "Factories/SoundFactory.h"
#include "HAL/FileManager.h"
#include "IronveilEditorAssets.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundConcurrency.h"
#include "Sound/SoundWave.h"
#include "UObject/Package.h"

namespace
{
	const FString SoundsRoot = TEXT("/Game/Weapons/Sounds");
	constexpr int32 SampleRate = 44100;

	/** A mono buffer and the means to draw a sound into it: filtered noise bursts, gliding tones, saturation. */
	class FSynth
	{
	public:
		FSynth(float Seconds, int32 Seed)
			: Random(Seed)
		{
			Samples.SetNumZeroed(FMath::CeilToInt(Seconds * SampleRate));
		}

		/**
		 * Noise between LowCut and HighCut Hz: rising over Attack seconds from Start, then dying away with time constant
		 * Decay. The two one-pole filters make a soft band-pass.
		 */
		void NoiseBurst(float Start, float Attack, float Decay, float LowCut, float HighCut, float Level)
		{
			const float HighAlpha = OnePole(HighCut);
			const float LowAlpha = OnePole(LowCut);
			float Low = 0.f;
			float Band = 0.f;
			for (int32 Index = StartIndex(Start); Index < Samples.Num(); ++Index)
			{
				const float Envelope = EnvelopeAt(Index / static_cast<float>(SampleRate) - Start, Attack, Decay);
				if (Envelope < 1e-4f && Index > StartIndex(Start + Attack))
				{
					break;
				}
				const float White = Random.FRandRange(-1.f, 1.f);
				Band += HighAlpha * (White - Band);
				Low += LowAlpha * (Band - Low);
				Samples[Index] += (Band - Low) * Envelope * Level;
			}
		}

		/** A sine gliding from FreqStart to FreqEnd (time constant Glide), dying away with time constant Decay. */
		void Tone(float Start, float FreqStart, float FreqEnd, float Glide, float Decay, float Level)
		{
			double Phase = 0.0;
			for (int32 Index = StartIndex(Start); Index < Samples.Num(); ++Index)
			{
				const float Age = Index / static_cast<float>(SampleRate) - Start;
				const float Envelope = EnvelopeAt(Age, 0.0005f, Decay);
				if (Envelope < 1e-4f && Age > 0.001f)
				{
					break;
				}
				const float Frequency = FreqEnd + (FreqStart - FreqEnd) * FMath::Exp(-Age / FMath::Max(Glide, 1e-4f));
				Phase += UE_TWO_PI * Frequency / SampleRate;
				Samples[Index] += FMath::Sin(static_cast<float>(Phase)) * Envelope * Level;
			}
		}

		/** Soft saturation: louder Drive squashes the peaks, as a gunshot does a microphone. */
		void Saturate(float Drive)
		{
			const float Scale = 1.f / FMath::Tanh(Drive);
			for (float& Sample : Samples)
			{
				Sample = FMath::Tanh(Sample * Drive) * Scale;
			}
		}

		void Normalize(float Peak)
		{
			float Loudest = UE_KINDA_SMALL_NUMBER;
			for (const float Sample : Samples)
			{
				Loudest = FMath::Max(Loudest, FMath::Abs(Sample));
			}
			for (float& Sample : Samples)
			{
				Sample *= Peak / Loudest;
			}
		}

		/** The whole sound as a 16-bit mono .wav file. */
		TArray<uint8> ToWav() const
		{
			TArray<uint8> Wav;
			auto Write32 = [&Wav](uint32 Value) { Wav.Append(reinterpret_cast<const uint8*>(&Value), 4); };
			auto Write16 = [&Wav](uint16 Value) { Wav.Append(reinterpret_cast<const uint8*>(&Value), 2); };
			auto WriteTag = [&Wav](const char* Tag) { Wav.Append(reinterpret_cast<const uint8*>(Tag), 4); };
			const uint32 DataBytes = Samples.Num() * 2;
			WriteTag("RIFF");
			Write32(36 + DataBytes);
			WriteTag("WAVE");
			WriteTag("fmt ");
			Write32(16);
			Write16(1);
			Write16(1);
			Write32(SampleRate);
			Write32(SampleRate * 2);
			Write16(2);
			Write16(16);
			WriteTag("data");
			Write32(DataBytes);
			for (const float Sample : Samples)
			{
				Write16(static_cast<uint16>(static_cast<int16>(FMath::Clamp(Sample, -1.f, 1.f) * 32767.f)));
			}
			return Wav;
		}

	private:
		static float OnePole(float Cutoff)
		{
			return 1.f - FMath::Exp(-UE_TWO_PI * FMath::Clamp(Cutoff, 1.f, SampleRate * 0.45f) / SampleRate);
		}

		static float EnvelopeAt(float Age, float Attack, float Decay)
		{
			if (Age < 0.f)
			{
				return 0.f;
			}
			if (Age < Attack)
			{
				return Age / FMath::Max(Attack, 1e-5f);
			}
			return FMath::Exp(-(Age - Attack) / FMath::Max(Decay, 1e-5f));
		}

		static int32 StartIndex(float Seconds)
		{
			return FMath::Max(FMath::RoundToInt(Seconds * SampleRate), 0);
		}

		FRandomStream Random;
		TArray<float> Samples;
	};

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

	/** Cloth and metal sliding past each other: a soft swell of noise. */
	void Rustle(FSynth& Sound, float At, float Length, float Level)
	{
		Sound.NoiseBurst(At, Length * 0.4f, Length * 0.35f, 300.f, 3000.f, Level);
	}

	UObject* NewAsset(UClass* Class, const FString& Name)
	{
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(SoundsRoot / Name, FPackageName::GetAssetPackageExtension());
		return Package ? NewObject<UObject>(Package, Class, *Name, RF_Public | RF_Standalone) : nullptr;
	}

	/**
	 * How a sound fades with distance: full within Inner cm, gone at Inner + Falloff, and (with Muffle) duller the
	 * further away it is, as distant gunfire sounds.
	 */
	USoundAttenuation* MakeAttenuation(const FString& Name, float Inner, float Falloff, bool bMuffle)
	{
		USoundAttenuation* Attenuation = Cast<USoundAttenuation>(NewAsset(USoundAttenuation::StaticClass(), Name));
		if (!Attenuation)
		{
			return nullptr;
		}
		FSoundAttenuationSettings& Settings = Attenuation->Attenuation;
		Settings.bAttenuate = true;
		Settings.bSpatialize = true;
		Settings.AttenuationShape = EAttenuationShape::Sphere;
		Settings.AttenuationShapeExtents = FVector(Inner, 0.f, 0.f);
		Settings.FalloffDistance = Falloff;
		Settings.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
		Settings.bAttenuateWithLPF = bMuffle;
		Settings.LPFRadiusMin = Inner * 3.f;
		Settings.LPFRadiusMax = Inner + Falloff;
		Settings.LPFFrequencyAtMin = 20000.f;
		Settings.LPFFrequencyAtMax = 2500.f;
		return IronveilEditorAssets::SaveAsset(Attenuation) ? Attenuation : nullptr;
	}

	/** At most MaxVoices of the sounds sharing it play at once; past that the farthest stop first. */
	USoundConcurrency* MakeConcurrency(const FString& Name, int32 MaxVoices)
	{
		USoundConcurrency* Concurrency = Cast<USoundConcurrency>(NewAsset(USoundConcurrency::StaticClass(), Name));
		if (!Concurrency)
		{
			return nullptr;
		}
		Concurrency->Concurrency.MaxCount = MaxVoices;
		Concurrency->Concurrency.ResolutionRule = EMaxConcurrentResolutionRule::StopFarthestThenOldest;
		return IronveilEditorAssets::SaveAsset(Concurrency) ? Concurrency : nullptr;
	}

	/** Imports Sound as a sound wave through the engine's .wav importer, with its attenuation and voice limit. */
	bool SaveSound(const FString& Name, FSynth& Sound, USoundAttenuation* Attenuation, USoundConcurrency* Concurrency)
	{
		Sound.Normalize(0.92f);
		const TArray<uint8> Wav = Sound.ToWav();
		FFileHelper::SaveArrayToFile(Wav, *(FPaths::ProjectSavedDir() / TEXT("GeneratedSounds") / (Name + TEXT(".wav"))));

		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(SoundsRoot / Name, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return false;
		}
		USoundFactory* Factory = NewObject<USoundFactory>();
		Factory->SuppressImportDialogs();
		const uint8* Cursor = Wav.GetData();
		USoundWave* Wave = Cast<USoundWave>(Factory->FactoryCreateBinary(USoundWave::StaticClass(), Package, *Name,
			RF_Public | RF_Standalone, nullptr, TEXT("wav"), Cursor, Wav.GetData() + Wav.Num(), GWarn));
		if (!Wave)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s: the .wav importer made no sound wave."), *Name);
			return false;
		}
		Wave->AttenuationSettings = Attenuation;
		if (Concurrency)
		{
			Wave->ConcurrencySet.Add(Concurrency);
		}
		return IronveilEditorAssets::SaveAsset(Wave);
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
	bOk &= SaveSound(TEXT("S_Rifle_Fire"), RifleShot, Gunfire, GunfireVoices);
	FSynth SMGShot = Gunshot(12, 0.7f, 4200.f, 0.02f, 170.f, 65.f, 0.065f, 0.2f, 0.2f, 1.5f);
	bOk &= SaveSound(TEXT("S_SMG_Fire"), SMGShot, Gunfire, GunfireVoices);
	FSynth PistolShot = Gunshot(13, 0.8f, 4800.f, 0.022f, 190.f, 72.f, 0.07f, 0.22f, 0.22f, 1.5f);
	bOk &= SaveSound(TEXT("S_Pistol_Fire"), PistolShot, Gunfire, GunfireVoices);

	FSynth DryFire(0.2f, 21);
	Click(DryFire, 0.f, 2900.f, 0.8f);
	Click(DryFire, 0.04f, 2100.f, 0.5f);
	bOk &= SaveSound(TEXT("S_DryFire"), DryFire, Handling, nullptr);

	// Magazine release, the old one sliding out, the new one seated, the bolt or slide sent home.
	FSynth RifleReload(1.9f, 22);
	Click(RifleReload, 0.12f, 2300.f, 0.6f);
	Rustle(RifleReload, 0.18f, 0.25f, 0.35f);
	Clack(RifleReload, 0.95f, 0.9f);
	Click(RifleReload, 1.4f, 2600.f, 0.7f);
	Clack(RifleReload, 1.52f, 0.7f);
	bOk &= SaveSound(TEXT("S_Rifle_Reload"), RifleReload, Handling, nullptr);
	FSynth PistolReload(1.35f, 23);
	Click(PistolReload, 0.08f, 2600.f, 0.6f);
	Rustle(PistolReload, 0.12f, 0.18f, 0.3f);
	Clack(PistolReload, 0.7f, 0.85f);
	Click(PistolReload, 1.05f, 2900.f, 0.6f);
	Clack(PistolReload, 1.12f, 0.6f);
	bOk &= SaveSound(TEXT("S_Pistol_Reload"), PistolReload, Handling, nullptr);

	FSynth Draw(0.45f, 24);
	Rustle(Draw, 0.f, 0.25f, 0.55f);
	Click(Draw, 0.26f, 2200.f, 0.5f);
	bOk &= SaveSound(TEXT("S_Draw"), Draw, Handling, nullptr);
	FSynth Holster(0.4f, 25);
	Rustle(Holster, 0.f, 0.22f, 0.5f);
	Holster.Tone(0.24f, 180.f, 120.f, 0.02f, 0.05f, 0.4f);
	Holster.NoiseBurst(0.24f, 0.001f, 0.03f, 100.f, 1200.f, 0.4f);
	bOk &= SaveSound(TEXT("S_Holster"), Holster, Handling, nullptr);

	// A bullet striking something hard: a crack, a ring, a spray of debris. Striking a body: a dull thud.
	FSynth SurfaceHit(0.35f, 26);
	SurfaceHit.NoiseBurst(0.f, 0.0002f, 0.006f, 1500.f, 14000.f, 1.f);
	SurfaceHit.Tone(0.f, 900.f, 650.f, 0.02f, 0.025f, 0.5f);
	SurfaceHit.NoiseBurst(0.003f, 0.004f, 0.09f, 200.f, 4000.f, 0.35f);
	bOk &= SaveSound(TEXT("S_Impact_Surface"), SurfaceHit, Impacts, nullptr);
	FSynth BodyHit(0.3f, 27);
	BodyHit.NoiseBurst(0.f, 0.001f, 0.045f, 60.f, 700.f, 1.f);
	BodyHit.Tone(0.f, 140.f, 80.f, 0.03f, 0.06f, 0.8f);
	bOk &= SaveSound(TEXT("S_Impact_Body"), BodyHit, Impacts, nullptr);

	// A spent case landing: bright brass rings.
	FSynth CaseBounce(0.25f, 28);
	CaseBounce.NoiseBurst(0.f, 0.0001f, 0.002f, 3000.f, 14000.f, 0.4f);
	CaseBounce.Tone(0.f, 5200.f, 5150.f, 0.02f, 0.05f, 0.6f);
	CaseBounce.Tone(0.f, 7350.f, 7300.f, 0.02f, 0.035f, 0.4f);
	CaseBounce.Tone(0.f, 3100.f, 3080.f, 0.02f, 0.06f, 0.3f);
	bOk &= SaveSound(TEXT("S_Case_Bounce"), CaseBounce, Handling, nullptr);

	// A grenade: the blast's crack, a deep boom gliding down, a long rumble and a patter of debris, heard far away.
	USoundAttenuation* Blasts = MakeAttenuation(TEXT("SA_Explosion"), 900.f, 22000.f, /*bMuffle*/ true);
	FSynth Explosion(2.6f, 29);
	Explosion.NoiseBurst(0.f, 0.0005f, 0.012f, 800.f, 16000.f, 1.f);
	Explosion.NoiseBurst(0.f, 0.002f, 0.22f, 60.f, 2400.f, 1.f);
	Explosion.Tone(0.f, 95.f, 32.f, 0.12f, 0.45f, 1.f);
	Explosion.NoiseBurst(0.02f, 0.08f, 0.9f, 30.f, 400.f, 0.7f);
	Explosion.NoiseBurst(0.25f, 0.05f, 0.5f, 1500.f, 7000.f, 0.12f);
	Explosion.Saturate(2.2f);
	bOk &= Blasts && SaveSound(TEXT("S_Explosion"), Explosion, Blasts, nullptr);
	// The pin pulled and the spoon flicking free.
	FSynth GrenadePin(0.45f, 30);
	Click(GrenadePin, 0.f, 3400.f, 0.7f);
	Rustle(GrenadePin, 0.02f, 0.12f, 0.25f);
	GrenadePin.Tone(0.2f, 4100.f, 4000.f, 0.02f, 0.09f, 0.35f);
	Click(GrenadePin, 0.2f, 2600.f, 0.5f);
	bOk &= SaveSound(TEXT("S_Grenade_Pin"), GrenadePin, Handling, nullptr);
	// A heavy metal body knocking on the ground.
	FSynth GrenadeBounce(0.3f, 31);
	GrenadeBounce.NoiseBurst(0.f, 0.0003f, 0.008f, 400.f, 6000.f, 0.8f);
	GrenadeBounce.Tone(0.f, 620.f, 540.f, 0.02f, 0.04f, 0.6f);
	GrenadeBounce.Tone(0.f, 1450.f, 1400.f, 0.02f, 0.025f, 0.3f);
	bOk &= SaveSound(TEXT("S_Grenade_Bounce"), GrenadeBounce, Impacts, nullptr);
	return bOk;
}
