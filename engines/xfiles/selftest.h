#ifndef XFILES_SELFTEST_H
#define XFILES_SELFTEST_H
#include "common/str.h"
namespace XFiles {
/** Run a headless self-test by name; its text output goes to `out`. */
bool runSelfTest(const Common::String &name, Common::String &out);
}
#endif
