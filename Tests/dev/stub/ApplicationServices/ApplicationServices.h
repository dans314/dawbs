#pragma once
#include <CoreFoundation/CoreFoundation.h>
typedef struct __CGEvent* CGEventRef; struct CGPoint { double x, y; };
CGEventRef CGEventCreate(void*); CGPoint CGEventGetLocation(CGEventRef); void CFRelease(const void*);
enum { kCGEventSourceStateCombinedSessionState = 0 }; enum { kCGMouseButtonLeft = 0 }; inline bool CGEventSourceButtonState(int, int) { return false; }
