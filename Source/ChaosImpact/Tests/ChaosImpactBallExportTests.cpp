#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "ChaosImpactBall.h"
#include "ChaosImpactBallTypes.h"
#include "ChaosImpactRecords.h"
#include "AssetExportTask.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "Materials/Material.h"
#include "Engine/World.h"
#include "Exporters/Exporter.h"
#include "Exporters/FbxExportOption.h"
#include "Exporters/LevelExporterFBX.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "NiagaraComponent.h"
#include "ProceduralMeshComponent.h"
#include "ProceduralMeshConversion.h"

/**
 * (2026-11-26, the user: every ball as FBX with its materials, to take into another game as it looks; 合体ボール not.)
 * Run in the editor (not -game): each ball of the 図鑑 built as it lies, its drawn-in-code parts made meshes, written to
 * Export/Balls/<name>/<name>.fbx with its materials baked into PNG textures beside it (base colour, emissive, normal,
 * roughness... as each material uses). Particles and motion are not in an FBX.
 *   UnrealEditor.exe ChaosImpact.uproject -ExecCmds="Automation RunTests ChaosImpact.Export.Balls; Quit" -unattended
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactBallExportTest, "ChaosImpact.Export.Balls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactBallExportTest::RunTest(const FString&)
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World)
	{
		AddError(TEXT("No editor world"));
		return false;
	}
	const FString Root = FPaths::Combine(FPaths::ProjectDir(), TEXT("Export"), TEXT("Balls"));
	UFbxExportOption* Options = NewObject<UFbxExportOption>();
	Options->bASCII = false;
	Options->Collision = false;
	Options->LevelOfDetail = false;
	Options->VertexColor = true;
	Options->BakeMaterialInputs = EFbxMaterialBakeMode::UseMeshData;
	Options->DefaultMaterialBakeSize.Size = FIntPoint(1024, 1024);
	Options->DefaultMaterialBakeSize.bAutoDetect = false;

	// (The folder is this export's own: written afresh each time.)
	IFileManager::Get().DeleteDirectory(*Root, false, true);
	int32 Written = 0;
	for (const EChaosImpactBallType Type : ChaosImpactRecords::GetDexBalls())
	{
		const FString Name = ChaosImpactBallTypes::GetInternalName(Type);
		FActorSpawnParameters Parameters;
		Parameters.ObjectFlags |= RF_Transient;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AChaosImpactBall* Ball = World->SpawnActor<AChaosImpactBall>(AChaosImpactBall::StaticClass(), FTransform::Identity, Parameters);
		if (!Ball)
		{
			AddError(FString::Printf(TEXT("%s: no ball"), *Name));
			continue;
		}
		Ball->BuildLookForExport(Type);

		// Parts drawn in code (an ice gem, a cage...) made meshes the FBX writer knows, in their places, with their materials.
		TInlineComponentArray<UProceduralMeshComponent*> Drawn(Ball);
		for (UProceduralMeshComponent* Part : Drawn)
		{
			if (!Part->IsVisible() || Part->GetNumSections() == 0)
			{
				continue;
			}
			FMeshDescription Description = BuildMeshDescription(Part);
			UStaticMesh* Mesh = NewObject<UStaticMesh>(GetTransientPackage(), NAME_None, RF_Transient);
			for (int32 Section = 0; Section < Part->GetNumSections(); ++Section)
			{
				Mesh->GetStaticMaterials().Add(FStaticMaterial(Part->GetMaterial(Section)));
			}
			UStaticMesh::FBuildMeshDescriptionsParams Build;
			Build.bBuildSimpleCollision = false;
			Mesh->BuildFromMeshDescriptions({&Description}, Build);
			UStaticMeshComponent* Solid = NewObject<UStaticMeshComponent>(Ball, *(Part->GetName() + TEXT("_Mesh")));
			Solid->SetStaticMesh(Mesh);
			for (int32 Section = 0; Section < Part->GetNumSections(); ++Section)
			{
				Solid->SetMaterial(Section, Part->GetMaterial(Section));
			}
			Solid->SetupAttachment(Part->GetAttachParent());
			Solid->SetUsingAbsoluteLocation(Part->IsUsingAbsoluteLocation());
			Solid->SetUsingAbsoluteRotation(Part->IsUsingAbsoluteRotation());
			Solid->SetUsingAbsoluteScale(Part->IsUsingAbsoluteScale());
			Solid->SetRelativeTransform(Part->GetRelativeTransform());
			Solid->RegisterComponent();
			Part->DestroyComponent();
		}
		// (Particles cannot go into an FBX: away, so nothing tries.)
		TInlineComponentArray<UNiagaraComponent*> Effects(Ball);
		for (UNiagaraComponent* Effect : Effects)
		{
			Effect->DestroyComponent();
		}

		// What it is made of (the log: BALLPART name mesh material blend shading).
		TInlineComponentArray<UStaticMeshComponent*> Parts(Ball);
		for (UStaticMeshComponent* Part : Parts)
		{
			for (int32 Slot = 0; Slot < Part->GetNumMaterials(); ++Slot)
			{
				const UMaterialInterface* Look = Part->GetMaterial(Slot);
				const UMaterial* Base = Look ? Look->GetMaterial() : nullptr;
				UE_LOG(LogTemp, Display, TEXT("BALLPART %s %s %s %s blend=%d unlit=%d visible=%d scale=%s"), *Name, *Part->GetName(),
					Part->GetStaticMesh() ? *Part->GetStaticMesh()->GetName() : TEXT("-"), Base ? *Base->GetName() : TEXT("-"),
					Look ? static_cast<int32>(Look->GetBlendMode()) : -1, Base ? (Base->GetShadingModels().HasShadingModel(MSM_Unlit) ? 1 : 0) : -1,
					Part->IsVisible() ? 1 : 0, *Part->GetComponentScale().ToString());
			}
		}
		// Two files: the ball itself (all that is solid: it looks right anywhere as it is), and its glow (the shells, rings and
		// arcs drawn added onto what is behind them, which an FBX cannot say: to be set additive where it is used).
		// (The writer leaves out what is hidden in game: each file's other parts, and what was hidden anyway.)
		const auto IsGlow = [](const UStaticMeshComponent* Part)
		{
			for (int32 Slot = 0; Slot < Part->GetNumMaterials(); ++Slot)
			{
				if (const UMaterialInterface* Look = Part->GetMaterial(Slot); Look && Look->GetBlendMode() == BLEND_Additive)
				{
					return true;
				}
			}
			return false;
		};
		TMap<UStaticMeshComponent*, bool> Shown;
		bool bAnyGlow = false;
		for (UStaticMeshComponent* Part : Parts)
		{
			Shown.Add(Part, Part->IsVisible() && !Part->bHiddenInGame);
			bAnyGlow |= Shown[Part] && IsGlow(Part);
		}
		const FString Folder = FPaths::Combine(Root, Name);
		IFileManager::Get().MakeDirectory(*Folder, true);
		const auto Write = [&](const bool bGlow, const FString& File)
		{
			for (UStaticMeshComponent* Part : Parts)
			{
				Part->SetHiddenInGame(!Shown[Part] || IsGlow(Part) != bGlow);
			}
			GEditor->SelectNone(false, true, false);
			GEditor->SelectActor(Ball, true, false, true);
			UAssetExportTask* Task = NewObject<UAssetExportTask>();
			Task->Object = World;
			Task->Exporter = NewObject<ULevelExporterFBX>();
			Task->Filename = FPaths::Combine(Folder, File);
			Task->bSelected = true;
			Task->bReplaceIdentical = true;
			Task->bPrompt = false;
			Task->bAutomated = true;
			Task->Options = Options;
			const bool bDone = UExporter::RunAssetExportTask(Task) && IFileManager::Get().FileExists(*Task->Filename);
			TestTrue(FString::Printf(TEXT("%s written"), *File), bDone);
			UE_LOG(LogTemp, Display, TEXT("BALLFBX %s %s"), *File, bDone ? TEXT("ok") : TEXT("FAILED"));
			return bDone;
		};
		Written += Write(false, Name + TEXT(".fbx")) ? 1 : 0;
		if (bAnyGlow)
		{
			Write(true, Name + TEXT("_Glow.fbx"));
		}
		GEditor->SelectNone(false, true, false);
		World->DestroyActor(Ball);
	}
	UE_LOG(LogTemp, Display, TEXT("BALLFBX written %d"), Written);
	return true;
}

#endif
