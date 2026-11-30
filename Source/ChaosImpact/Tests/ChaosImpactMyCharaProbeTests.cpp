#if WITH_DEV_AUTOMATION_TESTS
// キャラクリエイト (2026-11-20): the imported base body seen from the front and the side, its head bone, and a part or two
// (Saved/MyCharaQA/Probe_*.png), with the body's bones logged. Run on /Game/ThirdPerson/Lvl_ThirdPerson?CITraining=1?CITargets=0?CICPUCount=0
#include "Misc/AutomationTest.h"
#include "ChaosImpactMyChara.h"
#include "Animation/AnimSequence.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Animation/SkeletalMeshActor.h"
#include "GameFramework/PlayerController.h"
#include "HighResScreenshot.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"

namespace
{
	class FMyCharaProbeCommand : public IAutomationLatentCommand
	{
	public:
		explicit FMyCharaProbeCommand(FAutomationTestBase* InTest) : Test(InTest) {}
		bool Update() override
		{
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld()) { World = Context.World(); }
			}
			const double Now = FPlatformTime::Seconds();
			if (!World || Now < WaitUntil)
			{
				return false;
			}
			APlayerController* PC = World->GetFirstPlayerController();
			if (!PC)
			{
				return false;
			}
			const FVector Spot(0.0f, 0.0f, 3000.0f);
			if (Step == 0)
			{
				WaitUntil = Now + 2.0;
				Step = 1;
				return false;
			}
			if (Step == 1)
			{
				USkeletalMesh* Body = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/ChaosImpact/MyChara/SK_MyChara.SK_MyChara"));
				Test->TestNotNull(TEXT("The body is there"), Body);
				if (!Body)
				{
					return true;
				}
				ASkeletalMeshActor* Actor = World->SpawnActor<ASkeletalMeshActor>(Spot, FRotator::ZeroRotator);
				Actor->GetSkeletalMeshComponent()->SetSkeletalMeshAsset(Body);
				BodyActor = Actor;
				const FReferenceSkeleton& Ref = Body->GetRefSkeleton();
				UE_LOG(LogTemp, Display, TEXT("MYCHARA body bounds %s, %d bones"), *Body->GetBounds().ToString(), Ref.GetNum());
				for (int32 Bone = 0; Bone < Ref.GetNum(); ++Bone)
				{
					const FName Name = Ref.GetBoneName(Bone);
					const FString S = Name.ToString();
					if (S.Contains(TEXT("Head")) || S.Contains(TEXT("Neck")) || S.Contains(TEXT("Hips")) || S.Contains(TEXT("Reference"))
						|| S.EndsWith(TEXT("Hand")) || S.EndsWith(TEXT("ForeArm")))
					{
						UE_LOG(LogTemp, Display, TEXT("MYCHARA bone %s at %s"), *S,
							*Actor->GetSkeletalMeshComponent()->GetBoneLocation(Name, EBoneSpaces::ComponentSpace).ToCompactString());
					}
				}
				// Every kind of part on (the first of each; the watch on the wrist).
				FChaosImpactMyCharaLook Look;
				Look.Reset();
				for (FChaosImpactMyCharaPiece& Piece : Look.Pieces)
				{
					Piece.Choice = 0;
				}
				Look.Pieces[static_cast<int32>(EChaosImpactMyCharaSlot::Wrist)].Choice = 1;
				FParse::Value(FCommandLine::Get(), TEXT("CIHair="), Look.Pieces[0].Choice);
				UChaosImpactMyCharaParts* Parts = NewObject<UChaosImpactMyCharaParts>(Actor);
				Parts->SetupAttachment(Actor->GetRootComponent());
				Parts->RegisterComponent();
				Parts->Apply(Actor->GetSkeletalMeshComponent(), Look);
				Camera = World->SpawnActor<ACameraActor>(Spot + FVector(600.0f, 0.0f, 120.0f), FRotator::ZeroRotator);
				Camera->GetCameraComponent()->bConstrainAspectRatio = false;
				Camera->GetCameraComponent()->SetFieldOfView(40.0f);
				PC->SetViewTarget(Camera.Get());
				WaitUntil = Now + 1.0;
				Step = 2;
				return false;
			}
			// (Face on, face from the side, the whole body, the left wrist.)
			const FVector Views[][2] = {
				{FVector(0.0f, 90.0f, 184.0f), FVector(0.0f, 0.0f, 184.0f)},
				{FVector(70.0f, 60.0f, 186.0f), FVector(0.0f, 5.0f, 184.0f)},
				{FVector(0.0f, 420.0f, 110.0f), FVector(0.0f, 0.0f, 110.0f)},
				{FVector(66.0f, 50.0f, 170.0f), FVector(66.0f, -6.0f, 156.0f)},
				{FVector(-10.0f, -70.0f, 230.0f), FVector(0.0f, 0.0f, 190.0f)}};
			if (Shot < UE_ARRAY_COUNT(Views))
			{
				USkeletalMeshComponent* Mesh = BodyActor.IsValid() ? BodyActor->GetSkeletalMeshComponent() : nullptr;
				const FVector Middle = Mesh ? Mesh->Bounds.Origin : Spot;
				const FVector From = Spot + Views[Shot][0];
				Camera->SetActorLocationAndRotation(From, (Spot + Views[Shot][1] - From).Rotation());
				if (bShotNext)
				{
					FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MyCharaQA"),
						FString::Printf(TEXT("Probe_%d.png"), Shot)), false, false);
					UE_LOG(LogTemp, Display, TEXT("MYCHARA shot %d, mesh bounds origin %s radius %.0f"), Shot, *Middle.ToCompactString(),
						Mesh ? Mesh->Bounds.SphereRadius : 0.0f);
					bShotNext = false;
					++Shot;
				}
				else
				{
					bShotNext = true;
				}
				WaitUntil = Now + 0.6;
				return false;
			}
			return true;
		}
	private:
		FAutomationTestBase* Test = nullptr;
		int32 Step = 0;
		int32 Shot = 0;
		bool bShotNext = false;
		double WaitUntil = 0.0;
		TWeakObjectPtr<ACameraActor> Camera;
		TWeakObjectPtr<ASkeletalMeshActor> BodyActor;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactMyCharaProbeTest, "ChaosImpact.Tools.MyCharaProbe",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FChaosImpactMyCharaProbeTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FMyCharaProbeCommand(this));
	return true;
}
#endif
