#pragma once

#include "Materials/MaterialInstanceDynamic.h"

/**
 * The mannequins' painted panels worn as cloth: a dull team colour with no gloss or metal in it, in a match and in the
 * lobby alike (2026-12-23: the samples' lacquered blue read as a toy in the middle of every picture). Light enough to
 * be seen in shade, and the two teams still told apart at a glance.
 */
namespace UniformPaint
{
	inline const FName Tint = TEXT("Paint Tint");
	inline const FLinearColor Friendly(0.055f, 0.115f, 0.185f);
	inline const FLinearColor Hostile(0.27f, 0.075f, 0.04f);
	inline const FLinearColor Neutral(0.16f, 0.16f, 0.15f);

	inline void Apply(UMaterialInstanceDynamic& Material, const FLinearColor& Colour)
	{
		Material.SetVectorParameterValue(Tint, Colour);
		Material.SetScalarParameterValue(TEXT("MetalPaintMetallic"), 0.f);
		Material.SetScalarParameterValue(TEXT("MetalPaintRoughness"), 0.88f);
		// The sample's glowing emblem on the chest goes the way of the cloth round it.
		Material.SetVectorParameterValue(TEXT("LogoTint"), Colour);
		Material.SetScalarParameterValue(TEXT("EmissivePower"), 0.f);
	}
}
