#include "IronveilWeaponEffectsContent.h"

#include "Engine/Texture2D.h"
#include "IronveilEditorAssets.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionDecalLifetimeOpacity.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"

namespace
{
	const FString EffectsRoot = TEXT("/Game/Weapons/Effects");
	constexpr int32 TextureSize = 128;

	/** A small deterministic noise in 0..1, so the drawn textures look the same on every run. */
	float Hash(int32 X, int32 Y)
	{
		uint32 N = static_cast<uint32>(X) * 374761393u + static_cast<uint32>(Y) * 668265263u;
		N = (N ^ (N >> 13)) * 1274126177u;
		return static_cast<float>((N ^ (N >> 16)) & 0xFFFF) / 65535.f;
	}

	/** Value noise smoothed over Cell pixels. */
	float SmoothNoise(float X, float Y, float Cell)
	{
		const float CX = X / Cell;
		const float CY = Y / Cell;
		const int32 IX = FMath::FloorToInt(CX);
		const int32 IY = FMath::FloorToInt(CY);
		const float FX = FMath::SmoothStep(0.f, 1.f, CX - IX);
		const float FY = FMath::SmoothStep(0.f, 1.f, CY - IY);
		const float Top = FMath::Lerp(Hash(IX, IY), Hash(IX + 1, IY), FX);
		const float Bottom = FMath::Lerp(Hash(IX, IY + 1), Hash(IX + 1, IY + 1), FX);
		return FMath::Lerp(Top, Bottom, FY);
	}

	/** A square texture drawn by Pixel(x, y, pixel x, pixel y), with x and y from -1 to 1 across it. */
	UTexture2D* MakeTexture(const FString& Name, TFunctionRef<FLinearColor(float, float, int32, int32)> Pixel)
	{
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(EffectsRoot / Name, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		TArray<FColor> Pixels;
		Pixels.SetNumUninitialized(TextureSize * TextureSize);
		for (int32 Y = 0; Y < TextureSize; ++Y)
		{
			for (int32 X = 0; X < TextureSize; ++X)
			{
				const float U = (X + 0.5f) / TextureSize * 2.f - 1.f;
				const float V = (Y + 0.5f) / TextureSize * 2.f - 1.f;
				Pixels[Y * TextureSize + X] = Pixel(U, V, X, Y).ToFColor(/*bSRGB*/ true);
			}
		}

		UTexture2D* Texture = NewObject<UTexture2D>(Package, *Name, RF_Public | RF_Standalone);
		Texture->PreEditChange(nullptr);
		Texture->Source.Init(TextureSize, TextureSize, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Pixels.GetData()));
		Texture->SRGB = true;
		Texture->CompressionSettings = TC_Default;
		Texture->LODGroup = TEXTUREGROUP_Effects;
		Texture->AddressX = TA_Clamp;
		Texture->AddressY = TA_Clamp;
		Texture->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
	}

	/** Six soft rays round a white-hot core, orange at the tips: the flash seen side-on and head-on. */
	UTexture2D* MakeFlashTexture()
	{
		return MakeTexture(TEXT("T_MuzzleFlash"), [](float U, float V, int32, int32)
		{
			const float Radius = FMath::Sqrt(U * U + V * V);
			const float Angle = FMath::Atan2(V, U);
			const float Rays = FMath::Pow(FMath::Abs(FMath::Cos(Angle * 3.f)), 10.f) * FMath::Exp(-Radius * 3.f) * FMath::Max(1.f - Radius, 0.f);
			const float Core = FMath::Exp(-Radius * Radius * 22.f);
			const float Glow = FMath::Exp(-Radius * Radius * 5.f) * 0.35f;
			const float Strength = FMath::Clamp(Core + Rays * 0.9f + Glow, 0.f, 1.f);
			const FLinearColor Hot(1.f, 0.97f, 0.85f);
			const FLinearColor Edge(1.f, 0.55f, 0.15f);
			FLinearColor Color = FMath::Lerp(Edge, Hot, FMath::Clamp(Core * 1.5f, 0.f, 1.f)) * Strength;
			Color.A = Strength;
			return Color;
		});
	}

	/** A soft round cloud with a broken edge: dust, smoke and blood puffs, tinted by the material. */
	UTexture2D* MakePuffTexture()
	{
		return MakeTexture(TEXT("T_ImpactPuff"), [](float U, float V, int32 X, int32 Y)
		{
			const float Radius = FMath::Sqrt(U * U + V * V);
			const float Noise = SmoothNoise(static_cast<float>(X), static_cast<float>(Y), 14.f) * 0.6f + SmoothNoise(static_cast<float>(X), static_cast<float>(Y), 5.f) * 0.4f;
			const float Edge = FMath::Clamp(1.f - Radius * (0.85f + 0.4f * Noise), 0.f, 1.f);
			const float Alpha = FMath::Pow(Edge, 1.4f) * (0.7f + 0.3f * Noise);
			const float Shade = 0.8f + 0.2f * Noise;
			return FLinearColor(Shade, Shade, Shade, Alpha);
		});
	}

	/**
	 * A ripple on water: a thin bright crest with a darker trough just inside it and broken, uneven edges, white so the
	 * material tints it; seen from above it reads as water pushed up and spreading.
	 */
	UTexture2D* MakeRippleTexture()
	{
		return MakeTexture(TEXT("T_WaterRipple"), [](float U, float V, int32 X, int32 Y)
		{
			const float Radius = FMath::Sqrt(U * U + V * V);
			const float Noise = SmoothNoise(static_cast<float>(X), static_cast<float>(Y), 9.f) * 0.6f + SmoothNoise(static_cast<float>(X), static_cast<float>(Y), 3.f) * 0.4f;
			const float Crest = FMath::Exp(-FMath::Square((Radius - 0.86f) / 0.045f));
			const float Trough = FMath::Exp(-FMath::Square((Radius - 0.74f) / 0.06f)) * 0.35f;
			const float Inner = FMath::Exp(-FMath::Square((Radius - 0.5f) / 0.08f)) * 0.18f;
			const float Alpha = FMath::Clamp((Crest + Trough + Inner) * (0.65f + 0.35f * Noise), 0.f, 1.f) * (Radius < 1.f ? 1.f : 0.f);
			const float Shade = FMath::Clamp(0.75f + 0.25f * Crest, 0.f, 1.f);
			return FLinearColor(Shade, Shade, Shade, Alpha);
		});
	}

	/** A dark hole with a scorched, uneven ring that fades into the surface. */
	UTexture2D* MakeBulletHoleTexture()
	{
		return MakeTexture(TEXT("T_BulletHole"), [](float U, float V, int32 X, int32 Y)
		{
			const float Radius = FMath::Sqrt(U * U + V * V);
			const float Noise = SmoothNoise(static_cast<float>(X), static_cast<float>(Y), 6.f);
			const float Hole = 1.f - FMath::SmoothStep(0.22f, 0.3f, Radius);
			const float Ring = (1.f - FMath::SmoothStep(0.3f, 0.7f + 0.2f * Noise, Radius)) * 0.85f;
			const float Alpha = FMath::Max(Hole, Ring);
			const float Shade = FMath::Lerp(0.07f, 0.005f, Hole);
			return FLinearColor(Shade, Shade * 0.95f, Shade * 0.9f, Alpha);
		});
	}

	UMaterial* NewMaterial(const FString& Name)
	{
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(EffectsRoot / Name, FPackageName::GetAssetPackageExtension());
		return Package ? NewObject<UMaterial>(Package, *Name, RF_Public | RF_Standalone) : nullptr;
	}

	UMaterialExpressionTextureSampleParameter2D* AddTexture(UMaterial& Material, UTexture2D* Texture, int32 X, int32 Y)
	{
		auto* Sample = Cast<UMaterialExpressionTextureSampleParameter2D>(
			UMaterialEditingLibrary::CreateMaterialExpression(&Material, UMaterialExpressionTextureSampleParameter2D::StaticClass(), X, Y));
		Sample->ParameterName = TEXT("Texture");
		Sample->Texture = Texture;
		Sample->SamplerType = SAMPLERTYPE_Color;
		return Sample;
	}

	UMaterialExpressionVectorParameter* AddColor(UMaterial& Material, FName Name, const FLinearColor& Default, int32 X, int32 Y)
	{
		auto* Parameter = Cast<UMaterialExpressionVectorParameter>(
			UMaterialEditingLibrary::CreateMaterialExpression(&Material, UMaterialExpressionVectorParameter::StaticClass(), X, Y));
		Parameter->ParameterName = Name;
		Parameter->DefaultValue = Default;
		return Parameter;
	}

	UMaterialExpressionScalarParameter* AddScalar(UMaterial& Material, FName Name, float Default, int32 X, int32 Y)
	{
		auto* Parameter = Cast<UMaterialExpressionScalarParameter>(
			UMaterialEditingLibrary::CreateMaterialExpression(&Material, UMaterialExpressionScalarParameter::StaticClass(), X, Y));
		Parameter->ParameterName = Name;
		Parameter->DefaultValue = Default;
		return Parameter;
	}

	UMaterialExpression* Multiply(UMaterial& Material, UMaterialExpression* A, const FString& AOutput, UMaterialExpression* B, const FString& BOutput, int32 X, int32 Y, bool& bOk)
	{
		UMaterialExpression* Product = UMaterialEditingLibrary::CreateMaterialExpression(&Material, UMaterialExpressionMultiply::StaticClass(), X, Y);
		bOk &= UMaterialEditingLibrary::ConnectMaterialExpressions(A, AOutput, Product, TEXT("A"));
		bOk &= UMaterialEditingLibrary::ConnectMaterialExpressions(B, BOutput, Product, TEXT("B"));
		return Product;
	}

	bool Finish(UMaterial& Material, bool bConnected)
	{
		if (!bConnected)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s: a material connection failed."), *Material.GetName());
			return false;
		}
		UMaterialEditingLibrary::RecompileMaterial(&Material);
		return IronveilEditorAssets::SaveAsset(&Material);
	}

	/** Additive and unlit: the flash's texture times Color times Intensity, seen from both sides. */
	bool MakeFlashMaterial(UTexture2D* Texture)
	{
		UMaterial* Material = NewMaterial(TEXT("M_MuzzleFlash"));
		if (!Material || !Texture)
		{
			return false;
		}
		Material->BlendMode = BLEND_Additive;
		Material->SetShadingModel(MSM_Unlit);
		Material->TwoSided = true;
		bool bOk = true;
		UMaterialExpression* Sample = AddTexture(*Material, Texture, -700, 0);
		UMaterialExpression* Tinted = Multiply(*Material, Sample, TEXT("RGB"), AddColor(*Material, TEXT("Color"), FLinearColor(1.f, 0.8f, 0.5f), -700, 250), TEXT(""), -400, 0, bOk);
		UMaterialExpression* Bright = Multiply(*Material, Tinted, TEXT(""), AddScalar(*Material, TEXT("Intensity"), 8.f, -400, 250), TEXT(""), -200, 0, bOk);
		bOk &= UMaterialEditingLibrary::ConnectMaterialProperty(Bright, TEXT(""), MP_EmissiveColor);
		return Finish(*Material, bOk);
	}

	/** Translucent and unlit: a puff of Color, its texture's alpha times Opacity (faded out over its life). */
	bool MakePuffMaterial(UTexture2D* Texture, const TCHAR* Name = TEXT("M_ImpactPuff"))
	{
		UMaterial* Material = NewMaterial(Name);
		if (!Material || !Texture)
		{
			return false;
		}
		Material->BlendMode = BLEND_Translucent;
		Material->SetShadingModel(MSM_Unlit);
		Material->TwoSided = true;
		bool bOk = true;
		UMaterialExpression* Sample = AddTexture(*Material, Texture, -700, 0);
		UMaterialExpression* Tinted = Multiply(*Material, Sample, TEXT("RGB"), AddColor(*Material, TEXT("Color"), FLinearColor(0.5f, 0.48f, 0.45f), -700, 250), TEXT(""), -400, 0, bOk);
		UMaterialExpression* Faded = Multiply(*Material, Sample, TEXT("A"), AddScalar(*Material, TEXT("Opacity"), 1.f, -700, 400), TEXT(""), -400, 300, bOk);
		bOk &= UMaterialEditingLibrary::ConnectMaterialProperty(Tinted, TEXT(""), MP_EmissiveColor);
		bOk &= UMaterialEditingLibrary::ConnectMaterialProperty(Faded, TEXT(""), MP_Opacity);
		return Finish(*Material, bOk);
	}

	/** A deferred decal: the hole's colour, its alpha times Opacity, faded out by the decal component at the end of its life. */
	bool MakeBulletHoleMaterial(UTexture2D* Texture)
	{
		UMaterial* Material = NewMaterial(TEXT("M_BulletHole"));
		if (!Material || !Texture)
		{
			return false;
		}
		Material->MaterialDomain = MD_DeferredDecal;
		Material->BlendMode = BLEND_Translucent;
		bool bOk = true;
		UMaterialExpression* Sample = AddTexture(*Material, Texture, -700, 0);
		UMaterialExpression* Opaque = Multiply(*Material, Sample, TEXT("A"), AddScalar(*Material, TEXT("Opacity"), 1.f, -700, 300), TEXT(""), -400, 300, bOk);
		UMaterialExpression* Lifetime = UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionDecalLifetimeOpacity::StaticClass(), -700, 450);
		UMaterialExpression* Faded = Multiply(*Material, Opaque, TEXT(""), Lifetime, TEXT(""), -200, 300, bOk);
		bOk &= UMaterialEditingLibrary::ConnectMaterialProperty(Sample, TEXT("RGB"), MP_BaseColor);
		bOk &= UMaterialEditingLibrary::ConnectMaterialProperty(Faded, TEXT(""), MP_Opacity);
		return Finish(*Material, bOk);
	}

	/** Polished brass for spent cases. */
	bool MakeBrassMaterial()
	{
		UMaterial* Material = NewMaterial(TEXT("M_Brass"));
		if (!Material)
		{
			return false;
		}
		bool bOk = true;
		bOk &= UMaterialEditingLibrary::ConnectMaterialProperty(AddColor(*Material, TEXT("Color"), FLinearColor(0.78f, 0.56f, 0.2f), -400, 0), TEXT(""), MP_BaseColor);
		bOk &= UMaterialEditingLibrary::ConnectMaterialProperty(AddScalar(*Material, TEXT("Metallic"), 1.f, -400, 200), TEXT(""), MP_Metallic);
		bOk &= UMaterialEditingLibrary::ConnectMaterialProperty(AddScalar(*Material, TEXT("Roughness"), 0.3f, -400, 300), TEXT(""), MP_Roughness);
		return Finish(*Material, bOk);
	}
}

bool IronveilWeaponEffectsContent::Build()
{
	bool bOk = true;
	bOk &= MakeFlashMaterial(MakeFlashTexture());
	bOk &= MakePuffMaterial(MakePuffTexture());
	// Water ripples use the puff's material on their ring texture, tinted at run time.
	bOk &= MakePuffMaterial(MakeRippleTexture(), TEXT("M_WaterRipple"));
	bOk &= MakeBulletHoleMaterial(MakeBulletHoleTexture());
	bOk &= MakeBrassMaterial();
	return bOk;
}
