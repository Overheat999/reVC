#pragma once

// The loop of a fire animation: the rules CPed::Attack goes back to its start by. Free of
// engine types, so that checks/ForkChecks.cpp runs the same code.
//
// A fire animation is a draw, a loop with the fire frame in it, and a tail that lowers the
// gun. While a burst is on, the animation goes back to the loop's start each time it has
// passed the loop's end, and each time it passes the fire frame a shot is tried.
//
// CPed::Attack is the one place that knows which animation a ped fires with and where its
// loop is, and the one place that moves a fire animation back to its loop.
//
// What these rules are for: an attack with a gun that CPed::SetAttack has approved for an NPC
// gets its try at a shot (CPed::bBurstOwesShot). It does not end in a tail that was already
// playing, in a loop that is longer than the burst, or with an animation that was on its way
// out. A gun is a weapon that hits at once; flame throwers and what is thrown or launched
// are as the game had them.

namespace AttackLoop {

inline bool
Crossed(float before, float after, float key)
{
	return before <= key && after > key;
}

inline bool
DiscardingGun(bool npcWithGun, bool deleteOnFade, float blendDelta)
{
	return npcWithGun && deleteOnFade && blendDelta < 0.0f;
}

// The loop's end went by no more than two steps ago. Inside this window the animation goes
// back as the game has always done it, for the player and for everybody else.
inline bool
InWrapWindow(float time, float step, float loopEnd)
{
	return time - 2.0f * step <= loopEnd;
}

// Behind the window the game let the tail play out: a burst approved then showed the tail
// and fired nothing. An NPC with a gun goes back late as well. Not with an animation that is
// fading away to be removed, as that of a ped who was hit is: it goes, and Attack starts a
// new one from the draw while the burst is still on.
inline bool
WrapsLate(bool inWindow, bool npcWithGun, bool fadingAway)
{
	return !inWindow && npcWithGun && !fadingAway;
}

// Whether the animation, behind its loop's end, goes back to the loop's start. It does while
// the burst is on: an attack was just approved, the shoot timer runs, or an NPC's approved
// attack has not had its try at a shot yet. The last keeps a slow loop going, a pump-action
// shotgun's, when the burst's time is shorter than the way to the loop's end. Attack does not
// count a shot as owed to an animation that is fading away: that one is left to go.
inline bool
Wraps(bool inWindow, bool wrapsLate, bool attacking, bool timerRuns, bool owesShot)
{
	return (inWindow || wrapsLate) && (attacking || timerRuns || owesShot);
}

// Where the animation starts again after a late wrap. Right behind the loop's end the gun is
// still up and the loop's start fits. The further the tail has lowered the gun, the earlier
// in the draw, down to the draw's beginning for an animation that has ended: the gun comes
// up again instead of jumping there. length is that of the whole animation.
inline float
LateRestart(float time, float loopStart, float loopEnd, float length)
{
	if (loopStart <= 0.0f)
		return 0.0f;
	if (time <= loopEnd || length <= loopEnd)
		return loopStart;
	if (time >= length)
		return 0.0f;
	return loopStart * (length - time) / (length - loopEnd);
}

} // namespace AttackLoop
