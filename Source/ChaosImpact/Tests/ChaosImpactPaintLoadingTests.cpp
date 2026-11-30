#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactCharacterPreview.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactVersusCard.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/** QA: the VS card with one fighter's ペイント still coming (its loading mark), then arrived. Saved/PaintQA. */
	class FPaintLoadingCardCommand : public IAutomationLatentCommand
	{
	public:
		explicit FPaintLoadingCardCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				World = Context.World() && Context.World()->IsGameWorld() ? Context.World() : World;
			}
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			if (!PC || !PC->GetPawn() || Now < NextAt || Now - StartedAt < 5.0)
			{
				return false;
			}
			const auto Shot = [](const FString& Name)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PaintQA"), Name), true, false);
			};
			switch (Stage++)
			{
			case 0:
			{
				FChaosImpactVersusCardInfo Info;
				Info.Footer = TEXT("ステージ1 ・ 個人戦 ・ 3分");
				FActorSpawnParameters Parameters;
				Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				for (int32 Index = 0; Index < 2; ++Index)
				{
					FChaosImpactVersusEntrant& Entrant = Info.Entrants.AddDefaulted_GetRef();
					Entrant.Label = Index == 0 ? TEXT("P1") : TEXT("P2");
					Entrant.Name = Index == 0 ? TEXT("スマイリー") : TEXT("シマエナガ");
					Entrant.Color = Index == 0 ? FLinearColor(0.1f, 0.78f, 1.0f) : FLinearColor(1.0f, 0.24f, 0.33f);
					if (AChaosImpactCharacterPreview* Preview = World->SpawnActor<AChaosImpactCharacterPreview>(AChaosImpactCharacterPreview::StaticClass(),
						FVector(Index * 1600.0f, -84000.0f, 40000.0f), FRotator::ZeroRotator, Parameters))
					{
						Preview->ShowLoadout(Index, 0, Entrant.Color);
						Entrant.Picture = Preview->GetPicture();
						Previews.Add(Preview);
					}
				}
				Loading = MakeShared<bool>(true);
				Info.Entrants[1].PaintLoading = Loading;
				Card = SNew(SChaosImpactVersusCard).Info(Info);
				GEngine->GameViewport->AddViewportWidgetContent(Card.ToSharedRef(), 10000);
				NextAt = Now + 2.0;
				return false;
			}
			case 1:
				Shot(TEXT("loading_1_card.png"));
				NextAt = Now + 0.6;
				return false;
			case 2:
				*Loading = false;
				NextAt = Now + 0.5;
				return false;
			case 3:
				Shot(TEXT("loading_2_arrived.png"));
				NextAt = Now + 0.6;
				return false;
			default:
				GEngine->GameViewport->RemoveViewportWidgetContent(Card.ToSharedRef());
				for (AChaosImpactCharacterPreview* Preview : Previews)
				{
					if (IsValid(Preview))
					{
						Preview->Destroy();
					}
				}
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Stage = 0;
		TSharedPtr<bool> Loading;
		TSharedPtr<SWidget> Card;
		TArray<AChaosImpactCharacterPreview*> Previews;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactPaintLoadingCardTest, "ChaosImpact.PaintQA.LoadingCard",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactPaintLoadingCardTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPaintLoadingCardCommand(this));
	return true;
}

#endif
