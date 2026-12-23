// SPDX-License-Identifier: GPL-2.0-only
/*
 * GPU (G3D) frequency requests for Samsung Exynos 2100 through the ACPM
 * firmware. EXPERIMENTAL: a rate the GPU rail cannot carry hangs or corrupts.
 *
 * Loading sends nothing. One request per write to debugfs "set_khz", with the
 * same message as for the CPU clusters and clock id 11. The APM firmware is
 * expected to set PLL_G3D and the rail; the kernel writes neither.
 *
 * Panfrost does not know about this. Its devfreq must be pinned at 130000000
 * (min_freq) so that the shader mux stays on PLL_G3D, and the GPU must be
 * runtime active (power/control = on). Both are checked, neither is changed.
 *
 * The firmware programs the G3D switch divider and waits for it. Its input gate
 * belongs to Linux, which switches it off while the shaders run from PLL_G3D,
 * and the divider then stays busy for ever. The gate is held while this module
 * is loaded.
 * debugfs "div_test" shows the effect without the firmware.
 */

#include <dt-bindings/clock/samsung,exynos2100-cmu.h>
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/firmware/samsung/exynos-acpm-protocol.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_qos.h>
#include <linux/pm_runtime.h>
#include <linux/reboot.h>
#include <linux/seq_file.h>
#include <linux/suspend.h>
#include <linux/thermal.h>
#include <linux/units.h>

#define G3D_ACPM_ID		11
#define G3D_BOOT_KHZ		130000
#define G3D_TEMP_LIMIT_MC	70000

#define CMU_TOP_BASE		0x1a330000
#define CMU_TOP_SIZE		0x8000
#define PLL_LOCKTIME_PLL_G3D	0x0000
#define PLL_CON0_PLL_G3D	0x0100
#define PLL_CON3_PLL_G3D	0x010c
#define MUX_G3D_SHADER		0x1044
#define MUX_G3D_SWITCH		0x1108
#define DIV_G3D_SWITCH		0x1868
#define GATE_G3D_SWITCH		0x2074

#define CMU_BUSY		BIT(16)
#define CMU_AUTO_GATING		BIT(28)
#define GATE_CG_VAL		BIT(21)
#define GATE_MANUAL		BIT(20)
#define DIV_RATIO		GENMASK(2, 0)
#define PLL_ENABLE		BIT(31)
#define PLL_STABLE		BIT(29)

/* 82.875 and 94.7 MHz: both are GPU OPPs, safe even if the mux moves */
#define DIV_TEST_SLOWEST	7
#define DIV_TEST_OTHER		6
#define DIV_POLL_US		10
#define DIV_TIMEOUT_US		10000

/* PLL_CON3 of the PLL behind each input of the switch mux */
static const unsigned int switch_src_pll[] = {
	0x018c, 0x01cc, 0x020c, 0x024c, 0x028c,	/* shared0..4 */
	0x018c, 0x01cc, 0x02cc,			/* shared0/1/mif div2 */
};

/* S2MPS23 BUCK1 (vdd_g3d), over the ACPM PMIC service; non-EVT0 decode */
#define PMIC_CHAN		2
#define PMIC_TYPE		1
#define PMIC_SPEEDY		0
#define PMIC_B1M_OUT1		0x1e
#define BUCK_MIN_UV		300000
#define BUCK_STEP_UV		6250

/* Stock gpu_dvfs_table, ascending */
static const unsigned int g3d_table[] = {
	130000, 221000, 312000, 403000, 494000, 585000, 676000, 767000, 858000,
};

static unsigned int dvfs_chan;
module_param(dvfs_chan, uint, 0444);
MODULE_PARM_DESC(dvfs_chan, "ACPM channel for DVFS requests (default: 0)");

static unsigned int max_khz = 260000;
module_param(max_khz, uint, 0444);
MODULE_PARM_DESC(max_khz, "Highest rate set_khz accepts, kHz (default: 260000)");

static DEFINE_MUTEX(g3d_lock);	/* everything below */
static struct acpm_handle *acpm;
static struct device *g3d_dev;
static struct device *gpu_dev;
static void __iomem *cmu_top;
static struct dentry *g3d_dir;
static struct clk *gate_clk;	/* gout_cmu_g3d_switch */
static bool gate_held;		/* our enable reference on gate_clk */
static bool keep_gate;		/* unload after a failure: leave it on */
static char div_result[512] = "not run\n";
static unsigned int sent_khz;	/* last request, 0 before the first one */
static int last_ret;		/* what the last request returned */
static bool held;		/* a runtime PM reference on the GPU */
static bool failed;		/* a request or check failed: send nothing more */
static bool dying;		/* reboot or unload: no new requests */

/* PLL_G3D rate from its M/P/S in kHz, 0 if off or unlocked */
static unsigned int g3d_pll_khz(void)
{
	u32 con = readl(cmu_top + PLL_CON3_PLL_G3D);
	u32 m = (con >> 16) & 0x3ff, p = (con >> 8) & 0x3f, s = con & 0x7;

	if (!(con & BIT(31)) || !(con & BIT(29)) || !p)
		return 0;

	return 26000 * m / (p << s);
}

/* The PLL drives the shaders only with both muxes on it */
static bool g3d_mux_on_pll(void)
{
	return (readl(cmu_top + PLL_CON0_PLL_G3D) & BIT(4)) &&
	       !(readl(cmu_top + MUX_G3D_SHADER) & BIT(0));
}

/* Shader clock as configured in CMU_TOP, 0 if it does not come from PLL_G3D */
static unsigned int g3d_hw_khz(void)
{
	return g3d_mux_on_pll() ? g3d_pll_khz() : 0;
}

static int g3d_buck1(u8 *raw, unsigned int *uv)
{
	int ret;

	ret = acpm->ops->pmic.read_reg(acpm, PMIC_CHAN, PMIC_TYPE,
				       PMIC_B1M_OUT1, PMIC_SPEEDY, raw);
	if (!ret)
		*uv = BUCK_MIN_UV + *raw * BUCK_STEP_UV;

	return ret;
}

static bool g3d_gate_on(void)
{
	u32 gate = readl(cmu_top + GATE_G3D_SWITCH);

	/* CG_VAL only rules the gate in manual mode */
	return (gate & (GATE_CG_VAL | GATE_MANUAL | CMU_AUTO_GATING)) ==
	       (GATE_CG_VAL | GATE_MANUAL);
}

static bool g3d_pll_locked(unsigned int con3)
{
	u32 con = readl(cmu_top + con3);

	return (con & (PLL_ENABLE | PLL_STABLE)) == (PLL_ENABLE | PLL_STABLE);
}

/*
 * What the firmware is known or likely to wait on and Linux can have switched
 * off or left half done. Reads only.
 */
static int g3d_cmu_check(void)
{
	static const unsigned int busy_regs[] = {
		PLL_CON0_PLL_G3D, MUX_G3D_SHADER, MUX_G3D_SWITCH, DIV_G3D_SWITCH,
	};
	unsigned int i;
	u32 val;

	if (!gate_held || !g3d_gate_on()) {
		dev_err(g3d_dev, "G3D: switch gate not held on (held %d, reg 0x%08x)\n",
			gate_held, readl(cmu_top + GATE_G3D_SWITCH));
		return -EPERM;
	}
	for (i = 0; i < ARRAY_SIZE(busy_regs); i++) {
		val = readl(cmu_top + busy_regs[i]);
		if (val & CMU_BUSY) {
			dev_err(g3d_dev, "G3D: CMU_TOP 0x%04x busy (0x%08x)\n",
				busy_regs[i], val);
			return -EPERM;
		}
	}
	i = readl(cmu_top + MUX_G3D_SWITCH) & 0x7;
	if (!g3d_pll_locked(switch_src_pll[i])) {
		dev_err(g3d_dev, "G3D: PLL behind switch mux input %u is not locked\n",
			i);
		return -EPERM;
	}
	if (!g3d_pll_locked(PLL_CON3_PLL_G3D)) {
		dev_err(g3d_dev, "G3D: PLL_G3D is off or unlocked\n");
		return -EPERM;
	}

	return 0;
}

static int g3d_send(unsigned int khz)
{
	/* Also covers the restore, suspend, reboot and unload paths */
	last_ret = g3d_cmu_check();
	if (last_ret) {
		dev_err(g3d_dev, "G3D: %u kHz not sent\n", khz);
		return last_ret;
	}

	dev_info(g3d_dev, "G3D: requesting %u kHz (previous request %u)\n",
		 khz, sent_khz);

	last_ret = acpm->ops->dvfs.set_rate(acpm, dvfs_chan, G3D_ACPM_ID,
					    (unsigned long)khz * HZ_PER_KHZ);
	if (last_ret) {
		failed = true;
		dev_err(g3d_dev, "G3D: request failed (%d), giving up\n",
			last_ret);
		return last_ret;
	}
	sent_khz = khz;
	/* The reply is not known to mean that the switch has finished. */
	msleep(20);

	return 0;
}

static void g3d_put(void)
{
	if (held) {
		pm_runtime_put(gpu_dev);
		held = false;
	}
}

/*
 * Ask for the boot rate. Verified on the PLL alone: thermal cooling may have
 * moved the mux to the divider path, and the PLL must still be put back.
 * On failure the GPU stays powered.
 */
static int g3d_restore(void)
{
	unsigned int hw;
	int ret;

	ret = g3d_send(G3D_BOOT_KHZ);
	if (ret)
		return ret;

	hw = g3d_pll_khz();
	if (hw != G3D_BOOT_KHZ) {
		failed = true;
		dev_crit(g3d_dev, "G3D: restore FAILED, PLL reads %u kHz: reboot\n",
			 hw);
		return -EIO;
	}
	dev_info(g3d_dev, "G3D: PLL back at %u kHz\n", hw);
	g3d_put();

	return 0;
}

static int g3d_check_temp(void)
{
	struct thermal_zone_device *tz;
	int temp, ret;

	tz = thermal_zone_get_zone_by_name("gpu-thermal");
	if (IS_ERR(tz))
		return PTR_ERR(tz);
	ret = thermal_zone_get_temp(tz, &temp);
	if (ret)
		return ret;
	if (temp >= G3D_TEMP_LIMIT_MC) {
		dev_err(g3d_dev, "G3D: gpu-thermal at %d mC, not raising\n",
			temp);
		return -EBUSY;
	}

	return 0;
}

static int g3d_set(unsigned int khz)
{
	unsigned int hw, pll, uv_before, uv;
	bool took = false, up;
	u8 raw;
	int ret;

	lockdep_assert_held(&g3d_lock);

	if (dying)
		return -ESHUTDOWN;
	if (failed)
		return -EIO;

	ret = g3d_cmu_check();
	if (ret)
		return ret;

	/* The way down is always open, even with the mux moved by cooling. */
	if (khz == G3D_BOOT_KHZ && sent_khz && sent_khz != G3D_BOOT_KHZ)
		return g3d_restore();

	if (dev_pm_qos_read_value(gpu_dev, DEV_PM_QOS_MIN_FREQUENCY) <
	    G3D_BOOT_KHZ) {
		dev_err(g3d_dev, "G3D: set the GPU devfreq min_freq to 130000000 first\n");
		return -EBUSY;
	}

	/* Vendor sends no request to a powered-down GPU; neither do we. */
	if (!held) {
		if (pm_runtime_get_if_active(gpu_dev) <= 0) {
			dev_err(g3d_dev, "G3D: GPU not runtime active (power/control = on)\n");
			return -EAGAIN;
		}
		held = true;
		took = true;
	}

	hw = g3d_hw_khz();
	if (hw != (sent_khz ?: G3D_BOOT_KHZ)) {
		dev_err(g3d_dev, "G3D: shader clock reads %u kHz, expected %u: not sending\n",
			hw, sent_khz ?: G3D_BOOT_KHZ);
		ret = -ENODEV;
		goto refuse;
	}

	up = khz > hw;
	if (up) {
		ret = g3d_check_temp();
		if (ret)
			goto refuse;
	}

	ret = g3d_buck1(&raw, &uv_before);
	if (ret) {
		dev_err(g3d_dev, "G3D: cannot read BUCK1 (%d): not sending\n",
			ret);
		goto refuse;
	}
	dev_info(g3d_dev, "G3D: BUCK1 reg 0x%02x = %u uV before\n", raw,
		 uv_before);

	ret = g3d_send(khz);
	if (ret == -EPERM)
		goto refuse;	/* pre-check: nothing was sent */
	if (ret)
		return ret;	/* state unknown: stay powered */

	hw = g3d_hw_khz();
	pll = g3d_pll_khz();
	ret = g3d_buck1(&raw, &uv);
	dev_info(g3d_dev, "G3D: shader %u kHz, PLL %u kHz, BUCK1 %u uV (read %d)\n",
		 hw, pll, ret ? 0 : uv, ret);

	/* A raise must not come with a lower or unreadable rail. */
	if (hw != khz || (up && (ret || uv < uv_before))) {
		failed = true;
		dev_err(g3d_dev, "G3D: check of %u kHz failed, restoring %u, then giving up\n",
			khz, G3D_BOOT_KHZ);
		g3d_restore();
		return -EIO;
	}

	if (khz == G3D_BOOT_KHZ)
		g3d_put();

	return 0;

refuse:
	if (took)
		g3d_put();

	return ret;
}

static ssize_t set_khz_write(struct file *file, const char __user *buf,
			     size_t count, loff_t *ppos)
{
	unsigned int khz, i;
	int ret;

	ret = kstrtouint_from_user(buf, count, 10, &khz);
	if (ret)
		return ret;

	for (i = 0; i < ARRAY_SIZE(g3d_table); i++)
		if (g3d_table[i] == khz)
			break;
	if (i == ARRAY_SIZE(g3d_table) ||
	    (khz > max_khz && khz != G3D_BOOT_KHZ))
		return -EINVAL;

	guard(mutex)(&g3d_lock);
	ret = g3d_set(khz);

	return ret ?: count;
}

static const struct file_operations set_khz_fops = {
	.owner	= THIS_MODULE,
	.open	= simple_open,
	.write	= set_khz_write,
};

static int g3d_div_poll(u32 *val)
{
	return readl_poll_timeout(cmu_top + DIV_G3D_SWITCH, *val,
				  !(*val & CMU_BUSY), DIV_POLL_US,
				  DIV_TIMEOUT_US);
}

/* Write the ratio field alone and wait, bounded, for the busy bit */
static int g3d_div_write(const char *step, u32 ratio, int *len)
{
	u32 val = readl(cmu_top + DIV_G3D_SWITCH);
	int ret;

	writel((val & ~(CMU_BUSY | DIV_RATIO)) | ratio,
	       cmu_top + DIV_G3D_SWITCH);
	ret = g3d_div_poll(&val);
	*len += scnprintf(div_result + *len, sizeof(div_result) - *len,
			  "%s: ratio %u -> 0x%08x gate 0x%08x, busy %s\n",
			  step, ratio, val, readl(cmu_top + GATE_G3D_SWITCH),
			  ret ? "STUCK" : "cleared");

	return ret;
}

/*
 * Firmware-free reproduction: change the switch divider and back, first with
 * its input gate on, then with our reference dropped. The divider feeds only
 * input 1 of the shader mux, which must be on PLL_G3D (input 0).
 */
static int g3d_div_test(void)
{
	u32 val, orig, other;
	int len = 0, ret;

	lockdep_assert_held(&g3d_lock);

	if (dying)
		return -ESHUTDOWN;
	if (failed)
		return -EIO;
	if (sent_khz && sent_khz != G3D_BOOT_KHZ)
		return -EBUSY;
	ret = g3d_cmu_check();
	if (ret)
		return ret;
	if (dev_pm_qos_read_value(gpu_dev, DEV_PM_QOS_MIN_FREQUENCY) <
	    G3D_BOOT_KHZ || g3d_hw_khz() != G3D_BOOT_KHZ) {
		dev_err(g3d_dev, "G3D: div_test needs the GPU pinned at 130 MHz on PLL_G3D\n");
		return -EBUSY;
	}

	orig = readl(cmu_top + DIV_G3D_SWITCH) & DIV_RATIO;
	other = orig == DIV_TEST_SLOWEST ? DIV_TEST_OTHER : DIV_TEST_SLOWEST;
	dev_info(g3d_dev, "G3D: div_test, divider ratio field %u\n", orig);

	ret = g3d_div_write("gate on, change", other, &len);
	ret |= g3d_div_write("gate on, restore", orig, &len);
	if (ret)
		goto verify;	/* never gate a divider that is already stuck */

	clk_disable(gate_clk);
	gate_held = false;
	if (readl(cmu_top + GATE_G3D_SWITCH) & GATE_CG_VAL) {
		len += scnprintf(div_result + len, sizeof(div_result) - len,
				 "released: gate stays on (another user), inconclusive\n");
	} else {
		g3d_div_write("gate off, change", other, &len);
	}

	/* Single way out of the released state: gate on, then restore */
	ret = clk_enable(gate_clk);
	if (!ret) {
		gate_held = true;
		ret = g3d_div_poll(&val);
		len += scnprintf(div_result + len, sizeof(div_result) - len,
				 "gate back on: 0x%08x, busy %s\n", val,
				 ret ? "STUCK" : "cleared");
	}
	/* Written even if the above failed */
	ret |= g3d_div_write("restore", orig, &len);

verify:
	val = readl(cmu_top + DIV_G3D_SWITCH);
	if (ret || !gate_held || !g3d_gate_on() || (val & CMU_BUSY) ||
	    (val & DIV_RATIO) != orig) {
		failed = true;
		dev_crit(g3d_dev, "G3D: div_test left the divider wrong (0x%08x, was %u): reboot\n",
			 val, orig);
		ret = -EIO;
	}
	scnprintf(div_result + len, sizeof(div_result) - len, "result: %s\n",
		  ret ? "FAILED, reboot" : "divider restored");
	dev_info(g3d_dev, "G3D: div_test:\n%s", div_result);

	return ret ? -EIO : 0;
}

static ssize_t div_test_write(struct file *file, const char __user *buf,
			      size_t count, loff_t *ppos)
{
	unsigned int run;
	int ret;

	ret = kstrtouint_from_user(buf, count, 10, &run);
	if (ret)
		return ret;
	if (run != 1)
		return -EINVAL;

	guard(mutex)(&g3d_lock);
	ret = g3d_div_test();

	return ret ?: count;
}

static ssize_t div_test_read(struct file *file, char __user *buf,
			     size_t count, loff_t *ppos)
{
	guard(mutex)(&g3d_lock);

	return simple_read_from_buffer(buf, count, ppos, div_result,
				       strlen(div_result));
}

static const struct file_operations div_test_fops = {
	.owner	= THIS_MODULE,
	.open	= simple_open,
	.read	= div_test_read,
	.write	= div_test_write,
};

static void g3d_show_regs(struct seq_file *s)
{
	static const struct {
		const char *name;
		unsigned int off;
	} regs[] = {
		{ "switch_gate", GATE_G3D_SWITCH },
		{ "switch_div", DIV_G3D_SWITCH },
		{ "switch_mux", MUX_G3D_SWITCH },
		{ "shader_mux", MUX_G3D_SHADER },
		{ "pll_con0", PLL_CON0_PLL_G3D },
		{ "pll_con3", PLL_CON3_PLL_G3D },
		{ "pll_locktime", PLL_LOCKTIME_PLL_G3D },
	};
	unsigned int i;
	u32 val;

	for (i = 0; i < ARRAY_SIZE(regs); i++) {
		val = readl(cmu_top + regs[i].off);
		seq_printf(s, "%s: 0x%08x (bit16 %u, bit28 %u)\n", regs[i].name,
			   val, !!(val & CMU_BUSY), !!(val & CMU_AUTO_GATING));
	}
	val = readl(cmu_top + GATE_G3D_SWITCH);
	seq_printf(s, "gate_held: %d\ngate_cg_val: %u\ngate_manual: %u\ngate_auto: %u\n",
		   gate_held, !!(val & GATE_CG_VAL), !!(val & GATE_MANUAL),
		   !!(val & CMU_AUTO_GATING));
	seq_printf(s, "switch_div_busy: %u\n",
		   !!(readl(cmu_top + DIV_G3D_SWITCH) & CMU_BUSY));
	for (i = 0; i < 5; i++)
		seq_printf(s, "shared%u_pll_con3: 0x%08x\n", i,
			   readl(cmu_top + switch_src_pll[i]));
	seq_printf(s, "shared_mif_pll_con3: 0x%08x\n",
		   readl(cmu_top + switch_src_pll[7]));
}

/* Register reads only: safe after the firmware has stopped answering */
static int regs_show(struct seq_file *s, void *unused)
{
	guard(mutex)(&g3d_lock);
	g3d_show_regs(s);

	return 0;
}
DEFINE_SHOW_ATTRIBUTE(regs);

/* Sends one FREQ_GET unless failed; everything else is register reads */
static int get_show(struct seq_file *s, void *unused)
{
	unsigned long fw;

	guard(mutex)(&g3d_lock);

	fw = failed ? 0 :
	     acpm->ops->dvfs.get_rate(acpm, dvfs_chan, G3D_ACPM_ID);

	seq_printf(s, "requested_khz: %u\n", sent_khz);
	seq_printf(s, "request_result: %d\n", last_ret);
	seq_printf(s, "fw_freq_get_khz: %lu (may be the stale boot value; 0: no answer)\n",
		   fw / HZ_PER_KHZ);
	seq_printf(s, "measured_shader_khz: %u (0: not from PLL_G3D)\n",
		   g3d_hw_khz());
	seq_printf(s, "pll_g3d_khz: %u\n", g3d_pll_khz());
	g3d_show_regs(s);
	seq_printf(s, "gpu_held: %d\nfailed: %d\nmax_khz: %u\n", held, failed,
		   max_khz);

	return 0;
}
DEFINE_SHOW_ATTRIBUTE(get);

/* Sends one PMIC register read */
static int buck1_show(struct seq_file *s, void *unused)
{
	unsigned int uv;
	u8 raw;
	int ret;

	guard(mutex)(&g3d_lock);

	ret = g3d_buck1(&raw, &uv);
	if (ret)
		return ret;
	seq_printf(s, "reg 0x%02x = %u uV\n", raw, uv);

	return 0;
}
DEFINE_SHOW_ATTRIBUTE(buck1);

/* Before reboot, suspend or unload: back to the boot rate */
static void g3d_quiesce(void)
{
	lockdep_assert_held(&g3d_lock);

	if (sent_khz && sent_khz != G3D_BOOT_KHZ && !failed)
		g3d_restore();
}

static int g3d_reboot_notify(struct notifier_block *nb, unsigned long event,
			     void *data)
{
	guard(mutex)(&g3d_lock);
	g3d_quiesce();
	dying = true;

	return NOTIFY_OK;
}

static struct notifier_block g3d_reboot_nb = {
	.notifier_call = g3d_reboot_notify,
};

static int g3d_pm_notify(struct notifier_block *nb, unsigned long event,
			 void *data)
{
	if (event == PM_SUSPEND_PREPARE || event == PM_HIBERNATION_PREPARE) {
		guard(mutex)(&g3d_lock);
		g3d_quiesce();
	}

	return NOTIFY_OK;
}

static struct notifier_block g3d_pm_nb = {
	.notifier_call = g3d_pm_notify,
};

static void g3d_put_gpu(void *dev)
{
	put_device(dev);
}

static struct clk *g3d_get_clk(struct device_node *np, unsigned int id)
{
	struct of_phandle_args spec = {
		.np = np,
		.args_count = 1,
		.args = { id },
	};

	return of_clk_get_from_provider(&spec);
}

static void g3d_release_gate(void *unused)
{
	/* A firmware that stopped half way must not lose its clock */
	if (!keep_gate) {
		if (gate_held)
			clk_disable(gate_clk);
		clk_unprepare(gate_clk);
	}
	gate_held = false;
	clk_put(gate_clk);
}

static int g3d_hold_gate(struct device *dev)
{
	struct device_node *np;
	int ret;

	np = of_find_compatible_node(NULL, NULL, "samsung,exynos2100-cmu-top");
	if (!np)
		return -ENODEV;
	gate_clk = g3d_get_clk(np, CLK_GOUT_CMU_G3D_SWITCH);
	of_node_put(np);
	if (IS_ERR(gate_clk))
		return dev_err_probe(dev, PTR_ERR(gate_clk),
				     "failed to get the switch gate\n");

	ret = clk_prepare_enable(gate_clk);
	if (ret) {
		clk_put(gate_clk);
		return dev_err_probe(dev, ret,
				     "failed to enable the switch gate\n");
	}
	gate_held = true;
	keep_gate = false;

	return devm_add_action_or_reset(dev, g3d_release_gate, NULL);
}

static int g3d_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct platform_device *gpu;
	struct device_node *np;
	int ret;

	np = of_find_compatible_node(NULL, NULL, "samsung,exynos2100-acpm-ipc");
	if (!np)
		return -ENODEV;
	acpm = devm_acpm_get_by_node(dev, np);
	of_node_put(np);
	if (IS_ERR(acpm))
		return dev_err_probe(dev, PTR_ERR(acpm),
				     "failed to get ACPM handle\n");

	np = of_find_compatible_node(NULL, NULL, "samsung,exynos2100-mali");
	if (!np)
		return -ENODEV;
	gpu = of_find_device_by_node(np);
	of_node_put(np);
	if (!gpu)
		return -ENODEV;
	gpu_dev = &gpu->dev;
	ret = devm_add_action_or_reset(dev, g3d_put_gpu, gpu_dev);
	if (ret)
		return ret;

	cmu_top = devm_ioremap(dev, CMU_TOP_BASE, CMU_TOP_SIZE);
	if (!cmu_top)
		return -ENOMEM;

	g3d_dev = dev;

	ret = g3d_hold_gate(dev);
	if (ret)
		return ret;

	ret = register_reboot_notifier(&g3d_reboot_nb);
	if (ret)
		return ret;
	ret = register_pm_notifier(&g3d_pm_nb);
	if (ret) {
		unregister_reboot_notifier(&g3d_reboot_nb);
		return ret;
	}

	g3d_dir = debugfs_create_dir("exynos2100-acpm-g3d", NULL);
	debugfs_create_file("set_khz", 0200, g3d_dir, NULL, &set_khz_fops);
	debugfs_create_file("get", 0400, g3d_dir, NULL, &get_fops);
	debugfs_create_file("buck1", 0400, g3d_dir, NULL, &buck1_fops);
	debugfs_create_file("regs", 0400, g3d_dir, NULL, &regs_fops);
	debugfs_create_file("div_test", 0600, g3d_dir, NULL, &div_test_fops);

	dev_info(dev, "loaded, nothing requested (max_khz %u, switch gate 0x%08x)\n",
		 max_khz, readl(cmu_top + GATE_G3D_SWITCH));

	return 0;
}

static void g3d_remove(struct platform_device *pdev)
{
	debugfs_remove_recursive(g3d_dir);
	unregister_pm_notifier(&g3d_pm_nb);
	unregister_reboot_notifier(&g3d_reboot_nb);

	guard(mutex)(&g3d_lock);
	g3d_quiesce();
	/* Only still held after a failure, which the log has reported. */
	g3d_put();
	keep_gate = failed || (sent_khz && sent_khz != G3D_BOOT_KHZ);
	if (keep_gate)
		dev_crit(g3d_dev, "G3D: leaving the switch gate on: reboot\n");
}

static struct platform_driver g3d_platdrv = {
	.probe	= g3d_probe,
	.remove	= g3d_remove,
	.driver	= {
		.name = "exynos2100-acpm-g3d",
	},
};

static struct platform_device *g3d_pdev;

static int __init g3d_module_init(void)
{
	int ret;

	if (!of_machine_is_compatible("samsung,exynos2100"))
		return -ENODEV;

	ret = platform_driver_register(&g3d_platdrv);
	if (ret)
		return ret;

	g3d_pdev = platform_device_register_simple("exynos2100-acpm-g3d",
						   PLATFORM_DEVID_NONE, NULL, 0);
	if (IS_ERR(g3d_pdev)) {
		platform_driver_unregister(&g3d_platdrv);
		return PTR_ERR(g3d_pdev);
	}

	return 0;
}
module_init(g3d_module_init);

static void __exit g3d_module_exit(void)
{
	platform_device_unregister(g3d_pdev);
	platform_driver_unregister(&g3d_platdrv);
}
module_exit(g3d_module_exit);

MODULE_DESCRIPTION("Samsung Exynos 2100 ACPM GPU frequency requests (experimental)");
MODULE_LICENSE("GPL");
