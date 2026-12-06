#include "MixamoFbxBrowserSearch.h"

#include "Misc/Char.h"
#include "Misc/PathViews.h"

namespace MixamoFbxBrowser
{
TArray<FString> ExtractFilenameTags(FStringView Path)
{
    const FStringView Name = FPathViews::GetBaseFilename(Path);
    TArray<FString> Tags;
    int32 Start = 0;
    const auto AddWord = [&](int32 End)
    {
        if (End - Start > 1)
        {
            Tags.AddUnique(FString(Name.Mid(Start, End - Start)).ToLower());
        }
    };

    for (int32 Index = 0; Index < Name.Len(); ++Index)
    {
        if (!FChar::IsAlpha(Name[Index]))
        {
            AddWord(Index);
            Start = Index + 1;
            continue;
        }

        // Split both idleTurn and IKTurn at the start of Turn.
        if (Index > Start && FChar::IsUpper(Name[Index])
            && (FChar::IsLower(Name[Index - 1]) || (Name.IsValidIndex(Index + 1) && FChar::IsLower(Name[Index + 1]))))
        {
            AddWord(Index);
            Start = Index;
        }
    }

    AddWord(Name.Len());
    return Tags;
}

bool MatchesFilename(FStringView Path, FStringView Search, const FString& Tag)
{
    const FStringView Query = Search.TrimStartAndEnd();
    return (Query.IsEmpty() || FPathViews::GetBaseFilename(Path).Contains(Query, ESearchCase::IgnoreCase))
        && (Tag.IsEmpty() || ExtractFilenameTags(Path).Contains(Tag));
}
}
