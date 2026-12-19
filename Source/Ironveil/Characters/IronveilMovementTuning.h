#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "IronveilMovementTuning.generated.h"

/**
 * How every character moves: speeds, acceleration, friction and the jump (Project Settings > Game > Ironveil Movement,
 * stored in DefaultGame.ini). UIronveilCharacterMovementComponent's constructor applies them, so a value can be tried
 * for one run without a rebuild, e.g. -ini:Game:[/Script/Ironveil.IronveilMovementTuning]:SprintSpeed=720
 * The owner and the server read the same file, so the owner's prediction and the server's replay agree.
 */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "Ironveil Movement"))
class IRONVEIL_API UIronveilMovementTuning : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(config, EditAnywhere, Category = "Speed", meta = (ClampMin = "0.0", Units = "cm/s"))
	float RunSpeed = 500.f;

	UPROPERTY(config, EditAnywhere, Category = "Speed", meta = (ClampMin = "0.0", Units = "cm/s"))
	float SprintSpeed = 680.f;

	UPROPERTY(config, EditAnywhere, Category = "Speed", meta = (ClampMin = "0.0", Units = "cm/s"))
	float AimWalkSpeed = 300.f;

	UPROPERTY(config, EditAnywhere, Category = "Speed", meta = (ClampMin = "0.0", Units = "cm/s"))
	float CrouchSpeed = 250.f;

	/** Crawling, whether aiming or not. */
	UPROPERTY(config, EditAnywhere, Category = "Speed", meta = (ClampMin = "0.0", Units = "cm/s"))
	float ProneSpeed = 100.f;

	/** Starting, turning and every stance but prone: high, so the body answers the stick at once. */
	UPROPERTY(config, EditAnywhere, Category = "Acceleration", meta = (ClampMin = "1.0", Units = "cm/s^2"))
	float RunAcceleration = 3400.f;

	/** From run speed up to sprint speed: a short build-up rather than a jump in speed. */
	UPROPERTY(config, EditAnywhere, Category = "Acceleration", meta = (ClampMin = "1.0", Units = "cm/s^2"))
	float SprintRampAcceleration = 900.f;

	UPROPERTY(config, EditAnywhere, Category = "Acceleration", meta = (ClampMin = "1.0", Units = "cm/s^2"))
	float ProneAcceleration = 900.f;

	/** How quickly a run changes direction (and, doubled, how hard it stops). */
	UPROPERTY(config, EditAnywhere, Category = "Acceleration", meta = (ClampMin = "0.0"))
	float GroundFriction = 12.f;

	UPROPERTY(config, EditAnywhere, Category = "Acceleration", meta = (ClampMin = "0.0", Units = "cm/s^2"))
	float BrakingDecelerationWalking = 2000.f;

	UPROPERTY(config, EditAnywhere, Category = "Jump", meta = (ClampMin = "0.0", Units = "cm/s"))
	float JumpZVelocity = 430.f;

	/** Gravity is this much stronger on the way down, so a jump comes back to the ground sooner than it rose. */
	UPROPERTY(config, EditAnywhere, Category = "Jump", meta = (ClampMin = "1.0", ClampMax = "3.0"))
	float FallGravityScale = 1.2f;

	/**
	 * How much of RunAcceleration steers in the air. 0.18 x 3400 is about 612 cm/s^2, the same air steering as before
	 * the ground acceleration was raised (0.3 x 2048), so a jump still commits the player to its direction.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Jump", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float AirControl = 0.18f;
};
