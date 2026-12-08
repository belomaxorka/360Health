#include <string.h>

#include "health.h"
#include "kx.h"
#include "xsdk/log.h"

const char *grade_name(Grade grade)
{
	switch (grade) {
	case GRADE_GOOD: return "GOOD";
	case GRADE_CAUTION: return "CAUTION";
	case GRADE_BAD: return "BAD";
	default: return "UNKNOWN";
	}
}

Grade grade_worst(Grade a, Grade b)
{
	return a > b ? a : b;
}

void system_read(SystemInfo *info)
{
	memset(info, 0, sizeof *info);
	info->tray = 1;
	if (kx.krnl_version) {
		info->kernel_known = true;
		info->kernel_major = kx.krnl_version->major;
		info->kernel_minor = kx.krnl_version->minor;
		info->kernel_build = kx.krnl_version->build;
		info->kernel_qfe = kx.krnl_version->qfe;
		xsdk_log_write("system: kernel 2.0.%u.%u (major %u, minor %u)", info->kernel_build, info->kernel_qfe,
			info->kernel_major, info->kernel_minor);
	}
	if (kx.hardware_info) {
		info->hardware_known = true;
		info->hardware_flags = kx.hardware_info->flags;
		info->cpus = kx.hardware_info->number_of_processors;
		info->pci_bridge_revision = kx.hardware_info->pci_bridge_revision_id;
		xsdk_log_write("system: hardware flags 0x%08X, CPUs %u, PCI bridge rev 0x%02X", (unsigned)info->hardware_flags,
			info->cpus, info->pci_bridge_revision);
		kx_log_hex(kx.hardware_info, sizeof *kx.hardware_info);
	}
	smc_read_system(info);
}
