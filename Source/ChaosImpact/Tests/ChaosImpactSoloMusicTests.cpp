#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactBossScene.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactMusic.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactPresidentBoss.h"
#include "ChaosImpactSimaeBoss.h"
#include "ChaosImpactSoloRoom.h"
#include "ChaosImpactSoloStages.h"
#include "Components/BoxComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"

namespace
{
	/**
	 * Solo mode's music (2026-11-22): the world map's song, a jingle over it and the song again; a world's stage song; STAGE
	 * CLEAR!'s jingle; a minigame's; a boss's arrival, talk and fight (シマエナガ, stage 10); the second map's song; the
	 * President's arrival and talk, the fight, and the ending.
	 */
	class FSoloMusicCommand : public IAutomationLatentCommand
	{
	public:
		explicit FSoloMusicCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld())
				{
					World = Context.World();
				}
			}
			if (Now - StartedAt > 600.0)
			{
				Test->AddError(FString::Printf(TEXT("Stuck at step %d."), Step));
				return true;
			}
			if (!World || Now < NextAt)
			{
				return false;
			}
			AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController());
			UChaosImpactMusic* Music = World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UChaosImpactMusic>() : nullptr;
			if (!PC || !Music)
			{
				return false;
			}
			AChaosImpactCharacter* Own = Cast<AChaosImpactCharacter>(PC->GetPawn());
			AChaosImpactBossScene* Scene = AChaosImpactBossScene::GetActive(World);
			// Waits (up to Limit seconds from the step's start) for this scene and song; on, or an error.
			const auto Expect = [&](const TCHAR* What, const EChaosImpactBgm Want, const TCHAR* Song, const double Limit) -> bool
			{
				if (StepAt <= 0.0)
				{
					StepAt = Now;
				}
				const bool bThere = Music->GetCurrent() == Want && (Song == nullptr ? true : Music->GetCurrentTrackName() == Song);
				if (bThere)
				{
					UE_LOG(LogTemp, Display, TEXT("SOLOMUSIC ok: %s (%s after %.1f s)"), What, *Music->GetCurrentTrackName(), Now - StepAt);
					StepAt = 0.0;
					return true;
				}
				if (Now - StepAt > Limit)
				{
					Test->AddError(FString::Printf(TEXT("%s: scene %d, song %s"), What, static_cast<int32>(Music->GetCurrent()), *Music->GetCurrentTrackName()));
					StepAt = 0.0;
					Failed = true;
					return true;
				}
				return false;
			};
			const auto Next = [&](const int32 To, const double Wait = 0.2)
			{
				Step = Failed ? 99 : To;
				NextAt = Now + Wait;
			};
			switch (Step)
			{
			case 0:
			{
				UChaosImpactSoloProgress* Progress = UChaosImpactSoloProgress::Load();
				Progress->ResetAll();
				for (int32 Id = 1; Id <= 29; ++Id)
				{
					Progress->MarkCleared(Id);
				}
				for (const FChaosImpactSoloStageInfo& Info : ChaosImpactSolo::GetStages())
				{
					Progress->Shown.Add(Info.Number);
				}
				Progress->LastNode = 4;
				Progress->Save();
				PC->OpenSoloWorldMap(1, 4);
				Next(1, 2.0);
				return false;
			}
			case 1:
				if (Expect(TEXT("The first map: ころころワールド"), EChaosImpactBgm::SoloMap, TEXT("BGM_KorokoroWorld"), 30.0))
				{
					UChaosImpactMusic::PlayJingle(PC, EChaosImpactJingle::NextWorld);
					Next(2, 0.1);
				}
				return false;
			case 2:
				if (Expect(TEXT("Into the next world: 明日へのファンファーレ"), EChaosImpactBgm::SoloMap, TEXT("BGM_AshitaFanfare"), 3.0))
				{
					Next(3);
				}
				return false;
			case 3:
				if (Expect(TEXT("After it, the map's song again"), EChaosImpactBgm::SoloMap, TEXT("BGM_KorokoroWorld"), 25.0))
				{
					PC->OpenSoloLevel(6);
					Next(4, 2.0);
				}
				return false;
			case 4:
				if (Expect(TEXT("World 2's stage: White ice snowing"), EChaosImpactBgm::SoloStage, TEXT("BGM_WhiteIceSnowing"), 40.0))
				{
					Next(5, 2.0);
				}
				return false;
			case 5:
				if (StepAt <= 0.0)
				{
					PC->NotifySoloStageCleared();
				}
				if (Expect(TEXT("STAGE CLEAR!: its jingle"), EChaosImpactBgm::SoloClear, TEXT("BGM_StageClear"), 3.0))
				{
					Next(6, 0.5);
				}
				return false;
			case 6:
				if (Expect(TEXT("Back on the map: its song"), EChaosImpactBgm::SoloMap, TEXT("BGM_KorokoroWorld"), 40.0))
				{
					PC->OpenSoloLevel(9);
					Next(7, 2.0);
				}
				return false;
			case 7:
				if (Expect(TEXT("A minigame: ターイムアタッーク！"), EChaosImpactBgm::SoloMiniGame, TEXT("BGM_TimeAttack"), 40.0))
				{
					PC->OpenSoloLevel(10);
					Next(8, 2.0);
				}
				return false;
			case 8:
				if (Expect(TEXT("The boss's stage before its arena: the world's song"), EChaosImpactBgm::SoloStage, TEXT("BGM_WhiteIceSnowing"), 40.0))
				{
					Next(9, 1.5);
				}
				return false;
			case 9:
			{
				AChaosImpactSoloRoom* Room = nullptr;
				for (TActorIterator<AChaosImpactSoloRoom> It(World); It; ++It)
				{
					Room = *It;
				}
				if (!Room || !Own)
				{
					Test->AddError(TEXT("No arena on stage 10"));
					return true;
				}
				Own->TeleportTo(Room->EntryTrigger->GetComponentLocation() + FVector(0.0f, 0.0f, 60.0f), Own->GetActorRotation());
				Room->StartRoom(Own);
				Next(10, 0.5);
				return false;
			}
			case 10:
				if (Expect(TEXT("Its arrival: ゴリラ登場"), EChaosImpactBgm::BossEntrance, TEXT("BGM_GorillaToujou"), 5.0))
				{
					Next(11, 3.0);
				}
				return false;
			case 11:
				if (StepAt <= 0.0 && Scene && Scene->GetPart() == AChaosImpactBossScene::EPart::Arrival)
				{
					Scene->RequestSkip();
				}
				if (Expect(TEXT("Its talk: うさぎのひみつ"), EChaosImpactBgm::BossTalk, TEXT("BGM_UsagiNoHimitsu"), 5.0))
				{
					Next(12, 3.0);
				}
				return false;
			case 12:
				if (StepAt <= 0.0 && Scene && Scene->GetPart() == AChaosImpactBossScene::EPart::TalkBefore)
				{
					Scene->RequestSkip();
				}
				if (Expect(TEXT("Its fight: Crystal Battle"), EChaosImpactBgm::BossFight, TEXT("BGM_CrystalBattle"), 15.0))
				{
					PC->OpenSoloWorldMap(4, 16);
					Next(13, 2.0);
				}
				return false;
			case 13:
				if (Expect(TEXT("World 4's map: 小さな作戦"), EChaosImpactBgm::SoloMap, TEXT("BGM_ChiisanaSakusen"), 40.0))
				{
					// (2026-11-24) Come in by road (a road's end is in no world): still that map's world's song.
					PC->OpenSoloWorldMap(5, ChaosImpactSolo::GetRoadIn(5));
					Next(30, 2.0);
				}
				return false;
			case 30:
				if (Expect(TEXT("World 5's map, in by road: 小さな作戦"), EChaosImpactBgm::SoloMap, TEXT("BGM_ChiisanaSakusen"), 40.0))
				{
					PC->OpenSoloWorldMap(3, ChaosImpactSolo::GetRoadIn(3));
					Next(31, 2.0);
				}
				return false;
			case 31:
				if (Expect(TEXT("World 3's map, in by road: ころころワールド"), EChaosImpactBgm::SoloMap, TEXT("BGM_KorokoroWorld"), 40.0))
				{
					PC->OpenSoloLevel(30);
					Next(14, 6.0);
				}
				return false;
			case 14:
				if (Expect(TEXT("The President's corridor: quiet"), EChaosImpactBgm::None, nullptr, 40.0))
				{
					Next(15, 3.0);
				}
				return false;
			case 15:
			{
				AChaosImpactSoloRoom* Room = nullptr;
				for (TActorIterator<AChaosImpactSoloRoom> It(World); It; ++It)
				{
					Room = *It;
				}
				if (!Room || !Own)
				{
					Test->AddError(TEXT("No hall on stage 30"));
					return true;
				}
				Own->TeleportTo(Room->EntryTrigger->GetComponentLocation() + FVector(0.0f, 0.0f, 60.0f), Own->GetActorRotation());
				Room->StartRoom(Own);
				Next(16, 0.5);
				return false;
			}
			case 16:
				if (Expect(TEXT("The President's arrival: 嵐の王のテーマ"), EChaosImpactBgm::PresidentTalk, TEXT("BGM_ArashiNoOu"), 5.0))
				{
					Next(17, 3.0);
				}
				return false;
			case 17:
				// The film and the words skipped: the fight.
				if (Scene && (Scene->GetPart() == AChaosImpactBossScene::EPart::Arrival || Scene->GetPart() == AChaosImpactBossScene::EPart::TalkBefore))
				{
					Test->TestEqual(TEXT("Its talk: still 嵐の王のテーマ"), Music->GetCurrentTrackName(), FString(TEXT("BGM_ArashiNoOu")));
					Scene->RequestSkip();
					NextAt = Now + 1.0;
					return false;
				}
				if (Expect(TEXT("The fight: タクティカルエンカウンター"), EChaosImpactBgm::FinalBoss, nullptr, 20.0))
				{
					Next(18, 4.0);
				}
				return false;
			case 18:
			{
				AChaosImpactPresidentBoss* Boss = nullptr;
				for (TActorIterator<AChaosImpactPresidentBoss> It(World); It; ++It)
				{
					Boss = *It;
				}
				if (Boss && !Boss->IsBeaten())
				{
					Boss->bHarmless = true;
					Boss->TakeDamage(Boss->GetMaxHealth(), FDamageEvent(), nullptr, nullptr);
					NextAt = Now + 1.0;
					if (++Tries > 120)
					{
						Test->AddError(TEXT("The President would not go down"));
						return true;
					}
					return false;
				}
				// Its after-talk skipped through: the ending.
				if (Scene && Scene->GetPart() != AChaosImpactBossScene::EPart::Ending)
				{
					if (Scene->GetPart() == AChaosImpactBossScene::EPart::TalkAfter)
					{
						Test->TestEqual(TEXT("The after-talk keeps the fight's song"), Music->GetCurrent(), EChaosImpactBgm::FinalBoss);
						Scene->RequestSkip();
					}
					NextAt = Now + 1.0;
					return false;
				}
				if (Expect(TEXT("The ending: 暁"), EChaosImpactBgm::Ending, TEXT("BGM_Akatsuki"), 30.0))
				{
					Next(99, 3.0);
				}
				return false;
			}
			default:
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		double StepAt = 0.0;
		int32 Step = 0;
		int32 Tries = 0;
		bool Failed = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactSoloMusicTest, "ChaosImpact.Audio.SoloMusic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactSoloMusicTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FSoloMusicCommand(this));
	return true;
}

#endif
