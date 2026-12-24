#pragma once

#include "CoreMinimal.h"
#include "IronveilMapKit.h"

class UStaticMesh;
class UTexture2D;

/**
 * The slice's rooms, furnished piece by piece with what people live and work with (interior review, 2026-12-23: three
 * bare tables and a red sofa read as a blockout). The pieces are made by Tools/BuildFurniture.py from CC0 scans and our
 * own joinery on two shared sheets, one for homes and one for work; every room's are merged into one mesh, so a room
 * costs a draw call for each sheet it uses and one for the shadows and dirt on its floor.
 */
namespace IronveilMapFurniture
{
	/** The wall a piece stands against, by the building's own frame: its front is local -Y. */
	enum class EWall : uint8
	{
		Back,
		Front,
		/** Local -X. */
		Left,
		/** Local +X. */
		Right,
	};

	/** Where a piece came to stand: other things are set on it by its own axes. */
	struct FSpot
	{
		bool bPlaced = false;
		FVector2D At = FVector2D::ZeroVector;
		float Yaw = 0.f;

		explicit operator bool() const { return bPlaced; }
		/** A point X along the piece, Y toward its back and Z over the floor, in the building's frame. */
		FVector On(double X, double Y, double Z) const { return FVector(At + FVector2D(X, Y).GetRotated(Yaw), Z); }
	};

	class FRoomSet
	{
	public:
		/** Name is the merged mesh's: SM_RM_<Name>. */
		FRoomSet(FIronveilMapKit& InKit, const FRoomSpace& InPlace, const FString& InName);

		const FBox2D& Inner() const { return Place.Inner; }
		const FBox2D& Core() const { return Place.Core; }

		/**
		 * Stands a piece on the floor, its middle at (X, Y) of the building or as near as there is clear floor (to 70 cm),
		 * its back toward local +Y turned by Yaw. A big one is solid. Not placed, and logged, where doorways, ways through and
		 * other pieces leave it no room.
		 */
		FSpot Stand(const TCHAR* Piece, double X, double Y, float Yaw = 0.f, float Scale = 1.f, const FLinearColor& Tint = FLinearColor::White);
		/** Stands a piece with its back against a wall, its middle Along it (local X or Y) or up to Slide from there. */
		FSpot Against(EWall Wall, const TCHAR* Piece, double Along, float Slide = 150.f, float Gap = 2.f, float Scale = 1.f, const FLinearColor& Tint = FLinearColor::White);
		/** Pushes a chair up to a piece, over whose floor it may reach: At in the piece's own axes. */
		FSpot Tuck(const FSpot& To, const TCHAR* Piece, const FVector2D& At, float Yaw, float Scale = 1.f, const FLinearColor& Tint = FLinearColor::White);
		/** Sets a piece down on one that was placed, Local in that one's axes, turned by Yaw against it. */
		void PutOn(const FSpot& Spot, const TCHAR* Piece, const FVector& Local, float Yaw = 0.f, float Scale = 1.f, const FLinearColor& Tint = FLinearColor::White);
		/** Sets a piece down on another, or leans it: nothing solid, no floor of its own. */
		void Put(const TCHAR* Piece, const FVector& Local, const FRotator& Turn = FRotator::ZeroRotator, float Scale = 1.f, const FLinearColor& Tint = FLinearColor::White);
		/** Hangs a piece on a wall, its middle Height over the floor. */
		void Hang(EWall Wall, const TCHAR* Piece, double Along, float Height, float Scale = 1.f, const FLinearColor& Tint = FLinearColor::White);
		/** Makes what was set down piece by piece on a spot solid together: a stack of crates to crouch behind. */
		void Block(const FSpot& Spot, const FVector2D& Half, float Height);
		/** A mesh of its own (a shelf's goods) at a place in the room, instanced beside the merged pieces. */
		void Goods(UStaticMesh* Mesh, const FVector& Local, float Yaw, float Scale = 1.f);

		/** Dirt on the floor, soft at its edges and broken up by the wear texture: Much 0 to 1. */
		void Dirt(const FVector2D& Center, const FVector2D& Half, float Much, float Soft = 45.f, float Yaw = 0.f);
		/** Dirt gathered along all four walls. */
		void DirtAlongWalls(float Much);

		/** Merges, saves and places what was set down, and logs its cost and any floor a player cannot reach. */
		void Finish();

	private:
		struct FPlaced
		{
			FName Piece;
			FTransform3f Transform;
			FLinearColor Tint = FLinearColor::White;
			/** On the floor: it is darker at its foot and shadows the floor round it. */
			bool bStanding = false;
		};
		struct FPatch
		{
			FVector2D Center;
			FVector2D Half;
			float Yaw = 0.f;
			float Much = 0.5f;
			float Soft = 20.f;
			/** Broken up by the wear texture (dirt) or even (a shadow). */
			bool bBroken = false;
			/** Drawn only while a player is in the room: a foot's own shadow. */
			bool bNear = false;
			/** On a rug: how high its top lies, and the rug it must not run over the edge of. */
			float Lift = 0.f;
			FVector2D RugAt = FVector2D::ZeroVector;
			FVector2D RugHalf = FVector2D::ZeroVector;
			float RugYaw = 0.f;
		};

		FVector2D OnWall(EWall Wall, double Along, double Out) const;
		/** Whether a piece's floor lies in the room, clear of the ways through and of what stands there already. */
		bool IsOpen(const FBox2D& Floor, bool bTucked) const;
		FSpot Set(const TCHAR* Piece, const FVector2D& At, float Yaw, float Scale, const FLinearColor& Tint);
		void MakeSolid(const FString& Piece, const FBox3f& Box, const FVector2D& At, float Yaw, float Scale);
		void LogUnreachable() const;
		/** Lays what every piece on the floor does to it: the soft shadow under the whole and a tight one round each foot, on the rugs too. */
		void Settle();

		FIronveilMapKit& Kit;
		const FRoomSpace& Place;
		FString Name;
		TArray<FPlaced> Pieces;
		TArray<FPatch> Patches;
		/** The floor each solid piece takes, for the reach test. */
		TArray<FBox2D> Solids;
	};

	/** The turn that puts a piece's back to a wall. */
	float YawTo(EWall Wall);

	/** A piece as its own mesh, for one that stands out of doors; null when it was never made. */
	UStaticMesh* PieceMesh(const TCHAR* Piece);

	/** One of Tools/BuildFurniture.py's sheets as a texture: imported from its folder when it is there, else the one saved before. */
	UTexture2D* SheetTexture(const TCHAR* File, const TCHAR* Asset, bool bNormal);
}
