#pragma once
#ifndef FORK_CHECKS   // checks/ForkChecks.cpp brings stand-ins for the engine instead
#include "common.h"
#endif
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#ifndef FORK_CHECKS
#include "FileMgr.h"
#include "General.h"
#endif

// Reading the fork's text files under DATA: one line reader, the checks a value goes through,
// and the two ways a file can be laid out.
//
//   Read          every line goes to the caller; the first line it refuses rejects the file.
//                 For files the game cannot run without or with a mistake in: vehicles, peds.
//   ReadSections  an INI of [sections]; a mistake costs the section it is in and nothing else.
//                 For files of independent entries: properties, texts.
//
// Both reject a file that cannot be read as text at all: a line of 1024 bytes or more, a NUL,
// a CR that is not followed by LF. A UTF-8 byte order mark is skipped.
namespace DataFile {

inline bool Same(const char *a, const char *b)
{
	return !CGeneral::faststricmp(a, b);
}

inline bool Identifier(const char *s, size_t capacity)
{
	if (!s || !*s || strlen(s) >= capacity)
		return false;
	for (; *s; ++s)
		if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') ||
		      (*s >= '0' && *s <= '9') || *s == '_' || *s == '-'))
			return false;
	return true;
}

inline char *Trim(char *s)
{
	s += strspn(s, " \t");
	char *end = s + strlen(s);
	while (end > s && (end[-1] == ' ' || end[-1] == '\t'))
		--end;
	*end = '\0';
	return s;
}

inline bool Integer(const char *s, int32 lo, int32 hi, int32 &out)
{
	char *end;
	errno = 0;
	const long n = strtol(s, &end, 10);
	if (errno || end == s || *end || n < lo || n > hi)
		return false;
	out = (int32)n;
	return true;
}

inline bool Hex(const char *s, uint32 &out)
{
	char *end;
	errno = 0;
	const unsigned long n = strtoul(s, &end, 16);
	if (errno || end == s || *end || *s == '-' || *s == '+' || n > 0xFFFFFFFFUL)
		return false;
	out = (uint32)n;
	return true;
}

inline bool Number(const char *s, float &out, double lo = -1.0e7, double hi = 1.0e7)
{
	char *end;
	errno = 0;
	const double n = strtod(s, &end);
	if (errno || end == s || *end || !std::isfinite(n) || n < lo || n > hi)
		return false;
	out = (float)n;
	return n == 0.0 || out != 0.0f;
}

// UTF-8 to the game's 16-bit text: at most capacity - 1 characters, always terminated.
// A byte sequence that is not well-formed UTF-8, and a character beyond 16 bits, becomes one '?'.
// True when every sequence was well formed and the whole text fitted.
inline bool Utf8ToWide(const char *src, wchar *dst, size_t capacity)
{
	if (capacity == 0)
		return false;
	const uint8 *s = (const uint8 *)src;
	size_t n = 0;
	bool clean = true;
	while (*s) {
		if (n + 1 >= capacity) {
			clean = false;
			break;
		}
		uint32 c = *s++;
		if (c >= 0x80) {
			const int more = c >= 0xC2 && c <= 0xDF ? 1 : c >= 0xE0 && c <= 0xEF ? 2 : c >= 0xF0 && c <= 0xF4 ? 3 : 0;
			bool valid = more != 0;
			c &= 0x3Fu >> more;
			for (int i = 0; valid && i < more; ++i) {
				if ((*s & 0xC0) == 0x80)
					c = (c << 6) | (*s++ & 0x3Fu);
				else
					valid = false;
			}
			// The shortest form only, no surrogates, and nothing that needs more than 16 bits.
			static const uint32 smallest[4] = { 0, 0x80, 0x800, 0x10000 };
			if (!valid || c < smallest[more] || c > 0xFFFF || (c >= 0xD800 && c <= 0xDFFF)) {
				c = '?';
				clean = false;
			}
		}
		dst[n++] = (wchar)c;
	}
	dst[n] = 0;
	return clean;
}

// A mistake that rejects the file.
inline bool Fail(const char *file, int line, const char *why)
{
	Error("Data: DATA\\%s:%d: %s\n", file, line, why);
	return false;
}

// A mistake that costs less than the file.
inline void Warn(const char *file, int line, const char *why)
{
	debug("Data: DATA\\%s:%d: %s\n", file, line, why);
}

// Hands every line that is not empty and does not start with '#' to consume(text, row), trimmed.
// consume returning false rejects the file. A missing file is no mistake when optional is set;
// present tells whether there was one.
template<class Consume>
bool Read(const char *file, bool optional, bool &present, Consume consume)
{
	CFileMgr::SetDir("DATA");
	errno = 0;
	const int fd = CFileMgr::OpenFile(file, "rb");
	const int openError = errno;
	CFileMgr::SetDir("");
	present = fd > 0;
	if (!present) {
		if (optional && openError == ENOENT)
			return true;
		if (openError == ENOENT)
			return Fail(file, 0, "required INI missing; restore it or migrate legacy data to INI");
		return Fail(file, 0, "open failed");
	}
	char buf[2048], line[1024];
	int row = 1;
	size_t used = 0;
	bool ok = true, cr = false;
	auto emit = [&]() -> bool {
		line[used] = '\0';
		char *p = line;
		if (row == 1 && used >= 3 && !memcmp(line, "\xEF\xBB\xBF", 3))
			p += 3;
		p = Trim(p);
		if (*p && *p != '#' && !consume(p, row))
			return Fail(file, row, "invalid or duplicate record");
		used = 0;
		++row;
		return true;
	};
	while (ok) {
		const size_t n = CFileMgr::Read(fd, buf, sizeof(buf));
		for (size_t k = 0; k < n && ok; ++k) {
			const char c = buf[k];
			if (!c || (cr && c != '\n'))
				ok = Fail(file, row, "invalid line ending or NUL");
			else if (c == '\n')
				ok = emit();
			else if (c != '\r') {
				if (used == sizeof(line) - 1)
					ok = Fail(file, row, "line too long");
				else
					line[used++] = c;
			}
			cr = c == '\r';
		}
		if (n < sizeof(buf)) {
			if (ok && (!CFileMgr::GetErrorReadWrite(fd) || cr))
				ok = Fail(file, row, "short read or trailing CR");
			if (ok && used)
				ok = emit();
			break;
		}
	}
	if (CFileMgr::CloseFile(fd) != 0)
		return Fail(file, row, "close failed");
	return ok;
}

// An INI of sections: "[name]", then "key = value" lines up to the next section.
//
//   begin(name, row)       a section starts. False: it is not wanted.
//   key(key, value, row)   one line of the section. False: the value cannot be used.
//   end()                  the section is complete. Not called for a dropped section.
//
// A section that begin or key refuses is dropped, and so is one whose header has no ']'; the
// sections around it load. A line that is neither a header nor "key = value", or that stands
// before the first section, is reported and skipped. Lines starting with '#' or ';' are comments.
// With inlineComments a ';' ends the line wherever it stands: for files whose values never hold one.
// A missing file is no mistake; present tells whether there was one.
// False: the file could not be read to its end. What end has taken by then is the caller's to discard.
template<class Begin, class Key, class End>
bool ReadSections(const char *file, bool inlineComments, bool &present, Begin begin, Key key, End end)
{
	bool started = false;   // a section header has been seen
	bool wanted = false;    // that section has not been dropped
	auto line = [&](char *text, int row) -> bool {
		if (inlineComments)
			text[strcspn(text, ";")] = '\0';
		text = Trim(text);
		if (!*text || *text == ';')
			return true;
		if (*text == '[') {
			if (wanted)
				end();
			started = true;
			wanted = false;
			char *bracket = strchr(text, ']');
			if (!bracket) {
				Warn(file, row, "section header has no ']', section dropped");
				return true;
			}
			*bracket = '\0';
			if (begin(Trim(text + 1), row))
				wanted = true;
			else
				Warn(file, row, "section dropped");
			return true;
		}
		char *equals = strchr(text, '=');
		if (!started || !equals) {
			Warn(file, row, "not a section and not key = value, skipped");
			return true;
		}
		if (!wanted)
			return true;
		*equals = '\0';
		const char *name = Trim(text);
		if (!key(name, Trim(equals + 1), row)) {
			Warn(file, row, "value cannot be used, section dropped");
			wanted = false;
		}
		return true;
	};
	if (!Read(file, true, present, line))
		return false;
	if (wanted)
		end();
	return true;
}

} // namespace DataFile
