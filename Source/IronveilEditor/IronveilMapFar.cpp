#include "IronveilMapFar.h"

#include "Engine/Texture2D.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMapPhotos.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"

namespace IronveilMapFarDetail
{
	using FPin = FIronveilMaterialPin;

	/** How much a finish must cover (square metres) to be kept in each LOD: a wall's or a roof's pattern still shows there, a trim's does not. */
	constexpr double KeptArea[] = { 0.0, 8.0, 40.0 };

	/**
	 * M_BD_Far's colour: the vertices' own, with the weather a wall has at any distance (M_BD_Wall's): darker under its
	 * ledges, damp and splashed at its foot.
	 */
	const TCHAR* const ColorCode = TEXT(R"(
float3 c = pow(max(Base, 0.0001), 2.2);
float outside = D.x < 10000.0 ? 1.0 : 0.0;
c *= 1.0 - 0.24 * saturate(1.0 - D.x / 55.0) * outside;
c *= 1.0 - saturate((52.0 - D.y) / 16.0) * outside * float3(0.2, 0.22, 0.25);
float light = dot(c, float3(0.3, 0.59, 0.11));
float3 earth = lerp(float3(0.15, 0.122, 0.092), float3(0.09, 0.07, 0.05), saturate((light - 0.06) / 0.15));
return lerp(c, earth, saturate((24.0 - D.y) / 12.0) * 0.5 * outside);
)");

	UMaterial* PlainFinish()
	{
		static TWeakObjectPtr<UMaterial> Made;
		if (UMaterial* Material = Made.Get())
		{
			return Material;
		}
		UMaterial* Material = IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_BD_Far"));
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		FIronveilMaterialGraph Graph(*Material);
		const FPin Data = Graph.TexCoord(1);
		const FPin Color = Graph.Custom(ColorCode, { { TEXT("Base"), Graph.Mask(Graph.VertexColor(), true, true, true) }, { TEXT("D"), Data } }, 3);
		Graph.Output(Color, MP_BaseColor);
		// The light a room's walls throw back at each other, as M_BD_Wall has it.
		Graph.Output(Graph.Mul(Graph.Mul(Color, Graph.Custom(TEXT("return D.x < 10000.0 ? 0.0 : 1.0;"), { { TEXT("D"), Data } }, 1)),
			Graph.Color(FLinearColor(0.13f, 0.108f, 0.078f))), MP_EmissiveColor);
		Graph.Output(Graph.Scalar(0.72f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.f), MP_Metallic);
		Made = IronveilMapMaterials::Finish(Material, Graph);
		return Made.Get();
	}

	/** The colour a finish of M_BD_Wall has on average; unset for any other material, which must stay as it is. */
	TOptional<FLinearColor> AverageOf(UMaterialInterface* Finish)
	{
		static TMap<FName, TOptional<FLinearColor>> Known;
		if (!Finish || !Finish->GetBaseMaterial() || Finish->GetBaseMaterial()->GetFName() != FName(TEXT("M_BD_Wall")))
		{
			return {};
		}
		if (const TOptional<FLinearColor>* Before = Known.Find(Finish->GetFName()))
		{
			return *Before;
		}
		TOptional<FLinearColor> Average;
		FLinearColor Tint;
		UTexture* Pattern = nullptr;
		if (Finish->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Tint")), Tint) && Finish->GetTextureParameterValue(FMaterialParameterInfo(TEXT("Finish")), Pattern))
		{
			if (const TOptional<FLinearColor> Mean = IronveilMapPhotos::MeanColor(Cast<UTexture2D>(Pattern)))
			{
				Average = Tint * Mean.GetValue();
			}
		}
		return Known.Add(Finish->GetFName(), Average);
	}

	FVector3f FrontOf(const TArray<FIronveilMeshBuilder::FVertex>& Vertices, const TArray<int32>& Indices, int32 First)
	{
		const FVector3f& A = Vertices[Indices[First]].Position;
		return FVector3f::CrossProduct(Vertices[Indices[First + 2]].Position - A, Vertices[Indices[First + 1]].Position - A);
	}

	/** A section's area (square metres). */
	double AreaOf(const FIronveilMeshBuilder& Mesh, int32 Section)
	{
		const TArray<int32>& Indices = Mesh.GetSectionIndices(Section);
		double Twice = 0.0;
		for (int32 First = 0; First + 2 < Indices.Num(); First += 3)
		{
			Twice += FrontOf(Mesh.GetVertices(), Indices, First).Size();
		}
		return Twice * 0.5 / 10000.0;
	}

	/** Copies a section's triangles into another mesh's Section, each vertex written by Write (which returns its index there). */
	void CopySection(const FIronveilMeshBuilder& From, int32 FromSection, FIronveilMeshBuilder& To, int32 Section, TFunctionRef<int32(const FIronveilMeshBuilder::FVertex&)> Write)
	{
		const TArray<int32>& Indices = From.GetSectionIndices(FromSection);
		TMap<int32, int32> Written;
		auto Place = [&](int32 Index)
		{
			if (const int32* Before = Written.Find(Index))
			{
				return *Before;
			}
			return Written.Add(Index, Write(From.GetVertices()[Index]));
		};
		for (int32 First = 0; First + 2 < Indices.Num(); First += 3)
		{
			const int32 A = Place(Indices[First]);
			const int32 B = Place(Indices[First + 1]);
			const int32 C = Place(Indices[First + 2]);
			To.AddTriangle(Section, A, B, C, FrontOf(From.GetVertices(), Indices, First));
		}
	}

	/** Every section of a mesh in one, its places only: a shadow needs no more. */
	FIronveilMeshBuilder Bare(const FIronveilMeshBuilder& Drawn, int32 Sections)
	{
		FIronveilMeshBuilder Out(1);
		TMap<FIntVector, int32> At;
		for (int32 Section = 0; Section < Sections; ++Section)
		{
			CopySection(Drawn, Section, Out, 0, [&Out, &At](const FIronveilMeshBuilder::FVertex& Vertex)
			{
				// One vertex a place, to a tenth of a millimetre.
				const FIntVector Key(FMath::RoundToInt(Vertex.Position.X * 100.f), FMath::RoundToInt(Vertex.Position.Y * 100.f), FMath::RoundToInt(Vertex.Position.Z * 100.f));
				if (const int32* Before = At.Find(Key))
				{
					return *Before;
				}
				return At.Add(Key, Out.AddVertex(Vertex.Position, FVector3f::UpVector));
			});
		}
		return Out;
	}
}

void IronveilMapFar::Thin(IronveilMapMerge::FDrawn& Drawn)
{
	using namespace IronveilMapFarDetail;
	const int32 Sections = Drawn.Materials.Num();
	UMaterial* const Plain = Sections > 2 ? PlainFinish() : nullptr;
	if (!Plain || Drawn.LODs.Num() != UE_ARRAY_COUNT(KeptArea))
	{
		return;
	}
	TArray<FIronveilMeshBuilder> LODs;
	for (int32 LOD = 0; LOD < Drawn.LODs.Num(); ++LOD)
	{
		const FIronveilMeshBuilder& Was = Drawn.LODs[LOD];
		FIronveilMeshBuilder& Is = LODs.Emplace_GetRef(Sections + 1);
		if (LOD == 0)
		{
			Is.Append(Was, FTransform3f::Identity);
			continue;
		}
		// The finish a small building is mostly made of stays, however little of it there is: its walls keep their streaks.
		int32 Main = 0;
		for (int32 Section = 1; Section < Sections; ++Section)
		{
			Main = AreaOf(Was, Section) > AreaOf(Was, Main) ? Section : Main;
		}
		for (int32 Section = 0; Section < Sections; ++Section)
		{
			const TOptional<FLinearColor> Average = Section != Main && AreaOf(Was, Section) < KeptArea[LOD] ? AverageOf(Drawn.Materials[Section]) : TOptional<FLinearColor>();
			CopySection(Was, Section, Is, Average ? Sections : Section, [&Is, &Average](const FIronveilMeshBuilder::FVertex& Vertex)
			{
				FLinearColor Color = Vertex.Color;
				if (Average)
				{
					// The tone and the openness as M_BD_Wall reads them (IronveilMapWallArt::VertexData).
					const float Tone = FMath::Pow(FMath::Max(Vertex.Color.R, 0.f), 1.f / 2.2f);
					const float Open = FMath::Pow(FMath::Max(Vertex.Color.G, 0.f), 1.f / 2.2f);
					Color = Average.GetValue() * (Tone * FMath::Lerp(0.3f, 1.f, Open));
					Color.A = 1.f;
				}
				const int32 Index = Is.AddVertex(Vertex.Position, Vertex.Normal, Color.GetClamped(), Vertex.UV);
				Is.SetTangent(Index, Vertex.Tangent, Vertex.BinormalSign);
				Is.SetData(Index, Vertex.Data);
				return Index;
			});
		}
	}
	Drawn.LODs = MoveTemp(LODs);
	Drawn.Materials.Add(Plain);
}

UStaticMesh* IronveilMapFar::SaveShadow(const FString& PackageName, const IronveilMapMerge::FDrawn& Drawn)
{
	using namespace IronveilMapFarDetail;
	if (Drawn.LODs.Num() < 3)
	{
		return nullptr;
	}
	const FIronveilMeshBuilder Near = Bare(Drawn.LODs[1], Drawn.Materials.Num());
	const FIronveilMeshBuilder Far = Bare(Drawn.LODs[2], Drawn.Materials.Num());
	return IronveilMeshAssets::SaveStaticMesh(PackageName, { &Near, &Far }, { 1.f, 0.2f }, { UMaterial::GetDefaultMaterial(MD_Surface) }, EIronveilMeshCollision::None);
}
