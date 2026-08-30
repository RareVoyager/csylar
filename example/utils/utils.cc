#include <include/logger/logger.h>
#include <include/macro.h>
#include <include/util.h>

rare::Logger::ptr g_logger = RARE_LOG_ROOT();

void test_assert()
{
	RARE_LOG_INFO(g_logger) << rare::BacktraceToString(10, 0, "    ");
	RARE_ASSERT(false);
	RARE_ASSERT2(0 == 1, "abcdd d");
}

int main()
{
	test_assert();

	return 0;
}