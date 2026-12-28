#include "Characters/ContactShade.h"

#include "Characters/IronveilCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Character.h"
#include "UObject/SoftObjectPath.h"

namespace
{
	/** Farther off than this nobody sees it (cm). */
	constexpr float SeenWithin = 4500.f;
	/** Over the floor, so that the two never fight. */
	constexpr double Lift = 1.5;

	/** What lies over each spot: a bone, how high it is when it touches the ground, how high it has no more effect, and how dark it is at most. */
	struct FSpot
	{
		const TCHAR* Bone;
		double Rests;
		double Fades;
		float Darkest;
	};
	const FSpot Spots[UContactShadeComponent::SpotCount] = {
		{ TEXT("foot_l"), 11.0, 32.0, 0.85f },
		{ TEXT("foot_r"), 11.0, 32.0, 0.85f },
		{ TEXT("pelvis"), 14.0, 160.0, 0.55f },
		{ TEXT("spine_04"), 14.0, 90.0, 0.55f }
	};
	/** From the ankle to the middle of the sole. */
	constexpr double SoleAhead = 6.0;
	constexpr int32 FootSpots = 2;
	/** The hold's lamps are right over them: there the trunk keeps this much more of the light off the floor than under the sky, or its dark pattern swallows the shade. */
	constexpr float TrunkAboard = 1.5f;
}

UContactShadeComponent::UContactShadeComponent()
{
	IronveilPlaceholderArt::MakeCosmetic(this);
	SetCastShadow(false);
	SetCullDistance(SeenWithin);
	SetUsingAbsoluteLocation(true);
	SetUsingAbsoluteRotation(true);
	SetUsingAbsoluteScale(true);
	PrimaryComponentTick.bCanEverTick = true;
	// The pose of this frame is done by then.
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void UContactShadeComponent::LieUnder(USkeletalMeshComponent* InBody)
{
	Body = InBody;
	SetStaticMesh(Cast<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Characters/Rigger/SM_ContactShade.SM_ContactShade")).TryLoad()));
}

bool UContactShadeComponent::IsAboard() const
{
	const ACharacter* const Wearer = Cast<ACharacter>(GetOwner());
	const UIronveilCharacterMovementComponent* const Led = Wearer ? Cast<UIronveilCharacterMovementComponent>(Wearer->GetCharacterMovement()) : nullptr;
	return Led && Led->GetDropStage() == EIronveilDropStage::Boarding && Led->GetBoardingPose().bAboard;
}

bool UContactShadeComponent::FindFloor(FVector& OutPoint, FVector& OutNormal) const
{
	const ACharacter* const Wearer = Cast<ACharacter>(GetOwner());
	if (!Wearer)
	{
		// A figure on show stands on its own floor.
		OutPoint = Body->GetComponentLocation();
		OutNormal = FVector::UpVector;
		return true;
	}
	const UIronveilCharacterMovementComponent* const Led = Cast<UIronveilCharacterMovementComponent>(Wearer->GetCharacterMovement());
	if (Led && Led->GetDropStage() == EIronveilDropStage::Boarding)
	{
		const FIronveilBoarderPose& Pose = Led->GetBoardingPose();
		if (Pose.Feet.IsZero())
		{
			// Sent on their way, but not yet moved along it: as in the picture before.
			OutNormal = GetUpVector();
			OutPoint = GetComponentLocation() - OutNormal * Lift;
			return IsVisible();
		}
		// Under the body itself, which may still be on its way to its way.
		OutPoint = FVector(FVector2D(Wearer->GetActorLocation()), Pose.Feet.Z);
		OutNormal = Pose.FloorUp;
		return !Pose.bInAir;
	}
	const UCharacterMovementComponent* const Movement = Wearer->GetCharacterMovement();
	if (!Movement->IsMovingOnGround() || Body->IsAnySimulatingPhysics())
	{
		return false;
	}
	const FFindFloorResult& Floor = Movement->CurrentFloor;
	const bool bKnown = Floor.IsWalkableFloor();
	OutPoint = Wearer->GetActorLocation() - FVector(0.0, 0.0, Wearer->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + (bKnown ? Floor.GetDistanceToFloor() : 0.f));
	OutNormal = bKnown ? FVector(Floor.HitResult.ImpactNormal) : FVector::UpVector;
	return true;
}

void UContactShadeComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	FVector Floor;
	FVector Normal;
	const bool bLies = Body && Body->IsVisible() && Body->WasRecentlyRendered(0.3f) && FindFloor(Floor, Normal);
	SetVisibility(bLies);
	if (!bLies)
	{
		return;
	}
	// The body faces along its component's y; the square's x goes that way, so that the spots of the feet lie along the soles.
	const FVector Ahead = Body->GetComponentQuat().GetRightVector();
	const FQuat Turn = FRotationMatrix::MakeFromZX(Normal, Ahead).ToQuat();
	const float OfTrunk = IsAboard() ? TrunkAboard : 1.f;
	const FTransform Square(Turn, Floor + Normal * Lift);
	SetWorldLocationAndRotation(Square.GetLocation(), Turn);
	for (int32 Index = 0; Index < SpotCount; ++Index)
	{
		const FSpot& Spot = Spots[Index];
		FVector Place = Square.InverseTransformPositionNoScale(Body->GetSocketLocation(Spot.Bone));
		if (Index < FootSpots)
		{
			Place.X += SoleAhead;
		}
		const float Near = 1.f - static_cast<float>(FMath::Clamp((Place.Z + Lift - Spot.Rests) / (Spot.Fades - Spot.Rests), 0.0, 1.0));
		SetCustomPrimitiveDataFloat(Index * FloatsASpot, static_cast<float>(Place.X / HalfSize));
		SetCustomPrimitiveDataFloat(Index * FloatsASpot + 1, static_cast<float>(Place.Y / HalfSize));
		SetCustomPrimitiveDataFloat(Index * FloatsASpot + 2, Spot.Darkest * Near * (Index < FootSpots ? 1.f : OfTrunk));
	}
}
