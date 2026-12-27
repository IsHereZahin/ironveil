#include "IronveilDropLamps.h"

#include "Drop/IronveilDropWorks.h"
#include "Engine/StaticMesh.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"

namespace IronveilDropLampsDetail
{
	using FPin = FIronveilMaterialPin;

	/** What a lamp is switched by: the custom data of the same number, or nothing. */
	constexpr float Landing = IronveilDropData::LampsLanding;
	constexpr float Taxi = IronveilDropData::LampsTaxi;
	constexpr float Beacon = IronveilDropData::LampsBeacon;
	constexpr float AlwaysLit = 3.f;

	struct FLamp
	{
		/** In the aircraft's space (cm; Tools/DropAirframe.py), and the way it shines. */
		FVector3f Where;
		FVector3f Way;
		FLinearColor Tint;
		float SwitchedBy;
		/** Half its glow's width: near by (cm), and the share of the distance that comes on top of it. */
		float Near;
		float Far;
		float Shine;
		/** Between the lamp's way and the way to the eye: the cosine from which there is nothing to see of it, and all of it. */
		float Edge;
		float Full;
	};

	/** Warm, as the hall's own lamps are. */
	const FLinearColor White(1.f, 0.87f, 0.66f);
	const FLinearColor Red(1.f, 0.10f, 0.05f);
	const FLinearColor Green(0.10f, 1.f, 0.42f);

	const FLamp Lamps[] = {
		// The big ones in the noses of the wheel fairings, and a pair on the open doors beside the nose leg that looks at the ground before it.
		{ { 280.f, -192.f, -108.f }, { 1.f, -0.03f, -0.03f }, White, Landing, 38.f, 0.0075f, 1.f, 0.25f, 0.98f },
		{ { 280.f, 192.f, -108.f }, { 1.f, 0.03f, -0.03f }, White, Landing, 38.f, 0.0075f, 1.f, 0.25f, 0.98f },
		{ { 861.f, -54.f, -177.f }, { 1.f, -0.05f, -0.1f }, White, Taxi, 26.f, 0.0052f, 0.8f, 0.25f, 0.98f },
		{ { 861.f, 54.f, -177.f }, { 1.f, 0.05f, -0.1f }, White, Taxi, 26.f, 0.0052f, 0.8f, 0.25f, 0.98f },
		// On its back and under its belly, so that one of them is seen from everywhere.
		{ { -330.f, 0.f, 186.f }, { 0.f, 0.f, 1.f }, Red, Beacon, 44.f, 0.0060f, 1.f, -0.2f, 0.05f },
		{ { -300.f, 0.f, -172.f }, { 0.f, 0.f, -1.f }, Red, Beacon, 44.f, 0.0060f, 1.f, -0.2f, 0.05f },
		// Red left, green right, white behind: which way it flies.
		{ { 170.f, -1422.f, 114.f }, { 0.57f, -0.82f, 0.f }, Red, AlwaysLit, 17.f, 0.0030f, 0.45f, 0.35f, 0.6f },
		{ { 170.f, 1422.f, 114.f }, { 0.57f, 0.82f, 0.f }, Green, AlwaysLit, 17.f, 0.0030f, 0.45f, 0.35f, 0.6f },
		{ { -1178.f, 0.f, 112.f }, { -1.f, 0.f, 0.f }, White, AlwaysLit, 17.f, 0.0028f, 0.6f, 0.35f, 0.6f },
	};

	/** Channel 0: the card's corner, -1 to 1. 1: Near, Far. 2: SwitchedBy, Shine. 3: Edge, Full. The normal is the lamp's way. */
	bool SaveMesh(UMaterial* Material)
	{
		FIronveilMeshBuilder Mesh(1);
		for (const FLamp& Lamp : Lamps)
		{
			int32 Corners[4];
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				const FVector2f At(Corner == 0 || Corner == 3 ? -1.f : 1.f, Corner < 2 ? -1.f : 1.f);
				Corners[Corner] = Mesh.AddVertex(Lamp.Where + FVector3f(0.f, At.X, At.Y) * Lamp.Near, Lamp.Way.GetSafeNormal(), Lamp.Tint, At);
				Mesh.SetData(Corners[Corner], FVector2f(Lamp.Near, Lamp.Far));
				Mesh.SetChannel(2, Corners[Corner], FVector2f(Lamp.SwitchedBy, Lamp.Shine));
				Mesh.SetChannel(3, Corners[Corner], FVector2f(Lamp.Edge, Lamp.Full));
			}
			Mesh.AddQuad(0, Corners[0], Corners[1], Corners[2], Corners[3], FVector3f(1.f, 0.f, 0.f));
		}
		return IronveilMeshAssets::SaveStaticMesh(TEXT("/Game/Items/Models/SM_Drop_Lamps"), { &Mesh }, { 1.f }, { Material }, EIronveilMeshCollision::None,
			FIronveilMeshCollisionShapes(), -1, /*bFullPrecisionUVs*/ true, /*ShadowLODs*/ 0) != nullptr;
	}

	/**
	 * Where a card's corner is, from the eye. Shows is how much of the lamp there is to see: switched on, looking this way,
	 * and softer close by. The card stands nearer to the eye than the lamp, or the aircraft's own nose would cut its glow. A
	 * long lens brings it nearer, but not as much as the aircraft: it is a glow, and must not fill the picture.
	 */
	const TCHAR* const CardCode = TEXT(R"(
float3 Lamp = Ray - Rest;
float Away = max(length(Lamp), 1.0);
float3 Sight = Lamp / Away;
float On = SwitchedBy.x < 0.5 ? Landing : SwitchedBy.x < 1.5 ? Taxi : SwitchedBy.x < 2.5 ? Beacon : 1.0;
Shows = On * SwitchedBy.y * smoothstep(Turned.x, Turned.y, dot(normalize(Way), -Sight)) * lerp(0.5, 1.0, saturate(Away / 8000.0));
Shows *= saturate(dot(Lamp, ResolvedView.ViewForward) / 200.0 - 0.5);
float Lens = sqrt(1.19 / ResolvedView.ViewToClip[0][0]);
float Half = Size.x + Size.y * Lens * Away;
float3 Middle = Lamp - Sight * min(0.02 * Away + Size.x * 0.5, 1400.0);
return Shows > 0.004 ? Middle + (ResolvedView.ViewRight * At.x + ResolvedView.ViewUp * At.y) * Half : Middle;)");

	/** M_DropLamps: light laid over whatever is behind it. Haze does not dim it: it is made to be seen from far. */
	UMaterial* MakeMaterial()
	{
		UMaterial* const Material = IronveilMapMaterials::New(TEXT("/Game/Items/Sheets"), TEXT("M_DropLamps"));
		if (!Material)
		{
			return nullptr;
		}
		Material->BlendMode = BLEND_Additive;
		Material->SetShadingModel(MSM_Unlit);
		Material->TwoSided = true;
		Material->bUseTranslucencyVertexFog = false;
		Material->NumCustomizedUVs = 2;
		FIronveilMaterialGraph Graph(*Material);
		const FPin At = Graph.TexCoord(0);
		const FPin Ray = Graph.CameraRelativePosition();
		const FPin Size = Graph.TexCoord(1);
		// From the lamp to the corner as the mesh has it: across the aircraft and up.
		const FPin Rest = Graph.LocalToWorldVector(Graph.Custom(TEXT("return float3(0.0, At * Size.x);"), { { TEXT("At"), At }, { TEXT("Size"), Size } }, 3));
		const FPin Card = Graph.Custom(CardCode,
			{ { TEXT("Ray"), Ray }, { TEXT("Rest"), Rest }, { TEXT("At"), At }, { TEXT("Size"), Size }, { TEXT("SwitchedBy"), Graph.TexCoord(2) }, { TEXT("Turned"), Graph.TexCoord(3) },
				{ TEXT("Way"), Graph.VertexNormal() }, { TEXT("Landing"), Graph.CustomData(TEXT("Landing"), IronveilDropData::LampsLanding) },
				{ TEXT("Taxi"), Graph.CustomData(TEXT("Taxi"), IronveilDropData::LampsTaxi) }, { TEXT("Beacon"), Graph.CustomData(TEXT("Beacon"), IronveilDropData::LampsBeacon) } },
			3, { { TEXT("Shows"), 1 } });
		Graph.Output(Graph.Custom(TEXT("return Card - Ray;"), { { TEXT("Card"), Card }, { TEXT("Ray"), Ray } }, 3), MP_WorldPositionOffset);
		Graph.Output(At, MP_CustomizedUVs0);
		Graph.Output(Graph.Append(FPin{ Card.Expression, 1 }, FPin{ Card.Expression, 1 }), MP_CustomizedUVs1);

		// In the pixels the second channel is what the corners handed on: Shows. A hot middle, a small glow round it and a wide faint one.
		Graph.Output(Graph.Custom(TEXT(R"(
float3 Tint = pow(Paint, 2.2);
float Soft = saturate(1.0 - dot(At, At));
float Glow = Soft * Soft * Soft;
float Hot = pow(Soft, 90.0);
return (Tint * (0.22 * Soft * Glow + 0.9 * pow(Soft, 12.0)) + lerp(Tint, float3(1.0, 1.0, 1.0), 0.12) * 8.0 * Hot) * Shown.x;)"),
			{ { TEXT("At"), At }, { TEXT("Shown"), Graph.TexCoord(1) }, { TEXT("Paint"), Graph.Mask(Graph.VertexColor(), true, true, true) } }, 3), MP_EmissiveColor);
		return IronveilMapMaterials::Finish(Material, Graph);
	}
}

bool IronveilDropLamps::Build()
{
	using namespace IronveilDropLampsDetail;

	UMaterial* const Glow = MakeMaterial();
	return Glow && SaveMesh(Glow);
}
