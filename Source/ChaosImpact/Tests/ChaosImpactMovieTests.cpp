// ムービーモード (2026-11-26): a boss stage opened as a movie plays only its scene. Run on the stage with its option, e.g.
//   Lvl_Solo_30_WhiteBallHouse?CISolo=1?CIStage=30?CIMovie=4   (the ending: the President beaten at once, his words, the ending)
//   Lvl_Solo_08_SnowForest?CISolo=1?CIStage=10?CIMovie=2       (シマエナガ after the fight)
// It waits for the scene's words (and the ending, for 4), shooting Saved/MovieQA, and never lets the stage count as cleared.
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "ChaosImpactBossScene.h"
#include "ChaosImpactMovies.h"
#include "EngineUtils.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "UnrealClient.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	class FMovieSceneCommand : public IAutomationLatentCommand
	{
	public:
		explicit FMovieSceneCommand(FAutomationTestBase* InTest) : Test(InTest) {}
		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld()) { World = Context.World(); }
			}
			if (!World || Now < NextAt)
			{
				return false;
			}
			const int32 Movie = ChaosImpactMovies::GetWorldMovie(World);
			if (Movie < 0)
			{
				Test->AddError(TEXT("Not opened as a movie (CIMovie=)"));
				return true;
			}
			AChaosImpactBossScene* Scene = nullptr;
			for (TActorIterator<AChaosImpactBossScene> It(World); It; ++It) { Scene = *It; }
			const bool bAfter = Movie == static_cast<int32>(ChaosImpactMovies::EMovie::SimaeAfter) || Movie == static_cast<int32>(ChaosImpactMovies::EMovie::Ending);
			const AChaosImpactBossScene::EPart Want = bAfter ? AChaosImpactBossScene::EPart::TalkAfter : AChaosImpactBossScene::EPart::TalkBefore;
			if (Now - StartedAt > 90.0)
			{
				Test->AddError(FString::Printf(TEXT("The scene's words never came (part %d)"), Scene ? static_cast<int32>(Scene->GetPart()) : -1));
				return true;
			}
			if (!bTalkSeen)
			{
				if (Scene && Scene->GetPart() == Want)
				{
					bTalkSeen = true;
					FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MovieQA"), FString::Printf(TEXT("Movie%d_Talk.png"), Movie)), true, false);
					NextAt = Now + 1.5;
				}
				return false;
			}
			if (Movie == static_cast<int32>(ChaosImpactMovies::EMovie::Ending))
			{
				// On to the ending: the words skipped.
				if (Scene && Scene->GetPart() != AChaosImpactBossScene::EPart::Ending)
				{
					Scene->RequestSkip();
					NextAt = Now + 1.0;
					return false;
				}
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MovieQA"), TEXT("Movie4_Ending.png")), true, false);
			}
			Test->TestTrue(TEXT("The scene played"), bTalkSeen);
			return true;
		}
	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		bool bTalkSeen = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactMovieSceneTest, "ChaosImpact.Solo.MovieScene",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FChaosImpactMovieSceneTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FMovieSceneCommand(this));
	return true;
}

#endif
