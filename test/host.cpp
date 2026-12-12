// The two functions the library expects the application to provide (see itp_shim.h), for the host tests.
#include "host.h"

#include "itp_shim.h"

namespace itp_test {
uint32_t now_ms = 0;
}  // namespace itp_test

namespace itp_packet {
void itp_log_write(LogLevel, const char *, const char *) {}
uint32_t itp_millis() { return itp_test::now_ms; }
}  // namespace itp_packet
