#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "Drop/IronveilDropStage.h"
#include "Templates/FunctionFwd.h"
#include "IronveilDropAir.generated.h"

class UAudioComponent;
class UExponentialHeightFogComponent;
class UIronveilDropClouds;
class UPostProcessComponent;

/** The thin lines of air rushing by at one moment, as the eye sees them. */
struct FIronveilAirStreaks
{
	struct FLine
	{
		/** From the picture's middle, right and up, in halves of its height. */
		FVector2f From = FVector2f::ZeroVector;
		FVector2f To = FVector2f::ZeroVector;
		/** 0 to 1. */
		float Strength = 0.f;
	};
	TArray<FLine, TInlineAllocator<32>> Lines;
};

/**
 * The air a jumping player falls through, on their own machine only: from high up the land lies under an even, faint haze,
 * a layer of broken cloud hangs under the plane, the air streaks by at the picture's sides, the wind roars with the speed,
 * and the eye keeps the land as bright as it is, look up or down, until the feet are on it. Nothing of it is in the map;
 * the rest is gone by the time the ground is near.
 */
UCLASS(Transient)
class IRONVEIL_API UIronveilDropAir : public UActorComponent
{
	GENERATED_BODY()

public:
	/** Every frame from aboard the plane until the feet are down. Height: over what is straight below (cm); Plane: as high as it flies in the world, PlaneHeight: over the map's lowest ground. */
	void Update(float DeltaSeconds, EIronveilDropStage Stage, float Height, double Plane, float PlaneHeight, const FVector& Velocity, const FRotator& View);

	/** Every frame of the way aboard, by the opening's clock: the climb's haze, which Update takes back under the cloud. */
	void Climb(double Seconds);

	/** Down: the haze and the clouds are gone, the wind dies away. */
	void End();

	/** The streaks at this moment, for the HUD to draw; none but in a fast free fall. FieldOfView: as the camera has it (degrees); Aspect: the picture's width over its height. */
	FIronveilAirStreaks GetStreaks(const FRotator& View, float FieldOfView, float Aspect) const;

protected:
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	void ShowClouds(float DeltaSeconds, EIronveilDropStage Stage, double Plane, float PlaneHeight, const FVector& Velocity, const FRotator& View);
	void FindFog();
	/** Thin: how far the haze is the high air's; Thick: how far it is the climb's, up into the cloud. */
	void ShowHaze(float Thin, float Thick);
	void SetHaze(float Thin, float Thick);
	void ShowShadows(float Height);
	void SetShadows(float High);
	void HoldEye();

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
	TObjectPtr<UIronveilDropClouds> Clouds;

	UPROPERTY(Transient)
	TObjectPtr<UExponentialHeightFogComponent> Fog;

	UPROPERTY(Transient)
	TObjectPtr<UPostProcessComponent> Eye;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Wind;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Cloth;

	/** The map's own fog, given back at the end. */
	float FogDensity = 0.f;
	FLinearColor FogColor = FLinearColor::Black;
	float FogFrom = 0.f;
	float FogMost = 1.f;
	/** How far the haze has thinned to the high air's, thickened to the climb's, and how much of the farther shadows is on, 0 to 1. */
	float ShownThin = 0.f;
	float ShownThick = 0.f;
	float ShownHigh = 0.f;
	bool bLookedForFog = false;
	/** Asked for once each jump: without a sound device there is nothing to get. */
	bool bWindAsked = false;
	bool bClothAsked = false;
	float WindVolume = 0.f;
	float ClothVolume = 0.f;
	bool bStarted = false;
	/** Seconds since the jump. */
	float FallingFor = 0.f;
	/** The motes the streaks are drawn from, standing still in a box of air laid over and over round the eye (0 to 1 each way), and how far the eye has gone through it. */
	TArray<FVector3f> Motes;
	FVector3f Gone = FVector3f::ZeroVector;
	FVector3f Rush = FVector3f::ZeroVector;
};
