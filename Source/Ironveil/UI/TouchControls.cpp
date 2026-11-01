#include "UI/TouchControls.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/TextBlock.h"
#include "Core/IronveilPlaceholderArt.h"
#include "GameFramework/TouchInterface.h"
#include "InputCoreTypes.h"
#include "UI/IronveilUIStyle.h"
#include "Widgets/Input/SVirtualJoystick.h"

#define LOCTEXT_NAMESPACE "IronveilTouchControls"

namespace
{
	// Centres are fractions of the screen. Sizes are pixels on a 1024-wide screen; SVirtualJoystick scales them with
	// the real width. The layout is the usual mobile-shooter one and a first pass, to be tuned on real phones.
	const FVector2D MoveStickCenter(0.12f, 0.72f);
	constexpr float MoveStickSize = 200.f;
	constexpr float MoveStickThumbSize = 80.f;

	struct FTouchButtonLayout
	{
		FText Label;
		FKey Key;
		FVector2D Center;
		float Size;
	};

	TArray<FTouchButtonLayout> GetButtonLayout()
	{
		return {
			// Fire under the right thumb, and again on the left so one thumb can shoot while the other aims.
			{ LOCTEXT("Fire", "Fire"), EKeys::Gamepad_RightTrigger, FVector2D(0.88f, 0.70f), 130.f },
			{ LOCTEXT("FireLeft", "Fire"), EKeys::Gamepad_RightTrigger, FVector2D(0.10f, 0.36f), 90.f },
			// Aim and sprint toggle (see UIronveilInputConfig::AimToggle/SprintToggle): holding them needs too many fingers.
			{ LOCTEXT("Aim", "Aim"), EKeys::Gamepad_FaceButton_Top, FVector2D(0.74f, 0.84f), 90.f },
			{ LOCTEXT("Sprint", "Sprint"), EKeys::Gamepad_LeftShoulder, FVector2D(0.27f, 0.60f), 80.f },
			{ LOCTEXT("Jump", "Jump"), EKeys::Gamepad_FaceButton_Bottom, FVector2D(0.94f, 0.42f), 85.f },
			{ LOCTEXT("Reload", "Reload"), EKeys::Gamepad_FaceButton_Left, FVector2D(0.79f, 0.52f), 80.f },
			{ LOCTEXT("Menu", "Menu"), EKeys::Gamepad_Special_Right, FVector2D(0.965f, 0.08f), 60.f },
		};
	}
}

bool IronveilTouchControls::ShouldShow()
{
	return SVirtualJoystick::ShouldDisplayTouchInterface();
}

UTouchInterface* IronveilTouchControls::CreateTouchInterface(UObject* Outer)
{
	UTouchInterface* Interface = NewObject<UTouchInterface>(Outer, NAME_None, RF_Transient);
	Interface->ActiveOpacity = 1.f;
	Interface->InactiveOpacity = 0.6f;
	Interface->TimeUntilDeactive = 0.5f;
	// Fixed positions: the stick never jumps to where a thumb lands, so the layout stays predictable.
	Interface->TimeUntilReset = 0.f;
	Interface->bPreventRecenter = true;
	Interface->ActivationDelay = 0.f;
	Interface->StartupDelay = 0.f;

	FTouchInputControl& MoveStick = Interface->Controls.AddDefaulted_GetRef();
	MoveStick.Image1 = IronveilPlaceholderArt::TouchControlThumb();
	MoveStick.Image2 = IronveilPlaceholderArt::TouchControlBackground();
	MoveStick.Center = MoveStickCenter;
	MoveStick.VisualSize = FVector2D(MoveStickSize);
	MoveStick.ThumbSize = FVector2D(MoveStickThumbSize);
	MoveStick.InteractionSize = FVector2D(MoveStickSize * 1.3f);
	MoveStick.MainInputKey = EKeys::Gamepad_LeftX;
	MoveStick.AltInputKey = EKeys::Gamepad_LeftY;

	for (const FTouchButtonLayout& Button : GetButtonLayout())
	{
		FTouchInputControl& Control = Interface->Controls.AddDefaulted_GetRef();
		Control.bTreatAsButton = true;
		Control.Image2 = IronveilPlaceholderArt::TouchControlBackground();
		Control.Center = Button.Center;
		Control.VisualSize = FVector2D(Button.Size);
		Control.InteractionSize = FVector2D(Button.Size);
		Control.MainInputKey = Button.Key;
	}
	return Interface;
}

void UTouchControlLabelsWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (!WidgetTree->RootWidget)
	{
		UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
		WidgetTree->RootWidget = Root;

		for (const FTouchButtonLayout& Button : GetButtonLayout())
		{
			UTextBlock* Label = IronveilUIStyle::MakeText(WidgetTree, Button.Label, 14, IronveilUIStyle::TextColor, /*bBold*/ true);
			IronveilUIStyle::AddToCanvas(Root, Label, FAnchors(Button.Center.X, Button.Center.Y), FVector2D(0.5f), FVector2D::ZeroVector);
		}
	}
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

#undef LOCTEXT_NAMESPACE
