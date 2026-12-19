// SPDX-License-Identifier: GPL-2.0-only

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <common.h>
#include <bselftest.h>
#include <net.h>
#include <string.h>

BSELFTEST_GLOBALS();

/* Compare with memcmp() so the tests don't depend on ether_addr_equal() */
#define assert_ethaddr_eq(a, b)                                              \
	do {                                                                 \
		total_tests++;                                               \
		if (memcmp((a)->addr, (b)->addr, ETH_ALEN)) {                \
			failed_tests++;                                      \
			pr_warn("%s:%d: %pM and %pM unexpectedly unequal\n", \
				__func__, __LINE__, (a)->addr, (b)->addr);   \
		}                                                            \
	} while (0)

#define ETHADDR(a0, a1, a2, a3, a4, a5) \
	((struct ethaddr){ .addr = { a0, a1, a2, a3, a4, a5 } })

static const struct ethaddr ethaddr_zero =
	ETHADDR(0x00, 0x00, 0x00, 0x00, 0x00, 0x00);
static const struct ethaddr ethaddr_bcast =
	ETHADDR(0xff, 0xff, 0xff, 0xff, 0xff, 0xff);
static const struct ethaddr ethaddr_sample =
	ETHADDR(0x00, 0x11, 0x22, 0x33, 0x44, 0x55);

static void test_eth_zero_addr(void)
{
	struct ethaddr addr = ethaddr_bcast;

	eth_zero_addr(&addr);
	assert_ethaddr_eq(&addr, &ethaddr_zero);
	assert_cond(is_zero_ether_addr(&addr));
}

static void test_eth_broadcast_addr(void)
{
	struct ethaddr addr = ethaddr_zero;

	eth_broadcast_addr(&addr);
	assert_ethaddr_eq(&addr, &ethaddr_bcast);
	assert_cond(is_broadcast_ether_addr(&addr));
}

static void test_ether_addr_equal(void)
{
	assert_cond(ether_addr_equal(&ethaddr_sample, &ethaddr_sample));
	assert_cond(!ether_addr_equal(&ethaddr_zero, &ethaddr_bcast));
}

static void test_is_zero_ether_addr(void)
{
	assert_cond(is_zero_ether_addr(&ethaddr_zero));
	assert_cond(!is_zero_ether_addr(&ethaddr_bcast));
}

static void test_is_broadcast_ether_addr(void)
{
	assert_cond(is_broadcast_ether_addr(&ethaddr_bcast));
	assert_cond(!is_broadcast_ether_addr(&ethaddr_zero));
}

static void test_is_multicast_ether_addr(void)
{
	struct ethaddr addr = ethaddr_zero;

	assert_cond(!is_multicast_ether_addr(&addr));

	addr.addr[0] = 0x01;
	assert_cond(is_multicast_ether_addr(&addr));

	addr.addr[0] = 0x03;
	assert_cond(is_multicast_ether_addr(&addr));

	addr.addr[0] = 0xfe;
	assert_cond(!is_multicast_ether_addr(&addr));

	addr = ethaddr_bcast;
	addr.addr[0] = 0xfe;
	assert_cond(!is_multicast_ether_addr(&addr));
}

static void test_is_local_ether_addr(void)
{
	struct ethaddr addr = ethaddr_zero;

	assert_cond(!is_local_ether_addr(&addr));

	addr.addr[0] = 0x02;
	assert_cond(is_local_ether_addr(&addr));

	addr.addr[0] = 0x03;
	assert_cond(is_local_ether_addr(&addr));

	addr.addr[0] = 0xfd;
	assert_cond(!is_local_ether_addr(&addr));

	addr = ethaddr_bcast;
	addr.addr[0] = 0xfd;
	assert_cond(!is_local_ether_addr(&addr));
}

static void test_ethaddr_bits(void)
{
	struct ethaddr addr = ethaddr_zero;

	addr.addr[0] = ETHADDR_MULTICAST_BIT;
	assert_cond(is_multicast_ether_addr(&addr));
	assert_cond(!is_local_ether_addr(&addr));

	addr.addr[0] = ETHADDR_LOCAL_BIT;
	assert_cond(!is_multicast_ether_addr(&addr));
	assert_cond(is_local_ether_addr(&addr));

	addr.addr[0] = ETHADDR_MULTICAST_BIT | ETHADDR_LOCAL_BIT;
	assert_cond(is_multicast_ether_addr(&addr));
	assert_cond(is_local_ether_addr(&addr));
}

static void test_is_valid_ether_addr(void)
{
	assert_cond(!is_valid_ether_addr(&ethaddr_zero));
	assert_cond(!is_valid_ether_addr(&ethaddr_bcast));
	assert_cond(!is_valid_ether_addr(
		&ETHADDR(0x01, 0x00, 0x00, 0x00, 0x00, 0x00)));
	assert_cond(is_valid_ether_addr(
		&ETHADDR(0x02, 0x00, 0x00, 0x00, 0x00, 0x00)));
	assert_cond(is_valid_ether_addr(&ethaddr_sample));
}

static void test_ether_addr_u64_conversion(void)
{
	struct ethaddr addr;

	assert_inteq(ether_addr_to_u64(&ethaddr_zero), 0ULL);
	assert_inteq(ether_addr_to_u64(&ethaddr_sample), 0x001122334455ULL);
	assert_inteq(ether_addr_to_u64(&ethaddr_bcast), 0xffffffffffffULL);

	u64_to_ether_addr(0x001122334455ULL, &addr);
	assert_ethaddr_eq(&addr, &ethaddr_sample);

	/* bits above the 48 address bits are ignored */
	u64_to_ether_addr(0xdead001122334455ULL, &addr);
	assert_ethaddr_eq(&addr, &ethaddr_sample);

	u64_to_ether_addr(ether_addr_to_u64(&ethaddr_bcast), &addr);
	assert_ethaddr_eq(&addr, &ethaddr_bcast);
}

static void test_ethaddr_from_be_words(void)
{
	struct ethaddr addr;

	ethaddr_from_be_words(&addr, 0x00112233, 0x4455);
	assert_ethaddr_eq(&addr, &ethaddr_sample);

	/* the upper 16 bits of lo are ignored */
	ethaddr_from_be_words(&addr, 0x00112233, 0xdead4455);
	assert_ethaddr_eq(&addr, &ethaddr_sample);

	ethaddr_from_be_words(&addr, 0x01020304, 0x0506);
	assert_ethaddr_eq(&addr, &ETHADDR(0x01, 0x02, 0x03, 0x04, 0x05, 0x06));

	ethaddr_from_be_words(&addr, 0, 0);
	assert_ethaddr_eq(&addr, &ethaddr_zero);

	ethaddr_from_be_words(&addr, 0xffffffff, 0xffffffff);
	assert_ethaddr_eq(&addr, &ethaddr_bcast);
}

static void test_ethaddr_from_le_words(void)
{
	struct ethaddr addr;

	ethaddr_from_le_words(&addr, 0x33221100, 0x5544);
	assert_ethaddr_eq(&addr, &ethaddr_sample);

	/* the upper 16 bits of lo are ignored */
	ethaddr_from_le_words(&addr, 0x33221100, 0xdead5544);
	assert_ethaddr_eq(&addr, &ethaddr_sample);

	ethaddr_from_le_words(&addr, 0x04030201, 0x0605);
	assert_ethaddr_eq(&addr, &ETHADDR(0x01, 0x02, 0x03, 0x04, 0x05, 0x06));

	ethaddr_from_le_words(&addr, 0, 0);
	assert_ethaddr_eq(&addr, &ethaddr_zero);

	ethaddr_from_le_words(&addr, 0xffffffff, 0xffffffff);
	assert_ethaddr_eq(&addr, &ethaddr_bcast);
}

static void test_eth_addr_inc(void)
{
	struct ethaddr addr = ethaddr_sample;

	eth_addr_inc(&addr);
	assert_ethaddr_eq(&addr, &ETHADDR(0x00, 0x11, 0x22, 0x33, 0x44, 0x56));

	addr = ETHADDR(0x00, 0x00, 0x00, 0x00, 0x00, 0xff);
	eth_addr_inc(&addr);
	assert_ethaddr_eq(&addr, &ETHADDR(0x00, 0x00, 0x00, 0x00, 0x01, 0x00));

	addr = ETHADDR(0x00, 0x00, 0x00, 0x00, 0xff, 0xff);
	eth_addr_inc(&addr);
	assert_ethaddr_eq(&addr, &ETHADDR(0x00, 0x00, 0x00, 0x01, 0x00, 0x00));

	addr = ethaddr_bcast;
	eth_addr_inc(&addr);
	assert_ethaddr_eq(&addr, &ethaddr_zero);
}

static void test_eth_addr_dec(void)
{
	struct ethaddr addr = ethaddr_sample;

	eth_addr_dec(&addr);
	assert_ethaddr_eq(&addr, &ETHADDR(0x00, 0x11, 0x22, 0x33, 0x44, 0x54));

	addr = ETHADDR(0x00, 0x00, 0x00, 0x00, 0x01, 0x00);
	eth_addr_dec(&addr);
	assert_ethaddr_eq(&addr, &ETHADDR(0x00, 0x00, 0x00, 0x00, 0x00, 0xff));

	addr = ETHADDR(0x00, 0x00, 0x00, 0x01, 0x00, 0x00);
	eth_addr_dec(&addr);
	assert_ethaddr_eq(&addr, &ETHADDR(0x00, 0x00, 0x00, 0x00, 0xff, 0xff));

	addr = ethaddr_zero;
	eth_addr_dec(&addr);
	assert_ethaddr_eq(&addr, &ethaddr_bcast);
}

static void test_eth_addr_add(void)
{
	struct ethaddr addr = ethaddr_sample;

	eth_addr_add(&addr, 0);
	assert_ethaddr_eq(&addr, &ethaddr_sample);

	eth_addr_add(&addr, 1);
	assert_ethaddr_eq(&addr, &ETHADDR(0x00, 0x11, 0x22, 0x33, 0x44, 0x56));

	eth_addr_add(&addr, -2);
	assert_ethaddr_eq(&addr, &ETHADDR(0x00, 0x11, 0x22, 0x33, 0x44, 0x54));

	addr = ETHADDR(0x00, 0x00, 0x00, 0x00, 0x00, 0xff);
	eth_addr_add(&addr, 0x101);
	assert_ethaddr_eq(&addr, &ETHADDR(0x00, 0x00, 0x00, 0x00, 0x02, 0x00));

	addr = ETHADDR(0x00, 0x00, 0x00, 0xff, 0xff, 0xff);
	eth_addr_add(&addr, 1);
	assert_ethaddr_eq(&addr, &ETHADDR(0x00, 0x00, 0x01, 0x00, 0x00, 0x00));

	addr = ethaddr_zero;
	eth_addr_add(&addr, -1);
	assert_ethaddr_eq(&addr, &ethaddr_bcast);
}

static void test_random_ether_addr(void)
{
	struct ethaddr addr;
	int i;

	for (i = 0; i < 16; i++) {
		random_ether_addr(&addr);
		assert_cond(!is_multicast_ether_addr(&addr));
		assert_cond(is_local_ether_addr(&addr));
	}
}

static void test_string_to_ethaddr(void)
{
	struct ethaddr addr = ethaddr_bcast;

	assert_inteq(string_to_ethaddr("00:11:22:33:44:55", &addr), 0);
	assert_ethaddr_eq(&addr, &ethaddr_sample);

	assert_inteq(string_to_ethaddr("AA:BB:CC:DD:EE:FF", &addr), 0);
	assert_ethaddr_eq(&addr, &ETHADDR(0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff));

	assert_inteq(string_to_ethaddr(NULL, &addr), -EINVAL);
	assert_ethaddr_eq(&addr, &ethaddr_zero);

	assert_inteq(string_to_ethaddr("", &addr), -EINVAL);
	assert_ethaddr_eq(&addr, &ethaddr_zero);

	assert_inteq(string_to_ethaddr("00:11:22:33:44", &addr), -EINVAL);
	assert_ethaddr_eq(&addr, &ethaddr_zero);

	assert_inteq(string_to_ethaddr("00:11:22:33:44:55:66", &addr), -EINVAL);
	assert_ethaddr_eq(&addr, &ethaddr_zero);

	addr = ethaddr_sample;
	assert_inteq(string_to_ethaddr("00-11-22-33-44-55", &addr), -EINVAL);
	assert_ethaddr_eq(&addr, &ethaddr_sample);
}

static void test_ethaddr(void)
{
	test_eth_zero_addr();
	test_eth_broadcast_addr();
	test_ether_addr_equal();
	test_is_zero_ether_addr();
	test_is_broadcast_ether_addr();
	test_is_multicast_ether_addr();
	test_is_local_ether_addr();
	test_ethaddr_bits();
	test_is_valid_ether_addr();
	test_ether_addr_u64_conversion();
	test_ethaddr_from_be_words();
	test_ethaddr_from_le_words();
	test_eth_addr_inc();
	test_eth_addr_dec();
	test_eth_addr_add();
	test_random_ether_addr();
	test_string_to_ethaddr();
}
bselftest(parser, test_ethaddr);
