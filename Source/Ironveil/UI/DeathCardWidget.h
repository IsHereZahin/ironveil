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
	/** The weapon's or throwable's silhouette, or the cause's pictogram (the world for a fall); 0 draws the skull. */
	TCHAR CauseGlyph = 0;
	FText CauseName;
	/** Whole metres from the eliminator; negative when there was nobody to measure from. */
	int32 DistanceMetres = -1;
	int32 SurvivedSeconds = 0;
};

/**
 * The death summary under the compass, straight on the scene: "Eliminated by" and the eliminator's name, what did it
 * and from how far, and where the player finished after how long. It drops in, holds and fades by itself.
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
	bool IsShowing() const { return bShowing; }
	/** Placement 0 hides the placement (teams are placed when the match ends). */
	void Advance(float DeltaSeconds, int32 Placement, int32 PlacementOf);

private:
	void ShowPlacement(int32 Placement, int32 PlacementOf);

	/** Nobody to name: the place takes the headline once it is known, and this stands there until then. */
	bool bPlacementLeads = false;
	FText HeadlineWithoutPlace;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> Body;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> HeaderText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NameText;

	/** What did it; hidden when nothing is known. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> CauseRow;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CauseIcon;

	/** "M4 · 84 m · Headshot". */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CauseText;

	/** "Placed #7 of 16 · Survived 3:12". */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> FinishText;

	int32 SurvivedSeconds = 0;
	float Elapsed = 0.f;
	int32 ShownPlacement = INDEX_NONE;
	int32 ShownPlacementOf = INDEX_NONE;
	bool bShowing = false;
};
