#include "CvGameCoreDLLPCH.h"
#include "CvPlot.h"
#include "CvCity.h"
#include "CvUnit.h"
#include "CvGlobals.h"
#include "CvUnitMovement.h"
#include "CvGameCoreUtils.h"
//	---------------------------------------------------------------------------
void CvUnitMovement::GetCostsForMove(const CvUnit* pUnit, const CvPlot* pFromPlot, const CvPlot* pToPlot, int iBaseMoves, int& iRegularCost, int& iRouteCost, int& iRouteFlatCost)
{
	const PlayerTypes eUnitOwner = pUnit->getOwner();
	CvPlayerAI& kPlayer = GET_PLAYER(eUnitOwner);
	CvPlayerTraits* pTraits = kPlayer.GetPlayerTraits();
	const bool bFasterAlongRiver = pTraits->IsFasterAlongRiver();
	const bool bFasterInHills = pTraits->IsFasterInHills();
	const bool bIgnoreTerrainCost = pUnit->ignoreTerrainCost();
	const TeamTypes eUnitTeam = pUnit->getTeam();
	const int iMoveDenominator = GC.getMOVE_DENOMINATOR();
	const bool bRiverCrossing = (pFromPlot->getRiverCrossingCount() > 0)
		? pFromPlot->isRiverCrossing(directionXY(pFromPlot, pToPlot)) : false;
	const FeatureTypes eFeature = pToPlot->getFeatureType();
	const TerrainTypes eTerrain = pToPlot->getTerrainType();

	if(bIgnoreTerrainCost || (bFasterAlongRiver && pToPlot->isRiver()) || (bFasterInHills && pToPlot->isHills()))
	{
		iRegularCost = 1;
	}
	else
	{
		if(eFeature == NO_FEATURE)
		{
			CvTerrainInfo* pTerrainInfo = (eTerrain > NO_TERRAIN) ? GC.getTerrainInfo(eTerrain) : 0;
			iRegularCost = pTerrainInfo ? pTerrainInfo->getMovementCost() : 0;
		}
		else
		{
			CvFeatureInfo* pFeatureInfo = (eFeature > NO_FEATURE) ? GC.getFeatureInfo(eFeature) : 0;
			iRegularCost = pFeatureInfo ? pFeatureInfo->getMovementCost() : 0;
		}

		// Hill cost, except for when a City is present here, then it just counts as flat land
		if((PlotTypes)pToPlot->getPlotType() == PLOT_HILLS && !pToPlot->isCity())
		{
			iRegularCost += GC.getHILLS_EXTRA_MOVEMENT();
		}

		if(iRegularCost > 0)
		{
			iRegularCost = std::max(1, (iRegularCost - pUnit->getExtraMoveDiscount()));
		}
	}

	// Is a unit's movement consumed for entering rough terrain?
	if(pToPlot->isRoughGround() && pUnit->IsRoughTerrainEndsTurn())
	{
		iRegularCost = INT_MAX;
	}
	else
	{
		if(!(bIgnoreTerrainCost || bFasterAlongRiver) && bRiverCrossing)
		{
			iRegularCost += GC.getRIVER_EXTRA_MOVEMENT();
		}

		iRegularCost *= iMoveDenominator;

		if(pToPlot->isHills() && pUnit->isHillsDoubleMove())
		{
			iRegularCost /= 2;
		}
		else if((eFeature == NO_FEATURE) ? pUnit->isTerrainDoubleMove(eTerrain) : pUnit->isFeatureDoubleMove(eFeature))
		{
			iRegularCost /= 2;
		}

#if defined(MOD_PROMOTIONS_HALF_MOVE)
		else if((pToPlot->getFeatureType() == NO_FEATURE) ? pUnit->isTerrainHalfMove(pToPlot->getTerrainType()) : pUnit->isFeatureHalfMove(pToPlot->getFeatureType()))
		{
			iRegularCost *= 2;
		}
#endif
	}

	iRegularCost = std::min(iRegularCost, (iBaseMoves * iMoveDenominator));

	const RouteTypes eFromRoute = pFromPlot->getRouteType();
	const RouteTypes eToRoute = pToPlot->getRouteType();
	if(eFromRoute != NO_ROUTE && eToRoute != NO_ROUTE && pFromPlot->isValidRoute(pUnit) && pToPlot->isValidRoute(pUnit) && (!bRiverCrossing || GET_TEAM(eUnitTeam).isBridgeBuilding()))
	{
		CvTeam& kUnitTeam = GET_TEAM(eUnitTeam);
		CvRouteInfo* pFromRouteInfo = GC.getRouteInfo(eFromRoute);
		CvAssert(pFromRouteInfo != NULL);

		int iFromMovementCost = (pFromRouteInfo != NULL)? pFromRouteInfo->getMovementCost() : 0;
		int iFromFlatMovementCost = (pFromRouteInfo != NULL)? pFromRouteInfo->getFlatMovementCost() : 0;

		CvRouteInfo* pRouteInfo = (eToRoute == eFromRoute) ? pFromRouteInfo : GC.getRouteInfo(eToRoute);
		CvAssert(pRouteInfo != NULL);

		int iMovementCost = (pRouteInfo != NULL)? pRouteInfo->getMovementCost() : 0;
		int iFlatMovementCost = (pRouteInfo != NULL)? pRouteInfo->getFlatMovementCost() : 0;

		iRouteCost = std::max(iFromMovementCost + kUnitTeam.getRouteChange(eFromRoute), iMovementCost + kUnitTeam.getRouteChange(eToRoute));
		iRouteFlatCost = std::max(iFromFlatMovementCost * iBaseMoves, iFlatMovementCost * iBaseMoves);
	}
	else if((eFeature == FEATURE_FOREST || eFeature == FEATURE_JUNGLE) && eUnitOwner == pToPlot->getOwner() && pTraits->IsMoveFriendlyWoodsAsRoad())
	{
		CvRouteInfo* pRoadInfo = GC.getRouteInfo(ROUTE_ROAD);
		iRouteCost = pRoadInfo->getMovementCost();
		iRouteFlatCost = pRoadInfo->getFlatMovementCost() * iBaseMoves;
	}
	else
	{
		iRouteCost = INT_MAX;
		iRouteFlatCost = INT_MAX;
	}

	const TeamTypes eTeam = pToPlot->getTeam();
	if(eTeam != NO_TEAM && eTeam != eUnitTeam && !pToPlot->isWater() && pUnit->getDomainType() == DOMAIN_LAND)
	{
		CvTeam* pPlotTeam = &GET_TEAM(eTeam);
		// Great Wall increases movement cost by 1
		if((pPlotTeam->isBorderObstacle() || GET_PLAYER(pToPlot->getOwner()).isBorderObstacle()) && !pPlotTeam->IsAllowsOpenBordersToTeam(eUnitTeam))
		{
			iRegularCost += iMoveDenominator;
		}
	}
}

//	---------------------------------------------------------------------------
int CvUnitMovement::MovementCost(const CvUnit* pUnit, const CvPlot* pFromPlot, const CvPlot* pToPlot, int iBaseMoves, int iMaxMoves, int iMovesRemaining /*= 0*/)
{
	int iRegularCost;
	int iRouteCost;
	int iRouteFlatCost;

	CvAssertMsg(pToPlot->getTerrainType() != NO_TERRAIN, "TerrainType is not assigned a valid value");

	if(ConsumesAllMoves(pUnit, pFromPlot, pToPlot))
	{
		if (iMovesRemaining > 0)
			return iMovesRemaining;
		else
			return iMaxMoves;
	}
	else if(CostsOnlyOne(pUnit, pFromPlot, pToPlot))
	{
		return GC.getMOVE_DENOMINATOR();
	}
	else if(!pUnit->IsIgnoreZOC() && IsSlowedByZOC_NoCostsCheck(pUnit, pFromPlot, pToPlot))
	{
		if (iMovesRemaining > 0)
			return iMovesRemaining;
		else
			return iMaxMoves;
	}

	GetCostsForMove(pUnit, pFromPlot, pToPlot, iBaseMoves, iRegularCost, iRouteCost, iRouteFlatCost);

	return std::max(1, std::min(iRegularCost, std::min(iRouteCost, iRouteFlatCost)));
}

//	---------------------------------------------------------------------------
int CvUnitMovement::MovementCostNoZOC(const CvUnit* pUnit, const CvPlot* pFromPlot, const CvPlot* pToPlot, int iBaseMoves, int iMaxMoves, int iMovesRemaining /*= 0*/)
{
	int iRegularCost;
	int iRouteCost;
	int iRouteFlatCost;

	CvAssertMsg(pToPlot->getTerrainType() != NO_TERRAIN, "TerrainType is not assigned a valid value");

	if(ConsumesAllMoves(pUnit, pFromPlot, pToPlot))
	{
		if (iMovesRemaining > 0)
			return iMovesRemaining;
		else
			return iMaxMoves;
	}
	else if(CostsOnlyOne(pUnit, pFromPlot, pToPlot))
	{
		return GC.getMOVE_DENOMINATOR();
	}

	GetCostsForMove(pUnit, pFromPlot, pToPlot, iBaseMoves, iRegularCost, iRouteCost, iRouteFlatCost);

	return std::max(1, std::min(iRegularCost, std::min(iRouteCost, iRouteFlatCost)));
}

//	---------------------------------------------------------------------------
bool CvUnitMovement::ConsumesAllMoves(const CvUnit* pUnit, const CvPlot* pFromPlot, const CvPlot* pToPlot)
{
	if(pUnit->isHuman() && !pToPlot->isRevealed(pUnit->getTeam()))
	{
		return true;
	}

	if (!pUnit->isEmbarked() && (pToPlot->IsAllowsWalkWater() || pFromPlot->IsAllowsWalkWater()))
	{
		return false;
	}

	if(!pFromPlot->isValidDomainForLocation(*pUnit))
	{
		// If we are a land unit that can embark, then do further tests.
#if defined(MOD_PATHFINDER_DEEP_WATER_EMBARKATION)
		if(pUnit->getDomainType() != DOMAIN_LAND || pUnit->canMoveAllTerrain())
			return true;
			
		if(pUnit->IsHoveringUnit()) {
			if (!pUnit->IsEmbarkDeepWater()) {
				return true;
			}
		} else {
			if (!pUnit->CanEverEmbark()) {
				return true;
			}
		}
#else
		if(pUnit->getDomainType() != DOMAIN_LAND || pUnit->IsHoveringUnit() || pUnit->canMoveAllTerrain() || !pUnit->CanEverEmbark())
			return true;
#endif
	}

	// if the unit can embark and we are transitioning from land to water or vice versa
#if defined(MOD_PATHFINDER_TERRAFIRMA)
	bool bFromWater = !pFromPlot->isTerraFirma(pUnit);
	bool bToWater = !pToPlot->isTerraFirma(pUnit);
	bool bCanEmbark = pUnit->CanEverEmbark();
#if defined(MOD_PATHFINDER_DEEP_WATER_EMBARKATION)
	if (pUnit->IsHoveringUnit() && pUnit->IsEmbarkDeepWater()) {
		bCanEmbark = true;
	}
#endif
	if(bToWater != bFromWater && bCanEmbark)
#else
	if(pToPlot->isWater() != pFromPlot->isWater() && pUnit->CanEverEmbark())
#endif
	{
		// Is the unit from a civ that can disembark for just 1 MP?
#if defined(MOD_PATHFINDER_TERRAFIRMA)
		if(!bToWater && bFromWater && pUnit->isEmbarked() && GET_PLAYER(pUnit->getOwner()).GetPlayerTraits()->IsEmbarkedToLandFlatCost())
#else
		if(!pToPlot->isWater() && pFromPlot->isWater() && pUnit->isEmbarked() && GET_PLAYER(pUnit->getOwner()).GetPlayerTraits()->IsEmbarkedToLandFlatCost())
#endif
		{
			return false;	// Then no, it does not.
		}

		if(!pUnit->canMoveAllTerrain())
		{
			return true;
		}
	}

	return false;
}

//	---------------------------------------------------------------------------
bool CvUnitMovement::CostsOnlyOne(const CvUnit* pUnit, const CvPlot* pFromPlot, const CvPlot* pToPlot)
{
	if(!pToPlot->isValidDomainForAction(*pUnit))
	{
		// If we are a land unit that can embark, then do further tests.
		if(pUnit->getDomainType() != DOMAIN_LAND || pUnit->IsHoveringUnit() || pUnit->canMoveAllTerrain() || !pUnit->CanEverEmbark())
			return true;
	}

	CvAssert(!pUnit->IsImmobile());

	if(pUnit->flatMovementCost() || pUnit->getDomainType() == DOMAIN_AIR)
	{
		return true;
	}

	// Is the unit from a civ that can disembark for just 1 MP?
	if(!pToPlot->isWater() && pFromPlot->isWater() && pUnit->isEmbarked() && GET_PLAYER(pUnit->getOwner()).GetPlayerTraits()->IsEmbarkedToLandFlatCost())
	{
		return true;
	}

	return false;
}

//	--------------------------------------------------------------------------------
// Does the given plot next to the origin plot exert a zone of control on the move?
// pAdjPlot must be adjacent to both the origin and the destination plot of the move.
static inline bool CheckAdjPlotZOC(const CvUnit* pUnit, const CvPlot* pAdjPlot, const CvPlot* pToPlot,
	PlayerTypes eUnitOwner, TeamTypes eUnitTeam, DomainTypes eUnitDomain, const CvTeam& kUnitTeam, int& iVisEnemyCache)
{
	// check city zone of control
	if(pAdjPlot->isEnemyCity(*pUnit))
	{
		return true;
	}

	const IDInfo* pAdjUnitNode = pAdjPlot->headUnitNode();
	// Loop through all units to see if there's an enemy unit here
	while(pAdjUnitNode != NULL)
	{
		const PlayerTypes eNodeOwner = pAdjUnitNode->eOwner;
		const int iNodeID = pAdjUnitNode->iID;
		pAdjUnitNode = pAdjPlot->nextUnitNode(pAdjUnitNode);

		if(eNodeOwner < 0 || eNodeOwner >= MAX_PLAYERS)
		{
			continue;
		}

		// Our own units are never at war with us (barbarians are always considered hostile, even to each other)
		if(eNodeOwner == eUnitOwner && eUnitOwner != BARBARIAN_PLAYER)
		{
			continue;
		}

		CvPlayer& kNodePlayer = GET_PLAYER(eNodeOwner);
		const TeamTypes eLoopTeam = kNodePlayer.getTeam();

		// At war with this unit's team?
		if(eLoopTeam != BARBARIAN_TEAM && !kUnitTeam.isAtWar(eLoopTeam))
		{
			continue;
		}

		CvUnit* pLoopUnit = kNodePlayer.getUnit(iNodeID);
		if(!pLoopUnit) continue;

		if(pLoopUnit->isInvisible(eUnitTeam, false)) continue;

		// Combat unit?
		if(!pLoopUnit->IsCombatUnit())
		{
			continue;
		}

		// Same Domain?
		const DomainTypes eLoopDomain = pLoopUnit->getDomainType();
		if(eLoopDomain != eUnitDomain)
		{
			// this is valid
			if(eLoopDomain == DOMAIN_SEA && eUnitDomain)
			{
				// continue on
			}
#if defined(MOD_BUGFIX_HOVERING_PATHFINDER)
			// hovering units always exert a ZOC
			else if (pLoopUnit->IsHoveringUnit()) {
				// continue on
			}
#endif
			else
			{
				continue;
			}
		}

		// Embarked?
		if(eUnitDomain == DOMAIN_LAND && pLoopUnit->isEmbarked())
		{
			continue;
		}

		// Don't check Enemy Unit's plot (only needed once the first candidate is found)
		if(iVisEnemyCache < 0)
		{
			iVisEnemyCache = pToPlot->isVisibleEnemyUnit(pUnit) ? 1 : 0;
		}

		if(iVisEnemyCache == 0)
		{
			return true;
		}
	}

	return false;
}

//	--------------------------------------------------------------------------------
bool CvUnitMovement::IsSlowedByZOC(const CvUnit* pUnit, const CvPlot* pFromPlot, const CvPlot* pToPlot)
{
	if (pUnit->IsIgnoreZOC() || CostsOnlyOne(pUnit, pFromPlot, pToPlot))
	{
		return false;
	}

	return IsSlowedByZOC_NoCostsCheck(pUnit, pFromPlot, pToPlot);
}

//	--------------------------------------------------------------------------------
// Same as IsSlowedByZOC() but the caller has already established that the unit does not ignore ZOC and that the move does not cost only one move
bool CvUnitMovement::IsSlowedByZOC_NoCostsCheck(const CvUnit* pUnit, const CvPlot* pFromPlot, const CvPlot* pToPlot)
{
	// Zone of Control
	if(GC.getZONE_OF_CONTROL_ENABLED() > 0)
	{
		const int iFromPlotX = pFromPlot->getX();
		const int iFromPlotY = pFromPlot->getY();
		const int iToPlotX = pToPlot->getX();
		const int iToPlotY = pToPlot->getY();
		const PlayerTypes eUnitOwner = pUnit->getOwner();
		const TeamTypes eUnitTeam = pUnit->getTeam();
		const DomainTypes eUnitDomain = pUnit->getDomainType();
		const CvTeam& kUnitTeam = GET_TEAM(eUnitTeam);
		int iVisEnemyCache = -1;

		// Only plots that are adjacent to the origin AND adjacent to the destination can exert a zone of control on this move
		const int iDist = plotDistance(iFromPlotX, iFromPlotY, iToPlotX, iToPlotY);
		if(iDist > 2)
		{
			return false;
		}

		if(iDist == 1)
		{
			// Adjacent hexes share exactly two neighbours: the ones next to the move direction on either side
			const DirectionTypes eMoveDir = directionXY(pFromPlot, pToPlot);
			if(eMoveDir != NO_DIRECTION)
			{
				for(int i = 0; i < 2; ++i)
				{
					const DirectionTypes eSharedDir = (DirectionTypes)((eMoveDir + (i == 0 ? 1 : NUM_DIRECTION_TYPES - 1)) % NUM_DIRECTION_TYPES);
					CvPlot* pAdjPlot = plotDirection(iFromPlotX, iFromPlotY, eSharedDir);
					if(pAdjPlot != NULL && CheckAdjPlotZOC(pUnit, pAdjPlot, pToPlot, eUnitOwner, eUnitTeam, eUnitDomain, kUnitTeam, iVisEnemyCache))
					{
						return true;
					}
				}
				return false;
			}
		}

		for(int iDirection0 = 0; iDirection0 < NUM_DIRECTION_TYPES; iDirection0++)
		{
			CvPlot* pAdjPlot = plotDirection(iFromPlotX, iFromPlotY, ((DirectionTypes)iDirection0));
			if(pAdjPlot != NULL && plotDistance(pAdjPlot->getX(), pAdjPlot->getY(), iToPlotX, iToPlotY) == 1)
			{
				if(CheckAdjPlotZOC(pUnit, pAdjPlot, pToPlot, eUnitOwner, eUnitTeam, eUnitDomain, kUnitTeam, iVisEnemyCache))
				{
					return true;
				}
			}
		}
	}
	return false;
}
