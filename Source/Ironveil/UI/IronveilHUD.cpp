#include "UI/IronveilHUD.h"

#include "Characters/IronveilCharacter.h"
#include "Combat/CombatFeedback.h"
#include "Combat/HealthComponent.h"
#include "Core/IronveilTestCommands.h"
#include "Engine/World.h"
#include "GameFramework/GameMode.h"
#include "GameModes/IronveilGameState.h"
#include "Player/IronveilPlayerController.h"
#include "Player/IronveilPlayerState.h"
#include "UI/IronveilUIStyle.h"
#include "UI/MatchOverlayWidget.h"
#include "UI/TouchControls.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/WeaponDefinition.h"

#define LOCTEXT_NAMESPACE "IronveilHUD"

AIronveilHUD::AIronveilHUD()
{
	PrimaryActorTick.bCanEverTick = true;
	HUDWidgetClass = UIronveilHUDWidget::StaticClass();
	OverlayWidgetClass = UMatchOverlayWidget::StaticClass();
}

void AIronveilHUD::BeginPlay()
{
	Super::BeginPlay();

	APlayerController* PlayerController = GetOwningPlayerController();
	if (!PlayerController || !PlayerController->IsLocalController())
	{
		return;
	}

	HUDWidget = CreateWidget<UIronveilHUDWidget>(PlayerController, HUDWidgetClass);
	if (HUDWidget)
	{
		HUDWidget->AddToViewport(0);
	}

	OverlayWidget = CreateWidget<UMatchOverlayWidget>(PlayerController, OverlayWidgetClass);
	if (OverlayWidget)
	{
		OverlayWidget->AddToViewport(10);
		OverlayWidget->OnResumeRequested.AddUObject(this, &ThisClass::HandleResume);
		OverlayWidget->OnRestartRequested.AddUObject(this, &ThisClass::HandleRestart);
		OverlayWidget->OnMainMenuRequested.AddUObject(this, &ThisClass::HandleMainMenu);
		OverlayWidget->OnQuitRequested.AddUObject(this, &ThisClass::HandleQuit);
	}

	if (AIronveilPlayerController* IronveilController = GetIronveilController())
	{
		IronveilController->OnHitConfirmed.AddUObject(this, &ThisClass::HandleHitConfirmed);
		IronveilController->OnDamageTaken.AddUObject(this, &ThisClass::HandleDamageTaken);
	}

	if (IronveilTouchControls::ShouldShow())
	{
		ShowTouchControls(PlayerController);
	}

	BindToGameState();
	ApplyInputMode(false);

	IronveilTestCommands::Schedule(PlayerController, IronveilTestCommands::EScript::HUD);
}

void AIronveilHUD::ShowTouchControls(APlayerController* PlayerController)
{
	PlayerController->ActivateTouchInterface(IronveilTouchControls::CreateTouchInterface(PlayerController));

	// Above the controls (which the engine adds at the viewport's base layer), below the match overlay.
	TouchLabelsWidget = CreateWidget<UTouchControlLabelsWidget>(PlayerController, UTouchControlLabelsWidget::StaticClass());
	if (TouchLabelsWidget)
	{
		TouchLabelsWidget->AddToViewport(5);
	}
	if (HUDWidget)
	{
		HUDWidget->SetTouchLayout(true);
	}
}

void AIronveilHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (AIronveilGameState* GameState = BoundGameState.Get())
	{
		GameState->OnEliminationReported.Remove(EliminationHandle);
	}
	if (AIronveilPlayerController* IronveilController = GetIronveilController())
	{
		IronveilController->OnHitConfirmed.RemoveAll(this);
		IronveilController->OnDamageTaken.RemoveAll(this);
	}
	Super::EndPlay(EndPlayReason);
}

AIronveilPlayerController* AIronveilHUD::GetIronveilController() const
{
	return Cast<AIronveilPlayerController>(GetOwningPlayerController());
}

void AIronveilHUD::BindToGameState()
{
	// Clients receive the GameState some time after the HUD exists, so binding is retried until it succeeds.
	if (BoundGameState.IsValid())
	{
		return;
	}

	if (AIronveilGameState* GameState = GetWorld()->GetGameState<AIronveilGameState>())
	{
		BoundGameState = GameState;
		EliminationHandle = GameState->OnEliminationReported.AddUObject(this, &ThisClass::HandleElimination);
	}
}

void AIronveilHUD::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	BindToGameState();
	const FIronveilHUDViewData Data = GatherViewData();
	if (HUDWidget)
	{
		HUDWidget->Refresh(Data, DeltaSeconds);
	}
	if (TouchLabelsWidget)
	{
		TouchLabelsWidget->SetToggleStates(Data.bAlive && Data.bAiming, Data.bAlive && Data.bSprinting);
	}
	UpdateOverlay();
}

FIronveilHUDViewData AIronveilHUD::GatherViewData() const
{
	FIronveilHUDViewData Data;

	const APlayerController* PlayerController = GetOwningPlayerController();
	const AIronveilCharacter* Character = PlayerController ? Cast<AIronveilCharacter>(PlayerController->GetPawn()) : nullptr;
	if (Character)
	{
		Data.bAlive = Character->IsAlive();
		Data.bAiming = Character->IsAiming();
		Data.bSprinting = Character->IsSprinting();
		if (const UHealthComponent* Health = Character->GetHealth())
		{
			Data.Health = Health->GetHealth();
			Data.HealthNormalized = Health->GetHealthNormalized();
		}

		const UEquipmentComponent* Equipment = Character->GetEquipment();
		if (const AIronveilWeapon* Weapon = Equipment ? Equipment->GetActiveWeapon() : nullptr)
		{
			Data.bHasWeapon = true;
			Data.MagazineAmmo = Weapon->GetMagazineAmmo();
			Data.ReserveAmmo = Weapon->GetReserveAmmo();
			Data.bReloading = Weapon->GetWeaponState() == EWeaponState::Reloading;
			Data.ReloadProgress = Weapon->GetReloadProgress();
			Data.SpreadDegrees = Weapon->GetCurrentSpread();
			if (const UWeaponDefinition* Definition = Weapon->GetDefinition())
			{
				Data.MagazineSize = Definition->Firing.MagazineSize;
				Data.WeaponName = Definition->DisplayName;
			}
		}

		// Recomputed every frame, so the arrow keeps pointing at the attacker while the player turns.
		if (bHasLastDamageSource && PlayerController)
		{
			const FVector ToSource = LastDamageSource - Character->GetActorLocation();
			Data.bHasDamageDirection = !ToSource.IsNearlyZero();
			Data.DamageDirectionDegrees = FRotator::NormalizeAxis(ToSource.Rotation().Yaw - PlayerController->GetControlRotation().Yaw);
		}
	}

	if (const AIronveilGameState* GameState = BoundGameState.Get())
	{
		Data.AliveParticipants = GameState->CountAliveParticipants();
	}
	return Data;
}

void AIronveilHUD::UpdateOverlay()
{
	if (!OverlayWidget)
	{
		return;
	}

	const AIronveilGameState* GameState = BoundGameState.Get();
	const FName CurrentMatchState = GameState ? GameState->GetMatchState() : MatchState::EnteringMap;

	if (CurrentMatchState == MatchState::EnteringMap || CurrentMatchState == MatchState::WaitingToStart)
	{
		bMenuRequested = false;
		if (GameState && CurrentMatchState == MatchState::WaitingToStart && !GameState->IsPreMatchCountdownRunning())
		{
			OverlayWidget->ShowWaitingForPlayers(GameState->CountHumanPlayers(), GameState->GetPlayersNeededToStart());
		}
		else
		{
			OverlayWidget->ShowPreMatch(FMath::CeilToInt(GameState ? GameState->GetPreMatchSecondsRemaining() : 0.f));
		}
	}
	else if (CurrentMatchState == MatchState::InProgress)
	{
		if (bMenuRequested && OverlayWidget->GetMode() != EMatchOverlayMode::Menu)
		{
			OverlayWidget->ShowMenu();
		}
		else if (!bMenuRequested && OverlayWidget->GetMode() != EMatchOverlayMode::Hidden)
		{
			OverlayWidget->Hide();
		}
	}
	else
	{
		bMenuRequested = false;
		ShowResults();
	}

	// Overlay screens own the whole view; the HUD would only show through their backdrop.
	if (HUDWidget)
	{
		HUDWidget->SetVisibility(OverlayWidget->GetMode() == EMatchOverlayMode::Hidden ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}

	const bool bInteractive = OverlayWidget->IsInteractive();
	if (bInteractive != bInteractiveInputApplied)
	{
		ApplyInputMode(bInteractive);
	}
}

void AIronveilHUD::ShowResults()
{
	const APlayerController* PlayerController = GetOwningPlayerController();
	const AIronveilPlayerState* Participant = PlayerController ? PlayerController->GetPlayerState<AIronveilPlayerState>() : nullptr;
	const AIronveilGameState* GameState = BoundGameState.Get();

	FMatchResultsView Results;
	Results.bVictory = Participant && GameState
		&& GameState->GetWinningTeam() != INDEX_NONE
		&& Participant->GetTeamId() == GameState->GetWinningTeam();
	Results.Placement = Participant ? Participant->GetPlacement() : 0;
	Results.ParticipantCount = GameState ? GameState->CountParticipants() : 0;
	Results.Eliminations = Participant ? Participant->GetKills() : 0;

	// The winner (GameState) and placement and kills (PlayerState) can replicate after the match state, so this runs
	// every tick of the results phase and rebuilds the screen only when something it shows has changed.
	const FString Signature = FString::Printf(TEXT("%d|%d|%d|%d"), Results.bVictory ? 1 : 0, Results.Placement, Results.ParticipantCount, Results.Eliminations);
	if (OverlayWidget->GetMode() == EMatchOverlayMode::Results && Signature == ShownResultsSignature)
	{
		return;
	}
	ShownResultsSignature = Signature;
	OverlayWidget->ShowResults(Results);
}

void AIronveilHUD::ApplyInputMode(bool bInteractive)
{
	bInteractiveInputApplied = bInteractive;

	APlayerController* PlayerController = GetOwningPlayerController();
	if (!PlayerController)
	{
		return;
	}

	// Menus and results own the screen: hidden touch controls stop taking touches, so the overlay's buttons get them.
	if (TouchLabelsWidget)
	{
		PlayerController->SetVirtualJoystickVisibility(!bInteractive);
		TouchLabelsWidget->SetVisibility(bInteractive ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}

	if (bInteractive)
	{
		if (AIronveilPlayerController* IronveilController = GetIronveilController())
		{
			IronveilController->ReleaseCharacterInputs();
		}

		// Game-and-UI (not UI-only) so the menu key still reaches Enhanced Input and can close the menu.
		FInputModeGameAndUI InputMode;
		InputMode.SetHideCursorDuringCapture(false);
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		if (OverlayWidget)
		{
			InputMode.SetWidgetToFocus(OverlayWidget->TakeWidget());
		}
		PlayerController->SetInputMode(InputMode);
		PlayerController->SetShowMouseCursor(true);
	}
	else
	{
		PlayerController->SetInputMode(FInputModeGameOnly());
		PlayerController->SetShowMouseCursor(false);
	}
}

bool AIronveilHUD::IsBlockingGameplayInput() const
{
	return OverlayWidget && OverlayWidget->GetMode() != EMatchOverlayMode::Hidden;
}

void AIronveilHUD::ToggleMatchMenu()
{
	const AIronveilGameState* GameState = BoundGameState.Get();
	if (!GameState || !GameState->IsMatchInProgress())
	{
		return;
	}

	bMenuRequested = !bMenuRequested;
	UpdateOverlay();
}

void AIronveilHUD::HandleHitConfirmed(const FCombatFeedback& Feedback)
{
	if (HUDWidget)
	{
		HUDWidget->ShowHitMarker(Feedback.bKilled, Feedback.bHeadshot);
	}
}

void AIronveilHUD::HandleDamageTaken(const FCombatFeedback& Feedback)
{
	bHasLastDamageSource = Feedback.bHasSource;
	LastDamageSource = Feedback.SourceLocation;
	if (HUDWidget)
	{
		HUDWidget->ShowDamageTaken();
	}
}

void AIronveilHUD::HandleElimination(const FEliminationReport& Report)
{
	if (!HUDWidget)
	{
		return;
	}

	const APlayerController* PlayerController = GetOwningPlayerController();
	const APlayerState* OwnState = PlayerController ? PlayerController->PlayerState.Get() : nullptr;
	const FText VictimName = Report.Victim ? FText::FromString(Report.Victim->GetPlayerName()) : LOCTEXT("Unknown", "Someone");
	const FText EliminatorName = Report.Eliminator ? FText::FromString(Report.Eliminator->GetPlayerName()) : FText::GetEmpty();
	const bool bInvolvesOwner = OwnState && (Report.Victim == OwnState || Report.Eliminator == OwnState);

	FIronveilFeedEntry Entry;
	Entry.Eliminator = EliminatorName;
	Entry.Victim = VictimName;
	Entry.bHeadshot = Report.bHeadshot;
	Entry.bHighlight = bInvolvesOwner;
	HUDWidget->AddFeedEntry(Entry);

	if (OwnState && Report.Victim == OwnState)
	{
		HUDWidget->ShowCenterMessage(Report.Eliminator
			? FText::Format(LOCTEXT("EliminatedBy", "Eliminated by {0}"), EliminatorName)
			: LOCTEXT("EliminatedSelf", "You were eliminated"),
			IronveilUIStyle::DangerColor);
	}
	else if (OwnState && Report.Eliminator == OwnState)
	{
		HUDWidget->ShowCenterMessage(FText::Format(LOCTEXT("YouEliminated", "You eliminated {0}"), VictimName), IronveilUIStyle::AccentColor);
	}
}

void AIronveilHUD::HandleResume()
{
	bMenuRequested = false;
	UpdateOverlay();
}

void AIronveilHUD::HandleRestart()
{
	if (AIronveilPlayerController* IronveilController = GetIronveilController())
	{
		IronveilController->RequestRestartMatch();
	}
}

void AIronveilHUD::HandleMainMenu()
{
	if (AIronveilPlayerController* IronveilController = GetIronveilController())
	{
		IronveilController->ReturnToMainMenu();
	}
}

void AIronveilHUD::HandleQuit()
{
	if (AIronveilPlayerController* IronveilController = GetIronveilController())
	{
		IronveilController->QuitToDesktop();
	}
}

#undef LOCTEXT_NAMESPACE
