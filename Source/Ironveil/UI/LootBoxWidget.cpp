#include "UI/LootBoxWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Characters/IronveilCharacter.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/IronveilLog.h"
#include "GameFramework/Controller.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "Items/AmmoDefinition.h"
#include "Items/ArmorDefinition.h"
#include "Items/BackpackDefinition.h"
#include "Items/HealingDefinition.h"
#include "Items/ItemDefinition.h"
#include "Items/ThrowableDefinition.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"
#include "UI/ItemPresentation.h"
#include "UI/LobbyWidgets.h"
#include "UObject/UObjectIterator.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/WeaponDefinition.h"

#define LOCTEXT_NAMESPACE "IronveilLootBox"

// A named namespace: the module builds in unity mode, where other files keep helpers of the same names.
namespace IronveilLootBoxDetail
{
	constexpr float PanelWidth = 760.f;
	const FMargin LootPanelPadding(28.f, 12.f, 28.f, 20.f);
	/**
	 * Take, Swap and Take all, one under the other, each with all a thumb needs of the height: drawn with room between them, for a
	 * slip gives a weapon away, and a finger that lands in that room presses the nearer one.
	 */
	constexpr float TakeWidth = 170.f;
	constexpr float TakeGap = 16.f;
	constexpr float RowHeight = IronveilUIStyle::MatchTouchTarget;
	constexpr float LootCloseSize = IronveilUIStyle::MatchTouchTarget;
	/** Weapons' pictures are twice as wide as high. */
	constexpr float TileSize = 108.f;
	constexpr float TileGap = 16.f;
	/** An item nothing carried can use: its picture and its words step back this far, its button does not. */
	constexpr float LootUselessOpacity = 0.7f;
	const FVector2D LootPictureBox(108.f, 58.f);
	constexpr float LootGlyphSize = 34.f;
	constexpr float LootWeaponGlyphSize = 58.f;
	/** The empty part of a weapon's square glyph above and below the silhouette, taken out of the row. */
	constexpr float LootWeaponGlyphOverhang = -26.f;
	/** Longer than an answer from the server takes. */
	constexpr double TakeAllPause = 1.0;
	/** Where the panel's top edge stays, as a share of the height: centred, every button would slide under the thumb as rows leave. */
	constexpr float PanelTop = 0.2f;
	/** The least room between the panel and the screen's edge; a list that is longer scrolls. */
	constexpr float LootPanelEdge = 24.f;
	/** The header and three rows: under a thumb that is lower than this leaves room for, the panel stands higher. */
	constexpr float LootPanelLeast = 632.f;

	enum EStanding : uint8
	{
		Full = 1 << 0,
		Swaps = 1 << 1,
		Useless = 1 << 2
	};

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

#if !UE_BUILD_SHIPPING
namespace IronveilLootBoxDetail
{
	FAutoConsoleCommandWithWorld CmdTakeAll(
		TEXT("ironveil.TakeAll"),
		TEXT("Presses Take all in the open loot box, for unattended test runs."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			for (TObjectIterator<ULootBoxWidget> It; It; ++It)
			{
				if (It->GetWorld() == World && It->IsVisible())
				{
					It->HandleTakeAll();
				}
			}
		}));
}
#endif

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
	// Nearly solid: rows of small words are read here, and trees showed through them.
	Panel->SetBrush(MakeRoundedBrush(PanelColor.CopyWithNewOpacity(0.92f), CornerRadius, Lighten(PanelColor, 0.1f), 1.f));
	Panel->SetPadding(LootPanelPadding);
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Panel->SetContent(Column);

	// The header: the cross, the title over how many items, and Take all over the rows' own buttons, as far from the cross as can be.
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UButton* Close = IronveilLobbyStyle::MakeIconButton(WidgetTree, IronveilIcons::Close, LootCloseSize);
	Close->OnClicked.AddDynamic(this, &ThisClass::HandleClose);
	UHorizontalBoxSlot* CloseSlot = Header->AddChildToHorizontalBox(Close);
	CloseSlot->SetVerticalAlignment(VAlign_Center);
	// It reaches out towards the panel's edge, so that the title behind it lines up with the names in the rows, and its mark stands over their pictures.
	CloseSlot->SetPadding(FMargin(TileSize + TileGap - LootCloseSize, 0.f, 0.f, 0.f));
	UVerticalBox* TitleColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Title = MakeText(WidgetTree, LOCTEXT("Supplies", "Supplies"), ETextStyle::Heading);
	TitleColumn->AddChildToVerticalBox(Title);
	CountText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	TitleColumn->AddChildToVerticalBox(CountText)->SetPadding(FMargin(0.f, 2.f, 0.f, 0.f));
	TitleColumn->SetClipping(EWidgetClipping::ClipToBounds);
	UHorizontalBoxSlot* TitleSlot = Header->AddChildToHorizontalBox(TitleColumn);
	TitleSlot->SetVerticalAlignment(VAlign_Center);
	TitleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	TakeAllButton = MakeButton(WidgetTree, LOCTEXT("TakeAll", "Take all"), EButtonStyle::Primary, 0, 0.f, TakeGap * 0.5f);
	TakeAllButton->OnClicked.AddDynamic(this, &ThisClass::HandleTakeAll);
	UHorizontalBoxSlot* TakeAllSlot = Header->AddChildToHorizontalBox(Sized(WidgetTree, TakeAllButton, TakeWidth, RowHeight));
	TakeAllSlot->SetVerticalAlignment(VAlign_Center);
	TakeAllSlot->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
	Column->AddChildToVerticalBox(Header);
	UVerticalBoxSlot* RuleSlot = Column->AddChildToVerticalBox(Sized(WidgetTree, MakeFill(WidgetTree, RuleColor), 0.f, 1.f));
	RuleSlot->SetPadding(FMargin(0.f, 6.f, 0.f, 8.f));

	Rows = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UScrollBox* RowScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	StyleScrollBox(RowScroll);
	RowScroll->SetScrollBarVisibility(ESlateVisibility::Collapsed);
	RowScroll->AddChild(Rows);
	// It takes what the header leaves of the panel, which is as tall as its rows need but ends above the screen's edge.
	Column->AddChildToVerticalBox(RowScroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UOverlay* Room = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	UOverlaySlot* RoomSlot = Room->AddChildToOverlay(Panel);
	RoomSlot->SetHorizontalAlignment(HAlign_Fill);
	RoomSlot->SetVerticalAlignment(VAlign_Top);
	PanelRoom = Room;
	UCanvasPanelSlot* PanelSlot = AddToCanvas(Safe, PanelRoom, FAnchors(0.5f, PanelTop, 0.5f, 1.f), FVector2D(0.5f, 0.f), FVector2D::ZeroVector);
	PanelSlot->SetAutoSize(false);
	PanelSlot->SetOffsets(FMargin(0.f, 0.f, PanelWidth, LootPanelEdge));
}

void ULootBoxWidget::StandUnder(const FVector2D& Thumb, const FVector2D& ScreenSize)
{
	using namespace IronveilLootBoxDetail;
	UCanvasPanelSlot* PanelSlot = PanelRoom ? Cast<UCanvasPanelSlot>(PanelRoom->Slot) : nullptr;
	if (!PanelSlot || ScreenSize.X <= 0.0 || ScreenSize.Y <= 0.0)
	{
		return;
	}
	const FVector2D TakeAllMiddle(PanelWidth - LootPanelPadding.Right - 0.5f * TakeWidth, LootPanelPadding.Top + 0.5f * RowHeight);
	const FVector2D Furthest = ScreenSize - FVector2D(PanelWidth, LootPanelLeast) - LootPanelEdge;
	const float Left = static_cast<float>(FMath::Clamp(Thumb.X - TakeAllMiddle.X, LootPanelEdge, FMath::Max(Furthest.X, LootPanelEdge)));
	const float Top = static_cast<float>(FMath::Clamp(Thumb.Y - TakeAllMiddle.Y, LootPanelEdge, FMath::Max(Furthest.Y, LootPanelEdge)));
	PanelSlot->SetAnchors(FAnchors(0.f, 0.f, 0.f, 1.f));
	PanelSlot->SetAlignment(FVector2D::ZeroVector);
	PanelSlot->SetOffsets(FMargin(Left, Top, PanelWidth, LootPanelEdge));
}

void ULootBoxWidget::Refresh(const FString& FallenName, const TArray<FItemGrant>& Contents, const AIronveilCharacter* InViewer)
{
	Viewer = InViewer;
	using namespace IronveilUIStyle;
	if (Title)
	{
		Title->SetText(FallenName.IsEmpty() ? LOCTEXT("Supplies", "Supplies")
			: FText::Format(LOCTEXT("SuppliesOf", "{0}'s Supplies"), FText::FromString(FallenName)));
	}
	TArray<uint8> Standing;
	TArray<TOptional<int32>> Rounds;
	Standing.Reserve(Contents.Num());
	Rounds.Reserve(Contents.Num());
	for (const FItemGrant& Entry : Contents)
	{
		Standing.Add(GetStanding(Entry));
		Rounds.Add(IronveilItemPresentation::GetRoundsFrom(Entry, InViewer));
	}
	bool bSame = bShownOnce && Shown.Num() == Contents.Num() && ShownStanding == Standing && ShownRounds == Rounds;
	for (int32 Index = 0; bSame && Index < Contents.Num(); ++Index)
	{
		bSame = Shown[Index].Item == Contents[Index].Item && Shown[Index].Count == Contents[Index].Count;
	}
	if (bSame || !Rows)
	{
		for (const FRowArt& Art : RowArt)
		{
			SetItemArt(Art.Picture.Get(), Art.Glyph.Get(), GetDefault<UItemDefinition>(Art.Item), IronveilLootBoxDetail::LootPictureBox);
		}
		UpdateTakeAll();
		return;
	}
	bShownOnce = true;
	Shown = Contents;
	ShownStanding = Standing;
	ShownRounds = Rounds;
	Rows->ClearChildren();
	Handlers.Reset();
	RowArt.Reset();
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
		Rows->AddChildToVerticalBox(BuildRow(Index, Entry, *Item, Standing[Index]))->SetPadding(FMargin(0.f));
	}
	if (CountText)
	{
		// With nothing wanted Take all is dead, and this line says why.
		const bool bWanted = FindWanted().Num() > 0;
		CountText->SetText(ItemCount == 1 ? (bWanted ? LOCTEXT("OneItem", "1 item") : LOCTEXT("OneItemNotNeeded", "1 item, nothing you need"))
			: FText::Format(bWanted ? LOCTEXT("Items", "{0} items") : LOCTEXT("ItemsNotNeeded", "{0} items, none you need"), ItemCount));
	}
	if (bTakeRest)
	{
		// The backpack is on: now what it has room for.
		bTakeRest = false;
		TakeWanted();
	}
	UpdateTakeAll();
}

int32 ULootBoxWidget::GetFullAt(const FItemGrant& Entry) const
{
	// Only what is carried has a limit: weapons, armour and backpacks are worn.
	const UItemDefinition* Item = Entry.Item ? GetDefault<UItemDefinition>(Entry.Item) : nullptr;
	const AIronveilCharacter* Looker = Viewer.Get();
	const AController* Controller = Looker ? Looker->GetController() : nullptr;
	const UInventoryComponent* Inventory = Controller ? Controller->FindComponentByClass<UInventoryComponent>() : nullptr;
	if (!Item || !Inventory || Item->IsA<UWeaponDefinition>() || Item->IsA<UBackpackDefinition>() || Item->IsA<UArmorDefinition>())
	{
		return 0;
	}
	const int32 Limit = Inventory->GetCarryLimit(Entry.Item);
	return Limit > 0 && Inventory->GetItemCount(Entry.Item) >= Limit ? Limit : 0;
}

uint8 ULootBoxWidget::GetStanding(const FItemGrant& Entry) const
{
	using namespace IronveilLootBoxDetail;
	const AIronveilCharacter* Looker = Viewer.Get();
	if (!Looker || !Entry.Item)
	{
		return 0;
	}
	// A second one of a weapon they carry is only worth its rounds: with no room for those the server gives nothing.
	const bool bNoRoom = GetFullAt(Entry) > 0 || IronveilItemPresentation::GetRoundsFrom(Entry, Looker).Get(1) == 0;
	uint8 Standing = bNoRoom ? EStanding::Full : 0;
	const UWeaponDefinition* Weapon = Cast<UWeaponDefinition>(GetDefault<UItemDefinition>(Entry.Item));
	const UEquipmentComponent* Equipment = Looker->GetEquipment();
	const AIronveilWeapon* InSlot = Weapon && Equipment ? Equipment->GetWeaponInSlot(Weapon->Slot) : nullptr;
	// The same weapon again is taken for its rounds, as the Nearby list says too: nothing is given up for it.
	if (InSlot && InSlot->GetDefinitionClass().Get() != Entry.Item.Get())
	{
		Standing |= EStanding::Swaps;
	}
	if (!IronveilItemPresentation::IsUseful(Entry, *Looker))
	{
		Standing |= EStanding::Useless;
	}
	return Standing;
}

UWidget* ULootBoxWidget::BuildRow(int32 Index, const FItemGrant& Entry, const UItemDefinition& Item, uint8 Standing)
{
	using namespace IronveilUIStyle;
	using namespace IronveilLootBoxDetail;

	const FLinearColor Tier = IronveilItemPresentation::GetTierColor(Item);
	UBorder* Strip = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Strip->SetBrush(FSlateNoResource());
	Strip->SetPadding(FMargin(0.f));
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Strip->SetContent(Sized(WidgetTree, Row, 0.f, RowHeight));

	// The item's picture over a short line in its tier's colour, as in the Nearby list.
	UVerticalBox* Tile = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UImage* Picture = MakeItemPicture(WidgetTree);
	Tile->AddChildToVerticalBox(Picture)->SetHorizontalAlignment(HAlign_Center);
	const TCHAR Glyph = IronveilItemPresentation::GetGlyph(Item);
	const bool bWeaponGlyph = IronveilIcons::IsWeapon(Glyph);
	UTextBlock* Icon = MakeIcon(WidgetTree, Glyph, bWeaponGlyph ? LootWeaponGlyphSize : LootGlyphSize, IronveilItemPresentation::GetAccent(Item));
	UVerticalBoxSlot* GlyphSlot = Tile->AddChildToVerticalBox(Icon);
	GlyphSlot->SetHorizontalAlignment(HAlign_Center);
	GlyphSlot->SetPadding(FMargin(0.f, bWeaponGlyph ? LootWeaponGlyphOverhang : 0.f));
	UVerticalBoxSlot* EdgeSlot = Tile->AddChildToVerticalBox(Sized(WidgetTree, MakeFill(WidgetTree, Tier), 28.f, 2.f));
	EdgeSlot->SetHorizontalAlignment(HAlign_Center);
	EdgeSlot->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
	SetItemArt(Picture, Icon, &Item, LootPictureBox);
	RowArt.Add({ Entry.Item, Picture, Icon });
	UHorizontalBoxSlot* TileSlot = Row->AddChildToHorizontalBox(Sized(WidgetTree, Tile, TileSize, 0.f));
	TileSlot->SetVerticalAlignment(VAlign_Center);
	TileSlot->SetPadding(FMargin(0.f, 0.f, TileGap, 0.f));

	// The name and count over what is left of it (armour) or what it is for.
	UVerticalBox* Texts = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBox* NameLine = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	NameLine->AddChildToHorizontalBox(MakeText(WidgetTree, Item.DisplayName, ETextStyle::Label, TextColor))->SetVerticalAlignment(VAlign_Bottom);
	if (Entry.Count > 1)
	{
		UHorizontalBoxSlot* CountSlot = NameLine->AddChildToHorizontalBox(MakeText(WidgetTree, FText::Format(LOCTEXT("Count", "×{0}"), FText::AsNumber(Entry.Count)),
			ETextStyle::Label, MutedTextColor));
		CountSlot->SetVerticalAlignment(VAlign_Bottom);
		CountSlot->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
	}
	Texts->AddChildToVerticalBox(NameLine);
	// Why it cannot be taken comes before what it is for.
	const bool bFull = (Standing & EStanding::Full) != 0;
	const int32 FullAt = GetFullAt(Entry);
	const FText Detail = FullAt > 0 ? FText::Format(LOCTEXT("BagFull", "Bag full, holds {0}"), FText::AsNumber(FullAt))
		: IronveilItemPresentation::GetDetail(Entry, Viewer.Get());
	if (!Detail.IsEmpty())
	{
		Texts->AddChildToVerticalBox(MakeText(WidgetTree, Detail, ETextStyle::Caption, bFull ? CriticalColor : MutedTextColor))->SetPadding(FMargin(0.f, 2.f, 0.f, 0.f));
	}
	// Long names and details stop short of the arrow and the button, never under them.
	Texts->SetClipping(EWidgetClipping::ClipToBounds);
	UHorizontalBoxSlot* TextSlot = Row->AddChildToHorizontalBox(Texts);
	TextSlot->SetVerticalAlignment(VAlign_Center);
	TextSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	const AIronveilCharacter* Looker = Viewer.Get();
	if (IronveilItemPresentation::IsUpgrade(Entry, Looker))
	{
		UHorizontalBoxSlot* UpgradeSlot = Row->AddChildToHorizontalBox(MakeIcon(WidgetTree, IronveilIcons::ArrowUp, 20.f, AccentColor));
		UpgradeSlot->SetVerticalAlignment(VAlign_Center);
		UpgradeSlot->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
	}

	UButton* Take = MakeButton(WidgetTree, (Standing & EStanding::Swaps) ? LOCTEXT("Swap", "Swap") : LOCTEXT("Take", "Take"), EButtonStyle::Secondary, 0, 0.f, TakeGap * 0.5f);
	Take->SetIsEnabled(!bFull);
	ULootRowHandler* Handler = NewObject<ULootRowHandler>(this);
	Handler->Index = Index;
	Handler->Owner = this;
	Take->OnClicked.AddDynamic(Handler, &ULootRowHandler::HandleClicked);
	Handlers.Add(Handler);
	UHorizontalBoxSlot* TakeSlot = Row->AddChildToHorizontalBox(Sized(WidgetTree, Take, TakeWidth, RowHeight));
	TakeSlot->SetVerticalAlignment(VAlign_Center);
	TakeSlot->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
	// Nothing carried can use it: its button works all the same, so only what stands before it is dimmer. The words that say the bag is full stay bright.
	if ((Standing & EStanding::Useless) && !bFull)
	{
		Tile->SetRenderOpacity(LootUselessOpacity);
		Texts->SetRenderOpacity(LootUselessOpacity);
	}
	return Strip;
}

void ULootBoxWidget::HandleTake(int32 Index)
{
	OnTake.Broadcast(Index);
}

TArray<int32> ULootBoxWidget::FindWanted() const
{
	TArray<int32> Wanted;
	const AIronveilCharacter* Looker = Viewer.Get();
	if (!Looker)
	{
		return Wanted;
	}
	const UEquipmentComponent* Equipment = Looker->GetEquipment();
	TSet<EWeaponSlot> SlotsFilled;
	for (int32 Index = Shown.Num() - 1; Index >= 0; --Index)
	{
		const FItemGrant& Entry = Shown[Index];
		const UItemDefinition* Item = Entry.Item ? GetDefault<UItemDefinition>(Entry.Item) : nullptr;
		if (!Item || !IronveilItemPresentation::IsUseful(Entry, *Looker))
		{
			continue;
		}
		if (const UWeaponDefinition* Weapon = Cast<UWeaponDefinition>(Item))
		{
			// One of their own again is taken for its rounds, which IsUseful has found room for. Another only into an empty slot,
			// and one for each: giving up a carried weapon stays the player's own choice.
			if (!IronveilItemPresentation::GetRoundsFrom(Entry, Looker).IsSet())
			{
				if (!Equipment || Equipment->GetWeaponInSlot(Weapon->Slot) || SlotsFilled.Contains(Weapon->Slot))
				{
					continue;
				}
				SlotsFilled.Add(Weapon->Slot);
			}
		}
		else if (!Item->IsA<UBackpackDefinition>() && !Item->IsA<UArmorDefinition>())
		{
			// Carried rather than worn: only while there is room for more of it.
			if (GetFullAt(Entry) > 0)
			{
				continue;
			}
		}
		Wanted.Add(Index);
	}
	return Wanted;
}

void ULootBoxWidget::UpdateTakeAll()
{
	IronveilUIStyle::SetPrimaryButtonEnabled(TakeAllButton, FPlatformTime::Seconds() >= TakeAllReadyAt && FindWanted().Num() > 0);
}

void ULootBoxWidget::SetVisibility(ESlateVisibility InVisibility)
{
	bTakeRest = false;
	Super::SetVisibility(InVisibility);
}

void ULootBoxWidget::TakeWanted()
{
	for (const int32 Index : FindWanted())
	{
		OnTake.Broadcast(Index);
	}
}

void ULootBoxWidget::HandleTakeAll()
{
	// The rows go to the server by their place in the box: a second tap before its answer would name other items.
	const double Now = FPlatformTime::Seconds();
	const bool bAnswerDue = Now < TakeAllReadyAt;
	UE_LOG(LogIronveil, Verbose, TEXT("Loot panel: Take all pressed%s."), bAnswerDue ? TEXT(", too soon after the last") : TEXT(""));
	if (bAnswerDue)
	{
		return;
	}
	TakeAllReadyAt = Now + IronveilLootBoxDetail::TakeAllPause;
	// A better backpack goes on first and alone: the rest is taken once the box has changed, when it has room for it.
	for (const int32 Index : FindWanted())
	{
		if (Shown[Index].Item->IsChildOf(UBackpackDefinition::StaticClass()))
		{
			bTakeRest = true;
			OnTake.Broadcast(Index);
			return;
		}
	}
	TakeWanted();
}

void ULootBoxWidget::HandleClose()
{
	OnClosed.Broadcast();
}

#undef LOCTEXT_NAMESPACE
