#include "UI/BagScreenWidget.h"

#include "Blueprint/WidgetTree.h"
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
#include "UI/LobbyWidgets.h"

#define LOCTEXT_NAMESPACE "IronveilBagScreen"

namespace
{
	// Sizes in layout units (pixels on a 1080-tall screen).
	const FVector2D BagPanelSize(1640.f, 860.f);
	constexpr float EquipmentColumnWidth = 600.f;
	// Four to a row, edge to edge with the lines over and under them.
	const FVector2D BagTileSize(234.f, 250.f);
	constexpr float TileGap = 14.f;
	/** The silhouette's glyph, in points, and the box it is shown in: wide and short in a square glyph, as on the weapon cards. */
	constexpr float WeaponIconSize = 230.f;
	const FVector2D WeaponIconBox(300.f, 150.f);
	constexpr float BagActionHeight = 110.f;
	/** Over and under its buttons a finger finds them this far off their faces, for a thumb's height in all: a slip here throws something away. */
	constexpr float BagActionReach = (IronveilUIStyle::MatchTouchTarget - BagActionHeight) * 0.5f;
	constexpr float BagActionGap = 20.f;
	/** Drop all stands off the others. */
	constexpr float BagDropAllGap = 40.f;
	constexpr float WeaponDropHeight = 96.f;
	constexpr float WeaponDropReach = (IronveilUIStyle::MatchTouchTarget - WeaponDropHeight) * 0.5f;
	/** The least room for its word: with the button's own at either side of it, a thumb's width. */
	constexpr float WeaponDropWordWidth = 84.f;
	constexpr float WeaponDropGap = 12.f;
	constexpr float BagCloseSize = IronveilUIStyle::MatchTouchTarget;
	/** The line with the name and Drop, and the weapon under it. */
	constexpr float WeaponRowHeight = WeaponDropHeight + 150.f;
	constexpr float GearIconSize = 48.f;
	const FVector2D GearPictureBox(96.f, 96.f);
	constexpr float BagUnitsPerPoint = 96.f / 72.f;
	// Leaves room under it for a name on two lines ("Extended Magazine") above the count.
	constexpr float TileIconSize = 84.f;
	const FVector2D TilePictureBox(192.f, 124.f);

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

	/** A hairline between two parts of the screen. */
	USizeBox* MakeHairline(UWidgetTree* Tree, const FVector2D& Size)
	{
		return Sized(Tree, IronveilUIStyle::MakeFill(Tree, IronveilUIStyle::RuleColor), Size);
	}

	/** A button styled as a plain dark tile with a hover lift, whose content the caller provides. */
	FButtonStyle MakeTileStyle()
	{
		using namespace IronveilUIStyle;
		FButtonStyle Style;
		Style.SetNormal(MakeRoundedBrush(FLinearColor::Transparent, SmallCornerRadius));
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
	AddFullScreen(Root, MakeFill(WidgetTree, BackdropColor.CopyWithNewOpacity(0.92f)));
	UCanvasPanel* Safe = AddSafeCanvas(WidgetTree, Root);

	// One page on the dimmed match, its parts told apart by hairlines and space rather than boxes in boxes.
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	AddToCanvas(Safe, Sized(WidgetTree, Column, BagPanelSize), FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);

	// Header: the bag, its level and capacity, and the close button.
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Header->AddChildToHorizontalBox(MakeText(WidgetTree, LOCTEXT("Title", "Backpack"), ETextStyle::Title))->SetVerticalAlignment(VAlign_Center);
	CapacityText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Body, MutedTextColor);
	UHorizontalBoxSlot* CapacitySlot = Header->AddChildToHorizontalBox(CapacityText);
	CapacitySlot->SetVerticalAlignment(VAlign_Center);
	CapacitySlot->SetPadding(FMargin(24.f, 6.f, 0.f, 0.f));
	CapacitySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	CloseButton = IronveilLobbyStyle::MakeIconButton(WidgetTree, IronveilIcons::Close, BagCloseSize);
	CloseButton->OnClicked.AddDynamic(this, &ThisClass::HandleCloseClicked);
	AllButtons.Add(CloseButton);
	UHorizontalBoxSlot* CloseSlot = Header->AddChildToHorizontalBox(CloseButton);
	CloseSlot->SetVerticalAlignment(VAlign_Center);
	// The cross lines up with the page's edge; its hit area reaches past it, and past the header's line of words.
	CloseSlot->SetPadding(FMargin(0.f, -36.f, -56.f, -36.f));
	Column->AddChildToVerticalBox(Header);
	Column->AddChildToVerticalBox(MakeHairline(WidgetTree, FVector2D(0.f, 1.f)))->SetPadding(FMargin(0.f, 12.f, 0.f, 24.f));

	UHorizontalBox* Body = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UVerticalBoxSlot* BodySlot = Column->AddChildToVerticalBox(Body);
	BodySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	// Equipment: both weapon slots, armour, the bag worn.
	UVerticalBox* Equipment = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	for (int32 WeaponSlot = 0; WeaponSlot < 2; ++WeaponSlot)
	{
		Equipment->AddChildToVerticalBox(BuildWeaponRow(WeaponSlot));
		Equipment->AddChildToVerticalBox(MakeHairline(WidgetTree, FVector2D(0.f, 1.f)))->SetPadding(FMargin(0.f, 14.f, 0.f, 14.f));
	}
	Equipment->AddChildToVerticalBox(WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass()))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UHorizontalBox* GearRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	const TCHAR GearGlyphs[GearTileCount] = { IronveilIcons::Helmet, IronveilIcons::Shield, IronveilIcons::Backpack };
	for (int32 Index = 0; Index < GearTileCount; ++Index)
	{
		UHorizontalBoxSlot* GearSlot = GearRow->AddChildToHorizontalBox(BuildGearTile(GearTiles[Index], GearGlyphs[Index]));
		GearSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		GearSlot->SetPadding(FMargin(Index > 0 ? 24.f : 0.f, 0.f, 0.f, 0.f));
	}
	Equipment->AddChildToVerticalBox(GearRow);

	Body->AddChildToHorizontalBox(Sized(WidgetTree, Equipment, FVector2D(EquipmentColumnWidth, 0.f)));
	UHorizontalBoxSlot* DividerSlot = Body->AddChildToHorizontalBox(MakeHairline(WidgetTree, FVector2D(1.f, 0.f)));
	DividerSlot->SetPadding(FMargin(30.f, 0.f, 30.f, 0.f));

	// Items: a tile per stack, then the action bar for the one selected.
	UVerticalBox* ItemsColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UOverlay* TileArea = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	// The tiles scroll when there are more kinds of item than fit.
	UScrollBox* TileScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	StyleScrollBox(TileScroll);
	TileBox = WidgetTree->ConstructWidget<UWrapBox>(UWrapBox::StaticClass());
	TileBox->SetInnerSlotPadding(FVector2D(TileGap));
	TileScroll->AddChild(TileBox);
	UOverlaySlot* TileSlot = TileArea->AddChildToOverlay(TileScroll);
	TileSlot->SetHorizontalAlignment(HAlign_Fill);
	TileSlot->SetVerticalAlignment(VAlign_Fill);
	// The bar hangs outside the page, so the last tile ends where the lines do.
	TileSlot->SetPadding(FMargin(0.f, 0.f, -(ScrollBarWidth + ScrollBarGap), 0.f));
	EmptyItemsText = MakeText(WidgetTree, LOCTEXT("NoItems", "Nothing carried. Ammo, med kits and grenades you pick up go here."), ETextStyle::Body, MutedTextColor);
	UOverlaySlot* EmptySlot = TileArea->AddChildToOverlay(EmptyItemsText);
	EmptySlot->SetHorizontalAlignment(HAlign_Center);
	EmptySlot->SetVerticalAlignment(VAlign_Center);
	UVerticalBoxSlot* TileAreaSlot = ItemsColumn->AddChildToVerticalBox(TileArea);
	TileAreaSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	TileAreaSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 18.f));
	ItemsColumn->AddChildToVerticalBox(MakeHairline(WidgetTree, FVector2D(0.f, 1.f)))->SetPadding(FMargin(0.f, 0.f, 0.f, 18.f));
	ItemsColumn->AddChildToVerticalBox(BuildActionBar());
	UHorizontalBoxSlot* ItemsSlot = Body->AddChildToHorizontalBox(ItemsColumn);
	ItemsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	SetVisibility(ESlateVisibility::Visible);
}

UWidget* UBagScreenWidget::BuildWeaponRow(int32 WeaponSlot)
{
	using namespace IronveilUIStyle;

	FWeaponRowWidgets& Widgets = WeaponRows[WeaponSlot];
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	// Whatever the name or calibre, nothing is drawn past the row's edge.
	Column->SetClipping(EWidgetClipping::ClipToBounds);

	// The top line: the name and "In hand" for the one held, or what the slot is for when it is empty.
	UHorizontalBox* Top = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTextBlock* Name = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading);
	Top->AddChildToHorizontalBox(Name)->SetVerticalAlignment(VAlign_Center);
	UTextBlock* InHandChip = MakeText(WidgetTree, LOCTEXT("InHand", "In hand"), ETextStyle::Label, AccentColor);
	UHorizontalBoxSlot* ChipSlot = Top->AddChildToHorizontalBox(InHandChip);
	ChipSlot->SetVerticalAlignment(VAlign_Center);
	ChipSlot->SetPadding(FMargin(14.f, 3.f, 0.f, 0.f));
	UTextBlock* Empty = MakeText(WidgetTree, WeaponSlot == 0 ? LOCTEXT("NoPrimary", "No primary weapon") : LOCTEXT("NoSidearm", "No sidearm"), ETextStyle::Body, MutedTextColor);
	Top->AddChildToHorizontalBox(Empty)->SetVerticalAlignment(VAlign_Center);
	Top->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass()))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	Column->AddChildToVerticalBox(Top);

	// Below: the weapon itself, large; its rounds and calibre over its attachment slots.
	UHorizontalBox* Body = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTextBlock* Icon = MakeIcon(WidgetTree, WeaponSlot == 0 ? IronveilIcons::Rifle : IronveilIcons::Pistol, WeaponIconSize, TextColor);
	// The glyph is square and the silhouette a band across its middle: the box shows that band, the rest hangs outside it.
	UOverlay* Art = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	UOverlaySlot* GlyphSlot = Art->AddChildToOverlay(Icon);
	const float Glyph = WeaponIconSize * BagUnitsPerPoint;
	GlyphSlot->SetHorizontalAlignment(HAlign_Center);
	GlyphSlot->SetVerticalAlignment(VAlign_Fill);
	GlyphSlot->SetPadding(FMargin((WeaponIconBox.X - Glyph) * 0.5f, (WeaponIconBox.Y - Glyph) * 0.5f));
	UImage* Picture = MakeItemPicture(WidgetTree);
	UOverlaySlot* PictureSlot = Art->AddChildToOverlay(Picture);
	PictureSlot->SetHorizontalAlignment(HAlign_Center);
	PictureSlot->SetVerticalAlignment(VAlign_Center);
	USizeBox* IconBox = Sized(WidgetTree, Art, WeaponIconBox);
	UHorizontalBoxSlot* IconSlot = Body->AddChildToHorizontalBox(IconBox);
	IconSlot->SetVerticalAlignment(VAlign_Center);
	IconSlot->SetPadding(FMargin(0.f, 0.f, 16.f, 0.f));

	UVerticalBox* Info = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBox* AmmoRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTextBlock* Ammo = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall, TextColor);
	AmmoRow->AddChildToHorizontalBox(Ammo)->SetVerticalAlignment(VAlign_Bottom);
	UTextBlock* Calibre = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	UHorizontalBoxSlot* CalibreSlot = AmmoRow->AddChildToHorizontalBox(Calibre);
	CalibreSlot->SetVerticalAlignment(VAlign_Center);
	CalibreSlot->SetPadding(FMargin(10.f, 2.f, 0.f, 0.f));
	Info->AddChildToVerticalBox(AmmoRow);
	// The attachment slots it has: a fitted one bright, an empty one as its slot's faint pictogram.
	UHorizontalBox* SlotRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	for (int32 Index = 0; Index < 5; ++Index)
	{
		UTextBlock* SlotIcon = MakeIcon(WidgetTree, IronveilIcons::RedDot, 28.f, TextColor);
		SlotRow->AddChildToHorizontalBox(SlotIcon)->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
		Widgets.SlotIcons.Add(SlotIcon);
	}
	Info->AddChildToVerticalBox(SlotRow)->SetPadding(FMargin(0.f, 10.f, 0.f, 0.f));
	UHorizontalBoxSlot* InfoSlot = Body->AddChildToHorizontalBox(Info);
	InfoSlot->SetVerticalAlignment(VAlign_Center);
	InfoSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	UButton* Drop = MakeButton(WidgetTree, LOCTEXT("DropWeapon", "Drop"), EButtonStyle::Secondary, 0, WeaponDropWordWidth, WeaponDropReach);
	SetButtonHeight(Drop, WeaponDropHeight);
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
	// At the end of the name's line, which leaves the weapon the whole width under it. It lies over the row, for the row's edge
	// cuts off all that reaches past it, a finger's room as well; the line keeps the place free.
	USpacer* DropPlace = WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass());
	DropPlace->SetSize(FVector2D(WeaponDropGap + MatchTouchTarget, WeaponDropHeight));
	Top->AddChildToHorizontalBox(DropPlace);
	UVerticalBoxSlot* BodySlot = Column->AddChildToVerticalBox(Body);
	BodySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UOverlay* Row = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	UOverlaySlot* ColumnSlot = Row->AddChildToOverlay(Column);
	ColumnSlot->SetHorizontalAlignment(HAlign_Fill);
	ColumnSlot->SetVerticalAlignment(VAlign_Fill);
	UOverlaySlot* DropSlot = Row->AddChildToOverlay(Drop);
	DropSlot->SetHorizontalAlignment(HAlign_Right);
	DropSlot->SetVerticalAlignment(VAlign_Top);
	DropSlot->SetPadding(FMargin(0.f, -WeaponDropReach, 0.f, 0.f));

	Widgets.Picture = Picture;
	Widgets.Icon = Icon;
	Widgets.Name = Name;
	Widgets.Ammo = Ammo;
	Widgets.Calibre = Calibre;
	Widgets.InHandChip = InHandChip;
	Widgets.EmptyText = Empty;
	Widgets.DropButton = Drop;
	Widgets.SlotRow = SlotRow;
	return Sized(WidgetTree, Row, FVector2D(0.f, WeaponRowHeight));
}

UWidget* UBagScreenWidget::BuildGearTile(FGearTileWidgets& Tile, TCHAR Glyph)
{
	using namespace IronveilUIStyle;

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UTextBlock* Icon = MakeIcon(WidgetTree, Glyph, GearIconSize, TextColor);
	UImage* Picture = MakeItemPicture(WidgetTree);
	UOverlay* Art = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	for (UWidget* Child : { static_cast<UWidget*>(Icon), static_cast<UWidget*>(Picture) })
	{
		UOverlaySlot* ChildSlot = Art->AddChildToOverlay(Child);
		ChildSlot->SetHorizontalAlignment(HAlign_Left);
		ChildSlot->SetVerticalAlignment(VAlign_Bottom);
	}
	// The same height with a picture, a pictogram or nothing worn, so the three names stay in one line.
	Column->AddChildToVerticalBox(Sized(WidgetTree, Art, FVector2D(0.f, GearPictureBox.Y)));
	UTextBlock* Name = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, TextColor);
	UVerticalBoxSlot* NameSlot = Column->AddChildToVerticalBox(Name);
	NameSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	UTextBlock* Value = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	Column->AddChildToVerticalBox(Value);
	UProgressBar* Bar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	StyleProgressBar(Bar);
	Column->AddChildToVerticalBox(Sized(WidgetTree, Bar, FVector2D(0.f, 3.f)))->SetPadding(FMargin(0.f, 10.f, 0.f, 0.f));
	Tile.Picture = Picture;
	Tile.Icon = Icon;
	Tile.Name = Name;
	Tile.Value = Value;
	Tile.Bar = Bar;
	return Column;
}

void UBagScreenWidget::UpdateGearTile(FGearTileWidgets& Tile, const UItemDefinition* Item, int32 Level, const FText& Name, const FText& Value, float Left) const
{
	using namespace IronveilUIStyle;

	if (!Tile.Name.IsValid() || !Tile.Value.IsValid() || !Tile.Icon.IsValid() || !Tile.Bar.IsValid())
	{
		return;
	}
	// Level 0 is nothing worn: the name and pictogram faint, no bar. A negative Left means the piece does not wear.
	const bool bWorn = Level > 0;
	const FLinearColor Tier = IronveilItemPresentation::GetLevelColor(Level);
	Tile.Name->SetText(Name);
	Tile.Name->SetColorAndOpacity(FSlateColor(bWorn ? TextColor : MutedTextColor));
	Tile.Value->SetText(Value);
	Tile.Icon->SetColorAndOpacity(FSlateColor(bWorn ? TextColor : TextColor.CopyWithNewOpacity(0.55f)));
	SetItemArt(Tile.Picture.Get(), Tile.Icon.Get(), Item, GearPictureBox);
	// A piece without wear has its level's line whole, so the three read as one set.
	Tile.Bar->SetPercent(Left < 0.f ? 1.f : Left);
	Tile.Bar->SetFillColorAndOpacity(Left >= 0.f && Left <= 0.25f ? DangerColor : Tier);
	Tile.Bar->SetVisibility(bWorn ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
}

UWidget* UBagScreenWidget::BuildActionBar()
{
	using namespace IronveilUIStyle;

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UVerticalBox* NameColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	// The name, what it does, and what Drop leaves: three short lines rather than one that wraps mid-phrase.
	SelectedNameText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading);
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

	// Centred at their own height: stretched to the row's, they grew and shrank with the words beside them.
	const auto AddButton = [Row](UButton* Button, float Gap)
	{
		SetButtonHeight(Button, BagActionHeight);
		UHorizontalBoxSlot* ButtonSlot = Row->AddChildToHorizontalBox(Button);
		// The bar is as high as their faces.
		ButtonSlot->SetPadding(FMargin(Gap, -BagActionReach, 0.f, -BagActionReach));
		ButtonSlot->SetVerticalAlignment(VAlign_Center);
	};
	UseButton = MakeButton(WidgetTree, LOCTEXT("Use", "Use"), EButtonStyle::Primary, IronveilIcons::Medkit, 130.f, BagActionReach);
	CentreButtonContent(UseButton);
	UseButton->OnClicked.AddDynamic(this, &ThisClass::HandleUseClicked);
	AddButton(UseButton, BagActionGap);
	DropButton = MakeButton(WidgetTree, LOCTEXT("Drop", "Drop"), EButtonStyle::Secondary, 0, 110.f, BagActionReach);
	DropButton->OnClicked.AddDynamic(this, &ThisClass::HandleDropClicked);
	AddButton(DropButton, BagActionGap);
	DropAllButton = MakeButton(WidgetTree, LOCTEXT("DropAll", "Drop all"), EButtonStyle::Secondary, 0, 130.f, BagActionReach);
	DropAllButton->OnClicked.AddDynamic(this, &ThisClass::HandleDropAllClicked);
	AddButton(DropAllButton, BagDropAllGap);
	AllButtons.Append({ UseButton, DropButton, DropAllButton });
	// The buttons' height whatever is selected, which holds the three lines beside them too: nothing moves from one item to the next.
	USizeBox* Bar = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	Bar->SetMinDesiredHeight(BagActionHeight);
	Bar->SetContent(Row);
	return Bar;
}

void UBagScreenWidget::Refresh(const FBagView& View)
{
	using namespace IronveilUIStyle;

	Shown = View;
	// How much more it carries stands on the bag's own tile.
	CapacityText->SetText(View.BagLevel > 0 ? FText::Format(LOCTEXT("Capacity", "Level {0}"), View.BagLevel)
		: LOCTEXT("NoBag", "No backpack found yet"));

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
			Icon->SetColorAndOpacity(FSlateColor(bHas ? TextColor : RuleColor));
			SetItemArt(Widgets.Picture.Get(), Icon, bHas ? GetDefault<UItemDefinition>(Weapon.Item) : nullptr, WeaponIconBox);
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
			for (int32 Index = 0; Index < Widgets.SlotIcons.Num(); ++Index)
			{
				UTextBlock* SlotIcon = Widgets.SlotIcons[Index].Get();
				if (!SlotIcon)
				{
					continue;
				}
				const FBagAttachmentSlotView* SlotView = Weapon.AttachmentSlots.IsValidIndex(Index) ? &Weapon.AttachmentSlots[Index] : nullptr;
				SlotIcon->SetVisibility(SlotView ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
				if (!SlotView)
				{
					continue;
				}
				SlotIcon->SetText(UIronveilUIResources::GetIconText(SlotView->Glyph));
				SlotIcon->SetColorAndOpacity(FSlateColor(SlotView->bFitted ? TextColor : FaintTextColor));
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
		UpdateGearTile(Tile, Piece.Item, Piece.Level, bWorn ? Piece.Name : NoneText,
			bWorn ? FText::Format(LOCTEXT("ArmorValue", "{0} / {1}"), FMath::RoundToInt(Piece.Durability), FMath::RoundToInt(Piece.MaxDurability)) : LOCTEXT("ArmorNone", "Not worn"),
			Piece.MaxDurability > 0.f ? Piece.Durability / Piece.MaxDurability : 0.f);
	};
	UpdateArmor(GearTiles[HelmetTile], View.Helmet, LOCTEXT("NoHelmet", "No helmet"));
	UpdateArmor(GearTiles[VestTile], View.Vest, LOCTEXT("NoVest", "No vest"));
	const bool bBag = View.BagLevel > 0;
	UpdateGearTile(GearTiles[BagTile], View.Bag, View.BagLevel,
		bBag ? FText::Format(LOCTEXT("BagName", "Backpack Lv{0}"), View.BagLevel) : LOCTEXT("NoBackpack", "No backpack"),
		bBag ? FText::Format(LOCTEXT("BagValue", "Carries ×{0}"), FText::AsNumber(View.CapacityMultiplier, &FNumberFormattingOptions::DefaultNoGrouping()))
			: LOCTEXT("BagNoneValue", "Carries ×1"),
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
		// Every time: the picture may still have been loading when the tile was made.
		SetItemArt(Tile.Picture.Get(), Tile.Icon.Get(), GetDefault<UItemDefinition>(Tile.Item), TilePictureBox);
	}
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
	// One grid in category order (healing, throwables, ammunition, attachments), ammunition in its calibre's
	// colour: headings on lines of their own would leave most rows half empty and push items out of sight.
	for (const FBagItemView& Item : View.Items)
	{
		TileItems.Add(Item.Item);
		UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
		Button->SetStyle(MakeTileStyle());
		Button->SetRenderTransformPivot(FVector2D(0.5f));
		Button->OnPressed.AddDynamic(this, &ThisClass::HandleTileClicked);

		UBorder* Frame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Frame->SetPadding(FMargin(12.f, 10.f));
		UVerticalBox* Content = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		Frame->SetContent(Content);
		// The item's picture over a short line in its level's colour, as in the Nearby list and the loot box.
		UTextBlock* Icon = MakeIcon(WidgetTree, Item.Icon ? Item.Icon : IronveilIcons::PickUp, TileIconSize, Item.Accent);
		UImage* Picture = MakeItemPicture(WidgetTree);
		UOverlay* Art = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
		for (UWidget* Child : { static_cast<UWidget*>(Icon), static_cast<UWidget*>(Picture) })
		{
			UOverlaySlot* ChildSlot = Art->AddChildToOverlay(Child);
			ChildSlot->SetHorizontalAlignment(HAlign_Center);
			ChildSlot->SetVerticalAlignment(VAlign_Center);
		}
		SetItemArt(Picture, Icon, GetDefault<UItemDefinition>(Item.Item), TilePictureBox);
		Content->AddChildToVerticalBox(Sized(WidgetTree, Art, TilePictureBox))->SetHorizontalAlignment(HAlign_Center);
		UVerticalBoxSlot* TierSlot = Content->AddChildToVerticalBox(Sized(WidgetTree, MakeFill(WidgetTree, Item.Tier), FVector2D(28.f, 2.f)));
		TierSlot->SetHorizontalAlignment(HAlign_Center);
		TierSlot->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
		UTextBlock* Name = MakeText(WidgetTree, Item.Name, ETextStyle::Label);
		Name->SetJustification(ETextJustify::Center);
		Name->SetAutoWrapText(true);
		UVerticalBoxSlot* NameSlot = Content->AddChildToVerticalBox(Name);
		NameSlot->SetHorizontalAlignment(HAlign_Fill);
		// Room for two lines; a name on one stands in the middle of it.
		NameSlot->SetVerticalAlignment(VAlign_Center);
		NameSlot->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
		NameSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		UTextBlock* Count = MakeText(WidgetTree, CountText(Item.Count, Item.Limit), ETextStyle::NumberSmall);
		Content->AddChildToVerticalBox(Count)->SetHorizontalAlignment(HAlign_Center);
		if (UButtonSlot* ContentSlot = Cast<UButtonSlot>(Button->AddChild(Sized(WidgetTree, Frame, BagTileSize))))
		{
			ContentSlot->SetPadding(FMargin(0.f));
			ContentSlot->SetHorizontalAlignment(HAlign_Fill);
			ContentSlot->SetVerticalAlignment(VAlign_Fill);
		}
		TileBox->AddChildToWrapBox(Button);
		AllButtons.Add(Button);
		Tiles.Add({ Item.Item, Button, Frame, Count, Picture, Icon });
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
			SetBorderBrush(Frame, bSelected
				? MakeRoundedBrush(PanelRaisedColor, SmallCornerRadius, AccentColor.CopyWithNewOpacity(PanelRaisedColor.A), 2.f)
				: MakeRoundedBrush(PanelRaisedColor.CopyWithNewOpacity(0.4f), SmallCornerRadius));
		}
	}
}

void UBagScreenWidget::UpdateActionBar()
{
	const FBagItemView* Item = FindItem(Selected);
	SelectedNameText->SetText(Item ? Item->Name : LOCTEXT("NothingSelected", "Tap an item"));
	SelectedDetailText->SetText(Item ? Item->Detail : FText::GetEmpty());
	SelectedDetailText->SetVisibility(Item && !Item->Detail.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	// With no more than one drop's worth left, Drop and Drop all are the same thing: one button says it.
	const bool bSeveralDrops = Item && Item->Count > Item->DropStep;
	// The third line says what is not plain from the buttons: that Drop leaves a magazine's worth, or why Use is off.
	const bool bNoUse = Item && Item->bUsable && !Item->NoUse.IsEmpty();
	DropLabel->SetText(bNoUse ? Item->NoUse
		: bSeveralDrops && Item->DropStep > 1 ? FText::Format(LOCTEXT("DropStep", "Drops {0} at a time"), Item->DropStep) : FText::GetEmpty());
	DropLabel->SetVisibility(DropLabel->GetText().IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	IronveilUIStyle::SetPrimaryButtonEnabled(UseButton, !bNoUse);
	UseButton->SetVisibility(Item && Item->bUsable ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (Item && Item->bUsable && Item->Icon != 0)
	{
		// The item's own picture on Use: a grenade is not used with a first-aid icon.
		IronveilUIStyle::SetButtonIcon(UseButton, Item->Icon);
		// A throwable is not used here, only made the one the grenade button throws.
		IronveilUIStyle::SetButtonLabel(UseButton, Item->bThrowable ? LOCTEXT("MakeReady", "Ready") : LOCTEXT("Use", "Use"));
	}
	const ESlateVisibility DropVisibility = Item ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
	DropButton->SetVisibility(DropVisibility);
	DropAllButton->SetVisibility(bSeveralDrops ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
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
