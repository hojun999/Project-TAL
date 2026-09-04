#include "BattleRuntimeTypes.h"

#include "UnitDefinition.h"

const FPartRuntime* FBattleUnitRuntime::FindPart(const FName PartId) const
{
	return Parts.FindByPredicate([PartId](const FPartRuntime& Part)
	{
		return Part.PartId == PartId;
	});
}

bool FBattleUnitRuntime::IsDead() const
{
	if (!Definition)
	{
		return false;
	}

	if (Definition->DeathConditions.IsEmpty())
	{
		return CurrentTotalHP <= 0;
	}

	for (const FDeathConditionDefinition& Condition : Definition->DeathConditions)
	{
		switch (Condition.Type)
		{
		case EDeathConditionType::TotalHPDepleted:
			if (CurrentTotalHP <= 0)
			{
				return true;
			}
			break;

		case EDeathConditionType::AnyPartDepleted:
			for (const FName PartId : Condition.PartIds)
			{
				const FPartRuntime* Part = FindPart(PartId);
				if (Part && Part->CurrentHP <= 0)
				{
					return true;
				}
			}
			break;

		case EDeathConditionType::AllPartsDepleted:
			if (!Condition.PartIds.IsEmpty())
			{
				bool bAllDepleted = true;
				for (const FName PartId : Condition.PartIds)
				{
					const FPartRuntime* Part = FindPart(PartId);
					if (!Part || Part->CurrentHP > 0)
					{
						bAllDepleted = false;
						break;
					}
				}

				if (bAllDepleted)
				{
					return true;
				}
			}
			break;
		}
	}

	return false;
}
