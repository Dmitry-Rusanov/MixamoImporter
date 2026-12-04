#pragma once

#include "MixamoImport.h"

class SWidget;

namespace MixamoRetarget
{
TArray<MixamoImport::FResult> RetargetBatch(USkeletalMesh* Source, USkeletalMesh* Target,
    const TArray<UAnimSequence*>& Animations, const FString& Destination);
TSharedRef<SWidget> MakeEditorPanel();
}
