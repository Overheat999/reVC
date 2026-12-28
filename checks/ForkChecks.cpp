// Checks of the fork's logic that needs no game to run: UI focus, interaction points,
// police helicopter navigation, communications, the activity slot and tasks, the data-file
// reader and the text table.
//
// The sources under src are compiled as they are. CommsQueue, TaskMgr, DataFile and ForkText
// use a few engine names; ForkStandins.h and the stand-ins below supply those.
//
// From a Visual Studio Developer PowerShell, in build/:
//   cl /nologo /EHsc /std:c++17 /W4 /D_CRT_SECURE_NO_WARNINGS /I ..\src\core ..\checks\ForkChecks.cpp /Fe:ForkChecks.exe
//   .\ForkChecks.exe ..
// The argument is the repository root: the shipped gamefiles/data/text.ini is checked against
// the controls that src/core/ControllerConfig.cpp names.

#define FORK_CHECKS
#include "ForkStandins.h"

#include "../src/core/UiFocusRules.h"
#include "../src/control/InteractRules.h"
#include "../src/control/AirVigRadio.h"
#include "../src/control/CommsQueue.cpp"
#include "../src/vehicles/PolMavRules.h"
#include "../src/core/DataFile.h"
#include "../src/text/ForkText.cpp"
#include "../src/control/ActivityRules.h"
#include "../src/control/TaskMgr.h"

// What TaskMgr.cpp asks of the game. The slot is the real rule set, over a world the checks arrange;
// writing the script's variable is the caller's part, as in ActivitySlot.cpp.
namespace Standins {
static Activity::World world;
static Activity::Slot slot;
static eTaskEnd playerOut = NUM_TASKENDS;   // NUM_TASKENDS: the player plays
}

class CActivitySlot
{
public:
	static eActivityBusy WhyBusy() { return Standins::slot.WhyBusy(Standins::world); }
	static bool Take(eActivity who)
	{
		if (!Standins::slot.Take(who, Standins::world))
			return false;
		if (Standins::world.flagOffset)
			Standins::world.flagValue = 1;
		return true;
	}
	static bool Interrupted(eActivity who) { return Standins::slot.Interrupted(who, Standins::world); }
	static void Release(eActivity who)
	{
		if (Standins::slot.Release(who, Standins::world))
			Standins::world.flagValue = 0;
	}
};

static eTaskEnd PlayerOut() { return Standins::playerOut; }

#include "../src/control/TaskMgr.cpp"
#include "../src/core/RadarRules.h"
#include "../src/control/DeliveryRules.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

static void Check(bool passed, const char *expression, int line)
{
	if (!passed) {
		std::cerr << "ForkChecks:" << line << ": " << expression << '\n';
		std::exit(1);
	}
}

#define CHECK(condition) Check((condition), #condition, __LINE__)

typedef std::vector<wchar> Wide;   // with its terminator

static Wide W(const char *utf8)
{
	Wide wide(strlen(utf8) + 1);
	CHECK(DataFile::Utf8ToWide(utf8, wide.data(), wide.size()));
	size_t n = 0;
	while (wide[n] != 0)
		n++;
	wide.resize(n + 1);
	return wide;
}

static bool Equal(const wchar *text, const char *utf8)
{
	const Wide want = W(utf8);
	size_t n = 0;
	while (text[n] != 0 && n + 1 < want.size() && text[n] == want[n])
		n++;
	return text[n] == 0 && n + 1 == want.size();
}

static void SetFile(const char *name, const std::string &data)
{
	Standins::Files()[name] = Standins::File();
	Standins::Files()[name].data = data;
}

static unsigned s_random = 20240607u;

static unsigned Random(unsigned below)
{
	s_random = s_random * 1664525u + 1013904223u;
	return (s_random >> 8) % below;
}

// ---------------------------------------------------------------------------
// UI focus
// ---------------------------------------------------------------------------

// The game as the code before the arbiter saw it: each UI knew whether it was open, and the
// pad carried the bits of the open ones next to those of the game and its scripts.
struct Before
{
	unsigned measured;
	bool phone, hangar, debugMenu;
	unsigned otherControls;

	unsigned Controls() const { return otherControls | (hangar ? 1024u : 0u) | (debugMenu ? 512u : 0u); }
	// A later UI opens over an earlier one, so the last one that is open holds the input.
	eUiFocus Owner() const { return debugMenu ? UIFOCUS_DEBUG_MENU : hangar ? UIFOCUS_HANGAR : phone ? UIFOCUS_PHONE : UIFOCUS_NONE; }
};

static void CheckFocusAgainstOldGates()
{
	using namespace UiFocusRules;
	const unsigned notRunning = UIBUSY_PAUSED | UIBUSY_PREVIEW | UIBUSY_REPLAY;   // the game update does not run
	for (unsigned measured = 0; measured <= UIBUSY_MEASURED; measured++)
	for (unsigned open = 0; open < 8; open++)
	for (unsigned other : {0u, 32u, 128u}) {
		const Before b = {measured, (open & 1) != 0, (open & 2) != 0, (open & 4) != 0, other};
		const unsigned controls = b.Controls();
		const eUiFocus owner = b.Owner();

		// BrickPhone.cpp GetPhoneBlock, first layer: anything at all, the hangar menu, the controls.
		const bool phoneWasBlocked = measured != 0 || b.hangar || controls != 0;
		const bool phoneIsBlocked = b.phone ? !MayStay(UIFOCUS_PHONE, measured, controls, owner)
			: !MayOpen(UIFOCUS_PHONE, measured, controls, owner);
		CHECK(phoneIsBlocked == phoneWasBlocked);

		// Pickups.cpp: the selector closed when the controls were not its own alone, or in a cutscene.
		if (b.hangar) {
			const bool closed = controls != 1024u || (measured & (UIBUSY_CUTSCENE | UIBUSY_WIDESCREEN)) != 0;
			CHECK(!MayStay(UIFOCUS_HANGAR, measured, controls, owner) == closed);
		} else if ((measured & notRunning) == 0) {
			const bool opened = (measured & (UIBUSY_MENU | UIBUSY_CUTSCENE | UIBUSY_WIDESCREEN)) == 0 && controls == 0;
			CHECK(MayOpen(UIFOCUS_HANGAR, measured, controls, owner) == opened);
		}

		// debugmenu.cpp MenuBlocked.
		const bool menuWasBlocked = (measured & (UIBUSY_MENU | UIBUSY_PAUSED | UIBUSY_REPLAY | UIBUSY_CUTSCENE)) != 0;
		CHECK(!MayOpen(UIFOCUS_DEBUG_MENU, measured, controls, owner) == menuWasBlocked);
		if (b.debugMenu)
			CHECK(!MayStay(UIFOCUS_DEBUG_MENU, measured, controls, owner) == menuWasBlocked);

		// NimitzMgr.cpp: markers and keys went by the menu, the cutscene and the controls.
		const bool hotkeys = MayOpen(UIFOCUS_NONE, measured, controls, owner);
		if ((measured & notRunning) == 0) {
			const bool carrierWasLive = (measured & (UIBUSY_MENU | UIBUSY_CUTSCENE)) == 0 && controls == 0;
			CHECK(IsPlayerInControl(measured, controls, owner) == carrierWasLive);
			// The one intended difference: an open phone now stops the keys.
			CHECK(hotkeys == (carrierWasLive && !b.phone));
		}
		// AirVigilanteMgr.cpp, PedConfig.cpp: their keys went by the controls alone.
		if (hotkeys)
			CHECK(controls == 0);
		if (controls == 0 && !hotkeys)
			CHECK(b.phone || (measured & (UIBUSY_MENU | notRunning | UIBUSY_CUTSCENE)) != 0);
	}
}

static void CheckFocusOwnership()
{
	using namespace UiFocusRules;
	for (int o = 0; o < NUM_UIFOCUS; o++)
	for (int w = 0; w < NUM_UIFOCUS; w++) {
		const eUiFocus owner = (eUiFocus)o, who = (eUiFocus)w;
		const eUiFocus taken = AfterTake(owner, who);
		CHECK(taken == owner || taken == who);
		CHECK((taken == who) == (who >= owner && (who != UIFOCUS_NONE || owner == UIFOCUS_NONE)));
		CHECK(AfterRelease(owner, who) == (owner == who ? UIFOCUS_NONE : owner));
		// Whoever may open can take the input, and nobody stays who does not hold it.
		for (unsigned measured = 0; measured <= UIBUSY_MEASURED; measured++)
		for (unsigned controls : {0u, 32u, 512u, 1024u, 1536u}) {
			if (who != UIFOCUS_NONE && MayOpen(who, measured, controls, owner))
				CHECK(taken == who);
			if (MayStay(who, measured, controls, owner))
				CHECK(owner == who && who != UIFOCUS_NONE);
		}
	}
	CHECK(RuleOf(UIFOCUS_NONE).controls == 0 && RuleOf(UIFOCUS_PHONE).controls == 0);
	CHECK((RuleOf(UIFOCUS_HANGAR).controls & RuleOf(UIFOCUS_DEBUG_MENU).controls) == 0);
}

// The three UIs as their modules use the arbiter, driven by random events.
static void CheckFocusProtocol()
{
	using namespace UiFocusRules;
	eUiFocus owner = UIFOCUS_NONE;
	unsigned pad = 0, measured = 0;
	bool open[NUM_UIFOCUS] = {};

	auto take = [&](eUiFocus who) {
		CHECK(AfterTake(owner, who) == who);
		owner = who;
		pad |= RuleOf(who).controls;
		open[who] = true;
	};
	auto release = [&](eUiFocus who) {
		pad &= ~RuleOf(who).controls;
		owner = AfterRelease(owner, who);
		open[who] = false;
	};

	for (int frame = 0; frame < 200000; frame++) {
		const unsigned event = Random(16);
		if (event == 0)
			measured ^= 1u << Random(8);
		else if (event == 1)
			measured = 0;
		else if (event == 2)
			pad ^= 32u;   // a script takes or returns the controls

		// DebugMenuProcess: runs first, paused or not.
		if (!MayOpen(UIFOCUS_DEBUG_MENU, measured, pad, owner)) {
			if (open[UIFOCUS_DEBUG_MENU])
				release(UIFOCUS_DEBUG_MENU);
		} else {
			if (event == 3) {
				if (open[UIFOCUS_DEBUG_MENU])
					release(UIFOCUS_DEBUG_MENU);
				else
					open[UIFOCUS_DEBUG_MENU] = true;
			}
			if (open[UIFOCUS_DEBUG_MENU])
				take(UIFOCUS_DEBUG_MENU);
		}

		if ((measured & (UIBUSY_PAUSED | UIBUSY_PREVIEW)) == 0) {
			// CBrickPhoneUI::Update
			if (open[UIFOCUS_PHONE] && !MayStay(UIFOCUS_PHONE, measured, pad, owner))
				release(UIFOCUS_PHONE);
			if (event == 4) {
				if (open[UIFOCUS_PHONE])
					release(UIFOCUS_PHONE);
				else if (MayOpen(UIFOCUS_PHONE, measured, pad, owner))
					take(UIFOCUS_PHONE);
			}
			// CPickups::Update
			if (open[UIFOCUS_HANGAR]) {
				if (!MayStay(UIFOCUS_HANGAR, measured, pad, owner) || event == 5)
					release(UIFOCUS_HANGAR);
			} else if (event == 6 && MayOpen(UIFOCUS_HANGAR, measured, pad, owner))
				take(UIFOCUS_HANGAR);
			// One more phone update, so that every UI has seen what the others did this frame.
			if (open[UIFOCUS_PHONE] && !MayStay(UIFOCUS_PHONE, measured, pad, owner))
				release(UIFOCUS_PHONE);

			// With the game running, at most one UI is open, it holds the input, and the pad
			// carries its bit and no other UI's.
			int count = 0;
			for (int who = UIFOCUS_PHONE; who < NUM_UIFOCUS; who++)
				if (open[who]) {
					count++;
					CHECK(owner == who);
				}
			CHECK(count <= 1);
			CHECK((count == 0) == (owner == UIFOCUS_NONE));
			CHECK((pad & ~32u) == RuleOf(owner).controls);
			if (MayOpen(UIFOCUS_NONE, measured, pad, owner))
				CHECK(count == 0);
		}
	}
}

// ---------------------------------------------------------------------------
// Interaction points
// ---------------------------------------------------------------------------

static void CheckInteractPoints()
{
	using namespace InteractRules;
	CHECK(At(0.0f, 0.0f, 0.0f, 2.2f, 2.5f));
	CHECK(At(2.1f, 0.0f, 2.4f, 2.2f, 2.5f) && At(0.0f, -2.1f, -2.4f, 2.2f, 2.5f));
	CHECK(!At(2.2f, 0.0f, 0.0f, 2.2f, 2.5f));      // the edge is outside
	CHECK(!At(0.0f, 0.0f, 2.5f, 2.2f, 2.5f) && !At(0.0f, 0.0f, -2.5f, 2.2f, 2.5f));
	CHECK(!At(1.6f, 1.6f, 0.0f, 2.2f, 2.5f));      // a circle, not a square
	CHECK(!Left(2.35f, 0.0f, 2.35f) && Left(2.36f, 0.0f, 2.35f) && Left(0.0f, -2.36f, 2.35f));
	// A ring goes after its point once the point is more than a centimetre away.
	CHECK(!Moved(0.0f, 0.0f) && !Moved(0.009f, 0.0f) && !Moved(0.0f, -0.009f));
	CHECK(Moved(0.011f, 0.0f) && Moved(0.0f, -0.011f) && Moved(0.008f, 0.008f));

	// The hangar's selector: at within 1.65, out past 2.35.
	bool latch = false;
	auto walk = [&](float distance, bool ready) {
		return WalkedInto(At(distance, 0.0f, 0.0f, 1.65f, 3.0f), Left(distance, 0.0f, 2.35f), ready, latch);
	};
	CHECK(!walk(3.0f, true));
	CHECK(!walk(1.0f, false) && !latch);   // not ready: nothing, and no latch
	CHECK(walk(1.0f, true) && latch);      // ready: once
	CHECK(!walk(1.0f, true));
	CHECK(!walk(2.0f, true) && latch);     // between the two radii it stays quiet
	CHECK(!walk(1.0f, true));
	CHECK(!walk(2.4f, true) && !latch);    // out
	CHECK(!walk(2.0f, true));
	CHECK(walk(1.6f, true));               // and in again
	latch = false;                         // a session reset clears the latch
	CHECK(walk(1.6f, true));
}

static void CheckPolMavNavigation()
{
	using namespace PolMavRules;
	// Narrow overhang, 2.0 to 2.5 m above the centre at the crossing.
	bool hit = false;
	for (const Lane &lane : Lanes)
		if (fabsf(lane.side) < 0.6f && lane.height >= 2.0f && lane.height <= 2.5f)
			hit = true;
	CHECK(hit);

	Ceiling ceiling;
	CHECK(ceiling.Update(32.5f, 20) == 29.0f);
	CHECK(ceiling.Update(NoCeiling, 50) == 29.0f);
	CHECK(ceiling.Update(31.5f, 20) == 28.0f); // lower span applies immediately
	for (int i = 0; i < 3; i++)
		CHECK(ceiling.Update(NoCeiling, 50) == 28.0f);
	CHECK(ceiling.Update(NoCeiling, 49) == 28.0f);
	CHECK(ceiling.Update(NoCeiling, 1) == NoCeiling);

	CHECK(ExcessClosing(120.0f, 0.65f, 1.0f) == 0.0f);
	const float safe = 0.65f - ExcessClosing(20.0f, 0.65f, 1.0f);
	CHECK(safe > 0.230f && safe < 0.232f);
	CHECK(ExcessClosing(6.0f, 0.65f, 1.0f) == 0.65f);
	CHECK(ExcessClosing(2.0f, -0.1f, 1.0f) == 0.0f);
}

static void CheckPolMavRecovery()
{
	using namespace PolMavRules;
	Recovery orbit;
	for (int i = 0; i < 420; i++) {
		const float angle = 0.02f * i;
		CHECK(!orbit.Update(true, true, 40.0f * cosf(angle), 40.0f * sinf(angle), 21.0f, 50));
		CHECK(!orbit.retrySide && !orbit.tryClimb);
	}

	Recovery stuck;
	auto oscillate = [&](int ms, bool hidden) {
		for (int t = 0; t < ms; t += 50)
			CHECK(!stuck.Update(true, hidden, (t % 100) ? 2.0f : -2.0f, 0.0f, 21.0f, 50));
	};
	oscillate(4950, false);
	CHECK(!stuck.retrySide);
	oscillate(50, false);
	CHECK(stuck.retrySide);
	stuck.retrySide = false;
	CHECK(!stuck.Update(false, false, 0.0f, 0.0f, 21.0f, 50)); // a single clear frame
	oscillate(5000, false);
	CHECK(!stuck.retrySide && stuck.tryClimb);
	Recovery climb = stuck;
	CHECK(!stuck.BeginClimb(21.0f, 22.0f, 70.0f)); // above the checked column
	CHECK(climb.BeginClimb(21.0f, 22.0f, 32.0f));
	CHECK(!climb.Update(true, true, 0.0f, 0.0f, 25.0f, 50));
	CHECK(climb.climbZ == 42.0f && climb.stalledMs < 1000);

	oscillate(11000, false); // cannot disappear on screen
	Recovery clear = stuck;
	for (int i = 0; i < 10; i++)
		CHECK(!clear.Update(false, false, 0.0f, 0.0f, 21.0f, 50));
	CHECK(clear.stalledMs == 0);
	oscillate(950, true);
	CHECK(stuck.Update(true, true, 0.0f, 0.0f, 21.0f, 50));
}

// ---------------------------------------------------------------------------
// DataFile
// ---------------------------------------------------------------------------

static void CheckValues()
{
	using namespace DataFile;
	char padded[] = " \t a b \t ";
	CHECK(!strcmp(Trim(padded), "a b"));
	char blank[] = " \t";
	CHECK(!strcmp(Trim(blank), ""));
	CHECK(Same("Zh", "zH") && !Same("zh", "zhh") && !Same("zhh", "zh"));

	CHECK(Identifier("Abc_1-2", 8) && !Identifier("Abc_1-2", 7));
	CHECK(!Identifier("", 8) && !Identifier(nullptr, 8) && !Identifier("a b", 8) && !Identifier("a.b", 8));

	int32 n = 7;
	CHECK(Integer("-12", -12, 5, n) && n == -12);
	CHECK(Integer("5", -12, 5, n) && n == 5);
	CHECK(!Integer("6", -12, 5, n) && !Integer("-13", -12, 5, n) && n == 5);
	CHECK(!Integer("", 0, 9, n) && !Integer("1x", 0, 9, n) && !Integer("1.0", 0, 9, n) && !Integer(" ", 0, 9, n));
	CHECK(!Integer("99999999999999999999", 0, 0x7FFFFFFF, n));

	uint32 h = 0;
	CHECK(Hex("ff", h) && h == 0xFFu);
	CHECK(Hex("FFFFFFFF", h) && h == 0xFFFFFFFFu);
	CHECK(!Hex("100000000", h) && !Hex("-1", h) && !Hex("+1", h) && !Hex("", h) && !Hex("fg", h));

	float f = 0.0f;
	CHECK(Number("1.5", f) && f == 1.5f);
	CHECK(Number("-2e3", f) && f == -2000.0f);
	CHECK(Number("0", f) && f == 0.0f);
	CHECK(!Number("1e-60", f));   // not zero, but too small for a float
	CHECK(!Number("nan", f) && !Number("inf", f) && !Number("1e8", f) && !Number("", f) && !Number("1,5", f));
	CHECK(Number("3", f, 1.0, 3.0) && !Number("3.1", f, 1.0, 3.0));
}

static void CheckUtf8()
{
	struct Case { const char *bytes; size_t capacity; const char *text; bool clean; };
	const Case cases[] = {
		{"abc", 4, "abc", true},
		{"abc", 3, "ab", false},
		{"", 4, "", true},
		{"\xe6\x9c\xba", 4, "\xe6\x9c\xba", true},              // U+673A
		{"\xc3\xa9", 4, "\xc3\xa9", true},                      // U+00E9
		{"\xef\xbf\xbf", 8, "\xef\xbf\xbf", true},              // U+FFFF, the last one that fits
		{"ab\xf0\x9f\x98\x80" "c", 16, "ab?c", false},          // beyond 16 bits
		{"\xe4\xb8" "A", 16, "?A", false},                      // cut short
		{"\x80\x80", 16, "??", false},                          // continuation bytes alone
		{"\xc0\x80", 8, "??", false},                           // not the shortest form
		{"\xe0\x9f\xbf", 8, "?", false},
		{"\xed\xa0\x80", 8, "?", false},                        // a surrogate
		{"\xf0\x8f\xbf\xbf", 8, "?", false},
		{"\xf5\x80\x80\x80", 8, "????", false},
	};
	for (const Case &c : cases) {
		wchar wide[16];
		memset(wide, 0x55, sizeof(wide));
		CHECK(DataFile::Utf8ToWide(c.bytes, wide, c.capacity) == c.clean);
		CHECK(Equal(wide, c.text));
		size_t n = 0;
		while (wide[n] != 0)
			n++;
		CHECK(n < c.capacity && wide[n + 1] == 0x5555);   // nothing behind the terminator
	}
	wchar none[1] = {7};
	CHECK(!DataFile::Utf8ToWide("a", none, 0) && none[0] == 7);
	CHECK(!DataFile::Utf8ToWide("a", none, 1) && none[0] == 0);
}

// Reads name through DataFile::Read; lines come back as "row:text|".
static std::string ReadLines(const char *name, bool optional, bool &ok, bool &present, const char *refuse = nullptr)
{
	std::string seen;
	Standins::Log().clear();
	ok = DataFile::Read(name, optional, present, [&](char *text, int row) -> bool {
		if (refuse && !strcmp(text, refuse))
			return false;
		seen += std::to_string(row) + ":" + text + "|";
		return true;
	});
	return seen;
}

static void CheckRead()
{
	bool ok, present;
	SetFile("a.ini", "one\n  two  \n\n# no\nthree");
	CHECK(ReadLines("a.ini", false, ok, present) == "1:one|2:two|5:three|" && ok && present);
	SetFile("a.ini", "\xEF\xBB\xBFone\r\ntwo\r\n");
	CHECK(ReadLines("a.ini", false, ok, present) == "1:one|2:two|" && ok);
	SetFile("a.ini", "");
	CHECK(ReadLines("a.ini", false, ok, present).empty() && ok && present);

	// The first line the caller refuses rejects the file.
	SetFile("a.ini", "one\ntwo\nthree\n");
	CHECK(ReadLines("a.ini", false, ok, present, "two") == "1:one|" && !ok && present);
	CHECK(Standins::Logged("DATA\\a.ini:2:") == 1);

	// What is not a text file.
	SetFile("a.ini", std::string("one\ntw\0o\n", 9));
	CHECK(ReadLines("a.ini", false, ok, present) == "1:one|" && !ok);
	SetFile("a.ini", "one\rtwo\n");
	ReadLines("a.ini", false, ok, present);
	CHECK(!ok);
	SetFile("a.ini", "one\r");
	ReadLines("a.ini", false, ok, present);
	CHECK(!ok);
	SetFile("a.ini", std::string(1023, 'x') + "\nend\n");
	CHECK(ReadLines("a.ini", false, ok, present).size() == 2 + 1023 + 1 + 6 && ok);
	SetFile("a.ini", std::string(1024, 'x') + "\n");
	ReadLines("a.ini", false, ok, present);
	CHECK(!ok && Standins::Logged("line too long") == 1);

	// The reader takes the file 2048 bytes at a time.
	for (size_t size : {2047u, 2048u, 2049u, 4096u}) {
		std::string data;
		int rows = 0;
		while (data.size() + 8 <= size) {
			data += "abcdefg\n";
			rows++;
		}
		data.append(size - data.size(), 'z');
		if (size % 8 != 0)
			rows++;
		SetFile("a.ini", data);
		const std::string seen = ReadLines("a.ini", false, ok, present);
		CHECK(ok && seen.find(std::to_string(rows) + ":") != std::string::npos &&
		      seen.find(std::to_string(rows + 1) + ":") == std::string::npos);
	}

	// A missing file is a mistake unless the caller says otherwise; any other failure always is.
	Standins::Files().erase("a.ini");
	ReadLines("a.ini", true, ok, present);
	CHECK(ok && !present && Standins::Log().empty());
	ReadLines("a.ini", false, ok, present);
	CHECK(!ok && !present && Standins::Logged("required INI missing") == 1);
	SetFile("a.ini", "one\n");
	Standins::Files()["a.ini"].denied = true;
	ReadLines("a.ini", true, ok, present);
	CHECK(!ok && !present && Standins::Logged("open failed") == 1);
	SetFile("a.ini", "one\ntwo\nthree\nfour\n");
	Standins::Files()["a.ini"].readError = true;
	ReadLines("a.ini", true, ok, present);
	CHECK(!ok && present && Standins::Logged("short read") == 1);
}

// Reads name through DataFile::ReadSections; "[name" for a section begun, "key=value" for a
// line, "]" for a section completed, each followed by a space.
static std::string ReadIni(const char *name, bool inlineComments, bool &ok)
{
	std::string seen;
	bool present = false;
	Standins::Log().clear();
	ok = DataFile::ReadSections(name, inlineComments, present,
		[&](const char *section, int) -> bool {
			if (!strcmp(section, "unwanted"))
				return false;
			seen += std::string("[") + section + " ";
			return true;
		},
		[&](const char *key, const char *value, int) -> bool {
			if (!strcmp(value, "bad"))
				return false;
			seen += std::string(key) + "=" + value + " ";
			return true;
		},
		[&]() { seen += "] "; });
	return seen;
}

static void CheckSections()
{
	bool ok;
	SetFile("s.ini", "; comment\n# comment\n[ one ]\n a = 1 \nb=2=3\n\n[two]\nc = x ; y\n");
	CHECK(ReadIni("s.ini", false, ok) == "[one a=1 b=2=3 ] [two c=x ; y ] " && ok);
	CHECK(ReadIni("s.ini", true, ok) == "[one a=1 b=2=3 ] [two c=x ] " && ok);

	// A mistake costs the section it is in, and nothing else.
	SetFile("s.ini", "[one]\na = 1\nb = bad\nc = 3\n[two]\nd = 4\n");
	CHECK(ReadIni("s.ini", false, ok) == "[one a=1 [two d=4 ] " && ok);
	CHECK(Standins::Logged("section dropped") == 1);
	SetFile("s.ini", "[unwanted]\na = 1\n[two]\nd = 4\n[broken\ne = 5\n[three]\n");
	CHECK(ReadIni("s.ini", false, ok) == "[two d=4 ] [three ] " && ok);
	CHECK(Standins::Logged("section dropped") == 2);

	// Lines that belong nowhere are reported and skipped.
	SetFile("s.ini", "a = 1\n[one]\nnonsense\nb = 2\n");
	CHECK(ReadIni("s.ini", false, ok) == "[one b=2 ] " && ok);
	CHECK(Standins::Logged("skipped") == 2);

	// A file that cannot be read to its end.
	SetFile("s.ini", std::string("[one]\na = 1\n[two]\n\0", 19));
	CHECK(ReadIni("s.ini", false, ok) == "[one a=1 ] [two " && !ok);
	Standins::Files().erase("s.ini");
	CHECK(ReadIni("s.ini", false, ok).empty() && ok);
}

// ---------------------------------------------------------------------------
// The text table
// ---------------------------------------------------------------------------

static void SetControl(int action, const char *name)
{
	const Wide wide = W(name);
	CHECK(action < MAX_CONTROLLERACTIONS && wide.size() <= 40);
	memcpy(ControlsManager.m_aActionNames[action], wide.data(), wide.size() * sizeof(wchar));
}

// Three controls for the checks of the rules; the rest have no name, as unused ones do in the game.
static void SetControls()
{
	memset(&ControlsManager, 0, sizeof(ControlsManager));
	SetControl(0, "PED_FIREWEAPON");
	SetControl(1, "PED_FIREWEAPON_ALT");
	SetControl(2, "VEHICLE_ENTER_EXIT");
}

// The controls the game names, in the order CControllerConfigManager::MakeControllerActionsBlank
// gives them their names.
static void ReadControls(const std::string &path)
{
	std::ifstream file(path);
	if (!file) {
		std::cerr << "ForkChecks: cannot open " << path << " (the argument is the repository root)\n";
		std::exit(1);
	}
	memset(&ControlsManager, 0, sizeof(ControlsManager));
	int count = 0;
	for (std::string line; std::getline(file, line);) {
		const size_t at = line.find("SETACTIONNAME(");
		const size_t end = line.find(");", at == std::string::npos ? 0 : at);
		if (at == std::string::npos || end == std::string::npos || line.compare(0, 1, "#") == 0)
			continue;
		SetControl(count++, line.substr(at + 14, end - at - 14).c_str());
	}
	CHECK(count >= 40);
}

static bool Accepts(const char *utf8)
{
	return Problem(W(utf8).data()) == nullptr;
}

static void CheckTextRules()
{
	CHECK(Accepts("plain") && Accepts("") && Accepts("~r~red~w~ and white") && Accepts("\xe6\x9c\xba ~1~"));
	CHECK(Accepts("Press ~k~~VEHICLE_ENTER_EXIT~ to buy"));
	CHECK(Accepts("{0} costs $~1~") && Accepts("~r~{0} x~w~"));

	CHECK(!Accepts("tab\there") && !Accepts("del\x7f"));
	CHECK(!Accepts("~") && !Accepts("~r~ and ~") && !Accepts("a~r"));
	CHECK(!Accepts("~k~") && !Accepts("~k~ ~VEHICLE_ENTER_EXIT~") && !Accepts("~k~~NO_SUCH_CONTROL~"));
	CHECK(!Accepts("~k~~VEHICLE_ENTER_EXIT"));
	// The first control whose name the text starts with is the one the game takes.
	CHECK(Accepts("~k~~PED_FIREWEAPON~") && !Accepts("~k~~PED_FIREWEAPON_ALT~"));
	CHECK(!Accepts("~r~k~w~") && !Accepts("~r~1~w~") && Accepts("~r~kk~w~") && Accepts("~r~2~w~"));
	CHECK(!Accepts("~r~{0}~w~") && !Accepts("~r~{0}k~w~") && Accepts("~r~{0}kk~w~"));
	CHECK(!Accepts("~{0}~") && !Accepts("~a{0}~"));

	// 127 characters once the numbers are in; a number counts as 11.
	CHECK(Accepts(std::string(127, 'x').c_str()) && !Accepts((std::string(127, 'x') + "y").c_str()));
	CHECK(Accepts((std::string(116, 'x') + "~1~").c_str()) && !Accepts((std::string(117, 'x') + "~1~").c_str()));
	CHECK(Accepts((std::string(105, 'x') + "~1~~1~").c_str()) && !Accepts((std::string(106, 'x') + "~1~~1~").c_str()));
}

// Every '~' has its partner, and no "~k~" is left without the name of a control behind it.
static bool Drawable(const wchar *text)
{
	for (int i = 0; text[i] != 0; i++) {
		if (text[i] != '~')
			continue;
		int end = i + 1;
		while (text[end] != 0 && text[end] != '~')
			end++;
		if (text[end] == 0)
			return false;
		if (end == i + 2 && text[i + 1] == 'k') {
			const int length = text[end + 1] == '~' ? ControlNameLength(&text[end + 2]) : 0;
			if (length == 0 || text[end + 2 + length] != '~')
				return false;
			end += 2 + length;
		}
		i = end;
	}
	return true;
}

static void CheckFill()
{
	wchar out[64];
	const Wide name = W("Ocean View");
	CForkText::Fill(out, 64, W("Buy {0} for $~1~").data(), name.data());
	CHECK(Equal(out, "Buy Ocean View for $~1~"));
	CForkText::Fill(out, 64, W("{0}{0}").data(), W("ab").data());
	CHECK(Equal(out, "abab"));
	CForkText::Fill(out, 64, W("no hole").data(), nullptr);
	CHECK(Equal(out, "no hole"));
	CForkText::Fill(out, 64, W("a{0}b").data(), nullptr);
	CHECK(Equal(out, "ab"));

	// What does not fit is cut off in front of a token, never inside one.
	CForkText::Fill(out, 6, W("abcdefgh").data(), nullptr);
	CHECK(Equal(out, "abcde"));
	CForkText::Fill(out, 6, W("abc~r~def").data(), nullptr);
	CHECK(Equal(out, "abc"));
	CForkText::Fill(out, 7, W("abc~r~def").data(), nullptr);
	CHECK(Equal(out, "abc~r~"));
	CForkText::Fill(out, 12, W("ab ~k~~VEHICLE_ENTER_EXIT~ cd").data(), nullptr);
	CHECK(Equal(out, "ab "));   // cut inside the name: "~k~" goes with it
	CForkText::Fill(out, 7, W("ab ~k~~VEHICLE_ENTER_EXIT~ cd").data(), nullptr);
	CHECK(Equal(out, "ab "));   // cut between "~k~" and the name
	CForkText::Fill(out, 27, W("ab ~k~~VEHICLE_ENTER_EXIT~ cd").data(), nullptr);
	CHECK(Equal(out, "ab ~k~~VEHICLE_ENTER_EXIT~"));
	CForkText::Fill(out, 1, W("abc").data(), nullptr);
	CHECK(out[0] == 0);
	out[0] = 7;
	CForkText::Fill(out, 0, W("abc").data(), nullptr);
	CHECK(out[0] == 7);

	// A text the table accepts stays drawable whatever name is put in and wherever it is cut.
	const char *pieces[] = {"~", "k", "1", "{0}", "a", " ", "~r~", "~k~", "~1~", "~VEHICLE_ENTER_EXIT~", "~PED_FIREWEAPON~", "\xe6\x9c\xba"};
	const char *names[] = {"", "k", "1", "Ocean View", "\xe6\x9c\xba\xe5\x9c\xba"};
	int accepted = 0;
	for (int round = 0; round < 300000; round++) {
		std::string text;
		for (unsigned n = Random(9); n > 0; n--)
			text += pieces[Random(sizeof(pieces) / sizeof(pieces[0]))];
		const Wide pattern = W(text.c_str());
		if (Problem(pattern.data()) != nullptr)
			continue;
		accepted++;
		CHECK(Drawable(pattern.data()));
		const Wide arg = W(names[Random(sizeof(names) / sizeof(names[0]))]);
		const int capacity = 1 + (int)Random(63);
		memset(out, 0x55, sizeof(out));
		CForkText::Fill(out, capacity, pattern.data(), arg.data());
		int length = 0;
		while (out[length] != 0)
			length++;
		CHECK(length < capacity && Drawable(out));
	}
	CHECK(accepted > 30000);
}

static void CheckTable()
{
	SetFile("text.ini",
		"[both]\nzh = \xe4\xb8\xad\nen = English\n"
		"[only.en]\nen = Only English\n"
		"[only.zh]\nzh = \xe5\x8f\xaa\n"
		"[bad.zh]\nzh = ~broken\nen = Good\n"
		"[bad.both]\nzh = ~\nen = ~\n"
		"[both]\nen = Second\n"
		"[Bad Key]\nen = x\n"
		"[twice]\nen = First\nen = Second\nfr = Troisieme\n"
		"[gxt.f18]\nen = F/A-18\n"
		"[empty]\n");
	Standins::Log().clear();
	CForkText::Load();
	CHECK(Standins::Logged("Text: 6 entries") == 1);
	// Each thing that was left out has its line in the log.
	CHECK(Standins::Logged("this language is left out") == 3 && Standins::Logged("entry has no text") == 2);
	CHECK(Standins::Logged("key used twice") == 1 && Standins::Logged("a key is 1 to 39") == 1);
	CHECK(Standins::Logged("the same language twice") == 1 && Standins::Logged("unknown key") == 1);
	CHECK(Standins::Logged("table is full") == 0);

	Standins::Chinese() = true;
	CHECK(Equal(CForkText::Get("both"), "\xe4\xb8\xad"));
	CHECK(Equal(CForkText::Get("only.en"), "Only English"));   // the other language rather than nothing
	CHECK(Equal(CForkText::Get("bad.zh"), "Good"));
	Standins::Chinese() = false;
	CHECK(Equal(CForkText::Get("both"), "English"));
	CHECK(Equal(CForkText::Get("only.zh"), "\xe5\x8f\xaa"));
	CHECK(Equal(CForkText::Get("twice"), "First"));

	// A key the file does not have shows as itself, and the log says so once.
	Standins::Log().clear();
	CHECK(Equal(CForkText::Get("bad.both"), "bad.both"));
	CHECK(Equal(CForkText::Get("no.such.key"), "no.such.key") && Equal(CForkText::Get("no.such.key"), "no.such.key"));
	CHECK(Standins::Logged("'no.such.key' is not in") == 1);
	CHECK(Equal(CForkText::Get("Not A Key"), "?") && Equal(CForkText::Get(nullptr), "?"));

	CHECK(Equal(CForkText::FindGxtFallback("F18"), "F/A-18"));
	CHECK(CForkText::FindGxtFallback("F19") == nullptr);
	CHECK(CForkText::FindGxtFallback("A_KEY_THAT_IS_FAR_TOO_LONG_FOR_THE_TABLE_TO_HOLD") == nullptr);

	// No file, or one that cannot be read to its end: every text shows as its key.
	Standins::Files().erase("text.ini");
	CForkText::Load();
	CHECK(Equal(CForkText::Get("both"), "both"));
	SetFile("text.ini", std::string("[both]\nen = English\n[more]\n\0", 28));
	CForkText::Load();
	CHECK(Equal(CForkText::Get("both"), "both"));
}

static void CheckRadioSlots()
{
	using namespace Comms;
	using AirVig::RadioPool;
	AirVig::RadioQueue radar;
	radar.Push(RadioPool::Low, false, 0);
	radar.Push(RadioPool::Escort, false, 200);
	CHECK(radar.Pop(6199) == RadioPool::Escort);
	radar.Push(RadioPool::Low, false, 0xFFFFFF00u);
	CHECK(radar.Pop(6000u - 256u) == RadioPool::None);

	Inbox guard;
	guard.Push(1, Priority::Routine, Policy::IfEmpty, 0, 4000);
	guard.Push(1, Priority::Routine, Policy::IfEmpty, 100, 4000);
	CHECK(guard.Front(3999) && !guard.Front(4000)); // repeated contact cannot extend a line
	guard.Push(1, Priority::Routine, Policy::IfEmpty, 8000, 4000);
	guard.Push(2, Priority::Urgent, Policy::Latest, 8100, 12000);
	guard.Push(1, Priority::Routine, Policy::IfEmpty, 8200, 4000);
	CHECK(guard.Front(20099) && guard.Front(20099)->pool == 2);
	CHECK(!guard.Front(20100));
}

static void CheckComms()
{
	using namespace Comms;
	using GameAudio::Result;
	static const Clip clips[] = {
		{1, "a.wav", "a", 100}, {1, "b.wav", "b", 100}, {2, "c.wav", "c", 100}
	};
	static Inbox one, two;
	static uint32 began;
	static bool eligible;
	static Channel first = {"first", 0, 0, 0, clips, 3, one, true, nullptr,
	    [](int, uint32 now) { began = now; }};
	static Channel second = {"second", 0, 0, 0, clips, 3, two, false,
	    [](uint32) { return eligible; }, nullptr};
	auto tick = []() { EndUpdate(); Service(); };
	auto &audio = Standins::radio;
	audio = {};
	Reset();
	audio.now = 0xFFFFFFE0u;
	one.Push(1, Priority::Urgent, Policy::Latest, audio.now, 12000);
	Schedule(first);
	two.Push(1, Priority::Normal, Policy::Latest, audio.now, 6000);
	two.Push(2, Priority::Required, Policy::Fifo, audio.now, 0);
	Schedule(second);
	eligible = true;
	audio.blocked = true;
	tick();
	audio.blocked = false;
	Service();
	CHECK(!audio.attempts); // no second dispatch for the same update
	for (Result busy : {Result::Busy, Result::Suspended}) {
		audio.result = busy;
		tick();
		CHECK(!GetSubtitle() && !began);
	}
	audio.result = Result::Started;
	tick();
	CHECK(GetSubtitle() && GetSubtitle()->channel == &second && !strcmp(GetSubtitle()->textKey, "c"));
	CHECK(!began && one.Front(audio.now));
	audio.replay = true;
	tick();
	CHECK(!GetSubtitle() && !Ready());
	audio.replay = false;
	audio.now = 67;
	CHECK(GetSubtitle());
	audio.now = 68;
	tick();
	CHECK(!GetSubtitle() && !began); // the sound outlasts the caption
	audio.playing = false;
	audio.paused = true;
	tick();
	CHECK(!began);
	audio.paused = false;
	tick();
	CHECK(GetSubtitle() && GetSubtitle()->channel == &first && began == 68);
	Stop(second);
	CHECK(audio.playing && GetSubtitle() && GetSubtitle()->channel == &first);
	audio.playing = false;
	audio.now = 167;
	tick();
	CHECK(GetSubtitle() && GetSubtitle()->channel == &first); // the caption outlasts the sound
	eligible = false;
	audio.now = 168;
	tick();
	CHECK(!GetSubtitle() && two.Front(audio.now));
	eligible = true;
	audio.result = Result::LoadFailed;
	tick();
	CHECK(!audio.playing && GetSubtitle() && GetSubtitle()->channel == &second && !two.Front(audio.now));
	Cancel(second);
	CHECK(!GetSubtitle());

	// A different pool in between must not erase the first channel's no-repeat history.
	for (int pool : {2, 1}) {
		one.Push(pool, Priority::Urgent, Policy::Latest, audio.now, 12000);
		Schedule(first);
		tick();
		CHECK(GetSubtitle() && !strcmp(GetSubtitle()->textKey, pool == 2 ? "c" : "b"));
		audio.now += 100;
	}
	one.Push(1, Priority::Urgent, Policy::Latest, audio.now, 12000);
	Schedule(first);
	ClearPending(first);
	tick();
	CHECK(!GetSubtitle());
	audio.result = Result::Started;
	CHECK(TryPlay(second, "a.wav", 100));
	audio.playing = false;
	CHECK(GameAudio::PlayVoice("direct.wav") == Result::Started);
	Cancel(second);
	CHECK(audio.playing && !GetSubtitle());
	Reset();
	CHECK(!audio.playing && Ready());

	// Mute takes a channel's voice off the air and leaves its caption up.
	audio.result = Result::Started;
	two.Push(2, Priority::Required, Policy::Fifo, audio.now, 0);
	Schedule(second);
	tick();
	CHECK(audio.playing && GetSubtitle() && GetSubtitle()->channel == &second);
	Mute(first);
	CHECK(audio.playing); // not the one speaking
	Mute(second);
	CHECK(!audio.playing && GetSubtitle() && GetSubtitle()->channel == &second);
	audio.playing = true; // somebody else's sound from here on
	Mute(second);
	CHECK(audio.playing);
	audio.playing = false;
	Reset();
}

static void CheckActivitySlot()
{
	using namespace Activity;

	// Where the script may keep "on a mission".
	CHECK(UsableFlagOffset(8, 12, 1000) == 8);
	CHECK(UsableFlagOffset(7, 12, 1000) == 0);    // inside the 8 bytes that open the variable space
	CHECK(UsableFlagOffset(8, 11, 1000) == 0);    // no room for a variable
	CHECK(UsableFlagOffset(96, 100, 1000) == 96 && UsableFlagOffset(97, 100, 1000) == 0);
	CHECK(UsableFlagOffset(996, 2000, 1000) == 996 && UsableFlagOffset(997, 2000, 1000) == 0);
	CHECK(UsableFlagOffset(0, 100, 1000) == 0);   // the script has declared none

	const World quiet = {false, false, false, 40, 0};
	Slot slot;

	// What has the player, in the order it is looked for.
	World w = quiet;
	CHECK(slot.WhyBusy(w) == ACTIVITYBUSY_NO);
	w.flagValue = 2;
	CHECK(slot.WhyBusy(w) == ACTIVITYBUSY_MISSION_FLAG);
	w.missionThread = true;
	CHECK(slot.WhyBusy(w) == ACTIVITYBUSY_MISSION);
	w.rampage = true;
	CHECK(slot.WhyBusy(w) == ACTIVITYBUSY_RAMPAGE);
	w.cutscene = true;
	CHECK(slot.WhyBusy(w) == ACTIVITYBUSY_CUTSCENE);
	CHECK(!slot.Take(ACTIVITY_TASK, w) && slot.Holder() == ACTIVITY_NONE);
	CHECK(!slot.Take(ACTIVITY_NONE, quiet));

	// Taken, held, given back.
	w = quiet;
	CHECK(slot.Take(ACTIVITY_AIR_VIGILANTE, w) && slot.Holder() == ACTIVITY_AIR_VIGILANTE);
	w.flagValue = 1;   // the caller has written it
	CHECK(slot.WhyBusy(w) == ACTIVITYBUSY_ACTIVITY && !slot.Take(ACTIVITY_TASK, w));
	CHECK(slot.OwnedFlag(w) == 40 && !slot.Interrupted(ACTIVITY_AIR_VIGILANTE, w));
	CHECK(slot.Interrupted(ACTIVITY_TASK, w));   // not the holder
	CHECK(slot.Release(ACTIVITY_TASK, w) == 0 && slot.Holder() == ACTIVITY_AIR_VIGILANTE);
	CHECK(slot.Release(ACTIVITY_AIR_VIGILANTE, w) == 40 && slot.Holder() == ACTIVITY_NONE);
	CHECK(slot.Release(ACTIVITY_AIR_VIGILANTE, w) == 0);

	// The script starts a mission over the holder: the variable is that mission's and stays set.
	w = quiet;
	CHECK(slot.Take(ACTIVITY_AIR_VIGILANTE, w));
	w.flagValue = 1;
	w.missionThread = true;
	CHECK(slot.Interrupted(ACTIVITY_AIR_VIGILANTE, w));
	CHECK(slot.Holder() == ACTIVITY_AIR_VIGILANTE);   // the holder until it lets go
	w.missionThread = false;                          // and no less so if the thread is gone by then
	CHECK(slot.OwnedFlag(w) == 0 && slot.Release(ACTIVITY_AIR_VIGILANTE, w) == 0);

	// The same with a cutscene on top: the thread is looked at first.
	w = quiet;
	CHECK(slot.Take(ACTIVITY_TASK, w));
	w.flagValue = 1;
	w.missionThread = true;
	w.cutscene = true;
	CHECK(slot.Interrupted(ACTIVITY_TASK, w) && slot.OwnedFlag(w) == 0 && slot.Release(ACTIVITY_TASK, w) == 0);

	// A cutscene or a rampage: the variable is still the holder's to clear.
	for (int i = 0; i < 2; i++) {
		w = quiet;
		CHECK(slot.Take(ACTIVITY_TASK, w));
		w.flagValue = 1;
		(i ? w.rampage : w.cutscene) = true;
		CHECK(slot.Interrupted(ACTIVITY_TASK, w) && slot.OwnedFlag(w) == 40);
		CHECK(slot.Release(ACTIVITY_TASK, w) == 40);
	}

	// Somebody else writes to the variable, or the script declares another one: it is left alone.
	w = quiet;
	CHECK(slot.Take(ACTIVITY_TASK, w));
	CHECK(slot.Interrupted(ACTIVITY_TASK, w) && slot.Release(ACTIVITY_TASK, w) == 0);   // back to 0
	CHECK(slot.Take(ACTIVITY_TASK, w));
	w.flagValue = 2;
	CHECK(slot.Interrupted(ACTIVITY_TASK, w) && slot.Release(ACTIVITY_TASK, w) == 0);
	w = quiet;
	CHECK(slot.Take(ACTIVITY_TASK, w));
	w.flagValue = 1;
	w.flagOffset = 44;
	CHECK(slot.Interrupted(ACTIVITY_TASK, w) && slot.OwnedFlag(w) == 0 && slot.Release(ACTIVITY_TASK, w) == 0);

	// A script that keeps no such variable: the slot works without one.
	w = quiet;
	w.flagOffset = 0;
	CHECK(slot.Take(ACTIVITY_TASK, w) && !slot.Interrupted(ACTIVITY_TASK, w));
	CHECK(slot.OwnedFlag(w) == 0 && slot.Release(ACTIVITY_TASK, w) == 0 && slot.Holder() == ACTIVITY_NONE);
}

namespace TaskLog {
static std::string events;   // S start, U update, E and the reason: end
static std::string heard;    // what the listener was told; '!' if the slot was not free yet
static eTaskEnd endInUpdate = NUM_TASKENDS;
static eTaskEnd endInStart = NUM_TASKENDS;
static const GameTask *startWhenHeard;   // the listener starts this one, once
static bool allowed = true;
static uint32 ranAtEnd;

static bool CanStart() { return allowed; }
static void Start()
{
	events += 'S';
	if (endInStart != NUM_TASKENDS)
		CTaskMgr::End(endInStart);
}
static void Update()
{
	events += 'U';
	if (endInUpdate != NUM_TASKENDS)
		CTaskMgr::End(endInUpdate);
}
static void End(eTaskEnd why)
{
	events += 'E';
	events += char('0' + why);
	ranAtEnd = CTaskMgr::RunningMs();
	CTaskMgr::End(TASKEND_FAILED);   // from inside the end: ignored
}
static void Ended(const GameTask *task, eTaskEnd why)
{
	heard += task->name;
	heard += char('0' + why);
	if (Standins::slot.Holder() != ACTIVITY_NONE || CTaskMgr::Current())
		heard += '!';
	if (startWhenHeard) {
		const GameTask *next = startWhenHeard;
		startWhenHeard = nullptr;
		if (CTaskMgr::Start(next) != TASKSTART_OK)
			heard += '?';
	}
}
} // namespace TaskLog

const GameTask g_aGameTasks[] = {
	{ "first", TaskLog::CanStart, TaskLog::Start, TaskLog::Update, TaskLog::End },
	{ "second", nullptr, TaskLog::Start, TaskLog::Update, TaskLog::End },
	{ nullptr, nullptr, nullptr, nullptr, nullptr }
};
const GameTaskEndedFn g_aTaskEndedHooks[] = { TaskLog::Ended, nullptr };

static void CheckTasks()
{
	using namespace TaskLog;
	Activity::World &world = Standins::world;
	const Activity::World quiet = {false, false, false, 40, 0};
	world = quiet;
	Standins::slot = Activity::Slot();
	Standins::radio = Standins::RadioState();
	Standins::timeStep = 2.5f;   // 50 ms a frame
	CTaskMgr::Reset();

	const GameTask *first = CTaskMgr::Find("first"), *second = CTaskMgr::Find("second");
	CHECK(first == &g_aGameTasks[0] && second == &g_aGameTasks[1] && !CTaskMgr::Find("third"));
	CHECK(CTaskMgr::Start(nullptr) == TASKSTART_REFUSED);

	// What stops a start, in the order it is looked at; none of it calls the task.
	Standins::playerOut = TASKEND_PLAYER_WASTED;
	world.cutscene = true;
	allowed = false;
	CHECK(CTaskMgr::Start(first) == TASKSTART_NO_PLAYER);
	Standins::playerOut = NUM_TASKENDS;
	Standins::radio.replay = true;
	CHECK(CTaskMgr::Start(first) == TASKSTART_NO_PLAYER);
	Standins::radio.replay = false;
	CHECK(CTaskMgr::Start(first) == TASKSTART_BUSY);
	world.cutscene = false;
	CHECK(CTaskMgr::Start(first) == TASKSTART_REFUSED);
	CHECK(events.empty() && !CTaskMgr::Current() && Standins::slot.Holder() == ACTIVITY_NONE && world.flagValue == 0);
	allowed = true;

	// It starts, holds the slot and runs.
	CHECK(CTaskMgr::Start(first) == TASKSTART_OK && CTaskMgr::Current() == first);
	CHECK(Standins::slot.Holder() == ACTIVITY_TASK && world.flagValue == 1);
	CHECK(CTaskMgr::Start(second) == TASKSTART_RUNNING);
	CTaskMgr::Update();
	CTaskMgr::Update();
	CHECK(events == "SUU" && CTaskMgr::RunningMs() == 100);
	// A replay neither updates it nor counts as its time.
	Standins::radio.replay = true;
	CTaskMgr::Update();
	Standins::radio.replay = false;
	CHECK(events == "SUU" && CTaskMgr::RunningMs() == 100);

	// It ends itself: one end, then the slot is free, then the listener hears of it.
	endInUpdate = TASKEND_PASSED;
	CTaskMgr::Update();
	endInUpdate = NUM_TASKENDS;
	CHECK(events == "SUUUE0" && ranAtEnd == 150 && heard == "first0");
	CHECK(!CTaskMgr::Current() && CTaskMgr::RunningMs() == 0);
	CHECK(Standins::slot.Holder() == ACTIVITY_NONE && world.flagValue == 0);
	CTaskMgr::End(TASKEND_FAILED);   // nothing runs
	CTaskMgr::Update();
	CHECK(events == "SUUUE0" && heard == "first0");

	// What ends it from outside. flag: the script's variable afterwards.
	auto restart = [&]() {
		events.clear();
		heard.clear();
		world = quiet;
		Standins::playerOut = NUM_TASKENDS;
		CHECK(CTaskMgr::Start(second) == TASKSTART_OK);
	};
	auto ended = [&](eTaskEnd why, int flag) {
		const std::string code(1, char('0' + why));
		CHECK(events == "SE" + code && heard == "second" + code);
		CHECK(!CTaskMgr::Current() && Standins::slot.Holder() == ACTIVITY_NONE && world.flagValue == flag);
	};
	restart();
	CTaskMgr::OnPlayerDown(PLAYERDOWN_WASTED);
	ended(TASKEND_PLAYER_WASTED, 0);
	restart();
	CTaskMgr::OnPlayerDown(PLAYERDOWN_BUSTED);
	ended(TASKEND_PLAYER_BUSTED, 0);
	restart();
	CTaskMgr::OnPlayerDown(PLAYERDOWN_FAILED_MISSION);
	ended(TASKEND_INTERRUPTED, 0);
	restart();
	Standins::playerOut = TASKEND_PLAYER_BUSTED;   // no signal: Update sees it
	CTaskMgr::Update();
	ended(TASKEND_PLAYER_BUSTED, 0);
	restart();
	world.cutscene = true;
	CTaskMgr::Update();
	ended(TASKEND_INTERRUPTED, 0);
	restart();
	world.missionThread = true;                    // that mission keeps the variable
	CTaskMgr::Update();
	ended(TASKEND_INTERRUPTED, 1);
	restart();
	CTaskMgr::EndSession();
	ended(TASKEND_SESSION, 0);
	// Nothing starts while the session goes, not even from a listener; the next session starts clean.
	CHECK(CTaskMgr::Start(first) == TASKSTART_NO_PLAYER && events == "SE7");
	CTaskMgr::Reset();
	restart();
	startWhenHeard = first;
	CTaskMgr::EndSession();
	CHECK(events == "SE7" && heard == "second7?" && !CTaskMgr::Current() && startWhenHeard == nullptr);
	CTaskMgr::Reset();

	// A task that cannot set itself up ends inside its start.
	events.clear();
	heard.clear();
	endInStart = TASKEND_FAILED;
	CHECK(CTaskMgr::Start(first) == TASKSTART_OK);
	endInStart = NUM_TASKENDS;
	CHECK(events == "SE1" && heard == "first1" && !CTaskMgr::Current());
	CHECK(Standins::slot.Holder() == ACTIVITY_NONE && world.flagValue == 0);

	// A listener may start the next task; it is updated from the next frame on.
	restart();
	startWhenHeard = first;
	endInUpdate = TASKEND_PASSED;
	CTaskMgr::Update();
	endInUpdate = NUM_TASKENDS;
	CHECK(events == "SUE0S" && heard == "second0" && CTaskMgr::Current() == first && CTaskMgr::RunningMs() == 0);
	CHECK(Standins::slot.Holder() == ACTIVITY_TASK && world.flagValue == 1);
	CTaskMgr::Update();
	CHECK(events == "SUE0SU" && CTaskMgr::RunningMs() == 50);
	CTaskMgr::End(TASKEND_CANCELLED);
	CHECK(events == "SUE0SUE3" && heard == "second0first3");

	// Reset forgets the task without calling it.
	restart();
	CTaskMgr::Reset();
	CHECK(events == "S" && heard.empty() && !CTaskMgr::Current() && CTaskMgr::Start(nullptr) == TASKSTART_REFUSED);

	Standins::slot = Activity::Slot();
	world = quiet;
	Standins::playerOut = NUM_TASKENDS;
	Standins::timeStep = 1.0f;
	Standins::Log().clear();
}

static void CheckRadarRules()
{
	using namespace RadarRules;

	// The legend of the pause map: every sprite once, in the order they came, and never past the end.
	int16 list[5] = {0, 0, 0, 0, 99};   // room for 4; the fifth is not the legend's
	int16 count = 0;
	CHECK(AddLegend(list, count, 4, 19) && count == 1 && list[0] == 19);
	CHECK(!AddLegend(list, count, 4, 19) && count == 1);
	CHECK(AddLegend(list, count, 4, -1) && AddLegend(list, count, 4, -2) && !AddLegend(list, count, 4, -1));
	CHECK(AddLegend(list, count, 4, RADAR_ICON_FIRST) && count == 4);
	CHECK(list[1] == -1 && list[2] == -2 && list[3] == RADAR_ICON_FIRST);
	CHECK(!AddLegend(list, count, 4, 7) && count == 4 && list[4] == 99);   // full: left out
	CHECK(!AddLegend(list, count, 4, 19) && count == 4);

	// Which of the fork's icons a sprite number is.
	CHECK(IconIndex(RADAR_ICON_FIRST - 1, 3) == -1 && IconIndex(RADAR_ICON_FIRST, 3) == 0);
	CHECK(IconIndex(RADAR_ICON_FIRST + 2, 3) == 2 && IconIndex(RADAR_ICON_FIRST + 3, 3) == -1);
	CHECK(IconIndex(0, 3) == -1 && IconIndex(-2, 3) == -1 && IconIndex(RADAR_ICON_FIRST, 0) == -1);
}

static void CheckDeliveryRules()
{
	using namespace Dispatch;

	// What ships: one tier, 50 m.
	const Limits shipped = DefaultLimits();
	CHECK(shipped.nearDist == 50.0f && shipped.maxDist == shipped.nearDist && shipped.minDist == 8.0f);
	CHECK(TierOf(50.0f, shipped) == TIER_NEAR && TierOf(50.01f, shipped) == TIER_NONE);

	// With a roadside tier, as it will be once such a vehicle has a radar blip.
	Limits l = shipped;
	l.maxDist = 200.0f;
	CHECK(TierOf(0.0f, l) == TIER_NEAR && TierOf(50.0f, l) == TIER_NEAR);
	CHECK(TierOf(50.01f, l) == TIER_ROADSIDE && TierOf(200.0f, l) == TIER_ROADSIDE && TierOf(200.01f, l) == TIER_NONE);

	// The player's level: 10 m either way, and 1 m more for every 10 m beyond 30 m.
	CHECK(SameLevel(5.0f, 10.0f, l) && SameLevel(5.0f, -10.0f, l));
	CHECK(!SameLevel(5.0f, 10.1f, l) && !SameLevel(5.0f, -10.1f, l));
	CHECK(SameLevel(30.0f, 10.0f, l) && !SameLevel(30.0f, 10.1f, l));
	CHECK(SameLevel(130.0f, -19.9f, l) && !SameLevel(130.0f, -20.1f, l));
	CHECK(!SameLevel(20.0f, 12.0f, l));          // a bridge overhead
	CHECK(SameLevel(107.0f, -8.3f, shipped));    // the road below the airport hangar

	// Every candidate is counted once, under the first rule it fails.
	const Candidate mixed[] = {
		{ 201.0f, 0.0f, true, false },    // too far
		{ 20.0f, 13.0f, true, false },    // other level
		{ 5.0f, 0.0f, true, false },      // too close
		{ 30.0f, 0.0f, false, false },    // blocked
		{ 60.0f, 1.0f, true, true },      // usable, seen
		{ 90.0f, -2.0f, true, false },    // usable, unseen: this one
		{ 120.0f, 0.0f, true, false },    // usable, unseen, farther
	};
	Report r;
	CHECK(Pick(mixed, 7, l, &r) == 5);
	CHECK(r.total == 7 && r.tooFar == 1 && r.otherLevel == 1 && r.tooClose == 1 && r.blocked == 1 && r.usable == 3 && r.unseen == 2);
	CHECK(Pick(mixed, 7, l, nullptr) == 5);
	// Under the shipped limits everything beyond 50 m is too far and nothing is left.
	CHECK(Pick(mixed, 7, shipped, &r) == -1 && r.tooFar == 4 && r.usable == 0 && WhyNone(r) == REFUSE_BLOCKED);

	// A spot the camera does not see before one it sees; among equals the nearest; the first of two alike.
	const Candidate seen[] = { { 40.0f, 0.0f, true, true }, { 20.0f, 0.0f, true, true }, { 20.0f, 0.0f, true, true } };
	CHECK(Pick(seen, 3, l, &r) == 1 && r.usable == 3 && r.unseen == 0);
	const Candidate unseen[] = { { 15.0f, 0.0f, true, true }, { 45.0f, 0.0f, true, false }, { 35.0f, 0.0f, true, false } };
	CHECK(Pick(unseen, 3, l, &r) == 2 && r.unseen == 2);
	const Candidate edge[] = { { 8.0f, 0.0f, true, true }, { 7.9f, 0.0f, true, false } };
	CHECK(Pick(edge, 2, l, &r) == 0 && r.tooClose == 1);

	// Why there is none.
	CHECK(Pick(mixed, 0, l, &r) == -1 && r.total == 0 && WhyNone(r) == REFUSE_NO_ROAD);
	const Candidate away[] = { { 300.0f, 0.0f, true, false }, { 20.0f, 15.0f, true, false } };
	CHECK(Pick(away, 2, l, &r) == -1 && WhyNone(r) == REFUSE_NO_ROAD);
	const Candidate full[] = { { 300.0f, 0.0f, true, false }, { 20.0f, 0.0f, false, false } };
	CHECK(Pick(full, 2, l, &r) == -1 && WhyNone(r) == REFUSE_BLOCKED);
	const Candidate tight[] = { { 3.0f, 0.0f, true, false } };
	CHECK(Pick(tight, 1, l, &r) == -1 && WhyNone(r) == REFUSE_BLOCKED);

	// The road network: the group with the most nodes, of equals the first; the rest is off it.
	const int32 vice[] = { 0, 2498, 264, 135, 76 };   // Vice City's, as paths.ipl has them
	CHECK(LargestGroup(vice, 5) == 1 && LargestGroup(vice + 2, 3) == 0);
	const int32 late[] = { 0, 3, 9, 9, 0 };
	CHECK(LargestGroup(late, 5) == 2 && LargestGroup(late, 2) == 1 && LargestGroup(late, 1) == -1 && LargestGroup(late, 0) == -1);
	CHECK(r.offNetwork == 0);   // Pick leaves it to its caller

	// The lane a parked vehicle stands in.
	CHECK(LaneOffset(1, 1, 0.0f) == 2.5f && LaneOffset(2, 2, 0.0f) == 7.5f && LaneOffset(1, 1, 0.625f) == 3.125f);
	CHECK(LaneOffset(2, 1, 0.0f) == 2.5f && LaneOffset(1, 3, 0.0f) == 2.5f);   // never past the narrower side
	CHECK(LaneOffset(0, 1, 0.0f) == 0.0f && LaneOffset(1, 0, 0.0f) == 0.0f);   // one lane, one way: on the node
	CHECK(LaneOffset(0, 2, 0.0f) == 2.5f && LaneOffset(3, 0, 0.0f) == 5.0f && LaneOffset(0, 0, 0.0f) == 0.0f);
}

// The file the game ships: every entry loads, and no line of it draws a remark.
static void CheckShippedTable(const std::string &root)
{
	ReadControls(root + "/src/core/ControllerConfig.cpp");
	const std::string path = root + "/gamefiles/data/text.ini";
	std::ifstream file(path, std::ios::binary);
	if (!file) {
		std::cerr << "ForkChecks: cannot open " << path << " (the argument is the repository root)\n";
		std::exit(1);
	}
	std::ostringstream data;
	data << file.rdbuf();
	SetFile("text.ini", data.str());

	Standins::Log().clear();
	CForkText::Load();
	CHECK(Standins::Logged("Data:") == 0);
	CHECK(Standins::Log().size() == 1 && Standins::Logged("entries from") == 1);

	int sections = 0;
	std::istringstream lines(data.str());
	for (std::string line; std::getline(lines, line);)
		sections += line.compare(0, 1, "[") == 0;
	CHECK(sections > 0);
	CHECK(Standins::Logged(("Text: " + std::to_string(sections) + " entries").c_str()) == 1);

	Standins::Chinese() = true;
	const Wide chinese(CForkText::Get("hangar.title"), CForkText::Get("hangar.title") + 2);
	Standins::Chinese() = false;
	CHECK(chinese[0] > 0x7F && CForkText::Get("hangar.title")[0] < 0x7F);
	CHECK(Standins::Log().size() == 1);   // both keys are in the file
}

int main(int argc, char **argv)
{
	CheckFocusAgainstOldGates();
	CheckFocusOwnership();
	CheckFocusProtocol();
	CheckInteractPoints();
	CheckPolMavNavigation();
	CheckPolMavRecovery();
	CheckRadioSlots();
	CheckComms();
	CheckActivitySlot();
	CheckTasks();
	CheckRadarRules();
	CheckDeliveryRules();
	CheckValues();
	CheckUtf8();
	CheckRead();
	CheckSections();
	SetControls();
	CheckTextRules();
	CheckFill();
	CheckTable();
	CheckShippedTable(argc > 1 ? argv[1] : ".");
	std::cout << "ForkChecks passed\n";
}
