#pragma once

#include "MixamoImport.h"

class SWidget;
class UIKRetargeter;

namespace MixamoRetarget
{
FText ConfigureRetargeter(USkeletalMesh* Source, USkeletalMesh* Target, UIKRetargeter* Retargeter);
TArray<MixamoImport::FResult> RetargetBatch(USkeletalMesh* Source, USkeletalMesh* Target,
    const TArray<UAnimSequence*>& Animations, const FString& Destination);
TSharedRef<SWidget> MakeEditorPanel();
}
