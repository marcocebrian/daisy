#!/bin/bash
# Set up this portable copy of Command & Conquer 3 (Tiberium Wars or Kane's Wrath) for the person who will play it:
#   - their player name: the profile and the LAN name (a copied folder carries the previous owner's)
#   - their own CD key, as the Windows installer stored it (HKLM\...\ergc in registry.txt). A LAN game tells players
#     apart by it; each player needs their own, from their own copy (Steam, EA app, box).
#   - graphics for this Mac: a MacBook Air M1, an M1 Max on a 4K screen, or this Mac's own screen
# Quit the game first. Double-click this file in Finder.
cd "$(dirname "$0")" || exit 1
GAME="${GAME:-__GAME__}"                       # "Command and Conquer 3 Tiberium Wars" or "... Kanes Wrath"
REGKEY="${REGKEY:-__REGKEY__}"                 # the registry key the game reads its CD key from
APPNAME="${APPNAME:-__APP__}"
PROFILES="Documents and Settings/Player/Application Data/$GAME/Profiles"
ask() { osascript -e "text returned of (display dialog \"$1\" default answer \"$2\" with title \"$APPNAME setup\")" 2>/dev/null; }
say_() { osascript -e "display dialog \"$1\" buttons {\"OK\"} default button 1 with title \"$APPNAME setup\"" >/dev/null 2>&1; }
pgrep -f "$APPNAME.app/Contents/MacOS" >/dev/null && { say_ "Quit $APPNAME first, then run this again."; exit 1; }
[ -d "$PROFILES" ] || { say_ "No profiles found in this folder: is this file next to $APPNAME.app?"; exit 1; }

# the game's own encoding for names in its .ini files: each UTF-16 byte as itself if a letter or digit, else _XX
enc() { printf '%s' "$1" | iconv -f UTF-8 -t UTF-16LE | od -An -v -tx1 | tr -s ' \n' '\n\n' | grep . |
        while read -r b; do c=$(printf "\\x$b"); case "$c" in [0-9A-Za-z]) printf '%s' "$c";; *) printf '_%s' "$(echo "$b" | tr a-f A-F)";; esac; done; }
dec() { printf '%s' "$1" | perl -pe 's/_([0-9A-F]{2})/chr(hex($1))/ge' | iconv -f UTF-16LE -t UTF-8 2>/dev/null; }

# ---- the player
old=""; for d in "$PROFILES"/*/; do n=$(basename "$d"); case "$n" in __*) ;; *) old="$n"; break;; esac; done
name=$(ask "Player name, shown in the game and on the LAN (letters without accents, digits, spaces; up to 15):" "${old:-Player}") || exit 0
name=$(printf '%s' "$name" | LC_ALL=C tr -cd 'A-Za-z0-9 _-' | cut -c1-15); [ -n "$name" ] || name=Player
if [ -n "$old" ] && [ "$old" != "$name" ]; then
    [ -e "$PROFILES/$name" ] && { say_ "A profile called $name exists already; choose another name."; exit 1; }
    mv "$PROFILES/$old" "$PROFILES/$name"
elif [ -z "$old" ]; then mkdir -p "$PROFILES/$name"; fi
e=$(enc "$name")
printf '%s\n%s\n\n' "$(enc "Profiles")$(enc "=")$e" "$(enc "CurrentProfile")$(enc "=")$e" > "$PROFILES/directory.ini"
np="$PROFILES/$name/NetworkPref.ini"
if [ -f "$np" ]; then grep -v '^UserName = ' "$np" > "$np.tmp"; printf 'UserName = %s\n' "$e" >> "$np.tmp"; mv "$np.tmp" "$np"
else printf 'UserName = %s\n' "$e" > "$np"; fi

# ---- the CD key (each player's own)
k=$(ask "Your own CD key for $APPNAME (20 letters and digits, dashes optional). Leave empty to keep the one set now:" "") || exit 0
k=$(printf '%s' "$k" | tr -cd '[:alnum:]' | tr a-z A-Z)
if [ -n "$k" ]; then
    [ ${#k} -eq 20 ] || { say_ "A CD key has 20 letters and digits; that one has ${#k}. Nothing was changed for the key."; k=""; }
fi
if [ -n "$k" ]; then
    touch registry.txt; grep -v -i -F "$REGKEY" registry.txt > registry.txt.tmp
    printf '%s\n%s\t@\t1\t%s\n' "$REGKEY" "$REGKEY" "$k" >> registry.txt.tmp; mv registry.txt.tmp registry.txt
fi

# ---- graphics
c=$(osascript -e "choose from list {\"MacBook Air M1 (2560x1600, High)\", \"M1 Max on a 4K screen (3840x2160, highest)\", \"4K screen, bigger text (1920x1080 sharp, highest)\", \"This Mac's own screen (detected)\"} with title \"$APPNAME setup\" with prompt \"Graphics for this Mac:\" default items {\"This Mac's own screen (detected)\"}" 2>/dev/null)
opt="$PROFILES/$name/Options.ini"
case "$c" in
  MacBook*) grep -v '^;' "Graphics settings/MacBook Air M1.ini" > "$opt";;
  M1\ Max*) grep -v '^;' "Graphics settings/M1 Max 4K.ini" > "$opt";;
  4K*) grep -v '^;' "Graphics settings/4K bigger text.ini" > "$opt";;
  This*)
    res=$(system_profiler SPDisplaysDataType 2>/dev/null | awk '/Resolution:/ {print $2, $4; exit}')
    chip=$(sysctl -n machdep.cpu.brand_string 2>/dev/null)
    case "$chip" in *Max*|*Ultra*|*Pro*|*M[3-9]*) pre="M1 Max 4K";; *) pre="MacBook Air M1";; esac
    grep -v '^;' "Graphics settings/$pre.ini" | sed "s/^Resolution = .*/Resolution = ${res:-2560 1600}/" > "$opt";;
  *) ;;
esac
say_ "Done. Player: $name$([ -n "$k" ] && echo ", CD key set")$([ -n "$c" ] && [ "$c" != false ] && echo ", graphics: $(grep '^Resolution' "$opt" | cut -d= -f2)"). Open $APPNAME.app."
