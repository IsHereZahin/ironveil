#include "Core/IronveilTestCommands.h"

#include "AIController.h"
#include "BrainComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "Combat/DamagePipeline.h"
#include "Combat/DamageTypes.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/IronveilGameplayTags.h"
#include "Core/IronveilLog.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameModes/IronveilBattleRoyaleGameMode.h"
#include "HAL/IConsoleManager.h"
#include "Definitions/IronveilStarterDefinitions.h"
#include "Items/ItemDefinition.h"
#include "Items/ItemPickup.h"
#include "Items/LootBox.h"
#include "Player/IronveilPlayerController.h"
#include "Player/IronveilPlayerState.h"
#include "TimerManager.h"
#include "Weapons/ShotEffectsSubsystem.h"
#include "Weapons/WeaponEffects.h"

#if !UE_BUILD_SHIPPING
namespace
{
	/**
	 * Moves the first hostile bot (or, with a third argument 'teammate', the first bot on the player's team) to
	 * Distance cm in front of the local player and Right cm to its right, facing the player, and stops its brain, so it
	 * stands still as a target for aim tests. Runs only where the bot is simulated (single player or the host).
	 */
	void PlaceTestTarget(const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
		const APawn* Viewer = Player ? Player->GetPawn() : nullptr;
		if (!Viewer || !Viewer->HasAuthority())
		{
			UE_LOG(LogIronveil, Warning, TEXT("ironveil.PlaceTestTarget needs a local player with authority (single player or host)."));
			return;
		}
		const float Distance = Args.IsValidIndex(0) ? FCString::Atof(*Args[0]) : 1000.f;
		const float Right = Args.IsValidIndex(1) ? FCString::Atof(*Args[1]) : 0.f;
		const bool bTeammate = Args.IsValidIndex(2) && Args[2] == TEXT("teammate");
		const int32 ViewerTeam = AIronveilPlayerState::GetTeamIdOf(Viewer);
		const FRotator Facing(0.f, Player->GetControlRotation().Yaw, 0.f);

		for (TActorIterator<AIronveilCharacter> It(World); It; ++It)
		{
			AIronveilCharacter* Bot = *It;
			AAIController* Brain = Cast<AAIController>(Bot->GetController());
			const bool bWanted = bTeammate ? (ViewerTeam != INDEX_NONE && AIronveilPlayerState::GetTeamIdOf(Bot) == ViewerTeam) : AIronveilPlayerState::AreHostile(Viewer, Bot);
			if (!Brain || !Bot->IsAlive() || !bWanted)
			{
				continue;
			}
			const FVector Location = Viewer->GetActorLocation() + Facing.RotateVector(FVector(Distance, Right, 0.f));
			const FRotator TowardPlayer = Facing + FRotator(0.f, 180.f, 0.f);
			// The bot's controller restarts its brain every tick, so the controller is paused as well.
			Brain->SetActorTickEnabled(false);
			Brain->StopMovement();
			if (UBrainComponent* Logic = Brain->GetBrainComponent())
			{
				Logic->StopLogic(TEXT("Test target"));
			}
			Brain->ClearFocus(EAIFocusPriority::Gameplay);
			Brain->SetControlRotation(TowardPlayer);
			Bot->TeleportTo(Location, TowardPlayer, /*bIsATest*/ false, /*bNoCheck*/ true);
			Bot->GetCharacterMovement()->StopMovementImmediately();
			UE_LOG(LogIronveil, Log, TEXT("Test target: %s placed %.0f cm ahead, %.0f cm right of %s."), *Bot->GetName(), Distance, Right, *Viewer->GetName());
			return;
		}
		UE_LOG(LogIronveil, Warning, TEXT("ironveil.PlaceTestTarget found no %s bot."), bTeammate ? TEXT("teammate") : TEXT("hostile"));
	}

	FAutoConsoleCommandWithWorldAndArgs CmdPlaceTestTarget(
		TEXT("ironveil.PlaceTestTarget"),
		TEXT("Development builds only. 'ironveil.PlaceTestTarget <cm ahead> <cm right> [teammate]': parks the first hostile (or teammate) bot there, facing the local player, as a still aim-test target (single player or host)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&PlaceTestTarget));

	/**
	 * 'ironveil.DropItem <item class> <count>': the local player's bag Drop for that item (a class name such as
	 * AmmoDef_Rifle or WeaponDef_Pistol), sent to the server like the bag screen's button.
	 */
	void DropItem(const TArray<FString>& Args, UWorld* World)
	{
		AIronveilPlayerController* Player = World ? Cast<AIronveilPlayerController>(World->GetFirstPlayerController()) : nullptr;
		UClass* Item = Args.IsValidIndex(0) ? FindFirstObject<UClass>(*Args[0], EFindFirstObjectOptions::NativeFirst) : nullptr;
		if (!Player || !Item || !Item->IsChildOf(UItemDefinition::StaticClass()))
		{
			UE_LOG(LogIronveil, Warning, TEXT("ironveil.DropItem needs a local player and an item class name."));
			return;
		}
		Player->RequestDropItem(Item, Args.IsValidIndex(1) ? FCString::Atoi(*Args[1]) : 1);
	}

	/**
	 * 'ironveil.ItemCatalog': every item in the game laid out in rows on the ground ahead of the local player (single
	 * player or host), one category to a row, for looking them over side by side.
	 */
	void ItemCatalog(const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
		const APawn* Pawn = Player ? Player->GetPawn() : nullptr;
		if (!Pawn || !Pawn->HasAuthority())
		{
			UE_LOG(LogIronveil, Warning, TEXT("ironveil.ItemCatalog needs a local player with authority."));
			return;
		}
		const FVector Forward = FRotator(0.f, Pawn->GetActorRotation().Yaw, 0.f).Vector();
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
		const FVector Start = Pawn->GetActorLocation() + Forward * 350.f;
		constexpr float Spacing = 110.f;
		constexpr float RowGap = 150.f;
		int32 Row = -1;
		int32 Column = 0;
		UClass* LastKind = nullptr;
		for (const TSubclassOf<UItemDefinition>& Item : IronveilItems::AllItems())
		{
			// A new row for each kind of item (the definitions' direct base class).
			UClass* Kind = Item->GetSuperClass();
			if (Kind != LastKind || Column >= 6)
			{
				LastKind = Kind;
				++Row;
				Column = 0;
			}
			FVector Spot = Start + Forward * (Row * RowGap) + Right * ((Column - 2.5f) * Spacing);
			FHitResult Ground;
			if (World->LineTraceSingleByChannel(Ground, Spot + FVector(0.f, 0.f, 300.f), Spot - FVector(0.f, 0.f, 600.f), ECC_Visibility))
			{
				Spot = Ground.ImpactPoint + FVector(0.f, 0.f, 45.f);
			}
			FItemGrant Grant;
			Grant.Item = Item;
			Grant.Count = Item->IsChildOf(UAmmoDefinition::StaticClass()) ? 30 : 1;
			const FTransform Transform(Spot);
			if (AIronveilItemPickup* Pickup = World->SpawnActorDeferred<AIronveilItemPickup>(AIronveilItemPickup::StaticClass(), Transform, nullptr, nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
			{
				Pickup->SetContents(Grant, /*InRespawnSeconds*/ 0.f);
				Pickup->FinishSpawning(Transform);
			}
			++Column;
		}
	}

	FAutoConsoleCommandWithWorldAndArgs CmdItemCatalog(
		TEXT("ironveil.ItemCatalog"),
		TEXT("Development builds only. Lays every item out in rows ahead of the local player (single player or host)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ItemCatalog));

	/** 'ironveil.GiveItem <item class> [count]': gives the local player items by the pickups' rules (single player or host). */
	void GiveItem(const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
		AIronveilCharacter* Character = Player ? Cast<AIronveilCharacter>(Player->GetPawn()) : nullptr;
		UClass* Item = Args.IsValidIndex(0) ? FindFirstObject<UClass>(*Args[0], EFindFirstObjectOptions::NativeFirst) : nullptr;
		if (!Character || !Character->HasAuthority() || !Item || !Item->IsChildOf(UItemDefinition::StaticClass()))
		{
			UE_LOG(LogIronveil, Warning, TEXT("ironveil.GiveItem needs a local player with authority and an item class."));
			return;
		}
		FItemGrant Grant;
		Grant.Item = Item;
		Grant.Count = Args.IsValidIndex(1) ? FMath::Max(FCString::Atoi(*Args[1]), 1) : 1;
		TArray<FItemGrant> Replaced;
		const int32 Given = AIronveilItemPickup::GiveItem(*Character, Grant, /*bAllowSwap*/ true, Replaced);
		UE_LOG(LogIronveil, Log, TEXT("ironveil.GiveItem: %d of %s."), Given, *Item->GetName());
	}

	FAutoConsoleCommandWithWorldAndArgs CmdGiveItem(
		TEXT("ironveil.GiveItem"),
		TEXT("Development builds only. 'ironveil.GiveItem <item class> [count]': gives the local player items (single player or host)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&GiveItem));

	/** 'ironveil.Blast <cm ahead> [cm right]': a grenade's burst on the ground there, harmless, to look at. */
	void Blast(const TArray<FString>& Args, UWorld* World)
	{
		const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
		const APawn* Pawn = Player ? Player->GetPawn() : nullptr;
		if (!Pawn)
		{
			UE_LOG(LogIronveil, Warning, TEXT("ironveil.Blast needs a local player."));
			return;
		}
		const FRotator Facing(0.f, Player->GetControlRotation().Yaw, 0.f);
		const FVector Aside(Args.IsValidIndex(0) ? FCString::Atof(*Args[0]) : 1000.f, Args.IsValidIndex(1) ? FCString::Atof(*Args[1]) : 0.f, 0.f);
		FVector Spot = Pawn->GetActorLocation() + Facing.RotateVector(Aside);
		FHitResult Ground;
		if (World->LineTraceSingleByChannel(Ground, Spot + FVector(0.f, 0.f, 1000.f), Spot - FVector(0.f, 0.f, 2000.f), ECC_WorldStatic))
		{
			Spot = Ground.ImpactPoint + FVector(0.f, 0.f, 5.f);
		}
		if (AIronveilExplosionEffect* Burst = World->SpawnActor<AIronveilExplosionEffect>(Spot, FRotator::ZeroRotator))
		{
			Burst->Play();
			UE_LOG(LogIronveil, Log, TEXT("ironveil.Blast: at %s."), *Spot.ToCompactString());
		}
	}

	FAutoConsoleCommandWithWorldAndArgs CmdBlast(
		TEXT("ironveil.Blast"),
		TEXT("Development builds only. 'ironveil.Blast <cm ahead> [cm right]': plays a grenade's burst on the ground there, without damage."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Blast));

	/** 'ironveil.ShotEffects': logs what the shots since the last call showed, and how many actors that spawned. */
	void ReportShotEffects(const TArray<FString>& Args, UWorld* World)
	{
		if (UShotEffectsSubsystem* Effects = World ? World->GetSubsystem<UShotEffectsSubsystem>() : nullptr)
		{
			Effects->ReportCounts();
		}
	}

	FAutoConsoleCommandWithWorldAndArgs CmdShotEffects(
		TEXT("ironveil.ShotEffects"),
		TEXT("Development builds only. 'ironveil.ShotEffects': logs the tracers, impacts and cases shown since the last call, and the actors spawned for them."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ReportShotEffects));

	FAutoConsoleCommandWithWorldAndArgs CmdDropItem(
		TEXT("ironveil.DropItem"),
		TEXT("Development builds only. 'ironveil.DropItem <item class> <count>': the bag screen's Drop for that item."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&DropItem));

	/**
	 * 'ironveil.ViewFrom <X> <Y> <Z> <pitch> <yaw>': the local player looks through a still camera there (world cm and
	 * degrees) until 'ironveil.ViewFrom' with no arguments gives the view back, for pictures of a map. Screenshots
	 * keep working, unlike with the debug camera, because the player keeps its controller.
	 */
	void ViewFrom(const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
		if (!Player)
		{
			return;
		}
		static TWeakObjectPtr<ACameraActor> Camera;
		if (Args.Num() < 5)
		{
			Player->SetViewTarget(Player->GetPawn());
			return;
		}
		if (!Camera.IsValid())
		{
			FActorSpawnParameters Parameters;
			Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Camera = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FTransform::Identity, Parameters);
		}
		const FVector Location(FCString::Atof(*Args[0]), FCString::Atof(*Args[1]), FCString::Atof(*Args[2]));
		const FRotator Rotation(FCString::Atof(*Args[3]), FCString::Atof(*Args[4]), 0.f);
		Camera->SetActorLocationAndRotation(Location, Rotation);
		Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
		Player->SetViewTarget(Camera.Get());
	}

	FAutoConsoleCommandWithWorldAndArgs CmdViewFrom(
		TEXT("ironveil.ViewFrom"),
		TEXT("Development builds only. 'ironveil.ViewFrom <X> <Y> <Z> <pitch> <yaw>': look through a still camera there; no arguments to stop."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ViewFrom));

	/**
	 * 'ironveil.GoTo <X> <Y> [<yaw>] [<cm above>]': stands the local player's pawn on whatever is under world X, Y (traced down
	 * from high above) or, for one who is falling, that far above it, facing yaw, for walks and pictures on a map whose heights are not known by heart. Standalone only:
	 * a client's server would put the pawn back.
	 */
	void GoTo(const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
		APawn* Pawn = Player ? Player->GetPawn() : nullptr;
		if (!Pawn || Args.Num() < 2)
		{
			return;
		}
		const FVector2D Spot(FCString::Atof(*Args[0]), FCString::Atof(*Args[1]));
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IronveilGoTo), /*bTraceComplex*/ false, Pawn);
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, FVector(Spot, 50000.f), FVector(Spot, -10000.f), ECC_Visibility, QueryParams))
		{
			UE_LOG(LogIronveil, Warning, TEXT("GoTo: nothing to stand on at %s."), *Spot.ToString());
			return;
		}
		const float Yaw = Args.Num() >= 3 ? FCString::Atof(*Args[2]) : Pawn->GetActorRotation().Yaw;
		const float Above = Args.Num() >= 4 ? FCString::Atof(*Args[3]) : 5.f;
		Pawn->SetActorLocationAndRotation(Hit.ImpactPoint + FVector(0.f, 0.f, Pawn->GetSimpleCollisionHalfHeight() + Above), FRotator(0.f, Yaw, 0.f),
			/*bSweep*/ false, nullptr, ETeleportType::TeleportPhysics);
		Player->SetControlRotation(FRotator(0.f, Yaw, 0.f));
		UE_LOG(LogIronveil, Log, TEXT("GoTo: standing at %s."), *Hit.ImpactPoint.ToString());
	}

	/**
	 * 'ironveil.Gather [<cm ahead>] [<cm apart>]': the server stands every other human's pawn in a row ahead of the
	 * local player, facing the same way, so players on delayed connections can be watched from close by.
	 */
	void Gather(const TArray<FString>& Args, UWorld* World)
	{
		const APlayerController* Host = World ? World->GetFirstPlayerController() : nullptr;
		const APawn* HostPawn = Host ? Host->GetPawn() : nullptr;
		if (!HostPawn || World->GetNetMode() == NM_Client)
		{
			return;
		}
		const float Ahead = Args.IsValidIndex(0) ? FCString::Atof(*Args[0]) : 500.f;
		const float Apart = Args.IsValidIndex(1) ? FCString::Atof(*Args[1]) : 300.f;
		int32 Place = 0;
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APawn* Pawn = It->IsValid() ? (*It)->GetPawn() : nullptr;
			if (Pawn && Pawn != HostPawn)
			{
				const FVector Spot = HostPawn->GetActorLocation() + HostPawn->GetActorForwardVector() * Ahead + HostPawn->GetActorRightVector() * (Apart * Place++) + FVector(0.f, 0.f, 30.f);
				Pawn->TeleportTo(Spot, HostPawn->GetActorRotation());
				(*It)->ClientSetRotation(HostPawn->GetActorRotation());
				UE_LOG(LogIronveil, Log, TEXT("Gather: %s stands at %s."), *Pawn->GetName(), *Pawn->GetActorLocation().ToString());
			}
		}
	}

	/**
	 * 'ironveil.GoToVault [guest]': the server looks round the local player for the nearest place on open ground from which
	 * something can be vaulted after three metres' run, and stands the player at the start of that run, facing it. With
	 * 'guest' the first other human stands there instead, so a vault over a delayed connection can be tested.
	 */
	void GoToVault(const TArray<FString>& Args, UWorld* World)
	{
		constexpr float Step = 150.f;
		constexpr float RunUp = 300.f;
		constexpr int32 Rings = 40;
		constexpr int32 Ways = 8;
		APlayerController* const Player = World ? World->GetFirstPlayerController() : nullptr;
		AIronveilCharacter* const Character = Player ? Cast<AIronveilCharacter>(Player->GetPawn()) : nullptr;
		const UIronveilCharacterMovementComponent* const Movement = Character ? Cast<UIronveilCharacterMovementComponent>(Character->GetCharacterMovement()) : nullptr;
		if (!Movement || World->GetNetMode() == NM_Client)
		{
			return;
		}
		const FTransform Before = Character->GetActorTransform();
		const float HalfHeight = Character->GetSimpleCollisionHalfHeight();
		const float Radius = Character->GetSimpleCollisionRadius();
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilGoToVault), /*bTraceComplex*/ false, Character);
		const FCollisionShape Body = FCollisionShape::MakeCapsule(Radius, HalfHeight - 25.f);
		for (int32 Ring = 1; Ring <= Rings; ++Ring)
		{
			const int32 Places = 6 * Ring;
			for (int32 Place = 0; Place < Places; ++Place)
			{
				const FVector2D Spot = FVector2D(Before.GetLocation()) + FVector2D(1.0, 0.0).GetRotated(360.0 * Place / Places) * (Step * Ring);
				FHitResult Ground;
				if (!World->LineTraceSingleByChannel(Ground, FVector(Spot, 50000.0), FVector(Spot, -10000.0), ECC_Visibility, Params)
					|| FMath::Abs(Ground.ImpactPoint.Z + HalfHeight - Before.GetLocation().Z) > 0.1 * Step * Ring + 60.0 || Ground.ImpactNormal.Z < 0.95)
				{
					continue;
				}
				const FVector Stand = Ground.ImpactPoint + FVector(0.0, 0.0, HalfHeight + 3.0);
				for (int32 Way = 0; Way < Ways; ++Way)
				{
					const FRotator Facing(0.f, 360.f * Way / Ways, 0.f);
					// Something broad and square ahead, not a corner: vaultable from a little to either side and from further back too.
					const FVector Side = FRotationMatrix(Facing).GetUnitAxis(EAxis::Y) * 40.0;
					bool bVault = true;
					for (const FVector& Off : { FVector::ZeroVector, Side, -Side, Facing.Vector() * -35.0 })
					{
						Character->SetActorLocationAndRotation(Stand + Off, Facing, /*bSweep*/ false, nullptr, ETeleportType::TeleportPhysics);
						bVault = bVault && Movement->CanVaultNow();
					}
					const FVector Start = Stand - Facing.Vector() * RunUp;
					FHitResult Blocked;
					if (!bVault || World->SweepSingleByChannel(Blocked, Start + FVector(0.0, 0.0, 25.0), Stand + FVector(0.0, 0.0, 25.0), FQuat::Identity, ECC_Pawn, Body, Params))
					{
						continue;
					}
					APlayerController* Runner = Player;
					if (Args.Contains(TEXT("guest")))
					{
						Character->SetActorTransform(Before, /*bSweep*/ false, nullptr, ETeleportType::TeleportPhysics);
						Runner = nullptr;
						for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It && !Runner; ++It)
						{
							Runner = It->IsValid() && It->Get() != Player && (*It)->GetPawn() ? It->Get() : nullptr;
						}
					}
					if (Runner)
					{
						Runner->GetPawn()->TeleportTo(Start + FVector(0.0, 0.0, 20.0), Facing);
						Runner->SetControlRotation(Facing);
						Runner->ClientSetRotation(Facing);
						UE_LOG(LogIronveil, Log, TEXT("GoToVault: %s stands at %s facing %.0f, the vault %.0f cm ahead."), *Runner->GetPawn()->GetName(), *Start.ToString(), Facing.Yaw, RunUp);
					}
					return;
				}
			}
		}
		Character->SetActorTransform(Before, /*bSweep*/ false, nullptr, ETeleportType::TeleportPhysics);
		UE_LOG(LogIronveil, Warning, TEXT("GoToVault: nothing to vault within %.0f m."), Step * Rings / 100.f);
	}

	void FlyAgain(UWorld* World)
	{
		if (AIronveilBattleRoyaleGameMode* Mode = World ? World->GetAuthGameMode<AIronveilBattleRoyaleGameMode>() : nullptr)
		{
			Mode->FlyAgain();
		}
	}

	/**
	 * 'ironveil.AimAt [head|body] [up cm] [right cm]': turns the local player's view so the crosshair is on the nearest
	 * living enemy's head (or chest), or that far above and to the right of it (a near miss, to test shot assistance).
	 * The camera swings with the view, so call it twice a moment apart for an exact aim.
	 */
	void AimAt(const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
		const APawn* Viewer = Player ? Player->GetPawn() : nullptr;
		if (!Viewer)
		{
			return;
		}
		const AIronveilCharacter* Nearest = nullptr;
		for (TActorIterator<AIronveilCharacter> It(World); It; ++It)
		{
			if (It->IsAlive() && AIronveilPlayerState::AreHostile(Viewer, *It)
				&& (!Nearest || FVector::DistSquared(It->GetActorLocation(), Viewer->GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), Viewer->GetActorLocation())))
			{
				Nearest = *It;
			}
		}
		if (!Nearest)
		{
			UE_LOG(LogIronveil, Warning, TEXT("AimAt: no living enemy."));
			return;
		}
		const FName Bone = Args.IsValidIndex(0) && Args[0] == TEXT("body") ? FName(TEXT("spine_03")) : FName(TEXT("head"));
		FVector CameraLocation;
		FRotator CameraRotation;
		Player->GetPlayerViewPoint(CameraLocation, CameraRotation);
		const FVector Right = FRotator(0.f, CameraRotation.Yaw, 0.f).RotateVector(FVector::RightVector);
		const float Up = Args.IsValidIndex(1) ? FCString::Atof(*Args[1]) : 0.f;
		const float Aside = Args.IsValidIndex(2) ? FCString::Atof(*Args[2]) : 0.f;
		const FVector Target = Nearest->GetMesh()->GetSocketLocation(Bone) + FVector::UpVector * Up + Right * Aside;
		Player->SetControlRotation((Target - CameraLocation).Rotation());
		UE_LOG(LogIronveil, Log, TEXT("AimAt: %s's %s."), *Nearest->GetName(), *Bone.ToString());
	}

	FAutoConsoleCommandWithWorldAndArgs CmdAimAt(
		TEXT("ironveil.AimAt"),
		TEXT("Development builds only. 'ironveil.AimAt [head|body] [up cm] [right cm]': put the crosshair on (or beside) the nearest living enemy's head or chest."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&AimAt));

	/**
	 * 'ironveil.KnockDown self|teammate|enemy': a lethal blow, through the damage pipeline, to the local player or
	 * the nearest bot on its side or the other: a knock-down where its team still has somebody standing. Single
	 * player or the host only.
	 */
	void KnockDown(const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
		AIronveilCharacter* Viewer = Player ? Cast<AIronveilCharacter>(Player->GetPawn()) : nullptr;
		if (!Viewer || !Viewer->HasAuthority())
		{
			UE_LOG(LogIronveil, Warning, TEXT("ironveil.KnockDown needs a local player with authority."));
			return;
		}
		const FString Who = Args.IsValidIndex(0) ? Args[0] : TEXT("enemy");
		AIronveilCharacter* Target = Who == TEXT("self") ? Viewer : nullptr;
		const int32 Team = AIronveilPlayerState::GetTeamIdOf(Viewer);
		float NearestDistanceSquared = TNumericLimits<float>::Max();
		for (TActorIterator<AIronveilCharacter> It(World); It && Who != TEXT("self"); ++It)
		{
			const bool bMate = AIronveilPlayerState::GetTeamIdOf(*It) == Team;
			const float DistanceSquared = FVector::DistSquared(It->GetActorLocation(), Viewer->GetActorLocation());
			if (*It != Viewer && It->IsAlive() && !It->IsKnockedDown() && bMate == (Who == TEXT("teammate")) && DistanceSquared < NearestDistanceSquared)
			{
				Target = *It;
				NearestDistanceSquared = DistanceSquared;
			}
		}
		if (!Target)
		{
			UE_LOG(LogIronveil, Warning, TEXT("ironveil.KnockDown found no %s."), *Who);
			return;
		}
		FDamageSpec Spec;
		Spec.Amount = 1000.f;
		Spec.DamageType = IronveilTags::Damage_Type_Ballistic;
		Spec.HitZone = IronveilTags::HitZone_Body;
		// A blow from the player only for an enemy: a teammate's is no blow at all with friendly fire off.
		Spec.Instigator = Who == TEXT("enemy") ? Player : nullptr;
		const FDamageResult Result = UDamagePipeline::ApplyDamage(Target, Spec);
		UE_LOG(LogIronveil, Log, TEXT("KnockDown: %s is %s."), *Target->GetName(), Target->IsKnockedDown() ? TEXT("knocked down") : (Target->IsAlive() ? TEXT("standing") : TEXT("dead")));
	}

	FAutoConsoleCommandWithWorldAndArgs CmdKnockDown(
		TEXT("ironveil.KnockDown"),
		TEXT("Development builds only. 'ironveil.KnockDown self|teammate|enemy': a lethal blow to the local player or the nearest bot of that side (a knock-down when its team has somebody standing)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&KnockDown));

	/** 'ironveil.TakeLoot <index>': takes entry Index from the nearest loot box in reach, as the loot window's Take does. */
	void TakeLoot(const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
		AIronveilCharacter* Viewer = Player ? Cast<AIronveilCharacter>(Player->GetPawn()) : nullptr;
		AIronveilLootBox* Box = Viewer ? AIronveilLootBox::FindNearest(World, Viewer->GetActorLocation(), Viewer->GetInteractRange() * 1.4f) : nullptr;
		if (!Box)
		{
			UE_LOG(LogIronveil, Warning, TEXT("ironveil.TakeLoot: no loot box in reach."));
			return;
		}
		const int32 Index = Args.IsValidIndex(0) ? FCString::Atoi(*Args[0]) : 0;
		UE_LOG(LogIronveil, Log, TEXT("TakeLoot: entry %d of %d."), Index, Box->GetContents().Num());
		Viewer->TakeLoot(Box, Index);
	}

	FAutoConsoleCommandWithWorldAndArgs CmdTakeLoot(
		TEXT("ironveil.TakeLoot"),
		TEXT("Development builds only. 'ironveil.TakeLoot <index>': takes that entry from the nearest loot box in reach."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TakeLoot));

	FAutoConsoleCommandWithWorldAndArgs CmdGoTo(
		TEXT("ironveil.GoTo"),
		TEXT("Development builds only. 'ironveil.GoTo <X> <Y> [<yaw>] [<cm above>]': put the local player on the ground there, or so far above it."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&GoTo));

	FAutoConsoleCommandWithWorldAndArgs CmdGather(
		TEXT("ironveil.Gather"),
		TEXT("Development builds only. 'ironveil.Gather [<cm ahead>] [<cm apart>]': the host stands the other human players in a row there."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Gather));

	FAutoConsoleCommandWithWorldAndArgs CmdGoToVault(
		TEXT("ironveil.GoToVault"),
		TEXT("Development builds only. 'ironveil.GoToVault [guest]': stand the local player (or the first guest) three metres before the nearest thing to vault."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&GoToVault));

	FAutoConsoleCommandWithWorld CmdFlyAgain(
		TEXT("ironveil.FlyAgain"),
		TEXT("Development builds only. In a battle royale match on this machine: everyone alive goes up in a new plane, to test many jumps in one run."),
		FConsoleCommandWithWorldDelegate::CreateStatic(&FlyAgain));

	TAutoConsoleVariable<FString> CVarTestCommands(
		TEXT("ironveil.TestCommands"),
		TEXT(""),
		TEXT("Development builds only. 'Seconds:Command;...' console commands the local player runs after each spawn, ")
		TEXT("so network play can be tested unattended. Example: 1:Input.+key W;4:Input.-key W"));

	TAutoConsoleVariable<FString> CVarHUDTestCommands(
		TEXT("ironveil.HUDTestCommands"),
		TEXT(""),
		TEXT("Development builds only. 'Seconds:Command;...' console commands run when the main menu or a match HUD opens, ")
		TEXT("before any spawn, so menus and pre-match screens can be captured unattended."));

	void ScheduleSteps(APlayerController* Controller, const FString& Commands)
	{
		TArray<FString> Steps;
		Commands.ParseIntoArray(Steps, TEXT(";"));
		for (const FString& Step : Steps)
		{
			FString Delay;
			FString Command;
			if (!Step.Split(TEXT(":"), &Delay, &Command) || Command.TrimStartAndEnd().IsEmpty())
			{
				UE_LOG(LogIronveil, Warning, TEXT("Test commands: ignoring malformed step '%s'."), *Step);
				continue;
			}

			FTimerHandle Handle;
			Controller->GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Controller, [Controller, TrimmedCommand = Command.TrimStartAndEnd()]()
			{
				UE_LOG(LogIronveil, Log, TEXT("Test command: %s"), *TrimmedCommand);
				Controller->ConsoleCommand(TrimmedCommand);
			}), FMath::Max(FCString::Atof(*Delay), 0.01f), false);
		}
	}

	// One-shot timers that re-arm themselves: a looping timer cleared from its own callback would destroy the
	// callback's captures while it is still running.
	void PollForHUDScript(APlayerController* Controller, int32 ChecksLeft)
	{
		const FString Commands = CVarHUDTestCommands.GetValueOnGameThread();
		if (!Commands.IsEmpty())
		{
			ScheduleSteps(Controller, Commands);
			return;
		}
		if (ChecksLeft <= 0)
		{
			return;
		}

		FTimerHandle Handle;
		Controller->GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Controller, [Controller, ChecksLeft]()
		{
			PollForHUDScript(Controller, ChecksLeft - 1);
		}), 0.1f, false);
	}
}
#endif

void IronveilTestCommands::Schedule(APlayerController* Controller, EScript Script)
{
#if !UE_BUILD_SHIPPING
	if (!Controller)
	{
		return;
	}

	if (Script == EScript::Match)
	{
		ScheduleSteps(Controller, CVarTestCommands.GetValueOnGameThread());
		return;
	}

	// -ExecCmds sets the variables only after the first map has begun play, which is when the first HUD opens, so
	// the HUD script is looked for again for a moment. Its times count from when it is found.
	PollForHUDScript(Controller, 20);
#endif
}
