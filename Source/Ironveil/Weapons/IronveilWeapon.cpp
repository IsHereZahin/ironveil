#include "Weapons/IronveilWeapon.h"

#include "AnimationRuntime.h"
#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "CollisionQueryParams.h"
#include "Combat/LagCompensation.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IronveilCollision.h"
#include "Core/IronveilLog.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Core/IronveilSettings.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Perception/AISense_Hearing.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "Items/AttachmentDefinition.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/ShotEffectsSubsystem.h"
#include "Weapons/WeaponDefinition.h"
#include "Weapons/WeaponEffects.h"

namespace
{
	/** Further off the aim than this the barrel, as drawn, is not where the shot goes. */
	constexpr float PointsAlongDegrees = 15.f;
	/** The longest a shot's flash waits for the body and the weapon: in the picture drawn then both have come round to the aim. */
	constexpr double LateShotSeconds = 0.03;
	/** The grip of a weapon held up to the eye, from there: along the aim, to its right and up (cm). */
	const FVector UnseenMuzzle(28.0, 8.0, -8.0);

	/** Each playback of a weapon sound is pitched up or down by up to this share, so repeats never sound identical. */
	constexpr float SoundPitchVariation = 0.04f;

	/** Below this speed a character counts as standing still for spread (drift, a slow turn on the spot). */
	constexpr float MovingSpreadSpeedThreshold = 50.f;

	/** The server never judges a client's shot with less than this share of its own spread for the weapon. */
	constexpr float MinTrustedSpreadFraction = 0.6f;

	/** Above any spread a weapon can reach; a larger claim is a corrupt request. */
	constexpr float MaxClaimedSpreadDegrees = 30.f;

	/**
	 * How much moving widens the spread: nothing standing still, rising with speed to MovingMultiplier at a run, then
	 * on to SprintMultiplier at a full sprint. The speeds are the character's own (its walk-speed cap and sprint speed).
	 */
	float GetMovementSpreadMultiplier(const AIronveilCharacter& Character, const FWeaponAccuracyStats& Accuracy)
	{
		const float Speed = Character.GetVelocity().Size2D();
		if (Speed <= MovingSpreadSpeedThreshold)
		{
			return 1.f;
		}
		const UIronveilCharacterMovementComponent* Movement = Character.GetIronveilMovement();
		const float RunSpeed = Movement ? FMath::Max(Movement->MaxWalkSpeed, 1.f) : 500.f;
		const float SprintSpeed = Movement ? FMath::Max(Movement->SprintSpeed, RunSpeed + 1.f) : 850.f;
		if (Speed <= RunSpeed)
		{
			return FMath::Lerp(1.f, Accuracy.MovingMultiplier, Speed / RunSpeed);
		}
		const float TowardSprint = FMath::Clamp((Speed - RunSpeed) / (SprintSpeed - RunSpeed), 0.f, 1.f);
		return FMath::Lerp(Accuracy.MovingMultiplier, Accuracy.SprintMultiplier, TowardSprint);
	}

	/** The placeholder block: a 50 cm long bar, used when a definition has no model. */
	const FVector PlaceholderScale(0.5f, 0.06f, 0.1f);
	/** Where the placeholder block sits on a body without the hand socket. */
	const FVector PlaceholderOffset(30.f, 22.f, 18.f);

	/**
	 * Aim points closer than this to the eyes (a wall at the shooter's shoulder) are not trusted for direction; the
	 * camera's own direction is used instead.
	 */
	constexpr float MinAimPointDistance = 100.f;
	/** The eyes-to-aim-point direction may bend at most this far (cosine of ~60 degrees) from the camera's. */
	constexpr float MinAimAgreement = 0.5f;

	/** The far end of the model's longest axis, measured from its pivot (the grip), and which way the barrel points. */
	FVector FindMuzzle(const UStaticMesh& Mesh, FVector& OutBarrel)
	{
		const FBox Bounds = Mesh.GetBoundingBox();
		const FVector Size = Bounds.GetSize();
		const int32 Axis = (Size.X >= Size.Y && Size.X >= Size.Z) ? 0 : (Size.Y >= Size.Z ? 1 : 2);
		const bool bPositive = FMath::Abs(Bounds.Max[Axis]) >= FMath::Abs(Bounds.Min[Axis]);
		FVector Muzzle = Bounds.GetCenter();
		Muzzle[Axis] = bPositive ? Bounds.Max[Axis] : Bounds.Min[Axis];
		OutBarrel = FVector::ZeroVector;
		OutBarrel[Axis] = bPositive ? 1.0 : -1.0;
		return Muzzle;
	}

	// Where things go on a weapon's model, and where the eye looks on it and on a sight. A model without a socket is
	// measured by its bounds instead.
	const FName MuzzleSocket(TEXT("Muzzle"));
	const FName SightMountSocket(TEXT("SightMount"));
	const FName GripSocket(TEXT("Grip"));
	const FName SightSocket(TEXT("Sight"));
	/** The front post stands so far of the way from the rear sight to the muzzle: 0.67 on the marksman's rifle to 0.9 on the pistol, within 4 cm of this on all. */
	constexpr double FrontPostShare = 0.72;

	FVector SocketOr(const UStaticMesh& Mesh, FName Socket, const FVector& Fallback)
	{
		const UStaticMeshSocket* Found = Mesh.FindSocket(Socket);
		return Found ? Found->RelativeLocation : Fallback;
	}

	/** Out of its own player's sight it keeps its shadow, as the body does; put away it has none. */
	void KeepShadowWhileUnseen(UStaticMeshComponent& Mesh)
	{
		Mesh.SetCastHiddenShadow(Mesh.bOwnerNoSee && Mesh.GetVisibleFlag());
	}

	// The muzzle flash, in the model's own size (before WorldMeshScale).
	constexpr float MuzzleFlashLength = 26.f;
	constexpr float MuzzleFlashWidth = 16.f;
	constexpr float MuzzleFlashSeconds = 0.045f;
	/** Each flash is sized at random within this share either way, so no two look alike. */
	constexpr float MuzzleFlashSizeVariation = 0.2f;
	/** Spent cases only appear this close to the viewer: they are tiny further off, and a phone has many shooters to draw. */
	constexpr float CaseViewDistance = 1500.f;
	/** A magazine in a hand is not made out from farther off, sight or no sight. */
	constexpr float MagazineViewDistance = 6000.f;
	/** How often a reload looks whether the magazine is in the hand (seconds). */
	constexpr float MagazineChangeStep = 0.03f;
	const FName LeftHandBone(TEXT("hand_l"));
	/** Where cases leave the model: this share of the way from the grip to the muzzle, and this far above the barrel line. */
	constexpr float CasePortAlongBarrel = 0.25f;
	constexpr float CasePortAbove = 5.f;

	TAutoConsoleVariable<int32> CVarLagCompensation(
		TEXT("ironveil.LagCompensation"),
		1,
		TEXT("1 (default): the server rewinds targets' hitboxes to what a remote shooter saw. 0: trace against current positions (for comparison tests)."),
		ECVF_Cheat);

	/** Knuth multiplicative hash: well-spread seeds from a simple counter both sides can track. */
	int32 MakeShotSeed(int32 ShotId)
	{
		return static_cast<int32>(static_cast<uint32>(ShotId) * 2654435761u);
	}
}

AIronveilWeapon::AIronveilWeapon()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	// Attached to its owner, so its own movement never needs replicating.
	SetReplicatingMovement(false);
	// Relevant wherever its owner is, in hand or carried.
	bNetUseOwnerRelevancy = true;

	WeaponRoot = CreateDefaultSubobject<USceneComponent>(TEXT("WeaponRoot"));
	SetRootComponent(WeaponRoot);

	WeaponMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WeaponMesh"));
	WeaponMesh->SetupAttachment(WeaponRoot);
	WeaponMesh->SetStaticMesh(IronveilPlaceholderArt::Cube());
	WeaponMesh->SetRelativeScale3D(PlaceholderScale);
	IronveilPlaceholderArt::MakeCosmetic(WeaponMesh);

	// The flash's frame has Y along the barrel: the top quad lies flat (XY), the side quad stands up (YZ).
	MuzzleFlash = CreateDefaultSubobject<USceneComponent>(TEXT("MuzzleFlash"));
	MuzzleFlash->SetupAttachment(WeaponMesh);
	MuzzleFlashTop = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MuzzleFlashTop"));
	MuzzleFlashTop->SetupAttachment(MuzzleFlash);
	MuzzleFlashSide = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MuzzleFlashSide"));
	MuzzleFlashSide->SetupAttachment(MuzzleFlash);
	MuzzleFlashSide->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));
	for (UStaticMeshComponent* Quad : { MuzzleFlashTop.Get(), MuzzleFlashSide.Get() })
	{
		Quad->SetStaticMesh(IronveilPlaceholderArt::Plane());
		Quad->SetRelativeLocation(FVector(0.f, MuzzleFlashLength * 0.5f, 0.f));
		Quad->SetRelativeScale3D(FVector(MuzzleFlashWidth, MuzzleFlashLength, IronveilPlaceholderArt::BasicShapeSize) / IronveilPlaceholderArt::BasicShapeSize);
		Quad->SetCastShadow(false);
		IronveilPlaceholderArt::MakeCosmetic(Quad);
	}
	MuzzleLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("MuzzleLight"));
	MuzzleLight->SetupAttachment(MuzzleFlash);
	MuzzleLight->SetRelativeLocation(FVector(0.f, MuzzleFlashLength * 0.5f, 0.f));
	MuzzleLight->SetIntensity(6000.f);
	MuzzleLight->SetAttenuationRadius(350.f);
	MuzzleLight->SetLightColor(FLinearColor(1.f, 0.72f, 0.42f));
	MuzzleLight->SetCastShadows(false);
	// It lights what is round the muzzle; its reflection in the weapon's own fine grain was a sprinkle of white dots.
	MuzzleLight->SetSpecularScale(0.f);
	// Each part is hidden itself: in a constructor the children are not attached yet, so hiding the parent with its
	// children would reach none of them (the flash glowed from spawn until the first shot).
	for (USceneComponent* Part : { MuzzleFlash.Get(), static_cast<USceneComponent*>(MuzzleFlashTop.Get()),
		static_cast<USceneComponent*>(MuzzleFlashSide.Get()), static_cast<USceneComponent*>(MuzzleLight.Get()) })
	{
		Part->SetVisibility(false);
	}
}

void AIronveilWeapon::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AIronveilWeapon, DefinitionClass);
	DOREPLIFETIME(AIronveilWeapon, Attachments);
	DOREPLIFETIME_CONDITION(AIronveilWeapon, WeaponState, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(AIronveilWeapon, ServerAmmo, COND_OwnerOnly);
}

void AIronveilWeapon::InitializeFromDefinition(TSubclassOf<UWeaponDefinition> InDefinition)
{
	DefinitionClass = InDefinition;
	if (GetDefinition())
	{
		SetMagazineAmmo(GetMagazineSize());
	}
}

void AIronveilWeapon::SetAttachments(const TArray<TSubclassOf<UAttachmentDefinition>>& NewAttachments)
{
	if (!HasAuthority() || NewAttachments == Attachments)
	{
		return;
	}
	Attachments = NewAttachments;
	// A magazine taken off: the rounds that no longer fit go back to the inventory.
	const UWeaponDefinition* Definition = GetDefinition();
	const int32 Extra = MagazineAmmo - GetMagazineSize();
	if (Definition && Extra > 0)
	{
		SetMagazineAmmo(GetMagazineSize());
		if (UEquipmentComponent* Equipment = GetEquipment())
		{
			Equipment->ReturnReserveAmmo(Definition->AmmoType, Extra);
		}
	}
	OnRep_Attachments();
}

const UAttachmentDefinition* AIronveilWeapon::GetAttachment(EAttachmentSlot Slot) const
{
	for (const TSubclassOf<UAttachmentDefinition>& Attachment : Attachments)
	{
		const UAttachmentDefinition* Definition = Attachment ? GetDefault<UAttachmentDefinition>(Attachment) : nullptr;
		if (Definition && Definition->Slot == Slot)
		{
			return Definition;
		}
	}
	return nullptr;
}

float AIronveilWeapon::AttachmentProduct(float UAttachmentDefinition::*Multiplier) const
{
	float Product = 1.f;
	for (const TSubclassOf<UAttachmentDefinition>& Attachment : Attachments)
	{
		if (const UAttachmentDefinition* Definition = Attachment ? GetDefault<UAttachmentDefinition>(Attachment) : nullptr)
		{
			Product *= Definition->*Multiplier;
		}
	}
	return Product;
}

int32 AIronveilWeapon::GetMagazineSize() const
{
	const UWeaponDefinition* Definition = GetDefinition();
	if (!Definition)
	{
		return 0;
	}
	return FMath::Max(FMath::RoundToInt(Definition->Firing.MagazineSize * AttachmentProduct(&UAttachmentDefinition::MagazineMultiplier)), 1);
}

const TArray<float>& AIronveilWeapon::GetZoomLevels() const
{
	static const TArray<float> NoZoom;
	const UAttachmentDefinition* Sight = GetAttachment(EAttachmentSlot::Sight);
	if (Sight && Sight->ZoomLevels.Num() > 0)
	{
		return Sight->ZoomLevels;
	}
	const UWeaponDefinition* Definition = GetDefinition();
	return Definition ? Definition->Presentation.ScopeZoomLevels : NoZoom;
}

bool AIronveilWeapon::IsSuppressed() const
{
	const UAttachmentDefinition* Muzzle = GetAttachment(EAttachmentSlot::Muzzle);
	return Muzzle && Muzzle->bSuppressor;
}

void AIronveilWeapon::OnRep_Attachments()
{
	// The magazine on the owner's screen follows a changed size at once; the server's ammo state confirms it.
	if (!HasAuthority() && MagazineAmmo > GetMagazineSize())
	{
		SetMagazineAmmo(GetMagazineSize());
	}
	ApplyAttachmentModels();
}

void AIronveilWeapon::ApplyAttachmentModels()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	for (UStaticMeshComponent* Mesh : AttachmentMeshes)
	{
		if (Mesh)
		{
			Mesh->DestroyComponent();
		}
	}
	AttachmentMeshes.Reset();
	bSightMounted = false;
	MountedSight = nullptr;
	const UStaticMesh* Model = WeaponMesh->GetStaticMesh();
	if (!Model)
	{
		return;
	}
	// The barrel runs along +Y from the grip at the pivot.
	const FBox Bounds = Model->GetBoundingBox();
	const float Length = Bounds.Max.Y;
	// The iron sights are the highest thing on a bare weapon; the eye looks along them, just under their tips.
	LocalSight = SocketOr(*Model, SightSocket, FVector(0.f, Length * 0.05f, Bounds.Max.Z - 0.5f));
	for (const TSubclassOf<UAttachmentDefinition>& Attachment : Attachments)
	{
		const UAttachmentDefinition* Definition = Attachment ? GetDefault<UAttachmentDefinition>(Attachment) : nullptr;
		UStaticMesh* Mounted = Definition ? Definition->MountedModel.LoadSynchronous() : nullptr;
		if (!Mounted)
		{
			continue;
		}
		FVector Spot;
		switch (Definition->Slot)
		{
		case EAttachmentSlot::Sight: Spot = SocketOr(*Model, SightMountSocket, FVector(0.f, Length * 0.3f, Bounds.Max.Z)); break;
		case EAttachmentSlot::Muzzle: Spot = LocalMuzzle; break;
		case EAttachmentSlot::Grip: Spot = SocketOr(*Model, GripSocket, FVector(0.f, Length * 0.55f, Bounds.Min.Z * 0.35f)); break;
		default: continue;
		}
		if (Definition->Slot == EAttachmentSlot::Sight)
		{
			// Built along X, mounted along +Y: its own window, turned with it.
			const FBox SightBounds = Mounted->GetBoundingBox();
			const FVector Window = SocketOr(*Mounted, SightSocket, FVector(SightBounds.Min.X, 0.f, FMath::Lerp(SightBounds.Min.Z, SightBounds.Max.Z, 0.62)));
			SightFoot = Spot;
			SightWindow = FRotator(0.f, 90.f, 0.f).RotateVector(Window);
			SightScaleAtEye = Definition->ScaleAtEye;
			bSightMounted = true;
		}
		UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(this);
		Mesh->SetStaticMesh(Mounted);
		IronveilPlaceholderArt::MakeCosmetic(Mesh);
		Mesh->SetupAttachment(WeaponMesh);
		// The attachment models are built lying along X; on the weapon they run along its barrel (+Y).
		Mesh->SetRelativeLocationAndRotation(Spot, FRotator(0.f, 90.f, 0.f));
		Mesh->SetVisibility(WeaponMesh->IsVisible());
		Mesh->SetOwnerNoSee(WeaponMesh->bOwnerNoSee);
		KeepShadowWhileUnseen(*Mesh);
		Mesh->RegisterComponent();
		AttachmentMeshes.Add(Mesh);
		if (Definition->Slot == EAttachmentSlot::Sight)
		{
			MountedSight = Mesh;
			SizeMountedSight();
		}
	}
}

void AIronveilWeapon::SizeMountedSight()
{
	if (MountedSight)
	{
		const float Scale = bAtEye ? SightScaleAtEye : 1.f;
		MountedSight->SetRelativeScale3D(FVector(Scale));
		LocalSight = SightFoot + SightWindow * Scale;
	}
}

const UWeaponDefinition* AIronveilWeapon::GetDefinition() const
{
	return DefinitionClass ? GetDefault<UWeaponDefinition>(DefinitionClass) : nullptr;
}

void AIronveilWeapon::BeginPlay()
{
	Super::BeginPlay();

	if (ShouldPlayCosmetics())
	{
		ApplyWeaponModel();
		// A phone's renderer pays for every dynamic light; the flash alone is enough there.
		if (GetWorld()->GetFeatureLevel() < ERHIFeatureLevel::SM5)
		{
			MuzzleLight->DestroyComponent();
			MuzzleLight = nullptr;
		}
	}
	// Shown once the owner's UWeaponCarryComponent places it, so it never flashes up at the spawn point.
	SetModelShown(false);
}

void AIronveilWeapon::ApplyWeaponModel()
{
	const UWeaponDefinition* Definition = GetDefinition();
	UStaticMesh* Model = Definition ? Definition->Presentation.WorldMesh.LoadSynchronous() : nullptr;
	if (Model)
	{
		WeaponMesh->SetStaticMesh(Model);
		WeaponMesh->SetRelativeScale3D(FVector(Definition->Presentation.WorldMeshScale));
	}
	else
	{
		IronveilPlaceholderArt::Tint(WeaponMesh, Definition ? Definition->Presentation.PlaceholderColor : FLinearColor::Black);
	}
	FVector Barrel = FVector::YAxisVector;
	if (const UStaticMesh* Shown = WeaponMesh->GetStaticMesh())
	{
		LocalMuzzle = SocketOr(*Shown, MuzzleSocket, FindMuzzle(*Shown, Barrel));
	}
	CaseModel = Definition ? Definition->Presentation.CaseMesh.LoadSynchronous() : nullptr;
	WholeModel = Model;
	OpenModel = Definition ? Definition->Presentation.OpenMesh.LoadSynchronous() : nullptr;
	ReloadModel = Definition ? Definition->Presentation.ReloadMesh.LoadSynchronous() : nullptr;
	// The attachments can arrive before the model does.
	ApplyAttachmentModels();

	// The flash sits on the muzzle, its Y along the barrel and its Z the model's up (or X for a model built upright).
	UMaterialInterface* FlashLook = IronveilWeaponEffects::MuzzleFlashMaterial();
	const FVector Up = FMath::Abs(Barrel.Z) > 0.5 ? FVector::XAxisVector : FVector::ZAxisVector;
	MuzzleFlashRest = FRotationMatrix::MakeFromYZ(Barrel, Up).ToQuat();
	MuzzleFlash->SetRelativeLocationAndRotation(LocalMuzzle, MuzzleFlashRest);
	MuzzleFlashTop->SetMaterial(0, FlashLook);
	MuzzleFlashSide->SetMaterial(0, FlashLook);
}

void AIronveilWeapon::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearTimers();
	Super::EndPlay(EndPlayReason);
}

void AIronveilWeapon::AttachToOwner(AIronveilCharacter* InOwner)
{
	// The actor rides with its owner; the model is placed on the body by the owner's UWeaponCarryComponent. Nothing
	// places it on a dedicated server, which draws no body, so there it stays at the weapon's root.
	OwningCharacter = InOwner;
	AttachToActor(InOwner, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	ApplyViewpoint(InOwner->IsBodyHiddenFromPlayer(), InOwner->IsAimingOverSight());
}

void AIronveilWeapon::OnHolstered(AIronveilCharacter* InOwner)
{
	if (InOwner)
	{
		AttachToOwner(InOwner);
		OnUnequipped();
	}
}

void AIronveilWeapon::OnEquipped(AIronveilCharacter* InOwner, float DrawDelay)
{
	if (!InOwner)
	{
		return;
	}

	AttachToOwner(InOwner);
	InOwner->HandleWeaponEquipped(*this);

	if (RunsWeaponStateLocally())
	{
		WeaponState = EWeaponState::Equipping;
		const float ReadyIn = FMath::Max(DrawDelay, 0.f) + GetEquipDuration();
		if (ReadyIn > 0.f)
		{
			GetWorldTimerManager().SetTimer(EquipTimer, this, &ThisClass::FinishEquip, ReadyIn, false);
		}
		else
		{
			FinishEquip();
		}
	}
}

void AIronveilWeapon::PlaceInHand(USkeletalMeshComponent& Body)
{
	// A body without the socket keeps the placeholder block in front of it.
	if (Body.DoesSocketExist(HandSocket))
	{
		WeaponMesh->AttachToComponent(&Body, FAttachmentTransformRules::SnapToTargetNotIncludingScale, HandSocket);
	}
	else
	{
		WeaponMesh->AttachToComponent(WeaponRoot, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		WeaponMesh->SetRelativeLocation(PlaceholderOffset);
	}
	SetModelShown(true);
}

void AIronveilWeapon::PlaceAtCarrySpot(USkeletalMeshComponent& Body)
{
	const UWeaponDefinition* Definition = GetDefinition();
	FName Bone;
	FTransform Spot;
	if (!Definition || !GetCarrySpot(Body, Bone, Spot))
	{
		SetModelShown(false);
		return;
	}

	// Location and rotation only: the model keeps its own scale (FWeaponPresentation::WorldMeshScale).
	WeaponMesh->AttachToComponent(&Body, FAttachmentTransformRules::SnapToTargetNotIncludingScale, Bone);
	WeaponMesh->SetRelativeLocationAndRotation(Spot.GetLocation(), Spot.GetRotation());
	const FName BodyPart = Definition->Presentation.CarriedBodyPart;
	SetModelShown(BodyPart.IsNone() || Body.GetMaterialIndex(BodyPart) == INDEX_NONE);
}

bool AIronveilWeapon::GetCarrySpot(const USkeletalMeshComponent& Body, FName& OutBone, FTransform& OutRelativeToBone) const
{
	const UWeaponDefinition* Definition = GetDefinition();
	const USkinnedAsset* BodyAsset = Body.GetSkinnedAsset();
	if (!Definition || !BodyAsset || Definition->Presentation.CarryBone.IsNone())
	{
		return false;
	}
	const FReferenceSkeleton& Bones = BodyAsset->GetRefSkeleton();
	const int32 BoneIndex = Bones.FindBoneIndex(Definition->Presentation.CarryBone);
	if (BoneIndex == INDEX_NONE)
	{
		return false;
	}

	// The spot is authored on the rest pose; held relative to its bone, it then moves with the body.
	const FTransform BoneAtRest = FAnimationRuntime::GetComponentSpaceTransformRefPose(Bones, BoneIndex);
	OutBone = Definition->Presentation.CarryBone;
	OutRelativeToBone = Definition->Presentation.CarryTransform.GetRelativeTransform(BoneAtRest);
	return true;
}

void AIronveilWeapon::SetModelShown(bool bShown)
{
	// Whatever moves or hides the weapon ends a reload: put away, handed on or dropped by the dead, it is whole.
	EndMagazineChange();
	// The component's visibility, not the actor's hidden flag: that one replicates, and each machine times the
	// switches it draws itself.
	WeaponMesh->SetVisibility(bShown);
	KeepShadowWhileUnseen(*WeaponMesh);
	for (UStaticMeshComponent* Mesh : AttachmentMeshes)
	{
		if (Mesh)
		{
			Mesh->SetVisibility(bShown);
			KeepShadowWhileUnseen(*Mesh);
		}
	}
}

FVector AIronveilWeapon::GetLeftHandShift(const USkeletalMeshComponent& Body) const
{
	const UWeaponDefinition* Definition = GetDefinition();
	const USkeletalMeshSocket* Socket = Body.GetSocketByName(HandSocket);
	if (!Definition || !Socket)
	{
		return FVector::ZeroVector;
	}
	FVector Shift = Definition->Presentation.LeftHandShift;
	if (const UAttachmentDefinition* Grip = GetAttachment(EAttachmentSlot::Grip))
	{
		Shift.Z -= Grip->HandDrop;
	}
	// The model lies in the socket just as it was made (PlaceInHand), so the socket's own turn is all there is between them.
	return Socket->RelativeRotation.RotateVector(Shift);
}

bool AIronveilWeapon::GetSightOnBody(const USkeletalMeshComponent& Body, FTransform& OutSight) const
{
	if (WeaponMesh->GetAttachParent() != &Body || WeaponMesh->GetAttachSocketName() != HandSocket)
	{
		return false;
	}
	const FTransform SightOnWeapon(FRotationMatrix::MakeFromXZ(FVector::YAxisVector, FVector::ZAxisVector).ToQuat(), LocalSight);
	// By way of the socket: when the body asks, its bones have just moved and what hangs on them has not followed yet.
	OutSight = SightOnWeapon * WeaponMesh->GetRelativeTransform() * Body.GetSocketTransform(HandSocket, RTS_Component);
	OutSight.RemoveScaling();
	return true;
}

float AIronveilWeapon::GetPostAheadOfSight() const
{
	return bSightMounted ? 0.f : static_cast<float>((LocalMuzzle.Y - LocalSight.Y) * FrontPostShare);
}

void AIronveilWeapon::ApplyViewpoint(bool bHiddenFromOwner, bool bInAtEye)
{
	if (bAtEye != bInAtEye)
	{
		bAtEye = bInAtEye;
		SizeMountedSight();
	}
	WeaponMesh->SetOwnerNoSee(bHiddenFromOwner);
	KeepShadowWhileUnseen(*WeaponMesh);
	// What is mounted on the weapon goes with it: left in view, a sight and a suppressor hang in the air.
	for (UStaticMeshComponent* Mesh : AttachmentMeshes)
	{
		if (Mesh)
		{
			Mesh->SetOwnerNoSee(bHiddenFromOwner);
			KeepShadowWhileUnseen(*Mesh);
		}
	}
	if (HandMagazine)
	{
		HandMagazine->SetOwnerNoSee(bHiddenFromOwner);
		KeepShadowWhileUnseen(*HandMagazine);
	}
	MuzzleFlashTop->SetOwnerNoSee(bHiddenFromOwner);
	MuzzleFlashSide->SetOwnerNoSee(bHiddenFromOwner);
}

void AIronveilWeapon::OnUnequipped()
{
	ClearTimers();
	EndMagazineChange();
	bTriggerHeld = false;
	bShotOwed = false;
	// An interrupted reload never took ammo from the inventory, so nothing needs refunding.
	WeaponState = EWeaponState::Equipping;
}

void AIronveilWeapon::FinishEquip()
{
	if (WeaponState != EWeaponState::Equipping)
	{
		return;
	}

	WeaponState = EWeaponState::Idle;
	if (bTriggerHeld)
	{
		StartFire();
	}
}

void AIronveilWeapon::StartFire()
{
	bTriggerHeld = true;

	const UWeaponDefinition* Definition = GetDefinition();
	if (!Definition || WeaponState != EWeaponState::Idle)
	{
		// Equip/reload completion resumes firing while the trigger is still held.
		return;
	}
	bShotOwed = true;
	if (GetWorldTimerManager().IsTimerActive(RefireTimer))
	{
		return;
	}

	if (MagazineAmmo < Definition->Firing.AmmoPerShot)
	{
		if (!CanReload())
		{
			PlayDryFire();
		}
		StartReload();
		return;
	}

	BurstShotsRemaining = Definition->Firing.FireMode == EWeaponFireMode::Burst ? Definition->Firing.BurstCount : 1;

	// Respect fire rate even when the trigger is tapped faster than the weapon cycles.
	if (LastShotTime + Definition->Firing.GetShotInterval() > GetWorld()->GetTimeSeconds())
	{
		AwaitNextShot(*Definition);
	}
	else
	{
		ShotDueTime = GetWorld()->GetTimeSeconds();
		HandleRefireTimer();
	}
}

void AIronveilWeapon::AwaitNextShot(const UWeaponDefinition& Definition)
{
	ShotDueTime = LastShotTime + Definition.Firing.GetShotInterval();
	// At the least the next frame: a frame never fires twice.
	const double Wait = FMath::Max(ShotDueTime - GetWorld()->GetTimeSeconds(), UE_DOUBLE_KINDA_SMALL_NUMBER);
	GetWorldTimerManager().SetTimer(RefireTimer, this, &ThisClass::HandleRefireTimer, static_cast<float>(Wait), false);
}

void AIronveilWeapon::StopFire()
{
	// Bursts finish on their own; full-auto stops at the next cycle, but a tap always gets its round (bShotOwed).
	bTriggerHeld = false;
}

void AIronveilWeapon::HandleRefireTimer()
{
	const UWeaponDefinition* Definition = GetDefinition();
	if (!Definition || WeaponState != EWeaponState::Idle)
	{
		return;
	}

	const FWeaponFiringStats& Firing = Definition->Firing;
	if (Firing.FireMode == EWeaponFireMode::FullAuto && !bTriggerHeld && !bShotOwed)
	{
		return;
	}
	bShotOwed = false;
	if (MagazineAmmo < Firing.AmmoPerShot)
	{
		StartReload();
		return;
	}

	FireShot();

	bool bKeepFiring = false;
	switch (Firing.FireMode)
	{
	case EWeaponFireMode::SemiAuto:
		break;
	case EWeaponFireMode::Burst:
		bKeepFiring = --BurstShotsRemaining > 0;
		break;
	case EWeaponFireMode::FullAuto:
		bKeepFiring = bTriggerHeld;
		break;
	}

	if (MagazineAmmo < Firing.AmmoPerShot)
	{
		StartReload();
		return;
	}
	if (bKeepFiring)
	{
		AwaitNextShot(*Definition);
	}
}

void AIronveilWeapon::FireShot()
{
	const UWeaponDefinition* Definition = GetDefinition();

	FWeaponFireContext Context;
	if (!Definition || !BuildFireContext(Context))
	{
		return;
	}

	++ShotCounter;
	Context.Seed = MakeShotSeed(ShotCounter);
	SetMagazineAmmo(MagazineAmmo - Definition->Firing.AmmoPerShot);
	// The shot counts from when it was due, not from the frame that got to it: at 60 frames a second a rifle would otherwise
	// lose a frame on every round, and a slower phone would fire a slower gun.
	const double Late = FMath::Clamp(GetWorld()->GetTimeSeconds() - ShotDueTime, 0.0, static_cast<double>(Definition->Firing.GetShotInterval()));
	LastShotTime = GetWorld()->GetTimeSeconds() - Late;

	// A remote client sends the aim as it was, so the server decides any assistance itself.
	const FVector UnassistedAim = Context.AimDirection;
	Context.AimDirection = AssistAim(Context.ViewOrigin, UnassistedAim);
	Context.MuzzleLocation = GetShotStart(Context.AimDirection);
	if (HasAuthority())
	{
		ServerAmmo.LastProcessedShotId = ShotCounter;
		ResolveShot(Context);
	}
	else
	{
		// Predicted: draw the shot now and let the server decide what it hit.
		ExecuteShot(Context);

		FWeaponShotRequest Request;
		Request.Timestamp = GetServerTime() - Late;
		Request.ViewOrigin = Context.ViewOrigin;
		Request.AimDirection = UnassistedAim;
		Request.ShotId = ShotCounter;
		Request.SpreadDegrees = Context.SpreadDegrees;
		ServerFireShot(Request);
	}

	// Bloom is added after the shot so the first round of a burst always uses the base spread.
	AddBloom();
	ApplyRecoil();
	PlayFireSound();
	PlayFireMotion(Context.AimDirection);
}

bool AIronveilWeapon::BuildFireContext(FWeaponFireContext& OutContext) const
{
	const AIronveilCharacter* Character = OwningCharacter.Get();
	const AController* Controller = Character ? Character->GetController() : nullptr;
	if (!Controller)
	{
		return false;
	}

	// The camera for players, the eyes for bots: both aim where the shooter actually looks.
	FVector ViewLocation;
	FRotator ViewRotation;
	Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);

	const FVector Eyes = Character->GetPawnViewLocation();
	OutContext.ViewOrigin = Eyes;
	OutContext.AimDirection = GetAimDirectionFromEyes(Eyes, ViewLocation, ViewRotation.Vector());
	OutContext.SpreadDegrees = GetCurrentSpread();
	return true;
}

FVector AIronveilWeapon::GetAimDirectionFromEyes(const FVector& Eyes, const FVector& CameraLocation, const FVector& CameraDirection) const
{
	const UWeaponDefinition* Definition = GetDefinition();
	if (!Definition || FVector::DistSquared(Eyes, CameraLocation) < 1.f)
	{
		// Aiming from the eyes already (the scope, or a bot).
		return CameraDirection;
	}

	// Start level with the character, so nothing between the camera and the shooter (a wall behind them) is the target.
	const float AlongToEyes = FMath::Max(FVector::DotProduct(Eyes - CameraLocation, CameraDirection), 0.f);
	const FVector TraceStart = CameraLocation + CameraDirection * AlongToEyes;
	const FVector TraceEnd = CameraLocation + CameraDirection * Definition->Firing.MaxRange;

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IronveilWeaponAim), /*bTraceComplex*/ false, OwningCharacter.Get());
	QueryParams.AddIgnoredActor(this);
	FHitResult Hit;
	const FVector AimPoint = GetWorld()->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, IronveilCollision::Weapon, QueryParams)
		? Hit.ImpactPoint : TraceEnd;

	const FVector ToAimPoint = AimPoint - Eyes;
	const FVector Direction = ToAimPoint.GetSafeNormal();
	if (ToAimPoint.SizeSquared() < FMath::Square(MinAimPointDistance) || FVector::DotProduct(Direction, CameraDirection) < MinAimAgreement)
	{
		return CameraDirection;
	}
	return Direction;
}

FVector AIronveilWeapon::AssistAim(const FVector& Origin, const FVector& Aim)
{
	const UWeaponDefinition* Definition = GetDefinition();
	const AIronveilCharacter* Character = OwningCharacter.Get();
	if (!Definition || !Character || !Character->IsPlayerControlled())
	{
		return Aim;
	}
	return IronveilShotAssist::BendAim(*Character, Origin, Aim, Definition->Firing.MaxRange, Definition->Accuracy.ShotAssistScale, ShotAssistMemory);
}

void AIronveilWeapon::PlayFireMotion(const FVector& Aim)
{
	const UWeaponDefinition* Definition = GetDefinition();
	AIronveilCharacter* Character = OwningCharacter.Get();
	if (Character)
	{
		// On the server too: the head hitbox turns with the body.
		Character->NoteShotFired();
	}
	if (Definition && Character && ShouldPlayCosmetics())
	{
		Character->PlayWeaponMontage(Definition->Presentation.FireMontage);
		if (PointsAlong(Aim))
		{
			ShowShotAtWeapon();
		}
		else
		{
			// The first shot of a runner: the round is away at once, the flash as soon as the barrel has come round to it (Tick).
			LateShotAim = Aim;
			LateShotUntil = GetWorld()->GetTimeSeconds() + LateShotSeconds;
		}
	}
}

void AIronveilWeapon::ShowShotAtWeapon()
{
	ShowMuzzleFlash();
	EjectCase();
}

void AIronveilWeapon::ShowMuzzleFlash()
{
	// A suppressor hides the flash.
	if (!WeaponMesh->IsVisible() || !MuzzleFlashTop->GetMaterial(0) || IsSuppressed())
	{
		return;
	}
	// Turned about the barrel and sized at random, so a burst flickers instead of repeating one picture.
	const FQuat Spin(FVector::YAxisVector, FMath::FRandRange(0.f, UE_TWO_PI));
	MuzzleFlash->SetRelativeRotation(MuzzleFlashRest * Spin);
	MuzzleFlash->SetRelativeScale3D(FVector(FMath::FRandRange(1.f - MuzzleFlashSizeVariation, 1.f + MuzzleFlashSizeVariation)));
	MuzzleFlash->SetVisibility(true, /*bPropagateToChildren*/ true);
	GetWorldTimerManager().SetTimer(MuzzleFlashTimer, this, &ThisClass::HideMuzzleFlash, MuzzleFlashSeconds, false);
}

void AIronveilWeapon::HideMuzzleFlash()
{
	MuzzleFlash->SetVisibility(false, /*bPropagateToChildren*/ true);
}

void AIronveilWeapon::EjectCase() const
{
	AIronveilCharacter* Character = OwningCharacter.Get();
	const FTransform Model = WeaponMesh->GetComponentTransform();
	const FVector Port = Model.TransformPosition(LocalMuzzle * CasePortAlongBarrel + FVector(0.f, 0.f, CasePortAbove));
	if (!Character || !CaseModel || !WeaponMesh->IsVisible() || !IronveilWeaponEffects::IsNearLocalView(GetWorld(), Port, CaseViewDistance))
	{
		return;
	}
	if (UShotEffectsSubsystem* Effects = GetWorld()->GetSubsystem<UShotEffectsSubsystem>())
	{
		// Out to the shooter's right and up, a little back, never twice the same. For the player aiming, whose eye is
		// right behind it, faster aside, forward and lower: out of the picture without crossing the target.
		const bool bAiming = Character->IsViewedInFirstPerson();
		const FVector Throw = Character->GetActorRightVector() * (bAiming ? FMath::FRandRange(240.f, 310.f) : FMath::FRandRange(140.f, 200.f))
			+ FVector::UpVector * (bAiming ? FMath::FRandRange(40.f, 80.f) : FMath::FRandRange(110.f, 170.f))
			+ Character->GetActorForwardVector() * (bAiming ? FMath::FRandRange(60.f, 110.f) : FMath::FRandRange(-40.f, 0.f));
		FCaseThrow Spent;
		Spent.Model = CaseModel;
		Spent.Shooter = Character;
		Spent.From = Port;
		Spent.Scale = GetDefinition() ? GetDefinition()->Presentation.CaseScale : 1.f;
		Spent.Velocity = Character->GetVelocity() + Throw;
		Spent.SpinAxis = FMath::VRand();
		Spent.SpinDegreesPerSecond = FMath::FRandRange(900.f, 1600.f);
		Spent.bBesideTheEye = bAiming;
		Effects->ThrowCase(Spent);
	}
}

void AIronveilWeapon::ResolveShot(const FWeaponFireContext& Context)
{
	// Firing interrupts healing. Checked here, where the server resolves every shot, so it holds for any client.
	if (AIronveilCharacter* Character = OwningCharacter.Get())
	{
		Character->InterruptHealing();
	}
	ExecuteShot(Context);
	MulticastShotCosmetics(Context.ViewOrigin, Context.AimDirection, Context.SpreadDegrees, Context.Seed);

	// Gunfire carries: bots within hearing range turn toward it and come to look (AIronveilBotController).
	// A suppressed shot is heard from about a third as far.
	UAISense_Hearing::ReportNoiseEvent(this, Context.ViewOrigin, /*Loudness*/ IsSuppressed() ? 0.35f : 1.f, OwningCharacter.Get());
}

bool AIronveilWeapon::ServerFireShot_Validate(const FWeaponShotRequest& Request)
{
	return FMath::IsFinite(Request.Timestamp) && !Request.ViewOrigin.ContainsNaN() && !Request.AimDirection.ContainsNaN();
}

void AIronveilWeapon::ServerFireShot_Implementation(const FWeaponShotRequest& Request)
{
	// The client's reload can finish slightly before the server's, so its next shot may arrive just ahead of the
	// server's own reload timer.
	if (WeaponState == EWeaponState::Reloading && ReloadEndServerTime - GetServerTime() <= ReloadCompletionGrace)
	{
		GetWorldTimerManager().ClearTimer(ReloadTimer);
		FinishReload();
	}

	const UWeaponDefinition* Definition = GetDefinition();
	const TCHAR* Rejection = ValidateShotRequest(Request);
	if (!Rejection && !ConsumeShotBudget(*Definition))
	{
		Rejection = TEXT("it is faster than the fire rate (server clock)");
	}

	// Every request is acknowledged, accepted or not, so the owner's predicted magazine converges on the server's.
	ServerAmmo.LastProcessedShotId = FMath::Max(ServerAmmo.LastProcessedShotId, Request.ShotId);

	if (Rejection)
	{
		UE_LOG(LogIronveil, Verbose, TEXT("%s rejected shot %d: %s (stamped %.3f, server time %.3f, last accepted %.3f)."),
			*GetName(), Request.ShotId, Rejection, Request.Timestamp, GetServerTime(), LastAcceptedShotTimestamp);
		return;
	}
	UE_LOG(LogIronveil, VeryVerbose, TEXT("%s accepted shot %d (stamped %.3f, server time %.3f)."), *GetName(), Request.ShotId, Request.Timestamp, GetServerTime());

	// The server's own spread for this shot, judged by the gap between the shooter's own timestamps (so a first round
	// after a pause is settled here too, however the packets bunched on the way).
	const float ServerSpread = GetCurrentSpread(Request.Timestamp - LastAcceptedShotTimestamp);
	LastAcceptedShotTimestamp = Request.Timestamp;
	SetMagazineAmmo(MagazineAmmo - Definition->Firing.AmmoPerShot);
	LastShotTime = GetWorld()->GetTimeSeconds();

	// The shooter's spread, so the server's bullet follows the one the shooter saw; never much tighter than the server's
	// own (a client cannot shoot straighter than its weapon), and any larger spread only hurts the sender.
	const float ClaimedSpread = FMath::IsFinite(Request.SpreadDegrees) ? Request.SpreadDegrees : ServerSpread;
	FWeaponFireContext Context;
	Context.ViewOrigin = Request.ViewOrigin;
	Context.AimDirection = Request.AimDirection.GetSafeNormal();
	Context.MuzzleLocation = GetShotStart(Context.AimDirection);
	Context.SpreadDegrees = FMath::Clamp(ClaimedSpread, ServerSpread * MinTrustedSpreadFraction, MaxClaimedSpreadDegrees);
	Context.Seed = MakeShotSeed(Request.ShotId);
	{
		// Judge the shot against where targets were on the shooter's screen, not where they are now.
		const double RewindSeconds = GetLagCompensationSeconds();
		const FLagCompensationScope Rewind(GetWorld(), GetWorld()->GetTimeSeconds() - RewindSeconds, GetOwner());
		UE_LOG(LogIronveil, VeryVerbose, TEXT("%s rewound shot %d by %.0f ms."), *GetName(), Request.ShotId, RewindSeconds * 1000.0);
		// Assistance is decided here, against the enemies where the shooter saw them.
		Context.AimDirection = AssistAim(Context.ViewOrigin, Context.AimDirection);
		ResolveShot(Context);
	}

	AddBloom();
	PlayFireSound();
	// A listen-server host sees the remote shooter's motion from here.
	PlayFireMotion(Context.AimDirection);
}

double AIronveilWeapon::GetLagCompensationSeconds() const
{
	const AIronveilCharacter* Character = OwningCharacter.Get();
	const APlayerState* ShooterState = Character ? Character->GetPlayerState() : nullptr;
	if (!ShooterState || CVarLagCompensation.GetValueOnGameThread() == 0)
	{
		return 0.0;
	}

	// The shooter saw targets about one round trip ago (see UIronveilSettings::LagCompensationOffsetSeconds).
	const UIronveilSettings* Settings = GetDefault<UIronveilSettings>();
	const double Seconds = ShooterState->GetPingInMilliseconds() / 1000.0 + Settings->LagCompensationOffsetSeconds;
	return FMath::Clamp(Seconds, 0.0, static_cast<double>(Settings->MaxLagCompensationSeconds));
}

const TCHAR* AIronveilWeapon::ValidateShotRequest(const FWeaponShotRequest& Request) const
{
	const UWeaponDefinition* Definition = GetDefinition();
	const AIronveilCharacter* Character = OwningCharacter.Get();
	if (!Definition || !Character || !Character->IsAlive())
	{
		return TEXT("the shooter is not alive");
	}
	if (!Character->MayUseHands())
	{
		return TEXT("the shooter is not down from the plane yet");
	}
	if (Request.ShotId <= ServerAmmo.LastProcessedShotId)
	{
		return TEXT("the shot was already processed");
	}
	if (Request.AimDirection.IsNearlyZero())
	{
		return TEXT("the aim direction is empty");
	}
	if (WeaponState != EWeaponState::Idle)
	{
		return TEXT("the weapon is not ready");
	}
	if (MagazineAmmo < Definition->Firing.AmmoPerShot)
	{
		return TEXT("the magazine is empty");
	}

	// Stamps are compared only with each other, so an offset between the two clocks cancels out. Replays are
	// already refused by the shot number, and the overall rate is held by the server-clock budget.
	if (Request.Timestamp < LastAcceptedShotTimestamp + Definition->Firing.GetShotInterval() - ShotTimingTolerance)
	{
		return TEXT("its timestamps are spaced closer than the fire interval");
	}
	if (FVector::DistSquared(Request.ViewOrigin, Character->GetPawnViewLocation()) > FMath::Square(MaxShotOriginError))
	{
		return TEXT("the origin is too far from the shooter");
	}
	return nullptr;
}

bool AIronveilWeapon::ConsumeShotBudget(const UWeaponDefinition& Definition)
{
	// Refills at the fire rate up to a short burst. Starting empty with time 0, the first call fills it completely.
	const double Now = GetServerTime();
	const double Interval = FMath::Max(static_cast<double>(Definition.Firing.GetShotInterval()), UE_KINDA_SMALL_NUMBER);
	const double MaxBudget = FMath::Max(MaxShotBurstSeconds / Interval, 1.0);
	ShotBudget = FMath::Min(ShotBudget + (Now - ShotBudgetTime) / Interval, MaxBudget);
	ShotBudgetTime = Now;

	if (ShotBudget < 1.0 - UE_KINDA_SMALL_NUMBER)
	{
		return false;
	}
	ShotBudget -= 1.0;
	return true;
}

void AIronveilWeapon::MulticastShotCosmetics_Implementation(FVector_NetQuantize10 ViewOrigin, FVector_NetQuantizeNormal AimDirection, float SpreadDegrees, int32 Seed)
{
	// The server and the shooter have already drawn this shot.
	const AIronveilCharacter* Character = OwningCharacter.Get();
	if (HasAuthority() || !Character || Character->IsLocallyControlled())
	{
		return;
	}

	FWeaponFireContext Context;
	Context.ViewOrigin = ViewOrigin;
	Context.AimDirection = AimDirection;
	Context.MuzzleLocation = GetShotStart(Context.AimDirection);
	Context.SpreadDegrees = SpreadDegrees;
	Context.Seed = Seed;
	// Without authority this only traces for cosmetics; no damage is applied.
	ExecuteShot(Context);

	PlayFireSound();
	PlayFireMotion(Context.AimDirection);
}

void AIronveilWeapon::OnRep_WeaponState()
{
	const UWeaponDefinition* Definition = GetDefinition();
	AIronveilCharacter* Character = OwningCharacter.Get();
	if (WeaponState == EWeaponState::Reloading && Definition && Character)
	{
		Character->PlayWeaponMontage(Definition->Presentation.ReloadMontage, Definition->Firing.ReloadDuration);
		PlaySound(Definition->Presentation.ReloadSound);
		StartMagazineChange(Definition->Firing.ReloadDuration);
		return;
	}
	EndMagazineChange();
	if (WeaponState == EWeaponState::Idle && Definition && Character)
	{
		// Finished, when it is at its end anyway, or called off for a heal.
		Character->StopWeaponMontage(Definition->Presentation.ReloadMontage);
	}
}

void AIronveilWeapon::OnRep_ServerAmmo()
{
	// Re-apply the shots the server has not processed yet, so the counter never jumps back up.
	const UWeaponDefinition* Definition = GetDefinition();
	const int32 AmmoPerShot = Definition ? Definition->Firing.AmmoPerShot : 1;
	const int32 UnconfirmedShots = FMath::Max(ShotCounter - ServerAmmo.LastProcessedShotId, 0);
	MagazineAmmo = FMath::Max(ServerAmmo.MagazineAmmo - UnconfirmedShots * AmmoPerShot, 0);
}

float AIronveilWeapon::GetCurrentSpread(double SecondsSinceLastShot) const
{
	const UWeaponDefinition* Definition = GetDefinition();
	if (!Definition)
	{
		return 0.f;
	}

	const FWeaponAccuracyStats& Accuracy = Definition->Accuracy;
	const AIronveilCharacter* Character = OwningCharacter.Get();
	float Spread = (Character && Character->IsAiming())
		? Accuracy.AimSpread * AttachmentProduct(&UAttachmentDefinition::AimSpreadMultiplier)
		: Accuracy.HipSpread * AttachmentProduct(&UAttachmentDefinition::HipSpreadMultiplier);

	if (Character)
	{
		const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
		if (Movement && Movement->IsFalling())
		{
			Spread *= Accuracy.AirborneMultiplier;
		}
		else
		{
			Spread *= GetMovementSpreadMultiplier(*Character, Accuracy);
		}
		if (Character->IsProne())
		{
			Spread *= Accuracy.ProneMultiplier;
		}
		else if (Character->bIsCrouched)
		{
			Spread *= Accuracy.CrouchMultiplier;
		}
	}

	// A settled weapon's first round goes (almost) where the crosshair is; the burst after it spreads and blooms.
	if (SecondsSinceLastShot < 0.0)
	{
		SecondsSinceLastShot = GetWorld() ? GetWorld()->GetTimeSeconds() - LastShotTime : 0.0;
	}
	if (CurrentBloom <= UE_KINDA_SMALL_NUMBER && SecondsSinceLastShot >= Accuracy.SettleSeconds)
	{
		Spread *= Accuracy.FirstShotSpreadScale;
	}
	return Spread + CurrentBloom;
}

void AIronveilWeapon::AddBloom()
{
	const UWeaponDefinition* Definition = GetDefinition();
	if (Definition && ++BurstRounds >= Definition->Accuracy.SteadyShots)
	{
		const float Bloom = Definition->Accuracy.BloomPerShot * AttachmentProduct(&UAttachmentDefinition::BloomMultiplier);
		CurrentBloom = FMath::Min(CurrentBloom + Bloom, Definition->Accuracy.MaxBloom);
	}
}

void AIronveilWeapon::ApplyRecoil()
{
	const UWeaponDefinition* Definition = GetDefinition();
	AIronveilCharacter* Character = OwningCharacter.Get();
	APlayerController* PlayerController = Character ? Cast<APlayerController>(Character->GetController()) : nullptr;
	if (!Definition || !PlayerController || !PlayerController->IsLocalController())
	{
		// Bots have no view to kick; their spread already models inaccuracy.
		return;
	}

	const FWeaponRecoilStats& Recoil = Definition->Recoil;
	const float Scale = Character->IsAiming() ? Recoil.AimMultiplier : 1.f;

	// Set directly so legacy input scaling can never flip or multiply the kick; the camera manager clamps pitch.
	FRotator ControlRotation = PlayerController->GetControlRotation();
	const float Pitch = Recoil.PitchPerShot * AttachmentProduct(&UAttachmentDefinition::RecoilPitchMultiplier);
	const float YawRange = Recoil.YawRange * AttachmentProduct(&UAttachmentDefinition::RecoilYawMultiplier);
	const FRotator Kick(Pitch * Scale, FMath::FRandRange(-YawRange, YawRange) * Scale, 0.f);
	ControlRotation += Kick;
	PlayerController->SetControlRotation(ControlRotation);
	// Most of the kick settles back by itself over the next moments (Tick).
	RecoilToSettle += Kick * Recoil.RecoveryShare;

	// Not scaled by the aim: over a sight or in a scope this is what shows the shot (AIronveilCharacter).
	Character->AddFireKick(Recoil.ViewKick * AttachmentProduct(&UAttachmentDefinition::RecoilPitchMultiplier));
}

bool AIronveilWeapon::CanReload() const
{
	const UWeaponDefinition* Definition = GetDefinition();
	return Definition
		&& WeaponState == EWeaponState::Idle
		&& MagazineAmmo < GetMagazineSize()
		&& GetReserveAmmo() > 0;
}

bool AIronveilWeapon::IsOutOfRounds() const
{
	const UWeaponDefinition* Definition = GetDefinition();
	return Definition && MagazineAmmo < Definition->Firing.AmmoPerShot && GetReserveAmmo() <= 0;
}

void AIronveilWeapon::StartReload()
{
	if (!CanReload())
	{
		return;
	}

	BeginReload(/*AlreadyElapsed*/ 0.f);
	if (!HasAuthority())
	{
		ServerReload(GetServerTime());
	}
}

bool AIronveilWeapon::ServerReload_Validate(double ClientTimestamp)
{
	return FMath::IsFinite(ClientTimestamp);
}

void AIronveilWeapon::ServerReload_Implementation(double ClientTimestamp)
{
	const AIronveilCharacter* Asking = OwningCharacter.Get();
	if (ClientTimestamp > GetReloadAskedAt() + UE_KINDA_SMALL_NUMBER)
	{
		// Only a machine that has called off the reload running here, for a heal still on its way, can ask for another.
		CancelReload();
	}
	if (!CanReload() || !Asking || !Asking->MayUseHands())
	{
		UE_LOG(LogIronveil, Verbose, TEXT("%s rejected a reload: it cannot reload now."), *GetName());
		return;
	}
	if (Asking->IsHealing() && Asking->GetHealAskedAt() > ClientTimestamp)
	{
		// The two requests travel by themselves and can overtake each other; the player's screen shows the heal.
		UE_LOG(LogIronveil, Verbose, TEXT("%s rejected a reload: a heal was asked for after it."), *GetName());
		return;
	}

	// Time the reload from when the client started it, so both machines finish it together.
	const double Elapsed = FMath::Clamp(GetServerTime() - ClientTimestamp, 0.0, static_cast<double>(MaxClientLatency));
	BeginReload(static_cast<float>(Elapsed));
}

void AIronveilWeapon::BeginReload(float AlreadyElapsed)
{
	const UWeaponDefinition* Definition = GetDefinition();
	GetWorldTimerManager().ClearTimer(RefireTimer);

	const float Duration = FMath::Max(Definition->Firing.ReloadDuration, 0.01f);
	const float Remaining = FMath::Max(Duration - AlreadyElapsed, 0.01f);

	WeaponState = EWeaponState::Reloading;
	if (AIronveilCharacter* Character = OwningCharacter.Get())
	{
		Character->InterruptHealing();
	}
	ReloadStartTime = GetWorld()->GetTimeSeconds() - (Duration - Remaining);
	ReloadEndServerTime = GetServerTime() + Remaining;
	GetWorldTimerManager().SetTimer(ReloadTimer, this, &ThisClass::FinishReload, Remaining, false);
	PlaySound(Definition->Presentation.ReloadSound);
	if (AIronveilCharacter* Character = OwningCharacter.Get(); Character && ShouldPlayCosmetics())
	{
		Character->PlayWeaponMontage(Definition->Presentation.ReloadMontage, Remaining);
	}
	StartMagazineChange(Remaining);
}

void AIronveilWeapon::CancelReload()
{
	const UWeaponDefinition* Definition = GetDefinition();
	if (!Definition || WeaponState != EWeaponState::Reloading)
	{
		return;
	}
	GetWorldTimerManager().ClearTimer(ReloadTimer);
	WeaponState = EWeaponState::Idle;
	EndMagazineChange();
	if (AIronveilCharacter* Character = OwningCharacter.Get(); Character && ShouldPlayCosmetics())
	{
		Character->StopWeaponMontage(Definition->Presentation.ReloadMontage);
	}
}

double AIronveilWeapon::GetReloadAskedAt() const
{
	const UWeaponDefinition* Definition = GetDefinition();
	return Definition && WeaponState == EWeaponState::Reloading ? ReloadEndServerTime - Definition->Firing.ReloadDuration : TNumericLimits<double>::Lowest();
}

void AIronveilWeapon::FinishReload()
{
	const UWeaponDefinition* Definition = GetDefinition();
	if (!Definition || WeaponState != EWeaponState::Reloading)
	{
		return;
	}

	WeaponState = EWeaponState::Idle;
	EndMagazineChange();

	// Ammo moves out of the inventory only when the reload completes, so interrupted reloads cost nothing.
	// The owning client predicts the refill; the server's ammo state corrects it if it differs.
	const int32 Needed = GetMagazineSize() - MagazineAmmo;
	if (HasAuthority())
	{
		if (UEquipmentComponent* Equipment = GetEquipment())
		{
			SetMagazineAmmo(MagazineAmmo + Equipment->ConsumeReserveAmmo(Definition->AmmoType, Needed));
		}
	}
	else
	{
		SetMagazineAmmo(MagazineAmmo + FMath::Min(Needed, GetReserveAmmo()));
	}

	if (bTriggerHeld && Definition->Firing.FireMode == EWeaponFireMode::FullAuto)
	{
		StartFire();
	}
}

void AIronveilWeapon::StartMagazineChange(float Duration)
{
	EndMagazineChange();
	const UWeaponDefinition* Definition = GetDefinition();
	if (ShouldPlayCosmetics() && Definition && ReloadModel && !Definition->Presentation.ReloadHandTimes.IsEmpty())
	{
		MagazineChangeStart = GetWorld()->GetTimeSeconds();
		MagazineChangeSeconds = Duration;
		GetWorldTimerManager().SetTimer(MagazineTimer, this, &ThisClass::UpdateMagazineChange, MagazineChangeStep, true);
	}
}

void AIronveilWeapon::UpdateMagazineChange()
{
	const UWeaponDefinition* Definition = GetDefinition();
	const AIronveilCharacter* Character = OwningCharacter.Get();
	if (!Definition || !Character)
	{
		EndMagazineChange();
		return;
	}
	const TArray<float>& Times = Definition->Presentation.ReloadHandTimes;
	const double Since = GetWorld()->GetTimeSeconds() - MagazineChangeStart;
	int32 Passed = 0;
	while (Passed < Times.Num() && Since >= Times[Passed] * MagazineChangeSeconds)
	{
		++Passed;
	}
	if (Passed == Times.Num())
	{
		EndMagazineChange();
		return;
	}
	// Lying down and over a wall the body does not show the reload: the hand is not there, so the magazine stays on the weapon.
	const UIronveilCharacterMovementComponent* Movement = Character->GetIronveilMovement();
	const bool bBodyShowsIt = !Character->IsProne() && !(Movement && Movement->IsVaulting());
	const bool bInHand = Passed % 2 == 1 && bBodyShowsIt && WeaponMesh->IsVisible()
		&& IronveilWeaponEffects::IsNearLocalView(GetWorld(), WeaponMesh->GetComponentLocation(), MagazineViewDistance);
	if (bInHand != (HandMagazine && HandMagazine->IsVisible()))
	{
		ShowMagazineInHand(bInHand);
	}
}

void AIronveilWeapon::ShowMagazineInHand(bool bInHand)
{
	// Held in a hand, the weapon hangs on the body whose other hand this is.
	USceneComponent* Body = WeaponMesh->GetAttachParent();
	if (bInHand && (!Body || !Body->DoesSocketExist(LeftHandBone)))
	{
		return;
	}
	if (!HandMagazine)
	{
		HandMagazine = NewObject<UStaticMeshComponent>(this);
		HandMagazine->SetStaticMesh(ReloadModel);
		IronveilPlaceholderArt::MakeCosmetic(HandMagazine);
		HandMagazine->RegisterComponent();
	}
	if (bInHand)
	{
		const FWeaponPresentation& Presentation = GetDefinition()->Presentation;
		HandMagazine->AttachToComponent(Body, FAttachmentTransformRules::SnapToTargetNotIncludingScale, LeftHandBone);
		HandMagazine->SetRelativeTransform(Presentation.ReloadMeshSpot.GetRelativeTransform(Presentation.ReloadHand));
		HandMagazine->SetOwnerNoSee(WeaponMesh->bOwnerNoSee);
	}
	HandMagazine->SetVisibility(bInHand);
	KeepShadowWhileUnseen(*HandMagazine);
	if (OpenModel)
	{
		WeaponMesh->SetStaticMesh(bInHand ? OpenModel : WholeModel);
	}
}

void AIronveilWeapon::EndMagazineChange()
{
	GetWorldTimerManager().ClearTimer(MagazineTimer);
	if (HandMagazine && HandMagazine->IsVisible())
	{
		ShowMagazineInHand(false);
	}
}

float AIronveilWeapon::GetEquipDuration() const
{
	const UWeaponDefinition* Definition = GetDefinition();
	return Definition ? Definition->Firing.EquipDuration : 0.f;
}

float AIronveilWeapon::GetHolsterDuration() const
{
	const UWeaponDefinition* Definition = GetDefinition();
	return Definition ? Definition->Firing.HolsterDuration : 0.f;
}

float AIronveilWeapon::GetReloadProgress() const
{
	const UWeaponDefinition* Definition = GetDefinition();
	if (!Definition || WeaponState != EWeaponState::Reloading)
	{
		return 0.f;
	}

	const double Elapsed = GetWorld()->GetTimeSeconds() - ReloadStartTime;
	return FMath::Clamp(static_cast<float>(Elapsed / FMath::Max(Definition->Firing.ReloadDuration, 0.01f)), 0.f, 1.f);
}

int32 AIronveilWeapon::GetReserveAmmo() const
{
	const UWeaponDefinition* Definition = GetDefinition();
	const UEquipmentComponent* Equipment = GetEquipment();
	return (Definition && Equipment) ? Equipment->GetReserveAmmo(Definition->AmmoType) : 0;
}

void AIronveilWeapon::SetMagazineAmmo(int32 NewAmmo)
{
	MagazineAmmo = FMath::Max(NewAmmo, 0);
	if (HasAuthority())
	{
		ServerAmmo.MagazineAmmo = MagazineAmmo;
	}
}

void AIronveilWeapon::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const UWeaponDefinition* Definition = GetDefinition();
	if (!Definition)
	{
		return;
	}

	// Bloom only recovers once the weapon stops cycling; otherwise sustained fire could never build it up.
	const double SinceLastShot = GetWorld()->GetTimeSeconds() - LastShotTime;
	if (SinceLastShot > Definition->Firing.GetShotInterval() * 1.5f)
	{
		CurrentBloom = FMath::Max(CurrentBloom - Definition->Accuracy.BloomRecoveryPerSecond * DeltaSeconds, 0.f);
		if (CurrentBloom <= 0.f)
		{
			BurstRounds = 0;
		}
	}
	SettleRecoil(*Definition, DeltaSeconds);

	if (LateShotUntil > 0.0 && (GetWorld()->GetTimeSeconds() >= LateShotUntil || PointsAlong(LateShotAim)))
	{
		LateShotUntil = 0.0;
		ShowShotAtWeapon();
	}
}

void AIronveilWeapon::SettleRecoil(const UWeaponDefinition& Definition, float DeltaSeconds)
{
	if (RecoilToSettle.IsNearlyZero(0.001f))
	{
		RecoilToSettle = FRotator::ZeroRotator;
		return;
	}
	const AIronveilCharacter* Character = OwningCharacter.Get();
	APlayerController* PlayerController = Character ? Cast<APlayerController>(Character->GetController()) : nullptr;
	if (!PlayerController || !PlayerController->IsLocalController())
	{
		RecoilToSettle = FRotator::ZeroRotator;
		return;
	}
	// The view eases back toward where the shooter aimed, a share of what is left each frame, while firing too: a held
	// burst finds a balance close to its first shot.
	const float Share = 1.f - FMath::Exp(-Definition.Recoil.RecoverySpeed * DeltaSeconds);
	const FRotator Step = RecoilToSettle * Share;
	RecoilToSettle -= Step;
	PlayerController->SetControlRotation(PlayerController->GetControlRotation() - Step);
}

void AIronveilWeapon::PlayShotCosmetics(const FVector& Start, const FVector& End, const FHitResult* Hit) const
{
	UShotEffectsSubsystem* Effects = ShouldPlayCosmetics() ? GetWorld()->GetSubsystem<UShotEffectsSubsystem>() : nullptr;
	if (!Effects)
	{
		return;
	}
	Effects->ShowTracer(Start, End);
	if (Hit)
	{
		// A character is only ever hit on its hitboxes, so the hit actor tells a body from a surface.
		Effects->ShowImpact(*Hit, Cast<AIronveilCharacter>(Hit->GetActor()) ? EWeaponImpactKind::Body : EWeaponImpactKind::Surface);
	}
}

void AIronveilWeapon::PlaySound(const TSoftObjectPtr<USoundBase>& Sound) const
{
	PlaySoundAt(Sound, WeaponMesh->GetComponentLocation());
}

void AIronveilWeapon::PlayFireSound() const
{
	if (const UWeaponDefinition* Definition = GetDefinition())
	{
		PlaySoundAt(Definition->Presentation.FireSound, GetMuzzleLocation(), IsSuppressed() ? 0.35f : 1.f);
	}
}

void AIronveilWeapon::PlaySoundAt(const TSoftObjectPtr<USoundBase>& Sound, const FVector& Location, float Volume) const
{
	if (!ShouldPlayCosmetics() || Sound.IsNull())
	{
		return;
	}

	// The sounds are small and shared by every weapon of a kind, so they stay loaded after the first use. Their own
	// attenuation (and, for gunfire, a voice limit) makes them 3D.
	if (USoundBase* LoadedSound = Sound.LoadSynchronous())
	{
		const float Pitch = FMath::FRandRange(1.f - SoundPitchVariation, 1.f + SoundPitchVariation);
		UGameplayStatics::PlaySoundAtLocation(this, LoadedSound, Location, Volume, Pitch);
	}
}

void AIronveilWeapon::PlayDryFire() const
{
	if (const UWeaponDefinition* Definition = GetDefinition())
	{
		PlaySound(Definition->Presentation.DryFireSound);
	}
}

void AIronveilWeapon::PlayDrawSound() const
{
	if (const UWeaponDefinition* Definition = GetDefinition())
	{
		PlaySound(Definition->Presentation.DrawSound);
	}
}

void AIronveilWeapon::PlayHolsterSound() const
{
	if (const UWeaponDefinition* Definition = GetDefinition())
	{
		PlaySound(Definition->Presentation.HolsterSound);
	}
}

bool AIronveilWeapon::ShouldPlayCosmetics() const
{
	return GetNetMode() != NM_DedicatedServer;
}

bool AIronveilWeapon::RunsWeaponStateLocally() const
{
	// The owner never receives WeaponState (COND_SkipOwner), so its client must run the timers itself.
	const AIronveilCharacter* Character = OwningCharacter.Get();
	return HasAuthority() || (Character && Character->GetLocalRole() == ROLE_AutonomousProxy);
}

double AIronveilWeapon::GetServerTime() const
{
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (GameState)
	{
		return GameState->GetServerWorldTimeSeconds();
	}
	return World ? World->GetTimeSeconds() : 0.0;
}

FVector AIronveilWeapon::GetMuzzleLocation() const
{
	return WeaponMesh->GetComponentTransform().TransformPosition(LocalMuzzle);
}

bool AIronveilWeapon::PointsAlong(const FVector& Aim) const
{
	const FVector Barrel = WeaponMesh->GetComponentQuat().RotateVector(MuzzleFlashRest.GetAxisY());
	return (Barrel | Aim) >= FMath::Cos(FMath::DegreesToRadians(PointsAlongDegrees));
}

FVector AIronveilWeapon::GetShotStart(const FVector& Aim)
{
	const AIronveilCharacter* Character = OwningCharacter.Get();
	const FVector Muzzle = GetMuzzleLocation();
	if (!Character)
	{
		return Muzzle;
	}
	const FQuat Along = FRotationMatrix::MakeFromX(Aim).ToQuat();
	const FVector Eyes = Character->GetPawnViewLocation();
	if (PointsAlong(Aim))
	{
		AimedMuzzle = Along.UnrotateVector(Muzzle - Eyes);
		return Muzzle;
	}
	const FVector Expected = AimedMuzzle.IsZero() ? UnseenMuzzle + FVector(LocalMuzzle.Size(), 0.0, 0.0) : AimedMuzzle;
	return Eyes + Along.RotateVector(Expected);
}

UEquipmentComponent* AIronveilWeapon::GetEquipment() const
{
	const AIronveilCharacter* Character = OwningCharacter.Get();
	return Character ? Character->GetEquipment() : nullptr;
}

void AIronveilWeapon::ClearTimers()
{
	if (const UWorld* World = GetWorld())
	{
		FTimerManager& TimerManager = World->GetTimerManager();
		TimerManager.ClearTimer(RefireTimer);
		TimerManager.ClearTimer(ReloadTimer);
		TimerManager.ClearTimer(EquipTimer);
	}
	LateShotUntil = 0.0;
}
