#!/bin/sh
set -eu

deps_dir="$(dirname "$0")/../kernel/deps"

get_dep() {
    name=$1
    url=$2
    commit=$3
    dir="$deps_dir/$name"

    [ -d "$dir/.git" ] || git init -q "$dir"

    if ! git -C "$dir" cat-file -e "$commit^{commit}" 2>/dev/null; then
        git -C "$dir" fetch -q --depth=1 "$url" "$commit"
    fi

    git -C "$dir" checkout -q --detach "$commit"
}

get_dep uacpi https://github.com/uACPI/uACPI.git f685f42d5ca6619514b99dac85e9b21cae868d09

touch "$deps_dir/.stamp"
