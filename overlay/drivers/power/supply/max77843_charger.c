// SPDX-License-Identifier: GPL-2.0+
//
// Battery charger driver for Maxim MAX77843/MAX77803

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/power_supply.h>
#include <linux/regmap.h>
#include <linux/mfd/max77693-common.h>
#include <linux/mfd/max77843-private.h>

#define MAX77843_CHARGER_NAME		"max77843-charger"
#define MAX77843_CHG_INT_OK_DETBAT	BIT(2)	/* BATP_OK */

struct max77843_charger {
	struct device		*dev;
	struct max77693_dev	*max77843;
	struct power_supply	*charger;
};

static int max77843_chg_get_state(struct regmap *regmap, int *val)
{
	unsigned int data;
	int ret;

	ret = regmap_read(regmap, MAX77843_CHG_REG_CHG_DTLS_01, &data);
	if (ret)
		return ret;

	switch (data & MAX77843_CHG_DTLS_MASK) {
	case MAX77843_CHG_PQ_MODE:
	case MAX77843_CHG_CC_MODE:
	case MAX77843_CHG_CV_MODE:
		*val = POWER_SUPPLY_STATUS_CHARGING;
		break;
	case MAX77843_CHG_TO_MODE:
	case MAX77843_CHG_DO_MODE:
		*val = POWER_SUPPLY_STATUS_FULL;
		break;
	case MAX77843_CHG_HT_MODE:
	case MAX77843_CHG_TF_MODE:
	case MAX77843_CHG_TS_MODE:
		*val = POWER_SUPPLY_STATUS_NOT_CHARGING;
		break;
	case MAX77843_CHG_OFF_MODE:
	case 0x0a:
	case 0x0b:
		*val = POWER_SUPPLY_STATUS_DISCHARGING;
		break;
	default:
		*val = POWER_SUPPLY_STATUS_UNKNOWN;
		break;
	}

	return 0;
}

static int max77843_chg_get_charge_type(struct regmap *regmap, int *val)
{
	unsigned int data;
	int ret;

	ret = regmap_read(regmap, MAX77843_CHG_REG_CHG_DTLS_01, &data);
	if (ret)
		return ret;

	switch (data & MAX77843_CHG_DTLS_MASK) {
	case MAX77843_CHG_PQ_MODE:
		*val = POWER_SUPPLY_CHARGE_TYPE_TRICKLE;
		break;
	case MAX77843_CHG_CC_MODE:
	case MAX77843_CHG_CV_MODE:
	case MAX77843_CHG_HT_MODE:
		*val = POWER_SUPPLY_CHARGE_TYPE_FAST;
		break;
	default:
		*val = POWER_SUPPLY_CHARGE_TYPE_NONE;
		break;
	}

	return 0;
}

static int max77843_chg_get_health(struct regmap *regmap, int *val)
{
	unsigned int data;
	int ret;

	ret = regmap_read(regmap, MAX77843_CHG_REG_CHG_DTLS_01, &data);
	if (ret)
		return ret;

	switch ((data & 0x70) >> 4) {
	case 0x00:
		*val = POWER_SUPPLY_HEALTH_UNSPEC_FAILURE;
		break;
	case 0x02:
		*val = POWER_SUPPLY_HEALTH_DEAD;
		break;
	case 0x05:
		*val = POWER_SUPPLY_HEALTH_OVERVOLTAGE;
		break;
	case 0x01:
	case 0x03:
	case 0x04:
		*val = POWER_SUPPLY_HEALTH_GOOD;
		break;
	default:
		*val = POWER_SUPPLY_HEALTH_UNKNOWN;
		break;
	}

	return 0;
}

static int max77843_chg_get_present(struct regmap *regmap, int *val)
{
	unsigned int data;
	int ret;

	ret = regmap_read(regmap, MAX77843_CHG_REG_CHG_INT_OK, &data);
	if (ret)
		return ret;

	*val = (data & MAX77843_CHG_INT_OK_DETBAT) ? 1 : 0;

	return 0;
}

static int max77843_chg_get_online(struct regmap *regmap, int *val)
{
	unsigned int data;
	int ret;

	ret = regmap_read(regmap, MAX77843_CHG_REG_CHG_INT_OK, &data);
	if (ret)
		return ret;

	*val = (data & MAX77843_CHG_CHGIN_OK) ? 1 : 0;

	return 0;
}

static int max77843_chg_get_input_current_limit(struct regmap *regmap,
						int *val)
{
	unsigned int data;
	int ret;

	ret = regmap_read(regmap, MAX77843_CHG_REG_CHG_CNFG_09, &data);
	if (ret)
		return ret;

	*val = (data & 0x7f) * 20000; /* 20mA steps */

	return 0;
}

static int max77843_chg_get_fast_charge_current(struct regmap *regmap,
						int *val)
{
	unsigned int data;
	int ret;

	ret = regmap_read(regmap, MAX77843_CHG_REG_CHG_CNFG_02, &data);
	if (ret)
		return ret;

	data &= MAX77843_CHG_FAST_CHG_CURRENT_MASK;
	*val = data * 33300; /* 33.3mA steps */

	return 0;
}

static enum power_supply_property max77843_charger_props[] = {
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_CHARGE_TYPE,
	POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT_MAX,
	POWER_SUPPLY_PROP_MODEL_NAME,
	POWER_SUPPLY_PROP_MANUFACTURER,
};

static int max77843_charger_get_property(struct power_supply *psy,
					 enum power_supply_property psp,
					 union power_supply_propval *val)
{
	struct max77843_charger *chg = power_supply_get_drvdata(psy);
	struct regmap *regmap = chg->max77843->regmap_chg;

	switch (psp) {
	case POWER_SUPPLY_PROP_STATUS:
		return max77843_chg_get_state(regmap, &val->intval);
	case POWER_SUPPLY_PROP_CHARGE_TYPE:
		return max77843_chg_get_charge_type(regmap, &val->intval);
	case POWER_SUPPLY_PROP_HEALTH:
		return max77843_chg_get_health(regmap, &val->intval);
	case POWER_SUPPLY_PROP_PRESENT:
		return max77843_chg_get_present(regmap, &val->intval);
	case POWER_SUPPLY_PROP_ONLINE:
		return max77843_chg_get_online(regmap, &val->intval);
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
		return max77843_chg_get_input_current_limit(regmap,
							    &val->intval);
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT_MAX:
		return max77843_chg_get_fast_charge_current(regmap,
							    &val->intval);
	case POWER_SUPPLY_PROP_MODEL_NAME:
		val->strval = "MAX77803";
		return 0;
	case POWER_SUPPLY_PROP_MANUFACTURER:
		val->strval = "Maxim Integrated";
		return 0;
	default:
		return -EINVAL;
	}
}

static const struct power_supply_desc max77843_charger_desc = {
	.name		= MAX77843_CHARGER_NAME,
	.type		= POWER_SUPPLY_TYPE_BATTERY,
	.properties	= max77843_charger_props,
	.num_properties	= ARRAY_SIZE(max77843_charger_props),
	.get_property	= max77843_charger_get_property,
};

/* Defaults from the ha3g vendor charger driver */
static int max77843_chg_hw_init(struct max77843_charger *chg)
{
	struct regmap *regmap = chg->max77843->regmap_chg;
	int ret;

	/* Unlock protected charger registers */
	ret = regmap_write(regmap, MAX77843_CHG_REG_CHG_CNFG_06,
			   MAX77843_CHG_WRITE_CAP_UNBLOCK);
	if (ret)
		return ret;

	/* Fast charge timer off, restart threshold disabled */
	ret = regmap_write(regmap, MAX77843_CHG_REG_CHG_CNFG_01,
			   MAX77843_CHG_RESTART_THRESHOLD_DISABLE);
	if (ret)
		return ret;

	/* Top-off timer 40 min, top-off current 100mA */
	ret = regmap_write(regmap, MAX77843_CHG_REG_CHG_CNFG_03, 0x20);
	if (ret)
		return ret;

	/* CV 4.35V, minimum system voltage 3.6V */
	ret = regmap_write(regmap, MAX77843_CHG_REG_CHG_CNFG_04, 0xdd);
	if (ret)
		return ret;

	/* OTG current limit 1500mA */
	ret = regmap_update_bits(regmap, MAX77843_CHG_REG_CHG_CNFG_02,
				 BIT(7), BIT(7));
	if (ret)
		return ret;

	/* Enable charger and buck */
	return regmap_update_bits(regmap, MAX77843_CHG_REG_CHG_CNFG_00,
				  MAX77843_CHG_MASK | MAX77843_CHG_BUCK_MASK,
				  MAX77843_CHG_ENABLE);
}

static int max77843_charger_probe(struct platform_device *pdev)
{
	struct max77693_dev *max77843 = dev_get_drvdata(pdev->dev.parent);
	struct max77843_charger *chg;
	struct power_supply_config psy_cfg = {};
	int ret;

	if (!max77843 || !max77843->regmap_chg)
		return -EINVAL;

	chg = devm_kzalloc(&pdev->dev, sizeof(*chg), GFP_KERNEL);
	if (!chg)
		return -ENOMEM;

	chg->dev = &pdev->dev;
	chg->max77843 = max77843;
	platform_set_drvdata(pdev, chg);

	ret = max77843_chg_hw_init(chg);
	if (ret)
		return dev_err_probe(&pdev->dev, ret,
				     "failed to initialize charger\n");

	psy_cfg.drv_data = chg;
	psy_cfg.of_node = pdev->dev.of_node;
	chg->charger = devm_power_supply_register(&pdev->dev,
						  &max77843_charger_desc,
						  &psy_cfg);
	if (IS_ERR(chg->charger))
		return dev_err_probe(&pdev->dev, PTR_ERR(chg->charger),
				     "failed to register power supply\n");

	return 0;
}

static const struct platform_device_id max77843_charger_id[] = {
	{ "max77843-charger", },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(platform, max77843_charger_id);

static const struct of_device_id max77843_charger_of_match[] = {
	{ .compatible = "maxim,max77843-charger", },
	{ .compatible = "maxim,max77803-charger", },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, max77843_charger_of_match);

static struct platform_driver max77843_charger_driver = {
	.driver = {
		.name		= "max77843-charger",
		.of_match_table	= max77843_charger_of_match,
	},
	.probe		= max77843_charger_probe,
	.id_table	= max77843_charger_id,
};
module_platform_driver(max77843_charger_driver);

MODULE_AUTHOR("Freebuff");
MODULE_DESCRIPTION("Maxim MAX77843/MAX77803 charger driver");
MODULE_LICENSE("GPL");
