#include "IronveilMapBarriers.h"

#include "Engine/StaticMesh.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapFittings.h"
#include "IronveilMapGeography.h"
#include "IronveilMapKit.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMapShowcase.h"
#include "IronveilMapWallArt.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"

// Helpers in a named namespace: the editor module builds in unity mode, where the map's other files keep helpers of
// the same names.
namespace IronveilMapBarriersDetail
{
	using namespace IronveilMapBarriers;
	using namespace IronveilMapBuild;
	using FGeo = FIronveilMapGeography;

	/** A shade as the material sees it (the mesh stores vertex colours sRGB-encoded, the material reads them as they are). */
	FLinearColor Seen(float Value)
	{
		const float Linear = FMath::Pow(FMath::Clamp(Value, 0.f, 1.f), 2.2f);
		return FLinearColor(Linear, Linear, Linear);
	}

	float Hash(int32 A, int32 B)
	{
		uint32 N = static_cast<uint32>(A) * 374761393u + static_cast<uint32>(B) * 668265263u;
		N = (N ^ (N >> 13)) * 1274126177u;
		return static_cast<float>((N ^ (N >> 16)) & 0xFFFF) / 65535.f;
	}

	/** Tops full, sides a little less, undersides in shadow. */
	float FaceTone(const FVector3f& Normal)
	{
		return Normal.Z > 0.5f ? 1.f : (Normal.Z < -0.5f ? 0.7f : 0.9f);
	}

	/** Darker toward the ground, where rain splashes dirt up: Foot at Z = 0, clean from Fade cm up. */
	float Grime(float Z, float Foot, float Fade)
	{
		return FMath::Lerp(Foot, 1.f, FMath::Clamp(Z / Fade, 0.f, 1.f));
	}

	/** A box from Min to Max turned by Rotation about Pivot, each face shaded by the way it faces and grimed toward the ground. */
	void Box(FIronveilMeshBuilder& Mesh, int32 Section, const FVector3f& Min, const FVector3f& Max, float Tone, float Foot = 1.f, float Fade = 60.f,
		const FQuat4f& Rotation = FQuat4f::Identity, const FVector3f& Pivot = FVector3f::ZeroVector)
	{
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const int32 U = (Axis + 1) % 3;
			const int32 V = (Axis + 2) % 3;
			for (const float Sign : { -1.f, 1.f })
			{
				FVector3f Normal = FVector3f::ZeroVector;
				Normal[Axis] = Sign;
				const FVector3f Turned = Rotation.RotateVector(Normal);
				int32 Corners[4];
				for (int32 Corner = 0; Corner < 4; ++Corner)
				{
					FVector3f P;
					P[Axis] = Sign < 0.f ? Min[Axis] : Max[Axis];
					P[U] = (Corner == 1 || Corner == 2) ? Max[U] : Min[U];
					P[V] = Corner >= 2 ? Max[V] : Min[V];
					const FVector3f At = Pivot + Rotation.RotateVector(P - Pivot);
					Corners[Corner] = Mesh.AddVertex(At, Turned, Seen(Tone * FaceTone(Turned) * Grime(At.Z, Foot, Fade)));
				}
				Mesh.AddQuad(Section, Corners[0], Corners[1], Corners[2], Corners[3], Turned);
			}
		}
	}

	/** A flat face from Origin across Across and up Up, Columns by Rows quads facing Normal, coloured by Color(s, t) (0 to 1 across and up). */
	void Face(FIronveilMeshBuilder& Mesh, int32 Section, const FVector3f& Origin, const FVector3f& Across, const FVector3f& Up, const FVector3f& Normal, int32 Columns,
		int32 Rows, TFunctionRef<FLinearColor(int32, float)> Color)
	{
		TArray<int32> Index;
		for (int32 Row = 0; Row <= Rows; ++Row)
		{
			for (int32 Column = 0; Column <= Columns; ++Column)
			{
				const float T = static_cast<float>(Row) / Rows;
				Index.Add(Mesh.AddVertex(Origin + Across * (static_cast<float>(Column) / Columns) + Up * T, Normal, Color(Column, T)));
			}
		}
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				const int32 A = Row * (Columns + 1) + Column;
				Mesh.AddQuad(Section, Index[A], Index[A + 1], Index[A + Columns + 2], Index[A + Columns + 1], Normal);
			}
		}
	}

	/** A quad from four corners, each shaded Tone and grimed by its own height, facing Normal (its vertices lit as if facing Lit). */
	void GrimedQuad(FIronveilMeshBuilder& Mesh, int32 Section, const FVector3f& A, const FVector3f& B, const FVector3f& C, const FVector3f& D, const FVector3f& Normal,
		float Tone, const FVector3f* Lit = nullptr)
	{
		const FVector3f Shade = Lit ? *Lit : Normal;
		auto Corner = [&](const FVector3f& P) { return Mesh.AddVertex(P, Shade, Seen(Tone * Grime(P.Z, 0.72f, 70.f))); };
		Mesh.AddQuad(Section, Corner(A), Corner(B), Corner(C), Corner(D), Normal);
	}

	/** A quad from four corners, every corner coloured Color, facing Normal (its vertices lit as if facing Lit). */
	void Quad(FIronveilMeshBuilder& Mesh, int32 Section, const FVector3f& A, const FVector3f& B, const FVector3f& C, const FVector3f& D, const FVector3f& Normal,
		const FLinearColor& Color, const FVector3f* Lit = nullptr)
	{
		const FVector3f Shade = Lit ? *Lit : Normal;
		Mesh.AddQuad(Section, Mesh.AddVertex(A, Shade, Color), Mesh.AddVertex(B, Shade, Color), Mesh.AddVertex(C, Shade, Color), Mesh.AddVertex(D, Shade, Color), Normal);
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Fences and walls.

	/** Grey boards 14 cm wide, a finger apart, nailed to two rails on a post at the run's start, each board its own weathered shade. */
	void BuildBoardFence(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float Half = BoardFenceLength * 0.5f;
		Box(Mesh, 0, FVector3f(-Half, 1.2f, 0.f), FVector3f(-Half + 9.f, 10.2f, BoardFenceHeight - 6.f), 0.7f, 0.7f, 50.f);
		for (const float Z : { 26.f, 108.f })
		{
			Box(Mesh, 0, FVector3f(-Half, 1.2f, Z - 4.5f), FVector3f(Half, 5.2f, Z + 4.5f), 0.76f, 0.8f, 40.f);
		}
		if (!bNear)
		{
			Box(Mesh, 0, FVector3f(-Half, -1.2f, 3.f), FVector3f(Half, 1.2f, BoardFenceHeight - 1.f), 0.86f, 0.66f, 55.f);
			return;
		}
		constexpr int32 Boards = 13;
		constexpr float Pitch = BoardFenceLength / Boards;
		constexpr float Width = Pitch - 1.4f;
		for (int32 Board = 0; Board < Boards; ++Board)
		{
			const float X0 = -Half + Board * Pitch + 0.7f;
			const float Top = BoardFenceHeight - 3.f + 3.f * Hash(Board, 21);
			const float Tone = 0.78f + 0.22f * Hash(Board, 22);
			const FQuat4f Lean(FVector3f(0.f, 1.f, 0.f), FMath::DegreesToRadians((Hash(Board, 23) - 0.5f) * 1.2f));
			Box(Mesh, 0, FVector3f(X0, -1.1f, 1.5f + 2.f * Hash(Board, 24)), FVector3f(X0 + Width, 1.1f, Top), Tone, 0.62f, 55.f, Lean, FVector3f(X0 + Width * 0.5f, 0.f, 0.f));
		}
	}

	/**
	 * Precast concrete: four panels 60 cm deep stacked between H-posts 3 m apart (the post at the run's start), under a
	 * coping; the panels' faces streaked down from the coping and grimed at the foot, their joints dark lines.
	 */
	void BuildPrecastWall(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float Half = PrecastWallLength * 0.5f;
		constexpr float PanelHeight = 60.f;
		constexpr int32 Panels = 4;
		constexpr float PanelsTop = PanelHeight * Panels;
		Box(Mesh, 0, FVector3f(-Half - 15.f, -15.f, -10.f), FVector3f(-Half + 15.f, 15.f, PrecastWallHeight + 6.f), 0.9f, 0.68f, 80.f);
		Box(Mesh, 0, FVector3f(-Half - 17.f, -17.f, PrecastWallHeight + 6.f), FVector3f(-Half + 17.f, 17.f, PrecastWallHeight + 12.f), 0.95f);
		const int32 Columns = bNear ? 24 : 1;
		for (int32 Panel = 0; Panel < Panels; ++Panel)
		{
			const float Z0 = Panel == 0 ? -10.f : Panel * PanelHeight + 0.8f;
			const float Z1 = (Panel + 1) * PanelHeight - 0.8f;
			const float Tone = 0.8f + 0.16f * Hash(Panel, 31);
			for (const float Side : { -1.f, 1.f })
			{
				Face(Mesh, 0, FVector3f(-Half + 15.f, Side * 6.f, Z0), FVector3f(PrecastWallLength - 30.f, 0.f, 0.f), FVector3f(0.f, 0.f, Z1 - Z0), FVector3f(0.f, Side, 0.f),
					Columns, 1, [&](int32 Column, float T)
					{
						// Rain off the coping runs down in streaks from the top, each the whole wall's height and fading as it
						// goes; dirt splashes up from the ground over the bottom panel.
						const float Height = (Panel + T) / Panels;
						const float Streak = 1.f - 0.34f * FMath::Square(Hash(Column, 32 + (Side > 0.f ? 7 : 0))) * (0.25f + 0.75f * Height);
						return Seen(Tone * 0.88f * Streak * Grime(FMath::Lerp(Z0, Z1, T), 0.52f, 90.f));
					});
			}
			if (Panel > 0)
			{
				Box(Mesh, 0, FVector3f(-Half + 15.f, -4.5f, Z0 - 1.8f), FVector3f(Half - 15.f, 4.5f, Z0), 0.42f);
			}
		}
		Box(Mesh, 0, FVector3f(-Half + 15.f, -8.f, PanelsTop - 0.8f), FVector3f(Half - 15.f, 8.f, PrecastWallHeight), 0.96f);
	}

	/**
	 * Razor wire for a wall's top (its foot on the coping at Z = 0): a Y-arm on the post leaning out over both faces, a
	 * strand along each arm's tip, and a concertina between them: two coils of flat razor tape wound opposite ways,
	 * crossing as its clipped loops do.
	 */
	void BuildRazorWire(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float Half = PrecastWallLength * 0.5f;
		for (const float Side : { -1.f, 1.f })
		{
			const FQuat4f Lean(FVector3f(1.f, 0.f, 0.f), FMath::DegreesToRadians(Side * 40.f));
			Box(Mesh, 0, FVector3f(-Half - 2.f, -1.5f, 0.f), FVector3f(-Half + 2.f, 1.5f, 58.f), 0.7f, 1.f, 1.f, Lean, FVector3f(-Half, 0.f, 0.f));
			const FVector3f Tip = Lean.RotateVector(FVector3f(0.f, 0.f, 55.f));
			Mesh.AddTube(0, FVector3f(-Half, Tip.Y, Tip.Z), FVector3f(1.f, 0.f, 0.f), PrecastWallLength, 0.5f, 0.5f, 3, Seen(0.7f), false);
		}
		constexpr float Turns = 12.f;
		constexpr float Radius = 26.f;
		constexpr float Middle = 34.f;
		const int32 Steps = FMath::RoundToInt(Turns * (bNear ? 10.f : 5.f));
		for (int32 Coil = 0; Coil < 2; ++Coil)
		{
			const float Hand = Coil == 0 ? 1.f : -1.f;
			int32 Previous[4] = { INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE };
			for (int32 Step = 0; Step <= Steps; ++Step)
			{
				const float T = static_cast<float>(Step) / Steps;
				const float Angle = Hand * T * Turns * 2.f * PI + Coil * PI * 0.5f;
				const FVector3f Out(0.f, FMath::Cos(Angle), FMath::Sin(Angle));
				const float Reach = Radius * (1.f + 0.07f * FMath::Sin(Step * 1.7f + Coil * 2.3f));
				const FVector3f P = FVector3f(-Half + T * PrecastWallLength, 0.f, Middle) + Out * Reach;
				const FVector3f Width(1.1f, 0.f, 0.f);
				const FLinearColor Color = Seen(0.76f + 0.22f * Hash(Step, 41 + Coil));
				const int32 Corners[4] = { Mesh.AddVertex(P - Width, Out, Color), Mesh.AddVertex(P + Width, Out, Color), Mesh.AddVertex(P - Width, -Out, Color),
					Mesh.AddVertex(P + Width, -Out, Color) };
				if (Step > 0)
				{
					Mesh.AddQuad(0, Previous[0], Previous[1], Corners[1], Corners[0], Out);
					Mesh.AddQuad(0, Previous[2], Previous[3], Corners[3], Corners[2], -Out);
				}
				FMemory::Memcpy(Previous, Corners, sizeof(Corners));
			}
		}
	}

	/** Galvanised posts 3 m apart (the post at the run's start), a top rail, a tension wire, and the chain-link between (section 1, masked). */
	void BuildChainLink(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float Half = ChainLinkLength * 0.5f;
		const int32 Sides = bNear ? 8 : 4;
		Mesh.AddTube(0, FVector3f(-Half, 0.f, -5.f), FVector3f::UpVector, ChainLinkHeight + 13.f, 3.5f, 3.5f, Sides, Seen(0.85f), true);
		Mesh.AddTube(0, FVector3f(-Half, 0.f, ChainLinkHeight - 4.f), FVector3f::ForwardVector, ChainLinkLength, 2.f, 2.f, Sides, Seen(0.9f), false);
		Mesh.AddTube(0, FVector3f(-Half, 1.5f, 8.f), FVector3f::ForwardVector, ChainLinkLength, 0.4f, 0.4f, 3, Seen(0.75f), false);
		if (bNear)
		{
			// A domed cap on the post, a clamp where the rail meets it, and the wire ties that hold the fabric up.
			Mesh.AddTube(0, FVector3f(-Half, 0.f, ChainLinkHeight + 8.f), FVector3f::UpVector, 2.f, 4.1f, 3.8f, Sides, Seen(0.8f), true);
			Mesh.AddTube(0, FVector3f(-Half, 0.f, ChainLinkHeight + 10.f), FVector3f::UpVector, 1.8f, 3.8f, 1.6f, Sides, Seen(0.9f), true);
			for (const float Z : { 8.f, ChainLinkHeight * 0.5f, ChainLinkHeight - 4.f })
			{
				Mesh.AddTube(0, FVector3f(-Half, 0.f, Z - 1.6f), FVector3f::UpVector, 3.2f, 4.f, 4.f, Sides, Seen(0.62f), true);
				Box(Mesh, 0, FVector3f(-Half + 3.2f, -1.f, Z - 1.6f), FVector3f(-Half + 6.f, 2.4f, Z + 1.6f), 0.6f);
			}
			for (float X = -Half + 45.f; X < Half - 10.f; X += 52.f)
			{
				Mesh.AddTube(0, FVector3f(X, 0.f, ChainLinkHeight - 4.f), FVector3f(0.96f, 0.28f, 0.f), 0.5f, 2.6f, 2.6f, Sides, Seen(0.5f), true);
			}
			// The fabric, hung from its ties: dipping between them, bellied between the posts, its foot kicked out and curled
			// where it has been climbed under.
			constexpr float Tile = 40.f;
			constexpr int32 Columns = 14;
			constexpr int32 Rows = 6;
			auto Hung = [&](float S, float T)
			{
				const float X = FMath::Lerp(-Half + 3.5f, Half, S);
				const float Dip = 1.6f * FMath::Square(FMath::Sin(UE_PI * (X + Half - 45.f) / 52.f));
				const float Foot = FMath::Square(1.f - T);
				const float Curl = Foot * Foot * (3.f + 5.f * FMath::Sin(S * 9.4f + 0.6f));
				const float Belly = 3.2f * FMath::Sin(UE_PI * S) * FMath::Sin(UE_PI * FMath::Clamp(T * 1.1f, 0.f, 1.f));
				const float Lift = Foot * Foot * 3.f * (1.f + FMath::Sin(S * 12.5f));
				return FVector3f(X, 1.5f - Belly - Curl, FMath::Lerp(4.f + Lift, ChainLinkHeight - 3.f - Dip, T));
			};
			TArray<int32> Index;
			for (int32 Row = 0; Row <= Rows; ++Row)
			{
				for (int32 Column = 0; Column <= Columns; ++Column)
				{
					const float S = static_cast<float>(Column) / Columns;
					// The rows closer together toward the foot, where it curls.
					const float T = FMath::Square(static_cast<float>(Row) / Rows) * 0.5f + 0.5f * Row / Rows;
					const FVector3f At = Hung(S, T);
					const FVector3f Across = Hung(S + 0.01f, T) - Hung(S - 0.01f, T);
					const FVector3f Up = Hung(S, T + 0.01f) - Hung(S, T - 0.01f);
					const FVector3f Facing = FVector3f::CrossProduct(Across, Up).GetSafeNormal();
					Index.Add(Mesh.AddVertex(At, Facing.Y > 0.f ? -Facing : Facing, FLinearColor::White, FVector2f(At.X / Tile, -At.Z / Tile)));
				}
			}
			for (int32 Row = 0; Row < Rows; ++Row)
			{
				for (int32 Column = 0; Column < Columns; ++Column)
				{
					const int32 A = Row * (Columns + 1) + Column;
					Mesh.AddQuad(1, Index[A], Index[A + 1], Index[A + Columns + 2], Index[A + Columns + 1], FVector3f(0.f, -1.f, 0.f));
				}
			}
			return;
		}
		// One quad, its UVs at true size (a repeat every 40 cm), drawn on both sides by its two-sided material (which keeps
		// it showing as a haze far off).
		constexpr float Tile = 40.f;
		const FVector3f Normal(0.f, -1.f, 0.f);
		auto Corner = [&](float X, float Z) { return Mesh.AddVertex(FVector3f(X, 1.5f, Z), Normal, FLinearColor::White, FVector2f(X / Tile, -Z / Tile)); };
		Mesh.AddQuad(1, Corner(-Half + 3.5f, 5.f), Corner(Half, 5.f), Corner(Half, ChainLinkHeight - 4.f), Corner(-Half + 3.5f, ChainLinkHeight - 4.f), Normal);
	}

	/** A jersey barrier's side from its foot up (half width, height): the toe, the 55-degree slope, the near-upright face, a chamfered top. */
	const FVector2f JerseyProfile[] = { { 30.5f, 0.f }, { 30.5f, 8.f }, { 15.5f, 30.f }, { 11.5f, 78.f }, { 9.f, 81.f } };
	constexpr int32 JerseyPoints = static_cast<int32>(UE_ARRAY_COUNT(JerseyProfile));

	float JerseyHalfWidth(float Z)
	{
		for (int32 Point = 1; Point < JerseyPoints; ++Point)
		{
			if (Z <= JerseyProfile[Point].Y)
			{
				const FVector2f& A = JerseyProfile[Point - 1];
				const FVector2f& B = JerseyProfile[Point];
				return FMath::Lerp(A.X, B.X, (Z - A.Y) / FMath::Max(B.Y - A.Y, 0.01f));
			}
		}
		return JerseyProfile[JerseyPoints - 1].X;
	}

	/** The barrier's cast profile drawn from X0 to X1, from Bottom up (a slot under it where Bottom > 0), closed at both ends. */
	void JerseySpan(FIronveilMeshBuilder& Mesh, float X0, float X1, float Bottom)
	{
		TArray<FVector2f> Loop;
		Loop.Add(FVector2f(-JerseyHalfWidth(Bottom), Bottom));
		for (const FVector2f& Point : JerseyProfile)
		{
			if (Point.Y > Bottom)
			{
				Loop.Add(FVector2f(-Point.X, Point.Y));
			}
		}
		for (int32 Point = JerseyPoints - 1; Point >= 0; --Point)
		{
			if (JerseyProfile[Point].Y > Bottom)
			{
				Loop.Add(JerseyProfile[Point]);
			}
		}
		Loop.Add(FVector2f(JerseyHalfWidth(Bottom), Bottom));
		for (int32 Edge = 0; Edge < Loop.Num(); ++Edge)
		{
			const FVector2f& P = Loop[Edge];
			const FVector2f& Q = Loop[(Edge + 1) % Loop.Num()];
			const FVector2f Along = Q - P;
			const FVector3f Normal = FVector3f(0.f, -Along.Y, Along.X).GetSafeNormal();
			auto Color = [&](float Z) { return Seen(0.9f * FaceTone(Normal) * Grime(Z, 0.7f, 40.f)); };
			Mesh.AddQuad(0, Mesh.AddVertex(FVector3f(X0, P.X, P.Y), Normal, Color(P.Y)), Mesh.AddVertex(FVector3f(X1, P.X, P.Y), Normal, Color(P.Y)),
				Mesh.AddVertex(FVector3f(X1, Q.X, Q.Y), Normal, Color(Q.Y)), Mesh.AddVertex(FVector3f(X0, Q.X, Q.Y), Normal, Color(Q.Y)), Normal);
		}
		for (const float End : { -1.f, 1.f })
		{
			const float X = End < 0.f ? X0 : X1;
			const FVector3f Normal(End, 0.f, 0.f);
			const int32 Middle = Mesh.AddVertex(FVector3f(X, 0.f, (Bottom + 81.f) * 0.5f), Normal, Seen(0.8f));
			for (int32 Edge = 0; Edge < Loop.Num(); ++Edge)
			{
				const FVector2f& P = Loop[Edge];
				const FVector2f& Q = Loop[(Edge + 1) % Loop.Num()];
				Mesh.AddTriangle(0, Middle, Mesh.AddVertex(FVector3f(X, P.X, P.Y), Normal, Seen(0.8f * Grime(P.Y, 0.75f, 40.f))),
					Mesh.AddVertex(FVector3f(X, Q.X, Q.Y), Normal, Seen(0.8f * Grime(Q.Y, 0.75f, 40.f))), Normal);
			}
		}
	}

	/** A 3 m concrete barrier (F-shape), forklift slots through its foot and a lifting loop at each quarter. */
	void BuildJerseyBarrier(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float Half = JerseyBarrierLength * 0.5f;
		if (!bNear)
		{
			JerseySpan(Mesh, -Half, Half, 0.f);
			return;
		}
		const float Stops[] = { -Half, -100.f, -70.f, 70.f, 100.f, Half };
		for (int32 Span = 0; Span + 1 < static_cast<int32>(UE_ARRAY_COUNT(Stops)); ++Span)
		{
			JerseySpan(Mesh, Stops[Span], Stops[Span + 1], Span % 2 == 1 ? 10.f : 0.f);
		}
		for (const float X : { -75.f, 75.f })
		{
			for (const float Leg : { -4.f, 4.f })
			{
				Mesh.AddTube(1, FVector3f(X + Leg, 0.f, 79.f), FVector3f::UpVector, 7.f, 1.1f, 1.1f, 6, Seen(0.6f), false);
			}
			Mesh.AddTube(1, FVector3f(X - 5.f, 0.f, 86.f), FVector3f::ForwardVector, 10.f, 1.1f, 1.1f, 6, Seen(0.6f), true);
		}
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Arched huts.

	/** The outward direction at Angle round a half circle over the Y axis (0 on the ground at -Y, Pi on the ground at +Y). */
	FVector3f ArcOut(float Angle)
	{
		return FVector3f(0.f, -FMath::Cos(Angle), FMath::Sin(Angle));
	}

	FVector3f ArcAt(float X, float Radius, float Angle)
	{
		return FVector3f(X, 0.f, 0.f) + ArcOut(Angle) * Radius;
	}

	/**
	 * An end wall across a half circle of Radius, from X (its outer face, facing Out along X) inward by Thickness, with a
	 * doorway DoorwayWidth by DoorHeight and, where WindowWidth > 0, a window over it (WindowBottom to WindowTop): bands of
	 * trapezoids following the arch, the openings' reveals, and the window's pane (PaneSection). bLitOutward lights the
	 * inner face as if it faced out (a film that glows with the light through it).
	 */
	void EndWall(FIronveilMeshBuilder& Mesh, int32 Section, int32 PaneSection, float X, float Out, float Thickness, float Radius, float DoorwayWidth, float DoorHeight,
		float WindowWidth, float WindowBottom, float WindowTop, float Tone, bool bLitOutward)
	{
		TArray<float> Bands = { 0.f, DoorHeight * 0.5f, DoorHeight };
		float Above = DoorHeight;
		if (WindowWidth > 0.f)
		{
			Bands.Append({ WindowBottom, WindowTop });
			Above = WindowTop;
		}
		const float From = FMath::Asin(FMath::Min(Above / Radius, 1.f));
		for (int32 Step = 1; Step <= 8; ++Step)
		{
			Bands.Add(Radius * FMath::Sin(FMath::Lerp(From, HALF_PI, Step / 8.f)));
		}
		const float Inner = X - Out * Thickness;
		const FVector3f OutNormal(Out, 0.f, 0.f);
		const FVector3f InNormal(-Out, 0.f, 0.f);
		auto HalfWidth = [Radius](float Z) { return FMath::Sqrt(FMath::Max(Radius * Radius - Z * Z, 0.f)); };
		for (int32 Band = 0; Band + 1 < Bands.Num(); ++Band)
		{
			const float Z0 = Bands[Band];
			const float Z1 = Bands[Band + 1];
			const float W0 = HalfWidth(Z0);
			const float W1 = HalfWidth(Z1);
			const float Middle = (Z0 + Z1) * 0.5f;
			const float Hole = Middle < DoorHeight ? DoorwayWidth * 0.5f : (WindowWidth > 0.f && Middle > WindowBottom && Middle < WindowTop ? WindowWidth * 0.5f : 0.f);
			for (const float Face : { X, Inner })
			{
				const FVector3f& Normal = Face == X ? OutNormal : InNormal;
				const FVector3f* Lit = bLitOutward && Face != X ? &OutNormal : nullptr;
				if (Hole > 0.f)
				{
					for (const float Side : { -1.f, 1.f })
					{
						GrimedQuad(Mesh, Section, FVector3f(Face, Side * W0, Z0), FVector3f(Face, Side * Hole, Z0), FVector3f(Face, Side * Hole, Z1), FVector3f(Face, Side * W1, Z1),
							Normal, Tone, Lit);
					}
				}
				else
				{
					GrimedQuad(Mesh, Section, FVector3f(Face, -W0, Z0), FVector3f(Face, W0, Z0), FVector3f(Face, W1, Z1), FVector3f(Face, -W1, Z1), Normal, Tone, Lit);
				}
			}
		}
		// The openings' reveals: their sides facing into them, their heads facing down, the window's sill up.
		const FLinearColor Reveal = Seen(Tone * 0.8f);
		auto Opening = [&](float HalfWidth, float Bottom, float Top, bool bSill)
		{
			for (const float Side : { -1.f, 1.f })
			{
				const float Y = Side * HalfWidth;
				Quad(Mesh, Section, FVector3f(X, Y, Bottom), FVector3f(Inner, Y, Bottom), FVector3f(Inner, Y, Top), FVector3f(X, Y, Top), FVector3f(0.f, -Side, 0.f), Reveal);
			}
			Quad(Mesh, Section, FVector3f(X, -HalfWidth, Top), FVector3f(Inner, -HalfWidth, Top), FVector3f(Inner, HalfWidth, Top), FVector3f(X, HalfWidth, Top), FVector3f(0.f, 0.f, -1.f),
				Reveal);
			if (bSill)
			{
				Quad(Mesh, Section, FVector3f(X, -HalfWidth, Bottom), FVector3f(Inner, -HalfWidth, Bottom), FVector3f(Inner, HalfWidth, Bottom), FVector3f(X, HalfWidth, Bottom),
					FVector3f(0.f, 0.f, 1.f), Reveal);
			}
		};
		Opening(DoorwayWidth * 0.5f, 0.f, DoorHeight, false);
		if (WindowWidth > 0.f)
		{
			Opening(WindowWidth * 0.5f, WindowBottom, WindowTop, true);
			const float Pane = (X + Inner) * 0.5f;
			const float W = WindowWidth * 0.5f;
			for (const FVector3f& Normal : { OutNormal, InNormal })
			{
				Quad(Mesh, PaneSection, FVector3f(Pane, -W, WindowBottom), FVector3f(Pane, W, WindowBottom), FVector3f(Pane, W, WindowTop), FVector3f(Pane, -W, WindowTop), Normal,
					Seen(1.f));
			}
		}
	}

	/** Frame boards round an opening on a wall's outer face at X (facing Out): two jambs and a head, Proud cm out from it. */
	void OpeningFrame(FIronveilMeshBuilder& Mesh, int32 Section, float X, float Out, float HalfWidth, float Bottom, float Top, float Board, float Proud, float Tone)
	{
		const float X0 = FMath::Min(X, X + Out * Proud);
		const float X1 = FMath::Max(X, X + Out * Proud);
		for (const float Side : { -1.f, 1.f })
		{
			const float Y0 = Side * HalfWidth;
			const float Y1 = Side * (HalfWidth + Board);
			Box(Mesh, Section, FVector3f(X0, FMath::Min(Y0, Y1), Bottom), FVector3f(X1, FMath::Max(Y0, Y1), Top + Board), Tone, 0.75f, 50.f);
		}
		Box(Mesh, Section, FVector3f(X0, -HalfWidth, Top), FVector3f(X1, HalfWidth, Top + Board), Tone);
		if (Bottom > 0.f)
		{
			Box(Mesh, Section, FVector3f(X0 - 2.f, -HalfWidth - Board, Bottom - Board), FVector3f(X1 + 2.f, HalfWidth + Board, Bottom), Tone);
		}
	}

	/**
	 * Each wave of a corrugated sheet bent round an arch: two flanks, each its own flat face, so the sun picks the waves
	 * out. bInside turns them to face in (the sheets' backs, seen from inside), Tone times darker.
	 */
	void CorrugatedArch(FIronveilMeshBuilder& Mesh, int32 Section, float Length, float Radius, int32 Segments, float Pitch, float Depth, bool bInside = false, float Tone = 1.f)
	{
		const float Half = Length * 0.5f;
		const int32 Waves = FMath::RoundToInt(Length / Pitch);
		const float Wave = Length / Waves;
		for (int32 Index = 0; Index < Waves; ++Index)
		{
			// Sheets 90 cm wide, each a little lighter or darker; rust runs up from the ground on a few.
			const int32 Sheet = FMath::FloorToInt((Index * Wave) / 90.f);
			const float SheetTone = (0.9f + 0.1f * Hash(Sheet, 51)) * Tone;
			for (int32 Flank = 0; Flank < 2; ++Flank)
			{
				const float XA = -Half + Index * Wave + Flank * Wave * 0.5f;
				const float XB = XA + Wave * 0.5f;
				const float RA = Radius + (Flank == 0 ? 0.f : Depth);
				const float RB = Radius + (Flank == 0 ? Depth : 0.f);
				const float Slope = (Flank == 0 ? 1.f : -1.f) * Depth / (Wave * 0.5f);
				int32 Previous[2] = { INDEX_NONE, INDEX_NONE };
				for (int32 Step = 0; Step <= Segments; ++Step)
				{
					const float Angle = PI * Step / Segments;
					const FVector3f Normal = (ArcOut(Angle) - FVector3f(Slope, 0.f, 0.f)).GetSafeNormal() * (bInside ? -1.f : 1.f);
					const FVector3f A = ArcAt(XA, RA, Angle);
					const FVector3f B = ArcAt(XB, RB, Angle);
					const FLinearColor Color = Seen(SheetTone * Grime(A.Z, bInside ? 0.8f : 0.62f, 90.f));
					const int32 Corners[2] = { Mesh.AddVertex(A, Normal, Color), Mesh.AddVertex(B, Normal, Color) };
					if (Step > 0)
					{
						// AddQuad winds the quad to face Normal, so the same corners serve both ways.
						Mesh.AddQuad(Section, Previous[0], Previous[1], Corners[1], Corners[0], Normal);
					}
					Previous[0] = Corners[0];
					Previous[1] = Corners[1];
				}
			}
		}
	}

	/**
	 * A smooth arch from -Length / 2 to Length / 2 (Columns along X, Segments round): facing out, or in (bInside). Sag
	 * draws it in between hoops HoopSpacing apart, as film pulled over them; LitOut lights an inside face as if it faced
	 * out.
	 */
	void SmoothArch(FIronveilMeshBuilder& Mesh, int32 Section, float Length, float Radius, int32 Columns, int32 Segments, bool bInside, float Tone, float Sag = 0.f,
		float HoopSpacing = 0.f, bool bLitOut = false)
	{
		const float Half = Length * 0.5f;
		TArray<int32> Index;
		for (int32 Column = 0; Column <= Columns; ++Column)
		{
			const float X = -Half + Length * Column / Columns;
			float In = 0.f;
			float Slope = 0.f;
			// Film darkens where it lies on a hoop and is dirtier low down, splashed from the beds and the path.
			float HoopShade = 1.f;
			if (Sag > 0.f && HoopSpacing > 0.f)
			{
				const float Bay = FMath::Fmod(X + Half, HoopSpacing) / HoopSpacing;
				In = Sag * FMath::Sin(PI * Bay);
				Slope = -Sag * PI / HoopSpacing * FMath::Cos(PI * Bay);
				HoopShade = 0.7f + 0.3f * FMath::Sin(PI * Bay);
			}
			const float Foot = bInside ? 0.85f : (Sag > 0.f ? 0.55f : 0.66f);
			const float Fade = Sag > 0.f ? 110.f : 70.f;
			for (int32 Step = 0; Step <= Segments; ++Step)
			{
				const float Angle = PI * Step / Segments;
				const FVector3f Out = (ArcOut(Angle) - FVector3f(Slope, 0.f, 0.f)).GetSafeNormal();
				const FVector3f P = ArcAt(X, Radius - In, Angle);
				const FVector3f Normal = bInside && !bLitOut ? -Out : Out;
				Index.Add(Mesh.AddVertex(P, Normal, Seen(Tone * HoopShade * Grime(P.Z, Foot, Fade))));
			}
		}
		for (int32 Column = 0; Column < Columns; ++Column)
		{
			for (int32 Step = 0; Step < Segments; ++Step)
			{
				const int32 A = Column * (Segments + 1) + Step;
				const int32 B = A + Segments + 1;
				const FVector3f Facing = ArcOut(PI * (Step + 0.5f) / Segments) * (bInside ? -1.f : 1.f);
				Mesh.AddQuad(Section, Index[A], Index[B], Index[B + 1], Index[A + 1], Facing);
			}
		}
	}

	/**
	 * A skirt of upright corrugated sheet on a wall's outer face at X (facing Out), from Y0 to Y1 and Height up: waves 7.6
	 * cm apart, each flank its own face; sheets 76 cm wide, a few rusting up from the ground; a flashing along its top.
	 */
	void CorrugatedSkirt(FIronveilMeshBuilder& Mesh, int32 Section, float X, float Out, float Y0, float Y1, float Height)
	{
		constexpr float Pitch = 7.6f;
		constexpr float Depth = 1.8f;
		const int32 Waves = FMath::Max(FMath::RoundToInt((Y1 - Y0) / Pitch), 1);
		const float Wave = (Y1 - Y0) / Waves;
		const FLinearColor Rust(1.f, 0.74f, 0.56f);
		for (int32 Index = 0; Index < Waves; ++Index)
		{
			const int32 Sheet = FMath::FloorToInt((Index * Wave) / 76.f);
			const float Tone = 0.82f + 0.14f * Hash(Sheet, 57);
			const bool bRusty = Hash(Sheet, 58) > 0.55f;
			auto Color = [&](float Z)
			{
				const float Rusting = bRusty ? FMath::Clamp(1.f - Z / 70.f, 0.f, 1.f) : 0.f;
				return Seen(Tone * Grime(Z, 0.7f, 50.f)) * FMath::Lerp(FLinearColor::White, Rust, Rusting);
			};
			for (int32 Flank = 0; Flank < 2; ++Flank)
			{
				const float YA = Y0 + Index * Wave + Flank * Wave * 0.5f;
				const float YB = YA + Wave * 0.5f;
				const float XA = X + Out * (Flank == 0 ? 0.5f : 0.5f + Depth);
				const float XB = X + Out * (Flank == 0 ? 0.5f + Depth : 0.5f);
				const FVector3f Normal = FVector3f(Out * Wave * 0.5f, (Flank == 0 ? -1.f : 1.f) * Depth, 0.f).GetSafeNormal();
				const int32 A = Mesh.AddVertex(FVector3f(XA, YA, 0.f), Normal, Color(0.f));
				const int32 B = Mesh.AddVertex(FVector3f(XB, YB, 0.f), Normal, Color(0.f));
				const int32 C = Mesh.AddVertex(FVector3f(XB, YB, Height), Normal, Color(Height));
				const int32 D = Mesh.AddVertex(FVector3f(XA, YA, Height), Normal, Color(Height));
				Mesh.AddQuad(Section, A, B, C, D, Normal);
			}
		}
		const float F0 = FMath::Min(X, X + Out * 3.5f);
		Box(Mesh, Section, FVector3f(F0, Y0, Height), FVector3f(F0 + 3.5f, Y1, Height + 5.f), 0.85f);
	}

	/**
	 * The arched hut: corrugated galvanised sheets bent over a half circle (section 0), their unpainted backs inside on
	 * steel ribs; olive-painted sheet end walls over a corrugated skirt, battened every 30 cm, with a doorway and a
	 * mullioned window over it (section 1, the pane section 2); a concrete kerb along each foot (section 3). Grey boards
	 * there read as courses of stone blocks (slice review 8, 2026-12-22).
	 */
	void BuildArchHut(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float Half = ArchHutLength * 0.5f;
		constexpr float R = ArchHutRadius;
		constexpr float DoorwayWidth = 180.f;
		constexpr float DoorHeight = 240.f;
		if (bNear)
		{
			CorrugatedArch(Mesh, 0, ArchHutLength, R, 24, 20.f, 2.5f);
			// The sheets' cut ends, between the waves' crests and the inside face.
			for (const float End : { -1.f, 1.f })
			{
				for (int32 Step = 0; Step < 24; ++Step)
				{
					const float A0 = PI * Step / 24.f;
					const float A1 = PI * (Step + 1) / 24.f;
					const float X = End * Half;
					Quad(Mesh, 0, ArcAt(X, R - 3.f, A0), ArcAt(X, R + 2.5f, A0), ArcAt(X, R + 2.5f, A1), ArcAt(X, R - 3.f, A1), FVector3f(End, 0.f, 0.f), Seen(0.7f));
				}
			}
			// Inside, the sheets' corrugated backs on steel ribs 2 m apart.
			CorrugatedArch(Mesh, 0, ArchHutLength, R - 3.f, 16, 20.f, 2.5f, true, 0.7f);
			for (float X = -Half + 100.f; X < Half; X += 200.f)
			{
				for (int32 Step = 0; Step < 16; ++Step)
				{
					const FVector3f A = ArcAt(X, R - 6.f, PI * Step / 16.f);
					const FVector3f B = ArcAt(X, R - 6.f, PI * (Step + 1) / 16.f);
					Mesh.AddTube(0, A, (B - A).GetSafeNormal(), (B - A).Size(), 3.f, 3.f, 6, Seen(0.6f), false);
				}
			}
		}
		else
		{
			SmoothArch(Mesh, 0, ArchHutLength, R + 1.2f, 12, 16, false, 0.84f);
			SmoothArch(Mesh, 0, ArchHutLength, R - 0.5f, 4, 12, true, 0.62f);
		}
		for (const float End : { -1.f, 1.f })
		{
			const float X = End * (Half - 4.f);
			EndWall(Mesh, 1, 2, X, End, 4.f, R - 0.5f, DoorwayWidth, DoorHeight, 110.f, 272.f, 332.f, 0.88f, false);
			if (!bNear)
			{
				continue;
			}
			OpeningFrame(Mesh, 1, X, End, DoorwayWidth * 0.5f, 0.f, DoorHeight, 10.f, 2.5f, 0.72f);
			OpeningFrame(Mesh, 1, X, End, 55.f, 272.f, 332.f, 8.f, 2.5f, 0.72f);
			// The window's cross bars, through the wall's thickness.
			const float Back = X - End * 4.f;
			Box(Mesh, 1, FVector3f(FMath::Min(X, Back), -2.f, 272.f), FVector3f(FMath::Max(X, Back), 2.f, 332.f), 0.7f);
			Box(Mesh, 1, FVector3f(FMath::Min(X, Back), -55.f, 300.f), FVector3f(FMath::Max(X, Back), 55.f, 304.f), 0.7f);
			// A skirt of corrugated sheet to 1.1 m each side of the door, the painted sheets above it.
			constexpr float Skirt = 110.f;
			for (const float Side : { -1.f, 1.f })
			{
				const float Y0 = DoorwayWidth * 0.5f + 10.f;
				const float Y1 = FMath::Sqrt(FMath::Max(FMath::Square(R - 0.5f) - FMath::Square(Skirt + 5.f), 0.f)) - 2.f;
				CorrugatedSkirt(Mesh, 0, X, End, Side > 0.f ? Y0 : -Y1, Side > 0.f ? Y1 : -Y0, Skirt);
			}
			// The painted sheets' ribs, one every 20 cm as rolled (screwed to the frame on their crests): down the sides above
			// the skirt, and over the doorway and the window.
			auto Rib = [&](float Y, float Bottom)
			{
				const float Top = FMath::Sqrt(FMath::Max(R * R - FMath::Square(FMath::Abs(Y) + 3.5f), 0.f)) - 4.f;
				if (Top <= Bottom + 6.f)
				{
					return;
				}
				constexpr float Foot = 4.6f;
				constexpr float Crest = 2.4f;
				constexpr float Deep = 2.4f;
				const float Out = X + End * Deep;
				const FVector3f Sides[] = { FVector3f(End * (Foot - Crest), -Deep, 0.f).GetSafeNormal(), FVector3f(End, 0.f, 0.f), FVector3f(End * (Foot - Crest), Deep, 0.f).GetSafeNormal() };
				const FVector2f Line[] = { { X, Y - Foot }, { Out, Y - Crest }, { Out, Y + Crest }, { X, Y + Foot } };
				for (int32 Flank = 0; Flank < 3; ++Flank)
				{
					const FVector2f& P = Line[Flank];
					const FVector2f& Q = Line[Flank + 1];
					GrimedQuad(Mesh, 1, FVector3f(P.X, P.Y, Bottom), FVector3f(Q.X, Q.Y, Bottom), FVector3f(Q.X, Q.Y, Top), FVector3f(P.X, P.Y, Top), Sides[Flank], Flank == 1 ? 0.92f : 0.86f);
				}
				Quad(Mesh, 1, FVector3f(X, Y - Foot, Bottom), FVector3f(X, Y + Foot, Bottom), FVector3f(Out, Y + Crest, Bottom), FVector3f(Out, Y - Crest, Bottom), FVector3f(0.f, 0.f, -1.f), Seen(0.5f));
			};
			for (float Y = 120.f; Y < R - 10.f; Y += 20.f)
			{
				Rib(Y, Skirt + 5.f);
				Rib(-Y, Skirt + 5.f);
			}
			for (const float Y : { -80.f, 80.f })
			{
				Rib(Y, DoorHeight + 10.f);
			}
			for (float Y = -60.f; Y < 61.f; Y += 20.f)
			{
				Rib(Y, 342.f);
			}
			// The angle the end sheets are bolted to, round the arch's rim, a bolt every 40 cm, and a drip flashing over the door.
			constexpr int32 Bends = 28;
			for (int32 Step = 0; Step < Bends; ++Step)
			{
				const float A0 = UE_PI * Step / Bends;
				const float A1 = UE_PI * (Step + 1) / Bends;
				const float Rim = End * (Half + 1.2f);
				const FVector3f Facing(End, 0.f, 0.f);
				Quad(Mesh, 0, ArcAt(Rim, R - 7.f, A0), ArcAt(Rim, R + 3.2f, A0), ArcAt(Rim, R + 3.2f, A1), ArcAt(Rim, R - 7.f, A1), Facing, Seen(0.84f));
				const FVector3f Under = -ArcOut((A0 + A1) * 0.5f);
				Quad(Mesh, 0, ArcAt(Rim, R - 7.f, A0), ArcAt(X, R - 7.f, A0), ArcAt(X, R - 7.f, A1), ArcAt(Rim, R - 7.f, A1), Under, Seen(0.6f));
				Mesh.AddTube(0, ArcAt(Rim, R - 3.f, (A0 + A1) * 0.5f), FVector3f(End, 0.f, 0.f), 1.1f, 1.5f, 1.3f, 6, Seen(0.5f));
			}
			Box(Mesh, 0, FVector3f(FMath::Min(X, X + End * 9.f), -DoorwayWidth * 0.5f - 16.f, DoorHeight + 10.f), FVector3f(FMath::Max(X, X + End * 9.f), DoorwayWidth * 0.5f + 16.f, DoorHeight + 12.f),
				0.8f);
		}
		for (const float Side : { -1.f, 1.f })
		{
			Box(Mesh, 3, FVector3f(-Half - 6.f, Side > 0.f ? R - 14.f : -R - 8.f, -15.f), FVector3f(Half + 6.f, Side > 0.f ? R + 8.f : -R + 14.f, 12.f), 0.85f, 0.7f, 30.f);
		}
	}

	/**
	 * The greenhouse tunnel: white film (section 0) pulled taut over galvanised hoops 1.5 m apart (section 1), sagging a
	 * little between them; its inside lit as if it faced out, as film glows with the light through it; film end walls with
	 * a doorway in a timber frame, and boards along each foot where the film is dug in (section 2).
	 */
	void BuildGreenhouse(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float Half = GreenhouseLength * 0.5f;
		constexpr float R = GreenhouseRadius;
		constexpr float Spacing = 150.f;
		constexpr float DoorwayWidth = 160.f;
		constexpr float DoorHeight = 220.f;
		const int32 Bays = FMath::RoundToInt(GreenhouseLength / Spacing);
		const int32 Segments = bNear ? 16 : 10;
		SmoothArch(Mesh, 0, GreenhouseLength, R, bNear ? Bays * 4 : Bays, Segments, false, 0.9f, bNear ? 6.f : 0.f, Spacing);
		SmoothArch(Mesh, 0, GreenhouseLength, R - 0.5f, bNear ? Bays * 4 : Bays, Segments, true, 0.9f, bNear ? 6.f : 0.f, Spacing, true);
		for (const float End : { -1.f, 1.f })
		{
			EndWall(Mesh, 0, 0, End * Half, End, 0.5f, R, DoorwayWidth, DoorHeight, 0.f, 0.f, 0.f, 0.9f, true);
			if (bNear)
			{
				OpeningFrame(Mesh, 2, End * Half, End, DoorwayWidth * 0.5f, 0.f, DoorHeight, 8.f, 6.f, 0.85f);
				// The end's film battened to a timber frame: studs, rails and a board along its foot, their ends on the hoop.
				const float X = End * Half;
				auto Batten = [&](float Y0, float Y1, float Z0, float Z1)
				{
					Box(Mesh, 2, FVector3f(FMath::Min(X, X + End * 3.f), Y0, Z0), FVector3f(FMath::Max(X, X + End * 3.f), Y1, Z1), 0.82f, 0.7f, 40.f);
				};
				auto Reach = [R](float Z) { return FMath::Sqrt(FMath::Max(R * R - Z * Z, 0.f)) - 3.f; };
				Batten(-Reach(DoorHeight + 16.f), Reach(DoorHeight + 16.f), DoorHeight + 8.f, DoorHeight + 16.f);
				Batten(-4.f, 4.f, DoorHeight + 16.f, R - 5.f);
				for (const float Side : { -1.f, 1.f })
				{
					const float Edge = DoorwayWidth * 0.5f + 8.f;
					Batten(FMath::Min(Side * Edge, Side * Reach(20.f)), FMath::Max(Side * Edge, Side * Reach(20.f)), 0.f, 20.f);
					Batten(FMath::Min(Side * Edge, Side * Reach(120.f)), FMath::Max(Side * Edge, Side * Reach(120.f)), 112.f, 120.f);
					Batten(Side * 190.f - 4.f, Side * 190.f + 4.f, 20.f, Reach(194.f));
				}
			}
		}
		if (bNear)
		{
			for (int32 Hoop = 0; Hoop <= Bays; ++Hoop)
			{
				const float X = -Half + Hoop * Spacing;
				for (int32 Step = 0; Step < Segments; ++Step)
				{
					const FVector3f A = ArcAt(X, R - 3.f, PI * Step / Segments);
					const FVector3f B = ArcAt(X, R - 3.f, PI * (Step + 1) / Segments);
					Mesh.AddTube(1, A, (B - A).GetSafeNormal(), (B - A).Size(), 2.5f, 2.5f, 6, Seen(0.85f), false);
				}
			}
			Mesh.AddTube(1, FVector3f(-Half, 0.f, R - 8.f), FVector3f::ForwardVector, GreenhouseLength, 2.5f, 2.5f, 6, Seen(0.85f), false);
			// The side vents' film rolled up along each flank, a metre up, as it is left on a warm day.
			constexpr float VentZ = 105.f;
			const float VentY = FMath::Sqrt(R * R - VentZ * VentZ) + 6.f;
			for (const float Side : { -1.f, 1.f })
			{
				const FLinearColor Rolled = Seen(0.7f);
				Mesh.AddTube(0, FVector3f(-Half + 20.f, Side * VentY, VentZ), FVector3f::ForwardVector, GreenhouseLength - 40.f, 7.f, 7.f, 8, Rolled, false);
			}
		}
		for (const float Side : { -1.f, 1.f })
		{
			const float Y = Side * (R + 1.f);
			Box(Mesh, 2, FVector3f(-Half, FMath::Min(Y, Y + Side * 3.f), -5.f), FVector3f(Half, FMath::Max(Y, Y + Side * 3.f), 24.f), 0.8f, 0.7f, 30.f);
		}
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Power lines.

	constexpr float ArmTop = 872.f;
	constexpr float SideReach = 80.f;
	constexpr float InsulatorHeight = 16.f;
	/** Where the wires sit over a pole's foot: the side ones on the crossarm's insulators, one on the pole's top. */
	constexpr float WireSideZ = ArmTop + InsulatorHeight;
	constexpr float WireTopZ = PolePowerHeight + InsulatorHeight;
	/** How far a wire hangs below its ends at a span's middle. */
	constexpr float WireSag = 55.f;
	/** A little thicker than a real conductor. */
	constexpr float WireRadius = 1.6f;
	/**
	 * Two pixels across, a whole number: at one and a half a picture's own dots take one row here and two there, a quarter lighter
	 * and darker along the wire, and it steps so wherever it has only just come into sight (vegetation review, round 7,
	 * 2026-12-28). It pales as it widens, so it weighs little more.
	 */
	constexpr float WireBlunt = 0.4f;

	/** A pole's radius at a height over its foot. */
	float PoleRadius(float Z)
	{
		return FMath::Lerp(14.f, 9.5f, FMath::Clamp(Z / PolePowerHeight, 0.f, 1.f));
	}

	/** A tarred timber pole gone grey, its foot 60 cm in the ground, and its crossarm across the line (local Y). */
	void BuildPoleTimber(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		const int32 Sides = bNear ? 14 : 6;
		constexpr float Cuts[] = { -60.f, 0.f, 40.f, 220.f, 560.f, PolePowerHeight };
		for (int32 Cut = 0; Cut + 1 < UE_ARRAY_COUNT(Cuts); ++Cut)
		{
			// The tar has stayed darkest at its foot and washed out over the top metres.
			auto Tone = [](float Z) { return Seen(FMath::Lerp(0.5f, 0.92f, FMath::SmoothStep(0.f, 600.f, Z))); };
			const FLinearColor High = Tone(Cuts[Cut + 1]);
			Mesh.AddTube(0, FVector3f(0.f, 0.f, Cuts[Cut]), FVector3f::UpVector, Cuts[Cut + 1] - Cuts[Cut], PoleRadius(Cuts[Cut]), PoleRadius(Cuts[Cut + 1]), Sides, Tone(Cuts[Cut]), Cut + 2 == UE_ARRAY_COUNT(Cuts), &High);
		}
		Box(Mesh, 0, FVector3f(-6.f, -SideReach - 15.f, ArmTop - 13.f), FVector3f(6.f, SideReach + 15.f, ArmTop), 0.75f);
	}

	/**
	 * What a pole carries: the crossarm's two steel braces (section 2), three porcelain insulators (section 1). Close to:
	 * iron steps from over a player's reach, a number plate and a warning plate (section 3), the earth wire in its guard. With bTransformer, a steel transformer drum on two brackets below the arm.
	 */
	void BuildPoleIron(FIronveilMeshBuilder& Mesh, bool bNear, bool bTransformer)
	{
		const int32 Sides = bNear ? 10 : 5;
		if (bNear)
		{
			for (int32 Step = 0; Step < 13; ++Step)
			{
				const float Z = 300.f + Step * 42.f;
				const float Way = Step % 2 ? 1.f : -1.f;
				const float From = PoleRadius(Z) - 1.f;
				Mesh.AddTube(2, FVector3f(Way * From, 0.f, Z), FVector3f(Way, 0.f, 0.f), 15.f, 1.f, 1.f, 5, Seen(0.7f), true);
				Mesh.AddTube(2, FVector3f(Way * (From + 14.4f), 0.f, Z), FVector3f::UpVector, 3.4f, 1.f, 1.f, 5, Seen(0.7f), true);
			}
			// Toward the road (local Y either side, whichever that is): the number over the warning.
			for (const float Way : { -1.f, 1.f })
			{
				const float Out = PoleRadius(190.f);
				Box(Mesh, 1, FVector3f(-7.f, Way * (Out + 0.7f) - 0.4f, 186.f), FVector3f(7.f, Way * (Out + 0.7f) + 0.4f, 204.f), 0.86f);
				for (int32 Mark = 0; Mark < 3; ++Mark)
				{
					Box(Mesh, 2, FVector3f(-4.6f + Mark * 3.4f, Way * (Out + 1.3f) - 0.3f, 190.f), FVector3f(-2.6f + Mark * 3.4f, Way * (Out + 1.3f) + 0.3f, 200.f), 0.18f);
				}
				Box(Mesh, 3, FVector3f(-9.f, Way * (Out + 0.7f) - 0.4f, 160.f), FVector3f(9.f, Way * (Out + 0.7f) + 0.4f, 180.f), 0.95f);
				Box(Mesh, 2, FVector3f(-1.2f, Way * (Out + 1.3f) - 0.3f, 166.f), FVector3f(1.2f, Way * (Out + 1.3f) + 0.3f, 176.f), 0.16f);
				Box(Mesh, 2, FVector3f(-6.f, Way * (Out + 1.3f) - 0.3f, 162.6f), FVector3f(6.f, Way * (Out + 1.3f) + 0.3f, 164.f), 0.16f);
			}
			// Bands that hold the plates, and the earth wire down one side in its guard.
			for (const float Z : { 183.f, 206.f, 157.f })
			{
				Mesh.AddTube(2, FVector3f(0.f, 0.f, Z), FVector3f::UpVector, 1.4f, PoleRadius(Z) + 0.5f, PoleRadius(Z) + 0.5f, 14, Seen(0.6f), true);
			}
			Mesh.AddTube(2, FVector3f(9.6f, 9.6f, -10.f), FVector3f(-0.0036f, -0.0036f, 1.f).GetSafeNormal(), 250.f, 2.2f, 2.2f, 6, Seen(0.55f), true);
			Mesh.AddTube(2, FVector3f(8.8f, 8.8f, 238.f), FVector3f(-0.0036f, -0.0036f, 1.f).GetSafeNormal(), 600.f, 0.6f, 0.6f, 4, Seen(0.45f), false);
		}
		for (const float Side : { -1.f, 1.f })
		{
			if (!bNear)
			{
				// Under a pixel from here on: left in, they came and went with every step.
				break;
			}
			// A flat brace from the pole up to the arm, 50 cm out.
			const FQuat4f Turn(FVector3f(1.f, 0.f, 0.f), FMath::Atan2(60.f, Side * 50.f));
			const FVector3f Middle(0.f, Side * 25.f, ArmTop - 40.f);
			Box(Mesh, 2, Middle - FVector3f(2.2f, 39.f, 2.5f), Middle + FVector3f(2.2f, 39.f, 2.5f), 0.7f, 1.f, 1.f, Turn, Middle);
		}
		for (const FVector3f& At : { FVector3f(0.f, -SideReach, ArmTop), FVector3f(0.f, SideReach, ArmTop), FVector3f(0.f, 0.f, PolePowerHeight) })
		{
			Mesh.AddTube(1, At, FVector3f::UpVector, InsulatorHeight, 4.5f, 3.f, Sides, Seen(0.92f));
		}
		if (bTransformer)
		{
			// A steel drum hung on two brackets bolted to the pole, a lid a little wider than it, two bushings on top.
			for (const float Z : { 655.f, 715.f })
			{
				Box(Mesh, 2, FVector3f(9.f, -12.f, Z), FVector3f(22.f, 12.f, Z + 8.f), 0.7f);
			}
			Mesh.AddTube(2, FVector3f(44.f, 0.f, 640.f), FVector3f::UpVector, 92.f, 23.f, 23.f, bNear ? 14 : 7, Seen(0.62f));
			Mesh.AddTube(2, FVector3f(44.f, 0.f, 732.f), FVector3f::UpVector, 6.f, 25.f, 22.f, bNear ? 14 : 7, Seen(0.7f));
			for (const float Y : { -9.f, 9.f })
			{
				Mesh.AddTube(1, FVector3f(44.f, Y, 738.f), FVector3f::UpVector, 16.f, 3.5f, 2.5f, Sides, Seen(0.9f));
			}
		}
	}

	/**
	 * The three wires of one span, a metre long along X from the near pole's side insulators (Z = 0 there), sagging
	 * WireSag at the middle: stretched along X to the next pole, and turned up or down to its height. Its rings stand
	 * upright across X, so the stretch leaves them round, and its normals point straight out of the wire: M_BD_Wire widens
	 * it along them, from the radius kept in U.
	 */
	void BuildWires(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		const int32 Segments = bNear ? 14 : 8;
		const int32 Sides = bNear ? 6 : 4;
		for (const FVector3f& End : { FVector3f(0.f, -SideReach, 0.f), FVector3f(0.f, SideReach, 0.f), FVector3f(0.f, 0.f, WireTopZ - WireSideZ) })
		{
			TArray<int32> Last;
			for (int32 Step = 0; Step <= Segments; ++Step)
			{
				const float T = static_cast<float>(Step) / Segments;
				const FVector3f Middle = End + FVector3f(100.f * T, 0.f, -WireSag * 4.f * T * (1.f - T));
				TArray<int32> Ring;
				for (int32 Side = 0; Side < Sides; ++Side)
				{
					const float Angle = 2.f * PI * Side / Sides;
					const FVector3f Out(0.f, FMath::Cos(Angle), FMath::Sin(Angle));
					Ring.Add(Mesh.AddVertex(Middle + Out * WireRadius, Out, FLinearColor::White, FVector2f(WireRadius, WireBlunt)));
				}
				for (int32 Side = 0; Side < Sides && Step > 0; ++Side)
				{
					const int32 Next = (Side + 1) % Sides;
					const float Angle = 2.f * PI * (Side + 0.5f) / Sides;
					Mesh.AddQuad(0, Last[Side], Last[Next], Ring[Next], Ring[Side], FVector3f(0.f, FMath::Cos(Angle), FMath::Sin(Angle)));
				}
				Last = MoveTemp(Ring);
			}
		}
	}

	/**
	 * M_BD_Wire: a wire is thinner than a pixel from some 15 m on. Drawn as it is, it broke into dots that came and went
	 * with every step (the owner's phone, 2026-12-25). So it is never drawn narrower than a pixel, and pales toward the sky
	 * behind it by as much as it is wider than the real one. Solid, not blended: what leaves no depth is lost from the
	 * smoothed picture as soon as the camera moves. Seen from above it is land that lies behind it, not sky, so it pales
	 * toward that, and is lost in it past a wire's own distance: from the plane, sky-coloured wires lay over the fields like
	 * a net. Land from the eye's own height down: up to 15 degrees below it they kept the sky's colour, and on the way down a
	 * line's three ran together into a band beside the road, as pale as the road (drop's world, round 2, 2026-12-27). Lost,
	 * they are drawn in to nothing: three of the land's colour are still a band. The mesh gives each wire's real radius (cm)
	 * in U; in V what its sides want over a six-sided wire's 0.6 of a pixel; and in its colour's red how little of it is
	 * painted red (1: bare steel).
	 *
	 * What is thinner than the pylons' cables is a line along the road, seen from its own height as well, where woods and
	 * hills stand behind it: in the sky's colour its three were a pale river before the dark wood (round 3). It takes the
	 * wood's there, and from 72 m on it is drawn in, gone by 102, wherever it does not stand clear against the sky.
	 * The pylons' cables hang as low where they sag, before woods a few hundred metres off: they take the paler colour those
	 * have in the haze (plant review 8, 2026-12-28: a white-blue band across every far wood).
	 *
	 * With Galvanised, M_BD_ThinSteel: the same for what is also seen from arm's length, so lit, in that photograph of
	 * weathered zinc; its colour's red is then its tone.
	 */
	UMaterialInterface* MakeWireMaterial(UTexture2D* Galvanised = nullptr)
	{
		UMaterial* const Material = IronveilMapMaterials::New(IronveilMapArt::ArtRoot, Galvanised ? TEXT("M_BD_ThinSteel") : TEXT("M_BD_Wire"));
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		FIronveilMaterialGraph Graph(*Material);
		const FIronveilMaterialPin Ray = Graph.CameraRelativePosition();
		const FIronveilMaterialPin Real = Graph.Mask(Graph.TexCoord(0), true, false);
		const FIronveilMaterialPin Blunt = Graph.Mask(Graph.TexCoord(0), false, true);
		const FIronveilMaterialPin Bare = Graph.Mask(Graph.VertexColor(), true, false);
		// Half of the drawn width (cm), from one pixel's size at the wire's distance, whatever the screen or the sight's zoom.
		// Six-sided, it is seen a little narrower from some sides: 0.6 leaves a whole pixel from all of them.
		const FString Drawn = TEXT("float Pixel = max(dot(Ray, ResolvedView.ViewForward), 1.0) * 2.0 / (ResolvedView.ViewToClip[0][0] * ResolvedView.ViewSizeAndInvSize.x); float Wide = max(Real, Pixel * (0.6 + Blunt)); ");
		// Below: how far it lies under the eye's own height (a direction's Z). Way: how far off it is, in the distances at which it is lost over land.
		const FString Placed = Drawn + TEXT("float Below = -normalize(Ray).z; float Way = length(Ray) / max(Real * 7500.0, 6000.0); ");
		// Down: looking down at it by nothing (0) to 4 degrees (1). Keep: how much of its own colour is left over what is behind it.
		const FString Kept = TEXT("float Down = smoothstep(0.0, 0.07, Below); "
			"float Keep = lerp(pow(Real / Wide, 0.6), Real / Wide * (1.0 - smoothstep(0.7, 1.0, Way)), Down); "
			"float3 Behind = lerp(float3(0.27, 0.36, 0.46), float3(0.17, 0.16, 0.1), Down); ");
		// Roadside: 1 for what is thinner than a pylon's cable. Gone: how far such a wire is drawn in; none of it from 3.5 degrees over the eye
		// on. That turns within half a degree: left half drawn in, a length of it would be thinner than a pixel and break into dots.
		const FString Lined = Placed + TEXT("float Roadside = step(Real, 4.0); float Gone = Roadside * smoothstep(0.6, 0.85, Way) * smoothstep(-0.062, -0.052, Below); ");
		// Landing under a canopy the eye passes within reach of a power wire, which then lay across the whole screen as a black
		// slab: from 4.5 m on it draws in, and from 1.2 m there is none. Nobody on foot comes so near to one.
		const FString Reach = Galvanised ? Drawn + TEXT("return Out * (Wide - Real);")
			: Lined + TEXT("float Lost = max(Gone, smoothstep(1.0, 1.15, Way) * smoothstep(0.03, 0.09, Below)); return Out * (Wide * smoothstep(120.0, 450.0, length(Ray)) * (1.0 - Lost) - Real);");
		Graph.Output(Graph.Custom(*Reach, { { TEXT("Ray"), Ray }, { TEXT("Out"), Graph.VertexNormal() }, { TEXT("Real"), Real }, { TEXT("Blunt"), Blunt } }, 3), MP_WorldPositionOffset);
		if (Galvanised)
		{
			const FIronveilMaterialPin Keep = Graph.Custom(*(Placed + Kept + TEXT("return Keep;")), { { TEXT("Ray"), Ray }, { TEXT("Real"), Real }, { TEXT("Blunt"), Blunt } }, 1);
			const FIronveilMaterialPin Zinc = Graph.Texture(Galvanised, Graph.Custom(TEXT("return float2(P.x + P.y, P.z) / 90.0;"), { { TEXT("P"), Graph.WorldPosition() } }, 2));
			Graph.Output(Graph.Mul(Graph.Mul(Zinc, Graph.Color(FLinearColor(0.255f, 0.262f, 0.272f))), Graph.Mul(Bare, Keep)), MP_BaseColor);
			Graph.Output(Graph.Custom(*(Placed + Kept + TEXT("return Behind * 0.75 * (1.0 - Keep);")), { { TEXT("Ray"), Ray }, { TEXT("Real"), Real }, { TEXT("Blunt"), Blunt } }, 3), MP_EmissiveColor);
			Graph.Output(Graph.Scalar(0.5f), MP_Roughness);
			Graph.Output(Graph.Scalar(0.f), MP_Metallic);
			return IronveilMapMaterials::Finish(Material, Graph);
		}
		Material->SetShadingModel(MSM_Unlit);
		// Behind either: the land, over it a wood in some haze (the farther off, the paler), and the sky from 6 degrees over the eye on.
		const TCHAR* const BehindLine = TEXT("Behind = lerp(lerp(lerp(float3(0.13, 0.17, 0.21), float3(0.06, 0.09, 0.125), Roadside), float3(0.27, 0.36, 0.46), smoothstep(0.05, 0.1, -Below)), lerp(float3(0.17, 0.16, 0.1), float3(0.115, 0.125, 0.065), Roadside), Down); ");
		Graph.Output(Graph.Custom(*(Lined + Kept + BehindLine + TEXT("return lerp(Behind, lerp(float3(0.05, 0.022, 0.016), float3(0.022, 0.023, 0.025), Bare), Keep * (1.0 - Gone));")), { { TEXT("Ray"), Ray }, { TEXT("Real"), Real }, { TEXT("Blunt"), Blunt }, { TEXT("Bare"), Bare } }, 3), MP_EmissiveColor);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Thin steel.

	/** The water tower: half its legs' spread at the ground and at the deck, the deck's height and half its width. */
	constexpr float TowerBaseHalf = 250.f;
	constexpr float TowerTopHalf = 160.f;
	constexpr float TowerDeckZ = 1650.f;
	constexpr float TowerDeckHalf = 270.f;
	/** Where its girts go round: the bracing crosses between each two. */
	constexpr float TowerLevels[] = { 40.f, 440.f, 840.f, 1240.f, TowerDeckZ };
	const FVector2f TowerCorners[] = { FVector2f(-1.f, -1.f), FVector2f(1.f, -1.f), FVector2f(1.f, 1.f), FVector2f(-1.f, 1.f) };

	float TowerHalf(float Z)
	{
		return TowerBaseHalf + (TowerTopHalf - TowerBaseHalf) * Z / TowerDeckZ;
	}

	/** Girts round the legs, on each face a cross of bracing between them, the deck's rails and the ladder up the south face. */
	void BuildTowerSteel(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		/** A square bar's reach over its corners, a little rounded off. */
		constexpr float Reach = 0.66f;
		FRandomStream Random(41);
		auto Bar = [&](const FVector3f& From, const FVector3f& To, float Thick)
		{
			AddThinBar(Mesh, From, To, Thick * Reach, Random.FRandRange(0.78f, 1.f), true);
		};
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const FVector2f A = TowerCorners[Side];
			const FVector2f B = TowerCorners[(Side + 1) % 4];
			for (int32 Level = 1; Level < UE_ARRAY_COUNT(TowerLevels); ++Level)
			{
				const float Low = TowerLevels[Level - 1];
				const float High = TowerLevels[Level];
				Bar(FVector3f(A * TowerHalf(High), High), FVector3f(B * TowerHalf(High), High), 10.f);
				Bar(FVector3f(A * TowerHalf(Low), Low), FVector3f(B * TowerHalf(High), High), 6.f);
				Bar(FVector3f(B * TowerHalf(Low), Low), FVector3f(A * TowerHalf(High), High), 6.f);
			}
			for (const float Z : { 55.f, 105.f })
			{
				Bar(FVector3f(A * TowerDeckHalf, TowerDeckZ + Z), FVector3f(B * TowerDeckHalf, TowerDeckZ + Z), 5.f);
			}
			for (int32 Post = 0; Post < 4; ++Post)
			{
				const FVector2f At = FMath::Lerp(A, B, Post / 4.f) * TowerDeckHalf;
				Bar(FVector3f(At, TowerDeckZ + 4.f), FVector3f(At, TowerDeckZ + 108.f), 5.f);
			}
		}
		const FVector3f Foot(0.f, -TowerBaseHalf - 20.f, 240.f);
		const FVector3f Head(0.f, -TowerTopHalf - 25.f, TowerDeckZ + 100.f);
		for (const float X : { -22.f, 22.f })
		{
			Bar(Foot + FVector3f(X, 0.f, 0.f), Head + FVector3f(X, 0.f, 0.f), 5.f);
		}
		for (float Z = 260.f; Z < TowerDeckZ && bNear; Z += 35.f)
		{
			const FVector3f At = FMath::Lerp(Foot, Head, (Z - Foot.Z) / (Head.Z - Foot.Z));
			Bar(At - FVector3f(22.f, 0.f, 0.f), At + FVector3f(22.f, 0.f, 0.f), 3.f);
		}
	}

	/** A roof's aerial, its mast's foot at the origin: seven rods on a boom, the longest at its back. */
	void BuildRoofAerial(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float BoomZ = 218.f;
		AddThinBar(Mesh, FVector3f::ZeroVector, FVector3f(0.f, 0.f, 230.f), 2.8f, 0.8f, true);
		AddThinBar(Mesh, FVector3f(-57.f, 0.f, BoomZ), FVector3f(93.f, 0.f, BoomZ), 1.8f, 0.9f, true);
		for (int32 Rod = 0; Rod < 7; ++Rod)
		{
			const FVector3f At(-52.f + Rod * 23.f, 0.f, BoomZ + 2.f);
			const FVector3f Half(0.f, 42.f - Rod * 3.5f, 0.f);
			AddThinBar(Mesh, At - Half, At + Half, 0.9f, 1.f, bNear);
		}
	}

	/** A pole at Spot (map metres), its crossarm square to Along (a map direction). Returns its foot (world). */
	FVector PowerPole(FIronveilMapKit& Kit, const FVector2D& Spot, const FVector2D& Along, bool bTransformer)
	{
		const FVector Foot = Kit.Geography.GroundAt(Spot);
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Along.X, Along.Y));
		Kit.Mesh(bTransformer ? EMapMesh::PowerPoleTransformer : EMapMesh::PowerPole, FTransform(FRotator(0.f, Yaw, 0.f), Foot), EMapCollision::Block, EMapCull::Building);
		Kit.Reserve(Spot, FVector2D(0.3, 0.3), Yaw, 1.0);
		return Foot;
	}

	/** The wires from the pole standing at From to the one at To (their feet, world). */
	void PowerSpan(FIronveilMapKit& Kit, const FVector& From, const FVector& To)
	{
		const FVector A = From + FVector(0.f, 0.f, WireSideZ);
		const FVector Span = To + FVector(0.f, 0.f, WireSideZ) - A;
		const FRotator Turn(FMath::RadiansToDegrees(FMath::Atan2(Span.Z, Span.Size2D())), FMath::RadiansToDegrees(FMath::Atan2(Span.Y, Span.X)), 0.f);
		Kit.Mesh(EMapMesh::PowerWire, FTransform(Turn, A, FVector(Span.Size() / 100.f, 1.f, 1.f)), EMapCollision::None, EMapCull::Building, nullptr, false);
	}

	/** A pole's grain: upright, and along the crossarm, which lies across the line. */
	IronveilMapWallArt::FPlace PolePlace(const FIronveilMeshBuilder::FVertex& Vertex)
	{
		const FVector3f& P = Vertex.Position;
		if (P.Z > ArmTop - 20.f && P.Z < ArmTop + 1.f && FMath::Abs(P.X) < 6.5f && (FMath::Abs(P.Y) > 60.f))
		{
			IronveilMapWallArt::FPlace Place;
			Place.UV = FVector2f(P.Y, FMath::Abs(Vertex.Normal.Z) > 0.7f ? P.X : -P.Z);
			Place.U = FVector3f::RightVector;
			Place.V = FMath::Abs(Vertex.Normal.Z) > 0.7f ? FVector3f::ForwardVector : FVector3f(0.f, 0.f, -1.f);
			Place.Above = P.Z;
			return Place;
		}
		IronveilMapWallArt::FPlace Place;
		// Round it, so its checks run up the whole of it.
		Place.UV = FVector2f(-P.Z, 13.f * FMath::Atan2(P.Y, P.X));
		Place.U = FVector3f(0.f, 0.f, -1.f);
		Place.V = FVector3f(-Vertex.Normal.Y, Vertex.Normal.X, 0.f);
		Place.Above = FMath::Max(P.Z, 0.f);
		return Place;
	}

	/** One of the meshes this file saves: how to build it, its materials, when it drops to its far detail, its collision. */
	/** The hut's sheets as M_BD_Wall wears them: along its length and round its arch, or across and down its ends. */
	IronveilMapWallArt::FPlace HutPlace(const FIronveilMeshBuilder::FVertex& Vertex, float Radius)
	{
		const FVector3f& P = Vertex.Position;
		IronveilMapWallArt::FPlace Place;
		const bool bEnd = FMath::Abs(Vertex.Normal.X) > 0.6f;
		const FVector3f Outward = FVector3f(0.f, P.Y, P.Z).GetSafeNormal();
		if (bEnd)
		{
			Place.UV = FVector2f(P.Y, -P.Z);
			Place.U = FVector3f::RightVector;
		}
		else
		{
			// Its crests are half a pitch off the sheeting's own (CorrugatedArch starts in a trough).
			Place.UV = FVector2f(P.X + 10.f, Radius * FMath::Atan2(P.Y, FMath::Max(P.Z, 0.f)));
			Place.U = FVector3f::ForwardVector;
			Place.V = FVector3f(0.f, Outward.Z, -Outward.Y);
		}
		const bool bInside = bEnd ? Vertex.Normal.X * P.X < 0.f : FVector3f::DotProduct(Vertex.Normal, Outward) < -0.2f;
		Place.Below = bInside ? 20000.f : (bEnd ? FMath::Max(Radius - FMath::Abs(P.Z) - 0.2f * FMath::Abs(P.Y), 0.f) + 60.f : 200.f);
		Place.Above = bInside ? 900.f : FMath::Max(P.Z + 12.f, 0.f);
		return Place;
	}

	struct FBarrierMesh
	{
		EMapMesh Kind;
		const TCHAR* Name;
		TFunction<void(FIronveilMeshBuilder&, bool)> Build;
		TArray<UMaterialInterface*> Materials;
		float FarFrom;
		EIronveilMeshCollision Collision;
		TArray<FBox3f> Solid;
		/** With Exact collision, how many of the first sections collide (all when negative). */
		int32 CollisionSections = -1;
		/** The arch's radius of a hut finished as the walls are (IronveilMapWallArt); 0 for what keeps the plain looks. */
		float FinishedRadius = 0.f;
		/** What is added to a pole once its timber is dressed for the finish (PolePlace): it keeps the plain looks. */
		TFunction<void(FIronveilMeshBuilder&, bool)> Iron = nullptr;
	};

	// ---------------------------------------------------------------------------------------------------------------
	// Laying them out.

	/** The map point at local (X, Y) metres of a frame centred at Center turned by Yaw. */
	FVector2D LocalPoint(const FVector2D& Center, float Yaw, double X, double Y)
	{
		const double Radians = FMath::DegreesToRadians(Yaw);
		const FVector2D AxisX(FMath::Sin(Radians), FMath::Cos(Radians));
		return Center + AxisX * X + FVector2D(AxisX.Y, -AxisX.X) * Y;
	}

	/** Lays a hut's floor and frame: level at the highest ground under it, a plinth down to the lowest. Returns the frame on the floor. */
	FMapFrame HutFloor(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, float Length, float Width, EMapSurface Floor, const FLinearColor& MapColor)
	{
		float Lowest = 0.f;
		const float Highest = GroundUnder(Kit, Center, Yaw, Length + 40.f, Width + 40.f, Lowest);
		const FVector2D World = FGeo::ToWorld2D(Center);
		const FMapFrame Frame(FVector(World.X, World.Y, Highest + 12.f), Yaw);
		Kit.Footprint(Center, FVector2D(Length, Width) / 200.0, Yaw, MapColor);
		const float Plinth = Highest + 12.f - (Lowest - 40.f);
		// Half a metre proud of the arch along each side, so the slab it stands on shows (slice review 4, 2026-12-22: the hut
		// read as standing on the grass); at the ends only a lip, where the door steps come down.
		Kit.Box(Frame, Floor, FVector(0.f, 0.f, -Plinth * 0.5f), FVector(Length + 30.f, Width + 100.f, Plinth), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		return Frame;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Runs built piece by piece, for a merge (FIronveilMapKit::BeginMerge).

	/** A length of a run between two of its posts: a frame at its middle on the lower ground, and the ground along it. */
	struct FStretch
	{
		FMapFrame Frame;
		float Half = 100.f;
		/** The ground at its start and at its end (the frame's Z). */
		float From = 0.f;
		float To = 0.f;
		/** Whether the run stops at its end: a post closes it. */
		bool bClose = false;

		float GroundAt(float X) const { return FMath::Lerp(From, To, (X + Half) / (2.f * Half)); }
		FQuat Slope() const { return FRotator(FMath::RadiansToDegrees(FMath::Atan2(To - From, 2.f * Half)), 0.f, 0.f).Quaternion(); }
	};

	/** A sawn post in the ground, leaning a little, its top cut to a slope that sheds the rain. */
	void SetPost(FIronveilMapKit& Kit, const FStretch& S, float X, float Y, float Top, float Thick, EMapSurface Look, FRandomStream& Random)
	{
		const float Ground = S.GroundAt(X);
		const FQuat Lean = FRotator(Random.FRandRange(-1.3f, 1.3f), 0.f, Random.FRandRange(-1.1f, 1.1f)).Quaternion();
		const FVector Foot(X, Y, Ground - 30.f);
		Kit.Box(S.Frame, Look, Foot + Lean.RotateVector(FVector(0.f, 0.f, (Top + 30.f) * 0.5f)), FVector(Thick, Thick, Top + 30.f), Lean, EMapCollision::None, EMapCull::Prop);
		Kit.Box(S.Frame, Look, Foot + Lean.RotateVector(FVector(0.f, 0.f, Top + 30.f)), FVector(Thick - 1.f, Thick - 0.6f, 2.4f), Lean * FQuat(FVector::ForwardVector, 0.24f), EMapCollision::None,
			EMapCull::Prop);
	}

	/**
	 * A length of board fence nailed up by hand: two rails on the posts' faces following the ground, and upright boards of
	 * all widths over them, each with its own lean, foot and height; the odd one gone, snapped off or hanging by a nail.
	 * Solid between the gaps.
	 */
	void LayBoards(FIronveilMapKit& Kit, const FStretch& S, FRandomStream& Random)
	{
		const EMapSurface Look = EMapSurface::BoardGrey;
		SetPost(Kit, S, -S.Half + 5.f, 9.3f, BoardFenceHeight + Random.FRandRange(-2.f, 5.f), 9.5f, Look, Random);
		if (S.bClose)
		{
			SetPost(Kit, S, S.Half - 5.f, 9.3f, BoardFenceHeight + Random.FRandRange(-2.f, 5.f), 9.5f, Look, Random);
		}
		const FQuat Slope = S.Slope();
		for (const float Up : { 34.f, 106.f })
		{
			const FQuat Sag = Slope * FRotator(Random.FRandRange(-0.5f, 0.5f), 0.f, 0.f).Quaternion();
			Kit.Box(S.Frame, Look, FVector(0.f, 2.9f, S.GroundAt(0.f) + Up + Random.FRandRange(-1.5f, 1.5f)), FVector(S.Half * 2.f + 2.f, 3.8f, 8.6f), Sag, EMapCollision::None, EMapCull::Prop);
		}
		float SolidFrom = -S.Half;
		auto Close = [&](float X)
		{
			if (X - SolidFrom > 4.f)
			{
				const float Middle = (SolidFrom + X) * 0.5f;
				Kit.Solid(S.Frame, FVector(Middle, 4.f, S.GroundAt(Middle) + BoardFenceHeight * 0.5f), FVector(X - SolidFrom, 11.f, BoardFenceHeight));
			}
		};
		for (float X = -S.Half + 0.6f; X < S.Half - 4.f;)
		{
			const float Width = FMath::Min(Random.FRandRange(11.5f, 15.5f), S.Half - X);
			const float Middle = X + Width * 0.5f;
			const float Fate = Random.FRand();
			const float Foot = Random.FRandRange(2.f, 7.f);
			float Top = BoardFenceHeight + Random.FRandRange(-3.5f, 1.5f);
			float Lean = Random.FRandRange(-0.8f, 0.8f);
			const float Off = Random.FRandRange(-0.4f, 0.2f);
			if (Fate < 0.035f)
			{
				// Gone: seen and shot through.
				Close(X);
				SolidFrom = X + Width;
			}
			else
			{
				if (Fate < 0.06f)
				{
					Top = Random.FRandRange(48.f, 92.f);
				}
				else if (Fate < 0.085f)
				{
					Lean = Random.FRandRange(3.5f, 6.5f) * (Fate < 0.07f ? -1.f : 1.f);
				}
				const float Ground = S.GroundAt(Middle);
				Kit.Box(S.Frame, Look, FVector(Middle, Off, Ground + (Foot + Top) * 0.5f), FVector(Width, 2.f, Top - Foot), FRotator(Lean, 0.f, 0.f).Quaternion(), EMapCollision::None, EMapCull::Prop);
			}
			X += Width + Random.FRandRange(0.5f, 1.9f);
		}
		Close(S.Half);
	}

	/**
	 * A length of rendered garden wall: a plinth a hand's breadth proud, the wall, coping stones laid end to end with a
	 * weathered top, and a pier at its start (and where the run stops) on a base, under a stepped cap.
	 */
	void LayGardenWall(FIronveilMapKit& Kit, const FStretch& S, FRandomStream& Random)
	{
		constexpr float Thick = 22.f;
		constexpr float Plinth = 24.f;
		constexpr float Coping = 5.5f;
		constexpr float Pier = 36.f;
		constexpr float WallTop = GardenWallHeight - Coping - 2.f;
		const float Length = S.Half * 2.f;
		auto Part = [&](EMapSurface Look, const FVector& Center, const FVector& Size, const FQuat& Turn = FQuat::Identity)
		{
			Kit.Box(S.Frame, Look, Center, Size, Turn, EMapCollision::None, EMapCull::Prop);
		};
		Part(EMapSurface::RenderGrey, FVector(0.f, 0.f, (Plinth - 30.f) * 0.5f), FVector(Length, Thick + 6.f, Plinth + 30.f));
		Part(EMapSurface::RenderGrey, FVector(0.f, 0.f, Plinth + 0.7f), FVector(Length, Thick + 2.6f, 1.6f));
		Part(EMapSurface::PlasterCream, FVector(0.f, 0.f, (Plinth + WallTop) * 0.5f), FVector(Length, Thick, WallTop - Plinth));
		Kit.Solid(S.Frame, FVector(0.f, 0.f, (GardenWallHeight - 30.f) * 0.5f), FVector(Length, Thick + 4.f, GardenWallHeight + 30.f));
		const float From = -S.Half + Pier;
		const float To = S.bClose ? S.Half - Pier : S.Half;
		const int32 Stones = FMath::Max(1, FMath::RoundToInt((To - From) / 61.f));
		const float Stone = (To - From) / Stones;
		for (int32 Index = 0; Index < Stones; ++Index)
		{
			// The odd stone knocked off.
			if (Random.FRand() < 0.03f)
			{
				continue;
			}
			const FVector At(From + (Index + 0.5f) * Stone, Random.FRandRange(-0.5f, 0.5f), WallTop + Coping * 0.5f + Random.FRandRange(-0.1f, 0.5f));
			const FQuat Turn = FRotator(Random.FRandRange(-0.25f, 0.25f), Random.FRandRange(-0.4f, 0.4f), Random.FRandRange(-0.4f, 0.4f)).Quaternion();
			Part(EMapSurface::Concrete, At, FVector(Stone - 0.7f, Thick + 10.f, Coping), Turn);
			Part(EMapSurface::Concrete, At + FVector(0.f, 0.f, Coping * 0.5f + 0.9f), FVector(Stone - 0.7f, Thick - 5.f, 2.2f), Turn);
		}
		for (const float Side : { -1.f, 1.f })
		{
			if (Side > 0.f && !S.bClose)
			{
				continue;
			}
			const float X = Side * (S.Half - Pier * 0.5f);
			constexpr float Head = GardenWallHeight + 14.f;
			Part(EMapSurface::RenderGrey, FVector(X, 0.f, (Plinth + 2.f - 30.f) * 0.5f), FVector(Pier + 6.f, Pier + 6.f, Plinth + 32.f));
			Part(EMapSurface::PlasterCream, FVector(X, 0.f, (Plinth + Head) * 0.5f), FVector(Pier, Pier, Head - Plinth));
			Part(EMapSurface::Concrete, FVector(X, 0.f, Head + 2.8f), FVector(Pier + 11.f, Pier + 11.f, 5.6f));
			Part(EMapSurface::Concrete, FVector(X, 0.f, Head + 6.8f), FVector(Pier - 1.f, Pier - 1.f, 2.6f));
			Part(EMapSurface::Concrete, FVector(X, 0.f, Head + 9.f), FVector(Pier - 16.f, Pier - 16.f, 2.2f));
			Kit.Solid(S.Frame, FVector(X, 0.f, (Head - 24.f) * 0.5f), FVector(Pier + 4.f, Pier + 4.f, Head + 36.f));
		}
	}

	/** A board fence or a garden wall from A along Along, its openings exactly where and as wide as they are asked for, a post either side of each. */
	void FinishedRun(FIronveilMapKit& Kit, ERun Kind, const FVector2D& A, const FVector2D& Along, double Length, float Yaw, TArray<FGap> Gaps, FRandomStream& Random, float MissingChance)
	{
		Gaps.Sort([](const FGap& P, const FGap& Q) { return P.At < Q.At; });
		TArray<FVector2D> Spans;
		double Cursor = 0.0;
		for (const FGap& Gap : Gaps)
		{
			if (Gap.At - Gap.Width * 0.5 > Cursor + 0.3)
			{
				Spans.Add(FVector2D(Cursor, Gap.At - Gap.Width * 0.5));
			}
			Cursor = FMath::Max(Cursor, Gap.At + Gap.Width * 0.5);
		}
		if (Length > Cursor + 0.3)
		{
			Spans.Add(FVector2D(Cursor, Length));
		}
		const double Piece = (Kind == ERun::GardenWall ? GardenWallLength : BoardFenceLength) / 100.0;
		for (const FVector2D& Span : Spans)
		{
			const int32 Count = FMath::Max(1, FMath::RoundToInt((Span.Y - Span.X) / Piece));
			const double Step = (Span.Y - Span.X) / Count;
			TArray<bool> Open;
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const bool bMissing = MissingChance > 0.f && Random.FRand() < MissingChance;
				Open.Add(bMissing || Kit.Geography.RoadDistance(A + Along * (Span.X + (Index + 0.5) * Step)) < 1.0);
			}
			for (int32 Index = 0; Index < Count; ++Index)
			{
				if (Open[Index])
				{
					continue;
				}
				const FVector2D Start = A + Along * (Span.X + Index * Step);
				const FVector2D End = A + Along * (Span.X + (Index + 1) * Step);
				const float From = Kit.Geography.HeightAt(Start);
				const float To = Kit.Geography.HeightAt(End);
				const float Ground = FMath::Min(From, To) - 3.f;
				const FVector2D World = FGeo::ToWorld2D((Start + End) * 0.5);
				const FStretch Stretch{ FMapFrame(FVector(World.X, World.Y, Ground), Yaw), static_cast<float>(Step * 50.0), From - Ground, To - Ground, Index + 1 == Count || Open[Index + 1] };
				if (Kind == ERun::GardenWall)
				{
					LayGardenWall(Kit, Stretch, Random);
				}
				else
				{
					LayBoards(Kit, Stretch, Random);
				}
			}
		}
	}

	/** Steps down from a doorway at each end of a hut (local +-X) to the ground, and a walk route in through each. */
	void HutDoors(FIronveilMapKit& Kit, const FMapFrame& Frame, const FString& Name, float Length, float DoorwayWidth)
	{
		// In the side frame X runs along the hut's Y and Y toward its -X, so its +X end faces -Y there.
		const FMapFrame Side = Frame.Child(FVector::ZeroVector, 90.f);
		for (const float End : { 1.f, -1.f })
		{
			const float FaceY = -End * (Length * 0.5f + 5.f);
			const float Run = DoorSteps(Kit, Side, 0.f, FaceY, -End, DoorwayWidth + 40.f, EMapSurface::ConcreteDark);
			Kit.Route(Name + (End > 0.f ? TEXT(": in at the east door") : TEXT(": in at the west door")),
				{ OutsideDoor(Kit, Side, 0.f, FaceY, -End, Run), Frame.World(FVector(End * (Length * 0.5f - 150.f), 0.f, 0.f)) });
		}
	}
}

void IronveilMapBarriers::AddThinBar(FIronveilMeshBuilder& Mesh, const FVector3f& From, const FVector3f& To, float Radius, float Red, bool bClosed)
{
	constexpr int32 Sides = 4;
	/** A square bar seen face on is 0.7 of its corners' reach either side: it wants this much more of a pixel. */
	constexpr float Blunt = 0.11f;
	const FVector3f Along = (To - From).GetSafeNormal();
	const FVector3f Side = FVector3f::CrossProduct(Along, FMath::Abs(Along.Z) < 0.9f ? FVector3f::UpVector : FVector3f::ForwardVector).GetSafeNormal();
	const FVector3f Top = FVector3f::CrossProduct(Side, Along);
	auto OutAt = [&](float Turn) { return Side * FMath::Cos(2.f * PI * Turn / Sides) + Top * FMath::Sin(2.f * PI * Turn / Sides); };
	int32 Ring[2][Sides];
	for (int32 End = 0; End < 2; ++End)
	{
		for (int32 Edge = 0; Edge < Sides; ++Edge)
		{
			Ring[End][Edge] = Mesh.AddVertex((End == 0 ? From : To) + OutAt(Edge) * Radius, OutAt(Edge), FLinearColor(Red, Red, Red), FVector2f(Radius, Blunt));
		}
	}
	for (int32 Edge = 0; Edge < Sides; ++Edge)
	{
		const int32 Next = (Edge + 1) % Sides;
		Mesh.AddQuad(0, Ring[0][Edge], Ring[0][Next], Ring[1][Next], Ring[1][Edge], OutAt(Edge + 0.5f));
	}
	for (int32 End = 0; End < 2 && bClosed; ++End)
	{
		Mesh.AddQuad(0, Ring[End][0], Ring[End][1], Ring[End][2], Ring[End][3], End == 0 ? -Along : Along);
	}
}

bool IronveilMapBarriers::Build(IronveilMapArt::FLibrary& Out)
{
	using namespace IronveilMapBarriersDetail;
	constexpr float Board = BoardFenceLength * 0.5f;
	constexpr float Wall = PrecastWallLength * 0.5f;
	constexpr float Link = ChainLinkLength * 0.5f;
	constexpr float Barrier = JerseyBarrierLength * 0.5f;
	const TArray<UMaterialInterface*> PoleLooks = { IronveilMapWallArt::Fitted(Out, EMapSurface::WoodDark), Out.Surface(EMapSurface::PaintWhite), Out.Surface(EMapSurface::Metal),
		Out.Surface(EMapSurface::CraneYellow) };
	const FString Zinc = IronveilMapArt::ArtRoot / TEXT("T_BD_Concrete.T_BD_Concrete");
	UMaterialInterface* const ThinSteel = MakeWireMaterial(LoadObject<UTexture2D>(nullptr, *Zinc));
	const FBarrierMesh Meshes[] = {
		{ EMapMesh::FenceBoard, TEXT("SM_BD_FenceBoard"), BuildBoardFence, { Out.Surface(EMapSurface::BoardGrey) }, 0.12f, EIronveilMeshCollision::Simple,
		  { FBox3f(FVector3f(-Board, -1.2f, 0.f), FVector3f(Board, 10.2f, BoardFenceHeight)) } },
		{ EMapMesh::PrecastWall, TEXT("SM_BD_PrecastWall"), BuildPrecastWall, { Out.Surface(EMapSurface::Precast) }, 0.15f, EIronveilMeshCollision::Simple,
		  { FBox3f(FVector3f(-Wall, -8.f, 0.f), FVector3f(Wall, 8.f, PrecastWallHeight)), FBox3f(FVector3f(-Wall - 15.f, -15.f, 0.f), FVector3f(-Wall + 15.f, 15.f, PrecastWallHeight + 12.f)) } },
		// Solid over the coping, so the wall's top can be neither stood on nor climbed over.
		{ EMapMesh::RazorWire, TEXT("SM_BD_RazorWire"), BuildRazorWire, { Out.Surface(EMapSurface::Metal) }, 0.1f, EIronveilMeshCollision::Simple,
		  { FBox3f(FVector3f(-Wall, -40.f, 0.f), FVector3f(Wall, 40.f, 66.f)) } },
		// No collision of its own: its run sets a player-only panel along it, so shots and eyes pass through the mesh.
		{ EMapMesh::ChainLink, TEXT("SM_BD_ChainLink"), BuildChainLink, { Out.Surface(EMapSurface::Galvanised), Out.ChainLink }, 0.1f, EIronveilMeshCollision::None, {} },
		{ EMapMesh::JerseyBarrier, TEXT("SM_BD_JerseyBarrier"), BuildJerseyBarrier, { Out.Surface(EMapSurface::Precast), Out.Surface(EMapSurface::Metal) }, 0.12f,
		  EIronveilMeshCollision::Simple,
		  { FBox3f(FVector3f(-Barrier, -30.5f, 0.f), FVector3f(Barrier, 30.5f, 30.f)), FBox3f(FVector3f(-Barrier, -15.5f, 30.f), FVector3f(Barrier, 15.5f, 81.f)) } },
		{ EMapMesh::ArchHut, TEXT("SM_BD_ArchHut"), BuildArchHut,
		  { IronveilMapWallArt::Sheeting(EMapSurface::Galvanised), IronveilMapWallArt::Sheeting(EMapSurface::CladOlive), IronveilMapWallArt::Pane(),
			IronveilMapWallArt::Fitted(Out, EMapSurface::ConcreteDark) }, 0.25f, EIronveilMeshCollision::Exact, {}, -1, ArchHutRadius },
		{ EMapMesh::PowerPole, TEXT("SM_BD_PowerPole"), BuildPoleTimber, PoleLooks, 0.16f, EIronveilMeshCollision::Simple, {}, -1, 0.f,
		  [](FIronveilMeshBuilder& Mesh, bool bNear) { BuildPoleIron(Mesh, bNear, false); } },
		{ EMapMesh::PowerPoleTransformer, TEXT("SM_BD_PowerPoleTransformer"), BuildPoleTimber, PoleLooks, 0.16f, EIronveilMeshCollision::Simple, {}, -1, 0.f,
		  [](FIronveilMeshBuilder& Mesh, bool bNear) { BuildPoleIron(Mesh, bNear, true); } },
		{ EMapMesh::PowerWire, TEXT("SM_BD_PowerWire"), BuildWires, { MakeWireMaterial() }, 0.02f, EIronveilMeshCollision::None, {} },
		{ EMapMesh::TowerSteel, TEXT("SM_BD_TowerSteel"), BuildTowerSteel, { ThinSteel }, 0.2f, EIronveilMeshCollision::None, {} },
		{ EMapMesh::RoofAerial, TEXT("SM_BD_RoofAerial"), BuildRoofAerial, { ThinSteel }, 0.04f, EIronveilMeshCollision::None, {} },
		// Only the film collides: the hoops and boards lie inside it.
		{ EMapMesh::Greenhouse, TEXT("SM_BD_Greenhouse"), BuildGreenhouse, { Out.Surface(EMapSurface::Film), Out.Surface(EMapSurface::Galvanised), Out.Surface(EMapSurface::Wood) },
		  0.25f, EIronveilMeshCollision::Exact, {}, 1 },
	};
	bool bOk = true;
	for (const FBarrierMesh& Part : Meshes)
	{
		const int32 Sections = Part.Materials.Num();
		FIronveilMeshBuilder Near(Sections);
		Part.Build(Near, true);
		FIronveilMeshBuilder Far(Sections);
		Part.Build(Far, false);
		if (Part.FinishedRadius > 0.f)
		{
			auto Place = [&Part](const FIronveilMeshBuilder::FVertex& Vertex) { return HutPlace(Vertex, Part.FinishedRadius); };
			Near = IronveilMapWallArt::Dressed(Near, Sections, Place);
			Far = IronveilMapWallArt::Dressed(Far, Sections, Place);
		}
		if (Part.Iron)
		{
			FIronveilMeshBuilder* const Levels[] = { &Near, &Far };
			for (FIronveilMeshBuilder* const Level : Levels)
			{
				*Level = IronveilMapWallArt::Dressed(*Level, Sections, PolePlace);
				FIronveilMeshBuilder Iron(Sections);
				Part.Iron(Iron, Level == &Near);
				Level->Append(Iron, FTransform3f::Identity);
			}
		}
		FIronveilMeshCollisionShapes Shapes;
		Shapes.Boxes = Part.Solid;
		if (Part.Kind == EMapMesh::PowerPole || Part.Kind == EMapMesh::PowerPoleTransformer)
		{
			Shapes.Capsules.Add({ FVector3f(0.f, 0.f, PolePowerHeight * 0.5f), 13.f, PolePowerHeight - 26.f });
		}
		UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / Part.Name, { &Near, &Far }, { 1.f, Part.FarFrom }, Part.Materials, Part.Collision, Shapes,
			Part.CollisionSections);
		Out.Meshes[static_cast<int32>(Part.Kind)] = Mesh;
		bOk &= Mesh != nullptr;
		if (Mesh)
		{
			UE_LOG(LogIronveilContent, Display, TEXT("Barriers|%s|%d|%d triangles"), Part.Name, Near.NumTriangles(), Far.NumTriangles());
		}
		else
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Barriers: %s could not be saved."), Part.Name);
		}
	}
	return bOk;
}

void IronveilMapBarriers::Run(FIronveilMapKit& Kit, ERun Kind, const FVector2D& A, const FVector2D& B, const TArray<FGap>& Gaps, int32 Seed, bool bRazorWire, float MissingChance)
{
	using namespace IronveilMapBarriersDetail;
	const double Length = FVector2D::Distance(A, B);
	if (Length < 0.5)
	{
		return;
	}
	FRandomStream Random(Seed);
	const FVector2D Along = (B - A) / Length;
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Along.X, Along.Y));
	float Piece = JerseyBarrierLength;
	switch (Kind)
	{
	case ERun::BoardFence: Piece = BoardFenceLength; break;
	case ERun::PrecastWall: Piece = PrecastWallLength; break;
	case ERun::ChainLink: Piece = ChainLinkLength; break;
	case ERun::GardenWall: Piece = GardenWallLength; break;
	case ERun::JerseyBarriers: break;
	}
	const int32 Count = FMath::Max(1, FMath::RoundToInt(Length * 100.0 / Piece));
	const double Step = Length / Count;
	const float Stretch = static_cast<float>(Step * 100.0) / Piece;
	const bool bFinished = Kit.IsMerging() && (Kind == ERun::BoardFence || Kind == ERun::GardenWall);
	if (bFinished)
	{
		FinishedRun(Kit, Kind, A, Along, Length, Yaw, Gaps, Random, MissingChance);
	}
	TArray<bool> Open;
	for (int32 Index = 0; Index < Count && !bFinished; ++Index)
	{
		const double Mid = (Index + 0.5) * Step;
		const bool bGap = Gaps.ContainsByPredicate([Mid](const FGap& Gap) { return Gap.Width > 0.0 && FMath::Abs(Mid - Gap.At) < Gap.Width * 0.5; });
		const bool bMissing = MissingChance > 0.f && Random.FRand() < MissingChance;
		Open.Add(bGap || bMissing || Kit.Geography.RoadDistance(A + Along * Mid) < 1.0);
	}
	for (int32 Index = 0; Index < Open.Num(); ++Index)
	{
		if (Open[Index])
		{
			continue;
		}
		// On the lower of its two ends' ground, so neither end floats; the upper end's foot sinks a little into a slope.
		const FVector2D Start = A + Along * (Index * Step);
		const FVector2D End = A + Along * ((Index + 1) * Step);
		const float Ground = FMath::Min(Kit.Geography.HeightAt(Start), Kit.Geography.HeightAt(End)) - 3.f;
		const FVector2D World = FGeo::ToWorld2D((Start + End) * 0.5);
		const FMapFrame Frame(FVector(World.X, World.Y, Ground), Yaw);
		const float HalfSpan = static_cast<float>(Step * 50.0);
		const bool bClose = Index + 1 == Count || Open[Index + 1];
		switch (Kind)
		{
		case ERun::BoardFence:
			Kit.Mesh(EMapMesh::FenceBoard, FTransform(Frame.Rotation(), Frame.World(FVector::ZeroVector), FVector(Stretch, 1.f, 1.f)), EMapCollision::Block, EMapCull::Prop);
			if (bClose)
			{
				Kit.Box(Frame, EMapSurface::BoardGrey, FVector(HalfSpan - 4.5f, 5.7f, (BoardFenceHeight - 6.f) * 0.5f), FVector(9.f, 9.f, BoardFenceHeight - 6.f), FQuat::Identity,
					EMapCollision::Block, EMapCull::Prop);
			}
			break;
		case ERun::PrecastWall:
			Kit.Mesh(EMapMesh::PrecastWall, FTransform(Frame.Rotation(), Frame.World(FVector::ZeroVector), FVector(Stretch, 1.f, 1.f)), EMapCollision::Block, EMapCull::Building);
			if (bRazorWire)
			{
				Kit.Mesh(EMapMesh::RazorWire, FTransform(Frame.Rotation(), Frame.World(FVector(0.f, 0.f, PrecastWallHeight)), FVector(Stretch, 1.f, 1.f)), EMapCollision::Block,
					EMapCull::Prop);
			}
			if (bClose)
			{
				Kit.Box(Frame, EMapSurface::Precast, FVector(HalfSpan, 0.f, (PrecastWallHeight + 2.f) * 0.5f), FVector(30.f, 30.f, PrecastWallHeight + 22.f), FQuat::Identity,
					EMapCollision::Block, EMapCull::Building);
			}
			break;
		case ERun::ChainLink:
			Kit.Mesh(EMapMesh::ChainLink, FTransform(Frame.Rotation(), Frame.World(FVector::ZeroVector), FVector(Stretch, 1.f, 1.f)), EMapCollision::None, EMapCull::Prop);
			Kit.Box(Frame, EMapSurface::Metal, FVector(0.f, 1.5f, ChainLinkHeight * 0.5f), FVector(HalfSpan * 2.f, 6.f, ChainLinkHeight), FQuat::Identity, EMapCollision::Railing,
				EMapCull::Prop);
			if (bClose)
			{
				Kit.Cylinder(EMapSurface::Galvanised, Frame.World(FVector(HalfSpan, 0.f, (ChainLinkHeight + 3.f) * 0.5f)), 7.f, ChainLinkHeight + 13.f, Frame.Rotation(),
					EMapCollision::Block, EMapCull::Prop);
			}
			if (Kit.IsMerging())
			{
				// Each post in its own pat of concrete, standing a little out of the ground.
				for (const float Side : { -1.f, 1.f })
				{
					if (Side < 0.f || bClose)
					{
						const FVector2D At = Side < 0.f ? Start : End;
						Kit.Cylinder(EMapSurface::Concrete, Frame.World(FVector(Side * HalfSpan, 0.f, Kit.Geography.HeightAt(At) - Ground - 12.f + Random.FRandRange(-1.f, 1.5f))),
							Random.FRandRange(23.f, 29.f), 30.f, Frame.Rotation(FRotator(Random.FRandRange(-3.f, 3.f), 0.f, Random.FRandRange(-3.f, 3.f)).Quaternion()), EMapCollision::None,
							EMapCull::Prop);
					}
				}
			}
			break;
		case ERun::JerseyBarriers:
		{
			// Set down by a crane, never quite in line: a few centimetres apart, each turned a degree or two.
			const FMapFrame Set = Frame.Child(FVector(0.f, Random.FRandRange(-5.f, 5.f), 0.f), Random.FRandRange(-2.5f, 2.5f));
			const float Fit = (HalfSpan * 2.f - 8.f) / JerseyBarrierLength;
			Kit.Mesh(EMapMesh::JerseyBarrier, FTransform(Set.Rotation(), Set.World(FVector::ZeroVector), FVector(Fit, 1.f, 1.f)), EMapCollision::Block, EMapCull::Prop);
			break;
		}
		case ERun::GardenWall:
		{
			// Rendered blockwork on a darker plinth, under a concrete coping that overhangs both faces; a pier at the start
			// of every panel and one closing the run, a little taller and wider than the wall, capped.
			constexpr float Thick = 22.f;
			constexpr float Plinth = 20.f;
			constexpr float Coping = 6.f;
			constexpr float Pier = 34.f;
			const float WallTop = GardenWallHeight - Coping;
			Kit.Box(Frame, EMapSurface::RenderGrey, FVector(0.f, 0.f, Plinth * 0.5f), FVector(HalfSpan * 2.f, Thick + 2.f, Plinth + 6.f), FQuat::Identity, EMapCollision::Block,
				EMapCull::Prop);
			Kit.Box(Frame, EMapSurface::PlasterCream, FVector(0.f, 0.f, (Plinth + WallTop) * 0.5f), FVector(HalfSpan * 2.f, Thick, WallTop - Plinth), FQuat::Identity,
				EMapCollision::Block, EMapCull::Prop);
			Kit.Box(Frame, EMapSurface::Concrete, FVector(0.f, 0.f, WallTop + Coping * 0.5f), FVector(HalfSpan * 2.f, Thick + 8.f, Coping), FQuat::Identity, EMapCollision::Block,
				EMapCull::Prop);
			for (const float Side : { -1.f, 1.f })
			{
				if (Side > 0.f && !bClose)
				{
					continue;
				}
				const float X = Side * (HalfSpan - Pier * 0.5f);
				Kit.Box(Frame, EMapSurface::PlasterCream, FVector(X, 0.f, (GardenWallHeight + 10.f) * 0.5f - 3.f), FVector(Pier, Pier, GardenWallHeight + 10.f), FQuat::Identity,
					EMapCollision::Block, EMapCull::Prop);
				Kit.Box(Frame, EMapSurface::Concrete, FVector(X, 0.f, GardenWallHeight + 10.f), FVector(Pier + 8.f, Pier + 8.f, 7.f), FQuat::Identity, EMapCollision::Block,
					EMapCull::Prop);
			}
			break;
		}
		}
	}
	const FLinearColor MapColor = Kind == ERun::BoardFence ? FLinearColor(0.5f, 0.47f, 0.42f) : FLinearColor(0.6f, 0.6f, 0.58f);
	Kit.Marks.AddRect((A + B) * 0.5, FVector2D(Length * 0.5, Kind == ERun::PrecastWall ? 0.4 : 0.3), 90.f - Yaw, MapColor);
	Kit.Reserve((A + B) * 0.5, FVector2D(Length * 0.5, Kind == ERun::JerseyBarriers ? 0.4 : 0.3), Yaw, 1.5);
}

void IronveilMapBarriers::GardenGate(FIronveilMapKit& Kit, const FVector2D& Hinge, float Yaw, float Width, EMapSurface Look)
{
	const FVector2D World = FIronveilMapGeography::ToWorld2D(Hinge);
	const FMapFrame Frame(FVector(World.X, World.Y, Kit.Geography.HeightAt(Hinge) + 5.f), Yaw);
	auto Part = [&](EMapSurface Of, const FVector& Center, const FVector& Size, const FQuat& Turn = FQuat::Identity)
	{
		Kit.Box(Frame, Of, Center, Size, Turn, EMapCollision::None, EMapCull::Prop);
	};
	constexpr float Height = 98.f;
	const int32 Boards = FMath::Max(3, FMath::RoundToInt(Width / 12.f));
	const float Board = Width / Boards;
	for (int32 Index = 0; Index < Boards; ++Index)
	{
		// Its top sweeps down to the middle and up again to the latch.
		const float Across = (Index + 0.5f) / Boards * 2.f - 1.f;
		const float Top = Height - 9.f * (1.f - Across * Across);
		Part(Look, FVector((Index + 0.5f) * Board, 0.f, Top * 0.5f), FVector(Board - 0.9f, 2.f, Top));
	}
	for (const float Z : { 16.f, Height - 24.f })
	{
		Part(Look, FVector(Width * 0.5f, 2.6f, Z), FVector(Width - 3.f, 3.2f, 9.f));
		Part(EMapSurface::RustDark, FVector(Width * 0.27f, -1.5f, Z), FVector(Width * 0.52f, 0.7f, 3.6f));
		Kit.Cylinder(EMapSurface::RustDark, Frame.World(FVector(-1.f, -0.6f, Z)), 2.8f, 7.f, Frame.Rotation(), EMapCollision::None, EMapCull::Prop);
	}
	const FVector Low(6.f, 2.6f, 20.f);
	const FVector High(Width - 6.f, 2.6f, Height - 28.f);
	Part(Look, (Low + High) * 0.5f, FVector((High - Low).Size(), 3.f, 8.f), FRotationMatrix::MakeFromX(High - Low).ToQuat());
	Part(EMapSurface::RustDark, FVector(Width - 7.f, -1.6f, Height - 24.f), FVector(16.f, 1.f, 2.6f));
	Kit.Solid(Frame, FVector(Width * 0.5f, 1.f, Height * 0.5f), FVector(Width, 6.f, Height));
}

void IronveilMapBarriers::FieldGate(FIronveilMapKit& Kit, const FVector2D& Hinge, float Yaw, float Width)
{
	const FVector2D World = FIronveilMapGeography::ToWorld2D(Hinge);
	const FMapFrame Frame(FVector(World.X, World.Y, Kit.Geography.HeightAt(Hinge)), Yaw);
	auto Tube = [&](EMapSurface Look, const FVector& From, const FVector& To, float Diameter)
	{
		Kit.Cylinder(Look, Frame.World((From + To) * 0.5f), Diameter, static_cast<float>((To - From).Size()), Frame.Rotation(FRotationMatrix::MakeFromZ(To - From).ToQuat()), EMapCollision::None,
			EMapCull::Prop);
	};
	// The hanging post, stout and weathered, the gate's hooks on it.
	Kit.Box(Frame, EMapSurface::WoodDark, FVector(-12.f, 0.f, 52.f), FVector(17.f, 17.f, 185.f), FRotator(0.f, 4.f, 0.7f).Quaternion(), EMapCollision::Block, EMapCull::Prop);
	constexpr float Low = 20.f;
	constexpr float High = 114.f;
	for (const float X : { 2.f, Width - 2.f })
	{
		Tube(EMapSurface::Galvanised, FVector(X, 0.f, Low - 2.f), FVector(X, 0.f, High + 2.f), 4.8f);
	}
	for (const float Z : { Low, 38.f, 58.f, 82.f, High })
	{
		Tube(EMapSurface::Galvanised, FVector(2.f, 0.f, Z), FVector(Width - 2.f, 0.f, Z), Z == High || Z == Low ? 4.4f : 3.4f);
	}
	Tube(EMapSurface::Galvanised, FVector(Width * 0.5f, 2.f, Low), FVector(Width * 0.5f, 2.f, High), 3.2f);
	Tube(EMapSurface::Galvanised, FVector(4.f, 2.f, Low), FVector(Width * 0.5f, 2.f, High), 3.2f);
	Tube(EMapSurface::Galvanised, FVector(Width - 4.f, 2.f, Low), FVector(Width * 0.5f, 2.f, High), 3.2f);
	for (const float Z : { Low + 6.f, High - 6.f })
	{
		Kit.Box(Frame, EMapSurface::RustDark, FVector(-4.f, 0.f, Z), FVector(14.f, 2.f, 3.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
	}
	Kit.Box(Frame, EMapSurface::Metal, FVector(Width * 0.5f, 0.f, 62.f), FVector(Width, 6.f, 110.f), FQuat::Identity, EMapCollision::Railing, EMapCull::Prop);
}

void IronveilMapBarriers::ArchHut(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, int32 Seed)
{
	using namespace IronveilMapBarriersDetail;
	FRandomStream Random(Seed);
	constexpr float Half = ArchHutLength * 0.5f;
	constexpr float R = ArchHutRadius;
	const FMapFrame Frame = HutFloor(Kit, Center, Yaw, ArchHutLength, 2.f * R, EMapSurface::ConcreteDark, FLinearColor(0.7f, 0.72f, 0.74f));
	Kit.Mesh(EMapMesh::ArchHut, FTransform(Frame.Rotation(), Frame.World(FVector::ZeroVector)), EMapCollision::Block, EMapCull::Building);
	UE_LOG(LogIronveilContent, Display, TEXT("Barriers|Arched hut|%.1f|%.1f"), Center.X, Center.Y);
	HutDoors(Kit, Frame, FString::Printf(TEXT("Arched hut (%.0f, %.0f)"), Center.X, Center.Y), ArchHutLength, 180.f);
	// The doors' two leaves folded back flat against each end wall, outside, in plain galvanised sheet against the olive
	// (grey boards read as stone slabs beside the doorway, stained ones as orange; slice reviews 8, 2026-12-22).
	for (const float End : { 1.f, -1.f })
	{
		for (const float Leaf : { -1.f, 1.f })
		{
			const FMapFrame Hinge = Frame.Child(FVector(End * (Half + 4.f), Leaf * 90.f, 0.f), Leaf * 90.f);
			Kit.Mesh(EMapMesh::DoorPlank, FTransform(Hinge.Rotation(), Hinge.World(FVector::ZeroVector), FVector(1.2f, 1.f, 0.96f)), EMapCollision::None, EMapCull::Prop,
				IronveilMapWallArt::Fitted(Kit.Art, EMapSurface::Galvanised));
		}
		if (Kit.IsMerging())
		{
			// A lamp over the doorway, the supply's box and its conduit beside it.
			IronveilMapFittings::FFace Wall;
			Wall.In = Frame.Child(FVector::ZeroVector, 90.f);
			Wall.FaceY = -End * (Half - 4.f);
			Wall.Outward = -End;
			IronveilMapFittings::BulkheadLamp(Kit, Wall, 0.f, 258.f);
			if (End > 0.f)
			{
				IronveilMapFittings::MeterBox(Kit, Wall, 215.f, 128.f);
				IronveilMapFittings::Pipe(Kit, Wall, EMapSurface::Galvanised, 215.f, 170.f, 262.f, 3.f);
			}
			else
			{
				IronveilMapFittings::Louvre(Kit, Wall, -190.f, 170.f, 60.f, 44.f, EMapSurface::Galvanised);
			}
		}
	}
	if (Kit.IsMerging())
	{
		// A stove's flue out through the arch, its collar and cowl, and a pair of ridge vents.
		const FVector Flue(-330.f, -150.f, 0.f);
		const float Shell = FMath::Sqrt(R * R - Flue.Y * Flue.Y);
		Kit.Cylinder(EMapSurface::RustDark, Frame.World(Flue + FVector(0.f, 0.f, Shell + 28.f)), 17.f, 130.f, Frame.Rotation(), EMapCollision::None, EMapCull::Prop);
		Kit.Cylinder(EMapSurface::Galvanised, Frame.World(Flue + FVector(0.f, 0.f, Shell + 5.f)), 34.f, 12.f, Frame.Rotation(FQuat(FVector::ForwardVector, 0.4f)), EMapCollision::None,
			EMapCull::Prop);
		IronveilMapFittings::FlueCap(Kit, Frame, Flue + FVector(0.f, 0.f, Shell + 93.f), 17.f, EMapSurface::RustDark);
		for (const float X : { -120.f, 220.f })
		{
			Kit.Cylinder(EMapSurface::Galvanised, Frame.World(FVector(X, 0.f, R + 10.f)), 30.f, 26.f, Frame.Rotation(), EMapCollision::None, EMapCull::Prop);
			Kit.Cylinder(EMapSurface::Galvanised, Frame.World(FVector(X, 0.f, R + 29.f)), 46.f, 14.f, Frame.Rotation(), EMapCollision::None, EMapCull::Prop);
		}
	}
	// Inside, under the arch where it is still high enough: shelving down one side, crates and a bench down the other.
	FurnitureShelves(Kit, Frame.Child(FVector(-180.f, R - 120.f, 0.f), 0.f), 400.f);
	FurnitureCrates(Kit, Frame.Child(FVector(240.f, -R + 140.f, 0.f), 180.f));
	FurnitureDesk(Kit, Frame.Child(FVector(-260.f, -R + 130.f, 0.f), 180.f));
	Kit.Mesh(EMapMesh::Generator, FTransform(Frame.Rotation(), Frame.World(FVector(330.f, R - 150.f, 0.f))), EMapCollision::Block, EMapCull::Small);
	Kit.Loot(Frame.World(FVector(-60.f, 40.f, 0.f)), ELootTier::Medium, Random, ELootTheme::Warehouse);
	Kit.Loot(Frame.World(FVector(260.f, 60.f, 0.f)), ELootTier::Basic, Random, ELootTheme::Industrial);
}

void IronveilMapBarriers::Greenhouse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, int32 Seed)
{
	using namespace IronveilMapBarriersDetail;
	FRandomStream Random(Seed);
	constexpr float Half = GreenhouseLength * 0.5f;
	constexpr float R = GreenhouseRadius;
	const FMapFrame Frame = HutFloor(Kit, Center, Yaw, GreenhouseLength, 2.f * R, EMapSurface::Earth, FLinearColor(0.86f, 0.87f, 0.85f));
	// Film lets the light through: no shadow of its own, so the beds inside lie in the sun.
	Kit.Mesh(EMapMesh::Greenhouse, FTransform(Frame.Rotation(), Frame.World(FVector::ZeroVector)), EMapCollision::Block, EMapCull::Building, nullptr, false);
	UE_LOG(LogIronveilContent, Display, TEXT("Barriers|Greenhouse|%.1f|%.1f"), Center.X, Center.Y);
	HutDoors(Kit, Frame, FString::Printf(TEXT("Greenhouse (%.0f, %.0f)"), Center.X, Center.Y), GreenhouseLength, 160.f);
	if (Kit.IsMerging())
	{
		// Boards on stakes hold in the raised earth the tunnel stands on.
		constexpr float KerbX = GreenhouseLength * 0.5f + 17.5f;
		constexpr float KerbY = R + 52.5f;
		for (const float Side : { -1.f, 1.f })
		{
			for (int32 Course = 0; Course < 3; ++Course)
			{
				const float Z = -6.f - Course * 19.5f;
				const float Out = Random.FRandRange(-0.6f, 0.6f);
				Kit.Box(Frame, EMapSurface::BoardGrey, FVector(0.f, Side * (KerbY + Out), Z), FVector(2.f * KerbX + 10.f, 5.f, 18.8f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
				Kit.Box(Frame, EMapSurface::BoardGrey, FVector(Side * (KerbX + Out), 0.f, Z), FVector(5.f, 2.f * KerbY, 18.8f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
			for (float Along = -KerbX + 40.f; Along < KerbX; Along += 180.f)
			{
				Kit.Box(Frame, EMapSurface::WoodDark, FVector(Along, Side * (KerbY + 6.f), -24.f), FVector(8.f, 7.f, 62.f + Random.FRandRange(-4.f, 4.f)), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
			for (const float Across : { -0.92f, -0.5f, 0.5f, 0.92f })
			{
				Kit.Box(Frame, EMapSurface::WoodDark, FVector(Side * (KerbX + 6.f), Across * KerbY, -24.f), FVector(7.f, 8.f, 62.f + Random.FRandRange(-4.f, 4.f)), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
		}
	}
	// Two raised beds, straw laid over them, either side of a path down the middle.
	for (const float Side : { -1.f, 1.f })
	{
		Kit.Box(Frame, EMapSurface::Earth, FVector(0.f, Side * 175.f, 11.f), FVector(GreenhouseLength - 320.f, 100.f, 22.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::Straw, FVector(0.f, Side * 175.f, 23.f), FVector(GreenhouseLength - 340.f, 88.f, 3.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		// The beds kept in by boards on stakes.
		constexpr float BedLength = GreenhouseLength - 320.f;
		for (const float Edge : { -1.f, 1.f })
		{
			const float Y = Side * 175.f + Edge * 51.5f;
			Kit.Box(Frame, EMapSurface::Wood, FVector(0.f, Y, 12.f), FVector(BedLength + 6.f, 3.f, 25.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			for (float X = -BedLength * 0.5f + 20.f; X < BedLength * 0.5f; X += 190.f)
			{
				Kit.Box(Frame, EMapSurface::WoodDark, FVector(X, Y + Edge * 3.2f, 12.f), FVector(5.f, 3.6f, 30.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
			Kit.Box(Frame, EMapSurface::Wood, FVector(Edge * (BedLength * 0.5f + 1.5f), Side * 175.f, 12.f), FVector(3.f, 100.f, 25.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		}
	}
	FurnitureCrates(Kit, Frame.Child(FVector(Half - 100.f, -R + 110.f, 0.f), 180.f));
	Kit.Mesh(EMapMesh::WaterDrum, FTransform(Frame.Rotation(), Frame.World(FVector(-Half + 100.f, R - 90.f, 0.f))), EMapCollision::Block, EMapCull::Small);
	Kit.Loot(Frame.World(FVector(-200.f, 0.f, 0.f)), ELootTier::Basic, Random, ELootTheme::Residential);
	Kit.Loot(Frame.World(FVector(300.f, 0.f, 0.f)), ELootTier::Basic, Random, ELootTheme::Residential);
}

void IronveilMapBarriers::WaterTower(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, int32 Seed)
{
	using namespace IronveilMapBarriersDetail;
	FRandomStream Random(Seed);
	constexpr float BaseHalf = TowerBaseHalf;
	constexpr float TopHalf = TowerTopHalf;
	constexpr float DeckZ = TowerDeckZ;
	constexpr float TankDiameter = 420.f;
	constexpr float TankHeight = 360.f;
	// On the lowest of its four feet, each footing standing proud of the ground where the land falls away.
	float Ground = TNumericLimits<float>::Max();
	const FVector2D WorldCenter = FGeo::ToWorld2D(Center);
	const FMapFrame Probe(FVector(WorldCenter.X, WorldCenter.Y, 0.f), Yaw);
	for (const FVector2D Foot : { FVector2D(-1.0, -1.0), FVector2D(1.0, -1.0), FVector2D(1.0, 1.0), FVector2D(-1.0, 1.0) })
	{
		const FVector World = Probe.World(FVector(Foot.X * BaseHalf, Foot.Y * BaseHalf, 0.f));
		Ground = FMath::Min(Ground, Kit.Geography.HeightAt(FGeo::FromWorld2D(FVector2D(World))));
	}
	const FMapFrame Frame(FVector(WorldCenter.X, WorldCenter.Y, Ground), Yaw);
	// A straight member between two points of the frame, its section Thick square.
	auto Member = [&Kit, &Frame](EMapSurface Look, const FVector& From, const FVector& To, float Thick, EMapCollision Collision)
	{
		const FVector Along = To - From;
		const FQuat Rotation = FRotationMatrix::MakeFromZ(Along.GetSafeNormal()).ToQuat();
		Kit.Box(Frame, Look, (From + To) * 0.5f, FVector(Thick, Thick, Along.Size()), Rotation, Collision, EMapCull::Building);
	};
	const FVector2D Corners[] = { { -1.0, -1.0 }, { 1.0, -1.0 }, { 1.0, 1.0 }, { -1.0, 1.0 } };
	for (const FVector2D& Corner : Corners)
	{
		const FVector Foot(Corner.X * BaseHalf, Corner.Y * BaseHalf, 0.f);
		Kit.Box(Frame, EMapSurface::Concrete, Foot + FVector(0.f, 0.f, 10.f), FVector(70.f, 70.f, 60.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		Member(EMapSurface::Galvanised, Foot + FVector(0.f, 0.f, 40.f), FVector(Corner.X * TopHalf, Corner.Y * TopHalf, DeckZ), 18.f, EMapCollision::Block);
	}
	// Its girts, bracing, rails and ladder: under a pixel from 60 m, as boxes they broke into dots that came and went.
	Kit.Mesh(EMapMesh::TowerSteel, FTransform(Frame.Rotation(), Frame.World(FVector::ZeroVector)), EMapCollision::None, EMapCull::Never);
	for (int32 Level = 0; Level < UE_ARRAY_COUNT(TowerLevels); ++Level)
	{
		const float Z = TowerLevels[Level];
		const float Half = TowerHalf(Z);
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const FVector2D A = Corners[Side];
			const FVector2D B = Corners[(Side + 1) % 4];
			if (Level > 0)
			{
				const float Z0 = TowerLevels[Level - 1];
				const float Half0 = TowerHalf(Z0);
				if (Kit.IsMerging())
				{
					// The plates the bracing is bolted to, at each leg and where the cross meets: they rust first.
					const FVector Leg(A.X * Half, A.Y * Half, Z);
					Kit.Box(Frame, EMapSurface::RustDark, Leg + FVector(0.f, 0.f, -4.f), FVector(20.5f, 20.5f, 24.f), FQuat::Identity, EMapCollision::None, EMapCull::Building);
					const float Share = Half0 / (Half0 + Half);
					const float MidZ = FMath::Lerp(Z0, Z, Share);
					const float MidHalf = TowerHalf(MidZ);
					const FVector2D Between = (A + B) * 0.5;
					const bool bAlongX = FMath::Abs(Between.Y) > 0.5;
					Kit.Box(Frame, EMapSurface::RustDark, FVector(Between.X * MidHalf, Between.Y * MidHalf, MidZ), bAlongX ? FVector(20.f, 7.f, 20.f) : FVector(7.f, 20.f, 20.f), FQuat::Identity,
						EMapCollision::None, EMapCull::Building);
				}
			}
		}
	}
	// The deck round the tank: steel grating on two beams each way.
	constexpr float DeckHalf = TowerDeckHalf;
	Kit.Box(Frame, EMapSurface::Galvanised, FVector(0.f, 0.f, DeckZ + 6.f), FVector(DeckHalf * 2.f, DeckHalf * 2.f, 6.f), FQuat::Identity, EMapCollision::Block,
		EMapCull::Building);
	for (const float Y : { -TopHalf, TopHalf })
	{
		Kit.Box(Frame, EMapSurface::Galvanised, FVector(0.f, Y, DeckZ - 10.f), FVector(DeckHalf * 2.f, 14.f, 24.f), FQuat::Identity, EMapCollision::None, EMapCull::Building);
		Kit.Box(Frame, EMapSurface::Galvanised, FVector(Y, 0.f, DeckZ - 10.f), FVector(14.f, DeckHalf * 2.f, 24.f), FQuat::Identity, EMapCollision::None, EMapCull::Building);
	}
	// The tank: painted steel weathered by the rain, a band at each seam, a low roof with its rim and a vent.
	const float TankZ = DeckZ + 12.f;
	const EMapSurface TankLook = Random.FRand() < 0.5f ? EMapSurface::PaintGreen : EMapSurface::Galvanised;
	Kit.Cylinder(TankLook, Frame.World(FVector(0.f, 0.f, TankZ + TankHeight * 0.5f)), TankDiameter, TankHeight, Frame.Rotation(), EMapCollision::Block, EMapCull::Building);
	for (const float Z : { 8.f, TankHeight * 0.5f, TankHeight - 8.f })
	{
		Kit.Cylinder(EMapSurface::RustDark, Frame.World(FVector(0.f, 0.f, TankZ + Z)), TankDiameter + 6.f, 8.f, Frame.Rotation(), EMapCollision::None, EMapCull::Building);
	}
	Kit.Cylinder(TankLook, Frame.World(FVector(0.f, 0.f, TankZ + TankHeight + 8.f)), TankDiameter + 24.f, 16.f, Frame.Rotation(), EMapCollision::Block, EMapCull::Building);
	Kit.Cylinder(TankLook, Frame.World(FVector(0.f, 0.f, TankZ + TankHeight + 30.f)), TankDiameter * 0.62f, 30.f, Frame.Rotation(), EMapCollision::None, EMapCull::Building);
	Kit.Cylinder(EMapSurface::RustDark, Frame.World(FVector(60.f, 0.f, TankZ + TankHeight + 70.f)), 30.f, 60.f, Frame.Rotation(), EMapCollision::None, EMapCull::Building);
	// A downpipe from the tank's foot to a valve at the ground.
	Member(EMapSurface::RustDark, FVector(40.f, 40.f, TankZ), FVector(40.f, 40.f, 60.f), 14.f, EMapCollision::None);
	Kit.Box(Frame, EMapSurface::RustDark, FVector(40.f, 40.f, 50.f), FVector(30.f, 30.f, 30.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
	Kit.Footprint(Center, FVector2D(BaseHalf + 40.f) / 100.0, Yaw, FLinearColor(0.55f, 0.58f, 0.6f));
	Kit.Reserve(Center, FVector2D(BaseHalf + 40.f) / 100.0, Yaw, 1.0);
}

void IronveilMapBarriers::PowerLines(FIronveilMapKit& Kit)
{
	using namespace IronveilMapBarriersDetail;
	using FRoad = FIronveilMapGeography::FRoad;
	constexpr double Spacing = 40.0;
	constexpr int32 TransformerEvery = 7;
	int32 Poles = 0;
	int32 Spans = 0;
	int32 Lines = 0;
	int32 Refused = 0;
	const TArray<FRoad>& Roads = Kit.Geography.GetRoads();
	for (int32 RoadIndex = 0; RoadIndex < Roads.Num(); ++RoadIndex)
	{
		const FRoad& Road = Roads[RoadIndex];
		if (!Road.bPaved || (Road.Kind != FRoad::EKind::Highway && Road.Kind != FRoad::EKind::Local) || Road.Points.Num() < 2)
		{
			continue;
		}
		// Down one side of the road, the sides taken in turn from road to road, a pole every 40 m beyond the verge.
		// Just past the verge ReserveRoads keeps clear (3 m along the highway, 2 m along a local road).
		constexpr double BeyondEdge = 4.0;
		const double Side = RoadIndex % 2 == 0 ? 1.0 : -1.0;
		const double Offset = Road.Width * 0.5 + BeyondEdge;
		TArray<double> Along = { 0.0 };
		for (int32 Point = 1; Point < Road.Points.Num(); ++Point)
		{
			Along.Add(Along.Last() + FVector2D::Distance(Road.Points[Point - 1], Road.Points[Point]));
		}
		// Where the poles can stand, in runs whose wires run clear: over nothing built, not hanging over this road.
		TArray<TArray<FVector2D>> Runs;
		TArray<FVector2D> Tangents;
		bool bBroken = true;
		int32 Segment = 1;
		for (double S = 12.0; S < Along.Last() - 12.0; S += Spacing)
		{
			while (Segment < Along.Num() - 1 && Along[Segment] < S)
			{
				++Segment;
			}
			const FVector2D A = Road.Points[Segment - 1];
			const FVector2D B = Road.Points[Segment];
			const FVector2D Tangent = (B - A).GetSafeNormal();
			const double T = (S - Along[Segment - 1]) / FMath::Max(Along[Segment] - Along[Segment - 1], 0.01);
			const FVector2D Spot = FMath::Lerp(A, B, T) + FVector2D(-Tangent.Y, Tangent.X) * Side * Offset;
			const bool bStands = !Kit.Geography.IsWater(Spot, 30.f) && Kit.IsFree(Spot, 0.3) && !Kit.NearKeepClear(Spot, 2.0)
				&& Kit.Geography.RoadDistance(Spot) > BeyondEdge - 1.0;
			if (!bStands)
			{
				++Refused;
				bBroken = true;
				continue;
			}
			bool bClear = !bBroken;
			for (int32 Sample = 1; bClear && Sample < 10; ++Sample)
			{
				const FVector2D P = FMath::Lerp(Runs.Last().Last(), Spot, Sample / 10.0);
				// RoadDistance is from the nearest road's edge: the arm's outer wire hangs 0.8 m nearer the road than the pole.
				bClear = Kit.IsFree(P, 0.2) && Kit.Geography.RoadDistance(P) > 1.5;
			}
			if (!bClear)
			{
				Runs.AddDefaulted();
			}
			Runs.Last().Add(Spot);
			Tangents.Add(Tangent);
			bBroken = false;
		}
		// A pole alone carries nothing, so only runs of two or more are built.
		int32 Spot = 0;
		for (const TArray<FVector2D>& Run : Runs)
		{
			if (Run.Num() < 2)
			{
				Spot += Run.Num();
				continue;
			}
			FVector Previous = FVector::ZeroVector;
			for (int32 Index = 0; Index < Run.Num(); ++Index)
			{
				const FVector Foot = PowerPole(Kit, Run[Index], Tangents[Spot++], Poles % TransformerEvery == TransformerEvery - 1);
				++Poles;
				if (Index > 0)
				{
					PowerSpan(Kit, Previous, Foot);
					const FVector2D From = Run[Index - 1];
					Kit.Reserve((From + Run[Index]) * 0.5, FVector2D(FVector2D::Distance(From, Run[Index]) * 0.5, 0.4),
						FMath::RadiansToDegrees(FMath::Atan2(Run[Index].X - From.X, Run[Index].Y - From.Y)), 2.0);
					++Spans;
				}
				Previous = Foot;
			}
			UE_LOG(LogIronveilContent, Display, TEXT("Barriers|Power line|%.0f|%.0f|%d poles"), Run[0].X, Run[0].Y, Run.Num());
			++Lines;
		}
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Power lines: %d poles, %d spans of wire in %d runs along the paved roads; %d spots had no room for a pole."), Poles, Spans, Lines,
		Refused);
}

void IronveilMapBarriers::AddShowcaseItems(TArray<FIronveilShowcaseItem>& Out)
{
	using IronveilMapShowcase::FaceWalk;
	const TCHAR* Walls = TEXT("Stairs, railings, walls and fences");
	auto Straight = [&Out, Walls](const TCHAR* Name, ERun Kind, TArray<FGap> Gaps, int32 Seed, bool bRazorWire)
	{
		Out.Add({ Walls, Name, FVector2D(14.0, 3.0), [Kind, Gaps, Seed, bRazorWire](FIronveilMapKit& Kit, const FVector2D& Center)
		{
			Run(Kit, Kind, Center - FVector2D(6.0, 0.0), Center + FVector2D(6.0, 0.0), Gaps, Seed, bRazorWire);
		} });
	};
	Straight(TEXT("Board fence"), ERun::BoardFence, { { 8.0, 2.0 } }, 9101, false);
	Straight(TEXT("Precast wall with razor wire"), ERun::PrecastWall, {}, 9102, true);
	Straight(TEXT("Chain-link fence"), ERun::ChainLink, { { 7.5, 3.0 } }, 9103, false);
	Straight(TEXT("Jersey barriers"), ERun::JerseyBarriers, {}, 9104, false);
	Out.Add({ TEXT("Power lines"), TEXT("Power line (three poles, a transformer)"), FVector2D(64.0, 4.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		using namespace IronveilMapBarriersDetail;
		const FVector2D Along(1.0, 0.0);
		const FVector West = PowerPole(Kit, Center - FVector2D(30.0, 0.0), Along, false);
		const FVector Middle = PowerPole(Kit, Center, Along, true);
		const FVector East = PowerPole(Kit, Center + FVector2D(30.0, 0.0), Along, false);
		PowerSpan(Kit, West, Middle);
		PowerSpan(Kit, Middle, East);
	} });
	Out.Add({ TEXT("Sheds and huts"), TEXT("Arched hut"), FVector2D(16.0, 10.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { ArchHut(Kit, Center, FaceWalk, 9105); } });
	Out.Add({ TEXT("Sheds and huts"), TEXT("Greenhouse tunnel"), FVector2D(19.0, 8.5), [](FIronveilMapKit& Kit, const FVector2D& Center) { Greenhouse(Kit, Center, FaceWalk, 9106); } });
}
