#include "IronveilWeaponFinishContent.h"

#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Engine/Texture2D.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapMaterialGraph.h"
#include "Materials/Material.h"

namespace
{
	const FString FinishRoot = TEXT("/Game/Weapons/Finish");
	// The fine grain the other weapons and the items share (IronveilItemModels.cpp).
	const TCHAR* const GrainPath = TEXT("/Game/Items/Sheets/T_Items_Grain.T_Items_Grain");

	struct FSampleWeapon
	{
		const TCHAR* Mesh;
		const TCHAR* Material;
		const TCHAR* Colour;
		const TCHAR* Normals;
		/** Code: 1 where the weapon is polymer (grip, magazine, fore-end), by its place along (x) and up (y) the model in cm. */
		const TCHAR* Polymer;
		/** Places measured on the model: the mouth of the barrel, where a sight's foot and a foregrip go, the line of the iron sights. */
		FVector Muzzle;
		FVector SightMount;
		FVector Grip;
		FVector Sight;
	};

	const FSampleWeapon SampleWeapons[] = {
		{ TEXT("/Game/Weapons/Rifle/Meshes/SM_Rifle.SM_Rifle"), TEXT("M_RifleFinish"), TEXT("/Game/Weapons/Rifle/Textures/T_Rifle_BC.T_Rifle_BC"),
			TEXT("/Game/Weapons/Rifle/Textures/T_Rifle_N.T_Rifle_N"),
			TEXT("bool Hold = Place.y < 3.3 && Place.x > -6.0 && Place.x < 3.6; bool Magazine = Place.y < 0.25 && Place.x > 9.0; bool Pad = Place.x < -25.3;")
			TEXT(" bool Under = Place.y < 6.62 && Place.x < 38.5 && Place.x > 16.0 + (Place.y - 2.5) * 0.46; return Hold || Magazine || Pad || Under ? 1.0 : 0.0;"),
			FVector(0.0, 50.83, 9.93), FVector(0.0, 8.0, 14.81), FVector(0.0, 30.0, 2.88), FVector(0.0, 1.0, 16.69) },
		{ TEXT("/Game/Weapons/Pistol/Meshes/SM_Pistol.SM_Pistol"), TEXT("M_PistolFinish"), TEXT("/Game/Weapons/Pistol/Textures/T_Pistol_D.T_Pistol_D"),
			TEXT("/Game/Weapons/Pistol/Textures/T_Pistol_N.T_Pistol_N"),
			TEXT("bool Hold = Place.y < 3.55 - 0.14 * Place.x && Place.x < 3.6; bool Under = Place.x > 7.1 && Place.y < 5.87 + 0.42 * max(Place.x - 13.0, 0.0);")
			TEXT(" return Hold || Under ? 1.0 : 0.0;"),
			FVector(0.0, 19.2, 8.4), FVector(0.0, 9.5, 11.68), FVector(0.0, 11.0, 2.21), FVector(0.0, -2.55, 12.41) },
	};

	/**
	 * The maker's colour map read as light against dark only: its white panels become painted steel, its black parts
	 * polymer, both dark, with the paint rubbed to bare metal where the normal map turns an edge. The panels a hand holds
	 * are polymer too, or the weapon would be one grey from end to end.
	 */
	UMaterial* MakeFinish(const FSampleWeapon& Weapon)
	{
		UTexture2D* const Colour = LoadObject<UTexture2D>(nullptr, Weapon.Colour);
		UTexture2D* const Normals = LoadObject<UTexture2D>(nullptr, Weapon.Normals);
		UTexture2D* const Grain = LoadObject<UTexture2D>(nullptr, GrainPath);
		UMaterial* const Material = Colour && Normals && Grain ? IronveilMapMaterials::New(FinishRoot, Weapon.Material) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		using FPin = FIronveilMaterialPin;
		FIronveilMaterialGraph Graph(*Material);
		const FPin UV = Graph.TexCoord(0);
		Material->NumCustomizedUVs = 2;
		Graph.Output(UV, MP_CustomizedUVs0);
		Graph.Output(Graph.Mask(Graph.MeshPosition(), false, true, true), MP_CustomizedUVs1);
		const FPin Polymer = Graph.Custom(Weapon.Polymer, { { TEXT("Place"), Graph.TexCoord(1) } }, 1);
		const FPin Broad{ Graph.Texture(Normals, UV, /*bNormalMap*/ true).Expression, 0 };
		const FPin Fine = Graph.Texture(Grain, Graph.Mul(UV, Graph.Scalar(64.f)));
		const FPin Blotches{ Graph.Texture(Grain, Graph.Mul(UV, Graph.Scalar(4.f))).Expression, 3 };
		const FPin Light = Graph.Saturate(Graph.Dot(Graph.Mask(Graph.Texture(Colour, UV), true, true, true), Graph.Color(FLinearColor(0.3f, 0.59f, 0.11f))));
		const FPin Steel = Graph.Mul(Light, Graph.OneMinus(Polymer));
		const FPin Upright = Graph.Dot(Broad, Graph.Color(FLinearColor(0.f, 0.f, 1.f)));
		const FPin Rubbed = Graph.Saturate(Graph.Mul(Graph.Sub(Graph.Scalar(0.93f), Upright), Graph.Scalar(3.f)));
		const FPin Uneven = Graph.Add(Graph.Scalar(0.72f), Graph.Mul(Blotches, Graph.Scalar(0.56f)));
		const FPin Painted = Graph.Mul(Graph.Lerp(Graph.Color(FLinearColor(0.009f, 0.009f, 0.01f)), Graph.Color(FLinearColor(0.07f, 0.075f, 0.081f)), Steel), Uneven);
		Graph.Output(Graph.Lerp(Painted, Graph.Color(FLinearColor(0.24f, 0.235f, 0.225f)), Graph.Mul(Rubbed, Steel)), MP_BaseColor);
		Graph.Output(Graph.Lerp(Graph.Scalar(0.05f), Graph.Scalar(0.75f), Steel), MP_Metallic);
		Graph.Output(Graph.Saturate(Graph.Add(Graph.Lerp(Graph.Scalar(0.62f), Graph.Scalar(0.34f), Steel), Graph.Mul(Blotches, Graph.Scalar(0.16f)))), MP_Roughness);
		Graph.Output(Graph.Lerp(Graph.Scalar(0.25f), Graph.Scalar(0.5f), Steel), MP_Specular);
		Graph.Output(Graph.Custom(TEXT("return normalize(float3(Broad.xy + (Fine.xy * 2.0 - 1.0) * Much, Broad.z));"),
			{ { TEXT("Broad"), Broad }, { TEXT("Fine"), Graph.Mask(Fine, true, true) }, { TEXT("Much"), Graph.Lerp(Graph.Scalar(0.18f), Graph.Scalar(0.04f), Steel) } }, 3), MP_Normal);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/** Named places the game reads (AIronveilWeapon), put on the maker's model without touching its shape. */
	void SetSocket(UStaticMesh& Mesh, FName Name, const FVector& Place)
	{
		while (UStaticMeshSocket* const Old = Mesh.FindSocket(Name))
		{
			Mesh.RemoveSocket(Old);
		}
		UStaticMeshSocket* const Socket = NewObject<UStaticMeshSocket>(&Mesh);
		Socket->SocketName = Name;
		Socket->RelativeLocation = Place;
		Mesh.AddSocket(Socket);
	}

	bool Apply(const FSampleWeapon& Weapon)
	{
		// The material first: once the mesh is loaded, so is the finish an earlier run gave it, which then cannot be remade.
		UMaterial* const Finish = MakeFinish(Weapon);
		UStaticMesh* const Mesh = Finish ? LoadObject<UStaticMesh>(nullptr, Weapon.Mesh) : nullptr;
		if (!Mesh)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Weapon finish: %s, its maps, the items' grain or its material could not be made."), Weapon.Mesh);
			return false;
		}
		for (int32 Slot = 0; Slot < Mesh->GetStaticMaterials().Num(); ++Slot)
		{
			Mesh->SetMaterial(Slot, Finish);
		}
		SetSocket(*Mesh, TEXT("Muzzle"), Weapon.Muzzle);
		SetSocket(*Mesh, TEXT("SightMount"), Weapon.SightMount);
		SetSocket(*Mesh, TEXT("Grip"), Weapon.Grip);
		SetSocket(*Mesh, TEXT("Sight"), Weapon.Sight);
		UE_LOG(LogIronveilContent, Display, TEXT("Weapon finish: %s, %d sockets."), Weapon.Mesh, Mesh->Sockets.Num());
		return IronveilEditorAssets::SaveAsset(Mesh);
	}
}

bool IronveilWeaponFinishContent::Build()
{
	bool bOk = true;
	for (const FSampleWeapon& Weapon : SampleWeapons)
	{
		bOk &= Apply(Weapon);
	}
	return bOk;
}
