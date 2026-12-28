#include "Characters/OwnLook.h"

namespace
{
	/** The skin decides how far down the lists of hairs and eyes, both from dark to fair, a player may go. */
	struct FSkinTone
	{
		FLinearColor Factor;
		int32 Hairs;
		int32 Eyes;
	};

	const FSkinTone SkinTones[] = {
		{ FLinearColor(1.f, 1.f, 1.f), 7, 5 },
		{ FLinearColor(0.58f, 0.50f, 0.46f), 3, 2 },
		{ FLinearColor(0.80f, 0.74f, 0.70f), 4, 3 },
		{ FLinearColor(0.37f, 0.30f, 0.27f), 2, 2 },
		{ FLinearColor(1.06f, 1.05f, 1.08f), 7, 5 },
	};

	/**
	 * These lists multiply what is painted (hair, eye and ink in Tools/CharacterStations.json): paint that changes there
	 * changes them all. Black, dark brown as painted, brown, light brown, auburn, dark blond, grey.
	 */
	const FLinearColor HairTones[] = {
		FLinearColor(0.58f, 0.57f, 0.52f), FLinearColor(1.f, 1.f, 1.f), FLinearColor(1.67f, 1.46f, 1.16f), FLinearColor(2.6f, 2.2f, 1.6f),
		FLinearColor(2.35f, 1.15f, 0.72f), FLinearColor(4.f, 3.65f, 2.35f), FLinearColor(2.9f, 4.15f, 5.f) };

	/** Dark brown, brown, grey green as painted, grey, blue. */
	const FLinearColor EyeTones[] = {
		FLinearColor(0.46f, 0.24f, 0.21f), FLinearColor(0.86f, 0.42f, 0.33f), FLinearColor(1.f, 1.f, 1.f), FLinearColor(1.35f, 1.5f, 2.6f),
		FLinearColor(0.75f, 1.25f, 3.3f) };

	/** Grey as painted, khaki, charcoal, dull olive. */
	const FLinearColor TrouserTones[] = {
		FLinearColor(1.f, 1.f, 1.f), FLinearColor(1.5f, 1.26f, 1.01f), FLinearColor(0.66f, 0.66f, 0.70f), FLinearColor(1.11f, 1.17f, 0.9f) };

	/** As designed; broad and heavy; narrow; hollow-cheeked with a strong nose; round with a low brow (FOwnLook::Face). */
	const FLinearColor Faces[] = {
		FLinearColor(0.f, 0.f, 0.f, 0.f), FLinearColor(0.62f, 0.12f, 0.28f, -0.2f), FLinearColor(-0.7f, -0.14f, -0.08f, -0.12f),
		FLinearColor(0.15f, 0.38f, 0.08f, -0.48f), FLinearColor(-0.15f, 0.2f, 0.32f, 0.48f) };
}

FOwnLook FOwnLook::Of(int32 PlayerNumber)
{
	constexpr int32 Skins = UE_ARRAY_COUNT(SkinTones);
	constexpr int32 Cloths = UE_ARRAY_COUNT(TrouserTones);
	constexpr int32 Looks = Skins * Cloths * UE_ARRAY_COUNT(HairTones);
	// A stride with no factor in common with the number of looks: neighbours differ, and none comes twice before all have.
	const int32 Pick = static_cast<int32>((static_cast<uint32>(PlayerNumber) * 37u) % static_cast<uint32>(Looks));
	const FSkinTone& Tone = SkinTones[Pick % Skins];
	FOwnLook Look;
	Look.Skin = Tone.Factor;
	Look.Trousers = TrouserTones[(Pick / Skins) % Cloths];
	Look.Hair = HairTones[(Pick / (Skins * Cloths)) % Tone.Hairs];
	const uint32 Number = static_cast<uint32>(PlayerNumber);
	Look.Face = Faces[(Number * 3u) % UE_ARRAY_COUNT(Faces)];
	// Each goes on by one more after a round of its own, so that no face always has the same eyes, nor a cut the same face.
	Look.Eyes = EyeTones[(Number + Number / 5u) % static_cast<uint32>(Tone.Eyes)];
	Look.Haircut = static_cast<float>((Number + Number / 3u) % 3u) - 1.f;
	return Look;
}
