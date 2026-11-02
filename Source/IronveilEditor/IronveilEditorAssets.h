#pragma once

#include "CoreMinimal.h"

IRONVEILEDITOR_API DECLARE_LOG_CATEGORY_EXTERN(LogIronveilContent, Log, All);

/** Package helpers shared by the content commandlets: every generated asset is rebuilt from scratch on each run. */
namespace IronveilEditorAssets
{
	/**
	 * An empty package for a generated asset. The file an earlier run saved is deleted, so every run starts clean.
	 * Null when the package is already loaded (it cannot then be replaced in this run).
	 */
	UPackage* MakeFreshPackage(const FString& PackageName, const FString& Extension);

	/** Deletes the file an earlier run saved for this package, if any. */
	void DeleteSavedPackage(const FString& PackageName, const FString& Extension);

	/** Registers and saves a generated asset; worlds are saved as maps. */
	bool SaveAsset(UObject* Asset);
}
