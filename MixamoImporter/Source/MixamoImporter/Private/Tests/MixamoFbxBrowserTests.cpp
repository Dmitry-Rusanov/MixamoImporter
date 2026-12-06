#if WITH_DEV_AUTOMATION_TESTS

#include "MixamoFbxBrowserSearch.h"
#include "MixamoFbxPreview.h"
#include "MixamoImport.h"
#include "MixamoUE4PreviewPose.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "ReferenceSkeleton.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectIterator.h"

THIRD_PARTY_INCLUDES_START
#include <fbxsdk.h>
THIRD_PARTY_INCLUDES_END

namespace
{
void AddTake(FbxScene* Scene, FbxNode* Bone, const char* Name, double Start, double Duration, float Height,
    bool bExtendedTimeline = false, bool bVisibility = false)
{
    FbxAnimStack* Stack = FbxAnimStack::Create(Scene, Name);
    FbxAnimLayer* Layer = FbxAnimLayer::Create(Scene, "Base");
    Stack->AddMember(Layer);
    FbxTime First;
    First.SetSecondDouble(Start);
    FbxTime Last;
    Last.SetSecondDouble(Start + Duration);
    FbxTime TimelineStart = First;
    FbxTime TimelineEnd = Last;
    if (bExtendedTimeline)
    {
        TimelineStart.SetSecondDouble(Start - 1);
        TimelineEnd.SetSecondDouble(Start + Duration + 1);
    }
    FbxTimeSpan Span(TimelineStart, TimelineEnd);
    Stack->SetLocalTimeSpan(Span);

    FbxAnimCurve* Curve = bVisibility ? Bone->Visibility.GetCurve(Layer, true)
        : Bone->LclTranslation.GetCurve(Layer, FBXSDK_CURVENODE_COMPONENT_Y, true);
    Curve->KeyModifyBegin();
    Curve->KeySetValue(Curve->KeyAdd(First), 0);
    Curve->KeySetValue(Curve->KeyAdd(Last), Height);
    Curve->KeyModifyEnd();
}

bool MakeFixture(const FString& Filename)
{
    FbxManager* Manager = FbxManager::Create();
    if (!Manager)
    {
        return false;
    }

    Manager->SetIOSettings(FbxIOSettings::Create(Manager, IOSROOT));
    FbxScene* Scene = FbxScene::Create(Manager, "PreviewTest");
    Scene->GetGlobalSettings().SetAxisSystem(FbxAxisSystem::MayaYUp);
    Scene->GetGlobalSettings().SetSystemUnit(FbxSystemUnit::m);
    FbxNode* Root = FbxNode::Create(Scene, "TestRoot");
    FbxSkeleton* RootType = FbxSkeleton::Create(Scene, "TestRoot");
    RootType->SetSkeletonType(FbxSkeleton::eRoot);
    Root->SetNodeAttribute(RootType);
    Scene->GetRootNode()->AddChild(Root);

    FbxNode* Child = FbxNode::Create(Scene, "TestChild");
    FbxSkeleton* ChildType = FbxSkeleton::Create(Scene, "TestChild");
    ChildType->SetSkeletonType(FbxSkeleton::eLimbNode);
    Child->SetNodeAttribute(ChildType);
    Root->AddChild(Child);

    AddTake(Scene, Child, "First", 2, 1, 1, true);
    AddTake(Scene, Child, "Second", 5, 2, 2);
    AddTake(Scene, Child, "VisibilityOnly", 6, 1, 1, false, true);

    FbxExporter* Exporter = FbxExporter::Create(Manager, "PreviewFixture");
    const bool bExported = Exporter->Initialize(TCHAR_TO_UTF8(*Filename)) && Exporter->Export(Scene);
    Manager->Destroy();
    return bExported;
}

TSet<FName> DirtyPackages()
{
    TSet<FName> Result;
    for (TObjectIterator<UPackage> It; It; ++It)
    {
        if (It->IsDirty())
        {
            Result.Add(It->GetFName());
        }
    }
    return Result;
}

TSet<FSoftObjectPath> RegisteredAssets()
{
    IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
    TArray<FAssetData> Assets;
    Registry.GetAssetsByPath(FName(TEXT("/Game")), Assets, true);
    TSet<FSoftObjectPath> Result;
    for (const FAssetData& Asset : Assets)
    {
        Result.Add(Asset.GetSoftObjectPath());
    }
    return Result;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMixamoFbxBrowserSearch, "MixamoImporter.FbxBrowser.Search",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMixamoFbxBrowserSearch::RunTest(const FString& Parameters)
{
    using namespace MixamoFbxBrowser;
    const FString Path = TEXT("Crouch/IdleTurnLeft_LOOK-Jog2Jog.fbx");
    const TArray<FString> ExpectedTags = { TEXT("idle"), TEXT("turn"), TEXT("left"), TEXT("look"), TEXT("jog") };
    TestTrue(TEXT("Tags split on case transitions, separators and numbers"), ExtractFilenameTags(Path) == ExpectedTags);
    TestTrue(TEXT("Substring ignores case and surrounding whitespace"), MatchesFilename(Path, TEXT("  TURNl  "), FString()));
    TestFalse(TEXT("Parent folders and extensions are excluded from search"), MatchesFilename(Path, TEXT("crouch"), FString())
        || MatchesFilename(Path, TEXT(".fbx"), FString()));
    TestTrue(TEXT("Substring and exact tag can match together"), MatchesFilename(Path, TEXT("urn"), TEXT("look")));
    TestFalse(TEXT("A tag must match a whole word"), MatchesFilename(TEXT("Return.fbx"), TEXT("urn"), TEXT("turn")));
    TestFalse(TEXT("Both active filters must match"), MatchesFilename(Path, TEXT("walk"), TEXT("turn")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMixamoFbxPreviewTakes, "MixamoImporter.FbxBrowser.TakesAndAxes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMixamoFbxPreviewTakes::RunTest(const FString& Parameters)
{
    const FString Filename = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("FbxPreview"), TEXT(".fbx"));
    ON_SCOPE_EXIT { IFileManager::Get().Delete(*Filename); };
    if (!TestTrue(TEXT("Generated FBX fixture"), MakeFixture(Filename)))
    {
        return false;
    }

    MixamoFbxBrowser::FPreview Preview;
    FText Error;
    if (!TestTrue(*FString::Printf(TEXT("Reads FBX: %s"), *Error.ToString()), Preview.Open(Filename, Error))
        || !TestEqual(TEXT("Two independent takes"), Preview.GetTakes().Num(), 2)
        || !TestEqual(TEXT("Two skeleton joints"), Preview.GetParents().Num(), 2))
    {
        return false;
    }
    TestFalse(TEXT("No skinned mesh"), Preview.HasSkinnedMesh());
    TestTrue(TEXT("Bone hierarchy preserved"), Preview.GetParents()[0] == INDEX_NONE && Preview.GetParents()[1] == 0);
    for (int32 Index = 0; Index < 2; ++Index)
    {
        const auto& Take = Preview.GetTakes()[Index];
        const double Expected = Index + 1;
        TestEqual(TEXT("Named take"), Take.Name, FString(Index == 0 ? TEXT("First") : TEXT("Second")));
        TestTrue(TEXT("Uses the exported timeline even when it extends beyond keys"),
            FMath::IsNearlyEqual(Take.Duration, Index == 0 ? 3.0 : 2.0));
        Preview.SelectTake(Index);
        TArray<FVector> Start, End;
        Preview.Sample(0, Start);
        Preview.Sample(Take.Duration, End);
        TestTrue(TEXT("Y-up meters converted to Z-up centimeters"),
            (End[1] - Start[1]).Equals(FVector(0, 0, Expected * 100), 0.1));
    }

    TStrongObjectPtr<USkeletalMesh> Mesh(NewObject<USkeletalMesh>());
    {
        FReferenceSkeletonModifier Modifier(Mesh->GetRefSkeleton(), nullptr);
        Modifier.Add(FMeshBoneInfo(FName(TEXT("TestRoot")), TEXT("TestRoot"), INDEX_NONE), FTransform::Identity);
        Modifier.Add(FMeshBoneInfo(FName(TEXT("TestChild")), TEXT("TestChild"), 0), FTransform::Identity);
    }
    TStrongObjectPtr<USkeleton> Skeleton(NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Public));
    if (TestTrue(TEXT("Fixture skeleton matches the two FBX joints"), Skeleton->MergeAllBonesToBoneTree(Mesh.Get(), false)))
    {
        using namespace MixamoImport;
        const FString Destination = TEXT("/Game/MixamoBrowserTest_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        const auto Result = ImportBrowserFile(Filename, Destination, false, 2, Skeleton.Get());
        TestTrue(TEXT("Both skeletal takes import together"), Result.Status == EStatus::Imported && Result.ObjectPaths.Num() == 2);
        AddInfo(Result.Message.ToString());
        TestTrue(TEXT("Repeating a multi-take import skips the occupied folder"),
            ImportBrowserFile(Filename, Destination, false, 2, Skeleton.Get()).Status == EStatus::Skipped);
    }
    TestFalse(TEXT("Selecting a missing file fails"), Preview.Open(Filename + TEXT(".missing"), Error));
    TestTrue(TEXT("Failed selection clears the previous take"), Preview.GetTakes().IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMixamoFbxPreviewReadOnly, "MixamoImporter.FbxBrowser.ReadOnlyAndImport",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMixamoFbxPreviewReadOnly::RunTest(const FString& Parameters)
{
    const FString Model = FPlatformMisc::GetEnvironmentVariable(TEXT("MIXAMO_TEST_MODEL"));
    const FString Clip = FPlatformMisc::GetEnvironmentVariable(TEXT("MIXAMO_TEST_CLIP_A"));
    if (Model.IsEmpty() || Clip.IsEmpty())
    {
        AddWarning(TEXT("Set MIXAMO_TEST_MODEL and MIXAMO_TEST_CLIP_A to verify preview and asset import."));
        return true;
    }

    IFileManager& Files = IFileManager::Get();
    TArray<FString> Before, After;
    Files.FindFilesRecursive(Before, *FPaths::ProjectContentDir(), TEXT("*"), true, false);
    const auto AssetsBefore = RegisteredAssets();
    const auto DirtyBefore = DirtyPackages();

    MixamoFbxBrowser::FPreview Preview;
    FText Error;
    if (!TestTrue(TEXT("Opens model FBX"), Preview.Open(Model, Error))
        || !TestTrue(TEXT("Model contains skin"), Preview.HasSkinnedMesh())
        || !TestTrue(TEXT("Opens animation-only FBX"), Preview.Open(Clip, Error))
        || !TestTrue(TEXT("Contains a skeletal take"), !Preview.GetTakes().IsEmpty()))
    {
        AddInfo(Error.ToString());
        return false;
    }
    TestFalse(TEXT("Animation FBX contains no skin"), Preview.HasSkinnedMesh());
    const double Duration = Preview.GetTakes()[0].Duration;
    TArray<FVector> Start, Middle;
    Preview.Sample(0, Start);
    Preview.Sample(Duration * 0.5, Middle);
    TestTrue(TEXT("At least one bone moves between samples"), Start != Middle);

    Files.FindFilesRecursive(After, *FPaths::ProjectContentDir(), TEXT("*"), true, false);
    Before.Sort();
    After.Sort();
    TestTrue(TEXT("Preview leaves Content files untouched"), Before == After);
    const auto AssetsAfter = RegisteredAssets();
    const auto DirtyAfter = DirtyPackages();
    TestTrue(TEXT("Preview leaves Asset Registry untouched"),
        AssetsBefore.Num() == AssetsAfter.Num() && AssetsBefore.Includes(AssetsAfter));
    TestTrue(TEXT("Preview leaves dirty packages untouched"),
        DirtyBefore.Num() == DirtyAfter.Num() && DirtyBefore.Includes(DirtyAfter));

    using namespace MixamoImport;
    const FString Destination = TEXT("/Game/MixamoBrowserTest_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
    const auto Character = ImportBrowserFile(Model, Destination, true, 0, nullptr);
    if (!TestTrue(TEXT("Explicit model import saves a skeleton"), Character.Status == EStatus::Imported && Character.Skeleton))
    {
        AddInfo(Character.Message.ToString());
        return false;
    }
    TestTrue(TEXT("Explicit clip import requires a skeleton"),
        ImportBrowserFile(Clip, Destination, false, 1, nullptr).Status == EStatus::Failed);
    const auto Animation = ImportBrowserFile(Clip, Destination, false, 1, Character.Skeleton);
    if (!TestTrue(TEXT("Explicit clip import saves an animation"), Animation.Status == EStatus::Imported && Animation.Animation))
    {
        AddInfo(Animation.Message.ToString());
        return false;
    }
    TestTrue(TEXT("Imported and preview durations agree within one 30 fps frame"),
        FMath::IsNearlyEqual(Duration, Animation.Animation->GetPlayLength(), 1.0 / 30.0 + UE_SMALL_NUMBER));
    TestTrue(TEXT("Imported clip uses the selected skeleton"), Animation.Animation->GetSkeleton() == Character.Skeleton);

    const IAnimationDataModel* Data = Animation.Animation->GetDataModel();
    const FReferenceSkeleton& Ref = Character.Mesh->GetRefSkeleton();
    const auto SampleImported = [&](double Time, TArray<FTransform>& Pose)
    {
        Pose.Reset(Ref.GetNum());
        const FFrameTime Frame = Data->GetFrameRate().AsFrameTime(Time);
        for (int32 Index = 0; Index < Ref.GetNum(); ++Index)
        {
            const FName Bone = Ref.GetBoneName(Index);
            FTransform Local = Data->IsValidBoneTrackName(Bone)
                ? Data->EvaluateBoneTrackTransform(Bone, Frame, EAnimInterpolationType::Linear)
                : Ref.GetRefBonePose()[Index];
            const int32 Parent = Ref.GetParentIndex(Index);
            Pose.Add(Parent == INDEX_NONE ? Local : Local * Pose[Parent]);
        }
    };
    TArray<FTransform> ImportedStart, ImportedMiddle;
    SampleImported(0, ImportedStart);
    SampleImported(Duration * 0.5, ImportedMiddle);
    int32 MovingJoints = 0;
    double MaxDifference = 0;
    for (int32 Index = 0; Index < Start.Num(); ++Index)
    {
        const int32 Imported = Ref.FindBoneIndex(Preview.GetBoneName(Index));
        if (Imported != INDEX_NONE && FVector::Dist(Start[Index], Middle[Index]) > 1)
        {
            ++MovingJoints;
            MaxDifference = FMath::Max(MaxDifference, FVector::Dist(Middle[Index] - Start[Index],
                ImportedMiddle[Imported].GetLocation() - ImportedStart[Imported].GetLocation()));
        }
    }
    TestTrue(TEXT("Several moving joints correspond to imported bone tracks"), MovingJoints >= 3);
    TestTrue(*FString::Printf(TEXT("Preview and imported joint motion agree within 3 cm (max %.3f cm)"), MaxDifference),
        MaxDifference < 3);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMixamoBundledUE4Mannequin, "MixamoImporter.FbxBrowser.BundledUE4Mannequin",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMixamoBundledUE4Mannequin::RunTest(const FString& Parameters)
{
    using namespace MixamoFbxBrowser;
    USkeletalMesh* Mesh = LoadBundledUE4Mannequin();
    if (!TestNotNull(TEXT("The plugin ships SK_Mannequin"), Mesh))
    {
        return false;
    }
    TestTrue(TEXT("Skeleton is bundled in the plugin"),
        Mesh->GetSkeleton() && Mesh->GetSkeleton()->GetPathName().StartsWith(TEXT("/MixamoImporter/")));
    for (const FSkeletalMaterial& Slot : Mesh->GetMaterials())
    {
        TestTrue(TEXT("Material is bundled in the plugin"),
            Slot.MaterialInterface && Slot.MaterialInterface->GetPathName().StartsWith(TEXT("/MixamoImporter/")));
    }

    const FString Filename = FPlatformMisc::GetEnvironmentVariable(TEXT("MIXAMO_TEST_CLIP_A"));
    if (Filename.IsEmpty())
    {
        AddWarning(TEXT("Set MIXAMO_TEST_CLIP_A to verify the mannequin pose."));
        return true;
    }

    FPreview Fbx;
    FText Error;
    FUE4PreviewPose Retarget;
    if (!TestTrue(TEXT("FBX without a mesh"), Fbx.Open(Filename, Error) && !Fbx.HasSkinnedMesh() && !Fbx.GetTakes().IsEmpty())
        || !TestTrue(TEXT("UE4 retargeter initialized directly from FBX"), Retarget.Prepare(Fbx, Mesh)))
    {
        return false;
    }
    TArray<FTransform> Start, Later, ScrubbedBack;
    Retarget.Sample(Fbx, 0, Start);
    Retarget.Sample(Fbx, Fbx.GetTakes()[0].Duration * 0.35, Later);
    Retarget.Sample(Fbx, 0, ScrubbedBack);
    const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
    if (!TestEqual(TEXT("One transform per UE4 mannequin bone"), Start.Num(), Ref.GetNum())
        || !TestEqual(TEXT("Full pose after seeking"), Later.Num(), Start.Num())
        || !TestEqual(TEXT("Full pose after seeking backwards"), ScrubbedBack.Num(), Start.Num()))
    {
        return false;
    }
    for (const FName Name : {FName(TEXT("thigh_l")), FName(TEXT("upperarm_r"))})
    {
        const int32 Index = Ref.FindBoneIndex(Name);
        if (TestTrue(TEXT("Expected UE4 mannequin bone exists"), Ref.IsValidIndex(Index)))
        {
            TestTrue(*FString::Printf(TEXT("Walk rotates %s"), *Name.ToString()),
                Start[Index].GetRotation().AngularDistance(Later[Index].GetRotation()) > 0.02);
            TestTrue(*FString::Printf(TEXT("Seeking restores %s"), *Name.ToString()),
                Start[Index].Equals(ScrubbedBack[Index], 0.01));
        }
    }
    return true;
}

#endif
