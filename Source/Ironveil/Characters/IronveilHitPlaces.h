#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "IronveilHitPlaces.generated.h"

/**
 * Where the middle of the drawn skull is in one stance that moves any way under the view. This and every place below: from
 * the body's own middle on the ground, how far ahead of it, to its right and up (cm), before the body turns and leans.
 */
USTRUCT()
struct FIronveilHitMoves
{
	GENERATED_BODY()

	static constexpr int32 WayCount = 8;

	/** Keeping still, by the view's pitch: evenly from straight down to straight up. One alone where the back does not follow the view. */
	UPROPERTY(VisibleAnywhere, Category = "Hits")
	TArray<FVector3f> Look;

	/** The speeds it moves at (cm/s), slowest first. */
	UPROPERTY(VisibleAnywhere, Category = "Hits")
	TArray<float> Speeds;

	/** How far that takes the skull from where it keeps still: at each speed eight ways, from ahead round by the right. */
	UPROPERTY(VisibleAnywhere, Category = "Hits")
	TArray<FVector3f> Ways;

	/** Pitch: up. Direction: to the right of ahead. Both in degrees. */
	FVector3f At(float Pitch, float Speed, float Direction) const;
};

/** The same along a clip that begins and ends. */
USTRUCT()
struct FIronveilHitPath
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Hits")
	float Seconds = 0.f;

	/** Evenly from the clip's beginning to its end. */
	UPROPERTY(VisibleAnywhere, Category = "Hits")
	TArray<FVector3f> Skull;

	/** With a weapon held up level over the clip's legs, where that can be. */
	UPROPERTY(VisibleAnywhere, Category = "Hits")
	TArray<FVector3f> HeldUp;

	/** The trunk's two ends, where the clip takes it off the upright. */
	UPROPERTY(VisibleAnywhere, Category = "Hits")
	TArray<FVector3f> Neck;

	UPROPERTY(VisibleAnywhere, Category = "Hits")
	TArray<FVector3f> Hips;

	/** Where one of the four is at Time (seconds). */
	FVector3f At(const TArray<FVector3f>& Places, float Time) const;
};

/** One hold style: a weapon at the shoulder takes the head to it, a pistol less so, free hands not at all. */
USTRUCT()
struct FIronveilHitStyle
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Hits")
	FName Name;

	/** Facing the view: the weapon held up on straight legs and on bent ones, lying behind it, and crawling with it low. */
	UPROPERTY(VisibleAnywhere, Category = "Hits")
	FIronveilHitMoves Standing;

	UPROPERTY(VisibleAnywhere, Category = "Hits")
	FIronveilHitMoves Crouched;

	UPROPERTY(VisibleAnywhere, Category = "Hits")
	FIronveilHitMoves Lying;

	UPROPERTY(VisibleAnywhere, Category = "Hits")
	FIronveilHitMoves CrawlingLow;

	/** Standing with nobody to fight. */
	UPROPERTY(VisibleAnywhere, Category = "Hits")
	FVector3f Ready = FVector3f::ZeroVector;

	/** Running where it faces: by speed (cm/s, slowest first), and the same on the most deeply bent knees. The middle of what the head does in a stride. */
	UPROPERTY(VisibleAnywhere, Category = "Hits")
	TArray<float> RunSpeeds;

	UPROPERTY(VisibleAnywhere, Category = "Hits")
	TArray<FVector3f> Run;

	UPROPERTY(VisibleAnywhere, Category = "Hits")
	TArray<FVector3f> RunLow;

	/** The leap and the fall out of it: the middle of the two feet's. */
	UPROPERTY(VisibleAnywhere, Category = "Hits")
	FIronveilHitPath Settle;

	UPROPERTY(VisibleAnywhere, Category = "Hits")
	FIronveilHitPath Air;

	UPROPERTY(VisibleAnywhere, Category = "Hits")
	FIronveilHitPath Leap;

	UPROPERTY(VisibleAnywhere, Category = "Hits")
	FIronveilHitPath Fall;

	UPROPERTY(VisibleAnywhere, Category = "Hits")
	FIronveilHitPath LeapFall;

	UPROPERTY(VisibleAnywhere, Category = "Hits")
	FIronveilHitPath Vault;

	UPROPERTY(VisibleAnywhere, Category = "Hits")
	FIronveilHitPath LieDown;

	UPROPERTY(VisibleAnywhere, Category = "Hits")
	FIronveilHitPath GetUp;

	/** Knees: from 0, running, to 1, bent as deep as they go. */
	FVector3f RunAt(float Speed, float Knees) const;
};

/**
 * What the shapes that shots hit are placed by: where the body's clips take its head, measured from the clips themselves
 * by the IronveilContent commandlet whenever it makes them, so that a new pose never leaves a shape behind. The server has
 * no clips and poses no body; it has these numbers, as every other machine does (FIronveilHitPose).
 */
UCLASS()
class IRONVEIL_API UIronveilHitPlaces : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Where IronveilContent puts it, beside the clips. */
	static const TCHAR* const PackageName;

	/** The one there is, or null, with an error in the log, before IronveilContent has made it. */
	static const UIronveilHitPlaces* Load();

	/** The style of that name; a stranger has free hands, which are the last. Null only in an empty asset. */
	const FIronveilHitStyle* FindStyle(FName Name) const;

	/** The middle of the drawn head in its bone's own space. */
	UPROPERTY(VisibleAnywhere, Category = "Hits")
	FVector3f SkullOnHead = FVector3f::ZeroVector;

	UPROPERTY(VisibleAnywhere, Category = "Hits")
	TArray<FIronveilHitStyle> Styles;
};
