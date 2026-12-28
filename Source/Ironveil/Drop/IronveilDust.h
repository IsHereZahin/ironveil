#pragma once

#include "CoreMinimal.h"
#include "Engine/TimerHandle.h"
#include "Subsystems/WorldSubsystem.h"
#include "IronveilDust.generated.h"

class UStaticMesh;
class UStaticMeshComponent;

/** Dust and smoke that a landing body or a wheel throws up: one cheap mesh for each puff, gone by itself. */
namespace IronveilDust
{
	struct FPuff
	{
		/** On the ground, where it is thrown up (world cm), and the way and speed it is carried off (cm/s). */
		FVector Where = FVector::ZeroVector;
		FVector Drift = FVector::ZeroVector;
		/** How wide it has grown at the end (cm), and how long it lasts. */
		float Size = 150.f;
		float Seconds = 0.5f;
		/** The way the one who throws it up faces: a heap comes up to the left and one to the right of it. Nothing: any way. */
		FVector Facing = FVector::ZeroVector;
		/** Its colour off open ground, off whatever is built, where there is no earth, and off tarmac and concrete, which are as pale as that themselves. */
		FLinearColor Color = FLinearColor(0.32f, 0.27f, 0.2f);
		FLinearColor HardColor = FLinearColor(0.43f, 0.38f, 0.32f);
		FLinearColor PavedColor = FLinearColor(0.62f, 0.58f, 0.52f);
		/** How far the second leans to the hue of what it is thrown up from, 0 to 1: a red roof's dust is not a wall's. */
		float GroundHue = 0.f;
		/** How much of what lies behind it hides at its thickest, 0 to 1; and off tarmac and concrete. */
		float Thickness = 0.5f;
		float PavedThickness = 0.5f;
	};

	/** Shown on this machine only; nothing on a dedicated server. */
	IRONVEIL_API void Throw(UWorld& World, const FPuff& Puff);

	/** Draws a puff that cannot be seen at Where, near the viewer: the first real one then waits for no shader. */
	IRONVEIL_API void Rehearse(UWorld& World, const FVector& Where);
}

/**
 * This machine's puffs, kept and thrown again: a mesh of a few cards each, one draw while it shows and none at rest. Its
 * material (IronveilDustModel, M_DropDust) does all the moving from the numbers a puff is given once, so nothing here ticks.
 * There is none on a dedicated server.
 */
UCLASS()
class IRONVEIL_API UIronveilDustPool : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** What the material reads of a puff, by its place in the custom primitive data. */
	enum class EData : uint8
	{
		/** The world's time it was thrown at, and how long it lasts (seconds). */
		Start,
		Seconds,
		/** Three numbers each: the way it is carried off (cm/s), and its colour. */
		Drift,
		Color = Drift + 3,
		Thickness = Color + 3
	};

	void Throw(const IronveilDust::FPuff& Puff);
	void Rehearse(const FVector& Where);

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

protected:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	UStaticMeshComponent* MakeCloud();
	/** A cloud for the next puff: one at rest, a new one, or with the limit reached the one that ends first. */
	int32 Take();
	/** Hides what is over, and comes back when the next one is. */
	void RestFinished();

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> Mesh;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Clouds;

	/** Of each cloud: the world's time its puff ends at. */
	TArray<double> Ends;
	FTimerHandle RestTimer;
};
