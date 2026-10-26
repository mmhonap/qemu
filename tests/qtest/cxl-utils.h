/*
 * QTest helpers for CXL tests
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef TESTS_QTEST_CXL_UTILS_H
#define TESTS_QTEST_CXL_UTILS_H

#include "libqtest.h"

/* Size of each HDM decoder the tests commit */
#define CXL_TEST_MEM_SIZE UINT64_C(0x10000000)

QTestState *cxl_test_init(const char *devices);
void cxl_test_system_reset(QTestState *qts);
uint64_t cxl_test_cfg(unsigned int bus, unsigned int devfn,
                      unsigned int offset);
uint64_t cxl_test_mmio_base(void);
void cxl_test_configure_bridge(QTestState *qts, unsigned int bus,
                               unsigned int devfn, unsigned int secondary,
                               unsigned int subordinate, uint64_t base,
                               uint64_t size);
void cxl_test_configure_bar(QTestState *qts, unsigned int bus,
                            unsigned int devfn, uint64_t base);
uint16_t cxl_test_find_ext_cap(QTestState *qts, unsigned int bus,
                               unsigned int devfn, uint16_t id,
                               uint16_t dvsec);
uint64_t cxl_test_fmw_base(QTestState *qts);
void cxl_test_program_hdm(QTestState *qts, uint64_t cm, uint64_t base,
                          uint8_t target, bool lock);
bool cxl_test_direct_map_of(QTestState *qts, const char *backend);

#endif
