#include "UI/BagScreenWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WrapBox.h"
#include "Components/WrapBoxSlot.h"
#include "Items/ItemDefinition.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"

#define LOCTEXT_NAMESPACE "IronveilBagScreen"

namespace
{
	// Sizes in layout units (pixels on a 1080-tall screen).
	const FVector2D BagPanelSize(1640.f, 860.f);
	constexpr float EquipmentColumnWidth = 600.f;
	const FVector2D TileSize(196.f, 210.f);
	constexpr float TileGap = 14.f;
	constexpr float WeaponIconSize = 92.f;
	constexpr float TileIconSize = 70.f;

	USizeBox* Sized(UWidgetTree* Tree, UWidget* Child, const FVector2D& Size)
	{
		USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		if (Size.X > 0.f)
		{
			Box->SetWidthOverride(Size.X);
		}
		if (Size.Y > 0.f)
		{
			Box->SetHeightOverride(Size.Y);
		}
		Box->AddChild(Child);
		return Box;
	}

	/** A small rounded label: the bag level, "In hand". */
	UBorder* MakeChip(UWidgetTree* Tree, UTextBlock* Text, const FLinearColor& Fill)
	{
		UBorder* Chip = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Chip->SetBrush(IronveilUIStyle::MakeRoundedBrush(Fill, 0.f));
		Chip->SetPadding(FMargin(12.f, 2.f, 12.f, 2.f));
		Chip->SetContent(Text);
		return Chip;
	}

	/** A button styled as a plain dark tile with a hover lift, whose content the caller provides. */
	FButtonStyle MakeTileStyle()
	{
		using namespace IronveilUIStyle;
		FButtonStyle Style;
		Style.SetNormal(MakeRoundedBrush(FLinearColor(0.f, 0.f, 0.f, 0.f), SmallCornerRadius));
		Style.SetHovered(MakeRoundedBrush(FLinearColor(1.f, 1.f, 1.f, 0.04f), SmallCornerRadius));
		Style.SetPressed(MakeRoundedBrush(FLinearColor(1.f, 1.f, 1.f, 0.08f), SmallCornerRadius));
		Style.SetNormalPadding(FMargin(0.f));
		Style.SetPressedPadding(FMargin(0.f));
		return Style;
	}

	FText CountText(int32 Count, int32 Limit)
	{
		return Limit > 0
			? FText::Format(LOCTEXT("CountOfLimit", "{0} / {1}"), Count, Limit)
			: FText::AsNumber(Count);
	}
}

void UBagScreenWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (!WidgetTree->RootWidget)
	{
		BuildLayout();
	}
}

void UBagScreenWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	for (UButton* Button : AllButtons)
	{
		IronveilUIStyle::UpdatePressFeedback(Button, InDeltaTime);
	}
}

void UBagScreenWidget::BuildLayout()
{
	using namespace IronveilUIStyle;

	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;
	AddFullScreen(Root, MakeFill(WidgetTree, FLinearColor(BackdropColor.R, BackdropColor.G, BackdropColor.B, 0.82f)));
	UCanvasPanel* Safe = AddSafeCanvas(WidgetTree, Root);

	UBorder* Panel = MakePanel(WidgetTree, EPanelStyle::Card);
	Panel->SetPadding(FMargin(36.f, 26.f, 36.f, 30.f));
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Panel->SetContent(Column);
	AddToCanvas(Safe, Sized(WidgetTree, Panel, BagPanelSize), FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);

	// Header: the bag, its level and capacity, and the close button.
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UHorizontalBoxSlot* BagIconSlot = Header->AddChildToHorizontalBox(MakeIcon(WidgetTree, IronveilIcons::Backpack, 44.f, AccentColor));
	BagIconSlot->SetVerticalAlignment(VAlign_Center);
	BagIconSlot->SetPadding(FMargin(0.f, 0.f, 14.f, 0.f));
	Header->AddChildToHorizontalBox(MakeText(WidgetTree, LOCTEXT("Title", "Backpack"), ETextStyle::Title))->SetVerticalAlignment(VAlign_Center);
	LevelText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, OnAccentColor);
	UHorizontalBoxSlot* LevelSlot = Header->AddChildToHorizontalBox(MakeChip(WidgetTree, LevelText, AccentColor));
	LevelSlot->SetVerticalAlignment(VAlign_Center);
	LevelSlot->SetPadding(FMargin(18.f, 0.f, 14.f, 0.f));
	CapacityText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Body, MutedTextColor);
	UHorizontalBoxSlot* CapacitySlot = Header->AddChildToHorizontalBox(CapacityText);
	CapacitySlot->SetVerticalAlignment(VAlign_Center);
	CapacitySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	CloseButton = MakeButton(WidgetTree, LOCTEXT("Close", "Close"), EButtonStyle::Secondary, 0xE5CD /* close */, 180.f);
	CloseButton->OnClicked.AddDynamic(this, &ThisClass::HandleCloseClicked);
	AllButtons.Add(CloseButton);
	Header->AddChildToHorizontalBox(CloseButton)->SetVerticalAlignment(VAlign_Center);
	Column->AddChildToVerticalBox(Header);
	Column->AddChildToVerticalBox(Sized(WidgetTree, MakeFill(WidgetTree, Lighten(PanelColor, 0.12f)), FVector2D(0.f, 1.f)))->SetPadding(FMargin(0.f, 18.f, 0.f, 18.f));

	UHorizontalBox* Body = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UVerticalBoxSlot* BodySlot = Column->AddChildToVerticalBox(Body);
	BodySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	// Equipment: both weapon slots, armour, the bag worn.
	UVerticalBox* Equipment = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Equipment->AddChildToVerticalBox(MakeText(WidgetTree, LOCTEXT("Equipment", "Equipment"), ETextStyle::Caption, MutedTextColor));
	for (int32 WeaponSlot = 0; WeaponSlot < 2; ++WeaponSlot)
	{
		Equipment->AddChildToVerticalBox(BuildWeaponRow(WeaponSlot))->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));
	}
	UBorder* ArmorCard = MakePanel(WidgetTree, EPanelStyle::Raised);
	ArmorCard->SetPadding(FMargin(18.f, 14.f));
	UHorizontalBox* ArmorRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	ArmorCard->SetContent(ArmorRow);
	UHorizontalBoxSlot* ShieldSlot = ArmorRow->AddChildToHorizontalBox(MakeIcon(WidgetTree, IronveilIcons::Shield, 40.f, InfoColor));
	ShieldSlot->SetVerticalAlignment(VAlign_Center);
	ShieldSlot->SetPadding(FMargin(0.f, 0.f, 16.f, 0.f));
	UVerticalBox* ArmorColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBoxSlot* ArmorColumnSlot = ArmorRow->AddChildToHorizontalBox(ArmorColumn);
	ArmorColumnSlot->SetVerticalAlignment(VAlign_Center);
	ArmorColumnSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UHorizontalBox* ArmorTop = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	ArmorTop->AddChildToHorizontalBox(MakeText(WidgetTree, LOCTEXT("Armour", "Armour"), ETextStyle::Label))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	ArmorText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, MutedTextColor);
	ArmorTop->AddChildToHorizontalBox(ArmorText);
	ArmorColumn->AddChildToVerticalBox(ArmorTop);
	ArmorBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	StyleProgressBar(ArmorBar);
	ArmorBar->SetFillColorAndOpacity(InfoColor);
	ArmorColumn->AddChildToVerticalBox(Sized(WidgetTree, ArmorBar, FVector2D(0.f, 8.f)))->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	Equipment->AddChildToVerticalBox(ArmorCard)->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));

	UBorder* BagCard = MakePanel(WidgetTree, EPanelStyle::Raised);
	BagCard->SetPadding(FMargin(18.f, 14.f));
	UHorizontalBox* BagRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	BagCard->SetContent(BagRow);
	UHorizontalBoxSlot* BagRowIcon = BagRow->AddChildToHorizontalBox(MakeIcon(WidgetTree, IronveilIcons::Backpack, 40.f, AccentColor));
	BagRowIcon->SetVerticalAlignment(VAlign_Center);
	BagRowIcon->SetPadding(FMargin(0.f, 0.f, 16.f, 0.f));
	BagText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	BagRow->AddChildToHorizontalBox(BagText)->SetVerticalAlignment(VAlign_Center);
	Equipment->AddChildToVerticalBox(BagCard)->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));

	Body->AddChildToHorizontalBox(Sized(WidgetTree, Equipment, FVector2D(EquipmentColumnWidth, 0.f)));
	UHorizontalBoxSlot* DividerSlot = Body->AddChildToHorizontalBox(Sized(WidgetTree, MakeFill(WidgetTree, Lighten(PanelColor, 0.12f)), FVector2D(1.f, 0.f)));
	DividerSlot->SetPadding(FMargin(30.f, 0.f, 30.f, 0.f));

	// Items: a tile per stack, then the action bar for the one selected.
	UVerticalBox* ItemsColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBox* ItemsHeader = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	ItemsHeader->AddChildToHorizontalBox(MakeText(WidgetTree, LOCTEXT("Items", "Items"), ETextStyle::Caption, MutedTextColor))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	ItemsCountText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	ItemsHeader->AddChildToHorizontalBox(ItemsCountText);
	ItemsColumn->AddChildToVerticalBox(ItemsHeader);
	UOverlay* TileArea = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	// The tiles scroll when there are more kinds of item than fit.
	UScrollBox* TileScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	TileScroll->SetScrollBarVisibility(ESlateVisibility::Collapsed);
	TileBox = WidgetTree->ConstructWidget<UWrapBox>(UWrapBox::StaticClass());
	TileBox->SetInnerSlotPadding(FVector2D(TileGap));
	TileScroll->AddChild(TileBox);
	UOverlaySlot* TileSlot = TileArea->AddChildToOverlay(TileScroll);
	TileSlot->SetHorizontalAlignment(HAlign_Fill);
	TileSlot->SetVerticalAlignment(VAlign_Fill);
	EmptyItemsText = MakeText(WidgetTree, LOCTEXT("NoItems", "Nothing carried. Ammo, medkits and grenades you pick up go here."), ETextStyle::Body, MutedTextColor);
	UOverlaySlot* EmptySlot = TileArea->AddChildToOverlay(EmptyItemsText);
	EmptySlot->SetHorizontalAlignment(HAlign_Center);
	EmptySlot->SetVerticalAlignment(VAlign_Center);
	UVerticalBoxSlot* TileAreaSlot = ItemsColumn->AddChildToVerticalBox(TileArea);
	TileAreaSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	TileAreaSlot->SetPadding(FMargin(0.f, 14.f, 0.f, 14.f));
	ItemsColumn->AddChildToVerticalBox(BuildActionBar());
	UHorizontalBoxSlot* ItemsSlot = Body->AddChildToHorizontalBox(ItemsColumn);
	ItemsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	SetVisibility(ESlateVisibility::Visible);
}

UWidget* UBagScreenWidget::BuildWeaponRow(int32 WeaponSlot)
{
	using namespace IronveilUIStyle;

	FWeaponRowWidgets& Widgets = WeaponRows[WeaponSlot];
	UBorder* Card = MakePanel(WidgetTree, EPanelStyle::Raised);
	Card->SetPadding(FMargin(18.f, 12.f));
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Card->SetContent(Row);

	UTextBlock* Icon = MakeIcon(WidgetTree, IronveilIcons::Rifle, WeaponIconSize, TextColor);
	UHorizontalBoxSlot* IconSlot = Row->AddChildToHorizontalBox(Sized(WidgetTree, Icon, FVector2D(WeaponIconSize * 1.25f, WeaponIconSize * 0.8f)));
	IconSlot->SetVerticalAlignment(VAlign_Center);
	IconSlot->SetPadding(FMargin(0.f, 0.f, 16.f, 0.f));

	UVerticalBox* Info = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBoxSlot* InfoSlot = Row->AddChildToHorizontalBox(Info);
	InfoSlot->SetVerticalAlignment(VAlign_Center);
	InfoSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UTextBlock* Name = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading);
	Info->AddChildToVerticalBox(Name);
	UTextBlock* Attachments = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	Attachments->SetAutoWrapText(true);
	Info->AddChildToVerticalBox(Attachments)->SetPadding(FMargin(0.f, 2.f, 0.f, 0.f));
	UHorizontalBox* AmmoRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTextBlock* Ammo = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall, MutedTextColor);
	AmmoRow->AddChildToHorizontalBox(Ammo)->SetVerticalAlignment(VAlign_Center);
	UTextBlock* InHandText = MakeText(WidgetTree, LOCTEXT("InHand", "In hand"), ETextStyle::Caption, OnAccentColor);
	UBorder* InHandChip = MakeChip(WidgetTree, InHandText, AccentColor);
	UHorizontalBoxSlot* ChipSlot = AmmoRow->AddChildToHorizontalBox(InHandChip);
	ChipSlot->SetVerticalAlignment(VAlign_Center);
	ChipSlot->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
	Info->AddChildToVerticalBox(AmmoRow)->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
	UTextBlock* Empty = MakeText(WidgetTree, WeaponSlot == 0 ? LOCTEXT("NoPrimary", "No primary weapon") : LOCTEXT("NoSidearm", "No sidearm"), ETextStyle::Body, MutedTextColor);
	Info->AddChildToVerticalBox(Empty);

	UButton* Drop = MakeButton(WidgetTree, LOCTEXT("DropWeapon", "Drop"), EButtonStyle::Secondary, 0, 120.f);
	Drop->OnClicked.AddDynamic(this, WeaponSlot == 0 ? &ThisClass::HandleDropPrimaryClicked : &ThisClass::HandleDropSidearmClicked);
	AllButtons.Add(Drop);
	UHorizontalBoxSlot* DropSlot = Row->AddChildToHorizontalBox(Drop);
	DropSlot->SetVerticalAlignment(VAlign_Center);
	DropSlot->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));

	Widgets.Row = Card;
	Widgets.Icon = Icon;
	Widgets.Name = Name;
	Widgets.Attachments = Attachments;
	Widgets.Ammo = Ammo;
	Widgets.InHandChip = InHandChip;
	Widgets.EmptyText = Empty;
	Widgets.DropButton = Drop;
	return Sized(WidgetTree, Card, FVector2D(0.f, 128.f));
}

UWidget* UBagScreenWidget::BuildActionBar()
{
	using namespace IronveilUIStyle;

	UBorder* Bar = MakePanel(WidgetTree, EPanelStyle::Raised);
	Bar->SetPadding(FMargin(20.f, 12.f));
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Bar->SetContent(Row);
	UVerticalBox* NameColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	SelectedNameText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	NameColumn->AddChildToVerticalBox(SelectedNameText);
	DropLabel = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	// Narrow screens (16:9) leave this column little room beside the buttons: the texts wrap rather than run under them.
	SelectedNameText->SetAutoWrapText(true);
	DropLabel->SetAutoWrapText(true);
	NameColumn->AddChildToVerticalBox(DropLabel);
	UHorizontalBoxSlot* NameSlot = Row->AddChildToHorizontalBox(NameColumn);
	NameSlot->SetVerticalAlignment(VAlign_Center);
	NameSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	NameSlot->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));

	UseButton = MakeButton(WidgetTree, LOCTEXT("Use", "Use"), EButtonStyle::Primary, IronveilIcons::Medkit, 130.f);
	UseButton->OnClicked.AddDynamic(this, &ThisClass::HandleUseClicked);
	Row->AddChildToHorizontalBox(UseButton)->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
	DropButton = MakeButton(WidgetTree, LOCTEXT("Drop", "Drop"), EButtonStyle::Secondary, 0, 110.f);
	DropButton->OnClicked.AddDynamic(this, &ThisClass::HandleDropClicked);
	Row->AddChildToHorizontalBox(DropButton)->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
	DropAllButton = MakeButton(WidgetTree, LOCTEXT("DropAll", "Drop all"), EButtonStyle::Secondary, 0, 130.f);
	DropAllButton->OnClicked.AddDynamic(this, &ThisClass::HandleDropAllClicked);
	Row->AddChildToHorizontalBox(DropAllButton)->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
	AllButtons.Append({ UseButton, DropButton, DropAllButton });
	return Bar;
}

void UBagScreenWidget::Refresh(const FBagView& View)
{
	using namespace IronveilUIStyle;

	Shown = View;
	LevelText->SetText(View.BagLevel > 0 ? FText::Format(LOCTEXT("Level", "Lv {0}"), View.BagLevel) : LOCTEXT("NoBag", "No bag"));
	CapacityText->SetText(FText::Format(LOCTEXT("Capacity", "Carries x{0} of each item"), FText::AsNumber(View.CapacityMultiplier, &FNumberFormattingOptions::DefaultNoGrouping())));
	BagText->SetText(View.BagLevel > 0
		? FText::Format(LOCTEXT("BagWorn", "Backpack Lv {0}: carries x{1}"), View.BagLevel, FText::AsNumber(View.CapacityMultiplier))
		: LOCTEXT("BagNone", "No backpack: pick one up to carry more"));

	for (int32 WeaponSlot = 0; WeaponSlot < 2; ++WeaponSlot)
	{
		const FBagWeaponView& Weapon = View.Weapons[WeaponSlot];
		FWeaponRowWidgets& Widgets = WeaponRows[WeaponSlot];
		const bool bHas = Weapon.Item != nullptr;
		if (UTextBlock* Icon = Widgets.Icon.Get())
		{
			Icon->SetVisibility(bHas ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
			if (Weapon.Icon)
			{
				Icon->SetText(UIronveilUIResources::GetIconText(Weapon.Icon));
			}
			Icon->SetColorAndOpacity(FSlateColor(Weapon.bInHand ? TextColor : MutedTextColor));
		}
		if (UTextBlock* Name = Widgets.Name.Get())
		{
			Name->SetText(Weapon.Name);
			Name->SetVisibility(bHas ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
		if (UTextBlock* Attachments = Widgets.Attachments.Get())
		{
			Attachments->SetText(Weapon.Attachments);
			Attachments->SetVisibility(bHas && !Weapon.Attachments.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
		if (UTextBlock* Ammo = Widgets.Ammo.Get())
		{
			Ammo->SetText(FText::Format(LOCTEXT("WeaponAmmo", "{0} / {1}"), Weapon.MagazineAmmo, Weapon.ReserveAmmo));
			Ammo->SetVisibility(bHas ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
		if (UWidget* Chip = Widgets.InHandChip.Get())
		{
			Chip->SetVisibility(bHas && Weapon.bInHand ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
		if (UWidget* Empty = Widgets.EmptyText.Get())
		{
			Empty->SetVisibility(bHas ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		}
		if (UButton* Drop = Widgets.DropButton.Get())
		{
			Drop->SetVisibility(bHas ? ESlateVisibility::Visible : ESlateVisibility::Hidden);
		}
	}

	ArmorBar->SetPercent(View.MaxArmor > 0.f ? View.Armor / View.MaxArmor : 0.f);
	// The helmet and vest worn, each with what is left of it.
	const FText Helmet = View.HelmetText.IsEmpty() ? LOCTEXT("NoHelmet", "No helmet") : View.HelmetText;
	const FText Vest = View.VestText.IsEmpty() ? LOCTEXT("NoVest", "No vest") : View.VestText;
	ArmorText->SetText(FText::Format(LOCTEXT("ArmorPieces", "{0}   ·   {1}"), Vest, Helmet));

	TArray<TSubclassOf<UItemDefinition>> ItemClasses;
	for (const FBagItemView& Item : View.Items)
	{
		ItemClasses.Add(Item.Item);
	}
	if (ItemClasses != TileItems)
	{
		RebuildTiles(View);
	}
	for (FTileWidgets& Tile : Tiles)
	{
		const FBagItemView* Item = FindItem(Tile.Item);
		if (UTextBlock* Count = Tile.Count.Get())
		{
			Count->SetText(Item ? CountText(Item->Count, Item->Limit) : FText::GetEmpty());
		}
	}
	ItemsCountText->SetText(FText::Format(LOCTEXT("ItemKinds", "{0} kinds"), View.Items.Num()));
	EmptyItemsText->SetVisibility(View.Items.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (!FindItem(Selected))
	{
		Selected = View.Items.IsEmpty() ? nullptr : View.Items[0].Item;
		UpdateTileLooks();
	}
	UpdateActionBar();
}

void UBagScreenWidget::RebuildTiles(const FBagView& View)
{
	using namespace IronveilUIStyle;

	TileBox->ClearChildren();
	Tiles.Reset();
	TileItems.Reset();
	int32 LastCategory = -1;
	for (const FBagItemView& Item : View.Items)
	{
		TileItems.Add(Item.Item);
		// A heading over each kind of item, on a line of its own.
		if (Item.Category != LastCategory)
		{
			LastCategory = Item.Category;
			UTextBlock* Heading = MakeText(WidgetTree, Item.CategoryName, ETextStyle::Caption, Item.Accent);
			USizeBox* HeadingBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
			HeadingBox->SetWidthOverride(2000.f);
			HeadingBox->SetContent(Heading);
			UWrapBoxSlot* HeadingSlot = TileBox->AddChildToWrapBox(HeadingBox);
			HeadingSlot->SetPadding(FMargin(2.f, TileItems.Num() > 1 ? 10.f : 0.f, 0.f, 6.f));
		}
		UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
		Button->SetStyle(MakeTileStyle());
		Button->SetRenderTransformPivot(FVector2D(0.5f));
		Button->OnPressed.AddDynamic(this, &ThisClass::HandleTileClicked);

		UBorder* Frame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Frame->SetPadding(FMargin(12.f, 14.f));
		UVerticalBox* Content = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		Frame->SetContent(Content);
		UTextBlock* Icon = MakeIcon(WidgetTree, Item.Icon ? Item.Icon : IronveilIcons::PickUp, TileIconSize, Item.Accent);
		Icon->SetShadowOffset(FVector2D(0.f, 2.f));
		Icon->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.5f));
		Content->AddChildToVerticalBox(Icon)->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* Name = MakeText(WidgetTree, Item.Name, ETextStyle::Label);
		Name->SetJustification(ETextJustify::Center);
		Name->SetAutoWrapText(true);
		UVerticalBoxSlot* NameSlot = Content->AddChildToVerticalBox(Name);
		NameSlot->SetHorizontalAlignment(HAlign_Center);
		NameSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
		NameSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		UTextBlock* Count = MakeText(WidgetTree, CountText(Item.Count, Item.Limit), ETextStyle::NumberSmall, AccentColor);
		Content->AddChildToVerticalBox(Count)->SetHorizontalAlignment(HAlign_Center);
		if (UButtonSlot* ContentSlot = Cast<UButtonSlot>(Button->AddChild(Sized(WidgetTree, Frame, TileSize))))
		{
			ContentSlot->SetPadding(FMargin(0.f));
			ContentSlot->SetHorizontalAlignment(HAlign_Fill);
			ContentSlot->SetVerticalAlignment(VAlign_Fill);
		}
		TileBox->AddChildToWrapBox(Button);
		AllButtons.Add(Button);
		Tiles.Add({ Item.Item, Button, Frame, Count });
	}
	UpdateTileLooks();
}

const FBagItemView* UBagScreenWidget::FindItem(TSubclassOf<UItemDefinition> Item) const
{
	return Item ? Shown.Items.FindByPredicate([Item](const FBagItemView& Entry) { return Entry.Item == Item; }) : nullptr;
}

void UBagScreenWidget::SelectItem(TSubclassOf<UItemDefinition> Item)
{
	Selected = Item;
	UpdateTileLooks();
	UpdateActionBar();
}

void UBagScreenWidget::UpdateTileLooks()
{
	using namespace IronveilUIStyle;

	// The selected tile has the accent edge, as the weapon in hand does on the weapon cards.
	for (FTileWidgets& Tile : Tiles)
	{
		if (UBorder* Frame = Tile.Frame.Get())
		{
			const bool bSelected = Tile.Item == Selected;
			Frame->SetBrush(bSelected
				? MakeRoundedBrush(PanelRaisedColor, SmallCornerRadius, AccentColor, 2.f)
				: MakeRoundedBrush(FLinearColor(PanelRaisedColor.R, PanelRaisedColor.G, PanelRaisedColor.B, 0.6f), SmallCornerRadius, Lighten(PanelColor, 0.2f), 1.f));
		}
	}
}

void UBagScreenWidget::UpdateActionBar()
{
	const FBagItemView* Item = FindItem(Selected);
	SelectedNameText->SetText(Item ? (Item->Detail.IsEmpty() ? Item->Name : FText::Format(LOCTEXT("SelectedDetail", "{0}  ·  {1}"), Item->Name, Item->Detail))
		: LOCTEXT("NothingSelected", "Tap an item"));
	DropLabel->SetText(Item ? FText::Format(LOCTEXT("DropStep", "Drop leaves {0} on the ground"), FMath::Min(Item->DropStep, Item->Count))
		: FText::GetEmpty());
	UseButton->SetVisibility(Item && Item->bUsable ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	const ESlateVisibility DropVisibility = Item ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
	DropButton->SetVisibility(DropVisibility);
	DropAllButton->SetVisibility(DropVisibility);
}

void UBagScreenWidget::HandleTileClicked()
{
	for (const FTileWidgets& Tile : Tiles)
	{
		const UButton* Button = Tile.Button.Get();
		if (Button && Button->IsPressed())
		{
			SelectItem(Tile.Item);
			return;
		}
	}
}

void UBagScreenWidget::HandleCloseClicked()
{
	OnClosed.Broadcast();
}

void UBagScreenWidget::HandleUseClicked()
{
	if (const FBagItemView* Item = FindItem(Selected))
	{
		OnUse.Broadcast(Item->Item);
	}
}

void UBagScreenWidget::HandleDropClicked()
{
	if (const FBagItemView* Item = FindItem(Selected))
	{
		OnDrop.Broadcast(Item->Item, FMath::Min(Item->DropStep, Item->Count));
	}
}

void UBagScreenWidget::HandleDropAllClicked()
{
	if (const FBagItemView* Item = FindItem(Selected))
	{
		OnDrop.Broadcast(Item->Item, Item->Count);
	}
}

void UBagScreenWidget::HandleDropPrimaryClicked()
{
	if (Shown.Weapons[0].Item)
	{
		OnDrop.Broadcast(Shown.Weapons[0].Item, 1);
	}
}

void UBagScreenWidget::HandleDropSidearmClicked()
{
	if (Shown.Weapons[1].Item)
	{
		OnDrop.Broadcast(Shown.Weapons[1].Item, 1);
	}
}

#undef LOCTEXT_NAMESPACE
