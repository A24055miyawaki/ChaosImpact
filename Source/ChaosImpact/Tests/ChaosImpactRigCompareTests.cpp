#if WITH_DEV_AUTOMATION_TESTS
// Rig comparison (2026-11-20): the reference pose of the leg and arm joints of SK_MyChara and SK_Hero (component space, and each
// joint's own axes), logged as RIGQA lines, to tell their skeletons apart.
#include "Misc/AutomationTest.h"
#include "Engine/SkeletalMesh.h"
#include "ReferenceSkeleton.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactRigCompareTest, "ChaosImpact.Tools.RigCompare",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FChaosImpactRigCompareTest::RunTest(const FString& Parameters)
{
	const TCHAR* Meshes[] = {TEXT("/Game/ChaosImpact/MyChara/SK_MyChara.SK_MyChara"), TEXT("/Game/ChaosImpact/Hero/SK_Hero.SK_Hero")};
	const TCHAR* Joints[] = {TEXT("Character1_Hips"), TEXT("Character1_LeftUpLeg"), TEXT("Character1_LeftLeg"), TEXT("Character1_LeftFoot"),
		TEXT("Character1_LeftToeBase"), TEXT("Character1_LeftArm"), TEXT("Character1_LeftForeArm"), TEXT("Character1_LeftHand"), TEXT("Character1_Head")};
	for (const TCHAR* Path : Meshes)
	{
		const USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, Path);
		if (!Mesh)
		{
			UE_LOG(LogTemp, Display, TEXT("RIGQA %s missing"), Path);
			continue;
		}
		const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
		TArray<FTransform> Space;
		Space.SetNum(Ref.GetNum());
		for (int32 Bone = 0; Bone < Ref.GetNum(); ++Bone)
		{
			const int32 Parent = Ref.GetParentIndex(Bone);
			Space[Bone] = Parent == INDEX_NONE ? Ref.GetRefBonePose()[Bone] : Ref.GetRefBonePose()[Bone] * Space[Parent];
		}
		UE_LOG(LogTemp, Display, TEXT("RIGQA %s bones %d"), Path, Ref.GetNum());
		for (const TCHAR* Joint : Joints)
		{
			const int32 Bone = Ref.FindBoneIndex(Joint);
			if (Bone == INDEX_NONE)
			{
				UE_LOG(LogTemp, Display, TEXT("RIGQA   %s none"), Joint);
				continue;
			}
			const FTransform& T = Space[Bone];
			UE_LOG(LogTemp, Display, TEXT("RIGQA   %-24s at %s  X %s  Y %s  scale %s  parent %s"), Joint, *T.GetLocation().ToString(),
				*T.GetUnitAxis(EAxis::X).ToString(), *T.GetUnitAxis(EAxis::Y).ToString(), *T.GetScale3D().ToString(),
				*Ref.GetBoneName(Ref.GetParentIndex(Bone)).ToString());
		}
	}
	return true;
}
#endif
