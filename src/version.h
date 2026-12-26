/* FIRMWARE_VERSION selects the v1.24 reference model (124) or OpenCMax (150 and later).
 * tools/build.py sets the OpenCMax version. Most additions are in dualsense.c and fixes.c.
 * Addresses in comments refer to the v1.24 flash and RAM layout. */
#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION 124
#endif
#define VERSION_BCD ((FIRMWARE_VERSION - 100) / 10 * 16 + FIRMWARE_VERSION % 10)
#define IS_DUALSENSE_PID(pid) ((pid) == 0x0ce6 || (pid) == 0x0df2)       /* DualSense, DualSense Edge */
