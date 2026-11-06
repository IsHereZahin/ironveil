#pragma once

#include "CoreMinimal.h"

class UTexture2D;

/**
 * Photographic textures for the Bengal Delta (grass, moss, gravel, rock, brick, concrete, rust, wood), taken from Epic's
 * Starter Content: the engine sample is mounted read-only, each texture is read, scaled down (the map needs no 2K
 * photos, and phones download less) and saved under ArtRoot/Photo. Without the sample on this machine the copies
 * already saved there are used, so the map can be generated anywhere the project is.
 */
namespace IronveilMapPhotos
{
	/** Mounts the Starter Content whose Content folder is given; false (and no photos imported afresh) when it is not there. */
	bool Mount(const FString& StarterContentFolder);
	void Unmount();

	/**
	 * StarterContent/Textures/SourceName, at most MaxSize square, saved as ArtRoot/Photo/SavedName; or the saved copy
	 * when the sample is not mounted. Null when neither exists (the caller falls back to a generated texture).
	 */
	UTexture2D* Import(const TCHAR* SourceName, const TCHAR* SavedName, int32 MaxSize, bool bNormalMap);
}
