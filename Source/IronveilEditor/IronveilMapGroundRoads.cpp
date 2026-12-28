#include "IronveilMapGround.h"

#include "Engine/StaticMesh.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapGroundDetail.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"

/**
 * A small map's roads close up. Each paved road is a ribbon of tarmac with its shoulders beside it in the terrain's own
 * look, out to where the terrain's mesh takes over (FIronveilMapGeography::TarmacReach); each track a ribbon of the
 * terrain's look pressed into wheel ruts. Where a side road joins, a fine patch follows the rounded corners. Every height
 * comes from FIronveilMapGeography::HeightAt, so what is seen is what players, grass and props stand on.
 */
namespace IronveilMapGroundDetail
{
	namespace
	{
		using FGeo = FIronveilMapGeography;
		using FRoad = FGeo::FRoad;

		/** A road's middle line, with a direction that turns smoothly through its bends. */
		struct FLine
		{
			TArray<FVector2D> Points;
			TArray<FVector2D> Directions;
			TArray<double> Along;

			explicit FLine(const TArray<FVector2D>& In) : Points(In)
			{
				double Length = 0.0;
				for (int32 Index = 0; Index < Points.Num(); ++Index)
				{
					Length += Index > 0 ? FVector2D::Distance(Points[Index], Points[Index - 1]) : 0.0;
					Along.Add(Length);
					const FVector2D Before = Index > 0 ? (Points[Index] - Points[Index - 1]).GetSafeNormal() : FVector2D::ZeroVector;
					const FVector2D After = Index + 1 < Points.Num() ? (Points[Index + 1] - Points[Index]).GetSafeNormal() : FVector2D::ZeroVector;
					Directions.Add((Before + After).GetSafeNormal());
				}
			}

			double Length() const { return Along.Last(); }

			/** The point S metres along (run on straight past either end) and the direction to its left. */
			FVector2D At(double S, FVector2D& OutLeft) const
			{
				int32 Index = 0;
				while (Index + 2 < Points.Num() && Along[Index + 1] < S)
				{
					++Index;
				}
				const double T = (S - Along[Index]) / FMath::Max(Along[Index + 1] - Along[Index], 1.0e-6);
				const FVector2D Direction = FMath::Lerp(Directions[Index], Directions[Index + 1], FMath::Clamp(T, 0.0, 1.0)).GetSafeNormal();
				OutLeft = FVector2D(-Direction.Y, Direction.X);
				return Points[Index] + (Points[Index + 1] - Points[Index]) * T;
			}

			/** Where P lies by the line: metres to its left and along it. */
			void Locate(const FVector2D& P, double& OutAcross, double& OutAlong) const
			{
				double Best = 1.0e12;
				for (int32 Index = 0; Index + 1 < Points.Num(); ++Index)
				{
					const FVector2D Run = Points[Index + 1] - Points[Index];
					const double T = FMath::Clamp(FVector2D::DotProduct(P - Points[Index], Run) / FMath::Max(Run.SizeSquared(), 1.0e-9), 0.0, 1.0);
					const FVector2D From = P - (Points[Index] + Run * T);
					if (From.SizeSquared() < Best)
					{
						Best = From.SizeSquared();
						OutAlong = Along[Index] + T * Run.Size();
						OutAcross = FVector2D::CrossProduct(Run.GetSafeNormal(), From) < 0.0 ? -From.Size() : From.Size();
					}
				}
			}
		};

		struct FPoint
		{
			FVector World = FVector::ZeroVector;
			FLinearColor Color = FLinearColor::Black;
			FVector2f UV = FVector2f::ZeroVector;
			FVector2f Data = FVector2f::ZeroVector;
			/** How far the point's shading is the terrain's own (0 to 1), so the two meet without a seam. */
			float Outer = 0.f;
			FVector2D Map = FVector2D::ZeroVector;
		};

		/** The land's shading at a point, as the terrain's vertices have it. */
		FVector3f LandNormal(const FGeo& Geography, const FVector2D& P)
		{
			constexpr double Step = FGeo::FineSpacing;
			const float DEast = (Geography.HeightAt(P + FVector2D(Step, 0.0)) - Geography.HeightAt(P - FVector2D(Step, 0.0))) / static_cast<float>(Step * 200.0);
			const float DNorth = (Geography.HeightAt(P + FVector2D(0.0, Step)) - Geography.HeightAt(P - FVector2D(0.0, Step))) / static_cast<float>(Step * 200.0);
			return FVector3f(-DNorth, -DEast, 1.f).GetSafeNormal();
		}

		/** Points and the triangles between them, shaded smooth over the whole sheet. */
		struct FSheet
		{
			TArray<FPoint> Points;
			TArray<int32> Corners;

			void Triangle(int32 A, int32 B, int32 C)
			{
				Corners.Append({ A, B, C });
			}
			void Quad(int32 A, int32 B, int32 C, int32 D)
			{
				Triangle(A, B, C);
				Triangle(A, C, D);
			}

			void Emit(const FGeo& Geography, FIronveilMeshBuilder& Mesh, int32 Section, const FVector& Origin) const
			{
				TArray<FVector> Normals;
				Normals.Init(FVector::ZeroVector, Points.Num());
				for (int32 Corner = 0; Corner < Corners.Num(); Corner += 3)
				{
					FVector Face = FVector::CrossProduct(Points[Corners[Corner + 1]].World - Points[Corners[Corner]].World, Points[Corners[Corner + 2]].World - Points[Corners[Corner]].World);
					Face = Face.Z < 0.0 ? -Face : Face;
					for (int32 Index = 0; Index < 3; ++Index)
					{
						Normals[Corners[Corner + Index]] += Face;
					}
				}
				TArray<int32> Placed;
				Placed.Init(INDEX_NONE, Points.Num());
				auto Vertex = [&](int32 Index)
				{
					if (Placed[Index] == INDEX_NONE)
					{
						const FPoint& Point = Points[Index];
						const FVector3f Own = FVector3f(Normals[Index].GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector));
						const FVector3f Normal = Point.Outer > 0.f ? FMath::Lerp(Own, LandNormal(Geography, Point.Map), Point.Outer).GetSafeNormal() : Own;
						Placed[Index] = Mesh.AddVertex(FVector3f(Point.World - Origin), Normal, Point.Color, Point.UV);
						Mesh.SetTangent(Placed[Index], FVector3f::ForwardVector);
						Mesh.SetData(Placed[Index], Point.Data);
					}
					return Placed[Index];
				};
				for (int32 Corner = 0; Corner < Corners.Num(); Corner += 3)
				{
					const int32 A = Vertex(Corners[Corner]);
					const int32 B = Vertex(Corners[Corner + 1]);
					const int32 C = Vertex(Corners[Corner + 2]);
					Mesh.AddTriangle(Section, A, B, C, FVector3f::UpVector);
				}
			}
		};

		/** A ribbon along Line between Columns (metres to its left), a row at each of Rows; Keep says which quads are laid, by their middle. */
		void Ribbon(FSheet& Sheet, const FLine& Line, TConstArrayView<double> Rows, int32 Columns, TFunctionRef<double(int32 Column, double S)> Across,
			TFunctionRef<FPoint(const FVector2D& P, double U, double S)> Make, TFunctionRef<bool(double U, double S)> Keep)
		{
			const int32 First = Sheet.Points.Num();
			for (const double S : Rows)
			{
				FVector2D Left;
				const FVector2D Middle = Line.At(S, Left);
				for (int32 Column = 0; Column < Columns; ++Column)
				{
					const double U = Across(Column, S);
					Sheet.Points.Add(Make(Middle + Left * U, U, S));
				}
			}
			for (int32 Row = 0; Row + 1 < Rows.Num(); ++Row)
			{
				const double S = (Rows[Row] + Rows[Row + 1]) * 0.5;
				for (int32 Column = 0; Column + 1 < Columns; ++Column)
				{
					if (Keep((Across(Column, S) + Across(Column + 1, S)) * 0.5, S))
					{
						const int32 A = First + Row * Columns + Column;
						Sheet.Quad(A, A + 1, A + Columns + 1, A + Columns);
					}
				}
			}
		}

		/** Rows from From to To, StepAt metres apart, with one at each of Marks; every other plain row left out with bCoarse. */
		TArray<double> RowsOf(double From, double To, TConstArrayView<double> Marks, TFunctionRef<double(double)> StepAt, bool bCoarse)
		{
			TArray<double> Fixed = { From, To };
			for (const double Mark : Marks)
			{
				if (Mark > From + 0.02 && Mark < To - 0.02)
				{
					Fixed.Add(Mark);
				}
			}
			Fixed.Sort();
			TArray<double> Out;
			for (int32 Index = 0; Index + 1 < Fixed.Num(); ++Index)
			{
				const double Gap = Fixed[Index + 1] - Fixed[Index];
				const int32 First = Out.Num();
				double Gone = 0.0;
				while (Gone < Gap - 1.0e-3)
				{
					Out.Add(Gone);
					Gone += StepAt(Fixed[Index] + Gone) * (bCoarse ? 2.0 : 1.0);
				}
				// The last step seldom lands on the next mark: all of them drawn together so that it does.
				for (int32 Row = First; Row < Out.Num(); ++Row)
				{
					Out[Row] = Fixed[Index] + Out[Row] * Gap / Gone;
				}
			}
			Out.Add(To);
			return Out;
		}

		double TarmacAt(const FGeo& Geography, const FVector2D& P)
		{
			FGeo::FVerge Verge;
			return Geography.VergeAt(P, Verge) ? Verge.Tarmac : 50.0;
		}

		/** Which way the distance from the tarmac grows. */
		FVector2D AwayFromTarmac(const FGeo& Geography, const FVector2D& P)
		{
			constexpr double Reach = 0.04;
			return FVector2D(TarmacAt(Geography, P + FVector2D(Reach, 0.0)) - TarmacAt(Geography, P - FVector2D(Reach, 0.0)),
				TarmacAt(Geography, P + FVector2D(0.0, Reach)) - TarmacAt(Geography, P - FVector2D(0.0, Reach))).GetSafeNormal();
		}

		/** A point of ground beside a road or on a track, in the terrain's look. */
		FPoint GroundPoint(const FGeo& Geography, const FVector2D& P)
		{
			FPoint Out;
			Out.Map = P;
			Out.World = FVector(FGeo::MapToWorld2D(P), Geography.HeightAt(P));
			Out.Color = Geography.GroundWeights(P);
			// The terrain has no sand on a small map: that channel carries the gravel past the reach of the mix texture.
			Out.Color.G = Geography.FineMix(P).R;
			// Nor mud: the woods' litter, as the terrain has it (AddLandVertex).
			Out.Color.B = static_cast<float>(Geography.FlatLitterAt(P));
			Out.Data = FVector2f(Geography.FlatDataAt(P));
			FGeo::FVerge Verge;
			if (Geography.VergeAt(P, Verge))
			{
				Out.Outer = static_cast<float>(FMath::Min(FMath::SmoothStep(3.4, FGeo::TarmacReach - 0.3, Verge.Tarmac), FMath::SmoothStep(2.6, FGeo::TrackReach - 0.2, Verge.Track + 3.0 * (1.0 - Verge.Trace))));
			}
			return Out;
		}

		/** How far before its end the tarmac of a road that runs on into a track begins to break up (metres; read by M_SL_Road). */
		constexpr double CrumbleReach = 5.0;

		/** A point of tarmac: U and S its place on its road, Relative its place by the mouth, ToEnd how far it is to where a track takes over, and how much shade the woods throw on it (see M_SL_Road). */
		FPoint TarmacPoint(const FGeo& Geography, const FVector2D& P, double U, double S, double Relative, bool bMain, double ToEnd = 1.0e6)
		{
			FPoint Out;
			Out.Map = P;
			FGeo::FVerge Verge;
			Geography.VergeAt(P, Verge);
			Out.World = FVector(FGeo::MapToWorld2D(P), Verge.Level + Verge.Crown);
			// Stored so the shader reads it back evenly (vertex colours are saved as sRGB).
			const double Crumbling = FMath::Pow(FMath::Clamp(1.0 - ToEnd / CrumbleReach, 0.0, 1.0), 2.2);
			// The far woods' shade, which the ground beside the road has in its Data: without it the road shone through the trees in pieces.
			const double Shaded = FMath::Pow(FMath::Clamp(Geography.FlatDataAt(P).Y, 0.0, 1.0), 2.2);
			Out.Color = FLinearColor(bMain ? 1.f : 0.f, static_cast<float>(Shaded), static_cast<float>(Crumbling), static_cast<float>(Verge.Kerb));
			Out.UV = FVector2f(static_cast<float>(U), static_cast<float>(S));
			Out.Data = FVector2f(static_cast<float>(FMath::Clamp(Verge.Tarmac, -20.0, 20.0)), static_cast<float>(FMath::Clamp(Relative, -60.0, 60.0)));
			return Out;
		}

		/** One mesh's levels as they are filled: tarmac in section 0, ground in section 1. */
		struct FPiece
		{
			FSheet Tarmac[2];
			FSheet Ground[2];
		};

		/** Where a road leaves another's edge, on the other's line. */
		struct FMouth
		{
			double Along = 0.0;
			/** 1 where it leaves to the left, -1 to the right. */
			double Side = 1.0;
			bool bPaved = false;
			int32 Road = INDEX_NONE;
		};

		/** How far along the main road either side of a side road's middle its patch reaches, and how far from the main road's edge. */
		constexpr double PatchReach = 9.6;
		constexpr double PatchDepth = 7.6;
		/** A side road's own ribbon starts here past the main road's edge, inside the patch. */
		constexpr double PatchEnd = 6.7;
		/** The main road's shoulder stands aside for a track's own ribbon this far either side of the track. */
		constexpr double TrackGap = 2.8;

		/**
		 * The patch where a side road joins: a grid over the mouth whose points near the tarmac's edge are drawn onto it, so
		 * the rounded corners come out smooth and the ground meets the back of the kerb all the way round.
		 */
		void MouthPatch(const FGeo& Geography, FPiece& Piece, const FLine& Main, double MainHalf, const FMouth& Mouth, const FLine& Side)
		{
			for (int32 Level = 0; Level < 2; ++Level)
			{
				const double Cell = Level == 0 ? 0.4 : 0.8;
				const int32 Columns = FMath::RoundToInt(PatchReach * 2.0 / Cell);
				const int32 Rows = FMath::RoundToInt(PatchDepth / Cell);
				for (const bool bTarmac : { true, false })
				{
					// The ground begins at the back of the stones, not on top of them: level with their uneven tops it cut a saw into them.
					const double Target = bTarmac ? 0.05 : 0.14;
					FSheet& Sheet = bTarmac ? Piece.Tarmac[Level] : Piece.Ground[Level];
					const int32 First = Sheet.Points.Num();
					TArray<bool> Holds;
					for (int32 Row = 0; Row <= Rows; ++Row)
					{
						for (int32 Column = 0; Column <= Columns; ++Column)
						{
							FVector2D Left;
							const FVector2D Middle = Main.At(Mouth.Along - PatchReach + Column * Cell, Left);
							FVector2D P = Middle + Left * Mouth.Side * (MainHalf + Row * Cell);
							double Edge = TarmacAt(Geography, P);
							if (FMath::Abs(Edge - Target) < 0.72 * Cell)
							{
								for (int32 Pass = 0; Pass < 3; ++Pass)
								{
									P -= AwayFromTarmac(Geography, P) * (Edge - Target);
									Edge = TarmacAt(Geography, P);
								}
								Edge = Target;
							}
							Holds.Add(bTarmac ? Edge <= Target : Edge >= Target);
							if (bTarmac)
							{
								double U = 0.0;
								double S = 0.0;
								Side.Locate(P, U, S);
								Sheet.Points.Add(TarmacPoint(Geography, P, U, S, S - MainHalf, false));
							}
							else
							{
								Sheet.Points.Add(GroundPoint(Geography, P));
							}
						}
					}
					auto Lay = [&](int32 A, int32 B, int32 C)
					{
						if (Holds[A] && Holds[B] && Holds[C])
						{
							Sheet.Triangle(First + A, First + B, First + C);
						}
					};
					for (int32 Row = 0; Row < Rows; ++Row)
					{
						for (int32 Column = 0; Column < Columns; ++Column)
						{
							const int32 A = Row * (Columns + 1) + Column;
							const int32 B = A + 1;
							const int32 C = B + Columns + 1;
							const int32 D = A + Columns + 1;
							// Split across the corner that keeps the most of the quad.
							if (Holds[A] && Holds[C])
							{
								Lay(A, B, C);
								Lay(A, C, D);
							}
							else
							{
								Lay(A, B, D);
								Lay(B, C, D);
							}
						}
					}
				}
			}
		}

		/** Metres past the tarmac's edge of the shoulder's columns, close to and far off; the first starts at the kerb's back. */
		const double ShoulderNear[] = { 0.05, 0.5, 1.1, 1.7, 2.2, 2.6, 3.1, 3.7, 4.4, FIronveilMapGeography::TarmacReach };
		const double ShoulderFar[] = { 0.05, 1.1, 2.2, 3.4, FIronveilMapGeography::TarmacReach };
		/** Metres from a track's middle of its columns: the grass middle, the ruts, their lips and the ground beside. */
		const double TrackNear[] = { 0.0, 0.35, 0.6, 0.8, 1.0, 1.25, 1.6, 2.1, 2.9, FIronveilMapGeography::TrackReach };
		const double TrackFar[] = { 0.0, 0.8, 1.3, 2.3, FIronveilMapGeography::TrackReach };

		class FBuilder
		{
		public:
			FBuilder(const FGeo& InGeography, UMaterialInterface* InLook, TArray<IronveilMapTerrain::FTile>& InOut, const FString& InPrefix)
				: Geography(InGeography), Look(InLook), Out(InOut), Prefix(InPrefix), Asphalt(RoadMaterial()), Stone(KerbMaterial())
			{
				for (const FRoad& Road : Geography.GetRoads())
				{
					Lines.Emplace(Road.Points);
				}
			}

			bool Build()
			{
				if (!Look || !Asphalt || !Stone)
				{
					return false;
				}
				const TArray<FRoad>& Roads = Geography.GetRoads();
				for (int32 Index = 0; Index < Roads.Num(); ++Index)
				{
					if (Roads[Index].bPaved)
					{
						Paved(Index);
					}
					else
					{
						Track(Index);
					}
				}
				Kerbs();
				UE_LOG(LogIronveilContent, Display, TEXT("Roads: %d meshes, %d triangles close up (%d far off), %d kerb stones."), Out.Num(), Triangles, FarTriangles, Stones);
				return bOk;
			}

		private:
			/** The roads that leave Road's edge, or with bAtEnd run on from its last point. */
			TArray<FMouth> MouthsOf(int32 Road, bool bAtEnd = false) const
			{
				TArray<FMouth> Found;
				const TArray<FRoad>& Roads = Geography.GetRoads();
				for (int32 Other = 0; Other < Roads.Num(); ++Other)
				{
					if (Other == Road)
					{
						continue;
					}
					const FVector2D Start = Roads[Other].Points[0];
					double Across = 0.0;
					double Along = 0.0;
					Lines[Road].Locate(Start, Across, Along);
					const bool bRunsOn = Along > Lines[Road].Length() - 0.5;
					if (FMath::Abs(Across) > Roads[Road].Width * 0.5 || bRunsOn != bAtEnd)
					{
						continue;
					}
					FMouth& Mouth = Found.AddDefaulted_GetRef();
					Mouth.Along = Along;
					Mouth.bPaved = Roads[Other].bPaved;
					Mouth.Road = Other;
					FVector2D Left;
					const FVector2D Middle = Lines[Road].At(Along, Left);
					FVector2D Unused;
					Mouth.Side = FVector2D::DotProduct(Lines[Other].At(FMath::Min(10.0, Lines[Other].Length()), Unused) - Middle, Left) > 0.0 ? 1.0 : -1.0;
				}
				return Found;
			}

			/** The paved road another road's first point lies on, or none. */
			int32 OwnerOf(int32 Road) const
			{
				for (int32 Other = 0; Other < Lines.Num(); ++Other)
				{
					if (Other != Road && Geography.GetRoads()[Other].bPaved && MouthsOf(Other).ContainsByPredicate([Road](const FMouth& Mouth) { return Mouth.Road == Road; }))
					{
						return Other;
					}
				}
				return INDEX_NONE;
			}

			static bool OnFineGround(const FVector2D& P)
			{
				constexpr double MaxX = FGeo::FineMinX + (FGeo::FinePointsX - 1) * FGeo::FineSpacing;
				constexpr double MaxY = FGeo::FineMinY + (FGeo::FinePointsY - 1) * FGeo::FineSpacing;
				return P.X > FGeo::FineMinX && P.Y > FGeo::FineMinY && P.X < MaxX && P.Y < MaxY;
			}

			void Paved(int32 Index)
			{
				const FLine& Line = Lines[Index];
				const double Half = Geography.GetRoads()[Index].Width * 0.5;
				const TArray<FMouth> Mouths = MouthsOf(Index);
				const bool bRunsOn = MouthsOf(Index, true).Num() > 0;
				const int32 Owner = OwnerOf(Index);
				const bool bMain = Owner == INDEX_NONE;
				const double OwnerHalf = bMain ? 0.0 : Geography.GetRoads()[Owner].Width * 0.5;
				TArray<double> Marks;
				double MouthAt = -1.0e4;
				for (const FMouth& Mouth : Mouths)
				{
					for (const double Reach : Mouth.bPaved ? TArray<double>{ PatchReach } : TArray<double>{ TrackGap, FGeo::TrackReach + 0.1 })
					{
						Marks.Append({ Mouth.Along - Reach, Mouth.Along + Reach });
					}
					MouthAt = Mouth.bPaved ? Mouth.Along : MouthAt;
				}
				auto StepAt = [this, &Line, Half](double S)
				{
					FVector2D Left;
					const FVector2D Middle = Line.At(S, Left);
					if (!OnFineGround(Middle))
					{
						return 6.0;
					}
					// As fine as the kerb stones where there are any, so the ground behind them drops where they do.
					for (const double Side : { -1.0, 1.0 })
					{
						FGeo::FVerge Verge;
						if (Geography.VergeAt(Middle + Left * Side * (Half + 0.1), Verge) && Verge.Kerb > 0.01)
						{
							return 1.0;
						}
					}
					return 2.5;
				};
				auto ShoulderKept = [&Mouths, Half](double U, double S)
				{
					for (const FMouth& Mouth : Mouths)
					{
						if (U * Mouth.Side > 0.0 && FMath::Abs(S - Mouth.Along) < (Mouth.bPaved ? PatchReach : TrackGap))
						{
							return false;
						}
					}
					return FMath::Abs(U) > Half;
				};
				const double Start = bMain ? 0.0 : OwnerHalf + PatchEnd;
				const double End = Line.Length();
				if (bRunsOn)
				{
					Marks.Append({ End - CrumbleReach, End - 0.5 * CrumbleReach });
				}
				constexpr double Chunk = 75.0;
				const int32 Chunks = FMath::Max(1, FMath::RoundToInt((End - Start) / Chunk));
				for (int32 Number = 0; Number < Chunks; ++Number)
				{
					FPiece Piece;
					if (!bMain && Number == 0)
					{
						const TArray<FMouth> OnOwner = MouthsOf(Owner);
						MouthPatch(Geography, Piece, Lines[Owner], OwnerHalf, *OnOwner.FindByPredicate([Index](const FMouth& Mouth) { return Mouth.Road == Index; }), Line);
					}
					const double From = FMath::Lerp(Start, End, static_cast<double>(Number) / Chunks);
					const double To = FMath::Lerp(Start, End, static_cast<double>(Number + 1) / Chunks);
					for (int32 Level = 0; Level < 2; ++Level)
					{
						const TArray<double> Rows = RowsOf(From, To, Marks, StepAt, Level > 0);
						const TArray<double> Lanes = Level == 0 ? TArray<double>{ -1.0, -0.72, -0.38, 0.0, 0.38, 0.72, 1.0 } : TArray<double>{ -1.0, 0.0, 1.0 };
						Ribbon(Piece.Tarmac[Level], Line, Rows, Lanes.Num(), [&](int32 Column, double S) { return Lanes[Column] * (FMath::Abs(Lanes[Column]) > 0.99 ? Half + 0.05 : Half); },
							[&](const FVector2D& P, double U, double S) { return TarmacPoint(Geography, P, U, S, bMain ? S - MouthAt : S - OwnerHalf, bMain, bRunsOn ? End - S : 1.0e6); }, [](double, double) { return true; });
						const TConstArrayView<double> Shoulder = Level == 0 ? TConstArrayView<double>(ShoulderNear) : TConstArrayView<double>(ShoulderFar);
						for (const double Side : { -1.0, 1.0 })
						{
							auto Across = [&](int32 Column, double S)
							{
								if (Column > 0)
								{
									return Side * (Half + Shoulder[Column]);
								}
								FVector2D Left;
								const FVector2D Middle = Line.At(S, Left);
								FGeo::FVerge Verge;
								// At the back of the stones, where the lowered kerb of a drive still has them too; without stones at the tarmac.
								return Side * (Half + (Geography.VergeAt(Middle + Left * Side * (Half + 0.1), Verge) && Verge.Kerb > 0.12 ? 0.14 : 0.05));
							};
							Ribbon(Piece.Ground[Level], Line, Rows, Shoulder.Num(), Across, [&](const FVector2D& P, double U, double S)
							{
								FPoint Point = GroundPoint(Geography, P);
								// The outer edge tucked just under the terrain.
								Point.World.Z -= FMath::Abs(U) > Half + FGeo::TarmacReach - 0.01 ? 2.5 : 0.0;
								return Point;
							}, ShoulderKept);
						}
						if (bRunsOn && Number == Chunks - 1)
						{
							// Past a square end where a track takes over: the ground across it, but for the track's own ribbon.
							TArray<double> Past;
							for (const double Reach : Shoulder)
							{
								Past.Add(End + Reach);
							}
							TArray<double> Sides;
							for (int32 Column = Shoulder.Num() - 1; Column >= 0; --Column)
							{
								Sides.Add(-Half - Shoulder[Column]);
							}
							for (const double Reach : Shoulder)
							{
								Sides.Add(Half + Reach);
							}
							Ribbon(Piece.Ground[Level], Line, Past, Sides.Num(), [&](int32 Column, double) { return Sides[Column]; }, [&](const FVector2D& P, double U, double S)
							{
								FPoint Point = GroundPoint(Geography, P);
								Point.World.Z -= FMath::Max(FMath::Abs(U) - Half, S - End) > FGeo::TarmacReach - 0.01 ? 2.5 : 0.0;
								return Point;
							}, [&](double U, double) { return FMath::Abs(U) > Half; });
						}
					}
					Save(Piece);
				}
			}

			void Track(int32 Index)
			{
				const FLine& Line = Lines[Index];
				// From the edge of the tarmac it leaves, wherever along it that is.
				double Start = 0.0;
				FVector2D Left;
				while (Start < Line.Length() && TarmacAt(Geography, Line.At(Start, Left)) < 0.05)
				{
					Start += 0.01;
				}
				const double End = Line.Length() + 2.4;
				const double Marks[] = { Start + 0.45, Start + 1.05, Start + 1.7 };
				constexpr double Chunk = 40.0;
				const int32 Chunks = FMath::Max(1, FMath::RoundToInt((End - Start) / Chunk));
				for (int32 Number = 0; Number < Chunks; ++Number)
				{
					FPiece Piece;
					const double From = FMath::Lerp(Start, End, static_cast<double>(Number) / Chunks);
					const double To = FMath::Lerp(Start, End, static_cast<double>(Number + 1) / Chunks);
					for (int32 Level = 0; Level < 2; ++Level)
					{
						const TArray<double> Rows = RowsOf(From, To, Marks, [](double) { return 1.0; }, Level > 0);
						const TConstArrayView<double> Half = Level == 0 ? TConstArrayView<double>(TrackNear) : TConstArrayView<double>(TrackFar);
						auto Across = [&Half](int32 Column, double)
						{
							const int32 Off = Column - (Half.Num() - 1);
							return Off < 0 ? -Half[-Off] : Half[Off];
						};
						Ribbon(Piece.Ground[Level], Line, Rows, Half.Num() * 2 - 1, Across, [&](const FVector2D& P, double U, double S)
						{
							FPoint Point = GroundPoint(Geography, P);
							Point.World.Z -= FMath::Abs(U) > FGeo::TrackReach - 0.01 || S > End - 0.01 ? 2.5 : 0.0;
							return Point;
						}, [](double, double) { return true; });
					}
					Save(Piece);
				}
			}

			void Save(const FPiece& Piece)
			{
				const FSheet& Any = Piece.Ground[0].Points.Num() > 0 ? Piece.Ground[0] : Piece.Tarmac[0];
				const FVector Origin(FVector2D(Any.Points[0].World), 0.0);
				FIronveilMeshBuilder Levels[2] = { FIronveilMeshBuilder(2), FIronveilMeshBuilder(2) };
				const bool bTarmac = Piece.Tarmac[0].Corners.Num() > 0;
				for (int32 Level = 0; Level < 2; ++Level)
				{
					if (!bTarmac)
					{
						Levels[Level] = FIronveilMeshBuilder(1);
					}
					Piece.Tarmac[Level].Emit(Geography, Levels[Level], 0, Origin);
					Piece.Ground[Level].Emit(Geography, Levels[Level], bTarmac ? 1 : 0, Origin);
				}
				const TArray<UMaterialInterface*> Materials = bTarmac ? TArray<UMaterialInterface*>{ Asphalt, Look } : TArray<UMaterialInterface*>{ Look };
				Place(Levels[0], Levels[1], 0.42f, Materials, EIronveilMeshCollision::Exact, Origin);
			}

			void Place(const FIronveilMeshBuilder& Near, const FIronveilMeshBuilder& Far, float Switch, const TArray<UMaterialInterface*>& Materials, EIronveilMeshCollision Collision, const FVector& Origin)
			{
				UStaticMesh* const Mesh = IronveilMeshAssets::SaveStaticMesh(FString::Printf(TEXT("%s%02d"), *Prefix, Out.Num()), { &Near, &Far }, { 1.f, Switch }, Materials, Collision,
					FIronveilMeshCollisionShapes(), -1, /*bFullPrecisionUVs*/ true);
				bOk &= Mesh != nullptr;
				Triangles += Near.NumTriangles();
				FarTriangles += Far.NumTriangles();
				Out.Add({ Mesh, Origin, true });
			}

			/**
			 * Walks the tarmac's edge from Start with the tarmac on its right hand, a point every 10 cm, until it has gone
			 * Length metres or left the fine ground.
			 */
			TArray<FVector2D> EdgeFrom(const FVector2D& Start, double Length) const
			{
				TArray<FVector2D> Edge;
				FVector2D P = Start;
				for (double Gone = 0.0; Gone < Length && OnFineGround(P); Gone += 0.1)
				{
					for (int32 Pass = 0; Pass < 2; ++Pass)
					{
						P -= AwayFromTarmac(Geography, P) * TarmacAt(Geography, P);
					}
					Edge.Add(P);
					const FVector2D Away = AwayFromTarmac(Geography, P);
					P += FVector2D(Away.Y, -Away.X) * 0.1;
				}
				return Edge;
			}

			/** Cast kerb stones 91 cm long along every edge that has a kerb, sunk where it drops for a gate. */
			void Kerbs()
			{
				const TArray<FRoad>& Roads = Geography.GetRoads();
				const int32 Main = Roads.IndexOfByPredicate([](const FRoad& Road) { return Road.bPaved; });
				if (Main == INDEX_NONE)
				{
					return;
				}
				const FLine& Line = Lines[Main];
				const double Half = Roads[Main].Width * 0.5;
				FVector2D Left;
				// Both sides of the main road, each walked with the road on the right: the north side eastwards, following the side
				// road up and back, the south side westwards.
				for (const double Side : { 1.0, -1.0 })
				{
					double From = Side > 0.0 ? 0.0 : Line.Length();
					while (!OnFineGround(Line.At(From, Left)))
					{
						From += Side;
					}
					From += 3.0 * Side;
					const FVector2D Middle = Line.At(From, Left);
					Lay(EdgeFrom(Middle + Left * Side * Half, 600.0));
				}
			}

			void Lay(const TArray<FVector2D>& Edge)
			{
				constexpr double StoneLength = 0.915;
				constexpr double Joint = 0.01;
				constexpr double Run = 45.0;
				FRandomStream Random(2044);
				FIronveilMeshBuilder Near;
				FIronveilMeshBuilder Far;
				FVector Origin = FVector::ZeroVector;
				double Begun = 0.0;
				auto Flush = [&]()
				{
					if (Near.NumTriangles() > 0)
					{
						Place(Near, Far, 0.25f, { Stone }, EIronveilMeshCollision::None, Origin);
					}
					Near = FIronveilMeshBuilder();
					Far = FIronveilMeshBuilder();
				};
				// Points come 10 cm apart, so a distance along the edge is an index.
				auto At = [&Edge](double S)
				{
					const double Index = FMath::Clamp(S / 0.1, 0.0, Edge.Num() - 1.001);
					const int32 Low = FMath::FloorToInt(Index);
					return FMath::Lerp(Edge[Low], Edge[Low + 1], Index - Low);
				};
				for (double S = 0.0; S + StoneLength < (Edge.Num() - 1) * 0.1; S += StoneLength + Joint)
				{
					FGeo::FVerge Verge;
					const FVector2D A = At(S);
					const FVector2D B = At(S + StoneLength);
					if (!Geography.VergeAt((A + B) * 0.5, Verge) || Verge.Kerb < 0.05)
					{
						continue;
					}
					if (Near.NumTriangles() == 0)
					{
						Origin = FVector(FGeo::MapToWorld2D(A), Verge.Level);
						Begun = S;
					}
					const float Settle = Random.FRandRange(-0.5f, 0.4f);
					// Each end as high as the kerb is there, so it slopes down to a drive instead of stepping.
					Geography.VergeAt(A, Verge);
					const float LevelA = Verge.Level;
					const float TopA = static_cast<float>(13.0 * Verge.Kerb) + Settle;
					Geography.VergeAt(B, Verge);
					const float LevelB = Verge.Level;
					const float TopB = static_cast<float>(13.0 * Verge.Kerb) + Settle;
					const FVector2D Along = (B - A).GetSafeNormal();
					// The tarmac lies on the right, so the stone's back is to the left.
					const FVector2D Back(-Along.Y, Along.X);
					const float Slide = Random.FRandRange(-0.3f, 0.3f);
					AddStone(Near, A, B, Back, LevelA, LevelB, TopA, TopB, Slide, Random, Origin, true);
					AddStone(Far, A, B, Back, LevelA, LevelB, TopA, TopB, Slide, Random, Origin, false);
					++Stones;
					if (S - Begun > Run)
					{
						Flush();
					}
				}
				Flush();
			}

			/** One stone from A to B: its face a little battered, its top edge rounded off, the joints at its ends open. */
			void AddStone(FIronveilMeshBuilder& Mesh, const FVector2D& A, const FVector2D& B, const FVector2D& Back, float LevelA, float LevelB, float TopA, float TopB, float Slide, FRandomStream& Random,
				const FVector& Origin, bool bNear) const
			{
				using FProfile = TArray<FVector2f, TInlineAllocator<6>>;
				// Across the stone (cm behind the edge) and up it (cm over the road), at an end Top high.
				auto ProfileAt = [bNear](float Top)
				{
					return bNear ? FProfile{ { 0.f, -9.f }, { 0.8f, Top - 2.6f }, { 1.7f, Top - 0.7f }, { 3.6f, Top }, { 14.f, Top - 0.2f }, { 14.5f, -9.f } }
						: FProfile{ { 0.f, -9.f }, { 1.4f, Top }, { 14.f, Top }, { 14.5f, -9.f } };
				};
				const FProfile ProfileA = ProfileAt(TopA);
				const FProfile ProfileB = ProfileAt(TopB);
				const FVector2D WorldBack = FGeo::MapToWorld2D(Back) - FGeo::MapToWorld2D(FVector2D::ZeroVector);
				const FVector3f Outward = FVector3f(FVector(WorldBack, 0.0).GetSafeNormal());
				const FVector3f EndA = FVector3f(FVector(FGeo::MapToWorld2D(A), LevelA) - Origin);
				const FVector3f EndB = FVector3f(FVector(FGeo::MapToWorld2D(B), LevelB) - Origin);
				const float Tone = FMath::Pow(bNear ? Random.FRand() : 0.5f, 2.2f);
				const float Shift = bNear ? Random.FRandRange(0.f, 4.f) : 0.f;
				auto Point = [&](const FVector3f& End, const FVector2f& Of) { return End + Outward * (Of.X + Slide) + FVector3f(0.f, 0.f, Of.Y); };
				auto Dirt = [Top = (TopA + TopB) * 0.5f](float Up) { return FMath::Clamp(1.f - (Up + 1.f) / FMath::Max(Top * 0.7f, 2.f), 0.12f, 1.f); };
				float Round = 0.f;
				for (int32 Index = 0; Index + 1 < ProfileA.Num(); ++Index)
				{
					const FVector2f& P = ProfileA[Index];
					const FVector2f& Q = ProfileA[Index + 1];
					const float Next = Round + (Q - P).Size() / 100.f;
					// A face's normal: its direction turned a quarter, out over the road or up.
					const FVector2f Normal2 = FVector2f(P.Y - Q.Y, Q.X - P.X).GetSafeNormal();
					const FVector3f Normal = Outward * Normal2.X + FVector3f::UpVector * Normal2.Y;
					const int32 V0 = Mesh.AddVertex(Point(EndA, P), Normal, FLinearColor(Tone, 0.f, 0.f, Dirt(P.Y)), FVector2f(Shift, Round));
					const int32 V1 = Mesh.AddVertex(Point(EndB, ProfileB[Index]), Normal, FLinearColor(Tone, 0.f, 0.f, Dirt(P.Y)), FVector2f(Shift + 0.9f, Round));
					const int32 V2 = Mesh.AddVertex(Point(EndB, ProfileB[Index + 1]), Normal, FLinearColor(Tone, 0.f, 0.f, Dirt(Q.Y)), FVector2f(Shift + 0.9f, Next));
					const int32 V3 = Mesh.AddVertex(Point(EndA, Q), Normal, FLinearColor(Tone, 0.f, 0.f, Dirt(Q.Y)), FVector2f(Shift, Next));
					Mesh.AddQuad(0, V0, V1, V2, V3, Normal);
					Round = Next;
				}
				if (!bNear)
				{
					return;
				}
				const FVector3f Along = (EndB - EndA).GetSafeNormal();
				for (const bool bEnd : { false, true })
				{
					const FVector3f& End = bEnd ? EndB : EndA;
					const FProfile& Profile = bEnd ? ProfileB : ProfileA;
					const FVector3f Normal = bEnd ? Along : -Along;
					TArray<int32, TInlineAllocator<6>> Corners;
					for (const FVector2f& Of : Profile)
					{
						Corners.Add(Mesh.AddVertex(Point(End, Of), Normal, FLinearColor(Tone, 0.f, 0.f, 0.8f), Of / 100.f));
					}
					for (int32 Index = 1; Index + 1 < Corners.Num(); ++Index)
					{
						Mesh.AddTriangle(0, Corners[0], Corners[Index], Corners[Index + 1], Normal);
					}
				}
			}

			const FGeo& Geography;
			UMaterialInterface* Look;
			TArray<IronveilMapTerrain::FTile>& Out;
			FString Prefix;
			UMaterialInterface* Asphalt;
			UMaterialInterface* Stone;
			TArray<FLine> Lines;
			int32 Triangles = 0;
			int32 FarTriangles = 0;
			int32 Stones = 0;
			bool bOk = true;
		};
	}
}

bool IronveilMapGround::BuildRoads(const FIronveilMapGeography& Geography, TArray<IronveilMapTerrain::FTile>& OutMeshes, const FString& PackagePrefix)
{
	const FString Look(TerrainLook);
	return IronveilMapGroundDetail::FBuilder(Geography, LoadObject<UMaterialInterface>(nullptr, *Look), OutMeshes, PackagePrefix).Build();
}
