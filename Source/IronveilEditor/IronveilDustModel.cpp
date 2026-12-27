#include "IronveilDustModel.h"

#include "Drop/IronveilDust.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"

namespace IronveilDustModelDetail
{
	using FPin = FIronveilMaterialPin;
	using EDustData = UIronveilDustPool::EData;

	/** One card of a puff that is 100 cm wide when it has grown to the full. */
	struct FCard
	{
		/** Where it is thrown to: round the middle (a share of the turn), out from it and up (cm). */
		float Round;
		float Out;
		float Up;
		/** Half its width at the end (cm). */
		float Half;
		/** It comes up this share of the puff's life after the first. */
		float Begins;
		/** Which of the sheet's four billows it shows, and how it is turned (radians): never far, or its light comes from below. */
		float Picture;
		float Turn;
	};

	/** Low and wide, the way dust leaves from under a boot: a ring of six and two in the middle, each well over its neighbours. */
	const FCard Cards[] = {
		{ 0.02f, 10.f, 0.f, 30.f, 0.f, 0.f, 0.25f },
		{ 0.16f, 27.f, 0.f, 26.f, 0.02f, 1.f, -0.35f },
		{ 0.30f, 24.f, 0.f, 29.f, 0.f, 2.f, 0.15f },
		{ 0.43f, 29.f, 0.f, 25.f, 0.03f, 3.f, -0.2f },
		{ 0.57f, 26.f, 0.f, 28.f, 0.01f, 1.f, 0.4f },
		{ 0.70f, 28.f, 0.f, 25.f, 0.03f, 0.f, -0.3f },
		{ 0.84f, 25.f, 0.f, 27.f, 0.01f, 3.f, 0.1f },
		{ 0.95f, 6.f, 5.f, 24.f, 0.05f, 2.f, -0.15f },
	};
	/**
	 * A card stands with its middle this much of its half width over the place it is thrown to, and is only this much as high
	 * as it is wide (CardCode has the same numbers): the puff stays under the knees.
	 */
	constexpr float Stands = 0.22f;
	constexpr float Squat = 0.5f;

	/** Channel 0: the card's corner, -1 to 1. 1: Round, Out. 2: Up, Half. 3: Begins, Picture. 4: Turn. */
	bool SaveMesh(UMaterial* Material)
	{
		FIronveilMeshBuilder Mesh(1);
		for (const FCard& Card : Cards)
		{
			float Aside = 0.f;
			float Ahead = 0.f;
			FMath::SinCos(&Aside, &Ahead, Card.Round * UE_TWO_PI);
			// Standing where it ends, so that the box round the mesh is the grown puff's.
			const FVector3f Middle(Ahead * Card.Out, Aside * Card.Out, Card.Up + Card.Half * Stands);
			int32 Corners[4];
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				const FVector2f At(Corner == 0 || Corner == 3 ? -1.f : 1.f, Corner < 2 ? -1.f : 1.f);
				Corners[Corner] = Mesh.AddVertex(Middle + FVector3f(0.f, At.X * Card.Half, At.Y * Card.Half * Squat), FVector3f::UpVector, FLinearColor::White, At);
				Mesh.SetData(Corners[Corner], FVector2f(Card.Round, Card.Out));
				Mesh.SetChannel(2, Corners[Corner], FVector2f(Card.Up, Card.Half));
				Mesh.SetChannel(3, Corners[Corner], FVector2f(Card.Begins, Card.Picture));
				Mesh.SetChannel(4, Corners[Corner], FVector2f(Card.Turn, 0.f));
			}
			Mesh.AddQuad(0, Corners[0], Corners[1], Corners[2], Corners[3], FVector3f(-1.f, 0.f, 0.f));
		}
		return IronveilMeshAssets::SaveStaticMesh(TEXT("/Game/Items/Models/SM_Drop_Dust"), { &Mesh }, { 1.f }, { Material }, EIronveilMeshCollision::None,
			FIronveilMeshCollisionShapes(), -1, /*bFullPrecisionUVs*/ true) != nullptr;
	}

	/**
	 * Where a card's corner is, from the eye. It leaves the middle fast and the air holds it; it grows all the while, and
	 * turns a little. Own is its own share of its life, Lift how high the corner is over the ground (in half widths), Shows
	 * how much of it there is: up within a tenth of a second, whole for a third of its life, then thinner. Nearer than 3 m it
	 * thins out as well: a body runs on out of its dust, and what is left would stand between it and the eye behind it.
	 */
	const TCHAR* const CardCode = TEXT(R"(
Own = saturate((saturate((Clock - Start) / max(Seconds, 0.05)) - Last.x) / (1.0 - Last.x));
float Kept = 1.0 - Own;
float Spread = 1.0 - Kept * Kept * Kept;
float Scale = length(AxisZ);
float3 Up = AxisZ / max(Scale, 0.0001);
float Half = Size.y * Scale * (1.0 - 0.55 * Kept * Kept);
float S, C;
sincos(Way.x * 6.28318, S, C);
float3 Pivot = Ray - Rest;
float3 Middle = (AxisX * C + AxisY * S) * (Way.y * Spread) + AxisZ * (Size.x * Spread) + Up * (Half * 0.22)
	+ Drift * (Seconds * (1.0 - exp(-2.5 * Own)) / 2.5);
sincos(Turn * (1.0 + 0.6 * Own), S, C);
float3 Corner = (ResolvedView.ViewRight * (At.x * C - At.y * S) + ResolvedView.ViewUp * (0.5 * (At.x * S + At.y * C))) * Half;
Lift = dot(Middle + Corner, Up) / max(Half, 0.001);
float3 Seen = Pivot + Middle;
Shows = smoothstep(0.0, 0.18, Own) * (1.0 - smoothstep(0.3, 1.0, Own)) * saturate((dot(Seen, ResolvedView.ViewForward) - 170.0) / 150.0);
return Shows > 0.0 ? Seen + Corner : Seen;)");

	/** M_DropDust: see the header. Unlit, since the billows' light and shade are drawn; its colour is that of dust in the sun. */
	UMaterial* MakeMaterial(UTexture2D* Billows)
	{
		UMaterial* const Material = Billows ? IronveilMapMaterials::New(TEXT("/Game/Items/Sheets"), TEXT("M_DropDust")) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		Material->BlendMode = BLEND_Translucent;
		Material->SetShadingModel(MSM_Unlit);
		Material->TwoSided = true;
		Material->NumCustomizedUVs = 3;
		FIronveilMaterialGraph Graph(*Material);
		auto Data = [&Graph](const TCHAR* Name, EDustData Index, int32 Offset = 0) { return Graph.CustomData(Name, static_cast<int32>(Index) + Offset); };
		auto Three = [&](const TCHAR* X, const TCHAR* Y, const TCHAR* Z, EDustData First) { return Graph.Append(Graph.Append(Data(X, First), Data(Y, First, 1)), Data(Z, First, 2)); };
		auto Axis = [&Graph](float X, float Y, float Z) { return Graph.LocalToWorldVector(Graph.Mask(Graph.Color(FLinearColor(X, Y, Z)), true, true, true)); };

		const FPin At = Graph.TexCoord(0);
		const FPin Ray = Graph.CameraRelativePosition();
		const FPin Last = Graph.TexCoord(3);
		const FPin Card = Graph.Custom(CardCode,
			{ { TEXT("Ray"), Ray }, { TEXT("Rest"), Graph.LocalToWorldVector(Graph.MeshPosition()) }, { TEXT("At"), At }, { TEXT("Way"), Graph.TexCoord(1) }, { TEXT("Size"), Graph.TexCoord(2) },
				{ TEXT("Last"), Last }, { TEXT("Turn"), Graph.Mask(Graph.TexCoord(4), true, false) }, { TEXT("Clock"), Graph.Time() }, { TEXT("Start"), Data(TEXT("Start"), EDustData::Start) },
				{ TEXT("Seconds"), Data(TEXT("Seconds"), EDustData::Seconds) }, { TEXT("Drift"), Three(TEXT("DriftX"), TEXT("DriftY"), TEXT("DriftZ"), EDustData::Drift) },
				{ TEXT("AxisX"), Axis(1.f, 0.f, 0.f) }, { TEXT("AxisY"), Axis(0.f, 1.f, 0.f) }, { TEXT("AxisZ"), Axis(0.f, 0.f, 1.f) } },
			3, { { TEXT("Own"), 1 }, { TEXT("Lift"), 1 }, { TEXT("Shows"), 1 } });
		Graph.Output(Graph.Custom(TEXT("return Card - Ray;"), { { TEXT("Card"), Card }, { TEXT("Ray"), Ray } }, 3), MP_WorldPositionOffset);
		Graph.Output(At, MP_CustomizedUVs0);
		Graph.Output(Graph.Append(FPin{ Card.Expression, 1 }, FPin{ Card.Expression, 2 }), MP_CustomizedUVs1);
		Graph.Output(Graph.Append(FPin{ Card.Expression, 3 }, Graph.Mask(Last, false, true)), MP_CustomizedUVs2);

		// In the pixels the first three channels are what the corners handed on: the place on the card; Own and Lift; Shows and the picture.
		const FPin Life = Graph.TexCoord(1);
		const FPin Shown = Graph.TexCoord(2);
		// Only the inside of a billow: drawn for the smoke of a blast, its own edge is a heap of hard balls.
		const FPin Billow = Graph.TextureParameter(TEXT("Billows"), Billows, Graph.Custom(TEXT("return float2(floor(Shown.y + 0.5) + 0.5 + At.x * 0.31, 0.5 - At.y * 0.31) * float2(0.25, 0.5);"),
			{ { TEXT("Shown"), Shown }, { TEXT("At"), At } }, 2));
		const FPin Shade = FPin{ Billow.Expression, 1 };
		// Lit through and through, dust this thin has hardly a dark side.
		Graph.Output(Graph.Custom(TEXT("return Tint * (0.88 + 0.26 * Shade);"), { { TEXT("Tint"), Three(TEXT("Red"), TEXT("Green"), TEXT("Blue"), EDustData::Color) }, { TEXT("Shade"), Shade } }, 3), MP_EmissiveColor);
		// A haze: thickest in the middle of a card and less all the way out to its edge, thinner in the billow's creases, it meets
		// the ground without a line. Two or three cards lie over one another: each hides less than the puff is asked to.
		Graph.Output(Graph.Custom(TEXT(R"(
float Soft = 1.0 - smoothstep(0.1, 1.0, length(At));
float Worn = smoothstep(0.12 + 0.25 * Life.x, 0.88, Soft * (0.55 + 0.75 * Shade));
return Worn * smoothstep(-0.05, 0.3, Life.y) * Shown.x * (1.0 - pow(1.0 - min(Thickness, 0.95), 0.6));)"),
			{ { TEXT("At"), At }, { TEXT("Life"), Life }, { TEXT("Shown"), Shown }, { TEXT("Shade"), Shade }, { TEXT("Thickness"), Data(TEXT("Thickness"), EDustData::Thickness) } }, 1), MP_Opacity);
		return IronveilMapMaterials::Finish(Material, Graph);
	}
}

bool IronveilDustModel::Build()
{
	using namespace IronveilDustModelDetail;

	UTexture2D* const Billows = LoadObject<UTexture2D>(nullptr, TEXT("/Game/Weapons/Effects/T_Blast.T_Blast"));
	if (!Billows)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Dust: T_Blast is not there; save the weapon effects first."));
		return false;
	}
	UMaterial* const Dust = MakeMaterial(Billows);
	const bool bSaved = Dust && SaveMesh(Dust);
	UE_LOG(LogIronveilContent, Display, TEXT("Dust: %s, %d cards."), bSaved ? TEXT("saved") : TEXT("not saved"), static_cast<int32>(UE_ARRAY_COUNT(Cards)));
	return bSaved;
}
