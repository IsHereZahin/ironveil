#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "FrontendHUD.generated.h"

class ACameraActor;
class UMainMenuWidget;

/**
 * Local UI root for the main menu: shows the menu, turns its requests into travel or quit, and slowly circles a
 * camera through the map behind it.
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

	UPROPERTY(EditDefaultsOnly, Category = "UI")
	TSubclassOf<UMainMenuWidget> MainMenuWidgetClass;

	/** The backdrop camera circles this point on an ellipse with these radii, at this height. */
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

	/** Starts behind the player spawn, looking north over the range. */
	float BackdropAngleDegrees = 200.f;
};
