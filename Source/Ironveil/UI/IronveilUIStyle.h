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
	// Palette. Values are the sRGB colours from the design, converted once.
	inline const FLinearColor TextColor = FLinearColor::FromSRGBColor(FColor(242, 245, 248));
	inline const FLinearColor MutedTextColor = FLinearColor::FromSRGBColor(FColor(154, 167, 182));
	inline const FLinearColor AccentColor = FLinearColor::FromSRGBColor(FColor(255, 176, 32));
	inline const FLinearColor AccentPressedColor = FLinearColor::FromSRGBColor(FColor(214, 140, 14));
	inline const FLinearColor OnAccentColor = FLinearColor::FromSRGBColor(FColor(28, 19, 4));
	inline const FLinearColor InfoColor = FLinearColor::FromSRGBColor(FColor(63, 201, 255));
	inline const FLinearColor DangerColor = FLinearColor::FromSRGBColor(FColor(255, 77, 77));
	inline const FLinearColor HealthColor = FLinearColor::FromSRGBColor(FColor(75, 216, 122));
	inline const FLinearColor BackdropColor = FLinearColor::FromSRGBColor(FColor(8, 12, 18));
	inline const FLinearColor PanelColor = FLinearColor::FromSRGBColor(FColor(15, 23, 33, 214));
	inline const FLinearColor PanelRaisedColor = FLinearColor::FromSRGBColor(FColor(27, 39, 54, 235));
	inline const FLinearColor ShadowColor = FLinearColor(0.f, 0.f, 0.f, 0.55f);

	inline constexpr float CornerRadius = 14.f;
	inline constexpr float SmallCornerRadius = 8.f;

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
		Caption      // small capitals over values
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
	 * A rounded box (Radius <= 0 rounds by half the height). The outline is drawn at the fill's opacity, so it
	 * fades with the widget; pass an outline colour already blended over the fill (see Lighten).
	 */
	FSlateBrush MakeRoundedBrush(const FLinearColor& Fill, float Radius, const FLinearColor& Outline = FLinearColor::Transparent, float OutlineWidth = 0.f);

	/** Fill blended towards white by Amount, keeping its opacity: a subtle edge or highlight colour for that fill. */
	FLinearColor Lighten(const FLinearColor& Fill, float Amount);

	UTextBlock* MakeText(UWidgetTree* Tree, const FText& Text, ETextStyle Style, const FLinearColor& Color = TextColor);
	UTextBlock* MakeIcon(UWidgetTree* Tree, TCHAR Glyph, float Size, const FLinearColor& Color = TextColor);

	UBorder* MakePanel(UWidgetTree* Tree, EPanelStyle Style = EPanelStyle::Card);
	/** A plain rectangle with no rounding, for bars, lines and full-screen tints. */
	UBorder* MakeFill(UWidgetTree* Tree, const FLinearColor& Color);

	/** Label plus an optional leading icon (0 for none). Buttons are at least MinWidth wide. */
	UButton* MakeButton(UWidgetTree* Tree, const FText& Label, EButtonStyle Style = EButtonStyle::Secondary, TCHAR Icon = 0, float MinWidth = 300.f);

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
}
