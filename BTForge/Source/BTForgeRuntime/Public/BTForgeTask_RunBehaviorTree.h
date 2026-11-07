// Struct-based StateTree task: runs a Behavior Tree while the state is active.
// Struct form so BTForgeStateTreeLibrary can instantiate it from JSON at build time.

#pragma once

#include "CoreMinimal.h"
#include "StateTreeTaskBase.h"
#include "BTForgeTask_RunBehaviorTree.generated.h"

class AAIController;
class UBehaviorTree;
class UBehaviorTreeComponent;

USTRUCT()
struct FBTForgeRunBehaviorTreeInstanceData
{
	GENERATED_BODY()

	/** Tree to run for this state. */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	TSoftObjectPtr<UBehaviorTree> BehaviorTree;

	/** Restart from the beginning if the tree is already running. */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	bool bRestartIfRunning = false;

	/** Log start/stop under LogBTForge for verify runs. */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	bool bLogTransitions = true;

	// Runtime-only state: Transient so it never lands in the asset's instance data
	// (a saved AAIController reference would dangle on the next editor session).
	UPROPERTY(Transient)
	TObjectPtr<AAIController> Controller = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UBehaviorTreeComponent> TreeComponent = nullptr;

	UPROPERTY(Transient)
	bool bStartedTree = false;

	/** True when the tree finished on its own; false when ExitState had to stop it.
	 *  Exposing this to the state tree itself needs an output binding (see roadmap #9). */
	UPROPERTY(Transient)
	bool bTreeCompletedNaturally = false;
};

USTRUCT(meta = (DisplayName = "BT Forge: Run Behavior Tree"))
struct BTFORGERUNTIME_API FBTForgeTask_RunBehaviorTree : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FBTForgeRunBehaviorTreeInstanceData;

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};
