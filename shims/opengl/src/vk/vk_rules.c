// Vulkan core: what a finished list's passes load, store and clear.
//
// A chip that draws in tiles (the Raspberry Pi's, Apple's, a phone's) brings each picture a pass draws into from memory
// into its tiles as the pass begins, and writes it back as it ends, unless it is told not to. A PC's hardly cares.
// OpenGL never says what is needed. The whole list does (rsm_rules, on the lists' thread, before it becomes commands):
//
//   - what is replaced before anybody looks at it isn't stored: it is cleared next, or drawn over whole
//   - what is cleared isn't loaded, also where draws without depth come before the clear of it. A clear with no draw after
//     it is done where its picture is drawn into next, and not at all if nobody sees it
//   - what the pass' first draw covers whole isn't loaded (rsm_pass::covered, vk_draw.c)
//   - depth or a stencil that no draw of the pass tests or writes is neither loaded nor stored, where the driver has
//     words for that (VK_EXT_load_store_op_none)
//   - with MSAA the samples become a picture only where somebody looks at it
//   - two passes on the same targets with nothing between them are one
//
// One rule is a guess, as it is about the next frame. The depth a frame leaves behind is kept until frames have begun by
// clearing it 60 times in a row, and dropped from then on. Should one ever need it after all, the log says so, that one
// picture is wrong, and that depth is always kept from then on. Colours that the end of a frame leaves are always kept.
//
//   RS_VK_POISON=1  a test's: what these rules drop is painted, magenta and a depth of 0.5. A PC's chip shows a right
//                   picture whatever it is told here, so only this shows a wrong rule on one
#include "vk_internal.h"

#include <stdlib.h>

enum { RSM_SURE = 60, RSM_NOBODY = UINT32_MAX };

bool rsm_poison(void) {
    static _Atomic int on = -1;
    if (on < 0) {
        const char *e = getenv("RS_VK_POISON");
        on = e && *e && *e != '0';
    }
    return on;
}

// Depth and stencil count as the 4 bytes a small chip has for both of them
size_t rsm_target_bytes(const RSMImage *im, int w, int h, int k) {
    return (size_t)w * (size_t)h * (size_t)im->samples * (k == RSM_COLORS ? rsm_fmt_bytes(im->fmt) : 4);
}

static const unsigned kClears[3] = {GL_COLOR_BUFFER_BIT, GL_DEPTH_BUFFER_BIT, GL_STENCIL_BUFFER_BIT};

static void rsm_meet(RSMImage *im, uint64_t scan) {  // the list's last use of it, the first one met
    if (im->now.seen == scan)
        return;
    im->now.seen = scan;
    im->now.next[0] = im->now.next[1] = RSM_NEXT_NONE;
}

static bool rsm_needed(const rsm_list *l, const rsm_pass *p, const RSMImage *im, int k) {
    int s = k == RSM_STENCILS;
    switch (im->now.next[s]) {
    case RSM_NEXT_READ:
    case RSM_NEXT_LOAD: return true;
    case RSM_NEXT_OVER: return false;
    }
    if (k == RSM_COLORS && im->samples == 1)
        return true;
    if (!l->whole)
        return true;
    return im->samples > 1 ? p->keep_ms : im->now.over[s] < RSM_SURE || im->now.keep || im->now.read;
}

static void rsm_next(RSMImage *im, int k, int next, uint32_t by) {
    im->now.next[k == RSM_STENCILS] = (uint8_t)next;
    im->now.by[k == RSM_STENCILS] = by;
}

static void rsm_read(RSMImage *im, uint64_t scan) {
    rsm_meet(im, scan);
    im->now.read = true;
    rsm_next(im, RSM_DEPTHS, RSM_NEXT_READ, RSM_NOBODY);
    rsm_next(im, RSM_STENCILS, RSM_NEXT_READ, RSM_NOBODY);
}

// Which of the pass' targets its entries touch: bit K. A clear of all the depth, or of the stencil, that comes after draws
// without it becomes the pass' own: the games clear the depth so before what they draw over the finished stage.
static unsigned rsm_touched(rsm_list *l, rsm_pass *p) {
    unsigned t = p->count ? 1u << RSM_COLORS : 0;
    for (uint32_t i = 0; i < p->count && t != 7; i++) {
        rsm_entry *e = &l->entries.v[p->first + i];
        if (e->kind == RSM_E_CLEAR) {
            const bool all = !e->c.rect[0] && !e->c.rect[1] && e->c.rect[2] == p->w && e->c.rect[3] == p->h;
            for (int k = RSM_DEPTHS; k <= RSM_STENCILS; k++) {
                if (!(e->c.what & kClears[k]) || t >> k & 1)
                    continue;
                if (!all) {
                    t |= 1u << k;
                    continue;
                }
                p->clear |= kClears[k];
                e->c.what &= ~kClears[k];
                if (k == RSM_DEPTHS)
                    p->clear_depth = e->c.depth;
                else
                    p->clear_stencil = e->c.stencil;
            }
            continue;
        }
        uint64_t ds = e->kind == RSM_E_DRAW ? l->dyns.v[e->d.dyn].ds : e->c.ds;
        t |= (unsigned)((ds & 7) != VK_COMPARE_OP_ALWAYS || (ds >> 3 & 1)) << RSM_DEPTHS;
        t |= (unsigned)(ds >> 4 & 1) << RSM_STENCILS;
    }
    return t;
}

// The clear of pass P's target K is Q's from now on.
static void rsm_clear_moves(const rsm_pass *p, rsm_pass *q, int k) {
    q->clear |= kClears[k];
    q->gone = false;  // (it may have had nothing left to do)
    q->load[k] = VK_ATTACHMENT_LOAD_OP_CLEAR;
    if (k == RSM_COLORS)
        for (int i = 0; i < 4; i++)
            q->clear_color[i] = p->clear_color[i];
    else if (k == RSM_DEPTHS)
        q->clear_depth = p->clear_depth;
    else
        q->clear_stencil = p->clear_stencil;
}

static bool rsm_same_target(const rsm_pass *p, const rsm_pass *q, int k) {
    return p->w == q->w && p->h == q->h &&
           (k == RSM_COLORS ? p->color_view == q->color_view && p->color_ms_view == q->color_ms_view
                            : p->depth_view == q->depth_view && p->depth_ms_view == q->depth_ms_view);
}

// One target of pass I: K, whose own image is IM (the colours, or the depth and stencil) and whose samples are MS.
static void rsm_target_ops(rsm_list *l, uint32_t i, int k, bool touched, RSMImage *im, RSMImage *ms, bool whole) {
    rsm_pass *p = &l->passes.v[i];
    RSMImage *to = ms ? ms : im;
    const unsigned bit = kClears[k];
    whole = whole && im->levels == 1 && im->slices == 1;
    // A target with samples also becomes the game's own picture, if somebody looks at that before it is replaced again
    bool shown = ms && (touched || p->clear & bit) && rsm_needed(l, p, im, k);
    if (!touched && p->clear & bit && !shown) {
        // A clear that no draw follows here: later, or never
        const uint8_t next = to->now.next[k == RSM_STENCILS];
        rsm_pass *q = next == RSM_NEXT_LOAD ? &l->passes.v[to->now.by[k == RSM_STENCILS]] : NULL;
        if (q && rsm_same_target(p, q, k) && q->load[k] != VK_ATTACHMENT_LOAD_OP_CLEAR) {
            rsm_clear_moves(p, q, k);
            rsm_next(to, k, whole ? RSM_NEXT_OVER : RSM_NEXT_READ, RSM_NOBODY);
            p->clear &= ~bit;
        } else if (!rsm_needed(l, p, to, k) &&
                   !(k == RSM_STENCILS && p->load[RSM_DEPTHS] == VK_ATTACHMENT_LOAD_OP_CLEAR)) {
            p->clear &= ~bit;  // (a stencil's with its depth's: drivers clear both together the quickest)
        }
        if (!(p->clear & bit) && whole)
            p->drop |= (uint8_t)(1u << k);
    }
    bool needed = rsm_needed(l, p, to, k);
    if (!touched && !(p->clear & bit) && rsv.none) {  // (it passes this pass by)
        p->load[k] = VK_ATTACHMENT_LOAD_OP_NONE_EXT;
        p->store[k] = VK_ATTACHMENT_STORE_OP_NONE_EXT;
        return;
    }
    bool covered = k == RSM_COLORS && p->covered;
    p->load[k] = p->clear & bit                     ? VK_ATTACHMENT_LOAD_OP_CLEAR
                 : covered || (!touched && !needed) ? VK_ATTACHMENT_LOAD_OP_DONT_CARE
                                                    : VK_ATTACHMENT_LOAD_OP_LOAD;
    p->store[k] = needed ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
    p->drop |= (uint8_t)(!needed << k);
    if (p->load[k] == VK_ATTACHMENT_LOAD_OP_LOAD)
        rsm_next(to, k, RSM_NEXT_LOAD, i);
    else
        rsm_next(to, k, whole ? RSM_NEXT_OVER : RSM_NEXT_READ, RSM_NOBODY);
    if (!ms)
        return;
    if (shown) {
        p->resolve[k != RSM_COLORS] = true;
        rsm_next(im, k, whole ? RSM_NEXT_OVER : RSM_NEXT_READ, RSM_NOBODY);
    } else if (touched || p->clear & bit) {
        p->drop |= (uint8_t)(8u << k);
    }
}

static void rsm_pass_rules(rsm_list *l, uint32_t i, uint64_t scan) {
    rsm_pass *p = &l->passes.v[i];
    unsigned touched = rsm_touched(l, p);
    for (int k = 0; k < 3; k++) {
        p->load[k] = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        p->store[k] = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    }
    RSMImage *all[4] = {p->color, p->depth, p->color_ms, p->depth_ms};
    for (int t = 0; t < 4; t++)
        if (all[t])
            rsm_meet(all[t], scan);
    // (the samples of depth and stencil become a picture together: where one is looked at, both have to be there)
    for (int k = RSM_DEPTHS; k <= RSM_STENCILS && p->depth_ms; k++)
        if ((touched >> k & 1 || p->clear & kClears[k]) && rsm_needed(l, p, p->depth, k))
            touched |= 1u << RSM_DEPTHS | 1u << RSM_STENCILS;
    if (p->color)
        rsm_target_ops(l, i, RSM_COLORS, touched & 1, p->color, p->color_ms, p->color_whole);
    if (p->depth && p->depth->aspect & VK_IMAGE_ASPECT_DEPTH_BIT)
        rsm_target_ops(l, i, RSM_DEPTHS, touched >> 1 & 1, p->depth, p->depth_ms, p->depth_whole);
    if (p->depth && p->depth->aspect & VK_IMAGE_ASPECT_STENCIL_BIT)
        rsm_target_ops(l, i, RSM_STENCILS, touched >> 2 & 1, p->depth, p->depth_ms, p->depth_whole);
    for (uint32_t s = 0; s < p->n_sampled; s++)
        rsm_read(l->sampled.v[p->sampled + s], scan);
    p->gone = !p->count && !p->clear && !p->resolve[0] && !p->resolve[1];
}

static void rsm_copy_rules(const rsm_copy *c, uint64_t scan) {
    if (c->dst) {
        RSMImage *im = c->dst;
        rsm_meet(im, scan);
        bool over = (c->kind == RSM_C_UPLOAD || c->kind == RSM_C_IMAGE) && im->levels == 1 && im->slices == 1 &&
                    !c->x && !c->y && c->w == im->w && c->h == im->h;
        for (int k = RSM_DEPTHS; k <= RSM_STENCILS; k++)
            rsm_next(im, k, over ? RSM_NEXT_OVER : RSM_NEXT_READ, RSM_NOBODY);
    }
    if (c->src)
        rsm_read(c->src, scan);
}

// Q, the pass on the same targets after P with nothing between them, goes on in P.
static bool rsm_pass_joins(rsm_pass *p, const rsm_pass *q) {
    // (P's entries and what they sample stay one piece of the list's: a pass between them that came to nothing, its draws
    // left out, may have noted a texture)
    if (p->first + p->count != q->first || p->sampled + p->n_sampled != q->sampled)
        return false;
    if (!rsm_same_target(p, q, RSM_COLORS) || !rsm_same_target(p, q, RSM_DEPTHS) || q->clear)
        return false;
    for (int k = 0; k < 3; k++)
        if (q->load[k] == VK_ATTACHMENT_LOAD_OP_DONT_CARE && (k == RSM_COLORS ? q->color : q->depth) &&
            !(k == RSM_STENCILS && !(q->depth->aspect & VK_IMAGE_ASPECT_STENCIL_BIT)))
            return false;
    for (int k = 0; k < 3; k++) {
        if (q->load[k] != VK_ATTACHMENT_LOAD_OP_LOAD)
            continue;
        if (p->load[k] == VK_ATTACHMENT_LOAD_OP_NONE_EXT)
            p->load[k] = q->load[k];
        p->store[k] = q->store[k];
        p->drop = (uint8_t)((p->drop & ~(9u << k)) | (q->drop & 9u << k));
    }
    p->resolve[0] |= q->resolve[0], p->resolve[1] |= q->resolve[1];
    p->count += q->count;
    p->n_sampled += q->n_sampled;
    return true;
}

void rsm_rules(rsm_list *l) {
    static _Atomic uint64_t scans;
    const uint64_t scan = atomic_fetch_add(&scans, 1) + 1;
    for (uint32_t i = l->steps.n; i-- > 0;) {
        const rsm_step *s = &l->steps.v[i];
        if (s->pass)
            rsm_pass_rules(l, s->at, scan);
        else
            rsm_copy_rules(&l->copies.v[s->at], scan);
    }
    // How each depth is used first, as the next frame may use it: what the guess goes by
    for (uint32_t i = 0; i < l->passes.n; i++) {
        RSMImage *im = l->passes.v[i].depth;
        if (!im || im->now.seen != scan)
            continue;
        im->now.seen = 0;
        for (int s = 0; s < 2; s++)
            if (im->now.next[s] == RSM_NEXT_OVER)
                im->now.over[s]++;
            else if (im->now.next[s] != RSM_NEXT_NONE)
                im->now.over[s] = 0;
    }
    rsm_pass *last = NULL;
    for (uint32_t i = 0; i < l->steps.n; i++) {
        const rsm_step *s = &l->steps.v[i];
        rsm_pass *p = s->pass ? &l->passes.v[s->at] : NULL;
        if (p && p->gone)
            continue;
        if (p && last && rsm_pass_joins(last, p))
            p->gone = p->joined = true;
        else
            last = p;
    }
}
