#include "Characters/LobbyHero.h"

#include "AnimationRuntime.h"
#include "Animation/AnimSequence.h"
#include "Characters/ContactShade.h"
#include "Characters/OwnLook.h"
#include "Characters/UniformPaint.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IronveilLog.h"
#include "Definitions/IronveilStarterDefinitions.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Weapons/WeaponDefinition.h"

namespace
{
	const TCHAR* LobbyBodyMeshPath = TEXT("/Game/Characters/Rigger/SKM_Rigger.SKM_Rigger");
	const TCHAR* LobbyIdlePath = TEXT("/Game/Characters/Mannequins/Anims/Unarmed/MM_Idle.MM_Idle");
	/** The spar emote: the unarmed combo, one clip after another. */
	const TCHAR* LobbySparPaths[] = {
		TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_Attack_01.MM_Attack_01"),
		TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_Attack_02.MM_Attack_02"),
		TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_Attack_03.MM_Attack_03"),
	};

	/** The body faces its own +Y: turned a quarter, it faces the way the actor points. */
	constexpr float LobbyBodyYawOffset = -90.f;

	/** Half a turn either way: the front, both sides and the back, never round and round. */
	constexpr float LobbyMaxTurnDegrees = 180.f;
	/** How quickly the shown turn catches up with the finger (higher is tighter), and eases home. */
	constexpr float LobbyTurnFollowSpeed = 16.f;
	constexpr float LobbyTurnReturnSpeed = 5.f;
	/** A fling loses most of its speed in about half a second; below this it stops. */
	constexpr float LobbyFlingDecayPerSecond = 3.5f;
	constexpr float LobbyMinFlingSpeed = 4.f;

	/** The box a tap must land in to count as on the hero, round its feet (cm). */
	constexpr float LobbyHitHalfWidth = 42.f;
	constexpr float LobbyHitHeight = 186.f;
	constexpr float LobbyChestHeight = 128.f;
}

ALobbyHero::ALobbyHero()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Spot")));

	Body = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(GetRootComponent());
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetRelativeRotation(FRotator(0.f, LobbyBodyYawOffset, 0.f));

	Rifle = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Rifle"));
	Rifle->SetupAttachment(Body);
	Rifle->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	ContactShade = CreateDefaultSubobject<UContactShadeComponent>(TEXT("ContactShade"));
	ContactShade->SetupAttachment(GetRootComponent());
}

bool ALobbyHero::SetUp()
{
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, LobbyBodyMeshPath);
	UAnimSequence* Idle = LoadObject<UAnimSequence>(nullptr, LobbyIdlePath);
	if (!Mesh || !Idle)
	{
		UE_LOG(LogIronveil, Warning, TEXT("Lobby: the hero's body or idle is missing; the stage stays empty."));
		return false;
	}
	Body->SetSkeletalMesh(Mesh);
	ContactShade->LieUnder(Body);
	// Seen close on the stage, so always in full detail, also where phones draw the match's players coarser
	// (r.SkeletalMeshLODBias in Config/Android/AndroidScalability.ini). The first LOD is 1 here.
	Body->SetForcedLOD(1);
	Body->SetAnimInstanceClass(ULobbyHeroAnimInstance::StaticClass());
	TArray<UAnimSequence*> Spar;
	for (const TCHAR* Path : LobbySparPaths)
	{
		Spar.Add(LoadObject<UAnimSequence>(nullptr, Path));
	}
	SparClipCount = Spar.FilterByPredicate([](const UAnimSequence* Clip) { return Clip != nullptr; }).Num();
	if (ULobbyHeroAnimInstance* Animation = Cast<ULobbyHeroAnimInstance>(Body->GetAnimInstance()))
	{
		Animation->SetClips(Idle, Spar);
	}

	const int32 HeadIndex = Body->GetMaterialIndex(FOwnLook::HeadSlot);
	for (int32 Index = 0; Index < Body->GetNumMaterials(); ++Index)
	{
		if (Index == HeadIndex)
		{
			// Its dyed part is the hair, which stays as painted.
			continue;
		}
		FLinearColor Current;
		const UMaterialInterface* Source = Body->GetMaterial(Index);
		if (Source && Source->GetVectorParameterValue(FMaterialParameterInfo(UniformPaint::Tint), Current))
		{
			if (UMaterialInstanceDynamic* Paint = Body->CreateDynamicMaterialInstance(Index))
			{
				Paint->SetVectorParameterValue(UniformPaint::Tint, UniformPaint::Own);
			}
		}
	}

	// The rifle slung across the back, exactly where a player carries it in a match.
	const FWeaponPresentation& Presentation = GetDefault<UWeaponDef_AssaultRifle>()->Presentation;
	UStaticMesh* RifleMesh = Presentation.WorldMesh.LoadSynchronous();
	const int32 CarryBoneIndex = Mesh->GetRefSkeleton().FindBoneIndex(Presentation.CarryBone);
	if (RifleMesh && CarryBoneIndex != INDEX_NONE)
	{
		const FTransform BoneAtRest = FAnimationRuntime::GetComponentSpaceTransformRefPose(Mesh->GetRefSkeleton(), CarryBoneIndex);
		const FTransform Spot = Presentation.CarryTransform.GetRelativeTransform(BoneAtRest);
		Rifle->SetStaticMesh(RifleMesh);
		Rifle->AttachToComponent(Body, FAttachmentTransformRules::SnapToTargetNotIncludingScale, Presentation.CarryBone);
		Rifle->SetRelativeLocationAndRotation(Spot.GetLocation(), Spot.GetRotation());
		Rifle->SetRelativeScale3D(FVector(Presentation.WorldMeshScale));
	}
	else
	{
		Rifle->SetVisibility(false);
	}
	return true;
}

void ALobbyHero::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bReturning)
	{
		Turn = FMath::FInterpTo(Turn, 0.f, DeltaSeconds, LobbyTurnReturnSpeed);
		TargetTurn = Turn;
		bReturning = !FMath::IsNearlyZero(Turn, 0.2f);
	}
	else
	{
		if (FlingSpeed != 0.f)
		{
			TargetTurn += FlingSpeed * DeltaSeconds;
			FlingSpeed *= FMath::Exp(-LobbyFlingDecayPerSecond * DeltaSeconds);
			FlingSpeed = FMath::Abs(FlingSpeed) < LobbyMinFlingSpeed ? 0.f : FlingSpeed;
		}
		if (FMath::Abs(TargetTurn) > LobbyMaxTurnDegrees)
		{
			// A fling into the limit stops there, as if the hero had planted their feet.
			TargetTurn = FMath::Clamp(TargetTurn, -LobbyMaxTurnDegrees, LobbyMaxTurnDegrees);
			FlingSpeed = 0.f;
		}
		Turn = FMath::FInterpTo(Turn, TargetTurn, DeltaSeconds, LobbyTurnFollowSpeed);
	}
	ApplyTurn();
}

void ALobbyHero::ApplyTurn()
{
	Body->SetRelativeRotation(FRotator(0.f, LobbyBodyYawOffset + Turn, 0.f));
}

void ALobbyHero::AddTurn(float Degrees)
{
	bReturning = false;
	FlingSpeed = 0.f;
	TargetTurn = FMath::Clamp(TargetTurn + Degrees, -LobbyMaxTurnDegrees, LobbyMaxTurnDegrees);
}

void ALobbyHero::ReleaseTurn(float DegreesPerSecond)
{
	bReturning = false;
	FlingSpeed = DegreesPerSecond;
}

void ALobbyHero::FaceFront()
{
	FlingSpeed = 0.f;
	bReturning = true;
}

bool ALobbyHero::PlayEmote(ELobbyEmote Emote)
{
	ULobbyHeroAnimInstance* Animation = Cast<ULobbyHeroAnimInstance>(Body->GetAnimInstance());
	return Animation && Animation->PlayEmote(Emote);
}

bool ALobbyHero::IsEmoting() const
{
	const ULobbyHeroAnimInstance* Animation = Cast<ULobbyHeroAnimInstance>(Body->GetAnimInstance());
	return Animation && Animation->IsPlayingEmote();
}

bool ALobbyHero::CanEmote(ELobbyEmote Emote) const
{
	return Body->GetAnimInstance() && ULobbyHeroAnimInstance::IsAvailable(Emote, SparClipCount);
}

bool ALobbyHero::IsUnderScreenPoint(const APlayerController& Viewer, const FVector2D& ScreenPosition) const
{
	// The corners of a box standing round the feet, on screen: the hero's outline at any turn, a little generous.
	const FVector Feet = GetActorLocation();
	FBox2D OnScreen(ForceInit);
	for (int32 Corner = 0; Corner < 8; ++Corner)
	{
		const FVector Point = Feet + FVector(Corner & 1 ? LobbyHitHalfWidth : -LobbyHitHalfWidth, Corner & 2 ? LobbyHitHalfWidth : -LobbyHitHalfWidth, Corner & 4 ? LobbyHitHeight : 0.f);
		FVector2D Projected;
		if (!Viewer.ProjectWorldLocationToScreen(Point, Projected, /*bPlayerViewportRelative*/ true))
		{
			return false;
		}
		OnScreen += Projected;
	}
	return OnScreen.IsInside(ScreenPosition);
}

FVector ALobbyHero::GetChestLocation() const
{
	return GetActorLocation() + FVector(0.f, 0.f, LobbyChestHeight);
}
