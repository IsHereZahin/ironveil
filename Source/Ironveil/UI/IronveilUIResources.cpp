#include "UI/IronveilUIResources.h"

#include "Core/IronveilLog.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "Fonts/CompositeFont.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"

namespace
{
	struct FFontFile
	{
		const TCHAR* Typeface;
		const TCHAR* File;
	};

	TSharedPtr<const FCompositeFont> MakeFamily(std::initializer_list<FFontFile> Files, bool bFallBackToEngineFont)
	{
		TSharedRef<FCompositeFont> Family = MakeShared<FCompositeFont>();
		for (const FFontFile& Font : Files)
		{
			const FString Path = FPaths::ProjectContentDir() / TEXT("UI/Fonts") / Font.File;
			if (!FPaths::FileExists(Path))
			{
				UE_LOG(LogIronveil, Warning, TEXT("UI font %s is missing; that text uses the engine font instead."), *Path);
				return nullptr;
			}
			Family->DefaultTypeface.AppendFont(Font.Typeface, Path, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
		}
		if (bFallBackToEngineFont)
		{
			// Characters the family lacks (player names in other scripts, for example) come from the engine font.
			Family->FallbackTypeface.Typeface = FCoreStyle::GetDefaultFont()->DefaultTypeface;
		}
		return Family;
	}

	/**
	 * The game-action and weapon icons (GameIcons.ttf) draw their own codepoint range (U+F300 up, which Material Icons
	 * leaves free); the rest of the icon family stays Material Icons.
	 */
	void AddGameIcons(TSharedPtr<const FCompositeFont>& IconFamily)
	{
		const FString Path = FPaths::ProjectContentDir() / TEXT("UI/Fonts/GameIcons.ttf");
		if (!IconFamily || !FPaths::FileExists(Path))
		{
			UE_LOG(LogIronveil, Warning, TEXT("Game icon font %s is missing; game icons will be blank."), *Path);
			return;
		}
		TSharedRef<FCompositeFont> Family = MakeShared<FCompositeFont>(*IconFamily);
		FCompositeSubFont& GameIcons = Family->SubTypefaces.AddDefaulted_GetRef();
		GameIcons.CharacterRanges.Add(FInt32Range(FInt32Range::BoundsType::Inclusive(0xF300), FInt32Range::BoundsType::Inclusive(0xF3FF)));
		GameIcons.Typeface.AppendFont(TEXT("Regular"), Path, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
		IconFamily = Family;
	}

	FName GetTypefaceName(EIronveilFont Font)
	{
		switch (Font)
		{
		case EIronveilFont::DisplayBold: return TEXT("Bold");
		case EIronveilFont::BodyMedium: return TEXT("Medium");
		case EIronveilFont::DisplaySemiBold:
		case EIronveilFont::BodySemiBold: return TEXT("SemiBold");
		default: return TEXT("Regular");
		}
	}

	// Texture generation. Pixels are evaluated in centred coordinates (-1..1 across the texture); colours are sRGB.
	struct FTexel
	{
		FVector3f Color = FVector3f(1.f);
		float Alpha = 0.f;
	};

	/** 1 inside, 0 outside, with a soft edge of EdgeWidth; SignedDistance is negative inside the shape. */
	float Coverage(float SignedDistance, float EdgeWidth)
	{
		return FMath::Clamp(0.5f - SignedDistance / EdgeWidth, 0.f, 1.f);
	}

	float RingCoverage(float Distance, float Radius, float HalfThickness, float EdgeWidth)
	{
		return Coverage(FMath::Abs(Distance - Radius) - HalfThickness, EdgeWidth);
	}

	/**
	 * Distance from the centre in an octagon's measure (its flat sides at 1): the touch controls are octagons, the
	 * tactical language's cut corners, instead of round buttons.
	 */
	float OctagonDistance(float X, float Y)
	{
		const float AbsX = FMath::Abs(X);
		const float AbsY = FMath::Abs(Y);
		return FMath::Max3(AbsX, AbsY, (AbsX + AbsY) * UE_INV_SQRT_2);
	}

	/** Clockwise angle from straight up, 0 to 2 pi. */
	float AngleFromTop(float X, float Y)
	{
		const float Angle = FMath::Atan2(X, -Y);
		return Angle < 0.f ? Angle + 2.f * PI : Angle;
	}

	FTexel Over(const FTexel& Top, const FTexel& Bottom)
	{
		FTexel Result;
		Result.Alpha = Top.Alpha + Bottom.Alpha * (1.f - Top.Alpha);
		if (Result.Alpha > KINDA_SMALL_NUMBER)
		{
			Result.Color = (Top.Color * Top.Alpha + Bottom.Color * Bottom.Alpha * (1.f - Top.Alpha)) / Result.Alpha;
		}
		return Result;
	}

	FTexel White(float Alpha)
	{
		FTexel Texel;
		Texel.Alpha = Alpha;
		return Texel;
	}

	FTexel Tinted(const FVector3f& Color, float Alpha)
	{
		FTexel Texel;
		Texel.Color = Color;
		Texel.Alpha = Alpha;
		return Texel;
	}

	FTexel EvaluateTexel(EIronveilUITexture Texture, float X, float Y, float U, float V, float Edge)
	{
		const float Distance = FMath::Sqrt(X * X + Y * Y);
		const float Octagon = OctagonDistance(X, Y);
		const FVector3f PanelColor(0.055f, 0.086f, 0.125f);

		switch (Texture)
		{
		case EIronveilUITexture::SoftDisc:
			return White(Coverage(Distance - 0.96f, Edge));
		case EIronveilUITexture::Ring:
			// The toggle mark round a touch button, octagonal like the button.
			return White(RingCoverage(Octagon, 0.86f, 0.045f, Edge));
		case EIronveilUITexture::Glow:
			return White(FMath::Pow(FMath::Clamp(1.f - Distance, 0.f, 1.f), 2.2f));
		case EIronveilUITexture::RadialVignette:
			return White(FMath::Pow(FMath::SmoothStep(0.62f, 1.38f, Distance), 1.6f));
		case EIronveilUITexture::HorizontalFade:
			return White(FMath::Pow(1.f - U, 1.6f));
		case EIronveilUITexture::VerticalFade:
			return White(FMath::Pow(V, 1.6f));
		case EIronveilUITexture::SpinnerArc:
		{
			const float Sweep = 1.5f * PI;
			const float Angle = AngleFromTop(X, Y);
			return White(Angle < Sweep ? RingCoverage(Distance, 0.82f, 0.1f, Edge) * (Angle / Sweep) : 0.f);
		}
		case EIronveilUITexture::DamageArc:
		{
			// A short, thin arc at the top, brightest in the middle; the HUD rotates it to point at the attacker.
			const float Degrees = FMath::RadiansToDegrees(FMath::Abs(FMath::Atan2(X, -Y)));
			return White(RingCoverage(Distance, 0.86f, 0.03f, Edge) * (1.f - FMath::SmoothStep(6.f, 20.f, Degrees)));
		}
		case EIronveilUITexture::TouchDisc:
		case EIronveilUITexture::TouchDiscPressed:
		{
			// A flat, dark octagon with a thin light edge and a fainter inner line, over a soft shadow so it reads on
			// bright ground and sky alike. Pressed, it fills lighter and its edge goes full white.
			const bool bPressed = Texture == EIronveilUITexture::TouchDiscPressed;
			const float Inside = Coverage(Octagon - 0.86f, Edge);
			const float FillAlpha = bPressed ? 0.7f : 0.42f;
			const FVector3f FillColor = bPressed ? FVector3f(0.24f, 0.25f, 0.24f) : FVector3f(0.03f, 0.035f, 0.035f);
			const FTexel Shadow = Tinted(FVector3f(0.f), 0.28f * (1.f - FMath::SmoothStep(0.86f, 0.97f, Octagon)) * (1.f - Inside));
			const FTexel Fill = Over(Tinted(FillColor, FillAlpha * Inside), Shadow);
			const FTexel Inner = Over(White(0.12f * RingCoverage(Octagon, 0.76f, 0.008f, Edge)), Fill);
			return Over(White((bPressed ? 1.f : 0.72f) * RingCoverage(Octagon, 0.86f, 0.016f, Edge)), Inner);
		}
		case EIronveilUITexture::TouchStickBase:
		{
			// The buttons' flat dark octagon, an inner line halfway out marking a walk from a run, and ticks on the
			// four directions.
			const FTexel Fill = Tinted(FVector3f(0.03f, 0.035f, 0.035f), 0.32f * Coverage(Octagon - 0.93f, Edge));
			const FTexel Inner = Over(White(0.14f * RingCoverage(Octagon, 0.55f, 0.008f, Edge)), Fill);
			const bool bOnAxis = FMath::Abs(X) < 0.012f || FMath::Abs(Y) < 0.012f;
			const float Tick = bOnAxis && Octagon > 0.82f && Octagon < 0.93f ? 0.6f : 0.f;
			return Over(White(FMath::Max(0.62f * RingCoverage(Octagon, 0.93f, 0.014f, Edge), Tick)), Inner);
		}
		case EIronveilUITexture::TouchStickThumb:
		{
			// A dark octagon with a bright edge and a centre mark, not a glossy white ball.
			const FTexel Fill = Tinted(FVector3f(0.06f, 0.065f, 0.065f), 0.6f * Coverage(Octagon - 0.86f, Edge));
			const FTexel Centre = Over(White(0.55f * Coverage(Octagon - 0.12f, Edge)), Fill);
			return Over(White(0.92f * RingCoverage(Octagon, 0.86f, 0.035f, Edge)), Centre);
		}
		case EIronveilUITexture::ScopeLens:
		{
			const FVector3f Black(0.f);
			// Black beyond the lens, darkening toward its rim.
			const FTexel Surround = Tinted(Black, 1.f - Coverage(Distance - 0.97f, Edge));
			const FTexel RimShade = Tinted(Black, 0.45f * FMath::SmoothStep(0.78f, 0.97f, Distance));
			// Duplex reticle: fine lines across the centre, thick posts toward the rim.
			const float AbsX = FMath::Abs(X);
			const float AbsY = FMath::Abs(Y);
			const float HalfWidth = FMath::Max(AbsX, AbsY) > 0.45f ? 0.012f : 0.0035f;
			const float Line = FMath::Max(Coverage(AbsY - HalfWidth, Edge) * (AbsX > 0.02f ? 1.f : 0.f), Coverage(AbsX - HalfWidth, Edge) * (AbsY > 0.02f ? 1.f : 0.f));
			const FTexel Reticle = Tinted(Black, 0.9f * Line * Coverage(Distance - 0.97f, Edge));
			const FTexel CentreDot = Tinted(FVector3f(1.f, 0.16f, 0.12f), Coverage(Distance - 0.008f, Edge));
			return Over(CentreDot, Over(Reticle, Over(RimShade, Surround)));
		}
		case EIronveilUITexture::RedDot:
		{
			const FVector3f Red(1.f, 0.18f, 0.14f);
			const float Glow = 0.5f * FMath::Pow(FMath::Clamp(1.f - Distance, 0.f, 1.f), 2.f);
			return Over(Tinted(Red, Coverage(Distance - 0.3f, Edge)), Tinted(Red, Glow));
		}
		default:
			return White(1.f);
		}
	}

	FIntPoint GetTextureSize(EIronveilUITexture Texture)
	{
		switch (Texture)
		{
		case EIronveilUITexture::HorizontalFade: return FIntPoint(256, 4);
		case EIronveilUITexture::VerticalFade: return FIntPoint(4, 256);
		// Drawn the full height of the screen, so its reticle lines need the extra resolution.
		case EIronveilUITexture::ScopeLens: return FIntPoint(1024, 1024);
		case EIronveilUITexture::RedDot: return FIntPoint(64, 64);
		default: return FIntPoint(256, 256);
		}
	}
}

bool UIronveilUIResources::ShouldCreateSubsystem(UObject* Outer) const
{
	return !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

TCHAR IronveilIcons::ForWeapon(FName HudIcon)
{
	if (HudIcon == TEXT("Pistol"))
	{
		return Pistol;
	}
	if (HudIcon == TEXT("SMG"))
	{
		return SMG;
	}
	if (HudIcon == TEXT("Shotgun"))
	{
		return Shotgun;
	}
	if (HudIcon == TEXT("DMR"))
	{
		return DMR;
	}
	if (HudIcon == TEXT("Sniper"))
	{
		return Sniper;
	}
	return Rifle;
}

void UIronveilUIResources::Deinitialize()
{
	Textures.Reset();
	DisplayFamily.Reset();
	BodyFamily.Reset();
	IconFamily.Reset();
	Super::Deinitialize();
}

UIronveilUIResources* UIronveilUIResources::Get()
{
	return GEngine ? GEngine->GetEngineSubsystem<UIronveilUIResources>() : nullptr;
}

const TSharedPtr<const FCompositeFont>& UIronveilUIResources::GetFamily(EIronveilFont Font)
{
	if (!bFontsLoaded)
	{
		bFontsLoaded = true;
		DisplayFamily = MakeFamily({ { TEXT("SemiBold"), TEXT("Rajdhani-SemiBold.ttf") }, { TEXT("Bold"), TEXT("Rajdhani-Bold.ttf") } }, true);
		BodyFamily = MakeFamily({ { TEXT("Regular"), TEXT("Barlow-Regular.ttf") }, { TEXT("Medium"), TEXT("Barlow-Medium.ttf") }, { TEXT("SemiBold"), TEXT("Barlow-SemiBold.ttf") } }, true);
		IconFamily = MakeFamily({ { TEXT("Regular"), TEXT("MaterialIcons-Regular.ttf") } }, false);
		AddGameIcons(IconFamily);
	}

	switch (Font)
	{
	case EIronveilFont::DisplaySemiBold:
	case EIronveilFont::DisplayBold:
		return DisplayFamily;
	case EIronveilFont::Icon:
		return IconFamily;
	default:
		return BodyFamily;
	}
}

FSlateFontInfo UIronveilUIResources::GetFont(EIronveilFont Font, float Size)
{
	UIronveilUIResources* Resources = Get();
	const TSharedPtr<const FCompositeFont>* Family = Resources ? &Resources->GetFamily(Font) : nullptr;
	if (!Family || !Family->IsValid())
	{
		const bool bBold = Font == EIronveilFont::DisplayBold || Font == EIronveilFont::DisplaySemiBold || Font == EIronveilFont::BodySemiBold;
		return FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Size);
	}
	return FSlateFontInfo(*Family, Size, GetTypefaceName(Font));
}

FText UIronveilUIResources::GetIconText(TCHAR Glyph)
{
	return FText::AsCultureInvariant(FString::Chr(Glyph));
}

UTexture2D* UIronveilUIResources::GetTexture(EIronveilUITexture Texture)
{
	UIronveilUIResources* Resources = Get();
	return Resources ? Resources->FindOrCreateTexture(Texture) : nullptr;
}

UTexture2D* UIronveilUIResources::FindOrCreateTexture(EIronveilUITexture Texture)
{
	const int32 Index = static_cast<int32>(Texture);
	if (Index < 0 || Index >= static_cast<int32>(EIronveilUITexture::Count))
	{
		return nullptr;
	}
	if (Textures.Num() <= Index)
	{
		Textures.SetNum(static_cast<int32>(EIronveilUITexture::Count));
	}
	if (Textures[Index])
	{
		return Textures[Index];
	}

	const FIntPoint Size = GetTextureSize(Texture);
	// About one and a half texels of soft edge, in centred coordinates.
	const float Edge = 3.f / FMath::Max(Size.X, Size.Y);

	TArray<uint8> Pixels;
	Pixels.SetNumUninitialized(Size.X * Size.Y * 4);
	for (int32 Row = 0; Row < Size.Y; ++Row)
	{
		for (int32 Column = 0; Column < Size.X; ++Column)
		{
			const float U = (Column + 0.5f) / Size.X;
			const float V = (Row + 0.5f) / Size.Y;
			const FTexel Texel = EvaluateTexel(Texture, U * 2.f - 1.f, V * 2.f - 1.f, U, V, Edge);

			// PF_B8G8R8A8 byte order.
			uint8* Pixel = &Pixels[(Row * Size.X + Column) * 4];
			Pixel[0] = static_cast<uint8>(FMath::Clamp(Texel.Color.Z, 0.f, 1.f) * 255.f + 0.5f);
			Pixel[1] = static_cast<uint8>(FMath::Clamp(Texel.Color.Y, 0.f, 1.f) * 255.f + 0.5f);
			Pixel[2] = static_cast<uint8>(FMath::Clamp(Texel.Color.X, 0.f, 1.f) * 255.f + 0.5f);
			Pixel[3] = static_cast<uint8>(FMath::Clamp(Texel.Alpha, 0.f, 1.f) * 255.f + 0.5f);
		}
	}

	UTexture2D* Created = UTexture2D::CreateTransient(Size.X, Size.Y, PF_B8G8R8A8, NAME_None, Pixels);
	if (Created)
	{
		Created->SRGB = true;
		Created->Filter = TF_Bilinear;
		Created->LODGroup = TEXTUREGROUP_UI;
		Created->AddressX = TA_Clamp;
		Created->AddressY = TA_Clamp;
		Created->UpdateResource();
	}
	Textures[Index] = Created;
	return Created;
}
