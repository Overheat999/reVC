#ifndef __GTA_FORKTEXT_H__
#define __GTA_FORKTEXT_H__

// What this fork says to the player, Chinese and English side by side in data/text.ini.
//
// The GXT stays what the original game and its translation bring. A text of the fork is an
// entry of data/text.ini and is asked for by its key; which of the two languages comes back
// follows the loaded GXT (CText::IsUiChinese). tools/check_text.py compares the keys the
// code asks for with the keys the file has.
class CForkText
{
public:
	enum {
		MAX_TEXTS = 256,
		MAX_KEY_CHARS = 40,       // with the terminator
		MAX_TEXT_CHARS = 128,     // of one text, with the terminator and with its numbers put in: what a big message holds
		POOL_CHARS = 24 * 1024,   // all texts together
	};

	// GAMESTAGE_LOAD_DATA: read data/text.ini. Texts handed out before are not to be kept across it.
	static void Load(void);

	// The text of key in the UI language, or in the other one when the entry has only that.
	// Never nil: a key the file does not have comes back as the key itself and is logged once.
	static wchar *Get(const char *key);

	// For CText::Get: what to show for a key the GXT does not have. The entry "gxt.<key>",
	// key in lower case; nil when there is none.
	static wchar *FindGxtFallback(const char *gxtKey);

	// Copies pattern to dst with every "{0}" replaced by arg. dst holds capacity characters
	// and is always terminated; it is not pattern or arg. What does not fit is cut off, in
	// front of a '~' token rather than inside it. arg is plain text: no '~', no control characters.
	static void Fill(wchar *dst, int32 capacity, const wchar *pattern, const wchar *arg);
};

#endif // __GTA_FORKTEXT_H__
