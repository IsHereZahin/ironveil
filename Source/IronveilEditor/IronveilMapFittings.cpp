#include "IronveilMapFittings.h"

#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapFurniture.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMapWallArt.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"

// Helpers in a named namespace: the editor module builds in unity mode, where the map's other files keep helpers of
// the same names.
namespace IronveilMapFittingsDetail
{
	using namespace IronveilMapFittings;

	constexpr int32 StockKinds = 4;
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

	/**
	 * Keeps the shoulder camera out of what stands Out off a face: between a reel's two sides or in a cabinet's door it had
	 * a quarter of the picture full of them (movement review 6). Players and shots pass as before.
	 */
	void KeepCameraOff(FIronveilMapKit& Kit, const FFace& Face, float X, float Z, float SizeX, float Out, float SizeZ)
	{
		Kit.CameraSolid(Face.In, FVector(X, Face.FaceY + Face.Outward * Out * 0.5f, Z), FVector(SizeX, Out, SizeZ));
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
		KeepCameraOff(Kit, Face, X, Z, 64.f, 27.f, 88.f);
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
		KeepCameraOff(Kit, Face, X, Z, 58.f, 25.f, 58.f);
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
		KeepCameraOff(Kit, Face, X, (208.f + Top) * 0.5f, 42.f, 49.f, Top - 208.f);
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

	/** The goods' sheet (Tools/BuildFurniture.py goods): four by four cells, thirteen labels, two of skins and one of plain stuffs. */
	constexpr int32 LabelCells = 4;
	constexpr int32 SkinCell = 13;
	constexpr int32 PlainCell = 15;

	/** The plain stuffs of the last cell, in its order. */
	enum class EStuff : uint8
	{
		GreenGlass, BrownGlass, ClearGlass, BlueGlass,
		GoldFoil, RedFoil, Tinplate, WhiteCap,
		BlackCap, RedCap, CreamCap, Honey,
		Lemon, Jam, Card, CrateWood,
	};

	enum class EForm : uint8 { Tin, Bottle, Jar, Pack, Bag };

	/** What the shop sells: a label, how it is packed and its real size (cm): a turned thing's Wide is its diameter. */
	struct FProduct
	{
		EForm Form = EForm::Pack;
		float Wide = 10.f;
		float Deep = 6.f;
		float Tall = 15.f;
		EStuff Body = EStuff::Card;
		EStuff Cap = EStuff::Tinplate;
	};

	/** By their labels' cells. */
	const FProduct Products[] = {
		{ EForm::Tin, 7.4f, 7.4f, 10.8f, EStuff::Tinplate, EStuff::Tinplate },
		{ EForm::Tin, 7.4f, 7.4f, 10.8f, EStuff::Tinplate, EStuff::Tinplate },
		{ EForm::Tin, 9.8f, 9.8f, 11.8f, EStuff::Tinplate, EStuff::Tinplate },
		{ EForm::Pack, 13.f, 6.5f, 20.f, EStuff::Card, EStuff::Card },
		{ EForm::Pack, 10.f, 7.f, 11.5f, EStuff::Card, EStuff::Card },
		{ EForm::Bag, 10.f, 6.5f, 15.f, EStuff::CreamCap, EStuff::CreamCap },
		{ EForm::Pack, 15.f, 6.f, 22.f, EStuff::Card, EStuff::Card },
		{ EForm::Pack, 17.f, 6.f, 11.f, EStuff::Card, EStuff::Card },
		{ EForm::Bottle, 6.8f, 6.8f, 25.f, EStuff::Lemon, EStuff::RedCap },
		{ EForm::Bottle, 7.2f, 7.2f, 24.f, EStuff::Jam, EStuff::WhiteCap },
		{ EForm::Bottle, 6.2f, 6.2f, 20.f, EStuff::BrownGlass, EStuff::GoldFoil },
		{ EForm::Jar, 7.6f, 7.6f, 10.5f, EStuff::Honey, EStuff::GoldFoil },
		{ EForm::Jar, 7.f, 7.f, 11.5f, EStuff::Jam, EStuff::RedCap },
	};

	/** How finely shelf goods are modelled: each thing turned and labelled, each thing plainly, or each run of them one block. */
	enum class EGoods : uint8
	{
		Near,
		Middle,
		Far,
	};

	FVector2f LabelAt(int32 Cell, float U, float V)
	{
		return FVector2f((Cell % LabelCells + FMath::Lerp(0.01f, 0.99f, U)) / LabelCells, (Cell / LabelCells + FMath::Lerp(0.01f, 0.99f, V)) / LabelCells);
	}

	FVector2f StuffAt(EStuff Stuff, float U = 0.5f, float V = 0.5f)
	{
		const int32 Index = static_cast<int32>(Stuff);
		return LabelAt(PlainCell, (Index % 4 + FMath::Lerp(0.08f, 0.92f, U)) * 0.25f, (Index / 4 + FMath::Lerp(0.08f, 0.92f, V)) * 0.25f);
	}

	FLinearColor Shade(float Tone)
	{
		return FLinearColor(FVector(FMath::Pow(Tone, 2.2f)));
	}

	void Face(FIronveilMeshBuilder& Mesh, const FVector3f& Middle, const FVector3f& Right, const FVector3f& Up, const FVector3f& Normal, float ToneLow, float ToneHigh, TFunctionRef<FVector2f(float, float)> UVAt)
	{
		int32 Corners[4];
		for (int32 Corner = 0; Corner < 4; ++Corner)
		{
			const float A = Corner == 1 || Corner == 2 ? 1.f : -1.f;
			const float B = Corner >= 2 ? 1.f : -1.f;
			Corners[Corner] = Mesh.AddVertex(Middle + Right * A + Up * B, Normal, Shade(B < 0.f ? ToneLow : ToneHigh), UVAt((A + 1.f) * 0.5f, (1.f - B) * 0.5f));
			Mesh.SetTangent(Corners[Corner], Right.GetSafeNormal());
		}
		Mesh.AddQuad(0, Corners[0], Corners[1], Corners[2], Corners[3], Normal);
	}

	/** A pack: its label on its front (-Y) and back, its ends the same print drawn narrow, its top plain; Repeat labels side by side stand for a run of them. */
	void Pack(FIronveilMeshBuilder& Mesh, const FVector3f& Foot, const FVector3f& Size, int32 Cell, float Turn, float Tone, int32 Repeat = 1, bool bFrontOnly = false)
	{
		const FQuat4f Rotation(FVector3f::UpVector, FMath::DegreesToRadians(Turn));
		const FVector3f Half = Size * 0.5f;
		const FVector3f Centre(0.f, 0.f, Half.Z);
		for (int32 Side = 0; Side < 4; ++Side)
		{
			if (bFrontOnly && Side > 0)
			{
				break;
			}
			const FQuat4f Quarter(FVector3f::UpVector, HALF_PI * Side);
			const FVector3f Normal = Quarter.RotateVector(FVector3f(0.f, -1.f, 0.f));
			// The engine's X runs from right to left as a face is looked at, so print set out along it reads mirrored.
			const FVector3f Right = Quarter.RotateVector(FVector3f(-1.f, 0.f, 0.f));
			const bool bEnd = Side == 1 || Side == 3;
			const float Out = bEnd ? Half.X : Half.Y;
			const float Across = bEnd ? Half.Y : Half.X;
			const int32 Count = bEnd ? 1 : Repeat;
			for (int32 Part = 0; Part < Count; ++Part)
			{
				const float Wide = Across / Count;
				const FVector3f Middle = Centre + Normal * Out + Right * (Wide * (2 * Part + 1) - Across);
				Face(Mesh, Foot + Rotation.RotateVector(Middle), Rotation.RotateVector(Right * (Wide - (Count > 1 ? 0.2f : 0.f))), FVector3f::UpVector * Half.Z, Rotation.RotateVector(Normal), Tone * (bEnd ? 0.5f : 0.62f),
					Tone * (bEnd ? 0.84f : 1.f), [&](float U, float V) { return LabelAt(Cell, bEnd ? 0.02f + 0.05f * U : U, V); });
			}
		}
		Face(Mesh, Foot + FVector3f(0.f, 0.f, Size.Z), Rotation.RotateVector(FVector3f(-Half.X, 0.f, 0.f)), Rotation.RotateVector(FVector3f(0.f, Half.Y, 0.f)), FVector3f::UpVector, Tone * 0.9f, Tone * 0.7f,
			[&](float U, float V) { return LabelAt(Cell, 0.03f + 0.04f * U, 0.03f + 0.03f * V); });
	}

	/** A paper bag: its sides drawn in to a folded top. */
	void Bag(FIronveilMeshBuilder& Mesh, const FVector3f& Foot, const FVector3f& Size, int32 Cell, float Turn, float Tone)
	{
		const FQuat4f Rotation(FVector3f::UpVector, FMath::DegreesToRadians(Turn));
		struct FRow { float X, Y, Z, V, Shade; };
		const FRow Rows[] = { { 0.48f, 0.46f, 0.f, 1.f, 0.55f }, { 0.5f, 0.5f, 0.3f, 0.7f, 0.85f }, { 0.49f, 0.46f, 0.8f, 0.24f, 1.f }, { 0.47f, 0.12f, 1.f, 0.05f, 1.f } };
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const FQuat4f Quarter(FVector3f::UpVector, HALF_PI * Side);
			const bool bEnd = Side == 1 || Side == 3;
			for (int32 Row = 0; Row < 3; ++Row)
			{
				int32 Corners[4];
				FVector3f Points[4];
				for (int32 Corner = 0; Corner < 4; ++Corner)
				{
					const FRow& At = Rows[Row + (Corner >= 2 ? 1 : 0)];
					const float Out = bEnd ? At.X * Size.X : At.Y * Size.Y;
					const float Across = bEnd ? At.Y * Size.Y : At.X * Size.X;
					Points[Corner] = Rotation.RotateVector(Quarter.RotateVector(FVector3f((Corner == 1 || Corner == 2 ? -1.f : 1.f) * Across, -Out, 0.f))) + FVector3f(0.f, 0.f, At.Z * Size.Z);
				}
				const FVector3f Facing = Rotation.RotateVector(Quarter.RotateVector(FVector3f(0.f, -1.f, 0.f)));
				FVector3f Normal = FVector3f::CrossProduct(Points[1] - Points[0], Points[2] - Points[0]).GetSafeNormal();
				Normal = FVector3f::DotProduct(Normal, Facing) < 0.f ? -Normal : Normal;
				for (int32 Corner = 0; Corner < 4; ++Corner)
				{
					const FRow& At = Rows[Row + (Corner >= 2 ? 1 : 0)];
					const float U = Corner == 1 || Corner == 2 ? 1.f : 0.f;
					Corners[Corner] = Mesh.AddVertex(Foot + Points[Corner], Normal, Shade(Tone * At.Shade * (bEnd ? 0.8f : 1.f)), LabelAt(Cell, bEnd ? 0.02f + 0.05f * U : U, At.V));
					Mesh.SetTangent(Corners[Corner], (Points[1] - Points[0]).GetSafeNormal());
				}
				Mesh.AddQuad(0, Corners[0], Corners[1], Corners[2], Corners[3], Normal);
			}
		}
		Face(Mesh, Foot + FVector3f(0.f, 0.f, Size.Z), Rotation.RotateVector(FVector3f(-Size.X * 0.47f, 0.f, 0.f)), Rotation.RotateVector(FVector3f(0.f, Size.Y * 0.12f, 0.f)), FVector3f::UpVector, Tone, Tone,
			[&](float U, float V) { return LabelAt(Cell, 0.4f + 0.04f * U, 0.72f); });
	}

	/** A turned thing's ring: its radius, height, shade and what it is made of; Label over 0 to 1 is where the paper runs from this ring up to the next. */
	struct FRing
	{
		float R = 1.f;
		float Z = 0.f;
		float Tone = 1.f;
		EStuff Stuff = EStuff::Tinplate;
		bool bLabel = false;
		/** The bend at this ring is a corner, not a curve. */
		bool bHard = false;
	};

	/** A tin, a jar or a bottle turned about its foot; the label goes round it twice, once to the front. bFrontOnly leaves out the half to the back. */
	void Turned(FIronveilMeshBuilder& Mesh, const FVector3f& Foot, TConstArrayView<FRing> Rings, int32 Cell, int32 Sides, float Turn, float Tone, bool bFrontOnly = false)
	{
		auto Lean = [&Rings](int32 Ring) { return FVector2f(Rings[Ring + 1].Z - Rings[Ring].Z, Rings[Ring].R - Rings[Ring + 1].R).GetSafeNormal(); };
		for (int32 Ring = 0; Ring + 1 < Rings.Num(); ++Ring)
		{
			const FVector2f Own = Lean(Ring);
			const FVector2f Slopes[2] = { Ring > 0 && !Rings[Ring].bHard ? (Own + Lean(Ring - 1)).GetSafeNormal() : Own,
				Ring + 2 < Rings.Num() && !Rings[Ring + 1].bHard ? (Own + Lean(Ring + 1)).GetSafeNormal() : Own };
			const bool bLabel = Rings[Ring].bLabel;
			for (int32 Side = bFrontOnly ? Sides / 2 : 0; Side < Sides; ++Side)
			{
				int32 Corners[4];
				FVector3f Facing = FVector3f::ZeroVector;
				for (int32 Corner = 0; Corner < 4; ++Corner)
				{
					const int32 End = Corner >= 2 ? 1 : 0;
					const int32 Step = Side + (Corner == 1 || Corner == 2 ? 1 : 0);
					const float Angle = 2.f * PI * Step / Sides + Turn;
					const FVector3f Out(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
					const FVector3f Normal = (Out * Slopes[End].X + FVector3f::UpVector * Slopes[End].Y).GetSafeNormal();
					const FRing& At = Rings[Ring + End];
					// Half round is one label; its middle to the front and to the back. Mirrored: see Pack.
					const float U = static_cast<float>(Step - (Side >= Sides / 2 ? Sides / 2 : 0)) / (Sides / 2);
					Corners[Corner] = Mesh.AddVertex(Foot + Out * At.R + FVector3f(0.f, 0.f, At.Z), Normal, Shade(Tone * At.Tone), bLabel ? LabelAt(Cell, 1.f - U, 1.f - End) : StuffAt(Rings[Ring].Stuff, 0.5f, 0.5f));
					Mesh.SetTangent(Corners[Corner], FVector3f(Out.Y, -Out.X, 0.f));
					Facing += Normal;
				}
				Mesh.AddQuad(0, Corners[0], Corners[1], Corners[2], Corners[3], Facing);
			}
		}
		const FRing& Top = Rings.Last();
		if (Top.R > 0.4f)
		{
			const int32 Hub = Mesh.AddVertex(Foot + FVector3f(0.f, 0.f, Top.Z), FVector3f::UpVector, Shade(Tone * Top.Tone * 0.9f), StuffAt(Top.Stuff));
			int32 Rim = INDEX_NONE;
			for (int32 Side = 0; Side <= Sides; ++Side)
			{
				const float Angle = 2.f * PI * Side / Sides + Turn;
				const int32 Next = Mesh.AddVertex(Foot + FVector3f(FMath::Cos(Angle) * Top.R, FMath::Sin(Angle) * Top.R, Top.Z), FVector3f::UpVector, Shade(Tone * Top.Tone), StuffAt(Top.Stuff));
				if (Rim != INDEX_NONE)
				{
					Mesh.AddTriangle(0, Hub, Rim, Next, FVector3f::UpVector);
				}
				Rim = Next;
			}
		}
	}

	/** One of a product, its foot at Foot and its label to -Y. */
	void Sell(FIronveilMeshBuilder& Mesh, int32 Cell, const FVector3f& Foot, bool bNear, float Turn, float Tone)
	{
		const FProduct& Of = Products[Cell];
		const float R = Of.Wide * 0.5f;
		const float H = Of.Tall;
		// A label's middle falls a quarter round from where its half begins.
		const float Round = Turn * 0.35f;
		const int32 Sides = bNear ? 16 : 8;
		switch (Of.Form)
		{
		case EForm::Tin:
		{
			if (bNear)
			{
				const FRing Rings[] = { { R * 1.02f, 0.f, 0.5f, Of.Body, false, true }, { R * 1.02f, 0.45f, 0.55f, Of.Body, false, true }, { R, 0.5f, 0.62f, Of.Body, true, true }, { R, H - 0.5f, 1.f, Of.Body, false, true },
					{ R * 1.02f, H - 0.45f, 0.9f, Of.Cap, false, true }, { R * 1.02f, H, 1.f, Of.Cap, false, true }, { R * 0.94f, H, 1.f, Of.Cap, false, true }, { R * 0.92f, H - 0.35f, 0.8f, Of.Cap, false, true } };
				Turned(Mesh, Foot, Rings, Cell, Sides, Round, Tone);
				return;
			}
			const FRing Rings[] = { { R, 0.f, 0.6f, Of.Body, true, true }, { R, H, 1.f, Of.Cap, false, true } };
			Turned(Mesh, Foot, Rings, Cell, Sides, Round, Tone);
			return;
		}
		case EForm::Jar:
		{
			if (bNear)
			{
				const FRing Rings[] = { { R * 0.9f, 0.f, 0.5f, Of.Body, false, true }, { R, H * 0.07f, 0.6f, Of.Body, false, false }, { R, H * 0.18f, 0.75f, Of.Body, true, true }, { R, H * 0.64f, 1.f, Of.Body, false, true },
					{ R * 0.97f, H * 0.74f, 0.9f, Of.Body, false, false }, { R * 0.84f, H * 0.82f, 0.8f, Of.Body, false, false }, { R * 0.9f, H * 0.83f, 0.7f, Of.Cap, false, true }, { R * 0.9f, H * 0.98f, 1.f, Of.Cap, false, true },
					{ R * 0.84f, H, 1.f, Of.Cap, false, true } };
				Turned(Mesh, Foot, Rings, Cell, Sides, Round, Tone);
				return;
			}
			const FRing Rings[] = { { R, 0.f, 0.55f, Of.Body, false, true }, { R, H * 0.18f, 0.75f, Of.Body, true, true }, { R, H * 0.64f, 1.f, Of.Body, false, true }, { R * 0.88f, H * 0.83f, 0.8f, Of.Cap, false, true },
				{ R * 0.88f, H, 1.f, Of.Cap, false, true } };
			Turned(Mesh, Foot, Rings, Cell, Sides, Round, Tone);
			return;
		}
		case EForm::Bottle:
		{
			if (bNear)
			{
				const FRing Rings[] = { { R * 0.88f, 0.f, 0.4f, Of.Body, false, true }, { R, H * 0.04f, 0.5f, Of.Body, false, false }, { R, H * 0.15f, 0.7f, Of.Body, true, true }, { R, H * 0.49f, 1.f, Of.Body, false, true },
					{ R * 0.98f, H * 0.56f, 0.95f, Of.Body, false, false }, { R * 0.82f, H * 0.65f, 1.f, Of.Body, false, false }, { R * 0.5f, H * 0.75f, 1.f, Of.Body, false, false }, { R * 0.38f, H * 0.84f, 0.95f, Of.Body, false, true },
					{ R * 0.42f, H * 0.84f, 0.8f, Of.Cap, false, true }, { R * 0.4f, H * 0.985f, 1.f, Of.Cap, false, true }, { R * 0.33f, H, 1.f, Of.Cap, false, true } };
				Turned(Mesh, Foot, Rings, Cell, Sides, Round, Tone);
				return;
			}
			const FRing Rings[] = { { R, 0.f, 0.5f, Of.Body, false, true }, { R, H * 0.15f, 0.7f, Of.Body, true, true }, { R, H * 0.49f, 1.f, Of.Body, false, true }, { R * 0.92f, H * 0.6f, 0.95f, Of.Body, false, false },
				{ R * 0.4f, H * 0.78f, 1.f, Of.Body, false, false }, { R * 0.4f, H * 0.84f, 0.95f, Of.Cap, false, true }, { R * 0.4f, H, 1.f, Of.Cap, false, true } };
			Turned(Mesh, Foot, Rings, Cell, 6, Round, Tone);
			return;
		}
		case EForm::Bag:
			if (bNear)
			{
				Bag(Mesh, Foot, FVector3f(Of.Wide, Of.Deep, H), Cell, Turn * 5.f, Tone);
				return;
			}
			Pack(Mesh, Foot, FVector3f(Of.Wide, Of.Deep, H), Cell, Turn * 5.f, Tone);
			return;
		default:
			Pack(Mesh, Foot, FVector3f(Of.Wide, Of.Deep, H), Cell, Turn * 3.f, Tone);
		}
	}

	/** One of a product in the row behind the front one, half hidden by it: its own shape, drawn as plainly as passes there. */
	void Behind(FIronveilMeshBuilder& Mesh, int32 Cell, const FVector3f& Foot, bool bNear, float Turn, float Tone)
	{
		const FProduct& Of = Products[Cell];
		const float R = Of.Wide * 0.5f;
		const float H = Of.Tall;
		const int32 Sides = bNear ? 8 : 6;
		switch (Of.Form)
		{
		case EForm::Tin:
		{
			const FRing Rings[] = { { R, 0.f, 0.5f, Of.Body, true, true }, { R, H, 1.f, Of.Cap, false, true } };
			Turned(Mesh, Foot, Rings, Cell, Sides, Turn * 0.35f, Tone, true);
			return;
		}
		case EForm::Jar:
		{
			const FRing Rings[] = { { R, 0.f, 0.5f, Of.Body, true, true }, { R, H * 0.66f, 1.f, Of.Body, false, true }, { R * 0.88f, H * 0.83f, 0.8f, Of.Cap, false, true }, { R * 0.88f, H, 1.f, Of.Cap, false, true } };
			Turned(Mesh, Foot, Rings, Cell, Sides, Turn * 0.35f, Tone, true);
			return;
		}
		case EForm::Bottle:
		{
			const FRing Rings[] = { { R, 0.f, 0.5f, Of.Body, true, true }, { R, H * 0.52f, 1.f, Of.Body, false, false }, { R * 0.42f, H * 0.8f, 1.f, Of.Body, false, true }, { R * 0.4f, H * 0.84f, 0.95f, Of.Cap, false, true },
				{ R * 0.4f, H, 1.f, Of.Cap, false, true } };
			Turned(Mesh, Foot, Rings, Cell, Sides, Turn * 0.35f, Tone, true);
			return;
		}
		default:
			Pack(Mesh, Foot, FVector3f(Of.Wide, Of.Deep, H), Cell, 0.f, Tone, 1, true);
		}
	}

	/** A plain board of the shelving or a crate, its grain along its longest side. */
	void PlainBoard(FIronveilMeshBuilder& Mesh, const FVector3f& Center, const FVector3f& Half, float Tone, EStuff Stuff = EStuff::CrateWood)
	{
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			for (const float Sign : { -1.f, 1.f })
			{
				FVector3f Normal = FVector3f::ZeroVector;
				Normal[Axis] = Sign;
				const int32 One = (Axis + 1) % 3;
				const int32 Two = (Axis + 2) % 3;
				const int32 Long = Half[One] > Half[Two] ? One : Two;
				const int32 Short = Long == One ? Two : One;
				FVector3f Right = FVector3f::ZeroVector;
				FVector3f Up = FVector3f::ZeroVector;
				Right[Long] = Half[Long];
				Up[Short] = Half[Short];
				const float Lit = Tone * (Axis == 2 ? (Sign > 0.f ? 1.f : 0.5f) : 0.85f);
				Face(Mesh, Center + Normal * Half, Right, Up, Normal, Lit, Lit, [Stuff](float U, float V) { return StuffAt(Stuff, U, V); });
			}
		}
	}

	/** Skins of the sheet's fourteenth and fifteenth cells. */
	enum class ESkin : uint8 { Apple, Orange, Potato, Leaf };

	/** A fruit or a root: a ball a little out of round, drawn in at its stalk, its skin wrapped round it. */
	void Fruit(FIronveilMeshBuilder& Mesh, const FVector3f& Center, float Radius, ESkin Skin, const FQuat4f& Turn, bool bNear, float Tone)
	{
		const int32 Around = bNear ? 9 : 5;
		const int32 Rows = bNear ? 6 : 3;
		const FVector3f Stretch = Skin == ESkin::Potato ? FVector3f(1.35f, 0.92f, 0.84f) : (Skin == ESkin::Apple ? FVector3f(1.f, 1.f, 0.9f) : FVector3f(1.f, 1.f, 0.96f));
		const int32 Which = static_cast<int32>(Skin);
		TArray<int32> Grid;
		TArray<FVector3f> Points;
		for (int32 Row = 0; Row <= Rows; ++Row)
		{
			const float Down = PI * Row / Rows;
			for (int32 Step = 0; Step <= Around; ++Step)
			{
				const float Angle = 2.f * PI * Step / Around;
				FVector3f Way(FMath::Sin(Down) * FMath::Cos(Angle), FMath::Sin(Down) * FMath::Sin(Angle), FMath::Cos(Down));
				FVector3f Point = Way * Stretch * Radius;
				Point.Z -= Skin == ESkin::Apple ? Radius * 0.24f * FMath::Exp(-FMath::Square(Down / 0.42f)) : 0.f;
				Way = Turn.RotateVector((Way / Stretch).GetSafeNormal());
				Point = Turn.RotateVector(Point);
				// Darker toward its underside, where its neighbours stand round it.
				const float Lit = Tone * FMath::Lerp(0.42f, 1.f, FMath::SmoothStep(-0.7f, 0.5f, Point.Z / Radius));
				Points.Add(Point);
				Grid.Add(Mesh.AddVertex(Center + Point, Way, Shade(Lit), LabelAt(SkinCell + Which / 2, (Which % 2 + FMath::Lerp(0.04f, 0.96f, static_cast<float>(Step) / Around)) * 0.5f, FMath::Lerp(0.03f, 0.97f, static_cast<float>(Row) / Rows))));
			}
		}
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			for (int32 Step = 0; Step < Around; ++Step)
			{
				const int32 A = Row * (Around + 1) + Step;
				const int32 B = A + Around + 1;
				const FVector3f Facing = Points[A] + Points[B + 1];
				if (Row > 0)
				{
					Mesh.AddTriangle(0, Grid[A], Grid[A + 1], Grid[B + 1], Facing);
				}
				if (Row + 1 < Rows)
				{
					Mesh.AddTriangle(0, Grid[A], Grid[B + 1], Grid[B], Facing);
				}
			}
		}
	}

	/** One shelf of goods from X0 to X1, its front row at Front, up to Gap tall: runs of one product each, tins and packets two high. */
	void ShelfRow(FIronveilMeshBuilder& Mesh, FRandomStream& Random, EGoods Detail, float X0, float X1, float Front, float Z, float Gap, float BottleShare, int32 LeastRun)
	{
		static const int32 Glasses[] = { 8, 9, 10, 11, 12, 8 };
		static const int32 Tins[] = { 0, 1, 2 };
		static const int32 Packets[] = { 3, 4, 5, 6, 7 };
		float X = X0;
		int32 Last = INDEX_NONE;
		while (X < X1 - 7.f)
		{
			// The same draws whatever the level, so nothing changes as a player nears.
			const int32 Run = Random.RandRange(LeastRun, LeastRun + 3);
			const float Sort = Random.FRand();
			const int32 Pick = Random.RandRange(0, 59);
			const float Spare = Random.FRand();
			const float Stack = Random.FRand();
			const bool bGlass = Sort < BottleShare;
			const bool bTins = !bGlass && Sort < BottleShare + (1.f - BottleShare) * 0.5f;
			int32 Cell = bGlass ? Glasses[Pick % UE_ARRAY_COUNT(Glasses)] : (bTins ? Tins[Pick % UE_ARRAY_COUNT(Tins)] : Packets[Pick % UE_ARRAY_COUNT(Packets)]);
			if (Cell == Last)
			{
				Cell = bGlass ? (Cell == 12 ? 8 : Cell + 1) : (bTins ? (Cell + 1) % 3 : (Cell == 7 ? 3 : Cell + 1));
			}
			Last = Cell;
			const FProduct& Of = Products[Cell];
			const float Wide = Of.Wide + 0.7f;
			const bool bTwoHigh = Of.Tall * 2.f < Gap - 2.f && Of.Form != EForm::Bag && Stack < 0.8f;
			const int32 Fits = FMath::Min(Run, FMath::FloorToInt((X1 - X) / Wide));
			float Tones[8];
			float Turns[8];
			bool bSold[8];
			for (int32 Item = 0; Item < 8; ++Item)
			{
				Tones[Item] = Random.FRandRange(0.86f, 1.f);
				Turns[Item] = Random.FRandRange(-1.f, 1.f);
				bSold[Item] = Random.FRand() < 0.07f;
			}
			if (Fits > 0)
			{
				const float RunWide = Wide * Fits;
				if (Detail == EGoods::Far)
				{
					Pack(Mesh, FVector3f(X + RunWide * 0.5f, Front + 6.f, Z), FVector3f(RunWide - 1.f, 16.f, (bTwoHigh ? 2.f : (Of.Form == EForm::Bottle ? 0.72f : 1.f)) * Of.Tall), Cell, 0.f, 0.86f, Fits, true);
				}
				for (int32 Item = 0; Item < Fits && Detail != EGoods::Far; ++Item)
				{
					// The row behind, in the front one's shade; here and there it has been reached for, and the shelf shows.
					const FVector3f Foot(X + Wide * (Item + 0.5f) + 0.5f * Turns[(Item + 2) % 8], Front + Of.Deep + 1.4f + 0.7f * Turns[(Item + 6) % 8], Z);
					const int32 High = bTwoHigh ? (Turns[(Item + 4) % 8] > 0.5f ? 1 : 2) : (Turns[(Item + 4) % 8] > 0.72f ? 0 : 1);
					for (int32 Level = 0; Level < High; ++Level)
					{
						Behind(Mesh, Cell, Foot + FVector3f(0.f, 0.f, Of.Tall * Level), Detail == EGoods::Near, Turns[(Item + 5) % 8], 0.66f * Tones[(Item + 3) % 8]);
					}
				}
				for (int32 Item = 0; Item < Fits && Detail != EGoods::Far; ++Item)
				{
					const FVector3f Foot(X + Wide * (Item + 0.5f), Front + 1.2f * Turns[(Item + 3) % 8], Z);
					const bool bLow = !bSold[Item] || bTwoHigh;
					if (bLow)
					{
						Sell(Mesh, Cell, Foot, Detail == EGoods::Near, Turns[Item], Tones[Item]);
					}
					if (bTwoHigh && !bSold[Item])
					{
						Sell(Mesh, Cell, Foot + FVector3f(0.4f * Turns[(Item + 5) % 8], 0.3f, Of.Tall), Detail == EGoods::Near, Turns[(Item + 1) % 8], Tones[(Item + 1) % 8]);
					}
				}
				X += RunWide;
			}
			else
			{
				X += 4.f;
			}
			X += 1.2f + 5.f * FMath::Max(Spare - 0.7f, 0.f);
		}
	}

	/** One 120 cm bay: Kind 0 a stand of tins and packs in steps, 1 shelves of bottles and jars, 2 crates of fruit under a shelf of packets, 3 the crates alone. */
	void BuildStock(FIronveilMeshBuilder& Mesh, int32 Kind, bool bNear)
	{
		const EGoods Detail = bNear ? EGoods::Near : EGoods::Middle;
		FRandomStream Random(400 + Kind);
		if (Kind == 0)
		{
			for (int32 Step = 0; Step < 3; ++Step)
			{
				const float Y = -14.f + Step * 14.f;
				const float Z = Step * 15.f;
				if (Step > 0)
				{
					PlainBoard(Mesh, FVector3f(0.f, Y + 1.f, Z * 0.5f), FVector3f(58.f, 7.5f, Z * 0.5f), 0.8f);
				}
				ShelfRow(Mesh, Random, Detail, -56.f, 56.f, Y - 2.f, Z, Step == 2 ? 30.f : 24.f, 0.12f, 3);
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
				PlainBoard(Mesh, FVector3f(0.f, 0.f, Shelf * 36.f + 1.f), FVector3f(58.f, 16.f, 1.f), 0.9f);
				ShelfRow(Mesh, Random, Detail, -56.f, 56.f, -9.f, Shelf * 36.f + 2.f, 33.f, Shelf == 1 ? 0.9f : 0.6f, 3);
			}
			return;
		}
		// Slatted crates heaped with fruit and roots, set a little askew.
		for (int32 Crate = 0; Crate < 3; ++Crate)
		{
			const float X = -39.f + Crate * 39.f;
			for (const float Side : { -1.f, 1.f })
			{
				for (const float Z : { 4.f, 9.4f })
				{
					PlainBoard(Mesh, FVector3f(X, Side * 16.f, Z), FVector3f(18.f, 0.6f, 2.3f), 0.95f);
				}
				PlainBoard(Mesh, FVector3f(X + Side * 17.6f, 0.f, 6.6f), FVector3f(0.7f, 15.6f, 5.6f), 0.85f);
				for (const float End : { -1.f, 1.f })
				{
					PlainBoard(Mesh, FVector3f(X + Side * 16.f, End * 14.4f, 7.f), FVector3f(1.1f, 1.1f, 7.f), 0.9f);
				}
			}
			PlainBoard(Mesh, FVector3f(X, 0.f, 7.f), FVector3f(17.f, 15.f, 0.5f), 0.3f);
			const ESkin Skin = Crate == 0 ? ESkin::Apple : (Crate == 1 ? ESkin::Orange : ESkin::Potato);
			const float Radius = Crate == 1 ? 3.9f : 3.7f;
			constexpr int32 Columns = 5;
			for (int32 Row = 0; Row < 4; ++Row)
			{
				for (int32 Column = 0; Column < Columns - Row % 2; ++Column)
				{
					const FVector3f Center(X - 13.6f + 6.8f * Column + 3.4f * (Row % 2) + Random.FRandRange(-0.6f, 0.6f), -11.4f + 7.4f * Row + Random.FRandRange(-0.5f, 0.5f), 11.f + Random.FRandRange(-0.6f, 1.6f));
					const FQuat4f Turn(FRotator3f(Random.FRandRange(-40.f, 40.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-40.f, 40.f)));
					Fruit(Mesh, Center, Radius * Random.FRandRange(0.9f, 1.06f), Skin, Turn, bNear, Random.FRandRange(0.82f, 1.f));
				}
			}
			for (int32 Extra = 0; Extra < 5; ++Extra)
			{
				const FVector3f Center(X + Random.FRandRange(-9.f, 9.f), Random.FRandRange(-8.f, 8.f), 16.6f + Random.FRandRange(-0.6f, 0.8f));
				const FQuat4f Turn(FRotator3f(Random.FRandRange(-60.f, 60.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-60.f, 60.f)));
				Fruit(Mesh, Center, Radius * Random.FRandRange(0.9f, 1.04f), Skin, Turn, bNear, Random.FRandRange(0.9f, 1.f));
			}
		}
		if (Kind == FruitCrates)
		{
			return;
		}
		PlainBoard(Mesh, FVector3f(0.f, 14.f, 46.f), FVector3f(58.f, 8.f, 1.f), 0.9f);
		ShelfRow(Mesh, Random, Detail, -56.f, 56.f, 10.f, 47.f, 24.f, 0.f, 3);
	}

	/** The goods on a gondola's four shelves (Tools/BuildFurniture.py), or on a drinks cooler's three. */
	void BuildGoods(FIronveilMeshBuilder& Mesh, int32 Variant, EGoods Detail)
	{
		FRandomStream Random(460 + Variant);
		if (Variant == IronveilMapFittings::CoolerGoods)
		{
			for (const float Z : { 21.8f, 66.8f, 111.8f })
			{
				ShelfRow(Mesh, Random, Detail, -34.f, 34.f, -19.f, Z, 42.f, 1.f, 3);
			}
			return;
		}
		constexpr float Tops[] = { 14.4f, 51.f, 86.f, 119.f };
		for (int32 Shelf = 0; Shelf < 4; ++Shelf)
		{
			ShelfRow(Mesh, Random, Detail, -57.f, 57.f, Shelf == 0 ? -14.f : -8.f, Tops[Shelf], 33.f, Shelf == 3 ? 0.55f : (Shelf == 0 ? 0.1f : 0.35f), 3);
		}
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Curtains.

	constexpr float CurtainWide = 33.f;
	constexpr float CurtainFall = 196.f;

	/**
	 * The cloths a home's curtains are cut from, by the look its building names. The blue one is nearly grey: the light that
	 * falls on a curtain is the sky's, and a dye that is blue by itself hung in the window as royal blue (2026-12-25).
	 */
	struct FCurtainCloth
	{
		EMapSurface Look = EMapSurface::PlasterCream;
		FLinearColor Dye = FLinearColor::White;
	};
	const FCurtainCloth CurtainCloths[] = {
		{ EMapSurface::PlasterCream, FLinearColor(0.52f, 0.47f, 0.37f) },
		{ EMapSurface::CanvasRed, FLinearColor(0.2f, 0.076f, 0.06f) },
		{ EMapSurface::CanvasBlue, FLinearColor(0.175f, 0.185f, 0.195f) },
		{ EMapSurface::CanvasYellow, FLinearColor(0.46f, 0.31f, 0.12f) },
	};
	/** Held back by a band, or hanging free. */
	constexpr int32 CurtainCuts = 2;
	UStaticMesh* CurtainMeshes[UE_ARRAY_COUNT(CurtainCloths)][CurtainCuts] = {};

	/**
	 * A curtain gathered at a window's left-hand side, its rail at Z = 0 and its middle at X = 0: pinched pleats at the
	 * head, folds that widen and wander as they fall, and in one cut drawn to the jamb by a band at two thirds of its height.
	 */
	void BuildCurtain(FIronveilMeshBuilder& Mesh, const FLinearColor& Dye, int32 Cut, bool bNear)
	{
		const int32 Columns = bNear ? 34 : 12;
		const int32 Rows = bNear ? 16 : 5;
		constexpr float Tie = 0.62f;
		// As the cloth's material reads it: a vertex colour is kept sRGB-encoded and read raw, which made the red pink.
		auto Dyed = [&Dye](float Lit) { return FLinearColor(FMath::Pow(Dye.R * Lit, 2.2f), FMath::Pow(Dye.G * Lit, 2.2f), FMath::Pow(Dye.B * Lit, 2.2f)); };
		auto Point = [Cut](float S, float T)
		{
			const float ToTie = FMath::Abs(T - Tie);
			const float Held = Cut == 0 ? FMath::Exp(-FMath::Square(ToTie / (T < Tie ? 0.2f : 0.13f))) : 0.f;
			const float Wide = FMath::Lerp(CurtainWide * (Cut == 0 ? 1.f : 0.9f + 0.16f * T), 11.f, Held);
			const float Middle = Cut == 0 ? -FMath::SmoothStep(0.f, Tie, T) * 10.f + FMath::Max(T - Tie, 0.f) * 8.f : 1.4f * FMath::Sin(T * 2.6f);
			// Five folds, none the same width; they drift as they fall and run together at the band.
			const float Bent = S + 0.028f * FMath::Sin(S * 9.f + 1.f) + 0.022f * FMath::Sin(T * 3.4f + S * 5.f);
			const float Phase = 2.f * PI * 5.f * Bent;
			const float Deep = FMath::Lerp(FMath::Lerp(1.6f, 4.4f, FMath::Pow(T, 0.6f)), 2.4f, Held) * (0.78f + 0.22f * FMath::Sin(S * 14.f + 2.f));
			const float Fold = FMath::Sin(Phase) + 0.28f * FMath::Sin(2.f * Phase + 0.7f + T);
			const float Hem = T > 0.99f ? 1.4f * FMath::Sin(S * 11.f + 1.f) : 0.f;
			return FVector3f(Middle + (S - 0.5f) * Wide + 1.1f * FMath::Cos(Phase) * T, Deep * Fold + 0.8f * FMath::Sin(T * 5.f + S * 3.f) * T, -CurtainFall * T + Hem);
		};
		TArray<int32> Grid;
		for (int32 Row = 0; Row <= Rows; ++Row)
		{
			const float T = static_cast<float>(Row) / Rows;
			for (int32 Column = 0; Column <= Columns; ++Column)
			{
				const float S = static_cast<float>(Column) / Columns;
				constexpr float Step = 0.006f;
				const FVector3f Here = Point(S, T);
				const FVector3f Across = Point(S + Step, T) - Point(S - Step, T);
				const FVector3f Down = Point(S, FMath::Min(T + Step, 0.989f)) - Point(S, FMath::Min(T, 0.989f) - Step);
				const FVector3f Normal = FVector3f::CrossProduct(Down, Across).GetSafeNormal(UE_SMALL_NUMBER, FVector3f(0.f, -1.f, 0.f));
				// Darker in the hollows, seen from either side, and up under the rail.
				const float Hollow = FMath::Clamp(0.5f - Here.Y / 9.f, 0.f, 1.f);
				const float Lit = FMath::Lerp(0.5f, 1.f, FMath::Pow(Hollow, 0.8f)) * FMath::Lerp(0.8f, 1.f, FMath::SmoothStep(0.f, 0.12f, T));
				// The cloth is two and a half times as wide as it hangs.
				const int32 Vertex = Mesh.AddVertex(Here, FVector3f::DotProduct(Normal, FVector3f(0.f, -1.f, 0.f)) < 0.f ? -Normal : Normal, Dyed(Lit), FVector2f(S * CurtainWide * 2.5f, CurtainFall * T) / 25.f);
				Mesh.SetTangent(Vertex, Across.GetSafeNormal());
				Grid.Add(Vertex);
			}
		}
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				const int32 A = Row * (Columns + 1) + Column;
				const int32 B = A + Columns + 1;
				Mesh.AddQuad(0, Grid[A], Grid[A + 1], Grid[B + 1], Grid[B], Mesh.GetVertices()[Grid[A]].Normal + Mesh.GetVertices()[Grid[B + 1]].Normal);
			}
		}
		if (Cut == 0)
		{
			// The band, tied off to the jamb.
			const FVector3f At = (Point(0.f, Tie) + Point(1.f, Tie)) * 0.5f;
			constexpr int32 Sides = 12;
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				int32 Corners[4];
				FVector3f Facing = FVector3f::ZeroVector;
				for (int32 Corner = 0; Corner < 4; ++Corner)
				{
					const float Angle = 2.f * PI * (Side + (Corner == 1 || Corner == 2 ? 1 : 0)) / Sides;
					const FVector3f Out(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
					Corners[Corner] = Mesh.AddVertex(At + Out * FVector3f(7.2f, 4.6f, 0.f) + FVector3f(0.f, 0.f, (Corner >= 2 ? 3.4f : -3.4f) - Out.X * 2.6f), Out, Dyed(0.72f), FVector2f(Angle * 0.3f, Corner >= 2 ? 0.f : 0.27f));
					Mesh.SetTangent(Corners[Corner], FVector3f(-Out.Y, Out.X, 0.f));
					Facing += Out;
				}
				Mesh.AddQuad(0, Corners[0], Corners[1], Corners[2], Corners[3], Facing);
			}
			Mesh.AddBox(0, At + FVector3f(-9.4f, 1.4f, 2.8f), FVector3f(4.4f, 0.5f, 2.2f), FQuat4f::Identity, Dyed(0.66f));
		}
		for (int32 Ring = 0; Ring < 6 && bNear; ++Ring)
		{
			// The hooks it hangs from.
			const FVector3f At = Point((Ring + 0.5f) / 6.f, 0.f);
			Mesh.AddBox(0, FVector3f(At.X, 0.f, 1.4f), FVector3f(0.35f, 1.3f, 1.8f), FQuat4f::Identity, FLinearColor(0.12f, 0.11f, 0.1f));
		}
	}
}

bool IronveilMapFittings::Build()
{
	using namespace IronveilMapFittingsDetail;
	UTexture2D* const Labels = IronveilMapFurniture::SheetTexture(TEXT("goods_color.png"), TEXT("T_FN_Goods"), false);
	UTexture2D* const Bumps = IronveilMapFurniture::SheetTexture(TEXT("goods_normal.png"), TEXT("T_FN_GoodsNormal"), true);
	UMaterial* const Print = IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_BD_Stock"));
	if (!Labels || !Bumps || !Print)
	{
		return false;
	}
	{
		IronveilMapMaterials::UseOnInstances(Print);
		FIronveilMaterialGraph Graph(*Print);
		const FIronveilMaterialPin Printed = Graph.Texture(Labels, Graph.TexCoord(0));
		const FIronveilMaterialPin Color = Graph.Mul(Graph.Mask(Printed, true, true, true), Graph.Mask(Graph.VertexColor(), true, true, true));
		Graph.Output(Color, MP_BaseColor);
		// The window's own lights: a display is lit from over it, so it reads through the glass by day.
		Graph.Output(Graph.Mul(Color, Graph.Color(FLinearColor(0.24f, 0.215f, 0.175f))), MP_EmissiveColor);
		Graph.Output(FIronveilMaterialPin{ Printed.Expression, 4 }, MP_Roughness);
		Graph.Output(Graph.Texture(Bumps, Graph.TexCoord(0), true), MP_Normal);
		if (!IronveilMapMaterials::Finish(Print, Graph))
		{
			return false;
		}
	}
	for (int32 Kind = 0; Kind < StockKinds; ++Kind)
	{
		FIronveilMeshBuilder Near;
		BuildStock(Near, Kind, true);
		FIronveilMeshBuilder Far;
		BuildStock(Far, Kind, false);
		StockMeshes[Kind] = IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / FString::Printf(TEXT("SM_BD_Stock_%d"), Kind), { &Near, &Far }, { 1.f, 0.4f }, { Print },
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
		// Round and lipped within arm's reach, plainer from two and a half metres, whole runs as blocks from ten.
		GoodsMeshes[Variant] = IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / FString::Printf(TEXT("SM_BD_Goods_%d"), Variant), { &Near, &Middle, &Far }, { 1.f, 0.7f, 0.17f }, { Print },
			EIronveilMeshCollision::None);
		if (!GoodsMeshes[Variant])
		{
			return false;
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Fittings|Goods %d|%d|%d|%d triangles"), Variant, Near.NumTriangles(), Middle.NumTriangles(), Far.NumTriangles());
	}

	auto Woven = [](const TCHAR* Name) { return LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("%s/Photo/%s.%s"), *IronveilMapArt::ArtRoot, Name, Name)); };
	UTexture2D* const Weave = Woven(TEXT("T_BD_Wall_Linen"));
	UTexture2D* const Threads = Woven(TEXT("T_BD_Wall_LinenNormal"));
	UMaterial* const Cloth = Weave && Threads ? IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_SL_Curtain")) : nullptr;
	if (!Cloth)
	{
		return false;
	}
	{
		IronveilMapMaterials::UseOnInstances(Cloth);
		Cloth->TwoSided = true;
		FIronveilMaterialGraph Graph(*Cloth);
		const FIronveilMaterialPin Dyed = Graph.Mul(Graph.Mask(Graph.Texture(Weave, Graph.TexCoord(0)), true, true, true), Graph.Mask(Graph.VertexColor(), true, true, true));
		// The weave's own tone is about a fifth in light.
		const FIronveilMaterialPin Color = Graph.Mul(Dyed, Graph.Scalar(4.6f));
		Graph.Output(Color, MP_BaseColor);
		// The room's own light, as its walls and furniture have it.
		Graph.Output(Graph.Mul(Color, Graph.Color(FLinearColor(0.13f, 0.108f, 0.078f))), MP_EmissiveColor);
		Graph.Output(Graph.Scalar(0.95f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.2f), MP_Specular);
		Graph.Output(Graph.Texture(Threads, Graph.TexCoord(0), true), MP_Normal);
		if (!IronveilMapMaterials::Finish(Cloth, Graph))
		{
			return false;
		}
	}
	for (int32 Kind = 0; Kind < UE_ARRAY_COUNT(CurtainCloths); ++Kind)
	{
		for (int32 Cut = 0; Cut < CurtainCuts; ++Cut)
		{
			FIronveilMeshBuilder Near;
			BuildCurtain(Near, CurtainCloths[Kind].Dye, Cut, true);
			FIronveilMeshBuilder Far;
			BuildCurtain(Far, CurtainCloths[Kind].Dye, Cut, false);
			CurtainMeshes[Kind][Cut] = IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / FString::Printf(TEXT("SM_SL_Curtain_%d%d"), Kind, Cut), { &Near, &Far }, { 1.f, 0.3f }, { Cloth },
				EIronveilMeshCollision::None);
			if (!CurtainMeshes[Kind][Cut])
			{
				return false;
			}
		}
	}
	return true;
}

void IronveilMapFittings::Curtain(FIronveilMapKit& Kit, const FMapFrame& In, const FVector& Rail, bool bLeft, EMapSurface Look, bool bTied)
{
	using namespace IronveilMapFittingsDetail;
	const int32 Kind = FMath::Max(0, static_cast<int32>(TArrayView<const FCurtainCloth>(CurtainCloths).IndexOfByPredicate([Look](const FCurtainCloth& Each) { return Each.Look == Look; })));
	// The right-hand one is the same turned about, so its band draws it to its own jamb.
	Kit.Clump(CurtainMeshes[Kind][bTied ? 0 : 1], FTransform(In.Rotation(FQuat(FVector::UpVector, bLeft ? 0.0 : UE_DOUBLE_PI)), In.World(Rail)), EMapCull::Prop, false);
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

void IronveilMapFittings::Rod(FIronveilMapKit& Kit, const FMapFrame& In, EMapSurface Look, const FVector& A, const FVector& B, float Diameter)
{
	const FVector Along = B - A;
	if (!Along.IsNearlyZero())
	{
		Kit.Cylinder(Look, In.World((A + B) * 0.5), Diameter, static_cast<float>(Along.Size()), In.Rotation(FQuat::FindBetweenNormals(FVector::UpVector, Along.GetSafeNormal())), EMapCollision::None,
			EMapCull::Prop);
	}
}

void IronveilMapFittings::FlueCap(FIronveilMapKit& Kit, const FMapFrame& In, const FVector& Mouth, float Diameter, EMapSurface Look)
{
	const float Gap = Diameter * 0.62f;
	for (int32 Strap = 0; Strap < 3; ++Strap)
	{
		// Riveted to the pipe a little way down, and bent in under the cap's rim.
		const float Yaw = Strap * 120.f + 20.f;
		const FMapFrame Side = In.Child(Mouth, Yaw);
		Kit.Box(Side, Look, FVector(Diameter * 0.5f + 0.6f, 0.f, (Gap - 9.f) * 0.5f), FVector(1.f, 3.4f, Gap + 9.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Kit.Box(Side, Look, FVector(Diameter * 0.5f + 1.4f, 0.f, -5.f), FVector(1.2f, 1.6f, 1.6f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
	}
	// The cone in three steps, each narrower: from the ground its rim and its slope are all that shows.
	Kit.Cylinder(Look, In.World(Mouth + FVector(0.0, 0.0, Gap + 0.9)), Diameter * 1.85f, 1.8f, In.Rotation(), EMapCollision::None, EMapCull::Prop);
	Kit.Cylinder(Look, In.World(Mouth + FVector(0.0, 0.0, Gap + 3.0)), Diameter * 1.25f, 2.6f, In.Rotation(), EMapCollision::None, EMapCull::Prop);
	Kit.Cylinder(Look, In.World(Mouth + FVector(0.0, 0.0, Gap + 5.4)), Diameter * 0.55f, 2.6f, In.Rotation(), EMapCollision::None, EMapCull::Prop);
	// Its collar, where the pipe's last length is pushed over the one below.
	Kit.Cylinder(Look, In.World(Mouth - FVector(0.0, 0.0, 1.5)), Diameter + 1.6f, 3.f, In.Rotation(), EMapCollision::None, EMapCull::Prop);
}

void IronveilMapFittings::OpenWindow(FIronveilMapKit& Kit, const FMapFrame& In, const FWindow& Kind, FBuildingSpec::EOpenWindows As, float X, float Width, float Bottom, float Top, float FaceY,
	float Outward, float T, int32 Seed)
{
	using EOpen = FBuildingSpec::EOpenWindows;
	FRandomStream Own(Seed);
	const bool bShutter = As == EOpen::Propped;
	auto Part = [&](const FMapFrame& Frame, const FVector& At, const FVector& Size, EMapSurface Look)
	{
		Kit.Box(Frame, Look, At, Size, FQuat::Identity, EMapCollision::None, EMapCull::Prop);
	};
	// A whole pane: Kit's boxes in the clear glass, which are not merged into the walls.
	auto Glass = [&](const FMapFrame& Frame, const FVector& At, const FVector& Size, const FQuat& Turn)
	{
		Kit.Mesh(EMapMesh::Cube, FTransform(Frame.Rotation(Turn), Frame.World(At), Size / 100.f), EMapCollision::None, EMapCull::Prop, IronveilMapWallArt::Pane(), false);
	};
	// A splinter: a gable's shape as thin as a pane, its foot at At, its point Long away along Way, lying in the plane Facing looks out of.
	auto Splinter = [&](const FMapFrame& Frame, const FVector& At, const FVector& Way, const FVector& Facing, float Wide, float Long)
	{
		const FQuat Turn = FRotationMatrix::MakeFromZX(Way, Facing).ToQuat();
		Kit.Mesh(EMapMesh::Prism, FTransform(Frame.Rotation(Turn), Frame.World(At), FVector(0.3f, Wide, Long) / 100.f), EMapCollision::None, EMapCull::Prop, IronveilMapWallArt::Shard(), false);
	};
	// What is left in a light from (A, Z0) to (B, Z1), in the plane Y: a corner still held, long points between.
	auto Teeth = [&](const FMapFrame& Frame, float A, float B, float Z0, float Z1, float Y)
	{
		const float Reach = FMath::Min(B - A, Z1 - Z0);
		for (const float Side : { 0.f, 1.f })
		{
			for (const float Up : { 0.f, 1.f })
			{
				// In each corner, now and then none.
				if (Own.FRand() < 0.8f)
				{
					const float Lean = FMath::DegreesToRadians(Own.FRandRange(22.f, 68.f));
					const float Long = FMath::Min(Own.FRandRange(11.f, 23.f), Reach * 0.5f);
					const FVector Way(FMath::Cos(Lean) * (1.f - 2.f * Side), 0.0, FMath::Sin(Lean) * (1.f - 2.f * Up));
					Splinter(Frame, FVector(FMath::Lerp(A, B, Side), Y, FMath::Lerp(Z0, Z1, Up)) - Way * 3.0, Way, FVector::RightVector, Long * Own.FRandRange(0.9f, 1.5f), Long + 3.f);
				}
			}
		}
		for (int32 Tooth = 0; Tooth < 6; ++Tooth)
		{
			const bool bSide = Tooth % 2 == 0;
			const float Share = Own.FRandRange(0.16f, 0.84f);
			const bool bFar = Own.FRand() < 0.5f;
			const float Lean = Own.FRandRange(-0.5f, 0.5f);
			const float Long = FMath::Min(Own.FRandRange(7.f, 19.f), Reach * 0.45f);
			const FVector At = bSide ? FVector(bFar ? B : A, Y, FMath::Lerp(Z0, Z1, Share)) : FVector(FMath::Lerp(A, B, Share), Y, bFar ? Z1 : Z0);
			const FVector Way = (bSide ? FVector(bFar ? -1.0 : 1.0, 0.0, Lean) : FVector(Lean, 0.0, bFar ? -1.0 : 1.0)).GetSafeNormal();
			Splinter(Frame, At - Way * 1.5, Way, FVector::RightVector, Long * Own.FRandRange(0.35f, 0.75f), Long + 1.5f);
		}
	};

	constexpr float Stile = 7.f;
	const EMapSurface FrameLook = bShutter ? EMapSurface::BoardGrey : Kind.Frame;
	const float Left = X - Width * 0.5f + 1.f;
	const float Right = X + Width * 0.5f - 1.f;
	const float Low = Bottom + 1.f;
	const float High = Top - 1.f;
	// Hung near the outer face, so a leaf swings clear of the wall; broken out, set back in it as its neighbours are.
	const float FrameY = FaceY - Outward * (As == EOpen::Broken ? 13.f : 5.f);
	Part(In, FVector(Left + Stile * 0.5f, FrameY, (Low + High) * 0.5f), FVector(Stile, 7.f, High - Low), FrameLook);
	Part(In, FVector(Right - Stile * 0.5f, FrameY, (Low + High) * 0.5f), FVector(Stile, 7.f, High - Low), FrameLook);
	Part(In, FVector((Left + Right) * 0.5f, FrameY, High - Stile * 0.5f), FVector(Right - Left - 2.f * Stile, 6.6f, Stile), FrameLook);
	Part(In, FVector((Left + Right) * 0.5f, FrameY, Low + 2.5f), FVector(Right - Left - 2.f * Stile, 8.f, 5.f), FrameLook);
	// A board over the wall's own top inside, as a glazed window has one.
	Part(In, FVector(X, FaceY - Outward * (T + 3.f), Bottom + 1.5f), FVector(Width + 14.f, 14.f, 3.f), FrameLook);
	const float A = Left + Stile;
	const float B = Right - Stile;
	const float Z0 = Low + 5.f;
	const float Z1 = High - Stile;

	if (As == EOpen::Broken)
	{
		// Its top lights still stand, one pane whole and one gone: under their rail a grown man climbs through.
		const float Rail = Z1 - Z0 > 120.f ? Z1 - 36.f : Z1;
		if (Rail < Z1)
		{
			const float Middle = (A + B) * 0.5f;
			const float Whole = Own.FRand() < 0.5f ? -1.f : 1.f;
			Part(In, FVector(Middle, FrameY, Rail), FVector(B - A, 5.6f, 5.f), FrameLook);
			Part(In, FVector(Middle, FrameY, (Rail + Z1) * 0.5f + 1.f), FVector(4.6f, 4.8f, Z1 - Rail), FrameLook);
			Glass(In, FVector(Middle + Whole * (B - A) * 0.25f, FrameY - Outward * 0.5f, (Rail + Z1) * 0.5f + 1.f), FVector((B - A) * 0.5f - 3.f, 0.8f, Z1 - Rail - 3.f), FQuat::Identity);
			Teeth(In, Whole > 0.f ? A : Middle + 2.f, Whole > 0.f ? Middle - 2.f : B, Rail + 2.f, Z1, FrameY - Outward * 0.5f);
			// What is left of the bar between the two lights below, splintered off.
			const float Stump = Own.FRandRange(13.f, 22.f);
			Kit.Box(In, FrameLook, FVector(Middle + 0.8f, FrameY, Rail - 2.f - Stump * 0.5f), FVector(3.4f, 3.2f, Stump), FQuat(FVector::RightVector, 0.07f), EMapCollision::None, EMapCull::Prop);
		}
		Teeth(In, A, B, Z0, Rail - 2.f, FrameY - Outward * 0.5f);
		// The stubs of its glazing bars, snapped off, one hanging.
		for (const float Side : { -1.f, 1.f })
		{
			const float Stub = Own.FRandRange(9.f, 19.f);
			const float Edge = Side < 0.f ? A : B;
			Kit.Box(In, FrameLook, FVector(Edge - Side * Stub * 0.48f, FrameY, FMath::Lerp(Z0, Rail, 0.52f) + (Side < 0.f ? -0.8f : -2.6f)), FVector(Stub, 3.2f, 2.6f),
				FQuat(FVector::RightVector, FMath::DegreesToRadians(Side < 0.f ? 3.f : -14.f)), EMapCollision::None, EMapCull::Prop);
		}
		// What fell, on the sill and the board inside.
		for (int32 Shard = 0; Shard < 5; ++Shard)
		{
			const float Long = Own.FRandRange(5.f, 12.f);
			const float Off = Shard < 2 ? FaceY - Outward * (T + 3.f) : FaceY - Outward * 4.f;
			const float Turned = Own.FRandRange(0.f, 6.28f);
			Splinter(In, FVector(FMath::Lerp(A, B, Own.FRand()), Off, Bottom + (Shard < 2 ? 3.4f : 1.4f)), FVector(FMath::Cos(Turned), FMath::Sin(Turned) * 0.5, 0.0).GetSafeNormal(), FVector::UpVector, Long * 0.6f, Long);
		}
		return;
	}
	if (As == EOpen::Swung)
	{
		const float Leaf = (B - A) * 0.5f;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const float Angle = Side == 0 ? Own.FRandRange(98.f, 122.f) : Own.FRandRange(76.f, 104.f);
			const FMapFrame Sash = In.Child(FVector(Side == 0 ? A - 1.f : B + 1.f, FaceY + Outward * 1.f, 0.f), Side == 0 ? Outward * Angle : 180.f - Outward * Angle);
			constexpr float Rail = 4.4f;
			Part(Sash, FVector(Rail * 0.5f, 0.f, (Z0 + Z1) * 0.5f), FVector(Rail, 4.f, Z1 - Z0), Kind.Frame);
			Part(Sash, FVector(Leaf - Rail * 0.5f, 0.f, (Z0 + Z1) * 0.5f), FVector(Rail, 4.f, Z1 - Z0), Kind.Frame);
			Part(Sash, FVector(Leaf * 0.5f, 0.f, Z0 + Rail * 0.5f), FVector(Leaf - 2.f * Rail, 4.f, Rail), Kind.Frame);
			Part(Sash, FVector(Leaf * 0.5f, 0.f, Z1 - Rail * 0.5f), FVector(Leaf - 2.f * Rail, 4.f, Rail), Kind.Frame);
			const int32 Rows = FMath::Max(Kind.Bars, 1) + 1;
			for (int32 Bar = 1; Bar < Rows; ++Bar)
			{
				Part(Sash, FVector(Leaf * 0.5f, 0.f, FMath::Lerp(Z0, Z1, static_cast<float>(Bar) / Rows)), FVector(Leaf - 2.f * Rail, 3.f, 2.4f), Kind.Frame);
			}
			// A pane to each light; one of the second leaf's is out, its splinters in the putty.
			const int32 Gone = Side == 1 ? Own.RandRange(0, Rows - 1) : INDEX_NONE;
			for (int32 Row = 0; Row < Rows; ++Row)
			{
				const float From = FMath::Lerp(Z0, Z1, static_cast<float>(Row) / Rows) + (Row == 0 ? 3.f : 0.f);
				const float To = FMath::Lerp(Z0, Z1, static_cast<float>(Row + 1) / Rows) - (Row + 1 == Rows ? 3.f : 0.f);
				if (Row == Gone)
				{
					Teeth(Sash, Rail, Leaf - Rail, From + 1.f, To - 1.f, 0.f);
					continue;
				}
				Glass(Sash, FVector(Leaf * 0.5f, 0.f, (From + To) * 0.5f), FVector(Leaf - 6.f, 0.8f, To - From), FQuat::Identity);
			}
			// Hinges, the fastener on the free stile and the stay along the foot that holds the leaf open.
			for (const float Share : { 0.14f, 0.86f })
			{
				Part(Sash, FVector(1.f, 0.f, FMath::Lerp(Z0, Z1, Share)), FVector(5.f, 5.2f, 7.f), EMapSurface::Metal);
			}
			Part(Sash, FVector(Leaf - Rail * 0.5f, (Side == 0 ? -1.f : 1.f) * Outward * 3.f, FMath::Lerp(Z0, Z1, 0.45f)), FVector(1.8f, 2.6f, 10.f), EMapSurface::Metal);
			const FVector Held = In.Local(Sash.World(FVector(Leaf * 0.42f, 0.f, Z0 + 2.f)));
			Rod(Kit, In, EMapSurface::Metal, FVector(FMath::Lerp(A, B, Side == 0 ? 0.3f : 0.7f), FrameY, Z0 + 0.6f), Held, 1.3f);
		}
		return;
	}

	// The shutter: planks on two ledges, hung from the head on straps, held out by a stick from the sill at each side.
	const float Tall = Top - Bottom + 6.f;
	const float Wide = Width + 10.f;
	const float Raised = FMath::DegreesToRadians(Own.FRandRange(72.f, 79.f));
	const FVector Hinge(X, FaceY + Outward * 4.f, Top + 5.f);
	const FQuat Turn(FVector::ForwardVector, Outward * Raised);
	auto OnShutter = [&](float Along, float Down, float Off) { return Hinge + Turn.RotateVector(FVector(Along, Outward * Off, -Down)); };
	constexpr int32 Planks = 6;
	for (int32 Plank = 0; Plank < Planks; ++Plank)
	{
		const float Each = Wide / Planks;
		const float Short = Own.FRandRange(0.f, 3.f);
		Kit.Box(In, EMapSurface::BoardGrey, OnShutter(-Wide * 0.5f + (Plank + 0.5f) * Each, (Tall - Short) * 0.5f, 0.f), FVector(Each - 0.6f, 2.6f, Tall - Short), Turn, EMapCollision::None, EMapCull::Prop);
	}
	for (const float Share : { 0.16f, 0.82f })
	{
		Kit.Box(In, EMapSurface::BoardGrey, OnShutter(0.f, Tall * Share, -2.8f), FVector(Wide - 8.f, 3.f, 10.f), Turn, EMapCollision::None, EMapCull::Prop);
	}
	for (const float Side : { -1.f, 1.f })
	{
		const float Along = Side * (Wide * 0.5f - 16.f);
		Kit.Box(In, EMapSurface::RustDark, OnShutter(Along, 15.f, 1.7f), FVector(4.f, 0.8f, 32.f), Turn, EMapCollision::None, EMapCull::Prop);
		Rod(Kit, In, EMapSurface::Metal, FVector(Along - 3.f, Hinge.Y, Hinge.Z), FVector(Along + 3.f, Hinge.Y, Hinge.Z), 2.6f);
		const float Prop = Side * (Width * 0.5f - 4.f);
		Kit.Box(In, EMapSurface::Metal, FVector(X + Prop, FaceY + Outward * 1.5f, Bottom + 3.f), FVector(4.f, 3.f, 6.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		Rod(Kit, In, EMapSurface::BoardGrey, FVector(X + Prop, FaceY + Outward * 2.5f, Bottom + 4.f), OnShutter(Prop, Tall * 0.82f, -4.5f), 3.2f);
	}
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
	KeepCameraOff(Kit, Face, X, Z, 40.f, 20.f, 56.f);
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
	// On its slab: the flue that serves the flat's stove, and an aerial at the corner.
	const float Slab = Top + 20.f;
	const FVector2D Stack(FMath::Lerp(Walls.Min.X, Walls.Max.X, 0.24), Walls.Max.Y - 70.0);
	Kit.Cylinder(EMapSurface::ConcreteDark, In.World(FVector(Stack, Slab + 5.0)), 34.f, 10.f, In.Rotation(), EMapCollision::None, EMapCull::Prop);
	Kit.Cylinder(EMapSurface::Galvanised, In.World(FVector(Stack, Slab + 48.0)), 17.f, 90.f, In.Rotation(), EMapCollision::None, EMapCull::Prop);
	FlueCap(Kit, In, FVector(Stack, Slab + 93.0), 17.f, EMapSurface::Galvanised);
	const FMapFrame Aerial = In.Child(FVector(Walls.Max.X - 34.0, Walls.Max.Y - 40.0, Slab), 24.f);
	Kit.Mesh(EMapMesh::RoofAerial, FTransform(Aerial.Rotation(), Aerial.World(FVector::ZeroVector)), EMapCollision::None, EMapCull::Never, nullptr, false);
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
		const EMapSurface Look = Strip % 2 == 0 ? Stripe : EMapSurface::CanvasCream;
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
