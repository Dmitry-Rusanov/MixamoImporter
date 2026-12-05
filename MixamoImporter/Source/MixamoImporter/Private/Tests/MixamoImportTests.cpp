#include "MixamoImport.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimSequence.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "ObjectTools.h"
#include "ToolMenus.h"
#include "Widgets/Docking/SDockTab.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMixamoImportInvalidInput, "MixamoImporter.InvalidInput",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMixamoImportInvalidInput::RunTest(const FString& Parameters)
{
    const auto Result = MixamoImport::ImportCharacter(TEXT("missing.fbx"), TEXT("/Game/Mixamo"));
    TestTrue(TEXT("Missing file fails"), Result.Status == MixamoImport::EStatus::Failed);
    TestFalse(TEXT("Failure explains the cause"), Result.Message.IsEmpty());
    TestTrue(TEXT("Missing file creates no assets"), Result.ObjectPaths.IsEmpty());

    const auto WithoutSkeleton = MixamoImport::ImportAnimation(TEXT("clip.fbx"), TEXT("/Game/Mixamo"), nullptr);
    TestTrue(TEXT("Animation requires a skeleton"), WithoutSkeleton.Status == MixamoImport::EStatus::Failed);
    TestFalse(TEXT("Missing skeleton is diagnosed"), WithoutSkeleton.Message.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMixamoImportFbx, "MixamoImporter.FbxBatch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMixamoImportFbx::RunTest(const FString& Parameters)
{
    using namespace MixamoImport;
    const FString Model = FPlatformMisc::GetEnvironmentVariable(TEXT("MIXAMO_TEST_MODEL"));
    const FString First = FPlatformMisc::GetEnvironmentVariable(TEXT("MIXAMO_TEST_CLIP_A"));
    const FString Second = FPlatformMisc::GetEnvironmentVariable(TEXT("MIXAMO_TEST_CLIP_B"));
    if (Model.IsEmpty() || First.IsEmpty() || Second.IsEmpty())
    {
        AddWarning(TEXT("FBX fixtures unavailable. Set MIXAMO_TEST_MODEL and MIXAMO_TEST_CLIP_A/B to run the integration assertions."));
        return true;
    }

    const FString Destination = TEXT("/Game/MixamoAutomation_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
    const FResult Character = ImportCharacter(Model, Destination);
    if (!TestTrue(*FString::Printf(TEXT("Model imported: %s"), *Character.Message.ToString()), Character.Status == EStatus::Imported)
        || !TestNotNull(TEXT("Skeletal mesh"), Character.Mesh)
        || !TestNotNull(TEXT("Skeleton"), Character.Skeleton))
    {
        return false;
    }
    TestTrue(TEXT("Mesh uses the selected skeleton"), Character.Mesh->GetSkeleton() == Character.Skeleton);

    for (const FString& Clip : {First, Second})
    {
        const FResult Result = ImportAnimation(Clip, Destination, Character.Skeleton);
        TestTrue(*FString::Printf(TEXT("Clip imported: %s"), *Result.Message.ToString()), Result.Status == EStatus::Imported);
        if (TestNotNull(TEXT("Animation sequence"), Result.Animation))
        {
            TestTrue(TEXT("Clip uses exactly the model skeleton"), Result.Animation->GetSkeleton() == Character.Skeleton);
            TestTrue(TEXT("Play length is positive"), Result.Animation->GetPlayLength() > 0);
            TestTrue(TEXT("Bone tracks contain more than one sampled key"),
                Result.Animation->GetDataModel()->GetNumBoneTracks() > 0 && Result.Animation->GetNumberOfSampledKeys() > 1);
            TestEqual(TEXT("Animation import emits only the clip"), Result.ObjectPaths.Num(), 1);
        }
    }

    TestTrue(TEXT("Rerunning character import skips the existing mesh"),
        ImportCharacter(Model, Destination).Status == EStatus::Skipped);
    TestTrue(TEXT("Rerunning clip import skips the existing sequence"),
        ImportAnimation(First, Destination, Character.Skeleton).Status == EStatus::Skipped);
    TestTrue(TEXT("A model cannot be used as an animation without a skeleton"),
        ImportAnimation(Model, Destination, nullptr).Status == EStatus::Failed);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMixamoImportEditorTab, "MixamoImporter.EditorTab",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMixamoImportEditorTab::RunTest(const FString& Parameters)
{
    const FName EntryName(TEXT("MixamoImporter"));
    UToolMenu* ToolsMenu = UToolMenus::Get()->FindMenu(TEXT("LevelEditor.MainMenu.Tools"));
    const FToolMenuSection* Section = ToolsMenu ? ToolsMenu->FindSection(EntryName) : nullptr;
    if (!TestNotNull(TEXT("Importer section in the Level Editor Tools menu"), Section)
        || !TestNotNull(TEXT("Importer menu entry"), Section->FindEntry(EntryName)))
    {
        return false;
    }

    for (const FName TabId : {EntryName, FName(TEXT("MixamoRetarget")), FName(TEXT("MixamoFbxBrowser"))})
    {
        TestNotNull(*FString::Printf(TEXT("Menu entry for %s"), *TabId.ToString()), Section->FindEntry(TabId));
        const TSharedPtr<SDockTab> Tab = FGlobalTabmanager::Get()->TryInvokeTab(TabId);
        if (!TestTrue(*FString::Printf(TEXT("Opens %s"), *TabId.ToString()), Tab.IsValid()))
        {
            return false;
        }
        Tab->RequestCloseTab();
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMixamoImportReload, "MixamoImporter.Reload",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMixamoImportReload::RunTest(const FString& Parameters)
{
    using namespace MixamoImport;
    const FString Destination = FPlatformMisc::GetEnvironmentVariable(TEXT("MIXAMO_TEST_RELOAD"));
    if (Destination.IsEmpty())
    {
        AddInfo(TEXT("Set MIXAMO_TEST_RELOAD to a fixture destination and run this test in a new editor process."));
        return true;
    }

    const FString Model = FPlatformMisc::GetEnvironmentVariable(TEXT("MIXAMO_TEST_MODEL"));
    const FString First = FPlatformMisc::GetEnvironmentVariable(TEXT("MIXAMO_TEST_CLIP_A"));
    const FString Second = FPlatformMisc::GetEnvironmentVariable(TEXT("MIXAMO_TEST_CLIP_B"));
    const auto AssetPath = [&Destination](const FString& File)
    {
        const FString Name = ObjectTools::SanitizeObjectName(FPaths::GetBaseFilename(File));
        return Destination / (Name + TEXT(".") + Name);
    };

    USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *AssetPath(Model));
    if (!TestNotNull(TEXT("Saved skeletal mesh loads from disk"), Mesh)
        || !TestNotNull(TEXT("Saved skeleton loads from disk"), Mesh->GetSkeleton()))
    {
        return false;
    }

    TestTrue(TEXT("Rerunning character import after restart skips the existing asset"),
        ImportCharacter(Model, Destination).Status == EStatus::Skipped);
    for (const FString& Clip : {First, Second})
    {
        const UAnimSequence* Animation = LoadObject<UAnimSequence>(nullptr, *AssetPath(Clip));
        if (TestNotNull(TEXT("Saved animation loads from disk"), Animation))
        {
            TestTrue(TEXT("Reloaded animation still uses the model's skeleton"), Animation->GetSkeleton() == Mesh->GetSkeleton());
            TestTrue(TEXT("Reloaded animation has keys"), Animation->GetNumberOfSampledKeys() > 1);
            TestTrue(TEXT("Rerunning animation import after restart skips the existing asset"),
                ImportAnimation(Clip, Destination, Mesh->GetSkeleton()).Status == EStatus::Skipped);
        }
    }
    return true;
}
#endif
