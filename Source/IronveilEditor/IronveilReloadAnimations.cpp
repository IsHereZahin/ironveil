#include "IronveilReloadAnimations.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Characters/IronveilAnimInstance.h"
#include "Definitions/IronveilStarterDefinitions.h"
#include "IronveilEditorAssets.h"
#include "IronveilPoseCraft.h"
#include "Weapons/WeaponDefinition.h"

namespace IronveilReloadAnimationsDetail
{
	using namespace IronveilPoseCraft;

	/** Lengths in cm, angles in degrees. Where a weapon is held while it is reloaded, from how it is aimed. */
	struct FReady
	{
		/** The grip's way there. */
		FVector Grip = FVector(0.f, 2.f, -7.f);
		/** The muzzle up and to the left, and the weapon rolled so that its underside looks to the left hand. */
		float Up = 26.f;
		float ToLeft = 6.f;
		float Cant = 22.f;
		/** The eyes go to the well: to the left and down. */
		float LookLeft = 10.f;
		float LookDown = 8.f;
		/** Which way the elbows go from the shoulders. */
		FVector RightElbow = FVector(-34.f, -18.f, -34.f);
		FVector LeftElbow = FVector(30.f, -8.f, -46.f);
		/** Along the weapon: which way what the hand holds comes out of it, as far as it takes to be clear. */
		FVector Out = FVector(1.f, 1.5f, -9.f);
	};

	struct FGun
	{
		const UWeaponDefinition* Definition;
		FReady Ready;
		/** The left hand round the magazine or the shell. */
		FHandShape Hand;
	};

	/** Close to the chest and under the eyes, its magazine straight down onto the open palm. */
	FReady ReadyPistol()
	{
		FReady Ready;
		Ready.Grip = FVector(1.f, -13.f, -3.f);
		Ready.Up = 24.f;
		Ready.ToLeft = 4.f;
		Ready.Cant = 12.f;
		Ready.LookLeft = -2.f;
		Ready.LookDown = 14.f;
		Ready.RightElbow = FVector(-30.f, -14.f, -40.f);
		Ready.LeftElbow = FVector(34.f, -6.f, -44.f);
		Ready.Out = FVector(0.f, -3.7f, -11.5f);
		return Ready;
	}

	/** Rolled farther over: the shells go in from below. */
	FReady ReadyShotgun()
	{
		FReady Ready;
		Ready.Grip = FVector(0.f, 1.f, -6.f);
		Ready.Up = 16.f;
		Ready.Cant = 40.f;
		Ready.LookDown = 10.f;
		Ready.Out = FVector(1.5f, 0.f, -5.f);
		return Ready;
	}

	TArray<FGun> Guns()
	{
		const FHandShape Magazine = { { { -2.f, { 6.f, 29.f, 19.f } }, { -5.f, { 49.f, 36.f, 34.f } }, { -6.f, { 45.f, 38.f, 30.f } }, { -6.f, { 43.f, 28.f, 34.f } } },
			4.f, 11.f, { 4.f, 9.f }, 0.f };
		const FHandShape Slim = { { { 2.f, { 14.f, 34.f, 22.f } }, { -4.f, { 44.f, 53.f, 33.f } }, { -4.f, { 43.f, 54.f, 31.f } }, { -6.f, { 38.f, 46.f, 38.f } } },
			-23.f, -4.f, { 5.f, 10.f }, 0.f };
		const FHandShape Short = { { { -8.f, { 15.f, 16.f, 22.f } }, { -4.f, { 23.f, 48.f, 35.f } }, { -7.f, { 22.f, 50.f, 32.f } }, { 0.f, { 42.f, 36.f, 36.f } } },
			-1.f, 23.f, { 19.f, 11.f }, 0.f };
		const FHandShape Palm = { { { -3.f, { 34.f, 46.f, 30.f } }, { 0.f, { 40.f, 46.f, 30.f } }, { 1.f, { 46.f, 44.f, 30.f } }, { 3.f, { 52.f, 42.f, 30.f } } },
			-14.f, -18.f, { 18.f, 16.f }, 0.f };
		const FHandShape Shell = { { { -2.f, { 30.f, 36.f, 22.f } }, { 0.f, { 28.f, 36.f, 22.f } }, { 1.f, { 34.f, 38.f, 24.f } }, { 3.f, { 42.f, 36.f, 28.f } } },
			-29.f, -12.f, { 13.f, 7.f }, 0.f };
		return {
			{ GetDefault<UWeaponDef_AssaultRifle>(), FReady(), Magazine },
			{ GetDefault<UWeaponDef_SMG>(), FReady(), Slim },
			{ GetDefault<UWeaponDef_DMR>(), FReady(), Magazine },
			{ GetDefault<UWeaponDef_Sniper>(), FReady(), Short },
			{ GetDefault<UWeaponDef_Shotgun>(), ReadyShotgun(), Shell },
			{ GetDefault<UWeaponDef_Pistol>(), ReadyPistol(), Palm },
		};
	}

	/** At the belt before the left hip: the wrist, and the hand from its fingers ahead and its palm up. */
	struct FBelt
	{
		FVector Wrist = FVector(20.f, 13.f, 102.f);
		FQuat Turn = Twist(44.f) * Lift(-22.f) * Roll(67.f);
		/** Which way the elbow goes from the shoulder; as FReady has it, if not set. */
		TOptional<FVector> Elbow;
	};

	/** The shoulder is ahead of the belt over bent knees: the elbow goes back, the fingers down to the hip, and the hand stays off the thigh. */
	FBelt CrouchedBelt()
	{
		FBelt Belt;
		Belt.Wrist = FVector(20.f, 13.f, 105.f);
		Belt.Turn = Twist(60.f) * Lift(-60.f) * Roll(60.f);
		Belt.Elbow = FVector(40.f, -34.f, -34.f);
		return Belt;
	}

	enum class ELeftHand : uint8
	{
		/** Where it holds the weapon to aim it. */
		Guard,
		/** With what it holds in its place in the weapon. */
		Weapon,
		Belt,
	};

	struct FStep
	{
		/** Of the reload. */
		float Share = 0.f;
		/** 0 aimed, 1 as FReady has it. */
		float Ready = 1.f;
		ELeftHand Hand = ELeftHand::Guard;
		/** Off from there: along the weapon, or at the belt along the body. */
		FVector Off = FVector::ZeroVector;
		/** The weapon gives by this much as the hand pushes up into it. */
		float Push = 0.f;
	};

	/** Times: FWeaponPresentation::ReloadHandTimes. */
	TArray<FStep> ChangeMagazine(TConstArrayView<float> Times, const FVector& Out)
	{
		const float Take = Times[0];
		const float Home = Times[1];
		return {
			{ 0.f, 0.f, ELeftHand::Guard },
			{ Take - 0.02f, 1.f, ELeftHand::Weapon },
			{ Take + 0.01f, 1.f, ELeftHand::Weapon },
			{ Take + 0.1f, 1.f, ELeftHand::Weapon, Out },
			{ Take + 0.27f, 1.f, ELeftHand::Belt },
			// The full one is taken just under where the empty one went.
			{ Take + 0.35f, 1.f, ELeftHand::Belt, FVector(0.f, 1.f, -4.f) },
			{ Home - 0.08f, 1.f, ELeftHand::Weapon, Out },
			{ Home, 1.f, ELeftHand::Weapon, FVector::ZeroVector, 1.2f },
			{ Home + 0.05f, 1.f, ELeftHand::Weapon },
			{ Home + 0.16f, 0.35f, ELeftHand::Guard },
			{ 1.f, 0.f, ELeftHand::Guard },
		};
	}

	TArray<FStep> FeedRounds(TConstArrayView<float> Times, const FVector& Out)
	{
		TArray<FStep> Steps = { { 0.f, 0.f, ELeftHand::Guard } };
		for (int32 Index = 0; Index + 1 < Times.Num(); Index += 2)
		{
			const float Take = Times[Index];
			const float Home = Times[Index + 1];
			Steps.Add({ Take - 0.02f, 1.f, ELeftHand::Belt });
			Steps.Add({ Take + 0.01f, 1.f, ELeftHand::Belt, FVector(0.f, 1.f, -3.f) });
			Steps.Add({ Home - 0.05f, 1.f, ELeftHand::Weapon, Out });
			Steps.Add({ Home, 1.f, ELeftHand::Weapon, FVector::ZeroVector, 0.8f });
			Steps.Add({ Home + 0.03f, 1.f, ELeftHand::Weapon, Out });
		}
		Steps.Add({ Times.Last() + 0.1f, 0.35f, ELeftHand::Guard });
		Steps.Add({ 1.f, 0.f, ELeftHand::Guard });
		return Steps;
	}

	/** Aim: how the hold style aims, the weapon straight ahead. The feet, the hips and most of the back stay as they are in it. */
	FPose PoseAt(const FReferenceSkeleton& Bones, const FPose& Aim, const FGun& Gun, const FBelt& Belt, const FStep& Step, FShortfall& Short)
	{
		const FReady& Ready = Gun.Ready;
		const FWeaponPresentation& Presentation = Gun.Definition->Presentation;
		const float Share = Step.Ready;
		FPose Pose(Bones);
		Pose.TakeFrom(Aim.GetLocal());
		Pose.Turn(TEXT("spine_05"), Lift(-3.f * Share));
		Pose.Turn(TEXT("neck_01"), Twist(-0.4f * Ready.LookLeft * Share) * Lift(-0.4f * Ready.LookDown * Share));
		Pose.Turn(TEXT("head"), Twist(-0.6f * Ready.LookLeft * Share) * Lift(-0.6f * Ready.LookDown * Share));

		// The elbows start from where the aim has them, or the first pose would not be the aim's.
		auto Elbow = [&Aim, Share](bool bLeft, const FVector& There)
		{
			return FMath::Lerp(Aim.Position(Sided(TEXT("lowerarm"), bLeft)) - Aim.Position(Sided(TEXT("upperarm"), bLeft)), There, static_cast<double>(Share));
		};
		const FTransform& AimedRight = Aim.Transform(TEXT("hand_r"));
		const FVector AimedGrip = AimedRight.TransformPositionNoScale(SocketInHand);
		const FQuat Turned = Twist(-Ready.ToLeft * Share) * Lift(Ready.Up * Share) * Roll(Ready.Cant * Share);
		const FTransform Weapon(Turned, AimedGrip + Ready.Grip * Share + Turned * FVector(0.f, 0.f, Step.Push));
		const FQuat RightHand = Turned * AimedRight.GetRotation();
		PlaceArm(Pose, false, Weapon.GetLocation() - RightHand * SocketInHand, Elbow(false, Ready.RightElbow), Short);
		Pose.Orient(TEXT("hand_r"), RightHand);

		if (Step.Hand == ELeftHand::Guard)
		{
			const FTransform& AimedLeft = Aim.Transform(TEXT("hand_l"));
			PlaceArm(Pose, true, Weapon.TransformPositionNoScale(AimedLeft.GetLocation() - AimedGrip + Presentation.LeftHandShift), Elbow(true, Ready.LeftElbow), Short);
			Pose.Orient(TEXT("hand_l"), Turned * AimedLeft.GetRotation());
			return Pose;
		}
		const FPose Rest(Bones);
		Pose.CopyBelow(TEXT("hand_l"), Rest);
		ShapeHand(Pose, true, Gun.Hand);
		const bool bAtBelt = Step.Hand == ELeftHand::Belt;
		const FVector Wrist = bAtBelt ? Belt.Wrist + Step.Off : Weapon.TransformPositionNoScale(Presentation.ReloadHand.GetLocation() + Step.Off);
		PlaceArm(Pose, true, Wrist, Elbow(true, bAtBelt ? Belt.Elbow.Get(Ready.LeftElbow) : Ready.LeftElbow), Short);
		Pose.Orient(TEXT("hand_l"), bAtBelt ? HandFromPalmUp(Rest, true, Belt.Turn) : Turned * Presentation.ReloadHand.GetRotation());
		return Pose;
	}

	/** Stance: how the clips over bent knees are named, or nothing. The trunk and the feet are that aim's. */
	UAnimSequence* WriteReload(USkeleton* Skeleton, const FReferenceSkeleton& Bones, const FGun& Gun, const FBelt& Belt, const TCHAR* Stance)
	{
		const FWeaponPresentation& Presentation = Gun.Definition->Presentation;
		const FString Name = Presentation.ReloadMontage.GetAssetName() + Stance;
		const TArray<float>& Times = Presentation.ReloadHandTimes;
		const UAnimSequence* const AimClip = LoadClip(FString::Printf(TEXT("/Game/Characters/Animations/A_%s_Aim%s"), *Presentation.HoldStyle.ToString(), Stance));
		if (!AimClip || Times.Num() < 2 || Times.Num() % 2 != 0)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s names no hold or no times for the hand."), *Gun.Definition->GetName());
			return nullptr;
		}
		FPose Aim(Bones);
		Aim.TakeFrom(*AimClip, 0.0);

		FShortfall Short;
		TArray<FKeyPose> Keys;
		// What comes off the weapon leaves it open; what does not is fed into it.
		for (const FStep& Step : Presentation.OpenMesh.IsNull() ? FeedRounds(Times, Gun.Ready.Out) : ChangeMagazine(Times, Gun.Ready.Out))
		{
			Keys.Add({ Step.Share * Gun.Definition->Firing.ReloadDuration, PoseAt(Bones, Aim, Gun, Belt, Step, Short).GetLocal() });
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Reload|%s|%s"), *Name, *Short.ToString());
		return WriteClip(Name + TEXT("_Clip"), Skeleton, Keys, FramesPerSecond, EBetweenKeys::Through);
	}

	/** Both stances in one montage: whoever bends his knees in the middle of it goes on in the other at the same moment. */
	bool BuildReload(USkeleton* Skeleton, const FReferenceSkeleton& Bones, const FGun& Gun)
	{
		const FString Name = Gun.Definition->Presentation.ReloadMontage.GetAssetName();
		if (Name.IsEmpty())
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s names no reload."), *Gun.Definition->GetName());
			return false;
		}
		UAnimSequence* const Standing = WriteReload(Skeleton, Bones, Gun, FBelt(), TEXT(""));
		UAnimSequence* const Crouched = WriteReload(Skeleton, Bones, Gun, CrouchedBelt(), TEXT("_Crouched"));
		return MakeSectionedMontage(Name, Standing, Skeleton, { { TEXT("Reload"), 0.f, NAME_None } }, TEXT("DefaultSlot"), 0.1f, 0.2f,
			{ { UIronveilAnimInstance::CrouchedSlot, Crouched } }) != nullptr;
	}
}

bool IronveilReloadAnimations::Build(USkeleton* Skeleton)
{
	using namespace IronveilReloadAnimationsDetail;

	if (!Skeleton)
	{
		return false;
	}
	const FReferenceSkeleton Bones = GetOwnBones(*Skeleton);
	bool bOk = true;
	for (const FGun& Gun : Guns())
	{
		bOk &= BuildReload(Skeleton, Bones, Gun);
	}
	return bOk;
}
