#include "UI/FrontendHUD.h"

#include "Core/IronveilTravel.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UI/MainMenuWidget.h"

AFrontendHUD::AFrontendHUD()
{
	MainMenuWidgetClass = UMainMenuWidget::StaticClass();
}

void AFrontendHUD::BeginPlay()
{
	Super::BeginPlay();

	APlayerController* PlayerController = GetOwningPlayerController();
	if (!PlayerController || !PlayerController->IsLocalController())
	{
		return;
	}

	MainMenuWidget = CreateWidget<UMainMenuWidget>(PlayerController, MainMenuWidgetClass);
	if (!MainMenuWidget)
	{
		return;
	}

	MainMenuWidget->AddToViewport();
	MainMenuWidget->OnStartMatchRequested.AddUObject(this, &ThisClass::HandleStartMatch);
	MainMenuWidget->OnQuitRequested.AddUObject(this, &ThisClass::HandleQuit);

	FInputModeUIOnly InputMode;
	InputMode.SetWidgetToFocus(MainMenuWidget->TakeWidget());
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PlayerController->SetInputMode(InputMode);
	PlayerController->SetShowMouseCursor(true);
}

void AFrontendHUD::HandleStartMatch()
{
	IronveilTravel::OpenMatch(this);
}

void AFrontendHUD::HandleQuit()
{
	UKismetSystemLibrary::QuitGame(this, GetOwningPlayerController(), EQuitPreference::Quit, /*bIgnorePlatformRestrictions*/ false);
}
