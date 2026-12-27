#include "Drop/IronveilPackComponent.h"

#include "AnimationRuntime.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "UObject/SoftObjectPath.h"

namespace
{
	/** Past this it is a speck on a speck (cm). */
	constexpr float SeenFrom = 15000.f;
	/** The container goes with this bone. */
	const FName PackBone = TEXT("spine_04");

	/**
	 * Shrugged off: thrown back from the shoulders, a little aside and up, over what is left to it of the body's own way (cm/s).
	 * It comes down a good metre behind the feet: slower, it slid down the legs and lay under the boots.
	 */
	constexpr float ShrugBack = 270.f;
	constexpr float ShrugAside = 60.f;
	constexpr float ShrugUp = 60.f;
	constexpr float KeepsSpeed = 0.45f;
	constexpr float PackGravity = 980.f;
	/** It tips over on to its back by the time it is down; lying, its middle is this far over the ground (degrees, cm). */
	constexpr float TipsSeconds = 0.45f;
	constexpr float TipsDegrees = 84.f;
	constexpr float LiesOver = 13.f;
	/** Empty, it is only this deep from front to back: at its full depth the harness stood round a body that is not there. */
	constexpr float FlatDepth = 0.5f;
	/** The ground is looked for this far down (cm). */
	constexpr float DropsAtMost = 500.f;
	/** So long it goes on the way it was thrown, about as long as it falls; before a wall it stops this far off (cm). */
	constexpr float FliesSeconds = 0.5f;
	constexpr float OffWalls = 25.f;
	/** Looked at it stays so long, and then takes so long to sink so far into the grass (seconds, cm). */
	constexpr float LiesSeconds = 5.f;
	constexpr float SinksSeconds = 0.8f;
	constexpr float SinksDeep = 22.f;

	USkeletalMesh* Model(const TCHAR* Name)
	{
		return Cast<USkeletalMesh>(FSoftObjectPath(FString::Printf(TEXT("/Game/Characters/Rigger/%s.%s"), Name, Name)).TryLoad());
	}
}

UIronveilPackComponent::UIronveilPackComponent()
{
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCanEverAffectNavigation(false);
	PrimaryComponentTick.bStartWithTickEnabled = false;
	bUseBoundsFromLeaderPoseComponent = false;
	LDMaxDrawDistance = SeenFrom;
	SetVisibility(false);
}

void UIronveilPackComponent::Wear(USkeletalMeshComponent& Body, bool bCanopyOut)
{
	if (!Closed)
	{
		Closed = Model(TEXT("SKM_Rigger_Pack"));
		Opened = Model(TEXT("SKM_Rigger_PackOpen"));
	}
	USkeletalMesh* const Wanted = bCanopyOut ? Opened : Closed;
	if (GetSkeletalMeshAsset() != Wanted)
	{
		SetSkeletalMeshAsset(Wanted);
	}
	if (GetAttachParent() != &Body)
	{
		// It may still lie where it was dropped.
		SetRelativeTransform(FTransform::Identity);
		AttachToComponent(&Body, FAttachmentTransformRules::KeepRelativeTransform);
	}
	if (LeaderPoseComponent.Get() != &Body)
	{
		SetLeaderPoseComponent(&Body);
	}
	SetComponentTickEnabled(false);
	Phase = EPhase::Worn;
	SetVisibility(true);
}

void UIronveilPackComponent::PutAway()
{
	Phase = EPhase::Away;
	SetVisibility(false);
	SetComponentTickEnabled(false);
	SetLeaderPoseComponent(nullptr);
}

void UIronveilPackComponent::SlipOff(const USkeletalMeshComponent& Body, const FVector& Velocity)
{
	const USkeletalMesh* const Mesh = GetSkeletalMeshAsset();
	const int32 Bone = Mesh ? Mesh->GetRefSkeleton().FindBoneIndex(PackBone) : INDEX_NONE;
	const FTransform Now = Body.GetSocketTransform(PackBone);
	Middle = Now.GetLocation();
	// The body's mesh looks along its own Y.
	const FVector Ahead = Body.GetRightVector().GetSafeNormal2D();
	Speed = Velocity * KeepsSpeed - Ahead * ShrugBack + FVector::CrossProduct(FVector::UpVector, Ahead) * ShrugAside + FVector(0.0, 0.0, ShrugUp);
	if (Bone == INDEX_NONE || !IsVisible() || !FindLandingPlace())
	{
		PutAway();
		return;
	}
	// From here on it is a thing of its own, in the shape it was made in, held where the back has it.
	const FTransform Rest = FAnimationRuntime::GetComponentSpaceTransformRefPose(Mesh->GetRefSkeleton(), Bone);
	MiddleAtRest = Rest.GetLocation();
	Released = Now.GetRotation() * Rest.GetRotation().Inverse();
	Flat = Flat * FQuat(FVector::CrossProduct(Ahead, FVector::UpVector), FMath::DegreesToRadians(TipsDegrees)) * Body.GetComponentQuat();

	DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
	SetLeaderPoseComponent(nullptr);
	InitAnim(/*bForceReinit*/ false);
	Phase = EPhase::Falling;
	Age = 0.f;
	Place(0.f, 0.f);
	SetComponentTickEnabled(true);
}

bool UIronveilPackComponent::FindLandingPlace()
{
	const UWorld& World = *GetWorld();
	const FCollisionObjectQueryParams Solid(ECC_WorldStatic);
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(PackGround), /*bTraceComplex*/ false);
	FVector Way = FVector(Speed.X, Speed.Y, 0.0) * FliesSeconds;
	FHitResult Hit;
	if (World.LineTraceSingleByObjectType(Hit, Middle, Middle + Way, Solid, Params))
	{
		const double Free = FMath::Max(Hit.Distance - OffWalls, 0.0) / FMath::Max(Way.Size(), 1.0);
		Way *= Free;
		Speed *= FVector(Free, Free, 1.0);
	}
	if (!World.LineTraceSingleByObjectType(Hit, Middle + Way, Middle + Way - FVector(0.0, 0.0, DropsAtMost), Solid, Params))
	{
		return false;
	}
	GroundZ = Hit.ImpactPoint.Z;
	Flat = FQuat::FindBetweenNormals(FVector::UpVector, Hit.ImpactNormal);
	return true;
}

void UIronveilPackComponent::Place(float Share, float Sunk)
{
	const FQuat Turn = FQuat::Slerp(Released, Flat, Share);
	const FVector Scale(1.0, FMath::Lerp(1.f, FlatDepth, Share), 1.0);
	const FVector At = Middle - FVector(0.0, 0.0, Sunk);
	SetWorldTransform(FTransform(Turn, At - Turn.RotateVector(MiddleAtRest * Scale), Scale));
}

void UIronveilPackComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	Age += DeltaTime;
	if (Phase == EPhase::Falling)
	{
		Speed.Z -= PackGravity * DeltaTime;
		if (Age > FliesSeconds)
		{
			Speed.X = 0.0;
			Speed.Y = 0.0;
		}
		Middle += Speed * DeltaTime;
		const double Floor = GroundZ + LiesOver;
		Middle.Z = FMath::Max(Middle.Z, Floor);
		const float Share = FMath::Min(Age / TipsSeconds, 1.f);
		Place(FMath::SmoothStep(0.f, 1.f, Share), 0.f);
		if (Share >= 1.f && Middle.Z <= Floor)
		{
			Phase = EPhase::Lying;
			Age = 0.f;
		}
	}
	else if (Phase == EPhase::Lying)
	{
		const float Sinking = (Age - LiesSeconds) / SinksSeconds;
		if (Sinking >= 1.f || !WasRecentlyRendered())
		{
			PutAway();
		}
		else if (Sinking > 0.f)
		{
			Place(1.f, SinksDeep * FMath::SmoothStep(0.f, 1.f, Sinking));
		}
	}
}
