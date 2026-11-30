#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

// (2026-11-22) A song with an intro: run on the solo title (秋声に消ゆ, 18.6 s of intro) for long enough that the intro
// hands over to the loop ("Music: BGM_ShuseiNiKiyu" after "(from its intro)" in the log).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactMusicIntroTest, "ChaosImpact.Audio.MusicIntro",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactMusicIntroTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(24.0f));
	return true;
}

#endif
