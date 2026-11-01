#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "CombatFeedback.generated.h"

struct FDamageResult;

/** What a player's UI needs from a damage result; small enough to send to the owning client. */
USTRUCT()
struct IRONVEIL_API FCombatFeedback
{
	GENERATED_BODY()

	UPROPERTY()
	float Amount = 0.f;

	UPROPERTY()
	float HealthRemaining = 0.f;

	UPROPERTY()
	bool bKilled = false;

	UPROPERTY()
	bool bHeadshot = false;
};

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UCombatFeedbackReceiver : public UInterface
{
	GENERATED_BODY()
};

/**
 * Implemented by controllers that present combat feedback (hit markers, damage flashes).
 * Called on the server by UDamagePipeline; the player controller forwards them to its client as FCombatFeedback.
 */
class IRONVEIL_API ICombatFeedbackReceiver
{
	GENERATED_BODY()

public:
	virtual void ReceiveHitConfirmed(const FDamageResult& Result) {}
	virtual void ReceiveDamageTaken(const FDamageResult& Result) {}
};
