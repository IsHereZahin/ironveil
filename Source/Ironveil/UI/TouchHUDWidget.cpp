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
#include "Player/IronveilPlayerController.h"
#include "UI/IronveilHUDWidget.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"
#include "UI/MapWidgets.h"
#include "Widgets/Input/SVirtualJoystick.h"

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

	// The weapon bar at the bottom centre: two weapon cards and the grenade slot in a row, the health strip under them.
	const FVector2D TouchWeaponBarAnchor(0.5f, 0.855f);
	const FVector2D TouchCardSize(300.f, 96.f);
	const FVector2D TouchGrenadeSlotSize(110.f, 96.f);
	constexpr float TouchWeaponBarGap = 12.f;
	constexpr float TouchCardIconSize = 100.f;
	const FVector2D TouchVitalsAnchor(0.5f, 0.94f);
	constexpr float TouchVitalsBarWidth = 520.f;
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
	/** Small stick offsets are ignored, so a resting thumb does not creep. */
	constexpr float TouchStickDeadZone = 0.12f;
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

void UTouchButtonWidget::ApplyLook()
{
	using namespace IronveilUIStyle;

	if (Disc)
	{
		// The brush keeps its size; only the art changes.
		Disc->SetBrushFromTexture(UIronveilUIResources::GetTexture(IsHeld() ? EIronveilUITexture::TouchDiscPressed : EIronveilUITexture::TouchDisc));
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

FVector2D UTouchStickWidget::GetMoveInput() const
{
	if (IsHeld())
	{
		const FVector2D Deflection = ThumbOffset / Radius;
		// Screen Y grows downward, and up the screen is forward.
		return Deflection.Size() < TouchStickDeadZone ? FVector2D::ZeroVector : FVector2D(Deflection.X, -Deflection.Y);
	}
	return bSprintLocked ? FVector2D(0.f, 1.f) : FVector2D::ZeroVector;
}

void UTouchStickWidget::CancelSprintLock()
{
	if (bSprintLocked)
	{
		bSprintLocked = false;
		ThumbOffset = FVector2D::ZeroVector;
		ApplyLook();
	}
}

void UTouchStickWidget::ToggleSprintLock()
{
	if (bSprintLocked)
	{
		CancelSprintLock();
		return;
	}
	if (IsHeld())
	{
		// The thumb is on the stick: it steers, and lifting it ends the run as usual.
		return;
	}
	bSprintLocked = true;
	ThumbOffset = FVector2D(0.f, -Radius);
	ApplyLook();
}

bool UTouchStickWidget::AcceptsTouchAt(const FVector2D& LocalPosition, const FVector2D& LocalSize) const
{
	// Anywhere near the base; and while running locked, anywhere on the stick, to take back control.
	return bSprintLocked || FVector2D::Distance(LocalPosition, GetBaseCentre()) <= Radius * 1.4f;
}

void UTouchStickWidget::OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize)
{
	bSprintLocked = false;
	TrackFinger(LocalPosition);
}

void UTouchStickWidget::OnFingerMove(const FVector2D& LocalPosition, const FVector2D& LocalSize, const FVector2D& ScreenDelta)
{
	TrackFinger(LocalPosition);
}

void UTouchStickWidget::OnFingerUp()
{
	bSprintLocked = bLockArmed;
	bLockArmed = false;
	ThumbOffset = bSprintLocked ? FVector2D(0.f, -Radius) : FVector2D::ZeroVector;
	ApplyLook();
}

void UTouchStickWidget::TrackFinger(const FVector2D& LocalPosition)
{
	const FVector2D Offset = LocalPosition - GetBaseCentre();
	bLockArmed = Offset.Y < -Radius * (1.f + TouchLockArmDistance) && FMath::Abs(Offset.X) < Radius;
	ThumbOffset = Offset.GetClampedToMaxSize(Radius);
	ApplyLook();
}

void UTouchStickWidget::ApplyLook()
{
	using namespace IronveilUIStyle;

	if (Thumb)
	{
		Thumb->SetRenderTranslation(ThumbOffset);
	}
	const bool bLit = bLockArmed || bSprintLocked;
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
	using namespace IronveilUIStyle;

	// Ammo on the left (magazine large, reserve after it), the weapon's silhouette on the right, and the reload's
	// progress as a thin line along the bottom.
	Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Card->SetPadding(FMargin(16.f, 4.f, 12.f, 4.f));
	UOverlay* Layers = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	Card->SetContent(Layers);

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UOverlaySlot* RowSlot = Layers->AddChildToOverlay(Row);
	RowSlot->SetHorizontalAlignment(HAlign_Fill);
	RowSlot->SetVerticalAlignment(VAlign_Center);
	MagazineText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Number, TextColor);
	Row->AddChildToHorizontalBox(MagazineText)->SetVerticalAlignment(VAlign_Center);
	ReserveText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall, MutedTextColor);
	UHorizontalBoxSlot* ReserveSlot = Row->AddChildToHorizontalBox(ReserveText);
	ReserveSlot->SetVerticalAlignment(VAlign_Center);
	ReserveSlot->SetPadding(FMargin(6.f, 8.f, 0.f, 0.f));
	UHorizontalBoxSlot* SpacerSlot = Row->AddChildToHorizontalBox(MakeTouchSized(WidgetTree, WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass()), FVector2D(8.f, 1.f)));
	SpacerSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	WeaponIcon = MakeIcon(WidgetTree, IronveilIcons::Rifle, TouchCardIconSize, TextColor);
	WeaponIcon->SetShadowOffset(FVector2D(0.f, 2.f));
	WeaponIcon->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.5f));
	Row->AddChildToHorizontalBox(WeaponIcon)->SetVerticalAlignment(VAlign_Center);

	ReloadBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	StyleProgressBar(ReloadBar);
	ReloadBar->SetFillColorAndOpacity(AccentColor);
	UOverlaySlot* BarSlot = Layers->AddChildToOverlay(MakeTouchSized(WidgetTree, ReloadBar, FVector2D(CardSize.X - 28.f, 4.f)));
	BarSlot->SetHorizontalAlignment(HAlign_Center);
	BarSlot->SetVerticalAlignment(VAlign_Bottom);
	ReloadBar->SetVisibility(ESlateVisibility::Hidden);

	USizeBox* Sized = MakeTouchSized(WidgetTree, Card, CardSize);
	Sized->SetRenderTransformPivot(FVector2D(0.5f));
	WidgetTree->RootWidget = Sized;
	Card->SetVisibility(ESlateVisibility::HitTestInvisible);
	SetVisibility(ESlateVisibility::Visible);
}

void UTouchWeaponCardWidget::SetView(const FIronveilWeaponSlotView& View, bool bReloading, float ReloadProgress)
{
	using namespace IronveilUIStyle;

	if (WeaponIcon && View.Icon)
	{
		WeaponIcon->SetText(UIronveilUIResources::GetIconText(View.Icon));
	}
	if (MagazineText)
	{
		MagazineText->SetText(FText::AsNumber(View.MagazineAmmo));
	}
	if (ReserveText)
	{
		ReserveText->SetText(FText::Format(LOCTEXT("CardReserve", "/ {0}"), View.ReserveAmmo));
	}
	if (ReloadBar)
	{
		ReloadBar->SetVisibility(View.bActive && bReloading ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
		ReloadBar->SetPercent(ReloadProgress);
	}
	if (!ShownActive.IsSet() || ShownActive.GetValue() != View.bActive)
	{
		ShownActive = View.bActive;
		// The weapon in hand has a bright white edge; the other is a quieter card you can tap.
		Card->SetBrush(View.bActive
			? MakeRoundedBrush(FLinearColor(PanelRaisedColor.R, PanelRaisedColor.G, PanelRaisedColor.B, 0.8f), SmallCornerRadius, TextColor, 2.f)
			: MakeRoundedBrush(FLinearColor(PanelColor.R, PanelColor.G, PanelColor.B, 0.55f), SmallCornerRadius, Lighten(PanelColor, 0.25f), 1.f));
		const FSlateColor Content(View.bActive ? TextColor : MutedTextColor);
		WeaponIcon->SetColorAndOpacity(Content);
		MagazineText->SetColorAndOpacity(Content);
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

	// The card with the grenade and the count, and the chevron above it (more throwable kinds will open from it).
	UOverlay* Stack = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Card->SetPadding(FMargin(6.f));
	UOverlay* CardContent = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	Card->SetContent(CardContent);
	UTextBlock* Icon = MakeIcon(WidgetTree, IronveilIcons::Grenade, 46.f, TextColor);
	Icon->SetShadowOffset(FVector2D(0.f, 2.f));
	Icon->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.5f));
	AddCentredToOverlay(CardContent, Icon);
	CountText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, TextColor);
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
		// Firing, scoping, crouching and lying down end a locked run, as they do in the big mobile shooters.
		if (bPressed && Stick && (Action == EIronveilTouchAction::Fire || Action == EIronveilTouchAction::Scope
			|| Action == EIronveilTouchAction::Crouch || Action == EIronveilTouchAction::Prone))
		{
			Stick->CancelSprintLock();
		}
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

	FireButton = AddButton(Canvas, IronveilIcons::Fire, TouchFireSpot.Anchor, TouchFireSpot.Diameter);
	BindAction(FireButton, EIronveilTouchAction::Fire, /*bAimsWhileHeld*/ true);
	LeftFireButton = AddButton(Canvas, IronveilIcons::Fire, TouchLeftFireSpot.Anchor, TouchLeftFireSpot.Diameter);
	BindAction(LeftFireButton, EIronveilTouchAction::Fire, /*bAimsWhileHeld*/ true);

	ScopeButton = AddButton(Canvas, IronveilIcons::Scope, TouchScopeSpot.Anchor, TouchScopeSpot.Diameter);
	BindAction(ScopeButton, EIronveilTouchAction::Scope);
	SprintButton = AddButton(Canvas, IronveilIcons::Sprint, TouchSprintSpot.Anchor, TouchSprintSpot.Diameter);
	SprintButton->OnPressChanged = [this](bool bPressed)
	{
		if (bPressed && Stick)
		{
			Stick->ToggleSprintLock();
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

	BuildWeaponBar(Canvas);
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
		if (bPressed && Stick)
		{
			Stick->CancelSprintLock();
		}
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

	// Under the row: the health number and a long thin bar, then armour and a medkit in use, each while it matters.
	UVerticalBox* Vitals = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBox* HealthRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UHorizontalBoxSlot* HeartSlot = HealthRow->AddChildToHorizontalBox(MakeIcon(WidgetTree, IronveilIcons::Health, 18.f, TextColor));
	HeartSlot->SetVerticalAlignment(VAlign_Center);
	HeartSlot->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
	HealthNumber = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, TextColor);
	HealthNumber->SetShadowOffset(FVector2D(1.f));
	HealthNumber->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.7f));
	UHorizontalBoxSlot* NumberSlot = HealthRow->AddChildToHorizontalBox(MakeTouchSized(WidgetTree, HealthNumber, FVector2D(44.f, 24.f)));
	NumberSlot->SetVerticalAlignment(VAlign_Center);
	HealthBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	StyleProgressBar(HealthBar);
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
			Segments->AddChildToHorizontalBox(MakeTouchSized(WidgetTree, MakeFill(WidgetTree, FLinearColor(0.f, 0.f, 0.f, 0.75f)), FVector2D(2.f, 8.f)));
		}
	}
	UOverlaySlot* SegmentsSlot = HealthTrack->AddChildToOverlay(Segments);
	SegmentsSlot->SetHorizontalAlignment(HAlign_Fill);
	SegmentsSlot->SetVerticalAlignment(VAlign_Fill);
	HealthRow->AddChildToHorizontalBox(MakeTouchSized(WidgetTree, HealthTrack, FVector2D(TouchVitalsBarWidth, 8.f)))->SetVerticalAlignment(VAlign_Center);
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
	ArmorBar = AddThinBar(InfoColor);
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
		Stick->CancelSprintLock();
	}
	SetWidgetShown(Stick, bAlive, ESlateVisibility::Visible);

	// Fire and scope stay while dead: they pick who to watch.
	FireButton->SetShown(true);
	ScopeButton->SetShown(true);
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
	SprintButton->SetToggled(Stick && Stick->IsSprintLocked());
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
	UpdateVitals(Data);

	if (Controller && Stick)
	{
		Controller->SetTouchMovement(Stick->GetMoveInput(), Stick->IsSprintLocked());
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
	SetWidgetShown(ArmorBar, Data.Armor > 0.f);
	ArmorBar->SetPercent(Data.ArmorNormalized);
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
	if (Stick)
	{
		Stick->CancelSprintLock();
	}
	if (AIronveilPlayerController* Controller = GetIronveilController())
	{
		Controller->SetTouchMovement(FVector2D::ZeroVector, false);
	}
}

#undef LOCTEXT_NAMESPACE
