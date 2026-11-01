#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "FrontendHUD.generated.h"

class UMainMenuWidget;

/** Local UI root for the main menu: shows the menu and turns its requests into travel or quit. */
UCLASS()
class IRONVEIL_API AFrontendHUD : public AHUD
{
	GENERATED_BODY()

public:
	AFrontendHUD();

protected:
	virtual void BeginPlay() override;

private:
	void HandleStartMatch();
	void HandleQuit();

	UPROPERTY(EditDefaultsOnly, Category = "UI")
	TSubclassOf<UMainMenuWidget> MainMenuWidgetClass;

	UPROPERTY(Transient)
	TObjectPtr<UMainMenuWidget> MainMenuWidget;
};
