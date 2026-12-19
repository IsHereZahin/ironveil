#include "UI/IronveilUIStyle.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/SafeZone.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "Styling/SlateTypes.h"

namespace
{
	/** A nine-slice brush from one of the generated glass textures: corners stay crisp, the middle stretches. */
	FSlateBrush MakeGlassBrush(EIronveilUITexture Texture)
	{
		FSlateBrush Brush;
		Brush.SetResourceObject(UIronveilUIResources::GetTexture(Texture));
		Brush.ImageSize = FVector2D(64.f);
		Brush.DrawAs = ESlateBrushDrawType::Box;
		Brush.Margin = FMargin(0.25f);
		return Brush;
	}

	struct FTextStyleSpec
	{
		EIronveilFont Font;
		float Size;
		int32 LetterSpacing;
		bool bUpperCase;
	};

	FTextStyleSpec GetSpec(IronveilUIStyle::ETextStyle Style)
	{
		using IronveilUIStyle::ETextStyle;
		switch (Style)
		{
		case ETextStyle::Hero: return { EIronveilFont::DisplayBold, 96.f, 260, true };
		case ETextStyle::Display: return { EIronveilFont::DisplayBold, 66.f, 120, true };
		case ETextStyle::Title: return { EIronveilFont::DisplayBold, 40.f, 80, true };
		case ETextStyle::Heading: return { EIronveilFont::DisplaySemiBold, 26.f, 60, true };
		case ETextStyle::Number: return { EIronveilFont::DisplayBold, 46.f, 0, false };
		case ETextStyle::NumberSmall: return { EIronveilFont::DisplaySemiBold, 24.f, 0, false };
		case ETextStyle::Button: return { EIronveilFont::DisplayBold, 22.f, 100, true };
		case ETextStyle::Label: return { EIronveilFont::BodyMedium, 16.f, 0, false };
		case ETextStyle::Caption: return { EIronveilFont::BodySemiBold, IronveilUIStyle::MinTextSize, 140, true };
		case ETextStyle::Body:
		default: return { EIronveilFont::Body, 18.f, 0, false };
		}
	}

	/** Room between a button's face and its label; MakeButton subtracts the vertical part to reach ButtonMinHeight. */
	const FMargin ButtonPadding(30.f, 14.f);

	FButtonStyle MakeButtonStyle(IronveilUIStyle::EButtonStyle Style)
	{
		using namespace IronveilUIStyle;

		const bool bPrimary = Style == EButtonStyle::Primary;

		// Lit glass faces with cut corners; a touch screen has no hover, so hovered keeps the normal face.
		FButtonStyle ButtonStyle;
		const FSlateBrush Face = MakeGlassBrush(bPrimary ? EIronveilUITexture::ButtonPrimary : EIronveilUITexture::ButtonSecondary);
		ButtonStyle.SetNormal(Face);
		ButtonStyle.SetHovered(Face);
		ButtonStyle.SetPressed(MakeGlassBrush(bPrimary ? EIronveilUITexture::ButtonPrimaryPressed : EIronveilUITexture::ButtonSecondaryPressed));
		ButtonStyle.SetDisabled(MakeRoundedBrush(PanelColor, SmallCornerRadius, Lighten(PanelColor, 0.1f), 1.f));
		ButtonStyle.SetNormalPadding(ButtonPadding);
		// Pressed, the label drops by one unit; the total padding stays the same, so the button keeps its size.
		ButtonStyle.SetPressedPadding(FMargin(ButtonPadding.Left, ButtonPadding.Top + 1.f, ButtonPadding.Right, ButtonPadding.Bottom - 1.f));
		return ButtonStyle;
	}
}

FSlateBrush IronveilUIStyle::MakeRoundedBrush(const FLinearColor& Fill, float Radius, const FLinearColor& Outline, float OutlineWidth)
{
	// The tactical look has no pills or soft cards, so every layout gets square corners from here.
	const float Corner = Radius > 0.f ? FMath::Min(Radius, CornerRadius) : SmallCornerRadius;
	FSlateBrush Brush = FSlateRoundedBoxBrush(Fill, Corner, Outline, OutlineWidth);
	// Otherwise the outline keeps its own opacity and stays visible while the widget fades out.
	Brush.OutlineSettings.bUseBrushTransparency = true;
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
	if (GetSpec(Style).bUpperCase)
	{
		TextBlock->SetTextTransformPolicy(ETextTransformPolicy::ToUpper);
	}

	// A soft drop shadow keeps text readable over the 3D scene.
	const bool bLarge = Style == ETextStyle::Hero || Style == ETextStyle::Display || Style == ETextStyle::Title || Style == ETextStyle::Number;
	TextBlock->SetShadowOffset(bLarge ? FVector2D(0.f, 3.f) : FVector2D(0.f, 1.5f));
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

UBorder* IronveilUIStyle::MakePanel(UWidgetTree* Tree, EPanelStyle Style)
{
	UBorder* Panel = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
	// Top-lit glass with cut corners rather than flat fills: the depth a premium HUD has, from one texture.
	Panel->SetBrush(MakeGlassBrush(Style == EPanelStyle::Raised ? EIronveilUITexture::PanelGlassRaised : EIronveilUITexture::PanelGlass));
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

void IronveilUIStyle::StyleProgressBar(UProgressBar* Bar, const FLinearColor& TrackColor)
{
	if (!Bar)
	{
		return;
	}

	FProgressBarStyle BarStyle;
	BarStyle.SetBackgroundImage(MakeRoundedBrush(TrackColor, 4.f, Lighten(TrackColor, 0.1f), TrackColor.A > 0.f ? 1.f : 0.f));
	// White fill, tinted by the bar's fill colour.
	BarStyle.SetFillImage(MakeRoundedBrush(FLinearColor::White, 4.f));
	BarStyle.SetMarqueeImage(MakeRoundedBrush(FLinearColor::White, 4.f));
	Bar->SetWidgetStyle(BarStyle);
}

void IronveilUIStyle::UpdatePressFeedback(UButton* Button, float DeltaSeconds)
{
	if (!Button)
	{
		return;
	}
	const float Target = Button->IsPressed() ? 0.95f : 1.f;
	const float Current = Button->GetRenderTransform().Scale.X;
	if (!FMath::IsNearlyEqual(Current, Target, 0.001f))
	{
		Button->SetRenderScale(FVector2D(FMath::FInterpTo(Current, Target, DeltaSeconds, 30.f)));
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
