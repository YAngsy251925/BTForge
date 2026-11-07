#include "BTForgeTask_RunBehaviorTree.h"

#include "AIController.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "GameFramework/Pawn.h"
#include "StateTreeExecutionContext.h"
#include "BTForgeBehaviorNodes.h" // LogBTForge

namespace
{
	AAIController* ResolveController(UObject* Owner)
	{
		if (!Owner)
		{
			return nullptr;
		}
		if (AAIController* AsController = Cast<AAIController>(Owner))
		{
			return AsController;
		}
		if (APawn* AsPawn = Cast<APawn>(Owner))
		{
			return Cast<AAIController>(AsPawn->GetController());
		}
		return nullptr;
	}
}

EStateTreeRunStatus FBTForgeTask_RunBehaviorTree::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);

	UBehaviorTree* Tree = Data.BehaviorTree.LoadSynchronous();
	if (!Tree)
	{
		UE_LOG(LogBTForge, Warning, TEXT("BTForgeTask_RunBehaviorTree: no BehaviorTree assigned"));
		return EStateTreeRunStatus::Failed;
	}

	AAIController* Controller = ResolveController(Context.GetOwner());
	if (!Controller)
	{
		UE_LOG(LogBTForge, Warning, TEXT("BTForgeTask_RunBehaviorTree: owner is not an AIController/Pawn"));
		return EStateTreeRunStatus::Failed;
	}

	UBehaviorTreeComponent* TreeComponent = Cast<UBehaviorTreeComponent>(Controller->GetBrainComponent());
	if (!TreeComponent)
	{
		UE_LOG(LogBTForge, Warning, TEXT("BTForgeTask_RunBehaviorTree: controller has no BehaviorTreeComponent"));
		return EStateTreeRunStatus::Failed;
	}

	Data.Controller = Controller;
	Data.TreeComponent = TreeComponent;

	if (TreeComponent->IsRunning() && !Data.bRestartIfRunning)
	{
		Data.bStartedTree = false;
		return EStateTreeRunStatus::Running;
	}

	Controller->RunBehaviorTree(Tree);
	Data.bStartedTree = true;

	if (Data.bLogTransitions)
	{
		UE_LOG(LogBTForge, Log, TEXT("BTForgeTask_RunBehaviorTree: started %s on %s"),
			*Tree->GetName(), *Controller->GetName());
	}
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FBTForgeTask_RunBehaviorTree::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!Data.TreeComponent)
	{
		return EStateTreeRunStatus::Failed;
	}
	if (Data.TreeComponent->IsRunning())
	{
		return EStateTreeRunStatus::Running;
	}
	// The tree stopped without ExitState asking for it: it completed. The success of
	// the tree itself is not exposed by UBehaviorTreeComponent, so the state tree can
	// only branch on "finished" here - a full outcome needs an output binding.
	Data.bTreeCompletedNaturally = true;
	if (Data.bLogTransitions)
	{
		UE_LOG(LogBTForge, Log, TEXT("BTForgeTask_RunBehaviorTree: tree finished naturally"));
	}
	return EStateTreeRunStatus::Succeeded;
}

void FBTForgeTask_RunBehaviorTree::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (Data.bStartedTree && Data.TreeComponent && Data.TreeComponent->IsRunning())
	{
		Data.TreeComponent->StopTree(EBTStopMode::Safe);
		Data.bTreeCompletedNaturally = false;
		if (Data.bLogTransitions)
		{
			UE_LOG(LogBTForge, Log, TEXT("BTForgeTask_RunBehaviorTree: stopped tree on exit"));
		}
	}
	Data.bStartedTree = false;
	Data.Controller = nullptr;
	Data.TreeComponent = nullptr;
}
