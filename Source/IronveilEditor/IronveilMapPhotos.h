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

	/** What an image file is for, which sets how it is stored and sampled. */
	enum class EUse : uint8
	{
		/** A surface's colour (sRGB, tiling). */
		Color,
		/** A surface's normal map (linear, tiling; DirectX's convention, as the engine's). */
		Normal,
		/** A sky panorama (sRGB, its alpha kept, wrapping round the horizon but not over the zenith or under the horizon). */
		Sky,
		/** A full-screen picture (sRGB, one size: drawn at about its own size, so no mips and never streamed in late). */
		Screen,
	};

	/**
	 * An image file on this machine (CC0 photographs kept under Local\Sources, which is not in the repository), at most
	 * MaxWidth wide with its proportions kept, saved as ArtRoot/Photo/SavedName; or the saved copy when the file is not
	 * here. Null when neither exists (the caller falls back to a generated texture). With MatchMean, a colour's channels
	 * are scaled so its average (linear) is MatchMean: a photograph taking over from another texture keeps the colour
	 * every look's tint was set against, and brings only its detail.
	 */
	UTexture2D* ImportFile(const FString& File, const TCHAR* SavedName, int32 MaxWidth, EUse Use, const FLinearColor* MatchMean = nullptr);

	/** A texture's average colour (linear, from its source); unset when it has no source to read. */
	TOptional<FLinearColor> MeanColor(const UTexture2D* Texture);
}
