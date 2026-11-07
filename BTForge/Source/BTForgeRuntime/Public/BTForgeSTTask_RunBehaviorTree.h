// Bridge task: the only node the ST layer needs in order to reuse BT Forge's
// Behavior Trees. State machine decides *when*; the BT decides *how*.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/StateTreeTaskBlueprintBase.h"
#include "BTForgeSTTask_RunBehaviorTree.generated.h"

class AAIController;
class UBehaviorTree;
class UBehaviorTreeComponent;

/**
 * Runs a Behavior Tree while the owning state is active.
 *
 * - EnterState: starts the tree on the owner's AIController (or on a
 *   UBehaviorTreeComponent found on the owner) and returns Running.
 * - Tick: returns Succeeded when the tree finishes, Failed if the controller
 *   or tree disappeared.
 * - ExitState: stops the tree unless it already finished.
 */
UCLASS(Blueprintable, DisplayName = "BT Forge: Run Behavior Tree",
	meta = (DisplayName = "BT Forge: Run Behavior Tree"))
class BTFORGERUNTIME_API UBTForgeSTTask_RunBehaviorTree : public UStateTreeTaskBlueprintBase
{
	GENERATED_BODY()

public:
	/** Tree to run. Soft reference so state trees can live in content-only packs. */
	UPROPERTY(EditAnywhere, Category = "BT Forge")
	TSoftObjectPtr<UBehaviorTree> BehaviorTree;

	/** Restart from the beginning if the tree is already running. */
	UPROPERTY(EditAnywhere, Category = "BT Forge")
	bool bRestartIfRunning = false;

	/** Log every start/stop under LogBTForge for verify runs. */
	UPROPERTY(EditAnywhere, Category = "BT Forge")
	bool bLogTransitions = true;

	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) override;

private:
	TWeakObjectPtr<AAIController> CachedController;
	TWeakObjectPtr<UBehaviorTreeComponent> CachedTreeComponent;
	bool bStartedTree = false;
};
