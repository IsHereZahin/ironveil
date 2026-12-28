#include "UI/IronveilTouchRules.h"

#include "UI/IronveilHUDWidget.h"

#define LOCTEXT_NAMESPACE "IronveilTouchRules"

namespace IronveilTouchRulesDetail
{
	using EControl = EIronveilTouchControl;
	using EShow = EIronveilTouchShow;

	/** Reload's line turns amber from this share of a magazine down. */
	constexpr float LowMagazine = 0.25f;
	/** The heal button asks for a press from this share of health down. */
	constexpr float LowHealth = 0.3f;
	constexpr float FullHealth = 0.999f;

	/** What the body and its hands are free for: every rule below starts from one of these. */
	struct FMoment
	{
		/** A screen lies over the match, or the match itself moves the player: the layer is away. */
		bool bAway = false;
		bool bWaiting = false;
		/** On the feet, or lying down by choice, with nobody to look after. */
		bool bUp = false;
		/** And in a match to fight in. */
		bool bHands = false;
		/** And not looking through a lens, where the view needs the room. */
		bool bHandsAndView = false;
	};

	FMoment ReadMoment(const FIronveilHUDViewData& Data)
	{
		FMoment Moment;
		Moment.bAway = Data.bViewCovered || Data.bLootOpen || Data.Departure == EIronveilDeparturePhase::Boarding;
		Moment.bWaiting = Data.Departure == EIronveilDeparturePhase::Waiting;
		// Once the match is decided there is nothing left to do but walk, until the results come.
		Moment.bUp = !Moment.bAway && !Data.bMatchOver && Data.bAlive && !Data.bKnockedDown && !Data.bReviving && Data.DropStage == EIronveilDropStage::None;
		Moment.bHands = Moment.bUp && !Moment.bWaiting;
		Moment.bHandsAndView = Moment.bHands && !Data.bThroughLens;
		return Moment;
	}

	FIronveilTouchState Seen(bool bLit = false)
	{
		FIronveilTouchState State;
		State.Show = EShow::Shown;
		State.bLit = bLit;
		return State;
	}

	/** A dimmed control shows neither what is on nor a warning: it has nothing to offer. */
	void Dim(FIronveilTouchState& State, const FText& Reason = FText::GetEmpty())
	{
		State.Show = EShow::Dimmed;
		State.bLit = false;
		State.bWarning = false;
		State.Reason = Reason;
	}

	bool HasRounds(const FIronveilWeaponSlotView& Weapon)
	{
		return Weapon.MagazineAmmo > 0 || Weapon.ReserveAmmo > 0;
	}

	bool IsOutOfRounds(const FIronveilHUDViewData& Data)
	{
		return Data.bHasWeapon && Data.MagazineAmmo <= 0 && Data.ReserveAmmo <= 0;
	}

	FIronveilTouchState RuleStick(const FIronveilHUDViewData& Data, const FMoment& Moment)
	{
		// A screen over the match takes every finger as it opens (UTouchHUDWidget::ReleaseAll), the stick's as well.
		if (!Data.bAlive || Moment.bAway)
		{
			return FIronveilTouchState();
		}
		FIronveilTouchState State = Seen();
		if (Data.DropStage == EIronveilDropStage::Aboard)
		{
			// It takes the thumb already: the fall is steered from the first moment out of the door.
			State.Show = EShow::Unseen;
		}
		else if (Data.bReviving || Data.bBlownOver)
		{
			State.Show = EShow::Dimmed;
		}
		return State;
	}

	void RuleMovement(const FIronveilHUDViewData& Data, const FMoment& Moment, FIronveilTouchStates& States)
	{
		if (!Moment.bUp)
		{
			return;
		}
		const FText TooDeep = LOCTEXT("TooDeep", "Not in water");
		States[EControl::Jump] = Seen(Data.bCanVault);
		States[EControl::Crouch] = Seen(Data.bCrouched);
		if (Data.bNoRoomToStand)
		{
			// Asked for already: the body gets up by itself as soon as it can.
			const FText NoRoom = LOCTEXT("NoRoom", "Can't stand");
			Dim(States[EControl::Crouch], NoRoom);
			if (!Data.bCanVault)
			{
				Dim(States[EControl::Jump], NoRoom);
			}
		}
		if (!Data.bThroughLens)
		{
			States[EControl::Sprint] = Seen(Data.bSprintAsked);
			if (Data.bWading)
			{
				Dim(States[EControl::Sprint], TooDeep);
			}
		}
		if (!Moment.bWaiting)
		{
			States[EControl::Prone] = Seen(Data.bProne);
			if (Data.bWading && !Data.bProne)
			{
				Dim(States[EControl::Prone], TooDeep);
			}
		}
	}

	void RuleWeapon(const FIronveilHUDViewData& Data, const FMoment& Moment, bool bLeftFireButton, FIronveilTouchStates& States)
	{
		if (!Moment.bHands)
		{
			return;
		}
		if (Data.WeaponSlots[0].bCarried || Data.WeaponSlots[1].bCarried)
		{
			// With the hands free a press draws the weapon and fires it.
			FIronveilTouchState& Fire = States[EControl::Fire];
			Fire = Seen();
			if (IsOutOfRounds(Data))
			{
				Dim(Fire, LOCTEXT("NoRounds", "No rounds"));
			}
			if (bLeftFireButton)
			{
				States[EControl::LeftFire] = Fire;
			}
		}
		if (!Data.bHasWeapon)
		{
			return;
		}
		States[EControl::Scope] = Seen(Data.bAiming);
		if (Data.bThrowAiming)
		{
			// Its place is the throw's way out (RuleItems).
			return;
		}
		FIronveilTouchState& Reload = States[EControl::Reload];
		Reload = Seen();
		if (Data.bReloading)
		{
			Reload.Progress = Data.ReloadProgress;
		}
		else if (Data.MagazineAmmo >= Data.MagazineSize)
		{
			Dim(Reload, LOCTEXT("MagazineFull", "Magazine full"));
		}
		else if (Data.ReserveAmmo <= 0)
		{
			Dim(Reload, LOCTEXT("NoSpareRounds", "No spare rounds"));
		}
		else if (Data.bWeaponDrawing)
		{
			Dim(Reload);
		}
		else
		{
			Reload.bCalling = Data.MagazineAmmo <= 0;
			Reload.bWarning = !Reload.bCalling && Data.MagazineAmmo <= Data.MagazineSize * LowMagazine;
		}
	}

	void RuleItems(const FIronveilHUDViewData& Data, const FMoment& Moment, FIronveilTouchStates& States)
	{
		if (!Moment.bHands)
		{
			return;
		}
		if (Data.bThrowAiming)
		{
			// Lit from the first moment: it is the way out, and must not pass for one of the white buttons round it.
			States[EControl::CancelThrow] = Seen(/*bLit*/ true);
		}
		if (!Moment.bHandsAndView)
		{
			return;
		}
		States[EControl::Backpack] = Seen();
		if (Data.Throwables > 0)
		{
			States[EControl::Grenade] = Seen(Data.bThrowAiming);
			if (Data.NextThrowGlyph && !Data.bThrowAiming)
			{
				States[EControl::NextThrow] = Seen();
			}
		}
		if (Data.HealingItems <= 0 && !Data.bHealing)
		{
			return;
		}
		FIronveilTouchState& Heal = States[EControl::Heal];
		Heal = Seen();
		if (Data.bHealing)
		{
			Heal.Progress = Data.HealingProgress;
		}
		else if (!Data.bHealUseful)
		{
			Dim(Heal, IronveilTouchRules::GetHealRefusal(Data.HealthNormalized));
		}
		else
		{
			Heal.bCalling = Data.HealthNormalized <= LowHealth;
		}
		// Cancel stands where they would.
		if (Data.OtherHeals.Num() > 0 && !Data.bScoreboardShown && !Data.bThrowAiming)
		{
			States[EControl::HealChoices] = Seen();
		}
	}

	/** Zoom and Interact share a place: whichever is there keeps the other away. */
	void RuleContext(const FIronveilHUDViewData& Data, const FMoment& Moment, FIronveilTouchStates& States)
	{
		if (Moment.bHands && Data.bThrowAiming)
		{
			return;
		}
		if (Moment.bHands && Data.bScoped && Data.bScopeCanZoom)
		{
			States[EControl::Zoom] = Seen();
			return;
		}
		const bool bStops = Data.Interaction == EIronveilInteraction::StopRevive;
		const bool bThere = !Moment.bAway && !Moment.bWaiting && (!Data.bMatchOver || bStops) && Data.bAlive && !Data.bKnockedDown && Data.DropStage == EIronveilDropStage::None;
		if (!bThere || Data.Interaction == EIronveilInteraction::None || (Data.bReviving && !bStops))
		{
			return;
		}
		FIronveilTouchState& Interact = States[EControl::Interact];
		Interact = Seen();
		Interact.bCalling = Data.Interaction == EIronveilInteraction::Revive;
		Interact.Progress = bStops ? Data.ReviveProgress : -1.f;
	}

	void RuleStrip(const FIronveilHUDViewData& Data, const FMoment& Moment, FIronveilTouchStates& States)
	{
		// A long scoreboard lies where they stand.
		if (Data.bScoreboardLow || Moment.bAway || Moment.bWaiting || Data.bMatchOver || !Data.bAlive || Data.bKnockedDown)
		{
			return;
		}
		States[EControl::Vitals] = Seen();
		if (!Moment.bHands)
		{
			return;
		}
		const EControl Cards[] = { EControl::PrimaryCard, EControl::SidearmCard };
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Cards); ++Index)
		{
			const FIronveilWeaponSlotView& Weapon = Data.WeaponSlots[Index];
			const bool bHelps = Weapon.bCarried && !Weapon.bActive && IsOutOfRounds(Data) && HasRounds(Weapon);
			// A lens leaves room for the weapon in hand, and for the other one only when that is the way on.
			if (Weapon.bCarried && (Weapon.bActive || bHelps || !Data.bThroughLens))
			{
				FIronveilTouchState& Card = States[Cards[Index]];
				Card = Seen(Weapon.bActive);
				Card.bCalling = bHelps;
			}
		}
	}

	void RuleScreen(const FIronveilHUDViewData& Data, const FMoment& Moment, FIronveilTouchStates& States)
	{
		// What nobody sees yet, while the screen comes up out of the cloud, takes no touch.
		if (Moment.bAway || !Data.bScreenUp)
		{
			return;
		}
		if (!Moment.bWaiting)
		{
			// Before the flight the opening's screen has the map and the menu (UDepartureWidget).
			States[EControl::System] = Seen(Data.bScoreboardShown);
			States[EControl::MapTap] = Seen();
		}
		if (Data.bSpectating && Data.SpectateCount > 1 && !Data.bMatchOver)
		{
			States[EControl::Arrows] = Seen();
		}
		if (!Data.bAlive && Data.bMatchRunning && !Data.bMatchOver)
		{
			States[EControl::Leave] = Seen();
		}
	}

	/** Thrown by a blast, the body answers nothing for a moment: what the hands and legs do stays in its place, but pale. */
	void DimWhileBlownOver(FIronveilTouchStates& States)
	{
		for (const EControl Control : { EControl::Sprint, EControl::Fire, EControl::LeftFire, EControl::Scope, EControl::Zoom, EControl::Jump,
			EControl::Crouch, EControl::Prone, EControl::Reload, EControl::Heal, EControl::Grenade, EControl::NextThrow, EControl::PrimaryCard, EControl::SidearmCard })
		{
			if (States[Control].IsSeen())
			{
				States[Control].bCalling = false;
				Dim(States[Control]);
			}
		}
	}

	/**
	 * Two buttons that beat at once ask for nothing: the first of these that calls keeps its call, and another one only warns.
	 * So do all of them while a throw is aimed, which has a call of its own: letting go over Cancel (UTouchHUDWidget::UpdateThrow).
	 */
	void KeepOneCall(const FIronveilHUDViewData& Data, FIronveilTouchStates& States)
	{
		bool bCalled = Data.bThrowAiming;
		for (const EControl Control : { EControl::Interact, EControl::Drop, EControl::OpenCanopy, EControl::Reload, EControl::PrimaryCard, EControl::SidearmCard, EControl::Heal })
		{
			FIronveilTouchState& State = States[Control];
			State.bWarning |= State.bCalling && bCalled;
			State.bCalling &= !bCalled;
			bCalled |= State.bCalling;
		}
	}
}

FIronveilTouchState IronveilTouchRules::EvaluateDrop(const FIronveilHUDViewData& Data)
{
	using namespace IronveilTouchRulesDetail;

	if (!Data.bAlive || !IsOverTheLand(Data.DropStage) || Data.DropCaption.IsEmpty())
	{
		return FIronveilTouchState();
	}
	FIronveilTouchState State = Seen(Data.bDropHeld);
	State.bCalling = Data.bDropCalls && Data.DropWait <= 0;
	if (Data.DropWait > 0)
	{
		// The seconds left stand on it, which says why.
		Dim(State);
	}
	return State;
}

FIronveilTouchState IronveilTouchRules::EvaluateOpenCanopy(const FIronveilHUDViewData& Data)
{
	using namespace IronveilTouchRulesDetail;

	FIronveilTouchState State;
	if (Data.bAlive && Data.DropStage == EIronveilDropStage::FreeFall && Data.bCanOpenCanopy)
	{
		State = Seen();
		State.bCalling = true;
	}
	return State;
}

FText IronveilTouchRules::GetHealRefusal(float HealthNormalized)
{
	return HealthNormalized >= IronveilTouchRulesDetail::FullHealth ? LOCTEXT("HealthFull", "Health is full") : LOCTEXT("HealsNoFurther", "Heals no further");
}

FIronveilTouchStates IronveilTouchRules::Evaluate(const FIronveilHUDViewData& Data, bool bLeftFireButton)
{
	using namespace IronveilTouchRulesDetail;

	const FMoment Moment = ReadMoment(Data);
	FIronveilTouchStates States;
	States[EControl::Stick] = RuleStick(Data, Moment);
	RuleMovement(Data, Moment, States);
	RuleWeapon(Data, Moment, bLeftFireButton, States);
	RuleItems(Data, Moment, States);
	RuleContext(Data, Moment, States);
	RuleStrip(Data, Moment, States);
	RuleScreen(Data, Moment, States);
	if (!Moment.bAway)
	{
		States[EControl::Drop] = EvaluateDrop(Data);
		States[EControl::OpenCanopy] = EvaluateOpenCanopy(Data);
	}
	if (Data.bBlownOver)
	{
		DimWhileBlownOver(States);
	}
	KeepOneCall(Data, States);
	return States;
}

#if !UE_BUILD_SHIPPING
const TCHAR* IronveilTouchRules::GetName(EIronveilTouchControl Control)
{
	static const TCHAR* const Names[] = {
		TEXT("stick"), TEXT("sprint"), TEXT("fire"), TEXT("leftfire"), TEXT("scope"), TEXT("zoom"), TEXT("jump"), TEXT("crouch"), TEXT("prone"),
		TEXT("reload"), TEXT("cancelthrow"), TEXT("heal"), TEXT("healchoices"), TEXT("grenade"), TEXT("nextthrow"), TEXT("interact"), TEXT("backpack"),
		TEXT("primary"), TEXT("sidearm"), TEXT("vitals"), TEXT("drop"), TEXT("open"), TEXT("system"), TEXT("map"), TEXT("arrows"), TEXT("leave"),
	};
	static_assert(UE_ARRAY_COUNT(Names) == static_cast<int32>(EIronveilTouchControl::Count), "Every touch control has a name.");
	return Names[static_cast<int32>(Control)];
}

FString IronveilTouchRules::Describe(const FIronveilTouchState& State)
{
	static const TCHAR* const Shows[] = { TEXT("hidden"), TEXT("unseen"), TEXT("dimmed"), TEXT("shown") };
	FString Words = Shows[static_cast<int32>(State.Show)];
	Words += State.bLit ? TEXT(", lit") : TEXT("");
	Words += State.bWarning ? TEXT(", warning") : TEXT("");
	Words += State.bCalling ? TEXT(", calling") : TEXT("");
	if (State.Progress >= 0.f)
	{
		Words += FString::Printf(TEXT(", %d %%"), FMath::RoundToInt(State.Progress * 100.f));
	}
	if (!State.Reason.IsEmpty())
	{
		Words += FString::Printf(TEXT(", '%s'"), *State.Reason.ToString());
	}
	return Words;
}
#endif

#undef LOCTEXT_NAMESPACE
