// Runs before proc_init in a temporary test kernel, with independent PCBs.
#include <default_sched.h>
#include <proc.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

static struct proc_struct jobs[5];
static struct run_queue queue;

static void prepare(struct sched_class *policy, int n)
{
    memset(jobs, 0, sizeof(jobs));
    memset(&queue, 0, sizeof(queue));
    policy->init(&queue);
    assert(policy->pick_next(&queue) == NULL);
    for (int i = 0; i < n; i++) {
        jobs[i].pid = i + 1;
        jobs[i].lab6_priority = i + 1;
        list_init(&jobs[i].run_link);
        skew_heap_init(&jobs[i].lab6_run_pool);
    }
}

static struct proc_struct *take(struct sched_class *policy)
{
    struct proc_struct *p = policy->pick_next(&queue);
    assert(p && p->rq == &queue);
    policy->dequeue(&queue, p);
    assert(p->rq == NULL);
    return p;
}

static void shares(struct sched_class *policy)
{
    int counts[5] = {0};
    prepare(policy, 5);
    for (int i = 0; i < 5; i++) policy->enqueue(&queue, &jobs[i]);
    for (int i = 0; i < 1500; i++) {
        struct proc_struct *p = take(policy);
        counts[p->pid - 1]++;
        policy->enqueue(&queue, p);
    }
    cprintf("%s picks: ", policy->name);
    for (int i = 0; i < 5; i++) {
        cprintf(" %d", counts[i]);
        int expected = policy == &default_sched_class ? 300 : 100 * (i + 1);
        assert(counts[i] >= expected - 1 && counts[i] <= expected + 1);
    }
    cprintf("\n");
}

static void mixed(struct sched_class *policy, bool warm)
{
    int remaining[] = {18, 3, 7};
    int response = 0, turnaround = 0, steps = 0, now = 0;
    prepare(policy, 3);
    for (int i = 0; i < 3; i++) {
        jobs[i].lab6_priority = 1;
        if (warm) jobs[i].burst_ticks = remaining[i];
        policy->enqueue(&queue, &jobs[i]);
    }
    while (queue.proc_num) {
        struct proc_struct *p = take(policy);
        int index = p->pid - 1;
        if (!p->runs++) response += now;
        p->need_resched = 0;
        steps++;
        do {
            policy->proc_tick(&queue, p);
            remaining[index]--;
            now++;
        } while (remaining[index] && !p->need_resched);
        if (remaining[index]) policy->enqueue(&queue, p);
        else turnaround += now;
    }
    assert(now == 28 && policy->pick_next(&queue) == NULL);
    cprintf("%s warm=%d response_sum=%d turnaround_sum=%d picks=%d\n",
            policy->name, warm, response, turnaround, steps);
}

void scheduler_cases(void)
{
    struct sched_class *rr = &default_sched_class, *stride = &stride_sched_class;
    prepare(rr, 2);
    jobs[0].time_slice = 2;
    jobs[1].time_slice = MAX_TIME_SLICE + 1;
    rr->enqueue(&queue, &jobs[0]);
    rr->enqueue(&queue, &jobs[1]);
    assert(take(rr) == &jobs[0] && jobs[0].time_slice == 2);
    assert(take(rr) == &jobs[1] && jobs[1].time_slice == MAX_TIME_SLICE);
    prepare(stride, 2);
    jobs[0].lab6_stride = 0xfffffffeU;
    jobs[1].lab6_stride = 2;
    jobs[0].lab6_priority = 0;
    stride->enqueue(&queue, &jobs[1]);
    stride->enqueue(&queue, &jobs[0]);
    assert(take(stride) == &jobs[0] && jobs[0].lab6_stride == 0x7ffffffdU);
    assert(take(stride) == &jobs[1] && queue.proc_num == 0);
    cprintf("PASS empty, residual slice, oversized slice, zero weight, wraparound\n");
    shares(rr);
    shares(stride);
    mixed(rr, 0);
    mixed(stride, 0);
    mixed(&fifo_sched_class, 0);
    mixed(&sjf_sched_class, 0);
    mixed(&sjf_sched_class, 1);
    mixed(&cfs_sched_class, 0);
    cprintf("PASS scheduler cases\n");
}
