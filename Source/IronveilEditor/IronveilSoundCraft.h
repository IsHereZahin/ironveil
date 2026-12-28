#pragma once

#include "CoreMinimal.h"

class USoundAttenuation;
class USoundConcurrency;
struct FSoundAttenuationSettings;

/**
 * What the sounds made in code are made with (IronveilWeaponSoundsContent, IronveilDropSoundsContent, IronveilBunkerSoundsContent): a buffer to draw a
 * sound into, and the assets it is saved as. Each sound is also written as a .wav to Saved/GeneratedSounds for listening.
 */
namespace IronveilSoundCraft
{
	inline constexpr int32 SampleRate = 44100;

	/** One of a body's own notes: its pitch (Hz), how long it rings (time constant, seconds) and how loud. */
	struct FNote
	{
		float Pitch;
		float Rings;
		float Level;
	};

	/** Something far off that throws a sound back: after so many seconds, so loud, without what is over HighCut Hz. */
	struct FEcho
	{
		float After;
		float Level;
		float HighCut;
	};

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

		/**
		 * A sine whose pitch follows a drawn line (points of X seconds and Y Hz, held beyond its ends), all the way through.
		 * Overtone multiplies the line: a machine's whine is several of them.
		 */
		void Glide(TConstArrayView<FVector2f> Pitch, float Overtone, float Level);

		/** Makes all that is in the buffer so far as loud as a drawn line (points of X seconds and Y loudness, held beyond its ends). */
		void Shape(TConstArrayView<FVector2f> Loudness);

		/** Takes the brightness off all that is in the buffer so far, from HighCut Hz up. A loop's end still runs into its start. */
		void Dull(float HighCut);

		/** Takes away what lies under LowCut Hz: no small speaker plays it, and it costs the rest its loudness. For sounds that begin in silence. */
		void Thin(float LowCut);

		/** Lays another sound over this one, from At seconds on. */
		void Mix(const FSynth& Layer, float At = 0.f, float Level = 1.f);

		/** Sends all that is in the buffer so far through a body with these notes, which makes their pitches ring; Dry of it goes past the body. */
		void Resonate(TConstArrayView<FNote> Notes, float Dry);

		/** Adds what comes back of all that is in the buffer so far. */
		void Echo(TConstArrayView<FEcho> Echoes);

		/** Puts all that is in the buffer so far into a large hard room, which goes on sounding for so many seconds (until 60 dB down), so loud, and dull over HighCut Hz. */
		void Room(float Seconds, float Level, float HighCut);

		/** Soft saturation: louder Drive squashes the peaks, as a gunshot does a microphone. */
		void Saturate(float Drive);

		void Normalize(float Peak);

		/** Makes this the left ear's sound and Right, as long as this one, the right ear's: the last thing before it is saved. */
		void PairWith(const FSynth& Right);

		/** The whole sound as a 16-bit .wav file, mono unless it was paired. */
		TArray<uint8> ToWav() const;

	private:
		static float OnePole(float Cutoff);
		static float EnvelopeAt(float Age, float Attack, float Decay);
		static int32 StartIndex(float Seconds);
		static float LineAt(TConstArrayView<FVector2f> Line, float Time);

		FRandomStream Random;
		TArray<float> Samples;
		/** 2 once paired: Samples then holds the left and the right ear's by turns. */
		int32 Channels = 1;
	};

	/** Cloth and metal sliding past each other: a soft swell of noise. */
	void Rustle(FSynth& Sound, float At, float Length, float Level);

	/**
	 * How a sound fades with distance: full within Inner cm, gone at Inner + Falloff, and (with Muffle) duller the
	 * further away it is, as distant gunfire sounds.
	 */
	FSoundAttenuationSettings MakeFade(float Inner, float Falloff, bool bMuffle);

	/** Such a fade as an asset. Package: its full name. */
	USoundAttenuation* MakeAttenuation(const FString& Package, float Inner, float Falloff, bool bMuffle);
	USoundAttenuation* MakeAttenuation(const FString& Package, const FSoundAttenuationSettings& Fade);

	/** At most MaxVoices of the sounds sharing it play at once; past that the farthest stop first, faded out over StopSeconds. */
	USoundConcurrency* MakeConcurrency(const FString& Package, int32 MaxVoices, float StopSeconds = 0.f);

	/** Imports Sound as a sound wave through the engine's .wav importer, with its attenuation and voice limit. */
	bool SaveSound(const FString& Package, FSynth& Sound, USoundAttenuation* Attenuation, USoundConcurrency* Concurrency, bool bLooping = false);
}
