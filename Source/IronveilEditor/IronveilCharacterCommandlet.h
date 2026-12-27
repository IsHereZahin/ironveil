#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "IronveilCharacterCommandlet.generated.h"

/**
 * Brings in the player's body, the Rigger (Content/Characters/Rigger):
 *
 *   python Tools/BuildCharacter.py (when the body changes: writes Local/Sources/Made/Character)
 *   python Tools/BuildPack.py (when the body or the pack changes)
 *   UnrealEditor-Cmd.exe Ironveil.uproject -run=IronveilCharacter -unattended -nullrhi [-Only=Pack]
 *
 *  - SKM_Rigger: four levels of detail on the clips' bones, at its own bone lengths, holding weapons at HandGrip_R;
 *  - SKM_Rigger_Pack and SKM_Rigger_PackOpen: the parachute's pack and harness, worn over it on the same bones;
 *  - T_Rigger_{Body,Head,Pack}_{Color,Normal,Mask}: colour with the sky each spot sees in the alpha; roughness, metal and
 *    the share of the team's colour in the mask;
 *  - M_Rigger and its looks, MI_Rigger_{Body,Head,Pack}; the shade under a body (SM_ContactShade).
 */
UCLASS()
class UIronveilCharacterCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UIronveilCharacterCommandlet();

	virtual int32 Main(const FString& Params) override;
};
