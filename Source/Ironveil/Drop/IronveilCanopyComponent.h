#pragma once

#include "Components/StaticMeshComponent.h"
#include "CoreMinimal.h"
#include "IronveilCanopyComponent.generated.h"

/**
 * The canopy over a player, as this machine draws it: it fills from its middle outward, hangs from the shoulders and goes
 * over into its turns; after the landing it is let go, comes down beside the player and lies there a moment. Never on a
 * dedicated server.
 */
UCLASS(Transient)
class IRONVEIL_API UIronveilCanopyComponent : public UStaticMeshComponent
{
	GENERATED_BODY()

public:
	UIronveilCanopyComponent();

	/** On the player's shoulders, hidden until it opens. */
	void HangFrom(USceneComponent* Body);

	/** Its cells mint over the viewer's own side, and one of a few other colours over each other team. */
	void Open(float Yaw);

	/**
	 * Lets go of the player: it goes over and down on its lines, behind them but to one side of a view toward ViewYaw. The
	 * first moment on the ground is a dangerous one: nothing may come between the eyes and the way ahead. Nothing if it is
	 * not open.
	 */
	void Fold(float ViewYaw);

	/** Every frame while it shows: the way its wearer faces and moves. */
	void Follow(float DeltaSeconds, float Yaw, const FVector& Velocity);

	/** Into its turn (roll), and nose down with speed or up with the brakes (pitch). */
	FRotator GetLean() const { return FRotator(Pitch, 0.f, Roll); }

private:
	enum class EPhase : uint8
	{
		Away,
		Open,
		Down
	};

	/** Before the lines are out it is all in its bag (1); at 0 every cell is full. The cloth's material draws it. */
	void SetPacked(float Packed);
	void PutAway();
	/** Going over, lying and flattening. */
	void ComeDown();

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> Shoulders;

	EPhase Phase = EPhase::Away;
	/** Seconds in this phase. */
	float Age = 0.f;
	float LastYaw = 0.f;
	/** Coming down: how and where it hung when it was let go, and how and where it lies. */
	FTransform LetGo;
	FTransform Lying;
	/** Too far off for anyone to watch it lie. */
	bool bFarOff = false;
	/** Leaning into a turn, and nose down with speed or up with the brakes (degrees). */
	float Roll = 0.f;
	float Pitch = 0.f;
};
