#pragma once

#include "MixamoImport.h"

class SWidget;
class UIKRetargeter;

namespace MixamoRetarget
{
FText ConfigureRetargeter(USkeletalMesh* Source, USkeletalMesh* Target, UIKRetargeter* Retargeter);
FText CheckChains(USkeletalMesh* Source, USkeletalMesh* Target, UIKRetargeter* Retargeter, FText& Report);
TArray<MixamoImport::FResult> RetargetBatch(USkeletalMesh* Source, USkeletalMesh* Target,
    const TArray<UAnimSequence*>& Animations, const FString& Destination, UIKRetargeter* Profile = nullptr, FText* ChainReport = nullptr);
TSharedRef<SWidget> MakeEditorPanel();
}
