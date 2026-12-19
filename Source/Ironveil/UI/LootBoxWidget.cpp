#include "UI/LootBoxWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Characters/IronveilCharacter.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "InputCoreTypes.h"
#include "Items/AmmoDefinition.h"
#include "Items/ArmorDefinition.h"
#include "Items/BackpackDefinition.h"
#include "Items/HealingDefinition.h"
#include "Items/ItemDefinition.h"
#include "Items/ItemPickup.h"
#include "Items/ThrowableDefinition.h"
#include "UI/IronveilUIResources.h"
#include "UI/ItemPresentation.h"
#include "UI/IronveilUIStyle.h"
#include "Weapons/WeaponDefinition.h"

#define LOCTEXT_NAMESPACE "IronveilLootBox"

// A named namespace: the module builds in unity mode, where other files keep helpers of the same names.
namespace IronveilLootBoxDetail
{
	constexpr float PanelWidth = 600.f;
	// A Take button's height (IronveilUIStyle::ButtonMinHeight) with a little room above and below, so the button is
	// never squeezed under a thumb's size.
	constexpr float RowHeight = 80.f;
	constexpr float TileSize = 54.f;
	/** The list scrolls beyond this, so a full box never runs off the screen. */
	constexpr float MaxListHeight = 560.f;
	const FLinearColor TileColor(0.f, 0.f, 0.f, 0.45f);
	const FLinearColor UpgradeColor = FLinearColor::FromSRGBColor(FColor(112, 214, 122));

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
}

void ULootRowHandler::HandleClicked()
{
	if (ULootBoxWidget* Widget = Owner.Get())
	{
		Widget->HandleTake(Index);
	}
}

void ULootBoxWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);
	BuildLayout();
}

FReply ULootBoxWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::E || Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right)
	{
		HandleClose();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

void ULootBoxWidget::BuildLayout()
{
	using namespace IronveilUIStyle;
	using namespace IronveilLootBoxDetail;
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
	WidgetTree->RootWidget = Root;
	// A dim over the game, so the list reads at a glance.
	AddFullScreen(Root, MakeFill(WidgetTree, FLinearColor(0.f, 0.f, 0.f, 0.35f)));
	UCanvasPanel* Safe = AddSafeCanvas(WidgetTree, Root);

	UBorder* Panel = MakePanel(WidgetTree, EPanelStyle::Card);
	Panel->SetPadding(FMargin(22.f, 18.f, 22.f, 20.f));
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Panel->SetContent(Column);

	// The header: an accent bar, the title over how many items, and Close on the right.
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UHorizontalBoxSlot* BarSlot = Header->AddChildToHorizontalBox(Sized(WidgetTree, MakeFill(WidgetTree, AccentColor), 4.f, 44.f));
	BarSlot->SetVerticalAlignment(VAlign_Center);
	BarSlot->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
	UVerticalBox* TitleColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Title = MakeText(WidgetTree, LOCTEXT("Supplies", "Supplies"), ETextStyle::Heading);
	TitleColumn->AddChildToVerticalBox(Title);
	CountText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	TitleColumn->AddChildToVerticalBox(CountText)->SetPadding(FMargin(0.f, 2.f, 0.f, 0.f));
	TitleColumn->SetClipping(EWidgetClipping::ClipToBounds);
	UHorizontalBoxSlot* TitleSlot = Header->AddChildToHorizontalBox(TitleColumn);
	TitleSlot->SetVerticalAlignment(VAlign_Center);
	TitleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UButton* Close = MakeButton(WidgetTree, LOCTEXT("Close", "Close"), EButtonStyle::Secondary, 0, 120.f);
	Close->OnClicked.AddDynamic(this, &ThisClass::HandleClose);
	Header->AddChildToHorizontalBox(Close)->SetVerticalAlignment(VAlign_Center);
	Column->AddChildToVerticalBox(Header);
	UVerticalBoxSlot* RuleSlot = Column->AddChildToVerticalBox(Sized(WidgetTree, MakeFill(WidgetTree, Lighten(PanelColor, 0.2f)), 0.f, 1.f));
	RuleSlot->SetPadding(FMargin(0.f, 14.f, 0.f, 8.f));

	Rows = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UScrollBox* RowScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	RowScroll->SetScrollBarVisibility(ESlateVisibility::Collapsed);
	RowScroll->AddChild(Rows);
	USizeBox* ListBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	ListBox->SetMaxDesiredHeight(MaxListHeight);
	ListBox->SetContent(RowScroll);
	Column->AddChildToVerticalBox(ListBox);
	AddToCanvas(Safe, Sized(WidgetTree, Panel, PanelWidth, 0.f), FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);
}

void ULootBoxWidget::Refresh(const FString& FallenName, const TArray<FItemGrant>& Contents, const AIronveilCharacter* InViewer)
{
	Viewer = InViewer;
	using namespace IronveilUIStyle;
	if (Title)
	{
		Title->SetText(FallenName.IsEmpty() ? LOCTEXT("Supplies", "Supplies")
			: FText::Format(LOCTEXT("SuppliesOf", "Supplies: {0}"), FText::FromString(FallenName)));
	}
	bool bSame = bShownOnce && Shown.Num() == Contents.Num();
	for (int32 Index = 0; bSame && Index < Contents.Num(); ++Index)
	{
		bSame = Shown[Index].Item == Contents[Index].Item && Shown[Index].Count == Contents[Index].Count;
	}
	if (bSame || !Rows)
	{
		return;
	}
	bShownOnce = true;
	Shown = Contents;
	Rows->ClearChildren();
	Handlers.Reset();
	int32 ItemCount = 0;
	for (int32 Index = 0; Index < Contents.Num(); ++Index)
	{
		const FItemGrant& Entry = Contents[Index];
		const UItemDefinition* Item = Entry.Item ? GetDefault<UItemDefinition>(Entry.Item) : nullptr;
		if (!Item)
		{
			continue;
		}
		++ItemCount;
		Rows->AddChildToVerticalBox(BuildRow(Index, Entry, *Item))->SetPadding(FMargin(0.f, 3.f));
	}
	if (CountText)
	{
		CountText->SetText(ItemCount == 1 ? LOCTEXT("OneItem", "1 item") : FText::Format(LOCTEXT("Items", "{0} items"), ItemCount));
	}
}

UWidget* ULootBoxWidget::BuildRow(int32 Index, const FItemGrant& Entry, const UItemDefinition& Item)
{
	using namespace IronveilUIStyle;
	using namespace IronveilLootBoxDetail;

	const FLinearColor Tier = IronveilItemPresentation::GetTierColor(Item);
	UBorder* Strip = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Strip->SetBrush(MakeRoundedBrush(FLinearColor(PanelRaisedColor.R, PanelRaisedColor.G, PanelRaisedColor.B, 0.7f), SmallCornerRadius));
	Strip->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Strip->SetContent(Sized(WidgetTree, Row, 0.f, RowHeight));
	Row->AddChildToHorizontalBox(Sized(WidgetTree, MakeFill(WidgetTree, Tier), 3.f, 0.f))->SetVerticalAlignment(VAlign_Fill);

	// The item's tile: its pictogram on a dark square edged in its tier's colour, as in the Nearby list.
	UBorder* Tile = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Tile->SetBrush(MakeRoundedBrush(TileColor, SmallCornerRadius, Tier.CopyWithNewOpacity(0.5f), 1.f));
	Tile->SetHorizontalAlignment(HAlign_Center);
	Tile->SetVerticalAlignment(VAlign_Center);
	Tile->SetContent(MakeIcon(WidgetTree, IronveilItemPresentation::GetGlyph(Item), 34.f, Tier));
	UHorizontalBoxSlot* TileSlot = Row->AddChildToHorizontalBox(Sized(WidgetTree, Tile, TileSize, TileSize));
	TileSlot->SetVerticalAlignment(VAlign_Center);
	TileSlot->SetPadding(FMargin(8.f, 0.f, 12.f, 0.f));

	// The name and count over what is left of it (armour) or what it is for.
	UVerticalBox* Texts = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBox* NameLine = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	NameLine->AddChildToHorizontalBox(MakeText(WidgetTree, Item.DisplayName, ETextStyle::Label, TextColor))->SetVerticalAlignment(VAlign_Bottom);
	if (Entry.Count > 1)
	{
		UHorizontalBoxSlot* CountSlot = NameLine->AddChildToHorizontalBox(MakeText(WidgetTree, FText::Format(LOCTEXT("Count", "x{0}"), FText::AsNumber(Entry.Count)),
			ETextStyle::Label, MutedTextColor));
		CountSlot->SetVerticalAlignment(VAlign_Bottom);
		CountSlot->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
	}
	Texts->AddChildToVerticalBox(NameLine);
	const FText Detail = IronveilItemPresentation::GetDetail(Entry, Viewer.Get());
	if (!Detail.IsEmpty())
	{
		Texts->AddChildToVerticalBox(MakeText(WidgetTree, Detail, ETextStyle::Caption, MutedTextColor))->SetPadding(FMargin(0.f, 2.f, 0.f, 0.f));
	}
	// Long names and details stop short of the chip and the button, never under them.
	Texts->SetClipping(EWidgetClipping::ClipToBounds);
	UHorizontalBoxSlot* TextSlot = Row->AddChildToHorizontalBox(Texts);
	TextSlot->SetVerticalAlignment(VAlign_Center);
	TextSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	const AIronveilCharacter* Looker = Viewer.Get();
	if (IronveilItemPresentation::IsUpgrade(Entry, Looker))
	{
		UBorder* UpgradeChip = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		UpgradeChip->SetBrush(MakeRoundedBrush(UpgradeColor.CopyWithNewOpacity(0.16f), SmallCornerRadius, UpgradeColor.CopyWithNewOpacity(0.7f), 1.f));
		UpgradeChip->SetPadding(FMargin(8.f, 2.f));
		UpgradeChip->SetContent(MakeText(WidgetTree, LOCTEXT("Better", "Better"), ETextStyle::Caption, UpgradeColor));
		UHorizontalBoxSlot* UpgradeSlot = Row->AddChildToHorizontalBox(UpgradeChip);
		UpgradeSlot->SetVerticalAlignment(VAlign_Center);
		UpgradeSlot->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
	}

	UButton* Take = MakeButton(WidgetTree, LOCTEXT("Take", "Take"), EButtonStyle::Primary, 0, 100.f);
	ULootRowHandler* Handler = NewObject<ULootRowHandler>(this);
	Handler->Index = Index;
	Handler->Owner = this;
	Take->OnClicked.AddDynamic(Handler, &ULootRowHandler::HandleClicked);
	Handlers.Add(Handler);
	UHorizontalBoxSlot* TakeSlot = Row->AddChildToHorizontalBox(Take);
	TakeSlot->SetVerticalAlignment(VAlign_Center);
	TakeSlot->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
	// Nothing carried can use it: still takeable, drawn dimmer.
	if (Looker && !AIronveilItemPickup::IsUsable(*Looker, Entry))
	{
		Strip->SetRenderOpacity(0.55f);
	}
	return Strip;
}

void ULootBoxWidget::HandleTake(int32 Index)
{
	OnTake.Broadcast(Index);
}

void ULootBoxWidget::HandleClose()
{
	OnClosed.Broadcast();
}

#undef LOCTEXT_NAMESPACE
