// SPDX-License-Identifier: GPL-2.0-only

#include "barebox-info.h"
#include <common.h>
#include <net.h>
#include <tlv/tlv.h>
#include <param.h>
#include <string.h>


int tlv_handle_serial(struct tlv_device *dev, struct tlv_mapping *map, u16 len, const u8 *val)
{
	const char *str;

	str = __tlv_format_str(dev, map, len, val);
	if (!str)
		return -ENOMEM;

	barebox_set_serial_number(str);
	return 0;
}

int tlv_handle_eth_address(struct tlv_device *dev, struct tlv_mapping *map, u16 len, const u8 *val)
{
	int ret;
	int i;

	if (len % ETH_ALEN != 0)
		return -EINVAL;

	for (i = 0; i < len / ETH_ALEN; i++) {
		eth_register_ethaddr(i, (const struct ethaddr *)(val + i * ETH_ALEN));
		ret = tlv_format_mac(dev, map, ETH_ALEN, val + i * ETH_ALEN);
		if (ret < 0)
			return ret;
	}
	return 0;
}

int tlv_handle_eth_address_seq(struct tlv_device *dev, struct tlv_mapping *map, u16 len, const u8 *val)
{
	struct ethaddr ethaddr;
	int eth_count;
	int ret;

	eth_count = *val;

	if (len != 1 + ETH_ALEN)
		return -EINVAL;

	memcpy(ethaddr.addr, val + 1, ETH_ALEN);

	for (int i = 0; i < eth_count; i++, eth_addr_inc(&ethaddr)) {
		eth_register_ethaddr(i, &ethaddr);
		ret = tlv_format_mac(dev, map, ETH_ALEN, ethaddr.addr);
		if (ret < 0)
			return ret;
	}

	return 0;
}

static const char *__tlv_format(struct tlv_device *dev, struct tlv_mapping *map, char *buf)
{
	struct param_d *param;
	int ret;

	if (!buf)
		return NULL;

	param = dev_add_param_fixed(&dev->dev, map->prop, NULL);
	if (IS_ERR(param)) {
		free(buf);
		return NULL;
	}

	param->value = buf; /* pass ownership */

	ret = of_append_property(tlv_of_node(dev), map->prop, buf, strlen(buf) + 1);
	if (ret)
		return NULL;

	return buf;
}

#define tlv_format(tlvdev, map, ...) ({ __tlv_format(tlvdev, map, basprintf(__VA_ARGS__)) ? 0 : -ENOMEM; })

const char * __tlv_format_str(struct tlv_device *dev, struct tlv_mapping *map, u16 len, const u8 *val)
{
	return __tlv_format(dev, map, basprintf("%.*s", len, val));
}

int tlv_format_str(struct tlv_device *dev, struct tlv_mapping *map, u16 len, const u8 *val)
{
	return __tlv_format_str(dev, map, len, val) ? 0 : -ENOMEM;
}

int tlv_format_hex(struct tlv_device *dev, struct tlv_mapping *map, u16 len, const u8 *val)
{
	return tlv_format(dev, map, "%*ph", len, val);
}

int tlv_format_blob(struct tlv_device *dev, struct tlv_mapping *map, u16 len, const u8 *val)
{
	struct param_d *param;

	param = dev_add_param_fixed(&dev->dev, map->prop, NULL);
	if (!IS_ERR(param))
		param->value = basprintf("%*phN", len, val);

	return of_append_property(tlv_of_node(dev), map->prop, val, len);
}

static struct device_node *of_append_node(struct device_node *root, const char *name)
{
	struct device_node *np;

	np = of_get_child_by_name(root, name);
	if (np)
		return np;

	return of_new_node(root, name);
}

/*
 * Each address is looked up among all previous ones when added, so limit
 * their number to keep a crafted TLV from taking ages to parse
 */
#define TLV_MAX_ETH_ADDRESSES	256

/* add a single address-<num> entry to the property */
int tlv_format_mac(struct tlv_device *dev, struct tlv_mapping *map, u16 len, const u8 *val)
{
	struct device_node *np = tlv_of_node(dev);
	struct property *pp;
	char propname[sizeof("address-4294967295")];
	int base = 0, ret;

	if (len != ETH_ALEN)
		return -EINVAL;

	np = of_append_node(np, map->prop);
	if (!np)
		return -ENOMEM;

	for_each_property_of_node(np, pp)
		base++;

	if (base >= TLV_MAX_ETH_ADDRESSES)
		return -E2BIG;

	snprintf(propname, sizeof(propname), "address-%u", base);
	ret = of_property_sprintf(np, propname, "%*phC", ETH_ALEN, val);
	if (ret < 0)
		return ret;

	return 0;
}

int tlv_format_dec(struct tlv_device *dev, struct tlv_mapping *map, u16 len, const u8 *val)
{
	switch (len) {
	case 1:
		return tlv_format(dev, map, "%u", *(u8 *)val);
	case 2:
		return tlv_format(dev, map, "%u", get_unaligned_be16(val));
	case 4:
		return tlv_format(dev, map, "%u", get_unaligned_be32(val));
	case 8:
		return tlv_format(dev, map, "%llu", get_unaligned_be64(val));
	default:
		return tlv_format_hex(dev, map, len, val);
	}
}

int tlv_bind_soc_uid(struct tlv_device *dev, struct tlv_mapping *map, u16 len, const u8 *val)
{
	const void *soc_uid = 0;
	size_t soc_uid_len = 0;

	if (barebox_get_soc_uid_bin(&soc_uid, &soc_uid_len))
		return -EACCES;

	if (soc_uid && (size_t)len == soc_uid_len && !memcmp(val, soc_uid, len))
		return tlv_format(dev, map, "%*phN", len, val);

	dev_err(&dev->dev, "%s: tlv bound to SoC UID %*phN, got %*phN\n", __func__,
		len, val, (int)soc_uid_len, soc_uid);

	return -EACCES;
}

struct tlv_mapping barebox_tlv_v1_mappings[] = {
	/* Detailed release information string for the device */
	{ 0x0002, tlv_format_str, "device-hardware-release" },
	/* UNIX timestamp of fabrication */
	{ 0x0003, tlv_format_timestamp, "factory-timestamp" },
	/* Device serial number string */
	{ 0x0004, tlv_handle_serial, "device-serial-number"},
	/* Modification: 0: Device unmodified; 1: undocumented modifications */
	{ 0x0005, tlv_format_dec, "modification" },
	/* a comma separated list of features */
	{ 0x0006, tlv_format_str, "featureset" },
	/* Printed Circuit Board Assembly serial number string */
	{ 0x0007, tlv_format_str, "pcba-serial-number"},
	/* Printed Circuit Board Assembly hardware release */
	{ 0x0008, tlv_format_str, "pcba-hardware-release"},
	/* A list of Ethernet addresses or a single Ethernet address */
	{ 0x0011, tlv_handle_eth_address, "ethernet-address" },
	/* A sequence of subsequent Ethernet addresses, by number and starting address */
	{ 0x0012, tlv_handle_eth_address_seq, "ethernet-address" },
	/* Reject TLV if supplied binary data does not match UID SoC register */
	{ 0x0024, tlv_bind_soc_uid, "bound-soc-uid"},
	{ /* sentintel */ },
};

static struct tlv_mapping *mappings[] = { barebox_tlv_v1_mappings, NULL };
static struct of_device_id of_matches[] = {
	{ .compatible = "barebox,tlv-v1" },
	{ /* sentinel */}
};
static struct of_device_id of_matches_signed[] = {
	{ .compatible = "barebox,tlv-v1-signed" },
	{ /* sentinel */ }
};

static struct tlv_decoder barebox_tlv_v1 = {
	.magic = TLV_MAGIC_BAREBOX_V1,
	.driver.name = "barebox-tlv-v1",
	.driver.of_compatible = of_matches,
	.mappings = mappings,
	.signature_keyring = NULL,
};

static struct tlv_decoder barebox_tlv_v1_signed = {
	.magic = TLV_MAGIC_BAREBOX_V1_SIGNED,
	.driver.name = "barebox-tlv-v1-signed",
	.driver.of_compatible = of_matches_signed,
	.mappings = mappings,
	.signature_keyring = "tlv-generic",
};

static int tlv_register_default(void)
{
	int err;

	err = tlv_register_decoder(&barebox_tlv_v1);
	if (err)
		return err;
	if (IS_ENABLED(CONFIG_TLV_SIGNATURE)) {
		err = tlv_register_decoder(&barebox_tlv_v1_signed);
		if (err)
			return err;
	}
	return 0;
}
late_initcall(tlv_register_default);
