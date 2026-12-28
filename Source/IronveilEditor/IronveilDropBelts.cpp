#include "IronveilDropBelts.h"

#include "Drop/IronveilDeparture.h"
#include "Drop/IronveilDropWorks.h"
#include "Engine/StaticMesh.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"

namespace IronveilDropBeltsDetail
{
	using FPin = FIronveilMaterialPin;

	/** A place of the belt round its sitter (cm): out to the side, ahead into the hold and up, from the floor under the middle of the seat's front edge; and the way the webbing faces there. */
	struct FLapPoint
	{
		FVector3f At;
		FVector3f Faces;
	};

	/**
	 * Half of its way, from the buckle to the seat: in the crease between the belly and the thighs, over the body's own belt,
	 * round the hip, steeply down beside it and behind it through the cushion, where the hold's canvas has a plate for it
	 * (Tools/DropHoldPaint.py, paint_pan). Laid on the player's own body with its pack, which moves by about a centimetre
	 * there in all four ways of sitting (IronveilSitting), the one bent forward aside: its belly covers the middle. No wider
	 * than the hips: with the ends farther out or farther back, the lens along the bench sees one belt run on into the next.
	 */
	const FLapPoint HalfLap[] = {
		{ { 0.f, 2.2f, 65.2f }, { 0.f, 0.68f, 0.73f } }, { { 4.6f, 1.2f, 66.2f }, { 0.f, 0.45f, 0.89f } }, { { 9.2f, -0.8f, 66.9f }, { 0.05f, 0.30f, 0.95f } },
		{ { 13.7f, -4.f, 66.7f }, { 0.30f, 0.28f, 0.91f } }, { { 17.5f, -8.6f, 64.f }, { 0.68f, 0.30f, 0.67f } }, { { 19.4f, -12.8f, 59.5f }, { 0.93f, 0.16f, 0.33f } },
		{ { 19.4f, -17.4f, 53.8f }, { 0.98f, 0.12f, 0.12f } }, { { 18.2f, -22.6f, 48.9f }, { 0.95f, 0.05f, 0.30f } }, { { 16.f, -31.f, 42.5f }, { 0.80f, 0.05f, 0.60f } } };
	/** The two halves meet under the buckle. */
	constexpr int32 LapMiddle = UE_ARRAY_COUNT(HalfLap) - 1;
	constexpr int32 LapCount = 2 * LapMiddle + 1;

	/** Half the webbing's width, and half the buckle's plate: along the belt, across it, and what its slanted edges take of both. */
	constexpr float HalfWeb = 2.2f;
	const FVector2f HalfPlate(2.8f, 2.5f);
	constexpr float PlateEdge = 0.5f;
	/** It lies on the webbing, this thick. */
	constexpr float PlateThick = 1.f;

	/** Undone, a half is all in one spot, inside the seat's cushion beside the hip: there is nothing to draw of it. As HalfLap. */
	const FVector3f Undone(22.f, -20.f, 44.f);
	/** On the way across its end goes this far round the lap, not through it (cm). */
	constexpr float GoesRound = 15.f;

	/** The hold's light at a lap, as Tools/DropHold.py works it out (light): from its lamps, beside the lap and on it, and more under a lamp; from the day past the ramp; from the windows. */
	const FVector2f LampsOnLap(0.26f, 0.51f);
	constexpr float UnderLamp = 1.36f;
	constexpr int32 LampEveryRows = 3;
	constexpr float DayAtLastRow = 0.10f;
	constexpr float DayFallsPerRow = 0.78f;
	constexpr float WindowsOnLap = 0.06f;

	/** What a corner of the mesh is, in the seat's space: X ahead, Y to the right, Z up. */
	struct FBeltCorner
	{
		FVector3f Position;
		FVector3f Normal;
		FVector2f Look;
		/** Which half it goes with: 1 the left, -1 the right. */
		float Side;
	};

	/** Along the belt from the sitter's right to the left, in the seat's space. */
	FBeltCorner OnLap(int32 Index)
	{
		const FLapPoint& Point = HalfLap[FMath::Abs(Index - LapMiddle)];
		const float Side = Index < LapMiddle ? -1.f : 1.f;
		auto InSeat = [Side](const FVector3f& Way) { return FVector3f(Way.Y, -Way.X * Side, Way.Z); };
		return { InSeat(Point.At), InSeat(Point.Faces).GetSafeNormal(), FVector2f(0.f, 0.f), Side };
	}

	/** As the hold's corners have it: red the lamps, green the day past the ramp, blue the windows', each at half its strength. */
	FLinearColor GetLight(int32 Row, const FBeltCorner& Corner)
	{
		// Down beside the hip and behind it little of them comes.
		const float OnTop = FMath::SmoothStep(0.f, 0.8f, Corner.Normal.Z) * FMath::SmoothStep(46.f, 62.f, Corner.Position.Z);
		const float Lamps = FMath::Lerp(LampsOnLap.X, LampsOnLap.Y, OnTop) * (Row % LampEveryRows == 1 ? UnderLamp : 1.f);
		const float Day = DayAtLastRow * FMath::Pow(DayFallsPerRow, static_cast<float>(IronveilDeparture::SeatCount / 2 - 1 - Row));
		return FLinearColor(Lamps, Day, WindowsOnLap) * 0.5f;
	}

	/** Channel 0: how it looks (WebCode). 1: its seat, how far round it goes. 2, 3: the way to where it lies undone; which way the seat looks across the hold. */
	int32 AddBeltCorner(FIronveilMeshBuilder& Mesh, int32 Seat, const FBeltCorner& Corner)
	{
		const FTransform3f Place(IronveilDeparture::SeatInAircraft(Seat));
		const FVector3f Rest(Undone.Y, -Undone.X * Corner.Side, Undone.Z);
		const FVector3f Way = Place.TransformVectorNoScale(Rest - Corner.Position);
		const float Off = FMath::Min(FMath::Abs(Corner.Position.Y) / Undone.X, 1.f);
		const int32 Vertex = Mesh.AddVertex(Place.TransformPosition(Corner.Position), Place.TransformVectorNoScale(Corner.Normal), GetLight(Seat / 2, Corner), Corner.Look);
		Mesh.SetData(Vertex, FVector2f(Seat, GoesRound * (1.f - Off * Off)));
		Mesh.SetChannel(2, Vertex, FVector2f(Way.X, Way.Y));
		Mesh.SetChannel(3, Vertex, FVector2f(Way.Z, Place.TransformVectorNoScale(FVector3f::ForwardVector).Y));
		return Vertex;
	}

	/** Look: how far along the webbing (cm), and across it, -1 to 1. */
	void AddWebbing(FIronveilMeshBuilder& Mesh, int32 Seat)
	{
		float Along = 0.f;
		int32 Last[2] = {};
		for (int32 Index = 0; Index < LapCount; ++Index)
		{
			const FBeltCorner Here = OnLap(Index);
			const FVector3f Runs = OnLap(FMath::Min(Index + 1, LapCount - 1)).Position - OnLap(FMath::Max(Index - 1, 0)).Position;
			const FVector3f Across = FVector3f::CrossProduct(Here.Normal, Runs).GetSafeNormal() * HalfWeb;
			Along += Index > 0 ? FVector3f::Distance(Here.Position, OnLap(Index - 1).Position) : 0.f;
			auto AddRow = [&](float Side, int32 (&Row)[2])
			{
				for (const int32 Rim : { 0, 1 })
				{
					const float Off = Rim * 2.f - 1.f;
					Row[Rim] = AddBeltCorner(Mesh, Seat, { Here.Position + Across * Off, Here.Normal, FVector2f(Along, Off), Side });
				}
			};
			int32 Next[2];
			AddRow(Index <= LapMiddle ? -1.f : 1.f, Next);
			if (Index > 0)
			{
				Mesh.AddQuad(0, Last[0], Last[1], Next[1], Next[0], FVector3f(IronveilDeparture::SeatInAircraft(Seat).TransformVectorNoScale(FVector(Here.Normal))));
			}
			Last[0] = Next[0];
			Last[1] = Next[1];
			if (Index == LapMiddle)
			{
				AddRow(1.f, Last);
			}
		}
	}

	/** Look: below 0, the plate's own square, -3 to -1 along the belt and -1 to 1 across it. It comes with the left half. */
	void AddPlate(FIronveilMeshBuilder& Mesh, int32 Seat)
	{
		const FBeltCorner Middle = OnLap(LapMiddle);
		const FVector3f Left(0.f, -1.f, 0.f);
		const FVector3f Across = FVector3f::CrossProduct(Middle.Normal, Left);
		int32 Foot[4];
		int32 Face[4];
		for (int32 Corner = 0; Corner < 4; ++Corner)
		{
			const FVector2f At(Corner == 0 || Corner == 3 ? -1.f : 1.f, Corner < 2 ? -1.f : 1.f);
			auto AddCorner = [&](const FVector2f& Half, float High, float Look)
			{
				const FVector3f Off = Left * (At.X * Half.X) + Across * (At.Y * Half.Y);
				const FVector3f Out = (Middle.Normal * 2.f + Off.GetSafeNormal()).GetSafeNormal();
				return AddBeltCorner(Mesh, Seat, { Middle.Position + Off + Middle.Normal * High, Out, FVector2f(At.X * Look - 2.f, At.Y * Look), 1.f });
			};
			Foot[Corner] = AddCorner(HalfPlate, 0.1f, 1.f);
			Face[Corner] = AddCorner(HalfPlate - PlateEdge, PlateThick, 0.8f);
		}
		const FVector3f Out(IronveilDeparture::SeatInAircraft(Seat).TransformVectorNoScale(FVector(Middle.Normal)));
		Mesh.AddQuad(0, Face[0], Face[1], Face[2], Face[3], Out);
		for (int32 Corner = 0; Corner < 4; ++Corner)
		{
			const int32 Next = (Corner + 1) % 4;
			Mesh.AddQuad(0, Foot[Corner], Foot[Next], Face[Next], Face[Corner], Out);
		}
	}

	bool SaveMesh(UMaterial* Material)
	{
		FIronveilMeshBuilder Mesh(1);
		for (int32 Seat = 0; Seat < IronveilDeparture::SeatCount; ++Seat)
		{
			AddWebbing(Mesh, Seat);
			AddPlate(Mesh, Seat);
		}
		return IronveilMeshAssets::SaveStaticMesh(TEXT("/Game/Items/Models/SM_Drop_Belts"), { &Mesh }, { 1.f }, { Material }, EIronveilMeshCollision::None,
			FIronveilMeshCollisionShapes(), -1, /*bFullPrecisionUVs*/ true, /*ShadowLODs*/ 0) != nullptr;
	}

	/** From where a corner lies on the lap to where it is now, in the aircraft's space: on the way it is farther ahead and up, over the thigh. */
	const TCHAR* const WayCode = TEXT(R"(
float3 Way = float3(Undone.xy, Side.x);
float3 Round = float3(0.0, 0.81 * Side.y, 0.59) * Seat.y;
return Way * (1.0 - Across) + Round * 4.0 * Across * (1.0 - Across);)");

	/** Olive grey webbing with two woven lines and a darker hem, as the hold's own belts have it, but darker, since far more of the lamps' light falls on a lap; and a buckle of dull steel, its edge a little brighter. */
	const TCHAR* const WebCode = TEXT(R"(
float Off = abs(At.y);
float3 Web = float3(0.074, 0.072, 0.048) * (1.0 - 0.5 * smoothstep(0.84, 1.0, Off));
Web *= 1.0 - 0.28 * (smoothstep(0.42, 0.48, Off) - smoothstep(0.62, 0.68, Off));
Web *= 1.0 - 0.16 * saturate(1.0 - 3.0 * fwidth(At.x)) * step(0.5, frac(At.x * 1.7));
float2 Plate = abs(float2(At.x + 2.0, At.y));
float Rim = max(Plate.x, Plate.y);
float Slot = (1.0 - smoothstep(0.42, 0.48, Plate.x)) * (1.0 - smoothstep(0.26, 0.34, Plate.y));
float3 Steel = float3(0.066, 0.070, 0.075) * lerp(1.0, 1.6, smoothstep(0.78, 0.84, Rim)) * (1.0 - 0.6 * Slot);
float3 Falls = pow(Paint, 2.2) * 2.0;
return (At.x < 0.0 ? Steel : Web) * (Falls.x * float3(1.0, 0.94, 0.84) + (Falls.y * Open + Falls.z) * float3(0.94, 1.0, 1.08));)");

	UMaterial* MakeMaterial()
	{
		UMaterial* const Material = IronveilMapMaterials::New(TEXT("/Game/Items/Sheets"), TEXT("M_DropBelts"));
		if (!Material)
		{
			return nullptr;
		}
		Material->SetShadingModel(MSM_Unlit);
		FIronveilMaterialGraph Graph(*Material);

		// Of all the seats' numbers, the one of the belt's own.
		const FPin Seat = Graph.TexCoord(1);
		const FPin Which = Graph.Mask(Seat, true, false);
		FPin Across;
		for (int32 Index = 0; Index < IronveilDeparture::SeatCount; ++Index)
		{
			const FPin Own = Graph.CustomData(*FString::Printf(TEXT("Belt%d"), Index), IronveilDropData::Belts + Index);
			Across = Index == 0 ? Own : Graph.Lerp(Across, Own, Graph.Step(Graph.Scalar(Index - 0.5f), Which));
		}
		const FPin Way = Graph.Custom(WayCode, { { TEXT("Seat"), Seat }, { TEXT("Undone"), Graph.TexCoord(2) }, { TEXT("Side"), Graph.TexCoord(3) }, { TEXT("Across"), Across } }, 3);
		Graph.Output(Graph.LocalToWorldVector(Way), MP_WorldPositionOffset);
		Graph.Output(Graph.Custom(WebCode, { { TEXT("At"), Graph.TexCoord(0) }, { TEXT("Paint"), Graph.Mask(Graph.VertexColor(), true, true, true) },
			{ TEXT("Open"), Graph.CustomData(TEXT("Open"), IronveilDropData::BeltsOpen) } }, 3), MP_EmissiveColor);
		return IronveilMapMaterials::Finish(Material, Graph);
	}
}

bool IronveilDropBelts::Build()
{
	using namespace IronveilDropBeltsDetail;

	UMaterial* const Webbing = MakeMaterial();
	return Webbing && SaveMesh(Webbing);
}
