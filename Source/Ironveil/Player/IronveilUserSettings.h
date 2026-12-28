#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "IronveilUserSettings.generated.h"

/**
 * What walking over loot takes by itself. Whatever it leaves is still listed nearby to take by hand, and weapons
 * that would replace one carried always wait for the player.
 */
USTRUCT()
struct IRONVEIL_API FIronveilLootPreferences
{
	GENERATED_BODY()

	/** Off: nothing is taken by walking over it; everything is taken from the nearby list. */
	UPROPERTY()
	bool bAutoPickup = true;

	/** Rounds only for a weapon carried (on), or every calibre (off). */
	UPROPERTY()
	bool bOnlyUsableAmmo = true;

	/** Attachments that fit a weapon carried. */
	UPROPERTY()
	bool bAutoAttachments = true;

	UPROPERTY()
	bool bAutoHealing = true;

	UPROPERTY()
	bool bAutoThrowables = true;

	/** Packed for the trip to the server. */
	uint8 ToBits() const;
	static FIronveilLootPreferences FromBits(uint8 Bits);
};

/** The player's control preferences. Multipliers on the project's tuned defaults, so 1 is "as shipped". */
USTRUCT()
struct IRONVEIL_API FIronveilControlSettings
{
	GENERATED_BODY()

	static constexpr float MinSensitivity = 0.3f;
	static constexpr float MaxSensitivity = 2.5f;

	/** Turning speed for drag, mouse and stick. */
	UPROPERTY()
	float LookSensitivity = 1.f;

	/** Extra factor while scoped, on top of the slow-down that matches the magnification. */
	UPROPERTY()
	float ScopeSensitivity = 1.f;

	/** Touch: the second fire button on the left, for shooting with the left thumb while the right one aims. */
	UPROPERTY()
	bool bLeftFireButton = true;

	/** Touch: a quick swipe turns the view further than a slow drag of the same length. */
	UPROPERTY()
	bool bSwiftTurn = true;

	/** Touch: the view turns to the enemy near the crosshair while firing (FIronveilAimFollow). */
	UPROPERTY()
	bool bAimFollow = true;

	UPROPERTY()
	FIronveilLootPreferences Loot;

	/** Keeps values from an edited or older save inside the ranges the settings screen offers. */
	void Clamp();
};

/** Local, per-device storage for FIronveilControlSettings (a save-game slot, so it works the same on PC and phones). */
UCLASS()
class IRONVEIL_API UIronveilUserSettings : public USaveGame
{
	GENERATED_BODY()

public:
	/** The saved settings, or the defaults when nothing has been saved yet. */
	static FIronveilControlSettings Load();
	static bool Save(const FIronveilControlSettings& Settings);

private:
	UPROPERTY()
	FIronveilControlSettings Controls;
};
