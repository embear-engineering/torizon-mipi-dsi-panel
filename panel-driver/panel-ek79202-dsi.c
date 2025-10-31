// SPDX-License-Identifier: GPL-2.0+
/*
 * EK79202 Native MIPI-DSI Panel Driver
 * For DMB Display: KD101HDFLD056-C045E with HSD101BWW5-A00 panel
 *
 * Display Specifications:
 * - Resolution: 1280x800 pixels
 * - Refresh Rate: 60Hz
 * - Panel Size: 217mm x 136mm (10.1 inch diagonal)
 * - Interface: Native MIPI-DSI (4 lanes) via EK79202 controller
 * - Touch: ILI2511 (separate I2C device)
 */

#define DEBUG
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_modes.h>
#include <drm/drm_panel.h>
#include <drm/drm_print.h>
#include <drm/drm_crtc.h>

#include <linux/backlight.h>
#include <linux/gpio/consumer.h>
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/of_device.h>
#include <linux/regulator/consumer.h>

#include <video/mipi_display.h>

struct mipi_dsi_panel_panel_desc {
	const struct drm_display_mode *mode;
	unsigned int lanes;
	unsigned long flags;
	enum mipi_dsi_pixel_format format;
	const char *const *supply_names;
	unsigned int num_supplies;
	unsigned int panel_sleep_delay;
	bool panel_has_backlight;

	void (*init_sequence)(struct mipi_dsi_device *dev);
};

struct mipi_dsi_panel {
	struct drm_panel panel;
	struct mipi_dsi_device *dsi;
	const struct mipi_dsi_panel_panel_desc *desc;

	struct backlight_device *backlight;
	struct regulator_bulk_data *supplies;
	struct gpio_desc *reset;
	unsigned int sleep_delay;
	struct backlight_properties bl_props;
	bool prepared;
	bool wait_until_enabled;
};

static inline struct mipi_dsi_panel *panel_to_dsi_panel(struct drm_panel *panel)
{
	return container_of(panel, struct mipi_dsi_panel, panel);
}

static inline int mipi_dsi_panel_dsi_write(struct mipi_dsi_device *dsi, const void *seq,
				   size_t len)
{
	return mipi_dsi_dcs_write_buffer(dsi, seq, len);
}

#define MIPI_DSI_SEQ(dsi, seq...)				\
	{							\
		pr_debug("%s - %s:%d\n", __func__, __FILE__, __LINE__); \
		const u8 d[] = { seq };				\
		mipi_dsi_panel_dsi_write(dsi, d, ARRAY_SIZE(d));	\
	}

/**
 * ek79202_init_sequence() - EK79202 controller initialization
 * @dsi: MIPI DSI device
 *
 * This initialization sequence is provided by the display manufacturer
 * for the KD101HDFLD056-C045E panel with EK79202 controller.
 *
 * NOTE: VCI=3.3V, RESET=3.3V
 * The reset sequence is handled in mipi_dsi_panel_prepare()
 */
static void ek79202_init_sequence(struct mipi_dsi_device *dsi)
{
	pr_info("EK79202: Starting panel initialization\n");

	/* Manufacturer's initialization sequence for EK79202 */

	/* Enable extended command set */
	MIPI_DSI_SEQ(dsi, 0xCD, 0xAA);

	/* GIP_1 - Gate driver timing control */
	MIPI_DSI_SEQ(dsi, 0x52, 0x13, 0x13, 0x13, 0x13, 0x13, 0x13, 0x12, 0x13,
		     0x10, 0x11, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,
		     0x03, 0x0C, 0x13, 0x13);

	MIPI_DSI_SEQ(dsi, 0x59, 0x13, 0x13, 0x13, 0x13, 0x13, 0x13, 0x12, 0x13,
		     0x10, 0x11, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,
		     0x03, 0x0C, 0x13, 0x13);

	/* Panel configuration registers */
	MIPI_DSI_SEQ(dsi, 0x32, 0x02);
	MIPI_DSI_SEQ(dsi, 0x34, 0x7E);
	MIPI_DSI_SEQ(dsi, 0x5F, 0x38);
	MIPI_DSI_SEQ(dsi, 0x2B, 0x20);
//	MIPI_DSI_SEQ(dsi, 0x35, 0x05);  /* 24 */ /* This break MIPI DSI, therefore don't enable tearing for now */
	MIPI_DSI_SEQ(dsi, 0x33, 0x08);  /* 00 */
	MIPI_DSI_SEQ(dsi, 0x51, 0x80);

	/* Timing and voltage control */
	MIPI_DSI_SEQ(dsi, 0x73, 0xF0);
	MIPI_DSI_SEQ(dsi, 0x74, 0x91);  /* 93 */
	MIPI_DSI_SEQ(dsi, 0x75, 0x03);
	MIPI_DSI_SEQ(dsi, 0x71, 0xE3);
	MIPI_DSI_SEQ(dsi, 0x7A, 0x17);
	MIPI_DSI_SEQ(dsi, 0x3C, 0x40);
	MIPI_DSI_SEQ(dsi, 0x4A, 0x02);

	/* Color and display settings */
	MIPI_DSI_SEQ(dsi, 0x18, 0xFF);
	MIPI_DSI_SEQ(dsi, 0x19, 0x1F);
	MIPI_DSI_SEQ(dsi, 0x1A, 0xDC);
	MIPI_DSI_SEQ(dsi, 0x4E, 0x4A);
	MIPI_DSI_SEQ(dsi, 0x4F, 0x4C);

	/* Gamma correction - Positive */
	MIPI_DSI_SEQ(dsi, 0x53, 0x37, 0x2A, 0x29, 0x2A, 0x2E, 0x2F, 0x22, 0x0D,
		     0x0E, 0x0C, 0x0E, 0x0F, 0x10);

	/* Gamma correction - Negative */
	MIPI_DSI_SEQ(dsi, 0x54, 0x37, 0x2A, 0x29, 0x2A, 0x2E, 0x2F, 0x22, 0x0D,
		     0x0E, 0x0C, 0x0E, 0x0F, 0x10);

	/* Gray scale configuration */
	MIPI_DSI_SEQ(dsi, 0x55, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11);

	/* Additional configuration */
	MIPI_DSI_SEQ(dsi, 0x56, 0x08);
	MIPI_DSI_SEQ(dsi, 0x67, 0x22);  /* NEW 0602 */
	MIPI_DSI_SEQ(dsi, 0x57, 0x81);
	MIPI_DSI_SEQ(dsi, 0x65, 0x30);
	MIPI_DSI_SEQ(dsi, 0x67, 0x22);

	/* Source timing adjustment */
	MIPI_DSI_SEQ(dsi, 0x6F, 0x19, 0x11, 0x11, 0x0A, 0x01, 0x01);

	MIPI_DSI_SEQ(dsi, 0x6D, 0xA5);
	MIPI_DSI_SEQ(dsi, 0x6C, 0x08);

	/* VCOM setting */
	MIPI_DSI_SEQ(dsi, 0x0E, 0x0A);


	MIPI_DSI_SEQ(dsi, MIPI_DCS_EXIT_SLEEP_MODE);
	MIPI_DSI_SEQ(dsi, MIPI_DCS_SET_DISPLAY_ON);

	pr_info("EK79202: Panel initialization completed\n");
}

static int mipi_dsi_panel_prepare(struct drm_panel *panel)
{
	struct mipi_dsi_panel *dsi_panel = panel_to_dsi_panel(panel);
	int ret;

	pr_debug("%s - %s:%d\n", __func__, __FILE__, __LINE__);

	/* Enable power supplies */
	ret = regulator_bulk_enable(dsi_panel->desc->num_supplies,
				    dsi_panel->supplies);
	if (ret < 0)
		return ret;

	/* EK79202 Reset Sequence from manufacturer:
	 * RST=1, delay 1ms
	 * RST=0, delay 10ms
	 * RST=1, delay 120ms
	 */
	if (dsi_panel->reset) {
		pr_debug("%s - %s:%d\n", __func__, __FILE__, __LINE__);
		gpiod_set_value(dsi_panel->reset, 1);
		msleep(1);

		gpiod_set_value(dsi_panel->reset, 0);
		msleep(10);

		gpiod_set_value(dsi_panel->reset, 1);
		msleep(120);
	} else {
		pr_debug("%s - %s:%d\n", __func__, __FILE__, __LINE__);
		/* No reset GPIO - panel may be always powered */
		msleep(120);
	}

	/* Workaround for downstream NXP drivers */
	if (!dsi_panel->wait_until_enabled) {
		pr_debug("%s - %s:%d\n", __func__, __FILE__, __LINE__);
		dsi_panel->desc->init_sequence(dsi_panel->dsi);
		dsi_panel->prepared = true;
	}

	pr_debug("%s - %s:%d\n", __func__, __FILE__, __LINE__);

	return 0;
}

static int mipi_dsi_panel_enable(struct drm_panel *panel)
{
	struct mipi_dsi_panel *dsi_panel = panel_to_dsi_panel(panel);

	pr_debug("%s - %s:%d\n", __func__, __FILE__, __LINE__);

	if (dsi_panel->wait_until_enabled) {
		pr_debug("%s - %s:%d\n", __func__, __FILE__, __LINE__);
		dsi_panel->desc->init_sequence(dsi_panel->dsi);
		dsi_panel->prepared = true;
	}

	if (dsi_panel->backlight)
		backlight_enable(dsi_panel->backlight);

	pr_debug("%s - %s:%d\n", __func__, __FILE__, __LINE__);

	return 0;
}

static int mipi_dsi_panel_disable(struct drm_panel *panel)
{
	struct mipi_dsi_panel *dsi_panel = panel_to_dsi_panel(panel);

	pr_debug("%s - %s:%d\n", __func__, __FILE__, __LINE__);

	if (dsi_panel->backlight)
		backlight_disable(dsi_panel->backlight);

	msleep(dsi_panel->sleep_delay);

	pr_debug("%s - %s:%d\n", __func__, __FILE__, __LINE__);

	return 0;
}

static int mipi_dsi_panel_unprepare(struct drm_panel *panel)
{
	struct mipi_dsi_panel *dsi_panel = panel_to_dsi_panel(panel);

	pr_debug("%s - %s:%d\n", __func__, __FILE__, __LINE__);

	dsi_panel->prepared = false;
	if (dsi_panel->reset)
		gpiod_set_value(dsi_panel->reset, 0);

	regulator_bulk_disable(dsi_panel->desc->num_supplies, dsi_panel->supplies);

	pr_debug("%s - %s:%d\n", __func__, __FILE__, __LINE__);

	return 0;
}

static int mipi_dsi_panel_get_modes(struct drm_panel *panel,
		struct drm_connector *connector)
{
	struct mipi_dsi_panel *dsi_panel = panel_to_dsi_panel(panel);
	const struct drm_display_mode *desc_mode = dsi_panel->desc->mode;
	struct drm_display_mode *mode;

	mode = drm_mode_duplicate(connector->dev, desc_mode);
	if (!mode) {
		DRM_DEV_ERROR(&dsi_panel->dsi->dev,
			      "failed to add mode %ux%ux@%u\n",
			      desc_mode->hdisplay, desc_mode->vdisplay,
			      drm_mode_vrefresh(desc_mode));
		return -ENOMEM;
	}

	drm_mode_set_name(mode);
	drm_mode_probed_add(connector, mode);

	connector->display_info.width_mm = desc_mode->width_mm;
	connector->display_info.height_mm = desc_mode->height_mm;

	return 1;
}

static const struct drm_panel_funcs mipi_dsi_panel_funcs = {
	.disable	= mipi_dsi_panel_disable,
	.unprepare	= mipi_dsi_panel_unprepare,
	.prepare	= mipi_dsi_panel_prepare,
	.enable		= mipi_dsi_panel_enable,
	.get_modes	= mipi_dsi_panel_get_modes,
};

/**
 * Display Mode for EK79202 Panel (KD101HDFLD056-C045E / HSD101BWW5-A00)
 *
 * Specifications from manufacturer's init code:
 * - Resolution: 1280 x 800 pixels (JDEVB_RSOX x JDEVB_RSOY)
 * - Pixel Clock: 73 MHz (params->RGB_CLOCK)
 * - Horizontal timing:
 *   - Active: 1280 pixels (JDEVB_RSOX)
 *   - Front Porch: 72 pixels (JDEVB_HFP)
 *   - Sync Width: 4 pixels (JDEVB_HS)
 *   - Back Porch: 88 pixels (JDEVB_HBP)
 *   - Total: 1444 pixels
 * - Vertical timing:
 *   - Active: 800 lines (JDEVB_RSOY)
 *   - Front Porch: 15 lines (JDEVB_VFP)
 *   - Sync Width: 4 lines (JDEVB_VS)
 *   - Back Porch: 23 lines (JDEVB_VBP)
 *   - Total: 842 lines
 * - Refresh Rate: 60 Hz
 * - Physical Size: 217 x 136 mm
 */
static const struct drm_display_mode ek79202_mode = {
	.clock		= 73000,	/* 73 MHz pixel clock */

	.hdisplay	= 1280,
	.hsync_start	= 1280 + 72,	/* hdisplay + hfront_porch */
	.hsync_end	= 1280 + 72 + 4,	/* + hsync_len */
	.htotal		= 1280 + 72 + 4 + 88,	/* + hback_porch = 1444 */

	.vdisplay	= 800,
	.vsync_start	= 800 + 15,	/* vdisplay + vfront_porch */
	.vsync_end	= 800 + 15 + 4,	/* + vsync_len */
	.vtotal		= 800 + 15 + 4 + 23,	/* + vback_porch = 842 */

	.width_mm	= 217,		/* Physical width in mm */
	.height_mm	= 136,		/* Physical height in mm */

	.type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED,
	.flags = DRM_MODE_FLAG_NHSYNC | DRM_MODE_FLAG_NVSYNC,
};

/**
 * Power supply names for the panel
 * These will be matched against regulators defined in the device tree
 */
static const char * const ek79202_supply_names[] = {
	"VCC",
	"IOVCC",
};

/**
 * EK79202 Panel Descriptor
 *
 * Configuration:
 * - 4 DSI lanes (maximum bandwidth)
 * - RGB888 format (24-bit color)
 * - Video mode with HSE and burst mode for efficiency
 * - External PWM backlight (configured in device tree)
 */
static const struct mipi_dsi_panel_panel_desc ek79202_desc = {
	.mode = &ek79202_mode,
	.lanes = 4,			/* 4-lane MIPI-DSI */
	.flags = MIPI_DSI_MODE_VIDEO |
		 MIPI_DSI_MODE_VIDEO_SYNC_PULSE |
		 MIPI_DSI_MODE_LPM,
	.format = MIPI_DSI_FMT_RGB888,
	.supply_names = ek79202_supply_names,
	.num_supplies = ARRAY_SIZE(ek79202_supply_names),
	.panel_sleep_delay = 200,	/* 200ms delay for sleep commands */
	.init_sequence = ek79202_init_sequence,
	.panel_has_backlight = false	/* Uses external PWM backlight */
};

static int mipi_dsi_panel_probe(struct mipi_dsi_device *dsi)
{
	const struct mipi_dsi_panel_panel_desc *desc;
	struct mipi_dsi_panel *dsi_panel;
	int ret, i;

	pr_info("EK79202: Probing MIPI-DSI panel driver\n");

	dsi_panel = devm_kzalloc(&dsi->dev, sizeof(*dsi_panel), GFP_KERNEL);
	if (!dsi_panel)
		return -ENOMEM;

	desc = of_device_get_match_data(&dsi->dev);
	dsi->mode_flags = desc->flags;
	dsi->format = desc->format;
	dsi->lanes = desc->lanes;

	pr_info("EK79202: Configured for %d lanes, format %d, mode_flags 0x%lx\n",
		dsi->lanes, dsi->format, dsi->mode_flags);

	dsi_panel->supplies = devm_kcalloc(&dsi->dev, desc->num_supplies,
					sizeof(*dsi_panel->supplies),
					GFP_KERNEL);
	if (!dsi_panel->supplies)
		return -ENOMEM;

	for (i = 0; i < desc->num_supplies; i++)
		dsi_panel->supplies[i].supply = desc->supply_names[i];

	ret = devm_regulator_bulk_get(&dsi->dev, desc->num_supplies,
				      dsi_panel->supplies);
	if (ret < 0) {
		dev_warn(&dsi->dev, "Regulators not found (optional): %d\n", ret);
		/* Regulators are optional - panel may be always powered */
		dsi_panel->desc = &(struct mipi_dsi_panel_panel_desc){
			.mode = desc->mode,
			.lanes = desc->lanes,
			.flags = desc->flags,
			.format = desc->format,
			.num_supplies = 0,  /* No regulators */
			.panel_sleep_delay = desc->panel_sleep_delay,
			.init_sequence = desc->init_sequence,
			.panel_has_backlight = desc->panel_has_backlight,
		};
	}

	dsi_panel->reset = devm_gpiod_get_optional(&dsi->dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(dsi_panel->reset)) {
		dev_err(&dsi->dev, "Couldn't get reset GPIO\n");
		return PTR_ERR(dsi_panel->reset);
	}
	if (!dsi_panel->reset)
		dev_warn(&dsi->dev, "Reset GPIO not found (optional)\n");

	dsi_panel->backlight = devm_of_find_backlight(&dsi->dev);
	if (IS_ERR(dsi_panel->backlight)) {
		dev_warn(&dsi->dev, "Backlight not found (optional): %ld\n",
			PTR_ERR(dsi_panel->backlight));
		dsi_panel->backlight = NULL;
	}

	drm_panel_init(&dsi_panel->panel, &dsi->dev, &mipi_dsi_panel_funcs,
		       DRM_MODE_CONNECTOR_DSI);

	drm_panel_add(&dsi_panel->panel);

	mipi_dsi_set_drvdata(dsi, dsi_panel);
	dsi_panel->dsi = dsi;
	dsi_panel->desc = desc;
	dsi_panel->sleep_delay = desc->panel_sleep_delay;

	dsi_panel->wait_until_enabled = of_property_read_bool(dsi->dev.of_node,
							"wait-until-enabled");

	pr_info("EK79202: Panel probe successful\n");
	return mipi_dsi_attach(dsi);
}

static void mipi_dsi_panel_remove(struct mipi_dsi_device *dsi)
{
	struct mipi_dsi_panel *dsi_panel = mipi_dsi_get_drvdata(dsi);

	pr_info("EK79202: Removing panel driver\n");
	mipi_dsi_detach(dsi);
	drm_panel_remove(&dsi_panel->panel);
}

/**
 * Device Tree Matching Table
 *
 * The compatible string "dmb,ek79202-dsi" must match the
 * compatible property in the device tree overlay:
 *
 * In verdin-imx8mp_ek79202_overlay.dts:
 *   panel@0 {
 *       compatible = "dmb,ek79202-dsi";
 *       ...
 *   };
 */
static const struct of_device_id mipi_dsi_panel_of_match[] = {
	{
		.compatible = "dmb,ek79202-dsi",
		.data = &ek79202_desc
	},
	{ }
};
MODULE_DEVICE_TABLE(of, mipi_dsi_panel_of_match);

static struct mipi_dsi_driver mipi_dsi_panel_dsi_driver = {
	.probe		= mipi_dsi_panel_probe,
	.remove		= mipi_dsi_panel_remove,
	.driver = {
		.name		= "ek79202-dsi-panel",
		.of_match_table	= mipi_dsi_panel_of_match,
	},
};
module_mipi_dsi_driver(mipi_dsi_panel_dsi_driver);

MODULE_AUTHOR("Customized for EK79202 Panel");
MODULE_DESCRIPTION("EK79202 Native MIPI-DSI Panel Driver for DMB Display");
MODULE_LICENSE("GPL");
