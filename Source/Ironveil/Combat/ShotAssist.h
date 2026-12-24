#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtr.h"

class AActor;
class AIronveilCharacter;

/** What one weapon remembers between shots: the enemy it last bent a shot toward. */
struct FShotAssistMemory
{
	TWeakObjectPtr<const AActor> LastTarget;
	double LastTime = -1000.0;
};

/**
 * Free Fire-style shot assistance (UIronveilSettings::ShotAssist). Bends a human player's shot that would just miss a
 * visible enemy toward the enemy's torso, or to its head when the miss is over the shoulders.
 *
 * The server applies it to every shot it resolves, inside its lag-compensation rewind, so it judges the enemies where
 * the shooter saw them; a remote shooter's client applies it too, to predict where its own shot goes. The request a
 * client sends carries the unassisted aim, so the server always decides the bend itself.
 */
namespace IronveilShotAssist
{
	/**
	 * The shot direction from Origin, bent toward the best enemy, or Aim unchanged. An enemy qualifies when it is
	 * alive, hostile, within range, inside the capture cone around Aim, and the point the shot bends to is in plain sight
	 * from Origin. A shot that already hits it is never bent, so a headshot stays a headshot and a body shot a body shot.
	 */
	IRONVEIL_API FVector BendAim(const AIronveilCharacter& Shooter, const FVector& Origin, const FVector& Aim, float WeaponRange,
		float WeaponScale, FShotAssistMemory& InOutMemory);
}
