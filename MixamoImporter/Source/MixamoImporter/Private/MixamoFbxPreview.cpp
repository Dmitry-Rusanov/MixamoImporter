#include "MixamoFbxPreview.h"

#include "Misc/Paths.h"

THIRD_PARTY_INCLUDES_START
#include <fbxsdk.h>
THIRD_PARTY_INCLUDES_END

#define LOCTEXT_NAMESPACE "MixamoFbxPreview"

namespace MixamoFbxBrowser
{
struct FPreview::FScene
{
    ~FScene()
    {
        if (Manager)
        {
            Manager->Destroy();
        }
    }

    void ReadHierarchy(FbxNode* Node, int32 Parent)
    {
        if (FbxMesh* Mesh = Node->GetMesh())
        {
            bHasSkinnedMesh |= Mesh->GetDeformerCount(FbxDeformer::eSkin) > 0;
        }

        if (Node->GetSkeleton())
        {
            Parent = Parents.Add(Parent);
            Bones.Add(Node);
        }
        for (int32 Index = 0; Index < Node->GetChildCount(); ++Index)
        {
            ReadHierarchy(Node->GetChild(Index), Parent);
        }
    }

    void ReadTakes()
    {
        for (int32 Index = 0; Index < Data->GetSrcObjectCount<FbxAnimStack>(); ++Index)
        {
            FbxAnimStack* Stack = Data->GetSrcObject<FbxAnimStack>(Index);
            FbxTime FirstKey = FBXSDK_TIME_INFINITE;
            FbxTime LastKey = FBXSDK_TIME_MINUS_INFINITE;
            for (int32 Layer = 0; Layer < Stack->GetMemberCount<FbxAnimLayer>(); ++Layer)
            {
                FbxAnimLayer* AnimationLayer = Stack->GetMember<FbxAnimLayer>(Layer);
                for (FbxNode* Bone : Bones)
                {
                    for (auto* Transform : {&Bone->LclTranslation, &Bone->LclRotation, &Bone->LclScaling})
                    {
                        for (const char* Axis : {FBXSDK_CURVENODE_COMPONENT_X, FBXSDK_CURVENODE_COMPONENT_Y, FBXSDK_CURVENODE_COMPONENT_Z})
                        {
                            FbxAnimCurve* Curve = Transform->GetCurve(AnimationLayer, Axis, false);
                            if (Curve && Curve->KeyGetCount() > 0)
                            {
                                FirstKey = FMath::Min(FirstKey, Curve->KeyGetTime(0));
                                LastKey = FMath::Max(LastKey, Curve->KeyGetTime(Curve->KeyGetCount() - 1));
                            }
                        }
                    }
                }
            }

            if (LastKey < FirstKey)
            {
                continue;
            }
            FbxTimeSpan Range = Stack->GetLocalTimeSpan();
            if (Range.GetStop() <= Range.GetStart())
            {
                Range.Set(FirstKey, LastKey);
            }
            const double Duration = Range.GetStop().GetSecondDouble() - Range.GetStart().GetSecondDouble();
            if (FMath::IsFinite(Duration) && Duration > 0)
            {
                Ranges.Add(Range);
                Stacks.Add(Stack);
                Takes.Add({UTF8_TO_TCHAR(Stack->GetName()), Duration});
            }
        }
    }

    FbxTime GetSampleTime(TOptional<double> Seconds) const
    {
        if (!Seconds.IsSet() || CurrentTake == INDEX_NONE)
        {
            return FBXSDK_TIME_INFINITE;
        }

        FbxTime Offset;
        Offset.SetSecondDouble(FMath::Clamp(Seconds.GetValue(), 0.0, Takes[CurrentTake].Duration));
        return Ranges[CurrentTake].GetStart() + Offset;
    }

    FbxManager* Manager = nullptr;
    FbxScene* Data = nullptr;
    TArray<FbxNode*> Bones;
    TArray<int32> Parents;
    TArray<FbxAnimStack*> Stacks;
    TArray<FbxTimeSpan> Ranges;
    TArray<FTake> Takes;
    int32 CurrentTake = INDEX_NONE;
    bool bHasSkinnedMesh = false;
};

FPreview::FPreview() = default;
FPreview::~FPreview() = default;

bool FPreview::Open(const FString& Filename, FText& Error)
{
    Scene.Reset();
    Error = FText::GetEmpty();
    if (Filename.IsEmpty())
    {
        return false;
    }
    auto Loaded = MakeUnique<FScene>();
    Loaded->Manager = FbxManager::Create();
    if (!Loaded->Manager)
    {
        Error = LOCTEXT("SdkUnavailable", "Could not initialize the FBX SDK.");
        return false;
    }

    FbxIOSettings* Settings = FbxIOSettings::Create(Loaded->Manager, IOSROOT);
    Settings->SetBoolProp(IMP_FBX_EXTRACT_EMBEDDED_DATA, false);
    Loaded->Manager->SetIOSettings(Settings);
    Loaded->Data = FbxScene::Create(Loaded->Manager, "Preview");
    FbxImporter* Importer = FbxImporter::Create(Loaded->Manager, "Preview");
    const FString AbsolutePath = FPaths::ConvertRelativePathToFull(Filename);
    if (!Importer->Initialize(TCHAR_TO_UTF8(*AbsolutePath), -1, Settings)
        || !Importer->IsFBX() || !Importer->Import(Loaded->Data))
    {
        Error = FText::Format(LOCTEXT("ReadError", "Could not read the FBX file. {0}"),
            FText::FromString(UTF8_TO_TCHAR(Importer->GetStatus().GetErrorString())));
        return false;
    }
    Importer->Destroy();

    // Match the default Interchange conversion before reflecting Y in Sample.
    const FbxAxisSystem ImportAxis(FbxAxisSystem::eZAxis,
        static_cast<FbxAxisSystem::EFrontVector>(-FbxAxisSystem::eParityOdd), FbxAxisSystem::eRightHanded);
    if (Loaded->Data->GetGlobalSettings().GetAxisSystem() != ImportAxis)
    {
        FbxRootNodeUtility::RemoveAllFbxRoots(Loaded->Data);
        ImportAxis.ConvertScene(Loaded->Data);
    }
    if (Loaded->Data->GetGlobalSettings().GetSystemUnit() != FbxSystemUnit::cm)
    {
        FbxSystemUnit::cm.ConvertScene(Loaded->Data);
    }

    Loaded->ReadHierarchy(Loaded->Data->GetRootNode(), INDEX_NONE);
    if (Loaded->Bones.IsEmpty())
    {
        Error = LOCTEXT("NoBones", "No bones were found in the FBX file for preview.");
        return false;
    }
    Loaded->ReadTakes();
    Scene = MoveTemp(Loaded);
    SelectTake(0);
    return true;
}

bool FPreview::HasSkinnedMesh() const
{
    return Scene && Scene->bHasSkinnedMesh;
}

const TArray<FTake>& FPreview::GetTakes() const
{
    static const TArray<FTake> Empty;
    return Scene ? Scene->Takes : Empty;
}

const TArray<int32>& FPreview::GetParents() const
{
    static const TArray<int32> Empty;
    return Scene ? Scene->Parents : Empty;
}

FName FPreview::GetBoneName(int32 Index) const
{
    if (!Scene || !Scene->Bones.IsValidIndex(Index))
    {
        return NAME_None;
    }
    const FString Name(UTF8_TO_TCHAR(Scene->Bones[Index]->GetName()));
    int32 NamespaceEnd = INDEX_NONE;
    Name.FindLastChar(TEXT(':'), NamespaceEnd);
    return FName(*Name + (NamespaceEnd + 1));
}

void FPreview::SelectTake(int32 Index)
{
    if (Scene && Scene->Stacks.IsValidIndex(Index))
    {
        Scene->CurrentTake = Index;
        Scene->Data->SetCurrentAnimationStack(Scene->Stacks[Index]);
        Scene->Data->GetAnimationEvaluator()->Reset();
    }
}

void FPreview::Sample(double Seconds, TArray<FVector>& Positions) const
{
    Positions.Reset();
    if (!Scene)
    {
        return;
    }

    const FbxTime Time = Scene->GetSampleTime(Seconds);
    Positions.Reserve(Scene->Bones.Num());
    for (FbxNode* Bone : Scene->Bones)
    {
        const FbxVector4 Point = Bone->EvaluateGlobalTransform(Time).GetT();
        Positions.Emplace(Point[0], -Point[1], Point[2]);
    }
}

void FPreview::SampleGlobalPose(TOptional<double> Seconds, TArray<FTransform>& Pose) const
{
    Pose.Reset();
    if (!Scene)
    {
        return;
    }

    const FbxTime Time = Scene->GetSampleTime(Seconds);
    Pose.Reserve(Scene->Bones.Num());
    for (FbxNode* Bone : Scene->Bones)
    {
        const FbxAMatrix& Matrix = Bone->EvaluateGlobalTransform(Time);
        const FbxVector4 Point = Matrix.GetT();
        const FbxQuaternion Rotation = Matrix.GetQ();
        // Global translation already contains the effects of inherited FBX scale.
        // IK Retargeter expects centimeter poses and unit scale on every joint.
        Pose.Emplace(FQuat(Rotation[0], -Rotation[1], Rotation[2], -Rotation[3]).GetNormalized(),
            FVector(Point[0], -Point[1], Point[2]));
    }
}
}

#undef LOCTEXT_NAMESPACE
