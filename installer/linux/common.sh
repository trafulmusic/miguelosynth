# shellcheck shell=sh disable=SC2034 # these variables are for install.sh and uninstall.sh, which read this file
# Where everything goes: the current user's folders, or everybody's with --system.

say()
{
    case "${LC_ALL:-${LC_MESSAGES:-${LANG:-}}}" in
        es*) printf '%s\n' "$2" ;;
        *)   printf '%s\n' "$1" ;;
    esac
}

fail()
{
    say "$@" >&2
    exit 1
}

case "${1:-}" in
    "")
        [ -z "${SUDO_USER:-}" ] || fail \
            "Without --system, Miguelo moves in with one user only. Run this again without sudo." \
            "Sin --system, Miguelo se muda con un solo usuario. Ejecuta esto otra vez sin sudo."
        plugin_prefix="$HOME/."
        lv2_folder="$HOME/.lv2"
        programs="$HOME/.local/bin"
        shared="${XDG_DATA_HOME:-$HOME/.local/share}"
        ;;
    --system)
        [ "$(id -u)" -eq 0 ] || fail \
            "Only the administrator can do this for everybody: use sudo." \
            "Solo el administrador puede hacer esto para todos: usa sudo."
        umask 022
        plugin_prefix=/usr/lib/
        # LV2 hosts look where their distribution has its libraries. In Fedora and openSUSE that is only /usr/lib64.
        if [ -e /usr/lib64/libc.so.6 ]; then lv2_folder=/usr/lib64/lv2; else lv2_folder=/usr/lib/lv2; fi
        programs=/usr/local/bin
        shared=/usr/local/share
        ;;
    *)
        fail "Usage: $0 [--system]" "Uso: $0 [--system]"
        ;;
esac

vst3="${plugin_prefix}vst3/Miguelo Synth.vst3"
clap="${plugin_prefix}clap/Miguelo Synth.clap"
lv2="$lv2_folder/Miguelo Synth.lv2"
app="$programs/miguelo-synth"
menu_entry="$shared/applications/miguelo-synth.desktop"
icon="$shared/icons/miguelo-synth.png"
