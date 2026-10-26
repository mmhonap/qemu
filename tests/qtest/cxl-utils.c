/*
 * QTest helpers for CXL tests
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"
#include "hw/pci/pci_regs.h"
#include "hw/cxl/cxl_component.h"
#include "cxl-utils.h"

/* virt high ECAM and the start of its PCIe MMIO window */
#define CXL_TEST_VIRT_ECAM UINT64_C(0x4010000000)
#define CXL_TEST_VIRT_MMIO UINT64_C(0x10000000)
/* q35 MMCONFIG at the MCH default base, and a range of the PCI hole */
#define CXL_TEST_Q35_ECAM UINT64_C(0xb0000000)
#define CXL_TEST_Q35_MMIO UINT64_C(0xe0000000)

static bool cxl_test_is_q35(void)
{
    return !strcmp(qtest_get_arch(), "x86_64") ||
           !strcmp(qtest_get_arch(), "i386");
}

static void cxl_test_enable_ecam(QTestState *qts)
{
    if (cxl_test_is_q35()) {
        qtest_outl(qts, 0xcf8, 0x80000060); /* MCH PCIEXBAR */
        qtest_outl(qts, 0xcfc, CXL_TEST_Q35_ECAM | 1);
    }
}

QTestState *cxl_test_init(const char *devices)
{
    const char *machine = cxl_test_is_q35() ? "-machine q35,cxl=on" :
                          "-machine virt,cxl=on -cpu max";
    QTestState *qts = qtest_initf("%s -nodefaults %s", machine, devices);

    cxl_test_enable_ecam(qts);
    return qts;
}

void cxl_test_system_reset(QTestState *qts)
{
    qtest_system_reset(qts);
    cxl_test_enable_ecam(qts);
}

uint64_t cxl_test_cfg(unsigned int bus, unsigned int devfn,
                      unsigned int offset)
{
    return (cxl_test_is_q35() ? CXL_TEST_Q35_ECAM : CXL_TEST_VIRT_ECAM) +
           ((uint64_t)bus << 20) + ((uint64_t)devfn << 12) + offset;
}

uint64_t cxl_test_mmio_base(void)
{
    return cxl_test_is_q35() ? CXL_TEST_Q35_MMIO : CXL_TEST_VIRT_MMIO;
}

void cxl_test_configure_bridge(QTestState *qts, unsigned int bus,
                               unsigned int devfn, unsigned int secondary,
                               unsigned int subordinate, uint64_t base,
                               uint64_t size)
{
    qtest_writel(qts, cxl_test_cfg(bus, devfn, PCI_PRIMARY_BUS),
                 bus | secondary << 8 | subordinate << 16);
    qtest_writel(qts, cxl_test_cfg(bus, devfn, PCI_MEMORY_BASE),
                 (base >> 16 & 0xfff0) |
                 ((base + size - 1) >> 16 & 0xfff0) << 16);
    qtest_writel(qts, cxl_test_cfg(bus, devfn, PCI_COMMAND),
                 PCI_COMMAND_MEMORY);
}

void cxl_test_configure_bar(QTestState *qts, unsigned int bus,
                            unsigned int devfn, uint64_t base)
{
    qtest_writel(qts, cxl_test_cfg(bus, devfn, PCI_BASE_ADDRESS_0), base);
    qtest_writel(qts, cxl_test_cfg(bus, devfn, PCI_BASE_ADDRESS_1),
                 base >> 32);
    qtest_writel(qts, cxl_test_cfg(bus, devfn, PCI_COMMAND),
                 PCI_COMMAND_MEMORY);
}

/* Offset of extended capability @id, or of DVSEC @dvsec if @id is DVSEC */
uint16_t cxl_test_find_ext_cap(QTestState *qts, unsigned int bus,
                               unsigned int devfn, uint16_t id,
                               uint16_t dvsec)
{
    uint16_t off = PCI_CFG_SPACE_SIZE;

    while (off) {
        uint64_t cfg = cxl_test_cfg(bus, devfn, off);
        uint32_t hdr = qtest_readl(qts, cfg);

        if (PCI_EXT_CAP_ID(hdr) == id &&
            (id != PCI_EXT_CAP_ID_DVSEC ||
             qtest_readw(qts, cfg + PCI_DVSEC_HEADER2) == dvsec)) {
            return off;
        }
        off = PCI_EXT_CAP_NEXT(hdr);
    }
    g_assert_not_reached();
}

/* The base of the first fixed memory window */
uint64_t cxl_test_fmw_base(QTestState *qts)
{
    g_autofree char *mtree = qtest_hmp(qts, "info mtree");
    char *line = strstr(mtree, ": cxl-fixed-memory-region");
    uint64_t base;

    g_assert(line);
    while (line > mtree && line[-1] != '\n') {
        line--;
    }
    g_assert_cmpint(sscanf(line, " %" SCNx64 "-", &base), ==, 1);
    return base;
}

/* Commit decoder 0 of the component registers at @cm */
void cxl_test_program_hdm(QTestState *qts, uint64_t cm, uint64_t base,
                          uint8_t target, bool lock)
{
    qtest_writel(qts, cm + A_CXL_HDM_DECODER_GLOBAL_CONTROL,
                 R_CXL_HDM_DECODER_GLOBAL_CONTROL_HDM_DECODER_ENABLE_MASK);
    qtest_writel(qts, cm + A_CXL_HDM_DECODER0_BASE_LO, base);
    qtest_writel(qts, cm + A_CXL_HDM_DECODER0_BASE_HI, base >> 32);
    qtest_writel(qts, cm + A_CXL_HDM_DECODER0_SIZE_LO, CXL_TEST_MEM_SIZE);
    qtest_writel(qts, cm + A_CXL_HDM_DECODER0_SIZE_HI, 0);
    qtest_writel(qts, cm + A_CXL_HDM_DECODER0_TARGET_LIST_LO, target);
    qtest_writel(qts, cm + A_CXL_HDM_DECODER0_CTRL,
                 R_CXL_HDM_DECODER0_CTRL_COMMIT_MASK |
                 (lock ? R_CXL_HDM_DECODER0_CTRL_LOCK_ON_COMMIT_MASK : 0));
}

/* Whether "info mtree" shows the decoder 0 direct mapping of @backend */
bool cxl_test_direct_map_of(QTestState *qts, const char *backend)
{
    g_autofree char *mtree = qtest_hmp(qts, "info mtree");
    g_autofree char *alias = g_strdup_printf("cxl-direct-mapping-alias-0 @%s ",
                                             backend);

    return strstr(mtree, alias);
}
