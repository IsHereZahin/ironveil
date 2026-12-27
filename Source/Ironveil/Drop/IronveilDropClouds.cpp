#include "Drop/IronveilDropClouds.h"

#include "Core/IronveilPlaceholderArt.h"
#include "Drop/IronveilDropPhysics.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "UObject/SoftObjectPath.h"

namespace
{
	/**
	 * The layer's middle and how far its heaps stand from it, in shares of the plane's height. The plane flies clear over it,
	 * and all of it is over the height the canopy may be opened from: under a canopy the land must lie open.
	 */
	constexpr float CloudLayer = 0.88f;
	constexpr float CloudSpread = 0.045f;
	/** No heap is seen from farther off (cm; the material fades them out before it). */
	constexpr float CloudSeenFrom = 20500.f;
	/** The mesh is one block of cloud 420 m wide; its material lays it round the eye wherever that is on the map. */
	constexpr float CloudReach = 60.f;

	/**
	 * One heap to the left and one to the right of where the body will be this many seconds from now, half its own width
	 * aside (cm): its edge goes past the player, who stays in sight.
	 */
	struct FCloudInTheWay
	{
		float Seconds;
		float Right;
	};
	constexpr FCloudInTheWay CloudsInTheWay[] = { { 0.95f, -1200.f }, { 1.45f, 1400.f } };
	constexpr float CloudFallStep = 0.05f;
	/** Their time while nobody has jumped: it never comes. */
	constexpr float CloudsNotYet = 1.e9f;
}

UIronveilDropClouds::UIronveilDropClouds()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetMobility(EComponentMobility::Movable);
	SetCastShadow(false);
	SetReceivesDecals(false);
	BoundsScale = CloudReach;
}

void UIronveilDropClouds::Hang(const FVector& Plane, float PlaneHeight)
{
	SetStaticMesh(Cast<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Items/Models/SM_Drop_Puffs.SM_Drop_Puffs")).TryLoad()));
	IronveilPlaceholderArt::MakeCosmetic(this);
	SetWorldLocation(FVector(Plane.X, Plane.Y, Plane.Z - PlaneHeight * (1.f - CloudLayer)));
	SetCustomPrimitiveDataFloat(static_cast<int32>(EData::Spread), PlaneHeight * CloudSpread);
	SetCustomPrimitiveDataFloat(static_cast<int32>(EData::Since), CloudsNotYet);
}

void UIronveilDropClouds::ShowFrom(double Eye)
{
	SetVisibility(Eye > GetComponentLocation().Z - CloudSeenFrom);
}

void UIronveilDropClouds::StandInTheWay(const FVector& Body, const FVector& Velocity, const FVector2D& Stick, const FVector& Right)
{
	IronveilDropPhysics::FInput Fall;
	Fall.Location = Body;
	Fall.Velocity = Velocity;
	Fall.Stick = Stick;
	int32 Data = static_cast<int32>(EData::First);
	float Seconds = 0.f;
	for (const FCloudInTheWay& Heap : CloudsInTheWay)
	{
		for (; Seconds < Heap.Seconds; Seconds += CloudFallStep)
		{
			Fall.Velocity = IronveilDropPhysics::StepFreeFall(Fall, IronveilDropPhysics::FBorder(), CloudFallStep);
			Fall.Location += Fall.Velocity * CloudFallStep;
		}
		SetCustomPrimitiveDataVector3(Data, Fall.Location + Right * Heap.Right - GetComponentLocation());
		Data += 3;
	}
	SetCustomPrimitiveDataFloat(static_cast<int32>(EData::Since), static_cast<float>(GetWorld()->GetTimeSeconds()));
}
