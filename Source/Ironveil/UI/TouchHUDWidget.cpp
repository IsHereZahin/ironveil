#include "UI/TouchHUDWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "GameFramework/GameState.h"
#include "Player/IronveilPlayerController.h"
#include "UI/GearWidgets.h"
#include "UI/IronveilHUDWidget.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"
#include "UI/MapWidgets.h"
#include "Widgets/Input/SVirtualJoystick.h"

#if !UE_BUILD_SHIPPING
#include "Core/IronveilLog.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "Misc/CoreDelegates.h"
#include "UObject/UObjectIterator.h"
#endif

#define LOCTEXT_NAMESPACE "IronveilTouchHUD"

namespace
{
	// The layout, after the user's reference (Local/Design/Reference_Controls_and_Gun_UI.png). Anchors are fractions of
	// the safe area; sizes are layout units, which are pixels on a 1080-tall screen and are scaled to any other by the
	// UI's DPI rule. Checked for overlaps on a 20:9 phone screen (2400 x 1080).
	struct FTouchSpot
	{
		FVector2D Anchor;
		float Diameter;
	};
	const FTouchSpot TouchFireSpot{ FVector2D(0.86f, 0.655f), 230.f };
	const FTouchSpot TouchLeftFireSpot{ FVector2D(0.085f, 0.40f), 150.f };
	// The right-hand column: sprint, scope, jump. Crouch and prone along the bottom.
	const FTouchSpot TouchSprintSpot{ FVector2D(0.962f, 0.365f), 96.f };
	const FTouchSpot TouchScopeSpot{ FVector2D(0.948f, 0.53f), 120.f };
	const FTouchSpot TouchJumpSpot{ FVector2D(0.952f, 0.70f), 116.f };
	const FTouchSpot TouchCrouchSpot{ FVector2D(0.848f, 0.885f), 116.f };
	const FTouchSpot TouchProneSpot{ FVector2D(0.94f, 0.885f), 116.f };
	const FTouchSpot TouchZoomSpot{ FVector2D(0.86f, 0.40f), 96.f };
	const FTouchSpot TouchReloadSpot{ FVector2D(0.762f, 0.86f), 100.f };
	const FTouchSpot TouchHealSpot{ FVector2D(0.765f, 0.63f), 100.f };
	const FTouchSpot TouchPickUpSpot{ FVector2D(0.66f, 0.60f), 112.f };
	const FTouchSpot TouchBackpackSpot{ FVector2D(0.048f, 0.87f), 100.f };
	const FTouchSpot TouchSettingsSpot{ FVector2D(0.885f, 0.075f), 76.f };
	const FTouchSpot TouchScoreboardSpot{ FVector2D(0.927f, 0.075f), 76.f };
	const FTouchSpot TouchMenuSpot{ FVector2D(0.969f, 0.075f), 76.f };
	// With a minimap in the corner (the reference layout) the same three stand in a column beside it.
	const FVector2D TouchSettingsBesideMap(0.835f, 0.06f);
	const FVector2D TouchScoreboardBesideMap(0.835f, 0.135f);
	const FVector2D TouchMenuBesideMap(0.835f, 0.21f);
	const FVector2D TouchStickAnchor(0.14f, 0.73f);
	constexpr float TouchStickBaseDiameter = 290.f;
	/** Leave Match, in the bottom-left corner the stick and the bag leave free once the player is out. */
	constexpr float TouchLeaveButtonWidth = 240.f;
	const FVector2D TouchLeaveButtonInset(40.f, -40.f);

	// The weapon bar at the bottom centre: two weapon cards and the grenade slot in a row, the health strip under them.
	const FVector2D TouchWeaponBarAnchor(0.5f, 0.855f);
	const FVector2D TouchCardSize(330.f, 96.f);
	const FVector2D TouchGrenadeSlotSize(104.f, 96.f);
	constexpr float TouchWeaponBarGap = 10.f;
	const FVector2D TouchVitalsAnchor(0.5f, 0.935f);
	constexpr float TouchVitalsBarWidth = 470.f;
	/** Health is the most-read number in a fight: a solid bar and a large figure, not a hairline. */
	constexpr float TouchHealthBarHeight = 12.f;
	constexpr float TouchHealthNumberWidth = 58.f;
	constexpr float TouchGearChipHeight = 34.f;
	/** Health this low turns the strip's number and bar red. */
	constexpr float TouchLowHealthFraction = 0.3f;
	/** An empty slot's icon and frame, dimmed. */
	constexpr float TouchEmptySlotOpacity = 0.4f;

	/** Icons fill this much of a button; font sizes are points, three quarters of a layout unit. */
	constexpr float TouchIconFraction = 0.5f;
	constexpr float TouchPointsPerUnit = 0.75f;
	constexpr float TouchPressedScale = 0.9f;
	constexpr float TouchPressSpeed = 30.f;
	/** A finger landing just outside the drawn disc still counts. */
	constexpr float TouchHitSlop = 1.12f;
	/** How far above the base (in base radii) the finger must go to arm the sprint lock. */
	constexpr float TouchLockArmDistance = 0.45f;
	/** The lock marker appears once the stick is pushed this far forward. */
	constexpr float TouchLockHintFraction = 0.55f;

	USizeBox* MakeTouchSized(UWidgetTree* Tree, UWidget* Child, const FVector2D& Size)
	{
		USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Box->SetWidthOverride(Size.X);
		Box->SetHeightOverride(Size.Y);
		Box->AddChild(Child);
		return Box;
	}

	UOverlaySlot* AddCentredToOverlay(UOverlay* Overlay, UWidget* Child)
	{
		UOverlaySlot* ChildSlot = Overlay->AddChildToOverlay(Child);
		ChildSlot->SetHorizontalAlignment(HAlign_Center);
		ChildSlot->SetVerticalAlignment(VAlign_Center);
		return ChildSlot;
	}

	void SetWidgetShown(UWidget* Widget, bool bShown, ESlateVisibility ShownVisibility = ESlateVisibility::HitTestInvisible)
	{
		const ESlateVisibility Target = bShown ? ShownVisibility : ESlateVisibility::Collapsed;
		if (Widget && Widget->GetVisibility() != Target)
		{
			Widget->SetVisibility(Target);
		}
	}
}

bool IronveilTouchControls::ShouldShow()
{
	return SVirtualJoystick::ShouldDisplayTouchInterface();
}

// ---------------------------------------------------------------------------------------------------------------------
// UTouchControlWidget

void UTouchControlWidget::Release()
{
	if (Finger.IsSet())
	{
		Finger.Reset();
		OnFingerUp();
	}
}

FReply UTouchControlWidget::NativeOnTouchStarted(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	if (Finger.IsSet())
	{
		// One finger per control; a second finger on it does nothing.
		return FReply::Handled();
	}
	const FVector2D Local = InGeometry.AbsoluteToLocal(InGestureEvent.GetScreenSpacePosition());
	if (!AcceptsTouchAt(Local, InGeometry.GetLocalSize()))
	{
		return FReply::Unhandled();
	}
	Finger = InGestureEvent.GetPointerIndex();
	LastScreenPosition = InGestureEvent.GetScreenSpacePosition();
	OnFingerDown(Local, InGeometry.GetLocalSize());
	// Capture keeps this finger's moves and lift coming here even once it slides off the control.
	return FReply::Handled().CaptureMouse(TakeWidget());
}

FReply UTouchControlWidget::NativeOnTouchMoved(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	if (!Finger.IsSet() || Finger.GetValue() != InGestureEvent.GetPointerIndex())
	{
		return FReply::Unhandled();
	}
	const FVector2D ScreenPosition = InGestureEvent.GetScreenSpacePosition();
	OnFingerMove(InGeometry.AbsoluteToLocal(ScreenPosition), InGeometry.GetLocalSize(), ScreenPosition - LastScreenPosition);
	LastScreenPosition = ScreenPosition;
	return FReply::Handled();
}

FReply UTouchControlWidget::NativeOnTouchEnded(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	if (!Finger.IsSet() || Finger.GetValue() != InGestureEvent.GetPointerIndex())
	{
		return FReply::Unhandled();
	}
	Finger.Reset();
	OnFingerUp();
	return FReply::Handled().ReleaseMouseCapture();
}

void UTouchControlWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	Super::NativeOnMouseCaptureLost(CaptureLostEvent);
	if (Finger.IsSet() && Finger.GetValue() == CaptureLostEvent.PointerIndex)
	{
		Finger.Reset();
		OnFingerUp();
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// UTouchButtonWidget

void UTouchButtonWidget::Setup(TCHAR Icon, float InDiameter, bool bWithCaption)
{
	using namespace IronveilUIStyle;

	Diameter = InDiameter;
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	WidgetTree->RootWidget = Column;

	UOverlay* Stack = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	Disc = MakeImage(WidgetTree, EIronveilUITexture::TouchDisc, FVector2D(Diameter));
	AddCentredToOverlay(Stack, Disc);
	ToggleRing = MakeImage(WidgetTree, EIronveilUITexture::Ring, FVector2D(Diameter), AccentColor);
	AddCentredToOverlay(Stack, ToggleRing);
	ToggleRing->SetVisibility(ESlateVisibility::Collapsed);
	if (Icon != 0)
	{
		IconText = MakeIcon(WidgetTree, Icon, Diameter * TouchIconFraction * TouchPointsPerUnit, TextColor);
		// A soft shadow under the white pictogram keeps it crisp over bright sky and sand.
		IconText->SetShadowOffset(FVector2D(0.f, 2.f));
		IconText->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.55f));
		AddCentredToOverlay(Stack, IconText);
	}
	else
	{
		LabelText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading, TextColor);
		AddCentredToOverlay(Stack, LabelText);
	}

	// A count in an accent pill at the top right (medkits carried).
	UBorder* BadgePill = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	BadgePill->SetBrush(MakeRoundedBrush(AccentColor, 0.f));
	BadgePill->SetPadding(FMargin(8.f, 0.f, 8.f, 0.f));
	BadgeText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, OnAccentColor);
	BadgePill->SetContent(BadgeText);
	UOverlaySlot* BadgeSlot = Stack->AddChildToOverlay(BadgePill);
	BadgeSlot->SetHorizontalAlignment(HAlign_Right);
	BadgeSlot->SetVerticalAlignment(VAlign_Top);
	Badge = BadgePill;
	BadgePill->SetVisibility(ESlateVisibility::Collapsed);

	USizeBox* SizedStack = MakeTouchSized(WidgetTree, Stack, FVector2D(Diameter));
	SizedStack->SetRenderTransformPivot(FVector2D(0.5f));
	DiscStack = SizedStack;
	Column->AddChildToVerticalBox(SizedStack)->SetHorizontalAlignment(HAlign_Center);

	if (bWithCaption)
	{
		CaptionText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, TextColor);
		CaptionText->SetShadowOffset(FVector2D(1.f));
		CaptionText->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.8f));
		UVerticalBoxSlot* CaptionSlot = Column->AddChildToVerticalBox(CaptionText);
		CaptionSlot->SetHorizontalAlignment(HAlign_Center);
		CaptionSlot->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
	}

	// The widget itself takes the touches; nothing inside it does.
	Column->SetVisibility(ESlateVisibility::HitTestInvisible);
	SetVisibility(ESlateVisibility::Visible);
}

void UTouchButtonWidget::SetLabel(const FText& Label)
{
	if (LabelText)
	{
		LabelText->SetText(Label);
	}
}

void UTouchButtonWidget::SetCaption(const FText& Caption)
{
	if (CaptionText)
	{
		CaptionText->SetText(Caption);
	}
}

void UTouchButtonWidget::SetToggled(bool bOn)
{
	if (bOn != bToggled)
	{
		bToggled = bOn;
		ApplyLook();
	}
}

void UTouchButtonWidget::SetBadge(int32 Count)
{
	if (Count == ShownBadge)
	{
		return;
	}
	ShownBadge = Count;
	if (BadgeText)
	{
		BadgeText->SetText(FText::AsNumber(Count));
	}
	SetWidgetShown(Badge, Count > 0);
}

void UTouchButtonWidget::SetIcon(TCHAR Icon)
{
	if (IconText && Icon && Icon != ShownIcon)
	{
		ShownIcon = Icon;
		IconText->SetText(UIronveilUIResources::GetIconText(Icon));
	}
}

void UTouchButtonWidget::SetShown(bool bShown)
{
	if (!bShown && IsHeld())
	{
		Release();
	}
	SetWidgetShown(this, bShown, ESlateVisibility::Visible);
}

bool UTouchButtonWidget::AcceptsTouchAt(const FVector2D& LocalPosition, const FVector2D& LocalSize) const
{
	// Round: the disc is centred across the top of the widget (a caption may sit under it).
	const FVector2D Centre(LocalSize.X * 0.5f, Diameter * 0.5f);
	return FVector2D::Distance(LocalPosition, Centre) <= Diameter * 0.5f * TouchHitSlop;
}

void UTouchButtonWidget::OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize)
{
	ApplyLook();
	if (OnPressChanged)
	{
		OnPressChanged(true);
	}
}

void UTouchButtonWidget::OnFingerMove(const FVector2D& LocalPosition, const FVector2D& LocalSize, const FVector2D& ScreenDelta)
{
	if (OnDragged && !ScreenDelta.IsNearlyZero())
	{
		OnDragged(ScreenDelta);
	}
}

void UTouchButtonWidget::OnFingerUp()
{
	ApplyLook();
	if (OnPressChanged)
	{
		OnPressChanged(false);
	}
}

void UTouchButtonWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	const float Target = IsHeld() ? TouchPressedScale : 1.f;
	if (DiscStack && !FMath::IsNearlyEqual(PressScale, Target, 0.001f))
	{
		PressScale = FMath::FInterpTo(PressScale, Target, InDeltaTime, TouchPressSpeed);
		DiscStack->SetRenderScale(FVector2D(PressScale));
	}
}

void UTouchButtonWidget::SetPrimary(bool bInPrimary)
{
	bPrimary = bInPrimary;
	ApplyLook();
}

void UTouchButtonWidget::ApplyLook()
{
	using namespace IronveilUIStyle;

	if (Disc)
	{
		// The brush keeps its size; only the art changes.
		Disc->SetBrushFromTexture(UIronveilUIResources::GetTexture(IsHeld() ? EIronveilUITexture::TouchDiscPressed : EIronveilUITexture::TouchDisc));
		// The white rim takes the accent's warmth and the dark face a hint of it.
		Disc->SetColorAndOpacity(bPrimary ? FLinearColor(1.f, 0.72f, 0.32f, 1.f) : FLinearColor::White);
	}
	SetWidgetShown(ToggleRing, bToggled);
	const FSlateColor ContentColor(bToggled ? AccentColor : TextColor);
	if (IconText)
	{
		IconText->SetColorAndOpacity(ContentColor);
	}
	if (LabelText)
	{
		LabelText->SetColorAndOpacity(ContentColor);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// UTouchStickWidget

void UTouchStickWidget::Setup(float BaseDiameter)
{
	using namespace IronveilUIStyle;

	Radius = BaseDiameter * 0.5f;
	const float Width = BaseDiameter * 1.3f;
	LockZoneHeight = BaseDiameter * 0.6f;
	Size = FVector2D(Width, Width + LockZoneHeight);

	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
	WidgetTree->RootWidget = MakeTouchSized(WidgetTree, Canvas, Size);
	const FVector2D Centre = GetBaseCentre();

	AddToCanvas(Canvas, MakeImage(WidgetTree, EIronveilUITexture::TouchStickBase, FVector2D(BaseDiameter)), FAnchors(0.f), FVector2D(0.5f), Centre);
	// Four small arrow ticks inside the rim, as in the reference.
	struct FArrowTick
	{
		TCHAR Glyph;
		FVector2D Direction;
	};
	const FArrowTick Ticks[] = {
		{ IronveilIcons::ArrowUp, FVector2D(0.f, -1.f) }, { IronveilIcons::ArrowDown, FVector2D(0.f, 1.f) },
		{ IronveilIcons::ArrowLeft, FVector2D(-1.f, 0.f) }, { IronveilIcons::ArrowRight, FVector2D(1.f, 0.f) },
	};
	for (const FArrowTick& Tick : Ticks)
	{
		UTextBlock* Arrow = MakeIcon(WidgetTree, Tick.Glyph, BaseDiameter * 0.11f, FLinearColor(1.f, 1.f, 1.f, 0.55f));
		AddToCanvas(Canvas, Arrow, FAnchors(0.f), FVector2D(0.5f), Centre + Tick.Direction * Radius * 0.8f);
	}
	Thumb = MakeImage(WidgetTree, EIronveilUITexture::TouchStickThumb, FVector2D(BaseDiameter * 0.42f));
	AddToCanvas(Canvas, Thumb, FAnchors(0.f), FVector2D(0.5f), Centre);

	// Above the base: lights up when letting go would lock sprint.
	UOverlay* Marker = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	LockDisc = MakeImage(WidgetTree, EIronveilUITexture::TouchDisc, FVector2D(76.f));
	AddCentredToOverlay(Marker, LockDisc);
	LockIcon = MakeIcon(WidgetTree, IronveilIcons::SprintLock, 76.f * TouchIconFraction * TouchPointsPerUnit, TextColor);
	AddCentredToOverlay(Marker, LockIcon);
	LockMarker = Marker;
	AddToCanvas(Canvas, Marker, FAnchors(0.f), FVector2D(0.5f), FVector2D(Width * 0.5f, LockZoneHeight * 0.45f));

	WidgetTree->RootWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
	SetVisibility(ESlateVisibility::Visible);
	ApplyLook();
}

FVector2D UTouchStickWidget::GetBaseCentre() const
{
	return FVector2D(Size.X * 0.5f, LockZoneHeight + Size.X * 0.5f);
}

FVector2D UTouchStickWidget::GetBaseCentreAlignment() const
{
	return Size.X > 0.f ? GetBaseCentre() / Size : FVector2D(0.5f);
}

FIronveilStickSample UTouchStickWidget::GetSample() const
{
	FIronveilStickSample Sample;
	Sample.bHeld = IsHeld();
	if (Sample.bHeld && Radius > 0.f)
	{
		// Screen Y grows downward, and up the screen is forward.
		Sample.Deflection = FVector2D(ThumbOffset.X, -ThumbOffset.Y) / Radius;
		Sample.bLockArmed = bLockArmed;
	}
	return Sample;
}

void UTouchStickWidget::SetSprintLocked(bool bLocked)
{
	if (bLocked != bShownLocked)
	{
		bShownLocked = bLocked;
		ApplyLook();
	}
}

FVector2D UTouchStickWidget::GetAbsolutePointAt(const FVector2D& Deflection) const
{
	return GetCachedGeometry().LocalToAbsolute(GetBaseCentre() + FVector2D(Deflection.X, -Deflection.Y) * Radius);
}

bool UTouchStickWidget::AcceptsTouchAt(const FVector2D& LocalPosition, const FVector2D& LocalSize) const
{
	// Anywhere near the base; and while running locked, anywhere on the stick, to take back control.
	return bShownLocked || FVector2D::Distance(LocalPosition, GetBaseCentre()) <= Radius * 1.4f;
}

void UTouchStickWidget::OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize)
{
	TrackFinger(LocalPosition);
}

void UTouchStickWidget::OnFingerMove(const FVector2D& LocalPosition, const FVector2D& LocalSize, const FVector2D& ScreenDelta)
{
	TrackFinger(LocalPosition);
}

void UTouchStickWidget::OnFingerUp()
{
	// The finger is already gone (IsHeld is false); the processor reads the arming from the last held sample.
	bLockArmed = false;
	ThumbOffset = FVector2D::ZeroVector;
	ApplyLook();
	NotifyInputChanged();
}

void UTouchStickWidget::TrackFinger(const FVector2D& LocalPosition)
{
	const FVector2D Offset = LocalPosition - GetBaseCentre();
	bLockArmed = Offset.Y < -Radius * (1.f + TouchLockArmDistance) && FMath::Abs(Offset.X) < Radius;
	ThumbOffset = Offset.GetClampedToMaxSize(Radius);
	ApplyLook();
	NotifyInputChanged();
}

void UTouchStickWidget::NotifyInputChanged() const
{
	if (OnInputChanged)
	{
		OnInputChanged(GetSample());
	}
}

void UTouchStickWidget::ApplyLook()
{
	using namespace IronveilUIStyle;

	if (Thumb)
	{
		// A locked run parks the thumb at the top, where the finger let go.
		const FVector2D Resting = bShownLocked ? FVector2D(0.f, -Radius) : FVector2D::ZeroVector;
		Thumb->SetRenderTranslation(IsHeld() ? ThumbOffset : Resting);
	}
	const bool bLit = bLockArmed || bShownLocked;
	SetWidgetShown(LockMarker, bLit || (IsHeld() && ThumbOffset.Y < -Radius * TouchLockHintFraction));
	if (LockDisc)
	{
		// Armed or locked shows as a solid accent disc, readable over any background.
		LockDisc->SetBrushFromTexture(UIronveilUIResources::GetTexture(bLit ? EIronveilUITexture::SoftDisc : EIronveilUITexture::TouchDisc));
		LockDisc->SetColorAndOpacity(bLit ? AccentColor : FLinearColor::White);
	}
	if (LockIcon)
	{
		LockIcon->SetColorAndOpacity(FSlateColor(bLit ? OnAccentColor : TextColor));
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// UTouchWeaponCardWidget

void UTouchWeaponCardWidget::Setup(const FVector2D& CardSize)
{
	Card = WidgetTree->ConstructWidget<UWeaponCardWidget>(UWeaponCardWidget::StaticClass());
	Card->Setup(CardSize);
	Card->SetRenderTransformPivot(FVector2D(0.5f));
	WidgetTree->RootWidget = Card;
	SetVisibility(ESlateVisibility::Visible);
}

void UTouchWeaponCardWidget::SetView(const FIronveilWeaponSlotView& View, bool bReloading, float ReloadProgress)
{
	if (Card)
	{
		Card->SetView(View, bReloading, ReloadProgress);
	}
}

void UTouchWeaponCardWidget::OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize)
{
	SetRenderScale(FVector2D(0.95f));
	if (OnTapped)
	{
		OnTapped();
	}
}

void UTouchWeaponCardWidget::OnFingerUp()
{
	SetRenderScale(FVector2D(1.f));
}

// ---------------------------------------------------------------------------------------------------------------------
// UTouchThrowSlotWidget

void UTouchThrowSlotWidget::Setup(const FVector2D& SlotSize)
{
	using namespace IronveilUIStyle;

	// The card with the throwable chosen (its pictogram, the count at the corner), and the chevron above it: T, or the
	// bag, chooses another. The pictogram alone names it; a word under 13 pt would not read on a phone.
	UOverlay* Stack = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Card->SetPadding(FMargin(7.f, 4.f, 7.f, 5.f));
	UOverlay* CardContent = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	Card->SetContent(CardContent);
	IconText = MakeIcon(WidgetTree, IronveilIcons::Grenade, 54.f, TextColor);
	IconText->SetShadowOffset(FVector2D(0.f, 2.f));
	IconText->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.5f));
	AddCentredToOverlay(CardContent, IconText);
	CountText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall, TextColor);
	UOverlaySlot* CountSlot = CardContent->AddChildToOverlay(CountText);
	CountSlot->SetHorizontalAlignment(HAlign_Right);
	CountSlot->SetVerticalAlignment(VAlign_Bottom);
	UOverlaySlot* CardSlot = Stack->AddChildToOverlay(MakeTouchSized(WidgetTree, Card, SlotSize));
	CardSlot->SetVerticalAlignment(VAlign_Bottom);
	UOverlaySlot* ChevronSlot = Stack->AddChildToOverlay(MakeIcon(WidgetTree, IronveilIcons::ArrowUp, 30.f, TextColor));
	ChevronSlot->SetHorizontalAlignment(HAlign_Center);
	ChevronSlot->SetVerticalAlignment(VAlign_Top);
	ChevronSlot->SetPadding(FMargin(0.f, -34.f, 0.f, 0.f));
	Content = Stack;
	Stack->SetRenderTransformPivot(FVector2D(0.5f));
	Stack->SetVisibility(ESlateVisibility::HitTestInvisible);
	WidgetTree->RootWidget = Stack;
	SetVisibility(ESlateVisibility::Visible);
	ApplyLook();
}

void UTouchThrowSlotWidget::SetThrowable(TCHAR Glyph)
{
	if (Glyph && Glyph != ShownGlyph)
	{
		ShownGlyph = Glyph;
		IconText->SetText(UIronveilUIResources::GetIconText(Glyph));
	}
}

void UTouchThrowSlotWidget::SetCount(int32 Count)
{
	if (Count == ShownCount)
	{
		return;
	}
	ShownCount = Count;
	CountText->SetText(FText::AsNumber(FMath::Max(Count, 0)));
	if (Count <= 0 && IsHeld())
	{
		Release();
	}
	ApplyLook();
}

bool UTouchThrowSlotWidget::AcceptsTouchAt(const FVector2D& LocalPosition, const FVector2D& LocalSize) const
{
	return ShownCount > 0;
}

void UTouchThrowSlotWidget::OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize)
{
	ApplyLook();
	if (OnPressChanged)
	{
		OnPressChanged(true);
	}
}

void UTouchThrowSlotWidget::OnFingerMove(const FVector2D& LocalPosition, const FVector2D& LocalSize, const FVector2D& ScreenDelta)
{
	if (OnDragged && !ScreenDelta.IsNearlyZero())
	{
		OnDragged(ScreenDelta);
	}
}

void UTouchThrowSlotWidget::OnFingerUp()
{
	ApplyLook();
	if (OnPressChanged)
	{
		OnPressChanged(false);
	}
}

void UTouchThrowSlotWidget::ApplyLook()
{
	using namespace IronveilUIStyle;

	// Held: the bright edge of a weapon in hand. None carried: greyed out like a placeholder.
	const bool bHeld = IsHeld();
	Card->SetBrush(bHeld
		? MakeRoundedBrush(FLinearColor(PanelRaisedColor.R, PanelRaisedColor.G, PanelRaisedColor.B, 0.8f), SmallCornerRadius, AccentColor, 2.f)
		: MakeRoundedBrush(FLinearColor(PanelColor.R, PanelColor.G, PanelColor.B, 0.55f), SmallCornerRadius, Lighten(PanelColor, 0.25f), 1.f));
	Content->SetRenderOpacity(ShownCount > 0 ? 1.f : TouchEmptySlotOpacity);
	Content->SetRenderScale(FVector2D(bHeld ? 0.95f : 1.f));
}

// ---------------------------------------------------------------------------------------------------------------------
// UTouchHUDWidget

void UTouchHUDWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (!WidgetTree->RootWidget)
	{
		BuildLayout();
	}
	// Only the controls take touches; the rest of the screen stays free for drag-to-look.
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
}

UTouchButtonWidget* UTouchHUDWidget::AddButton(UCanvasPanel* Canvas, TCHAR Icon, const FVector2D& Anchor, float Diameter, bool bWithCaption)
{
	UTouchButtonWidget* Button = WidgetTree->ConstructWidget<UTouchButtonWidget>(UTouchButtonWidget::StaticClass());
	Button->Setup(Icon, Diameter, bWithCaption);
	// A caption hangs under the disc, so the disc's centre sits higher in the widget.
	IronveilUIStyle::AddToCanvas(Canvas, Button, FAnchors(Anchor.X, Anchor.Y), FVector2D(0.5f, bWithCaption ? 0.36f : 0.5f), FVector2D::ZeroVector);
	AllControls.Add(Button);
	return Button;
}

void UTouchHUDWidget::SetMinimapShown(bool bShown)
{
	auto MoveTo = [](UWidget* Widget, const FVector2D& Anchor)
	{
		if (UCanvasPanelSlot* CanvasSlot = Widget ? Cast<UCanvasPanelSlot>(Widget->Slot) : nullptr)
		{
			CanvasSlot->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
		}
	};
	MoveTo(SettingsButton, bShown ? TouchSettingsBesideMap : TouchSettingsSpot.Anchor);
	MoveTo(ScoreboardButton, bShown ? TouchScoreboardBesideMap : TouchScoreboardSpot.Anchor);
	MoveTo(MenuButton, bShown ? TouchMenuBesideMap : TouchMenuSpot.Anchor);
	if (MapTapArea && MapTapArea->GetParent())
	{
		MapTapArea->GetParent()->SetVisibility(bShown ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
}

void UTouchHUDWidget::HandleMapTapped()
{
	if (AIronveilPlayerController* Controller = GetIronveilController())
	{
		Controller->HandleTouchAction(EIronveilTouchAction::Map, true);
	}
}

void UTouchHUDWidget::BindAction(UTouchButtonWidget* Button, EIronveilTouchAction Action, bool bAimsWhileHeld)
{
	Button->OnPressChanged = [this, Action](bool bPressed)
	{
		// The controller ends the stick's sprint for the actions that lower the run (HandleTouchAction).
		if (AIronveilPlayerController* Controller = GetIronveilController())
		{
			Controller->HandleTouchAction(Action, bPressed);
		}
	};
	if (bAimsWhileHeld)
	{
		Button->OnDragged = [this](const FVector2D& ScreenDelta)
		{
			if (AIronveilPlayerController* Controller = GetIronveilController())
			{
				Controller->AddTouchLook(ScreenDelta);
			}
		};
	}
}

void UTouchHUDWidget::BuildLayout()
{
	using namespace IronveilUIStyle;

	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;
	Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	UCanvasPanel* Canvas = AddSafeCanvas(WidgetTree, Root);
	Canvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	Stick = WidgetTree->ConstructWidget<UTouchStickWidget>(UTouchStickWidget::StaticClass());
	Stick->Setup(TouchStickBaseDiameter);
	AddToCanvas(Canvas, Stick, FAnchors(TouchStickAnchor.X, TouchStickAnchor.Y), Stick->GetBaseCentreAlignment(), FVector2D::ZeroVector);
	AllControls.Add(Stick);
	// Every touch event goes straight to the controller, which moves the character by it before this frame's movement
	// (the HUD's own tick comes after movement, a frame too late).
	Stick->OnInputChanged = [this](const FIronveilStickSample& Sample)
	{
		if (AIronveilPlayerController* Controller = GetIronveilController())
		{
			Controller->SetTouchStick(Sample);
			ShowTouchSprint(*Controller);
		}
	};

	FireButton = AddButton(Canvas, IronveilIcons::Fire, TouchFireSpot.Anchor, TouchFireSpot.Diameter);
	BindAction(FireButton, EIronveilTouchAction::Fire, /*bAimsWhileHeld*/ true);
	LeftFireButton = AddButton(Canvas, IronveilIcons::Fire, TouchLeftFireSpot.Anchor, TouchLeftFireSpot.Diameter);
	BindAction(LeftFireButton, EIronveilTouchAction::Fire, /*bAimsWhileHeld*/ true);
	FireButton->SetPrimary(true);
	LeftFireButton->SetPrimary(true);

	ScopeButton = AddButton(Canvas, IronveilIcons::Scope, TouchScopeSpot.Anchor, TouchScopeSpot.Diameter);
	BindAction(ScopeButton, EIronveilTouchAction::Scope);
	SprintButton = AddButton(Canvas, IronveilIcons::Sprint, TouchSprintSpot.Anchor, TouchSprintSpot.Diameter);
	SprintButton->OnPressChanged = [this](bool bPressed)
	{
		AIronveilPlayerController* Controller = GetIronveilController();
		if (bPressed && Controller)
		{
			Controller->ToggleTouchSprint();
			ShowTouchSprint(*Controller);
		}
	};
	ZoomButton = AddButton(Canvas, 0, TouchZoomSpot.Anchor, TouchZoomSpot.Diameter);
	BindAction(ZoomButton, EIronveilTouchAction::Zoom);
	JumpButton = AddButton(Canvas, IronveilIcons::Jump, TouchJumpSpot.Anchor, TouchJumpSpot.Diameter);
	BindAction(JumpButton, EIronveilTouchAction::Jump);
	// Either side of the inspection panel (bottom middle) while spectating.
	InspectPreviousButton = AddButton(Canvas, IronveilIcons::Previous, FVector2D(0.335f, 0.86f), 104.f);
	BindAction(InspectPreviousButton, EIronveilTouchAction::InspectPrevious);
	InspectNextButton = AddButton(Canvas, IronveilIcons::Next, FVector2D(0.665f, 0.86f), 104.f);
	BindAction(InspectNextButton, EIronveilTouchAction::InspectNext);
	VaultButton = AddButton(Canvas, IronveilIcons::Jump, TouchJumpSpot.Anchor, TouchJumpSpot.Diameter, /*bWithCaption*/ true);
	BindAction(VaultButton, EIronveilTouchAction::Jump);
	VaultButton->SetCaption(LOCTEXT("VaultCaption", "Vault"));
	VaultButton->SetToggled(true);
	CrouchButton = AddButton(Canvas, IronveilIcons::Crouch, TouchCrouchSpot.Anchor, TouchCrouchSpot.Diameter);
	BindAction(CrouchButton, EIronveilTouchAction::Crouch);
	ProneButton = AddButton(Canvas, IronveilIcons::Prone, TouchProneSpot.Anchor, TouchProneSpot.Diameter);
	BindAction(ProneButton, EIronveilTouchAction::Prone);
	BackpackButton = AddButton(Canvas, IronveilIcons::Backpack, TouchBackpackSpot.Anchor, TouchBackpackSpot.Diameter);
	BindAction(BackpackButton, EIronveilTouchAction::Bag);
	ReloadButton = AddButton(Canvas, IronveilIcons::Reload, TouchReloadSpot.Anchor, TouchReloadSpot.Diameter);
	BindAction(ReloadButton, EIronveilTouchAction::Reload);
	HealButton = AddButton(Canvas, IronveilIcons::Medkit, TouchHealSpot.Anchor, TouchHealSpot.Diameter);
	BindAction(HealButton, EIronveilTouchAction::Heal);
	PickUpButton = AddButton(Canvas, IronveilIcons::PickUp, TouchPickUpSpot.Anchor, TouchPickUpSpot.Diameter, /*bWithCaption*/ true);
	BindAction(PickUpButton, EIronveilTouchAction::PickUp);

	SettingsButton = AddButton(Canvas, IronveilIcons::Settings, TouchSettingsSpot.Anchor, TouchSettingsSpot.Diameter);
	SettingsButton->OnPressChanged = [this](bool bPressed)
	{
		if (bPressed && OnSettingsRequested)
		{
			OnSettingsRequested();
		}
	};
	ScoreboardButton = AddButton(Canvas, IronveilIcons::Leaderboard, TouchScoreboardSpot.Anchor, TouchScoreboardSpot.Diameter);
	BindAction(ScoreboardButton, EIronveilTouchAction::Scoreboard);
	MenuButton = AddButton(Canvas, IronveilIcons::Pause, TouchMenuSpot.Anchor, TouchMenuSpot.Diameter);
	BindAction(MenuButton, EIronveilTouchAction::Menu);

	MapTapArea = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
	FButtonStyle Invisible;
	Invisible.Normal.DrawAs = ESlateBrushDrawType::NoDrawType;
	Invisible.Hovered.DrawAs = ESlateBrushDrawType::NoDrawType;
	Invisible.Pressed.DrawAs = ESlateBrushDrawType::NoDrawType;
	Invisible.Disabled.DrawAs = ESlateBrushDrawType::NoDrawType;
	MapTapArea->SetStyle(Invisible);
	MapTapArea->SetTouchMethod(EButtonTouchMethod::PreciseTap);
	MapTapArea->OnClicked.AddDynamic(this, &ThisClass::HandleMapTapped);
	USizeBox* MapTapBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	MapTapBox->SetWidthOverride(UMapHUDWidget::MinimapSize);
	MapTapBox->SetHeightOverride(UMapHUDWidget::MinimapSize);
	MapTapBox->SetContent(MapTapArea);
	IronveilUIStyle::AddToCanvas(Canvas, MapTapBox, FAnchors(1.f, 0.f), FVector2D(1.f, 0.f), FVector2D(-UMapHUDWidget::MinimapOffset.X, UMapHUDWidget::MinimapOffset.Y));
	MapTapBox->SetVisibility(ESlateVisibility::Collapsed);

	LeaveButton = MakeButton(WidgetTree, LOCTEXT("LeaveMatch", "Leave Match"), EButtonStyle::Secondary, IronveilIcons::Leave, TouchLeaveButtonWidth);
	// A tap, not a press: a thumb sliding across the corner must not take the player out of the match.
	LeaveButton->SetTouchMethod(EButtonTouchMethod::PreciseTap);
	LeaveButton->OnClicked.AddDynamic(this, &ThisClass::HandleLeaveClicked);
	AddToCanvas(Canvas, LeaveButton, FAnchors(0.f, 1.f), FVector2D(0.f, 1.f), TouchLeaveButtonInset);
	LeaveButton->SetVisibility(ESlateVisibility::Collapsed);

	BuildWeaponBar(Canvas);
}

void UTouchHUDWidget::HandleLeaveClicked()
{
	if (OnLeaveRequested)
	{
		OnLeaveRequested();
	}
}

void UTouchHUDWidget::BuildWeaponBar(UCanvasPanel* Canvas)
{
	using namespace IronveilUIStyle;

	// The two weapon cards and the grenade slot, centred as one row.
	UHorizontalBox* Bar = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	for (int32 Index = 0; Index < 2; ++Index)
	{
		UTouchWeaponCardWidget* WeaponCard = WidgetTree->ConstructWidget<UTouchWeaponCardWidget>(UTouchWeaponCardWidget::StaticClass());
		WeaponCard->Setup(TouchCardSize);
		Bar->AddChildToHorizontalBox(WeaponCard)->SetPadding(FMargin(0.f, 0.f, TouchWeaponBarGap, 0.f));
		const EIronveilTouchAction Equip = Index == 0 ? EIronveilTouchAction::EquipPrimary : EIronveilTouchAction::EquipSidearm;
		WeaponCard->OnTapped = [this, Equip]()
		{
			if (AIronveilPlayerController* Controller = GetIronveilController())
			{
				Controller->HandleTouchAction(Equip, true);
			}
		};
		WeaponCards.Add(WeaponCard);
		AllControls.Add(WeaponCard);
	}

	// The grenade slot: hold to aim, release to throw.
	GrenadeSlot = WidgetTree->ConstructWidget<UTouchThrowSlotWidget>(UTouchThrowSlotWidget::StaticClass());
	GrenadeSlot->Setup(TouchGrenadeSlotSize);
	GrenadeSlot->OnPressChanged = [this](bool bPressed)
	{
		if (AIronveilPlayerController* Controller = GetIronveilController())
		{
			Controller->HandleTouchAction(EIronveilTouchAction::Throw, bPressed);
		}
	};
	GrenadeSlot->OnDragged = [this](const FVector2D& ScreenDelta)
	{
		if (AIronveilPlayerController* Controller = GetIronveilController())
		{
			Controller->AddTouchLook(ScreenDelta);
		}
	};
	AllControls.Add(GrenadeSlot);
	Bar->AddChildToHorizontalBox(GrenadeSlot)->SetVerticalAlignment(VAlign_Bottom);
	Bar->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	AddToCanvas(Canvas, Bar, FAnchors(TouchWeaponBarAnchor.X, TouchWeaponBarAnchor.Y), FVector2D(0.5f), FVector2D::ZeroVector);

	// Under the row: the helmet and vest worn (level and what is left), the health number and a long thin bar, then a
	// heal in use while it runs.
	UVerticalBox* Vitals = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBox* HealthRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	GearStatus = WidgetTree->ConstructWidget<UGearStatusWidget>(UGearStatusWidget::StaticClass());
	GearStatus->Setup(TouchGearChipHeight, /*bWithBag*/ false);
	UHorizontalBoxSlot* GearSlot = HealthRow->AddChildToHorizontalBox(GearStatus);
	GearSlot->SetVerticalAlignment(VAlign_Center);
	GearSlot->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
	UHorizontalBoxSlot* HeartSlot = HealthRow->AddChildToHorizontalBox(MakeIcon(WidgetTree, IronveilIcons::Health, 18.f, TextColor));
	HeartSlot->SetVerticalAlignment(VAlign_Center);
	HeartSlot->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
	HealthNumber = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall, TextColor);
	HealthNumber->SetShadowOffset(FVector2D(1.f));
	HealthNumber->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.7f));
	UHorizontalBoxSlot* NumberSlot = HealthRow->AddChildToHorizontalBox(MakeTouchSized(WidgetTree, HealthNumber, FVector2D(TouchHealthNumberWidth, TouchHealthBarHeight * 2.6f)));
	NumberSlot->SetVerticalAlignment(VAlign_Center);
	HealthBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	// A dark track under the fill, so the bar reads over bright ground and sky alike.
	StyleProgressBar(HealthBar, FLinearColor(0.f, 0.f, 0.f, 0.62f));
	HealthBar->SetFillColorAndOpacity(TextColor);
	// Cut into four segments, as a soldier's HUD reads health at a glance.
	UOverlay* HealthTrack = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	UOverlaySlot* TrackBarSlot = HealthTrack->AddChildToOverlay(HealthBar);
	TrackBarSlot->SetHorizontalAlignment(HAlign_Fill);
	TrackBarSlot->SetVerticalAlignment(VAlign_Fill);
	UHorizontalBox* Segments = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	constexpr int32 HealthSegments = 4;
	for (int32 Segment = 0; Segment < HealthSegments; ++Segment)
	{
		UBorder* Gap = MakeFill(WidgetTree, FLinearColor::Transparent);
		Segments->AddChildToHorizontalBox(Gap)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		if (Segment + 1 < HealthSegments)
		{
			Segments->AddChildToHorizontalBox(MakeTouchSized(WidgetTree, MakeFill(WidgetTree, FLinearColor(0.f, 0.f, 0.f, 0.8f)), FVector2D(3.f, TouchHealthBarHeight)));
		}
	}
	UOverlaySlot* SegmentsSlot = HealthTrack->AddChildToOverlay(Segments);
	SegmentsSlot->SetHorizontalAlignment(HAlign_Fill);
	SegmentsSlot->SetVerticalAlignment(VAlign_Fill);
	HealthRow->AddChildToHorizontalBox(MakeTouchSized(WidgetTree, HealthTrack, FVector2D(TouchVitalsBarWidth, TouchHealthBarHeight)))->SetVerticalAlignment(VAlign_Center);
	Vitals->AddChildToVerticalBox(HealthRow);
	auto AddThinBar = [this, Vitals](const FLinearColor& Color) -> UProgressBar*
	{
		UProgressBar* Thin = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
		StyleProgressBar(Thin);
		Thin->SetFillColorAndOpacity(Color);
		UVerticalBoxSlot* ThinSlot = Vitals->AddChildToVerticalBox(MakeTouchSized(WidgetTree, Thin, FVector2D(TouchVitalsBarWidth, 4.f)));
		ThinSlot->SetHorizontalAlignment(HAlign_Right);
		ThinSlot->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
		Thin->SetVisibility(ESlateVisibility::Collapsed);
		return Thin;
	};
	HealingBar = AddThinBar(HealthColor);
	Vitals->SetVisibility(ESlateVisibility::HitTestInvisible);
	VitalsStrip = Vitals;
	AddToCanvas(Canvas, Vitals, FAnchors(TouchVitalsAnchor.X, TouchVitalsAnchor.Y), FVector2D(0.5f, 0.f), FVector2D::ZeroVector);
}

AIronveilPlayerController* UTouchHUDWidget::GetIronveilController() const
{
	return Cast<AIronveilPlayerController>(GetOwningPlayer());
}

void UTouchHUDWidget::Refresh(const FIronveilHUDViewData& Data)
{
	AIronveilPlayerController* Controller = GetIronveilController();
	const bool bAlive = Data.bAlive;
	const bool bScoped = bAlive && Data.bScoped;
	// Through the scope only the stick, fire, scope and zoom stay, so the view is clear.
	// Knocked down, only the stick is left: no weapon, no stance, nothing to pick up.
	const bool bFullSet = bAlive && !bScoped && !Data.bKnockedDown;

	if (!bAlive && Stick)
	{
		Stick->Release();
		if (Controller)
		{
			Controller->ResetTouchStick();
		}
	}
	SetWidgetShown(Stick, bAlive, ESlateVisibility::Visible);
	SetWidgetShown(LeaveButton, IsOutOfRunningMatch(Data), ESlateVisibility::Visible);
	IronveilUIStyle::UpdatePressFeedback(LeaveButton, GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.f);

	// Dead, the arrows beside the spectator panel pick who to watch: a fire button on a death screen reads as a bug.
	FireButton->SetShown(bAlive);
	ScopeButton->SetShown(bAlive);
	ScopeButton->SetToggled(bAlive && Data.bAiming);
	LeftFireButton->SetShown(bAlive && (!Controller || Controller->GetControlSettings().bLeftFireButton));

	ZoomButton->SetShown(bScoped && Data.bScopeCanZoom);
	const FText ZoomLabel = FText::Format(LOCTEXT("ZoomLabel", "{0}×"), FText::AsNumber(FMath::RoundToInt(Data.ScopeZoom)));
	if (!ZoomLabel.EqualTo(ShownZoomLabel))
	{
		ShownZoomLabel = ZoomLabel;
		ZoomButton->SetLabel(ZoomLabel);
	}

	SprintButton->SetShown(bFullSet);
	JumpButton->SetShown(bFullSet && !Data.bCanVault);
	InspectPreviousButton->SetShown(Data.bSpectating && Data.SpectateCount > 1);
	InspectNextButton->SetShown(Data.bSpectating && Data.SpectateCount > 1);
	// The vault button breathes a little, so the chance to vault catches the eye without shouting.
	VaultButton->SetShown(bFullSet && Data.bCanVault);
	if (Data.bCanVault && GetWorld())
	{
		const float Pulse = 1.f + 0.06f * FMath::Sin(GetWorld()->GetRealTimeSeconds() * 6.f);
		VaultButton->SetRenderScale(FVector2D(Pulse));
	}
	CrouchButton->SetShown(bFullSet);
	ProneButton->SetShown(bFullSet);
	BackpackButton->SetShown(bFullSet);
	// The bag's level as its badge.
	BackpackButton->SetBadge(Data.BagLevel);
	CrouchButton->SetToggled(Data.bCrouched);
	ProneButton->SetToggled(Data.bProne);
	ReloadButton->SetShown(bFullSet);
	ReloadButton->SetToggled(Data.bReloading);

	HealButton->SetShown(bFullSet && (Data.HealingItems > 0 || Data.bHealing));
	HealButton->SetBadge(Data.HealingItems);
	HealButton->SetToggled(Data.bHealing);
	if (Data.HealGlyph)
	{
		HealButton->SetIcon(Data.HealGlyph);
	}

	// The one context button: revive a teammate, stop reviving, open a loot box, swap for a weapon.
	PickUpButton->SetShown((bFullSet || Data.bReviving) && !Data.InteractCaption.IsEmpty());
	if (!Data.InteractCaption.EqualTo(ShownInteractCaption))
	{
		ShownInteractCaption = Data.InteractCaption;
		PickUpButton->SetCaption(Data.InteractCaption);
	}

	for (int32 Index = 0; Index < WeaponCards.Num(); ++Index)
	{
		const FIronveilWeaponSlotView& SlotView = Data.WeaponSlots[Index];
		const bool bShown = bFullSet && SlotView.bCarried;
		if (!bShown && WeaponCards[Index]->IsHeld())
		{
			WeaponCards[Index]->Release();
		}
		SetWidgetShown(WeaponCards[Index], bShown, ESlateVisibility::Visible);
		if (bShown)
		{
			WeaponCards[Index]->SetView(SlotView, Data.bReloading, Data.ReloadProgress);
		}
	}
	SetWidgetShown(GrenadeSlot, bFullSet, ESlateVisibility::Visible);
	if (!bFullSet && GrenadeSlot->IsHeld())
	{
		GrenadeSlot->Release();
	}
	GrenadeSlot->SetCount(Data.Throwables);
	GrenadeSlot->SetThrowable(Data.ThrowGlyph);
	UpdateVitals(Data);

	if (Controller && Stick)
	{
		// The touch events already sent the finger; once a frame again, so a lost event can never leave the stick stuck.
		Controller->SetTouchStick(Stick->GetSample());
		ShowTouchSprint(*Controller);
	}
}

bool UTouchHUDWidget::IsOutOfRunningMatch(const FIronveilHUDViewData& Data) const
{
	const UWorld* World = GetWorld();
	const AGameState* GameState = World ? World->GetGameState<AGameState>() : nullptr;
	return !Data.bAlive && GameState && GameState->IsMatchInProgress();
}

void UTouchHUDWidget::ShowTouchSprint(const AIronveilPlayerController& Controller)
{
	const FIronveilStickProcessor& StickState = Controller.GetTouchStick();
	if (Stick)
	{
		Stick->SetSprintLocked(StickState.IsLocked());
	}
	if (SprintButton)
	{
		SprintButton->SetToggled(StickState.IsSprintRequested());
	}
}

void UTouchHUDWidget::UpdateVitals(const FIronveilHUDViewData& Data)
{
	using namespace IronveilUIStyle;

	SetWidgetShown(VitalsStrip, Data.bAlive);
	if (!Data.bAlive)
	{
		return;
	}
	const bool bLow = Data.HealthNormalized <= TouchLowHealthFraction;
	HealthNumber->SetText(FText::AsNumber(FMath::CeilToInt(Data.Health)));
	HealthNumber->SetColorAndOpacity(FSlateColor(bLow ? DangerColor : TextColor));
	HealthBar->SetPercent(Data.HealthNormalized);
	HealthBar->SetFillColorAndOpacity(bLow ? DangerColor : TextColor);
	GearStatus->SetView(Data.HelmetLevel, Data.HelmetLeft, Data.VestLevel, Data.VestLeft, Data.BagLevel);
	SetWidgetShown(HealingBar, Data.bHealing);
	HealingBar->SetPercent(Data.HealingProgress);
}

void UTouchHUDWidget::ReleaseAll()
{
	for (UTouchControlWidget* Control : AllControls)
	{
		if (Control)
		{
			Control->Release();
		}
	}
	if (AIronveilPlayerController* Controller = GetIronveilController())
	{
		Controller->ResetTouchStick();
		ShowTouchSprint(*Controller);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Scripted touches (development builds): unattended PC runs press the stick and the buttons with ironveil.Touch.

#if !UE_BUILD_SHIPPING
void UTouchHUDWidget::LogLayout() const
{
	// One layout unit (of the 1080-tall layout) in absolute pixels: the layer fills the viewport at the layout's scale.
	const FGeometry& Layer = GetCachedGeometry();
	const float Unit = FMath::Max(Layer.Scale, UE_KINDA_SMALL_NUMBER);
	const FVector2D Origin = Layer.GetAbsolutePosition();
	const FVector2D LayerSize = FVector2D(Layer.GetAbsoluteSize()) / Unit;
	UE_LOG(LogIronveil, Log, TEXT("TouchLayout|screen|0|0|%.0f|%.0f"), LayerSize.X, LayerSize.Y);
	auto LogControl = [&](const TCHAR* Name, const UWidget* Widget)
	{
		if (!Widget || !Widget->IsVisible())
		{
			UE_LOG(LogIronveil, Log, TEXT("TouchLayout|%s|hidden"), Name);
			return;
		}
		const FGeometry& Geometry = Widget->GetCachedGeometry();
		const FVector2D TopLeft = (FVector2D(Geometry.GetAbsolutePosition()) - Origin) / Unit;
		const FVector2D ControlSize = FVector2D(Geometry.GetAbsoluteSize()) / Unit;
		UE_LOG(LogIronveil, Log, TEXT("TouchLayout|%s|%.0f|%.0f|%.0f|%.0f"), Name, TopLeft.X, TopLeft.Y, ControlSize.X, ControlSize.Y);
	};
	LogControl(TEXT("stick"), Stick);
	LogControl(TEXT("backpack"), BackpackButton);
	LogControl(TEXT("reload"), ReloadButton);
	LogControl(TEXT("bar"), WeaponCards.IsEmpty() ? nullptr : WeaponCards[0]->GetParent());
	LogControl(TEXT("vitals"), VitalsStrip);
	LogControl(TEXT("leave"), LeaveButton);
	LogControl(TEXT("previous"), InspectPreviousButton);
	LogControl(TEXT("next"), InspectNextButton);
}

namespace
{
	/** The last touch index Slate takes (the faked mouse uses CursorPointerIndex, the next): clear of real fingers. */
	constexpr int32 ScriptedFinger = ETouchIndex::Touch10;

	TArray<TFunction<void()>> PendingScriptedTouches;
	FDelegateHandle ScriptedTouchHandle;

	/**
	 * Delivers a scripted touch when the next frame samples input, just before Slate polls the devices and the world
	 * ticks: where a phone's touches arrive. A PC mouse reaches Slate only after the world tick, so this is how a PC run
	 * measures the phone's frame order. Bound once and never removed, so it never unbinds while it broadcasts.
	 */
	void QueueScriptedTouch(TFunction<void()> Touch)
	{
		if (!ScriptedTouchHandle.IsValid())
		{
			ScriptedTouchHandle = FCoreDelegates::OnSamplingInput.AddLambda([]()
			{
				TArray<TFunction<void()>> Due = MoveTemp(PendingScriptedTouches);
				PendingScriptedTouches.Reset();
				for (const TFunction<void()>& DueTouch : Due)
				{
					DueTouch();
				}
			});
		}
		PendingScriptedTouches.Add(MoveTemp(Touch));
	}

	UTouchStickWidget* FindShownStick(const UWorld* World)
	{
		for (TObjectIterator<UTouchStickWidget> It; It; ++It)
		{
			if (It->GetWorld() == World && It->IsVisible() && It->GetCachedWidget().IsValid())
			{
				return *It;
			}
		}
		return nullptr;
	}

	/** Puts down, moves or lifts the scripted finger on the stick, through Slate as the phone's input layer does. */
	void SendStickTouch(UTouchStickWidget* Stick, const FString& Phase, const FVector2D& Deflection)
	{
		if (!Stick || !FSlateApplication::IsInitialized())
		{
			return;
		}
		FSlateApplication& Slate = FSlateApplication::Get();
		const FPlatformUserId User = FSlateApplicationBase::SlateAppPrimaryPlatformUser;
		// The platform's default input device (internal id 0 on the platforms the runs use), named here rather than asked of
		// the device mapper, which would link this module to ApplicationCore for a test tool.
		const FInputDeviceId Device = FInputDeviceId::CreateFromInternalId(0);
		const FVector2D Point = Stick->GetAbsolutePointAt(Deflection);
		if (Phase == TEXT("down"))
		{
			Slate.OnTouchStarted(nullptr, Point, 1.f, ScriptedFinger, User, Device);
		}
		else if (Phase == TEXT("move"))
		{
			Slate.OnTouchMoved(Point, 1.f, ScriptedFinger, User, Device);
		}
		else
		{
			Slate.OnTouchEnded(Point, ScriptedFinger, User, Device);
		}
	}

	/** The buttons a script can press: what each one's OnPressChanged sends. */
	bool FindScriptedAction(const FString& Control, EIronveilTouchAction& OutAction)
	{
		static const TPair<const TCHAR*, EIronveilTouchAction> Actions[] = {
			{ TEXT("fire"), EIronveilTouchAction::Fire }, { TEXT("scope"), EIronveilTouchAction::Scope },
			{ TEXT("crouch"), EIronveilTouchAction::Crouch }, { TEXT("prone"), EIronveilTouchAction::Prone },
			{ TEXT("throw"), EIronveilTouchAction::Throw }, { TEXT("heal"), EIronveilTouchAction::Heal },
		};
		for (const TPair<const TCHAR*, EIronveilTouchAction>& Entry : Actions)
		{
			if (Control == Entry.Key)
			{
				OutAction = Entry.Value;
				return true;
			}
		}
		return false;
	}

	void RunTouchCommand(const TArray<FString>& Args, UWorld* World)
	{
		const FString Control = Args.IsValidIndex(0) ? Args[0].ToLower() : FString();
		const FString Phase = Args.IsValidIndex(1) ? Args[1].ToLower() : FString();
		if (Control == TEXT("layout"))
		{
			for (TObjectIterator<UTouchHUDWidget> It; It; ++It)
			{
				if (It->GetWorld() == World && It->GetCachedWidget().IsValid())
				{
					It->LogLayout();
				}
			}
			return;
		}
		AIronveilPlayerController* Controller = World ? Cast<AIronveilPlayerController>(World->GetFirstPlayerController()) : nullptr;
		UTouchStickWidget* Stick = FindShownStick(World);
		if (!Controller || !Stick)
		{
			UE_LOG(LogIronveil, Warning, TEXT("ironveil.Touch: no local player or no touch controls (a PC run needs -faketouches)."));
			return;
		}
		if (Control == TEXT("stick") && Phase == TEXT("where"))
		{
			const FVector2D Centre = Stick->GetAbsolutePointAt(FVector2D::ZeroVector);
			const FVector2D Top = Stick->GetAbsolutePointAt(FVector2D(0.f, 1.f));
			UE_LOG(LogIronveil, Log, TEXT("TouchTest|where|%.0f|%.0f|%.0f"), Centre.X, Centre.Y, Centre.Y - Top.Y);
			return;
		}
		const bool bStick = Control == TEXT("stick");
		const bool bSprint = Control == TEXT("sprint");
		EIronveilTouchAction Action = EIronveilTouchAction::Fire;
		const bool bKnownControl = bStick || bSprint || FindScriptedAction(Control, Action);
		if (!bKnownControl || (Phase != TEXT("down") && Phase != TEXT("move") && Phase != TEXT("up")))
		{
			UE_LOG(LogIronveil, Warning, TEXT("ironveil.Touch: 'stick down|move X Y', 'stick up', 'stick where', or '<sprint|fire|scope|crouch|prone|throw|heal> down|up'."));
			return;
		}
		const FVector2D Deflection(Args.IsValidIndex(2) ? FCString::Atof(*Args[2]) : 0.f, Args.IsValidIndex(3) ? FCString::Atof(*Args[3]) : 0.f);
		QueueScriptedTouch([WeakController = TWeakObjectPtr<AIronveilPlayerController>(Controller),
			WeakStick = TWeakObjectPtr<UTouchStickWidget>(Stick), Control, Phase, Deflection, bStick, bSprint, Action]()
		{
			// Logged on delivery, to pair with the frame the body answers in.
			UE_LOG(LogIronveil, Verbose, TEXT("TouchTest|%s|%s|%llu"), *Control, *Phase, static_cast<uint64>(GFrameCounter));
			AIronveilPlayerController* Target = WeakController.Get();
			if (bStick)
			{
				SendStickTouch(WeakStick.Get(), Phase, Deflection);
			}
			else if (Target && bSprint)
			{
				if (Phase == TEXT("down"))
				{
					Target->ToggleTouchSprint();
				}
			}
			else if (Target)
			{
				Target->HandleTouchAction(Action, Phase == TEXT("down"));
			}
		});
	}

	FAutoConsoleCommandWithWorldAndArgs CmdTouch(
		TEXT("ironveil.Touch"),
		TEXT("Development builds, touch controls on (-faketouches on PC). 'stick down|move X Y' puts or moves a scripted finger on ")
		TEXT("the move stick at that deflection in base radii (X right, Y forward; touch down within 1.4, past 1.45 forward arms ")
		TEXT("the lock); 'stick up' lifts it; 'stick where' logs the base centre and radius in screen pixels; ")
		TEXT("'sprint|fire|scope|crouch|prone|throw|heal down|up' presses a button as its touch does. Delivered when the next ")
		TEXT("frame samples input, where a phone's touches arrive. 'layout' logs where the main controls sit, in layout units."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunTouchCommand));
}
#endif

#undef LOCTEXT_NAMESPACE
