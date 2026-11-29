#!/bin/sh
# Runs before every debug session, from the "initCommands" in launch.json.
# Doing it there (rather than with preLaunchTask) means it works in VS Code and
# in Gram/Zed, which ignore preLaunchTask.
#
#   prelaunch.sh                        build
#   prelaunch.sh /Applications/X.app    quit X if it is running, then build
#
# Quitting is a normal quit, so unsaved projects still prompt. Cancelling the
# prompt skips the build (the session then starts without a fresh build).

cd "$(dirname "$0")/.." || exit 1

# Editors started from the Dock may not have the shell's PATH.
export PATH="/opt/homebrew/bin:/usr/local/bin:$HOME/.local/bin:$PATH"

host="$1"
if [ -n "$host" ]; then
    # The host may only run one instance (REAPER), so quit the running one first.
    exe=$(defaults read "$host/Contents/Info" CFBundleExecutable 2>/dev/null)
    osascript -e "if application \"$host\" is running then tell application \"$host\" to quit" || exit 1
    if [ -n "$exe" ]; then
        while pgrep -x "$exe" >/dev/null; do sleep 0.2; done
    fi
fi

exec xmake build -y
