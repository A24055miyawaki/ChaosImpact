#if WITH_DEV_AUTOMATION_TESTS
#include "ChaosImpactCharacter.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactRoyaleField.h"
#include "ChaosImpactSuddenDeathZone.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/**
	 * (2026-11-23) バトルロイヤル online (合言葉マッチ: a listen host and a guest, each running this test): the field round the
	 * stage, its area and 5 HP reach the guest; the host brings the area in, and the guest sees its own player lose health
	 * to it (judged by the host). Host: a stage level with ?listen and -CIAutoVersus=0:2:20:royale; guest: 127.0.0.1:<port>.
	 * Pictures to Saved/RoyaleQA/OnlineField_*.png.
	 */
	class FOnlineRoyaleFieldCommand : public IAutomationLatentCommand
	{
	public:
		explicit FOnlineRoyaleFieldCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - StartedAt > 200.0)
			{
				Test->AddError(FString::Printf(TEXT("Online royale field: stuck at step %d"), Step));
				return true;
			}
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld())
				{
					World = Context.World();
					break;
				}
			}
			auto* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
			if (!Match || Now < NextAt || !World->GetGameInstance())
			{
				return false;
			}
			const bool bHost = World->GetNetMode() == NM_ListenServer;
			auto* PC = Cast<AChaosImpactPlayerController>(World->GetGameInstance()->GetFirstLocalPlayerController());
			AChaosImpactCharacter* Mine = PC ? Cast<AChaosImpactCharacter>(PC->GetPawn()) : nullptr;
			const AChaosImpactRoyaleField* Field = AChaosImpactRoyaleField::Get(World);
			AChaosImpactSuddenDeathZone* Zone = nullptr;
			for (TActorIterator<AChaosImpactSuddenDeathZone> It(World); It; ++It)
			{
				Zone = It->IsRoyale() ? *It : Zone;
			}
			const TCHAR* Side = bHost ? TEXT("Host") : TEXT("Guest");
			switch (Step)
			{
			case 0:
				if (!Match->IsBattleRoyale() || Match->Phase != EChaosImpactOnlinePhase::Match || !Field || !Field->IsStageOpened() || !Zone || !Mine
					|| Match->Royale.Entries.Num() < 4)
				{
					return false;
				}
				Test->TestEqual(FString::Printf(TEXT("%s: the field stands round the room's stage"), Side), Field->GetStageIndex(), Match->Rules.StageIndex);
				Test->TestEqual(FString::Printf(TEXT("%s: the field's size"), Side), Match->StageHalfExtent, Field->GetHalfExtent());
				Test->TestEqual(FString::Printf(TEXT("%s: 5 HP"), Side), Mine->GetMaxHealth(), ChaosImpactMatch::RoyaleHealth);
				Test->TestEqual(FString::Printf(TEXT("%s: full"), Side), Mine->GetHealth(), ChaosImpactMatch::RoyaleHealth);
				Test->TestFalse(FString::Printf(TEXT("%s: on the field"), Side), Field->IsOutside(Mine->GetActorLocation()));
				{
					const float FromMiddle = static_cast<float>(FVector::Dist2D(Mine->GetActorLocation(), Field->GetActorLocation()));
					Test->TestTrue(FString::Printf(TEXT("%s: starts out at the field's edge (%.0f from the middle)"), Side, FromMiddle),
						FMath::Abs(FromMiddle - (Field->GetHalfExtent() - 950.0f)) < 700.0f);
				}
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("RoyaleQA"),
					FString::Printf(TEXT("OnlineField_%s_0_Start.png"), Side)), true, false);
				if (bHost)
				{
					// Everyone still; the area brought well in (everyone at the edge is outside it).
					for (const FChaosImpactRoyaleEntry& Entry : Match->Royale.Entries)
					{
						if (AChaosImpactCharacter* Pawn = Entry.Member ? Cast<AChaosImpactCharacter>(Entry.Member->GetPawn()) : nullptr)
						{
							Pawn->SetTrainingMenuFrozen(true);
						}
					}
					Zone->BeginRoyale(Field->GetHalfExtent(), Match->GetServerWorldTimeSeconds() - 270.0);
					// (A known last circle, to see the guest gets it: well away from everyone at the edge.)
					Zone->SetRoyaleFinal(FVector2D(1234.0f, -987.0f));
				}
				Step = 1;
				NextAt = Now + 4.5;
				return false;
			case 1:
				Test->TestTrue(FString::Printf(TEXT("%s: the area has come in (radius %.0f)"), Side, Zone ? Zone->GetRadius() : -1.0f),
					Zone && Zone->GetRadius() < 2500.0f);
				Test->TestTrue(FString::Printf(TEXT("%s: the last circle's place reaches everyone"), Side),
					Zone && Zone->GetRoyaleFinal().Equals(FVector2D(1234.0f, -987.0f), 1.0f));
				Test->TestTrue(FString::Printf(TEXT("%s: outside it"), Side), Zone && Mine && !Zone->IsInside(Mine->GetActorLocation()));
				Test->TestTrue(FString::Printf(TEXT("%s: health lost to it (%.0f)"), Side, Mine ? Mine->GetHealth() : -1.0f),
					Mine && Mine->GetHealth() <= ChaosImpactMatch::RoyaleHealth - 1.0f);
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("RoyaleQA"),
					FString::Printf(TEXT("OnlineField_%s_1_Outside.png"), Side)), true, false);
				Step = 2;
				// (The host stays a while so the guest finishes first.)
				NextAt = Now + (bHost ? 8.0 : 1.0);
				return false;
			default:
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Step = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactOnlineRoyaleFieldTest, "ChaosImpact.Online.RoyaleField",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactOnlineRoyaleFieldTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FOnlineRoyaleFieldCommand(this));
	return true;
}

#endif
