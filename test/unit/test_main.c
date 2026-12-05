#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

void run_daly_tests(void);
void run_pylon_tests(void);
void run_limits_tests(void);
void run_bridge_tests(void);

int main(void)
{
    UNITY_BEGIN();
    run_daly_tests();
    run_pylon_tests();
    run_limits_tests();
    run_bridge_tests();
    return UNITY_END();
}
