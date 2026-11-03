#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "WeaponCarryComponent.generated.h"

class AIronveilWeapon;
class USkeletalMeshComponent;

/**
 * Where a character's weapons are on its body, and the right hand moving them. Each carried weapon is either in the
 * right hand or at its carry spot (FWeaponPresentation::CarryTransform: a rifle slung across the back, a pistol in
 * the thigh holster).
 *
 * Changing weapon is one continuous reach, timed to the gameplay's holster and equip times: the hand takes the old
 * weapon to its spot and lets go, moves to the new one, takes it, and brings it up. The body's anim instance poses the
 * arm from GetHandReach with IK. The hand is turned so it holds each weapon exactly as it lies at its spot, so a
 * weapon changes parent only where the hand holds it and never jumps.
 *
 * Cosmetic: it places weapons on every machine that draws the character, and does nothing on a dedicated server.
 */
UCLASS(ClassGroup = (Weapons))
class IRONVEIL_API UWeaponCarryComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UWeaponCarryComponent();

	/** A carried weapon that is not in hand goes to its carry spot (unless the hand is still putting it away). */
	void Stow(AIronveilWeapon* Weapon);

	/**
	 * The weapon in hand becomes To (null for none). Whatever the hand holds goes to its spot over PutAwaySeconds,
	 * then To comes up over DrawSeconds. A switch can start in the middle of another; the hand carries on from where
	 * it is.
	 */
	void Switch(AIronveilWeapon* To, float PutAwaySeconds, float DrawSeconds);

	/** Hides every weapon on the body and ends any switch (death). */
	void HideAll();

	/** Places everything again: after the body's mesh changes (sockets, bones and material slots go with it). */
	void Refresh();

	/** What the right hand holds now; null while changing weapon between letting go of one and taking the next. */
	AIronveilWeapon* GetWeaponInHand() const { return InHand.Get(); }

	bool IsSwitching() const { return bSwitching; }

	/**
	 * How far the right hand is reaching to a carry spot (0 to 1), where the hand goes (the body's component space),
	 * and where its elbow should point.
	 */
	float GetHandReach(FTransform& OutHand, FVector& OutElbowHint) const;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	/** Added to the hand's path, at its middle, when it moves from one spot to another: out around the hip. Component space. */
	UPROPERTY(EditDefaultsOnly, Category = "Carry")
	FVector BetweenSpotsArc = FVector(-12.f, 0.f, 0.f);

	/** From the middle of the shoulder-to-hand line toward the elbow while reaching: out to the side and back. */
	UPROPERTY(EditDefaultsOnly, Category = "Carry")
	FVector ReachElbowOffset = FVector(-25.f, -20.f, 0.f);

	/** Shares of the holster and equip times: when the hand reaches the old weapon's spot, and the new weapon's. */
	UPROPERTY(EditDefaultsOnly, Category = "Carry", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float PutAwayReachShare = 0.6f;

	UPROPERTY(EditDefaultsOnly, Category = "Carry", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DrawReachShare = 0.3f;

private:
	USkeletalMeshComponent* GetBody() const;
	/** Not on a dedicated server, and only with a body to place weapons on. */
	USkeletalMeshComponent* GetPresentationBody() const;
	void Track(AIronveilWeapon* Weapon);
	/** Where the hand must be to hold Weapon as it lies at its carry spot, in component space; false without a spot. */
	bool GetHandAtSpot(const AIronveilWeapon* Weapon, FTransform& OutHand) const;
	/** The body's own model of a carried weapon (the soldier's holstered pistol), shown while the weapon is away. */
	void SetBodyPartShown(const AIronveilWeapon* Weapon, bool bShown) const;
	float GetSwitchTime() const;
	/** Lets go of and takes weapons as their times come, and ends the switch at its end. */
	void AdvanceSwitch();
	void ReleaseOutgoing();
	void GrabIncoming();
	void EndSwitch();

	/** Every weapon placed on this body. */
	TArray<TWeakObjectPtr<AIronveilWeapon>> Carried;
	TWeakObjectPtr<AIronveilWeapon> InHand;

	// The switch in progress: times are seconds from its start.
	TWeakObjectPtr<AIronveilWeapon> Outgoing;
	TWeakObjectPtr<AIronveilWeapon> Incoming;
	double SwitchStartTime = 0.0;
	float ReleaseTime = 0.f;
	float GrabTime = 0.f;
	float EndTime = 0.f;
	/** Where the hand was when this switch began (a new switch can interrupt another). */
	FTransform StartHand;
	float StartAlpha = 0.f;
	bool bSwitching = false;
	bool bReleased = false;
	bool bGrabbed = false;
	bool bAllHidden = false;
};
