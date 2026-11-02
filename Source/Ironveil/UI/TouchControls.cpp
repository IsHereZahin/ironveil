#include "UI/TouchControls.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "GameFramework/TouchInterface.h"
#include "InputCoreTypes.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"
#include "Widgets/Input/SVirtualJoystick.h"

namespace
{
	// Centres are fractions of the screen. Sizes are pixels on a 1024-wide screen; SVirtualJoystick scales them with
	// the real width. The layout is the usual mobile-shooter one and a first pass, to be tuned on real phones.
	const FVector2D MoveStickCenter(0.12f, 0.72f);
	constexpr float MoveStickSize = 200.f;
	constexpr float MoveStickThumbSize = 80.f;
	constexpr float ReferenceScreenWidth = 1024.f;
	constexpr float IconToButtonRatio = 0.34f;
	constexpr float IconOpacity = 0.92f;

	enum class ETouchToggle : uint8
	{
		None,
		Aim,
		Sprint,
		Crouch
	};

	struct FTouchButtonLayout
	{
		TCHAR Icon;
		FKey Key;
		FVector2D Center;
		float Size;
		ETouchToggle Toggle = ETouchToggle::None;
	};

	TArray<FTouchButtonLayout> GetButtonLayout()
	{
		return {
			// Fire under the right thumb, and again on the left so one thumb can shoot while the other aims.
			{ IronveilIcons::Crosshair, EKeys::Gamepad_RightTrigger, FVector2D(0.88f, 0.70f), 130.f },
			{ IronveilIcons::Crosshair, EKeys::Gamepad_RightTrigger, FVector2D(0.10f, 0.36f), 90.f },
			// Scope and sprint toggle (see UIronveilInputConfig::AimToggle/SprintToggle): holding them needs too many fingers.
			{ IronveilIcons::Scope, EKeys::Gamepad_FaceButton_Top, FVector2D(0.74f, 0.84f), 90.f, ETouchToggle::Aim },
			// Zoom steps the scope's magnification; crouch sits off the fire button's lower corner.
			{ IronveilIcons::ZoomIn, EKeys::Gamepad_DPad_Right, FVector2D(0.74f, 0.66f), 60.f },
			{ IronveilIcons::Crouch, EKeys::Gamepad_RightThumbstick, FVector2D(0.95f, 0.88f), 75.f, ETouchToggle::Crouch },
			{ IronveilIcons::Sprint, EKeys::Gamepad_LeftShoulder, FVector2D(0.27f, 0.60f), 80.f, ETouchToggle::Sprint },
			{ IronveilIcons::Jump, EKeys::Gamepad_FaceButton_Bottom, FVector2D(0.94f, 0.42f), 85.f },
			{ IronveilIcons::Reload, EKeys::Gamepad_FaceButton_Left, FVector2D(0.79f, 0.52f), 80.f },
			{ IronveilIcons::Pause, EKeys::Gamepad_Special_Right, FVector2D(0.965f, 0.08f), 60.f },
			// Under the menu button, clear of the kill feed (which sits left of both).
			{ IronveilIcons::Leaderboard, EKeys::Gamepad_Special_Left, FVector2D(0.965f, 0.235f), 60.f },
			// Items: switch weapon above Reload, pick up inside the right thumb's reach, heal beside Aim.
			{ IronveilIcons::Swap, EKeys::Gamepad_RightShoulder, FVector2D(0.80f, 0.30f), 70.f },
			{ IronveilIcons::PickUp, EKeys::Gamepad_FaceButton_Right, FVector2D(0.66f, 0.64f), 70.f },
			{ IronveilIcons::Medkit, EKeys::Gamepad_DPad_Up, FVector2D(0.62f, 0.86f), 70.f },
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
	Interface->InactiveOpacity = 0.7f;
	Interface->TimeUntilDeactive = 0.5f;
	// Fixed positions: the stick never jumps to where a thumb lands, so the layout stays predictable.
	Interface->TimeUntilReset = 0.f;
	Interface->bPreventRecenter = true;
	Interface->ActivationDelay = 0.f;
	Interface->StartupDelay = 0.f;

	FTouchInputControl& MoveStick = Interface->Controls.AddDefaulted_GetRef();
	MoveStick.Image1 = UIronveilUIResources::GetTexture(EIronveilUITexture::TouchStickThumb);
	MoveStick.Image2 = UIronveilUIResources::GetTexture(EIronveilUITexture::TouchStickBase);
	MoveStick.Center = MoveStickCenter;
	MoveStick.VisualSize = FVector2D(MoveStickSize);
	MoveStick.ThumbSize = FVector2D(MoveStickThumbSize);
	MoveStick.InteractionSize = FVector2D(MoveStickSize * 1.3f);
	MoveStick.MainInputKey = EKeys::Gamepad_LeftX;
	MoveStick.AltInputKey = EKeys::Gamepad_LeftY;

	UTexture2D* ButtonArt = UIronveilUIResources::GetTexture(EIronveilUITexture::TouchButton);
	for (const FTouchButtonLayout& Button : GetButtonLayout())
	{
		FTouchInputControl& Control = Interface->Controls.AddDefaulted_GetRef();
		Control.bTreatAsButton = true;
		Control.Image2 = ButtonArt;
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
			const FAnchors Anchor(Button.Center.X, Button.Center.Y);

			UImage* Highlight = nullptr;
			if (Button.Toggle != ETouchToggle::None)
			{
				Highlight = IronveilUIStyle::MakeImage(WidgetTree, EIronveilUITexture::Ring, FVector2D(Button.Size), IronveilUIStyle::AccentColor);
				UCanvasPanelSlot* HighlightSlot = IronveilUIStyle::AddToCanvas(Root, Highlight, Anchor, FVector2D(0.5f), FVector2D::ZeroVector);
				HighlightSlot->SetAutoSize(false);
				Highlight->SetVisibility(ESlateVisibility::Collapsed);
			}
			Highlights.Add(Highlight);

			UTextBlock* Icon = IronveilUIStyle::MakeIcon(WidgetTree, Button.Icon, Button.Size * IconToButtonRatio);
			Icon->SetRenderOpacity(IconOpacity);
			IronveilUIStyle::AddToCanvas(Root, Icon, Anchor, FVector2D(0.5f), FVector2D::ZeroVector);
			Icons.Add(Icon);
		}
	}
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UTouchControlLabelsWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// Same rule as SVirtualJoystick: sizes scale with the longer screen side, in this widget's (DPI-scaled) units.
	const float ScreenWidth = MyGeometry.GetLocalSize().GetMax();
	if (ScreenWidth > 0.f && !FMath::IsNearlyEqual(ScreenWidth, AppliedScreenWidth, 1.f))
	{
		ApplyScale(ScreenWidth);
	}
}

void UTouchControlLabelsWidget::ApplyScale(float ScreenWidth)
{
	AppliedScreenWidth = ScreenWidth;
	const float Scale = ScreenWidth / ReferenceScreenWidth;
	const TArray<FTouchButtonLayout> Layout = GetButtonLayout();

	for (int32 Index = 0; Index < Layout.Num() && Index < Icons.Num(); ++Index)
	{
		const float Size = Layout[Index].Size * Scale;
		if (UTextBlock* Icon = Icons[Index])
		{
			// Font sizes are points (4/3 of a Slate unit), so the glyph is IconToButtonRatio of the button's width.
			Icon->SetFont(UIronveilUIResources::GetFont(EIronveilFont::Icon, Size * IconToButtonRatio * 0.75f));
		}
		if (UImage* Highlight = Highlights[Index])
		{
			if (UCanvasPanelSlot* HighlightSlot = Cast<UCanvasPanelSlot>(Highlight->Slot))
			{
				HighlightSlot->SetSize(FVector2D(Size * 1.06f));
			}
		}
	}
}

void UTouchControlLabelsWidget::SetToggleStates(bool bAiming, bool bSprinting, bool bCrouched)
{
	if (bAiming == bAimingOn && bSprinting == bSprintingOn && bCrouched == bCrouchedOn)
	{
		return;
	}
	bAimingOn = bAiming;
	bSprintingOn = bSprinting;
	bCrouchedOn = bCrouched;

	const TArray<FTouchButtonLayout> Layout = GetButtonLayout();
	for (int32 Index = 0; Index < Layout.Num() && Index < Icons.Num(); ++Index)
	{
		const ETouchToggle Toggle = Layout[Index].Toggle;
		if (Toggle == ETouchToggle::None)
		{
			continue;
		}
		const bool bOn = Toggle == ETouchToggle::Aim ? bAiming : (Toggle == ETouchToggle::Sprint ? bSprinting : bCrouched);
		if (UImage* Highlight = Highlights[Index])
		{
			Highlight->SetVisibility(bOn ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
		if (UTextBlock* Icon = Icons[Index])
		{
			Icon->SetColorAndOpacity(FSlateColor(bOn ? IronveilUIStyle::AccentColor : IronveilUIStyle::TextColor));
		}
	}
}
