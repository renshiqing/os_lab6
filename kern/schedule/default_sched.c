#include <defs.h>          // 提供基本数据类型、NULL 等宏定义
#include <list.h>          // 提供双向循环链表相关的数据结构和操作函数
#include <proc.h>          // 提供进程控制块 proc_struct 的定义
#include <assert.h>        // 提供 assert() 断言，用于检查程序运行状态
#include <default_sched.h> // 提供默认调度器相关的接口和宏定义

//lab6 function2 2412396

// ============================================================
// 第一部分：Round Robin 时间片轮转调度算法
// ============================================================

/**
 * RR_init - 初始化 RR 调度器的运行队列
 *
 * 参数：
 * rq：指向需要初始化的运行队列。
 *
 * 主要功能：
 * 1. 初始化存放可运行进程的双向循环链表。
 * 2. 将运行队列中的进程数量初始化为 0。
 * 3. 初始化其他调度算法可能使用的数据结构。
 * 4. 检查并设置运行队列的最大时间片。
 *
 * 该函数通常在 sched_init() 初始化调度器时被调用。
 */
static void RR_init(struct run_queue *rq)
{
    // 初始化运行队列的双向循环链表。
    // 初始化完成后，run_list 的 prev 和 next 均指向自身，
    // 表示当前运行队列为空，没有等待 CPU 调度的进程。
    list_init(&rq->run_list);

    // 初始化运行队列中的进程数量为 0。
    // 后续每次进程入队时加 1，出队时减 1。
    rq->proc_num = 0;

    // 初始化 Stride 调度算法使用的斜堆根节点指针。
    // 虽然 RR 调度算法主要使用双向循环链表，
    // 但不同调度算法共用同一个 run_queue 结构体，
    // 因此将该指针置为 NULL，保证运行队列初始状态明确。
    rq->lab6_run_pool = NULL;

    // 检查运行队列的最大时间片是否已经被正确设置。
    // 如果最大时间片为 0 或负数，说明该参数无效，
    // 此时使用系统提供的默认最大时间片 MAX_TIME_SLICE。
    // 如果调度框架已经设置了合法的最大时间片，则保留原值。
    if (rq->max_time_slice <= 0)
        rq->max_time_slice = MAX_TIME_SLICE;
}


/**
 * RR_enqueue - 将一个可运行进程加入 RR 运行队列
 *
 * 参数：
 * rq：目标运行队列。
 * proc：需要加入运行队列的进程控制块。
 *
 * 主要功能：
 * 1. 检查进程是否已经位于某个运行队列中。
 * 2. 将进程插入运行队列尾部。
 * 3. 检查并初始化进程的剩余时间片。
 * 4. 更新进程所属的运行队列以及队列中的进程数量。
 *
 * RR 调度算法采用先进先出的队列组织方式，
 * 新加入的进程需要排在其他等待运行的进程后面。
 */
static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    // 使用断言检查进程入队前的状态是否合法。
    //
    // proc->rq == NULL：
    // 表示该进程当前不属于任何运行队列。
    //
    // list_empty(&proc->run_link)：
    // 表示该进程对应的链表节点处于独立自环状态，
    // 尚未连接到其他运行队列节点。
    //
    // 同时满足这两个条件才能执行入队操作，
    // 从而及时发现重复入队问题，避免破坏双向循环链表结构，
    // 以及运行队列中的进程数量被重复统计。
    assert(proc->rq == NULL && list_empty(&proc->run_link));

    // 将当前进程的 run_link 节点插入运行队列的尾部。
    //
    // run_list 是双向循环链表的头节点，
    // run_list.next 指向队首进程，
    // run_list.prev 指向队尾进程。
    //
    // list_add_before() 将新节点插入指定节点之前。
    // 由于这里指定的是链表头节点，
    // 因此在头节点之前插入就相当于在队尾插入。
    //
    // 这种操作保证新加入的进程按照入队顺序等待执行，
    // 从而满足 RR 时间片轮转算法的公平性要求。
    list_add_before(&rq->run_list, &proc->run_link);

    // 检查进程当前剩余的时间片是否合法。
    //
    // 第一种情况：proc->time_slice <= 0
    // 表示该进程刚刚创建，尚未分配时间片，
    // 或者上一轮运行时已经耗尽时间片。
    //
    // 第二种情况：proc->time_slice > rq->max_time_slice
    // 表示该进程的剩余时间片超过了系统允许的最大值。
    //
    // 对上述两种情况，重新分配一个完整的时间片。
    // 如果进程仍具有合法的剩余时间片，则保留原来的值，
    // 避免进程每次重新入队都额外获得完整的时间片。
    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice)
        proc->time_slice = rq->max_time_slice;

    // 更新进程所属的运行队列指针，
    // 表明该进程已经成功加入当前运行队列。
    proc->rq = rq;

    // 运行队列中的进程数量加 1，
    // 保证 proc_num 与实际链表节点数量保持一致。
    ++rq->proc_num;
}


/**
 * RR_dequeue - 将指定进程从运行队列中移除
 *
 * 参数：
 * rq：当前运行队列。
 * proc：需要从运行队列中移除的进程。
 *
 * 主要功能：
 * 1. 检查进程是否属于当前运行队列。
 * 2. 删除进程对应的链表节点。
 * 3. 清除进程所属的运行队列指针。
 * 4. 更新队列中的进程数量。
 *
 * 当调度器选中某个进程准备运行时，
 * 通常需要先将该进程从等待运行的队列中移除。
 */
static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    // 使用断言检查出队操作是否合法。
    //
    // proc->rq == rq：
    // 确保目标进程确实属于当前运行队列。
    //
    // rq->proc_num > 0：
    // 确保运行队列中至少存在一个进程，
    // 防止进程数量出现下溢。
    //
    // !list_empty(&proc->run_link)：
    // 确保进程的链表节点已经连接到链表中，
    // 避免重复删除尚未入队或者已经出队的进程。
    assert(proc->rq == rq && rq->proc_num > 0 &&
           !list_empty(&proc->run_link));

    // 从双向循环链表中删除当前进程对应的节点。
    //
    // list_del_init() 主要完成两个操作：
    // 1. 将当前节点的前驱节点和后继节点重新连接。
    // 2. 将被删除节点的 prev 和 next 重新指向自身。
    //
    // 这样既能保持原有运行队列结构的完整性，
    // 又能使被移除的进程在之后安全地重新入队。
    list_del_init(&proc->run_link);

    // 将进程所属的运行队列指针设置为 NULL，
    // 表示该进程当前已经不在任何等待运行的队列中。
    proc->rq = NULL;

    // 运行队列中的进程数量减 1，
    // 保证队列中的进程数量与实际链表状态一致。
    --rq->proc_num;
}


/**
 * RR_pick_next - 选择下一个需要运行的进程
 *
 * 参数：
 * rq：当前运行队列。
 *
 * 返回值：
 * 当运行队列非空时，返回队首进程的进程控制块指针。
 * 当运行队列为空时，返回 NULL。
 *
 * RR 调度算法按照先进先出的顺序选择进程，
 * 因此只需要获取运行队列的第一个有效节点。
 */
static struct proc_struct *RR_pick_next(struct run_queue *rq)
{
    // 判断当前运行队列是否为空。
    // 如果链表头节点的 next 指针指向自身，
    // 则说明运行队列中不存在等待运行的进程。
    //
    // 此时返回 NULL，由上层 schedule() 决定后续处理，
    // 例如在没有普通可运行进程时选择 idleproc。
    if (list_empty(&rq->run_list))
        return NULL;

    // list_next(&rq->run_list)：
    // 获取双向循环链表头节点之后的第一个有效节点，
    // 即等待时间最靠前的进程对应的 run_link 节点。
    //
    // le2proc(..., run_link)：
    // 根据 run_link 在 proc_struct 结构体中的偏移量，
    // 将链表节点指针转换为对应的进程控制块指针。
    //
    // 这里只负责选择下一进程，不直接执行出队操作。
    // 后续由通用调度框架调用 RR_dequeue() 完成出队。
    return le2proc(list_next(&rq->run_list), run_link);
}


/**
 * RR_proc_tick - 处理当前进程的时钟节拍
 *
 * 参数：
 * rq：当前运行队列。
 * proc：当前正在占用 CPU 运行的进程。
 *
 * 主要功能：
 * 1. 在时钟中断发生时减少当前进程的剩余时间片。
 * 2. 判断当前进程的时间片是否已经耗尽。
 * 3. 时间片耗尽时设置重新调度标志。
 *
 * 该函数通常由时钟中断处理函数通过
 * sched_class_proc_tick(current) 间接调用。
 */
static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    // 如果当前进程仍然具有剩余时间片，
    // 则每发生一次时钟中断，将剩余时间片减 1。
    //
    // 先判断时间片是否大于 0，
    // 可以避免已经耗尽的时间片继续减小。
    if (proc->time_slice > 0)
        --proc->time_slice;

    // 判断当前进程的时间片是否已经耗尽。
    //
    // 如果剩余时间片为 0，则将 need_resched 设置为 1，
    // 表示当前进程需要重新参与 CPU 调度。
    //
    // 在后续合适的调度时机，内核会检查该标志，
    // 并调用 schedule() 重新选择下一个运行进程。
    //
    // 这里只负责设置调度请求，
    // 具体的进程选择和上下文切换由调度框架完成。
    if (proc->time_slice == 0)
        proc->need_resched = 1;
}


/**
 * default_sched_class - 定义 RR 调度算法对应的调度类
 *
 * 通过 struct sched_class 中的函数指针，
 * 将 RR 调度算法的具体实现注册到统一调度框架中。
 *
 * 当 sched_init() 将当前调度类设置为 default_sched_class 后，
 * 通用调度框架就可以通过统一接口调用 RR 调度算法。
 */
*在 Lab6 中，系统启动后首先由 OpenSBI 完成底层硬件初始化，随后通过 `entry.S` 设置内核栈并进入 `kern_init()` 函数。
*在依次完成物理内存管理、中断处理机制和虚拟内存管理的初始化后，内核调用 `sched_init()` 初始化调度器。
*该函数首先初始化定时器链表，选择当前使用的调度算法，设置全局运行队列及最大时间片。
*以 RR 调度算法为例，在 `default_sched.c` 中定义了 `default_sched_class` 结构体，将调度类的五个函数指针分别绑定到 `RR_init`、`RR_enqueue`、`RR_dequeue`、`RR_pick_next` 和 `RR_proc_tick`。
*随后，在 `sched_init()` 中通过 `sched_class = &default_sched_class` 建立通用调度框架与 RR 调度算法之间的关联，并调用 `sched_class->init(rq)`，实际执行 `RR_init()`，完成运行队列的初始化。
*之后，内核调用 `proc_init()` 创建初始进程，开启时钟中断并进入 `cpu_idle()`。通过这种函数指针绑定机制，调度框架能够使用统一接口调用具体的调度算法，实现调度机制与调度策略的分离，方便后续切换和扩展其他调度算法。
struct sched_class default_sched_class = {
    "RR_scheduler",  // 调度算法名称，用于标识当前使用的调度器
    RR_init,         // 初始化运行队列
    RR_enqueue,      // 将可运行进程加入队尾
    RR_dequeue,      // 将指定进程从运行队列中移除
    RR_pick_next,    // 选择队首进程作为下一个运行进程
    RR_proc_tick     // 更新剩余时间片并设置重新调度标志
};


// ============================================================
// 第二部分：FIFO 先进先出调度算法
// ============================================================

// FIFO 和估计型 SJF 均采用非抢占式调度策略。
// 它们的时钟节拍函数不会因时间片耗尽主动请求重新调度。
// 在普通运行情况下，进程主要通过主动让出 CPU、阻塞或退出
// 触发下一次调度。

/**
 * fifo_tick - FIFO 调度算法的时钟节拍处理函数
 *
 * FIFO 调度算法按照进程进入运行队列的顺序执行。
 * 当前进程获得 CPU 后，可以持续运行，
 * 直到主动让出 CPU、发生阻塞或者执行结束。
 *
 * 因此该函数不需要执行时间片递减操作，
 * 也不需要根据时间片设置 need_resched 标志。
 */
static void fifo_tick(struct run_queue *rq, struct proc_struct *proc)
{
    // FIFO 为非抢占式调度算法。
    // 即使发生时钟中断，也不主动终止当前进程的运行。
    // 保留空函数是为了满足统一调度类接口的要求。
}


/**
 * fifo_sched_class - 定义 FIFO 调度算法对应的调度类
 *
 * FIFO 与 RR 使用相同的运行队列组织方式，
 * 均采用双向循环链表，并按照队尾插入、队首选择的顺序运行。
 *
 * 两者的主要区别在于时钟中断到来后的处理方式：
 * RR 会消耗时间片，并在时间片耗尽时请求调度。
 * FIFO 不使用时间片触发抢占。
 *
 * 因此可以直接复用 RR 的初始化、入队、出队和选择函数，
 * 仅需要替换时钟节拍处理函数。
 */
struct sched_class fifo_sched_class = {
    "FIFO",          // 调度算法名称
    RR_init,         // 复用 RR 的运行队列初始化函数
    RR_enqueue,      // 复用 RR 的队尾入队函数
    RR_dequeue,      // 复用 RR 的出队函数
    RR_pick_next,    // 复用 RR 的队首选择函数
    fifo_tick        // 使用 FIFO 自己的非抢占式时钟处理函数
};


// ============================================================
// 第三部分：SJF 估计型短作业优先调度算法
// ============================================================

/**
 * sjf_tick - 统计当前进程本轮实际使用的 CPU 时间
 *
 * SJF（Shortest Job First）调度算法优先选择
 * 预计 CPU 运行时间最短的进程。
 *
 * 由于操作系统通常无法提前准确得知进程下一次需要运行多久，
 * 因此需要根据进程历史运行时间预测下一次 CPU 执行时间。
 */
static void sjf_tick(struct run_queue *rq, struct proc_struct *proc)
{
    // 每发生一次时钟中断，
    // 将当前进程本轮已经使用的 CPU 节拍数量加 1。
    //
    // burst_ticks 用于记录本轮 CPU 运行时间，
    // 后续在进程重新入队时用于更新运行时间估计值。
    //
    // 此处不设置 need_resched，
    // 因为当前实现采用非抢占式 SJF 调度策略。
    ++proc->burst_ticks;
}


/**
 * sjf_enqueue - 将进程加入 SJF 运行队列
 *
 * 主要功能：
 * 1. 初始化进程的预计 CPU 运行时间。
 * 2. 根据上一次实际运行时间更新估计值。
 * 3. 将进程加入运行队列。
 */
static void sjf_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    // 如果进程尚未建立有效的运行时间估计值，
    // 说明该进程可能是第一次进入运行队列。
    //
    // 由于此时没有历史运行数据可以参考，
    // 使用运行队列的最大时间片作为初始估计值。
    if (!proc->burst_estimate)
        proc->burst_estimate = rq->max_time_slice;

    // 判断当前进程是否已经积累了实际运行时间。
    // 如果 burst_ticks 不为 0，
    // 则说明该进程之前已经获得过 CPU 并执行了一段时间。
    if (proc->burst_ticks) {

        // 根据历史估计值和最近一次实际运行时间，
        // 计算下一次 CPU 运行时间的估计值。
        //
        // 计算公式为：
        // 新估计值 = (旧估计值 + 实际运行时间 + 1) / 2
        //
        // 历史估计值和最近一次实际运行时间各占约 50% 权重。
        // 加 1 用于对非负整数平均值进行向上取整，
        // 减少整数除法直接向下取整产生的偏差。
        //
        // 例如，历史估计值为 5，实际运行时间为 2，
        // 则新的估计值为 (5 + 2 + 1) / 2 = 4。
        proc->burst_estimate =
            (proc->burst_estimate + proc->burst_ticks + 1) / 2;

        // 本轮实际运行时间已经用于更新估计值，
        // 因此将 burst_ticks 清零，
        // 为下一轮 CPU 运行时间统计做准备。
        proc->burst_ticks = 0;
    }

    // 复用 RR 的入队函数，将进程加入运行队列尾部。
    //
    // 当前 SJF 实现不要求在入队时按照运行时间排序，
    // 而是在选择下一进程时遍历整个运行队列，
    // 找到预计运行时间最短的进程。
    RR_enqueue(rq, proc);
}


/**
 * sjf_pick - 选择预计 CPU 运行时间最短的进程
 *
 * 主要思路：
 * 遍历运行队列中的所有进程，
 * 比较各个进程的 burst_estimate，
 * 最终返回估计运行时间最短的进程。
 *
 * 时间复杂度为 O(n)，其中 n 为运行队列中的进程数量。
 */
static struct proc_struct *sjf_pick(struct run_queue *rq)
{
    // best 用于保存目前找到的预计运行时间最短的进程。
    // 初始化为 NULL，表示尚未找到候选进程。
    struct proc_struct *best = NULL;

    // 保存运行队列的链表头节点地址，
    // 用于确定遍历的起点和结束条件。
    list_entry_t *head = &rq->run_list;

    // 从运行队列的第一个有效节点开始遍历。
    //
    // list_next(head) 获取队首节点。
    // it != head 表示尚未重新回到链表头节点。
    // list_next(it) 获取下一个进程对应的链表节点。
    for (list_entry_t *it = list_next(head);
         it != head;
         it = list_next(it)) {

        // 根据链表节点地址获取对应的进程控制块。
        struct proc_struct *p = le2proc(it, run_link);

        // 如果当前尚未选择候选进程，
        // 或者当前进程的预计运行时间比已有候选进程更短，
        // 则更新 best，使其指向当前进程。
        //
        // 这里使用严格小于号。
        // 当两个进程的预计运行时间相同时，
        // 保留在队列中位置更靠前的进程。
        if (!best || p->burst_estimate < best->burst_estimate)
            best = p;
    }

    // 返回预计运行时间最短的进程。
    // 如果运行队列为空，循环不会执行，最终返回 NULL。
    return best;
}


/**
 * sjf_sched_class - 定义估计型 SJF 调度类
 *
 * 复用 RR 的运行队列初始化和出队操作，
 * 自行实现运行时间估计、最短作业选择及运行时间统计。
 */
struct sched_class sjf_sched_class = {
    "SJF-estimated", // 调度算法名称
    RR_init,         // 复用 RR 的运行队列初始化函数
    sjf_enqueue,     // 更新进程的预计运行时间并入队
    RR_dequeue,      // 复用 RR 的出队函数
    sjf_pick,        // 选择预计运行时间最短的进程
    sjf_tick         // 统计进程实际消耗的 CPU 时间
};


// ============================================================
// 第四部分：CFS 简化完全公平调度算法
// ============================================================

// 当前实现是面向单核处理器的简化 CFS 调度模型。
// 通过维护进程的虚拟运行时间 vruntime，
// 根据进程权重分配 CPU 运行时间。

// 定义全局最小虚拟运行时间。
// 每次选择进程时，根据选中进程的虚拟运行时间更新该变量。
// 新进程或重新唤醒的进程入队时可以参考该数值，
// 避免其虚拟运行时间过小而长期占据调度优势。
static uint64_t min_vruntime;


/**
 * cfs_init - 初始化 CFS 调度器
 *
 * 主要功能：
 * 1. 初始化运行队列。
 * 2. 初始化系统的最小虚拟运行时间。
 */
static void cfs_init(struct run_queue *rq)
{
    // 复用 RR 调度器的初始化函数，
    // 完成双向循环链表、进程数量等字段的初始化。
    RR_init(rq);

    // 系统刚启动时，各个进程尚未获得 CPU 时间，
    // 因此将最小虚拟运行时间初始化为 0。
    min_vruntime = 0;
}


/**
 * cfs_enqueue - 将进程加入 CFS 运行队列
 *
 * 该函数在普通入队操作之前，
 * 对进程的虚拟运行时间进行必要的调整，
 * 防止新创建或长期休眠的进程获得过多调度优势。
 */
static void cfs_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    // 判断当前进程的虚拟运行时间是否小于
    // 调度器记录的最小虚拟运行时间。
    //
    // 新创建的进程通常具有较小的初始 vruntime。
    // 长期处于阻塞状态的进程，其 vruntime 也可能落后较多。
    //
    // 如果直接将这些进程加入运行队列，
    // 它们可能因为 vruntime 过小而被连续选中。
    //
    // 因此将过小的 vruntime 提升到 min_vruntime，
    // 使进程从当前调度基准附近开始参与竞争。
    if (proc->vruntime < min_vruntime)
        proc->vruntime = min_vruntime;

    // 调用 RR 的入队函数，
    // 将当前进程加入双向循环链表，
    // 同时维护 rq 指针和 proc_num 等运行队列状态。
    RR_enqueue(rq, proc);
}


/**
 * cfs_pick - 选择虚拟运行时间最小的进程
 *
 * CFS 的基本思想是优先调度虚拟运行时间最小的进程，
 * 使各个可运行进程按照自身权重获得相应的 CPU 时间。
 *
 * 当前实现采用遍历双向循环链表的方式查找最小值，
 * 时间复杂度为 O(n)。
 */
static struct proc_struct *cfs_pick(struct run_queue *rq)
{
    // 保存当前找到的虚拟运行时间最小的进程。
    struct proc_struct *best = NULL;

    // 获取运行队列的链表头节点。
    list_entry_t *head = &rq->run_list;

    // 遍历运行队列中的所有进程。
    for (list_entry_t *it = list_next(head);
         it != head;
         it = list_next(it)) {

        // 将链表节点转换为对应的进程控制块。
        struct proc_struct *p = le2proc(it, run_link);

        // 如果尚未找到候选进程，
        // 或者当前进程的虚拟运行时间更小，
        // 则将当前进程设置为新的候选进程。
        //
        // 虚拟运行时间越小，
        // 表示该进程按权重折算后的累计 CPU 使用量越少，
        // 因此应当优先获得 CPU。
        if (!best || p->vruntime < best->vruntime)
            best = p;
    }

    // 如果成功找到可运行进程，
    // 则使用该进程的 vruntime 更新调度基准。
    //
    // 后续新进程入队或阻塞进程重新唤醒时，
    // 可以根据这一基准调整自身的虚拟运行时间。
    if (best)
        min_vruntime = best->vruntime;

    // 返回虚拟运行时间最小的进程。
    // 当运行队列为空时，返回 NULL。
    return best;
}


/**
 * cfs_tick - 更新当前进程的虚拟运行时间
 *
 * 每发生一次时钟中断，
 * 根据进程的调度权重增加相应的虚拟运行时间，
 * 并请求重新进行调度。
 */
static void cfs_tick(struct run_queue *rq, struct proc_struct *proc)
{
    // 获取当前进程的调度权重。
    //
    // 如果 lab6_priority 不为 0，
    // 则使用进程设置的优先级作为权重。
    //
    // 如果 lab6_priority 为 0，
    // 则使用默认权重 1，防止后续除法出现除零错误。
    uint32_t weight = proc->lab6_priority ?
                      proc->lab6_priority : 1;

    // 根据进程权重更新虚拟运行时间。
    //
    // 1ULL 表示无符号长长整型常量 1。
    // 1ULL << 32 表示将其左移 32 位，即 2 的 32 次方。
    //
    // 虚拟运行时间的增量计算公式为：
    // delta_vruntime = 2^32 / weight
    //
    // 使用较大的整数作为缩放因子，
    // 可以提高整数除法表示不同权重比例时的精度。
    //
    // 进程权重越大，每个时钟节拍增加的 vruntime 越少，
    // 因此该进程更容易在后续调度中被选中，
    // 从而获得更多的 CPU 运行时间。
    proc->vruntime += (1ULL << 32) / weight;

    // 每处理一个时钟节拍，就设置重新调度标志。
    //
    // 使调度器能够在合适的调度时机重新比较
    // 各个可运行进程的虚拟运行时间，
    // 选择当前 vruntime 最小的进程运行。
    //
    // 设置该标志并不意味着一定会切换到其他进程，
    // 如果当前进程仍然满足选择条件，则可能继续运行。
    proc->need_resched = 1;
}


/**
 * cfs_sched_class - 定义简化 CFS 调度类
 *
 * 通过统一调度框架提供的五个函数指针，
 * 注册 CFS 调度算法的具体实现。
 */
struct sched_class cfs_sched_class = {
    "CFS-model",     // 调度算法名称
    cfs_init,        // 初始化运行队列和最小虚拟运行时间
    cfs_enqueue,     // 调整虚拟运行时间并将进程加入运行队列
    RR_dequeue,      // 复用 RR 的出队函数
    cfs_pick,        // 选择虚拟运行时间最小的进程
    cfs_tick         // 根据权重更新虚拟运行时间并请求重新调度
};
