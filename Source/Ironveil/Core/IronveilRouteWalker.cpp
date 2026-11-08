#include "Characters/IronveilCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Containers/Ticker.h"
#include "Core/IronveilLog.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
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

	/** One walk of one route, from its first point to its last or the other way. */
	struct FLeg
	{
		int32 Route = 0;
		bool bReverse = false;
	};

	/**
	 * Walks the local player along the map's routes with real movement input (no teleporting between points), so
	 * the steps, slopes, doorways, railings and headroom on the way are what decide whether it gets through. Each
	 * failure is logged with where the player stood, the point it could not reach and what blocked it, and pictured.
	 */
	class FWalker : public TSharedFromThis<FWalker>
	{
	public:
		FWalker(UWorld* InWorld, TArray<FIronveilWalkRoute> InRoutes, TArray<FLeg> InLegs, bool bInQuit, const FString& InShotDirectory, bool bInPictures)
			: World(InWorld), Routes(MoveTemp(InRoutes)), Legs(MoveTemp(InLegs)), bQuit(bInQuit), bPictures(bInPictures), ShotDirectory(InShotDirectory)
		{
		}

		void Start()
		{
			UE_LOG(LogIronveil, Display, TEXT("Walk routes: %d walks over %d routes."), Legs.Num(), Routes.Num());
			Handle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &FWalker::Tick));
		}

		void Stop()
		{
			FTSTicker::GetCoreTicker().RemoveTicker(Handle);
		}

	private:
		bool Tick(float DeltaSeconds)
		{
			ACharacter* Character = GetCharacter();
			if (!World.IsValid() || !Character)
			{
				UE_LOG(LogIronveil, Warning, TEXT("Walk routes: no player to walk; stopped."));
				return false;
			}
			if (LegIndex >= Legs.Num())
			{
				Finish();
				return false;
			}
			const FLeg& Leg = Legs[LegIndex];
			const TArray<FVector>& Points = Routes[Leg.Route].Points;
			if (!bStarted)
			{
				BeginLeg(*Character, Points[Leg.bReverse ? Points.Num() - 1 : 0]);
				return true;
			}
			LegSeconds += DeltaSeconds;
			if (LegSeconds < SettleSeconds)
			{
				return true;
			}

			const FVector Target = Points[Leg.bReverse ? Points.Num() - 1 - PointIndex : PointIndex];
			const FVector Feet = Character->GetActorLocation() - FVector(0.f, 0.f, Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
			const float Across = FVector::Dist2D(Feet, Target);
			if (Across <= ReachRadius && FMath::Abs(Feet.Z - Target.Z) <= ReachHeight)
			{
				// With pictures asked for, one at every point reached on the way there, looking on to the next.
				if (bPictures && !Leg.bReverse && !ShotDirectory.IsEmpty())
				{
					Picture(*Character, FString::Printf(TEXT("route%03d_point%02d"), Leg.Route, PointIndex));
				}
				++PointIndex;
				BestDistance = TNumericLimits<float>::Max();
				SinceProgress = 0.f;
				if (PointIndex >= Points.Num())
				{
					EndLeg(true, FString());
				}
				return true;
			}
			if (Feet.Z < LostBelowZ)
			{
				EndLeg(false, FString::Printf(TEXT("fell out of the world at %s"), *Feet.ToCompactString()));
				return true;
			}
			// Progress is measured in 3D, so climbing straight up a stair still counts.
			const float Remaining = FVector::Dist(Feet, Target);
			if (Remaining < BestDistance - 15.f)
			{
				BestDistance = Remaining;
				SinceProgress = 0.f;
			}
			else
			{
				SinceProgress += DeltaSeconds;
			}
			if (SinceProgress > StuckSeconds)
			{
				EndLeg(false, Describe(*Character, Feet, Target));
				return true;
			}

			const FVector Direction = FVector(Target.X - Feet.X, Target.Y - Feet.Y, 0.f).GetSafeNormal();
			Character->AddMovementInput(Direction, 1.f);
			if (AController* Controller = Character->GetController())
			{
				Controller->SetControlRotation(FRotator(-12.f, Direction.Rotation().Yaw, 0.f));
			}
			return true;
		}

		void BeginLeg(ACharacter& Character, const FVector& Start)
		{
			bStarted = true;
			LegSeconds = 0.f;
			PointIndex = 1;
			BestDistance = TNumericLimits<float>::Max();
			SinceProgress = 0.f;
			const float HalfHeight = Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			Character.TeleportTo(Start + FVector(0.f, 0.f, HalfHeight + 5.f), Character.GetActorRotation(), /*bIsATest*/ false, /*bNoCheck*/ true);
			if (UCharacterMovementComponent* Movement = Character.GetCharacterMovement())
			{
				Movement->StopMovementImmediately();
			}
		}

		void EndLeg(bool bPassed, const FString& Why)
		{
			const FLeg& Leg = Legs[LegIndex];
			const FIronveilWalkRoute& Route = Routes[Leg.Route];
			const TCHAR* Direction = Leg.bReverse ? TEXT("back") : TEXT("there");
			if (bPassed)
			{
				++Passed;
				UE_LOG(LogIronveil, Display, TEXT("Walk %d/%d '%s' %s: pass in %.1f s."), LegIndex + 1, Legs.Num(), *Route.Name, Direction, LegSeconds);
			}
			else
			{
				const int32 Point = Leg.bReverse ? Route.Points.Num() - 1 - PointIndex : PointIndex;
				const FString Line = FString::Printf(TEXT("'%s' %s: FAIL short of point %d of %d: %s"), *Route.Name, Direction, Point, Route.Points.Num(), *Why);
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

		/** Where the player stands, the point it could not reach, and what is in the way when it steps toward it. */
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
				Blocker = FString::Printf(TEXT("blocked by %s at %s (normal %s)"), Hit.GetComponent() ? *Hit.GetComponent()->GetName() : TEXT("?"),
					*Hit.ImpactPoint.ToCompactString(), *Hit.ImpactNormal.ToCompactString());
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

		TWeakObjectPtr<UWorld> World;
		TArray<FIronveilWalkRoute> Routes;
		TArray<FLeg> Legs;
		bool bQuit = false;
		bool bPictures = false;
		FString ShotDirectory;
		FTSTicker::FDelegateHandle Handle;

		int32 LegIndex = 0;
		bool bStarted = false;
		float LegSeconds = 0.f;
		int32 PointIndex = 0;
		float BestDistance = 0.f;
		float SinceProgress = 0.f;
		int32 Passed = 0;
		TArray<FString> Failures;
	};

	TSharedPtr<FWalker> ActiveWalker;

	/**
	 * 'ironveil.WalkRoutes [<name filter, alternatives split by +>|*] [<first> <count>] [quit] [shots=<folder>]
	 * [pics]': walks the map's routes one after another, each there and back (pics: a picture at every point on the way there); 'ironveil.WalkRoutes list' logs them; 'ironveil.WalkRoutes stop' stops.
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
		ActiveWalker = MakeShared<FWalker>(World, Info->WalkRoutes, MoveTemp(Legs), bQuit, Shots, bPictures);
		ActiveWalker->Start();
	}

	FAutoConsoleCommandWithWorldAndArgs CmdWalkRoutes(
		TEXT("ironveil.WalkRoutes"),
		TEXT("Development builds only. 'ironveil.WalkRoutes [<name filter>|*] [<first> <count>] [quit] [shots=<folder>] [pics]': walks the local player along the ")
		TEXT("map's routes (stairs, entrances, bridges, banks), each there and back, and logs every one that cannot be walked. 'list' logs them, 'stop' stops."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&WalkRoutes));
}
#endif
