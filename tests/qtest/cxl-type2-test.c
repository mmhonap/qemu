/*
 * QTest testcase for the CXL Type-2 device
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/units.h"
#include "libqtest.h"
#include "hw/cxl/cxl.h"
#include "cxl-utils.h"

/* cxl-type2 on bus 53, below the only root port of a pxb-cxl */
#define CXL_T2_CMD \
    "-device pxb-cxl,id=cxl.0,bus=pcie.0,bus_nr=52 " \
    "-device cxl-rp,id=rp0,bus=cxl.0,addr=0.0,chassis=0,slot=0,port=4 " \
    "-object memory-backend-ram,id=cxl-mem0,size=256M " \
    "-device cxl-type2,id=t2,bus=rp0,volatile-memdev=cxl-mem0 " \
    "-M cxl-fmw.0.targets.0=cxl.0,cxl-fmw.0.size=256M"

#define CXL_T2_BUS 53

static uint64_t cxl_t2_cfg(unsigned int offset)
{
    return cxl_test_cfg(CXL_T2_BUS, 0, offset);
}

/* Route bus 53 and the MMIO range below the root port, map BAR0 */
static void cxl_t2_configure(QTestState *qts)
{
    uint64_t base = cxl_test_mmio_base();

    cxl_test_configure_bridge(qts, 52, 0, CXL_T2_BUS, CXL_T2_BUS, base, MiB);
    cxl_test_configure_bar(qts, CXL_T2_BUS, 0, base);
}

static QTestState *cxl_t2_init(void)
{
    QTestState *qts = cxl_test_init(CXL_T2_CMD);

    cxl_t2_configure(qts);
    return qts;
}

static uint16_t cxl_t2_find_ext_cap(QTestState *qts, uint16_t id,
                                    uint16_t dvsec)
{
    return cxl_test_find_ext_cap(qts, CXL_T2_BUS, 0, id, dvsec);
}

static uint32_t cxl_t2_dvsec_readl(QTestState *qts, uint16_t dvsec,
                                   size_t reg)
{
    return qtest_readl(qts, cxl_t2_cfg(cxl_t2_find_ext_cap(qts,
                                       PCI_EXT_CAP_ID_DVSEC, dvsec) + reg));
}

static void test_identity(void)
{
    QTestState *qts = cxl_t2_init();
    uint32_t cap = cxl_t2_dvsec_readl(qts, PCIE_CXL_DEVICE_DVSEC,
                                      offsetof(CXLDVSECDevice, cap));
    uint32_t reg0 = cxl_t2_dvsec_readl(qts, REG_LOC_DVSEC,
                                       offsetof(CXLDVSECRegisterLocator,
                                                reg0_base_lo));
    uint32_t flexbus = cxl_t2_dvsec_readl(qts, PCIE_FLEXBUS_PORT_DVSEC,
                                          offsetof(CXLDVSECPortFlexBus, cap));
    uint32_t flexbus_status = cxl_t2_dvsec_readl(qts, PCIE_FLEXBUS_PORT_DVSEC,
                                                 offsetof(CXLDVSECPortFlexBus,
                                                          status));

    g_assert_cmphex(qtest_readl(qts, cxl_t2_cfg(PCI_VENDOR_ID)), ==,
                    PCI_DEVICE_ID_REDHAT_CXL_TYPE2 << 16 |
                    PCI_VENDOR_ID_REDHAT);
    g_assert_cmphex(qtest_readl(qts, cxl_t2_cfg(PCI_CLASS_REVISION)) >> 8, ==,
                    PCI_CLASS_ACCELERATOR_PROCESSING << 8);
    /* cap is followed by ctrl, which firmware set at reset */
    g_assert_cmphex(cap & 0xffff, ==,
                    CXL_DVSEC_CAP_CACHE | CXL_DVSEC_CAP_IO |
                    CXL_DVSEC_CAP_MEM | CXL_DVSEC_CAP_MEM_HWINIT |
                    1 << CXL_DVSEC_CAP_HDM_COUNT_SHIFT |
                    CXL_DVSEC_CAP_CACHE_WBI | CXL_DVSEC_CAP_RST |
                    CXL_DVSEC_CAP_RST_MEM_CLR);
    g_assert_cmphex(cap >> 16, ==, CXL_DVSEC_CTRL_CACHE_EN |
                    CXL_DVSEC_CTRL_IO_EN | CXL_DVSEC_CTRL_MEM_EN);
    g_assert_cmphex(reg0, ==, RBI_COMPONENT_REG | CXL_COMPONENT_REG_BAR_IDX);
    /* Flex Bus: CXL.cache, CXL.io and CXL.mem, capable and enabled */
    g_assert_cmphex(flexbus & 0x7, ==, 0x7);
    g_assert_cmphex(flexbus_status & 0x7, ==, 0x7);
    qtest_quit(qts);
}

static uint64_t cxl_t2_cm(void)
{
    return cxl_test_mmio_base() + CXL2_COMPONENT_IO_REGION_SIZE;
}

/* Decoder 0 committed by firmware at the window base, and locked */
static void cxl_t2_assert_firmware_decoder(QTestState *qts)
{
    uint64_t fmw_base = cxl_test_fmw_base(qts);
    uint32_t ctrl = qtest_readl(qts, cxl_t2_cm() + A_CXL_HDM_DECODER0_CTRL);

    g_assert_cmpuint(FIELD_EX32(ctrl, CXL_HDM_DECODER0_CTRL, COMMITTED), ==,
                     1);
    g_assert_cmpuint(FIELD_EX32(ctrl, CXL_HDM_DECODER0_CTRL, LOCK_ON_COMMIT),
                     ==, 1);
    g_assert_cmphex(qtest_readl(qts, cxl_t2_cm() +
                                A_CXL_HDM_DECODER0_BASE_LO), ==,
                    fmw_base & 0xf0000000);
    g_assert_cmphex(qtest_readl(qts, cxl_t2_cm() +
                                A_CXL_HDM_DECODER0_BASE_HI), ==,
                    fmw_base >> 32);
    g_assert_cmphex(qtest_readl(qts, cxl_t2_cm() +
                                A_CXL_HDM_DECODER0_SIZE_LO), ==,
                    CXL_TEST_MEM_SIZE);
    g_assert(cxl_test_direct_map_of(qts, "cxl-mem0"));
}

/* Firmware commits and locks decoder 0, again after a system reset */
static void test_firmware_decoder(void)
{
    QTestState *qts = cxl_t2_init();
    uint64_t fmw_base = cxl_test_fmw_base(qts);

    cxl_t2_assert_firmware_decoder(qts);
    qtest_writel(qts, fmw_base + CXL_TEST_MEM_SIZE - 4, 0x5a5a5a5a);
    g_assert_cmphex(qtest_readl(qts, fmw_base + CXL_TEST_MEM_SIZE - 4), ==,
                    0x5a5a5a5a);

    qtest_writel(qts, cxl_t2_cm() + A_CXL_HDM_DECODER0_CTRL, 0);
    qtest_writel(qts, cxl_t2_cm() + A_CXL_HDM_DECODER0_BASE_LO, ~fmw_base);
    qtest_writel(qts, cxl_t2_cm() + A_CXL_HDM_DECODER0_BASE_HI,
                 ~(fmw_base >> 32));
    cxl_t2_assert_firmware_decoder(qts);

    cxl_test_system_reset(qts);
    cxl_t2_configure(qts);
    cxl_t2_assert_firmware_decoder(qts);
    qtest_quit(qts);
}

static void cxl_t2_ctrl2_write(QTestState *qts, uint16_t dvsec,
                               uint16_t val)
{
    qtest_writew(qts, cxl_t2_cfg(dvsec + offsetof(CXLDVSECDevice, ctrl2)),
                 val);
}

static void cxl_t2_assert_ctrl2(QTestState *qts, uint16_t dvsec,
                                uint16_t ctrl2, uint16_t status2)
{
    uint64_t reg = cxl_t2_cfg(dvsec + offsetof(CXLDVSECDevice, ctrl2));

    g_assert_cmphex(qtest_readw(qts, reg), ==, ctrl2);
    reg = cxl_t2_cfg(dvsec + offsetof(CXLDVSECDevice, status2));
    g_assert_cmphex(qtest_readw(qts, reg), ==, status2);
}

/* Cache write back and invalidate, through DVSEC Control2 and Status2 */
static void test_cache_wbi(void)
{
    QTestState *qts = cxl_t2_init();
    uint16_t dvsec = cxl_t2_find_ext_cap(qts, PCI_EXT_CAP_ID_DVSEC,
                                         PCIE_CXL_DEVICE_DVSEC);

    /* Undefined while caching is enabled; the device does nothing */
    cxl_t2_ctrl2_write(qts, dvsec, CXL_DVSEC_CTRL2_INIT_CACHE_WBI);
    cxl_t2_assert_ctrl2(qts, dvsec, 0, 0);

    cxl_t2_ctrl2_write(qts, dvsec, CXL_DVSEC_CTRL2_DISABLE_CACHING);
    cxl_t2_assert_ctrl2(qts, dvsec, CXL_DVSEC_CTRL2_DISABLE_CACHING, 0);
    cxl_t2_ctrl2_write(qts, dvsec, CXL_DVSEC_CTRL2_DISABLE_CACHING |
                       CXL_DVSEC_CTRL2_INIT_CACHE_WBI);
    cxl_t2_assert_ctrl2(qts, dvsec, CXL_DVSEC_CTRL2_DISABLE_CACHING,
                        CXL_DVSEC_STATUS2_CACHE_INV);

    /* Cache Invalid reads as 0 once caching is enabled again */
    cxl_t2_ctrl2_write(qts, dvsec, 0);
    cxl_t2_assert_ctrl2(qts, dvsec, 0, 0);

    cxl_t2_ctrl2_write(qts, dvsec, CXL_DVSEC_CTRL2_DISABLE_CACHING);
    cxl_t2_ctrl2_write(qts, dvsec, CXL_DVSEC_CTRL2_DISABLE_CACHING |
                       CXL_DVSEC_CTRL2_INIT_CACHE_WBI);
    cxl_test_system_reset(qts);
    cxl_t2_configure(qts);
    cxl_t2_assert_ctrl2(qts, dvsec, 0, 0);
    qtest_quit(qts);
}

static uint64_t cxl_t2_dvsec_reg(uint16_t dvsec, size_t reg)
{
    return cxl_t2_cfg(dvsec + reg);
}

/* Enable CXL.cache and CXL.mem and commit decoder 0, as host software does */
static void cxl_t2_restore(QTestState *qts, uint16_t dvsec, uint64_t fmw_base)
{
    qtest_writew(qts, cxl_t2_dvsec_reg(dvsec, offsetof(CXLDVSECDevice, ctrl)),
                 CXL_DVSEC_CTRL_CACHE_EN | CXL_DVSEC_CTRL_IO_EN |
                 CXL_DVSEC_CTRL_MEM_EN);
    cxl_test_program_hdm(qts, cxl_t2_cm(), fmw_base, 0, true);
}

/* The locked decoder and its mapping survive; DVSEC fields reset */
static void test_cxl_reset(void)
{
    QTestState *qts = cxl_t2_init();
    uint16_t dvsec = cxl_t2_find_ext_cap(qts, PCI_EXT_CAP_ID_DVSEC,
                                         PCIE_CXL_DEVICE_DVSEC);
    uint64_t fmw_base = cxl_test_fmw_base(qts);
    uint64_t range1_base_hi = cxl_t2_dvsec_reg(dvsec,
                                               offsetof(CXLDVSECDevice,
                                                        range1_base_hi));

    qtest_writel(qts, fmw_base, 0x12345678);
    qtest_writel(qts, range1_base_hi, 1);
    /* Start the reset with Cache Invalid set */
    cxl_t2_ctrl2_write(qts, dvsec, CXL_DVSEC_CTRL2_DISABLE_CACHING);
    cxl_t2_ctrl2_write(qts, dvsec, CXL_DVSEC_CTRL2_DISABLE_CACHING |
                       CXL_DVSEC_CTRL2_INIT_CACHE_WBI);
    cxl_t2_ctrl2_write(qts, dvsec, CXL_DVSEC_CTRL2_DISABLE_CACHING |
                       CXL_DVSEC_CTRL2_INIT_CXL_RST);

    cxl_t2_assert_ctrl2(qts, dvsec, 0, CXL_DVSEC_STATUS2_RST_DONE);
    g_assert_cmphex(qtest_readl(qts, cxl_t2_cm() +
                                A_CXL_HDM_DECODER_GLOBAL_CONTROL), ==, 0);
    cxl_t2_assert_firmware_decoder(qts);
    g_assert_cmphex(qtest_readl(qts, range1_base_hi), ==, 0);
    g_assert_cmphex(qtest_readw(qts, cxl_t2_dvsec_reg(dvsec,
                                    offsetof(CXLDVSECDevice, ctrl))), ==,
                    CXL_DVSEC_CTRL_IO_EN);

    /* Without Mem Clr Enable the memory is kept */
    cxl_t2_restore(qts, dvsec, fmw_base);
    cxl_t2_assert_firmware_decoder(qts);
    g_assert_cmphex(qtest_readl(qts, fmw_base), ==, 0x12345678);
    qtest_quit(qts);
}

/* CONFIG_LOCK makes DVSEC fields read only, across a CXL Reset */
static void test_cxl_reset_config_lock(void)
{
    QTestState *qts = cxl_t2_init();
    uint16_t dvsec = cxl_t2_find_ext_cap(qts, PCI_EXT_CAP_ID_DVSEC,
                                         PCIE_CXL_DEVICE_DVSEC);
    uint64_t ctrl = cxl_t2_dvsec_reg(dvsec, offsetof(CXLDVSECDevice, ctrl));
    uint64_t lock = cxl_t2_dvsec_reg(dvsec, offsetof(CXLDVSECDevice, lock));
    uint64_t range1_base_hi = cxl_t2_dvsec_reg(dvsec,
                                               offsetof(CXLDVSECDevice,
                                                        range1_base_hi));

    qtest_writel(qts, range1_base_hi, 1);
    qtest_writew(qts, lock, CXL_DVSEC_LOCK_CONFIG_LOCK);
    qtest_writel(qts, range1_base_hi, 2);
    qtest_writew(qts, ctrl, CXL_DVSEC_CTRL_IO_EN);
    qtest_writew(qts, lock, 0);
    /* A one byte write starts the reset too */
    qtest_writeb(qts, cxl_t2_dvsec_reg(dvsec, offsetof(CXLDVSECDevice, ctrl2)),
                 CXL_DVSEC_CTRL2_INIT_CXL_RST);
    cxl_t2_assert_ctrl2(qts, dvsec, 0, CXL_DVSEC_STATUS2_RST_DONE);
    g_assert_cmphex(qtest_readw(qts, ctrl), ==, CXL_DVSEC_CTRL_CACHE_EN |
                    CXL_DVSEC_CTRL_IO_EN | CXL_DVSEC_CTRL_MEM_EN);
    g_assert_cmphex(qtest_readw(qts, lock), ==, CXL_DVSEC_LOCK_CONFIG_LOCK);
    g_assert_cmphex(qtest_readl(qts, range1_base_hi), ==, 1);

    cxl_test_system_reset(qts);
    cxl_t2_configure(qts);
    g_assert_cmphex(qtest_readw(qts, lock), ==, 0);
    cxl_t2_assert_ctrl2(qts, dvsec, 0, 0);
    cxl_t2_assert_firmware_decoder(qts);
    qtest_quit(qts);
}

/* Mem Clr Enable with Initiate CXL Reset zeroes the whole memory */
static void cxl_t2_check_mem_clear(QTestState *qts)
{
    uint16_t dvsec = cxl_t2_find_ext_cap(qts, PCI_EXT_CAP_ID_DVSEC,
                                         PCIE_CXL_DEVICE_DVSEC);
    uint64_t fmw_base = cxl_test_fmw_base(qts);
    uint64_t addr[] = { 0, CXL_TEST_MEM_SIZE / 2, CXL_TEST_MEM_SIZE - 4 };
    int i;

    for (i = 0; i < ARRAY_SIZE(addr); i++) {
        qtest_writel(qts, fmw_base + addr[i], 0xa5a5a5a5);
        g_assert_cmphex(qtest_readl(qts, fmw_base + addr[i]), ==,
                        0xa5a5a5a5);
    }
    /* Mem Clr Enable alone starts nothing */
    cxl_t2_ctrl2_write(qts, dvsec, CXL_DVSEC_CTRL2_RST_MEM_CLR_EN);
    cxl_t2_assert_ctrl2(qts, dvsec, CXL_DVSEC_CTRL2_RST_MEM_CLR_EN, 0);

    cxl_t2_ctrl2_write(qts, dvsec, CXL_DVSEC_CTRL2_RST_MEM_CLR_EN |
                       CXL_DVSEC_CTRL2_INIT_CXL_RST);
    cxl_t2_assert_ctrl2(qts, dvsec, 0, CXL_DVSEC_STATUS2_RST_DONE);
    cxl_t2_restore(qts, dvsec, fmw_base);
    cxl_t2_assert_firmware_decoder(qts);
    for (i = 0; i < ARRAY_SIZE(addr); i++) {
        g_assert_cmphex(qtest_readl(qts, fmw_base + addr[i]), ==, 0);
    }
}

static void test_cxl_reset_mem_clear(void)
{
    QTestState *qts = cxl_t2_init();

    cxl_t2_check_mem_clear(qts);
    qtest_quit(qts);
}

#ifdef CONFIG_POSIX
#define CXL_T2_PRIVATE_FILE_CMD \
    "-device pxb-cxl,id=cxl.0,bus=pcie.0,bus_nr=52 " \
    "-device cxl-rp,id=rp0,bus=cxl.0,addr=0.0,chassis=0,slot=0,port=4 " \
    "-object memory-backend-file,id=cxl-mem0,size=256M,share=off," \
    "mem-path=%s " \
    "-device cxl-type2,id=t2,bus=rp0,volatile-memdev=cxl-mem0 " \
    "-M cxl-fmw.0.targets.0=cxl.0,cxl-fmw.0.size=256M"

/* The clear of a private file mapping leaves the file as it was */
static void test_cxl_reset_mem_clear_private_file(void)
{
    g_autofree char *path = NULL;
    g_autofree char *cmd = NULL;
    int fd = g_file_open_tmp("cxl-type2-test-XXXXXX", &path, NULL);
    uint32_t val = 0x5a5a5a5a;
    QTestState *qts;

    g_assert(fd >= 0);
    g_assert_cmpint(ftruncate(fd, CXL_TEST_MEM_SIZE), ==, 0);
    g_assert_cmpint(pwrite(fd, &val, sizeof(val), 0), ==, sizeof(val));
    cmd = g_strdup_printf(CXL_T2_PRIVATE_FILE_CMD, path);
    qts = cxl_test_init(cmd);
    cxl_t2_configure(qts);
    g_assert_cmphex(qtest_readl(qts, cxl_test_fmw_base(qts)), ==, val);

    cxl_t2_check_mem_clear(qts);
    qtest_quit(qts);
    g_assert_cmpint(pread(fd, &val, sizeof(val), 0), ==, sizeof(val));
    g_assert_cmphex(val, ==, 0x5a5a5a5a);
    close(fd);
    unlink(path);
}
#endif

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    qtest_add_func("/pci/cxl/type2/identity", test_identity);
    qtest_add_func("/pci/cxl/type2/firmware-decoder", test_firmware_decoder);
    qtest_add_func("/pci/cxl/type2/cache-wbi", test_cache_wbi);
    qtest_add_func("/pci/cxl/type2/cxl-reset", test_cxl_reset);
    qtest_add_func("/pci/cxl/type2/cxl-reset-config-lock",
                   test_cxl_reset_config_lock);
    qtest_add_func("/pci/cxl/type2/cxl-reset-mem-clear",
                   test_cxl_reset_mem_clear);
#ifdef CONFIG_POSIX
    qtest_add_func("/pci/cxl/type2/cxl-reset-mem-clear-private-file",
                   test_cxl_reset_mem_clear_private_file);
#endif
    return g_test_run();
}
