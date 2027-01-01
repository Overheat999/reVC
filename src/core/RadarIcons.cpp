#include "common.h"

#include "RadarIcons.h"
#include "ForkText.h"
#include "Sprite2d.h"
#include "TxdStore.h"

struct RadarIcon
{
	const char *name;        // what a module asks for
	const char *texture;     // in models/radaricons.txd; res/radaricons/<texture>.png
	const char *legendKey;   // entry of data/text.ini
};

// The order gives the sprite numbers, from RADAR_ICON_FIRST on. No save holds one, so rows may
// be added anywhere.
static const RadarIcon s_aRadarIcons[] = {
	{ "carrier", "radar_carrier", "radar.carrier" },
	{ "carshop", "radar_carshop", "radar.carshop" },
};

enum { NUM_RADAR_ICONS = ARRAY_SIZE(s_aRadarIcons) };

static CSprite2d s_aRadarIconSprites[NUM_RADAR_ICONS];

void
CRadarIcons::LoadTextures(void)
{
	int32 slot = CTxdStore::FindTxdSlot("radaricons");
	if (slot == -1) {
		// CTxdStore::LoadTxd(slot, filename) retries forever on a missing file, so probe first.
		RwStream *probe = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, "MODELS/RADARICONS.TXD");
		if (probe == nil) {
			debug("RadarIcons: models/radaricons.txd not found, the fork's radar icons are not shown\n");
			return;
		}
		RwStreamClose(probe, nil);
		slot = CTxdStore::AddTxdSlot("radaricons");
		if (!CTxdStore::LoadTxd(slot, "MODELS/RADARICONS.TXD")) {
			debug("RadarIcons: models/radaricons.txd could not be read\n");
			CTxdStore::RemoveTxdSlot(slot);
			return;
		}
		CTxdStore::AddRef(slot);
	}
	CTxdStore::PushCurrentTxd();
	CTxdStore::SetCurrentTxd(slot);
	for (int32 i = 0; i < NUM_RADAR_ICONS; i++) {
		s_aRadarIconSprites[i].SetTexture(s_aRadarIcons[i].texture);
		if (s_aRadarIconSprites[i].m_pTexture == nil)
			debug("RadarIcons: models/radaricons.txd has no texture %s, the icon %s is not shown\n",
				s_aRadarIcons[i].texture, s_aRadarIcons[i].name);
	}
	CTxdStore::PopCurrentTxd();
}

void
CRadarIcons::Shutdown(void)
{
	for (int32 i = 0; i < NUM_RADAR_ICONS; i++)
		s_aRadarIconSprites[i].Delete();
}

int32
CRadarIcons::Find(const char *name)
{
	for (int32 i = 0; i < NUM_RADAR_ICONS; i++)
		if (strcmp(s_aRadarIcons[i].name, name) == 0)
			return s_aRadarIconSprites[i].m_pTexture != nil ? RADAR_ICON_FIRST + i : -1;
	return -1;
}

CSprite2d *
CRadarIcons::GetSprite(int32 sprite)
{
	const int32 i = RadarRules::IconIndex(sprite, NUM_RADAR_ICONS);
	return i >= 0 && s_aRadarIconSprites[i].m_pTexture != nil ? &s_aRadarIconSprites[i] : nil;
}

wchar *
CRadarIcons::GetLegendText(int32 sprite)
{
	const int32 i = RadarRules::IconIndex(sprite, NUM_RADAR_ICONS);
	return i >= 0 ? CForkText::Get(s_aRadarIcons[i].legendKey) : nil;
}
