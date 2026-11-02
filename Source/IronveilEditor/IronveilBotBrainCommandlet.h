#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "IronveilBotBrainCommandlet.generated.h"

/**
 * Builds the bot decision tree /Game/AI/ST_Bot, so it never has to be made by hand and is rebuilt after a change here:
 *
 *   UnrealEditor-Cmd.exe Ironveil.uproject -run=IronveilBotBrain -unattended -nullrhi
 *
 * The tree has one child of Root per EIronveilBotActivity, in priority order (TakeCover, Engage, Heal, Loot, Roam). Each
 * state enters on FIronveilBotActivityCondition, runs FIronveilBotActivityTask and goes back to Root when it completes, so
 * the tree always picks the most important activity that can start. It opens in the StateTree editor like any other.
 */
UCLASS()
class UIronveilBotBrainCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UIronveilBotBrainCommandlet();

	virtual int32 Main(const FString& Params) override;
};
