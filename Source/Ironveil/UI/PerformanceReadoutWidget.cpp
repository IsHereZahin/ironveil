#include "UI/PerformanceReadoutWidget.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "DynamicRHI.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "RHIGlobals.h"
#include "RenderTimer.h"
#include "UI/InterfaceSettings.h"
#include "UI/IronveilUIStyle.h"

#define LOCTEXT_NAMESPACE "IronveilPerformanceReadout"

namespace IronveilPerformanceDetail
{
	/** Long enough for figures that can be read, short enough to follow what the player does. */
	constexpr double StretchSeconds = 1.0;
	/** Under the backpack button, clear of a rounded screen corner. */
	const FVector2D ReadoutOffset(36.f, -6.f);

	FText Whole(double Value)
	{
		return FText::AsNumber(FMath::RoundToInt(Value), &FNumberFormattingOptions::DefaultNoGrouping());
	}
}

void UPerformanceReadoutWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildLayout();
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UPerformanceReadoutWidget::BuildLayout()
{
	using namespace IronveilUIStyle;

	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
	WidgetTree->RootWidget = Root;
	UVerticalBox* Lines = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	RateText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption);
	DeviceText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption);
	for (UTextBlock* Line : { RateText.Get(), DeviceText.Get() })
	{
		Lines->AddChildToVerticalBox(Line);
	}
	AddToCanvas(AddSafeCanvas(WidgetTree, Root), Lines, FAnchors(0.f, 1.f), FVector2D(0.f, 1.f), IronveilPerformanceDetail::ReadoutOffset);
}

void UPerformanceReadoutWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// By the clock: the engine's own frame time is capped, and stands still while the game is paused.
	const double Now = FPlatformTime::Seconds();
	if (StretchStart <= 0.0)
	{
		StretchStart = Now;
		LastFrame = Now;
		return;
	}
	SlowestFrame = FMath::Max(SlowestFrame, Now - LastFrame);
	LastFrame = Now;
	++Frames;
	GameTotal += FPlatformTime::ToMilliseconds(GGameThreadTime);
	RenderTotal += FPlatformTime::ToMilliseconds(GRenderThreadTime);
	DriverTotal += FPlatformTime::ToMilliseconds(GRHIThreadTime);
	GpuTotal += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
	if (Now - StretchStart >= IronveilPerformanceDetail::StretchSeconds)
	{
		ShowFigures(Now);
	}
}

void UPerformanceReadoutWidget::ShowFigures(double Now)
{
	using namespace IronveilPerformanceDetail;

	// The first line ends before the health number, on a narrow screen and with a slow phone's long figures too; the second
	// passes under the health bar.
	const FVector2D Screen = UWidgetLayoutLibrary::GetViewportSize(this) * (UIronveilInterfaceSettings::GetResolutionInUse() / 100.0);
	RateText->SetText(FText::Format(LOCTEXT("Rate", "{0} fps, worst {1} ms, {2}×{3}, detail {4}"), Whole(Frames / (Now - StretchStart)), Whole(SlowestFrame * 1000.0),
		Whole(Screen.X), Whole(Screen.Y), FText::AsNumber(UIronveilInterfaceSettings::GetDetailInUse())));

	// The detail above as its number, 0 low to 3 ultra, and here the build's kind: both change what the figures are worth.
	const double Megabytes = FPlatformMemory::GetStats().UsedPhysical / (1024.0 * 1024.0);
	DeviceText->SetText(FText::Format(LOCTEXT("Device", "Game {0}  Draw {1}  Driver {2}  GPU {3}  {4}, {5}, {6}, {7} MB"), Whole(GameTotal / Frames), Whole(RenderTotal / Frames),
		Whole(DriverTotal / Frames), Whole(GpuTotal / Frames), FText::FromString(GRHIAdapterName.Replace(TEXT(" (TM)"), TEXT(""))), FText::FromString(GDynamicRHI ? GDynamicRHI->GetName() : TEXT("")),
		FText::FromString(LexToString(FApp::GetBuildConfiguration())), Whole(Megabytes)));

	StretchStart = Now;
	SlowestFrame = 0.0;
	Frames = 0;
	GameTotal = RenderTotal = DriverTotal = GpuTotal = 0.0;
}

#undef LOCTEXT_NAMESPACE
