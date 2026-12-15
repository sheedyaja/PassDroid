# SPDX-License-Identifier: GPL-2.0
# patch-camss.py DIR: add msm8974 to a copy of the Linux 7.3.8 camss driver.
# Port of postmarketos-amami patches 0085 (msm8974 resources), 0097 (qcom,hs-settle-ns),
# 0099 (CSID/VFE clocks for 16-bit paths), 0115 (contiguous buffers without an IOMMU, but WITH a
# kernel mapping: amami's DMA_ATTR_NO_KERNEL_MAPPING needs their dma-direct core fix 0118, which a
# module cannot carry) and 0116 (RDI write masters line-based, limited to msm8974 here).
# Each replacement must match exactly once, or the script stops.
import sys, os

D = sys.argv[1]


def edit(name, pairs):
    p = os.path.join(D, name)
    s = open(p).read()
    for a, b in pairs:
        n = s.count(a)
        if n != 1:
            sys.exit(f"{name}: expected 1 match, found {n}: {a[:70]!r}")
        s = s.replace(a, b)
    open(p, "w").write(s)


RES_8X74 = r'''
/*
 * msm8974 (port of postmarketos-amami 0085): 8x16-generation IP (2-phase CSIPHY with a clock
 * mux, CSID 4.1, VFE 4.1 ops) with 8x96 topology (3 CSIPHY, 4 CSID, 4 ISPIF lines, 2 VFE).
 * Base 0xfda00000. No GCC "ahb" clock on this SoC.
 */
static const struct camss_subdev_resources csiphy_res_8x74[] = {
	{
		.regulators = {},
		.clock = { "top_ahb", "ispif_ahb", "csiphy0_timer" },
		.clock_rate = { { 0 }, { 0 }, { 100000000, 200000000 } },
		.reg = { "csiphy0", "csiphy0_clk_mux" },
		.interrupt = { "csiphy0" },
		.csiphy = { .id = 0, .hw_ops = &csiphy_ops_2ph_1_0, .formats = &csiphy_formats_8x16 }
	},
	{
		.regulators = {},
		.clock = { "top_ahb", "ispif_ahb", "csiphy1_timer" },
		.clock_rate = { { 0 }, { 0 }, { 100000000, 200000000 } },
		.reg = { "csiphy1", "csiphy1_clk_mux" },
		.interrupt = { "csiphy1" },
		.csiphy = { .id = 1, .hw_ops = &csiphy_ops_2ph_1_0, .formats = &csiphy_formats_8x16 }
	},
	{
		.regulators = {},
		.clock = { "top_ahb", "ispif_ahb", "csiphy2_timer" },
		.clock_rate = { { 0 }, { 0 }, { 100000000, 200000000 } },
		.reg = { "csiphy2", "csiphy2_clk_mux" },
		.interrupt = { "csiphy2" },
		.csiphy = { .id = 2, .hw_ops = &csiphy_ops_2ph_1_0, .formats = &csiphy_formats_8x16 }
	},
};

#define CSID_8X74(n) {								\
		.regulators = { { .supply = "vdda", .init_load_uA = 40000 } },	\
		.clock = { "top_ahb", "ispif_ahb", "csi" #n "_ahb", "csi" #n,	\
			   "csi" #n "_phy", "csi" #n "_pix", "csi" #n "_rdi" },	\
		.clock_rate = { { 0 }, { 0 }, { 0 }, { 100000000, 200000000 },	\
				{ 0 }, { 0 }, { 0 } },				\
		.reg = { "csid" #n },						\
		.interrupt = { "csid" #n },					\
		.csid = { .hw_ops = &csid_ops_4_1,				\
			  .parent_dev_ops = &vfe_parent_dev_ops,		\
			  .formats = &csid_formats_4_1 }			\
	}

static const struct camss_subdev_resources csid_res_8x74[] = {
	CSID_8X74(0), CSID_8X74(1), CSID_8X74(2), CSID_8X74(3),
};

static const struct camss_subdev_resources ispif_res_8x74 = {
	.clock = { "top_ahb", "ispif_ahb",
		   "csi0", "csi0_pix", "csi0_rdi",
		   "csi1", "csi1_pix", "csi1_rdi",
		   "csi2", "csi2_pix", "csi2_rdi",
		   "csi3", "csi3_pix", "csi3_rdi" },
	.clock_for_reset = { "vfe0", "csi_vfe0", "vfe1", "csi_vfe1" },
	.reg = { "ispif", "csi_clk_mux" },
	.interrupt = { "ispif" },
};

/* VFE rates stop at 400 MHz: 465 MHz needs MMPLL3, not in vfe0/1_clk_src's parent map. */
#define VFE_8X74(n) {								\
		.regulators = {},						\
		.clock = { "top_ahb", "vfe" #n, "csi_vfe" #n, "vfe_ahb", "vfe_axi" }, \
		.clock_rate = { { 0 },						\
				{ 37500000, 50000000, 60000000, 80000000,	\
				  100000000, 109090000, 133330000, 200000000,	\
				  228570000, 266670000, 320000000, 400000000 },	\
				{ 0 }, { 0 }, { 0 } },				\
		.reg = { "vfe" #n },						\
		.interrupt = { "vfe" #n },					\
		.vfe = { .line_num = 3, .hw_ops = &vfe_ops_4_1,		\
			 .formats_rdi = &vfe_formats_rdi_8x16,			\
			 .formats_pix = &vfe_formats_pix_8x16 }		\
	}

static const struct camss_subdev_resources vfe_res_8x74[] = {
	VFE_8X74(0), VFE_8X74(1),
};

static const struct camss_subdev_resources csiphy_res_8x39[] = {'''

edit("camss.h", [("\tCAMSS_8x53,\n", "\tCAMSS_8x53,\n\tCAMSS_8x74,\n")])

edit("camss.c", [
    ("\nstatic const struct camss_subdev_resources csiphy_res_8x39[] = {", RES_8X74),
    ("    camss->res->version == CAMSS_8x53 ||\n\t    camss->res->version == CAMSS_8x96) {\n\t\tcamss->ispif",
     "    camss->res->version == CAMSS_8x53 ||\n\t    camss->res->version == CAMSS_8x74 ||\n\t    camss->res->version == CAMSS_8x96) {\n\t\tcamss->ispif"),
    ("static const struct camss_resources msm8939_resources = {",
     "static const struct camss_resources msm8974_resources = {\n"
     "\t.version = CAMSS_8x74,\n\t.csiphy_res = csiphy_res_8x74,\n\t.csid_res = csid_res_8x74,\n"
     "\t.ispif_res = &ispif_res_8x74,\n\t.vfe_res = vfe_res_8x74,\n"
     "\t.csiphy_num = ARRAY_SIZE(csiphy_res_8x74),\n\t.csid_num = ARRAY_SIZE(csid_res_8x74),\n"
     "\t.vfe_num = ARRAY_SIZE(vfe_res_8x74),\n};\n\n"
     "static const struct camss_resources msm8939_resources = {"),
    ('\t{ .compatible = "qcom,msm8916-camss", .data = &msm8916_resources },\n',
     '\t{ .compatible = "qcom,msm8916-camss", .data = &msm8916_resources },\n'
     '\t{ .compatible = "qcom,msm8974-camss", .data = &msm8974_resources },\n'),
    # 0097: the board may give the CSIPHY HS settle time
    ("\t\tlncfg->data[i].pol = mipi_csi2->lane_polarities[i + 1];\n\t}\n\n\treturn 0;\n}\n",
     "\t\tlncfg->data[i].pol = mipi_csi2->lane_polarities[i + 1];\n\t}\n\n"
     "\t/* Some sensors need a much shorter HS settle than the D-PHY formula gives */\n"
     "\tfwnode_property_read_u32(ep, \"qcom,hs-settle-ns\",\n"
     "\t\t\t\t &csd->interface.csi2.hs_settle_ns);\n\n\treturn 0;\n}\n"),
])

edit("camss-csiphy.h", [("struct csiphy_csi2_cfg {\n\tstruct csiphy_lanes_cfg lane_cfg;\n};",
                         "struct csiphy_csi2_cfg {\n\tstruct csiphy_lanes_cfg lane_cfg;\n\tu32 hs_settle_ns;\n};")])

edit("camss-csiphy-2ph-1-0.c", [(
    "\tsettle_cnt = csiphy_settle_cnt_calc(link_freq, csiphy->timer_clk_rate);\n",
    "\tif (cfg->csi2->hs_settle_ns) {\n"
    "\t\tu32 period_ps = div_u64(1000000000000LL, csiphy->timer_clk_rate);\n"
    "\t\tu32 ticks = DIV_ROUND_UP(cfg->csi2->hs_settle_ns * 1000, period_ps);\n\n"
    "\t\tsettle_cnt = ticks ? ticks - 1 : 0;\n"
    "\t} else {\n"
    "\t\tsettle_cnt = csiphy_settle_cnt_calc(link_freq,\n"
    "\t\t\t\t\t\t    csiphy->timer_clk_rate);\n"
    "\t}\n")])

edit("camss-csiphy.c", [("    camss->res->version == CAMSS_8x53 ||\n\t    camss->res->version == CAMSS_8x96) {",
                         "    camss->res->version == CAMSS_8x53 ||\n\t    camss->res->version == CAMSS_8x74 ||\n\t    camss->res->version == CAMSS_8x96) {")])

edit("camss-csid.c", [
    ("\tif (csid->camss->res->version == CAMSS_8x16) {",
     "\tif (csid->camss->res->version == CAMSS_8x16 ||\n\t    csid->camss->res->version == CAMSS_8x74) {"),
    ("\t\t\tu64 min_rate = link_freq / 4;\n\t\t\tlong rate;\n\n",
     "\t\t\tu64 min_rate = link_freq / 4;\n\t\t\tlong rate;\n\n"
     "\t\t\t/*\n"
     "\t\t\t * msm8974's CSID: amami 0099 assumed 16 bits a clock. BB10 runs the Passport's IMX135 at\n"
     "\t\t\t * 880 Mbps x 4 lanes with csi0 at most 200 MHz, which needs more than 17.6 bits a clock, so\n"
     "\t\t\t * take a 32-bit path (inference): link_freq x 2 x lanes / 32.\n"
     "\t\t\t */\n"
     "\t\t\tif (csid->camss->res->version == CAMSS_8x74)\n"
     "\t\t\t\tmin_rate = div_u64(link_freq * csid->phy.lane_cnt, 16);\n\n"),
])

s = open(os.path.join(D, "camss-vfe.c")).read()
assert s.count("\t\t\t\t\ttmp = pixel_clock[j] * bpp / 64;\n") == 2
s = s.replace("\t\t\t\t\ttmp = pixel_clock[j] * bpp / 64;\n",
              "\t\t\t\t\ttmp = pixel_clock[j] * bpp / 64;\n"
              "\t\t\t\t\t/* msm8974's raw dump path writes 16 bits a clock (amami 0099) */\n"
              "\t\t\t\t\tif (vfe->camss->res->version == CAMSS_8x74)\n"
              "\t\t\t\t\t\ttmp = pixel_clock[j] * bpp / 16;\n")
open(os.path.join(D, "camss-vfe.c"), "w").write(s)

edit("camss-vfe.c", [
    ("\tcase CAMSS_8x53:\n\t\tswitch (sink_code) {", "\tcase CAMSS_8x53:\n\tcase CAMSS_8x74:\n\t\tswitch (sink_code) {"),
    ("static int vfe_bpl_align_rdi(struct vfe_device *vfe)\n{\n\tint ret = 8;\n\n\tswitch (vfe->camss->res->version) {\n",
     "static int vfe_bpl_align_rdi(struct vfe_device *vfe)\n{\n\tint ret = 8;\n\n\tswitch (vfe->camss->res->version) {\n"
     "\tcase CAMSS_8x74:\n\t\t/* RDI written line-based, in whole 128-bit units per line (amami 0116) */\n"
     "\t\tret = 16;\n\t\tbreak;\n"),
])

edit("camss-ispif.c", [
    ("\telse if (camss->res->version == CAMSS_8x96 ||\n\t\t camss->res->version == CAMSS_8x53 ||\n\t\t camss->res->version == CAMSS_660)\n\t\tispif->line_num = 4;",
     "\telse if (camss->res->version == CAMSS_8x96 ||\n\t\t camss->res->version == CAMSS_8x53 ||\n\t\t camss->res->version == CAMSS_8x74 ||\n\t\t camss->res->version == CAMSS_660)\n\t\tispif->line_num = 4;"),
    ("\t\t} else if (camss->res->version == CAMSS_8x96 ||\n\t\t\t   camss->res->version == CAMSS_8x53 ||\n\t\t\t   camss->res->version == CAMSS_660) {",
     "\t\t} else if (camss->res->version == CAMSS_8x96 ||\n\t\t\t   camss->res->version == CAMSS_8x53 ||\n\t\t\t   camss->res->version == CAMSS_8x74 ||\n\t\t\t   camss->res->version == CAMSS_660) {"),
    ("\telse if (camss->res->version == CAMSS_8x96 ||\n\t\t camss->res->version == CAMSS_8x53 ||\n\t\t camss->res->version == CAMSS_660)\n\t\tret = devm_request_irq(dev, ispif->irq, ispif_isr_8x96,",
     "\telse if (camss->res->version == CAMSS_8x96 ||\n\t\t camss->res->version == CAMSS_8x53 ||\n\t\t camss->res->version == CAMSS_8x74 ||\n\t\t camss->res->version == CAMSS_660)\n\t\tret = devm_request_irq(dev, ispif->irq, ispif_isr_8x96,"),
])

# 0116, limited to msm8974
edit("camss-vfe-gen1.h", [("\tvoid (*wm_frame_based)(struct vfe_device *vfe, u8 wm, u8 enable);\n",
                           "\tvoid (*wm_frame_based)(struct vfe_device *vfe, u8 wm, u8 enable);\n"
                           "\t/* optional: RDI writes bounded by the format, in place of frame-based */\n"
                           "\tvoid (*wm_rdi_line_based)(struct vfe_device *vfe, u8 wm,\n"
                           "\t\t\t\t  struct v4l2_pix_format_mplane *pix, u8 enable);\n")])
edit("camss-vfe-gen1.c", [
    ("\t\tvfe->ops_gen1->wm_frame_based(vfe, output->wm_idx[0], 0);\n",
     "\t\tif (vfe->camss->res->version == CAMSS_8x74 && vfe->ops_gen1->wm_rdi_line_based)\n"
     "\t\t\tvfe->ops_gen1->wm_rdi_line_based(vfe, output->wm_idx[0], NULL, 0);\n"
     "\t\telse\n\t\t\tvfe->ops_gen1->wm_frame_based(vfe, output->wm_idx[0], 0);\n"),
    ("\t\tvfe->ops_gen1->wm_frame_based(vfe, output->wm_idx[0], 1);\n",
     "\t\tif (vfe->camss->res->version == CAMSS_8x74 && vfe->ops_gen1->wm_rdi_line_based)\n"
     "\t\t\tvfe->ops_gen1->wm_rdi_line_based(vfe, output->wm_idx[0],\n"
     "\t\t\t\t\t\t\t &line->video_out.active_fmt.fmt.pix_mp, 1);\n"
     "\t\telse\n\t\t\tvfe->ops_gen1->wm_frame_based(vfe, output->wm_idx[0], 1);\n"),
])
edit("camss-vfe-4-1.c", [
    ("static void vfe_get_wm_sizes(struct v4l2_pix_format_mplane *pix, u8 plane,",
     "/*\n * Frame-based write masters store a frame of any length from the buffer address on;\n"
     " * line-based ones stop at the image size (amami 0116).\n */\n"
     "static void vfe_wm_rdi_line_based(struct vfe_device *vfe, u8 wm,\n"
     "\t\t\t\t  struct v4l2_pix_format_mplane *pix, u8 enable)\n{\n"
     "\tu32 size = 0, cfg = 0;\n\n\tif (enable) {\n\t\t/* in 64-bit words */\n"
     "\t\tu32 wpl = DIV_ROUND_UP(pix->plane_fmt[0].bytesperline, 8);\n\n"
     "\t\tsize = ((wpl + 1) / 2 - 1) << 16 | (pix->height - 1);\n"
     "\t\tcfg = wpl << 16 | (pix->height - 1) << 4 | 0x3;\n\t}\n\n"
     "\tvfe_wm_frame_based(vfe, wm, 0);\n"
     "\twritel_relaxed(size, vfe->base + VFE_0_BUS_IMAGE_MASTER_n_WR_IMAGE_SIZE(wm));\n"
     "\twritel_relaxed(cfg, vfe->base + VFE_0_BUS_IMAGE_MASTER_n_WR_BUFFER_CFG(wm));\n}\n\n"
     "static void vfe_get_wm_sizes(struct v4l2_pix_format_mplane *pix, u8 plane,"),
    ("\t.wm_frame_based = vfe_wm_frame_based,\n",
     "\t.wm_frame_based = vfe_wm_frame_based,\n\t.wm_rdi_line_based = vfe_wm_rdi_line_based,\n"),
])

# 0115 without DMA_ATTR_NO_KERNEL_MAPPING
edit("camss-video.c", [
    ("#include <media/videobuf2-dma-sg.h>\n",
     "#include <media/videobuf2-dma-contig.h>\n#include <media/videobuf2-dma-sg.h>\n"),
    ("\tfor (i = 0; i < format->num_planes; i++) {\n\t\tsgt = vb2_dma_sg_plane_desc(vb, i);",
     "\tfor (i = 0; i < format->num_planes; i++) {\n"
     "\t\t/* A contiguous buffer is one DMA address already */\n"
     "\t\tif (vb->vb2_queue->mem_ops == &vb2_dma_contig_memops) {\n"
     "\t\t\tbuffer->addr[i] = vb2_dma_contig_plane_dma_addr(vb, i);\n"
     "\t\t\tcontinue;\n\t\t}\n\n"
     "\t\tsgt = vb2_dma_sg_plane_desc(vb, i);"),
    ("\tq->mem_ops = &vb2_dma_sg_memops;\n",
     "\t/*\n\t * The VFE takes one DMA address per plane: scattered buffers only work\n"
     "\t * behind an IOMMU. msm8974 camss has none described, so it takes\n"
     "\t * physically contiguous (CMA) buffers.\n\t */\n"
     "\tif (device_iommu_mapped(video->camss->dev))\n"
     "\t\tq->mem_ops = &vb2_dma_sg_memops;\n\telse\n"
     "\t\tq->mem_ops = &vb2_dma_contig_memops;\n"),
])
# msm8974 ISPIF (Passport boots 33-41, parts/13-camera/KERNEL-PLAN.md sections 9-17):
# - the strobed reset never completes: do downstream msm_ispif_reset's register init instead;
# - any read of the PIX/RDI interface status registers (0x2c0/0x2d0) hangs the bus: skip the start check, and
#   replace the stop wait with a fixed sleep.
edit("camss-ispif.c", [
    ("\n\treinit_completion(&ispif->reset_complete[vfe_id]);\n",
     "\n\tif (camss->res->version == CAMSS_8x74) {\n"
     "\t\t/*\n"
     "\t\t * msm8974 (ISPIF v3.0): downstream msm_ispif_reset never strobes RST_CMD and never waits for\n"
     "\t\t * reset-done; on the Passport that strobe never completes. Do its register init instead: line\n"
     "\t\t * buffer on, IRQs masked and cleared, input select 0, all interfaces stopped.\n"
     "\t\t */\n"
     "\t\tint m;\n\n"
     "\t\tfor (m = 0; m < camss->res->vfe_num; m++) {\n"
     "\t\t\twritel_relaxed(BIT(6), ispif->base + ISPIF_VFE_m_CTRL_0(m));\n"
     "\t\t\twritel_relaxed(0, ispif->base + ISPIF_VFE_m_IRQ_MASK_0(m));\n"
     "\t\t\twritel_relaxed(0, ispif->base + ISPIF_VFE_m_IRQ_MASK_1(m));\n"
     "\t\t\twritel_relaxed(0, ispif->base + ISPIF_VFE_m_IRQ_MASK_2(m));\n"
     "\t\t\twritel_relaxed(0xffffffff, ispif->base + ISPIF_VFE_m_IRQ_CLEAR_0(m));\n"
     "\t\t\twritel_relaxed(0xffffffff, ispif->base + ISPIF_VFE_m_IRQ_CLEAR_1(m));\n"
     "\t\t\twritel_relaxed(0xffffffff, ispif->base + ISPIF_VFE_m_IRQ_CLEAR_2(m));\n"
     "\t\t\twritel_relaxed(0, ispif->base + 0x244 + 0x200 * m);	/* VFE_m_INPUT_SEL */\n"
     "\t\t\twritel_relaxed(CMD_ALL_DISABLE_IMMEDIATELY, ispif->base + ISPIF_VFE_m_INTF_CMD_0(m));\n"
     "\t\t\twritel_relaxed(CMD_ALL_DISABLE_IMMEDIATELY, ispif->base + ISPIF_VFE_m_INTF_CMD_1(m));\n"
     "\t\t}\n"
     "\t\twritel(0x1, ispif->base + ISPIF_IRQ_GLOBAL_CLEAR_CMD);\n"
     "\t\treturn 0;\n"
     "\t}\n\n"
     "\treinit_completion(&ispif->reset_complete[vfe_id]);\n"),
    ("static int ispif_validate_intf_status(struct ispif_device *ispif,\n\t\t\t\t      enum ispif_intf intf, u8 vfe)\n{\n\tint ret = 0;\n\tu32 val = 0;\n",
     "static int ispif_validate_intf_status(struct ispif_device *ispif,\n\t\t\t\t      enum ispif_intf intf, u8 vfe)\n{\n\tint ret = 0;\n\tu32 val = 0;\n\n"
     "\t/* msm8974: reading the interface status hangs the bus (Passport boots 37-41) */\n"
     "\tif (ispif->camss->res->version == CAMSS_8x74)\n\t\treturn 0;\n"),
    ("\tret = readl_poll_timeout(ispif->base + addr,",
     "\t/* msm8974: reading the interface status hangs the bus; give the frame boundary stop time instead */\n"
     "\tif (ispif->camss->res->version == CAMSS_8x74) {\n\t\tmsleep(50);\n\t\treturn 0;\n\t}\n\n"
     "\tret = readl_poll_timeout(ispif->base + addr,"),
])
# msm8974 CSI clock-gating overrides (BB10 CAMSS_CSICGCOn), Passport boot 42
edit("camss-ispif.c", [
    ("static void ispif_select_clk_mux(struct ispif_device *ispif,\n\t\t\t\t enum ispif_intf intf, u8 csid,\n\t\t\t\t u8 vfe, u8 enable)\n{\n\tu32 val;\n",
     "static void ispif_select_clk_mux(struct ispif_device *ispif,\n\t\t\t\t enum ispif_intf intf, u8 csid,\n\t\t\t\t u8 vfe, u8 enable)\n{\n\tu32 val;\n\n"
     "\t/*\n"
     "\t * msm8974: BB10 (CAMSS_CSICGCOn) sets the CSI PIX and RDI clock-gating overrides next to the\n"
     "\t * clock muxes (csi_clk_mux + 0x4 = 0xf, + 0xc = 0x3f) before it streams. Without them the ISPIF\n"
     "\t * passes no data, its strobed reset never completes and its status reads hang (Passport boot 42).\n"
     "\t */\n"
     "\tif (enable && ispif->camss->res->version == CAMSS_8x74) {\n"
     "\t\twritel_relaxed(0xf, ispif->base_clk_mux + 0x4);\n"
     "\t\twritel_relaxed(0x3f, ispif->base_clk_mux + 0xc);\n"
     "\t}\n"),
])
print("patch-camss: ok")
