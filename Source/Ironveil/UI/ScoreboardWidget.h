#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ScoreboardWidget.generated.h"

class UTextBlock;
class UVerticalBox;
class UWidget;

/** One participant's line. */
struct FScoreboardRow
{
	FString Name;
	int32 Eliminations = 0;
	/** 0 while still in the match. */
	int32 Placement = 0;
	/** -1 for bots. */
	int32 PingMs = -1;
	bool bAlive = false;
	bool bEliminated = false;
	bool bLocalPlayer = false;
};

/** A team's block of rows, or the whole list in free-for-all. */
struct FScoreboardSection
{
	/** Empty for a list without a team heading. */
	FText Heading;
	FLinearColor Color = FLinearColor::White;
	/** Beside the heading, e.g. "3 alive". */
	FText Summary;
	TArray<FScoreboardRow> Rows;
};

/** Everything the scoreboard shows, gathered by AIronveilHUD. Rows arrive in display order. */
struct FScoreboardView
{
	FText Title;
	FText Subtitle;
	TArray<FScoreboardSection> Sections;
	/** Under the rows, e.g. "+13 bots fill the match". */
	FText Footer;
	/** Lobby roster: names and ping only, because there is nothing to score yet. */
	bool bLobby = false;
};

/**
 * The participant list: the ranked table during and after a match (eliminations, status, ping, grouped by team) and
 * the lobby roster before it. Built in code like the other screens, so it can sit in the HUD or inside the match
 * overlay; a Widget Blueprint subclass can replace the layout by naming its widgets like the members below.
 */
UCLASS()
class IRONVEIL_API UScoreboardWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Rebuilds the rows only when something they show has changed. */
	void SetView(const FScoreboardView& View);

protected:
	virtual void NativeOnInitialized() override;

private:
	void BuildDefaultLayout();
	void RebuildRows(const FScoreboardView& View);
	UWidget* BuildColumnHeadings(bool bLobby);
	UWidget* BuildSectionHeading(const FScoreboardSection& Section);
	UWidget* BuildRow(const FScoreboardRow& Row, const FLinearColor& TeamColor, bool bLobby, bool bShaded);

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TitleText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SubtitleText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UVerticalBox> RowList;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> FooterText;

	FString ShownSignature;
	/** Whether anyone but this player has a ping worth a column. */
	bool bPingShown = false;
};
