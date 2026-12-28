#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Info.h"
#include "IronveilMapInfo.generated.h"

class UTexture2D;

/** A named place on the map: shown on the full map, and its name when the player enters it. */
USTRUCT()
struct FIronveilMapPlace
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Map")
	FText Name;

	/** The place's middle, in world space (cm). */
	UPROPERTY(EditAnywhere, Category = "Map")
	FVector2D Location = FVector2D::ZeroVector;

	/** Roughly how far the place reaches from its middle (cm), for knowing when the player is in it. */
	UPROPERTY(EditAnywhere, Category = "Map")
	float Radius = 10000.f;

	/** A major place's name is shown larger. */
	UPROPERTY(EditAnywhere, Category = "Map")
	bool bMajor = true;

	/**
	 * The ground the place's buildings cover (world cm), so the full map can set its label beside them rather than on
	 * top. A zero box means unknown; the full map then assumes a box of 0.3 x Radius around the middle.
	 */
	UPROPERTY(EditAnywhere, Category = "Map")
	FBox2D Footprint = FBox2D(ForceInit);
};

/**
 * A way a player must be able to walk: up a building's stairs to its roof, through an entrance, across a bridge, out
 * of a river. Development builds walk every one, both ways, with `ironveil.WalkRoutes`.
 */
USTRUCT()
struct FIronveilWalkRoute
{
	GENERATED_BODY()

	/** What it checks, as the walk log reports it ("Townhouse (812, 640): stairs to floor 3"). */
	UPROPERTY(VisibleAnywhere, Category = "Checks")
	FString Name;

	/** Points on the floor (world cm), walked in a straight line from each to the next. */
	UPROPERTY(VisibleAnywhere, Category = "Checks")
	TArray<FVector> Points;
};

/**
 * What the HUD needs to draw a large map (the minimap, the compass's places and the full map) and what movement needs
 * to know about its water. Placed once in a map by the commandlet that generates it (IronveilMap for the Bengal
 * Delta); maps without one have no minimap and no water.
 */
UCLASS(NotBlueprintable)
class IRONVEIL_API AIronveilMapInfo : public AInfo
{
	GENERATED_BODY()

public:
	/** The map's info actor, if it has one. */
	static const AIronveilMapInfo* Find(const UWorld* World);

	/** The top-down picture of the whole map, north (+X) up and east (+Y) right. */
	UPROPERTY(EditAnywhere, Category = "Map")
	TObjectPtr<UTexture2D> MapTexture;

	/** The world area the picture covers: its south-west corner (smallest X and Y) and its size, in cm. */
	UPROPERTY(EditAnywhere, Category = "Map")
	FVector2D WorldMin = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Map")
	float WorldSize = 200000.f;

	/** The land players can reach (world cm), where it is not the picture's own square: nobody flies, lands or walks beyond it. */
	UPROPERTY(EditAnywhere, Category = "Map")
	FBox2D PlayBox = FBox2D(ForceInit);

	FBox2D GetPlayBox() const { return PlayBox.bIsValid ? PlayBox : FBox2D(WorldMin, WorldMin + FVector2D(WorldSize)); }

	/** The country round the map, seen from the same height about the same middle, WideScale times as wide; null without one. */
	UPROPERTY(EditAnywhere, Category = "Map")
	TObjectPtr<UTexture2D> WideMapTexture;

	UPROPERTY(EditAnywhere, Category = "Map", meta = (ClampMin = "1"))
	float WideScale = 1.f;

	UPROPERTY(EditAnywhere, Category = "Map")
	FText MapName;

	UPROPERTY(EditAnywhere, Category = "Map")
	TArray<FIronveilMapPlace> Places;

	/** The map's rivers and sea lie at WaterHeight; everywhere under it is wading water. */
	UPROPERTY(EditAnywhere, Category = "Water")
	bool bHasWater = false;

	UPROPERTY(EditAnywhere, Category = "Water", meta = (EditCondition = "bHasWater"))
	float WaterHeight = 0.f;

	/** Every staircase, entrance, bridge and bank the map generator laid out, for the walking check. */
	UPROPERTY(VisibleAnywhere, Category = "Checks")
	TArray<FIronveilWalkRoute> WalkRoutes;

	/** Where a world location falls on the picture, 0..1 across (U east, V south), unclamped. */
	FVector2D WorldToMapUV(const FVector& WorldLocation) const;

	/** The place the location is in (the nearest whose radius covers it), or null. */
	const FIronveilMapPlace* FindPlaceAt(const FVector& WorldLocation) const;
};
