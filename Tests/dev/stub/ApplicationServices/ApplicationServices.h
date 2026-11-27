#pragma once
#include <CoreFoundation/CoreFoundation.h>
typedef struct __CGEvent* CGEventRef; struct CGPoint { double x, y; };
CGEventRef CGEventCreate(void*); CGPoint CGEventGetLocation(CGEventRef); void CFRelease(const void*);
