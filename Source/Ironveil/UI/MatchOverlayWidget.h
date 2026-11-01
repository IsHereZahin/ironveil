#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/IronveilUIMotion.h"
#include "MatchOverlayWidget.generated.h"

class UBorder;
class UButton;
class UImage;
class UTextBlock;
class UWidget;

UENUM()
enum class EMatchOverlayMode : uint8
{
	Hidden,
	PreMatch,
	Menu,
	Results
};

/** What the results screen shows for the local player. */
struct FMatchResultsView
{
	bool bVictory = false;
	/** 0 when not known yet (it can replicate after the match ends). */
	int32 Placement = 0;
	int32 ParticipantCount = 0;
	int32 Eliminations = 0;
};

/**
 * Full-screen match overlay: the waiting screen and pre-match countdown, the in-match menu and the results screen.
 * Presentation only: buttons raise events that AIronveilHUD turns into controller requests.
 */
UCLASS()
class IRONVEIL_API UMatchOverlayWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void ShowPreMatch(int32 SecondsRemaining);
	/** Before the countdown, while a dedicated server waits for enough players. */
	void ShowWaitingForPlayers(int32 PlayersConnected, int32 PlayersNeeded);
	void ShowMenu();
	void ShowResults(const FMatchResultsView& Results);
	void Hide();

	EMatchOverlayMode GetMode() const { return Mode; }

	/** True while the overlay wants the mouse (menu and results). */
	bool IsInteractive() const { return Mode == EMatchOverlayMode::Menu || Mode == EMatchOverlayMode::Results; }

	FSimpleMulticastDelegate OnResumeRequested;
	FSimpleMulticastDelegate OnRestartRequested;
	FSimpleMulticastDelegate OnMainMenuRequested;
	FSimpleMulticastDelegate OnQuitRequested;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	enum class EScreen : uint8
	{
		None,
		Waiting,
		Countdown,
		Menu,
		Results
	};

	void BuildDefaultLayout();
	UWidget* BuildStatCard(TCHAR Icon, const FText& Caption, UTextBlock*& OutValue, UTextBlock*& OutDetail);
	void SetTitle(const FText& Title, const FLinearColor& Color, bool bLarge);
	/** Shows the parts each screen uses and plays the entrance when the screen changes. */
	void ApplyScreen(EScreen NewScreen, EMatchOverlayMode NewMode);
	void UpdateResultsCountUp();

	UFUNCTION()
	void HandleResumeClicked();

	UFUNCTION()
	void HandleRestartClicked();

	UFUNCTION()
	void HandleMainMenuClicked();

	UFUNCTION()
	void HandleQuitClicked();

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> Backdrop;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TitleText;

	/** The countdown number, or the player count while waiting. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SubtitleText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> DetailText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> ResumeButton;

	/** In the match menu. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> RestartButton;

	/** On the results screen; also requests a restart. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> PlayAgainButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> MainMenuButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> QuitButton;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> ContentColumn;

	UPROPERTY(Transient)
	TObjectPtr<UImage> TitleGlow;

	UPROPERTY(Transient)
	TObjectPtr<UImage> Spinner;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> StatsRow;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlacementValue;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlacementDetail;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EliminationsValue;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EliminationsDetail;

	EMatchOverlayMode Mode = EMatchOverlayMode::Hidden;
	EScreen Screen = EScreen::None;
	FUITween EntranceTween = FUITween(0.35f);
	FUITween CountdownPop = FUITween(0.45f);
	FUITween CountUpTween = FUITween(0.9f, 0.35f);
	int32 ShownCountdown = INDEX_NONE;
	FMatchResultsView ShownResults;
	float SpinnerAngle = 0.f;
};
