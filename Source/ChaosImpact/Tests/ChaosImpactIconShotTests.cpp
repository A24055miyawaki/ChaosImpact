// コレクション's player icons (2026-11-25): every character filmed on the menus' preview stage, saved whole
// (Saved/IconQA/Full_<n>.png); Scripts/Collection/make_icons.py cuts each face out to Content/ChaosImpact/Icons/Char_<n>.png.
#if WITH_DEV_AUTOMATION_TESTS
#include "ChaosImpactCharacterPreview.h"
#include "ChaosImpactCharacterRoster.h"
#include "Engine/Engine.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TextureResource.h"

namespace
{
	class FIconShots : public IAutomationLatentCommand
	{
	public:
		explicit FIconShots(FAutomationTestBase* InTest) : Test(InTest) {}
		virtual bool Update() override
		{
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld()) { World = Context.World(); break; }
			}
			if (!World)
			{
				return false;
			}
			const double Now = FPlatformTime::Seconds();
			if (!Stage.IsValid())
			{
				FActorSpawnParameters Parameters;
				Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				Stage = World->SpawnActor<AChaosImpactCharacterPreview>(AChaosImpactCharacterPreview::StaticClass(),
					FVector(0.0f, -190000.0f, 40000.0f), FRotator::ZeroRotator, Parameters);
				if (!Stage.IsValid())
				{
					Test->AddError(TEXT("No preview stage"));
					return true;
				}
				Stage->UseAsPortrait();
				if (UTextureRenderTarget2D* Picture = Stage->GetPicture())
				{
					Picture->ResizeTarget(AChaosImpactCharacterPreview::PictureWidth, AChaosImpactCharacterPreview::PictureHeight);
				}
				IFileManager::Get().MakeDirectory(*FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("IconQA")), true);
				Next(Now);
				return false;
			}
			Stage->Animate(1.0f / 30.0f);
			Stage->FilmNow();
			if (Now < ShotAt)
			{
				return false;
			}
			UTextureRenderTarget2D* Picture = Stage->GetPicture();
			FTextureRenderTargetResource* Filmed = Picture ? Picture->GameThread_GetRenderTargetResource() : nullptr;
			TArray<FColor> Pixels;
			if (Filmed && Filmed->ReadPixels(Pixels) && Pixels.Num() == Picture->SizeX * Picture->SizeY)
			{
				for (FColor& Pixel : Pixels)
				{
					Pixel.A = 255;
				}
				TArray64<uint8> Png;
				FImageUtils::PNGCompressImageArray(Picture->SizeX, Picture->SizeY, TArrayView64<const FColor>(Pixels.GetData(), Pixels.Num()), Png);
				FFileHelper::SaveArrayToFile(Png, *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("IconQA"), FString::Printf(TEXT("Full_%d.png"), Character)));
			}
			else
			{
				Test->AddError(FString::Printf(TEXT("Could not read character %d"), Character));
			}
			++Character;
			if (Character >= ChaosImpactRoster::Num())
			{
				Stage->Destroy();
				return true;
			}
			Next(Now);
			return false;
		}
	private:
		void Next(const double Now)
		{
			Stage->ShowLoadout(Character, 0, FLinearColor(0.9f, 0.9f, 1.0f));
			Stage->ShowCustomColours(TArray<uint8>());
			Stage->SetFacing(0.0f, 0.0f);
			// (Textures and the idle pose settle first.)
			ShotAt = Now + 2.5;
		}
		FAutomationTestBase* Test;
		TWeakObjectPtr<AChaosImpactCharacterPreview> Stage;
		int32 Character = 0;
		double ShotAt = 0.0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIconShotsTest, "ChaosImpact.Tools.IconShots",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FIconShotsTest::RunTest(const FString&) { ADD_LATENT_AUTOMATION_COMMAND(FIconShots(this)); return true; }
#endif
