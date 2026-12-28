#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "InterfaceSettings.generated.h"

/** The touch controls a player can move. Saved by number, so a new one goes at the end. */
enum class EIronveilTouchSpot : uint8
{
	Stick,
	Fire,
	LeftFire,
	Sprint,
	Scope,
	Jump, // also the vault, getting up, and on the way down from the plane the drop
	Crouch,
	Prone,
	Zoom,
	Reload,
	Heal,
	Grenade,
	PickUp,
	Backpack,
	Count
};

/** How the game looks and sounds on this device, and how its touch controls are laid out. */
USTRUCT()
struct IRONVEIL_API FIronveilInterfaceChoices
{
	GENERATED_BODY()

	static constexpr float MinControlSize = 0.8f;
	static constexpr float MaxControlSize = 1.2f;
	/** Never invisible: a control that cannot be seen cannot be found again. */
	static constexpr float MinControlOpacity = 0.85f;
	/** Not picked yet: the device keeps what it was given for its speed. */
	static constexpr int32 DeviceDefault = -1;

	UPROPERTY()
	float ControlSize = 1.f;

	UPROPERTY()
	float ControlOpacity = 1.f;

	/** Where the moved controls stand, as fractions of the safe area, by EIronveilTouchSpot. The others keep their place. */
	UPROPERTY()
	TMap<uint8, FVector2D> ControlSpots;

	/**
	 * Shadows, light and effects: 0 low to 3 ultra. Draw distance and grass stay the same for everyone, as they decide who
	 * sees whom, and so does the picture's grading.
	 */
	UPROPERTY()
	int32 Detail = DeviceDefault;

	/** The scene's own resolution as a percentage of the screen's; the interface is always drawn at full size. */
	UPROPERTY()
	int32 Resolution = DeviceDefault;

	/** Frames per second at most; 0 for no limit. */
	UPROPERTY()
	int32 FrameRate = DeviceDefault;

	UPROPERTY()
	float Volume = 1.f;

	/** The phone gives a short tick under the thumb with every press of a touch button. */
	UPROPERTY()
	bool bVibration = true;

	/** The frame rate and what the frames spend their time on, along the lower edge of a match (UPerformanceReadoutWidget). */
	UPROPERTY()
	bool bPerformanceReadout = false;

	/** Keeps values from an edited or older save inside the ranges the settings screen offers. */
	void Clamp();
};

/** Local, per-device storage for FIronveilInterfaceChoices, and what puts them to work. */
UCLASS()
class IRONVEIL_API UIronveilInterfaceSettings : public USaveGame
{
	GENERATED_BODY()

public:
	/** The settings in use: the saved ones the first time, the defaults when nothing has been saved yet. */
	static const FIronveilInterfaceChoices& Get();
	/** Puts new settings to work at once, without writing them to the device. */
	static void Set(const FIronveilInterfaceChoices& NewSettings, const UWorld* World);
	/** Writes them to the device when they changed since the last time; false when that failed. */
	static bool Save();
	/** Applies the settings in use to the renderer and the sound of World; for a screen that has just opened. */
	static void Apply(const UWorld* World);
	/** Counts the changes, so a layout can tell when to follow. */
	static int32 GetRevision();

	/** What runs now, picked or given by the device. */
	static int32 GetDetailInUse();
	static int32 GetResolutionInUse();
	static int32 GetFrameRateInUse();

private:
	UPROPERTY()
	FIronveilInterfaceChoices Interface;
};
