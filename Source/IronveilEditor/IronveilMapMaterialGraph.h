#pragma once

#include "CoreMinimal.h"
#include "SceneTypes.h"

class UMaterial;
class UMaterialExpression;
class UTexture;
class UTexture2D;

/** A material graph pin: an expression and which of its outputs to use. */
struct FIronveilMaterialPin
{
	UMaterialExpression* Expression = nullptr;
	int32 Output = 0;
};

/**
 * Builds a material's graph in code for the generated maps' art (IronveilMapArt, IronveilMapFoliage): constants,
 * parameters, textures, maths and the outputs, laid out in columns so the graph can still be read in the editor.
 */
class FIronveilMaterialGraph
{
public:
	using FPin = FIronveilMaterialPin;

	explicit FIronveilMaterialGraph(UMaterial& InMaterial) : Material(InMaterial) {}

	FPin Scalar(float Value);
	FPin Color(const FLinearColor& Value);
	FPin ScalarParameter(FName Name, float Default);
	FPin ColorParameter(FName Name, const FLinearColor& Default);
	/** A texture's RGB (output 0); its R, G, B, A are outputs 1 to 4. */
	FPin Texture(UTexture2D* Texture, const FPin& UV, bool bNormalMap = false);
	/** A texture parameter (a colour texture, or a normal map with bNormalMap) instances can swap. */
	FPin TextureParameter(FName Name, UTexture2D* Default, const FPin& UV, bool bNormalMap = false);
	FPin TexCoord(int32 Index = 0);
	FPin WorldPosition();
	/** The pixel's position from the camera (cm, plain floats, not large world coordinates), for maths on the view. */
	FPin CameraRelativePosition();
	/**
	 * A surface's own flat normal (pointing to either side), from how its position changes across the screen: a card's
	 * true facing, where its vertex normals are bent for lighting. Pixel shader only.
	 */
	FPin FaceNormal();
	FPin VertexNormal();
	FPin VertexColor();
	FPin CameraPosition();
	/** The object's origin in the world (for an instanced mesh, the instance's), for the vertex shader. */
	FPin ObjectPosition();
	/** The mesh's own vertex position, before its transform, for the vertex shader (customized UVs). */
	FPin MeshPosition();
	/**
	 * A direction in the mesh's own space turned and scaled into the world's (for an instanced mesh, by the instance's
	 * transform), so its length is the mesh's scale along it. For the vertex shader (customized UVs).
	 */
	FPin LocalToWorldVector(const FPin& Direction);
	/**
	 * A value code sets per primitive (UPrimitiveComponent::SetCustomPrimitiveDataFloat at Index), with no draw call or
	 * material instance of its own; 0 where it is never set.
	 */
	FPin CustomData(FName Name, int32 Index);
	/**
	 * Now, and Before where the engine asks how the vertex stood a frame ago (its motion vectors): for a shape that is moved
	 * by custom data, which the engine keeps no earlier values of.
	 */
	FPin PreviousFrameSwitch(const FPin& Now, const FPin& Before);
	/** On in the material instances that turn the static switch Name on, Else in all others, which pay nothing for it. */
	FPin StaticSwitch(FName Name, const FPin& On, const FPin& Else);
	FPin Time();
	/** 0 .. 1, different for every instance of an instanced mesh (0.5 on a single mesh): per-plant variation. */
	FPin PerInstanceRandom();
	/** 1 on a two-sided material's front faces, -1 on its back faces. */
	FPin TwoSidedSign();
	/**
	 * A normal for two-sided leaves and grass: the vertex normal on both faces (instead of turned away on the back), so
	 * a leaf or blade seen from behind is lit like its front rather than black.
	 */
	FPin BothSidesNormal();

	FPin Mask(const FPin& In, bool R, bool G, bool B = false, bool A = false);
	FPin Mul(const FPin& A, const FPin& B);
	FPin Add(const FPin& A, const FPin& B);
	FPin Sub(const FPin& A, const FPin& B);
	FPin Div(const FPin& A, const FPin& B);
	FPin Max(const FPin& A, const FPin& B);
	FPin Append(const FPin& A, const FPin& B);
	FPin Dot(const FPin& A, const FPin& B);
	FPin Cross(const FPin& A, const FPin& B);
	FPin Normalize(const FPin& In);
	FPin Distance(const FPin& A, const FPin& B);
	FPin Lerp(const FPin& A, const FPin& B, const FPin& Alpha);
	/** 1 where X >= Y, else 0. */
	FPin Step(const FPin& Y, const FPin& X);
	FPin Abs(const FPin& In);
	FPin Frac(const FPin& In);
	FPin Saturate(const FPin& In);
	FPin OneMinus(const FPin& In);
	/** sin(In) with In in radians. */
	FPin Sin(const FPin& In);
	FPin Power(const FPin& Base, float Exponent);
	FPin Panner(const FPin& Coordinate, float SpeedX, float SpeedY);
	FPin Fresnel(float Exponent);
	/** A translucent surface's opacity, faded out where it comes within FadeDistance (cm) of what lies behind it. */
	FPin DepthFade(const FPin& Opacity, float FadeDistance);
	/**
	 * HLSL code on named inputs (a Custom expression), its result Components floats (1 to 4): for maths too long to wire
	 * node by node, such as a view followed into a room behind a pane. A camera-relative position or a texture coordinate
	 * wired straight into it reaches the code in full precision on phones too; anything worked out of them on the way does not.
	 */
	FPin Custom(const TCHAR* Code, std::initializer_list<TPair<FName, FPin>> Inputs, int32 Components);
	/**
	 * The same with more results: each of Extra (a name the code assigns to, and its components) is output 1, 2 and so on
	 * of the pin returned, so work shared between a colour, a normal and a roughness is done once.
	 */
	FPin Custom(const TCHAR* Code, std::initializer_list<TPair<FName, FPin>> Inputs, int32 Components, std::initializer_list<TPair<FName, int32>> Extra);
	/**
	 * A texture itself (a texture array included), for Custom code to sample as it needs: in the code Name is the
	 * texture and NameSampler its sampler. With Parameter, instances can swap it.
	 */
	FPin TextureObject(UTexture* Texture, FName Parameter = NAME_None);
	/** Lowest on the lowest detail setting (r.MaterialQualityLevel 0), Else on the others: what is left out there is not paid for. */
	FPin ByQuality(const FPin& Lowest, const FPin& Else);

	/** A slow variation in (1 - Strength)..(1 + Strength) from the macro texture, by world XY every 64 m. */
	FPin MacroVariation(UTexture2D* Macro, float Strength);

	/**
	 * A turned leaf's colour as it is near by, and deeper from 35 to 90 m off and again to 170 m: gold toward a dull ochre, red over to a dark rust
	 * brown, green as it was. The haze over the clear colours made far maples salmon pink and the golden trees cream. By
	 * distance alone, so nothing shows where a tree changes its level or its cards.
	 */
	FPin DeeperWithDistance(const FPin& Leaf);
	/**
	 * Reads a leaf sheet (a texture's pin) one mip finer than its size on screen close by, or needles and leaf points run
	 * together from 15 m; eased off by 60 m, where leaves finer than a pixel came and went with every step.
	 */
	void SharpenNearLeaves(const FPin& Sheet);
	/**
	 * How much of a crown's leaves to draw here, 1 but where they stand between the eye and a player who is landing (the game
	 * says where, IronveilSight): the arm is long then, and a spruce behind the player hid them just as they came down (drop
	 * gate 2, 2026-12-27). Open around the player's body and closing outward, leaf by leaf; round the way from the eye to
	 * them; and round the eye itself, which on that arm flies through crowns the player passes beside (drop gate 4). Only on
	 * the picture of whoever follows that player. Pixel shader only; one number read and one comparison at any other time. The
	 * shadow stays whole.
	 */
	FPin ClearOfSight(const FPin& FromCamera);
	/** The player as the eye sees them (IronveilSight::Player): right, up, ahead (cm; 0 when nobody is followed), how much is thinned for a landing. */
	FPin SeenPlayer();
	/** One of the values the plants are told of the player's sight (IronveilSight). */
	FPin SightOf(FName Name);
	/** Sway for leaves and grass: an offset along the wind (cm), Weight 0 (rooted) to 1, Amplitude at full weight. */
	FPin Wind(const FPin& Weight, float Amplitude, float Speed, float Scale);

	void Output(const FPin& Pin, EMaterialProperty Property);

	bool bOk = true;

private:
	template <typename T>
	T* New();

	template <typename T>
	FPin Binary(const FPin& A, const FPin& B);

	template <typename T>
	FPin Unary(const FPin& In);

	UMaterial& Material;
	int32 Cursor = 0;
};

namespace IronveilMapMaterials
{
	/** A fresh material asset at Root/Name, with full float precision (world-position maths on phones). */
	UMaterial* New(const FString& Root, const FString& Name);
	/** Marks a material for instanced meshes (cooked builds need it said up front). */
	void UseOnInstances(UMaterial* Material);
	/** Compiles and saves it; null if a connection failed. */
	UMaterial* Finish(UMaterial* Material, const FIronveilMaterialGraph& Graph);
}
