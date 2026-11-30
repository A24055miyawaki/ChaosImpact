#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSoloStages.h"
#include "ChaosImpactWorldMap.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/**
	 * The six world maps (2026-11-22), each with everything on it cleared (no fog): the whole map from above, then each node
	 * in turn from the walking camera. Pictures to Saved/WorldMapQA/W<world>_*.png. -CIMapOnly=<n> for one map.
	 */
	class FWorldMapsLookCommand : public IAutomationLatentCommand
	{
	public:
		explicit FWorldMapsLookCommand(FAutomationTestBase* InTest) : Test(InTest)
		{
			FParse::Value(FCommandLine::Get(), TEXT("CIMapOnly="), Only);
			World = Only > 0 ? Only : 1;
		}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			UWorld* Game = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld())
				{
					Game = Context.World();
				}
			}
			if (Now - StartedAt > 900.0)
			{
				Test->AddError(FString::Printf(TEXT("Stuck at world %d step %d."), World, Step));
				return true;
			}
			if (!Game || Now < NextAt)
			{
				return false;
			}
			AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(Game->GetFirstPlayerController());
			AChaosImpactWorldMap* Map = AChaosImpactWorldMap::Find(Game);
			const auto Shot = [this](const FString& Name)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WorldMapQA"),
					FString::Printf(TEXT("W%d_%s.png"), World, *Name)), true, false);
			};
			if (Step == 0)
			{
				if (!PC)
				{
					return false;
				}
				UChaosImpactSoloProgress* Progress = UChaosImpactSoloProgress::Load();
				Progress->ResetAll();
				for (const FChaosImpactSoloStageInfo& Info : ChaosImpactSolo::GetStages())
				{
					Progress->MarkCleared(Info.Number);
					Progress->Shown.Add(Info.Number);
				}
				Progress->Save();
				int32 First = 0;
				for (const FChaosImpactSoloStageInfo& Info : ChaosImpactSolo::GetStages())
				{
					if (Info.Map == World && Info.Kind != EChaosImpactSoloStageKind::Gate)
					{
						First = Info.Number;
						break;
					}
				}
				PC->OpenSoloWorldMap(World, First);
				Step = 1;
				NextAt = Now + 4.0;
				return false;
			}
			if (!Map || Map->MapIndex != World || Map->IsRevealing())
			{
				return false;
			}
			if (Step == 1)
			{
				Nodes = Map->GetNodeIds();
				Map->SetOverview(true);
				Step = 2;
				NextAt = Now + 2.2;
				return false;
			}
			if (Step == 2)
			{
				Shot(TEXT("0_Whole"));
				Map->SetOverview(false);
				Step = 3;
				Index = 0;
				NextAt = Now + 1.8;
				return false;
			}
			if (Index < Nodes.Num())
			{
				if (Step == 3)
				{
					Map->WarpToNode(Nodes[Index]);
					Step = 4;
					NextAt = Now + 2.4;
					return false;
				}
				Shot(FString::Printf(TEXT("%d_%s"), Index + 1, *ChaosImpactSolo::GetLabel(Nodes[Index])));
				++Index;
				Step = 3;
				NextAt = Now + 0.5;
				return false;
			}
			if (Only > 0 || World >= ChaosImpactSolo::WorldCount)
			{
				return true;
			}
			++World;
			Step = 0;
			NextAt = Now + 0.5;
			return false;
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Only = 0;
		int32 World = 1;
		int32 Step = 0;
		int32 Index = 0;
		TArray<int32> Nodes;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactWorldMapsLookTest, "ChaosImpact.Solo.WorldMapsLook",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactWorldMapsLookTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FWorldMapsLookCommand(this));
	return true;
}

#endif
