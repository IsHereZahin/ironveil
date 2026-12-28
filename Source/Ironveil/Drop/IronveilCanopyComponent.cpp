#include "Drop/IronveilCanopyComponent.h"

#include "Components/SkeletalMeshComponent.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Drop/IronveilDropTuning.h"
#include "Drop/IronveilDust.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "Player/IronveilPlayerState.h"
#include "UObject/SoftObjectPath.h"

namespace
{
	/** From the middle of the capsule to the shoulders the risers hang on. */
	const FVector ShoulderHeight(0.f, 0.f, 46.f);

	/** The small chute goes first and the bundle runs up after it, the cells fill from the middle out, and the wing stands too wide for a moment. */
	constexpr float LinesSeconds = 0.22f;
	constexpr float FillsFrom = 0.19f;
	constexpr float FillSeconds = 0.36f;
	constexpr float BreathSeconds = 0.3f;
	constexpr float Breath = 0.09f;
	/** Below 0: the bundle is still in the pack (the material's own number, WingCode in IronveilCanopyModel.cpp). */
	constexpr float BundleAtFirst = -0.25f;
	constexpr float DivesFrom = 0.8f;
	constexpr int32 EnemyLiveries = 3;
	constexpr int32 Layouts = 3;

	/** Half full it catches, and swings from side to side and to and fro, less each time; then always a little (degrees, seconds). */
	constexpr float OpeningSwing = 16.f;
	constexpr float OpeningNod = 9.f;
	constexpr float OpeningSwingSeconds = 1.25f;
	constexpr float OpeningSwingFades = 0.6f;
	constexpr float IdleRoll = 3.2f;
	constexpr float IdleRollSeconds = 2.9f;
	constexpr float IdlePitch = 1.6f;
	constexpr float IdlePitchSeconds = 2.3f;
	/** The wearer hangs under it like a weight on a string: over that they swing by so much of their own, a little behind it (of a whole swing). */
	constexpr float WearerRoll = 3.5f;
	constexpr float WearerPitch = 2.5f;
	constexpr float WearerBehind = 0.2f;

	/**
	 * Let go, the cloth folds up over the player and is blown off to a side: how long, and how far (cm). It goes along with
	 * them as they run on and hardly sinks. Left standing in the air and sinking, it came down across the middle of the picture
	 * as the eye ran in under it. Crumpled small it dissolves in the last quarter of its way (M_DropCloth).
	 */
	constexpr float GoneSeconds = 0.6f;
	constexpr float BlownAhead = 150.f;
	constexpr float BlownAside = 330.f;
	constexpr float SinksDown = 30.f;
	/** By this share of it risers and lines have thinned away to nothing (the material's own number, LineCode in IronveilCanopyModel.cpp). */
	constexpr float LinesGone = 1.f / 6.f;

	/** The rehearsal: how long each of the two materials is drawn (seconds), how small, and where. */
	constexpr float RehearsalSeconds = 0.5f;
	constexpr float RehearsalScale = 0.01f;
	const FName ChestBone = TEXT("spine_04");

	/** Degrees of lean for each degree a second its flight turns; slower over the ground than this (cm/s) it has no way of its own. */
	constexpr float RollPerTurn = 0.46f;
	constexpr float MaxRoll = 32.f;
	constexpr float FliesFrom = 100.f;
	/** Only a wing that carries leans into a turn: from the first of these on after the opening, by the second in full (seconds). */
	const FVector2f LeansWithin(0.37f, 1.1f);
	/** Its wearer comes round to the flight at the opening: faster than this (degrees a second) the first swing goes to the side they come from. */
	constexpr float ComesRoundFrom = 20.f;
	/** Over in a quarter of a second; its nose comes up and down slower. */
	constexpr float RollRate = 9.f;
	constexpr float PitchRate = 3.5f;
	/** Its pitch with nothing held, going down fast, gliding as far as it can and at the hardest brake (degrees, nose down below 0). */
	constexpr float IdleTilt = -2.f;
	constexpr float DiveTilt = -13.f;
	constexpr float GlideTilt = -5.f;
	constexpr float BrakeTilt = 8.f;

	/** On the strap from the neck to the arm: how far along, and how far over the bones it lies (cm). */
	constexpr double StrapAlong = 0.62;
	constexpr double StrapOver = 6.0;
	/** The middle of the closed fist in the left hand's own space: before the knuckles, on the side of the palm (cm). The right hand's axes are all turned about. */
	const FVector FistInHand(8.5, -1.6, 0.0);

	/** The wearer's place among all players by name: a number of its own on every machine. Bots all have the player id 0. */
	int32 CanopyNumber(const APawn* Wearer)
	{
		const APlayerState* const Own = Wearer ? Wearer->GetPlayerState() : nullptr;
		const AGameStateBase* const Game = Own ? Own->GetWorld()->GetGameState() : nullptr;
		int32 Number = 0;
		if (Game)
		{
			for (const APlayerState* const Other : Game->PlayerArray)
			{
				Number += Other && Other->GetPlayerName() < Own->GetPlayerName() ? 1 : 0;
			}
		}
		return Number;
	}
}

UIronveilCanopyComponent::UIronveilCanopyComponent()
{
	IronveilPlaceholderArt::MakeCosmetic(this);
	SetVisibility(false);
	// Only while it sinks away: nobody leads it then, and least of all a wearer shot under it, whose own pose is moved no more.
	// After the animation, so that the risers end on the shoulders as they are drawn.
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void UIronveilCanopyComponent::HangFrom(USceneComponent* InMiddle, USkeletalMeshComponent* InBody)
{
	Middle = InMiddle;
	Body = InBody;
	SetupAttachment(InMiddle);
	SetRelativeLocation(ShoulderHeight);
	SetStaticMesh(Cast<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Items/Models/SM_Drop_Canopy.SM_Drop_Canopy")).TryLoad()));
	GoingCloth = Cast<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Items/Sheets/MI_DropCloth_Going.MI_DropCloth_Going")).TryLoad());
}

void UIronveilCanopyComponent::SetPlace(FHeld& Held, const FVector& Place)
{
	SetCustomPrimitiveDataVector3(static_cast<int32>(Held.Before), Held.Place);
	Held.Place = Place;
	SetCustomPrimitiveDataVector3(static_cast<int32>(Held.Now), Place);
}

void UIronveilCanopyComponent::SetShape(float InPacked, float InOut, float InWide)
{
	Set(EData::PackedBefore, Packed);
	Set(EData::OutBefore, Out);
	Set(EData::WideBefore, Wide);
	Packed = InPacked;
	Out = InOut;
	Wide = InWide;
	Set(EData::Packed, Packed);
	Set(EData::Out, Out);
	Set(EData::Wide, Wide);
}

void UIronveilCanopyComponent::SetGoing(float InGoing)
{
	Set(EData::GoingBefore, Going);
	Going = InGoing;
	Set(EData::Going, Going);
}

void UIronveilCanopyComponent::PutAway()
{
	Phase = EPhase::Away;
	SetVisibility(false);
	SetMaterial(0, nullptr);
	SetComponentTickEnabled(false);
}

void UIronveilCanopyComponent::Rehearse(float DeltaSeconds)
{
	const APawn* const Wearer = Cast<APawn>(GetOwner());
	if (Rehearsed >= 2.f * RehearsalSeconds || !Body || Body->bHiddenInGame || !Wearer || !Wearer->IsLocallyControlled() || !Wearer->IsPlayerControlled())
	{
		return;
	}
	if (!GetVisibleFlag())
	{
		SetShape(1.f, BundleAtFirst, 1.f);
		SetGoing(1.f);
		// Bounds as wide as the open wing's: what lies inside a body is otherwise taken for hidden, and never drawn.
		SetBoundsScale(1.f / RehearsalScale);
		SetWorldScale3D(FVector(RehearsalScale));
		SetVisibility(true);
		IronveilDust::Rehearse(*GetWorld(), Body->GetComponentLocation());
	}
	SetWorldLocation(Body->GetSocketLocation(ChestBone));
	if (!WasRecentlyRendered(0.1f))
	{
		return;
	}
	const bool bWasFirst = Rehearsed < RehearsalSeconds;
	Rehearsed += DeltaSeconds;
	if (Rehearsed >= 2.f * RehearsalSeconds)
	{
		EndRehearsal();
		SetVisibility(false);
	}
	else if (bWasFirst && Rehearsed >= RehearsalSeconds)
	{
		SetMaterial(0, GoingCloth);
	}
}

void UIronveilCanopyComponent::EndRehearsal()
{
	SetBoundsScale(1.f);
	SetMaterial(0, nullptr);
	Rehearsed = 2.f * RehearsalSeconds;
}

void UIronveilCanopyComponent::Open(float Yaw)
{
	if (!Middle)
	{
		return;
	}
	// Teal is the viewer's own side and nobody else.
	const APlayerController* const Viewer = GetWorld()->GetFirstPlayerController();
	const int32 Number = CanopyNumber(Cast<APawn>(GetOwner()));
	const bool bHostile = Viewer && AIronveilPlayerState::AreHostile(Viewer, GetOwner());
	// By player and not by team: bots are all one team, and every enemy hung under the same coral canopy. Nine different ones in a row.
	Set(EData::Livery, bHostile ? 1.f + Number % EnemyLiveries : 0.f);
	Set(EData::Layout, static_cast<float>((Number + Number / EnemyLiveries) % Layouts));
	SwingStart = static_cast<float>(Number % 7) / 7.f;
	EndRehearsal();
	AttachToComponent(Middle, FAttachmentTransformRules::KeepRelativeTransform);
	SetWorldScale3D(FVector::OneVector);
	SetComponentTickEnabled(false);
	Phase = EPhase::Open;
	Age = 0.f;
	Roll = 0.f;
	Pitch = 0.f;
	Dive = 0.f;
	LastYaw = Yaw;
	LastFlight.Reset();
	SwingSide = SwingStart < 0.5f ? 1.f : -1.f;
	Packed = 1.f;
	Out = BundleAtFirst;
	Wide = 1.f;
	Going = 0.f;
	SetGoing(0.f);
	Follow(0.f, Yaw, FVector::ZeroVector);
	// Nothing has moved yet, whatever the last flight ended with.
	HoldOn();
	SetVisibility(true);
}

void UIronveilCanopyComponent::Fold(float ViewYaw)
{
	if (Phase != EPhase::Open)
	{
		return;
	}
	DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
	Phase = EPhase::Sinking;
	Age = 0.f;
	if (GoingCloth)
	{
		SetMaterial(0, GoingCloth);
	}
	LetGo = GetComponentLocation();
	// To the side it was flying across the view.
	const float Off = FRotator::NormalizeAxis(LastYaw - ViewYaw);
	Away = FRotator(0.f, ViewYaw, 0.f).RotateVector(FVector(BlownAhead, Off < 0.f ? -BlownAside : BlownAside, -SinksDown));
	SetComponentTickEnabled(true);
}

void UIronveilCanopyComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (Phase == EPhase::Sinking)
	{
		Age += DeltaTime;
		LetGo += Along * DeltaTime;
		SinkAway();
	}
}

void UIronveilCanopyComponent::SinkAway()
{
	const float Share = Age / GoneSeconds;
	if (Share >= 1.f)
	{
		PutAway();
		return;
	}
	SetShape(Packed, Out, Wide);
	SetGoing(Share);
	// The wind has it at once; it only sinks as the air leaves it.
	const float Blown = FMath::InterpEaseOut(0.f, 1.f, Share, 1.5f);
	SetWorldLocation(LetGo + FVector(Away.X * Blown, Away.Y * Blown, Away.Z * FMath::InterpEaseIn(0.f, 1.f, Share, 1.6f)));
	if (Share < LinesGone)
	{
		// To the last the risers come off the shoulders: left where these had been they ended in the empty air over the body.
		HoldOn();
	}
}

void UIronveilCanopyComponent::HoldOn()
{
	if (!Body)
	{
		return;
	}
	const FTransform Here = GetComponentTransform();
	auto Local = [&](const FVector& Place) { return Here.InverseTransformPositionNoScale(Place); };
	auto Strap = [&](const TCHAR* Arm)
	{
		return Local(FMath::Lerp(Body->GetSocketLocation(TEXT("neck_01")), Body->GetSocketLocation(Arm), StrapAlong)) + FVector(0.0, 0.0, StrapOver);
	};
	SetPlace(ShoulderL, Strap(TEXT("upperarm_l")));
	SetPlace(ShoulderR, Strap(TEXT("upperarm_r")));
	// With the hand itself, however the wrist is bent: pulled down to the hips the handle came out of the forearm.
	SetPlace(HandL, Local(Body->GetSocketTransform(TEXT("hand_l")).TransformPosition(FistInHand)));
	SetPlace(HandR, Local(Body->GetSocketTransform(TEXT("hand_r")).TransformPosition(-FistInHand)));
}

void UIronveilCanopyComponent::Swing()
{
	const float Hanging = FMath::Max(Age - FillsFrom - FillSeconds * 0.5f, 0.f);
	const float Settled = FMath::SmoothStep(0.f, 1.5f, Hanging);
	const float Caught = FMath::Sin(UE_TWO_PI * Hanging / OpeningSwingSeconds) * FMath::Exp(-Hanging / OpeningSwingFades);
	SwingRoll = SwingSide * OpeningSwing * Caught
		+ Settled * IdleRoll * FMath::Sin(UE_TWO_PI * (Hanging / IdleRollSeconds + SwingStart));
	SwingPitch = OpeningNod * Caught + Settled * IdlePitch * FMath::Sin(UE_TWO_PI * (Hanging / IdlePitchSeconds + SwingStart * 2.f));
	WearerSwing = FRotator(Settled * WearerPitch * FMath::Sin(UE_TWO_PI * (Hanging / IdlePitchSeconds + SwingStart * 2.f - WearerBehind)), 0.f,
		Settled * WearerRoll * FMath::Sin(UE_TWO_PI * (Hanging / IdleRollSeconds + SwingStart - WearerBehind)));
}

void UIronveilCanopyComponent::Follow(float DeltaSeconds, float Yaw, const FVector& Velocity)
{
	if (Phase == EPhase::Away)
	{
		Rehearse(DeltaSeconds);
		return;
	}
	Along = FVector(Velocity.X, Velocity.Y, FMath::Min(Velocity.Z, 0.0));
	if (Phase == EPhase::Sinking)
	{
		return;
	}
	Age += DeltaSeconds;
	if (DeltaSeconds > 0.f)
	{
		const UIronveilDropTuning& Tuning = *GetDefault<UIronveilDropTuning>();
		const float Ahead = Velocity.Size2D();
		const float Down = -Velocity.Z;
		// It opens out of a fall far faster than any dive of its own: that only counts once it carries.
		Dive = FMath::GetMappedRangeValueClamped(FVector2f(Tuning.CanopyIdle.Down, Tuning.CanopyFast.Down), FVector2f(0.f, 1.f), Down) * FMath::SmoothStep(DivesFrom, DivesFrom * 2.f, Age);
		const float Level = Ahead < Tuning.CanopyIdle.Forward
			? FMath::GetMappedRangeValueClamped(FVector2f(Tuning.CanopyBrake.Forward, Tuning.CanopyIdle.Forward), FVector2f(BrakeTilt, IdleTilt), Ahead)
			: FMath::GetMappedRangeValueClamped(FVector2f(Tuning.CanopyIdle.Forward, Tuning.CanopyGlide.Forward), FVector2f(IdleTilt, GlideTilt), Ahead);
		// It leans with its flight and not with its wearer, whom the opening brings round to that by up to half a turn in half a
		// second: leaning by as much the wing stood on end across the picture, its wearer behind it (drop gate 6, 2026-12-28).
		// For the same reason its first swing takes it out of the view and not into it.
		const TOptional<float> Flight = Ahead > FliesFrom ? TOptional<float>(static_cast<float>(Velocity.ToOrientationRotator().Yaw)) : TOptional<float>();
		const float Turning = Flight.IsSet() && LastFlight.IsSet() ? FRotator::NormalizeAxis(Flight.GetValue() - LastFlight.GetValue()) / DeltaSeconds : 0.f;
		LastFlight = Flight;
		const float ComesRound = FRotator::NormalizeAxis(Yaw - LastYaw) / DeltaSeconds;
		if (Age < FillsFrom && FMath::Abs(ComesRound) > ComesRoundFrom)
		{
			SwingSide = ComesRound > 0.f ? -1.f : 1.f;
		}
		const float Leans = FMath::SmoothStep(LeansWithin.X, LeansWithin.Y, Age) * FMath::Min(Ahead / Tuning.CanopyIdle.Forward, 1.f);
		Roll = FMath::FInterpTo(Roll, FMath::Clamp(Turning * RollPerTurn, -MaxRoll, MaxRoll) * Leans, DeltaSeconds, RollRate);
		Pitch = FMath::FInterpTo(Pitch, FMath::Lerp(Level, DiveTilt, Dive), DeltaSeconds, PitchRate);
	}
	LastYaw = Yaw;
	Swing();
	// It leans about the middle of its wearer, who leans with it.
	const FQuat Lean = FRotator(0.f, Yaw, 0.f).Quaternion() * GetLean().Quaternion();
	SetWorldLocationAndRotation(Middle->GetComponentLocation() + Lean.RotateVector(ShoulderHeight), Lean);

	const float Breathing = FMath::Clamp((Age - FillsFrom - FillSeconds * 0.8f) / BreathSeconds, 0.f, 1.f);
	SetShape(1.f - FMath::Clamp((Age - FillsFrom) / FillSeconds, 0.f, 1.f), FMath::InterpEaseOut(BundleAtFirst, 1.f, FMath::Min(Age / LinesSeconds, 1.f), 2.f), 1.f + Breath * FMath::Sin(Breathing * UE_PI));
	// Cloth that has just filled still shakes.
	Set(EData::Flutter, 1.f + Dive + 1.2f * FMath::Clamp(1.f - (Age - FillsFrom - FillSeconds) / 0.8f, 0.f, 1.f));
	HoldOn();
}
