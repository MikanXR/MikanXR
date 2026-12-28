// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "RemoteInvitationKeeper.h"

#include <algorithm>

bool RemoteInvitationKeeper::wantsOpen(bool bKeepOpen, bool bCanOpen, const Observation& observed, double nowSeconds)
{
	const bool bIsStanding= observed.bHasInvitation && observed.state != eRemoteClientState::ended;

	if (bIsStanding)
	{
		m_bHadInvitation= true;
		m_bIsOpenScheduled= false;

		// A lobby that opened is a relay that works, so the next failure starts its waits over
		if (observed.state != eRemoteClientState::opening)
		{
			m_bLobbyOpened= true;
			m_retryDelaySeconds= k_firstRetryDelaySeconds;
		}

		return false;
	}

	if (!bKeepOpen)
	{
		m_bHadInvitation= false;
		m_bLobbyOpened= false;
		m_bIsOpenScheduled= false;
		m_retryDelaySeconds= k_firstRetryDelaySeconds;
		return false;
	}

	if (!bCanOpen)
	{
		return false;
	}

	if (!m_bIsOpenScheduled)
	{
		double waitSeconds= 0.0;

		if (m_bHadInvitation)
		{
			waitSeconds= m_bLobbyOpened ? k_reopenDelaySeconds : takeRetryDelay();
		}

		m_bHadInvitation= false;
		m_bLobbyOpened= false;
		m_bIsOpenScheduled= true;
		m_openDueSeconds= nowSeconds + waitSeconds;
	}

	if (nowSeconds < m_openDueSeconds)
	{
		return false;
	}

	// The owner opens one now. It counts as had from here, so one that ends before it is
	// ever seen standing is waited on like any other that failed.
	m_bIsOpenScheduled= false;
	m_bHadInvitation= true;
	return true;
}

void RemoteInvitationKeeper::noteOpenFailed(double nowSeconds)
{
	m_bIsOpenScheduled= true;
	m_openDueSeconds= nowSeconds + takeRetryDelay();
}

double RemoteInvitationKeeper::takeRetryDelay()
{
	const double delaySeconds= m_retryDelaySeconds;

	m_retryDelaySeconds= std::min(k_maxRetryDelaySeconds, m_retryDelaySeconds * 2.0);
	return delaySeconds;
}
