#include "Drop/IronveilCanopyComponent.h"

#include "Camera/PlayerCameraManager.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Player/IronveilPlayerState.h"
#include "UObject/SoftObjectPath.h"

namespace
{
	/** From the middle of the capsule to the shoulders the risers hang on. */
	const FVector ShoulderHeight(0.f, 0.f, 46.f);

	/** The bag goes up on its lines, then the cells fill from the middle out, and the wing takes one breath. */
	constexpr float LinesSeconds = 0.2f;
	constexpr float FillSeconds = 0.6f;
	constexpr float BreathSeconds = 0.35f;
	constexpr float Breath = 0.08f;
	constexpr float PackedLength = 0.3f;
	/** What the cloth's material reads (IronveilItemModels, M_DropCloth). */
	constexpr int32 PackedData = 0;
	constexpr int32 LiveryData = 1;
	constexpr int32 EnemyLiveries = 3;

	/** Let go, it goes over, lies, and flattens away. */
	constexpr float OverSeconds = 0.5f;
	constexpr float LieSeconds = 1.6f;
	constexpr float FlattenSeconds = 0.4f;
	/** Farther than this from the eyes only its fall is worth drawing. */
	constexpr double WatchedFrom = 6000.0;
	/** To the side of the view's way ahead it goes down on (degrees): beside the player, clear of the camera and the sight. */
	const FVector2f AsideDegrees(95.f, 115.f);
	/** From where it hung to where its lines' end lies, and on to the wing's middle; how high each lies over the ground. */
	constexpr double RootSlides = 110.0;
	constexpr double WingLies = 520.0;
	constexpr double RootLiesHigh = 16.0;
	constexpr double WingLiesHigh = 24.0;
	/** The ground under the wing counts up to this far above or below the player's: no farther down than its lines. */
	constexpr double StepAtMost = 220.0;
	/** Lying: front to back, side to side and along its lines; and the cells at its ends fallen in. */
	const FVector LyingScale(0.2, 0.85, 0.95);
	constexpr float LyingPacked = 0.35f;
	constexpr double FlattenSinks = 45.0;

	/** Degrees of lean for each degree a second of turning. */
	constexpr float RollPerTurn = 0.46f;
	constexpr float MaxRoll = 32.f;
	/** Over in a quarter of a second; its nose comes up and down slower. */
	constexpr float RollRate = 9.f;
	constexpr float PitchRate = 3.5f;
	/** Forward speeds of the hardest brake and the farthest glide, and the wing's pitch at each. */
	const FVector2f SpeedRange(300.f, 1400.f);
	const FVector2f PitchRange(8.f, -7.f);

	/** The ground under a place, or Else where there is none near. */
	double GroundUnder(const UPrimitiveComponent& Canopy, const FVector& Place, double Above, double Below, double Else)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilCanopyLies), /*bInTraceComplex*/ false, Canopy.GetOwner());
		FHitResult Hit;
		return Canopy.GetWorld()->LineTraceSingleByObjectType(Hit, Place + FVector(0.0, 0.0, Above), Place - FVector(0.0, 0.0, Below), FCollisionObjectQueryParams(ECC_WorldStatic), Params)
			&& !Hit.bStartPenetrating ? Hit.ImpactPoint.Z : Else;
	}
}

UIronveilCanopyComponent::UIronveilCanopyComponent()
{
	IronveilPlaceholderArt::MakeCosmetic(this);
	SetVisibility(false);
}

void UIronveilCanopyComponent::HangFrom(USceneComponent* Body)
{
	Shoulders = Body;
	SetupAttachment(Body);
	SetRelativeLocation(ShoulderHeight);
	SetStaticMesh(Cast<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Items/Models/SM_Drop_Canopy.SM_Drop_Canopy")).TryLoad()));
}

void UIronveilCanopyComponent::SetPacked(float Packed)
{
	SetCustomPrimitiveDataFloat(PackedData, Packed);
}

void UIronveilCanopyComponent::PutAway()
{
	Phase = EPhase::Away;
	SetVisibility(false);
}

void UIronveilCanopyComponent::Open(float Yaw)
{
	if (!Shoulders)
	{
		return;
	}
	// Mint is the viewer's own side and nobody else.
	const APlayerController* const Viewer = GetWorld()->GetFirstPlayerController();
	const bool bHostile = Viewer && AIronveilPlayerState::AreHostile(Viewer, GetOwner());
	SetCustomPrimitiveDataFloat(LiveryData, bHostile ? 1.f + FMath::Max(AIronveilPlayerState::GetTeamIdOf(GetOwner()), 0) % EnemyLiveries : 0.f);
	AttachToComponent(Shoulders, FAttachmentTransformRules::KeepRelativeTransform);
	SetRelativeLocation(ShoulderHeight);
	Phase = EPhase::Open;
	Age = 0.f;
	Roll = 0.f;
	Pitch = 0.f;
	LastYaw = Yaw;
	Follow(0.f, Yaw, FVector::ZeroVector);
	SetVisibility(true);
}

void UIronveilCanopyComponent::Fold(float ViewYaw)
{
	if (Phase != EPhase::Open)
	{
		return;
	}
	DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
	Phase = EPhase::Down;
	Age = 0.f;
	LetGo = GetComponentTransform();

	// Straight back is where it would go, and where the camera is: to the left of it, unless it flew across to the right.
	const float Back = FRotator::NormalizeAxis(LastYaw + 180.f - ViewYaw);
	const float Side = Back > 0.f && Back < 150.f ? 1.f : -1.f;
	const FVector Way = FRotator(0.f, ViewYaw + Side * FMath::Clamp(FMath::Abs(Back), AsideDegrees.X, AsideDegrees.Y), 0.f).Vector();
	const FVector Hung = LetGo.GetLocation();
	const double Feet = GroundUnder(*this, Hung, 0.0, 400.0, Hung.Z - 140.0);
	FVector Root = Hung + Way * RootSlides;
	Root.Z = Feet + RootLiesHigh;
	FVector Wing = Hung + Way * WingLies;
	Wing.Z = FMath::Clamp(GroundUnder(*this, Wing, StepAtMost, 400.0 + StepAtMost, Feet), Feet - StepAtMost, Feet + StepAtMost) + WingLiesHigh;
	Lying = FTransform(FRotationMatrix::MakeFromZX(Wing - Root, FVector::UpVector).ToQuat(), Root, LyingScale);

	const APlayerController* Watching = GetWorld()->GetFirstPlayerController();
	bFarOff = Watching && Watching->PlayerCameraManager && FVector::DistSquared(Watching->PlayerCameraManager->GetCameraLocation(), Hung) > FMath::Square(WatchedFrom);
}

void UIronveilCanopyComponent::ComeDown()
{
	const float Flat = FMath::Clamp((Age - OverSeconds - LieSeconds) / FlattenSeconds, 0.f, 1.f);
	if (Flat >= 1.f || (bFarOff && Age >= OverSeconds))
	{
		PutAway();
		return;
	}
	// It stands on the air for a moment, then goes over faster and faster.
	const float Over = FMath::InterpEaseIn(0.f, 1.f, FMath::Min(Age / OverSeconds, 1.f), 1.7f);
	FTransform Now;
	Now.Blend(LetGo, Lying, Over);
	if (Flat > 0.f)
	{
		Now.AddToTranslation(FVector(0.0, 0.0, -FlattenSinks * Flat));
		Now.SetScale3D(LyingScale * FVector(1.f - 0.9f * Flat, 1.0, 1.0));
	}
	SetWorldTransform(Now);
	SetPacked(LyingPacked * Over);
}

void UIronveilCanopyComponent::Follow(float DeltaSeconds, float Yaw, const FVector& Velocity)
{
	if (Phase == EPhase::Away)
	{
		return;
	}
	Age += DeltaSeconds;
	if (Phase == EPhase::Down)
	{
		ComeDown();
		return;
	}

	if (DeltaSeconds > 0.f)
	{
		const float Turning = FRotator::NormalizeAxis(Yaw - LastYaw) / DeltaSeconds;
		Roll = FMath::FInterpTo(Roll, FMath::Clamp(Turning * RollPerTurn, -MaxRoll, MaxRoll), DeltaSeconds, RollRate);
		Pitch = FMath::FInterpTo(Pitch, FMath::GetMappedRangeValueClamped(SpeedRange, PitchRange, Velocity.Size2D()), DeltaSeconds, PitchRate);
	}
	LastYaw = Yaw;
	SetWorldRotation(FRotator(Pitch, Yaw, Roll));

	SetPacked(1.f - FMath::Clamp((Age - LinesSeconds) / FillSeconds, 0.f, 1.f));
	const float Breathing = FMath::Clamp((Age - LinesSeconds - FillSeconds) / BreathSeconds, 0.f, 1.f);
	const float Wide = 1.f + Breath * FMath::Sin(Breathing * UE_PI) * (1.f - Breathing * 0.5f);
	SetWorldScale3D(FVector(Wide, Wide, FMath::InterpEaseOut(PackedLength, 1.f, FMath::Min(Age / LinesSeconds, 1.f), 2.f)));
}
