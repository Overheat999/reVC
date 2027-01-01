#define WITHWINDOWS
#include "common.h"
#include "crossplatform.h"

#include <stdlib.h>

#include "FileMgr.h"
#include "Font.h"
#ifdef MORE_LANGUAGES
#include "Game.h"
#endif
#include "GenericGameStorage.h"
#include "Messages.h"
#include "PCSave.h"
#include "ActivitySlot.h"
#include "MapMode.h"
#include "Text.h"

const char* _psGetUserFilesFolder();

C_PcSave PcSaveHelper;

void
C_PcSave::SetSaveDirectory(const char *path)
{
#if defined ANDROID || defined __APPLE__
	sprintf(DefaultPCSaveFileName, "%s/%s", path, "reVCAcesf");
#if defined ANDROID
    debug("SetSaveDirectory: %s", DefaultPCSaveFileName);
#endif
#else
    sprintf(DefaultPCSaveFileName, "%s\\%s", path, "reVCAcesf");
#endif
}

bool
C_PcSave::DeleteSlot(int32 slot)
{
	if (!MapMode::HasFeature(MAPFEAT_ALLOW_SAVE) || slot < 0 || slot >= SLOT_COUNT) {
		nErrorCode = SAVESTATUS_ERR_SAVE_WRITE;
		Error("Save deletion rejected for slot %d on map %d\n", slot, (int)MapMode::Active());
		return false;
	}
#ifdef FIX_BUGS
	char FileName[MAX_PATH];
#else
	char FileName[200];
#endif

	PcSaveHelper.nErrorCode = SAVESTATUS_SUCCESSFUL;
	sprintf(FileName, "%s%i.b", DefaultPCSaveFileName, slot + 1);
#ifdef FIX_BUGS
#ifdef _WIN32
	if (DeleteFile(FileName) == 0) {
#else
	if (DeleteFile(FileName) != 0) {
#endif
		PcSaveHelper.nErrorCode = SAVESTATUS_ERR_SAVE_CLOSE;
		return false;
	}
#else
	DeleteFile(FileName);
#endif
	SlotSaveDate[slot][0] = '\0';
	return true;
}

static bool
CreateSaveTempFile(const char *savePath, char (&tempPath)[MAX_PATH])
{
#ifdef _WIN32
	char directory[MAX_PATH];
	char *fileName = nil;
	DWORD length = GetFullPathNameA(savePath, MAX_PATH, directory, &fileName);
	if (length == 0 || length >= MAX_PATH || !fileName)
		return false;
	*fileName = '\0';
	return GetTempFileNameA(directory, "rvc", 0, tempPath) != 0;
#else
	int length = snprintf(tempPath, sizeof(tempPath), "%s.tmp.XXXXXX", savePath);
	if (length < 0 || length >= (int)sizeof(tempPath))
		return false;
	int fd = mkstemp(tempPath);
	if (fd < 0)
		return false;
	if (close(fd) != 0) {
		unlink(tempPath);
		return false;
	}
	return true;
#endif
}

int8
C_PcSave::SaveSlot(int32 slot)
{
	if (!MapMode::HasFeature(MAPFEAT_ALLOW_SAVE) || CActivitySlot::BlockSave()) {
		nErrorCode = SAVESTATUS_ERR_SAVE_WRITE;
		return 2;
	}
	MakeValidSaveName(slot);
	nErrorCode = SAVESTATUS_SUCCESSFUL;
	_psGetUserFilesFolder();

	// Use the same path spelling as CFileMgr on case-sensitive systems.
	char savePath[MAX_PATH];
#ifdef _WIN32
	int length = snprintf(savePath, sizeof(savePath), "%s", ValidSaveName);
#else
	char *resolvedPath = casepath(ValidSaveName);
	int length = snprintf(savePath, sizeof(savePath), "%s", resolvedPath ? resolvedPath : ValidSaveName);
	free(resolvedPath);
#endif
	char tempPath[MAX_PATH];
	if (length < 0 || length >= (int)sizeof(savePath) || !CreateSaveTempFile(savePath, tempPath)) {
		nErrorCode = SAVESTATUS_ERR_SAVE_CREATE;
		return 2;
	}

	int file = CFileMgr::OpenFile(tempPath, "wb");
	if (file == 0) {
		remove(tempPath);
		nErrorCode = SAVESTATUS_ERR_SAVE_CREATE;
		return 2;
	}

#ifdef MISSION_REPLAY
	if (!IsQuickSave)
#endif
		DoGameSpecificStuffBeforeSave();

	bool saved = GenericSave(file);
	if (CFileMgr::CloseFile(file) != 0) {
		nErrorCode = SAVESTATUS_ERR_SAVE_CLOSE;
		saved = false;
	}
	if (saved) {
#ifdef _WIN32
		if (MoveFileExA(tempPath, savePath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
#else
		if (rename(tempPath, savePath) == 0)
#endif
			return 0;
		nErrorCode = SAVESTATUS_ERR_SAVE_WRITE;
	}
	remove(tempPath);
	return 2;
}

bool
C_PcSave::PcClassSaveRoutine(int32 file, uint8 *data, uint32 size)
{
	const size_t paddedSize = align4bytes(size);
	if (CFileMgr::Write(file, (const char*)&size, sizeof(size)) != sizeof(size) ||
	    CFileMgr::Write(file, (const char*)data, paddedSize) != paddedSize) {
		nErrorCode = SAVESTATUS_ERR_SAVE_WRITE;
		strncpy(SaveFileNameJustSaved, ValidSaveName, sizeof(SaveFileNameJustSaved) - 1);
		return false;
	}

	CheckSum += (uint8) size;
	CheckSum += (uint8) (size >> 8);
	CheckSum += (uint8) (size >> 16);
	CheckSum += (uint8) (size >> 24);
	for (size_t i = 0; i < paddedSize; i++)
		CheckSum += data[i];

	return true;
}

void
C_PcSave::PopulateSlotInfo()
{
	for (int i = 0; i < SLOT_COUNT; i++) {
		Slots[i] = SLOT_EMPTY;
		SlotFileName[i][0] = '\0';
		SlotSaveDate[i][0] = '\0';
	}
	if (!MapMode::HasFeature(MAPFEAT_ALLOW_SAVE))
		return;
	for (int i = 0; i < SLOT_COUNT; i++) {
#ifdef FIX_BUGS
		char savename[MAX_PATH];
#else
		char savename[52];
#endif
		struct {
			int size;
			wchar FileName[24];
			SYSTEMTIME SaveDateTime;
		} header;
		sprintf(savename, "%s%i%s", DefaultPCSaveFileName, i + 1, ".b");
		int file = CFileMgr::OpenFile(savename, "rb");
		if (file != 0) {
			CFileMgr::Read(file, (char*)&header, sizeof(header));
			if (strncmp((char*)&header, TopLineEmptyFile, sizeof(TopLineEmptyFile)-1) != 0) {
				Slots[i] = SLOT_OK;
				memcpy(SlotFileName[i], &header.FileName, sizeof(header.FileName));
				
				SlotFileName[i][24] = '\0';
			}
			CFileMgr::CloseFile(file);
		}
		if (Slots[i] == SLOT_OK) {
			if (CheckDataNotCorrupt(i, savename)) {
				SYSTEMTIME st;
				memcpy(&st, &header.SaveDateTime, sizeof(SYSTEMTIME));
				const char *month;
				switch (st.wMonth)
				{
				case 1: month = "JAN"; break;
				case 2: month = "FEB"; break;
				case 3: month = "MAR"; break;
				case 4: month = "APR"; break;
				case 5: month = "MAY"; break;
				case 6: month = "JUN"; break;
				case 7: month = "JUL"; break;
				case 8: month = "AUG"; break;
				case 9: month = "SEP"; break;
				case 10: month = "OCT"; break;
				case 11: month = "NOV"; break;
				case 12: month = "DEC"; break;
				default: assert(0);
				}
				char date[70];
#ifdef MORE_LANGUAGES
				if (CGame::japaneseGame)
					sprintf(date, "%02d %02d %04d %02d:%02d:%02d", st.wDay, st.wMonth, st.wYear, st.wHour, st.wMinute, st.wSecond);
				else
#endif // MORE_LANGUAGES
					sprintf(date, "%02d %s %04d %02d:%02d:%02d", st.wDay, UnicodeToAsciiForSaveLoad(TheText.Get(month)), st.wYear, st.wHour, st.wMinute, st.wSecond);
				AsciiToUnicode(date, SlotSaveDate[i]);

			} else {
				CMessages::InsertNumberInString(TheText.Get("FEC_SLC"), i + 1, -1, -1, -1, -1, -1, SlotFileName[i]);
				Slots[i] = SLOT_CORRUPTED;
			}
		}
	}
}
