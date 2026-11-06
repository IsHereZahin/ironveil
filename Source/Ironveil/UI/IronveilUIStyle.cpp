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
		case ETextStyle::Caption: return { EIronveilFont::BodySemiBold, 13.f, 140, true };
		case ETextStyle::Body:
		default: return { EIronveilFont::Body, 18.f, 0, false };
		}
	}

	FButtonStyle MakeButtonStyle(IronveilUIStyle::EButtonStyle Style)
	{
		using namespace IronveilUIStyle;

		const bool bPrimary = Style == EButtonStyle::Primary;
		const FLinearColor Normal = bPrimary ? AccentColor : PanelRaisedColor;
		const FLinearColor Hovered = Lighten(Normal, 0.1f);
		const FLinearColor Pressed = bPrimary ? AccentPressedColor : PanelColor;
		const float Edge = bPrimary ? 0.3f : 0.16f;

		FButtonStyle ButtonStyle;
		ButtonStyle.SetNormal(MakeRoundedBrush(Normal, SmallCornerRadius, Lighten(Normal, Edge), 1.5f));
		ButtonStyle.SetHovered(MakeRoundedBrush(Hovered, SmallCornerRadius, Lighten(Hovered, Edge), 1.5f));
		ButtonStyle.SetPressed(MakeRoundedBrush(Pressed, SmallCornerRadius, Lighten(Pressed, Edge), 1.5f));
		ButtonStyle.SetDisabled(MakeRoundedBrush(PanelColor, SmallCornerRadius, Lighten(PanelColor, 0.1f), 1.f));
		ButtonStyle.SetNormalPadding(FMargin(30.f, 14.f));
		ButtonStyle.SetPressedPadding(FMargin(30.f, 15.f, 30.f, 13.f));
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
	switch (Style)
	{
	case EPanelStyle::Raised:
		Panel->SetBrush(MakeRoundedBrush(PanelRaisedColor, SmallCornerRadius, Lighten(PanelRaisedColor, 0.12f), 1.f));
		break;
	case EPanelStyle::Pill:
		Panel->SetBrush(MakeRoundedBrush(PanelColor, 0.f, Lighten(PanelColor, 0.12f), 1.f));
		break;
	case EPanelStyle::Card:
	default:
		Panel->SetBrush(MakeRoundedBrush(PanelColor, CornerRadius, Lighten(PanelColor, 0.12f), 1.f));
		break;
	}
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
		ContentSlot->SetHorizontalAlignment(HAlign_Fill);
		ContentSlot->SetVerticalAlignment(VAlign_Center);
	}
	return Button;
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
