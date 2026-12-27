#include "UI/FrontendHUD.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Characters/LobbyHero.h"
#include "Core/IronveilLog.h"
#include "Core/IronveilMapPreloader.h"
#include "Core/IronveilSettings.h"
#include "Core/IronveilTestCommands.h"
#include "Core/IronveilTravel.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/TargetPoint.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UI/InterfaceSettings.h"
#include "UI/IronveilLoadingScreen.h"
#include "World/LobbyBackdrop.h"

#define LOCTEXT_NAMESPACE "IronveilFrontend"

namespace
{
	const FName FrontendHeroTag(TEXT("LobbyHero"));
	const FName FrontendCameraTag(TEXT("LobbyCamera"));

	/**
	 * The hero's framing: their 180 cm take FrontendHeroShare of the screen's height, feet FrontendFootRoom up from
	 * the bottom (clear of the hint under them). The camera sits low and looks a little up, a portrait's heroic
	 * angle: the horizon drops to the hero's hips and their upper body stands against the sky.
	 */
	constexpr float FrontendHeroHeight = 180.f;
	constexpr float FrontendHeroShare = 0.8f;
	constexpr float FrontendFootRoom = 0.13f;
	constexpr float FrontendCameraRise = -32.f;
	/** The camera drifts this far (cm) and turns this much (degrees) over a slow cycle, so the scene feels alive. */
	constexpr float FrontendDrift = 5.f;
	constexpr float FrontendSway = 0.5f;
	/** How much closer the camera comes as the countdown runs, and as the lobby leaves for the match. */
	constexpr float FrontendSearchPush = 0.05f;
	constexpr float FrontendLeavePush = 0.14f;
	/** The match search fills its player count over this share of the countdown. */
	constexpr float FrontendFillShare = 0.75f;

	/** Everyone in the match: a co-op match is the player and its bots, the others fill up to the map's size. */
	int32 GetFrontendMatchSize(const FIronveilPlayableMap* Map, EIronveilTeamMode Mode)
	{
		return Map ? (Mode == EIronveilTeamMode::Coop ? 1 + Map->CoopBots : Map->MatchSize) : 16;
	}
}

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
	// The player's picture and sound choices, from the first screen on.
	UIronveilInterfaceSettings::Apply(GetWorld());

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.ObjectFlags |= RF_Transient;
	BackdropCamera = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FTransform::Identity, SpawnParameters);
	if (BackdropCamera)
	{
		// Fill any screen shape (phones are much wider than 16:9) instead of letterboxing.
		BackdropCamera->GetCameraComponent()->SetConstraintAspectRatio(false);
		BackdropCamera->GetCameraComponent()->SetFieldOfView(70.f);
		bLobbyScene = SetUpLobbyScene();
		UpdateBackdropCamera(0.f);
		PlayerController->bAutoManageActiveCameraTarget = false;
		PlayerController->SetViewTarget(BackdropCamera);
	}

	MainMenuWidget = CreateWidget<UMainMenuWidget>(PlayerController, MainMenuWidgetClass);
	if (!MainMenuWidget)
	{
		return;
	}
	MainMenuWidget->SetPlayerName(MakeCallsign());
	MainMenuWidget->SetHero(LobbyHero);
	MainMenuWidget->AddToViewport();
	MainMenuWidget->OnStartMatchRequested.AddUObject(this, &ThisClass::HandleStartMatch);
	MainMenuWidget->OnCancelMatchRequested.AddUObject(this, &ThisClass::HandleCancelMatch);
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

FText AFrontendHUD::MakeCallsign()
{
	// A PC's user name is a person's; phones report a generic one, so they get a callsign from the device's login id.
	const FString UserName = FPlatformProcess::UserName(/*bOnlyAlphaNumeric*/ false);
	if (!UserName.IsEmpty() && !UserName.Equals(TEXT("genericuser"), ESearchCase::IgnoreCase) && !UserName.Equals(TEXT("user"), ESearchCase::IgnoreCase))
	{
		return FText::FromString(UserName);
	}
	const int32 Number = 1000 + static_cast<int32>(GetTypeHash(FPlatformMisc::GetLoginId()) % 9000);
	return FText::Format(LOCTEXT("Callsign", "Operator {0}"), FText::AsNumber(Number, &FNumberFormattingOptions::DefaultNoGrouping()));
}

bool AFrontendHUD::SetUpLobbyScene()
{
	const ATargetPoint* HeroPoint = nullptr;
	const ATargetPoint* CameraPoint = nullptr;
	for (TActorIterator<ATargetPoint> It(GetWorld()); It; ++It)
	{
		HeroPoint = It->ActorHasTag(FrontendHeroTag) ? *It : HeroPoint;
		CameraPoint = It->ActorHasTag(FrontendCameraTag) ? *It : CameraPoint;
	}
	if (!HeroPoint || !CameraPoint)
	{
		return false;
	}
	HeroSpot = HeroPoint->GetActorLocation();
	// The spot is marked on the bare land; what lies over it there (a road's tarmac, a floor) is what the hero stands on.
	FHitResult Floor;
	if (GetWorld()->LineTraceSingleByChannel(Floor, HeroSpot + FVector(0.f, 0.f, 150.f), HeroSpot - FVector(0.f, 0.f, 150.f), ECC_WorldStatic))
	{
		HeroSpot = Floor.ImpactPoint;
	}
	// The camera looks at the hero from the side the stage's own camera spot is on, level.
	CameraDirection = (CameraPoint->GetActorLocation() - HeroSpot).GetSafeNormal2D();
	CameraDirection = CameraDirection.IsNearlyZero() ? FVector::ForwardVector : CameraDirection;

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.ObjectFlags |= RF_Transient;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	// Facing the camera: the drag turns them from there.
	LobbyHero = GetWorld()->SpawnActor<ALobbyHero>(ALobbyHero::StaticClass(), FTransform(CameraDirection.Rotation(), HeroSpot), SpawnParameters);
	if (LobbyHero && !LobbyHero->SetUp())
	{
		LobbyHero->Destroy();
		LobbyHero = nullptr;
	}
	// The light on them and the lens they are seen through.
	if (ALobbyBackdrop* Backdrop = GetWorld()->SpawnActor<ALobbyBackdrop>(ALobbyBackdrop::StaticClass(), FTransform(HeroSpot), SpawnParameters))
	{
		Backdrop->SetUp(HeroSpot, CameraDirection);
	}
	return true;
}

void AFrontendHUD::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateSearch(DeltaSeconds);
	UpdateBackdropCamera(DeltaSeconds);
}

void AFrontendHUD::UpdateBackdropCamera(float DeltaSeconds)
{
	if (!BackdropCamera)
	{
		return;
	}
	UCameraComponent* Camera = BackdropCamera->GetCameraComponent();

	if (bLobbyScene)
	{
		LobbyTime += DeltaSeconds;
		// The horizontal field of view that gives the fixed vertical one on this screen.
		const APlayerController* PlayerController = GetOwningPlayerController();
		int32 Width = 0;
		int32 Height = 0;
		if (PlayerController)
		{
			PlayerController->GetViewportSize(Width, Height);
		}
		const float Aspect = Height > 0 ? static_cast<float>(Width) / Height : 16.f / 9.f;
		const float HalfVertical = FMath::DegreesToRadians(LobbyVerticalFieldOfView * 0.5f);
		Camera->SetFieldOfView(FMath::RadiansToDegrees(2.f * FMath::Atan(FMath::Tan(HalfVertical) * Aspect)));

		// Far enough that the hero fills their share of the height; aimed so their feet sit just above the bottom.
		const float VisibleHeight = FrontendHeroHeight / FrontendHeroShare;
		float Distance = VisibleHeight * 0.5f / FMath::Tan(HalfVertical);
		if (Search.State == ELobbyMatchState::Countdown || Search.State == ELobbyMatchState::Deploying)
		{
			Distance *= 1.f - FrontendSearchPush * IronveilUIMotion::EaseInOutSine(FMath::Min(SearchSeconds / CountdownSeconds, 1.f));
		}
		else if (Search.State == ELobbyMatchState::Leaving)
		{
			const float Leave = IronveilUIMotion::EaseInOutSine(FMath::Min(LeavingSeconds / UMainMenuWidget::OutroSeconds, 1.f));
			Distance *= 1.f - FrontendSearchPush - FrontendLeavePush * Leave;
		}
		const FVector LookAt = HeroSpot + FVector(0.f, 0.f, VisibleHeight * (0.5f - FrontendFootRoom));
		const FVector Home = HeroSpot + CameraDirection * Distance + FVector(0.f, 0.f, LookAt.Z - HeroSpot.Z + FrontendCameraRise);
		// The lens stays focused on the hero as the camera moves in.
		ALobbyBackdrop::ApplyLens(*Camera, Distance);

		// A slow figure-of-eight drift round that framing.
		const FRotator Facing = (LookAt - Home).Rotation();
		const FVector Drift(0.f, FMath::Sin(LobbyTime * 0.21f) * FrontendDrift, FMath::Sin(LobbyTime * 0.42f) * FrontendDrift * 0.4f);
		const FRotator Sway(FMath::Sin(LobbyTime * 0.17f) * FrontendSway * 0.4f, FMath::Sin(LobbyTime * 0.13f) * FrontendSway, 0.f);
		BackdropCamera->SetActorLocationAndRotation(Home + Facing.RotateVector(Drift), Facing + Sway);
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

const FIronveilPlayableMap* AFrontendHUD::GetChosenMap() const
{
	const UIronveilSettings* Settings = GetDefault<UIronveilSettings>();
	const int32 Index = MainMenuWidget ? MainMenuWidget->GetSelectedMap() : INDEX_NONE;
	return Settings->PlayableMaps.IsValidIndex(Index) ? &Settings->PlayableMaps[Index] : nullptr;
}

void AFrontendHUD::HandleStartMatch()
{
	if (Search.State != ELobbyMatchState::Idle)
	{
		return;
	}
	const FIronveilPlayableMap* Map = GetChosenMap();
	const EIronveilTeamMode Mode = MainMenuWidget->GetSelectedMode();
	Search = FLobbyMatchView();
	Search.State = ELobbyMatchState::Countdown;
	Search.CountdownSeconds = CountdownSeconds;
	Search.SecondsLeft = CountdownSeconds;
	Search.MatchSize = GetFrontendMatchSize(Map, Mode);
	SearchSeconds = 0.f;
	LeavingSeconds = 0.f;
	bMatchOpened = false;

	// The map starts loading now, behind the countdown, so opening it later is quick.
	if (UIronveilMapPreloader* Preloader = UIronveilMapPreloader::Get(this))
	{
		Preloader->Preload(Map ? Map->Map : GetDefault<UIronveilSettings>()->MatchMap);
	}
	UE_LOG(LogIronveil, Log, TEXT("Lobby: match search started (%s)."), Map ? *Map->Name : TEXT("default map"));
}

void AFrontendHUD::HandleCancelMatch()
{
	if (Search.State != ELobbyMatchState::Countdown)
	{
		return;
	}
	Search = FLobbyMatchView();
	if (UIronveilMapPreloader* Preloader = UIronveilMapPreloader::Get(this))
	{
		Preloader->Release();
	}
	UE_LOG(LogIronveil, Log, TEXT("Lobby: match search cancelled."));
}

void AFrontendHUD::UpdateSearch(float DeltaSeconds)
{
	if (Search.State != ELobbyMatchState::Idle)
	{
		SearchSeconds += DeltaSeconds;
		const FIronveilPlayableMap* Map = GetChosenMap();
		const FSoftObjectPath MapPath = Map ? Map->Map : GetDefault<UIronveilSettings>()->MatchMap;
		UIronveilMapPreloader* Preloader = UIronveilMapPreloader::Get(this);
		const bool bLoaded = !Preloader || Preloader->IsFinished(MapPath);
		Search.LoadProgress = Preloader ? Preloader->AdvanceProgress(MapPath, DeltaSeconds) : 1.f;
		// The squad fills up with players (bots stand in for the missing) over most of the countdown.
		const float Filled = FMath::Clamp(SearchSeconds / (CountdownSeconds * FrontendFillShare), 0.f, 1.f);
		Search.PlayersFound = FMath::Clamp(1 + FMath::FloorToInt((Search.MatchSize - 1) * IronveilUIMotion::EaseOutCubic(Filled)), 1, Search.MatchSize);

		switch (Search.State)
		{
		case ELobbyMatchState::Countdown:
			Search.SecondsLeft = FMath::Max(Search.SecondsLeft - DeltaSeconds, 0.f);
			if (Search.SecondsLeft <= 0.f)
			{
				Search.State = ELobbyMatchState::Deploying;
				UE_LOG(LogIronveil, Log, TEXT("Lobby: countdown done; the map is %s."), bLoaded ? TEXT("ready") : TEXT("still loading"));
			}
			break;
		case ELobbyMatchState::Deploying:
			if (bLoaded)
			{
				BeginLeaving();
			}
			break;
		case ELobbyMatchState::Leaving:
			LeavingSeconds += DeltaSeconds;
			if (!bMatchOpened && LeavingSeconds >= UMainMenuWidget::OutroSeconds + 0.1f)
			{
				OpenMatch();
			}
			break;
		default:
			break;
		}
	}
	if (MainMenuWidget)
	{
		MainMenuWidget->SetMatchView(Search);
	}
}

void AFrontendHUD::BeginLeaving()
{
	Search.State = ELobbyMatchState::Leaving;
	LeavingSeconds = 0.f;
	MainMenuWidget->PlayOutro();
	if (LobbyHero)
	{
		LobbyHero->FaceFront();
	}
	// The scene goes dark as the screen clears, straight into the deploy screen.
	if (APlayerController* PlayerController = GetOwningPlayerController())
	{
		if (PlayerController->PlayerCameraManager)
		{
			PlayerController->PlayerCameraManager->StartCameraFade(0.f, 1.f, UMainMenuWidget::OutroSeconds, FLinearColor::Black, /*bShouldFadeAudio*/ true, /*bHoldWhenFinished*/ true);
		}
	}
}

IronveilLoadingScreen::FContent AFrontendHUD::MakeDeployScreen() const
{
	const FIronveilPlayableMap* Map = GetChosenMap();
	const EIronveilTeamMode Mode = MainMenuWidget ? MainMenuWidget->GetSelectedMode() : EIronveilTeamMode::FreeForAll;
	IronveilLoadingScreen::FContent Deploy;
	Deploy.MapName = Map ? FText::FromString(Map->Name) : LOCTEXT("DefaultMap", "Arena");
	Deploy.View = Map ? Cast<UTexture2D>(Map->LoadingPicture.TryLoad()) : nullptr;
	Deploy.Picture = Map ? Cast<UTexture2D>(Map->Picture.TryLoad()) : nullptr;
	const FText ModeName = Mode == EIronveilTeamMode::Coop ? LOCTEXT("Coop", "Co-op") : Mode == EIronveilTeamMode::Teams ? LOCTEXT("Teams", "Teams") : LOCTEXT("Solo", "Solo");
	Deploy.Details = FText::Format(LOCTEXT("DeployDetails", "{0}, {1} players"), ModeName, GetFrontendMatchSize(Map, Mode));
	return Deploy;
}

void AFrontendHUD::OpenMatch()
{
	bMatchOpened = true;
	const FIronveilPlayableMap* Map = GetChosenMap();
	const EIronveilTeamMode Mode = MainMenuWidget->GetSelectedMode();
	IronveilLoadingScreen::ShowDuringNextLoad(MakeDeployScreen());

	if (!Map)
	{
		IronveilTravel::OpenMatch(this);
		return;
	}
	// Co-op sets the bots against the players; the other modes fill the match with bots up to its size. A free-roam
	// map (the asset showcase) is walked alone.
	FString Options;
	if (Map->bFreeRoam)
	{
		Options = FString::Printf(TEXT("?Mode=%s?Bots=0"), IronveilTeamMode::ToString(EIronveilTeamMode::Coop));
	}
	else if (Mode == EIronveilTeamMode::Coop)
	{
		Options = FString::Printf(TEXT("?Mode=%s?Bots=%d"), IronveilTeamMode::ToString(Mode), Map->CoopBots);
	}
	else
	{
		Options = FString::Printf(TEXT("?Mode=%s?MatchSize=%d"), IronveilTeamMode::ToString(Mode), Map->MatchSize);
	}
	UE_LOG(LogIronveil, Log, TEXT("Lobby: starting %s on %s."), *Options, *Map->Name);
	IronveilTravel::OpenMatchOn(this, *Map, Options);
}

void AFrontendHUD::HandleQuit()
{
	UKismetSystemLibrary::QuitGame(this, GetOwningPlayerController(), EQuitPreference::Quit, /*bIgnorePlatformRestrictions*/ false);
}

void AFrontendHUD::RunTestAction(const TArray<FString>& Args)
{
#if !UE_BUILD_SHIPPING
	// The deploy screen only shows while a map loads, when nothing can take a picture; this shows it over the lobby.
	if (Args.IsValidIndex(0) && Args[0].Equals(TEXT("deployscreen"), ESearchCase::IgnoreCase) && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->AddViewportWidgetContent(IronveilLoadingScreen::MakeWidget(MakeDeployScreen()), 1000);
		return;
	}
#endif
	if (MainMenuWidget)
	{
		MainMenuWidget->RunTestAction(Args);
	}
}

#if !UE_BUILD_SHIPPING
namespace
{
	/** ironveil.Lobby turn|fling|tap|emote|start|open|close|soon|mode [value]: drives the lobby for unattended checks. */
	FAutoConsoleCommandWithWorldAndArgs FrontendLobbyCommand(
		TEXT("ironveil.Lobby"),
		TEXT("Drives the lobby: turn <deg>, fling <deg/s>, tap, emote <0-3>, start, open modes|manual|settings|quit, close, soon <n>, mode <0-2>."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
			if (AFrontendHUD* HUD = Player ? Cast<AFrontendHUD>(Player->GetHUD()) : nullptr)
			{
				HUD->RunTestAction(Args);
			}
			else
			{
				UE_LOG(LogIronveil, Warning, TEXT("ironveil.Lobby works only in the lobby."));
			}
		}));
}
#endif

#undef LOCTEXT_NAMESPACE
