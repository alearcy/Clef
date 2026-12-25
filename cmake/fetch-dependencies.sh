#!/bin/sh
# Fetches .dependencies/ at the verified revisions (see Research/TracktionProbe/README.md). The one place that
# pins them. Fails when a checkout is at another revision; it never moves an existing checkout.
set -eu

root="$(cd "$(dirname "$0")/.." && pwd)/.dependencies"

# fetch <directory> <url> <commit>
fetch() {
    if [ ! -e "$1/.git" ]; then
        git init -q "$1"
        git -C "$1" remote add origin "$2"
        git -C "$1" fetch -q --depth 1 origin "$3"
        git -C "$1" checkout -q --detach FETCH_HEAD
    fi
    verify "$1" "$3"
}

# verify <directory> <commit>
verify() {
    head="$(git -C "$1" rev-parse HEAD)"
    if [ "$head" != "$2" ]; then
        echo "$1 is at $head, expected $2" >&2
        exit 1
    fi
    echo "$1 at $head"
}

fetch "$root/tracktion_engine" https://github.com/Tracktion/tracktion_engine.git 8032dfed601176ac3fbf25b4f08ca298c54835ce
# Its .gitmodules names JUCE over SSH; use HTTPS.
git -C "$root/tracktion_engine" -c url.https://github.com/.insteadOf=git@github.com: \
    submodule update --init --depth 1 modules/juce
verify "$root/tracktion_engine/modules/juce" 7ff644f65d7daa1428c34b9738ebb5c449dc9172

fetch "$root/ARA_SDK" https://github.com/Celemony/ARA_SDK.git 0005c532bb03eb210e7bb490329fc6d7ba1792c7 # releases/2.3.0
git -C "$root/ARA_SDK" submodule update --init --depth 1 ARA_API ARA_Library
verify "$root/ARA_SDK/ARA_API" 65ec5c43b943a48cb5446f448a0492db6af8534b
verify "$root/ARA_SDK/ARA_Library" d18a6a5e489816316be84a9de0eaf7307bc1abe4

fetch "$root/melatonin_blur" https://github.com/sudara/melatonin_blur.git fcc18578d9db3f9400c74ee1bb2eb1070ee959f9

# D85: the DAWproject schema (Project.xsd, MetaData.xsd) the DawProject test validates exports against. Not built.
fetch "$root/dawproject" https://github.com/bitwig/dawproject.git ee4dcdde75940f30e14e55401a26955a58b8322b

# E06/D86: Bravura, the SMuFL music font (SIL Open Font License 1.1) and its metadata, for the score lane.
fetch "$root/bravura" https://github.com/steinbergmedia/bravura.git 37b194378b710cc40e406ab6c4b07608bb9548ae # bravura-1.482

# E10/D120: Verovio (LGPL-3.0), the engraving engine of the printed score (cmake/Verovio.cmake).
fetch "$root/verovio" https://github.com/rism-digital/verovio.git fbe8f4695ab0a123cb096e0cf92354b44f7a2fb8 # version-6.4.1

# fetch_archive <directory> <url> <sha256> <leading path parts to drop>: unpacks a release archive once, after checking its hash.
fetch_archive() {
    if [ ! -e "$1/.sha256" ]; then
        tmp="$(mktemp -d)"
        curl -fsSL -o "$tmp/archive" "$2"
        sum="$(shasum -a 256 "$tmp/archive" | cut -d' ' -f1)"
        if [ "$sum" != "$3" ]; then
            echo "$2 has sha256 $sum, expected $3" >&2
            rm -rf "$tmp"
            exit 1
        fi
        rm -rf "$1"
        mkdir -p "$1"
        tar -xzf "$tmp/archive" -C "$1" --strip-components "$4"
        rm -rf "$tmp"
        echo "$3" > "$1/.sha256"
    fi
    if [ "$(cat "$1/.sha256")" != "$3" ]; then
        echo "$1 was unpacked from another archive; remove it and run again" >&2
        exit 1
    fi
    echo "$1 from $3"
}

# D139: ONNX Runtime (MIT) with its Core ML execution provider, the runtime of the Dettato networks. Prebuilt for arm64.
fetch_archive "$root/onnxruntime" \
    https://github.com/microsoft/onnxruntime/releases/download/v1.27.0/onnxruntime-osx-arm64-1.27.0.tgz \
    545e81c58152353acb0d1e8bd6ce4b62f830c0961f5b3acfedc790ffd76e477a 2 # entries start with ./

# D139: Dettato 2.0.1's networks exported to ONNX (Apache-2.0, KobiMusic) and the grouper's track head, bundled into
# the app. Exported by Tools/dettato/ (provenance and weight revisions in the archive's README.md).
fetch_archive "$root/dettato-models" \
    https://github.com/alearcy/Clef/releases/download/dettato-models-2.0.1/dettato-models-2.0.1.tar.gz \
    d23e0334887a7a6fb6917436681f8a60729d070c218454719785a257cb5597b8 1

# D146: Demucs 4.1.0's six-stem network exported to ONNX (MIT code, Meta Platforms), bundled into the app. Exported by
# Tools/demucs/ (provenance and weight revision in the archive's README.md).
fetch_archive "$root/demucs-models" \
    https://github.com/alearcy/Clef/releases/download/demucs-models-4.1.0/demucs-models-4.1.0.tar.gz \
    3c0fda4efd687cc8ed3d3b8af4fd4c91f0b82ae4174d925b265e09d804cf900c 1
