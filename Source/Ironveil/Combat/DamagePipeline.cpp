#include "Combat/DamagePipeline.h"

#include "Combat/CombatFeedback.h"
#include "Combat/HealthComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Core/IronveilLog.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameModes/IronveilGameMode.h"

FDamageResult UDamagePipeline::ApplyDamage(AActor* Target, const FDamageSpec& Spec)
{
	FDamageResult Result;
	Result.Spec = Spec;
	Result.Target = Target;

	if (!IsValid(Target) || !Target->HasAuthority())
	{
		return Result;
	}

	UHealthComponent* Health = Target->FindComponentByClass<UHealthComponent>();
	if (!Health || !Health->IsAlive())
	{
		return Result;
	}
	Result.HealthRemaining = Health->GetHealth();

	// Game rules decide who may damage whom (friendly fire, pre-match immunity, ...).
	if (const AIronveilGameMode* GameMode = Target->GetWorld()->GetAuthGameMode<AIronveilGameMode>())
	{
		if (!GameMode->CanDamage(Spec, Target))
		{
			return Result;
		}
	}

	// Target-side modifiers (armour, damage-type resistances) slot in here and adjust FinalAmount.
	const float FinalAmount = Spec.Amount;

	Result = Health->ApplyResolvedDamage(Spec, FinalAmount);
	if (Result.WasApplied())
	{
		// The net mode shows that damage only ever resolves on the server (or in standalone).
		UE_LOG(LogIronveil, Verbose, TEXT("Damage on %s: %s took %.1f from %s, %.1f left."),
			*ToString(Target->GetNetMode()), *GetNameSafe(Target), Result.AppliedAmount,
			*GetNameSafe(Spec.Instigator.Get()), Result.HealthRemaining);
		NotifyFeedback(Result, Target);
	}
	return Result;
}

FGameplayTag UDamagePipeline::ResolveHitZone(const FHitResult& Hit)
{
	if (const UPrimitiveComponent* Component = Hit.GetComponent())
	{
		for (const FName& ComponentTag : Component->ComponentTags)
		{
			const FGameplayTag Zone = FGameplayTag::RequestGameplayTag(ComponentTag, /*ErrorIfNotFound*/ false);
			if (Zone.IsValid() && Zone.MatchesTag(IronveilTags::HitZone))
			{
				return Zone;
			}
		}
	}
	return IronveilTags::HitZone_Body;
}

void UDamagePipeline::NotifyFeedback(const FDamageResult& Result, const AActor* Target)
{
	if (ICombatFeedbackReceiver* Attacker = Cast<ICombatFeedbackReceiver>(Result.Spec.Instigator.Get()))
	{
		Attacker->ReceiveHitConfirmed(Result);
	}

	const APawn* VictimPawn = Cast<APawn>(Target);
	if (ICombatFeedbackReceiver* Victim = VictimPawn ? Cast<ICombatFeedbackReceiver>(VictimPawn->GetController()) : nullptr)
	{
		Victim->ReceiveDamageTaken(Result);
	}
}
