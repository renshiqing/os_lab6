#include <list.h>
#include <sync.h>
#include <proc.h>
#include <sched.h>
#include <stdio.h>
#include <assert.h>
#include <default_sched.h>

// the list of timer
static list_entry_t timer_list;

static struct sched_class *sched_class;

static struct run_queue *rq;

static inline void
sched_class_enqueue(struct proc_struct *proc)
{
    if (proc != idleproc)
    {
        sched_class->enqueue(rq, proc);
    }
}

static inline void
sched_class_dequeue(struct proc_struct *proc)
{
    sched_class->dequeue(rq, proc);
}

static inline struct proc_struct *
sched_class_pick_next(void)
{
    return sched_class->pick_next(rq);
}

void sched_class_proc_tick(struct proc_struct *proc)
{
    if (proc != idleproc)
    {
        sched_class->proc_tick(rq, proc);
    }
    else
    {
        proc->need_resched = 1;
    }
}

static struct run_queue __rq;

void sched_init(void)
{
    list_init(&timer_list);

    sched_class = &LAB6_POLICY;

    rq = &__rq;
    rq->max_time_slice = MAX_TIME_SLICE;
    sched_class->init(rq);

    cprintf("sched class: %s\n", sched_class->name);
}

void wakeup_proc(struct proc_struct *proc)
{
    assert(proc->state != PROC_ZOMBIE);
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        if (proc->state != PROC_RUNNABLE)
        {
            proc->state = PROC_RUNNABLE;
            proc->wait_state = 0;
            if (proc != current)
            {
                sched_class_enqueue(proc);
            }
        }
        else
        {
            warn("wakeup runnable process.\n");
        }
    }
    local_intr_restore(intr_flag);
}


//lab4 2412396
void schedule(void)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    current->need_resched = 0;
    if (current->state == PROC_RUNNABLE)
        sched_class_enqueue(current);
    struct proc_struct *next = sched_class_pick_next();
    if (next != NULL)
        sched_class_dequeue(next);
    else
        next = idleproc;
    ++next->runs;
    if (next != current)
        proc_run(next);
    local_intr_restore(intr_flag);
}



#include <list.h>          // 提供双向循环链表相关操作
#include <sync.h>          // 提供中断保存与恢复等同步机制
#include <proc.h>          // 提供进程控制块及进程管理相关接口
#include <sched.h>         // 提供调度类和运行队列的结构体定义
#include <stdio.h>         // 提供内核输出函数 cprintf()
#include <assert.h>        // 提供断言，用于检查程序运行状态
#include <default_sched.h> // 提供具体调度算法的相关声明

// the list of timer
// 定时器链表，用于组织和管理系统中的定时器。
static list_entry_t timer_list;

// 当前调度类指针，用于指定系统正在使用的调度算法。
// 通过该指针可以调用 RR、Stride 等不同算法提供的统一接口。
// 实现调度机制与具体调度策略之间的解耦。
static struct sched_class *sched_class;

// 当前运行队列指针。
// 本实验采用单核处理器，因此只需要一个全局运行队列。
// RR 使用其中的双向循环链表，Stride 使用其中的斜堆。
static struct run_queue *rq;


/*
 * sched_class_enqueue - 将指定进程加入运行队列
 *
 * 该函数是对具体调度类 enqueue 接口的统一封装。
 * 在进程创建、阻塞进程被唤醒或者当前进程重新参与调度时调用。
 *
 * RR 调度算法调用 RR_enqueue()，将进程加入链表尾部。
 * Stride 调度算法调用 stride_enqueue()，将进程插入斜堆。
 */
static inline void
sched_class_enqueue(struct proc_struct *proc)
{
    // 判断当前需要入队的进程是否为空闲进程。
    // idleproc 仅在没有其他可运行进程时执行，
    // 因此不应该加入普通运行队列与其他进程竞争 CPU。
    if (proc != idleproc)
    {
        // 通过函数指针调用当前调度算法的入队函数。
        // 具体使用链表还是斜堆，由当前调度类决定。
        // 同时维护进程所属队列、进程数量和剩余时间片。
        sched_class->enqueue(rq, proc);
    }
}


/*
 * sched_class_dequeue - 将指定进程从运行队列中移除
 *
 * 通常在 schedule() 选择出下一个运行进程之后调用。
 * 保证正在执行的进程不会同时保留在等待运行的队列中。
 */
static inline void
sched_class_dequeue(struct proc_struct *proc)
{
    // 调用当前调度类对应的出队函数。
    // RR 调用 RR_dequeue()，删除双向循环链表节点。
    // Stride 调用 stride_dequeue()，删除斜堆节点。
    // 同时清空 proc->rq，并将运行队列中的进程数量减 1。
    sched_class->dequeue(rq, proc);
}


/*
 * sched_class_pick_next - 选择下一个需要运行的进程
 *
 * 该函数封装了不同调度算法的进程选择策略，
 * 是体现不同调度算法之间差异的核心接口。
 */
static inline struct proc_struct *
sched_class_pick_next(void)
{
    // 调用当前调度类的 pick_next() 函数。
    //
    // RR：选择运行队列中的队首进程。
    // Stride：选择累计 stride 最小的进程，并更新其 stride。
    // SJF：选择预计运行时间最短的进程。
    // CFS-model：选择虚拟运行时间最小的进程。
    //
    // 如果运行队列为空，则返回 NULL，
    // 由上层 schedule() 选择空闲进程 idleproc。
    return sched_class->pick_next(rq);
}


/*
 * sched_class_proc_tick - 处理当前进程的时钟节拍
 *
 * 该函数是时钟中断处理模块与调度器框架之间的连接接口。
 * 每次发生时钟中断时，interrupt_handler() 在 current 有效时
 * 调用 sched_class_proc_tick(current)。
 *
 * 调用流程：
 * 时钟中断
 * → interrupt_handler()
 * → sched_class_proc_tick(current)
 * → sched_class->proc_tick()
 * → 更新时间片和 need_resched 标志。
 */
void sched_class_proc_tick(struct proc_struct *proc)
{
    // 判断当前运行的进程是否为普通进程。
    if (proc != idleproc)
    {
        // 调用具体调度算法的时钟节拍处理函数。
        //
        // RR 调用 RR_proc_tick()。
        // Stride 调用 stride_proc_tick()。
        //
        // 两种算法均在每次时钟中断时减少剩余时间片，
        // 当 time_slice == 0 时，设置 need_resched = 1，
        // 请求内核在合适的时机重新进行调度。
        sched_class->proc_tick(rq, proc);
    }
    else
    {
        // 如果当前运行的是空闲进程，
        // 则直接设置重新调度标志。
        //
        // idleproc 不需要按照普通进程的时间片进行调度，
        // 应当及时检查是否出现其他可运行进程，
        // 使新就绪的进程能够尽快获得 CPU。
        proc->need_resched = 1;
    }
}


// 定义实际存储运行队列数据的全局结构体对象。
// __rq 是运行队列实体，rq 是指向该实体的指针。
// 使用 static 将其作用域限制在当前源文件中。
static struct run_queue __rq;


/*
 * sched_init - 初始化调度器
 *
 * Lab5 没有独立的 sched_init()，直接遍历 proc_list 进行调度。
 * Lab6 新增统一调度器框架，需要初始化运行队列并绑定调度算法。
 *
 * 完整初始化流程：
 * OpenSBI 完成底层初始化
 * → entry.S 设置内核栈
 * → kern_init() 初始化内核
 * → pmm_init() 初始化物理内存
 * → pic_init()、idt_init() 初始化中断机制
 * → vmm_init() 初始化虚拟内存
 * → sched_init() 初始化调度器
 * → proc_init() 创建 idleproc 和 initproc
 * → clock_init()、intr_enable() 开启时钟和中断
 * → cpu_idle() 进入空闲进程循环。
 *
 * sched_init() 必须在 proc_init() 之前执行，
 * 因为创建 initproc 时需要调用 wakeup_proc() 将进程加入运行队列。
 */
void sched_init(void)
{
    // 初始化定时器双向循环链表，
    // 使链表头节点的前驱和后继指针均指向自身。
    list_init(&timer_list);

    // 将当前调度类指针绑定到编译时选择的调度算法。
    //
    // LAB6_POLICY 是用于选择调度策略的宏。
    // 本实验通过 Makefile 中的 POLICY 参数选择具体算法。
    //
    // POLICY=rr 时，对应 default_sched_class。
    // POLICY=stride 时，对应 stride_sched_class。
    //
    // 当选择 RR 调度算法时，该语句等价于：
    // sched_class = &default_sched_class;
    //
    // 当选择 Stride 调度算法时，该语句等价于：
    // sched_class = &stride_sched_class;
    //
    // 通过改变调度类的绑定关系即可切换调度算法，
    // 无须重新编写 schedule() 和 wakeup_proc()。
    sched_class = &LAB6_POLICY;

    // 将运行队列指针指向全局运行队列实体 __rq。
    rq = &__rq;

    // 设置进程的最大时间片。
    // MAX_TIME_SLICE 在 sched.h 中定义，默认值为 5，
    // 表示每个普通进程每轮最多可以连续使用 5 个时钟节拍。
    rq->max_time_slice = MAX_TIME_SLICE;

    // 调用当前调度类的初始化函数。
    //
    // 如果选择 RR，则实际调用 RR_init(rq)，
    // 完成双向循环链表和进程数量的初始化。
    //
    // 如果选择 Stride，则实际调用 stride_init(rq)，
    // 完成斜堆根节点和进程数量的初始化。
    //
    // 通过函数指针实现统一调用，隐藏具体算法的初始化细节。
    sched_class->init(rq);

    // 输出当前调度算法名称，便于检查调度器是否切换成功。
    // 例如 RR_scheduler 或 stride_scheduler。
    cprintf("sched class: %s\n", sched_class->name);
}


/*
 * wakeup_proc - 唤醒指定进程，使其重新获得参与调度的资格
 *
 * 主要调用场景：
 * 1. do_fork() 完成新进程创建后，唤醒子进程。
 * 2. 子进程退出时，唤醒正在等待它的父进程。
 * 3. 阻塞进程等待的事件发生后，重新进入可运行状态。
 *
 * Lab5 与 Lab6 的区别：
 *
 * Lab5 只需要将进程状态设置为 PROC_RUNNABLE，
 * 并清除 wait_state，因为 schedule() 会遍历全局进程链表。
 *
 * Lab6 使用独立运行队列，因此还需要调用
 * sched_class_enqueue() 将符合条件的进程加入运行队列。
 *
 * 如果遗漏入队操作，即使进程状态已经是 PROC_RUNNABLE，
 * 调度器也可能无法找到该进程，导致进程一直得不到 CPU。
 */
void wakeup_proc(struct proc_struct *proc)
{
    // 检查目标进程的状态，确保其不是僵尸进程。
    // PROC_ZOMBIE 表示进程已经退出，等待父进程回收资源，
    // 因此不允许再次被唤醒或参与调度。
    assert(proc->state != PROC_ZOMBIE);

    // 保存当前 CPU 的中断使能状态。
    bool intr_flag;

    // 保存原中断状态并关闭本地中断。
    // 防止修改进程状态和运行队列时被其他中断打断，
    // 保证单核环境下相关操作的原子性。
    local_intr_save(intr_flag);

    {
        // 判断目标进程是否已经处于可运行状态。
        // 防止对同一个可运行进程进行重复唤醒和重复入队。
        if (proc->state != PROC_RUNNABLE)
        {
            // 将进程状态设置为可运行状态，
            // 表示该进程已经具备获得 CPU 的条件。
            proc->state = PROC_RUNNABLE;

            // 清除进程之前的等待原因。
            // 例如父进程等待子进程退出时的 WT_CHILD。
            proc->wait_state = 0;

            // 判断被唤醒的进程是否为当前正在执行的进程。
            // 当前进程已经占用 CPU，不需要在这里重复入队。
            if (proc != current)
            {
                // Lab6 新增的关键操作。
                // 将被唤醒的进程加入当前调度器的运行队列。
                //
                // RR 将进程加入链表尾部。
                // Stride 将进程插入斜堆。
                //
                // wakeup_proc() 只负责唤醒进程，
                // 具体的入队方式交给调度类决定。
                sched_class_enqueue(proc);
            }
        }
        else
        {
            // 如果目标进程已经处于可运行状态，
            // 则输出警告信息，避免重复唤醒和重复入队。
            warn("wakeup runnable process.\n");
        }
    }

    // 恢复进入临界区之前的中断状态，
    // 完成本次进程唤醒操作。
    local_intr_restore(intr_flag);
}


//lab4 2412396

/*
 * schedule - 执行进程调度
 *
 * 该函数是整个调度器框架的核心，负责组织一次完整的进程调度。
 *
 * Lab5 中的 schedule() 直接遍历全局进程链表 proc_list，
 * 查找下一个状态为 PROC_RUNNABLE 的进程。
 *
 * Lab6 中的 schedule() 通过统一调度接口完成进程入队、
 * 下一进程选择和进程出队，具体调度策略由 sched_class 决定。
 *
 * 主要调用场景：
 * 1. 当前进程时间片耗尽，需要进行抢占式调度。
 * 2. do_yield() 主动请求让出 CPU。
 * 3. do_wait() 等待子进程退出，当前进程进入阻塞状态。
 * 4. do_exit() 当前进程退出，主动放弃 CPU。
 * 5. cpu_idle() 检测到重新调度请求。
 */
void schedule(void)
{
    // 保存当前 CPU 的中断状态。
    bool intr_flag;

    // 关闭本地中断，保护运行队列和进程状态等共享数据。
    // 防止调度过程中再次进入中断处理程序，造成状态不一致。
    local_intr_save(intr_flag);

    // 清除当前进程的重新调度标志。
    // 表示之前提出的调度请求已经开始处理，
    // 避免同一个请求被重复执行。
    current->need_resched = 0;

    // 判断当前进程是否仍然具有运行资格。
    //
    // PROC_RUNNABLE：进程仍然能够运行，需要重新参与调度。
    // PROC_SLEEPING：进程处于阻塞状态，暂时不能重新入队。
    // PROC_ZOMBIE：进程已经退出，不能再次参与调度。
    //
    // uCore 中正在运行的普通进程通常也处于 PROC_RUNNABLE 状态，
    // 可以通过 current 指针判断其是否正在占用 CPU。
    if (current->state == PROC_RUNNABLE)

        // 将当前仍然可运行的进程重新加入运行队列。
        //
        // RR 将当前进程重新放到队尾，等待下一轮执行。
        // Stride 根据已经更新的累计 stride 将进程重新插入斜堆。
        // 如果当前进程是 idleproc，入队封装函数会自动跳过。
        sched_class_enqueue(current);

    // 通过统一调度接口选择下一个运行进程。
    //
    // RR 选择队首进程。
    // Stride 选择累计 stride 最小的进程，
    // 并根据 BIG_STRIDE / priority 更新其累计 stride。
    //
    // 如果运行队列为空，则返回 NULL。
    struct proc_struct *next = sched_class_pick_next();

    // 判断是否成功选择了下一个可运行进程。
    if (next != NULL)

        // 将已经选中的进程从运行队列中移除。
        // 被选中的进程即将获得 CPU，
        // 不应继续保留在等待运行的队列中。
        //
        // 同时更新运行队列中的进程数量和进程所属队列指针。
        sched_class_dequeue(next);

    else

        // 如果当前没有普通进程可以运行，
        // 则选择空闲进程 idleproc 占用 CPU，
        // 等待新的可运行进程出现。
        next = idleproc;

    // 将被选中进程的调度次数加 1。
    // runs 用于记录该进程被调度器选中的次数，
    // 即使再次选中当前进程，该计数也会增加。
    ++next->runs;

    // 判断下一个运行进程是否与当前进程不同。
    // 如果仍然选中当前进程，则无须执行上下文切换，
    // 可以减少不必要的寄存器保存和恢复开销。
    if (next != current)

        // 调用 proc_run() 完成真正的进程切换。
        //
        // 主要执行以下操作：
        // 1. 保存原进程指针 prev。
        // 2. 更新全局当前进程指针 current。
        // 3. 调用 switch_pgdir() 切换到新进程的页表。
        // 4. 调用 switch_to() 保存原进程的内核上下文。
        // 5. 恢复新进程的内核上下文，继续执行新进程。
        //
        // 如果原进程之后再次被调度，
        // 则会从之前保存的执行位置继续运行。
        proc_run(next);

    // 恢复本次进入调度函数之前保存的中断状态。
    // 如果发生了进程切换，原进程重新获得 CPU 后
    // 才会继续执行到这里。
    local_intr_restore(intr_flag);
}
