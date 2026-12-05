#include "MixamoRetarget.h"
#include "Retargeter/IKRetargeter.h"

#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetData.h"
#include "ContentBrowserModule.h"
#include "Engine/SkeletalMesh.h"
#include "IContentBrowserSingleton.h"
#include "Modules/ModuleManager.h"
#include "PropertyCustomizationHelpers.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "MixamoRetargetPanel"

namespace
{
class SMixamoRetargetPanel : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SMixamoRetargetPanel) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&)
    {
        CaptureSelection();

        ChildSlot
        [
            SNew(SBorder).Padding(16)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
                [
                    SNew(STextBlock).Text(LOCTEXT("Source", "Исходный Skeletal Mesh из Mixamo"))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SNew(SObjectPropertyEntryBox).AllowedClass(USkeletalMesh::StaticClass())
                    .ObjectPath_Lambda([this] { return SourceMesh.ToString(); })
                    .OnObjectChanged_Lambda([this](const FAssetData& Asset) { SourceMesh = Asset.GetSoftObjectPath(); })
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
                [
                    SNew(STextBlock).Text(LOCTEXT("Target", "Целевой Skeletal Mesh — например Manny, Quinn или UE4 Mannequin"))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SNew(SObjectPropertyEntryBox).AllowedClass(USkeletalMesh::StaticClass())
                    .ObjectPath_Lambda([this] { return TargetMesh.ToString(); })
                    .OnObjectChanged_Lambda([this](const FAssetData& Asset) { TargetMesh = Asset.GetSoftObjectPath(); })
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SNew(STextBlock).Text(LOCTEXT("Profile", "IK Retargeter (пусто — автоматическая настройка)"))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SNew(SObjectPropertyEntryBox).AllowedClass(UIKRetargeter::StaticClass())
                    .ObjectPath_Lambda([this] { return ProfilePath.ToString(); })
                    .OnObjectChanged_Lambda([this](const FAssetData& Asset) { ProfilePath = Asset.GetSoftObjectPath(); })
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SNew(SButton).Text(LOCTEXT("Check", "Проверить цепочки"))
                    .IsEnabled_Lambda([this] { return !bRetargeting && SourceMesh.IsValid() && TargetMesh.IsValid(); })
                    .OnClicked_Lambda([this] { return Run(true); })
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        SNew(SButton).Text(LOCTEXT("ReadSelection", "Взять выделение из Content Browser"))
                        .OnClicked_Lambda([this] { CaptureSelection(); return FReply::Handled(); })
                    ]
                    + SHorizontalBox::Slot().FillWidth(1).Padding(8, 0).VAlign(VAlign_Center)
                    [
                        SNew(STextBlock)
                        .Text_Lambda([this] { return FText::Format(LOCTEXT("Count", "Клипов: {0}"), Clips.Num()); })
                        .ToolTipText_Lambda([this]
                        {
                            TArray<FString> Names;
                            for (const FAssetData& Clip : Clips)
                            {
                                Names.Add(Clip.GetObjectPathString());
                            }
                            return FText::FromString(FString::Join(Names, TEXT("\n")));
                        })
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
                [
                    SNew(STextBlock).Text(LOCTEXT("Folder", "Папка для новых анимаций"))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SAssignNew(Destination, SEditableTextBox)
                    .Text(FText::FromString(TEXT("/Game/Mixamo/Retargeted")))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
                [
                    SNew(SButton).Text(LOCTEXT("Run", "Перенести анимации"))
                    .IsEnabled_Lambda([this]
                    {
                        return !bRetargeting && SourceMesh.IsValid() && TargetMesh.IsValid() && !Clips.IsEmpty();
                    })
                    .OnClicked_Lambda([this] { return Run(false); })
                ]
                + SVerticalBox::Slot().FillHeight(1)
                [
                    SAssignNew(Report, SMultiLineEditableTextBox).IsReadOnly(true).AutoWrapText(true)
                ]
            ]
        ];
    }

private:
    void CaptureSelection()
    {
        FContentBrowserModule& Browser = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));
        Clips.Reset();
        Browser.Get().GetSelectedAssets(Clips);
        Clips.RemoveAll([](const FAssetData& Asset)
        {
            return Asset.AssetClassPath != UAnimSequence::StaticClass()->GetClassPathName();
        });
        Clips.Sort([](const FAssetData& Left, const FAssetData& Right)
        {
            return Left.GetObjectPathString() < Right.GetObjectPathString();
        });
    }

    FReply Run(bool bCheckOnly)
    {
        TGuardValue<bool> InProgress(bRetargeting, true);
        const TStrongObjectPtr<USkeletalMesh> Source(Cast<USkeletalMesh>(SourceMesh.TryLoad()));
        const TStrongObjectPtr<USkeletalMesh> Target(Cast<USkeletalMesh>(TargetMesh.TryLoad()));
        TStrongObjectPtr<UIKRetargeter> Profile(Cast<UIKRetargeter>(ProfilePath.TryLoad()));
        if (!Source || !Target || (!ProfilePath.IsNull() && !Profile))
        {
            Report->SetText(LOCTEXT("LoadFailed", "Не удалось загрузить выбранные меши или IK Retargeter."));
            return FReply::Handled();
        }
        FText Chains;
        if (bCheckOnly)
        {
            FText Error;
            if (!Profile)
            {
                Profile.Reset(NewObject<UIKRetargeter>());
                Error = MixamoRetarget::ConfigureRetargeter(Source.Get(), Target.Get(), Profile.Get());
            }
            if (Error.IsEmpty())
            {
                Error = MixamoRetarget::CheckChains(Source.Get(), Target.Get(), Profile.Get(), Chains);
            }
            Report->SetText(Error.IsEmpty() ? Chains : FText::Format(LOCTEXT("ChainError", "{0}\n{1}"), Error, Chains));
            return FReply::Handled();
        }
        TArray<TStrongObjectPtr<UAnimSequence>> Loaded;
        TArray<UAnimSequence*> Animations;
        const TArray<FAssetData> Selection = Clips;
        for (const FAssetData& Clip : Selection)
        {
            UAnimSequence* Animation = Cast<UAnimSequence>(Clip.GetAsset());
            Loaded.Emplace(Animation);
            Animations.Add(Animation);
        }

        const auto Results = MixamoRetarget::RetargetBatch(Source.Get(), Target.Get(), Animations, Destination->GetText().ToString(), Profile.Get(), &Chains);
        TArray<FString> Lines;
        if (!Chains.IsEmpty())
        {
            Lines.Add(Chains.ToString());
        }
        for (int32 Index = 0; Index < Results.Num(); ++Index)
        {
            const auto& Result = Results[Index];
            FString Line = Selection[Index].AssetName.ToString() + TEXT("\n") + Result.Message.ToString();
            for (const FString& Path : Result.ObjectPaths)
            {
                Line += TEXT("\n") + Path;
            }
            Lines.Add(MoveTemp(Line));
        }
        Report->SetText(FText::FromString(FString::Join(Lines, TEXT("\n\n"))));
        return FReply::Handled();
    }

    FSoftObjectPath SourceMesh;
    FSoftObjectPath TargetMesh;
    FSoftObjectPath ProfilePath;
    TArray<FAssetData> Clips;
    TSharedPtr<SEditableTextBox> Destination;
    TSharedPtr<SMultiLineEditableTextBox> Report;
    bool bRetargeting = false;
};
}

TSharedRef<SWidget> MixamoRetarget::MakeEditorPanel()
{
    return SNew(SMixamoRetargetPanel);
}

#undef LOCTEXT_NAMESPACE
