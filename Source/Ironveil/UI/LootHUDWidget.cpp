#include "UI/LootHUDWidget.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Items/ItemPickup.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"

#define LOCTEXT_NAMESPACE "IronveilLootHUD"

namespace
{
	constexpr float LabelLift = 34.f;
	constexpr float NearbyRowWidth = 360.f;
	constexpr float NearbyRowHeight = 52.f;
	constexpr float ToastSeconds = 2.6f;
	constexpr float ToastFadeSeconds = 0.5f;
	constexpr int32 MaxToasts = 4;
}

void ULootHUDWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildLayout();
}

void ULootHUDWidget::BuildLayout()
{
	using namespace IronveilUIStyle;
	Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
	WidgetTree->RootWidget = Root;
	// Only the list's rows take touches; drags anywhere else still turn the view.
	Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	// Labels over the items: a dark tag with a coloured edge, the name over a small detail line.
	for (int32 Index = 0; Index < MaxLabels; ++Index)
	{
		FLabelWidgets& Label = Labels.AddDefaulted_GetRef();
		UBorder* Panel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Panel->SetBrush(MakeRoundedBrush(FLinearColor(0.02f, 0.025f, 0.025f, 0.72f), SmallCornerRadius));
		Panel->SetPadding(FMargin(0.f, 0.f, 9.f, 0.f));
		UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UBorder* Bar = MakeFill(WidgetTree, AccentColor);
		USizeBox* BarBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		BarBox->SetWidthOverride(3.f);
		BarBox->SetContent(Bar);
		UHorizontalBoxSlot* BarSlot = Line->AddChildToHorizontalBox(BarBox);
		BarSlot->SetVerticalAlignment(VAlign_Fill);
		BarSlot->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
		UVerticalBox* Texts = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		UTextBlock* Name = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, TextColor);
		UTextBlock* Detail = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
		Texts->AddChildToVerticalBox(Name)->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
		Texts->AddChildToVerticalBox(Detail)->SetPadding(FMargin(0.f, 0.f, 0.f, 4.f));
		Line->AddChildToHorizontalBox(Texts)->SetVerticalAlignment(VAlign_Center);
		Panel->SetContent(Line);
		Panel->SetVisibility(ESlateVisibility::Collapsed);
		UCanvasPanelSlot* LabelSlot = Root->AddChildToCanvas(Panel);
		LabelSlot->SetAutoSize(true);
		LabelSlot->SetAlignment(FVector2D(0.5f, 1.f));
		Label.Panel = Panel;
		Label.Slot = LabelSlot;
		Label.Bar = Bar;
		Label.Name = Name;
		Label.Detail = Detail;
	}

	// What is within reach, to take by hand: right of centre, clear of the fire buttons.
	RowBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UTextBlock* Header = MakeText(WidgetTree, LOCTEXT("Nearby", "Nearby"), ETextStyle::Caption, MutedTextColor);
	RowBox->AddChildToVerticalBox(Header)->SetPadding(FMargin(2.f, 0.f, 0.f, 4.f));
	for (int32 Index = 0; Index < MaxRows; ++Index)
	{
		FRowWidgets& Row = Rows.AddDefaulted_GetRef();
		UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
		FButtonStyle Style;
		Style.Normal = MakeRoundedBrush(FLinearColor(0.02f, 0.025f, 0.025f, 0.78f), SmallCornerRadius);
		Style.Hovered = MakeRoundedBrush(FLinearColor(0.05f, 0.055f, 0.055f, 0.85f), SmallCornerRadius);
		Style.Pressed = MakeRoundedBrush(FLinearColor(0.1f, 0.09f, 0.06f, 0.9f), SmallCornerRadius);
		Style.NormalPadding = FMargin(0.f);
		Style.PressedPadding = FMargin(0.f);
		Button->SetStyle(Style);
		UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UBorder* Bar = MakeFill(WidgetTree, AccentColor);
		USizeBox* BarBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		BarBox->SetWidthOverride(3.f);
		BarBox->SetContent(Bar);
		Line->AddChildToHorizontalBox(BarBox)->SetVerticalAlignment(VAlign_Fill);
		UTextBlock* Glyph = MakeIcon(WidgetTree, IronveilIcons::PickUp, 22.f, TextColor);
		USizeBox* GlyphBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		GlyphBox->SetWidthOverride(44.f);
		GlyphBox->SetContent(Glyph);
		Glyph->SetJustification(ETextJustify::Center);
		Line->AddChildToHorizontalBox(GlyphBox)->SetVerticalAlignment(VAlign_Center);
		UVerticalBox* Texts = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		UTextBlock* Name = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, TextColor);
		UTextBlock* Detail = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
		Texts->AddChildToVerticalBox(Name);
		Texts->AddChildToVerticalBox(Detail);
		// Long names and details stop short of the Take, never under it.
		Texts->SetClipping(EWidgetClipping::ClipToBounds);
		UHorizontalBoxSlot* TextSlot = Line->AddChildToHorizontalBox(Texts);
		TextSlot->SetVerticalAlignment(VAlign_Center);
		TextSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		UTextBlock* Action = MakeText(WidgetTree, LOCTEXT("Take", "Take"), ETextStyle::Caption, AccentColor);
		UHorizontalBoxSlot* ActionSlot = Line->AddChildToHorizontalBox(Action);
		ActionSlot->SetVerticalAlignment(VAlign_Center);
		ActionSlot->SetPadding(FMargin(8.f, 0.f, 12.f, 0.f));
		USizeBox* Sized = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Sized->SetWidthOverride(NearbyRowWidth);
		Sized->SetHeightOverride(NearbyRowHeight);
		Sized->SetContent(Line);
		Button->SetContent(Sized);
		switch (Index)
		{
		case 0: Button->OnClicked.AddDynamic(this, &ThisClass::HandleRow0); break;
		case 1: Button->OnClicked.AddDynamic(this, &ThisClass::HandleRow1); break;
		case 2: Button->OnClicked.AddDynamic(this, &ThisClass::HandleRow2); break;
		case 3: Button->OnClicked.AddDynamic(this, &ThisClass::HandleRow3); break;
		default: Button->OnClicked.AddDynamic(this, &ThisClass::HandleRow4); break;
		}
		Button->SetVisibility(ESlateVisibility::Collapsed);
		RowBox->AddChildToVerticalBox(Button)->SetPadding(FMargin(0.f, 0.f, 0.f, 4.f));
		Row.Button = Button;
		Row.Bar = Bar;
		Row.Glyph = Glyph;
		Row.Name = Name;
		Row.Detail = Detail;
		Row.Action = Action;
	}
	RowPickups.SetNum(MaxRows);
	RowBox->SetVisibility(ESlateVisibility::Collapsed);
	RowBoxSlot = Root->AddChildToCanvas(RowBox);
	RowBoxSlot->SetAutoSize(true);
	RowBoxSlot->SetAnchors(FAnchors(0.66f, 0.28f));
	RowBoxSlot->SetAlignment(FVector2D(0.f, 0.f));

	// Toasts on the left, above the movement stick.
	ToastBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	ToastBox->SetVisibility(ESlateVisibility::HitTestInvisible);
	UCanvasPanelSlot* ToastSlot = Root->AddChildToCanvas(ToastBox);
	ToastSlot->SetAutoSize(true);
	ToastSlot->SetAnchors(FAnchors(0.03f, 0.36f));
	ToastSlot->SetAlignment(FVector2D(0.f, 0.f));
}

void ULootHUDWidget::Refresh(const FLootHUDView& View, float DeltaSeconds)
{
	if (bTouchLayout != View.bTouch && RowBoxSlot)
	{
		bTouchLayout = View.bTouch;
		// On a phone the list sits higher, between the minimap and the fire buttons.
		RowBoxSlot->SetAnchors(FAnchors(bTouchLayout ? 0.6f : 0.64f, bTouchLayout ? 0.2f : 0.42f));
	}
	UpdateLabels(View);
	UpdateRows(View);
	UpdateToasts(DeltaSeconds);
}

void ULootHUDWidget::UpdateLabels(const FLootHUDView& View)
{
	using namespace IronveilUIStyle;
	APlayerController* Player = GetOwningPlayer();
	TArray<FBox2D> Placed;
	for (int32 Index = 0; Index < Labels.Num(); ++Index)
	{
		FLabelWidgets& Label = Labels[Index];
		UBorder* Panel = Label.Panel.Get();
		if (!Panel)
		{
			continue;
		}
		FVector2D Position;
		const FLootLabelView* Source = View.Labels.IsValidIndex(Index) ? &View.Labels[Index] : nullptr;
		if (!Source || !Player || !UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(Player, Source->WorldLocation, Position, false))
		{
			Panel->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}
		// Its size from the last layout; a label over a nearer one's spot moves up above it.
		const FVector2D Size = Panel->GetDesiredSize().IsNearlyZero() ? FVector2D(150.f, 40.f) : Panel->GetDesiredSize();
		FVector2D Anchor = Position - FVector2D(0.f, LabelLift);
		for (int32 Pass = 0; Pass < MaxLabels; ++Pass)
		{
			const FBox2D Box(Anchor - FVector2D(Size.X * 0.5f, Size.Y), Anchor + FVector2D(Size.X * 0.5f, 0.f));
			const FBox2D* Hit = Placed.FindByPredicate([&Box](const FBox2D& Other) { return Other.Intersect(Box); });
			if (!Hit)
			{
				Placed.Add(Box);
				break;
			}
			Anchor.Y = Hit->Min.Y - 3.f;
		}
		Label.Slot->SetPosition(Anchor);
		Label.Name->SetText(Source->Name);
		Label.Detail->SetText(Source->Detail);
		Label.Bar->SetBrushColor(Source->Accent);
		Panel->SetRenderOpacity(Source->bUseless ? 0.55f : 1.f);
		Panel->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
}

void ULootHUDWidget::UpdateRows(const FLootHUDView& View)
{
	using namespace IronveilUIStyle;
	const int32 Shown = FMath::Min(View.Nearby.Num(), MaxRows);
	RowBox->SetVisibility(Shown > 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	for (int32 Index = 0; Index < Rows.Num(); ++Index)
	{
		FRowWidgets& Row = Rows[Index];
		UButton* Button = Row.Button.Get();
		if (!Button)
		{
			continue;
		}
		if (Index >= Shown)
		{
			Button->SetVisibility(ESlateVisibility::Collapsed);
			RowPickups[Index] = nullptr;
			continue;
		}
		const FLootRowView& Source = View.Nearby[Index];
		RowPickups[Index] = Source.Pickup;
		Row.Name->SetText(Source.Name);
		Row.Detail->SetText(Source.Detail);
		Row.Glyph->SetText(FText::FromString(FString(1, &Source.Glyph)));
		Row.Glyph->SetColorAndOpacity(FSlateColor(Source.Accent));
		Row.Bar->SetBrushColor(Source.Accent);
		// On PC the first row is what Interact takes.
		Row.Action->SetText(View.bTouch ? LOCTEXT("Take", "Take") : (Index == 0 ? LOCTEXT("TakeKey", "E  Take") : FText::GetEmpty()));
		Button->SetRenderOpacity(Source.bUseless ? 0.6f : 1.f);
		Button->SetVisibility(View.bTouch ? ESlateVisibility::Visible : ESlateVisibility::HitTestInvisible);
	}
}

void ULootHUDWidget::ShowToast(const FText& Text, const FLinearColor& Accent)
{
	using namespace IronveilUIStyle;
	if (!ToastBox)
	{
		return;
	}
	UBorder* Panel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Panel->SetBrush(MakeRoundedBrush(FLinearColor(0.02f, 0.025f, 0.025f, 0.72f), SmallCornerRadius));
	Panel->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
	UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UBorder* Bar = MakeFill(WidgetTree, Accent);
	USizeBox* BarBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	BarBox->SetWidthOverride(3.f);
	BarBox->SetHeightOverride(30.f);
	BarBox->SetContent(Bar);
	UHorizontalBoxSlot* BarSlot = Line->AddChildToHorizontalBox(BarBox);
	BarSlot->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
	Line->AddChildToHorizontalBox(MakeText(WidgetTree, Text, ETextStyle::Label, TextColor))->SetVerticalAlignment(VAlign_Center);
	Panel->SetContent(Line);
	ToastBox->AddChildToVerticalBox(Panel)->SetPadding(FMargin(0.f, 0.f, 0.f, 4.f));
	Toasts.Add({ Panel, 0.f });
	// The oldest gives way when too many arrive at once.
	while (Toasts.Num() > MaxToasts)
	{
		if (UWidget* Old = Toasts[0].Widget.Get())
		{
			Old->RemoveFromParent();
		}
		Toasts.RemoveAt(0);
	}
}

void ULootHUDWidget::UpdateToasts(float DeltaSeconds)
{
	for (int32 Index = Toasts.Num() - 1; Index >= 0; --Index)
	{
		FToast& Toast = Toasts[Index];
		Toast.Age += DeltaSeconds;
		UWidget* Widget = Toast.Widget.Get();
		if (!Widget || Toast.Age >= ToastSeconds)
		{
			if (Widget)
			{
				Widget->RemoveFromParent();
			}
			Toasts.RemoveAt(Index);
			continue;
		}
		// Slides in, then fades out at the end.
		const float In = FMath::Clamp(Toast.Age / 0.15f, 0.f, 1.f);
		Widget->SetRenderTranslation(FVector2D(-20.f * (1.f - In), 0.f));
		Widget->SetRenderOpacity(FMath::Min(In, FMath::Clamp((ToastSeconds - Toast.Age) / ToastFadeSeconds, 0.f, 1.f)));
	}
}

void ULootHUDWidget::TakeRow(int32 Index)
{
	if (AIronveilItemPickup* Pickup = RowPickups.IsValidIndex(Index) ? RowPickups[Index].Get() : nullptr)
	{
		OnTake.Broadcast(Pickup);
	}
}

void ULootHUDWidget::HandleRow0() { TakeRow(0); }
void ULootHUDWidget::HandleRow1() { TakeRow(1); }
void ULootHUDWidget::HandleRow2() { TakeRow(2); }
void ULootHUDWidget::HandleRow3() { TakeRow(3); }
void ULootHUDWidget::HandleRow4() { TakeRow(4); }

#undef LOCTEXT_NAMESPACE
