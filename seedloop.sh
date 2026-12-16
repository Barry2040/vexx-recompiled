#!/usr/bin/env bash
# Run, add call targets the run discovered to config/seeds.json, rebuild; until none are new.
# ./seedloop.sh ROUNDS SECONDS [VAR=VALUE ...]
set -uo pipefail
cd "$(dirname "$0")"; R="$(cygpath -m "$PWD")"; rounds=$1; secs=$2; shift 2
for i in $(seq "$rounds"); do
  WD=$secs bash run.sh seed $((secs + 10)) "$@"
  before=$(sha1sum < config/seeds.json)
  (cd xboxrecomp && PYTHONUTF8=1 PYTHONPATH="$R/toolchain/py" "$R/toolchain/llvm-mingw/python/bin/python.exe" -m tools.seed_from_log "$R/logs/run-seed.err" "$R/game/default.xbe" \
     --functions tools/disasm/output/functions.json --seeds "$R/config/seeds.json") | tail -12
  [ "$before" = "$(sha1sum < config/seeds.json)" ] && { echo "no new targets"; break; }
  bash regen.sh > /dev/null && bash build.sh || { echo "build failed"; tail -5 logs/build.log; break; }
done
