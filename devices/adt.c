#include "adt.h"

#include <stdlib.h>
#include <string.h>

HvAdtNode *hv_adt_node(void) { return calloc(1, sizeof(HvAdtNode)); }

int hv_adt_prop(HvAdtNode *n, const char *name, const void *val, uint32_t len) {
    if (!n || n->nprops >= HV_ADT_MAX_PROPS || strlen(name) >= HV_ADT_NAME_LEN) return -1;
    uint8_t *copy = NULL;
    if (len) {
        copy = malloc(len);
        if (!copy) return -1;
        memcpy(copy, val, len);
    }
    HvAdtProp *p = &n->props[n->nprops++];
    memset(p->name, 0, HV_ADT_NAME_LEN);
    strcpy(p->name, name);
    p->len = len;
    p->val = copy;
    return 0;
}

int hv_adt_name(HvAdtNode *n, const char *name) {
    return hv_adt_prop(n, "name", name, (uint32_t)strlen(name) + 1);
}

int hv_adt_reg(HvAdtNode *n, uint64_t addr, uint64_t size) {
    uint64_t reg[2] = {addr, size};
    return hv_adt_prop(n, "reg", reg, sizeof reg);
}

int hv_adt_child(HvAdtNode *parent, HvAdtNode *child) {
    if (!parent || !child || parent->nchildren >= HV_ADT_MAX_CHILDREN) return -1;
    parent->children[parent->nchildren++] = child;
    return 0;
}

static uint32_t pad4(uint32_t n) { return (n + 3) & ~3u; }

/* Write len bytes of src at *pos within out[cap], always advancing *pos. */
static void emit(uint8_t *out, size_t cap, size_t *pos, const void *src, size_t len) {
    if (*pos + len <= cap) memcpy(out + *pos, src, len);
    *pos += len;
}

static void emit_u32(uint8_t *out, size_t cap, size_t *pos, uint32_t v) {
    uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    emit(out, cap, pos, b, 4);
}

static void encode_node(const HvAdtNode *n, uint8_t *out, size_t cap, size_t *pos) {
    emit_u32(out, cap, pos, n->nprops);
    emit_u32(out, cap, pos, n->nchildren);
    for (uint32_t i = 0; i < n->nprops; i++) {
        const HvAdtProp *p = &n->props[i];
        emit(out, cap, pos, p->name, HV_ADT_NAME_LEN);
        emit_u32(out, cap, pos, p->len);
        if (p->len) emit(out, cap, pos, p->val, p->len);
        uint32_t padded = pad4(p->len);
        for (uint32_t z = p->len; z < padded; z++) {
            uint8_t zero = 0;
            emit(out, cap, pos, &zero, 1);
        }
    }
    for (uint32_t i = 0; i < n->nchildren; i++) encode_node(n->children[i], out, cap, pos);
}

size_t hv_adt_encode(const HvAdtNode *root, uint8_t *out, size_t cap) {
    if (!root) return 0;
    size_t pos = 0;
    encode_node(root, out, cap, &pos);
    return pos;
}

static uint32_t rd_u32(const uint8_t *b) {
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

/* Walk one node at *off. If its "name" equals node_name, return prop_name from it.
   Otherwise recurse into its children. Advances *off past the whole node. Returns 1
   if found (and fills val/vlen), 0 if not found here, -1 if the blob is malformed. */
static int walk(const uint8_t *b, size_t len, size_t *off, const char *node_name,
                const char *prop_name, const uint8_t **val, uint32_t *vlen) {
    if (*off + 8 > len) return -1;
    uint32_t nprops = rd_u32(b + *off);
    uint32_t nchildren = rd_u32(b + *off + 4);
    *off += 8;
    if (nprops > HV_ADT_MAX_PROPS || nchildren > HV_ADT_MAX_CHILDREN) return -1;
    const char *this_name = NULL;
    const uint8_t *want_val = NULL;
    uint32_t want_len = 0;
    int have_want = 0;
    for (uint32_t i = 0; i < nprops; i++) {
        if (*off + HV_ADT_NAME_LEN + 4 > len) return -1;
        const char *pname = (const char *)(b + *off);
        if (pname[HV_ADT_NAME_LEN - 1] != 0) return -1;     /* name must be NUL-terminated within 32 */
        uint32_t plen = rd_u32(b + *off + HV_ADT_NAME_LEN) & 0x7fffffffu;
        *off += HV_ADT_NAME_LEN + 4;
        if (*off + plen > len) return -1;
        const uint8_t *pval = b + *off;
        *off += pad4(plen);
        if (*off > len) return -1;
        if (strcmp(pname, "name") == 0) this_name = (const char *)pval;
        if (strcmp(pname, prop_name) == 0) { want_val = pval; want_len = plen; have_want = 1; }
    }
    if (this_name && strcmp(this_name, node_name) == 0 && have_want) {
        *val = want_val;
        *vlen = want_len;
        return 1;
    }
    for (uint32_t i = 0; i < nchildren; i++) {
        int r = walk(b, len, off, node_name, prop_name, val, vlen);
        if (r != 0) return r;   /* found, or malformed */
    }
    return 0;
}

int hv_adt_find_prop(const uint8_t *blob, size_t len, const char *node_name,
                     const char *prop_name, const uint8_t **val, uint32_t *vlen) {
    size_t off = 0;
    return walk(blob, len, &off, node_name, prop_name, val, vlen) == 1 ? 0 : -1;
}

void hv_adt_free(HvAdtNode *root) {
    if (!root) return;
    for (uint32_t i = 0; i < root->nprops; i++) free(root->props[i].val);
    for (uint32_t i = 0; i < root->nchildren; i++) hv_adt_free(root->children[i]);
    free(root);
}
