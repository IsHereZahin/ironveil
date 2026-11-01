#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "FrontendGameMode.generated.h"

/**
 * Main menu. No pawn and no match rules; only the menu UI. In later phases this hosts login, party and
 * matchmaking UI, and travels to a server instead of opening the match map locally.
 */
UCLASS()
class IRONVEIL_API AFrontendGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AFrontendGameMode();

protected:
	virtual bool PlayerCanRestart_Implementation(APlayerController* Player) override;
};
