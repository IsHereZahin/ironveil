#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "IronveilInputConfig.generated.h"

class UInputAction;
class UInputMappingContext;

/**
 * The input actions the player controller binds, plus the mapping context that maps devices to them.
 * Author as a data asset (DA_InputConfig) for remapping support; until then CreateDefault builds the same set in code.
 */
UCLASS()
class IRONVEIL_API UIronveilInputConfig : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Builds a transient config with keyboard/mouse and gamepad bindings, so the game runs without input assets. */
	static UIronveilInputConfig* CreateDefault(UObject* Outer);

	bool IsComplete() const;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputMappingContext> GameplayContext;

	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> Move;

	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> Look;

	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> Jump;

	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> Sprint;

	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> Aim;

	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> Fire;

	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> Reload;

	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> Menu;

	// Optional: press-to-toggle variants for touch, where holding a button down is impractical.
	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> AimToggle;

	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> SprintToggle;

	/** Optional: the scoreboard shows while this is held. */
	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> Scoreboard;

	/** Optional: press to show or hide the scoreboard (gamepad and the touch button). */
	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> ScoreboardToggle;

	// Optional item actions.
	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> NextWeapon;

	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> EquipPrimary;

	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> EquipSidearm;

	/** Swaps for a weapon pickup in reach (other pickups are taken by walking over them). */
	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> Interact;

	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> Heal;

	/** Crouch, or stand back up. */
	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> Crouch;

	/** Lie down, or get up to a crouch. Fires once per press (the gamepad: once the crouch stick is held). */
	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> Prone;

	/** While scoped, steps through the weapon's magnifications. */
	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> Zoom;

	/** Held: aims a grenade (the arc shows); released: throws it. */
	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> Throw;

	/** Chooses the next kind of grenade carried (frag, smoke, flash, incendiary). */
	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> NextThrowable;

	/** Opens or closes the backpack screen. */
	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> Bag;

	/** Opens or closes the full map (on maps that have one). Fires once per press (the gamepad: once View is held). */
	UPROPERTY(EditDefaultsOnly, Category = "Input|Actions")
	TObjectPtr<UInputAction> Map;
};
