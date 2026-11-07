#include "UI/IronveilLoadingScreen.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/Texture2D.h"
#include "MoviePlayer.h"
#include "Rendering/DrawElements.h"
#include "UI/IronveilUIMotion.h"
#include "UI/IronveilUIStyle.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSafeZone.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "IronveilLoadingScreen"

namespace
{
	constexpr float LoadingMargin = 96.f;
	constexpr float LoadingPictureSize = 520.f;

	/**
	 * A hairline track with a bright segment sweeping along it: the load is under way, with no promise of when it ends
	 * (the engine reports no progress while a map opens). Everything here runs on the movie player's thread, so it
	 * reads only the clock and its own brush.
	 */
	class SLoadingSweep : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SLoadingSweep) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&)
		{
			StartSeconds = FPlatformTime::Seconds();
		}

		virtual FVector2D ComputeDesiredSize(float) const override
		{
			return FVector2D(64.f, 3.f);
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect, FSlateWindowElementList& OutDrawElements,
			int32 LayerId, const FWidgetStyle& WidgetStyle, bool bParentEnabled) const override
		{
			using namespace IronveilUIStyle;
			const FVector2f Size = FVector2f(Geometry.GetLocalSize());
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId, Geometry.ToPaintGeometry(), &White, ESlateDrawEffect::None,
				FLinearColor(1.f, 1.f, 1.f, 0.1f));

			// A segment a quarter of the track long crosses it every 1.4 s, easing in and out.
			const float Phase = static_cast<float>(FMath::Fmod((FPlatformTime::Seconds() - StartSeconds) / 1.4, 1.0));
			const float Width = Size.X * 0.25f;
			const float Left = FMath::Lerp(-Width, Size.X, IronveilUIMotion::EaseInOutSine(Phase));
			const float VisibleLeft = FMath::Max(Left, 0.f);
			const float VisibleRight = FMath::Min(Left + Width, Size.X);
			if (VisibleRight > VisibleLeft)
			{
				FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 1,
					Geometry.ToPaintGeometry(FVector2f(VisibleRight - VisibleLeft, Size.Y), FSlateLayoutTransform(FVector2f(VisibleLeft, 0.f))),
					&White, ESlateDrawEffect::None, AccentColor);
			}
			return LayerId + 1;
		}

	private:
		FSlateColorBrush White = FSlateColorBrush(FLinearColor::White);
		double StartSeconds = 0.0;
	};

	/** The whole screen. Built on the game thread; painted on the movie player's. */
	class SIronveilLoadingScreen : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SIronveilLoadingScreen) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const IronveilLoadingScreen::FContent& Content)
		{
			using namespace IronveilUIStyle;

			Picture.Reset(Content.Picture);
			if (Content.Picture)
			{
				PictureBrush.SetResourceObject(Content.Picture);
				PictureBrush.ImageSize = FVector2D(LoadingPictureSize);
			}
			StartSeconds = FPlatformTime::Seconds();

			// One of the field tips, chosen once.
			const FText Tips[] = {
				LOCTEXT("TipHoldGrenade", "Hold the grenade button to aim the throw, and let go to throw it."),
				LOCTEXT("TipCardHolster", "Tap the weapon card in your hands again to put it away and run faster."),
				LOCTEXT("TipVault", "Run at a low wall or an open window to vault straight through it."),
				LOCTEXT("TipZone", "The safe zone shrinks as the match goes on. Keep moving with it."),
				LOCTEXT("TipProne", "Lie down in tall grass and you are hard to spot from a distance."),
			};
			const FText Tip = Tips[FMath::RandHelper(UE_ARRAY_COUNT(Tips))];

			const FSlateFontInfo CaptionFont = GetFont(ETextStyle::Caption);
			// The display size, not the wordmark's: a long place name has to fit beside the picture on a phone, whose
			// safe zone pushes the text in from the edge.
			FSlateFontInfo NameFont = GetFont(ETextStyle::Display);
			NameFont.Size = 72.f;
			const FSlateFontInfo DetailFont = GetFont(ETextStyle::Label);
			const FSlateFontInfo BodyFont = GetFont(ETextStyle::Body);

			ChildSlot
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SNew(SBorder)
					.BorderImage(&Backdrop)
				]
				+ SOverlay::Slot()
				[
					SNew(SSafeZone)
					.Padding(FMargin(LoadingMargin, 72.f, LoadingMargin, 64.f))
					[
						SNew(SOverlay)
						// The map, framed, on the right.
						+ SOverlay::Slot()
						.HAlign(HAlign_Right)
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.f, 0.f, 0.f, 40.f))
						[
							SNew(SBorder)
							.BorderImage(&Frame)
							.Padding(FMargin(6.f))
							.Visibility(Content.Picture ? EVisibility::HitTestInvisible : EVisibility::Collapsed)
							[
								SNew(SBox)
								.WidthOverride(LoadingPictureSize)
								.HeightOverride(LoadingPictureSize)
								[
									SNew(SImage)
									.Image(&PictureBrush)
								]
							]
						]
						// The deployment: where to, how, and a tip; lower left.
						+ SOverlay::Slot()
						.HAlign(HAlign_Left)
						.VAlign(VAlign_Bottom)
						.Padding(FMargin(0.f, 0.f, 0.f, 72.f))
						[
							SNew(SBox)
							.MaxDesiredWidth(1100.f)
							[
								SNew(SVerticalBox)
								+ SVerticalBox::Slot()
								.AutoHeight()
								[
									SNew(STextBlock)
									.Text(LOCTEXT("DeployingTo", "Deploying to"))
									.Font(CaptionFont)
									.ColorAndOpacity(AccentColor)
									.TransformPolicy(ETextTransformPolicy::ToUpper)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(0.f, 6.f, 0.f, 0.f))
								[
									SNew(STextBlock)
									.Text(Content.MapName)
									.Font(NameFont)
									.ColorAndOpacity(TextColor)
									.TransformPolicy(ETextTransformPolicy::ToUpper)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(2.f, 0.f, 0.f, 0.f))
								[
									SNew(STextBlock)
									.Text(Content.Details)
									.Font(DetailFont)
									.ColorAndOpacity(MutedTextColor)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(2.f, 44.f, 0.f, 0.f))
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Top)
									.Padding(FMargin(0.f, 2.f, 16.f, 0.f))
									[
										SNew(STextBlock)
										.Text(LOCTEXT("TipLabel", "Tip"))
										.Font(CaptionFont)
										.ColorAndOpacity(AccentColor)
										.TransformPolicy(ETextTransformPolicy::ToUpper)
									]
									+ SHorizontalBox::Slot()
									.FillWidth(1.f)
									[
										SNew(STextBlock)
										.Text(Tip)
										.Font(BodyFont)
										.ColorAndOpacity(TextColor)
										.AutoWrapText(true)
									]
								]
							]
						]
						// The bar along the bottom, the status over its right end.
						+ SOverlay::Slot()
						.VAlign(VAlign_Bottom)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot()
							.AutoHeight()
							.HAlign(HAlign_Right)
							.Padding(FMargin(0.f, 0.f, 0.f, 14.f))
							[
								SNew(STextBlock)
								.Text(this, &SIronveilLoadingScreen::GetStatusText)
								.Font(CaptionFont)
								.ColorAndOpacity(MutedTextColor)
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(SBox)
								.HeightOverride(3.f)
								[
									SNew(SLoadingSweep)
								]
							]
						]
					]
				]
			];
		}

	private:
		/** "LOADING", "LOADING .", ... a dot a third of a second. */
		FText GetStatusText() const
		{
			static const FText Frames[] = {
				LOCTEXT("Loading0", "LOADING"),
				LOCTEXT("Loading1", "LOADING ."),
				LOCTEXT("Loading2", "LOADING . ."),
				LOCTEXT("Loading3", "LOADING . . ."),
			};
			const int32 Step = static_cast<int32>((FPlatformTime::Seconds() - StartSeconds) * 3.0) % UE_ARRAY_COUNT(Frames);
			return Frames[Step];
		}

		TStrongObjectPtr<UTexture2D> Picture;
		FSlateBrush PictureBrush;
		FSlateColorBrush Backdrop = FSlateColorBrush(IronveilUIStyle::BackdropColor);
		FSlateRoundedBoxBrush Frame = FSlateRoundedBoxBrush(IronveilUIStyle::PanelColor, IronveilUIStyle::SmallCornerRadius,
			IronveilUIStyle::Lighten(IronveilUIStyle::PanelRaisedColor, 0.22f), 1.f);
		double StartSeconds = 0.0;
	};
}

TSharedRef<SWidget> IronveilLoadingScreen::MakeWidget(const FContent& Content)
{
	return SNew(SIronveilLoadingScreen, Content);
}

void IronveilLoadingScreen::ShowDuringNextLoad(const FContent& Content)
{
	IGameMoviePlayer* MoviePlayer = IsMoviePlayerEnabled() ? GetMoviePlayer() : nullptr;
	if (!MoviePlayer)
	{
		return;
	}
	FLoadingScreenAttributes Attributes;
	Attributes.WidgetLoadingScreen = MakeWidget(Content);
	Attributes.bAutoCompleteWhenLoadingCompletes = true;
	Attributes.bMoviesAreSkippable = false;
	// Long enough to read where the drop is, even when the map was already loaded in the lobby.
	Attributes.MinimumLoadingScreenDisplayTime = 1.2f;
	MoviePlayer->SetupLoadingScreen(Attributes);
}

#undef LOCTEXT_NAMESPACE
