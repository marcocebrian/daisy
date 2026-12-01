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
# The display's real pixel size, as macOS draws it now (its "looks like" size x the Retina scale), not the panel's
# native size: an Air's panel is 2560x1600 but by default it draws 2880x1800. A game resolution equal to it, or exactly
# half of it (each pixel doubled, sharp, twice the text size, a quarter of the GPU work), looks best.
px=$(osascript -l JavaScript -e 'ObjC.import("AppKit"); var s=$.NSScreen.mainScreen; var f=s.frame; var b=s.backingScaleFactor; Math.round(f.size.width*b)+" "+Math.round(f.size.height*b)' 2>/dev/null)
pw=${px%% *}; ph=${px##* }; [ -n "$pw" ] && [ "$pw" -gt 0 ] 2>/dev/null || { pw=2560; ph=1600; }
hw=$((pw / 2)); hh=$((ph / 2))
chip=$(sysctl -n machdep.cpu.brand_string 2>/dev/null)
case "$chip" in *Max*|*Ultra*|*Pro*) big=1;; *) big=0;; esac
# what "Best for this Mac" picks, every option at its highest, anti-aliasing on (FXAA) and
# upscaling to the screen's pixels (MetalFX) when the game draws smaller: a Pro/Max/Ultra draws the
# display's own size up to 4K (3840 wide) and half above it (5K, 6K); an M1/M2/M3 without Pro draws its own size up to
# 1920 wide and half above it (an Air: 1440x900, upscaled by MetalFX)
if [ $big = 1 ]; then [ $pw -le 3840 ] && auto="$pw $ph" || auto="$hw $hh"; else [ $pw -le 1920 ] && auto="$pw $ph" || auto="$hw $hh"; fi
# A fixed size is offered only when it fits this screen: DAISY lists the game only sizes up to the screen's pixels, and
# C&C 3 draws no units (they look transparent) at a size missing from that list.
fits() { [ "$1" -le "$pw" ] && [ "$2" -le "$ph" ]; }
menu="\"Best for this Mac (${auto/ /x})\", \"This screen, full sharpness (${pw}x${ph})\", \"This screen, faster and bigger text (${hw}x${hh})\""
fits 2560 1600 && menu="$menu, \"MacBook Air M1 (2560x1600)\""
fits 3840 2160 && menu="$menu, \"4K screen (3840x2160)\""
menu="$menu, \"4K screen, bigger text (1920x1080)\""
c=$(osascript -e "choose from list {$menu} with title \"$APPNAME setup\" with prompt \"Graphics for this Mac (every option at its highest; the resolution sets the speed):\" default items {\"Best for this Mac (${auto/ /x})\"}" 2>/dev/null)
opt="$PROFILES/$name/Options.ini"
res=""
case "$c" in
  Best*) res="$auto";;
  This\ screen,\ full*) res="$pw $ph";;
  This\ screen,\ faster*) res="$hw $hh";;
  MacBook*) res="2560 1600";;
  4K\ screen,\ bigger*) res="1920 1080";;
  4K*) res="3840 2160";;
  *) ;;
esac
[ -n "$res" ] && grep -v '^;' "Graphics settings/M1 Max 4K.ini" | sed "s/^Resolution = .*/Resolution = $res/" > "$opt"
say_ "Done. Player: $name$([ -n "$k" ] && echo ", CD key set")$([ -n "$c" ] && [ "$c" != false ] && echo ", graphics: $(grep '^Resolution' "$opt" | cut -d= -f2)"). Open $APPNAME.app."
