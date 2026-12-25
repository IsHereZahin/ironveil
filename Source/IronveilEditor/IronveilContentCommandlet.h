#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "IronveilContentCommandlet.generated.h"

/**
 * Builds the hero's animation assets (and the generated weapon effects and sounds), so they never have to be made by
 * hand and can be rebuilt after a change here:
 *
 *   UnrealEditor-Cmd.exe Ironveil.uproject -run=IronveilContent -unattended -nullrhi
 *
 * In /Game/Characters/Animations: the clips made in code (IronveilRunAnimations, IronveilStanceAnimations and the others),
 * the movement blend spaces, the fire and reload montages from Epic's mannequin clips, and the body's anim blueprint
 * ABP_IronveilBody (parent UIronveilAnimInstance) with the rifle, pistol and free-hands hold styles. Every run replaces
 * the assets it owns and touches nothing else.
 */
UCLASS()
class UIronveilContentCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UIronveilContentCommandlet();

	virtual int32 Main(const FString& Params) override;
};
