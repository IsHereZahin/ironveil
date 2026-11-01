#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/IronveilUIMotion.h"
#include "MainMenuWidget.generated.h"

class UButton;
class UWidget;

/**
 * Main menu, laid over the slowly moving camera AFrontendHUD sets up. Presentation only: AFrontendHUD decides what
 * the buttons do.
 */
UCLASS()
class IRONVEIL_API UMainMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	FSimpleMulticastDelegate OnStartMatchRequested;
	FSimpleMulticastDelegate OnQuitRequested;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void BuildDefaultLayout();
	/** Fades and slides a widget in after Delay seconds, as part of the intro. */
	void AddIntro(UWidget* Widget, float Delay, float Distance = 48.f);

	UFUNCTION()
	void HandleStartClicked();

	UFUNCTION()
	void HandleQuitClicked();

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> StartMatchButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> QuitButton;

	struct FIntroItem
	{
		TWeakObjectPtr<UWidget> Widget;
		FUITween Tween;
		float Distance = 0.f;
	};
	TArray<FIntroItem> IntroItems;

	/** The wordmark's underline grows out from the left. */
	TWeakObjectPtr<UWidget> Underline;
	FUITween UnderlineTween;
};
