#include "IronveilMapFittings.h"

#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMapWallArt.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"

// Helpers in a named namespace: the editor module builds in unity mode, where the map's other files keep helpers of
// the same names.
namespace IronveilMapFittingsDetail
{
	using namespace IronveilMapFittings;

	constexpr int32 StockKinds = 3;
	UStaticMesh* StockMeshes[StockKinds] = {};
	constexpr int32 GoodsKinds = IronveilMapFittings::CoolerGoods + 1;
	UStaticMesh* GoodsMeshes[GoodsKinds] = {};

	/** A box on a face: X along it, Off out from it to the box's middle, Z up; its size along, out and up. */
	void OnFace(FIronveilMapKit& Kit, const FFace& Face, EMapSurface Look, float X, float Off, float Z, float SizeX, float SizeOut, float SizeZ, float Tilt = 0.f)
	{
		Kit.Box(Face.In, Look, FVector(X, Face.FaceY + Face.Outward * Off, Z), FVector(SizeX, SizeOut, SizeZ), FQuat(FVector::ForwardVector, Face.Outward * FMath::DegreesToRadians(Tilt)),
			EMapCollision::None, EMapCull::Prop);
	}

	/** A round bar between two points on a face, each (X, off the face, Z). */
	void Bar(FIronveilMapKit& Kit, const FFace& Face, EMapSurface Look, const FVector& A, const FVector& B, float Diameter)
	{
		const FVector From(A.X, Face.FaceY + Face.Outward * A.Y, A.Z);
		const FVector To(B.X, Face.FaceY + Face.Outward * B.Y, B.Z);
		const FVector Along = To - From;
		if (Along.IsNearlyZero())
		{
			return;
		}
		Kit.Cylinder(Look, Face.In.World((From + To) * 0.5), Diameter, static_cast<float>(Along.Size()), Face.In.Rotation(FQuat::FindBetweenNormals(FVector::UpVector, Along.GetSafeNormal())),
			EMapCollision::None, EMapCull::Prop);
	}

	/** Finds room for something Half to either side and from Z0 to Z1, nearest to Want; takes it. */
	bool Take(FFace& Face, float Want, float Half, float Z0, float Z1, float& OutX)
	{
		for (float Step = 0.f; Step < Face.Max - Face.Min; Step += 10.f)
		{
			for (const float Side : { -1.f, 1.f })
			{
				const float X = Want + Side * Step;
				const FBox2D Spot(FVector2D(X - Half, Z0), FVector2D(X + Half, Z1));
				if (X - Half < Face.Min + 18.f || X + Half > Face.Max - 18.f || Face.Taken.ContainsByPredicate([&Spot](const FBox2D& Other) { return Other.Intersect(Spot); }))
				{
					continue;
				}
				Face.Taken.Add(Spot.ExpandBy(5.0));
				OutX = X;
				return true;
			}
		}
		return false;
	}

	float At(const FFace& Face, float Share)
	{
		return FMath::Lerp(Face.Min, Face.Max, Share);
	}

	void JunctionBox(FIronveilMapKit& Kit, const FFace& Face, float X, float Z)
	{
		OnFace(Kit, Face, EMapSurface::Galvanised, X, 3.f, Z, 12.f, 6.f, 12.f);
		OnFace(Kit, Face, EMapSurface::Metal, X, 6.4f, Z, 10.f, 0.8f, 10.f);
	}

	/** An air brick low in the wall: a clay face with rows of dark slots. */
	void AirBrick(FIronveilMapKit& Kit, const FFace& Face, float X, float Z)
	{
		OnFace(Kit, Face, EMapSurface::BrickOld, X, 0.6f, Z, 23.f, 1.2f, 15.f);
		for (int32 Row = 0; Row < 3; ++Row)
		{
			OnFace(Kit, Face, EMapSurface::PaintBlack, X, 1.0f, Z - 4.5f + Row * 4.5f, 18.f, 0.6f, 1.8f);
		}
	}

	/** A soil pipe up the wall, its collars, and the branch out of the wall that runs into it. */
	void SoilPipe(FIronveilMapKit& Kit, const FFace& Face, float X)
	{
		const EMapSurface Look = EMapSurface::PaintBlack;
		const float Top = Face.Eaves - 20.f;
		Bar(Kit, Face, Look, FVector(X, 8.f, Face.Foot - 10.f), FVector(X, 8.f, Top), 10.f);
		for (float Z = Face.Foot + 12.f; Z < Top; Z += 105.f)
		{
			Bar(Kit, Face, Look, FVector(X, 8.f, Z), FVector(X, 8.f, Z + 9.f), 12.4f);
			OnFace(Kit, Face, Look, X, 2.f, Z + 4.5f, 17.f, 4.f, 3.f);
		}
		Bar(Kit, Face, Look, FVector(X + 34.f, -2.f, 152.f), FVector(X + 34.f, 8.f, 152.f), 9.f);
		Bar(Kit, Face, Look, FVector(X + 34.f, 8.f, 154.f), FVector(X, 8.f, 132.f), 9.f);
		OnFace(Kit, Face, EMapSurface::RenderGrey, X + 34.f, 0.5f, 152.f, 16.f, 1.f, 16.f);
	}

	/** A sink's waste out of the wall, down into a gully with its kerb and grate. */
	void Waste(FIronveilMapKit& Kit, const FFace& Face, float X)
	{
		Bar(Kit, Face, EMapSurface::PaintWhite, FVector(X, -2.f, 62.f), FVector(X, 6.f, 62.f), 4.4f);
		Bar(Kit, Face, EMapSurface::PaintWhite, FVector(X, 6.f, 64.f), FVector(X, 6.f, Face.Foot + 8.f), 4.4f);
		Bar(Kit, Face, EMapSurface::PaintWhite, FVector(X, 6.f, 58.f), FVector(X, 6.f, 65.f), 5.8f);
		OnFace(Kit, Face, EMapSurface::PaintWhite, X, 2.f, 20.f, 8.f, 4.f, 2.f);
		const float Kerb = Face.Foot + 5.f;
		for (const float Side : { -1.f, 1.f })
		{
			OnFace(Kit, Face, EMapSurface::RenderGrey, X + Side * 19.f, 18.f, Kerb, 6.f, 36.f, 14.f);
		}
		OnFace(Kit, Face, EMapSurface::RenderGrey, X, 34.f, Kerb, 32.f, 6.f, 14.f);
		OnFace(Kit, Face, EMapSurface::PaintBlack, X, 16.f, Kerb - 5.f, 32.f, 30.f, 6.f);
		for (int32 Slot = 0; Slot < 5; ++Slot)
		{
			OnFace(Kit, Face, EMapSurface::RustDark, X - 12.f + Slot * 6.f, 16.f, Kerb - 1.f, 2.4f, 30.f, 2.f);
		}
	}

	void Flue(FIronveilMapKit& Kit, const FFace& Face, float X, float Z)
	{
		OnFace(Kit, Face, EMapSurface::Metal, X, 0.6f, Z, 24.f, 1.2f, 24.f);
		Bar(Kit, Face, EMapSurface::Galvanised, FVector(X, 0.f, Z), FVector(X, 15.f, Z), 11.f);
		Bar(Kit, Face, EMapSurface::Metal, FVector(X, 15.f, Z), FVector(X, 17.f, Z), 15.f);
		Bar(Kit, Face, EMapSurface::PaintBlack, FVector(X, 17.f, Z), FVector(X, 17.4f, Z), 8.f);
	}

	/** A letter plate's box and a number plate beside a front door, a bell push on its wire. */
	void DoorThings(FIronveilMapKit& Kit, const FFace& Face, float X)
	{
		OnFace(Kit, Face, EMapSurface::PaintGreen, X, 5.f, 128.f, 28.f, 10.f, 36.f);
		OnFace(Kit, Face, EMapSurface::PaintGreen, X, 6.5f, 147.5f, 31.f, 14.f, 2.f, -10.f);
		OnFace(Kit, Face, EMapSurface::PaintBlack, X, 10.2f, 138.f, 20.f, 0.6f, 3.f);
		OnFace(Kit, Face, EMapSurface::Metal, X, 10.4f, 134.5f, 23.f, 0.8f, 2.f);
		OnFace(Kit, Face, EMapSurface::PaintBlue, X, 0.7f, 168.f, 15.f, 1.4f, 11.f);
		OnFace(Kit, Face, EMapSurface::PaintWhite, X, 1.6f, 168.f, 11.f, 0.4f, 7.f);
	}

	void FloodLight(FIronveilMapKit& Kit, const FFace& Face, float X, float Z)
	{
		OnFace(Kit, Face, EMapSurface::Galvanised, X, 1.5f, Z, 14.f, 3.f, 18.f);
		Bar(Kit, Face, EMapSurface::Galvanised, FVector(X, 2.f, Z), FVector(X, 42.f, Z + 14.f), 4.f);
		OnFace(Kit, Face, EMapSurface::PaintBlack, X, 48.f, Z + 8.f, 34.f, 10.f, 24.f, -40.f);
		OnFace(Kit, Face, EMapSurface::PaintWhite, X, 52.2f, Z + 4.4f, 28.f, 1.2f, 18.f, -40.f);
		for (int32 Fin = 0; Fin < 4; ++Fin)
		{
			OnFace(Kit, Face, EMapSurface::PaintBlack, X - 12.f + Fin * 8.f, 42.f, Z + 13.f, 1.4f, 8.f, 20.f, -40.f);
		}
	}

	/** A steel switch cabinet with its doors, hinges, handle and the conduits in and out. */
	void SwitchCabinet(FIronveilMapKit& Kit, const FFace& Face, float X, float Z)
	{
		OnFace(Kit, Face, EMapSurface::Metal, X, 11.f, Z, 62.f, 22.f, 86.f);
		for (const float Side : { -1.f, 1.f })
		{
			OnFace(Kit, Face, EMapSurface::Metal, X + Side * 15.2f, 23.f, Z, 29.f, 2.f, 81.f);
			for (const float Hinge : { -28.f, 28.f })
			{
				OnFace(Kit, Face, EMapSurface::PaintBlack, X + Side * 30.f, 24.f, Z + Hinge, 3.f, 2.6f, 8.f);
			}
		}
		OnFace(Kit, Face, EMapSurface::PaintBlack, X + 4.f, 25.f, Z, 2.4f, 3.f, 13.f);
		OnFace(Kit, Face, EMapSurface::CanvasYellow, X - 15.f, 24.2f, Z + 22.f, 9.f, 0.4f, 9.f);
		OnFace(Kit, Face, EMapSurface::Metal, X, 13.f, Z + 45.f, 68.f, 30.f, 3.f, -6.f);
		Pipe(Kit, Face, EMapSurface::Galvanised, X - 18.f, Z + 44.f, Face.Eaves - 6.f, 5.f, 3.f);
		Pipe(Kit, Face, EMapSurface::Galvanised, X + 8.f, Face.Foot - 5.f, Z - 42.f, 6.f, 3.f);
		Pipe(Kit, Face, EMapSurface::Galvanised, X + 18.f, Face.Foot - 5.f, Z - 42.f, 4.f, 3.f);
	}

	/** A reel of hose in a steel cradle. */
	void HoseReel(FIronveilMapKit& Kit, const FFace& Face, float X, float Z)
	{
		OnFace(Kit, Face, EMapSurface::PaintRed, X, 1.5f, Z, 20.f, 3.f, 44.f);
		Bar(Kit, Face, EMapSurface::PaintBlack, FVector(X, 5.f, Z), FVector(X, 19.f, Z), 46.f);
		for (const float Off : { 4.f, 20.f })
		{
			Bar(Kit, Face, EMapSurface::PaintRed, FVector(X, Off, Z), FVector(X, Off + 1.6f, Z), 58.f);
		}
		Bar(Kit, Face, EMapSurface::Galvanised, FVector(X, 21.f, Z), FVector(X, 25.f, Z), 9.f);
		Pipe(Kit, Face, EMapSurface::Galvanised, X, Face.Foot - 5.f, Z - 22.f, 4.f, 3.f);
	}

	/** A kitchen's extract duct up a wall: square sheet steel with a flange every metre, turned out under the eaves. */
	void Duct(FIronveilMapKit& Kit, const FFace& Face, float X)
	{
		const EMapSurface Look = EMapSurface::Galvanised;
		const float Top = Face.Eaves + 95.f;
		OnFace(Kit, Face, Look, X, 6.f, 232.f, 48.f, 14.f, 48.f);
		OnFace(Kit, Face, Look, X, 26.f, 232.f, 36.f, 40.f, 36.f);
		OnFace(Kit, Face, Look, X, 28.f, (214.f + Top) * 0.5f, 36.f, 36.f, Top - 214.f);
		for (float Z = 300.f; Z < Top - 10.f; Z += 100.f)
		{
			OnFace(Kit, Face, Look, X, 28.f, Z, 42.f, 42.f, 3.f);
			OnFace(Kit, Face, EMapSurface::Metal, X, 6.f, Z - 8.f, 52.f, 12.f, 4.f);
		}
		OnFace(Kit, Face, Look, X, 28.f, Top + 14.f, 54.f, 54.f, 3.f);
		for (const float SideX : { -1.f, 1.f })
		{
			OnFace(Kit, Face, EMapSurface::Metal, X + SideX * 16.f, 28.f, Top + 6.f, 3.f, 34.f, 14.f);
		}
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Stock.

	constexpr int32 LabelCells = 4;
	constexpr int32 LabelSize = 128;

	/** T_BD_StockLabels: sixteen made-up packs, no names: bands, seals, a fruit's shape and lines where print would be. */
	UTexture2D* DrawLabels()
	{
		constexpr int32 Size = LabelCells * LabelSize;
		const FLinearColor Inks[] = { FLinearColor(0.55f, 0.06f, 0.04f), FLinearColor(0.05f, 0.16f, 0.42f), FLinearColor(0.72f, 0.42f, 0.04f), FLinearColor(0.07f, 0.28f, 0.12f),
			FLinearColor(0.7f, 0.66f, 0.54f), FLinearColor(0.32f, 0.12f, 0.05f), FLinearColor(0.04f, 0.3f, 0.32f), FLinearColor(0.62f, 0.2f, 0.05f) };
		const FLinearColor Papers[] = { FLinearColor(0.72f, 0.68f, 0.56f), FLinearColor(0.78f, 0.78f, 0.74f), FLinearColor(0.68f, 0.56f, 0.3f), FLinearColor(0.6f, 0.68f, 0.6f) };
		TArray<FLinearColor> Pixels;
		Pixels.SetNum(Size * Size);
		FRandomStream Random(88);
		for (int32 Cell = 0; Cell < LabelCells * LabelCells; ++Cell)
		{
			const FLinearColor Ink = Inks[Cell % 8];
			const FLinearColor Second = Inks[(Cell * 3 + 2) % 8];
			const FLinearColor Paper = Papers[(Cell * 5) % 4];
			const int32 Style = Cell % 4;
			const float Seal = Random.FRandRange(0.16f, 0.22f);
			const int32 Lines = Random.RandRange(3, 5);
			for (int32 Y = 0; Y < LabelSize; ++Y)
			{
				for (int32 X = 0; X < LabelSize; ++X)
				{
					const float U = (X + 0.5f) / LabelSize;
					const float V = (Y + 0.5f) / LabelSize;
					FLinearColor Color = Style == 1 ? Paper : Ink;
					if (Style == 0 && V > 0.3f && V < 0.72f)
					{
						Color = Paper;
					}
					if (Style == 1 && (V < 0.16f || V > 0.88f))
					{
						Color = Ink;
					}
					if (Style == 2 && FMath::Abs(U - 0.5f) + FMath::Abs(V - 0.45f) < 0.36f)
					{
						Color = Paper;
					}
					if (Style == 3 && FMath::Frac(U * 2.f + V * 2.f) < 0.18f && V > 0.7f)
					{
						Color = Second;
					}
					const float Round = FVector2f(U - 0.5f, (V - (Style == 1 ? 0.4f : 0.48f)) * 1.05f).Size();
					if (Round < Seal)
					{
						Color = Second;
					}
					if (Round < Seal * 0.78f)
					{
						Color = Round < Seal * 0.4f ? Ink : Paper;
					}
					// Short bars where a name and its small print would run.
					for (int32 Line = 0; Line < Lines; ++Line)
					{
						const float Top = 0.76f + Line * 0.045f;
						const float Reach = 0.34f - 0.05f * ((Line * 7 + Cell) % 4);
						if (V > Top && V < Top + 0.018f && FMath::Abs(U - 0.5f) < Reach && FMath::Frac(U * (17.f + Line * 5.f)) > 0.22f)
						{
							Color = Style == 1 ? Second : Paper;
						}
					}
					if (V > 0.1f && V < 0.19f && FMath::Abs(U - 0.5f) < 0.36f && FMath::Frac(U * 9.f + Cell * 0.3f) > 0.24f && Style != 3)
					{
						Color = Paper;
					}
					const float Rim = FMath::Min(FMath::Min(U, 1.f - U), FMath::Min(V, 1.f - V));
					Color *= Rim < 0.012f ? 0.6f : 1.f;
					Pixels[(Cell / LabelCells * LabelSize + Y) * Size + Cell % LabelCells * LabelSize + X] = Color;
				}
			}
		}
		return IronveilMapArt::SaveTexture(TEXT("T_BD_StockLabels"), Size, Pixels, true, false, false);
	}

	FVector2f LabelAt(int32 Cell, float U, float V)
	{
		return FVector2f((Cell % LabelCells + FMath::Lerp(0.01f, 0.99f, U)) / LabelCells, (Cell / LabelCells + FMath::Lerp(0.01f, 0.99f, V)) / LabelCells);
	}

	FLinearColor Shade(float Tone)
	{
		return FLinearColor(FVector(FMath::Pow(Tone, 2.2f)));
	}

	/** A pack: its label on its front (-Y) and back, its sides the label's edge colours; darker toward its foot. */
	void Pack(FIronveilMeshBuilder& Mesh, const FVector3f& Foot, const FVector3f& Size, int32 Cell, float Turn, float Tone)
	{
		const FQuat4f Rotation(FVector3f::UpVector, FMath::DegreesToRadians(Turn));
		const FVector3f Half = Size * 0.5f;
		for (int32 Side = 0; Side < 5; ++Side)
		{
			const FVector3f Normal = Side == 4 ? FVector3f::UpVector : FQuat4f(FVector3f::UpVector, HALF_PI * Side).RotateVector(FVector3f(0.f, -1.f, 0.f));
			const FVector3f Right = Side == 4 ? FVector3f(1.f, 0.f, 0.f) : FQuat4f(FVector3f::UpVector, HALF_PI * Side).RotateVector(FVector3f(1.f, 0.f, 0.f));
			const FVector3f Up = Side == 4 ? FVector3f(0.f, 1.f, 0.f) : FVector3f::UpVector;
			const bool bEnd = Side == 1 || Side == 3;
			int32 Corners[4];
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				const float A = Corner == 1 || Corner == 2 ? 1.f : -1.f;
				const float B = Corner >= 2 ? 1.f : -1.f;
				const FVector3f Local = FVector3f(0.f, 0.f, Half.Z) + (Normal + Right * A + Up * B) * Half;
				const float U = bEnd || Side == 4 ? 0.03f + 0.03f * (A + 1.f) : (A + 1.f) * 0.5f;
				const float V = Side == 4 ? 0.03f : (1.f - B) * 0.5f;
				Corners[Corner] = Mesh.AddVertex(Foot + Rotation.RotateVector(Local), Rotation.RotateVector(Normal), Shade(Tone * (B < 0.f && Side != 4 ? 0.6f : 1.f) * (bEnd ? 0.85f : 1.f)),
					LabelAt(Cell, U, V));
			}
			Mesh.AddQuad(0, Corners[0], Corners[1], Corners[2], Corners[3], Rotation.RotateVector(Normal));
		}
	}

	/** A tin, a jar or a bottle turned about its foot: rings of (radius, height, 1 where the label is, shade). */
	void Turned(FIronveilMeshBuilder& Mesh, const FVector3f& Foot, TConstArrayView<FVector4f> Rings, int32 Cell, int32 Sides, float Turn, float Tone)
	{
		for (int32 Ring = 0; Ring + 1 < Rings.Num(); ++Ring)
		{
			const FVector4f& A = Rings[Ring];
			const FVector4f& B = Rings[Ring + 1];
			const bool bLabel = A.Z > 0.5f && B.Z > 0.5f;
			const FVector2f Lean = FVector2f(B.Y - A.Y, A.X - B.X).GetSafeNormal();
			int32 Before[2] = { INDEX_NONE, INDEX_NONE };
			for (int32 Side = 0; Side <= Sides; ++Side)
			{
				const float Angle = 2.f * PI * Side / Sides + Turn;
				const FVector3f Out(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
				const FVector3f Normal = (Out * Lean.X + FVector3f::UpVector * Lean.Y).GetSafeNormal();
				const float U = FMath::Frac(static_cast<float>(Side) / Sides * 2.f);
				const float Wrap = Side % (Sides / 2) == 0 && Side > 0 ? 1.f : U;
				const int32 Here[2] = { Mesh.AddVertex(Foot + Out * A.X + FVector3f(0.f, 0.f, A.Y), Normal, Shade(Tone * A.W), bLabel ? LabelAt(Cell, Wrap, 0.95f) : LabelAt(Cell, 0.05f, 0.04f)),
					Mesh.AddVertex(Foot + Out * B.X + FVector3f(0.f, 0.f, B.Y), Normal, Shade(Tone * B.W), bLabel ? LabelAt(Cell, Wrap, 0.05f) : LabelAt(Cell, 0.05f, 0.04f)) };
				if (Before[0] != INDEX_NONE)
				{
					Mesh.AddQuad(0, Before[0], Here[0], Here[1], Before[1], Normal);
				}
				Before[0] = Here[0];
				Before[1] = Here[1];
				if (bLabel && Side > 0 && Side < Sides && Side % (Sides / 2) == 0)
				{
					// The label starts again half way round.
					Before[0] = Mesh.AddVertex(Foot + Out * A.X + FVector3f(0.f, 0.f, A.Y), Normal, Shade(Tone * A.W), LabelAt(Cell, 0.f, 0.95f));
					Before[1] = Mesh.AddVertex(Foot + Out * B.X + FVector3f(0.f, 0.f, B.Y), Normal, Shade(Tone * B.W), LabelAt(Cell, 0.f, 0.05f));
				}
			}
		}
		const FVector4f& Top = Rings.Last();
		if (Top.X > 0.4f)
		{
			const int32 Hub = Mesh.AddVertex(Foot + FVector3f(0.f, 0.f, Top.Y), FVector3f::UpVector, Shade(Tone * Top.W), LabelAt(Cell, 0.05f, 0.04f));
			int32 Rim = INDEX_NONE;
			for (int32 Side = 0; Side <= Sides; ++Side)
			{
				const float Angle = 2.f * PI * Side / Sides;
				const int32 Next = Mesh.AddVertex(Foot + FVector3f(FMath::Cos(Angle) * Top.X, FMath::Sin(Angle) * Top.X, Top.Y), FVector3f::UpVector, Shade(Tone * Top.W), LabelAt(Cell, 0.05f, 0.04f));
				if (Rim != INDEX_NONE)
				{
					Mesh.AddTriangle(0, Hub, Rim, Next, FVector3f::UpVector);
				}
				Rim = Next;
			}
		}
	}

	void Tin(FIronveilMeshBuilder& Mesh, const FVector3f& Foot, float Radius, float Height, int32 Cell, int32 Sides, float Turn, float Tone)
	{
		const FVector4f Rings[] = { FVector4f(Radius, 0.f, 1.f, 0.6f), FVector4f(Radius, Height - 0.8f, 1.f, 1.f), FVector4f(Radius * 1.03f, Height - 0.8f, 0.f, 0.9f), FVector4f(Radius * 1.03f, Height, 0.f, 1.f) };
		Turned(Mesh, Foot, Rings, Cell, Sides, Turn, Tone);
	}

	void Bottle(FIronveilMeshBuilder& Mesh, const FVector3f& Foot, float Radius, float Height, int32 Cell, int32 Sides, float Turn, float Tone)
	{
		const FVector4f Rings[] = { FVector4f(Radius * 0.94f, 0.f, 0.f, 0.35f), FVector4f(Radius, Height * 0.12f, 1.f, 0.7f), FVector4f(Radius, Height * 0.5f, 1.f, 1.f), FVector4f(Radius * 0.98f, Height * 0.6f, 0.f, 0.5f),
			FVector4f(Radius * 0.36f, Height * 0.8f, 0.f, 0.5f), FVector4f(Radius * 0.34f, Height * 0.93f, 0.f, 0.5f), FVector4f(Radius * 0.42f, Height * 0.93f, 0.f, 1.f), FVector4f(Radius * 0.42f, Height, 0.f, 1.f) };
		Turned(Mesh, Foot, Rings, Cell, Sides, Turn, Tone);
	}

	void PlainBoard(FIronveilMeshBuilder& Mesh, const FVector3f& Center, const FVector3f& Half, float Tone)
	{
		Mesh.AddBox(1, Center, Half, FQuat4f::Identity, Shade(Tone));
	}

	/** One 120 cm bay: Kind 0 a stand of tins and packs in steps, 1 shelves of bottles, jars and packs, 2 crates of fruit under a shelf. */
	void BuildStock(FIronveilMeshBuilder& Mesh, int32 Kind, bool bNear)
	{
		FRandomStream Random(400 + Kind);
		const int32 Sides = bNear ? 10 : 6;
		if (Kind == 0)
		{
			for (int32 Step = 0; Step < 3; ++Step)
			{
				const float Y = -14.f + Step * 14.f;
				const float Z = Step * 15.f;
				if (Step > 0)
				{
					PlainBoard(Mesh, FVector3f(0.f, Y, Z * 0.5f), FVector3f(58.f, 7.f, Z * 0.5f), 0.8f);
				}
				float X = -54.f;
				while (X < 50.f)
				{
					const int32 Cell = Random.RandRange(0, 15);
					const int32 Row = Random.RandRange(2, 4);
					const bool bTins = Random.FRand() < 0.55f;
					const float Wide = bTins ? 8.6f : Random.FRandRange(9.f, 15.f);
					const float Tall = bTins ? 11.f : Random.FRandRange(16.f, 25.f);
					for (int32 Item = 0; Item < Row && X + Wide < 58.f; ++Item)
					{
						const float Tone = Random.FRandRange(0.85f, 1.f);
						if (bTins)
						{
							Tin(Mesh, FVector3f(X + Wide * 0.5f, Y, Z), 4.f, Tall, Cell, Sides, Random.FRandRange(-0.6f, 0.6f), Tone);
							if (Item + 1 < Row && Step == 2)
							{
								Tin(Mesh, FVector3f(X + Wide, Y + 0.5f, Z + Tall), 4.f, Tall, Cell, Sides, Random.FRandRange(-0.6f, 0.6f), Tone);
							}
						}
						else
						{
							Pack(Mesh, FVector3f(X + Wide * 0.5f, Y, Z), FVector3f(Wide - 0.6f, 6.f, Tall), Cell, Random.FRandRange(-4.f, 4.f), Tone);
						}
						X += Wide;
					}
					X += 1.5f;
				}
			}
			return;
		}
		if (Kind == 1)
		{
			for (const float Side : { -1.f, 1.f })
			{
				PlainBoard(Mesh, FVector3f(Side * 59.f, 0.f, 52.f), FVector3f(1.f, 16.f, 52.f), 0.75f);
			}
			for (int32 Shelf = 0; Shelf < 3; ++Shelf)
			{
				const float Z = Shelf * 36.f;
				PlainBoard(Mesh, FVector3f(0.f, 0.f, Z + 1.f), FVector3f(58.f, 16.f, 1.f), 0.85f);
				float X = -55.f;
				while (X < 50.f)
				{
					const int32 Cell = Random.RandRange(0, 15);
					const int32 Row = Random.RandRange(2, 5);
					const bool bBottles = Shelf == 1 ? Random.FRand() < 0.8f : Random.FRand() < 0.3f;
					const float Wide = bBottles ? 7.8f : Random.FRandRange(10.f, 16.f);
					const float Tall = bBottles ? 27.f : Random.FRandRange(15.f, 26.f);
					for (int32 Item = 0; Item < Row && X + Wide < 58.f; ++Item)
					{
						for (int32 Behind = 0; Behind < 2; ++Behind)
						{
							// Every level draws the same numbers, seen or not, so the goods stay what they are as a player nears.
							const bool bSold = Random.FRand() < 0.1f;
							const float Tone = Random.FRandRange(0.8f, 1.f) * (Behind ? 0.7f : 1.f);
							const float Turn = Random.FRandRange(-1.f, 1.f);
							if (bSold || (Behind && !bNear))
							{
								continue;
							}
							const FVector3f Foot(X + Wide * 0.5f, -8.f + Behind * 11.f, Z + 2.f);
							if (bBottles)
							{
								Bottle(Mesh, Foot, 3.5f, Tall, Cell, Sides, Turn * 0.4f, Tone);
							}
							else
							{
								Pack(Mesh, Foot, FVector3f(Wide - 0.7f, 6.f, Tall), Cell, Turn * 3.f, Tone);
							}
						}
						X += Wide;
					}
					X += 1.f;
				}
			}
			return;
		}
		// Slatted crates, tilted to the glass, heaped with fruit.
		for (int32 Crate = 0; Crate < 3; ++Crate)
		{
			const float X = -39.f + Crate * 39.f;
			for (const float Side : { -1.f, 1.f })
			{
				for (const float Z : { 5.f, 12.f })
				{
					PlainBoard(Mesh, FVector3f(X, Side * 16.f, Z), FVector3f(18.f, 0.7f, 2.8f), 0.9f);
				}
				PlainBoard(Mesh, FVector3f(X + Side * 17.5f, 0.f, 8.f), FVector3f(0.8f, 16.f, 7.f), 0.8f);
			}
			const FLinearColor Fruits[] = { FLinearColor(0.42f, 0.05f, 0.03f), FLinearColor(0.6f, 0.25f, 0.03f), FLinearColor(0.16f, 0.3f, 0.05f) };
			const FLinearColor Fruit = Fruits[Crate];
			const int32 Columns = bNear ? 5 : 3;
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				for (int32 Row = 0; Row < Columns - 1; ++Row)
				{
					const FVector3f Center(X - 14.f + 28.f * Column / (Columns - 1), -12.f + 24.f * Row / (Columns - 2), 13.f + 3.f * Random.FRand() + 2.5f * (Column % 2));
					const float Tone = Random.FRandRange(0.75f, 1.1f);
					Mesh.AddBlob(2, Center, FVector3f(4.f), 1, 0.05f, Random.RandRange(0, 900), [&](const FVector3f& Direction) { return Fruit * Tone * (0.55f + 0.45f * FMath::Max(Direction.Z, 0.f)); });
				}
			}
		}
		PlainBoard(Mesh, FVector3f(0.f, 14.f, 46.f), FVector3f(58.f, 8.f, 1.f), 0.85f);
		// Its own numbers: how much fruit was drawn above differs from level to level.
		FRandomStream Packs(440);
		for (int32 Item = 0; Item < 9; ++Item)
		{
			const float Tall = 17.f + 6.f * Packs.FRand();
			const int32 Cell = Packs.RandRange(0, 15);
			const float Turn = Packs.FRandRange(-5.f, 5.f);
			const float Tone = Packs.FRandRange(0.8f, 1.f);
			Pack(Mesh, FVector3f(-50.f + Item * 12.5f, 13.f, 47.f), FVector3f(11.f, 6.f, Tall), Cell, Turn, Tone);
		}
	}

	/** How finely shelf goods are modelled: each thing turned and labelled, each thing plainly, or each run of them one block. */
	enum class EGoods : uint8
	{
		Near,
		Middle,
		Far,
	};

	/** One shelf of goods from X0 to X1, its front row at Front, up to Gap tall: runs of tins two high, bottles, jars and packs. */
	void ShelfRow(FIronveilMeshBuilder& Mesh, FRandomStream& Random, EGoods Detail, float X0, float X1, float Front, float Z, float Gap, float BottleShare, int32 LeastRun)
	{
		const int32 Sides = Detail == EGoods::Near ? 8 : 6;
		float X = X0;
		while (X < X1 - 7.f)
		{
			// The same draws whatever the level, so nothing changes as a player nears.
			const int32 Cell = Random.RandRange(0, 15);
			const int32 Run = Random.RandRange(LeastRun, LeastRun + 3);
			const float Sort = Random.FRand();
			const float WideDraw = Random.FRand();
			const float TallDraw = Random.FRand();
			const bool bBottles = Sort < BottleShare;
			const bool bTins = !bBottles && Sort < BottleShare + (1.f - BottleShare) * 0.45f;
			const float Wide = bBottles ? 8.f : (bTins ? 8.6f : 9.f + 8.f * WideDraw);
			const float Tall = bBottles ? FMath::Min(24.f + 6.f * TallDraw, Gap - 3.f) : (bTins ? 11.f : FMath::Min(14.f + 14.f * TallDraw, Gap - 3.f));
			const bool bTwoHigh = bTins && Gap > 25.f && WideDraw < 0.75f;
			const int32 Fits = FMath::Min(Run, FMath::FloorToInt((X1 - X) / Wide));
			float Tones[8];
			float Turns[8];
			bool bSold[8];
			for (int32 Item = 0; Item < 8; ++Item)
			{
				Tones[Item] = Random.FRandRange(0.8f, 1.f);
				Turns[Item] = Random.FRandRange(-1.f, 1.f);
				bSold[Item] = Random.FRand() < 0.07f;
			}
			if (Fits > 0)
			{
				const float RunWide = Wide * Fits;
				// What stands behind the front row, as one darker block: only its top and the gaps show.
				if (Detail != EGoods::Far)
				{
					Pack(Mesh, FVector3f(X + RunWide * 0.5f, Front + 12.f, Z), FVector3f(RunWide - 1.f, 12.f, (bTwoHigh ? 2.f : (bBottles ? 0.62f : 0.96f)) * Tall), Cell, 0.f, 0.55f);
				}
				else
				{
					Pack(Mesh, FVector3f(X + RunWide * 0.5f, Front + 6.f, Z), FVector3f(RunWide - 1.f, 16.f, (bTwoHigh ? 2.f : (bBottles ? 0.72f : 1.f)) * Tall), Cell, 0.f, 0.86f);
				}
				for (int32 Item = 0; Item < Fits && Detail != EGoods::Far; ++Item)
				{
					const FVector3f Foot(X + Wide * (Item + 0.5f), Front + 1.5f * Turns[(Item + 3) % 8], Z);
					if (bBottles)
					{
						if (!bSold[Item])
						{
							Bottle(Mesh, Foot, 3.5f, Tall, Cell, Sides, Turns[Item] * 0.4f, Tones[Item]);
						}
					}
					else if (bTins)
					{
						Tin(Mesh, Foot, 4.f, Tall, Cell, Sides, Turns[Item] * 0.6f, Tones[Item]);
						if (bTwoHigh && !bSold[Item])
						{
							Tin(Mesh, Foot + FVector3f(0.4f * Turns[Item], 0.4f, Tall), 4.f, Tall, Cell, Sides, Turns[(Item + 1) % 8] * 0.6f, Tones[(Item + 1) % 8]);
						}
					}
					else if (!bSold[Item])
					{
						Pack(Mesh, Foot, FVector3f(Wide - 0.7f, 7.f, Tall), Cell, Turns[Item] * 3.f, Tones[Item]);
					}
				}
				X += RunWide;
			}
			X += 1.2f + 5.f * FMath::Max(TallDraw - 0.7f, 0.f);
		}
	}

	/** The goods on a gondola's four shelves (Tools/BuildFurniture.py), or on a drinks cooler's three. */
	void BuildGoods(FIronveilMeshBuilder& Mesh, int32 Variant, EGoods Detail)
	{
		FRandomStream Random(460 + Variant);
		if (Variant == IronveilMapFittings::CoolerGoods)
		{
			for (const float Z : { 21.8f, 66.8f, 111.8f })
			{
				ShelfRow(Mesh, Random, Detail, -34.f, 34.f, -19.f, Z, 42.f, 0.85f, 2);
			}
			return;
		}
		constexpr float Tops[] = { 14.4f, 51.f, 86.f, 119.f };
		for (int32 Shelf = 0; Shelf < 4; ++Shelf)
		{
			ShelfRow(Mesh, Random, Detail, -57.f, 57.f, Shelf == 0 ? -14.f : -8.f, Tops[Shelf], 33.f, Shelf == 3 ? 0.5f : (Shelf == 0 ? 0.15f : 0.3f), 2);
		}
	}
}

bool IronveilMapFittings::Build()
{
	using namespace IronveilMapFittingsDetail;
	UTexture2D* const Labels = DrawLabels();
	UMaterial* const Print = IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_BD_Stock"));
	UMaterial* const Bare = IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_BD_StockPlain"));
	if (!Labels || !Print || !Bare)
	{
		return false;
	}
	for (UMaterial* Material : { Print, Bare })
	{
		IronveilMapMaterials::UseOnInstances(Material);
		FIronveilMaterialGraph Graph(*Material);
		const FIronveilMaterialPin Vertex = Graph.VertexColor();
		FIronveilMaterialPin Color = Vertex;
		if (Material == Print)
		{
			Color = Graph.Mul(Graph.Texture(Labels, Graph.TexCoord(0)), Vertex);
		}
		Graph.Output(Color, MP_BaseColor);
		// The window's own lights: a display is lit from over it, so it reads through the glass by day.
		Graph.Output(Graph.Mul(Color, Graph.Color(FLinearColor(0.3f, 0.27f, 0.22f))), MP_EmissiveColor);
		Graph.Output(Graph.Scalar(0.45f), MP_Roughness);
		if (!IronveilMapMaterials::Finish(Material, Graph))
		{
			return false;
		}
	}
	for (int32 Kind = 0; Kind < StockKinds; ++Kind)
	{
		FIronveilMeshBuilder Near(3);
		BuildStock(Near, Kind, true);
		FIronveilMeshBuilder Far(3);
		BuildStock(Far, Kind, false);
		StockMeshes[Kind] = IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / FString::Printf(TEXT("SM_BD_Stock_%d"), Kind), { &Near, &Far }, { 1.f, 0.24f }, { Print, Bare, Bare },
			EIronveilMeshCollision::None);
		if (!StockMeshes[Kind])
		{
			return false;
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Fittings|Stock %d|%d|%d triangles"), Kind, Near.NumTriangles(), Far.NumTriangles());
	}
	for (int32 Variant = 0; Variant < GoodsKinds; ++Variant)
	{
		FIronveilMeshBuilder Near;
		BuildGoods(Near, Variant, EGoods::Near);
		FIronveilMeshBuilder Middle;
		BuildGoods(Middle, Variant, EGoods::Middle);
		FIronveilMeshBuilder Far;
		BuildGoods(Far, Variant, EGoods::Far);
		// Plainer from four metres, whole runs as blocks from ten.
		GoodsMeshes[Variant] = IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / FString::Printf(TEXT("SM_BD_Goods_%d"), Variant), { &Near, &Middle, &Far }, { 1.f, 0.44f, 0.17f }, { Print },
			EIronveilMeshCollision::None);
		if (!GoodsMeshes[Variant])
		{
			return false;
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Fittings|Goods %d|%d|%d|%d triangles"), Variant, Near.NumTriangles(), Middle.NumTriangles(), Far.NumTriangles());
	}
	return true;
}

void IronveilMapFittings::Window(FIronveilMapKit& Kit, const FMapFrame& In, const FWindow& Kind, float X, float Width, float Bottom, float Top, float FaceY, float Outward, float SetBack)
{
	const float Lining = 4.f;
	const float Left = X - Width * 0.5f + Lining;
	const float Right = X + Width * 0.5f - Lining;
	const float Low = Bottom + 2.f;
	const float High = Top - Lining;
	const float FrameY = FaceY - Outward * (SetBack + 3.f);
	const float SashY = FaceY - Outward * (SetBack + 4.f);
	auto Part = [&](float PartX, float Y, float Z, float SizeX, float SizeY, float SizeZ, EMapSurface Look)
	{
		Kit.Box(In, Look, FVector(PartX, Y, Z), FVector(SizeX, SizeY, SizeZ), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
	};
	constexpr float Stile = 7.f;
	Part(Left + Stile * 0.5f, FrameY, (Low + High) * 0.5f, Stile, 7.f, High - Low, Kind.Frame);
	Part(Right - Stile * 0.5f, FrameY, (Low + High) * 0.5f, Stile, 7.f, High - Low, Kind.Frame);
	Part((Left + Right) * 0.5f, FrameY, High - Stile * 0.5f, Right - Left - 2.f * Stile, 6.6f, Stile, Kind.Frame);
	Part((Left + Right) * 0.5f, FrameY, Low + Stile * 0.5f, Right - Left - 2.f * Stile, 8.f, Stile, Kind.Frame);
	const float InnerLeft = Left + Stile;
	const float InnerRight = Right - Stile;
	const float InnerLow = Low + Stile;
	const float InnerHigh = High - Stile;
	const float TransomZ = Kind.bTopLights ? InnerHigh - (InnerHigh - InnerLow) * 0.27f : InnerHigh;
	if (Kind.bTopLights)
	{
		Part((InnerLeft + InnerRight) * 0.5f, FrameY, TransomZ, InnerRight - InnerLeft, 6.8f, 6.f, Kind.Frame);
	}
	const int32 Lights = FMath::Max(Kind.Lights, 1);
	const float Light = (InnerRight - InnerLeft) / Lights;
	for (int32 Index = 1; Index < Lights; ++Index)
	{
		Part(InnerLeft + Light * Index, FrameY, (InnerLow + InnerHigh) * 0.5f, 6.4f, 7.2f, InnerHigh - InnerLow, Kind.Frame);
	}
	for (int32 Index = 0; Index < Lights; ++Index)
	{
		const float A = InnerLeft + Light * Index + (Index > 0 ? 3.2f : 0.f);
		const float B = InnerLeft + Light * (Index + 1) - (Index + 1 < Lights ? 3.2f : 0.f);
		for (int32 Row = 0; Row < (Kind.bTopLights ? 2 : 1); ++Row)
		{
			const float Z0 = Row == 0 ? InnerLow : TransomZ + 3.f;
			const float Z1 = Row == 0 ? (Kind.bTopLights ? TransomZ - 3.f : InnerHigh) : InnerHigh;
			constexpr float Sash = 4.2f;
			Part(A + Sash * 0.5f, SashY, (Z0 + Z1) * 0.5f, Sash, 4.4f, Z1 - Z0, Kind.Frame);
			Part(B - Sash * 0.5f, SashY, (Z0 + Z1) * 0.5f, Sash, 4.4f, Z1 - Z0, Kind.Frame);
			Part((A + B) * 0.5f, SashY, Z0 + Sash * 0.5f, B - A - 2.f * Sash, 4.4f, Sash, Kind.Frame);
			Part((A + B) * 0.5f, SashY, Z1 - Sash * 0.5f, B - A - 2.f * Sash, 4.4f, Sash, Kind.Frame);
			for (int32 Bar = 1; Bar <= (Row == 0 ? Kind.Bars : 0); ++Bar)
			{
				Part((A + B) * 0.5f, SashY, FMath::Lerp(Z0, Z1, static_cast<float>(Bar) / (Kind.Bars + 1)), B - A - 2.f * Sash, 3.4f, 2.4f, Kind.Frame);
			}
			const FVector Pane((A + B) * 0.5f, SashY - Outward * 0.6f, (Z0 + Z1) * 0.5f);
			Kit.Mesh(EMapMesh::Cube, FTransform(In.Rotation(), In.World(Pane), FVector(B - A - 6.f, 0.8f, Z1 - Z0 - 6.f) / 100.f), EMapCollision::None, EMapCull::Prop,
				IronveilMapWallArt::Pane(), false);
			if (Row == 0)
			{
				// The fastener on the sash's meeting side, inside, and the stay along its foot.
				const float Side = Index * 2 < Lights ? B - Sash * 0.5f : A + Sash * 0.5f;
				Part(Side, SashY - Outward * 3.2f, (Z0 + Z1) * 0.5f, 2.f, 2.f, 11.f, EMapSurface::Metal);
			}
		}
	}
	Kit.Box(In, Kind.Frame, FVector((Left + Right) * 0.5f, FrameY, (Low + High) * 0.5f), FVector(Right - Left, 6.f, High - Low), FQuat::Identity, EMapCollision::Railing, EMapCull::Prop);
}

void IronveilMapFittings::BlindWindow(FIronveilMapKit& Kit, const FMapFrame& In, const FWindow& Kind, float X, float Width, float Bottom, float Top, float FaceY, float Outward)
{
	auto Part = [&](EMapSurface Look, float PartX, float Off, float Z, float SizeX, float SizeY, float SizeZ)
	{
		Kit.Box(In, Look, FVector(PartX, FaceY + Outward * Off, Z), FVector(SizeX, SizeY, SizeZ), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
	};
	const float Mid = (Bottom + Top) * 0.5f;
	Part(EMapSurface::RoomWindow, X, 1.f, Mid, Width, 2.f, Top - Bottom);
	for (const float Side : { -1.f, 1.f })
	{
		Part(Kind.Frame, X + Side * (Width * 0.5f + 4.f), 6.f, Mid, 8.f, 12.f, Top - Bottom + 16.f);
		Part(Kind.Frame, X + Side * (Width * 0.5f - 2.5f), 4.f, Mid, 5.f, 4.f, Top - Bottom);
	}
	Part(Kind.Frame, X, 6.f, Top + 4.f, Width, 12.f, 8.f);
	Part(Kind.Frame, X, 4.f, Top - 2.5f, Width - 10.f, 4.f, 5.f);
	Part(Kind.Frame, X, 4.f, Bottom + 2.5f, Width - 10.f, 4.f, 5.f);
	Part(Kind.Frame, X, 8.f, Bottom - 4.f, Width + 26.f, 18.f, 6.f);
	Part(Kind.Frame, X, 7.5f, Top + 11.f, Width + 26.f, 16.f, 5.f);
	for (int32 Light = 1; Light < Kind.Lights; ++Light)
	{
		Part(Kind.Frame, X - Width * 0.5f + Width * Light / Kind.Lights, 4.f, Mid, 5.f, 4.4f, Top - Bottom - 10.f);
	}
	for (int32 Bar = 1; Bar <= Kind.Bars; ++Bar)
	{
		Part(Kind.Frame, X, 3.6f, FMath::Lerp(Bottom, Top, static_cast<float>(Bar) / (Kind.Bars + 1)), Width - 10.f, 3.2f, 2.6f);
	}
}

void IronveilMapFittings::MeterBox(FIronveilMapKit& Kit, const FFace& Face, float X, float Z)
{
	using namespace IronveilMapFittingsDetail;
	OnFace(Kit, Face, EMapSurface::Metal, X, 8.f, Z, 38.f, 16.f, 52.f);
	OnFace(Kit, Face, EMapSurface::Metal, X, 17.f, Z, 34.f, 2.f, 47.f);
	OnFace(Kit, Face, EMapSurface::PaintBlack, X, 18.2f, Z + 9.f, 15.f, 0.6f, 11.f);
	OnFace(Kit, Face, EMapSurface::PaintBlack, X + 13.f, 18.6f, Z - 8.f, 2.4f, 1.4f, 6.f);
	OnFace(Kit, Face, EMapSurface::Metal, X, 10.f, Z + 27.5f, 43.f, 23.f, 2.f, -8.f);
	Pipe(Kit, Face, EMapSurface::Galvanised, X - 9.f, Face.Foot - 5.f, Z - 25.f, 3.2f, 2.f);
	Pipe(Kit, Face, EMapSurface::Galvanised, X + 9.f, Z + 27.f, Face.Eaves - 14.f, 2.6f, 2.f);
	JunctionBox(Kit, Face, X + 9.f, Face.Eaves - 14.f);
}

void IronveilMapFittings::Louvre(FIronveilMapKit& Kit, const FFace& Face, float X, float Z, float Width, float Height, EMapSurface Look)
{
	using namespace IronveilMapFittingsDetail;
	OnFace(Kit, Face, EMapSurface::PaintBlack, X, 0.8f, Z, Width - 4.f, 1.6f, Height - 4.f);
	for (const float Side : { -1.f, 1.f })
	{
		OnFace(Kit, Face, Look, X + Side * (Width * 0.5f - 1.5f), 2.5f, Z, 3.f, 5.f, Height);
		OnFace(Kit, Face, Look, X, 2.5f, Z + Side * (Height * 0.5f - 1.5f), Width - 6.f, 5.f, 3.f);
	}
	const int32 Slats = FMath::Max(3, FMath::RoundToInt((Height - 8.f) / 6.f));
	for (int32 Slat = 0; Slat < Slats; ++Slat)
	{
		OnFace(Kit, Face, Look, X, 2.8f, Z - Height * 0.5f + 5.f + (Height - 10.f) * (Slat + 0.5f) / Slats, Width - 6.f, 5.f, 0.9f, -35.f);
	}
}

void IronveilMapFittings::BulkheadLamp(FIronveilMapKit& Kit, const FFace& Face, float X, float Z)
{
	using namespace IronveilMapFittingsDetail;
	Bar(Kit, Face, EMapSurface::PaintBlack, FVector(X, 0.f, Z), FVector(X, 5.f, Z), 20.f);
	Bar(Kit, Face, EMapSurface::PaintWhite, FVector(X, 5.f, Z), FVector(X, 9.f, Z), 15.f);
	Bar(Kit, Face, EMapSurface::PaintWhite, FVector(X, 9.f, Z), FVector(X, 10.6f, Z), 10.f);
	OnFace(Kit, Face, EMapSurface::PaintBlack, X, 11.f, Z, 20.f, 1.2f, 1.6f);
	OnFace(Kit, Face, EMapSurface::PaintBlack, X, 11.f, Z, 1.6f, 1.2f, 20.f);
	OnFace(Kit, Face, EMapSurface::PaintBlack, X, 7.f, Z + 11.f, 22.f, 13.f, 1.2f, -14.f);
	Pipe(Kit, Face, EMapSurface::Galvanised, X, Z + 9.f, Face.Eaves - 14.f, 2.f, 1.6f);
}

void IronveilMapFittings::TapAndHose(FIronveilMapKit& Kit, const FFace& Face, float X)
{
	using namespace IronveilMapFittingsDetail;
	Pipe(Kit, Face, EMapSurface::Galvanised, X, Face.Foot - 5.f, 62.f, 2.6f, 2.f);
	Bar(Kit, Face, EMapSurface::CraneYellow, FVector(X, 2.f, 62.f), FVector(X, 11.f, 62.f), 3.4f);
	Bar(Kit, Face, EMapSurface::CraneYellow, FVector(X, 10.f, 63.f), FVector(X, 11.f, 54.f), 2.8f);
	Bar(Kit, Face, EMapSurface::CraneYellow, FVector(X, 7.f, 62.f), FVector(X, 7.f, 68.f), 1.8f);
	OnFace(Kit, Face, EMapSurface::PaintRed, X, 7.f, 68.6f, 7.f, 1.6f, 1.4f);
	// The hose on its hanger, three turns, and its tail to the tap.
	const float HookX = X + 34.f;
	constexpr float HookZ = 92.f;
	OnFace(Kit, Face, EMapSurface::PaintBlack, HookX, 1.f, HookZ, 12.f, 2.f, 14.f);
	OnFace(Kit, Face, EMapSurface::PaintBlack, HookX, 7.f, HookZ + 2.f, 14.f, 12.f, 3.f);
	constexpr int32 Segments = 12;
	for (int32 Turn = 0; Turn < 3; ++Turn)
	{
		const float Radius = 17.f + (Turn % 2) * 1.6f;
		const float Off = 5.f + Turn * 2.6f;
		const float Middle = HookZ + 3.f - Radius;
		for (int32 Segment = 0; Segment < Segments; ++Segment)
		{
			auto Round = [&](int32 Index)
			{
				const float Angle = 2.f * PI * Index / Segments;
				// It hangs: its lower half longer than its upper.
				const float Drop = FMath::Cos(Angle) < 0.f ? 1.35f : 1.f;
				return FVector(HookX + FMath::Sin(Angle) * Radius, Off, Middle + FMath::Cos(Angle) * Radius * Drop);
			};
			Bar(Kit, Face, EMapSurface::PaintGreen, Round(Segment), Round(Segment + 1), 2.4f);
		}
	}
	Bar(Kit, Face, EMapSurface::PaintGreen, FVector(X, 11.f, 54.f), FVector(X + 8.f, 11.f, 40.f), 2.4f);
	Bar(Kit, Face, EMapSurface::PaintGreen, FVector(X + 8.f, 11.f, 40.f), FVector(HookX - 6.f, 9.f, 50.f), 2.4f);
}

void IronveilMapFittings::Pipe(FIronveilMapKit& Kit, const FFace& Face, EMapSurface Look, float X, float Z0, float Z1, float Diameter, float Off)
{
	using namespace IronveilMapFittingsDetail;
	if (Z1 - Z0 < 4.f)
	{
		return;
	}
	const float Middle = Off + Diameter * 0.5f;
	Bar(Kit, Face, Look, FVector(X, Middle, Z0), FVector(X, Middle, Z1), Diameter);
	const int32 Clips = FMath::Max(1, FMath::RoundToInt((Z1 - Z0) / 85.f));
	for (int32 Clip = 0; Clip < Clips; ++Clip)
	{
		OnFace(Kit, Face, EMapSurface::Metal, X, Middle * 0.5f + 0.8f, FMath::Lerp(Z0, Z1, (Clip + 0.5f) / Clips), Diameter + 4.5f, Middle + 1.6f, 2.4f);
	}
}

void IronveilMapFittings::Cable(FIronveilMapKit& Kit, const FFace& Face, float X0, float X1, float Z)
{
	using namespace IronveilMapFittingsDetail;
	const int32 Spans = FMath::Max(1, FMath::RoundToInt(FMath::Abs(X1 - X0) / 70.f));
	for (int32 Span = 0; Span < Spans; ++Span)
	{
		const float A = FMath::Lerp(X0, X1, static_cast<float>(Span) / Spans);
		const float B = FMath::Lerp(X0, X1, static_cast<float>(Span + 1) / Spans);
		// Never across a doorway or a window under low eaves: there it goes in through the wall and comes out past it.
		// (A taken spot reaches 26 cm over its opening.)
		const FBox2D Reach(FVector2D(FMath::Min(A, B), Z - 1.0), FVector2D(FMath::Max(A, B), Z + 1.0));
		if (Face.Taken.ContainsByPredicate([&Reach, Z](const FBox2D& Other)
			{
				return Other.GetSize().X > 70.0 && Other.GetSize().Y > 90.0 && Other.Max.Y - Z > 22.0 && Other.Intersect(Reach);
			}))
		{
			continue;
		}
		const float Sag = 1.f + 1.6f * FMath::Frac(A * 0.137f);
		const FVector Middle((A + B) * 0.5f, 1.4f, Z - Sag);
		Bar(Kit, Face, EMapSurface::PaintBlack, FVector(A, 1.4f, Z), Middle, 1.5f);
		Bar(Kit, Face, EMapSurface::PaintBlack, Middle, FVector(B, 1.4f, Z), 1.5f);
		OnFace(Kit, Face, EMapSurface::Metal, A, 1.2f, Z, 3.f, 2.6f, 2.6f);
	}
}

void IronveilMapFittings::Dress(FIronveilMapKit& Kit, FFace& Face, ERole Role)
{
	using namespace IronveilMapFittingsDetail;
	const float Line = Face.Eaves - 14.f;
	float X = 0.f;
	auto Bricks = [&](std::initializer_list<float> Shares, float Z)
	{
		for (const float Share : Shares)
		{
			if (Take(Face, At(Face, Share), 14.f, Z - 9.f, Z + 9.f, X))
			{
				AirBrick(Kit, Face, X, Z);
			}
		}
	};
	switch (Role)
	{
	case ERole::HouseFront:
		if (Take(Face, At(Face, 0.5f) + 130.f, 18.f, 105.f, 180.f, X))
		{
			DoorThings(Kit, Face, X);
		}
		Bricks({ 0.12f, 0.36f, 0.88f }, 64.f);
		Cable(Kit, Face, Face.Min + 40.f, Face.Max - 40.f, Line);
		if (Take(Face, At(Face, 0.93f), 8.f, Line - 9.f, Line + 9.f, X))
		{
			JunctionBox(Kit, Face, X, Line);
			// The line in from the pole: a bracket with two insulators under the eaves.
			OnFace(Kit, Face, EMapSurface::Galvanised, X - 26.f, 9.f, Line - 6.f, 4.f, 18.f, 4.f);
			for (const float Off : { 8.f, 16.f })
			{
				Bar(Kit, Face, EMapSurface::PaintWhite, FVector(X - 26.f, Off, Line - 4.f), FVector(X - 26.f, Off, Line + 5.f), 5.f);
			}
		}
		break;
	case ERole::HouseBack:
		if (Take(Face, At(Face, 0.1f), 26.f, Face.Foot, Face.Eaves, X))
		{
			SoilPipe(Kit, Face, X - 14.f);
		}
		if (Take(Face, At(Face, 0.28f), 24.f, Face.Foot, 75.f, X))
		{
			Waste(Kit, Face, X);
		}
		if (Take(Face, At(Face, 0.3f), 16.f, 196.f, 226.f, X))
		{
			Flue(Kit, Face, X, 210.f);
		}
		if (Take(Face, At(Face, 0.8f), 58.f, Face.Foot, 116.f, X))
		{
			TapAndHose(Kit, Face, X - 30.f);
		}
		if (Take(Face, At(Face, 0.62f), 13.f, 190.f, Face.Eaves, X))
		{
			BulkheadLamp(Kit, Face, X, 214.f);
		}
		if (Take(Face, At(Face, 0.9f), 18.f, 196.f, 232.f, X))
		{
			Louvre(Kit, Face, X, 214.f, 28.f, 28.f, EMapSurface::PaintWhite);
		}
		Bricks({ 0.4f, 0.68f }, 64.f);
		Cable(Kit, Face, Face.Min + 60.f, Face.Max - 40.f, Line);
		break;
	case ERole::HouseEnd:
		if (Take(Face, At(Face, 0.22f), 24.f, Face.Foot, Face.Eaves, X))
		{
			MeterBox(Kit, Face, X, 138.f);
			Cable(Kit, Face, X + 15.f, Face.Max - 34.f, Line);
		}
		if (Take(Face, At(Face, 0.78f), 13.f, 190.f, Face.Eaves, X))
		{
			BulkheadLamp(Kit, Face, X, 214.f);
		}
		if (Take(Face, At(Face, 0.6f), 18.f, 196.f, 232.f, X))
		{
			Louvre(Kit, Face, X, 214.f, 28.f, 28.f, EMapSurface::PaintWhite);
		}
		Bricks({ 0.45f, 0.86f }, 64.f);
		break;
	case ERole::ShopBack:
		if (Take(Face, At(Face, 0.2f), 30.f, 195.f, Face.Eaves + 60.f, X))
		{
			Duct(Kit, Face, X);
		}
		if (Take(Face, At(Face, 0.84f), 38.f, Face.Foot, Face.Eaves, X))
		{
			SwitchCabinet(Kit, Face, X, 132.f);
		}
		if (Take(Face, At(Face, 0.65f), 26.f, Face.Foot, Face.Eaves, X))
		{
			SoilPipe(Kit, Face, X - 14.f);
		}
		if (Take(Face, At(Face, 0.4f), 13.f, 200.f, 240.f, X))
		{
			BulkheadLamp(Kit, Face, X, 226.f);
		}
		Cable(Kit, Face, At(Face, 0.4f), At(Face, 0.8f), 296.f);
		Bricks({ 0.1f, 0.5f }, 74.f);
		break;
	case ERole::ShopEnd:
		if (Take(Face, At(Face, 0.3f), 24.f, Face.Foot, Face.Eaves, X))
		{
			MeterBox(Kit, Face, X, 140.f);
		}
		if (Take(Face, At(Face, 0.72f), 26.f, Face.Foot, Face.Eaves, X))
		{
			Pipe(Kit, Face, EMapSurface::PaintBlack, X, Face.Foot - 8.f, Face.Eaves + 40.f, 9.f, 3.f);
		}
		if (Take(Face, At(Face, 0.55f), 26.f, 190.f, 240.f, X))
		{
			Louvre(Kit, Face, X, 214.f, 44.f, 44.f, EMapSurface::Metal);
		}
		if (Take(Face, At(Face, 0.16f), 13.f, 200.f, 240.f, X))
		{
			BulkheadLamp(Kit, Face, X, 226.f);
		}
		Cable(Kit, Face, At(Face, 0.08f), At(Face, 0.92f), 300.f);
		Bricks({ 0.2f, 0.5f, 0.86f }, 74.f);
		break;
	case ERole::BarnFront:
		if (Take(Face, At(Face, 0.94f), 36.f, Face.Foot, 190.f, X))
		{
			SwitchCabinet(Kit, Face, X, 128.f);
		}
		if (Take(Face, At(Face, 0.5f), 20.f, 380.f, 430.f, X))
		{
			FloodLight(Kit, Face, X, 404.f);
		}
		Cable(Kit, Face, At(Face, 0.06f), At(Face, 0.94f), Face.Eaves - 22.f);
		break;
	case ERole::BarnBack:
		if (Take(Face, At(Face, 0.18f), 46.f, 250.f, 345.f, X))
		{
			Louvre(Kit, Face, X, 298.f, 84.f, 84.f, EMapSurface::Galvanised);
		}
		if (Take(Face, At(Face, 0.82f), 46.f, 250.f, 345.f, X))
		{
			Louvre(Kit, Face, X, 298.f, 84.f, 84.f, EMapSurface::Galvanised);
		}
		if (Take(Face, At(Face, 0.34f), 34.f, Face.Foot, 160.f, X))
		{
			HoseReel(Kit, Face, X, 118.f);
		}
		if (Take(Face, At(Face, 0.62f), 13.f, 215.f, 250.f, X))
		{
			BulkheadLamp(Kit, Face, X, 232.f);
		}
		Cable(Kit, Face, At(Face, 0.05f), At(Face, 0.95f), Face.Eaves - 22.f);
		break;
	case ERole::BarnEnd:
		if (Take(Face, At(Face, 0.2f), 36.f, Face.Foot, 190.f, X))
		{
			MeterBox(Kit, Face, X, 138.f);
		}
		if (Take(Face, At(Face, 0.84f), 30.f, 190.f, 250.f, X))
		{
			Louvre(Kit, Face, X, 220.f, 54.f, 54.f, EMapSurface::Galvanised);
		}
		if (Take(Face, At(Face, 0.72f), 34.f, Face.Foot, 160.f, X))
		{
			HoseReel(Kit, Face, X, 118.f);
		}
		break;
	case ERole::ShedSide:
		if (Take(Face, At(Face, 0.8f), 13.f, 175.f, FMath::Min(Face.Eaves, 215.f), X))
		{
			BulkheadLamp(Kit, Face, X, FMath::Min(Face.Eaves - 22.f, 196.f));
		}
		if (Take(Face, At(Face, 0.2f), 20.f, 150.f, 190.f, X))
		{
			Louvre(Kit, Face, X, 170.f, 32.f, 26.f, EMapSurface::Galvanised);
		}
		break;
	}
}

void IronveilMapFittings::StairHouse(FIronveilMapKit& Kit, const FMapFrame& In, const FBox2D& Walls, float Foot, float Height, float DoorX, float DoorWidth, float DoorTop, EMapSurface Band,
	EMapSurface DoorLook)
{
	using namespace IronveilMapFittingsDetail;
	const float Top = Foot + Height;
	// The sides in a frame turned a quarter: along it the building's Y, its own Y the building's -X.
	const FMapFrame Turned = In.Child(FVector::ZeroVector, 90.f);
	auto Of = [&](const FMapFrame& Frame, double FaceY, float Outward, double Min, double Max)
	{
		FFace Face;
		Face.In = Frame;
		Face.FaceY = static_cast<float>(FaceY);
		Face.Outward = Outward;
		Face.Min = static_cast<float>(Min);
		Face.Max = static_cast<float>(Max);
		Face.Foot = Foot;
		Face.Eaves = Top;
		return Face;
	};
	const FFace Front = Of(In, Walls.Min.Y, -1.f, Walls.Min.X, Walls.Max.X);
	const FFace Back = Of(In, Walls.Max.Y, 1.f, Walls.Min.X, Walls.Max.X);
	const FFace Sides[] = { Of(Turned, -Walls.Min.X, 1.f, Walls.Min.Y, Walls.Max.Y), Of(Turned, -Walls.Max.X, -1.f, Walls.Min.Y, Walls.Max.Y) };
	const FFace* const All[] = { &Front, &Back, &Sides[0], &Sides[1] };
	for (const FFace* Face : All)
	{
		const float Middle = (Face->Min + Face->Max) * 0.5f;
		const float Span = Face->Max - Face->Min;
		OnFace(Kit, *Face, Band, Middle, 1.5f, Top - 9.f, Span + 6.f, 3.f, 18.f);
		for (const float End : { -1.f, 1.f })
		{
			OnFace(Kit, *Face, Band, Middle + End * (Span * 0.5f - 11.f), 1.f, Foot + Height * 0.5f - 9.f, 24.f, 2.f, Height - 18.f);
		}
		// The slab's edge capped in zinc, with a drip clear of the wall.
		OnFace(Kit, *Face, EMapSurface::Galvanised, Middle, 26.f, Top + 11.f, Span + 54.f, 2.f, 23.f);
	}
	// The roof's felt dressed up the walls, but for the doorway and the back, which goes on down as the building's own.
	for (const FFace& Side : Sides)
	{
		OnFace(Kit, Side, EMapSurface::ConcreteDark, (Side.Min + Side.Max) * 0.5f - 12.f, 2.f, Foot + 12.f, Side.Max - Side.Min - 24.f, 4.f, 24.f);
		Louvre(Kit, Side, (Side.Min + Side.Max) * 0.5f + 40.f, Foot + 188.f, 96.f, 58.f, EMapSurface::Galvanised);
	}
	const float DoorMin = DoorX - DoorWidth * 0.5f;
	const float DoorMax = DoorX + DoorWidth * 0.5f;
	for (const FVector2f& Run : { FVector2f(Front.Min, DoorMin), FVector2f(DoorMax, Front.Max) })
	{
		if (Run.Y - Run.X > 4.f)
		{
			OnFace(Kit, Front, EMapSurface::ConcreteDark, (Run.X + Run.Y) * 0.5f, 2.f, Foot + 12.f, Run.Y - Run.X, 4.f, 24.f);
		}
	}
	{
		FWindow High;
		High.Frame = EMapSurface::ConcreteDark;
		High.Lights = 3;
		High.Bars = 1;
		BlindWindow(Kit, In, High, (Back.Min + Back.Max) * 0.5f, 132.f, Foot + 128.f, Foot + 206.f, Back.FaceY, Back.Outward);
	}
	{
		// A sliding door, run back along the wall on the doorway's wide side: a leaf on hinges would stand in the way out.
		const float Way = DoorX > (Front.Min + Front.Max) * 0.5f ? -1.f : 1.f;
		const float Leaf = FMath::Min(DoorWidth + 6.f, (Way < 0.f ? DoorMin - Front.Min : Front.Max - DoorMax) - 4.f);
		const float At = DoorX + Way * (DoorWidth * 0.5f + Leaf * 0.5f + 2.f);
		OnFace(Kit, Front, DoorLook, At, 8.f, Foot + DoorTop * 0.5f + 4.f, Leaf, 3.f, DoorTop);
		for (const float Z : { 16.f, DoorTop * 0.5f, DoorTop - 10.f })
		{
			OnFace(Kit, Front, DoorLook, At, 10.2f, Foot + Z + 2.f, Leaf - 1.f, 2.f, 12.f);
		}
		for (const float End : { -1.f, 1.f })
		{
			OnFace(Kit, Front, DoorLook, At + End * (Leaf * 0.5f - 5.f), 10.4f, Foot + DoorTop * 0.5f + 4.f, 10.f, 2.2f, DoorTop - 1.f);
			OnFace(Kit, Front, EMapSurface::PaintBlack, At + End * Leaf * 0.32f, 9.5f, Foot + DoorTop + 9.f, 5.f, 3.f, 16.f);
		}
		OnFace(Kit, Front, EMapSurface::PaintBlack, At - Way * (Leaf * 0.5f - 13.f), 13.f, Foot + 104.f, 3.f, 4.f, 26.f);
		const float RailFrom = At + Way * Leaf * 0.5f;
		const float RailTo = DoorX - Way * DoorWidth * 0.5f;
		OnFace(Kit, Front, EMapSurface::PaintBlack, (RailFrom + RailTo) * 0.5f, 6.f, Foot + DoorTop + 17.f, FMath::Abs(RailFrom - RailTo), 6.f, 5.f);
		OnFace(Kit, Front, EMapSurface::Galvanised, (RailFrom + RailTo) * 0.5f, 9.f, Foot + DoorTop + 23.f, FMath::Abs(RailFrom - RailTo) + 8.f, 18.f, 2.f, -10.f);
		BulkheadLamp(Kit, Front, DoorX, Foot + DoorTop + 44.f);
	}
	// On its slab: the flue that serves the flat's stove, and an aerial stayed to the corner.
	const float Slab = Top + 20.f;
	const FVector2D Stack(FMath::Lerp(Walls.Min.X, Walls.Max.X, 0.24), Walls.Max.Y - 70.0);
	Kit.Cylinder(EMapSurface::ConcreteDark, In.World(FVector(Stack, Slab + 5.0)), 34.f, 10.f, In.Rotation(), EMapCollision::None, EMapCull::Prop);
	Kit.Cylinder(EMapSurface::Galvanised, In.World(FVector(Stack, Slab + 48.0)), 17.f, 90.f, In.Rotation(), EMapCollision::None, EMapCull::Prop);
	Kit.Cylinder(EMapSurface::PaintBlack, In.World(FVector(Stack, Slab + 104.0)), 28.f, 5.f, In.Rotation(), EMapCollision::None, EMapCull::Prop);
	Kit.Cylinder(EMapSurface::PaintBlack, In.World(FVector(Stack, Slab + 97.0)), 11.f, 12.f, In.Rotation(), EMapCollision::None, EMapCull::Prop);
	const FVector Mast(Walls.Max.X - 34.0, Walls.Max.Y - 40.0, Slab);
	Kit.Cylinder(EMapSurface::Galvanised, In.World(Mast + FVector(0.0, 0.0, 115.0)), 5.f, 230.f, In.Rotation(), EMapCollision::None, EMapCull::Prop);
	const FMapFrame Aerial = In.Child(Mast + FVector(0.0, 0.0, 218.0), 24.f);
	Kit.Box(Aerial, EMapSurface::Galvanised, FVector(18.0, 0.0, 0.0), FVector(150.0, 4.0, 4.0), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
	for (int32 Rod = 0; Rod < 7; ++Rod)
	{
		Kit.Box(Aerial, EMapSurface::Galvanised, FVector(-52.0 + Rod * 23.0, 0.0, 3.0), FVector(3.6, 84.0 - Rod * 7.0, 1.4), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
	}
}

void IronveilMapFittings::Stock(FIronveilMapKit& Kit, const FMapFrame& In, int32 Kind, const FVector& Local, float Yaw, float Scale)
{
	using namespace IronveilMapFittingsDetail;
	UStaticMesh* Mesh = StockMeshes[FMath::Abs(Kind) % StockKinds];
	if (Mesh)
	{
		Kit.Clump(Mesh, FTransform(In.Rotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(Yaw))), In.World(Local), FVector(Scale)), EMapCull::Prop, false);
	}
}

UStaticMesh* IronveilMapFittings::Goods(int32 Variant)
{
	using namespace IronveilMapFittingsDetail;
	return GoodsMeshes[FMath::Clamp(Variant, 0, GoodsKinds - 1)];
}

void IronveilMapFittings::Awning(FIronveilMapKit& Kit, const FMapFrame& In, float X0, float X1, float FaceY, float Outward, float Z, float Out, EMapSurface Stripe)
{
	const float Fall = Out * 0.34f;
	const float Slope = FMath::Atan2(Fall, Out);
	const float Length = FMath::Sqrt(Out * Out + Fall * Fall);
	const FQuat Tilt(FVector::ForwardVector, -Outward * Slope);
	const int32 Strips = FMath::Max(4, FMath::RoundToInt((X1 - X0) / 28.f));
	const float Wide = (X1 - X0) / Strips;
	for (int32 Strip = 0; Strip < Strips; ++Strip)
	{
		const EMapSurface Look = Strip % 2 == 0 ? Stripe : EMapSurface::PlasterCream;
		const float X = X0 + Wide * (Strip + 0.5f);
		Kit.Box(In, Look, FVector(X, FaceY + Outward * (Out * 0.5f + 4.f), Z - Fall * 0.5f), FVector(Wide, Length, 1.f), Tilt, EMapCollision::None, EMapCull::Prop);
		// The valance hanging from the front bar, each strip's foot a different height by a finger, as scallops read.
		Kit.Box(In, Look, FVector(X, FaceY + Outward * (Out + 4.5f), Z - Fall - 8.f), FVector(Wide - 0.3f, 1.f, Strip % 2 == 0 ? 16.f : 17.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
	}
	auto Rod = [&](const FVector& A, const FVector& B, float Diameter, EMapSurface Look)
	{
		const FVector Along = B - A;
		Kit.Cylinder(Look, In.World((A + B) * 0.5), Diameter, static_cast<float>(Along.Size()), In.Rotation(FQuat::FindBetweenNormals(FVector::UpVector, Along.GetSafeNormal())), EMapCollision::None,
			EMapCull::Prop);
	};
	Kit.Box(In, EMapSurface::Metal, FVector((X0 + X1) * 0.5f, FaceY + Outward * 6.f, Z + 5.f), FVector(X1 - X0 + 10.f, 12.f, 12.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
	Rod(FVector(X0 - 2.f, FaceY + Outward * (Out + 3.f), Z - Fall), FVector(X1 + 2.f, FaceY + Outward * (Out + 3.f), Z - Fall), 3.6f, EMapSurface::Metal);
	const int32 Arms = FMath::Max(2, FMath::RoundToInt((X1 - X0) / 280.f) + 1);
	for (int32 Arm = 0; Arm < Arms; ++Arm)
	{
		const float X = FMath::Lerp(X0 + 6.f, X1 - 6.f, static_cast<float>(Arm) / (Arms - 1));
		const FVector Elbow(X, FaceY + Outward * Out * 0.52f, Z - Fall * 0.52f - 9.f);
		Rod(FVector(X, FaceY + Outward * 4.f, Z - 14.f), Elbow, 3.f, EMapSurface::Metal);
		Rod(Elbow, FVector(X, FaceY + Outward * (Out + 1.f), Z - Fall - 2.f), 3.f, EMapSurface::Metal);
	}
}
