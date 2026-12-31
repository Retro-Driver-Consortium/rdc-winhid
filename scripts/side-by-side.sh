# SPDX-License-Identifier: GPL-2.0-or-later
# Sourced by the host tests that have a list of independent jobs:
#     side_start FOLDER COUNT     FOLDER is the caller's own; its side/ is made new
#     side COMMAND [ARG...]       starts the job when fewer than COUNT run
#     side_end                    waits; prints every job's output, in the order they
#                                 were started; fails when one of them failed
# A job is a command or a function of the caller. It gets a subshell of its own,
# with SIDE set to its number, and "exit 1" in it ends that job alone.
side_start()
{
    side_dir=$1/side
    side_n=0
    rm -rf "$side_dir"
    mkdir "$side_dir"
    mkfifo "$side_dir/free"
    exec 9<>"$side_dir/free"
    side_i=0
    while [ "$side_i" -lt "$2" ]; do echo >&9; side_i=$((side_i + 1)); done
}

side()
{
    read -r side_token <&9
    side_n=$((side_n + 1))
    (
        SIDE=$side_n
        # The job is no part of an "and" list or a condition, where set -e would
        # not hold. Only one that ran to its end says ok: a killed one failed.
        set +e
        ( set -e; "$@"; echo ok > "$side_dir/$SIDE.ok" ) > "$side_dir/$SIDE.log" 2>&1 9>&-
        echo >&9
    ) &
}

side_end()
{
    wait
    exec 9>&-
    side_bad=0
    side_i=1
    while [ "$side_i" -le "$side_n" ]; do
        cat "$side_dir/$side_i.log"
        [ "$(cat "$side_dir/$side_i.ok" 2>/dev/null)" = ok ] || side_bad=$((side_bad + 1))
        side_i=$((side_i + 1))
    done
    rm -rf "$side_dir"
    [ "$side_bad" -eq 0 ] || { echo "$side_bad of $side_n jobs failed"; return 1; }
}
