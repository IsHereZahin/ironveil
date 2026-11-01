#pragma once

#include "CoreMinimal.h"

/**
 * Easing and timing for code-driven UI motion. Widgets advance an FUITween from their tick and apply the eased value
 * to render opacity or transform, so no editor-authored animation assets are needed.
 */
namespace IronveilUIMotion
{
	inline float EaseOutCubic(float T)
	{
		const float Inverse = 1.f - FMath::Clamp(T, 0.f, 1.f);
		return 1.f - Inverse * Inverse * Inverse;
	}

	/** Overshoots slightly before settling: a "pop". */
	inline float EaseOutBack(float T)
	{
		constexpr float Overshoot = 1.70158f;
		const float X = FMath::Clamp(T, 0.f, 1.f) - 1.f;
		return 1.f + (Overshoot + 1.f) * X * X * X + Overshoot * X * X;
	}

	inline float EaseInOutSine(float T)
	{
		return 0.5f - 0.5f * FMath::Cos(PI * FMath::Clamp(T, 0.f, 1.f));
	}

	/** 0 to 1 to 0 once per Period seconds, for pulses. */
	inline float Pulse(double TimeSeconds, float Period)
	{
		const float Phase = static_cast<float>(FMath::Fmod(TimeSeconds, static_cast<double>(Period)) / Period);
		return 0.5f - 0.5f * FMath::Cos(2.f * PI * Phase);
	}
}

/** A one-shot animation clock: optional delay, then 0 to 1 over Duration. */
struct FUITween
{
	float Delay = 0.f;
	float Duration = 0.25f;
	float Elapsed = 0.f;

	FUITween() = default;
	FUITween(float InDuration, float InDelay = 0.f) : Delay(InDelay), Duration(InDuration) {}

	void Restart() { Elapsed = 0.f; }
	void Finish() { Elapsed = Delay + Duration; }
	void Advance(float DeltaSeconds) { Elapsed = FMath::Min(Elapsed + DeltaSeconds, Delay + Duration); }

	bool IsFinished() const { return Elapsed >= Delay + Duration; }

	/** Linear progress, 0 during the delay. */
	float Alpha() const { return Duration > 0.f ? FMath::Clamp((Elapsed - Delay) / Duration, 0.f, 1.f) : 1.f; }
};
