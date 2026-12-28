#include "UI/LootHUDWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "HAL/IConsoleManager.h"
#include "Items/ItemPickup.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"
#include "UI/MapWidgets.h"
#include "UObject/UObjectIterator.h"

#define LOCTEXT_NAMESPACE "IronveilLootHUD"

// A named namespace: the module builds in unity mode, where other files keep helpers of the same names.
namespace IronveilLootHUDDetail
{
	/**
	 * Wide enough for an item's second line ("Fits your Marksman Rifle"). Drawn with a gap between them, which belongs to the
	 * nearer one: 100 units for a finger. That is the one thing in a match under IronveilUIStyle::MatchTouchTarget, on purpose:
	 * three names at a glance are worth more here, for what the list marks is taken by the round button, which has all of it.
	 */
	constexpr float NearbyRowWidth = 372.f;
	constexpr float NearbyRowHeight = 84.f;
	constexpr float NearbyRowGap = 16.f;
	constexpr float NearbyRowStep = NearbyRowHeight + NearbyRowGap;
	/** Beside the rows, for the bar of a list that scrolls; always there, so the rows never shift. */
	constexpr float NearbyBarGutter = IronveilUIStyle::ScrollBarWidth + IronveilUIStyle::ScrollBarGap;
	/** From the rows to the discs of the menu and scoreboard column: what a thumb has round those, and the bar of this list. */
	constexpr float NearbyColumnGap = 48.f;
	/** Weapons' pictures are twice as wide as high. */
	constexpr float NearbyTileWidth = 84.f;
	constexpr float NearbyTileHeight = 60.f;
	const FVector2D NearbyPictureBox(84.f, 52.f);
	constexpr float NearbyGlyphSize = 34.f;
	/** The level's colour under the picture: enough of it that a dark item stands out of a dark row. */
	constexpr float NearbyTileTint = 0.35f;
	/** The list as the player moves about, and while they shoot. */
	constexpr float NearbyOpacity = 0.95f;
	constexpr float NearbyQuietOpacity = 0.35f;
	/** What the player has no use for: quieter words on a darker ground, still words that can be read. */
	constexpr float NearbyUselessOpacity = 0.7f;
	constexpr float NearbyUselessGround = 0.65f;
	constexpr float NearbyFadeSpeed = 12.f;
	constexpr float NearbyOtherSwapOpacity = 0.7f;
	constexpr float ToastSeconds = 2.8f;
	/** What is left of the notices where the stick's lock marker comes to lie on them. */
	constexpr float ToastUnderMarkerOpacity = 0.33f;
	constexpr float ToastFadeSpeed = 12.f;
	constexpr float ToastFadeSeconds = 0.5f;
	constexpr int32 MaxToasts = 4;
	/** Where the words of a toast stand in its line, and how far down its own line of text a face has its baseline, a point. */
	constexpr float ToastBaseline = 26.5f;
	constexpr float ToastBaselinePerPoint = 4.f / 3.f;
	/** One step for every notice, whether it carries a number or not. */
	constexpr float ToastLineHeight = 36.f;
	// Where the list and the notices sit: on PC by the crosshair; on a phone to the left of the touch HUD's menu and
	// scoreboard column beside the minimap (IronveilTouchControls::GetSystemButtonPosition), under the compass and clear of
	// the fire buttons and the middle of the view. Both layers anchor in the safe area, so a screen notch moves the list and
	// the column together. The first row begins half a gap under the list's upper edge.
	const FAnchors TouchListAnchor(1.f, 0.f);
	const FVector2D TouchListAlignment(1.f, 0.f);
	const FVector2D TouchListOffset(-(UMapHUDWidget::MinimapOffset.X + UMapHUDWidget::MinimapSize + 34.f + 76.f + NearbyColumnGap - NearbyBarGutter), 66.f);
	const FAnchors DesktopListAnchor(0.64f, 0.42f);
	const FVector2D DesktopListOffset(0.f, -0.5f * NearbyRowGap);
	/** To the right of the stick's lock marker, which stays as far from the edge as the thumb, whatever the screen's shape. */
	const FAnchors TouchToastAnchor(0.f, 0.3f);
	const FVector2D TouchToastOffset(440.f, 0.f);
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

	/** A row's faces: it stands on shade whole, words and all, for white letters alone are lost on dry grass. */
	FButtonStyle MakeRowStyle(float GroundOpacity)
	{
		using namespace IronveilUIStyle;
		FButtonStyle Style;
		Style.Normal = MakeRoundedBrush(ScrimColor.CopyWithNewOpacity(GroundOpacity), SmallCornerRadius);
		Style.Hovered = Style.Normal;
		Style.Disabled = Style.Normal;
		Style.Pressed = MakeRoundedBrush(PanelRaisedColor, SmallCornerRadius, TextColor.CopyWithNewOpacity(0.6f), 1.5f);
		Style.NormalPadding = FMargin(0.f);
		Style.PressedPadding = FMargin(0.f);
		return Style;
	}

	FText CountText(int32 Count)
	{
		return Count > 1 ? FText::Format(LOCTEXT("Count", "×{0}"), Count) : FText::GetEmpty();
	}
}

#if !UE_BUILD_SHIPPING
namespace IronveilLootHUDDetail
{
	FAutoConsoleCommandWithWorld CmdNearbyMore(
		TEXT("ironveil.NearbyMore"),
		TEXT("Taps \"+N more\" or \"Back to the first\" under the Nearby list, for unattended test runs."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			for (TObjectIterator<ULootHUDWidget> It; It; ++It)
			{
				if (It->GetWorld() == World)
				{
					It->HandleMore();
				}
			}
		}));
}
#endif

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
	RowScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	StyleScrollBox(RowScroll);
	RowWindow = Sized(WidgetTree, RowScroll, NearbyRowWidth + NearbyBarGutter, 0.f);
	RowBox->AddChildToVerticalBox(RowWindow);
	MoreText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	UReachButton* NewMoreButton = WidgetTree->ConstructWidget<UReachButton>(UReachButton::StaticClass());
	NewMoreButton->SetReach(NearbyRowGap * 0.5f);
	MoreButton = NewMoreButton;
	// On the rows' own ground, with an arrow: bare words over grass did not look like something to tap.
	MoreButton->SetStyle(MakeRowStyle(ScrimColor.A));
	UOverlay* MoreLine = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	UOverlaySlot* MoreTextSlot = MoreLine->AddChildToOverlay(MoreText);
	MoreTextSlot->SetVerticalAlignment(VAlign_Center);
	MoreTextSlot->SetPadding(FMargin(4.f + NearbyTileWidth + 12.f, 0.f, 0.f, 0.f));
	MoreArrow = MakeHudIcon(WidgetTree, IronveilIcons::ArrowDown, 20.f);
	UOverlaySlot* MoreArrowSlot = MoreLine->AddChildToOverlay(Sized(WidgetTree, MoreArrow, NearbyTileWidth, 0.f));
	MoreArrowSlot->SetVerticalAlignment(VAlign_Center);
	MoreArrowSlot->SetPadding(FMargin(4.f, 0.f, 0.f, 0.f));
	if (UButtonSlot* MoreSlot = Cast<UButtonSlot>(MoreButton->AddChild(Sized(WidgetTree, MoreLine, NearbyRowWidth, NearbyRowHeight))))
	{
		MoreSlot->SetPadding(FMargin(0.f));
	}
	MoreButton->OnClicked.AddDynamic(this, &ThisClass::HandleMore);
	RowBox->AddChildToVerticalBox(MoreButton)->SetHorizontalAlignment(HAlign_Left);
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

void ULootHUDWidget::AddRow()
{
	using namespace IronveilUIStyle;
	using namespace IronveilLootHUDDetail;
	FRowWidgets& Row = Rows.AddDefaulted_GetRef();
	UNearbyRowButton* Button = WidgetTree->ConstructWidget<UNearbyRowButton>(UNearbyRowButton::StaticClass());
	Button->SetReach(NearbyRowGap * 0.5f);
	Button->SetStyle(MakeRowStyle(ScrimColor.A));
	UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	// The item's tile: its picture on a ground in its level's colour.
	UOverlay* Tile = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	UBorder* Ground = MakeFill(WidgetTree, TextColor.CopyWithNewOpacity(NearbyTileTint));
	UOverlaySlot* GroundSlot = Tile->AddChildToOverlay(Ground);
	GroundSlot->SetHorizontalAlignment(HAlign_Fill);
	GroundSlot->SetVerticalAlignment(VAlign_Fill);
	UTextBlock* Glyph = MakeHudIcon(WidgetTree, IronveilIcons::PickUp, NearbyGlyphSize);
	UOverlaySlot* GlyphSlot = Tile->AddChildToOverlay(Glyph);
	GlyphSlot->SetHorizontalAlignment(HAlign_Center);
	GlyphSlot->SetVerticalAlignment(VAlign_Center);
	UImage* Picture = MakeItemPicture(WidgetTree);
	UOverlaySlot* PictureSlot = Tile->AddChildToOverlay(Picture);
	PictureSlot->SetHorizontalAlignment(HAlign_Center);
	PictureSlot->SetVerticalAlignment(VAlign_Center);
	UHorizontalBoxSlot* TileSlot = Line->AddChildToHorizontalBox(Sized(WidgetTree, Tile, NearbyTileWidth, NearbyTileHeight));
	TileSlot->SetVerticalAlignment(VAlign_Center);
	TileSlot->SetPadding(FMargin(4.f, 0.f, 12.f, 0.f));
	UVerticalBox* Texts = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBox* NameLine = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTextBlock* Name = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	NameLine->AddChildToHorizontalBox(Name)->SetVerticalAlignment(VAlign_Bottom);
	UTextBlock* Count = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	UHorizontalBoxSlot* CountSlot = NameLine->AddChildToHorizontalBox(Count);
	CountSlot->SetVerticalAlignment(VAlign_Bottom);
	CountSlot->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
	Texts->AddChildToVerticalBox(NameLine);
	UTextBlock* UpgradeMark = MakeHudIcon(WidgetTree, IronveilIcons::ArrowUp, 18.f, AccentColor);
	UHorizontalBoxSlot* UpgradeSlot = NameLine->AddChildToHorizontalBox(UpgradeMark);
	UpgradeSlot->SetVerticalAlignment(VAlign_Center);
	UpgradeSlot->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
	UTextBlock* Detail = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption);
	Texts->AddChildToVerticalBox(Detail)->SetPadding(FMargin(0.f, 1.f, 0.f, 0.f));
	// Long names and details stop short of the action, never under it.
	Texts->SetClipping(EWidgetClipping::ClipToBounds);
	UHorizontalBoxSlot* TextSlot = Line->AddChildToHorizontalBox(Texts);
	TextSlot->SetVerticalAlignment(VAlign_Center);
	TextSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	TextSlot->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
	// On the name's line, at its end, so the detail under it has the row's full width.
	UHorizontalBoxSlot* GapSlot = NameLine->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass()));
	GapSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UTextBlock* Action = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, AccentColor);
	UHorizontalBoxSlot* ActionSlot = NameLine->AddChildToHorizontalBox(Action);
	ActionSlot->SetVerticalAlignment(VAlign_Bottom);
	ActionSlot->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
	// No slot padding: the row is drawn exactly its size, so the list keeps clear of the middle of the view.
	if (UButtonSlot* RowSlot = Cast<UButtonSlot>(Button->AddChild(Sized(WidgetTree, Line, NearbyRowWidth, NearbyRowHeight))))
	{
		RowSlot->SetPadding(FMargin(0.f));
	}
	// The finger may be setting out to drag the list: a row is taken only by a tap that stays on it.
	Button->SetTouchMethod(EButtonTouchMethod::PreciseTap);
	Button->Index = Rows.Num() - 1;
	Button->OnTapped.BindUObject(this, &ThisClass::TakeRow);
	Button->OnClicked.AddDynamic(Button, &UNearbyRowButton::HandleClicked);
	Button->SetVisibility(ESlateVisibility::Collapsed);
	if (UScrollBoxSlot* ButtonSlot = Cast<UScrollBoxSlot>(RowScroll->AddChild(Button)))
	{
		ButtonSlot->SetHorizontalAlignment(HAlign_Left);
	}
	Row.Button = Button;
	Row.Tile = Tile;
	Row.Ground = Ground;
	Row.Picture = Picture;
	Row.Glyph = Glyph;
	Row.Name = Name;
	Row.Count = Count;
	Row.Detail = Detail;
	Row.Upgrade = UpgradeMark;
	Row.Action = Action;
	RowPickups.SetNum(Rows.Num());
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
		RowBoxSlot->SetPosition(bTouchLayout ? TouchListOffset : DesktopListOffset);
		ToastSlot->SetAnchors(bTouchLayout ? TouchToastAnchor : DesktopToastAnchor);
		ToastSlot->SetPosition(bTouchLayout ? TouchToastOffset : FVector2D::ZeroVector);
	}
	UpdateRows(View);
	ListOpacity = FMath::FInterpTo(ListOpacity, View.bAiming ? 0.f : (View.bQuiet ? NearbyQuietOpacity : NearbyOpacity), DeltaSeconds, NearbyFadeSpeed);
	RowBox->SetRenderOpacity(ListOpacity);
	UpdateToasts(View, DeltaSeconds);
	ToastBox->SetVisibility(View.bCovered ? ESlateVisibility::Hidden : ESlateVisibility::HitTestInvisible);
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

FBox2D ULootHUDWidget::GetTouchListBox(const FVector2D& AreaSize)
{
	using namespace IronveilLootHUDDetail;
	const FVector2D UpperRight(AreaSize.X + TouchListOffset.X, TouchListOffset.Y);
	const FVector2D Size(NearbyRowWidth + NearbyBarGutter, (RowsInSight + 1) * NearbyRowStep);
	return FBox2D(FVector2D(UpperRight.X - Size.X, UpperRight.Y), FVector2D(UpperRight.X, UpperRight.Y + Size.Y));
}

int32 ULootHUDWidget::GetFirstRow() const
{
	using namespace IronveilLootHUDDetail;
	// The scroll box keeps the place it was sent to even when rows are taken and it can no longer be that far down.
	return FMath::Clamp(FMath::RoundToInt32(RowScroll->GetScrollOffset() / NearbyRowStep), 0, FMath::Max(ListedRows - RowsInSight, 0));
}

int32 ULootHUDWidget::CountRowsBelow() const
{
	return FMath::Max(ListedRows - RowsInSight - GetFirstRow(), 0);
}

bool ULootHUDWidget::IsMarkedRowOutOfSight() const
{
	return bTouchLayout && MarkedRow != INDEX_NONE && (MarkedRow < GetFirstRow() || MarkedRow >= GetFirstRow() + RowsInSight);
}

void ULootHUDWidget::UpdateRows(const FLootHUDView& View)
{
	using namespace IronveilUIStyle;
	using namespace IronveilLootHUDDetail;
	bool bNewcomer = View.bHurt != bListedHurt;
	for (const FLootRowView& Row : View.Nearby)
	{
		bNewcomer |= !ListedItems.Contains(Row.Pickup);
	}
	if (bNewcomer)
	{
		RowScroll->ScrollToStart();
	}
	bListedHurt = View.bHurt;
	ListedItems.Reset();
	for (const FLootRowView& Row : View.Nearby)
	{
		ListedItems.Add(Row.Pickup);
	}
	// On PC there is no finger to scroll with: the first few, nearest and most wanted, are the list.
	const int32 Shown = View.bTouch ? View.Nearby.Num() : FMath::Min(View.Nearby.Num(), RowsInSight);
	ListedRows = Shown;
	MarkedRow = View.Nearby.IndexOfByPredicate([](const FLootRowView& Row) { return Row.bInteract; });
	while (Rows.Num() < Shown)
	{
		AddRow();
	}
	RowBox->SetVisibility(Shown > 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	RowWindow->SetMaxDesiredHeight(RowsInSight * NearbyRowStep);
	// Out of sight while aiming, so out of a thumb's way as well.
	const ESlateVisibility Touchable = View.bTouch && !View.bAiming ? ESlateVisibility::Visible : ESlateVisibility::HitTestInvisible;
	RowScroll->SetVisibility(Touchable);
	if (Shown > RowsInSight)
	{
		const int32 Below = CountRowsBelow();
		SetTextIfNew(MoreText, Below > 0 ? FText::Format(LOCTEXT("NearbyMore", "+{0} more"), Below) : LOCTEXT("NearbyBack", "Back to the first"));
		SetTextIfNew(MoreArrow, UIronveilUIResources::GetIconText(Below > 0 ? IronveilIcons::ArrowDown : IronveilIcons::ArrowUp));
	}
	MoreButton->SetVisibility(Shown > RowsInSight ? Touchable : ESlateVisibility::Collapsed);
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
		SetTextIfNew(Row.Name.Get(), Source.Name);
		SetTextIfNew(Row.Count.Get(), CountText(Source.Count));
		SetTextIfNew(Row.Detail.Get(), Source.Detail);
		if (Source.Glyph)
		{
			SetTextIfNew(Row.Glyph.Get(), UIronveilUIResources::GetIconText(Source.Glyph));
		}
		SetItemArt(Row.Picture.Get(), Row.Glyph.Get(), Source.Item, NearbyPictureBox);
		Row.Ground->SetBrushColor(Source.Tier.CopyWithNewOpacity(NearbyTileTint));
		Row.Upgrade->SetVisibility(Source.bUpgrade ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		// The accent marks the one that Interact takes, with the word its button has as well. Each row on a phone is a button of
		// its own too: another one that would swap says so, but quietly.
		const FText Verb = Source.bSwap ? LOCTEXT("Swap", "Swap") : LOCTEXT("Take", "Take");
		const bool bSaysVerb = Source.bInteract || (View.bTouch && Source.bSwap);
		SetTextIfNew(Row.Action.Get(), !bSaysVerb ? FText::GetEmpty() : View.bTouch ? Verb : FText::Format(LOCTEXT("ActionKey", "E  {0}"), Verb));
		SetColorIfNew(Row.Action.Get(), Source.bInteract ? AccentColor : TextColor.CopyWithNewOpacity(NearbyOtherSwapOpacity));
		if (Row.bUseless != Source.bUseless)
		{
			Row.bUseless = Source.bUseless;
			const float Strength = Source.bUseless ? NearbyUselessOpacity : 1.f;
			Button->SetStyle(MakeRowStyle(Source.bUseless ? NearbyUselessGround : ScrimColor.A));
			Row.Tile->SetRenderOpacity(Strength);
			for (UTextBlock* Words : { Row.Name.Get(), Row.Count.Get(), Row.Detail.Get() })
			{
				SetColorIfNew(Words, TextColor.CopyWithNewOpacity(Strength));
			}
		}
		Button->SetVisibility(Touchable);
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
	// One line: the pictogram in its level's colour, how many, the name, and a word when it was put on or made ready.
	UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Line->AddChildToHorizontalBox(MakeHudIcon(WidgetTree, Toast.Glyph ? Toast.Glyph : IronveilIcons::PickUp, 22.f, Toast.Tier))->SetVerticalAlignment(VAlign_Center);
	// Two sizes of words on one baseline: centred, the bigger amount would hang below the name.
	const auto AddWords = [this, Line](const FText& Words, ETextStyle Style, const FLinearColor& Color)
	{
		UTextBlock* Text = MakeHudText(WidgetTree, Words, Style, Color);
		UHorizontalBoxSlot* TextSlot = Line->AddChildToHorizontalBox(Text);
		TextSlot->SetVerticalAlignment(VAlign_Top);
		TextSlot->SetPadding(FMargin(10.f, ToastBaseline - Text->GetFont().Size * ToastBaselinePerPoint, 0.f, 0.f));
	};
	if (!Toast.Amount.IsEmpty())
	{
		AddWords(Toast.Amount, ETextStyle::NumberSmall, TextColor);
	}
	AddWords(Toast.Name, ETextStyle::Label, TextColor);
	if (!Toast.Tag.IsEmpty())
	{
		AddWords(Toast.Tag, ETextStyle::Label, AccentColor);
	}
	UOverlay* ShadedLine = MakeShaded(WidgetTree, Sized(WidgetTree, Line, 0.f, ToastLineHeight), LineShadeReach, LineShadeOpacity);
	UVerticalBoxSlot* LineSlot = ToastBox->AddChildToVerticalBox(ShadedLine);
	LineSlot->SetHorizontalAlignment(HAlign_Left);
	LineSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 4.f));
	Toasts.Add({ ShadedLine, 0.f });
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

bool ULootHUDWidget::IsUnderLockMarker(const FLootHUDView& View) const
{
	const FGeometry& Screen = GetCachedGeometry();
	const FVector2D ScreenSize(Screen.GetLocalSize());
	if (!View.LockMarker.IsSet() || Toasts.IsEmpty() || ScreenSize.X <= 0.0 || ScreenSize.Y <= 0.0)
	{
		return false;
	}
	const FGeometry& Notices = ToastBox->GetCachedGeometry();
	const FVector2D Low(Screen.AbsoluteToLocal(Notices.GetAbsolutePositionAtCoordinates(FVector2D::ZeroVector)));
	const FVector2D High(Screen.AbsoluteToLocal(Notices.GetAbsolutePositionAtCoordinates(FVector2D::UnitVector)));
	return FBox2D(Low / ScreenSize, High / ScreenSize).Intersect(View.LockMarker.GetValue());
}

void ULootHUDWidget::UpdateToasts(const FLootHUDView& View, float DeltaSeconds)
{
	using namespace IronveilLootHUDDetail;
	// The marker follows a thumb that lands far in; it is what that thumb looks for, the notices can wait.
	ToastOpacity = FMath::FInterpTo(ToastOpacity, IsUnderLockMarker(View) ? ToastUnderMarkerOpacity : 1.f, DeltaSeconds, ToastFadeSpeed);
	ToastBox->SetRenderOpacity(ToastOpacity);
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

void ULootHUDWidget::HandleMore()
{
	using namespace IronveilLootHUDDetail;
	const int32 Below = CountRowsBelow();
	if (Below <= 0)
	{
		RowScroll->ScrollToStart();
		return;
	}
	// The last three stay together: a page that holds one row alone would look like the end of something else.
	RowScroll->SetScrollOffset((GetFirstRow() + FMath::Min(Below, RowsInSight)) * NearbyRowStep);
}

#undef LOCTEXT_NAMESPACE
