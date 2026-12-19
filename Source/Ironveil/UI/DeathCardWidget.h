#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "DeathCardWidget.generated.h"

class UTextBlock;
class UWidget;

/** How the local player's match ended, for the death card. AIronveilHUD fills it from the elimination report. */
struct FIronveilDeathCardView
{
	/** Someone gets the credit: "Eliminated by" over their name. Otherwise "Eliminated" over the cause (a fall). */
	bool bHasEliminator = false;
	/** The eliminator's name, or what ended the player when nobody did ("Fall Damage", "You're Out"). */
	FText Headline;
	bool bHeadshot = false;
	/** CauseName names a weapon or a throwable (the cell reads "Weapon"), not a cause such as a fall ("Cause"). */
	bool bWeapon = false;
	/** The weapon's or throwable's silhouette, or the cause's pictogram (the world for a fall); 0 draws the skull. */
	TCHAR CauseGlyph = 0;
	FText CauseName;
	/** Whole metres from the eliminator; negative when there was nobody to measure from. */
	int32 DistanceMetres = -1;
	int32 SurvivedSeconds = 0;
};

/**
 * The death summary under the compass: "Eliminated by" and the placement, the eliminator's name with a Headshot chip,
 * then three cells (the weapon or cause, the distance and the time survived). It drops in, holds and fades by itself.
 * The HUD widget advances it every frame and passes the placement, which can replicate after the death report.
 */
UCLASS()
class IRONVEIL_API UDeathCardWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Builds the card, collapsed; call once, before it is added. */
	void Setup();
	void Show(const FIronveilDeathCardView& View);
	/** Placement 0 hides the placement (teams are placed when the match ends). */
	void Advance(float DeltaSeconds, int32 Placement, int32 PlacementOf);

private:
	/** A caption (with an optional leading icon, 0 for none) over Value. */
	UWidget* BuildCell(TCHAR CaptionIcon, const FText& Caption, UWidget* Value, UTextBlock** OutCaption = nullptr);
	void ShowPlacement(int32 Placement, int32 PlacementOf);

	UPROPERTY(Transient)
	TObjectPtr<UWidget> Body;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> HeaderText;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> PlacementGroup;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlacementText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlacementOfText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NameText;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> HeadshotChip;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CauseCaption;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CauseIcon;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CauseText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> DistanceText;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> DistanceUnit;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SurvivedText;

	float Elapsed = 0.f;
	int32 ShownPlacement = INDEX_NONE;
	int32 ShownPlacementOf = INDEX_NONE;
	bool bShowing = false;
};
