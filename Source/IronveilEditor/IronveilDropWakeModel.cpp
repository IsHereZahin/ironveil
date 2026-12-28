#include "IronveilDropWakeModel.h"

#include "Drop/IronveilDropWorks.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"

namespace IronveilDropWakeModelDetail
{
	using namespace IronveilDropData;
	using FPin = FIronveilMaterialPin;

	/** One card of a full-grown puff (cm): where its middle stands off the puff's, half its width and height, and how it is veined. */
	struct FCard
	{
		FVector2f Off;
		FVector2f Half;
		/** It comes up this share of the puff's life after the first. */
		float Begins;
		/** Which of the sheet's four billows it takes its veins from, and how far that is turned (radians). */
		float Picture;
		float Turn;
	};

	/** Wider than high, the way wind drives dust along the ground: a long one and one that stands higher. */
	const FCard Cards[][2] = {
		{ { { 60.f, -90.f }, { 560.f, 240.f }, 0.f, 0.f, 0.06f }, { { -130.f, 140.f }, { 380.f, 330.f }, 0.08f, 1.f, 0.7f } },
		{ { { -50.f, 100.f }, { 540.f, 230.f }, 0.f, 3.f, -0.05f }, { { 140.f, -120.f }, { 400.f, 310.f }, 0.08f, 2.f, -0.6f } },
	};
	constexpr int32 CardsAPuff = UE_ARRAY_COUNT(Cards[0]);

	/**
	 * The room its puffs come and go in, from the aircraft's place on the ground (cm): before it as they are blown out of the
	 * hall, far behind it on its run. The cards stand spread over it in the mesh, so that the box round the mesh is this one.
	 */
	const FBox3f Room(FVector3f(-8400.f, -2050.f, 0.f), FVector3f(2100.f, 2050.f, 640.f));

	/** A soft dark spot on the ground under the aircraft, in its space (cm; IronveilDropWorks.cpp has the wheels'). */
	struct FSpot
	{
		FVector2f Middle;
		/** To where nothing is left of it; half as dark as in its middle at a bit over half the way. */
		FVector2f Half;
		float Darkest;
		/** What it belongs to: the custom data of the same number says how much of it there is. */
		int32 Under;
	};

	/** The main wheels stand one behind the other, the nose's side by side. The belly is under half a metre from the ground, the whole length to the ramp. */
	const FSpot Spots[] = {
		{ { 190.f, 0.f }, { 950.f, 300.f }, 0.34f, ShadeBelly },
		{ { 72.f, -192.f }, { 95.f, 68.f }, 0.72f, ShadeMain },
		{ { -72.f, -192.f }, { 95.f, 68.f }, 0.72f, ShadeMain },
		{ { 72.f, 192.f }, { 95.f, 68.f }, 0.72f, ShadeMain },
		{ { -72.f, 192.f }, { 95.f, 68.f }, 0.72f, ShadeMain },
		{ { 812.f, 0.f }, { 74.f, 62.f }, 0.72f, ShadeNose },
	};

	/** Channel 0: the spot's corner, -1 to 1. 1: Darkest, Under. */
	bool SaveShade(UMaterial* Material)
	{
		FIronveilMeshBuilder Mesh(1);
		for (const FSpot& Spot : Spots)
		{
			int32 Corners[4];
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				const FVector2f At(Corner == 0 || Corner == 3 ? -1.f : 1.f, Corner < 2 ? -1.f : 1.f);
				Corners[Corner] = Mesh.AddVertex(FVector3f(Spot.Middle + At * Spot.Half, 0.f), FVector3f::UpVector, FLinearColor::White, At);
				Mesh.SetData(Corners[Corner], FVector2f(Spot.Darkest, Spot.Under));
			}
			Mesh.AddQuad(0, Corners[0], Corners[1], Corners[2], Corners[3], FVector3f::UpVector);
		}
		return IronveilMeshAssets::SaveStaticMesh(TEXT("/Game/Items/Models/SM_Drop_Shade"), { &Mesh }, { 1.f }, { Material }, EIronveilMeshCollision::None,
			FIronveilMeshCollisionShapes(), -1, /*bFullPrecisionUVs*/ true, /*ShadowLODs*/ 0) != nullptr;
	}

	/** M_DropShade: as dark as the shade under a body's feet (M_ContactShade), and as soft. */
	UMaterial* MakeShadeMaterial()
	{
		UMaterial* const Material = IronveilMapMaterials::New(TEXT("/Game/Items/Sheets"), TEXT("M_DropShade"));
		if (!Material)
		{
			return nullptr;
		}
		Material->BlendMode = BLEND_Translucent;
		Material->SetShadingModel(MSM_Unlit);
		FIronveilMaterialGraph Graph(*Material);
		Graph.Output(Graph.Color(FLinearColor(0.012f, 0.013f, 0.016f)), MP_EmissiveColor);
		Graph.Output(Graph.Custom(TEXT(R"(
float Near = saturate(1.0 - dot(At, At));
return Near * sqrt(Near) * Spot.x * (Spot.y < 0.5 ? Main : Spot.y < 1.5 ? Nose : Belly);)"),
			{ { TEXT("At"), Graph.TexCoord(0) }, { TEXT("Spot"), Graph.TexCoord(1) }, { TEXT("Main"), Graph.CustomData(TEXT("Main"), ShadeMain) },
				{ TEXT("Nose"), Graph.CustomData(TEXT("Nose"), ShadeNose) }, { TEXT("Belly"), Graph.CustomData(TEXT("Belly"), ShadeBelly) } }, 1), MP_Opacity);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/** Channel 0: the card's corner, -1 to 1. 1: its puff, its picture. 2: Off. 3: Half. 4: Begins, Turn. */
	bool SaveMesh(UMaterial* Material)
	{
		FIronveilMeshBuilder Mesh(1);
		for (int32 Puff = 0; Puff < WakePuffCount; ++Puff)
		{
			for (int32 Index = 0; Index < CardsAPuff; ++Index)
			{
				const FCard& Card = Cards[Puff % UE_ARRAY_COUNT(Cards)][Index];
				const FVector3f Share(Puff / (WakePuffCount - 1.f), Puff % 2, Index / (CardsAPuff - 1.f));
				const FVector3f Inset(0.f, Card.Half.X, Card.Half.Y);
				const FVector3f Stands = Room.Min + Inset + Share * (Room.GetSize() - Inset * 2.f);
				int32 Corners[4];
				for (int32 Corner = 0; Corner < 4; ++Corner)
				{
					const FVector2f At(Corner == 0 || Corner == 3 ? -1.f : 1.f, Corner < 2 ? -1.f : 1.f);
					Corners[Corner] = Mesh.AddVertex(Stands + FVector3f(0.f, At.X * Card.Half.X, At.Y * Card.Half.Y), FVector3f::UpVector, FLinearColor::White, At);
					Mesh.SetData(Corners[Corner], FVector2f(Puff, Card.Picture));
					Mesh.SetChannel(2, Corners[Corner], Card.Off);
					Mesh.SetChannel(3, Corners[Corner], Card.Half);
					Mesh.SetChannel(4, Corners[Corner], FVector2f(Card.Begins, Card.Turn));
				}
				Mesh.AddQuad(0, Corners[0], Corners[1], Corners[2], Corners[3], FVector3f(-1.f, 0.f, 0.f));
			}
		}
		return IronveilMeshAssets::SaveStaticMesh(TEXT("/Game/Items/Models/SM_Drop_Wake"), { &Mesh }, { 1.f }, { Material }, EIronveilMeshCollision::None,
			FIronveilMeshCollisionShapes(), -1, /*bFullPrecisionUVs*/ true, /*ShadowLODs*/ 0) != nullptr;
	}

	/**
	 * Where a card's corner is, from the eye. It grows all its life and ends at the ground: what lay under it would only cost.
	 * Place is the corner on the puff, 1 at its rim; Lift how high it is over the ground (in half heights); Shows how much of
	 * the puff there is: up quickly, whole for a third of its life, then thinner, and none of it within a few metres of the eye,
	 * where it would fill the screen. Veins: the corner on the sheet, well inside one of the four billows in its upper row, whose
	 * own edge is as hard as smoke's; it turns and widens slowly, so that the dust is never still.
	 */
	const TCHAR* const CardCode = TEXT(R"(
float Own = saturate((Puff.w - Last.x) / (1.0 - Last.x));
float Grown = Size * (1.0 - 0.6 * (1.0 - Own) * (1.0 - Own));
float2 Half = Halves * Grown;
Place = float2(At.x, max(At.y, -0.35));
float3 Middle = AxisX * (Puff.x + Off.x * Grown) + AxisY * (Puff.y + Off.y * Grown) + AxisZ * (Puff.z + 0.35 * Half.y);
float3 Corner = ResolvedView.ViewRight * (Place.x * Half.x) + ResolvedView.ViewUp * (Place.y * Half.y);
Lift = (dot(Middle + Corner, AxisZ) - Puff.z) / Half.y;
float S, C;
sincos(Last.y * (0.6 + Own), S, C);
float2 Turned = float2(Place.x * C - Place.y * S, Place.x * S + Place.y * C) * (0.30 + 0.05 * Own);
Veins = float2(Picture + 0.5 + Turned.x, 0.5 - Turned.y) * float2(0.25, 0.5);
float3 Seen = Ray - Rest + Middle;
Shows = smoothstep(0.0, 0.16, Own) * (1.0 - smoothstep(0.3, 1.0, Own)) * saturate((dot(Seen, ResolvedView.ViewForward) - 400.0) / 500.0);
return Shows > 0.0 ? Seen + Corner : Seen;)");

	/** Pale and warm, as dust is with a lamp or the sun in it; lit through and through, it has next to no shade of its own. */
	const TCHAR* const LightCode = TEXT("return float3(0.66, 0.46, 0.30) * (0.85 + 0.25 * Shade);");

	/** A veil: thinner and thinner toward its rim, uneven within, and without a line where it meets the ground. */
	const TCHAR* const ThickCode = TEXT(R"(
float Soft = saturate(1.0 - dot(Place, Place));
return 0.85 * Soft * Soft * (0.25 + 0.75 * smoothstep(0.35, 0.95, Shade)) * smoothstep(0.0, 0.35, Shown.y) * Shown.x;)");

	/** M_DropWake: see the header. Unlit, since the billows' light and shade are drawn. */
	UMaterial* MakeMaterial(UTexture2D* Billows)
	{
		UMaterial* const Material = IronveilMapMaterials::New(TEXT("/Game/Items/Sheets"), TEXT("M_DropWake"));
		if (!Material)
		{
			return nullptr;
		}
		Material->BlendMode = BLEND_Translucent;
		Material->SetShadingModel(MSM_Unlit);
		Material->TwoSided = true;
		Material->NumCustomizedUVs = 3;
		FIronveilMaterialGraph Graph(*Material);
		auto Axis = [&Graph](float X, float Y, float Z) { return Graph.LocalToWorldVector(Graph.Mask(Graph.Color(FLinearColor(X, Y, Z)), true, true, true)); };

		// Of all the puffs' numbers, those of the card's own.
		const FPin PuffAndPicture = Graph.TexCoord(1);
		const FPin Which = Graph.Mask(PuffAndPicture, true, false);
		FPin Puff;
		for (int32 Index = 0; Index < WakePuffCount; ++Index)
		{
			auto Number = [&Graph, Index](int32 Of) { return Graph.CustomData(*FString::Printf(TEXT("Puff%d_%d"), Index, Of), WakePuffs + Index * WakePuffSize + Of); };
			const FPin Own = Graph.Append(Graph.Append(Number(0), Number(1)), Graph.Append(Number(2), Number(3)));
			Puff = Index == 0 ? Own : Graph.Lerp(Puff, Own, Graph.Step(Graph.Scalar(Index - 0.5f), Which));
		}

		const FPin At = Graph.TexCoord(0);
		const FPin Ray = Graph.CameraRelativePosition();
		const FPin Card = Graph.Custom(CardCode,
			{ { TEXT("Ray"), Ray }, { TEXT("Rest"), Graph.LocalToWorldVector(Graph.MeshPosition()) }, { TEXT("At"), At }, { TEXT("Puff"), Puff }, { TEXT("Off"), Graph.TexCoord(2) },
				{ TEXT("Halves"), Graph.TexCoord(3) }, { TEXT("Last"), Graph.TexCoord(4) }, { TEXT("Picture"), Graph.Mask(PuffAndPicture, false, true) }, { TEXT("Size"), Graph.CustomData(TEXT("Size"), WakeSize) },
				{ TEXT("AxisX"), Axis(1.f, 0.f, 0.f) }, { TEXT("AxisY"), Axis(0.f, 1.f, 0.f) }, { TEXT("AxisZ"), Axis(0.f, 0.f, 1.f) } },
			3, { { TEXT("Place"), 2 }, { TEXT("Veins"), 2 }, { TEXT("Shows"), 1 }, { TEXT("Lift"), 1 } });
		Graph.Output(Graph.Custom(TEXT("return Card - Ray;"), { { TEXT("Card"), Card }, { TEXT("Ray"), Ray } }, 3), MP_WorldPositionOffset);
		Graph.Output(FPin{ Card.Expression, 1 }, MP_CustomizedUVs0);
		Graph.Output(FPin{ Card.Expression, 2 }, MP_CustomizedUVs1);
		Graph.Output(Graph.Append(FPin{ Card.Expression, 3 }, FPin{ Card.Expression, 4 }), MP_CustomizedUVs2);

		// In the pixels the first three channels are what the corners handed on: Place; Veins; Shows and Lift.
		const FPin Shade = FPin{ Graph.TextureParameter(TEXT("Billows"), Billows, Graph.TexCoord(1)).Expression, 1 };
		Graph.Output(Graph.Custom(LightCode, { { TEXT("Shade"), Shade } }, 3), MP_EmissiveColor);
		Graph.Output(Graph.Custom(ThickCode, { { TEXT("Place"), Graph.TexCoord(0) }, { TEXT("Shown"), Graph.TexCoord(2) }, { TEXT("Shade"), Shade } }, 1), MP_Opacity);
		return IronveilMapMaterials::Finish(Material, Graph);
	}
}

bool IronveilDropWakeModel::Build()
{
	using namespace IronveilDropWakeModelDetail;

	UTexture2D* const Billows = LoadObject<UTexture2D>(nullptr, TEXT("/Game/Weapons/Effects/T_Blast.T_Blast"));
	if (!Billows)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Wake: T_Blast is not there; save the weapon effects first."));
		return false;
	}
	UMaterial* const Dust = MakeMaterial(Billows);
	UMaterial* const Shade = MakeShadeMaterial();
	return Dust && Shade && SaveMesh(Dust) && SaveShade(Shade);
}
