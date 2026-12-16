#!/usr/bin/env bash
# ./run.sh NAME SECONDS [VAR=VALUE ...]  -- logs to logs/run-NAME.{out,err}
cd "$(dirname "$0")"; n=$1; s=$2; shift 2
env RECOMP_WATCHDOG_SECS=${WD:-10} "$@" timeout -k 3 "$s" build/vexx.exe > "logs/run-$n.out" 2> "logs/run-$n.err"
echo "run $n rc $?"
