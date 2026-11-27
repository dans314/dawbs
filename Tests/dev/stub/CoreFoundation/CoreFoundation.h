#pragma once
typedef struct __CFBundle* CFBundleRef; typedef const struct __CFString* CFStringRef; typedef long CFIndex;
enum { kCFStringEncodingUTF8 = 0x08000100 };
CFBundleRef CFBundleGetMainBundle(); CFStringRef CFBundleGetIdentifier(CFBundleRef); bool CFStringGetCString(CFStringRef,char*,CFIndex,unsigned);
