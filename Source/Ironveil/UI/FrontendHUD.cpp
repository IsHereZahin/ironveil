#include "UI/FrontendHUD.h"

#include "Animation/AnimSequence.h"
#include "Animation/SkeletalMeshActor.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IronveilLog.h"
#include "Core/IronveilSettings.h"
#include "Core/IronveilTestCommands.h"
#include "Core/IronveilTravel.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameModes/IronveilGameState.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UI/MainMenuWidget.h"

namespace
{
	// The hero as players see them in a match: the mannequin, the rifle in the right hand, the rifle's idle.
	const TCHAR* HeroMeshPath = TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple");
	const TCHAR* HeroIdlePath = TEXT("/Game/Characters/Mannequins/Anims/Rifle/MF_Rifle_Idle_ADS.MF_Rifle_Idle_ADS");
	const TCHAR* HeroRiflePath = TEXT("/Game/Weapons/Rifle/Meshes/SM_Rifle.SM_Rifle");
	const FName HeroHandSocket(TEXT("HandGrip_R"));
	/** The match's friendly colour on the mannequin's panels (as AIronveilCharacter paints a teammate). */
	const FName HeroPaintParameter(TEXT("Paint Tint"));
	const FLinearColor HeroPaint = FLinearColor(0.10f, 0.35f, 0.90f) * 0.45f;
	const FName LobbyHeroTag(TEXT("LobbyHero"));
	const FName LobbyCameraTag(TEXT("LobbyCamera"));

	/** The lobby camera drifts this far (cm) and turns this much (degrees) over a slow cycle, so the scene feels alive. */
	constexpr float LobbyDrift = 6.f;
	constexpr float LobbySway = 0.6f;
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

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.ObjectFlags |= RF_Transient;
	BackdropCamera = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FTransform::Identity, SpawnParameters);
	if (BackdropCamera)
	{
		UCameraComponent* Camera = BackdropCamera->GetCameraComponent();
		// Fill any screen shape (phones are much wider than 16:9) instead of letterboxing.
		Camera->SetConstraintAspectRatio(false);
		bLobbyScene = SetUpLobbyScene();
		Camera->SetFieldOfView(bLobbyScene ? 52.f : 70.f);
		UpdateBackdropCamera(0.f);
		PlayerController->bAutoManageActiveCameraTarget = false;
		PlayerController->SetViewTarget(BackdropCamera);
	}

	MainMenuWidget = CreateWidget<UMainMenuWidget>(PlayerController, MainMenuWidgetClass);
	if (!MainMenuWidget)
	{
		return;
	}

	// The device's user name reads better than the session's machine-based player name; the lobby says "Player" without one.
	MainMenuWidget->SetPlayerName(FText::FromString(FPlatformProcess::UserName(/*bOnlyAlphaNumeric*/ false)));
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

bool AFrontendHUD::SetUpLobbyScene()
{
	const ATargetPoint* HeroSpot = nullptr;
	const ATargetPoint* CameraSpot = nullptr;
	for (TActorIterator<ATargetPoint> It(GetWorld()); It; ++It)
	{
		HeroSpot = It->ActorHasTag(LobbyHeroTag) ? *It : HeroSpot;
		CameraSpot = It->ActorHasTag(LobbyCameraTag) ? *It : CameraSpot;
	}
	if (!HeroSpot || !CameraSpot)
	{
		return false;
	}
	LobbyCameraRest = CameraSpot->GetActorTransform();

	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, HeroMeshPath);
	UAnimSequence* Idle = LoadObject<UAnimSequence>(nullptr, HeroIdlePath);
	UStaticMesh* Rifle = LoadObject<UStaticMesh>(nullptr, HeroRiflePath);
	if (!Mesh || !Idle)
	{
		UE_LOG(LogIronveil, Warning, TEXT("Lobby: the hero's mesh or idle animation is missing; showing the scene without them."));
		return true;
	}
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.ObjectFlags |= RF_Transient;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	// The mannequin faces its own +Y: turned a quarter, it faces the way the spot points.
	FTransform HeroTransform = HeroSpot->GetActorTransform();
	HeroTransform.ConcatenateRotation(FRotator(0.f, -90.f, 0.f).Quaternion());
	LobbyHero = GetWorld()->SpawnActor<ASkeletalMeshActor>(ASkeletalMeshActor::StaticClass(), HeroTransform, SpawnParameters);
	if (!LobbyHero)
	{
		return true;
	}
	USkeletalMeshComponent* Body = LobbyHero->GetSkeletalMeshComponent();
	Body->SetSkeletalMesh(Mesh);
	Body->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Body->PlayAnimation(Idle, /*bLooping*/ true);
	for (int32 Index = 0; Index < Body->GetNumMaterials(); ++Index)
	{
		FLinearColor Current;
		const UMaterialInterface* Source = Body->GetMaterial(Index);
		if (Source && Source->GetVectorParameterValue(FMaterialParameterInfo(HeroPaintParameter), Current))
		{
			if (UMaterialInstanceDynamic* Paint = Body->CreateDynamicMaterialInstance(Index))
			{
				Paint->SetVectorParameterValue(HeroPaintParameter, HeroPaint);
			}
		}
	}
	if (Rifle)
	{
		UStaticMeshComponent* Weapon = NewObject<UStaticMeshComponent>(LobbyHero, TEXT("LobbyRifle"));
		Weapon->SetStaticMesh(Rifle);
		Weapon->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Weapon->SetupAttachment(Body, HeroHandSocket);
		Weapon->RegisterComponent();
	}
	return true;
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

	if (bLobbyScene)
	{
		// A slow figure-of-eight drift round the resting framing.
		LobbyTime += DeltaSeconds;
		const FVector Offset(0.f, FMath::Sin(LobbyTime * 0.21f) * LobbyDrift, FMath::Sin(LobbyTime * 0.42f) * LobbyDrift * 0.4f);
		const FRotator Turn(FMath::Sin(LobbyTime * 0.17f) * LobbySway * 0.4f, FMath::Sin(LobbyTime * 0.13f) * LobbySway, 0.f);
		BackdropCamera->SetActorLocationAndRotation(LobbyCameraRest.GetLocation() + LobbyCameraRest.GetRotation().RotateVector(Offset), LobbyCameraRest.Rotator() + Turn);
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
	const UIronveilSettings* Settings = GetDefault<UIronveilSettings>();
	const int32 Index = MainMenuWidget ? MainMenuWidget->GetSelectedMap() : INDEX_NONE;
	if (!Settings->PlayableMaps.IsValidIndex(Index))
	{
		IronveilTravel::OpenMatch(this);
		return;
	}
	const FIronveilPlayableMap& Map = Settings->PlayableMaps[Index];
	const EIronveilTeamMode Mode = MainMenuWidget->GetSelectedMode();
	// Co-op sets the bots against the players; the other modes fill the match with bots up to its size.
	const FString Options = Mode == EIronveilTeamMode::Coop
		? FString::Printf(TEXT("?Mode=%s?Bots=%d"), IronveilTeamMode::ToString(Mode), Map.CoopBots)
		: FString::Printf(TEXT("?Mode=%s?MatchSize=%d"), IronveilTeamMode::ToString(Mode), Map.MatchSize);
	UE_LOG(LogIronveil, Log, TEXT("Lobby: starting %s on %s."), *Options, *Map.Name);
	IronveilTravel::OpenMatchOn(this, Map.Map, Options);
}

void AFrontendHUD::HandleQuit()
{
	UKismetSystemLibrary::QuitGame(this, GetOwningPlayerController(), EQuitPreference::Quit, /*bIgnorePlatformRestrictions*/ false);
}
