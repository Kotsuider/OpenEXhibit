#!/usr/bin/env bash
set -euo pipefail

root="$(pwd)"
build="$root/build-windows-static"
stage="$root/artifacts/windows/build-materials"
mkdir -p "$stage"/{licenses,sources,recipes}
cp LICENSE THIRD_PARTY.md "$stage/"
cp licenses/pl_mpeg.txt "$stage/licenses/"
cp -R "$build/CMakeFiles/OpenEXhibit.dir" "$stage/objects"
(cd "$build" && ninja -t commands OpenEXhibit | tail -n 1) > "$stage/link-command.txt"

# A linker map records the inputs selected by this build, including compiler
# runtime archives and system import libraries.
map="$build/OpenEXhibit.linkmap"
sed -nE 's/^LOAD (.*\.(a|o))\r?$/\1/p' "$map" | sort -u > "$stage/linker-inputs.txt"
mapfile -t linker_inputs < "$stage/linker-inputs.txt"
(( ${#linker_inputs[@]} > 0 ))
owners=()
for input in "${linker_inputs[@]}"; do
    owners+=("$(pacman -Qoq "$(cygpath -u "$input")")")
done
mapfile -t packages < <(printf '%s\n' "${owners[@]}" | sort -u)
pacman -Q "${packages[@]}" > "$stage/packages.txt"

while read -r package version; do
    package_record="/var/lib/pacman/local/$package-$version/desc"
    metadata() {
        awk -v field="%$1%" '$0 == field { while (getline && length) print }' "$package_record"
    }

    while IFS= read -r notice; do
        (cd / && cp --parents "${notice#/}" "$stage/licenses")
    done < <(pacman -Qlq "$package" | grep -E '/share/licenses/.+[^/]$')

    license="$(metadata LICENSE)"
    base="$(metadata BASE)"
    base="${base:-${package/mingw-w64-ucrt-x86_64-/mingw-w64-}}"
    source_name="$base-${version#*:}"
    source_url="https://repo.msys2.org/mingw/sources/$source_name.src.tar.zst"
    printf '%s\t%s\t%s\n' "$package" "$source_url" "${license//$'\n'/ }" >> "$stage/source-packages.tsv"
    if [[ "$license" =~ (GPL|MPL|EPL|CDDL) ]]; then
        recipe="$stage/recipes/$source_name"
        mkdir -p "$recipe"
        if [[ ! -f "$recipe/$source_name.src.tar.zst" ]]; then
            curl --fail --location --retry 3 "$source_url" -o "$recipe/$source_name.src.tar.zst"
            tar -xf "$recipe/$source_name.src.tar.zst" -C "$recipe"
            pkgbuild="$(find "$recipe" -name PKGBUILD -type f -print -quit)"
            test -n "$pkgbuild"
            (cd "$(dirname "$pkgbuild")" && SRCPKGDEST="$stage/sources" makepkg-mingw --allsource --skippgpcheck --noconfirm)
        fi
    fi
done < "$stage/packages.txt"

cat > "$stage/README.txt" <<'NOTES'
This archive accompanies the standalone OpenEXhibit.exe in the same pre-release.
The source of OpenEXhibit is available from the release tag. The archive
includes the compiled project objects, the original link command, package
versions and upstream notices. The sources directory contains the complete
source archives prepared from MSYS2's corresponding recipes.

To relink, set up MSYS2 UCRT64 with the package versions in packages.txt.
Copy objects to CMakeFiles/OpenEXhibit.dir in a working directory and run
the command from link-command.txt there. Adjust the MSYS2 paths in the command
and replace the relevant archive in the compiler's library search path to use
a rebuilt library.
NOTES

tar --zstd -cf "$root/artifacts/windows/OpenEXhibit-Windows-build-materials.tar.zst" \
    -C "$stage" README.txt LICENSE THIRD_PARTY.md licenses sources objects link-command.txt \
    linker-inputs.txt packages.txt source-packages.tsv
