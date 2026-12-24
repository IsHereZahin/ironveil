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
	// Wide enough for an item's second line ("Fits your Marksman Rifle"), and tall enough for a thumb
	// (IronveilUIStyle::MinTouchTarget).
	constexpr float NearbyRowWidth = 372.f;
	constexpr float NearbyRowHeight = 68.f;
	constexpr float NearbyRowGap = 8.f;
	/** Beside the rows, for the bar of a list that scrolls; always there, so the rows never shift. */
	constexpr float NearbyBarGutter = IronveilUIStyle::ScrollBarWidth + IronveilUIStyle::ScrollBarGap;
	/** How much of the next row shows under the last whole one: cut at a row's edge, the list looked finished. */
	constexpr float NearbyPeek = 0.5f;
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
	constexpr float ToastSeconds = 2.8f;
	constexpr float ToastFadeSeconds = 0.5f;
	constexpr int32 MaxToasts = 4;
	/** Where the words of a toast stand in its line, and how far down its own line of text a face has its baseline, a point. */
	constexpr float ToastBaseline = 26.5f;
	constexpr float ToastBaselinePerPoint = 4.f / 3.f;
	/** One step for every notice, whether it carries a number or not. */
	constexpr float ToastLineHeight = 36.f;
	// Where the list and the notices sit: on PC by the crosshair; on a phone to the left of the touch HUD's settings,
	// scoreboard and menu column beside the minimap, under the compass and clear of the fire buttons and the middle of
	// the view. Both layers anchor in the safe area, so a screen notch moves the list and the column together.
	const FAnchors TouchListAnchor(1.f, 0.f);
	const FVector2D TouchListAlignment(1.f, 0.f);
	const FVector2D TouchListOffset(-(UMapHUDWidget::MinimapOffset.X + UMapHUDWidget::MinimapSize + 12.f + 76.f + 16.f - NearbyBarGutter), 84.f);
	const FAnchors DesktopListAnchor(0.64f, 0.42f);
	const FAnchors TouchToastAnchor(0.17f, 0.3f);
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
		TEXT("Taps \"+N more\" or \"Show fewer\" under the Nearby list, for unattended test runs."),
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
	MoreButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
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
	if (UButtonSlot* MoreSlot = Cast<UButtonSlot>(MoreButton->AddChild(Sized(WidgetTree, MoreLine, NearbyRowWidth, MinTouchTarget))))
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
	// No slot padding: the row is exactly its size, so the list keeps clear of the middle of the view.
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
		ButtonSlot->SetPadding(FMargin(0.f, 0.f, 0.f, NearbyRowGap));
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
		RowBoxSlot->SetPosition(bTouchLayout ? TouchListOffset : FVector2D::ZeroVector);
		ToastSlot->SetAnchors(bTouchLayout ? TouchToastAnchor : DesktopToastAnchor);
	}
	UpdateRows(View);
	ListOpacity = FMath::FInterpTo(ListOpacity, View.bAiming ? 0.f : (View.bQuiet ? NearbyQuietOpacity : NearbyOpacity), DeltaSeconds, NearbyFadeSpeed);
	RowBox->SetRenderOpacity(ListOpacity);
	UpdateToasts(DeltaSeconds);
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

void ULootHUDWidget::UpdateRows(const FLootHUDView& View)
{
	using namespace IronveilUIStyle;
	using namespace IronveilLootHUDDetail;
	bListOpen = bListOpen && View.bTouch && View.Nearby.Num() > ClosedRows;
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
	const int32 Shown = View.bTouch ? View.Nearby.Num() : FMath::Min(View.Nearby.Num(), ClosedRows);
	while (Rows.Num() < Shown)
	{
		AddRow();
	}
	RowBox->SetVisibility(Shown > 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	const int32 WholeRows = bListOpen ? OpenRows : ClosedRows;
	RowWindow->SetMaxDesiredHeight(WholeRows * (NearbyRowHeight + NearbyRowGap) + (Shown > WholeRows ? NearbyRowHeight * NearbyPeek : 0.f));
	// Out of sight while aiming, so out of a thumb's way as well.
	const ESlateVisibility Touchable = View.bTouch && !View.bAiming ? ESlateVisibility::Visible : ESlateVisibility::HitTestInvisible;
	RowScroll->SetVisibility(Touchable);
	if (Shown > ClosedRows)
	{
		SetTextIfNew(MoreText, bListOpen ? LOCTEXT("NearbyFewer", "Show fewer") : FText::Format(LOCTEXT("NearbyMore", "+{0} more"), Shown - ClosedRows));
		SetTextIfNew(MoreArrow, UIronveilUIResources::GetIconText(bListOpen ? IronveilIcons::ArrowUp : IronveilIcons::ArrowDown));
	}
	MoreButton->SetVisibility(Shown > ClosedRows ? Touchable : ESlateVisibility::Collapsed);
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
		// A row on a phone is its own button, and only a swap needs a word; on PC the marked row is what Interact takes.
		const FText Verb = Source.bSwap ? LOCTEXT("Swap", "Swap") : LOCTEXT("Take", "Take");
		SetTextIfNew(Row.Action.Get(), View.bTouch ? (Source.bSwap ? Verb : FText::GetEmpty()) : (Source.bInteract ? FText::Format(LOCTEXT("ActionKey", "E  {0}"), Verb) : FText::GetEmpty()));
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

void ULootHUDWidget::HandleMore()
{
	bListOpen = !bListOpen;
	if (!bListOpen)
	{
		RowScroll->ScrollToStart();
	}
}

#undef LOCTEXT_NAMESPACE
