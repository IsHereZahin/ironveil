#pragma once

#include "CoreMinimal.h"
#include "Combat/ShotAssist.h"
#include "Engine/NetSerialization.h"
#include "GameFramework/Actor.h"
#include "IronveilWeapon.generated.h"

class AIronveilCharacter;
class UEquipmentComponent;
class USkeletalMeshComponent;
class USoundBase;
class UPointLightComponent;
class UStaticMeshComponent;
class UWeaponDefinition;
class UAttachmentDefinition;
enum class EAttachmentSlot : uint8;

UENUM()
enum class EWeaponState : uint8
{
	Equipping,
	Idle,
	Reloading
};

/** Everything a delivery subclass needs to resolve one shot. */
struct FWeaponFireContext
{
	/** Where the shooter is looking from (camera or eyes) and toward, before spread. */
	FVector ViewOrigin = FVector::ZeroVector;
	FVector AimDirection = FVector::ForwardVector;

	/** Where tracers start; cosmetic only. */
	FVector MuzzleLocation = FVector::ZeroVector;

	/** Spread cone half-angle in degrees. */
	float SpreadDegrees = 0.f;

	/** Seeds the spread so every machine that simulates this shot gets the same pellet directions. */
	int32 Seed = 0;
};

/** One shot as a remote client fired it. The server validates it and resolves the hit itself. */
USTRUCT()
struct IRONVEIL_API FWeaponShotRequest
{
	GENERATED_BODY()

	/** When the shot was fired, on the server clock as the client sees it (AGameStateBase::GetServerWorldTimeSeconds). */
	UPROPERTY()
	double Timestamp = 0.0;

	UPROPERTY()
	FVector_NetQuantize10 ViewOrigin = FVector::ZeroVector;

	UPROPERTY()
	FVector_NetQuantizeNormal AimDirection = FVector::ForwardVector;

	/** Counts up with every shot of this weapon; the spread seed is derived from it. */
	UPROPERTY()
	int32 ShotId = 0;

	/**
	 * The spread the shooter drew this shot with. The server uses it (never below a fraction of its own), so the bullet
	 * it judges flies where the shooter saw it fly; the two would otherwise differ by the bloom each had recovered.
	 */
	UPROPERTY()
	float SpreadDegrees = 0.f;
};

/** The magazine as the server knows it, sent with the last shot it processed so the owner can keep its prediction. */
USTRUCT()
struct IRONVEIL_API FWeaponAmmoState
{
	GENERATED_BODY()

	UPROPERTY()
	int32 MagazineAmmo = 0;

	UPROPERTY()
	int32 LastProcessedShotId = 0;
};

/**
 * Base weapon behaviour shared by every delivery type: fire modes, fire rate, magazine and reload, equip time,
 * spread and bloom, recoil, and cosmetics. Numbers come from a UWeaponDefinition; subclasses implement ExecuteShot
 * (hitscan now; projectile, melee and throwables later).
 *
 * Networking: the machine that controls the weapon runs the fire loop. The server does so for bots and the host;
 * a remote player's client predicts it and sends each shot and reload to the server, which re-checks it and alone
 * applies damage. Other clients draw shots from an unreliable multicast.
 */
UCLASS(Abstract)
class IRONVEIL_API AIronveilWeapon : public AActor
{
	GENERATED_BODY()

public:
	AIronveilWeapon();

	/** Server: called by UEquipmentComponent between SpawnActorDeferred and FinishSpawning. */
	void InitializeFromDefinition(TSubclassOf<UWeaponDefinition> InDefinition);

	/**
	 * Server: the attachments now on it (UEquipmentComponent chooses them from the inventory). A magazine that got
	 * smaller hands its extra rounds back to the inventory.
	 */
	void SetAttachments(const TArray<TSubclassOf<UAttachmentDefinition>>& NewAttachments);
	const TArray<TSubclassOf<UAttachmentDefinition>>& GetAttachments() const { return Attachments; }
	const UAttachmentDefinition* GetAttachment(EAttachmentSlot Slot) const;

	/** The magazine with its attachments (an extended magazine holds more). */
	int32 GetMagazineSize() const;
	/** The scope's magnifications: the sight's when one is on, else the weapon's own. */
	const TArray<float>& GetZoomLevels() const;
	bool IsSuppressed() const;

	/**
	 * Becomes the weapon in hand. It can fire after DrawDelay (the previous weapon going away) plus its equip time.
	 * Where the model shows is up to the owner's UWeaponCarryComponent.
	 */
	void OnEquipped(AIronveilCharacter* InOwner, float DrawDelay = 0.f);
	/** Stops being the weapon in hand: firing, reloading and equipping stop. */
	void OnUnequipped();
	/** Carried but not in hand: attached to its owner, keeping its magazine. */
	void OnHolstered(AIronveilCharacter* InOwner);

	// Cosmetic placement of the model on the owner's body, used by UWeaponCarryComponent.
	/** In the right hand (the body's HandSocket), shown. */
	void PlaceInHand(USkeletalMeshComponent& Body);
	/**
	 * At its carry spot on the body (FWeaponPresentation::CarryTransform). Hidden when the body has no such spot, or
	 * shows the weapon there itself (FWeaponPresentation::CarriedBodyPart).
	 */
	void PlaceAtCarrySpot(USkeletalMeshComponent& Body);
	/** The carry spot on this body: the bone it follows and the model's pivot relative to it. False if it has none. */
	bool GetCarrySpot(const USkeletalMeshComponent& Body, FName& OutBone, FTransform& OutRelativeToBone) const;
	/** The model shown or hidden where it is (hidden on death). */
	void SetModelShown(bool bShown);
	FName GetHandSocket() const { return HandSocket; }
	/**
	 * How far the left hand goes from where the hold style's clip puts it, on to this weapon's guard or the grip mounted
	 * under it (FWeaponPresentation::LeftHandShift), in the right hand's space. Only the drawn left arm follows it.
	 */
	FVector GetLeftHandShift(const USkeletalMeshComponent& Body) const;
	/** Cosmetic: the hand taking the weapon from where it is carried, or putting it back. */
	void PlayDrawSound() const;
	void PlayHolsterSound() const;

	/** Hidden from the player controlling the owner while they look through a scope's lens; shown in every other view. At the eye they look over it. */
	void ApplyViewpoint(bool bHiddenFromOwner, bool bInAtEye);
	/**
	 * Where the sight in use is on the body that holds this weapon, in that body's component space: X along the barrel,
	 * Z up. False unless the weapon is in the hand.
	 */
	bool GetSightOnBody(const USkeletalMeshComponent& Body, FTransform& OutSight) const;
	/** How far ahead of that sight what is laid on the target stands (cm): the front post, or the dot in the optic's own window. */
	float GetPostAheadOfSight() const;
	/** An optic is mounted: its window shows a dot. Without one the aim goes over the weapon's own iron sights. */
	bool HasMountedSight() const { return bSightMounted; }

	/** Called on the controlling machine. A remote client predicts locally and sends Server RPCs. */
	void StartFire();
	void StopFire();
	void StartReload();
	/** Ends a reload that runs, on this machine: a heal has been started. No round has moved yet, so none is lost. */
	void CancelReload();
	/** Server: when the reload that runs was asked for, by the server's clock; less than any time without one. */
	double GetReloadAskedAt() const;

	bool CanReload() const;
	/** Nothing to fire and nothing to load: a pull of the trigger only clicks. */
	bool IsOutOfRounds() const;

	const UWeaponDefinition* GetDefinition() const;
	TSubclassOf<UWeaponDefinition> GetDefinitionClass() const { return DefinitionClass; }
	int32 GetMagazineAmmo() const { return MagazineAmmo; }
	int32 GetReserveAmmo() const;
	EWeaponState GetWeaponState() const { return WeaponState; }
	float GetReloadProgress() const;
	float GetEquipDuration() const;
	float GetHolsterDuration() const;

	/**
	 * Current spread half-angle in degrees, including stance and bloom, for a shot fired now. SecondsSinceLastShot is
	 * the shooter's own gap since the previous shot (the server passes the gap between the shooter's timestamps); left
	 * negative, it is taken from this machine's clock. A settled weapon's first shot gets FirstShotSpreadScale.
	 */
	float GetCurrentSpread(double SecondsSinceLastShot = -1.0) const;

	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Resolves one shot (all pellets). Apply damage only with authority. */
	virtual void ExecuteShot(const FWeaponFireContext& Context) PURE_VIRTUAL(AIronveilWeapon::ExecuteShot, );

	/** Cosmetic tracer, and the impact where it hit something (Hit is null for a miss). Never runs on a dedicated server. */
	void PlayShotCosmetics(const FVector& Start, const FVector& End, const FHitResult* Hit) const;

	AIronveilCharacter* GetOwningCharacter() const { return OwningCharacter.Get(); }

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USceneComponent> WeaponRoot;

	/** The model, held in the owner's right hand (the mannequin's HandGrip_R socket). */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> WeaponMesh;

	/** The muzzle flash: two crossed glowing quads along the barrel, turned and sized afresh for each shot. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USceneComponent> MuzzleFlash;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> MuzzleFlashTop;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> MuzzleFlashSide;

	/** Lights the surroundings for the flash's moment. Removed where the renderer is a phone's. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UPointLightComponent> MuzzleLight;

	/** The hand socket the model snaps to. Its pivot is the grip, so no offset is needed. */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FName HandSocket = TEXT("HandGrip_R");

	/**
	 * Shots the server accepts at once beyond the fire rate, in seconds of fire, to absorb packets that arrive
	 * bunched after a lag spike or a resend. The rate is measured on the server clock only: a client's estimate of
	 * the server clock is an average that can drift by most of a second after a server hitch.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Network Validation", meta = (ClampMin = "0.0", Units = "s"))
	float MaxShotBurstSeconds = 0.5f;

	/** The most of a reload the server credits as already done by the time the client's request arrives. */
	UPROPERTY(EditDefaultsOnly, Category = "Network Validation", meta = (ClampMin = "0.0", Units = "s"))
	float MaxClientLatency = 1.f;

	/** A shot arriving this close to the end of the server's reload completes it first, since the client finished earlier. */
	UPROPERTY(EditDefaultsOnly, Category = "Network Validation", meta = (ClampMin = "0.0", Units = "s"))
	float ReloadCompletionGrace = 0.25f;

	/** Slack for frame timing when checking that a client's shot timestamps are spaced by the fire interval. */
	UPROPERTY(EditDefaultsOnly, Category = "Network Validation", meta = (ClampMin = "0.0", Units = "s"))
	float ShotTimingTolerance = 0.02f;

	/** How far a client's shot origin may be from where the server has the shooter's eyes. */
	UPROPERTY(EditDefaultsOnly, Category = "Network Validation", meta = (ClampMin = "0.0", Units = "cm"))
	float MaxShotOriginError = 200.f;

private:
	void AttachToOwner(AIronveilCharacter* InOwner);
	/** The definition's model (or the placeholder block), and where its muzzle is. */
	void ApplyWeaponModel();
	void HandleRefireTimer();
	/** Fires the next round at ShotDueTime, one shot interval after the last. */
	void AwaitNextShot(const UWeaponDefinition& Definition);
	void FireShot();
	bool BuildFireContext(FWeaponFireContext& OutContext) const;
	/**
	 * Third person: the camera finds what the crosshair is on, and the shot leaves the eyes toward it. The server's
	 * origin check and lag compensation then work exactly as for a first-person shot, and the shot cannot go round
	 * a corner the character itself cannot see past.
	 */
	FVector GetAimDirectionFromEyes(const FVector& Eyes, const FVector& CameraLocation, const FVector& CameraDirection) const;
	/** A human player's aim bent by shot assistance (IronveilShotAssist); bots aim with their own error and are never assisted. */
	FVector AssistAim(const FVector& Origin, const FVector& Aim);
	/** Cosmetic: the owner's fire motion, the muzzle flash and the spent case, on every machine that draws the shot. */
	void PlayFireMotion(const FVector& Aim);
	/** The flash and the spent case of a shot. */
	void ShowShotAtWeapon();
	void ShowMuzzleFlash();
	void HideMuzzleFlash();
	void EjectCase() const;
	/** Server: traces and applies the shot, then shows it to every other client. */
	void ResolveShot(const FWeaponFireContext& Context);
	const TCHAR* ValidateShotRequest(const FWeaponShotRequest& Request) const;
	/** Server: takes one shot from the fire-rate budget, refilled on the server clock. False when it is empty. */
	bool ConsumeShotBudget(const UWeaponDefinition& Definition);
	/** Server: how far back to rewind targets for a shot from this weapon's remote owner. */
	double GetLagCompensationSeconds() const;
	void AddBloom();
	void ApplyRecoil();
	/** Eases the shooter's view back by the part of the recoil that settles (FWeaponRecoilStats::RecoveryShare). */
	void SettleRecoil(const UWeaponDefinition& Definition, float DeltaSeconds);
	void BeginReload(float AlreadyElapsed);
	void FinishReload();
	void FinishEquip();
	void ClearTimers();
	/** Cosmetic: over a reload of Duration seconds what it changes goes from the weapon into the left hand and back (FWeaponPresentation::ReloadHandTimes). */
	void StartMagazineChange(float Duration);
	void UpdateMagazineChange();
	void ShowMagazineInHand(bool bInHand);
	/** The weapon whole and nothing in the left hand, however the reload ended. */
	void EndMagazineChange();
	void SetMagazineAmmo(int32 NewAmmo);
	/** Plays Sound at Location (the weapon by default), its pitch varied a little so repeats never sound identical. */
	void PlaySound(const TSoftObjectPtr<USoundBase>& Sound) const;
	void PlaySoundAt(const TSoftObjectPtr<USoundBase>& Sound, const FVector& Location, float Volume = 1.f) const;
	/** A shot's sound: quieter through a suppressor. */
	void PlayFireSound() const;
	/** The trigger pulled with nothing to fire or reload: a click. */
	void PlayDryFire() const;
	bool ShouldPlayCosmetics() const;
	/** True where the equip and reload timers run: the server, and the owning client, which predicts them. */
	bool RunsWeaponStateLocally() const;
	double GetServerTime() const;
	FVector GetMuzzleLocation() const;
	/** The barrel, as drawn, points along Aim: it does not yet when the first shot turns the shooter to fight. */
	bool PointsAlong(const FVector& Aim) const;
	/** Where a shot along Aim is seen to leave from: the drawn muzzle, or where it will be once the weapon points there. */
	FVector GetShotStart(const FVector& Aim);
	UEquipmentComponent* GetEquipment() const;

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerFireShot(const FWeaponShotRequest& Request);

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerReload(double ClientTimestamp);

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastShotCosmetics(FVector_NetQuantize10 ViewOrigin, FVector_NetQuantizeNormal AimDirection, float SpreadDegrees, int32 Seed);

	UFUNCTION()
	void OnRep_ServerAmmo();

	UFUNCTION()
	void OnRep_Attachments();

	/** The product of one multiplier over every attachment on it. */
	float AttachmentProduct(float UAttachmentDefinition::*Multiplier) const;
	/** Shows the attachments' models on the weapon (sight on top, suppressor at the muzzle, grip underneath). */
	void ApplyAttachmentModels();
	/** The optic at its true size, or at its size at the eye (UAttachmentDefinition::ScaleAtEye), and where its window is then. */
	void SizeMountedSight();

	/** Other players' reloads arrive only as this state, so their reload motion starts here. */
	UFUNCTION()
	void OnRep_WeaponState();

	UPROPERTY(Replicated)
	TSubclassOf<UWeaponDefinition> DefinitionClass;

	/** At most one per attachment slot; everyone sees them, and the owner's magazine and spread depend on them. */
	UPROPERTY(ReplicatedUsing = OnRep_Attachments)
	TArray<TSubclassOf<UAttachmentDefinition>> Attachments;

	/** The attachments' models, made as needed and attached to WeaponMesh. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> AttachmentMeshes;

	/** Server: mirrors MagazineAmmo for the owner. */
	UPROPERTY(ReplicatedUsing = OnRep_ServerAmmo)
	FWeaponAmmoState ServerAmmo;

	/** Skips the owner, who predicts its own state. */
	UPROPERTY(ReplicatedUsing = OnRep_WeaponState)
	EWeaponState WeaponState = EWeaponState::Equipping;

	/** The weapon's model, the same without its magazine, and the magazine: loaded together, so that no reload waits for them. */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> WholeModel;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> OpenModel;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> ReloadModel;
	/** The magazine in the left hand: made for the weapon's first reload, drawn only while a hand has it. */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> HandMagazine;

	/** The muzzle in WeaponMesh's space: the far end of the model's long axis from the grip. */
	FVector LocalMuzzle = FVector(25.f, 0.f, 0.f);
	/** The spent case each shot throws out, loaded with the model so that the first shot already has it. */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CaseModel;
	/** What the eye looks over or through, in WeaponMesh's space: the mounted sight's window, or the iron sights' line. */
	FVector LocalSight = FVector::ZeroVector;
	bool bSightMounted = false;
	/** The optic on the rail, for as long as there is one: its foot in WeaponMesh's space, its window from there at its true size, and its size at the eye. */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> MountedSight;
	FVector SightFoot = FVector::ZeroVector;
	FVector SightWindow = FVector::ZeroVector;
	float SightScaleAtEye = 1.f;
	/** The player of this machine looks over this weapon. */
	bool bAtEye = false;
	/** The muzzle flash's resting orientation in WeaponMesh's space (its Y along the barrel); each shot spins it about the barrel. */
	FQuat MuzzleFlashRest = FQuat::Identity;

	/** The muzzle from the shooter's eyes, along the aim, to its right and up, as the last shot had it; zero before the first. */
	FVector AimedMuzzle = FVector::ZeroVector;
	/** A shot whose flash waits for the barrel to come round to it (Tick): where it went, and when the flash comes in any case. */
	FVector LateShotAim = FVector::ZeroVector;
	double LateShotUntil = 0.0;

	TWeakObjectPtr<AIronveilCharacter> OwningCharacter;

	FTimerHandle RefireTimer;
	FTimerHandle ReloadTimer;
	FTimerHandle EquipTimer;
	FTimerHandle MuzzleFlashTimer;
	FTimerHandle MagazineTimer;
	/** When the reload shown began, and the seconds FWeaponPresentation::ReloadHandTimes are shares of. */
	double MagazineChangeStart = 0.0;
	float MagazineChangeSeconds = 0.f;

	/** Authoritative on the server; the owning client's predicted value otherwise. */
	int32 MagazineAmmo = 0;

	double LastShotTime = -1000.0;
	/** When the next round of a burst is due. A frame that comes later fires it then, and the round after keeps to the beat. */
	double ShotDueTime = 0.0;
	double ReloadStartTime = 0.0;
	/** The enemy shot assistance last bent toward, on the machine resolving or predicting the shots. */
	FShotAssistMemory ShotAssistMemory;
	float CurrentBloom = 0.f;
	/** Rounds since the spread last came to rest (FWeaponAccuracyStats::SteadyShots). The shooter and the server count alike. */
	int32 BurstRounds = 0;
	/** On the shooter's own machine: how much of the recoil's kick is still to settle back (degrees). */
	FRotator RecoilToSettle = FRotator::ZeroRotator;
	int32 ShotCounter = 0;
	int32 BurstShotsRemaining = 0;
	bool bTriggerHeld = false;
	/** The trigger was pulled and has fired nothing yet: that round comes even if the finger is off again by then. */
	bool bShotOwed = false;

	// Server only, for validating a remote client's requests.
	double LastAcceptedShotTimestamp = -1000.0;
	double ReloadEndServerTime = 0.0;
	double ShotBudget = 0.0;
	double ShotBudgetTime = 0.0;
};
