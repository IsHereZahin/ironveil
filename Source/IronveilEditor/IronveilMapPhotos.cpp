#include "IronveilMapPhotos.h"

#include "Engine/Texture2D.h"
#include "ImageCore.h"
#include "IronveilEditorAssets.h"
#include "ImageUtils.h"
#include "IronveilMapArt.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

namespace
{
	const TCHAR* StarterMountRoot = TEXT("/IronveilStarterContent/");
	FString MountedFolder;

	FString SavedPackageOf(const TCHAR* SavedName)
	{
		return IronveilMapArt::ArtRoot / TEXT("Photo") / SavedName;
	}

	UTexture2D* LoadSaved(const TCHAR* SavedName)
	{
		return LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("%s.%s"), *SavedPackageOf(SavedName), SavedName));
	}

	/** Image scaled to Width x Height and saved as ArtRoot/Photo/SavedName, stored and sampled as Use says. */
	UTexture2D* SaveImage(const FImage& Image, int32 Width, int32 Height, const TCHAR* SavedName, IronveilMapPhotos::EUse Use)
	{
		const bool bNormalMap = Use == IronveilMapPhotos::EUse::Normal;
		FImage Resized;
		Image.ResizeTo(Resized, Width, Height, ERawImageFormat::BGRA8, bNormalMap ? EGammaSpace::Linear : EGammaSpace::sRGB);

		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(SavedPackageOf(SavedName), FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		UTexture2D* Texture = NewObject<UTexture2D>(Package, SavedName, RF_Public | RF_Standalone);
		Texture->PreEditChange(nullptr);
		Texture->Source.Init(Width, Height, 1, 1, TSF_BGRA8, Resized.RawData.GetData());
		Texture->SRGB = !bNormalMap;
		Texture->CompressionSettings = bNormalMap ? TC_Normalmap : TC_Default;
		Texture->LODGroup = bNormalMap ? TEXTUREGROUP_WorldNormalMap : (Use == IronveilMapPhotos::EUse::Sky ? TEXTUREGROUP_Skybox : TEXTUREGROUP_World);
		Texture->AddressX = TA_Wrap;
		Texture->AddressY = Use == IronveilMapPhotos::EUse::Sky ? TA_Clamp : TA_Wrap;
		if (Use == IronveilMapPhotos::EUse::Screen)
		{
			Texture->LODGroup = TEXTUREGROUP_UI;
			Texture->MipGenSettings = TMGS_NoMipmaps;
			Texture->NeverStream = true;
			Texture->AddressX = TA_Clamp;
			Texture->AddressY = TA_Clamp;
		}
		Texture->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
	}
}

bool IronveilMapPhotos::Mount(const FString& StarterContentFolder)
{
	FString Folder = StarterContentFolder;
	FPaths::NormalizeDirectoryName(Folder);
	Folder /= TEXT("");
	if (!FPaths::DirectoryExists(Folder / TEXT("StarterContent/Textures")))
	{
		UE_LOG(LogIronveilContent, Display, TEXT("Starter Content not found at %s: using the photos already in the project."), *Folder);
		return false;
	}
	FPackageName::RegisterMountPoint(StarterMountRoot, Folder);
	MountedFolder = Folder;
	UE_LOG(LogIronveilContent, Display, TEXT("Starter Content mounted from %s."), *Folder);
	return true;
}

void IronveilMapPhotos::Unmount()
{
	if (!MountedFolder.IsEmpty())
	{
		FPackageName::UnRegisterMountPoint(StarterMountRoot, MountedFolder);
		MountedFolder.Reset();
	}
}

UTexture2D* IronveilMapPhotos::Import(const TCHAR* SourceName, const TCHAR* SavedName, int32 MaxSize, bool bNormalMap)
{
	UTexture2D* Source = MountedFolder.IsEmpty()
		? nullptr
		: LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("%sStarterContent/Textures/%s.%s"), StarterMountRoot, SourceName, SourceName));
	FImage Image;
	if (!Source || !Source->Source.IsValid() || !Source->Source.GetMipImage(Image, 0))
	{
		UTexture2D* Saved = LoadSaved(SavedName);
		if (!Saved)
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("Photo %s: neither the Starter Content nor a saved copy is available; a generated texture stands in."), SourceName);
		}
		return Saved;
	}

	const int32 Size = FMath::Min(MaxSize, FMath::Max(Image.SizeX, Image.SizeY));
	return SaveImage(Image, Size, Size, SavedName, bNormalMap ? EUse::Normal : EUse::Color);
}

namespace
{
	/** The average of a linear image, from about 64 x 64 samples spread over it. */
	FLinearColor Average(const FImage& Linear)
	{
		const int32 StepX = FMath::Max(1, Linear.SizeX / 64);
		const int32 StepY = FMath::Max(1, Linear.SizeY / 64);
		FLinearColor Sum = FLinearColor::Transparent;
		int32 Count = 0;
		const TArrayView64<const FLinearColor> Pixels = Linear.AsRGBA32F();
		for (int32 Y = 0; Y < Linear.SizeY; Y += StepY)
		{
			for (int32 X = 0; X < Linear.SizeX; X += StepX)
			{
				Sum += Pixels[static_cast<int64>(Y) * Linear.SizeX + X];
				++Count;
			}
		}
		return Count > 0 ? Sum / static_cast<float>(Count) : FLinearColor::Black;
	}
}

TOptional<FLinearColor> IronveilMapPhotos::MeanColor(const UTexture2D* Texture)
{
	FImage Image;
	if (!Texture || !Texture->Source.IsValid() || !const_cast<UTexture2D*>(Texture)->Source.GetMipImage(Image, 0))
	{
		return {};
	}
	FImage Linear;
	Image.CopyTo(Linear, ERawImageFormat::RGBA32F, EGammaSpace::Linear);
	return Average(Linear);
}

UTexture2D* IronveilMapPhotos::ImportFile(const FString& File, const TCHAR* SavedName, int32 MaxWidth, EUse Use, const FLinearColor* MatchMean)
{
	FImage Image;
	if (!FPaths::FileExists(File) || !FImageUtils::LoadImage(*File, Image) || Image.SizeX <= 0 || Image.SizeY <= 0)
	{
		UTexture2D* Saved = LoadSaved(SavedName);
		if (!Saved)
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("Photo %s: neither %s nor a saved copy is available; a generated texture stands in."), SavedName, *File);
		}
		return Saved;
	}
	if (Use == EUse::Normal)
	{
		// A picture file loads as sRGB, but a normal map's bytes are the slopes themselves: converted, a flat surface
		// would lean over to one side.
		Image.GammaSpace = EGammaSpace::Linear;
	}
	if (MatchMean && Use != EUse::Normal)
	{
		FImage Linear;
		Image.CopyTo(Linear, ERawImageFormat::RGBA32F, EGammaSpace::Linear);
		const FLinearColor Mean = Average(Linear);
		// Each channel scaled to its target, within reason: a photograph is never pushed more than four times either way.
		auto ScaleOf = [](float Target, float Have) { return FMath::Clamp(Target / FMath::Max(Have, 1e-4f), 0.25f, 4.f); };
		const FLinearColor Scale(ScaleOf(MatchMean->R, Mean.R), ScaleOf(MatchMean->G, Mean.G), ScaleOf(MatchMean->B, Mean.B), 1.f);
		for (FLinearColor& Pixel : Linear.AsRGBA32F())
		{
			Pixel = FLinearColor(FMath::Min(Pixel.R * Scale.R, 1.f), FMath::Min(Pixel.G * Scale.G, 1.f), FMath::Min(Pixel.B * Scale.B, 1.f), Pixel.A);
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Photo %s: average %s matched to %s."), SavedName, *Mean.ToString(), *MatchMean->ToString());
		Image = MoveTemp(Linear);
	}
	const int32 Width = FMath::Min(MaxWidth, Image.SizeX);
	const int32 Height = FMath::Max(1, FMath::RoundToInt(static_cast<double>(Image.SizeY) * Width / Image.SizeX));
	return SaveImage(Image, Width, Height, SavedName, Use);
}
