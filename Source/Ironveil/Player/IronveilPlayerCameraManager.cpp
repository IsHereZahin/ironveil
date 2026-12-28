#include "Player/IronveilPlayerCameraManager.h"

#include "Characters/IronveilCameraArm.h"
#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/IronveilLog.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameModes/IronveilGameState.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/WeaponDefinition.h"

namespace
{
	/** Keeps the follow view from swinging overhead or under the floor when the watched player looks straight up or down. */
	constexpr float SpectatePitchLimit = 50.f;
	/** The leaves follow a watched player only from this near (cm): the view flies over the land from one to the next. */
	constexpr double WatchedWithin = 700.0;
	/** Once down, the leaves are back in half a second. */
	constexpr float LandsPerSecond = 2.f;
	/** Nearer than this to somebody's middle the lens is inside them (cm); once it was, it has to be so much farther out again. */
	constexpr double InsideBody = 34.0;
	constexpr double OutOfBody = 10.0;
	/** A camera pushed so near behind a player that their head would fill the picture is within this of it (cm). */
	constexpr double BehindSomebody = 130.0;
}

void AIronveilPlayerCameraManager::UpdateCamera(float DeltaTime)
{
	Super::UpdateCamera(DeltaTime);
	ClearLeavesOfWatched(DeltaTime);
	HideWhoeverHoldsLens();
#if !UE_BUILD_SHIPPING
	const APlayerController* Player = GetOwningPlayerController();
	const AIronveilCharacter* Seen = Player ? Player->GetPawn<AIronveilCharacter>() : nullptr;
	if (Seen && Player->IsLocalController() && UIronveilCharacterMovementComponent::IsMoveLogOn())
	{
		// What this frame's picture is drawn from, to count the frames between a touch and what the player sees of it.
		// MoveLog|view|frame|time|cameraX|cameraY|cameraZ|pitch|yaw|fov|bodyYaw|head X Y Z|right hand X Y Z|left foot X Y Z
		// (the bones from the capsule's middle, in the world's directions).
		const FVector From = Seen->GetActorLocation();
		const auto Bone = [Seen, &From](const TCHAR* Name)
		{
			const FVector At = Seen->GetMesh()->GetSocketLocation(Name) - From;
			return FString::Printf(TEXT("%.1f %.1f %.1f"), At.X, At.Y, At.Z);
		};
		const FVector At = GetCameraLocation();
		const FRotator Way = GetCameraRotation();
		UE_LOG(LogIronveil, Log, TEXT("MoveLog|view|%llu|%.4f|%.1f|%.1f|%.1f|%.2f|%.2f|%.2f|%.1f|%s|%s|%s"), static_cast<uint64>(GFrameCounter), GetWorld()->GetTimeSeconds(),
			At.X, At.Y, At.Z, Way.Pitch, Way.Yaw, GetFOVAngle(), Seen->GetBodyFacing().GetYaw(), *Bone(TEXT("head")), *Bone(TEXT("hand_r")), *Bone(TEXT("foot_l")));
		// MoveLog|lens|frame|cm from the lens to the head's middle|of these ahead|right|up|the head's share of the picture's height (%)|left out of the picture (1)|
		// aiming over the sight or through the scope (1)|the head's height in the world.
		const FVector HeadAt = FIronveilCameraRoom::GetHeadMiddle(*Seen->GetMesh());
		const FVector Head = Way.UnrotateVector(HeadAt - At);
		UE_LOG(LogIronveil, Log, TEXT("MoveLog|lens|%llu|%.1f|%.1f|%.1f|%.1f|%.1f|%d|%d|%.1f"), static_cast<uint64>(GFrameCounter), Head.Size(), Head.X, Head.Y, Head.Z,
			100.0 * FIronveilCameraRoom::GetHeadShare(Head.X), Seen->IsBodyHiddenFromPlayer() ? 1 : 0, Seen->IsViewedInFirstPerson() ? 1 : 0, HeadAt.Z);
		// MoveLog|gun|frame|weapon|rounds in it|the crosshair's angle as drawn|the next round's own|how much nearer a shot has the sight (share)
		if (const AIronveilWeapon* Weapon = Seen->GetEquipment()->GetActiveWeapon())
		{
			UE_LOG(LogIronveil, Log, TEXT("MoveLog|gun|%llu|%s|%d|%.3f|%.3f|%.3f"), static_cast<uint64>(GFrameCounter), *GetNameSafe(Weapon->GetDefinition()),
				Weapon->GetMagazineAmmo(), Weapon->GetCurrentSpread(0.0), Weapon->GetCurrentSpread(), Seen->GetSightKick());
		}
	}
#endif
}

void AIronveilPlayerCameraManager::ClearLeavesOfWatched(float DeltaTime)
{
	const APlayerController* Viewer = GetOwningPlayerController();
	if (!Viewer || !Viewer->IsLocalController())
	{
		return;
	}
	const AActor* Seen = PendingViewTarget.Target ? PendingViewTarget.Target : ViewTarget.Target;
	if (Seen && Seen == Viewer->GetPawn())
	{
		// The own body has told them already, this picture too.
		WatchedView = FIronveilDropView();
		WatchedLands = 0.f;
		return;
	}
	const AIronveilCharacter* Watched = Cast<AIronveilCharacter>(Seen);
	const FVector Eye = GetCameraLocation();
	const FVector Body = Watched ? Watched->GetActorLocation() : Eye;
	const bool bFollows = Watched && Watched->IsAlive() && !FIronveilDepartureCamera::CanFilm(*Watched) && FVector::DistSquared(Eye, Body) < FMath::Square(WatchedWithin);
	WatchedLands = bFollows ? FMath::FInterpConstantTo(WatchedLands, Watched->GetDropStage() == EIronveilDropStage::Canopy ? 1.f : 0.f, DeltaTime, LandsPerSecond) : 0.f;
	WatchedView.ClearLeaves(WatchedLands);
	WatchedView.TellLeaves(*GetWorld(), Body, Eye, GetCameraRotation(), bFollows);
}

const FIronveilCameraRoom* AIronveilPlayerCameraManager::GetSearchBehind(const AIronveilCharacter& Seen) const
{
	// The way aboard is filmed from elsewhere, and over a sight or through a lens the camera is meant to be this near.
	if (!Seen.IsAlive() || Seen.GetDropStage() == EIronveilDropStage::Boarding || Seen.IsViewedInFirstPerson())
	{
		return nullptr;
	}
	// Before the gate a player who touches nothing is shown the gate, from a place of its own.
	if (FVector::DistSquared(GetCameraLocation(), FIronveilCameraRoom::GetHeadMiddle(*Seen.GetMesh())) > FMath::Square(BehindSomebody))
	{
		return nullptr;
	}
	return &Seen == GetOwningPlayerController()->GetPawn() ? &Seen.GetCameraArm().GetSearch() : &Room;
}

void AIronveilPlayerCameraManager::HideWhoeverHoldsLens()
{
	const APlayerController* const Viewer = GetOwningPlayerController();
	if (!Viewer || !Viewer->IsLocalController())
	{
		return;
	}
	const AActor* const Seen = GetViewTarget();
	const FVector Eye = GetCameraLocation();
	for (TActorIterator<AIronveilCharacter> It(GetWorld()); It; ++It)
	{
		const FIronveilCameraRoom* const Search = *It == Seen ? GetSearchBehind(**It) : nullptr;
		It->SetCameraInBody(Search && Search->IsHeadTooNear());
		const bool bWas = HoldLens.Contains(*It);
		if (It->GetDropStage() != EIronveilDropStage::None)
		{
			// In the air and on the way aboard a body is shown and hidden by its own rules.
			HoldLens.Remove(*It);
			continue;
		}
		const FVector Off = Eye - It->GetActorLocation();
		const double Reach = InsideBody + (bWas ? OutOfBody : 0.0);
		const bool bIs = *It != Seen && It->IsAlive() && Off.SizeSquared2D() < FMath::Square(Reach) && FMath::Abs(Off.Z) < It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		if (bIs == bWas)
		{
			continue;
		}
		It->GetMesh()->SetHiddenInGame(bIs, /*bPropagateToChildren*/ true);
		if (bIs)
		{
			HoldLens.Add(*It);
		}
		else
		{
			HoldLens.Remove(*It);
		}
	}
}

void AIronveilPlayerCameraManager::EndPlay(const EEndPlayReason::Type Reason)
{
	// The window outlives this world.
	DepartureCloud.Clear();
	Super::EndPlay(Reason);
}

void AIronveilPlayerCameraManager::UpdateViewTarget(FTViewTarget& OutVT, float DeltaTime)
{
	const FIronveilDepartureFrame Before{ OutVT.POV.Location, OutVT.POV.Rotation, OutVT.POV.FOV };
	FollowViewTarget(OutVT, DeltaTime);
	FilmDeparture(OutVT, DeltaTime, Before);
}

void AIronveilPlayerCameraManager::FilmDeparture(FTViewTarget& OutVT, float DeltaTime, const FIronveilDepartureFrame& Before)
{
	APlayerController* Viewer = GetOwningPlayerController();
	const AIronveilCharacter* Watched = Cast<AIronveilCharacter>(OutVT.Target);
	const AIronveilGameState* State = GetWorld()->GetGameState<AIronveilGameState>();
	const bool bFilming = Viewer && Watched && FIronveilDepartureCamera::CanFilm(*Watched);
	bool bCut = false;
	if (bFilming)
	{
		FIronveilDepartureFrame Frame;
		bCut = DepartureCamera.Film(*Watched, Viewer->GetControlRotation(), DeltaTime, Before, Frame);
		OutVT.POV.Location = Frame.Location;
		OutVT.POV.Rotation = Frame.Rotation;
		OutVT.POV.FOV = Frame.FieldOfView;
		DepartureCamera.AdaptEye(OutVT.POV);
	}
	else
	{
		bCut = DepartureCamera.End();
	}
	if (!bFilming && Viewer && Watched && Watched == Viewer->GetPawn() && State && State->IsBeforeFlight() && State->GetDeparture().IsSet())
	{
		FIronveilDepartureFrame Frame{ OutVT.POV.Location, OutVT.POV.Rotation, OutVT.POV.FOV };
		bCut |= GateView.Film(*Viewer, *Watched, DeltaTime, Frame);
		OutVT.POV.Location = Frame.Location;
		OutVT.POV.Rotation = Frame.Rotation;
		OutVT.POV.FOV = Frame.FieldOfView;
	}
	else
	{
		GateView.End();
	}
	if (DepartureCamera.IsBesideStrip())
	{
		DepartureHaze.Thin(*GetWorld(), OutVT.POV.FOV);
	}
	else
	{
		DepartureHaze.GiveBack();
	}
	if (bCut)
	{
		// Nothing of the last picture may be drawn on into this one.
		SetGameCameraCutThisFrame();
	}
	DepartureCloud.Update(*GetWorld(), bFilming);
}

void AIronveilPlayerCameraManager::FollowViewTarget(FTViewTarget& OutVT, float DeltaTime)
{
	const APawn* Watched = Cast<APawn>(OutVT.Target);
	const APlayerController* OwningController = GetOwningPlayerController();
	if (!Watched || !OwningController || Watched == OwningController->GetPawn())
	{
		SmoothedTarget.Reset();
		Room.Forget(SpectateDistance);
		Super::UpdateViewTarget(OutVT, DeltaTime);
		return;
	}

	// On other machines a pawn's aim is its yaw plus the replicated view pitch.
	FRotator AimRotation = Watched->GetBaseAimRotation();
	AimRotation.Pitch = FMath::ClampAngle(AimRotation.Pitch, -SpectatePitchLimit, SpectatePitchLimit);
	AimRotation.Roll = 0.f;
	if (SmoothedTarget.Get() != Watched)
	{
		SmoothedTarget = Watched;
		Room.Forget(SpectateDistance);
		SmoothedRotation = AimRotation;
	}
	else
	{
		SmoothedRotation = FMath::RInterpTo(SmoothedRotation, AimRotation, DeltaTime, SpectateRotationSpeed);
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilSpectateCamera), false, Watched);
	if (const APawn* OwnPawn = OwningController->GetPawn())
	{
		Params.AddIgnoredActor(OwnPawn);
	}
	FIronveilCameraRoom::FArm Arm;
	Arm.Pivot = Watched->GetPawnViewLocation();
	Arm.View = SmoothedRotation.Quaternion();
	Arm.Back = SpectateDistance;
	Arm.Aside = FVector2D(0.0, SpectateHeight);
	const AIronveilCharacter* Player = Cast<AIronveilCharacter>(Watched);
	// Falling and hanging from the canopy they lie or swing about: the plain arm, high over them.
	if (Player && Player->IsAlive() && Player->GetDropStage() == EIronveilDropStage::None)
	{
		Arm.Head = FIronveilCameraRoom::GetHeadMiddle(*Player->GetMesh()) - Arm.Pivot;
	}
	OutVT.POV.Location = Room.Find(*GetWorld(), Arm, Params, DeltaTime);
	OutVT.POV.Rotation = SmoothedRotation;
	OutVT.POV.FOV = DefaultFOV;
}
