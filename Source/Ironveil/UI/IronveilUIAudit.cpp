#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Containers/Ticker.h"
#include "Core/IronveilLog.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "Layout/ArrangedChildren.h"
#include "Slate/SObjectWidget.h"
#include "Types/ReflectionMetadata.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"
#include "UI/TouchHUDWidget.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWidget.h"
#include "Widgets/Text/STextBlock.h"

#if !UE_BUILD_SHIPPING
// A named namespace: the module builds in unity mode, where other files keep helpers of the same names.
namespace IronveilUIAuditDetail
{
	/** Below this opacity a widget has faded out: nothing on it can be read or pressed. */
	constexpr float FadedOpacity = 0.05f;
	/** Sizes are rounded by layout; a hair under the floor is still on it. */
	constexpr float Tolerance = 0.5f;

	struct FAudit
	{
		/** One layout unit (of the 1080-tall layout) in the screen's absolute units. */
		float UnitScale = 1.f;
		FSlateRect Screen;
		/** Icons are glyphs drawn with a text block, not text, so they are left out of the text check. */
		const FCompositeFont* IconFont = nullptr;
		FString Owner;
		int32 Texts = 0;
		int32 Targets = 0;
		int32 SmallTexts = 0;
		int32 SmallTargets = 0;
	};

	const STextBlock* AsText(const SWidget& Widget)
	{
		static const FName TextType(TEXT("STextBlock"));
		return Widget.GetType() == TextType ? static_cast<const STextBlock*>(&Widget) : nullptr;
	}

	/**
	 * Whether a finger can press it: Slate's own controls (buttons, sliders) say so themselves; the touch HUD's controls
	 * take fingers directly, so they are counted too.
	 */
	bool IsControl(const SWidget& Widget)
	{
		static const FName ObjectWidgetType(TEXT("SObjectWidget"));
		if (Widget.IsInteractable())
		{
			return true;
		}
		const UUserWidget* Owner = Widget.GetType() == ObjectWidgetType ? static_cast<const SObjectWidget&>(Widget).GetWidgetObject() : nullptr;
		return Owner && Owner->IsA<UTouchControlWidget>();
	}

	/** The first words under a control (its label), so the log says which button is meant. */
	FString FindLabel(const SWidget& Widget, const FGeometry& Geometry, const FAudit& Audit)
	{
		if (const STextBlock* Text = AsText(Widget))
		{
			const FSlateFontInfo Font = Text->GetFont();
			if (Font.CompositeFont.Get() != Audit.IconFont && !Text->GetText().IsEmpty())
			{
				return Text->GetText().ToString().Left(40);
			}
		}
		FArrangedChildren Children(EVisibility::Visible);
		Widget.ArrangeChildren(Geometry, Children);
		for (int32 Index = 0; Index < Children.Num(); ++Index)
		{
			const FString Label = FindLabel(*Children[Index].Widget, Children[Index].Geometry, Audit);
			if (!Label.IsEmpty())
			{
				return Label;
			}
		}
		return FString();
	}

	void CheckText(const STextBlock& Text, float Scale, FAudit& Audit)
	{
		const FSlateFontInfo Font = Text.GetFont();
		if (Text.GetText().IsEmpty() || Font.CompositeFont.Get() == Audit.IconFont)
		{
			return;
		}
		++Audit.Texts;
		const float Points = Font.Size * Scale;
		if (Points < IronveilUIStyle::MinTextSize - 0.05f)
		{
			++Audit.SmallTexts;
			UE_LOG(LogIronveil, Display, TEXT("UI audit: small text %.1f pt \"%s\" in %s (%s)"), Points, *Text.GetText().ToString().Left(40), *Audit.Owner,
				*FReflectionMetaData::GetWidgetPath(Text));
		}
	}

	void CheckTarget(const SWidget& Widget, const FGeometry& Geometry, float Scale, FAudit& Audit)
	{
		++Audit.Targets;
		const FVector2D Size = FVector2D(Geometry.GetLocalSize()) * Scale;
		const float Floor = IronveilUIStyle::MinTouchTarget - Tolerance;
		if (Size.X < Floor || Size.Y < Floor)
		{
			++Audit.SmallTargets;
			UE_LOG(LogIronveil, Display, TEXT("UI audit: small target %.0f x %.0f \"%s\" in %s (%s)"), Size.X, Size.Y, *FindLabel(Widget, Geometry, Audit), *Audit.Owner,
				*FReflectionMetaData::GetWidgetPath(Widget));
		}
	}

	/**
	 * Walks what is painted, as Slate arranges it: only visible children, with their real geometry. bHitTestable says
	 * whether the parents still pass touches down to this widget.
	 */
	void Visit(const SWidget& Widget, const FGeometry& Geometry, bool bHitTestable, float Opacity, FAudit& Audit)
	{
		const float Shown = Opacity * Widget.GetRenderOpacity();
		bool bOnScreen = false;
		Geometry.GetLayoutBoundingRect().IntersectionWith(Audit.Screen, bOnScreen);
		if (Shown < FadedOpacity || !bOnScreen)
		{
			return;
		}

		// Layout scale only: a press or an intro animation scales the render transform for a moment, not the layout.
		const float Scale = Geometry.Scale / Audit.UnitScale;
		const EVisibility Visibility = Widget.GetVisibility();
		if (const STextBlock* Text = AsText(Widget))
		{
			CheckText(*Text, Scale, Audit);
		}
		if (bHitTestable && Visibility.IsHitTestVisible() && IsControl(Widget))
		{
			CheckTarget(Widget, Geometry, Scale, Audit);
		}

		FArrangedChildren Children(EVisibility::Visible);
		Widget.ArrangeChildren(Geometry, Children);
		const bool bChildrenHitTestable = bHitTestable && Visibility.AreChildrenHitTestVisible();
		for (int32 Index = 0; Index < Children.Num(); ++Index)
		{
			Visit(*Children[Index].Widget, Children[Index].Geometry, bChildrenHitTestable, Shown, Audit);
		}
	}

	/**
	 * 'ironveil.UIAudit [screen name]': every visible text under IronveilUIStyle::MinTextSize and every visible control
	 * a finger can press under MinTouchTarget in either axis, in the 1080-tall layout's units, on what is on screen now.
	 */
	void AuditUI(const TArray<FString>& Args, UWorld* World)
	{
		if (!World)
		{
			return;
		}
		FAudit Audit;
		Audit.IconFont = UIronveilUIResources::GetFont(EIronveilFont::Icon, IronveilUIStyle::MinTextSize).CompositeFont.Get();

		TArray<UUserWidget*> Screens;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Screens, UUserWidget::StaticClass(), /*TopLevelOnly*/ true);
		for (const UUserWidget* Screen : Screens)
		{
			const TSharedPtr<SWidget> Root = Screen ? Screen->GetCachedWidget() : nullptr;
			if (!Root.IsValid() || !Screen->IsVisible())
			{
				continue;
			}
			// A screen added to the viewport fills it at the layout's scale, so its own scale is one layout unit.
			const FGeometry& Geometry = Root->GetTickSpaceGeometry();
			Audit.UnitScale = FMath::Max(Geometry.Scale, UE_KINDA_SMALL_NUMBER);
			Audit.Screen = Geometry.GetLayoutBoundingRect();
			Audit.Owner = Screen->GetClass()->GetName();
			Visit(*Root, Geometry, /*bHitTestable*/ true, 1.f, Audit);
		}
		const FString Name = Args.IsEmpty() ? FString(TEXT("this screen")) : FString::Join(Args, TEXT(" "));
		UE_LOG(LogIronveil, Display, TEXT("UI audit: %d small texts, %d small targets on %s (%d texts and %d targets checked)."), Audit.SmallTexts, Audit.SmallTargets, *Name,
			Audit.Texts, Audit.Targets);
	}

	FAutoConsoleCommandWithWorldAndArgs CmdAuditUI(
		TEXT("ironveil.UIAudit"),
		TEXT("Development builds only. 'ironveil.UIAudit [screen name]': logs every visible text under the smallest allowed size and every visible control too small for a finger."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&AuditUI));

	/** No real finger or mouse uses these, so a test never fights the person at the machine. */
	constexpr int32 TestFinger = 7;
	constexpr int32 SecondTestFinger = 8;
	constexpr float TapSeconds = 0.1f;
	/** The furthest it goes in one frame: after a hitch (a picture being saved) a drag would otherwise be over in one jump. */
	constexpr float MaxFingerStep = 1.f / 30.f;

	/** Puts a finger down, takes it over to To (in Slate's absolute space) in so many seconds, and lifts it there. */
	void SendFinger(const FVector2D& From, const FVector2D& To, float Seconds, int32 Finger)
	{
		// The only player's; a phone's touches come from the same two.
		const FPlatformUserId User = FPlatformUserId::CreateFromInternalId(0);
		const FInputDeviceId Device = FInputDeviceId::CreateFromInternalId(0);
		FSlateApplication::Get().OnTouchStarted(nullptr, From, 1.f, Finger, User, Device);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([From, To, Seconds, Finger, User, Device, Age = 0.f](float DeltaSeconds) mutable
		{
			Age += FMath::Min(DeltaSeconds, MaxFingerStep);
			FSlateApplication& Slate = FSlateApplication::Get();
			const FVector2D At = FMath::Lerp(From, To, static_cast<double>(FMath::Clamp(Age / FMath::Max(Seconds, 0.01f), 0.f, 1.f)));
			if (From != To)
			{
				Slate.OnTouchMoved(At, 1.f, Finger, User, Device);
			}
			if (Age < Seconds)
			{
				return true;
			}
			Slate.OnTouchEnded(At, Finger, User, Device);
			return false;
		}));
	}

	/**
	 * 'ironveil.Finger X Y [ToX ToY] [seconds]': a finger on the screen, in fractions of its width and height, sent
	 * the way the phone sends one, so it presses, drags and is refused exactly like a real one.
	 */
	void PutFinger(const TArray<FString>& Args, int32 Finger)
	{
		const TSharedPtr<SViewport> Viewport = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetGameViewportWidget() : nullptr;
		if (Args.Num() < 2 || !Viewport.IsValid() || !FSlateApplication::IsInitialized())
		{
			return;
		}
		const FGeometry& Screen = Viewport->GetTickSpaceGeometry();
		const auto Place = [&Screen, &Args](int32 First)
		{
			return FVector2D(Screen.LocalToAbsolute(FVector2D(FCString::Atod(*Args[First]), FCString::Atod(*Args[First + 1])) * Screen.GetLocalSize()));
		};
		const FVector2D From = Place(0);
		const FVector2D To = Args.Num() >= 4 ? Place(2) : From;
		SendFinger(From, To, Args.Num() % 2 == 1 ? FCString::Atof(*Args.Last()) : TapSeconds, Finger);
	}

	/** The middle, in Slate's absolute space, of the control with exactly this label that a finger could press now. */
	TOptional<FVector2D> FindControl(const SWidget& Widget, const FGeometry& Geometry, const FSlateRect& Window, float Opacity, const FString& Label, const FAudit& Audit)
	{
		const float Shown = Opacity * Widget.GetRenderOpacity();
		if (Shown < FadedOpacity)
		{
			return TOptional<FVector2D>();
		}
		const EVisibility Visibility = Widget.GetVisibility();
		const FVector2D Middle(Geometry.GetAbsolutePositionAtCoordinates(FVector2D(0.5)));
		if (Visibility.IsHitTestVisible() && IsControl(Widget) && Window.ContainsPoint(Middle) && FindLabel(Widget, Geometry, Audit) == Label)
		{
			return Middle;
		}
		// What a list has scrolled out of its window cannot be pressed.
		bool bInWindow = true;
		const FSlateRect Inside = Widget.GetClipping() == EWidgetClipping::ClipToBounds ? Geometry.GetLayoutBoundingRect().IntersectionWith(Window, bInWindow) : Window;
		if (!bInWindow || !Visibility.AreChildrenHitTestVisible())
		{
			return TOptional<FVector2D>();
		}
		FArrangedChildren Children(EVisibility::Visible);
		Widget.ArrangeChildren(Geometry, Children);
		for (int32 Index = 0; Index < Children.Num(); ++Index)
		{
			if (const TOptional<FVector2D> Found = FindControl(*Children[Index].Widget, Children[Index].Geometry, Inside, Shown, Label, Audit))
			{
				return Found;
			}
		}
		return TOptional<FVector2D>();
	}

	/** 'ironveil.Tap <label>': a finger's tap on the button with this label, wherever the screen has it. */
	void TapLabel(const TArray<FString>& Args, UWorld* World)
	{
		const FString Label = FString::Join(Args, TEXT(" "));
		if (!World || Label.IsEmpty() || !FSlateApplication::IsInitialized())
		{
			return;
		}
		FAudit Audit;
		Audit.IconFont = UIronveilUIResources::GetFont(EIronveilFont::Icon, IronveilUIStyle::MinTextSize).CompositeFont.Get();
		TArray<UUserWidget*> Screens;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Screens, UUserWidget::StaticClass(), /*TopLevelOnly*/ true);
		for (const UUserWidget* Screen : Screens)
		{
			const TSharedPtr<SWidget> Root = Screen ? Screen->GetCachedWidget() : nullptr;
			if (!Root.IsValid() || !Screen->IsVisible())
			{
				continue;
			}
			const FGeometry& Geometry = Root->GetTickSpaceGeometry();
			if (const TOptional<FVector2D> Found = FindControl(*Root, Geometry, Geometry.GetLayoutBoundingRect(), 1.f, Label, Audit))
			{
				UE_LOG(LogIronveil, Log, TEXT("ironveil.Tap: '%s' on %s at %s."), *Label, *Screen->GetClass()->GetName(), *Found->ToString());
				SendFinger(*Found, *Found, TapSeconds, TestFinger);
				return;
			}
		}
		UE_LOG(LogIronveil, Warning, TEXT("ironveil.Tap: no button '%s' to press on this screen."), *Label);
	}

	FAutoConsoleCommandWithWorldAndArgs CmdTap(
		TEXT("ironveil.Tap"),
		TEXT("Development builds only. 'ironveil.Tap <label>': a finger's tap on the button with exactly this label, wherever it stands; a warning when there is none to press."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TapLabel));

	FAutoConsoleCommand CmdFinger(
		TEXT("ironveil.Finger"),
		TEXT("Development builds only. 'ironveil.Finger X Y [ToX ToY] [seconds]': taps, holds or drags a finger; places in fractions of the screen."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&PutFinger, TestFinger));

	FAutoConsoleCommand CmdSecondFinger(
		TEXT("ironveil.SecondFinger"),
		TEXT("Development builds only. As ironveil.Finger, with another finger: the two together pinch."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&PutFinger, SecondTestFinger));
}
#endif
