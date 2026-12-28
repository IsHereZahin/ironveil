#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LobbyBackdrop.generated.h"

class UCameraComponent;
class UPrimitiveComponent;
class USpotLightComponent;

/**
 * The lobby's light and lens, added at runtime over the lobby's level (L_BrackenfordLobby), shot the way a character
 * portrait is: the head before the dark of the wooded hills (the camera's height, AFrontendHUD), the place behind soft.
 *
 * - Two weak warm lights for the half of the hero the sun does not reach: one beside them, one next to the camera that
 *   opens the eyes. The hills lift their outline off the background, not a light from behind. Both light the hero alone
 *   (LightUp): the road under them keeps the hero's shadow.
 * - The lens (ApplyLens): the hero sharp and the rest soft (cinematic depth of field on PC, high-quality gaussian on
 *   phones), cooler shadows and warmer highlights, a vignette.
 */
UCLASS(NotPlaceable, Transient)
class IRONVEIL_API ALobbyBackdrop : public AActor
{
	GENERATED_BODY()

public:
	ALobbyBackdrop();

	/** Lights the hero standing at HeroSpot, seen along CameraDirection (from the hero toward the camera, level). */
	void SetUp(const FVector& HeroSpot, const FVector& CameraDirection);

	/** Puts a part of the hero, or what they carry, into these lights beside the world's own. */
	static void LightUp(UPrimitiveComponent& Part);

	/** The lobby camera's lens and grade, focused FocusDistance (cm) away. Call when the distance changes. */
	static void ApplyLens(UCameraComponent& Camera, float FocusDistance);

private:
	static USpotLightComponent* MakeLight(AActor* Owner, const TCHAR* Name, const FLinearColor& Color, float Candelas);

	UPROPERTY(VisibleAnywhere, Category = "Lobby")
	TObjectPtr<USpotLightComponent> SideLight;

	UPROPERTY(VisibleAnywhere, Category = "Lobby")
	TObjectPtr<USpotLightComponent> Fill;
};
