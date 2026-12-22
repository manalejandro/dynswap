# SPDX-License-Identifier: MIT
# bash completion for dynswap

_dynswap()
{
    local cur prev commands opts
    COMPREPLY=()
    cur="${COMP_WORDS[COMP_CWORD]}"
    prev="${COMP_WORDS[COMP_CWORD-1]}"
    commands="run status plan files check cleanup reload version help"
    opts="-c --config -n --dry-run -f --force -j --json -v --verbose -q --quiet --log-level -h --help -V --version"

    case "$prev" in
        -c|--config)
            COMPREPLY=( $(compgen -f -- "$cur") )
            return 0
            ;;
        --log-level)
            COMPREPLY=( $(compgen -W "error warn info debug trace" -- "$cur") )
            return 0
            ;;
    esac

    if [[ "$cur" == -* ]]; then
        COMPREPLY=( $(compgen -W "$opts" -- "$cur") )
        return 0
    fi
    COMPREPLY=( $(compgen -W "$commands" -- "$cur") )
}
complete -F _dynswap dynswap