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
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WrapBox.h"
#include "Components/WrapBoxSlot.h"
#include "Items/ItemDefinition.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"
#include "UI/ItemPresentation.h"

#define LOCTEXT_NAMESPACE "IronveilBagScreen"

namespace
{
	// Sizes in layout units (pixels on a 1080-tall screen).
	const FVector2D BagPanelSize(1640.f, 860.f);
	constexpr float EquipmentColumnWidth = 600.f;
	const FVector2D TileSize(196.f, 200.f);
	constexpr float TileGap = 14.f;
	constexpr float WeaponIconSize = 104.f;
	constexpr float WeaponCardHeight = 184.f;
	constexpr float GearIconSize = 44.f;
	constexpr float GearTileHeight = 158.f;
	// Leaves room under it for a name on two lines ("Extended Magazine") above the count.
	constexpr float TileIconSize = 60.f;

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
	Equipment->AddChildToVerticalBox(WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass()))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	Equipment->AddChildToVerticalBox(MakeText(WidgetTree, LOCTEXT("Gear", "Gear"), ETextStyle::Caption, MutedTextColor))->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));
	UHorizontalBox* GearRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	const TCHAR GearGlyphs[GearTileCount] = { IronveilIcons::Helmet, IronveilIcons::Shield, IronveilIcons::Backpack };
	for (int32 Index = 0; Index < GearTileCount; ++Index)
	{
		UHorizontalBoxSlot* GearSlot = GearRow->AddChildToHorizontalBox(BuildGearTile(GearTiles[Index], GearGlyphs[Index]));
		GearSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		GearSlot->SetPadding(FMargin(Index > 0 ? 5.f : 0.f, 0.f, Index + 1 < GearTileCount ? 5.f : 0.f, 0.f));
	}
	Equipment->AddChildToVerticalBox(GearRow)->SetPadding(FMargin(0.f, 10.f, 0.f, 0.f));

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
	// A slim bar shows there is more below, only when there is.
	FScrollBarStyle BarStyle;
	const FSlateBrush Thumb = MakeRoundedBrush(FLinearColor(1.f, 1.f, 1.f, 0.3f), SmallCornerRadius);
	BarStyle.SetNormalThumbImage(Thumb).SetHoveredThumbImage(Thumb).SetDraggedThumbImage(MakeRoundedBrush(AccentColor, SmallCornerRadius))
		.SetVerticalBackgroundImage(MakeRoundedBrush(FLinearColor(1.f, 1.f, 1.f, 0.06f), SmallCornerRadius))
		.SetHorizontalBackgroundImage(FSlateNoResource()).SetVerticalTopSlotImage(FSlateNoResource()).SetVerticalBottomSlotImage(FSlateNoResource())
		.SetHorizontalTopSlotImage(FSlateNoResource()).SetHorizontalBottomSlotImage(FSlateNoResource());
	TileScroll->SetWidgetBarStyle(BarStyle);
	TileScroll->SetScrollbarThickness(FVector2D(4.f, 4.f));
	TileScroll->SetScrollbarPadding(FMargin(8.f, 0.f, 0.f, 0.f));
	TileScroll->SetAlwaysShowScrollbar(false);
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
	Card->SetPadding(FMargin(18.f, 12.f, 14.f, 14.f));
	// Whatever the name or calibre, nothing is drawn past the card's edge.
	Card->SetClipping(EWidgetClipping::ClipToBounds);
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Card->SetContent(Column);

	// The top line: the name and "In hand" for the one held, or what the slot is for when it is empty.
	UHorizontalBox* Top = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTextBlock* Name = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading);
	Top->AddChildToHorizontalBox(Name)->SetVerticalAlignment(VAlign_Center);
	UTextBlock* InHandText = MakeText(WidgetTree, LOCTEXT("InHand", "In hand"), ETextStyle::Caption, OnAccentColor);
	UBorder* InHandChip = MakeChip(WidgetTree, InHandText, AccentColor);
	UHorizontalBoxSlot* ChipSlot = Top->AddChildToHorizontalBox(InHandChip);
	ChipSlot->SetVerticalAlignment(VAlign_Center);
	ChipSlot->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
	UTextBlock* Empty = MakeText(WidgetTree, WeaponSlot == 0 ? LOCTEXT("NoPrimary", "No primary weapon") : LOCTEXT("NoSidearm", "No sidearm"), ETextStyle::Body, MutedTextColor);
	Top->AddChildToHorizontalBox(Empty)->SetVerticalAlignment(VAlign_Center);
	Column->AddChildToVerticalBox(Top);

	// Below: the weapon's silhouette, large; its rounds and calibre over its attachment slots; Drop.
	UHorizontalBox* Body = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTextBlock* Icon = MakeIcon(WidgetTree, WeaponSlot == 0 ? IronveilIcons::Rifle : IronveilIcons::Pistol, WeaponIconSize, TextColor);
	Icon->SetShadowOffset(FVector2D(0.f, 2.f));
	Icon->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.5f));
	UHorizontalBoxSlot* IconSlot = Body->AddChildToHorizontalBox(Sized(WidgetTree, Icon, FVector2D(WeaponIconSize * 1.4f, WeaponIconSize)));
	IconSlot->SetVerticalAlignment(VAlign_Center);
	IconSlot->SetPadding(FMargin(0.f, 0.f, 18.f, 0.f));

	UVerticalBox* Info = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBox* AmmoRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTextBlock* Ammo = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall, TextColor);
	AmmoRow->AddChildToHorizontalBox(Ammo)->SetVerticalAlignment(VAlign_Bottom);
	UTextBlock* Calibre = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	UHorizontalBoxSlot* CalibreSlot = AmmoRow->AddChildToHorizontalBox(Calibre);
	CalibreSlot->SetVerticalAlignment(VAlign_Center);
	CalibreSlot->SetPadding(FMargin(10.f, 2.f, 0.f, 0.f));
	Info->AddChildToVerticalBox(AmmoRow);
	// The attachment slots it has: a fitted one bright, an empty one as its slot's faint outline.
	UHorizontalBox* SlotRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	for (int32 Index = 0; Index < 5; ++Index)
	{
		UBorder* SlotTile = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		SlotTile->SetHorizontalAlignment(HAlign_Center);
		SlotTile->SetVerticalAlignment(VAlign_Center);
		UTextBlock* SlotIcon = MakeIcon(WidgetTree, IronveilIcons::RedDot, 26.f, TextColor);
		SlotTile->SetContent(SlotIcon);
		SlotRow->AddChildToHorizontalBox(Sized(WidgetTree, SlotTile, FVector2D(38.f, 38.f)))->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
		Widgets.SlotTiles.Add(SlotTile);
		Widgets.SlotIcons.Add(SlotIcon);
	}
	Info->AddChildToVerticalBox(SlotRow)->SetPadding(FMargin(0.f, 10.f, 0.f, 0.f));
	UHorizontalBoxSlot* InfoSlot = Body->AddChildToHorizontalBox(Info);
	InfoSlot->SetVerticalAlignment(VAlign_Center);
	InfoSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	UButton* Drop = MakeButton(WidgetTree, LOCTEXT("DropWeapon", "Drop"), EButtonStyle::Secondary, 0, 110.f);
	// AddDynamic names the function from its argument's text, so each button gets its own call (a choice between
	// two functions in one argument binds to neither).
	if (WeaponSlot == 0)
	{
		Drop->OnClicked.AddDynamic(this, &ThisClass::HandleDropPrimaryClicked);
	}
	else
	{
		Drop->OnClicked.AddDynamic(this, &ThisClass::HandleDropSidearmClicked);
	}
	AllButtons.Add(Drop);
	UHorizontalBoxSlot* DropSlot = Body->AddChildToHorizontalBox(Drop);
	DropSlot->SetVerticalAlignment(VAlign_Center);
	DropSlot->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
	UVerticalBoxSlot* BodySlot = Column->AddChildToVerticalBox(Body);
	BodySlot->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	BodySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	Widgets.Row = Card;
	Widgets.Icon = Icon;
	Widgets.Name = Name;
	Widgets.Ammo = Ammo;
	Widgets.Calibre = Calibre;
	Widgets.InHandChip = InHandChip;
	Widgets.EmptyText = Empty;
	Widgets.DropButton = Drop;
	Widgets.SlotRow = SlotRow;
	return Sized(WidgetTree, Card, FVector2D(0.f, WeaponCardHeight));
}

UWidget* UBagScreenWidget::BuildGearTile(FGearTileWidgets& Tile, TCHAR Glyph)
{
	using namespace IronveilUIStyle;

	// A square slot as the item tiles are: the pictogram large over the name, what is left, and the bar.
	UBorder* Frame = MakePanel(WidgetTree, EPanelStyle::Raised);
	Frame->SetPadding(FMargin(12.f, 12.f, 12.f, 12.f));
	Frame->SetClipping(EWidgetClipping::ClipToBounds);
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Frame->SetContent(Column);
	UTextBlock* Icon = MakeIcon(WidgetTree, Glyph, GearIconSize, TextColor);
	Icon->SetShadowOffset(FVector2D(0.f, 2.f));
	Icon->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.5f));
	Column->AddChildToVerticalBox(Icon)->SetHorizontalAlignment(HAlign_Center);
	UTextBlock* Name = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, TextColor);
	UVerticalBoxSlot* NameSlot = Column->AddChildToVerticalBox(Name);
	NameSlot->SetHorizontalAlignment(HAlign_Center);
	NameSlot->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
	UTextBlock* Value = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	Column->AddChildToVerticalBox(Value)->SetHorizontalAlignment(HAlign_Center);
	UProgressBar* Bar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	StyleProgressBar(Bar);
	Column->AddChildToVerticalBox(Sized(WidgetTree, Bar, FVector2D(0.f, 5.f)))->SetPadding(FMargin(6.f, 8.f, 6.f, 0.f));
	Tile.Icon = Icon;
	Tile.Name = Name;
	Tile.Value = Value;
	Tile.Bar = Bar;
	return Sized(WidgetTree, Frame, FVector2D(0.f, GearTileHeight));
}

void UBagScreenWidget::UpdateGearTile(FGearTileWidgets& Tile, int32 Level, const FText& Name, const FText& Value, float Left) const
{
	using namespace IronveilUIStyle;

	if (!Tile.Name.IsValid() || !Tile.Value.IsValid() || !Tile.Icon.IsValid() || !Tile.Bar.IsValid())
	{
		return;
	}
	// Level 0 is nothing worn: the name and pictogram faint, no bar. A negative Left means the piece has no wear.
	const bool bWorn = Level > 0;
	const FLinearColor Tier = IronveilItemPresentation::GetLevelColor(Level);
	Tile.Name->SetText(Name);
	Tile.Name->SetColorAndOpacity(FSlateColor(bWorn ? Tier : MutedTextColor));
	Tile.Value->SetText(Value);
	Tile.Icon->SetColorAndOpacity(FSlateColor(bWorn ? TextColor : FLinearColor(1.f, 1.f, 1.f, 0.3f)));
	Tile.Bar->SetPercent(FMath::Max(Left, 0.f));
	Tile.Bar->SetFillColorAndOpacity(Left <= 0.25f ? DangerColor : Tier);
	Tile.Bar->SetVisibility(bWorn && Left >= 0.f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
}

UWidget* UBagScreenWidget::BuildActionBar()
{
	using namespace IronveilUIStyle;

	UBorder* Bar = MakePanel(WidgetTree, EPanelStyle::Raised);
	Bar->SetPadding(FMargin(20.f, 12.f));
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Bar->SetContent(Row);
	UVerticalBox* NameColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	// The name, what it does, and what Drop leaves: three short lines rather than one that wraps mid-phrase.
	SelectedNameText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	NameColumn->AddChildToVerticalBox(SelectedNameText);
	SelectedDetailText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, MutedTextColor);
	NameColumn->AddChildToVerticalBox(SelectedDetailText)->SetPadding(FMargin(0.f, 1.f, 0.f, 0.f));
	DropLabel = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	NameColumn->AddChildToVerticalBox(DropLabel)->SetPadding(FMargin(0.f, 3.f, 0.f, 0.f));
	// Narrow screens (16:9) leave this column little room beside the buttons: the texts wrap rather than run under them.
	SelectedNameText->SetAutoWrapText(true);
	SelectedDetailText->SetAutoWrapText(true);
	DropLabel->SetAutoWrapText(true);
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

	for (int32 WeaponSlot = 0; WeaponSlot < 2; ++WeaponSlot)
	{
		const FBagWeaponView& Weapon = View.Weapons[WeaponSlot];
		FWeaponRowWidgets& Widgets = WeaponRows[WeaponSlot];
		const bool bHas = Weapon.Item != nullptr;
		if (UTextBlock* Icon = Widgets.Icon.Get())
		{
			// An empty slot keeps a faint outline of what it holds.
			const TCHAR Glyph = bHas && Weapon.Icon ? Weapon.Icon : (WeaponSlot == 0 ? IronveilIcons::Rifle : IronveilIcons::Pistol);
			Icon->SetText(UIronveilUIResources::GetIconText(Glyph));
			Icon->SetColorAndOpacity(FSlateColor(!bHas ? FLinearColor(1.f, 1.f, 1.f, 0.08f) : (Weapon.bInHand ? TextColor : MutedTextColor)));
		}
		if (UTextBlock* Name = Widgets.Name.Get())
		{
			Name->SetText(Weapon.Name);
			Name->SetVisibility(bHas ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
		if (UTextBlock* Ammo = Widgets.Ammo.Get())
		{
			Ammo->SetText(FText::Format(LOCTEXT("WeaponAmmo", "{0} / {1}"), Weapon.MagazineAmmo, Weapon.ReserveAmmo));
			Ammo->SetVisibility(bHas ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
		if (UTextBlock* Calibre = Widgets.Calibre.Get())
		{
			Calibre->SetText(Weapon.Calibre);
			Calibre->SetVisibility(bHas && !Weapon.Calibre.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
		if (UWidget* SlotRow = Widgets.SlotRow.Get())
		{
			SlotRow->SetVisibility(bHas && Weapon.AttachmentSlots.Num() > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			for (int32 Index = 0; Index < Widgets.SlotTiles.Num(); ++Index)
			{
				UBorder* SlotTile = Widgets.SlotTiles[Index].Get();
				UTextBlock* SlotIcon = Widgets.SlotIcons[Index].Get();
				if (!SlotTile || !SlotIcon)
				{
					continue;
				}
				const FBagAttachmentSlotView* SlotView = Weapon.AttachmentSlots.IsValidIndex(Index) ? &Weapon.AttachmentSlots[Index] : nullptr;
				SlotTile->GetParent()->SetVisibility(SlotView ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
				if (!SlotView)
				{
					continue;
				}
				SlotIcon->SetText(UIronveilUIResources::GetIconText(SlotView->Glyph));
				SlotIcon->SetColorAndOpacity(FSlateColor(SlotView->bFitted ? TextColor : FLinearColor(1.f, 1.f, 1.f, 0.22f)));
				SlotTile->SetBrush(SlotView->bFitted
					? MakeRoundedBrush(FLinearColor(0.f, 0.f, 0.f, 0.4f), SmallCornerRadius, AccentColor.CopyWithNewOpacity(0.6f), 1.f)
					: MakeRoundedBrush(FLinearColor(0.f, 0.f, 0.f, 0.25f), SmallCornerRadius, FLinearColor(1.f, 1.f, 1.f, 0.1f), 1.f));
			}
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

	// The helmet and the vest worn, each with what is left of it.
	auto UpdateArmor = [this](FGearTileWidgets& Tile, const FBagArmorView& Piece, const FText& NoneText)
	{
		const bool bWorn = Piece.Level > 0;
		UpdateGearTile(Tile, Piece.Level, bWorn ? Piece.Name : NoneText,
			bWorn ? FText::Format(LOCTEXT("ArmorValue", "{0} / {1}"), FMath::RoundToInt(Piece.Durability), FMath::RoundToInt(Piece.MaxDurability)) : LOCTEXT("ArmorNone", "Not worn"),
			Piece.MaxDurability > 0.f ? Piece.Durability / Piece.MaxDurability : 0.f);
	};
	UpdateArmor(GearTiles[HelmetTile], View.Helmet, LOCTEXT("NoHelmet", "No helmet"));
	UpdateArmor(GearTiles[VestTile], View.Vest, LOCTEXT("NoVest", "No vest"));
	const bool bBag = View.BagLevel > 0;
	UpdateGearTile(GearTiles[BagTile], View.BagLevel,
		bBag ? FText::Format(LOCTEXT("BagName", "Backpack Lv{0}"), View.BagLevel) : LOCTEXT("NoBackpack", "No backpack"),
		bBag ? FText::Format(LOCTEXT("BagValue", "Carries x{0}"), FText::AsNumber(View.CapacityMultiplier, &FNumberFormattingOptions::DefaultNoGrouping()))
			: LOCTEXT("BagNoneValue", "Carries x1"),
		-1.f);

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
	// One grid in category order (healing, throwables, ammunition, attachments), each kind told by its pictogram's
	// colour: headings on lines of their own would leave most rows half empty and push items out of sight.
	for (const FBagItemView& Item : View.Items)
	{
		TileItems.Add(Item.Item);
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
		NameSlot->SetHorizontalAlignment(HAlign_Fill);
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
	SelectedNameText->SetText(Item ? Item->Name : LOCTEXT("NothingSelected", "Tap an item"));
	SelectedDetailText->SetText(Item ? Item->Detail : FText::GetEmpty());
	SelectedDetailText->SetVisibility(Item && !Item->Detail.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	DropLabel->SetText(Item ? FText::Format(LOCTEXT("DropStep", "Drops {0} at a time"), FMath::Min(Item->DropStep, Item->Count))
		: FText::GetEmpty());
	UseButton->SetVisibility(Item && Item->bUsable ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (Item && Item->bUsable && Item->Icon != 0)
	{
		// The item's own picture on Use: a grenade is not used with a first-aid icon.
		IronveilUIStyle::SetButtonIcon(UseButton, Item->Icon);
	}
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
