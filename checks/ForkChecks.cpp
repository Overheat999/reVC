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
#include "../src/core/GameplayClocks.h"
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
#include "../src/peds/AttackLoopRules.h"
#include "../src/weapons/CombatClock.h"
#include "../src/control/DeliveryRules.h"
#include "../src/control/DriveRules.h"
#include "../src/control/SellerRules.h"
#include "../src/control/OwnedCarRules.h"
#include "../src/control/RandomEventRules.h"
#include "../src/control/HotCarRules.h"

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
		for (unsigned controls : {0u, 32u, 512u, 1024u, 1536u, 2048u, 2560u}) {
			if (who != UIFOCUS_NONE && MayOpen(who, measured, controls, owner))
				CHECK(taken == who);
			if (MayStay(who, measured, controls, owner))
				CHECK(owner == who && who != UIFOCUS_NONE);
		}
	}
	CHECK(RuleOf(UIFOCUS_NONE).controls == 0 && RuleOf(UIFOCUS_PHONE).controls == 0);
	CHECK((RuleOf(UIFOCUS_HANGAR).controls & RuleOf(UIFOCUS_DEBUG_MENU).controls) == 0);

	// The truck shop: a bit of its own, and the hangar selector's manners.
	const unsigned shop = RuleOf(UIFOCUS_SHOP).controls;
	CHECK(shop != 0 && (shop & (RuleOf(UIFOCUS_HANGAR).controls | RuleOf(UIFOCUS_DEBUG_MENU).controls)) == 0);
	CHECK(RuleOf(UIFOCUS_SHOP).open == RuleOf(UIFOCUS_HANGAR).open && RuleOf(UIFOCUS_SHOP).keep == RuleOf(UIFOCUS_HANGAR).keep);
	// It opens when the player plays, and over the phone; not over the hangar, in a cutscene,
	// paused, or while something else holds the controls.
	CHECK(MayOpen(UIFOCUS_SHOP, 0, 0, UIFOCUS_NONE) && MayOpen(UIFOCUS_SHOP, 0, 0, UIFOCUS_PHONE));
	CHECK(!MayOpen(UIFOCUS_SHOP, 0, 1024, UIFOCUS_HANGAR) && !MayOpen(UIFOCUS_SHOP, UIBUSY_CUTSCENE, 0, UIFOCUS_NONE));
	CHECK(!MayOpen(UIFOCUS_SHOP, UIBUSY_PAUSED, 0, UIFOCUS_NONE) && !MayOpen(UIFOCUS_SHOP, 0, 32, UIFOCUS_NONE));
	CHECK(!MayOpen(UIFOCUS_SHOP, UIBUSY_REPLAY, 0, UIFOCUS_NONE) && !MayOpen(UIFOCUS_SHOP, 0, 512, UIFOCUS_DEBUG_MENU));
	// Open, it stays behind the pause menu and goes when a cutscene starts, when the debug
	// menu opens over it and when a script takes the controls as well.
	CHECK(MayStay(UIFOCUS_SHOP, 0, shop, UIFOCUS_SHOP) && MayStay(UIFOCUS_SHOP, UIBUSY_MENU | UIBUSY_PAUSED, shop, UIFOCUS_SHOP));
	CHECK(!MayStay(UIFOCUS_SHOP, UIBUSY_CUTSCENE, shop, UIFOCUS_SHOP) && !MayStay(UIFOCUS_SHOP, 0, shop | 512, UIFOCUS_DEBUG_MENU));
	CHECK(!MayStay(UIFOCUS_SHOP, 0, shop | 32, UIFOCUS_SHOP) && !MayStay(UIFOCUS_SHOP, 0, 0, UIFOCUS_NONE));
	// Its camera stands where the player does: he is not drawn. Nobody else hides him.
	for (int who = 0; who < NUM_UIFOCUS; who++)
		CHECK(HidesPlayer((eUiFocus)who) == (who == UIFOCUS_SHOP || who == UIFOCUS_CARSHOP));
	// While it is open no hotkey of the game world acts and the phone does not open.
	CHECK(!MayOpen(UIFOCUS_NONE, 0, shop, UIFOCUS_SHOP) && !MayOpen(UIFOCUS_PHONE, 0, shop, UIFOCUS_SHOP));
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

	for (int fps : {30, 60}) {
		Clearance clearance;
		clearance.Require(52.0f);
		for (int frame = 1; frame <= fps * 4; frame++) {
			clearance.Advance(frame * 1000 / fps - (frame - 1) * 1000 / fps);
			clearance.Require(43.0f); // a lower tree cannot keep refreshing the high one
			if (frame <= fps * 3)
				CHECK(clearance.floorZ == 52.0f);
		}
		CHECK(fabsf(clearance.floorZ - 49.5f) < 0.001f);
		clearance.Require(55.0f);
		CHECK(clearance.floorZ == 55.0f && clearance.holdMs == 3000);
		const float dt = 50.0f / fps;
		CHECK(ApproachLimit(-1.0f, 12.0f, 0.0f, dt) == 0.0f);
		const float level = ApproachLimit(8.0f, 12.0f, 0.0f, dt);
		CHECK(level > 0.0f && level < 0.07f);
		CHECK(ApproachLimit(8.0f, 12.0f, -0.1f, dt) < level);
		CHECK(ApproachLimit(8.0f, 12.0f, 0.1f, dt) > level);
		CHECK(ApproachLimit(8.0f, 0.0f, 0.0f, dt) <= sqrtf(TwiceDecel * 8.0f));
	}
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

// One attack of an NPC with a gun, frame by frame, as CPed::Attack goes about it. SetAttack has
// just approved it while the fire animation stands at time; the shoot timer runs for burst
// seconds; owes is whether the attack owes its try at a shot. fade is for how many frames the
// animation that is there is still fading away to be removed (a ped that was hit, an animation
// that has ended): it is left alone, and a new one starts at the draw when it has gone.
// How many frames until the fire frame is passed; -1 when the attack ends without that.
// Left out: reloads, a shot that is refused, the rifles' longer loop, steps of changing length.
static int FramesToShot(float time, float step, float loopStart, float loopEnd, float fire, float length, float burst, bool owes, int fade = 0)
{
	using namespace AttackLoop;
	bool attacking = true;   // bIsAttacking, as SetAttack leaves it
	float elapsed = 0.0f, before = time;
	for (int frame = 0; frame < 2000; frame++) {
		const bool fading = frame < fade;
		if (frame == fade && fade > 0) {
			if (!(attacking || elapsed < burst || owes))
				return -1;   // FinishedAttackCB has ended the attack
			time = 0.0f;     // the branch of Attack that finds no animation
		}
		if (frame > 0 && !fading && Crossed(before, time, fire))
			return frame;
		if (time > loopEnd && !DiscardingGun(true, fading, fading ? -8.0f : 0.0f)) {
			const bool inWindow = InWrapWindow(time, step, loopEnd);
			const bool late = WrapsLate(inWindow, true, fading);
			if (Wraps(inWindow, late, attacking, elapsed < burst, owes && !fading))
				time = late ? LateRestart(time, loopStart, loopEnd, length) : loopStart;
			else if (time >= length && !fading)
				return -1;
		}
		if (time > fire)
			attacking = false;
		before = time;
		if (!fading)
			time += step;
		elapsed += step;
	}
	return -1;
}

static bool AboutEqual(float a, float b)
{
	const float d = a - b;
	return d < 0.0001f && d > -0.0001f;
}

static void CheckAttackLoop()
{
	using namespace AttackLoop;

	// The MP5 was stopped at 200 ms. Even a live burst timer must not restart that clip.
	for (float hz : {30.0f, 60.0f, 144.0f}) {
		const float stopped = 0.2f, dt = 1.0f / hz;
		const bool restart = !DiscardingGun(true, true, -8.0f) &&
		                     Wraps(InWrapWindow(stopped, dt, 14.0f / 30), false, false, true, false);
		CHECK(!restart);
		CHECK(FramesToShot(stopped, dt, 11.0f / 30, 14.0f / 30, 11.0f / 30, 1.0f, 0.0f, true, 4) > 4 + int(0.3f * hz));
	}
	// Aiming an Uzi or crouching SPAS parks on the key. Consume precisely once.
	for (float key : {12.0f / 30.0f, 14.0f / 30.0f}) {
		for (int ticks : {166674, 166675, 166676, 333331, 333332, 333333}) {
			const float dt = ticks / 10000000.0f;
			const float next = key + dt;
			CHECK(Crossed(key, next, key) && !Crossed(next, next, key));
			CHECK(!Crossed(key - dt, key, key) && !Crossed(next, next + dt, key));
		}
	}

	// The window the game has always had: two steps behind the loop's end.
	CHECK(InWrapWindow(0.5f, 0.125f, 0.5f) && InWrapWindow(0.75f, 0.125f, 0.5f) && !InWrapWindow(0.8125f, 0.125f, 0.5f));
	CHECK(InWrapWindow(0.25f, 0.125f, 0.5f) && InWrapWindow(1.0f, 0.25f, 0.5f) && !InWrapWindow(1.0f, 0.125f, 0.5f));

	// Behind it only an NPC's gun goes back, and not with an animation that is on its way out.
	CHECK(WrapsLate(false, true, false) && !WrapsLate(true, true, false) && !WrapsLate(false, false, false) && !WrapsLate(false, true, true));
	CHECK(!WrapsLate(true, false, true) && !WrapsLate(true, true, true) && !WrapsLate(false, false, true) && !WrapsLate(true, false, false));

	// It goes back, in the window or late, while the burst is on: any of the three says so.
	CHECK(Wraps(true, false, true, false, false) && Wraps(true, false, false, true, false) && Wraps(true, false, false, false, true));
	CHECK(Wraps(false, true, true, false, false) && Wraps(false, true, false, true, false) && Wraps(false, true, false, false, true));
	CHECK(!Wraps(true, false, false, false, false) && !Wraps(false, true, false, false, false) && !Wraps(true, true, false, false, false));
	CHECK(!Wraps(false, false, true, true, true) && !Wraps(false, false, true, false, false));

	// Where a late wrap goes back to: the loop's start while the gun is up, the draw's beginning
	// at the animation's end, and in between as far into the draw as the tail has to go.
	const float start = 0.4f, end = 0.6f, length = 1.0f;
	CHECK(LateRestart(0.6f, start, end, length) == start && LateRestart(0.5f, start, end, length) == start);
	CHECK(LateRestart(1.0f, start, end, length) == 0.0f && LateRestart(1.5f, start, end, length) == 0.0f);
	CHECK(AboutEqual(LateRestart(0.8f, start, end, length), 0.2f) && AboutEqual(LateRestart(0.7f, start, end, length), 0.3f) &&
	      AboutEqual(LateRestart(0.9f, start, end, length), 0.1f));
	float last = start;
	for (float t = 0.6f; t <= 1.0f; t += 0.01f) {
		const float at = LateRestart(t, start, end, length);
		CHECK(at <= last && at >= 0.0f && at <= start);   // never forward, never behind the loop's start
		last = at;
	}
	// An animation that ends with its loop has no tail; a loop that starts with the animation has no draw.
	CHECK(LateRestart(0.7f, start, end, 0.6f) == start && LateRestart(0.7f, start, end, 0.5f) == start);
	CHECK(LateRestart(0.8f, 0.0f, end, length) == 0.0f && LateRestart(0.8f, -0.1f, end, length) == 0.0f);

	// What went wrong before, one case of each. A pistol (loop 11 to 18, fire 14, in thirtieths
	// of a second) at 30 frames a second, its animation a second long.
	const float f30 = 1.0f / 30.0f;
	const float ps = 11 * f30, pe = 18 * f30, pf = 14 * f30;
	// Approved in the tail, no timer set yet and nothing owed: it goes back at once and fires.
	CHECK(FramesToShot(25 * f30, f30, ps, pe, pf, 1.0f, 0.0f, false) > 0);
	// In the loop behind the fire frame, the timer outlasts the loop: the next round fires.
	CHECK(FramesToShot(15 * f30, f30, ps, pe, pf, 1.0f, 0.5f, false) > 0);
	// A sawn-off shotgun (14 to 50, fire 15): the loop outlasts the timer. Nothing without the
	// owed shot, as it used to be; with it the loop is finished and the next round fires.
	CHECK(FramesToShot(20 * f30, f30, 14 * f30, 50 * f30, 15 * f30, 2.0f, 0.3f, false) == -1);
	CHECK(FramesToShot(20 * f30, f30, 14 * f30, 50 * f30, 15 * f30, 2.0f, 0.3f, true) > 30);
	// Approved while the old animation fades away (4 frames for a ped that was hit, 8 for an
	// animation that has ended): the new one draws and fires, because the shot is owed. A
	// timer shorter than the fade does not do that by itself.
	const int afterHit = FramesToShot(16 * f30, f30, ps, pe, pf, 1.0f, 0.0f, true, 4);
	CHECK(afterHit >= 4 + 14 && afterHit <= 4 + 16);
	CHECK(FramesToShot(1.0f, f30, ps, pe, pf, 1.0f, 0.0f, true, 8) >= 8 + 14);
	CHECK(FramesToShot(1.0f, f30, ps, pe, pf, 1.0f, 0.1f, false, 8) == -1 && FramesToShot(1.0f, f30, ps, pe, pf, 1.0f, 0.5f, false, 8) > 0);

	// Every gun of weapon.dat (loop start, loop end, fire frame; standing and crouching) and the
	// cops' pistol, at 30, 60 and 144 frames a second, with a tail of 6, 15 and 40 frames and
	// no timer at all: wherever the animation stands when the attack is approved, fading or
	// not, the shot comes, and no later than a fade, a loop and a draw away.
	static const int guns[][3] = {
		{11, 18, 14}, {11, 18, 12}, {10, 31, 14}, {14, 37, 16}, {12, 34, 15}, {9, 26, 13}, {14, 20, 15}, {14, 20, 14}, {14, 50, 15},
		{14, 56, 15}, {11, 15, 14}, {11, 15, 12}, {12, 14, 12}, {11, 13, 12}, {11, 13, 13}, {11, 13, 11}, {11, 14, 11}, {11, 14, 12},
		{14, 17, 15}, {12, 17, 14}, {11, 16, 13}, {11, 17, 14}, {12, 16, 13}, {10, 12, 10}, {11, 12, 11}, {10, 14, 12}, {11, 19, 14},
	};
	static const float rates[] = { 30.0f, 60.0f, 144.0f };
	static const int tails[] = { 6, 15, 40 };
	int attacks = 0;
	for (const int *gun : guns)
		for (float rate : rates)
			for (int tail : tails)
				for (int fade = 0; fade <= 8; fade += 4) {
					const float step = 1.0f / rate, s = gun[0] / 30.0f, e = gun[1] / 30.0f, f = gun[2] / 30.0f, len = (gun[1] + tail) / 30.0f;
					for (float t = 0.0f; t <= len + step; t += step * 0.37f) {
						const int frames = FramesToShot(t > len ? len : t, step, s, e, f, len, 0.0f, true, fade);
						CHECK(frames > 0 && frames <= fade + int((e + f) * rate) + 4);
						attacks++;
					}
				}
	CHECK(attacks > 50000);
}

static void CheckCombatClock()
{
	using namespace CombatClock;
	for (int roll = 0; roll < 2048; ++roll) {
		const int16_t delay = VehicleDelay(roll);
		CHECK(delay >= 1000 && delay <= 3047 && QuickDelay(delay) > 0);
	}
	CHECK(!QuickDelay(0) && QuickDelay(1) == 1 && QuickDelay(9) == 1 && QuickDelay(10) == 1);
	CHECK(QuickDelay(QuickDelay(17)) == 1);
	uint8_t iter = 1;
	for (int frame = 0; frame < 5200; ++frame) {
		const uint8_t next = NextIteration(iter);
		CHECK(next && (next & 1) != (iter & 1) && (frame < 6 || next > 5));
		iter = next;
	}
	for (int hz : {30, 60, 120, 144, 240}) {
		for (int percent : {100, 35, 20}) {
			const uint32_t start = 65520;
			uint16_t last = uint16_t(start);
			CHECK(Advance(last, start, 33) == 0);
			uint32_t old = 0, burned = 0;
			int gas = 0, saw = 0;
			float speed = 0.35f, distance = 0.0f;
			const float dt = percent / (100.0f * hz);
			for (uint32_t frame = 1; old < 7000; ++frame) {
				const uint32_t now = frame * percent * 10 / hz;
				const uint32_t ms = now - old;
				burned += Advance(last, start + now, ms);
				CHECK(burned == now && Advance(last, start + now, ms) == 0);
				saw += Ticks(now, ms);
				gas += Ticks(now, ms, true, 20000);
				if (distance < 100.0f) {
					speed *= RocketFactor(dt);
					distance += speed * 50.0f * dt;
					if (distance >= 100.0f)
						CHECK(now >= 1220 && now <= 1280);
				}
				old = now;
			}
			CHECK(distance >= 100.0f && saw == 210);
			CHECK(gas == Ticks(7000, 7000, true, 20000));
			CHECK(Advance(last, start + old + 25, 0) == 0);
		}
	}
	CHECK(Ticks(100, 100) == 3 && Ticks(125, 0) == 0);
	CHECK(Ticks(1023, 512, true, 20000) == 15);
	CHECK(Ticks(511, 511, true, 20000) == 0 && Ticks(20500, 500, true, 20000) == 0);
}

static void CheckGameplayClocks()
{
	GameplayClocks::RegenWait wait;
	wait.Update(1000, 20, 1000, 0, true);
	for (uint32 t = 1020; t <= 2000; t += 20)
		wait.Update(t, 20, 1000, 0, false);
	wait.Update(9020, 20, 1000, 0, false); // No player updates during a seven-second cutscene.
	CHECK(wait.elapsedMs == 1020);
	for (uint32 t = 9040; t <= 16020; t += 20)
		wait.Update(t, 0, 1000, 0, false);
	CHECK(wait.elapsedMs == 1020);
	wait.Update(16040, 0, 1000, 16040, false);
	CHECK(wait.elapsedMs == 0);
	wait.Update(16060, 20, 1000, 16040, false);
	CHECK(wait.elapsedMs == 20);
	wait.Update(600, 20, 1000, 16040, false);
	CHECK(wait.elapsedMs == 0);

	for (uint32 hz : {30u, 60u, 120u, 144u}) {
		GameplayClocks::JetHaze haze[2];
		uint32 count[2] = {}, previous = 0;
		for (uint32 frame = 1; frame <= 10 * hz; ++frame) {
			const uint32 now = frame * 1000 / hz;
			for (int nozzle = 0; nozzle < 2; ++nozzle) {
				count[nozzle] += haze[nozzle].Due(7, now, now - previous);
				CHECK(!haze[nozzle].Due(7, now, now - previous));
			}
			previous = now;
		}
		CHECK(count[0] == 150 && count[1] == 150);
	}
	GameplayClocks::JetHaze haze;
	CHECK(!haze.Due(7, 60, 60));
	CHECK(!haze.Due(8, 80, 20));    // A new jet cannot inherit the old jet's credit.
	CHECK(!haze.Due(8, 5080, 60));  // No backlog after rain or loss of visibility.
	CHECK(haze.Due(8, 5100, 20));
}

static void CheckDeliveryRules()
{
	using namespace Dispatch;

	// What ships: one tier, 50 m, preferring spots out of view.
	const Limits shipped = DefaultLimits();
	CHECK(shipped.nearDist == 50.0f && shipped.maxDist == shipped.nearDist && shipped.minDist == 8.0f && shipped.preferUnseen);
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
	Limits nearest = l;
	nearest.preferUnseen = false;
	CHECK(Pick(unseen, 3, nearest, &r) == 0 && r.usable == 3 && r.unseen == 2);
	CHECK(Pick(mixed, 7, nearest, &r) == 4 && r.usable == 3 && r.unseen == 2);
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

	// The lane a vehicle stands in: the outermost of the direction it faces.
	CHECK(LaneOffset(1, 1, 0.0f) == 2.5f && LaneOffset(2, 2, 0.0f) == 7.5f && LaneOffset(1, 1, 0.625f) == 3.125f);
	CHECK(LaneOffset(2, 1, 0.0f) == 7.5f && LaneOffset(1, 3, 0.0f) == 2.5f);   // the lanes behind it do not count
	CHECK(LaneOffset(0, 1, 0.0f) == 0.0f && LaneOffset(1, 0, 0.0f) == 0.0f);   // one lane, one way: on the node
	CHECK(LaneOffset(0, 2, 0.0f) == 2.5f && LaneOffset(3, 0, 0.0f) == 5.0f && LaneOffset(0, 0, 0.0f) == 0.0f);
	// A link the map gives no lanes says -1: that is none.
	CHECK(LaneOffset(-1, 2, 0.0f) == 2.5f && LaneOffset(2, -1, 0.0f) == 2.5f && LaneOffset(-1, -1, 9.0f) == 0.0f);

	// A vehicle left to itself faces the way the traffic goes: it is turned round on a one-way
	// road that runs the other way, and nowhere else.
	CHECK(FacesTraffic(1, 1) && FacesTraffic(2, 0) && !FacesTraffic(0, 1) && !FacesTraffic(0, 3));
	CHECK(FacesTraffic(0, 0) && FacesTraffic(-1, -1) && FacesTraffic(1, -1) && !FacesTraffic(-1, 1));
}

// Frames of 100 ms at one spot until the watchdog says something or a minute is over; ms is
// how long that took. A metre's wobble is no getting on.
static Drive::eStep StandStill(Drive::Watch &w, bool held, const Drive::WatchLimits &l, int32 &ms)
{
	for (ms = 100; ms <= 60000; ms += 100) {
		const Drive::eStep step = Drive::Step(w, w.x + 1.0f, w.y, 100.0f, held, l);
		if (step != Drive::STEP_NONE)
			return step;
	}
	ms = 60000;
	return Drive::STEP_NONE;
}

static void CheckDriveRules()
{
	using namespace Drive;

	// What ships.
	const Profile fast = DefaultProfile(false), lawful = DefaultProfile(true);
	CHECK(!fast.lawful && lawful.lawful && fast.locked && lawful.locked && !fast.remote && !lawful.remote);
	CHECK(fast.speed == 18 && lawful.speed == 12 && fast.range == 300.0f && lawful.range == 300.0f);
	CHECK(fast.watch.windowMs == 8000.0f && fast.watch.gain == 5.0f && fast.watch.totalMs == 90000.0f && fast.watch.strikes == 3);
	CHECK(lawful.watch.windowMs == 20000.0f && lawful.watch.totalMs == 150000.0f && lawful.watch.strikes == 3);
	const EntryLimits ring = DefaultEntryLimits();
	CHECK(ring.minDist == 80.0f && ring.maxDist == 160.0f && ring.minFromPlayer == 80.0f && ring.needCollision);
	CHECK(ring.maxFromPlayer == 0.0f && RemoteEntryLimits().maxFromPlayer == 0.0f);   // the order's profile sets it
	CHECK(ring.maxDetour == 2.5f && ring.maxRoute == 400.0f);
	CHECK(!RemoteEntryLimits().needCollision && RemoteEntryLimits().minDist > ring.maxDist);

	// Slowly over the last stretch, and never faster than the profile says.
	CHECK(ApproachSpeed(18, 200.0f) == 18 && ApproachSpeed(18, 25.0f) == 18 && ApproachSpeed(18, 24.0f) == 17);
	CHECK(ApproachSpeed(18, 17.5f) == 12 && ApproachSpeed(18, 10.0f) == 7 && ApproachSpeed(18, 0.0f) == 7);
	CHECK(ApproachSpeed(5, 0.0f) == 5 && ApproachSpeed(7, 20.0f) == 7 && ApproachSpeed(8, 11.0f) == 7);
	for (int32 d = 0; d < 60; d++)
		CHECK(ApproachSpeed(18, (float)d) <= ApproachSpeed(18, (float)(d + 1)) && ApproachSpeed(18, (float)d) >= 7);
	CHECK(IsAtPlace(0.0f) && IsAtPlace(12.0f) && !IsAtPlace(12.1f));
	CHECK(IsStationary(0.0f) && IsStationary(0.5f) && !IsStationary(0.51f) && !IsStationary(3.5f));
	CHECK(Dispatch::CanMeet(1.0f, 0.2f) && !Dispatch::CanMeet(1.0f, 15.0f) && !Dispatch::CanMeet(1.0f, -4.0f));
	CHECK(!Dispatch::CanMeet(30.0f, 4.0f) && Dispatch::CanMeet(50.0f, 4.0f));
	CHECK(Dispatch::CanReusePlace(Dispatch::REFUSE_BLOCKED, 20.0f, 0.0f));
	CHECK(!Dispatch::CanReusePlace(Dispatch::REFUSE_BLOCKED, 7.0f, 0.0f));
	CHECK(!Dispatch::CanReusePlace(Dispatch::REFUSE_NO_ROAD, 51.0f, 0.0f));
	CHECK(!Dispatch::CanReusePlace(Dispatch::REFUSE_NO_ROAD, 20.0f, 20.0f));
	CHECK(!Dispatch::CanReusePlace(Dispatch::REFUSE_WATER, 20.0f, 0.0f));

	// Every candidate is counted once, under the first rule it fails; the usable ones come out
	// the unseen first, nearest to the place, then the seen, farthest from the player.
	const Drive::Entry mixed[] = {
		{ 70.0f, 120.0f, true, false },     // 0: inside the ring
		{ 170.0f, 200.0f, true, false },    // 1: outside it
		{ 100.0f, 60.0f, true, false },     // 2: too near the player
		{ 100.0f, 150.0f, false, false },   // 3: the map is not loaded there
		{ 120.0f, 140.0f, true, true },     // 4: usable, seen
		{ 130.0f, 150.0f, true, false },    // 5: usable, unseen
		{ 90.0f, 100.0f, true, false },     // 6: usable, unseen, nearer to the place: the first
		{ 150.0f, 180.0f, true, true },     // 7: usable, seen, farther from the player: before 4
	};
	int32 order[8];
	EntryReport r;
	CHECK(RankEntries(mixed, 8, ring, order, 8, &r) == 4);
	CHECK(order[0] == 6 && order[1] == 5 && order[2] == 7 && order[3] == 4);
	CHECK(r.total == 8 && r.outOfRing == 2 && r.nearPlayer == 1 && r.notLoaded == 1 && r.usable == 4 && r.unseen == 2);
	CHECK(r.farFromPlayer == 0 && r.tried == 0 && r.noRoute == 0 && r.blocked == 0);   // the last three are the caller's
	// No farther from the player than the unit's range: 150 m is in it, 180 m is not.
	EntryLimits inRange = ring;
	inRange.maxFromPlayer = 150.0f;
	CHECK(RankEntries(mixed, 8, inRange, order, 8, &r) == 3 && order[0] == 6 && order[1] == 5 && order[2] == 4);
	CHECK(r.farFromPlayer == 1 && r.usable == 3 && r.unseen == 2 && r.notLoaded == 1);
	// With room for fewer the best stay, whatever order they came in.
	CHECK(RankEntries(mixed, 8, ring, order, 2, &r) == 2 && order[0] == 6 && order[1] == 5 && r.usable == 4);
	CHECK(RankEntries(mixed, 8, ring, order, 3, nullptr) == 3 && order[0] == 6 && order[1] == 5 && order[2] == 7);
	CHECK(RankEntries(mixed, 8, ring, order, 1, nullptr) == 1 && order[0] == 6);
	CHECK(RankEntries(mixed, 8, ring, order, 0, &r) == 0 && r.usable == 4);
	CHECK(RankEntries(mixed, 0, ring, order, 8, &r) == 0 && r.total == 0 && r.usable == 0);
	// The edges of the ring are of it.
	const Drive::Entry edges[] = {
		{ 80.0f, 80.0f, true, false }, { 160.0f, 300.0f, true, false },
		{ 79.9f, 90.0f, true, false }, { 160.1f, 300.0f, true, false }, { 100.0f, 79.9f, true, false },
	};
	CHECK(RankEntries(edges, 5, ring, order, 8, &r) == 2 && order[0] == 0 && order[1] == 1 && r.outOfRing == 2 && r.nearPlayer == 1);
	CHECK(r.usable == 2 && r.unseen == 2);
	// Where the map need not be loaded, the one it is not loaded at is as good as any.
	EntryLimits anywhere = ring;
	anywhere.needCollision = false;
	CHECK(RankEntries(mixed, 8, anywhere, order, 8, &r) == 5 && r.notLoaded == 0 && order[0] == 6 && order[1] == 3 && order[2] == 5);
	// Of equals the earlier one.
	const Drive::Entry twins[] = {
		{ 100.0f, 100.0f, true, false }, { 100.0f, 100.0f, true, false },
		{ 100.0f, 100.0f, true, true }, { 100.0f, 100.0f, true, true },
	};
	CHECK(RankEntries(twins, 4, ring, order, 4, nullptr) == 4 && order[0] == 0 && order[1] == 1 && order[2] == 2 && order[3] == 3);
	CHECK(RankEntries(twins, 4, ring, order, 1, nullptr) == 1 && order[0] == 0);
	CHECK(RankEntries(twins + 2, 2, ring, order, 1, nullptr) == 1 && order[0] == 0);

	// The way by road: no longer than 2.5 times the straight line, and 400 m at most.
	CHECK(RouteOk(100.0f, 80.0f, ring) && RouteOk(200.0f, 80.0f, ring) && !RouteOk(200.1f, 80.0f, ring));
	CHECK(RouteOk(400.0f, 160.0f, ring) && !RouteOk(400.1f, 160.0f, ring));
	CHECK(RouteOk(400.0f, 200.0f, ring) && !RouteOk(401.0f, 200.0f, ring));   // within the detour, too far in metres
	CHECK(!RouteOk(0.0f, 100.0f, ring) && !RouteOk(-1.0f, 100.0f, ring));

	// The watchdog. A vehicle that drives draws no step.
	const WatchLimits wl = fast.watch;
	Watch w;
	StartWatch(w, 10.0f, 20.0f);
	CHECK(w.x == 10.0f && w.y == 20.0f && w.stillMs == 0.0f && w.totalMs == 0.0f && w.strikes == 0);
	for (int32 i = 1; i <= 100; i++)
		CHECK(Step(w, 10.0f + i, 20.0f, 100.0f, false, wl) == STEP_NONE);
	CHECK(w.strikes == 0 && w.totalMs == 10000.0f && w.stillMs < 500.0f && w.x == 110.0f);

	// One that stands: the order again after 8 s, a new entry after 16, the end after 24.
	int32 ms = 0;
	StartWatch(w, 0.0f, 0.0f);
	CHECK(StandStill(w, false, wl, ms) == STEP_REJOIN && ms == 8000 && w.strikes == 1);
	CHECK(StandStill(w, false, wl, ms) == STEP_RELOCATE && ms == 8000 && w.strikes == 2);
	Relocated(w, 500.0f, 400.0f);
	CHECK(w.x == 500.0f && w.y == 400.0f && w.stillMs == 0.0f && w.strikes == 2 && w.totalMs == 16000.0f);
	CHECK(StandStill(w, false, wl, ms) == STEP_GIVE_UP && ms == 8000);
	// Watched it is never put elsewhere; nothing else changes for being watched.
	CHECK(IfWatched(STEP_RELOCATE, true) == STEP_REJOIN && IfWatched(STEP_RELOCATE, false) == STEP_RELOCATE);
	CHECK(IfWatched(STEP_NONE, true) == STEP_NONE && IfWatched(STEP_REJOIN, true) == STEP_REJOIN && IfWatched(STEP_GIVE_UP, true) == STEP_GIVE_UP);
	CHECK(IfWatched(STEP_NONE, false) == STEP_NONE && IfWatched(STEP_REJOIN, false) == STEP_REJOIN && IfWatched(STEP_GIVE_UP, false) == STEP_GIVE_UP);
	// The whole of it for a vehicle the player looks at: the order twice, then the end.
	StartWatch(w, 0.0f, 0.0f);
	CHECK(IfWatched(StandStill(w, false, wl, ms), true) == STEP_REJOIN && w.strikes == 1);
	CHECK(IfWatched(StandStill(w, false, wl, ms), true) == STEP_REJOIN && w.strikes == 2);
	CHECK(IfWatched(StandStill(w, false, wl, ms), true) == STEP_GIVE_UP && w.totalMs == 24000.0f);
	// Getting on takes the strikes away: 5 m from where it was, not 4.9, in any direction.
	StartWatch(w, 0.0f, 0.0f);
	CHECK(StandStill(w, false, wl, ms) == STEP_REJOIN && w.strikes == 1);
	CHECK(Step(w, 4.9f, 0.0f, 100.0f, false, wl) == STEP_NONE && w.strikes == 1 && w.x == 0.0f && w.stillMs == 100.0f);
	CHECK(Step(w, -3.0f, -4.0f, 100.0f, false, wl) == STEP_NONE && w.strikes == 0 && w.x == -3.0f && w.y == -4.0f && w.stillMs == 0.0f);
	CHECK(StandStill(w, false, wl, ms) == STEP_REJOIN && ms == 8000);
	// Held up at a light it draws no strike; the time on the way runs on, and that ends it.
	StartWatch(w, 0.0f, 0.0f);
	CHECK(StandStill(w, true, wl, ms) == STEP_NONE && w.strikes == 0 && w.stillMs == 0.0f && w.totalMs == 60000.0f);
	CHECK(StandStill(w, true, wl, ms) == STEP_GIVE_UP && ms == 30100);
	// So does driving round in circles: 90 s and no more.
	StartWatch(w, 0.0f, 0.0f);
	for (int32 i = 1; i <= 900; i++)
		CHECK(Step(w, (i & 1) ? 6.0f : 0.0f, 0.0f, 100.0f, false, wl) == STEP_NONE);
	CHECK(Step(w, 6.0f, 0.0f, 100.0f, false, wl) == STEP_GIVE_UP);

	// Cruising. What ships.
	CHECK(kLeashMinRadius == 80.0f && kLeashInner == 0.6f && kLeashStale == 0.5f && kLeashOfRange == 0.75f);
	CHECK(kLeashRetryMs == 3000.0f && kRoundDist == 25.0f);
	// The radius: as asked, 80 m at least; round the player three quarters of the range at
	// most, where there is a range. A point's leash has nothing to do with the range.
	CHECK(LeashRadius(150.0f, 300.0f, true) == 150.0f && LeashRadius(225.0f, 300.0f, true) == 225.0f);
	CHECK(LeashRadius(226.0f, 300.0f, true) == 225.0f && LeashRadius(1000.0f, 300.0f, true) == 225.0f);
	CHECK(LeashRadius(1000.0f, 0.0f, true) == 1000.0f && LeashRadius(1000.0f, 300.0f, false) == 1000.0f);
	CHECK(LeashRadius(79.0f, 300.0f, true) == 80.0f && LeashRadius(0.0f, 0.0f, false) == 80.0f && LeashRadius(80.0f, 300.0f, false) == 80.0f);
	CHECK(LeashRadius(200.0f, 100.0f, true) == 80.0f);   // three quarters of that range are less than the least
	// A unit is sent back to a place from where it cruises on: no farther from the centre than
	// that, on any level, the nearest whether it is seen or not. Otherwise as any place.
	CHECK(LeashReach(100.0f) == 100.0f * kLeashInner && LeashReach(200.0f) > 119.99f && LeashReach(200.0f) < 120.01f && LeashReach(0.0f) == 0.0f);
	{
		const Dispatch::Limits usual = Dispatch::DefaultLimits(), back = Dispatch::ReturnLimits(LeashReach(200.0f));
		CHECK(back.nearDist == LeashReach(200.0f) && back.maxDist == back.nearDist && back.levelBase > 1.0e5f && !back.preferUnseen && back.minDist == usual.minDist);
		CHECK(back.levelFrom == usual.levelFrom && back.levelSlope == usual.levelSlope && usual.preferUnseen && usual.levelBase == 10.0f);
		const Dispatch::Candidate spots[] = {
			{ 121.0f, 0.0f, true, false },    // out of reach
			{ 119.0f, 60.0f, true, true },    // a bridge overhead, in view
			{ 90.0f, -40.0f, false, false },  // no room
			{ 100.0f, 0.0f, true, false },    // nearer, out of view
			{ 5.0f, 0.0f, true, false },      // on top of the centre
		};
		Dispatch::Report returnReport;
		CHECK(Dispatch::Pick(spots, 5, back, &returnReport) == 3 && returnReport.tooFar == 1 && returnReport.otherLevel == 0 && returnReport.blocked == 1 && returnReport.tooClose == 1 && returnReport.usable == 2);
		CHECK(Dispatch::Pick(spots, 2, back, &returnReport) == 1 && returnReport.usable == 1);
		CHECK(Dispatch::Pick(spots, 5, usual, &returnReport) == -1 && returnReport.tooFar == 4);
	}
	// Cruising it is sent back beyond the radius, unless it was a moment ago.
	CHECK(LeashStep(false, 100.0f, 100.0f, false, 0.0f, 0.0f) == LEASH_KEEP && LeashStep(false, 100.5f, 100.0f, false, 0.0f, 0.0f) == LEASH_SEND_BACK);
	CHECK(LeashStep(false, 500.0f, 100.0f, false, 0.0f, 1.0f) == LEASH_KEEP && LeashStep(false, 500.0f, 100.0f, false, 0.0f, -1.0f) == LEASH_SEND_BACK);
	CHECK(LeashStep(false, 0.0f, 100.0f, false, 0.0f, 0.0f) == LEASH_KEEP && LeashStep(false, 0.0f, 100.0f, true, 900.0f, 0.0f) == LEASH_KEEP);
	CHECK(LeashStep(false, 500.0f, 100.0f, true, 900.0f, 0.0f) == LEASH_SEND_BACK);   // cruising, nothing has arrived and no centre has moved
	// On its way back it cruises on well inside, whatever else holds.
	CHECK(LeashStep(true, 61.0f, 100.0f, false, 0.0f, 0.0f) == LEASH_KEEP && LeashStep(true, 59.0f, 100.0f, false, 0.0f, 0.0f) == LEASH_CRUISE_ON);
	CHECK(LeashStep(true, 59.0f, 100.0f, true, 900.0f, 5000.0f) == LEASH_CRUISE_ON && LeashStep(true, 99.0f, 100.0f, false, 0.0f, 5000.0f) == LEASH_KEEP);
CHECK(LeashStep(true, LeashReach(100.0f), 100.0f, false, 0.0f, 0.0f) == LEASH_CRUISE_ON);   // at the reach itself
	// Where the drive back ended: inside the leash it cruises on, outside it is sent again at once.
	CHECK(LeashStep(true, 100.0f, 100.0f, true, 0.0f, 0.0f) == LEASH_CRUISE_ON && LeashStep(true, 100.5f, 100.0f, true, 0.0f, 0.0f) == LEASH_SEND_BACK);
	CHECK(LeashStep(true, 500.0f, 100.0f, true, 0.0f, 2000.0f) == LEASH_SEND_BACK && LeashStep(true, 500.0f, 100.0f, false, 0.0f, 0.0f) == LEASH_KEEP);
	// The centre has gone on by more than half the radius: sent anew, not more often than every 3 s.
	CHECK(LeashStep(true, 150.0f, 100.0f, false, 50.0f, 0.0f) == LEASH_KEEP && LeashStep(true, 150.0f, 100.0f, false, 50.5f, 0.0f) == LEASH_SEND_BACK);
	CHECK(LeashStep(true, 150.0f, 100.0f, false, 500.0f, 1.0f) == LEASH_KEEP && LeashStep(true, 70.0f, 80.0f, false, 40.5f, 0.0f) == LEASH_SEND_BACK);
	// No place to be sent to: it keeps doing what it does, and cruises once a drive back is over.
	CHECK(LeashRefused(false, false) == LEASH_KEEP && LeashRefused(false, true) == LEASH_KEEP);
	CHECK(LeashRefused(true, false) == LEASH_KEEP && LeashRefused(true, true) == LEASH_CRUISE_ON);
	// Straight out and straight back at 12 m/s for ten minutes round a centre that stands
	// still, with a place 40 m from it; in the second half there is no place to be had. Sent
	// back only beyond the radius, cruising on only well inside, never farther out than a
	// frame's way beyond the radius while there is a place, and asked every 3 s while there is none.
	{
		float d = 0.0f, wait = 0.0f, farthest = 0.0f;
		bool returning = false;
		int32 sent = 0, ons = 0, refused = 0;
		for (int32 i = 0; i < 6000; i++) {
			const bool place = i < 3000;
			d += returning ? -1.2f : 1.2f;
			if (wait > 0.0f)
				wait -= 100.0f;
			const bool arrived = returning && d <= 40.0f;
			eLeash leash = LeashStep(returning, d, 100.0f, arrived, 0.0f, wait);
			if (leash == LEASH_SEND_BACK) {
				CHECK(!returning && d > 100.0f && wait <= 0.0f);
				wait = kLeashRetryMs;
				if (place) {
					returning = true;
					sent++;
				} else {
					refused++;
					leash = LeashRefused(returning, arrived);
					CHECK(leash == LEASH_KEEP);
				}
			}
			if (leash == LEASH_CRUISE_ON) {
				CHECK(returning && d <= 60.01f && d > 58.0f);
				returning = false;
				ons++;
			}
			if (place && d > farthest)
				farthest = d;
		}
		CHECK(sent >= 40 && (sent == ons || sent == ons + 1) && farthest > 100.0f && farthest < 101.3f);
		CHECK(refused >= 95 && refused <= 100 && !returning && d > 3000.0f);
	}
	// On its way back and not getting on: inside its leash that will do.
	CHECK(ReturnWillDo(0.0f, 100.0f) && ReturnWillDo(100.0f, 100.0f) && !ReturnWillDo(100.5f, 100.0f));
	// Cruising in circles goes on for as long as it likes; standing still ends it as it ends a drive.
	const WatchLimits cruise = CruiseWatch(wl);
	CHECK(cruise.windowMs == wl.windowMs && cruise.gain == wl.gain && cruise.totalMs > 1.0e30f);
	CHECK(cruise.strikes == 4 && kCruiseStrikes == 4 && wl.strikes == 3 && kBackUpMs == 1500.0f);
	StartWatch(w, 0.0f, 0.0f);
	for (int32 i = 1; i <= 36000; i++)
		CHECK(Step(w, (i & 1) ? 6.0f : 0.0f, 0.0f, 100.0f, false, cruise) == STEP_NONE);
	CHECK(StandStill(w, false, cruise, ms) == STEP_REJOIN && ms == 8000 && w.strikes == 1);
	CHECK(StandStill(w, false, cruise, ms) == STEP_RELOCATE && w.strikes == 2 && StandStill(w, false, cruise, ms) == STEP_REJOIN && w.strikes == 3);
	CHECK(StandStill(w, false, cruise, ms) == STEP_GIVE_UP && ms == 8000);
	StartWatch(w, 0.0f, 0.0f);
	CHECK(StandStill(w, true, cruise, ms) == STEP_NONE && StandStill(w, true, cruise, ms) == STEP_NONE && w.strikes == 0);
	// To and fro on the spot is getting on for that watch and not for the other: 30 m within
	// a minute, a first strike and then the end. Round a block it goes on for ever.
	const WatchLimits roam = RoamWatch(wl);
	CHECK(roam.windowMs == 60000.0f && roam.gain == 30.0f && roam.strikes == 2 && roam.totalMs > 1.0e30f);
	StartWatch(w, 0.0f, 0.0f);
	{
		int32 first = 0, last = 0;
		for (int32 i = 1; i <= 1200 && last == 0; i++) {
			const eStep step = Step(w, (i & 1) ? 6.0f : 0.0f, 0.0f, 100.0f, false, roam);
			if (step == STEP_REJOIN && first == 0)
				first = i;
			else if (step == STEP_GIVE_UP)
				last = i;
			else
				CHECK(step == STEP_NONE);
		}
		CHECK(first == 600 && last == 1200);
	}
	StartWatch(w, 0.0f, 0.0f);
	for (int32 i = 1; i <= 36000; i++) {
		const int32 leg = (i / 40) & 3;   // a block of 48 m a side, 4 s a side
		const float along = (float)(i % 40) * 1.2f;
		const float x = leg == 0 ? along : leg == 1 ? 48.0f : leg == 2 ? 48.0f - along : 0.0f;
		const float y = leg == 0 ? 0.0f : leg == 1 ? along : leg == 2 ? 48.0f : 48.0f - along;
		CHECK(Step(w, x, y, 100.0f, false, roam) == STEP_NONE);
	}
	StartWatch(w, 0.0f, 0.0f);
	CHECK(Step(w, 29.9f, 0.0f, 59900.0f, false, roam) == STEP_NONE && Step(w, 30.0f, 0.0f, 100.0f, false, roam) == STEP_NONE && w.x == 30.0f && w.stillMs == 0.0f);
	CHECK(Step(w, 30.0f, 0.0f, 600000.0f, true, roam) == STEP_NONE && w.strikes == 0);   // at a light
	// What the two watches come to. The end if either says so. Standing still: round the
	// traffic at the first window, backing up at the second, put elsewhere from the third.
	// Going to and fro: round the traffic.
	CHECK(CruiseStep(STEP_NONE, 0, STEP_NONE) == CRUISE_NONE && CruiseStep(STEP_NONE, 3, STEP_NONE) == CRUISE_NONE);
	CHECK(CruiseStep(STEP_REJOIN, 1, STEP_NONE) == CRUISE_GO_ROUND && CruiseStep(STEP_RELOCATE, 2, STEP_NONE) == CRUISE_BACK_UP);
	CHECK(CruiseStep(STEP_REJOIN, 3, STEP_NONE) == CRUISE_MOVE && CruiseStep(STEP_REJOIN, 5, STEP_NONE) == CRUISE_MOVE);
	CHECK(CruiseStep(STEP_REJOIN, 0, STEP_NONE) == CRUISE_GO_ROUND && CruiseStep(STEP_REJOIN, 2, STEP_NONE) == CRUISE_BACK_UP);
	CHECK(CruiseStep(STEP_REJOIN, 1, STEP_REJOIN) == CRUISE_GO_ROUND && CruiseStep(STEP_REJOIN, 3, STEP_REJOIN) == CRUISE_MOVE);
	CHECK(CruiseStep(STEP_NONE, 0, STEP_REJOIN) == CRUISE_GO_ROUND && CruiseStep(STEP_NONE, 3, STEP_REJOIN) == CRUISE_GO_ROUND);
	CHECK(CruiseStep(STEP_GIVE_UP, 4, STEP_NONE) == CRUISE_GIVE_UP && CruiseStep(STEP_NONE, 0, STEP_GIVE_UP) == CRUISE_GIVE_UP);
	CHECK(CruiseStep(STEP_REJOIN, 1, STEP_GIVE_UP) == CRUISE_GIVE_UP && CruiseStep(STEP_GIVE_UP, 4, STEP_REJOIN) == CRUISE_GIVE_UP);
	// Where it would be seen to jump, or there is nowhere to put it, it backs up again.
	CHECK(CruiseIfWatched(CRUISE_MOVE, true) == CRUISE_BACK_UP && CruiseIfWatched(CRUISE_MOVE, false) == CRUISE_MOVE);
	for (int32 i = CRUISE_NONE; i <= CRUISE_GIVE_UP; i++)
		if (i != CRUISE_MOVE)
			CHECK(CruiseIfWatched((eCruiseStep)i, true) == i && CruiseIfWatched((eCruiseStep)i, false) == i);
	// Standing behind something that does not move, in a hurry and lawful: round it after one
	// window, backing up after two, put elsewhere after three, the end after four. The watch
	// for getting somewhere says its first after a minute, when the other speaks anyway.
	for (int32 lawfulRun = 0; lawfulRun < 2; lawfulRun++) {
		const WatchLimits limits = lawfulRun ? lawful.watch : fast.watch;
		const int32 window = lawfulRun ? 200 : 80;
		Watch spot, wide;
		StartWatch(spot, 0.0f, 0.0f);
		StartWatch(wide, 0.0f, 0.0f);
		int32 around = 0, back = 0, moved = 0, over = 0, said = 0;
		for (int32 i = 1; i <= 1000 && over == 0; i++) {
			const eStep stood = Step(spot, 0.5f, 0.0f, 100.0f, false, CruiseWatch(limits));
			const eCruiseStep step = CruiseStep(stood, spot.strikes, Step(wide, 0.5f, 0.0f, 100.0f, false, RoamWatch(limits)));
			said += step != CRUISE_NONE;
			if (step == CRUISE_GO_ROUND)
				around = i;
			else if (step == CRUISE_BACK_UP)
				back = i;
			else if (step == CRUISE_MOVE)
				moved = i;
			else if (step == CRUISE_GIVE_UP)
				over = i;
		}
		CHECK(around == window && back == 2 * window && moved == 3 * window && over == 4 * window && said == 4);
	}
	CHECK(!RoundIsOver(0.0f) && !RoundIsOver(24.9f) && RoundIsOver(25.0f) && RoundIsOver(400.0f));

	// What ends a unit: the first that holds.
	Health h = { false, false, false, false };
	CHECK(WhyOver(h) == END_NONE);
	h.outOfRange = true;
	CHECK(WhyOver(h) == END_OUT_OF_RANGE);
	h.driverLost = true;
	CHECK(WhyOver(h) == END_CREW_LOST);
	h.wrecked = true;
	CHECK(WhyOver(h) == END_DESTROYED);
	const Health gone = { true, false, false, false };
	CHECK(WhyOver(gone) == END_DESTROYED);
}

static bool Near(float a, float b)
{
	const float d = a - b;
	return d < 0.0001f && d > -0.0001f;
}

static void CheckSellerRules()
{
	using namespace Seller;

	// What ships.
	const Numbers n = DefaultNumbers();
	CHECK(n.callCost == 100 && n.waitMs == 120000.0f && n.afterPurchaseMs == 15000.0f);
	CHECK(n.cooldownMs == 180000.0f && n.angryCooldownMs == 300000.0f && n.leaveDist == 80.0f);
	CHECK(n.parkedDamage == 250.0f && n.roadHealth == 500.0f && n.maxWanted == 1 && n.armourCost == 200);

	// May he be called: the first reason that holds, in this order.
	const Caller fine = { false, 0.0f, false, false, 1, 100 };
	CHECK(MayCall(fine, n, false) == CALL_OK);
	Caller c = fine;
	c.money = 99;
	CHECK(MayCall(c, n, false) == CALL_NO_MONEY);
	c.wanted = 2;
	CHECK(MayCall(c, n, false) == CALL_WANTED);
	c.onMission = true;
	CHECK(MayCall(c, n, false) == CALL_MISSION);
	c.cooldownMs = 1.0f;
	CHECK(MayCall(c, n, false) == CALL_COOLDOWN);
	c.angry = true;
	CHECK(MayCall(c, n, false) == CALL_ANGRY);
	// The debug menu's call minds none of that, only a truck that is there already.
	CHECK(MayCall(c, n, true) == CALL_OK);
	c.active = true;
	CHECK(MayCall(c, n, false) == CALL_ACTIVE && MayCall(c, n, true) == CALL_ACTIVE);
	// Each reason alone; an angry dealer whose wait is over comes again.
	c = fine; c.wanted = 2;
	CHECK(MayCall(c, n, false) == CALL_WANTED);
	c = fine; c.onMission = true;
	CHECK(MayCall(c, n, false) == CALL_MISSION);
	c = fine; c.angry = true;
	CHECK(MayCall(c, n, false) == CALL_OK);
	c = fine; c.active = true;
	CHECK(MayCall(c, n, false) == CALL_ACTIVE);

	// The fare is due when the player is there to meet the truck: 80 m is, a step more is not.
	CHECK(MetOnArrival(0.0f, n) && MetOnArrival(80.0f, n) && !MetOnArrival(80.1f, n));
	// Who was not met and did not arrive costs no wait; that is the same thing to CooldownAfter.

	// The tiers: what the save holds, tier 1 with the phone as well, everything in free roam.
	CHECK(OpenTiers(0, false, false) == 0 && OpenTiers(0, true, false) == 1 && OpenTiers(0, false, true) == 15);
	CHECK(OpenTiers(6, false, false) == 6 && OpenTiers(6, true, false) == 7 && OpenTiers(0xF8, false, false) == 8);
	CHECK(OpenTiers(8, true, true) == 15);
	CHECK(NextTier(0) == 1 && NextTier(1) == 2 && NextTier(5) == 2 && NextTier(7) == 4 && NextTier(15) == 0);

	// What is on offer: the installed weapons of the open tiers, in the order of the list.
	const Item list[] = { { 1, true }, { 2, true }, { 1, false }, { 4, true }, { 3, true }, { 1, true }, { 0, true }, { 5, true } };
	int32 offer[8];
	CHECK(Offer(list, 8, 1, offer, 8) == 2 && offer[0] == 0 && offer[1] == 5);
	CHECK(Offer(list, 8, 3, offer, 8) == 3 && offer[0] == 0 && offer[1] == 1 && offer[2] == 5);
	CHECK(Offer(list, 8, 15, offer, 8) == 5 && offer[2] == 3 && offer[3] == 4 && offer[4] == 5);
	CHECK(Offer(list, 8, 8, offer, 8) == 1 && offer[0] == 3);
	CHECK(Offer(list, 8, 0, offer, 8) == 0 && Offer(list, 0, 15, offer, 8) == 0);
	CHECK(Offer(list, 8, 15, offer, 2) == 2 && offer[1] == 1);   // no more than there is room for
	CHECK(Offer(list, 8, 0xFF, offer, 8) == 5);                  // a tier the list cannot have opens nothing

	// The cursor goes round.
	CHECK(Move(0, 1, 3) == 1 && Move(2, 1, 3) == 0 && Move(0, -1, 3) == 2 && Move(1, -1, 3) == 0);
	CHECK(Move(0, 1, 1) == 0 && Move(0, -1, 1) == 0 && Move(5, 1, 0) == 0 && Move(0, 0, 3) == 0);

	// Buying.
	CHECK(MayBuy(250, 250, 3, true, 99998, 99999) == BUY_OK && MayBuy(249, 250, 3, false, 0, 99999) == BUY_NO_MONEY);
	CHECK(MayBuy(1000, 250, 0, false, 0, 99999) == BUY_NOTHING && MayBuy(1000, 0, 3, true, 99999, 99999) == BUY_NOTHING);
	CHECK(MayBuy(1000, 250, 3, true, 99999, 99999) == BUY_FULL && MayBuy(0, 250, 3, true, 101, 100) == BUY_FULL);
	CHECK(MayBuy(1000, 250, 3, false, 99999, 99999) == BUY_OK); // changing weapon in the same slot
	// Body armour: sold while the player can wear more, for the same money rules. Full armour
	// is said before short money, and an empty list before either.
	CHECK(MayBuyArmour(200, 200, 3, 0.0f, 100.0f) == BUY_OK && MayBuyArmour(199, 200, 3, 0.0f, 100.0f) == BUY_NO_MONEY);
	CHECK(MayBuyArmour(200, 200, 3, 99.5f, 100.0f) == BUY_OK && MayBuyArmour(200, 200, 3, 100.0f, 100.0f) == BUY_FULL);
	CHECK(MayBuyArmour(0, 200, 3, 100.0f, 100.0f) == BUY_FULL && MayBuyArmour(0, 200, 3, 150.0f, 100.0f) == BUY_FULL);
	CHECK(MayBuyArmour(200, 200, 3, 100.0f, 200.0f) == BUY_OK);   // a player who can wear 200
	CHECK(MayBuyArmour(1000, 200, 0, 0.0f, 100.0f) == BUY_NOTHING && MayBuyArmour(1000, 0, 3, 0.0f, 100.0f) == BUY_NOTHING);
	CHECK(MayBuyArmour(1000, 200, 0, 100.0f, 100.0f) == BUY_NOTHING && MayBuyArmour(1000, 0, 3, 100.0f, 100.0f) == BUY_NOTHING);

	// When he drives off. A truck that stands and is left alone stays.
	const Truck quiet = { true, false, false, 1000.0f, 1000.0f, 10.0f, false, 0, 1000.0f };
	CHECK(WhyLeave(quiet, n) == STAY);
	Truck t = quiet;
	t.leftMs = 0.0f;
	CHECK(WhyLeave(t, n) == LEAVE_TIMEOUT);
	t.playerDist = 80.1f;
	CHECK(WhyLeave(t, n) == LEAVE_FAR);
	t.wanted = 2;
	CHECK(WhyLeave(t, n) == LEAVE_WANTED);
	t.onMission = true;
	CHECK(WhyLeave(t, n) == LEAVE_MISSION);
	t.health = 749.0f;
	CHECK(WhyLeave(t, n) == LEAVE_DAMAGED);
	t.hitByWeapon = true;
	CHECK(WhyLeave(t, n) == LEAVE_ATTACKED);
	// The edges: 80 m and one star are fine, a quarter of the health is the limit.
	t = quiet; t.playerDist = 80.0f; t.wanted = 1; t.health = 750.0f;
	CHECK(WhyLeave(t, n) == STAY);
	t.health = 749.9f;
	CHECK(WhyLeave(t, n) == LEAVE_DAMAGED);
	// The damage counts from when he parked, not from a new truck's health.
	t = quiet; t.healthParked = 600.0f; t.health = 400.0f;
	CHECK(WhyLeave(t, n) == STAY);
	t.health = 349.0f;
	CHECK(WhyLeave(t, n) == LEAVE_DAMAGED);
	// While the player looks at the goods neither the clock nor the distance sends him away.
	t = quiet; t.shopOpen = true; t.leftMs = -5.0f; t.playerDist = 500.0f;
	CHECK(WhyLeave(t, n) == STAY);
	t.hitByWeapon = true;
	CHECK(WhyLeave(t, n) == LEAVE_ATTACKED);
	// On the way: no clock and no distance, half the health is the limit, and what parked damage is does not matter.
	t = quiet; t.parked = false; t.leftMs = 0.0f; t.playerDist = 200.0f; t.health = 500.0f; t.healthParked = 0.0f;
	CHECK(WhyLeave(t, n) == STAY);
	t.health = 499.0f;
	CHECK(WhyLeave(t, n) == LEAVE_DAMAGED);
	t.health = 900.0f; t.wanted = 2;
	CHECK(WhyLeave(t, n) == LEAVE_WANTED);
	t.wanted = 0; t.onMission = true;
	CHECK(WhyLeave(t, n) == LEAVE_MISSION);
	CHECK(Hurries(LEAVE_ATTACKED) && !Hurries(LEAVE_DAMAGED) && !Hurries(LEAVE_TIMEOUT) && !Hurries(LEAVE_FAR) &&
	      !Hurries(LEAVE_MISSION) && !Hurries(LEAVE_WANTED) && !Hurries(STAY));

	// His time: it runs while the shop is shut, and after a purchase or browse he waits 15 s.
	CHECK(Tick(1000.0f, 20.0f, false) == 980.0f && Tick(1000.0f, 20.0f, true) == 1000.0f);
	CHECK(AfterPurchase(5000.0f, n) == 15000.0f && AfterPurchase(90000.0f, n) == 15000.0f && AfterPurchase(-1.0f, n) == 15000.0f);

	// How long he stays away.
	bool angry = true;
	CHECK(CooldownAfter(true, false, false, n, angry) == 180000.0f && !angry);
	CHECK(CooldownAfter(false, false, false, n, angry) == 0.0f && !angry);
	CHECK(CooldownAfter(true, true, false, n, angry) == 300000.0f && angry);
	CHECK(CooldownAfter(false, true, false, n, angry) == 300000.0f && angry);
	CHECK(CooldownAfter(true, false, true, n, angry) == 300000.0f && angry);
	CHECK(CooldownAfter(false, false, true, n, angry) == 300000.0f && angry);

	// The back of the truck. The Ford E-150 of this fork: hinges at (-0.77, -2.31, 0.20) and (0.77, -2.19, 0.20).
	const LayoutNumbers ln = DefaultLayoutNumbers();
	const Point hl = { -0.77f, -2.31f, 0.20f }, hr = { 0.77f, -2.19f, 0.20f };
	Layout l = LayoutOf(true, hl, hr, -2.6f, 0.5f, ln, ln.cameraBack);
	CHECK(Near(l.ring.x, 0.0f) && Near(l.ring.y, -2.31f - ln.ringBack) && Near(l.ring.z, 0.20f));
	CHECK(Near(l.goods.x, 0.0f) && Near(l.goods.y, -2.31f + ln.goodsIn) && Near(l.goods.z, 0.20f - ln.goodsDown));
	CHECK(Near(l.camera.x, 0.0f) && Near(l.camera.y, -2.31f - ln.cameraBack) && Near(l.camera.z, 0.20f + ln.cameraUp));
	// The camera is behind the ring's near edge and looks forward and a little down at the goods.
	CHECK(l.camera.y < l.goods.y && l.camera.z > l.goods.z && l.ring.y < l.goods.y);
	// Nearer where something stands behind the truck.
	l = LayoutOf(true, hl, hr, -2.6f, 0.5f, ln, 0.5f);
	CHECK(Near(l.camera.y, -2.81f) && Near(l.goods.y, -2.31f + ln.goodsIn));
	// Hinges that are not on the middle line: the sill is between them.
	const Point ol = { -0.5f, -2.0f, 0.1f }, orr = { 0.9f, -2.2f, 0.3f };
	l = LayoutOf(true, ol, orr, -2.4f, 0.5f, ln, ln.cameraBack);
	CHECK(Near(l.goods.x, 0.2f) && Near(l.goods.y, -2.2f + ln.goodsIn) && Near(l.goods.z, 0.2f - ln.goodsDown));
	// A car's rear doors hinge amidships, and a body may have none: the rear edge of the body then.
	const Point cl = { -0.9f, -0.1f, 0.0f }, cr = { 0.9f, -0.1f, 0.0f };
	l = LayoutOf(true, cl, cr, -2.4f, 0.5f, ln, ln.cameraBack);
	CHECK(Near(l.goods.x, 0.0f) && Near(l.goods.y, -2.4f + ln.goodsIn) && Near(l.goods.z, 0.5f - ln.goodsDown));
	l = LayoutOf(false, hl, hr, -2.6f, 0.5f, ln, ln.cameraBack);
	CHECK(Near(l.ring.y, -2.6f - ln.ringBack) && Near(l.camera.z, 0.5f + ln.cameraUp));
	// One hinge at the back is not two.
	l = LayoutOf(true, hl, cr, -2.6f, 0.5f, ln, ln.cameraBack);
	CHECK(Near(l.goods.y, -2.6f + ln.goodsIn));
}

// A save of the owned cars, handed out piece by piece as the game's reader hands it out.
struct OwnedBytes
{
	const uint8 *data;
	uint32 size, at;
};

static bool FetchOwned(void *from, uint8 *to, uint32 count)
{
	OwnedBytes *bytes = static_cast<OwnedBytes *>(from);
	if (bytes->size - bytes->at < count)
		return false;
	memcpy(to, bytes->data + bytes->at, count);
	bytes->at += count;
	return true;
}

static bool ReadOwned(const uint8 *data, uint32 size, Owned::Fleet &fleet)
{
	OwnedBytes bytes = { data, size, 0 };
	return Owned::Read(FetchOwned, &bytes, fleet);
}

static bool IsCar(const Owned::Car &car, const char *model, int colour, int flags)
{
	return std::string(car.model) == model && car.colour == colour && car.flags == flags;
}

static void CheckOwnedCars()
{
	using namespace Owned;

	// A name: lower case, letters, digits, _ and -, 1 to 23 of them, zeros behind.
	char name[NAME_BYTES];
	memset(name, 'x', sizeof(name));
	CHECK(SetName(name, "Admiral") && std::string(name, NAME_BYTES) == std::string("admiral") + std::string(NAME_BYTES - 7, '\0'));
	CHECK(SetName(name, "rx7_fd") && std::string(name) == "rx7_fd" && SetName(name, "F-150") && std::string(name) == "f-150");
	CHECK(SetName(name, "AZaz09_") && std::string(name) == "azaz09_");
	CHECK(SetName(name, "a") && SetName(name, "abcdefghijklmnopqrstuvw"));
	// Anything else is no name, and out is as it was.
	CHECK(!SetName(name, "abcdefghijklmnopqrstuvwx") && !SetName(name, "") && !SetName(name, nil) && !SetName(name, "two words") && !SetName(name, "caf\xC3\xA9"));
	// The characters next to the ranges.
	CHECK(!SetName(name, "a`") && !SetName(name, "a{") && !SetName(name, "a/") && !SetName(name, "a:") && !SetName(name, "a@") && !SetName(name, "a[") &&
	      !SetName(name, "a,") && !SetName(name, "a."));
	CHECK(std::string(name, NAME_BYTES) == std::string("abcdefghijklmnopqrstuvw") + '\0');

	// The cars: one of a model, in the order they came.
	Fleet fleet;
	Clear(fleet);
	CHECK(fleet.count == 0 && fleet.durability == DURABILITY_BUILT && fleet.fittings == 0);
	CHECK(Find(fleet, "admiral") == -1 && !Remove(fleet, 0) && !SetColour(fleet, 0, 3));
	CHECK(Add(fleet, "admiral") == 0 && Add(fleet, "Sabre", 250) == 1 && Add(fleet, "pony", 0) == 2 && fleet.count == 3);
	CHECK(IsCar(fleet.cars[0], "admiral", 0, 0) && IsCar(fleet.cars[1], "sabre", 250, CAR_COLOURED));
	CHECK(IsCar(fleet.cars[2], "pony", 0, CAR_COLOURED));   // colour 0 is a colour
	CHECK(Find(fleet, "Admiral") == 0 && Find(fleet, "sabre") == 1 && Find(fleet, "PONY") == 2);
	CHECK(Find(fleet, "sab") == -1 && Find(fleet, "sabres") == -1 && Find(fleet, "no such") == -1 && Find(fleet, nil) == -1);
	// A second one of a model is not taken, whatever its colour.
	CHECK(Add(fleet, "admiral") == -1 && Add(fleet, "ADMIRAL", 7) == -1 && Add(fleet, "sabre", 250) == -1);
	CHECK(fleet.count == 3 && IsCar(fleet.cars[0], "admiral", 0, 0));
	CHECK(Add(fleet, "bad name") == -1 && Add(fleet, "") == -1 && Add(fleet, nil) == -1 && fleet.count == 3);
	// A colour is 0 to 255.
	CHECK(Add(fleet, "comet", 256) == 3 && IsCar(fleet.cars[3], "comet", 0, 0));
	CHECK(Add(fleet, "banshee", 255) == 4 && IsCar(fleet.cars[4], "banshee", 255, CAR_COLOURED));
	// A car's colour is changed, and given back to its model.
	CHECK(SetColour(fleet, 0, 12) && IsCar(fleet.cars[0], "admiral", 12, CAR_COLOURED));
	CHECK(SetColour(fleet, 0, 13) && IsCar(fleet.cars[0], "admiral", 13, CAR_COLOURED));
	CHECK(SetColour(fleet, 1, -1) && IsCar(fleet.cars[1], "sabre", 0, 0) && SetColour(fleet, 1, 255) && IsCar(fleet.cars[1], "sabre", 255, CAR_COLOURED));
	CHECK(SetColour(fleet, 1, 256) && IsCar(fleet.cars[1], "sabre", 0, 0) && SetColour(fleet, 1, 0) && IsCar(fleet.cars[1], "sabre", 0, CAR_COLOURED));
	CHECK(!SetColour(fleet, 5, 1) && !SetColour(fleet, -1, 1));
	// The flags this build does not know stay through a change of colour.
	fleet.cars[2].flags = 0x82 | CAR_COLOURED;
	CHECK(SetColour(fleet, 2, -1) && fleet.cars[2].flags == 0x82 && SetColour(fleet, 2, 9) && fleet.cars[2].flags == 0x83);
	fleet.cars[2].flags = CAR_COLOURED;
	// A car taken out: the others keep their order, and the model can be had again.
	CHECK(Remove(fleet, 1) && fleet.count == 4 && IsCar(fleet.cars[0], "admiral", 13, CAR_COLOURED) &&
	      IsCar(fleet.cars[1], "pony", 9, CAR_COLOURED) && IsCar(fleet.cars[2], "comet", 0, 0) && IsCar(fleet.cars[3], "banshee", 255, CAR_COLOURED));
	CHECK(Find(fleet, "sabre") == -1 && Add(fleet, "sabre") == 4 && !Remove(fleet, 5) && !Remove(fleet, -1));
	CHECK(Remove(fleet, 4) && Remove(fleet, 0) && fleet.count == 3 && IsCar(fleet.cars[0], "pony", 9, CAR_COLOURED) && IsCar(fleet.cars[2], "banshee", 255, CAR_COLOURED));
	// As many cars as there is room for, and no more.
	Clear(fleet);
	char model[NAME_BYTES] = "car_00";
	for (int i = 0; i < MAX_CARS; i++) {
		model[4] = char('0' + i / 10);
		model[5] = char('0' + i % 10);
		CHECK(Add(fleet, model, i) == i);
	}
	CHECK(Add(fleet, "one_more") == -1 && fleet.count == MAX_CARS && Find(fleet, "car_00") == 0 && Find(fleet, "car_31") == 31);

	// What is fitted to all of them: three steps of durability, and the tyres.
	CHECK(DURABILITY_STEPS == 3 && DurabilityPercent(DURABILITY_BUILT) == 100 && DurabilityPercent(DURABILITY_150) == 150 && DurabilityPercent(DURABILITY_300) == 300);
	CHECK(DurabilityPercent(-1) == 100 && DurabilityPercent(DURABILITY_STEPS) == 300 && DurabilityPercent(255) == 300);
	CHECK(SetDurability(fleet, DURABILITY_300) && fleet.durability == DURABILITY_300);
	CHECK(!SetDurability(fleet, DURABILITY_STEPS) && !SetDurability(fleet, -1) && fleet.durability == DURABILITY_300);
	CHECK(SetDurability(fleet, DURABILITY_BUILT) && fleet.durability == DURABILITY_BUILT && SetDurability(fleet, DURABILITY_150) && fleet.durability == DURABILITY_150);
	fleet.fittings = 0x80;
	SetFitting(fleet, FIT_TYRES, true);
	CHECK(fleet.fittings == 0x81);
	SetFitting(fleet, FIT_TYRES, true);
	CHECK(fleet.fittings == 0x81);
	SetFitting(fleet, FIT_TYRES, false);
	CHECK(fleet.fittings == 0x80);
	SetFitting(fleet, FIT_TYRES, false);
	CHECK(fleet.fittings == 0x80);
	SetFitting(fleet, FIT_TYRES, true);
	CHECK(fleet.count == MAX_CARS && IsCar(fleet.cars[31], "car_31", 31, CAR_COLOURED));   // they are not a car's

	// The save: every car there is room for fills it to the byte.
	CHECK(MAX_CARS == 32 && NAME_BYTES == 24 && HEAD_BYTES == 5 && CAR_BYTES == 28 && SAVE_BYTES == 901);
	uint8 raw[SAVE_BYTES + 64];
	memset(raw, 0xEE, sizeof(raw));
	CHECK(Write(fleet, raw, SAVE_BYTES - 1) == 0 && raw[0] == 0xEE && raw[SAVE_BYTES - 2] == 0xEE);   // nothing is written when there is no room
	CHECK(Write(fleet, raw, SAVE_BYTES) == SAVE_BYTES);
	CHECK(raw[0] == HEAD_BYTES && raw[1] == MAX_CARS && raw[2] == CAR_BYTES && raw[3] == DURABILITY_150 && raw[4] == 0x81);
	CHECK(raw[SAVE_BYTES - 4] == 31 && raw[SAVE_BYTES - 3] == CAR_COLOURED && raw[SAVE_BYTES - 2] == 0 && raw[SAVE_BYTES - 1] == 0 && raw[SAVE_BYTES] == 0xEE);
	Fleet back;
	Clear(back);
	CHECK(ReadOwned(raw, SAVE_BYTES, back) && back.count == MAX_CARS && back.durability == DURABILITY_150 && back.fittings == 0x81);
	CHECK(IsCar(back.cars[0], "car_00", 0, CAR_COLOURED) && IsCar(back.cars[31], "car_31", 31, CAR_COLOURED));
	// No car: the head alone, and what is fitted is in it.
	Clear(fleet);
	CHECK(fleet.count == 0 && fleet.durability == DURABILITY_BUILT && fleet.fittings == 0);
	SetDurability(fleet, DURABILITY_300);
	memset(raw, 0xEE, sizeof(raw));
	CHECK(Write(fleet, raw, 4) == 0 && Write(fleet, raw, 5) == 5);
	CHECK(raw[0] == 5 && raw[1] == 0 && raw[2] == CAR_BYTES && raw[3] == DURABILITY_300 && raw[4] == 0 && raw[5] == 0xEE);
	CHECK(ReadOwned(raw, 5, back) && back.count == 0 && back.durability == DURABILITY_300 && back.fittings == 0);
	// Byte for byte.
	Add(fleet, "admiral");
	Add(fleet, "sabre", 250);
	SetFitting(fleet, FIT_TYRES, true);
	const char admiral[NAME_BYTES] = "admiral", sabre[NAME_BYTES] = "sabre";
	memset(raw, 0xEE, sizeof(raw));
	CHECK(Write(fleet, raw, sizeof(raw)) == 61 && raw[0] == 5 && raw[1] == 2 && raw[2] == 28 && raw[3] == 2 && raw[4] == 1);
	CHECK(memcmp(raw + 5, admiral, NAME_BYTES) == 0 && raw[29] == 0 && raw[30] == 0 && raw[31] == 0 && raw[32] == 0);
	CHECK(memcmp(raw + 33, sabre, NAME_BYTES) == 0 && raw[57] == 250 && raw[58] == CAR_COLOURED && raw[59] == 0 && raw[60] == 0 && raw[61] == 0xEE);
	// A count that is none is not written.
	fleet.count = MAX_CARS + 1;
	CHECK(Write(fleet, raw, sizeof(raw)) == 0 && raw[1] == 2);
	fleet.count = -1;
	CHECK(Write(fleet, raw, sizeof(raw)) == 0 && raw[1] == 2);
	fleet.count = 2;

	// Read back; what is behind the last car is not looked at.
	Add(back, "stale");
	CHECK(ReadOwned(raw, 61, back) && back.count == 2 && back.durability == DURABILITY_300 && back.fittings == FIT_TYRES);
	CHECK(IsCar(back.cars[0], "admiral", 0, 0) && IsCar(back.cars[1], "sabre", 250, CAR_COLOURED));
	CHECK(ReadOwned(raw, sizeof(raw), back) && back.count == 2);
	// A save that ends early gives nothing, and what the player had stays.
	Clear(back);
	Add(back, "kept", 1);
	SetDurability(back, DURABILITY_150);
	CHECK(!ReadOwned(raw, 60, back) && !ReadOwned(raw, 33, back) && !ReadOwned(raw, 5, back) && !ReadOwned(raw, 4, back));
	CHECK(!ReadOwned(raw, 3, back) && !ReadOwned(raw, 2, back) && !ReadOwned(raw, 0, back));
	CHECK(back.count == 1 && IsCar(back.cars[0], "kept", 1, CAR_COLOURED) && back.durability == DURABILITY_150 && back.fittings == 0);
	// A head or cars shorter than this build's: not this save. With no car their length says nothing.
	const uint8 shortHead[4] = { 4, 0, CAR_BYTES, 2 };
	CHECK(!ReadOwned(shortHead, sizeof(shortHead), back) && back.durability == DURABILITY_150);
	const uint8 shortCar[5 + 27] = { 5, 1, 27, 2, 1, 'a' };
	CHECK(!ReadOwned(shortCar, sizeof(shortCar), back) && back.count == 1 && back.durability == DURABILITY_150);
	const uint8 none[5] = { 5, 0, 0, 2, 1 };
	CHECK(ReadOwned(none, sizeof(none), back) && back.count == 0 && back.durability == DURABILITY_300 && back.fittings == FIT_TYRES);

	// A later version: a longer head, longer cars, a step and bits this build does not know.
	// They are kept and written back; the step counts as the highest.
	uint8 later[9 + 2 * 40];
	memset(later, 0x77, sizeof(later));
	later[0] = 9; later[1] = 2; later[2] = 40; later[3] = 5; later[4] = 0x91;
	memset(later + 9, 0, NAME_BYTES);
	memcpy(later + 9, "Comet", 5);
	later[33] = 7; later[34] = 0x83;
	memset(later + 49, 0, NAME_BYTES);
	memcpy(later + 49, "pony", 4);
	later[73] = 1; later[74] = 0;
	CHECK(ReadOwned(later, sizeof(later), back) && back.count == 2 && back.durability == 5 && back.fittings == 0x91);
	CHECK(IsCar(back.cars[0], "comet", 7, 0x83) && IsCar(back.cars[1], "pony", 1, 0) && DurabilityPercent(back.durability) == 300);
	CHECK(!ReadOwned(later, sizeof(later) - 1, back));
	CHECK(Write(back, raw, sizeof(raw)) == 61 && raw[3] == 5 && raw[4] == 0x91 && raw[29] == 7 && raw[30] == 0x83 && raw[31] == 0 && raw[32] == 0);
	// The longest head and the longest car a save can have.
	uint8 longest[255 + 255];
	memset(longest, 0, sizeof(longest));
	longest[0] = 255; longest[1] = 1; longest[2] = 255; longest[3] = 1; longest[4] = 1;
	longest[254] = 0x55;
	longest[255] = 'z'; longest[255 + NAME_BYTES] = 4; longest[255 + NAME_BYTES + 1] = CAR_COLOURED; longest[255 + 254] = 0x55;
	CHECK(ReadOwned(longest, sizeof(longest), back) && back.count == 1 && IsCar(back.cars[0], "z", 4, CAR_COLOURED) && back.durability == 1 && back.fittings == 1);

	// A car whose name is none is left out, and so is a second one of a model; the others are kept.
	uint8 mixed[5 + 5 * CAR_BYTES] = { 5, 5, CAR_BYTES };
	memset(mixed + 5, 'a', NAME_BYTES + 1);                           // no closing zero, in the name or behind it
	memcpy(mixed + 5 + CAR_BYTES, "ok_1", 4);
	mixed[5 + CAR_BYTES + NAME_BYTES] = 9;
	mixed[5 + CAR_BYTES + NAME_BYTES + 1] = CAR_COLOURED;
	memcpy(mixed + 5 + 2 * CAR_BYTES, "bad name", 8);
	memcpy(mixed + 5 + 3 * CAR_BYTES, "OK_1", 4);
	mixed[5 + 3 * CAR_BYTES + NAME_BYTES] = 3;
	mixed[5 + 3 * CAR_BYTES + NAME_BYTES + 1] = CAR_COLOURED;
	CHECK(ReadOwned(mixed, sizeof(mixed), back) && back.count == 1 && IsCar(back.cars[0], "ok_1", 9, CAR_COLOURED));
	// More cars than there is room for: the first of them.
	uint8 many[5 + 40 * CAR_BYTES] = { 5, 40, CAR_BYTES };
	for (int i = 0; i < 40; i++) {
		many[5 + i * CAR_BYTES] = 'c';
		many[5 + i * CAR_BYTES + 1] = uint8('a' + i % 26);
		many[5 + i * CAR_BYTES + 2] = uint8('0' + i / 26);
	}
	CHECK(ReadOwned(many, sizeof(many), back) && back.count == MAX_CARS && IsCar(back.cars[0], "ca0", 0, 0) && IsCar(back.cars[MAX_CARS - 1], "cf1", 0, 0));
	CHECK(!ReadOwned(many, sizeof(many) - 1, back));
}

// The file the game ships: every entry loads, and no line of it draws a remark.
static void CheckRandomEvents()
{
	using namespace RandEvent;

	// What ships.
	const Numbers n = DefaultNumbers();
	CHECK(n.minGapMs == 480000.0f && n.maxGapMs == 900000.0f && n.retryMs == 10000.0f && n.maxWanted == 1);

	// Free roam: the clock runs and an offer may be made. A star is no hindrance, two are;
	// indoors and off the road no offer is made, but the clock runs and a standing offer stays.
	const World roam = { true, true, 0, false, false };
	World w = roam;
	CHECK(ClockRuns(w) && MayOffer(w, n) && !MustWithdraw(w));
	w.wanted = 1;
	CHECK(MayOffer(w, n));
	w.wanted = 2;
	CHECK(!MayOffer(w, n) && ClockRuns(w) && !MustWithdraw(w));
	w = roam;
	w.indoors = true;
	CHECK(!MayOffer(w, n) && ClockRuns(w) && !MustWithdraw(w));
	w = roam;
	w.offRoad = true;
	CHECK(!MayOffer(w, n) && ClockRuns(w) && !MustWithdraw(w));
	// Something else has the player, or he is not playing: the clock stands and an offer goes.
	World busy = roam;
	busy.slotFree = false;
	CHECK(!ClockRuns(busy) && !MayOffer(busy, n) && MustWithdraw(busy));
	World down = roam;
	down.playing = false;
	CHECK(!ClockRuns(down) && !MayOffer(down, n) && MustWithdraw(down));

	// The gap: 8 to 15 minutes, whatever the roll.
	CHECK(Gap(n, 0.0f) == 480000.0f && Gap(n, 1.0f) == 900000.0f && Gap(n, 0.5f) == 690000.0f);
	CHECK(Gap(n, -3.0f) == 480000.0f && Gap(n, 7.0f) == 900000.0f);

	// Which event: by weight, among those that want to be offered.
	const int32 weights[] = { 10, 30, 60 };
	const bool all[] = { true, true, true };
	CHECK(Pick(weights, all, 3, 0.0f) == 0 && Pick(weights, all, 3, 0.05f) == 0 && Pick(weights, all, 3, 0.15f) == 1);
	CHECK(Pick(weights, all, 3, 0.35f) == 1 && Pick(weights, all, 3, 0.45f) == 2 && Pick(weights, all, 3, 0.99f) == 2);
	CHECK(Pick(weights, all, 3, 1.0f) == 2 && Pick(weights, all, 3, 5.0f) == 2);
	const bool ends[] = { true, false, true };   // 10 and 60: seventy in all
	CHECK(Pick(weights, ends, 3, 0.1f) == 0 && Pick(weights, ends, 3, 0.2f) == 2 && Pick(weights, ends, 3, 1.0f) == 2);
	const bool middle[] = { false, true, false };
	CHECK(Pick(weights, middle, 3, 0.0f) == 1 && Pick(weights, middle, 3, 0.5f) == 1 && Pick(weights, middle, 3, 1.0f) == 1);
	const bool none[] = { false, false, false };
	CHECK(Pick(weights, none, 3, 0.5f) == -1 && Pick(weights, all, 0, 0.5f) == -1);
	const int32 unweighted[] = { 0, 0, 5 };
	CHECK(Pick(unweighted, all, 3, 0.0f) == 2 && Pick(unweighted, ends, 2, 0.5f) == -1);
	const int32 tail[] = { 5, 0 };   // an event without weight is never the one, whatever the roll
	CHECK(Pick(tail, all, 2, 0.0f) == 0 && Pick(tail, all, 2, 1.0f) == 0 && Pick(tail, all, 2, 3.0f) == 0);
	int32 hits[3] = {};
	for (int32 i = 0; i < 1000; i++)
		hits[Pick(weights, all, 3, (float)i / 1000.0f)]++;
	CHECK(hits[0] == 100 && hits[1] == 300 && hits[2] == 600);

	// The clock runs in free roam only, and an offer is due when it has run out.
	State s;
	Start(s, n, 0.0f);
	CHECK(s.waitMs == 480000.0f && s.offered == -1 && s.running == -1);
	for (int32 i = 0; i < 1000; i++)
		CHECK(Step(s, busy, 1000.0f, n, true) == DO_NOTHING && Step(s, down, 1000.0f, n, true) == DO_NOTHING);
	CHECK(s.waitMs == 480000.0f);
	for (int32 i = 0; i < 1000; i++)
		CHECK(Step(s, roam, 1000.0f, n, false) == DO_NOTHING);   // switched off
	CHECK(s.waitMs == 480000.0f);
	int32 steps = 0;
	while (Step(s, roam, 1000.0f, n, true) == DO_NOTHING)
		steps++;
	CHECK(steps == 479 && s.waitMs <= 0.0f);
	CHECK(Step(s, roam, 1000.0f, n, true) == DO_OFFER);   // and stays due until something comes of it
	// No event could make its offer: again in 10 s.
	NotOffered(s, n);
	CHECK(s.waitMs == 10000.0f && s.offered == -1);
	steps = 0;
	while (Step(s, roam, 1000.0f, n, true) == DO_NOTHING)
		steps++;
	CHECK(steps == 9);
	// Due with two stars, indoors or off the road: no offer, again in 10 s.
	w = roam;
	w.wanted = 2;
	CHECK(Step(s, w, 1000.0f, n, true) == DO_NOTHING && s.waitMs == 10000.0f);
	s.waitMs = 500.0f;
	w = roam;
	w.indoors = true;
	CHECK(Step(s, w, 1000.0f, n, true) == DO_NOTHING && s.waitMs == 10000.0f);
	s.waitMs = 500.0f;
	w = roam;
	w.offRoad = true;
	CHECK(Step(s, w, 1000.0f, n, true) == DO_NOTHING && s.waitMs == 10000.0f);
	s.waitMs = 500.0f;
	CHECK(Step(s, roam, 1000.0f, n, true) == DO_OFFER);

	// An offer stands: the event is asked every frame. Stars, a house or a boat do not take
	// it back; a mission, the player going down and the switch do. No time runs meanwhile.
	Offered(s, 2);
	CHECK(s.offered == 2);
	const float before = s.waitMs;
	CHECK(Step(s, roam, 1000.0f, n, true) == DO_ASK);
	w = roam;
	w.wanted = 4;
	w.indoors = true;
	w.offRoad = true;
	CHECK(Step(s, w, 1000.0f, n, true) == DO_ASK);
	CHECK(Step(s, busy, 1000.0f, n, true) == DO_WITHDRAW && Step(s, down, 1000.0f, n, true) == DO_WITHDRAW);
	CHECK(Step(s, roam, 1000.0f, n, false) == DO_WITHDRAW && s.waitMs == before && s.offered == 2);
	// Gone: the next after a whole gap.
	OfferOver(s, n, 1.0f);
	CHECK(s.offered == -1 && s.running == -1 && s.waitMs == 900000.0f);

	// Taken up and its task runs: no offer is made and no time runs until that task has ended.
	Offered(s, 1);
	TakenUp(s, true, n, 0.5f);
	CHECK(s.offered == -1 && s.running == 1 && s.waitMs == 900000.0f);
	CHECK(Step(s, roam, 1.0e9f, n, true) == DO_NOTHING && s.waitMs == 900000.0f);
	TaskEnded(s, false, n, 0.0f);   // some other task
	CHECK(s.running == 1 && s.waitMs == 900000.0f);
	TaskEnded(s, true, n, 0.0f);
	CHECK(s.running == -1 && s.waitMs == 480000.0f);
	TaskEnded(s, true, n, 1.0f);    // none of an event runs: nothing changes
	CHECK(s.running == -1 && s.waitMs == 480000.0f);
	// Taken up and its task did not start: as an offer that is gone.
	Offered(s, 0);
	TakenUp(s, false, n, 1.0f);
	CHECK(s.offered == -1 && s.running == -1 && s.waitMs == 900000.0f);
	// An offer that never got into the world: as one that was not made, again in 10 s.
	Offered(s, 0);
	OfferFailed(s, n);
	CHECK(s.offered == -1 && s.running == -1 && s.waitMs == 10000.0f);
	steps = 0;
	while (Step(s, roam, 1000.0f, n, true) == DO_NOTHING)
		steps++;
	CHECK(steps == 9);
}

static void CheckHotCar()
{
	using namespace HotCar;

	// What ships.
	const Numbers n = DefaultNumbers();
	CHECK(n.tierWeight[0] == 50 && n.tierWeight[1] == 35 && n.tierWeight[2] == 15);
	CHECK(n.offerMs == 120000.0f && n.offerRange == 400.0f && n.leash == 100.0f && n.wanted == 2);
	CHECK(n.dropMin == 800.0f && n.dropMax == 1500.0f && n.dropWiderMin == 500.0f && n.dropWiderMax == 2000.0f && n.maxDetour == 3.0f);
	CHECK(n.baseMs == 60000.0f && n.metresPerSec == 8.0f);
	CHECK(n.fullHealth == 1000.0f && n.lowHealth == 250.0f && n.leastShare == 0.2f && n.roundTo == 10);
	CHECK(n.awayMs == 30000.0f && n.awayDist == 50.0f && n.stopSpeed == 2.0f && n.exitMs == 5000.0f);
	CHECK(n.buyerNear == 100.0f && n.handoverMs == 15000.0f);
	// The car cruises where the map is loaded round the player, well inside the range that ends the offer.
	CHECK(n.leash >= Drive::kLeashMinRadius && n.leash <= 110.0f && n.leash < n.offerRange * Drive::kLeashOfRange);

	// The tier: by weight among the tiers that have a car; the car: any of its tier.
	const int32 full[NUM_TIERS] = { 3, 2, 1 };
	CHECK(PickTier(full, 0.0f, n) == 0 && PickTier(full, 0.25f, n) == 0 && PickTier(full, 0.6f, n) == 1);
	CHECK(PickTier(full, 0.9f, n) == 2 && PickTier(full, 1.0f, n) == 2);
	const int32 noLow[NUM_TIERS] = { 0, 2, 1 };   // 35 and 15: fifty in all
	CHECK(PickTier(noLow, 0.0f, n) == 1 && PickTier(noLow, 0.5f, n) == 1 && PickTier(noLow, 0.8f, n) == 2 && PickTier(noLow, 1.0f, n) == 2);
	const int32 onlyHigh[NUM_TIERS] = { 0, 0, 4 };
	CHECK(PickTier(onlyHigh, 0.0f, n) == 2 && PickTier(onlyHigh, 0.99f, n) == 2);
	const int32 empty[NUM_TIERS] = { 0, 0, 0 };
	CHECK(PickTier(empty, 0.5f, n) == -1);
	int32 tiers[NUM_TIERS] = {};
	for (int32 i = 0; i < 1000; i++)
		tiers[PickTier(full, (float)i / 1000.0f, n)]++;
	CHECK(tiers[0] == 500 && tiers[1] == 350 && tiers[2] == 150);
	CHECK(PickOf(5, 0.0f) == 0 && PickOf(5, 0.19f) == 0 && PickOf(5, 0.21f) == 1 && PickOf(5, 0.99f) == 4 && PickOf(5, 1.0f) == 4);
	CHECK(PickOf(5, -0.5f) == 0 && PickOf(5, 9.0f) == 4 && PickOf(1, 0.7f) == 0 && PickOf(0, 0.5f) == -1);

	// The offer: two minutes, and as far as 400 m; not taken back under the player's hands.
	CHECK(!OfferOver(1.0f, 100.0f, false, n) && OfferOver(0.0f, 100.0f, false, n) && OfferOver(-5.0f, 0.0f, false, n));
	CHECK(!OfferOver(60000.0f, 400.0f, false, n) && OfferOver(60000.0f, 400.5f, false, n));
	CHECK(!OfferOver(-5.0f, 100.0f, true, n) && !OfferOver(60000.0f, 900.0f, true, n));

	// Where to: the ring, the wider ring, and a way by road of no more than three times the line.
	CHECK(!InDropRing(799.0f, false, n) && InDropRing(800.0f, false, n) && InDropRing(1500.0f, false, n) && !InDropRing(1501.0f, false, n));
	CHECK(!InDropRing(499.0f, true, n) && InDropRing(500.0f, true, n) && InDropRing(2000.0f, true, n) && !InDropRing(2001.0f, true, n));
	CHECK(!RouteOk(0.0f, 1000.0f, n) && !RouteOk(-1.0f, 1000.0f, n) && RouteOk(1000.0f, 1000.0f, n));
	CHECK(RouteOk(3000.0f, 1000.0f, n) && !RouteOk(3001.0f, 1000.0f, n));
	// The time: a minute and the way at 8 m/s.
	CHECK(TimeLimitMs(0.0f, n) == 60000.0f && TimeLimitMs(800.0f, n) == 160000.0f && TimeLimitMs(1200.0f, n) == 210000.0f);

	// The pay: all of it at full health, a fifth at 250 and below, by the worst the car has
	// been; whole tens, never more than the value, never falling as the health rises.
	CHECK(Payout(20000, 1000.0f, n) == 20000 && Payout(20000, 1200.0f, n) == 20000);
	CHECK(Payout(20000, 250.0f, n) == 4000 && Payout(20000, 100.0f, n) == 4000 && Payout(20000, -50.0f, n) == 4000);
	CHECK(Payout(20000, 625.0f, n) == 12000 && Payout(20000, 812.5f, n) == 16000 && Payout(6000, 625.0f, n) == 3600);
	CHECK(Payout(12345, 250.0f, n) == 2470 && Payout(6005, 1000.0f, n) == 6005 && Payout(0, 1000.0f, n) == 0);
	CHECK(Payout(12310, 250.0f, n) == 2460 && Payout(12360, 250.0f, n) == 2470);   // to the nearest ten
	for (int32 value = 6000; value <= 25000; value += 950) {
		int32 last = 0;
		for (int32 h = 0; h <= 1000; h += 5) {
			const int32 pay = Payout(value, (float)h, n);
			CHECK(pay >= last && pay <= value && pay >= value / 5 - 5 && (pay % 10 == 0 || pay == value));
			last = pay;
		}
		CHECK(last == value);
	}

	// Out of the car for more than 30 s, or more than 50 m from it, the player has given it up.
	CHECK(!GivenUp(30000.0f, 10.0f, n) && GivenUp(30001.0f, 10.0f, n) && !GivenUp(0.0f, 50.0f, n) && GivenUp(0.0f, 50.5f, n));
	// In the ring, at the wheel and standing: delivered.
	CHECK(Delivered(true, true, 2.0f, n) && Delivered(true, true, 0.0f, n) && !Delivered(true, true, 2.1f, n));
	CHECK(!Delivered(false, true, 0.0f, n) && !Delivered(true, false, 0.0f, n));
	// Told to get out: 5 s, then he has his controls back.
	CHECK(ExitStep(true, 0.0f, n) == EXIT_DONE && ExitStep(true, 9000.0f, n) == EXIT_DONE);
	CHECK(ExitStep(false, 5000.0f, n) == EXIT_WAIT && ExitStep(false, 5001.0f, n) == EXIT_GIVE_BACK);
	// A missing pool entry alone is not a death. A kill survives removal of the body.
	CHECK(BuyerState(false, false, false, 0.0f) == BUYER_MISSING);
	CHECK(BuyerState(false, true, false, 100.0f) == BUYER_READY);
	CHECK(BuyerState(true, false, false, 0.0f) == BUYER_DEAD && BuyerState(true, true, false, 100.0f) == BUYER_DEAD);
	CHECK(BuyerState(false, true, true, 10.0f) == BUYER_DEAD && BuyerState(false, true, false, 0.0f) == BUYER_DEAD);
	// After payment a missing buyer can be replaced within the original deadline.
	CHECK(HandoverStep(BUYER_READY, true, 0.0f, n) == HANDOVER_DRIVE_OFF && HandoverStep(BUYER_READY, true, 99999.0f, n) == HANDOVER_DRIVE_OFF);
	CHECK(HandoverStep(BUYER_READY, false, 15000.0f, n) == HANDOVER_WAIT && HandoverStep(BUYER_READY, false, 15001.0f, n) == HANDOVER_LEAVE_LOCKED);
	CHECK(HandoverStep(BUYER_MISSING, false, 15000.0f, n) == HANDOVER_WAIT && HandoverStep(BUYER_MISSING, false, 15001.0f, n) == HANDOVER_LEAVE_LOCKED);
	CHECK(HandoverStep(BUYER_DEAD, false, 0.0f, n) == HANDOVER_LEAVE_LOCKED && HandoverStep(BUYER_DEAD, true, 0.0f, n) == HANDOVER_LEAVE_LOCKED);
}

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
	CheckAttackLoop();
	CheckCombatClock();
	CheckGameplayClocks();
	CheckDeliveryRules();
	CheckDriveRules();
	CheckSellerRules();
	CheckOwnedCars();
	CheckRandomEvents();
	CheckHotCar();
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
