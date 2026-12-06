#pragma once

#include "Containers/Array.h"
#include "Containers/StringView.h"
#include "Containers/UnrealString.h"

namespace MixamoFbxBrowser
{
TArray<FString> ExtractFilenameTags(FStringView Path);
bool MatchesFilename(FStringView Path, FStringView Search, const FString& Tag);
}
