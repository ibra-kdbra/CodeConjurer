# bash completion for algo
_algo()
{
    local current=${COMP_WORDS[COMP_CWORD]}
    local previous=${COMP_WORDS[COMP_CWORD - 1]}
    local problems="edit-distance lcs missing-subsequence
        squares change-ways change factorial multiply reduce brackets
        bellman-ford dijkstra floyd-warshall dfs bfs bipartite components centroid rotting
        min-jumps max-subarray window-max inversions ropes balance refuel knapsack lca-bst sort
        linear-search binary-search jump-search find-all matrix-search grid-path wheels"
    COMPREPLY=()

    if ((COMP_CWORD == 1)); then
        mapfile -t COMPREPLY < <(compgen -W "list help example --help --version $problems" -- "$current")
        return
    fi
    case $previous in
        help | example)
            ((COMP_CWORD == 2)) && mapfile -t COMPREPLY < <(compgen -W "$problems" -- "$current")
            return
            ;;
        -f | --file)
            compopt -o filenames
            mapfile -t COMPREPLY < <(compgen -f -- "$current")
            return
            ;;
        --method)
            mapfile -t COMPREPLY < <(compgen -W "bubble selection insertion merge quick heap counting" -- "$current")
            return
            ;;
        --symbols)
            mapfile -t COMPREPLY < <(compgen -W "ascii unicode" -- "$current")
            return
            ;;
    esac

    local options="--file --quiet --steps --json --max-memory --help"
    case ${COMP_WORDS[1]} in
        change) options+=" --coins" ;;
        brackets) options+=" --count" ;;
        bellman-ford | dijkstra) options+=" --to --directed --undirected" ;;
        floyd-warshall | bipartite) options+=" --directed --undirected" ;;
        dfs) options+=" --start --all --directed --undirected" ;;
        bfs) options+=" --start --all --distances --directed --undirected" ;;
        grid-path) options+=" --from --to --visited --symbols" ;;
        wheels) options+=" --path --many" ;;
        sort) options+=" --no-count --method --descending --one-per-line --stats" ;;
        change-ways | min-jumps | max-subarray | window-max | inversions | ropes | balance | refuel | knapsack | \
            lca-bst | linear-search | binary-search | jump-search | find-all) options+=" --no-count" ;;
        list | help | example | --*) options="" ;;
    esac
    mapfile -t COMPREPLY < <(compgen -W "$options" -- "$current")
}
complete -F _algo algo
