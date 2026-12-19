#include "UI/GearWidgets.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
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
	/** Pips up to this many; a larger magazine gives each pip more than one round. */
	constexpr int32 MaxPips = 50;
	constexpr float PipHeight = 5.f;
	/** The last quarter of a magazine reads amber; the last tenth, or the last two rounds, red. */
	constexpr float LowAmmoShare = 0.25f;
	constexpr float CriticalAmmoShare = 0.1f;
	constexpr int32 CriticalRounds = 2;
	/** A weapon not in hand: how bright its card's content is. */
	constexpr float InactiveOpacity = 0.62f;
	/** Spent rounds stay as faint marks, so the magazine's size still reads. */
	const FLinearColor SpentPipColor(1.f, 1.f, 1.f, 0.14f);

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

	/** White, amber in the last quarter, red at the very end: the colour a magazine this full reads in. */
	FLinearColor AmmoColor(int32 Loaded, int32 Size)
	{
		using namespace IronveilUIStyle;
		const float Share = Size > 0 ? static_cast<float>(Loaded) / Size : 0.f;
		if (Loaded <= CriticalRounds || Share <= CriticalAmmoShare)
		{
			return DangerColor;
		}
		return Share <= LowAmmoShare ? AccentColor : TextColor;
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// UWeaponCardWidget

void UWeaponCardWidget::Setup(const FVector2D& CardSize)
{
	using namespace IronveilGearWidgetsDetail;
	using namespace IronveilUIStyle;
	Size = CardSize;

	UOverlay* Layers = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());

	// The frame and, inside it, the counts over the calibre and fire mode, over the magazine's pips.
	Frame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Frame->SetPadding(FMargin(14.f, 5.f, 12.f, 8.f));
	UOverlaySlot* FrameSlot = Layers->AddChildToOverlay(Frame);
	FrameSlot->SetHorizontalAlignment(HAlign_Fill);
	FrameSlot->SetVerticalAlignment(VAlign_Fill);
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Frame->SetContent(Column);

	UHorizontalBox* Counts = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	MagazineText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Number, TextColor);
	MagazineText->SetFont(SizedFont(ETextStyle::Number, CardSize.Y * 0.34f));
	Counts->AddChildToHorizontalBox(MagazineText)->SetVerticalAlignment(VAlign_Bottom);
	ReserveText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall, MutedTextColor);
	ReserveText->SetFont(SizedFont(ETextStyle::NumberSmall, CardSize.Y * 0.19f));
	UHorizontalBoxSlot* ReserveSlot = Counts->AddChildToHorizontalBox(ReserveText);
	ReserveSlot->SetVerticalAlignment(VAlign_Bottom);
	ReserveSlot->SetPadding(FMargin(5.f, 0.f, 0.f, CardSize.Y * 0.05f));
	Column->AddChildToVerticalBox(Counts);

	TagText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	// Sized with the card but never under the smallest text; its capitals sit a little closer than a Caption's, so
	// "5.56 MM · AUTO" still clears the silhouette at that size.
	FSlateFontInfo TagFont = SizedFont(ETextStyle::Caption, FMath::Max(CardSize.Y * 0.14f, MinTextSize));
	TagFont.LetterSpacing = 100;
	TagText->SetFont(TagFont);
	Column->AddChildToVerticalBox(TagText)->SetPadding(FMargin(1.f, 0.f, 0.f, 0.f));

	UVerticalBoxSlot* FillerSlot = Column->AddChildToVerticalBox(WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass()));
	FillerSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	PipRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Column->AddChildToVerticalBox(MakeSizedBox(WidgetTree, PipRow, FVector2D(0.f, PipHeight)));

	// The silhouette over the right of the card, the attachments under it.
	WeaponIcon = MakeIcon(WidgetTree, IronveilIcons::Rifle, CardSize.Y * 1.02f, TextColor);
	WeaponIcon->SetShadowOffset(FVector2D(0.f, 2.f));
	WeaponIcon->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.55f));
	UOverlaySlot* IconSlot = Layers->AddChildToOverlay(WeaponIcon);
	IconSlot->SetHorizontalAlignment(HAlign_Right);
	IconSlot->SetVerticalAlignment(VAlign_Center);
	IconSlot->SetPadding(FMargin(0.f, 0.f, 10.f, CardSize.Y * 0.2f));

	AttachmentRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	for (int32 Index = 0; Index < 5; ++Index)
	{
		UTextBlock* Glyph = MakeIcon(WidgetTree, IronveilIcons::RedDot, FMath::Max(CardSize.Y * 0.21f, 14.f), MutedTextColor);
		AttachmentRow->AddChildToHorizontalBox(Glyph)->SetPadding(FMargin(4.f, 0.f, 0.f, 0.f));
		Glyph->SetVisibility(ESlateVisibility::Collapsed);
		AttachmentIcons.Add(Glyph);
	}
	UOverlaySlot* AttachmentSlot = Layers->AddChildToOverlay(AttachmentRow);
	AttachmentSlot->SetHorizontalAlignment(HAlign_Right);
	AttachmentSlot->SetVerticalAlignment(VAlign_Bottom);
	AttachmentSlot->SetPadding(FMargin(0.f, 0.f, 12.f, PipHeight + 11.f));

	USizeBox* Sized = MakeSizedBox(WidgetTree, Layers, CardSize);
	Sized->SetRenderTransformPivot(FVector2D(0.5f));
	WidgetTree->RootWidget = Sized;
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UWeaponCardWidget::SetView(const FIronveilWeaponSlotView& View, bool bReloading, float ReloadProgress)
{
	using namespace IronveilGearWidgetsDetail;
	using namespace IronveilUIStyle;
	if (!Frame)
	{
		return;
	}
	const bool bReloadingHere = View.bActive && bReloading;
	const int32 MagazineSize = FMath::Max(View.MagazineSize, View.MagazineAmmo);

	if (!ShownActive.IsSet() || ShownActive.GetValue() != View.bActive)
	{
		ShownActive = View.bActive;
		// In hand: a brighter glass and a bright edge. Carried: a quieter card, its content dimmed.
		Frame->SetBrush(View.bActive
			? MakeRoundedBrush(FLinearColor(PanelRaisedColor.R, PanelRaisedColor.G, PanelRaisedColor.B, 0.82f), SmallCornerRadius, FLinearColor(1.f, 1.f, 1.f, 0.92f), 1.5f)
			: MakeRoundedBrush(FLinearColor(PanelColor.R, PanelColor.G, PanelColor.B, 0.55f), SmallCornerRadius, FLinearColor(1.f, 1.f, 1.f, 0.16f), 1.f));
		const float Opacity = View.bActive ? 1.f : InactiveOpacity;
		MagazineText->SetRenderOpacity(Opacity);
		ReserveText->SetRenderOpacity(Opacity);
		WeaponIcon->SetRenderOpacity(View.bActive ? 1.f : 0.5f);
		TagText->SetRenderOpacity(Opacity);
		PipRow->SetRenderOpacity(View.bActive ? 1.f : 0.5f);
		AttachmentRow->SetRenderOpacity(Opacity);
	}

	MagazineText->SetText(FText::AsNumber(View.MagazineAmmo));
	MagazineText->SetColorAndOpacity(FSlateColor(View.bActive ? AmmoColor(View.MagazineAmmo, MagazineSize) : TextColor));
	ReserveText->SetText(FText::Format(LOCTEXT("Reserve", "/ {0}"), View.ReserveAmmo));
	ReserveText->SetColorAndOpacity(FSlateColor(View.ReserveAmmo > 0 ? MutedTextColor : DangerColor));
	if (View.Icon)
	{
		WeaponIcon->SetText(UIronveilUIResources::GetIconText(View.Icon));
	}

	// What the line under the counts says: the round and the fire mode, or what needs doing.
	FText Tag;
	FLinearColor TagColor = MutedTextColor;
	if (bReloadingHere)
	{
		Tag = LOCTEXT("Reloading", "Reloading");
		TagColor = AccentColor;
	}
	else if (View.MagazineAmmo == 0)
	{
		Tag = View.ReserveAmmo > 0 ? LOCTEXT("Reload", "Reload") : LOCTEXT("NoAmmo", "No ammo");
		TagColor = DangerColor;
	}
	else if (!View.Calibre.IsEmpty())
	{
		Tag = View.FireMode.IsEmpty() ? View.Calibre : FText::Format(LOCTEXT("Tag", "{0}  ·  {1}"), View.Calibre, View.FireMode);
	}
	TagText->SetText(Tag);
	TagText->SetColorAndOpacity(FSlateColor(TagColor));

	for (int32 Index = 0; Index < AttachmentIcons.Num(); ++Index)
	{
		UTextBlock* Glyph = AttachmentIcons[Index];
		const bool bShown = View.AttachmentGlyphs.IsValidIndex(Index);
		Glyph->SetVisibility(bShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bShown)
		{
			Glyph->SetText(UIronveilUIResources::GetIconText(View.AttachmentGlyphs[Index]));
		}
	}

	if (MagazineSize != BuiltMagazineSize)
	{
		RebuildPips(MagazineSize);
	}
	UpdatePips(View.MagazineAmmo, bReloadingHere, ReloadProgress);
}

void UWeaponCardWidget::RebuildPips(int32 MagazineSize)
{
	using namespace IronveilGearWidgetsDetail;
	using namespace IronveilUIStyle;
	BuiltMagazineSize = MagazineSize;
	PipRow->ClearChildren();
	Pips.Reset();
	if (MagazineSize <= 0)
	{
		return;
	}
	RoundsPerPip = FMath::DivideAndRoundUp(MagazineSize, MaxPips);
	const int32 Count = FMath::DivideAndRoundUp(MagazineSize, RoundsPerPip);
	// Shells and big rounds get wide pips with clear gaps; a long magazine's pips close up.
	const float Gap = Count <= 12 ? 4.f : (Count <= 30 ? 2.f : 1.f);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		UBorder* Pip = MakeFill(WidgetTree, SpentPipColor);
		UHorizontalBoxSlot* PipSlot = PipRow->AddChildToHorizontalBox(Pip);
		PipSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		PipSlot->SetPadding(FMargin(0.f, 0.f, Index + 1 < Count ? Gap : 0.f, 0.f));
		Pips.Add(Pip);
	}
}

void UWeaponCardWidget::UpdatePips(int32 Loaded, bool bReloading, float ReloadProgress)
{
	using namespace IronveilGearWidgetsDetail;
	using namespace IronveilUIStyle;
	const FLinearColor LoadedColor = AmmoColor(Loaded, BuiltMagazineSize);
	const int32 LoadedPips = FMath::DivideAndRoundUp(FMath::Max(Loaded, 0), FMath::Max(RoundsPerPip, 1));
	const int32 ReloadedPips = FMath::FloorToInt(FMath::Clamp(ReloadProgress, 0.f, 1.f) * Pips.Num());
	for (int32 Index = 0; Index < Pips.Num(); ++Index)
	{
		FLinearColor Color = SpentPipColor;
		if (bReloading)
		{
			Color = Index < ReloadedPips ? FLinearColor(AccentColor.R, AccentColor.G, AccentColor.B, 0.9f) : SpentPipColor;
		}
		else if (Index < LoadedPips)
		{
			Color = LoadedColor.CopyWithNewOpacity(0.95f);
		}
		Pips[Index]->SetBrushColor(Color);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// UGearStatusWidget

void UGearStatusWidget::Setup(float ChipHeight, bool bWithBag)
{
	using namespace IronveilGearWidgetsDetail;
	bShowsBag = bWithBag;
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Row->AddChildToHorizontalBox(MakeChip(Helmet, IronveilIcons::Helmet, ChipHeight, true))->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
	Row->AddChildToHorizontalBox(MakeChip(Vest, IronveilIcons::Shield, ChipHeight, true))->SetPadding(FMargin(0.f, 0.f, bWithBag ? 6.f : 0.f, 0.f));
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
	UBorder* Frame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Frame->SetPadding(FMargin(5.f, 2.f, 7.f, 2.f));
	UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTextBlock* Icon = MakeIcon(WidgetTree, Glyph, Height * 0.68f, TextColor);
	Line->AddChildToHorizontalBox(Icon)->SetVerticalAlignment(VAlign_Center);
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UTextBlock* Level = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall, TextColor);
	Level->SetFont(SizedFont(ETextStyle::NumberSmall, Height * 0.46f));
	Column->AddChildToVerticalBox(Level)->SetHorizontalAlignment(HAlign_Center);
	UProgressBar* Bar = nullptr;
	if (bWithBar)
	{
		Bar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
		StyleProgressBar(Bar);
		Column->AddChildToVerticalBox(MakeSizedBox(WidgetTree, Bar, FVector2D(Height * 0.62f, 3.f)))->SetPadding(FMargin(0.f, 1.f, 0.f, 0.f));
	}
	UHorizontalBoxSlot* ColumnSlot = Line->AddChildToHorizontalBox(Column);
	ColumnSlot->SetVerticalAlignment(VAlign_Center);
	ColumnSlot->SetPadding(FMargin(3.f, 0.f, 0.f, 0.f));
	Frame->SetContent(Line);
	Chip.Frame = Frame;
	Chip.Icon = Icon;
	Chip.Level = Level;
	Chip.Bar = Bar;
	return MakeSizedBox(WidgetTree, Frame, FVector2D(0.f, Height));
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
	UBorder* Frame = Chip.Frame.Get();
	if (!Frame)
	{
		return;
	}
	const FLinearColor Tier = IronveilItemPresentation::GetLevelColor(Level);
	if (Chip.ShownLevel != Level)
	{
		Chip.ShownLevel = Level;
		// Worn: dark glass edged in its tier's colour. Not worn: an empty outline, the icon faint.
		Frame->SetBrush(Level > 0
			? MakeRoundedBrush(FLinearColor(PanelColor.R, PanelColor.G, PanelColor.B, 0.7f), SmallCornerRadius, Tier.CopyWithNewOpacity(0.55f), 1.f)
			: MakeRoundedBrush(FLinearColor(PanelColor.R, PanelColor.G, PanelColor.B, 0.35f), SmallCornerRadius, FLinearColor(1.f, 1.f, 1.f, 0.12f), 1.f));
		Chip.Icon->SetColorAndOpacity(FSlateColor(Level > 0 ? TextColor : FLinearColor(1.f, 1.f, 1.f, 0.3f)));
		Chip.Level->SetText(Level > 0 ? FText::AsNumber(Level) : LOCTEXT("NoGear", "-"));
		Chip.Level->SetColorAndOpacity(FSlateColor(Level > 0 ? Tier : FLinearColor(1.f, 1.f, 1.f, 0.3f)));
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
