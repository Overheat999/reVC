#pragma once
#include "common.h"
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "FileMgr.h"
#include "General.h"
#include "DataFile.h"

namespace VehicleConfig {
enum { FirstId = 4810, LastId = 4949 };

// Reading a file and checking a value are DataFile's; the names stay usable from here as before.
using DataFile::Same;
using DataFile::Identifier;
using DataFile::Trim;
using DataFile::Integer;
using DataFile::Hex;
using DataFile::Number;
using DataFile::Fail;
using DataFile::Read;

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

[[noreturn]] inline void StartupFailure(const char *message)
{
	Error("Vehicle: %s\n", message);
	fprintf(stderr, "Vehicle: %s\n", message);
	USERERROR("%s", message);
	std::exit(EXIT_FAILURE);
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
