#!/bin/sh
# Stands in for innoextract 1.9: same options, output format and exit codes, for "installers" that are text files
# written by fixture.h. File contents come from the directory in their "payload" line.
nl='
'
mode=extract out=. filters=
while [ $# -gt 0 ]; do
    case "$1" in
        --info) mode=info ;;
        --list) mode=list ;;
        --output-dir) shift; out=$1 ;;
        --include) shift; filters="$filters$1$nl" ;;
        --*) ;;
        *) setup=$1 ;;
    esac
    shift
done
wanted() {
    [ -z "$filters" ] && return 0
    oldifs=$IFS IFS=$nl
    set -f
    for f in $filters; do
        case "/$1" in "$f" | "$f"/*) IFS=$oldifs; return 0 ;; esac
    done
    IFS=$oldifs
    return 1
}
{
    read -r magic
    if [ "$magic" = "MZ Inno NEW" ]; then
        echo "Could not determine setup data version!" >&2
        echo "Done with 1 error." >&2
        exit 2
    elif [ "$magic" != "MZ Inno FAKE" ]; then
        echo "Not a supported Inno Setup installer!" >&2
        echo "Done with 1 error." >&2
        exit 2
    fi
    read -r title
    [ $mode = info ] && printf 'Inspecting "%s" - setup data version 5.1.7\n\nLanguages:\n - default: English\n\nNo GOG.com game ID found!\n\nSetup is not passworded!\n\nDone.\n' "$title"
    percent=0
    while read -r word rest; do
        case "$mode $word" in
            *" end") break ;;
            "list file") printf '%s\n' "$rest" ;;
            "extract file")
                path=${rest#* }
                wanted "$path" || continue
                printf '\r\033[K - "%s" [en-US]\n\r\033[K[==>        ] %s.0%%   10 MiB/s' "$path" "$percent"
                percent=$((percent + 5))
                mkdir -p "$out/$(dirname "$path")"
                cp "$payload/$path" "$out/$path" || exit 2
                ;;
            "extract payload") payload=$rest ;;
            "extract sleep") [ -n "$filters" ] || sleep "$rest" ;;
            "extract link") ln -s /etc/passwd "$out/$rest" ;;
            "extract shorten") : > "$out/$rest" ;;
            "extract slice")
                if [ ! -e "$(dirname "$setup")/$rest" ]; then
                    printf 'Stream error while extracting files!\n └─ error reason: could not open slice 0: "%s": iostream error\nDone with 1 error.\n' "$rest" >&2
                    exit 2
                fi ;;
            "extract corrupt")
                printf 'Stream error while extracting files!\n └─ error reason: zlib error: iostream error\nDone with 1 error.\n' >&2
                exit 2 ;;
        esac
    done
} < "$setup"
exit 0
