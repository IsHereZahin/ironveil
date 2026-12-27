#include "Drop/IronveilDepartureSteps.h"

#include "Characters/IronveilAnimInstance.h"
#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "Characters/IronveilMovementTuning.h"
#include "Components/SkeletalMeshComponent.h"
#include "Drop/IronveilDeparture.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameModes/IronveilGameState.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "UObject/SoftObjectPath.h"

namespace
{
	/** Slower than this (cm/s) a boot is set down without a sound. */
	constexpr float HeardFromSpeed = 80.f;
	/** A step at a sprint, and the power of the speed by which the slower ones are softer. */
	constexpr float SprintLoudness = 0.5f;
	constexpr float LoudnessPower = 0.8f;
	/** On bent knees a boot is put down, not dropped. */
	constexpr float CrouchedShare = 0.5f;
	/** A plate answers where tarmac swallows; and everybody is slower on the ramp, where their steps would else go under in the engines. */
	constexpr float MetalShare = 1.6f;
	/** Down from a hop: both boots with the whole weight, louder and deeper than any step. */
	constexpr float LandingLoudness = 0.65f;
	constexpr float LandingPitch = 0.84f;
	/** Off the ground for longer than this (seconds) it was a hop, not a bump underfoot. */
	constexpr float HopSeconds = 0.2f;
	/** No body is heard twice within this (seconds): one that comes back into the picture may have its legs set back. */
	constexpr float LeastGap = 0.12f;
	/** So many bodies are heard at once, one's own and the nearest: more of them are a drum roll, not a crowd. */
	constexpr int32 MostHeard = 4;
	/** How far to each side (shares) the pitch goes from wearer to wearer, from the left boot to the right and from step to step. */
	constexpr float WearersDiffer = 0.06f;
	constexpr float BootsDiffer = 0.015f;
	constexpr float StepsDiffer = 0.03f;
	/** The loudness goes so many times as far the other way with the first two, since what is heavy sounds deep; and by itself so far. */
	constexpr float DeeperIsLouder = 2.f;
	constexpr float LoudnessDiffers = 0.1f;
	/** Sent aboard in the middle of a hop, a body is still in the air this far (cm) over the ground. */
	constexpr double StillInTheAir = 8.0;
	/** Where the ramp's lip lies on the ground, in the aircraft's own space (x ahead, cm). */
	const double RampLip = IronveilDeparture::RampHinge - IronveilDeparture::RampLength * FMath::Cos(FMath::DegreesToRadians(IronveilDeparture::RampGroundAngle));

	/** What is under a body's boots. */
	enum class EUnderfoot : uint8
	{
		Nothing,
		Tarmac,
		Metal,
	};

	EUnderfoot FindUnderfoot(const UIronveilCharacterMovementComponent& Movement, const FTransform& Transport)
	{
		const EIronveilDropStage Stage = Movement.GetDropStage();
		if (Stage != EIronveilDropStage::Boarding)
		{
			return Stage != EIronveilDropStage::None || Movement.IsFalling() || Movement.IsGoingOver() ? EUnderfoot::Nothing : EUnderfoot::Tarmac;
		}
		if (Movement.GetBoardingPose().bUnseen)
		{
			// Inside, and without a seat: not drawn, and not heard either.
			return EUnderfoot::Nothing;
		}
		if (Movement.GetBoardingPose().bAboard)
		{
			// Seated. The aircraft goes on under them while a picture hangs, and by its new place they would hang in the air behind it.
			return EUnderfoot::Metal;
		}
		// Placed by the clock: the physics know nothing of what they walk on. Where the body is, not where the clock wants it:
		// in the moment they are sent aboard it has not put them anywhere yet.
		const FVector Feet = Movement.GetActorFeetLocation();
		if (Transport.InverseTransformPositionNoScale(Feet).X >= RampLip)
		{
			return EUnderfoot::Metal;
		}
		return Feet.Z > IronveilDeparture::ToWorld(FVector2D::ZeroVector).Z + StillInTheAir ? EUnderfoot::Nothing : EUnderfoot::Tarmac;
	}

	void LoadTakes(const TCHAR* Name, int32 Count, TArray<TObjectPtr<USoundBase>>& OutTakes)
	{
		for (int32 Take = 1; Take <= Count; ++Take)
		{
			const FString Asset = FString::Printf(TEXT("%s_%d"), Name, Take);
			if (USoundBase* const Sound = Cast<USoundBase>(FSoftObjectPath(FString::Printf(TEXT("/Game/Items/Sounds/%s.%s"), *Asset, *Asset)).TryLoad()))
			{
				// Read from the disk as it is first heard, it would come after the foot.
				UGameplayStatics::PrimeSound(Sound);
				OutTakes.Add(Sound);
			}
		}
	}
}

void FIronveilDepartureSteps::Update(const AIronveilGameState& Game, float DeltaSeconds)
{
	const APlayerController* const Listener = Game.GetNetMode() != NM_DedicatedServer ? Game.GetWorld()->GetFirstPlayerController() : nullptr;
	if (!Listener || !Listener->IsLocalController())
	{
		return;
	}
	if (!bLoaded)
	{
		Load();
	}
	if (!Game.GetDeparture().IsSet() || Tarmac.IsEmpty() || Metal.IsEmpty())
	{
		return;
	}

	FVector Ear, Front, Right;
	Listener->GetAudioListenerPosition(Ear, Front, Right);
	const APawn* const Own = Listener->GetPawn();
	const FTransform Transport = IronveilDeparture::AircraftAt(Game.GetDepartureSeconds()).Place;
	Everybody.SetNum(Game.PlayerArray.Num(), EAllowShrinking::No);
	for (int32 Index = 0; Index < Everybody.Num(); ++Index)
	{
		const APlayerState* const Player = Game.PlayerArray[Index];
		const AIronveilCharacter* const Body = Player ? Player->GetPawn<AIronveilCharacter>() : nullptr;
		Follow(Everybody[Index], Body, Transport, DeltaSeconds);
		// One's own come first, whoever runs between them and the view behind them.
		Everybody[Index].AwaySquared = Body && Body == Own ? 0.0 : FVector::DistSquared(Everybody[Index].At, Ear);
	}

	for (FBoots& Boots : Everybody)
	{
		const TArray<TObjectPtr<USoundBase>>& Takes = Boots.bOnMetal ? Metal : Tarmac;
		if (Boots.Loudness > 0.f && Boots.AwaySquared < FMath::Square(Takes[0]->GetMaxDistance()) && IsHeard(Boots))
		{
			// Any of them but the last one.
			Boots.Take = (Boots.Take + 1 + FMath::RandHelper(Takes.Num() - 1)) % Takes.Num();
			UGameplayStatics::PlaySoundAtLocation(&Game, Takes[Boots.Take], Boots.At, Boots.Loudness, Boots.Pitch);
		}
	}
}

void FIronveilDepartureSteps::Load()
{
	bLoaded = true;
	LoadTakes(TEXT("S_Step_Tarmac"), TarmacTakes, Tarmac);
	LoadTakes(TEXT("S_Step_Metal"), MetalTakes, Metal);
}

void FIronveilDepartureSteps::Follow(FBoots& OutBoots, const AIronveilCharacter* Body, const FTransform& Transport, float DeltaSeconds)
{
	const UIronveilCharacterMovementComponent* const Movement = Body ? Body->GetIronveilMovement() : nullptr;
	const UIronveilAnimInstance* const Legs = Body ? Cast<UIronveilAnimInstance>(Body->GetMesh()->GetAnimInstance()) : nullptr;
	if (!Movement || !Legs || OutBoots.Wearer != Body)
	{
		OutBoots = FBoots();
		OutBoots.Wearer = Body;
	}
	if (!Movement || !Legs)
	{
		return;
	}

	const FBoots Before = OutBoots;
	const EUnderfoot Underfoot = FindUnderfoot(*Movement, Transport);
	const float Speed = Movement->Velocity.Size2D();
	OutBoots.At = Movement->GetActorFeetLocation();
	OutBoots.bOnMetal = Underfoot == EUnderfoot::Metal;
	OutBoots.bSteps = Underfoot != EUnderfoot::Nothing && Speed > HeardFromSpeed && !Body->IsProne();
	OutBoots.Phase = Legs->GetStepPhase(Before.Phase, DeltaSeconds);
	OutBoots.InAir = Underfoot == EUnderfoot::Nothing ? Before.InAir + DeltaSeconds : 0.f;
	OutBoots.Since = Before.Since + DeltaSeconds;
	OutBoots.Loudness = 0.f;

	const bool bLeft = OutBoots.Phase < 0.5f;
	const bool bLands = Underfoot != EUnderfoot::Nothing && Before.InAir > HopSeconds;
	// The boot that is on the ground as the legs set off was put there before.
	const bool bComesDown = OutBoots.bSteps && Before.bSteps && bLeft != (Before.Phase < 0.5f) && Before.Since > LeastGap;
	if (!bLands && !bComesDown)
	{
		return;
	}
	OutBoots.Since = 0.f;
	OutBoots.bSteps = true;

	// From -1, a heavy one, to 1: the same for a body as long as it lives, and spread evenly over them all.
	const float Wearer = FMath::Frac(Body->GetUniqueID() * 0.618034) * 2.0 - 1.0;
	const float Higher = WearersDiffer * Wearer + (bLeft ? -BootsDiffer : BootsDiffer);
	const float Hurry = FMath::Min(Speed / GetDefault<UIronveilMovementTuning>()->SprintSpeed, 1.f);
	OutBoots.Pitch = 1.f + Higher + FMath::FRandRange(-StepsDiffer, StepsDiffer);
	OutBoots.Loudness = SprintLoudness * FMath::Pow(Hurry, LoudnessPower) * (Body->bIsCrouched ? CrouchedShare : 1.f) * (OutBoots.bOnMetal ? MetalShare : 1.f);
	if (bLands)
	{
		OutBoots.Pitch *= LandingPitch;
		OutBoots.Loudness = LandingLoudness;
	}
	OutBoots.Loudness *= 1.f - DeeperIsLouder * Higher + FMath::FRandRange(-LoudnessDiffers, LoudnessDiffers);
}

bool FIronveilDepartureSteps::IsHeard(const FBoots& Boots) const
{
	int32 Nearer = 0;
	for (const FBoots& Other : Everybody)
	{
		Nearer += Other.bSteps && Other.AwaySquared < Boots.AwaySquared ? 1 : 0;
	}
	return Nearer < MostHeard;
}
