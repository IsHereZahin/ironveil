#include "IronveilMapHouseParts.h"

#include "IronveilMapWallArt.h"

#include "Engine/StaticMesh.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMeshBuilder.h"

// Helpers in a named namespace: the editor module builds in unity mode, where the map's other files keep helpers of
// the same names.
namespace IronveilMapHousePartsDetail
{
	using namespace IronveilMapHouseParts;

	/**
	 * A shade as the material sees it: the mesh stores vertex colours sRGB-encoded in 8 bits and the material reads the
	 * stored value as it is, so the value is undone here and the shades below mean what they say.
	 */
	FLinearColor Seen(float Value)
	{
		const float Linear = FMath::Pow(FMath::Clamp(Value, 0.f, 1.f), 2.2f);
		return FLinearColor(Linear, Linear, Linear);
	}

	FLinearColor Seen(const FLinearColor& Color)
	{
		return FLinearColor(FMath::Pow(FMath::Clamp(Color.R, 0.f, 1.f), 2.2f), FMath::Pow(FMath::Clamp(Color.G, 0.f, 1.f), 2.2f), FMath::Pow(FMath::Clamp(Color.B, 0.f, 1.f), 2.2f));
	}

	float Hash(int32 A, int32 B)
	{
		uint32 N = static_cast<uint32>(A) * 374761393u + static_cast<uint32>(B) * 668265263u;
		N = (N ^ (N >> 13)) * 1274126177u;
		return static_cast<float>((N ^ (N >> 16)) & 0xFFFF) / 65535.f;
	}

	/** How a face is lit by its turn: tops full, sides a little less, undersides in shadow (Under). */
	float FaceTone(const FVector3f& Normal, float Under = 0.7f)
	{
		return Normal.Z > 0.5f ? 1.f : (Normal.Z < -0.5f ? Under : 0.9f);
	}

	/** A box Half its half size about Center, turned by Rotation, each face shaded Tone by FaceTone. */
	void ShadedBox(FIronveilMeshBuilder& Mesh, int32 Section, const FVector3f& Center, const FVector3f& Half, float Tone, const FQuat4f& Rotation = FQuat4f::Identity,
		float Under = 0.7f)
	{
		static const float Us[4] = { -1.f, 1.f, 1.f, -1.f };
		static const float Vs[4] = { -1.f, -1.f, 1.f, 1.f };
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const int32 U = (Axis + 1) % 3;
			const int32 V = (Axis + 2) % 3;
			for (const float Sign : { -1.f, 1.f })
			{
				FVector3f Normal = FVector3f::ZeroVector;
				Normal[Axis] = Sign;
				const FVector3f WorldNormal = Rotation.RotateVector(Normal);
				const FLinearColor Color = Seen(Tone * FaceTone(WorldNormal, Under));
				int32 Corners[4];
				for (int32 Corner = 0; Corner < 4; ++Corner)
				{
					FVector3f Point = FVector3f::ZeroVector;
					Point[Axis] = Sign * Half[Axis];
					Point[U] = Us[Corner] * Half[U];
					Point[V] = Vs[Corner] * Half[V];
					Corners[Corner] = Mesh.AddVertex(Center + Rotation.RotateVector(Point), WorldNormal, Color);
				}
				Mesh.AddQuad(Section, Corners[0], Corners[1], Corners[2], Corners[3], WorldNormal);
			}
		}
	}

	/** A box between two corners (no turn). */
	void BoxFromTo(FIronveilMeshBuilder& Mesh, int32 Section, const FVector3f& Min, const FVector3f& Max, float Tone, float Under = 0.7f)
	{
		ShadedBox(Mesh, Section, (Min + Max) * 0.5f, (Max - Min) * 0.5f, Tone, FQuat4f::Identity, Under);
	}

	/**
	 * A shape turned round Axis through Base: Profile gives (radius, height along Axis) from its foot up, a radius of 0
	 * closing it there. Tone(height, normal) shades it. bInward turns its faces inward (the inside of a dish).
	 */
	void Lathe(FIronveilMeshBuilder& Mesh, int32 Section, const FVector3f& Base, const FQuat4f& Rotation, TConstArrayView<FVector2f> Profile, int32 Sides,
		TFunctionRef<float(float /*Height*/, const FVector3f& /*Normal*/)> Tone, bool bInward = false, const FLinearColor& Color = FLinearColor::White)
	{
		const int32 Rings = Profile.Num();
		TArray<FVector3f> Points;
		Points.SetNumUninitialized(Rings * Sides);
		for (int32 Ring = 0; Ring < Rings; ++Ring)
		{
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				const float Angle = 2.f * PI * Side / Sides;
				Points[Ring * Sides + Side] = FVector3f(FMath::Cos(Angle) * Profile[Ring].X, FMath::Sin(Angle) * Profile[Ring].X, Profile[Ring].Y);
			}
		}
		auto At = [&](int32 Ring, int32 Side) { return Points[FMath::Clamp(Ring, 0, Rings - 1) * Sides + (Side + Sides) % Sides]; };
		TArray<int32> Indices;
		TArray<FVector3f> Normals;
		Indices.SetNumUninitialized(Rings * Sides);
		Normals.SetNumUninitialized(Rings * Sides);
		for (int32 Ring = 0; Ring < Rings; ++Ring)
		{
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				const FVector3f Around = At(Ring, Side + 1) - At(Ring, Side - 1);
				const FVector3f Along = At(Ring + 1, Side) - At(Ring - 1, Side);
				FVector3f Normal = FVector3f::CrossProduct(Around, Along);
				Normal = Normal.SizeSquared() > 1.e-6f ? Normal.GetSafeNormal() : FVector3f(0.f, 0.f, Ring < Rings / 2 ? -1.f : 1.f);
				if (bInward)
				{
					Normal = -Normal;
				}
				const FVector3f& Point = Points[Ring * Sides + Side];
				const FVector3f WorldNormal = Rotation.RotateVector(Normal);
				Normals[Ring * Sides + Side] = WorldNormal;
				Indices[Ring * Sides + Side] = Mesh.AddVertex(Base + Rotation.RotateVector(Point), WorldNormal, Seen(Color * Tone(Point.Z, WorldNormal)));
			}
		}
		for (int32 Ring = 0; Ring + 1 < Rings; ++Ring)
		{
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				const int32 Next = (Side + 1) % Sides;
				const int32 A = Ring * Sides + Side;
				const int32 B = Ring * Sides + Next;
				const int32 C = (Ring + 1) * Sides + Next;
				const int32 D = (Ring + 1) * Sides + Side;
				Mesh.AddQuad(Section, Indices[A], Indices[B], Indices[C], Indices[D], Normals[A] + Normals[B] + Normals[C] + Normals[D]);
			}
		}
	}

	/** A round log Radius thick from Start along Axis for Length: bark round it in Bark, its sawn ends in End. */
	void Log(FIronveilMeshBuilder& Mesh, int32 Section, const FVector3f& Start, const FVector3f& Axis, float Length, float Radius, int32 Sides, float Bark, float End)
	{
		const FVector3f Dir = Axis.GetSafeNormal();
		const FVector3f Side1 = FVector3f::CrossProduct(Dir, FMath::Abs(Dir.Z) < 0.9f ? FVector3f::UpVector : FVector3f::ForwardVector).GetSafeNormal();
		const FVector3f Side2 = FVector3f::CrossProduct(Dir, Side1);
		TArray<int32> Near;
		TArray<int32> Far;
		for (int32 Index = 0; Index < Sides; ++Index)
		{
			const float Angle = 2.f * PI * Index / Sides;
			const float Wobble = 1.f + 0.06f * (Hash(Index, Sides) - 0.5f);
			const FVector3f Out = (Side1 * FMath::Cos(Angle) + Side2 * FMath::Sin(Angle)) * Radius * Wobble;
			const FVector3f Normal = Out.GetSafeNormal();
			Near.Add(Mesh.AddVertex(Start + Out, Normal, Seen(Bark * FaceTone(Normal, 0.6f))));
			Far.Add(Mesh.AddVertex(Start + Dir * Length + Out, Normal, Seen(Bark * FaceTone(Normal, 0.6f))));
		}
		for (int32 Index = 0; Index < Sides; ++Index)
		{
			const int32 Next = (Index + 1) % Sides;
			const FVector3f Facing = Mesh.GetVertices()[Near[Index]].Normal + Mesh.GetVertices()[Near[Next]].Normal;
			Mesh.AddQuad(Section, Near[Index], Near[Next], Far[Next], Far[Index], Facing);
		}
		for (const float Sign : { -1.f, 1.f })
		{
			const FVector3f Center = Sign < 0.f ? Start : Start + Dir * Length;
			const FVector3f Normal = Dir * Sign;
			const int32 Middle = Mesh.AddVertex(Center, Normal, Seen(End * 0.85f));
			TArray<int32> Rim;
			for (int32 Index = 0; Index < Sides; ++Index)
			{
				Rim.Add(Mesh.AddVertex(Mesh.GetVertices()[(Sign < 0.f ? Near : Far)[Index]].Position, Normal, Seen(End)));
			}
			for (int32 Index = 0; Index < Sides; ++Index)
			{
				Mesh.AddTriangle(Section, Middle, Rim[Index], Rim[(Index + 1) % Sides], Normal);
			}
		}
	}

	/**
	 * A thin hanging sheet of cloth (a curtain, washing): Width along X from X0, hanging from Top(x) down Drop, its folds
	 * Folds waves across swinging Depth(z) toward and away from -Y, built as two skins a little apart with closed edges.
	 * Color(x, z, crest) gives its shade, crest 0 in a fold's hollow to 1 on its ridge.
	 */
	void Sheet(FIronveilMeshBuilder& Mesh, int32 Section, float X0, float Width, TFunctionRef<float(float)> Top, float Drop, float Folds, TFunctionRef<float(float)> Depth,
		int32 Columns, int32 Rows, TFunctionRef<FLinearColor(float, float, float)> Color, float Thickness = 0.8f)
	{
		auto Point = [&](int32 Column, int32 Row, float Skin, FVector3f& OutNormal, float& OutCrest)
		{
			const float X = X0 + Width * Column / Columns;
			const float Down = Drop * Row / Rows;
			const float Phase = 2.f * PI * Folds * (X - X0) / Width;
			const float Amplitude = Depth(Down);
			const float Y = Amplitude * FMath::Sin(Phase);
			const float Slope = Amplitude * 2.f * PI * Folds / Width * FMath::Cos(Phase);
			OutNormal = FVector3f(Slope, -1.f, 0.f).GetSafeNormal() * (Skin < 0.5f ? 1.f : -1.f);
			OutCrest = 0.5f - 0.5f * FMath::Sin(Phase);
			return FVector3f(X, Y + Skin * Thickness, Top(X) - Down);
		};
		for (const float Skin : { 0.f, 1.f })
		{
			TArray<int32> Grid;
			for (int32 Row = 0; Row <= Rows; ++Row)
			{
				for (int32 Column = 0; Column <= Columns; ++Column)
				{
					FVector3f Normal;
					float Crest;
					const FVector3f Position = Point(Column, Row, Skin, Normal, Crest);
					const float Shade = Skin > 0.5f ? 0.75f : 1.f;
					Grid.Add(Mesh.AddVertex(Position, Normal, Seen(Color(Position.X, Drop * Row / Rows, Crest) * Shade)));
				}
			}
			for (int32 Row = 0; Row < Rows; ++Row)
			{
				for (int32 Column = 0; Column < Columns; ++Column)
				{
					const int32 A = Grid[Row * (Columns + 1) + Column];
					const int32 B = Grid[Row * (Columns + 1) + Column + 1];
					const int32 C = Grid[(Row + 1) * (Columns + 1) + Column + 1];
					const int32 D = Grid[(Row + 1) * (Columns + 1) + Column];
					Mesh.AddQuad(Section, A, B, C, D, Mesh.GetVertices()[A].Normal + Mesh.GetVertices()[C].Normal);
				}
			}
		}
		// The hem along the foot, closing the two skins.
		for (int32 Column = 0; Column < Columns; ++Column)
		{
			FVector3f N;
			float Crest;
			const FVector3f A = Point(Column, Rows, 0.f, N, Crest);
			const FVector3f B = Point(Column + 1, Rows, 0.f, N, Crest);
			const FLinearColor Hem = Seen(Color(A.X, Drop, Crest) * 0.7f);
			const int32 I0 = Mesh.AddVertex(A, -FVector3f::UpVector, Hem);
			const int32 I1 = Mesh.AddVertex(B, -FVector3f::UpVector, Hem);
			const int32 I2 = Mesh.AddVertex(B + FVector3f(0.f, Thickness, 0.f), -FVector3f::UpVector, Hem);
			const int32 I3 = Mesh.AddVertex(A + FVector3f(0.f, Thickness, 0.f), -FVector3f::UpVector, Hem);
			Mesh.AddQuad(Section, I0, I1, I2, I3, -FVector3f::UpVector);
		}
	}

	FString MeshPath(const TCHAR* Name)
	{
		return IronveilMapArt::ArtRoot / Name;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Windows, doors, shutters and curtains.

	/**
	 * A glazed casement leaf: a painted frame (stiles 6 cm, a deeper bottom rail), two glazing bars across making three
	 * panes, a handle on its free edge; the glass (section 1) set in the frame's middle.
	 */
	void BuildWindowLeaf(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float W = WindowLeafWidth;
		constexpr float H = WindowLeafHeight;
		constexpr float T = LeafThickness;
		constexpr float Stile = 6.f;
		constexpr float Bottom = 9.f;
		BoxFromTo(Mesh, 0, FVector3f(0.f, -T * 0.5f, 0.f), FVector3f(Stile, T * 0.5f, H), 0.96f);
		BoxFromTo(Mesh, 0, FVector3f(W - Stile, -T * 0.5f, 0.f), FVector3f(W, T * 0.5f, H), 0.96f);
		BoxFromTo(Mesh, 0, FVector3f(Stile, -T * 0.5f, H - Stile), FVector3f(W - Stile, T * 0.5f, H), 0.96f);
		BoxFromTo(Mesh, 0, FVector3f(Stile, -T * 0.5f, 0.f), FVector3f(W - Stile, T * 0.5f, Bottom), 0.92f);
		if (bNear)
		{
			for (const float Share : { 1.f / 3.f, 2.f / 3.f })
			{
				const float Z = Bottom + (H - Stile - Bottom) * Share;
				BoxFromTo(Mesh, 0, FVector3f(Stile, -1.6f, Z - 1.4f), FVector3f(W - Stile, 1.6f, Z + 1.4f), 0.94f);
			}
			// A lever handle on the free stile, both faces.
			for (const float Face : { -1.f, 1.f })
			{
				BoxFromTo(Mesh, 0, FVector3f(W - 4.5f, Face * (T * 0.5f), H * 0.48f - 5.f), FVector3f(W - 2.f, Face * (T * 0.5f + 1.2f), H * 0.48f + 5.f), 0.3f);
				BoxFromTo(Mesh, 0, FVector3f(W - 12.f, Face * (T * 0.5f + 1.2f), H * 0.48f + 2.f), FVector3f(W - 2.f, Face * (T * 0.5f + 2.6f), H * 0.48f + 4.f), 0.3f);
			}
		}
		BoxFromTo(Mesh, 1, FVector3f(Stile, -0.4f, Bottom), FVector3f(W - Stile, 0.4f, H - Stile), 1.f, 1.f);
	}

	/** A louvred shutter: stiles and rails, a middle rail, and slats tilted 40 degrees between them, shedding the rain outward. */
	void BuildLouvreShutter(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float W = WindowLeafWidth;
		constexpr float H = WindowLeafHeight;
		constexpr float T = 4.f;
		constexpr float Stile = 7.f;
		constexpr float TopRail = 9.f;
		constexpr float BottomRail = 12.f;
		constexpr float Middle = H * 0.5f;
		BoxFromTo(Mesh, 0, FVector3f(0.f, -T * 0.5f, 0.f), FVector3f(Stile, T * 0.5f, H), 0.95f);
		BoxFromTo(Mesh, 0, FVector3f(W - Stile, -T * 0.5f, 0.f), FVector3f(W, T * 0.5f, H), 0.95f);
		BoxFromTo(Mesh, 0, FVector3f(Stile, -T * 0.5f, H - TopRail), FVector3f(W - Stile, T * 0.5f, H), 0.95f);
		BoxFromTo(Mesh, 0, FVector3f(Stile, -T * 0.5f, 0.f), FVector3f(W - Stile, T * 0.5f, BottomRail), 0.92f);
		BoxFromTo(Mesh, 0, FVector3f(Stile, -T * 0.5f, Middle - 4.f), FVector3f(W - Stile, T * 0.5f, Middle + 4.f), 0.95f);
		if (!bNear)
		{
			// Far off the slats read as a dark-banded panel.
			BoxFromTo(Mesh, 0, FVector3f(Stile, -0.8f, BottomRail), FVector3f(W - Stile, 0.8f, H - TopRail), 0.62f);
			return;
		}
		const FQuat4f Tilt(FVector3f::ForwardVector, FMath::DegreesToRadians(40.f));
		for (const FVector2f Span : { FVector2f(BottomRail, Middle - 4.f), FVector2f(Middle + 4.f, H - TopRail) })
		{
			const int32 Slats = FMath::FloorToInt((Span.Y - Span.X - 1.f) / 4.6f);
			for (int32 Slat = 0; Slat < Slats; ++Slat)
			{
				const float Z = Span.X + 3.f + Slat * (Span.Y - Span.X - 4.f) / FMath::Max(Slats - 1, 1);
				ShadedBox(Mesh, 0, FVector3f(W * 0.5f, 0.f, Z), FVector3f(W * 0.5f - Stile, 2.6f, 0.45f), 0.97f, Tilt, 0.55f);
			}
		}
	}

	/**
	 * A panelled door leaf (one of a pair across a 1.5 m doorway): stiles, top, lock and bottom rails and a muntin
	 * framing four sunk panels, each with a raised field; a lever handle and three hinges in steel (section 1).
	 * Glazed, its upper panels are glass (section 2) in six panes.
	 */
	void BuildDoorLeaf(FIronveilMeshBuilder& Mesh, bool bNear, bool bGlazed)
	{
		constexpr float W = DoorLeafWidth;
		constexpr float H = DoorLeafHeight;
		constexpr float T = 4.5f;
		constexpr float Stile = 12.f;
		constexpr float Muntin = 10.f;
		const float LockLow = 95.f;
		const float LockHigh = 113.f;
		constexpr float BottomRail = 22.f;
		constexpr float TopRail = 12.f;
		BoxFromTo(Mesh, 0, FVector3f(0.f, -T * 0.5f, 0.f), FVector3f(Stile, T * 0.5f, H), 0.95f);
		BoxFromTo(Mesh, 0, FVector3f(W - Stile, -T * 0.5f, 0.f), FVector3f(W, T * 0.5f, H), 0.95f);
		BoxFromTo(Mesh, 0, FVector3f(Stile, -T * 0.5f, H - TopRail), FVector3f(W - Stile, T * 0.5f, H), 0.95f);
		BoxFromTo(Mesh, 0, FVector3f(Stile, -T * 0.5f, LockLow), FVector3f(W - Stile, T * 0.5f, LockHigh), 0.95f);
		BoxFromTo(Mesh, 0, FVector3f(Stile, -T * 0.5f, 0.f), FVector3f(W - Stile, T * 0.5f, BottomRail), 0.9f);
		const float MidX = W * 0.5f;
		auto Panels = [&](float Z0, float Z1)
		{
			BoxFromTo(Mesh, 0, FVector3f(MidX - Muntin * 0.5f, -T * 0.5f, Z0), FVector3f(MidX + Muntin * 0.5f, T * 0.5f, Z1), 0.95f);
			for (const FVector2f Span : { FVector2f(Stile, MidX - Muntin * 0.5f), FVector2f(MidX + Muntin * 0.5f, W - Stile) })
			{
				// The sunk panel, then its raised field standing a centimetre proud of it on both faces.
				BoxFromTo(Mesh, 0, FVector3f(Span.X, -1.f, Z0), FVector3f(Span.Y, 1.f, Z1), 0.8f);
				if (bNear)
				{
					BoxFromTo(Mesh, 0, FVector3f(Span.X + 4.f, -1.8f, Z0 + 5.f), FVector3f(Span.Y - 4.f, 1.8f, Z1 - 5.f), 0.97f);
				}
			}
		};
		Panels(BottomRail, LockLow);
		if (bGlazed)
		{
			BoxFromTo(Mesh, 2, FVector3f(Stile, -0.4f, LockHigh), FVector3f(W - Stile, 0.4f, H - TopRail), 1.f, 1.f);
			BoxFromTo(Mesh, 0, FVector3f(MidX - 1.6f, -1.6f, LockHigh), FVector3f(MidX + 1.6f, 1.6f, H - TopRail), 0.95f);
			if (bNear)
			{
				for (const float Share : { 1.f / 3.f, 2.f / 3.f })
				{
					const float Z = LockHigh + (H - TopRail - LockHigh) * Share;
					BoxFromTo(Mesh, 0, FVector3f(Stile, -1.6f, Z - 1.4f), FVector3f(W - Stile, 1.6f, Z + 1.4f), 0.95f);
				}
			}
		}
		else
		{
			Panels(LockHigh, H - TopRail);
		}
		if (bNear)
		{
			for (const float Face : { -1.f, 1.f })
			{
				BoxFromTo(Mesh, 1, FVector3f(W - 8.f, Face * (T * 0.5f), 96.f), FVector3f(W - 4.f, Face * (T * 0.5f + 0.8f), 118.f), 0.8f);
				BoxFromTo(Mesh, 1, FVector3f(W - 17.f, Face * (T * 0.5f + 0.8f), 105.f), FVector3f(W - 5.f, Face * (T * 0.5f + 3.2f), 107.5f), 0.9f);
			}
			for (const float Z : { 25.f, 125.f, 222.f })
			{
				BoxFromTo(Mesh, 1, FVector3f(-0.8f, -T * 0.5f - 0.3f, Z - 5.f), FVector3f(0.8f, T * 0.5f + 0.3f, Z + 5.f), 0.7f);
			}
		}
	}

	/**
	 * A ledged and braced plank door (one of a pair): seven tongued boards with a dark gap between each, three ledges
	 * and two braces across the back (+Y), a ring handle and strap hinges in steel (section 1) on the front.
	 */
	void BuildDoorPlank(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float W = DoorLeafWidth;
		constexpr float H = DoorLeafHeight;
		constexpr float T = 3.5f;
		constexpr int32 Boards = 7;
		const float Board = W / Boards;
		for (int32 Index = 0; Index < Boards; ++Index)
		{
			const float X0 = Index * Board + (Index > 0 ? 0.4f : 0.f);
			const float X1 = (Index + 1) * Board - (Index + 1 < Boards ? 0.4f : 0.f);
			BoxFromTo(Mesh, 0, FVector3f(X0, -T * 0.5f, 0.f), FVector3f(X1, T * 0.5f, H), 0.86f + 0.12f * Hash(Index, 41));
		}
		// The gaps between the boards, dark, just behind their faces.
		BoxFromTo(Mesh, 0, FVector3f(0.5f, -T * 0.5f + 0.4f, 0.5f), FVector3f(W - 0.5f, T * 0.5f - 0.4f, H - 0.5f), 0.25f);
		const float Ledges[] = { 22.f, H * 0.5f, H - 24.f };
		for (const float Z : Ledges)
		{
			BoxFromTo(Mesh, 0, FVector3f(3.f, T * 0.5f, Z - 8.f), FVector3f(W - 3.f, T * 0.5f + 2.5f, Z + 8.f), 0.8f);
		}
		if (bNear)
		{
			for (int32 Span = 0; Span < 2; ++Span)
			{
				const FVector3f From(8.f, T * 0.5f + 1.2f, Ledges[Span] + 8.f);
				const FVector3f To(W - 8.f, T * 0.5f + 1.2f, Ledges[Span + 1] - 8.f);
				const FVector3f Along = To - From;
				const FQuat4f Turn = FQuat4f::FindBetweenNormals(FVector3f(1.f, 0.f, 0.f), Along.GetSafeNormal());
				ShadedBox(Mesh, 0, (From + To) * 0.5f, FVector3f(Along.Size() * 0.5f, 1.2f, 6.f), 0.8f, Turn);
			}
			for (const float Z : { Ledges[0], Ledges[2] })
			{
				BoxFromTo(Mesh, 1, FVector3f(0.f, -T * 0.5f - 0.6f, Z - 2.5f), FVector3f(W * 0.45f, -T * 0.5f, Z + 2.5f), 0.55f);
			}
			// A ring handle on its plate, on both faces.
			for (const float Face : { -1.f, 1.f })
			{
				const float Y = Face * (T * 0.5f + (Face > 0.f ? 2.5f : 0.f));
				BoxFromTo(Mesh, 1, FVector3f(W - 12.f, Y, 100.f), FVector3f(W - 6.f, Y + Face * 0.6f, 112.f), 0.6f);
				BoxFromTo(Mesh, 1, FVector3f(W - 10.5f, Y + Face * 0.6f, 92.f), FVector3f(W - 7.5f, Y + Face * 1.6f, 104.f), 0.7f);
			}
		}
	}

	/**
	 * A ceiling fan: a short rod down from the ceiling (Z = 0), the motor's drum and three blades swept round it 23 cm
	 * down, so under a 2.8 m ceiling they turn clear over a player's head and the camera.
	 */
	void BuildCeilingFan(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		BoxFromTo(Mesh, 0, FVector3f(-6.f, -6.f, -3.f), FVector3f(6.f, 6.f, 0.f), 0.9f);
		BoxFromTo(Mesh, 0, FVector3f(-1.2f, -1.2f, -16.f), FVector3f(1.2f, 1.2f, -3.f), 0.8f);
		const FVector2f Drum[] = { { 0.f, 0.f }, { 9.f, 0.f }, { 11.f, 3.f }, { 11.f, 8.f }, { 7.f, 12.f }, { 0.f, 12.f } };
		Lathe(Mesh, 0, FVector3f(0.f, 0.f, -28.f), FQuat4f::Identity, Drum, bNear ? 14 : 8, [](float, const FVector3f& Normal) { return 0.75f + 0.2f * Normal.Z; });
		for (int32 Blade = 0; Blade < 3; ++Blade)
		{
			const float Angle = 2.f * PI * Blade / 3.f + 0.3f;
			const FQuat4f Turn = FQuat4f(FVector3f(0.f, 0.f, 1.f), Angle) * FQuat4f(FVector3f(1.f, 0.f, 0.f), FMath::DegreesToRadians(10.f));
			ShadedBox(Mesh, 0, FVector3f(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * 36.f + FVector3f(0.f, 0.f, -23.f), FVector3f(26.f, 5.5f, 0.5f), 0.95f, Turn);
		}
	}

	/** A curtain drawn back to one side of a window: gathered in deep folds hanging from its tape, flaring a little at the hem. */
	void BuildCurtain(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		Sheet(Mesh, 0, 0.f, CurtainWidth, [](float) { return 0.f; }, CurtainDrop, 3.f, [](float Down) { return 2.6f + 2.4f * Down / CurtainDrop; }, bNear ? 18 : 6,
			bNear ? 5 : 1, [](float, float, float Crest) { return FLinearColor(1.f, 1.f, 1.f) * (0.62f + 0.38f * Crest); }, 1.f);
		// The heading tape along its top.
		BoxFromTo(Mesh, 0, FVector3f(0.f, -6.f, -7.f), FVector3f(CurtainWidth, 6.f, 0.f), 0.9f);
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Fences.

	/** A painted picket fence: a post at its start, two rails behind, pickets 9 cm wide with pointed heads, 4 cm apart. */
	void BuildPicketFence(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float Half = FenceLength * 0.5f;
		BoxFromTo(Mesh, 0, FVector3f(-Half, -5.f, 0.f), FVector3f(-Half + 10.f, 5.f, PicketHeight + 12.f), 0.95f);
		BoxFromTo(Mesh, 0, FVector3f(-Half - 1.f, -6.f, PicketHeight + 12.f), FVector3f(-Half + 11.f, 6.f, PicketHeight + 15.f), 1.f);
		for (const float Z : { 22.f, 72.f })
		{
			BoxFromTo(Mesh, 0, FVector3f(-Half + 10.f, 1.f, Z - 4.f), FVector3f(Half, 4.f, Z + 4.f), 0.85f);
		}
		for (float X = -Half + 16.f; X + 4.5f < Half; X += 13.f)
		{
			const float Tone = 0.92f + 0.08f * Hash(FMath::RoundToInt(X), 7);
			const float Shoulder = PicketHeight - 8.f;
			BoxFromTo(Mesh, 0, FVector3f(X - 4.5f, -1.f, 4.f), FVector3f(X + 4.5f, 1.f, bNear ? Shoulder : PicketHeight), Tone);
			if (!bNear)
			{
				continue;
			}
			// The pointed head: two sloping faces up to a ridge across the picket, its two triangular faces front and back.
			const FVector3f L0(X - 4.5f, -1.f, Shoulder);
			const FVector3f R0(X + 4.5f, -1.f, Shoulder);
			const FVector3f A0(X, -1.f, PicketHeight);
			const FVector3f L1(X - 4.5f, 1.f, Shoulder);
			const FVector3f R1(X + 4.5f, 1.f, Shoulder);
			const FVector3f A1(X, 1.f, PicketHeight);
			for (const float Face : { -1.f, 1.f })
			{
				const FVector3f Normal(0.f, Face, 0.f);
				const FLinearColor Color = Seen(Tone * 0.9f);
				const bool bFront = Face < 0.f;
				Mesh.AddTriangle(0, Mesh.AddVertex(bFront ? L0 : L1, Normal, Color), Mesh.AddVertex(bFront ? R0 : R1, Normal, Color), Mesh.AddVertex(bFront ? A0 : A1, Normal, Color), Normal);
			}
			for (const float Side : { -1.f, 1.f })
			{
				const FVector3f Normal = FVector3f(Side * 8.f, 0.f, 4.5f).GetSafeNormal();
				const FLinearColor Color = Seen(Tone);
				const FVector3f& B0 = Side < 0.f ? L0 : R0;
				const FVector3f& B1 = Side < 0.f ? L1 : R1;
				Mesh.AddQuad(0, Mesh.AddVertex(B0, Normal, Color), Mesh.AddVertex(B1, Normal, Color), Mesh.AddVertex(A1, Normal, Color), Mesh.AddVertex(A0, Normal, Color), Normal);
			}
		}
	}

	/** A farm's post-and-rail fence: a sawn post at its start, three rails nailed to its face, each a little off true. */
	void BuildRailFence(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float Half = FenceLength * 0.5f;
		BoxFromTo(Mesh, 0, FVector3f(-Half, -7.f, 0.f), FVector3f(-Half + 14.f, 7.f, RailFenceHeight + 8.f), 0.8f);
		int32 Rail = 0;
		for (const float Z : { 35.f, 72.f, 108.f })
		{
			const float Sag = bNear ? (Hash(Rail, 3) - 0.5f) * 1.4f : 0.f;
			ShadedBox(Mesh, 0, FVector3f(0.f, -9.5f, Z), FVector3f(Half, 2.5f, 6.f), 0.9f + 0.08f * Hash(Rail, 5), FQuat4f(FVector3f::RightVector, FMath::DegreesToRadians(Sag)));
			++Rail;
		}
	}

	/** A village screen of split bamboo: a bamboo post at its start, two round bamboo rails, slats stood close behind them. */
	void BuildBambooFence(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float Half = FenceLength * 0.5f;
		Mesh.AddTube(0, FVector3f(-Half + 5.f, 0.f, 0.f), FVector3f::UpVector, BambooFenceHeight + 12.f, 4.5f, 4.f, bNear ? 8 : 5, Seen(0.85f));
		for (const float Z : { 40.f, 118.f })
		{
			Mesh.AddTube(0, FVector3f(-Half, -4.f, Z), FVector3f::ForwardVector, FenceLength, 3.f, 3.f, bNear ? 6 : 4, Seen(0.9f));
		}
		int32 Slat = 0;
		for (float X = -Half + 11.f; X + 2.f < Half; X += bNear ? 5.f : 10.f, ++Slat)
		{
			const float Top = BambooFenceHeight - 6.f + 12.f * Hash(Slat, 11);
			const float Tone = 0.78f + 0.22f * Hash(Slat, 12);
			BoxFromTo(Mesh, 0, FVector3f(X - (bNear ? 2.f : 4.5f), -0.5f, 3.f), FVector3f(X + (bNear ? 2.f : 4.5f), 1.f, Top), Tone);
		}
	}

	// ---------------------------------------------------------------------------------------------------------------
	// What stands about a home.

	/** A gas bottle: a steel cylinder on its foot ring, rounded shoulders, a guard ring round the valve (section 1). */
	void BuildGasBottle(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		const FVector2f Body[] = { { 0.f, 0.f }, { 13.f, 0.f }, { 13.5f, 4.f }, { 14.5f, 6.5f }, { 15.f, 11.f }, { 15.f, 44.f }, { 14.f, 50.f }, { 10.5f, 55.f }, { 6.f, 57.5f }, { 0.f, 58.f } };
		Lathe(Mesh, 0, FVector3f::ZeroVector, FQuat4f::Identity, Body, bNear ? 18 : 9, [](float Z, const FVector3f& Normal) { return (Z < 6.f ? 0.7f : 0.95f) * (0.85f + 0.15f * Normal.Z); });
		Mesh.AddTube(0, FVector3f(0.f, 0.f, 56.f), FVector3f::UpVector, 9.f, 9.5f, 9.5f, bNear ? 14 : 7, Seen(0.85f), false);
		Mesh.AddTube(1, FVector3f(0.f, 0.f, 57.f), FVector3f::UpVector, 7.f, 2.4f, 2.f, 8, Seen(0.8f));
	}

	/** A blue plastic water drum: two stiffening ribs, a rounded lid rim and a screw bung on top. */
	void BuildWaterDrum(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		TArray<FVector2f> Profile = { { 0.f, 0.f }, { 26.f, 0.f }, { 28.f, 1.5f }, { 29.f, 8.f } };
		if (bNear)
		{
			Profile.Append({ { 29.f, 26.f }, { 30.5f, 29.f }, { 29.f, 32.f }, { 29.f, 56.f }, { 30.5f, 59.f }, { 29.f, 62.f } });
		}
		Profile.Append({ { 29.f, 82.f }, { 27.5f, 87.f }, { 23.f, 88.f }, { 22.f, 86.5f }, { 0.f, 86.5f } });
		Lathe(Mesh, 0, FVector3f::ZeroVector, FQuat4f::Identity, Profile, bNear ? 20 : 10, [](float Z, const FVector3f& Normal) { return (Z < 3.f ? 0.6f : 0.92f) * (0.88f + 0.12f * Normal.Z); });
		Mesh.AddTube(0, FVector3f(12.f, 0.f, 86.f), FVector3f::UpVector, 2.5f, 3.5f, 3.5f, 8, Seen(0.8f));
	}

	/** A black plastic roof tank: ribbed sides, a domed shoulder and a screw lid. */
	void BuildRoofTank(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		TArray<FVector2f> Profile = { { 0.f, 0.f }, { 52.f, 0.f }, { 55.f, 3.f } };
		if (bNear)
		{
			for (float Z = 16.f; Z < 108.f; Z += 15.f)
			{
				Profile.Append({ { 55.f, Z - 3.f }, { 57.f, Z }, { 55.f, Z + 3.f } });
			}
		}
		Profile.Append({ { 55.f, 112.f }, { 48.f, 123.f }, { 24.f, 130.f }, { 23.f, 132.f }, { 22.f, 136.f }, { 0.f, 137.f } });
		Lathe(Mesh, 0, FVector3f::ZeroVector, FQuat4f::Identity, Profile, bNear ? 24 : 18, [](float Z, const FVector3f& Normal) { return 0.55f + 0.35f * FMath::Max(Normal.Z, 0.f) + 0.1f * FMath::Clamp(Z / 130.f, 0.f, 1.f); });
	}

	/**
	 * An air conditioner's outdoor unit on wall brackets: its casing (80 x 30 x 55 cm, back to the wall at +Y), the fan
	 * behind a round grille of bars on the front, louvres down its side, the brackets under it from the wall.
	 */
	void BuildACUnit(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		ShadedBox(Mesh, 0, FVector3f(0.f, 0.f, 27.5f), FVector3f(40.f, 15.f, 27.5f), 0.95f);
		const FVector3f Fan(-12.f, -15.2f, 27.5f);
		constexpr float Radius = 21.f;
		const FVector3f Front(0.f, -1.f, 0.f);
		const int32 Segments = bNear ? 24 : 12;
		const int32 Middle = Mesh.AddVertex(Fan, Front, Seen(0.1f));
		TArray<int32> Rim;
		for (int32 Index = 0; Index < Segments; ++Index)
		{
			const float Angle = 2.f * PI * Index / Segments;
			Rim.Add(Mesh.AddVertex(Fan + FVector3f(FMath::Cos(Angle) * Radius, 0.f, FMath::Sin(Angle) * Radius), Front, Seen(0.16f)));
		}
		for (int32 Index = 0; Index < Segments; ++Index)
		{
			Mesh.AddTriangle(0, Middle, Rim[Index], Rim[(Index + 1) % Segments], Front);
		}
		if (bNear)
		{
			for (float Z = -Radius + 2.5f; Z < Radius; Z += 4.2f)
			{
				const float Half = FMath::Sqrt(FMath::Max(Radius * Radius - Z * Z, 0.f));
				BoxFromTo(Mesh, 0, FVector3f(Fan.X - Half, -16.4f, Fan.Z + Z - 0.5f), FVector3f(Fan.X + Half, -15.2f, Fan.Z + Z + 0.5f), 0.75f);
			}
			BoxFromTo(Mesh, 0, FVector3f(Fan.X - 4.f, -16.6f, Fan.Z - 4.f), FVector3f(Fan.X + 4.f, -15.2f, Fan.Z + 4.f), 0.6f);
			for (float Z = 8.f; Z < 50.f; Z += 3.2f)
			{
				BoxFromTo(Mesh, 0, FVector3f(16.f, -16.f, Z), FVector3f(36.f, -15.f, Z + 1.2f), 0.7f);
			}
		}
		for (const float X : { -28.f, 28.f })
		{
			BoxFromTo(Mesh, 0, FVector3f(X - 1.5f, -14.f, -3.f), FVector3f(X + 1.5f, 17.f, 0.f), 0.35f);
			BoxFromTo(Mesh, 0, FVector3f(X - 1.5f, 15.f, -32.f), FVector3f(X + 1.5f, 17.f, 0.f), 0.35f);
			ShadedBox(Mesh, 0, FVector3f(X, 2.f, -15.f), FVector3f(1.2f, 1.2f, 19.f), 0.35f, FQuat4f(FVector3f::ForwardVector, FMath::DegreesToRadians(-42.f)));
		}
	}

	/** A satellite dish on a wall bracket: the arm out from the wall (at Y = 0, the dish toward -Y), the dish tilted up, the LNB on its arm. */
	void BuildSatelliteDish(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		BoxFromTo(Mesh, 0, FVector3f(-6.f, -2.f, -8.f), FVector3f(6.f, 0.f, 8.f), 0.85f);
		Mesh.AddTube(0, FVector3f(0.f, -1.f, 0.f), FVector3f(0.f, -1.f, 0.f), 30.f, 2.f, 2.f, bNear ? 8 : 5, Seen(0.8f));
		const FVector3f Axis = FVector3f(0.25f, -1.f, 0.35f).GetSafeNormal();
		const FQuat4f Turn = FQuat4f::FindBetweenNormals(FVector3f::UpVector, Axis);
		const FVector3f Center(0.f, -34.f, 4.f);
		TArray<FVector2f> Dish;
		for (int32 Ring = 0; Ring <= (bNear ? 6 : 3); ++Ring)
		{
			const float R = 30.f * Ring / (bNear ? 6.f : 3.f);
			Dish.Add(FVector2f(R, R * R / 140.f));
		}
		const int32 Sides = bNear ? 20 : 10;
		Lathe(Mesh, 0, Center, Turn, Dish, Sides, [](float, const FVector3f&) { return 0.95f; }, true);
		TArray<FVector2f> Back = Dish;
		for (FVector2f& Point : Back)
		{
			Point.Y -= 0.8f;
		}
		Lathe(Mesh, 0, Center, Turn, Back, Sides, [](float, const FVector3f&) { return 0.75f; });
		// The feed arm from the dish's lower rim up to the LNB at its focus.
		const FVector3f Lower = Center + Turn.RotateVector(FVector3f(0.f, -29.f, 6.f));
		const FVector3f Focus = Center + Axis * 35.f;
		Mesh.AddTube(0, Lower, Focus - Lower, (Focus - Lower).Size(), 1.f, 1.f, 6, Seen(0.75f));
		ShadedBox(Mesh, 0, Focus, FVector3f(3.f, 3.f, 5.f), 0.8f, Turn);
	}

	/** A garden bench: dark cast ends with arms, four seat slats and three back slats leaning back. */
	void BuildBench(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		for (const float X : { -66.f, 66.f })
		{
			BoxFromTo(Mesh, 0, FVector3f(X - 2.5f, -20.f, 0.f), FVector3f(X + 2.5f, -15.f, 44.f), 0.22f);
			ShadedBox(Mesh, 0, FVector3f(X, 20.f, 43.f), FVector3f(2.5f, 2.5f, 44.f), 0.22f, FQuat4f(FVector3f::ForwardVector, FMath::DegreesToRadians(-9.f)));
			BoxFromTo(Mesh, 0, FVector3f(X - 2.5f, -20.f, 41.f), FVector3f(X + 2.5f, 22.f, 44.f), 0.22f);
			if (bNear)
			{
				BoxFromTo(Mesh, 0, FVector3f(X - 2.5f, -20.f, 62.f), FVector3f(X + 2.5f, 18.f, 65.f), 0.22f);
				BoxFromTo(Mesh, 0, FVector3f(X - 2.f, -19.f, 44.f), FVector3f(X + 2.f, -16.f, 62.f), 0.22f);
			}
		}
		int32 Slat = 0;
		for (const float Y : { -15.5f, -5.f, 5.5f, 16.f })
		{
			BoxFromTo(Mesh, 0, FVector3f(-75.f, Y - 4.5f, 44.f), FVector3f(75.f, Y + 4.5f, 47.f), 0.88f + 0.1f * Hash(Slat++, 21));
		}
		for (const float Z : { 56.f, 67.f, 78.f })
		{
			const float Y = 20.f + (Z - 44.f) * 0.16f;
			ShadedBox(Mesh, 0, FVector3f(0.f, Y, Z), FVector3f(75.f, 1.5f, 4.f), 0.9f + 0.08f * Hash(Slat++, 21), FQuat4f(FVector3f::ForwardVector, FMath::DegreesToRadians(-9.f)));
		}
	}

	/** A woodpile: split rounds of firewood lying across it in staggered rows, bark grey-brown, their sawn ends pale. */
	void BuildWoodStack(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		const int32 Sides = bNear ? 7 : 5;
		int32 Index = 0;
		for (int32 Row = 0; Row < 4; ++Row)
		{
			const int32 Count = 7 - Row;
			const float Radius = 8.5f;
			for (int32 Column = 0; Column < Count; ++Column)
			{
				const float X = (Column - (Count - 1) * 0.5f) * 2.f * Radius;
				const float Z = Radius + Row * Radius * 1.72f;
				const float R = Radius * (0.82f + 0.2f * Hash(Index, 31));
				const float Shift = (Hash(Index, 32) - 0.5f) * 6.f;
				Log(Mesh, 0, FVector3f(X, -30.f + Shift, Z), FVector3f(0.f, 1.f, 0.f), 60.f, R, Sides, 0.42f + 0.1f * Hash(Index, 33), 0.95f);
				++Index;
			}
		}
	}

	/**
	 * Three clay water pots: round bellies narrowing to a rolled lip, darker where they stand in the wet. Their fired
	 * clay is in their own colours (drawn over plain paint), so no wall look turns them another colour.
	 */
	void BuildClayPots(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		const FLinearColor Clay(0.78f, 0.44f, 0.29f);
		const FVector2f Pot[] = { { 0.f, 0.f }, { 8.f, 0.f }, { 12.f, 3.f }, { 16.f, 10.f }, { 17.f, 16.f }, { 15.f, 24.f }, { 9.f, 30.f }, { 7.f, 32.f }, { 8.5f, 34.f }, { 7.5f, 35.5f },
			{ 0.f, 35.f } };
		const FVector3f Spots[] = { { 0.f, 0.f, 0.f }, { 34.f, 8.f, 0.f }, { 16.f, 30.f, 0.f } };
		const float Sizes[] = { 1.f, 1.25f, 0.8f };
		for (int32 Index = 0; Index < 3; ++Index)
		{
			TArray<FVector2f> Scaled;
			for (const FVector2f& Point : Pot)
			{
				Scaled.Add(Point * Sizes[Index]);
			}
			const float Height = 35.f * Sizes[Index];
			Lathe(Mesh, 0, Spots[Index], FQuat4f::Identity, Scaled, bNear ? 16 : 8,
				[Height](float Z, const FVector3f& Normal) { return FMath::Lerp(0.62f, 0.95f, FMath::SmoothStep(0.f, 0.35f, Z / Height)) * (0.85f + 0.15f * Normal.Z); }, false, Clay);
		}
	}

	/** Washing on a line: the line sagging between its ends, four cloths of different sizes and colours pegged along it. */
	void BuildWashing(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		auto LineZ = [](float X) { return -10.f * 4.f * (X / WashingLength) * (1.f - X / WashingLength); };
		constexpr int32 Pieces = 8;
		for (int32 Piece = 0; Piece < Pieces; ++Piece)
		{
			const float X0 = WashingLength * Piece / Pieces;
			const float X1 = WashingLength * (Piece + 1) / Pieces;
			const FVector3f A(X0, 0.f, LineZ(X0));
			const FVector3f B(X1, 0.f, LineZ(X1));
			const FQuat4f Turn = FQuat4f::FindBetweenNormals(FVector3f::ForwardVector, (B - A).GetSafeNormal());
			ShadedBox(Mesh, 0, (A + B) * 0.5f, FVector3f((B - A).Size() * 0.5f, 0.4f, 0.4f), 0.55f, Turn);
		}
		struct FCloth
		{
			float X;
			float Width;
			float Drop;
			FLinearColor Color;
		};
		const FCloth Cloths[] = { { 18.f, 58.f, 74.f, FLinearColor(0.95f, 0.92f, 0.84f) }, { 86.f, 44.f, 58.f, FLinearColor(0.32f, 0.45f, 0.72f) },
			{ 140.f, 72.f, 92.f, FLinearColor(0.78f, 0.3f, 0.24f) }, { 222.f, 30.f, 46.f, FLinearColor(0.82f, 0.74f, 0.32f) } };
		for (const FCloth& Cloth : Cloths)
		{
			Sheet(Mesh, 0, Cloth.X, Cloth.Width, LineZ, Cloth.Drop, Cloth.Width / 30.f, [](float Down) { return 0.8f + 0.6f * Down / 90.f; }, bNear ? 10 : 3, bNear ? 4 : 1,
				[Color = Cloth.Color](float, float, float Crest) { return Color * (0.7f + 0.3f * Crest); }, 0.6f);
			if (bNear)
			{
				for (const float Peg : { Cloth.X + 3.f, Cloth.X + Cloth.Width - 3.f })
				{
					BoxFromTo(Mesh, 0, FVector3f(Peg - 0.6f, -1.2f, LineZ(Peg) - 6.f), FVector3f(Peg + 0.6f, 1.2f, LineZ(Peg) + 2.f), 0.7f);
				}
			}
		}
	}

	/** A wall lamp: a plate on the wall (Y = 0), a swan-neck arm out toward -Y and a square lantern of frosted glass (section 1) under it. */
	void BuildWallLamp(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		BoxFromTo(Mesh, 0, FVector3f(-5.f, -1.5f, -8.f), FVector3f(5.f, 0.f, 8.f), 0.5f);
		BoxFromTo(Mesh, 0, FVector3f(-1.2f, -20.f, 3.f), FVector3f(1.2f, -1.5f, 5.5f), 0.5f);
		const FVector3f Lantern(0.f, -20.f, -8.f);
		BoxFromTo(Mesh, 0, Lantern + FVector3f(-8.f, -8.f, 9.f), Lantern + FVector3f(8.f, 8.f, 12.f), 0.5f);
		BoxFromTo(Mesh, 1, Lantern + FVector3f(-6.f, -6.f, -9.f), Lantern + FVector3f(6.f, 6.f, 9.f), 1.f, 1.f);
		if (bNear)
		{
			for (const FVector2f Corner : { FVector2f(-6.f, -6.f), FVector2f(6.f, -6.f), FVector2f(6.f, 6.f), FVector2f(-6.f, 6.f) })
			{
				BoxFromTo(Mesh, 0, Lantern + FVector3f(Corner.X - 0.8f, Corner.Y - 0.8f, -10.f), Lantern + FVector3f(Corner.X + 0.8f, Corner.Y + 0.8f, 9.f), 0.5f);
			}
			BoxFromTo(Mesh, 0, Lantern + FVector3f(-7.f, -7.f, -12.f), Lantern + FVector3f(7.f, 7.f, -10.f), 0.5f);
		}
	}

	// ---------------------------------------------------------------------------------------------------------------

	struct FPart
	{
		EMapMesh Kind;
		const TCHAR* Name;
		TFunction<void(FIronveilMeshBuilder&, bool)> Build;
		TArray<EMapSurface> Looks;
		/** Where the far stand-in takes over (screen size). */
		float FarFrom;
		/** Solid parts: the boxes it collides with (none: walked and shot through). */
		TArray<FBox3f> Solid;
		/** Joinery finished as the walls are (IronveilMapWallArt): how high over the ground its foot hangs (cm); negative for what keeps the plain looks. */
		float Lift = -1.f;
	};
}

bool IronveilMapHouseParts::Build(IronveilMapArt::FLibrary& Out)
{
	using namespace IronveilMapHousePartsDetail;
	constexpr float Half = FenceLength * 0.5f;
	const FPart Parts[] = {
		{ EMapMesh::WindowLeaf, TEXT("SM_BD_WindowLeaf"), BuildWindowLeaf, { EMapSurface::Trim, EMapSurface::Window }, 0.12f, {}, 110.f },
		{ EMapMesh::LouvreShutter, TEXT("SM_BD_LouvreShutter"), BuildLouvreShutter, { EMapSurface::PaintGreen }, 0.15f, {}, 110.f },
		{ EMapMesh::DoorLeaf, TEXT("SM_BD_DoorLeaf"), [](FIronveilMeshBuilder& Mesh, bool bNear) { BuildDoorLeaf(Mesh, bNear, false); }, { EMapSurface::WoodDark, EMapSurface::Metal },
		  0.12f, {}, 15.f },
		{ EMapMesh::DoorLeafGlazed, TEXT("SM_BD_DoorLeafGlazed"), [](FIronveilMeshBuilder& Mesh, bool bNear) { BuildDoorLeaf(Mesh, bNear, true); },
		  { EMapSurface::Trim, EMapSurface::Metal, EMapSurface::Window }, 0.12f, {}, 15.f },
		{ EMapMesh::DoorPlank, TEXT("SM_BD_DoorPlank"), BuildDoorPlank, { EMapSurface::Wood, EMapSurface::Metal }, 0.12f, {}, 15.f },
		{ EMapMesh::Curtain, TEXT("SM_BD_Curtain"), BuildCurtain, { EMapSurface::PlasterCream }, 0.1f, {} },
		{ EMapMesh::FencePicket, TEXT("SM_BD_FencePicket"), BuildPicketFence, { EMapSurface::PaintWhite }, 0.15f, { FBox3f(FVector3f(-Half, -5.f, 0.f), FVector3f(Half, 5.f, PicketHeight)) }, 4.f },
		{ EMapMesh::FenceRail, TEXT("SM_BD_FenceRail"), BuildRailFence, { EMapSurface::Wood }, 0.15f,
		  { FBox3f(FVector3f(-Half, -7.f, 0.f), FVector3f(-Half + 14.f, 7.f, RailFenceHeight + 8.f)), FBox3f(FVector3f(-Half, -12.f, 29.f), FVector3f(Half, -7.f, 114.f)) } },
		{ EMapMesh::FenceBamboo, TEXT("SM_BD_FenceBamboo"), BuildBambooFence, { EMapSurface::Bamboo }, 0.15f,
		  { FBox3f(FVector3f(-Half, -7.f, 0.f), FVector3f(Half, 4.5f, BambooFenceHeight)) } },
		{ EMapMesh::GasBottle, TEXT("SM_BD_GasBottle"), BuildGasBottle, { EMapSurface::PaintRed, EMapSurface::Metal }, 0.08f, {} },
		{ EMapMesh::WaterDrum, TEXT("SM_BD_WaterDrum"), BuildWaterDrum, { EMapSurface::PaintBlue }, 0.1f, { FBox3f(FVector3f(-29.f, -29.f, 0.f), FVector3f(29.f, 29.f, 88.f)) } },
		{ EMapMesh::RoofTank, TEXT("SM_BD_RoofTank"), BuildRoofTank, { EMapSurface::PaintBlack }, 0.12f, { FBox3f(FVector3f(-55.f, -55.f, 0.f), FVector3f(55.f, 55.f, 137.f)) } },
		{ EMapMesh::ACUnit, TEXT("SM_BD_ACUnit"), [](FIronveilMeshBuilder& Mesh, bool bNear)
		  {
			  // Off the wall by its brackets' depth, so it hangs from them and not half in the wall.
			  FIronveilMeshBuilder Unit;
			  BuildACUnit(Unit, bNear);
			  Mesh.Append(Unit, FTransform3f(FVector3f(0.f, -17.f, 0.f)));
		  }, { EMapSurface::PaintWhite }, 0.1f, {} },
		{ EMapMesh::SatelliteDish, TEXT("SM_BD_SatelliteDish"), BuildSatelliteDish, { EMapSurface::PaintWhite }, 0.1f, {} },
		{ EMapMesh::GardenBench, TEXT("SM_BD_GardenBench"), BuildBench, { EMapSurface::Wood }, 0.1f, { FBox3f(FVector3f(-75.f, -20.f, 0.f), FVector3f(75.f, 25.f, 80.f)) }, 20.f },
		{ EMapMesh::WoodStack, TEXT("SM_BD_WoodStack"), BuildWoodStack, { EMapSurface::Wood }, 0.1f, { FBox3f(FVector3f(-60.f, -30.f, 0.f), FVector3f(60.f, 30.f, 62.f)) } },
		{ EMapMesh::ClayPots, TEXT("SM_BD_ClayPots"), BuildClayPots, { EMapSurface::PaintWhite }, 0.08f, {} },
		{ EMapMesh::Washing, TEXT("SM_BD_Washing"), BuildWashing, { EMapSurface::PaintWhite }, 0.1f, {} },
		{ EMapMesh::WallLamp, TEXT("SM_BD_WallLamp"), BuildWallLamp, { EMapSurface::PaintBlack, EMapSurface::PaintWhite }, 0.06f, {} },
		{ EMapMesh::CeilingFan, TEXT("SM_BD_CeilingFan"), BuildCeilingFan, { EMapSurface::PaintWhite }, 0.06f, {} },
	};
	bool bOk = true;
	for (const FPart& Part : Parts)
	{
		const int32 Sections = Part.Looks.Num();
		FIronveilMeshBuilder Near(Sections);
		Part.Build(Near, true);
		FIronveilMeshBuilder Far(Sections);
		Part.Build(Far, false);
		TArray<UMaterialInterface*> Materials;
		for (const EMapSurface Look : Part.Looks)
		{
			// Glass a leaf holds is seen through; the drawn look (M_BD_Glass) is for panes with nothing behind them.
			Materials.Add(Look == EMapSurface::Window ? IronveilMapWallArt::Pane() : (Part.Lift >= 0.f ? IronveilMapWallArt::Fitted(Out, Look) : Out.Surface(Look)));
		}
		if (Part.Lift >= 0.f)
		{
			auto Place = [&Part](const FIronveilMeshBuilder::FVertex& Vertex) { return IronveilMapWallArt::Joinery(Vertex, Part.Lift); };
			Near = IronveilMapWallArt::Dressed(Near, Sections, Place);
			Far = IronveilMapWallArt::Dressed(Far, Sections, Place);
		}
		FIronveilMeshCollisionShapes Shapes;
		Shapes.Boxes = Part.Solid;
		UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(MeshPath(Part.Name), { &Near, &Far }, { 1.f, Part.FarFrom }, Materials,
			Part.Solid.IsEmpty() ? EIronveilMeshCollision::None : EIronveilMeshCollision::Simple, Shapes);
		Out.Meshes[static_cast<int32>(Part.Kind)] = Mesh;
		bOk &= Mesh != nullptr;
		if (!Mesh)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("House parts: %s could not be saved."), Part.Name);
		}
	}
	return bOk;
}
