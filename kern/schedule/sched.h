#ifndef __KERN_SCHEDULE_SCHED_H__
#define __KERN_SCHEDULE_SCHED_H__

#include <defs.h>
#include <list.h>
#include <skew_heap.h>

#define MAX_TIME_SLICE 5

struct proc_struct;

struct run_queue;

// The introduction of scheduling classes is borrrowed from Linux, and makes the
// core scheduler quite extensible. These classes (the scheduler modules) encapsulate
// the scheduling policies.
struct sched_class
{
    // the name of sched_class
    const char *name;
    // Init the run queue
    void (*init)(struct run_queue *rq);
    // put the proc into runqueue, and this function must be called with rq_lock
    void (*enqueue)(struct run_queue *rq, struct proc_struct *proc);
    // get the proc out runqueue, and this function must be called with rq_lock
    void (*dequeue)(struct run_queue *rq, struct proc_struct *proc);
    // choose the next runnable task
    struct proc_struct *(*pick_next)(struct run_queue *rq);
    // dealer of the time-tick
    void (*proc_tick)(struct run_queue *rq, struct proc_struct *proc);
    /* for SMP support in the future
     *  load_balance
     *     void (*load_balance)(struct rq* rq);
     *  get some proc from this rq, used in load_balance,
     *  return value is the num of gotten proc
     *  int (*get_proc)(struct rq* rq, struct proc* procs_moved[]);
     */
};

struct run_queue
{
    list_entry_t run_list;
    unsigned int proc_num;
    int max_time_slice;
    // For lab6 only
    skew_heap_entry_t *lab6_run_pool;
};

void sched_init(void);
void wakeup_proc(struct proc_struct *proc);
void schedule(void);
void sched_class_proc_tick(struct proc_struct *proc);
#endif /* !__KERN_SCHEDULE_SCHED_H__ */


#ifndef __KERN_SCHEDULE_SCHED_H__
#define __KERN_SCHEDULE_SCHED_H__

#include <defs.h>
#include <list.h>
#include <skew_heap.h>

// 定义进程的默认最大时间片为 5 个时钟节拍。
// 每发生一次时钟中断，进程的剩余时间片减 1。
// 时间片耗尽后，设置 need_resched 标志，请求重新调度。
#define MAX_TIME_SLICE 5

// 前向声明进程控制块和运行队列结构体，避免头文件循环依赖。
struct proc_struct;

struct run_queue;

// The introduction of scheduling classes is borrrowed from Linux, and makes the
// core scheduler quite extensible. These classes (the scheduler modules) encapsulate
// the scheduling policies.

/*
 * 问题一：调度类结构体分析
 *
 * sched_class 定义了统一的调度算法接口，包含调度类名称和五个函数指针。
 * 不同调度算法通过实现这些接口接入统一调度框架。
 *| 成员 | 主要作用 | 调用时机 | RR 对应函数 | Stride 对应函数 |
|---|---|---|---|---|
| `name` | 标识调度算法名称 | 初始化及调试输出时 | `RR_scheduler` | `stride_scheduler` |
| `init` | 初始化运行队列 | `sched_init()` 执行时 | `RR_init()` | `stride_init()` |
| `enqueue` | 将进程加入运行队列 | 进程被唤醒或重新参与调度时 | `RR_enqueue()` | `stride_enqueue()` |
| `dequeue` | 将进程移出运行队列 | 调度器选中下一进程后 | `RR_dequeue()` | `stride_dequeue()` |
| `pick_next` | 选择下一运行进程 | `schedule()` 执行时 | `RR_pick_next()` | `stride_pick_next()` |
| `proc_tick` | 更新时间片及调度标志 | 每次时钟中断到来时 | `RR_proc_tick()` | `stride_proc_tick()` |

 *如果将具体调度算法直接写入 schedule() 函数，那么每增加一种调度算法，都需要修改原有调度函数。

例如，可能出现以下实现。
if (algorithm == RR) {
    next = RR_pick_next(rq);
}
else if (algorithm == STRIDE) {
    next = stride_pick_next(rq);
}
else if (algorithm == FIFO) {
    next = FIFO_pick_next(rq);
}

随着调度算法数量的增加，通用调度函数需要维护越来越多的条件判断，同时进程入队、出队和时钟中断处理等位置也需要分别加入相应的判断逻辑。

采用函数指针后，通用调度框架只需要调用统一接口。
next = sched_class->pick_next(rq);

系统会根据当前 sched_class 指向的调度类，自动调用对应的实现函数。
 * 使用函数指针的原因：
 * 1. 实现调度机制与调度策略的分离。
 * 2. 调度框架负责何时调度，具体算法负责选择哪个进程运行。
 * 3. 避免在 schedule() 中针对不同算法编写大量条件判断。
 * 4. 切换算法时只需改变调度类的绑定关系，减少代码修改。
 * 5. 提高代码的复用性、可维护性和可扩展性。
 *
 * 这种设计体现了 C 语言通过结构体和函数指针实现多态的思想。
 */
struct sched_class
{
    // the name of sched_class

    // 调度类名称，用于标识当前使用的调度算法及输出调试信息。
    // 例如 RR_scheduler、stride_scheduler。
    const char *name;

    // Init the run queue

    // 初始化运行队列，在 sched_init() 选择调度类后调用。
    // RR_init() 初始化双向循环链表。
    // stride_init() 初始化斜堆根节点。
    // 同时初始化进程数量，并保证最大时间片合法。
    void (*init)(struct run_queue *rq);

    // put the proc into runqueue, and this function must be called with rq_lock

    // 将可运行进程加入运行队列。
    // 调用时机包括新进程创建、阻塞进程被唤醒、
    // 当前进程时间片耗尽或主动让出 CPU 后重新入队。
    //
    // RR 将进程插入链表尾部。
    // Stride 将进程插入斜堆，维护最小堆性质。
    // 入队时还需要维护 proc->rq、proc_num 和 time_slice。
    void (*enqueue)(struct run_queue *rq, struct proc_struct *proc);

    // get the proc out runqueue, and this function must be called with rq_lock

    // 将指定进程从运行队列中移除。
    // 通常在 schedule() 调用 pick_next() 选中下一进程后调用。
    //
    // RR 删除对应的链表节点，Stride 删除对应的斜堆节点。
    // 同时清空 proc->rq，并将 proc_num 减 1，
    // 保证正在运行的进程不会重复出现在等待队列中。
    void (*dequeue)(struct run_queue *rq, struct proc_struct *proc);

    // choose the next runnable task

    // 选择下一个需要获得 CPU 的可运行进程。
    // 在 schedule() 执行进程选择时调用，是调度策略的核心接口。
    //
    // RR 选择队首进程。
    // Stride 选择累计 stride 最小的进程，并按优先级更新 stride。
    // SJF 选择预计运行时间最短的进程。
    // CFS-model 选择虚拟运行时间最小的进程。
    //
    // 如果运行队列为空，则返回 NULL，由调度框架选择 idleproc。
    struct proc_struct *(*pick_next)(struct run_queue *rq);

    // dealer of the time-tick

    // 处理时钟节拍，在每次时钟中断到来时由调度框架调用。
    //
    // RR 和 Stride 每次将当前进程的剩余时间片减 1。
    // 当 time_slice == 0 时，设置 need_resched = 1，
    // 通知内核在合适的时机调用 schedule() 重新调度。
    //
    // 这里只提出重新调度请求，实际进程切换由调度框架完成。
    void (*proc_tick)(struct run_queue *rq, struct proc_struct *proc);

    /*
     * 当前实验采用单核调度，只有一个全局运行队列。
     * 下方接口为未来支持多核处理器预留，尚未实际启用。
     * load_balance 用于不同 CPU 之间的负载均衡。
     * get_proc 用于从其他 CPU 的运行队列中获取可迁移进程。
     */

    /* for SMP support in the future
     *  load_balance
     *     void (*load_balance)(struct rq* rq);
     *  get some proc from this rq, used in load_balance,
     *  return value is the num of gotten proc
     *  int (*get_proc)(struct rq* rq, struct proc* procs_moved[]);
     */
};

/*
 * 问题二：运行队列结构体分析
 *
 * Lab5 没有独立的 struct run_queue。
 * schedule() 直接遍历全局进程链表 proc_list，
 * 查找状态为 PROC_RUNNABLE 的进程，最坏时间复杂度为 O(n)。
 *
 * Lab6 保留 proc_list，并增加独立的运行队列 run_queue。
 * proc_list 用于管理系统中的进程，run_queue 用于管理等待运行的进程。
 * 阻塞进程和僵尸进程不参与运行队列中的调度。
 *
 * 同时支持链表和斜堆的原因：
 *（1）RR 调度算法适合使用双向循环链表
RR 调度算法具有以下特点。
- 新进程加入队尾。
- 每次选择队首进程执行。
- 时间片耗尽后，将仍然可运行的进程重新加入队尾。
双向循环链表可以高效完成队尾插入、指定节点删除和队首访问操作，这些操作的时间复杂度均为 \(O(1)\)。
（2）Stride 调度算法适合使用斜堆
Stride 调度算法每次需要选择累计 stride 最小的进程。

如果使用普通未排序链表，则每次都需要遍历整个运行队列，时间复杂度为 \(O(n)\)。

通过使用斜堆维护最小堆性质，可以直接通过根节点获得累计 stride 最小的进程，同时利用插入和删除操作维护队列结构。
 * 1. RR 需要队尾插入和队首选择，双向循环链表操作为 O(1)。
 * 2. Stride 需要频繁选择 stride 最小的进程。
 *    斜堆获取最小值为 O(1)，插入和删除均摊为 O(log n)。
 * 3. 两种数据结构共用统一的运行队列接口，方便切换调度算法。
 *
 * 不同调度算法选择相应的数据结构，无须将进程同时插入两者。
 */
struct run_queue
{
    // RR 调度算法使用的双向循环链表头节点。
    // run_list.next 指向队首，run_list.prev 指向队尾。
    // 通过进程控制块中的 run_link 将各个进程连接起来。
    list_entry_t run_list;

    // 当前运行队列中等待运行的进程数量。
    // 每次成功入队时加 1，出队时减 1。
    // 该数值与系统中的进程总数 nr_process 含义不同。
    unsigned int proc_num;

    // 进程每次能够获得的最大时间片。
    // 本实验默认值为 MAX_TIME_SLICE，即 5 个时钟节拍。
    // 进程首次入队或时间片耗尽后，重新获得完整时间片。
    int max_time_slice;

    // For lab6 only

    // Stride 调度算法使用的斜堆根节点指针。
    // 根节点对应当前累计 stride 最小的进程。
    // 当该指针为 NULL 时，表示斜堆为空。
    //
    // rq->lab6_run_pool 表示整个斜堆的根节点指针。
    // proc->lab6_run_pool 表示某个进程对应的斜堆节点。
    skew_heap_entry_t *lab6_run_pool;
};


/*
 * 问题三、四：sched_init() 的实现变化及调度类初始化流程
 *
 * Lab5 没有独立的 sched_init()，直接使用全局进程链表进行调度。
 * Lab6 新增 sched_init()，负责初始化运行队列并绑定具体调度算法。
 *
 * 内核启动及调度器初始化流程：
 *
 * QEMU 启动
 *     ↓
 * OpenSBI 完成底层硬件初始化
 *     ↓
 * entry.S 设置内核栈
 *     ↓
 * kern_init() 初始化内核
 *     ↓
 * pmm_init() 初始化物理内存管理
 *     ↓
 * pic_init()、idt_init() 初始化中断机制
 *     ↓
 * vmm_init() 初始化虚拟内存管理
 *     ↓
 * sched_init() 初始化调度器
 *     ↓
 * 初始化定时器链表，选择调度类
 *     ↓
 * 设置全局运行队列 rq 和最大时间片
 *     ↓
 * sched_class->init(rq) 初始化具体运行队列
 *     ↓
 * proc_init() 创建 idleproc 和 initproc
 *     ↓
 * clock_init()、intr_enable() 开启时钟及中断
 *     ↓
 * cpu_idle() 进入调度循环
 *
 * default_sched_class 与调度框架的关联：
 *
 * default_sched.c 中定义 default_sched_class，
 * 保存 RR_init、RR_enqueue、RR_dequeue、
 * RR_pick_next 和 RR_proc_tick 五个函数指针。
 *
 * 选择 RR 时执行 sched_class = &default_sched_class。
 * 随后 sched_class->init(rq) 实际调用 RR_init(rq)。
 * 其他调度操作也通过对应的函数指针完成。
 *
 * sched_init() 必须在 proc_init() 之前完成，
 * 因为创建 initproc 时需要通过 wakeup_proc() 将其加入运行队列。
 */
void sched_init(void);


/*
 * 问题三：wakeup_proc() 在 Lab5 和 Lab6 中的实现变化
 *
 * Lab5：
 * 1. 将进程状态修改为 PROC_RUNNABLE。
 * 2. 将 wait_state 清零。
 * 3. schedule() 遍历 proc_list 时即可找到该进程。
 *
 * Lab6：
 * 1. 保留原有的进程状态修改和等待状态清除操作。
 * 2. 对刚被唤醒的非当前普通进程调用 sched_class_enqueue(proc)。
 * 3. 通过当前调度类的 enqueue 接口将进程加入运行队列。
 *
 * 如果只修改进程状态而没有执行入队操作，
 * 即使进程处于 PROC_RUNNABLE 状态，调度器也可能无法选择它。
 *
 * 通过统一入队接口，wakeup_proc() 无须了解链表或斜堆的具体操作，
 * 从而实现进程唤醒机制与具体调度算法之间的解耦。
 */
void wakeup_proc(struct proc_struct *proc);


/*
 * 问题三：schedule() 在 Lab5 和 Lab6 中的实现变化
 *
 * Lab5 直接遍历全局进程链表 proc_list，
 * 从当前进程之后寻找下一个 PROC_RUNNABLE 进程。
 *
 * Lab6 通过统一调度类接口完成进程选择，
 * 将具体的进程选择策略交给 RR、Stride 等调度算法。
 *
 * schedule() 的主要执行步骤：
 *
 * 1. local_intr_save() 保存并关闭本地中断，保护调度过程。
 * 2. 将 current->need_resched 清零，表示开始处理调度请求。
 * 3. 如果当前普通进程仍可运行，调用 enqueue() 重新入队。
 * 4. 调用 pick_next() 选择下一个运行进程。
 * 5. 如果选择成功，调用 dequeue() 将该进程移出运行队列。
 * 6. 如果队列为空，则选择空闲进程 idleproc。
 * 7. 更新被选中进程的 runs，记录被调度次数。
 * 8. 如果 next != current，则调用 proc_run(next) 切换进程。
 * 9. 恢复之前的中断状态。
 *
 * proc_run() 更新 current，通过 switch_pgdir() 切换页表，
 * 再通过 switch_to() 保存和恢复进程的内核上下文。
 *
 * schedule() 只控制调度流程，具体选择哪个进程由 pick_next() 决定。
 * 因此切换调度算法时可以复用原来的 schedule()。
 *
 *
 * 问题五：完整的进程调度流程图
 *
 * 当前用户进程运行
 *     ↓
 * 发生时钟中断
 *     ↓
 * trap() → trap_dispatch() → interrupt_handler()
 *     ↓
 * clock_set_next_event() 设置下一次时钟事件
 *     ↓
 * ++ticks 更新系统时钟计数
 *     ↓
 * sched_class_proc_tick(current)
 *     ↓
 * 调用当前调度类的 proc_tick()
 *     ↓
 * RR_proc_tick() 或 stride_proc_tick()
 *     ↓
 * 当前进程剩余时间片减 1
 *     ↓
 * 时间片是否耗尽？
 *     ├─ 否 → 无其他调度请求时继续运行
 *     └─ 是 → need_resched = 1
 *                 ↓
 *         trap() 返回用户态前检查调度标志
 *                 ↓
 *             schedule()
 *                 ↓
 *         清除 need_resched
 *                 ↓
 *         当前普通进程是否仍可运行？
 *             ├─ 是 → enqueue() 重新入队
 *             └─ 否 → 跳过入队
 *                 ↓
 *         pick_next() 选择下一进程
 *                 ↓
 *         是否存在可运行进程？
 *             ├─ 是 → dequeue() 将选中进程出队
 *             └─ 否 → 选择 idleproc
 *                 ↓
 *         next 是否等于 current？
 *             ├─ 是 → 当前进程继续运行
 *             └─ 否 → proc_run(next)
 *                         ↓
 *                   switch_pgdir() 切换页表
 *                         ↓
 *                   switch_to() 切换上下文
 *                         ↓
 *                   下一进程继续执行
 *
 * 除时钟中断触发的调度外，进程还可以主动让出 CPU。
 * do_wait() 阻塞时设置 PROC_SLEEPING 并调用 schedule()。
 * do_exit() 退出时设置 PROC_ZOMBIE 并调用 schedule()。
 * do_yield() 设置 need_resched = 1，请求重新调度。
 */
void schedule(void);


/*
 * 问题五：sched_class_proc_tick() 和 need_resched 的作用
 *
 * sched_class_proc_tick() 是时钟中断与调度算法之间的统一接口。
 *
 * 普通进程调用 sched_class->proc_tick(rq, proc)，
 * 由具体调度算法负责更新时间片和调度标志。
 *
 * idleproc 收到时钟节拍时直接请求重新调度，
 * 使 CPU 能够及时检查是否存在其他可运行进程。
 *
 * need_resched 的含义：
 * 0 表示当前没有待处理的重新调度请求。
 * 1 表示当前进程需要重新参与调度。
 *
 * 时间片耗尽或进程主动让出 CPU 时，将该标志设置为 1。
 * schedule() 开始处理调度请求时，将该标志清零。
 *
 * 使用该标志可以将调度请求与实际进程切换分开，
 * 避免在内核关键操作尚未完成时直接切换进程。
 *
 * trap() 中满足 !in_kernel 且 current->need_resched 为真时，
 * 会在返回用户态之前调用 schedule()。
 *
 * 设置 need_resched 并不一定发生进程切换，
 * 如果调度器再次选中当前进程，则可以继续执行原进程。
 */
void sched_class_proc_tick(struct proc_struct *proc);


/*
 * 问题六：调度算法切换机制
 *
 * 以增加 Stride 调度算法为例，需要完成以下工作：
 *
 * 1. 在 default_sched_stride.c 中实现：
 *    proc_stride_comp_f()  比较进程的累计 stride
 *    stride_init()         初始化斜堆
 *    stride_enqueue()      将进程插入斜堆
 *    stride_dequeue()      从斜堆中删除进程
 *    stride_pick_next()    选择 stride 最小的进程并更新 stride
 *    stride_proc_tick()    更新时间片和调度标志
 *
 * 2. 定义 struct sched_class stride_sched_class，
 *    将五个调度接口绑定到对应的实现函数。
 *
 * 3. 在 default_sched.h 中声明新的调度类：
 *    extern struct sched_class stride_sched_class;
 *
 * 4. 在 sched_init() 中选择相应的调度类：
 *    RR 调度：sched_class = &default_sched_class;
 *    Stride 调度：sched_class = &stride_sched_class;
 *
 * 5. 在 proc.h 和 proc.c 中定义并初始化新算法需要的字段。
 *    Lab6 已经预留 lab6_stride、lab6_priority 和斜堆节点。
 *
 * 6. 在 Makefile 中加入相应的编译配置。
 *    本小组通过 POLICY 参数选择具体调度算法：
 *    make qemu POLICY=rr        运行 RR 调度算法
 *    make qemu POLICY=stride    运行 Stride 调度算法
 *
 * 框架便于切换调度算法的原因：
 *
 * 所有算法都遵循 sched_class 提供的五个统一接口，
 * 并且共享进程控制块、运行队列和上下文切换机制。
 * 调度框架通过函数指针调用具体算法，
 * 因此无需重写 schedule()、wakeup_proc() 和中断处理流程。
 *
 * 当前工程采用编译时选择、内核初始化时绑定的方式。
 * 如果需要运行期间动态切换，还需要迁移已有的运行队列节点。
 */
 
*简要证明或说明（不必特别严谨，但应当能够“说服你自己”），为什么 Stride 算法中，经过足够多的时间片之后，每个进程分配到的时间片数目和优先级成正比。
 *Stride 调度算法每次都会选择累计 stride 值最小的进程运行，而进程每次运行后增加的步长与其优先级成反比。
假设进程 A 和 B 的优先级分别为 1 和 2，A 每运行一次，stride 增加 10，B 每运行一次，stride 只增加 5。
因此，B 需要运行两次，其累计值才能与 A 运行一次的累计值相同。
由于调度器始终优先选择 stride 较小的进程，经过足够多的时间片后，各进程的累计 stride 会保持接近。
因此，在各进程持续可运行的情况下，优先级越高的进程获得的时间片越多，最终各进程获得的时间片数目近似与其优先级成正比。
#endif /* !__KERN_SCHEDULE_SCHED_H__ */
