// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 1994-2000 Neil Russell
/*
 * net.h - barebox networking support
 *
 * based on U-Boot (LiMon) code
 */

#ifndef __NET_H__
#define __NET_H__

#include <driver.h>
#include <linux/types.h>
#include <linux/bits.h>
#include <param.h>
#include <malloc.h>
#include <stdlib.h>
#include <clock.h>
#include <led.h>
#include <dma.h>
#include <slice.h>
#include <xfuncs.h>
#include <linux/phy.h>
#include <linux/string.h>	/* memcpy */
#include <asm/byteorder.h>	/* for nton* / ntoh* stuff */

/* How often do we retry to send packages */
#define PKT_NUM_RETRIES 4

/* The number of receive packet buffers */
#define PKTBUFSRX	4

#define ETH_ALEN	6	/* Octets in an Ethernet address */
#define ETH_HLEN	14	/* Total octets in header.*/
#define ETH_FCS_LEN	4	/* Octets in the FCS */

/**
 * struct ethaddr - Ethernet MAC address
 * @addr: the six address octets in network byte order
 */
struct ethaddr {
	u8 addr[ETH_ALEN];
};

/* Bits in the first octet of an Ethernet address (IEEE 802) */
#define ETHADDR_MULTICAST_BIT	BIT(0)	/* I/G bit: group address (multicast/broadcast) */
#define ETHADDR_LOCAL_BIT	BIT(1)	/* U/L bit: locally administered address */

struct device;

struct eth_device {
	int active;

	int  (*init) (struct eth_device*);

	int  (*open) (struct eth_device*);
	int  (*send) (struct eth_device*, void *packet, int length);
	void (*recv) (struct eth_device*);
	void (*halt) (struct eth_device*);
	int  (*get_ethaddr) (struct eth_device*, struct ethaddr *ethaddr);
	int  (*set_ethaddr) (struct eth_device*, const struct ethaddr *ethaddr);
	int  (*rx_preprocessor) (struct eth_device*, unsigned char **packet,
				 int *length);
	void (*rx_monitor) (struct eth_device*, void *packet, int length);
	void (*tx_monitor) (struct eth_device*, void *packet, int length);
	/* Set promiscuous mode */
	int  (*set_promisc) (struct eth_device*, bool enable);

	void *priv;
	void *rx_preprocessor_priv;

	/* phy device may attach itself for hardware timestamping */
	struct phy_device *phydev;

	struct device dev;
	char *devname;
	struct device *parent;
	const char *nodepath;

	IPaddr_t ipaddr;
	IPaddr_t netmask;
	struct ethaddr ethaddr;
	char *bootarg;
	char *linuxdevname;

	struct slice slice;

	struct list_head send_queue;

	bool ifup;
#define ETH_MODE_DHCP 0
#define ETH_MODE_STATIC 1
#define ETH_MODE_DISABLED 2
	unsigned int global_mode;

	uint64_t last_link_check;
};

#define dev_to_edev(d) container_of(d, struct eth_device, dev)

static inline struct slice *eth_device_slice(struct eth_device *edev)
{
	return &edev->slice;
}

static inline const char *eth_name(struct eth_device *edev)
{
	return edev->devname;
}

static inline int eth_send_raw(struct eth_device *edev, void *packet,
			       int length)
{
	if (edev->tx_monitor)
		edev->tx_monitor(edev, packet, length);

	return edev->send(edev, packet, length);
}

int eth_register(struct eth_device* dev);    /* Register network device		*/
void eth_unregister(struct eth_device* dev); /* Unregister network device	*/
int eth_set_ethaddr(struct eth_device *edev, const struct ethaddr *ethaddr);
int eth_carrier_poll_once(struct eth_device *edev);
int eth_open(struct eth_device *edev);
void eth_close(struct eth_device *edev);
int eth_send(struct eth_device *edev, void *packet, int length);	   /* Send a packet		*/
int eth_rx(void);			/* Check for received packets	*/
void eth_open_all(void);
struct eth_device *of_find_eth_device_by_node(struct device_node *np);
int eth_set_promisc(struct eth_device *edev, bool enable);

/* associate a MAC address to a ethernet device. Should be called by
 * board code for boards which store their MAC address at some unusual
 * place.
 */
#if !defined(CONFIG_NET)
static inline void eth_register_ethaddr(int ethid, const struct ethaddr *ethaddr)
{
}
static inline void of_eth_register_ethaddr(struct device_node *node,
		const struct ethaddr *ethaddr)
{
}
#else
void eth_register_ethaddr(int ethid, const struct ethaddr *ethaddr);
void of_eth_register_ethaddr(struct device_node *node, const struct ethaddr *ethaddr);
#endif

#ifdef CONFIG_OFTREE
struct device_node *eth_of_get_fixup_node(struct device_node *root,
					  const char *node_path, int ethid);
#else
static inline struct device_node *eth_of_get_fixup_node(struct device_node *root,
							const char *node_path, int ethid)
{
	return NULL;
}
#endif

/*
 *	Ethernet header
 */
struct ethernet {
	struct ethaddr	et_dest;	/* Destination node		*/
	struct ethaddr	et_src;		/* Source node			*/
	uint16_t	et_protlen;	/* Protocol or length		*/
} __attribute__ ((packed));

#define ETHER_HDR_SIZE	14		/* Ethernet header size		*/

#define PROT_IP		0x0800		/* IP protocol			*/
#define PROT_ARP	0x0806		/* IP ARP protocol		*/
#define PROT_RARP	0x8035		/* IP ARP protocol		*/
#define PROT_VLAN	0x8100		/* IEEE 802.1q protocol		*/

#define IPPROTO_ICMP	 1	/* Internet Control Message Protocol	*/
#define IPPROTO_UDP	17	/* User Datagram Protocol		*/

#define IP_BROADCAST    0xffffffff /* Broadcast IP aka 255.255.255.255 */

/*
 *	Internet Protocol (IP) header.
 */
struct iphdr {
	uint8_t		hl_v;
	uint8_t		tos;
	uint16_t	tot_len;
	uint16_t	id;
	uint16_t	frag_off;
	uint8_t		ttl;
	uint8_t		protocol;
	uint16_t	check;
	uint32_t	saddr;
	uint32_t	daddr;
	/* The options start here. */
} __attribute__ ((packed));

struct udphdr {
	uint16_t	uh_sport;	/* source port */
	uint16_t	uh_dport;	/* destination port */
	uint16_t	uh_ulen;	/* udp length */
	uint16_t	uh_sum;		/* udp checksum */
} __attribute__ ((packed));

/*
 *	Address Resolution Protocol (ARP) header.
 */
struct arprequest
{
	uint16_t	ar_hrd;		/* Format of hardware address	*/
#define ARP_ETHER	1		/* Ethernet  hardware address	*/
	uint16_t	ar_pro;		/* Format of protocol address	*/
	uint8_t		ar_hln;		/* Length of hardware address	*/
	uint8_t		ar_pln;		/* Length of protocol address	*/
	uint16_t	ar_op;		/* Operation			*/
#define ARPOP_REQUEST	1		/* Request  to resolve  address	*/
#define ARPOP_REPLY	2		/* Response to previous request	*/

#define RARPOP_REQUEST	3		/* Request  to resolve  address	*/
#define RARPOP_REPLY	4		/* Response to previous request */

	/*
	 * The remaining fields are variable in size, according to
	 * the sizes above, and are defined as appropriate for
	 * specific hardware/protocol combinations.
	 */
	uint8_t		ar_data[0];
} __attribute__ ((packed));

#define ARP_HDR_SIZE	(8 + 20)	/* Size assuming ethernet	*/

/*
 * ICMP stuff (just enough to handle (host) redirect messages)
 */
#define ICMP_ECHO_REPLY		0	/* Echo reply 			*/
#define ICMP_REDIRECT		5	/* Redirect (change route)	*/
#define ICMP_ECHO_REQUEST	8	/* Echo request			*/

/* Codes for REDIRECT. */
#define ICMP_REDIR_NET		0	/* Redirect Net			*/
#define ICMP_REDIR_HOST		1	/* Redirect Host		*/

struct icmphdr {
	uint8_t		type;
	uint8_t		code;
	uint16_t	checksum;
	union {
		struct {
			uint16_t	id;
			uint16_t	sequence;
		} echo;
		uint32_t	gateway;
		struct {
			uint16_t	__unused;
			uint16_t	mtu;
		} frag;
	} un;
} __attribute__ ((packed));


/*
 * Maximum packet size; used to allocate packet storage.
 * TFTP packets can be 524 bytes + IP header + ethernet header.
 * Lets be conservative, and go for 38 * 16.  (Must also be
 * a multiple of 64 bytes).
 */
#define PKTSIZE			1536

/**********************************************************************/
/*
 *	Globals.
 *
 * Note:
 *
 * All variables of type IPaddr_t are stored in NETWORK byte order
 * (big endian).
 */

void net_set_ip(struct eth_device *edev, IPaddr_t ip);
void net_set_serverip(IPaddr_t ip);
const char *net_get_server(void);
void net_set_serverip_empty(IPaddr_t ip);
void net_set_netmask(struct eth_device *edev, IPaddr_t ip);
void net_set_gateway(struct eth_device *edev, IPaddr_t ip);
void net_set_nameserver(IPaddr_t ip);
void net_set_domainname(const char *name);
IPaddr_t net_get_ip(struct eth_device *edev);
IPaddr_t net_get_serverip(void);
IPaddr_t net_get_gateway(void);
IPaddr_t net_get_nameserver(void);
const char *net_get_domainname(void);
struct eth_device *net_route(IPaddr_t ip);

/* Do the work */
void net_poll(void);

static inline struct iphdr *net_eth_to_iphdr(char *pkt)
{
	return (struct iphdr *)(pkt + ETHER_HDR_SIZE);
}

static inline struct icmphdr *net_eth_to_icmphdr(char *pkt)
{
	return (struct icmphdr *)(net_eth_to_iphdr(pkt) + 1);
}

static inline char *net_eth_to_icmp_payload(char *pkt)
{
	return (char *)(net_eth_to_icmphdr(pkt) + 1);
}

struct net_udp_pkt {
	struct udphdr *udp;
	void *payload;
	unsigned int len;
};

int net_eth_to_udp(char *pkt, unsigned int framelen,
		   struct net_udp_pkt *udp_pkt);

int net_checksum_ok(unsigned char *, int);	/* Return true if cksum OK	*/
uint16_t net_checksum(unsigned char *, int);	/* Calculate the checksum	*/

/*
 * The following functions are a bit ugly, but necessary to deal with
 * alignment restrictions on ARM.
 *
 * We're using inline functions, which had the smallest memory
 * footprint in our tests.
 */
/* return IP *in network byteorder* */
static inline IPaddr_t net_read_ip(void *from)
{
	IPaddr_t ip;
	memcpy((void*)&ip, from, sizeof(ip));
	return ip;
}

/* return uint32 *in network byteorder* */
static inline uint32_t net_read_uint32(void *from)
{
	uint32_t tmp;
	memcpy(&tmp, from, sizeof(tmp));
	return tmp;
}

static inline uint64_t net_read_uint64(void *from)
{
	uint64_t tmp;
	memcpy(&tmp, from, sizeof(tmp));
	return tmp;
}

/* write IP *in network byteorder* */
static inline void net_write_ip(void *to, IPaddr_t ip)
{
	memcpy(to, (void*)&ip, sizeof(ip));
}

/* copy IP */
static inline void net_copy_ip(void *to, void *from)
{
	memcpy(to, from, sizeof(IPaddr_t));
}

/* copy ulong */
static inline void net_copy_uint32(uint32_t *to, uint32_t *from)
{
	memcpy(to, from, sizeof(uint32_t));
}

/* Convert a string to ip address */
int string_to_ip(const char *s, IPaddr_t *ip);

IPaddr_t getenv_ip(const char *name);
int setenv_ip(const char *name, IPaddr_t ip);

int string_to_ethaddr(const char *str, struct ethaddr *ethaddr);

#ifdef CONFIG_NET_RESOLV
int resolv(const char *host, IPaddr_t *ip);
#else
static inline int resolv(const char *host, IPaddr_t *ip)
{
	return string_to_ip(host, ip);
}
#endif

/**
 * is_zero_ether_addr - Determine if given Ethernet address is all zeros.
 * @ethaddr: the Ethernet address
 *
 * Return true if the address is all zeroes.
 */
static inline bool is_zero_ether_addr(const struct ethaddr *ethaddr)
{
	return !memcmp(ethaddr, &(struct ethaddr){ { 0 } }, sizeof(*ethaddr));
}

/**
 * is_multicast_ether_addr - Determine if the Ethernet address is a multicast.
 * @ethaddr: the Ethernet address
 *
 * Return true if the address is a multicast address.
 * By definition the broadcast address is also a multicast address.
 */
static inline bool is_multicast_ether_addr(const struct ethaddr *ethaddr)
{
	return ethaddr->addr[0] & ETHADDR_MULTICAST_BIT;
}

/**
 * is_local_ether_addr - Determine if the Ethernet address is locally-assigned one (IEEE 802).
 * @ethaddr: the Ethernet address
 *
 * Return true if the address is a local address.
 */
static inline bool is_local_ether_addr(const struct ethaddr *ethaddr)
{
	return ethaddr->addr[0] & ETHADDR_LOCAL_BIT;
}

/**
 * is_broadcast_ether_addr - Determine if the Ethernet address is broadcast
 * @ethaddr: the Ethernet address
 *
 * Return true if the address is the broadcast address.
 */
static inline bool is_broadcast_ether_addr(const struct ethaddr *ethaddr)
{
	return !memcmp(ethaddr,
			   &(struct ethaddr){ {
				   0xff,
				   0xff,
				   0xff,
				   0xff,
				   0xff,
				   0xff,
			   } },
			   sizeof(*ethaddr));
}

/**
 * is_valid_ether_addr - Determine if the given Ethernet address is valid
 * @ethaddr: the Ethernet address
 *
 * Check that the Ethernet address (MAC) is not 00:00:00:00:00:00, is not
 * a multicast address, and is not FF:FF:FF:FF:FF:FF.
 *
 * Return true if the address is valid.
 */
static inline bool is_valid_ether_addr(const struct ethaddr *ethaddr)
{
	/* FF:FF:FF:FF:FF:FF is a multicast address so we don't need to
	 * explicitly check for it here. */
	return !is_multicast_ether_addr(ethaddr) && !is_zero_ether_addr(ethaddr);
}

/**
 * eth_broadcast_addr - Assign the broadcast Ethernet address
 * @ethaddr: the Ethernet address to set to ff:ff:ff:ff:ff:ff
 */
static inline void eth_broadcast_addr(struct ethaddr *ethaddr)
{
	memset(ethaddr->addr, 0xff, ETH_ALEN);
}

/**
 * eth_zero_addr - Assign the zero Ethernet address
 * @ethaddr: the Ethernet address to set to 00:00:00:00:00:00
 */
static inline void eth_zero_addr(struct ethaddr *ethaddr)
{
	memset(ethaddr->addr, 0, ETH_ALEN);
}

/**
 * ether_addr_equal - Compare two Ethernet addresses
 * @a: first Ethernet address
 * @b: second Ethernet address
 *
 * Return true if the two addresses are equal.
 */
static inline bool ether_addr_equal(const struct ethaddr *a,
				    const struct ethaddr *b)
{
	return !memcmp(a->addr, b->addr, ETH_ALEN);
}

int generate_ether_addr(struct eth_device *edev, struct ethaddr *ethaddr);

/**
 * random_ether_addr - Generate software assigned random Ethernet address
 * @ethaddr: the Ethernet address to fill
 *
 * Generate a random Ethernet address (MAC) that is not multicast
 * and has the local assigned bit set.
 */
static inline void random_ether_addr(struct ethaddr *ethaddr)
{
	clocksource_srand();
	get_noncrypto_bytes(ethaddr->addr, ETH_ALEN);
	ethaddr->addr[0] &= ~ETHADDR_MULTICAST_BIT;
	ethaddr->addr[0] |= ETHADDR_LOCAL_BIT;
}

/**
 * ether_addr_to_u64 - Convert an Ethernet address into a u64 value.
 * @ethaddr: the Ethernet address
 *
 * Return a u64 value of the address
 */
static inline u64 ether_addr_to_u64(const struct ethaddr *ethaddr)
{
	u64 u = 0;
	int i;

	for (i = 0; i < ETH_ALEN; i++)
		u = u << 8 | ethaddr->addr[i];

	return u;
}

/**
 * u64_to_ether_addr - Convert a u64 to an Ethernet address.
 * @u: u64 to convert to an Ethernet MAC address
 * @ethaddr: the Ethernet address to fill
 */
static inline void u64_to_ether_addr(u64 u, struct ethaddr *ethaddr)
{
	int i;

	for (i = ETH_ALEN - 1; i >= 0; i--) {
		ethaddr->addr[i] = u & 0xff;
		u = u >> 8;
	}
}

/**
 * ethaddr_from_be_words - Construct an Ethernet address from two words
 * @ethaddr: the Ethernet address to fill
 * @hi: most significant word: octets 0-3 in big-endian order
 * @lo: least significant word: octets 4-5 in big-endian order (low 16 bits)
 *
 * The upper 16 bits of @lo are ignored.
 */
static inline void ethaddr_from_be_words(struct ethaddr *ethaddr, u32 hi, u32 lo)
{
	ethaddr->addr[0] = (hi >> 24) & 0xff;
	ethaddr->addr[1] = (hi >> 16) & 0xff;
	ethaddr->addr[2] = (hi >> 8) & 0xff;
	ethaddr->addr[3] = hi & 0xff;
	ethaddr->addr[4] = (lo >> 8) & 0xff;
	ethaddr->addr[5] = lo & 0xff;
}

/**
 * ethaddr_from_le_words - Construct an Ethernet address from two words
 * @ethaddr: the Ethernet address to fill
 * @hi: most significant word: octets 0-3 in little-endian order
 * @lo: least significant word: octets 4-5 in little-endian order (low 16 bits)
 *
 * The upper 16 bits of @lo are ignored.
 */
static inline void ethaddr_from_le_words(struct ethaddr *ethaddr, u32 hi, u32 lo)
{
	ethaddr->addr[0] = hi & 0xff;
	ethaddr->addr[1] = (hi >> 8) & 0xff;
	ethaddr->addr[2] = (hi >> 16) & 0xff;
	ethaddr->addr[3] = (hi >> 24) & 0xff;
	ethaddr->addr[4] = lo & 0xff;
	ethaddr->addr[5] = (lo >> 8) & 0xff;
}

/**
 * eth_addr_dec - Decrement the given MAC address
 *
 * @ethaddr: the Ethernet address to decrement
 */
static inline void eth_addr_dec(struct ethaddr *ethaddr)
{
	u64 u = ether_addr_to_u64(ethaddr);

	u--;
	u64_to_ether_addr(u, ethaddr);
}

/**
 * eth_addr_inc() - Increment the given MAC address.
 * @ethaddr: the Ethernet address to increment.
 */
static inline void eth_addr_inc(struct ethaddr *ethaddr)
{
	u64 u = ether_addr_to_u64(ethaddr);

	u++;
	u64_to_ether_addr(u, ethaddr);
}

/**
 * eth_addr_add() - Add (or subtract) an offset to/from the given MAC address.
 *
 * @offset: Offset to add.
 * @ethaddr: the Ethernet address to increment.
 */
static inline void eth_addr_add(struct ethaddr *ethaddr, long offset)
{
	u64 u = ether_addr_to_u64(ethaddr);

	u += offset;
	u64_to_ether_addr(u, ethaddr);
}

typedef void rx_handler_f(void *ctx, char *packet, unsigned int len);

struct eth_device *eth_get_byname(const char *name);

/**
 * net_receive - Pass a received packet from an ethernet driver to the protocol stack
 * @pkt: Pointer to the packet
 * @len: length of the packet
 *
 * Return 0 if the packet is successfully handled. Can be ignored
 */
int net_receive(struct eth_device *edev, unsigned char *pkt, int len);

struct net_connection {
	struct ethernet *et;
	struct iphdr *ip;
	struct udphdr *udp;
	struct eth_device *edev;
	struct icmphdr *icmp;
	unsigned char *packet;
	struct list_head list;
	rx_handler_f *handler;
	int proto;
	void *priv;
};

static inline char *net_alloc_packet(void)
{
	return dma_alloc(PKTSIZE);
}

static inline void net_free_packet(char *pkt)
{
	return dma_free(pkt);
}

int net_alloc_packets(void **packets, int count);
void net_free_packets(void **packets, unsigned count);

struct net_connection *net_udp_new(IPaddr_t dest, uint16_t dport,
		rx_handler_f *handler, void *ctx);

struct net_connection *net_udp_eth_new(struct eth_device *edev, IPaddr_t dest,
                                       uint16_t dport, rx_handler_f *handler,
                                       void *ctx);

struct net_connection *net_icmp_new(IPaddr_t dest, rx_handler_f *handler,
		void *ctx);

void net_unregister(struct net_connection *con);

static inline int net_udp_bind(struct net_connection *con, uint16_t sport)
{
	con->udp->uh_sport = ntohs(sport);
	return 0;
}

static inline void *net_udp_get_payload(struct net_connection *con)
{
	return con->packet + sizeof(struct ethernet) + sizeof(struct iphdr) +
		sizeof(struct udphdr);
}

int net_udp_send(struct net_connection *con, int len);
int net_icmp_send(struct net_connection *con, int len);

void led_trigger_network(enum led_trigger trigger);

#define IFUP_FLAG_FORCE		(1 << 0)
#define IFUP_FLAG_PARALLEL	(1 << 1)
#define IFUP_FLAG_SKIP_CONF	(1 << 2)
#define IFUP_FLAG_UNTIL_NET_SERVER	(1 << 3)

int ifup_edev(struct eth_device *edev, unsigned flags);
int ifup(const char *name, unsigned flags);
int ifup_all(unsigned flags);

void ifdown_edev(struct eth_device *edev);
int ifdown(const char *name);
void ifdown_all(void);

#define for_each_netdev(netdev) \
	class_for_each_container_of_device(&eth_class, netdev, dev)

extern struct class eth_class;

struct eth_ethaddr {
	struct list_head list;
	struct ethaddr ethaddr;
	int ethid;
	struct device_node *node;
};

extern struct list_head ethaddr_list;

/* Function to calculate CIDR prefix from netmask */
static inline int netmask_to_prefix(IPaddr_t netmask)
{
	int prefix = 0;

	while (netmask) {
		prefix += netmask & 1;
		netmask >>= 1;
	}

	return prefix;
}

#endif /* __NET_H__ */
