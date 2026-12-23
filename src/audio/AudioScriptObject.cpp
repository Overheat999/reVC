#include "common.h"

#include "AudioScriptObject.h"
#include "Pools.h"
#include "DMAudio.h"
#include "SaveBuf.h"

cAudioScriptObject::cAudioScriptObject()
{
	Reset();
};

cAudioScriptObject::~cAudioScriptObject()
{
	Reset();
};

void
cAudioScriptObject::Reset()
{
	AudioId = SCRIPT_SOUND_INVALID;
	Posn = CVector(0.0f, 0.0f, 0.0f);
	AudioEntity = AEHANDLE_NONE;
}

void *
cAudioScriptObject::operator new(size_t sz) throw()
{
	return CPools::GetAudioScriptObjectPool()->New();
}

void *
cAudioScriptObject::operator new(size_t sz, int handle) throw()
{
	return CPools::GetAudioScriptObjectPool()->New(handle);
}

void
cAudioScriptObject::operator delete(void *p, size_t sz) throw()
{
	CPools::GetAudioScriptObjectPool()->Delete((cAudioScriptObject *)p);
}

void
cAudioScriptObject::operator delete(void *p, int handle) throw()
{
	CPools::GetAudioScriptObjectPool()->Delete((cAudioScriptObject *)p);
}

#ifdef FORK_VERSIONED_SAVES
// One object in a save: pool handle, sound id, position (18 bytes). The audio entity is made again on load.
static const uint32 kSavedAudioObjectBytes = sizeof(int32) + sizeof(int16) + 3 * sizeof(float);
#endif

void
cAudioScriptObject::LoadAllAudioScriptObjects(uint8 *buf, uint32 size)
{
	INITSAVEBUF

#ifdef FORK_VERSIONED_SAVES
	if (size < SAVE_HEADER_SIZE + sizeof(int32)) {
		SaveLoadFail("audio script objects: block too short");
		return;
	}
	CheckSaveHeader(buf, 'A', 'U', 'D', '\0', size - SAVE_HEADER_SIZE);

	int32 pool_size;
	ReadSaveBuf(&pool_size, buf);
	if (pool_size < 0 || (uint32)pool_size > (size - (SAVE_HEADER_SIZE + sizeof(int32))) / kSavedAudioObjectBytes) {
		SaveLoadFail("audio script objects: count");
		return;
	}
	for (int32 i = 0; i < pool_size; i++) {
		int32 handle;
		int16 audioId;
		CVector posn;
		ReadSaveBuf(&handle, buf);
		ReadSaveBuf(&audioId, buf);
		ReadSaveBuf(&posn.x, buf);
		ReadSaveBuf(&posn.y, buf);
		ReadSaveBuf(&posn.z, buf);
		if (handle < 0 || (handle >> 8) >= CPools::GetAudioScriptObjectPool()->GetSize())
			continue;
		cAudioScriptObject *p = new(handle) cAudioScriptObject;
		if (p == nil)
			continue;
		p->AudioId = audioId;
		p->Posn = posn;
		p->AudioEntity = DMAudio.CreateLoopingScriptObject(p);
	}
#else
	CheckSaveHeader(buf, 'A', 'U', 'D', '\0', size - SAVE_HEADER_SIZE);

	int32 pool_size;
	ReadSaveBuf(&pool_size, buf);
	for (int32 i = 0; i < pool_size; i++) {
		int32 handle;
		ReadSaveBuf(&handle, buf);
		cAudioScriptObject *p = new(handle) cAudioScriptObject;
		assert(p != nil);
		ReadSaveBuf(p, buf);
		p->AudioEntity = DMAudio.CreateLoopingScriptObject(p);
	}
#endif

	VALIDATESAVEBUF(size);
}

void
cAudioScriptObject::SaveAllAudioScriptObjects(uint8 *buf, uint32 *size)
{
	INITSAVEBUF

	int32 pool_size = CPools::GetAudioScriptObjectPool()->GetNoOfUsedSpaces();
#ifdef FORK_VERSIONED_SAVES
	*size = SAVE_HEADER_SIZE + sizeof(int32) + pool_size * kSavedAudioObjectBytes;
#else
	*size = SAVE_HEADER_SIZE + sizeof(int32) + pool_size * (sizeof(cAudioScriptObject) + sizeof(int32));
#endif
	WriteSaveHeader(buf, 'A', 'U', 'D', '\0', *size - SAVE_HEADER_SIZE);
	WriteSaveBuf(buf, pool_size);

	int32 i = CPools::GetAudioScriptObjectPool()->GetSize();
	while (i--) {
		cAudioScriptObject *p = CPools::GetAudioScriptObjectPool()->GetSlot(i);
		if (p != nil) {
			WriteSaveBuf(buf, CPools::GetAudioScriptObjectPool()->GetIndex(p));
#ifdef FORK_VERSIONED_SAVES
			WriteSaveBuf(buf, p->AudioId);
			WriteSaveBuf(buf, p->Posn.x);
			WriteSaveBuf(buf, p->Posn.y);
			WriteSaveBuf(buf, p->Posn.z);
#else
			WriteSaveBuf(buf, *p);
#endif
		}
	}

	VALIDATESAVEBUF(*size);
}

void
PlayOneShotScriptObject(uint8 id, CVector const &pos)
{
	if (!DMAudio.IsAudioInitialised()) return;

	cAudioScriptObject *audioScriptObject = new cAudioScriptObject();
	audioScriptObject->Posn = pos;
	audioScriptObject->AudioId = id;
	audioScriptObject->AudioEntity = AEHANDLE_NONE;
	DMAudio.CreateOneShotScriptObject(audioScriptObject);
}
