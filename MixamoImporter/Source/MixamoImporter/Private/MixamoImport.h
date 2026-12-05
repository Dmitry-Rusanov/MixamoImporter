#pragma once

#include "CoreMinimal.h"

class UAnimSequence;
class USkeletalMesh;
class USkeleton;

namespace MixamoImport
{
enum class EStatus : uint8
{
    Failed,
    Skipped,
    Imported
};

struct FResult
{
    EStatus Status = EStatus::Failed;
    FText Message;
    TArray<FString> ObjectPaths;
    USkeletalMesh* Mesh = nullptr;
    USkeleton* Skeleton = nullptr;
    UAnimSequence* Animation = nullptr;
};

FResult ImportCharacter(const FString& Filename, const FString& Destination);
FResult ImportAnimation(const FString& Filename, const FString& Destination, USkeleton* Skeleton);
FResult ImportBrowserFile(const FString& Filename, const FString& Destination, bool bHasSkinnedMesh,
    int32 TakeCount, USkeleton* Skeleton);
}
