#include "UI/LootBoxWidget.h"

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
#include "InputCoreTypes.h"
#include "Items/AmmoDefinition.h"
#include "Items/ArmorDefinition.h"
#include "Items/BackpackDefinition.h"
#include "Items/HealingDefinition.h"
#include "Items/ItemDefinition.h"
#include "Items/ThrowableDefinition.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"
#include "Weapons/WeaponDefinition.h"

#define LOCTEXT_NAMESPACE "IronveilLootBox"

namespace
{
	constexpr float PanelWidth = 560.f;
	constexpr float RowHeight = 58.f;

	TCHAR GlyphFor(const UItemDefinition& Item)
	{
		if (const UWeaponDefinition* Weapon = Cast<UWeaponDefinition>(&Item))
		{
			return IronveilIcons::ForWeapon(Weapon->Presentation.HudIcon);
		}
		if (Item.IsA<UAmmoDefinition>())
		{
			return IronveilIcons::Fire;
		}
		if (Item.IsA<UHealingDefinition>())
		{
			return IronveilIcons::Medkit;
		}
		if (Item.IsA<UThrowableDefinition>())
		{
			return IronveilIcons::Grenade;
		}
		if (Item.IsA<UBackpackDefinition>())
		{
			return IronveilIcons::Backpack;
		}
		if (Item.IsA<UArmorDefinition>())
		{
			return IronveilIcons::Shield;
		}
		return IronveilIcons::PickUp;
	}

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
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
	WidgetTree->RootWidget = Root;
	// A dim over the game, so the list reads at a glance.
	AddFullScreen(Root, MakeFill(WidgetTree, FLinearColor(0.f, 0.f, 0.f, 0.35f)));
	UCanvasPanel* Safe = AddSafeCanvas(WidgetTree, Root);

	UBorder* Panel = MakePanel(WidgetTree, EPanelStyle::Card);
	Panel->SetPadding(FMargin(22.f, 18.f, 22.f, 20.f));
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Panel->SetContent(Column);

	// The header: an accent bar, the title, and Close on the right.
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UHorizontalBoxSlot* BarSlot = Header->AddChildToHorizontalBox(Sized(WidgetTree, MakeFill(WidgetTree, AccentColor), 4.f, 30.f));
	BarSlot->SetVerticalAlignment(VAlign_Center);
	BarSlot->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
	Title = MakeText(WidgetTree, LOCTEXT("Supplies", "Supplies"), ETextStyle::Heading);
	UHorizontalBoxSlot* TitleSlot = Header->AddChildToHorizontalBox(Title);
	TitleSlot->SetVerticalAlignment(VAlign_Center);
	TitleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UButton* Close = MakeButton(WidgetTree, LOCTEXT("Close", "Close"), EButtonStyle::Secondary, 0, 120.f);
	Close->OnClicked.AddDynamic(this, &ThisClass::HandleClose);
	Header->AddChildToHorizontalBox(Close)->SetVerticalAlignment(VAlign_Center);
	Column->AddChildToVerticalBox(Header);
	UVerticalBoxSlot* RuleSlot = Column->AddChildToVerticalBox(Sized(WidgetTree, MakeFill(WidgetTree, Lighten(PanelColor, 0.2f)), 0.f, 1.f));
	RuleSlot->SetPadding(FMargin(0.f, 14.f, 0.f, 8.f));

	Rows = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Column->AddChildToVerticalBox(Rows);
	AddToCanvas(Safe, Sized(WidgetTree, Panel, PanelWidth, 0.f), FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);
}

void ULootBoxWidget::Refresh(const FString& FallenName, const TArray<FItemGrant>& Contents)
{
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
	for (int32 Index = 0; Index < Contents.Num(); ++Index)
	{
		const FItemGrant& Entry = Contents[Index];
		const UItemDefinition* Item = Entry.Item ? GetDefault<UItemDefinition>(Entry.Item) : nullptr;
		if (!Item)
		{
			continue;
		}
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UHorizontalBoxSlot* IconSlot = Row->AddChildToHorizontalBox(Sized(WidgetTree, MakeIcon(WidgetTree, GlyphFor(*Item), 30.f, TextColor), 64.f, RowHeight));
		IconSlot->SetVerticalAlignment(VAlign_Center);
		UHorizontalBoxSlot* NameSlot = Row->AddChildToHorizontalBox(MakeText(WidgetTree, Item->DisplayName, ETextStyle::Label, TextColor));
		NameSlot->SetVerticalAlignment(VAlign_Center);
		NameSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		UHorizontalBoxSlot* CountSlot = Row->AddChildToHorizontalBox(MakeText(WidgetTree, FText::Format(LOCTEXT("Count", "x{0}"), FText::AsNumber(Entry.Count)), ETextStyle::NumberSmall, MutedTextColor));
		CountSlot->SetVerticalAlignment(VAlign_Center);
		CountSlot->SetPadding(FMargin(12.f, 0.f, 16.f, 0.f));
		UButton* Take = MakeButton(WidgetTree, LOCTEXT("Take", "Take"), EButtonStyle::Primary, 0, 110.f);
		ULootRowHandler* Handler = NewObject<ULootRowHandler>(this);
		Handler->Index = Index;
		Handler->Owner = this;
		Take->OnClicked.AddDynamic(Handler, &ULootRowHandler::HandleClicked);
		Handlers.Add(Handler);
		Row->AddChildToHorizontalBox(Take)->SetVerticalAlignment(VAlign_Center);
		UVerticalBoxSlot* RowSlot = Rows->AddChildToVerticalBox(Row);
		RowSlot->SetPadding(FMargin(0.f, 4.f));
	}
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
