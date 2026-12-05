#include "MixamoRetarget.h"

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
                    .OnClicked(this, &SMixamoRetargetPanel::Run)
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

    FReply Run()
    {
        TGuardValue<bool> InProgress(bRetargeting, true);
        const TStrongObjectPtr<USkeletalMesh> Source(Cast<USkeletalMesh>(SourceMesh.TryLoad()));
        const TStrongObjectPtr<USkeletalMesh> Target(Cast<USkeletalMesh>(TargetMesh.TryLoad()));
        TArray<TStrongObjectPtr<UAnimSequence>> Loaded;
        TArray<UAnimSequence*> Animations;
        const TArray<FAssetData> Selection = Clips;
        for (const FAssetData& Clip : Selection)
        {
            UAnimSequence* Animation = Cast<UAnimSequence>(Clip.GetAsset());
            Loaded.Emplace(Animation);
            Animations.Add(Animation);
        }

        const auto Results = MixamoRetarget::RetargetBatch(Source.Get(), Target.Get(), Animations, Destination->GetText().ToString());
        TArray<FString> Lines;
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
