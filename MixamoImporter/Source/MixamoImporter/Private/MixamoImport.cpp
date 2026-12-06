#include "MixamoImport.h"

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/SkeletalMesh.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "InterchangeGenericAnimationPipeline.h"
#include "InterchangeGenericAssetsPipeline.h"
#include "InterchangeGenericAssetsPipelineSharedSettings.h"
#include "InterchangeGenericMaterialPipeline.h"
#include "InterchangeGenericMeshPipeline.h"
#include "InterchangeGenericTexturePipeline.h"
#include "InterchangeManager.h"
#include "InterchangeResult.h"
#include "InterchangeResultsContainer.h"
#include "InterchangeSourceData.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "ObjectTools.h"
#include "UObject/StrongObjectPtr.h"

#define LOCTEXT_NAMESPACE "MixamoImport"

namespace MixamoImport
{
namespace
{
FResult ImportFbx(const FString& Filename, FString Destination, bool bAnimationOnly, USkeleton* Skeleton,
    int32 BrowserTakeCount = INDEX_NONE)
{
    FResult Result;
    const bool bImportAnimations = BrowserTakeCount == INDEX_NONE ? bAnimationOnly : BrowserTakeCount > 0;
    if (bAnimationOnly && !IsValid(Skeleton))
    {
        Result.Message = LOCTEXT("MissingSkeleton", "Select a skeleton to import animations.");
        return Result;
    }

    if (!FPaths::GetExtension(Filename).Equals(TEXT("fbx"), ESearchCase::IgnoreCase)
        || !IFileManager::Get().FileExists(*Filename))
    {
        Result.Message = LOCTEXT("InvalidFbx", "Select an existing FBX file.");
        return Result;
    }

    Destination.TrimStartAndEndInline();
    while (Destination.RemoveFromEnd(TEXT("/"))) {}
    const FString AssetName = ObjectTools::SanitizeObjectName(FPaths::GetBaseFilename(Filename));
    const FString PackageName = Destination / AssetName;
    if ((Destination != TEXT("/Game") && !Destination.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
        || AssetName.IsEmpty() || !FPackageName::IsValidLongPackageName(PackageName))
    {
        Result.Message = LOCTEXT("InvalidDestination", "Enter a valid project folder, such as /Game/AnimConverted.");
        return Result;
    }

    IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
    TArray<FAssetData> ExistingAssets;
    Registry.GetAssetsByPackageName(FName(*PackageName), ExistingAssets);
    if (!ExistingAssets.IsEmpty()
        || FPackageName::DoesPackageExist(PackageName))
    {
        Result.Status = EStatus::Skipped;
        Result.Message = FText::Format(LOCTEXT("ExistingAsset", "An asset with this name already exists: {0}"), FText::FromString(PackageName));
        return Result;
    }
    if (BrowserTakeCount > 1)
    {
        // Interchange names multi-take animations individually. Reserve a folder for the batch.
        Destination = PackageName;
        Registry.GetAssetsByPath(FName(*Destination), ExistingAssets, true);
        FString DirectoryOnDisk;
        TArray<FString> ExistingFiles;
        if (FPackageName::TryConvertLongPackageNameToFilename(Destination, DirectoryOnDisk))
        {
            IFileManager::Get().FindFilesRecursive(ExistingFiles, *DirectoryOnDisk, TEXT("*.uasset"), true, false);
        }
        if (!ExistingAssets.IsEmpty() || !ExistingFiles.IsEmpty())
        {
            Result.Status = EStatus::Skipped;
            Result.Message = FText::Format(LOCTEXT("ExistingBatch", "The clip folder already contains assets: {0}"),
                FText::FromString(Destination));
            return Result;
        }
    }

    const TStrongObjectPtr<UInterchangeGenericAssetsPipeline> Pipeline(
        NewObject<UInterchangeGenericAssetsPipeline>(GetTransientPackage()));
    Pipeline->bUseSourceNameForAsset = false;
    Pipeline->AssetName = AssetName;

    auto& Settings = *Pipeline->CommonSkeletalMeshesAndAnimationsProperties;
    Settings.bImportOnlyAnimations = bAnimationOnly;
    Settings.bTryAutoSelectSkeleton = false;
    Settings.Skeleton = Skeleton;

    Pipeline->MeshPipeline->bImportStaticMeshes = false;
    Pipeline->MeshPipeline->bImportSkeletalMeshes = !bAnimationOnly;
    Pipeline->MeshPipeline->bUpdateSkeletonReferencePose = false;
    Pipeline->AnimationPipeline->bImportAnimations = bImportAnimations;
    if (BrowserTakeCount != INDEX_NONE)
    {
        Pipeline->AnimationPipeline->AnimationRange = EInterchangeAnimationRange::Timeline;
    }
    Pipeline->MaterialPipeline->bImportMaterials = !bAnimationOnly;
    Pipeline->MaterialPipeline->TexturePipeline->bImportTextures = !bAnimationOnly;

    FImportAssetParameters Parameters;
    Parameters.bIsAutomated = true;
    Parameters.bReplaceExisting = false;
    Parameters.DestinationName = AssetName;
    Parameters.OverridePipelines.Add(FSoftObjectPath(Pipeline.Get()));

    const TStrongObjectPtr<UInterchangeSourceData> Source(
        UInterchangeManager::CreateSourceData(FPaths::ConvertRelativePathToFull(Filename)));
    auto Job = UInterchangeManager::GetInterchangeManager().ImportAssetAsync(Destination, Source.Get(), Parameters);
    Job->WaitUntilDone(true);

    TArray<UPackage*> Packages;
    bool bAnimationSkeletonMatches = true;
    int32 ImportedAnimations = 0;
    for (UObject* Asset : Job->GetImportedObjects())
    {
        if (!IsValid(Asset))
        {
            continue;
        }

        Packages.AddUnique(Asset->GetOutermost());
        Result.ObjectPaths.Add(Asset->GetPathName());
        if (USkeletalMesh* Mesh = Cast<USkeletalMesh>(Asset))
        {
            Result.Mesh = Mesh;
            Result.Skeleton = Mesh->GetSkeleton();
        }

        if (UAnimSequence* Animation = Cast<UAnimSequence>(Asset))
        {
            ++ImportedAnimations;
            Result.Animation = Animation;
            bAnimationSkeletonMatches &= !bAnimationOnly || Animation->GetSkeleton() == Skeleton;
        }
    }

    TArray<FString> Diagnostics;
    bool bHasErrors = false;
    if (const UInterchangeResultsContainer* Messages = Job->GetResults())
    {
        for (const UInterchangeResult* Entry : Messages->GetResults())
        {
            if (Entry && Entry->GetResultType() != EInterchangeResultType::Success)
            {
                bHasErrors |= Entry->GetResultType() == EInterchangeResultType::Error;
                if (!Entry->GetText().IsEmpty())
                {
                    Diagnostics.AddUnique(Entry->GetText().ToString());
                }
            }
        }
    }

    const bool bExpectedAssets = bAnimationOnly
        ? Result.Animation && bAnimationSkeletonMatches
            && (BrowserTakeCount == INDEX_NONE ? Result.ObjectPaths.Num() == 1 : ImportedAnimations >= BrowserTakeCount)
        : Result.Mesh && Result.Skeleton && (!bImportAnimations || ImportedAnimations >= BrowserTakeCount);
    if (bExpectedAssets && !bHasErrors)
    {
        if (UEditorLoadingAndSavingUtils::SavePackages(Packages, true))
        {
            Result.Status = EStatus::Imported;
            Result.Message = LOCTEXT("Imported", "Import complete. Assets saved.");
        }
        else
        {
            Result.Message = LOCTEXT("SaveFailed", "Assets were created, but saving failed. Check the Output Log.");
        }
    }
    else
    {
        Result.Message = Result.ObjectPaths.IsEmpty()
            ? LOCTEXT("ImportFailed", "Interchange did not create the expected assets.")
            : LOCTEXT("PartialImport", "Import encountered an error. Check the report for the assets that were created.");
    }

    if (!Diagnostics.IsEmpty())
    {
        Result.Message = FText::FromString(Result.Message.ToString() + TEXT("\n") + FString::Join(Diagnostics, TEXT("\n")));
    }
    return Result;
}
}

FResult ImportCharacter(const FString& Filename, const FString& Destination)
{
    return ImportFbx(Filename, Destination, false, nullptr);
}

FResult ImportAnimation(const FString& Filename, const FString& Destination, USkeleton* Skeleton)
{
    return ImportFbx(Filename, Destination, true, Skeleton);
}

FResult ImportBrowserFile(const FString& Filename, const FString& Destination, bool bHasSkinnedMesh,
    int32 TakeCount, USkeleton* Skeleton)
{
    return ImportFbx(Filename, Destination, !bHasSkinnedMesh, bHasSkinnedMesh ? nullptr : Skeleton, TakeCount);
}
}
#undef LOCTEXT_NAMESPACE
