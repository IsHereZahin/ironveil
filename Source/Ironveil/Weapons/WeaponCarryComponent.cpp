#include "Weapons/WeaponCarryComponent.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/WeaponDefinition.h"

namespace
{
	/** The right arm's root, for pointing the elbow while the hand reaches. */
	const FName RightShoulderBone = TEXT("upperarm_r");

	/** Eases in and out, so the hand starts and stops gently. */
	float Ease(float Fraction)
	{
		const float S = FMath::Clamp(Fraction, 0.f, 1.f);
		return S * S * (3.f - 2.f * S);
	}

	/** One point on the hand's path: when, how far it has taken over the arm, and where it is. */
	struct FReachKey
	{
		float Time = 0.f;
		float Alpha = 0.f;
		FTransform Hand;
		bool bAtSpot = false;
	};
}

UWeaponCarryComponent::UWeaponCarryComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UWeaponCarryComponent::Stow(AIronveilWeapon* Weapon)
{
	if (!Weapon || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	Track(Weapon);
	USkeletalMeshComponent* Body = GetPresentationBody();
	if (bAllHidden)
	{
		Weapon->SetModelShown(false);
	}
	// Without a body yet, Refresh places it later. If the hand still has it, the switch puts it away.
	else if (Body && Weapon != InHand.Get())
	{
		Weapon->PlaceAtCarrySpot(*Body);
		SetBodyPartShown(Weapon, true);
	}
}

void UWeaponCarryComponent::Switch(AIronveilWeapon* To, float PutAwaySeconds, float DrawSeconds)
{
	if (GetNetMode() == NM_DedicatedServer || bAllHidden)
	{
		return;
	}
	if (To)
	{
		Track(To);
	}
	USkeletalMeshComponent* Body = GetPresentationBody();
	if (!Body)
	{
		// Nothing to animate on yet: Refresh puts it in the hand once the body is there.
		InHand = To;
		return;
	}

	// Mid-switch, the hand carries on from where it is, with whatever it holds.
	FTransform CurrentHand;
	FVector Unused = FVector::ZeroVector;
	const float CurrentAlpha = GetHandReach(CurrentHand, Unused);
	AIronveilWeapon* Holding = InHand.Get();
	AIronveilWeapon* NewOutgoing = Holding != To ? Holding : nullptr;
	AIronveilWeapon* NewIncoming = Holding != To ? To : nullptr;
	if (NewIncoming)
	{
		NewIncoming->PlaceAtCarrySpot(*Body);
		SetBodyPartShown(NewIncoming, true);
	}

	bSwitching = false;
	Outgoing = NewOutgoing;
	Incoming = NewIncoming;
	if (!NewOutgoing && !NewIncoming && CurrentAlpha <= 0.f)
	{
		SetComponentTickEnabled(false);
		return;
	}

	const float PutAway = FMath::Max(PutAwaySeconds, 0.f);
	const float Draw = FMath::Max(DrawSeconds, 0.f);
	ReleaseTime = NewOutgoing ? PutAway * PutAwayReachShare : 0.f;
	GrabTime = NewIncoming ? PutAway + Draw * DrawReachShare : 0.f;
	// Back to the hold after taking the new weapon, or after letting go of the old one when there is none; switching
	// back to the weapon still in hand only brings the hand back.
	if (NewIncoming)
	{
		EndTime = PutAway + Draw;
	}
	else
	{
		EndTime = NewOutgoing ? PutAway : FMath::Max(Draw * (1.f - DrawReachShare), 0.1f);
	}
	EndTime = FMath::Max3(EndTime, ReleaseTime, GrabTime);

	StartHand = CurrentHand;
	StartAlpha = CurrentAlpha;
	SwitchStartTime = GetWorld()->GetTimeSeconds();
	bReleased = !NewOutgoing;
	bGrabbed = !NewIncoming;
	bSwitching = true;
	SetComponentTickEnabled(true);

	// A step due at once (no holster time) happens now, not a frame late.
	AdvanceSwitch();
}

void UWeaponCarryComponent::HideAll()
{
	EndSwitch();
	bAllHidden = true;
	InHand = nullptr;
	for (const TWeakObjectPtr<AIronveilWeapon>& Weapon : Carried)
	{
		if (Weapon.IsValid())
		{
			Weapon->SetModelShown(false);
			SetBodyPartShown(Weapon.Get(), true);
		}
	}
}

void UWeaponCarryComponent::Refresh()
{
	USkeletalMeshComponent* Body = GetPresentationBody();
	if (!Body)
	{
		return;
	}
	EndSwitch();
	Carried.RemoveAll([](const TWeakObjectPtr<AIronveilWeapon>& Weapon) { return !Weapon.IsValid(); });
	for (const TWeakObjectPtr<AIronveilWeapon>& Weapon : Carried)
	{
		const bool bInHand = Weapon == InHand;
		if (bAllHidden)
		{
			Weapon->SetModelShown(false);
		}
		else if (bInHand)
		{
			Weapon->PlaceInHand(*Body);
		}
		else
		{
			Weapon->PlaceAtCarrySpot(*Body);
		}
		SetBodyPartShown(Weapon.Get(), bAllHidden || !bInHand);
	}
}

void UWeaponCarryComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AdvanceSwitch();
}

void UWeaponCarryComponent::AdvanceSwitch()
{
	if (!bSwitching)
	{
		SetComponentTickEnabled(false);
		return;
	}
	const float Time = GetSwitchTime();
	if (!bReleased && Time >= ReleaseTime)
	{
		ReleaseOutgoing();
	}
	if (!bGrabbed && Time >= GrabTime)
	{
		GrabIncoming();
	}
	if (Time >= EndTime)
	{
		EndSwitch();
	}
}

float UWeaponCarryComponent::GetHandReach(FTransform& OutHand, FVector& OutElbowHint) const
{
	OutHand = FTransform::Identity;
	OutElbowHint = FVector::ZeroVector;
	const USkeletalMeshComponent* Body = bSwitching ? GetBody() : nullptr;
	if (!Body)
	{
		return 0.f;
	}

	// The path: from where the hand was, to the old weapon's spot, to the new weapon's spot, back to the hold. A
	// weapon without a spot on this body is not reached for; it just leaves or arrives in the hand.
	TArray<FReachKey, TInlineAllocator<4>> Keys;
	Keys.Add({ 0.f, StartAlpha, StartHand, false });
	FReachKey Spot;
	if (Outgoing.IsValid())
	{
		Spot.Time = ReleaseTime;
		Spot.bAtSpot = GetHandAtSpot(Outgoing.Get(), Spot.Hand);
		Spot.Alpha = Spot.bAtSpot ? 1.f : 0.f;
		Keys.Add(Spot);
	}
	if (Incoming.IsValid())
	{
		Spot.Time = GrabTime;
		Spot.bAtSpot = GetHandAtSpot(Incoming.Get(), Spot.Hand);
		Spot.Alpha = Spot.bAtSpot ? 1.f : 0.f;
		Keys.Add(Spot);
	}
	Keys.Add({ EndTime, 0.f, Keys.Last().Hand, false });

	const float Time = GetSwitchTime();
	int32 Next = 1;
	while (Next < Keys.Num() - 1 && Time >= Keys[Next].Time)
	{
		++Next;
	}
	const FReachKey& From = Keys[Next - 1];
	const FReachKey& To = Keys[Next];
	const float Span = To.Time - From.Time;
	const float S = Ease(Span > UE_KINDA_SMALL_NUMBER ? (Time - From.Time) / Span : 1.f);

	const float Alpha = FMath::Lerp(From.Alpha, To.Alpha, S);
	if (Alpha <= UE_KINDA_SMALL_NUMBER)
	{
		return 0.f;
	}
	// A key the hand is not really at (alpha 0) takes its place from the other end.
	const FTransform& FromHand = From.Alpha > 0.f ? From.Hand : To.Hand;
	const FTransform& ToHand = To.Alpha > 0.f ? To.Hand : From.Hand;
	OutHand.Blend(FromHand, ToHand, S);
	if (From.bAtSpot && To.bAtSpot)
	{
		OutHand.AddToTranslation(BetweenSpotsArc * FMath::Sin(UE_PI * S));
	}

	const FVector Shoulder = Body->GetSocketTransform(RightShoulderBone, RTS_Component).GetLocation();
	OutElbowHint = (Shoulder + OutHand.GetLocation()) * 0.5f + ReachElbowOffset;
	return Alpha;
}

USkeletalMeshComponent* UWeaponCarryComponent::GetBody() const
{
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	return Character ? Character->GetMesh() : nullptr;
}

USkeletalMeshComponent* UWeaponCarryComponent::GetPresentationBody() const
{
	USkeletalMeshComponent* Body = GetBody();
	return (GetNetMode() != NM_DedicatedServer && Body && Body->GetSkinnedAsset()) ? Body : nullptr;
}

void UWeaponCarryComponent::Track(AIronveilWeapon* Weapon)
{
	Carried.RemoveAll([](const TWeakObjectPtr<AIronveilWeapon>& Entry) { return !Entry.IsValid(); });
	Carried.AddUnique(Weapon);
}

bool UWeaponCarryComponent::GetHandAtSpot(const AIronveilWeapon* Weapon, FTransform& OutHand) const
{
	const USkeletalMeshComponent* Body = GetBody();
	FName Bone;
	FTransform SpotInBone;
	if (!Weapon || !Body || !Weapon->GetCarrySpot(*Body, Bone, SpotInBone))
	{
		return false;
	}
	const USkeletalMeshSocket* Grip = Body->GetSocketByName(Weapon->GetHandSocket());
	if (!Grip)
	{
		return false;
	}

	// The weapon's pivot sits on the hand's grip socket, so the hand goes where that socket lies on the spot.
	const FTransform SpotInComponent = SpotInBone * Body->GetSocketTransform(Bone, RTS_Component);
	OutHand = Grip->GetSocketLocalTransform().Inverse() * SpotInComponent;
	return true;
}

void UWeaponCarryComponent::SetBodyPartShown(const AIronveilWeapon* Weapon, bool bShown) const
{
	const UWeaponDefinition* Definition = Weapon ? Weapon->GetDefinition() : nullptr;
	USkeletalMeshComponent* Body = GetBody();
	const int32 Part = (Definition && Body) ? Body->GetMaterialIndex(Definition->Presentation.CarriedBodyPart) : INDEX_NONE;
	if (Part == INDEX_NONE)
	{
		return;
	}
	for (int32 LOD = 0; LOD < Body->GetNumLODs(); ++LOD)
	{
		Body->ShowMaterialSection(Part, INDEX_NONE, bShown, LOD);
	}
}

float UWeaponCarryComponent::GetSwitchTime() const
{
	return static_cast<float>(GetWorld()->GetTimeSeconds() - SwitchStartTime);
}

void UWeaponCarryComponent::ReleaseOutgoing()
{
	bReleased = true;
	AIronveilWeapon* Weapon = Outgoing.Get();
	USkeletalMeshComponent* Body = GetPresentationBody();
	if (Weapon && Body)
	{
		Weapon->PlaceAtCarrySpot(*Body);
		SetBodyPartShown(Weapon, true);
		Weapon->PlayHolsterSound();
	}
	if (InHand == Outgoing)
	{
		InHand = nullptr;
	}
}

void UWeaponCarryComponent::GrabIncoming()
{
	bGrabbed = true;
	AIronveilWeapon* Weapon = Incoming.Get();
	USkeletalMeshComponent* Body = GetPresentationBody();
	if (Weapon && Body)
	{
		SetBodyPartShown(Weapon, false);
		Weapon->PlaceInHand(*Body);
		Weapon->PlayDrawSound();
		InHand = Weapon;
	}
}

void UWeaponCarryComponent::EndSwitch()
{
	// Anything still due happens now: an interrupted switch never leaves a weapon half-way.
	if (bSwitching && !bReleased)
	{
		ReleaseOutgoing();
	}
	if (bSwitching && !bGrabbed)
	{
		GrabIncoming();
	}
	bSwitching = false;
	Outgoing = nullptr;
	Incoming = nullptr;
	SetComponentTickEnabled(false);
}
