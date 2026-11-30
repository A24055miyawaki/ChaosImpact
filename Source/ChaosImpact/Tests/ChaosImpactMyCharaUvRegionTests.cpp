#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
// マイキャラ (2026-11-20): where the body's texture lies on it, upper and lower: each triangle of SK_MyChara rasterised into
// its UVs, red where it is on the upper body (the head: hair), green on the lower (the feet: shoes). The hair and the shoes
// share one black in the texture; Scripts/Characters/CustomColour/mychara_masks.py splits them with this picture.
// Writes Saved/MyChara/uv_regions.png (1024 x 1024).
#include "Misc/AutomationTest.h"
#include "Engine/SkeletalMesh.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactMyCharaUvRegionTest, "ChaosImpact.Tools.MyCharaUvRegions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FChaosImpactMyCharaUvRegionTest::RunTest(const FString& Parameters)
{
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/ChaosImpact/MyChara/SK_MyChara.SK_MyChara"));
	FSkeletalMeshModel* Model = Mesh ? Mesh->GetImportedModel() : nullptr;
	if (!Model || Model->LODModels.Num() == 0)
	{
		AddError(TEXT("No imported model"));
		return false;
	}
	const FSkeletalMeshLODModel& Lod = Model->LODModels[0];
	TArray<FSoftSkinVertex> Vertices;
	Lod.GetVertices(Vertices);
	float Top = -1.0e9f, Bottom = 1.0e9f;
	for (const FSoftSkinVertex& Vertex : Vertices)
	{
		Top = FMath::Max(Top, Vertex.Position.Z);
		Bottom = FMath::Min(Bottom, Vertex.Position.Z);
	}
	const float Middle = (Top + Bottom) * 0.5f;
	constexpr int32 Size = 1024;
	TArray<FColor> Pixels;
	Pixels.Init(FColor::Black, Size * Size);
	int32 Triangles = 0;
	for (int32 Index = 0; Index + 2 < Lod.IndexBuffer.Num(); Index += 3)
	{
		const FSoftSkinVertex* Corner[3];
		float Height = 0.0f;
		for (int32 C = 0; C < 3; ++C)
		{
			Corner[C] = &Vertices[Lod.IndexBuffer[Index + C]];
			Height += Corner[C]->Position.Z / 3.0f;
		}
		const FColor Paint = Height > Middle ? FColor(255, 0, 0) : FColor(0, 255, 0);
		FVector2f P[3];
		for (int32 C = 0; C < 3; ++C)
		{
			const FVector2f UV = Corner[C]->UVs[0];
			P[C] = FVector2f(FMath::Frac(UV.X) * Size, FMath::Frac(UV.Y) * Size);
		}
		const int32 X0 = FMath::Clamp(FMath::FloorToInt(FMath::Min3(P[0].X, P[1].X, P[2].X)) - 1, 0, Size - 1);
		const int32 X1 = FMath::Clamp(FMath::CeilToInt(FMath::Max3(P[0].X, P[1].X, P[2].X)) + 1, 0, Size - 1);
		const int32 Y0 = FMath::Clamp(FMath::FloorToInt(FMath::Min3(P[0].Y, P[1].Y, P[2].Y)) - 1, 0, Size - 1);
		const int32 Y1 = FMath::Clamp(FMath::CeilToInt(FMath::Max3(P[0].Y, P[1].Y, P[2].Y)) + 1, 0, Size - 1);
		const float Area = (P[1].X - P[0].X) * (P[2].Y - P[0].Y) - (P[2].X - P[0].X) * (P[1].Y - P[0].Y);
		if (FMath::Abs(Area) < 1.0e-6f)
		{
			continue;
		}
		++Triangles;
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			for (int32 X = X0; X <= X1; ++X)
			{
				// (A pixel's own box: touched at all counts, so the edges are covered.)
				const FVector2f Q(X + 0.5f, Y + 0.5f);
				const float W0 = ((P[1].X - Q.X) * (P[2].Y - Q.Y) - (P[2].X - Q.X) * (P[1].Y - Q.Y)) / Area;
				const float W1 = ((P[2].X - Q.X) * (P[0].Y - Q.Y) - (P[0].X - Q.X) * (P[2].Y - Q.Y)) / Area;
				const float W2 = 1.0f - W0 - W1;
				if (W0 >= -0.02f && W1 >= -0.02f && W2 >= -0.02f)
				{
					Pixels[Y * Size + X] = Paint;
				}
			}
		}
	}
	TArray64<uint8> Png;
	FImageUtils::PNGCompressImageArray(Size, Size, TArrayView64<const FColor>(Pixels.GetData(), Pixels.Num()), Png);
	const FString Out = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MyChara"), TEXT("uv_regions.png"));
	FFileHelper::SaveArrayToFile(Png, *Out);
	UE_LOG(LogTemp, Display, TEXT("MYCHARAUV %d triangles, z %.1f..%.1f, wrote %s"), Triangles, Bottom, Top, *Out);
	TestTrue(TEXT("Triangles drawn"), Triangles > 100);
	return true;
}
#endif
