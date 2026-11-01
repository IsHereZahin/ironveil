#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "IronveilHUDWidget.generated.h"

class UBorder;
class UCanvasPanelSlot;
class UProgressBar;
class UTextBlock;
class UVerticalBox;

/** Everything the in-match HUD displays. Gathered from gameplay by AIronveilHUD; the widget only renders it. */
struct FIronveilHUDViewData
{
	bool bAlive = false;
	float Health = 0.f;
	float HealthNormalized = 0.f;

	bool bHasWeapon = false;
	int32 MagazineAmmo = 0;
	int32 MagazineSize = 0;
	int32 ReserveAmmo = 0;
	bool bReloading = false;
	float SpreadDegrees = 0.f;

	int32 AliveParticipants = 0;
};

/**
 * In-match HUD: crosshair (opens with spread), hit marker, health, ammo, alive count, elimination feed, centre
 * messages and a damage flash. Builds a default layout in C++ when no designer layout exists; a Widget Blueprint
 * subclass can replace it by naming its widgets like the BindWidgetOptional members below.
 */
UCLASS()
class IRONVEIL_API UIronveilHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void Refresh(const FIronveilHUDViewData& Data, float DeltaSeconds);

	void ShowHitMarker(bool bKilled, bool bHeadshot);
	void ShowDamageTaken();
	void AddFeedEntry(const FText& Entry, const FLinearColor& Color);
	void ShowCenterMessage(const FText& Message, const FLinearColor& Color);

	/**
	 * Touch controls fill the bottom corners, so health and ammo move to the top left and the feed moves left of the
	 * menu button. Applies to the default layout only; a designer layout places its own widgets.
	 */
	void SetTouchLayout(bool bTouch);

protected:
	virtual void NativeOnInitialized() override;

private:
	void BuildDefaultLayout();
	void UpdateCrosshair(float SpreadDegrees, bool bVisible);
	void UpdateTransientEffects(float DeltaSeconds);
	static FText GetWeaponStatus(const FIronveilHUDViewData& Data);

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> HealthBar;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HealthText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> AmmoText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> WeaponStatusText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> AliveText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HitMarker;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CenterMessage;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UVerticalBox> EliminationFeed;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> DamageVignette;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UBorder>> CrosshairBars;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UCanvasPanelSlot>> CrosshairSlots;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> FeedLines;

	// Slots of the default layout that SetTouchLayout moves.
	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanelSlot> HealthSlot;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanelSlot> AmmoSlot;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanelSlot> FeedSlot;

	TArray<float> FeedLineTimeLeft;
	float HitMarkerTimeLeft = 0.f;
	float HitMarkerDuration = 0.f;
	float DamageFlashTimeLeft = 0.f;
	float CenterMessageTimeLeft = 0.f;
};
