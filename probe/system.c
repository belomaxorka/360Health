#include "kx.h"
#include "report.h"

void probe_system(void)
{
	if (kx.krnl_version)
		report("Kernel: 2.0.%u.%u (major %u, minor %u)", kx.krnl_version->build, kx.krnl_version->qfe,
			kx.krnl_version->major, kx.krnl_version->minor);
	else
		report("Kernel: version unknown");
	if (kx.hardware_info) {
		report("Hardware: flags 0x%08X, CPUs %u, PCI bridge rev 0x%02X", (unsigned)kx.hardware_info->flags,
			kx.hardware_info->number_of_processors, kx.hardware_info->pci_bridge_revision_id);
		report_hex(kx.hardware_info, sizeof *kx.hardware_info);
	}
}
