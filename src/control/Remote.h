#ifndef __GTA_REMOTE_H__
#define __GTA_REMOTE_H__

class CRemote
{
public:
	static bool bFreeRoamMode;
	static bool GivePlayerRemoteControlledCar(float, float, float, float, uint16);
	static void TakeRemoteControlledCarFromPlayer(bool blowUp = true);
	static void CleanupRemoteOnResurrection(void);
};

#endif // __GTA_REMOTE_H__
