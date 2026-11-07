#include "BTForgeSTTask_RunBehaviorTree.h"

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

EStateTreeRunStatus UBTForgeSTTask_RunBehaviorTree::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition)
{
	UBehaviorTree* Tree = BehaviorTree.LoadSynchronous();
	if (!Tree)
	{
		UE_LOG(LogBTForge, Warning, TEXT("BTForgeSTTask_RunBehaviorTree: no BehaviorTree assigned"));
		return EStateTreeRunStatus::Failed;
	}

	AAIController* Controller = ResolveController(Context.GetOwner());
	if (!Controller)
	{
		UE_LOG(LogBTForge, Warning, TEXT("BTForgeSTTask_RunBehaviorTree: owner is not an AIController/Pawn"));
		return EStateTreeRunStatus::Failed;
	}

	UBehaviorTreeComponent* TreeComponent = Cast<UBehaviorTreeComponent>(Controller->GetBrainComponent());
	if (!TreeComponent)
	{
		UE_LOG(LogBTForge, Warning, TEXT("BTForgeSTTask_RunBehaviorTree: controller has no BehaviorTreeComponent"));
		return EStateTreeRunStatus::Failed;
	}

	if (TreeComponent->IsRunning() && !bRestartIfRunning)
	{
		CachedController = Controller;
		CachedTreeComponent = TreeComponent;
		bStartedTree = false;
		return EStateTreeRunStatus::Running;
	}

	Controller->RunBehaviorTree(Tree);
	CachedController = Controller;
	CachedTreeComponent = TreeComponent;
	bStartedTree = true;

	if (bLogTransitions)
	{
		UE_LOG(LogBTForge, Log, TEXT("BTForgeSTTask_RunBehaviorTree: started %s on %s"),
			*Tree->GetName(), *Controller->GetName());
	}
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus UBTForgeSTTask_RunBehaviorTree::Tick(FStateTreeExecutionContext& Context, const float DeltaTime)
{
	if (!CachedTreeComponent.IsValid() || !CachedController.IsValid())
	{
		return EStateTreeRunStatus::Failed;
	}
	return CachedTreeComponent->IsRunning() ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Succeeded;
}

void UBTForgeSTTask_RunBehaviorTree::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition)
{
	if (bStartedTree && CachedTreeComponent.IsValid() && CachedTreeComponent->IsRunning())
	{
		CachedTreeComponent->StopTree(EBTStopMode::Safe);
		if (bLogTransitions)
		{
			UE_LOG(LogBTForge, Log, TEXT("BTForgeSTTask_RunBehaviorTree: stopped tree on exit"));
		}
	}
	bStartedTree = false;
	CachedController.Reset();
	CachedTreeComponent.Reset();
}
