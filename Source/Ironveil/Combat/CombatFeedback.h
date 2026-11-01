#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "CombatFeedback.generated.h"

struct FDamageResult;

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UCombatFeedbackReceiver : public UInterface
{
	GENERATED_BODY()
};

/**
 * Implemented by controllers that present combat feedback (hit markers, damage flashes).
 * Called on the server by UDamagePipeline. Phase 2: the player controller forwards these as Client RPCs.
 */
class IRONVEIL_API ICombatFeedbackReceiver
{
	GENERATED_BODY()

public:
	virtual void ReceiveHitConfirmed(const FDamageResult& Result) {}
	virtual void ReceiveDamageTaken(const FDamageResult& Result) {}
};
