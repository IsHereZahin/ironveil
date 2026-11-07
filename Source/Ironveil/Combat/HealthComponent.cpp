#include "Combat/HealthComponent.h"

#include "GameFramework/Actor.h"
#include "Net/UnrealNetwork.h"

UHealthComponent::UHealthComponent()
{
	// Ticks only while knocked down, on the server, to bleed.
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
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
	DOREPLIFETIME(UHealthComponent, bKnockedDown);
	DOREPLIFETIME(UHealthComponent, KnockHealth);
	DOREPLIFETIME(UHealthComponent, bBleedPaused);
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

	// Knocked down: the damage comes off the knock health, and an empty one is the end (finished off).
	if (bKnockedDown)
	{
		const float OldKnock = KnockHealth;
		KnockHealth = FMath::Max(KnockHealth - Amount, 0.f);
		if (KnockHealth <= 0.f)
		{
			return Kill(Spec, OldKnock);
		}
		Result.AppliedAmount = OldKnock - KnockHealth;
		Result.HealthRemaining = 0.f;
		OnDamaged.Broadcast(Result);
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

FDamageResult UHealthComponent::ApplyKnockdown(const FDamageSpec& Spec)
{
	FDamageResult Result;
	Result.Spec = Spec;
	Result.Target = GetOwner();
	if (!HasOwnerAuthority() || bIsDead || bKnockedDown)
	{
		return Result;
	}
	Result.AppliedAmount = Health;
	KnockedBy = Spec;
	KnockHealth = KnockHealthMax;
	bBleedPaused = false;
	SetHealth(0.f);
	SetKnockedDown(true);
	OnDamaged.Broadcast(Result);
	return Result;
}

void UHealthComponent::Revive(float NewHealth)
{
	if (!HasOwnerAuthority() || bIsDead || !bKnockedDown)
	{
		return;
	}
	KnockHealth = 0.f;
	bBleedPaused = false;
	SetHealth(FMath::Clamp(NewHealth, 1.f, MaxHealth));
	SetKnockedDown(false);
}

void UHealthComponent::SetBleedPaused(bool bPaused)
{
	if (HasOwnerAuthority() && bKnockedDown)
	{
		bBleedPaused = bPaused;
	}
}

void UHealthComponent::FinishKnockedDown()
{
	if (HasOwnerAuthority() && bKnockedDown && !bIsDead)
	{
		Kill(KnockedBy, KnockHealth);
	}
}

void UHealthComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!HasOwnerAuthority() || !bKnockedDown || bIsDead || bBleedPaused)
	{
		return;
	}
	KnockHealth = FMath::Max(KnockHealth - BleedPerSecond * DeltaTime, 0.f);
	if (KnockHealth <= 0.f)
	{
		// Bled out: the one who knocked them down gets the elimination.
		Kill(KnockedBy, 0.f);
	}
}

FDamageResult UHealthComponent::Kill(const FDamageSpec& Spec, float Amount)
{
	FDamageResult Result;
	Result.Spec = Spec;
	Result.Target = GetOwner();
	Result.AppliedAmount = Amount;
	Result.HealthRemaining = 0.f;
	Result.bKilled = true;
	KnockHealth = 0.f;
	SetHealth(0.f);
	// Dead before the knock-down flag clears, so nobody reads the end of the knock-down as getting back up.
	bIsDead = true;
	SetKnockedDown(false);
	OnDamaged.Broadcast(Result);
	OnDeath.Broadcast(Result);
	OnDeathStateChanged.Broadcast(this, true);
	return Result;
}

void UHealthComponent::SetKnockedDown(bool bNewKnockedDown)
{
	if (bKnockedDown == bNewKnockedDown)
	{
		return;
	}
	bKnockedDown = bNewKnockedDown;
	SetComponentTickEnabled(bKnockedDown);
	OnKnockedDownChanged.Broadcast(this, bKnockedDown);
}

void UHealthComponent::OnRep_KnockedDown()
{
	OnKnockedDownChanged.Broadcast(this, bKnockedDown);
}

float UHealthComponent::Heal(float Amount)
{
	if (!HasOwnerAuthority() || bIsDead || bKnockedDown || Amount <= 0.f)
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
