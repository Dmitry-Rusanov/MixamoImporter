#include "MixamoRetarget.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/IKRetargetChainMapping.h"
#include "Retargeter/RetargetOps/FKChainsOp.h"
#include "RetargetEditor/IKRetargeterController.h"
#include "UObject/StrongObjectPtr.h"
#include "HAL/PlatformMisc.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMixamoRetargetMannequins, "MixamoImporter.Retarget.Mannequins",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMixamoRetargetMannequins::RunTest(const FString& Parameters)
{
    using namespace MixamoImport;
    const auto LoadFixture = [](const TCHAR* Variable) -> UObject*
    {
        const FString Path = FPlatformMisc::GetEnvironmentVariable(Variable);
        return Path.IsEmpty() ? nullptr : FSoftObjectPath(Path).TryLoad();
    };

    USkeletalMesh* Source = Cast<USkeletalMesh>(LoadFixture(TEXT("MIXAMO_TEST_RETARGET_MESH")));
    USkeletalMesh* Manny = Cast<USkeletalMesh>(LoadFixture(TEXT("MIXAMO_TEST_RETARGET_MANNY")));
    USkeletalMesh* Quinn = Cast<USkeletalMesh>(LoadFixture(TEXT("MIXAMO_TEST_RETARGET_QUINN")));
    UAnimSequence* First = Cast<UAnimSequence>(LoadFixture(TEXT("MIXAMO_TEST_RETARGET_WALK_A")));
    UAnimSequence* Second = Cast<UAnimSequence>(LoadFixture(TEXT("MIXAMO_TEST_RETARGET_WALK_B")));

    if (!Source || !Manny || !Quinn || !First || !Second)
    {
        AddWarning(TEXT("Retarget fixtures unavailable. Use the MIXAMO_TEST_RETARGET_* variables listed in README."));
        return true;
    }

    const FString Destination = TEXT("/Game/MixamoRetargetTest_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
    const TArray<UAnimSequence*> Animations{First, Second};

    for (USkeletalMesh* Target : {Manny, Quinn})
    {
        const auto Results = MixamoRetarget::RetargetBatch(Source, Target, Animations, Destination);
        if (!TestEqual(TEXT("One result per input"), Results.Num(), Animations.Num()))
        {
            return false;
        }
        for (int32 Index = 0; Index < Results.Num(); ++Index)
        {
            const FResult& Result = Results[Index];
            if (!TestTrue(*FString::Printf(TEXT("%s: %s"), *Target->GetName(), *Result.Message.ToString()),
                Result.Status == EStatus::Imported) || !TestNotNull(TEXT("New animation"), Result.Animation))
            {
                return false;
            }

            TestTrue(TEXT("Original retains its source skeleton"), Animations[Index]->GetSkeleton() == Source->GetSkeleton());
            TestFalse(TEXT("Original package remains clean"), Animations[Index]->GetOutermost()->IsDirty());
            TestTrue(TEXT("Output is a separate animation on the target skeleton"),
                Result.Animation != Animations[Index] && Result.Animation->GetSkeleton() == Target->GetSkeleton());
            TestTrue(TEXT("Animation is saved"), FPackageName::DoesPackageExist(Result.Animation->GetOutermost()->GetName()));
            TestTrue(TEXT("Original duration is preserved"),
                FMath::IsNearlyEqual(Result.Animation->GetPlayLength(), Animations[Index]->GetPlayLength(), 0.04));

            const IAnimationDataModel* Model = Result.Animation->GetDataModel();
            for (const FName Bone : {FName(TEXT("thigh_l")), FName(TEXT("upperarm_r"))})
            {
                if (!TestTrue(*FString::Printf(TEXT("Output has track %s"), *Bone.ToString()), Model->IsValidBoneTrackName(Bone)))
                {
                    continue;
                }
                TArray<FTransform> Keys;
                Model->GetBoneTrackTransforms(Bone, Keys);
                TestTrue(*FString::Printf(TEXT("%s rotates over the walk cycle"), *Bone.ToString()),
                    !Keys.IsEmpty() && Keys.ContainsByPredicate([&Keys](const FTransform& Key)
                    {
                        return Key.GetRotation().AngularDistance(Keys[0].GetRotation()) > 0.02;
                    }));
            }
        }

        const auto Repeated = MixamoRetarget::RetargetBatch(Source, Target, {First, Results[0].Animation}, Destination);
        TestTrue(TEXT("Repeated output is skipped and mismatched input fails"),
            Repeated.Num() == 2 && Repeated[0].Status == EStatus::Skipped && Repeated[1].Status == EStatus::Failed);
    }
    TStrongObjectPtr<UIKRetargeter> Profile(NewObject<UIKRetargeter>());
    if (!TestTrue(TEXT("Prepare a custom profile"), MixamoRetarget::ConfigureRetargeter(Source, Manny, Profile.Get()).IsEmpty()))
    {
        return false;
    }
    FText Report;
    const auto Custom = MixamoRetarget::RetargetBatch(Source, Manny, {First}, Destination / TEXT("Custom"), Profile.Get(), &Report);
    TestTrue(TEXT("Custom profile produces an animation and chain report"), Custom[0].Status == EStatus::Imported && Report.ToString().Contains(TEXT("LeftLeg")));
    TestFalse(TEXT("Profile rejects swapped source and target"), MixamoRetarget::CheckChains(Manny, Source, Profile.Get(), Report).IsEmpty());
    auto* FK = Profile->GetFirstRetargetOpOfType<FIKRetargetFKChainsOp>();
    auto* Leg = FK ? FK->Settings.ChainsToRetarget.FindByPredicate([](const FRetargetFKChainSettings& Chain)
    {
        return Chain.TargetChainName == TEXT("LeftLeg");
    }) : nullptr;
    if (!TestNotNull(TEXT("Profile has a leg FK setting"), Leg))
    {
        return false;
    }
    Leg->EnableFK = false;
    TestFalse(TEXT("Disabled leg FK prevents full-body export"), MixamoRetarget::CheckChains(Source, Manny, Profile.Get(), Report).IsEmpty());
    Leg->EnableFK = true;
    auto* Mapping = FK->GetChainMapping();
    const FName OriginalLeg = Mapping->GetChainMappedTo(TEXT("LeftLeg"), ERetargetSourceOrTarget::Target);
    Mapping->SetChainMapping(TEXT("LeftLeg"), TEXT("MissingSourceChain"));
    TestFalse(TEXT("Stale source chain prevents export"), MixamoRetarget::CheckChains(Source, Manny, Profile.Get(), Report).IsEmpty());
    TestTrue(TEXT("Stale chain diagnostic"), Report.ToString().Contains(TEXT("MissingSourceChain")));
    Mapping->SetChainMapping(TEXT("LeftLeg"), OriginalLeg);
    UIKRetargeterController::GetController(Profile.Get())->SetSourceChain(NAME_None, TEXT("LeftLeg"));
    const auto Partial = MixamoRetarget::RetargetBatch(Source, Manny, {First}, Destination / TEXT("Partial"), Profile.Get(), &Report);
    TestTrue(TEXT("Missing leg prevents output"), Partial[0].Status == EStatus::Failed && Partial[0].ObjectPaths.IsEmpty() && Report.ToString().Contains(TEXT("LeftLeg")));
    return true;
}
#endif
