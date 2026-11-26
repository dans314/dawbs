#include "HotKeys.h"
#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>

namespace {
std::function<void(const juce::String &)> &callback() {
  static std::function<void(const juce::String &)> cb;
  return cb;
}
EventHotKeyRef recordRef = nullptr, pauseRef = nullptr;
EventHandlerRef handlerRef = nullptr;
constexpr OSType kSig = 'DwBS';

OSStatus onHotKey(EventHandlerCallRef, EventRef event, void *) {
  EventHotKeyID id{};
  GetEventParameter(event, kEventParamDirectObject, typeEventHotKeyID, nullptr, sizeof(id),
                    nullptr, &id);
  if (id.signature == kSig && callback())
    callback()(id.id == 1 ? "record" : "pause");
  return noErr;
}

void unregisterAll() {
  if (recordRef) UnregisterEventHotKey(recordRef);
  if (pauseRef) UnregisterEventHotKey(pauseRef);
  recordRef = pauseRef = nullptr;
}
} // namespace

void HotKeys::setCallback(std::function<void(const juce::String &)> cb) {
  callback() = std::move(cb);
}

void HotKeys::setPreset(int preset) {
  unregisterAll();
  if (preset <= 0)
    return;
  if (handlerRef == nullptr) {
    EventTypeSpec spec{kEventClassKeyboard, kEventHotKeyPressed};
    InstallApplicationEventHandler(&onHotKey, 1, &spec, nullptr, &handlerRef);
  }
  UInt32 mods = 0, recKey = kVK_ANSI_R, pauseKey = kVK_ANSI_P;
  switch (preset) {
  case 1: mods = controlKey | optionKey; break;
  case 2: mods = cmdKey | optionKey; break;
  case 3: recKey = kVK_F13; pauseKey = kVK_F14; break;
  default: return;
  }
  const OSStatus a = RegisterEventHotKey(recKey, mods, EventHotKeyID{kSig, 1},
                                         GetApplicationEventTarget(), 0, &recordRef);
  const OSStatus b = RegisterEventHotKey(pauseKey, mods, EventHotKeyID{kSig, 2},
                                         GetApplicationEventTarget(), 0, &pauseRef);
  juce::Logger::writeToLog("HotKeys: " + describe(preset) +
                           ((a == noErr && b == noErr) ? " registered"
                                                       : " FAILED (" + juce::String((int)a) + "/" +
                                                             juce::String((int)b) + ")"));
}

void HotKeys::playSound(const char *name) {
  dispatch_async(dispatch_get_main_queue(), ^{
    [[NSSound soundNamed:[NSString stringWithUTF8String:name]] play];
  });
}

juce::String HotKeys::describe(int preset) {
  switch (preset) {
  case 1: return juce::String::fromUTF8("\xe2\x8c\x83\xe2\x8c\xa5R record/stop, \xe2\x8c\x83\xe2\x8c\xa5P pause");
  case 2: return juce::String::fromUTF8("\xe2\x8c\x98\xe2\x8c\xa5R record/stop, \xe2\x8c\x98\xe2\x8c\xa5P pause");
  case 3: return "F13 record/stop, F14 pause";
  default: return "off";
  }
}
