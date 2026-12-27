#include "IronveilMapTreeCards.h"

#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"

namespace IronveilMapTreeCards
{
	namespace Detail
	{
		using FPin = FIronveilMaterialPin;

		/** Each pixel of the atlas is the average of this many squared, each cut out sharply. */
		constexpr int32 Samples = 3;
		/** Opacity a leaf is cut out at, as in the leaves' materials. */
		constexpr uint8 Cut = 107;
		/** The cover a pixel of the atlas must have to be drawn. */
		constexpr float Clip = 0.4f;
		/** Clear pixels kept round a picture, so the small mips of two cells do not mix. */
		constexpr int32 Padding = 6;
		/** The share of a card's height at each row of its outline. */
		constexpr float RowHeights[3] = { 0.f, FCell::Waist, 1.f };

		/** How steeply (its sine) and from how far (cm) a tree is looked down on where FromAbove begins and where it is whole. */
		const TCHAR* const FromAbove = TEXT("float Away = length(Ray); return smoothstep(0.1, 0.45, -Ray.z / max(Away, 1.0)) * smoothstep(3000.0, 18000.0, Away);");
		/** So much of the way a tree's colour then goes to that of the land. */
		constexpr float TakesLand = 0.3f;
		const FLinearColor Land(0.12f, 0.125f, 0.06f);

		bool ReadTexture(const UMaterialInterface* Material, FName Name, EGammaSpace Gamma, FImage& Out)
		{
			UTexture* Texture = nullptr;
			FImage Source;
			if (!Material->GetTextureParameterValue(FMaterialParameterInfo(Name), Texture) || !Texture || !Texture->Source.IsValid() || !Texture->Source.GetMipImage(Source, 0))
			{
				return false;
			}
			Source.CopyTo(Out, ERawImageFormat::BGRA8, Gamma);
			return true;
		}

		FColor Pick(const FImage& Image, const FVector2f& UV, bool bWrap)
		{
			const float U = bWrap ? UV.X - FMath::FloorToFloat(UV.X) : UV.X;
			const float V = bWrap ? UV.Y - FMath::FloorToFloat(UV.Y) : UV.Y;
			const int32 X = FMath::Clamp(static_cast<int32>(U * Image.SizeX), 0, static_cast<int32>(Image.SizeX) - 1);
			const int32 Y = FMath::Clamp(static_cast<int32>(V * Image.SizeY), 0, static_cast<int32>(Image.SizeY) - 1);
			return reinterpret_cast<const FColor*>(Image.RawData.GetData())[static_cast<int64>(Y) * Image.SizeX + X];
		}

		/** The picture while it is drawn, at Samples times its size. */
		struct FCanvas
		{
			int32 Width = 0;
			int32 Height = 0;
			TArray<FLinearColor> Colour;
			TArray<FVector3f> Normal;
			/** Toward the viewer; lowest where nothing has been drawn. */
			TArray<float> Depth;

			FCanvas(int32 InWidth, int32 InHeight) : Width(InWidth), Height(InHeight)
			{
				Colour.Init(FLinearColor::Black, Width * Height);
				Normal.Init(FVector3f::ZeroVector, Width * Height);
				Depth.Init(-MAX_flt, Width * Height);
			}
		};

		/**
		 * How far a pixel lies behind what surrounds it, as shade: the hollows between boughs are dark in the near tree by
		 * its own shadow, which the picture must carry itself. Reach: how deep (cm) a hollow goes fully dark.
		 */
		void ShadeHollows(FCanvas& Canvas, float Reach)
		{
			const int32 Stride = Canvas.Width + 1;
			TArray<double> Sum;
			TArray<int32> Count;
			Sum.SetNumZeroed(Stride * (Canvas.Height + 1));
			Count.SetNumZeroed(Stride * (Canvas.Height + 1));
			for (int32 Y = 0; Y < Canvas.Height; ++Y)
			{
				for (int32 X = 0; X < Canvas.Width; ++X)
				{
					const float Depth = Canvas.Depth[Y * Canvas.Width + X];
					const bool bHit = Depth > -MAX_flt;
					const int32 At = (Y + 1) * Stride + X + 1;
					Sum[At] = Sum[At - 1] + Sum[At - Stride] - Sum[At - Stride - 1] + (bHit ? Depth : 0.0);
					Count[At] = Count[At - 1] + Count[At - Stride] - Count[At - Stride - 1] + (bHit ? 1 : 0);
				}
			}
			constexpr int32 Radius = 22;
			for (int32 Y = 0; Y < Canvas.Height; ++Y)
			{
				for (int32 X = 0; X < Canvas.Width; ++X)
				{
					const int32 Index = Y * Canvas.Width + X;
					if (Canvas.Depth[Index] <= -MAX_flt)
					{
						continue;
					}
					const int32 X0 = FMath::Max(X - Radius, 0);
					const int32 X1 = FMath::Min(X + Radius + 1, Canvas.Width);
					const int32 Y0 = FMath::Max(Y - Radius, 0) * Stride;
					const int32 Y1 = FMath::Min(Y + Radius + 1, Canvas.Height) * Stride;
					const double Around = (Sum[Y1 + X1] - Sum[Y1 + X0] - Sum[Y0 + X1] + Sum[Y0 + X0]) / FMath::Max(Count[Y1 + X1] - Count[Y1 + X0] - Count[Y0 + X1] + Count[Y0 + X0], 1);
					const float Behind = static_cast<float>(Around) - Canvas.Depth[Index];
					Canvas.Colour[Index] *= FMath::Clamp(0.94f - Behind / Reach, 0.42f, 1.06f);
				}
			}
		}

		/** Draws one tree's triangles onto the canvas, the nearest leaf of each pixel winning. */
		void DrawTree(FCanvas& Canvas, const FTree& Tree, const FVector3f& Right, const FVector3f& Toward, float Half, float Top, const FVector2f& PerCm)
		{
			const TArray<FIronveilMeshBuilder::FVertex>& Vertices = Tree.Mesh->GetVertices();
			for (int32 Section = 0; Section < Tree.Skins.Num(); ++Section)
			{
				const FSkin* const Skin = Tree.Skins[Section];
				if (!Skin)
				{
					continue;
				}
				const TArray<int32>& Indices = Tree.Mesh->GetSectionIndices(Section);
				for (int32 Index = 0; Index + 2 < Indices.Num(); Index += 3)
				{
					const FIronveilMeshBuilder::FVertex* Corner[3] = { &Vertices[Indices[Index]], &Vertices[Indices[Index + 1]], &Vertices[Indices[Index + 2]] };
					FVector3f P[3];
					FVector2f S[3];
					for (int32 K = 0; K < 3; ++K)
					{
						P[K] = Tree.Transform.TransformPosition(Corner[K]->Position);
						S[K] = FVector2f((FVector3f::DotProduct(P[K], Right) + Half) * PerCm.X, (Top - P[K].Z) * PerCm.Y) * static_cast<float>(Samples);
					}
					const float Area = (S[1].X - S[0].X) * (S[2].Y - S[0].Y) - (S[2].X - S[0].X) * (S[1].Y - S[0].Y);
					if (FMath::Abs(Area) < 0.01f)
					{
						continue;
					}
					const int32 X0 = FMath::Max(FMath::FloorToInt(FMath::Min3(S[0].X, S[1].X, S[2].X)), 0);
					const int32 X1 = FMath::Min(FMath::CeilToInt(FMath::Max3(S[0].X, S[1].X, S[2].X)), Canvas.Width - 1);
					const int32 Y0 = FMath::Max(FMath::FloorToInt(FMath::Min3(S[0].Y, S[1].Y, S[2].Y)), 0);
					const int32 Y1 = FMath::Min(FMath::CeilToInt(FMath::Max3(S[0].Y, S[1].Y, S[2].Y)), Canvas.Height - 1);
					for (int32 Y = Y0; Y <= Y1; ++Y)
					{
						for (int32 X = X0; X <= X1; ++X)
						{
							const FVector2f At(X + 0.5f, Y + 0.5f);
							const float B = ((At.X - S[0].X) * (S[2].Y - S[0].Y) - (S[2].X - S[0].X) * (At.Y - S[0].Y)) / Area;
							const float C = ((S[1].X - S[0].X) * (At.Y - S[0].Y) - (At.X - S[0].X) * (S[1].Y - S[0].Y)) / Area;
							const float A = 1.f - B - C;
							if (A < 0.f || B < 0.f || C < 0.f)
							{
								continue;
							}
							const float Depth = FVector3f::DotProduct(P[0] * A + P[1] * B + P[2] * C, Toward);
							const int32 Pixel = Y * Canvas.Width + X;
							if (Depth <= Canvas.Depth[Pixel])
							{
								continue;
							}
							const FVector2f UV = Corner[0]->UV * A + Corner[1]->UV * B + Corner[2]->UV * C;
							const FColor Texel = Pick(Skin->Colour, UV, !Skin->bMasked);
							if (Skin->bMasked && Texel.A < Cut)
							{
								continue;
							}
							const FVector3f N = (Corner[0]->Normal * A + Corner[1]->Normal * B + Corner[2]->Normal * C).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
							FVector3f Lit = N;
							if (Skin->Normal.SizeX > 0)
							{
								FVector3f T = Corner[0]->Tangent * A + Corner[1]->Tangent * B + Corner[2]->Tangent * C;
								T = (T - N * FVector3f::DotProduct(T, N)).GetSafeNormal();
								const FVector3f Down = FVector3f::CrossProduct(N, T) * Corner[0]->BinormalSign;
								const FColor Bump = Pick(Skin->Normal, UV, !Skin->bMasked);
								Lit = T * (Bump.R / 127.5f - 1.f) + Down * (Bump.G / 127.5f - 1.f) + N * FMath::Max(Bump.B / 127.5f - 1.f, 0.1f);
							}
							Lit = Tree.Transform.TransformVectorNoScale(Lit).GetSafeNormal();
							const FLinearColor Tint = Corner[0]->Color * A + Corner[1]->Color * B + Corner[2]->Color * C;
							Canvas.Depth[Pixel] = Depth;
							Canvas.Colour[Pixel] = FLinearColor(Texel) * Tint * Tree.Light;
							Canvas.Normal[Pixel] = FVector3f(FVector3f::DotProduct(Lit, Right), -Lit.Z, FMath::Max(FVector3f::DotProduct(Lit, Toward), 0.05f));
						}
					}
				}
			}
		}

		/** A cell's own pixels: colour with coverage as alpha, and normals. */
		struct FPicture
		{
			int32 Wide = 0;
			int32 High = 0;
			TArray<FLinearColor> Colour;
			TArray<FVector3f> Normal;
			FLinearColor Mean = FLinearColor(0.f, 0.f, 0.f, 0.f);
		};

		FPicture Shrink(const FCanvas& Canvas)
		{
			FPicture Out;
			Out.Wide = Canvas.Width / Samples;
			Out.High = Canvas.Height / Samples;
			Out.Colour.Init(FLinearColor(0.f, 0.f, 0.f, 0.f), Out.Wide * Out.High);
			Out.Normal.Init(FVector3f(0.f, 0.f, 1.f), Out.Wide * Out.High);
			for (int32 Y = 0; Y < Out.High; ++Y)
			{
				for (int32 X = 0; X < Out.Wide; ++X)
				{
					FLinearColor Sum(0.f, 0.f, 0.f, 0.f);
					FVector3f Bump = FVector3f::ZeroVector;
					int32 Hits = 0;
					for (int32 Sample = 0; Sample < Samples * Samples; ++Sample)
					{
						const int32 Pixel = (Y * Samples + Sample / Samples) * Canvas.Width + X * Samples + Sample % Samples;
						if (Canvas.Depth[Pixel] > -MAX_flt)
						{
							Sum += Canvas.Colour[Pixel];
							Bump += Canvas.Normal[Pixel];
							++Hits;
						}
					}
					if (Hits > 0)
					{
						const FLinearColor Average = Sum * (1.f / Hits);
						Out.Mean += FLinearColor(Average.R, Average.G, Average.B, 1.f);
						Out.Colour[Y * Out.Wide + X] = FLinearColor(Average.R, Average.G, Average.B, static_cast<float>(Hits) / (Samples * Samples));
						Out.Normal[Y * Out.Wide + X] = Bump.GetSafeNormal(UE_SMALL_NUMBER, FVector3f(0.f, 0.f, 1.f));
					}
				}
			}
			Out.Mean *= 1.f / FMath::Max(Out.Mean.A, 1.f);
			return Out;
		}

		/**
		 * Brings back what the averaging took: light needles against the dark between them. Without it a picture is a smooth
		 * cushion where the near tree, at the same size on screen, is all fine contrast. Bark hardly any: it is smooth from there.
		 */
		void Crisp(FPicture& Picture)
		{
			constexpr int32 Radius = 2;
			auto Brightness = [](const FLinearColor& Value) { return Value.R * 0.3f + Value.G * 0.6f + Value.B * 0.1f; };
			TArray<float> Bright;
			Bright.SetNumUninitialized(Picture.Colour.Num());
			for (int32 Index = 0; Index < Bright.Num(); ++Index)
			{
				Bright[Index] = Picture.Colour[Index].A > 0.f ? Brightness(Picture.Colour[Index]) : -1.f;
			}
			for (int32 Y = 0; Y < Picture.High; ++Y)
			{
				for (int32 X = 0; X < Picture.Wide; ++X)
				{
					const int32 Index = Y * Picture.Wide + X;
					if (Bright[Index] < 0.f)
					{
						continue;
					}
					float Sum = 0.f;
					int32 Count = 0;
					for (int32 NY = FMath::Max(Y - Radius, 0); NY <= FMath::Min(Y + Radius, Picture.High - 1); ++NY)
					{
						for (int32 NX = FMath::Max(X - Radius, 0); NX <= FMath::Min(X + Radius, Picture.Wide - 1); ++NX)
						{
							const float Near = Bright[NY * Picture.Wide + NX];
							Sum += FMath::Max(Near, 0.f);
							Count += Near >= 0.f ? 1 : 0;
						}
					}
					const float Over = Bright[Index] / FMath::Max(Sum / Count, 0.0001f) - 1.f;
					FLinearColor& Colour = Picture.Colour[Index];
					const bool bBark = Colour.R > Colour.G && Colour.B > 0.2f * Colour.R;
					const float Gain = FMath::Clamp(1.f + (bBark ? 0.15f : 0.9f) * Over, 0.5f, 1.7f);
					Colour = FLinearColor(Colour.R * Gain, Colour.G * Gain, Colour.B * Gain, Colour.A);
				}
			}
		}

		/**
		 * Breaks up the edges of the needles. A pine's pads come out of the averaging as a few lumps with smooth edges, and from
		 * 45 m on, where the smaller mips show, as cut paper. Along their edges tufts are added and bitten off by turns, three to
		 * six pixels wide, as much of the one as of the other, so the crown stays as full; the tufts are lighter and the gaps
		 * between them darker all over the pads. Being wider than a pixel of the next two mips, they last there and do not
		 * flicker. Wood is left as it is. Needs the clear pixels coloured (Spread).
		 */
		void BreakEdges(FPicture& Picture)
		{
			const int32 Count = Picture.Colour.Num();
			auto Soften = [&Picture](TArray<float>& Values, int32 Radius)
			{
				TArray<float> Across;
				Across.SetNumUninitialized(Values.Num());
				auto Run = [Radius](const TArray<float>& From, TArray<float>& To, int32 Lines, int32 Length, int32 LineStep, int32 Step)
				{
					for (int32 Line = 0; Line < Lines; ++Line)
					{
						for (int32 At = 0; At < Length; ++At)
						{
							float Sum = 0.f;
							for (int32 Near = FMath::Max(At - Radius, 0); Near <= FMath::Min(At + Radius, Length - 1); ++Near)
							{
								Sum += From[Line * LineStep + Near * Step];
							}
							To[Line * LineStep + At * Step] = Sum / (2 * Radius + 1);
						}
					}
				};
				for (int32 Pass = 0; Pass < 2; ++Pass)
				{
					Run(Values, Across, Picture.High, Picture.Wide, Picture.Wide, 1);
					Run(Across, Values, Picture.Wide, Picture.High, 1, Picture.Wide);
				}
			};
			TArray<float> Needles;
			TArray<float> Wood;
			Needles.SetNumUninitialized(Count);
			Wood.SetNumUninitialized(Count);
			int32 Covered = 0;
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const FLinearColor& Colour = Picture.Colour[Index];
				const bool bNeedles = Colour.G >= Colour.R;
				Needles[Index] = bNeedles ? Colour.A : 0.f;
				Wood[Index] = bNeedles ? 0.f : Colour.A;
				Covered += Colour.A > Clip ? 1 : 0;
			}
			Soften(Needles, 2);
			Soften(Wood, 1);

			// Smooth noise in tufts of this many pixels, and half as wide ones on them, about 0 with a spread of 1.
			constexpr float Tuft = 6.f;
			const int32 Stride = FMath::CeilToInt(Picture.Wide / (Tuft * 0.5f)) + 2;
			FRandomStream Random(2297);
			TArray<float> Lattice[2];
			for (TArray<float>& Values : Lattice)
			{
				Values.SetNumUninitialized(Stride * (FMath::CeilToInt(Picture.High / (Tuft * 0.5f)) + 2));
				for (float& Value : Values)
				{
					Value = Random.FRand();
				}
			}
			auto Noise = [&Lattice, Stride](int32 Octave, float X, float Y)
			{
				const int32 Column = FMath::FloorToInt(X);
				const int32 Row = FMath::FloorToInt(Y);
				const float Right = FMath::SmoothStep(0.f, 1.f, X - Column);
				const float Down = FMath::SmoothStep(0.f, 1.f, Y - Row);
				const float* const Value = &Lattice[Octave][Row * Stride + Column];
				return FMath::Lerp(FMath::Lerp(Value[0], Value[1], Right), FMath::Lerp(Value[Stride], Value[Stride + 1], Right), Down);
			};
			TArray<float> Edge;
			TArray<float> Broken;
			Edge.SetNumUninitialized(Count);
			Broken.SetNumUninitialized(Count);
			for (int32 Y = 0; Y < Picture.High; ++Y)
			{
				for (int32 X = 0; X < Picture.Wide; ++X)
				{
					const int32 Index = Y * Picture.Wide + X;
					const float U = (X + 0.5f) / Tuft;
					const float V = (Y + 0.5f) / Tuft;
					const float Tufts = FMath::Clamp((0.7f * Noise(0, U, V) + 0.3f * Noise(1, U * 2.f, V * 2.f) - 0.5f) / 0.163f, -1.6f, 1.6f);
					Edge[Index] = FMath::Clamp(4.f * Needles[Index] * (1.f - Needles[Index]), 0.f, 1.f) * FMath::Clamp(1.f - 4.f * Wood[Index], 0.f, 1.f);
					FLinearColor& Colour = Picture.Colour[Index];
					Broken[Index] = Colour.A + 0.8f * Edge[Index] * Tufts;
					if (Colour.G >= Colour.R)
					{
						const float Light = 1.f + 0.2f * Tufts;
						Colour = FLinearColor(Colour.R * Light, Colour.G * Light, Colour.B * Light, Colour.A);
					}
				}
			}
			// As many pixels shown as before.
			float Low = -1.f;
			float High = 1.f;
			for (int32 Pass = 0; Pass < 16; ++Pass)
			{
				const float Shift = 0.5f * (Low + High);
				int32 Shown = 0;
				for (int32 Index = 0; Index < Count; ++Index)
				{
					Shown += Broken[Index] + Shift * Edge[Index] > Clip ? 1 : 0;
				}
				(Shown < Covered ? Low : High) = Shift;
			}
			for (int32 Index = 0; Index < Count; ++Index)
			{
				Picture.Colour[Index].A = FMath::Clamp(Broken[Index] + High * Edge[Index], 0.f, 1.f);
			}
		}

		/** At each of the outline's heights as wide as it takes for the straight edges between them to hold every row. */
		void Outline(const FPicture& Picture, float PerCmX, FCell& Cell)
		{
			for (int32 Pass = 0; Pass < 6; ++Pass)
			{
				for (int32 Y = 0; Y < Picture.High; ++Y)
				{
					int32 First = Picture.Wide;
					int32 Last = -1;
					for (int32 X = 0; X < Picture.Wide; ++X)
					{
						if (Picture.Colour[Y * Picture.Wide + X].A > 0.3f)
						{
							First = FMath::Min(First, X);
							Last = X;
						}
					}
					if (Last < 0)
					{
						continue;
					}
					const float Height = 1.f - (Y + 0.5f) / Picture.High;
					const int32 Lower = Height < FCell::Waist ? 0 : 1;
					const float Along = (Height - RowHeights[Lower]) / (RowHeights[Lower + 1] - RowHeights[Lower]);
					const FVector2f Needed(FMath::Max(Cell.HalfWidth - First / PerCmX, 4.f), FMath::Max((Last + 1) / PerCmX - Cell.HalfWidth, 4.f));
					for (int32 Edge = 0; Edge < 2; ++Edge)
					{
						const float Missing = Needed[Edge] - FMath::Lerp(Cell.Reach[Lower][Edge], Cell.Reach[Lower + 1][Edge], Along);
						if (Missing > 0.f)
						{
							// Shared by how near each height is.
							const float Weight = FMath::Square(Along) + FMath::Square(1.f - Along);
							Cell.Reach[Lower][Edge] = FMath::Min(Cell.Reach[Lower][Edge] + Missing * (1.f - Along) / Weight, Cell.HalfWidth);
							Cell.Reach[Lower + 1][Edge] = FMath::Min(Cell.Reach[Lower + 1][Edge] + Missing * Along / Weight, Cell.HalfWidth);
						}
					}
				}
			}
		}

		/** Clear pixels take the nearest colour and normal, spreading out from the tree, so no mip fringes it. */
		TArray<uint8> Spread(FPicture& Picture)
		{
			TArray<uint8> Known;
			Known.SetNumZeroed(Picture.Wide * Picture.High);
			for (int32 Index = 0; Index < Known.Num(); ++Index)
			{
				Known[Index] = Picture.Colour[Index].A > 0.f ? 1 : 0;
			}
			for (int32 Pass = 1; Pass <= 10; ++Pass)
			{
				for (int32 Y = 0; Y < Picture.High; ++Y)
				{
					for (int32 X = 0; X < Picture.Wide; ++X)
					{
						const int32 Index = Y * Picture.Wide + X;
						if (Known[Index])
						{
							continue;
						}
						FLinearColor Sum(0.f, 0.f, 0.f, 0.f);
						FVector3f Bump = FVector3f::ZeroVector;
						int32 Hits = 0;
						for (const FIntPoint& Step : { FIntPoint(-1, 0), FIntPoint(1, 0), FIntPoint(0, -1), FIntPoint(0, 1) })
						{
							const int32 NX = X + Step.X;
							const int32 NY = Y + Step.Y;
							const int32 Next = NY * Picture.Wide + NX;
							if (NX >= 0 && NX < Picture.Wide && NY >= 0 && NY < Picture.High && Known[Next] && Known[Next] <= Pass)
							{
								Sum += Picture.Colour[Next];
								Bump += Picture.Normal[Next];
								++Hits;
							}
						}
						if (Hits > 0)
						{
							Picture.Colour[Index] = FLinearColor(Sum.R / Hits, Sum.G / Hits, Sum.B / Hits, 0.f);
							Picture.Normal[Index] = Bump.GetSafeNormal(UE_SMALL_NUMBER, FVector3f(0.f, 0.f, 1.f));
							Known[Index] = static_cast<uint8>(Pass + 1);
						}
					}
				}
			}
			return Known;
		}

		UTexture2D* Store(const FString& AssetName, const TArray<FColor>& Pixels, int32 Side, bool bNormals)
		{
			UPackage* const Package = IronveilEditorAssets::MakeFreshPackage(IronveilMapArt::ArtRoot / AssetName, FPackageName::GetAssetPackageExtension());
			if (!Package)
			{
				return nullptr;
			}
			UTexture2D* const Texture = NewObject<UTexture2D>(Package, *AssetName, RF_Public | RF_Standalone);
			Texture->PreEditChange(nullptr);
			Texture->Source.Init(Side, Side, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Pixels.GetData()));
			Texture->SRGB = !bNormals;
			Texture->CompressionSettings = bNormals ? TC_Normalmap : TC_Default;
			Texture->LODGroup = bNormals ? TEXTUREGROUP_WorldNormalMap : TEXTUREGROUP_World;
			if (!bNormals)
			{
				Texture->bDoScaleMipsForAlphaCoverage = true;
				Texture->AlphaCoverageThresholds = FVector4(0.f, 0.f, 0.f, Clip);
			}
			Texture->AddressX = TA_Clamp;
			Texture->AddressY = TA_Clamp;
			Texture->PostEditChange();
			return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
		}
	}

	bool ReadSkin(const UMaterialInterface* Material, FSkin& Out)
	{
		if (!Material)
		{
			return false;
		}
		Out.bMasked = Detail::ReadTexture(Material, TEXT("Leaves"), EGammaSpace::sRGB, Out.Colour);
		if (!Out.bMasked && !Detail::ReadTexture(Material, TEXT("Bark"), EGammaSpace::sRGB, Out.Colour))
		{
			return false;
		}
		if (!Detail::ReadTexture(Material, Out.bMasked ? TEXT("LeavesNormal") : TEXT("BarkNormal"), EGammaSpace::Linear, Out.Normal))
		{
			Out.Normal = FImage();
		}
		return true;
	}

	bool ReadMesh(const UStaticMesh* Mesh, FIronveilMeshBuilder& Out, int32 LOD)
	{
		const FMeshDescription* const Description = Mesh && Mesh->IsSourceModelValid(LOD) ? Mesh->GetMeshDescription(LOD) : nullptr;
		if (!Description)
		{
			return false;
		}
		const FStaticMeshConstAttributes Attributes(*Description);
		const TVertexAttributesConstRef<FVector3f> Positions = Attributes.GetVertexPositions();
		const TVertexInstanceAttributesConstRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
		const TVertexInstanceAttributesConstRef<FVector3f> Tangents = Attributes.GetVertexInstanceTangents();
		const TVertexInstanceAttributesConstRef<float> Signs = Attributes.GetVertexInstanceBinormalSigns();
		const TVertexInstanceAttributesConstRef<FVector4f> Colours = Attributes.GetVertexInstanceColors();
		const TVertexInstanceAttributesConstRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
		Out = FIronveilMeshBuilder(Description->PolygonGroups().Num());
		TMap<FVertexInstanceID, int32> Added;
		int32 Section = 0;
		for (const FPolygonGroupID Group : Description->PolygonGroups().GetElementIDs())
		{
			for (const FTriangleID Triangle : Description->GetPolygonGroupTriangles(Group))
			{
				int32 Corners[3] = {};
				for (int32 Corner = 0; Corner < 3; ++Corner)
				{
					const FVertexInstanceID Instance = Description->GetTriangleVertexInstance(Triangle, Corner);
					if (const int32* const Known = Added.Find(Instance))
					{
						Corners[Corner] = *Known;
						continue;
					}
					const FVector4f Colour = Colours[Instance];
					Corners[Corner] = Out.AddVertex(Positions[Description->GetVertexInstanceVertex(Instance)], Normals[Instance], FLinearColor(Colour.X, Colour.Y, Colour.Z, Colour.W), UVs.Get(Instance, 0));
					Out.SetTangent(Corners[Corner], Tangents[Instance], Signs[Instance]);
					Added.Add(Instance, Corners[Corner]);
				}
				Out.AddTriangle(Section, Corners[0], Corners[1], Corners[2], FVector3f::UpVector);
			}
			++Section;
		}
		return Out.NumTriangles() > 0;
	}

	FAtlas::FAtlas(int32 InSize) : Size(InSize)
	{
		Colour.Init(FLinearColor(0.f, 0.f, 0.f, 0.f), Size * Size);
		Normal.Init(FVector3f(0.f, 0.f, 1.f), Size * Size);
	}

	FCell FAtlas::Draw(TConstArrayView<FTree> Trees, float Yaw, const FIntRect& Box, float Foot, bool bTufts)
	{
		using namespace Detail;
		const FVector3f Right(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
		const FVector3f Toward(-Right.Y, Right.X, 0.f);
		FCell Cell;
		Cell.Foot = Foot;
		Cell.Top = 100.f;
		Cell.HalfWidth = 50.f;
		for (const FTree& Tree : Trees)
		{
			for (const FIronveilMeshBuilder::FVertex& Vertex : Tree.Mesh->GetVertices())
			{
				const FVector3f P = Tree.Transform.TransformPosition(Vertex.Position);
				Cell.Top = FMath::Max(Cell.Top, P.Z);
				Cell.HalfWidth = FMath::Max(Cell.HalfWidth, FMath::Abs(FVector3f::DotProduct(P, Right)));
			}
		}
		const int32 Wide = Box.Width() - 2 * Padding;
		const int32 High = Box.Height() - 2 * Padding;
		// The tree is stretched to fill its cell both ways; the card puts it back to its own shape.
		const FVector2f PerCm(Wide / (2.f * Cell.HalfWidth), High / (Cell.Top - Foot));
		FCanvas Canvas(Wide * Samples, High * Samples);
		for (const FTree& Tree : Trees)
		{
			DrawTree(Canvas, Tree, Right, Toward, Cell.HalfWidth, Cell.Top, PerCm);
		}
		ShadeHollows(Canvas, 130.f);
		FPicture Picture = Shrink(Canvas);
		Crisp(Picture);
		const FVector2f Texel(1.f / Size, 1.f / Size);
		Cell.UV = FBox2f(FVector2f(Box.Min.X + Padding, Box.Min.Y + Padding) * Texel, FVector2f(Box.Max.X - Padding, Box.Max.Y - Padding) * Texel);
		const TArray<uint8> Known = Spread(Picture);
		if (bTufts)
		{
			BreakEdges(Picture);
		}
		Outline(Picture, PerCm.X, Cell);
		for (int32 Y = Box.Min.Y; Y < Box.Max.Y; ++Y)
		{
			for (int32 X = Box.Min.X; X < Box.Max.X; ++X)
			{
				const int32 SX = X - Box.Min.X - Padding;
				const int32 SY = Y - Box.Min.Y - Padding;
				const bool bDrawn = SX >= 0 && SX < Wide && SY >= 0 && SY < High && Known[SY * Wide + SX];
				Colour[Y * Size + X] = bDrawn ? Picture.Colour[SY * Wide + SX] : FLinearColor(Picture.Mean.R, Picture.Mean.G, Picture.Mean.B, 0.f);
				Normal[Y * Size + X] = bDrawn ? Picture.Normal[SY * Wide + SX] : FVector3f(0.f, 0.f, 1.f);
			}
		}
		return Cell;
	}

	bool FAtlas::Save(const FString& Name, UTexture2D*& OutColour, UTexture2D*& OutNormal) const
	{
		TArray<FColor> Pixels;
		Pixels.SetNumUninitialized(Size * Size);
		for (int32 Index = 0; Index < Pixels.Num(); ++Index)
		{
			Pixels[Index] = Colour[Index].ToFColor(true);
		}
		OutColour = Detail::Store(Name, Pixels, Size, false);
		// A copy to look at outside the editor, as the other plants' textures have.
		FImageUtils::SaveImageByExtension(*(FPaths::ProjectSavedDir() / TEXT("Vegetation") / (Name + TEXT(".png"))), FImageView(Pixels.GetData(), Size, Size));
		const int32 Half = Size / 2;
		auto Packed = [](float Value) { return static_cast<uint8>(FMath::RoundToInt((Value * 0.5f + 0.5f) * 255.f)); };
		Pixels.SetNumUninitialized(Half * Half);
		for (int32 Y = 0; Y < Half; ++Y)
		{
			for (int32 X = 0; X < Half; ++X)
			{
				const int32 At = Y * 2 * Size + X * 2;
				const FVector3f N = (Normal[At] + Normal[At + 1] + Normal[At + Size] + Normal[At + Size + 1]).GetSafeNormal(UE_SMALL_NUMBER, FVector3f(0.f, 0.f, 1.f));
				Pixels[Y * Half + X] = FColor(Packed(N.X), Packed(N.Y), Packed(N.Z));
			}
		}
		OutNormal = Detail::Store(Name + TEXT("_N"), Pixels, Half, true);
		return OutColour && OutNormal;
	}

	FIronveilMaterialPin FromAbove(FIronveilMaterialGraph& Graph, const FIronveilMaterialPin& FromCamera)
	{
		return Graph.Custom(Detail::FromAbove, { { TEXT("Ray"), FromCamera } }, 1);
	}

	FIronveilMaterialPin TakeLand(FIronveilMaterialGraph& Graph, const FIronveilMaterialPin& Colour, const FIronveilMaterialPin& Above)
	{
		return Graph.Lerp(Colour, Graph.Color(Detail::Land), Graph.Mul(Above, Graph.Scalar(Detail::TakesLand)));
	}

	UMaterialInterface* MakeMaterial(UTexture2D* ColourAtlas, UTexture2D* NormalAtlas, UTexture2D* Macro)
	{
		using Detail::FPin;
		UMaterial* const Material = ColourAtlas && NormalAtlas ? IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_BD_TreeCards")) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		Material->BlendMode = BLEND_Masked;
		Material->TwoSided = true;
		Material->OpacityMaskClipValue = Detail::Clip;
		Material->SetShadingModel(MSM_TwoSidedFoliage);
		FIronveilMaterialGraph Graph(*Material);
		const FPin UV = Graph.TexCoord(0);
		const FPin Picture = Graph.Texture(ColourAtlas, UV);
		const FPin Vertex = Graph.VertexColor();
		const FPin Random = Graph.PerInstanceRandom();
		// The near boughs' own variation (IronveilMapConifers), so a tree keeps its colour where its cards take over.
		const FPin Hue = Graph.Lerp(Graph.Color(FLinearColor(1.05f, 0.99f, 0.9f)), Graph.Color(FLinearColor(0.94f, 1.01f, 0.98f)), Random);
		const FPin Light = Graph.Lerp(Graph.Scalar(0.86f), Graph.Scalar(1.12f), Graph.Frac(Graph.Mul(Random, Graph.Scalar(7.13f))));
		// Needles and leaves from bark, by colour: greener than they are red, or with next to no blue in them. Light comes
		// through the first only (the trunks glowed orange with it), and their picture lacks the shade the near tree's boughs
		// throw on each other, so it is drawn darker.
		const FPin Painted{ Picture.Expression, 0 };
		const FPin Leafy = Graph.Custom(TEXT("float3 C = max(Shown, 0.0001); return saturate(max((C.g - C.r) / C.g * 6.0 + 0.6, (0.2 - C.b / C.r) * 10.0));"), { { TEXT("Shown"), Painted } }, 1);
		const FPin Shown = Graph.Mul(Painted, Graph.Lerp(Graph.Scalar(1.f), Graph.Scalar(0.8f), Leafy));
		const FPin Near = Graph.Mul(Graph.Mul(Graph.Mul(Shown, Graph.Power({ Vertex.Expression, 0 }, 2.2f)), Graph.Mul(Hue, Light)), Graph.MacroVariation(Macro, 0.12f));
		const FPin FromCamera = Graph.CameraRelativePosition();
		const FPin Above = FromAbove(Graph, FromCamera);
		// Turned leaves deeper far off, as the near trees' do it (MakeLeavesMaterial); needles and bark as they are.
		const FPin Albedo = TakeLand(Graph, Graph.Lerp(Near, Graph.DeeperWithDistance(Near), Leafy), Above);
		Graph.Output(Albedo, MP_BaseColor);
		Graph.Output(Graph.Mul(Albedo, Graph.Mul(Graph.Color(FLinearColor(0.8f, 0.8f, 0.38f)), Leafy)), MP_SubsurfaceColor);
		// Seen from behind, the picture is its mirror image: left stays left and up stays up, only toward the eye turns
		// (the engine turns the whole normal over on a back face, so the first two are turned here to stay).
		const FPin Bump = Graph.Texture(NormalAtlas, UV, true);
		const FPin Lit = Graph.Custom(TEXT("return normalize(lerp(Side, float3(Side.x * 0.4, -1.0, 0.15), 0.9 * Above));"), { { TEXT("Side"), FPin{ Bump.Expression, 0 } }, { TEXT("Above"), Above } }, 3);
		Graph.Output(Graph.Append(Graph.Mul(Graph.Mask(Lit, true, true), Graph.TwoSidedSign()), Graph.Mask(Lit, false, false, true)), MP_Normal);
		// A card near edge-on fades out: the others crossing it show the tree. Only when it is a tenth of its width: gone at
		// a quarter, a tree seen from a car or on the run changed its outline at a stroke. Its shadow stays whole.
		const FPin EdgeOn = Graph.Custom(TEXT("return GetShadowReplaceState() ? 1.0 : saturate((abs(dot(Facing, normalize(Ray))) - 0.04) * 6.0);"),
			{ { TEXT("Facing"), Graph.FaceNormal() }, { TEXT("Ray"), FromCamera } }, 1);
		Graph.Output(Graph.Mul({ Picture.Expression, 4 }, EdgeOn), MP_OpacityMask);
		Graph.Output(Graph.Scalar(1.f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.f), MP_Specular);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	void AddCard(FIronveilMeshBuilder& Mesh, int32 Section, const FCell& Cell, const FVector3f& Foot, float Yaw, float Scale, bool bMirror, const FLinearColor& Tint, float Climb, float Wide, float Shade)
	{
		const FVector3f Right(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
		const FVector3f Facing(-Right.Y, Right.X, 0.f);
		const FVector2f Size = Cell.UV.GetSize();
		// The picture's right and down are the card's tangents.
		const FVector3f Along = bMirror ? -Right : Right;
		const float BinormalSign = FVector3f::CrossProduct(Facing, Along).Z < 0.f ? 1.f : -1.f;
		int32 Rows[3][2];
		for (int32 Row = 0; Row < 3; ++Row)
		{
			const float Height = Detail::RowHeights[Row];
			const FLinearColor Lit = Tint * (1.f - Shade * (1.f - Height));
			for (int32 Edge = 0; Edge < 2; ++Edge)
			{
				// A little outside the outline, for the finest needles it left out.
				const float Across = (Edge == 0 ? -1.f : 1.f) * FMath::Min(Cell.Reach[Row][Edge] * 1.03f + 3.f, Cell.HalfWidth);
				const FVector2f UV(Cell.UV.Min.X + Size.X * (Across / Cell.HalfWidth * 0.5f + 0.5f), Cell.UV.Max.Y - Size.Y * Height);
				const FVector3f At = Foot + Along * (Across * Scale * Wide) + Facing * ((bMirror ? -1.f : 1.f) * Cell.Forward[Row] * Scale * Wide) + FVector3f(0.f, 0.f, FMath::Lerp(Cell.Foot, Cell.Top, Height) * Scale + Climb * FVector3f::DotProduct(Along, Right) * Across * Scale * Wide);
				Rows[Row][Edge] = Mesh.AddVertex(At, Facing, FLinearColor(Lit.R, Lit.G, Lit.B, 0.f), UV);
				Mesh.SetTangent(Rows[Row][Edge], Along, BinormalSign);
			}
		}
		for (int32 Row = 0; Row < 2; ++Row)
		{
			Mesh.AddQuad(Section, Rows[Row][0], Rows[Row][1], Rows[Row + 1][1], Rows[Row + 1][0], Facing);
		}
	}
}
