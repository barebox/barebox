// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Copyright (C) 2005-2006 Atmel Corporation
 */
#include <common.h>

/*
 * The barebox networking stack is a little weird.  It seems like the
 * networking core allocates receive buffers up front without any
 * regard to the hardware that's supposed to actually receive those
 * packets.
 *
 * The MACB receives packets into 128-byte receive buffers, so the
 * buffers allocated by the core isn't very practical to use.  We'll
 * allocate our own, but we need one such buffer in case a packet
 * wraps around the DMA ring so that we have to copy it.
 *
 * Therefore, define CFG_RX_ETH_BUFFER to 1 in the board-specific
 * configuration header.  This way, the core allocates one RX buffer
 * and one TX buffer, each of which can hold a ethernet packet of
 * maximum size.
 *
 * For some reason, the networking core unconditionally specifies a
 * 32-byte packet "alignment" (which really should be called
 * "padding").  MACB shouldn't need that, but we'll refrain from any
 * core modifications here...
 */

#include <net.h>
#include <clock.h>
#include <dma.h>
#include <malloc.h>
#include <xfuncs.h>
#include <init.h>
#include <errno.h>
#include <io.h>
#include <platform_data/macb.h>
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/err.h>
#include <linux/phy.h>
#include <of_net.h>

#include "macb.h"

#define MACB_RX_BUFFER_SIZE	128
#define RX_BUFFER_MULTIPLE	64  /* bytes */
#define RX_NB_PACKET		10
#define TX_RING_SIZE		2 /* must be power of 2 */
#define GEM_Q1_DESCS		2

#define RX_RING_BYTES(bp)	(sizeof(struct macb_dma_desc) * bp->rx_ring_size)
#define TX_RING_BYTES		(sizeof(struct macb_dma_desc) * TX_RING_SIZE)
#define GEM_Q1_DESC_BYTES	(sizeof(struct macb_dma_desc) * GEM_Q1_DESCS)

struct macb_config {
	int (*txclk_init)(struct device *dev, struct clk **tx_clk);
};

struct macb_device {
	void			__iomem *regs;

	unsigned int		rx_tail;
	unsigned int		tx_head;

	void			*rx_buffer;
	dma_addr_t		rx_buffer_phys;
	void			*tx_buffer;
	void			*rx_packet_buf;
	struct macb_dma_desc	*rx_ring;
	dma_addr_t		rx_ring_phys;
	struct macb_dma_desc	*tx_ring;
	dma_addr_t		tx_ring_phys;
	struct macb_dma_desc	*gem_q1_descs;
	dma_addr_t		gem_q1_descs_phys;

	int			rx_buffer_size;
	int			rx_ring_size;

	int			phy_addr;

	struct clk		*pclk, *hclk, *txclk, *rxclk;
	struct device		*dev;
	struct eth_device	netdev;

	phy_interface_t		interface;

	struct mii_bus	miibus;

	unsigned int		phy_flags;

	bool			is_gem;
};

static inline bool macb_is_gem(struct macb_device *macb)
{
	return macb->is_gem;
}

static inline bool read_is_gem(struct macb_device *macb)
{
	return MACB_BFEXT(IDNUM, macb_readl(macb, MID)) >= 0x2;
}

static int macb_send(struct eth_device *edev, void *packet,
		     int length)
{
	struct macb_device *macb = edev->priv;
	unsigned long ctrl;
	int ret = 0;
	uint64_t start;
	unsigned int tx_head = macb->tx_head;
	dma_addr_t packet_dma;

	ctrl = MACB_BF(TX_FRMLEN, length);
	ctrl |= MACB_BIT(TX_LAST);

	if (tx_head == (TX_RING_SIZE - 1)) {
		ctrl |= MACB_BIT(TX_WRAP);
		macb->tx_head = 0;
	} else {
		macb->tx_head++;
	}

	packet_dma = dma_map_single(macb->dev, packet, length, DMA_TO_DEVICE);
	if (dma_mapping_error(macb->dev, packet_dma))
		return -EFAULT;

	writel(ctrl, &macb->tx_ring[tx_head].ctrl);
	writel(packet_dma, &macb->tx_ring[tx_head].addr);
	macb_writel(macb, NCR, MACB_BIT(TE) | MACB_BIT(RE) | MACB_BIT(TSTART));

	start = get_time_ns();
	ret = -ETIMEDOUT;
	do {
		ctrl = readl(&macb->tx_ring[tx_head].ctrl);
		if (ctrl & MACB_BIT(TX_USED)) {
			ret = 0;
			break;
		}
	} while (!is_timeout(start, 100 * MSECOND));

	dma_unmap_single(macb->dev, packet_dma, length, DMA_TO_DEVICE);

	if (ctrl & MACB_BIT(TX_UNDERRUN))
		dev_err(macb->dev, "TX underrun\n");
	if (ctrl & MACB_BIT(TX_BUF_EXHAUSTED))
		dev_err(macb->dev, "TX buffers exhausted in mid frame\n");
	if (ret)
		dev_err(macb->dev,"TX timeout\n");

	return ret;
}

static void reclaim_rx_buffers(struct macb_device *macb,
			       unsigned int new_tail)
{
	unsigned int i;

	i = macb->rx_tail;
	while (i > new_tail) {
		clrbits_le32(&macb->rx_ring[i].addr, MACB_BIT(RX_USED));
		i++;
		if (i > macb->rx_ring_size)
			i = 0;
	}

	while (i < new_tail) {
		clrbits_le32(&macb->rx_ring[i].addr, MACB_BIT(RX_USED));
		i++;
	}

	macb->rx_tail = new_tail;
}

static void gem_recv(struct eth_device *edev)
{
	struct macb_device *macb = edev->priv;
	dma_addr_t buffer;
	int length;
	u32 status;

	for (;;) {
		if (!(readl(&macb->rx_ring[macb->rx_tail].addr) & MACB_BIT(RX_USED)))
			return;

		status = readl(&macb->rx_ring[macb->rx_tail].ctrl);
		length = MACB_BFEXT(RX_FRMLEN, status);
		buffer = macb->rx_buffer_phys + macb->rx_buffer_size * macb->rx_tail;
		dma_sync_single_for_cpu(macb->dev, buffer, length, DMA_FROM_DEVICE);
		net_receive(edev,
			    macb->rx_buffer + macb->rx_buffer_size * macb->rx_tail,
			    length);
		dma_sync_single_for_device(macb->dev, buffer, length, DMA_FROM_DEVICE);
		clrbits_le32(&macb->rx_ring[macb->rx_tail].addr, MACB_BIT(RX_USED));

		macb->rx_tail++;
		if (macb->rx_tail >= macb->rx_ring_size)
			macb->rx_tail = 0;
	}
}

static void macb_recv(struct eth_device *edev)
{
	struct macb_device *macb = edev->priv;
	unsigned int rx_tail = macb->rx_tail;
	dma_addr_t buffer;
	int length;
	int wrapped = 0;
	u32 status;

	for (;;) {
		if (!(readl(&macb->rx_ring[rx_tail].addr) & MACB_BIT(RX_USED)))
			return;

		status = readl(&macb->rx_ring[rx_tail].ctrl);
		if (status & MACB_BIT(RX_SOF)) {
			if (rx_tail != macb->rx_tail)
				reclaim_rx_buffers(macb, rx_tail);
			wrapped = 0;
		}

		if (status & MACB_BIT(RX_EOF)) {
			buffer = macb->rx_buffer_phys + macb->rx_buffer_size * macb->rx_tail;
			length = MACB_BFEXT(RX_FRMLEN, status);
			if (wrapped) {
				unsigned int headlen, taillen;

				headlen = macb->rx_buffer_size * (macb->rx_ring_size
						 - macb->rx_tail);
				taillen = length - headlen;
				dma_sync_single_for_cpu(macb->dev, buffer, headlen, DMA_FROM_DEVICE);
				memcpy(macb->rx_packet_buf,
				       macb->rx_buffer + macb->rx_buffer_size * macb->rx_tail,
				       headlen);
				dma_sync_single_for_cpu(macb->dev, macb->rx_buffer_phys,
							taillen, DMA_FROM_DEVICE);
				memcpy(macb->rx_packet_buf + headlen, macb->rx_buffer, taillen);
				dma_sync_single_for_device(macb->dev, buffer, headlen, DMA_FROM_DEVICE);
				dma_sync_single_for_device(macb->dev, macb->rx_buffer_phys,
							taillen, DMA_FROM_DEVICE);
				net_receive(edev, macb->rx_packet_buf, length);
			} else {
				dma_sync_single_for_cpu(macb->dev, buffer, length, DMA_FROM_DEVICE);
				net_receive(edev,
					    macb->rx_buffer + macb->rx_buffer_size * macb->rx_tail,
					    length);
				dma_sync_single_for_device(macb->dev, buffer, length, DMA_FROM_DEVICE);
			}
			if (++rx_tail >= macb->rx_ring_size)
				rx_tail = 0;
			reclaim_rx_buffers(macb, rx_tail);
		} else {
			if (++rx_tail >= macb->rx_ring_size) {
				wrapped = 1;
				rx_tail = 0;
			}
		}
	}
}

static int macb_set_tx_clk(struct macb_device *macb, int speed)
{
	int rate;
	int rate_rounded;

	if (!macb->txclk) {
		dev_dbg(macb->dev, "txclk not available\n");
		return 0;
	}

	switch (speed) {
	case SPEED_10:
		rate = 2500000;
		break;
	case SPEED_100:
		rate = 25000000;
		break;
	case SPEED_1000:
		rate = 125000000;
		break;
	default:
		return -EINVAL;
	}

	rate_rounded = clk_round_rate(macb->txclk, rate);
	if (rate_rounded <= 0)
		return -EINVAL;

	return clk_set_rate(macb->txclk, rate_rounded);
}

static void macb_adjust_link(struct eth_device *edev)
{
	struct macb_device *macb = edev->priv;
	int err;
	u32 reg;

	reg = macb_readl(macb, NCFGR);
	reg &= ~(MACB_BIT(SPD) | MACB_BIT(FD));
	if (macb_is_gem(macb))
		reg &= ~GEM_BIT(GBE);

	if (edev->phydev->duplex)
		reg |= MACB_BIT(FD);
	if (edev->phydev->speed == SPEED_100)
		reg |= MACB_BIT(SPD);
	if (edev->phydev->speed == SPEED_1000)
		reg |= GEM_BIT(GBE);

	macb_or_gem_writel(macb, NCFGR, reg);

	err = macb_set_tx_clk(macb, edev->phydev->speed);
	if (err)
		dev_warn(macb->dev, "cannot set txclk\n");
}

static int macb_open(struct eth_device *edev)
{
	struct macb_device *macb = edev->priv;

	/* Enable TX and RX */
	macb_writel(macb, NCR, MACB_BIT(TE) | MACB_BIT(RE));

	/* Obtain the PHY's address/id */
	return phy_device_connect(edev, &macb->miibus, macb->phy_addr,
			       macb_adjust_link, macb->phy_flags,
			       macb->interface);
}

/*
 * Configure the receive DMA engine
 * - use the correct receive buffer size
 * - set the possibility to use INCR16 bursts
 *   (if not supported by FIFO, it will fallback to default)
 * - set both rx/tx packet buffers to full memory size
 * - set discard rx packets if no DMA resource
 * These are configurable parameters for GEM.
 */
static void macb_configure_dma(struct macb_device *bp)
{
	u32 dmacfg;

	if (macb_is_gem(bp)) {
		dmacfg = gem_readl(bp, DMACFG) & ~GEM_BF(RXBS, -1L);
		dmacfg |= GEM_BF(RXBS, bp->rx_buffer_size / RX_BUFFER_MULTIPLE);
		dmacfg |= GEM_BIT(TXPBMS) | GEM_BF(RXBMS, -1L);
		dmacfg |= GEM_BIT(DDRP);
		dmacfg &= ~GEM_BIT(ENDIA);
		gem_writel(bp, DMACFG, dmacfg);
	}
}

static int gmac_init_dummy_tx_queues(struct macb_device *macb)
{
	int i, num_queues = 1;
	u32 queue_mask;

	/* bit 0 is never set but queue 0 always exists */
	queue_mask = gem_readl(macb, DCFG6) & 0xff;
	queue_mask |= 0x1;

	for (i = 1; i < MACB_MAX_QUEUES; i++)
		if (queue_mask & (1 << i))
			num_queues++;

	writel(0, &macb->gem_q1_descs[0].addr);
	writel(MACB_BIT(TX_WRAP) | MACB_BIT(TX_LAST) | MACB_BIT(TX_USED),
	       &macb->gem_q1_descs[0].ctrl);

	for (i = 1; i < num_queues; i++)
		gem_writel_queue_TBQP(macb, macb->gem_q1_descs_phys, i - 1);

	return 0;
}

static int macb_init(struct macb_device *macb)
{
	unsigned long paddr, val = 0;
	int i;

	/*
	 * macb_halt should have been called at some point before now,
	 * so we'll assume the controller is idle.
	 */
	macb->rx_buffer_phys = dma_map_single(macb->dev, macb->rx_buffer,
					      macb->rx_buffer_size * macb->rx_ring_size,
					      DMA_FROM_DEVICE);
	if (dma_mapping_error(macb->dev, macb->rx_buffer_phys))
		return -EFAULT;

	/* initialize DMA descriptors */
	paddr = macb->rx_buffer_phys;
	for (i = 0; i < macb->rx_ring_size; i++) {
		writel(paddr, &macb->rx_ring[i].addr);
		writel(0, &macb->rx_ring[i].ctrl);
		paddr += macb->rx_buffer_size;
	}
	setbits_le32(&macb->rx_ring[macb->rx_ring_size - 1].addr, MACB_BIT(RX_WRAP));

	for (i = 0; i < TX_RING_SIZE; i++) {
		writel(0, &macb->tx_ring[i].addr);
		writel(MACB_BIT(TX_USED), &macb->tx_ring[i].ctrl);
	}
	setbits_le32(&macb->tx_ring[TX_RING_SIZE - 1].addr, MACB_BIT(TX_WRAP));

	macb->rx_tail = macb->tx_head = 0;

	macb_configure_dma(macb);

	macb_writel(macb, RBQP, macb->rx_ring_phys);
	macb_writel(macb, TBQP, macb->tx_ring_phys);

	if (macb->is_gem && macb->gem_q1_descs) {
		gmac_init_dummy_tx_queues(macb);

		/* Disable the second priority rx queue */
		writel(MACB_BIT(RX_USED) | MACB_BIT(RX_WRAP), &macb->gem_q1_descs[1].addr);
		writel(0, &macb->gem_q1_descs[1].ctrl);

		gem_writel(macb, RQ1, (ulong)&macb->gem_q1_descs[1]);
	}

	switch(macb->interface) {
	case PHY_INTERFACE_MODE_RGMII:
		val = GEM_BIT(RGMII);
		break;
	case PHY_INTERFACE_MODE_RMII:
		if (IS_ENABLED(CONFIG_ARCH_AT91))
			if (macb_is_gem(macb))
				val = GEM_BIT(RGMII);
			else
				val = MACB_BIT(RMII) | MACB_BIT(CLKEN);
		else
			val = 0;
		break;
	default:
		if (IS_ENABLED(CONFIG_ARCH_AT91))
			val = MACB_BIT(CLKEN);
		else
			val = MACB_BIT(MII);
	}

	macb_or_gem_writel(macb, USRIO, val);

	return 0;
}

static void macb_halt(struct eth_device *edev)
{
	struct macb_device *macb = edev->priv;
	u32 ncr, tsr;

	/* Halt the controller and wait for any ongoing transmission to end. */
	ncr = macb_readl(macb, NCR);
	ncr |= MACB_BIT(THALT);
	macb_writel(macb, NCR, ncr);

	do {
		tsr = macb_readl(macb, TSR);
	} while (tsr & MACB_BIT(TGO));

	/* Disable TX and RX, and clear statistics */
	macb_writel(macb, NCR, MACB_BIT(CLRSTAT));

	dma_unmap_single(macb->dev, macb->rx_buffer_phys,
			 macb->rx_buffer_size * macb->rx_ring_size,
			 DMA_FROM_DEVICE);
	free(macb->rx_buffer);
	dma_free_coherent(DMA_DEVICE_BROKEN,
			  (void *)macb->rx_ring, macb->rx_ring_phys, RX_RING_BYTES(macb));
	dma_free_coherent(DMA_DEVICE_BROKEN,
			  (void *)macb->tx_ring, macb->tx_ring_phys, TX_RING_BYTES);
}

static int macb_phy_read(struct mii_bus *bus, int addr, int reg)
{
	struct macb_device *macb = bus->priv;

	unsigned long netctl;
	unsigned long frame;
	int value;
	uint64_t start;

	netctl = macb_readl(macb, NCR);
	netctl |= MACB_BIT(MPE);
	macb_writel(macb, NCR, netctl);

	frame = (MACB_BF(SOF, MACB_MAN_SOF)
		 | MACB_BF(RW, MACB_MAN_READ)
		 | MACB_BF(PHYA, addr)
		 | MACB_BF(REGA, reg)
		 | MACB_BF(CODE, MACB_MAN_CODE));
	macb_writel(macb, MAN, frame);

	start = get_time_ns();
	do {
		if (is_timeout(start, SECOND)) {
			dev_err(macb->dev, "phy read timed out\n");
			return -1;
		}
	} while (!MACB_BFEXT(IDLE, macb_readl(macb, NSR)));

	frame = macb_readl(macb, MAN);
	value = MACB_BFEXT(DATA, frame);

	netctl = macb_readl(macb, NCR);
	netctl &= ~MACB_BIT(MPE);
	macb_writel(macb, NCR, netctl);

	return value;
}

static int macb_phy_write(struct mii_bus *bus, int addr, int reg, u16 value)
{
	struct macb_device *macb = bus->priv;
	unsigned long netctl;
	unsigned long frame;

	netctl = macb_readl(macb, NCR);
	netctl |= MACB_BIT(MPE);
	macb_writel(macb, NCR, netctl);

	frame = (MACB_BF(SOF, MACB_MAN_SOF)
		 | MACB_BF(RW, MACB_MAN_WRITE)
		 | MACB_BF(PHYA, addr)
		 | MACB_BF(REGA, reg)
		 | MACB_BF(CODE, MACB_MAN_CODE)
		 | MACB_BF(DATA, value));
	macb_writel(macb, MAN, frame);

	while (!MACB_BFEXT(IDLE, macb_readl(macb, NSR)))
		;

	netctl = macb_readl(macb, NCR);
	netctl &= ~MACB_BIT(MPE);
	macb_writel(macb, NCR, netctl);

	return 0;
}

static int macb_get_ethaddr(struct eth_device *edev, struct ethaddr *ethaddr)
{
	struct macb_device *macb = edev->priv;
	u32 bottom;
	u16 top;
	int i;

	/* Check all 4 address register for vaild address */
	for (i = 0; i < 4; i++) {
		bottom = macb_or_gem_readl(macb, SA1B + i * 8);
		top = macb_or_gem_readl(macb, SA1T + i * 8);

		ethaddr->addr[0] = bottom & 0xff;
		ethaddr->addr[1] = (bottom >> 8) & 0xff;
		ethaddr->addr[2] = (bottom >> 16) & 0xff;
		ethaddr->addr[3] = (bottom >> 24) & 0xff;
		ethaddr->addr[4] = top & 0xff;
		ethaddr->addr[5] = (top >> 8) & 0xff;

		if (is_valid_ether_addr(ethaddr))
			return 0;
	}

	return -1;
}

static int macb_set_ethaddr(struct eth_device *edev, const struct ethaddr *ethaddr)
{
	struct macb_device *macb = edev->priv;

	/* set hardware address */
	macb_or_gem_writel(macb, SA1B, ethaddr->addr[0] | ethaddr->addr[1] << 8 |
			   ethaddr->addr[2] << 16 | ethaddr->addr[3] << 24);
	macb_or_gem_writel(macb, SA1T, ethaddr->addr[4] | ethaddr->addr[5] << 8);

	return 0;
}

static u32 gem_mdc_clk_div(struct macb_device *bp)
{
	u32 config;
	unsigned long pclk_hz = clk_get_rate(bp->pclk);

	if (pclk_hz <= 20000000)
		config = GEM_BF(CLK, GEM_CLK_DIV8);
	else if (pclk_hz <= 40000000)
		config = GEM_BF(CLK, GEM_CLK_DIV16);
	else if (pclk_hz <= 80000000)
		config = GEM_BF(CLK, GEM_CLK_DIV32);
	else if (pclk_hz <= 120000000)
		config = GEM_BF(CLK, GEM_CLK_DIV48);
	else if (pclk_hz <= 160000000)
		config = GEM_BF(CLK, GEM_CLK_DIV64);
	else
		config = GEM_BF(CLK, GEM_CLK_DIV96);

	return config;
}

static u32 macb_mdc_clk_div(struct macb_device *bp)
{
	u32 config;
	unsigned long pclk_hz;

	if (macb_is_gem(bp))
		return gem_mdc_clk_div(bp);

	pclk_hz = clk_get_rate(bp->pclk);
	if (pclk_hz <= 20000000)
		config = MACB_BF(CLK, MACB_CLK_DIV8);
	else if (pclk_hz <= 40000000)
		config = MACB_BF(CLK, MACB_CLK_DIV16);
	else if (pclk_hz <= 80000000)
		config = MACB_BF(CLK, MACB_CLK_DIV32);
	else
		config = MACB_BF(CLK, MACB_CLK_DIV64);

	return config;
}

/*
 * Get the DMA bus width field of the network configuration register that we
 * should program.  We find the width from decoding the design configuration
 * register to find the maximum supported data bus width.
 */
static u32 macb_dbw(struct macb_device *bp)
{
	if (!macb_is_gem(bp))
		return 0;

	switch (GEM_BFEXT(DBWDEF, gem_readl(bp, DCFG1))) {
	case 4:
		return GEM_BF(DBW, GEM_DBW128);
	case 2:
		return GEM_BF(DBW, GEM_DBW64);
	case 1:
	default:
		return GEM_BF(DBW, GEM_DBW32);
	}
}

static void macb_reset_hw(struct macb_device *bp)
{
	/* Disable RX and TX forcefully */
	macb_writel(bp, NCR, 0);

	/* Clear the stats registers (XXX: Update stats first?) */
	macb_writel(bp, NCR, MACB_BIT(CLRSTAT));

	/* Clear all status flags */
	macb_writel(bp, TSR, -1);
	macb_writel(bp, RSR, -1);

	/* Disable all interrupts */
	macb_writel(bp, IDR, -1);
	macb_readl(bp, ISR);
}

static void macb_init_rx_buffer_size(struct macb_device *bp, size_t size)
{
	if (!macb_is_gem(bp)) {
		bp->rx_buffer_size = MACB_RX_BUFFER_SIZE;
		bp->rx_ring_size = roundup(RX_NB_PACKET * PKTSIZE / MACB_RX_BUFFER_SIZE, 2);
	} else {
		bp->rx_buffer_size = size;
		bp->rx_ring_size = RX_NB_PACKET;

		if (bp->rx_buffer_size % RX_BUFFER_MULTIPLE) {
			dev_dbg(bp->dev,
				    "RX buffer must be multiple of %d bytes, expanding\n",
				    RX_BUFFER_MULTIPLE);
			bp->rx_buffer_size =
				roundup(bp->rx_buffer_size, RX_BUFFER_MULTIPLE);
		}
	}

	dev_dbg(bp->dev, "[%zu] rx_buffer_size [%d]\n",
		   size, bp->rx_buffer_size);
}

#ifdef CONFIG_COMMON_CLK
/* This structure is only used for MACB on SiFive FU540 devices */
struct sifive_fu540_macb_mgmt {
	void __iomem *reg;
	unsigned long rate;
	struct clk clk;
};

static struct sifive_fu540_macb_mgmt *mgmt;

static unsigned long fu540_macb_tx_recalc_rate(struct clk_hw *hw,
					       unsigned long parent_rate)
{
	return mgmt->rate;
}

static int fu540_macb_tx_determine_rate(struct clk_hw *hw,
					struct clk_rate_request *req)
{
	if (WARN_ON(req->rate < 2500000))
		req->rate = 2500000;
	else if (req->rate == 2500000)
		req->rate = 2500000;
	else if (WARN_ON(req->rate < 13750000))
		req->rate = 2500000;
	else if (WARN_ON(req->rate < 25000000))
		req->rate = 25000000;
	else if (req->rate == 25000000)
		req->rate = 25000000;
	else if (WARN_ON(req->rate < 75000000))
		req->rate = 25000000;
	else if (WARN_ON(req->rate < 125000000))
		req->rate = 125000000;
	else if (WARN_ON(req->rate > 125000000))
		req->rate = 125000000;
	else
		req->rate = 125000000;

	return 0;
}

static int fu540_macb_tx_set_rate(struct clk_hw *hw, unsigned long rate,
				  unsigned long parent_rate)
{
	struct clk_rate_request req;
	int ret;

	clk_hw_init_rate_request(hw, &req, rate);

	ret = fu540_macb_tx_determine_rate(hw, &req);
	if (ret)
		return ret;

	if (req.rate != 125000000)
		iowrite32(1, mgmt->reg);
	else
		iowrite32(0, mgmt->reg);
	mgmt->rate = req.rate;

	return 0;
}

static const struct clk_ops fu540_c000_ops = {
	.recalc_rate = fu540_macb_tx_recalc_rate,
	.determine_rate = fu540_macb_tx_determine_rate,
	.set_rate = fu540_macb_tx_set_rate,
};

static int fu540_c000_txclk_init(struct device *dev, struct clk **tx_clk)
{
	struct clk *clk;
	struct resource *res;
	int err = 0;

	mgmt = xzalloc(sizeof(*mgmt));

	res = dev_request_mem_resource(dev, 1);
	if (IS_ERR(res))
		return PTR_ERR(res);

	mgmt->reg = IOMEM(res->start);

	clk = &mgmt->clk;

	clk->name = "sifive-gemgxl-mgmt";
	clk->ops = &fu540_c000_ops;

	err = bclk_register(&mgmt->clk);
	if (err)
		return err;

	*tx_clk = &mgmt->clk;

	err = clk_enable(*tx_clk);
	if (err) {
		dev_err(dev, "failed to enable tx_clk (%u)\n", err);
		*tx_clk = NULL;
		return err;
	}

	dev_info(dev, "Registered clk switch '%pC'\n", clk);
	return 0;
}
#else
static int fu540_c000_txclk_init(struct device *dev, struct clk **tx_clk)
{
	return -ENOSYS;
}
#endif

static int macb_probe(struct device *dev)
{
	struct resource *iores;
	struct eth_device *edev;
	struct macb_device *macb;
	const char *pclk_name, *hclk_name;
	const struct macb_config *config = NULL;
	u32 ncfgr;
	int ret;

	macb = xzalloc(sizeof(*macb));
	edev = &macb->netdev;
	edev->priv = macb;
	dev->priv = macb;

	macb->dev = dev;

	edev->open = macb_open;
	edev->send = macb_send;
	edev->halt = macb_halt;
	edev->get_ethaddr = macb_get_ethaddr;
	edev->set_ethaddr = macb_set_ethaddr;
	edev->parent = dev;

	macb->miibus.read = macb_phy_read;
	macb->miibus.write = macb_phy_write;
	macb->miibus.priv = macb;
	macb->miibus.parent = dev;

	if (dev->platform_data) {
		struct macb_platform_data *pdata = dev->platform_data;

		if (pdata->phy_interface == PHY_INTERFACE_MODE_NA)
			macb->interface = PHY_INTERFACE_MODE_MII;
		else
			macb->interface = pdata->phy_interface;

		if (pdata->get_ethaddr)
			edev->get_ethaddr = pdata->get_ethaddr;

		macb->phy_addr = pdata->phy_addr;
		macb->phy_flags = pdata->phy_flags;
		pclk_name = "macb_clk";
		hclk_name = NULL;
	} else if (IS_ENABLED(CONFIG_OFDEVICE) && dev->of_node) {
		int ret;
		struct device_node *mdiobus;

		ret = of_get_phy_mode(dev->of_node);
		if (ret < 0)
			macb->interface = PHY_INTERFACE_MODE_MII;
		else
			macb->interface = ret;

		mdiobus = of_get_child_by_name(dev->of_node, "mdio");
		if (mdiobus)
			macb->miibus.dev.of_node = mdiobus;

		macb->phy_addr = -1;
		pclk_name = "pclk";
		hclk_name = "hclk";

		config = device_get_match_data(dev);
	} else {
		dev_err(dev, "macb: no platform_data\n");
		return -ENODEV;
	}

	iores = dev_request_mem_resource(dev, 0);
	if (IS_ERR(iores))
		return PTR_ERR(iores);
	macb->regs = IOMEM(iores->start);

	/*
	 * Do some basic initialization so that we at least can talk
	 * to the PHY
	 */
	macb->pclk = clk_get(dev, pclk_name);
	if (IS_ERR(macb->pclk)) {
		dev_err(dev, "no macb_clk\n");
		return PTR_ERR(macb->pclk);
	}

	clk_enable(macb->pclk);

	if (hclk_name) {
		macb->hclk = clk_get(dev, pclk_name);
		if (IS_ERR(macb->hclk)) {
			dev_err(dev, "no hclk\n");
			return PTR_ERR(macb->hclk);
		}

		clk_enable(macb->hclk);
	}

	macb->txclk = clk_get(dev, "tx_clk");
	if (!IS_ERR(macb->txclk))
		clk_enable(macb->txclk);
	else
		macb->txclk = NULL;

	macb->rxclk = clk_get(dev, "rx_clk");
	if (!IS_ERR(macb->rxclk))
		clk_enable(macb->rxclk);

	if (config) {
		ret = config->txclk_init(dev, &macb->txclk);
		if (ret)
			return ret;
	}

	macb->is_gem = read_is_gem(macb);

	if (macb_is_gem(macb))
		edev->recv = gem_recv;
	else
		edev->recv = macb_recv;

	macb_init_rx_buffer_size(macb, PKTSIZE);
	macb->rx_buffer = dma_xalloc(macb->rx_buffer_size * macb->rx_ring_size);
	macb->rx_ring = dma_alloc_coherent(DMA_DEVICE_BROKEN,
					   RX_RING_BYTES(macb), &macb->rx_ring_phys);
	macb->tx_ring = dma_alloc_coherent(DMA_DEVICE_BROKEN,
					   TX_RING_BYTES, &macb->tx_ring_phys);

	if (!macb->rx_ring || !macb->tx_ring)
		return -ENOMEM;


	if (macb->is_gem) {
		macb->gem_q1_descs = dma_alloc_coherent(DMA_DEVICE_BROKEN,
				GEM_Q1_DESC_BYTES, &macb->gem_q1_descs_phys);
		if (!macb->gem_q1_descs)
			return -ENOMEM;
	}

	macb->rx_packet_buf = net_alloc_packet();
	if (!macb->rx_packet_buf)
		return -ENOMEM;

	macb_reset_hw(macb);
	ncfgr = macb_mdc_clk_div(macb);
	ncfgr |= MACB_BIT(PAE);		/* PAuse Enable */
	ncfgr |= MACB_BIT(DRFCS);	/* Discard Rx FCS */
	ncfgr |= macb_dbw(macb);
	macb_writel(macb, NCFGR, ncfgr);

	ret = macb_init(macb);
	if (ret)
		return ret;

	mdiobus_register(&macb->miibus);
	eth_register(edev);

	dev_info(dev, "Cadence %s at 0x%p\n",
		macb_is_gem(macb) ? "GEM" : "MACB", macb->regs);

	return 0;
}

static void macb_remove(struct device *dev)
{
	struct macb_device *macb = dev->priv;

	macb_halt(&macb->netdev);

	net_free_packet(macb->rx_packet_buf);
}

static const struct macb_config fu540_c000_config = {
	.txclk_init = fu540_c000_txclk_init,
};

static const struct of_device_id macb_dt_ids[] = {
	{ .compatible = "cdns,at91sam9260-macb",},
	{ .compatible = "atmel,sama5d2-gem",},
	{ .compatible = "atmel,sama5d3-gem",},
	{ .compatible = "atmel,sama5d4-gem",},
	{ .compatible = "xlnx,zynq-gem",},
	{ .compatible = "xlnx,zynqmp-gem",},
	{ .compatible = "sifive,fu540-c000-gem", .data = &fu540_c000_config },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, macb_dt_ids);

static struct driver macb_driver = {
	.name  = "macb",
	.probe = macb_probe,
	.remove = macb_remove,
	.of_compatible = DRV_OF_COMPAT(macb_dt_ids),
};
device_platform_driver(macb_driver);
