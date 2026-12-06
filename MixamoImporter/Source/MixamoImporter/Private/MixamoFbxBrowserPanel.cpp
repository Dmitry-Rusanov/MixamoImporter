#include "MixamoFbxBrowserSearch.h"
#include "MixamoFbxPreview.h"

#include "MixamoImport.h"
#include "MixamoUE4PreviewPose.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetData.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "ContentBrowserModule.h"
#include "DesktopPlatformModule.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/TextureCube.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "IContentBrowserSingleton.h"
#include "IDesktopPlatform.h"
#include "Misc/NamePermissionList.h"
#include "Misc/Paths.h"
#include "Misc/App.h"
#include "Modules/ModuleManager.h"
#include "PreviewScene.h"
#include "PropertyCustomizationHelpers.h"
#include "Rendering/DrawElements.h"
#include "SEditorViewport.h"
#include "Styling/AppStyle.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"

#define LOCTEXT_NAMESPACE "MixamoFbxBrowser"

namespace MixamoFbxBrowser
{
namespace
{
FVector2D ProjectPreviewPoint(const FVector& Point)
{
    return FVector2D(Point.X * 0.6 + Point.Y * 0.8, Point.X * 0.25 - Point.Y * 0.1875 - Point.Z);
}

class FUE4MeshViewportClient : public FEditorViewportClient
{
public:
    FUE4MeshViewportClient(FPreviewScene* Scene, const TSharedRef<SEditorViewport>& Widget)
        : FEditorViewportClient(nullptr, Scene, Widget)
    {
        SetViewMode(VMI_Lit);
        SetRealtime(false);
        bDrawAxes = false;
        EngineShowFlags.SetGrid(false);
        EngineShowFlags.SetSelectionOutline(false);
        EngineShowFlags.SetScreenSpaceReflections(false);
        EngineShowFlags.SetEyeAdaptation(false);
    }

    virtual FLinearColor GetBackgroundColor() const override
    {
        return FLinearColor(0.028f, 0.036f, 0.050f);
    }
};

class SUE4MeshViewport : public SEditorViewport
{
public:
    SLATE_BEGIN_ARGS(SUE4MeshViewport) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&, USkeletalMesh* Mesh)
    {
        Scene = MakeUnique<FPreviewScene>(FPreviewScene::ConstructionValues()
            .SetCreatePhysicsScene(false).SetTransactional(false)
            .SetLightRotation(FRotator(-32, -85, 0)).SetLightBrightness(7.0f).SetSkyBrightness(1.35f));
        Scene->DirectionalLight->SetForwardShadingPriority(1);
        if (UTextureCube* Studio = LoadObject<UTextureCube>(nullptr,
            TEXT("/Engine/EditorMaterials/AssetViewer/EpicQuadPanorama_CC+EV1.EpicQuadPanorama_CC+EV1")))
        {
            Scene->SetSkyCubemap(Studio);
            Scene->UpdateCaptureContents();
        }
        auto* Fill = NewObject<UDirectionalLightComponent>(GetTransientPackage(), NAME_None, RF_Transient);
        Fill->SetMobility(EComponentMobility::Movable);
        Fill->SetIntensity(3.0f);
        Fill->SetCastShadows(false);
        Scene->AddComponent(Fill, FTransform(FRotator(-15, -165, 0)));
        Component = NewObject<UPoseableMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
        Component->SetSkinnedAssetAndUpdate(Mesh);
        Scene->AddComponent(Component, FTransform::Identity);
        Pelvis = Component->GetBoneIndex(TEXT("pelvis"));
        FollowLocation = GetHorizontalPelvis();
        SEditorViewport::Construct(SEditorViewport::FArguments());

        const FBoxSphereBounds Bounds = Mesh->GetBounds();
        const auto PreviewClient = GetViewportClient();
        PreviewClient->SetViewRotation(FRotator(-8, -65, 0));
        PreviewClient->SetViewLocationForOrbiting(Bounds.Origin, Bounds.SphereRadius * 1.65f);
        PreviewClient->ToggleOrbitCamera(true);
    }

    void SetPose(TArray<FTransform>&& Pose)
    {
        if (Component && Pose.Num() == Component->BoneSpaceTransforms.Num())
        {
            Component->BoneSpaceTransforms = MoveTemp(Pose);
            Component->MarkRefreshTransformDirty();
            Component->RefreshBoneTransforms();
            const FVector PelvisLocation = GetHorizontalPelvis();
            const FVector Offset = PelvisLocation - FollowLocation;
            const auto PreviewClient = GetViewportClient();
            PreviewClient->SetViewLocation(PreviewClient->GetViewLocation() + Offset);
            PreviewClient->SetLookAtLocation(PreviewClient->GetLookAtLocation() + Offset);
            FollowLocation = PelvisLocation;
            PreviewClient->Invalidate(false, false);
            Invalidate();
        }
    }

protected:
    TSharedRef<FEditorViewportClient> MakeEditorViewportClient() override
    {
        return MakeShared<FUE4MeshViewportClient>(Scene.Get(), SharedThis(this));
    }

private:
    FVector GetHorizontalPelvis() const
    {
        if (Pelvis == INDEX_NONE)
        {
            return FVector::ZeroVector;
        }
        const FVector Position = Component->GetBoneTransform(Pelvis).GetLocation();
        return FVector(Position.X, Position.Y, 0);
    }

    TUniquePtr<FPreviewScene> Scene;
    UPoseableMeshComponent* Component = nullptr;
    int32 Pelvis = INDEX_NONE;
    FVector FollowLocation = FVector::ZeroVector;
};

class SSkeletonPreview : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SSkeletonPreview) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&) {}

    void SetClip(FPreview& Preview, double Duration)
    {
        Parents = Preview.GetParents();
        Bounds = FBox2D(ForceInit);
        TArray<FVector> Sample;
        const int32 SampleCount = Duration > 0 ? 13 : 1;
        for (int32 Index = 0; Index < SampleCount; ++Index)
        {
            Preview.Sample(Duration * Index / FMath::Max(SampleCount - 1, 1), Sample);
            for (const FVector& Point : Sample)
            {
                if (!Point.ContainsNaN())
                {
                    Bounds += ProjectPreviewPoint(Point);
                }
            }
        }
        UpdatePose(Preview, 0);
    }

    void UpdatePose(FPreview& Preview, double Seconds)
    {
        Preview.Sample(Seconds, Positions);
        Invalidate(EInvalidateWidgetReason::Paint);
    }

    FVector2D ComputeDesiredSize(float) const override { return FVector2D(320, 220); }

    int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Elements,
        int32 Layer, const FWidgetStyle&, bool) const override
    {
        const FVector2D Size = Geometry.GetLocalSize();
        FSlateDrawElement::MakeBox(Elements, Layer, Geometry.ToPaintGeometry(),
            FAppStyle::GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(0.026f, 0.032f, 0.043f));
        if (!Bounds.bIsValid || Size.X < 40 || Size.Y < 40)
        {
            return Layer;
        }

        const FVector2D Extent = Bounds.GetSize().ComponentMax(FVector2D(1, 1));
        const double Scale = FMath::Min((Size.X - 32) / Extent.X, (Size.Y - 32) / Extent.Y);
        const auto ScreenPosition = [&](int32 Index)
        {
            return FVector2D((ProjectPreviewPoint(Positions[Index]) - Bounds.GetCenter()) * Scale + Size * 0.5);
        };
        for (int32 Index = 0; Index < Positions.Num(); ++Index)
        {
            if (Positions[Index].ContainsNaN())
            {
                continue;
            }
            const FVector2D End = ScreenPosition(Index);
            const int32 Parent = Parents[Index];
            if (Positions.IsValidIndex(Parent) && !Positions[Parent].ContainsNaN())
            {
                FSlateDrawElement::MakeLines(Elements, Layer + 1, Geometry.ToPaintGeometry(),
                    {ScreenPosition(Parent), End}, ESlateDrawEffect::None, FLinearColor(0.19f, 0.65f, 0.98f), true, 1.5f);
            }
            const FVector2f Marker(4, 4);
            FSlateDrawElement::MakeBox(Elements, Layer + 2,
                Geometry.ToPaintGeometry(Marker, FSlateLayoutTransform(FVector2f(End) - Marker * 0.5f)),
                FAppStyle::GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(0.8f, 0.92f, 1.0f));
        }
        return Layer + 2;
    }

private:
    TArray<int32> Parents;
    TArray<FVector> Positions;
    FBox2D Bounds = FBox2D(ForceInit);
};

class SFbxBrowser : public SCompoundWidget
{
    using FItem = TSharedPtr<FString>;

public:
    SLATE_BEGIN_ARGS(SFbxBrowser) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&)
    {
        ChildSlot
        [
            SNew(SBorder).Padding(12)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        SNew(SButton).Text(LOCTEXT("ChooseFolder", "Choose FBX Folder")).OnClicked(this, &SFbxBrowser::ChooseFolder)
                    ]
                    + SHorizontalBox::Slot().AutoWidth().Padding(8, 0)
                    [
                        SNew(SButton).Text(LOCTEXT("Refresh", "Refresh"))
                        .IsEnabled_Lambda([this] { return !Folder.IsEmpty(); })
                        .OnClicked_Lambda([this] { Refresh(); return FReply::Handled(); })
                    ]
                    + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                    [
                        SNew(STextBlock).Text_Lambda([this] { return FText::FromString(Folder); })
                        .ToolTipText_Lambda([this] { return FText::FromString(Folder); })
                        .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                    ]
                ]
                + SVerticalBox::Slot().FillHeight(1)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(0.32f).Padding(0, 0, 8, 0)
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 5)
                        [
                            SNew(SSearchBox)
                            .HintText(LOCTEXT("SearchFiles", "Search FBX filenames"))
                            .OnTextChanged_Lambda([this](const FText& Text)
                            {
                                SearchText = Text.ToString();
                                ApplyFilters();
                            })
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 5)
                        [
                            SNew(SBox)
                            .MaxDesiredHeight(112)
                            [
                                SNew(SScrollBox)
                                + SScrollBox::Slot()
                                [
                                    SAssignNew(TagList, SWrapBox)
                                    .UseAllottedSize(true)
                                    .InnerSlotPadding(FVector2D(4, 4))
                                ]
                            ]
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 5)
                        [
                            SNew(STextBlock)
                            .Text(LOCTEXT("NoSearchResults", "No matching FBX files."))
                            .Visibility_Lambda([this]
                            {
                                return !Files.IsEmpty() && VisibleFiles.IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed;
                            })
                        ]
                        + SVerticalBox::Slot().FillHeight(1)
                        [
                            SAssignNew(FileList, SListView<FItem>)
                            .ListItemsSource(&VisibleFiles)
                            .SelectionMode(ESelectionMode::Single)
                            .OnGenerateRow_Lambda([](FItem Item, const TSharedRef<STableViewBase>& Owner)
                            {
                                const FText Path = FText::FromString(*Item);
                                return SNew(STableRow<FItem>, Owner)
                                [
                                    SNew(STextBlock).Text(Path).ToolTipText(Path).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                                ];
                            })
                            .OnSelectionChanged(this, &SFbxBrowser::OpenFile)
                        ]
                    ]
                    + SHorizontalBox::Slot().FillWidth(0.68f)
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 5)
                        [
                            SNew(SHorizontalBox)
                            + SHorizontalBox::Slot().FillWidth(1)
                            [
                                SAssignNew(TakePicker, SComboBox<FItem>).OptionsSource(&Takes)
                                .IsEnabled_Lambda([this] { return Takes.Num() > 1; })
                                .OnGenerateWidget_Lambda([](FItem Item) -> TSharedRef<SWidget>
                                {
                                    return SNew(STextBlock).Text(FText::FromString(*Item));
                                })
                                .OnSelectionChanged_Lambda([this](FItem Item, ESelectInfo::Type) { SetTake(Takes.IndexOfByKey(Item)); })
                                [
                                    SNew(STextBlock).Text_Lambda([this]
                                    {
                                        if (Takes.IsValidIndex(TakeIndex))
                                        {
                                            return FText::FromString(*Takes[TakeIndex]);
                                        }
                                        return bLoaded ? LOCTEXT("StaticPose", "Reference Pose") : LOCTEXT("SelectFile", "Select an FBX file from the list");
                                    })
                                ]
                            ]
                            + SHorizontalBox::Slot().AutoWidth().Padding(8, 0, 0, 0).VAlign(VAlign_Center)
                            [
                                SNew(SCheckBox)
                                .IsEnabled_Lambda([this] { return MeshViewport && UE4Pose.IsReady(); })
                                .ToolTipText(LOCTEXT("MannequinTip", "Uses the UE4 Mannequin installed locally in the plugin or in the project's Animation Starter Pack."))
                                .IsChecked_Lambda([this] { return ShowsMesh() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
                                .OnCheckStateChanged_Lambda([this](ECheckBoxState State)
                                {
                                    bPreferMesh = State == ECheckBoxState::Checked;
                                    SetTime(Time);
                                })
                                [
                                    SNew(STextBlock).Text(LOCTEXT("Mannequin", "UE4 Mannequin"))
                                ]
                            ]
                        ]
                        + SVerticalBox::Slot().FillHeight(1)
                        [
                            SNew(SOverlay)
                            + SOverlay::Slot()
                            [
                                SAssignNew(Viewport, SSkeletonPreview).Clipping(EWidgetClipping::ClipToBounds)
                                .Visibility_Lambda([this] { return ShowsMesh() ? EVisibility::Collapsed : EVisibility::Visible; })
                            ]
                            + SOverlay::Slot()
                            [
                                SAssignNew(MeshSlot, SBox)
                                .Visibility_Lambda([this] { return ShowsMesh() ? EVisibility::Visible : EVisibility::Collapsed; })
                            ]
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)
                        [
                            SNew(SHorizontalBox)
                            + SHorizontalBox::Slot().AutoWidth()
                            [
                                SNew(SButton)
                                .Text_Lambda([this] { return bPlaying ? LOCTEXT("Pause", "Pause") : LOCTEXT("Play", "Play"); })
                                .IsEnabled_Lambda([this] { return Duration() > 0; })
                                .OnClicked(this, &SFbxBrowser::PlayPause)
                            ]
                            + SHorizontalBox::Slot().AutoWidth().Padding(8, 0, 0, 0).VAlign(VAlign_Center)
                            [
                                SNew(SCheckBox)
                                .IsChecked_Lambda([this] { return bAutoPlay ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
                                .OnCheckStateChanged(this, &SFbxBrowser::SetAutoPlay)
                                [
                                    SNew(STextBlock).Text(LOCTEXT("AutoPlay", "Autoplay"))
                                ]
                            ]
                            + SHorizontalBox::Slot().FillWidth(1).Padding(8, 0).VAlign(VAlign_Center)
                            [
                                SNew(SSlider).IsEnabled_Lambda([this] { return Duration() > 0; })
                                .Value_Lambda([this] { return Duration() > 0 ? static_cast<float>(Time / Duration()) : 0.0f; })
                                .OnValueChanged_Lambda([this](float Fraction)
                                {
                                    SetPlaying(false);
                                    SetTime(Fraction * Duration());
                                })
                            ]
                            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                            [
                                SNew(STextBlock).Text_Lambda([this]
                                {
                                    return FText::FromString(FString::Printf(TEXT("%.2f / %.2f s"), Time, Duration()));
                                })
                            ]
                        ]
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
                [
                    SNew(STextBlock).Text(LOCTEXT("DestinationLabel", "Content Browser Folder"))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 4)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1)
                    [
                        SAssignNew(Destination, SEditableTextBox).Text(FText::FromString(TEXT("/Game/AnimConverted")))
                    ]
                    + SHorizontalBox::Slot().AutoWidth().Padding(8, 0, 0, 0)
                    [
                        SAssignNew(DestinationPicker, SComboButton)
                        .OnGetMenuContent(this, &SFbxBrowser::MakeDestinationPicker)
                        .ButtonContent()
                        [
                            SNew(STextBlock).Text(LOCTEXT("ChooseDestination", "Choose Folder"))
                        ]
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
                [
                    SNew(SHorizontalBox)
                    .Visibility_Lambda([this] { return NeedsSkeleton() ? EVisibility::Visible : EVisibility::Collapsed; })
                    + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0).VAlign(VAlign_Center)
                    [
                        SNew(STextBlock).Text(LOCTEXT("SkeletonLabel", "Compatible Skeleton"))
                    ]
                    + SHorizontalBox::Slot().FillWidth(1)
                    [
                        SNew(SObjectPropertyEntryBox).AllowedClass(USkeleton::StaticClass())
                        .ObjectPath_Lambda([this] { return SkeletonPath.ToString(); })
                        .OnObjectChanged_Lambda([this](const FAssetData& Asset) { SkeletonPath = Asset.GetSoftObjectPath(); })
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
                [
                    SNew(SButton).Text(LOCTEXT("Import", "Import Selected FBX"))
                    .ToolTipText(LOCTEXT("ImportTip", "Imports the entire FBX file. The clip list controls the preview."))
                    .IsEnabled_Lambda([this]
                    {
                        return bLoaded && !bImporting && (Preview.HasSkinnedMesh() || (NeedsSkeleton() && SkeletonPath.IsValid()));
                    })
                    .OnClicked(this, &SFbxBrowser::ImportFile)
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(SBox).MaxDesiredHeight(75)
                    [
                        SAssignNew(Report, SMultiLineEditableTextBox).IsReadOnly(true).AutoWrapText(true)
                    ]
                ]
            ]
        ];
    }

private:
    FReply ChooseFolder()
    {
        FString Chosen;
        if (IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
            Desktop && Desktop->OpenDirectoryDialog(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr),
                LOCTEXT("FolderDialog", "Choose a folder containing FBX files").ToString(), Folder.IsEmpty() ? FPaths::ProjectDir() : Folder, Chosen))
        {
            if (Folder != Chosen)
            {
                ActiveTag.Reset();
            }
            Folder = MoveTemp(Chosen);
            Refresh();
        }
        return FReply::Handled();
    }

    void Refresh()
    {
        const FItem Previous = FileList->GetNumItemsSelected() > 0 ? FileList->GetSelectedItems()[0] : nullptr;
        FileList->ClearSelection();
        OpenFile(nullptr, ESelectInfo::Direct);
        Files.Reset();
        FString Root = FPaths::ConvertRelativePathToFull(Folder);
        FPaths::NormalizeDirectoryName(Root);
        Root += TEXT("/");
        TArray<FString> Paths;
        IFileManager::Get().FindFilesRecursive(Paths, *Root, TEXT("*.fbx"), true, false);
        for (FString& Path : Paths)
        {
            FPaths::MakePathRelativeTo(Path, *Root);
        }
        Paths.Sort();
        FItem Replacement;
        for (FString& Path : Paths)
        {
            FItem& Added = Files.Add_GetRef(MakeShared<FString>(MoveTemp(Path)));
            if (Previous && *Previous == *Added)
            {
                Replacement = Added;
            }
        }
        RebuildTags();
        ApplyFilters();
        if (Replacement && VisibleFiles.Contains(Replacement))
        {
            FileList->SetSelection(Replacement);
        }
        else if (Files.IsEmpty())
        {
            Report->SetText(LOCTEXT("EmptyFolder", "No FBX files were found in this folder or its subfolders."));
        }
    }

    void RebuildTags()
    {
        TMap<FString, int32> Counts;
        for (const FItem& File : Files)
        {
            for (const FString& FilenameTag : ExtractFilenameTags(*File))
            {
                ++Counts.FindOrAdd(FilenameTag);
            }
        }

        TArray<FString> Tags;
        Counts.GetKeys(Tags);
        Tags.Sort([&Counts](const FString& A, const FString& B)
        {
            const int32 CountA = Counts.FindChecked(A);
            const int32 CountB = Counts.FindChecked(B);
            return CountA == CountB ? A < B : CountA > CountB;
        });

        constexpr int32 MaxVisibleTags = 16;
        Tags.SetNum(FMath::Min(Tags.Num(), MaxVisibleTags));
        if (!Tags.Contains(ActiveTag))
        {
            ActiveTag.Reset();
        }

        TagList->ClearChildren();
        for (const FString& FilenameTag : Tags)
        {
            TagList->AddSlot()
            [
                SNew(SCheckBox)
                .Style(FAppStyle::Get(), "ToggleButtonCheckbox")
                .IsChecked_Lambda([this, FilenameTag]
                {
                    return ActiveTag == FilenameTag ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
                })
                .OnCheckStateChanged_Lambda([this, FilenameTag](ECheckBoxState State)
                {
                    ActiveTag = State == ECheckBoxState::Checked ? FilenameTag : FString();
                    ApplyFilters();
                })
                [
                    SNew(STextBlock).Text(FText::FromString(FilenameTag))
                ]
            ];
        }
    }

    void ApplyFilters()
    {
        if (!FileList)
        {
            return;
        }

        VisibleFiles.Reset(Files.Num());
        for (const FItem& File : Files)
        {
            if (MatchesFilename(*File, SearchText, ActiveTag))
            {
                VisibleFiles.Add(File);
            }
        }

        const TArray<FItem> Selected = FileList->GetSelectedItems();
        if (!Selected.IsEmpty() && !VisibleFiles.Contains(Selected[0]))
        {
            FileList->ClearSelection();
        }
        FileList->RequestListRefresh();
    }

    void OpenFile(FItem Item, ESelectInfo::Type)
    {
        Filename = Item ? Folder / *Item : FString();
        FText Error;
        bLoaded = Preview.Open(Filename, Error);
        if (FApp::CanEverRender())
        {
            USkeletalMesh* Mesh = bLoaded ? LoadUE4Mannequin() : nullptr;
            if (UE4Pose.Prepare(Preview, Mesh) && !MeshViewport)
            {
                MeshSlot->SetContent(SAssignNew(MeshViewport, SUE4MeshViewport, Mesh));
            }
        }
        Report->SetText(Error);

        TakePicker->ClearSelection();
        Takes.Reset();
        for (const FTake& Take : Preview.GetTakes())
        {
            Takes.Add(MakeShared<FString>(FString::Printf(TEXT("%d. %s (%.2f s)"), Takes.Num() + 1, *Take.Name, Take.Duration)));
        }
        TakePicker->RefreshOptions();
        if (Takes.IsEmpty())
        {
            SetTake(INDEX_NONE);
        }
        else
        {
            TakePicker->SetSelectedItem(Takes[0]);
        }
    }

    void SetTake(int32 Index)
    {
        TakeIndex = Index;
        Preview.SelectTake(Index);
        Viewport->SetClip(Preview, Duration());
        SetTime(0);
        SetPlaying(bAutoPlay);
    }

    double Duration() const
    {
        const auto& Clips = Preview.GetTakes();
        return Clips.IsValidIndex(TakeIndex) ? Clips[TakeIndex].Duration : 0;
    }

    void SetTime(double Seconds)
    {
        Time = Seconds;
        if (ShowsMesh())
        {
            TArray<FTransform> Pose;
            UE4Pose.Sample(Preview, Time, Pose);
            MeshViewport->SetPose(MoveTemp(Pose));
        }
        else
        {
            Viewport->UpdatePose(Preview, Time);
        }
    }

    bool ShowsMesh() const
    {
        return bPreferMesh && MeshViewport.IsValid() && UE4Pose.IsReady();
    }

    FReply PlayPause()
    {
        SetPlaying(!bPlaying);
        return FReply::Handled();
    }

    void SetAutoPlay(ECheckBoxState State)
    {
        bAutoPlay = State == ECheckBoxState::Checked;
        SetPlaying(bAutoPlay);
    }

    void SetPlaying(bool bShouldPlay)
    {
        bPlaying = bShouldPlay && Duration() > 0;
        if (bPlaying && !Timer.IsValid())
        {
            Timer = RegisterActiveTimer(0, FWidgetActiveTimerDelegate::CreateSP(this, &SFbxBrowser::Advance));
        }
    }

    EActiveTimerReturnType Advance(double, float DeltaTime)
    {
        if (!bPlaying || Duration() <= 0)
        {
            Timer.Reset();
            return EActiveTimerReturnType::Stop;
        }
        SetTime(FMath::Fmod(Time + DeltaTime, Duration()));
        return EActiveTimerReturnType::Continue;
    }

    bool NeedsSkeleton() const
    {
        return bLoaded && !Preview.HasSkinnedMesh() && !Preview.GetTakes().IsEmpty();
    }

    FReply ImportFile()
    {
        TGuardValue<bool> Importing(bImporting, true);
        SetPlaying(false);
        const TStrongObjectPtr<USkeleton> Skeleton(NeedsSkeleton() ? Cast<USkeleton>(SkeletonPath.TryLoad()) : nullptr);
        const auto Result = MixamoImport::ImportBrowserFile(Filename, Destination->GetText().ToString(),
            Preview.HasSkinnedMesh(), Preview.GetTakes().Num(), Skeleton.Get());
        FString Message = Result.Message.ToString();
        for (const FString& ObjectPath : Result.ObjectPaths)
        {
            Message += TEXT("\n") + ObjectPath;
        }
        Report->SetText(FText::FromString(Message));
        return FReply::Handled();
    }

    FString Folder;
    FString Filename;
    FString SearchText;
    FString ActiveTag;
    FPreview Preview;
    FUE4PreviewPose UE4Pose;
    TArray<FItem> Files;
    TArray<FItem> VisibleFiles;
    TArray<FItem> Takes;
    TSharedPtr<SListView<FItem>> FileList;
    TSharedPtr<SWrapBox> TagList;
    TSharedPtr<SComboBox<FItem>> TakePicker;
    TSharedPtr<SSkeletonPreview> Viewport;
    TSharedPtr<SBox> MeshSlot;
    TSharedPtr<SUE4MeshViewport> MeshViewport;
    TSharedRef<SWidget> MakeDestinationPicker()
    {
        FPathPickerConfig Config;
        Config.bAllowReadOnlyFolders = false;
        Config.bAllowContextMenu = false;
        Config.bShowFavorites = false;
        Config.CustomFolderPermissionList = MakeShared<FPathPermissionList>();
        Config.CustomFolderPermissionList->AddAllowListItem(FName(TEXT("MixamoFbxBrowser")), TEXT("/Game"));
        Config.OnPathSelected = FOnPathSelected::CreateSP(this, &SFbxBrowser::SelectDestination);

        return SNew(SBox)
            .WidthOverride(320)
            .HeightOverride(320)
            [
                FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser").Get().CreatePathPicker(Config)
            ];
    }

    void SelectDestination(const FString& Path)
    {
        Destination->SetText(FText::FromString(Path));
        DestinationPicker->SetIsOpen(false);
    }

    TSharedPtr<SEditableTextBox> Destination;
    TSharedPtr<SComboButton> DestinationPicker;
    TSharedPtr<SMultiLineEditableTextBox> Report;
    TWeakPtr<FActiveTimerHandle> Timer;
    FSoftObjectPath SkeletonPath;
    int32 TakeIndex = INDEX_NONE;
    double Time = 0;
    bool bLoaded = false;
    bool bAutoPlay = false;
    bool bPlaying = false;
    bool bImporting = false;
    bool bPreferMesh = true;
};
}

TSharedRef<SWidget> MakeEditorPanel()
{
    return SNew(SFbxBrowser);
}
}

#undef LOCTEXT_NAMESPACE
