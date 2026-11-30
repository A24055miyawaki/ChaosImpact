#include "ChaosImpactCollectionBoard.h"
#include "ChaosImpactShop.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "ChaosImpactCharacterPreview.h"

#include "ChaosImpactCharacterRoster.h"
#include "ChaosImpactChargeWidget.h"
#include "ChaosImpactCollectionPaint.h"
#include "ChaosImpactFusion.h"
#include "ChaosImpactHints.h"
#include "ChaosImpactPaint.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactProfileCard.h"
#include "ChaosImpactRecords.h"
#include "ChaosImpactSettings.h"
#include "ChaosImpactSfx.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerState.h"
#include "Input/Events.h"
#include "Layout/Geometry.h"
#include "Rendering/DrawElements.h"

using namespace ChaosImpactPaint;
using ChaosImpactCollectionPaint::EIconKind;
using ChaosImpactCollectionPaint::FIcon;

namespace
{
	const TCHAR* const TabNames[] = {TEXT("プロフィール"), TEXT("実績"), TEXT("キャラ図鑑"), TEXT("ボール図鑑"), TEXT("合体図鑑"), TEXT("ヒストリー"), TEXT("熟練度")};
	const TCHAR* const TabEnglish[] = {TEXT("PROFILE"), TEXT("TROPHY"), TEXT("CHARACTERS"), TEXT("BALLS"), TEXT("FUSION"), TEXT("HISTORY"), TEXT("MASTERY")};
	constexpr int32 HistoryModes = 4;
	const TCHAR* const HistoryModeNames[HistoryModes] = {TEXT("使用率"), TEXT("持った数"), TEXT("当てた数"), TEXT("KO数")};
	const TCHAR* const Groups[] = {TEXT("すべて"), TEXT("対戦"), TEXT("モード"), TEXT("ボール"), TEXT("キャラ"), TEXT("チャレンジ"), TEXT("アドベンチャー"),
		TEXT("図鑑"), TEXT("熟練度")};
	constexpr int32 GroupCount = UE_ARRAY_COUNT(Groups);
	constexpr int32 AchievementRows = 6;
	constexpr int32 ProfileRows = 7;
	const TCHAR* const ProfileLabels[ProfileRows] = {TEXT("アイコン"), TEXT("称号"), TEXT("お気に入り"), TEXT("飾る実績 1"), TEXT("飾る実績 2"),
		TEXT("飾る実績 3"), TEXT("背景")};
	constexpr int32 DexCols = 4;
	constexpr int32 BallCols = 5;
	constexpr int32 MasteryCols = 4;

	bool CbIsAny(const FKey& Key, std::initializer_list<FKey> Keys)
	{
		for (const FKey& One : Keys)
		{
			if (Key == One)
			{
				return true;
			}
		}
		return false;
	}

	/** What each ball does (the 図鑑's line). */
	FString BallText(const EChaosImpactBallType Type)
	{
		switch (Type)
		{
		case EChaosImpactBallType::Normal: return TEXT("どこにでもある、ふつうのボール。まっすぐ飛んで1ダメージ");
		case EChaosImpactBallType::Fire: return TEXT("当たると燃え、落ちた所に炎が残る");
		case EChaosImpactBallType::Ice: return TEXT("落ちた所が凍って滑る。近くにいた相手は氷づけになる");
		case EChaosImpactBallType::Thunder: return TEXT("まっすぐ速く飛び、壁で跳ね返るたびに速くなる。相手に当たると雷");
		case EChaosImpactBallType::Black: return TEXT("落ちた所にブラックホール。まわりの相手を真ん中へ引き寄せる");
		case EChaosImpactBallType::Wind: return TEXT("投げると竜巻になり、前へ進みながら相手を吹き飛ばす");
		case EChaosImpactBallType::Smoke: return TEXT("煙が広がり、中にいる相手は前がほとんど見えなくなる");
		case EChaosImpactBallType::Beam: return TEXT("壁も人もすり抜けるビーム。線の上の相手みんなに当たる");
		case EChaosImpactBallType::Snow: return TEXT("持って歩くほど大きくなる。大きいほど当たりやすく、重くなる");
		case EChaosImpactBallType::Nova: return TEXT("その場で長くためるほど巨大に。ゆっくり飛んで大爆発する");
		case EChaosImpactBallType::Simae: return TEXT("シマエナガの群れが相手を追いかけてつつく。ダッシュで振り落とせる");
		case EChaosImpactBallType::Drive: return TEXT("投げたあと移動の操作で曲げられる。最初に当たった相手ではじける");
		case EChaosImpactBallType::Prison: return TEXT("当たった相手を殻に閉じこめる。閉じこめた相手は投げられる");
		case EChaosImpactBallType::Hook: return TEXT("フックを飛ばし、当てた相手や床のボールを手元へ引き寄せる");
		case EChaosImpactBallType::Anchor: return TEXT("壁や床に打ちこみ、そこまで一気に飛んでいく。ダッシュで止まれる");
		case EChaosImpactBallType::Swap: return TEXT("当てると1ダメージ、相手と自分の場所が入れ替わる");
		case EChaosImpactBallType::Barrier: return TEXT("落ちた所に光の壁が立つ。味方は通れて、敵のボールは止まる");
		case EChaosImpactBallType::Mine: return TEXT("落ちた所に置かれ、相手が近づくと爆発する。ダッシュで逃げられる");
		case EChaosImpactBallType::Heal: return TEXT("落ちた所にハートの回復スポット。乗り続けると1回復");
		default: return FString();
		}
	}

	FString Num(const int64 Value)
	{
		return FText::AsNumber(Value).ToString();
	}

	/** A slanted plate (the menus' look): dark, lit when chosen. */
	void Plate(const FPainter& P, const FBox2D& R, const float Chosen, const FLinearColor& Accent)
	{
		const float X = static_cast<float>(R.Min.X), Y = static_cast<float>(R.Min.Y);
		const float W = static_cast<float>(R.GetSize().X), H = static_cast<float>(R.GetSize().Y);
		P.Box(X + 6.0f, Y + 7.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.4f));
		HudPoly(HudAbove(P, 1), {FVector2D(X, Y), FVector2D(X + W, Y), FVector2D(X + W, Y + H), FVector2D(X, Y + H)},
			MakeFill(FMath::Lerp(FLinearColor(0.07f, 0.09f, 0.18f, 0.96f), Accent * 0.45f + FLinearColor(0.0f, 0.0f, 0.0f, 0.96f), Chosen),
				FLinearColor(0.015f, 0.02f, 0.05f, 0.96f)), 3);
		HudAbove(P, 2).Box(X, Y, 6.0f, H, FMath::Lerp(WithAlpha(Accent, 0.5f), Accent, Chosen));
		if (Chosen > 0.01f)
		{
			HudAbove(P, 2).Outline(X - 3.0f, Y - 3.0f, W + 6.0f, H + 6.0f, WithAlpha(Paper, 0.85f * Chosen), 2.5f);
		}
	}

	/** The icon collection: a row per character (frames なし..カオス) and per ball (なし..ゴールド). */
	struct FIconRow
	{
		EIconKind Kind = EIconKind::Character;
		int32 Index = 0;
		int32 Frames = 5;
		FString Name;
	};
	constexpr int32 IconSections = 3;
	const TCHAR* const IconSectionNames[IconSections] = {TEXT("キャラ"), TEXT("ボール"), TEXT("合体ボール")};
	/** A part of the icon list: every character, every ball; of the 合体ボール only those found (the rest wait in 合体図鑑). */
	TArray<FIconRow> IconRows(const int32 Section)
	{
		TArray<FIconRow> Rows;
		if (Section == 0)
		{
			for (int32 Index = 0; Index < ChaosImpactRecords::CharacterCount(); ++Index)
			{
				Rows.Add({EIconKind::Character, Index, 5, ChaosImpactRoster::Get(Index).Name});
			}
		}
		else if (Section == 1)
		{
			for (const EChaosImpactBallType Type : ChaosImpactRecords::GetDexBalls())
			{
				Rows.Add({EIconKind::Ball, static_cast<int32>(Type), 4, FString::Printf(TEXT("%sボール"), ChaosImpactBallTypes::GetDisplayName(Type))});
			}
		}
		else
		{
			for (int32 Id = 0; Id < ChaosImpactFusion::GetFusionCount(); ++Id)
			{
				const FChaosImpactFusionRecord* F = ChaosImpactRecords::Get().FindFusion(Id);
				if (F && F->Thrown > 0)
				{
					EChaosImpactBallType A, B;
					ChaosImpactFusion::GetFusionPair(Id, A, B);
					Rows.Add({EIconKind::Fusion, Id, 4, ChaosImpactFusion::GetFusionName(A, B)});
				}
			}
		}
		return Rows;
	}
	FIcon IconAt(const FIconRow& Row, const int32 Frame)
	{
		FIcon Icon;
		Icon.Kind = Row.Kind;
		Icon.Index = Row.Index;
		Icon.Frame = Frame;
		return Icon;
	}
	/** Collected: the character met (a ball thrown) and the frame reached once — kept for good, whatever comes after. */
	bool IsIconCollected(const FIcon& Icon)
	{
		const UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
		if (Icon.Kind == EIconKind::Character)
		{
			const FChaosImpactCharacterRecord* C = R.FindCharacter(Icon.Index);
			if (!C || !(C->bMet || C->Matches > 0))
			{
				return false;
			}
		}
		else if (Icon.Kind == EIconKind::Fusion)
		{
			const FChaosImpactFusionRecord* F = R.FindFusion(Icon.Index);
			if (!F || F->Thrown <= 0)
			{
				return false;
			}
		}
		else
		{
			const FChaosImpactBallRecord* B = R.FindBall(static_cast<EChaosImpactBallType>(Icon.Index));
			if (!B || !B->bUsed)
			{
				return false;
			}
		}
		return ChaosImpactCollectionPaint::GetUnlockedFrame(Icon) >= Icon.Frame;
	}
	FString IconName(const FIconRow& Row, const int32 Frame)
	{
		return Frame == 0 ? Row.Name : FString::Printf(TEXT("%s（%sの枠）"), *Row.Name, ChaosImpactCollectionPaint::GetFrameName(Frame));
	}
	/** How a locked icon is collected. */
	FString IconHint(const FIconRow& Row, const int32 Frame)
	{
		static const int32 Levels[5] = {1, 3, 5, 7, 10};
		static const int32 Throws[4] = {1, 10, 100, 500};
		if (Row.Kind == EIconKind::Character)
		{
			return Frame == 0 ? FString(TEXT("試合で自分が使うと手に入る"))
				: FString::Printf(TEXT("%sの熟練度をLv%dにすると手に入る"), *Row.Name, Levels[FMath::Clamp(Frame, 0, 4)]);
		}
		if (Row.Kind == EIconKind::Fusion)
		{
			return Frame == 0 ? FString::Printf(TEXT("%sを一度投げると手に入る"), *Row.Name)
				: FString::Printf(TEXT("%sを%d回投げると手に入る"), *Row.Name, ChaosImpactCollectionPaint::FusionFrameThrows[FMath::Clamp(Frame, 0, 3)]);
		}
		return Frame == 0 ? FString::Printf(TEXT("%sを一度投げると手に入る"), *Row.Name)
			: FString::Printf(TEXT("%sを%d回投げると手に入る"), *Row.Name, Throws[FMath::Clamp(Frame, 0, 3)]);
	}
	void CountIcons(int32& OutCollected, int32& OutAll)
	{
		OutCollected = 0;
		OutAll = ChaosImpactFusion::GetFusionCount() * 4;
		for (int32 Section = 0; Section < IconSections; ++Section)
		{
			for (const FIconRow& Row : IconRows(Section))
			{
				for (int32 Frame = 0; Frame < Row.Frames; ++Frame)
				{
					OutAll += Section < 2 ? 1 : 0;
					OutCollected += IsIconCollected(IconAt(Row, Frame)) ? 1 : 0;
				}
			}
		}
	}
	constexpr int32 IconRowsShown = 5;
	/**
	 * (2026-11-25, the user: not laid out so neatly; one not had is ？？？, its frame too.) The icon list as one run of
	 * cells, six across: every character's and ball's frames, the 合体ボール found.
	 */
	constexpr int32 IconCols = 6;
	struct FIconCell
	{
		FIcon Icon;
		FString Name;
		FString Hint;
	};
	TArray<FIconCell> IconCells(const int32 Section)
	{
		TArray<FIconCell> Out;
		for (const FIconRow& Row : IconRows(Section))
		{
			for (int32 Frame = 0; Frame < Row.Frames; ++Frame)
			{
				Out.Add({IconAt(Row, Frame), IconName(Row, Frame), IconHint(Row, Frame)});
			}
		}
		return Out;
	}

	constexpr int32 ListRowsShown = 7;
	/** ショップ: its two parts' items, and how they are laid out (backgrounds 3 x 3 pictures, 称号 two columns of rows). */
	TArray<const ChaosImpactShop::FItem*> ShopItemsIn(const int32 Section)
	{
		TArray<const ChaosImpactShop::FItem*> Out;
		for (const ChaosImpactShop::FItem& Item : ChaosImpactShop::GetItems())
		{
			if ((Item.Kind == ChaosImpactShop::EKind::Background) == (Section == 0))
			{
				Out.Add(&Item);
			}
		}
		return Out;
	}
	int32 ShopCols(const int32 Section) { return Section == 0 ? 3 : 2; }
	int32 ShopShown(const int32 Section) { return Section == 0 ? 9 : 14; }
	constexpr int32 BgCols = 3;
	constexpr int32 BgRowsShown = 3;
	/** The backgrounds of one part of the 背景 list (all of them, opened or not). */
	TArray<int32> BackgroundsIn(const int32 Section)
	{
		TArray<int32> Out;
		for (int32 Background = 0; Background < ChaosImpactProfileCard::BackgroundCount; ++Background)
		{
			if (ChaosImpactProfileCard::GetBackgroundSection(Background) == Section)
			{
				Out.Add(Background);
			}
		}
		return Out;
	}
	/** The lists' panel over the profile rows (the icon list's too). */
	void PaintPickerPanel(const FPainter& P, const float Rise)
	{
		RoundedBox(P, 888.0f, 218.0f + Rise, 612.0f, 600.0f, 22.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
		RoundedBox(HudAbove(P, 1), 880.0f, 210.0f + Rise, 612.0f, 600.0f, 22.0f, WithAlpha(Gold, 0.85f));
		RoundedBox(HudAbove(P, 2), 883.0f, 213.0f + Rise, 606.0f, 594.0f, 20.0f, FLinearColor(0.03f, 0.04f, 0.09f, 0.98f));
	}
	void PaintCheck(const FPainter& P, const FVector2D& At)
	{
		P.Disc(At, 12.0f, Fire);
		HudAbove(P, 1).Line(At + FVector2D(-6.0, 0.0), At + FVector2D(-1.5, 4.5), Paper, 3.0f);
		HudAbove(P, 1).Line(At + FVector2D(-1.5, 4.5), At + FVector2D(6.0, -5.0), Paper, 3.0f);
	}

	/** The choices of a profile row (each a value written to the records, and how it reads). */
	struct FChoice
	{
		int32 Value = 0;
		FName Id;
		FString Label;
	};

	TArray<FChoice> ProfileChoices(const int32 Row)
	{
		const UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
		TArray<FChoice> Out;
		switch (Row)
		{
		case 0:
		{
			Out.Add({0xFFFF, NAME_None, TEXT("おまかせ（お気に入りの顔）")});
			for (int32 Section = 0; Section < IconSections; ++Section)
			{
				for (const FIconRow& IconRow : IconRows(Section))
				{
					for (int32 Frame = 0; Frame < IconRow.Frames; ++Frame)
					{
						const FIcon Icon = IconAt(IconRow, Frame);
						if (IsIconCollected(Icon))
						{
							Out.Add({Icon.Pack(), NAME_None, IconName(IconRow, Frame)});
						}
					}
				}
			}
			break;
		}
		case 1:
		case 3:
		case 4:
		case 5:
		{
			Out.Add({0, NAME_None, TEXT("なし")});
			if (Row == 1)
			{
				// 称号 bought in the shop.
				for (const ChaosImpactShop::FItem& Item : ChaosImpactShop::GetItems())
				{
					if (Item.Kind == ChaosImpactShop::EKind::Title && ChaosImpactShop::IsOwned(Item.Id))
					{
						Out.Add({0, Item.Id, Item.Title});
					}
				}
			}
			for (const FChaosImpactAchievementRecord& A : R.Achievements)
			{
				// (A showcase slot never repeats what another slot already shows.)
				if (Row >= 3)
				{
					bool bElsewhere = false;
					for (int32 Slot = 0; Slot < R.CardShowcase.Num(); ++Slot)
					{
						bElsewhere |= Slot != Row - 3 && R.CardShowcase[Slot] == A.Id;
					}
					if (bElsewhere)
					{
						continue;
					}
				}
				if (const FChaosImpactAchievement* Def = ChaosImpactRecords::FindAchievement(A.Id))
				{
					Out.Add({0, A.Id, Def->Title});
				}
			}
			break;
		}
		case 2:
		{
			Out.Add({-1, NAME_None, TEXT("おまかせ（いちばん使うキャラ）")});
			for (int32 Index = 0; Index < ChaosImpactRecords::CharacterCount(); ++Index)
			{
				const FChaosImpactCharacterRecord* C = R.FindCharacter(Index);
				if (C && (C->bMet || C->Matches > 0))
				{
					Out.Add({Index, NAME_None, ChaosImpactRoster::Get(Index).Name});
				}
			}
			break;
		}
		default:
			for (int32 Background = 0; Background < ChaosImpactProfileCard::BackgroundCount; ++Background)
			{
				if (ChaosImpactProfileCard::IsBackgroundUnlocked(Background))
				{
					Out.Add({Background, NAME_None, ChaosImpactProfileCard::GetBackgroundName(Background)});
				}
			}
			break;
		}
		return Out;
	}

	/** Which of a row's choices the records hold now. */
	int32 CurrentChoice(const int32 Row, const TArray<FChoice>& Choices)
	{
		const UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
		for (int32 Index = 0; Index < Choices.Num(); ++Index)
		{
			const FChoice& C = Choices[Index];
			const bool bHere = Row == 0 ? C.Value == R.CardIcon
				: Row == 1 ? C.Id == R.CardTitle
				: Row == 2 ? C.Value == R.CardFavorite
				: Row <= 5 ? C.Id == (R.CardShowcase.IsValidIndex(Row - 3) ? R.CardShowcase[Row - 3] : NAME_None)
				: C.Value == R.CardBackground;
			if (bHere)
			{
				return Index;
			}
		}
		return 0;
	}

	int32 NextLevelXp(const int32 Level)
	{
		static const int32 Steps[ChaosImpactRecords::MaxLevel] = {0, 50, 150, 300, 500, 800, 1200, 1700, 2400, 3300};
		return Level >= ChaosImpactRecords::MaxLevel ? Steps[ChaosImpactRecords::MaxLevel - 1] : Steps[Level];
	}
}

void UChaosImpactCollectionBoard::Open(AChaosImpactPlayerController* InController, const ETab InTab)
{
	Controller = InController;
	bOpen = true;
	bLeave = false;
	OpenedAt = FPlatformTime::Seconds();
	UnseenAtOpen.Reset();
	for (const FChaosImpactAchievementRecord& A : ChaosImpactRecords::Get().Achievements)
	{
		if (!A.bSeen)
		{
			UnseenAtOpen.Add(A.Id);
		}
	}
	RebuildAchievementList();
	SetTab(InTab);
}

void UChaosImpactCollectionBoard::Close()
{
	if (bOpen)
	{
		// What was new has now been seen.
		ChaosImpactRecords::MarkAllSeen();
	}
	bOpen = false;
	bIconPicker = false;
	bListPicker = false;
	bBackgroundPicker = false;
	DropViewer();
}

FBox2D UChaosImpactCollectionBoard::ViewerRect() const
{
	if (bFullView)
	{
		return FBox2D(FVector2D(0.0, 0.0), FVector2D(1600.0, 900.0));
	}
	if (Tab == ETab::BallDex)
	{
		return FBox2D(FVector2D(722.0, 256.0), FVector2D(942.0, 476.0));
	}
	if (Tab == ETab::FusionDex)
	{
		// (Above the ＋ ＝ row under it.)
		return FBox2D(FVector2D(746.0, 250.0), FVector2D(916.0, 420.0));
	}
	return FBox2D(FVector2D(700.0, 250.0), FVector2D(1000.0, 650.0));
}

bool UChaosImpactCollectionBoard::IsViewerUp() const
{
	return bOpen && (Tab == ETab::CharacterDex || Tab == ETab::BallDex || Tab == ETab::FusionDex) && IsValid(Viewer) && ViewerKey != INDEX_NONE;
}

void UChaosImpactCollectionBoard::SetFullView(const bool bOn)
{
	if (bFullView == bOn)
	{
		return;
	}
	bFullView = bOn;
	FullViewAt = FPlatformTime::Seconds();
	bViewDrag = false;
	ViewStick = FVector2D::ZeroVector;
	Sound(true);
}

FBox2D UChaosImpactCollectionBoard::FullButtonRect() const
{
	// Over the view's bottom right corner.
	const FBox2D View = ViewerRect();
	return FBox2D(View.Max - FVector2D(112.0, 42.0), View.Max - FVector2D(8.0, 8.0));
}

FBox2D UChaosImpactCollectionBoard::FullCloseRect() const
{
	return FBox2D(FVector2D(1340.0, 34.0), FVector2D(1560.0, 92.0));
}

void UChaosImpactCollectionBoard::DropViewer()
{
	if (IsValid(Viewer))
	{
		Viewer->Destroy();
	}
	Viewer = nullptr;
	ViewerCharacter = INDEX_NONE;
	ViewerKey = INDEX_NONE;
	ViewerSize = FIntPoint::ZeroValue;
	bFullView = false;
	bViewDrag = false;
}

void UChaosImpactCollectionBoard::UpdateViewer(const float DeltaSeconds)
{
	// What is to be shown: the chosen character, or (ボール図鑑) the chosen ball; nothing for one not used yet.
	const UChaosImpactRecordSave& Records = ChaosImpactRecords::Get();
	int32 Key = INDEX_NONE;
	if (bOpen && Tab == ETab::CharacterDex)
	{
		const FChaosImpactCharacterRecord* C = Records.FindCharacter(CharacterSelected);
		Key = C && (C->bMet || C->Matches > 0) ? CharacterSelected : INDEX_NONE;
	}
	else if (bOpen && Tab == ETab::BallDex)
	{
		const TArray<EChaosImpactBallType> Balls = ChaosImpactRecords::GetDexBalls();
		const FChaosImpactBallRecord* B = Balls.IsValidIndex(BallSelected) ? Records.FindBall(Balls[BallSelected]) : nullptr;
		Key = B && B->bUsed ? 1000 + static_cast<int32>(Balls[BallSelected]) : INDEX_NONE;
	}
	else if (bOpen && Tab == ETab::FusionDex)
	{
		// (合体図鑑: the chosen pair, once thrown, as the fused ball: 2000 + its number.)
		const TArray<EChaosImpactBallType>& Kinds = ChaosImpactFusion::GetFusionKinds();
		const int32 Id = Kinds.IsValidIndex(FusionRow) && Kinds.IsValidIndex(FusionCol) ? ChaosImpactFusion::GetFusionIndex(Kinds[FusionRow], Kinds[FusionCol]) : INDEX_NONE;
		const FChaosImpactFusionRecord* F = Id != INDEX_NONE ? Records.FindFusion(Id) : nullptr;
		Key = F && F->Thrown > 0 ? 2000 + Id : INDEX_NONE;
	}
	if (Key == INDEX_NONE)
	{
		bFullView = false;
		if (IsValid(Viewer) && (!bOpen || (Tab != ETab::CharacterDex && Tab != ETab::BallDex && Tab != ETab::FusionDex)))
		{
			DropViewer();
		}
		return;
	}
	UWorld* World = Controller.IsValid() ? Controller->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	if (!IsValid(Viewer))
	{
		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Parameters.ObjectFlags |= RF_Transient;
		Viewer = World->SpawnActor<AChaosImpactCharacterPreview>(AChaosImpactCharacterPreview::StaticClass(), FVector(0.0f, -170000.0f, 40000.0f),
			FRotator::ZeroRotator, Parameters);
		ViewerCharacter = INDEX_NONE;
		ViewerKey = INDEX_NONE;
	}
	if (!Viewer)
	{
		return;
	}
	const bool bBall = Key >= 1000;
	// (Full screen: a wide picture; in the page: the box's own shape.)
	const FIntPoint Size = bFullView ? FIntPoint(1280, 720) : bBall ? FIntPoint(440, 440) : FIntPoint(450, 600);
	if (ViewerKey != Key)
	{
		// A new one: its own look (first colour), seen from the front again.
		Viewer->EndPaintView();
		if (Key >= 2000)
		{
			EChaosImpactBallType A = EChaosImpactBallType::Normal, B = EChaosImpactBallType::Normal;
			ChaosImpactFusion::GetFusionPair(Key - 2000, A, B);
			// (Flying as the one, carrying the other: as a thrown one is made.)
			Viewer->ShowBall(ChaosImpactFusion::PickPrimary(A, B), ChaosImpactFusion::PickSecondary(A, B));
			ViewerCharacter = INDEX_NONE;
		}
		else if (bBall)
		{
			Viewer->ShowBall(static_cast<EChaosImpactBallType>(Key - 1000), EChaosImpactBallType::Normal);
			ViewerCharacter = INDEX_NONE;
		}
		else
		{
			Viewer->HideBall();
			Viewer->ShowLoadout(Key, 0, Gold);
			ViewerCharacter = Key;
		}
		Viewer->BeginPaintView(Size.X, Size.Y);
		if (bBall)
		{
			Viewer->FocusOnBall();
		}
		ViewerKey = Key;
		ViewerSize = Size;
		ViewYaw = 90.0f;
		ViewPitch = bBall ? 18.0f : 8.0f;
		ViewZoom = 1.0f;
		ViewTouchedAt = -100.0;
	}
	else if (ViewerSize != Size)
	{
		Viewer->ResizePaintView(Size.X, Size.Y);
		ViewerSize = Size;
	}
	// The stick turns it; untouched for a while, it turns slowly by itself.
	const double Now = FPlatformTime::Seconds();
	if (!ViewStick.IsNearlyZero())
	{
		ViewYaw += ViewStick.X * 140.0f * DeltaSeconds;
		ViewPitch = FMath::Clamp(ViewPitch + ViewStick.Y * 90.0f * DeltaSeconds, -80.0f, 80.0f);
		ViewTouchedAt = Now;
	}
	else if (Now - ViewTouchedAt > 3.0 && !bViewDrag)
	{
		ViewYaw += 24.0f * DeltaSeconds;
		ViewPitch = FMath::FInterpTo(ViewPitch, 8.0f, DeltaSeconds, 1.5f);
	}
	Viewer->SetPaintView(ViewYaw, ViewPitch, ViewZoom, FVector2D::ZeroVector);
	Viewer->FilmNow();
}

void UChaosImpactCollectionBoard::OpenIconPicker()
{
	bIconPicker = true;
	IconPickerAt = FPlatformTime::Seconds();
	// On the icon worn now (the first row when it is おまかせ).
	const UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
	IconRow = 0;
	IconFrame = 0;
	IconSection = 0;
	if (R.CardIcon != 0xFFFF)
	{
		const FIcon Worn = FIcon::Unpack(static_cast<uint16>(R.CardIcon));
		IconSection = Worn.Kind == EIconKind::Fusion ? 2 : Worn.Kind == EIconKind::Ball ? 1 : 0;
		IconRow = FMath::Max(0, IconCells(IconSection).IndexOfByPredicate([&Worn](const FIconCell& Cell) { return Cell.Icon.Pack() == Worn.Pack(); }));
	}
	const int32 Lines = (IconCells(IconSection).Num() + IconCols - 1) / IconCols;
	IconScroll = FMath::Clamp(IconRow / IconCols - IconRowsShown / 2, 0, FMath::Max(0, Lines - IconRowsShown));
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiConfirm);
}

void UChaosImpactCollectionBoard::MoveIconCursor(const int32 DX, const int32 DY)
{
	const int32 Count = IconCells(IconSection).Num();
	if (Count == 0)
	{
		return;
	}
	const int32 Before = IconRow;
	IconRow = FMath::Clamp(IconRow + DX + DY * IconCols, 0, Count - 1);
	const int32 Line = IconRow / IconCols;
	IconScroll = FMath::Clamp(IconScroll, FMath::Max(0, Line - IconRowsShown + 1), Line);
	if (IconRow != Before)
	{
		MovedAt = FPlatformTime::Seconds();
		Sound(true);
	}
}

void UChaosImpactCollectionBoard::ChooseIcon()
{
	const TArray<FIconCell> Cells = IconCells(IconSection);
	if (!Cells.IsValidIndex(IconRow))
	{
		Sound(false);
		return;
	}
	const FIcon Icon = Cells[IconRow].Icon;
	if (!IsIconCollected(Icon))
	{
		Sound(false);
		return;
	}
	ChaosImpactRecords::Get().CardIcon = Icon.Pack();
	ChaosImpactRecords::Save();
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiConfirm);
	bIconPicker = false;
	MovedAt = FPlatformTime::Seconds();
}

bool UChaosImpactCollectionBoard::HandleIconPickerKey(const FKey& Key, const bool bRepeat)
{
	if (CbIsAny(Key, {EKeys::Gamepad_DPad_Up, EKeys::Up, EKeys::W})) { MoveIconCursor(0, -1); }
	else if (CbIsAny(Key, {EKeys::Gamepad_DPad_Down, EKeys::Down, EKeys::S})) { MoveIconCursor(0, 1); }
	else if (CbIsAny(Key, {EKeys::Gamepad_DPad_Left, EKeys::Left, EKeys::A})) { MoveIconCursor(-1, 0); }
	else if (CbIsAny(Key, {EKeys::Gamepad_DPad_Right, EKeys::Right, EKeys::D})) { MoveIconCursor(1, 0); }
	else if (!bRepeat && CbIsAny(Key, {EKeys::Gamepad_LeftShoulder, EKeys::Q, EKeys::Gamepad_RightShoulder, EKeys::E, EKeys::Tab}))
	{
		// キャラ / ボール / 合体ボール.
		const bool bBack = CbIsAny(Key, {EKeys::Gamepad_LeftShoulder, EKeys::Q});
		IconSection = (IconSection + (bBack ? IconSections - 1 : 1)) % IconSections;
		IconRow = 0;
		IconFrame = 0;
		IconScroll = 0;
		MovedAt = FPlatformTime::Seconds();
		Sound(true);
	}
	else if (CbIsAny(Key, {EKeys::Gamepad_LeftTrigger, EKeys::PageUp})) { MoveIconCursor(0, -IconRowsShown); }
	else if (CbIsAny(Key, {EKeys::Gamepad_RightTrigger, EKeys::PageDown})) { MoveIconCursor(0, IconRowsShown); }
	else if (!bRepeat && CbIsAny(Key, {EKeys::Gamepad_FaceButton_Bottom, EKeys::Enter, EKeys::SpaceBar})) { ChooseIcon(); }
	else if (!bRepeat && CbIsAny(Key, {EKeys::Gamepad_FaceButton_Right, EKeys::Escape, EKeys::BackSpace}))
	{
		bIconPicker = false;
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
	}
	return true;
}

FBox2D UChaosImpactCollectionBoard::IconSectionRect(const int32 Section) const
{
	const float X = 1022.0f + Section * 92.0f;
	return FBox2D(FVector2D(X, 226.0), FVector2D(X + 86.0f, 254.0));
}

FBox2D UChaosImpactCollectionBoard::IconCell(const int32 Visible, const int32) const
{
	const float X = 912.0f + (Visible % IconCols) * 93.0f;
	const float Y = 272.0f + (Visible / IconCols) * 92.0f;
	return FBox2D(FVector2D(X, Y), FVector2D(X + 82.0f, Y + 82.0f));
}

void UChaosImpactCollectionBoard::OpenProfilePicker(const int32 Row)
{
	ProfileRow = FMath::Clamp(Row, 0, ProfileRows - 1);
	if (ProfileRow == 0)
	{
		OpenIconPicker();
		return;
	}
	if (ProfileRow == 6)
	{
		// On the one worn now, in its part.
		const int32 Worn = ChaosImpactRecords::Get().CardBackground;
		BgSection = ChaosImpactProfileCard::GetBackgroundSection(Worn);
		BgCursor = FMath::Max(0, BackgroundsIn(BgSection).IndexOfByKey(Worn));
		BgScroll = FMath::Max(0, BgCursor / BgCols - 1);
		bBackgroundPicker = true;
	}
	else
	{
		ListRow = ProfileRow;
		const TArray<FChoice> Choices = ProfileChoices(ListRow);
		ListCursor = CurrentChoice(ListRow, Choices);
		ListScroll = FMath::Clamp(ListCursor - ListRowsShown / 2, 0, FMath::Max(0, Choices.Num() - ListRowsShown));
		bListPicker = true;
	}
	ListPickerAt = FPlatformTime::Seconds();
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiConfirm);
}

void UChaosImpactCollectionBoard::ClosePickers(const bool bSound)
{
	bIconPicker = false;
	bListPicker = false;
	bBackgroundPicker = false;
	if (bSound)
	{
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
	}
}

void UChaosImpactCollectionBoard::MoveListCursor(const int32 DY)
{
	const int32 Count = ProfileChoices(ListRow).Num();
	const int32 Before = ListCursor;
	ListCursor = FMath::Clamp(ListCursor + DY, 0, FMath::Max(0, Count - 1));
	ListScroll = FMath::Clamp(ListScroll, FMath::Max(0, ListCursor - ListRowsShown + 1), ListCursor);
	if (ListCursor != Before)
	{
		MovedAt = FPlatformTime::Seconds();
		Sound(true);
	}
}

void UChaosImpactCollectionBoard::MoveBackgroundCursor(const int32 DX, const int32 DY)
{
	const int32 Count = BackgroundsIn(BgSection).Num();
	const int32 Before = BgCursor;
	const int32 Next = BgCursor + DX + DY * BgCols;
	BgCursor = FMath::Clamp(Next, 0, FMath::Max(0, Count - 1));
	const int32 Row = BgCursor / BgCols;
	BgScroll = FMath::Clamp(BgScroll, FMath::Max(0, Row - BgRowsShown + 1), Row);
	if (BgCursor != Before)
	{
		MovedAt = FPlatformTime::Seconds();
		Sound(true);
	}
}

void UChaosImpactCollectionBoard::ChooseListItem()
{
	const TArray<FChoice> Choices = ProfileChoices(ListRow);
	if (!Choices.IsValidIndex(ListCursor))
	{
		Sound(false);
		return;
	}
	ApplyChoice(ListRow, Choices[ListCursor].Value, Choices[ListCursor].Id);
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiConfirm);
	bListPicker = false;
	MovedAt = FPlatformTime::Seconds();
}

void UChaosImpactCollectionBoard::ChooseBackground()
{
	const TArray<int32> Shown = BackgroundsIn(BgSection);
	if (!Shown.IsValidIndex(BgCursor) || !ChaosImpactProfileCard::IsBackgroundUnlocked(Shown[BgCursor]))
	{
		Sound(false);
		return;
	}
	ApplyChoice(6, Shown[BgCursor], NAME_None);
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiConfirm);
	bBackgroundPicker = false;
	MovedAt = FPlatformTime::Seconds();
}

bool UChaosImpactCollectionBoard::HandleListPickerKey(const FKey& Key, const bool bRepeat)
{
	if (CbIsAny(Key, {EKeys::Gamepad_DPad_Up, EKeys::Up, EKeys::W})) { MoveListCursor(-1); }
	else if (CbIsAny(Key, {EKeys::Gamepad_DPad_Down, EKeys::Down, EKeys::S})) { MoveListCursor(1); }
	else if (CbIsAny(Key, {EKeys::Gamepad_LeftTrigger, EKeys::PageUp})) { MoveListCursor(-ListRowsShown); }
	else if (CbIsAny(Key, {EKeys::Gamepad_RightTrigger, EKeys::PageDown})) { MoveListCursor(ListRowsShown); }
	else if (!bRepeat && CbIsAny(Key, {EKeys::Gamepad_FaceButton_Bottom, EKeys::Enter, EKeys::SpaceBar})) { ChooseListItem(); }
	else if (!bRepeat && CbIsAny(Key, {EKeys::Gamepad_FaceButton_Right, EKeys::Escape, EKeys::BackSpace})) { ClosePickers(true); }
	return true;
}

bool UChaosImpactCollectionBoard::HandleBackgroundPickerKey(const FKey& Key, const bool bRepeat)
{
	if (CbIsAny(Key, {EKeys::Gamepad_DPad_Up, EKeys::Up, EKeys::W})) { MoveBackgroundCursor(0, -1); }
	else if (CbIsAny(Key, {EKeys::Gamepad_DPad_Down, EKeys::Down, EKeys::S})) { MoveBackgroundCursor(0, 1); }
	else if (CbIsAny(Key, {EKeys::Gamepad_DPad_Left, EKeys::Left, EKeys::A})) { MoveBackgroundCursor(-1, 0); }
	else if (CbIsAny(Key, {EKeys::Gamepad_DPad_Right, EKeys::Right, EKeys::D})) { MoveBackgroundCursor(1, 0); }
	else if (!bRepeat && CbIsAny(Key, {EKeys::Gamepad_LeftShoulder, EKeys::Q, EKeys::Gamepad_RightShoulder, EKeys::E, EKeys::Tab}))
	{
		const bool bBack = CbIsAny(Key, {EKeys::Gamepad_LeftShoulder, EKeys::Q});
		BgSection = (BgSection + (bBack ? ChaosImpactProfileCard::BackgroundSections - 1 : 1)) % ChaosImpactProfileCard::BackgroundSections;
		BgCursor = 0;
		BgScroll = 0;
		MovedAt = FPlatformTime::Seconds();
		Sound(true);
	}
	else if (!bRepeat && CbIsAny(Key, {EKeys::Gamepad_FaceButton_Bottom, EKeys::Enter, EKeys::SpaceBar})) { ChooseBackground(); }
	else if (!bRepeat && CbIsAny(Key, {EKeys::Gamepad_FaceButton_Right, EKeys::Escape, EKeys::BackSpace})) { ClosePickers(true); }
	return true;
}

FBox2D UChaosImpactCollectionBoard::ListItemRect(const int32 Visible) const
{
	const float Y = 272.0f + Visible * 66.0f;
	return FBox2D(FVector2D(902.0, Y), FVector2D(1466.0, Y + 58.0f));
}

FBox2D UChaosImpactCollectionBoard::BackgroundCell(const int32 Visible) const
{
	const float X = 906.0f + (Visible % BgCols) * 190.0f;
	const float Y = 276.0f + (Visible / BgCols) * 138.0f;
	return FBox2D(FVector2D(X, Y), FVector2D(X + 176.0f, Y + 99.0f));
}

FBox2D UChaosImpactCollectionBoard::BackgroundSectionRect(const int32 Section) const
{
	const float X = 960.0f + Section * 88.0f;
	return FBox2D(FVector2D(X, 226.0), FVector2D(X + 82.0f, 254.0));
}

void UChaosImpactCollectionBoard::PaintListPicker(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time) const
{
	const float In = EaseOut(static_cast<float>(FPlatformTime::Seconds() - ListPickerAt) / 0.22f);
	const FPainter P{Design, Elements, Layer, In};
	const float Rise = (1.0f - In) * 24.0f;
	PaintPickerPanel(P, Rise);
	const FPainter Top = HudAbove(P, 4);
	const FString Title = ListRow == 1 ? FString(TEXT("称号をえらぶ")) : ListRow == 2 ? FString(TEXT("お気に入りをえらぶ"))
		: FString::Printf(TEXT("飾る実績 %d をえらぶ"), ListRow - 2);
	Top.Text(Title, 906.0f, 224.0f + Rise, 23.0f, Paper, ETextAlign::Left, TEXT("Black"));
	const TArray<FChoice> Choices = ProfileChoices(ListRow);
	const int32 Worn = CurrentChoice(ListRow, Choices);
	// What one has (the first is なし / おまかせ).
	const FString Have = FString::Printf(TEXT("持っている %d"), FMath::Max(0, Choices.Num() - 1));
	Top.Text(Have, 1470.0f, 230.0f + Rise, 17.0f, Gold, ETextAlign::Right, TEXT("Black"));
	if (Choices.Num() <= 1)
	{
		const FString Empty = ListRow == 2 ? FString(TEXT("試合でキャラを使うと、ここに増えていきます")) : FString(TEXT("実績を達成すると、ここに増えていきます"));
		Top.Text(Empty, 1186.0f, 500.0f + Rise, 19.0f, WithAlpha(Paper, 0.65f), ETextAlign::Center, TEXT("Bold"));
	}
	for (int32 Visible = 0; Visible < ListRowsShown && ListScroll + Visible < Choices.Num(); ++Visible)
	{
		const int32 Index = ListScroll + Visible;
		const FChoice& Item = Choices[Index];
		FBox2D R = ListItemRect(Visible);
		R = FBox2D(R.Min + FVector2D(0.0, Rise), R.Max + FVector2D(0.0, Rise));
		const bool bOn = Index == ListCursor;
		const FPainter Rp = HudAbove(P, 10 + Visible * 14);
		Plate(Rp, R, bOn ? 1.0f : 0.0f, Gold);
		const float X = static_cast<float>(R.Min.X), Y = static_cast<float>(R.Min.Y), H = static_cast<float>(R.GetSize().Y);
		const float W = static_cast<float>(R.GetSize().X);
		const FPainter T = HudAbove(Rp, 5);
		float TextX = X + 20.0f;
		FString Under;
		if (!Item.Id.IsNone())
		{
			const FChaosImpactAchievement* Def = ChaosImpactRecords::FindAchievement(Item.Id);
			ChaosImpactProfileCard::PaintMedal(HudAbove(Rp, 4), FVector2D(X + 40.0f, Y + H * 0.5f), 20.0f, Def ? Def->Tier : 0, true, Time);
			TextX = X + 72.0f;
			Under = Def ? Def->Description : FString();
		}
		else if (ListRow == 2 && Item.Value >= 0)
		{
			FIcon Face;
			Face.Index = Item.Value;
			Face.Frame = ChaosImpactCollectionPaint::GetUnlockedFrame(Face);
			ChaosImpactCollectionPaint::PaintIcon(HudAbove(Rp, 4), FBox2D(FVector2D(X + 12.0f, Y + 5.0f), FVector2D(X + 60.0f, Y + 53.0f)), Face, Time);
			TextX = X + 72.0f;
			ChaosImpactCollectionPaint::PaintMasteryStars(HudAbove(Rp, 6), FVector2D(X + W - 150.0f, Y + H * 0.5f), 22.0f,
				ChaosImpactRecords::GetCharacterLevel(Item.Value), Time);
		}
		const float NameRight = ListRow == 2 && Item.Value >= 0 ? X + W - 170.0f : X + W - 44.0f;
		if (Under.IsEmpty())
		{
			T.Text(Item.Label, TextX, Y + (H - 22.0f * 1.35f) * 0.5f, HudFit(Item.Label, 22.0f, NameRight - TextX), Paper, ETextAlign::Left, TEXT("Black"));
		}
		else
		{
			T.Text(Item.Label, TextX, Y + 5.0f, HudFit(Item.Label, 20.0f, NameRight - TextX), Paper, ETextAlign::Left, TEXT("Black"));
			T.Text(Under, TextX, Y + 33.0f, HudFit(Under, 14.0f, NameRight - TextX, TEXT("Bold")), WithAlpha(Paper, 0.6f), ETextAlign::Left, TEXT("Bold"));
		}
		if (Index == Worn)
		{
			PaintCheck(HudAbove(Rp, 7), FVector2D(X + W - 22.0f, Y + H * 0.5f));
		}
	}
	if (Choices.Num() > ListRowsShown)
	{
		const float BarTop = 272.0f + Rise, BarH = ListRowsShown * 66.0f - 8.0f;
		Top.Box(1478.0f, BarTop, 4.0f, BarH, WithAlpha(Paper, 0.12f));
		const float Knob = BarH * ListRowsShown / Choices.Num();
		HudAbove(Top, 1).Box(1478.0f, BarTop + (BarH - Knob) * ListScroll / FMath::Max(1, Choices.Num() - ListRowsShown), 4.0f, Knob, Gold);
	}
}

void UChaosImpactCollectionBoard::PaintBackgroundPicker(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time) const
{
	namespace PC = ChaosImpactProfileCard;
	const float In = EaseOut(static_cast<float>(FPlatformTime::Seconds() - ListPickerAt) / 0.22f);
	const FPainter P{Design, Elements, Layer, In};
	const float Rise = (1.0f - In) * 24.0f;
	PaintPickerPanel(P, Rise);
	const FPainter Top = HudAbove(P, 4);
	Top.Text(TEXT("背景"), 906.0f, 224.0f + Rise, 23.0f, Paper, ETextAlign::Left, TEXT("Black"));
	// 基本 / VSステージ / アドベンチャー / ワールド (LB RB / Q E).
	for (int32 Section = 0; Section < PC::BackgroundSections; ++Section)
	{
		const FBox2D R = BackgroundSectionRect(Section);
		const bool bOn = Section == BgSection;
		const float SX = static_cast<float>(R.Min.X), SY = static_cast<float>(R.Min.Y) + Rise;
		const float SW = static_cast<float>(R.GetSize().X), SH = static_cast<float>(R.GetSize().Y);
		RoundedBox(HudAbove(P, 3), SX, SY, SW, SH, SH * 0.5f, bOn ? Gold : FLinearColor(0.12f, 0.15f, 0.3f, 1.0f));
		const TCHAR* Name = PC::GetBackgroundSectionName(Section);
		Top.Text(Name, SX + SW * 0.5f, SY + 4.0f, HudFit(Name, 15.0f, SW - 12.0f, TEXT("Black")), bOn ? Ink : WithAlpha(Paper, 0.8f), ETextAlign::Center, TEXT("Black"));
	}
	int32 Open = 0;
	for (int32 Background = 0; Background < PC::BackgroundCount; ++Background)
	{
		Open += PC::IsBackgroundUnlocked(Background) ? 1 : 0;
	}
	const FString Count = FString::Printf(TEXT("集めた背景 %d / %d"), Open, PC::BackgroundCount);
	Top.Text(Count, 1470.0f, 708.0f + Rise, HudFit(Count, 16.0f, 200.0f, TEXT("Black")), Gold, ETextAlign::Right, TEXT("Black"));
	const TArray<int32> Shown = BackgroundsIn(BgSection);
	const int32 Worn = ChaosImpactRecords::Get().CardBackground;
	for (int32 Visible = 0; Visible < BgRowsShown * BgCols; ++Visible)
	{
		const int32 Index = BgScroll * BgCols + Visible;
		if (!Shown.IsValidIndex(Index))
		{
			break;
		}
		const int32 Background = Shown[Index];
		FBox2D Cell = BackgroundCell(Visible);
		Cell = FBox2D(Cell.Min + FVector2D(0.0, Rise), Cell.Max + FVector2D(0.0, Rise));
		const bool bHave = PC::IsBackgroundUnlocked(Background);
		const bool bOn = Index == BgCursor;
		const FPainter Cp = HudAbove(P, 10 + Visible * 12);
		const float X = static_cast<float>(Cell.Min.X), Y = static_cast<float>(Cell.Min.Y);
		if (bOn)
		{
			const float Pulse = 0.6f + 0.4f * FMath::Sin(Time * 6.0f);
			RoundedBox(Cp, X - 6.0f, Y - 6.0f, 188.0f, 111.0f, 10.0f, WithAlpha(Gold, 0.55f + 0.4f * Pulse));
		}
		// (Not opened yet: the picture dark, so one sees what there is to get.)
		PC::PaintBackgroundTile(FPainter{Design, Elements, Cp.Layer + 1, Cp.Alpha * (bHave ? 1.0f : 0.28f)}, Cell, Background, Time);
		HudAbove(Cp, 4).Outline(X, Y, 176.0f, 99.0f, WithAlpha(Paper, bHave ? 0.35f : 0.15f), 1.5f);
		if (!bHave)
		{
			HudAbove(Cp, 5).Text(TEXT("？"), X + 88.0f, Y + 26.0f, 36.0f, WithAlpha(Paper, 0.75f), ETextAlign::Center, TEXT("Black"));
		}
		if (Background == Worn)
		{
			PaintCheck(HudAbove(Cp, 6), FVector2D(X + 170.0f, Y + 6.0f));
		}
		const FString Name = bHave ? PC::GetBackgroundName(Background) : FString(TEXT("？？？"));
		HudAbove(Cp, 5).Text(Name, X + 88.0f, Y + 104.0f, HudFit(Name, 14.0f, 176.0f, TEXT("Bold")), WithAlpha(Paper, bHave ? 0.9f : 0.5f),
			ETextAlign::Center, TEXT("Bold"));
	}
	const int32 Rows = (Shown.Num() + BgCols - 1) / BgCols;
	if (Rows > BgRowsShown)
	{
		const float BarTop = 276.0f + Rise, BarH = BgRowsShown * 138.0f - 20.0f;
		Top.Box(1484.0f, BarTop, 4.0f, BarH, WithAlpha(Paper, 0.12f));
		const float Knob = BarH * BgRowsShown / Rows;
		HudAbove(Top, 1).Box(1484.0f, BarTop + (BarH - Knob) * BgScroll / FMath::Max(1, Rows - BgRowsShown), 4.0f, Knob, Gold);
	}
	// The one under the cursor: its name, and whether it is open or how to open it.
	if (Shown.IsValidIndex(BgCursor))
	{
		const int32 Background = Shown[BgCursor];
		const bool bHave = PC::IsBackgroundUnlocked(Background);
		const FString Name = PC::GetBackgroundName(Background);
		Top.Box(904.0f, 696.0f + Rise, 564.0f, 1.0f, WithAlpha(Paper, 0.15f));
		Top.Text(bHave ? Name : FString(TEXT("？？？")), 910.0f, 708.0f + Rise, HudFit(bHave ? Name : FString(TEXT("？？？")), 21.0f, 330.0f), Paper, ETextAlign::Left, TEXT("Black"));
		const FString Hint = bHave ? FString(TEXT("手に入れた背景")) : PC::GetBackgroundHint(Background);
		Top.Text(Hint, 910.0f, 744.0f + Rise, HudFit(Hint, 16.0f, 550.0f, TEXT("Bold")), bHave ? WithAlpha(Gold, 0.9f) : WithAlpha(Paper, 0.65f), ETextAlign::Left, TEXT("Bold"));
	}
}

FBox2D UChaosImpactCollectionBoard::ShopSectionRect(const int32 Section) const
{
	const float X = 110.0f + Section * 150.0f;
	return FBox2D(FVector2D(X, 200.0), FVector2D(X + 140.0f, 236.0));
}

FBox2D UChaosImpactCollectionBoard::ShopCell(const int32 Visible) const
{
	if (ShopSection == 0)
	{
		const float X = 110.0f + (Visible % 3) * 296.0f;
		const float Y = 256.0f + (Visible / 3) * 176.0f;
		return FBox2D(FVector2D(X, Y), FVector2D(X + 280.0f, Y + 158.0f));
	}
	const float X = 110.0f + (Visible % 2) * 440.0f;
	const float Y = 256.0f + (Visible / 2) * 76.0f;
	return FBox2D(FVector2D(X, Y), FVector2D(X + 424.0f, Y + 66.0f));
}

FBox2D UChaosImpactCollectionBoard::ShopAskRect(const int32 Choice) const
{
	const float X = 560.0f + Choice * 250.0f;
	return FBox2D(FVector2D(X, 520.0), FVector2D(X + 230.0f, 584.0));
}

void UChaosImpactCollectionBoard::TryBuy()
{
	const TArray<const ChaosImpactShop::FItem*> Items = ShopItemsIn(ShopSection);
	if (!Items.IsValidIndex(ShopCursor))
	{
		return;
	}
	const ChaosImpactShop::FItem* Item = Items[ShopCursor];
	if (ChaosImpactShop::IsOwned(Item->Id) || ChaosImpactShop::GetCoins() < Item->Price)
	{
		// Had already, or the coins are short.
		ShopDeniedAt = FPlatformTime::Seconds();
		Sound(false);
		return;
	}
	bShopAsk = true;
	ShopAskChoice = 0;
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiConfirm);
}

bool UChaosImpactCollectionBoard::HandleShopKey(const FKey& Key, const bool bRepeat)
{
	if (bShopAsk)
	{
		if (CbIsAny(Key, {EKeys::Gamepad_DPad_Left, EKeys::Left, EKeys::A, EKeys::Gamepad_DPad_Right, EKeys::Right, EKeys::D}))
		{
			ShopAskChoice = 1 - ShopAskChoice;
			Sound(true);
		}
		else if (!bRepeat && CbIsAny(Key, {EKeys::Gamepad_FaceButton_Bottom, EKeys::Enter, EKeys::SpaceBar}))
		{
			bShopAsk = false;
			const TArray<const ChaosImpactShop::FItem*> Items = ShopItemsIn(ShopSection);
			if (ShopAskChoice == 0 && Items.IsValidIndex(ShopCursor) && ChaosImpactShop::Buy(Items[ShopCursor]->Id))
			{
				ShopBoughtAt = FPlatformTime::Seconds();
				ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::RecBuy);
			}
			else
			{
				ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
			}
		}
		else if (!bRepeat && CbIsAny(Key, {EKeys::Gamepad_FaceButton_Right, EKeys::Escape, EKeys::BackSpace}))
		{
			bShopAsk = false;
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
		}
		return true;
	}
	const int32 Count = ShopItemsIn(ShopSection).Num();
	const int32 Cols = ShopCols(ShopSection);
	int32 Step = 0;
	if (CbIsAny(Key, {EKeys::Gamepad_DPad_Up, EKeys::Up, EKeys::W})) { Step = -Cols; }
	else if (CbIsAny(Key, {EKeys::Gamepad_DPad_Down, EKeys::Down, EKeys::S})) { Step = Cols; }
	else if (CbIsAny(Key, {EKeys::Gamepad_DPad_Left, EKeys::Left, EKeys::A})) { Step = -1; }
	else if (CbIsAny(Key, {EKeys::Gamepad_DPad_Right, EKeys::Right, EKeys::D})) { Step = 1; }
	else if (!bRepeat && CbIsAny(Key, {EKeys::Gamepad_LeftShoulder, EKeys::Q, EKeys::Gamepad_RightShoulder, EKeys::E, EKeys::Tab}))
	{
		ShopSection = 1 - ShopSection;
		ShopCursor = 0;
		ShopScroll = 0;
		Sound(true);
		return true;
	}
	else if (!bRepeat && CbIsAny(Key, {EKeys::Gamepad_FaceButton_Bottom, EKeys::Enter, EKeys::SpaceBar}))
	{
		TryBuy();
		return true;
	}
	else
	{
		return false;
	}
	const int32 Next = FMath::Clamp(ShopCursor + Step, 0, FMath::Max(0, Count - 1));
	if (Next != ShopCursor)
	{
		ShopCursor = Next;
		const int32 Line = ShopCursor / Cols;
		const int32 Lines = ShopShown(ShopSection) / Cols;
		ShopScroll = FMath::Clamp(ShopScroll, FMath::Max(0, Line - Lines + 1), Line);
		MovedAt = FPlatformTime::Seconds();
		Sound(true);
	}
	return true;
}

void UChaosImpactCollectionBoard::PaintShop(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time) const
{
	namespace PC = ChaosImpactProfileCard;
	const FPainter P{Design, Elements, Layer};
	const double Now = FPlatformTime::Seconds();
	// The coins, top right (a coin and the number).
	const FString Coins = Num(ChaosImpactShop::GetCoins());
	const float CoinSize = 34.0f;
	const float CoinsW = HudMeasure(Coins, CoinSize, TEXT("BlackItalic"));
	P.Disc(FVector2D(1490.0f - CoinsW - 34.0f, 214.0f), 18.0f, Gold);
	HudAbove(P, 1).Ring(FVector2D(1490.0f - CoinsW - 34.0f, 214.0f), 13.0f, FLinearColor(0.7f, 0.42f, 0.05f, 1.0f), 2.5f);
	HudText3D(HudAbove(P, 1), Coins, 1490.0f, 190.0f, CoinSize, Gold, ETextAlign::Right, TEXT("BlackItalic"));
	P.Text(TEXT("コイン"), 1490.0f, 240.0f, 15.0f, WithAlpha(Paper, 0.6f), ETextAlign::Right, TEXT("Bold"));
	// 背景 / 称号.
	static const TCHAR* const Sections[2] = {TEXT("背景"), TEXT("称号")};
	for (int32 Section = 0; Section < 2; ++Section)
	{
		const FBox2D R = ShopSectionRect(Section);
		const bool bOn = Section == ShopSection;
		RoundedBox(P, static_cast<float>(R.Min.X), static_cast<float>(R.Min.Y), static_cast<float>(R.GetSize().X), static_cast<float>(R.GetSize().Y), 18.0f,
			bOn ? Gold : FLinearColor(0.12f, 0.15f, 0.3f, 1.0f));
		HudAbove(P, 1).Text(Sections[Section], static_cast<float>(R.GetCenter().X), static_cast<float>(R.Min.Y) + 5.0f, 20.0f, bOn ? Ink : Paper, ETextAlign::Center, TEXT("Black"));
	}
	const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(Controller.Get());
	const FString SectionKeys = ChaosImpactHints::Text(Device, TEXT("{LB|Q} {RB|E}"));
	P.Text(SectionKeys, 420.0f, 207.0f, 16.0f, WithAlpha(Paper, 0.55f), ETextAlign::Left, TEXT("Bold"));
	// What is sold.
	const TArray<const ChaosImpactShop::FItem*> Items = ShopItemsIn(ShopSection);
	const int32 Cols = ShopCols(ShopSection);
	for (int32 Visible = 0; Visible < ShopShown(ShopSection); ++Visible)
	{
		const int32 Index = ShopScroll * Cols + Visible;
		if (!Items.IsValidIndex(Index))
		{
			break;
		}
		const ChaosImpactShop::FItem* Item = Items[Index];
		const FBox2D Cell = ShopCell(Visible);
		const float X = static_cast<float>(Cell.Min.X), Y = static_cast<float>(Cell.Min.Y);
		const float W = static_cast<float>(Cell.GetSize().X), H = static_cast<float>(Cell.GetSize().Y);
		const bool bOn = Index == ShopCursor;
		const bool bOwned = ChaosImpactShop::IsOwned(Item->Id);
		const FPainter Cp{Design, Elements, Layer + 10 + Visible * 12};
		if (bOn)
		{
			const float Pulse = 0.6f + 0.4f * FMath::Sin(Time * 6.0f);
			RoundedBox(Cp, X - 6.0f, Y - 6.0f, W + 12.0f, H + 12.0f, 12.0f, WithAlpha(Gold, 0.5f + 0.4f * Pulse));
		}
		RoundedBox(HudAbove(Cp, 1), X, Y, W, H, 10.0f, FLinearColor(0.05f, 0.06f, 0.14f, 0.97f));
		const FString Price = bOwned ? FString(TEXT("購入済み")) : FString::Printf(TEXT("%s"), *Num(Item->Price));
		if (Item->Kind == ChaosImpactShop::EKind::Background)
		{
			const FBox2D Picture(FVector2D(X + 6.0, Y + 6.0), FVector2D(X + W - 6.0f, Y + H - 34.0f));
			PC::PaintBackgroundTile(HudAbove(Cp, 2), Picture, Item->Background, Time);
			HudAbove(Cp, 6).Text(PC::GetBackgroundName(Item->Background), X + 12.0f, Y + H - 30.0f, 17.0f, Paper, ETextAlign::Left, TEXT("Black"));
		}
		else
		{
			HudAbove(Cp, 6).Text(Item->Title, X + 18.0f, Y + (H - 22.0f * 1.35f) * 0.5f, HudFit(Item->Title, 22.0f, W - 150.0f), Paper, ETextAlign::Left, TEXT("Black"));
		}
		// The price (a small coin), or 購入済み.
		const float PriceY = Item->Kind == ChaosImpactShop::EKind::Background ? Y + H - 30.0f : Y + (H - 18.0f * 1.35f) * 0.5f;
		const float PriceW = HudMeasure(Price, 18.0f, TEXT("Black"));
		if (!bOwned)
		{
			HudAbove(Cp, 6).Disc(FVector2D(X + W - 18.0f - PriceW - 14.0f, PriceY + 12.0f), 9.0f, Gold);
		}
		HudAbove(Cp, 6).Text(Price, X + W - 14.0f, PriceY, 18.0f, bOwned ? WithAlpha(Paper, 0.5f) : Gold, ETextAlign::Right, TEXT("Black"));
	}
	const int32 Lines = (Items.Num() + Cols - 1) / Cols;
	const int32 LinesShown = ShopShown(ShopSection) / Cols;
	if (Lines > LinesShown)
	{
		const float BarTop = 256.0f, BarH = ShopSection == 0 ? 3 * 176.0f - 18.0f : 7 * 76.0f - 10.0f;
		P.Box(1004.0f, BarTop, 4.0f, BarH, WithAlpha(Paper, 0.12f));
		const float Knob = BarH * LinesShown / Lines;
		HudAbove(P, 1).Box(1004.0f, BarTop + (BarH - Knob) * ShopScroll / FMath::Max(1, Lines - LinesShown), 4.0f, Knob, Gold);
	}
	// The card wearing it, and what it costs.
	if (Items.IsValidIndex(ShopCursor))
	{
		const ChaosImpactShop::FItem* Item = Items[ShopCursor];
		FChaosImpactProfileCard Card = PC::MakeOwn(PC::GetOwnName(Controller.Get()));
		if (Item->Kind == ChaosImpactShop::EKind::Background)
		{
			Card.Background = static_cast<uint8>(Item->Background);
		}
		else
		{
			Card.Title = Item->Id;
		}
		const FPainter Right{Design, Elements, Layer + 300};
		PC::Paint(Right, FBox2D(FVector2D(1030.0, 280.0), FVector2D(1490.0, 510.0)), Card, Time);
		const FPainter T = HudAbove(Right, 60);
		const FString Name = Item->Kind == ChaosImpactShop::EKind::Background ? PC::GetBackgroundName(Item->Background) : FString(Item->Title);
		T.Text(Item->Kind == ChaosImpactShop::EKind::Background ? TEXT("プロフィール背景") : TEXT("称号"), 1030.0f, 532.0f, 16.0f, WithAlpha(Paper, 0.6f), ETextAlign::Left, TEXT("Bold"));
		HudText3D(T, Name, 1030.0f, 556.0f, HudFit(Name, 30.0f, 460.0f, TEXT("BlackItalic")), Paper);
		const bool bOwned = ChaosImpactShop::IsOwned(Item->Id);
		const int64 Short = Item->Price - ChaosImpactShop::GetCoins();
		const FString State = bOwned ? FString(TEXT("購入済み ・ プロフィールで設定できます"))
			: Short > 0 ? FString::Printf(TEXT("コインが %s 足りません"), *Num(Short))
			: ChaosImpactHints::Text(Device, *FString::Printf(TEXT("{Confirm}  %s コインで買う"), *Num(Item->Price)));
		const bool bDenied = Now - ShopDeniedAt < 0.6;
		T.Text(State, 1030.0f, 612.0f, HudFit(State, 20.0f, 460.0f, TEXT("Black")), bOwned ? WithAlpha(Paper, 0.65f) : Short > 0 ? (bDenied ? Fire : WithAlpha(Fire, 0.85f)) : Gold,
			ETextAlign::Left, TEXT("Black"));
		if (Now - ShopBoughtAt < 1.6)
		{
			const float Pop = EaseOut(static_cast<float>(Now - ShopBoughtAt) / 0.25f);
			HudText3D(HudAbove(T, 2), TEXT("購入しました！"), 1260.0f, 650.0f - 10.0f * Pop, 30.0f, Gold, ETextAlign::Center);
		}
	}
	P.Text(TEXT("コインは 対戦・アドベンチャー・実績 でたまります"), 1030.0f, 744.0f, 16.0f, WithAlpha(Paper, 0.55f), ETextAlign::Left, TEXT("Bold"));
	// 買いますか？
	if (bShopAsk && Items.IsValidIndex(ShopCursor))
	{
		const ChaosImpactShop::FItem* Item = Items[ShopCursor];
		const FPainter Ask{Design, Elements, Layer + 600};
		Ask.Box(-400.0f, -300.0f, 2400.0f, 1500.0f, FLinearColor(0.0f, 0.0f, 0.02f, 0.6f));
		RoundedBox(HudAbove(Ask, 1), 520.0f, 340.0f, 560.0f, 280.0f, 22.0f, WithAlpha(Gold, 0.9f));
		RoundedBox(HudAbove(Ask, 2), 524.0f, 344.0f, 552.0f, 272.0f, 20.0f, FLinearColor(0.03f, 0.04f, 0.1f, 0.99f));
		const FString Name = Item->Kind == ChaosImpactShop::EKind::Background ? PC::GetBackgroundName(Item->Background) : FString(Item->Title);
		const FString Question = FString::Printf(TEXT("「%s」を"), *Name);
		const FString Question2 = FString::Printf(TEXT("%s コインで買いますか？"), *Num(Item->Price));
		HudAbove(Ask, 3).Text(Question, 800.0f, 380.0f, HudFit(Question, 26.0f, 500.0f, TEXT("Black")), Paper, ETextAlign::Center, TEXT("Black"));
		HudAbove(Ask, 3).Text(Question2, 800.0f, 426.0f, 24.0f, Gold, ETextAlign::Center, TEXT("Black"));
		static const TCHAR* const Answers[2] = {TEXT("はい"), TEXT("いいえ")};
		for (int32 Choice = 0; Choice < 2; ++Choice)
		{
			const FBox2D R = ShopAskRect(Choice);
			const bool bOn = Choice == ShopAskChoice;
			RoundedBox(HudAbove(Ask, 3), static_cast<float>(R.Min.X), static_cast<float>(R.Min.Y), static_cast<float>(R.GetSize().X), static_cast<float>(R.GetSize().Y), 14.0f,
				bOn ? Gold : FLinearColor(0.12f, 0.15f, 0.3f, 1.0f));
			HudAbove(Ask, 4).Text(Answers[Choice], static_cast<float>(R.GetCenter().X), static_cast<float>(R.Min.Y) + 14.0f, 26.0f, bOn ? Ink : Paper, ETextAlign::Center, TEXT("Black"));
		}
	}
}

void UChaosImpactCollectionBoard::SetTab(const ETab InTab)
{
	bIconPicker = false;
	bListPicker = false;
	bBackgroundPicker = false;
	Tab = InTab;
	TabAt = FPlatformTime::Seconds();
	HistoryAt = TabAt;
	Hovered = INDEX_NONE;
}

void UChaosImpactCollectionBoard::SetHistoryMode(const int32 Mode)
{
	const int32 Next = (Mode + HistoryModes) % HistoryModes;
	if (Next == HistoryMode)
	{
		return;
	}
	HistoryMode = Next;
	HistoryAt = FPlatformTime::Seconds();
	MovedAt = HistoryAt;
	Sound(true);
}

bool UChaosImpactCollectionBoard::ConsumeLeave()
{
	const bool bWas = bLeave;
	bLeave = false;
	return bWas;
}

void UChaosImpactCollectionBoard::Tick(const float DeltaSeconds)
{
	UpdateViewer(DeltaSeconds);
}

int32 UChaosImpactCollectionBoard::GetSelected() const
{
	switch (Tab)
	{
	case ETab::Profile: return ProfileRow;
	case ETab::Achievements: return AchievementSelected;
	case ETab::CharacterDex: return CharacterSelected;
	case ETab::BallDex: return BallSelected;
	case ETab::FusionDex: return FusionRow * 32 + FusionCol;
	case ETab::BallHistory: return HistoryMode;
	default: return MasterySelected;
	}
}

void UChaosImpactCollectionBoard::RebuildAchievementList()
{
	AchievementList.Reset();
	const TArray<FChaosImpactAchievement>& All = ChaosImpactRecords::GetAchievements();
	const UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
	// Earned first (newest at the top), then the rest in their order.
	TArray<int32> Earned;
	TArray<int32> Rest;
	for (int32 Index = 0; Index < All.Num(); ++Index)
	{
		if (AchievementGroup > 0 && All[Index].Group != Groups[AchievementGroup])
		{
			continue;
		}
		(R.HasAchievement(All[Index].Id) ? Earned : Rest).Add(Index);
	}
	Earned.Sort([&](const int32 A, const int32 B)
	{
		const FChaosImpactAchievementRecord* RA = R.Achievements.FindByPredicate([&](const FChaosImpactAchievementRecord& X) { return X.Id == All[A].Id; });
		const FChaosImpactAchievementRecord* RB = R.Achievements.FindByPredicate([&](const FChaosImpactAchievementRecord& X) { return X.Id == All[B].Id; });
		return RA && RB ? RA->At > RB->At : A < B;
	});
	AchievementList = MoveTemp(Earned);
	AchievementList.Append(Rest);
	AchievementSelected = FMath::Clamp(AchievementSelected, 0, FMath::Max(0, AchievementList.Num() - 1));
	KeepScroll();
}

int32 UChaosImpactCollectionBoard::CountInTab() const
{
	switch (Tab)
	{
	case ETab::Profile: return ProfileRows;
	case ETab::Achievements: return AchievementList.Num();
	case ETab::CharacterDex: return ChaosImpactRecords::CharacterCount();
	case ETab::BallDex: return ChaosImpactRecords::GetDexBalls().Num();
	case ETab::FusionDex: return 0;
	case ETab::BallHistory: return 0;
	case ETab::Shop: return 0;
	default: return ChaosImpactRecords::CharacterCount();
	}
}

void UChaosImpactCollectionBoard::KeepScroll()
{
	AchievementScroll = FMath::Clamp(AchievementScroll, FMath::Max(0, AchievementSelected - AchievementRows + 1), AchievementSelected);
	AchievementScroll = FMath::Clamp(AchievementScroll, 0, FMath::Max(0, AchievementList.Num() - AchievementRows));
}

void UChaosImpactCollectionBoard::Sound(const bool bMoved) const
{
	ChaosImpactSfx::Play2D(Controller.Get(), bMoved ? EChaosImpactSfx::UiSelect : EChaosImpactSfx::UiDeny);
}

void UChaosImpactCollectionBoard::Back()
{
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
	bLeave = true;
}

void UChaosImpactCollectionBoard::StepProfile(const int32 Step)
{
	const TArray<FChoice> Choices = ProfileChoices(ProfileRow);
	if (Choices.Num() <= 1)
	{
		Sound(false);
		return;
	}
	const int32 Now = CurrentChoice(ProfileRow, Choices);
	const FChoice& Next = Choices[(Now + Step + Choices.Num()) % Choices.Num()];
	ApplyChoice(ProfileRow, Next.Value, Next.Id);
	MovedAt = FPlatformTime::Seconds();
	Sound(true);
}

void UChaosImpactCollectionBoard::ApplyChoice(const int32 Row, const int32 Value, const FName Id)
{
	struct FNext { int32 Value; FName Id; } Next{Value, Id};
	UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
	switch (Row)
	{
	case 0: R.CardIcon = Next.Value; break;
	case 1: R.CardTitle = Next.Id; break;
	case 2: R.CardFavorite = Next.Value; break;
	case 6: R.CardBackground = Next.Value; break;
	default:
		R.CardShowcase.SetNum(3);
		R.CardShowcase[Row - 3] = Next.Id;
		break;
	}
	ChaosImpactRecords::Save();
}

void UChaosImpactCollectionBoard::Move(const int32 DX, const int32 DY)
{
	if (bIconPicker) { MoveIconCursor(DX, DY); return; }
	if (bListPicker) { MoveListCursor(DY); return; }
	if (bBackgroundPicker) { MoveBackgroundCursor(DX, DY); return; }
	const int32 Before = GetSelected();
	switch (Tab)
	{
	case ETab::Profile:
		// (Sideways does nothing: each row is chosen from its list.)
		ProfileRow = FMath::Clamp(ProfileRow + DY, 0, ProfileRows - 1);
		break;
	case ETab::Achievements:
		if (DX != 0)
		{
			AchievementGroup = (AchievementGroup + DX + GroupCount) % GroupCount;
			AchievementSelected = 0;
			AchievementScroll = 0;
			RebuildAchievementList();
			Sound(true);
			return;
		}
		AchievementSelected = FMath::Clamp(AchievementSelected + DY, 0, FMath::Max(0, AchievementList.Num() - 1));
		KeepScroll();
		break;
	case ETab::CharacterDex:
	{
		const int32 Count = ChaosImpactRecords::CharacterCount();
		const int32 Next = CharacterSelected + DX + DY * DexCols;
		CharacterSelected = DY != 0 && (Next < 0 || Next >= Count) ? CharacterSelected : (Next + Count) % Count;
		break;
	}
	case ETab::BallDex:
	{
		const int32 Count = ChaosImpactRecords::GetDexBalls().Num();
		const int32 Next = BallSelected + DX + DY * BallCols;
		BallSelected = DY != 0 && (Next < 0 || Next >= Count) ? BallSelected : (Next + Count) % Count;
		break;
	}
	case ETab::BallHistory:
		// Sideways: what is counted.
		if (DX != 0)
		{
			SetHistoryMode(HistoryMode + DX);
		}
		return;
	case ETab::FusionDex:
	{
		// The chart's lower half: a row's columns run up to the diagonal.
		const int32 Kinds = ChaosImpactFusion::GetFusionKinds().Num();
		FusionRow = FMath::Clamp(FusionRow + DY, 0, Kinds - 1);
		FusionCol = FMath::Clamp(FusionCol + DX, 0, FusionRow);
		break;
	}
	default:
	{
		const int32 Count = ChaosImpactRecords::CharacterCount();
		const int32 Next = MasterySelected + DX + DY * MasteryCols;
		MasterySelected = DY != 0 && (Next < 0 || Next >= Count) ? MasterySelected : (Next + Count) % Count;
		break;
	}
	}
	if (GetSelected() != Before)
	{
		MovedAt = FPlatformTime::Seconds();
		Sound(true);
	}
}

bool UChaosImpactCollectionBoard::HandleKeyDown(const FKeyEvent& Event)
{
	if (!bOpen)
	{
		return false;
	}
	const FKey Raw = Event.GetKey();
	if (Raw.IsMouseButton())
	{
		return false;
	}
	const FKey Key = ChaosImpactSettings::ToMenuKey(Raw, Event.GetInputDeviceId().GetId());
	const bool bRepeat = Event.IsRepeat();
	if (bIconPicker)
	{
		return HandleIconPickerKey(Key, bRepeat);
	}
	if (bListPicker)
	{
		return HandleListPickerKey(Key, bRepeat);
	}
	if (bBackgroundPicker)
	{
		return HandleBackgroundPickerKey(Key, bRepeat);
	}
	if (Tab == ETab::Shop && HandleShopKey(Key, bRepeat))
	{
		return true;
	}
	if (bFullView)
	{
		// The full-screen view: turned by keys and stick, closed by もどる (or Y / F again).
		if (!bRepeat && (CbIsAny(Key, {EKeys::Gamepad_FaceButton_Right, EKeys::Escape, EKeys::BackSpace})
			|| CbIsAny(Raw, {EKeys::Gamepad_FaceButton_Top, EKeys::F})))
		{
			SetFullView(false);
			return true;
		}
		if (CbIsAny(Raw, {EKeys::J, EKeys::L, EKeys::I, EKeys::K, EKeys::Left, EKeys::Right, EKeys::Up, EKeys::Down,
			EKeys::Gamepad_DPad_Left, EKeys::Gamepad_DPad_Right, EKeys::Gamepad_DPad_Up, EKeys::Gamepad_DPad_Down}))
		{
			const bool bLeft = CbIsAny(Raw, {EKeys::J, EKeys::Left, EKeys::Gamepad_DPad_Left});
			const bool bRight = CbIsAny(Raw, {EKeys::L, EKeys::Right, EKeys::Gamepad_DPad_Right});
			const bool bUp = CbIsAny(Raw, {EKeys::I, EKeys::Up, EKeys::Gamepad_DPad_Up});
			const bool bDown = CbIsAny(Raw, {EKeys::K, EKeys::Down, EKeys::Gamepad_DPad_Down});
			ViewYaw += bLeft ? -15.0f : bRight ? 15.0f : 0.0f;
			ViewPitch = FMath::Clamp(ViewPitch + (bUp ? 10.0f : bDown ? -10.0f : 0.0f), -80.0f, 80.0f);
			ViewTouchedAt = FPlatformTime::Seconds();
		}
		else if (CbIsAny(Raw, {EKeys::Gamepad_LeftTrigger, EKeys::Gamepad_RightTrigger, EKeys::PageUp, EKeys::PageDown}))
		{
			const bool bIn = CbIsAny(Raw, {EKeys::Gamepad_RightTrigger, EKeys::PageUp});
			ViewZoom = FMath::Clamp(ViewZoom * (bIn ? 1.12f : 1.0f / 1.12f), 0.7f, 3.0f);
			ViewTouchedAt = FPlatformTime::Seconds();
		}
		return true;
	}
	if (!bRepeat && IsViewerUp() && CbIsAny(Raw, {EKeys::Gamepad_FaceButton_Top, EKeys::F}))
	{
		SetFullView(true);
		return true;
	}
	if ((Tab == ETab::CharacterDex || Tab == ETab::BallDex || Tab == ETab::FusionDex) && CbIsAny(Raw, {EKeys::J, EKeys::L, EKeys::I, EKeys::K}))
	{
		// The 図鑑's model by keys.
		ViewYaw += Raw == EKeys::J ? -15.0f : Raw == EKeys::L ? 15.0f : 0.0f;
		ViewPitch = FMath::Clamp(ViewPitch + (Raw == EKeys::I ? 10.0f : Raw == EKeys::K ? -10.0f : 0.0f), -80.0f, 80.0f);
		ViewTouchedAt = FPlatformTime::Seconds();
		return true;
	}
	if (CbIsAny(Key, {EKeys::Gamepad_DPad_Up, EKeys::Up, EKeys::W})) { Move(0, -1); }
	else if (CbIsAny(Key, {EKeys::Gamepad_DPad_Down, EKeys::Down, EKeys::S})) { Move(0, 1); }
	else if (CbIsAny(Key, {EKeys::Gamepad_DPad_Left, EKeys::Left, EKeys::A})) { Move(-1, 0); }
	else if (CbIsAny(Key, {EKeys::Gamepad_DPad_Right, EKeys::Right, EKeys::D})) { Move(1, 0); }
	else if (!bRepeat && CbIsAny(Key, {EKeys::Gamepad_LeftShoulder, EKeys::Q}))
	{
		int32 First = 0, Count = 1;
		GetTabGroup(First, Count);
		if (Count < 2)
		{
			return true;
		}
		SetTab(static_cast<ETab>(First + (static_cast<int32>(Tab) - First + Count - 1) % Count));
		Sound(true);
	}
	else if (!bRepeat && CbIsAny(Key, {EKeys::Gamepad_RightShoulder, EKeys::E, EKeys::Tab}))
	{
		int32 First = 0, Count = 1;
		GetTabGroup(First, Count);
		if (Count < 2)
		{
			return true;
		}
		SetTab(static_cast<ETab>(First + (static_cast<int32>(Tab) - First + 1) % Count));
		Sound(true);
	}
	else if (!bRepeat && Tab == ETab::Profile && CbIsAny(Key, {EKeys::Gamepad_FaceButton_Bottom, EKeys::Enter, EKeys::SpaceBar})) { OpenProfilePicker(ProfileRow); }
	else if (!bRepeat && CbIsAny(Key, {EKeys::Gamepad_FaceButton_Right, EKeys::Escape, EKeys::BackSpace})) { Back(); }
	else if (CbIsAny(Key, {EKeys::Gamepad_LeftTrigger, EKeys::PageUp}) && Tab == ETab::Achievements) { Move(0, -AchievementRows); }
	else if (CbIsAny(Key, {EKeys::Gamepad_RightTrigger, EKeys::PageDown}) && Tab == ETab::Achievements) { Move(0, AchievementRows); }
	return true;
}

bool UChaosImpactCollectionBoard::HandleAnalog(const FAnalogInputEvent& Event)
{
	if (bOpen && (Tab == ETab::CharacterDex || Tab == ETab::BallDex || Tab == ETab::FusionDex) && (Event.GetKey() == EKeys::Gamepad_RightX || Event.GetKey() == EKeys::Gamepad_RightY))
	{
		const float Value = FMath::Abs(Event.GetAnalogValue()) < 0.2f ? 0.0f : Event.GetAnalogValue();
		(Event.GetKey() == EKeys::Gamepad_RightX ? ViewStick.X : ViewStick.Y) = Value;
		return true;
	}
	if (!bOpen)
	{
		return false;
	}
	if (bFullView)
	{
		// (The left stick turns it too while it fills the screen.)
		if (Event.GetKey() == EKeys::Gamepad_LeftX || Event.GetKey() == EKeys::Gamepad_LeftY)
		{
			const float Value = FMath::Abs(Event.GetAnalogValue()) < 0.2f ? 0.0f : Event.GetAnalogValue();
			(Event.GetKey() == EKeys::Gamepad_LeftX ? ViewStick.X : ViewStick.Y) = Value;
		}
		return true;
	}
	if (Event.GetKey() != EKeys::Gamepad_LeftY && Event.GetKey() != EKeys::Gamepad_LeftX)
	{
		return true;
	}
	const bool bY = Event.GetKey() == EKeys::Gamepad_LeftY;
	const float Value = Event.GetAnalogValue();
	const double Now = FPlatformTime::Seconds();
	if (FMath::Abs(Value) < 0.5f)
	{
		bStickHeld = false;
		return true;
	}
	if (!bStickHeld || Now >= StickRepeatAt)
	{
		StickRepeatAt = Now + (bStickHeld ? 0.11 : 0.34);
		bStickHeld = true;
		if (bY)
		{
			Move(0, Value > 0.0f ? -1 : 1);
		}
		else
		{
			Move(Value > 0.0f ? 1 : -1, 0);
		}
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------- where things are
void UChaosImpactCollectionBoard::GetTabGroup(int32& OutFirst, int32& OutCount) const
{
	const bool bDex = Tab == ETab::CharacterDex || Tab == ETab::BallDex || Tab == ETab::FusionDex || Tab == ETab::BallHistory;
	OutFirst = bDex ? static_cast<int32>(ETab::CharacterDex) : static_cast<int32>(Tab);
	OutCount = bDex ? 4 : 1;
}

const TCHAR* UChaosImpactCollectionBoard::GetPageTitle() const
{
	switch (Tab)
	{
	case ETab::Profile: return TEXT("PROFILE");
	case ETab::Achievements: return TEXT("TROPHY");
	case ETab::Mastery: return TEXT("MASTERY");
	case ETab::Shop: return TEXT("SHOP");
	default: return TEXT("BOOK");
	}
}

FBox2D UChaosImpactCollectionBoard::TabRect(const int32 Index) const
{
	int32 First = 0, Count = 1;
	GetTabGroup(First, Count);
	const float X = 110.0f + (Index - First) * 290.0f;
	return FBox2D(FVector2D(X, 150.0), FVector2D(X + 276.0f, 206.0));
}

FBox2D UChaosImpactCollectionBoard::HistoryModeRect(const int32 Mode) const
{
	const float X = 110.0f + Mode * 152.0f;
	return FBox2D(FVector2D(X, 224.0), FVector2D(X + 140.0f, 266.0));
}

FBox2D UChaosImpactCollectionBoard::BackRect() const
{
	return FBox2D(FVector2D(110.0, 818.0), FVector2D(370.0, 876.0));
}

FBox2D UChaosImpactCollectionBoard::ProfileRowRect(const int32 Row) const
{
	const float Y = 236.0f + Row * 78.0f;
	return FBox2D(FVector2D(900.0, Y), FVector2D(1490.0, Y + 66.0f));
}

FBox2D UChaosImpactCollectionBoard::AchievementGroupRect(const int32 Group) const
{
	const float X = 110.0f + Group * 153.0f;
	return FBox2D(FVector2D(X, 286.0), FVector2D(X + 145.0f, 326.0));
}

FBox2D UChaosImpactCollectionBoard::AchievementRowRect(const int32 Visible) const
{
	const float Y = 344.0f + Visible * 76.0f;
	return FBox2D(FVector2D(110.0, Y), FVector2D(1490.0, Y + 68.0f));
}

FBox2D UChaosImpactCollectionBoard::CharacterCell(const int32 Index) const
{
	const float X = 110.0f + (Index % DexCols) * 136.0f;
	const float Y = 260.0f + (Index / DexCols) * 136.0f;
	return FBox2D(FVector2D(X, Y), FVector2D(X + 120.0f, Y + 120.0f));
}

FBox2D UChaosImpactCollectionBoard::BallCell(const int32 Index) const
{
	const float X = 110.0f + (Index % BallCols) * 112.0f;
	const float Y = 260.0f + (Index / BallCols) * 112.0f;
	return FBox2D(FVector2D(X, Y), FVector2D(X + 100.0f, Y + 100.0f));
}

FBox2D UChaosImpactCollectionBoard::MasteryCell(const int32 Index) const
{
	const float X = 110.0f + (Index % MasteryCols) * 346.0f;
	const float Y = 232.0f + (Index / MasteryCols) * 132.0f;
	return FBox2D(FVector2D(X, Y), FVector2D(X + 334.0f, Y + 124.0f));
}

// ---------------------------------------------------------------------------------------------------- mouse
void UChaosImpactCollectionBoard::HandleMouseMove(const FVector2D& At)
{
	if (bViewDrag)
	{
		if (FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton))
		{
			const FVector2D Delta = At - ViewDragFrom;
			// (Dragged right, it turns right: the way the hand goes.)
			ViewYaw += static_cast<float>(Delta.X) * 0.6f;
			ViewPitch = FMath::Clamp(ViewPitch + static_cast<float>(Delta.Y) * 0.4f, -80.0f, 80.0f);
			ViewDragFrom = At;
			ViewTouchedAt = FPlatformTime::Seconds();
			return;
		}
		bViewDrag = false;
	}
	if (!bOpen)
	{
		return;
	}
	if (bListPicker)
	{
		const int32 Count = ProfileChoices(ListRow).Num();
		for (int32 Visible = 0; Visible < ListRowsShown && ListScroll + Visible < Count; ++Visible)
		{
			if (ListItemRect(Visible).IsInside(At) && ListScroll + Visible != ListCursor)
			{
				ListCursor = ListScroll + Visible;
				MovedAt = FPlatformTime::Seconds();
				Sound(true);
			}
		}
		return;
	}
	if (bBackgroundPicker)
	{
		const int32 Count = BackgroundsIn(BgSection).Num();
		for (int32 Visible = 0; Visible < BgRowsShown * BgCols && BgScroll * BgCols + Visible < Count; ++Visible)
		{
			if (BackgroundCell(Visible).IsInside(At) && BgScroll * BgCols + Visible != BgCursor)
			{
				BgCursor = BgScroll * BgCols + Visible;
				MovedAt = FPlatformTime::Seconds();
				Sound(true);
			}
		}
		return;
	}
	// (2026-11-26, the user: on the 図鑑 pages a cursor resting on something does not choose it; a click does.)
	const bool bClickOnly = Tab == ETab::CharacterDex || Tab == ETab::BallDex || Tab == ETab::FusionDex || Tab == ETab::Mastery || Tab == ETab::Achievements;
	if (bClickOnly && !bClickSelect && !IsAnyPickerOpen())
	{
		return;
	}
	if (!bIconPicker && Tab == ETab::FusionDex)
	{
		const int32 Kinds = ChaosImpactFusion::GetFusionKinds().Num();
		for (int32 Row = 0; Row < Kinds; ++Row)
		{
			for (int32 Col = 0; Col <= Row; ++Col)
			{
				if (FusionCell(Row, Col).IsInside(At) && (Row != FusionRow || Col != FusionCol))
				{
					FusionRow = Row;
					FusionCol = Col;
					MovedAt = FPlatformTime::Seconds();
					Sound(true);
				}
			}
		}
		return;
	}
	if (bIconPicker)
	{
		const int32 Count = IconCells(IconSection).Num();
		for (int32 Visible = 0; Visible < IconRowsShown * IconCols && IconScroll * IconCols + Visible < Count; ++Visible)
		{
			if (IconCell(Visible, 0).IsInside(At) && IconScroll * IconCols + Visible != IconRow)
			{
				IconRow = IconScroll * IconCols + Visible;
				MovedAt = FPlatformTime::Seconds();
				Sound(true);
			}
		}
		return;
	}
	int32 Over = INDEX_NONE;
	const int32 Count = CountInTab();
	for (int32 Index = 0; Index < Count && Over == INDEX_NONE; ++Index)
	{
		const FBox2D Box = Tab == ETab::Profile ? ProfileRowRect(Index) : Tab == ETab::CharacterDex ? CharacterCell(Index)
			: Tab == ETab::BallDex ? BallCell(Index) : Tab == ETab::Mastery ? MasteryCell(Index)
			: (Index >= AchievementScroll && Index < AchievementScroll + AchievementRows ? AchievementRowRect(Index - AchievementScroll) : FBox2D(ForceInit));
		Over = Box.bIsValid && Box.IsInside(At) ? Index : INDEX_NONE;
	}
	if (Over != INDEX_NONE && Over != Hovered && Over != GetSelected())
	{
		switch (Tab)
		{
		case ETab::Profile: ProfileRow = Over; break;
		case ETab::Achievements: AchievementSelected = Over; break;
		case ETab::CharacterDex: CharacterSelected = Over; break;
		case ETab::BallDex: BallSelected = Over; break;
		default: MasterySelected = Over; break;
		}
		MovedAt = FPlatformTime::Seconds();
		Sound(true);
	}
	Hovered = Over;
}

void UChaosImpactCollectionBoard::HandleMouseDown(const FVector2D& At)
{
	if (bFullView)
	{
		if (FullCloseRect().IsInside(At))
		{
			SetFullView(false);
			return;
		}
		bViewDrag = true;
		ViewDragFrom = At;
		ViewTouchedAt = FPlatformTime::Seconds();
		return;
	}
	if (IsViewerUp() && FullButtonRect().IsInside(At))
	{
		SetFullView(true);
		return;
	}
	if (bOpen && (Tab == ETab::CharacterDex || Tab == ETab::BallDex || Tab == ETab::FusionDex) && IsValid(Viewer) && ViewerKey != INDEX_NONE && ViewerRect().IsInside(At))
	{
		bViewDrag = true;
		ViewDragFrom = At;
		ViewTouchedAt = FPlatformTime::Seconds();
		return;
	}
	if (bOpen && !IsAnyPickerOpen() && (Tab == ETab::CharacterDex || Tab == ETab::BallDex || Tab == ETab::FusionDex || Tab == ETab::Mastery))
	{
		// A click chooses (hovering does not).
		TGuardValue<bool> Clicking(bClickSelect, true);
		Hovered = INDEX_NONE;
		HandleMouseMove(At);
	}
	if (!bOpen)
	{
		return;
	}
	int32 TabsFirst = 0, TabsCount = 1;
	GetTabGroup(TabsFirst, TabsCount);
	for (int32 Index = TabsFirst; TabsCount > 1 && Index < TabsFirst + TabsCount; ++Index)
	{
		if (TabRect(Index).IsInside(At) && Index != static_cast<int32>(Tab))
		{
			SetTab(static_cast<ETab>(Index));
			Sound(true);
			return;
		}
	}
	if (Tab == ETab::BallHistory)
	{
		for (int32 Mode = 0; Mode < HistoryModes; ++Mode)
		{
			if (HistoryModeRect(Mode).IsInside(At))
			{
				SetHistoryMode(Mode);
				return;
			}
		}
	}
	const FBox2D Panel(FVector2D(880.0, 210.0), FVector2D(1500.0, 812.0));
	if (Tab == ETab::Shop)
	{
		if (bShopAsk)
		{
			for (int32 Choice = 0; Choice < 2; ++Choice)
			{
				if (ShopAskRect(Choice).IsInside(At))
				{
					ShopAskChoice = Choice;
					HandleShopKey(EKeys::Enter, false);
					return;
				}
			}
			bShopAsk = false;
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
			return;
		}
		for (int32 Section = 0; Section < 2; ++Section)
		{
			if (ShopSectionRect(Section).IsInside(At) && Section != ShopSection)
			{
				ShopSection = Section;
				ShopCursor = 0;
				ShopScroll = 0;
				Sound(true);
				return;
			}
		}
		const int32 Count = ShopItemsIn(ShopSection).Num();
		for (int32 Visible = 0; Visible < ShopShown(ShopSection) && ShopScroll * ShopCols(ShopSection) + Visible < Count; ++Visible)
		{
			if (ShopCell(Visible).IsInside(At))
			{
				const int32 Index = ShopScroll * ShopCols(ShopSection) + Visible;
				if (Index == ShopCursor)
				{
					TryBuy();
				}
				else
				{
					ShopCursor = Index;
					Sound(true);
				}
				return;
			}
		}
		if (BackRect().IsInside(At))
		{
			Back();
		}
		return;
	}
	if (bListPicker)
	{
		const int32 Count = ProfileChoices(ListRow).Num();
		for (int32 Visible = 0; Visible < ListRowsShown && ListScroll + Visible < Count; ++Visible)
		{
			if (ListItemRect(Visible).IsInside(At))
			{
				ListCursor = ListScroll + Visible;
				ChooseListItem();
				return;
			}
		}
		if (!Panel.IsInside(At))
		{
			ClosePickers(true);
		}
		return;
	}
	if (bBackgroundPicker)
	{
		for (int32 Section = 0; Section < ChaosImpactProfileCard::BackgroundSections; ++Section)
		{
			if (BackgroundSectionRect(Section).IsInside(At) && Section != BgSection)
			{
				BgSection = Section;
				BgCursor = 0;
				BgScroll = 0;
				Sound(true);
				return;
			}
		}
		const int32 Count = BackgroundsIn(BgSection).Num();
		for (int32 Visible = 0; Visible < BgRowsShown * BgCols && BgScroll * BgCols + Visible < Count; ++Visible)
		{
			if (BackgroundCell(Visible).IsInside(At))
			{
				BgCursor = BgScroll * BgCols + Visible;
				ChooseBackground();
				return;
			}
		}
		if (!Panel.IsInside(At))
		{
			ClosePickers(true);
		}
		return;
	}
	if (bIconPicker)
	{
		for (int32 Section = 0; Section < IconSections; ++Section)
		{
			if (IconSectionRect(Section).IsInside(At) && Section != IconSection)
			{
				IconSection = Section;
				IconRow = 0;
				IconFrame = 0;
				IconScroll = 0;
				Sound(true);
				return;
			}
		}
		const int32 Count = IconCells(IconSection).Num();
		for (int32 Visible = 0; Visible < IconRowsShown * IconCols && IconScroll * IconCols + Visible < Count; ++Visible)
		{
			if (IconCell(Visible, 0).IsInside(At))
			{
				IconRow = IconScroll * IconCols + Visible;
				ChooseIcon();
				return;
			}
		}
		if (!FBox2D(FVector2D(880.0, 210.0), FVector2D(1500.0, 812.0)).IsInside(At))
		{
			// A click outside closes it.
			bIconPicker = false;
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
		}
		return;
	}
	if (BackRect().IsInside(At))
	{
		Back();
		return;
	}
	if (Tab == ETab::Achievements)
	{
		for (int32 Group = 0; Group < GroupCount; ++Group)
		{
			if (AchievementGroupRect(Group).IsInside(At) && Group != AchievementGroup)
			{
				AchievementGroup = Group;
				AchievementSelected = 0;
				AchievementScroll = 0;
				RebuildAchievementList();
				Sound(true);
				return;
			}
		}
	}
	if (Tab == ETab::Profile)
	{
		for (int32 Row = 0; Row < ProfileRows; ++Row)
		{
			const FBox2D R = ProfileRowRect(Row);
			if (R.IsInside(At))
			{
				ProfileRow = Row;
				OpenProfilePicker(Row);
				return;
			}
		}
	}
	TGuardValue<bool> Clicking(bClickSelect, true);
	HandleMouseMove(At);
}

void UChaosImpactCollectionBoard::HandleWheel(const FVector2D&, const float Delta)
{
	if (bOpen && (Tab == ETab::CharacterDex || Tab == ETab::BallDex || Tab == ETab::FusionDex || bFullView) && IsValid(Viewer))
	{
		ViewZoom = FMath::Clamp(ViewZoom * (Delta > 0.0f ? 1.12f : 1.0f / 1.12f), 0.7f, 3.0f);
		ViewTouchedAt = FPlatformTime::Seconds();
		return;
	}
	if (bOpen && Tab == ETab::Shop && !bShopAsk)
	{
		// The shop's list, a line at a time (the cursor kept on it).
		const int32 Cols = ShopCols(ShopSection);
		const int32 Count = ShopItemsIn(ShopSection).Num();
		const int32 Lines = (Count + Cols - 1) / Cols;
		const int32 Shown = ShopShown(ShopSection) / Cols;
		ShopScroll = FMath::Clamp(ShopScroll + (Delta > 0.0f ? -1 : 1), 0, FMath::Max(0, Lines - Shown));
		ShopCursor = FMath::Clamp(ShopCursor, ShopScroll * Cols, FMath::Min(Count - 1, (ShopScroll + Shown) * Cols - 1));
		return;
	}
	if (bOpen && bListPicker)
	{
		const int32 Count = ProfileChoices(ListRow).Num();
		ListScroll = FMath::Clamp(ListScroll + (Delta > 0.0f ? -1 : 1), 0, FMath::Max(0, Count - ListRowsShown));
		ListCursor = FMath::Clamp(ListCursor, ListScroll, FMath::Min(Count - 1, ListScroll + ListRowsShown - 1));
		return;
	}
	if (bOpen && bBackgroundPicker)
	{
		const int32 Rows = (BackgroundsIn(BgSection).Num() + BgCols - 1) / BgCols;
		BgScroll = FMath::Clamp(BgScroll + (Delta > 0.0f ? -1 : 1), 0, FMath::Max(0, Rows - BgRowsShown));
		BgCursor = FMath::Clamp(BgCursor, BgScroll * BgCols, FMath::Min(BackgroundsIn(BgSection).Num() - 1, (BgScroll + BgRowsShown) * BgCols - 1));
		return;
	}
	if (bOpen && bIconPicker)
	{
		const int32 Count = IconCells(IconSection).Num();
		if (Count == 0)
		{
			return;
		}
		const int32 Lines = (Count + IconCols - 1) / IconCols;
		IconScroll = FMath::Clamp(IconScroll + (Delta > 0.0f ? -1 : 1), 0, FMath::Max(0, Lines - IconRowsShown));
		IconRow = FMath::Clamp(IconRow, IconScroll * IconCols, FMath::Min(Count - 1, (IconScroll + IconRowsShown) * IconCols - 1));
		return;
	}
	if (bOpen && Tab == ETab::Achievements)
	{
		AchievementScroll = FMath::Clamp(AchievementScroll + (Delta > 0.0f ? -1 : 1), 0, FMath::Max(0, AchievementList.Num() - AchievementRows));
		AchievementSelected = FMath::Clamp(AchievementSelected, AchievementScroll, AchievementScroll + AchievementRows - 1);
	}
}

// ---------------------------------------------------------------------------------------------------- painting
int32 UChaosImpactCollectionBoard::Paint(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer) const
{
	if (!bOpen)
	{
		return Layer;
	}
	const float Time = static_cast<float>(FPlatformTime::Seconds() - OpenedAt);
	PaintTabs(Design, Elements, Layer, Time);
	const int32 Body = Layer + 20;
	switch (Tab)
	{
	case ETab::Profile: PaintProfile(Design, Elements, Body, Time); break;
	case ETab::Achievements: PaintAchievements(Design, Elements, Body, Time); break;
	case ETab::CharacterDex: PaintCharacterDex(Design, Elements, Body, Time); break;
	case ETab::BallDex: PaintBallDex(Design, Elements, Body, Time); break;
	case ETab::FusionDex: PaintFusionDex(Design, Elements, Body, Time); break;
	case ETab::BallHistory: PaintBallHistory(Design, Elements, Body, Time); break;
	case ETab::Shop: PaintShop(Design, Elements, Body, Time); break;
	default: PaintMastery(Design, Elements, Body, Time); break;
	}
	PaintFooter(Design, Elements, Layer + 400, Time);
	if (bFullView)
	{
		// (Above every page's own layers: the ボール図鑑's panel sits 500 up.)
		PaintFullView(Design, Elements, Layer + 3000, Time);
		return Layer + 3200;
	}
	return Layer + 460;
}

void UChaosImpactCollectionBoard::PaintTabs(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time) const
{
	const FPainter P{Design, Elements, Layer};
	const int32 Unseen = ChaosImpactRecords::CountUnseen();
	int32 TabsFirst = 0, TabsCount = 1;
	GetTabGroup(TabsFirst, TabsCount);
	if (TabsCount < 2)
	{
		// A page alone: no tabs.
		return;
	}
	for (int32 Index = TabsFirst; Index < TabsFirst + TabsCount; ++Index)
	{
		const FBox2D R = TabRect(Index);
		const bool bOn = Index == static_cast<int32>(Tab);
		const float X = static_cast<float>(R.Min.X), Y = static_cast<float>(R.Min.Y);
		const float W = static_cast<float>(R.GetSize().X), H = static_cast<float>(R.GetSize().Y);
		const FGeometry Lean = MakeSkewed(Design, X, Y, W, H, -0.2f);
		const FPainter T{Lean, Elements, Layer + Index * 6};
		T.Box(5.0f, 6.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.45f));
		HudPoly(HudAbove(T, 1), {FVector2D(0.0, 0.0), FVector2D(W, 0.0), FVector2D(W, H), FVector2D(0.0, H)},
			bOn ? MakeFill(FLinearColor(1.0f, 0.86f, 0.35f), Gold) : MakeFill(FLinearColor(0.1f, 0.13f, 0.26f, 0.96f), FLinearColor(0.03f, 0.04f, 0.1f, 0.96f)), 3);
		const FLinearColor Ink2 = bOn ? Ink : Paper;
		HudAbove(T, 2).Text(TabEnglish[Index], 14.0f, 4.0f, 13.0f, WithAlpha(Ink2, 0.6f), ETextAlign::Left, TEXT("BlackItalic"));
		const float Size = HudFit(TabNames[Index], 24.0f, W - 30.0f);
		HudAbove(T, 2).Text(TabNames[Index], W * 0.5f, 18.0f, Size, Ink2, ETextAlign::Center, TEXT("Black"));
		if (Index == static_cast<int32>(ETab::Achievements) && Unseen > 0)
		{
			// NEW on the 実績 tab while there are some not looked at.
			const FVector2D Badge(W - 6.0f, 2.0f);
			HudAbove(T, 3).Disc(Badge, 16.0f, Fire);
			HudAbove(T, 4).Text(TEXT("NEW"), static_cast<float>(Badge.X), static_cast<float>(Badge.Y) - 8.0f, 11.0f, Paper, ETextAlign::Center, TEXT("Black"));
		}
	}
	// Which keys change the tab (the device in use).
	const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(Controller.Get());
	const FString Keys = ChaosImpactHints::Text(Device, TEXT("{LB|Q} {RB|E}  タブ切替"));
	P.Text(Keys, 1490.0f, 116.0f, HudFit(Keys, 18.0f, 400.0f, TEXT("Bold")), WithAlpha(Paper, 0.7f), ETextAlign::Right, TEXT("Bold"));
	(void)Time;
}

void UChaosImpactCollectionBoard::PaintViewerPicture(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const FBox2D& Box) const
{
	if (!IsValid(Viewer) || !Viewer->GetPicture())
	{
		return;
	}
	if (ViewerBrush.GetResourceObject() != Viewer->GetPicture())
	{
		ViewerBrush.SetResourceObject(Viewer->GetPicture());
		ViewerBrush.DrawAs = ESlateBrushDrawType::Image;
	}
	const FVector2D Size = Box.GetSize();
	ViewerBrush.ImageSize = Size;
	FSlateDrawElement::MakeBox(Elements, Layer, Design.ToPaintGeometry(FVector2f(Size), FSlateLayoutTransform(FVector2f(Box.Min))), &ViewerBrush);
}

void UChaosImpactCollectionBoard::PaintFullButton(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer) const
{
	const FPainter P{Design, Elements, Layer};
	const FBox2D R = FullButtonRect();
	const float X = static_cast<float>(R.Min.X), Y = static_cast<float>(R.Min.Y);
	const float W = static_cast<float>(R.GetSize().X), H = static_cast<float>(R.GetSize().Y);
	RoundedBox(P, X, Y, W, H, H * 0.5f, FLinearColor(0.02f, 0.03f, 0.08f, 0.85f));
	const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(Controller.Get());
	const FString Label = ChaosImpactHints::Text(Device, TEXT("{Y|F} 全画面"));
	HudAbove(P, 2).Text(Label, X + W * 0.5f, Y + 7.0f, HudFit(Label, 17.0f, W - 12.0f, TEXT("Black")), Paper, ETextAlign::Center, TEXT("Black"));
}

void UChaosImpactCollectionBoard::PaintFullView(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time) const
{
	const FPainter P{Design, Elements, Layer};
	const float In = EaseOut(static_cast<float>(FPlatformTime::Seconds() - FullViewAt) / 0.25f);
	// Over the whole page (past its edges, for a screen wider or taller than it).
	P.Box(-1600.0f, -900.0f, 4800.0f, 2700.0f, FLinearColor(0.01f, 0.012f, 0.03f, In));
	const FPainter Pic{Design, Elements, Layer + 2, In};
	PaintViewerPicture(Design, Elements, Layer + 2, ViewerRect());
	// What it is, top left; how to turn it, along the bottom; closing, top right.
	FString Name;
	if (ViewerKey >= 2000)
	{
		EChaosImpactBallType A = EChaosImpactBallType::Normal, B = EChaosImpactBallType::Normal;
		ChaosImpactFusion::GetFusionPair(ViewerKey - 2000, A, B);
		Name = ChaosImpactFusion::GetFusionName(A, B);
	}
	else if (ViewerKey >= 1000)
	{
		Name = FString::Printf(TEXT("%sボール"), ChaosImpactBallTypes::GetDisplayName(static_cast<EChaosImpactBallType>(ViewerKey - 1000)));
	}
	else if (ViewerKey != INDEX_NONE)
	{
		Name = ChaosImpactRoster::Get(ViewerKey).Name;
	}
	const FPainter Top = HudAbove(Pic, 4);
	HudText3D(Top, Name, 60.0f, 40.0f, HudFit(Name, 44.0f, 900.0f, TEXT("BlackItalic")), Paper);
	const FBox2D Close = FullCloseRect();
	const float CX = static_cast<float>(Close.Min.X), CY = static_cast<float>(Close.Min.Y);
	const float CW = static_cast<float>(Close.GetSize().X), CH = static_cast<float>(Close.GetSize().Y);
	RoundedBox(Top, CX, CY, CW, CH, CH * 0.5f, FLinearColor(0.06f, 0.08f, 0.18f, 0.92f));
	const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(Controller.Get());
	const FString CloseText = ChaosImpactHints::Text(Device, TEXT("{Back}  もどる"));
	HudAbove(Top, 1).Text(CloseText, CX + CW * 0.5f, CY + 14.0f, HudFit(CloseText, 22.0f, CW - 20.0f), Paper, ETextAlign::Center, TEXT("Black"));
	const FString Help = Device == EChaosImpactDevice::KeyboardMouse ? FString(TEXT("ドラッグ・矢印キー：まわす　ホイール：ズーム"))
		: ChaosImpactHints::Text(Device, TEXT("{LStick} {RStick}：まわす　{LT} {RT}：ズーム"));
	RoundedBox(Top, 800.0f - 360.0f, 824.0f, 720.0f, 48.0f, 24.0f, FLinearColor(0.02f, 0.03f, 0.08f, 0.8f));
	HudAbove(Top, 1).Text(Help, 800.0f, 836.0f, HudFit(Help, 20.0f, 680.0f, TEXT("Bold")), WithAlpha(Paper, 0.85f), ETextAlign::Center, TEXT("Bold"));
	(void)Time;
}

void UChaosImpactCollectionBoard::PaintFooter(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time) const
{
	const FPainter P{Design, Elements, Layer};
	const FBox2D R = BackRect();
	const float X = static_cast<float>(R.Min.X), Y = static_cast<float>(R.Min.Y);
	const float W = static_cast<float>(R.GetSize().X), H = static_cast<float>(R.GetSize().Y);
	const FGeometry Lean = MakeSkewed(Design, X, Y, W, H, -0.2f);
	const FPainter B{Lean, Elements, Layer};
	HudPoly(B, {FVector2D(0.0, 0.0), FVector2D(W, 0.0), FVector2D(W, H), FVector2D(0.0, H)},
		MakeFill(FLinearColor(0.08f, 0.1f, 0.18f, 0.96f), FLinearColor(0.02f, 0.03f, 0.07f, 0.96f)), 2);
	HudAbove(B, 1).Box(0.0f, 0.0f, 6.0f, H, Muted);
	const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(Controller.Get());
	const FString Label = ChaosImpactHints::Text(Device, TEXT("{Back}  もどる"));
	HudAbove(B, 2).Text(Label, W * 0.5f, 14.0f, HudFit(Label, 22.0f, W - 20.0f), Paper, ETextAlign::Center, TEXT("Black"));
	// The keys of this tab, to the right.
	const FString Help = ChaosImpactHints::Text(Device, bIconPicker ? TEXT("{DPad}  えらぶ　{LB|Q} {RB|E}  種類　{Confirm}  このアイコンにする　{Back}  閉じる")
		: bBackgroundPicker ? TEXT("{DPad}  えらぶ　{LB|Q} {RB|E}  種類　{Confirm}  この背景にする　{Back}  閉じる")
		: bListPicker ? TEXT("{DPad}  えらぶ　{Confirm}  決定　{Back}  閉じる")
		: Tab == ETab::Profile ? TEXT("{DPad}  えらぶ　{Confirm}  持っているものから選ぶ")
		: Tab == ETab::Shop ? TEXT("{DPad}  えらぶ　{LB|Q} {RB|E}  背景・称号　{Confirm}  買う")
		: Tab == ETab::Achievements ? TEXT("{DPad}  上下で実績・左右で種類")
		: Tab == ETab::BallHistory ? TEXT("{DPad}  左右で 使用率・持った数・当てた数・KO数") : TEXT("{DPad}  えらぶ"));
	P.Text(Help, 400.0f, 834.0f, HudFit(Help, 19.0f, 1080.0f, TEXT("Bold")), WithAlpha(Paper, 0.75f), ETextAlign::Left, TEXT("Bold"));
	(void)Time;
}

void UChaosImpactCollectionBoard::PaintProfile(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time) const
{
	const FPainter P{Design, Elements, Layer};
	FChaosImpactProfileCard Card = ChaosImpactProfileCard::MakeOwn(ChaosImpactProfileCard::GetOwnName(Controller.Get()));
	if (bListPicker)
	{
		// The card tries on the choice under the cursor.
		const TArray<FChoice> Choices = ProfileChoices(ListRow);
		if (Choices.IsValidIndex(ListCursor))
		{
			const FChoice& Trying = Choices[ListCursor];
			if (ListRow == 1)
			{
				Card.Title = Trying.Id;
			}
			else if (ListRow == 2 && Trying.Value >= 0)
			{
				Card.Favorite = static_cast<uint8>(Trying.Value);
				Card.FavoriteLevel = static_cast<uint8>(ChaosImpactRecords::GetCharacterLevel(Trying.Value));
			}
			else if (ListRow >= 3 && ListRow <= 5)
			{
				Card.Showcase.SetNum(FMath::Max(Card.Showcase.Num(), ListRow - 2));
				Card.Showcase[ListRow - 3] = Trying.Id;
			}
		}
	}
	if (const TArray<int32> Shown = bBackgroundPicker ? BackgroundsIn(BgSection) : TArray<int32>();
		Shown.IsValidIndex(BgCursor) && ChaosImpactProfileCard::IsBackgroundUnlocked(Shown[BgCursor]))
	{
		Card.Background = static_cast<uint8>(Shown[BgCursor]);
	}
	if (const TArray<FIconCell> TryCells = bIconPicker ? IconCells(IconSection) : TArray<FIconCell>(); TryCells.IsValidIndex(IconRow))
	{
		// The card tries on the icon under the cursor (a collected one).
		const FIcon Trying = TryCells[IconRow].Icon;
		if (IsIconCollected(Trying))
		{
			Card.Icon = Trying.Pack();
		}
	}
	ChaosImpactProfileCard::Paint(P, FBox2D(FVector2D(110.0, 250.0), FVector2D(850.0, 620.0)), Card, Time);
	P.Text(TEXT("このカードが、オンラインで相手に見えます"), 480.0f, 650.0f, 20.0f, WithAlpha(Paper, 0.75f), ETextAlign::Center, TEXT("Bold"));
	// How many backgrounds are open, and what opens the next.
	int32 Open = 0;
	FString Next;
	for (int32 Background = 0; Background < ChaosImpactProfileCard::BackgroundCount; ++Background)
	{
		const bool bOpenOne = ChaosImpactProfileCard::IsBackgroundUnlocked(Background);
		Open += bOpenOne ? 1 : 0;
		if (!bOpenOne && Next.IsEmpty())
		{
			Next = FString::Printf(TEXT("次の背景「%s」: %s"), *ChaosImpactProfileCard::GetBackgroundName(Background), *ChaosImpactProfileCard::GetBackgroundHint(Background));
		}
	}
	const FString Backgrounds = FString::Printf(TEXT("背景 %d / %d 解放"), Open, ChaosImpactProfileCard::BackgroundCount);
	P.Text(Backgrounds, 110.0f, 690.0f, 20.0f, Gold, ETextAlign::Left, TEXT("Black"));
	if (!Next.IsEmpty())
	{
		P.Text(Next, 110.0f, 724.0f, HudFit(Next, 18.0f, 740.0f, TEXT("Bold")), WithAlpha(Paper, 0.7f), ETextAlign::Left, TEXT("Bold"));
	}
	// The rows to change it, on the right.
	for (int32 Row = 0; Row < ProfileRows; ++Row)
	{
		const FBox2D R = ProfileRowRect(Row);
		const bool bOn = Row == ProfileRow;
		const FPainter Rp{Design, Elements, Layer + 40 + Row * 12};
		Plate(Rp, R, bOn ? 1.0f : 0.0f, Gold);
		const float X = static_cast<float>(R.Min.X), Y = static_cast<float>(R.Min.Y);
		const float W = static_cast<float>(R.GetSize().X), H = static_cast<float>(R.GetSize().Y);
		const FPainter Top = HudAbove(Rp, 4);
		Top.Text(ProfileLabels[Row], X + 20.0f, Y + (H - 20.0f * 1.35f) * 0.5f, 20.0f, WithAlpha(Paper, 0.7f), ETextAlign::Left, TEXT("Bold"));
		const TArray<FChoice> Choices = ProfileChoices(Row);
		const FChoice& Now = Choices.IsEmpty() ? FChoice() : Choices[CurrentChoice(Row, Choices)];
		const float ValueX = X + 170.0f;
		const float ValueW = W - 230.0f;
		float TextX = ValueX + 26.0f;
		if (Row == 0 && Now.Value != 0xFFFF)
		{
			ChaosImpactCollectionPaint::PaintIcon(HudAbove(Rp, 5), FBox2D(FVector2D(TextX, Y + 6.0f), FVector2D(TextX + H - 12.0f, Y + H - 6.0f)),
				FIcon::Unpack(static_cast<uint16>(Now.Value)), Time);
			TextX += H;
		}
		else if (Row == 6)
		{
			ChaosImpactProfileCard::PaintBackgroundTile(HudAbove(Rp, 5), FBox2D(FVector2D(TextX, Y + 8.0f), FVector2D(TextX + (H - 16.0f) * 16.0f / 9.0f, Y + H - 8.0f)),
				Now.Value, Time);
			TextX += (H - 16.0f) * 16.0f / 9.0f + 14.0f;
		}
		else if (Row == 2 && Now.Value >= 0)
		{
			FIcon Face;
			Face.Index = Now.Value;
			Face.Frame = ChaosImpactCollectionPaint::GetUnlockedFrame(Face);
			ChaosImpactCollectionPaint::PaintIcon(HudAbove(Rp, 5), FBox2D(FVector2D(TextX, Y + 6.0f), FVector2D(TextX + H - 12.0f, Y + H - 6.0f)), Face, Time);
			TextX += H;
		}
		else if ((Row == 1 || (Row >= 3 && Row <= 5)) && !Now.Id.IsNone())
		{
			const FChaosImpactAchievement* Def = ChaosImpactRecords::FindAchievement(Now.Id);
			ChaosImpactProfileCard::PaintMedal(HudAbove(Rp, 5), FVector2D(TextX + 22.0f, Y + H * 0.5f), 20.0f, Def ? Def->Tier : 0, true, Time);
			TextX += 52.0f;
		}
		const FString Value = Now.Label;
		Top.Text(Value, TextX, Y + (H - 24.0f * 1.35f) * 0.5f, HudFit(Value, 24.0f, ValueX + ValueW - TextX - 10.0f), Paper, ETextAlign::Left, TEXT("Black"));
		// A list opens from it: its mark at the right (bright on the chosen row).
		const float Mark = bOn ? 1.0f : 0.35f;
		const FVector2D Chevron(X + W - 30.0f, Y + H * 0.5f);
		Top.Line(Chevron + FVector2D(-6.0, -10.0), Chevron + FVector2D(4.0, 0.0), WithAlpha(Gold, Mark), 3.5f);
		Top.Line(Chevron + FVector2D(4.0, 0.0), Chevron + FVector2D(-6.0, 10.0), WithAlpha(Gold, Mark), 3.5f);
	}
	if (bIconPicker)
	{
		PaintIconPicker(Design, Elements, Layer + 200, Time);
	}
	if (bListPicker)
	{
		PaintListPicker(Design, Elements, Layer + 200, Time);
	}
	if (bBackgroundPicker)
	{
		PaintBackgroundPicker(Design, Elements, Layer + 200, Time);
	}
}

void UChaosImpactCollectionBoard::PaintIconPicker(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time) const
{
	const float In = EaseOut(static_cast<float>(FPlatformTime::Seconds() - IconPickerAt) / 0.22f);
	const FPainter P{Design, Elements, Layer, In};
	const float Rise = (1.0f - In) * 24.0f;
	// The panel over the rows.
	RoundedBox(P, 888.0f, 218.0f + Rise, 612.0f, 600.0f, 22.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
	RoundedBox(HudAbove(P, 1), 880.0f, 210.0f + Rise, 612.0f, 600.0f, 22.0f, WithAlpha(Gold, 0.85f));
	RoundedBox(HudAbove(P, 2), 883.0f, 213.0f + Rise, 606.0f, 594.0f, 20.0f, FLinearColor(0.03f, 0.04f, 0.09f, 0.98f));
	const FPainter Top = HudAbove(P, 4);
	int32 Collected = 0, All = 0;
	CountIcons(Collected, All);
	Top.Text(TEXT("アイコン"), 906.0f, 224.0f + Rise, 23.0f, Paper, ETextAlign::Left, TEXT("Black"));
	// キャラ / ボール / 合体ボール (LB RB / Q E).
	for (int32 Section = 0; Section < IconSections; ++Section)
	{
		const FBox2D R = IconSectionRect(Section);
		const bool bOn = Section == IconSection;
		const float SX = static_cast<float>(R.Min.X), SY = static_cast<float>(R.Min.Y) + Rise;
		const float SW = static_cast<float>(R.GetSize().X), SH = static_cast<float>(R.GetSize().Y);
		RoundedBox(HudAbove(P, 3), SX, SY, SW, SH, SH * 0.5f, bOn ? Gold : FLinearColor(0.12f, 0.15f, 0.3f, 1.0f));
		Top.Text(IconSectionNames[Section], SX + SW * 0.5f, SY + 4.0f, HudFit(IconSectionNames[Section], 15.0f, SW - 12.0f, TEXT("Black")),
			bOn ? Ink : WithAlpha(Paper, 0.8f), ETextAlign::Center, TEXT("Black"));
	}
	const FString Count = FString::Printf(TEXT("%d / %d"), Collected, All);
	Top.Text(Count, 1470.0f, 230.0f + Rise, HudFit(Count, 19.0f, 110.0f, TEXT("Black")), Gold, ETextAlign::Right, TEXT("Black"));
	const TArray<FIconCell> Cells = IconCells(IconSection);
	if (Cells.IsEmpty())
	{
		// No 合体ボール yet.
		Top.Text(TEXT("合体ボールを投げると、ここに増えていきます"), 1186.0f, 470.0f + Rise, 19.0f, WithAlpha(Paper, 0.7f), ETextAlign::Center, TEXT("Bold"));
		Top.Text(TEXT("（合体図鑑で全種類を見られます）"), 1186.0f, 504.0f + Rise, 16.0f, WithAlpha(Paper, 0.5f), ETextAlign::Center, TEXT("Bold"));
		return;
	}
	for (int32 Visible = 0; Visible < IconRowsShown * IconCols; ++Visible)
	{
		const int32 Index = IconScroll * IconCols + Visible;
		if (!Cells.IsValidIndex(Index))
		{
			break;
		}
		FBox2D Cell = IconCell(Visible, 0);
		Cell = FBox2D(Cell.Min + FVector2D(0.0, Rise), Cell.Max + FVector2D(0.0, Rise));
		const FIcon& Icon = Cells[Index].Icon;
		const bool bHave = IsIconCollected(Icon);
		const bool bOn = Index == IconRow;
		const bool bWorn = ChaosImpactRecords::Get().CardIcon == Icon.Pack();
		const FPainter Cp = HudAbove(P, 10 + Visible * 8);
		const float X = static_cast<float>(Cell.Min.X), Y = static_cast<float>(Cell.Min.Y);
		if (bOn)
		{
			const float Pulse = 0.6f + 0.4f * FMath::Sin(Time * 6.0f);
			RoundedBox(Cp, X - 6.0f, Y - 6.0f, 94.0f, 94.0f, 10.0f, WithAlpha(Gold, 0.55f + 0.4f * Pulse));
		}
		if (bHave)
		{
			ChaosImpactCollectionPaint::PaintIcon(HudAbove(Cp, 1), Cell, Icon, Time);
		}
		else
		{
			// Not had: a plain square, ？？？ (no picture, no frame).
			RoundedBox(HudAbove(Cp, 1), X, Y, 82.0f, 82.0f, 6.0f, FLinearColor(0.07f, 0.08f, 0.15f, 1.0f));
			HudAbove(Cp, 2).Outline(X, Y, 82.0f, 82.0f, WithAlpha(Paper, 0.1f), 1.0f);
			HudAbove(Cp, 2).Text(TEXT("？？？"), X + 41.0f, Y + 29.0f, 17.0f, WithAlpha(Paper, 0.4f), ETextAlign::Center, TEXT("Black"));
		}
		if (bWorn)
		{
			// The one worn now: a small check in its corner.
			const FVector2D Tick(Cell.Max.X - 6.0f, Cell.Min.Y + 6.0f);
			HudAbove(Cp, 5).Disc(Tick, 12.0f, Fire);
			HudAbove(Cp, 6).Line(Tick + FVector2D(-6.0, 0.0), Tick + FVector2D(-1.5, 4.5), Paper, 3.0f);
			HudAbove(Cp, 6).Line(Tick + FVector2D(-1.5, 4.5), Tick + FVector2D(6.0, -5.0), Paper, 3.0f);
		}
	}
	// A scroll bar when there are more than shown.
	const int32 Lines = (Cells.Num() + IconCols - 1) / IconCols;
	if (Lines > IconRowsShown)
	{
		const float BarTop = 272.0f + Rise, BarH = IconRowsShown * 92.0f - 10.0f;
		Top.Box(1482.0f, BarTop, 4.0f, BarH, WithAlpha(Paper, 0.12f));
		const float Knob = BarH * IconRowsShown / Lines;
		const float KnobY = BarTop + (BarH - Knob) * IconScroll / FMath::Max(1, Lines - IconRowsShown);
		HudAbove(Top, 1).Box(1482.0f, KnobY, 4.0f, Knob, Gold);
	}
	// The one under the cursor: its name (？？？ until had).
	if (Cells.IsValidIndex(IconRow))
	{
		const bool bHave = IsIconCollected(Cells[IconRow].Icon);
		const FString Name = bHave ? Cells[IconRow].Name : FString(TEXT("？？？"));
		Top.Box(904.0f, 736.0f + Rise, 564.0f, 1.0f, WithAlpha(Paper, 0.15f));
		Top.Text(Name, 910.0f, 744.0f + Rise, HudFit(Name, 21.0f, 550.0f), Paper, ETextAlign::Left, TEXT("Black"));
		const FString Line = bHave ? FString(TEXT("手に入れたアイコン")) : FString(TEXT("まだ持っていないアイコン"));
		Top.Text(Line, 910.0f, 776.0f + Rise, 16.0f, bHave ? WithAlpha(Gold, 0.9f) : WithAlpha(Paper, 0.5f), ETextAlign::Left, TEXT("Bold"));
	}
}

void UChaosImpactCollectionBoard::PaintAchievements(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time) const
{
	const FPainter P{Design, Elements, Layer};
	const TArray<FChaosImpactAchievement>& All = ChaosImpactRecords::GetAchievements();
	const UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
	// How many, as a bar.
	const int32 Earned = R.Achievements.Num();
	const FString Line = FString::Printf(TEXT("達成  %d / %d"), Earned, All.Num());
	HudText3D(P, Line, 110.0f, 226.0f, 30.0f, Paper);
	const float BarX = 420.0f, BarW = 1070.0f;
	RoundedBox(P, BarX, 240.0f, BarW, 16.0f, 8.0f, FLinearColor(0.05f, 0.06f, 0.14f, 0.95f));
	RoundedBox(HudAbove(P, 1), BarX, 240.0f, BarW * Earned / FMath::Max(1, All.Num()), 16.0f, 8.0f, Gold);
	// The groups.
	for (int32 Group = 0; Group < GroupCount; ++Group)
	{
		const FBox2D G = AchievementGroupRect(Group);
		const bool bOn = Group == AchievementGroup;
		const float X = static_cast<float>(G.Min.X), Y = static_cast<float>(G.Min.Y);
		const float W = static_cast<float>(G.GetSize().X), H = static_cast<float>(G.GetSize().Y);
		RoundedBox(HudAbove(P, 2), X, Y, W, H, H * 0.5f, bOn ? Ice : FLinearColor(0.08f, 0.1f, 0.2f, 0.95f));
		HudAbove(P, 3).Text(Groups[Group], X + W * 0.5f, Y + 7.0f, HudFit(Groups[Group], 19.0f, W - 16.0f), bOn ? Paper : WithAlpha(Paper, 0.7f),
			ETextAlign::Center, TEXT("Black"));
	}
	// The rows.
	if (AchievementList.IsEmpty())
	{
		P.Text(TEXT("この種類の実績はありません"), 800.0f, 500.0f, 24.0f, WithAlpha(Paper, 0.6f), ETextAlign::Center, TEXT("Bold"));
		return;
	}
	for (int32 Visible = 0; Visible < AchievementRows; ++Visible)
	{
		const int32 Index = AchievementScroll + Visible;
		if (!AchievementList.IsValidIndex(Index))
		{
			break;
		}
		const FChaosImpactAchievement& A = All[AchievementList[Index]];
		const bool bEarned = R.HasAchievement(A.Id);
		const bool bOn = Index == AchievementSelected;
		const FBox2D Box = AchievementRowRect(Visible);
		const FPainter Row{Design, Elements, Layer + 20 + Visible * 14};
		Plate(Row, Box, bOn ? 1.0f : 0.0f, bEarned ? Gold : Muted);
		const float X = static_cast<float>(Box.Min.X), Y = static_cast<float>(Box.Min.Y);
		const float W = static_cast<float>(Box.GetSize().X), H = static_cast<float>(Box.GetSize().Y);
		ChaosImpactProfileCard::PaintMedal(HudAbove(Row, 4), FVector2D(X + 50.0f, Y + H * 0.5f), 24.0f, A.Tier, bEarned, Time);
		const FPainter Top = HudAbove(Row, 8);
		// (A hidden one says nothing till it is earned.)
		const bool bSecret = A.bHidden && !bEarned;
		const FString RowTitle = bSecret ? FString(TEXT("？？？")) : A.Title;
		const FString RowLine = bSecret ? FString(TEXT("ひみつの実績")) : A.Description;
		Top.Text(RowTitle, X + 92.0f, Y + 8.0f, HudFit(RowTitle, 24.0f, 560.0f), bEarned ? Paper : WithAlpha(Paper, 0.6f), ETextAlign::Left, TEXT("Black"));
		Top.Text(RowLine, X + 94.0f, Y + 40.0f, HudFit(RowLine, 17.0f, 600.0f, TEXT("Bold")), WithAlpha(Paper, 0.7f), ETextAlign::Left, TEXT("Bold"));
		// How far along (or when earned).
		const int64 Have = A.Progress ? FMath::Min(A.Progress(R), A.Goal) : 0;
		const float PX = X + 720.0f, PW = 420.0f;
		RoundedBox(HudAbove(Row, 4), PX, Y + 40.0f, PW, 12.0f, 6.0f, FLinearColor(0.04f, 0.05f, 0.12f, 0.95f));
		RoundedBox(HudAbove(Row, 5), PX, Y + 40.0f, PW * static_cast<float>(Have) / FMath::Max<int64>(1, A.Goal), 12.0f, 6.0f, bEarned ? Gold : Ice);
		const FString Count = FString::Printf(TEXT("%s / %s"), *Num(Have), *Num(A.Goal));
		Top.Text(Count, PX + PW, Y + 10.0f, 18.0f, WithAlpha(Paper, 0.85f), ETextAlign::Right, TEXT("Black"));
		if (bEarned)
		{
			const FChaosImpactAchievementRecord* When = R.Achievements.FindByPredicate([&](const FChaosImpactAchievementRecord& X2) { return X2.Id == A.Id; });
			// (2026-11-26, the user: the time as well as the day.)
			const FString Date = When ? When->At.ToString(TEXT("%Y/%m/%d %H:%M")) : FString();
			Top.Text(Date, X + W - 24.0f, Y + 22.0f, 18.0f, Gold, ETextAlign::Right, TEXT("Black"));
			if (UnseenAtOpen.Contains(A.Id))
			{
				const float Pulse = 0.75f + 0.25f * FMath::Sin(Time * 6.0f);
				RoundedBox(HudAbove(Row, 9), X + 640.0f, Y + 10.0f, 64.0f, 26.0f, 13.0f, WithAlpha(Fire, Pulse));
				HudAbove(Row, 10).Text(TEXT("NEW"), X + 672.0f, Y + 12.0f, 16.0f, Paper, ETextAlign::Center, TEXT("Black"));
			}
		}
	}
	// A scroll bar when there are more than shown.
	if (AchievementList.Num() > AchievementRows)
	{
		const float Track = AchievementRows * 76.0f - 8.0f;
		const float Knob = FMath::Max(40.0f, Track * AchievementRows / AchievementList.Num());
		const float At = (Track - Knob) * AchievementScroll / FMath::Max(1, AchievementList.Num() - AchievementRows);
		RoundedBox(P, 1500.0f, 344.0f, 8.0f, Track, 4.0f, FLinearColor(0.06f, 0.08f, 0.16f, 0.9f));
		RoundedBox(HudAbove(P, 1), 1500.0f, 344.0f + At, 8.0f, Knob, 4.0f, WithAlpha(Paper, 0.6f));
	}
}

void UChaosImpactCollectionBoard::PaintCharacterDex(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time) const
{
	const FPainter P{Design, Elements, Layer};
	const UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
	const FString Count = FString::Printf(TEXT("登録  %d / %d"), ChaosImpactRecords::CountMetCharacters(), ChaosImpactRecords::CharacterCount());
	HudText3D(P, Count, 110.0f, 216.0f, 26.0f, Paper);
	for (int32 Index = 0; Index < ChaosImpactRecords::CharacterCount(); ++Index)
	{
		const FChaosImpactCharacterRecord* C = R.FindCharacter(Index);
		const bool bMet = C && (C->bMet || C->Matches > 0);
		FIcon Icon;
		Icon.Index = Index;
		Icon.Frame = bMet ? ChaosImpactCollectionPaint::GetUnlockedFrame(Icon) : 0;
		const FBox2D Cell = CharacterCell(Index);
		const bool bOn = Index == CharacterSelected;
		const FPainter Cp{Design, Elements, Layer + 10 + Index * 20};
		if (bOn)
		{
			RoundedBox(Cp, static_cast<float>(Cell.Min.X) - 8.0f, static_cast<float>(Cell.Min.Y) - 8.0f, 136.0f, 136.0f, 12.0f,
				WithAlpha(Gold, 0.4f + 0.2f * FMath::Sin(Time * 5.0f)));
		}
		ChaosImpactCollectionPaint::PaintIcon(HudAbove(Cp, 1), Cell, Icon, Time, !bMet);
	}
	// The chosen one in detail.
	const int32 Index = CharacterSelected;
	const FChaosImpactCharacterRecord* C = R.FindCharacter(Index);
	const bool bMet = C && (C->bMet || C->Matches > 0);
	const FPainter D{Design, Elements, Layer + 400};
	RoundedBox(D, 680.0f, 236.0f, 810.0f, 560.0f, 16.0f, FLinearColor(0.02f, 0.03f, 0.08f, 0.85f));
	// The model to look at (3D, turned by hand), or its locked icon until used.
	const FBox2D View = ViewerRect();
	const float VX = static_cast<float>(View.Min.X), VY = static_cast<float>(View.Min.Y);
	const float VW = static_cast<float>(View.GetSize().X), VH = static_cast<float>(View.GetSize().Y);
	RoundedBox(HudAbove(D, 1), VX, VY, VW, VH, 12.0f, FLinearColor(0.05f, 0.06f, 0.14f, 1.0f));
	if (bMet && IsValid(Viewer) && Viewer->GetPicture() && ViewerCharacter == Index)
	{
		PaintViewerPicture(Design, Elements, D.Layer + 2, View);
		HudAbove(D, 3).Outline(VX, VY, VW, VH, WithAlpha(Gold, 0.35f), 2.0f);
		PaintFullButton(Design, Elements, D.Layer + 6);
		const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(Controller.Get());
		const FString Turn = Device == EChaosImpactDevice::KeyboardMouse ? FString(TEXT("ドラッグ・J L I K：まわす　ホイール：ズーム"))
			: ChaosImpactHints::Text(Device, TEXT("{RStick}：まわす"));
		HudAbove(D, 3).Text(Turn, VX + VW * 0.5f, VY + VH + 10.0f, HudFit(Turn, 15.0f, VW + 10.0f, TEXT("Bold")), WithAlpha(Paper, 0.6f), ETextAlign::Center, TEXT("Bold"));
	}
	else
	{
		FIcon Big;
		Big.Index = Index;
		Big.Frame = bMet ? ChaosImpactCollectionPaint::GetUnlockedFrame(Big) : 0;
		ChaosImpactCollectionPaint::PaintIcon(HudAbove(D, 2), FBox2D(FVector2D(VX + 40.0f, VY + 90.0f), FVector2D(VX + 260.0f, VY + 310.0f)), Big, Time, !bMet);
	}
	const FPainter T = HudAbove(D, 30);
	const FChaosImpactCharacterInfo& Info = ChaosImpactRoster::Get(Index);
	const FString Name = bMet ? FString(Info.Name) : FString(TEXT("？？？"));
	constexpr float TX = 1024.0f;
	constexpr float TW = 450.0f;
	HudText3D(T, FString::Printf(TEXT("No.%02d"), Index + 1), TX, 262.0f, 22.0f, Gold);
	HudText3D(T, Name, TX, 296.0f, HudFit(Name, 36.0f, TW, TEXT("BlackItalic")), Paper);
	if (!bMet)
	{
		T.Text(TEXT("試合で自分が使うと登録されます"), TX, 370.0f, 20.0f, WithAlpha(Paper, 0.7f), ETextAlign::Left, TEXT("Bold"));
		return;
	}
	const TCHAR* Lines[] = {Info.DescriptionLine1, Info.DescriptionLine2, Info.DescriptionLine3, Info.DescriptionLine4, Info.DescriptionLine5};
	float Y = 360.0f;
	for (const TCHAR* LineText : Lines)
	{
		const FString L(LineText);
		if (!L.IsEmpty())
		{
			T.Text(L, TX, Y, HudFit(L, 17.0f, TW, TEXT("Bold")), WithAlpha(Paper, 0.85f), ETextAlign::Left, TEXT("Bold"));
			Y += 27.0f;
		}
	}
	// Its record with this player.
	const FString Stats[3][2] = {{TEXT("使った試合"), Num(C->Matches)}, {TEXT("勝利"), Num(C->Wins)}, {TEXT("KO"), Num(C->Knockouts)}};
	for (int32 Stat = 0; Stat < 3; ++Stat)
	{
		const float X = TX + Stat * 152.0f;
		RoundedBox(HudAbove(D, 2), X, 520.0f, 142.0f, 92.0f, 12.0f, FLinearColor(0.06f, 0.08f, 0.18f, 0.95f));
		T.Text(Stats[Stat][0], X + 71.0f, 528.0f, HudFit(Stats[Stat][0], 16.0f, 130.0f, TEXT("Bold")), WithAlpha(Paper, 0.7f), ETextAlign::Center, TEXT("Bold"));
		HudText3D(T, Stats[Stat][1], X + 71.0f, 554.0f, HudFit(Stats[Stat][1], 36.0f, 130.0f, TEXT("BlackItalic")), Paper, ETextAlign::Center);
	}
	const int32 Level = ChaosImpactRecords::GetLevel(C->Xp);
	T.Text(TEXT("熟練度"), TX, 636.0f, 20.0f, Gold, ETextAlign::Left, TEXT("Black"));
	ChaosImpactCollectionPaint::PaintMasteryStars(HudAbove(D, 3), FVector2D(TX + 22.0, 694.0), 42.0f, Level, Time);
	const FString Lv = FString::Printf(TEXT("Lv %d"), Level);
	HudText3D(T, Lv, TX + 250.0f, 672.0f, 30.0f, Paper);
	const FString NextText = Level >= ChaosImpactRecords::MaxLevel ? FString(TEXT("最高レベル！"))
		: FString::Printf(TEXT("次のレベルまで あと %s"), *Num(NextLevelXp(Level) - C->Xp));
	T.Text(NextText, TX, 736.0f, HudFit(NextText, 18.0f, TW, TEXT("Bold")), WithAlpha(Paper, 0.8f), ETextAlign::Left, TEXT("Bold"));
}

FBox2D UChaosImpactCollectionBoard::FusionCell(const int32 Row, const int32 Col) const
{
	// The chart: 17 rows and columns of 31, the kinds' balls along its top and left.
	const float X = 156.0f + Col * 31.0f;
	const float Y = 300.0f + Row * 29.0f;
	return FBox2D(FVector2D(X, Y), FVector2D(X + 28.0f, Y + 26.0f));
}

void UChaosImpactCollectionBoard::PaintFusionDex(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time) const
{
	const FPainter P{Design, Elements, Layer};
	const UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
	const TArray<EChaosImpactBallType>& Kinds = ChaosImpactFusion::GetFusionKinds();
	const FString Count = FString::Printf(TEXT("発見  %d / %d"), ChaosImpactRecords::CountFoundFusions(), ChaosImpactFusion::GetFusionCount());
	HudText3D(P, Count, 110.0f, 216.0f, 26.0f, Paper);
	P.Text(TEXT("2つのボールの組み合わせ表"), 330.0f, 226.0f, 15.0f, WithAlpha(Paper, 0.55f), ETextAlign::Left, TEXT("Bold"));
	// The kinds along the top (columns) and down the left (rows), the chosen ones lit.
	const FPainter Heads = HudAbove(P, 2);
	for (int32 Index = 0; Index < Kinds.Num(); ++Index)
	{
		const FBox2D Column = FusionCell(Index, Index);
		const float CX = static_cast<float>(Column.GetCenter().X);
		const float RY = static_cast<float>(FusionCell(Index, 0).GetCenter().Y);
		const float ColumnAlpha = Index == FusionCol ? 1.0f : 0.55f;
		const float RowAlpha = Index == FusionRow ? 1.0f : 0.55f;
		UChaosImpactChargeWidget::PaintBallIcon(FPainter{Design, Elements, Heads.Layer, ColumnAlpha}, FVector2D(CX, 284.0f), 10.0f, true, Kinds[Index], 1.0f, Time);
		UChaosImpactChargeWidget::PaintBallIcon(FPainter{Design, Elements, Heads.Layer, RowAlpha}, FVector2D(136.0f, RY), 10.0f, true, Kinds[Index], 1.0f, Time);
	}
	// The cells: found ones in both kinds' colours (split along the diagonal), the rest dark; the cursor's row and column faintly lit.
	for (int32 Row = 0; Row < Kinds.Num(); ++Row)
	{
		for (int32 Col = 0; Col <= Row; ++Col)
		{
			const FBox2D Cell = FusionCell(Row, Col);
			const FVector2D Min = Cell.Min, Max = Cell.Max;
			const int32 Id = ChaosImpactFusion::GetFusionIndex(Kinds[Row], Kinds[Col]);
			const FChaosImpactFusionRecord* F = R.FindFusion(Id);
			const bool bFound = F && F->Thrown > 0;
			const FPainter Cp{Design, Elements, Layer + 10 + (Row * 18 + Col) % 40};
			if (bFound)
			{
				const FLinearColor A = ChaosImpactBallTypes::GetColor(Kinds[Row]);
				const FLinearColor C = ChaosImpactBallTypes::GetColor(Kinds[Col]);
				HudPoly(Cp, {Min, FVector2D(Max.X, Min.Y), FVector2D(Min.X, Max.Y)}, SolidFill(A), 1);
				HudPoly(Cp, {FVector2D(Max.X, Min.Y), Max, FVector2D(Min.X, Max.Y)}, SolidFill(C), 1);
				// Its frame's metal as a thin line once it has one.
				const int32 Frame = ChaosImpactCollectionPaint::GetUnlockedFrame(FIcon{EIconKind::Fusion, Id, 0});
				if (Frame > 0)
				{
					const FLinearColor Metal = Frame == 1 ? FLinearColor(0.85f, 0.5f, 0.25f) : Frame == 2 ? FLinearColor(0.85f, 0.9f, 1.0f) : Gold;
					HudAbove(Cp, 1).Outline(static_cast<float>(Min.X), static_cast<float>(Min.Y), 28.0f, 26.0f, Metal, 2.0f);
				}
			}
			else
			{
				const bool bLine = Row == FusionRow || Col == FusionCol;
				Cp.Box(static_cast<float>(Min.X), static_cast<float>(Min.Y), 28.0f, 26.0f,
					bLine ? FLinearColor(0.14f, 0.17f, 0.32f, 0.95f) : FLinearColor(0.07f, 0.08f, 0.16f, 0.9f));
			}
			if (Row == FusionRow && Col == FusionCol)
			{
				const float Pulse = 0.6f + 0.4f * FMath::Sin(Time * 6.0f);
				FPainter{Design, Elements, Layer + 60}.Outline(static_cast<float>(Min.X) - 3.0f, static_cast<float>(Min.Y) - 3.0f, 34.0f, 32.0f,
					WithAlpha(Gold, 0.6f + 0.4f * Pulse), 3.0f);
			}
		}
	}
	// The chosen pair, on the right.
	const EChaosImpactBallType KindA = Kinds[FusionRow], KindB = Kinds[FusionCol];
	const int32 Id = ChaosImpactFusion::GetFusionIndex(KindA, KindB);
	const FChaosImpactFusionRecord* F = R.FindFusion(Id);
	const bool bFound = F && F->Thrown > 0;
	const FPainter D{Design, Elements, Layer + 500};
	RoundedBox(D, 700.0f, 236.0f, 790.0f, 560.0f, 16.0f, FLinearColor(0.02f, 0.03f, 0.08f, 0.85f));
	FIcon Big{EIconKind::Fusion, Id, bFound ? ChaosImpactCollectionPaint::GetUnlockedFrame(FIcon{EIconKind::Fusion, Id, 0}) : 0};
	// (2026-11-26) Once thrown, the fused ball itself in 3D (turned like the others', full screen too); its icon till then.
	if (bFound && IsValid(Viewer) && Viewer->GetPicture() && ViewerKey == 2000 + Id)
	{
		const FBox2D View = ViewerRect();
		const float VX = static_cast<float>(View.Min.X), VY = static_cast<float>(View.Min.Y);
		const float VW = static_cast<float>(View.GetSize().X), VH = static_cast<float>(View.GetSize().Y);
		RoundedBox(HudAbove(D, 1), VX, VY, VW, VH, 12.0f, FLinearColor(0.05f, 0.06f, 0.14f, 1.0f));
		PaintViewerPicture(Design, Elements, D.Layer + 2, View);
		HudAbove(D, 3).Outline(VX, VY, VW, VH, WithAlpha(Gold, 0.35f), 2.0f);
		PaintFullButton(Design, Elements, D.Layer + 6);
	}
	else
	{
		ChaosImpactCollectionPaint::PaintIcon(HudAbove(D, 1), FBox2D(FVector2D(746.0, 250.0), FVector2D(916.0, 420.0)), Big, Time, !bFound);
	}
	const FPainter T = HudAbove(D, 30);
	const EChaosImpactBallType Primary = ChaosImpactFusion::PickPrimary(KindA, KindB);
	const EChaosImpactBallType Secondary = ChaosImpactFusion::PickSecondary(KindA, KindB);
	HudText3D(T, FString::Printf(TEXT("No.%03d"), Id + 1), 960.0f, 262.0f, 22.0f, Gold);
	const FString Name = bFound ? ChaosImpactFusion::GetFusionName(KindA, KindB) : FString(TEXT("？？？"));
	HudText3D(T, Name, 960.0f, 296.0f, HudFit(Name, 40.0f, 500.0f, TEXT("BlackItalic")), Paper);
	// (The name says which two now: under it only whether it is a 強化ボール, two of one kind.)
	if (KindA == KindB)
	{
		T.Text(TEXT("同じボール2つの強化ボール"), 960.0f, 362.0f, 22.0f, WithAlpha(Paper, 0.85f), ETextAlign::Left, TEXT("Bold"));
	}
	// The two that join, and what they make: [A] ＋ [B] ＝ [it].
	{
		const FPainter Sum = HudAbove(D, 4);
		const float RowY = 486.0f;
		UChaosImpactChargeWidget::PaintBallIcon(Sum, FVector2D(800.0, RowY), 40.0f, true, KindA, 1.0f, Time);
		T.Text(TEXT("＋"), 880.0f, RowY - 24.0f, 34.0f, WithAlpha(Paper, 0.7f), ETextAlign::Center, TEXT("Black"));
		UChaosImpactChargeWidget::PaintBallIcon(Sum, FVector2D(960.0, RowY), 40.0f, true, KindB, 1.0f, Time);
		T.Text(TEXT("＝"), 1040.0f, RowY - 24.0f, 34.0f, WithAlpha(Paper, 0.7f), ETextAlign::Center, TEXT("Black"));
		const FPainter Made{Design, Elements, Sum.Layer, bFound ? 1.0f : 0.35f};
		ChaosImpactCollectionPaint::PaintFusionBall(Made, FVector2D(1124.0, RowY), 46.0f, Id, Time);
		if (!bFound)
		{
			T.Text(TEXT("？"), 1124.0f, RowY - 30.0f, 40.0f, WithAlpha(Paper, 0.85f), ETextAlign::Center, TEXT("Black"));
		}
	}
	if (!bFound)
	{
		T.Text(TEXT("この2つを合体させて投げると登録されます"), 960.0f, 400.0f, 19.0f, WithAlpha(Paper, 0.65f), ETextAlign::Left, TEXT("Bold"));
		T.Text(TEXT("合体ボールは「合体ボールあり」のルールや合言葉マッチで使えます"), 730.0f, 600.0f, 16.0f, WithAlpha(Paper, 0.5f), ETextAlign::Left, TEXT("Bold"));
		return;
	}
	const FString Flies = KindA == KindB ? FString::Printf(TEXT("超%s"), ChaosImpactBallTypes::GetDisplayName(Primary))
		: FString::Printf(TEXT("飛び方：%s　効果：%s"), ChaosImpactBallTypes::GetDisplayName(Primary), ChaosImpactBallTypes::GetDisplayName(Secondary));
	T.Text(Flies, 960.0f, 400.0f, HudFit(Flies, 19.0f, 500.0f, TEXT("Bold")), WithAlpha(Gold, 0.9f), ETextAlign::Left, TEXT("Bold"));
	// How often thrown, and the frames it opens (as the balls').
	RoundedBox(HudAbove(D, 2), 730.0f, 570.0f, 360.0f, 110.0f, 12.0f, FLinearColor(0.06f, 0.08f, 0.18f, 0.95f));
	T.Text(TEXT("投げた回数"), 910.0f, 582.0f, 18.0f, WithAlpha(Paper, 0.7f), ETextAlign::Center, TEXT("Bold"));
	HudText3D(T, Num(F->Thrown), 910.0f, 610.0f, 44.0f, Paper, ETextAlign::Center);
	for (int32 Tier = 0; Tier < 3; ++Tier)
	{
		FIcon Framed = Big;
		Framed.Frame = Tier + 1;
		const int32 Goal = ChaosImpactCollectionPaint::FusionFrameThrows[Tier + 1];
		const bool bOpenTier = F->Thrown >= Goal;
		const float X = 1120.0f + Tier * 120.0f;
		ChaosImpactCollectionPaint::PaintIcon(HudAbove(D, 3), FBox2D(FVector2D(X, 570.0), FVector2D(X + 100.0f, 670.0)), Framed, Time, !bOpenTier);
		const FString Need = bOpenTier ? FString(ChaosImpactCollectionPaint::GetFrameName(Tier + 1)) : FString::Printf(TEXT("%d回"), Goal);
		T.Text(Need, X + 50.0f, 678.0f, HudFit(Need, 17.0f, 110.0f, TEXT("Bold")), bOpenTier ? Gold : WithAlpha(Paper, 0.6f), ETextAlign::Center, TEXT("Bold"));
	}
	T.Text(TEXT("集めた枠はアイコンにできます（プロフィール）"), 730.0f, 730.0f, 17.0f, WithAlpha(Paper, 0.6f), ETextAlign::Left, TEXT("Bold"));
}

void UChaosImpactCollectionBoard::PaintBallDex(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time) const
{
	const FPainter P{Design, Elements, Layer};
	const UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
	const TArray<EChaosImpactBallType> Balls = ChaosImpactRecords::GetDexBalls();
	const FString Count = FString::Printf(TEXT("登録  %d / %d"), ChaosImpactRecords::CountUsedBalls(), Balls.Num());
	HudText3D(P, Count, 110.0f, 216.0f, 26.0f, Paper);
	for (int32 Index = 0; Index < Balls.Num(); ++Index)
	{
		const FChaosImpactBallRecord* B = R.FindBall(Balls[Index]);
		const bool bUsed = B && B->bUsed;
		FIcon Icon;
		Icon.Kind = EIconKind::Ball;
		Icon.Index = static_cast<int32>(Balls[Index]);
		Icon.Frame = bUsed ? ChaosImpactCollectionPaint::GetUnlockedFrame(Icon) : 0;
		const FBox2D Cell = BallCell(Index);
		const FPainter Cp{Design, Elements, Layer + 10 + Index * 20};
		if (Index == BallSelected)
		{
			RoundedBox(Cp, static_cast<float>(Cell.Min.X) - 7.0f, static_cast<float>(Cell.Min.Y) - 7.0f, 114.0f, 114.0f, 12.0f,
				WithAlpha(Gold, 0.4f + 0.2f * FMath::Sin(Time * 5.0f)));
		}
		ChaosImpactCollectionPaint::PaintIcon(HudAbove(Cp, 1), Cell, Icon, Time, !bUsed);
	}
	const EChaosImpactBallType Type = Balls.IsValidIndex(BallSelected) ? Balls[BallSelected] : EChaosImpactBallType::Normal;
	const FChaosImpactBallRecord* B = R.FindBall(Type);
	const bool bUsed = B && B->bUsed;
	const FPainter D{Design, Elements, Layer + 500};
	RoundedBox(D, 700.0f, 236.0f, 790.0f, 560.0f, 16.0f, FLinearColor(0.02f, 0.03f, 0.08f, 0.85f));
	FIcon Big;
	Big.Kind = EIconKind::Ball;
	Big.Index = static_cast<int32>(Type);
	Big.Frame = bUsed ? ChaosImpactCollectionPaint::GetUnlockedFrame(Big) : 0;
	// (2026-11-26) The ball itself in 3D once used (turned like the キャラ図鑑's model); its locked icon till then.
	const FBox2D View = ViewerRect();
	if (bUsed && IsValid(Viewer) && Viewer->GetPicture() && ViewerKey == 1000 + static_cast<int32>(Type))
	{
		RoundedBox(HudAbove(D, 1), static_cast<float>(View.Min.X), static_cast<float>(View.Min.Y), static_cast<float>(View.GetSize().X),
			static_cast<float>(View.GetSize().Y), 12.0f, FLinearColor(0.05f, 0.06f, 0.14f, 1.0f));
		PaintViewerPicture(Design, Elements, D.Layer + 2, View);
		HudAbove(D, 3).Outline(static_cast<float>(View.Min.X), static_cast<float>(View.Min.Y), static_cast<float>(View.GetSize().X),
			static_cast<float>(View.GetSize().Y), WithAlpha(Gold, 0.35f), 2.0f);
		PaintFullButton(Design, Elements, D.Layer + 6);
	}
	else
	{
		ChaosImpactCollectionPaint::PaintIcon(HudAbove(D, 1), FBox2D(FVector2D(730.0, 266.0), FVector2D(930.0, 466.0)), Big, Time, !bUsed);
	}
	const FPainter T = HudAbove(D, 30);
	const FString Name = bUsed ? FString::Printf(TEXT("%sボール"), ChaosImpactBallTypes::GetDisplayName(Type)) : FString(TEXT("？？？"));
	HudText3D(T, FString::Printf(TEXT("No.%02d"), BallSelected + 1), 960.0f, 262.0f, 22.0f, Gold);
	HudText3D(T, Name, 960.0f, 296.0f, HudFit(Name, 40.0f, 500.0f, TEXT("BlackItalic")), Paper);
	if (!bUsed)
	{
		T.Text(TEXT("一度投げると登録されます"), 960.0f, 370.0f, 22.0f, WithAlpha(Paper, 0.7f), ETextAlign::Left, TEXT("Bold"));
		return;
	}
	// Its line, wrapped onto two rows where it is long.
	const FString Text = BallText(Type);
	FString First = Text, Second;
	if (HudMeasure(Text, 20.0f, TEXT("Bold")) > 500.0f)
	{
		int32 Cut = INDEX_NONE;
		for (int32 Char = Text.Len() / 2; Char < Text.Len() && Cut == INDEX_NONE; ++Char)
		{
			Cut = Text[Char] == TEXT('、') || Text[Char] == TEXT('。') ? Char + 1 : INDEX_NONE;
		}
		Cut = Cut == INDEX_NONE ? Text.Len() / 2 : Cut;
		First = Text.Left(Cut);
		Second = Text.Mid(Cut);
	}
	T.Text(First, 960.0f, 362.0f, HudFit(First, 20.0f, 500.0f, TEXT("Bold")), WithAlpha(Paper, 0.85f), ETextAlign::Left, TEXT("Bold"));
	T.Text(Second, 960.0f, 394.0f, HudFit(Second, 20.0f, 500.0f, TEXT("Bold")), WithAlpha(Paper, 0.85f), ETextAlign::Left, TEXT("Bold"));
	// How often thrown, and the frames it opens.
	RoundedBox(HudAbove(D, 2), 730.0f, 500.0f, 360.0f, 110.0f, 12.0f, FLinearColor(0.06f, 0.08f, 0.18f, 0.95f));
	T.Text(TEXT("投げた回数"), 910.0f, 512.0f, 18.0f, WithAlpha(Paper, 0.7f), ETextAlign::Center, TEXT("Bold"));
	HudText3D(T, Num(B->Thrown), 910.0f, 540.0f, 44.0f, Paper, ETextAlign::Center);
	const int32 Goals[3] = {10, 100, 500};
	for (int32 Tier = 0; Tier < 3; ++Tier)
	{
		FIcon Framed = Big;
		Framed.Frame = Tier + 1;
		const bool bOpenTier = B->Thrown >= Goals[Tier];
		const float X = 1120.0f + Tier * 120.0f;
		ChaosImpactCollectionPaint::PaintIcon(HudAbove(D, 3), FBox2D(FVector2D(X, 500.0), FVector2D(X + 100.0f, 600.0)), Framed, Time, !bOpenTier);
		const FString Need = bOpenTier ? FString(ChaosImpactCollectionPaint::GetFrameName(Tier + 1)) : FString::Printf(TEXT("%s回"), *Num(Goals[Tier]));
		T.Text(Need, X + 50.0f, 608.0f, HudFit(Need, 17.0f, 110.0f, TEXT("Bold")), bOpenTier ? Gold : WithAlpha(Paper, 0.6f), ETextAlign::Center, TEXT("Bold"));
	}
	const int32 Frame = ChaosImpactCollectionPaint::GetUnlockedFrame(Big);
	const FString NextText = Frame >= 3 ? FString(TEXT("ゴールドの枠まで解放しました！"))
		: FString::Printf(TEXT("%sの枠まで あと %s回"), ChaosImpactCollectionPaint::GetFrameName(Frame + 1), *Num(Goals[Frame] - B->Thrown));
	T.Text(NextText, 730.0f, 660.0f, 22.0f, Frame >= 3 ? Gold : WithAlpha(Paper, 0.85f), ETextAlign::Left, TEXT("Bold"));
	T.Text(TEXT("枠つきのアイコンは、プロフィールカードで使えます"), 730.0f, 700.0f, 18.0f, WithAlpha(Paper, 0.6f), ETextAlign::Left, TEXT("Bold"));
}

void UChaosImpactCollectionBoard::PaintBallHistory(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time) const
{
	const FPainter P{Design, Elements, Layer};
	const UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
	static const TCHAR* const Centre[HistoryModes] = {TEXT("ボール使用率"), TEXT("持った数"), TEXT("当てた数"), TEXT("KO数")};
	static const TCHAR* const Unit[HistoryModes] = {TEXT("回 投げた"), TEXT("回 持った"), TEXT("回 当てた"), TEXT("回 KO")};
	const float Since = static_cast<float>(FPlatformTime::Seconds() - HistoryAt);
	// What is counted: four chips across the top.
	for (int32 Mode = 0; Mode < HistoryModes; ++Mode)
	{
		const FBox2D Box = HistoryModeRect(Mode);
		const bool bOn = Mode == HistoryMode;
		const float X = static_cast<float>(Box.Min.X), Y = static_cast<float>(Box.Min.Y);
		const float W = static_cast<float>(Box.GetSize().X), H = static_cast<float>(Box.GetSize().Y);
		RoundedBox(HudAbove(P, 1), X, Y, W, H, H * 0.5f, bOn ? Gold : FLinearColor(0.08f, 0.1f, 0.2f, 0.95f));
		HudAbove(P, 2).Text(HistoryModeNames[Mode], X + W * 0.5f, Y + 9.0f, HudFit(HistoryModeNames[Mode], 20.0f, W - 16.0f), bOn ? Ink : WithAlpha(Paper, 0.75f),
			ETextAlign::Center, TEXT("Black"));
	}
	// The counts, most first.
	struct FRow
	{
		EChaosImpactBallType Type;
		int64 Value;
	};
	TArray<FRow> Rows;
	int64 Total = 0;
	for (const EChaosImpactBallType Type : ChaosImpactRecords::GetDexBalls())
	{
		// (使用率: the special balls only, the normal ball left out: 2026-11-26, the user.)
		if (HistoryMode == 0 && Type == EChaosImpactBallType::Normal)
		{
			continue;
		}
		const FChaosImpactBallRecord* B = R.FindBall(Type);
		// (A 合体ボール counts for both the balls it was made of: 2026-11-26, the user.)
		const int64 Value = !B ? 0 : HistoryMode == 0 ? B->Thrown : HistoryMode == 1 ? B->Picked : HistoryMode == 2 ? B->Hits : B->Knockouts;
		if (Value > 0)
		{
			Rows.Add({Type, Value});
			Total += Value;
		}
	}
	Rows.StableSort([](const FRow& A, const FRow& B) { return A.Value > B.Value; });
	const FString TotalText = FString::Printf(TEXT("合計 %s%s"), *Num(Total), Unit[HistoryMode]);
	P.Text(TotalText, 1490.0f, 232.0f, HudFit(TotalText, 22.0f, 600.0f, TEXT("Black")), WithAlpha(Paper, 0.85f), ETextAlign::Right, TEXT("Black"));

	// ---- The ring: each ball's share in its own colour, growing round from the top when the page or the count changes.
	const FVector2D Centre2D(400.0, 548.0);
	constexpr float Outer = 236.0f;
	constexpr float Inner = 150.0f;
	const float Grow = EaseOut(Since / 0.6f);
	HudAbove(P, 1).Disc(Centre2D, Outer + 16.0f, FLinearColor(0.01f, 0.015f, 0.04f, 0.7f));
	const FPainter Ring = HudAbove(P, 3);
	const auto Segment = [&](const float From, const float To, const FLinearColor& Colour)
	{
		// Small convex pieces (a few degrees each) make the curved band.
		const int32 Steps = FMath::Max(1, FMath::CeilToInt((To - From) / 4.0f));
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			const float A0 = FMath::DegreesToRadians(FMath::Lerp(From, To, static_cast<float>(Step) / Steps));
			const float A1 = FMath::DegreesToRadians(FMath::Lerp(From, To, static_cast<float>(Step + 1) / Steps));
			const FVector2D D0(FMath::Cos(A0), FMath::Sin(A0));
			const FVector2D D1(FMath::Cos(A1), FMath::Sin(A1));
			HudPoly(Ring, {Centre2D + D0 * Inner, Centre2D + D0 * Outer, Centre2D + D1 * Outer, Centre2D + D1 * Inner}, SolidFill(Colour), 1);
		}
	};
	if (Total <= 0)
	{
		Segment(-90.0f, 270.0f, FLinearColor(0.16f, 0.18f, 0.26f, 1.0f));
	}
	else
	{
		float At = -90.0f;
		const FPainter Edges = HudAbove(P, 5);
		const FPainter Pictures = HudAbove(P, 8);
		for (const FRow& Row : Rows)
		{
			const float Sweep = 360.0f * static_cast<float>(Row.Value) / static_cast<float>(Total) * Grow;
			Segment(At, At + Sweep, ChaosImpactBallTypes::GetColor(Row.Type));
			// A dark seam between pieces.
			const float Rad = FMath::DegreesToRadians(At);
			const FVector2D Dir(FMath::Cos(Rad), FMath::Sin(Rad));
			if (Rows.Num() > 1)
			{
				Edges.Line(Centre2D + Dir * (Inner - 1.0f), Centre2D + Dir * (Outer + 1.0f), FLinearColor(0.02f, 0.025f, 0.06f, 1.0f), 3.0f);
			}
			// The ball's picture on a piece big enough for it.
			if (Sweep >= 24.0f)
			{
				const float Mid = FMath::DegreesToRadians(At + Sweep * 0.5f);
				const FVector2D Spot = Centre2D + FVector2D(FMath::Cos(Mid), FMath::Sin(Mid)) * ((Inner + Outer) * 0.5f);
				FIcon Icon;
				Icon.Kind = EIconKind::Ball;
				Icon.Index = static_cast<int32>(Row.Type);
				Icon.Frame = 0;
				ChaosImpactCollectionPaint::PaintIcon(Pictures, FBox2D(Spot - FVector2D(30.0, 30.0), Spot + FVector2D(30.0, 30.0)), Icon, Time);
			}
			At += Sweep;
		}
	}
	// A fine ring inside, and the label in the middle.
	HudAbove(P, 4).Ring(Centre2D, Inner - 12.0f, WithAlpha(Gold, 0.85f), 4.0f, 64);
	const FPainter Middle = HudAbove(P, 10);
	const FString Label = Centre[HistoryMode];
	const float LabelW = HudMeasure(Label, 24.0f, TEXT("Black")) + 34.0f;
	Middle.Box(static_cast<float>(Centre2D.X) - LabelW * 0.5f, static_cast<float>(Centre2D.Y) - 52.0f, LabelW, 44.0f, Ink);
	HudAbove(Middle, 1).Text(Label, static_cast<float>(Centre2D.X), static_cast<float>(Centre2D.Y) - 45.0f, 24.0f, Paper, ETextAlign::Center, TEXT("Black"));
	const FString Big = Total > 0 ? Num(Total) : FString(TEXT("—"));
	HudText3D(HudAbove(Middle, 1), Big, static_cast<float>(Centre2D.X), static_cast<float>(Centre2D.Y) + 2.0f, HudFit(Big, 44.0f, Inner * 1.5f, TEXT("BlackItalic")),
		Paper, ETextAlign::Center);

	// ---- The ranking: three across, most first.
	if (Rows.IsEmpty())
	{
		const FString Hint = TEXT("対戦やアドベンチャーでボールを使うと、ここに記録されます");
		P.Text(TEXT("まだ記録がありません"), 1110.0f, 470.0f, 28.0f, WithAlpha(Paper, 0.75f), ETextAlign::Center, TEXT("Black"));
		P.Text(Hint, 1110.0f, 516.0f, HudFit(Hint, 20.0f, 720.0f, TEXT("Bold")), WithAlpha(Paper, 0.6f), ETextAlign::Center, TEXT("Bold"));
		return;
	}
	constexpr int32 Cols = 3;
	constexpr int32 RowsShown = 7;
	constexpr float CellW = 244.0f;
	for (int32 Index = 0; Index < Rows.Num() && Index < Cols * RowsShown; ++Index)
	{
		const float X = 730.0f + (Index % Cols) * 256.0f;
		const float Y = 280.0f + (Index / Cols) * 76.0f;
		const float In = EaseOut((Since - Index * 0.025f) / 0.3f);
		const FPainter Cell{Design, Elements, Layer + 40 + Index * 6, In};
		RoundedBox(Cell, X, Y, CellW, 68.0f, 10.0f, FLinearColor(0.04f, 0.05f, 0.11f, 0.9f));
		HudAbove(Cell, 1).Box(X + 10.0f, Y + 64.0f, CellW - 20.0f, 3.0f, WithAlpha(ChaosImpactBallTypes::GetColor(Rows[Index].Type), 0.85f));
		const FString Rank = FString::FromInt(Index + 1);
		HudText3D(HudAbove(Cell, 2), Rank, X + 20.0f, Y + 16.0f, 26.0f, Index < 3 ? Gold : Paper, ETextAlign::Center);
		FIcon Icon;
		Icon.Kind = EIconKind::Ball;
		Icon.Index = static_cast<int32>(Rows[Index].Type);
		Icon.Frame = 0;
		ChaosImpactCollectionPaint::PaintIcon(HudAbove(Cell, 2), FBox2D(FVector2D(X + 38.0f, Y + 10.0f), FVector2D(X + 86.0f, Y + 58.0f)), Icon, Time);
		// Its name across the top; the share (big) and the count under it.
		constexpr float TextLeft = 94.0f;
		const float TextW = CellW - TextLeft - 10.0f;
		const FString Name = FString::Printf(TEXT("%sボール"), ChaosImpactBallTypes::GetDisplayName(Rows[Index].Type));
		HudAbove(Cell, 3).Text(Name, X + TextLeft, Y + 5.0f, HudFit(Name, 17.0f, TextW, TEXT("Bold")), WithAlpha(Paper, 0.92f), ETextAlign::Left, TEXT("Bold"));
		const double Share = 100.0 * static_cast<double>(Rows[Index].Value) / static_cast<double>(Total);
		const FString Percent = FString::Printf(TEXT("%.1f%%"), Share);
		HudAbove(Cell, 3).Text(Percent, X + CellW - 10.0f, Y + 28.0f, HudFit(Percent, 24.0f, 86.0f, TEXT("Black")), Paper, ETextAlign::Right, TEXT("Black"));
		const FString Count = FString::Printf(TEXT("%s回"), *Num(Rows[Index].Value));
		HudAbove(Cell, 3).Text(Count, X + TextLeft, Y + 38.0f, HudFit(Count, 15.0f, TextW - 92.0f, TEXT("Bold")), WithAlpha(Paper, 0.65f), ETextAlign::Left, TEXT("Bold"));
	}
	if (Rows.Num() > Cols * RowsShown)
	{
		const FString More = FString::Printf(TEXT("ほか %d種類"), Rows.Num() - Cols * RowsShown);
		P.Text(More, 1490.0f, 790.0f, 16.0f, WithAlpha(Paper, 0.6f), ETextAlign::Right, TEXT("Bold"));
	}
}

void UChaosImpactCollectionBoard::PaintMastery(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time) const
{
	const UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
	for (int32 Index = 0; Index < ChaosImpactRecords::CharacterCount(); ++Index)
	{
		const FChaosImpactCharacterRecord* C = R.FindCharacter(Index);
		const int32 Xp = C ? C->Xp : 0;
		const int32 Level = ChaosImpactRecords::GetLevel(Xp);
		const FBox2D Box = MasteryCell(Index);
		const bool bOn = Index == MasterySelected;
		const FPainter Cp{Design, Elements, Layer + Index * 40};
		// (Only characters this player has used show their 熟練度; the rest wait as ？？？.)
		const bool bUsed = C && (C->bMet || C->Matches > 0);
		Plate(Cp, Box, bOn ? 1.0f : 0.0f, ChaosImpactRecords::GetBadgeColor(ChaosImpactRecords::GetBadge(Level)));
		const float X = static_cast<float>(Box.Min.X), Y = static_cast<float>(Box.Min.Y);
		FIcon Icon;
		Icon.Index = Index;
		Icon.Frame = bUsed ? ChaosImpactRecords::GetBadge(Level) : 0;
		ChaosImpactCollectionPaint::PaintIcon(HudAbove(Cp, 4), FBox2D(FVector2D(X + 12.0f, Y + 12.0f), FVector2D(X + 112.0f, Y + 112.0f)), Icon, Time, !bUsed);
		const FPainter T = HudAbove(Cp, 20);
		if (!bUsed)
		{
			T.Text(TEXT("？？？"), X + 128.0f, Y + 12.0f, 20.0f, Muted, ETextAlign::Left, TEXT("Black"));
			T.Text(TEXT("試合で使うと登録"), X + 128.0f, Y + 56.0f, HudFit(TEXT("試合で使うと登録"), 16.0f, 190.0f, TEXT("Bold")), WithAlpha(Paper, 0.55f),
				ETextAlign::Left, TEXT("Bold"));
			continue;
		}
		const FString Name = ChaosImpactRoster::Get(Index).Name;
		T.Text(Name, X + 128.0f, Y + 12.0f, HudFit(Name, 20.0f, 190.0f), Paper, ETextAlign::Left, TEXT("Black"));
		ChaosImpactCollectionPaint::PaintMasteryStars(HudAbove(Cp, 6), FVector2D(X + 146.0f, Y + 62.0f), 34.0f, Level, Time);
		const float BarX = X + 128.0f, BarW = 192.0f;
		RoundedBox(HudAbove(Cp, 5), BarX, Y + 94.0f, BarW, 10.0f, 5.0f, FLinearColor(0.03f, 0.04f, 0.1f, 0.95f));
		RoundedBox(HudAbove(Cp, 6), BarX, Y + 94.0f, BarW * ChaosImpactRecords::GetLevelProgress(Xp), 10.0f, 5.0f, Level >= ChaosImpactRecords::MaxLevel ? Gold : Ice);
	}
	// The chosen one's next step, by the back button.
	const FChaosImpactCharacterRecord* C = R.FindCharacter(MasterySelected);
	const int32 Xp = C ? C->Xp : 0;
	const int32 Level = ChaosImpactRecords::GetLevel(Xp);
	const int32 Badge = ChaosImpactRecords::GetBadge(Level);
	const int32 NextBadgeLevel = Badge == 0 ? 3 : Badge == 1 ? 5 : Badge == 2 ? 7 : 10;
	const bool bSelectedUsed = C && (C->bMet || C->Matches > 0);
	const FString Line = !bSelectedUsed ? FString(TEXT("まだ使っていないキャラ：試合で自分が使うと登録され、熟練度が上がっていきます"))
		: Level >= ChaosImpactRecords::MaxLevel
		? FString::Printf(TEXT("%s  Lv10  カオスの枠を解放済み！"), ChaosImpactRoster::Get(MasterySelected).Name)
		: FString::Printf(TEXT("%s  Lv%d → Lv%d まで あと %s（試合 +%d ・ KO +%d ・ 勝利 +%d）　Lv%dで%sの枠"), ChaosImpactRoster::Get(MasterySelected).Name,
			Level, Level + 1, *Num(NextLevelXp(Level) - Xp), ChaosImpactRecords::XpMatch, ChaosImpactRecords::XpKnockout, ChaosImpactRecords::XpWin,
			NextBadgeLevel, ChaosImpactCollectionPaint::GetFrameName(Badge + 1));
	const FPainter T{Design, Elements, Layer + 800};
	T.Text(Line, 110.0f, 772.0f, HudFit(Line, 18.0f, 1380.0f, TEXT("Bold")), WithAlpha(Paper, 0.85f), ETextAlign::Left, TEXT("Bold"));
}
