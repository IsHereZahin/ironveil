#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TouchControls.generated.h"

class UImage;
class UTextBlock;
class UTouchInterface;

/**
 * On-screen controls for touch devices, built in code from generated art so they need no binary assets.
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

/**
 * Icons over the touch buttons, and the highlight that shows Scope, Sprint and Crouch are toggled on. Never takes input, so
 * touches reach the controls beneath.
 */
UCLASS()
class IRONVEIL_API UTouchControlLabelsWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetToggleStates(bool bAiming, bool bSprinting, bool bCrouched);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	/** Matches icon and highlight sizes to the controls, which scale with the screen width (see SVirtualJoystick). */
	void ApplyScale(float ScreenWidth);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> Icons;

	/** One per button; set only for the toggle buttons. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UImage>> Highlights;

	float AppliedScreenWidth = 0.f;
	bool bAimingOn = false;
	bool bSprintingOn = false;
	bool bCrouchedOn = false;
};
