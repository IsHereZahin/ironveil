#include "IronveilSoundCraft.h"

#include "Factories/SoundFactory.h"
#include "IronveilEditorAssets.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundConcurrency.h"
#include "Sound/SoundWave.h"
#include "UObject/Package.h"

namespace IronveilSoundCraft
{
	FSynth::FSynth(float Seconds, int32 Seed)
		: Random(Seed)
	{
		Samples.SetNumZeroed(FMath::CeilToInt(Seconds * SampleRate));
	}

	void FSynth::NoiseBurst(float Start, float Attack, float Decay, float LowCut, float HighCut, float Level)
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

	void FSynth::Tone(float Start, float FreqStart, float FreqEnd, float Glide, float Decay, float Level)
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

	void FSynth::NoiseBed(float LowCut, float HighCut, float Level, float Swell, int32 Swells)
	{
		TArray<float> White;
		White.Reserve(Samples.Num());
		for (int32 Index = 0; Index < Samples.Num(); ++Index)
		{
			White.Add(Random.FRandRange(-1.f, 1.f));
		}
		const float HighAlpha = OnePole(HighCut);
		const float LowAlpha = OnePole(LowCut);
		float Low = 0.f;
		float Band = 0.f;
		// The same noise twice over: by the second time round the filters start as they will end.
		for (int32 Index = -Samples.Num(); Index < Samples.Num(); ++Index)
		{
			const int32 At = Index < 0 ? Index + Samples.Num() : Index;
			Band += HighAlpha * (White[At] - Band);
			Low += LowAlpha * (Band - Low);
			if (Index >= 0)
			{
				const float Breath = 1.f - Swell * (0.5f + 0.5f * FMath::Cos(UE_TWO_PI * Swells * At / Samples.Num()));
				Samples[At] += (Band - Low) * Level * Breath;
			}
		}
	}

	void FSynth::Hum(float Frequency, float Level)
	{
		const double Seconds = static_cast<double>(Samples.Num()) / SampleRate;
		const double Turns = FMath::RoundToDouble(Frequency * Seconds);
		const double Offset = Random.FRand();
		for (int32 Index = 0; Index < Samples.Num(); ++Index)
		{
			Samples[Index] += Level * FMath::Sin(UE_DOUBLE_TWO_PI * FMath::Frac(Offset + Turns * Index / Samples.Num()));
		}
	}

	void FSynth::Glide(TConstArrayView<FVector2f> Pitch, float Overtone, float Level)
	{
		double Phase = Random.FRand();
		for (int32 Index = 0; Index < Samples.Num(); ++Index)
		{
			Samples[Index] += Level * FMath::Sin(UE_DOUBLE_TWO_PI * Phase);
			Phase = FMath::Frac(Phase + Overtone * LineAt(Pitch, Index / static_cast<float>(SampleRate)) / SampleRate);
		}
	}

	void FSynth::Shape(TConstArrayView<FVector2f> Loudness)
	{
		for (int32 Index = 0; Index < Samples.Num(); ++Index)
		{
			Samples[Index] *= LineAt(Loudness, Index / static_cast<float>(SampleRate));
		}
	}

	void FSynth::Dull(float HighCut)
	{
		const float Alpha = OnePole(HighCut);
		float Held = 0.f;
		// Twice over, as in NoiseBed: the filter starts as it will end.
		for (int32 Index = -Samples.Num(); Index < Samples.Num(); ++Index)
		{
			const int32 At = Index < 0 ? Index + Samples.Num() : Index;
			Held += Alpha * (Samples[At] - Held);
			if (Index >= 0)
			{
				Samples[At] = Held;
			}
		}
	}

	void FSynth::Thin(float LowCut)
	{
		const float Alpha = OnePole(LowCut);
		float Held = 0.f;
		for (float& Sample : Samples)
		{
			Held += Alpha * (Sample - Held);
			Sample -= Held;
		}
	}

	void FSynth::Mix(const FSynth& Layer, float At, float Level)
	{
		const int32 First = StartIndex(At);
		const int32 Count = FMath::Min(Layer.Samples.Num(), Samples.Num() - First);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Samples[First + Index] += Level * Layer.Samples[Index];
		}
	}

	void FSynth::Resonate(TConstArrayView<FNote> Notes, float Dry)
	{
		const TArray<float> In = Samples;
		for (float& Sample : Samples)
		{
			Sample *= Dry;
		}
		for (const FNote& Note : Notes)
		{
			// Two poles, as loud at the note's own pitch as what goes in.
			const double Turn = UE_DOUBLE_TWO_PI * Note.Pitch / SampleRate;
			const double Keeps = FMath::Exp(-1.0 / (static_cast<double>(Note.Rings) * SampleRate));
			const double Gain = Note.Level * (1.0 - Keeps) * FMath::Sqrt(1.0 - 2.0 * Keeps * FMath::Cos(2.0 * Turn) + Keeps * Keeps);
			const double Feed = 2.0 * Keeps * FMath::Cos(Turn);
			double Last = 0.0;
			double Before = 0.0;
			for (int32 Index = 0; Index < In.Num(); ++Index)
			{
				const double Now = Gain * In[Index] + Feed * Last - Keeps * Keeps * Before;
				Before = Last;
				Last = Now;
				Samples[Index] += static_cast<float>(Now);
			}
		}
	}

	void FSynth::Echo(TConstArrayView<FEcho> Echoes)
	{
		const TArray<float> In = Samples;
		for (const FEcho& Back : Echoes)
		{
			const float Alpha = OnePole(Back.HighCut);
			float Held = 0.f;
			for (int32 Index = StartIndex(Back.After), From = 0; Index < Samples.Num(); ++Index, ++From)
			{
				Held += Alpha * (In[From] - Held);
				Samples[Index] += Back.Level * Held;
			}
		}
	}

	void FSynth::Room(float Seconds, float Level, float HighCut)
	{
		// The ways between its walls (seconds), side by side; none is a whole number of times another, or one would hear a note.
		const float Ways[] = { 0.0583f, 0.0717f, 0.0839f, 0.0971f, 0.1123f, 0.1277f };
		// What stands about in it scatters each answer until none is heard by itself.
		const float Scatters[] = { 0.0231f, 0.0097f, 0.0041f };
		constexpr float ScattersBy = 0.6f;

		const float Alpha = OnePole(HighCut);
		TArray<float> Wet;
		Wet.SetNumZeroed(Samples.Num());
		for (const float Way : Ways)
		{
			TArray<float> Line;
			Line.SetNumZeroed(StartIndex(Way));
			const float Keeps = FMath::Pow(10.f, -3.f * Way / Seconds);
			float Held = 0.f;
			for (int32 Index = 0; Index < Samples.Num(); ++Index)
			{
				float& Cell = Line[Index % Line.Num()];
				Held += Alpha * (Cell - Held);
				Wet[Index] += Held;
				Cell = Samples[Index] + Keeps * Held;
			}
		}
		for (const float Way : Scatters)
		{
			TArray<float> Line;
			Line.SetNumZeroed(StartIndex(Way));
			for (int32 Index = 0; Index < Wet.Num(); ++Index)
			{
				float& Cell = Line[Index % Line.Num()];
				const float Back = Cell - ScattersBy * Wet[Index];
				Cell = Wet[Index] + ScattersBy * Back;
				Wet[Index] = Back;
			}
		}
		for (int32 Index = 0; Index < Samples.Num(); ++Index)
		{
			Samples[Index] += Level * Wet[Index];
		}
	}

	void FSynth::Saturate(float Drive)
	{
		const float Scale = 1.f / FMath::Tanh(Drive);
		for (float& Sample : Samples)
		{
			Sample = FMath::Tanh(Sample * Drive) * Scale;
		}
	}

	void FSynth::Normalize(float Peak)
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

	void FSynth::PairWith(const FSynth& Right)
	{
		check(Channels == 1 && Right.Channels == 1 && Right.Samples.Num() == Samples.Num());
		TArray<float> Both;
		Both.Reserve(Samples.Num() * 2);
		for (int32 Index = 0; Index < Samples.Num(); ++Index)
		{
			Both.Add(Samples[Index]);
			Both.Add(Right.Samples[Index]);
		}
		Samples = MoveTemp(Both);
		Channels = 2;
	}

	TArray<uint8> FSynth::ToWav() const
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
		Write16(static_cast<uint16>(Channels));
		Write32(SampleRate);
		Write32(SampleRate * 2 * Channels);
		Write16(static_cast<uint16>(2 * Channels));
		Write16(16);
		WriteTag("data");
		Write32(DataBytes);
		for (const float Sample : Samples)
		{
			Write16(static_cast<uint16>(static_cast<int16>(FMath::Clamp(Sample, -1.f, 1.f) * 32767.f)));
		}
		return Wav;
	}

	float FSynth::OnePole(float Cutoff)
	{
		return 1.f - FMath::Exp(-UE_TWO_PI * FMath::Clamp(Cutoff, 1.f, SampleRate * 0.45f) / SampleRate);
	}

	float FSynth::EnvelopeAt(float Age, float Attack, float Decay)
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

	int32 FSynth::StartIndex(float Seconds)
	{
		return FMath::Max(FMath::RoundToInt(Seconds * SampleRate), 0);
	}

	float FSynth::LineAt(TConstArrayView<FVector2f> Line, float Time)
	{
		int32 Next = 0;
		while (Next < Line.Num() - 1 && Line[Next].X < Time)
		{
			++Next;
		}
		const FVector2f& From = Line[FMath::Max(Next - 1, 0)];
		const FVector2f& To = Line[Next];
		return FMath::GetMappedRangeValueClamped(FVector2f(From.X, To.X), FVector2f(From.Y, To.Y), Time);
	}

	void Rustle(FSynth& Sound, float At, float Length, float Level)
	{
		Sound.NoiseBurst(At, Length * 0.4f, Length * 0.35f, 300.f, 3000.f, Level);
	}

	static UObject* NewAsset(UClass* Class, const FString& Package)
	{
		UPackage* Fresh = IronveilEditorAssets::MakeFreshPackage(Package, FPackageName::GetAssetPackageExtension());
		return Fresh ? NewObject<UObject>(Fresh, Class, *FPackageName::GetShortName(Package), RF_Public | RF_Standalone) : nullptr;
	}

	FSoundAttenuationSettings MakeFade(float Inner, float Falloff, bool bMuffle)
	{
		FSoundAttenuationSettings Settings;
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
		return Settings;
	}

	USoundAttenuation* MakeAttenuation(const FString& Package, float Inner, float Falloff, bool bMuffle)
	{
		return MakeAttenuation(Package, MakeFade(Inner, Falloff, bMuffle));
	}

	USoundAttenuation* MakeAttenuation(const FString& Package, const FSoundAttenuationSettings& Fade)
	{
		USoundAttenuation* Attenuation = Cast<USoundAttenuation>(NewAsset(USoundAttenuation::StaticClass(), Package));
		if (!Attenuation)
		{
			return nullptr;
		}
		Attenuation->Attenuation = Fade;
		return IronveilEditorAssets::SaveAsset(Attenuation) ? Attenuation : nullptr;
	}

	USoundConcurrency* MakeConcurrency(const FString& Package, int32 MaxVoices, float StopSeconds)
	{
		USoundConcurrency* Concurrency = Cast<USoundConcurrency>(NewAsset(USoundConcurrency::StaticClass(), Package));
		if (!Concurrency)
		{
			return nullptr;
		}
		Concurrency->Concurrency.MaxCount = MaxVoices;
		Concurrency->Concurrency.ResolutionRule = EMaxConcurrentResolutionRule::StopFarthestThenOldest;
		Concurrency->Concurrency.VoiceStealReleaseTime = StopSeconds;
		return IronveilEditorAssets::SaveAsset(Concurrency) ? Concurrency : nullptr;
	}

	bool SaveSound(const FString& Package, FSynth& Sound, USoundAttenuation* Attenuation, USoundConcurrency* Concurrency, bool bLooping)
	{
		const FString Name = FPackageName::GetShortName(Package);
		Sound.Normalize(0.92f);
		const TArray<uint8> Wav = Sound.ToWav();
		FFileHelper::SaveArrayToFile(Wav, *(FPaths::ProjectSavedDir() / TEXT("GeneratedSounds") / (Name + TEXT(".wav"))));

		UPackage* Fresh = IronveilEditorAssets::MakeFreshPackage(Package, FPackageName::GetAssetPackageExtension());
		if (!Fresh)
		{
			return false;
		}
		USoundFactory* Factory = NewObject<USoundFactory>();
		Factory->SuppressImportDialogs();
		const uint8* Cursor = Wav.GetData();
		USoundWave* Wave = Cast<USoundWave>(Factory->FactoryCreateBinary(USoundWave::StaticClass(), Fresh, *Name,
			RF_Public | RF_Standalone, nullptr, TEXT("wav"), Cursor, Wav.GetData() + Wav.Num(), GWarn));
		if (!Wave)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s: the .wav importer made no sound wave."), *Name);
			return false;
		}
		Wave->bLooping = bLooping;
		Wave->AttenuationSettings = Attenuation;
		if (Concurrency)
		{
			Wave->ConcurrencySet.Add(Concurrency);
		}
		return IronveilEditorAssets::SaveAsset(Wave);
	}
}
