#pragma once
#include <cstdint>
struct mach_timebase_info_data_t { uint32_t numer, denom; };
inline uint64_t mach_absolute_time(){return 1000000000ull;} // non-zero: "recording started"
inline int mach_timebase_info(mach_timebase_info_data_t* t){ t->numer=1; t->denom=1; return 0; }
