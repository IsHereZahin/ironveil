#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "UI/IronveilLoadingScreen.h"
#include "UI/MainMenuWidget.h"
#include "FrontendHUD.generated.h"

class ACameraActor;
class ALobbyHero;
struct FIronveilPlayableMap;

/**
 * Local UI root for the main menu (the lobby): shows the lobby screen and turns its requests into a match.
 *
 * In the lobby scene (L_Lobby: target points tagged LobbyHero and LobbyCamera) it stands the hero (ALobbyHero) on the
 * stage and frames them in the middle of the screen at any screen shape, with a slow drift. On any other map it slowly
 * circles a camera through the scene instead.
 *
 * Start runs a short countdown on the Start button while the chosen map loads in the background
 * (UIronveilMapPreloader), so the screen never freezes; when both are done the lobby slides away, the view fades, and
 * the map opens behind the deploy screen (IronveilLoadingScreen).
 */
UCLASS()
class IRONVEIL_API AFrontendHUD : public AHUD
{
	GENERATED_BODY()

public:
	AFrontendHUD();

	virtual void Tick(float DeltaSeconds) override;

	/** Development checks drive the lobby through this (the ironveil.Lobby console command). */
	void RunTestAction(const TArray<FString>& Args);

	/** The player's name in the lobby, and in the match (the player controller sends it to the server). */
	static FText MakeCallsign();

protected:
	virtual void BeginPlay() override;

private:
	void HandleStartMatch();
	void HandleCancelMatch();
	void HandleQuit();
	void UpdateSearch(float DeltaSeconds);
	void BeginLeaving();
	void OpenMatch();
	/** What the deploy screen shows for the chosen map and mode. */
	IronveilLoadingScreen::FContent MakeDeployScreen() const;
	void UpdateBackdropCamera(float DeltaSeconds);
	/** Finds the lobby's spots and stands the hero on the stage; false on a map without them. */
	bool SetUpLobbyScene();
	const FIronveilPlayableMap* GetChosenMap() const;

	UPROPERTY(EditDefaultsOnly, Category = "UI")
	TSubclassOf<UMainMenuWidget> MainMenuWidgetClass;

	/** How long Start counts down before the match, while its map loads. */
	UPROPERTY(EditDefaultsOnly, Category = "Lobby", meta = (Units = "s", ClampMin = "1.0"))
	float CountdownSeconds = 5.f;

	/** The lobby camera's vertical field of view: kept on every screen shape, so the hero is framed the same. */
	UPROPERTY(EditDefaultsOnly, Category = "Lobby", meta = (Units = "deg"))
	float LobbyVerticalFieldOfView = 26.f;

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
	TObjectPtr<ALobbyHero> LobbyHero;

	/** Starts behind the player spawn, looking north over the range. */
	float BackdropAngleDegrees = 200.f;

	/** In the lobby scene: where the hero stands, the way the camera looks at them from, and how long it has drifted. */
	bool bLobbyScene = false;
	FVector HeroSpot = FVector::ZeroVector;
	FVector CameraDirection = FVector::ForwardVector;
	float LobbyTime = 0.f;

	/** The match search, as the Start button shows it. */
	FLobbyMatchView Search;
	float SearchSeconds = 0.f;
	float LeavingSeconds = 0.f;
	bool bMatchOpened = false;
};
