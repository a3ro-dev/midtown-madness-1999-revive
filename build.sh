#!/bin/bash
set -eu
root=$(cd "$(dirname "$0")" && pwd)
python_runner=${PYTHON:-python3}
if [[ ${1:-} == --build-only || ${1:-} == --package ]]; then
    if [[ $1 == --build-only ]]; then shift; fi
    exec "$python_runner" "$root/packaging/build.py" "$@"
fi
game=${1:-"$HOME/Games/MidtownMadness/remix"}
"$python_runner" "$root/packaging/build.py"
exec "$python_runner" "$root/packaging/install.py" "$game"
