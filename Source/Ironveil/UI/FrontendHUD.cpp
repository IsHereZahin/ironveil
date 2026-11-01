#include "UI/FrontendHUD.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Core/IronveilTestCommands.h"
#include "Core/IronveilTravel.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UI/MainMenuWidget.h"

AFrontendHUD::AFrontendHUD()
{
	PrimaryActorTick.bCanEverTick = true;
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

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.ObjectFlags |= RF_Transient;
	BackdropCamera = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FTransform::Identity, SpawnParameters);
	if (BackdropCamera)
	{
		UCameraComponent* Camera = BackdropCamera->GetCameraComponent();
		Camera->SetFieldOfView(70.f);
		// Fill any screen shape (phones are much wider than 16:9) instead of letterboxing.
		Camera->SetConstraintAspectRatio(false);
		UpdateBackdropCamera(0.f);
		PlayerController->bAutoManageActiveCameraTarget = false;
		PlayerController->SetViewTarget(BackdropCamera);
	}

	MainMenuWidget = CreateWidget<UMainMenuWidget>(PlayerController, MainMenuWidgetClass);
	if (!MainMenuWidget)
	{
		return;
	}

	MainMenuWidget->AddToViewport();
	MainMenuWidget->OnStartMatchRequested.AddUObject(this, &ThisClass::HandleStartMatch);
	MainMenuWidget->OnQuitRequested.AddUObject(this, &ThisClass::HandleQuit);

	// Touch devices otherwise get the engine's default virtual joysticks over the menu.
	PlayerController->ActivateTouchInterface(nullptr);

	FInputModeUIOnly InputMode;
	InputMode.SetWidgetToFocus(MainMenuWidget->TakeWidget());
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PlayerController->SetInputMode(InputMode);
	PlayerController->SetShowMouseCursor(true);

	IronveilTestCommands::Schedule(PlayerController, IronveilTestCommands::EScript::HUD);
}

void AFrontendHUD::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateBackdropCamera(DeltaSeconds);
}

void AFrontendHUD::UpdateBackdropCamera(float DeltaSeconds)
{
	if (!BackdropCamera)
	{
		return;
	}

	BackdropAngleDegrees = FMath::Fmod(BackdropAngleDegrees + BackdropDegreesPerSecond * DeltaSeconds, 360.f);
	const float Radians = FMath::DegreesToRadians(BackdropAngleDegrees);
	const FVector Location(
		BackdropFocus.X + FMath::Cos(Radians) * BackdropRadii.X,
		BackdropFocus.Y + FMath::Sin(Radians) * BackdropRadii.Y,
		BackdropHeight);
	BackdropCamera->SetActorLocationAndRotation(Location, (BackdropFocus - Location).Rotation());
}

void AFrontendHUD::HandleStartMatch()
{
	IronveilTravel::OpenMatch(this);
}

void AFrontendHUD::HandleQuit()
{
	UKismetSystemLibrary::QuitGame(this, GetOwningPlayerController(), EQuitPreference::Quit, /*bIgnorePlatformRestrictions*/ false);
}
