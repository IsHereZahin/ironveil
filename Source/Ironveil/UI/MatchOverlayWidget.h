#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "MatchOverlayWidget.generated.h"

class UBorder;
class UButton;
class UTextBlock;

UENUM()
enum class EMatchOverlayMode : uint8
{
	Hidden,
	PreMatch,
	Menu,
	Results
};

/**
 * Full-screen match overlay: pre-match countdown, the in-match menu and the results screen. Presentation only:
 * buttons raise events that AIronveilHUD turns into controller requests.
 */
UCLASS()
class IRONVEIL_API UMatchOverlayWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void ShowPreMatch(int32 SecondsRemaining);
	/** Before the countdown, while a dedicated server waits for enough players. */
	void ShowWaitingForPlayers();
	void ShowMenu();
	void ShowResults(const FText& Title, const FLinearColor& TitleColor, const FText& Subtitle, const FText& Detail);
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

private:
	void BuildDefaultLayout();
	void SetContent(const FText& Title, const FLinearColor& TitleColor, const FText& Subtitle, const FText& Detail);
	void ApplyMode(EMatchOverlayMode NewMode);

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

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SubtitleText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> DetailText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> ResumeButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> RestartButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> MainMenuButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> QuitButton;

	EMatchOverlayMode Mode = EMatchOverlayMode::Hidden;
};
