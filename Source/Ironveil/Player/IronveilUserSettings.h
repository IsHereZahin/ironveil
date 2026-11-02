#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "IronveilUserSettings.generated.h"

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
