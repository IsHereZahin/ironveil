#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"
#include "UI/IronveilUIResources.h"
#include "Widgets/Layout/Anchors.h"

class UBorder;
class UButton;
class UCanvasPanel;
class UCanvasPanelSlot;
class UImage;
class UItemDefinition;
class UOverlay;
class UProgressBar;
class UScrollBox;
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
	// Palette: ink on the scene. Off-white text, one mint accent for "you" and the main action, red for danger, blue for
	// your side; panels are near-black and only menus have them. Values are sRGB, converted once.
	inline const FLinearColor TextColor = FLinearColor::FromSRGBColor(FColor(242, 243, 239));
	/** The same ink, quieter: captions, units and whatever is not chosen. */
	inline const FLinearColor MutedTextColor = FLinearColor::FromSRGBColor(FColor(242, 243, 239, 168));
	/** The quietest ink, for an empty slot's outline. */
	inline const FLinearColor FaintTextColor = FLinearColor::FromSRGBColor(FColor(242, 243, 239, 72));
	inline const FLinearColor AccentColor = FLinearColor::FromSRGBColor(FColor(92, 240, 194));
	inline const FLinearColor AccentPressedColor = FLinearColor::FromSRGBColor(FColor(54, 190, 150));
	inline const FLinearColor OnAccentColor = FLinearColor::FromSRGBColor(FColor(6, 28, 22));
	inline const FLinearColor InfoColor = FLinearColor::FromSRGBColor(FColor(126, 192, 255));
	inline const FLinearColor DangerColor = FLinearColor::FromSRGBColor(FColor(255, 75, 62));
	/** The screen's edge when hurt: dark enough to stay red over bright ground, where the danger colour would wash it pink. */
	inline const FLinearColor DamageEdgeColor = FLinearColor::FromSRGBColor(FColor(122, 16, 12));
	/** A headshot's and a big hit's number: warmer than the plain ink, short of danger. */
	inline const FLinearColor CriticalColor = FLinearColor::FromSRGBColor(FColor(255, 196, 77));
	/** What level 2 and level 3 gear is marked with; level 1 is plain ink. */
	inline const FLinearColor Level2Color = FLinearColor::FromSRGBColor(FColor(110, 184, 255));
	inline const FLinearColor Level3Color = FLinearColor::FromSRGBColor(FColor(196, 146, 255));
	/**
	 * A teammate's colour by their number in the team (1 to 4), the same in the squad list, on both maps and over their head.
	 * None of them is mint, amber or red: those mean you, needs you, and danger.
	 */
	FLinearColor GetTeammateColor(int32 Number);
	/** Health reads as ink; the HUD turns it to danger red when low. */
	inline const FLinearColor HealthColor = TextColor;
	inline const FLinearColor BackdropColor = FLinearColor::FromSRGBColor(FColor(10, 12, 12));
	inline const FLinearColor PanelColor = FLinearColor::FromSRGBColor(FColor(16, 19, 20, 200));
	inline const FLinearColor PanelRaisedColor = FLinearColor::FromSRGBColor(FColor(43, 49, 50, 214));
	/** A hairline between two parts of a panel. */
	inline const FLinearColor RuleColor = FLinearColor(1.f, 1.f, 1.f, 0.12f);
	/** What is missing from a bar on the scene: dark, so the light part still reads against sky and dry grass. */
	inline const FLinearColor BarTrackColor = FLinearColor(0.f, 0.f, 0.f, 0.5f);
	inline const FLinearColor ShadowColor = FLinearColor(0.003f, 0.0036f, 0.0036f, 0.7f);
	/** The dark edge round text and icons straight on the scene: fine enough to vanish on dark ground, and all that separates a white stroke from a white wall. */
	inline const FLinearColor HudEdgeColor = FLinearColor(0.003f, 0.0036f, 0.0036f, 0.85f);
	/** The gradients behind the HUD's top and bottom edges, at their darkest. */
	inline const FLinearColor ScrimColor = FLinearColor(0.f, 0.f, 0.f, 0.55f);

	/** Corners stay nearly square: a hint of softening, never rounded cards or pills. */
	inline constexpr float CornerRadius = 4.f;
	inline constexpr float SmallCornerRadius = 3.f;

	/**
	 * The smallest text on any screen, in points at the 1080-tall layout: Caption's size. Caption is the floor, so a
	 * line sized for its box (a weapon card's tag) is never set below it, and ironveil.UIAudit reports any that is.
	 */
	inline constexpr float MinTextSize = 17.f;

	/**
	 * The type ramp. Text is drawn in the case it is written in: titles in Title Case, the rest as sentences. The two
	 * Number styles draw Ironveil Figures, whose digits are all one width.
	 */
	enum class ETextStyle : uint8
	{
		Hero,        // the countdown before a match
		Display,     // a screen's one big word: the result, the map being deployed to
		Title,       // screen titles, the callout's name
		Heading,     // card headings
		Number,      // the ammunition in hand and other headline numbers
		NumberSmall, // secondary numbers
		Button,
		Body,
		Label,
		Caption      // small words beside or under a value; the smallest style there is (MinTextSize)
	};

	enum class EButtonStyle : uint8
	{
		Primary,   // the one main action on a screen: solid mint
		Secondary  // everything else: a breath of white with a hairline round it
	};

	enum class EPanelStyle : uint8
	{
		Card,  // near-black and translucent, with a hairline
		Raised // a brighter card for content on top of a card
	};

	FSlateFontInfo GetFont(ETextStyle Style);

	/**
	 * A box with nearly square corners: Radius is capped at CornerRadius, and Radius <= 0 (once a pill) gets
	 * SmallCornerRadius. The outline is drawn at the fill's opacity, so it fades with the widget; pass an outline
	 * colour already blended over the fill (see Lighten).
	 */
	FSlateBrush MakeRoundedBrush(const FLinearColor& Fill, float Radius, const FLinearColor& Outline = FLinearColor::Transparent, float OutlineWidth = 0.f);

	/** A hairline frame with a breath of the same tint inside it; both fade with the widget. For buttons and empty slots. */
	FSlateBrush MakeFrameBrush(const FLinearColor& Tint);

	/** A dark plate with cut corners and a fine line round it, for words that stand on the scene like a sign. At least 32 units each way. */
	FSlateBrush MakeCutPlateBrush(float Opacity);

	/** Fill blended towards white by Amount, keeping its opacity: a subtle edge or highlight colour for that fill. */
	FLinearColor Lighten(const FLinearColor& Fill, float Amount);

	UTextBlock* MakeText(UWidgetTree* Tree, const FText& Text, ETextStyle Style, const FLinearColor& Color = TextColor);
	UTextBlock* MakeIcon(UWidgetTree* Tree, TCHAR Glyph, float Size, const FLinearColor& Color = TextColor);

	/**
	 * Text and icons that lie straight on the scene: a fine dark edge round every stroke besides the shadow, so they
	 * read on sky, dry grass and white walls without a plate behind them.
	 */
	UTextBlock* MakeHudText(UWidgetTree* Tree, const FText& Text, ETextStyle Style, const FLinearColor& Color = TextColor);
	UTextBlock* MakeHudIcon(UWidgetTree* Tree, TCHAR Glyph, float Size, const FLinearColor& Color = TextColor);
	/** Gives a text block MakeHudText's dark edge; call again after changing its font. */
	void ApplyHudEdge(UTextBlock* Text);

	/** Sets a text block's words or colour only when they differ, so a HUD refreshed every frame lays out only what changed. */
	void SetTextIfNew(UTextBlock* Block, const FText& Text);
	/**
	 * Gives a widget its size for what it says now, before it is next drawn: in the scale of Frame, one round it that is always
	 * drawn. ForceLayoutPrepass takes the widget's own, and what has been hidden so far may still hold that of a screen without
	 * a size, in which words come out several times too large. What holds it is told when that size is another: Slate compares
	 * the sizes only when it draws, and would by then see the new one on both sides and leave the widget its old place.
	 */
	void MeasureNow(UWidget& Widget, const UWidget& Frame);
	void SetColorIfNew(UTextBlock* Block, const FLinearColor& Color);

	/** IRONVEIL in its own letters (GameIcons.ttf), Size points tall. */
	UTextBlock* MakeWordmark(UWidgetTree* Tree, float Size, const FLinearColor& Color = TextColor);

	/** A teammate's number on a small plate in their colour, the buttons' shape. Size is the plate's; the figure is never under MinTextSize. */
	struct FNumberBadge
	{
		UOverlay* Root = nullptr;
		UImage* Plate = nullptr;
		UTextBlock* Number = nullptr;
	};
	FNumberBadge MakeNumberBadge(UWidgetTree* Tree, float Size);
	/** Number 0 leaves the plate empty. */
	void SetNumberBadge(UImage* Plate, UTextBlock* Number, int32 Value, const FLinearColor& Color);

	UBorder* MakePanel(UWidgetTree* Tree, EPanelStyle Style = EPanelStyle::Card);
	/** Changes the brush of a border that is already on screen; UBorder::SetBrush alone may leave the old one standing there. */
	void SetBorderBrush(UBorder* Border, const FSlateBrush& Brush);
	/** A plain rectangle with no rounding, for bars, lines and full-screen tints. */
	UBorder* MakeFill(UWidgetTree* Tree, const FLinearColor& Color);

	/**
	 * Label plus an optional leading icon (0 for none). Buttons are at least MinWidth wide and ButtonMinHeight tall. A finger finds
	 * one so far over and under its face as well as Reach says, and to either side of it as SideReach does, and it takes up that
	 * much more (UReachButton).
	 */
	UButton* MakeButton(UWidgetTree* Tree, const FText& Label, EButtonStyle Style = EButtonStyle::Secondary, TCHAR Icon = 0, float MinWidth = 300.f, float Reach = 0.f,
		float SideReach = 0.f);
	/** Changes the leading icon of a button MakeButton made with one; a button made without an icon is left as it is. */
	void SetButtonIcon(UButton* Button, TCHAR Icon);
	/** Changes the words of a button MakeButton made. */
	void SetButtonLabel(UButton* Button, const FText& Label);
	/** Draws those words at another size, in points, for a button that carries one sign instead of a word. */
	void SetButtonLabelSize(UButton* Button, float Points);
	/** Makes the whole face of a button MakeButton made at least this tall, where the usual height is too little for what a slip costs. */
	void SetButtonHeight(UButton* Button, float Height);
	/** Sets the icon and words of a button MakeButton made together in its middle, for one that stands beside buttons without an icon. */
	void CentreButtonContent(UButton* Button);
	/** Gives a secondary button a dark face of its own, for one that lies straight on a picture or the scene. */
	void SetButtonGround(UButton* Button, float Opacity);
	/**
	 * Asks for a second tap before a secondary button throws something away: a stray tap only shows the question, in amber,
	 * for a few seconds, and what follows on its heels does not answer it. One of these serves several buttons, and only the
	 * last one tapped is asking.
	 */
	class FSecondTap
	{
	public:
		/** True on the second tap; the first one puts Question on the button. */
		bool IsConfirmed(UButton* Button, const FText& Question);
		/** Takes the question back and puts the button's own words in its place. */
		void Forget();
		/** Lets the question run out; call every frame. */
		void Advance(float DeltaSeconds);

	private:
		TWeakObjectPtr<UButton> Asked;
		FText OwnLabel;
		/** With its ground, where SetButtonGround gave it one. */
		FButtonStyle OwnStyle;
		float SecondsLeft = 0.f;
	};
	/** Switches a primary button MakeButton made on or off: off, its face is gone, so its dark words turn light. */
	void SetPrimaryButtonEnabled(UButton* Button, bool bEnabled);

	/** The glow behind a single line on the HUD: a toast, a line of the kill feed. */
	inline const FVector2D LineShadeReach(70.f, 14.f);
	inline constexpr float LineShadeOpacity = 0.5f;
	/** Content on a flat dark plate: words that must stand crisp over a busy scene. */
	UOverlay* MakeStrip(UWidgetTree* Tree, UWidget* Content, const FMargin& Padding, float Opacity);
	/** Content over a soft dark glow reaching past it on every side: words that must read on sky and on dry grass alike. */
	UOverlay* MakeShaded(UWidgetTree* Tree, UWidget* Content, const FVector2D& Reach, float Opacity);

	UImage* MakeImage(UWidgetTree* Tree, EIronveilUITexture Texture, const FVector2D& Size, const FLinearColor& Tint = FLinearColor::White);

	/**
	 * An item's art, one of two: its picture (IronveilItemPictures) fitted into Box, or the pictogram while there is no
	 * picture. SetItemArt shows the right one of the two.
	 */
	UImage* MakeItemPicture(UWidgetTree* Tree);

	/** The bar beside a scrolling list, and the room between the two. */
	inline constexpr float ScrollBarWidth = 6.f;
	inline constexpr float ScrollBarGap = 8.f;
	/** A slim bar beside a scrolling list, there only when the list holds more than it shows, and no shadow at the list's edges. */
	void StyleScrollBox(UScrollBox* Box);
	void SetItemArt(UImage* Picture, UTextBlock* Glyph, const UItemDefinition* Item, const FVector2D& Box);

	/** A square-ended track and fill. The fill colour is set separately with SetFillColorAndOpacity. */
	void StyleProgressBar(UProgressBar* Bar, const FLinearColor& TrackColor = FLinearColor(1.f, 1.f, 1.f, 0.16f));

	/** Eases a button's scale down while it is held, so presses feel physical. Call every frame. */
	void UpdatePressFeedback(UButton* Button, float DeltaSeconds);

	/** Adds a child to a canvas, auto-sized and positioned relative to its anchor. */
	UCanvasPanelSlot* AddToCanvas(UCanvasPanel* Canvas, UWidget* Child, const FAnchors& Anchors, const FVector2D& Alignment, const FVector2D& Position);

	/** Adds a child stretched over the whole canvas. */
	UCanvasPanelSlot* AddFullScreen(UCanvasPanel* Canvas, UWidget* Child);

	/** A full-screen canvas inside a safe zone, so phone notches and rounded corners never cover what it holds. */
	UCanvasPanel* AddSafeCanvas(UWidgetTree* Tree, UCanvasPanel* Root);
	/** The same for what stands over the sights, in the middle of the screen: a cut-out at one side does not push it off that middle. */
	UCanvasPanel* AddMiddleCanvas(UWidgetTree* Tree, UCanvasPanel* Root);

	/** "4:12": whole minutes and seconds, as the death card and the results show the time survived. */
	FText FormatClock(int32 Seconds);

	/** The smallest a thumb can hit reliably on a phone: every tappable widget is at least this in both axes. */
	inline constexpr float MinTouchTarget = 66.f;
	/** What is pressed in a fight, without a look: 48 dp on the smallest phones, whose screens are 360 dp high. */
	inline constexpr float MatchTouchTarget = 144.f;
	/** Buttons stand a little taller than the touch floor, so their labels never crowd the edge. */
	inline constexpr float ButtonMinHeight = 72.f;
	/** Buttons side by side on the match's own screens, the room between two of them, and how far over and under its face a finger finds one: MatchTouchTarget in all. */
	inline constexpr float StackedButtonHeight = 84.f;
	inline constexpr float StackedButtonGap = 16.f;
	inline constexpr float StackedButtonReach = (MatchTouchTarget - StackedButtonHeight) * 0.5f;
	/** The same for those one under the other: taller faces, with only as much room between two that what a finger has of them meets there. */
	inline constexpr float ColumnButtonHeight = 108.f;
	inline constexpr float ColumnButtonReach = (MatchTouchTarget - ColumnButtonHeight) * 0.5f;
}
