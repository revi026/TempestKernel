// SPDX-License-Identifier: GPL-2.0
/* BPF multi-producer ring buffer, with the Linux ringbuf userspace ABI. Copyright (C) 2026 revi026 */
#include <linux/bpf.h>
#include <linux/filter.h>
#include <linux/mm.h>
#include <linux/vmalloc.h>
#include <linux/slab.h>
#include <linux/log2.h>
#include <linux/poll.h>
#include <linux/irq_work.h>
#include <linux/hardirq.h>
#include <linux/rcupdate.h>

#define RB_BUSY (1U << 31)
#define RB_DISCARD (1U << 30)
#define RB_NO_WAKEUP 1
#define RB_FORCE_WAKEUP 2

struct rb_hdr {
	u32 len;
	u32 pg_off;
};

struct bpf_ringbuf {
	struct bpf_map map;
	raw_spinlock_t lock;
	unsigned long pending; /* earliest record not yet known to be committed */
	wait_queue_head_t waitq;
	struct irq_work work;
	struct page **pages;
	u32 nr_pages;
	void *base;
	unsigned long *consumer;
	unsigned long *producer;
	char *data;
};

static void rb_wakeup(struct irq_work *work)
{
	struct bpf_ringbuf *rb = container_of(work, struct bpf_ringbuf, work);

	wake_up_all(&rb->waitq);
}

static int ringbuf_map_alloc_check(union bpf_attr *attr)
{
	if (attr->key_size || attr->value_size || attr->map_flags ||
	    !is_power_of_2(attr->max_entries) ||
	    !PAGE_ALIGNED(attr->max_entries) || attr->max_entries > (1U << 30))
		return -EINVAL;
	return 0;
}

static void ringbuf_map_free(struct bpf_map *map)
{
	struct bpf_ringbuf *rb = container_of(map, struct bpf_ringbuf, map);
	u32 i;

	synchronize_rcu();
	irq_work_sync(&rb->work);
	if (rb->base)
		vunmap(rb->base);
	if (rb->pages) {
		for (i = 0; i < rb->nr_pages; i++)
			if (rb->pages[i])
				__free_page(rb->pages[i]);
		kfree(rb->pages);
	}
	kfree(rb);
}

static struct bpf_map *ringbuf_map_alloc(union bpf_attr *attr)
{
	struct bpf_ringbuf *rb;
	u32 n = attr->max_entries >> PAGE_SHIFT;
	u32 total = 3 + 2 * n, i, cost;
	int err;

	err = ringbuf_map_alloc_check(attr);
	if (err)
		return ERR_PTR(err);
	cost = 3 + n + DIV_ROUND_UP(sizeof(*rb) + total * sizeof(void *), PAGE_SIZE);
	err = bpf_map_precharge_memlock(cost);
	if (err)
		return ERR_PTR(err);
	rb = kzalloc(sizeof(*rb), GFP_USER);
	if (!rb)
		return ERR_PTR(-ENOMEM);
	init_irq_work(&rb->work, rb_wakeup);
	init_waitqueue_head(&rb->waitq);
	raw_spin_lock_init(&rb->lock);
	rb->nr_pages = 3 + n;
	rb->pages = kcalloc(total, sizeof(*rb->pages), GFP_USER);
	if (!rb->pages)
		goto nomem;
	for (i = 0; i < rb->nr_pages; i++) {
		rb->pages[i] = alloc_page(GFP_USER | __GFP_ZERO);
		if (!rb->pages[i])
			goto nomem;
	}
	for (i = 0; i < n; i++)
		rb->pages[3 + n + i] = rb->pages[3 + i];
	rb->base = vmap(rb->pages, total, VM_MAP, PAGE_KERNEL);
	if (!rb->base)
		goto nomem;
	/* Private first page lets a record recover its owner without exposing
	 * a kernel pointer to userspace. The next pages are ABI positions. */
	*(struct bpf_ringbuf **)rb->base = rb;
	rb->consumer = rb->base + PAGE_SIZE;
	rb->producer = rb->base + 2 * PAGE_SIZE;
	rb->data = rb->base + 3 * PAGE_SIZE;
	rb->map.map_type = attr->map_type;
	rb->map.max_entries = attr->max_entries;
	rb->map.map_flags = attr->map_flags;
	rb->map.pages = cost;
	return &rb->map;
nomem:
	ringbuf_map_free(&rb->map);
	return ERR_PTR(-ENOMEM);
}

static int ringbuf_map_mmap(struct bpf_map *map, struct vm_area_struct *vma)
{
	struct bpf_ringbuf *rb = container_of(map, struct bpf_ringbuf, map);
	unsigned long off = vma->vm_pgoff, addr, pages;
	unsigned long limit = 2 + 2 * (map->max_entries >> PAGE_SHIFT);
	int err;

	pages = (vma->vm_end - vma->vm_start) >> PAGE_SHIFT;
	if (!(vma->vm_flags & VM_SHARED) || off >= limit || pages > limit - off)
		return -EINVAL;
	/* Only consumer_pos may be writable, including via later mprotect. */
	if (vma->vm_flags & VM_WRITE) {
		if (off || pages != 1)
			return -EPERM;
	} else {
		vma->vm_flags &= ~VM_MAYWRITE;
	}
	vma->vm_flags |= VM_DONTEXPAND | VM_DONTDUMP;
	for (addr = vma->vm_start; addr < vma->vm_end; addr += PAGE_SIZE, off++) {
		err = vm_insert_page(vma, addr, rb->pages[1 + off]);
		if (err)
			return err;
	}
	return 0;
}

static unsigned int ringbuf_map_poll(struct bpf_map *map, struct file *file,
				    poll_table *wait)
{
	struct bpf_ringbuf *rb = container_of(map, struct bpf_ringbuf, map);

	poll_wait(file, &rb->waitq, wait);
	return smp_load_acquire(rb->producer) != ACCESS_ONCE(*rb->consumer) ?
		POLLIN | POLLRDNORM : 0;
}

static void *ringbuf_lookup(struct bpf_map *map, void *key)
{
	return ERR_PTR(-EOPNOTSUPP);
}
static int ringbuf_update(struct bpf_map *map, void *key, void *value, u64 flags)
{
	return -EOPNOTSUPP;
}
static int ringbuf_delete(struct bpf_map *map, void *key)
{
	return -EOPNOTSUPP;
}
static int ringbuf_next(struct bpf_map *map, void *key, void *next)
{
	return -EOPNOTSUPP;
}

const struct bpf_map_ops ringbuf_map_ops = {
	.map_alloc_check = ringbuf_map_alloc_check,
	.map_alloc = ringbuf_map_alloc,
	.map_free = ringbuf_map_free,
	.map_mmap = ringbuf_map_mmap,
	.map_poll = ringbuf_map_poll,
	.map_lookup_elem = ringbuf_lookup,
	.map_update_elem = ringbuf_update,
	.map_delete_elem = ringbuf_delete,
	.map_get_next_key = ringbuf_next,
};

BPF_CALL_3(bpf_ringbuf_reserve, struct bpf_map *, map, u64, size, u64, flags)
{
	struct bpf_ringbuf *rb = container_of(map, struct bpf_ringbuf, map);
	unsigned long irqflags, cons, prod, len;
	struct rb_hdr *hdr;

	if (flags || size > RB_DISCARD - sizeof(*hdr) - 7 || in_nmi())
		return 0;
	len = round_up((unsigned long)size + sizeof(*hdr), 8);
	cons = smp_load_acquire(rb->consumer);
	raw_spin_lock_irqsave(&rb->lock, irqflags);
	prod = *rb->producer;
	/* Userspace controls consumer_pos. Never reuse a busy header even
	 * when that position runs ahead of records still being filled.
	 */
	while (rb->pending != prod) {
		u32 old_len;

		hdr = (void *)(rb->data + (rb->pending & (map->max_entries - 1)));
		old_len = smp_load_acquire(&hdr->len);
		if (old_len & RB_BUSY)
			break;
		rb->pending += round_up((old_len & ~RB_DISCARD) + sizeof(*hdr), 8);
	}
	if (len > map->max_entries || prod - cons > map->max_entries - len ||
	    prod - rb->pending > map->max_entries - len) {
		raw_spin_unlock_irqrestore(&rb->lock, irqflags);
		return 0;
	}
	hdr = (void *)(rb->data + (prod & (map->max_entries - 1)));
	hdr->pg_off = ((unsigned long)hdr - (unsigned long)rb->base) >> PAGE_SHIFT;
	ACCESS_ONCE(hdr->len) = size | RB_BUSY;
	smp_store_release(rb->producer, prod + len);
	raw_spin_unlock_irqrestore(&rb->lock, irqflags);
	return (unsigned long)(hdr + 1);
}

static void rb_commit(void *data, u64 flags, bool discard)
{
	struct rb_hdr *hdr = data - sizeof(*hdr);
	void *base = (void *)((unsigned long)hdr & PAGE_MASK) -
		    ((unsigned long)hdr->pg_off << PAGE_SHIFT);
	struct bpf_ringbuf *rb = *(struct bpf_ringbuf **)base;
	u32 len = ACCESS_ONCE(hdr->len) & ~RB_BUSY;
	unsigned long pos = (char *)hdr - rb->data;

	if (discard)
		len |= RB_DISCARD;
	smp_store_release(&hdr->len, len);
	if ((flags & RB_FORCE_WAKEUP) ||
	    (!(flags & RB_NO_WAKEUP) &&
	     (smp_load_acquire(rb->consumer) & (rb->map.max_entries - 1)) == pos))
		irq_work_queue(&rb->work);
}

BPF_CALL_2(bpf_ringbuf_submit, void *, data, u64, flags)
{
	rb_commit(data, flags, false);
	return 0;
}
BPF_CALL_2(bpf_ringbuf_discard, void *, data, u64, flags)
{
	rb_commit(data, flags, true);
	return 0;
}

#define BPF_RB_AVAIL_DATA 0
#define BPF_RB_RING_SIZE 1
#define BPF_RB_CONS_POS 2
#define BPF_RB_PROD_POS 3

/* bpf_ringbuf_output(): copy a record into the ring and commit it. Same ABI as
 * the upstream helper: 0 on success, -EINVAL on bad flags, -EAGAIN when the
 * ring is full or the record cannot be reserved.
 */
BPF_CALL_4(bpf_ringbuf_output, struct bpf_map *, map, void *, data, u64, size,
	   u64, flags)
{
	void *rec;

	if (flags & ~(u64)(RB_NO_WAKEUP | RB_FORCE_WAKEUP))
		return -EINVAL;
	rec = (void *)____bpf_ringbuf_reserve(map, size, 0);
	if (!rec)
		return -EAGAIN;
	memcpy(rec, data, size);
	rb_commit(rec, flags, false);
	return 0;
}

BPF_CALL_2(bpf_ringbuf_query, struct bpf_map *, map, u64, flags)
{
	struct bpf_ringbuf *rb = container_of(map, struct bpf_ringbuf, map);

	switch (flags) {
	case BPF_RB_AVAIL_DATA:
		return smp_load_acquire(rb->producer) -
		       smp_load_acquire(rb->consumer);
	case BPF_RB_RING_SIZE:
		return map->max_entries;
	case BPF_RB_CONS_POS:
		return smp_load_acquire(rb->consumer);
	case BPF_RB_PROD_POS:
		return smp_load_acquire(rb->producer);
	default:
		return 0;
	}
}

const struct bpf_func_proto bpf_ringbuf_output_proto = {
	.func = bpf_ringbuf_output,
	.ret_type = RET_INTEGER,
	.arg1_type = ARG_CONST_MAP_PTR,
	.arg2_type = ARG_PTR_TO_MEM,
	.arg3_type = ARG_CONST_SIZE_OR_ZERO,
	.arg4_type = ARG_ANYTHING,
};
const struct bpf_func_proto bpf_ringbuf_query_proto = {
	.func = bpf_ringbuf_query,
	.ret_type = RET_INTEGER,
	.arg1_type = ARG_CONST_MAP_PTR,
	.arg2_type = ARG_ANYTHING,
};

const struct bpf_func_proto bpf_ringbuf_reserve_proto = {
	.func = bpf_ringbuf_reserve,
	.ret_type = RET_PTR_TO_MEM_OR_NULL,
	.arg1_type = ARG_CONST_MAP_PTR,
	.arg2_type = ARG_CONST_ALLOC_SIZE_OR_ZERO,
	.arg3_type = ARG_ANYTHING,
};
const struct bpf_func_proto bpf_ringbuf_submit_proto = {
	.func = bpf_ringbuf_submit,
	.ret_type = RET_VOID,
	.arg1_type = ARG_PTR_TO_ALLOC_MEM,
	.arg2_type = ARG_ANYTHING,
};
const struct bpf_func_proto bpf_ringbuf_discard_proto = {
	.func = bpf_ringbuf_discard,
	.ret_type = RET_VOID,
	.arg1_type = ARG_PTR_TO_ALLOC_MEM,
	.arg2_type = ARG_ANYTHING,
};

static struct bpf_map_type_list ringbuf_map_type __read_mostly = {
	.ops = &ringbuf_map_ops,
	.type = BPF_MAP_TYPE_RINGBUF,
};

static int __init register_ringbuf_map(void)
{
	bpf_register_map_type(&ringbuf_map_type);
	return 0;
}
late_initcall(register_ringbuf_map);
