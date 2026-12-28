#include "Drop/IronveilLandingSpot.h"

#include "Characters/IronveilCharacterMovementComponent.h"
#include "Drop/IronveilDropPhysics.h"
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
	/** The wing is full and the lines are drawn by then: the mark comes up between these ages of the canopy (seconds), not across its opening. */
	const FVector2f ShowsWithin(0.5f, 0.85f);
	/** So long the spot must lie at the land's edge, or off it again, until the mark says so (seconds): along the edge it went from one to the other with every sway. */
	constexpr float BorderSettles = 0.4f;
	/** In one step this long (seconds) the canopy has all the speed it wants. */
	constexpr float SettledAfter = 10.f;

	/** What the canopy's speed is coming to, on the way it flies now and with the stick and the button as they are held. */
	FVector FindSettledSpeed(const UIronveilCharacterMovementComponent& Movement, const FVector& Location, const FVector& Velocity, const FBox2D& Land)
	{
		const UIronveilCharacterMovementComponent::FDropState& Button = Movement.GetDropState();
		IronveilDropPhysics::FInput Input;
		Input.Location = Location;
		Input.Velocity = Velocity;
		Input.Stick = Movement.GetDropStick();
		Input.bDown = Button.bHeld && !Button.bSpent;
		const FVector Wanted = IronveilDropPhysics::StepCanopy(Input, IronveilDropPhysics::FBorder(), SettledAfter);
		// That step has turned all the way to the stick as well; the mark goes with the turn and does not run ahead of it.
		const double Heading = FMath::Atan2(Velocity.Y, Velocity.X);
		IronveilDropPhysics::FBorder Border;
		Border.Land = Land;
		return FVector(IronveilDropPhysics::KeepInside(Location, FVector2D(FMath::Cos(Heading), FMath::Sin(Heading)) * Wanted.Size2D(), Border), Wanted.Z);
	}
}

void FIronveilLandingSpot::Update(const AActor& Faller, float DeltaSeconds, const FVector& Feet, const FVector& Velocity, const FBox2D& Land)
{
	const UWorld* World = Faller.GetWorld();
	if (!World || Velocity.Z > -50.f)
	{
		Clear();
		return;
	}
	// The speed of the moment tells the truth only once the canopy flies steadily: while it opens, the body still falls and
	// has hardly set out, and the mark ran from under the feet to where it belongs in a second and a half. The speed eases
	// to what the canopy wants at a known rate, so its whole way is that speed from a place a little further on.
	const UIronveilCharacterMovementComponent* Movement = Faller.FindComponentByClass<UIronveilCharacterMovementComponent>();
	const FVector Settled = Movement ? FindSettledSpeed(*Movement, Faller.GetActorLocation(), Velocity, Land) : Velocity;
	const FVector From = Feet + (Velocity - Settled) / GetDefault<UIronveilDropTuning>()->CanopyRate;
	// Along the path to the ground it meets, then straight down there: the path ends on a slope sooner than under the feet.
	FCollisionQueryParams Query(SCENE_QUERY_STAT(LandingSpot), /*bTraceComplex*/ false, &Faller);
	FHitResult Hit;
	const FVector Along = Settled * (SearchDown / -Settled.Z);
	bool bGround = World->LineTraceSingleByChannel(Hit, From, From + Along, ECC_Visibility, Query);
	if (bGround && Hit.ImpactNormal.Z < 0.5f)
	{
		// A wall: they will slide down it.
		const FVector Beside = Hit.ImpactPoint + Hit.ImpactNormal * 60.f;
		bGround = World->LineTraceSingleByChannel(Hit, Beside + FVector(0.f, 0.f, 50.f), Beside - FVector(0.f, 0.f, SearchBesideWall), ECC_Visibility, Query);
	}
	// Past the land's edge there is nothing to come down on, and the wind takes them no further out than this.
	const FBox2D Reachable = Land.bIsValid ? Land.ExpandBy(-static_cast<double>(GetDefault<UIronveilDropTuning>()->BorderFadeTo)) : Land;
	const bool bPast = Land.bIsValid && !Reachable.IsInsideOrOn(FVector2D(bGround ? FVector(Hit.ImpactPoint) : From + Along));
	if (bPast)
	{
		const auto GroundUnder = [&](const FVector2D& Spot)
		{
			const FVector Over(Reachable.GetClosestPointTo(Spot), Feet.Z);
			return World->LineTraceSingleByChannel(Hit, Over, Over - FVector(0.f, 0.f, SearchDown), ECC_Visibility, Query);
		};
		// The ground's height near by says how long they still fly, and so how far along the edge.
		bGround = GroundUnder(FVector2D(Feet));
		bGround = bGround && GroundUnder(FVector2D(From + Settled * ((From.Z - Hit.ImpactPoint.Z) / -Settled.Z)));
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
	BorderFor = bPast != bAtBorder ? BorderFor + DeltaSeconds : 0.f;
	if (!bPlaced || BorderFor >= BorderSettles)
	{
		bAtBorder = bPast;
		BorderFor = 0.f;
	}
	bPlaced = true;
	Age += DeltaSeconds;
	Width = FMath::Max(NearWidth, Height * WidthPerHeight);
	Strength = FMath::Clamp((Height - FadeTo) / (FadeFrom - FadeTo), 0.f, 1.f) * FMath::SmoothStep(ShowsWithin.X, ShowsWithin.Y, Age);
	Distance = static_cast<float>(FVector::Dist2D(Feet, Place));
}
