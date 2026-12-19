#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateBrush.h"
#include "UI/IronveilUIResources.h"
#include "Widgets/Layout/Anchors.h"

class UBorder;
class UButton;
class UCanvasPanel;
class UCanvasPanelSlot;
class UImage;
class UProgressBar;
class UTextBlock;
class UWidget;
class UWidgetTree;

/**
 * The UI theme and the builders for the code-constructed default layouts: colours, type ramp, panels, buttons and
 * icons in one place, so restyling is a change here. A designer can still replace any layout with a Widget
 * Blueprint (or move the theme to CommonUI styles) without touching gameplay.
 */
namespace IronveilUIStyle
{
	// Palette: a tactical one. Neutral near-black panels (no blue), off-white text, one desaturated amber accent for
	// what matters now, and red kept for danger. Values are sRGB, converted once.
	inline const FLinearColor TextColor = FLinearColor::FromSRGBColor(FColor(234, 236, 230));
	inline const FLinearColor MutedTextColor = FLinearColor::FromSRGBColor(FColor(148, 154, 146));
	inline const FLinearColor AccentColor = FLinearColor::FromSRGBColor(FColor(226, 170, 62));
	inline const FLinearColor AccentPressedColor = FLinearColor::FromSRGBColor(FColor(182, 132, 42));
	inline const FLinearColor OnAccentColor = FLinearColor::FromSRGBColor(FColor(20, 17, 10));
	inline const FLinearColor InfoColor = FLinearColor::FromSRGBColor(FColor(132, 186, 210));
	inline const FLinearColor DangerColor = FLinearColor::FromSRGBColor(FColor(222, 64, 52));
	/** Health reads white, as on a soldier's HUD; the HUD turns it to danger red when low. */
	inline const FLinearColor HealthColor = FLinearColor::FromSRGBColor(FColor(222, 228, 218));
	inline const FLinearColor BackdropColor = FLinearColor::FromSRGBColor(FColor(9, 10, 10));
	inline const FLinearColor PanelColor = FLinearColor::FromSRGBColor(FColor(12, 14, 14, 196));
	inline const FLinearColor PanelRaisedColor = FLinearColor::FromSRGBColor(FColor(32, 35, 34, 228));
	inline const FLinearColor ShadowColor = FLinearColor(0.f, 0.f, 0.f, 0.6f);

	/** Corners stay nearly square: a hint of softening, never rounded cards or pills. */
	inline constexpr float CornerRadius = 3.f;
	inline constexpr float SmallCornerRadius = 2.f;

	/**
	 * The smallest text on any screen, in points at the 1080-tall layout: Caption's size. Caption is the floor, so a
	 * line sized for its box (a weapon card's tag) is never set below it, and ironveil.UIAudit reports any that is.
	 */
	inline constexpr float MinTextSize = 13.f;

	/** The type ramp. Display styles render in capitals; the source text stays in its normal case. */
	enum class ETextStyle : uint8
	{
		Hero,        // the game's wordmark
		Display,     // results titles
		Title,       // overlay titles
		Heading,     // card headings, centre messages
		Number,      // large HUD numbers
		NumberSmall, // secondary numbers
		Button,
		Body,
		Label,
		Caption      // small capitals over values; the smallest style there is (MinTextSize)
	};

	enum class EButtonStyle : uint8
	{
		Primary,   // the one main action on a screen: amber
		Secondary  // everything else: dark with an outline
	};

	enum class EPanelStyle : uint8
	{
		Card,   // rounded, translucent, outlined
		Raised, // a brighter card for content on top of a card
		Pill    // fully rounded ends
	};

	FSlateFontInfo GetFont(ETextStyle Style);

	/**
	 * A box with nearly square corners: Radius is capped at CornerRadius, and Radius <= 0 (once a pill) gets
	 * SmallCornerRadius. The outline is drawn at the fill's opacity, so it fades with the widget; pass an outline
	 * colour already blended over the fill (see Lighten).
	 */
	FSlateBrush MakeRoundedBrush(const FLinearColor& Fill, float Radius, const FLinearColor& Outline = FLinearColor::Transparent, float OutlineWidth = 0.f);

	/** Fill blended towards white by Amount, keeping its opacity: a subtle edge or highlight colour for that fill. */
	FLinearColor Lighten(const FLinearColor& Fill, float Amount);

	UTextBlock* MakeText(UWidgetTree* Tree, const FText& Text, ETextStyle Style, const FLinearColor& Color = TextColor);
	UTextBlock* MakeIcon(UWidgetTree* Tree, TCHAR Glyph, float Size, const FLinearColor& Color = TextColor);

	UBorder* MakePanel(UWidgetTree* Tree, EPanelStyle Style = EPanelStyle::Card);
	/** A plain rectangle with no rounding, for bars, lines and full-screen tints. */
	UBorder* MakeFill(UWidgetTree* Tree, const FLinearColor& Color);

	/** Label plus an optional leading icon (0 for none). Buttons are at least MinWidth wide and ButtonMinHeight tall. */
	UButton* MakeButton(UWidgetTree* Tree, const FText& Label, EButtonStyle Style = EButtonStyle::Secondary, TCHAR Icon = 0, float MinWidth = 300.f);
	/** Changes the leading icon of a button MakeButton made with one; a button made without an icon is left as it is. */
	void SetButtonIcon(UButton* Button, TCHAR Icon);

	UImage* MakeImage(UWidgetTree* Tree, EIronveilUITexture Texture, const FVector2D& Size, const FLinearColor& Tint = FLinearColor::White);

	/** Rounded track and fill. The fill colour is set separately with SetFillColorAndOpacity. */
	void StyleProgressBar(UProgressBar* Bar, const FLinearColor& TrackColor = FLinearColor(0.f, 0.f, 0.f, 0.45f));

	/** Eases a button's scale down while it is held, so presses feel physical. Call every frame. */
	void UpdatePressFeedback(UButton* Button, float DeltaSeconds);

	/** Adds a child to a canvas, auto-sized and positioned relative to its anchor. */
	UCanvasPanelSlot* AddToCanvas(UCanvasPanel* Canvas, UWidget* Child, const FAnchors& Anchors, const FVector2D& Alignment, const FVector2D& Position);

	/** Adds a child stretched over the whole canvas. */
	UCanvasPanelSlot* AddFullScreen(UCanvasPanel* Canvas, UWidget* Child);

	/** A full-screen canvas inside a safe zone, so phone notches and rounded corners never cover what it holds. */
	UCanvasPanel* AddSafeCanvas(UWidgetTree* Tree, UCanvasPanel* Root);

	/** "4:12": whole minutes and seconds, as the death card and the results show the time survived. */
	FText FormatClock(int32 Seconds);

	/** The smallest a thumb can hit reliably on a phone: every tappable widget is at least this in both axes. */
	inline constexpr float MinTouchTarget = 66.f;
	/** Buttons stand a little taller than the touch floor, so their labels never crowd the edge. */
	inline constexpr float ButtonMinHeight = 72.f;
}
