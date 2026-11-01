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

	bool IsBlockoutMap(const UWorld* World) const;
};
