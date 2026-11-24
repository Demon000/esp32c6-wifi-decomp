#include <stddef.h>
#include <stdint.h>

#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "wifi_log.h"

#define EINVAL_ACTION -1

#define IEEE80211_ACTION_CAT_BA 3
#define IEEE80211_ACTION_CAT_PUBLIC 4
#define IEEE80211_ACTION_CAT_HT 7
#define IEEE80211_ACTION_CAT_SA_QUERY 8
#define IEEE80211_ACTION_CAT_WNM 10
#define IEEE80211_ACTION_CAT_S1G 22
#define IEEE80211_ACTION_CAT_PROTECTED_S1G 23
#define IEEE80211_ACTION_CAT_PROTECTED_HE 31
#define IEEE80211_ACTION_CAT_VENDOR 127

/* A failed check logs the source file and the vendor's line, then hangs. */
#define ACTION_ASSERT(n, cond, line)                                                                         \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            WIFI_LOGE(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(11), "%s %d\n", "ieee80211_action.c", line); \
            while (1) {                                                                                      \
            }                                                                                                \
        }                                                                                                    \
    } while (0)

#define N(a) (sizeof(a) / sizeof(a[0]))

/* The category and action fields that start an Action frame body. */
struct ieee80211_action {
    uint8_t ia_category;
    uint8_t ia_action;
};

typedef int ieee80211_send_action_func(struct ieee80211_node *ni, int cat, int act, void *sa);
typedef int ieee80211_recv_action_func(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                       const uint8_t *efrm);

static int send_inval(struct ieee80211_node *ni, int cat, int act, void *sa)
{
    return EINVAL_ACTION;
}

static int recv_inval(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                      const uint8_t *efrm)
{
    return EINVAL_ACTION;
}

static ieee80211_send_action_func *ba_send_action[3] = { send_inval, send_inval, send_inval };
static ieee80211_send_action_func *ht_send_action[1] = { send_inval };
static ieee80211_send_action_func *public_send_action[34] = {
    send_inval, send_inval, send_inval, send_inval, send_inval, send_inval, send_inval, send_inval, send_inval,
    send_inval, send_inval, send_inval, send_inval, send_inval, send_inval, send_inval, send_inval, send_inval,
    send_inval, send_inval, send_inval, send_inval, send_inval, send_inval, send_inval, send_inval, send_inval,
    send_inval, send_inval, send_inval, send_inval, send_inval, send_inval, send_inval,
};
static ieee80211_send_action_func *sa_query_send_action[2] = { send_inval, send_inval };
static ieee80211_send_action_func *wnm_send_action[2] = { [1] = send_inval };
static ieee80211_send_action_func *s1g_send_action[12] = { [6] = send_inval, [7] = send_inval, [11] = send_inval };
static ieee80211_send_action_func *vendor_send_action[1] = { send_inval };
static ieee80211_recv_action_func *ba_recv_action[3] = { recv_inval, recv_inval, recv_inval };
static ieee80211_recv_action_func *ht_recv_action[1] = { recv_inval };
static ieee80211_recv_action_func *public_recv_action[34] = {
    recv_inval, recv_inval, recv_inval, recv_inval, recv_inval, recv_inval, recv_inval, recv_inval, recv_inval,
    recv_inval, recv_inval, recv_inval, recv_inval, recv_inval, recv_inval, recv_inval, recv_inval, recv_inval,
    recv_inval, recv_inval, recv_inval, recv_inval, recv_inval, recv_inval, recv_inval, recv_inval, recv_inval,
    recv_inval, recv_inval, recv_inval, recv_inval, recv_inval, recv_inval, recv_inval,
};
static ieee80211_recv_action_func *sa_query_recv_action[2] = { recv_inval, recv_inval };
static ieee80211_recv_action_func *wnm_recv_action[6] = { [4] = recv_inval, [5] = recv_inval };
static ieee80211_recv_action_func *s1g_recv_action[12] = { [6] = recv_inval, [7] = recv_inval, [11] = recv_inval };
static ieee80211_recv_action_func *protected_s1g_recv_action[7] = { [4] = recv_inval, [5] = recv_inval, [6] = recv_inval };
static ieee80211_recv_action_func *protected_he_recv_action[2] = { [1] = recv_inval };
static ieee80211_recv_action_func *vendor_recv_action[1] = { recv_inval };

int ieee80211_send_action_register(int cat, int act, ieee80211_send_action_func *f)
{
    switch (cat) {
    case IEEE80211_ACTION_CAT_BA:
        if (act >= N(ba_send_action))
            break;

        ba_send_action[act] = f;
        return 0;
    case IEEE80211_ACTION_CAT_S1G:
        if (act >= N(s1g_send_action))
            break;

        s1g_send_action[act] = f;
        return 0;
    case IEEE80211_ACTION_CAT_WNM:
        if (act >= N(wnm_send_action))
            break;

        wnm_send_action[act] = f;
        return 0;
    case IEEE80211_ACTION_CAT_HT:
        if (act >= N(ht_send_action))
            break;

        ht_send_action[act] = f;
        return 0;
    case IEEE80211_ACTION_CAT_VENDOR:
        if (act >= N(vendor_send_action))
            break;

        vendor_send_action[act] = f;
        return 0;
    case IEEE80211_ACTION_CAT_SA_QUERY:
        if (act >= N(sa_query_send_action))
            break;

        sa_query_send_action[act] = f;
        return 0;
    case IEEE80211_ACTION_CAT_PUBLIC:
        if (act >= N(public_send_action))
            break;

        public_send_action[act] = f;
        return 0;
    }

    return EINVAL_ACTION;
}

void ieee80211_send_action_unregister(int cat, int act)
{
    ieee80211_send_action_register(cat, act, send_inval);
}

int ieee80211_send_action(struct ieee80211_node *ni, int cat, int act, void *sa)
{
    ieee80211_send_action_func *f = send_inval;

    switch (cat) {
    case IEEE80211_ACTION_CAT_BA:
        if (act < N(ba_send_action))
            f = ba_send_action[act];
        break;
    case IEEE80211_ACTION_CAT_S1G:
        if (act < N(s1g_send_action))
            f = s1g_send_action[act];
        break;
    case IEEE80211_ACTION_CAT_WNM:
        if (act < N(wnm_send_action))
            f = wnm_send_action[act];
        break;
    case IEEE80211_ACTION_CAT_HT:
        if (act < N(ht_send_action))
            f = ht_send_action[act];
        break;
    case IEEE80211_ACTION_CAT_VENDOR:
        if (act < N(vendor_send_action))
            f = vendor_send_action[act];
        break;
    case IEEE80211_ACTION_CAT_SA_QUERY:
        if (act < N(sa_query_send_action))
            f = sa_query_send_action[act];
        break;
    case IEEE80211_ACTION_CAT_PUBLIC:
        if (act < N(public_send_action))
            f = public_send_action[act];
        break;
    }

    if (!ni || !f)
        return 1;

    return f(ni, cat, act, sa);
}

int ieee80211_recv_action_register(int cat, int act, ieee80211_recv_action_func *f)
{
    switch (cat) {
    case IEEE80211_ACTION_CAT_BA:
        if (act >= N(ba_recv_action))
            break;

        ba_recv_action[act] = f;
        return 0;
    case IEEE80211_ACTION_CAT_S1G:
        if (act >= N(s1g_recv_action))
            break;

        s1g_recv_action[act] = f;
        return 0;
    case IEEE80211_ACTION_CAT_PROTECTED_S1G:
        if (act >= N(protected_s1g_recv_action))
            break;

        protected_s1g_recv_action[act] = f;
        return 0;
    case IEEE80211_ACTION_CAT_WNM:
        if (act >= N(wnm_recv_action))
            break;

        wnm_recv_action[act] = f;
        return 0;
    case IEEE80211_ACTION_CAT_PROTECTED_HE:
        if (act >= N(protected_he_recv_action))
            break;

        protected_he_recv_action[act] = f;
        return 0;
    case IEEE80211_ACTION_CAT_HT:
        if (act >= N(ht_recv_action))
            break;

        ht_recv_action[act] = f;
        return 0;
    case IEEE80211_ACTION_CAT_SA_QUERY:
        if (act >= N(sa_query_recv_action))
            break;

        sa_query_recv_action[act] = f;
        return 0;
    case IEEE80211_ACTION_CAT_VENDOR:
        if (act >= N(vendor_recv_action))
            break;

        vendor_recv_action[act] = f;
        return 0;
    case IEEE80211_ACTION_CAT_PUBLIC:
        if (act >= N(public_recv_action))
            break;

        public_recv_action[act] = f;
        return 0;
    }

    return EINVAL_ACTION;
}

void ieee80211_recv_action_unregister(int cat, int act)
{
    ieee80211_recv_action_register(cat, act, recv_inval);
}

int ieee80211_recv_action(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                          const uint8_t *efrm)
{
    ieee80211_recv_action_func *f = recv_inval;
    const struct ieee80211_action *ia;

    ACTION_ASSERT(2, ni != NULL, 437);

    ia = (const struct ieee80211_action *)frm;
    switch (ia->ia_category) {
    case IEEE80211_ACTION_CAT_BA:
        if (ia->ia_action < N(ba_recv_action))
            f = ba_recv_action[ia->ia_action];
        break;
    case IEEE80211_ACTION_CAT_S1G:
        if (ia->ia_action < N(s1g_recv_action))
            f = s1g_recv_action[ia->ia_action];
        break;
    case IEEE80211_ACTION_CAT_PROTECTED_S1G:
        if (ia->ia_action < N(protected_s1g_recv_action))
            f = protected_s1g_recv_action[ia->ia_action];
        break;
    case IEEE80211_ACTION_CAT_WNM:
        if (ia->ia_action < N(wnm_recv_action))
            f = wnm_recv_action[ia->ia_action];
        break;
    case IEEE80211_ACTION_CAT_PROTECTED_HE:
        if (ia->ia_action < N(protected_he_recv_action))
            f = protected_he_recv_action[ia->ia_action];
        break;
    case IEEE80211_ACTION_CAT_HT:
        if (ia->ia_action < N(ht_recv_action))
            f = ht_recv_action[ia->ia_action];
        break;
    case IEEE80211_ACTION_CAT_VENDOR:
        f = vendor_recv_action[0];
        break;
    case IEEE80211_ACTION_CAT_SA_QUERY:
        if (ia->ia_action < N(sa_query_recv_action))
            f = sa_query_recv_action[ia->ia_action];
        break;
    case IEEE80211_ACTION_CAT_PUBLIC:
        if (ia->ia_action < N(public_recv_action))
            f = public_recv_action[ia->ia_action];
        break;
    }

    if (f)
        return f(ni, wh, frm, efrm);

    return 0;
}
