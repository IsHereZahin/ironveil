#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Player/IronveilRewards.h"
#include "MatchRewardsWidget.generated.h"

class UProgressBar;
class UTextBlock;
class UVerticalBox;
class UWidget;

/** What a match earned and where it leaves the profile, for the results' Experience panel. Built by AIronveilHUD. */
struct FMatchRewardsView
{
	TArray<FIronveilRewardLine> Lines;
	int32 TotalXP = 0;
	/** The profile's experience before and after the match: the level bar runs from one to the other. */
	int32 XPBefore = 0;
	int32 XPAfter = 0;
	int32 Iron = 0;
	/** Iron held after the match. */
	int32 IronBalance = 0;
};

/**
 * The results' Experience panel, in two columns:
 *  - left, what the match earned: the total large over one line a source, muted where it earned nothing;
 *  - right, where it leaves the player: the level in its box, the bar running from the old experience to the new (a
 *    Level Up chip pops on each level passed), what the next level needs, and the Iron earned.
 * The lines come in one by one, the total counts up, then the bar fills. The results screen advances it every frame.
 */
UCLASS()
class IRONVEIL_API UMatchRewardsWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Builds the panel, at least MinHeight (layout units) high and as wide as it is given; call once, before it is added. */
	void Setup(float MinHeight, float PanelGap);
	/** Fills the panel and restarts its reveal. */
	void SetView(const FMatchRewardsView& View);
	void Advance(float DeltaSeconds);

private:
	UWidget* BuildEarnedColumn();
	UWidget* BuildProgressColumn();
	UWidget* BuildLine(const FIronveilRewardLine& Line);
	/** The badge, bar and texts at ShownXP; passing a level pops the Level Up chip. */
	void ShowExperience(int32 ShownXP);

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TotalText;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> LineList;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> LineRows;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> LevelBadge;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> LevelText;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> LevelUpChip;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> LevelXPText;

	UPROPERTY(Transient)
	TObjectPtr<UProgressBar> LevelBar;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ToNextText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> IronText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> IronBalanceText;

	FMatchRewardsView Shown;
	/** Seconds since SetView; every step of the reveal is read off it. */
	float RevealTime = 0.f;
	int32 ShownLevel = 0;
	int32 ShownXPValue = INDEX_NONE;
	/** When the last level was passed, on RevealTime; negative before any. */
	float LevelUpAt = -1.f;
};
