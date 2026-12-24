#pragma once
// Work on many rows that do not depend on each other, shared out over the
// cores of the processor (a picture painted texel by texel while a match
// loads).
#include <functional>

namespace rsf {

// Calls `work(first, last)` for parts of [0, count) until all of it is done,
// several at the same time, and returns when it is. `work` may only write what
// belongs to its own part. In the web build, or where no thread can be
// started, one part after the other.
void inParallel(int count, const std::function<void(int, int)>& work);

}  // namespace rsf
