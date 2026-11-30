#include "ChaosImpactSoloStages.h"
#include "ChaosImpact.h"

#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"

namespace
{
	using EKind = EChaosImpactSoloStageKind;

	TArray<FChaosImpactSoloStageInfo> MakeStages()
	{
		TArray<FChaosImpactSoloStageInfo> S;
		const auto Add = [&S](const int32 Number, const int32 Map, const TCHAR* Name, const TCHAR* Area, const TCHAR* Blurb,
			const EKind Kind, const TArray<int32>& Requires, const TCHAR* Level = TEXT(""))
		{
			FChaosImpactSoloStageInfo& Info = S.AddDefaulted_GetRef();
			Info.Number = Number;
			Info.Map = Map;
			Info.Name = Name;
			Info.Area = Area;
			Info.Blurb = Blurb;
			Info.Kind = Kind;
			Info.Requires = Requires;
			Info.Level = Level;
		};
		// ---- Map 1: the world the United States of Dett Ball has occupied. (2026-11-22: six worlds of five, one after
		// another: three stages, a minigame with a special ball, a boss.)
		const TCHAR* W1 = TEXT("占領された港町");
		Add(1, 1, TEXT("宣言の夜"), W1, TEXT("街頭ビジョンに大統領。ボールを没収しに来た合衆国兵を追い払え！"), EKind::Normal, {},
			TEXT("/Game/ChaosImpact/solo/Lvl_SoloStage1"));
		Add(2, 1, TEXT("霧の桟橋"), W1, TEXT("霧で遠くが見えない。近くの敵から確実に。"), EKind::Normal, {1}, TEXT("/Game/ChaosImpact/solo/Lvl_Solo_02_MistyPier"));
		Add(3, 1, TEXT("朝どれ大漁市場"), W1, TEXT("床を大きな魚がびちびち跳ね回る。奥の卸売市場は「本日休市」……？"), EKind::Normal, {2},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_03_FishMarket"));
		Add(4, 1, TEXT("クレーン操車場"), W1, TEXT("ミニゲーム：アンカーでコンテナの山を渡れ。"), EKind::MiniGame, {3},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_04_CraneYard"));
		Add(5, 1, TEXT("右斜め上卸売市場"), W1, TEXT("マグロ市場を仕切る市場長、サカサ・ニコラ。手下のマグロに気をつけろ。"), EKind::Boss, {4});
		const TCHAR* W2 = TEXT("霧氷の森");
		const TCHAR* W3 = TEXT("天空の参道");
		const TCHAR* W4 = TEXT("合衆国 氷の州");
		const TCHAR* W5 = TEXT("合衆国 炎の州");
		const TCHAR* W6 = TEXT("合衆国 首都");
		// (2026-11-22) The road on out of a world, and into the next (a map each: the road runs off one map and onto the next).
		Add(ChaosImpactSolo::GetRoadOut(1), 1, W2, W1, TEXT("この道の先、霧氷の森。"), EKind::Gate, {5});
		Add(ChaosImpactSolo::GetRoadIn(2), 2, W1, W2, TEXT("来た道を戻ると、占領された港町。"), EKind::Gate, {5});
		Add(ChaosImpactSolo::GetRoadOut(2), 2, W3, W2, TEXT("この道の先、天空の参道。"), EKind::Gate, {10});
		Add(ChaosImpactSolo::GetRoadIn(3), 3, W2, W3, TEXT("来た道を戻ると、霧氷の森。"), EKind::Gate, {10});
		Add(ChaosImpactSolo::GetRoadOut(4), 4, W5, W4, TEXT("この道の先、合衆国 炎の州。"), EKind::Gate, {20});
		Add(ChaosImpactSolo::GetRoadIn(5), 5, W4, W5, TEXT("来た道を戻ると、合衆国 氷の州。"), EKind::Gate, {20});
		Add(ChaosImpactSolo::GetRoadOut(5), 5, W6, W5, TEXT("この道の先、合衆国 首都。"), EKind::Gate, {25});
		Add(ChaosImpactSolo::GetRoadIn(6), 6, W5, W6, TEXT("来た道を戻ると、合衆国 炎の州。"), EKind::Gate, {25});
		Add(6, 2, TEXT("粉雪の小径"), W2, TEXT("雪をかぶった木が射線をさえぎる。回り込んで当てろ。"), EKind::Normal, {5},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_W2_1_PowderTrail"));
		Add(7, 2, TEXT("ぬくぬく地下迷宮"), W2, TEXT("雪の下に広がるアリの巣。部屋から部屋へ、アントキッズの群れと戦う。"), EKind::Normal, {6},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_W2_2_AntNest"));
		Add(8, 2, TEXT("星降る舞踏会"), W2, TEXT("回る舞踏の床の上で、ひらひらよけまくるドッジ妖精たちに当ててみろ。"), EKind::Normal, {7},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_W2_3_StarBallroom"));
		Add(9, 2, TEXT("雪だるまボウリング"), W2, TEXT("ミニゲーム：スノーボールを転がして大きくし、雪だるまのピンを倒せ。"), EKind::MiniGame, {8},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_W2_4_SnowBowling"));
		Add(10, 2, TEXT("霧氷の巣"), W2, TEXT("森を占領したシマエナガ。本気を出すと……"), EKind::Story, {9},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_08_SnowForest"));
		Add(11, 3, TEXT("雲海の参道"), W3, TEXT("雲の上の参道。足もとの雲に気をつけろ。"), EKind::Normal, {10},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_14_CloudPath"));
		Add(12, 3, TEXT("風の吊り橋"), W3, TEXT("雲の上の大きな吊り橋。時々吹く横風でボールが流され、体も押される。風を読んで当てろ。"), EKind::Normal, {11},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_W3_2_WindBridge"));
		Add(13, 3, TEXT("雲間の灯台"), W3, TEXT("灯台の光が地面をなぎ払う。光る線が出たら離れろ。敵を巻き込むこともできる。"), EKind::Normal, {12},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_W3_3_Lighthouse"));
		Add(14, 3, TEXT("雲のリングくぐり"), W3, TEXT("ミニゲーム：ドライブボールを操って雲の輪をくぐり、鐘を鳴らせ。"), EKind::MiniGame, {13},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_W3_4_CloudRings"));
		Add(15, 3, TEXT("空中神殿"), W3, TEXT("門番を倒せば天空の門が開き、合衆国本土へ渡れる。"), EKind::Story, {14},
			TEXT("/Game/ChaosImpact/solo/Lvl_SoloStage2"));
		Add(ChaosImpactSolo::GateToMap2, 3, TEXT("天空の門"), W3, TEXT("この先、デットボール合衆国。"), EKind::Gate, {15});
		// ---- Map 2: the United States of Dett Ball itself.
		Add(ChaosImpactSolo::GateToMap1, 4, TEXT("天空の門"), TEXT("合衆国の国境"), TEXT("占領された世界へ戻る門。"), EKind::Gate, {15});
		Add(16, 4, TEXT("雪原の駅"), W4, TEXT("合衆国の国境の駅。深い雪の中は足が遅くなる。除雪した道を使え。アイスボールが多めに出る。"), EKind::Normal, {15},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_W4_1_SnowStation"));
		Add(17, 4, TEXT("氷晶の洞窟"), W4, TEXT("凍った湖の洞窟。氷の上はつるつる滑る。岩の島なら踏んばれる。"), EKind::Normal, {16},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_W4_2_CrystalCave"));
		Add(18, 4, TEXT("氷鏡の回廊"), W4, TEXT("大統領像が並ぶ鏡の回廊。氷の鏡に当たったボールは勢いそのままに跳ね返る。反射で当てろ。"), EKind::Normal, {17},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_W4_3_MirrorHall"));
		Add(19, 4, TEXT("氷像ビリヤード"), W4, TEXT("ミニゲーム：サンダーボールを壁で跳ね返して、氷像を全部割れ。"), EKind::MiniGame, {18},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_W4_4_IceBilliards"));
		Add(20, 4, TEXT("吹雪のスキー場"), W4, TEXT("休暇中に呼び戻されたRobo。吹雪が横から吹きつける。"), EKind::Boss, {19});
		Add(21, 5, TEXT("湯けむり温泉街"), W5, TEXT("火山のふもとの温泉街。足もとに赤い輪が出たら間欠泉が噴き上がる。ボールも吹き上げられる。"), EKind::Normal, {20},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_W5_1_HotSpring"));
		Add(22, 5, TEXT("溶岩の鋳造所"), W5, TEXT("火口の中の鋳造所。床を横切るベルトコンベアに乗ると運ばれる。流れに逆らうか、乗って回り込むか。"), EKind::Normal, {21},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_W5_2_Foundry"));
		Add(23, 5, TEXT("炎の闘技場"), W5, TEXT("溶岩に囲まれた闘技場。休みなしの連続ウェーブ。最後はマグ・カープ応援団の団長が降りてくる。"), EKind::Normal, {22},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_W5_3_FireArena"));
		Add(24, 5, TEXT("溶岩わたり"), W5, TEXT("ミニゲーム：アイスボールで溶岩を固めて道を作れ。溶ける前に渡り切れ。"), EKind::MiniGame, {23},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_W5_4_LavaCrossing"));
		Add(25, 5, TEXT("炎のデータセンター"), W5, TEXT("セル。使った技を覚えて撃ち返してくる。"), EKind::Boss, {24});
		Add(26, 6, TEXT("首都の大通り"), W6, TEXT("議事堂へ続く首都の大通り。戦車やバリケードを盾に、合衆国軍の総攻撃をしのげ。"), EKind::Normal, {25},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_W6_1_Avenue"));
		Add(27, 6, TEXT("地下鉄の追走"), W6, TEXT("首都の地下鉄の大きな駅。信号が赤になり線路が光ったら電車が来る。線路から離れろ。"), EKind::Normal, {26},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_W6_2_Subway"));
		Add(28, 6, TEXT("合衆国議事堂"), W6, TEXT("倒したはずのボスたちが待ち受ける。"), EKind::Story, {27});
		Add(29, 6, TEXT("ボール没収工場"), W6, TEXT("ミニゲーム：フックで没収されたボールを取り返せ！"), EKind::MiniGame, {28},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_W6_4_BallFactory"));
		Add(30, 6, TEXT("ホワイトボールハウス"), W6, TEXT("大統領ドッチ・ボールとの決戦。"), EKind::Story, {29},
			TEXT("/Game/ChaosImpact/solo/Lvl_Solo_30_WhiteBallHouse"));
		return S;
	}
}

int32 ChaosImpactSolo::GetWorld(const int32 Number)
{
	return Number >= 1 && Number <= StageCount ? (Number - 1) / StagesPerWorld + 1 : 0;
}

int32 ChaosImpactSolo::GetPlaceInWorld(const int32 Number)
{
	return Number >= 1 && Number <= StageCount ? (Number - 1) % StagesPerWorld + 1 : 0;
}

FString ChaosImpactSolo::GetLabel(const int32 Number)
{
	const int32 World = GetWorld(Number);
	if (World > 0)
	{
		return FString::Printf(TEXT("%d-%d"), World, GetPlaceInWorld(Number));
	}
	// A road's end: the world it leads to.
	if (IsRoadEnd(Number))
	{
		int32 Map = 0;
		GetPortalDestination(Number, Map);
		return FString::Printf(TEXT("W%d"), Map);
	}
	return FString(TEXT("門"));
}

int32 ChaosImpactSolo::GetTier(const int32 Number)
{
	// One road from 1 to 30: the very first stage on its own (a few weak soldiers, no boss: to learn in), then the tiers
	// rise evenly along the road (2026-11-22: the user found the start too hard and too long).
	if (Number <= 1)
	{
		return 0;
	}
	return FMath::Clamp(1 + FMath::RoundToInt((Number - 2) * 9.0f / (StageCount - 2)), 1, 10);
}

ChaosImpactSolo::FDifficulty ChaosImpactSolo::GetDifficulty(const int32 Number, int32 Mode)
{
	using ELevel = EChaosImpactCPULevel;
	// Minions, at once, weak, strong, the room's boss (普通).
	static const FDifficulty Tiers[] = {
		{2, 1, 2, 0, ELevel::Weak, false}, // 1-1: two weak soldiers, one at a time, no boss
		{3, 1, 3, 0, ELevel::Weak},
		{3, 2, 2, 0, ELevel::Weak},
		{4, 2, 2, 0, ELevel::Normal},
		{4, 2, 1, 0, ELevel::Normal},
		{5, 3, 1, 0, ELevel::Strong},
		{5, 3, 0, 1, ELevel::Strong},
		{5, 3, 0, 2, ELevel::Strong},
		{6, 3, 0, 2, ELevel::Strongest},
		{6, 4, 0, 3, ELevel::Strongest},
		{6, 4, 0, 4, ELevel::Strongest},
	};
	FDifficulty Plan = Tiers[FMath::Clamp(GetTier(Number), 0, static_cast<int32>(UE_ARRAY_COUNT(Tiers)) - 1)];
	if (Mode < 0)
	{
		Mode = GetActiveDifficulty();
	}
	const auto Step = [](const ELevel Level, const int32 By)
	{
		return static_cast<ELevel>(FMath::Clamp(static_cast<int32>(Level) + By, static_cast<int32>(ELevel::Weak), static_cast<int32>(ELevel::Strongest)));
	};
	switch (Mode)
	{
	case DifficultyEasy:
		// Fewer, all weak, one at a time; the room's boss a step down.
		Plan.Minions = FMath::Max(1, FMath::RoundToInt(Plan.Minions * 0.6f));
		Plan.MaxAlive = FMath::Max(1, Plan.MaxAlive - 1);
		Plan.Weak = Plan.Minions;
		Plan.Strong = 0;
		Plan.BossLevel = Step(Plan.BossLevel, -1);
		break;
	case DifficultyHard:
		// One more, one more at once, fewer weak, more strong; the boss a step up (the first stage gets its boss).
		Plan.Minions += 1;
		Plan.MaxAlive += 1;
		Plan.Weak = FMath::Max(0, Plan.Weak - 2);
		Plan.Strong = FMath::Min(Plan.Minions, Plan.Strong + 1);
		Plan.BossLevel = Step(Plan.BossLevel, 1);
		Plan.bRoomBoss = true;
		break;
	case DifficultyExtreme:
		// Many more, many at once, none weak, most strong; the strongest boss everywhere.
		Plan.Minions += 3;
		Plan.MaxAlive += 2;
		Plan.Weak = 0;
		Plan.Strong = FMath::Min(Plan.Minions, Plan.Strong + 3);
		Plan.BossLevel = ELevel::Strongest;
		Plan.bRoomBoss = true;
		break;
	default:
		break;
	}
	Plan.MaxAlive = FMath::Clamp(Plan.MaxAlive, 1, Plan.Minions);
	Plan.Weak = FMath::Min(Plan.Weak, Plan.Minions);
	Plan.Strong = FMath::Min(Plan.Strong, Plan.Minions - Plan.Weak);
	return Plan;
}

const TCHAR* ChaosImpactSolo::GetDifficultyName(const int32 Mode)
{
	switch (Mode)
	{
	case DifficultyEasy: return TEXT("簡単");
	case DifficultyHard: return TEXT("難しい");
	case DifficultyExtreme: return TEXT("カオス");
	default: return TEXT("普通");
	}
}

const TCHAR* ChaosImpactSolo::GetDifficultyBlurb(const int32 Mode)
{
	switch (Mode)
	{
	case DifficultyEasy: return TEXT("敵が少なく弱い。ミニゲームもゆるめ。はじめての人に。");
	case DifficultyHard: return TEXT("敵が多く強い。ミニゲームもきびしい。腕に自信がある人に。");
	case DifficultyExtreme: return TEXT("最強の敵が大勢で襲いかかる。クリアした人だけの挑戦。");
	default: return TEXT("ふつうの手ごたえ。少しずつ強くなる敵と戦う。");
	}
}

int32 ChaosImpactSolo::GetActiveDifficulty()
{
	const UChaosImpactSoloProgress* Progress = UChaosImpactSoloProgress::Load();
	return Progress ? FMath::Clamp(Progress->Difficulty, DifficultyEasy, DifficultyExtreme) : DifficultyNormal;
}

float ChaosImpactSolo::ByDifficulty(const float Easy, const float Normal, const float Hard, const float Extreme)
{
	switch (GetActiveDifficulty())
	{
	case DifficultyEasy: return Easy;
	case DifficultyHard: return Hard;
	case DifficultyExtreme: return Extreme;
	default: return Normal;
	}
}

float ChaosImpactSolo::GetBossHealth(const UObject* WorldContext, const float Normal)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World || !World->URL.HasOption(TEXT("CISolo")))
	{
		return Normal;
	}
	return FMath::Max(1.0f, FMath::RoundToFloat(Normal * ByDifficulty(0.7f, 1.0f, 1.3f, 1.6f)));
}

int32 UChaosImpactSoloProgress::PendingNewDifficulty = ChaosImpactSolo::DifficultyNormal;

bool UChaosImpactSoloProgress::IsExtremeUnlocked()
{
	return ChaosImpactSolo::IsGameCleared();
}

namespace
{
	FString UnlocksSlot();
	bool GUnlockNotice = false;
	/** (Read now and then: the character select asks every frame.) */
	double GClearedCheckedAt = -100.0;
	bool GClearedCached = false;
}

bool ChaosImpactSolo::IsGameCleared()
{
	const double Now = FPlatformTime::Seconds();
	if (Now - GClearedCheckedAt < 2.0)
	{
		return GClearedCached;
	}
	GClearedCheckedAt = Now;
	ChaosImpactSolo::EnsureProgressGeneration();
	bool bCleared = false;
	if (UGameplayStatics::DoesSaveGameExist(UnlocksSlot(), 0))
	{
		if (const UChaosImpactUnlocks* Unlocks = Cast<UChaosImpactUnlocks>(UGameplayStatics::LoadGameFromSlot(UnlocksSlot(), 0)))
		{
			bCleared = Unlocks->bSoloCleared;
		}
	}
	if (!bCleared)
	{
		// (A file that cleared it before this was kept apart.)
		for (int32 Slot = 1; Slot <= UChaosImpactSoloProgress::SlotCount && !bCleared; ++Slot)
		{
			bCleared = UChaosImpactSoloProgress::DoesSlotExist(Slot) && UChaosImpactSoloProgress::LoadSlot(Slot)->IsCleared(StageCount);
		}
	}
	GClearedCached = bCleared;
	return bCleared;
}

bool ChaosImpactSolo::MarkGameCleared()
{
	GClearedCheckedAt = -100.0;
	const bool bBefore = IsGameCleared();
	UChaosImpactUnlocks* Unlocks = Cast<UChaosImpactUnlocks>(UGameplayStatics::CreateSaveGameObject(UChaosImpactUnlocks::StaticClass()));
	Unlocks->bSoloCleared = true;
	UGameplayStatics::SaveGameToSlot(Unlocks, UnlocksSlot(), 0);
	GClearedCheckedAt = -100.0;
	return !bBefore;
}

bool ChaosImpactSolo::TakeUnlockNotice()
{
	const bool bShow = GUnlockNotice;
	GUnlockNotice = false;
	return bShow;
}

void ChaosImpactSolo::SetUnlockNotice(const bool bShow)
{
	GUnlockNotice = bShow;
}

const TArray<FChaosImpactSoloStageInfo>& ChaosImpactSolo::GetStages()
{
	static const TArray<FChaosImpactSoloStageInfo> Stages = MakeStages();
	return Stages;
}

const FChaosImpactSoloStageInfo* ChaosImpactSolo::FindStage(const int32 Number)
{
	return GetStages().FindByPredicate([Number](const FChaosImpactSoloStageInfo& Info) { return Info.Number == Number; });
}

FString ChaosImpactSolo::GetLevelPackage(const int32 Number)
{
	const FChaosImpactSoloStageInfo* Info = FindStage(Number);
	return Info ? FString(Info->Level) : FString();
}

FString ChaosImpactSolo::GetMapPackage(const int32 Map)
{
	return FString::Printf(TEXT("/Game/ChaosImpact/solo/WorldMap/Lvl_SoloWorldMap%d"), FMath::Clamp(Map, 1, WorldCount));
}

bool ChaosImpactSolo::IsRoadEnd(const int32 Number)
{
	return (Number > RoadOutBase && Number <= RoadOutBase + WorldCount) || (Number > RoadInBase && Number <= RoadInBase + WorldCount);
}

bool ChaosImpactSolo::IsEntrance(const int32 Number)
{
	return Number == GateToMap1 || (Number > RoadInBase && Number <= RoadInBase + WorldCount);
}

int32 ChaosImpactSolo::GetPortalDestination(const int32 Number, int32& OutMap)
{
	if (Number == GateToMap2)
	{
		OutMap = 4;
		return GateToMap1;
	}
	if (Number == GateToMap1)
	{
		OutMap = 3;
		return GateToMap2;
	}
	if (Number > RoadOutBase && Number <= RoadOutBase + WorldCount)
	{
		OutMap = Number - RoadOutBase + 1;
		return GetRoadIn(OutMap);
	}
	if (Number > RoadInBase && Number <= RoadInBase + WorldCount)
	{
		OutMap = Number - RoadInBase - 1;
		return GetRoadOut(OutMap);
	}
	OutMap = 0;
	return 0;
}

int32 ChaosImpactSolo::GetRoadNeighbour(const int32 Number)
{
	if (Number > RoadOutBase && Number <= RoadOutBase + WorldCount)
	{
		return (Number - RoadOutBase) * StagesPerWorld;
	}
	if (Number > RoadInBase && Number <= RoadInBase + WorldCount)
	{
		return (Number - RoadInBase - 1) * StagesPerWorld + 1;
	}
	return 0;
}

namespace
{
	/** The file chosen on solo mode's title (kept while the game runs, across levels). */
	int32 GSoloActiveSlot = 1;
	/** Before there were three files, the one progress was saved here: it becomes file 1. */
	const TCHAR* const LegacySlotName = TEXT("ChaosImpactSoloProgress");

	/** The tests' files instead of the player's: while a test runs, and in a whole run started for tests (the command line
	 *  runs them: the title reads its files before a test begins and the world map saves after it has ended). */
	bool UsesTestSaves()
	{
		static const bool bTestRun = !UE_BUILD_SHIPPING && FString(FCommandLine::Get()).Contains(TEXT("Automation RunTest"));
		return GIsAutomationTesting || bTestRun;
	}
}

namespace
{
	FString UnlocksSlot()
	{
		return UsesTestSaves() ? TEXT("ChaosImpactUnlocks_Test") : TEXT("ChaosImpactUnlocks");
	}
}

int32 UChaosImpactSoloProgress::GetActiveSlot()
{
	return GSoloActiveSlot;
}

void UChaosImpactSoloProgress::SetActiveSlot(const int32 Slot)
{
	GSoloActiveSlot = FMath::Clamp(Slot, 1, SlotCount);
}

FString UChaosImpactSoloProgress::GetSlotName(const int32 Slot)
{
	const int32 Clamped = FMath::Clamp(Slot, 1, SlotCount);
	return UsesTestSaves() ? FString::Printf(TEXT("ChaosImpactSoloProgress_Test_%d"), Clamped)
		: FString::Printf(TEXT("ChaosImpactSoloProgress_%d"), Clamped);
}

FString UChaosImpactSoloProgress::GetSlotName()
{
	return GetSlotName(GSoloActiveSlot);
}

namespace
{
	/**
	 * (2026-11-24, the user: 「ソロモードの進行度を皆リセット」) Every machine's solo files start over once: a file saved before
	 * this generation (the three slots, the old single file, and the game-cleared unlock) is erased the first time solo
	 * saves are touched. Raise it to wipe everyone's progress again.
	 */
	constexpr int32 SoloProgressGeneration = 2;
	const TCHAR* const SoloWipeSection = TEXT("/Script/ChaosImpact.SoloProgress");
	const TCHAR* const SoloWipeKey = TEXT("ProgressGeneration");
	bool GSoloWipeChecked = false;

	void EnsureSoloProgressGeneration()
	{
		if (GSoloWipeChecked || UsesTestSaves() || !GConfig)
		{
			return;
		}
		GSoloWipeChecked = true;
		int32 Generation = 1;
		GConfig->GetInt(SoloWipeSection, SoloWipeKey, Generation, GGameUserSettingsIni);
		if (Generation >= SoloProgressGeneration)
		{
			return;
		}
		int32 Erased = 0;
		for (int32 Slot = 1; Slot <= UChaosImpactSoloProgress::SlotCount; ++Slot)
		{
			const FString Name = FString::Printf(TEXT("ChaosImpactSoloProgress_%d"), Slot);
			Erased += UGameplayStatics::DoesSaveGameExist(Name, 0) && UGameplayStatics::DeleteGameInSlot(Name, 0) ? 1 : 0;
		}
		Erased += UGameplayStatics::DoesSaveGameExist(LegacySlotName, 0) && UGameplayStatics::DeleteGameInSlot(LegacySlotName, 0) ? 1 : 0;
		Erased += UGameplayStatics::DoesSaveGameExist(TEXT("ChaosImpactUnlocks"), 0) && UGameplayStatics::DeleteGameInSlot(TEXT("ChaosImpactUnlocks"), 0) ? 1 : 0;
		GConfig->SetInt(SoloWipeSection, SoloWipeKey, SoloProgressGeneration, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
		GClearedCheckedAt = -100.0;
		UE_LOG(LogChaosImpact, Log, TEXT("Solo progress reset to generation %d (%d saved files erased)"), SoloProgressGeneration, Erased);
	}
}

void ChaosImpactSolo::EnsureProgressGeneration()
{
	EnsureSoloProgressGeneration();
}

bool UChaosImpactSoloProgress::DoesSlotExist(const int32 Slot)
{
	EnsureSoloProgressGeneration();
	return UGameplayStatics::DoesSaveGameExist(GetSlotName(Slot), 0)
		|| (Slot == 1 && !UsesTestSaves() && UGameplayStatics::DoesSaveGameExist(LegacySlotName, 0));
}

UChaosImpactSoloProgress* UChaosImpactSoloProgress::LoadSlot(const int32 Slot)
{
	EnsureSoloProgressGeneration();
	FString Name = GetSlotName(Slot);
	if (!UGameplayStatics::DoesSaveGameExist(Name, 0) && Slot == 1 && !UsesTestSaves())
	{
		Name = LegacySlotName;
	}
	if (UGameplayStatics::DoesSaveGameExist(Name, 0))
	{
		if (UChaosImpactSoloProgress* Saved = Cast<UChaosImpactSoloProgress>(UGameplayStatics::LoadGameFromSlot(Name, 0)))
		{
			return Saved;
		}
	}
	return Cast<UChaosImpactSoloProgress>(UGameplayStatics::CreateSaveGameObject(StaticClass()));
}

void UChaosImpactSoloProgress::DeleteSlot(const int32 Slot)
{
	UGameplayStatics::DeleteGameInSlot(GetSlotName(Slot), 0);
	if (Slot == 1 && !UsesTestSaves())
	{
		UGameplayStatics::DeleteGameInSlot(LegacySlotName, 0);
	}
}

UChaosImpactSoloProgress* UChaosImpactSoloProgress::Load()
{
	return LoadSlot(GSoloActiveSlot);
}

void UChaosImpactSoloProgress::Save()
{
	LastPlayed = FDateTime::Now();
	UGameplayStatics::SaveGameToSlot(this, GetSlotName(), 0);
}

void UChaosImpactSoloProgress::ResetAll()
{
	Cleared.Reset();
	Shown.Reset();
	LastNode = 1;
	bUnlockAll = false;
	Difficulty = ChaosImpactSolo::DifficultyNormal;
	Lives = ChaosImpactSolo::StartLives;
	Save();
}

bool UChaosImpactSoloProgress::IsAvailable(const int32 Number) const
{
	const FChaosImpactSoloStageInfo* Info = ChaosImpactSolo::FindStage(Number);
	if (!Info)
	{
		return false;
	}
	if (bUnlockAll)
	{
		return true;
	}
	for (const int32 Need : Info->Requires)
	{
		if (!IsCleared(Need))
		{
			return false;
		}
	}
	return true;
}

bool UChaosImpactSoloProgress::IsRevealed(const int32 Number) const
{
	if (IsAvailable(Number) || IsCleared(Number))
	{
		return true;
	}
	const FChaosImpactSoloStageInfo* Info = ChaosImpactSolo::FindStage(Number);
	if (Info && Info->Kind == EChaosImpactSoloStageKind::Gate)
	{
		// A gate shows once the stage it stands behind (the last it needs) is cleared, sealed until all are.
		return Info->Requires.Num() && IsCleared(Info->Requires.Last());
	}
	return Info && Info->Requires.ContainsByPredicate([this](const int32 Need) { return IsCleared(Need); });
}

void UChaosImpactSoloProgress::MarkCleared(const int32 Number)
{
	Cleared.AddUnique(Number);
}

int32 UChaosImpactSoloProgress::CountCleared(const int32 Map) const
{
	int32 Count = 0;
	for (const int32 Number : Cleared)
	{
		const FChaosImpactSoloStageInfo* Info = ChaosImpactSolo::FindStage(Number);
		Count += Info && Info->Map == Map && Info->Kind != EChaosImpactSoloStageKind::Gate ? 1 : 0;
	}
	return Count;
}
