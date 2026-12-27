#include "UI/GearWidgets.h"

#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/IronveilHUDWidget.h"
#include "UI/ItemPresentation.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"

#define LOCTEXT_NAMESPACE "IronveilGearWidgets"

// A named namespace: the module builds in unity mode, where other files keep helpers of the same names.
namespace IronveilGearWidgetsDetail
{
	constexpr float MagazineLineHeight = 3.f;
	/** The last quarter of a magazine reads amber, from the same round on as the reload button's line (IronveilTouchRules). */
	constexpr float LowAmmoShare = 0.25f;
	/** The carried weapon: how wide its card is beside the one in hand, and how bright. */
	constexpr float CarriedOpacity = 0.78f;
	constexpr int32 MaxAttachmentIcons = 5;

	USizeBox* MakeSizedBox(UWidgetTree* Tree, UWidget* Child, const FVector2D& BoxSize)
	{
		USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		if (BoxSize.X > 0.f)
		{
			Box->SetWidthOverride(BoxSize.X);
		}
		if (BoxSize.Y > 0.f)
		{
			Box->SetHeightOverride(BoxSize.Y);
		}
		Box->AddChild(Child);
		return Box;
	}

	FSlateFontInfo SizedFont(IronveilUIStyle::ETextStyle Style, float Size)
	{
		FSlateFontInfo Font = IronveilUIStyle::GetFont(Style);
		Font.Size = Size;
		return Font;
	}

	/**
	 * The colour a magazine reads in: amber in its last quarter; empty, the accent of the reload button that asks to be
	 * pressed, or its amber while something else asks louder (bQuiet); red only with nothing left to load, when no press helps any more.
	 */
	FLinearColor AmmoColor(const FIronveilWeaponSlotView& View, int32 MagazineSize, const FLinearColor& Normal, bool bQuiet)
	{
		using namespace IronveilUIStyle;
		if (View.MagazineAmmo <= 0)
		{
			return View.ReserveAmmo <= 0 ? DangerColor : bQuiet ? CriticalColor : AccentColor;
		}
		return View.MagazineAmmo <= MagazineSize * LowAmmoShare ? CriticalColor : Normal;
	}

	/**
	 * Lays a weapon's silhouette over Layers at the right. A silhouette is wide and short in its square glyph, so the
	 * glyph stands taller than the card: the slot's negative padding lets it, and keeps the silhouette in the middle.
	 */
	void AddSilhouette(UOverlay* Layers, UTextBlock* Icon, float CardHeight, float Lift)
	{
		constexpr float UnitsPerPoint = 96.f / 72.f;
		const float Overhang = FMath::Max(Icon->GetFont().Size * UnitsPerPoint - CardHeight, 0.f) * 0.5f;
		UOverlaySlot* IconSlot = Layers->AddChildToOverlay(Icon);
		IconSlot->SetHorizontalAlignment(HAlign_Right);
		IconSlot->SetVerticalAlignment(VAlign_Center);
		IconSlot->SetPadding(FMargin(0.f, -Overhang - Lift, 0.f, -Overhang + Lift));
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// UWeaponCardWidget

void UWeaponCardWidget::Setup(const FVector2D& CardSize)
{
	using namespace IronveilGearWidgetsDetail;
	Size = CardSize;

	UOverlay* States = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	InHandPanel = BuildInHand(CardSize);
	CarriedPanel = BuildCarried(CardSize);
	for (UWidget* Panel : { InHandPanel.Get(), CarriedPanel.Get() })
	{
		UOverlaySlot* PanelSlot = States->AddChildToOverlay(Panel);
		PanelSlot->SetHorizontalAlignment(HAlign_Fill);
		PanelSlot->SetVerticalAlignment(VAlign_Fill);
	}
	Sized = MakeSizedBox(WidgetTree, States, CardSize);
	Sized->SetRenderTransformPivot(FVector2D(0.5f));
	WidgetTree->RootWidget = Sized;
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

UWidget* UWeaponCardWidget::BuildInHand(const FVector2D& CardSize)
{
	using namespace IronveilGearWidgetsDetail;
	using namespace IronveilUIStyle;

	UOverlay* Layers = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());

	WeaponIcon = MakeHudIcon(WidgetTree, IronveilIcons::Rifle, CardSize.Y * 1.2f);
	AddSilhouette(Layers, WeaponIcon, CardSize.Y, CardSize.Y * 0.14f);

	// The count, and beside it the reserve over the fire mode, all standing on the magazine's line.
	UHorizontalBox* Counts = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	MagazineText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Number);
	Counts->AddChildToHorizontalBox(MagazineText)->SetVerticalAlignment(VAlign_Bottom);
	UVerticalBox* Beside = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	ReserveText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	ReserveText->SetFont(SizedFont(ETextStyle::NumberSmall, 19.f));
	ApplyHudEdge(ReserveText);
	Beside->AddChildToVerticalBox(ReserveText);
	TagText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption);
	Beside->AddChildToVerticalBox(TagText)->SetPadding(FMargin(0.f, -3.f, 0.f, 0.f));
	UHorizontalBoxSlot* BesideSlot = Counts->AddChildToHorizontalBox(Beside);
	BesideSlot->SetVerticalAlignment(VAlign_Bottom);
	BesideSlot->SetPadding(FMargin(10.f, 0.f, 0.f, 9.f));
	UOverlaySlot* CountsSlot = Layers->AddChildToOverlay(Counts);
	CountsSlot->SetHorizontalAlignment(HAlign_Left);
	CountsSlot->SetVerticalAlignment(VAlign_Bottom);
	CountsSlot->SetPadding(FMargin(0.f, 0.f, 0.f, MagazineLineHeight));

	UHorizontalBox* Attachments = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	for (int32 Index = 0; Index < MaxAttachmentIcons; ++Index)
	{
		UTextBlock* Glyph = MakeHudIcon(WidgetTree, IronveilIcons::RedDot, 26.f);
		Attachments->AddChildToHorizontalBox(Glyph)->SetPadding(FMargin(4.f, 0.f, 0.f, 0.f));
		Glyph->SetVisibility(ESlateVisibility::Collapsed);
		AttachmentIcons.Add(Glyph);
	}
	UOverlaySlot* AttachmentSlot = Layers->AddChildToOverlay(Attachments);
	AttachmentSlot->SetHorizontalAlignment(HAlign_Right);
	AttachmentSlot->SetVerticalAlignment(VAlign_Bottom);
	AttachmentSlot->SetPadding(FMargin(0.f, 0.f, 2.f, MagazineLineHeight + 2.f));

	MagazineBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	StyleProgressBar(MagazineBar, BarTrackColor);
	UOverlaySlot* BarSlot = Layers->AddChildToOverlay(MakeSizedBox(WidgetTree, MagazineBar, FVector2D(0.f, MagazineLineHeight)));
	BarSlot->SetHorizontalAlignment(HAlign_Fill);
	BarSlot->SetVerticalAlignment(VAlign_Bottom);
	return Layers;
}

UWidget* UWeaponCardWidget::BuildCarried(const FVector2D& CardSize)
{
	using namespace IronveilGearWidgetsDetail;
	using namespace IronveilUIStyle;

	UOverlay* Layers = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	CarriedIcon = MakeHudIcon(WidgetTree, IronveilIcons::Pistol, CardSize.Y * 0.92f);
	AddSilhouette(Layers, CarriedIcon, CardSize.Y, 0.f);
	CarriedCount = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	UOverlaySlot* CountSlot = Layers->AddChildToOverlay(CarriedCount);
	CountSlot->SetHorizontalAlignment(HAlign_Left);
	// On the silhouette's own middle line.
	CountSlot->SetVerticalAlignment(VAlign_Center);
	Layers->SetRenderOpacity(CarriedOpacity);
	return Layers;
}

void UWeaponCardWidget::SetView(const FIronveilWeaponSlotView& View, bool bReloading, float ReloadProgress, bool bQuiet)
{
	using namespace IronveilGearWidgetsDetail;
	using namespace IronveilUIStyle;
	if (!Sized)
	{
		return;
	}
	if (!ShownActive.IsSet() || ShownActive.GetValue() != View.bActive)
	{
		ShownActive = View.bActive;
		Sized->SetWidthOverride(View.bActive ? Size.X : FMath::RoundToFloat(Size.X * CarriedWidthShare));
		InHandPanel->SetVisibility(View.bActive ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		CarriedPanel->SetVisibility(View.bActive ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (View.Icon && View.Icon != ShownIcon)
	{
		ShownIcon = View.Icon;
		WeaponIcon->SetText(UIronveilUIResources::GetIconText(View.Icon));
		CarriedIcon->SetText(UIronveilUIResources::GetIconText(View.Icon));
	}
	if (View.bActive)
	{
		UpdateInHand(View, bReloading, ReloadProgress, bQuiet);
	}
	else
	{
		SetTextIfNew(CarriedCount, FText::AsNumber(View.MagazineAmmo));
		// No press loads a weapon on the back: with rounds to spare it only warns.
		SetColorIfNew(CarriedCount, View.MagazineAmmo > 0 ? TextColor : View.ReserveAmmo > 0 ? CriticalColor : DangerColor);
	}
}

void UWeaponCardWidget::SetCalling(bool bCalling)
{
	if (CarriedPanel)
	{
		CarriedPanel->SetRenderOpacity(bCalling ? 1.f : IronveilGearWidgetsDetail::CarriedOpacity);
	}
}

void UWeaponCardWidget::UpdateInHand(const FIronveilWeaponSlotView& View, bool bReloading, float ReloadProgress, bool bQuiet)
{
	using namespace IronveilGearWidgetsDetail;
	using namespace IronveilUIStyle;
	const int32 MagazineSize = FMath::Max(View.MagazineSize, View.MagazineAmmo);

	SetTextIfNew(MagazineText, FText::AsNumber(View.MagazineAmmo));
	SetColorIfNew(MagazineText, AmmoColor(View, MagazineSize, TextColor, bQuiet));
	SetTextIfNew(ReserveText, FText::AsNumber(View.ReserveAmmo));
	SetColorIfNew(ReserveText, View.ReserveAmmo > 0 ? TextColor : View.MagazineAmmo > 0 ? CriticalColor : DangerColor);

	// Under the reserve: how it fires, or what needs doing.
	FText Tag = View.FireMode.IsEmpty() ? View.Calibre : View.FireMode;
	FLinearColor TagColor = TextColor;
	if (bReloading)
	{
		Tag = LOCTEXT("Reloading", "Reloading");
		TagColor = AccentColor;
	}
	else if (View.MagazineAmmo == 0)
	{
		Tag = View.ReserveAmmo > 0 ? LOCTEXT("Reload", "Reload") : LOCTEXT("NoRounds", "No rounds");
		TagColor = AmmoColor(View, MagazineSize, TextColor, bQuiet);
	}
	SetTextIfNew(TagText, Tag);
	SetColorIfNew(TagText, TagColor);

	if (View.AttachmentGlyphs != ShownAttachments)
	{
		ShownAttachments = View.AttachmentGlyphs;
		for (int32 Index = 0; Index < AttachmentIcons.Num(); ++Index)
		{
			const bool bShown = ShownAttachments.IsValidIndex(Index);
			AttachmentIcons[Index]->SetVisibility(bShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			if (bShown)
			{
				AttachmentIcons[Index]->SetText(UIronveilUIResources::GetIconText(ShownAttachments[Index]));
			}
		}
	}

	const float Loaded = MagazineSize > 0 ? static_cast<float>(View.MagazineAmmo) / MagazineSize : 0.f;
	MagazineBar->SetPercent(bReloading ? FMath::Clamp(ReloadProgress, 0.f, 1.f) : Loaded);
	MagazineBar->SetFillColorAndOpacity(bReloading ? AccentColor : AmmoColor(View, MagazineSize, AccentColor, bQuiet));
}

// ---------------------------------------------------------------------------------------------------------------------
// UGearStatusWidget

void UGearStatusWidget::Setup(float ChipHeight, bool bWithBag)
{
	using namespace IronveilGearWidgetsDetail;
	bShowsBag = bWithBag;
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Row->AddChildToHorizontalBox(MakeChip(Helmet, IronveilIcons::Helmet, ChipHeight, true))->SetPadding(FMargin(0.f, 0.f, 14.f, 0.f));
	Row->AddChildToHorizontalBox(MakeChip(Vest, IronveilIcons::Shield, ChipHeight, true))->SetPadding(FMargin(0.f, 0.f, bWithBag ? 14.f : 0.f, 0.f));
	if (bWithBag)
	{
		Row->AddChildToHorizontalBox(MakeChip(Bag, IronveilIcons::Backpack, ChipHeight, false));
	}
	WidgetTree->RootWidget = Row;
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

UWidget* UGearStatusWidget::MakeChip(FChip& Chip, TCHAR Glyph, float Height, bool bWithBar)
{
	using namespace IronveilGearWidgetsDetail;
	using namespace IronveilUIStyle;
	UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UTextBlock* Icon = MakeHudIcon(WidgetTree, Glyph, Height * 0.6f);
	Column->AddChildToVerticalBox(Icon)->SetHorizontalAlignment(HAlign_Center);
	UProgressBar* Bar = nullptr;
	if (bWithBar)
	{
		Bar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
		StyleProgressBar(Bar, BarTrackColor);
		Column->AddChildToVerticalBox(MakeSizedBox(WidgetTree, Bar, FVector2D(Height * 0.8f, 3.f)))->SetPadding(FMargin(0.f, 3.f, 0.f, 0.f));
	}
	Line->AddChildToHorizontalBox(Column)->SetVerticalAlignment(VAlign_Center);
	UTextBlock* Level = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	Level->SetFont(SizedFont(ETextStyle::NumberSmall, FMath::Max(Height * 0.42f, MinTextSize)));
	ApplyHudEdge(Level);
	UHorizontalBoxSlot* LevelSlot = Line->AddChildToHorizontalBox(Level);
	LevelSlot->SetVerticalAlignment(VAlign_Center);
	LevelSlot->SetPadding(FMargin(4.f, 0.f, 0.f, 0.f));
	Chip.Icon = Icon;
	Chip.Level = Level;
	Chip.Bar = Bar;
	return Line;
}

void UGearStatusWidget::SetView(int32 HelmetLevel, float HelmetLeft, int32 VestLevel, float VestLeft, int32 BagLevel)
{
	using namespace IronveilGearWidgetsDetail;
	UpdateChip(Helmet, HelmetLevel, HelmetLeft);
	UpdateChip(Vest, VestLevel, VestLeft);
	if (bShowsBag)
	{
		UpdateChip(Bag, BagLevel, 1.f);
	}
}

void UGearStatusWidget::UpdateChip(FChip& Chip, int32 Level, float Left)
{
	using namespace IronveilGearWidgetsDetail;
	using namespace IronveilUIStyle;
	if (!Chip.Icon.IsValid() || !Chip.Level.IsValid())
	{
		return;
	}
	const FLinearColor Tier = IronveilItemPresentation::GetLevelColor(Level);
	if (Chip.ShownLevel != Level)
	{
		Chip.ShownLevel = Level;
		// Not worn, it steps back, but not so far that dry grass swallows it.
		Chip.Icon->SetColorAndOpacity(FSlateColor(Level > 0 ? TextColor : TextColor.CopyWithNewOpacity(0.55f)));
		Chip.Level->SetText(FText::AsNumber(Level));
		Chip.Level->SetColorAndOpacity(FSlateColor(Tier));
		Chip.Level->SetVisibility(Level > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (UProgressBar* Bar = Chip.Bar.Get())
	{
		Bar->SetVisibility(Level > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
		Bar->SetPercent(FMath::Clamp(Left, 0.f, 1.f));
		// Nearly broken reads red, whatever its tier.
		Bar->SetFillColorAndOpacity(Left <= 0.25f ? DangerColor : Tier);
	}
}

#undef LOCTEXT_NAMESPACE
