#include "IronveilMapRooms.h"

#include "IronveilMapFittings.h"
#include "IronveilMapFurniture.h"

// A named namespace: the editor module builds in unity mode, where other files keep helpers of the same names.
namespace IronveilMapRoomsDetail
{
	using IronveilMapFurniture::EWall;
	using IronveilMapFurniture::FRoomSet;
	using IronveilMapFurniture::FSpot;
	using IronveilMapFurniture::YawTo;

	/** An enamelled shade on a cord from the ceiling: its rim 2.5 m up at the least, over a player's head and the camera. */
	void Lamp(FRoomSet& Room, const FRoomSpace& Place, double X, double Y, const TCHAR* Piece)
	{
		Room.Put(Piece, FVector(X, Y, Place.Height), FRotator(0.f, static_cast<float>(X) * 7.f, 0.f), 1.1f);
	}

	/** A bay of the shop's shelving with its goods. */
	void Stocked(FRoomSet& Room, const FSpot& Bay, int32 Variant)
	{
		if (Bay)
		{
			Room.Goods(IronveilMapFittings::Goods(Variant), FVector(Bay.At, 0.0), Bay.Yaw);
		}
	}

	/** A store's steel shelves with what it keeps on them: cartons, crates and tins, each store's its own by Seed. */
	void Loaded(FRoomSet& Room, const FSpot& Shelves, int32 Seed)
	{
		FRandomStream Random(Seed);
		for (const float Level : { 14.f, 64.5f, 114.5f, 166.f })
		{
			for (float X = -34.f; X <= 34.f;)
			{
				const float Pick = Random.FRand();
				const float Turn = Random.FRandRange(-7.f, 7.f);
				const float Shade = Random.FRandRange(0.72f, 1.f);
				const float Y = Random.FRandRange(-3.f, 3.f);
				if (Pick < 0.5f)
				{
					Room.PutOn(Shelves, TEXT("Carton"), FVector(X, Y, Level), 90.f + Turn, 0.82f, FLinearColor(Shade, Shade, Shade));
					X += 47.f;
				}
				else if (Pick < 0.66f)
				{
					Room.PutOn(Shelves, TEXT("SlatCrate"), FVector(X + 2.f, Y, Level), Turn, 0.9f, FLinearColor(Shade, Shade, Shade));
					X += 52.f;
				}
				else if (Pick < 0.78f)
				{
					Room.PutOn(Shelves, TEXT("PlasticCrate"), FVector(X + 2.f, Y, Level), Turn * 0.5f, 0.95f, FLinearColor(Shade, Shade, Shade));
					X += 52.f;
				}
				else if (Pick < 0.92f)
				{
					Room.PutOn(Shelves, TEXT("OilTin"), FVector(X - 10.f, Y - 6.f, Level), Turn * 4.f, 1.1f);
					Room.PutOn(Shelves, TEXT("OilTin"), FVector(X + 5.f, Y + 2.f, Level), Turn * -3.f, 1.f);
					X += 30.f;
				}
				else
				{
					X += 26.f;
				}
			}
		}
	}

	/** Feed sacks on a pallet, laid crosswise in Rows, the top row short: chest-high cover once four or five lie there. */
	void Sacks(FRoomSet& Room, double X, double Y, float Yaw, int32 Rows, int32 Seed)
	{
		FRandomStream Random(Seed);
		const FSpot Pallet = Room.Stand(TEXT("Pallet"), X, Y, Yaw);
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			const bool bCross = Row % 2 == 1;
			for (int32 Sack = 0; Sack < (Row + 1 == Rows ? 2 : 4); ++Sack)
			{
				const FVector2D At = bCross ? FVector2D(-36.0 + 24.0 * Sack, (Sack % 2 == 0 ? -1.0 : 1.0) * 3.0) : FVector2D(Sack % 2 == 0 ? -20.0 : 20.0, Sack < 2 ? -25.0 : 25.0);
				const FVector2D Laid = bCross ? FVector2D(Sack < 2 ? -26.0 : 26.0, Sack % 2 == 0 ? -20.0 : 20.0) : At;
				const float Shade = Random.FRandRange(0.8f, 1.f);
				Room.PutOn(Pallet, TEXT("Sack"), FVector(Laid.X + Random.FRandRange(-2.f, 2.f), Laid.Y + Random.FRandRange(-2.f, 2.f), 14.f + Row * 15.5f),
					(bCross ? 90.f : 0.f) + Random.FRandRange(-6.f, 6.f), bCross ? 0.72f : 0.78f, FLinearColor(Shade, Shade, Shade));
			}
		}
		Room.Block(Pallet, FVector2D(52.0, 48.0), 14.f + Rows * 15.5f);
	}

	/** Two or three cartons on the floor and one on them. */
	void Cartons(FRoomSet& Room, double X, double Y, float Yaw, int32 High)
	{
		const FSpot First = Room.Stand(TEXT("Carton"), X, Y, Yaw, 1.15f);
		if (!First)
		{
			return;
		}
		Room.PutOn(First, TEXT("Carton"), FVector(45.f, 4.f, 0.f), 8.f, 1.1f, FLinearColor(0.88f, 0.88f, 0.88f));
		for (int32 Level = 1; Level < High; ++Level)
		{
			Room.PutOn(First, TEXT("Carton"), FVector(6.f + 12.f * (Level % 2), 2.f, Level * 35.f), 84.f - 14.f * Level, 1.f, FLinearColor(0.94f - 0.05f * Level, 0.94f - 0.05f * Level, 0.94f - 0.05f * Level));
		}
		Room.Block(FSpot{ true, FVector2D(First.On(22.0, 1.0, 0.0)), First.Yaw }, FVector2D(45.0, 29.0), High * 35.f);
	}

	/** A sofa's or a day bed's cushion, stood against its back: Side along the piece, Back and Seat where the two meet. */
	void Cushion(FRoomSet& Room, const FSpot& On, const TCHAR* Piece, double Side, double Back, float Seat, float Turn)
	{
		if (On)
		{
			Room.Put(Piece, On.On(Side, Back - 11.0, Seat + 18.0), FRotator(0.f, On.Yaw + Turn, 66.f));
		}
	}

	/** A kitchen dresser with a household's crockery on it, each home's its own by Seed. */
	void Crockery(FRoomSet& Room, const FSpot& Dresser, float Scale, int32 Seed)
	{
		FRandomStream Random(Seed);
		const TCHAR* const Kinds[] = { TEXT("Plates"), TEXT("Crocks") };
		int32 Turn = Random.RandRange(0, 1);
		for (const float Shelf : { 158.4f, 189.f, 219.4f })
		{
			const float Along = (Turn % 2 ? -9.f : -18.f) + Random.FRandRange(-4.f, 4.f);
			Room.PutOn(Dresser, Kinds[Turn++ % 2], FVector(Along, 17.f, Shelf) * Scale, Random.FRandRange(-6.f, 6.f), 0.86f);
		}
		Room.PutOn(Dresser, TEXT("Basket"), FVector(-20.f, 4.f, 117.f) * Scale, Random.FRandRange(0.f, 90.f), 0.7f);
		Room.PutOn(Dresser, TEXT("BookPile"), FVector(24.f, 2.f, 117.f) * Scale, Random.FRandRange(60.f, 110.f), 0.8f);
	}

	/** A table laid for a home, chairs pulled up round it, no two at the same angle. */
	FSpot DiningTable(FRoomSet& Room, double X, double Y, float Yaw)
	{
		const FSpot Table = Room.Stand(TEXT("Table"), X, Y, Yaw, 0.8f);
		Room.Tuck(Table, TEXT("ChairBlue"), FVector2D(-45.0, 66.0), 4.f, 0.8f);
		Room.Tuck(Table, TEXT("ChairWhite"), FVector2D(42.0, 72.0), -9.f);
		Room.Tuck(Table, TEXT("ChairWhite"), FVector2D(-38.0, -74.0), 186.f);
		Room.Tuck(Table, TEXT("ChairBlue"), FVector2D(50.0, -62.0), 171.f, 0.8f);
		Room.PutOn(Table, TEXT("OilLamp"), FVector(12.f, 6.f, 76.8f), 20.f, 0.9f);
		Room.PutOn(Table, TEXT("Basket"), FVector(-34.f, -6.f, 76.8f), 24.f, 0.8f);
		Room.PutOn(Table, TEXT("BookPile"), FVector(66.f, 14.f, 76.8f), 24.f);
		Room.PutOn(Table, TEXT("Newspaper"), FVector(46.f, -24.f, 76.8f), 152.f);
		return Table;
	}

	/** The farm's kitchen: the sink, its range beside it, the long table with its benches drawn up. */
	void FarmKitchen(FRoomSet& Room)
	{
		const FSpot Sink = Room.Against(EWall::Left, TEXT("Sink"), 40.0, 60.f);
		Room.PutOn(Sink, TEXT("WallShelf"), FVector(-20.f, 23.f, 172.f));
		Room.PutOn(Sink, TEXT("Plates"), FVector(52.f, 4.f, 88.f), 14.f);
		const FSpot Range = Room.Against(EWall::Left, TEXT("Range"), -130.0, 60.f, 2.f);
		Room.PutOn(Range, TEXT("CoalScuttle"), FVector(-56.f, -58.f, 0.f), -24.f, 0.95f);
		Room.PutOn(Range, TEXT("Kettle"), FVector(-5.f, -12.f, 90.f), 35.f);
		Room.PutOn(Range, TEXT("Pot"), FVector(56.f, -2.f, 90.f), -20.f, 0.9f);
		// Across the room, its end near the way between the doors: cover, and no bare floor round it.
		const FSpot Table = Room.Stand(TEXT("FarmTable"), -205.0, 12.0);
		Room.Tuck(Table, TEXT("FarmBench"), FVector2D(-4.0, 57.0), 1.5f);
		Room.Tuck(Table, TEXT("FarmBench"), FVector2D(6.0, -62.0), -4.f);
		Room.PutOn(Table, TEXT("AppleBasket"), FVector(-10.f, 6.f, 76.f), 30.f, 0.9f);
		Room.PutOn(Table, TEXT("Plates"), FVector(56.f, -14.f, 76.f), 160.f);
		Room.PutOn(Table, TEXT("Newspaper"), FVector(-68.f, -18.f, 76.f), 172.f);
		Room.PutOn(Table, TEXT("OilLamp"), FVector(30.f, 14.f, 76.f), 20.f, 0.9f);
	}

	/** A sink, worktop (where there is wall for one) and cooker along a wall, the sink's middle at Along; Way is 1 or -1 along the wall. */
	void Kitchen(FRoomSet& Room, EWall Wall, double Along, double Way, bool bWorktop)
	{
		const FSpot Sink = Room.Against(Wall, TEXT("Sink"), Along, 60.f);
		const FSpot Worktop = bWorktop ? Room.Against(Wall, TEXT("Worktop"), Along + Way * 155.0, 60.f) : FSpot();
		const FSpot Cooker = Room.Against(Wall, TEXT("Cooker"), Along + Way * (bWorktop ? 244.0 : 119.0), 60.f);
		Room.PutOn(Cooker, TEXT("Kettle"), FVector(-11.f, 8.f, 86.f), 35.f);
		Room.PutOn(Cooker, TEXT("Pot"), FVector(12.f, -9.f, 86.f), -20.f, 0.8f);
		Room.PutOn(Worktop, TEXT("WallShelfB"), FVector(0.f, 23.f, 168.f));
		Room.PutOn(Sink, TEXT("WallShelf"), FVector(-20.f, 23.f, 172.f));
		Room.PutOn(Worktop, TEXT("Crocks"), FVector(-14.f, 20.f, 88.f), 0.f, 0.9f);
		Room.PutOn(Sink, TEXT("Plates"), FVector(48.f, 0.f, 88.f), 14.f, 0.9f);
	}

	/** A sofa (or a second armchair), a low table and an armchair on a rug about (X, Y); Yaw turns the group, the sofa's back toward its +Y, the armchair at End (1 or -1) of it. Dye colours the rug. */
	void SittingCorner(FRoomSet& Room, double X, double Y, float Yaw, double End, const FLinearColor& Cloth, const FLinearColor& Dye, bool bSofa = true)
	{
		const FVector2D Middle(X, Y);
		auto At = [&](double Right, double Back) { return Middle + FVector2D(Right, Back).GetRotated(Yaw); };
		Room.Stand(TEXT("Rug"), X, Y, Yaw, 1.f, Dye);
		const FVector2D Sofa = At(0.0, 78.0);
		if (bSofa)
		{
			const FSpot Seat = Room.Stand(TEXT("Sofa"), Sofa.X, Sofa.Y, Yaw, 1.18f, Cloth);
			Cushion(Room, Seat, TEXT("CushionRed"), -52.0, 20.0, 45.f, 6.f);
			Cushion(Room, Seat, TEXT("CushionTeal"), 50.0, 17.0, 45.f, -9.f);
		}
		else
		{
			const FVector2D Other = At(End * -58.0, 70.0);
			const FSpot Seat = Room.Stand(TEXT("ArmChair"), Other.X, Other.Y, Yaw + static_cast<float>(End) * 16.f, 0.98f, Cloth);
			Cushion(Room, Seat, TEXT("CushionRed"), 2.0, 20.0, 42.f, 5.f);
		}
		const FVector2D Low = At(4.0, -16.0);
		const FSpot Coffee = Room.Stand(TEXT("CoffeeTable"), Low.X, Low.Y, Yaw + 3.f, 0.64f, FLinearColor(0.8f, 0.74f, 0.66f));
		Room.PutOn(Coffee, TEXT("BookPile"), FVector(-32.f, 2.f, 35.4f), 72.f, 0.9f);
		Room.PutOn(Coffee, TEXT("Newspaper"), FVector(14.f, -2.f, 35.4f), 168.f, 0.94f);
		const FVector2D Chair = At(End * 128.0, -26.0);
		Room.Stand(TEXT("ArmChair"), Chair.X, Chair.Y, Yaw - static_cast<float>(End) * 78.f, 0.94f, FLinearColor(0.86f, 0.8f, 0.74f));
	}

	/** The pegged board over a bench with its tools hung on it: Wall is a point of the wall and the way its pieces stand, Height the board's middle. */
	void ToolWall(FRoomSet& Room, const FSpot& Wall, float Height)
	{
		if (!Wall)
		{
			return;
		}
		Room.PutOn(Wall, TEXT("ToolBoard"), FVector(0.f, 0.f, Height));
		auto Hung = [&](const TCHAR* Piece, double X, double Up, const FRotator& Turn, float Scale) { Room.Put(Piece, Wall.On(X, -5.5, Height + Up), FRotator(Turn.Pitch, Turn.Yaw + Wall.Yaw, Turn.Roll), Scale); };
		Hung(TEXT("Saw"), -34.0, 14.0, FRotator(0.f, 90.f, 0.f), 1.f);
		Hung(TEXT("Axe"), 16.0, -30.0, FRotator(0.f, 90.f, 0.f), 1.f);
		Hung(TEXT("Hammer"), 40.0, -4.0, FRotator::ZeroRotator, 1.1f);
		Hung(TEXT("Hammer"), 60.0, -2.0, FRotator::ZeroRotator, 0.9f);
		Hung(TEXT("Wrench"), -58.0, -20.0, FRotator(0.f, 0.f, 90.f), 1.f);
		Hung(TEXT("Wrench"), -45.0, -19.0, FRotator(0.f, 0.f, 90.f), 0.86f);
		Hung(TEXT("Wrench"), -33.0, -18.0, FRotator(0.f, 0.f, 90.f), 0.74f);
		Hung(TEXT("Wrench"), -22.0, -17.0, FRotator(0.f, 0.f, 90.f), 0.62f);
	}

	/** A bench against a wall with the tool board over it. */
	FSpot BenchAndTools(FRoomSet& Room, EWall Wall, double Along, float Scale, float Slide)
	{
		constexpr float Gap = 4.f;
		const FSpot Bench = Room.Against(Wall, TEXT("WorkBench"), Along, Slide, Gap, Scale);
		const float Top = 88.f * Scale;
		Room.PutOn(Bench, TEXT("Vice"), FVector(-76.f, -14.f, Top));
		Room.PutOn(Bench, TEXT("ToolBox"), FVector(56.f, 6.f, Top), -12.f);
		Room.PutOn(Bench, TEXT("OilTin"), FVector(86.f, 14.f, Top), 24.f);
		Room.PutOn(Bench, TEXT("Wrench"), FVector(14.f, -8.f, Top + 0.2f), 40.f);
		Room.PutOn(Bench, TEXT("ScrewJars"), FVector(-32.f, 21.f, Top), 3.f);
		ToolWall(Room, FSpot{ static_cast<bool>(Bench), FVector2D(Bench.On(0.0, 35.0 * Scale + Gap - 0.6, 0.0)), Bench.Yaw }, Top + 74.f);
		return Bench;
	}

	bool ShopFloor(FIronveilMapKit& Kit, const FRoomSpace& Place)
	{
		FRoomSet Room(Kit, Place, TEXT("ShopFloor"));
		const FBox2D& Core = Place.Core;
		// Two runs of shelving back to back out in the floor and one along the right wall: three aisles.
		for (int32 Run = 0; Run < 2; ++Run)
		{
			const double X = 112.0 + Run * 182.0;
			for (int32 Bay = 0; Bay < 2; ++Bay)
			{
				const double Y = -334.0 + Bay * 125.0;
				Stocked(Room, Room.Stand(TEXT("Gondola"), X - 22.4, Y, -90.f), (Bay + Run * 3) % 4);
				Stocked(Room, Room.Stand(TEXT("Gondola"), X + 22.4, Y, 90.f), (2 + Bay + Run) % 4);
			}
		}
		Stocked(Room, Room.Against(EWall::Right, TEXT("Gondola"), -335.0, 60.f), 1);
		Stocked(Room, Room.Against(EWall::Right, TEXT("Gondola"), -210.0, 60.f), 0);
		// At the aisles' ends, facing the stair: apples and greens in their crates on a pallet, and cartons still to unpack.
		{
			const FSpot Pallet = Room.Stand(TEXT("Pallet"), 112.0, -100.0, 90.f, 0.8f);
			const TCHAR* const Kinds[] = { TEXT("AppleCrate"), TEXT("SlatCrate"), TEXT("PaperCrate"), TEXT("AppleCrate") };
			for (int32 Crate = 0; Crate < 4; ++Crate)
			{
				Room.PutOn(Pallet, Kinds[Crate], FVector(Crate % 2 ? 22.f : -22.f, Crate < 2 ? -18.f : 18.f, 11.2f), Crate * 2.f - 3.f, 0.84f);
			}
			Room.PutOn(Pallet, TEXT("AppleCrate"), FVector(-21.f, 17.f, 36.f), 4.f, 0.84f);
			Room.PutOn(Pallet, TEXT("SlatCrate"), FVector(22.f, 18.f, 36.f), -5.f, 0.84f);
			Room.Block(Pallet, FVector2D(45.0, 36.0), 60.f);
		}
		Cartons(Room, 274.0, -106.0, 6.f, 3);
		// The counter on the left, its keeper's side to the wall with the dearer goods behind.
		const FSpot Counter = Room.Stand(TEXT("ShopCounter"), -262.0, -250.0, 90.f);
		Room.PutOn(Counter, TEXT("CashRegister"), FVector(52.f, 4.f, 96.f), 180.f);
		Room.PutOn(Counter, TEXT("PaperCrate"), FVector(-12.f, 8.f, 96.f), 6.f, 0.62f);
		Room.PutOn(Counter, TEXT("OilTin"), FVector(-70.f, 6.f, 96.f), 30.f, 0.8f);
		Room.PutOn(Counter, TEXT("Notice1"), FVector(-46.f, -34.6f, 58.f), 2.f);
		Room.PutOn(Counter, TEXT("Notice2"), FVector(58.f, -34.6f, 66.f), -3.f);
		Room.Stand(TEXT("BarStool"), -368.0, -262.0, 30.f, 0.86f);
		Stocked(Room, Room.Against(EWall::Left, TEXT("Gondola"), -340.0, 60.f), 3);
		Stocked(Room, Room.Against(EWall::Left, TEXT("Gondola"), -215.0, 60.f), 0);
		Room.Hang(EWall::Left, TEXT("Notice3"), -276.0, 192.f);
		Room.Stand(TEXT("WetSign"), -190.0, -98.0, 24.f, 0.9f, FLinearColor(0.8f, 0.76f, 0.66f));
		if (Core.bIsValid)
		{
			// Beside the stair: drinks coolers with more shelving across from them, and on the other side the back store.
			const FSpot First = Room.Stand(TEXT("Cooler"), Core.Max.X + 51.0, Core.Min.Y + 44.0, YawTo(EWall::Left));
			Stocked(Room, First, IronveilMapFittings::CoolerGoods);
			Stocked(Room, Room.Stand(TEXT("Cooler"), Core.Max.X + 51.0, Core.Min.Y + 124.0, YawTo(EWall::Left)), IronveilMapFittings::CoolerGoods);
			// The cooler's side is what a customer sees from the door, and the closed wall under the stair: paper on both.
			Room.PutOn(First, TEXT("Notice4"), FVector(-39.8f, -8.f, 138.f), -88.f, 1.3f);
			Room.PutOn(First, TEXT("Notice5"), FVector(-39.8f, 6.f, 104.f), -93.f, 1.2f);
			const double Under = (Core.Max.X + Core.GetCenter().X) * 0.5;
			Room.Put(TEXT("Notice3"), FVector(Under - 38.0, Core.Min.Y - 16.8, 162.f), FRotator(0.f, 1.f, 0.f), 1.3f);
			Room.Put(TEXT("Notice0"), FVector(Under + 8.0, Core.Min.Y - 16.8, 170.f), FRotator(0.f, -2.f, 0.f), 1.2f);
			Room.Put(TEXT("Notice5"), FVector(Under + 12.0, Core.Min.Y - 16.8, 134.f), FRotator(0.f, 3.f, 0.f), 1.2f);
			Room.Put(TEXT("Notice1"), FVector(Under + 46.0, Core.Min.Y - 16.8, 156.f), FRotator(0.f, -1.f, 0.f), 1.1f);
			Stocked(Room, Room.Against(EWall::Right, TEXT("Gondola"), Core.Min.Y + 44.0, 60.f), 2);
			Stocked(Room, Room.Against(EWall::Right, TEXT("Gondola"), Core.Min.Y + 170.0, 60.f), 1);
			Loaded(Room, Room.Against(EWall::Back, TEXT("SteelShelves"), (Core.Max.X + Place.Inner.Max.X) * 0.5, 80.f), 71);
			Cartons(Room, Core.Max.X + 48.0, Core.Max.Y - 176.0, 92.f, 3);
			// The back store on the other side of the stair, a way left through it to the back door.
			Loaded(Room, Room.Against(EWall::Left, TEXT("SteelShelves"), Core.Min.Y + 38.0, 40.f), 72);
			Loaded(Room, Room.Against(EWall::Left, TEXT("SteelShelves"), Core.Min.Y + 152.0, 40.f), 73);
			Sacks(Room, Core.Min.X - 66.0, Core.Min.Y + 140.0, 90.f, 4, 75);
			Room.Stand(TEXT("HandTruck"), Core.Min.X - 52.0, Core.Min.Y + 44.0, 84.f, 0.92f);
			Room.Stand(TEXT("Pail"), Place.Inner.Min.X + 26.0, Core.Min.Y + 226.0, 130.f);
			Room.Put(TEXT("Notice5"), FVector(Core.Min.X - 1.4, Core.Min.Y + 96.0, 158.f), FRotator(0.f, YawTo(EWall::Right), 0.f));
			Room.Put(TEXT("Notice2"), FVector(Core.Max.X + 1.4, Core.Min.Y + 210.0, 162.f), FRotator(0.f, YawTo(EWall::Left), 0.f));
		}
		// What was put down by the display's back on its way to the shelves: too low to hide behind, clear of the way in.
		{
			const double Along = Place.Inner.Min.Y + 116.0;
			Room.Put(TEXT("AppleCrate"), FVector(-196.0, Along, 0.0), FRotator(0.f, 3.f, 0.f), 0.9f);
			Room.Put(TEXT("PaperCrate"), FVector(-140.0, Along + 1.0, 0.0), FRotator(0.f, -4.f, 0.f), 0.9f);
		}
		Room.Put(TEXT("DoorMat"), FVector(0.0, Place.Inner.Min.Y + 96.0, 0.0), FRotator(0.f, 1.5f, 0.f));
		Lamp(Room, Place, -170.0, -190.0, TEXT("ShopLamp"));
		Lamp(Room, Place, 202.0, -190.0, TEXT("ShopLamp"));
		if (Core.bIsValid)
		{
			Lamp(Room, Place, Core.Min.X - 120.0, Core.GetCenter().Y, TEXT("ShopLamp"));
			Lamp(Room, Place, Core.Max.X + 130.0, Core.GetCenter().Y, TEXT("ShopLamp"));
		}
		// Years of dirt along the walls and under the shelves, and a way trodden from the door to the counter and the stair.
		Room.DirtAlongWalls(0.85f);
		Room.Dirt(FVector2D(0.0, -300.0), FVector2D(34.0, 250.0), 0.62f, 95.f);
		Room.Dirt(FVector2D(-150.0, -236.0), FVector2D(40.0, 60.0), 0.66f, 80.f);
		Room.Dirt(FVector2D(330.0, -120.0), FVector2D(24.0, 260.0), 0.5f, 70.f);
		Room.Dirt(FVector2D(-345.0, -236.0), FVector2D(20.0, 90.0), 0.7f, 60.f);
		if (Core.bIsValid)
		{
			Room.Dirt(FVector2D(Core.Min.X - 130.0, Core.GetCenter().Y), FVector2D(50.0, 170.0), 0.72f, 80.f);
			Room.Dirt(FVector2D(0.0, Core.Min.Y - 90.0), FVector2D(170.0, 40.0), 0.55f, 80.f);
		}
		Room.Finish();
		return true;
	}

	/** The flat over the shop: a sitting corner, a table by the kitchen wall, the bed beside the stair. */
	bool ShopFlat(FIronveilMapKit& Kit, const FRoomSpace& Place)
	{
		FRoomSet Room(Kit, Place, TEXT("ShopFlat"));
		const FBox2D& Core = Place.Core;
		SittingCorner(Room, -345.0, -296.0, 90.f, 1.0, FLinearColor(0.82f, 0.86f, 0.78f), FLinearColor::White);
		const FSpot Side = Room.Stand(TEXT("Sideboard"), -136.0, -300.0, -90.f, 0.9f, FLinearColor(0.86f, 0.8f, 0.72f));
		Room.PutOn(Side, TEXT("Television"), FVector(-14.f, 2.f, 75.4f), 6.f, 0.86f);
		Room.PutOn(Side, TEXT("TableLamp"), FVector(42.f, 4.f, 75.4f));
		Room.Stand(TEXT("FloorLamp"), -444.0, -424.0, 0.f, 1.02f);
		DiningTable(Room, 226.0, -292.0, 90.f);
		Kitchen(Room, EWall::Right, -218.0, -1.0, false);
		Crockery(Room, Room.Against(EWall::Right, TEXT("Hutch"), -406.0, 40.f, 2.f, 0.82f, FLinearColor(0.9f, 0.9f, 0.86f)), 0.82f, 21);
		Room.Against(EWall::Left, TEXT("Clock"), -152.0, 40.f, 2.f, 0.92f);
		Room.Hang(EWall::Left, TEXT("Picture0"), -330.0, 172.f);
		Room.Hang(EWall::Left, TEXT("Picture3"), -254.0, 164.f);
		if (Core.bIsValid)
		{
			// Beside the stair, out of sight of it: the bed under the back wall.
			const double Left = Place.Inner.Min.X;
			Room.Against(EWall::Back, TEXT("Divan"), Left + 60.0, 40.f, 2.f, 1.02f);
			const FSpot Stand = Room.Against(EWall::Back, TEXT("Nightstand"), Left + 144.0, 40.f, 2.f, 0.95f);
			Room.PutOn(Stand, TEXT("TableLamp"), FVector(2.f, 4.f, 59.f), 0.f, 0.86f);
			Room.PutOn(Stand, TEXT("BookPile"), FVector(-11.f, -10.f, 58.9f), 96.f, 0.7f);
			Room.Stand(TEXT("RugB"), Left + 168.0, Core.Max.Y - 150.0, 88.f, 0.92f);
			Room.Against(EWall::Back, TEXT("Suitcases"), Left + 208.0, 40.f, 3.f);
			const FSpot Dresser = Room.Against(EWall::Left, TEXT("Dresser"), Core.Min.Y + 46.0, 60.f, 2.f, 0.9f, FLinearColor(0.88f, 0.85f, 0.78f));
			Room.PutOn(Dresser, TEXT("OilLamp"), FVector(-30.f, 4.f, 106.f), 0.f, 0.9f);
			Room.PutOn(Dresser, TEXT("Picture3"), FVector(26.f, 14.f, 124.f), 6.f, 0.8f);
			Room.PutOn(Dresser, TEXT("BookPile"), FVector(2.f, -6.f, 106.f), 12.f, 0.9f);
			Room.Hang(EWall::Back, TEXT("Picture1"), Left + 60.0, 188.f);
			Room.Put(TEXT("CoatRail"), FVector(Core.Min.X - 1.0, Core.Min.Y + 110.0, 176.f), FRotator(0.f, YawTo(EWall::Right), 0.f));
			Room.Put(TEXT("Boots"), FVector(Core.Min.X - 24.0, Core.Min.Y + 78.0, 0.0), FRotator(0.f, YawTo(EWall::Right) + 8.f, 0.f), 0.96f);
			// The other side of the stair: books, a day bed to read them on.
			const FSpot Books = Room.Stand(TEXT("BookCase"), Core.Max.X + 23.0, Core.Min.Y + 150.0, YawTo(EWall::Left), 0.96f);
			for (int32 Shelf = 0; Shelf < 5; ++Shelf)
			{
				const TCHAR* const Rows[] = { TEXT("Books0"), TEXT("Books1"), TEXT("Books2") };
				Room.PutOn(Books, Rows[Shelf % 3], FVector(Shelf % 3 == 0 ? 0.f : (Shelf % 2 ? -12.f : 16.f), 1.f, 64.f + 26.9f * Shelf), 0.f, 0.86f);
			}
			const FSpot Settle = Room.Against(EWall::Right, TEXT("Bench"), Core.Min.Y + 190.0, 60.f, 2.f, 1.06f, FLinearColor(0.9f, 0.86f, 0.82f));
			Cushion(Room, Settle, TEXT("CushionTeal"), -24.0, 16.0, 44.f, 8.f);
			Room.Hang(EWall::Right, TEXT("Picture2"), Core.Min.Y + 190.0, 172.f);
			const FSpot Low = Room.Against(EWall::Back, TEXT("Sideboard"), Core.Max.X + 96.0, 40.f, 2.f, 0.84f, FLinearColor(0.8f, 0.84f, 0.84f));
			Room.PutOn(Low, TEXT("Radio"), FVector(-22.f, 4.f, 69.6f), 7.f);
			Room.PutOn(Low, TEXT("Crocks"), FVector(24.f, 8.f, 69.6f), -4.f, 0.8f);
			Room.PutOn(Room.Against(EWall::Back, TEXT("Shelves"), Core.Max.X + 196.0, 40.f, 2.f, 1.1f), TEXT("PlantPot"), FVector(1.f, 0.f, 123.8f), 50.f);
			Room.Stand(TEXT("Rocker"), Place.Inner.Max.X - 70.0, Core.Max.Y - 112.0, -52.f, 0.96f, FLinearColor(0.86f, 0.84f, 0.8f));
		}
		Lamp(Room, Place, -300.0, -250.0, TEXT("HomeLamp"));
		Lamp(Room, Place, 226.0, -288.0, TEXT("HomeLamp"));
		if (Core.bIsValid)
		{
			Lamp(Room, Place, Core.Min.X - 110.0, Core.GetCenter().Y, TEXT("HomeLamp"));
			Lamp(Room, Place, Core.Max.X + 120.0, Core.GetCenter().Y, TEXT("HomeLamp"));
		}
		Room.DirtAlongWalls(0.5f);
		Room.Dirt(FVector2D(20.0, -150.0), FVector2D(110.0, 60.0), 0.4f, 90.f);
		Room.Finish();
		return true;
	}

	/** A stove against a wall, its flue on up to Top over the floor: the ceiling, or on through it and the roof. Fuel is what its wood is kept in. */
	void StoveWithFlue(FIronveilMapKit& Kit, FRoomSet& Room, const FRoomSpace& Place, EWall Wall, double Along, float Top, const TCHAR* Fuel)
	{
		// Narrow enough for the wall between a door and a window.
		constexpr float Scale = 0.88f;
		const FSpot Stove = Room.Against(Wall, TEXT("Stove"), Along, 60.f, 4.f, Scale);
		if (!Stove)
		{
			return;
		}
		// Lapping the piece's own flue, which ends at 2.3 m.
		constexpr float Foot = 226.f * Scale;
		const FVector Middle = Stove.On(0.0, 6.0 * Scale, (Foot + Top) * 0.5) + FVector(0.0, 0.0, Place.FloorZ);
		Kit.Cylinder(EMapSurface::PaintBlack, Place.Frame.World(Middle), 13.f, Top - Foot, Place.Frame.Rotation(), EMapCollision::None, EMapCull::Prop);
		Kit.Cylinder(EMapSurface::Galvanised, Place.Frame.World(Middle + FVector(0.0, 0.0, (Top - Foot) * 0.5 - 4.0)), 24.f, 7.f, Place.Frame.Rotation(), EMapCollision::None, EMapCull::Prop);
		Room.PutOn(Stove, Fuel, FVector(-30.f, -66.f, 0.f), 12.f, 0.95f);
		Room.PutOn(Stove, TEXT("Kettle"), FVector(9.f, -12.f, 63.4f), 60.f);
	}
}

bool IronveilMapRooms::Shop(FIronveilMapKit& Kit, const FRoomSpace& Place)
{
	return Place.Floor == 0 ? IronveilMapRoomsDetail::ShopFloor(Kit, Place) : IronveilMapRoomsDetail::ShopFlat(Kit, Place);
}

bool IronveilMapRooms::Farmhouse(FIronveilMapKit& Kit, const FRoomSpace& Place)
{
	using namespace IronveilMapRoomsDetail;
	FRoomSet Room(Kit, Place, TEXT("Farmhouse"));
	const FBox2D& Inner = Place.Inner;
	// Cooking and eating at the left, sitting and sleeping at the right, the stove on the back wall between the ways in.
	FarmKitchen(Room);
	Crockery(Room, Room.Against(EWall::Left, TEXT("Hutch"), 188.0, 40.f, 2.f, 0.86f), 0.86f, 34);
	// No two homes have the same lamp, coat rail, log basket or luggage (gate 2, 2026-12-24).
	Lamp(Room, Place, -205.0, 12.0, TEXT("HomeLampB"));
	Lamp(Room, Place, 330.0, 40.0, TEXT("HomeLampB"));
	{
		// The range's flue goes into the wall behind it and comes out through the roof above, over the height of the ridge.
		const FVector Pipe(Inner.Min.X + 17.0, -134.0, Place.FloorZ + Place.Height + 100.0);
		Kit.Cylinder(EMapSurface::PaintBlack, Place.Frame.World(Pipe), 13.f, 180.f, Place.Frame.Rotation(), EMapCollision::None, EMapCull::Prop);
		Kit.Cylinder(EMapSurface::Galvanised, Place.Frame.World(Pipe + FVector(0.0, 0.0, 86.0)), 24.f, 7.f, Place.Frame.Rotation(), EMapCollision::None, EMapCull::Prop);
	}
	// Every piece here is on the homes' own sheet: one from the work sheet would be a draw more.
	Room.PutOn(Room.Stand(TEXT("Hamper"), Inner.Min.X + 52.0, Inner.Min.Y + 60.0, 82.f, 0.9f, FLinearColor(0.84f, 0.78f, 0.7f)), TEXT("Basket"), FVector(0.f, 0.f, 35.f), 20.f);
	StoveWithFlue(Kit, Room, Place, EWall::Back, 171.0, Place.Height + 130.f, TEXT("LogBox"));
	Room.Stand(TEXT("Rocker"), 112.0, 147.0, 142.f, 0.94f, FLinearColor(0.9f, 0.88f, 0.84f));
	SittingCorner(Room, 432.0, 122.0, -90.f, -1.0, FLinearColor(0.72f, 0.8f, 0.72f), FLinearColor(0.3f, 0.91f, 0.72f), false);
	// The piano stands out in the floor, its keys to the ways in: cover between the two halves of the room.
	const FSpot Piano = Room.Stand(TEXT("Piano"), 190.0, 52.0, YawTo(EWall::Right), 0.96f);
	Room.PutOn(Piano, TEXT("BookPile"), FVector(48.f, 12.f, 120.6f), 14.f, 0.9f);
	Room.PutOn(Piano, TEXT("Radio"), FVector(-38.f, 12.f, 120.6f), -5.f, 0.86f);
	Room.PutOn(Piano, TEXT("PlantPot"), FVector(8.f, 13.f, 120.6f), 0.f, 0.86f);
	Room.Tuck(Piano, TEXT("PianoStool"), FVector2D(6.0, -62.0), 20.f);
	Room.Against(EWall::Right, TEXT("TimberBed"), -206.0, 30.f, 2.f, 1.f);
	const FSpot Stand = Room.Against(EWall::Right, TEXT("Nightstand"), -122.0, 30.f, 2.f, 0.95f);
	Room.PutOn(Stand, TEXT("OilLamp"), FVector(4.f, 4.f, 58.9f), 0.f, 0.8f);
	Room.PutOn(Stand, TEXT("BookPile"), FVector(-12.f, -10.f, 58.9f), 80.f, 0.66f);
	Room.Stand(TEXT("RugB"), 300.0, -176.0, 4.f, 0.96f);
	const FSpot Books = Room.Against(EWall::Right, TEXT("BookCase"), 314.0, 40.f, 2.f, 0.94f);
	for (int32 Shelf = 0; Shelf < 5; ++Shelf)
	{
		const TCHAR* const Rows[] = { TEXT("Books1"), TEXT("Books0"), TEXT("Books2") };
		Room.PutOn(Books, Rows[Shelf % 3], FVector(Shelf % 3 == 1 ? 0.f : (Shelf % 2 ? 14.f : -12.f), 1.f, 62.f + 26.4f * Shelf), 0.f, 0.84f);
	}
	Room.Against(EWall::Front, TEXT("Clock"), 171.0, 30.f, 2.f, 0.94f);
	Room.Stand(TEXT("Trunk"), Inner.Max.X - 238.0, -262.0, YawTo(EWall::Front) + 4.f);
	Room.Stand(TEXT("Stool"), Inner.Min.X + 112.0, Inner.Min.Y + 30.0, 200.f, 0.84f);
	Room.Put(TEXT("Boots"), FVector(-246.0, Inner.Min.Y + 24.0, 0.0), FRotator(0.f, YawTo(EWall::Front) + 14.f, 0.f), 0.8f, FLinearColor(0.8f, 0.72f, 0.66f));
	Room.Put(TEXT("Boots"), FVector(-206.0, Inner.Min.Y + 26.0, 0.0), FRotator(0.f, YawTo(EWall::Front) - 6.f, 0.f));
	Room.Hang(EWall::Right, TEXT("Picture2"), 84.0, 170.f);
	Room.Hang(EWall::Right, TEXT("Picture1"), 158.0, 166.f);
	Room.Hang(EWall::Right, TEXT("Picture3"), -206.0, 182.f);
	Room.Hang(EWall::Front, TEXT("CoatRailB"), -181.0, 178.f);
	Room.DirtAlongWalls(0.55f);
	Room.Dirt(FVector2D(0.0, -210.0), FVector2D(60.0, 130.0), 0.6f, 90.f);
	Room.Dirt(FVector2D(-430.0, -20.0), FVector2D(30.0, 170.0), 0.5f, 70.f);
	Room.Finish();
	return true;
}

bool IronveilMapRooms::Cottage(FIronveilMapKit& Kit, const FRoomSpace& Place)
{
	using namespace IronveilMapRoomsDetail;
	FRoomSet Room(Kit, Place, Place.Inner.GetCenter().X < -60.0 ? TEXT("CottageA") : (Place.Inner.GetCenter().X > 60.0 ? TEXT("CottageB") : TEXT("Cottage")));
	const FBox2D& Inner = Place.Inner;
	Kitchen(Room, EWall::Left, 74.0, -1.0, true);
	Crockery(Room, Room.Against(EWall::Left, TEXT("Hutch"), Inner.Min.Y + 48.0, 40.f, 2.f, 0.84f), 0.84f, 55);
	{
		const FSpot Table = Room.Stand(TEXT("RoundTable"), Inner.Min.X + 196.0, 66.0, 20.f, 1.08f, FLinearColor(0.9f, 0.86f, 0.8f));
		Room.Tuck(Table, TEXT("ChairWhite"), FVector2D(0.0, 62.0), -6.f);
		Room.Tuck(Table, TEXT("ChairWhite"), FVector2D(-54.0, -30.0), 118.f);
		Room.PutOn(Table, TEXT("PlantPot"), FVector(4.f, 7.f, 80.6f), 110.f, 0.9f);
		Room.PutOn(Table, TEXT("Newspaper"), FVector(-2.f, -23.f, 80.6f), 192.f, 0.86f);
	}
	// The stove between the back windows, its flue into the chimney breast over the ceiling.
	StoveWithFlue(Kit, Room, Place, EWall::Back, 0.0, Place.Height + 6.f, TEXT("LogBasket"));
	Room.Against(EWall::Right, TEXT("Bed"), -118.0, 30.f, 2.f, 1.f, FLinearColor(0.94f, 0.92f, 0.9f));
	Room.PutOn(Room.Against(EWall::Right, TEXT("Nightstand"), -36.0, 30.f, 2.f, 0.9f), TEXT("TableLamp"), FVector(0.f, 4.f, 56.f), 0.f, 0.84f);
	Room.Stand(TEXT("RugB"), Inner.Max.X - 158.0, 84.0, 90.f, 1.1f);
	const FSpot Day = Room.Against(EWall::Right, TEXT("DayBed"), 88.0, 30.f, 3.f, 0.9f, FLinearColor(0.86f, 0.83f, 0.78f));
	Cushion(Room, Day, TEXT("CushionRed"), -40.0, 18.0, 45.f, 7.f);
	// Whoever lives here sews: the machine stands where the light from both windows falls, cover in the middle of the floor.
	const FSpot Sewing = Room.Stand(TEXT("SewingTable"), 62.0, 46.0, YawTo(EWall::Left), 1.05f);
	Room.PutOn(Sewing, TEXT("BookPile"), FVector(-38.f, 8.f, 78.8f), 6.f, 0.8f);
	Room.Tuck(Sewing, TEXT("Stool"), FVector2D(8.0, -58.0), 12.f, 0.84f);
	Room.Hang(EWall::Right, TEXT("Picture0"), 86.0, 172.f);
	Room.Hang(EWall::Right, TEXT("Picture3"), -118.0, 184.f);
	Room.Put(TEXT("CoatRailC"), FVector(Inner.Min.X + 104.0, Inner.Min.Y + 0.6, 170.0), FRotator(0.f, YawTo(EWall::Front), 0.f));
	// At the bed's foot, its lid toward the room: the walls are taken up by windows and the way in.
	Room.Stand(TEXT("Hamper"), Inner.Max.X - 236.0, -118.0, YawTo(EWall::Right) + 3.f, 0.94f);
	Room.Put(TEXT("Boots"), FVector(Inner.Min.X + 66.0, Inner.Min.Y + 26.0, 0.0), FRotator(0.f, YawTo(EWall::Front) + 9.f, 0.f), 0.94f);
	Room.Put(TEXT("Basket"), FVector(Inner.Min.X + 104.0, Inner.Min.Y + 22.0, 0.0), FRotator(0.f, -30.f, 0.f), 0.86f);
	Lamp(Room, Place, Inner.GetCenter().X, 10.0, TEXT("HomeLampC"));
	Room.DirtAlongWalls(0.5f);
	Room.Dirt(FVector2D(-80.0, -170.0), FVector2D(50.0, 110.0), 0.55f, 80.f);
	Room.Finish();
	return true;
}

bool IronveilMapRooms::Barn(FIronveilMapKit& Kit, const FRoomSpace& Place)
{
	using namespace IronveilMapRoomsDetail;
	FRoomSet Room(Kit, Place, TEXT("Barn"));
	const FBox2D& Inner = Place.Inner;
	const FMapFrame Ground = Place.Frame.Child(FVector(0.0, 0.0, Place.FloorZ), 0.f);
	FRandomStream Random(81);
	auto Bale = [&](const FSpot& Foot, double X, double Y, double Z, float Turn)
	{
		const float Shade = Random.FRandRange(0.8f, 1.f);
		Room.PutOn(Foot, TEXT("StrawBale"), FVector(X, Y, Z), (Random.FRand() < 0.5f ? 0.f : 180.f) + Turn + Random.FRandRange(-3.f, 3.f), 1.f, FLinearColor(Shade, Shade, Shade));
	};
	{
		// Straw in the back corner beside the back door, laid in steps a player climbs: three bales deep, the upper courses drawn in.
		const FSpot Foot{ true, FVector2D(Inner.Min.X + 78.0, Inner.Max.Y - 146.0), YawTo(EWall::Left) };
		for (int32 Course = 0; Course < 4; ++Course)
		{
			for (int32 Row = FMath::Max(0, Course - 1); Row < 3; ++Row)
			{
				for (int32 Along = 0; Along < (Course == 3 ? 2 : 3); ++Along)
				{
					// Shut in on every side by the others.
					if (Course < 2 && Row > 0 && Along == 1)
					{
						continue;
					}
					Bale(Foot, -93.0 + Along * 93.0 + (Course % 2) * 8.0, -50.0 + Row * 49.0, 1.0 + Course * 37.0, 0.f);
				}
			}
		}
		const FMapFrame Stack = Ground.Child(FVector(Foot.At, 0.0), Foot.Yaw);
		Room.Block(Foot, FVector2D(142.0, 75.0), 74.f);
		Kit.Solid(Stack, FVector(4.0, 24.0, 92.5), FVector(284.0, 98.0, 37.0), FQuat::Identity, EMapCull::Prop);
		Kit.Solid(Stack, FVector(-40.0, 48.0, 129.5), FVector(190.0, 50.0, 37.0), FQuat::Identity, EMapCull::Prop);
		// Three more by the front door's wall, chest-high for whoever comes in.
		const FSpot Low{ true, FVector2D(Inner.Max.X - 62.0, Inner.Min.Y + 84.0), 0.f };
		for (int32 Index = 0; Index < 5; ++Index)
		{
			Bale(Low, Index == 4 ? 6.0 : 0.0, Index == 4 ? 4.0 : (Index % 2 ? 26.0 : -26.0), 1.0 + (Index / 2) * 37.0, Index == 4 ? 84.f : 0.f);
		}
		Room.Block(Low, FVector2D(48.0, 52.0), 76.f);
		Room.Dirt(FVector2D(Inner.Min.X + 210.0, 200.0), FVector2D(60.0, 120.0), 0.6f, 80.f);
	}
	{
		// A pen in the front corner, posts and rails to see and shoot between, its way in left open.
		const double Right = Inner.Min.X + 214.0;
		const double Back = -134.0;
		auto Post = [&](double X, double Y) { Kit.Box(Ground, EMapSurface::Wood, FVector(X, Y, 68.0), FVector(13.0, 13.0, 136.0), FQuat::Identity, EMapCollision::Block, EMapCull::Prop); };
		Post(Right, Inner.Min.Y + 8.0);
		Post(Right, (Inner.Min.Y + Back) * 0.5);
		Post(Right, Back);
		Post(Inner.Min.X + 104.0, Back);
		Post(Inner.Min.X + 8.0, Back);
		for (const double Z : { 34.0, 74.0, 114.0 })
		{
			Kit.Box(Ground, EMapSurface::BoardGrey, FVector(Right + 8.0, (Inner.Min.Y + Back) * 0.5, Z), FVector(3.2, Back - Inner.Min.Y, 15.0), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			Kit.Box(Ground, EMapSurface::BoardGrey, FVector(Inner.Min.X + 56.0, Back + 8.0, Z + 1.0), FVector(112.0, 3.2, 15.0), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		const FSpot Loose{ true, FVector2D(Inner.Min.X + 62.0, Inner.Min.Y + 60.0), 6.f };
		Bale(Loose, 0.0, 0.0, 1.0, 0.f);
		Bale(Loose, 6.0, 4.0, 38.0, 12.f);
		Room.Block(Loose, FVector2D(47.0, 26.0), 74.f);
		Room.Dirt(FVector2D(Inner.Min.X + 105.0, Inner.Min.Y + 150.0), FVector2D(80.0, 120.0), 0.8f, 60.f);
	}
	Room.PutOn(BenchAndTools(Room, EWall::Back, 226.0, 1.f, 20.f), TEXT("Lantern"), FVector(17.f, 22.f, 88.f), 20.f);
	Room.PutOn(Room.Against(EWall::Back, TEXT("ToolChest"), Inner.Max.X - 48.0, 40.f, 4.f, 1.2f, FLinearColor(0.72f, 0.7f, 0.7f)), TEXT("OilTin"), FVector(10.f, 0.f, 34.f), 8.f);
	Room.Against(EWall::Back, TEXT("BarrelStove"), -168.0, 40.f, 12.f, 1.05f);
	Room.PutOn(Room.Stand(TEXT("ToolCart"), 316.0, 176.0, 62.f, 0.92f), TEXT("ToolBox"), FVector(14.f, 4.f, 82.f), 18.f);
	Loaded(Room, Room.Against(EWall::Right, TEXT("SteelShelves"), 186.0, 40.f, 3.f, 1.05f), 83);
	Loaded(Room, Room.Against(EWall::Right, TEXT("SteelShelves"), 306.0, 40.f, 3.f, 1.05f), 84);
	Sacks(Room, -120.0, 60.0, 8.f, 5, 85);
	Sacks(Room, -236.0, -36.0, -14.f, 3, 86);
	Room.Stand(TEXT("HandTruck"), -20.0, -40.0, 200.f);
	Room.Stand(TEXT("Pail"), Inner.Min.X + 246.0, -176.0, 160.f);
	Room.Put(TEXT("RopeCoil"), FVector(Inner.Max.X - 44.0, Inner.Min.Y + 176.0, 0.0), FRotator(0.f, 200.f, 0.f));
	Room.Put(TEXT("PaintTins"), FVector(Inner.Max.X - 118.0, Inner.Max.Y - 24.0, 0.0), FRotator(0.f, 8.f, 0.f));
	Cartons(Room, 132.0, -150.0, 24.f, 3);
	{
		const FSpot Crates = Room.Stand(TEXT("SlatCrate"), -190.0, -300.0, 12.f, 1.3f);
		Room.PutOn(Crates, TEXT("SlatCrate"), FVector(4.f, 48.f, 0.f), 6.f, 1.3f);
		Room.PutOn(Crates, TEXT("SlatCrate"), FVector(2.f, 24.f, 39.f), -9.f, 1.3f);
		Room.PutOn(Crates, TEXT("PlasticCrate"), FVector(-2.f, 26.f, 78.f), 14.f, 1.2f);
		if (Crates)
		{
			Room.Block(FSpot{ true, FVector2D(Crates.On(2.0, 24.0, 0.0)), Crates.Yaw }, FVector2D(35.0, 48.0), 78.f);
		}
	}
	{
		// Overhead the boards of a loft on their beams: a plastered ceiling belongs to a house.
		constexpr double Beams = 5.0;
		Kit.Box(Ground, EMapSurface::WoodDark, FVector(Inner.GetCenter(), Place.Height - 1.5), FVector(Inner.GetSize(), 2.0), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		for (double Beam = 0.5; Beam < Beams; Beam += 1.0)
		{
			Kit.Box(Ground, EMapSurface::Wood, FVector(FMath::Lerp(Inner.Min.X, Inner.Max.X, Beam / Beams), Inner.GetCenter().Y, Place.Height - 13.0), FVector(17.0, Inner.GetSize().Y, 23.0),
				FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		}
		for (const double Side : { -1.0, 1.0 })
		{
			// The plate that carries them along each long wall.
			Kit.Box(Ground, EMapSurface::Wood, FVector(Inner.GetCenter().X, Side > 0.0 ? Inner.Max.Y - 6.0 : Inner.Min.Y + 6.0, Place.Height - 31.0), FVector(Inner.GetSize().X, 12.0, 14.0),
				FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		}
		Lamp(Room, Place, -280.0, 30.0, TEXT("ShopLamp"));
		Lamp(Room, Place, 280.0, 30.0, TEXT("ShopLamp"));
	}
	// Tools leant on the wall between the straw and the window.
	Room.Put(TEXT("Spade"), FVector(Inner.Max.X - 14.0, -196.0, 0.f), FRotator(0.f, -90.f, 10.f), 1.05f);
	Room.Put(TEXT("Broom"), FVector(Inner.Max.X - 36.0, -156.0, 0.f), FRotator(0.f, YawTo(EWall::Right), 0.f), 1.2f);
	Room.Put(TEXT("Sledge"), FVector(Inner.Max.X - 14.0, -226.0, 0.f), FRotator(0.f, -96.f, 11.f));
	Room.Put(TEXT("WateringCan"), FVector(Inner.Max.X - 40.0, -250.0, 0.f), FRotator(0.f, 30.f, 0.f), 1.6f);
	Room.DirtAlongWalls(0.8f);
	Room.Dirt(FVector2D(-250.0, -330.0), FVector2D(190.0, 70.0), 0.75f, 110.f);
	Room.Dirt(FVector2D(120.0, -40.0), FVector2D(260.0, 60.0), 0.6f, 130.f);
	Room.Dirt(FVector2D(230.0, 260.0), FVector2D(120.0, 60.0), 0.7f, 70.f);
	Room.Dirt(FVector2D(400.0, -280.0), FVector2D(70.0, 110.0), 0.7f, 90.f);
	Room.Finish();
	return true;
}

bool IronveilMapRooms::Garage(FIronveilMapKit& Kit, const FRoomSpace& Place)
{
	using namespace IronveilMapRoomsDetail;
	FRoomSet Room(Kit, Place, TEXT("Garage"));
	const FBox2D& Inner = Place.Inner;
	Room.PutOn(BenchAndTools(Room, EWall::Left, 70.0, 0.95f, 60.f), TEXT("PaintTins"), FVector(15.f, 21.f, 83.6f), 12.f, 0.86f);
	Room.Stand(TEXT("RopeCoil"), Inner.Max.X - 34.0, -44.0, 70.f);
	Room.Stand(TEXT("Pail"), Inner.Max.X - 30.0, -92.0, 210.f);
	Loaded(Room, Room.Against(EWall::Right, TEXT("SteelShelves"), 40.0, 60.f, 3.f), 87);
	Room.PutOn(Room.Against(EWall::Back, TEXT("ToolChest"), Inner.Min.X + 50.0, 60.f, 4.f, 1.1f, FLinearColor(0.6f, 0.66f, 0.72f)), TEXT("OilTin"), FVector(6.f, 0.f, 31.f));
	Cartons(Room, Inner.Max.X - 76.0, Inner.Max.Y - 40.0, 4.f, 3);
	Sacks(Room, Inner.Min.X + 62.0, Inner.Min.Y + 84.0, 84.f, 3, 88);
	Room.Stand(TEXT("ShopStool"), -120.0, 96.0, 18.f, 1.1f);
	Lamp(Room, Place, Inner.GetCenter().X, Inner.GetCenter().Y, TEXT("ShopLamp"));
	Room.Put(TEXT("Broom"), FVector(Inner.Max.X - 34.0, 128.0, 0.f), FRotator(0.f, YawTo(EWall::Right), 0.f), 1.15f);
	Room.DirtAlongWalls(0.75f);
	Room.Dirt(FVector2D(-40.0, -20.0), FVector2D(70.0, 60.0), 0.75f, 60.f);
	Room.Finish();
	return true;
}

bool IronveilMapRooms::Workshop(FIronveilMapKit& Kit, const FRoomSpace& Place)
{
	using namespace IronveilMapRoomsDetail;
	FRoomSet Room(Kit, Place, TEXT("Workshop"));
	const FBox2D& Inner = Place.Inner;
	// The joiner's bench out in the floor, tools on the wall between the windows, boards and stores round the walls.
	const FSpot Bench = Room.Stand(TEXT("WorkBench"), -44.0, 24.0, 4.f, 1.05f);
	Room.PutOn(Bench, TEXT("Vice"), FVector(-80.f, -14.f, 92.4f));
	Room.PutOn(Bench, TEXT("Saw"), FVector(20.f, 2.f, 93.f), 66.f);
	Room.Put(TEXT("Hammer"), Bench.On(-18.0, 12.0, 94.0), FRotator(0.f, Bench.Yaw + 66.f, 90.f));
	Room.PutOn(Bench, TEXT("ToolBox"), FVector(74.f, 8.f, 92.4f), -16.f);
	Room.PutOn(Bench, TEXT("ScrewJars"), FVector(-34.f, 26.f, 92.4f), -3.f);
	ToolWall(Room, FSpot{ true, FVector2D(0.0, Inner.Max.Y - 0.6), 0.f }, 160.f);
	Room.PutOn(Room.Against(EWall::Left, TEXT("OfficeDesk"), -56.0, 60.f, 4.f, 0.86f, FLinearColor(0.84f, 0.86f, 0.84f)), TEXT("PaperCrate"), FVector(44.f, 4.f, 67.6f), 10.f, 0.7f);
	Room.Stand(TEXT("PaintTins"), Inner.Max.X - 26.0, 176.0, 100.f);
	Room.Stand(TEXT("RopeCoil"), Inner.Max.X - 40.0, -110.0, 15.f);
	Room.Put(TEXT("Lantern"), Bench.On(48.0, 24.0, 92.4), FRotator(0.f, 40.f, 0.f));
	Loaded(Room, Room.Against(EWall::Right, TEXT("SteelShelves"), -20.0, 40.f, 3.f), 88);
	Loaded(Room, Room.Against(EWall::Right, TEXT("SteelShelves"), 94.0, 40.f, 3.f), 89);
	Room.PutOn(Room.Against(EWall::Left, TEXT("ToolChest"), 86.0, 40.f, 4.f, 1.15f, FLinearColor(0.66f, 0.7f, 0.62f)), TEXT("OilTin"), FVector(0.f, 0.f, 33.f), 14.f);
	Room.Stand(TEXT("ShopStool"), 20.0, -70.0, 18.f, 1.1f);
	Lamp(Room, Place, -44.0, 24.0, TEXT("ShopLamp"));
	Cartons(Room, Inner.Min.X + 40.0, Inner.Min.Y + 60.0, 92.f, 2);
	{
		// Planks on edge against the front wall, behind the shut doors.
		const FMapFrame Ground = Place.Frame.Child(FVector(0.0, 0.0, Place.FloorZ), 0.f);
		FRandomStream Random(90);
		for (int32 Plank = 0; Plank < 5; ++Plank)
		{
			const double Tall = Random.FRandRange(150.f, 215.f);
			Kit.Box(Ground, Plank % 2 ? EMapSurface::Wood : EMapSurface::BoardNatural, FVector(Inner.Min.X + 118.0 + Plank * 21.0, Inner.Min.Y + 15.0, Tall * 0.5 - 1.0), FVector(18.0, 2.6, Tall),
				FQuat(FVector::ForwardVector, FMath::DegreesToRadians(6.5)), EMapCollision::None, EMapCull::Prop);
		}
	}
	Room.Put(TEXT("Broom"), FVector(Inner.Min.X + 38.0, 146.0, 0.f), FRotator(0.f, YawTo(EWall::Left), 0.f), 1.2f);
	Room.Put(TEXT("Sledge"), FVector(Inner.Min.X + 14.0, 178.0, 0.f), FRotator(0.f, 92.f, 11.f));
	Room.DirtAlongWalls(0.75f);
	Room.Dirt(FVector2D(-40.0, -40.0), FVector2D(110.0, 40.0), 0.65f, 80.f);
	Room.Finish();
	return true;
}
