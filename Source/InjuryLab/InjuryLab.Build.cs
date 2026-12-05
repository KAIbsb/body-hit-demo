using UnrealBuildTool;
public class InjuryLab : ModuleRules
{
    public InjuryLab(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "UMG", "AnimGraphRuntime" });
        PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore", "ImageWrapper", "DeveloperSettings" });
        if (Target.bBuildEditor)
        {
            // 动画图节点的编辑器部分：UAnimGraphNode_* 和 FAnimNode_SkeletalControlBase 都在 AnimGraph 模块里。
            // 节点类放在本模块（见 AnimGraphNode_HitReaction.h），所以这些依赖必须带上。
            PrivateDependencyModuleNames.AddRange(new string[] { "AnimGraph", "BlueprintGraph", "UnrealEd" });
        }
    }
}