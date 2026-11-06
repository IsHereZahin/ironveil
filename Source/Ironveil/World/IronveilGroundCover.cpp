#include "World/IronveilGroundCover.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	// Phones get a sparser, shorter ring: grass is the most expensive thing on screen per square metre.
#if PLATFORM_ANDROID || PLATFORM_IOS
	constexpr float DefaultGroundCoverDensity = 0.6f;
	constexpr float DefaultGroundCoverDistance = 0.75f;
#else
	constexpr float DefaultGroundCoverDensity = 1.f;
	constexpr float DefaultGroundCoverDistance = 1.f;
#endif

	TAutoConsoleVariable<int32> CVarGroundCover(
		TEXT("ironveil.GroundCover"),
		1,
		TEXT("Draw grass, flowers and reeds round the camera (1) or not (0)."));

	TAutoConsoleVariable<float> CVarGroundCoverDensity(
		TEXT("ironveil.GroundCoverDensity"),
		DefaultGroundCoverDensity,
		TEXT("Ground cover clumps, as a fraction of the map's full density."));

	TAutoConsoleVariable<float> CVarGroundCoverDistance(
		TEXT("ironveil.GroundCoverDistance"),
		DefaultGroundCoverDistance,
		TEXT("How far ground cover is drawn, as a fraction of each kind's own distance."));

	/** A kind is scattered again once the camera has moved this fraction of its radius (at most MaxRebuildStep cm). */
	constexpr float RebuildStepFraction = 0.18f;
	constexpr float MaxRebuildStep = 700.f;
	/** Clumps sit this far into the ground, so no edge floats over a slope. */
	constexpr float GroundSink = 4.f;
	/** Below this amount a channel grows nothing. */
	constexpr float MinCover = 0.04f;
	/** Clumps lean up to this far off upright either way (degrees). */
	constexpr float MaxLean = 7.f;
	/** The grass material's distance at which a clump has shrunk into the ground. */
	const FName FadeDistanceParameter(TEXT("FadeDistance"));

	uint32 HashGroundLattice(int32 X, int32 Y, int32 Salt)
	{
		uint32 N = static_cast<uint32>(X) * 73856093u ^ static_cast<uint32>(Y) * 19349663u ^ static_cast<uint32>(Salt) * 83492791u;
		N = (N ^ (N >> 13)) * 1274126177u;
		return (N ^ (N >> 16)) | 1u;
	}

	/** A few deterministic random numbers per lattice point (xorshift). */
	struct FGroundLatticeRandom
	{
		uint32 State;

		explicit FGroundLatticeRandom(uint32 Seed) : State(Seed) {}

		float Next()
		{
			State ^= State << 13;
			State ^= State >> 17;
			State ^= State << 5;
			return static_cast<float>(State & 0xFFFFFF) / 16777215.f;
		}
	};
}

AIronveilGroundCover::AIronveilGroundCover()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Static);
	SetCanBeDamaged(false);
}

void AIronveilGroundCover::BeginPlay()
{
	Super::BeginPlay();

	const bool bValidGrids = GridPoints > 1 && Heights.Num() == GridPoints * GridPoints && Cover.Num() == Heights.Num();
	if (GetNetMode() == NM_DedicatedServer || !bValidGrids)
	{
		SetActorTickEnabled(false);
		return;
	}

	for (int32 Index = 0; Index < Kinds.Num(); ++Index)
	{
		UHierarchicalInstancedStaticMeshComponent* Component = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, *FString::Printf(TEXT("GroundCover%d"), Index));
		Component->SetMobility(EComponentMobility::Static);
		Component->SetStaticMesh(Kinds[Index].Mesh);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetCanEverAffectNavigation(false);
		Component->SetCastShadow(false);
		Component->bAffectDistanceFieldLighting = false;
		Component->SetupAttachment(RootComponent);
		Component->RegisterComponent();
		Components.Add(Component);
		Materials.Add(Kinds[Index].Mesh ? Component->CreateDynamicMaterialInstance(0) : nullptr);
	}
	BuiltCenters.Init(FVector2D(TNumericLimits<float>::Max()), Kinds.Num());
	BuiltRadii.Init(-1.f, Kinds.Num());
	BuiltDensities.Init(-1.f, Kinds.Num());
}

void AIronveilGroundCover::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	FVector View;
	if (!GetViewLocation(View))
	{
		return;
	}
	const FVector2D Center(View.X, View.Y);
	const float DistanceScale = CVarGroundCover.GetValueOnGameThread() != 0 ? FMath::Max(CVarGroundCoverDistance.GetValueOnGameThread(), 0.f) : 0.f;
	const float DensityScale = FMath::Clamp(CVarGroundCoverDensity.GetValueOnGameThread(), 0.f, 4.f);
	for (int32 Index = 0; Index < Kinds.Num(); ++Index)
	{
		const float Radius = Kinds[Index].Distance * DistanceScale;
		const float Step = FMath::Min(Radius * RebuildStepFraction, MaxRebuildStep);
		const bool bSettingsChanged = !FMath::IsNearlyEqual(Radius, BuiltRadii[Index]) || !FMath::IsNearlyEqual(DensityScale, BuiltDensities[Index]);
		if (!bSettingsChanged && FVector2D::DistSquared(Center, BuiltCenters[Index]) <= FMath::Square(Step))
		{
			continue;
		}
		Rebuild(Index, Center, Radius, DensityScale);
		BuiltCenters[Index] = Center;
		BuiltRadii[Index] = Radius;
		BuiltDensities[Index] = DensityScale;
		if (UMaterialInstanceDynamic* Material = Materials[Index])
		{
			Material->SetScalarParameterValue(FadeDistanceParameter, Radius);
		}
		// One kind per frame, so a move never rebuilds the whole ring at once.
		break;
	}
}

bool AIronveilGroundCover::GetViewLocation(FVector& OutLocation) const
{
	const UWorld* World = GetWorld();
	const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
	if (!Player || !Player->PlayerCameraManager)
	{
		return false;
	}
	OutLocation = Player->PlayerCameraManager->GetCameraLocation();
	return true;
}

void AIronveilGroundCover::Rebuild(int32 KindIndex, const FVector2D& Center, float Radius, float DensityScale)
{
	const FIronveilGroundCoverKind& Kind = Kinds[KindIndex];
	UHierarchicalInstancedStaticMeshComponent* Component = Components[KindIndex];
	if (!Component)
	{
		return;
	}

	TArray<FTransform> Transforms;
	const float PerSquareMetre = Kind.Density * DensityScale;
	if (Kind.Mesh && PerSquareMetre > 0.f && Radius > 0.f)
	{
		// One candidate per lattice cell, fixed in the world, so the same clumps come back to the same spots.
		const float Spacing = 100.f / FMath::Sqrt(PerSquareMetre);
		const int32 MinI = FMath::FloorToInt((Center.X - Radius) / Spacing);
		const int32 MaxI = FMath::CeilToInt((Center.X + Radius) / Spacing);
		const int32 MinJ = FMath::FloorToInt((Center.Y - Radius) / Spacing);
		const int32 MaxJ = FMath::CeilToInt((Center.Y + Radius) / Spacing);
		const float RadiusSquared = FMath::Square(Radius);
		const float GridMax = (GridPoints - 1) * GridSpacing;
		Transforms.Reserve(FMath::CeilToInt(PI * RadiusSquared / FMath::Square(Spacing) * 0.6f));
		for (int32 I = MinI; I <= MaxI; ++I)
		{
			for (int32 J = MinJ; J <= MaxJ; ++J)
			{
				FGroundLatticeRandom Random(HashGroundLattice(I, J, KindIndex * 7919 + 17));
				const FVector2D Point((I + Random.Next()) * Spacing, (J + Random.Next()) * Spacing);
				const FVector2D InGrid = Point - GridOrigin;
				if (FVector2D::DistSquared(Point, Center) > RadiusSquared || InGrid.X < 0.f || InGrid.Y < 0.f || InGrid.X >= GridMax || InGrid.Y >= GridMax)
				{
					continue;
				}
				const float Amount = CoverAt(Point, Kind.Channel);
				if (Amount < MinCover || Random.Next() > Amount)
				{
					continue;
				}
				// Thinner cover is shorter as well as sparser, so patches fade out at their edges.
				const float Scale = FMath::Lerp(Kind.MinScale, Kind.MaxScale, Random.Next()) * (0.7f + 0.3f * Amount);
				const FRotator Rotation((Random.Next() - 0.5f) * 2.f * MaxLean, Random.Next() * 360.f, (Random.Next() - 0.5f) * 2.f * MaxLean);
				Transforms.Emplace(Rotation, FVector(Point.X, Point.Y, HeightAt(Point) - GroundSink), FVector(Scale));
			}
		}
	}

	Component->ClearInstances();
	if (Transforms.Num() > 0)
	{
		Component->AddInstances(Transforms, /*bShouldReturnIndices*/ false, /*bWorldSpace*/ true, /*bUpdateNavigation*/ false);
	}
}

float AIronveilGroundCover::HeightAt(const FVector2D& World) const
{
	const float GX = (World.X - GridOrigin.X) / GridSpacing;
	const float GY = (World.Y - GridOrigin.Y) / GridSpacing;
	const int32 I = FMath::Clamp(FMath::FloorToInt(GX), 0, GridPoints - 2);
	const int32 J = FMath::Clamp(FMath::FloorToInt(GY), 0, GridPoints - 2);
	// FX runs along world Y and FY along world X, as the map generator's cells split along the same diagonal.
	const float FX = FMath::Clamp(GY - J, 0.f, 1.f);
	const float FY = FMath::Clamp(GX - I, 0.f, 1.f);
	auto At = [this](int32 Row, int32 Column) { return static_cast<float>(Heights[Row * GridPoints + Column]) + HeightOffset; };
	const float H00 = At(I, J);
	const float HAlongY = At(I, J + 1);
	const float HAlongX = At(I + 1, J);
	const float H11 = At(I + 1, J + 1);
	if (FX + FY <= 1.f)
	{
		return H00 + (HAlongY - H00) * FX + (HAlongX - H00) * FY;
	}
	return H11 + (HAlongX - H11) * (1.f - FX) + (HAlongY - H11) * (1.f - FY);
}

float AIronveilGroundCover::CoverAt(const FVector2D& World, int32 Channel) const
{
	const float GX = (World.X - GridOrigin.X) / GridSpacing;
	const float GY = (World.Y - GridOrigin.Y) / GridSpacing;
	const int32 I = FMath::Clamp(FMath::FloorToInt(GX), 0, GridPoints - 2);
	const int32 J = FMath::Clamp(FMath::FloorToInt(GY), 0, GridPoints - 2);
	const float FX = FMath::Clamp(GX - I, 0.f, 1.f);
	const float FY = FMath::Clamp(GY - J, 0.f, 1.f);
	auto At = [this, Channel](int32 Row, int32 Column)
	{
		const FColor& Value = Cover[Row * GridPoints + Column];
		const uint8 Byte = Channel == 0 ? Value.R : (Channel == 1 ? Value.G : (Channel == 2 ? Value.B : Value.A));
		return Byte / 255.f;
	};
	return FMath::Lerp(FMath::Lerp(At(I, J), At(I, J + 1), FY), FMath::Lerp(At(I + 1, J), At(I + 1, J + 1), FY), FX);
}
