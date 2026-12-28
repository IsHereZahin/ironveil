#include "Weapons/ShotEffectsSubsystem.h"

#include "Core/IronveilLog.h"
#include "Engine/World.h"
#include "UObject/UObjectArray.h"
#include "Weapons/WeaponEffects.h"
#include "Weapons/WeaponTracer.h"

namespace
{
	/** A bolt is there within a tenth of a second: enough for a shotgun's eight and a rifle beside it. */
	constexpr int32 MaxTracers = 12;
	/** Holes stay for eight seconds, so sustained fire takes back the oldest: decals must not pile up on a phone. */
	constexpr int32 MaxImpacts = 40;
	constexpr int32 MaxCases = 24;
}

bool UShotEffectsSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return Super::ShouldCreateSubsystem(Outer) && World && World->GetNetMode() != NM_DedicatedServer;
}

bool UShotEffectsSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

template <typename ActorT>
ActorT* UShotEffectsSubsystem::Take(TArray<TObjectPtr<ActorT>>& Kept, int32 Limit, FCount& Count)
{
	++Count.Shown;
	// The engine may have destroyed one meanwhile (whatever falls out of the world is).
	Kept.RemoveAll([](const TObjectPtr<ActorT>& Entry) { return !IsValid(Entry); });

	int32 Index = Kept.IndexOfByPredicate([](const TObjectPtr<ActorT>& Entry) { return !Entry->IsShowing(); });
	ActorT* Taken = nullptr;
	if (Index == INDEX_NONE && Kept.Num() < Limit)
	{
		FActorSpawnParameters Parameters;
		Parameters.ObjectFlags |= RF_Transient;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Taken = GetWorld()->SpawnActor<ActorT>(ActorT::StaticClass(), FTransform::Identity, Parameters);
		Count.Spawned += Taken ? 1 : 0;
	}
	else
	{
		Index = FMath::Max(Index, 0);
		Taken = Kept[Index];
		Kept.RemoveAt(Index, EAllowShrinking::No);
	}
	if (Taken)
	{
		Kept.Add(Taken);
	}
	return Taken;
}

void UShotEffectsSubsystem::ShowTracer(const FVector& Start, const FVector& End)
{
	if (AWeaponTracer* Tracer = Take(Tracers, MaxTracers, TracerCount))
	{
		Tracer->Show(Start, End);
	}
}

void UShotEffectsSubsystem::ShowImpact(const FHitResult& Hit, EWeaponImpactKind Kind)
{
	if (AWeaponImpact* Impact = Take(Impacts, MaxImpacts, ImpactCount))
	{
		Impact->Show(Hit, Kind);
	}
}

void UShotEffectsSubsystem::ThrowCase(const FCaseThrow& Throw)
{
	if (AWeaponShellCasing* Case = Take(Cases, MaxCases, CaseCount))
	{
		Case->Launch(Throw);
	}
}

void UShotEffectsSubsystem::ReportCounts()
{
	UE_LOG(LogIronveil, Log, TEXT("Shot effects since the last count: %d tracers, %d impacts and %d cases shown; %d, %d and %d actors spawned for them; %d objects in memory."),
		TracerCount.Shown, ImpactCount.Shown, CaseCount.Shown, TracerCount.Spawned, ImpactCount.Spawned, CaseCount.Spawned, GUObjectArray.GetObjectArrayNumMinusAvailable());
	TracerCount = FCount();
	ImpactCount = FCount();
	CaseCount = FCount();
}
