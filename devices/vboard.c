#include "vboard.h"

#include <stdlib.h>
#include <string.h>

/* Build the self-generated device tree describing this board's devices. */
static int build_dtb(HvVboard *b) {
    HvAdtNode *root = hv_adt_node();
    if (!root) return -1;
    hv_adt_name(root, "device-tree");

    HvAdtNode *mem = hv_adt_node();
    hv_adt_name(mem, "memory");
    hv_adt_reg(mem, b->ram_base, b->ram_size);
    hv_adt_child(root, mem);

    HvAdtNode *aic = hv_adt_node();
    hv_adt_name(aic, "aic");
    hv_adt_reg(aic, HV_VBOARD_AIC_BASE, 0x8000);
    hv_adt_prop(aic, "interrupt-controller", "", 0);
    uint32_t nirq = HV_VBOARD_NR_IRQS;
    hv_adt_prop(aic, "#interrupts", &nirq, sizeof nirq);
    hv_adt_child(root, aic);

    HvAdtNode *fb = hv_adt_node();
    hv_adt_name(fb, "framebuffer");
    hv_adt_reg(fb, HV_VBOARD_FB_BASE, 0x1000);
    hv_adt_child(root, fb);

    size_t need = hv_adt_encode(root, NULL, 0);
    if (!need) { hv_adt_free(root); return -1; }
    b->dtb = malloc(need);
    if (!b->dtb) { hv_adt_free(root); return -1; }
    b->dtb_len = hv_adt_encode(root, b->dtb, need);
    hv_adt_free(root);
    return b->dtb_len == need ? 0 : -1;
}

int hv_vboard_create(HvVboard *b, HvMachine *m, uint64_t ram_size) {
    if (!b || !m || ram_size == 0 || ram_size > (4ull << 30)) return -1;
    memset(b, 0, sizeof *b);
    b->m = m;
    b->ram_base = HV_VBOARD_RAM_BASE;
    b->ram_size = ram_size;
    b->ram = calloc(1, ram_size);
    if (!b->ram) return -1;
    if (hv_machine_add_ram(m, b->ram_base, ram_size, b->ram, 0) != 0) goto fail;
    b->aic = hv_aic_create(m, HV_VBOARD_AIC_BASE, HV_VBOARD_NR_IRQS);
    if (!b->aic) goto fail;
    b->fb = hv_fbdev_create(m, HV_VBOARD_FB_BASE);
    if (!b->fb) goto fail;
    if (build_dtb(b) != 0) goto fail;
    return 0;
fail:
    hv_vboard_destroy(b);
    return -1;
}

int hv_vboard_frame(HvVboard *b, uint8_t *out, uint32_t stride, uint32_t *w, uint32_t *h) {
    return hv_fbdev_frame(b->fb, out, stride, w, h);
}

const uint8_t *hv_vboard_dtb(HvVboard *b, size_t *len) {
    if (len) *len = b->dtb_len;
    return b->dtb;
}

void hv_vboard_destroy(HvVboard *b) {
    if (!b) return;
    hv_aic_free(b->aic);
    hv_fbdev_free(b->fb);
    free(b->dtb);
    free(b->ram);
    b->aic = NULL;
    b->fb = NULL;
    b->dtb = NULL;
    b->ram = NULL;
}
