#pragma once

#include "CoreMinimal.h"
#include "Widgets/Layout/Anchors.h"

class UBorder;
class UButton;
class UCanvasPanel;
class UCanvasPanelSlot;
class UTextBlock;
class UWidget;
class UWidgetTree;

/**
 * Builders for the code-constructed default widget layouts. Keeps styling in one place until a designer replaces
 * the layouts with Widget Blueprints (or CommonUI styles).
 */
namespace IronveilUIStyle
{
	inline const FLinearColor TextColor(0.95f, 0.95f, 0.95f);
	inline const FLinearColor MutedTextColor(0.7f, 0.72f, 0.75f);
	inline const FLinearColor AccentColor(0.95f, 0.75f, 0.2f);
	inline const FLinearColor DangerColor(0.9f, 0.2f, 0.15f);
	inline const FLinearColor PanelColor(0.02f, 0.025f, 0.03f, 0.82f);

	UTextBlock* MakeText(UWidgetTree* Tree, const FText& Text, int32 FontSize, const FLinearColor& Color = TextColor, bool bBold = false);
	UButton* MakeButton(UWidgetTree* Tree, const FText& Label);
	UBorder* MakePanel(UWidgetTree* Tree, const FLinearColor& Color = PanelColor);

	/** Adds a child to a canvas, auto-sized and positioned relative to its anchor. */
	UCanvasPanelSlot* AddToCanvas(UCanvasPanel* Canvas, UWidget* Child, const FAnchors& Anchors, const FVector2D& Alignment, const FVector2D& Position);

	/** Adds a child stretched over the whole canvas. */
	UCanvasPanelSlot* AddFullScreen(UCanvasPanel* Canvas, UWidget* Child);
}
