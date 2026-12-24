#include <defs.h>
#include <mmu.h>
#include <memlayout.h>
#include <clock.h>
#include <trap.h>
#include <riscv.h>
#include <stdio.h>
#include <assert.h>
#include <console.h>
#include <vmm.h>
#include <kdebug.h>
#include <unistd.h>
#include <syscall.h>
#include <error.h>
#include <sched.h>
#include <sync.h>
#include <sbi.h>
#include <proc.h>
#include <pmm.h>

#define TICK_NUM 100

static void print_ticks()
{
    cprintf("%d ticks\n", TICK_NUM);
#ifdef DEBUG_GRADE
    cprintf("End of Test.\n");
    panic("EOT: kernel seems ok.");
#endif
}

/* idt_init - initialize IDT to each of the entry points in kern/trap/vectors.S */
void idt_init(void)
{
    extern void __alltraps(void);
    /* Set sscratch register to 0, indicating to exception vector that we are
     * presently executing in the kernel */
    write_csr(sscratch, 0);
    /* Set the exception vector address */
    write_csr(stvec, &__alltraps);
    /* Allow kernel to access user memory */
    set_csr(sstatus, SSTATUS_SUM);
}

/* trap_in_kernel - test if trap happened in kernel */
bool trap_in_kernel(struct trapframe *tf)
{
    return (tf->status & SSTATUS_SPP) != 0;
}

void print_trapframe(struct trapframe *tf)
{
    cprintf("trapframe at %p\n", tf);
    // cprintf("trapframe at 0x%x\n", tf);
    print_regs(&tf->gpr);
    cprintf("  status   0x%08x\n", tf->status);
    cprintf("  epc      0x%08x\n", tf->epc);
    cprintf("  tval 0x%08x\n", tf->tval);
    cprintf("  cause    0x%08x\n", tf->cause);
}

void print_regs(struct pushregs *gpr)
{
    cprintf("  zero     0x%08x\n", gpr->zero);
    cprintf("  ra       0x%08x\n", gpr->ra);
    cprintf("  sp       0x%08x\n", gpr->sp);
    cprintf("  gp       0x%08x\n", gpr->gp);
    cprintf("  tp       0x%08x\n", gpr->tp);
    cprintf("  t0       0x%08x\n", gpr->t0);
    cprintf("  t1       0x%08x\n", gpr->t1);
    cprintf("  t2       0x%08x\n", gpr->t2);
    cprintf("  s0       0x%08x\n", gpr->s0);
    cprintf("  s1       0x%08x\n", gpr->s1);
    cprintf("  a0       0x%08x\n", gpr->a0);
    cprintf("  a1       0x%08x\n", gpr->a1);
    cprintf("  a2       0x%08x\n", gpr->a2);
    cprintf("  a3       0x%08x\n", gpr->a3);
    cprintf("  a4       0x%08x\n", gpr->a4);
    cprintf("  a5       0x%08x\n", gpr->a5);
    cprintf("  a6       0x%08x\n", gpr->a6);
    cprintf("  a7       0x%08x\n", gpr->a7);
    cprintf("  s2       0x%08x\n", gpr->s2);
    cprintf("  s3       0x%08x\n", gpr->s3);
    cprintf("  s4       0x%08x\n", gpr->s4);
    cprintf("  s5       0x%08x\n", gpr->s5);
    cprintf("  s6       0x%08x\n", gpr->s6);
    cprintf("  s7       0x%08x\n", gpr->s7);
    cprintf("  s8       0x%08x\n", gpr->s8);
    cprintf("  s9       0x%08x\n", gpr->s9);
    cprintf("  s10      0x%08x\n", gpr->s10);
    cprintf("  s11      0x%08x\n", gpr->s11);
    cprintf("  t3       0x%08x\n", gpr->t3);
    cprintf("  t4       0x%08x\n", gpr->t4);
    cprintf("  t5       0x%08x\n", gpr->t5);
    cprintf("  t6       0x%08x\n", gpr->t6);
}

extern struct mm_struct *check_mm_struct;

//lab3 2412396

//lab6 function1-2 2412396 update interrupt_handler

/**
 * interrupt_handler - 处理中断事件
 *
 * 参数：
 * tf 为保存当前 CPU 执行现场的中断帧指针。
 *
 * 主要功能：
 * 1. 获取产生中断的具体原因。
 * 2. 重新设置下一次时钟中断事件。
 * 3. 更新系统时钟计数。
 * 4. 将时钟节拍传递给当前调度类。
 */
void interrupt_handler(struct trapframe *tf)
{
    // tf->cause 保存发生 trap 时的 scause 信息。
    // 在 RISC-V 架构中，scause 的最高位用于区分中断和异常：
    // 最高位为 1 表示中断，最高位为 0 表示异常。
    // 其余位表示具体的中断或异常原因编号。
    //
    // ~(uintptr_t)0 生成所有二进制位均为 1 的无符号整数。
    // 右移一位后得到最高位为 0、其余位为 1 的掩码。
    // 将该掩码与 tf->cause 按位与，
    // 即可清除最高位的中断标志，提取具体的中断编号。
    uintptr_t cause = tf->cause & (~(uintptr_t)0 >> 1);

    // 判断当前中断是否为 S 态时钟中断。
    // 时钟中断是实现时间片轮转和抢占式调度的重要基础。
    if (cause == IRQ_S_TIMER) {

        // 重新设置下一次时钟中断发生的时间。
        // 保证时钟中断能够周期性地触发，
        // 使操作系统能够定期获得 CPU 的控制权。
        clock_set_next_event();

        // 系统时钟节拍计数器加 1。
        // ticks 用于记录系统已经经历的时钟节拍数量。
        // 每发生一次时钟中断，就更新一次该计数器。
        ++ticks;

        // ========== Lab6 新增调度逻辑 ==========

        // 判断当前是否存在有效的运行进程。
        // 在内核启动或进程管理尚未完成初始化时，
        // current 可能为 NULL，因此需要进行合法性检查。
        //
        // 如果当前进程有效，则调用统一调度框架提供的
        // sched_class_proc_tick() 接口，将本次时钟节拍
        // 传递给当前正在使用的调度器。
        //
        // 使用 RR 调度算法时，普通进程对应 RR_proc_tick()。
        // 使用 Stride 调度算法时，对应 stride_proc_tick()。
        //
        // 调度类负责减少当前进程的剩余时间片。
        // 当时间片耗尽时，将 need_resched 设置为 1，
        // 表示当前进程需要重新参与调度。
        //
        // 后续内核会在合适的返回路径中检查该标志，
        // 并根据需要调用 schedule() 重新选择运行进程。
        if (current != NULL)
            sched_class_proc_tick(current);

        // 当前时钟中断已经处理完成，直接返回，
        // 避免继续执行下面未处理中断的提示语句。
        return;
    }

    // 如果当前中断没有被上述逻辑处理，
    // 则输出对应的中断编号，便于定位和调试问题。
    cprintf("Unhandled interrupt %lu\\n", cause);
}
//lab5 function1 2412396 update exception_handler
void exception_handler(struct trapframe *tf)
{
    if (tf->cause == CAUSE_USER_ECALL) {
        tf->epc += 4;
        syscall();
        return;
    }
    if (!trap_in_kernel(tf) && current != NULL && current->mm != NULL) {
        if (tf->cause == CAUSE_STORE_PAGE_FAULT &&
            USER_ACCESS(tf->tval, tf->tval + 1) &&
            cow_resolve_page(current->mm->pgdir, tf->tval) == 0)
            return; // retry the faulting store
        cprintf("user exception: pid=%d cause=%lu epc=%p addr=%p\n",
                current->pid, tf->cause, (void *)tf->epc, (void *)tf->tval);
        do_exit(-E_KILLED);
    }
    print_trapframe(tf);
    panic("unhandled supervisor exception");
}


static inline void trap_dispatch(struct trapframe *tf)
{
    if ((intptr_t)tf->cause < 0)
    {
        // interrupts
        interrupt_handler(tf);
    }
    else
    {
        // exceptions
        exception_handler(tf);
    }
}

/* *
 * trap - handles or dispatches an exception/interrupt. if and when trap() returns,
 * the code in kern/trap/trapentry.S restores the old CPU state saved in the
 * trapframe and then uses the iret instruction to return from the exception.
 * */
void trap(struct trapframe *tf)
{
    // dispatch based on what type of trap occurred
    //    cputs("some trap");
    if (current == NULL)
    {
        trap_dispatch(tf);
    }
    else
    {
        struct trapframe *otf = current->tf;
        current->tf = tf;

        bool in_kernel = trap_in_kernel(tf);

        trap_dispatch(tf);

        current->tf = otf;
        if (!in_kernel)
        {
            if (current->flags & PF_EXITING)
            {
                do_exit(-E_KILLED);
            }
            if (current->need_resched)
            {
                schedule();
            }
        }
    }
}
