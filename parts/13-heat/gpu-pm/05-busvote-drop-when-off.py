import sys
root=sys.argv[1]
def sub(path,a,b):
    p=root+'/'+path; s=open(p).read(); assert s.count(a)==1,(path,a[:60]); open(p,'w').write(s.replace(a,b))
A='drivers/gpu/drm/msm/adreno/a3xx_gpu.c'
# set_freq: no bus vote while the GPU is powered off; the resume restores it.
sub(A,"""	bool up = freq > a3xx_gpu->bus_freq;

	if (up) {""","""	bool up = freq > a3xx_gpu->bus_freq;

	if (suspended) {	/* Passport: powered off, keep the vote at 0 (a3xx_pm_resume restores it) */
		dev_pm_opp_set_rate(&gpu->pdev->dev, freq);
		a3xx_gpu->bus_freq = freq;
		return;
	}
	if (up) {""")
sub(A,"""static int a3xx_pm_suspend(struct msm_gpu *gpu)
{""","""static int a3xx_pm_suspend_hw(struct msm_gpu *gpu);

/*
 * Passport: drop both bus votes while the GPU is powered off. The last devfreq step before a runtime
 * suspend often leaves the 578 MHz vote (4.6 GB/s), which held the DDR bus at full speed while the GPU
 * was off (boot 88: -27 mA at screen-off idle with the vote lowered).
 */
static int a3xx_pm_suspend(struct msm_gpu *gpu)
{
	struct a3xx_gpu *a3xx_gpu = to_a3xx_gpu(to_adreno_gpu(gpu));
	int ret = a3xx_pm_suspend_hw(gpu);

	if (!ret) {
		icc_set_bw(a3xx_gpu->icc_path, 0, 0);
		icc_set_bw(a3xx_gpu->ocmem_icc_path, 0, 0);
	}
	return ret;
}

static int a3xx_pm_resume(struct msm_gpu *gpu)
{
	struct a3xx_gpu *a3xx_gpu = to_a3xx_gpu(to_adreno_gpu(gpu));
	u32 bw = Bps_to_icc(a3xx_gpu->bus_freq) * 8;

	icc_set_bw(a3xx_gpu->icc_path, 0, bw);
	icc_set_bw(a3xx_gpu->ocmem_icc_path, 0, bw);
	return msm_gpu_pm_resume(gpu);
}

static int a3xx_pm_suspend_hw(struct msm_gpu *gpu)
{""")
sub(A,"		.pm_resume = msm_gpu_pm_resume,\n","		.pm_resume = a3xx_pm_resume,\n")
M='drivers/gpu/drm/msm/disp/mdp5/mdp5_kms.c'
sub(M,"""static unsigned int mdp5_bw_mbps = 6400;

static void mdp5_icc_vote(void)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(mdp5_icc_paths); i++)
		if (!IS_ERR_OR_NULL(mdp5_icc_paths[i]))
			icc_set_bw(mdp5_icc_paths[i], 0, MBps_to_icc(mdp5_bw_mbps));
}""","""static unsigned int mdp5_bw_mbps = 6400;

static void mdp5_icc_vote(void)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(mdp5_icc_paths); i++)
		if (!IS_ERR_OR_NULL(mdp5_icc_paths[i]))
			icc_set_bw(mdp5_icc_paths[i], 0, mdp5_icc_idle ? 0 : MBps_to_icc(mdp5_bw_mbps));
}""")
sub(M,"""	clk_disable_unprepare(mdp5_kms->lut_clk);

	return 0;
}""","""	clk_disable_unprepare(mdp5_kms->lut_clk);

	if (!mdp5_kms->enable_count) {
		mdp5_icc_idle = true;
		mdp5_icc_vote();
	}
	return 0;
}""")
sub(M,"""	mdp5_kms->enable_count++;

	clk_prepare_enable(mdp5_kms->ahb_clk);""","""	if (!mdp5_kms->enable_count++ && mdp5_icc_idle) {
		mdp5_icc_idle = false;	/* bus vote before the clocks: no underrun on screen on */
		mdp5_icc_vote();
	}

	clk_prepare_enable(mdp5_kms->ahb_clk);""")
sub(M,"""static int mdp5_disable(struct mdp5_kms *mdp5_kms)
{""","""/* Passport: true while MDP is runtime suspended (screen off): vote 0 (boot 88: -24 mA at idle). */
static bool mdp5_icc_idle;
static void mdp5_icc_vote(void);

static int mdp5_disable(struct mdp5_kms *mdp5_kms)
{""")
print("patched")
