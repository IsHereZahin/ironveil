#pragma once

#include "CoreMinimal.h"
#include "Characters/IronveilCameraRoom.h"
#include "GameFramework/SpringArmComponent.h"
#include "IronveilCameraArm.generated.h"

/**
 * The arm the camera hangs on behind the player. Where walls leave it no room it keeps the player in the picture and passes
 * doors and windows without a cut (FIronveilCameraRoom); where it looks is always where the player looks. It searches only for
 * the one body somebody on this machine looks along: every other body has an arm too, which costs nothing.
 */
UCLASS()
class IRONVEIL_API UIronveilCameraArm : public USpringArmComponent
{
	GENERATED_BODY()

public:
	/** Head and shoulder stay in the picture whatever wall is near. Without it (the drop's own cameras, a dead body) the arm only grows shorter. */
	void KeepHeadInPicture(bool bKeep) { bKeepsHead = bKeep; }
	/** How far behind the player the camera hung the last time (cm). */
	float GetRoom() const { return static_cast<float>(Room.GetBack()); }
	const FIronveilCameraRoom& GetSearch() const { return Room; }

protected:
	virtual void UpdateDesiredArmLocation(bool bDoTrace, bool bDoLocationLag, bool bDoRotationLag, float DeltaTime) override;

private:
	bool IsLookedAlong() const;

	FIronveilCameraRoom Room;
	bool bKeepsHead = false;
};
