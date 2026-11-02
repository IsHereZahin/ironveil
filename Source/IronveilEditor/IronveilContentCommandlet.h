#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "IronveilContentCommandlet.generated.h"

/**
 * Builds the hero and its animation assets, so they never have to be made by hand and can be rebuilt after a change
 * here (after Tools/ImportGameAnimationSample.ps1 has copied in the Game Animation Sample):
 *
 *   UnrealEditor-Cmd.exe Ironveil.uproject -run=IronveilContent -unattended -nullrhi
 *
 * In /Game/Characters/Animations: the fire/reload/equip montages from Epic's mannequin clips, and the rifle and pistol
 * body anim blueprints (parent UIronveilAnimInstance), which copy the motion-matched pose from the hero's locomotion
 * driver and hold the weapon on top. In /Game/Characters/Hero: BP_IronveilHero, AIronveilCharacter plus the sample's
 * pawn interface. Every run replaces the assets it owns and touches nothing else.
 */
UCLASS()
class UIronveilContentCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UIronveilContentCommandlet();

	virtual int32 Main(const FString& Params) override;
};
