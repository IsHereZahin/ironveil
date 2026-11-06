#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "FrontendHUD.generated.h"

class ACameraActor;
class ASkeletalMeshActor;
class UMainMenuWidget;

/**
 * Local UI root for the main menu (the lobby): shows the lobby screen and turns its requests into travel or quit.
 *
 * In the lobby scene (L_Lobby: target points tagged LobbyHero and LobbyCamera) it stands the hero on the stage, rifle
 * in hand, idling, and holds the camera on them with a slow drift. On any other map it slowly circles a camera
 * through the scene instead.
 */
UCLASS()
class IRONVEIL_API AFrontendHUD : public AHUD
{
	GENERATED_BODY()

public:
	AFrontendHUD();

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

private:
	void HandleStartMatch();
	void HandleQuit();
	void UpdateBackdropCamera(float DeltaSeconds);
	/** Finds the lobby's spots and stands the hero on the stage; false on a map without them. */
	bool SetUpLobbyScene();

	UPROPERTY(EditDefaultsOnly, Category = "UI")
	TSubclassOf<UMainMenuWidget> MainMenuWidgetClass;

	/** Without a lobby scene, the backdrop camera circles this point on an ellipse with these radii, at this height. */
	UPROPERTY(EditDefaultsOnly, Category = "Backdrop")
	FVector BackdropFocus = FVector(400.f, 0.f, 150.f);

	UPROPERTY(EditDefaultsOnly, Category = "Backdrop")
	FVector2D BackdropRadii = FVector2D(2900.f, 2300.f);

	UPROPERTY(EditDefaultsOnly, Category = "Backdrop")
	float BackdropHeight = 720.f;

	UPROPERTY(EditDefaultsOnly, Category = "Backdrop", meta = (Units = "deg"))
	float BackdropDegreesPerSecond = 2.5f;

	UPROPERTY(Transient)
	TObjectPtr<UMainMenuWidget> MainMenuWidget;

	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> BackdropCamera;

	UPROPERTY(Transient)
	TObjectPtr<ASkeletalMeshActor> LobbyHero;

	/** Starts behind the player spawn, looking north over the range. */
	float BackdropAngleDegrees = 200.f;

	/** In the lobby scene: where the camera rests, and how long it has drifted. */
	bool bLobbyScene = false;
	FTransform LobbyCameraRest;
	float LobbyTime = 0.f;
};
