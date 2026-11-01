#include "Player/IronveilPlayerController.h"

#include "Characters/IronveilCharacter.h"
#include "Core/IronveilLog.h"
#include "Core/IronveilTravel.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameModes/IronveilGameMode.h"
#include "Input/IronveilInputConfig.h"
#include "InputActionValue.h"
#include "Inventory/InventoryComponent.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UI/IronveilHUD.h"

AIronveilPlayerController::AIronveilPlayerController()
{
	Inventory = CreateDefaultSubobject<UInventoryComponent>(TEXT("Inventory"));
}

UIronveilInputConfig* AIronveilPlayerController::ResolveInputConfig()
{
	if (!ActiveInputConfig)
	{
		if (InputConfig && !InputConfig->IsComplete())
		{
			UE_LOG(LogIronveil, Warning, TEXT("%s: InputConfig '%s' is missing actions; using the built-in default bindings."), *GetName(), *InputConfig->GetName());
		}
		ActiveInputConfig = (InputConfig && InputConfig->IsComplete()) ? InputConfig.Get() : UIronveilInputConfig::CreateDefault(this);
	}
	return ActiveInputConfig;
}

void AIronveilPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	UIronveilInputConfig* Config = ResolveInputConfig();
	UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(InputComponent);
	if (!Config || !EnhancedInput)
	{
		UE_LOG(LogIronveil, Error, TEXT("Enhanced Input is not the default input component; gameplay input is unavailable. Check Config/DefaultInput.ini."));
		return;
	}

	if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		InputSubsystem->AddMappingContext(Config->GameplayContext, /*Priority*/ 0);
	}

	EnhancedInput->BindAction(Config->Move, ETriggerEvent::Triggered, this, &ThisClass::HandleMove);
	EnhancedInput->BindAction(Config->Look, ETriggerEvent::Triggered, this, &ThisClass::HandleLook);
	EnhancedInput->BindAction(Config->Jump, ETriggerEvent::Started, this, &ThisClass::HandleJumpStarted);
	EnhancedInput->BindAction(Config->Jump, ETriggerEvent::Completed, this, &ThisClass::HandleJumpCompleted);
	EnhancedInput->BindAction(Config->Sprint, ETriggerEvent::Started, this, &ThisClass::HandleSprintStarted);
	EnhancedInput->BindAction(Config->Sprint, ETriggerEvent::Completed, this, &ThisClass::HandleSprintCompleted);
	EnhancedInput->BindAction(Config->Aim, ETriggerEvent::Started, this, &ThisClass::HandleAimStarted);
	EnhancedInput->BindAction(Config->Aim, ETriggerEvent::Completed, this, &ThisClass::HandleAimCompleted);
	EnhancedInput->BindAction(Config->Fire, ETriggerEvent::Started, this, &ThisClass::HandleFireStarted);
	EnhancedInput->BindAction(Config->Fire, ETriggerEvent::Completed, this, &ThisClass::HandleFireCompleted);
	EnhancedInput->BindAction(Config->Reload, ETriggerEvent::Started, this, &ThisClass::HandleReload);
	EnhancedInput->BindAction(Config->Menu, ETriggerEvent::Started, this, &ThisClass::HandleMenu);
}

AIronveilHUD* AIronveilPlayerController::GetIronveilHUD() const
{
	return GetHUD<AIronveilHUD>();
}

bool AIronveilPlayerController::IsGameplayInputAllowed() const
{
	const AIronveilHUD* IronveilHUD = GetIronveilHUD();
	return !IronveilHUD || !IronveilHUD->IsBlockingGameplayInput();
}

AIronveilCharacter* AIronveilPlayerController::GetControllableCharacter() const
{
	return IsGameplayInputAllowed() ? GetPawn<AIronveilCharacter>() : nullptr;
}

void AIronveilPlayerController::HandleMove(const FInputActionValue& Value)
{
	if (AIronveilCharacter* IronveilCharacter = GetControllableCharacter())
	{
		IronveilCharacter->MoveInput(Value.Get<FVector2D>());
	}
}

void AIronveilPlayerController::HandleLook(const FInputActionValue& Value)
{
	// Looking stays available while dead so the player can look around the death view.
	if (!IsGameplayInputAllowed())
	{
		return;
	}

	const FVector2D Look = Value.Get<FVector2D>() * LookSensitivity;
	AddYawInput(Look.X);
	AddPitchInput(Look.Y);
}

void AIronveilPlayerController::HandleJumpStarted()
{
	if (AIronveilCharacter* IronveilCharacter = GetControllableCharacter())
	{
		IronveilCharacter->Jump();
	}
}

void AIronveilPlayerController::HandleJumpCompleted()
{
	if (AIronveilCharacter* IronveilCharacter = GetPawn<AIronveilCharacter>())
	{
		IronveilCharacter->StopJumping();
	}
}

void AIronveilPlayerController::HandleSprintStarted()
{
	if (AIronveilCharacter* IronveilCharacter = GetControllableCharacter())
	{
		IronveilCharacter->StartSprint();
	}
}

void AIronveilPlayerController::HandleSprintCompleted()
{
	// Releases are never gated, so an action cannot stay stuck on when UI opened mid-press.
	if (AIronveilCharacter* IronveilCharacter = GetPawn<AIronveilCharacter>())
	{
		IronveilCharacter->StopSprint();
	}
}

void AIronveilPlayerController::HandleAimStarted()
{
	if (AIronveilCharacter* IronveilCharacter = GetControllableCharacter())
	{
		IronveilCharacter->StartAim();
	}
}

void AIronveilPlayerController::HandleAimCompleted()
{
	if (AIronveilCharacter* IronveilCharacter = GetPawn<AIronveilCharacter>())
	{
		IronveilCharacter->StopAim();
	}
}

void AIronveilPlayerController::HandleFireStarted()
{
	if (AIronveilCharacter* IronveilCharacter = GetControllableCharacter())
	{
		IronveilCharacter->StartFire();
	}
}

void AIronveilPlayerController::HandleFireCompleted()
{
	if (AIronveilCharacter* IronveilCharacter = GetPawn<AIronveilCharacter>())
	{
		IronveilCharacter->StopFire();
	}
}

void AIronveilPlayerController::HandleReload()
{
	if (AIronveilCharacter* IronveilCharacter = GetControllableCharacter())
	{
		IronveilCharacter->Reload();
	}
}

void AIronveilPlayerController::HandleMenu()
{
	if (AIronveilHUD* IronveilHUD = GetIronveilHUD())
	{
		IronveilHUD->ToggleMatchMenu();
	}
}

void AIronveilPlayerController::ReleaseCharacterInputs()
{
	if (AIronveilCharacter* IronveilCharacter = GetPawn<AIronveilCharacter>())
	{
		IronveilCharacter->StopFire();
		IronveilCharacter->StopAim();
		IronveilCharacter->StopSprint();
		IronveilCharacter->StopJumping();
	}
}

void AIronveilPlayerController::ReceiveHitConfirmed(const FDamageResult& Result)
{
	OnHitConfirmed.Broadcast(Result);
}

void AIronveilPlayerController::ReceiveDamageTaken(const FDamageResult& Result)
{
	OnDamageTaken.Broadcast(Result);
}

void AIronveilPlayerController::RequestRestartMatch()
{
	if (AIronveilGameMode* GameMode = GetWorld()->GetAuthGameMode<AIronveilGameMode>())
	{
		GameMode->RequestRestart(this);
	}
}

void AIronveilPlayerController::ReturnToMainMenu()
{
	IronveilTravel::OpenFrontend(this);
}

void AIronveilPlayerController::QuitToDesktop()
{
	UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, /*bIgnorePlatformRestrictions*/ false);
}
