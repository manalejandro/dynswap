# SPDX-License-Identifier: MIT
# fish completion for dynswap

complete -c dynswap -f

complete -c dynswap -n '__fish_use_subcommand' -a run -d 'Run the daemon in the foreground'
complete -c dynswap -n '__fish_use_subcommand' -a status -d 'Show memory, pressure, swap and policy state'
complete -c dynswap -n '__fish_use_subcommand' -a plan -d 'Evaluate the policy once'
complete -c dynswap -n '__fish_use_subcommand' -a files -d 'List managed swap files'
complete -c dynswap -n '__fish_use_subcommand' -a check -d 'Check environment and configuration'
complete -c dynswap -n '__fish_use_subcommand' -a cleanup -d 'Swap off and delete managed files'
complete -c dynswap -n '__fish_use_subcommand' -a reload -d 'Ask a running daemon for SIGHUP'
complete -c dynswap -n '__fish_use_subcommand' -a version -d 'Print the version'
complete -c dynswap -n '__fish_use_subcommand' -a help -d 'Show help'

complete -c dynswap -s c -l config -r -d 'Configuration file'
complete -c dynswap -s n -l dry-run -d 'Do not modify swap'
complete -c dynswap -s f -l force -d 'Force cleanup'
complete -c dynswap -s j -l json -d 'JSON output'
complete -c dynswap -s v -l verbose -d 'Verbose output'
complete -c dynswap -s q -l quiet -d 'Only log errors'
complete -c dynswap -l log-level -r -a 'error warn info debug trace' -d 'Log level'
complete -c dynswap -s h -l help -d 'Show help'
complete -c dynswap -s V -l version -d 'Show version'