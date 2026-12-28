#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "LagCompensation.generated.h"

class UPrimitiveComponent;

/**
 * Server-side history of one character's position, so a remote player's shot can be checked against where targets
 * were on that player's screen instead of where they are now (see FLagCompensationScope).
 */
UCLASS(ClassGroup = (Combat))
class IRONVEIL_API ULagCompensationComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	ULagCompensationComponent();

	/** The query-only components shots hit. They are the only thing a rewind moves. */
	void SetHitboxes(const TArray<UPrimitiveComponent*>& InHitboxes);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	friend struct FLagCompensationScope;

	/** One hitbox at one moment: its whole transform, so stance changes (crouching) rewind too, and a capsule's radius and half height, which is slimmer lying down. */
	struct FHitboxState
	{
		FTransform Transform;
		FVector2f CapsuleSize = FVector2f::ZeroVector;
	};

	struct FSample
	{
		double Time = 0.0;
		TArray<FHitboxState> Hitboxes;
	};

	static FVector2f GetCapsuleSize(const UPrimitiveComponent* Hitbox);
	static void SetCapsuleSize(UPrimitiveComponent& Hitbox, const FVector2f& Size);

	/** The hitboxes in world space at a past server time, interpolated between samples and clamped to the history kept. */
	bool GetHitboxesAt(double ServerTime, TArray<FHitboxState>& OutStates) const;
	void MoveHitboxesTo(const TArray<FHitboxState>& WorldStates);
	void RestoreHitboxes();

	TArray<TWeakObjectPtr<UPrimitiveComponent>> Hitboxes;

	/** Relative to what they are attached to, to restore after a rewind. */
	TArray<FHitboxState> SavedStates;

	/** Oldest first. */
	TArray<FSample> History;
};

/** Server: keeps track of the lag-compensated characters in a world. */
UCLASS()
class IRONVEIL_API UIronveilLagCompensationSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void Register(ULagCompensationComponent* Component);
	void Unregister(ULagCompensationComponent* Component);

	const TArray<TWeakObjectPtr<ULagCompensationComponent>>& GetComponents() const { return Components; }

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	TArray<TWeakObjectPtr<ULagCompensationComponent>> Components;
};

/**
 * Server: while this object exists, every lag-compensated character except the shooter has its hitboxes where it was
 * at RewindToTime (world time seconds). They move back when it is destroyed, even if the code using it returns early.
 */
struct IRONVEIL_API FLagCompensationScope : public FNoncopyable
{
	FLagCompensationScope(const UWorld* World, double RewindToTime, const AActor* Shooter);
	~FLagCompensationScope();

private:
	TArray<TWeakObjectPtr<ULagCompensationComponent>> Rewound;
};
