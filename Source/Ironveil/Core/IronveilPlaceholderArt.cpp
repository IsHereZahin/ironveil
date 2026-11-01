#include "Core/IronveilPlaceholderArt.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
	template <typename T>
	T* LoadEngineAsset(const TCHAR* Path)
	{
		// FindObject first inside LoadObject keeps repeat calls cheap.
		return LoadObject<T>(nullptr, Path);
	}
}

UStaticMesh* IronveilPlaceholderArt::Cube()
{
	return LoadEngineAsset<UStaticMesh>(TEXT("/Engine/BasicShapes/Cube.Cube"));
}

UStaticMesh* IronveilPlaceholderArt::Sphere()
{
	return LoadEngineAsset<UStaticMesh>(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
}

UStaticMesh* IronveilPlaceholderArt::Cylinder()
{
	return LoadEngineAsset<UStaticMesh>(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
}

UMaterialInterface* IronveilPlaceholderArt::ShapeMaterial()
{
	return LoadEngineAsset<UMaterialInterface>(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
}

UMaterialInterface* IronveilPlaceholderArt::GridMaterial()
{
	return LoadEngineAsset<UMaterialInterface>(TEXT("/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial"));
}

UTexture2D* IronveilPlaceholderArt::TouchControlBackground()
{
	return LoadEngineAsset<UTexture2D>(TEXT("/Engine/MobileResources/HUD/VirtualJoystick_Background.VirtualJoystick_Background"));
}

UTexture2D* IronveilPlaceholderArt::TouchControlThumb()
{
	return LoadEngineAsset<UTexture2D>(TEXT("/Engine/MobileResources/HUD/VirtualJoystick_Thumb.VirtualJoystick_Thumb"));
}

void IronveilPlaceholderArt::MakeCosmetic(UStaticMeshComponent* Mesh)
{
	if (!Mesh)
	{
		return;
	}
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetCanEverAffectNavigation(false);
}

void IronveilPlaceholderArt::Tint(UPrimitiveComponent* Component, const FLinearColor& Color)
{
	if (!Component)
	{
		return;
	}

	UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Component->GetMaterial(0));
	if (!Material)
	{
		Material = Component->CreateDynamicMaterialInstance(0, ShapeMaterial());
	}
	if (Material)
	{
		// BasicShapeMaterial exposes its base colour as the "Color" vector parameter.
		Material->SetVectorParameterValue(TEXT("Color"), Color);
	}
}
