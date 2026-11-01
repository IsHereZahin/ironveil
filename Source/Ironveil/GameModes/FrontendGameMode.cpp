#include "GameModes/FrontendGameMode.h"

#include "GameFramework/PlayerController.h"
#include "UI/FrontendHUD.h"

AFrontendGameMode::AFrontendGameMode()
{
	DefaultPawnClass = nullptr;
	PlayerControllerClass = APlayerController::StaticClass();
	HUDClass = AFrontendHUD::StaticClass();
}

bool AFrontendGameMode::PlayerCanRestart_Implementation(APlayerController* Player)
{
	return false;
}
