#include "common.h"

#include "General.h"
#include "FileMgr.h"
#include "Directory.h"
#include "CdStream.h"

bool
CDirectory::DirectoryInfo::IsValid(uint64 imageSectors) const
{
	// Offsets have 24 bits; Init2 rounds the largest entry up to an even sector count.
	if(!size || size >= INT32_MAX / CDSTREAM_SECTOR_SIZE || uint64(offset) + size > imageSectors ||
	   uint64(offset) + size > 0x1000000u || !memchr(name, '\0', sizeof(name)))
		return false;
	const char *dot = strchr(name, '.');
	return dot && dot != name && dot - name <= 19 && strlen(dot + 1) == 3;
}

CDirectory::CDirectory(int32 maxEntries)
 : numEntries(0), maxEntries(maxEntries)
{
	entries = new DirectoryInfo[maxEntries];
}

CDirectory::~CDirectory(void)
{
	delete[] entries;
}

void
CDirectory::ReadDirFile(const char *filename)
{
	int fd;
	DirectoryInfo dirinfo;

	fd = CFileMgr::OpenFile(filename, "rb");
	while(CFileMgr::Read(fd, (char*)&dirinfo, sizeof(dirinfo)))
		AddItem(dirinfo);
	CFileMgr::CloseFile(fd);
}

bool
CDirectory::WriteDirFile(const char *filename)
{
	int fd;
	size_t n;
	fd = CFileMgr::OpenFileForWriting(filename);
	n = CFileMgr::Write(fd, (char*)entries, numEntries*sizeof(DirectoryInfo));
	CFileMgr::CloseFile(fd);
	return n == numEntries*sizeof(DirectoryInfo);
}

void
CDirectory::AddItem(const DirectoryInfo &dirinfo)
{
#ifdef FIX_BUGS
	// don't add if already exists
	uint32 offset, size;
	if(FindItem(dirinfo.name, offset, size))
		return;
#endif
	if(numEntries >= maxEntries){
		Error("CDirectory: capacity %d reached, skipping %s\n", maxEntries, dirinfo.name);
		return;
	}
	entries[numEntries++] = dirinfo;
}

void
CDirectory::AddItem(const DirectoryInfo &dirinfo, int32 imgId)
{
	DirectoryInfo di = dirinfo;
	di.offset |= imgId<<24;
	AddItem(di);
}

bool
CDirectory::FindItem(const char *name, uint32 &offset, uint32 &size)
{
	int i;

	for(i = 0; i < numEntries; i++)
		if(!CGeneral::faststricmp(entries[i].name, name)){
			offset = entries[i].offset;
			size = entries[i].size;
			return true;
		}
	return false;
}
