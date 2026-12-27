#pragma once

#include "CoreMinimal.h"
#include "ImageCore.h"

class FIronveilMaterialGraph;
class FIronveilMeshBuilder;
struct FIronveilMaterialPin;
class UMaterialInterface;
class UStaticMesh;
class UTexture2D;

/**
 * Pictures of whole trees for the distance, taken from the trees' own near meshes in the generator (no renderer, so it
 * runs headless): each tree drawn from the side into a cell of an atlas, its colour cut out by alpha and its normals
 * beside it. Cards wearing them match the near tree in shape and colour and still take the sun's light.
 */
namespace IronveilMapTreeCards
{
	/** What a section of a tree wears, read back from its material: colours (cut out by alpha when masked) and normals. */
	struct FSkin
	{
		FImage Colour;
		FImage Normal;
		bool bMasked = false;
	};

	/** The skins of a tree's bark ("Bark", "BarkNormal") and leaves ("Leaves", "LeavesNormal"); false when it has no texture. */
	bool ReadSkin(const UMaterialInterface* Material, FSkin& Out);

	/** A saved mesh's full detail, or one of its coarser levels, as a builder again, its sections in the order of its materials. */
	bool ReadMesh(const UStaticMesh* Mesh, FIronveilMeshBuilder& Out, int32 LOD = 0);

	/** One tree of a picture: its mesh, the skin of each section, and where it stands. */
	struct FTree
	{
		const FIronveilMeshBuilder* Mesh = nullptr;
		TArray<const FSkin*> Skins;
		FTransform3f Transform = FTransform3f::Identity;
		/** How much lighter its picture is than the tree. */
		float Light = 1.f;
	};

	/** A picture's place in the atlas and its size in the world (cm). */
	struct FCell
	{
		FBox2f UV = FBox2f(ForceInit);
		/** From the trunk to either edge. */
		float HalfWidth = 0.f;
		float Foot = 0.f;
		float Top = 0.f;
		/** How far left and right of the trunk the tree reaches at the foot, at Waist of the way up and at the top: a card cut to this holds all of it. */
		FVector2f Reach[3] = { FVector2f::ZeroVector, FVector2f::ZeroVector, FVector2f::ZeroVector };
		static constexpr float Waist = 0.4f;
		/** How far toward the viewer the trunk stands from the card's plane at the same three heights: the card bends there with it. */
		float Forward[3] = { 0.f, 0.f, 0.f };
	};

	class FAtlas
	{
	public:
		explicit FAtlas(int32 InSize);

		/**
		 * Draws the trees into Box (pixels), seen from the side a card at Yaw faces: its right runs along
		 * (cos Yaw, sin Yaw), it looks along (-sin Yaw, cos Yaw). Foot is the lowest height shown. bTufts: the needles'
		 * edges broken up, for a crown of a few large pads.
		 */
		FCell Draw(TConstArrayView<FTree> Trees, float Yaw, const FIntRect& Box, float Foot = -20.f, bool bTufts = false);

		/** Saves the colours (Name) and, at half the size, the normals (Name_N) under ArtRoot. */
		bool Save(const FString& Name, UTexture2D*& OutColour, UTexture2D*& OutNormal) const;

	private:
		int32 Size = 0;
		TArray<FLinearColor> Colour;
		TArray<FVector3f> Normal;
	};

	/**
	 * How much a tree is looked down on from the air, 0 to 1. A picture is of a tree's side, and lit as that: against the
	 * sun every far hedge and wood was a black scribble on the land, with the sun behind the viewer a rusty one (drop gate 2,
	 * 2026-12-27). From above it is the tops one sees, and the sun lies on them as on the fields, whichever way one looks.
	 * The conifers' boughs and their pictures go by it alike and from as near as this: for the pictures alone and from 90 m,
	 * a wood was black as far as its boughs were drawn and grey-green behind them (drop's world, round 2, 2026-12-27).
	 * Nothing of it on the ground, where nobody looks down on a wood so steeply from so far.
	 */
	FIronveilMaterialPin FromAbove(FIronveilMaterialGraph& Graph, const FIronveilMaterialPin& FromCamera);
	/** A tree's colour as FromAbove changes it: part of the way to that of the land round it, for between the tops one sees grass. */
	FIronveilMaterialPin TakeLand(FIronveilMaterialGraph& Graph, const FIronveilMaterialPin& Colour, const FIronveilMaterialPin& Above);

	/** Masked two-sided foliage reading an atlas, varied per tree as the near leaves are (M_BD_TreeCards). */
	UMaterialInterface* MakeMaterial(UTexture2D* ColourAtlas, UTexture2D* NormalAtlas, UTexture2D* Macro);

	/**
	 * Adds a tree's picture as an upright card through Foot at Yaw, cut to the tree's outline in two pieces, drawn at
	 * Scale. bMirror swaps its left and right. Tint is over the picture's colour (linear). Climb: how far the ground rises
	 * along the card's right, a share of the way, so a long stand keeps to a slope. Wide: how much broader than its picture.
	 * Shade: how much darker its foot is than its top, for a tree that nothing casts a shadow on.
	 */
	void AddCard(FIronveilMeshBuilder& Mesh, int32 Section, const FCell& Cell, const FVector3f& Foot, float Yaw, float Scale, bool bMirror, const FLinearColor& Tint, float Climb = 0.f, float Wide = 1.f,
		float Shade = 0.f);
}
