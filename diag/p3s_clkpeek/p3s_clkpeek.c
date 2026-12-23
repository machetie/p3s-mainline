// SPDX-License-Identifier: GPL-2.0-only
/*
 * Read-only look at the Exynos 2100 memory clock. One debugfs file per value,
 * one 32-bit register read per file read. Loading the module touches nothing.
 * The acpm_* files send one "get rate" request to the firmware each.
 */

#include <linux/debugfs.h>
#include <linux/firmware/samsung/exynos-acpm-protocol.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/seq_file.h>

struct peek {
	const char *name;
	phys_addr_t addr;
	bool pll;
};

static const struct peek peeks[] = {
	/* CMU_TOP: the running kernel's clock driver already reads this one */
	{ "top_shared_mif_pll", 0x1a3302cc, true },
	{ "mif_mux",		0x1c000600, false },
	{ "mif_pll_main",	0x1c00010c, true },
	{ "mif_pll_sub",	0x1c00014c, true },
};

static int reg_show(struct seq_file *s, void *unused)
{
	const struct peek *p = s->private;
	void __iomem *va = ioremap(p->addr, 4);
	u32 v, m, pdiv, sdiv;

	if (!va)
		return -ENOMEM;
	v = readl(va);
	iounmap(va);

	seq_printf(s, "%pa = 0x%08x", &p->addr, v);
	if (p->pll) {
		m = (v >> 16) & 0x3ff;
		pdiv = (v >> 8) & 0x3f;
		sdiv = v & 0x7;
		seq_printf(s, " enable %u stable %u M %u P %u S %u",
			   v >> 31, (v >> 29) & 1, m, pdiv, sdiv);
		if (pdiv)	/* 26 MHz reference; MIF PLLs: MIF = PLL / 2 */
			seq_printf(s, " 26000*M/(P<<S) = %u kHz",
				   26000 * m / (pdiv << sdiv));
	} else {
		seq_printf(s, " select %u (0 osc, 1 switch, 2 main, 3 sub)",
			   (v >> 4) & 3);
	}
	seq_putc(s, '\n');

	return 0;
}
DEFINE_SHOW_ATTRIBUTE(reg);

static struct acpm_handle *acpm;
static struct platform_device *pdev;
static struct dentry *dir;

static int acpm_show(struct seq_file *s, void *unused)
{
	unsigned int id = (uintptr_t)s->private;

	seq_printf(s, "id %u: %lu Hz (0 = request failed)\n", id,
		   acpm->ops->dvfs.get_rate(acpm, 0, id));

	return 0;
}
DEFINE_SHOW_ATTRIBUTE(acpm);

static int __init peek_init(void)
{
	struct device_node *np;
	unsigned int i;

	if (!of_machine_is_compatible("samsung,exynos2100"))
		return -ENODEV;

	pdev = platform_device_register_simple("p3s-clkpeek",
					       PLATFORM_DEVID_NONE, NULL, 0);
	if (IS_ERR(pdev))
		return PTR_ERR(pdev);

	dir = debugfs_create_dir("p3s_clkpeek", NULL);
	for (i = 0; i < ARRAY_SIZE(peeks); i++)
		debugfs_create_file(peeks[i].name, 0400, dir,
				    (void *)&peeks[i], &reg_fops);

	np = of_find_compatible_node(NULL, NULL, "samsung,exynos2100-acpm-ipc");
	if (np) {
		acpm = devm_acpm_get_by_node(&pdev->dev, np);
		of_node_put(np);
		if (!IS_ERR(acpm)) {
			debugfs_create_file("acpm_mif", 0400, dir, (void *)0,
					    &acpm_fops);
			debugfs_create_file("acpm_int", 0400, dir, (void *)1,
					    &acpm_fops);
		}
	}

	return 0;
}
module_init(peek_init);

static void __exit peek_exit(void)
{
	debugfs_remove_recursive(dir);
	platform_device_unregister(pdev);
}
module_exit(peek_exit);

MODULE_DESCRIPTION("Read-only Exynos 2100 memory clock probe");
MODULE_LICENSE("GPL");
