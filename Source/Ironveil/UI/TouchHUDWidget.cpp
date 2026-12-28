#include "UI/TouchHUDWidget.h"

#include "Blueprint/SlateBlueprintLibrary.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateColorBrush.h"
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
#include "Components/SizeBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/IronveilLog.h"
#include "Engine/Texture2D.h"
#include "HAL/PlatformTime.h"
#include "Items/HealingDefinition.h"
#include "Player/IronveilPlayerController.h"
#include "Rendering/DrawElements.h"
#include "UI/GearWidgets.h"
#include "UI/IronveilHUDWidget.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"
#include "UI/LootHUDWidget.h"
#include "UI/MapWidgets.h"
#include "Widgets/Input/SVirtualJoystick.h"

#if !UE_BUILD_SHIPPING
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "Misc/CoreDelegates.h"
#include "UObject/UObjectIterator.h"
#endif

#if PLATFORM_ANDROID
// The engine's own (AndroidJNI.cpp), which no header declares; its input layer calls it in the same way.
extern void AndroidThunkCpp_Vibrate(int32 Intensity, int32 Duration);
#endif

#define LOCTEXT_NAMESPACE "IronveilTouchHUD"

namespace
{
	// The layout: every control where a shooter's thumbs already look for it. Anchors are fractions of the safe area; sizes are
	// layout units, which are pixels on a 1080-tall screen and are scaled to any other by the UI's DPI rule. Drawn on a 20:9
	// phone (2400 x 1080), where nothing overlaps; a narrower screen keeps every distance to the thumb's own edge (FPlaces).
	constexpr float TouchLayoutWidth = 2400.f;
	constexpr float TouchLayoutHeight = 1080.f;
	/** A control that makes room looks for a free place in rings so far apart round its own (layout units), at so many degrees, and no further out than this (FPlaces). */
	constexpr double TouchMakeRoomStep = 10.0;
	constexpr double TouchMakeRoomTurn = 15.0;
	constexpr double TouchMakeRoomFurthest = 700.0;

	/** The menu and the scoreboard: in a column beside the minimap, or on a map without a picture side by side, so far from the corner. */
	constexpr float TouchSystemDiameter = 76.f;
	constexpr float TouchSystemCorner = 80.f;
	/** From their discs to the minimap, which takes taps of its own: as much as a thumb has round them. */
	constexpr float TouchBesideMapGap = 34.f;
	/** Between the middles of the two in that column: a thumb that means one of them never finds the other, and has all of the first below the screen's edge. */
	constexpr float TouchSystemStep = 150.f;
	/** Leave Match, in the bottom-left corner the stick and the bag leave free once the player is out. */
	const FVector2D TouchLeaveButtonSize(320.f, 128.f);
	/** A finger finds it so far over and under that as well. */
	constexpr float TouchLeaveReach = 8.f;
	const FVector2D TouchLeaveButtonInset(40.f, -40.f);
	/** It comes up under a thumb that was playing a moment ago: this long it only fades in and takes no tap. */
	constexpr float TouchLeaveSettleSeconds = 1.f;

	// Along the bottom, on one line: health to the left of the player's own figure and the weapons to the right of it and of the
	// weapon they hold up to the eye. One place for both: a thumb that changes weapons in a fight must not have to look for them.
	constexpr float TouchBottomInset = 46.f;
	/** Where each block starts, from the middle of the screen. */
	constexpr float TouchVitalsRight = -286.f;
	constexpr float TouchWeaponBarLeft = 250.f;
	/** On a narrow screen the buttons push them this far in and no further. */
	constexpr float TouchWeaponBarLeast = -46.f;
	const FVector2D TouchCardSize(280.f, 96.f);
	/** A finger finds a card this far over it and under it as well: 48 dp in all on the smallest phones. More of it below, where nothing else is; above, the largest reload button's reach ends just over it. */
	constexpr float TouchCardAbove = 10.f;
	constexpr float TouchCardBelow = 38.f;
	/** Between the cards and a round button beside them. */
	constexpr float TouchCardButtonGap = 14.f;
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

	/** Icons fill this much of a button; font sizes are points, three quarters of a layout unit. */
	constexpr float TouchIconFraction = 0.56f;
	/** The fire buttons are mostly empty disc: what they are is plain from their size. */
	constexpr float TouchLargeIconFraction = 0.36f;
	/** A label in the icon's place ("4×"). */
	constexpr float TouchLabelFraction = 0.36f;
	/** From this size a button's line comes from the larger art, so it stays as fine as on the others. */
	constexpr float TouchLargeDiameter = 140.f;
	constexpr float TouchPointsPerUnit = 0.75f;
	/** Down, or back up, in about 80 ms. The press itself is sent the moment the finger lands. */
	constexpr float TouchPressedScale = 0.94f;
	constexpr float TouchPressSpeed = 38.f;
	/** A finger landing just outside the drawn disc still counts, and none of the controls is ever smaller to a thumb than this radius: 48 dp across on the smallest phones, whose screens are 360 dp high. */
	constexpr float TouchReachShare = 0.56f;
	constexpr float TouchLeastReach = IronveilUIStyle::MatchTouchTarget * 0.5f;
	/** Where the ring stands in a round picture, as a share of its radius (IronveilUIResources). */
	constexpr float TouchRimShare = 0.94f;
	/** Coming and going, for the eye alone. */
	constexpr float TouchFadeInSeconds = 0.12f;
	constexpr float TouchFadeOutSeconds = 0.1f;
	/** An icon whose press would do nothing: paler than any that would, and still told apart. */
	constexpr float TouchDimmedOpacity = 0.42f;

	/** A count on its small dark disc, on the ring at the lower right (degrees from the top, clockwise). */
	constexpr float TouchCountAngle = 135.f;
	constexpr float TouchCountDiameter = 42.f;
	constexpr float TouchCountSize = 20.f;
	constexpr float TouchCountGround = 0.72f;
	/** On a dimmed button it steps back as well, but the figure can still be read. */
	constexpr float TouchCountDimmedOpacity = 0.6f;
	/** The word under a disc, in points, its distance from the ring, there and beside it, and what is left of the screen at its end. */
	constexpr float TouchCaptionSize = 22.f;
	constexpr float TouchCaptionGap = 6.f;
	constexpr float TouchCaptionSideGap = 14.f;
	constexpr float TouchCaptionEdgeGap = 24.f;
	/** What a line of it takes up, of its size; what is left to a disc beside it; and how far aside, in the button's own radius, that begins to be beside. */
	constexpr float TouchCaptionLine = 1.2f;
	constexpr float TouchCaptionDiscGap = 6.f;
	constexpr float TouchCaptionBeside = 1.25f;

	/** What runs goes round the button from the top, clockwise. */
	constexpr float TouchProgressWidth = 5.f;
	constexpr float TouchTrackOpacity = 0.18f;
	/** The ring a press sends out, and a call again and again: how far, how long, how strong, how often. */
	constexpr float TouchEchoWidth = 3.f;
	constexpr float TouchPressEchoReach = 1.22f;
	constexpr float TouchPressEchoSeconds = 0.18f;
	constexpr float TouchPressEchoOpacity = 0.45f;
	/** What the thumb feels of a press, in milliseconds and of 255 at most: a tick, not a buzz. */
	constexpr int32 TouchPulseMilliseconds = 10;
	constexpr int32 TouchPulseStrength = 120;
	constexpr float TouchCallEchoReach = 1.3f;
	constexpr float TouchCallEchoSeconds = 0.6f;
	constexpr float TouchCallEchoOpacity = 0.5f;
	constexpr float TouchCallEverySeconds = 1.2f;
	/** A press that does nothing: two short shakes, and its reason for as long as a glance takes. */
	constexpr float TouchShakeSeconds = 0.12f;
	constexpr float TouchShakeReach = 4.f;
	constexpr float TouchReasonSeconds = 1.2f;
	/** A level's marks at the foot of the ring (degrees): each one's length and the step from one to the next. */
	constexpr float TouchLevelMark = 16.f;
	constexpr float TouchLevelStep = 24.f;
	constexpr float TouchLevelWidth = 9.f;
	/** The pieces a circle's lines are drawn in (degrees). */
	constexpr float TouchArcStep = 6.f;
	/** A solid face stands over any ground without shutting it out altogether. */
	constexpr float TouchFilledOpacity = 0.94f;

	/** How far a finger may roll on a button before it turns the view (layout units). None on the triggers: they aim from the first moment. */
	constexpr float TouchTapSlack = 12.f;
	constexpr float TouchNoSlack = 0.f;
	/** Swap takes no finger this long after its word has come up, or stands for another weapon: it costs the player the one in hand. */
	constexpr float TouchSwapGuardSeconds = 0.25f;
	/** Nor does the button after a tap on Revive: the second tap of a hasty thumb would stop it again. */
	constexpr float TouchReviveGuardSeconds = 0.4f;
	/** Nor the canopy's as it comes up: a finger that was on its way there to turn the view must not open it. */
	constexpr float TouchOpenGuardSeconds = 0.25f;
	/** A wall just out of reach is still said for this long, or the word would flicker as the body sways. */
	constexpr double TouchVaultLingers = 0.2;
	/** Cancel stands this far to the side of the grenade and as far under it: past what an aim ever takes, and not straight below, where one that is lowered goes. */
	constexpr float TouchCancelAside = 210.f;
	/** Between the word under Cancel and the weapon cards, where it stands over them. */
	constexpr float TouchCancelOverCards = 45.f;
	/** The grenade's finger has gone to Cancel, and was not put down there, once it is this far from where it landed (layout units). */
	constexpr float TouchCancelTravel = 40.f;
	/** So far outside Cancel's own reach that finger already leaves the view alone: it aims at the button now. */
	constexpr float TouchCancelStill = 40.f;
	/** A finger that rested so long, or that has come back so far from its nearest point to Cancel, aims anew from there. */
	constexpr double TouchAimRestSeconds = 0.25;
	constexpr double TouchAimTurnBack = 20.0;
	/**
	 * On its way to Cancel already, and no longer turning the view: a finger that has gone so far without a pause, so swiftly (layout
	 * units a second) and so straight at it (the cosine of 12 degrees). An aim that happens to go that way loses nothing: what was
	 * held back is given as soon as the finger slows, turns or pauses.
	 */
	constexpr double TouchCancelMeant = 80.0;
	constexpr double TouchCancelSwift = 800.0;
	constexpr double TouchCancelStraight = 0.978;
	constexpr double TouchCancelPause = 0.1;
	/** One that is off the glass so soon and has gone so far swiped over the grenade to look round. An aimed throw takes longer, and a tap goes nowhere. */
	constexpr double TouchSwipeSeconds = 0.25;
	constexpr double TouchSwipeTravel = 60.0;
	/** The frame of a card that calls: off its edge, and how far the ring of the call goes from there; and how much of the call's colour lies behind the card. */
	constexpr float TouchCardFrameGap = 6.f;
	constexpr float TouchCardCallReach = 12.f;
	constexpr float TouchCardCallGround = 0.24f;
	/** Holding the card of the weapon in hand this long puts it away. */
	constexpr float TouchHolsterSeconds = 0.4f;

	/** Holding the heal button this long offers the other healing items; the press itself has healed already. */
	constexpr float TouchHealHoldSeconds = 0.4f;
	/** How long that offer stands without a choice. */
	constexpr float TouchHealChoicesSeconds = 4.f;
	constexpr int32 TouchHealChoices = 3;
	constexpr float TouchHealChoiceDiameter = 112.f;
	/** Their column: off the heal button's rim, how much lower than it (between the Nearby list over it and the weapon cards under it), and off the screen's top and bottom. */
	constexpr float TouchHealChoiceGap = 24.f;
	constexpr float TouchHealChoicesLower = 16.f;
	constexpr float TouchHealChoicesEdge = 10.f;
	/** Between what a thumb has of one of them and of the next. */
	constexpr float TouchHealChoiceApart = 4.f;
	/** The drop's buttons, half as large again as the jump button whose place the first takes, and further in for it. */
	constexpr float TouchDropDiameter = 172.f;
	constexpr float TouchDropCaptionSize = 24.f;
	constexpr float TouchDropInset = 40.f;
	/** The canopy's from there: further in and a little higher, a thumb's width clear of the first. */
	const FVector2D TouchOpenOffset(229.f, 86.f);
	constexpr float TouchDropEdge = 8.f;
	constexpr float TouchDropIconShare = 0.49f;
	/** A solid face held down: about 15 % darker to the eye. */
	constexpr float TouchFilledPressed = 0.7f;
	constexpr float TouchStickFadeSeconds = 0.25f;
	/** The middle of the map, as much of it as the match's minimap has room for. */
	const FBox2f TouchMapSample(FVector2f(0.3f, 0.3f), FVector2f(0.7f, 0.7f));
	/** The stick's line at rest, against full strength under a thumb. */
	constexpr float TouchStickRestOpacity = 0.9f;
	/** Its thumb, of the base's diameter. */
	constexpr float TouchStickThumbShare = 0.42f;
	/** Between its ring and the screen's edge (pixels), when a thumb lands close to it. */
	constexpr float TouchStickEdgeGap = 8.f;
	/** The health strip's left end from the middle of the screen and its top from the bottom, with some air, in layout units. */
	constexpr float TouchHealthStripReach = 630.f;
	constexpr float TouchHealthStripTop = 112.f;
	/** The lock marker stays this far below the screen's top, under the counts there. */
	constexpr float TouchLockTop = 66.f;
	/** How far up from the base's middle its lock marker is, in base diameters, and the marker's size. */
	constexpr float TouchLockMarkerRise = 1.2f;
	constexpr float TouchLockMarkerSize = 76.f;
	/** Between the marker and the control beside it (layout units). */
	constexpr float TouchLockMarkerGap = 12.f;
	/** Its padlock closes up at the usual share of so small a disc. */
	constexpr float TouchLockIconShare = 0.6f;
	/** How fast a button goes from under the held stick, and comes back. */
	constexpr float TouchCoveredFadeSeconds = 0.1f;
	/** From how much of a push the arc on the base's line shows, and fully (base radii). */
	constexpr float TouchArcFrom = 0.15f;
	constexpr float TouchArcFull = 0.4f;
	/** The drawing's way back when the finger lifts; the movement has stopped already. */
	constexpr float TouchStickReturnSeconds = 0.12f;
	/** The spectator's arrows: level with the strip along the bottom, close to either end of it whatever the screen's shape. */
	constexpr float TouchInspectDiameter = 112.f;
	constexpr float TouchInspectGap = 14.f;
	/** How far above the base (in base radii) the finger must go to arm the sprint lock. */
	constexpr float TouchLockArmDistance = 0.45f;
	/** Touches this near the base (in base radii) steer from it where it stands; a locked run's parked thumb is caught from further out. */
	constexpr float TouchStickReach = 1.05f;
	constexpr float TouchStickLockedReach = 1.4f;
	/**
	 * How far from the resting base a finger still finds the stick, in layout units: over the whole left of the screen but its
	 * uppermost quarter, under the buttons there; to its left and its lower edge on a tablet, beside a camera's cut-out and at
	 * the smallest size too, which shrinks this as well. To the right it reaches past the middle of any screen and is cut off
	 * where touches start to turn the view (AcceptsTouchAt).
	 */
	const FMargin TouchStickCatch(600.f, 520.f, 1200.f, 490.f);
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

	void SetTouchFontSize(UTextBlock* Text, float Points)
	{
		FSlateFontInfo Font = Text->GetFont();
		Font.Size = Points;
		Text->SetFont(Font);
	}

	void SetWidgetShown(UWidget* Widget, bool bShown, ESlateVisibility ShownVisibility = ESlateVisibility::HitTestInvisible)
	{
		const ESlateVisibility Target = bShown ? ShownVisibility : ESlateVisibility::Collapsed;
		if (Widget && Widget->GetVisibility() != Target)
		{
			Widget->SetVisibility(Target);
		}
	}

	/** A piece of a circle round Middle, clockwise from the top, From and Sweep in degrees. Sizes are the geometry's own units. */
	void PaintTouchArc(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Middle, float Radius, float From, float Sweep, float Width, const FLinearColor& Tint)
	{
		if (Sweep <= 0.f)
		{
			return;
		}
		const int32 Pieces = FMath::CeilToInt(Sweep / TouchArcStep);
		TArray<FVector2f> Points;
		Points.Reserve(Pieces + 1);
		for (int32 Index = 0; Index <= Pieces; ++Index)
		{
			const float Angle = FMath::DegreesToRadians(From + Sweep * Index / Pieces);
			Points.Add(Middle + FVector2f(FMath::Sin(Angle), -FMath::Cos(Angle)) * Radius);
		}
		// Slate takes a line's width in screen pixels.
		FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), MoveTemp(Points), ESlateDrawEffect::None, Tint, true, Width * Geometry.Scale);
	}

	/** How far a ring that lasts Seconds has come at Age, 0 to 1; 1, and nothing to draw, before it and after it. */
	float GetTouchEcho(float Age, float Seconds)
	{
		return Age >= 0.f ? FMath::Min(Age / Seconds, 1.f) : 1.f;
	}

	/** What a finger lands on is never smaller to it than a thumb needs. */
	float GetTouchReach(float Diameter)
	{
		return FMath::Max(Diameter * TouchReachShare, TouchLeastReach);
	}

	/** The glass answers a press to the thumb as well. Sent after what the press does, and played by the phone's own thread. */
	void PulseForPress()
	{
#if PLATFORM_ANDROID
		if (UIronveilInterfaceSettings::Get().bVibration)
		{
			AndroidThunkCpp_Vibrate(TouchPulseStrength, TouchPulseMilliseconds);
		}
#endif
	}

	/** Every picture a touch control can ever show, asked for while the layer is built: drawing one takes milliseconds, and the first press must not wait for it. */
	void WarmTouchPictures()
	{
		for (const EIronveilUITexture Picture : {
			EIronveilUITexture::TouchFace, EIronveilUITexture::TouchFacePressed, EIronveilUITexture::TouchFaceLit, EIronveilUITexture::TouchFaceDimmed, EIronveilUITexture::TouchFaceFilled,
			EIronveilUITexture::TouchFaceLarge, EIronveilUITexture::TouchFaceLargePressed, EIronveilUITexture::TouchFaceLargeLit, EIronveilUITexture::TouchFaceLargeDimmed, EIronveilUITexture::TouchFaceLargeFilled,
			EIronveilUITexture::TouchStickBase, EIronveilUITexture::TouchStickBaseHeld, EIronveilUITexture::TouchStickArc, EIronveilUITexture::TouchStickThumb, EIronveilUITexture::TouchStickThumbHeld,
			EIronveilUITexture::TouchFaceBare, EIronveilUITexture::SoftDisc })
		{
			UIronveilUIResources::GetTexture(Picture);
		}
	}
}

bool IronveilTouchControls::ShouldShow()
{
	return SVirtualJoystick::ShouldDisplayTouchInterface();
}

FVector2D IronveilTouchControls::GetSystemButtonPosition(int32 Row)
{
	return FVector2D(-(UMapHUDWidget::MinimapOffset.X + UMapHUDWidget::MinimapSize + TouchBesideMapGap + TouchSystemDiameter * 0.5f),
		UMapHUDWidget::MinimapOffset.Y + 0.5f * (UMapHUDWidget::MinimapSize - TouchSystemStep) + Row * TouchSystemStep);
}

float IronveilTouchControls::GetBottomLineHeight()
{
	return TouchBottomInset + static_cast<float>(TouchCardSize.Y);
}

IronveilTouchControls::FSpot IronveilTouchControls::GetSpot(EIronveilTouchSpot Spot)
{
	switch (Spot)
	{
	case EIronveilTouchSpot::Stick: return { FVector2D(0.14f, 0.73f), 290.f, 0 };
	case EIronveilTouchSpot::Fire: return { FVector2D(0.86f, 0.655f), 230.f, IronveilIcons::Fire };
	case EIronveilTouchSpot::LeftFire: return { FVector2D(0.085f, 0.40f), 150.f, IronveilIcons::Fire };
	// The right-hand column: sprint, scope, jump. Crouch and prone along the bottom.
	case EIronveilTouchSpot::Sprint: return { FVector2D(0.962f, 0.365f), 112.f, IronveilIcons::Sprint };
	case EIronveilTouchSpot::Scope: return { FVector2D(0.948f, 0.53f), 126.f, IronveilIcons::Scope };
	case EIronveilTouchSpot::Jump: return { FVector2D(0.952f, 0.70f), 126.f, IronveilIcons::Jump };
	case EIronveilTouchSpot::Crouch: return { FVector2D(0.848f, 0.885f), 126.f, IronveilIcons::Crouch };
	case EIronveilTouchSpot::Prone: return { FVector2D(0.94f, 0.885f), 112.f, IronveilIcons::Prone };
	// Over the fire button and clear of the Nearby list, the one place for what the moment offers: zoom through a scope, else what the player stands at.
	case EIronveilTouchSpot::Zoom: return { FVector2D(0.886f, 0.415f), 112.f, IronveilIcons::ZoomIn };
	case EIronveilTouchSpot::PickUp: return { FVector2D(0.886f, 0.415f), 126.f, IronveilIcons::PickUp };
	// On the inner side of the fire button, where the thumb rolls to between shots: reload lowest and nearest, then the heal and the grenade.
	case EIronveilTouchSpot::Reload: return { FVector2D(0.773f, 0.78f), 126.f, IronveilIcons::Reload };
	case EIronveilTouchSpot::Heal: return { FVector2D(0.765f, 0.63f), 112.f, IronveilIcons::Medkit };
	case EIronveilTouchSpot::Grenade: return { FVector2D(0.788f, 0.504f), 112.f, IronveilIcons::Grenade };
	// As deep in the corner as its touch area still lies on the screen at every size: the thumb that moves comes down between here and the stick.
	case EIronveilTouchSpot::Backpack: return { FVector2D(0.036f, 0.925f), 112.f, IronveilIcons::Backpack };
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
	case EIronveilTouchSpot::PickUp: return LOCTEXT("SpotPickUp", "Take, open, revive");
	case EIronveilTouchSpot::Backpack: return LOCTEXT("SpotBackpack", "Backpack");
	default: return FText::GetEmpty();
	}
}

namespace
{
	/** A spot's own place on a screen of this width: a thumb reaches from its own edge, so that distance stays, whatever the screen's shape. */
	FVector2D KeepReach(const FVector2D& Anchor, double AreaWidth)
	{
		const double Share = TouchLayoutWidth / AreaWidth;
		return FVector2D(Anchor.X < 0.5 ? Anchor.X * Share : 1.0 - (1.0 - Anchor.X) * Share, Anchor.Y);
	}

	/** The thumbs rest on these: they never make room by themselves. */
	bool StaysPut(EIronveilTouchSpot Spot)
	{
		return Spot == EIronveilTouchSpot::Stick || Spot == EIronveilTouchSpot::Fire || Spot == EIronveilTouchSpot::LeftFire;
	}

	/** Zoom and what the player stands at share a place: they are never there together. */
	bool ShareTheirPlace(EIronveilTouchSpot One, EIronveilTouchSpot Other)
	{
		return (One == EIronveilTouchSpot::Zoom && Other == EIronveilTouchSpot::PickUp) || (One == EIronveilTouchSpot::PickUp && Other == EIronveilTouchSpot::Zoom);
	}

	/** From the safe area's right edge to the left end of what stands in the minimap's corner. */
	double GetMinimapCornerWidth()
	{
		return UMapHUDWidget::MinimapOffset.X + UMapHUDWidget::MinimapSize + TouchBesideMapGap + TouchSystemDiameter;
	}

	/** Where a finger begins to find the cards, on a safe area so high. */
	double GetCardsTouchTop(const FVector2D& AreaSize)
	{
		return AreaSize.Y - TouchBottomInset - TouchCardSize.Y - TouchCardAbove;
	}

	double GetTwoCardsWidth()
	{
		return TouchCardSize.X * (1.0 + UWeaponCardWidget::CarriedWidthShare) + TouchWeaponBarGap;
	}

	/** Does a round control there touch what never moves: the line along the bottom, the minimap's corner, the Nearby list? */
	bool IsOnFixedPart(const FVector2D& Middle, double Reach, const FVector2D& AreaSize)
	{
		const double BottomLineTop = GetCardsTouchTop(AreaSize);
		const double CornerLeft = AreaSize.X - GetMinimapCornerWidth() - (TouchLeastReach - TouchSystemDiameter * 0.5);
		const FBox2D Parts[] = {
			FBox2D(FVector2D(AreaSize.X * 0.5 - TouchHealthStripReach, BottomLineTop), FVector2D(AreaSize.X * 0.5 + TouchWeaponBarLeft + GetTwoCardsWidth(), AreaSize.Y)),
			FBox2D(FVector2D(CornerLeft, 0.0), FVector2D(AreaSize.X, UMapHUDWidget::MinimapOffset.Y + UMapHUDWidget::MinimapSize)),
			ULootHUDWidget::GetTouchListBox(AreaSize),
		};
		for (const FBox2D& Part : Parts)
		{
			if (Part.ComputeSquaredDistanceToPoint(Middle) < FMath::Square(Reach))
			{
				return true;
			}
		}
		return false;
	}
}

IronveilTouchControls::FPlaces::FPlaces(const FIronveilInterfaceChoices& Settings, const FVector2D& AreaSize)
	: Area(AreaSize.X > 0.0 && AreaSize.Y > 0.0 ? AreaSize : FVector2D(TouchLayoutWidth, TouchLayoutHeight))
	, SizeFactor(Settings.ControlSize)
{
	constexpr int32 SpotCount = static_cast<int32>(EIronveilTouchSpot::Count);
	bool bMoved[SpotCount];
	for (int32 Index = 0; Index < SpotCount; ++Index)
	{
		const FVector2D* Moved = Settings.ControlSpots.Find(static_cast<uint8>(Index));
		bMoved[Index] = Moved != nullptr;
		Anchors[Index] = Moved ? *Moved : KeepReach(GetSpot(static_cast<EIronveilTouchSpot>(Index)).Anchor, Area.X);
	}
	// Only now that all have their places: what steps aside must not land on another one.
	for (int32 Index = 0; Index < SpotCount; ++Index)
	{
		const EIronveilTouchSpot Spot = static_cast<EIronveilTouchSpot>(Index);
		for (int32 Other = 0; Other < SpotCount && !bMoved[Index] && !StaysPut(Spot); ++Other)
		{
			const EIronveilTouchSpot OtherSpot = static_cast<EIronveilTouchSpot>(Other);
			const double Room = 0.5 * SizeFactor * (GetSpot(Spot).Diameter + GetSpot(OtherSpot).Diameter);
			if (bMoved[Other] && !ShareTheirPlace(Spot, OtherSpot) && FVector2D::Distance(GetMiddle(Spot), GetMiddle(OtherSpot)) < Room)
			{
				MakeRoom(Spot, GetMiddle(OtherSpot));
				break;
			}
		}
	}
	constexpr int32 Zoom = static_cast<int32>(EIronveilTouchSpot::Zoom);
	constexpr int32 PickUp = static_cast<int32>(EIronveilTouchSpot::PickUp);
	if (!bMoved[Zoom] && !bMoved[PickUp])
	{
		Anchors[Zoom] = Anchors[PickUp];
	}
}

void IronveilTouchControls::FPlaces::MakeRoom(EIronveilTouchSpot Spot, const FVector2D& InTheWay)
{
	const FVector2D Home = GetMiddle(Spot);
	// What the player stands at has its word under it.
	const double Reach = GetTouchReach(GetSpot(Spot).Diameter * SizeFactor) + (Spot == EIronveilTouchSpot::PickUp ? TouchCaptionGap + TouchCaptionSize / TouchPointsPerUnit : 0.0);
	FVector2D Away = (Home - InTheWay).GetSafeNormal();
	if (Away.IsNearlyZero())
	{
		Away = FVector2D(Home.X < Area.X * 0.5 ? 1.0 : -1.0, 0.0);
	}
	// Straight away from what stands there first, then more and more to either side of that; and only then further out.
	for (double Far = TouchMakeRoomStep; Far <= TouchMakeRoomFurthest; Far += TouchMakeRoomStep)
	{
		for (double Turn = 0.0; Turn <= 180.0; Turn += TouchMakeRoomTurn)
		{
			for (const double Side : { 1.0, -1.0 })
			{
				const FVector2D Place = Home + Away.GetRotated(Turn * Side) * Far;
				if (IsFree(Place, Reach, Spot))
				{
					Anchors[static_cast<int32>(Spot)] = Place / Area;
					return;
				}
			}
		}
	}
	// Nowhere on this screen: it stays, and the layout editor marks the two.
}

bool IronveilTouchControls::FPlaces::IsFree(const FVector2D& Middle, double Reach, EIronveilTouchSpot Except) const
{
	if (Middle.X < Reach || Middle.X > Area.X - Reach || Middle.Y < Reach || Middle.Y > Area.Y - Reach || IsOnFixedPart(Middle, Reach, Area))
	{
		return false;
	}
	for (int32 Index = 0; Index < static_cast<int32>(EIronveilTouchSpot::Count); ++Index)
	{
		const EIronveilTouchSpot Other = static_cast<EIronveilTouchSpot>(Index);
		const float Diameter = GetSpot(Other).Diameter * SizeFactor;
		// The stick is found all over the left of the screen, wherever nothing else is: only its ring counts.
		const double OtherReach = Other == EIronveilTouchSpot::Stick ? Diameter * 0.5 : GetTouchReach(Diameter);
		if (Other != Except && !ShareTheirPlace(Except, Other) && FVector2D::Distance(Middle, GetMiddle(Other)) < Reach + OtherReach)
		{
			return false;
		}
	}
	return true;
}

float IronveilTouchControls::FPlaces::GetTouchRadius(EIronveilTouchSpot Spot) const
{
	const double Radius = 0.5 * GetSpot(Spot).Diameter * SizeFactor;
	double Beyond = GetTouchReach(GetSpot(Spot).Diameter * SizeFactor) - Radius;
	for (int32 Index = 0; Index < static_cast<int32>(EIronveilTouchSpot::Count); ++Index)
	{
		const EIronveilTouchSpot Other = static_cast<EIronveilTouchSpot>(Index);
		if (Other == Spot || Other == EIronveilTouchSpot::Stick || ShareTheirPlace(Spot, Other))
		{
			continue;
		}
		const double OtherRadius = 0.5 * GetSpot(Other).Diameter * SizeFactor;
		const double OtherBeyond = GetTouchReach(GetSpot(Other).Diameter * SizeFactor) - OtherRadius;
		const double Gap = FVector2D::Distance(GetMiddle(Spot), GetMiddle(Other)) - Radius - OtherRadius;
		// Half of what lies between the two discs, and what the other one leaves of its half. A disc itself is always found whole.
		Beyond = FMath::Min(Beyond, FMath::Max3(Gap * 0.5, Gap - OtherBeyond, 0.0));
	}
	return static_cast<float>(Radius + Beyond);
}

FVector2D IronveilTouchControls::GetAreaSize(const UWidget* Canvas)
{
	return Canvas ? FVector2D(Canvas->GetCachedGeometry().GetLocalSize()) : FVector2D::ZeroVector;
}

void IronveilTouchControls::PlaceNextThrow(UTouchButtonWidget& Button, const FPlaces& Places, const FVector2D& GrenadeAnchor)
{
	Button.SetSizeFactor(Places.GetSizeFactor());
	UCanvasPanelSlot* ButtonSlot = Cast<UCanvasPanelSlot>(Button.Slot);
	if (!ButtonSlot)
	{
		return;
	}
	// As near as a thumb can tell the two apart: what it has of one ends where the other begins.
	const double Reach = Button.GetTouchRadius();
	const FVector2D Inwards((GrenadeAnchor.X < 0.5 ? 1.0 : -1.0) * (Places.GetTouchRadius(EIronveilTouchSpot::Grenade) + Reach), 0.0);
	FVector2D Way = Inwards;
	for (const double Turn : { 0.0, 45.0, -45.0, 90.0, -90.0, 135.0, -135.0, 180.0 })
	{
		const FVector2D Turned = Inwards.GetRotated(Turn);
		if (Places.IsFree(GrenadeAnchor * Places.GetArea() + Turned, Reach, EIronveilTouchSpot::Grenade))
		{
			Way = Turned;
			break;
		}
	}
	ButtonSlot->SetAnchors(FAnchors(GrenadeAnchor.X, GrenadeAnchor.Y));
	ButtonSlot->SetPosition(Way);
}

float IronveilTouchControls::GetWeaponBarLeft(const FPlaces& Places)
{
	const FVector2D& Room = Places.GetArea();
	const double CardsWidth = GetTwoCardsWidth();
	const double CardTop = Room.Y - TouchBottomInset - TouchCardSize.Y - TouchCardButtonGap;
	const double TouchTop = GetCardsTouchTop(Room);
	double Left = TouchWeaponBarLeft;
	for (uint8 Index = 0; Index < static_cast<uint8>(EIronveilTouchSpot::Count); ++Index)
	{
		const EIronveilTouchSpot Spot = static_cast<EIronveilTouchSpot>(Index);
		const FVector2D Middle = Places.GetMiddle(Spot);
		const double Radius = GetSpot(Spot).Diameter * 0.5 * Places.GetSizeFactor();
		const double Reach = Places.GetTouchRadius(Spot);
		if (Middle.X > Room.X * 0.5 && (Middle.Y + Radius > CardTop || Middle.Y + Reach > TouchTop))
		{
			// It reaches down beside the cards, which end before it, and before what a thumb has of it.
			Left = FMath::Min(Left, Middle.X - FMath::Max(Radius + TouchCardButtonGap, Reach) - CardsWidth - Room.X * 0.5);
		}
	}
	return static_cast<float>(FMath::Max(Left, static_cast<double>(TouchWeaponBarLeast)));
}

namespace
{
	/** Cancel's room there, in layout units: on the screen, over the weapon cards, off the minimap's corner and off all that shows while a throw is aimed. */
	bool IsFreeForCancel(const IronveilTouchControls::FPlaces& Places, const FVector2D& Middle)
	{
		const FVector2D& AreaSize = Places.GetArea();
		const float Diameter = IronveilTouchControls::GetSpot(EIronveilTouchSpot::Reload).Diameter * Places.GetSizeFactor();
		const double Radius = 0.5 * Diameter;
		const double Foot = Middle.Y + Radius + TouchCaptionGap + TouchCaptionSize / TouchPointsPerUnit;
		const bool bInCorner = Middle.X + Radius > AreaSize.X - GetMinimapCornerWidth() && Middle.Y - Radius < UMapHUDWidget::MinimapOffset.Y + UMapHUDWidget::MinimapSize;
		if (Middle.X < Radius || Middle.X > AreaSize.X - Radius || Middle.Y < Radius || Foot > AreaSize.Y - TouchBottomInset - TouchCardSize.Y || bInCorner)
		{
			return false;
		}
		for (const EIronveilTouchSpot Spot : { EIronveilTouchSpot::Stick, EIronveilTouchSpot::Fire, EIronveilTouchSpot::LeftFire, EIronveilTouchSpot::Sprint, EIronveilTouchSpot::Scope,
			EIronveilTouchSpot::Jump, EIronveilTouchSpot::Crouch, EIronveilTouchSpot::Prone, EIronveilTouchSpot::Heal, EIronveilTouchSpot::Backpack })
		{
			if (FVector2D::Distance(Places.GetMiddle(Spot), Middle) < GetTouchReach(Diameter) + Places.GetTouchRadius(Spot))
			{
				return false;
			}
		}
		return true;
	}

	/** How low Cancel may stand at that distance across the screen, so that its word and the weapon in the card under it do not crowd each other. */
	double FindLowestOverCards(const IronveilTouchControls::FPlaces& Places, double X)
	{
		const FVector2D& AreaSize = Places.GetArea();
		const double Radius = 0.5 * IronveilTouchControls::GetSpot(EIronveilTouchSpot::Reload).Diameter * Places.GetSizeFactor();
		const double Left = AreaSize.X * 0.5 + IronveilTouchControls::GetWeaponBarLeft(Places);
		if (X + Radius < Left || X - Radius > Left + GetTwoCardsWidth())
		{
			return AreaSize.Y;
		}
		const double Word = Radius * TouchRimShare + TouchCaptionGap + TouchCaptionLine * TouchCaptionSize / TouchPointsPerUnit;
		return AreaSize.Y - TouchBottomInset - TouchCardSize.Y - TouchCancelOverCards - Word;
	}

	/** The room across the screen for the word under what the player stands at, between the discs on either side of it. */
	FVector2D FindWordRoom(const IronveilTouchControls::FPlaces& Places)
	{
		const FVector2D Middle = Places.GetMiddle(EIronveilTouchSpot::PickUp);
		const double Size = Places.GetSizeFactor();
		const double Own = 0.5 * IronveilTouchControls::GetSpot(EIronveilTouchSpot::PickUp).Diameter * Size;
		const double Top = Middle.Y + Own * TouchRimShare + TouchCaptionGap;
		const double Foot = Top + TouchCaptionLine * TouchCaptionSize / TouchPointsPerUnit;
		FVector2D Room(0.0, Places.GetArea().X);
		for (uint8 Index = 0; Index < static_cast<uint8>(EIronveilTouchSpot::Count); ++Index)
		{
			const EIronveilTouchSpot Spot = static_cast<EIronveilTouchSpot>(Index);
			const FVector2D Other = Places.GetMiddle(Spot);
			const double Aside = Other.X - Middle.X;
			const double Radius = 0.5 * IronveilTouchControls::GetSpot(Spot).Diameter * Size + TouchCaptionDiscGap;
			const double Level = Other.Y - FMath::Clamp(Other.Y, Top, Foot);
			// From what lies over or under the word no step aside gets it away. The button itself is one of those.
			if (FMath::Abs(Level) >= Radius || FMath::Abs(Aside) <= Own * TouchCaptionBeside)
			{
				continue;
			}
			const double Reach = FMath::Sqrt(FMath::Square(Radius) - FMath::Square(Level));
			if (Aside > 0.0)
			{
				Room.Y = FMath::Min(Room.Y, Other.X - Reach);
			}
			else
			{
				Room.X = FMath::Max(Room.X, Other.X + Reach);
			}
		}
		return Room;
	}

	/** Cancel's middle in layout units: towards the middle of the screen and down from the grenade, wherever the player has that, or the next corner round it that is free. */
	FVector2D FindCancelPlace(const IronveilTouchControls::FPlaces& Places)
	{
		const FVector2D Grenade = Places.GetMiddle(EIronveilTouchSpot::Grenade);
		const double Step = TouchCancelAside * FMath::Max(Places.GetSizeFactor(), 1.f);
		const double Inwards = Grenade.X < Places.GetArea().X * 0.5 ? Step : -Step;
		for (const FVector2D& Way : { FVector2D(Inwards, Step), FVector2D(Inwards, -Step), FVector2D(-Inwards, Step), FVector2D(-Inwards, -Step) })
		{
			const FVector2D Place = Grenade + Way;
			if (IsFreeForCancel(Places, Place))
			{
				const FVector2D Raised(Place.X, FMath::Min(Place.Y, FindLowestOverCards(Places, Place.X)));
				return IsFreeForCancel(Places, Raised) ? Raised : Place;
			}
		}
		// Reload is away while a throw is aimed.
		return Places.GetMiddle(EIronveilTouchSpot::Reload);
	}
}

UWidget* IronveilTouchControls::AddFixedOutlines(UWidgetTree* Tree, UCanvasPanel* Canvas, UTexture2D* MapPicture)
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

	// The minimap, with the player in its middle, and the two system buttons beside it.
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
	const TCHAR SystemIcons[] = { IronveilIcons::Pause, IronveilIcons::Leaderboard };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(SystemIcons); ++Index)
	{
		AddFixed(MakeIcon(Tree, SystemIcons[Index], 30.f, TextColor), FAnchors(1.f, 0.f), FVector2D(0.5f), GetSystemButtonPosition(Index));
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
	return Weapons;
}

// ---------------------------------------------------------------------------------------------------------------------
// UTouchControlWidget

void UTouchControlWidget::Release()
{
	LeftFinger.Reset();
	if (Finger.IsSet())
	{
		Finger.Reset();
		OnFingerLost();
	}
}

void UTouchControlWidget::SetShown(bool bShown, bool bAtOnce)
{
	const float Target = bShown ? 1.f : 0.f;
	if (bShown == bWanted && (!bAtOnce || FadeShare == Target))
	{
		return;
	}
	if (bAtOnce)
	{
		FadeShare = Target;
	}
	bWanted = bShown;
	if (!bShown && Finger.IsSet())
	{
		if (TurnsView())
		{
			LeftFinger = Finger;
			LeftScreenPosition = LastScreenPosition;
		}
		Finger.Reset();
		OnFingerLost();
	}
	// On its way out it is still drawn, but no finger finds it. While one is left on it, it stays, with nothing to see: Slate
	// takes a finger from a widget that has collapsed.
	SetWidgetShown(this, !IsDone(), bShown ? ESlateVisibility::Visible : ESlateVisibility::HitTestInvisible);
	SetRenderOpacity(FadeShare * LayerOpacity);
}

void UTouchControlWidget::SetLayerOpacity(float Opacity)
{
	if (Opacity != LayerOpacity)
	{
		LayerOpacity = Opacity;
		SetRenderOpacity(FadeShare * LayerOpacity);
	}
}

void UTouchControlWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	const float Target = bWanted ? 1.f : 0.f;
	if (FadeShare != Target)
	{
		FadeShare = FMath::FInterpConstantTo(FadeShare, Target, InDeltaTime, 1.f / (bWanted ? TouchFadeInSeconds : TouchFadeOutSeconds));
		SetRenderOpacity(FadeShare * LayerOpacity);
	}
	if (IsDone())
	{
		SetVisibility(ESlateVisibility::Collapsed);
	}
}

bool UTouchControlWidget::TakesFingerAt(const FVector2D& ScreenPosition) const
{
	const FGeometry& Geometry = GetCachedGeometry();
	return bWanted && Geometry.IsUnderLocation(ScreenPosition) && AcceptsTouchAt(FVector2D(Geometry.AbsoluteToLocal(ScreenPosition)), FVector2D(Geometry.GetLocalSize()));
}

FReply UTouchControlWidget::NativeOnTouchStarted(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	const FVector2D ScreenPosition = InGestureEvent.GetScreenSpacePosition();
	if (bWanted && AcceptsTouchAt(InGeometry.AbsoluteToLocal(ScreenPosition), InGeometry.GetLocalSize()))
	{
		return TakeFinger(InGestureEvent, InGeometry, ScreenPosition);
	}
	// Slate has found this box, and asks no other one the finger is in as well: the round shapes sort that out here.
	UTouchControlWidget* Neighbour = FindNeighbourAt ? FindNeighbourAt(*this, ScreenPosition) : nullptr;
	return Neighbour ? Neighbour->TakeFinger(InGestureEvent, Neighbour->GetCachedGeometry(), ScreenPosition) : FReply::Unhandled();
}

FReply UTouchControlWidget::TakeFinger(const FPointerEvent& Event, const FGeometry& Geometry, const FVector2D& LandedAt)
{
	if (Finger.IsSet())
	{
		// One finger per control; a second finger on it does nothing.
		return FReply::Handled();
	}
	Finger = Event.GetPointerIndex();
	LandedScreenPosition = LandedAt;
	LastScreenPosition = Event.GetScreenSpacePosition();
	OnFingerDown(Geometry.AbsoluteToLocal(LandedAt), Geometry.GetLocalSize());
	const FVector2D Since = LastScreenPosition - LandedAt;
	if (!Since.IsZero())
	{
		OnFingerMove(Geometry.AbsoluteToLocal(LastScreenPosition), Geometry.GetLocalSize(), Since);
	}
	// Capture keeps this finger's moves and lift coming here even once it slides off the control.
	return FReply::Handled().CaptureMouse(TakeWidget());
}

FReply UTouchControlWidget::NativeOnTouchMoved(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	const FVector2D ScreenPosition = InGestureEvent.GetScreenSpacePosition();
	if (LeftFinger.IsSet() && LeftFinger.GetValue() == InGestureEvent.GetPointerIndex())
	{
		const FVector2D LeftDelta = ScreenPosition - LeftScreenPosition;
		LeftScreenPosition = ScreenPosition;
		OnLeftFingerMove(LeftDelta);
		return FReply::Handled();
	}
	if (!Finger.IsSet() || Finger.GetValue() != InGestureEvent.GetPointerIndex())
	{
		return FReply::Unhandled();
	}
	const FVector2D ScreenDelta = ScreenPosition - LastScreenPosition;
	LastScreenPosition = ScreenPosition;
	OnFingerMove(InGeometry.AbsoluteToLocal(ScreenPosition), InGeometry.GetLocalSize(), ScreenDelta);
	if (UTouchControlWidget* const Heir = FindHeir())
	{
		Finger.Reset();
		OnFingerLost();
		return Heir->TakeFinger(InGestureEvent, Heir->GetCachedGeometry(), LandedScreenPosition);
	}
	return FReply::Handled();
}

FReply UTouchControlWidget::NativeOnTouchEnded(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	if (LeftFinger.IsSet() && LeftFinger.GetValue() == InGestureEvent.GetPointerIndex())
	{
		LeftFinger.Reset();
		return FReply::Handled().ReleaseMouseCapture();
	}
	if (!Finger.IsSet() || Finger.GetValue() != InGestureEvent.GetPointerIndex())
	{
		return FReply::Unhandled();
	}
	LastScreenPosition = InGestureEvent.GetScreenSpacePosition();
	Finger.Reset();
	OnFingerUp();
	return FReply::Handled().ReleaseMouseCapture();
}

void UTouchControlWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	Super::NativeOnMouseCaptureLost(CaptureLostEvent);
	if (LeftFinger.IsSet() && LeftFinger.GetValue() == CaptureLostEvent.PointerIndex)
	{
		LeftFinger.Reset();
	}
	if (Finger.IsSet() && Finger.GetValue() == CaptureLostEvent.PointerIndex)
	{
		Finger.Reset();
		OnFingerLost();
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// UTouchButtonWidget

void UTouchButtonWidget::Setup(TCHAR Icon, float InDiameter)
{
	using namespace IronveilUIStyle;

	BaseDiameter = InDiameter;
	Diameter = InDiameter;
	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
	const auto AddInMiddle = [Canvas](UWidget* Part, const FVector2D& Alignment)
	{
		AddToCanvas(Canvas, Part, FAnchors(0.5f), Alignment, FVector2D::ZeroVector);
	};

	UOverlay* Stack = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	Disc = MakeImage(WidgetTree, GetFace(), FVector2D(Diameter));
	AddCentredToOverlay(Stack, Disc);
	if (Icon != 0)
	{
		ShownIcon = Icon;
		IconText = MakeHudIcon(WidgetTree, Icon, Diameter * TouchIconFraction * TouchPointsPerUnit);
		AddCentredToOverlay(Stack, IconText);
	}
	else
	{
		LabelText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading);
		AddCentredToOverlay(Stack, LabelText);
	}
	WaitText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Number);
	AddCentredToOverlay(Stack, WaitText);
	WaitText->SetVisibility(ESlateVisibility::Collapsed);
	DiscStack = MakeTouchSized(WidgetTree, Stack, FVector2D(Diameter));
	DiscStack->SetRenderTransformPivot(FVector2D(0.5f));
	AddInMiddle(DiscStack, FVector2D(0.5f));

	UOverlay* Plate = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	AddCentredToOverlay(Plate, MakeImage(WidgetTree, EIronveilUITexture::SoftDisc, FVector2D(TouchCountDiameter), BackdropColor.CopyWithNewOpacity(TouchCountGround)));
	CountText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	SetTouchFontSize(CountText, TouchCountSize);
	AddCentredToOverlay(Plate, CountText);
	CountPlate = Plate;
	AddInMiddle(CountPlate, FVector2D(0.5f));
	CountPlate->SetVisibility(ESlateVisibility::Collapsed);

	CaptionText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption);
	SetTouchFontSize(CaptionText, TouchCaptionSize);
	AddInMiddle(CaptionText, FVector2D(0.5f, 0.f));
	CaptionText->SetVisibility(ESlateVisibility::Collapsed);

	// What hangs out of the box, a caption or a count, is drawn all the same: nothing here clips.
	TouchBox = MakeTouchSized(WidgetTree, Canvas, FVector2D(2.f * GetTouchRadius()));
	WidgetTree->RootWidget = TouchBox;
	// The widget itself takes the touches; nothing inside it does.
	TouchBox->SetVisibility(ESlateVisibility::HitTestInvisible);
	Look.Show = EIronveilTouchShow::Shown;
	ApplySize();
	SetVisibility(ESlateVisibility::Visible);
}

bool UTouchButtonWidget::IsLarge() const
{
	return BaseDiameter >= TouchLargeDiameter;
}

float UTouchButtonWidget::GetTouchRadius() const
{
	return TouchRadius.IsSet() ? TouchRadius.GetValue() : GetTouchReach(Diameter);
}

void UTouchButtonWidget::SetTouchRadius(float Radius)
{
	TouchRadius = Radius;
	ApplySize();
}

void UTouchButtonWidget::SetSizeFactor(float Factor)
{
	// Rebuilt at its new size rather than scaled as a picture, so the lines and the icon stay sharp.
	Diameter = BaseDiameter * Factor;
	ApplySize();
}

void UTouchButtonWidget::ApplySize()
{
	const FVector2D DiscSize(Diameter);
	Disc->SetDesiredSizeOverride(DiscSize);
	if (StickThumb)
	{
		StickThumb->SetDesiredSizeOverride(DiscSize * TouchStickThumbShare);
	}
	DiscStack->SetWidthOverride(Diameter);
	DiscStack->SetHeightOverride(Diameter);
	TouchBox->SetWidthOverride(2.f * GetTouchRadius());
	TouchBox->SetHeightOverride(2.f * GetTouchRadius());
	if (UTextBlock* Content = IconText ? IconText : LabelText)
	{
		const float Share = LabelText ? TouchLabelFraction : IconShare > 0.f ? IconShare : IsLarge() ? TouchLargeIconFraction : TouchIconFraction;
		// Words on the large faces keep the size they have on the others.
		SetTouchFontSize(Content, (LabelText ? FMath::Min(Diameter, TouchLargeDiameter) : Diameter) * Share * TouchPointsPerUnit);
	}
	const float Rim = Diameter * 0.5f * TouchRimShare;
	if (UCanvasPanelSlot* CountSlot = Cast<UCanvasPanelSlot>(CountPlate->Slot))
	{
		CountSlot->SetPosition(FVector2D(Rim * UE_INV_SQRT_2));
	}
	PlaceCaption();
}

void UTouchButtonWidget::ShowState(const FIronveilTouchState& State)
{
	SetShown(State.TakesTouch());
	if (!State.TakesTouch())
	{
		// It goes as it stood.
		EndRefusal();
		return;
	}
	const bool bNewCall = State.bCalling && !Look.bCalling;
	const bool bNewLook = State.Show != Look.Show || State.bLit != Look.bLit || State.bWarning != Look.bWarning || State.bCalling != Look.bCalling;
	const bool bNewProgress = State.Progress != Look.Progress;
	const bool bNewReason = RefusedAge >= 0.f && !State.Reason.EqualTo(Look.Reason);
	Look = State;
	KeepRefusalTrue(bNewReason);
	if (bNewCall)
	{
		CallAge = 0.f;
	}
	if (bNewLook)
	{
		ApplyLook();
	}
	if (bNewProgress)
	{
		Invalidate(EInvalidateWidgetReason::Paint);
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
	if (!Caption.EqualTo(OwnCaption))
	{
		OwnCaption = Caption;
		ShowCaption();
	}
}

void UTouchButtonWidget::SetCaptionPlace(ECaptionPlace InPlace)
{
	CaptionPlace = InPlace;
	PlaceCaption();
}

void UTouchButtonWidget::SetCaptionSpan(const FVector2D& Span)
{
	CaptionSpan = Span;
	PlaceCaption();
}

void UTouchButtonWidget::ShowCaption()
{
	const FText& Words = RefusedAge >= 0.f && !Look.Reason.IsEmpty() ? Look.Reason : OwnCaption;
	IronveilUIStyle::SetTextIfNew(CaptionText, Words);
	SetWidgetShown(CaptionText, !Words.IsEmpty());
	const UPanelWidget* Screen = GetParent();
	if (Screen && !Words.IsEmpty())
	{
		// Measured now, so that the first picture of a long word already has it in its place.
		IronveilUIStyle::MeasureNow(*CaptionText, *Screen);
		PlaceCaption();
	}
}

float UTouchButtonWidget::GetCaptionShift() const
{
	const UCanvasPanel* Screen = Cast<UCanvasPanel>(GetParent());
	const FGeometry& Own = GetCachedGeometry();
	const double Width = Screen ? FVector2D(Screen->GetCachedGeometry().GetLocalSize()).X : 0.0;
	if (Width <= 0.0 || FVector2D(Own.GetLocalSize()).X <= 0.0)
	{
		return 0.f;
	}
	const double Half = 0.5 * CaptionText->GetDesiredSize().X;
	const double Left = FMath::Max<double>(CaptionSpan.X, TouchCaptionEdgeGap) + Half;
	const double Right = FMath::Min<double>(CaptionSpan.Y, Width - TouchCaptionEdgeGap) - Half;
	const double Middle = FVector2D(Screen->GetCachedGeometry().AbsoluteToLocal(Own.GetAbsolutePositionAtCoordinates(FVector2D(0.5f)))).X;
	// Longer than its room, it goes over both ends of it alike.
	return static_cast<float>((Left <= Right ? FMath::Clamp(Middle, Left, Right) : 0.5 * (Left + Right)) - Middle);
}

void UTouchButtonWidget::FindCaptionSpot(ECaptionPlace Place, FVector2D& OutAlignment, FVector2D& OutPosition) const
{
	const float Rim = Diameter * 0.5f * TouchRimShare;
	if (Place == ECaptionPlace::Below)
	{
		OutAlignment = FVector2D(0.5f, 0.f);
		OutPosition = FVector2D(GetCaptionShift(), Rim + TouchCaptionGap);
		return;
	}
	const bool bLeft = Place == ECaptionPlace::Left;
	OutAlignment = FVector2D(bLeft ? 1.f : 0.f, 0.5f);
	OutPosition = FVector2D((Rim + TouchCaptionSideGap) * (bLeft ? -1.f : 1.f), 0.f);
}

FBox2D UTouchButtonWidget::GetCaptionBox(ECaptionPlace Place) const
{
	FVector2D Alignment;
	FVector2D Position;
	FindCaptionSpot(Place, Alignment, Position);
	const FVector2D Size(CaptionText->GetDesiredSize());
	return FBox2D(Position - Alignment * Size, Position + (FVector2D::UnitVector - Alignment) * Size);
}

void UTouchButtonWidget::PlaceCaption()
{
	UCanvasPanelSlot* CaptionSlot = Cast<UCanvasPanelSlot>(CaptionText->Slot);
	if (!CaptionSlot)
	{
		return;
	}
	FVector2D Alignment;
	FVector2D Position;
	FindCaptionSpot(CaptionPlace, Alignment, Position);
	if (!CaptionSlot->GetAlignment().Equals(Alignment))
	{
		CaptionSlot->SetAlignment(Alignment);
	}
	if (!CaptionSlot->GetPosition().Equals(Position, 0.5))
	{
		CaptionSlot->SetPosition(Position);
	}
}

void UTouchButtonWidget::SetCaptionSize(float Points)
{
	SetTouchFontSize(CaptionText, Points);
}

void UTouchButtonWidget::SetIconShare(float Share)
{
	IconShare = Share;
	ApplySize();
}

void UTouchButtonWidget::SetWait(int32 Seconds)
{
	if (Seconds == ShownWait)
	{
		return;
	}
	ShownWait = Seconds;
	WaitText->SetText(FText::AsNumber(Seconds));
	SetWidgetShown(WaitText, Seconds > 0);
	SetWidgetShown(IconText, Seconds <= 0);
}

void UTouchButtonWidget::SetToggled(bool bOn)
{
	if (bOn != Look.bLit)
	{
		Look.bLit = bOn;
		ApplyLook();
	}
}

void UTouchButtonWidget::SetWarning(bool bInWarning)
{
	if (bInWarning != Look.bWarning)
	{
		Look.bWarning = bInWarning;
		ApplyLook();
	}
}

void UTouchButtonWidget::SetDimmed(bool bDimmed, const FText& Reason)
{
	const EIronveilTouchShow Show = bDimmed ? EIronveilTouchShow::Dimmed : EIronveilTouchShow::Shown;
	const bool bNewReason = RefusedAge >= 0.f && !Reason.EqualTo(Look.Reason);
	Look.Reason = Reason;
	if (Show != Look.Show)
	{
		Look.Show = Show;
		ApplyLook();
	}
	KeepRefusalTrue(bNewReason);
}

void UTouchButtonWidget::SetCallsAloud(bool bAloud)
{
	bCallsAloud = bAloud;
	ApplyLook();
}

void UTouchButtonWidget::SetSignalColor(const TOptional<FLinearColor>& Color)
{
	if (Color != SignalColor)
	{
		SignalColor = Color;
		ApplyLook();
	}
}

void UTouchButtonWidget::SetCount(int32 Count)
{
	if (Count != ShownCount)
	{
		ShownCount = Count;
		CountText->SetText(FText::AsNumber(Count));
		SetWidgetShown(CountPlate, Count > 0);
	}
}

void UTouchButtonWidget::SetLevel(int32 Level)
{
	if (Level != ShownLevel)
	{
		ShownLevel = Level;
		Invalidate(EInvalidateWidgetReason::Paint);
	}
}

void UTouchButtonWidget::SetIcon(TCHAR Icon)
{
	if (IconText && Icon && Icon != ShownIcon)
	{
		ShownIcon = Icon;
		IconText->SetText(UIronveilUIResources::GetIconText(Icon));
	}
}

void UTouchButtonWidget::SetBare()
{
	bBare = true;
	ApplyLook();
}

void UTouchButtonWidget::ShowAsStick()
{
	StickThumb = IronveilUIStyle::MakeImage(WidgetTree, EIronveilUITexture::TouchStickThumb, FVector2D(Diameter * TouchStickThumbShare));
	if (UOverlay* Stack = Cast<UOverlay>(Disc->GetParent()))
	{
		AddCentredToOverlay(Stack, StickThumb);
	}
	ApplyLook();
}

bool UTouchButtonWidget::AcceptsTouchAt(const FVector2D& LocalPosition, const FVector2D& LocalSize) const
{
	return GuardLeft <= 0.f && FVector2D::Distance(LocalPosition, LocalSize * 0.5) <= GetTouchRadius();
}

void UTouchButtonWidget::OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize)
{
	Roll = FRoll();
	bPressDone = false;
	bUndecided = RimNeighbour && FVector2D::Distance(LocalPosition, LocalSize * 0.5) > Diameter * 0.5f * TouchRimShare
		&& !RimNeighbour->IsHeld() && RimNeighbour->TakesFingerAt(GetLandingPosition());
	if (bUndecided)
	{
		// It answers to the eye already.
		ApplyLook();
		return;
	}
	Press();
}

void UTouchButtonWidget::Press()
{
	EchoAge = 0.f;
	EndRefusal();
	TellWhyNot();
	ApplyLook();
	// Sent even so: what it does may have changed since the picture was drawn.
	if (OnPressChanged)
	{
		OnPressChanged(true);
	}
	PulseForPress();
}

void UTouchButtonWidget::OnFingerMove(const FVector2D& LocalPosition, const FVector2D& LocalSize, const FVector2D& ScreenDelta)
{
	if (bUndecided)
	{
		RollsPastTap(Roll, ScreenDelta);
		return;
	}
	TurnView(Roll, ScreenDelta);
}

UTouchControlWidget* UTouchButtonWidget::FindHeir() const
{
	// Another finger may have come down on the neighbour meanwhile.
	return bUndecided && Roll.bPastTap && !RimNeighbour->IsHeld() && RimNeighbour->TakesFingerAt(GetLandingPosition()) ? RimNeighbour.Get() : nullptr;
}

void UTouchButtonWidget::OnLeftFingerMove(const FVector2D& ScreenDelta)
{
	TurnView(LeftRoll, ScreenDelta);
}

void UTouchButtonWidget::TurnView(FRoll& InOutRoll, const FVector2D& ScreenDelta) const
{
	if (OnDragged && !ScreenDelta.IsNearlyZero() && RollsPastTap(InOutRoll, ScreenDelta))
	{
		OnDragged(ScreenDelta);
	}
}

bool UTouchButtonWidget::RollsPastTap(FRoll& InOutRoll, const FVector2D& ScreenDelta) const
{
	InOutRoll.Rolled += ScreenDelta;
	InOutRoll.bPastTap |= InOutRoll.Rolled.Size() >= DragSlack * GetCachedGeometry().Scale;
	return InOutRoll.bPastTap;
}

void UTouchButtonWidget::OnFingerUp()
{
	if (bUndecided)
	{
		bUndecided = false;
		if (Roll.bPastTap)
		{
			// It slid, and nobody was there to take it: not a tap.
			ApplyLook();
			return;
		}
		Press();
	}
	ApplyLook();
	if (OnPressChanged)
	{
		OnPressChanged(false);
	}
}

void UTouchButtonWidget::OnFingerLost()
{
	LeftRoll = Roll;
	if (bUndecided)
	{
		// It has pressed nothing yet, so there is nothing to let go of.
		bUndecided = false;
		ApplyLook();
		return;
	}
	if (OnTaken)
	{
		ApplyLook();
		OnTaken();
	}
	else
	{
		OnFingerUp();
	}
}

void UTouchButtonWidget::TellWhyNot()
{
	if (IsWanted() && Look.Show == EIronveilTouchShow::Dimmed)
	{
		RefusedAge = 0.f;
		ShowCaption();
	}
}

void UTouchButtonWidget::KeepRefusalTrue(bool bNewReason)
{
	if (RefusedAge >= 0.f && Look.Show != EIronveilTouchShow::Dimmed)
	{
		EndRefusal();
	}
	else if (bNewReason)
	{
		ShowCaption();
	}
}

void UTouchButtonWidget::EndRefusal()
{
	if (RefusedAge >= 0.f)
	{
		RefusedAge = -1.f;
		DiscStack->SetRenderTranslation(FVector2D::ZeroVector);
		ShowCaption();
	}
}

void UTouchButtonWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	GuardLeft = FMath::Max(GuardLeft - InDeltaTime, 0.f);
	if (CaptionText->IsVisible())
	{
		// Before the button was first drawn nobody could say how near the edge it stands.
		PlaceCaption();
	}
	const float Target = LooksHeld() ? TouchPressedScale : 1.f;
	bool bDraws = false;
	if (!FMath::IsNearlyEqual(PressScale, Target, 0.001f))
	{
		PressScale = FMath::FInterpTo(PressScale, Target, InDeltaTime, TouchPressSpeed);
		DiscStack->SetRenderScale(FVector2D(PressScale));
		bDraws = true;
	}
	if (RefusedAge >= 0.f)
	{
		RefusedAge += InDeltaTime;
		const float Shaken = FMath::Min(RefusedAge / TouchShakeSeconds, 1.f);
		DiscStack->SetRenderTranslation(FVector2D(TouchShakeReach * FMath::Sin(Shaken * 2.f * UE_TWO_PI), 0.f));
		if (RefusedAge >= TouchReasonSeconds)
		{
			EndRefusal();
		}
	}
	if (EchoAge >= 0.f)
	{
		EchoAge = EchoAge < TouchPressEchoSeconds ? EchoAge + InDeltaTime : -1.f;
		bDraws = true;
	}
	if (Look.bCalling)
	{
		CallAge = FMath::Fmod(CallAge + InDeltaTime, TouchCallEverySeconds);
		bDraws = true;
	}
	if (bDraws)
	{
		// The rings are drawn by hand, so Slate has to be told (Slate.EnableGlobalInvalidation, on phones).
		Invalidate(EInvalidateWidgetReason::Paint);
	}
}

int32 UTouchButtonWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled) + 1;
	const FLinearColor Tint = InWidgetStyle.GetColorAndOpacityTint();
	const FVector2f Middle = FVector2f(AllottedGeometry.GetLocalSize()) * 0.5f;
	const float Rim = Diameter * 0.5f * TouchRimShare;
	const auto PaintRing = [&](float Radius, float From, float Sweep, float Width, const FLinearColor& Color, float Opacity)
	{
		PaintTouchArc(OutDrawElements, Layer, AllottedGeometry, Middle, Radius, From, Sweep, Width, Tint * Color.CopyWithNewOpacity(Opacity));
	};
	const auto PaintEcho = [&](float Echo, float Reach, const FLinearColor& Color, float Opacity)
	{
		if (Echo < 1.f)
		{
			PaintRing(Rim * FMath::Lerp(1.f, Reach, Echo), 0.f, 360.f, TouchEchoWidth, Color, Opacity * (1.f - Echo));
		}
	};
	PaintEcho(GetTouchEcho(EchoAge, TouchPressEchoSeconds), TouchPressEchoReach, FLinearColor::White, TouchPressEchoOpacity);
	if (Look.bCalling)
	{
		PaintEcho(GetTouchEcho(CallAge, TouchCallEchoSeconds), TouchCallEchoReach, GetSignal(), TouchCallEchoOpacity);
	}
	// What runs goes round the button, and leaves the count on the rim its place.
	const float CountHalf = ShownCount > 0 ? FMath::RadiansToDegrees((TouchCountDiameter * 0.5f + TouchProgressWidth) / FMath::Max(Rim, 1.f)) : 0.f;
	const auto PaintRun = [&](float Share, const FLinearColor& Color, float Opacity)
	{
		const float Sweep = 360.f * FMath::Clamp(Share, 0.f, 1.f);
		PaintRing(Rim * PressScale, 0.f, FMath::Min(Sweep, TouchCountAngle - CountHalf), TouchProgressWidth, Color, Opacity);
		if (Sweep > TouchCountAngle + CountHalf)
		{
			PaintRing(Rim * PressScale, TouchCountAngle + CountHalf, Sweep - TouchCountAngle - CountHalf, TouchProgressWidth, Color, Opacity);
		}
	};
	if (Look.Progress >= 0.f)
	{
		PaintRun(1.f, FLinearColor::White, TouchTrackOpacity);
		PaintRun(Look.Progress, GetSignal(), 1.f);
	}
	for (int32 Index = 0; Index < ShownLevel; ++Index)
	{
		const float Mark = 180.f + (0.5f * (ShownLevel - 1) - Index) * TouchLevelStep;
		PaintRing(Rim * PressScale, Mark - TouchLevelMark * 0.5f, TouchLevelMark, TouchLevelWidth, IronveilUIStyle::TextColor, 1.f);
	}
	return Layer;
}

FLinearColor UTouchButtonWidget::GetSignal() const
{
	return SignalColor.Get(Look.bWarning ? IronveilUIStyle::CriticalColor : IronveilUIStyle::AccentColor);
}

EIronveilUITexture UTouchButtonWidget::GetFace() const
{
	const bool bLarge = IsLarge();
	if (StickThumb)
	{
		return IsHeld() ? EIronveilUITexture::TouchStickBaseHeld : EIronveilUITexture::TouchStickBase;
	}
	if (bCallsAloud && Look.bCalling)
	{
		return bLarge ? EIronveilUITexture::TouchFaceLargeFilled : EIronveilUITexture::TouchFaceFilled;
	}
	// Held or not: a coloured icon would drown in the bright glass of a press, which its size and the ring under the thumb show as well.
	if (Look.Show != EIronveilTouchShow::Dimmed && (Look.bWarning || Look.bLit || Look.bCalling))
	{
		return bLarge ? EIronveilUITexture::TouchFaceLargeLit : EIronveilUITexture::TouchFaceLit;
	}
	if (LooksHeld())
	{
		return bLarge ? EIronveilUITexture::TouchFaceLargePressed : EIronveilUITexture::TouchFacePressed;
	}
	if (Look.Show == EIronveilTouchShow::Dimmed)
	{
		return bLarge ? EIronveilUITexture::TouchFaceLargeDimmed : EIronveilUITexture::TouchFaceDimmed;
	}
	if (bBare)
	{
		return EIronveilUITexture::TouchFaceBare;
	}
	return bLarge ? EIronveilUITexture::TouchFaceLarge : EIronveilUITexture::TouchFace;
}

void UTouchButtonWidget::SetPressDone(bool bDone)
{
	if (bDone != bPressDone)
	{
		bPressDone = bDone;
		ApplyLook();
	}
}

void UTouchButtonWidget::ApplyLook()
{
	using namespace IronveilUIStyle;

	const bool bDimmed = Look.Show == EIronveilTouchShow::Dimmed;
	const bool bSolid = bCallsAloud && Look.bCalling;
	const bool bSignals = !bDimmed && (Look.bWarning || Look.bLit || Look.bCalling);
	const FLinearColor Signal = GetSignal();
	// The brush keeps its size; only the art changes.
	Disc->SetBrushFromTexture(UIronveilUIResources::GetTexture(GetFace()));
	const float Tone = LooksHeld() ? TouchFilledPressed : 1.f;
	Disc->SetColorAndOpacity(bSolid ? Signal * FLinearColor(Tone, Tone, Tone, TouchFilledOpacity) : bSignals ? Signal : FLinearColor::White);
	if (UTextBlock* Content = IconText ? IconText : LabelText)
	{
		SetColorIfNew(Content, bSolid ? OnAccentColor : bSignals ? Signal : TextColor);
		// The whole of it, for the dark edge round the letters keeps its own strength in a paler colour.
		Content->SetRenderOpacity(bDimmed && !bSolid ? TouchDimmedOpacity : 1.f);
	}
	if (CountPlate)
	{
		CountPlate->SetRenderOpacity(bDimmed && !bSolid ? TouchCountDimmedOpacity : 1.f);
	}
	Invalidate(EInvalidateWidgetReason::Paint);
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
	Arc = MakeImage(WidgetTree, EIronveilUITexture::TouchStickArc, FVector2D(BaseDiameter));
	AddToCanvas(Canvas, Arc, FAnchors(0.f), FVector2D(0.5f), Centre);
	Thumb = MakeImage(WidgetTree, EIronveilUITexture::TouchStickThumb, FVector2D(BaseDiameter * TouchStickThumbShare));
	AddToCanvas(Canvas, Thumb, FAnchors(0.f), FVector2D(0.5f), Centre);

	// Above the base: lights up when letting go would lock sprint.
	UOverlay* Marker = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	LockDisc = MakeImage(WidgetTree, EIronveilUITexture::TouchFace, FVector2D(TouchLockMarkerSize));
	AddCentredToOverlay(Marker, LockDisc);
	LockIcon = MakeHudIcon(WidgetTree, IronveilIcons::SprintLock, TouchLockMarkerSize * TouchLockIconShare * TouchPointsPerUnit);
	AddCentredToOverlay(Marker, LockIcon);
	LockMarker = Marker;
	AddToCanvas(Canvas, Marker, FAnchors(0.f), FVector2D(0.5f), Centre - FVector2D(0.f, BaseDiameter * TouchLockMarkerRise));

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
		Sample.bLockArmed = IsLockArmed();
	}
	return Sample;
}

void UTouchStickWidget::SetSizeFactor(float Factor)
{
	// Round its base, which is what the canvas places; the finger's position comes back in the stick's own units.
	SetRenderTransformPivot(GetBaseCentreAlignment());
	SetRenderScale(FVector2D(Factor));
}

void UTouchStickWidget::ShowSprint(bool bSprinting, bool bLocked)
{
	if (bSprinting != bShownSprint || bLocked != bShownLocked)
	{
		bShownSprint = bSprinting;
		bShownLocked = bLocked;
		ApplyLook();
	}
}

void UTouchStickWidget::SetMayLock(bool bInMayLock)
{
	if (bInMayLock != bMayLock)
	{
		bMayLock = bInMayLock;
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
	return FVector2D::Distance(LocalPosition, GetBaseCentre()) <= Radius * (bShownLocked ? TouchStickLockedReach : TouchStickReach);
}

void UTouchStickWidget::OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize)
{
	// Between the resting base's rim and as far as a locked run's thumb is caught, the base comes only so far that the thumb
	// stands on its rim: a push that begins there is a full one at once.
	const FVector2D Off = LocalPosition - GetBaseCentre();
	const bool bNear = Off.Size() <= Radius * TouchStickLockedReach;
	BaseShift = IsOnBase(LocalPosition) ? FVector2D::ZeroVector : bNear ? Off - Off.GetClampedToMaxSize(Radius) : Off;
	SteerCentre = FVector2D::ZeroVector;
	MarkerShift = GetMarkerShiftFor(KeepOnScreen(BaseShift));
	ReturnLeft = 0.f;
	TrackFinger(LocalPosition);
}

void UTouchStickWidget::OnFingerMove(const FVector2D& LocalPosition, const FVector2D& LocalSize, const FVector2D& ScreenDelta)
{
	TrackFinger(LocalPosition);
}

void UTouchStickWidget::OnFingerUp()
{
	// The finger is already gone (IsHeld is false); the processor reads the arming from the last held sample.
	bPastTop = false;
	LeftShift = ShownShift;
	LeftThumb = ShownShift + ThumbOffset * TouchRimShare;
	LeftMarker = MarkerShift;
	ReturnLeft = 1.f;
	ThumbOffset = FVector2D::ZeroVector;
	BaseShift = ShownShift = FVector2D::ZeroVector;
	MarkerShift = GetMarkerShiftFor(FVector2D::ZeroVector);
	ApplyLook();
	NotifyInputChanged();
}

void UTouchStickWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (ReturnLeft > 0.f)
	{
		ReturnLeft = FMath::Max(ReturnLeft - InDeltaTime / TouchStickReturnSeconds, 0.f);
		ApplyLook();
	}
}

FVector2D UTouchStickWidget::KeepOnScreen(const FVector2D& Shift) const
{
	if (Shift.IsZero())
	{
		return Shift;
	}
	const APlayerController* Controller = GetOwningPlayer();
	int32 ViewportWidth = 0;
	int32 ViewportHeight = 0;
	if (Controller)
	{
		Controller->GetViewportSize(ViewportWidth, ViewportHeight);
	}
	FVector2D Middle = FVector2D::ZeroVector;
	FVector2D Rim = FVector2D::ZeroVector;
	FVector2D Unused = FVector2D::ZeroVector;
	UTouchStickWidget* const Self = const_cast<UTouchStickWidget*>(this);
	USlateBlueprintLibrary::LocalToViewport(Self, GetCachedGeometry(), GetBaseCentre(), Middle, Unused);
	USlateBlueprintLibrary::LocalToViewport(Self, GetCachedGeometry(), GetBaseCentre() + FVector2D(Radius, 0.f), Rim, Unused);
	const double PixelsPerUnit = (Rim.X - Middle.X) / FMath::Max(Radius, 1.f);
	if (ViewportHeight <= 0 || PixelsPerUnit <= 0.0)
	{
		return Shift;
	}
	// All in the stick's own units, from the screen's upper left corner. Where it rests is always good enough.
	const FVector2D Rests = Middle / PixelsPerUnit;
	const FVector2D Screen = FVector2D(ViewportWidth, ViewportHeight) / PixelsPerUnit;
	const double LayoutUnit = UWidgetLayoutLibrary::GetViewportScale(Self) / PixelsPerUnit;
	const double Gap = Radius + TouchStickEdgeGap / PixelsPerUnit;
	const double X = FMath::Max(Rests.X + Shift.X, FMath::Min(Gap, Rests.X));
	const bool bOverHealth = X + Radius > Screen.X * 0.5 - TouchHealthStripReach * LayoutUnit;
	const double Lowest = FMath::Max(Screen.Y - (bOverHealth ? Radius + TouchHealthStripTop * LayoutUnit : Gap), Rests.Y);
	const double Highest = FMath::Min(TouchLockTop * LayoutUnit + Radius * 2.0 * TouchLockMarkerRise + TouchLockMarkerSize * 0.5, Rests.Y);
	return FVector2D(X, FMath::Clamp(Rests.Y + Shift.Y, Highest, Lowest)) - Rests;
}

FVector2D UTouchStickWidget::GetMarkerShiftFor(const FVector2D& Shift) const
{
	if (!MarkerNeighbour || !MarkerNeighbour->IsVisible())
	{
		return Shift;
	}
	const FGeometry& Own = GetCachedGeometry();
	const FGeometry& Other = MarkerNeighbour->GetCachedGeometry();
	const FVector2D Low(Own.AbsoluteToLocal(Other.GetAbsolutePositionAtCoordinates(FVector2D::ZeroVector)));
	const FVector2D High(Own.AbsoluteToLocal(Other.GetAbsolutePositionAtCoordinates(FVector2D::UnitVector)));
	const FVector2D Marker = GetBaseCentre() + Shift - FVector2D(0.0, Radius * 2.0 * TouchLockMarkerRise);
	const double Clear = TouchLockMarkerSize * 0.5 + TouchLockMarkerGap;
	const bool bBeside = Marker.Y + Clear <= Low.Y || Marker.Y - Clear >= High.Y || Marker.X + Clear <= Low.X || Marker.X - Clear >= High.X;
	return bBeside ? Shift : Shift + FVector2D(High.X + Clear - Marker.X, 0.0);
}

bool UTouchStickWidget::Covers(const UWidget& Control) const
{
	if (!IsHeld() || ShownShift.IsZero())
	{
		return false;
	}
	const FGeometry& Own = GetCachedGeometry();
	const FGeometry& Other = Control.GetCachedGeometry();
	const FVector2D Middle = GetBaseCentre() + ShownShift;
	const FVector2D At = FVector2D(Own.AbsoluteToLocal(Other.GetAbsolutePositionAtCoordinates(FVector2D(0.5f))));
	const double Reach = 0.5 * FMath::Min(Other.GetAbsoluteSize().X, Other.GetAbsoluteSize().Y) / FMath::Max(Own.Scale, UE_SMALL_NUMBER);
	return FVector2D::Distance(At, Middle) < Radius + Reach;
}

void UTouchStickWidget::TrackFinger(const FVector2D& LocalPosition)
{
	const FVector2D Offset = LocalPosition - GetBaseCentre() - BaseShift;
	// The marker may stand to the right of where the finger landed: a push straight at it arms the lock as well.
	const double Aside = FMath::Max(MarkerShift.X - BaseShift.X, 0.0);
	bPastTop = Offset.Y < -Radius * (1.f + TouchLockArmDistance) && Offset.X > -Radius && Offset.X < Radius + Aside;
	const FVector2D Reach = Offset - SteerCentre;
	SteerCentre += Reach - Reach.GetClampedToMaxSize(Radius * TouchStickTrail);
	ThumbOffset = (Offset - SteerCentre).GetClampedToMaxSize(Radius);
	ShownShift = KeepOnScreen(BaseShift + SteerCentre);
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
		const FVector2D Push = IsHeld() ? ThumbOffset : bShownLocked ? FVector2D(0.f, -Radius) : FVector2D::ZeroVector;
		const float Return = IsHeld() ? 0.f : FMath::Square(ReturnLeft);
		const FVector2D Shift = FMath::Lerp(ShownShift, LeftShift, Return);
		const bool bInUse = IsHeld() || bShownLocked;
		// The lines alone say that it runs: the thumb is under a finger, and so much mint would outshine every button.
		const FLinearColor LineTone = bShownSprint && bInUse ? AccentColor : FLinearColor::White;
		Thumb->SetRenderTranslation(FMath::Lerp(ShownShift + Push * TouchRimShare, LeftThumb, Return));
		Thumb->SetBrushFromTexture(UIronveilUIResources::GetTexture(bInUse ? EIronveilUITexture::TouchStickThumbHeld : EIronveilUITexture::TouchStickThumb));
		Base->SetRenderTranslation(Shift);
		Base->SetBrushFromTexture(UIronveilUIResources::GetTexture(bInUse ? EIronveilUITexture::TouchStickBaseHeld : EIronveilUITexture::TouchStickBase));
		Base->SetColorAndOpacity(LineTone);
		LockMarker->SetRenderTranslation(FMath::Lerp(MarkerShift, LeftMarker, Return));
		const float Amount = FMath::SmoothStep(TouchArcFrom, TouchArcFull, static_cast<float>(Push.Size()) / FMath::Max(Radius, 1.f));
		SetWidgetShown(Arc, Amount > 0.f);
		Arc->SetRenderTranslation(Shift);
		Arc->SetRenderTransformAngle(FMath::RadiansToDegrees(FMath::Atan2(Push.X, -Push.Y)));
		Arc->SetColorAndOpacity((bShownSprint ? AccentColor : FLinearColor::White).CopyWithNewOpacity(Amount));
		const float Strength = bInUse ? 1.f : TouchStickRestOpacity;
		Thumb->SetRenderOpacity(Strength);
		Base->SetRenderOpacity(Strength);
	}
	const bool bLit = IsLockArmed() || bShownLocked;
	SetWidgetShown(LockMarker, bMayLock && (bLit || (IsHeld() && ThumbOffset.Y < -Radius * TouchLockHintFraction)));
	if (LockDisc)
	{
		// Armed or locked shows as a solid accent mark, readable over any background.
		LockDisc->SetBrushFromTexture(UIronveilUIResources::GetTexture(bLit ? EIronveilUITexture::TouchFaceFilled : EIronveilUITexture::TouchFace));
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
	DrawnHeight = static_cast<float>(CardSize.Y);
	Card = WidgetTree->ConstructWidget<UWeaponCardWidget>(UWeaponCardWidget::StaticClass());
	Card->Setup(CardSize);
	Card->SetRenderTransformPivot(FVector2D(0.5f));
	Place = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	if (USizeBoxSlot* CardSlot = Cast<USizeBoxSlot>(Place->AddChild(Card)))
	{
		CardSlot->SetHorizontalAlignment(HAlign_Left);
		CardSlot->SetPadding(FMargin(0.f, TouchCardAbove, 0.f, TouchCardBelow));
	}
	Place->SetVisibility(ESlateVisibility::HitTestInvisible);
	WidgetTree->RootWidget = Place;
	// A press makes the card smaller about its own middle, not about that of what a finger has.
	SetRenderTransformPivot(FVector2D(0.5f, (TouchCardAbove + DrawnHeight * 0.5f) / (TouchCardAbove + DrawnHeight + TouchCardBelow)));
	SetVisibility(ESlateVisibility::Visible);
}

void UTouchWeaponCardWidget::SetLeastWidth(float Width)
{
	if (Place && Width != LeastWidth)
	{
		LeastWidth = Width;
		Place->SetMinDesiredWidth(Width);
	}
}

void UTouchWeaponCardWidget::ShowState(const FIronveilTouchState& State)
{
	// It leaves at once: the card beside it moves into its place.
	SetShown(State.TakesTouch(), /*bAtOnce*/ !State.TakesTouch());
	SetLayerOpacity(State.Show == EIronveilTouchShow::Dimmed ? TouchDimmedOpacity : 1.f);
	if (State.bCalling != (CallAge >= 0.f))
	{
		CallAge = State.bCalling ? 0.f : -1.f;
		Card->SetCalling(State.bCalling);
		Invalidate(EInvalidateWidgetReason::Paint);
	}
}

void UTouchWeaponCardWidget::SetView(const FIronveilWeaponSlotView& View, bool bReloading, float ReloadProgress, bool bQuiet)
{
	bInHand = View.bActive;
	if (Card)
	{
		Card->SetView(View, bReloading, ReloadProgress, bQuiet);
	}
}

void UTouchWeaponCardWidget::OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize)
{
	SetRenderScale(FVector2D(TouchPressedScale));
	HeldSeconds = bInHand ? 0.f : -1.f;
	if (OnTapped)
	{
		OnTapped(bInHand);
	}
	PulseForPress();
}

void UTouchWeaponCardWidget::OnFingerUp()
{
	HeldSeconds = -1.f;
	SetRenderScale(FVector2D(1.f));
}

void UTouchWeaponCardWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (HeldSeconds >= 0.f)
	{
		HeldSeconds += InDeltaTime;
		if (HeldSeconds >= TouchHolsterSeconds)
		{
			HeldSeconds = -1.f;
			if (OnHeldLong)
			{
				OnHeldLong();
			}
		}
	}
	if (CallAge >= 0.f)
	{
		CallAge = FMath::Fmod(CallAge + InDeltaTime, TouchCallEverySeconds);
		Invalidate(EInvalidateWidgetReason::Paint);
	}
}

int32 UTouchWeaponCardWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	if (CallAge < 0.f)
	{
		return Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	}
	const FLinearColor Tint = InWidgetStyle.GetColorAndOpacityTint();
	const FVector2f CardSize(FVector2f(AllottedGeometry.GetLocalSize()).X, DrawnHeight);
	const FGeometry Drawn = AllottedGeometry.MakeChild(CardSize, FSlateLayoutTransform(FVector2f(0.f, TouchCardAbove)));
	// Behind the weapon, out to the frame.
	static const FSlateColorBrush Ground(FLinearColor::White);
	const FVector2f Around(TouchCardFrameGap, TouchCardFrameGap);
	FSlateDrawElement::MakeBox(OutDrawElements, LayerId, Drawn.ToPaintGeometry(CardSize + Around * 2.f, FSlateLayoutTransform(-Around)), &Ground, ESlateDrawEffect::None,
		Tint * IronveilUIStyle::AccentColor.CopyWithNewOpacity(TouchCardCallGround));
	const int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId + 1, InWidgetStyle, bParentEnabled) + 1;
	const auto PaintFrame = [&](float Reach, float Opacity)
	{
		TArray<FVector2f> Corners = { FVector2f(-Reach, -Reach), FVector2f(CardSize.X + Reach, -Reach), CardSize + FVector2f(Reach, Reach),
			FVector2f(-Reach, CardSize.Y + Reach), FVector2f(-Reach, -Reach) };
		FSlateDrawElement::MakeLines(OutDrawElements, Layer, Drawn.ToPaintGeometry(), MoveTemp(Corners), ESlateDrawEffect::None,
			Tint * IronveilUIStyle::AccentColor.CopyWithNewOpacity(Opacity), true, TouchEchoWidth * AllottedGeometry.Scale);
	};
	const float Echo = GetTouchEcho(CallAge, TouchCallEchoSeconds);
	PaintFrame(TouchCardFrameGap, 1.f);
	PaintFrame(TouchCardFrameGap + TouchCardCallReach * Echo, TouchCallEchoOpacity * (1.f - Echo));
	return Layer;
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

UTouchButtonWidget* UTouchHUDWidget::AddButton(UCanvasPanel* Canvas, TCHAR Icon, const FVector2D& Anchor, float Diameter)
{
	UTouchButtonWidget* Button = WidgetTree->ConstructWidget<UTouchButtonWidget>(UTouchButtonWidget::StaticClass());
	Button->Setup(Icon, Diameter);
	IronveilUIStyle::AddToCanvas(Canvas, Button, FAnchors(Anchor.X, Anchor.Y), FVector2D(0.5f), FVector2D::ZeroVector);
	AllControls.Add(Button);
	return Button;
}

UTouchButtonWidget* UTouchHUDWidget::AddButton(UCanvasPanel* Canvas, EIronveilTouchSpot Spot)
{
	const IronveilTouchControls::FSpot Info = IronveilTouchControls::GetSpot(Spot);
	return AddButton(Canvas, Info.Icon, Info.Anchor, Info.Diameter);
}

void UTouchHUDWidget::ApplyInterfaceSettings()
{
	const FIronveilInterfaceChoices& Settings = UIronveilInterfaceSettings::Get();
	ShownInterfaceRevision = UIronveilInterfaceSettings::GetRevision();
	LaidOutSize = IronveilTouchControls::GetAreaSize(Area);
	Places = IronveilTouchControls::FPlaces(Settings, LaidOutSize);
	// Under these two stand the weapon cards and the next button: what they say stands on the side of the screen's middle.
	const auto SpeakInward = [this](UTouchButtonWidget& Button, EIronveilTouchSpot Spot)
	{
		Button.SetCaptionPlace(Places.GetAnchor(Spot).X < 0.5 ? UTouchButtonWidget::ECaptionPlace::Right : UTouchButtonWidget::ECaptionPlace::Left);
	};
	SpeakInward(*ReloadButton, EIronveilTouchSpot::Reload);
	SpeakInward(*HealButton, EIronveilTouchSpot::Heal);
	InteractButton->SetCaptionSpan(FindWordRoom(Places));
	struct FMovable
	{
		EIronveilTouchSpot Spot;
		UTouchControlWidget* Control;
	};
	const FMovable Movable[] = {
		{ EIronveilTouchSpot::Stick, Stick.Get() }, { EIronveilTouchSpot::Fire, FireButton.Get() }, { EIronveilTouchSpot::LeftFire, LeftFireButton.Get() },
		{ EIronveilTouchSpot::Sprint, SprintButton.Get() }, { EIronveilTouchSpot::Scope, ScopeButton.Get() }, { EIronveilTouchSpot::Jump, JumpButton.Get() },
		{ EIronveilTouchSpot::Crouch, CrouchButton.Get() }, { EIronveilTouchSpot::Prone, ProneButton.Get() }, { EIronveilTouchSpot::Zoom, ZoomButton.Get() },
		{ EIronveilTouchSpot::PickUp, InteractButton.Get() }, { EIronveilTouchSpot::Reload, ReloadButton.Get() }, { EIronveilTouchSpot::Heal, HealButton.Get() },
		{ EIronveilTouchSpot::Grenade, GrenadeButton.Get() }, { EIronveilTouchSpot::Backpack, BackpackButton.Get() },
	};
	PlacedControls.Reset();
	for (const FMovable& Entry : Movable)
	{
		if (UCanvasPanelSlot* ControlSlot = Cast<UCanvasPanelSlot>(Entry.Control->Slot))
		{
			const FVector2D& Anchor = Places.GetAnchor(Entry.Spot);
			ControlSlot->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
			Entry.Control->SetSizeFactor(Settings.ControlSize);
			Entry.Control->SetTouchRadius(Places.GetTouchRadius(Entry.Spot));
			PlacedControls.Add(Entry.Control);
		}
	}
	IronveilTouchControls::PlaceNextThrow(*NextThrowButton, Places, Places.GetAnchor(EIronveilTouchSpot::Grenade));
	PlacedControls.Add(NextThrowButton);
	PlaceCancelThrow();
	PlacedControls.Add(CancelThrowButton);
	// The drop's two find their places by themselves (UTouchDropButtonWidget::Place).
	PlacedControls.Add(DropButton);
	PlacedControls.Add(OpenButton);
	CoveredShares.Init(1.f, PlacedControls.Num());
}

void UTouchHUDWidget::PlaceCancelThrow()
{
	GrenadeMiddle = Places.GetMiddle(EIronveilTouchSpot::Grenade);
	CancelMiddle = FindCancelPlace(Places);
	CancelThrowButton->SetSizeFactor(Places.GetSizeFactor());
	if (UCanvasPanelSlot* CancelSlot = Cast<UCanvasPanelSlot>(CancelThrowButton->Slot))
	{
		const FVector2D Anchor = CancelMiddle / Places.GetArea();
		CancelSlot->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
	}
}

TOptional<FBox2D> UTouchHUDWidget::GetScreenShare(const UWidget& Widget) const
{
	// Shares of the screen, for the canvas and the widgets each measure it in units of their own.
	const FGeometry& Screen = GetCachedGeometry();
	const FVector2D ScreenSize(Screen.GetLocalSize());
	if (ScreenSize.X <= 0.0 || ScreenSize.Y <= 0.0)
	{
		return TOptional<FBox2D>();
	}
	const FGeometry& Box = Widget.GetCachedGeometry();
	const FVector2D Low(Screen.AbsoluteToLocal(Box.GetAbsolutePositionAtCoordinates(FVector2D::ZeroVector)));
	const FVector2D High(Screen.AbsoluteToLocal(Box.GetAbsolutePositionAtCoordinates(FVector2D::UnitVector)));
	return FBox2D(Low / ScreenSize, High / ScreenSize);
}

TOptional<FBox2D> UTouchHUDWidget::GetLeftFireBox() const
{
	return LeftFireButton && LeftFireButton->IsWanted() ? GetScreenShare(*LeftFireButton) : TOptional<FBox2D>();
}

TOptional<FBox2D> UTouchHUDWidget::GetLockMarkerBox() const
{
	const UWidget* Marker = Stick ? Stick->GetShownLockMarker() : nullptr;
	return Marker ? GetScreenShare(*Marker) : TOptional<FBox2D>();
}

void UTouchHUDWidget::SetMinimapShown(bool bShown)
{
	bMinimapShown = bShown;
	const auto Place = [bShown](const UWidget* Button, int32 Row)
	{
		if (UCanvasPanelSlot* ButtonSlot = Cast<UCanvasPanelSlot>(Button->Slot))
		{
			ButtonSlot->SetPosition(bShown ? IronveilTouchControls::GetSystemButtonPosition(Row) : FVector2D(-TouchSystemCorner - Row * TouchSystemStep, TouchSystemCorner));
		}
	};
	Place(MenuButton, 0);
	Place(ScoreboardButton, 1);
}

void UTouchHUDWidget::HandleMapTapped()
{
	SendAction(EIronveilTouchAction::Map, true);
}

void UTouchHUDWidget::SendAction(EIronveilTouchAction Action, bool bPressed)
{
	// The controller ends the stick's sprint for the actions that lower the run (HandleTouchAction).
	if (AIronveilPlayerController* Controller = GetIronveilController())
	{
		Controller->HandleTouchAction(Action, bPressed);
	}
}

void UTouchHUDWidget::LetFingerTurnView(UTouchButtonWidget* Button, float DragSlack)
{
	Button->DragSlack = DragSlack;
	Button->OnDragged = [this](const FVector2D& ScreenDelta)
	{
		if (AIronveilPlayerController* Controller = GetIronveilController())
		{
			Controller->AddTouchLook(ScreenDelta);
		}
	};
}

void UTouchHUDWidget::BindAction(UTouchButtonWidget* Button, EIronveilTouchAction Action, float DragSlack)
{
	Button->OnPressChanged = [this, Action](bool bPressed) { SendAction(Action, bPressed); };
	LetFingerTurnView(Button, DragSlack);
}

void UTouchHUDWidget::BindFire(UTouchButtonWidget* Button)
{
	Button->OnPressChanged = [this](bool bPressed)
	{
		if (bPressed || (!FireButton->IsHeld() && !LeftFireButton->IsHeld()))
		{
			SendAction(EIronveilTouchAction::Fire, bPressed);
		}
	};
	LetFingerTurnView(Button, TouchNoSlack);
}

void UTouchHUDWidget::BuildLayout()
{
	using namespace IronveilUIStyle;

	WarmTouchPictures();
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;
	Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	Area = AddSafeCanvas(WidgetTree, Root);
	Area->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	Stick = WidgetTree->ConstructWidget<UTouchStickWidget>(UTouchStickWidget::StaticClass());
	const IronveilTouchControls::FSpot StickSpot = IronveilTouchControls::GetSpot(EIronveilTouchSpot::Stick);
	Stick->Setup(StickSpot.Diameter);
	AddToCanvas(Area, Stick, FAnchors(StickSpot.Anchor.X, StickSpot.Anchor.Y), Stick->GetBaseCentreAlignment(), FVector2D::ZeroVector);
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

	BuildButtons(Area);
	BuildSystemButtons(Area);
	BuildWeaponBar(Area);
	BuildVitals(Area);
	BuildHealChoices(Area);

	const auto FindNeighbour = [this](const UTouchControlWidget& Asking, const FVector2D& ScreenPosition) -> UTouchControlWidget*
	{
		// The last one built lies on top.
		for (int32 Index = AllControls.Num() - 1; Index >= 0; --Index)
		{
			UTouchControlWidget* Control = AllControls[Index];
			if (Control != &Asking && !Control->IsHeld() && Control->TakesFingerAt(ScreenPosition))
			{
				return Control;
			}
		}
		return nullptr;
	};
	for (UTouchControlWidget* Control : AllControls)
	{
		Control->FindNeighbourAt = FindNeighbour;
		// Nothing shows until the rules have been asked (Refresh).
		Control->SetShown(false, /*bAtOnce*/ true);
	}
	ApplyInterfaceSettings();
}

void UTouchHUDWidget::BuildButtons(UCanvasPanel* Canvas)
{
	// First, and so under all the others: it follows the grenade, and wherever the player has put another control there, that one gets the finger.
	NextThrowButton = AddButton(Canvas, IronveilIcons::Grenade, IronveilTouchControls::GetSpot(EIronveilTouchSpot::Grenade).Anchor, IronveilTouchControls::NextThrowDiameter);
	BindAction(NextThrowButton, EIronveilTouchAction::NextThrowable, TouchTapSlack);

	FireButton = AddButton(Canvas, EIronveilTouchSpot::Fire);
	BindFire(FireButton);
	LeftFireButton = AddButton(Canvas, EIronveilTouchSpot::LeftFire);
	BindFire(LeftFireButton);
	Stick->KeepMarkerOff(LeftFireButton);

	ScopeButton = AddButton(Canvas, EIronveilTouchSpot::Scope);
	BindAction(ScopeButton, EIronveilTouchAction::Scope, TouchTapSlack);
	SprintButton = AddButton(Canvas, EIronveilTouchSpot::Sprint);
	SprintButton->OnPressChanged = [this](bool bPressed)
	{
		AIronveilPlayerController* Controller = GetIronveilController();
		// Where the body cannot run, the wish would stay and run off with the player a moment later.
		if (bPressed && Controller && States[EIronveilTouchControl::Sprint].Show == EIronveilTouchShow::Shown)
		{
			Controller->ToggleTouchSprint();
			ShowTouchSprint(*Controller);
		}
	};
	LetFingerTurnView(SprintButton, TouchTapSlack);
	JumpButton = AddButton(Canvas, EIronveilTouchSpot::Jump);
	BindAction(JumpButton, EIronveilTouchAction::Jump, TouchTapSlack);
	CrouchButton = AddButton(Canvas, EIronveilTouchSpot::Crouch);
	BindAction(CrouchButton, EIronveilTouchAction::Crouch, TouchTapSlack);
	ProneButton = AddButton(Canvas, EIronveilTouchSpot::Prone);
	BindAction(ProneButton, EIronveilTouchAction::Prone, TouchTapSlack);
	ReloadButton = AddButton(Canvas, EIronveilTouchSpot::Reload);
	ReloadButton->SetCallsAloud(true);
	ReloadButton->OnPressChanged = [this](bool bPressed)
	{
		if (bPressed)
		{
			// Who reloads has done with choosing a heal, and what this button may have to say stands where the choices do.
			HealChoicesLeft = 0.f;
		}
		SendAction(EIronveilTouchAction::Reload, bPressed);
	};
	LetFingerTurnView(ReloadButton, TouchTapSlack);
	BackpackButton = AddButton(Canvas, EIronveilTouchSpot::Backpack);
	BindAction(BackpackButton, EIronveilTouchAction::Bag, TouchTapSlack);
	BackpackButton->ShareRimWith(*Stick);

	// As large as reload, which is away as long as this is there; ApplyInterfaceSettings gives it its place.
	const IronveilTouchControls::FSpot ReloadSpot = IronveilTouchControls::GetSpot(EIronveilTouchSpot::Reload);
	CancelThrowButton = AddButton(Canvas, IronveilIcons::Close, ReloadSpot.Anchor, ReloadSpot.Diameter);
	CancelThrowButton->SetCaption(LOCTEXT("CancelThrow", "Cancel"));
	CancelThrowButton->SetSignalColor(IronveilUIStyle::DangerColor);
	CancelThrowButton->SetCallsAloud(true);
	// A tap is another finger's, and the one that aims has not left its aim for it: the view stays.
	BindAction(CancelThrowButton, EIronveilTouchAction::StowThrow, TouchTapSlack);
	GrenadeButton = AddButton(Canvas, EIronveilTouchSpot::Grenade);
	GrenadeButton->OnPressChanged = [this](bool bPressed)
	{
		if (bPressed)
		{
			const double Now = FPlatformTime::Seconds();
			const FVector2D Finger = GetAreaPoint(GrenadeButton->GetFingerPosition());
			ThrowFinger = { Now, Now, FVector2D::Distance(Finger, CancelMiddle), Finger, Now, FVector2D::ZeroVector };
			SendAction(EIronveilTouchAction::Throw, true);
			return;
		}
		// The throw waits for its button to be let go; the other two are done as they are sent.
		const EIronveilTouchAction Lift = ReadThrowLift();
		SendAction(Lift, Lift != EIronveilTouchAction::Throw);
	};
	// A menu that opens, or a scope that takes the button away, must not let the grenade fly.
	GrenadeButton->OnTaken = [this]() { SendAction(EIronveilTouchAction::StowThrow, true); };
	GrenadeButton->DragSlack = TouchNoSlack;
	GrenadeButton->OnDragged = [this](const FVector2D& ScreenDelta) { TurnThrowView(ScreenDelta); };

	HealButton = AddButton(Canvas, EIronveilTouchSpot::Heal);
	HealButton->SetCallsAloud(true);
	HealButton->OnPressChanged = [this](bool bPressed)
	{
		// With the choices open a press on the button puts them away; otherwise it heals at once, held or not.
		const bool bPutsAway = bPressed && HealChoicesLeft > 0.f;
		HealHeldSeconds = bPutsAway ? -1.f : 0.f;
		if (bPutsAway)
		{
			HealChoicesLeft = 0.f;
		}
		// A heal that runs is stopped by any press on it, with the choices open or not.
		if (!bPutsAway || States[EIronveilTouchControl::Heal].Progress >= 0.f)
		{
			SendAction(EIronveilTouchAction::Heal, bPressed);
		}
	};
	LetFingerTurnView(HealButton, TouchTapSlack);

	// It shows its magnification instead of a pictogram.
	const IronveilTouchControls::FSpot ZoomSpot = IronveilTouchControls::GetSpot(EIronveilTouchSpot::Zoom);
	ZoomButton = AddButton(Canvas, 0, ZoomSpot.Anchor, ZoomSpot.Diameter);
	BindAction(ZoomButton, EIronveilTouchAction::Zoom, TouchTapSlack);
	InteractButton = AddButton(Canvas, EIronveilTouchSpot::PickUp);
	InteractButton->SetCallsAloud(true);
	InteractButton->OnPressChanged = [this](bool bPressed)
	{
		SendAction(EIronveilTouchAction::PickUp, bPressed);
		if (bPressed && ShownInteraction == EIronveilInteraction::Revive)
		{
			// From the tap on: until the server has answered the button still says Revive, and would stop it all the same.
			InteractButton->GuardFor(TouchReviveGuardSeconds);
		}
	};
	LetFingerTurnView(InteractButton, TouchTapSlack);

	DropButton = UTouchDropButtonWidget::Add(WidgetTree, Canvas, UTouchDropButtonWidget::EPart::Down);
	OpenButton = UTouchDropButtonWidget::Add(WidgetTree, Canvas, UTouchDropButtonWidget::EPart::Open);
	for (UTouchDropButtonWidget* Button : { DropButton.Get(), OpenButton.Get() })
	{
		AllControls.Add(Button);
		Button->OnPressChanged = [this, Button](bool bPressed) { SendAction(Button->GetAction(), bPressed); };
		LetFingerTurnView(Button, TouchTapSlack);
	}

	// Either end of the spectator's strip (bottom middle).
	const auto PlaceBesideStrip = [](const UWidget* Button, float Side)
	{
		if (UCanvasPanelSlot* ButtonSlot = Cast<UCanvasPanelSlot>(Button->Slot))
		{
			const FVector2D& Strip = UIronveilHUDWidget::SpectateStripSize;
			ButtonSlot->SetPosition(FVector2D(Side * ((Strip.X + TouchInspectDiameter) * 0.5f + TouchInspectGap), -UIronveilHUDWidget::SpectateStripInset - Strip.Y * 0.5f));
		}
	};
	InspectPreviousButton = AddButton(Canvas, IronveilIcons::Previous, FVector2D(0.5f, 1.f), TouchInspectDiameter);
	PlaceBesideStrip(InspectPreviousButton, -1.f);
	BindAction(InspectPreviousButton, EIronveilTouchAction::InspectPrevious, TouchTapSlack);
	InspectNextButton = AddButton(Canvas, IronveilIcons::Next, FVector2D(0.5f, 1.f), TouchInspectDiameter);
	PlaceBesideStrip(InspectNextButton, 1.f);
	BindAction(InspectNextButton, EIronveilTouchAction::InspectNext, TouchTapSlack);
}

void UTouchHUDWidget::BuildSystemButtons(UCanvasPanel* Canvas)
{
	using namespace IronveilUIStyle;

	const FVector2D Corner(1.0, 0.0);
	ScoreboardButton = AddButton(Canvas, IronveilIcons::Leaderboard, Corner, TouchSystemDiameter);
	BindAction(ScoreboardButton, EIronveilTouchAction::Scoreboard, TouchTapSlack);
	ScoreboardButton->SetBare();
	MenuButton = AddButton(Canvas, IronveilIcons::Pause, Corner, TouchSystemDiameter);
	BindAction(MenuButton, EIronveilTouchAction::Menu, TouchTapSlack);
	MenuButton->SetBare();
	// Until the HUD says that there is a minimap for them to stand beside.
	SetMinimapShown(false);

	MapTapArea = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
	FButtonStyle Invisible;
	Invisible.Normal.DrawAs = ESlateBrushDrawType::NoDrawType;
	Invisible.Hovered.DrawAs = ESlateBrushDrawType::NoDrawType;
	Invisible.Pressed.DrawAs = ESlateBrushDrawType::NoDrawType;
	Invisible.Disabled.DrawAs = ESlateBrushDrawType::NoDrawType;
	MapTapArea->SetStyle(Invisible);
	MapTapArea->SetTouchMethod(EButtonTouchMethod::PreciseTap);
	MapTapArea->OnClicked.AddDynamic(this, &ThisClass::HandleMapTapped);
	UWidget* MapTapBox = MakeTouchSized(WidgetTree, MapTapArea, FVector2D(UMapHUDWidget::MinimapSize));
	AddToCanvas(Canvas, MapTapBox, FAnchors(1.f, 0.f), FVector2D(1.f, 0.f), FVector2D(-UMapHUDWidget::MinimapOffset.X, UMapHUDWidget::MinimapOffset.Y));
	MapTapBox->SetVisibility(ESlateVisibility::Collapsed);

	LeaveButton = MakeButton(WidgetTree, LOCTEXT("LeaveMatch", "Leave match"), EButtonStyle::Secondary, IronveilIcons::Leave, 0.f, TouchLeaveReach);
	// A tap, not a press: a thumb sliding across the corner must not take the player out of the match.
	LeaveButton->SetTouchMethod(EButtonTouchMethod::PreciseTap);
	SetButtonGround(LeaveButton, 0.6f);
	LeaveButton->OnClicked.AddDynamic(this, &ThisClass::HandleLeaveClicked);
	UCanvasPanelSlot* LeaveSlot = AddToCanvas(Canvas, LeaveButton, FAnchors(0.f, 1.f), FVector2D(0.f, 1.f), TouchLeaveButtonInset + FVector2D(0.0, TouchLeaveReach));
	LeaveSlot->SetAutoSize(false);
	LeaveSlot->SetSize(TouchLeaveButtonSize + FVector2D(0.0, 2.0 * TouchLeaveReach));
	LeaveButton->SetVisibility(ESlateVisibility::Collapsed);
}

void UTouchHUDWidget::BuildHealChoices(UCanvasPanel* Canvas)
{
	// Nothing behind them: they are the same discs as the button they belong to. And only they take fingers, so a drag begun
	// between them still turns the view.
	for (int32 Index = 0; Index < TouchHealChoices; ++Index)
	{
		UTouchButtonWidget* Choice = AddButton(Canvas, IronveilIcons::Medkit, IronveilTouchControls::GetSpot(EIronveilTouchSpot::Heal).Anchor, TouchHealChoiceDiameter);
		Choice->OnPressChanged = [this, Index](bool bPressed)
		{
			if (bPressed)
			{
				ChooseHeal(Index);
			}
		};
		HealChoices.Add(Choice);
	}
}

void UTouchHUDWidget::PlaceHealChoices(int32 Count)
{
	HealChoicesLaidOut = FMath::Min(Count, HealChoices.Num());
	if (LaidOutSize.X <= 0.0 || LaidOutSize.Y <= 0.0)
	{
		return;
	}
	const FIronveilInterfaceChoices& Settings = UIronveilInterfaceSettings::Get();
	const FVector2D Heal = Places.GetMiddle(EIronveilTouchSpot::Heal);
	const float HealDiameter = IronveilTouchControls::GetSpot(EIronveilTouchSpot::Heal).Diameter * Settings.ControlSize;
	const float ChoiceDiameter = TouchHealChoiceDiameter * Settings.ControlSize;
	const float ChoiceReach = GetTouchReach(ChoiceDiameter);
	const double Step = 2.f * ChoiceReach + TouchHealChoiceApart;
	// Towards the middle of the screen from wherever the player put the button, and never past the top or bottom. Never so close that a thumb finds both.
	const bool bOnRight = Heal.X >= LaidOutSize.X * 0.5;
	const double Aside = FMath::Max((HealDiameter + ChoiceDiameter) * 0.5f + TouchHealChoiceGap, GetTouchReach(HealDiameter) + ChoiceReach);
	const double Half = 0.5 * Step * (HealChoicesLaidOut - 1) + 0.5 * ChoiceDiameter + TouchHealChoicesEdge;
	const double Middle = FMath::Clamp(Heal.Y + TouchHealChoicesLower, Half, FMath::Max(LaidOutSize.Y - Half, Half));
	for (int32 Index = 0; Index < HealChoicesLaidOut; ++Index)
	{
		UTouchButtonWidget* Choice = HealChoices[Index];
		const double Y = Middle + (Index - 0.5 * (HealChoicesLaidOut - 1)) * Step;
		Choice->SetSizeFactor(Settings.ControlSize);
		Choice->SetCaptionPlace(bOnRight ? UTouchButtonWidget::ECaptionPlace::Left : UTouchButtonWidget::ECaptionPlace::Right);
		if (UCanvasPanelSlot* ChoiceSlot = Cast<UCanvasPanelSlot>(Choice->Slot))
		{
			ChoiceSlot->SetAnchors(FAnchors((Heal.X + (bOnRight ? -Aside : Aside)) / LaidOutSize.X, Y / LaidOutSize.Y));
		}
	}
}

void UTouchHUDWidget::ChooseHeal(int32 Index)
{
	// One that would do nothing now stays where it is: the server would use another in its place.
	if (OfferedHeals.IsValidIndex(Index) && OfferedHeals[Index].bUseful && OnHealChosen)
	{
		HealChoicesLeft = 0.f;
		OnHealChosen(OfferedHeals[Index].Item);
	}
}

void UTouchHUDWidget::UpdateHealChoices(const FIronveilHUDViewData& Data, float DeltaSeconds)
{
	if (HealButton->IsHeld() && HealHeldSeconds >= 0.f)
	{
		HealHeldSeconds += DeltaSeconds;
		if (HealHeldSeconds >= TouchHealHoldSeconds && Data.OtherHeals.Num() > 0)
		{
			HealHeldSeconds = -1.f;
			HealChoicesLeft = TouchHealChoicesSeconds;
			PlaceHealChoices(Data.OtherHeals.Num());
			// The choices stand where these two say why they cannot.
			HealButton->EndRefusal();
			ReloadButton->EndRefusal();
		}
	}
	else if (HealChoicesLeft > 0.f && !HealButton->IsHeld())
	{
		HealChoicesLeft = FMath::Max(HealChoicesLeft - DeltaSeconds, 0.f);
	}
	if (!States[EIronveilTouchControl::HealChoices].TakesTouch())
	{
		HealChoicesLeft = 0.f;
	}
	const bool bOpen = HealChoicesLeft > 0.f;
	if (bOpen)
	{
		OfferedHeals = Data.OtherHeals;
	}
	for (int32 Index = 0; Index < HealChoices.Num(); ++Index)
	{
		UTouchButtonWidget* Choice = HealChoices[Index];
		const bool bOffered = bOpen && Index < HealChoicesLaidOut && OfferedHeals.IsValidIndex(Index);
		Choice->SetShown(bOffered, /*bAtOnce*/ true);
		if (bOffered)
		{
			const FIronveilHealView& Heal = OfferedHeals[Index];
			Choice->SetIcon(Heal.Glyph);
			Choice->SetCaption(Heal.Name);
			Choice->SetCount(Heal.Count);
			Choice->SetDimmed(!Heal.bUseful, LOCTEXT("ChoiceNotNow", "Not now"));
		}
	}
}

void UTouchHUDWidget::UpdateLeave(float DeltaSeconds)
{
	// A menu over the match hides the whole layer: what was asked before it is not waiting behind it.
	if (!States[EIronveilTouchControl::Leave].TakesTouch() || !IsVisible())
	{
		LeaveTap.Forget();
		LeaveUpSeconds = 0.f;
		SetWidgetShown(LeaveButton, false);
		return;
	}
	LeaveTap.Advance(DeltaSeconds);
	LeaveUpSeconds = FMath::Min(LeaveUpSeconds + DeltaSeconds, TouchLeaveSettleSeconds);
	const bool bSettled = LeaveUpSeconds >= TouchLeaveSettleSeconds;
	LeaveButton->SetRenderOpacity(bSettled ? 1.f : LeaveUpSeconds / TouchLeaveSettleSeconds);
	SetWidgetShown(LeaveButton, true, bSettled ? ESlateVisibility::Visible : ESlateVisibility::HitTestInvisible);
}

void UTouchHUDWidget::HandleLeaveClicked()
{
	// The same question as the menu's, for the same step.
	if (!LeaveTap.IsConfirmed(LeaveButton, LOCTEXT("LeaveMatchConfirm", "Confirm leave")))
	{
		UE_LOG(LogIronveil, Log, TEXT("Leave match: asks for a second tap."));
		return;
	}
	UE_LOG(LogIronveil, Log, TEXT("Leave match: confirmed."));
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
		WeaponCard->OnTapped = [this, Equip](bool bInHand)
		{
			SendAction(bInHand ? EIronveilTouchAction::Reload : Equip, true);
			if (bInHand)
			{
				// The same press as on the reload button, which has the words for one that does nothing.
				ReloadButton->TellWhyNot();
			}
		};
		// Asked for again, the weapon in hand is put away.
		WeaponCard->OnHeldLong = [this, Equip]() { SendAction(Equip, true); };
		WeaponCards.Add(WeaponCard);
		AllControls.Add(WeaponCard);
	}

	Bar->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	AddToCanvas(Canvas, Bar, FAnchors(0.5f, 1.f), FVector2D(0.f, 1.f), FVector2D(TouchWeaponBarLeft, TouchCardBelow - TouchBottomInset));
	WeaponBar = Bar;
}

void UTouchHUDWidget::BuildVitals(UCanvasPanel* Canvas)
{
	using namespace IronveilUIStyle;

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
	if (ShownInterfaceRevision != UIronveilInterfaceSettings::GetRevision() || LaidOutSize != IronveilTouchControls::GetAreaSize(Area))
	{
		ApplyInterfaceSettings();
	}
	AIronveilPlayerController* Controller = GetIronveilController();
	const float DeltaSeconds = GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.f;

	States = IronveilTouchRules::Evaluate(Data, !Controller || Controller->GetControlSettings().bLeftFireButton);
	if (HealChoicesLeft > 0.f)
	{
		// They stand where it is.
		States[EIronveilTouchControl::NextThrow] = FIronveilTouchState();
	}
	UpdateThrow();
	UpdateJump(Data);
	ApplyStates();
	UpdateButtons(Data);
	UpdateInteract(Data);
	UpdateHealChoices(Data, DeltaSeconds);
	UpdateWeapons(Data);
	UpdateVitals(Data);
	UpdateOpacity(DeltaSeconds);
	UpdateLeave(DeltaSeconds);
	IronveilUIStyle::UpdatePressFeedback(LeaveButton, DeltaSeconds);

	if (!Controller)
	{
		return;
	}
	if (!Data.bAlive)
	{
		Controller->ResetTouchStick();
	}
	// The touch events already sent the finger; once a frame again, so a lost event can never leave the stick stuck.
	Controller->SetTouchStick(Stick->GetSample());
	ShowTouchSprint(*Controller);
}

UTouchControlWidget* UTouchHUDWidget::GetControl(EIronveilTouchControl Control) const
{
	switch (Control)
	{
	case EIronveilTouchControl::Stick: return Stick;
	case EIronveilTouchControl::Sprint: return SprintButton;
	case EIronveilTouchControl::Fire: return FireButton;
	case EIronveilTouchControl::LeftFire: return LeftFireButton;
	case EIronveilTouchControl::Scope: return ScopeButton;
	case EIronveilTouchControl::Zoom: return ZoomButton;
	case EIronveilTouchControl::Jump: return JumpButton;
	case EIronveilTouchControl::Crouch: return CrouchButton;
	case EIronveilTouchControl::Prone: return ProneButton;
	case EIronveilTouchControl::Reload: return ReloadButton;
	case EIronveilTouchControl::CancelThrow: return CancelThrowButton;
	case EIronveilTouchControl::Heal: return HealButton;
	case EIronveilTouchControl::HealChoices: return HealChoices[0];
	case EIronveilTouchControl::Grenade: return GrenadeButton;
	case EIronveilTouchControl::NextThrow: return NextThrowButton;
	case EIronveilTouchControl::Interact: return InteractButton;
	case EIronveilTouchControl::Backpack: return BackpackButton;
	case EIronveilTouchControl::PrimaryCard: return WeaponCards[0];
	case EIronveilTouchControl::SidearmCard: return WeaponCards[1];
	case EIronveilTouchControl::Drop: return DropButton;
	case EIronveilTouchControl::OpenCanopy: return OpenButton;
	case EIronveilTouchControl::System: return ScoreboardButton;
	case EIronveilTouchControl::Arrows: return InspectNextButton;
	default: return nullptr;
	}
}

void UTouchHUDWidget::ApplyStates()
{
	using EControl = EIronveilTouchControl;

	for (uint8 Index = 0; Index < static_cast<uint8>(EControl::Count); ++Index)
	{
		const EControl Control = static_cast<EControl>(Index);
		// These show more than a state, and are shown with it (UpdateButtons, UpdateHealChoices).
		if (Control == EControl::Drop || Control == EControl::OpenCanopy || Control == EControl::HealChoices)
		{
			continue;
		}
		UTouchControlWidget* Widget = GetControl(Control);
		if (UTouchButtonWidget* Button = Cast<UTouchButtonWidget>(Widget))
		{
			Button->ShowState(States[Control]);
		}
		else if (UTouchWeaponCardWidget* Card = Cast<UTouchWeaponCardWidget>(Widget))
		{
			Card->ShowState(States[Control]);
		}
	}
	Stick->SetShown(States[EControl::Stick].TakesTouch());
	Stick->SetMayLock(States[EControl::Sprint].Show == EIronveilTouchShow::Shown);
	MenuButton->SetShown(States[EControl::System].TakesTouch());
	InspectPreviousButton->SetShown(States[EControl::Arrows].TakesTouch());
	SetWidgetShown(MapTapArea->GetParent(), bMinimapShown && States[EControl::MapTap].TakesTouch(), ESlateVisibility::Visible);
	SetWidgetShown(VitalsStrip, States[EControl::Vitals].TakesTouch());
}

void UTouchHUDWidget::UpdateButtons(const FIronveilHUDViewData& Data)
{
	DropButton->ShowDrop(Data, States[EIronveilTouchControl::Drop]);
	OpenButton->ShowDrop(Data, States[EIronveilTouchControl::OpenCanopy]);
	HealButton->SetCount(Data.HealingItems);
	HealButton->SetIcon(Data.HealGlyph);
	GrenadeButton->SetCount(Data.Throwables);
	GrenadeButton->SetIcon(Data.ThrowGlyph);
	NextThrowButton->SetIcon(Data.NextThrowGlyph);
	BackpackButton->SetLevel(Data.BagLevel);
	const FText ZoomLabel = FText::Format(LOCTEXT("ZoomLabel", "{0}×"), FText::AsNumber(FMath::RoundToInt(Data.ScopeZoom)));
	if (!ZoomLabel.EqualTo(ShownZoomLabel))
	{
		ShownZoomLabel = ZoomLabel;
		ZoomButton->SetLabel(ZoomLabel);
	}
}

void UTouchHUDWidget::UpdateJump(const FIronveilHUDViewData& Data)
{
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (Data.bCanVault)
	{
		VaultUntil = Now + TouchVaultLingers;
	}
	const bool bVaults = Now < VaultUntil && !Data.bProne;
	FIronveilTouchState& State = States[EIronveilTouchControl::Jump];
	State.bLit = bVaults && State.Show == EIronveilTouchShow::Shown;
	JumpButton->SetIcon(Data.bProne ? IronveilIcons::Stand : bVaults ? IronveilIcons::Vault : IronveilIcons::Jump);
	const FText Word = bVaults ? LOCTEXT("VaultCaption", "Vault") : FText::GetEmpty();
	if (!Word.EqualTo(ShownJumpWord))
	{
		ShownJumpWord = Word;
		JumpButton->SetCaption(Word);
	}
}

void UTouchHUDWidget::UpdateInteract(const FIronveilHUDViewData& Data)
{
	const bool bShown = States[EIronveilTouchControl::Interact].TakesTouch();
	const EIronveilInteraction Interaction = bShown ? Data.Interaction : EIronveilInteraction::None;
	const uint32 Target = bShown ? Data.InteractTarget : 0;
	if (Interaction != ShownInteraction || Target != ShownInteractTarget)
	{
		ShownInteraction = Interaction;
		ShownInteractTarget = Target;
		if (Interaction == EIronveilInteraction::SwapPickup)
		{
			InteractButton->GuardFor(TouchSwapGuardSeconds);
		}
		else if (Interaction == EIronveilInteraction::StopRevive)
		{
			InteractButton->GuardFor(TouchReviveGuardSeconds);
		}
	}
	if (!bShown)
	{
		// It goes with the word and the picture it had.
		return;
	}
	InteractButton->SetIcon(Data.InteractGlyph);
	InteractButton->SetSignalColor(Data.bInteractHelps ? TOptional<FLinearColor>(IronveilUIStyle::CriticalColor) : TOptional<FLinearColor>());
	if (!Data.InteractWord.EqualTo(ShownInteractWord))
	{
		ShownInteractWord = Data.InteractWord;
		InteractButton->SetCaption(Data.InteractWord);
	}
}

FVector2D UTouchHUDWidget::GetAreaPoint(const FVector2D& ScreenPosition) const
{
	return FVector2D(Area->GetCachedGeometry().AbsoluteToLocal(ScreenPosition));
}

double UTouchHUDWidget::GetThrowToCancel() const
{
	const FVector2D Finger = GetAreaPoint(GrenadeButton->GetFingerPosition());
	const double ToCancel = FVector2D::Distance(Finger, CancelMiddle);
	// The player may have put the two close together: only a finger that has gone over to Cancel means it.
	const bool bWentThere = CancelThrowButton->IsWanted() && ToCancel < FVector2D::Distance(Finger, GrenadeMiddle)
		&& FVector2D::Distance(Finger, GetAreaPoint(GrenadeButton->GetLandingPosition())) >= TouchCancelTravel;
	return bWentThere ? ToCancel : TNumericLimits<double>::Max();
}

EIronveilTouchAction UTouchHUDWidget::ReadThrowLift() const
{
	if (GetThrowToCancel() <= CancelThrowButton->GetTouchRadius())
	{
		return EIronveilTouchAction::CancelThrow;
	}
	const double Travelled = FVector2D::Distance(GetAreaPoint(GrenadeButton->GetFingerPosition()), GetAreaPoint(GrenadeButton->GetLandingPosition()));
	const bool bSwiped = FPlatformTime::Seconds() - ThrowFinger.LandedAt <= TouchSwipeSeconds && Travelled > TouchSwipeTravel;
	return bSwiped ? EIronveilTouchAction::UndoThrow : EIronveilTouchAction::Throw;
}

void UTouchHUDWidget::TurnThrowView(const FVector2D& ScreenDelta)
{
	AIronveilPlayerController* Controller = GetIronveilController();
	if (!Controller)
	{
		return;
	}
	if (!GrenadeButton->IsHeld())
	{
		// The button has gone from under the finger, which only looks round now.
		Controller->AddTouchLook(ScreenDelta);
		return;
	}
	const double Now = FPlatformTime::Seconds();
	const FVector2D& ScreenFinger = GrenadeButton->GetFingerPosition();
	const FVector2D Finger = GetAreaPoint(ScreenFinger);
	const double ToCancel = FVector2D::Distance(Finger, CancelMiddle);
	if (Now - ThrowFinger.MovedAt > TouchCancelPause)
	{
		ThrowFinger.From = GetAreaPoint(ScreenFinger - ScreenDelta);
		ThrowFinger.Since = Now;
	}
	if (GetThrowToCancel() <= CancelThrowButton->GetTouchRadius() + TouchCancelStill)
	{
		// It is there: what was held back on the way was not meant for the view.
		ThrowFinger.HeldBack = FVector2D::ZeroVector;
	}
	else
	{
		if (Now - ThrowFinger.MovedAt > TouchAimRestSeconds || ToCancel > ThrowFinger.Nearest + TouchAimTurnBack)
		{
			// It aims from here on: if it goes to Cancel now, this is the view to come back to.
			Controller->MarkThrowView();
			ThrowFinger.Nearest = ToCancel;
		}
		ThrowFinger.HeldBack += ScreenDelta;
		if (!IsBoundForCancel(Finger, Now))
		{
			GiveBackHeldTurn(*Controller);
		}
	}
	ThrowFinger.Nearest = FMath::Min(ThrowFinger.Nearest, ToCancel);
	ThrowFinger.MovedAt = Now;
}

bool UTouchHUDWidget::IsBoundForCancel(const FVector2D& Finger, double Now)
{
	const FVector2D Gone = Finger - ThrowFinger.From;
	const double Length = Gone.Size();
	if (Length < TouchCancelMeant)
	{
		return false;
	}
	const bool bStraight = FVector2D::DotProduct(Gone, (CancelMiddle - ThrowFinger.From).GetSafeNormal()) >= Length * TouchCancelStraight;
	if (bStraight && Length >= TouchCancelSwift * (Now - ThrowFinger.Since))
	{
		return true;
	}
	ThrowFinger.From = Finger;
	ThrowFinger.Since = Now;
	return false;
}

void UTouchHUDWidget::GiveBackHeldTurn(AIronveilPlayerController& Controller)
{
	if (!ThrowFinger.HeldBack.IsZero())
	{
		Controller.AddTouchLook(ThrowFinger.HeldBack);
		ThrowFinger.HeldBack = FVector2D::ZeroVector;
	}
}

void UTouchHUDWidget::UpdateThrow()
{
	// Where the finger is, only this layer knows. Solid red under it: let go here and the grenade stays in the pocket.
	States[EIronveilTouchControl::CancelThrow].bCalling = GrenadeButton->IsHeld() && GetThrowToCancel() <= CancelThrowButton->GetTouchRadius();
	AIronveilPlayerController* Controller = GetIronveilController();
	if (Controller && GrenadeButton->IsHeld() && FPlatformTime::Seconds() - ThrowFinger.MovedAt > TouchCancelPause)
	{
		// It stopped short of Cancel, so it aims after all.
		GiveBackHeldTurn(*Controller);
	}
}

void UTouchHUDWidget::UpdateWeapons(const FIronveilHUDViewData& Data)
{
	if (UCanvasPanelSlot* BarSlot = Cast<UCanvasPanelSlot>(WeaponBar->Slot))
	{
		// The two never move, not through a lens either, where the weapon in hand mostly stands alone: a thumb that knows the
		// pistol's place would press the rifle there.
		BarSlot->SetPosition(FVector2D(IronveilTouchControls::GetWeaponBarLeft(Places), TouchCardBelow - TouchBottomInset));
	}
	// With neither in hand the first keeps the width it has there, so that the second stands where a thumb has learned it.
	const bool bHandsFree = !Data.WeaponSlots[0].bActive && !Data.WeaponSlots[1].bActive && States[EIronveilTouchControl::SidearmCard].TakesTouch();
	WeaponCards[0]->SetLeastWidth(bHandsFree ? TouchCardSize.X : 0.f);
	for (int32 Index = 0; Index < WeaponCards.Num(); ++Index)
	{
		if (WeaponCards[Index]->IsWanted())
		{
			WeaponCards[Index]->SetView(Data.WeaponSlots[Index], Data.bReloading, Data.ReloadProgress, !States[EIronveilTouchControl::Reload].bCalling);
		}
	}
}

void UTouchHUDWidget::UpdateOpacity(float DeltaSeconds)
{
	const FIronveilTouchState& StickState = States[EIronveilTouchControl::Stick];
	// Under a thumb it is always seen: in the plane it steers from the first moment of the jump.
	const float StickTarget = StickState.Show == EIronveilTouchShow::Unseen && !Stick->IsHeld() ? 0.f
		: StickState.Show == EIronveilTouchShow::Dimmed ? TouchDimmedOpacity : 1.f;
	StickShare = FMath::FInterpConstantTo(StickShare, StickTarget, DeltaSeconds, 1.f / TouchStickFadeSeconds);
	const float Opacity = UIronveilInterfaceSettings::Get().ControlOpacity;
	for (int32 Index = 0; Index < PlacedControls.Num(); ++Index)
	{
		UTouchControlWidget* Control = PlacedControls[Index];
		// The left fire button is for the same hand, and is seen whatever that hand does.
		const bool bCovered = Control != Stick && Control != LeftFireButton && Stick->Covers(*Control);
		CoveredShares[Index] = FMath::FInterpConstantTo(CoveredShares[Index], bCovered ? 0.f : 1.f, DeltaSeconds, 1.f / TouchCoveredFadeSeconds);
		Control->SetLayerOpacity(Opacity * CoveredShares[Index] * (Control == Stick ? StickShare : 1.f));
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// UTouchDropButtonWidget

UTouchDropButtonWidget* UTouchDropButtonWidget::Add(UWidgetTree* Tree, UCanvasPanel* Canvas, EPart InPart)
{
	const bool bOpens = InPart == EPart::Open;
	const IronveilTouchControls::FSpot Spot = IronveilTouchControls::GetSpot(EIronveilTouchSpot::Jump);
	UTouchDropButtonWidget* Button = Tree->ConstructWidget<UTouchDropButtonWidget>(UTouchDropButtonWidget::StaticClass());
	Button->Part = InPart;
	Button->Setup(bOpens ? IronveilIcons::Canopy : Spot.Icon, TouchDropDiameter);
	Button->SetIconShare(TouchDropIconShare);
	Button->SetCaptionSize(TouchDropCaptionSize);
	Button->SetCallsAloud(true);
	if (bOpens)
	{
		Button->SetCaption(LOCTEXT("OpenCanopy", "Open"));
	}
	IronveilUIStyle::AddToCanvas(Canvas, Button, FAnchors(Spot.Anchor.X, Spot.Anchor.Y), FVector2D(0.5f), FVector2D::ZeroVector);
	Button->SetShown(false, /*bAtOnce*/ true);
	return Button;
}

EIronveilTouchAction UTouchDropButtonWidget::GetAction() const
{
	return bInPlane || Part == EPart::Open ? EIronveilTouchAction::Jump : EIronveilTouchAction::Dive;
}

void UTouchDropButtonWidget::Place()
{
	const FVector2D AreaSize = IronveilTouchControls::GetAreaSize(GetParent());
	const int32 Revision = UIronveilInterfaceSettings::GetRevision();
	UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Slot);
	if (!CanvasSlot || (AreaSize == PlacedArea && Revision == PlacedRevision))
	{
		return;
	}
	PlacedArea = AreaSize;
	PlacedRevision = Revision;
	const FIronveilInterfaceChoices& Settings = UIronveilInterfaceSettings::Get();
	const FVector2D Anchor = IronveilTouchControls::FPlaces(Settings, AreaSize).GetAnchor(EIronveilTouchSpot::Jump);
	const double Inwards = Anchor.X < 0.5 ? 1.0 : -1.0;
	FVector2D Off(Inwards * TouchDropInset, 0.0);
	if (Part == EPart::Open)
	{
		Off += FVector2D(Inwards * TouchOpenOffset.X, -TouchOpenOffset.Y) * Settings.ControlSize;
		// Wherever the player has jump, all of this one and its word stay on the screen.
		const double Half = TouchDropDiameter * 0.5 * Settings.ControlSize + TouchDropEdge;
		const double Word = TouchCaptionGap + TouchDropCaptionSize / TouchPointsPerUnit;
		const double Middle = Anchor.Y * AreaSize.Y;
		Off.Y = FMath::Clamp(Middle + Off.Y, Half, FMath::Max(AreaSize.Y - Half - Word, Half)) - Middle;
	}
	CanvasSlot->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
	CanvasSlot->SetPosition(Off);
	SetSizeFactor(Settings.ControlSize);
}

void UTouchDropButtonWidget::ShowDrop(const FIronveilHUDViewData& Data, const FIronveilTouchState& State)
{
	Place();
	const bool bComesUp = State.TakesTouch() && !IsWanted();
	if (Data.DropStage == EIronveilDropStage::None)
	{
		// On the ground it goes at once: jump and fire come up in its place, and it would fade out on top of them.
		SetShown(false, /*bAtOnce*/ true);
	}
	ShowState(State);
	if (Part == EPart::Open)
	{
		if (bComesUp)
		{
			GuardFor(TouchOpenGuardSeconds);
		}
		return;
	}
	bInPlane = Data.DropStage == EIronveilDropStage::Aboard;
	// Lit while it takes the body down. The press that jumped, or that was held as the canopy opened, does that no more.
	SetPressDone(IsHeld() && !bInPlane && !Data.bDropHeld);
	if (!State.TakesTouch())
	{
		bDoorShut = false;
		ShownGlyph = 0;
		return;
	}
	if (!Data.DropCaption.EqualTo(ShownCaption))
	{
		ShownCaption = Data.DropCaption;
		SetCaption(Data.DropCaption);
	}
	if (Data.DropGlyph != ShownGlyph)
	{
		ShownGlyph = Data.DropGlyph;
		SetIcon(Data.DropGlyph);
	}
	SetWait(Data.DropWait);
	const bool bOpens = bDoorShut && Data.DropWait <= 0;
	bDoorShut = Data.DropWait > 0;
	if (bOpens && bWaitsForDoor)
	{
		bWaitsForDoor = false;
		if (OnPressChanged)
		{
			OnPressChanged(true);
		}
	}
}

void UTouchDropButtonWidget::OnFingerDown(const FVector2D& LocalPosition, const FVector2D& LocalSize)
{
	bWaitsForDoor = bDoorShut;
	if (bWaitsForDoor)
	{
		ApplyLook();
		return;
	}
	Super::OnFingerDown(LocalPosition, LocalSize);
}

void UTouchDropButtonWidget::OnFingerUp()
{
	if (bWaitsForDoor)
	{
		bWaitsForDoor = false;
		ApplyLook();
		return;
	}
	Super::OnFingerUp();
}

// ---------------------------------------------------------------------------------------------------------------------
// UTouchHUDWidget: what follows the frame

void UTouchHUDWidget::ShowTouchSprint(const AIronveilPlayerController& Controller)
{
	const FIronveilStickProcessor& StickState = Controller.GetTouchStick();
	// The stick may still ask for a run the body cannot do, in the water: neither of the two shows one then.
	const bool bRuns = StickState.IsSprintRequested() && States[EIronveilTouchControl::Sprint].Show == EIronveilTouchShow::Shown;
	if (Stick)
	{
		Stick->ShowSprint(bRuns, StickState.IsLocked());
	}
	if (SprintButton)
	{
		SprintButton->SetToggled(bRuns);
	}
}

void UTouchHUDWidget::UpdateVitals(const FIronveilHUDViewData& Data)
{
	using namespace IronveilUIStyle;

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
	for (uint8 Index = 0; Index < static_cast<uint8>(EIronveilTouchControl::Count); ++Index)
	{
		const EIronveilTouchControl Control = static_cast<EIronveilTouchControl>(Index);
		if (const UTouchControlWidget* Widget = GetControl(Control))
		{
			LogControl(IronveilTouchRules::GetName(Control), Widget);
		}
	}
	LogControl(TEXT("menu"), MenuButton);
	LogControl(TEXT("previous"), InspectPreviousButton);
	LogControl(TEXT("bar"), WeaponBar);
	LogControl(TEXT("vitals"), VitalsStrip);
	LogControl(TEXT("healchoice2"), HealChoices[1]);
	LogControl(TEXT("healchoice3"), HealChoices[2]);
	LogControl(TEXT("leave"), LeaveButton);
}

void UTouchHUDWidget::LogStates() const
{
	for (uint8 Index = 0; Index < static_cast<uint8>(EIronveilTouchControl::Count); ++Index)
	{
		const EIronveilTouchControl Control = static_cast<EIronveilTouchControl>(Index);
		UE_LOG(LogIronveil, Log, TEXT("TouchState|%s|%s"), IronveilTouchRules::GetName(Control), *IronveilTouchRules::Describe(States[Control]));
	}
	const bool bInteracts = States[EIronveilTouchControl::Interact].TakesTouch();
	UE_LOG(LogIronveil, Log, TEXT("TouchState|word|%s"), bInteracts ? *ShownInteractWord.ToString() : TEXT("hidden"));
}

namespace
{
	/** The last touch index Slate takes (the faked mouse uses CursorPointerIndex, the next): clear of real fingers. */
	constexpr int32 ScriptedFinger = ETouchIndex::Touch10;
	/** The one that presses buttons, beside the stick's. */
	constexpr int32 ScriptedPressFinger = ETouchIndex::Touch9;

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

	UTouchHUDWidget* FindTouchLayer(const UWorld* World)
	{
		for (TObjectIterator<UTouchHUDWidget> It; It; ++It)
		{
			if (It->GetWorld() == World && It->GetCachedWidget().IsValid())
			{
				return *It;
			}
		}
		return nullptr;
	}

	/** Puts down, moves or lifts a scripted finger at a point in Slate's absolute space, through Slate as the phone's input layer does. */
	void SendScriptedTouch(int32 TouchFinger, const FString& Phase, const FVector2D& Point)
	{
		if (!FSlateApplication::IsInitialized())
		{
			return;
		}
		FSlateApplication& Slate = FSlateApplication::Get();
		const FPlatformUserId User = FSlateApplicationBase::SlateAppPrimaryPlatformUser;
		// The platform's default input device (internal id 0 on the platforms the runs use), named here rather than asked of
		// the device mapper, which would link this module to ApplicationCore for a test tool.
		const FInputDeviceId Device = FInputDeviceId::CreateFromInternalId(0);
		if (Phase == TEXT("down"))
		{
			Slate.OnTouchStarted(nullptr, Point, 1.f, TouchFinger, User, Device);
		}
		else if (Phase == TEXT("move"))
		{
			Slate.OnTouchMoved(Point, 1.f, TouchFinger, User, Device);
		}
		else
		{
			Slate.OnTouchEnded(Point, TouchFinger, User, Device);
		}
	}

	/** 'press <control> down|move|up [DX DY]': Args without the first word. */
	void RunPressCommand(const TArray<FString>& Args, const UTouchHUDWidget& Layer)
	{
		const FString Phase = Args.IsValidIndex(1) ? Args[1].ToLower() : FString();
		const UTouchControlWidget* Control = nullptr;
		for (uint8 Index = 0; Index < static_cast<uint8>(EIronveilTouchControl::Count); ++Index)
		{
			const EIronveilTouchControl Candidate = static_cast<EIronveilTouchControl>(Index);
			if (Args.IsValidIndex(0) && Args[0] == IronveilTouchRules::GetName(Candidate))
			{
				Control = Layer.GetControl(Candidate);
			}
		}
		if (!Control || (Phase != TEXT("down") && Phase != TEXT("move") && Phase != TEXT("up")))
		{
			UE_LOG(LogIronveil, Warning, TEXT("ironveil.Touch press: '<control, as ironveil.TouchStates names it> down|move|up [DX DY]'."));
			return;
		}
		// Where it stands, or stood when it was last seen: a finger that pressed it can still be lifted there.
		const FGeometry& Geometry = Control->GetCachedGeometry();
		const FVector2D Offset(Args.IsValidIndex(2) ? FCString::Atof(*Args[2]) : 0.f, Args.IsValidIndex(3) ? FCString::Atof(*Args[3]) : 0.f);
		const FVector2D Point(Geometry.LocalToAbsolute(FVector2D(Geometry.GetLocalSize()) * 0.5 + Offset));
		QueueScriptedTouch([Name = Args[0], Phase, Point]()
		{
			UE_LOG(LogIronveil, Verbose, TEXT("TouchTest|press %s|%s|%llu"), *Name, *Phase, static_cast<uint64>(GFrameCounter));
			SendScriptedTouch(ScriptedPressFinger, Phase, Point);
		});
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
		if (Control == TEXT("layout") || Control == TEXT("press"))
		{
			const UTouchHUDWidget* Layer = FindTouchLayer(World);
			if (Layer && Control == TEXT("layout"))
			{
				Layer->LogLayout();
			}
			else if (Layer)
			{
				RunPressCommand(TArray<FString>(Args.GetData() + 1, Args.Num() - 1), *Layer);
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
				if (const UTouchStickWidget* Pushed = WeakStick.Get())
				{
					SendScriptedTouch(ScriptedFinger, Phase, Pushed->GetAbsolutePointAt(Deflection));
				}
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
		TEXT("the move stick at that deflection in base radii (X right, Y forward; within 1.05 the base stays, past 1.45 forward arms ")
		TEXT("the lock); 'stick up' lifts it; 'stick where' logs the base centre and radius in screen pixels; ")
		TEXT("'sprint|fire|scope|crouch|prone|jump|throw|heal down|up' presses a button as its touch does. Delivered when the next ")
		TEXT("frame samples input, where a phone's touches arrive. 'press <control> down|move|up [DX DY]' puts a second finger on any ")
		TEXT("control, named as ironveil.TouchStates names it, DX and DY layout units off its middle (right, down). 'layout' logs where ")
		TEXT("the controls sit, in layout units: a round button's box is the thumb's, a little larger than its disc."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunTouchCommand));

	FAutoConsoleCommandWithWorldAndArgs CmdTouchStates(
		TEXT("ironveil.TouchStates"),
		TEXT("Development builds, touch controls on (-faketouches on PC): logs how the touch rules have every control at this moment, ")
		TEXT("one line each (TouchState|name|shown, dimmed, lit, calling, ...)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (const UTouchHUDWidget* Layer = FindTouchLayer(World))
			{
				Layer->LogStates();
			}
		}));
}
#endif

#undef LOCTEXT_NAMESPACE
