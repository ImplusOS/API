#pragma once

#include <stddef.h>
#include <stdint.h>

/*
 * Human-readable names for PCI vendor and device IDs.
 *
 * The kernel reports hardware by identity only (vendor/device ID, class);
 * turning an ID into a name is a lookup table, and tables of particular
 * hardware belong here rather than in the kernel. The os_get_device_info()
 * and os_get_graphics_info() wrappers (Userland/Source/Syscalls.c) fill the
 * name fields from it, so a program sees the names it always saw. Extend the
 * tables freely: an ID not listed reads back as the fallback string.
 */

typedef struct {
    uint16_t vendor_id;
    const char *vendor_name;
} pci_vendor_name_t;

typedef struct {
    uint16_t vendor_id;
    uint16_t device_id;
    const char *device_name;
} pci_device_name_t;

static const pci_vendor_name_t g_pci_vendor_names[] = {
    {0x8086, "Intel"},
    {0x10DE, "NVIDIA"},
    {0x1022, "AMD"},
    {0x1002, "AMD"},
    {0x1414, "Microsoft"},
    {0x1B36, "Red Hat"},
    {0x1AF4, "VirtIO"},
    {0x1234, "QEMU"},
    {0x15AD, "VMware"},
    {0x1013, "Cirrus Logic"},
};

static const pci_device_name_t g_pci_device_names[] = {
    {0x8086, 0x29C0, "Intel ICH9 ATA Controller"},
    {0x8086, 0x7A04, "Intel L700/M700 USB Host Controller"},
    {0x1022, 0x7902, "AMD FCH SATA Controller"},
    {0x1AF4, 0x1000, "VirtIO Network Device"},
    {0x1AF4, 0x1001, "VirtIO Block Device"},
    {0x1AF4, 0x1002, "VirtIO Console"},
    {0x1AF4, 0x1004, "VirtIO SCSI Device"},
    {0x1AF4, 0x1009, "VirtIO SCSI Device (transitional)"},
    /* Display adapters, so the task manager's GPU page has a name to show. */
    {0x1AF4, 0x1050, "VirtIO GPU"},
    {0x1234, 0x1111, "QEMU Standard VGA"},
    {0x1B36, 0x0100, "QXL Paravirtual Graphics"},
    {0x15AD, 0x0405, "VMware SVGA II"},
    {0x1013, 0x00B8, "Cirrus Logic GD 5446"},
};

#define PCI_NAME_UNKNOWN_VENDOR "Unknown"
#define PCI_NAME_UNKNOWN_DEVICE "Unknown PCI Device"

static inline const char *pci_vendor_name(uint16_t vendor_id)
{
    for (size_t i = 0; i < sizeof(g_pci_vendor_names) / sizeof(g_pci_vendor_names[0]); ++i) {
        if (g_pci_vendor_names[i].vendor_id == vendor_id) {
            return g_pci_vendor_names[i].vendor_name;
        }
    }
    return PCI_NAME_UNKNOWN_VENDOR;
}

static inline const char *pci_device_name(uint16_t vendor_id, uint16_t device_id)
{
    for (size_t i = 0; i < sizeof(g_pci_device_names) / sizeof(g_pci_device_names[0]); ++i) {
        if (g_pci_device_names[i].vendor_id == vendor_id &&
            g_pci_device_names[i].device_id == device_id) {
            return g_pci_device_names[i].device_name;
        }
    }
    return PCI_NAME_UNKNOWN_DEVICE;
}
