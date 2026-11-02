#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "IronveilContentCommandlet.generated.h"

/**
 * Builds the character animation assets in /Game/Characters/Animations from Epic's mannequin clips, so they never
 * have to be made by hand and can be rebuilt after a change here:
 *
 *   UnrealEditor-Cmd.exe Ironveil.uproject -run=IronveilContent -unattended -nullrhi
 *
 * It makes the crouch clips (copied from the engine's MoverExamples content onto our skeleton), the movement blend
 * spaces, the fire/reload/equip montages, and the rifle and pistol animation blueprints (parent
 * UIronveilAnimInstance). Every run replaces the assets it owns and touches nothing else.
 */
UCLASS()
class UIronveilContentCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UIronveilContentCommandlet();

	virtual int32 Main(const FString& Params) override;
};
