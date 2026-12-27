#pragma once

#include "Components/SkeletalMeshComponent.h"
#include "CoreMinimal.h"
#include "IronveilPackComponent.generated.h"

/**
 * The parachute's pack and harness on a player's body, moved by the body's own bones: closed until the canopy is out,
 * then empty with its flaps hanging. Once they have landed it slips off their shoulders, drops behind them and lies there
 * flat, until nobody looks at it or it has sunk into the grass. Never on a dedicated server.
 */
UCLASS(Transient)
class IRONVEIL_API UIronveilPackComponent : public USkeletalMeshComponent
{
	GENERATED_BODY()

public:
	UIronveilPackComponent();

	/** Puts it on: closed, or with the canopy out of it. */
	void Wear(USkeletalMeshComponent& Body, bool bCanopyOut);
	/** Lets it go from Body, which moves at Velocity. */
	void SlipOff(const USkeletalMeshComponent& Body, const FVector& Velocity);
	bool IsWorn() const { return Phase == EPhase::Worn; }
	/** Taken off and out of sight for good. */
	bool IsAway() const { return Phase == EPhase::Away; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	enum class EPhase : uint8
	{
		Away,
		Worn,
		Falling,
		Lying
	};

	void PutAway();
	/** The ground it will come down on at its Speed and the way that faces, slowed before a wall; false if there is none near. */
	bool FindLandingPlace();
	/** Puts the mesh where its middle is now, turned by its share of the way to lying flat. */
	void Place(float Share, float Sunk);

	/** Both read when it is first put on: none is waited for in the air. */
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMesh> Closed;
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMesh> Opened;

	EPhase Phase = EPhase::Away;
	/** Seconds in this phase. */
	float Age = 0.f;
	/** Its middle, the bone that carries the container: in the mesh at rest, in the world, and how it moves. */
	FVector MiddleAtRest = FVector::ZeroVector;
	FVector Middle = FVector::ZeroVector;
	FVector Speed = FVector::ZeroVector;
	FQuat Released = FQuat::Identity;
	FQuat Flat = FQuat::Identity;
	double GroundZ = 0.0;
};
