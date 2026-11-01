#include "World/TrainingTarget.h"

#include "Combat/HealthComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IronveilGameplayTags.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Engine/CollisionProfile.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

namespace
{
	const FLinearColor TargetColor(0.9f, 0.55f, 0.1f);
	const FLinearColor HitFlashColor(1.f, 1.f, 1.f);
	constexpr float HitFlashDuration = 0.08f;
	constexpr float KnockedDownPitch = -80.f;

	UStaticMeshComponent* CreatePart(AActor* Owner, FName Name, USceneComponent* Parent, UStaticMesh* Mesh, const FVector& Location, const FVector& Scale)
	{
		UStaticMeshComponent* Part = Owner->CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Part->SetupAttachment(Parent);
		Part->SetStaticMesh(Mesh);
		Part->SetRelativeLocation(Location);
		Part->SetRelativeScale3D(Scale);
		Part->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		return Part;
	}
}

ATrainingTarget::ATrainingTarget()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	Pivot = CreateDefaultSubobject<USceneComponent>(TEXT("Pivot"));
	Pivot->SetupAttachment(GetRootComponent());

	PostMesh = CreatePart(this, TEXT("PostMesh"), Pivot, IronveilPlaceholderArt::Cylinder(), FVector(0.f, 0.f, 60.f), FVector(0.1f, 0.1f, 1.2f));
	TorsoMesh = CreatePart(this, TEXT("TorsoMesh"), Pivot, IronveilPlaceholderArt::Cube(), FVector(0.f, 0.f, 150.f), FVector(0.12f, 0.5f, 0.6f));
	HeadMesh = CreatePart(this, TEXT("HeadMesh"), Pivot, IronveilPlaceholderArt::Sphere(), FVector(0.f, 0.f, 200.f), FVector(0.3f));

	PostMesh->ComponentTags.Add(FGameplayTag(IronveilTags::HitZone_Limb).GetTagName());
	TorsoMesh->ComponentTags.Add(FGameplayTag(IronveilTags::HitZone_Body).GetTagName());
	HeadMesh->ComponentTags.Add(FGameplayTag(IronveilTags::HitZone_Head).GetTagName());

	Health = CreateDefaultSubobject<UHealthComponent>(TEXT("Health"));
}

void ATrainingTarget::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ATrainingTarget, bKnockedDown);
}

void ATrainingTarget::BeginPlay()
{
	Super::BeginPlay();

	Health->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
	Health->OnDeath.AddUObject(this, &ThisClass::HandleDeath);
	RestoreColor();
}

void ATrainingTarget::HandleDamaged(const FDamageResult& Result)
{
	// Phase 2: a replicated hit counter would let every client flash, not just the server's view.
	if (GetNetMode() == NM_DedicatedServer || Result.bKilled)
	{
		return;
	}

	IronveilPlaceholderArt::Tint(TorsoMesh, HitFlashColor);
	IronveilPlaceholderArt::Tint(HeadMesh, HitFlashColor);
	GetWorldTimerManager().SetTimer(FlashTimer, this, &ThisClass::RestoreColor, HitFlashDuration, false);
}

void ATrainingTarget::HandleDeath(const FDamageResult& KillingBlow)
{
	bKnockedDown = true;
	ApplyPose();
	GetWorldTimerManager().SetTimer(ResetTimer, this, &ThisClass::StandUp, FMath::Max(ResetDelay, 0.01f), false);
}

void ATrainingTarget::StandUp()
{
	Health->ResetHealth();
	bKnockedDown = false;
	ApplyPose();
}

void ATrainingTarget::OnRep_KnockedDown()
{
	ApplyPose();
}

void ATrainingTarget::ApplyPose()
{
	Pivot->SetRelativeRotation(FRotator(bKnockedDown ? KnockedDownPitch : 0.f, 0.f, 0.f));

	const ECollisionEnabled::Type Collision = bKnockedDown ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics;
	PostMesh->SetCollisionEnabled(Collision);
	TorsoMesh->SetCollisionEnabled(Collision);
	HeadMesh->SetCollisionEnabled(Collision);

	RestoreColor();
}

void ATrainingTarget::RestoreColor()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	const FLinearColor Color = bKnockedDown ? TargetColor * 0.4f : TargetColor;
	IronveilPlaceholderArt::Tint(PostMesh, FLinearColor(0.15f, 0.15f, 0.15f));
	IronveilPlaceholderArt::Tint(TorsoMesh, Color);
	IronveilPlaceholderArt::Tint(HeadMesh, Color);
}
