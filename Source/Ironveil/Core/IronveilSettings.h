#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "IronveilSettings.generated.h"

/** Project-wide game settings (Project Settings > Game > Ironveil, stored in DefaultGame.ini). */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "Ironveil"))
class IRONVEIL_API UIronveilSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** Map that hosts the main menu. */
	UPROPERTY(config, EditAnywhere, Category = "Maps", meta = (AllowedClasses = "/Script/Engine.World"))
	FSoftObjectPath FrontendMap;

	/** Map a new match is played on. */
	UPROPERTY(config, EditAnywhere, Category = "Maps", meta = (AllowedClasses = "/Script/Engine.World"))
	FSoftObjectPath MatchMap;

	/** Maps that receive the code-generated test range at runtime. Remove a map once it has authored geometry. */
	UPROPERTY(config, EditAnywhere, Category = "Maps", meta = (AllowedClasses = "/Script/Engine.World"))
	TArray<FSoftObjectPath> BlockoutMaps;

	/** How long the server keeps each character's past positions for rewinding hitscan shots. */
	UPROPERTY(config, EditAnywhere, Category = "Lag Compensation", meta = (ClampMin = "0.1", Units = "s"))
	float LagCompensationHistorySeconds = 1.f;

	/**
	 * The most a shot is rewound, however high the shooter's ping. Limits how far into the past a deliberately
	 * slow connection can shoot; players above this get partial compensation.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Lag Compensation", meta = (ClampMin = "0.0", Units = "s"))
	float MaxLagCompensationSeconds = 0.4f;

	/**
	 * Added to the shooter's round-trip ping to get the rewind. A shooter sees other players one round trip late
	 * (their update travels to the client, the shot travels back), but the engine's ping also counts the frames the
	 * acknowledgement waits for, so it reads a little high. Measured best at about -0.06 s at 230 and 360 ms ping.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Lag Compensation", meta = (ClampMin = "-0.2", ClampMax = "0.2", Units = "s"))
	float LagCompensationOffsetSeconds = -0.05f;

	bool IsBlockoutMap(const UWorld* World) const;
};
