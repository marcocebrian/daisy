#!/bin/bash
# trace-match.sh [App] : play a match with DAISY's traces on. Writes ~/Desktop/daisy-trace-<mac>-<time>.log (the game's
# trace and profile) and .threads (CPU % of each thread every 5 s). Quit the game normally when done, then:
#   python3 trace-report.py ~/Desktop/daisy-trace-....log
APP="${1:-/Applications/KW.app}"; [ -d "$APP" ] || { echo "no app at $APP"; exit 1; }
BIN="$APP/Contents/MacOS/$(defaults read "$APP/Contents/Info" CFBundleExecutable 2>/dev/null || basename "$APP" .app)"
OUT="$HOME/Desktop/daisy-trace-$(scutil --get LocalHostName 2>/dev/null || hostname -s)-$(date +%H%M)"
{ sysctl -n machdep.cpu.brand_string hw.memsize; system_profiler SPDisplaysDataType 2>/dev/null | grep -E "Chipset|Resolution|UI Looks"; } > "$OUT.info"
pkill -f "$BIN" 2>/dev/null; sleep 1
open --env PE2_TRACE=1 --env PE2_PROF=1 --stderr "$OUT.log" "$APP"
for i in $(seq 30); do pid=$(pgrep -f "$BIN" | head -1); [ -n "$pid" ] && break; sleep 1; done
[ -n "$pid" ] || { echo "the game did not start"; exit 1; }
echo "tracing $APP (pid $pid) -> $OUT.log; play, then quit the game"
while kill -0 "$pid" 2>/dev/null; do
    { printf '%s total %s threads ' "$(date +%s)" "$(ps -o %cpu= -p "$pid" | tr -d ' ')"; ps -M -p "$pid" | awk 'NR>2 {print $2}' | sort -nr | head -6 | tr '\n' ' '; echo; } >> "$OUT.threads"
    sleep 5
done
echo "done: $OUT.log"
