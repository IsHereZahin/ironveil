#include "Drop/IronveilLandingSpot.h"

#include "Drop/IronveilDropTuning.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace
{
	/** The ring's width: about what two people cover, and wider from high up, where that would be a dot. */
	constexpr float NearWidth = 260.f;
	constexpr float WidthPerHeight = 0.2f;
	/** It slides to where a turn moves the spot, rather than jumping there. */
	constexpr float SlideRate = 7.f;
	/** Beside a wall the ground is looked for this far down; along the flight, this far below the feet. */
	constexpr float SearchBesideWall = 6000.f;
	constexpr float SearchDown = 60000.f;
	/** It fades between these heights over the ground. */
	constexpr float FadeFrom = 600.f;
	constexpr float FadeTo = 300.f;
}

void FIronveilLandingSpot::Update(const AActor& Faller, float DeltaSeconds, const FVector& Feet, const FVector& Velocity, const FBox2D& Land)
{
	const UWorld* World = Faller.GetWorld();
	if (!World || Velocity.Z > -50.f)
	{
		Clear();
		return;
	}
	// Along the path to the ground it meets, then straight down there: the path ends on a slope sooner than under the feet.
	FCollisionQueryParams Query(SCENE_QUERY_STAT(LandingSpot), /*bTraceComplex*/ false, &Faller);
	FHitResult Hit;
	const FVector Along = Velocity * (SearchDown / -Velocity.Z);
	bool bGround = World->LineTraceSingleByChannel(Hit, Feet, Feet + Along, ECC_Visibility, Query);
	if (bGround && Hit.ImpactNormal.Z < 0.5f)
	{
		// A wall: they will slide down it.
		const FVector Beside = Hit.ImpactPoint + Hit.ImpactNormal * 60.f;
		bGround = World->LineTraceSingleByChannel(Hit, Beside + FVector(0.f, 0.f, 50.f), Beside - FVector(0.f, 0.f, SearchBesideWall), ECC_Visibility, Query);
	}
	// Past the land's edge there is nothing to come down on, and the wind takes them no further out than this.
	const FBox2D Reachable = Land.bIsValid ? Land.ExpandBy(-static_cast<double>(GetDefault<UIronveilDropTuning>()->BorderFadeTo)) : Land;
	const bool bPast = Land.bIsValid && !Reachable.IsInsideOrOn(FVector2D(bGround ? FVector(Hit.ImpactPoint) : Feet + Along));
	if (bPast)
	{
		const auto GroundUnder = [&](const FVector2D& Spot)
		{
			const FVector From(Reachable.GetClosestPointTo(Spot), Feet.Z);
			return World->LineTraceSingleByChannel(Hit, From, From - FVector(0.f, 0.f, SearchDown), ECC_Visibility, Query);
		};
		// The ground's height near by says how long they still fly, and so how far along the edge.
		bGround = GroundUnder(FVector2D(Feet));
		bGround = bGround && GroundUnder(FVector2D(Feet + Velocity * ((Feet.Z - Hit.ImpactPoint.Z) / -Velocity.Z)));
	}
	const float Height = bGround ? static_cast<float>(Feet.Z - Hit.ImpactPoint.Z) : 0.f;
	if (!bGround || Height <= FadeTo)
	{
		Clear();
		return;
	}
	const float Share = bPlaced ? FMath::Clamp(DeltaSeconds * SlideRate, 0.f, 1.f) : 1.f;
	Place = FMath::Lerp(Place, FVector(Hit.ImpactPoint), Share);
	Up = FMath::Lerp(Up, FVector(Hit.ImpactNormal), Share).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	bPlaced = true;
	bAtBorder = bPast;
	Width = FMath::Max(NearWidth, Height * WidthPerHeight);
	Strength = FMath::Clamp((Height - FadeTo) / (FadeFrom - FadeTo), 0.f, 1.f);
	Distance = static_cast<float>(FVector::Dist2D(Feet, Place));
}
