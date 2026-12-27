#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SpringArmComponent.h"
#include "IronveilCameraArm.generated.h"

/**
 * The arm the camera hangs on behind the player. What only brushes past it (the top of a low wall just vaulted, the corner
 * of a doorway) does not pull the camera in: it is pulled in when something stands between it and the player, or where it
 * would hang itself. It does not slip through a window's opening either, unless the player climbs through it.
 */
UCLASS()
class IRONVEIL_API UIronveilCameraArm : public USpringArmComponent
{
	GENERATED_BODY()

public:
	/**
	 * With a wall at the camera's back and the body running at it, nothing of the player was left to see (drop gate 2,
	 * 2026-12-27). Then the camera comes up over their head and looks down on them, the more the less room there is behind.
	 * bWanted: the body faces the eye and the player leaves the view alone; without it the camera goes back.
	 */
	void LookOver(bool bWanted, bool bOwnLook, float DeltaSeconds);
	/** Back at once: an aim must never wait for the view. */
	void LookStraight() { Over = 0.f; }
	bool IsLookingOver() const { return Over > 0.f; }
	/** How far the picture is turned from the way the player looks: down by so much (degrees; PitchNow is their own). */
	float GetTiltDown(float PitchNow) const;
	/** How far behind the player the camera could go the last time (cm). */
	float GetRoom() const { return Room; }

protected:
	virtual FVector BlendLocations(const FVector& DesiredArmLocation, const FVector& TraceHitLocation, bool bHitSomething, float DeltaTime) override;

private:
	/** Place, or as far on the way there from Pivot as the pane in a window's opening lets the camera (IronveilCollision::CameraPane). */
	FVector StopAtPane(const FVector& Pivot, const FVector& Place, float DeltaSeconds);
	FVector RiseFrom(const FVector& Place) const;

	/** How far behind the player the camera could go the last time (cm). */
	float Room = 0.f;
	/** How far it has come up over them, 0 to 1. */
	float Over = 0.f;

	/** Where the arm began the last time: a window crossed from there to here is one the player climbs through. */
	TOptional<FVector> LastPivot;
	/** The camera follows the player through a window: until it is through as well, no pane stops it. */
	bool bThroughWindow = false;
	/** So far behind the player a pane held the camera last (cm), growing again once it lets go; unset with no pane in it. */
	TOptional<float> PaneRoom;
};
