using UnrealBuildTool;

public class BTForgeMCP : ModuleRules
{
	public BTForgeMCP(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"BTForgeCore",
			// StateTree tools (build_state_tree / validate_state_tree /
			// get_state_tree_catalog) are thin wrappers over this editor module.
			"BTForgeStateTree"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"CoreUObject",
			"Engine",
			"HTTPServer",
			"Json"
		});
	}
}
