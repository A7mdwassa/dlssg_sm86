// Built when the generated XeSS graph/assets are unavailable. The open-source
// fallback compiles xefg_absent.cpp instead of xefg_engine.cpp; the released
// package reconstruction includes generated descriptors and builds the engine.
#include "backend/xefg/xefg_engine.h"

#ifdef DLSSG_XEFG_ABSENT
namespace dlssg::xefg {
bool xefgEngineBuilt() noexcept { return false; }
} // namespace dlssg::xefg
#endif
