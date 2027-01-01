#include "common.h"

#include "SaveExtRegistry.h"

static bool s_bTableChecked;
static uint32 s_nChunks;
static bool s_aValid[SAVE_EXT_MAX_BLOCKS];
static bool s_aLoaded[SAVE_EXT_MAX_BLOCKS];

// A broken table entry is a programming error. It is logged once and then refuses to save,
// so the mistake shows up on the first save instead of as a silently missing chunk.
static const SaveChunkDesc *
CheckedTable(void)
{
	uint32 count = 0;
	const SaveChunkDesc *table = GetSaveChunkTable(&count);
	if (s_bTableChecked)
		return table;
	s_bTableChecked = true;

	if (count > SAVE_EXT_MAX_BLOCKS) {
		debug("Save chunks: table holds %u entries, only %d are used\n", count, SAVE_EXT_MAX_BLOCKS);
		count = SAVE_EXT_MAX_BLOCKS;
	}
	s_nChunks = count;
	for (uint32 i = 0; i < count; i++) {
		const SaveChunkDesc &d = table[i];
		bool valid = d.tag != 0 && d.version != 0 && d.maxBytes != 0 && d.maxBytes <= SAVE_CHUNK_MAX_BYTES &&
			d.name != nil && d.save != nil && d.load != nil && d.reset != nil;
		for (uint32 j = 0; valid && j < i; j++)
			if (table[j].tag == d.tag)
				valid = false;
		s_aValid[i] = valid;
		if (!valid)
			debug("Save chunks: table entry %u (%s) is incomplete or reuses a tag\n", i, d.name ? d.name : "?");
	}
	return table;
}

void
CSaveExtRegistry::ResetAll(void)
{
	const SaveChunkDesc *table = CheckedTable();
	for (uint32 i = 0; i < s_nChunks; i++)
		if (s_aValid[i])
			table[i].reset();
}

uint32
CSaveExtRegistry::GetCount(void)
{
	CheckedTable();
	return s_nChunks;
}

bool
CSaveExtRegistry::WriteChunk(uint32 index, uint8 *buf, uint32 capacity, uint32 *outSize)
{
	const SaveChunkDesc *table = CheckedTable();
	*outSize = 0;
	if (index >= s_nChunks || !s_aValid[index] || capacity < SAVE_CHUNK_HEADER_BYTES) {
		debug("Save chunks: table entry %u cannot be written, the save is refused\n", index);
		return false;
	}
	const SaveChunkDesc &d = table[index];

	CSaveWriter header(buf, SAVE_CHUNK_HEADER_BYTES);
	header.PutU32(d.tag);
	header.PutU16(d.version);
	header.PutU16(0);

	uint32 room = capacity - SAVE_CHUNK_HEADER_BYTES;
	if (room > d.maxBytes)
		room = d.maxBytes;
	CSaveWriter body(buf + SAVE_CHUNK_HEADER_BYTES, room);
	d.save(body);
	if (!body.Ok()) {
		debug("Save chunk %s: payload does not fit in %u bytes\n", d.name, room);
		return false;
	}
	*outSize = SAVE_CHUNK_HEADER_BYTES + body.Size();
	return true;
}

void
CSaveExtRegistry::BeginLoad(void)
{
	CheckedTable();
	for (uint32 i = 0; i < SAVE_EXT_MAX_BLOCKS; i++)
		s_aLoaded[i] = false;
}

bool
CSaveExtRegistry::ReadChunk(const uint8 *buf, uint32 size)
{
	const SaveChunkDesc *table = CheckedTable();
	if (buf == nil || size < SAVE_CHUNK_HEADER_BYTES)
		return false;

	uint32 tag = 0;
	uint16 version = 0;
	uint16 reserved = 0;
	CSaveReader header(buf, SAVE_CHUNK_HEADER_BYTES);
	header.GetU32(tag);
	header.GetU16(version);
	header.GetU16(reserved);

	uint32 index = s_nChunks;
	for (uint32 i = 0; i < s_nChunks; i++) {
		if (s_aValid[i] && table[i].tag == tag) {
			index = i;
			break;
		}
	}
	if (index == s_nChunks) {
		// Written by a build that has a module this one lacks.
		debug("Save chunk %08X: unknown tag, skipped\n", tag);
		return true;
	}
	const SaveChunkDesc &d = table[index];
	if (s_aLoaded[index]) {
		debug("Save chunk %s: second copy ignored\n", d.name);
		return true;
	}
	if (version == 0) {
		debug("Save chunk %s: version 0, skipped\n", d.name);
		return true;
	}
	if (version > d.version) {
		// Chunks only grow at the end, so the part this build knows is still where it expects it.
		debug("Save chunk %s: version %u is newer than %u, reading the known part\n", d.name, version, d.version);
		version = d.version;
	}

	CSaveReader body(buf + SAVE_CHUNK_HEADER_BYTES, size - SAVE_CHUNK_HEADER_BYTES);
	if (d.load(version, body) && body.Ok()) {
		s_aLoaded[index] = true;
	} else {
		// Whatever the module took before it gave up is thrown away again.
		debug("Save chunk %s: payload rejected, module reset\n", d.name);
		d.reset();
	}
	return true;
}

bool
CSaveExtRegistry::EndLoad(bool requireAll)
{
	const SaveChunkDesc *table = CheckedTable();
	if (requireAll)
		for (uint32 i = 0; i < s_nChunks; i++)
			if (!s_aLoaded[i]) {
				Error("VC return: save chunk %u not restored\n", i);
				return false;
			}
	for (uint32 i = 0; i < s_nChunks; i++)
		if (s_aValid[i] && !s_aLoaded[i] && table[i].missing != nil)
			table[i].missing();
	for (uint32 i = 0; i < s_nChunks; i++)
		if (s_aValid[i] && table[i].afterLoad != nil)
			table[i].afterLoad();
	return true;
}
