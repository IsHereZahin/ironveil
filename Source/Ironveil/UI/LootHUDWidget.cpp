#include "UI/LootHUDWidget.h"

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
	/** Weapons' pictures are twice as wide as high. */
	constexpr float NearbyTileWidth = 84.f;
	constexpr float NearbyTileHeight = 60.f;
	const FVector2D NearbyPictureBox(84.f, 52.f);
	constexpr float NearbyGlyphSize = 34.f;
	constexpr float NearbyEdgeHeight = 2.f;
	/** The list as the player moves about, and while they shoot. */
	constexpr float NearbyOpacity = 0.95f;
	constexpr float NearbyQuietOpacity = 0.35f;
	constexpr float NearbyUselessOpacity = 0.7f;
	constexpr float NearbyFadeSpeed = 12.f;
	constexpr float ToastSeconds = 2.8f;
	constexpr float ToastFadeSeconds = 0.5f;
	constexpr int32 MaxToasts = 4;
	// Where the list and the notices sit: on PC by the crosshair; on a phone to the left of the touch HUD's settings,
	// scoreboard and menu column beside the minimap, under the compass and clear of the fire buttons and the middle of
	// the view. Both layers anchor in the safe area, so a screen notch moves the list and the column together.
	const FAnchors TouchListAnchor(1.f, 0.f);
	const FVector2D TouchListAlignment(1.f, 0.f);
	const FVector2D TouchListOffset(-(UMapHUDWidget::MinimapOffset.X + UMapHUDWidget::MinimapSize + 12.f + 76.f + 16.f), 84.f);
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
		TEXT("Taps the \"+N more\" row under the Nearby list, for unattended test runs."),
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
	for (int32 Index = 0; Index < MaxRows; ++Index)
	{
		FRowWidgets& Row = Rows.AddDefaulted_GetRef();
		UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
		FButtonStyle Style;
		// The whole row stands on shade, words and all: white letters alone are lost on dry grass.
		Style.Normal = MakeRoundedBrush(ScrimColor, SmallCornerRadius);
		Style.Hovered = Style.Normal;
		Style.Disabled = Style.Normal;
		Style.Pressed = MakeRoundedBrush(PanelRaisedColor, SmallCornerRadius, TextColor.CopyWithNewOpacity(0.6f), 1.5f);
		Style.NormalPadding = FMargin(0.f);
		Style.PressedPadding = FMargin(0.f);
		Button->SetStyle(Style);
		UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		// The item's tile: its picture standing on a line in its level's colour.
		UOverlay* Tile = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
		UTextBlock* Glyph = MakeHudIcon(WidgetTree, IronveilIcons::PickUp, NearbyGlyphSize);
		UOverlaySlot* GlyphSlot = Tile->AddChildToOverlay(Glyph);
		GlyphSlot->SetHorizontalAlignment(HAlign_Center);
		GlyphSlot->SetVerticalAlignment(VAlign_Center);
		UImage* Picture = MakeItemPicture(WidgetTree);
		UOverlaySlot* PictureSlot = Tile->AddChildToOverlay(Picture);
		PictureSlot->SetHorizontalAlignment(HAlign_Center);
		PictureSlot->SetVerticalAlignment(VAlign_Center);
		UBorder* Edge = MakeFill(WidgetTree, TextColor);
		UOverlaySlot* EdgeSlot = Tile->AddChildToOverlay(Sized(WidgetTree, Edge, 0.f, NearbyEdgeHeight));
		EdgeSlot->SetHorizontalAlignment(HAlign_Fill);
		EdgeSlot->SetVerticalAlignment(VAlign_Bottom);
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
		switch (Index)
		{
		case 0: Button->OnClicked.AddDynamic(this, &ThisClass::HandleRow0); break;
		case 1: Button->OnClicked.AddDynamic(this, &ThisClass::HandleRow1); break;
		case 2: Button->OnClicked.AddDynamic(this, &ThisClass::HandleRow2); break;
		case 3: Button->OnClicked.AddDynamic(this, &ThisClass::HandleRow3); break;
		case 4: Button->OnClicked.AddDynamic(this, &ThisClass::HandleRow4); break;
		default: Button->OnClicked.AddDynamic(this, &ThisClass::HandleRow5); break;
		}
		Button->SetVisibility(ESlateVisibility::Collapsed);
		RowBox->AddChildToVerticalBox(Button)->SetPadding(FMargin(0.f, 0.f, 0.f, NearbyRowGap));
		Row.Button = Button;
		Row.Content = Line;
		Row.Edge = Edge;
		Row.Picture = Picture;
		Row.Glyph = Glyph;
		Row.Name = Name;
		Row.Count = Count;
		Row.Detail = Detail;
		Row.Upgrade = UpgradeMark;
		Row.Action = Action;
	}
	MoreText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	MoreButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
	// On the rows' own ground, with an arrow: bare words over grass did not look like something to tap.
	FButtonStyle MoreStyle;
	MoreStyle.Normal = MakeRoundedBrush(ScrimColor, SmallCornerRadius);
	MoreStyle.Hovered = MoreStyle.Normal;
	MoreStyle.Disabled = MoreStyle.Normal;
	MoreStyle.Pressed = MakeRoundedBrush(PanelRaisedColor, SmallCornerRadius, TextColor.CopyWithNewOpacity(0.6f), 1.5f);
	MoreStyle.NormalPadding = FMargin(0.f);
	MoreStyle.PressedPadding = FMargin(0.f);
	MoreButton->SetStyle(MoreStyle);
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
	RowBox->AddChildToVerticalBox(MoreButton);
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
	uint32 Listed = View.bHurt ? 1 : 0;
	for (const FLootRowView& Row : View.Nearby)
	{
		Listed += GetTypeHash(Row.Pickup);
	}
	if (Listed != ListedItems)
	{
		ListedItems = Listed;
		ListPage = 0;
	}
	// A long list turns over a screenful at a time; one that has grown shorter falls back to its last.
	ListPage = bListOpen ? FMath::Clamp(ListPage, 0, (View.Nearby.Num() - 1) / MaxRows) : 0;
	const int32 First = ListPage * MaxRows;
	const int32 Shown = FMath::Min(View.Nearby.Num() - First, bListOpen ? MaxRows : ClosedRows);
	RowBox->SetVisibility(Shown > 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (Shown > 0)
	{
		const int32 Following = View.Nearby.Num() - First - Shown;
		bMoreFollow = Following > 0;
		SetTextIfNew(MoreText, bMoreFollow ? FText::Format(LOCTEXT("NearbyMore", "+{0} more"), Following) : LOCTEXT("NearbyFewer", "Show fewer"));
		SetTextIfNew(MoreArrow, UIronveilUIResources::GetIconText(bMoreFollow ? IronveilIcons::ArrowDown : IronveilIcons::ArrowUp));
		// A keyboard has nothing to open the list with, so there the line would only be a tease.
		MoreButton->SetVisibility(View.bTouch && (bListOpen || bMoreFollow)
			? (View.bAiming ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Visible)
			: ESlateVisibility::Collapsed);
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
		const FLootRowView& Source = View.Nearby[First + Index];
		RowPickups[Index] = Source.Pickup;
		SetTextIfNew(Row.Name.Get(), Source.Name);
		SetTextIfNew(Row.Count.Get(), CountText(Source.Count));
		SetTextIfNew(Row.Detail.Get(), Source.Detail);
		if (Source.Glyph)
		{
			SetTextIfNew(Row.Glyph.Get(), UIronveilUIResources::GetIconText(Source.Glyph));
		}
		SetItemArt(Row.Picture.Get(), Row.Glyph.Get(), Source.Item, NearbyPictureBox);
		Row.Edge->SetBrushColor(Source.Tier);
		Row.Upgrade->SetVisibility(Source.bUpgrade ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		// A row on a phone is its own button, and only a swap needs a word; on PC the marked row is what Interact takes.
		const FText Verb = Source.bSwap ? LOCTEXT("Swap", "Swap") : LOCTEXT("Take", "Take");
		SetTextIfNew(Row.Action.Get(), View.bTouch ? (Source.bSwap ? Verb : FText::GetEmpty()) : (Source.bInteract ? FText::Format(LOCTEXT("ActionKey", "E  {0}"), Verb) : FText::GetEmpty()));
		Row.Content->SetRenderOpacity(Source.bUseless ? NearbyUselessOpacity : 1.f);
		// Out of sight while aiming, so out of a thumb's way as well.
		Button->SetVisibility(View.bTouch && !View.bAiming ? ESlateVisibility::Visible : ESlateVisibility::HitTestInvisible);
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
	const auto AddToLine = [Line](UWidget* Child, float Gap)
	{
		UHorizontalBoxSlot* ChildSlot = Line->AddChildToHorizontalBox(Child);
		ChildSlot->SetVerticalAlignment(VAlign_Center);
		ChildSlot->SetPadding(FMargin(Gap, 0.f, 0.f, 0.f));
	};
	AddToLine(MakeHudIcon(WidgetTree, Toast.Glyph ? Toast.Glyph : IronveilIcons::PickUp, 22.f, Toast.Tier), 0.f);
	if (!Toast.Amount.IsEmpty())
	{
		AddToLine(MakeHudText(WidgetTree, Toast.Amount, ETextStyle::NumberSmall), 10.f);
	}
	AddToLine(MakeHudText(WidgetTree, Toast.Name, ETextStyle::Label), 10.f);
	if (!Toast.Tag.IsEmpty())
	{
		AddToLine(MakeHudText(WidgetTree, Toast.Tag, ETextStyle::Label, AccentColor), 10.f);
	}
	UOverlay* ShadedLine = MakeShaded(WidgetTree, Line, LineShadeReach, LineShadeOpacity);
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

void ULootHUDWidget::HandleRow0() { TakeRow(0); }
void ULootHUDWidget::HandleRow1() { TakeRow(1); }
void ULootHUDWidget::HandleRow2() { TakeRow(2); }
void ULootHUDWidget::HandleRow3() { TakeRow(3); }
void ULootHUDWidget::HandleRow4() { TakeRow(4); }
void ULootHUDWidget::HandleRow5() { TakeRow(5); }

void ULootHUDWidget::HandleMore()
{
	if (bListOpen && bMoreFollow)
	{
		++ListPage;
		return;
	}
	bListOpen = !bListOpen;
	ListPage = 0;
}

#undef LOCTEXT_NAMESPACE
