#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "Drop/IronveilDropStage.h"
#include "Templates/FunctionFwd.h"
#include "IronveilDropAir.generated.h"

class UAudioComponent;
class UExponentialHeightFogComponent;

/**
 * The air a jumping player falls through, on their own machine only: from high up the land lies under a faint haze, thin
 * cloud streams past the screen once on the way down, and the wind roars with the speed. Nothing of it is in the map; all
 * of it is gone by the time the ground is near.
 */
UCLASS(Transient)
class IRONVEIL_API UIronveilDropAir : public UActorComponent
{
	GENERATED_BODY()

public:
	/** The cloud over the screen's edges, for the HUD to draw: how thick (0 to 1), and how far it has streamed by. */
	struct FCloud
	{
		float Edge = 0.f;
		FVector2f Drift = FVector2f::ZeroVector;
	};

	/** Every frame from aboard the plane until the feet are down. Height: over the map's lowest ground (cm); PlaneHeight: where the jump began. */
	void Update(float DeltaSeconds, EIronveilDropStage Stage, float Height, float PlaneHeight, const FVector& Velocity, const FRotator& View);

	/** Down: the haze and the cloud are gone, the wind dies away. */
	void End();

	const FCloud& GetCloud() const { return Cloud; }

protected:
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	void ShowHaze(float Height);
	void SetHigh(float High);

	/** A graphics setting that is another one high up, and the player's own again further down. */
	struct FHighSetting
	{
		void Show(const TCHAR* Name, float High, TFunctionRef<float(float)> AtTop);

	private:
		float Own = 0.f;
		float Shown = 0.f;
		bool bChanged = false;
	};
	FHighSetting ShadowReach;
	FHighSetting SmallCasters;

	void PlayWind(float DeltaSeconds, EIronveilDropStage Stage, float Speed);
	UAudioComponent* MakeLoop(const TCHAR* Sound);

	UPROPERTY(Transient)
	TObjectPtr<UExponentialHeightFogComponent> Fog;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Wind;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Cloth;

	/** The map's own fog, given back at the end. */
	float FogDensity = 0.f;
	float FogStart = 0.f;
	FLinearColor FogColor = FLinearColor::Black;
	/** How much of the high air's clearer haze is on, 0 to 1. */
	float ShownHigh = 0.f;
	float ShownDensity = 0.f;
	bool bLookedForFog = false;
	/** Asked for once each jump: without a sound device there is nothing to get. */
	bool bWindAsked = false;
	bool bClothAsked = false;
	float WindVolume = 0.f;
	float ClothVolume = 0.f;
	FRotator LastView = FRotator::ZeroRotator;
	bool bStarted = false;
	FCloud Cloud;
};
