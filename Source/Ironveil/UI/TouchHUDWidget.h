#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Input/IronveilStickProcessor.h"
#include "UI/InterfaceSettings.h"
#include "UI/IronveilHUDWidget.h"
#include "UI/IronveilTouchRules.h"
#include "UI/IronveilUIStyle.h"
#include "TouchHUDWidget.generated.h"

class AIronveilPlayerController;
enum class EIronveilUITexture : uint8;
class UButton;
class UCanvasPanel;
class UImage;
class UProgressBar;
class UTextBlock;
class UTexture2D;
class UTouchButtonWidget;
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

	/**
	 * Where all the spots stand on one screen, and how far a finger finds each of them. A spot is where the player put it, or in
	 * its own place, which on a narrower screen than the layout was drawn on stays as far from the thumb's edge as it is there.
	 * One the player has not moved makes room for one they have: it steps to the nearest place that is free, and is back as soon
	 * as its own is again. The stick and the fire buttons never do, for the thumbs rest there; what the player puts on those,
	 * and two they have moved both, may lie on each other, and the layout editor marks them.
	 */
	class FPlaces
	{
	public:
		/** AreaSize is the safe area's, in layout units (GetAreaSize); zero while it is not known. */
		explicit FPlaces(const FIronveilInterfaceChoices& Settings = FIronveilInterfaceChoices(), const FVector2D& AreaSize = FVector2D::ZeroVector);

		/** The spot's middle as a fraction of the safe area, and in layout units. */
		const FVector2D& GetAnchor(EIronveilTouchSpot Spot) const { return Anchors[static_cast<int32>(Spot)]; }
		FVector2D GetMiddle(EIronveilTouchSpot Spot) const { return GetAnchor(Spot) * Area; }
		const FVector2D& GetArea() const { return Area; }
		float GetSizeFactor() const { return SizeFactor; }
		/** How far from its middle a finger finds it: a thumb's room, but no further than half way to its neighbour's disc, so no point belongs to two. */
		float GetTouchRadius(EIronveilTouchSpot Spot) const;
		/** Would a round control there, found within Reach, be clear of every spot but Except, of what never moves and of the screen's edge? */
		bool IsFree(const FVector2D& Middle, double Reach, EIronveilTouchSpot Except) const;

	private:
		void MakeRoom(EIronveilTouchSpot Spot, const FVector2D& InTheWay);

		FVector2D Area;
		float SizeFactor;
		FVector2D Anchors[static_cast<int32>(EIronveilTouchSpot::Count)];
	};

	/** The size of a canvas AddSafeCanvas made; zero before it has been laid out. */
	FVector2D GetAreaSize(const UWidget* Canvas);
	/** The middle of the system buttons beside the minimap, from the safe area's upper right corner: 0 the menu, 1 the scoreboard. */
	FVector2D GetSystemButtonPosition(int32 Row);
	/** The button for the next kind of throwable, as built. It has no spot of its own to move. */
	inline constexpr float NextThrowDiameter = 76.f;
	/** Puts that button beside the grenade, wherever the player has that: towards the middle of the screen, or the next way round that is free. */
	void PlaceNextThrow(UTouchButtonWidget& Button, const FPlaces& Places, const FVector2D& GrenadeAnchor);
	/** Where the weapon cards start, from the middle of the screen: clear of the player's own figure and of the sights, and of any button that stands beside them. */
	float GetWeaponBarLeft(const FPlaces& Places);
	/** How far up from the safe area's lower edge the health and the weapon cards reach. */
	float GetBottomLineHeight();
	/** What cannot be moved (minimap and system buttons, health, weapons), for the layout editor. MapPicture may be null. Gives back the weapons, which GetWeaponBarLeft places. */
	UWidget* AddFixedOutlines(UWidgetTree* Tree, UCanvasPanel* Canvas, UTexture2D* MapPicture);
}

/**
 * Base for an on-screen control that one finger holds at a time. Slate captures each finger separately, so the stick,
 * a fire button and another button can all be held at once. A finger that lands outside AcceptsTouchAt is offered to the
 * control beside it, whose box this one's may overlap, and then left for whatever is underneath (in the end, drag-to-look in
 * AIronveilPlayerController::InputTouch).
 */
UCLASS(Abstract)
class IRONVEIL_API UTouchControlWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Takes the control from under its finger (a menu opening, death). Not the same as a finger that lifts: see OnFingerLost. */
	void Release();
	bool IsHeld() const { return Finger.IsSet(); }
	/** Where the finger is, or was last, and where it landed, in Slate's absolute space. */
	const FVector2D& GetFingerPosition() const { return LastScreenPosition; }
	const FVector2D& GetLandingPosition() const { return LandedScreenPosition; }
	/** The player's own size for the control, as a factor on the one it was built with. */
	virtual void SetSizeFactor(float Factor) {}
	/** How far from its middle a finger finds it, in layout units, where a neighbour stands too close for the usual room. */
	virtual void SetTouchRadius(float Radius) {}

	/**
	 * It takes touches, or lets its finger go, from this moment; the fade is only for the eye. A finger that was turning the
	 * view goes on doing so until it lifts: the thumb has no reason to know that the button under it has gone.
	 */
	void SetShown(bool bShown, bool bAtOnce = false);
	bool IsWanted() const { return bWanted; }
	/** What the layer leaves of it: the player's opacity, and less where the held stick lies over it. */
	void SetLayerOpacity(float Opacity);
	/** Would it take a finger that lands here (Slate's absolute space)? */
	bool TakesFingerAt(const FVector2D& ScreenPosition) const;

	/** Finds the control whose shape a finger is in when it landed in this one's box but outside its shape. */
	TFunction<UTouchControlWidget*(const UTouchControlWidget& /*Asking*/, const FVector2D& /*ScreenPosition*/)> FindNeighbourAt;

protected:
	virtual bool AcceptsTouchAt(const FVector2D& LocalPosition, const FVector2D& LocalSize) const { return true; }
	virtual void OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize) {}
	/** ScreenDelta is in screen pixels, which drag-to-look works in. */
	virtual void OnFingerMove(const FVector2D& LocalPosition, const FVector2D& LocalSize, const FVector2D& ScreenDelta) {}
	virtual void OnFingerUp() {}
	/** The finger is still on the glass, but the control has gone from under it (Release, or the system took the touch). */
	virtual void OnFingerLost() { OnFingerUp(); }
	/** Does the finger turn the view, whatever else it does? */
	virtual bool TurnsView() const { return false; }
	/** The movement of a finger whose control has gone. */
	virtual void OnLeftFingerMove(const FVector2D& ScreenDelta) {}
	/** The control the finger on this one has turned out to mean, which takes it over with all it has done since it landed; null as long as it means this one. */
	virtual UTouchControlWidget* FindHeir() const { return nullptr; }

	virtual FReply NativeOnTouchStarted(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent) override;
	virtual FReply NativeOnTouchMoved(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent) override;
	virtual FReply NativeOnTouchEnded(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent) override;
	virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	/** LandedAt is where it came down, in Slate's absolute space: not where it is any more, when it comes from another control. */
	FReply TakeFinger(const FPointerEvent& Event, const FGeometry& Geometry, const FVector2D& LandedAt);
	/** The control has nothing to see and no finger to wait for. */
	bool IsDone() const { return !bWanted && FadeShare <= 0.f && !LeftFinger.IsSet(); }

	TOptional<uint32> Finger;
	FVector2D LastScreenPosition = FVector2D::ZeroVector;
	FVector2D LandedScreenPosition = FVector2D::ZeroVector;
	/** The one that stayed on the glass when the control went from under it, and turns the view until it lifts. */
	TOptional<uint32> LeftFinger;
	FVector2D LeftScreenPosition = FVector2D::ZeroVector;
	bool bWanted = true;
	/** How much of it the fade shows, and what the layer leaves of that. */
	float FadeShare = 1.f;
	float LayerOpacity = 1.f;
};

/**
 * A round button: an icon (or a short label) on dark glass in a fine ring, with an optional word under it and a count on its
 * rim. How it looks is the touch rules' answer for it (ShowState); a press goes out the moment the finger lands, whatever it
 * looks like, and one that would do nothing says why in a word. The one exception is ShareRimWith.
 */
UCLASS()
class IRONVEIL_API UTouchButtonWidget : public UTouchControlWidget
{
	GENERATED_BODY()

public:
	/**
	 * Builds the button, its disc in the middle of a box with a thumb's room round it. Sizes are layout units (pixels on a
	 * 1080-tall screen). Icon 0 shows the label instead.
	 */
	void Setup(TCHAR Icon, float Diameter);
	/** Shows or hides it and gives it the look of that state. */
	void ShowState(const FIronveilTouchState& State);
	void SetLabel(const FText& Label);
	/** A word under the disc; empty for none. */
	void SetCaption(const FText& Caption);
	/** Where that word stands; under the disc unless told otherwise. */
	enum class ECaptionPlace : uint8 { Below, Left, Right };
	void SetCaptionPlace(ECaptionPlace InPlace);
	/** Where it lies there, in layout units from the button's middle. */
	FBox2D GetCaptionBox(ECaptionPlace Place) const;
	/** The stretch across the screen a word under the disc keeps to (from X to Y, in layout units), for one with neighbours beside it. */
	void SetCaptionSpan(const FVector2D& Span);
	/** Takes back at once what a press that did nothing had it say. */
	void EndRefusal();
	/** The caption's size in points, where the usual one is too small for what it says. */
	void SetCaptionSize(float Points);
	/** What it switches is on, outside the touch rules (the layout editor's choice). */
	void SetToggled(bool bOn);
	/** The layout editor's mark on a control that stands in another's way. */
	void SetWarning(bool bInWarning);
	/** A press would do nothing now; Reason, when given, is what it says then. */
	void SetDimmed(bool bDimmed, const FText& Reason = FText::GetEmpty());
	/** Its call fills the whole disc, so that it is never taken for something switched on, which only lights the line. */
	void SetCallsAloud(bool bAloud);
	/** The colour of its line while it is on, calls or runs, in place of the accent: amber for helping, red for calling off. Unset: the accent. */
	void SetSignalColor(const TOptional<FLinearColor>& Color);
	/** Seconds until a press does anything, in place of the icon. 0 ends it. */
	void SetWait(int32 Seconds);
	/** The icon's share of the button, where the usual one does not suit it. */
	void SetIconShare(float Share);
	/** How many are carried, on a small disc at the lower right of the rim. Zero or less hides it. */
	void SetCount(int32 Count);
	/** The level of what it stands for, as so many short marks on the foot of its ring: a figure there would read as a count. */
	void SetLevel(int32 Level);
	/** Changes the pictogram (the heal button shows the item a press would use). */
	void SetIcon(TCHAR Icon);
	/** A quiet ring for the small system buttons beside the minimap, which are not part of the fight. */
	void SetBare();
	/** The move stick's picture in place of a disc, for the layout editor; Setup it without an icon. */
	void ShowAsStick();
	/**
	 * The room round its ring, where nothing is drawn, is where a thumb may come down for Neighbour too. A finger that lands
	 * there is Neighbour's, from where it landed, as soon as it slides; one that lifts without sliding was a tap, and presses
	 * then. On the ring and in it a press goes out at once, and round it as well while Neighbour would not take the finger.
	 */
	void ShareRimWith(UTouchControlWidget& Neighbour) { RimNeighbour = &Neighbour; }
	/** Takes no finger for a moment: what a press does has just changed under a thumb that may already be on its way. */
	void GuardFor(float Seconds) { GuardLeft = FMath::Max(GuardLeft, Seconds); }
	/** Shakes and says why a press does nothing, while it does nothing: for its own press, and for one that asks the same elsewhere. */
	void TellWhyNot();
	virtual void SetSizeFactor(float Factor) override;
	virtual void SetTouchRadius(float Radius) override;
	/** How far from its middle a finger still finds it, in layout units: never less than a thumb needs, at any size the player picks, unless SetTouchRadius says otherwise. */
	float GetTouchRadius() const;

	TFunction<void(bool /*bPressed*/)> OnPressChanged;
	/** Reports the finger's movement while held, in screen pixels, for the view: every thumb on the right also aims. */
	TFunction<void(const FVector2D& /*ScreenDelta*/)> OnDragged;
	/** How far the finger may roll before that begins, in layout units: a tap must not nudge the aim. */
	float DragSlack = 0.f;
	/** In place of the lift when the button went from under the finger, for what a lift would let fly. */
	TFunction<void()> OnTaken;

protected:
	virtual bool AcceptsTouchAt(const FVector2D& LocalPosition, const FVector2D& LocalSize) const override;
	virtual void OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize) override;
	virtual void OnFingerMove(const FVector2D& LocalPosition, const FVector2D& LocalSize, const FVector2D& ScreenDelta) override;
	virtual void OnFingerUp() override;
	virtual void OnFingerLost() override;
	virtual bool TurnsView() const override { return OnDragged && !bUndecided; }
	virtual void OnLeftFingerMove(const FVector2D& ScreenDelta) override;
	virtual UTouchControlWidget* FindHeir() const override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	/** The ring of what runs, the ring a press or a call sends out, and the level's marks. */
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	void ApplyLook();
	/** The finger still lies on it, but its press does nothing any more: it looks as it does untouched, until the next one comes down. */
	void SetPressDone(bool bDone);

private:
	/** What a finger has rolled since it landed: it turns the view only once that is more than a tap ever does. */
	struct FRoll
	{
		/** In screen pixels. */
		FVector2D Rolled = FVector2D::ZeroVector;
		bool bPastTap = false;
	};
	/** Follows the finger, and says whether it has moved more than a tap does by now. */
	bool RollsPastTap(FRoll& InOutRoll, const FVector2D& ScreenDelta) const;
	void TurnView(FRoll& InOutRoll, const FVector2D& ScreenDelta) const;
	/** Sends the press, and shows that it was one. */
	void Press();

	bool LooksHeld() const { return IsHeld() && !bPressDone; }
	bool IsLarge() const;
	/** The icon's or the label's size, the disc's, the count's place and the caption's, for the diameter now. */
	void ApplySize();
	/** The button's own word, or for a moment after a press that does nothing the reason why. */
	void ShowCaption();
	/** Beside or under the disc; under it at the screen's edge as far aside as keeps all of it on the screen. */
	void PlaceCaption();
	/** The point of the caption that is held, as shares of its size, and where, from the button's middle. */
	void FindCaptionSpot(ECaptionPlace Place, FVector2D& OutAlignment, FVector2D& OutPosition) const;
	float GetCaptionShift() const;
	/** A press does something again, or something else stands in its way: the words of the refusal follow. */
	void KeepRefusalTrue(bool bNewReason);
	EIronveilUITexture GetFace() const;
	FLinearColor GetSignal() const;

	/** The box a thumb has. */
	UPROPERTY(Transient)
	TObjectPtr<class USizeBox> TouchBox;

	UPROPERTY(Transient)
	TObjectPtr<class USizeBox> DiscStack;

	UPROPERTY(Transient)
	TObjectPtr<UImage> Disc;

	/** Only of a button that shows the stick. */
	UPROPERTY(Transient)
	TObjectPtr<UImage> StickThumb;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> IconText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> LabelText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CaptionText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> WaitText;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> CountPlate;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CountText;

	/** See ShareRimWith; null for almost all. */
	UPROPERTY(Transient)
	TObjectPtr<UTouchControlWidget> RimNeighbour;

	FIronveilTouchState Look;
	FText OwnCaption;
	ECaptionPlace CaptionPlace = ECaptionPlace::Below;
	FVector2D CaptionSpan = FVector2D(0.0, TNumericLimits<double>::Max());
	TOptional<FLinearColor> SignalColor;

	/** As built, and with the player's size factor on it. */
	float BaseDiameter = 100.f;
	float Diameter = 100.f;
	/** Set from outside (SetTouchRadius); else what its size asks for. */
	TOptional<float> TouchRadius;
	/** 0: the usual share for its size. */
	float IconShare = 0.f;
	int32 ShownCount = 0;
	int32 ShownWait = 0;
	int32 ShownLevel = 0;
	TCHAR ShownIcon = 0;
	bool bBare = false;
	bool bCallsAloud = false;
	bool bPressDone = false;
	/** The finger came down round the ring and has neither lifted nor slid yet: it may still be RimNeighbour's. */
	bool bUndecided = false;

	float PressScale = 1.f;
	/** Seconds since the last press and since the call began; below 0 without one. */
	float EchoAge = -1.f;
	float CallAge = -1.f;
	/** Seconds since a press was refused; below 0 once its reason has gone again. */
	float RefusedAge = -1.f;
	float GuardLeft = 0.f;
	/** Of the finger on it, and of the one it went from under. */
	FRoll Roll;
	FRoll LeftRoll;
};

/**
 * The two buttons of the way down, half as large again as the jump button whose place the first one takes: out of the door
 * and then faster down; and beside it, once the canopy may be opened by hand, the one that opens it. They are two so that a
 * thumb that dives never opens by lifting and pressing again.
 */
UCLASS()
class IRONVEIL_API UTouchDropButtonWidget : public UTouchButtonWidget
{
	GENERATED_BODY()

public:
	enum class EPart : uint8 { Down, Open };
	/** On a safe-area canvas: the touch layer's, or the whole map's over it. */
	static UTouchDropButtonWidget* Add(UWidgetTree* Tree, UCanvasPanel* Canvas, EPart InPart);
	void ShowDrop(const FIronveilHUDViewData& Data, const FIronveilTouchState& State);
	/** What a press on it does now. */
	EIronveilTouchAction GetAction() const;

protected:
	virtual void OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize) override;
	virtual void OnFingerUp() override;

private:
	/** Keeps to the jump button's place, or beside it, wherever the player has put that. */
	void Place();

	EPart Part = EPart::Down;
	bool bInPlane = false;
	FText ShownCaption;
	TCHAR ShownGlyph = 0;
	/** The canvas's size and the settings' revision it was placed by. */
	FVector2D PlacedArea = FVector2D::ZeroVector;
	int32 PlacedRevision = INDEX_NONE;
	/** Pressed while the door was still shut: the press goes out as it opens, if the thumb is still there. */
	bool bWaitsForDoor = false;
	bool bDoorShut = false;
};

/**
 * The move stick at the bottom left; the thumb follows the finger. A finger on the base steers from the base at once; one
 * that lands elsewhere in the left of the screen brings the base under itself, so no touch there is lost. It only reports
 * the finger (OnInputChanged): the controller's FIronveilStickProcessor turns it into walking, running and sprinting, and
 * ShowSprint shows a sprint and a locked run. Pushing past the top lights the sprint lock, and letting go there keeps running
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
	/** A sprint turns the stick's lines to the accent; a locked one parks the thumb at the top until the stick is touched again. */
	void ShowSprint(bool bSprinting, bool bLocked);
	/** Whether the body can run at all now. Where it cannot, the lock is neither offered nor taken, and a run that is locked already shows none. */
	void SetMayLock(bool bInMayLock);
	virtual void SetSizeFactor(float Factor) override;
	/** Where the base's centre sits in the widget, as a fraction of its size (for anchoring it on the screen). */
	FVector2D GetBaseCentreAlignment() const;
	/** Where a thumb at Deflection (base radii, X right, Y forward) would be, in Slate's absolute screen space. */
	FVector2D GetAbsolutePointAt(const FVector2D& Deflection) const;
	/** Held under a thumb that landed away from its place, it lies over this control. */
	bool Covers(const UWidget& Control) const;
	/** Its lock marker steps aside, to the right, for this control. */
	void KeepMarkerOff(UWidget* Control) { MarkerNeighbour = Control; }
	/** The lock marker while it shows, else null. */
	const UWidget* GetShownLockMarker() const { return LockMarker && LockMarker->IsVisible() ? LockMarker.Get() : nullptr; }

protected:
	virtual bool AcceptsTouchAt(const FVector2D& LocalPosition, const FVector2D& LocalSize) const override;
	virtual void OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize) override;
	virtual void OnFingerMove(const FVector2D& LocalPosition, const FVector2D& LocalSize, const FVector2D& ScreenDelta) override;
	virtual void OnFingerUp() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	/** As much of a shift of the base as keeps its ring and its lock marker on the screen, and off the health strip. */
	FVector2D KeepOnScreen(const FVector2D& Shift) const;
	/** Where the lock marker of a base shifted so far stands: over it, or beside MarkerNeighbour. */
	FVector2D GetMarkerShiftFor(const FVector2D& Shift) const;
	void TrackFinger(const FVector2D& LocalPosition);
	/** Letting go now would lock the run. */
	bool IsLockArmed() const { return bPastTop && bMayLock; }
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

	/** The piece of the base's line the push goes towards, turned there. */
	UPROPERTY(Transient)
	TObjectPtr<UImage> Arc;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> LockMarker;

	UPROPERTY(Transient)
	TObjectPtr<UImage> LockDisc;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> LockIcon;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> MarkerNeighbour;

	FVector2D Size = FVector2D::ZeroVector;
	float Radius = 100.f;
	/** How far the held base stands from its resting place: under the finger that landed away from it. */
	FVector2D BaseShift = FVector2D::ZeroVector;
	/** ...and where it is drawn: with SteerCentre, and never over the screen's edge. */
	FVector2D ShownShift = FVector2D::ZeroVector;
	/** The lock marker's own, which stays where it was when the finger landed. */
	FVector2D MarkerShift = FVector2D::ZeroVector;
	/** The point the finger steers from, off the held base's centre: it follows a finger that goes far past the rim. */
	FVector2D SteerCentre = FVector2D::ZeroVector;
	/** The finger's offset from SteerCentre, clamped to the base. */
	FVector2D ThumbOffset = FVector2D::ZeroVector;
	/** The finger is as far past the top as arms the lock. */
	bool bPastTop = false;
	bool bMayLock = false;
	/** The processor's sprint and locked run, as last shown. */
	bool bShownSprint = false;
	bool bShownLocked = false;
	/** Where the finger left the drawn base, thumb and marker, and how much of the way back is left (1 to 0): only for the eye. */
	FVector2D LeftShift = FVector2D::ZeroVector;
	FVector2D LeftThumb = FVector2D::ZeroVector;
	FVector2D LeftMarker = FVector2D::ZeroVector;
	float ReturnLeft = 0.f;
};

/**
 * One carried weapon, drawn by UWeaponCardWidget: the one in hand large with its ammunition, the other smaller. A card and not
 * a round button, because a weapon's side view is wide and its rounds, its spare rounds and its sights want a line to stand on.
 * A tap draws the weapon that is carried and reloads the one in hand; holding the one in hand puts it away.
 */
UCLASS()
class IRONVEIL_API UTouchWeaponCardWidget : public UTouchControlWidget
{
	GENERATED_BODY()

public:
	void Setup(const FVector2D& CardSize);
	void ShowState(const FIronveilTouchState& State);
	void SetView(const FIronveilWeaponSlotView& View, bool bReloading, float ReloadProgress, bool bQuiet);
	/** Takes up at least this width, the weapon at its left end; 0 for no more than the weapon itself. */
	void SetLeastWidth(float Width);

	TFunction<void(bool /*bInHand*/)> OnTapped;
	/** The weapon in hand's card, held long enough to mean it. */
	TFunction<void()> OnHeldLong;

protected:
	virtual void OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize) override;
	virtual void OnFingerUp() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	/** The ground and the frame of a card that calls. */
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	UPROPERTY(Transient)
	TObjectPtr<class UWeaponCardWidget> Card;

	UPROPERTY(Transient)
	TObjectPtr<class USizeBox> Place;
	float LeastWidth = 0.f;
	/** The card's own height: a finger finds it over and under that as well. */
	float DrawnHeight = 0.f;

	bool bInHand = false;
	/** Seconds since a finger landed on the weapon in hand; below 0 once it has been put away, or without one. */
	float HeldSeconds = -1.f;
	/** Seconds since the call began; below 0 without one. */
	float CallAge = -1.f;
};

/**
 * The touch screen's controls: the move stick on the left with the backpack below it; a large fire button (drag it to aim while
 * shooting) with sprint, aim and jump in a column at the right edge, crouch and lie down along the bottom, and reload, heal and
 * the grenade on its inner side, with a small one for the next kind of throwable beside that; above fire the one place for what the
 * moment offers (zoom, revive, take, swap, open); health and the weapon cards along the bottom, either side of the player's own
 * figure. Which of them shows, and how, is decided in one place (IronveilTouchRules); this widget only applies it. Everything
 * goes through AIronveilPlayerController's touch API.
 */
UCLASS()
class IRONVEIL_API UTouchHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Shows and fills the controls for this frame, and sends the stick's value to the controller. */
	void Refresh(const FIronveilHUDViewData& Data);
	/** A minimap in the top right corner: the menu and scoreboard buttons move into a column beside it, and a tap on it opens the full map. */
	void SetMinimapShown(bool bShown);
	/** Where the left fire button stands, as shares of the screen's width and height; nothing while it is not shown. */
	TOptional<FBox2D> GetLeftFireBox() const;
	/** The same for the stick's lock marker. */
	TOptional<FBox2D> GetLockMarkerBox() const;
	/** Where the buttons stand now, for what opens under the same thumb. */
	const IronveilTouchControls::FPlaces& GetPlaces() const { return Places; }
	/** Takes every control from under its finger (a menu is opening); a grenade being aimed is put away. */
	void ReleaseAll();
	/** The control's widget, one of them where there are several; null for one that is not a control of the touch layer's own class (health, the minimap, Leave match). */
	UTouchControlWidget* GetControl(EIronveilTouchControl Control) const;
#if !UE_BUILD_SHIPPING
	/** Development builds: logs where the main controls sit, in layout units (ironveil.Touch layout). */
	void LogLayout() const;
	/** Development builds: logs how the rules have every control now (ironveil.TouchStates). */
	void LogStates() const;
#endif

	/** One of the other healing items was picked after holding the heal button; AIronveilHUD uses it in place of any other. */
	TFunction<void(TSubclassOf<UHealingDefinition> /*Item*/)> OnHealChosen;
	/** Leave Match, tapped twice while the player is out of a match still running; AIronveilHUD decides what leaving shows. */
	TFunction<void()> OnLeaveRequested;

protected:
	virtual void NativeOnInitialized() override;

private:
	void BuildLayout();
	void BuildButtons(UCanvasPanel* Canvas);
	void BuildSystemButtons(UCanvasPanel* Canvas);
	void BuildWeaponBar(UCanvasPanel* Canvas);
	void BuildVitals(UCanvasPanel* Canvas);
	void BuildHealChoices(UCanvasPanel* Canvas);
	/** Puts the rules' answer on every control. */
	void ApplyStates();
	/** What the buttons say and count, once they are shown. */
	void UpdateButtons(const FIronveilHUDViewData& Data);
	void UpdateJump(const FIronveilHUDViewData& Data);
	void UpdateInteract(const FIronveilHUDViewData& Data);
	void UpdateThrow();
	/** Beside the grenade, where nothing stands that is there while a throw is aimed. */
	void PlaceCancelThrow();
	/** The grenade's finger turns the view, except on its way to Cancel; and what it was before the finger set out for there is what a throw called off comes back to. */
	void TurnThrowView(const FVector2D& ScreenDelta);
	/** Is the finger's move straight at Cancel, swift, and long enough to be meant? No is also the start of a new move. */
	bool IsBoundForCancel(const FVector2D& Finger, double Now);
	void GiveBackHeldTurn(AIronveilPlayerController& Controller);
	/** How far the grenade's finger is from Cancel's middle, once it has gone over there and is not just close by; else further than anything. */
	double GetThrowToCancel() const;
	/** What the lift of the grenade's finger does: throw, call off, or nothing for one that only swiped over the button. */
	EIronveilTouchAction ReadThrowLift() const;
	/** A point of Slate's absolute space in layout units of the safe area. */
	FVector2D GetAreaPoint(const FVector2D& ScreenPosition) const;
	void UpdateWeapons(const FIronveilHUDViewData& Data);
	void UpdateVitals(const FIronveilHUDViewData& Data);
	/** Offers the other healing items once the heal button has been held long enough, and lets them go again. */
	void UpdateHealChoices(const FIronveilHUDViewData& Data, float DeltaSeconds);
	/** A widget's box as shares of the screen's width and height; nothing before the first picture. */
	TOptional<FBox2D> GetScreenShare(const UWidget& Widget) const;
	/** So many of them in a column beside the heal button. */
	void PlaceHealChoices(int32 Count);
	void ChooseHeal(int32 Index);
	/** How much of each control is drawn: the player's own opacity, nothing under the held stick, and the stick's own strength. */
	void UpdateOpacity(float DeltaSeconds);
	UTouchButtonWidget* AddButton(UCanvasPanel* Canvas, TCHAR Icon, const FVector2D& Anchor, float Diameter);
	UTouchButtonWidget* AddButton(UCanvasPanel* Canvas, EIronveilTouchSpot Spot);
	/** Lays the controls out as the player set them (UIronveilInterfaceSettings): place, size, opacity. */
	void ApplyInterfaceSettings();
	/** A button that sends one touch action. Its finger also turns the view, once it has rolled DragSlack layout units. */
	void BindAction(UTouchButtonWidget* Button, EIronveilTouchAction Action, float DragSlack);
	/** The two fire buttons are one trigger: it is let go with the last finger on either. */
	void BindFire(UTouchButtonWidget* Button);
	void LetFingerTurnView(UTouchButtonWidget* Button, float DragSlack);
	void SendAction(EIronveilTouchAction Action, bool bPressed);
	AIronveilPlayerController* GetIronveilController() const;
	/** The processor's sprint on the stick (a locked run) and on the sprint button (any sprint). */
	void ShowTouchSprint(const AIronveilPlayerController& Controller);

	/** The rules' answer for this frame. */
	FIronveilTouchStates States;
	/** The safe canvas the controls stand on, and its size as they were last laid out. */
	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> Area;
	FVector2D LaidOutSize = FVector2D::ZeroVector;
	/** The player's layout on it. */
	IronveilTouchControls::FPlaces Places;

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

	/** Sprints while steering, locks a hands-free run with the stick free, or ends a sprint the player asked for (FIronveilStickProcessor::ToggleSprint). */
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

	/** Beside the grenade while a throw is aimed: that finger let go over it, or a tap, puts the grenade away. */
	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> CancelThrowButton;

	/** Hold it to aim, let go to throw. */
	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> GrenadeButton;

	/** The finger on it: when it landed and last moved (the platform's clock), and the nearest it has come to Cancel since the view was marked. */
	struct FThrowFinger
	{
		double LandedAt = 0.0;
		double MovedAt = 0.0;
		double Nearest = 0.0;
		/** Where and when the move it makes now began: where it landed, rested or last turned. */
		FVector2D From = FVector2D::ZeroVector;
		double Since = 0.0;
		/** What that move would have turned the view by from when it was clear that it goes to Cancel, as it came from the screen. */
		FVector2D HeldBack = FVector2D::ZeroVector;
	};
	FThrowFinger ThrowFinger;
	/** The middles of the two, in layout units of the safe area: Cancel has no geometry of its own before it is first drawn. */
	FVector2D GrenadeMiddle = FVector2D::ZeroVector;
	FVector2D CancelMiddle = FVector2D::ZeroVector;

	/** Beside it, towards the middle of the screen: the next kind of throwable carried, which a tap changes over to. */
	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> NextThrowButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> HealButton;

	/** The other healing items carried, in a column beside the heal button while they are offered. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTouchButtonWidget>> HealChoices;
	/** For how many of them the column was laid out: what is found meanwhile must not move them under a thumb. */
	int32 HealChoicesLaidOut = 0;

	/** What HealChoices offer now, in their order. */
	TArray<FIronveilHealView> OfferedHeals;
	/** How long the heal button has been down; below 0 once this press has opened or closed the choices. */
	float HealHeldSeconds = 0.f;
	/** The choices close by themselves after this much longer; 0 while they are closed. */
	float HealChoicesLeft = 0.f;

	/** Revive, stop, take, swap or open: what the player stands at. */
	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> InteractButton;

	/** Beside the inspection panel while spectating: the previous and the next player. */
	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> InspectPreviousButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> InspectNextButton;

	/** In the jump button's place, and larger, on the way down from the plane: jump, then faster down. */
	UPROPERTY(Transient)
	TObjectPtr<UTouchDropButtonWidget> DropButton;

	/** Beside it, while the canopy may be opened by hand. */
	UPROPERTY(Transient)
	TObjectPtr<UTouchDropButtonWidget> OpenButton;

	/** How much of the stick shows: none in the plane, where it steers nothing yet; it comes up with the jump. */
	float StickShare = 1.f;
	/** What the held stick leaves of each of PlacedControls: nothing of one it lies over. */
	TArray<float> CoveredShares;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> ScoreboardButton;

	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> MenuButton;

	/** An invisible button over the minimap (UMapHUDWidget draws it under this layer). */
	UPROPERTY(Transient)
	TObjectPtr<UButton> MapTapArea;

	bool bMinimapShown = false;

	UFUNCTION()
	void HandleMapTapped();

	/** Bottom left while eliminated: leaves the match being watched (OnLeaveRequested), once a second tap has confirmed it. */
	UPROPERTY(Transient)
	TObjectPtr<UButton> LeaveButton;

	IronveilUIStyle::FSecondTap LeaveTap;
	/** How long it has been offered, up to the time it takes its first tap. */
	float LeaveUpSeconds = 0.f;
	/** Brings it up, forgets the question when it is not answered or the button goes. */
	void UpdateLeave(float DeltaSeconds);

	UFUNCTION()
	void HandleLeaveClicked();

	/** Primary, then sidearm. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTouchWeaponCardWidget>> WeaponCards;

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
	FText ShownInteractWord;
	FText ShownJumpWord;
	EIronveilInteraction ShownInteraction = EIronveilInteraction::None;
	uint32 ShownInteractTarget = 0;
	/** Until when (world seconds) jump goes on saying Vault after the wall has gone out of reach. */
	double VaultUntil = 0.0;
};
