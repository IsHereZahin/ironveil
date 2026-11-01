#include "Combat/HealthComponent.h"

#include "GameFramework/Actor.h"
#include "Net/UnrealNetwork.h"

UHealthComponent::UHealthComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	bWantsInitializeComponent = true;
	SetIsReplicatedByDefault(true);
}

void UHealthComponent::InitializeComponent()
{
	Super::InitializeComponent();

	// MaxHealth may be overridden per Blueprint subclass, so full health is set here rather than in the constructor.
	Health = MaxHealth;
	bIsDead = false;
}

void UHealthComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UHealthComponent, Health);
	DOREPLIFETIME(UHealthComponent, bIsDead);
}

FDamageResult UHealthComponent::ApplyResolvedDamage(const FDamageSpec& Spec, float Amount)
{
	FDamageResult Result;
	Result.Spec = Spec;
	Result.Target = GetOwner();
	Result.HealthRemaining = Health;

	if (!HasOwnerAuthority() || bIsDead || Amount <= 0.f)
	{
		return Result;
	}

	const float OldHealth = Health;
	SetHealth(FMath::Max(Health - Amount, 0.f));

	Result.AppliedAmount = OldHealth - Health;
	Result.HealthRemaining = Health;
	Result.bKilled = Health <= 0.f;

	// Set before broadcasting so listeners of either event already see the dead state.
	bIsDead = Result.bKilled;

	OnDamaged.Broadcast(Result);
	if (Result.bKilled)
	{
		OnDeath.Broadcast(Result);
		OnDeathStateChanged.Broadcast(this, true);
	}
	return Result;
}

float UHealthComponent::Heal(float Amount)
{
	if (!HasOwnerAuthority() || bIsDead || Amount <= 0.f)
	{
		return 0.f;
	}

	const float OldHealth = Health;
	SetHealth(FMath::Min(Health + Amount, MaxHealth));
	return Health - OldHealth;
}

void UHealthComponent::ResetHealth()
{
	if (!HasOwnerAuthority())
	{
		return;
	}

	const bool bWasDead = bIsDead;
	bIsDead = false;
	SetHealth(MaxHealth);
	if (bWasDead)
	{
		OnDeathStateChanged.Broadcast(this, false);
	}
}

bool UHealthComponent::HasOwnerAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner && Owner->HasAuthority();
}

void UHealthComponent::SetHealth(float NewHealth)
{
	const float OldHealth = Health;
	Health = NewHealth;
	if (!FMath::IsNearlyEqual(OldHealth, Health))
	{
		OnHealthChanged.Broadcast(this, OldHealth, Health);
	}
}

void UHealthComponent::OnRep_Health(float OldHealth)
{
	OnHealthChanged.Broadcast(this, OldHealth, Health);
}

void UHealthComponent::OnRep_IsDead()
{
	OnDeathStateChanged.Broadcast(this, bIsDead);
}
