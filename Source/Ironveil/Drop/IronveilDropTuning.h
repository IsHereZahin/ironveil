#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "IronveilDropTuning.generated.h"

/** How fast one way of coming down goes. */
USTRUCT()
struct FIronveilDropSpeed
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Drop", meta = (ClampMin = "0.0", Units = "cm/s"))
	float Down = 0.f;

	UPROPERTY(EditAnywhere, Category = "Drop", meta = (ClampMin = "0.0", Units = "cm/s"))
	float Forward = 0.f;
};

/**
 * The jump from the plane (Project Settings > Game > Ironveil Drop, stored in DefaultGame.ini): the plane's height and
 * speed, how a body falls and glides, and where the canopy opens. As with UIronveilMovementTuning, the owner and the
 * server read the same file, so the owner's prediction and the server's replay agree.
 */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "Ironveil Drop"))
class IRONVEIL_API UIronveilDropTuning : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UIronveilDropTuning()
	{
		Dive = Speed(5800.f, 1200.f);
		Fall = Speed(3400.f, 0.f);
		Track = Speed(3400.f, 2600.f);
		CanopyFast = Speed(1300.f, 1100.f);
		CanopyIdle = Speed(900.f, 1000.f);
		CanopyGlide = Speed(700.f, 1400.f);
		CanopyBrake = Speed(450.f, 300.f);
	}

	/** Over the map's lowest ground, on a map up to SmallMapSize across and on a larger one. */
	UPROPERTY(config, EditAnywhere, Category = "Plane", meta = (ClampMin = "10000.0", Units = "cm"))
	float SmallMapPlaneHeight = 25000.f;

	UPROPERTY(config, EditAnywhere, Category = "Plane", meta = (ClampMin = "10000.0", Units = "cm"))
	float LargeMapPlaneHeight = 35000.f;

	UPROPERTY(config, EditAnywhere, Category = "Plane", meta = (ClampMin = "100.0", Units = "cm/s"))
	float SmallMapPlaneSpeed = 4000.f;

	UPROPERTY(config, EditAnywhere, Category = "Plane", meta = (ClampMin = "100.0", Units = "cm/s"))
	float LargeMapPlaneSpeed = 5500.f;

	UPROPERTY(config, EditAnywhere, Category = "Plane", meta = (ClampMin = "100.0", Units = "cm"))
	float SmallMapSize = 60000.f;

	/** The line passes the map's middle within this share of the map's half width. */
	UPROPERTY(config, EditAnywhere, Category = "Plane", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float LineOffsetShare = 0.3f;

	/** From the match's start until the plane is over the land and its door opens. */
	UPROPERTY(config, EditAnywhere, Category = "Plane", meta = (ClampMin = "0.0", Units = "s"))
	float SecondsBeforeDoor = 5.f;

	/** The down button held in free fall. */
	UPROPERTY(config, EditAnywhere, Category = "Free Fall")
	FIronveilDropSpeed Dive;

	/** Nothing held. */
	UPROPERTY(config, EditAnywhere, Category = "Free Fall")
	FIronveilDropSpeed Fall;

	/** The stick at its rim, any way. */
	UPROPERTY(config, EditAnywhere, Category = "Free Fall")
	FIronveilDropSpeed Track;

	/** How quickly the body takes up the speed it wants (per second): the stick must be felt at once. */
	UPROPERTY(config, EditAnywhere, Category = "Free Fall", meta = (ClampMin = "0.1"))
	float FallSteerRate = 3.5f;

	/** Down speed changes slower than the steering: a fall has weight. */
	UPROPERTY(config, EditAnywhere, Category = "Free Fall", meta = (ClampMin = "0.1"))
	float FallDownRate = 1.4f;

	/** The canopy may be opened by hand from here down, over whatever is straight below... */
	UPROPERTY(config, EditAnywhere, Category = "Canopy", meta = (ClampMin = "0.0", Units = "cm"))
	float HandOpenHeight = 20000.f;

	/** ...and opens by itself here. */
	UPROPERTY(config, EditAnywhere, Category = "Canopy", meta = (ClampMin = "1000.0", Units = "cm"))
	float AutoOpenHeight = 9000.f;

	/** The down button held under the canopy. */
	UPROPERTY(config, EditAnywhere, Category = "Canopy")
	FIronveilDropSpeed CanopyFast;

	UPROPERTY(config, EditAnywhere, Category = "Canopy")
	FIronveilDropSpeed CanopyIdle;

	/** The stick pushed on: the farthest glide. */
	UPROPERTY(config, EditAnywhere, Category = "Canopy")
	FIronveilDropSpeed CanopyGlide;

	/** The stick pulled back: slow and steep, to land on a spot. */
	UPROPERTY(config, EditAnywhere, Category = "Canopy")
	FIronveilDropSpeed CanopyBrake;

	/** The canopy turns toward where the stick points this fast. */
	UPROPERTY(config, EditAnywhere, Category = "Canopy", meta = (ClampMin = "1.0", Units = "deg"))
	float CanopyTurnRate = 70.f;

	/** How quickly it takes up the speed it wants (per second); the opening brakes the fall at the same rate. */
	UPROPERTY(config, EditAnywhere, Category = "Canopy", meta = (ClampMin = "0.1"))
	float CanopyRate = 3.f;

	/** Steering outward fades from the first distance inside the map's edge to the second, and past it is turned back. */
	UPROPERTY(config, EditAnywhere, Category = "Border", meta = (ClampMin = "0.0", Units = "cm"))
	float BorderFadeFrom = 5000.f;

	UPROPERTY(config, EditAnywhere, Category = "Border", meta = (ClampMin = "0.0", Units = "cm"))
	float BorderFadeTo = 1000.f;

	/** Past the border the wind carries the body back in at up to this speed. */
	UPROPERTY(config, EditAnywhere, Category = "Border", meta = (ClampMin = "0.0", Units = "cm/s"))
	float BorderPushSpeed = 1800.f;

private:
	static FIronveilDropSpeed Speed(float Down, float Forward)
	{
		FIronveilDropSpeed Result;
		Result.Down = Down;
		Result.Forward = Forward;
		return Result;
	}
};
