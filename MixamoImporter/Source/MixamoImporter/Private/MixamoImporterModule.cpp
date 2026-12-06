#include "MixamoImport.h"
#include "MixamoFbxPreview.h"
#include "MixamoRetarget.h"

#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetData.h"
#include "DesktopPlatformModule.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Docking/TabManager.h"
#include "IDesktopPlatform.h"
#include "Misc/Paths.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopedSlowTask.h"
#include "Modules/ModuleManager.h"
#include "PropertyCustomizationHelpers.h"
#include "ToolMenus.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "FeedbackContextEditor.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/Package.h"
#include "Widgets/SWindow.h"
#endif

#define LOCTEXT_NAMESPACE "MixamoImporter"

namespace
{
const FName TabName(TEXT("MixamoImporter"));
const FName RetargetTabName(TEXT("MixamoRetarget"));
const FName FbxBrowserTabName(TEXT("MixamoFbxBrowser"));

class SMixamoImporter : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SMixamoImporter) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&)
    {
        ChildSlot
        [
            SNew(SBorder).Padding(16)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SNew(STextBlock).Text(LOCTEXT("Source", "Select a character FBX or an existing skeleton."))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        SNew(SButton).Text(LOCTEXT("PickCharacter", "Choose Character FBX")).OnClicked(this, &SMixamoImporter::PickCharacter)
                    ]
                    + SHorizontalBox::Slot().FillWidth(1).Padding(8, 0).VAlign(VAlign_Center)
                    [
                        SNew(STextBlock)
                        .Text_Lambda([this] { return FText::FromString(FPaths::GetCleanFilename(Character)); })
                        .ToolTipText_Lambda([this] { return FText::FromString(Character); })
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SNew(SObjectPropertyEntryBox).AllowedClass(USkeleton::StaticClass())
                    .ObjectPath_Lambda([this] { return SkeletonPath.ToString(); })
                    .OnObjectChanged_Lambda([this](const FAssetData& Asset)
                    {
                        SkeletonPath = Asset.GetSoftObjectPath();
                        if (Asset.IsValid())
                        {
                            Character.Reset();
                        }
                    })
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        SNew(SButton).Text(LOCTEXT("PickClips", "Choose Animation FBXs")).OnClicked(this, &SMixamoImporter::PickClips)
                    ]
                    + SHorizontalBox::Slot().AutoWidth().Padding(8, 0)
                    [
                        SNew(SButton).Text(LOCTEXT("ClearClips", "Clear List")).OnClicked_Lambda([this]
                        {
                            Clips.Reset();
                            return FReply::Handled();
                        })
                    ]
                    + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                    [
                        SNew(STextBlock)
                        .Text_Lambda([this] { return FText::Format(LOCTEXT("ClipCount", "Files: {0}"), Clips.Num()); })
                        .ToolTipText_Lambda([this] { return FText::FromString(FString::Join(Clips, TEXT("\n"))); })
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
                [
                    SNew(STextBlock).Text(LOCTEXT("DestinationLabel", "Content Browser Folder"))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SAssignNew(Destination, SEditableTextBox).Text(FText::FromString(TEXT("/Game/Mixamo")))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
                [
                    SNew(SButton).Text(LOCTEXT("Import", "Import"))
                    .IsEnabled_Lambda([this]
                    {
                        return !bImporting && (!Character.IsEmpty() || (SkeletonPath.IsValid() && !Clips.IsEmpty()));
                    })
                    .OnClicked_Lambda([this] { return ImportBatch(); })
                ]
                + SVerticalBox::Slot().FillHeight(1)
                [
                    SAssignNew(Report, SMultiLineEditableTextBox)
                    .IsReadOnly(true)
                    .AutoWrapText(true)
                    .HintText(LOCTEXT("Report", "Results for each file appear here."))
                ]
            ]
        ];
    }

private:
    friend class FMixamoResumeBatch;

    bool PickFiles(const FText& Title, bool bMultiple, TArray<FString>& Files) const
    {
        IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
        if (!Desktop)
        {
            Report->SetText(LOCTEXT("PickerUnavailable", "The file picker is unavailable."));
            return false;
        }

        return Desktop->OpenFileDialog(
            FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr), Title.ToString(),
            FPaths::ProjectDir(), FString(), TEXT("FBX (*.fbx)|*.fbx"),
            bMultiple ? EFileDialogFlags::Multiple : EFileDialogFlags::None, Files);
    }

    FReply PickCharacter()
    {
        TArray<FString> Files;
        if (PickFiles(LOCTEXT("CharacterDialog", "Select a Mixamo character FBX"), false, Files) && !Files.IsEmpty())
        {
            Character = MoveTemp(Files[0]);
            SkeletonPath.Reset();
        }
        return FReply::Handled();
    }

    FReply PickClips()
    {
        TArray<FString> Files;
        if (PickFiles(LOCTEXT("ClipsDialog", "Select Mixamo animation FBX files"), true, Files))
        {
            Clips = MoveTemp(Files);
        }
        return FReply::Handled();
    }

    FReply ImportBatch(FFeedbackContext& Feedback = *GWarn)
    {
        TGuardValue<bool> Importing(bImporting, true);
        const FString Target = Destination->GetText().ToString();
        TArray<FString> Lines;
        FScopedSlowTask Progress(Clips.Num() + (Character.IsEmpty() ? 0 : 1),
            LOCTEXT("Progress", "Importing Mixamo files"), true, Feedback);
        Progress.MakeDialog(true);

        TStrongObjectPtr<USkeleton> Skeleton(SkeletonPath.IsValid() ? Cast<USkeleton>(SkeletonPath.TryLoad()) : nullptr);
        if (!Character.IsEmpty())
        {
            Progress.EnterProgressFrame(1, FText::FromString(FPaths::GetCleanFilename(Character)));
            const MixamoImport::FResult Result = MixamoImport::ImportCharacter(Character, Target);
            AppendResult(Lines, Character, Result);
            if (Result.Status == MixamoImport::EStatus::Imported)
            {
                Skeleton.Reset(Result.Skeleton);
                SkeletonPath = FSoftObjectPath(Result.Skeleton);
                Character.Reset();
            }
        }

        if (!Clips.IsEmpty() && !Skeleton.IsValid())
        {
            Lines.Add(LOCTEXT("NoSkeleton", "Animations were skipped. Select an existing skeleton or import a character.").ToString());
        }
        else
        {
            for (const FString& Clip : Clips)
            {
                if (Progress.ShouldCancel())
                {
                    Lines.Add(LOCTEXT("Cancelled", "Import of the remaining files was canceled.").ToString());
                    break;
                }
                Progress.EnterProgressFrame(1, FText::FromString(FPaths::GetCleanFilename(Clip)));
                AppendResult(Lines, Clip, MixamoImport::ImportAnimation(Clip, Target, Skeleton.Get()));
            }
        }

        Report->SetText(FText::FromString(FString::Join(Lines, TEXT("\n\n"))));
        return FReply::Handled();
    }

    static void AppendResult(TArray<FString>& Lines, const FString& File, const MixamoImport::FResult& Result)
    {
        const FText Status = Result.Status == MixamoImport::EStatus::Imported ? LOCTEXT("Imported", "Imported")
            : Result.Status == MixamoImport::EStatus::Skipped ? LOCTEXT("Skipped", "Skipped") : LOCTEXT("Failed", "Failed");
        FString Line = FString::Printf(TEXT("[%s] %s\n%s"),
            *Status.ToString(), *FPaths::GetCleanFilename(File), *Result.Message.ToString());
        for (const FString& Path : Result.ObjectPaths)
        {
            Line += TEXT("\n") + Path;
        }
        Lines.Add(MoveTemp(Line));
    }

    FString Character;
    TArray<FString> Clips;
    FSoftObjectPath SkeletonPath;
    TSharedPtr<SEditableTextBox> Destination;
    TSharedPtr<SMultiLineEditableTextBox> Report;
    bool bImporting = false;
};

#if WITH_DEV_AUTOMATION_TESTS
// The editor slow-task widget contains one button when cancellation is enabled.
static bool ClickSlowTaskCancel(const TSharedRef<SWidget>& Widget)
{
    if (Widget->GetType() == TEXT("SButton") && Widget->IsEnabled())
    {
        StaticCastSharedRef<SButton>(Widget)->SimulateClick();
        return true;
    }
    FChildren* Children = Widget->GetChildren();
    for (int32 Index = 0; Index < Children->Num(); ++Index)
    {
        if (ClickSlowTaskCancel(Children->GetChildAt(Index)))
        {
            return true;
        }
    }
    return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMixamoResumeBatch, "MixamoImporter.ResumeBatch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMixamoResumeBatch::RunTest(const FString& Parameters)
{
    const FString Model = FPlatformMisc::GetEnvironmentVariable(TEXT("MIXAMO_TEST_MODEL"));
    const FString First = FPlatformMisc::GetEnvironmentVariable(TEXT("MIXAMO_TEST_CLIP_A"));
    const FString Second = FPlatformMisc::GetEnvironmentVariable(TEXT("MIXAMO_TEST_CLIP_B"));
    if (Model.IsEmpty() || First.IsEmpty() || Second.IsEmpty())
    {
        AddWarning(TEXT("Set MIXAMO_TEST_MODEL and MIXAMO_TEST_CLIP_A/B to verify batch resume."));
        return true;
    }
    const TSharedRef<SMixamoImporter> Panel = SNew(SMixamoImporter);
    Panel->Destination->SetText(FText::FromString(TEXT("/Game/MixamoResume_") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
    Panel->Character = Model;
    Panel->Clips = {First};
    const bool bClickCancel = FParse::Param(FCommandLine::Get(), TEXT("MixamoTestCancelUI"));
    bool bClicked = false;
    FDelegateHandle SavedHandle;
    if (bClickCancel)
    {
        Panel->Clips.Add(Second);
        const FString FirstPackage = Panel->Destination->GetText().ToString() / FPaths::GetBaseFilename(First);
        SavedHandle = UPackage::PackageSavedWithContextEvent.AddLambda([&bClicked, FirstPackage](const FString&, UPackage* Package, FObjectPostSaveContext)
        {
            if (Package && Package->GetName() == FirstPackage)
            {
                const auto Window = FSlateApplication::Get().GetActiveModalWindow();
                if (Window && Window->GetContent()->GetType() == TEXT("SSlowTaskWidget"))
                {
                    bClicked = ClickSlowTaskCancel(Window->GetContent());
                }
            }
        });
    }
    // Automation replaces GWarn with a log filter. Use editor feedback for the window test.
    FFeedbackContextEditor EditorFeedback;
    FFeedbackContext& Feedback = bClickCancel ? static_cast<FFeedbackContext&>(EditorFeedback) : *GWarn;
    Panel->ImportBatch(Feedback);
    if (bClickCancel)
    {
        UPackage::PackageSavedWithContextEvent.Remove(SavedHandle);
        TestTrue(TEXT("Clicked the editor progress Cancel button"), bClicked);
        TestTrue(TEXT("Panel reported cancellation before the second clip"), Panel->Report->GetText().ToString().Contains(LOCTEXT("Cancelled", "Import of the remaining files was canceled.").ToString()));
    }
    if (!TestTrue(TEXT("Imported character becomes the selected skeleton"), Panel->SkeletonPath.IsValid() && Panel->Character.IsEmpty()))
    {
        return false;
    }
    Panel->Clips.AddUnique(Second);
    Panel->ImportBatch(Feedback);
    const FString Report = Panel->Report->GetText().ToString();
    TestTrue(TEXT("Existing clip skipped"), Report.Contains(TEXT("[Skipped] ") + FPaths::GetCleanFilename(First)));
    TestTrue(TEXT("Remaining clip saved"), Report.Contains(TEXT("[Imported] ") + FPaths::GetCleanFilename(Second)));
    return true;
}
#endif

class FMixamoImporterModule : public IModuleInterface
{
public:
    void StartupModule() override
    {
        FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabName, FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&)
        {
            return SNew(SDockTab).TabRole(NomadTab)[SNew(SMixamoImporter)];
        }))
        .SetDisplayName(LOCTEXT("TabName", "Mixamo Importer"))
        .SetMenuType(ETabSpawnerMenuType::Hidden);

        FGlobalTabmanager::Get()->RegisterNomadTabSpawner(RetargetTabName, FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&)
        {
            return SNew(SDockTab).TabRole(NomadTab)[MixamoRetarget::MakeEditorPanel()];
        }))
        .SetDisplayName(LOCTEXT("RetargetTabName", "Mixamo Retarget"))
        .SetMenuType(ETabSpawnerMenuType::Hidden);

        FGlobalTabmanager::Get()->RegisterNomadTabSpawner(FbxBrowserTabName, FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&)
        {
            return SNew(SDockTab).TabRole(NomadTab)[MixamoFbxBrowser::MakeEditorPanel()];
        }))
        .SetDisplayName(LOCTEXT("FbxBrowserTabName", "FBX Browser"))
        .SetMenuType(ETabSpawnerMenuType::Hidden);

        UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FMixamoImporterModule::RegisterMenus));
    }

    void ShutdownModule() override
    {
        UToolMenus::UnRegisterStartupCallback(this);
        UToolMenus::UnregisterOwner(this);
        FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabName);
        FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(RetargetTabName);
        FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(FbxBrowserTabName);
    }

private:
    void RegisterMenus()
    {
        FToolMenuOwnerScoped Owner(this);
        FToolMenuSection& Section = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu.Tools"))
            ->FindOrAddSection(TEXT("MixamoImporter"));
        Section.AddMenuEntry(TabName, LOCTEXT("MenuEntry", "Mixamo Importer"),
                LOCTEXT("MenuTooltip", "Batch import Mixamo characters and animations"), FSlateIcon(),
                FUIAction(FExecuteAction::CreateLambda([] { FGlobalTabmanager::Get()->TryInvokeTab(TabName); })));
        Section.AddMenuEntry(RetargetTabName, LOCTEXT("RetargetMenuEntry", "Mixamo Retarget"),
            LOCTEXT("RetargetMenuTooltip", "Batch retarget Mixamo animations to an Unreal mannequin"), FSlateIcon(),
            FUIAction(FExecuteAction::CreateLambda([] { FGlobalTabmanager::Get()->TryInvokeTab(RetargetTabName); })));
        Section.AddMenuEntry(FbxBrowserTabName, LOCTEXT("FbxBrowserMenuEntry", "FBX Browser"),
            LOCTEXT("FbxBrowserMenuTooltip", "Browse local FBX files and preview skeletons and animations"), FSlateIcon(),
            FUIAction(FExecuteAction::CreateLambda([] { FGlobalTabmanager::Get()->TryInvokeTab(FbxBrowserTabName); })));
    }
};
}

IMPLEMENT_MODULE(FMixamoImporterModule, MixamoImporter)

#undef LOCTEXT_NAMESPACE
