#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TouchControls.generated.h"

class UTouchInterface;

/**
 * On-screen controls for touch devices, built in code from engine joystick art so they need no binary assets.
 * They press the same gamepad keys a controller would, so the existing input mappings drive gameplay unchanged.
 * Dragging elsewhere on the right of the screen turns the view (AIronveilPlayerController::InputTouch).
 */
namespace IronveilTouchControls
{
	/** Always on phones and tablets; on PC only with -faketouches, so desktop play is unaffected. */
	IRONVEIL_API bool ShouldShow();

	/** The move stick and buttons, for APlayerController::ActivateTouchInterface. */
	IRONVEIL_API UTouchInterface* CreateTouchInterface(UObject* Outer);
}

/** Text labels over the touch buttons. Never takes input, so touches reach the controls beneath. */
UCLASS()
class IRONVEIL_API UTouchControlLabelsWidget : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeOnInitialized() override;
};
