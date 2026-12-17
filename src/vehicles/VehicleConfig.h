#pragma once
#include "common.h"
#ifdef GROUND_VEHICLE_EXT
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "FileMgr.h"
#include "General.h"

namespace VehicleConfig {
enum { FirstId = 4810, LastId = 4949 };

inline bool Candidate(int id)
{
	return id >= FirstId && id <= LastId && id != 4850 && id != 4851;
}

inline bool Stock(int id)
{
	return (id >= 130 && id <= 236) || id == 248 || id == 249 || (id >= 4800 && id <= 4808);
}

inline bool ReservedKey(const char *key)
{
	return (*key == 'V' || *key == 'v') && !strncmp(key + 1, "53_", 3);
}

void Begin(void);
void Reject(void);
int Resolve(int id, const char *model, const char *type, const char *key, const char *rating, int misc);
bool Finish(void);
bool LoadingProfiles(void);
bool Published(void);
bool NeedsProfile(int id, bool rotor);
int ProfileTarget(const char *name, bool rotor);
bool IsWaterPlane(int id);
bool IsRoad(int id);
int ModelCount(void);
int ModelAt(int index);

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

inline bool AudioPath(const char *s, size_t capacity)
{
	if (!s || !*s)
		return false;
	const size_t len = strlen(s);
	if (len >= capacity || len <= 10 || strncmp(s, "audio/", 6) != 0 ||
	    !Same(s + len - 4, ".wav") || strstr(s, "..") || strstr(s, "//") || s[len - 5] == '/')
		return false;
	for (size_t i = 0; i < len; ++i) {
		const char c = s[i];
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		      (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '/' || c == '.'))
			return false;
	}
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

inline bool Fail(const char *file, int line, const char *why)
{
	Error("Vehicle: DATA\\%s:%d: %s\n", file, line, why);
	return false;
}

[[noreturn]] inline void StartupFailure(const char *message)
{
	Error("Vehicle: %s\n", message);
	fprintf(stderr, "Vehicle: %s\n", message);
	USERERROR("%s", message);
	std::exit(EXIT_FAILURE);
}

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
	char buf[2048], line[512];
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

template<class Find, class Apply>
bool ReadProfiles(const char *file, bool rotor, Find find, Apply apply)
{
	bool seen[MODELINFOSIZE] = {};
	bool present, first = false;
	int model = -1;
	char section[20] = {};
	decltype(find(section)) spec = nil;
	auto line = [&](char *text, int) -> bool {
		text[strcspn(text, "#;")] = 0;
		text = Trim(text);
		if (!*text) return true;
		if (*text == '[') {
			if (first) return false;
			char *end = strchr(text + 1, ']');
			if (!end || end[1]) return false;
			*end = 0;
			char *name = Trim(text + 1);
			if (!Identifier(name, sizeof(section))) return false;
			model = ProfileTarget(name, rotor);
			if (model < 0 || seen[model]) return false;
			strcpy(section, name);
			spec = find(section);
			if (!spec || spec->nModelId != model) return false;
			seen[model] = first = true;
			return true;
		}
		char *eq = strchr(text, '=');
		if (!spec || !eq) return false;
		*eq++ = 0;
		char *key = Trim(text), *value = Trim(eq);
		if (!*key || !*value) return false;
		if (Same(key, "inherit")) {
			const int parent = ProfileTarget(value, rotor);
			if (!first || parent < 0 || parent == model || !seen[parent]) return false;
		}
		if (Same(key, "model") && !Same(value, section)) return false;
		if (Same(key, "modelId")) {
			int32 id;
			if (rotor || !Integer(value, 0, MODELINFOSIZE - 1, id) || id != model) return false;
		}
		first = false;
		apply(spec, key, value);
		return spec->nModelId == model;
	};
	if (!Read(file, false, present, line)) return false;
	if (!spec || first) return Fail(file, 0, "empty file or profile; restore the INI");
	for (int i = 0; i < ModelCount(); ++i) {
		const int id = ModelAt(i);
		if (id < 0 || (NeedsProfile(id, rotor) && !seen[id])) {
			Error("Vehicle: %s missing section for model %d\n", file, id);
			return false;
		}
	}
	return true;
}
}
#endif
