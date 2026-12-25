#pragma once

#include "CoreMinimal.h"

class USoundAttenuation;
class USoundConcurrency;

/**
 * What the sounds made in code are made with (IronveilWeaponSoundsContent, IronveilDropSoundsContent): a mono buffer to
 * draw a sound into, and the assets it is saved as. Each sound is also written as a .wav to Saved/GeneratedSounds for
 * listening.
 */
namespace IronveilSoundCraft
{
	inline constexpr int32 SampleRate = 44100;

	/** A mono buffer and the means to draw a sound into it: filtered noise bursts, gliding tones, saturation. */
	class FSynth
	{
	public:
		FSynth(float Seconds, int32 Seed);

		/**
		 * Noise between LowCut and HighCut Hz: rising over Attack seconds from Start, then dying away with time constant
		 * Decay. The two one-pole filters make a soft band-pass.
		 */
		void NoiseBurst(float Start, float Attack, float Decay, float LowCut, float HighCut, float Level);

		/** A sine gliding from FreqStart to FreqEnd (time constant Glide), dying away with time constant Decay. */
		void Tone(float Start, float FreqStart, float FreqEnd, float Glide, float Decay, float Level);

		/**
		 * Noise between LowCut and HighCut Hz all the way through, its end running into its start without a seam: for
		 * loops. Its loudness breathes by Swell (0 to 1) of itself, Swells whole times a loop.
		 */
		void NoiseBed(float LowCut, float HighCut, float Level, float Swell = 0.f, int32 Swells = 1);

		/** A steady tone all the way through, moved to the nearest pitch that ends where it began: for loops. */
		void Hum(float Frequency, float Level);

		/** Soft saturation: louder Drive squashes the peaks, as a gunshot does a microphone. */
		void Saturate(float Drive);

		void Normalize(float Peak);

		/** The whole sound as a 16-bit mono .wav file. */
		TArray<uint8> ToWav() const;

	private:
		static float OnePole(float Cutoff);
		static float EnvelopeAt(float Age, float Attack, float Decay);
		static int32 StartIndex(float Seconds);

		FRandomStream Random;
		TArray<float> Samples;
	};

	/** Cloth and metal sliding past each other: a soft swell of noise. */
	void Rustle(FSynth& Sound, float At, float Length, float Level);

	/**
	 * How a sound fades with distance: full within Inner cm, gone at Inner + Falloff, and (with Muffle) duller the
	 * further away it is, as distant gunfire sounds. Package: the asset's full name.
	 */
	USoundAttenuation* MakeAttenuation(const FString& Package, float Inner, float Falloff, bool bMuffle);

	/** At most MaxVoices of the sounds sharing it play at once; past that the farthest stop first. */
	USoundConcurrency* MakeConcurrency(const FString& Package, int32 MaxVoices);

	/** Imports Sound as a sound wave through the engine's .wav importer, with its attenuation and voice limit. */
	bool SaveSound(const FString& Package, FSynth& Sound, USoundAttenuation* Attenuation, USoundConcurrency* Concurrency, bool bLooping = false);
}
