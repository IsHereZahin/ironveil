#include "IronveilMapMaterialGraph.h"

#include "Drop/IronveilDropView.h"
#include "Engine/Texture2D.h"
#include "IronveilEditorAssets.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAbs.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionCameraPositionWS.h"
#include "Materials/MaterialExpressionCollectionParameter.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionCrossProduct.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionDepthFade.h"
#include "Materials/MaterialExpressionDistance.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionDotProduct.h"
#include "Materials/MaterialExpressionFrac.h"
#include "Materials/MaterialExpressionFresnel.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMax.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionNormalize.h"
#include "Materials/MaterialExpressionObjectPositionWS.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionPanner.h"
#include "Materials/MaterialExpressionPerInstanceRandom.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionPreSkinnedPosition.h"
#include "Materials/MaterialExpressionPreviousFrameSwitch.h"
#include "Materials/MaterialExpressionQualitySwitch.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSine.h"
#include "Materials/MaterialExpressionStaticSwitchParameter.h"
#include "Materials/MaterialExpressionStep.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObject.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionTransform.h"
#include "Materials/MaterialExpressionTwoSidedSign.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"

template <typename T>
T* FIronveilMaterialGraph::New()
{
	// Laid out in columns, so the graph can be read in the editor.
	Cursor += 60;
	return Cast<T>(UMaterialEditingLibrary::CreateMaterialExpression(&Material, T::StaticClass(), -600 - (Cursor / 1200) * 300, Cursor % 1200));
}

template <typename T>
FIronveilMaterialPin FIronveilMaterialGraph::Binary(const FPin& A, const FPin& B)
{
	auto* Node = New<T>();
	Node->A.Connect(A.Output, A.Expression);
	Node->B.Connect(B.Output, B.Expression);
	return { Node };
}

template <typename T>
FIronveilMaterialPin FIronveilMaterialGraph::Unary(const FPin& In)
{
	auto* Node = New<T>();
	Node->Input.Connect(In.Output, In.Expression);
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::Scalar(float Value)
{
	auto* Node = New<UMaterialExpressionConstant>();
	Node->R = Value;
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::Color(const FLinearColor& Value)
{
	auto* Node = New<UMaterialExpressionConstant3Vector>();
	Node->Constant = Value;
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::ScalarParameter(FName Name, float Default)
{
	auto* Node = New<UMaterialExpressionScalarParameter>();
	Node->ParameterName = Name;
	Node->DefaultValue = Default;
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::ColorParameter(FName Name, const FLinearColor& Default)
{
	auto* Node = New<UMaterialExpressionVectorParameter>();
	Node->ParameterName = Name;
	Node->DefaultValue = Default;
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::Texture(UTexture2D* InTexture, const FPin& UV, bool bNormalMap)
{
	auto* Node = New<UMaterialExpressionTextureSample>();
	Node->Texture = InTexture;
	Node->SamplerType = bNormalMap ? SAMPLERTYPE_Normal : (InTexture && !InTexture->SRGB ? SAMPLERTYPE_LinearColor : SAMPLERTYPE_Color);
	Node->Coordinates.Connect(UV.Output, UV.Expression);
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::TextureParameter(FName Name, UTexture2D* Default, const FPin& UV, bool bNormalMap)
{
	auto* Node = New<UMaterialExpressionTextureSampleParameter2D>();
	Node->ParameterName = Name;
	Node->Texture = Default;
	// As Texture: a linear default (a data texture such as a ground mask) needs the linear sampler, or the material fails.
	Node->SamplerType = bNormalMap ? SAMPLERTYPE_Normal : (Default && !Default->SRGB ? SAMPLERTYPE_LinearColor : SAMPLERTYPE_Color);
	Node->Coordinates.Connect(UV.Output, UV.Expression);
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::TexCoord(int32 Index)
{
	auto* Node = New<UMaterialExpressionTextureCoordinate>();
	Node->CoordinateIndex = Index;
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::WorldPosition() { return { New<UMaterialExpressionWorldPosition>() }; }

FIronveilMaterialPin FIronveilMaterialGraph::CameraRelativePosition()
{
	auto* Node = New<UMaterialExpressionWorldPosition>();
	Node->WorldPositionShaderOffset = WPT_CameraRelative;
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::FaceNormal()
{
	return Custom(TEXT("float3 Across = cross(ddx(Ray), ddy(Ray)); return Across / max(length(Across), 1e-8);"), { { TEXT("Ray"), CameraRelativePosition() } }, 3);
}
FIronveilMaterialPin FIronveilMaterialGraph::VertexNormal() { return { New<UMaterialExpressionVertexNormalWS>() }; }
FIronveilMaterialPin FIronveilMaterialGraph::VertexColor() { return { New<UMaterialExpressionVertexColor>() }; }
FIronveilMaterialPin FIronveilMaterialGraph::CameraPosition() { return { New<UMaterialExpressionCameraPositionWS>() }; }
FIronveilMaterialPin FIronveilMaterialGraph::ObjectPosition() { return { New<UMaterialExpressionObjectPositionWS>() }; }
FIronveilMaterialPin FIronveilMaterialGraph::MeshPosition() { return { New<UMaterialExpressionPreSkinnedPosition>() }; }
FIronveilMaterialPin FIronveilMaterialGraph::Time() { return { New<UMaterialExpressionTime>() }; }
FIronveilMaterialPin FIronveilMaterialGraph::PerInstanceRandom() { return { New<UMaterialExpressionPerInstanceRandom>() }; }

FIronveilMaterialPin FIronveilMaterialGraph::LocalToWorldVector(const FPin& Direction)
{
	auto* Node = New<UMaterialExpressionTransform>();
	Node->Input.Connect(Direction.Output, Direction.Expression);
	Node->TransformSourceType = TRANSFORMSOURCE_Local;
	Node->TransformType = TRANSFORM_World;
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::CustomData(FName Name, int32 Index)
{
	auto* Node = New<UMaterialExpressionScalarParameter>();
	Node->ParameterName = Name;
	Node->DefaultValue = 0.f;
	Node->bUseCustomPrimitiveData = true;
	Node->PrimitiveDataIndex = static_cast<uint8>(Index);
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::PreviousFrameSwitch(const FPin& Now, const FPin& Before)
{
	auto* Node = New<UMaterialExpressionPreviousFrameSwitch>();
	Node->CurrentFrame.Connect(Now.Output, Now.Expression);
	Node->PreviousFrame.Connect(Before.Output, Before.Expression);
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::TwoSidedSign() { return { New<UMaterialExpressionTwoSidedSign>() }; }

FIronveilMaterialPin FIronveilMaterialGraph::BothSidesNormal()
{
	// The engine turns the tangent frame round on back faces; pointing the normal back along it undoes that.
	return Mul(Color(FLinearColor(0.f, 0.f, 1.f)), TwoSidedSign());
}

FIronveilMaterialPin FIronveilMaterialGraph::Mask(const FPin& In, bool R, bool G, bool B, bool A)
{
	auto* Node = New<UMaterialExpressionComponentMask>();
	Node->Input.Connect(In.Output, In.Expression);
	Node->R = R;
	Node->G = G;
	Node->B = B;
	Node->A = A;
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::Mul(const FPin& A, const FPin& B) { return Binary<UMaterialExpressionMultiply>(A, B); }
FIronveilMaterialPin FIronveilMaterialGraph::Add(const FPin& A, const FPin& B) { return Binary<UMaterialExpressionAdd>(A, B); }
FIronveilMaterialPin FIronveilMaterialGraph::Sub(const FPin& A, const FPin& B) { return Binary<UMaterialExpressionSubtract>(A, B); }
FIronveilMaterialPin FIronveilMaterialGraph::Div(const FPin& A, const FPin& B) { return Binary<UMaterialExpressionDivide>(A, B); }
FIronveilMaterialPin FIronveilMaterialGraph::Max(const FPin& A, const FPin& B) { return Binary<UMaterialExpressionMax>(A, B); }
FIronveilMaterialPin FIronveilMaterialGraph::Append(const FPin& A, const FPin& B) { return Binary<UMaterialExpressionAppendVector>(A, B); }
FIronveilMaterialPin FIronveilMaterialGraph::Dot(const FPin& A, const FPin& B) { return Binary<UMaterialExpressionDotProduct>(A, B); }
FIronveilMaterialPin FIronveilMaterialGraph::Cross(const FPin& A, const FPin& B) { return Binary<UMaterialExpressionCrossProduct>(A, B); }

FIronveilMaterialPin FIronveilMaterialGraph::Normalize(const FPin& In)
{
	auto* Node = New<UMaterialExpressionNormalize>();
	Node->VectorInput.Connect(In.Output, In.Expression);
	return { Node };
}
FIronveilMaterialPin FIronveilMaterialGraph::Distance(const FPin& A, const FPin& B) { return Binary<UMaterialExpressionDistance>(A, B); }

FIronveilMaterialPin FIronveilMaterialGraph::Lerp(const FPin& A, const FPin& B, const FPin& Alpha)
{
	auto* Node = New<UMaterialExpressionLinearInterpolate>();
	Node->A.Connect(A.Output, A.Expression);
	Node->B.Connect(B.Output, B.Expression);
	Node->Alpha.Connect(Alpha.Output, Alpha.Expression);
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::Step(const FPin& Y, const FPin& X)
{
	auto* Node = New<UMaterialExpressionStep>();
	Node->Y.Connect(Y.Output, Y.Expression);
	Node->X.Connect(X.Output, X.Expression);
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::Abs(const FPin& In) { return Unary<UMaterialExpressionAbs>(In); }
FIronveilMaterialPin FIronveilMaterialGraph::Frac(const FPin& In) { return Unary<UMaterialExpressionFrac>(In); }
FIronveilMaterialPin FIronveilMaterialGraph::Saturate(const FPin& In) { return Unary<UMaterialExpressionSaturate>(In); }
FIronveilMaterialPin FIronveilMaterialGraph::OneMinus(const FPin& In) { return Unary<UMaterialExpressionOneMinus>(In); }

FIronveilMaterialPin FIronveilMaterialGraph::Sin(const FPin& In)
{
	auto* Node = New<UMaterialExpressionSine>();
	Node->Input.Connect(In.Output, In.Expression);
	// The node's input is in periods; one period of 2 pi makes it a plain sine of radians.
	Node->Period = 2.f * PI;
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::Power(const FPin& Base, float Exponent)
{
	auto* Node = New<UMaterialExpressionPower>();
	Node->Base.Connect(Base.Output, Base.Expression);
	Node->ConstExponent = Exponent;
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::Panner(const FPin& Coordinate, float SpeedX, float SpeedY)
{
	auto* Node = New<UMaterialExpressionPanner>();
	Node->Coordinate.Connect(Coordinate.Output, Coordinate.Expression);
	Node->SpeedX = SpeedX;
	Node->SpeedY = SpeedY;
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::Fresnel(float Exponent)
{
	auto* Node = New<UMaterialExpressionFresnel>();
	Node->Exponent = Exponent;
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::DepthFade(const FPin& Opacity, float FadeDistance)
{
	auto* Node = New<UMaterialExpressionDepthFade>();
	Node->InOpacity.Connect(Opacity.Output, Opacity.Expression);
	Node->FadeDistanceDefault = FadeDistance;
	return { Node };
}

namespace
{
	/**
	 * Where a phone's pixel shader has In in full (32 bits); empty for what loses nothing. A Custom expression's inputs are
	 * 16-bit floats there. For a position that is a step of 4 cm from 41 m, 16 cm from 164 m, and no length past 256 cm: the
	 * size of a pixel on the ground, or which way a far tree's card faces, cannot be worked out from it. Metres along a road
	 * have a step of 1 m by its end. (A PC works in 32 bits all the same and shows none of this.)
	 */
	FString FullPrecisionSource(const UMaterialExpression* In)
	{
		if (const auto* const Position = Cast<UMaterialExpressionWorldPosition>(In))
		{
			return Position->WorldPositionShaderOffset == WPT_CameraRelative ? TEXT("float3 {0} = GetTranslatedWorldPosition(Parameters);\n") : FString();
		}
		const auto* const Coordinate = Cast<UMaterialExpressionTextureCoordinate>(In);
		return Coordinate ? FString::Printf(TEXT("float2 {0} = Parameters.TexCoords[%d].xy;\n"), Coordinate->CoordinateIndex) : FString();
	}
}

namespace
{
	/** Every value the plants ask for, nobody followed until the game says who (0): true if one was missing or stood for somebody. */
	bool Fill(UMaterialParameterCollection& Sight)
	{
		const FLinearColor Nobody(0.f, 0.f, 0.f, 0.f);
		const FName Names[] = { IronveilSight::Player, IronveilSight::Way, IronveilSight::WayWas, IronveilSight::Lag, IronveilSight::LagWas };
		bool bChanged = false;
		for (const FName Name : Names)
		{
			FCollectionVectorParameter* Known = Sight.VectorParameters.FindByPredicate([Name](const FCollectionVectorParameter& Each) { return Each.ParameterName == Name; });
			if (Known && Known->DefaultValue == Nobody)
			{
				continue;
			}
			if (!bChanged)
			{
				bChanged = true;
				Sight.PreEditChange(nullptr);
			}
			FCollectionVectorParameter& Value = Known ? *Known : Sight.VectorParameters.AddDefaulted_GetRef();
			Value.ParameterName = Name;
			Value.DefaultValue = Nobody;
		}
		if (bChanged)
		{
			Sight.PostEditChange();
		}
		return bChanged;
	}

	/** The one collection all maps' leaves read: made once and kept, since every map's own materials point at it. */
	UMaterialParameterCollection* FindSight()
	{
		if (auto* const Known = FindObject<UMaterialParameterCollection>(nullptr, IronveilSight::Asset))
		{
			return Known;
		}
		const FString PackageName = FPackageName::ObjectPathToPackageName(FString(IronveilSight::Asset));
		// Asked for before it is there, the loader would leave an empty package of its name behind, and none could be made.
		if (FPackageName::DoesPackageExist(PackageName))
		{
			auto* const Kept = LoadObject<UMaterialParameterCollection>(nullptr, IronveilSight::Asset);
			return !Kept || !Fill(*Kept) || IronveilEditorAssets::SaveAsset(Kept) ? Kept : nullptr;
		}
		UPackage* const Package = IronveilEditorAssets::MakeFreshPackage(PackageName, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		auto* const Sight = NewObject<UMaterialParameterCollection>(Package, *FPackageName::GetShortName(PackageName), RF_Public | RF_Standalone);
		Fill(*Sight);
		return IronveilEditorAssets::SaveAsset(Sight) ? Sight : nullptr;
	}
}

FIronveilMaterialPin FIronveilMaterialGraph::SeenPlayer()
{
	return SightOf(IronveilSight::Player);
}

FIronveilMaterialPin FIronveilMaterialGraph::SightOf(FName Name)
{
	UMaterialParameterCollection* const Sight = FindSight();
	if (!Sight)
	{
		bOk = false;
		return Color(FLinearColor(0.f, 0.f, 0.f, 0.f));
	}
	auto* Value = New<UMaterialExpressionCollectionParameter>();
	Value->Collection = Sight;
	Value->ParameterName = Name;
	Value->ParameterId = Sight->GetParameterId(Name);
	return { Value };
}

FIronveilMaterialPin FIronveilMaterialGraph::ClearOfSight(const FPin& FromCamera)
{
	// Nothing left within two metres of the player, seen at their distance, and all of it from four. Near the eye that is a cone
	// too narrow to see through: a crown it flew into covered three quarters of the picture for most of a second. So nothing
	// within a metre and a half of the way to the player either, and nothing within three metres of the eye, all of it from
	// five: a fifth of a second as the canopy flies.
	return Custom(TEXT(R"(
if (Player.w <= 0.0 || GetShadowReplaceState())
{
	return 1.0;
}
float Ahead = max(dot(Ray, ResolvedView.ViewForward), 1.0);
float2 Off = float2(dot(Ray, ResolvedView.ViewRight), dot(Ray, ResolvedView.ViewUp)) * (Player.z / Ahead) - Player.xy;
float Beside = length(Off);
float Open = min(saturate((Beside - 200.0) / 220.0), saturate((Beside * Ahead / Player.z - 150.0) / 100.0));
float Behind = saturate((Ahead - Player.z + 120.0) / 80.0);
return 1.0 - Player.w * (1.0 - min(saturate((length(Ray) - 300.0) / 200.0), max(Open, Behind)));)"),
		{ { TEXT("Ray"), FromCamera }, { TEXT("Player"), SeenPlayer() } }, 1);
}

FIronveilMaterialPin FIronveilMaterialGraph::Custom(const TCHAR* Code, std::initializer_list<TPair<FName, FPin>> Inputs, int32 Components)
{
	auto* Node = New<UMaterialExpressionCustom>();
	// A new one comes with code of its own ("1").
	Node->Code.Empty();
	const ECustomMaterialOutputType Types[] = { CMOT_Float1, CMOT_Float2, CMOT_Float3, CMOT_Float4 };
	Node->OutputType = Types[FMath::Clamp(Components, 1, 4) - 1];
	Node->Inputs.Reset();
	for (const TPair<FName, FPin>& Input : Inputs)
	{
		FCustomInput& Added = Node->Inputs.AddDefaulted_GetRef();
		Added.InputName = Input.Key;
		Added.Input.Connect(Input.Value.Output, Input.Value.Expression);
		const FString Source = FullPrecisionSource(Input.Value.Expression);
		if (!Source.IsEmpty())
		{
			// The input stays, under another name: it tells the material what its shader must be given.
			Added.InputName = FName(Input.Key.ToString() + TEXT("Half"));
			Node->Code += FString::Format(*Source, { Input.Key.ToString() });
		}
	}
	Node->Code += Code;
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::Custom(const TCHAR* Code, std::initializer_list<TPair<FName, FPin>> Inputs, int32 Components,
	std::initializer_list<TPair<FName, int32>> Extra)
{
	const FPin Pin = Custom(Code, Inputs, Components);
	auto* const Node = CastChecked<UMaterialExpressionCustom>(Pin.Expression);
	const ECustomMaterialOutputType Types[] = { CMOT_Float1, CMOT_Float2, CMOT_Float3, CMOT_Float4 };
	for (const TPair<FName, int32>& Output : Extra)
	{
		FCustomOutput& Added = Node->AdditionalOutputs.AddDefaulted_GetRef();
		Added.OutputName = Output.Key;
		Added.OutputType = Types[FMath::Clamp(Output.Value, 1, 4) - 1];
	}
	Node->RebuildOutputs();
	return Pin;
}

FIronveilMaterialPin FIronveilMaterialGraph::TextureObject(UTexture* InTexture, FName Parameter)
{
	const EMaterialSamplerType Sampler = InTexture && !InTexture->SRGB ? SAMPLERTYPE_LinearColor : SAMPLERTYPE_Color;
	if (Parameter.IsNone())
	{
		auto* Node = New<UMaterialExpressionTextureObject>();
		Node->Texture = InTexture;
		Node->SamplerType = Sampler;
		return { Node };
	}
	auto* Node = New<UMaterialExpressionTextureObjectParameter>();
	Node->ParameterName = Parameter;
	Node->Texture = InTexture;
	Node->SamplerType = Sampler;
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::StaticSwitch(FName Name, const FPin& On, const FPin& Else)
{
	auto* Node = New<UMaterialExpressionStaticSwitchParameter>();
	Node->ParameterName = Name;
	Node->DefaultValue = false;
	Node->A.Connect(On.Output, On.Expression);
	Node->B.Connect(Else.Output, Else.Expression);
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::ByQuality(const FPin& Lowest, const FPin& Else)
{
	auto* Node = New<UMaterialExpressionQualitySwitch>();
	Node->Default.Connect(Else.Output, Else.Expression);
	Node->Inputs[EMaterialQualityLevel::Low].Connect(Lowest.Output, Lowest.Expression);
	return { Node };
}

FIronveilMaterialPin FIronveilMaterialGraph::MacroVariation(UTexture2D* Macro, float Strength)
{
	const FPin UV = Div(Mask(WorldPosition(), true, true), Scalar(6400.f));
	const FPin Value = { Texture(Macro, UV).Expression, 1 };
	return Add(Scalar(1.f - Strength), Mul(Value, Scalar(Strength * 2.f)));
}

FIronveilMaterialPin FIronveilMaterialGraph::DeeperWithDistance(const FPin& Leaf)
{
	// By its red's share against the green: below 1 a green one, gold up to about 2.6, orange 4, the red maples over 10.
	// In two steps, since past some 90 m the haze goes on lifting a crown: there a red with less than two fifths of green in
	// it comes out salmon however dark it is, and a gold comes out cream.
	return Custom(TEXT("float Turned = Leaf.r / max(Leaf.g, 0.002); float Away = length(Ray); float Far = smoothstep(9000.0, 17000.0, Away); ")
		TEXT("float3 Deep = Leaf * lerp(1.0, lerp(float3(0.68, 0.57, 0.3), float3(0.44, 0.38, 0.19), Far), saturate((Turned - 1.0) / 0.8)); ")
		TEXT("float3 Rust = dot(Leaf, float3(0.2126, 0.7152, 0.0722)) * lerp(float3(1.6, 0.58, 0.09), float3(1.12, 0.5, 0.07), Far); ")
		TEXT("Deep = lerp(Deep, Rust, saturate((Turned - 2.4) / 1.4)); ")
		TEXT("return lerp(Leaf, Deep, smoothstep(3500.0, 9000.0, Away));"),
		{ { TEXT("Leaf"), Leaf }, { TEXT("Ray"), CameraRelativePosition() } }, 3);
}

void FIronveilMaterialGraph::SharpenNearLeaves(const FPin& Sheet)
{
	auto* const Sample = CastChecked<UMaterialExpressionTextureSample>(Sheet.Expression);
	const FPin Bias = Custom(TEXT("return lerp(-1.0, -0.25, saturate((length(Ray) - 2000.0) / 4000.0));"), { { TEXT("Ray"), CameraRelativePosition() } }, 1);
	Sample->MipValueMode = TMVM_MipBias;
	Sample->MipValue.Connect(Bias.Output, Bias.Expression);
}

FIronveilMaterialPin FIronveilMaterialGraph::Wind(const FPin& Weight, float Amplitude, float Speed, float Scale)
{
	// Gusts roll across the map: the phase runs with world position, so neighbours sway together but not in step.
	const FPin XY = Mask(WorldPosition(), true, true);
	const FPin Phase = Add(Dot(XY, Append(Scalar(0.0021f * Scale), Scalar(0.0013f * Scale))), Mul(Time(), Scalar(Speed)));
	const FPin Main = Mul(Sin(Phase), Scalar(0.7f));
	const FPin Flutter = Mul(Sin(Add(Mul(Phase, Scalar(2.3f)), Scalar(1.7f))), Scalar(0.3f));
	const FPin Sway = Mul(Add(Main, Flutter), Mul(Weight, Scalar(Amplitude)));
	return Mul(Color(FLinearColor(0.8f, 0.6f, 0.f)), Sway);
}

void FIronveilMaterialGraph::Output(const FPin& Pin, EMaterialProperty Property)
{
	const TArray<FExpressionOutput>& Outputs = Pin.Expression->GetOutputs();
	const FString Name = Outputs.IsValidIndex(Pin.Output) ? Outputs[Pin.Output].OutputName.ToString() : FString();
	bOk &= UMaterialEditingLibrary::ConnectMaterialProperty(Pin.Expression, Name, Property);
}

UMaterial* IronveilMapMaterials::New(const FString& Root, const FString& Name)
{
	UPackage* Package = IronveilEditorAssets::MakeFreshPackage(Root / Name, FPackageName::GetAssetPackageExtension());
	UMaterial* Material = Package ? NewObject<UMaterial>(Package, *Name, RF_Public | RF_Standalone) : nullptr;
	if (Material)
	{
		// World-position maths needs full precision on phones.
		Material->FloatPrecisionMode = EMaterialFloatPrecisionMode::MFPM_Full;
	}
	return Material;
}

void IronveilMapMaterials::UseOnInstances(UMaterial* Material)
{
	Material->SetMaterialUsage(MATUSAGE_InstancedStaticMeshes);
}

UMaterial* IronveilMapMaterials::Finish(UMaterial* Material, const FIronveilMaterialGraph& Graph)
{
	if (!Graph.bOk)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("%s: a material connection failed."), *Material->GetName());
		return nullptr;
	}
	UMaterialEditingLibrary::RecompileMaterial(Material);
	return IronveilEditorAssets::SaveAsset(Material) ? Material : nullptr;
}
