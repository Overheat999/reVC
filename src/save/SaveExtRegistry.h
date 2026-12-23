#ifndef __GTA_SAVEEXTREGISTRY_H__
#define __GTA_SAVEEXTREGISTRY_H__

#ifdef FORK_VERSIONED_SAVES

// Extension chunks: everything this fork adds to a save lives in its own tagged block
// behind the 22 base blocks. The base blocks are frozen; new state never goes into them.
//
// To add a module, add one line to the table in SaveExtChunks.cpp. Nothing else in the
// save code has to change.
//
// On disk a chunk is: tag (4) version (2) reserved (2) payload (up to maxBytes).
// A chunk may only ever grow at its end. Bump the version when it does and let the
// loader read what the saved version has. A build that meets a newer version reads
// the part it knows.

#define SAVE_CHUNK_TAG(a, b, c, d) \
	((uint32)(uint8)(a) | ((uint32)(uint8)(b) << 8) | ((uint32)(uint8)(c) << 16) | ((uint32)(uint8)(d) << 24))

enum
{
	SAVE_EXT_MAX_BLOCKS = 64,                     // table entries a save may hold
	SAVE_CHUNK_HEADER_BYTES = 8,
	SAVE_EXT_BLOCK_CAPACITY = 1024 * 1024 - 16,   // room in the save buffer behind the block length
	SAVE_CHUNK_MAX_BYTES = SAVE_EXT_BLOCK_CAPACITY - SAVE_CHUNK_HEADER_BYTES,
};

// Bounded writer. Running out of room clears Ok() and drops the rest.
class CSaveWriter
{
	uint8 *m_start;
	uint8 *m_cur;
	uint8 *m_end;
	bool m_ok;
public:
	CSaveWriter(uint8 *buf, uint32 capacity) : m_start(buf), m_cur(buf), m_end(buf + capacity), m_ok(true) {}

	void PutBytes(const void *src, uint32 count)
	{
		if (!m_ok || (uint32)(m_end - m_cur) < count) {
			m_ok = false;
			return;
		}
		memcpy(m_cur, src, count);
		m_cur += count;
	}
	void PutU8(uint8 v) { PutBytes(&v, sizeof(v)); }
	void PutU16(uint16 v) { PutBytes(&v, sizeof(v)); }
	void PutU32(uint32 v) { PutBytes(&v, sizeof(v)); }
	void PutI32(int32 v) { PutBytes(&v, sizeof(v)); }
	void PutFloat(float v) { PutBytes(&v, sizeof(v)); }

	bool Ok(void) const { return m_ok; }
	uint32 Size(void) const { return (uint32)(m_cur - m_start); }
};

// Bounded reader. Reading past the end clears Ok() and leaves the target untouched.
class CSaveReader
{
	const uint8 *m_cur;
	const uint8 *m_end;
	bool m_ok;
public:
	CSaveReader(const uint8 *buf, uint32 size) : m_cur(buf), m_end(buf + size), m_ok(true) {}

	bool GetBytes(void *dst, uint32 count)
	{
		if (!m_ok || (uint32)(m_end - m_cur) < count) {
			m_ok = false;
			return false;
		}
		memcpy(dst, m_cur, count);
		m_cur += count;
		return true;
	}
	bool GetU8(uint8 &v) { return GetBytes(&v, sizeof(v)); }
	bool GetU16(uint16 &v) { return GetBytes(&v, sizeof(v)); }
	bool GetU32(uint32 &v) { return GetBytes(&v, sizeof(v)); }
	bool GetI32(int32 &v) { return GetBytes(&v, sizeof(v)); }
	bool GetFloat(float &v) { return GetBytes(&v, sizeof(v)); }

	bool Ok(void) const { return m_ok; }
	uint32 Remaining(void) const { return (uint32)(m_end - m_cur); }
};

struct SaveChunkDesc
{
	uint32 tag;         // SAVE_CHUNK_TAG, unique in the table, never reused for another layout
	uint16 version;     // version this build writes; it also reads every lower one
	uint32 maxBytes;    // payload limit; a save that needs more fails instead of overflowing
	const char *name;   // for the log

	void (*save)(CSaveWriter &w);                   // write the payload
	bool (*load)(uint16 version, CSaveReader &r);   // false: payload unusable
	void (*reset)(void);                            // back to new-game state; must not touch the world
	void (*missing)(void);                          // may be nil: the save has no usable chunk for this module
	void (*afterLoad)(void);                        // may be nil: every block is in, the file is closed
};

// SaveExtChunks.cpp
const SaveChunkDesc *GetSaveChunkTable(uint32 *count);

class CSaveExtRegistry
{
public:
	// New game, and at the start of every load.
	static void ResetAll(void);

	static uint32 GetCount(void);
	// Chunk header and payload of table entry index. False fails the save.
	static bool WriteChunk(uint32 index, uint8 *buf, uint32 capacity, uint32 *outSize);

	static void BeginLoad(void);
	// One extension block. False only for a block that is not a chunk at all.
	// Unknown tags are skipped; a chunk its module rejects is reset and counts as missing;
	// a chunk newer than this build is read as the newest version this build knows.
	static bool ReadChunk(const uint8 *buf, uint32 size);
	// After the file is closed: missing(), then afterLoad().
	static void EndLoad(void);
};

#endif // FORK_VERSIONED_SAVES

#endif // __GTA_SAVEEXTREGISTRY_H__
