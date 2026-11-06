#include "IronveilMapPhotos.h"

#include "Engine/Texture2D.h"
#include "ImageCore.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

namespace
{
	const TCHAR* StarterMountRoot = TEXT("/IronveilStarterContent/");
	FString MountedFolder;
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
	const FString SavedPackage = IronveilMapArt::ArtRoot / TEXT("Photo") / SavedName;
	UTexture2D* Source = MountedFolder.IsEmpty()
		? nullptr
		: LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("%sStarterContent/Textures/%s.%s"), StarterMountRoot, SourceName, SourceName));
	FImage Image;
	if (!Source || !Source->Source.IsValid() || !Source->Source.GetMipImage(Image, 0))
	{
		UTexture2D* Saved = LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("%s.%s"), *SavedPackage, SavedName));
		if (!Saved)
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("Photo %s: neither the Starter Content nor a saved copy is available; a generated texture stands in."), SourceName);
		}
		return Saved;
	}

	const int32 Size = FMath::Min(MaxSize, FMath::Max(Image.SizeX, Image.SizeY));
	FImage Resized;
	Image.ResizeTo(Resized, Size, Size, ERawImageFormat::BGRA8, bNormalMap ? EGammaSpace::Linear : EGammaSpace::sRGB);

	UPackage* Package = IronveilEditorAssets::MakeFreshPackage(SavedPackage, FPackageName::GetAssetPackageExtension());
	if (!Package)
	{
		return nullptr;
	}
	UTexture2D* Texture = NewObject<UTexture2D>(Package, SavedName, RF_Public | RF_Standalone);
	Texture->PreEditChange(nullptr);
	Texture->Source.Init(Size, Size, 1, 1, TSF_BGRA8, Resized.RawData.GetData());
	Texture->SRGB = !bNormalMap;
	Texture->CompressionSettings = bNormalMap ? TC_Normalmap : TC_Default;
	Texture->LODGroup = bNormalMap ? TEXTUREGROUP_WorldNormalMap : TEXTUREGROUP_World;
	Texture->AddressX = TA_Wrap;
	Texture->AddressY = TA_Wrap;
	Texture->PostEditChange();
	return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
}
