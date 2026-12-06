#include "MixamoUE4PreviewPose.h"

#include "MixamoFbxPreview.h"
#include "MixamoRetarget.h"
#include "Engine/SkeletalMesh.h"
#include "ReferenceSkeleton.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/IKRetargetProcessor.h"
#include "UObject/StrongObjectPtr.h"

namespace MixamoFbxBrowser
{
struct FUE4PreviewPose::FState
{
    TStrongObjectPtr<USkeletalMesh> Source;
    TStrongObjectPtr<USkeletalMesh> Target;
    TStrongObjectPtr<UIKRetargeter> Retargeter;
    FIKRetargetProcessor Processor;
    TArray<FTransform> SourcePose;
};

USkeletalMesh* LoadUE4Mannequin()
{
    if (USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/MixamoImporter/UE4_Mannequin/Mesh/SK_Mannequin.SK_Mannequin"), nullptr, LOAD_NoWarn | LOAD_Quiet))
    {
        return Mesh;
    }

    return LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/AnimStarterPack/UE4_Mannequin/Mesh/SK_Mannequin.SK_Mannequin"),
        nullptr, LOAD_NoWarn | LOAD_Quiet);
}

FUE4PreviewPose::FUE4PreviewPose() = default;
FUE4PreviewPose::~FUE4PreviewPose() = default;

bool FUE4PreviewPose::Prepare(const FPreview& Preview, USkeletalMesh* Target)
{
    State.Reset();
    const TArray<int32>& Parents = Preview.GetParents();
    if (!Target || Parents.IsEmpty() || Parents.FindLast(INDEX_NONE) != 0)
    {
        return false;
    }

    TArray<FTransform> RestPose;
    Preview.SampleGlobalPose({}, RestPose);
    auto Candidate = MakeUnique<FState>();
    Candidate->Source.Reset(NewObject<USkeletalMesh>());
    Candidate->Target.Reset(Target);
    {
        TSet<FName> Names;
        FReferenceSkeletonModifier Modifier(Candidate->Source->GetRefSkeleton(), nullptr);
        for (int32 Bone = 0; Bone < Parents.Num(); ++Bone)
        {
            const FName Name = Preview.GetBoneName(Bone);
            if (Name.IsNone() || Names.Contains(Name) || RestPose[Bone].ContainsNaN())
            {
                return false;
            }
            Names.Add(Name);
            const int32 Parent = Parents[Bone];
            const FTransform Local = Parent == INDEX_NONE ? RestPose[Bone] : RestPose[Bone].GetRelativeTransform(RestPose[Parent]);
            Modifier.Add(FMeshBoneInfo(Name, Name.ToString(), Parent), Local);
        }
    }

    Candidate->Retargeter.Reset(NewObject<UIKRetargeter>());
    if (!MixamoRetarget::ConfigureRetargeter(Candidate->Source.Get(), Target, Candidate->Retargeter.Get()).IsEmpty())
    {
        return false;
    }
    FRetargetInitParameters Parameters;
    Parameters.SourceSkeletalMesh = Candidate->Source.Get();
    Parameters.TargetSkeletalMesh = Target;
    Parameters.RetargeterAsset = Candidate->Retargeter.Get();
    Parameters.bSuppressWarnings = true;
    Candidate->Processor.Initialize(Parameters);
    if (!Candidate->Processor.IsInitialized())
    {
        return false;
    }
    State = MoveTemp(Candidate);
    return true;
}

bool FUE4PreviewPose::IsReady() const
{
    return State && State->Processor.IsInitialized();
}

void FUE4PreviewPose::Sample(const FPreview& Preview, double Seconds, TArray<FTransform>& LocalPose)
{
    if (!IsReady())
    {
        LocalPose.Reset();
        return;
    }
    Preview.SampleGlobalPose(Seconds, State->SourcePose);
    if (State->SourcePose.Num() != State->Source->GetRefSkeleton().GetRawBoneNum()
        || State->SourcePose.ContainsByPredicate([](const FTransform& Bone) { return Bone.ContainsNaN(); }))
    {
        LocalPose.Reset();
        return;
    }
    State->Processor.OnPlaybackReset();
    State->Processor.ApplySourceScaleToPose(State->SourcePose);
    FRetargetRunParameters Parameters;
    Parameters.SourceGlobalPose = &State->SourcePose;
    const TArray<FTransform>& Global = State->Processor.RunRetargeter(Parameters);
    const FReferenceSkeleton& TargetRef = State->Target->GetRefSkeleton();
    if (Global.Num() != TargetRef.GetNum())
    {
        LocalPose.Reset();
        return;
    }
    LocalPose.SetNumUninitialized(Global.Num());
    for (int32 Bone = 0; Bone < Global.Num(); ++Bone)
    {
        const int32 Parent = TargetRef.GetParentIndex(Bone);
        LocalPose[Bone] = Parent == INDEX_NONE ? Global[Bone] : Global[Bone].GetRelativeTransform(Global[Parent]);
    }
}
}
