/*
 * QTest helpers for CXL tests
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef TESTS_QTEST_CXL_UTILS_H
#define TESTS_QTEST_CXL_UTILS_H

#include "libqtest.h"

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

#endif
