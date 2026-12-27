#include "common.h"

#ifdef DEBUGMENU
#include "ActivitySlot.h"
#include "ForkText.h"
#include "Hud.h"
#include "Messages.h"
#include "TaskDemo.h"
#include "debugmenu.h"

// Runs for half a minute and passes. Everything else that can end a task ends this one too:
// being wasted or busted, a mission of the script, a cutscene, a rampage, the end of the session,
// and the two debug menu entries that cancel and fail it.

static const uint32 kDemoLengthMs = 30000;
static int32 s_demoSecondShown;

void
TaskDemo::Start(void)
{
	s_demoSecondShown = -1;
	CHud::SetHelpMessage(CForkText::Get("task.demo.start"), true);
}

void
TaskDemo::Update(void)
{
	const uint32 ran = CTaskMgr::RunningMs();
	if (ran >= kDemoLengthMs) {
		CTaskMgr::End(TASKEND_PASSED);
		return;
	}
	const int32 second = (int32)((kDemoLengthMs - ran + 999) / 1000);
	if (second != s_demoSecondShown) {
		s_demoSecondShown = second;
		CMessages::AddMessageJumpQWithNumber(CForkText::Get("task.demo.left"), 1100, 0, second, -1, -1, -1, -1, -1);
	}
}

void
TaskDemo::End(eTaskEnd why)
{
	if (wchar *text = CTaskMgr::EndText(why))
		CMessages::AddBigMessage(text, 2200, 4);
}

static void
StartDemo(void)
{
	const eActivityBusy why = CActivitySlot::WhyBusy();   // before the task takes the slot itself
	switch (CTaskMgr::Start(CTaskMgr::Find("demo"))) {
	case TASKSTART_OK:
		break;
	case TASKSTART_BUSY:
		CHud::SetHelpMessage(CActivitySlot::BusyText(why), true);
		break;
	default:
		CHud::SetHelpMessage(CForkText::Get("task.demo.refused"), true);
		break;
	}
}

static void
EndDemo(eTaskEnd why)
{
	if (CTaskMgr::Current() != nil && CTaskMgr::Current() == CTaskMgr::Find("demo"))
		CTaskMgr::End(why);
}

void
TaskDemo::RegisterDebugMenu(void)
{
	DebugMenuAddCmd("Debug", "Task demo: start", StartDemo);
	DebugMenuAddCmd("Debug", "Task demo: cancel", []() { EndDemo(TASKEND_CANCELLED); });
	DebugMenuAddCmd("Debug", "Task demo: fail", []() { EndDemo(TASKEND_FAILED); });
}
#endif
