#if WITH_DEV_AUTOMATION_TESTS
// マイキャラ on a menu's model (2026-11-20): switched to it, away and back (as the character select does), only one face is
// left on it: the parts of the model before are gone with it.
#include "Misc/AutomationTest.h"
#include "ChaosImpactCharacterPreview.h"
#include "ChaosImpactCharacterRoster.h"
#include "ChaosImpactMyChara.h"
#include "ChaosImpactMatchTypes.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"

namespace
{
	int32 CountFaceParts(const AActor* Actor)
	{
		int32 Count = 0;
		TArray<UStaticMeshComponent*> Meshes;
		Actor->GetComponents(Meshes);
		for (const UStaticMeshComponent* Mesh : Meshes)
		{
			if (IsValid(Mesh) && !Mesh->IsBeingDestroyed() && Mesh->GetStaticMesh() && Mesh->GetStaticMesh()->GetName().StartsWith(TEXT("SM_MyChara_")))
			{
				++Count;
			}
		}
		return Count;
	}

	class FMyCharaPreviewCommand : public IAutomationLatentCommand
	{
	public:
		explicit FMyCharaPreviewCommand(FAutomationTestBase* InTest) : Test(InTest) {}
		bool Update() override
		{
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld()) { World = Context.World(); }
			}
			if (!World || !World->GetFirstPlayerController() || !World->GetFirstPlayerController()->GetPawn())
			{
				return false;
			}
			if (!Stage.IsValid())
			{
				Stage = World->SpawnActor<AChaosImpactCharacterPreview>(AChaosImpactCharacterPreview::StaticClass(), FVector(0.0f, -95000.0f, 40000.0f),
					FRotator::ZeroRotator);
			}
			AChaosImpactCharacterPreview* Preview = Stage.Get();
			const int32 Order[] = {ChaosImpactRoster::MyCharaIndex, ChaosImpactRoster::HeroIndex, ChaosImpactRoster::MyCharaIndex,
				ChaosImpactRoster::RoboIndex, ChaosImpactRoster::MyCharaIndex};
			if (Frame % 20 == 0 && Frame / 20 < UE_ARRAY_COUNT(Order))
			{
				Preview->ShowLoadout(Order[Frame / 20], 0, FLinearColor::White);
				Preview->ShowPresetPaint(Order[Frame / 20], INDEX_NONE);
			}
			Preview->Animate(0.033f);
			++Frame;
			if (Frame == 19)
			{
				First = CountFaceParts(Preview);
			}
			if (Frame < UE_ARRAY_COUNT(Order) * 20 + 10)
			{
				return false;
			}
			const int32 Last = CountFaceParts(Preview);
			UE_LOG(LogTemp, Display, TEXT("MYCHARAPREVIEW face parts first %d, after switching %d"), First, Last);
			Test->TestTrue(TEXT("The first マイキャラ has its face"), First >= 3);
			Test->TestEqual(TEXT("After switching away and back, one face only"), Last, First);
			Preview->Destroy();
			return true;
		}
	private:
		FAutomationTestBase* Test = nullptr;
		TWeakObjectPtr<AChaosImpactCharacterPreview> Stage;
		int32 Frame = 0;
		int32 First = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactMyCharaPreviewTest, "ChaosImpact.Tools.MyCharaPreviewSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FChaosImpactMyCharaPreviewTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FMyCharaPreviewCommand(this));
	return true;
}
#endif
