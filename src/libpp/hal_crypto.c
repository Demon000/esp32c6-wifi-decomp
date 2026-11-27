#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "pp_api.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

union hal_crypto_key_conf {
    struct {
        uint32_t addr_hi : 16;
        uint32_t bit16 : 1;
        uint32_t bit17 : 1;
        uint32_t cipher : 3;
        uint32_t bits21 : 3;
        uint32_t ifidx : 2;
        uint32_t bit26 : 1;
        uint32_t bit27 : 1;
        uint32_t bits28 : 2;
        uint32_t keyidx : 2;
    };
    struct {
        uint32_t : 16;
        uint32_t type : 5;
        uint32_t : 11;
    };
    uint32_t val;
};

struct hal_crypto_key_hdr {
    uint32_t addr_lo;
    union hal_crypto_key_conf conf;
};

void hal_crypto_clr_key_entry(uint32_t slot)
{
    WIFI_CRYPTO_KEY_VALID_REG &= ~BIT(slot);
    WIFI_CRYPTO_KEY_ADDR_REG(slot) = 0;
    WIFI_CRYPTO_KEY_CONF_REG(slot) = 0;
    WIFI_CRYPTO_KEY_DATA_REG(slot, 0) = 0;
    WIFI_CRYPTO_KEY_DATA_REG(slot, 1) = 0;
    WIFI_CRYPTO_KEY_DATA_REG(slot, 2) = 0;
    WIFI_CRYPTO_KEY_DATA_REG(slot, 3) = 0;
    WIFI_CRYPTO_KEY_DATA_REG(slot, 4) = 0;
    WIFI_CRYPTO_KEY_DATA_REG(slot, 5) = 0;
    WIFI_CRYPTO_KEY_DATA_REG(slot, 6) = 0;
    WIFI_CRYPTO_KEY_DATA_REG(slot, 7) = 0;
}

uint32_t hal_crypto_get_using_key_idx(void)
{
    return WIFI_CRYPTO_KEY_CONF_REG(1) >> WIFI_CRYPTO_KEY_IDX_S;
}

static union hal_crypto_key_conf hal_crypto_make_key_conf(int slot, uint8_t keylen,
                                                        const struct hal_crypto_key_entry *entry)
{
    uint8_t alg = entry->alg;
    union hal_crypto_key_conf conf = {0};
    uint16_t addr_hi;

    addr_hi = (entry->addr[5] << 8) + entry->addr[4];
    conf.addr_hi = addr_hi;
    if (alg == 5) {
        conf.bit16 = 1;
        conf.cipher = 1;
    } else if (alg == 9) {
        conf.cipher = 5;
        if (keylen == 32)
            conf.bit26 = 1;
    } else {
        conf.cipher = alg;
    }

    if ((conf.val & WIFI_CRYPTO_KEY_CIPHER_M) == (1u << WIFI_CRYPTO_KEY_CIPHER_S))
        conf.bits21 = 7;
    else if (slot >= 4)
        conf.bits21 = 3;
    else
        conf.bits21 = 6;
    conf.ifidx = entry->ifidx;
    conf.bit27 = entry->keyidx != 3;
    conf.keyidx = entry->keyidx;

    return conf;
}

void hal_crypto_set_key_entry(int slot, const void *key, uint8_t keylen, const struct hal_crypto_key_entry *entry)
{
    uint32_t len = (keylen + 3) & ~3;
    void *buf;

    if ((uint32_t)key & 3) {
        buf = g_osi_funcs_p->_wifi_malloc(len);
        if (buf) {
            memset(buf, 0, len);
            memcpy(buf, key, keylen);
        } else {
            WIFI_IPENCIL(2, 129);
        }
    } else {
        buf = (void *)key;
    }

    if ((uint32_t)buf & 3)
        WIFI_IPENCIL(3, 133);

    uint32_t addr_lo = (entry->addr[3] << 24) + (entry->addr[2] << 16) +
                       (entry->addr[1] << 8) + entry->addr[0];
    union hal_crypto_key_conf conf = hal_crypto_make_key_conf(slot, keylen, entry);

    WIFI_CRYPTO_KEY_ADDR_REG(slot) = addr_lo;
    WIFI_CRYPTO_KEY_CONF_REG(slot) = conf.val;
    WIFI_CRYPTO_KEY_VALID_REG |= BIT(slot);
    memcpy(WIFI_CRYPTO_KEY_DATA(slot), buf, len);

    if (buf != key)
        free(buf);
}

int hal_crypto_is_key_valid(uint32_t slot)
{
    return (WIFI_CRYPTO_KEY_VALID_REG & BIT(slot)) != 0;
}

void hal_crypto_get_key_entry(uint32_t slot, void *key, uint32_t keylen, struct hal_crypto_key_entry *entry)
{
    struct hal_crypto_key_hdr regs;

    if ((uint32_t)key & 3)
        WIFI_IPENCIL(4, 200);

    regs = *(struct hal_crypto_key_hdr *)&WIFI_CRYPTO_KEY_ADDR_REG(slot);
    memcpy(entry->addr, &regs, 4);
    memcpy(&entry->addr[4], &regs.conf, 2);
    entry->ifidx = regs.conf.ifidx;
    entry->keyidx = regs.conf.keyidx;
    if (regs.conf.type == 5)
        entry->alg = 5;
    else if (regs.conf.type == 20)
        entry->alg = 9;
    else
        entry->alg = regs.conf.cipher;

    memcpy(key, WIFI_CRYPTO_KEY_DATA(slot), (keylen + 3) & ~3);
}

void hal_crypto_init(void)
{
    WIFI_CRYPTO_CONF_REG(0) = WIFI_CRYPTO_CONF_DEFAULT;
    WIFI_CRYPTO_CONF_REG(1) = WIFI_CRYPTO_CONF_DEFAULT;
    WIFI_CRYPTO_REG_0808 = 0;
    WIFI_CRYPTO_REG_080C = 0;
    WIFI_CRYPTO_REG_0810 = 0;
}

uint32_t hal_crypto_mgmt_rx_enabled(uint32_t ifidx)
{
    volatile uint32_t *conf = &WIFI_CRYPTO_CONF_REG(0);

    if (ifidx == 1)
        conf = &WIFI_CRYPTO_CONF_REG(1);

    return (*conf >> WIFI_CRYPTO_CONF_MGMT_RX_EN_S) & 1;
}

void hal_crypto_enable(uint32_t ifidx, uint8_t alg, uint32_t arg2, bool arg3)
{
    volatile uint32_t *conf = &WIFI_CRYPTO_CONF_REG(0);
    uint32_t val = WIFI_CRYPTO_CONF_DEFAULT | WIFI_CRYPTO_CONF_BIT8_M | WIFI_CRYPTO_CONF_BITS0_M;

    if (ifidx == 1)
        conf = &WIFI_CRYPTO_CONF_REG(1);

    if ((uint8_t)(alg & ~4) == 1)
        val |= WIFI_CRYPTO_CONF_BIT28_M;
    if (arg3)
        val |= WIFI_CRYPTO_CONF_BIT9_M;
    *conf = val;

    if (alg == 4) {
        WIFI_CRYPTO_REG_0810 |= WIFI_CRYPTO_REG_0810_BITS6_M;
        *conf = (*conf & ~WIFI_CRYPTO_CONF_BITS30_M) | WIFI_CRYPTO_CONF_BIT31_M;
    } else {
        WIFI_CRYPTO_REG_0810 &= ~WIFI_CRYPTO_REG_0810_BITS6_M;
        *conf &= ~WIFI_CRYPTO_CONF_BITS30_M;
    }
}

void hal_crypto_disable(uint32_t ifidx, uint32_t slots)
{
    if (ifidx == 0)
        WIFI_CRYPTO_CONF_REG(0) = WIFI_CRYPTO_CONF_DEFAULT;
    else if (ifidx == 1)
        WIFI_CRYPTO_CONF_REG(1) = WIFI_CRYPTO_CONF_DEFAULT;

    WIFI_CRYPTO_KEY_VALID_REG &= ~slots;
}
