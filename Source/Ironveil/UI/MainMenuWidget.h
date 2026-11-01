#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "MainMenuWidget.generated.h"

class UButton;

/** Main menu. Presentation only: AFrontendHUD decides what the buttons do. */
UCLASS()
class IRONVEIL_API UMainMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	FSimpleMulticastDelegate OnStartMatchRequested;
	FSimpleMulticastDelegate OnQuitRequested;

protected:
	virtual void NativeOnInitialized() override;

private:
	void BuildDefaultLayout();

	UFUNCTION()
	void HandleStartClicked();

	UFUNCTION()
	void HandleQuitClicked();

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> StartMatchButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> QuitButton;
};
