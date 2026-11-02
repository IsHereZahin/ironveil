#include "World/BlockoutGeometry.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Engine/CollisionProfile.h"

namespace
{
	/** Tints per look; the ground keeps the engine grid so distances read at a glance. */
	FLinearColor GetBlockoutStyleColor(EBlockoutStyle Style)
	{
		switch (Style)
		{
		case EBlockoutStyle::Wall:     return FLinearColor(0.30f, 0.32f, 0.35f);
		case EBlockoutStyle::Cover:    return FLinearColor(0.12f, 0.14f, 0.17f);
		case EBlockoutStyle::Building: return FLinearColor(0.18f, 0.25f, 0.34f);
		case EBlockoutStyle::Accent:   return FLinearColor(0.85f, 0.42f, 0.08f);
		default:                       return FLinearColor::White;
		}
	}

	const TCHAR* GetBlockoutStyleName(EBlockoutStyle Style)
	{
		switch (Style)
		{
		case EBlockoutStyle::Ground:   return TEXT("Ground");
		case EBlockoutStyle::Wall:     return TEXT("Walls");
		case EBlockoutStyle::Cover:    return TEXT("Cover");
		case EBlockoutStyle::Building: return TEXT("Buildings");
		case EBlockoutStyle::Accent:   return TEXT("Accents");
		default:                       return TEXT("Other");
		}
	}
}

AIronveilBlockoutGeometry::AIronveilBlockoutGeometry()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Root->SetMobility(EComponentMobility::Movable);

	for (int32 Index = 0; Index < static_cast<int32>(EBlockoutStyle::Count); ++Index)
	{
		const EBlockoutStyle Style = static_cast<EBlockoutStyle>(Index);
		UInstancedStaticMeshComponent* Mesh = CreateDefaultSubobject<UInstancedStaticMeshComponent>(GetBlockoutStyleName(Style));
		Mesh->SetupAttachment(Root);
		Mesh->SetStaticMesh(IronveilPlaceholderArt::Cube());
		Mesh->SetMaterial(0, Style == EBlockoutStyle::Ground ? IronveilPlaceholderArt::GridMaterial() : IronveilPlaceholderArt::ShapeMaterial());
		// No baked lighting: lit by the movable sun and sky, as the test range is.
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		StyleMeshes.Add(Mesh);
	}
}

void AIronveilBlockoutGeometry::SetBoxes(const TArray<FBlockoutStyledBox>& InBoxes)
{
	Boxes = InBoxes;
	RebuildInstances();
}

void AIronveilBlockoutGeometry::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RebuildInstances();
}

void AIronveilBlockoutGeometry::RebuildInstances()
{
	for (UInstancedStaticMeshComponent* Mesh : StyleMeshes)
	{
		if (Mesh)
		{
			Mesh->ClearInstances();
		}
	}
	for (const FBlockoutStyledBox& Entry : Boxes)
	{
		const int32 Index = static_cast<int32>(Entry.Style);
		if (StyleMeshes.IsValidIndex(Index) && StyleMeshes[Index])
		{
			const FBlockoutBox& Box = Entry.Box;
			StyleMeshes[Index]->AddInstance(FTransform(Box.Rotation, Box.Center, Box.Size / IronveilPlaceholderArt::BasicShapeSize));
		}
	}
}

void AIronveilBlockoutGeometry::BeginPlay()
{
	Super::BeginPlay();

	// Tinted where it is drawn; a dedicated server only needs the collision.
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	for (int32 Index = 0; Index < StyleMeshes.Num(); ++Index)
	{
		const EBlockoutStyle Style = static_cast<EBlockoutStyle>(Index);
		if (Style != EBlockoutStyle::Ground && StyleMeshes[Index])
		{
			IronveilPlaceholderArt::Tint(StyleMeshes[Index], GetBlockoutStyleColor(Style));
		}
	}
}
