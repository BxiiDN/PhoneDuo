#ifndef HENGEVM_ADT_H
#define HENGEVM_ADT_H

#include <stddef.h>
#include <stdint.h>

/* A builder and reader for the Apple Device Tree (ADT) flattened binary format --
   the format Apple's XNU reads at boot to learn the machine's devices. The format
   itself is public and open (it is parsed by pexpert's device-tree code in the
   open-source XNU, and by community tools); this encodes OUR OWN description of OUR
   OWN virtual devices. It contains no Apple device tree or firmware.

   Layout (little-endian), depth-first:
     node   = u32 nprops, u32 nchildren, prop[nprops], node[nchildren]
     prop   = char name[32] (NUL-padded), u32 len, u8 value[len] (padded to 4 bytes)
   The top bit of a property's len is an Apple flag; we never set it on write and
   mask it off on read. A node's name is the value of its "name" property. */

#define HV_ADT_MAX_PROPS    32
#define HV_ADT_MAX_CHILDREN 32
#define HV_ADT_NAME_LEN     32

typedef struct HvAdtProp {
    char name[HV_ADT_NAME_LEN];
    uint32_t len;
    uint8_t *val;          /* owned copy */
} HvAdtProp;

typedef struct HvAdtNode {
    HvAdtProp props[HV_ADT_MAX_PROPS];
    uint32_t nprops;
    struct HvAdtNode *children[HV_ADT_MAX_CHILDREN];
    uint32_t nchildren;
} HvAdtNode;

/* An empty node (heap). NULL on failure. */
HvAdtNode *hv_adt_node(void);
/* Set/add a property with a copy of `val`. The common case is a "name" first. 0 ok. */
int hv_adt_prop(HvAdtNode *n, const char *name, const void *val, uint32_t len);
/* Convenience: a "name" property (the node's name). */
int hv_adt_name(HvAdtNode *n, const char *name);
/* Convenience: a 2x u64 "reg" property (address, size), as XNU expects. */
int hv_adt_reg(HvAdtNode *n, uint64_t addr, uint64_t size);
/* Attach a child (ownership moves to the parent). 0 ok. */
int hv_adt_child(HvAdtNode *parent, HvAdtNode *child);

/* Encode the tree into out (up to cap bytes) and return the total size needed. If the
   return value is <= cap the whole tree was written; call once with cap 0 to size. 0
   means the tree is malformed. */
size_t hv_adt_encode(const HvAdtNode *root, uint8_t *out, size_t cap);

/* Depth-first search of an encoded blob for the node whose "name" property equals
   node_name, returning that node's property prop_name. Writes the value and its length
   through val and vlen and returns 0, or returns -1 if not found or the blob is bad. */
int hv_adt_find_prop(const uint8_t *blob, size_t len, const char *node_name,
                     const char *prop_name, const uint8_t **val, uint32_t *vlen);

void hv_adt_free(HvAdtNode *root);

#endif
