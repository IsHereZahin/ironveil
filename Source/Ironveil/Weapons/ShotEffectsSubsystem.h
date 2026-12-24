#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ShotEffectsSubsystem.generated.h"

class AWeaponImpact;
class AWeaponShellCasing;
class AWeaponTracer;
enum class EWeaponImpactKind : uint8;
struct FCaseThrow;
struct FHitResult;

/**
 * This machine's tracers, impacts and spent cases, kept and shown again: spawning them for every shot made thirty actors
 * a second for one rifle, and left hundreds waiting for the garbage collector in every fight. An actor whose effect is
 * over is taken first; only with none free and the limit reached is the oldest one taken back while it still shows.
 *
 * Cosmetic and local, so nothing here is replicated and no gameplay reads it. There is none on a dedicated server, and
 * it goes with its world, actors included.
 */
UCLASS()
class IRONVEIL_API UShotEffectsSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void ShowTracer(const FVector& Start, const FVector& End);
	void ShowImpact(const FHitResult& Hit, EWeaponImpactKind Kind);
	void ThrowCase(const FCaseThrow& Throw);

	/** Logs how many of each were shown and how many actors were spawned for them since the last call ('ironveil.ShotEffects'). */
	void ReportCounts();

protected:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	struct FCount
	{
		int32 Shown = 0;
		int32 Spawned = 0;
	};

	/** An actor for the next effect, moved to the end of Kept, which runs from the longest ago shown to the latest. */
	template <typename ActorT>
	ActorT* Take(TArray<TObjectPtr<ActorT>>& Kept, int32 Limit, FCount& Count);

	UPROPERTY(Transient)
	TArray<TObjectPtr<AWeaponTracer>> Tracers;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AWeaponImpact>> Impacts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AWeaponShellCasing>> Cases;

	FCount TracerCount;
	FCount ImpactCount;
	FCount CaseCount;
};
