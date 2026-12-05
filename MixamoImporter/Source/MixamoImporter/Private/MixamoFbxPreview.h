#pragma once

#include "CoreMinimal.h"

class SWidget;

namespace MixamoFbxBrowser
{
struct FTake
{
    FString Name;
    double Duration = 0;
};

class FPreview
{
public:
    FPreview();
    ~FPreview();

    bool Open(const FString& Filename, FText& Error);
    bool HasSkinnedMesh() const;
    const TArray<FTake>& GetTakes() const;
    const TArray<int32>& GetParents() const;
    FName GetBoneName(int32 Index) const;
    void SelectTake(int32 Index);
    void Sample(double Seconds, TArray<FVector>& Positions) const;
    void SampleGlobalPose(TOptional<double> Seconds, TArray<FTransform>& Pose) const;

private:
    struct FScene;
    TUniquePtr<FScene> Scene;
};

TSharedRef<SWidget> MakeEditorPanel();
}
