#include "IronveilMapArt.h"

#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "IronveilEditorAssets.h"
#include "IronveilMeshBuilder.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAbs.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionFresnel.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMax.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionPanner.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionStep.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"

const FString IronveilMapArt::ArtRoot = TEXT("/Game/Maps/BengalDelta/Art");

namespace
{
	// ---------------------------------------------------------------------------------------------------------------
	// Noise that tiles: the lattice wraps every Period cells, so a texture drawn with it repeats without a seam.

	float Hash2(int32 X, int32 Y, int32 Seed)
	{
		uint32 N = static_cast<uint32>(X) * 374761393u + static_cast<uint32>(Y) * 668265263u + static_cast<uint32>(Seed) * 2246822519u;
		N = (N ^ (N >> 13)) * 1274126177u;
		return static_cast<float>((N ^ (N >> 16)) & 0xFFFF) / 65535.f;
	}

	/** Value noise 0..1 at (X, Y) in cells, wrapping every Period cells. */
	float TileNoise(float X, float Y, int32 Period, int32 Seed)
	{
		const int32 IX = FMath::FloorToInt(X);
		const int32 IY = FMath::FloorToInt(Y);
		const float FX = FMath::SmoothStep(0.f, 1.f, X - IX);
		const float FY = FMath::SmoothStep(0.f, 1.f, Y - IY);
		auto At = [&](int32 CX, int32 CY) { return Hash2(((CX % Period) + Period) % Period, ((CY % Period) + Period) % Period, Seed); };
		return FMath::Lerp(FMath::Lerp(At(IX, IY), At(IX + 1, IY), FX), FMath::Lerp(At(IX, IY + 1), At(IX + 1, IY + 1), FX), FY);
	}

	/** Fractal noise 0..1 over a texture: U, V in 0..1, BaseCells across at the coarsest octave. */
	float TileFbm(float U, float V, int32 BaseCells, int32 Octaves, int32 Seed)
	{
		float Sum = 0.f;
		float Weight = 0.5f;
		float Total = 0.f;
		int32 Cells = BaseCells;
		for (int32 Octave = 0; Octave < Octaves; ++Octave)
		{
			Sum += TileNoise(U * Cells, V * Cells, Cells, Seed + Octave * 31) * Weight;
			Total += Weight;
			Weight *= 0.5f;
			Cells *= 2;
		}
		return Sum / Total;
	}

	using FPixelFunction = TFunctionRef<FLinearColor(float /*U*/, float /*V*/)>;

	TArray<FLinearColor> Draw(int32 Size, FPixelFunction Pixel)
	{
		TArray<FLinearColor> Pixels;
		Pixels.SetNumUninitialized(Size * Size);
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				Pixels[Y * Size + X] = Pixel((X + 0.5f) / Size, (Y + 0.5f) / Size);
			}
		}
		return Pixels;
	}

	FLinearColor Mix(const FLinearColor& A, const FLinearColor& B, float Alpha)
	{
		return FMath::Lerp(A, B, FMath::Clamp(Alpha, 0.f, 1.f));
	}

	// ---------------------------------------------------------------------------------------------------------------
	// The tiling textures. Each covers the tile size its material uses (noted per texture), so features are true to size.

	/** 4 m: short grass in soft clumps, without features big enough to show the repeat. */
	FLinearColor GrassPixel(float U, float V)
	{
		const float Large = TileFbm(U, V, 8, 4, 11);
		const float Blades = TileNoise(U * 256.f, V * 256.f, 256, 12) * 0.6f + TileNoise(U * 128.f, V * 128.f, 128, 14) * 0.4f;
		const float Dry = FMath::SmoothStep(0.6f, 0.85f, TileFbm(U, V, 12, 2, 13));
		FLinearColor Color = Mix(FLinearColor(0.06f, 0.135f, 0.032f), FLinearColor(0.095f, 0.2f, 0.045f), Large);
		Color = Mix(Color, FLinearColor(0.15f, 0.18f, 0.06f), Dry * 0.25f);
		return Color * (0.82f + 0.36f * Blades);
	}

	/** 4 m: packed earth with pebbles. */
	FLinearColor DirtPixel(float U, float V)
	{
		const float Large = TileFbm(U, V, 5, 4, 21);
		const float Pebble = FMath::SmoothStep(0.82f, 0.9f, TileNoise(U * 140.f, V * 140.f, 140, 22));
		const float Fine = TileNoise(U * 300.f, V * 300.f, 300, 23);
		FLinearColor Color = Mix(FLinearColor(0.15f, 0.095f, 0.055f), FLinearColor(0.23f, 0.16f, 0.1f), Large);
		Color = Mix(Color, FLinearColor(0.27f, 0.23f, 0.19f), Pebble * 0.6f);
		return Color * (0.85f + 0.3f * Fine);
	}

	/** 4 m: beach sand with wind ripples. */
	FLinearColor SandPixel(float U, float V)
	{
		const float Warp = TileFbm(U, V, 4, 3, 31);
		const float Ripple = 0.5f + 0.5f * FMath::Sin((U * 18.f + Warp * 3.f) * 2.f * PI);
		const float Fine = TileNoise(U * 380.f, V * 380.f, 380, 32);
		FLinearColor Color = Mix(FLinearColor(0.52f, 0.42f, 0.27f), FLinearColor(0.68f, 0.58f, 0.4f), TileFbm(U, V, 3, 3, 33));
		return Color * (0.9f + 0.08f * Ripple + 0.12f * (Fine - 0.5f));
	}

	/** 4 m: wet delta mud with shiny puddles. */
	FLinearColor MudPixel(float U, float V)
	{
		const float Large = TileFbm(U, V, 4, 4, 41);
		const float Puddle = FMath::SmoothStep(0.66f, 0.72f, TileFbm(U, V, 6, 3, 42));
		FLinearColor Color = Mix(FLinearColor(0.08f, 0.065f, 0.045f), FLinearColor(0.15f, 0.12f, 0.08f), Large);
		return Mix(Color, FLinearColor(0.05f, 0.06f, 0.06f), Puddle * 0.7f);
	}

	/** 4 m: rows of paddy shoots over wet earth. */
	FLinearColor FieldPixel(float U, float V)
	{
		const float Row = FMath::Fmod(U * 16.f, 1.f);
		const float Clump = FMath::Fmod(V * 16.f + TileNoise(U * 16.f, V * 4.f, 16, 51) * 0.5f, 1.f);
		const float Shoot = (1.f - FMath::SmoothStep(0.25f, 0.45f, FMath::Abs(Row - 0.5f))) * (0.6f + 0.4f * FMath::Sin(Clump * PI));
		const FLinearColor Ground = Mix(FLinearColor(0.07f, 0.07f, 0.04f), FLinearColor(0.1f, 0.11f, 0.06f), TileFbm(U, V, 4, 3, 52));
		const FLinearColor Green = Mix(FLinearColor(0.12f, 0.26f, 0.04f), FLinearColor(0.22f, 0.34f, 0.06f), TileFbm(U, V, 3, 3, 53));
		return Mix(Ground, Green, Shoot);
	}

	/** 1 m: red bricks 25 x 7 cm in running bond, with mortar. */
	FLinearColor BrickPixel(float U, float V)
	{
		constexpr float Rows = 13.f;
		constexpr float Columns = 4.f;
		const float RowF = V * Rows;
		const int32 Row = FMath::FloorToInt(RowF);
		const float Shift = (Row % 2) * 0.5f;
		const float ColumnF = U * Columns + Shift;
		const int32 Column = FMath::FloorToInt(ColumnF);
		const float InRow = RowF - Row;
		const float InColumn = ColumnF - Column;
		const bool bMortar = InRow < 0.13f || InColumn < 0.04f;
		const float Tone = Hash2((Column % 4 + 4) % 4, Row, 61);
		const float Grain = TileNoise(U * 200.f, V * 200.f, 200, 62);
		if (bMortar)
		{
			return FLinearColor(0.32f, 0.3f, 0.27f) * (0.85f + 0.3f * Grain);
		}
		FLinearColor Brick = Mix(FLinearColor(0.3f, 0.08f, 0.04f), FLinearColor(0.45f, 0.16f, 0.07f), Tone);
		Brick = Mix(Brick, FLinearColor(0.2f, 0.08f, 0.05f), FMath::SmoothStep(0.85f, 1.f, Hash2(Column + 7, Row, 63)) * 0.6f);
		return Brick * (0.85f + 0.3f * Grain);
	}

	/** 2 m: lime plaster, near white (the material tints it), mottled and streaked with damp. */
	FLinearColor PlasterPixel(float U, float V)
	{
		const float Mottle = TileFbm(U, V, 6, 4, 71);
		const float Streak = TileNoise(U * 40.f, V * 2.f, 40, 72);
		const float Fine = TileNoise(U * 256.f, V * 256.f, 256, 73);
		const float Shade = 0.82f + 0.12f * Mottle - 0.12f * FMath::SmoothStep(0.6f, 0.9f, Streak) + 0.05f * Fine;
		return FLinearColor(Shade, Shade, Shade);
	}

	/** 2 m: cast concrete with pores and faint formwork lines. */
	FLinearColor ConcretePixel(float U, float V)
	{
		const float Mottle = TileFbm(U, V, 5, 4, 81);
		const float Pore = FMath::SmoothStep(0.86f, 0.9f, TileNoise(U * 180.f, V * 180.f, 180, 82));
		const float Line = FMath::Fmod(V * 2.f, 1.f) < 0.01f ? 0.85f : 1.f;
		const float Shade = (0.58f + 0.16f * Mottle - 0.2f * Pore) * Line;
		return FLinearColor(Shade, Shade, Shade * 0.98f);
	}

	/** 1 m: corrugated sheet (13 waves) with rust stains; tinted per roof. */
	FLinearColor TinPixel(float U, float V)
	{
		const float Wave = 0.5f + 0.5f * FMath::Cos(U * 13.f * 2.f * PI);
		const float Stain = FMath::SmoothStep(0.55f, 0.85f, TileFbm(U * 0.5f, V, 3, 4, 91));
		const float Shade = 0.62f + 0.38f * Wave;
		const FLinearColor Paint(Shade, Shade, Shade);
		return Mix(Paint, FLinearColor(0.32f, 0.16f, 0.07f) * Shade, Stain);
	}

	/** 4 m: a ship's steel, its dark paint mostly rusted through, streaked downward. */
	FLinearColor RustPixel(float U, float V)
	{
		// Rusted through and streaked downward, with flakes of old red-brown paint and dark scale.
		const float Patch = TileFbm(U, V, 6, 5, 101);
		const float Streak = TileNoise(U * 48.f, V * 2.f, 48, 102);
		const float Fine = TileNoise(U * 220.f, V * 220.f, 220, 103);
		const FLinearColor Rust = Mix(FLinearColor(0.2f, 0.075f, 0.025f), FLinearColor(0.36f, 0.15f, 0.05f), Streak * 0.7f + Fine * 0.3f);
		const FLinearColor Paint(0.16f, 0.06f, 0.045f);
		const FLinearColor Scale(0.07f, 0.045f, 0.03f);
		FLinearColor Color = Mix(Rust, Paint, FMath::SmoothStep(0.62f, 0.7f, Patch) * 0.8f);
		Color = Mix(Color, Scale, FMath::SmoothStep(0.25f, 0.32f, 1.f - Patch) * 0.6f);
		return Color * (0.85f + 0.3f * Fine);
	}

	/** 1 m: planks 15 cm wide with grain. */
	FLinearColor WoodPixel(float U, float V)
	{
		const float PlankF = V * 6.66f;
		const int32 Plank = FMath::FloorToInt(PlankF);
		const bool bGap = (PlankF - Plank) < 0.04f;
		const float Grain = TileNoise(U * 6.f, V * 120.f, 6, 111 + Plank);
		const float Tone = Hash2(Plank, 0, 112);
		if (bGap)
		{
			return FLinearColor(0.04f, 0.03f, 0.02f);
		}
		const FLinearColor Base = Mix(FLinearColor(0.2f, 0.11f, 0.05f), FLinearColor(0.32f, 0.19f, 0.09f), Tone);
		return Base * (0.8f + 0.35f * Grain);
	}

	/** 4 m: worn asphalt, speckled, with a few cracks. */
	FLinearColor AsphaltPixel(float U, float V)
	{
		const float Speck = TileNoise(U * 400.f, V * 400.f, 400, 121);
		const float Wear = TileFbm(U, V, 4, 4, 122);
		const float Crack = 1.f - FMath::SmoothStep(0.0f, 0.012f, FMath::Abs(TileFbm(U, V, 3, 4, 123) - 0.5f));
		const float Shade = (0.05f + 0.035f * Wear + 0.03f * Speck) * (1.f - 0.5f * Crack);
		return FLinearColor(Shade, Shade, Shade * 1.05f);
	}

	/** 2 m: a container's ribbed side (ribs 28 cm apart) with grime; tinted per container. */
	FLinearColor ContainerPixel(float U, float V)
	{
		const float Phase = FMath::Fmod(U * 7.f, 1.f);
		const float Rib = Phase < 0.5f ? 0.92f : (Phase < 0.6f || Phase > 0.9f ? 0.72f : 1.f);
		const float Grime = TileFbm(U, V, 4, 4, 131);
		const float Shade = Rib * (0.78f + 0.22f * Grime);
		return FLinearColor(Shade, Shade, Shade);
	}

	/** 64 m: slow light and dark variation laid over every surface, so repeats do not show. */
	FLinearColor MacroPixel(float U, float V)
	{
		const float Value = TileFbm(U, V, 4, 5, 141);
		return FLinearColor(Value, Value, Value);
	}

	/** 8 m: small waves, as a tangent-space normal map. */
	TArray<FLinearColor> DrawWaterNormals(int32 Size)
	{
		TArray<float> Heights;
		Heights.SetNumUninitialized(Size * Size);
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const float U = (X + 0.5f) / Size;
				const float V = (Y + 0.5f) / Size;
				Heights[Y * Size + X] = TileFbm(U, V, 6, 4, 151);
			}
		}
		TArray<FLinearColor> Pixels;
		Pixels.SetNumUninitialized(Size * Size);
		constexpr float Strength = 6.f;
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				auto H = [&](int32 PX, int32 PY) { return Heights[((PY + Size) % Size) * Size + ((PX + Size) % Size)]; };
				const float DX = (H(X + 1, Y) - H(X - 1, Y)) * Strength;
				const float DY = (H(X, Y + 1) - H(X, Y - 1)) * Strength;
				const FVector3f Normal = FVector3f(-DX, -DY, 1.f).GetSafeNormal();
				Pixels[Y * Size + X] = FLinearColor(Normal.X * 0.5f + 0.5f, Normal.Y * 0.5f + 0.5f, Normal.Z * 0.5f + 0.5f);
			}
		}
		return Pixels;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Material graphs built in code. A pin is an expression and which of its outputs to use.

	struct FPin
	{
		UMaterialExpression* Expression = nullptr;
		int32 Output = 0;
	};

	class FGraph
	{
	public:
		explicit FGraph(UMaterial& InMaterial) : Material(InMaterial) {}

		template <typename T>
		T* New()
		{
			// Laid out in columns, so the graph can be read in the editor.
			Cursor += 60;
			return Cast<T>(UMaterialEditingLibrary::CreateMaterialExpression(&Material, T::StaticClass(), -600 - (Cursor / 1200) * 300, Cursor % 1200));
		}

		FPin Scalar(float Value)
		{
			auto* Node = New<UMaterialExpressionConstant>();
			Node->R = Value;
			return { Node };
		}

		FPin Color(const FLinearColor& Value)
		{
			auto* Node = New<UMaterialExpressionConstant3Vector>();
			Node->Constant = Value;
			return { Node };
		}

		FPin ScalarParameter(FName Name, float Default)
		{
			auto* Node = New<UMaterialExpressionScalarParameter>();
			Node->ParameterName = Name;
			Node->DefaultValue = Default;
			return { Node };
		}

		FPin ColorParameter(FName Name, const FLinearColor& Default)
		{
			auto* Node = New<UMaterialExpressionVectorParameter>();
			Node->ParameterName = Name;
			Node->DefaultValue = Default;
			return { Node };
		}

		/** A texture's RGB (output 0); its R, G, B, A are outputs 1 to 4. */
		FPin Texture(UTexture2D* Texture, const FPin& UV, bool bNormalMap = false)
		{
			auto* Node = New<UMaterialExpressionTextureSample>();
			Node->Texture = Texture;
			Node->SamplerType = bNormalMap ? SAMPLERTYPE_Normal : (Texture && !Texture->SRGB ? SAMPLERTYPE_LinearColor : SAMPLERTYPE_Color);
			Node->Coordinates.Connect(UV.Output, UV.Expression);
			return { Node };
		}

		FPin TextureParameter(FName Name, UTexture2D* Default, const FPin& UV)
		{
			auto* Node = New<UMaterialExpressionTextureSampleParameter2D>();
			Node->ParameterName = Name;
			Node->Texture = Default;
			Node->SamplerType = SAMPLERTYPE_Color;
			Node->Coordinates.Connect(UV.Output, UV.Expression);
			return { Node };
		}

		FPin WorldPosition() { return { New<UMaterialExpressionWorldPosition>() }; }
		FPin VertexNormal() { return { New<UMaterialExpressionVertexNormalWS>() }; }
		FPin VertexColor() { return { New<UMaterialExpressionVertexColor>() }; }

		FPin Mask(const FPin& In, bool R, bool G, bool B = false, bool A = false)
		{
			auto* Node = New<UMaterialExpressionComponentMask>();
			Node->Input.Connect(In.Output, In.Expression);
			Node->R = R;
			Node->G = G;
			Node->B = B;
			Node->A = A;
			return { Node };
		}

		template <typename T>
		FPin Binary(const FPin& A, const FPin& B)
		{
			auto* Node = New<T>();
			Node->A.Connect(A.Output, A.Expression);
			Node->B.Connect(B.Output, B.Expression);
			return { Node };
		}

		FPin Mul(const FPin& A, const FPin& B) { return Binary<UMaterialExpressionMultiply>(A, B); }
		FPin Add(const FPin& A, const FPin& B) { return Binary<UMaterialExpressionAdd>(A, B); }
		FPin Sub(const FPin& A, const FPin& B) { return Binary<UMaterialExpressionSubtract>(A, B); }
		FPin Div(const FPin& A, const FPin& B) { return Binary<UMaterialExpressionDivide>(A, B); }
		FPin Max(const FPin& A, const FPin& B) { return Binary<UMaterialExpressionMax>(A, B); }
		FPin Append(const FPin& A, const FPin& B) { return Binary<UMaterialExpressionAppendVector>(A, B); }

		FPin Lerp(const FPin& A, const FPin& B, const FPin& Alpha)
		{
			auto* Node = New<UMaterialExpressionLinearInterpolate>();
			Node->A.Connect(A.Output, A.Expression);
			Node->B.Connect(B.Output, B.Expression);
			Node->Alpha.Connect(Alpha.Output, Alpha.Expression);
			return { Node };
		}

		/** 1 where X >= Y, else 0. */
		FPin Step(const FPin& Y, const FPin& X)
		{
			auto* Node = New<UMaterialExpressionStep>();
			Node->Y.Connect(Y.Output, Y.Expression);
			Node->X.Connect(X.Output, X.Expression);
			return { Node };
		}

		FPin Abs(const FPin& In)
		{
			auto* Node = New<UMaterialExpressionAbs>();
			Node->Input.Connect(In.Output, In.Expression);
			return { Node };
		}

		FPin Saturate(const FPin& In)
		{
			auto* Node = New<UMaterialExpressionSaturate>();
			Node->Input.Connect(In.Output, In.Expression);
			return { Node };
		}

		FPin Power(const FPin& Base, float Exponent)
		{
			auto* Node = New<UMaterialExpressionPower>();
			Node->Base.Connect(Base.Output, Base.Expression);
			Node->ConstExponent = Exponent;
			return { Node };
		}

		FPin Panner(const FPin& Coordinate, float SpeedX, float SpeedY)
		{
			auto* Node = New<UMaterialExpressionPanner>();
			Node->Coordinate.Connect(Coordinate.Output, Coordinate.Expression);
			Node->SpeedX = SpeedX;
			Node->SpeedY = SpeedY;
			return { Node };
		}

		FPin Fresnel(float Exponent)
		{
			auto* Node = New<UMaterialExpressionFresnel>();
			Node->Exponent = Exponent;
			return { Node };
		}

		void Output(const FPin& Pin, EMaterialProperty Property)
		{
			const TArray<FExpressionOutput>& Outputs = Pin.Expression->GetOutputs();
			const FString Name = Outputs.IsValidIndex(Pin.Output) ? Outputs[Pin.Output].OutputName.ToString() : FString();
			bOk &= UMaterialEditingLibrary::ConnectMaterialProperty(Pin.Expression, Name, Property);
		}

		/** A slow variation in 0.85..1.15 from the macro texture, by world XY. */
		FPin MacroVariation(UTexture2D* Macro, float Strength)
		{
			const FPin UV = Div(Mask(WorldPosition(), true, true), Scalar(6400.f));
			const FPin Value = { Texture(Macro, UV).Expression, 1 };
			return Add(Scalar(1.f - Strength), Mul(Value, Scalar(Strength * 2.f)));
		}

		bool bOk = true;

	private:
		UMaterial& Material;
		int32 Cursor = 0;
	};

	UMaterial* NewMaterial(const FString& Name)
	{
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(IronveilMapArt::ArtRoot / Name, FPackageName::GetAssetPackageExtension());
		UMaterial* Material = Package ? NewObject<UMaterial>(Package, *Name, RF_Public | RF_Standalone) : nullptr;
		if (Material)
		{
			// World-position maths needs full precision on phones.
			Material->FloatPrecisionMode = EMaterialFloatPrecisionMode::MFPM_Full;
		}
		return Material;
	}

	/** Marks a material for the instanced meshes the map is built from (cooked builds need it said up front). */
	void UseOnInstances(UMaterial* Material)
	{
		Material->SetMaterialUsage(MATUSAGE_InstancedStaticMeshes);
	}

	UMaterial* FinishMaterial(UMaterial* Material, const FGraph& Graph)
	{
		if (!Graph.bOk)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s: a material connection failed."), *Material->GetName());
			return nullptr;
		}
		UMaterialEditingLibrary::RecompileMaterial(Material);
		return IronveilEditorAssets::SaveAsset(Material) ? Material : nullptr;
	}

	/**
	 * M_BD_Surface: Pattern projected along the face's main axis at TileSize, times Tint and the macro variation. Walls
	 * take (horizontal, -height) so rows run level; floors and roofs take world X and Y.
	 */
	UMaterial* MakeSurfaceMaterial(UTexture2D* DefaultPattern, UTexture2D* Macro)
	{
		UMaterial* Material = NewMaterial(TEXT("M_BD_Surface"));
		if (!Material)
		{
			return nullptr;
		}
		UseOnInstances(Material);
		FGraph Graph(*Material);
		const FPin Position = Graph.Div(Graph.WorldPosition(), Graph.ScalarParameter(TEXT("TileSize"), 100.f));
		const FPin Normal = Graph.Abs(Graph.VertexNormal());
		const FPin NX = Graph.Mask(Normal, true, false);
		const FPin NY = Graph.Mask(Normal, false, true);
		const FPin NZ = Graph.Mask(Normal, false, false, true);
		const FPin Down = Graph.Mul(Graph.Mask(Position, false, false, true), Graph.Scalar(-1.f));
		const FPin FacingX = Graph.Append(Graph.Mask(Position, false, true), Down);
		const FPin FacingY = Graph.Append(Graph.Mask(Position, true, false), Down);
		const FPin Wall = Graph.Lerp(FacingY, FacingX, Graph.Step(NY, NX));
		const FPin UV = Graph.Lerp(Wall, Graph.Mask(Position, true, true), Graph.Step(Graph.Max(NX, NY), NZ));
		const FPin Pattern = Graph.TextureParameter(TEXT("Pattern"), DefaultPattern, UV);
		const FPin Tinted = Graph.Mul(Pattern, Graph.ColorParameter(TEXT("Tint"), FLinearColor::White));
		Graph.Output(Graph.Mul(Tinted, Graph.MacroVariation(Macro, 0.12f)), MP_BaseColor);
		Graph.Output(Graph.ScalarParameter(TEXT("Roughness"), 0.85f), MP_Roughness);
		Graph.Output(Graph.ScalarParameter(TEXT("Metallic"), 0.f), MP_Metallic);
		return FinishMaterial(Material, Graph);
	}

	/** M_BD_Terrain: grass, overlaid by paddy (vertex alpha), dirt (red), mud (blue) and sand (green), seen from above. */
	UMaterial* MakeTerrainMaterial(UTexture2D* Grass, UTexture2D* Dirt, UTexture2D* Sand, UTexture2D* Mud, UTexture2D* Field, UTexture2D* Macro)
	{
		UMaterial* Material = NewMaterial(TEXT("M_BD_Terrain"));
		if (!Material)
		{
			return nullptr;
		}
		FGraph Graph(*Material);
		const FPin UV = Graph.Div(Graph.Mask(Graph.WorldPosition(), true, true), Graph.Scalar(400.f));
		const FPin Weights = Graph.VertexColor();
		FPin Ground = Graph.Texture(Grass, UV);
		Ground = Graph.Lerp(Ground, Graph.Texture(Field, UV), { Weights.Expression, 4 });
		Ground = Graph.Lerp(Ground, Graph.Texture(Dirt, UV), { Weights.Expression, 1 });
		Ground = Graph.Lerp(Ground, Graph.Texture(Mud, UV), { Weights.Expression, 3 });
		Ground = Graph.Lerp(Ground, Graph.Texture(Sand, UV), { Weights.Expression, 2 });
		Graph.Output(Graph.Mul(Ground, Graph.MacroVariation(Macro, 0.18f)), MP_BaseColor);
		Graph.Output(Graph.Scalar(0.93f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.3f), MP_Specular);
		return FinishMaterial(Material, Graph);
	}

	/** M_BD_Foliage: the mesh's vertex colours (stored gamma-encoded, so squared back), two-sided, with macro variation. */
	UMaterial* MakeFoliageMaterial(UTexture2D* Macro)
	{
		UMaterial* Material = NewMaterial(TEXT("M_BD_Foliage"));
		if (!Material)
		{
			return nullptr;
		}
		UseOnInstances(Material);
		Material->TwoSided = true;
		FGraph Graph(*Material);
		const FPin Color = Graph.Power({ Graph.VertexColor().Expression, 0 }, 2.2f);
		Graph.Output(Graph.Mul(Color, Graph.MacroVariation(Macro, 0.15f)), MP_BaseColor);
		Graph.Output(Graph.Scalar(0.8f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.25f), MP_Specular);
		return FinishMaterial(Material, Graph);
	}

	/**
	 * M_BD_Water: translucent; muddy green-brown in the rivers and blue-green at sea (by the water mask), small waves
	 * from two panning normal maps, more opaque at grazing angles.
	 */
	UMaterial* MakeWaterMaterial(UTexture2D* Normals, UTexture2D* WaterMask, float MapWorldSize, const FVector2D& MapWorldMin)
	{
		UMaterial* Material = NewMaterial(TEXT("M_BD_Water"));
		if (!Material)
		{
			return nullptr;
		}
		Material->BlendMode = BLEND_Translucent;
		Material->TranslucencyLightingMode = TLM_SurfacePerPixelLighting;
		FGraph Graph(*Material);
		const FPin World = Graph.WorldPosition();
		const FPin XY = Graph.Mask(World, true, true);
		const FPin WaveA = Graph.Texture(Normals, Graph.Panner(Graph.Div(XY, Graph.Scalar(900.f)), 0.012f, 0.007f), true);
		const FPin WaveB = Graph.Texture(Normals, Graph.Panner(Graph.Div(XY, Graph.Scalar(1500.f)), -0.008f, 0.011f), true);
		// Gentle: the waves half flattened toward straight up, so the surface reads as calm water from any height.
		Graph.Output(Graph.Lerp(Graph.Lerp(WaveA, WaveB, Graph.Scalar(0.5f)), Graph.Color(FLinearColor(0.f, 0.f, 1.f)), Graph.Scalar(0.55f)), MP_Normal);

		// The mask is the map picture's layout: U east from the west edge, V south from the north edge.
		const FPin MaskU = Graph.Div(Graph.Sub(Graph.Mask(World, false, true), Graph.Scalar(MapWorldMin.Y)), Graph.Scalar(MapWorldSize));
		const FPin MaskV = Graph.Div(Graph.Sub(Graph.Scalar(MapWorldMin.X + MapWorldSize), Graph.Mask(World, true, false)), Graph.Scalar(MapWorldSize));
		const FPin Sea = { Graph.Texture(WaterMask, Graph.Append(MaskU, MaskV)).Expression, 1 };
		Graph.Output(Graph.Lerp(Graph.Color(FLinearColor(0.07f, 0.075f, 0.035f)), Graph.Color(FLinearColor(0.012f, 0.07f, 0.08f)), Sea), MP_BaseColor);
		const FPin Opacity = Graph.Add(Graph.Lerp(Graph.Scalar(0.86f), Graph.Scalar(0.74f), Sea), Graph.Mul(Graph.Fresnel(4.f), Graph.Scalar(0.2f)));
		Graph.Output(Graph.Saturate(Opacity), MP_Opacity);
		Graph.Output(Graph.Scalar(0.12f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.5f), MP_Specular);
		return FinishMaterial(Material, Graph);
	}

	struct FSurfaceLook
	{
		EMapSurface Look;
		const TCHAR* Name;
		UTexture2D* Pattern;
		FLinearColor Tint;
		float TileSize;
		float Roughness;
		float Metallic;
	};

	UMaterialInterface* MakeSurfaceInstance(UMaterial* Parent, const FSurfaceLook& Look)
	{
		const FString Name = FString::Printf(TEXT("MI_BD_%s"), Look.Name);
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(IronveilMapArt::ArtRoot / Name, FPackageName::GetAssetPackageExtension());
		if (!Package || !Parent)
		{
			return nullptr;
		}
		UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(Package, *Name, RF_Public | RF_Standalone);
		Instance->SetParentEditorOnly(Parent);
		Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Pattern")), Look.Pattern);
		Instance->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Tint")), Look.Tint);
		Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("TileSize")), Look.TileSize);
		Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Roughness")), Look.Roughness);
		Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Metallic")), Look.Metallic);
		Instance->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Instance) ? Instance : nullptr;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Meshes.

	FString MeshPath(const TCHAR* Name)
	{
		return IronveilMapArt::ArtRoot / Name;
	}

	FLinearColor Shade(const FLinearColor& Color, float Factor)
	{
		return FLinearColor(Color.R * Factor, Color.G * Factor, Color.B * Factor, 1.f);
	}

	/** Leaves lit from above: lighter on top, darker underneath, with a little random variation per corner. */
	TFunction<FLinearColor(const FVector3f&)> LeafColors(const FLinearColor& Dark, const FLinearColor& Light, int32 Seed)
	{
		return [Dark, Light, Seed](const FVector3f& Direction)
		{
			const float Up = Direction.Z * 0.5f + 0.5f;
			const float Jitter = Hash2(FMath::RoundToInt(Direction.X * 97.f), FMath::RoundToInt(Direction.Y * 89.f + Direction.Z * 53.f), Seed);
			return Mix(Dark, Light, Up * 0.8f + Jitter * 0.3f);
		};
	}

	const FLinearColor BarkColor(0.09f, 0.06f, 0.035f);

	UStaticMesh* SaveMesh(const TCHAR* Name, const FIronveilMeshBuilder& LOD0, const FIronveilMeshBuilder* LOD1, UMaterialInterface* Material,
		EIronveilMeshCollision Collision, const FIronveilMeshCollisionShapes& Shapes = FIronveilMeshCollisionShapes(), float LOD1ScreenSize = 0.12f)
	{
		TArray<const FIronveilMeshBuilder*> LODs = { &LOD0 };
		TArray<float> Sizes = { 1.f };
		if (LOD1)
		{
			LODs.Add(LOD1);
			Sizes.Add(LOD1ScreenSize);
		}
		return IronveilMeshAssets::SaveStaticMesh(MeshPath(Name), LODs, Sizes, { Material }, Collision, Shapes);
	}

	/** A broadleaf tree about 10 m tall: a trunk forking into three limbs under a crown of rounded clumps. */
	void BuildBroadTree(FIronveilMeshBuilder& Mesh, bool bDetailed, float CrownWidth, float CrownHeight, float TrunkHeight, int32 Seed)
	{
		const int32 Sides = bDetailed ? 7 : 4;
		const int32 Detail = bDetailed ? 2 : 1;
		Mesh.AddTube(0, FVector3f::ZeroVector, FVector3f::UpVector, TrunkHeight, 38.f, 24.f, Sides, BarkColor, false);
		const FLinearColor Dark(0.03f, 0.075f, 0.018f);
		const FLinearColor Light(0.09f, 0.19f, 0.04f);
		const int32 Clumps = bDetailed ? 6 : 3;
		for (int32 Index = 0; Index < Clumps; ++Index)
		{
			const float Angle = 2.f * PI * (Index + Hash2(Index, Seed, 1) * 0.4f) / Clumps;
			const float Out = (Index == 0 && bDetailed) ? 0.f : CrownWidth * 0.32f;
			const FVector3f Center(FMath::Cos(Angle) * Out, FMath::Sin(Angle) * Out, TrunkHeight + CrownHeight * (0.35f + 0.25f * Hash2(Index, Seed, 2)));
			if (bDetailed && Index > 0)
			{
				const FVector3f Fork(0.f, 0.f, TrunkHeight * 0.85f);
				Mesh.AddTube(0, Fork, (Center - Fork).GetSafeNormal(), (Center - Fork).Size() * 0.8f, 16.f, 7.f, 4, BarkColor, false);
			}
			const float Radius = CrownWidth * (0.3f + 0.08f * Hash2(Index, Seed, 3));
			Mesh.AddBlob(0, Center, FVector3f(Radius, Radius, Radius * CrownHeight / CrownWidth * 1.1f), Detail, 0.22f, Seed + Index, LeafColors(Dark, Light, Seed + Index));
		}
		if (!bDetailed)
		{
			Mesh.AddBlob(0, FVector3f(0.f, 0.f, TrunkHeight + CrownHeight * 0.5f), FVector3f(CrownWidth * 0.5f, CrownWidth * 0.5f, CrownHeight * 0.5f), 1, 0.15f, Seed,
				LeafColors(Dark, Light, Seed));
		}
	}

	/** A coconut palm: a leaning, curving trunk with a crown of drooping fronds and a few coconuts. */
	void BuildPalm(FIronveilMeshBuilder& Mesh, bool bDetailed)
	{
		constexpr float Height = 900.f;
		const int32 Segments = bDetailed ? 8 : 4;
		auto TrunkAt = [](float T) { return FVector3f(120.f * T * T, 0.f, Height * T); };
		const FLinearColor TrunkColor(0.16f, 0.12f, 0.08f);
		for (int32 Segment = 0; Segment < Segments; ++Segment)
		{
			const FVector3f A = TrunkAt(static_cast<float>(Segment) / Segments);
			const FVector3f B = TrunkAt(static_cast<float>(Segment + 1) / Segments);
			const float RA = FMath::Lerp(22.f, 14.f, static_cast<float>(Segment) / Segments);
			const float RB = FMath::Lerp(22.f, 14.f, static_cast<float>(Segment + 1) / Segments);
			Mesh.AddTube(0, A, (B - A).GetSafeNormal(), (B - A).Size(), RA, RB, bDetailed ? 6 : 4, Shade(TrunkColor, 0.85f + 0.15f * (Segment % 2)), false);
		}
		const FVector3f Crown = TrunkAt(1.f);
		const int32 Fronds = bDetailed ? 11 : 6;
		const int32 Steps = bDetailed ? 7 : 3;
		const FLinearColor FrondColor(0.08f, 0.17f, 0.03f);
		const FLinearColor TipColor(0.17f, 0.2f, 0.05f);
		for (int32 Frond = 0; Frond < Fronds; ++Frond)
		{
			const float Yaw = 2.f * PI * (Frond + 0.3f * Hash2(Frond, 5, 7)) / Fronds;
			const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			const FVector3f Across(-Out.Y, Out.X, 0.f);
			const float Length = 380.f + 80.f * Hash2(Frond, 5, 8);
			const float Lift = 0.55f - 0.5f * Hash2(Frond, 5, 9);
			int32 PrevLeft = INDEX_NONE;
			int32 PrevRight = INDEX_NONE;
			int32 PrevMiddle = INDEX_NONE;
			for (int32 Step = 0; Step <= Steps; ++Step)
			{
				const float T = static_cast<float>(Step) / Steps;
				// Up and out, then arching down toward the tip.
				const FVector3f Rib = Crown + Out * Length * T + FVector3f(0.f, 0.f, Length * (Lift * T - 0.9f * T * T));
				const float HalfWidth = 65.f * FMath::Sin(PI * FMath::Min(T * 1.1f, 1.f)) + 4.f;
				const FLinearColor Color = Mix(FrondColor, TipColor, T);
				// The leaflets droop either side of the rib, so the frond is a shallow V.
				const FVector3f Droop(0.f, 0.f, -HalfWidth * 0.45f);
				const int32 Middle = Mesh.AddVertex(Rib, FVector3f::UpVector, Color);
				const int32 Left = Mesh.AddVertex(Rib - Across * HalfWidth + Droop, (FVector3f::UpVector - Across * 0.4f).GetSafeNormal(), Color);
				const int32 Right = Mesh.AddVertex(Rib + Across * HalfWidth + Droop, (FVector3f::UpVector + Across * 0.4f).GetSafeNormal(), Color);
				if (Step > 0)
				{
					Mesh.AddQuad(0, PrevMiddle, PrevLeft, Left, Middle, FVector3f::UpVector);
					Mesh.AddQuad(0, PrevMiddle, Middle, Right, PrevRight, FVector3f::UpVector);
				}
				PrevLeft = Left;
				PrevRight = Right;
				PrevMiddle = Middle;
			}
		}
		if (bDetailed)
		{
			for (int32 Nut = 0; Nut < 4; ++Nut)
			{
				const float Yaw = Nut * PI * 0.5f + 0.4f;
				const FVector3f Center = Crown + FVector3f(FMath::Cos(Yaw) * 22.f, FMath::Sin(Yaw) * 22.f, -28.f);
				Mesh.AddBlob(0, Center, FVector3f(13.f), 1, 0.05f, Nut, [](const FVector3f&) { return FLinearColor(0.12f, 0.12f, 0.03f); });
			}
		}
	}

	/** A banana plant: a short pseudo-stem and broad, arching leaves. */
	void BuildBanana(FIronveilMeshBuilder& Mesh, bool bDetailed)
	{
		Mesh.AddTube(0, FVector3f::ZeroVector, FVector3f::UpVector, 140.f, 12.f, 9.f, bDetailed ? 6 : 4, FLinearColor(0.1f, 0.13f, 0.04f), false);
		const int32 Leaves = bDetailed ? 7 : 4;
		const int32 Steps = bDetailed ? 5 : 2;
		for (int32 Leaf = 0; Leaf < Leaves; ++Leaf)
		{
			const float Yaw = 2.f * PI * Leaf / Leaves + 0.5f * Hash2(Leaf, 3, 3);
			const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			const FVector3f Across(-Out.Y, Out.X, 0.f);
			const FVector3f Root(0.f, 0.f, 130.f + 15.f * Leaf);
			int32 PrevA = INDEX_NONE;
			int32 PrevB = INDEX_NONE;
			for (int32 Step = 0; Step <= Steps; ++Step)
			{
				const float T = static_cast<float>(Step) / Steps;
				const FVector3f Rib = Root + Out * 170.f * T + FVector3f(0.f, 0.f, 120.f * T - 150.f * T * T);
				const float HalfWidth = 30.f * FMath::Sin(PI * FMath::Clamp(T * 0.95f + 0.05f, 0.f, 1.f));
				const FLinearColor Color = Mix(FLinearColor(0.07f, 0.2f, 0.02f), FLinearColor(0.16f, 0.3f, 0.05f), T);
				const int32 A = Mesh.AddVertex(Rib - Across * HalfWidth, FVector3f::UpVector, Color);
				const int32 B = Mesh.AddVertex(Rib + Across * HalfWidth, FVector3f::UpVector, Color);
				if (Step > 0)
				{
					Mesh.AddQuad(0, PrevA, A, B, PrevB, FVector3f::UpVector);
				}
				PrevA = A;
				PrevB = B;
			}
		}
	}

	/** A bamboo clump: tall, thin culms leaning out, feathery leaf sprays up high. */
	void BuildBamboo(FIronveilMeshBuilder& Mesh, bool bDetailed)
	{
		const int32 Culms = bDetailed ? 14 : 7;
		for (int32 Culm = 0; Culm < Culms; ++Culm)
		{
			const float Yaw = 2.f * PI * Culm / Culms + Hash2(Culm, 9, 1);
			const float Spread = 35.f * Hash2(Culm, 9, 2);
			const FVector3f Base(FMath::Cos(Yaw) * Spread, FMath::Sin(Yaw) * Spread, 0.f);
			const FVector3f Axis = FVector3f(FMath::Cos(Yaw) * 0.12f, FMath::Sin(Yaw) * 0.12f, 1.f).GetSafeNormal();
			const float Height = 850.f + 250.f * Hash2(Culm, 9, 3);
			Mesh.AddTube(0, Base, Axis, Height, 5.f, 3.f, bDetailed ? 5 : 3, FLinearColor(0.2f, 0.22f, 0.06f), false);
			const int32 Sprays = bDetailed ? 4 : 1;
			for (int32 Spray = 0; Spray < Sprays; ++Spray)
			{
				const float T = 0.55f + 0.4f * (Spray + 0.5f) / Sprays;
				const FVector3f Center = Base + Axis * Height * T + FVector3f(FMath::Cos(Yaw + Spray), FMath::Sin(Yaw + Spray), 0.f) * 60.f;
				Mesh.AddBlob(0, Center, FVector3f(110.f, 110.f, 55.f), 1, 0.3f, Culm * 7 + Spray,
					LeafColors(FLinearColor(0.07f, 0.13f, 0.025f), FLinearColor(0.15f, 0.25f, 0.05f), Culm + Spray));
			}
		}
	}

	/** A mangrove: a short trunk standing on arching prop roots in the mud, under a low, wide crown. */
	void BuildMangrove(FIronveilMeshBuilder& Mesh, bool bDetailed)
	{
		const FLinearColor RootColor(0.08f, 0.065f, 0.045f);
		Mesh.AddTube(0, FVector3f(0.f, 0.f, 90.f), FVector3f::UpVector, 260.f, 20.f, 13.f, bDetailed ? 6 : 4, RootColor, false);
		const int32 Roots = bDetailed ? 8 : 4;
		for (int32 Root = 0; Root < Roots; ++Root)
		{
			const float Yaw = 2.f * PI * Root / Roots + 0.3f * Hash2(Root, 4, 1);
			const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			const FVector3f Top = FVector3f(0.f, 0.f, 120.f + 40.f * Hash2(Root, 4, 2));
			const FVector3f Knee = Out * 90.f + FVector3f(0.f, 0.f, 110.f);
			const FVector3f Foot = Out * (150.f + 30.f * Hash2(Root, 4, 3)) - FVector3f(0.f, 0.f, 20.f);
			Mesh.AddTube(0, Top, (Knee - Top).GetSafeNormal(), (Knee - Top).Size(), 7.f, 6.f, 4, RootColor, false);
			Mesh.AddTube(0, Knee, (Foot - Knee).GetSafeNormal(), (Foot - Knee).Size(), 6.f, 5.f, 4, RootColor, false);
		}
		const int32 Clumps = bDetailed ? 4 : 2;
		for (int32 Clump = 0; Clump < Clumps; ++Clump)
		{
			const float Yaw = 2.f * PI * Clump / Clumps;
			const FVector3f Center(FMath::Cos(Yaw) * 120.f, FMath::Sin(Yaw) * 120.f, 400.f + 40.f * Clump);
			Mesh.AddBlob(0, Center, FVector3f(210.f, 210.f, 120.f), bDetailed ? 2 : 1, 0.25f, Clump + 40,
				LeafColors(FLinearColor(0.025f, 0.06f, 0.02f), FLinearColor(0.07f, 0.14f, 0.04f), Clump));
		}
	}

	/** A 10 m row of clipped tea bushes, about 1 m high: a crouching player hides behind it, a standing one does not. */
	void BuildTeaRow(FIronveilMeshBuilder& Mesh, bool bDetailed)
	{
		const FLinearColor Dark(0.03f, 0.08f, 0.015f);
		const FLinearColor Light(0.1f, 0.24f, 0.03f);
		if (!bDetailed)
		{
			Mesh.AddBlob(0, FVector3f(0.f, 0.f, 50.f), FVector3f(500.f, 60.f, 48.f), 1, 0.1f, 3, LeafColors(Dark, Light, 3));
			return;
		}
		for (int32 Bush = 0; Bush < 9; ++Bush)
		{
			const float X = -440.f + Bush * 110.f;
			Mesh.AddBlob(0, FVector3f(X, 0.f, 52.f), FVector3f(72.f, 62.f, 50.f), 1, 0.25f, Bush, LeafColors(Dark, Light, Bush));
		}
	}

	/**
	 * A beached ship's hull, 120 m long (bow toward +X), 20 m wide and 16 m to the deck, keel on Z = 0. Open: a 20 m
	 * section of the port side is cut away down to the bottom, with bulkheads either side, a floor inside and a deck
	 * above, so the inside can be fought through.
	 */
	void BuildHull(FIronveilMeshBuilder& Mesh, bool bOpen)
	{
		constexpr int32 Stations = 24;
		constexpr float Length = 12000.f;
		constexpr float Beam = 2000.f;
		constexpr float Depth = 1600.f;
		constexpr int32 OpenFrom = 10;
		constexpr int32 OpenTo = 14;
		// The section's shape from the keel up the side, as (out, up) fractions of the half-beam and depth.
		const FVector2f Profile[] = { { 0.f, 0.f }, { 0.55f, 0.f }, { 0.85f, 0.05f }, { 0.97f, 0.18f }, { 1.f, 0.4f }, { 1.f, 1.f } };
		constexpr int32 ProfilePoints = UE_ARRAY_COUNT(Profile);
		auto HalfBeam = [&](float U)
		{
			if (U < 0.08f)
			{
				return Beam * 0.5f * (0.78f + 0.22f * U / 0.08f);
			}
			if (U > 0.7f)
			{
				const float T = (U - 0.7f) / 0.3f;
				return Beam * 0.5f * FMath::Sqrt(FMath::Max(1.f - T * T, 0.f)) + 10.f;
			}
			return Beam * 0.5f;
		};
		auto KeelHeight = [&](float U)
		{
			return U > 0.82f ? Depth * 0.45f * FMath::Square((U - 0.82f) / 0.18f) : 0.f;
		};
		auto Point = [&](int32 Station, int32 Index, float Side)
		{
			const float U = static_cast<float>(Station) / Stations;
			const float X = -Length * 0.5f + Length * U;
			const float Keel = KeelHeight(U);
			return FVector3f(X, Side * Profile[Index].X * HalfBeam(U), Keel + Profile[Index].Y * (Depth - Keel));
		};
		const FLinearColor White = FLinearColor::White;
		for (const float Side : { -1.f, 1.f })
		{
			for (int32 Station = 0; Station < Stations; ++Station)
			{
				const bool bCut = bOpen && Side > 0.f && Station >= OpenFrom && Station < OpenTo;
				for (int32 Index = 0; Index + 1 < ProfilePoints; ++Index)
				{
					if (bCut && Index >= 1)
					{
						continue;
					}
					const FVector3f A = Point(Station, Index, Side);
					const FVector3f B = Point(Station + 1, Index, Side);
					const FVector3f C = Point(Station + 1, Index + 1, Side);
					const FVector3f D = Point(Station, Index + 1, Side);
					FVector3f Out = FVector3f(0.f, Side, 0.f) * (Profile[Index].X + Profile[Index + 1].X) - FVector3f(0.f, 0.f, 1.f) * (Index < 2 ? 1.f : 0.f);
					Out = Out.GetSafeNormal(UE_SMALL_NUMBER, FVector3f(0.f, Side, 0.f));
					const int32 VA = Mesh.AddVertex(A, Out, White);
					const int32 VB = Mesh.AddVertex(B, Out, White);
					const int32 VC = Mesh.AddVertex(C, Out, White);
					const int32 VD = Mesh.AddVertex(D, Out, White);
					Mesh.AddQuad(0, VA, VB, VC, VD, Out);
					// The inside of the plating, seen from within the hull.
					const int32 IA = Mesh.AddVertex(A, -Out, White);
					const int32 IB = Mesh.AddVertex(B, -Out, White);
					const int32 IC = Mesh.AddVertex(C, -Out, White);
					const int32 ID = Mesh.AddVertex(D, -Out, White);
					Mesh.AddQuad(0, IA, IB, IC, ID, -Out);
				}
			}
		}
		// Deck over the top and the stern's transom.
		for (int32 Station = 0; Station < Stations; ++Station)
		{
			const FVector3f A = Point(Station, ProfilePoints - 1, -1.f);
			const FVector3f B = Point(Station + 1, ProfilePoints - 1, -1.f);
			const FVector3f C = Point(Station + 1, ProfilePoints - 1, 1.f);
			const FVector3f D = Point(Station, ProfilePoints - 1, 1.f);
			for (const float Facing : { 1.f, -1.f })
			{
				const FVector3f Normal(0.f, 0.f, Facing);
				Mesh.AddQuad(0, Mesh.AddVertex(A, Normal, White), Mesh.AddVertex(B, Normal, White), Mesh.AddVertex(C, Normal, White), Mesh.AddVertex(D, Normal, White), Normal);
			}
		}
		auto Bulkhead = [&](int32 Station, bool bBothSides)
		{
			for (int32 Index = 0; Index + 1 < ProfilePoints; ++Index)
			{
				const FVector3f A = Point(Station, Index, -1.f);
				const FVector3f B = Point(Station, Index + 1, -1.f);
				const FVector3f C = Point(Station, Index + 1, 1.f);
				const FVector3f D = Point(Station, Index, 1.f);
				for (const float Facing : { 1.f, -1.f })
				{
					if (!bBothSides && Facing > 0.f)
					{
						continue;
					}
					const FVector3f Normal(Facing, 0.f, 0.f);
					Mesh.AddQuad(0, Mesh.AddVertex(A, Normal, White), Mesh.AddVertex(B, Normal, White), Mesh.AddVertex(C, Normal, White), Mesh.AddVertex(D, Normal, White), Normal);
				}
			}
		};
		Bulkhead(0, false);
		if (bOpen)
		{
			Bulkhead(OpenFrom, true);
			Bulkhead(OpenTo, true);
			// Inside the cut-open section: a floor over the curved bottom, and a deck halfway up along the far (starboard)
			// side, open over the near side so it can be climbed to (stairs are placed with the hull).
			const float X0 = -Length * 0.5f + Length * OpenFrom / Stations;
			const float X1 = -Length * 0.5f + Length * OpenTo / Stations;
			const float Half = Beam * 0.5f - 30.f;
			auto Floor = [&](float Top, float Y0, float Y1)
			{
				Mesh.AddBox(0, FVector3f((X0 + X1) * 0.5f, (Y0 + Y1) * 0.5f, Top - 15.f), FVector3f((X1 - X0) * 0.5f, (Y1 - Y0) * 0.5f, 15.f), FQuat4f::Identity, White);
			};
			Floor(60.f, -Half * 0.85f, Half * 0.85f);
			Floor(Depth * 0.5f, -Half, Half * 0.2f);
		}
	}
}

UTexture2D* IronveilMapArt::SaveTexture(const FString& Name, int32 Size, const TArray<FLinearColor>& Pixels, bool bSRGB, bool bNormalMap, bool bWrap)
{
	UPackage* Package = IronveilEditorAssets::MakeFreshPackage(ArtRoot / Name, FPackageName::GetAssetPackageExtension());
	if (!Package || Pixels.Num() != Size * Size)
	{
		return nullptr;
	}
	TArray<FColor> Bytes;
	Bytes.SetNumUninitialized(Pixels.Num());
	for (int32 Index = 0; Index < Pixels.Num(); ++Index)
	{
		Bytes[Index] = Pixels[Index].ToFColor(bSRGB);
	}
	UTexture2D* Texture = NewObject<UTexture2D>(Package, *Name, RF_Public | RF_Standalone);
	Texture->PreEditChange(nullptr);
	Texture->Source.Init(Size, Size, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Bytes.GetData()));
	Texture->SRGB = bSRGB;
	Texture->CompressionSettings = bNormalMap ? TC_Normalmap : TC_Default;
	Texture->LODGroup = bNormalMap ? TEXTUREGROUP_WorldNormalMap : TEXTUREGROUP_World;
	Texture->AddressX = bWrap ? TA_Wrap : TA_Clamp;
	Texture->AddressY = bWrap ? TA_Wrap : TA_Clamp;
	Texture->PostEditChange();
	return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
}

bool IronveilMapArt::Build(UTexture2D* WaterMask, float MapWorldSize, const FVector2D& MapWorldMin, FLibrary& Out)
{
	constexpr int32 Size = 512;
	UTexture2D* Grass = SaveTexture(TEXT("T_BD_Grass"), Size, Draw(Size, GrassPixel), true, false, true);
	UTexture2D* Dirt = SaveTexture(TEXT("T_BD_Dirt"), Size, Draw(Size, DirtPixel), true, false, true);
	UTexture2D* Sand = SaveTexture(TEXT("T_BD_Sand"), Size, Draw(Size, SandPixel), true, false, true);
	UTexture2D* Mud = SaveTexture(TEXT("T_BD_Mud"), Size, Draw(Size, MudPixel), true, false, true);
	UTexture2D* Field = SaveTexture(TEXT("T_BD_Paddy"), Size, Draw(Size, FieldPixel), true, false, true);
	UTexture2D* Brick = SaveTexture(TEXT("T_BD_Brick"), Size, Draw(Size, BrickPixel), true, false, true);
	UTexture2D* Plaster = SaveTexture(TEXT("T_BD_Plaster"), Size, Draw(Size, PlasterPixel), true, false, true);
	UTexture2D* Concrete = SaveTexture(TEXT("T_BD_Concrete"), Size, Draw(Size, ConcretePixel), true, false, true);
	UTexture2D* Tin = SaveTexture(TEXT("T_BD_Tin"), Size, Draw(Size, TinPixel), true, false, true);
	UTexture2D* Rust = SaveTexture(TEXT("T_BD_Rust"), Size, Draw(Size, RustPixel), true, false, true);
	UTexture2D* Wood = SaveTexture(TEXT("T_BD_Wood"), Size, Draw(Size, WoodPixel), true, false, true);
	UTexture2D* Asphalt = SaveTexture(TEXT("T_BD_Asphalt"), Size, Draw(Size, AsphaltPixel), true, false, true);
	UTexture2D* Container = SaveTexture(TEXT("T_BD_Container"), Size, Draw(Size, ContainerPixel), true, false, true);
	UTexture2D* Macro = SaveTexture(TEXT("T_BD_Macro"), 256, Draw(256, MacroPixel), false, false, true);
	UTexture2D* WaterNormals = SaveTexture(TEXT("T_BD_WaterNormal"), 256, DrawWaterNormals(256), false, true, true);
	const bool bTextures = Grass && Dirt && Sand && Mud && Field && Brick && Plaster && Concrete && Tin && Rust && Wood && Asphalt && Container && Macro && WaterNormals;
	if (!bTextures || !WaterMask)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Bengal Delta art: a texture could not be made."));
		return false;
	}

	UMaterial* Surface = MakeSurfaceMaterial(Plaster, Macro);
	Out.Terrain = MakeTerrainMaterial(Grass, Dirt, Sand, Mud, Field, Macro);
	Out.Foliage = MakeFoliageMaterial(Macro);
	Out.Water = MakeWaterMaterial(WaterNormals, WaterMask, MapWorldSize, MapWorldMin);
	if (!Surface || !Out.Terrain || !Out.Foliage || !Out.Water)
	{
		return false;
	}

	const FSurfaceLook Looks[] = {
		{ EMapSurface::BrickRed, TEXT("BrickRed"), Brick, FLinearColor::White, 100.f, 0.88f, 0.f },
		{ EMapSurface::BrickOld, TEXT("BrickOld"), Brick, FLinearColor(0.72f, 0.62f, 0.58f), 100.f, 0.92f, 0.f },
		{ EMapSurface::PlasterOchre, TEXT("PlasterOchre"), Plaster, FLinearColor(0.78f, 0.5f, 0.17f), 200.f, 0.9f, 0.f },
		{ EMapSurface::PlasterPink, TEXT("PlasterPink"), Plaster, FLinearColor(0.8f, 0.45f, 0.45f), 200.f, 0.9f, 0.f },
		{ EMapSurface::PlasterBlue, TEXT("PlasterBlue"), Plaster, FLinearColor(0.35f, 0.55f, 0.75f), 200.f, 0.9f, 0.f },
		{ EMapSurface::PlasterMint, TEXT("PlasterMint"), Plaster, FLinearColor(0.45f, 0.72f, 0.52f), 200.f, 0.9f, 0.f },
		{ EMapSurface::PlasterCream, TEXT("PlasterCream"), Plaster, FLinearColor(0.9f, 0.8f, 0.6f), 200.f, 0.9f, 0.f },
		{ EMapSurface::PlasterWhite, TEXT("PlasterWhite"), Plaster, FLinearColor(0.88f, 0.88f, 0.85f), 200.f, 0.9f, 0.f },
		{ EMapSurface::PlasterTerracotta, TEXT("PlasterTerracotta"), Plaster, FLinearColor(0.7f, 0.32f, 0.18f), 200.f, 0.9f, 0.f },
		{ EMapSurface::Concrete, TEXT("Concrete"), Concrete, FLinearColor(0.95f, 0.95f, 0.93f), 200.f, 0.9f, 0.f },
		{ EMapSurface::ConcreteDark, TEXT("ConcreteDark"), Concrete, FLinearColor(0.55f, 0.55f, 0.55f), 200.f, 0.9f, 0.f },
		{ EMapSurface::TinBlue, TEXT("TinBlue"), Tin, FLinearColor(0.2f, 0.38f, 0.6f), 100.f, 0.5f, 0.45f },
		{ EMapSurface::TinRed, TEXT("TinRed"), Tin, FLinearColor(0.6f, 0.16f, 0.12f), 100.f, 0.5f, 0.45f },
		{ EMapSurface::TinGreen, TEXT("TinGreen"), Tin, FLinearColor(0.2f, 0.45f, 0.26f), 100.f, 0.5f, 0.45f },
		{ EMapSurface::TinRust, TEXT("TinRust"), Tin, FLinearColor(0.55f, 0.32f, 0.2f), 100.f, 0.6f, 0.3f },
		{ EMapSurface::TinGrey, TEXT("TinGrey"), Tin, FLinearColor(0.62f, 0.64f, 0.65f), 100.f, 0.45f, 0.55f },
		{ EMapSurface::Rust, TEXT("Rust"), Rust, FLinearColor::White, 400.f, 0.75f, 0.3f },
		{ EMapSurface::RustDark, TEXT("RustDark"), Rust, FLinearColor(0.6f, 0.58f, 0.56f), 400.f, 0.8f, 0.3f },
		{ EMapSurface::Wood, TEXT("Wood"), Wood, FLinearColor::White, 100.f, 0.82f, 0.f },
		{ EMapSurface::WoodDark, TEXT("WoodDark"), Wood, FLinearColor(0.55f, 0.48f, 0.42f), 100.f, 0.85f, 0.f },
		{ EMapSurface::Bamboo, TEXT("Bamboo"), Wood, FLinearColor(1.3f, 1.15f, 0.6f), 100.f, 0.7f, 0.f },
		{ EMapSurface::ContainerRed, TEXT("ContainerRed"), Container, FLinearColor(0.55f, 0.1f, 0.07f), 200.f, 0.6f, 0.3f },
		{ EMapSurface::ContainerBlue, TEXT("ContainerBlue"), Container, FLinearColor(0.07f, 0.2f, 0.45f), 200.f, 0.6f, 0.3f },
		{ EMapSurface::ContainerGreen, TEXT("ContainerGreen"), Container, FLinearColor(0.1f, 0.33f, 0.16f), 200.f, 0.6f, 0.3f },
		{ EMapSurface::ContainerOrange, TEXT("ContainerOrange"), Container, FLinearColor(0.8f, 0.35f, 0.06f), 200.f, 0.6f, 0.3f },
		{ EMapSurface::ContainerGrey, TEXT("ContainerGrey"), Container, FLinearColor(0.45f, 0.47f, 0.5f), 200.f, 0.6f, 0.3f },
		{ EMapSurface::Window, TEXT("Window"), Concrete, FLinearColor(0.03f, 0.045f, 0.06f), 200.f, 0.12f, 0.6f },
		{ EMapSurface::Metal, TEXT("Metal"), Concrete, FLinearColor(0.35f, 0.37f, 0.4f), 200.f, 0.4f, 0.8f },
		{ EMapSurface::CraneYellow, TEXT("CraneYellow"), Concrete, FLinearColor(0.85f, 0.6f, 0.08f), 200.f, 0.5f, 0.4f },
		{ EMapSurface::Sandbag, TEXT("Sandbag"), Plaster, FLinearColor(0.5f, 0.42f, 0.27f), 60.f, 1.f, 0.f },
		{ EMapSurface::Earth, TEXT("Earth"), Dirt, FLinearColor::White, 400.f, 0.95f, 0.f },
		{ EMapSurface::Asphalt, TEXT("Asphalt"), Asphalt, FLinearColor::White, 400.f, 0.85f, 0.f },
		{ EMapSurface::CanvasRed, TEXT("CanvasRed"), Plaster, FLinearColor(0.7f, 0.12f, 0.1f), 100.f, 0.9f, 0.f },
		{ EMapSurface::CanvasBlue, TEXT("CanvasBlue"), Plaster, FLinearColor(0.08f, 0.25f, 0.6f), 100.f, 0.9f, 0.f },
		{ EMapSurface::CanvasYellow, TEXT("CanvasYellow"), Plaster, FLinearColor(0.85f, 0.65f, 0.1f), 100.f, 0.9f, 0.f },
		{ EMapSurface::PaintWhite, TEXT("PaintWhite"), Concrete, FLinearColor(1.2f, 1.2f, 1.2f), 200.f, 0.6f, 0.f },
		{ EMapSurface::PaintBlack, TEXT("PaintBlack"), Concrete, FLinearColor(0.05f, 0.05f, 0.05f), 200.f, 0.5f, 0.f },
	};
	static_assert(UE_ARRAY_COUNT(Looks) == static_cast<int32>(EMapSurface::Count), "Every surface needs a look.");
	for (const FSurfaceLook& Look : Looks)
	{
		UMaterialInterface* Instance = MakeSurfaceInstance(Surface, Look);
		if (!Instance)
		{
			return false;
		}
		Out.Surfaces[static_cast<int32>(Look.Look)] = Instance;
	}
	Out.Road = Out.Surface(EMapSurface::Asphalt);
	Out.DirtRoad = Out.Surface(EMapSurface::Earth);

	// Building parts: a unit cube and an upright cylinder, centred, placed scaled as instances.
	UMaterialInterface* Plain = Out.Surface(EMapSurface::Concrete);
	{
		FIronveilMeshBuilder Cube;
		Cube.AddBox(0, FVector3f::ZeroVector, FVector3f(50.f), FQuat4f::Identity, FLinearColor::White);
		FIronveilMeshCollisionShapes Shapes;
		Shapes.Boxes.Add(FBox3f(FVector3f(-50.f), FVector3f(50.f)));
		Out.Meshes[static_cast<int32>(EMapMesh::Cube)] = SaveMesh(TEXT("SM_BD_Cube"), Cube, nullptr, Plain, EIronveilMeshCollision::Simple, Shapes);
	}
	{
		FIronveilMeshBuilder Cylinder;
		Cylinder.AddTube(0, FVector3f(0.f, 0.f, -50.f), FVector3f::UpVector, 100.f, 50.f, 50.f, 12, FLinearColor::White);
		FIronveilMeshBuilder Low;
		Low.AddTube(0, FVector3f(0.f, 0.f, -50.f), FVector3f::UpVector, 100.f, 50.f, 50.f, 6, FLinearColor::White);
		Out.Meshes[static_cast<int32>(EMapMesh::Cylinder)] = SaveMesh(TEXT("SM_BD_Cylinder"), Cylinder, &Low, Plain, EIronveilMeshCollision::Exact, {}, 0.05f);
	}
	{
		// A brick-kiln chimney: 30 m, 3 m across at the foot, 1.8 m at the top, with a lip.
		FIronveilMeshBuilder Chimney;
		Chimney.AddTube(0, FVector3f::ZeroVector, FVector3f::UpVector, 3000.f, 150.f, 90.f, 12, FLinearColor::White);
		Chimney.AddTube(0, FVector3f(0.f, 0.f, 2850.f), FVector3f::UpVector, 150.f, 104.f, 104.f, 12, FLinearColor::White);
		FIronveilMeshBuilder Low;
		Low.AddTube(0, FVector3f::ZeroVector, FVector3f::UpVector, 3000.f, 150.f, 90.f, 6, FLinearColor::White);
		Out.Meshes[static_cast<int32>(EMapMesh::Chimney)] = SaveMesh(TEXT("SM_BD_Chimney"), Chimney, &Low, Out.Surface(EMapSurface::BrickRed), EIronveilMeshCollision::Exact, {}, 0.04f);
	}

	auto SaveFoliage = [&](EMapMesh Kind, const TCHAR* Name, TFunctionRef<void(FIronveilMeshBuilder&, bool)> BuildIt, const FIronveilMeshCollisionShapes& Shapes, float LODSize)
	{
		FIronveilMeshBuilder Detailed;
		BuildIt(Detailed, true);
		FIronveilMeshBuilder Light;
		BuildIt(Light, false);
		const EIronveilMeshCollision Collision = (Shapes.Boxes.Num() + Shapes.Capsules.Num()) > 0 ? EIronveilMeshCollision::Simple : EIronveilMeshCollision::None;
		Out.Meshes[static_cast<int32>(Kind)] = SaveMesh(Name, Detailed, &Light, Out.Foliage, Collision, Shapes, LODSize);
		UE_LOG(LogIronveilContent, Display, TEXT("  %s: %d / %d triangles."), Name, Detailed.NumTriangles(), Light.NumTriangles());
		return Out.Mesh(Kind) != nullptr;
	};
	auto Trunk = [](float Radius, float Height)
	{
		FIronveilMeshCollisionShapes Shapes;
		Shapes.Capsules.Add({ FVector3f(0.f, 0.f, Height * 0.5f), Radius, FMath::Max(Height - Radius * 2.f, 0.f) });
		return Shapes;
	};
	bool bOk = Out.Mesh(EMapMesh::Cube) && Out.Mesh(EMapMesh::Cylinder) && Out.Mesh(EMapMesh::Chimney);
	bOk &= SaveFoliage(EMapMesh::TreeBroad, TEXT("SM_BD_TreeBroad"), [](FIronveilMeshBuilder& Mesh, bool bDetailed) { BuildBroadTree(Mesh, bDetailed, 700.f, 500.f, 420.f, 1); }, Trunk(35.f, 420.f), 0.15f);
	bOk &= SaveFoliage(EMapMesh::TreeRain, TEXT("SM_BD_TreeRain"), [](FIronveilMeshBuilder& Mesh, bool bDetailed) { BuildBroadTree(Mesh, bDetailed, 1300.f, 450.f, 600.f, 2); }, Trunk(45.f, 600.f), 0.2f);
	bOk &= SaveFoliage(EMapMesh::Palm, TEXT("SM_BD_Palm"), [](FIronveilMeshBuilder& Mesh, bool bDetailed) { BuildPalm(Mesh, bDetailed); }, Trunk(20.f, 450.f), 0.12f);
	bOk &= SaveFoliage(EMapMesh::Banana, TEXT("SM_BD_Banana"), [](FIronveilMeshBuilder& Mesh, bool bDetailed) { BuildBanana(Mesh, bDetailed); }, {}, 0.08f);
	bOk &= SaveFoliage(EMapMesh::Bamboo, TEXT("SM_BD_Bamboo"), [](FIronveilMeshBuilder& Mesh, bool bDetailed) { BuildBamboo(Mesh, bDetailed); }, Trunk(60.f, 500.f), 0.12f);
	bOk &= SaveFoliage(EMapMesh::Mangrove, TEXT("SM_BD_Mangrove"), [](FIronveilMeshBuilder& Mesh, bool bDetailed) { BuildMangrove(Mesh, bDetailed); }, Trunk(25.f, 300.f), 0.12f);
	bOk &= SaveFoliage(EMapMesh::Bush, TEXT("SM_BD_Bush"), [](FIronveilMeshBuilder& Mesh, bool bDetailed)
	{
		for (int32 Clump = 0; Clump < (bDetailed ? 3 : 1); ++Clump)
		{
			Mesh.AddBlob(0, FVector3f(Clump * 40.f - 40.f, (Clump % 2) * 30.f, 55.f), FVector3f(80.f, 75.f, 60.f), bDetailed ? 2 : 1, 0.25f, Clump,
				LeafColors(FLinearColor(0.03f, 0.07f, 0.02f), FLinearColor(0.08f, 0.17f, 0.04f), Clump));
		}
	}, {}, 0.05f);
	bOk &= SaveFoliage(EMapMesh::TeaRow, TEXT("SM_BD_TeaRow"), [](FIronveilMeshBuilder& Mesh, bool bDetailed) { BuildTeaRow(Mesh, bDetailed); }, {}, 0.1f);
	{
		FIronveilMeshBuilder Rock;
		Rock.AddBlob(0, FVector3f(0.f, 0.f, 40.f), FVector3f(120.f, 90.f, 80.f), 2, 0.3f, 77, [](const FVector3f& Direction)
		{
			return Mix(FLinearColor(0.1f, 0.095f, 0.085f), FLinearColor(0.22f, 0.21f, 0.19f), Direction.Z * 0.5f + 0.5f);
		});
		FIronveilMeshBuilder Low;
		Low.AddBlob(0, FVector3f(0.f, 0.f, 40.f), FVector3f(120.f, 90.f, 80.f), 1, 0.3f, 77, [](const FVector3f&) { return FLinearColor(0.16f, 0.15f, 0.13f); });
		Out.Meshes[static_cast<int32>(EMapMesh::Rock)] = SaveMesh(TEXT("SM_BD_Rock"), Rock, &Low, Out.Foliage, EIronveilMeshCollision::Exact, {}, 0.05f);
		bOk &= Out.Mesh(EMapMesh::Rock) != nullptr;
	}
	for (const bool bOpen : { false, true })
	{
		FIronveilMeshBuilder Hull;
		BuildHull(Hull, bOpen);
		const EMapMesh Kind = bOpen ? EMapMesh::HullOpen : EMapMesh::Hull;
		Out.Meshes[static_cast<int32>(Kind)] = SaveMesh(bOpen ? TEXT("SM_BD_HullOpen") : TEXT("SM_BD_Hull"), Hull, nullptr, Out.Surface(EMapSurface::Rust), EIronveilMeshCollision::Exact);
		bOk &= Out.Mesh(Kind) != nullptr;
	}
	{
		// A beach umbrella: a pole and an eight-panel canopy in alternating colours.
		FIronveilMeshBuilder Umbrella;
		Umbrella.AddTube(0, FVector3f::ZeroVector, FVector3f::UpVector, 230.f, 3.f, 3.f, 4, FLinearColor(0.6f, 0.6f, 0.6f), false);
		for (int32 Panel = 0; Panel < 8; ++Panel)
		{
			const float A0 = 2.f * PI * Panel / 8.f;
			const float A1 = 2.f * PI * (Panel + 1) / 8.f;
			const FLinearColor Color = (Panel % 2) ? FLinearColor(0.85f, 0.85f, 0.82f) : FLinearColor(0.75f, 0.1f, 0.08f);
			const int32 Top = Umbrella.AddVertex(FVector3f(0.f, 0.f, 250.f), FVector3f::UpVector, Color);
			const int32 Edge0 = Umbrella.AddVertex(FVector3f(FMath::Cos(A0) * 130.f, FMath::Sin(A0) * 130.f, 200.f), FVector3f::UpVector, Color);
			const int32 Edge1 = Umbrella.AddVertex(FVector3f(FMath::Cos(A1) * 130.f, FMath::Sin(A1) * 130.f, 200.f), FVector3f::UpVector, Color);
			Umbrella.AddTriangle(0, Top, Edge0, Edge1, FVector3f::UpVector);
		}
		Out.Meshes[static_cast<int32>(EMapMesh::Umbrella)] = SaveMesh(TEXT("SM_BD_Umbrella"), Umbrella, nullptr, Out.Foliage, EIronveilMeshCollision::None);
		bOk &= Out.Mesh(EMapMesh::Umbrella) != nullptr;
	}
	return bOk;
}
