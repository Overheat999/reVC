#ifndef FORK_CHECKS   // checks/ForkChecks.cpp brings stand-ins for the engine instead
#include "common.h"
#endif

#include "ForkText.h"
#include "DataFile.h"
#ifndef FORK_CHECKS
#include "ControllerConfig.h"
#include "Text.h"
#endif

// data/text.ini: one section per text, the section name is the key.
//
//   [hangar.title]
//   zh = ...
//   en = ...
//
// Rules, the same ones tools/check_text.py applies:
//   - a key is 1 to 39 characters of a-z, 0-9, '_' and '.'
//   - a text is UTF-8 and has no control characters
//   - '~' comes in pairs, and "~k~" is followed by "~NAME~" with NAME a control the game knows:
//     the font reads from a '~' to the next one and does not stop at the end of the text
//   - between two tokens there is no lone 'k' or '1', which would read as "~k~" or "~1~",
//     and no "{0}" that could become one: "{0}" there has other text beside it
//   - "{0}" is not inside a token
//   - a text is at most 127 characters with its numbers put in (each "~1~" counted as 11)
//   - a language that breaks a rule is left out and reported in the log; the other one is
//     shown instead, as it is when a language is not given at all
//   - an entry that ends up with no text, or whose key breaks the rule or is there already,
//     is dropped and reported; the others load

namespace {

const char kFile[] = "text.ini";

enum { NUMBER_CHARS = 11 };   // "-2147483648"

struct Entry
{
	char key[CForkText::MAX_KEY_CHARS];
	uint16 zh;   // where the text starts in s_pool; 0: not given
	uint16 en;
};

Entry s_entries[CForkText::MAX_TEXTS];     // in strcmp order of key
int32 s_nEntries;
wchar s_pool[CForkText::POOL_CHARS];       // s_pool[0] stays 0
int32 s_poolUsed = 1;

static_assert(CForkText::POOL_CHARS <= 0x10000, "Entry keeps places in the pool in 16 bits");

// The entry being read
char s_curKey[CForkText::MAX_KEY_CHARS];
int32 s_curRow;
wchar s_curZh[CForkText::MAX_TEXT_CHARS];
wchar s_curEn[CForkText::MAX_TEXT_CHARS];
bool s_bCurZh;
bool s_bCurEn;

bool
ValidKey(const char *key)
{
	const size_t len = strlen(key);
	if (len == 0 || len >= CForkText::MAX_KEY_CHARS)
		return false;
	for (size_t i = 0; i < len; i++) {
		const char c = key[i];
		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.'))
			return false;
	}
	return true;
}

// Where key is in s_entries, or where it would go.
int32
Search(const char *key, bool *found)
{
	int32 lo = 0;
	int32 hi = s_nEntries;
	while (lo < hi) {
		const int32 mid = (lo + hi) / 2;
		const int cmp = strcmp(key, s_entries[mid].key);
		if (cmp == 0) {
			*found = true;
			return mid;
		}
		if (cmp < 0)
			hi = mid;
		else
			lo = mid + 1;
	}
	*found = false;
	return lo;
}

int32
Length(const wchar *text)
{
	int32 n = 0;
	while (text[n] != 0)
		n++;
	return n;
}

// Takes an entry into the table. Its place there, or -1: the key is there already or there is no room.
int32
Insert(const char *key, const wchar *zh, const wchar *en)
{
	bool found;
	const int32 at = Search(key, &found);
	const int32 zhLen = Length(zh);
	const int32 enLen = Length(en);
	const int32 need = (zhLen != 0 ? zhLen + 1 : 0) + (enLen != 0 ? enLen + 1 : 0);
	if (found || s_nEntries >= CForkText::MAX_TEXTS || s_poolUsed + need > CForkText::POOL_CHARS)
		return -1;

	memmove(&s_entries[at + 1], &s_entries[at], (s_nEntries - at) * sizeof(Entry));
	s_nEntries++;
	Entry &e = s_entries[at];
	strcpy(e.key, key);
	e.zh = 0;
	e.en = 0;
	if (zhLen != 0) {
		e.zh = (uint16)s_poolUsed;
		memcpy(&s_pool[s_poolUsed], zh, (zhLen + 1) * sizeof(wchar));
		s_poolUsed += zhLen + 1;
	}
	if (enLen != 0) {
		e.en = (uint16)s_poolUsed;
		memcpy(&s_pool[s_poolUsed], en, (enLen + 1) * sizeof(wchar));
		s_poolUsed += enLen + 1;
	}
	return at;
}

wchar *
TextOf(const Entry &e)
{
	const uint16 wanted = CText::IsUiChinese() ? e.zh : e.en;
	return &s_pool[wanted != 0 ? wanted : (e.zh != 0 ? e.zh : e.en)];
}

// "~k~~NAME~": how long the NAME is that CMessages::InsertPlayerControlKeysInString will take at
// text, which is the first control whose name the text starts with. 0: it will take none.
int32
ControlNameLength(const wchar *text)
{
	for (int32 action = 0; action < MAX_CONTROLLERACTIONS; action++) {
		const wchar *name = ControlsManager.m_aActionNames[action];
		int32 n = 0;
		while (name[n] != 0 && name[n] == text[n])
			n++;
		if (n != 0 && name[n] == 0)
			return n;
	}
	return 0;
}

// What is wrong with a text, or nil.
//
// The font walks a text from one '~' to the next without looking for its end, and CMessages
// finds "~k~" and "~1~" character by character: the end of one token, a lone 'k' or '1' and the
// start of the next token read as one of them, and what is left behind is a '~' with no partner.
// A text that passes here has every '~' answered, as written and after the numbers, the
// controls' keys and a name for "{0}" have been put in.
const char *
Problem(const wchar *text)
{
	int32 length = 0;
	int32 numbers = 0;
	bool afterToken = false;   // a token has closed; what follows it is being counted
	int32 plain = 0;           // characters since then, "{0}" aside
	wchar lastPlain = 0;
	int32 holes = 0;           // "{0}" since then
	for (int32 i = 0; text[i] != 0; i++, length++) {
		if (text[i] < 32 || text[i] == 127)
			return "control character in the text";
		if (text[i] != '~') {
			if (text[i] == '{' && text[i + 1] == '0' && text[i + 2] == '}') {
				holes++;
				length += 2;
				i += 2;
			} else {
				plain++;
				lastPlain = text[i];
			}
			continue;
		}

		// A token starts: look at what stands between it and the token before.
		if (afterToken) {
			const bool lone = plain == 1 && (lastPlain == 'k' || lastPlain == '1');
			if (holes == 0 && lone)
				return "a lone 'k' or '1' between two ~ tokens reads as ~k~ or ~1~";
			if (holes != 0 && (lone || plain == 0))
				return "{0} between two ~ tokens needs more beside it than nothing, 'k' or '1'";
		}

		int32 end = i + 1;
		while (text[end] != 0 && text[end] != '~')
			end++;
		if (text[end] == 0)
			return "a '~' without its partner";
		if (end == i + 2 && text[i + 1] == 'k') {
			// The control's name follows in a token of its own, and the two are replaced as one.
			const int32 name = end + 2;
			const int32 nameLength = text[end + 1] == '~' ? ControlNameLength(&text[name]) : 0;
			if (nameLength == 0 || text[name + nameLength] != '~')
				return "~k~ is not followed by ~NAME~ with the name of a control";
			end = name + nameLength;
		} else {
			for (int32 j = i + 1; j < end; j++) {
				if (text[j] == '{')
					return "{0} inside a ~ token";
			}
			if (end == i + 2 && text[i + 1] == '1')
				numbers++;
		}
		length += end - i;
		i = end;
		afterToken = true;
		plain = 0;
		holes = 0;
	}
	if (length + numbers * (NUMBER_CHARS - 3) > CForkText::MAX_TEXT_CHARS - 1)
		return "longer than 127 characters once its numbers are in";
	return nil;
}

// One language of the entry being read. What cannot be used is left out, and the entry goes on.
void
ReadText(const char *value, wchar *dst, bool *given, int32 row)
{
	if (*given) {
		DataFile::Warn(kFile, row, "the same language twice, only the first line counts");
		return;
	}
	*given = true;
	const char *problem = DataFile::Utf8ToWide(value, dst, CForkText::MAX_TEXT_CHARS) ? Problem(dst)
		: "not UTF-8, or longer than 127 characters";
	if (problem != nil) {
		DataFile::Warn(kFile, row, problem);
		DataFile::Warn(kFile, row, "this language is left out");
		dst[0] = 0;
	}
}

void
Clear(void)
{
	s_nEntries = 0;
	s_pool[0] = 0;
	s_poolUsed = 1;
}

} // namespace

void
CForkText::Load(void)
{
	Clear();

	bool present = false;
	const bool ok = DataFile::ReadSections(kFile, false, present,
		[](const char *name, int row) -> bool {
			if (!ValidKey(name)) {
				DataFile::Warn(kFile, row, "a key is 1 to 39 characters of a-z, 0-9, _ and .");
				return false;
			}
			bool found;
			Search(name, &found);
			if (found) {
				DataFile::Warn(kFile, row, "key used twice, the first entry stays");
				return false;
			}
			strcpy(s_curKey, name);
			s_curRow = row;
			s_curZh[0] = 0;
			s_curEn[0] = 0;
			s_bCurZh = false;
			s_bCurEn = false;
			return true;
		},
		[](const char *key, const char *value, int row) -> bool {
			if (DataFile::Same(key, "zh"))
				ReadText(value, s_curZh, &s_bCurZh, row);
			else if (DataFile::Same(key, "en"))
				ReadText(value, s_curEn, &s_bCurEn, row);
			else
				DataFile::Warn(kFile, row, "unknown key, skipped");
			return true;
		},
		[]() {
			if (s_curZh[0] == 0 && s_curEn[0] == 0)
				DataFile::Warn(kFile, s_curRow, "entry has no text, dropped");
			else if (Insert(s_curKey, s_curZh, s_curEn) < 0)
				DataFile::Warn(kFile, s_curRow, "the text table is full, entry dropped");
		});
	if (!ok)
		Clear();   // a file that cannot be read to its end counts as no file

	if (!present)
		debug("Text: DATA\\%s not found: the fork's texts show as their keys\n", kFile);
	else
		debug("Text: %d entries from DATA\\%s\n", s_nEntries, kFile);
}

wchar *
CForkText::Get(const char *key)
{
	static wchar noText[] = { '?', 0 };
	if (key == nil)
		return noText;

	bool found;
	int32 at = Search(key, &found);
	if (!found) {
		// Shown as its key from now on: a typo in the code or an entry missing from the file
		// is there to see, and the log says it once.
		if (!ValidKey(key))
			return noText;
		wchar wide[MAX_KEY_CHARS];
		int32 n = 0;
		for (; key[n] != '\0'; n++)
			wide[n] = (uint8)key[n];
		wide[n] = 0;
		const wchar none = 0;
		at = Insert(key, wide, &none);
		if (at < 0)
			return noText;
		debug("Text: '%s' is not in DATA\\%s\n", key, kFile);
	}
	return TextOf(s_entries[at]);
}

wchar *
CForkText::FindGxtFallback(const char *gxtKey)
{
	char key[MAX_KEY_CHARS] = "gxt.";
	int32 n = 4;
	for (; *gxtKey != '\0'; gxtKey++) {
		if (n >= MAX_KEY_CHARS - 1)
			return nil;
		const char c = *gxtKey;
		key[n++] = c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c;
	}
	key[n] = '\0';

	bool found;
	const int32 at = Search(key, &found);
	return found ? TextOf(s_entries[at]) : nil;
}

void
CForkText::Fill(wchar *dst, int32 capacity, const wchar *pattern, const wchar *arg)
{
	if (capacity <= 0)
		return;
	int32 n = 0;
	int32 token = -1;   // where a '~' token that is not closed yet starts in dst
	int32 key = -1;     // where a "~k~" starts that has just closed: the control's name is still to come
	while (*pattern != 0 && n < capacity - 1) {
		if (pattern[0] == '{' && pattern[1] == '0' && pattern[2] == '}') {
			for (const wchar *a = arg; a != nil && *a != 0 && n < capacity - 1; a++)
				dst[n++] = *a;
			pattern += 3;
			key = -1;
			continue;
		}
		if (*pattern != '~') {
			if (token < 0)
				key = -1;
		} else if (token < 0) {
			token = key >= 0 ? key : n;   // "~NAME~" stays or goes with the "~k~" before it
			key = -1;
		} else {
			key = n - token == 2 && dst[token + 1] == 'k' ? token : -1;
			token = -1;
		}
		dst[n++] = *pattern++;
	}
	// The font reads on from a '~' until the next one, and CMessages from "~k~" into the name:
	// a text that is cut inside either ends before it.
	dst[token >= 0 ? token : key >= 0 ? key : n] = 0;
}
