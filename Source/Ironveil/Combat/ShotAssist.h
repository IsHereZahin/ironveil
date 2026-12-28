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

/** The enemy a shot along an aim line would be helped onto, and where on their body. */
struct FAssistTarget
{
	const AIronveilCharacter* Enemy = nullptr;
	/** The point of the body nearest the aim line: the bend goes the shortest way onto it. */
	FVector Point = FVector::ZeroVector;
	float Distance = 0.f;
	/** Off the aim line, and the capture cone there (degrees). */
	float Angle = 0.f;
	float Cone = 0.f;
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

	/** False while shot assistance is switched off, in the project's settings or for a test. */
	IRONVEIL_API bool IsOn();

	/**
	 * The enemy a shot along Aim (a unit vector) through Origin would be bent to, no further off it than MaxAngle, in plain
	 * sight of Eyes: where the shot leaves from, and in third person not where the player looks along. Remembers the enemy found.
	 */
	IRONVEIL_API bool FindTarget(const AIronveilCharacter& Shooter, const FVector& Eyes, const FVector& Origin, const FVector& Aim,
		float WeaponRange, float MaxAngle, FShotAssistMemory& InOutMemory, FAssistTarget& Out);

	/** The share of the whole pull on this enemy: less toward the cone's edge, and less with range. */
	IRONVEIL_API float GetEdgeShare(const FAssistTarget& Target);
	IRONVEIL_API float GetRangeShare(const FAssistTarget& Target, float WeaponRange);
}
