#!/usr/bin/env bash
set -eo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
tar -C "$root" --exclude=bin --exclude=obj --exclude=report --exclude=.git -cf - . | tar -xf - -C "$scratch"
cd "$scratch"
cp tools/scheduler_cases.c kern/schedule/
sed -i '/^    sched_init();/i\    extern void scheduler_cases(void);\n    scheduler_cases();' kern/init/init.c
make -j4 >build.log 2>&1 || { tail -25 build.log; exit 1; }
timeout 30 make qemu | tee run.log
grep -q 'PASS scheduler cases' run.log
grep -q 'init check memory pass' run.log
