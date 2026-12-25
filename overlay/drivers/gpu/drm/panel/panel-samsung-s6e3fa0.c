// SPDX-License-Identifier: GPL-2.0-only
/*
 * MIPI DSI command mode based S6E3FA0 AMOLED LCD 5.7 inch DRM panel driver.
 *
 * Found in the Samsung Galaxy Note 3 (SM-N900, ha3g).
 *
 * Based on the 2014 driver by YoungJun Cho <yj44.cho@samsung.com>
 * Copyright (c) 2014 Samsung Electronics Co., Ltd
 */

#include <linux/backlight.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/regulator/consumer.h>

#include <video/mipi_display.h>

#include <drm/drm_mipi_dsi.h>
#include <drm/drm_modes.h>
#include <drm/drm_panel.h>

/* Manufacturer Command Set */
#define MCS_GLOBAL_PARAMETER	0xb0
#define MCS_AID			0xb2
#define MCS_ELVSSOPT		0xb6
#define MCS_TEMPERATURE_SET	0xb8
#define MCS_PENTILE_CTRL	0xc0
#define MCS_GAMMA_MODE		0xca
#define MCS_VDDM		0xd7
#define MCS_ALS			0xe3
#define MCS_ERR_FG		0xed
#define MCS_KEY_LEV1		0xf0
#define MCS_GAMMA_UPDATE	0xf7
#define MCS_KEY_LEV2		0xfc
#define MCS_RE			0xfe
#define MCS_TOUT2_HSYNC		0xff

/* Content Adaptive Brightness Control */
#define DCS_WRITE_CABC		0x55

#define MTP_ID_LEN		3

#define DEFAULT_VDDM_VAL	0x15

#define S6E3FA0_MAX_BRIGHTNESS	255
#define S6E3FA0_DEFAULT_BRIGHTNESS	255

struct s6e3fa0 {
	struct device *dev;
	struct drm_panel panel;
	struct backlight_device *bl_dev;

	struct regulator_bulk_data supplies[2];
	struct gpio_desc *reset_gpio;

	unsigned char id;
	unsigned char vddm;
};

static inline struct s6e3fa0 *panel_to_s6e3fa0(struct drm_panel *panel)
{
	return container_of(panel, struct s6e3fa0, panel);
}

/* VDD Memory Lookup Table contains pairs of {ReadValue, WriteValue} */
static const unsigned char s6e3fa0_vddm_lut[][2] = {
	{0x00, 0x0d}, {0x01, 0x0d}, {0x02, 0x0e}, {0x03, 0x0f}, {0x04, 0x10},
	{0x05, 0x11}, {0x06, 0x12}, {0x07, 0x13}, {0x08, 0x14}, {0x09, 0x15},
	{0x0a, 0x16}, {0x0b, 0x17}, {0x0c, 0x18}, {0x0d, 0x19}, {0x0e, 0x1a},
	{0x0f, 0x1b}, {0x10, 0x1c}, {0x11, 0x1d}, {0x12, 0x1e}, {0x13, 0x1f},
	{0x14, 0x20}, {0x15, 0x21}, {0x16, 0x22}, {0x17, 0x23}, {0x18, 0x24},
	{0x19, 0x25}, {0x1a, 0x26}, {0x1b, 0x27}, {0x1c, 0x28}, {0x1d, 0x29},
	{0x1e, 0x2a}, {0x1f, 0x2b}, {0x20, 0x2c}, {0x21, 0x2d}, {0x22, 0x2e},
	{0x23, 0x2f}, {0x24, 0x30}, {0x25, 0x31}, {0x26, 0x32}, {0x27, 0x33},
	{0x28, 0x34}, {0x29, 0x35}, {0x2a, 0x36}, {0x2b, 0x37}, {0x2c, 0x38},
	{0x2d, 0x39}, {0x2e, 0x3a}, {0x2f, 0x3b}, {0x30, 0x3c}, {0x31, 0x3d},
	{0x32, 0x3e}, {0x33, 0x3f}, {0x34, 0x3f}, {0x35, 0x3f}, {0x36, 0x3f},
	{0x37, 0x3f}, {0x38, 0x3f}, {0x39, 0x3f}, {0x3a, 0x3f}, {0x3b, 0x3f},
	{0x3c, 0x3f}, {0x3d, 0x3f}, {0x3e, 0x3f}, {0x3f, 0x3f}, {0x40, 0x0c},
	{0x41, 0x0b}, {0x42, 0x0a}, {0x43, 0x09}, {0x44, 0x08}, {0x45, 0x07},
	{0x46, 0x06}, {0x47, 0x05}, {0x48, 0x04}, {0x49, 0x03}, {0x4a, 0x02},
	{0x4b, 0x01}, {0x4c, 0x40}, {0x4d, 0x41}, {0x4e, 0x42}, {0x4f, 0x43},
	{0x50, 0x44}, {0x51, 0x45}, {0x52, 0x46}, {0x53, 0x47}, {0x54, 0x48},
	{0x55, 0x49}, {0x56, 0x4a}, {0x57, 0x4b}, {0x58, 0x4c}, {0x59, 0x4d},
	{0x5a, 0x4e}, {0x5b, 0x4f}, {0x5c, 0x50}, {0x5d, 0x51}, {0x5e, 0x52},
	{0x5f, 0x53}, {0x60, 0x54}, {0x61, 0x55}, {0x62, 0x56}, {0x63, 0x57},
	{0x64, 0x58}, {0x65, 0x59}, {0x66, 0x5a}, {0x67, 0x5b}, {0x68, 0x5c},
	{0x69, 0x5d}, {0x6a, 0x5e}, {0x6b, 0x5f}, {0x6c, 0x60}, {0x6d, 0x61},
	{0x6e, 0x62}, {0x6f, 0x63}, {0x70, 0x64}, {0x71, 0x65}, {0x72, 0x66},
	{0x73, 0x67}, {0x74, 0x68}, {0x75, 0x69}, {0x76, 0x6a}, {0x77, 0x6b},
	{0x78, 0x6c}, {0x79, 0x6d}, {0x7a, 0x6e}, {0x7b, 0x6f}, {0x7c, 0x70},
	{0x7d, 0x71}, {0x7e, 0x72}, {0x7f, 0x73},
};

static int s6e3fa0_dcs_read(struct s6e3fa0 *ctx, unsigned char cmd,
			    void *data, size_t len)
{
	struct mipi_dsi_device *dsi = to_mipi_dsi_device(ctx->dev);

	return mipi_dsi_dcs_read(dsi, cmd, data, len);
}

static void s6e3fa0_dcs_write(struct s6e3fa0 *ctx, const void *data, size_t len)
{
	struct mipi_dsi_device *dsi = to_mipi_dsi_device(ctx->dev);

	mipi_dsi_dcs_write_buffer(dsi, data, len);
}

#define s6e3fa0_dcs_write_seq(ctx, seq...)					\
do {										\
	const u8 d[] = { seq };						\
	BUILD_BUG_ON_MSG(ARRAY_SIZE(d) > 64, "too big seq for stack");	\
	s6e3fa0_dcs_write(ctx, d, ARRAY_SIZE(d));				\
} while (0)

#define s6e3fa0_dcs_write_seq_static(ctx, seq...)				\
do {										\
	static const u8 d[] = { seq };					\
	s6e3fa0_dcs_write(ctx, d, ARRAY_SIZE(d));				\
} while (0)

static void s6e3fa0_apply_level_1_key(struct s6e3fa0 *ctx)
{
	s6e3fa0_dcs_write_seq_static(ctx, MCS_KEY_LEV1, 0x5a, 0x5a);
}

static void s6e3fa0_apply_level_2_key(struct s6e3fa0 *ctx, bool on)
{
	if (on)
		s6e3fa0_dcs_write_seq_static(ctx, MCS_KEY_LEV2, 0x5a, 0x5a);
	else
		s6e3fa0_dcs_write_seq_static(ctx, MCS_KEY_LEV2, 0xa5, 0xa5);
}

static void s6e3fa0_read_mtp_id(struct s6e3fa0 *ctx)
{
	struct mipi_dsi_device *dsi = to_mipi_dsi_device(ctx->dev);
	unsigned char id[MTP_ID_LEN];
	int ret;

	mipi_dsi_set_maximum_return_packet_size(dsi, MTP_ID_LEN);
	ret = s6e3fa0_dcs_read(ctx, MIPI_DCS_GET_DISPLAY_ID, id, MTP_ID_LEN);
	if (ret < MTP_ID_LEN || id[0] == 0x00) {
		dev_err(ctx->dev, "failed to read id\n");
		return;
	}

	dev_info(ctx->dev, "ID: 0x%02x, 0x%02x, 0x%02x\n", id[0], id[1], id[2]);

	ctx->id = id[2];
}

static void s6e3fa0_read_vddm(struct s6e3fa0 *ctx)
{
	struct mipi_dsi_device *dsi = to_mipi_dsi_device(ctx->dev);
	unsigned char vddm;
	int ret;

	s6e3fa0_apply_level_2_key(ctx, true);
	s6e3fa0_dcs_write_seq_static(ctx, MCS_GLOBAL_PARAMETER, 0x16);
	mipi_dsi_set_maximum_return_packet_size(dsi, 1);
	ret = s6e3fa0_dcs_read(ctx, MCS_VDDM, &vddm, 1);
	s6e3fa0_apply_level_2_key(ctx, false);

	if (ret < 1 || vddm > 0x7f) {
		dev_err(ctx->dev, "failed to read vddm, use default val.\n");
		vddm = DEFAULT_VDDM_VAL;
	}

	ctx->vddm = s6e3fa0_vddm_lut[vddm][1];
}

static void s6e3fa0_set_pentile_control(struct s6e3fa0 *ctx)
{
	s6e3fa0_dcs_write_seq_static(ctx, MCS_PENTILE_CTRL, 0x00, 0x02, 0x03,
				     0x32, 0x03, 0x44, 0x44, 0xc0, 0x00,
				     0x1c, 0x20, 0xe8);
}

static void s6e3fa0_write_ambient_light_sensor(struct s6e3fa0 *ctx)
{
	s6e3fa0_dcs_write_seq_static(ctx, MCS_ALS, 0xff, 0xff, 0xff, 0xff);
}

static void s6e3fa0_set_readability_enhancement(struct s6e3fa0 *ctx)
{
	s6e3fa0_dcs_write_seq_static(ctx, MCS_RE, 0x00, 0x03,
				     MCS_GLOBAL_PARAMETER, 0x2b,
				     MCS_RE, 0xe4);
}

static void s6e3fa0_set_common_control(struct s6e3fa0 *ctx)
{
	s6e3fa0_set_pentile_control(ctx);
	s6e3fa0_write_ambient_light_sensor(ctx);
	s6e3fa0_set_readability_enhancement(ctx);
}

static void s6e3fa0_set_gamma(struct s6e3fa0 *ctx)
{
	s6e3fa0_dcs_write_seq_static(ctx, MCS_GAMMA_MODE, 0x01, 0x00, 0x01,
				     0x00, 0x01, 0x00, 0x80, 0x80, 0x80,
				     0x80, 0x80, 0x80, 0x80, 0x80, 0x80,
				     0x80, 0x80, 0x80, 0x80, 0x80, 0x80,
				     0x80, 0x80, 0x80, 0x80, 0x80, 0x80,
				     0x80, 0x80, 0x80, 0x00, 0x00, 0x00);
}

static void s6e3fa0_set_amoled_impulse_driving(struct s6e3fa0 *ctx)
{
	s6e3fa0_dcs_write_seq_static(ctx, MCS_AID, 0x00, 0x06, 0x00, 0x06);
}

static void s6e3fa0_set_elvss(struct s6e3fa0 *ctx)
{
	s6e3fa0_dcs_write_seq_static(ctx, MCS_ELVSSOPT, 0x88, 0x0a);
}

static void s6e3fa0_update_gamma(struct s6e3fa0 *ctx)
{
	s6e3fa0_dcs_write_seq_static(ctx, MCS_GAMMA_UPDATE, 0x03);
}

static void s6e3fa0_write_automatic_current_limit(struct s6e3fa0 *ctx)
{
	s6e3fa0_dcs_write_seq_static(ctx, DCS_WRITE_CABC, 0x02);
}

static void s6e3fa0_set_brightness_control(struct s6e3fa0 *ctx)
{
	s6e3fa0_set_gamma(ctx);
	s6e3fa0_set_amoled_impulse_driving(ctx);
	s6e3fa0_set_elvss(ctx);
	s6e3fa0_update_gamma(ctx);
	s6e3fa0_write_automatic_current_limit(ctx);
}

static void s6e3fa0_set_temperature(struct s6e3fa0 *ctx)
{
	s6e3fa0_dcs_write_seq_static(ctx, MCS_GLOBAL_PARAMETER, 0x05,
				     MCS_TEMPERATURE_SET, 0x19);
}

static void s6e3fa0_set_elvss_control(struct s6e3fa0 *ctx)
{
	s6e3fa0_set_temperature(ctx);
	s6e3fa0_set_elvss(ctx);
}

static void s6e3fa0_set_te_on(struct s6e3fa0 *ctx)
{
	s6e3fa0_dcs_write_seq_static(ctx, MIPI_DCS_SET_TEAR_ON, 0x00);
}

static void s6e3fa0_set_etc_and_write_vddm(struct s6e3fa0 *ctx)
{
	s6e3fa0_apply_level_2_key(ctx, true);
	s6e3fa0_dcs_write_seq(ctx, MCS_ERR_FG, 0x0c, 0x04,
			      MCS_TOUT2_HSYNC, 0x01,
			      MCS_GLOBAL_PARAMETER, 0x16,
			      MCS_VDDM, ctx->vddm);
	s6e3fa0_apply_level_2_key(ctx, false);
}

static void s6e3fa0_set_etc_condition(struct s6e3fa0 *ctx)
{
	s6e3fa0_set_te_on(ctx);
	s6e3fa0_set_etc_and_write_vddm(ctx);
}

static void s6e3fa0_panel_init(struct s6e3fa0 *ctx)
{
	s6e3fa0_set_common_control(ctx);
	s6e3fa0_set_brightness_control(ctx);
	s6e3fa0_set_elvss_control(ctx);
	s6e3fa0_set_etc_condition(ctx);

	msleep(120);
}

static int s6e3fa0_power_off(struct s6e3fa0 *ctx)
{
	gpiod_set_value_cansleep(ctx->reset_gpio, 0);

	return regulator_bulk_disable(ARRAY_SIZE(ctx->supplies), ctx->supplies);
}

static int s6e3fa0_power_on(struct s6e3fa0 *ctx)
{
	int ret;

	ret = regulator_bulk_enable(ARRAY_SIZE(ctx->supplies), ctx->supplies);
	if (ret)
		return ret;

	msleep(10);

	gpiod_set_value_cansleep(ctx->reset_gpio, 1);
	gpiod_set_value_cansleep(ctx->reset_gpio, 0);
	usleep_range(1000, 2000);
	gpiod_set_value_cansleep(ctx->reset_gpio, 1);

	msleep(5);

	return 0;
}

static void s6e3fa0_set_sequence(struct s6e3fa0 *ctx)
{
	struct mipi_dsi_device *dsi = to_mipi_dsi_device(ctx->dev);

	s6e3fa0_apply_level_1_key(ctx);
	mipi_dsi_dcs_exit_sleep_mode(dsi);
	msleep(20);

	s6e3fa0_read_mtp_id(ctx);
	s6e3fa0_read_vddm(ctx);

	s6e3fa0_panel_init(ctx);

	mipi_dsi_dcs_set_display_on(dsi);
}

static int s6e3fa0_prepare(struct drm_panel *panel)
{
	struct s6e3fa0 *ctx = panel_to_s6e3fa0(panel);
	int ret;

	ret = s6e3fa0_power_on(ctx);
	if (ret)
		return ret;

	s6e3fa0_set_sequence(ctx);

	return 0;
}

static int s6e3fa0_unprepare(struct drm_panel *panel)
{
	struct s6e3fa0 *ctx = panel_to_s6e3fa0(panel);

	return s6e3fa0_power_off(ctx);
}

static int s6e3fa0_disable(struct drm_panel *panel)
{
	struct s6e3fa0 *ctx = panel_to_s6e3fa0(panel);
	struct mipi_dsi_device *dsi = to_mipi_dsi_device(ctx->dev);
	int ret;

	ret = mipi_dsi_dcs_set_display_off(dsi);
	if (ret < 0)
		return ret;
	msleep(35);

	ret = mipi_dsi_dcs_enter_sleep_mode(dsi);
	if (ret < 0)
		return ret;
	msleep(120);

	return 0;
}

/* Timings from the vendor i80 (command mode) configuration */
static const struct drm_display_mode s6e3fa0_panel_mode = {
	.clock = (1080 + 1 + 1 + 2) * (1920 + 1 + 1 + 4) * 60 / 1000,
	.hdisplay = 1080,
	.hsync_start = 1080 + 1,
	.hsync_end = 1080 + 1 + 1,
	.htotal = 1080 + 1 + 1 + 2,
	.vdisplay = 1920,
	.vsync_start = 1920 + 1,
	.vsync_end = 1920 + 1 + 1,
	.vtotal = 1920 + 1 + 1 + 4,
	.width_mm = 71,
	.height_mm = 126,
};

static int s6e3fa0_get_modes(struct drm_panel *panel,
			     struct drm_connector *connector)
{
	struct drm_display_mode *mode;

	mode = drm_mode_duplicate(connector->dev, &s6e3fa0_panel_mode);
	if (!mode)
		return -ENOMEM;

	drm_mode_set_name(mode);

	mode->type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED;
	connector->display_info.width_mm = mode->width_mm;
	connector->display_info.height_mm = mode->height_mm;
	drm_mode_probed_add(connector, mode);

	return 1;
}

static const struct drm_panel_funcs s6e3fa0_drm_funcs = {
	.disable = s6e3fa0_disable,
	.prepare = s6e3fa0_prepare,
	.unprepare = s6e3fa0_unprepare,
	.get_modes = s6e3fa0_get_modes,
};

static int s6e3fa0_backlight_update_status(struct backlight_device *bl)
{
	struct mipi_dsi_device *dsi = bl_get_data(bl);
	int brightness = backlight_get_brightness(bl);

	return mipi_dsi_dcs_set_display_brightness(dsi, brightness);
}

static const struct backlight_ops s6e3fa0_bl_ops = {
	.update_status = s6e3fa0_backlight_update_status,
};

static struct backlight_device *
s6e3fa0_create_backlight(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	const struct backlight_properties props = {
		.type = BACKLIGHT_RAW,
		.brightness = S6E3FA0_DEFAULT_BRIGHTNESS,
		.max_brightness = S6E3FA0_MAX_BRIGHTNESS,
	};

	return devm_backlight_device_register(dev, dev_name(dev), dev, dsi,
					      &s6e3fa0_bl_ops, &props);
}

static int s6e3fa0_probe(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	struct s6e3fa0 *ctx;
	int ret;

	ctx = devm_kzalloc(dev, sizeof(*ctx), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;

	ctx->dev = dev;
	mipi_dsi_set_drvdata(dsi, ctx);

	dsi->lanes = 4;
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = MIPI_DSI_MODE_LPM | MIPI_DSI_CLOCK_NON_CONTINUOUS;

	ctx->supplies[0].supply = "vdd3";
	ctx->supplies[1].supply = "vci";
	ret = devm_regulator_bulk_get(dev, ARRAY_SIZE(ctx->supplies),
				      ctx->supplies);
	if (ret)
		return dev_err_probe(dev, ret, "failed to get regulators\n");

	ctx->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(ctx->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(ctx->reset_gpio),
				     "failed to get reset gpio\n");

	drm_panel_init(&ctx->panel, dev, &s6e3fa0_drm_funcs,
		       DRM_MODE_CONNECTOR_DSI);
	ctx->panel.prepare_prev_first = true;

	ctx->bl_dev = s6e3fa0_create_backlight(dsi);
	if (IS_ERR(ctx->bl_dev))
		return dev_err_probe(dev, PTR_ERR(ctx->bl_dev),
				     "failed to create backlight\n");

	ctx->panel.backlight = ctx->bl_dev;

	drm_panel_add(&ctx->panel);

	ret = mipi_dsi_attach(dsi);
	if (ret < 0) {
		dev_err(dev, "failed to attach to DSI host: %d\n", ret);
		drm_panel_remove(&ctx->panel);
		return ret;
	}

	return 0;
}

static void s6e3fa0_remove(struct mipi_dsi_device *dsi)
{
	struct s6e3fa0 *ctx = mipi_dsi_get_drvdata(dsi);
	int ret;

	ret = mipi_dsi_detach(dsi);
	if (ret < 0)
		dev_err(&dsi->dev, "failed to detach from DSI host: %d\n", ret);

	drm_panel_remove(&ctx->panel);
}

static const struct of_device_id s6e3fa0_of_match[] = {
	{ .compatible = "samsung,s6e3fa0" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, s6e3fa0_of_match);

static struct mipi_dsi_driver s6e3fa0_driver = {
	.probe = s6e3fa0_probe,
	.remove = s6e3fa0_remove,
	.driver = {
		.name = "panel-samsung-s6e3fa0",
		.of_match_table = s6e3fa0_of_match,
	},
};
module_mipi_dsi_driver(s6e3fa0_driver);

MODULE_AUTHOR("YoungJun Cho <yj44.cho@samsung.com>");
MODULE_DESCRIPTION("DRM driver for Samsung S6E3FA0 command mode DSI panel");
MODULE_LICENSE("GPL v2");
