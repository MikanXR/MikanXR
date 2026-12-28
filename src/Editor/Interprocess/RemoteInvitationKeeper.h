// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IRemoteClientHost.h"

// When an owner that keeps its invitation open should open one: at once when it has never
// had one, a short while after one whose lobby had opened ends, and after a wait that
// doubles each time one fails to open, so a relay that is down is not asked every tick.
//
// It decides and keeps time. Opening the invitation is its owner's, which tells it when
// that fails. Time is whatever clock the owner passes, in seconds, so long as it only
// moves forward.
class RemoteInvitationKeeper
{
public:
	// The wait after an invitation that had its lobby, such as one whose client left
	static constexpr double k_reopenDelaySeconds= 2.0;
	// The first wait after one that never had its lobby, and the longest
	static constexpr double k_firstRetryDelaySeconds= 2.0;
	static constexpr double k_maxRetryDelaySeconds= 60.0;

	// The owner's invitation as it stands this tick
	struct Observation
	{
		bool bHasInvitation= false;
		// Read only with an invitation
		eRemoteClientState state= eRemoteClientState::opening;
	};

	// True when the owner should open an invitation now.
	// bKeepOpen is the owner's switch. With it off nothing is asked for and what was learned
	// is forgotten, so turning it on opens an invitation at once.
	// bCanOpen is false while opening is known to be impossible, which costs no wait.
	bool wantsOpen(bool bKeepOpen, bool bCanOpen, const Observation& observed, double nowSeconds);

	// The owner tried to open an invitation when told to and could not
	void noteOpenFailed(double nowSeconds);

private:
	double takeRetryDelay();

	// The invitation last seen standing, and whether its lobby had opened
	bool m_bHadInvitation= false;
	bool m_bLobbyOpened= false;
	// The next open is timed, and when it is due
	bool m_bIsOpenScheduled= false;
	double m_openDueSeconds= 0.0;
	double m_retryDelaySeconds= k_firstRetryDelaySeconds;
};
