#include "AIController.h"
#include "Characters/IronveilCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Containers/Ticker.h"
#include "Core/IronveilLog.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/IConsoleManager.h"
#include "World/IronveilMapInfo.h"

#if !UE_BUILD_SHIPPING
// A named namespace: the module builds in unity mode, where other files keep helpers of the same names.
namespace IronveilRouteWalkerDetail
{
	/** Close enough to a point: this far from it across the ground, the feet this near its height. */
	constexpr float ReachRadius = 35.f;
	constexpr float ReachHeight = 60.f;
	/** No step closer to the next point for this long means something is in the way. */
	constexpr float StuckSeconds = 2.5f;
	/** After being put at a route's start, standing this long before setting off. */
	constexpr float SettleSeconds = 0.5f;
	/** Below this the player has fallen out of the world. */
	constexpr float LostBelowZ = -20000.f;
	/**
	 * Walking two abreast, each keeps this far to one side of the route's line: 80 cm between their middles, a hand's
	 * breadth between their shoulders (the capsule is 68 cm across).
	 */
	constexpr float LaneOffset = 40.f;
	/**
	 * The camera test: at the end of each walk the player stands this long, looking on the way it came, before the
	 * next. A walk fails it when the camera comes in to under CameraPressedShare of its arm there, or stays under it
	 * for longer than CameraPressedSeconds on the way: a wall, a door's jamb or head or a ceiling on the player's back.
	 */
	constexpr float CameraDwellSeconds = 0.6f;
	constexpr float CameraPressedShare = 0.5f;
	constexpr float CameraPressedSeconds = 0.5f;

	/** One walk of one route, from its first point to its last or the other way. */
	struct FLeg
	{
		int32 Route = 0;
		bool bReverse = false;
	};

	/** How a second player walks each leg with the first: not at all, beside it, or the other way past it. */
	enum class EPairing : uint8
	{
		Alone,
		/** Side by side the same way, the player on the line's left and the second player on its right. */
		Abreast,
		/** At the same time from the other end, each keeping to its own right, so they meet and pass. */
		Passing,
	};

	/** One walker on a leg: whom it moves, which way, on which lane, and how far it has got. */
	struct FMover
	{
		TWeakObjectPtr<ACharacter> Character;
		const TCHAR* Who = TEXT("player");
		bool bReverse = false;
		/** Sideways from the route's line, to the right of the way it walks (cm). */
		float Lane = 0.f;
		int32 PointIndex = 0;
		float BestDistance = 0.f;
		float SinceProgress = 0.f;
		bool bDone = false;
		FString Failure;
	};

	/**
	 * Walks the local player along the map's routes with real movement input (no teleporting between points), so
	 * the steps, slopes, doorways, railings and headroom on the way are what decide whether it gets through. Each
	 * failure is logged with where the player stood, the point it could not reach and what blocked it, and pictured.
	 * Paired, a second character of the player's own kind (the same capsule and movement, driven here) walks each leg
	 * at the same time beside it or the other way past it, for checking that stairs take two players at once.
	 */
	class FWalker : public TSharedFromThis<FWalker>
	{
	public:
		FWalker(UWorld* InWorld, TArray<FIronveilWalkRoute> InRoutes, TArray<FLeg> InLegs, bool bInQuit, const FString& InShotDirectory, bool bInPictures, EPairing InPairing,
			bool bInCamera)
			: World(InWorld), Routes(MoveTemp(InRoutes)), Legs(MoveTemp(InLegs)), bQuit(bInQuit), bPictures(bInPictures), bCamera(bInCamera), Pairing(InPairing),
			  ShotDirectory(InShotDirectory)
		{
		}

		void Start()
		{
			UE_LOG(LogIronveil, Display, TEXT("Walk routes: %d walks over %d routes%s."), Legs.Num(), Routes.Num(),
				Pairing == EPairing::Abreast ? TEXT(", two abreast") : (Pairing == EPairing::Passing ? TEXT(", two passing each other") : TEXT("")));
			Handle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &FWalker::Tick));
		}

		void Stop()
		{
			FTSTicker::GetCoreTicker().RemoveTicker(Handle);
			RemoveCompanion();
		}

	private:
		bool Tick(float DeltaSeconds)
		{
			ACharacter* Character = GetCharacter();
			if (!World.IsValid() || !Character)
			{
				UE_LOG(LogIronveil, Warning, TEXT("Walk routes: no player to walk; stopped."));
				RemoveCompanion();
				return false;
			}
			if (LegIndex >= Legs.Num())
			{
				Finish();
				return false;
			}
			if (!bStarted)
			{
				BeginLeg(*Character);
				return true;
			}
			LegSeconds += DeltaSeconds;
			if (LegSeconds < SettleSeconds)
			{
				return true;
			}
			bool bAllDone = true;
			for (FMover& Mover : Movers)
			{
				Step(Mover, DeltaSeconds);
				if (!Mover.Failure.IsEmpty())
				{
					EndLeg();
					return true;
				}
				bAllDone &= Mover.bDone;
			}
			if (bCamera)
			{
				// The view the player has now: on the way, and standing at the end.
				const float Share = CameraShare(*Character);
				if (bAllDone)
				{
					CameraAtEnd = FMath::Min(CameraAtEnd, Share);
					DwellSeconds += DeltaSeconds;
					if (DwellSeconds < CameraDwellSeconds)
					{
						return true;
					}
				}
				else
				{
					CameraLowest = FMath::Min(CameraLowest, Share);
					CameraPressed += Share < CameraPressedShare ? DeltaSeconds : 0.f;
				}
			}
			if (bAllDone)
			{
				EndLeg();
			}
			return true;
		}

		/**
		 * How much of its arm the third-person camera has now: where it stands from the arm's pivot against where it would
		 * stand with nothing in the way (1 is the whole arm; less is pushed in on to the player by what is behind them).
		 */
		static float CameraShare(const ACharacter& Character)
		{
			const USpringArmComponent* Boom = Character.FindComponentByClass<USpringArmComponent>();
			if (!Boom)
			{
				return 1.f;
			}
			const FVector Pivot = Boom->GetComponentLocation();
			const float Free = FVector::Dist(Boom->GetUnfixedCameraPosition(), Pivot);
			const float Actual = FVector::Dist(Boom->GetSocketLocation(USpringArmComponent::SocketName), Pivot);
			return Free > 1.f ? FMath::Clamp(Actual / Free, 0.f, 1.f) : 1.f;
		}

		/** What the camera's arm runs into now, swept as the arm sweeps it (its probe, on the camera channel). */
		FString CameraBlocker(const ACharacter& Character) const
		{
			const USpringArmComponent* Boom = Character.FindComponentByClass<USpringArmComponent>();
			FHitResult Hit;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilRouteWalkerCamera), false, &Character);
			if (!Boom || !World->SweepSingleByChannel(Hit, Boom->GetComponentLocation(), Boom->GetUnfixedCameraPosition(), FQuat::Identity, Boom->ProbeChannel,
				FCollisionShape::MakeSphere(Boom->ProbeSize), Params))
			{
				return TEXT("nothing in the way now");
			}
			return FString::Printf(TEXT("the arm meets %s of %s at %s, %.0f cm back (feet at %s)"), Hit.GetComponent() ? *Hit.GetComponent()->GetName() : TEXT("?"),
				Hit.GetActor() ? *Hit.GetActor()->GetName() : TEXT("?"), *Hit.ImpactPoint.ToCompactString(), Hit.Distance,
				*(Character.GetActorLocation() - FVector(0.f, 0.f, Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight())).ToCompactString());
		}

		/** The route's point Index (counted the way Mover walks), moved sideways on to its lane. */
		FVector LanePoint(const FMover& Mover, int32 Index) const
		{
			const TArray<FVector>& Points = Routes[Legs[LegIndex].Route].Points;
			auto At = [&](int32 I) { return Points[Mover.bReverse ? Points.Num() - 1 - I : I]; };
			const FVector Point = At(Index);
			if (FMath::IsNearlyZero(Mover.Lane))
			{
				return Point;
			}
			// Sideways from the way in to the point (out of the first, the way on from it).
			FVector2D Along = Index > 0 ? FVector2D(Point - At(Index - 1)).GetSafeNormal() : FVector2D::ZeroVector;
			if (Along.IsNearlyZero() && Index + 1 < Points.Num())
			{
				Along = FVector2D(At(Index + 1) - Point).GetSafeNormal();
			}
			const FVector2D Right(-Along.Y, Along.X);
			return Point + FVector(Right * Mover.Lane, 0.f);
		}

		void Step(FMover& Mover, float DeltaSeconds)
		{
			ACharacter* Character = Mover.Character.Get();
			const int32 Count = Routes[Legs[LegIndex].Route].Points.Num();
			if (Mover.bDone)
			{
				return;
			}
			if (!Character)
			{
				Mover.Failure = TEXT("the walker is gone");
				return;
			}
			const FVector Target = LanePoint(Mover, Mover.PointIndex);
			const FVector Feet = Character->GetActorLocation() - FVector(0.f, 0.f, Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
			if (FVector::Dist2D(Feet, Target) <= ReachRadius && FMath::Abs(Feet.Z - Target.Z) <= ReachHeight)
			{
				// With pictures asked for, one at every point the player reaches on the way there, looking on to the next.
				if (bPictures && !Mover.bReverse && Character == GetCharacter() && !ShotDirectory.IsEmpty())
				{
					Picture(*Character, FString::Printf(TEXT("route%03d_point%02d"), Legs[LegIndex].Route, Mover.PointIndex));
				}
				++Mover.PointIndex;
				Mover.BestDistance = TNumericLimits<float>::Max();
				Mover.SinceProgress = 0.f;
				Mover.bDone = Mover.PointIndex >= Count;
				return;
			}
			if (Feet.Z < LostBelowZ)
			{
				Mover.Failure = FString::Printf(TEXT("the %s fell out of the world at %s"), Mover.Who, *Feet.ToCompactString());
				return;
			}
			// Progress is measured in 3D, so climbing straight up a stair still counts.
			const float Remaining = FVector::Dist(Feet, Target);
			if (Remaining < Mover.BestDistance - 15.f)
			{
				Mover.BestDistance = Remaining;
				Mover.SinceProgress = 0.f;
			}
			else
			{
				Mover.SinceProgress += DeltaSeconds;
			}
			if (Mover.SinceProgress > StuckSeconds)
			{
				Mover.Failure = FString::Printf(TEXT("the %s: %s"), Mover.Who, *Describe(*Character, Feet, Target));
				return;
			}
			const FVector Direction = FVector(Target.X - Feet.X, Target.Y - Feet.Y, 0.f).GetSafeNormal();
			Character->AddMovementInput(Direction, 1.f);
			if (AController* Controller = Character->GetController())
			{
				Controller->SetControlRotation(FRotator(-12.f, Direction.Rotation().Yaw, 0.f));
			}
		}

		void BeginLeg(ACharacter& Player)
		{
			bStarted = true;
			LegSeconds = 0.f;
			CameraLowest = 1.f;
			CameraAtEnd = 1.f;
			CameraPressed = 0.f;
			DwellSeconds = 0.f;
			const FLeg& Leg = Legs[LegIndex];
			Movers.Reset();
			FMover& First = Movers.AddDefaulted_GetRef();
			First.Character = &Player;
			First.bReverse = Leg.bReverse;
			First.Lane = Pairing == EPairing::Abreast ? -LaneOffset : (Pairing == EPairing::Passing ? LaneOffset : 0.f);
			if (Pairing != EPairing::Alone)
			{
				if (ACharacter* SecondPlayer = GetCompanion(Player))
				{
					FMover& Second = Movers.AddDefaulted_GetRef();
					Second.Character = SecondPlayer;
					Second.Who = TEXT("second player");
					Second.bReverse = Pairing == EPairing::Passing ? !Leg.bReverse : Leg.bReverse;
					Second.Lane = LaneOffset;
				}
			}
			for (FMover& Mover : Movers)
			{
				Mover.PointIndex = 1;
				Mover.BestDistance = TNumericLimits<float>::Max();
				Mover.SinceProgress = 0.f;
				ACharacter& Character = *Mover.Character.Get();
				const float HalfHeight = Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
				Character.TeleportTo(LanePoint(Mover, 0) + FVector(0.f, 0.f, HalfHeight + 5.f), Character.GetActorRotation(), /*bIsATest*/ false, /*bNoCheck*/ true);
				if (UCharacterMovementComponent* Movement = Character.GetCharacterMovement())
				{
					Movement->StopMovementImmediately();
				}
			}
		}

		void EndLeg()
		{
			const FLeg& Leg = Legs[LegIndex];
			const FIronveilWalkRoute& Route = Routes[Leg.Route];
			const TCHAR* Direction = Leg.bReverse ? TEXT("back") : TEXT("there");
			const FMover* Failed = Movers.FindByPredicate([](const FMover& Mover) { return !Mover.Failure.IsEmpty(); });
			if (!Failed)
			{
				++Passed;
				UE_LOG(LogIronveil, Display, TEXT("Walk %d/%d '%s' %s: pass in %.1f s."), LegIndex + 1, Legs.Num(), *Route.Name, Direction, LegSeconds);
				if (bCamera)
				{
					const bool bClear = CameraAtEnd >= CameraPressedShare && CameraPressed <= CameraPressedSeconds;
					const FString Line = FString::Printf(TEXT("'%s' %s: camera %.0f%% of its arm at the end, at least %.0f%% on the way, under %.0f%% for %.1f s"), *Route.Name,
						Direction, CameraAtEnd * 100.f, CameraLowest * 100.f, CameraPressedShare * 100.f, CameraPressed);
					UE_LOG(LogIronveil, Display, TEXT("Walk camera: %s%s."), *Line, bClear ? TEXT("") : TEXT(" (pressed in)"));
					if (!bClear)
					{
						const ACharacter* Viewer = GetCharacter();
						CameraIssues.Add(Line + TEXT(": ") + (Viewer ? CameraBlocker(*Viewer) : FString()));
						if (ACharacter* Character = GetCharacter())
						{
							Picture(*Character, FString::Printf(TEXT("camera_%03d"), CameraIssues.Num()));
						}
					}
				}
			}
			else
			{
				const int32 Point = Failed->bReverse ? Route.Points.Num() - 1 - Failed->PointIndex : Failed->PointIndex;
				const FString Line = FString::Printf(TEXT("'%s' %s: FAIL short of point %d of %d: %s"), *Route.Name, Direction, Point, Route.Points.Num(), *Failed->Failure);
				Failures.Add(Line);
				UE_LOG(LogIronveil, Warning, TEXT("Walk %d/%d %s"), LegIndex + 1, Legs.Num(), *Line);
				if (ACharacter* Character = GetCharacter())
				{
					Picture(*Character, FString::Printf(TEXT("walkfail_%03d"), Failures.Num()));
				}
			}
			++LegIndex;
			bStarted = false;
		}

		/** A picture of what the player sees now, taken through its console (which reaches the viewport's Shot). */
		void Picture(ACharacter& Character, const FString& Name) const
		{
			APlayerController* Player = Cast<APlayerController>(Character.GetController());
			if (Player && !ShotDirectory.IsEmpty())
			{
				Player->ConsoleCommand(FString::Printf(TEXT("Shot showui -nosuffix filename=%s/%s.png"), *ShotDirectory, *Name));
			}
		}

		/** Where the walker stands, the point it could not reach, and what is in the way when it steps toward it. */
		FString Describe(const ACharacter& Character, const FVector& Feet, const FVector& Target) const
		{
			const UCapsuleComponent* Capsule = Character.GetCapsuleComponent();
			const FVector Toward = FVector(Target.X - Feet.X, Target.Y - Feet.Y, 0.f).GetSafeNormal();
			FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilRouteWalker), false, &Character);
			FHitResult Hit;
			const FVector From = Character.GetActorLocation();
			FString Blocker = TEXT("nothing in the way");
			if (World->SweepSingleByChannel(Hit, From, From + Toward * 60.f, FQuat::Identity, ECC_Pawn,
				FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight()), Params))
			{
				Blocker = FString::Printf(TEXT("blocked by %s%s at %s (normal %s)"), Hit.GetComponent() ? *Hit.GetComponent()->GetName() : TEXT("?"),
					Hit.GetActor() && Hit.GetActor()->IsA<ACharacter>() ? TEXT(" (the other player)") : TEXT(""), *Hit.ImpactPoint.ToCompactString(), *Hit.ImpactNormal.ToCompactString());
			}
			const UCharacterMovementComponent* Movement = Character.GetCharacterMovement();
			return FString::Printf(TEXT("feet at %s, point at %s (%.0f cm away, %.0f cm up), %s, %s"), *Feet.ToCompactString(), *Target.ToCompactString(),
				FVector::Dist2D(Feet, Target), Target.Z - Feet.Z, Movement && Movement->IsFalling() ? TEXT("falling") : TEXT("on the ground"), *Blocker);
		}

		void Finish()
		{
			UE_LOG(LogIronveil, Display, TEXT("Walk routes done: %d of %d walks passed."), Passed, Legs.Num());
			for (const FString& Failure : Failures)
			{
				UE_LOG(LogIronveil, Warning, TEXT("Walk failed: %s"), *Failure);
			}
			if (bCamera)
			{
				UE_LOG(LogIronveil, Display, TEXT("Walk camera done: %d of %d walks kept the view clear."), Passed - CameraIssues.Num(), Passed);
				for (const FString& Issue : CameraIssues)
				{
					UE_LOG(LogIronveil, Warning, TEXT("Walk camera pressed in: %s"), *Issue);
				}
			}
			RemoveCompanion();
			if (bQuit && World.IsValid())
			{
				GEngine->Exec(World.Get(), TEXT("quit"));
			}
		}

		ACharacter* GetCharacter() const
		{
			const APlayerController* Player = World.IsValid() ? World->GetFirstPlayerController() : nullptr;
			return Player ? Cast<ACharacter>(Player->GetPawn()) : nullptr;
		}

		/**
		 * The second player: a character of the player's own class (the same capsule, steps and speeds), driven by a
		 * plain AI controller (no bot brain), so only this walker moves it.
		 */
		ACharacter* GetCompanion(const ACharacter& Player)
		{
			if (Companion.IsValid())
			{
				return Companion.Get();
			}
			FActorSpawnParameters Parameters;
			Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ACharacter* Spawned = World->SpawnActor<ACharacter>(Player.GetClass(), Player.GetActorLocation() + FVector(0.f, 200.f, 0.f), Player.GetActorRotation(), Parameters);
			AAIController* Controller = Spawned ? World->SpawnActor<AAIController>(AAIController::StaticClass(), FTransform::Identity, Parameters) : nullptr;
			if (!Spawned || !Controller)
			{
				UE_LOG(LogIronveil, Warning, TEXT("Walk routes: could not make the second player; walking alone."));
				return nullptr;
			}
			Controller->Possess(Spawned);
			Companion = Spawned;
			CompanionController = Controller;
			return Spawned;
		}

		void RemoveCompanion()
		{
			if (CompanionController.IsValid())
			{
				CompanionController->Destroy();
			}
			if (Companion.IsValid())
			{
				Companion->Destroy();
			}
		}

		TWeakObjectPtr<UWorld> World;
		TArray<FIronveilWalkRoute> Routes;
		TArray<FLeg> Legs;
		bool bQuit = false;
		bool bPictures = false;
		bool bCamera = false;
		EPairing Pairing = EPairing::Alone;
		FString ShotDirectory;
		FTSTicker::FDelegateHandle Handle;
		TWeakObjectPtr<ACharacter> Companion;
		TWeakObjectPtr<AAIController> CompanionController;

		int32 LegIndex = 0;
		bool bStarted = false;
		float LegSeconds = 0.f;
		TArray<FMover> Movers;
		int32 Passed = 0;
		TArray<FString> Failures;
		/** This leg's camera: the least of its arm on the way and at the end, and how long it was pressed in on the way. */
		float CameraLowest = 1.f;
		float CameraAtEnd = 1.f;
		float CameraPressed = 0.f;
		float DwellSeconds = 0.f;
		TArray<FString> CameraIssues;
	};

	TSharedPtr<FWalker> ActiveWalker;

	/**
	 * 'ironveil.WalkRoutes [<name filter, alternatives split by +>|*] [<first> <count>] [quit] [shots=<folder>] [pics]
	 * [pair|pass] [camera]': walks the map's routes one after another, each there and back (pics: a picture at every point
	 * on the way there; pair: a second player beside the first; pass: a second player the other way at the same time;
	 * camera: the view tested on the way and standing at the end of each, those pushed in on to the player pictured);
	 * 'ironveil.WalkRoutes list' logs them; 'ironveil.WalkRoutes stop' stops.
	 */
	void WalkRoutes(const TArray<FString>& Args, UWorld* World)
	{
		const AIronveilMapInfo* Info = World ? AIronveilMapInfo::Find(World) : nullptr;
		if (!Info)
		{
			UE_LOG(LogIronveil, Warning, TEXT("ironveil.WalkRoutes: this map has no routes."));
			return;
		}
		if (ActiveWalker)
		{
			ActiveWalker->Stop();
			ActiveWalker.Reset();
		}
		FString Filter = TEXT("*");
		int32 First = 0;
		int32 Count = MAX_int32;
		bool bQuit = false;
		bool bPictures = false;
		bool bCamera = false;
		EPairing Pairing = EPairing::Alone;
		FString Shots;
		TArray<int32> Numbers;
		for (const FString& Arg : Args)
		{
			if (Arg == TEXT("stop"))
			{
				return;
			}
			if (Arg == TEXT("list"))
			{
				for (int32 Index = 0; Index < Info->WalkRoutes.Num(); ++Index)
				{
					UE_LOG(LogIronveil, Display, TEXT("Route %d: '%s', %d points."), Index, *Info->WalkRoutes[Index].Name, Info->WalkRoutes[Index].Points.Num());
				}
				return;
			}
			if (Arg == TEXT("quit"))
			{
				bQuit = true;
			}
			else if (Arg == TEXT("pics"))
			{
				bPictures = true;
			}
			else if (Arg == TEXT("pair"))
			{
				Pairing = EPairing::Abreast;
			}
			else if (Arg == TEXT("pass"))
			{
				Pairing = EPairing::Passing;
			}
			else if (Arg == TEXT("camera"))
			{
				bCamera = true;
			}
			else if (Arg.StartsWith(TEXT("shots=")))
			{
				Shots = Arg.Mid(6);
			}
			else if (Arg.IsNumeric())
			{
				Numbers.Add(FCString::Atoi(*Arg));
			}
			else
			{
				Filter = Arg;
			}
		}
		if (Numbers.Num() > 0)
		{
			First = Numbers[0];
		}
		if (Numbers.Num() > 1)
		{
			Count = Numbers[1];
		}
		// Several names may be asked for at once, split by '+' (the console takes '|' to split commands).
		TArray<FString> Names;
		Filter.ParseIntoArray(Names, TEXT("+"));
		TArray<FLeg> Legs;
		int32 Matched = 0;
		for (int32 Index = 0; Index < Info->WalkRoutes.Num(); ++Index)
		{
			const FIronveilWalkRoute& Route = Info->WalkRoutes[Index];
			if (Route.Points.Num() < 2 || (Filter != TEXT("*") && !Names.ContainsByPredicate([&](const FString& Name) { return Route.Name.Contains(Name); })))
			{
				continue;
			}
			if (Matched++ < First || Matched - First > Count)
			{
				continue;
			}
			Legs.Add({ Index, false });
			Legs.Add({ Index, true });
		}
		ActiveWalker = MakeShared<FWalker>(World, Info->WalkRoutes, MoveTemp(Legs), bQuit, Shots, bPictures, Pairing, bCamera);
		ActiveWalker->Start();
	}

	FAutoConsoleCommandWithWorldAndArgs CmdWalkRoutes(
		TEXT("ironveil.WalkRoutes"),
		TEXT("Development builds only. 'ironveil.WalkRoutes [<name filter>|*] [<first> <count>] [quit] [shots=<folder>] [pics] [pair|pass] [camera]': walks the local ")
		TEXT("player along the map's routes (stairs, entrances, bridges, banks), each there and back, and logs every one that cannot be walked; 'pair' walks a second ")
		TEXT("player beside it, 'pass' one the other way past it, 'camera' tests the view on the way and at the end. 'list' logs them, 'stop' stops."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&WalkRoutes));
}
#endif
