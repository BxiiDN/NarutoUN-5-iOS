#!/usr/bin/env bash
# Publishes the IPA in dist/ as one GitHub release per CI build. Called by the release job.
set -euo pipefail
cd "$(dirname "$0")/.."
: "${GITHUB_REPOSITORY:?}" "${GITHUB_RUN_NUMBER:?}" "${GITHUB_SHA:?}"

shopt -s nullglob
ipas=(dist/*.ipa)
[[ ${#ipas[@]} == 1 ]] || { echo "::error::dist/ harus berisi tepat satu IPA, ada ${#ipas[@]}."; exit 1; }
ipa="${ipas[0]}"
name="$(basename "$ipa")"

status="**Launcher saja. Game belum ada di dalamnya**, jadi tombol *Pilih ISO* tidak aktif."
if [[ "$name" != NarutoUN5-launcher.ipa ]]; then
    # Asked now, not read from the push event: the repository may have been made public since.
    [[ "$(gh api "repos/$GITHUB_REPOSITORY" --jq .private)" == true ]] || {
        echo "::error::IPA ini berisi kode game dan repo tidak privat. Rilis dibatalkan."; exit 1; }
    status="**Berisi kode game dari disc milik pemilik repo. Jangan dibagikan, dan jangan jadikan repo ini publik.** Setelah dipasang, pilih ISO yang sama di dalam aplikasi."
fi

version="$(sed -n 's/^ *MARKETING_VERSION: "\(.*\)"$/\1/p' project.yml)"
[[ -n "$version" ]] || { echo "::error::MARKETING_VERSION tidak ditemukan di project.yml."; exit 1; }
tag="v$version-build.$GITHUB_RUN_NUMBER"
if gh release view "$tag" >/dev/null 2>&1; then
    echo "::notice::$tag sudah dirilis."
    exit 0
fi

python3 tools/check.py ipa "$ipa"
(cd dist && sha256sum "$name" > SHA256SUMS.txt)
{ echo "$status"; echo; cat docs/RELEASE.md; } > dist/notes.md
gh release create "$tag" "$ipa" dist/SHA256SUMS.txt --target "$GITHUB_SHA" \
    --title "NarutoUN5 $version (build $GITHUB_RUN_NUMBER)" --notes-file dist/notes.md --prerelease
