/*	-------------------------------------------------------------------------------------------------------
	� 1991-2012 Take-Two Interactive Software and its subsidiaries.  Developed by Firaxis Games.  
	Sid Meier's Civilization V, Civ, Civilization, 2K Games, Firaxis Games, Take-Two Interactive Software 
	and their respective logos are all trademarks of Take-Two interactive Software, Inc.  
	All other marks and trademarks are the property of their respective owners.  
	All rights reserved. 
	------------------------------------------------------------------------------------------------------- */
#include "CvGameCoreDLLPCH.h"
#include "CvDangerPlots.h"
#include "CvGameCoreUtils.h"
#include "CvAStar.h"
#include "CvEnumSerialization.h"
#include "CvDiplomacyAI.h"
#include "CvMilitaryAI.h"
#include "CvMinorCivAI.h"
#include "FireWorks/FRemark.h"

// must be included after all other headers
#include "LintFree.h"
#ifdef _MSC_VER
#pragma warning ( disable : 4505 ) // unreferenced local function has been removed.. needed by REMARK below
#endif//_MSC_VER

REMARK_GROUP("CvDangerPlots");

/// Constructor
CvDangerPlots::CvDangerPlots(void)
	: m_ePlayer(NO_PLAYER)
	, m_bArrayAllocated(false)
	, m_bDirty(false)
{
	m_fMajorWarMod = GC.getAI_DANGER_MAJOR_APPROACH_WAR();
	m_fMajorHostileMod = GC.getAI_DANGER_MAJOR_APPROACH_HOSTILE();
	m_fMajorDeceptiveMod = GC.getAI_DANGER_MAJOR_APPROACH_DECEPTIVE();
	m_fMajorGuardedMod = GC.getAI_DANGER_MAJOR_APPROACH_GUARDED();
	m_fMajorAfraidMod = GC.getAI_DANGER_MAJOR_APPROACH_AFRAID();
	m_fMajorFriendlyMod = GC.getAI_DANGER_MAJOR_APPROACH_FRIENDLY();
	m_fMajorNeutralMod = GC.getAI_DANGER_MAJOR_APPROACH_NEUTRAL();
	m_fMinorNeutralrMod = GC.getAI_DANGER_MINOR_APPROACH_NEUTRAL();
	m_fMinorFriendlyMod = GC.getAI_DANGER_MINOR_APPROACH_FRIENDLY();
	m_fMinorBullyMod = GC.getAI_DANGER_MINOR_APPROACH_BULLY();
	m_fMinorConquestMod = GC.getAI_DANGER_MINOR_APPROACH_CONQUEST();
}

/// Destructor
CvDangerPlots::~CvDangerPlots(void)
{
	Uninit();
}

/// Initialize
void CvDangerPlots::Init(PlayerTypes ePlayer, bool bAllocate)
{
	Uninit();
	m_ePlayer = ePlayer;

	if(bAllocate)
	{
		int iGridSize = GC.getMap().numPlots();
		CvAssertMsg(iGridSize > 0, "iGridSize is zero");
		m_DangerPlots.resize(iGridSize);
		m_bArrayAllocated = true;
		for(int i = 0; i < iGridSize; i++)
		{
			m_DangerPlots[i] = 0;
		}
	}
}

/// Uninitialize
void CvDangerPlots::Uninit()
{
	m_ePlayer = NO_PLAYER;
	m_DangerPlots.clear();
	m_bArrayAllocated = false;
	m_bDirty = false;
}

/// Updates the danger plots values to reflect threats across the map
void CvDangerPlots::UpdateDanger(bool bPretendWarWithAllCivs, bool bIgnoreVisibility)
{
	// danger plots have not been initialized yet, so no need to update
	if(!m_bArrayAllocated)
	{
		return;
	}

	// wipe out values
	int iGridSize = GC.getMap().numPlots();
	CvAssertMsg(iGridSize == m_DangerPlots.size(), "iGridSize does not match number of DangerPlots");
	for(int i = 0; i < iGridSize; i++)
	{
		m_DangerPlots[i] = 0;
	}

	CvPlayer& thisPlayer = GET_PLAYER(m_ePlayer);
	TeamTypes thisTeam = thisPlayer.getTeam();
	const CvTeam& kThisTeam = GET_TEAM(thisTeam);
	CvIgnoreUnitsPathFinder& kPathFinder = GC.getIgnoreUnitsPathFinder();

	// With Smart AI v3 enabled AssignUnitDangerValue() works differently (distance penalties, range strike shortcuts), so keep using it then
#if defined(MOD_AI_SMART_V3)
	const bool bFastUnitPath = !MOD_AI_SMART_V3;
#else
	const bool bFastUnitPath = true;
#endif

	// for each opposing civ
	for(int iPlayer = 0; iPlayer < MAX_PLAYERS; iPlayer++)
	{
		PlayerTypes ePlayer = (PlayerTypes)iPlayer;
		CvPlayer& loopPlayer = GET_PLAYER(ePlayer);
		TeamTypes eTeam = loopPlayer.getTeam();

		if(!loopPlayer.isAlive())
		{
			continue;
		}

		if(eTeam == thisTeam)
		{
			continue;
		}

		if(ShouldIgnorePlayer(ePlayer) && !bPretendWarWithAllCivs)
		{
			continue;
		}

		// A human evaluator ignores all danger from players it is not at war with
		// (IsDangerByRelationshipZero() / ModifyDangerByRelationship() would zero every value below), so skip the whole player
		if(thisPlayer.isHuman() && !GET_TEAM(thisTeam).isAtWar(eTeam))
		{
			continue;
		}

		// Relationship between us and this player. It is the same for every unit and city of the player, so work it out once
		// instead of once per plot in IsDangerByRelationshipZero() / ModifyDangerByRelationship():
		//   bIgnoreInOwnTerr: danger in plots we own is zeroed
		//   bApplyFloatMod  : danger is scaled by fRelMod (a modifier of 0 zeroes everything)
		bool bIgnoreInOwnTerr = false;
		bool bApplyFloatMod = false;
		float fRelMod = 1.0f;
		if(!kThisTeam.isAtWar(eTeam))
		{
			// (a human evaluator was already skipped above)
			if(thisPlayer.isMinorCiv())
			{
				bIgnoreInOwnTerr = true;
			}
			else if(!loopPlayer.isMinorCiv())
			{
				switch(thisPlayer.GetDiplomacyAI()->GetMajorCivApproach(ePlayer, /*bHideTrueFeelings*/ false))
				{
				case MAJOR_CIV_APPROACH_WAR:
					fRelMod = m_fMajorWarMod;
					bApplyFloatMod = true;
					break;
				case MAJOR_CIV_APPROACH_HOSTILE:
					fRelMod = m_fMajorHostileMod;
					bApplyFloatMod = true;
					bIgnoreInOwnTerr = true;
					break;
				case MAJOR_CIV_APPROACH_DECEPTIVE:
					fRelMod = m_fMajorDeceptiveMod;
					bApplyFloatMod = true;
					bIgnoreInOwnTerr = true;
					break;
				case MAJOR_CIV_APPROACH_GUARDED:
					fRelMod = m_fMajorGuardedMod;
					bApplyFloatMod = true;
					bIgnoreInOwnTerr = true;
					break;
				case MAJOR_CIV_APPROACH_AFRAID:
					fRelMod = m_fMajorAfraidMod;
					bApplyFloatMod = true;
					bIgnoreInOwnTerr = true;
					break;
				case MAJOR_CIV_APPROACH_FRIENDLY:
					fRelMod = m_fMajorFriendlyMod;
					bApplyFloatMod = true;
					bIgnoreInOwnTerr = true;
					break;
				case MAJOR_CIV_APPROACH_NEUTRAL:
					fRelMod = m_fMajorNeutralMod;
					bApplyFloatMod = true;
					bIgnoreInOwnTerr = true;
					break;
				}
			}
			else
			{
				switch(thisPlayer.GetDiplomacyAI()->GetMinorCivApproach(ePlayer))
				{
				case MINOR_CIV_APPROACH_IGNORE:
					fRelMod = m_fMinorNeutralrMod;
					bApplyFloatMod = true;
					bIgnoreInOwnTerr = true;
					break;
				case MINOR_CIV_APPROACH_FRIENDLY:
					fRelMod = m_fMinorFriendlyMod;
					bApplyFloatMod = true;
					bIgnoreInOwnTerr = true;
					break;
				case MINOR_CIV_APPROACH_BULLY:
					fRelMod = m_fMinorBullyMod;
					bApplyFloatMod = true;
					break;
				case MINOR_CIV_APPROACH_CONQUEST:
					fRelMod = m_fMinorConquestMod;
					bApplyFloatMod = true;
					break;
				}
			}

			// A modifier of 0 means every value from this player ends up as 0
			if(bApplyFloatMod && fRelMod == 0.0f)
			{
				continue;
			}
		}

		int iLoop;
		CvUnit* pLoopUnit = NULL;

		if(bFastUnitPath)
		{
			// for each unit (same results as AssignUnitDangerValue() with the Smart AI v3 changes switched off)
			for(pLoopUnit = loopPlayer.firstUnit(&iLoop); pLoopUnit != NULL; pLoopUnit = loopPlayer.nextUnit(&iLoop))
			{
				if(ShouldIgnoreUnit(pLoopUnit, bIgnoreVisibility))
				{
					continue;
				}

				// Units without any base combat strength never create danger
				const int iBaseCombatStrength = pLoopUnit->GetBaseCombatStrengthConsideringDamage();
				if(iBaseCombatStrength <= 0)
				{
					continue;
				}
				const int iBaseUnitCombatValue = iBaseCombatStrength * 100;

				const bool bCanRangeStrike = pLoopUnit->canRangeStrike();
				int iRange = pLoopUnit->baseMoves();
				if(bCanRangeStrike)
				{
					iRange += pLoopUnit->GetRange();
				}

				CvPlot* pUnitPlot = pLoopUnit->plot();
				const int iUnitX = pUnitPlot->getX();
				const int iUnitY = pUnitPlot->getY();
				bool bFinderReady = false;

				// The unit's own plot
				if(!(bIgnoreInOwnTerr && pUnitPlot->getOwner() == m_ePlayer))
				{
					kPathFinder.SetData(pLoopUnit);
					bFinderReady = true;
					if(kPathFinder.GeneratePath(iUnitX, iUnitY, iUnitX, iUnitY, 0, true /*bReuse*/))
					{
						CvAStarNode* pNode = kPathFinder.GetLastNode();
						const int iTurnsAway = max(pNode->m_iData2, 1);
						int iUnitCombatValue = iBaseUnitCombatValue / iTurnsAway;
						if(bApplyFloatMod)
						{
							iUnitCombatValue = (int)(iUnitCombatValue * fRelMod);
						}
						AddDanger(iUnitX, iUnitY, iUnitCombatValue, iTurnsAway <= 1);
					}
				}

				for(int iDX = -(iRange); iDX <= iRange; iDX++)
				{
					for(int iDY = -(iRange); iDY <= iRange; iDY++)
					{
						CvPlot* pLoopPlot = plotXYWithRangeCheck(iUnitX, iUnitY, iDX, iDY, iRange);
						if(!pLoopPlot || pLoopPlot == pUnitPlot)
						{
							continue;
						}

						// Danger in our own territory would be zeroed anyway
						if(bIgnoreInOwnTerr && pLoopPlot->getOwner() == m_ePlayer)
						{
							continue;
						}

						const int iPlotX = pLoopPlot->getX();
						const int iPlotY = pLoopPlot->getY();
						if(!pLoopUnit->canMoveOrAttackInto(*pLoopPlot) && (!bCanRangeStrike || !pLoopUnit->canRangeStrikeAt(iPlotX, iPlotY)))
						{
							continue;
						}

						// The pathfinder only needs to know the unit once (it only restarts its search when the unit changes)
						if(!bFinderReady)
						{
							kPathFinder.SetData(pLoopUnit);
							bFinderReady = true;
						}

						// can the unit actually walk there
						if(!kPathFinder.GeneratePath(iUnitX, iUnitY, iPlotX, iPlotY, 0, true /*bReuse*/))
						{
							continue;
						}

						CvAStarNode* pNode = kPathFinder.GetLastNode();
						const int iTurnsAway = max(pNode->m_iData2, 1);
						int iUnitCombatValue = iBaseUnitCombatValue / iTurnsAway;
						if(bApplyFloatMod)
						{
							iUnitCombatValue = (int)(iUnitCombatValue * fRelMod);
						}
						AddDanger(iPlotX, iPlotY, iUnitCombatValue, iTurnsAway <= 1);
					}
				}
			}
		}
		else
		{
			for(pLoopUnit = loopPlayer.firstUnit(&iLoop); pLoopUnit != NULL; pLoopUnit = loopPlayer.nextUnit(&iLoop))
			{
				if(ShouldIgnoreUnit(pLoopUnit, bIgnoreVisibility))
				{
					continue;
				}

				// The base combat strength does not change while we do this, so ask for it once per unit instead of once per plot.
				// AssignUnitDangerValue() does nothing for units without any, so they do not need the plot scan below at all.
				const int iBaseCombatStrength = pLoopUnit->GetBaseCombatStrengthConsideringDamage();
				if(iBaseCombatStrength <= 0)
				{
					continue;
				}

				int iRange = pLoopUnit->baseMoves();
				if(pLoopUnit->canRangeStrike())
				{
					iRange += pLoopUnit->GetRange();
				}

				CvPlot* pUnitPlot = pLoopUnit->plot();
				AssignUnitDangerValue(pLoopUnit, pUnitPlot, iBaseCombatStrength);
				CvPlot* pLoopPlot = NULL;

				for(int iDX = -(iRange); iDX <= iRange; iDX++)
				{
					for(int iDY = -(iRange); iDY <= iRange; iDY++)
					{
						pLoopPlot = plotXYWithRangeCheck(pUnitPlot->getX(), pUnitPlot->getY(), iDX, iDY, iRange);
						if(!pLoopPlot || pLoopPlot == pUnitPlot)
						{
							continue;
						}

	#if defined(MOD_AI_SMART_V3)
						bool bContinue = !pLoopUnit->canMoveOrAttackInto(*pLoopPlot) && !pLoopUnit->canRangeStrikeAt(pLoopPlot->getX(),pLoopPlot->getY());
						if (MOD_AI_SMART_V3) bContinue = !pLoopUnit->canMoveOrAttackInto(*pLoopPlot) && !pLoopUnit->canRangeStrike();
						if(bContinue)
	#else
						if(!pLoopUnit->canMoveOrAttackInto(*pLoopPlot) && !pLoopUnit->canRangeStrikeAt(pLoopPlot->getX(),pLoopPlot->getY()))
	#endif
						{
							continue;
						}

						AssignUnitDangerValue(pLoopUnit, pLoopPlot, iBaseCombatStrength);
					}
				}
			}
		}

		// for each city
		CvCity* pLoopCity;
		for(pLoopCity = loopPlayer.firstCity(&iLoop); pLoopCity != NULL; pLoopCity = loopPlayer.nextCity(&iLoop))
		{
			if(ShouldIgnoreCity(pLoopCity, bIgnoreVisibility))
			{
				continue;
			}

#if defined(MOD_EVENTS_CITY_BOMBARD)
			int iRange = pLoopCity->getBombardRange();
#else
			int iRange = GC.getCITY_ATTACK_RANGE();
#endif
			// Same value for every plot in range: city strength, scaled by the relationship (see AssignCityDangerValue())
			const int iCityStrength = pLoopCity->getStrengthValue();
			const int iCityDanger = bApplyFloatMod ? (int)(iCityStrength * fRelMod) : iCityStrength;
			if(iCityDanger <= 0)
			{
				continue;
			}

			CvPlot* pCityPlot = pLoopCity->plot();
			const int iCityX = pCityPlot->getX();
			const int iCityY = pCityPlot->getY();
			if(!(bIgnoreInOwnTerr && pCityPlot->getOwner() == m_ePlayer))
			{
				AddDanger(iCityX, iCityY, iCityDanger, false);
			}

			for(int iDX = -(iRange); iDX <= iRange; iDX++)
			{
				for(int iDY = -(iRange); iDY <= iRange; iDY++)
				{
					CvPlot* pLoopPlot = plotXYWithRangeCheck(iCityX, iCityY, iDX, iDY, iRange);
					if(!pLoopPlot)
					{
						continue;
					}

					if(!(bIgnoreInOwnTerr && pLoopPlot->getOwner() == m_ePlayer))
					{
						AddDanger(pLoopPlot->getX(), pLoopPlot->getY(), iCityDanger, false);
					}
				}
			}
		}
	}

	// Citadels
	int iCitadelValue = GetDangerValueOfCitadel();
	int iPlotLoop;
	CvPlot* pPlot, *pAdjacentPlot;
	for(iPlotLoop = 0; iPlotLoop < GC.getMap().numPlots(); iPlotLoop++)
	{
		pPlot = GC.getMap().plotByIndexUnchecked(iPlotLoop);

		if(pPlot->isRevealed(thisTeam))
		{
			ImprovementTypes eImprovement = pPlot->getRevealedImprovementType(thisTeam);
			if(eImprovement != NO_IMPROVEMENT && GC.getImprovementInfo(eImprovement)->GetNearbyEnemyDamage() > 0)
			{
				if(!ShouldIgnoreCitadel(pPlot, bIgnoreVisibility))
				{
					const int iPlotX = pPlot->getX();
					const int iPlotY = pPlot->getY();
					for(int iI = 0; iI < NUM_DIRECTION_TYPES; iI++)
					{
						pAdjacentPlot = plotDirection(iPlotX, iPlotY, ((DirectionTypes)iI));

						if(pAdjacentPlot != NULL)
						{
							AddDanger(pAdjacentPlot->getX(), pAdjacentPlot->getY(), iCitadelValue, true);
						}
					}
				}
			}
		}
	}

	// testing city danger values
	CvCity* pLoopCity;
	int iLoopCity = 0;
	for(pLoopCity = thisPlayer.firstCity(&iLoopCity); pLoopCity != NULL; pLoopCity = thisPlayer.nextCity(&iLoopCity))
	{
		int iThreatValue = GetCityDanger(pLoopCity);
		pLoopCity->SetThreatValue(iThreatValue);
	}

	m_bDirty = false;
}

/// Add an amount of danger to a given tile
void CvDangerPlots::AddDanger(int iPlotX, int iPlotY, int iValue, bool bWithinOneMove)
{
	if (!m_bArrayAllocated)
	{
		return;
	}
	const int iGridWidth = GC.getMap().getGridWidth();
	const int iGridHeight = GC.getMap().getGridHeight();
	if (iPlotX < 0 || iPlotX >= iGridWidth || iPlotY < 0 || iPlotY >= iGridHeight)
	{
		return;
	}
	const int idx = iPlotX + iPlotY * iGridWidth;
	if (idx < 0 || idx >= static_cast<int>(m_DangerPlots.size()))
	{
		return;
	}
	// Bit 0 is the "within one move" flag: OR it together, never add it, or two threats cancel each other out
	const int iFlag = (m_DangerPlots[idx] & 0x1) | ((bWithinOneMove && iValue > 0) ? 0x1 : 0);
	const long long llAbsValue = (iValue >= 0) ? static_cast<long long>(iValue) : -static_cast<long long>(iValue);
	const long long llDelta = (iValue >= 0) ? (llAbsValue & ~1LL) : -(llAbsValue & ~1LL);
	const long long llMaxDanger = static_cast<long long>(0x7FFFFFFE); // INT_MAX & ~0x1
	long long llNewDanger = static_cast<long long>(m_DangerPlots[idx] & ~0x1) + llDelta;
	if (llNewDanger < 0)
	{
		llNewDanger = 0;
	}
	else if (llNewDanger > llMaxDanger)
	{
		llNewDanger = llMaxDanger;
	}

	m_DangerPlots[idx] = static_cast<int>(llNewDanger) | iFlag;
}

/// Return the danger value of a given plot
int CvDangerPlots::GetDanger(const CvPlot& pPlot) const
{
	if (!m_bArrayAllocated)
	{
		return 0;
	}
	const int iGridWidth = GC.getMap().getGridWidth();
	const int iGridHeight = GC.getMap().getGridHeight();
	const int iX = pPlot.getX();
	const int iY = pPlot.getY();
	if (iX < 0 || iX >= iGridWidth || iY < 0 || iY >= iGridHeight)
	{
		return 0;
	}
	const int idx = iX + iY * iGridWidth;
	if (idx < 0 || idx >= static_cast<int>(m_DangerPlots.size()))
	{
		return 0;
	}
	return m_DangerPlots[idx];
}

/// Returns if the unit is in immediate danger
bool CvDangerPlots::IsUnderImmediateThreat(const CvPlot& pPlot) const
{
	return GetDanger(pPlot) & 0x1;
}

/// Sums the danger values of the plots around the city to determine the danger value of the city
int CvDangerPlots::GetCityDanger(CvCity* pCity)
{
	CvAssertMsg(pCity, "pCity is null");
	if(!pCity) return 0;

	CvAssertMsg(pCity->getOwner() == m_ePlayer, "City does not belong to us");

	CvPlot* pPlot = pCity->plot();
	const int iCityX = pPlot->getX();
	const int iCityY = pPlot->getY();
	const int iEvalRange = GC.getAI_DIPLO_PLOT_RANGE_FROM_CITY_HOME_FRONT();

	int iDangerValue = 0;

	for(int iX = -iEvalRange; iX <= iEvalRange; iX++)
	{
		for(int iY = -iEvalRange; iY <= iEvalRange; iY++)
		{
			CvPlot* pEvalPlot = plotXYWithRangeCheck(iCityX, iCityY, iX, iY, iEvalRange);
			if(!pEvalPlot)
			{
				continue;
			}

			iDangerValue += GetDanger(*pEvalPlot);
		}
	}

	return iDangerValue;
}

int CvDangerPlots::ModifyDangerByRelationship(PlayerTypes ePlayer, CvPlot* pPlot, int iDanger)
{
	CvAssertMsg(pPlot, "No plot passed in?");
	bool bIgnoreInFriendlyTerritory = false;
	int iResult = iDanger;

	// Full value if a player we're at war with
	if(GET_TEAM(GET_PLAYER(m_ePlayer).getTeam()).isAtWar(GET_PLAYER(ePlayer).getTeam()))
	{
		return iResult;
	}

	// if it's a human player, ignore neutral units
	if(GET_PLAYER(m_ePlayer).isHuman())
	{
		return 0;
	}

	if(GET_PLAYER(m_ePlayer).isMinorCiv())  // if the evaluator is a minor civ
	{
		if(!GET_TEAM(GET_PLAYER(m_ePlayer).getTeam()).isAtWar(GET_PLAYER(ePlayer).getTeam()))  // and they're not at war with the other player
		{
			bIgnoreInFriendlyTerritory = true; // ignore friendly territory
		}
	}
	else if(!GET_PLAYER(ePlayer).isMinorCiv())
	{
		// should we be using bHideTrueFeelings?
		switch(GET_PLAYER(m_ePlayer).GetDiplomacyAI()->GetMajorCivApproach(ePlayer, /*bHideTrueFeelings*/ false))
		{
		case MAJOR_CIV_APPROACH_WAR:
			iResult = (int)(iResult * m_fMajorWarMod);
			break;
		case MAJOR_CIV_APPROACH_HOSTILE:
			iResult = (int)(iResult * m_fMajorHostileMod);
			bIgnoreInFriendlyTerritory = true;
			break;
		case MAJOR_CIV_APPROACH_DECEPTIVE:
			iResult = (int)(iResult * m_fMajorDeceptiveMod);
			bIgnoreInFriendlyTerritory = true;
			break;
		case MAJOR_CIV_APPROACH_GUARDED:
			iResult = (int)(iResult * m_fMajorGuardedMod);
			bIgnoreInFriendlyTerritory = true;
			break;
		case MAJOR_CIV_APPROACH_AFRAID:
			iResult = (int)(iResult * m_fMajorAfraidMod);
			bIgnoreInFriendlyTerritory = true;
			break;
		case MAJOR_CIV_APPROACH_FRIENDLY:
			iResult = (int)(iResult * m_fMajorFriendlyMod);
			bIgnoreInFriendlyTerritory = true;
			break;
		case MAJOR_CIV_APPROACH_NEUTRAL:
			iResult = (int)(iResult * m_fMajorNeutralMod);
			bIgnoreInFriendlyTerritory = true;
			break;
		}
	}
	else
	{
		switch(GET_PLAYER(m_ePlayer).GetDiplomacyAI()->GetMinorCivApproach(ePlayer))
		{
		case MINOR_CIV_APPROACH_IGNORE:
			iResult = (int)(iResult * m_fMinorNeutralrMod);
			bIgnoreInFriendlyTerritory = true;
			break;
		case MINOR_CIV_APPROACH_FRIENDLY:
			iResult = (int)(iResult * m_fMinorFriendlyMod);
			bIgnoreInFriendlyTerritory = true;
			break;
		case MINOR_CIV_APPROACH_BULLY:
			iResult = (int)(iResult * m_fMinorBullyMod);
			break;
		case MINOR_CIV_APPROACH_CONQUEST:
			iResult = (int)(iResult * m_fMinorConquestMod);
			break;
		}
	}

	// if the plot is in our own territory and, with the current approach, we should ignore danger values in our own territory
	// zero out the value
	if(pPlot && pPlot->getOwner() == m_ePlayer && bIgnoreInFriendlyTerritory)
	{
		iResult = 0;
	}

	return iResult;
}

//	------------------------------------------------------------------------------------------------
//	Returns true if the relationship of the danger plots owner and the input player and plot owner
//	would result in a 0 danger.  This helps avoid costly path finder calls if the end result will be 0.
bool CvDangerPlots::IsDangerByRelationshipZero(PlayerTypes ePlayer, CvPlot* pPlot)
{
	CvAssertMsg(pPlot, "No plot passed in?");
	bool bIgnoreInFriendlyTerritory = false;

	// Full value if a player we're at war with
	if(GET_TEAM(GET_PLAYER(m_ePlayer).getTeam()).isAtWar(GET_PLAYER(ePlayer).getTeam()))
	{
		return false;
	}

	// if it's a human player, ignore neutral units
	if(GET_PLAYER(m_ePlayer).isHuman())
	{
		return true;
	}

	bool bResultMultiplierIsZero = false;
	if(GET_PLAYER(m_ePlayer).isMinorCiv())  // if the evaluator is a minor civ
	{
		if(!GET_TEAM(GET_PLAYER(m_ePlayer).getTeam()).isAtWar(GET_PLAYER(ePlayer).getTeam()))  // and they're not at war with the other player
		{
			bIgnoreInFriendlyTerritory = true; // ignore friendly territory
		}
	}
	else if(!GET_PLAYER(ePlayer).isMinorCiv())
	{
		// should we be using bHideTrueFeelings?
		switch(GET_PLAYER(m_ePlayer).GetDiplomacyAI()->GetMajorCivApproach(ePlayer, /*bHideTrueFeelings*/ false))
		{
		case MAJOR_CIV_APPROACH_WAR:
			bResultMultiplierIsZero = m_fMajorWarMod == 0.f;
			break;
		case MAJOR_CIV_APPROACH_HOSTILE:
			bResultMultiplierIsZero = m_fMajorHostileMod == 0.f;
			bIgnoreInFriendlyTerritory = true;
			break;
		case MAJOR_CIV_APPROACH_DECEPTIVE:
			bResultMultiplierIsZero = m_fMajorDeceptiveMod == 0.f;
			bIgnoreInFriendlyTerritory = true;
			break;
		case MAJOR_CIV_APPROACH_GUARDED:
			bResultMultiplierIsZero = m_fMajorGuardedMod == 0.f;
			bIgnoreInFriendlyTerritory = true;
			break;
		case MAJOR_CIV_APPROACH_AFRAID:
			bResultMultiplierIsZero = m_fMajorAfraidMod == 0.f;
			bIgnoreInFriendlyTerritory = true;
			break;
		case MAJOR_CIV_APPROACH_FRIENDLY:
			bResultMultiplierIsZero = m_fMajorFriendlyMod == 0.f;
			bIgnoreInFriendlyTerritory = true;
			break;
		case MAJOR_CIV_APPROACH_NEUTRAL:
			bResultMultiplierIsZero = m_fMajorNeutralMod == 0.f;
			bIgnoreInFriendlyTerritory = true;
			break;
		}
	}
	else
	{
		switch(GET_PLAYER(m_ePlayer).GetDiplomacyAI()->GetMinorCivApproach(ePlayer))
		{
		case MINOR_CIV_APPROACH_IGNORE:
			bResultMultiplierIsZero = m_fMinorNeutralrMod == 0.f;
			bIgnoreInFriendlyTerritory = true;
			break;
		case MINOR_CIV_APPROACH_FRIENDLY:
			bResultMultiplierIsZero = m_fMinorFriendlyMod == 0.f;
			bIgnoreInFriendlyTerritory = true;
			break;
		case MINOR_CIV_APPROACH_BULLY:
			bResultMultiplierIsZero = (m_fMinorBullyMod == 0.f);
			break;
		case MINOR_CIV_APPROACH_CONQUEST:
			bResultMultiplierIsZero = m_fMinorConquestMod == 0.f;
			break;
		}
	}

	// if the plot is in our own territory and, with the current approach, we should ignore danger values in our own territory
	// zero out the value
	if(pPlot && pPlot->getOwner() == m_ePlayer && bIgnoreInFriendlyTerritory)
	{
		return true;
	}

	return bResultMultiplierIsZero;
}


/// Should this player be ignored when creating the danger plots?
bool CvDangerPlots::ShouldIgnorePlayer(PlayerTypes ePlayer)
{
	if(GET_PLAYER(m_ePlayer).isMinorCiv() != GET_PLAYER(ePlayer).isMinorCiv() && !GET_PLAYER(ePlayer).isBarbarian() && !GET_PLAYER(m_ePlayer).isBarbarian())
	{
		CvPlayer* pMinor = NULL;
		CvPlayer* pMajor;

		if(GET_PLAYER(m_ePlayer).isMinorCiv())
		{
			pMinor = &GET_PLAYER(m_ePlayer);
			pMajor = &GET_PLAYER(ePlayer);
		}
		else
		{
			pMinor = &GET_PLAYER(ePlayer);
			pMajor = &GET_PLAYER(m_ePlayer);
		}

		if(pMinor->GetMinorCivAI()->IsFriends(pMajor->GetID()))
		{
			return true;
		}

		// if we're a major, we should ignore minors that are not at war with us
		if (!GET_PLAYER(m_ePlayer).isMinorCiv())
		{
			TeamTypes eMajorTeam = pMajor->getTeam();
			TeamTypes eMinorTeam = pMinor->getTeam();
			if (!GET_TEAM(eMajorTeam).isAtWar(eMinorTeam))
			{
				return true;
			}
		}
	}

#if defined(MOD_DIPLOMACY_CIV4_FEATURES)
	//ignore if one is vassal of the other
	if ( MOD_DIPLOMACY_CIV4_FEATURES &&
		 (GET_TEAM(GET_PLAYER(m_ePlayer).getTeam()).IsVassal(GET_PLAYER(ePlayer).getTeam()) ||
		  GET_TEAM(GET_PLAYER(ePlayer).getTeam()).IsVassal(GET_PLAYER(m_ePlayer).getTeam())) )
		 return true;
#endif

	return false;
}

/// Should this unit be ignored when creating the danger plots?
bool CvDangerPlots::ShouldIgnoreUnit(CvUnit* pUnit, bool bIgnoreVisibility)
{
	if(!pUnit->IsCanAttack())
	{
		return true;
	}

	if(!pUnit->plot()->isVisible(GET_PLAYER(m_ePlayer).getTeam()))
	{
		return true;
	}

	if(pUnit->isInvisible(GET_PLAYER(m_ePlayer).getTeam(), false))
	{
		return true;
	}

	CvPlot* pPlot = pUnit->plot();
	CvAssertMsg(pPlot, "Plot is null?")

	if(NULL != pPlot && !pPlot->isVisibleOtherUnit(m_ePlayer) && !bIgnoreVisibility)
	{
		return true;
	}

	// fix post-gold!
	if(pUnit->getDomainType() == DOMAIN_AIR)
	{
		return true;
	}

	return false;
}

/// Should this city be ignored when creating the danger plots?
bool CvDangerPlots::ShouldIgnoreCity(CvCity* pCity, bool bIgnoreVisibility)
{
	// ignore unseen cities
	if(!pCity->isRevealed(GET_PLAYER(m_ePlayer).getTeam(), false)  && !bIgnoreVisibility)
	{
		return true;
	}

	return false;
}

/// Should this city be ignored when creating the danger plots?
bool CvDangerPlots::ShouldIgnoreCitadel(CvPlot* pCitadelPlot, bool bIgnoreVisibility)
{
	// ignore unseen cities
	if(!pCitadelPlot->isRevealed(GET_PLAYER(m_ePlayer).getTeam())  && !bIgnoreVisibility)
	{
		return true;
	}

	PlayerTypes eOwner = pCitadelPlot->getOwner();
	if(eOwner != NO_PLAYER)
	{
		// Our own citadels aren't dangerous
		if(eOwner == m_ePlayer)
		{
			return true;
		}

		if(!atWar(GET_PLAYER(m_ePlayer).getTeam(), GET_PLAYER(eOwner).getTeam()))
		{
			return true;
		}
	}

	return false;
}

//	-----------------------------------------------------------------------------------------------
/// Contains the calculations to do the danger value for the plot according to the unit
void CvDangerPlots::AssignUnitDangerValue(CvUnit* pUnit, CvPlot* pPlot, int iBaseCombatStrength)
{
	// MAJIK NUMBARS TO MOVE TO XML
#if defined(MOD_AI_SMART_V3)
	int iTurnsAway = 0;
#endif

	int iCombatValueCalc = 100;
	int iBaseUnitCombatValue = ((iBaseCombatStrength >= 0) ? iBaseCombatStrength : pUnit->GetBaseCombatStrengthConsideringDamage()) * iCombatValueCalc;
	// Combat capable?  If not, the calculations will always result in 0, so just skip it.
	if(iBaseUnitCombatValue > 0)
	{
		// Will any danger be zero'ed out?
		if(!IsDangerByRelationshipZero(pUnit->getOwner(), pPlot))
		{
			//int iDistance = plotDistance(pUnitPlot->getX(), pUnitPlot->getY(), pPlot->getX(), pPlot->getY());
			//int iRange = pUnit->baseMoves();
			//FAssertMsg(iRange > 0, "0 range? Uh oh");

			CvIgnoreUnitsPathFinder& kPathFinder = GC.getIgnoreUnitsPathFinder();
			kPathFinder.SetData(pUnit);

			int iPlotX = pPlot->getX();
			int iPlotY = pPlot->getY();
#if defined(MOD_AI_SMART_V3)
			if (MOD_AI_SMART_V3)
			{
				int pDistance = plotDistance(pUnit->getX(), pUnit->getY(), iPlotX, iPlotY);
				// Lest substract distance, will not greatly affect danger but will give distant = safer position.
				iBaseUnitCombatValue -= pDistance;
				//AMS: Is a ranged unit?
				if (pUnit->canRangeStrike())
				{
					// Plot is in range and can strike from current position
					if( pDistance <= pUnit->GetRange() && pUnit->canRangeStrikeAt(pPlot->getX(),pPlot->getY()))
					{
						iTurnsAway = 1;
					}
					else if(pDistance < pUnit->GetRangePlusMoveToshot())
					{
						if (kPathFinder.GeneratePath(pUnit->getX(), pUnit->getY(), iPlotX, iPlotY, 0, true /*bReuse*/))
						{
							iTurnsAway = 2;
						}
					}
					if (iTurnsAway == 0)
					{
						return;
					}
				}
			}
#endif

#if defined(MOD_AI_SMART_V3)
			if (!MOD_AI_SMART_V3 || iTurnsAway == 0)
			{
#endif
			// can the unit actually walk there
			if(!kPathFinder.GeneratePath(pUnit->getX(), pUnit->getY(), iPlotX, iPlotY, 0, true /*bReuse*/))
			{
				return;
			}

			CvAStarNode* pNode = kPathFinder.GetLastNode();
#if defined(MOD_AI_SMART_V3)
			if (MOD_AI_SMART_V3)
			{
				iTurnsAway = pNode->m_iData2;
				iTurnsAway = max(iTurnsAway, 1);
			}
#endif
#if defined(MOD_AI_SMART_V3)
			}
#endif

#if defined(MOD_AI_SMART_V3)
			if (!MOD_AI_SMART_V3)
			{
				CvAStarNode* pNode = kPathFinder.GetLastNode();
				iTurnsAway = pNode->m_iData2;
				iTurnsAway = max(iTurnsAway, 1);
			}
#else
			int iTurnsAway = pNode->m_iData2;
			iTurnsAway = max(iTurnsAway, 1);
#endif

			int iUnitCombatValue = iBaseUnitCombatValue / iTurnsAway;
			iUnitCombatValue = ModifyDangerByRelationship(pUnit->getOwner(), pPlot, iUnitCombatValue);
			AddDanger(iPlotX, iPlotY, iUnitCombatValue, iTurnsAway <= 1);
		}
	}
}

//	-----------------------------------------------------------------------------------------------
/// Contains the calculations to do the danger value for the plot according to the city
void CvDangerPlots::AssignCityDangerValue(CvCity* pCity, CvPlot* pPlot, int iCityStrength)
{
	int iCombatValue = (iCityStrength >= 0) ? iCityStrength : pCity->getStrengthValue();
	iCombatValue = ModifyDangerByRelationship(pCity->getOwner(), pPlot, iCombatValue);
	AddDanger(pPlot->getX(), pPlot->getY(), iCombatValue, false);
}

/// How much danger should we apply to a citadel?
int CvDangerPlots::GetDangerValueOfCitadel() const
{
	// Compute power of this player's strongest unit
	CvMilitaryAI* pMilitaryAI = GET_PLAYER(m_ePlayer).GetMilitaryAI();
	int iPower = pMilitaryAI->GetPowerOfStrongestBuildableUnit(DOMAIN_LAND);

	// Magic number to approximate danger from one turn of citadel damage
	return iPower * 50;
}

/// reads in danger plots info
void CvDangerPlots::Read(FDataStream& kStream)
{
	// Version number to maintain backwards compatibility
	uint uiVersion;
	kStream >> uiVersion;
	MOD_SERIALIZE_INIT_READ(kStream);

	kStream >> m_ePlayer;
	kStream >> m_bArrayAllocated;

	const int iMapPlots = GC.getMap().numPlots();
	const int iMaxPlots = (iMapPlots > 0) ? iMapPlots : 0;

	int iGridSize = 0;
	kStream >> iGridSize;
	if (iGridSize < 0)
	{
		CvAssertMsg(false, "CvDangerPlots::Read negative grid size");
		iGridSize = 0;
	}

	const int iEntriesToAllocate = (iGridSize <= iMaxPlots) ? iGridSize : iMaxPlots;
	m_DangerPlots.resize(iEntriesToAllocate);
	for (int i = 0; i < iEntriesToAllocate; i++)
	{
		kStream >> m_DangerPlots[i];
	}

	// Drain any extra entries within a sane cap (matches CvEconomicAI::Read) so the stream stays aligned
	const int iMaxSkip = (152 + 1) * (96 + 1);
	const int iSkipEnd = (iGridSize < iMaxSkip) ? iGridSize : iMaxSkip;
	for (int i = iEntriesToAllocate; i < iSkipEnd; i++)
	{
		int iDummy = 0;
		kStream >> iDummy;
	}

	if (m_bArrayAllocated && iGridSize != iMapPlots)
	{
		m_DangerPlots.resize(iMaxPlots);
		for (int i = 0; i < iMaxPlots; i++)
		{
			m_DangerPlots[i] = 0;
		}
		m_bArrayAllocated = (iMaxPlots > 0);
	}
	else if (iGridSize == 0)
	{
		m_bArrayAllocated = false;
	}

	// m_bDirty is not serialized; mark allocated arrays dirty so all MP peers rebuild identically after load
	m_bDirty = m_bArrayAllocated;
}

/// writes out danger plots info
void CvDangerPlots::Write(FDataStream& kStream) const
{
	// Current version number
	uint uiVersion = 1;
	kStream << uiVersion;
	MOD_SERIALIZE_INIT_WRITE(kStream);

	kStream << m_ePlayer;
	kStream << m_bArrayAllocated;

	// Only write what was allocated (0 if the array never was)
	int iGridSize = static_cast<int>(m_DangerPlots.size());
	kStream << iGridSize;
	for(int i = 0; i < iGridSize; i++)
	{
		kStream << m_DangerPlots[i];
	}
}

//	-----------------------------------------------------------------------------------------------
void CvDangerPlots::SetDirty()
{
	m_bDirty = true;
}
