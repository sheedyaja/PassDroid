import sys
root=sys.argv[1]
def sub(path,a,b):
    p=root+'/'+path; s=open(p).read(); assert s.count(a)==1,(path,a[:60]); open(p,'w').write(s.replace(a,b))
A='drivers/gpu/drm/msm/adreno/a3xx_gpu.c'
# 1. No RPM request per GPU clock step: the vote stays at fast_rate while the GPU is powered.
sub(A,"""	struct a3xx_gpu *a3xx_gpu = to_a3xx_gpu(to_adreno_gpu(gpu));
	unsigned long freq = dev_pm_opp_get_freq(opp);
	u32 bw = Bps_to_icc(freq) * 8;
	bool up = freq > a3xx_gpu->bus_freq;

	if (up) {
		icc_set_bw(a3xx_gpu->icc_path, 0, bw);
		icc_set_bw(a3xx_gpu->ocmem_icc_path, 0, bw);
	}
	dev_pm_opp_set_rate(&gpu->pdev->dev, freq);
	if (!up) {
		icc_set_bw(a3xx_gpu->icc_path, 0, bw);
		icc_set_bw(a3xx_gpu->ocmem_icc_path, 0, bw);
	}
	a3xx_gpu->bus_freq = freq;
}""","""	/*
	 * Passport (boot 91): a bus vote per clock step flooded the RPM during video (devfreq steps many
	 * times a second); RPM requests timed out (-110) and the GPU and display stalled. Only the clock
	 * follows devfreq now; the bus vote is fixed while the GPU is powered (a3xx_pm_resume/suspend).
	 */
	dev_pm_opp_set_rate(&gpu->pdev->dev, dev_pm_opp_get_freq(opp));
}""")
# 2. Vote 0 while powered off, fast_rate vote again on power-up (at most one pair per autosuspend period).
sub(A,"""static int a3xx_pm_suspend(struct msm_gpu *gpu)
{""","""static int a3xx_pm_suspend_hw(struct msm_gpu *gpu);

/* Passport: no bus vote while the GPU is powered off (boot 88: the vote held the DDR bus at speed). */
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
	u32 bw = Bps_to_icc(gpu->fast_rate) * 8;

	icc_set_bw(a3xx_gpu->icc_path, 0, bw);
	icc_set_bw(a3xx_gpu->ocmem_icc_path, 0, bw);
	return msm_gpu_pm_resume(gpu);
}

static int a3xx_pm_suspend_hw(struct msm_gpu *gpu)
{""")
sub(A,"		.pm_resume = msm_gpu_pm_resume,\n","		.pm_resume = a3xx_pm_resume,\n")
M='drivers/gpu/drm/msm/disp/mdp5/mdp5_kms.c'
sub(M,"""static int mdp5_disable(struct mdp5_kms *mdp5_kms)
{""","""/*
 * Passport: drop the MDP bus vote only after MDP has been off for 2 s (screen really off). Dropping it at
 * every runtime suspend would send RPM requests between frames (see the a3xx note on RPM timeouts).
 */
static bool mdp5_icc_idle;
static void mdp5_icc_vote(void);
static void mdp5_icc_drop(struct work_struct *work)
{
	mdp5_icc_idle = true;
	mdp5_icc_vote();
}
static DECLARE_DELAYED_WORK(mdp5_icc_drop_work, mdp5_icc_drop);

static int mdp5_disable(struct mdp5_kms *mdp5_kms)
{""")
sub(M,"""	clk_disable_unprepare(mdp5_kms->lut_clk);

	return 0;
}""","""	clk_disable_unprepare(mdp5_kms->lut_clk);

	if (!mdp5_kms->enable_count)
		schedule_delayed_work(&mdp5_icc_drop_work, msecs_to_jiffies(2000));
	return 0;
}""")
sub(M,"""	mdp5_kms->enable_count++;

	clk_prepare_enable(mdp5_kms->ahb_clk);""","""	if (!mdp5_kms->enable_count++) {
		cancel_delayed_work_sync(&mdp5_icc_drop_work);
		if (mdp5_icc_idle) {
			mdp5_icc_idle = false;	/* bus vote before the clocks: no underrun on screen on */
			mdp5_icc_vote();
		}
	}

	clk_prepare_enable(mdp5_kms->ahb_clk);""")
sub(M,"""			icc_set_bw(mdp5_icc_paths[i], 0, MBps_to_icc(mdp5_bw_mbps));""","""			icc_set_bw(mdp5_icc_paths[i], 0, mdp5_icc_idle ? 0 : MBps_to_icc(mdp5_bw_mbps));""")
print("patched")
