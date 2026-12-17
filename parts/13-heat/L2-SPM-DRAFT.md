# L2 SAW (cache power-down) draft: not applied, not built (Command Code study, 2026-12-17)

---

## Summary

Draft only — not applied, no build/run. It adds the missing `qcom,msm8974-saw2-v2.1-l2` match so `saw_l2` can bind, behind a default-off `msm8974_l2` param.

**Provenance.** Justified from this tree: compatible/reg from `qcom-msm8974.dtsi:388` (same L2 node in `qcom-msm8226.dtsi:413`); v2.1 core offsets and the 8974-cpu model (`spm_reg_8974_8084_cpu`, `spm_reg_offset_v2_1`); `cfg=0x14`, `dly=0x3c102800`, `pmic_data[1]=0x00030000` match the in-tree 8976 L2 entries. Second-hand/downstream: `pmic_data[0]=0x02030080` (8976 uses `0x03030080`), the L2 PMIC offsets `0x40/0x44` (inferred from the v2.3 table), and the missing RET/GDHS/PC sequences, start indices, `pmic-dly`, `avs-*` — recorded in `parts/13-heat/IDLE-POWER-CANDIDATES.md` §6 as downstream/amami values but not verifiable against msm-3.4/3.10 source here. `.seq` is left zero; with the param off, probe returns `-ENODEV` before any register write, so default runtime is identical to today (no bind).

**(a) Bind alone vs cluster idle.** Probe only loads sequence/control and leaves SPM_CTL in STBY/EN; the L2 state machine runs on the cluster-idle hardware handshake, and nothing in mainline selects an L2 mode: no driver parses `l2-cache`'s `qcom,saw` (only CPU `qcom,saw`: `spm.c:400`, `cpuidle-qcom-spm.c:127,194`); `PM_SLEEP_MODE_RET/PC` have no callers; `qcom_pm_collapse` passes `QCOM_SCM_CPU_PWR_DOWN_L2_ON` (`cpuidle-qcom-spm.c:51`). So binding alone does not enter retention/collapse (and gated off, does not even bind). To use it, `cpuidle-qcom-spm.c` needs last-CPU/cluster-idle logic: resolve `saw_l2` via `next-level-cache`→`qcom,saw` (mirror lines 127–146), and in/around `qcom_cpu_spc()` (lines 60–75) call `spm_set_low_power_mode(l2, PM_SLEEP_MODE_RET)` before `cpu_suspend` and back to STBY after wake. Full PC also needs `QCOM_SCM_CPU_PWR_DOWN_L2_OFF`, GIC/cache context save, MPM and CPU hotplug; amami hit a TZ L2_OFF resume hang (candidates doc §6, patches 0082/0084).

**(b) Risks / safe test.** Wrong or zero L2 seq/cfg/pmic can hang the SAW or force a PMIC/TZ reset when the cluster next idles; L2_OFF loses L2/GIC state and may not resume. The default-off param gives zero change until opted in. Only after real downstream seq/indices/pmic-dly/avs are ported: enable on a throwaway test boot with deadman/battery-pull recovery, try RET only (cache preserved), watch `rpm_master_stats` APSS shutdown count and cpuidle usage; never GDHS/PC/L2_OFF as the first step.

```diff
--- a/drivers/soc/qcom/spm.c
+++ b/drivers/soc/qcom/spm.c
@@ -39,6 +39,17 @@
 #define SPM_1_1_AVS_CTL_AVS_ENABLED	BIT(27)
 #define SPM_AVS_CTL_MAX_VLVL		GENMASK(22, 17)
 #define SPM_AVS_CTL_MIN_VLVL		GENMASK(15, 10)
 
+/*
+ * msm8974_l2: opt-in for the MSM8974 L2/APCS SAW (saw_l2, f9012000).
+ * Default off: the L2 RET/GDHS/PC sequences, start indices, pmic-dly and
+ * avs values are not in mainline, so without downstream data the L2 SAW
+ * must not bind. Toggle then rebind f9012000, or spm.msm8974_l2=1 on the
+ * kernel cmdline. Keep 0 until downstream msm-3.4/3.10 (amami 0072) L2
+ * data is ported and RET-only is tested.
+ */
+static bool msm8974_l2;
+module_param(msm8974_l2, bool, 0644);
+
 enum spm_reg {
 	SPM_REG_CFG,
 	SPM_REG_SPM_CTL,
@@ -205,6 +216,40 @@ static const struct spm_reg_data spm_reg_8974_8084_cpu  = {
 	.start_index[PM_SLEEP_MODE_SPC] = 3,
 };
 
+/* SAW2 v2.1 L2/APCS (saw_l2 @ f9012000): core offsets = per-CPU v2.1;
+ * PMIC_DATA 0x40/0x44 from the in-tree v2.3 L2 table (INFERRED on v2.1,
+ * confirm downstream). PMIC_DLY/AVS offsets are not in this tree. */
+static const u16 spm_reg_offset_v2_1_l2[SPM_REG_NR] = {
+	[SPM_REG_CFG]		= 0x08,
+	[SPM_REG_SPM_CTL]	= 0x30,
+	[SPM_REG_DLY]		= 0x34,
+	[SPM_REG_PMIC_DATA_0]	= 0x40,
+	[SPM_REG_PMIC_DATA_1]	= 0x44,
+	[SPM_REG_SEQ_ENTRY]	= 0x80,
+};
+
+/* MSM8974 L2 SAW; gated by msm8974_l2. cfg/dly/pmic per
+ * parts/13-heat/IDLE-POWER-CANDIDATES.md sec.6 (downstream/amami);
+ * 0x14/0x3c102800/0x00030000 also match in-tree 8976 L2. pmic_data[0]
+ * 0x02030080 (8976: 0x03030080), seq/indices/pmic-dly/avs are downstream
+ * msm-3.4/3.10 msm8974.dtsi (saw2-spm-cmd-ret/-gdhs/-pc, amami 0072).
+ * .seq stays zero until those bytes are ported. */
+static const struct spm_reg_data spm_reg_8974_l2 = {
+	.reg_offset = spm_reg_offset_v2_1_l2,
+	.spm_cfg = 0x14,
+	.spm_dly = 0x3c102800,
+	.pmic_data[0] = 0x02030080,
+	.pmic_data[1] = 0x00030000,
+	.start_index[PM_SLEEP_MODE_STBY] = 0,
+	/* FIXME downstream: .seq={cmd-ret,cmd-gdhs,cmd-pc};
+	 * start_index[PM_SLEEP_MODE_RET/SPC/PC] = byte offsets. */
+};
+
 /* SPM register data for 8226 */
 static const struct spm_reg_data spm_reg_8226_cpu  = {
 	.reg_offset = spm_reg_offset_v2_1,
@@ -488,6 +533,9 @@ static const struct of_device_id spm_match_table[] = {
 	{ .compatible = "qcom,msm8974-saw2-v2.1-cpu",
 	  .data = &spm_reg_8974_8084_cpu },
+	{ .compatible = "qcom,msm8974-saw2-v2.1-l2",
+	  .data = &spm_reg_8974_l2 },
 	{ .compatible = "qcom,msm8976-gold-saw2-v2.3-l2",
 	  .data = &spm_reg_8976_gold_l2 },
 	{ .compatible = "qcom,msm8976-silver-saw2-v2.3-l2",
@@ -524,6 +572,11 @@ static int spm_dev_probe(struct platform_device *pdev)
 		return -ENODEV;
 
 	drv->reg_data = match_id->data;
+	if (drv->reg_data == &spm_reg_8974_l2 && !msm8974_l2) {
+		dev_info(&pdev->dev,
+			 "msm8974 L2 SAW bind disabled (msm8974_l2=0)\n");
+		return -ENODEV;
+	}
 	drv->dev = &pdev->dev;
 	platform_set_drvdata(pdev, drv);
 
```

## Open questions

- **Missing downstream data (hard blocker for enabling):** the actual `qcom,saw2-spm-cmd-ret/-gdhs/-pc` bytes, their start indices, total length vs `seq[64]`, `saw2-pmic-dly`, and `saw2-avs-ctl/limit`. Not in this tree; `upstream/bb2droid/kernel/msm8960/patches/0072,0082,0084` are unrelated msm8960/Q20 SLIMbus and defconfig patches, not the amami L2 sequences. Source must be downstream msm-3.4/3.10 msm8974 SPM L2 data or postmarketos-amami `0072`.
- Confirm the v2.1 L2 PMIC register offsets `0x40/0x44` (inferred from v2.3) and `pmic_data[0]=0x02030080` high-byte SID against downstream before any enable.
- **Cluster-idle hook design:** where the last-CPU check lives in `cpuidle-qcom-spm.c`, and whether L2 RET needs the SCM flag changed from `L2_ON`. On Passport cpu0 is WFI-only (`cpu0_spc=0`) and the PMIC pet timer runs on cpu0, so true all-cores-down / `L2_OFF` may be unreachable until the cpu0 SPC/RPM-SMD issue and suspend deadman are solved; RET/GDHS via the cluster handshake is the intended first target.
- `qcom,msm8226-saw2-v2.1-l2` (`qcom-msm8226.dtsi:413`) has the same missing match but no L2 data; left untouched here.
- Param path when built-in (`QCOM_SPM=y` via `ARM_QCOM_SPM_CPUIDLE=y`): `/sys/module/spm/parameters/msm8974_l2`, or `spm.msm8974_l2=1` on the cmdline; a runtime toggle needs a rebind of `f9012000.power-manager`.
