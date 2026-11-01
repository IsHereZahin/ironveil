#include "UI/IronveilUIStyle.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Styling/CoreStyle.h"

UTextBlock* IronveilUIStyle::MakeText(UWidgetTree* Tree, const FText& Text, int32 FontSize, const FLinearColor& Color, bool bBold)
{
	UTextBlock* TextBlock = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	TextBlock->SetText(Text);
	TextBlock->SetFont(FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", FontSize));
	TextBlock->SetColorAndOpacity(FSlateColor(Color));
	TextBlock->SetShadowOffset(FVector2D(1.f, 1.f));
	TextBlock->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.6f));
	return TextBlock;
}

UButton* IronveilUIStyle::MakeButton(UWidgetTree* Tree, const FText& Label)
{
	UButton* Button = Tree->ConstructWidget<UButton>(UButton::StaticClass());
	Button->SetBackgroundColor(FLinearColor(0.16f, 0.17f, 0.19f, 1.f));

	UTextBlock* LabelText = MakeText(Tree, Label, 18, TextColor, /*bBold*/ true);
	LabelText->SetJustification(ETextJustify::Center);
	if (UButtonSlot* LabelSlot = Cast<UButtonSlot>(Button->AddChild(LabelText)))
	{
		LabelSlot->SetPadding(FMargin(28.f, 10.f));
	}
	return Button;
}

UBorder* IronveilUIStyle::MakePanel(UWidgetTree* Tree, const FLinearColor& Color)
{
	UBorder* Panel = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Panel->SetBrushColor(Color);
	Panel->SetPadding(FMargin(0.f));
	return Panel;
}

UCanvasPanelSlot* IronveilUIStyle::AddToCanvas(UCanvasPanel* Canvas, UWidget* Child, const FAnchors& Anchors, const FVector2D& Alignment, const FVector2D& Position)
{
	UCanvasPanelSlot* CanvasSlot = Canvas->AddChildToCanvas(Child);
	CanvasSlot->SetAnchors(Anchors);
	CanvasSlot->SetAlignment(Alignment);
	CanvasSlot->SetAutoSize(true);
	CanvasSlot->SetPosition(Position);
	return CanvasSlot;
}

UCanvasPanelSlot* IronveilUIStyle::AddFullScreen(UCanvasPanel* Canvas, UWidget* Child)
{
	UCanvasPanelSlot* CanvasSlot = Canvas->AddChildToCanvas(Child);
	CanvasSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
	CanvasSlot->SetOffsets(FMargin(0.f));
	return CanvasSlot;
}
