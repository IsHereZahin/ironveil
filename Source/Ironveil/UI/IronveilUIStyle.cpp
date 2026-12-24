#include "UI/IronveilUIStyle.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/SafeZone.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "Styling/SlateTypes.h"

namespace
{
	struct FTextStyleSpec
	{
		EIronveilFont Font;
		float Size;
		/** In thousandths of an em. */
		int32 LetterSpacing;
	};

	FTextStyleSpec GetSpec(IronveilUIStyle::ETextStyle Style)
	{
		using IronveilUIStyle::ETextStyle;
		switch (Style)
		{
		case ETextStyle::Hero: return { EIronveilFont::FiguresSemiBold, 112.f, 0 };
		case ETextStyle::Display: return { EIronveilFont::BodySemiBold, 54.f, -10 };
		case ETextStyle::Title: return { EIronveilFont::BodySemiBold, 32.f, 0 };
		case ETextStyle::Heading: return { EIronveilFont::BodySemiBold, 22.f, 0 };
		case ETextStyle::Number: return { EIronveilFont::FiguresSemiBold, 46.f, 0 };
		case ETextStyle::NumberSmall: return { EIronveilFont::FiguresSemiBold, 23.f, 0 };
		case ETextStyle::Button: return { EIronveilFont::BodySemiBold, 19.f, 0 };
		case ETextStyle::Label: return { EIronveilFont::BodyMedium, 19.f, 0 };
		case ETextStyle::Caption: return { EIronveilFont::NarrowMedium, 18.f, 10 };
		case ETextStyle::Body:
		default: return { EIronveilFont::Body, 19.f, 0 };
		}
	}

	/** Fine enough to vanish on dark ground, and all that separates a white stroke from a white wall. */
	const FLinearColor HudEdgeColor(0.003f, 0.0036f, 0.0036f, 0.55f);

	/** A press is fully down, or back up, in about 80 ms. */
	constexpr float PressSpeed = 38.f;

	/** Room between a button's face and its label; MakeButton subtracts the vertical part to reach ButtonMinHeight. */
	const FMargin ButtonPadding(30.f, 14.f);

	FButtonStyle MakeButtonStyle(IronveilUIStyle::EButtonStyle Style)
	{
		using namespace IronveilUIStyle;

		const bool bPrimary = Style == EButtonStyle::Primary;

		// Flat faces; a touch screen has no hover, so hovered keeps the normal face and only a press answers.
		FButtonStyle ButtonStyle;
		const FSlateBrush Face = bPrimary ? MakeRoundedBrush(AccentColor, CornerRadius) : MakeFrameBrush(FLinearColor(1.f, 1.f, 1.f, 0.34f));
		ButtonStyle.SetNormal(Face);
		ButtonStyle.SetHovered(Face);
		ButtonStyle.SetPressed(bPrimary ? MakeRoundedBrush(AccentPressedColor, CornerRadius)
			: MakeFrameBrush(FLinearColor(1.f, 1.f, 1.f, 0.9f)));
		ButtonStyle.SetDisabled(MakeFrameBrush(FLinearColor(1.f, 1.f, 1.f, bPrimary ? 0.34f : 0.12f)));
		ButtonStyle.SetNormalPadding(ButtonPadding);
		// Pressed, the label drops by one unit; the total padding stays the same, so the button keeps its size.
		ButtonStyle.SetPressedPadding(FMargin(ButtonPadding.Left, ButtonPadding.Top + 1.f, ButtonPadding.Right, ButtonPadding.Bottom - 1.f));
		return ButtonStyle;
	}
}

FSlateBrush IronveilUIStyle::MakeRoundedBrush(const FLinearColor& Fill, float Radius, const FLinearColor& Outline, float OutlineWidth)
{
	// No pills or soft cards: every layout gets nearly square corners from here.
	const float Corner = Radius > 0.f ? FMath::Min(Radius, CornerRadius) : SmallCornerRadius;
	FSlateBrush Brush = FSlateRoundedBoxBrush(Fill, Corner, Outline, OutlineWidth);
	// Otherwise the outline keeps its own opacity and stays visible while the widget fades out.
	Brush.OutlineSettings.bUseBrushTransparency = true;
	return Brush;
}

FSlateBrush IronveilUIStyle::MakeFrameBrush(const FLinearColor& Tint)
{
	FSlateBrush Brush;
	Brush.SetResourceObject(UIronveilUIResources::GetTexture(EIronveilUITexture::Frame));
	Brush.ImageSize = FVector2D(64.f);
	Brush.DrawAs = ESlateBrushDrawType::Box;
	Brush.Margin = FMargin(0.25f);
	Brush.TintColor = FSlateColor(Tint);
	return Brush;
}

FLinearColor IronveilUIStyle::Lighten(const FLinearColor& Fill, float Amount)
{
	return FLinearColor::LerpUsingHSV(Fill, FLinearColor::White, Amount).CopyWithNewOpacity(Fill.A);
}

FSlateFontInfo IronveilUIStyle::GetFont(ETextStyle Style)
{
	const FTextStyleSpec Spec = GetSpec(Style);
	FSlateFontInfo Font = UIronveilUIResources::GetFont(Spec.Font, Spec.Size);
	Font.LetterSpacing = Spec.LetterSpacing;
	return Font;
}

UTextBlock* IronveilUIStyle::MakeText(UWidgetTree* Tree, const FText& Text, ETextStyle Style, const FLinearColor& Color)
{
	UTextBlock* TextBlock = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	TextBlock->SetText(Text);
	TextBlock->SetFont(GetFont(Style));
	TextBlock->SetColorAndOpacity(FSlateColor(Color));
	TextBlock->SetShadowOffset(FVector2D(0.f, 1.5f));
	TextBlock->SetShadowColorAndOpacity(ShadowColor);
	return TextBlock;
}

UTextBlock* IronveilUIStyle::MakeIcon(UWidgetTree* Tree, TCHAR Glyph, float Size, const FLinearColor& Color)
{
	UTextBlock* Icon = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	Icon->SetText(UIronveilUIResources::GetIconText(Glyph));
	Icon->SetFont(UIronveilUIResources::GetFont(EIronveilFont::Icon, Size));
	Icon->SetColorAndOpacity(FSlateColor(Color));
	Icon->SetJustification(ETextJustify::Center);
	Icon->SetShadowOffset(FVector2D(0.f, 1.5f));
	Icon->SetShadowColorAndOpacity(ShadowColor);
	return Icon;
}

void IronveilUIStyle::ApplyHudEdge(UTextBlock* Text)
{
	FSlateFontInfo Font = Text->GetFont();
	Font.OutlineSettings.OutlineSize = 1;
	Font.OutlineSettings.OutlineColor = HudEdgeColor;
	Text->SetFont(Font);
	Text->SetShadowOffset(FVector2D(0.f, 2.f));
	Text->SetShadowColorAndOpacity(ShadowColor);
}

UTextBlock* IronveilUIStyle::MakeHudText(UWidgetTree* Tree, const FText& Text, ETextStyle Style, const FLinearColor& Color)
{
	UTextBlock* TextBlock = MakeText(Tree, Text, Style, Color);
	ApplyHudEdge(TextBlock);
	return TextBlock;
}

UTextBlock* IronveilUIStyle::MakeHudIcon(UWidgetTree* Tree, TCHAR Glyph, float Size, const FLinearColor& Color)
{
	UTextBlock* Icon = MakeIcon(Tree, Glyph, Size, Color);
	ApplyHudEdge(Icon);
	return Icon;
}

void IronveilUIStyle::SetTextIfNew(UTextBlock* Block, const FText& Text)
{
	if (Block && !Block->GetText().ToString().Equals(Text.ToString(), ESearchCase::CaseSensitive))
	{
		Block->SetText(Text);
	}
}

void IronveilUIStyle::SetColorIfNew(UTextBlock* Block, const FLinearColor& Color)
{
	if (Block && Block->GetColorAndOpacity().GetSpecifiedColor() != Color)
	{
		Block->SetColorAndOpacity(FSlateColor(Color));
	}
}

UTextBlock* IronveilUIStyle::MakeWordmark(UWidgetTree* Tree, float Size, const FLinearColor& Color)
{
	UTextBlock* Mark = MakeIcon(Tree, 0, Size, Color);
	Mark->SetText(FText::AsCultureInvariant(FString(IronveilIcons::Wordmark)));
	return Mark;
}

UOverlay* IronveilUIStyle::MakeShaded(UWidgetTree* Tree, UWidget* Content, const FVector2D& Reach, float Opacity)
{
	UOverlay* Layers = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	// The shade reaches past the words on every side without taking part in their size.
	UImage* Shade = MakeImage(Tree, EIronveilUITexture::Glow, FVector2D(1.f), FLinearColor(0.f, 0.f, 0.f, Opacity));
	// It lies under words, never in a finger's way.
	Shade->SetVisibility(ESlateVisibility::HitTestInvisible);
	UOverlaySlot* ShadeSlot = Layers->AddChildToOverlay(Shade);
	ShadeSlot->SetHorizontalAlignment(HAlign_Fill);
	ShadeSlot->SetVerticalAlignment(VAlign_Fill);
	ShadeSlot->SetPadding(FMargin(-Reach.X, -Reach.Y));
	UOverlaySlot* ContentSlot = Layers->AddChildToOverlay(Content);
	ContentSlot->SetHorizontalAlignment(HAlign_Center);
	ContentSlot->SetVerticalAlignment(VAlign_Center);
	return Layers;
}

UBorder* IronveilUIStyle::MakePanel(UWidgetTree* Tree, EPanelStyle Style)
{
	UBorder* Panel = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
	const FLinearColor Fill = Style == EPanelStyle::Raised ? PanelRaisedColor : PanelColor;
	Panel->SetBrush(MakeRoundedBrush(Fill, CornerRadius, Lighten(Fill, 0.1f), 1.f));
	Panel->SetPadding(FMargin(0.f));
	return Panel;
}

UBorder* IronveilUIStyle::MakeFill(UWidgetTree* Tree, const FLinearColor& Color)
{
	UBorder* Fill = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Fill->SetBrushColor(Color);
	Fill->SetPadding(FMargin(0.f));
	return Fill;
}

UButton* IronveilUIStyle::MakeButton(UWidgetTree* Tree, const FText& Label, EButtonStyle Style, TCHAR Icon, float MinWidth)
{
	UButton* Button = Tree->ConstructWidget<UButton>(UButton::StaticClass());
	Button->SetStyle(MakeButtonStyle(Style));
	Button->SetRenderTransformPivot(FVector2D(0.5f));

	const FLinearColor ContentColor = Style == EButtonStyle::Primary ? OnAccentColor : TextColor;

	USizeBox* Size = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	Size->SetMinDesiredWidth(MinWidth);
	// The floor is for the whole face a thumb hits, padding included.
	Size->SetMinDesiredHeight(ButtonMinHeight - ButtonPadding.GetTotalSpaceAlong<Orient_Vertical>());
	UHorizontalBox* Row = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Size->AddChild(Row);

	if (Icon != 0)
	{
		UHorizontalBoxSlot* IconSlot = Row->AddChildToHorizontalBox(MakeIcon(Tree, Icon, 26.f, ContentColor));
		IconSlot->SetVerticalAlignment(VAlign_Center);
		IconSlot->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
	}
	UTextBlock* LabelText = MakeText(Tree, Label, ETextStyle::Button, ContentColor);
	if (Style == EButtonStyle::Primary)
	{
		LabelText->SetShadowColorAndOpacity(FLinearColor::Transparent);
	}
	// A label alone sits in the middle; beside an icon it starts at the icon, so a stack of buttons lines up.
	LabelText->SetJustification(Icon != 0 ? ETextJustify::Left : ETextJustify::Center);
	UHorizontalBoxSlot* LabelSlot = Row->AddChildToHorizontalBox(LabelText);
	LabelSlot->SetVerticalAlignment(VAlign_Center);
	LabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	if (UButtonSlot* ContentSlot = Cast<UButtonSlot>(Button->AddChild(Size)))
	{
		// The slot's default (4,2) would add to the style's padding and make every button 4 units taller than the floor.
		ContentSlot->SetPadding(FMargin(0.f));
		ContentSlot->SetHorizontalAlignment(HAlign_Fill);
		ContentSlot->SetVerticalAlignment(VAlign_Center);
	}
	return Button;
}

void IronveilUIStyle::SetButtonIcon(UButton* Button, TCHAR Icon)
{
	const USizeBox* Size = Button ? Cast<USizeBox>(Button->GetContent()) : nullptr;
	const UHorizontalBox* Row = Size ? Cast<UHorizontalBox>(Size->GetContent()) : nullptr;
	// MakeButton puts the icon before the label; a button made without one has the label alone.
	UTextBlock* IconText = Row && Row->GetChildrenCount() > 1 ? Cast<UTextBlock>(Row->GetChildAt(0)) : nullptr;
	if (IconText)
	{
		IconText->SetText(UIronveilUIResources::GetIconText(Icon));
	}
}

void IronveilUIStyle::SetButtonLabel(UButton* Button, const FText& Label)
{
	const USizeBox* Size = Button ? Cast<USizeBox>(Button->GetContent()) : nullptr;
	const UHorizontalBox* Row = Size ? Cast<UHorizontalBox>(Size->GetContent()) : nullptr;
	// The label is the last part, with or without an icon before it.
	if (UTextBlock* LabelText = Row && Row->GetChildrenCount() > 0 ? Cast<UTextBlock>(Row->GetChildAt(Row->GetChildrenCount() - 1)) : nullptr)
	{
		SetTextIfNew(LabelText, Label);
	}
}

void IronveilUIStyle::CentreButtonContent(UButton* Button)
{
	const USizeBox* Size = Button ? Cast<USizeBox>(Button->GetContent()) : nullptr;
	const UHorizontalBox* Row = Size ? Cast<UHorizontalBox>(Size->GetContent()) : nullptr;
	if (!Row || Row->GetChildrenCount() == 0)
	{
		return;
	}
	if (USizeBoxSlot* RowSlot = Cast<USizeBoxSlot>(Row->Slot))
	{
		RowSlot->SetHorizontalAlignment(HAlign_Center);
	}
	if (UHorizontalBoxSlot* LabelSlot = Cast<UHorizontalBoxSlot>(Row->GetChildAt(Row->GetChildrenCount() - 1)->Slot))
	{
		LabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
	}
}

void IronveilUIStyle::SetPrimaryButtonEnabled(UButton* Button, bool bEnabled)
{
	if (!Button || Button->GetIsEnabled() == bEnabled)
	{
		return;
	}
	Button->SetIsEnabled(bEnabled);
	const USizeBox* Size = Cast<USizeBox>(Button->GetContent());
	if (const UHorizontalBox* Row = Size ? Cast<UHorizontalBox>(Size->GetContent()) : nullptr)
	{
		for (UWidget* Part : Row->GetAllChildren())
		{
			SetColorIfNew(Cast<UTextBlock>(Part), bEnabled ? OnAccentColor : TextColor);
		}
	}
}

UImage* IronveilUIStyle::MakeImage(UWidgetTree* Tree, EIronveilUITexture Texture, const FVector2D& Size, const FLinearColor& Tint)
{
	UImage* Image = Tree->ConstructWidget<UImage>(UImage::StaticClass());
	FSlateBrush Brush;
	Brush.SetResourceObject(UIronveilUIResources::GetTexture(Texture));
	Brush.ImageSize = Size;
	Image->SetBrush(Brush);
	Image->SetColorAndOpacity(Tint);
	Image->SetRenderTransformPivot(FVector2D(0.5f));
	return Image;
}

UImage* IronveilUIStyle::MakeItemPicture(UWidgetTree* Tree)
{
	UImage* Picture = Tree->ConstructWidget<UImage>(UImage::StaticClass());
	Picture->SetVisibility(ESlateVisibility::Collapsed);
	return Picture;
}

void IronveilUIStyle::StyleScrollBox(UScrollBox* Box)
{
	const FSlateBrush Thumb = MakeRoundedBrush(FaintTextColor, SmallCornerRadius);
	const FSlateNoResource None;
	FScrollBarStyle BarStyle;
	BarStyle.SetNormalThumbImage(Thumb).SetHoveredThumbImage(Thumb).SetDraggedThumbImage(MakeRoundedBrush(TextColor, SmallCornerRadius))
		.SetVerticalBackgroundImage(None).SetVerticalTopSlotImage(None).SetVerticalBottomSlotImage(None)
		.SetHorizontalBackgroundImage(None).SetHorizontalTopSlotImage(None).SetHorizontalBottomSlotImage(None);
	Box->SetWidgetBarStyle(BarStyle);
	Box->SetScrollbarThickness(FVector2D(4.f, 4.f));
	Box->SetScrollbarPadding(FMargin(8.f, 0.f, 0.f, 0.f));
	Box->SetAlwaysShowScrollbar(false);
}

void IronveilUIStyle::SetItemArt(UImage* Picture, UTextBlock* Glyph, const UItemDefinition* Item, const FVector2D& Box)
{
	UTexture2D* Texture = Item ? UIronveilUIResources::GetItemPicture(*Item) : nullptr;
	if (Picture)
	{
		// Lists call this every frame: the brush is only made when another picture comes.
		if (Texture && Picture->GetBrush().GetResourceObject() != Texture)
		{
			// The size it was made at: in the editor a texture still being built says 32 by 32.
			const FIntPoint Made = Texture->GetImportedSize();
			const FVector2D Size(FMath::Max(Made.X, 1), FMath::Max(Made.Y, 1));
			FSlateBrush Brush;
			Brush.SetResourceObject(Texture);
			Brush.ImageSize = Size * FMath::Min(Box.X / Size.X, Box.Y / Size.Y);
			Picture->SetBrush(Brush);
		}
		Picture->SetVisibility(Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (Glyph)
	{
		Glyph->SetVisibility(Texture ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void IronveilUIStyle::StyleProgressBar(UProgressBar* Bar, const FLinearColor& TrackColor)
{
	if (!Bar)
	{
		return;
	}

	FProgressBarStyle BarStyle;
	// Plain fills: a bar this thin has no room for corners, and a plain fill is the cheapest thing to draw.
	BarStyle.SetBackgroundImage(FSlateColorBrush(TrackColor));
	// White fill, tinted by the bar's fill colour.
	BarStyle.SetFillImage(FSlateColorBrush(FLinearColor::White));
	BarStyle.SetMarqueeImage(FSlateColorBrush(FLinearColor::White));
	Bar->SetWidgetStyle(BarStyle);
}

void IronveilUIStyle::UpdatePressFeedback(UButton* Button, float DeltaSeconds)
{
	if (!Button)
	{
		return;
	}
	const float Target = Button->IsPressed() ? 0.94f : 1.f;
	const float Current = Button->GetRenderTransform().Scale.X;
	if (!FMath::IsNearlyEqual(Current, Target, 0.001f))
	{
		Button->SetRenderScale(FVector2D(FMath::FInterpTo(Current, Target, DeltaSeconds, PressSpeed)));
	}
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

UCanvasPanel* IronveilUIStyle::AddSafeCanvas(UWidgetTree* Tree, UCanvasPanel* Root)
{
	USafeZone* SafeZone = Tree->ConstructWidget<USafeZone>(USafeZone::StaticClass());
	AddFullScreen(Root, SafeZone);
	UCanvasPanel* Content = Tree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
	SafeZone->AddChild(Content);
	return Content;
}

FText IronveilUIStyle::FormatClock(int32 Seconds)
{
	const int32 Clamped = FMath::Max(Seconds, 0);
	return FText::FromString(FString::Printf(TEXT("%d:%02d"), Clamped / 60, Clamped % 60));
}
