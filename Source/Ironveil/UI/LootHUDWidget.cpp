#include "UI/LootHUDWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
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

// A named namespace: the module builds in unity mode, where other files keep helpers of the same names.
namespace IronveilLootHUDDetail
{
	// Wide enough for an item's second line ("Carries 2x · yours is as good") without cutting it off, and tall enough
	// for a thumb (IronveilUIStyle::MinTouchTarget) with room to spare.
	constexpr float NearbyRowWidth = 470.f;
	constexpr float NearbyRowHeight = 72.f;
	constexpr float NearbyRowGap = 6.f;
	constexpr float NearbyTileSize = 54.f;
	constexpr float NearbyGlyphSize = 34.f;
	/** Chips ("Better", "Equipped"): Caption text with a little room round it. */
	const FMargin ChipPadding(8.f, 2.f);
	constexpr float ToastSeconds = 2.8f;
	constexpr float ToastFadeSeconds = 0.5f;
	constexpr int32 MaxToasts = 4;
	const FLinearColor GlassColor(0.02f, 0.025f, 0.025f, 0.8f);
	const FLinearColor TileColor(0.f, 0.f, 0.f, 0.45f);
	const FLinearColor UpgradeColor = FLinearColor::FromSRGBColor(FColor(112, 214, 122));
	// Where the list and the notices sit: on PC by the crosshair; on a phone clear of the fire buttons and the left fire
	// button, its five rows ending above the pick-up button. There the list's right edge stands a gap left of the touch
	// HUD's settings, scoreboard and menu column beside the minimap (centred at 0.835 of the width, 76 across), so on a
	// 16:9 screen the list moves left rather than over the menu button; on 20:9 it starts at about 0.62 of the width.
	// Both layers anchor in the safe area, so a screen notch moves the list and the column together.
	const FAnchors TouchListAnchor(0.835f, 0.15f);
	const FVector2D TouchListAlignment(1.f, 0.f);
	const FVector2D TouchListOffset(-(76.f * 0.5f + 18.f), 0.f);
	const FAnchors DesktopListAnchor(0.64f, 0.42f);
	const FAnchors TouchToastAnchor(0.17f, 0.27f);
	const FAnchors DesktopToastAnchor(0.03f, 0.36f);

	USizeBox* Sized(UWidgetTree* Tree, UWidget* Child, float Width, float Height)
	{
		USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		if (Width > 0.f)
		{
			Box->SetWidthOverride(Width);
		}
		if (Height > 0.f)
		{
			Box->SetHeightOverride(Height);
		}
		Box->SetContent(Child);
		return Box;
	}

	FText CountText(int32 Count)
	{
		return Count > 1 ? FText::Format(LOCTEXT("Count", "x{0}"), Count) : FText::GetEmpty();
	}
}

void ULootHUDWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildLayout();
}

void ULootHUDWidget::BuildLayout()
{
	using namespace IronveilUIStyle;
	using namespace IronveilLootHUDDetail;
	Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
	WidgetTree->RootWidget = Root;
	// Only the list's rows take touches; drags anywhere else still turn the view.
	Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	UCanvasPanel* Safe = AddSafeCanvas(WidgetTree, Root);

	// What is within reach, to take by hand.
	RowBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	RowHeader = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	RowBox->AddChildToVerticalBox(RowHeader)->SetPadding(FMargin(2.f, 0.f, 0.f, 5.f));
	for (int32 Index = 0; Index < MaxRows; ++Index)
	{
		FRowWidgets& Row = Rows.AddDefaulted_GetRef();
		UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
		FButtonStyle Style;
		Style.Normal = MakeRoundedBrush(GlassColor, SmallCornerRadius);
		Style.Hovered = MakeRoundedBrush(FLinearColor(0.05f, 0.055f, 0.055f, 0.86f), SmallCornerRadius);
		Style.Pressed = MakeRoundedBrush(FLinearColor(0.12f, 0.1f, 0.06f, 0.92f), SmallCornerRadius, AccentColor.CopyWithNewOpacity(0.6f), 1.f);
		Style.NormalPadding = FMargin(0.f);
		Style.PressedPadding = FMargin(0.f);
		Button->SetStyle(Style);
		UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UBorder* Bar = MakeFill(WidgetTree, AccentColor);
		Line->AddChildToHorizontalBox(Sized(WidgetTree, Bar, 3.f, 0.f))->SetVerticalAlignment(VAlign_Fill);
		// The item's tile: its pictogram on a dark square edged in its tier's colour.
		UBorder* Tile = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Tile->SetBrush(MakeRoundedBrush(TileColor, SmallCornerRadius));
		Tile->SetHorizontalAlignment(HAlign_Center);
		Tile->SetVerticalAlignment(VAlign_Center);
		UTextBlock* Glyph = MakeIcon(WidgetTree, IronveilIcons::PickUp, NearbyGlyphSize, TextColor);
		Tile->SetContent(Glyph);
		UHorizontalBoxSlot* TileSlot = Line->AddChildToHorizontalBox(Sized(WidgetTree, Tile, NearbyTileSize, NearbyTileSize));
		TileSlot->SetVerticalAlignment(VAlign_Center);
		TileSlot->SetPadding(FMargin(6.f, 0.f, 9.f, 0.f));
		UVerticalBox* Texts = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		UHorizontalBox* NameLine = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UTextBlock* Name = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, TextColor);
		NameLine->AddChildToHorizontalBox(Name)->SetVerticalAlignment(VAlign_Bottom);
		UTextBlock* Count = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, MutedTextColor);
		UHorizontalBoxSlot* CountSlot = NameLine->AddChildToHorizontalBox(Count);
		CountSlot->SetVerticalAlignment(VAlign_Bottom);
		CountSlot->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
		Texts->AddChildToVerticalBox(NameLine);
		UTextBlock* Detail = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
		Texts->AddChildToVerticalBox(Detail)->SetPadding(FMargin(0.f, 1.f, 0.f, 0.f));
		// Long names and details stop short of the chips, never under them.
		Texts->SetClipping(EWidgetClipping::ClipToBounds);
		UHorizontalBoxSlot* TextSlot = Line->AddChildToHorizontalBox(Texts);
		TextSlot->SetVerticalAlignment(VAlign_Center);
		TextSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		UBorder* UpgradeChip = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		UpgradeChip->SetBrush(MakeRoundedBrush(UpgradeColor.CopyWithNewOpacity(0.16f), SmallCornerRadius, UpgradeColor.CopyWithNewOpacity(0.7f), 1.f));
		UpgradeChip->SetPadding(ChipPadding);
		UpgradeChip->SetContent(MakeText(WidgetTree, LOCTEXT("Better", "Better"), ETextStyle::Caption, UpgradeColor));
		UHorizontalBoxSlot* UpgradeSlot = Line->AddChildToHorizontalBox(UpgradeChip);
		UpgradeSlot->SetVerticalAlignment(VAlign_Center);
		UpgradeSlot->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
		UTextBlock* Action = MakeText(WidgetTree, LOCTEXT("Take", "Take"), ETextStyle::Label, AccentColor);
		UHorizontalBoxSlot* ActionSlot = Line->AddChildToHorizontalBox(Action);
		ActionSlot->SetVerticalAlignment(VAlign_Center);
		ActionSlot->SetPadding(FMargin(10.f, 0.f, 12.f, 0.f));
		// No slot padding: the row is exactly its size, so five of them end above the pick-up button.
		if (UButtonSlot* RowSlot = Cast<UButtonSlot>(Button->AddChild(Sized(WidgetTree, Line, NearbyRowWidth, NearbyRowHeight))))
		{
			RowSlot->SetPadding(FMargin(0.f));
		}
		switch (Index)
		{
		case 0: Button->OnClicked.AddDynamic(this, &ThisClass::HandleRow0); break;
		case 1: Button->OnClicked.AddDynamic(this, &ThisClass::HandleRow1); break;
		case 2: Button->OnClicked.AddDynamic(this, &ThisClass::HandleRow2); break;
		case 3: Button->OnClicked.AddDynamic(this, &ThisClass::HandleRow3); break;
		default: Button->OnClicked.AddDynamic(this, &ThisClass::HandleRow4); break;
		}
		Button->SetVisibility(ESlateVisibility::Collapsed);
		RowBox->AddChildToVerticalBox(Button)->SetPadding(FMargin(0.f, 0.f, 0.f, NearbyRowGap));
		Row.Button = Button;
		Row.Bar = Bar;
		Row.Tile = Tile;
		Row.Glyph = Glyph;
		Row.Name = Name;
		Row.Count = Count;
		Row.Detail = Detail;
		Row.Upgrade = UpgradeChip;
		Row.Action = Action;
	}
	RowPickups.SetNum(MaxRows);
	RowBox->SetVisibility(ESlateVisibility::Collapsed);
	RowBoxSlot = Safe->AddChildToCanvas(RowBox);
	RowBoxSlot->SetAutoSize(true);
	RowBoxSlot->SetAnchors(DesktopListAnchor);
	RowBoxSlot->SetAlignment(FVector2D(0.f, 0.f));

	ToastBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	ToastBox->SetVisibility(ESlateVisibility::HitTestInvisible);
	ToastSlot = Safe->AddChildToCanvas(ToastBox);
	ToastSlot->SetAutoSize(true);
	ToastSlot->SetAnchors(DesktopToastAnchor);
	ToastSlot->SetAlignment(FVector2D(0.f, 0.f));
}

void ULootHUDWidget::Refresh(const FLootHUDView& View, float DeltaSeconds)
{
	using namespace IronveilLootHUDDetail;
	if ((!bLayoutChosen || bTouchLayout != View.bTouch) && RowBoxSlot && ToastSlot)
	{
		bLayoutChosen = true;
		bTouchLayout = View.bTouch;
		RowBoxSlot->SetAnchors(bTouchLayout ? TouchListAnchor : DesktopListAnchor);
		RowBoxSlot->SetAlignment(bTouchLayout ? TouchListAlignment : FVector2D::ZeroVector);
		RowBoxSlot->SetPosition(bTouchLayout ? TouchListOffset : FVector2D::ZeroVector);
		ToastSlot->SetAnchors(bTouchLayout ? TouchToastAnchor : DesktopToastAnchor);
	}
	UpdateRows(View);
	UpdateToasts(DeltaSeconds);
}

TOptional<float> ULootHUDWidget::GetTouchListLeftEdge() const
{
	if (!bTouchLayout || !RowBox || !RowBox->IsVisible())
	{
		return {};
	}
	// The layout rect leaves out render transforms; an empty one means the list has not been drawn yet.
	const FSlateRect Rect = RowBox->GetCachedGeometry().GetLayoutBoundingRect();
	return Rect.GetSize().X > 0.f ? TOptional<float>(Rect.Left) : TOptional<float>();
}

void ULootHUDWidget::UpdateRows(const FLootHUDView& View)
{
	using namespace IronveilUIStyle;
	using namespace IronveilLootHUDDetail;
	const int32 Shown = FMath::Min(View.Nearby.Num(), MaxRows);
	RowBox->SetVisibility(Shown > 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (Shown > 0)
	{
		const int32 Total = FMath::Max(View.NearbyTotal, Shown);
		RowHeader->SetText(Total > Shown ? FText::Format(LOCTEXT("NearbyMore", "Nearby  ·  {0} of {1}"), Shown, Total)
			: FText::Format(LOCTEXT("Nearby", "Nearby  ·  {0}"), Total));
	}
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
		Row.Count->SetText(CountText(Source.Count));
		Row.Detail->SetText(Source.Detail);
		if (Source.Glyph)
		{
			Row.Glyph->SetText(UIronveilUIResources::GetIconText(Source.Glyph));
		}
		Row.Glyph->SetColorAndOpacity(FSlateColor(Source.Tier));
		Row.Tile->SetBrush(MakeRoundedBrush(TileColor, SmallCornerRadius, Source.Tier.CopyWithNewOpacity(0.5f), 1.f));
		Row.Bar->SetBrushColor(Source.Tier);
		Row.Upgrade->SetVisibility(Source.bUpgrade ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		// On PC the first row is what Interact takes.
		const FText Verb = Source.bSwap ? LOCTEXT("Swap", "Swap") : LOCTEXT("Take", "Take");
		Row.Action->SetText(View.bTouch ? Verb : (Index == 0 ? FText::Format(LOCTEXT("ActionKey", "E  {0}"), Verb) : FText::GetEmpty()));
		Button->SetRenderOpacity(Source.bUseless ? 0.55f : 1.f);
		Button->SetVisibility(View.bTouch ? ESlateVisibility::Visible : ESlateVisibility::HitTestInvisible);
	}
}

void ULootHUDWidget::ShowToast(const FLootToast& Toast)
{
	using namespace IronveilUIStyle;
	using namespace IronveilLootHUDDetail;
	if (!ToastBox)
	{
		return;
	}
	// A slim card: the tier's edge, the pictogram, how many, the name, and a chip when it was put on or made ready.
	UBorder* Panel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Panel->SetBrush(MakeRoundedBrush(GlassColor, SmallCornerRadius));
	Panel->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
	UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Line->AddChildToHorizontalBox(Sized(WidgetTree, MakeFill(WidgetTree, Toast.Tier), 3.f, 32.f));
	UTextBlock* Glyph = MakeIcon(WidgetTree, Toast.Glyph ? Toast.Glyph : IronveilIcons::PickUp, 21.f, Toast.Tier);
	UHorizontalBoxSlot* GlyphSlot = Line->AddChildToHorizontalBox(Glyph);
	GlyphSlot->SetVerticalAlignment(VAlign_Center);
	GlyphSlot->SetPadding(FMargin(8.f, 0.f, 8.f, 0.f));
	if (!Toast.Amount.IsEmpty())
	{
		UTextBlock* Amount = MakeText(WidgetTree, Toast.Amount, ETextStyle::Label, AccentColor);
		UHorizontalBoxSlot* AmountSlot = Line->AddChildToHorizontalBox(Amount);
		AmountSlot->SetVerticalAlignment(VAlign_Center);
		AmountSlot->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
	}
	Line->AddChildToHorizontalBox(MakeText(WidgetTree, Toast.Name, ETextStyle::Label, TextColor))->SetVerticalAlignment(VAlign_Center);
	if (!Toast.Tag.IsEmpty())
	{
		UBorder* Chip = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Chip->SetBrush(MakeRoundedBrush(Toast.Tier.CopyWithNewOpacity(0.16f), SmallCornerRadius, Toast.Tier.CopyWithNewOpacity(0.6f), 1.f));
		Chip->SetPadding(ChipPadding);
		Chip->SetContent(MakeText(WidgetTree, Toast.Tag, ETextStyle::Caption, Toast.Tier));
		UHorizontalBoxSlot* ChipSlot = Line->AddChildToHorizontalBox(Chip);
		ChipSlot->SetVerticalAlignment(VAlign_Center);
		ChipSlot->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
	}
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
	using namespace IronveilLootHUDDetail;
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
