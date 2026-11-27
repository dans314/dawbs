#pragma once
#include <cstddef>
typedef struct opaqueCMSampleBuffer* CMSampleBufferRef; typedef struct __CVBuffer* CVPixelBufferRef;
CVPixelBufferRef CMSampleBufferGetImageBuffer(CMSampleBufferRef);
enum { kCVPixelBufferLock_ReadOnly = 1 };
int CVPixelBufferLockBaseAddress(CVPixelBufferRef, unsigned long); int CVPixelBufferUnlockBaseAddress(CVPixelBufferRef, unsigned long);
void* CVPixelBufferGetBaseAddress(CVPixelBufferRef); size_t CVPixelBufferGetBytesPerRow(CVPixelBufferRef); size_t CVPixelBufferGetWidth(CVPixelBufferRef); size_t CVPixelBufferGetHeight(CVPixelBufferRef); CVPixelBufferRef CVPixelBufferRetain(CVPixelBufferRef); void CVPixelBufferRelease(CVPixelBufferRef);
