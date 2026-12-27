#include "Characters/OwnLook.h"

namespace
{
	/** From dark to fair: the skin decides how far down the hairs' list a player may go. */
	struct FSkinTone
	{
		FLinearColor Factor;
		int32 Hairs;
	};

	const FSkinTone SkinTones[] = {
		{ FLinearColor(1.f, 1.f, 1.f), 7 },
		{ FLinearColor(0.58f, 0.50f, 0.46f), 3 },
		{ FLinearColor(0.80f, 0.74f, 0.70f), 4 },
		{ FLinearColor(0.37f, 0.30f, 0.27f), 2 },
		{ FLinearColor(1.06f, 1.05f, 1.08f), 7 },
	};

	/** Black, dark brown as painted, brown, light brown, auburn, dark blond, grey. */
	const FLinearColor HairTones[] = {
		FLinearColor(0.42f, 0.48f, 0.56f), FLinearColor(1.f, 1.f, 1.f), FLinearColor(1.7f, 1.55f, 1.3f), FLinearColor(2.7f, 2.5f, 2.f),
		FLinearColor(2.5f, 1.5f, 0.95f), FLinearColor(4.2f, 3.9f, 2.9f), FLinearColor(3.4f, 4.3f, 5.f) };

	/** Grey as painted, khaki, charcoal, dull olive. */
	const FLinearColor TrouserTones[] = {
		FLinearColor(1.f, 1.f, 1.f), FLinearColor(1.45f, 1.22f, 0.92f), FLinearColor(0.62f, 0.64f, 0.68f), FLinearColor(1.12f, 1.1f, 0.86f) };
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
	return Look;
}
