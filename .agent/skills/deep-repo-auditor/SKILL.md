---
name: deep-repo-auditor
description: Evaluates open-source GitHub repositories, kernel forks, and driver projects for technical viability, license compatibility, and hardware support.
---
# Open-Source Porting Audit Protocol
1. **Distinguish Virtualization from Bare-Metal:** Explicitly reject any solution relying on Linux + KVM + QEMU (e.g., booting Windows inside Fedora L4T) when bare-metal porting is requested.
2. **Verify SoC Coverage:** When inspecting EDK2 or driver repos, verify whether `T210b01` (Mariko/Iowa) is explicitly supported in the `.dts` or `.dsc`/`.fdf` build files, rather than assuming `T210` (Erista) compatibility.
3. **Artifact Extraction:** Identify reusable C headers, register definitions, and initialization sequences from GPL/MIT-licensed Linux drivers (`drivers/soc/tegra/`, `drivers/gpu/drm/tegra/`) that can be documented for clean-room KMDF driver reimplementation.
