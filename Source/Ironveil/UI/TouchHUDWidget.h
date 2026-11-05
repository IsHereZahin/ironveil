#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TouchHUDWidget.generated.h"

class AIronveilPlayerController;
class UBorder;
class UImage;
class UProgressBar;
class UTextBlock;
class UWidget;
enum class EIronveilTouchAction : uint8;
struct FIronveilHUDViewData;
struct FIronveilWeaponSlotView;

namespace IronveilTouchControls
{
	/** Always on phones and tablets; on PC only with -faketouches, so desktop play is unaffected. */
	IRONVEIL_API bool ShouldShow();
}

/**
 * Base for an on-screen control that one finger holds at a time. Slate captures each finger separately, so the stick,
 * a fire button and another button can all be held at once. A finger that lands outside AcceptsTouchAt is left for
 * whatever is underneath (in the end, drag-to-look in AIronveilPlayerController::InputTouch).
 */
UCLASS(Abstract)
class IRONVEIL_API UTouchControlWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Lets go as if the finger had lifted (a menu opening, death). */
	void Release();
	bool IsHeld() const { return Finger.IsSet(); }

protected:
	virtual bool AcceptsTouchAt(const FVector2D& LocalPosition, const FVector2D& LocalSize) const { return true; }
	virtual void OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize) {}
	/** ScreenDelta is in screen pixels, which drag-to-look works in. */
	virtual void OnFingerMove(const FVector2D& LocalPosition, const FVector2D& LocalSize, const FVector2D& ScreenDelta) {}
	virtual void OnFingerUp() {}

	virtual FReply NativeOnTouchStarted(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent) override;
	virtual FReply NativeOnTouchMoved(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent) override;
	virtual FReply NativeOnTouchEnded(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent) override;
	virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;

private:
	TOptional<uint32> Finger;
	FVector2D LastScreenPosition = FVector2D::ZeroVector;
};

/** A round button: an icon (or a short label), an optional caption under it, a count badge, pressed and toggled looks. */
UCLASS()
class IRONVEIL_API UTouchButtonWidget : public UTouchControlWidget
{
	GENERATED_BODY()

public:
	/** Builds the button. Sizes are layout units (pixels on a 1080-tall screen). Icon 0 shows the label instead. */
	void Setup(TCHAR Icon, float Diameter, bool bWithCaption = false);
	void SetLabel(const FText& Label);
	void SetCaption(const FText& Caption);
	/** The accent ring and icon, for toggles that are on (scope, crouch) and uses in progress (healing). */
	void SetToggled(bool bOn);
	/** Zero or less hides it. */
	void SetBadge(int32 Count);
	/** Hidden buttons take no touches; hiding one that is held releases it. */
	void SetShown(bool bShown);

	TFunction<void(bool /*bPressed*/)> OnPressChanged;
	/** Buttons that also aim (the fire buttons) report the finger's movement while held. */
	TFunction<void(const FVector2D& /*ScreenDelta*/)> OnDragged;

protected:
	virtual bool AcceptsTouchAt(const FVector2D& LocalPosition, const FVector2D& LocalSize) const override;
	virtual void OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize) override;
	virtual void OnFingerMove(const FVector2D& LocalPosition, const FVector2D& LocalSize, const FVector2D& ScreenDelta) override;
	virtual void OnFingerUp() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void ApplyLook();

	UPROPERTY(Transient)
	TObjectPtr<UWidget> DiscStack;

	UPROPERTY(Transient)
	TObjectPtr<UImage> Disc;

	UPROPERTY(Transient)
	TObjectPtr<UImage> ToggleRing;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> IconText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> LabelText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CaptionText;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> Badge;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> BadgeText;

	float Diameter = 100.f;
	float PressScale = 1.f;
	int32 ShownBadge = INDEX_NONE;
	bool bToggled = false;
};

/**
 * The move stick, fixed at the bottom left; the thumb follows the finger. Pushing past the top lights the sprint lock,
 * and letting go there keeps running until the stick is touched again.
 */
UCLASS()
class IRONVEIL_API UTouchStickWidget : public UTouchControlWidget
{
	GENERATED_BODY()

public:
	void Setup(float BaseDiameter);
	/** X right, Y forward, each -1..1. */
	FVector2D GetMoveInput() const;
	bool IsSprintLocked() const { return bSprintLocked; }
	void CancelSprintLock();
	/** Where the base's centre sits in the widget, as a fraction of its size (for anchoring it on the screen). */
	FVector2D GetBaseCentreAlignment() const;

protected:
	virtual bool AcceptsTouchAt(const FVector2D& LocalPosition, const FVector2D& LocalSize) const override;
	virtual void OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize) override;
	virtual void OnFingerMove(const FVector2D& LocalPosition, const FVector2D& LocalSize, const FVector2D& ScreenDelta) override;
	virtual void OnFingerUp() override;

private:
	void TrackFinger(const FVector2D& LocalPosition);
	FVector2D GetBaseCentre() const;
	void ApplyLook();

	UPROPERTY(Transient)
	TObjectPtr<UImage> Thumb;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> LockMarker;

	UPROPERTY(Transient)
	TObjectPtr<UImage> LockDisc;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> LockIcon;

	FVector2D Size = FVector2D::ZeroVector;
	float Radius = 100.f;
	float LockZoneHeight = 0.f;
	/** The finger's offset from the base's centre, clamped to the base. */
	FVector2D ThumbOffset = FVector2D::ZeroVector;
	bool bLockArmed = false;
	bool bSprintLocked = false;
};

/** One carried weapon: name, ammo and reload progress; tapping it draws that weapon. */
UCLASS()
class IRONVEIL_API UTouchWeaponCardWidget : public UTouchControlWidget
{
	GENERATED_BODY()

public:
	void Setup(const FVector2D& CardSize);
	void SetView(const FIronveilWeaponSlotView& View, bool bReloading, float ReloadProgress);

	TFunction<void()> OnTapped;

protected:
	virtual void OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize) override;
	virtual void OnFingerUp() override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UBorder> Card;

	/** The weapon's silhouette, left of its name and ammo. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> WeaponIcon;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NameText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> AmmoText;

	UPROPERTY(Transient)
	TObjectPtr<UProgressBar> ReloadBar;

	TOptional<bool> ShownActive;
};

/**
 * The touch screen's controls, laid out like the big mobile shooters: the move stick with sprint lock on the left, a
 * large fire button (drag it to aim while shooting) with scope, jump, crouch and reload around it on the right, weapon
 * cards at the bottom centre, and buttons that appear only when useful (zoom while scoped, the medkit while carrying
 * one, pick up beside a weapon to swap for). Everything goes through AIronveilPlayerController's touch API.
 */
UCLASS()
class IRONVEIL_API UTouchHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Shows and fills the controls for this frame, and sends the stick's value to the controller. */
	void Refresh(const FIronveilHUDViewData& Data);
	/** Lets go of every control (a menu is opening). */
	void ReleaseAll();

	/** The gear button; AIronveilHUD opens the settings. */
	TFunction<void()> OnSettingsRequested;

protected:
	virtual void NativeOnInitialized() override;

private:
	void BuildLayout();
	UTouchButtonWidget* AddButton(class UCanvasPanel* Canvas, TCHAR Icon, const FVector2D& Anchor, float Diameter, bool bWithCaption = false);
	/** A button that sends one touch action; the fire buttons also aim while held. */
	void BindAction(UTouchButtonWidget* Button, EIronveilTouchAction Action, bool bAimsWhileHeld = false);
	AIronveilPlayerController* GetIronveilController() const;

	UPROPERTY(Transient)
	TObjectPtr<UTouchStickWidget> Stick;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> FireButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> LeftFireButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> ScopeButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> ZoomButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> JumpButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> CrouchButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> ReloadButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> HealButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> PickUpButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> SettingsButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> ScoreboardButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> MenuButton;

	/** Primary, then sidearm. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTouchWeaponCardWidget>> WeaponCards;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTouchControlWidget>> AllControls;

	FText ShownZoomLabel;
	FText ShownPickupName;
};
