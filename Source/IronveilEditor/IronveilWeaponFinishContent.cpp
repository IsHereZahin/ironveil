#include "IronveilWeaponFinishContent.h"

#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapMaterialGraph.h"
#include "Materials/Material.h"

namespace
{
	const FString FinishRoot = TEXT("/Game/Weapons/Finish");

	/**
	 * The maker's colour map read as light against dark only: its white panels become painted steel, its black parts
	 * polymer, both dark, with the paint rubbed to bare metal where the normal map turns an edge.
	 */
	UMaterial* MakeFinish(const TCHAR* Name, UTexture2D* Colour, UTexture2D* Normals)
	{
		UMaterial* Material = Colour && Normals ? IronveilMapMaterials::New(FinishRoot, Name) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		using FPin = FIronveilMaterialPin;
		FIronveilMaterialGraph Graph(*Material);
		const FPin UV = Graph.TexCoord(0);
		const FPin Normal{ Graph.Texture(Normals, UV, /*bNormalMap*/ true).Expression, 0 };
		const FPin Panel = Graph.Saturate(Graph.Dot(Graph.Mask(Graph.Texture(Colour, UV), true, true, true), Graph.Color(FLinearColor(0.3f, 0.59f, 0.11f))));
		const FPin Upright = Graph.Dot(Normal, Graph.Color(FLinearColor(0.f, 0.f, 1.f)));
		const FPin Rubbed = Graph.Saturate(Graph.Mul(Graph.Sub(Graph.Scalar(0.93f), Upright), Graph.Scalar(3.f)));
		const FPin Painted = Graph.Lerp(Graph.Color(FLinearColor(0.012f, 0.012f, 0.013f)), Graph.Color(FLinearColor(0.05f, 0.052f, 0.052f)), Panel);
		Graph.Output(Graph.Lerp(Painted, Graph.Color(FLinearColor(0.2f, 0.195f, 0.185f)), Graph.Mul(Rubbed, Panel)), MP_BaseColor);
		Graph.Output(Graph.Lerp(Graph.Scalar(0.1f), Graph.Scalar(0.7f), Panel), MP_Metallic);
		Graph.Output(Graph.Lerp(Graph.Scalar(0.62f), Graph.Scalar(0.43f), Panel), MP_Roughness);
		Graph.Output(Normal, MP_Normal);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	bool Apply(const TCHAR* MeshPath, const TCHAR* Name, const TCHAR* ColourPath, const TCHAR* NormalsPath)
	{
		// The material first: once the mesh is loaded, so is the finish an earlier run gave it, which then cannot be remade.
		UMaterial* const Finish = MakeFinish(Name, LoadObject<UTexture2D>(nullptr, ColourPath), LoadObject<UTexture2D>(nullptr, NormalsPath));
		UStaticMesh* const Mesh = Finish ? LoadObject<UStaticMesh>(nullptr, MeshPath) : nullptr;
		if (!Mesh)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Weapon finish: %s, its maps or its material could not be made."), MeshPath);
			return false;
		}
		for (int32 Slot = 0; Slot < Mesh->GetStaticMaterials().Num(); ++Slot)
		{
			Mesh->SetMaterial(Slot, Finish);
		}
		return IronveilEditorAssets::SaveAsset(Mesh);
	}
}

bool IronveilWeaponFinishContent::Build()
{
	bool bOk = Apply(TEXT("/Game/Weapons/Rifle/Meshes/SM_Rifle.SM_Rifle"), TEXT("M_RifleFinish"), TEXT("/Game/Weapons/Rifle/Textures/T_Rifle_BC.T_Rifle_BC"),
		TEXT("/Game/Weapons/Rifle/Textures/T_Rifle_N.T_Rifle_N"));
	bOk &= Apply(TEXT("/Game/Weapons/Pistol/Meshes/SM_Pistol.SM_Pistol"), TEXT("M_PistolFinish"), TEXT("/Game/Weapons/Pistol/Textures/T_Pistol_D.T_Pistol_D"),
		TEXT("/Game/Weapons/Pistol/Textures/T_Pistol_N.T_Pistol_N"));
	return bOk;
}
