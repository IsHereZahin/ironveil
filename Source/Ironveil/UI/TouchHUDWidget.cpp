#include "UI/TouchHUDWidget.h"

#include "Blueprint/SlateBlueprintLibrary.h"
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
#include "Engine/Texture2D.h"
#include "GameFramework/GameState.h"
#include "Items/HealingDefinition.h"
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
	// The layout: every control where a shooter's thumbs already look for it. Anchors are fractions of the safe area; sizes are layout units, which are pixels on a 1080-tall screen and are scaled to any other by the
	// UI's DPI rule. Checked for overlaps on a 20:9 phone screen (2400 x 1080).
	struct FTouchSpot
	{
		FVector2D Anchor;
		float Diameter;
	};
	const FTouchSpot TouchSettingsSpot{ FVector2D(0.885f, 0.075f), 76.f };
	const FTouchSpot TouchScoreboardSpot{ FVector2D(0.927f, 0.075f), 76.f };
	const FTouchSpot TouchMenuSpot{ FVector2D(0.969f, 0.075f), 76.f };
	/** With a minimap in the corner the same three stand in a column beside it, spread over its height. */
	constexpr float TouchBesideMapGap = 12.f;
	/** Leave Match, in the bottom-left corner the stick and the bag leave free once the player is out. */
	constexpr float TouchLeaveButtonWidth = 240.f;
	const FVector2D TouchLeaveButtonInset(40.f, -40.f);
	/** The same button above the two lines of the performance readout, while that is on. */
	const FVector2D TouchLeaveButtonInsetOverReadout(40.f, -88.f);

	// Along the bottom, on one line: health to the left of the player's own figure and the weapons to the right of it.
	// The camera stands behind the right shoulder, so the figure is left of the middle and nothing is drawn over it.
	constexpr float TouchBottomInset = 46.f;
	/** Where each block starts, from the middle of the screen. */
	constexpr float TouchVitalsRight = -286.f;
	constexpr float TouchWeaponBarLeft = -46.f;
	/** While aiming the weapon itself fills the middle: its rounds stand clear of it, to the right. */
	constexpr float TouchWeaponBarLeftAiming = 250.f;
	const FVector2D TouchCardSize(280.f, 96.f);
	constexpr float TouchCardReloadGap = 14.f;
	constexpr float TouchWeaponBarGap = 26.f;
	constexpr float TouchHealthBarWidth = 330.f;
	constexpr float TouchHealthBarHeight = 6.f;
	constexpr float TouchHealingBarHeight = 6.f;
	/** Room for "100", so the bar never shifts as the number shrinks. */
	constexpr float TouchHealthNumberWidth = 54.f;
	constexpr float TouchGearChipHeight = 36.f;
	/** Health this low turns the strip's heart and bar red. */
	constexpr float TouchLowHealthFraction = 0.3f;
	/** The parts that never move, in the layout editor. */
	constexpr float TouchFixedPartOpacity = 0.4f;
	/** An empty slot's icon and frame, dimmed. */
	constexpr float TouchEmptySlotOpacity = 0.35f;

	/** Icons fill this much of a button; font sizes are points, three quarters of a layout unit. */
	constexpr float TouchIconFraction = 0.5f;
	/** The fire buttons are mostly empty disc: what they are is plain from their size. */
	constexpr float TouchLargeIconFraction = 0.36f;
	/** From this size a button's line comes from the larger art, so it stays as fine as on the others. */
	constexpr float TouchLargeDiameter = 140.f;
	constexpr float TouchPointsPerUnit = 0.75f;
	/** Down, or back up, in about 80 ms. The press itself is sent the moment the finger lands. */
	constexpr float TouchPressedScale = 0.94f;
	constexpr float TouchPressSpeed = 38.f;
	/** A finger landing just outside the drawn disc still counts. */
	constexpr float TouchHitSlop = 1.12f;
	/** Under the settings, scoreboard and menu icons, which have no outline. */
	const FLinearColor BareShadeColor(0.f, 0.f, 0.f, 0.28f);
	constexpr float TouchBadgeSize = 18.f;
	/** A count stands inside the disc's lower right corner, in shares of its diameter: on the line itself it was hard to read. */
	constexpr float TouchBadgeInsetX = 0.2f;
	constexpr float TouchBadgeInsetY = 0.1f;

	FMargin MakeBadgePadding(float Diameter)
	{
		return FMargin(0.f, 0.f, Diameter * TouchBadgeInsetX, Diameter * TouchBadgeInsetY);
	}

	/** An icon beside a count makes room for it, up and to the left, by this share of the diameter: the two ran into each other. */
	constexpr float TouchBadgedIconShift = 0.065f;

	void ShiftIconForBadge(UWidget* Icon, float Diameter, bool bBadge)
	{
		if (Icon)
		{
			Icon->SetRenderTranslation(bBadge ? FVector2D(-Diameter * TouchBadgedIconShift) : FVector2D::ZeroVector);
		}
	}

	/** Holding the heal button this long offers the other healing items; the press itself has healed already. */
	constexpr float TouchHealHoldSeconds = 0.4f;
	/** How long that offer stands without a choice. */
	constexpr float TouchHealPickerSeconds = 4.f;
	constexpr int32 TouchHealChoices = 3;
	constexpr float TouchHealChoiceDiameter = 92.f;
	/** Wide enough for "First Aid Kit" under its icon. */
	constexpr float TouchHealChoiceWidth = 136.f;
	constexpr float TouchHealPickerGap = 14.f;
	/** Half its height, to keep it on the screen beside a button near the edge. */
	constexpr float TouchHealPickerHalfHeight = 84.f;
	constexpr float TouchUselessOpacity = 0.45f;
	/** The drop's one button, half as large again as the jump button whose place it takes, and further in for it. */
	constexpr float TouchDropDiameter = 172.f;
	constexpr float TouchDropCaptionSize = 24.f;
	constexpr float TouchDropInset = 40.f;
	constexpr float TouchDropIconShare = 0.49f;
	/** While the door is shut, and how the button comes up when it opens. */
	constexpr float TouchWaitOpacity = 0.4f;
	constexpr float TouchDropPopSeconds = 0.25f;
	constexpr float TouchDropPopFrom = 0.9f;
	/** A solid face held down: about 15 % darker to the eye. */
	constexpr float TouchFilledPressed = 0.7f;
	/** The fine line round a bare button's shade, which is lost over dark trees without it. */
	const FLinearColor BareLineColor(1.f, 1.f, 1.f, 0.25f);
	constexpr float TouchStickFadeSeconds = 0.25f;
	constexpr float TouchControlsFadeSeconds = 0.2f;
	/** The middle of the map, as much of it as the match's minimap has room for. */
	const FBox2f TouchMapSample(FVector2f(0.3f, 0.3f), FVector2f(0.7f, 0.7f));
	/** The stick's line at rest, against full strength under a thumb. */
	constexpr float TouchStickRestOpacity = 0.8f;
	/** The spectator's arrows: level with the strip along the bottom, close to either end of it whatever the screen's shape. */
	constexpr float TouchInspectDiameter = 96.f;
	constexpr float TouchInspectGap = 14.f;
	/** How far above the base (in base radii) the finger must go to arm the sprint lock. */
	constexpr float TouchLockArmDistance = 0.45f;
	/** Touches this near the base (in base radii) steer from it where it stands. */
	constexpr float TouchStickReach = 1.4f;
	/**
	 * How far from the resting base a finger still finds the stick, in layout units: over the whole left of the screen below
	 * the left fire button. The right end is cut off where touches start to turn the view.
	 */
	const FMargin TouchStickCatch(420.f, 362.f, 470.f, 320.f);
	/**
	 * A finger further out than this (in base radii) drags the steering's centre along, so turning back answers after the
	 * same short way wherever the thumb has got to, not only once it has come all the way back over the base.
	 */
	constexpr float TouchStickTrail = 1.25f;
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

IronveilTouchControls::FSpot IronveilTouchControls::GetSpot(EIronveilTouchSpot Spot)
{
	switch (Spot)
	{
	case EIronveilTouchSpot::Stick: return { FVector2D(0.14f, 0.73f), 290.f, 0 };
	case EIronveilTouchSpot::Fire: return { FVector2D(0.86f, 0.655f), 230.f, IronveilIcons::Fire };
	case EIronveilTouchSpot::LeftFire: return { FVector2D(0.085f, 0.40f), 150.f, IronveilIcons::Fire };
	// The right-hand column: sprint, scope, jump. Crouch and prone along the bottom.
	case EIronveilTouchSpot::Sprint: return { FVector2D(0.962f, 0.365f), 96.f, IronveilIcons::Sprint };
	case EIronveilTouchSpot::Scope: return { FVector2D(0.948f, 0.53f), 120.f, IronveilIcons::Scope };
	case EIronveilTouchSpot::Jump: return { FVector2D(0.952f, 0.70f), 116.f, IronveilIcons::Jump };
	case EIronveilTouchSpot::Crouch: return { FVector2D(0.848f, 0.885f), 116.f, IronveilIcons::Crouch };
	case EIronveilTouchSpot::Prone: return { FVector2D(0.94f, 0.885f), 116.f, IronveilIcons::Prone };
	case EIronveilTouchSpot::Zoom: return { FVector2D(0.86f, 0.40f), 96.f, IronveilIcons::ZoomIn };
	// The medkit, the grenade and reload stand together, the ones used between shots.
	case EIronveilTouchSpot::Reload: return { FVector2D(0.762f, 0.86f), 100.f, IronveilIcons::Reload };
	case EIronveilTouchSpot::Heal: return { FVector2D(0.765f, 0.63f), 100.f, IronveilIcons::Medkit };
	case EIronveilTouchSpot::Grenade: return { FVector2D(0.7635f, 0.745f), 100.f, IronveilIcons::Grenade };
	case EIronveilTouchSpot::PickUp: return { FVector2D(0.66f, 0.60f), 112.f, IronveilIcons::PickUp };
	case EIronveilTouchSpot::Backpack: return { FVector2D(0.048f, 0.87f), 100.f, IronveilIcons::Backpack };
	default: return FSpot();
	}
}

FText IronveilTouchControls::GetSpotName(EIronveilTouchSpot Spot)
{
	switch (Spot)
	{
	case EIronveilTouchSpot::Stick: return LOCTEXT("SpotStick", "Move");
	case EIronveilTouchSpot::Fire: return LOCTEXT("SpotFire", "Fire");
	case EIronveilTouchSpot::LeftFire: return LOCTEXT("SpotLeftFire", "Left fire");
	case EIronveilTouchSpot::Sprint: return LOCTEXT("SpotSprint", "Sprint");
	case EIronveilTouchSpot::Scope: return LOCTEXT("SpotScope", "Aim");
	case EIronveilTouchSpot::Jump: return LOCTEXT("SpotJump", "Jump");
	case EIronveilTouchSpot::Crouch: return LOCTEXT("SpotCrouch", "Crouch");
	case EIronveilTouchSpot::Prone: return LOCTEXT("SpotProne", "Lie down");
	case EIronveilTouchSpot::Zoom: return LOCTEXT("SpotZoom", "Zoom");
	case EIronveilTouchSpot::Reload: return LOCTEXT("SpotReload", "Reload");
	case EIronveilTouchSpot::Heal: return LOCTEXT("SpotHeal", "Heal");
	case EIronveilTouchSpot::Grenade: return LOCTEXT("SpotGrenade", "Grenade");
	case EIronveilTouchSpot::PickUp: return LOCTEXT("SpotPickUp", "Pick up");
	case EIronveilTouchSpot::Backpack: return LOCTEXT("SpotBackpack", "Backpack");
	default: return FText::GetEmpty();
	}
}

FVector2D IronveilTouchControls::GetSpotAnchor(const FIronveilInterfaceChoices& Settings, EIronveilTouchSpot Spot)
{
	const FVector2D* Moved = Settings.ControlSpots.Find(static_cast<uint8>(Spot));
	return Moved ? *Moved : GetSpot(Spot).Anchor;
}

void IronveilTouchControls::AddFixedOutlines(UWidgetTree* Tree, UCanvasPanel* Canvas, UTexture2D* MapPicture)
{
	using namespace IronveilUIStyle;

	// What never moves, drawn as the match draws it but faint: the thumbs' controls are laid out round the real thing.
	const auto AddFixed = [Canvas](UWidget* Part, const FAnchors& Anchors, const FVector2D& Alignment, const FVector2D& Position)
	{
		Part->SetVisibility(ESlateVisibility::HitTestInvisible);
		Part->SetRenderOpacity(TouchFixedPartOpacity);
		AddToCanvas(Canvas, Part, Anchors, Alignment, Position);
	};
	const auto AddMiddle = [](UHorizontalBox* Row, UWidget* Child, float Gap)
	{
		UHorizontalBoxSlot* ChildSlot = Row->AddChildToHorizontalBox(Child);
		ChildSlot->SetVerticalAlignment(VAlign_Center);
		ChildSlot->SetPadding(FMargin(Gap, 0.f, 0.f, 0.f));
	};

	// The minimap, with the player in its middle, and the three system buttons beside it.
	UOverlay* Map = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	if (MapPicture)
	{
		UImage* Ground = Tree->ConstructWidget<UImage>(UImage::StaticClass());
		FSlateBrush GroundBrush;
		GroundBrush.SetResourceObject(MapPicture);
		GroundBrush.ImageSize = FVector2D(UMapHUDWidget::MinimapSize);
		GroundBrush.SetUVRegion(TouchMapSample);
		Ground->SetBrush(GroundBrush);
		AddCentredToOverlay(Map, Ground);
	}
	UBorder* MapFrame = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
	MapFrame->SetBrush(MakeFrameBrush(TextColor));
	UOverlaySlot* FrameSlot = Map->AddChildToOverlay(MapFrame);
	FrameSlot->SetHorizontalAlignment(HAlign_Fill);
	FrameSlot->SetVerticalAlignment(VAlign_Fill);
	AddCentredToOverlay(Map, MakeIcon(Tree, IronveilIcons::Heading, 30.f, TextColor));
	AddFixed(MakeTouchSized(Tree, Map, FVector2D(UMapHUDWidget::MinimapSize)), FAnchors(1.f, 0.f), FVector2D(1.f, 0.f),
		FVector2D(-UMapHUDWidget::MinimapOffset.X, UMapHUDWidget::MinimapOffset.Y));
	const TCHAR SystemIcons[] = { IronveilIcons::Settings, IronveilIcons::Leaderboard, IronveilIcons::Pause };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(SystemIcons); ++Index)
	{
		const float Radius = TouchSettingsSpot.Diameter * 0.5f;
		AddFixed(MakeIcon(Tree, SystemIcons[Index], 30.f, TextColor), FAnchors(1.f, 0.f), FVector2D(0.5f),
			FVector2D(-(UMapHUDWidget::MinimapOffset.X + UMapHUDWidget::MinimapSize + TouchBesideMapGap + Radius),
				UMapHUDWidget::MinimapOffset.Y + Radius + Index * (UMapHUDWidget::MinimapSize - TouchSettingsSpot.Diameter) * 0.5f));
	}

	// Health: the heart, a full number and its bar.
	UVerticalBox* Vitals = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBox* HealthRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddMiddle(HealthRow, MakeIcon(Tree, IronveilIcons::Health, 20.f, TextColor), 0.f);
	AddMiddle(HealthRow, MakeText(Tree, FText::AsNumber(100), ETextStyle::NumberSmall), 8.f);
	Vitals->AddChildToVerticalBox(HealthRow);
	Vitals->AddChildToVerticalBox(MakeTouchSized(Tree, MakeFill(Tree, TextColor), FVector2D(TouchHealthBarWidth, TouchHealthBarHeight)))->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
	AddFixed(Vitals, FAnchors(0.5f, 1.f), FVector2D(1.f, 1.f), FVector2D(TouchVitalsRight, -TouchBottomInset));

	// The two weapons on their lines, the one in hand wider.
	UHorizontalBox* Weapons = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	const TCHAR WeaponIcons[] = { IronveilIcons::Rifle, IronveilIcons::Pistol };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(WeaponIcons); ++Index)
	{
		const FVector2D Size(TouchCardSize.X * (Index == 0 ? 1.f : UWeaponCardWidget::CarriedWidthShare), TouchCardSize.Y);
		UOverlay* Card = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
		AddCentredToOverlay(Card, MakeIcon(Tree, WeaponIcons[Index], TouchCardSize.Y, TextColor));
		UOverlaySlot* LineSlot = Card->AddChildToOverlay(MakeTouchSized(Tree, MakeFill(Tree, TextColor), FVector2D(Size.X, 2.f)));
		LineSlot->SetVerticalAlignment(VAlign_Bottom);
		AddMiddle(Weapons, MakeTouchSized(Tree, Card, Size), Index == 0 ? 0.f : TouchWeaponBarGap);
	}
	AddFixed(Weapons, FAnchors(0.5f, 1.f), FVector2D(0.f, 1.f), FVector2D(TouchWeaponBarLeft, -TouchBottomInset));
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
	const FVector2D Local = InGeometry.AbsoluteToLocal(InGestureEvent.GetScreenSpacePosition());
	if (!AcceptsTouchAt(Local, InGeometry.GetLocalSize()))
	{
		return FReply::Unhandled();
	}
	if (Finger.IsSet())
	{
		// One finger per control; a second finger on it does nothing.
		return FReply::Handled();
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

	BaseDiameter = InDiameter;
	Diameter = InDiameter;
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	WidgetTree->RootWidget = Column;

	UOverlay* Stack = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	const bool bLarge = IsLarge();
	Disc = MakeImage(WidgetTree, bLarge ? EIronveilUITexture::TouchDiscLarge : EIronveilUITexture::TouchDisc, FVector2D(Diameter));
	AddCentredToOverlay(Stack, Disc);
	ToggleRing = MakeImage(WidgetTree, bLarge ? EIronveilUITexture::RingLarge : EIronveilUITexture::Ring, FVector2D(Diameter), AccentColor);
	AddCentredToOverlay(Stack, ToggleRing);
	ToggleRing->SetVisibility(ESlateVisibility::Collapsed);
	if (Icon != 0)
	{
		IconText = MakeHudIcon(WidgetTree, Icon, Diameter * (bLarge ? TouchLargeIconFraction : TouchIconFraction) * TouchPointsPerUnit);
		AddCentredToOverlay(Stack, IconText);
	}
	else
	{
		LabelText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading);
		AddCentredToOverlay(Stack, LabelText);
	}

	// A count at the lower right (healing items carried), standing on the disc's edge.
	BadgeText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	FSlateFontInfo BadgeFont = GetFont(ETextStyle::NumberSmall);
	BadgeFont.Size = TouchBadgeSize;
	BadgeText->SetFont(BadgeFont);
	ApplyHudEdge(BadgeText);
	UOverlaySlot* BadgeSlot = Stack->AddChildToOverlay(BadgeText);
	BadgeSlot->SetHorizontalAlignment(HAlign_Right);
	BadgeSlot->SetVerticalAlignment(VAlign_Bottom);
	BadgeSlot->SetPadding(MakeBadgePadding(Diameter));
	Badge = BadgeText;
	BadgeText->SetVisibility(ESlateVisibility::Collapsed);

	USizeBox* SizedStack = MakeTouchSized(WidgetTree, Stack, FVector2D(Diameter));
	SizedStack->SetRenderTransformPivot(FVector2D(0.5f));
	DiscStack = SizedStack;
	Column->AddChildToVerticalBox(SizedStack)->SetHorizontalAlignment(HAlign_Center);

	if (bWithCaption)
	{
		CaptionText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption);
		UVerticalBoxSlot* CaptionSlot = Column->AddChildToVerticalBox(CaptionText);
		CaptionSlot->SetHorizontalAlignment(HAlign_Center);
		CaptionSlot->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
	}

	// The widget itself takes the touches; nothing inside it does.
	Column->SetVisibility(ESlateVisibility::HitTestInvisible);
	SetVisibility(ESlateVisibility::Visible);
}

bool UTouchButtonWidget::IsLarge() const
{
	return BaseDiameter >= TouchLargeDiameter;
}

void UTouchButtonWidget::SetSizeFactor(float Factor)
{
	// Rebuilt at its new size rather than scaled as a picture, so the lines and the icon stay sharp.
	Diameter = BaseDiameter * Factor;
	Disc->SetDesiredSizeOverride(FVector2D(Diameter));
	ToggleRing->SetDesiredSizeOverride(FVector2D(Diameter));
	DiscStack->SetWidthOverride(Diameter);
	DiscStack->SetHeightOverride(Diameter);
	if (IconText)
	{
		FSlateFontInfo IconFont = IconText->GetFont();
		IconFont.Size = Diameter * (IconShare > 0.f ? IconShare : IsLarge() ? TouchLargeIconFraction : TouchIconFraction) * TouchPointsPerUnit;
		IconText->SetFont(IconFont);
		ShiftIconForBadge(IconText, Diameter, ShownBadge > 0);
	}
	if (UOverlaySlot* BadgeSlot = Badge ? Cast<UOverlaySlot>(Badge->Slot) : nullptr)
	{
		BadgeSlot->SetPadding(MakeBadgePadding(Diameter));
	}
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

void UTouchButtonWidget::SetCaptionSize(float Points)
{
	if (CaptionText)
	{
		FSlateFontInfo Font = CaptionText->GetFont();
		Font.Size = Points;
		CaptionText->SetFont(Font);
	}
}

void UTouchButtonWidget::SetIconShare(float Share)
{
	IconShare = Share;
	SetSizeFactor(Diameter / BaseDiameter);
}

void UTouchButtonWidget::SetWait(int32 Seconds)
{
	if (Seconds == ShownWait || !IconText)
	{
		return;
	}
	ShownWait = Seconds;
	if (!WaitText)
	{
		WaitText = IronveilUIStyle::MakeHudText(WidgetTree, FText::GetEmpty(), IronveilUIStyle::ETextStyle::Number);
		AddCentredToOverlay(CastChecked<UOverlay>(IconText->GetParent()), WaitText);
	}
	WaitText->SetText(FText::AsNumber(Seconds));
	SetWidgetShown(WaitText, Seconds > 0);
	SetWidgetShown(IconText, Seconds <= 0);
	// Only the face is pale: the seconds and what it will do stay easy to read.
	Disc->SetRenderOpacity(Seconds > 0 ? TouchWaitOpacity : 1.f);
}

void UTouchButtonWidget::SetFilled(bool bInFilled)
{
	if (bInFilled != bFilled)
	{
		bFilled = bInFilled;
		ApplyLook();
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
	ShiftIconForBadge(IconText, Diameter, Count > 0);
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
	return ShownWait <= 0 && FVector2D::Distance(LocalPosition, Centre) <= Diameter * 0.5f * TouchHitSlop;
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

void UTouchButtonWidget::SetBare()
{
	bBare = true;
	ApplyLook();
}

void UTouchButtonWidget::SetWarning(bool bInWarning)
{
	if (bInWarning != bWarning)
	{
		bWarning = bInWarning;
		ApplyLook();
	}
}

void UTouchButtonWidget::SetIconColor(const FLinearColor& Color)
{
	if (!IconColor.IsSet() || IconColor.GetValue() != Color)
	{
		IconColor = Color;
		ApplyLook();
	}
}

void UTouchButtonWidget::ApplyLook()
{
	using namespace IronveilUIStyle;

	if (Disc)
	{
		// The brush keeps its size; only the art changes.
		const EIronveilUITexture Rest = IsLarge() ? EIronveilUITexture::TouchDiscLarge : EIronveilUITexture::TouchDisc;
		Disc->SetBrushFromTexture(UIronveilUIResources::GetTexture(IsHeld() ? EIronveilUITexture::TouchDiscPressed : Rest));
		// A bare button has no outline, only a soft shade that lifts its icon off branches and cloud, until it is pressed.
		if (bBare)
		{
			const bool bRests = !IsHeld();
			if (bRests)
			{
				Disc->SetBrushFromTexture(UIronveilUIResources::GetTexture(EIronveilUITexture::SoftShade));
			}
			Disc->SetColorAndOpacity(bRests ? BareShadeColor : FLinearColor::White);
		}
		else
		{
			if (bFilled)
			{
				Disc->SetBrushFromTexture(UIronveilUIResources::GetTexture(EIronveilUITexture::TouchDiscFilled));
			}
			const float Tone = IsHeld() ? TouchFilledPressed : 1.f;
			Disc->SetColorAndOpacity(bFilled ? AccentColor * FLinearColor(Tone, Tone, Tone) : FLinearColor::White);
		}
	}
	const bool bBareLine = bBare && !bWarning && !bPrimary;
	SetWidgetShown(ToggleRing, bWarning || bPrimary || bBareLine || (bToggled && !bFilled));
	ToggleRing->SetColorAndOpacity(bWarning ? CriticalColor : bBareLine ? BareLineColor : AccentColor);
	const FSlateColor ContentColor(bWarning ? CriticalColor : bToggled ? AccentColor : TextColor);
	if (IconText)
	{
		IconText->SetColorAndOpacity(bFilled ? FSlateColor(OnAccentColor) : bWarning || bToggled ? ContentColor : FSlateColor(IconColor.Get(TextColor)));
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
	Size = FVector2D(TouchStickCatch.GetDesiredSize2f());

	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
	WidgetTree->RootWidget = MakeTouchSized(WidgetTree, Canvas, Size);
	const FVector2D Centre = GetBaseCentre();

	Base = MakeImage(WidgetTree, EIronveilUITexture::TouchStickBase, FVector2D(BaseDiameter));
	AddToCanvas(Canvas, Base, FAnchors(0.f), FVector2D(0.5f), Centre);
	Thumb = MakeImage(WidgetTree, EIronveilUITexture::TouchStickThumb, FVector2D(BaseDiameter * 0.42f));
	AddToCanvas(Canvas, Thumb, FAnchors(0.f), FVector2D(0.5f), Centre);

	// Above the base: lights up when letting go would lock sprint.
	UOverlay* Marker = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	LockDisc = MakeImage(WidgetTree, EIronveilUITexture::TouchDisc, FVector2D(76.f));
	AddCentredToOverlay(Marker, LockDisc);
	LockIcon = MakeHudIcon(WidgetTree, IronveilIcons::SprintLock, 76.f * TouchIconFraction * TouchPointsPerUnit);
	AddCentredToOverlay(Marker, LockIcon);
	LockMarker = Marker;
	AddToCanvas(Canvas, Marker, FAnchors(0.f), FVector2D(0.5f), Centre - FVector2D(0.f, BaseDiameter * 0.98f));

	WidgetTree->RootWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
	SetVisibility(ESlateVisibility::Visible);
	ApplyLook();
}

FVector2D UTouchStickWidget::GetBaseCentre() const
{
	return FVector2D(TouchStickCatch.Left, TouchStickCatch.Top);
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

void UTouchStickWidget::SetSizeFactor(float Factor)
{
	// Round its base, which is what the canvas places; the finger's position comes back in the stick's own units.
	SetRenderTransformPivot(GetBaseCentreAlignment());
	SetRenderScale(FVector2D(Factor));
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
	if (IsOnBase(LocalPosition))
	{
		return true;
	}
	// Anywhere else in the left of the screen, up to where a touch turns the view (AIronveilPlayerController::HandleLookTouch).
	const AIronveilPlayerController* Controller = GetOwningPlayer<AIronveilPlayerController>();
	FVector2D Pixel = FVector2D::ZeroVector;
	FVector2D Unused = FVector2D::ZeroVector;
	USlateBlueprintLibrary::LocalToViewport(const_cast<UTouchStickWidget*>(this), GetCachedGeometry(), LocalPosition, Pixel, Unused);
	int32 ViewportWidth = 0;
	int32 ViewportHeight = 0;
	if (Controller)
	{
		Controller->GetViewportSize(ViewportWidth, ViewportHeight);
	}
	return ViewportWidth > 0 && Pixel.X < ViewportWidth * Controller->GetTouchLookStartFraction();
}

bool UTouchStickWidget::IsOnBase(const FVector2D& LocalPosition) const
{
	return FVector2D::Distance(LocalPosition, GetBaseCentre()) <= Radius * TouchStickReach;
}

void UTouchStickWidget::OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize)
{
	BaseShift = IsOnBase(LocalPosition) ? FVector2D::ZeroVector : LocalPosition - GetBaseCentre();
	SteerCentre = FVector2D::ZeroVector;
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
	BaseShift = FVector2D::ZeroVector;
	ApplyLook();
	NotifyInputChanged();
}

void UTouchStickWidget::TrackFinger(const FVector2D& LocalPosition)
{
	const FVector2D Offset = LocalPosition - GetBaseCentre() - BaseShift;
	bLockArmed = Offset.Y < -Radius * (1.f + TouchLockArmDistance) && FMath::Abs(Offset.X) < Radius;
	const FVector2D Reach = Offset - SteerCentre;
	SteerCentre += Reach - Reach.GetClampedToMaxSize(Radius * TouchStickTrail);
	ThumbOffset = (Offset - SteerCentre).GetClampedToMaxSize(Radius);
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
		Thumb->SetRenderTranslation(BaseShift + (IsHeld() ? ThumbOffset : Resting));
		Base->SetRenderTranslation(BaseShift);
		LockMarker->SetRenderTranslation(BaseShift);
		const float Strength = IsHeld() || bShownLocked ? 1.f : TouchStickRestOpacity;
		Thumb->SetRenderOpacity(Strength);
		Base->SetRenderOpacity(Strength);
	}
	const bool bLit = bLockArmed || bShownLocked;
	SetWidgetShown(LockMarker, bLit || (IsHeld() && ThumbOffset.Y < -Radius * TouchLockHintFraction));
	if (LockDisc)
	{
		// Armed or locked shows as a solid accent mark, readable over any background.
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
	SetRenderScale(FVector2D(TouchPressedScale));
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

void UTouchThrowSlotWidget::Setup(float Diameter)
{
	using namespace IronveilUIStyle;

	BaseDiameter = Diameter;
	// The throwable chosen and how many, on the same face as the buttons beside it. The pictogram alone names it: a word
	// small enough to fit would not read on a phone.
	UOverlay* Stack = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	Disc = MakeImage(WidgetTree, EIronveilUITexture::TouchDisc, FVector2D(Diameter));
	AddCentredToOverlay(Stack, Disc);
	IconText = MakeHudIcon(WidgetTree, IronveilIcons::Grenade, Diameter * TouchIconFraction * TouchPointsPerUnit);
	AddCentredToOverlay(Stack, IconText);
	ShiftIconForBadge(IconText, Diameter, true);
	CountText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	FSlateFontInfo CountFont = GetFont(ETextStyle::NumberSmall);
	CountFont.Size = TouchBadgeSize;
	CountText->SetFont(CountFont);
	ApplyHudEdge(CountText);
	UOverlaySlot* CountSlot = Stack->AddChildToOverlay(CountText);
	CountSlot->SetHorizontalAlignment(HAlign_Right);
	CountSlot->SetVerticalAlignment(VAlign_Bottom);
	CountSlot->SetPadding(MakeBadgePadding(Diameter));
	Content = Stack;
	Stack->SetRenderTransformPivot(FVector2D(0.5f));
	Stack->SetVisibility(ESlateVisibility::HitTestInvisible);
	WidgetTree->RootWidget = Stack;
	SetVisibility(ESlateVisibility::Visible);
	ApplyLook();
}

void UTouchThrowSlotWidget::SetSizeFactor(float Factor)
{
	const float Diameter = BaseDiameter * Factor;
	Disc->SetDesiredSizeOverride(FVector2D(Diameter));
	FSlateFontInfo IconFont = IconText->GetFont();
	IconFont.Size = Diameter * TouchIconFraction * TouchPointsPerUnit;
	IconText->SetFont(IconFont);
	ShiftIconForBadge(IconText, Diameter, true);
	if (UOverlaySlot* CountSlot = Cast<UOverlaySlot>(CountText->Slot))
	{
		CountSlot->SetPadding(MakeBadgePadding(Diameter));
	}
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

	// Held: the accent. None carried: faint, like a placeholder.
	const bool bHeld = IsHeld();
	Disc->SetBrushFromTexture(UIronveilUIResources::GetTexture(bHeld ? EIronveilUITexture::TouchDiscPressed : EIronveilUITexture::TouchDisc));
	SetColorIfNew(IconText, bHeld ? AccentColor : TextColor);
	Content->SetRenderOpacity(ShownCount > 0 ? 1.f : TouchEmptySlotOpacity);
	Content->SetRenderScale(FVector2D(bHeld ? TouchPressedScale : 1.f));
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

UTouchButtonWidget* UTouchHUDWidget::AddButton(UCanvasPanel* Canvas, EIronveilTouchSpot Spot, bool bWithCaption)
{
	const IronveilTouchControls::FSpot Info = IronveilTouchControls::GetSpot(Spot);
	return AddButton(Canvas, Info.Icon, Info.Anchor, Info.Diameter, bWithCaption);
}

void UTouchHUDWidget::ApplyInterfaceSettings()
{
	const FIronveilInterfaceChoices& Settings = UIronveilInterfaceSettings::Get();
	ShownInterfaceRevision = UIronveilInterfaceSettings::GetRevision();
	struct FMovable
	{
		EIronveilTouchSpot Spot;
		UTouchControlWidget* Control;
	};
	const FMovable Movable[] = {
		{ EIronveilTouchSpot::Stick, Stick.Get() }, { EIronveilTouchSpot::Fire, FireButton.Get() }, { EIronveilTouchSpot::LeftFire, LeftFireButton.Get() },
		{ EIronveilTouchSpot::Sprint, SprintButton.Get() }, { EIronveilTouchSpot::Scope, ScopeButton.Get() }, { EIronveilTouchSpot::Jump, JumpButton.Get() },
		{ EIronveilTouchSpot::Jump, VaultButton.Get() }, { EIronveilTouchSpot::Jump, DropButton.Get() }, { EIronveilTouchSpot::Crouch, CrouchButton.Get() }, { EIronveilTouchSpot::Prone, ProneButton.Get() },
		{ EIronveilTouchSpot::Zoom, ZoomButton.Get() }, { EIronveilTouchSpot::Reload, ReloadButton.Get() }, { EIronveilTouchSpot::Heal, HealButton.Get() },
		{ EIronveilTouchSpot::Grenade, GrenadeSlot.Get() }, { EIronveilTouchSpot::PickUp, PickUpButton.Get() }, { EIronveilTouchSpot::Backpack, BackpackButton.Get() },
	};
	PlacedControls.Reset();
	for (const FMovable& Entry : Movable)
	{
		UTouchControlWidget* Control = Entry.Control;
		if (UCanvasPanelSlot* ControlSlot = Control ? Cast<UCanvasPanelSlot>(Control->Slot) : nullptr)
		{
			const FVector2D Anchor = IronveilTouchControls::GetSpotAnchor(Settings, Entry.Spot);
			ControlSlot->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
			Control->SetSizeFactor(Settings.ControlSize);
			PlacedControls.Add(Control);
		}
	}
	ApplyControlOpacity();
	if (UCanvasPanelSlot* LeaveSlot = LeaveButton ? Cast<UCanvasPanelSlot>(LeaveButton->Slot) : nullptr)
	{
		LeaveSlot->SetPosition(Settings.bPerformanceReadout ? TouchLeaveButtonInsetOverReadout : TouchLeaveButtonInset);
	}
}

void UTouchHUDWidget::ApplyControlOpacity()
{
	const float Opacity = UIronveilInterfaceSettings::Get().ControlOpacity;
	for (UTouchControlWidget* Control : PlacedControls)
	{
		Control->SetRenderOpacity(Opacity * (Control == Stick ? StickShare : Control == DropButton ? 1.f : ControlsShare));
	}
	if (WeaponBar)
	{
		WeaponBar->SetRenderOpacity(ControlsShare);
	}
}

float UTouchHUDWidget::GetAimingBarLeft() const
{
	const UPanelWidget* Frame = WeaponBar ? WeaponBar->GetParent() : nullptr;
	const FVector2D Room = Frame ? FVector2D(Frame->GetCachedGeometry().GetLocalSize()) : FVector2D::ZeroVector;
	const FIronveilInterfaceChoices& Settings = UIronveilInterfaceSettings::Get();
	const FVector2D Reload = IronveilTouchControls::GetSpotAnchor(Settings, EIronveilTouchSpot::Reload);
	const float ReloadRadius = IronveilTouchControls::GetSpot(EIronveilTouchSpot::Reload).Diameter * 0.5f * Settings.ControlSize;
	const bool bBeside = Reload.X > 0.5f && Reload.Y * Room.Y + ReloadRadius > Room.Y - TouchBottomInset - TouchCardSize.Y;
	if (Room.X <= 0.f || !bBeside)
	{
		return TouchWeaponBarLeftAiming;
	}
	// On a narrower screen reload stands nearer the middle, so the weapon's card ends before it.
	const float BeforeReload = static_cast<float>((Reload.X - 0.5f) * Room.X) - ReloadRadius - TouchCardReloadGap - TouchCardSize.X;
	return FMath::Clamp(BeforeReload, TouchWeaponBarLeft, TouchWeaponBarLeftAiming);
}

TOptional<FBox2D> UTouchHUDWidget::GetLeftFireBox() const
{
	// Shares of the screen, for the canvas and the widgets each measure it in units of their own.
	const FGeometry& Screen = GetCachedGeometry();
	const FVector2D ScreenSize(Screen.GetLocalSize());
	if (!LeftFireButton || !LeftFireButton->IsVisible() || ScreenSize.X <= 0.0 || ScreenSize.Y <= 0.0)
	{
		return TOptional<FBox2D>();
	}
	const FGeometry& Button = LeftFireButton->GetCachedGeometry();
	const FVector2D Low(Screen.AbsoluteToLocal(Button.GetAbsolutePositionAtCoordinates(FVector2D::ZeroVector)));
	const FVector2D High(Screen.AbsoluteToLocal(Button.GetAbsolutePositionAtCoordinates(FVector2D::UnitVector)));
	return FBox2D(Low / ScreenSize, High / ScreenSize);
}

void UTouchHUDWidget::SetMinimapShown(bool bShown)
{
	int32 Row = 0;
	auto PlaceButton = [bShown, &Row](UWidget* Widget, const FTouchSpot& AloneSpot)
	{
		if (UCanvasPanelSlot* CanvasSlot = Widget ? Cast<UCanvasPanelSlot>(Widget->Slot) : nullptr)
		{
			const float Radius = AloneSpot.Diameter * 0.5f;
			const float RowStep = (UMapHUDWidget::MinimapSize - AloneSpot.Diameter) * 0.5f;
			CanvasSlot->SetAnchors(bShown ? FAnchors(1.f, 0.f) : FAnchors(AloneSpot.Anchor.X, AloneSpot.Anchor.Y));
			CanvasSlot->SetPosition(bShown
				? FVector2D(-(UMapHUDWidget::MinimapOffset.X + UMapHUDWidget::MinimapSize + TouchBesideMapGap + Radius), UMapHUDWidget::MinimapOffset.Y + Radius + Row * RowStep)
				: FVector2D::ZeroVector);
		}
		++Row;
	};
	PlaceButton(SettingsButton, TouchSettingsSpot);
	PlaceButton(ScoreboardButton, TouchScoreboardSpot);
	PlaceButton(MenuButton, TouchMenuSpot);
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
	const IronveilTouchControls::FSpot StickSpot = IronveilTouchControls::GetSpot(EIronveilTouchSpot::Stick);
	Stick->Setup(StickSpot.Diameter);
	AddToCanvas(Canvas, Stick, FAnchors(StickSpot.Anchor.X, StickSpot.Anchor.Y), Stick->GetBaseCentreAlignment(), FVector2D::ZeroVector);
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

	FireButton = AddButton(Canvas, EIronveilTouchSpot::Fire);
	BindAction(FireButton, EIronveilTouchAction::Fire, /*bAimsWhileHeld*/ true);
	LeftFireButton = AddButton(Canvas, EIronveilTouchSpot::LeftFire);
	BindAction(LeftFireButton, EIronveilTouchAction::Fire, /*bAimsWhileHeld*/ true);
	FireButton->SetPrimary(true);

	ScopeButton = AddButton(Canvas, EIronveilTouchSpot::Scope);
	BindAction(ScopeButton, EIronveilTouchAction::Scope);
	SprintButton = AddButton(Canvas, EIronveilTouchSpot::Sprint);
	SprintButton->OnPressChanged = [this](bool bPressed)
	{
		AIronveilPlayerController* Controller = GetIronveilController();
		if (bPressed && Controller)
		{
			Controller->ToggleTouchSprint();
			ShowTouchSprint(*Controller);
		}
	};
	// It shows its magnification instead of a pictogram.
	const IronveilTouchControls::FSpot ZoomSpot = IronveilTouchControls::GetSpot(EIronveilTouchSpot::Zoom);
	ZoomButton = AddButton(Canvas, 0, ZoomSpot.Anchor, ZoomSpot.Diameter);
	BindAction(ZoomButton, EIronveilTouchAction::Zoom);
	JumpButton = AddButton(Canvas, EIronveilTouchSpot::Jump);
	BindAction(JumpButton, EIronveilTouchAction::Jump);
	// Either end of the spectator's strip (bottom middle).
	const auto PlaceBesideStrip = [](UWidget* Button, float Side)
	{
		if (UCanvasPanelSlot* ButtonSlot = Cast<UCanvasPanelSlot>(Button->Slot))
		{
			const FVector2D& Strip = UIronveilHUDWidget::SpectateStripSize;
			ButtonSlot->SetPosition(FVector2D(Side * ((Strip.X + TouchInspectDiameter) * 0.5f + TouchInspectGap), -UIronveilHUDWidget::SpectateStripInset - Strip.Y * 0.5f));
		}
	};
	InspectPreviousButton = AddButton(Canvas, IronveilIcons::Previous, FVector2D(0.5f, 1.f), TouchInspectDiameter);
	PlaceBesideStrip(InspectPreviousButton, -1.f);
	BindAction(InspectPreviousButton, EIronveilTouchAction::InspectPrevious);
	InspectNextButton = AddButton(Canvas, IronveilIcons::Next, FVector2D(0.5f, 1.f), TouchInspectDiameter);
	PlaceBesideStrip(InspectNextButton, 1.f);
	BindAction(InspectNextButton, EIronveilTouchAction::InspectNext);
	VaultButton = AddButton(Canvas, EIronveilTouchSpot::Jump, /*bWithCaption*/ true);
	BindAction(VaultButton, EIronveilTouchAction::Jump);
	VaultButton->SetToggled(true);
	VaultButton->SetCaption(LOCTEXT("VaultCaption", "Vault"));
	DropButton = UTouchDropButtonWidget::Add(WidgetTree, Canvas);
	AllControls.Add(DropButton);
	BindAction(DropButton, EIronveilTouchAction::Jump);
	CrouchButton = AddButton(Canvas, EIronveilTouchSpot::Crouch);
	BindAction(CrouchButton, EIronveilTouchAction::Crouch);
	ProneButton = AddButton(Canvas, EIronveilTouchSpot::Prone);
	BindAction(ProneButton, EIronveilTouchAction::Prone);
	BackpackButton = AddButton(Canvas, EIronveilTouchSpot::Backpack);
	BindAction(BackpackButton, EIronveilTouchAction::Bag);
	ReloadButton = AddButton(Canvas, EIronveilTouchSpot::Reload);
	BindAction(ReloadButton, EIronveilTouchAction::Reload);
	HealButton = AddButton(Canvas, EIronveilTouchSpot::Heal);
	HealButton->OnPressChanged = [this](bool bPressed)
	{
		// With the picker open a press on the button puts it away; otherwise it heals at once, held or not.
		const bool bPutsAway = bPressed && HealPickerLeft > 0.f;
		HealHeldSeconds = bPutsAway ? -1.f : 0.f;
		if (bPutsAway)
		{
			HealPickerLeft = 0.f;
		}
		else if (AIronveilPlayerController* Controller = GetIronveilController())
		{
			Controller->HandleTouchAction(EIronveilTouchAction::Heal, bPressed);
		}
	};
	PickUpButton = AddButton(Canvas, EIronveilTouchSpot::PickUp, /*bWithCaption*/ true);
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
	SettingsButton->SetBare();
	ScoreboardButton->SetBare();
	MenuButton->SetBare();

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

	LeaveButton = MakeButton(WidgetTree, LOCTEXT("LeaveMatch", "Leave match"), EButtonStyle::Secondary, IronveilIcons::Leave, TouchLeaveButtonWidth);
	// A tap, not a press: a thumb sliding across the corner must not take the player out of the match.
	LeaveButton->SetTouchMethod(EButtonTouchMethod::PreciseTap);
	SetButtonGround(LeaveButton, 0.6f);
	LeaveButton->OnClicked.AddDynamic(this, &ThisClass::HandleLeaveClicked);
	AddToCanvas(Canvas, LeaveButton, FAnchors(0.f, 1.f), FVector2D(0.f, 1.f), TouchLeaveButtonInset);
	LeaveButton->SetVisibility(ESlateVisibility::Collapsed);

	BuildWeaponBar(Canvas);
	BuildHealPicker(Canvas);
	ApplyInterfaceSettings();
}

void UTouchHUDWidget::BuildHealPicker(UCanvasPanel* Canvas)
{
	using namespace IronveilUIStyle;

	UBorder* Ground = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Ground->SetBrush(MakeRoundedBrush(ScrimColor, CornerRadius));
	Ground->SetPadding(FMargin(6.f, 14.f, 6.f, 12.f));
	// Only the choices take fingers, so a drag begun between them still turns the view.
	Ground->SetVisibility(ESlateVisibility::Collapsed);
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Ground->SetContent(Row);
	for (int32 Index = 0; Index < TouchHealChoices; ++Index)
	{
		UTouchButtonWidget* Choice = WidgetTree->ConstructWidget<UTouchButtonWidget>(UTouchButtonWidget::StaticClass());
		Choice->Setup(IronveilIcons::Medkit, TouchHealChoiceDiameter, /*bWithCaption*/ true);
		Choice->OnPressChanged = [this, Index](bool bPressed)
		{
			if (bPressed)
			{
				ChooseHeal(Index);
			}
		};
		USizeBox* Cell = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Cell->SetMinDesiredWidth(TouchHealChoiceWidth);
		Cell->SetContent(Choice);
		Row->AddChildToHorizontalBox(Cell);
		HealChoices.Add(Choice);
		AllControls.Add(Choice);
	}
	HealPicker = Ground;
	AddToCanvas(Canvas, Ground, FAnchors(0.f), FVector2D(1.f, 0.5f), FVector2D::ZeroVector);
}

void UTouchHUDWidget::PlaceHealPicker()
{
	UCanvasPanelSlot* PickerSlot = HealPicker ? Cast<UCanvasPanelSlot>(HealPicker->Slot) : nullptr;
	const float AreaHeight = HealPicker && HealPicker->GetParent() ? HealPicker->GetParent()->GetCachedGeometry().GetLocalSize().Y : 0.f;
	if (!PickerSlot || AreaHeight <= 0.f)
	{
		return;
	}
	const FIronveilInterfaceChoices& Settings = UIronveilInterfaceSettings::Get();
	const FVector2D Anchor = IronveilTouchControls::GetSpotAnchor(Settings, EIronveilTouchSpot::Heal);
	// Towards the middle of the screen from wherever the player put the button, and never past the top or bottom.
	const bool bOnRight = Anchor.X >= 0.5;
	const float Reach = IronveilTouchControls::GetSpot(EIronveilTouchSpot::Heal).Diameter * Settings.ControlSize * 0.5f + TouchHealPickerGap;
	const float Height = Anchor.Y * AreaHeight;
	PickerSlot->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
	PickerSlot->SetAlignment(FVector2D(bOnRight ? 1.f : 0.f, 0.5f));
	PickerSlot->SetPosition(FVector2D(bOnRight ? -Reach : Reach, FMath::Clamp(Height, TouchHealPickerHalfHeight, AreaHeight - TouchHealPickerHalfHeight) - Height));
}

void UTouchHUDWidget::ChooseHeal(int32 Index)
{
	// One that would do nothing now stays where it is: the server would use another in its place.
	if (OfferedHeals.IsValidIndex(Index) && OfferedHeals[Index].bUseful && OnHealChosen)
	{
		HealPickerLeft = 0.f;
		OnHealChosen(OfferedHeals[Index].Item);
	}
}

void UTouchHUDWidget::UpdateHealPicker(const FIronveilHUDViewData& Data, float DeltaSeconds)
{
	if (HealButton->IsHeld() && HealHeldSeconds >= 0.f)
	{
		HealHeldSeconds += DeltaSeconds;
		if (HealHeldSeconds >= TouchHealHoldSeconds && Data.OtherHeals.Num() > 0)
		{
			HealHeldSeconds = -1.f;
			HealPickerLeft = TouchHealPickerSeconds;
			PlaceHealPicker();
		}
	}
	else if (HealPickerLeft > 0.f && !HealButton->IsHeld())
	{
		HealPickerLeft = FMath::Max(HealPickerLeft - DeltaSeconds, 0.f);
	}
	if (!HealButton->IsVisible() || Data.OtherHeals.IsEmpty() || Data.bScoreboardShown)
	{
		HealPickerLeft = 0.f;
	}
	const bool bOpen = HealPickerLeft > 0.f;
	SetWidgetShown(HealPicker, bOpen, ESlateVisibility::SelfHitTestInvisible);
	if (!bOpen)
	{
		return;
	}
	OfferedHeals = Data.OtherHeals;
	for (int32 Index = 0; Index < HealChoices.Num(); ++Index)
	{
		UTouchButtonWidget* Choice = HealChoices[Index];
		const bool bOffered = OfferedHeals.IsValidIndex(Index);
		Choice->SetShown(bOffered);
		if (UWidget* Cell = Choice->GetParent())
		{
			SetWidgetShown(Cell, bOffered, ESlateVisibility::SelfHitTestInvisible);
		}
		if (bOffered)
		{
			const FIronveilHealView& Heal = OfferedHeals[Index];
			Choice->SetIcon(Heal.Glyph);
			Choice->SetCaption(Heal.Name);
			Choice->SetBadge(Heal.Count);
			Choice->SetRenderOpacity(Heal.bUseful ? 1.f : TouchUselessOpacity);
		}
	}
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

	// The two weapons in a row, the one in hand wider.
	UHorizontalBox* Bar = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	for (int32 Index = 0; Index < 2; ++Index)
	{
		UTouchWeaponCardWidget* WeaponCard = WidgetTree->ConstructWidget<UTouchWeaponCardWidget>(UTouchWeaponCardWidget::StaticClass());
		WeaponCard->Setup(TouchCardSize);
		Bar->AddChildToHorizontalBox(WeaponCard)->SetPadding(FMargin(0.f, 0.f, Index == 0 ? TouchWeaponBarGap : 0.f, 0.f));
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
	const IronveilTouchControls::FSpot GrenadeSpot = IronveilTouchControls::GetSpot(EIronveilTouchSpot::Grenade);
	GrenadeSlot->Setup(GrenadeSpot.Diameter);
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
	AddToCanvas(Canvas, GrenadeSlot, FAnchors(GrenadeSpot.Anchor.X, GrenadeSpot.Anchor.Y), FVector2D(0.5f), FVector2D::ZeroVector);
	Bar->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	AddToCanvas(Canvas, Bar, FAnchors(0.5f, 1.f), FVector2D(0.f, 1.f), FVector2D(TouchWeaponBarLeft, -TouchBottomInset));
	WeaponBar = Bar;

	// The health number, and at the other end the helmet and vest worn (level and what is left); under them the bar, and
	// a heal in use while it runs.
	UVerticalBox* Vitals = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBox* HealthRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	HealthIcon = MakeHudIcon(WidgetTree, IronveilIcons::Health, 20.f);
	UHorizontalBoxSlot* HeartSlot = HealthRow->AddChildToHorizontalBox(HealthIcon);
	HeartSlot->SetVerticalAlignment(VAlign_Center);
	HeartSlot->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
	HealthNumber = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	UHorizontalBoxSlot* NumberSlot = HealthRow->AddChildToHorizontalBox(MakeTouchSized(WidgetTree, HealthNumber, FVector2D(TouchHealthNumberWidth, TouchGearChipHeight)));
	NumberSlot->SetVerticalAlignment(VAlign_Center);
	UProgressBar* NewGhostBar = nullptr;
	UProgressBar* NewHealthBar = nullptr;
	UWidget* Bars = UIronveilHUDWidget::MakeSegmentedHealthBar(WidgetTree, NewGhostBar, NewHealthBar);
	HealthGhostBar = NewGhostBar;
	HealthBar = NewHealthBar;
	GearStatus = WidgetTree->ConstructWidget<UGearStatusWidget>(UGearStatusWidget::StaticClass());
	GearStatus->Setup(TouchGearChipHeight, /*bWithBag*/ false);
	UHorizontalBoxSlot* GearSlot = HealthRow->AddChildToHorizontalBox(GearStatus);
	GearSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	GearSlot->SetHorizontalAlignment(HAlign_Right);
	GearSlot->SetVerticalAlignment(VAlign_Center);
	Vitals->AddChildToVerticalBox(HealthRow);
	Vitals->AddChildToVerticalBox(MakeTouchSized(WidgetTree, Bars, FVector2D(TouchHealthBarWidth, TouchHealthBarHeight)))->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));

	HealingBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	StyleProgressBar(HealingBar, BarTrackColor);
	HealingBar->SetFillColorAndOpacity(AccentColor);
	// Its room is kept while there is no heal, so the block above it never moves.
	UOverlay* HealingRoom = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	UHorizontalBox* KeptRoom = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddCentredToOverlay(HealingRoom, MakeTouchSized(WidgetTree, KeptRoom, FVector2D(TouchHealthBarWidth, TouchHealingBarHeight)));
	AddCentredToOverlay(HealingRoom, MakeTouchSized(WidgetTree, HealingBar, FVector2D(TouchHealthBarWidth, TouchHealingBarHeight)));
	Vitals->AddChildToVerticalBox(HealingRoom)->SetPadding(FMargin(0.f, 3.f, 0.f, 0.f));
	HealingBar->SetVisibility(ESlateVisibility::Collapsed);
	Vitals->SetVisibility(ESlateVisibility::HitTestInvisible);
	VitalsStrip = Vitals;
	// The health bar, not the heal's room under it, stands on the line of the weapon in hand.
	AddToCanvas(Canvas, Vitals, FAnchors(0.5f, 1.f), FVector2D(1.f, 1.f), FVector2D(TouchVitalsRight, -TouchBottomInset + 3.f + TouchHealingBarHeight));
}

AIronveilPlayerController* UTouchHUDWidget::GetIronveilController() const
{
	return Cast<AIronveilPlayerController>(GetOwningPlayer());
}

void UTouchHUDWidget::Refresh(const FIronveilHUDViewData& Data)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(TouchHUDWidget_Refresh);
	if (ShownInterfaceRevision != UIronveilInterfaceSettings::GetRevision())
	{
		ApplyInterfaceSettings();
	}
	AIronveilPlayerController* Controller = GetIronveilController();
	const bool bAlive = Data.bAlive;
	const bool bScoped = bAlive && Data.bScoped;
	// Aiming, what a fight behind cover needs stays: the stick, fire, scope, zoom, reload, the stances, jump, and the weapon
	// in hand with its rounds. The rest makes way for the view.
	// Knocked down, only the stick is left: no weapon, no stance, nothing to pick up.
	// On the way down from the plane, only the stick and the one big button.
	const bool bDropping = Data.DropStage != EIronveilDropStage::None;
	const bool bArmed = bAlive && !Data.bKnockedDown && !bDropping;
	const bool bFullSet = bArmed && !bScoped;
	// The scoreboard covers the middle: what stands there waits until it closes.
	const bool bMiddleFree = !Data.bScoreboardShown;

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
	if (UCanvasPanelSlot* BarSlot = WeaponBar ? Cast<UCanvasPanelSlot>(WeaponBar->Slot) : nullptr)
	{
		BarSlot->SetPosition(FVector2D(bScoped ? GetAimingBarLeft() : TouchWeaponBarLeft, -TouchBottomInset));
	}
	FireButton->SetShown(bArmed);
	ScopeButton->SetShown(bArmed);
	ScopeButton->SetToggled(bAlive && Data.bAiming);
	ScoreboardButton->SetToggled(Data.bScoreboardShown);
	LeftFireButton->SetShown(bArmed && (!Controller || Controller->GetControlSettings().bLeftFireButton));

	ZoomButton->SetShown(bScoped && Data.bScopeCanZoom);
	const FText ZoomLabel = FText::Format(LOCTEXT("ZoomLabel", "{0}×"), FText::AsNumber(FMath::RoundToInt(Data.ScopeZoom)));
	if (!ZoomLabel.EqualTo(ShownZoomLabel))
	{
		ShownZoomLabel = ZoomLabel;
		ZoomButton->SetLabel(ZoomLabel);
	}

	SprintButton->SetShown(bFullSet);
	JumpButton->SetShown(bArmed && !Data.bCanVault);
	InspectPreviousButton->SetShown(Data.bSpectating && Data.SpectateCount > 1);
	InspectNextButton->SetShown(Data.bSpectating && Data.SpectateCount > 1);
	// The vault button breathes a little, so the chance to vault catches the eye without shouting.
	const float Pulse = 1.f + 0.06f * FMath::Sin((GetWorld() ? GetWorld()->GetRealTimeSeconds() : 0.f) * 6.f);
	VaultButton->SetShown(bArmed && Data.bCanVault);
	if (Data.bCanVault)
	{
		VaultButton->SetRenderScale(FVector2D(Pulse));
	}
	UpdateDrop(Data);
	CrouchButton->SetShown(bArmed);
	ProneButton->SetShown(bArmed);
	BackpackButton->SetShown(bFullSet);
	// The bag's level as its badge.
	BackpackButton->SetBadge(Data.BagLevel);
	CrouchButton->SetToggled(Data.bCrouched);
	ProneButton->SetToggled(Data.bProne);
	ReloadButton->SetShown(bArmed);
	ReloadButton->SetToggled(Data.bReloading);

	HealButton->SetShown(bFullSet && (Data.HealingItems > 0 || Data.bHealing));
	HealButton->SetBadge(Data.HealingItems);
	HealButton->SetToggled(Data.bHealing);
	if (Data.HealGlyph)
	{
		HealButton->SetIcon(Data.HealGlyph);
	}
	UpdateHealPicker(Data, GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.f);

	// The one context button: revive a teammate, stop reviving, open a loot box, swap for a weapon. The healing items on
	// offer take its place for the moment they stand there.
	PickUpButton->SetShown(bMiddleFree && HealPickerLeft <= 0.f && (bFullSet || Data.bReviving) && !Data.InteractCaption.IsEmpty());
	if (Data.InteractGlyph)
	{
		PickUpButton->SetIcon(Data.InteractGlyph);
	}
	PickUpButton->SetIconColor(Data.bInteractHelps ? IronveilUIStyle::CriticalColor : IronveilUIStyle::TextColor);
	if (!Data.InteractCaption.EqualTo(ShownInteractCaption))
	{
		ShownInteractCaption = Data.InteractCaption;
		PickUpButton->SetCaption(Data.InteractCaption);
	}

	for (int32 Index = 0; Index < WeaponCards.Num(); ++Index)
	{
		const FIronveilWeaponSlotView& SlotView = Data.WeaponSlots[Index];
		// Both hands are on a teammate while reviving, and the revive's own panel stands there.
		const bool bShown = bMiddleFree && !Data.bReviving && SlotView.bCarried && (bFullSet || (bArmed && SlotView.bActive));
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
	// It stands with reload and the heal at the right, clear of the scoreboard.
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

// ---------------------------------------------------------------------------------------------------------------------
// UTouchDropButtonWidget

UTouchDropButtonWidget* UTouchDropButtonWidget::Add(UWidgetTree* Tree, UCanvasPanel* Canvas)
{
	const IronveilTouchControls::FSpot Spot = IronveilTouchControls::GetSpot(EIronveilTouchSpot::Jump);
	UTouchDropButtonWidget* Button = Tree->ConstructWidget<UTouchDropButtonWidget>(UTouchDropButtonWidget::StaticClass());
	Button->Setup(Spot.Icon, TouchDropDiameter, /*bWithCaption*/ true);
	Button->SetIconShare(TouchDropIconShare);
	Button->SetCaptionSize(TouchDropCaptionSize);
	const FVector2D Anchor = IronveilTouchControls::GetSpotAnchor(UIronveilInterfaceSettings::Get(), EIronveilTouchSpot::Jump);
	// A caption hangs under the disc, so the disc's centre sits higher in the widget.
	IronveilUIStyle::AddToCanvas(Canvas, Button, FAnchors(Anchor.X, Anchor.Y), FVector2D(0.5f, 0.36f), FVector2D(-TouchDropInset, 0.f));
	Button->SetShown(false);
	return Button;
}

void UTouchDropButtonWidget::ShowDrop(const FIronveilHUDViewData& Data)
{
	const bool bShown = Data.bAlive && Data.DropStage != EIronveilDropStage::None && !Data.DropCaption.IsEmpty();
	SetShown(bShown);
	if (!bShown)
	{
		return;
	}
	if (!Data.DropCaption.EqualTo(ShownCaption))
	{
		ShownCaption = Data.DropCaption;
		SetCaption(Data.DropCaption);
	}
	SetIcon(Data.DropGlyph);
	SetWait(Data.DropWait);
	SetFilled(Data.bDropCalls);
	SetToggled(Data.bDropHeld);
	// It comes up once as its moment begins; for the canopy, which has a last moment, it goes on beating.
	const float Now = GetWorld() ? GetWorld()->GetRealTimeSeconds() : 0.f;
	if (Data.bDropCalls && !bCalled)
	{
		CalledAt = Now;
	}
	bCalled = Data.bDropCalls;
	const float Popped = FMath::Clamp((Now - CalledAt) / TouchDropPopSeconds, 0.f, 1.f);
	const bool bBeats = bCalled && Data.DropStage == EIronveilDropStage::FreeFall;
	const float Beat = bBeats ? 1.f + 0.06f * FMath::Sin((Now - CalledAt) * 6.f) : 1.f;
	SetRenderScale(FVector2D(bCalled ? FMath::Lerp(TouchDropPopFrom, 1.f, FMath::InterpEaseOut(0.f, 1.f, Popped, 2.f)) * Beat : 1.f));
}

void UTouchHUDWidget::UpdateDrop(const FIronveilHUDViewData& Data)
{
	const bool bInTheAir = Data.bAlive && Data.DropStage != EIronveilDropStage::None;
	DropButton->ShowDrop(Data);

	// Still there to be touched in the plane, so a thumb already pushing steers from the first moment of the jump.
	const bool bHidden = bInTheAir && Data.DropStage == EIronveilDropStage::Aboard && !Stick->IsHeld();
	const float DeltaSeconds = GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.f;
	const float NewStickShare = FMath::FInterpConstantTo(StickShare, bHidden ? 0.f : 1.f, DeltaSeconds, 1.f / TouchStickFadeSeconds);
	// They take a touch from the first moment on the ground: only the eye gets them softly.
	const float NewControlsShare = bInTheAir ? 0.f : FMath::FInterpConstantTo(ControlsShare, 1.f, DeltaSeconds, 1.f / TouchControlsFadeSeconds);
	if (NewStickShare != StickShare || NewControlsShare != ControlsShare)
	{
		StickShare = NewStickShare;
		ControlsShare = NewControlsShare;
		ApplyControlOpacity();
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

	// Knocked down, the bar in the middle shows the knock health: an empty one here would say the player is dead.
	SetWidgetShown(VitalsStrip, Data.bAlive && !Data.bKnockedDown && !Data.bScoreboardShown);
	if (!Data.bAlive)
	{
		return;
	}
	const bool bLow = Data.HealthNormalized <= TouchLowHealthFraction;
	SetTextIfNew(HealthNumber, FText::AsNumber(FMath::CeilToInt(Data.Health)));
	SetColorIfNew(HealthIcon, bLow ? DangerColor : TextColor);
	HealthBar->SetPercent(Data.HealthNormalized);
	HealthGhostBar->SetPercent(HealthGhost.Advance(Data.HealthNormalized, GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.f));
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
	LogControl(TEXT("grenade"), GrenadeSlot);
	LogControl(TEXT("heal"), HealButton);
	LogControl(TEXT("healpicker"), HealPicker);
	LogControl(TEXT("pickup"), PickUpButton);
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
			{ TEXT("throw"), EIronveilTouchAction::Throw }, { TEXT("heal"), EIronveilTouchAction::Heal }, { TEXT("jump"), EIronveilTouchAction::Jump },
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
			UE_LOG(LogIronveil, Warning, TEXT("ironveil.Touch: 'stick down|move X Y', 'stick up', 'stick where', or '<sprint|fire|scope|crouch|prone|jump|throw|heal> down|up'."));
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
		TEXT("the move stick at that deflection in base radii (X right, Y forward; within 1.4 the base stays, past 1.45 forward arms ")
		TEXT("the lock); 'stick up' lifts it; 'stick where' logs the base centre and radius in screen pixels; ")
		TEXT("'sprint|fire|scope|crouch|prone|jump|throw|heal down|up' presses a button as its touch does. Delivered when the next ")
		TEXT("frame samples input, where a phone's touches arrive. 'layout' logs where the main controls sit, in layout units."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunTouchCommand));
}
#endif

#undef LOCTEXT_NAMESPACE
