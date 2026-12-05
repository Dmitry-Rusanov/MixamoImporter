#pragma once

#include "CoreMinimal.h"

class USkeletalMesh;

namespace MixamoFbxBrowser
{
class FPreview;

USkeletalMesh* LoadBundledUE4Mannequin();

class FUE4PreviewPose
{
public:
    FUE4PreviewPose();
    ~FUE4PreviewPose();

    bool Prepare(const FPreview& Preview, USkeletalMesh* Target);
    bool IsReady() const;
    void Sample(const FPreview& Preview, double Seconds, TArray<FTransform>& LocalPose);

private:
    struct FState;
    TUniquePtr<FState> State;
};
}
