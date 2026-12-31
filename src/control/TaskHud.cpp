#include "common.h"

#include "TaskHud.h"
#include "ForkText.h"
#include "Messages.h"

static int32 s_seconds = -1;
static const char *s_lineKey;
static int32 s_lineNumber;

void
CTaskHud::Reset(void)
{
	Clear();
}

void
CTaskHud::SetClock(int32 seconds)
{
	s_seconds = seconds;
}

void
CTaskHud::SetLine(const char *textKey, int32 number)
{
	s_lineKey = textKey;
	s_lineNumber = number;
}

void
CTaskHud::Clear(void)
{
	s_seconds = -1;
	s_lineKey = nil;
	s_lineNumber = 0;
}

bool
CTaskHud::GetClock(int32 &seconds)
{
	seconds = s_seconds;
	return s_seconds >= 0;
}

wchar *
CTaskHud::GetLine(void)
{
	static wchar line[64];
	if (s_lineKey == nil)
		return nil;
	// The text is cut to what the buffer holds before the number goes in: a number takes
	// up to eleven characters.
	wchar pattern[ARRAY_SIZE(line) - 11];
	CForkText::Fill(pattern, ARRAY_SIZE(pattern), CForkText::Get(s_lineKey), nil);
	CMessages::InsertNumberInString(pattern, s_lineNumber, -1, -1, -1, -1, -1, line);
	return line;
}
