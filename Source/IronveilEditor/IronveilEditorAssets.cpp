#include "IronveilEditorAssets.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

DEFINE_LOG_CATEGORY(LogIronveilContent);

namespace IronveilEditorAssets
{
	void DeleteSavedPackage(const FString& PackageName, const FString& Extension)
	{
		const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, Extension);
		if (IFileManager::Get().FileExists(*Filename))
		{
			IFileManager::Get().Delete(*Filename, /*RequireExists*/ false, /*EvenReadOnly*/ true);
		}
	}

	UPackage* MakeFreshPackage(const FString& PackageName, const FString& Extension)
	{
		if (FindPackage(nullptr, *PackageName))
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s is already loaded, so it cannot be regenerated in this run."), *PackageName);
			return nullptr;
		}
		DeleteSavedPackage(PackageName, Extension);
		return CreatePackage(*PackageName);
	}

	bool SaveAsset(UObject* Asset)
	{
		if (!Asset)
		{
			return false;
		}
		UPackage* Package = Asset->GetOutermost();
		FAssetRegistryModule::AssetCreated(Asset);
		Package->MarkPackageDirty();

		const FString& Extension = Asset->IsA<UWorld>() ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension();
		const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), Extension);
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		const bool bSaved = UPackage::SavePackage(Package, Asset, *Filename, SaveArgs);
		UE_LOG(LogIronveilContent, Display, TEXT("%s %s"), bSaved ? TEXT("Saved") : TEXT("FAILED to save"), *Package->GetName());
		return bSaved;
	}
}
