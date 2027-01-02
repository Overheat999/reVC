#ifndef REVC_PERFORMANCE_H
#define REVC_PERFORMANCE_H

namespace Performance
{
enum { RECLAIM_STOCK, RECLAIM_OBSERVE, RECLAIM_RANKED };
extern int32 ReclaimMode;
extern bool IslandPrefetch;
extern bool StreamTime;
extern bool FramePacing;
extern bool DisplayTime;
extern bool ScaleDebugMenu;
extern bool CameraFixes;
extern bool LightCubes;
}

#endif
