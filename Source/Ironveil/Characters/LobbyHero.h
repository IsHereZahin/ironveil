#pragma once

#include "CoreMinimal.h"
#include "Characters/LobbyHeroAnimInstance.h"
#include "GameFramework/Actor.h"
#include "LobbyHero.generated.h"

class APlayerController;
class UContactShadeComponent;
class USkeletalMeshComponent;
class UStaticMeshComponent;

/**
 * The hero standing on the lobby stage: the match's own body in the player's colour, idling with the rifle slung across
 * the back, turning on the spot when the player drags (left and right only, at most half a turn either way) and
 * performing an emote on request. AFrontendHUD spawns it; the lobby widget drives it.
 */
UCLASS(NotPlaceable, Transient)
class IRONVEIL_API ALobbyHero : public AActor
{
	GENERATED_BODY()

public:
	ALobbyHero();

	virtual void Tick(float DeltaSeconds) override;

	/** Dresses the hero. False when the body or its idle is missing (the stage then stays empty). */
	bool SetUp();

	/**
	 * A drag in progress: turns by Degrees of yaw. Positive turns the hero counter-clockwise seen from above, which
	 * carries the front, as the camera sees it, toward the screen's left.
	 */
	void AddTurn(float Degrees);
	/** The drag ended; the hero keeps turning at DegreesPerSecond, slowing to a stop. */
	void ReleaseTurn(float DegreesPerSecond);
	/** Turns smoothly back to face the camera. */
	void FaceFront();
	float GetTurn() const { return Turn; }

	bool PlayEmote(ELobbyEmote Emote);
	bool IsEmoting() const;
	bool CanEmote(ELobbyEmote Emote) const;

	/** True when ScreenPosition (viewport pixels) falls on the hero as the player sees them. */
	bool IsUnderScreenPoint(const APlayerController& Viewer, const FVector2D& ScreenPosition) const;

	/** The middle of the chest, where the emote picker opens from when the tap landed elsewhere. */
	FVector GetChestLocation() const;

private:
	void ApplyTurn();

	UPROPERTY(VisibleAnywhere, Category = "Lobby")
	TObjectPtr<USkeletalMeshComponent> Body;

	UPROPERTY(VisibleAnywhere, Category = "Lobby")
	TObjectPtr<UStaticMeshComponent> Rifle;

	UPROPERTY(Transient)
	TObjectPtr<UContactShadeComponent> ContactShade;

	/** Degrees off facing the camera: shown, aimed at, and still being flung. */
	float Turn = 0.f;
	float TargetTurn = 0.f;
	float FlingSpeed = 0.f;
	/** Set by FaceFront: ease round slowly instead of following a finger. */
	bool bReturning = false;
	int32 SparClipCount = 0;
};
