#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LobbyBackdrop.generated.h"

class UCameraComponent;
class USpotLightComponent;

/**
 * The lobby's light and lens, added at runtime over the lobby's level (L_BrackenfordLobby), shot the way a character
 * portrait is: a low camera (AFrontendHUD), the place behind the hero soft.
 *
 * - Two rim lights behind the hero, cool from one side and warm from the other, to lift their outline off the
 *   background.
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

	/** The lobby camera's lens and grade, focused FocusDistance (cm) away. Call when the distance changes. */
	static void ApplyLens(UCameraComponent& Camera, float FocusDistance);

private:
	static USpotLightComponent* MakeRim(AActor* Owner, const TCHAR* Name, const FLinearColor& Color, float Candelas);

	UPROPERTY(VisibleAnywhere, Category = "Lobby")
	TObjectPtr<USpotLightComponent> CoolRim;

	UPROPERTY(VisibleAnywhere, Category = "Lobby")
	TObjectPtr<USpotLightComponent> WarmRim;
};
