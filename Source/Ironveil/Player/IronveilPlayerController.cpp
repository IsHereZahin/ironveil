#include "Player/IronveilPlayerController.h"

#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Combat/DamageTypes.h"
#include "Core/IronveilLog.h"
#include "Core/IronveilTestCommands.h"
#include "Core/IronveilTravel.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/PawnMovementComponent.h"
#include "GameModes/IronveilGameMode.h"
#include "Input/IronveilInputConfig.h"
#include "InputActionValue.h"
#include "Inventory/InventoryComponent.h"
#include "Items/ItemPickup.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Player/IronveilPlayerCameraManager.h"
#include "Weapons/ThrowComponent.h"
#include "Weapons/WeaponDefinition.h"
#include "TimerManager.h"
#include "UI/FrontendHUD.h"
#include "UI/IronveilHUD.h"

namespace
{
	/** Time a listen-server host gives its clients to leave before closing the match. */
	constexpr float HostLeaveDelay = 1.f;

	/** How fast the drag's measured speed follows the finger, per second: one uneven touch report must not jerk the gain. */
	constexpr float TouchLookSpeedRate = 25.f;

	/** Where a dropped item lands: this far in front of the player, a little above their feet. */
	constexpr float DroppedItemDistance = 90.f;
	constexpr float DroppedItemHeight = 40.f;

	/** Without an impact point (a grenade), the damage number shows this far above the target's centre. */
	constexpr float DamageNumberLiftOverTarget = 40.f;

	FCombatFeedback MakeCombatFeedback(const FDamageResult& Result)
	{
		FCombatFeedback Feedback;
		Feedback.Amount = Result.AppliedAmount;
		Feedback.HealthRemaining = Result.HealthRemaining;
		Feedback.bKilled = Result.bKilled;
		Feedback.bHeadshot = Result.IsHeadshot();

		// Hitscan damage starts at the shooter's view; anything else points at whatever caused it.
		if (Result.Spec.Hit.bBlockingHit)
		{
			Feedback.SourceLocation = Result.Spec.Hit.TraceStart;
			Feedback.bHasSource = true;
		}
		else if (const AActor* Causer = Result.Spec.DamageCauser.Get())
		{
			Feedback.SourceLocation = Causer->GetActorLocation();
			Feedback.bHasSource = true;
		}

		if (Result.Spec.Hit.bBlockingHit)
		{
			Feedback.HitLocation = Result.Spec.Hit.ImpactPoint;
			Feedback.bHasHitLocation = true;
		}
		else if (const AActor* Target = Result.Target.Get())
		{
			// Splash damage has no impact point: the number shows over the target's middle.
			Feedback.HitLocation = Target->GetActorLocation() + FVector(0.f, 0.f, DamageNumberLiftOverTarget);
			Feedback.bHasHitLocation = true;
		}
		return Feedback;
	}
}

AIronveilPlayerController::AIronveilPlayerController()
{
	Inventory = CreateDefaultSubobject<UInventoryComponent>(TEXT("Inventory"));
	PlayerCameraManagerClass = AIronveilPlayerCameraManager::StaticClass();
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

	if (Config->AimToggle)
	{
		EnhancedInput->BindAction(Config->AimToggle, ETriggerEvent::Started, this, &ThisClass::HandleAimToggle);
	}
	if (Config->SprintToggle)
	{
		EnhancedInput->BindAction(Config->SprintToggle, ETriggerEvent::Started, this, &ThisClass::HandleSprintToggle);
	}
	if (Config->Scoreboard)
	{
		EnhancedInput->BindAction(Config->Scoreboard, ETriggerEvent::Started, this, &ThisClass::HandleScoreboardStarted);
		EnhancedInput->BindAction(Config->Scoreboard, ETriggerEvent::Completed, this, &ThisClass::HandleScoreboardCompleted);
	}
	if (Config->ScoreboardToggle)
	{
		EnhancedInput->BindAction(Config->ScoreboardToggle, ETriggerEvent::Started, this, &ThisClass::HandleScoreboardToggle);
	}
	if (Config->NextWeapon)
	{
		EnhancedInput->BindAction(Config->NextWeapon, ETriggerEvent::Started, this, &ThisClass::HandleNextWeapon);
	}
	if (Config->EquipPrimary)
	{
		EnhancedInput->BindAction(Config->EquipPrimary, ETriggerEvent::Started, this, &ThisClass::HandleEquipPrimary);
	}
	if (Config->EquipSidearm)
	{
		EnhancedInput->BindAction(Config->EquipSidearm, ETriggerEvent::Started, this, &ThisClass::HandleEquipSidearm);
	}
	if (Config->Interact)
	{
		EnhancedInput->BindAction(Config->Interact, ETriggerEvent::Started, this, &ThisClass::HandleInteract);
	}
	if (Config->Heal)
	{
		EnhancedInput->BindAction(Config->Heal, ETriggerEvent::Started, this, &ThisClass::HandleHeal);
	}
	if (Config->Crouch)
	{
		EnhancedInput->BindAction(Config->Crouch, ETriggerEvent::Started, this, &ThisClass::HandleCrouch);
	}
	if (Config->Prone)
	{
		// Triggered, not Started: the gamepad mapping's hold trigger decides when it fires.
		EnhancedInput->BindAction(Config->Prone, ETriggerEvent::Triggered, this, &ThisClass::HandleProne);
	}
	if (Config->Bag)
	{
		EnhancedInput->BindAction(Config->Bag, ETriggerEvent::Started, this, &ThisClass::HandleBag);
	}
	if (Config->Map)
	{
		EnhancedInput->BindAction(Config->Map, ETriggerEvent::Triggered, this, &ThisClass::HandleMap);
	}
	if (Config->Throw)
	{
		EnhancedInput->BindAction(Config->Throw, ETriggerEvent::Started, this, &ThisClass::HandleThrowStarted);
		EnhancedInput->BindAction(Config->Throw, ETriggerEvent::Completed, this, &ThisClass::HandleThrowCompleted);
	}
	if (Config->NextThrowable)
	{
		EnhancedInput->BindAction(Config->NextThrowable, ETriggerEvent::Started, this, &ThisClass::HandleNextThrowable);
	}
	if (Config->Zoom)
	{
		EnhancedInput->BindAction(Config->Zoom, ETriggerEvent::Started, this, &ThisClass::HandleZoom);
	}
}

void AIronveilPlayerController::AcknowledgePossession(APawn* P)
{
	Super::AcknowledgePossession(P);
	SendLootPreferences();
	// The engine names a player after the device ("localhost-…", "DESKTOP-…"); the match shows the lobby's callsign.
	ServerChangeName(AFrontendHUD::MakeCallsign().ToString());
	ScheduleTestCommands();
}

void AIronveilPlayerController::ScheduleTestCommands()
{
#if !UE_BUILD_SHIPPING
	// Once per pawn: possession can be acknowledged more than once for the same spawn.
	APawn* CurrentPawn = GetPawn();
	if (!CurrentPawn || TestCommandsPawn.Get() == CurrentPawn)
	{
		return;
	}
	TestCommandsPawn = CurrentPawn;
	IronveilTestCommands::Schedule(this, IronveilTestCommands::EScript::Match);
#endif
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

	const FVector2D Look = Value.Get<FVector2D>() * LookSensitivity * GetLookScale();
	AddYawInput(Look.X);
	AddPitchInput(Look.Y);
}

float AIronveilPlayerController::GetLookScale() const
{
	const FIronveilControlSettings& Settings = GetControlSettings();
	const AIronveilCharacter* IronveilCharacter = GetPawn<AIronveilCharacter>();
	if (IronveilCharacter && IronveilCharacter->IsViewedInFirstPerson())
	{
		return Settings.LookSensitivity * Settings.ScopeSensitivity / IronveilCharacter->GetScopeZoom();
	}
	return Settings.LookSensitivity;
}

const FIronveilControlSettings& AIronveilPlayerController::GetControlSettings() const
{
	if (!ControlSettings.IsSet())
	{
		ControlSettings = UIronveilUserSettings::Load();
	}
	return ControlSettings.GetValue();
}

void AIronveilPlayerController::SetControlSettings(const FIronveilControlSettings& NewSettings)
{
	FIronveilControlSettings Clamped = NewSettings;
	Clamped.Clamp();
	ControlSettings = Clamped;
	SendLootPreferences();
}

const FIronveilLootPreferences& AIronveilPlayerController::GetLootPreferences() const
{
	return IsLocalController() ? GetControlSettings().Loot : ServerLootPreferences;
}

void AIronveilPlayerController::SendLootPreferences()
{
	if (IsLocalController() && !HasAuthority())
	{
		ServerSetLootPreferences(GetControlSettings().Loot.ToBits());
	}
}

void AIronveilPlayerController::ServerSetLootPreferences_Implementation(uint8 Bits)
{
	ServerLootPreferences = FIronveilLootPreferences::FromBits(Bits);
}

void AIronveilPlayerController::SaveControlSettings() const
{
	UIronveilUserSettings::Save(GetControlSettings());
}

void AIronveilPlayerController::SetTouchStick(const FIronveilStickSample& Sample)
{
	TouchStick.SetSample(Sample);
}

void AIronveilPlayerController::ToggleTouchSprint()
{
	TouchStick.ToggleSprint();
}

void AIronveilPlayerController::ResetTouchStick()
{
	TouchStick.Reset();
}

void AIronveilPlayerController::AddTouchLook(const FVector2D& DeltaPixels)
{
	if (IsGameplayInputAllowed())
	{
		PendingTouchLook += DeltaPixels;
	}
}

void AIronveilPlayerController::HandleTouchAction(EIronveilTouchAction Action, bool bPressed)
{
	// Firing, scoping, crouching, lying down and a grenade end the stick's sprint, as in the big mobile shooters; so does
	// a heal, which the server would otherwise stop at once for the sprint (AIronveilCharacter::Tick).
	const bool bEndsSprint = Action == EIronveilTouchAction::Fire || Action == EIronveilTouchAction::Scope
		|| Action == EIronveilTouchAction::Crouch || Action == EIronveilTouchAction::Prone
		|| Action == EIronveilTouchAction::Throw || Action == EIronveilTouchAction::Heal;
	if (bPressed && bEndsSprint)
	{
		TouchStick.CancelSprint();
	}

	switch (Action)
	{
	case EIronveilTouchAction::Fire:
		bPressed ? HandleFireStarted() : HandleFireCompleted();
		break;
	case EIronveilTouchAction::Jump:
		bPressed ? HandleJumpStarted() : HandleJumpCompleted();
		break;
	case EIronveilTouchAction::Throw:
		bPressed ? HandleThrowStarted() : HandleThrowCompleted();
		break;
	default:
		break;
	}
	if (!bPressed)
	{
		return;
	}

	// The rest act on the press; scope and crouch toggle, because holding them needs too many fingers on a phone.
	switch (Action)
	{
	case EIronveilTouchAction::Scope:        HandleAimToggle(); break;
	case EIronveilTouchAction::Zoom:         HandleZoom(); break;
	case EIronveilTouchAction::Crouch:       HandleCrouch(); break;
	case EIronveilTouchAction::Prone:        HandleProne(); break;
	case EIronveilTouchAction::Reload:       HandleReload(); break;
	case EIronveilTouchAction::Heal:         HandleHeal(); break;
	case EIronveilTouchAction::PickUp:       HandleInteract(); break;
	case EIronveilTouchAction::EquipPrimary: HandleEquipPrimary(); break;
	case EIronveilTouchAction::EquipSidearm: HandleEquipSidearm(); break;
	case EIronveilTouchAction::Scoreboard:   HandleScoreboardToggle(); break;
	case EIronveilTouchAction::Bag:          HandleBag(); break;
	case EIronveilTouchAction::Map:          HandleMap(); break;
	case EIronveilTouchAction::Menu:         HandleMenu(); break;
	case EIronveilTouchAction::InspectPrevious: RequestSpectateCycle(-1); break;
	case EIronveilTouchAction::InspectNext:  RequestSpectateCycle(1); break;
	default: break;
	}
}

void AIronveilPlayerController::PlayerTick(float DeltaTime)
{
	// Before the engine turns the controller by this frame's input, so a drag shows in this frame's picture.
	ApplyTouchLook(DeltaTime);
	Super::PlayerTick(DeltaTime);
	ApplyTouchStick();
}

void AIronveilPlayerController::ApplyTouchStick()
{
	// The engine ticks a controller before its pawn's movement (AController::AddPawnTickDependency), and a phone's
	// touches reach the stick before the world ticks, so what the thumb did this frame moves the body this frame.
	AIronveilCharacter* IronveilCharacter = GetControllableCharacter();
	const UIronveilCharacterMovementComponent* Movement = IronveilCharacter ? IronveilCharacter->GetIronveilMovement() : nullptr;
	// Something else ended the run (a shot, the scope, a crouch, a key): the stick lets it go rather than show a sprint the
	// body is not doing, or restart it under the player. Not while the body cannot act: a knocked-down crawl keeps a lock.
	if (bTouchSprintApplied && Movement && IronveilCharacter->CanAct() && !Movement->WantsToSprint())
	{
		TouchStick.CancelSprint();
		bTouchSprintApplied = false;
	}

	const FIronveilStickOutput Stick = TouchStick.Update(MakeTouchStickContext(IronveilCharacter));
	if (IronveilCharacter && !Stick.Move.IsNearlyZero())
	{
		IronveilCharacter->MoveInput(Stick.Move);
	}
	// Started and stopped once each, like a held key.
	const bool bSprint = Stick.bSprint && IronveilCharacter;
	if (bSprint != bTouchSprintApplied)
	{
		bTouchSprintApplied = bSprint;
		if (bSprint)
		{
			IronveilCharacter->StartSprint();
		}
		else if (AIronveilCharacter* Owned = GetPawn<AIronveilCharacter>())
		{
			Owned->StopSprint();
		}
	}
}

FIronveilStickContext AIronveilPlayerController::MakeTouchStickContext(const AIronveilCharacter* IronveilCharacter) const
{
	FIronveilStickContext Context;
	Context.Now = GetWorld()->GetTimeSeconds();
	const UIronveilCharacterMovementComponent* Movement = IronveilCharacter ? IronveilCharacter->GetIronveilMovement() : nullptr;
	if (!Movement)
	{
		return Context;
	}
	const UThrowComponent* Throw = IronveilCharacter->GetThrow();
	Context.bInCombat = bFireHeld || IronveilCharacter->IsAiming() || (Throw && Throw->IsAiming());
	// StartSprint stands the body up and stops a heal, so a sprint that starts by itself leaves those alone. A heal counts
	// from the request: on a slow link a client learns of it only after the rest at the rim, and the server would stop it
	// for the sprint. Crouching covers prone, which keeps the crouched capsule.
	Context.bCanAutoSprint = IronveilCharacter->CanAct() && !IronveilCharacter->IsHealingOrStarting() && !Movement->IsCrouching();
	return Context;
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
	if (IsWithoutLivingCharacter())
	{
		RequestSpectateCycle(-1);
	}
	else if (AIronveilCharacter* IronveilCharacter = GetControllableCharacter())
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
	if (IsWithoutLivingCharacter())
	{
		RequestSpectateCycle(1);
	}
	else if (AIronveilCharacter* IronveilCharacter = GetControllableCharacter())
	{
		bFireHeld = true;
		IronveilCharacter->StartFire();
	}
}

void AIronveilPlayerController::HandleFireCompleted()
{
	if (bFireHeld)
	{
		// From the release: a tap too short for any frame to see still holds auto-sprint off.
		TouchStick.NoteCombat(GetWorld()->GetTimeSeconds());
		bFireHeld = false;
	}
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
		// The menu key closes the bag or the map first, as it would any screen on top of the game.
		if (IronveilHUD->IsBagOpen())
		{
			IronveilHUD->ToggleBag();
			return;
		}
		if (IronveilHUD->IsFullMapOpen())
		{
			IronveilHUD->ToggleFullMap();
			return;
		}
		IronveilHUD->ToggleMatchMenu();
	}
}

void AIronveilPlayerController::HandleBag()
{
	if (AIronveilHUD* IronveilHUD = GetIronveilHUD())
	{
		IronveilHUD->ToggleBag();
	}
}

void AIronveilPlayerController::HandleMap()
{
	if (AIronveilHUD* IronveilHUD = GetIronveilHUD())
	{
		IronveilHUD->ToggleFullMap();
	}
}

void AIronveilPlayerController::RequestDropItem(TSubclassOf<UItemDefinition> Item, int32 Count)
{
	if (Item && Count > 0)
	{
		ServerDropItem(Item, Count);
	}
}

void AIronveilPlayerController::ServerDropItem_Implementation(TSubclassOf<UItemDefinition> Item, int32 Count)
{
	AIronveilCharacter* IronveilCharacter = GetPawn<AIronveilCharacter>();
	if (!Item || Count <= 0 || !IronveilCharacter || !IronveilCharacter->IsAlive() || !Inventory)
	{
		return;
	}
	const int32 Removed = Inventory->RemoveItem(Item, FMath::Min(Count, Inventory->GetItemCount(Item)));
	if (Removed <= 0)
	{
		return;
	}
	// On the ground in front of the player, where they can see it (and take it back).
	const FVector Ahead = IronveilCharacter->GetActorForwardVector() * DroppedItemDistance;
	const FVector Feet = IronveilCharacter->GetActorLocation() - FVector(0.f, 0.f, IronveilCharacter->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() - DroppedItemHeight);
	FItemGrant Dropped;
	Dropped.Item = Item;
	Dropped.Count = Removed;
	AIronveilItemPickup::SpawnDropped(GetWorld(), Feet + Ahead, Dropped, IronveilCharacter);
	UE_LOG(LogIronveil, Verbose, TEXT("Drop: %s dropped %d %s."), *GetName(), Removed, *GetNameSafe(Item.Get()));
}

void AIronveilPlayerController::HandleAimToggle()
{
	if (IsWithoutLivingCharacter())
	{
		RequestSpectateCycle(-1);
		return;
	}

	AIronveilCharacter* IronveilCharacter = GetControllableCharacter();
	if (!IronveilCharacter)
	{
		return;
	}
	if (IronveilCharacter->IsAiming())
	{
		IronveilCharacter->StopAim();
	}
	else
	{
		IronveilCharacter->StartAim();
	}
}

void AIronveilPlayerController::HandleSprintToggle()
{
	AIronveilCharacter* IronveilCharacter = GetControllableCharacter();
	const UIronveilCharacterMovementComponent* Movement = IronveilCharacter ? IronveilCharacter->GetIronveilMovement() : nullptr;
	if (!Movement)
	{
		return;
	}
	if (Movement->WantsToSprint())
	{
		IronveilCharacter->StopSprint();
	}
	else
	{
		IronveilCharacter->StartSprint();
	}
}

void AIronveilPlayerController::HandleNextWeapon()
{
	if (AIronveilCharacter* IronveilCharacter = GetControllableCharacter())
	{
		IronveilCharacter->EquipNextWeapon();
	}
}

void AIronveilPlayerController::HandleEquipPrimary()
{
	if (AIronveilCharacter* IronveilCharacter = GetControllableCharacter())
	{
		IronveilCharacter->EquipWeaponSlot(EWeaponSlot::Primary);
	}
}

void AIronveilPlayerController::HandleEquipSidearm()
{
	if (AIronveilCharacter* IronveilCharacter = GetControllableCharacter())
	{
		IronveilCharacter->EquipWeaponSlot(EWeaponSlot::Sidearm);
	}
}

void AIronveilPlayerController::HandleInteract()
{
	AIronveilCharacter* IronveilCharacter = GetControllableCharacter();
	if (!IronveilCharacter)
	{
		return;
	}
	// A loot box opens here, on the player's own screen; everything else Interact does is decided by the server.
	if (AIronveilHUD* IronveilHUD = GetHUD<AIronveilHUD>())
	{
		AIronveilLootBox* Box = nullptr;
		FText Caption;
		if (IronveilHUD->FindInteraction(*IronveilCharacter, Box, Caption) == AIronveilHUD::EInteraction::OpenLootBox)
		{
			IronveilHUD->OpenLootBox(Box);
			return;
		}
	}
	IronveilCharacter->Interact();
}

void AIronveilPlayerController::HandleHeal()
{
	if (AIronveilCharacter* IronveilCharacter = GetControllableCharacter())
	{
		IronveilCharacter->StartHealing();
	}
}

void AIronveilPlayerController::HandleCrouch()
{
	if (AIronveilCharacter* IronveilCharacter = GetControllableCharacter())
	{
		IronveilCharacter->ToggleCrouch();
	}
}

void AIronveilPlayerController::HandleProne()
{
	if (AIronveilCharacter* IronveilCharacter = GetControllableCharacter())
	{
		IronveilCharacter->ToggleProne();
	}
}

void AIronveilPlayerController::HandleNextThrowable()
{
	const AIronveilCharacter* IronveilCharacter = GetControllableCharacter();
	if (UThrowComponent* Throw = IronveilCharacter ? IronveilCharacter->FindComponentByClass<UThrowComponent>() : nullptr)
	{
		Throw->SelectNextThrowable();
	}
}

void AIronveilPlayerController::HandleThrowStarted()
{
	if (AIronveilCharacter* IronveilCharacter = GetControllableCharacter())
	{
		IronveilCharacter->StartThrowAim();
	}
}

void AIronveilPlayerController::HandleThrowCompleted()
{
	// Released even if a menu opened meanwhile (the release is what throws; ReleaseCharacterInputs cancels instead).
	if (AIronveilCharacter* IronveilCharacter = GetPawn<AIronveilCharacter>())
	{
		IronveilCharacter->ReleaseThrow();
	}
}

void AIronveilPlayerController::HandleZoom()
{
	if (AIronveilCharacter* IronveilCharacter = GetControllableCharacter())
	{
		IronveilCharacter->CycleScopeZoom();
	}
}

void AIronveilPlayerController::HandleScoreboardStarted()
{
	if (AIronveilHUD* IronveilHUD = GetIronveilHUD())
	{
		IronveilHUD->SetScoreboardHeld(true);
	}
}

void AIronveilPlayerController::HandleScoreboardCompleted()
{
	if (AIronveilHUD* IronveilHUD = GetIronveilHUD())
	{
		IronveilHUD->SetScoreboardHeld(false);
	}
}

void AIronveilPlayerController::HandleScoreboardToggle()
{
	if (AIronveilHUD* IronveilHUD = GetIronveilHUD())
	{
		IronveilHUD->ToggleScoreboard();
	}
}

bool AIronveilPlayerController::IsWithoutLivingCharacter() const
{
	const AIronveilCharacter* IronveilCharacter = GetPawn<AIronveilCharacter>();
	return !IronveilCharacter || !IronveilCharacter->IsAlive();
}

void AIronveilPlayerController::RequestSpectateCycle(int32 Direction)
{
	// The server decides whether spectating is allowed right now (match running, nobody of your own alive).
	if (IsGameplayInputAllowed())
	{
		ServerSpectateCycle(Direction >= 0 ? 1 : -1);
	}
}

void AIronveilPlayerController::ClientTeamStatus_Implementation(const TArray<FTeammateStatus>& Statuses)
{
	TeamStatuses = Statuses;
}

const FTeammateStatus* AIronveilPlayerController::FindTeammateStatus(const APlayerState* Member) const
{
	return Member ? TeamStatuses.FindByPredicate([Member](const FTeammateStatus& Status) { return Status.Member == Member; }) : nullptr;
}

void AIronveilPlayerController::ServerSpectateCycle_Implementation(int8 Direction)
{
	if (AIronveilGameMode* GameMode = GetWorld()->GetAuthGameMode<AIronveilGameMode>())
	{
		GameMode->CycleSpectator(this, Direction >= 0 ? 1 : -1);
	}
}

bool AIronveilPlayerController::InputTouch(const FTouchId TouchId, const ETouchType::Type Type, const FVector2D& TouchLocation, const float Force, const uint64 Timestamp)
{
	if (HandleLookTouch(TouchId, Type, TouchLocation))
	{
		return true;
	}
	return Super::InputTouch(TouchId, Type, TouchLocation, Force, Timestamp);
}

bool AIronveilPlayerController::HandleLookTouch(const FTouchId TouchId, ETouchType::Type Type, const FVector2D& TouchLocation)
{
	int32 ViewportWidth = 0;
	int32 ViewportHeight = 0;
	GetViewportSize(ViewportWidth, ViewportHeight);
	if (ViewportHeight <= 0)
	{
		return false;
	}

	const bool bIsLookTouch = LookTouch.IsSet() && LookTouch.GetValue() == TouchId;
	switch (Type)
	{
	case ETouchType::Began:
		if (LookTouch.IsSet() || !IsGameplayInputAllowed() || TouchLocation.X < ViewportWidth * TouchLookStartFraction)
		{
			return false;
		}
		LookTouch = TouchId;
		LastLookTouchLocation = TouchLocation;
		return true;

	case ETouchType::Moved:
		if (!bIsLookTouch)
		{
			return false;
		}
		AddTouchLook(TouchLocation - LastLookTouchLocation);
		LastLookTouchLocation = TouchLocation;
		return true;

	case ETouchType::Ended:
		if (!bIsLookTouch)
		{
			return false;
		}
		LookTouch.Reset();
		return true;

	default:
		return bIsLookTouch;
	}
}

void AIronveilPlayerController::ApplyTouchLook(float DeltaTime)
{
	const FVector2D DeltaPixels = PendingTouchLook;
	PendingTouchLook = FVector2D::ZeroVector;
	int32 ViewportWidth = 0;
	int32 ViewportHeight = 0;
	GetViewportSize(ViewportWidth, ViewportHeight);
	if (ViewportHeight <= 0 || DeltaTime <= 0.f)
	{
		return;
	}
	const FVector2D Heights = DeltaPixels / ViewportHeight;
	TouchLookSpeed = FMath::FInterpTo(TouchLookSpeed, static_cast<float>(Heights.Size()) / DeltaTime, DeltaTime, TouchLookSpeedRate);
	if (DeltaPixels.IsZero())
	{
		return;
	}
	const AIronveilCharacter* IronveilCharacter = GetPawn<AIronveilCharacter>();
	const float MostGain = !GetControlSettings().bSwiftTurn ? 1.f
		: IronveilCharacter && IronveilCharacter->IsViewedInFirstPerson() ? TouchSwiftGainScoped : TouchSwiftGain;
	const float Gain = FMath::Lerp(1.f, MostGain, FMath::SmoothStep(static_cast<float>(TouchSwiftSpeed.X), static_cast<float>(TouchSwiftSpeed.Y), TouchLookSpeed));
	// Dragging up looks up; screen Y grows downward.
	const FVector2D Degrees = Heights * TouchLookSensitivity * Gain * GetLookScale();
	AddYawInput(Degrees.X);
	AddPitchInput(-Degrees.Y);
}

void AIronveilPlayerController::ReleaseCharacterInputs()
{
	TouchStick.Reset();
	bTouchSprintApplied = false;
	bFireHeld = false;
	if (AIronveilCharacter* IronveilCharacter = GetPawn<AIronveilCharacter>())
	{
		IronveilCharacter->StopFire();
		IronveilCharacter->StopAim();
		IronveilCharacter->StopSprint();
		IronveilCharacter->StopJumping();
		IronveilCharacter->CancelThrowAim();
	}
}

// Client RPCs called for a local controller (standalone, listen-server host) run immediately, so one path serves all.
void AIronveilPlayerController::ReceiveHitConfirmed(const FDamageResult& Result)
{
	ClientHitConfirmed(MakeCombatFeedback(Result));
}

void AIronveilPlayerController::ReceiveDamageTaken(const FDamageResult& Result)
{
	ClientDamageTaken(MakeCombatFeedback(Result));
}

void AIronveilPlayerController::ClientHitConfirmed_Implementation(const FCombatFeedback& Feedback)
{
	OnHitConfirmed.Broadcast(Feedback);
}

void AIronveilPlayerController::ClientDamageTaken_Implementation(const FCombatFeedback& Feedback)
{
	OnDamageTaken.Broadcast(Feedback);
}

void AIronveilPlayerController::RequestRestartMatch()
{
	ServerRequestRestart();
}

void AIronveilPlayerController::ServerRequestRestart_Implementation()
{
	if (AIronveilGameMode* GameMode = GetWorld()->GetAuthGameMode<AIronveilGameMode>())
	{
		GameMode->RequestRestart(this);
	}
}

void AIronveilPlayerController::ShowSettings()
{
	if (AIronveilHUD* IronveilHUD = GetIronveilHUD())
	{
		IronveilHUD->OpenSettings(/*bFromMenu*/ false);
	}
}

void AIronveilPlayerController::ReturnToMainMenu()
{
	if (GetNetMode() == NM_ListenServer)
	{
		if (AGameModeBase* GameMode = GetWorld()->GetAuthGameMode())
		{
			// Tells each client "Host has left the game", then sends the host itself.
			GameMode->ReturnToMainMenuHost();
			return;
		}
	}
	// A client's departure reaches the server as a Logout.
	IronveilTravel::OpenFrontend(this);
}

void AIronveilPlayerController::PreClientTravel(const FString& PendingURL, ETravelType TravelType, bool bIsSeamlessTravel)
{
	Super::PreClientTravel(PendingURL, TravelType, bIsSeamlessTravel);

	// The old world keeps ticking until the server has loaded the next map, with nobody to acknowledge movement;
	// stop the pawn queuing moves meanwhile (the engine warns once its saved-move buffer fills).
	if (APawn* ControlledPawn = GetPawn())
	{
		if (UPawnMovementComponent* Movement = ControlledPawn->GetMovementComponent())
		{
			Movement->SetComponentTickEnabled(false);
		}
	}
}

void AIronveilPlayerController::ClientReturnToMainMenuWithTextReason_Implementation(const FText& ReturnReason)
{
	UE_LOG(LogIronveil, Log, TEXT("Returning to the main menu: %s"), ReturnReason.IsEmpty() ? TEXT("left the match") : *ReturnReason.ToString());

	// The host waits so its clients receive this and leave first; closing their connections from this end in the
	// same frame makes them report a network failure.
	if (GetNetMode() == NM_ListenServer)
	{
		FTimerHandle Handle;
		GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			IronveilTravel::OpenFrontend(this);
		}), HostLeaveDelay, false);
		return;
	}
	IronveilTravel::OpenFrontend(this);
}

void AIronveilPlayerController::QuitToDesktop()
{
	UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, /*bIgnorePlatformRestrictions*/ false);
}
