#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Core/IronveilLog.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/IConsoleManager.h"
#include "Items/ItemPickup.h"
#include "World/IronveilMapInfo.h"

#if !UE_BUILD_SHIPPING
// A named namespace: the module builds in unity mode, where other files keep helpers of the same names.
namespace IronveilMapAuditDetail
{
	/** A corner more than this above whatever is under it stands in the air. */
	constexpr float FloatingGap = 15.f;
	/** How many of each kind of fault are listed one by one (all are counted). */
	constexpr int32 ListLimit = 60;

	/** Where a world location is: in map metres (x east, y north from the south-west corner) and the place it is in. */
	FString MapSpot(const UWorld& World, const FVector& Location)
	{
		const AIronveilMapInfo* Info = AIronveilMapInfo::Find(&World);
		const FIronveilMapPlace* Place = Info ? Info->FindPlaceAt(Location) : nullptr;
		return FString::Printf(TEXT("(%.0f, %.0f) at %.0f cm%s%s"), Location.Y / 100.0 + 750.0, Location.X / 100.0 + 750.0, Location.Z, Place ? TEXT(" in ") : TEXT(""),
			Place ? *Place->Name.ToString() : TEXT(""));
	}

	/** What a component is, for the log: its look (material) and the mesh. */
	FString Describe(const UPrimitiveComponent* Component)
	{
		if (!Component)
		{
			return TEXT("?");
		}
		const UStaticMeshComponent* MeshComponent = Cast<UStaticMeshComponent>(Component);
		const UMaterialInterface* Material = Component->GetMaterial(0);
		return FString::Printf(TEXT("%s %s"), Material ? *Material->GetName() : TEXT("(unseen)"), MeshComponent && MeshComponent->GetStaticMesh() ? *MeshComponent->GetStaticMesh()->GetName() : TEXT(""));
	}

	/** The ground itself: the terrain tiles are the map's only solid meshes that are not instanced. */
	bool IsGround(const UPrimitiveComponent* Component)
	{
		return Component && Component->IsA<UStaticMeshComponent>() && !Component->IsA<UInstancedStaticMeshComponent>();
	}

	/** How far below Point the first thing is (up to MaxDrop), or a big number for nothing at all; and what it is. */
	float DropBelow(const UWorld& World, const FVector& Point, float MaxDrop, const UPrimitiveComponent** OutWhat = nullptr)
	{
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilMapAudit), /*bTraceComplex*/ true);
		if (World.LineTraceSingleByChannel(Hit, Point, Point - FVector(0.f, 0.f, MaxDrop), ECC_Visibility, Params))
		{
			if (OutWhat)
			{
				*OutWhat = Hit.GetComponent();
			}
			return Point.Z - Hit.ImpactPoint.Z;
		}
		return TNumericLimits<float>::Max();
	}

	/**
	 * Solid boxes standing on the ground (a crate, a container, a stall, a wall, a plinth) with a corner over nothing:
	 * set down on a slope by their middle, or over the edge of a bank.
	 */
	int32 AuditBoxes(const UWorld& World)
	{
		int32 Faults = 0;
		int32 Checked = 0;
		for (TActorIterator<AActor> It(&World); It; ++It)
		{
			TArray<UInstancedStaticMeshComponent*> Components;
			It->GetComponents(Components);
			for (const UInstancedStaticMeshComponent* Component : Components)
			{
				const UStaticMesh* Mesh = Component->GetStaticMesh();
				if (!Mesh || !Mesh->GetName().Contains(TEXT("Cube")) || !Component->IsVisible() || Component->GetCollisionEnabled() == ECollisionEnabled::NoCollision)
				{
					continue;
				}
				for (int32 Index = 0; Index < Component->GetInstanceCount(); ++Index)
				{
					FTransform Transform;
					Component->GetInstanceTransform(Index, Transform, /*bWorldSpace*/ true);
					const FRotator Turn = Transform.Rotator();
					const FVector Size = Transform.GetScale3D() * 100.f;
					// Level boxes of some size only: tilted panels lean by design, and thin pieces are trims and slabs.
					if (FMath::Abs(Turn.Pitch) > 2.f || FMath::Abs(Turn.Roll) > 2.f || Size.X < 60.f || Size.Y < 60.f || Size.Z < 40.f)
					{
						continue;
					}
					const FVector Bottom = Transform.TransformPosition(FVector(0.f, 0.f, -50.f));
					// Only what stands on the ground under its middle (not a cab on its chassis, a container on another).
					// Each trace starts 5 cm up inside the box, which it leaves unseen, so it finds the ground the box
					// stands on even when its bottom is set a little into it.
					const UPrimitiveComponent* Under = nullptr;
					if (DropBelow(World, Bottom + FVector(0.f, 0.f, 5.f), 25.f, &Under) > 15.f || !IsGround(Under))
					{
						continue;
					}
					++Checked;
					float WorstGap = 0.f;
					for (const FVector2D& Corner : { FVector2D(-1, -1), FVector2D(1, -1), FVector2D(1, 1), FVector2D(-1, 1) })
					{
						// A little in from the very corner, so a box flush with the edge of its support is not counted.
						const FVector Point = Transform.TransformPosition(FVector(Corner.X * 45.f, Corner.Y * 45.f, -50.f)) + FVector(0.f, 0.f, 5.f);
						const float Gap = DropBelow(World, Point, 405.f) - 5.f;
						WorstGap = FMath::Max(WorstGap, Gap);
					}
					if (WorstGap > FloatingGap)
					{
						if (++Faults <= ListLimit)
						{
							UE_LOG(LogIronveil, Warning, TEXT("Audit: a box %.0f x %.0f x %.0f cm (%s) has a corner %s above what is under it, at %s."), Size.X, Size.Y, Size.Z,
								*Describe(Component), WorstGap > 399.f ? TEXT("over 4 m") : *FString::Printf(TEXT("%.0f cm"), WorstGap), *MapSpot(World, Bottom));
						}
					}
				}
			}
		}
		UE_LOG(LogIronveil, Display, TEXT("Audit: %d resting boxes checked, %d with a corner in the air."), Checked, Faults);
		return Faults;
	}

	/** Pickups lying inside something solid, or with no floor under them to be reached from. */
	int32 AuditPickups(const UWorld& World)
	{
		int32 Faults = 0;
		int32 Checked = 0;
		for (TActorIterator<AIronveilItemPickup> It(const_cast<UWorld*>(&World)); It; ++It)
		{
			++Checked;
			const FVector Spot = It->GetActorLocation();
			FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilMapAudit), false, *It);
			FCollisionObjectQueryParams Solid(ECC_WorldStatic);
			TArray<FOverlapResult> Overlaps;
			World.OverlapMultiByObjectType(Overlaps, Spot, FQuat::Identity, Solid, FCollisionShape::MakeSphere(12.f), Params);
			// The unseen panels of railings hold players back only; an item against one is still within reach.
			Overlaps.RemoveAll([](const FOverlapResult& Overlap) { return !Overlap.GetComponent() || !Overlap.GetComponent()->IsVisible(); });
			const UPrimitiveComponent* Floor = nullptr;
			const float Drop = DropBelow(World, Spot, 300.f, &Floor);
			if (Overlaps.Num() > 0 || Drop > 120.f)
			{
				if (++Faults <= ListLimit)
				{
					const FString Why = Overlaps.Num() > 0 ? FString::Printf(TEXT("lies inside %s"), *Describe(Overlaps[0].GetComponent()))
						: (Drop > 299.f ? FString(TEXT("has nothing under it for 3 m")) : FString::Printf(TEXT("floats %.0f cm over %s"), Drop, *Describe(Floor)));
					UE_LOG(LogIronveil, Warning, TEXT("Audit: pickup %s %s, at %s."), *It->GetName(), *Why, *MapSpot(World, Spot));
				}
			}
		}
		UE_LOG(LogIronveil, Display, TEXT("Audit: %d pickups checked, %d inside something or over nothing."), Checked, Faults);
		return Faults;
	}

	/** Spawn points where a standing player would be inside something. */
	int32 AuditSpawns(const UWorld& World)
	{
		int32 Faults = 0;
		int32 Checked = 0;
		for (TActorIterator<APlayerStart> It(const_cast<UWorld*>(&World)); It; ++It)
		{
			++Checked;
			const FVector Spot = It->GetActorLocation();
			FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilMapAudit), false, *It);
			// Against the world only: a player already standing there is not in the way of the next.
			FHitResult Blocker;
			FCollisionObjectQueryParams World3D;
			World3D.AddObjectTypesToQuery(ECC_WorldStatic);
			World3D.AddObjectTypesToQuery(ECC_WorldDynamic);
			if (World.SweepSingleByObjectType(Blocker, Spot + FVector(0.f, 0.f, 5.f), Spot + FVector(0.f, 0.f, 6.f), FQuat::Identity, World3D, FCollisionShape::MakeCapsule(34.f, 86.f), Params))
			{
				if (++Faults <= ListLimit)
				{
					UE_LOG(LogIronveil, Warning, TEXT("Audit: spawn %s is blocked by %s (%s) touching it at %s, at %s."), *It->GetName(), *Describe(Blocker.GetComponent()),
						Blocker.GetComponent() ? *Blocker.GetComponent()->GetName() : TEXT("?"), *Blocker.ImpactPoint.ToCompactString(), *MapSpot(World, Spot));
				}
			}
		}
		UE_LOG(LogIronveil, Display, TEXT("Audit: %d spawn points checked, %d blocked."), Checked, Faults);
		return Faults;
	}

	/**
	 * 'ironveil.AuditMap': looks over every solid box resting on something, every pickup and every spawn point, and
	 * logs each one placed wrongly (a corner in the air, inside a wall, nowhere to stand) with where it is.
	 */
	void AuditMap(const TArray<FString>& Args, UWorld* World)
	{
		if (!World)
		{
			return;
		}
		const int32 Faults = AuditBoxes(*World) + AuditPickups(*World) + AuditSpawns(*World);
		UE_LOG(LogIronveil, Display, TEXT("Audit done: %d faults."), Faults);
	}

	FAutoConsoleCommandWithWorldAndArgs CmdAuditMap(
		TEXT("ironveil.AuditMap"),
		TEXT("Development builds only. Logs every solid box with a corner in the air, every pickup inside something or over nothing, and every blocked spawn point."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&AuditMap));
}
#endif
