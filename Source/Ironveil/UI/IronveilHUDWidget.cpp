#include "UI/IronveilHUDWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/IronveilUIStyle.h"

#define LOCTEXT_NAMESPACE "IronveilHUD"

namespace
{
	constexpr int32 MaxFeedLines = 5;
	constexpr float FeedLineLifetime = 6.f;
	constexpr float HitMarkerHitDuration = 0.2f;
	constexpr float HitMarkerKillDuration = 0.45f;
	constexpr float DamageFlashDuration = 0.45f;
	constexpr float DamageFlashMaxOpacity = 0.35f;
	constexpr float CenterMessageDuration = 2.5f;
	constexpr float CenterMessageFadeTime = 0.5f;
	constexpr float CrosshairBaseGap = 6.f;
	constexpr float CrosshairPixelsPerDegree = 8.f;
	constexpr float CrosshairBarLength = 10.f;
	constexpr float CrosshairBarThickness = 2.f;
	const FLinearColor HealthyColor(0.35f, 0.85f, 0.45f);
}

void UIronveilHUDWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (!WidgetTree->RootWidget)
	{
		BuildDefaultLayout();
	}
	// The HUD never takes mouse input; menus are separate widgets.
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UIronveilHUDWidget::BuildDefaultLayout()
{
	using namespace IronveilUIStyle;

	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;

	DamageVignette = MakePanel(WidgetTree, FLinearColor(0.8f, 0.05f, 0.02f, 1.f));
	AddFullScreen(Root, DamageVignette);
	DamageVignette->SetRenderOpacity(0.f);

	for (int32 Index = 0; Index < 4; ++Index)
	{
		const bool bVertical = Index < 2;
		UBorder* Bar = MakePanel(WidgetTree, FLinearColor(1.f, 1.f, 1.f, 0.9f));
		UCanvasPanelSlot* BarSlot = Root->AddChildToCanvas(Bar);
		BarSlot->SetAnchors(FAnchors(0.5f));
		BarSlot->SetAlignment(FVector2D(0.5f));
		BarSlot->SetAutoSize(false);
		BarSlot->SetSize(bVertical ? FVector2D(CrosshairBarThickness, CrosshairBarLength) : FVector2D(CrosshairBarLength, CrosshairBarThickness));
		CrosshairBars.Add(Bar);
		CrosshairSlots.Add(BarSlot);
	}

	HitMarker = MakeText(WidgetTree, FText::FromString(TEXT("X")), 22, TextColor, /*bBold*/ true);
	AddToCanvas(Root, HitMarker, FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);
	HitMarker->SetRenderOpacity(0.f);

	CenterMessage = MakeText(WidgetTree, FText::GetEmpty(), 26, TextColor, /*bBold*/ true);
	CenterMessage->SetJustification(ETextJustify::Center);
	AddToCanvas(Root, CenterMessage, FAnchors(0.5f), FVector2D(0.5f, 0.f), FVector2D(0.f, 90.f));
	CenterMessage->SetRenderOpacity(0.f);

	AliveText = MakeText(WidgetTree, FText::GetEmpty(), 18, TextColor, /*bBold*/ true);
	AddToCanvas(Root, AliveText, FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, 24.f));

	EliminationFeed = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("EliminationFeed"));
	FeedSlot = AddToCanvas(Root, EliminationFeed, FAnchors(1.f, 0.f), FVector2D(1.f, 0.f), FVector2D(-24.f, 24.f));

	// Health, bottom left.
	UVerticalBox* HealthBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	HealthText = MakeText(WidgetTree, FText::GetEmpty(), 30, TextColor, /*bBold*/ true);
	HealthBox->AddChildToVerticalBox(HealthText);
	USizeBox* HealthBarSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	HealthBarSize->SetWidthOverride(260.f);
	HealthBarSize->SetHeightOverride(14.f);
	HealthBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	HealthBarSize->AddChild(HealthBar);
	HealthBox->AddChildToVerticalBox(HealthBarSize)->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
	HealthSlot = AddToCanvas(Root, HealthBox, FAnchors(0.f, 1.f), FVector2D(0.f, 1.f), FVector2D(32.f, -32.f));

	// Ammo, bottom right.
	UVerticalBox* AmmoBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	WeaponStatusText = MakeText(WidgetTree, FText::GetEmpty(), 16, AccentColor, /*bBold*/ true);
	AmmoBox->AddChildToVerticalBox(WeaponStatusText)->SetHorizontalAlignment(HAlign_Right);
	AmmoText = MakeText(WidgetTree, FText::GetEmpty(), 34, TextColor, /*bBold*/ true);
	AmmoBox->AddChildToVerticalBox(AmmoText)->SetHorizontalAlignment(HAlign_Right);
	AmmoSlot = AddToCanvas(Root, AmmoBox, FAnchors(1.f, 1.f), FVector2D(1.f, 1.f), FVector2D(-32.f, -32.f));
}

void UIronveilHUDWidget::SetTouchLayout(bool bTouch)
{
	auto Place = [](UCanvasPanelSlot* CanvasSlot, const FVector2D& Anchor, const FVector2D& Position)
	{
		if (CanvasSlot)
		{
			CanvasSlot->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
			CanvasSlot->SetAlignment(Anchor);
			CanvasSlot->SetPosition(Position);
		}
	};

	if (bTouch)
	{
		// Ammo sits right of the 260-wide health bar.
		Place(HealthSlot, FVector2D(0.f, 0.f), FVector2D(32.f, 20.f));
		Place(AmmoSlot, FVector2D(0.f, 0.f), FVector2D(316.f, 14.f));
		// Left of the menu button rather than below it, so feed lines never sit on top of the button.
		Place(FeedSlot, FVector2D(1.f, 0.f), FVector2D(-170.f, 24.f));
	}
	else
	{
		Place(HealthSlot, FVector2D(0.f, 1.f), FVector2D(32.f, -32.f));
		Place(AmmoSlot, FVector2D(1.f, 1.f), FVector2D(-32.f, -32.f));
		Place(FeedSlot, FVector2D(1.f, 0.f), FVector2D(-24.f, 24.f));
	}
}

void UIronveilHUDWidget::Refresh(const FIronveilHUDViewData& Data, float DeltaSeconds)
{
	if (HealthText)
	{
		HealthText->SetText(FText::AsNumber(FMath::CeilToInt(Data.Health)));
	}
	if (HealthBar)
	{
		HealthBar->SetPercent(Data.HealthNormalized);
		HealthBar->SetFillColorAndOpacity(Data.HealthNormalized > 0.3f ? HealthyColor : IronveilUIStyle::DangerColor);
	}
	if (AmmoText)
	{
		AmmoText->SetText(Data.bHasWeapon
			? FText::Format(LOCTEXT("AmmoFormat", "{0} / {1}"), Data.MagazineAmmo, Data.ReserveAmmo)
			: FText::GetEmpty());
	}
	if (WeaponStatusText)
	{
		WeaponStatusText->SetText(GetWeaponStatus(Data));
	}
	if (AliveText)
	{
		AliveText->SetText(FText::Format(LOCTEXT("AliveFormat", "Alive: {0}"), Data.AliveParticipants));
	}

	UpdateCrosshair(Data.SpreadDegrees, Data.bAlive && Data.bHasWeapon);
	UpdateTransientEffects(DeltaSeconds);
}

FText UIronveilHUDWidget::GetWeaponStatus(const FIronveilHUDViewData& Data)
{
	if (!Data.bHasWeapon || !Data.bAlive)
	{
		return FText::GetEmpty();
	}
	if (Data.bReloading)
	{
		return LOCTEXT("Reloading", "Reloading");
	}
	if (Data.MagazineAmmo == 0)
	{
		return Data.ReserveAmmo > 0 ? LOCTEXT("Empty", "Empty: press R") : LOCTEXT("OutOfAmmo", "Out of ammo");
	}
	if (Data.MagazineAmmo <= FMath::Max(Data.MagazineSize / 4, 1))
	{
		return LOCTEXT("LowAmmo", "Low ammo");
	}
	return FText::GetEmpty();
}

void UIronveilHUDWidget::UpdateCrosshair(float SpreadDegrees, bool bVisible)
{
	const float Offset = CrosshairBaseGap + SpreadDegrees * CrosshairPixelsPerDegree + CrosshairBarLength * 0.5f;
	const FVector2D Positions[4] = {
		FVector2D(0.f, -Offset),
		FVector2D(0.f, Offset),
		FVector2D(-Offset, 0.f),
		FVector2D(Offset, 0.f)
	};

	for (int32 Index = 0; Index < CrosshairSlots.Num() && Index < 4; ++Index)
	{
		CrosshairSlots[Index]->SetPosition(Positions[Index]);
		CrosshairBars[Index]->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UIronveilHUDWidget::ShowHitMarker(bool bKilled, bool bHeadshot)
{
	if (!HitMarker)
	{
		return;
	}

	const FLinearColor Color = bKilled ? IronveilUIStyle::DangerColor : (bHeadshot ? IronveilUIStyle::AccentColor : IronveilUIStyle::TextColor);
	HitMarker->SetColorAndOpacity(FSlateColor(Color));
	HitMarkerDuration = bKilled ? HitMarkerKillDuration : HitMarkerHitDuration;
	HitMarkerTimeLeft = HitMarkerDuration;
}

void UIronveilHUDWidget::ShowDamageTaken()
{
	DamageFlashTimeLeft = DamageFlashDuration;
}

void UIronveilHUDWidget::ShowCenterMessage(const FText& Message, const FLinearColor& Color)
{
	if (!CenterMessage)
	{
		return;
	}

	CenterMessage->SetText(Message);
	CenterMessage->SetColorAndOpacity(FSlateColor(Color));
	CenterMessageTimeLeft = CenterMessageDuration;
}

void UIronveilHUDWidget::AddFeedEntry(const FText& Entry, const FLinearColor& Color)
{
	if (!EliminationFeed)
	{
		return;
	}

	if (FeedLines.Num() >= MaxFeedLines)
	{
		FeedLines[0]->RemoveFromParent();
		FeedLines.RemoveAt(0);
		FeedLineTimeLeft.RemoveAt(0);
	}

	UTextBlock* Line = IronveilUIStyle::MakeText(WidgetTree, Entry, 16, Color);
	EliminationFeed->AddChildToVerticalBox(Line)->SetHorizontalAlignment(HAlign_Right);
	FeedLines.Add(Line);
	FeedLineTimeLeft.Add(FeedLineLifetime);
}

void UIronveilHUDWidget::UpdateTransientEffects(float DeltaSeconds)
{
	if (HitMarker)
	{
		HitMarkerTimeLeft = FMath::Max(HitMarkerTimeLeft - DeltaSeconds, 0.f);
		HitMarker->SetRenderOpacity(HitMarkerDuration > 0.f ? HitMarkerTimeLeft / HitMarkerDuration : 0.f);
	}

	if (DamageVignette)
	{
		DamageFlashTimeLeft = FMath::Max(DamageFlashTimeLeft - DeltaSeconds, 0.f);
		DamageVignette->SetRenderOpacity(DamageFlashMaxOpacity * DamageFlashTimeLeft / DamageFlashDuration);
	}

	if (CenterMessage)
	{
		CenterMessageTimeLeft = FMath::Max(CenterMessageTimeLeft - DeltaSeconds, 0.f);
		CenterMessage->SetRenderOpacity(FMath::Clamp(CenterMessageTimeLeft / CenterMessageFadeTime, 0.f, 1.f));
	}

	for (int32 Index = FeedLines.Num() - 1; Index >= 0; --Index)
	{
		FeedLineTimeLeft[Index] -= DeltaSeconds;
		if (FeedLineTimeLeft[Index] <= 0.f)
		{
			FeedLines[Index]->RemoveFromParent();
			FeedLines.RemoveAt(Index);
			FeedLineTimeLeft.RemoveAt(Index);
		}
	}
}

#undef LOCTEXT_NAMESPACE
