#ifndef __GTA_TASKDEMO_H__
#define __GTA_TASKDEMO_H__

#include "TaskMgr.h"

// The "demo" row of g_aGameTasks: a task with nothing in it, started from the debug menu, to
// watch CTaskMgr and the activity slot at work in the game. Only in builds with the debug menu.
#ifdef DEBUGMENU
namespace TaskDemo {
void Start(void);
void Update(void);
void End(eTaskEnd why);
void RegisterDebugMenu(void);   // GAMESTAGE_DEBUG_MENU
}
#endif

#endif // __GTA_TASKDEMO_H__
