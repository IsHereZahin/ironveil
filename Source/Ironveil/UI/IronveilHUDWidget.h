#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/IronveilUIMotion.h"
#include "IronveilHUDWidget.generated.h"

class UBorder;
class UCanvasPanel;
class UCanvasPanelSlot;
class UImage;
class UProgressBar;
class UTextBlock;
class UVerticalBox;
class UWidget;

/** Everything the in-match HUD displays. Gathered from gameplay by AIronveilHUD; the widget only renders it. */
struct FIronveilHUDViewData
{
	bool bAlive = false;
	float Health = 0.f;
	float HealthNormalized = 0.f;

	bool bHasWeapon = false;
	FText WeaponName;
	int32 MagazineAmmo = 0;
	int32 MagazineSize = 0;
	int32 ReserveAmmo = 0;
	bool bReloading = false;
	float ReloadProgress = 0.f;
	float SpreadDegrees = 0.f;

	bool bAiming = false;
	bool bSprinting = false;

	/** Where the last damage came from, relative to the view: 0 is straight ahead, positive is to the right. */
	bool bHasDamageDirection = false;
	float DamageDirectionDegrees = 0.f;

	int32 AliveParticipants = 0;
};

/** One kill-feed line. */
struct FIronveilFeedEntry
{
	/** Empty when nobody gets the credit (world damage, a fall). */
	FText Eliminator;
	FText Victim;
	bool bHeadshot = false;
	/** The local player is involved: drawn in the accent colour. */
	bool bHighlight = false;
};

/**
 * In-match HUD: crosshair (opens with spread), hit marker, health with a trailing damage bar, ammo and reload,
 * alive count, elimination feed, centre banners, an edge vignette and a damage-direction arc. Builds a default layout
 * in C++ when no designer layout exists; a Widget Blueprint subclass can replace it by naming its widgets like the
 * BindWidgetOptional members below.
 */
UCLASS()
class IRONVEIL_API UIronveilHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void Refresh(const FIronveilHUDViewData& Data, float DeltaSeconds);

	void ShowHitMarker(bool bKilled, bool bHeadshot);
	void ShowDamageTaken();
	void AddFeedEntry(const FIronveilFeedEntry& Entry);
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
	UWidget* BuildHealthCard();
	UWidget* BuildAmmoCard();
	void BuildCrosshair(UCanvasPanel* Root);
	UWidget* BuildHitMarker();

	void UpdateHealth(const FIronveilHUDViewData& Data, float DeltaSeconds);
	void UpdateAmmo(const FIronveilHUDViewData& Data);
	void UpdateCrosshair(float SpreadDegrees, bool bVisible);
	void UpdateTransientEffects(const FIronveilHUDViewData& Data, float DeltaSeconds);
	void UpdateFeed(float DeltaSeconds);
	FText GetWeaponStatus(const FIronveilHUDViewData& Data) const;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> HealthBar;

	/** Behind HealthBar: drains a moment after a hit, so the lost chunk stays visible. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> HealthGhostBar;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HealthText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> WeaponNameText;

	/** The magazine count. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> AmmoText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ReserveText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> WeaponStatusText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> ReloadBar;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> AliveText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> HitMarker;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> CenterBanner;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CenterMessage;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UVerticalBox> EliminationFeed;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> DamageVignette;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> DamageIndicator;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> CrosshairBars;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UCanvasPanelSlot>> CrosshairSlots;

	/** The four ticks of the hit marker, recoloured for kills and headshots. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UBorder>> HitMarkerTicks;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> CenterStripe;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> HealthIcon;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> AmmoCard;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> HealthCard;

	struct FFeedLine
	{
		TWeakObjectPtr<UWidget> Widget;
		float TimeLeft = 0.f;
		FUITween Intro;
	};
	TArray<FFeedLine> FeedLines;

	// Slots of the default layout that SetTouchLayout moves.
	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanelSlot> HealthSlot;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanelSlot> AmmoSlot;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanelSlot> FeedSlot;

	float DisplayedGhostHealth = 1.f;
	float GhostHoldTimeLeft = 0.f;
	float HitMarkerTimeLeft = 0.f;
	float HitMarkerDuration = 0.f;
	float HitMarkerPeakScale = 1.f;
	float DamageFlashTimeLeft = 0.f;
	float DamageIndicatorTimeLeft = 0.f;
	float CenterMessageTimeLeft = 0.f;
	double PulseClock = 0.0;
	bool bTouchLayout = false;
};
