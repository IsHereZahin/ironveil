#include "IronveilMapBarriers.h"

#include "Engine/StaticMesh.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapGeography.h"
#include "IronveilMapKit.h"
#include "IronveilMapShowcase.h"
#include "IronveilMeshBuilder.h"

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
				HoopShade = 0.8f + 0.2f * FMath::Sin(PI * Bay);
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
			// Battens over the sheets' joints, 30 cm apart, each a shade of its own: down the sides above the skirt, and
			// over the doorway and the window.
			const float X0 = FMath::Min(X, X + End * 2.f);
			auto Batten = [&](float Y, float Bottom)
			{
				const float Top = FMath::Sqrt(FMath::Max(R * R - Y * Y, 0.f)) - 6.f;
				if (Top > Bottom + 10.f)
				{
					Box(Mesh, 1, FVector3f(X0, Y - 3.f, Bottom), FVector3f(X0 + 2.f, Y + 3.f, Top), 0.74f + 0.16f * Hash(FMath::RoundToInt(Y), 59), 0.8f, 60.f);
				}
			};
			for (float Y = 120.f; Y < R - 20.f; Y += 30.f)
			{
				Batten(Y, Skirt + 5.f);
				Batten(-Y, Skirt + 5.f);
			}
			for (const float Y : { -75.f, 75.f })
			{
				Batten(Y, DoorHeight + 10.f);
			}
			for (const float Y : { -45.f, -15.f, 15.f, 45.f })
			{
				Batten(Y, 342.f);
			}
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

	/**
	 * A slim spun-concrete pole (its foot 60 cm in the ground, stained darker low down where rain splashes it), a steel
	 * crossarm across the line (local Y) on two braces (section 2), three porcelain insulators (section 1); with
	 * bTransformer, a steel transformer drum on two brackets below the arm (section 2).
	 */
	void BuildPole(FIronveilMeshBuilder& Mesh, bool bNear, bool bTransformer)
	{
		const int32 Sides = bNear ? 10 : 5;
		const FLinearColor Top = Seen(0.97f);
		Mesh.AddTube(0, FVector3f(0.f, 0.f, -60.f), FVector3f::UpVector, PolePowerHeight + 60.f, 13.f, 8.5f, Sides, Seen(0.74f), true, &Top);
		Box(Mesh, 2, FVector3f(-5.f, -SideReach - 15.f, ArmTop - 9.f), FVector3f(5.f, SideReach + 15.f, ArmTop), 0.75f);
		for (const float Side : { -1.f, 1.f })
		{
			// A flat brace from the pole up to the arm, 50 cm out.
			const FQuat4f Turn(FVector3f(1.f, 0.f, 0.f), FMath::Atan2(60.f, Side * 50.f));
			const FVector3f Middle(0.f, Side * 25.f, ArmTop - 40.f);
			Box(Mesh, 2, Middle - FVector3f(1.5f, 39.f, 2.f), Middle + FVector3f(1.5f, 39.f, 2.f), 0.7f, 1.f, 1.f, Turn, Middle);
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
	 * WireSag at the middle: stretched along X to the next pole, and turned up or down to its height.
	 */
	void BuildWires(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		const int32 Segments = bNear ? 12 : 6;
		const int32 Sides = bNear ? 4 : 3;
		for (const FVector3f& End : { FVector3f(0.f, -SideReach, 0.f), FVector3f(0.f, SideReach, 0.f), FVector3f(0.f, 0.f, WireTopZ - WireSideZ) })
		{
			auto At = [&End](float T) { return End + FVector3f(100.f * T, 0.f, -WireSag * 4.f * T * (1.f - T)); };
			for (int32 Step = 0; Step < Segments; ++Step)
			{
				const FVector3f A = At(static_cast<float>(Step) / Segments);
				const FVector3f B = At(static_cast<float>(Step + 1) / Segments);
				// A little thicker than a real conductor, so it reads as an unbroken line 40 m off rather than dashes.
				Mesh.AddTube(0, A, (B - A).GetSafeNormal(), (B - A).Size(), 1.6f, 1.6f, Sides, Seen(1.f), false);
			}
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

	/** One of the meshes this file saves: how to build it, its materials, when it drops to its far detail, its collision. */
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

bool IronveilMapBarriers::Build(IronveilMapArt::FLibrary& Out)
{
	using namespace IronveilMapBarriersDetail;
	constexpr float Board = BoardFenceLength * 0.5f;
	constexpr float Wall = PrecastWallLength * 0.5f;
	constexpr float Link = ChainLinkLength * 0.5f;
	constexpr float Barrier = JerseyBarrierLength * 0.5f;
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
		  { Out.Surface(EMapSurface::Galvanised), Out.Surface(EMapSurface::CladOlive), Out.Surface(EMapSurface::Window), Out.Surface(EMapSurface::ConcreteDark) }, 0.25f,
		  EIronveilMeshCollision::Exact, {} },
		{ EMapMesh::PowerPole, TEXT("SM_BD_PowerPole"), [](FIronveilMeshBuilder& Mesh, bool bNear) { BuildPole(Mesh, bNear, false); },
		  { Out.Surface(EMapSurface::Precast), Out.Surface(EMapSurface::PaintWhite), Out.Surface(EMapSurface::Metal) }, 0.04f, EIronveilMeshCollision::Simple, {} },
		{ EMapMesh::PowerPoleTransformer, TEXT("SM_BD_PowerPoleTransformer"), [](FIronveilMeshBuilder& Mesh, bool bNear) { BuildPole(Mesh, bNear, true); },
		  { Out.Surface(EMapSurface::Precast), Out.Surface(EMapSurface::PaintWhite), Out.Surface(EMapSurface::Metal) }, 0.04f, EIronveilMeshCollision::Simple, {} },
		{ EMapMesh::PowerWire, TEXT("SM_BD_PowerWire"), BuildWires, { Out.Surface(EMapSurface::PaintBlack) }, 0.02f, EIronveilMeshCollision::None, {} },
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
	TArray<bool> Open;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const double Mid = (Index + 0.5) * Step;
		const bool bGap = Gaps.ContainsByPredicate([Mid](const FGap& Gap) { return Gap.Width > 0.0 && FMath::Abs(Mid - Gap.At) < Gap.Width * 0.5; });
		const bool bMissing = MissingChance > 0.f && Random.FRand() < MissingChance;
		Open.Add(bGap || bMissing || Kit.Geography.RoadDistance(A + Along * Mid) < 1.0);
	}
	for (int32 Index = 0; Index < Count; ++Index)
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
				Kit.Art.Surface(EMapSurface::Galvanised));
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
	// Two raised beds, straw laid over them, either side of a path down the middle.
	for (const float Side : { -1.f, 1.f })
	{
		Kit.Box(Frame, EMapSurface::Earth, FVector(0.f, Side * 175.f, 11.f), FVector(GreenhouseLength - 320.f, 100.f, 22.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::Straw, FVector(0.f, Side * 175.f, 23.f), FVector(GreenhouseLength - 340.f, 88.f, 3.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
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
	constexpr float BaseHalf = 250.f;
	constexpr float TopHalf = 160.f;
	constexpr float DeckZ = 1650.f;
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
	auto HalfAt = [](float Z) { return BaseHalf + (TopHalf - BaseHalf) * Z / DeckZ; };
	const FVector2D Corners[] = { { -1.0, -1.0 }, { 1.0, -1.0 }, { 1.0, 1.0 }, { -1.0, 1.0 } };
	for (const FVector2D& Corner : Corners)
	{
		const FVector Foot(Corner.X * BaseHalf, Corner.Y * BaseHalf, 0.f);
		Kit.Box(Frame, EMapSurface::Concrete, Foot + FVector(0.f, 0.f, 10.f), FVector(70.f, 70.f, 60.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
		Member(EMapSurface::Galvanised, Foot + FVector(0.f, 0.f, 40.f), FVector(Corner.X * TopHalf, Corner.Y * TopHalf, DeckZ), 18.f, EMapCollision::Block);
	}
	// Girts round the legs every four metres, and on each face a cross of bracing between each pair of girts.
	constexpr float Levels[] = { 40.f, 440.f, 840.f, 1240.f, DeckZ };
	for (int32 Level = 0; Level < UE_ARRAY_COUNT(Levels); ++Level)
	{
		const float Z = Levels[Level];
		const float Half = HalfAt(Z);
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const FVector2D A = Corners[Side];
			const FVector2D B = Corners[(Side + 1) % 4];
			if (Level > 0)
			{
				Member(EMapSurface::Galvanised, FVector(A.X * Half, A.Y * Half, Z), FVector(B.X * Half, B.Y * Half, Z), 10.f, EMapCollision::None);
				const float Z0 = Levels[Level - 1];
				const float Half0 = HalfAt(Z0);
				Member(EMapSurface::Galvanised, FVector(A.X * Half0, A.Y * Half0, Z0), FVector(B.X * Half, B.Y * Half, Z), 6.f, EMapCollision::None);
				Member(EMapSurface::Galvanised, FVector(B.X * Half0, B.Y * Half0, Z0), FVector(A.X * Half, A.Y * Half, Z), 6.f, EMapCollision::None);
			}
		}
	}
	// The deck round the tank: steel grating on two beams each way, a rail at 1 m on posts.
	constexpr float DeckHalf = 270.f;
	Kit.Box(Frame, EMapSurface::Galvanised, FVector(0.f, 0.f, DeckZ + 6.f), FVector(DeckHalf * 2.f, DeckHalf * 2.f, 6.f), FQuat::Identity, EMapCollision::Block,
		EMapCull::Building);
	for (const float Y : { -TopHalf, TopHalf })
	{
		Kit.Box(Frame, EMapSurface::Galvanised, FVector(0.f, Y, DeckZ - 10.f), FVector(DeckHalf * 2.f, 14.f, 24.f), FQuat::Identity, EMapCollision::None, EMapCull::Building);
		Kit.Box(Frame, EMapSurface::Galvanised, FVector(Y, 0.f, DeckZ - 10.f), FVector(14.f, DeckHalf * 2.f, 24.f), FQuat::Identity, EMapCollision::None, EMapCull::Building);
	}
	for (int32 Side = 0; Side < 4; ++Side)
	{
		const FVector2D A = Corners[Side] * DeckHalf;
		const FVector2D B = Corners[(Side + 1) % 4] * DeckHalf;
		for (const float Z : { 55.f, 105.f })
		{
			Member(EMapSurface::Galvanised, FVector(A.X, A.Y, DeckZ + Z), FVector(B.X, B.Y, DeckZ + Z), 5.f, EMapCollision::None);
		}
		for (int32 Post = 0; Post < 4; ++Post)
		{
			const FVector2D At = FMath::Lerp(A, B, Post / 4.0);
			Kit.Box(Frame, EMapSurface::Galvanised, FVector(At.X, At.Y, DeckZ + 56.f), FVector(5.f, 5.f, 104.f), FQuat::Identity, EMapCollision::None, EMapCull::Building);
		}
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
	// The ladder up the south face from the first girt to the deck, its rungs every 35 cm.
	for (const float X : { -22.f, 22.f })
	{
		Member(EMapSurface::Galvanised, FVector(X, -BaseHalf - 20.f, 240.f), FVector(X, -TopHalf - 25.f, DeckZ + 100.f), 5.f, EMapCollision::None);
	}
	for (float Z = 260.f; Z < DeckZ; Z += 35.f)
	{
		const float Y = FMath::Lerp(-BaseHalf - 20.f, -TopHalf - 25.f, (Z - 240.f) / (DeckZ + 100.f - 240.f));
		Kit.Box(Frame, EMapSurface::Galvanised, FVector(0.f, Y, Z), FVector(44.f, 3.f, 3.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
	}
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
