#include "Characters/IronveilLocomotionDriver.h"

#include "Animation/AnimInstance.h"
#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Core/IronveilLog.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "UObject/ObjectKey.h"
#include "UObject/UnrealType.h"

namespace
{
	const TCHAR* DriverMeshPath = TEXT("/Game/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin.SKM_UEFN_Mannequin");
	const TCHAR* DriverAnimClassPath = TEXT("/Game/Blueprints/SandboxCharacter_CMC_ABP.SandboxCharacter_CMC_ABP_C");

	// Field names of the sample's S_CharacterPropertiesForAnimation and S_PlayerInputState, as authored there.
	const FName VelocityField(TEXT("Velocity"));
	const FName ActorTransformField(TEXT("ActorTransform"));
	const FName AimingRotationField(TEXT("AimingRotation"));
	const FName OrientationIntentField(TEXT("OrientationIntent"));
	const FName InputAccelerationField(TEXT("InputAcceleration"));
	const FName MaxAccelerationField(TEXT("CurrentMaxAcceleration"));
	const FName MaxDecelerationField(TEXT("CurrentMaxDeceleration"));
	const FName GroundLocationField(TEXT("GroundLocation"));
	const FName GroundNormalField(TEXT("GroundNormal"));
	const FName JustLandedField(TEXT("JustLanded"));
	const FName LandVelocityField(TEXT("LandVelocity"));
	const FName GaitField(TEXT("Gait"));
	const FName StanceField(TEXT("Stance"));
	const FName MovementModeField(TEXT("MovementMode"));
	const FName RotationModeField(TEXT("RotationMode"));
	const FName InputStateField(TEXT("InputState"));
	const FName WantsToSprintField(TEXT("WantsToSprint"));
	const FName WantsToWalkField(TEXT("WantsToWalk"));
	const FName WantsToStrafeField(TEXT("WantsToStrafe"));
	const FName WantsToAimField(TEXT("WantsToAim"));
	const FName WantsToCrouchField(TEXT("WantsToCrouch"));

	// Enumerator display names of the sample's E_Gait, E_Stance, E_MovementMode and E_RotationMode.
	const FName WalkGait(TEXT("Walk"));
	const FName RunGait(TEXT("Run"));
	const FName SprintGait(TEXT("Sprint"));
	const FName StandStance(TEXT("Stand"));
	const FName CrouchStance(TEXT("Crouch"));
	const FName OnGroundMode(TEXT("OnGround"));
	const FName InAirMode(TEXT("InAir"));
	const FName StrafeRotation(TEXT("Strafe"));

	/** How long the body may go unseen before the driver stops posing for it. */
	constexpr float OffScreenGraceSeconds = 0.25f;

	void WarnOnce(const UStruct& Struct, FName Field, const TCHAR* Problem)
	{
		static TSet<FString> Warned;
		const FString Key = FString::Printf(TEXT("%s.%s %s"), *Struct.GetName(), *Field.ToString(), Problem);
		if (!Warned.Contains(Key))
		{
			Warned.Add(Key);
			UE_LOG(LogIronveil, Warning, TEXT("Locomotion properties: %s; that field keeps its default."), *Key);
		}
	}

	/** A Blueprint struct's fields by the names they were authored with (the property names carry a GUID suffix). */
	const TMap<FName, FProperty*>& GetFieldsByAuthoredName(const UStruct& Struct)
	{
		static TMap<FObjectKey, TMap<FName, FProperty*>> Cache;
		TMap<FName, FProperty*>* Fields = Cache.Find(FObjectKey(&Struct));
		if (!Fields)
		{
			Fields = &Cache.Add(FObjectKey(&Struct));
			for (TFieldIterator<FProperty> It(&Struct); It; ++It)
			{
				Fields->Add(FName(*It->GetAuthoredName()), *It);
			}
		}
		return *Fields;
	}

	/** The value of the enumerator shown as DisplayName, or INDEX_NONE. */
	int64 FindEnumValue(const UEnum& Enum, FName DisplayName)
	{
		static TMap<TPair<FObjectKey, FName>, int64> Cache;
		const TPair<FObjectKey, FName> Key(FObjectKey(&Enum), DisplayName);
		if (const int64* Found = Cache.Find(Key))
		{
			return *Found;
		}
		int64 Value = INDEX_NONE;
		const FString Wanted = DisplayName.ToString();
		// The last entry is the generated _MAX.
		for (int32 Index = 0; Index < Enum.NumEnums() - 1; ++Index)
		{
			if (Enum.GetDisplayNameTextByIndex(Index).ToString() == Wanted || Enum.GetNameStringByIndex(Index) == Wanted)
			{
				Value = Enum.GetValueByIndex(Index);
				break;
			}
		}
		Cache.Add(Key, Value);
		return Value;
	}

	/** Writes values into a struct instance by field name, checking each field's type. */
	class FStructWriter
	{
	public:
		FStructWriter(const UStruct& InStruct, void* InData)
			: Struct(InStruct), Data(InData), Fields(GetFieldsByAuthoredName(InStruct))
		{
		}

		void Bool(FName Field, bool Value)
		{
			if (FBoolProperty* Property = Find<FBoolProperty>(Field))
			{
				Property->SetPropertyValue_InContainer(Data, Value);
			}
		}

		void Number(FName Field, double Value)
		{
			FNumericProperty* Property = Find<FNumericProperty>(Field);
			if (Property && Property->IsFloatingPoint())
			{
				Property->SetFloatingPointPropertyValue(Property->ContainerPtrToValuePtr<void>(Data), Value);
			}
			else if (Property)
			{
				WarnOnce(Struct, Field, TEXT("is not a float"));
			}
		}

		/** For FVector and FTransform fields. */
		template <typename ValueT>
		void Value(FName Field, const ValueT& Value)
		{
			FStructProperty* Property = Find<FStructProperty>(Field);
			if (Property && Property->Struct == TBaseStructure<ValueT>::Get())
			{
				*Property->ContainerPtrToValuePtr<ValueT>(Data) = Value;
			}
			else if (Property)
			{
				WarnOnce(Struct, Field, TEXT("has an unexpected struct type"));
			}
		}

		/** A rotator field, or a vector field holding the direction it faces. */
		void Rotation(FName Field, const FRotator& Rotation)
		{
			FStructProperty* Property = Find<FStructProperty>(Field);
			if (!Property)
			{
				return;
			}
			if (Property->Struct == TBaseStructure<FRotator>::Get())
			{
				*Property->ContainerPtrToValuePtr<FRotator>(Data) = Rotation;
			}
			else if (Property->Struct == TBaseStructure<FVector>::Get())
			{
				*Property->ContainerPtrToValuePtr<FVector>(Data) = Rotation.Vector();
			}
			else
			{
				WarnOnce(Struct, Field, TEXT("is neither a rotator nor a vector"));
			}
		}

		/** An enum field, set to the enumerator shown as DisplayName. */
		void Enum(FName Field, FName DisplayName)
		{
			FProperty* Property = Find<FProperty>(Field);
			if (!Property)
			{
				return;
			}
			const UEnum* EnumType = nullptr;
			FNumericProperty* Underlying = nullptr;
			if (FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
			{
				EnumType = EnumProperty->GetEnum();
				Underlying = EnumProperty->GetUnderlyingProperty();
			}
			else if (FByteProperty* ByteProperty = CastField<FByteProperty>(Property))
			{
				EnumType = ByteProperty->Enum;
				Underlying = ByteProperty;
			}
			const int64 Value = EnumType ? FindEnumValue(*EnumType, DisplayName) : INDEX_NONE;
			if (Underlying && Value != INDEX_NONE)
			{
				Underlying->SetIntPropertyValue(Property->ContainerPtrToValuePtr<void>(Data), Value);
			}
			else
			{
				WarnOnce(Struct, Field, *FString::Printf(TEXT("has no enumerator %s"), *DisplayName.ToString()));
			}
		}

		/** A field that is itself a struct. */
		void Nested(FName Field, TFunctionRef<void(FStructWriter&)> Fill)
		{
			if (FStructProperty* Property = Find<FStructProperty>(Field))
			{
				FStructWriter Inner(*Property->Struct, Property->ContainerPtrToValuePtr<void>(Data));
				Fill(Inner);
			}
		}

	private:
		template <typename PropertyT>
		PropertyT* Find(FName Field)
		{
			FProperty* const* Found = Fields.Find(Field);
			if (!Found)
			{
				WarnOnce(Struct, Field, TEXT("is missing"));
				return nullptr;
			}
			PropertyT* Typed = CastField<PropertyT>(*Found);
			if (!Typed)
			{
				WarnOnce(Struct, Field, *FString::Printf(TEXT("is a %s"), *(*Found)->GetCPPType()));
			}
			return Typed;
		}

		const UStruct& Struct;
		void* Data;
		const TMap<FName, FProperty*>& Fields;
	};
}

UIronveilLocomotionDriver::UIronveilLocomotionDriver(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DriverMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(DriverMeshPath));
	DriverAnimClass = TSoftClassPtr<UAnimInstance>(FSoftObjectPath(DriverAnimClassPath));

	// Never drawn and never collides, but it poses every frame: the visible body copies its pose.
	SetHiddenInGame(true);
	SetCastShadow(false);
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCanEverAffectNavigation(false);
	VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

AIronveilCharacter* UIronveilLocomotionDriver::GetCharacter() const
{
	return Cast<AIronveilCharacter>(GetOwner());
}

bool UIronveilLocomotionDriver::StartDriving()
{
	if (bDriving)
	{
		return true;
	}
	USkeletalMesh* LoadedMesh = DriverMesh.LoadSynchronous();
	UClass* LoadedAnimClass = DriverAnimClass.LoadSynchronous();
	AIronveilCharacter* Character = GetCharacter();
	if (!LoadedMesh || !LoadedAnimClass || !Character)
	{
		UE_LOG(LogIronveil, Warning, TEXT("%s has no locomotion: %s or %s is missing (run Tools/ImportGameAnimationSample.ps1)."),
			*GetNameSafe(GetOwner()), *DriverMesh.ToString(), *DriverAnimClass.ToString());
		return false;
	}

	SetSkeletalMeshAsset(LoadedMesh);
	// Nothing sees this skeleton, so its mesh's post-process graph would be wasted work.
	SetDisablePostProcessBlueprint(true);
	SetAnimInstanceClass(LoadedAnimClass);
	// Pose from this frame's movement, and before the body copies the pose.
	AddTickPrerequisiteComponent(Character->GetCharacterMovement());
	Character->GetMesh()->AddTickPrerequisiteComponent(this);
	SetComponentTickEnabled(true);
	bDriving = true;
	return true;
}

void UIronveilLocomotionDriver::StopDriving()
{
	SetComponentTickEnabled(false);
	bDriving = false;
}

void UIronveilLocomotionDriver::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	const AIronveilCharacter* Character = GetCharacter();
	const USkeletalMeshComponent* Body = Character ? Character->GetMesh() : nullptr;
	// Only the body uses this pose, and the body only poses while it is on screen; off screen the work is thrown away.
	if (!Body || !Body->WasRecentlyRendered(OffScreenGraceSeconds))
	{
		return;
	}
	// Stand exactly where the body stands: crouching and network smoothing move the body, not the capsule.
	SetRelativeTransform(Body->GetRelativeTransform());
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
}

void UIronveilLocomotionDriver::WriteAnimationProperties(const UScriptStruct& Struct, void* Data)
{
	const AIronveilCharacter* Character = GetCharacter();
	const UIronveilCharacterMovementComponent* Movement = Character ? Character->GetIronveilMovement() : nullptr;
	if (!Movement)
	{
		return;
	}

	// Once per run: the struct belongs to the sample, so its fields are worth seeing when it changes.
	static bool bLoggedFields = false;
	if (!bLoggedFields)
	{
		bLoggedFields = true;
		FString Fields;
		for (TFieldIterator<FProperty> It(&Struct); It; ++It)
		{
			Fields += FString::Printf(TEXT(" %s(%s)"), *It->GetAuthoredName(), *It->GetCPPType());
		}
		UE_LOG(LogIronveil, Log, TEXT("Locomotion properties %s:%s"), *Struct.GetName(), *Fields);
	}

	const double Now = GetWorld()->GetTimeSeconds();
	const FVector Velocity = Character->GetVelocity();
	const bool bInAir = Movement->IsFalling();
	if (bInAir)
	{
		bWasInAir = true;
		FallVelocity = Velocity;
	}
	else if (bWasInAir)
	{
		bWasInAir = false;
		LandVelocity = FallVelocity;
		LandedTime = Now;
	}
	const bool bJustLanded = LandedTime >= 0.0 && Now - LandedTime < JustLandedTime;

	const bool bCrouched = Character->bIsCrouched;
	const bool bAiming = Character->IsAiming();
	// The owner and the server know the sprint flag; every other machine judges by speed.
	const bool bSprinting = !bCrouched && !bAiming && !bInAir && (Character->IsSprinting() || Velocity.Size2D() > RemoteSprintSpeed);

	// Replicated for everyone: the view pitch, and the facing (characters turn with the view).
	const FRotator Aim = Character->GetBaseAimRotation();
	const FRotator Facing(0.f, Aim.Yaw, 0.f);

	FVector GroundLocation = Character->GetActorLocation() - FVector(0.f, 0.f, Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	FVector GroundNormal = FVector::UpVector;
	if (!bInAir && Movement->CurrentFloor.IsWalkableFloor())
	{
		GroundLocation = Movement->CurrentFloor.HitResult.ImpactPoint;
		GroundNormal = Movement->CurrentFloor.HitResult.ImpactNormal;
	}

	FStructWriter Out(Struct, Data);
	Out.Value(VelocityField, Velocity);
	Out.Value(ActorTransformField, Character->GetActorTransform());
	Out.Rotation(AimingRotationField, Aim);
	Out.Rotation(OrientationIntentField, Facing);
	Out.Value(InputAccelerationField, Movement->GetIntendedAcceleration());
	Out.Number(MaxAccelerationField, Movement->GetMaxAcceleration());
	Out.Number(MaxDecelerationField, Movement->GetMaxBrakingDeceleration());
	Out.Value(GroundLocationField, GroundLocation);
	Out.Value(GroundNormalField, GroundNormal);
	Out.Bool(JustLandedField, bJustLanded);
	Out.Value(LandVelocityField, LandVelocity);
	Out.Enum(GaitField, bSprinting ? SprintGait : (bAiming ? WalkGait : RunGait));
	Out.Enum(StanceField, bCrouched ? CrouchStance : StandStance);
	Out.Enum(MovementModeField, bInAir ? InAirMode : OnGroundMode);
	// Shooters face where they aim, so the body always strafes rather than turning toward its movement.
	Out.Enum(RotationModeField, StrafeRotation);
	Out.Nested(InputStateField, [&](FStructWriter& Input)
	{
		Input.Bool(WantsToSprintField, bSprinting);
		Input.Bool(WantsToWalkField, bAiming);
		Input.Bool(WantsToStrafeField, true);
		Input.Bool(WantsToAimField, bAiming);
		Input.Bool(WantsToCrouchField, bCrouched);
	});
}
