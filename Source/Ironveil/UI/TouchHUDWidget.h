#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Input/IronveilStickProcessor.h"
#include "UI/InterfaceSettings.h"
#include "UI/IronveilHUDWidget.h"
#include "TouchHUDWidget.generated.h"

class AIronveilPlayerController;
class UButton;
class UCanvasPanel;
class UImage;
class UProgressBar;
class UTextBlock;
class UTexture2D;
class UWidget;
class UWidgetTree;
enum class EIronveilTouchAction : uint8;

namespace IronveilTouchControls
{
	/** Always on phones and tablets; on PC only with -faketouches, so desktop play is unaffected. */
	IRONVEIL_API bool ShouldShow();

	/** Where a control stands and how large it is until the player moves or resizes it (EIronveilTouchSpot). */
	struct FSpot
	{
		/** Its centre, as a fraction of the safe area. */
		FVector2D Anchor = FVector2D(0.5f);
		/** In layout units: pixels on a 1080-tall screen. */
		float Diameter = 100.f;
		/** 0 for the stick, which has no pictogram. */
		TCHAR Icon = 0;
	};
	FSpot GetSpot(EIronveilTouchSpot Spot);
	/** Its name for the layout editor: "Reload". */
	FText GetSpotName(EIronveilTouchSpot Spot);
	/** The spot's place in Settings: where the player put it, or its own. */
	FVector2D GetSpotAnchor(const FIronveilInterfaceChoices& Settings, EIronveilTouchSpot Spot);
	/** What cannot be moved (minimap and system buttons, health, weapons), for the layout editor. MapPicture may be null. */
	void AddFixedOutlines(UWidgetTree* Tree, UCanvasPanel* Canvas, UTexture2D* MapPicture);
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
	/** The player's own size for the control, as a factor on the one it was built with. */
	virtual void SetSizeFactor(float Factor) {}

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
	/** The caption's size in points, where the usual one is too small for what it says. */
	void SetCaptionSize(float Points);
	/** A solid accent disc under a dark icon: the one moment a press must not be missed. */
	void SetFilled(bool bInFilled);
	/** The accent ring and icon, for toggles that are on (scope, crouch) and uses in progress (healing). */
	void SetToggled(bool bOn);
	/** Seconds until a press does anything, in place of the icon: the button is pale and lets touches through. 0 ends it. */
	void SetWait(int32 Seconds);
	/** The icon's share of the button, where the usual one does not suit it. */
	void SetIconShare(float Share);
	/** Zero or less hides it. */
	void SetBadge(int32 Count);
	/** Changes the pictogram (the heal button shows the item a press would use). */
	void SetIcon(TCHAR Icon);
	/** Hidden buttons take no touches; hiding one that is held releases it. */
	void SetShown(bool bShown);
	/** The screen's main action (fire): its line is the accent's, so it stands out from every other control. */
	void SetPrimary(bool bInPrimary);
	/** A plain icon with no disc round it, for the small system buttons beside the minimap; the touch area stays the same. */
	void SetBare();
	/** The layout editor's mark on a control that stands in another's way. */
	void SetWarning(bool bInWarning);
	/** The icon's own colour while the button is neither on nor warning: amber for helping a teammate on the ground. */
	void SetIconColor(const FLinearColor& Color);
	virtual void SetSizeFactor(float Factor) override;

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

	bool IsLarge() const;

	UPROPERTY(Transient)
	TObjectPtr<class USizeBox> DiscStack;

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

	/** Made with the first SetWait. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> WaitText;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> Badge;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> BadgeText;

	/** As built, and with the player's size factor on it. */
	float BaseDiameter = 100.f;
	float Diameter = 100.f;
	float PressScale = 1.f;
	int32 ShownBadge = INDEX_NONE;
	int32 ShownWait = 0;
	/** 0: the usual share for its size. */
	float IconShare = 0.f;
	TCHAR ShownIcon = 0;
	bool bToggled = false;
	bool bFilled = false;
	bool bPrimary = false;
	bool bBare = false;
	bool bWarning = false;
	TOptional<FLinearColor> IconColor;
};

/** The drop's one button, half as large again as the jump button whose place it takes: jump, down or open, as the moment has it. */
UCLASS()
class IRONVEIL_API UTouchDropButtonWidget : public UTouchButtonWidget
{
	GENERATED_BODY()

public:
	/** At the jump button's place on a safe-area canvas: the touch layer's, or the whole map's over it. */
	static UTouchDropButtonWidget* Add(UWidgetTree* Tree, UCanvasPanel* Canvas);
	void ShowDrop(const struct FIronveilHUDViewData& Data);

private:
	FText ShownCaption;
	bool bCalled = false;
	float CalledAt = 0.f;
};

/**
 * The move stick at the bottom left; the thumb follows the finger. A finger on the base steers from the base at once; one
 * that lands elsewhere in the left of the screen brings the base under itself, so no touch there is lost. It only reports
 * the finger (OnInputChanged): the controller's FIronveilStickProcessor turns it into walking, running and sprinting, and
 * SetSprintLocked shows a locked run. Pushing past the top lights the sprint lock, and letting go there keeps running
 * until the stick is touched again.
 */
UCLASS()
class IRONVEIL_API UTouchStickWidget : public UTouchControlWidget
{
	GENERATED_BODY()

public:
	void Setup(float BaseDiameter);
	/** The finger now, in the stick's own terms (FIronveilStickSample). */
	FIronveilStickSample GetSample() const;
	/** Sent on finger down, every move, the lift and a release, so movement uses it in the same frame. */
	TFunction<void(const FIronveilStickSample& /*Sample*/)> OnInputChanged;
	/** A locked run: the thumb parks at the top and the lock lights; a touch anywhere on the stick takes it back. */
	void SetSprintLocked(bool bLocked);
	virtual void SetSizeFactor(float Factor) override;
	/** Where the base's centre sits in the widget, as a fraction of its size (for anchoring it on the screen). */
	FVector2D GetBaseCentreAlignment() const;
	/** Where a thumb at Deflection (base radii, X right, Y forward) would be, in Slate's absolute screen space. */
	FVector2D GetAbsolutePointAt(const FVector2D& Deflection) const;

protected:
	virtual bool AcceptsTouchAt(const FVector2D& LocalPosition, const FVector2D& LocalSize) const override;
	virtual void OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize) override;
	virtual void OnFingerMove(const FVector2D& LocalPosition, const FVector2D& LocalSize, const FVector2D& ScreenDelta) override;
	virtual void OnFingerUp() override;

private:
	void TrackFinger(const FVector2D& LocalPosition);
	void NotifyInputChanged() const;
	/** Where the base stands with no finger on it, in the widget. */
	FVector2D GetBaseCentre() const;
	bool IsOnBase(const FVector2D& LocalPosition) const;
	void ApplyLook();

	UPROPERTY(Transient)
	TObjectPtr<UImage> Thumb;

	/** The base's line: faint until a thumb is on it. */
	UPROPERTY(Transient)
	TObjectPtr<UImage> Base;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> LockMarker;

	UPROPERTY(Transient)
	TObjectPtr<UImage> LockDisc;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> LockIcon;

	FVector2D Size = FVector2D::ZeroVector;
	float Radius = 100.f;
	/** How far the held base stands from its resting place: under the finger that landed away from it. */
	FVector2D BaseShift = FVector2D::ZeroVector;
	/** The point the finger steers from, off the held base's centre: it follows a finger that goes far past the rim. */
	FVector2D SteerCentre = FVector2D::ZeroVector;
	/** The finger's offset from SteerCentre, clamped to the base. */
	FVector2D ThumbOffset = FVector2D::ZeroVector;
	bool bLockArmed = false;
	/** The processor's locked run, as last shown. */
	bool bShownLocked = false;
};

/**
 * One carried weapon, drawn by UWeaponCardWidget: the one in hand large with its ammunition, the other smaller. Tapping
 * it draws that weapon, or puts it away when it is already in hand.
 */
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
	TObjectPtr<class UWeaponCardWidget> Card;
};

/**
 * The grenade slot after the weapon cards: hold it to aim a grenade (dragging turns the view, as the fire buttons do),
 * let go to throw. Shows the throwable's pictogram and how many are carried; greyed out and deaf to touches with none.
 */
UCLASS()
class IRONVEIL_API UTouchThrowSlotWidget : public UTouchControlWidget
{
	GENERATED_BODY()

public:
	void Setup(float Diameter);
	void SetCount(int32 Count);
	/** The pictogram of the throwable the next throw uses. */
	void SetThrowable(TCHAR Glyph);
	virtual void SetSizeFactor(float Factor) override;

	TFunction<void(bool /*bPressed*/)> OnPressChanged;
	TFunction<void(const FVector2D& /*ScreenDelta*/)> OnDragged;

protected:
	virtual bool AcceptsTouchAt(const FVector2D& LocalPosition, const FVector2D& LocalSize) const override;
	virtual void OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize) override;
	virtual void OnFingerMove(const FVector2D& LocalPosition, const FVector2D& LocalSize, const FVector2D& ScreenDelta) override;
	virtual void OnFingerUp() override;

private:
	void ApplyLook();

	UPROPERTY(Transient)
	TObjectPtr<UImage> Disc;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CountText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> IconText;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> Content;

	float BaseDiameter = 100.f;
	int32 ShownCount = INDEX_NONE;
	TCHAR ShownGlyph = 0;
};

/**
 * The touch screen's controls: the move stick on the left with the backpack below it; a large fire button (drag it to aim while shooting) with
 * sprint, scope and jump in a column at the right edge and crouch and prone along the bottom; the medkit, grenade and
 * reload beside the fire button; health and the weapon cards along the bottom, either side of the player's own figure; and buttons that appear only
 * when useful (zoom while scoped, the medkit while carrying one, pick up beside a weapon to swap for). Holding the medkit
 * offers the other healing items carried. Everything goes through AIronveilPlayerController's touch API.
 */
UCLASS()
class IRONVEIL_API UTouchHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Shows and fills the controls for this frame, and sends the stick's value to the controller. */
	void Refresh(const FIronveilHUDViewData& Data);
	/** A minimap in the top right corner: the settings, scoreboard and menu buttons move into a column beside it, and a tap on it opens the full map. */
	void SetMinimapShown(bool bShown);
	/** Where the left fire button stands, as shares of the screen's width and height; nothing while it is not shown. */
	TOptional<FBox2D> GetLeftFireBox() const;
	/** Lets go of every control (a menu is opening). */
	void ReleaseAll();
#if !UE_BUILD_SHIPPING
	/** Development builds: logs where the main controls sit, in layout units (ironveil.Touch layout). */
	void LogLayout() const;
#endif

	/** The gear button; AIronveilHUD opens the settings. */
	TFunction<void()> OnSettingsRequested;
	/** One of the other healing items was picked after holding the heal button; AIronveilHUD uses it in place of any other. */
	TFunction<void(TSubclassOf<UHealingDefinition> /*Item*/)> OnHealChosen;
	/** Leave Match, shown while the player is out of a match still running; AIronveilHUD decides what leaving shows. */
	TFunction<void()> OnLeaveRequested;

protected:
	virtual void NativeOnInitialized() override;

private:
	void BuildLayout();
	void BuildWeaponBar(UCanvasPanel* Canvas);
	void UpdateVitals(const FIronveilHUDViewData& Data);
	/** The drop's button and the stick while in the air. Pulse: this frame's size of a button that asks for a press. */
	void UpdateDrop(const FIronveilHUDViewData& Data);
	void BuildHealPicker(UCanvasPanel* Canvas);
	/** Opens the picker once the heal button has been held long enough, keeps it beside the button and lets it go again. */
	void UpdateHealPicker(const FIronveilHUDViewData& Data, float DeltaSeconds);
	void PlaceHealPicker();
	void ChooseHeal(int32 Index);
	UTouchButtonWidget* AddButton(UCanvasPanel* Canvas, TCHAR Icon, const FVector2D& Anchor, float Diameter, bool bWithCaption = false);
	UTouchButtonWidget* AddButton(UCanvasPanel* Canvas, EIronveilTouchSpot Spot, bool bWithCaption = false);
	/** Lays the controls out as the player set them (UIronveilInterfaceSettings): place, size, opacity. */
	void ApplyInterfaceSettings();
	/** Where the weapon's card starts while aiming, from the middle of the screen: clear of the sights, and of the reload button wherever that is. */
	float GetAimingBarLeft() const;
	/** A button that sends one touch action; the fire buttons also aim while held. */
	void BindAction(UTouchButtonWidget* Button, EIronveilTouchAction Action, bool bAimsWhileHeld = false);
	AIronveilPlayerController* GetIronveilController() const;
	/** The processor's sprint on the stick (a locked run) and on the sprint button (any sprint). */
	void ShowTouchSprint(const AIronveilPlayerController& Controller);
	/** Out of the match (eliminated, spectating) while it still runs. */
	bool IsOutOfRunningMatch(const FIronveilHUDViewData& Data) const;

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

	/** Sprints while steering, locks a hands-free run with the stick free, or ends any sprint (FIronveilStickProcessor::ToggleSprint). */
	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> SprintButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> JumpButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> CrouchButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> ProneButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> BackpackButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> ReloadButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> HealButton;

	/** The other healing items carried, in a row beside the heal button while it is open. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> HealPicker;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTouchButtonWidget>> HealChoices;

	/** What HealChoices offer now, in their order. */
	TArray<FIronveilHealView> OfferedHeals;
	/** How long the heal button has been down; below 0 once this press has opened or closed the picker. */
	float HealHeldSeconds = 0.f;
	/** The picker closes by itself after this much longer; 0 while it is closed. */
	float HealPickerLeft = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> PickUpButton;

	/** Beside the inspection panel while spectating: the previous and the next player. */
	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> InspectPreviousButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> InspectNextButton;

	/** In the jump button's place while a window or low wall is within reach: a jump there vaults it. */
	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> VaultButton;

	/** There too, and larger, on the way down from the plane: jump, then the canopy, then faster down. */
	UPROPERTY(Transient)
	TObjectPtr<UTouchDropButtonWidget> DropButton;

	/** How much of the stick shows: none in the plane, where it steers nothing yet; it comes up with the jump. */
	float StickShare = 1.f;
	/** And of everything else a finger uses, which comes up as the feet touch the ground. */
	float ControlsShare = 1.f;
	void ApplyControlOpacity();

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> SettingsButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> ScoreboardButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> MenuButton;

	/** An invisible button over the minimap (UMapHUDWidget draws it under this layer). */
	UPROPERTY(Transient)
	TObjectPtr<UButton> MapTapArea;

	UFUNCTION()
	void HandleMapTapped();

	/** Bottom left while eliminated: leaves the match being watched (OnLeaveRequested). */
	UPROPERTY(Transient)
	TObjectPtr<UButton> LeaveButton;

	UFUNCTION()
	void HandleLeaveClicked();

	/** Primary, then sidearm. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTouchWeaponCardWidget>> WeaponCards;

	/** The throwables slot after the weapon cards. */
	UPROPERTY(Transient)
	TObjectPtr<UTouchThrowSlotWidget> GrenadeSlot;

	/** Under the weapon cards: the helmet and vest worn, the health number and bar, a heal in use under that. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> VitalsStrip;

	/** The two weapon cards, moved clear of the weapon while aiming over it. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> WeaponBar;

	UPROPERTY(Transient)
	TObjectPtr<class UGearStatusWidget> GearStatus;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> HealthNumber;

	/** Red while health is low; the number stays readable ink. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> HealthIcon;

	UPROPERTY(Transient)
	TObjectPtr<UProgressBar> HealthBar;

	/** Under HealthBar: what the last hits took, draining a moment later. */
	UPROPERTY(Transient)
	TObjectPtr<UProgressBar> HealthGhostBar;

	FHealthGhost HealthGhost;

	UPROPERTY(Transient)
	TObjectPtr<UProgressBar> HealingBar;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTouchControlWidget>> AllControls;

	/** Those the player may move and fade in the settings. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTouchControlWidget>> PlacedControls;

	/** The settings' revision the controls were laid out by. */
	int32 ShownInterfaceRevision = INDEX_NONE;
	FText ShownZoomLabel;
	FText ShownInteractCaption;
};
