# Releasing

A release is a tag, `v<version>`, on `main`, or on a `release/<major>.<minor>`
branch when `main` has moved on to the next major version: a set of module versions known
to work together, with its changelog section as the release notes and a
source archive for consumers that fetch by URL.

## Steps

1. On a branch, bump each changed module's `module.cmake` (see
   [Versioning](versioning.md)) and the repository's `VERSION` in
   `project()` in `CMakeLists.txt`: the biggest bump of any module.
2. Draft the changelog section from the commits since the last tag, then
   edit it: add the module version table and say what changed for a user.

   ```sh
   python3 python/embr/release/changelog.py add 1.9.0
   ```

3. Open a pull request; merge it when CI passes.
4. Run the Release workflow from `main`:

   ```sh
   gh workflow run release.yml --ref main -f mode=dry-run   # check, package; assets on the run
   gh workflow run release.yml --ref main -f mode=publish   # ...tag and publish
   ```

   `draft` makes a draft release to review instead.

## What the workflow does

- Reads the version from `project()` and refuses a version whose tag exists,
  or one without a `CHANGELOG.md` section.
- Configures every module from a clean checkout (so the requirement checks
  run), and packages the tree with `git archive` as
  `embr-<version>.tar.gz`, with `SHA256SUMS`.
- Attests the archive's build provenance
  (`gh attestation verify embr-<version>.tar.gz -R kohsh/embr`).
- Tags the commit and creates the release, its notes from the changelog.

## Consumers

```cmake
FetchContent_Declare(
  embr
  URL      https://github.com/kohsh/embr/releases/download/v1.9.0/embr-1.9.0.tar.gz
  URL_HASH SHA256=<from SHA256SUMS>
)
```

or `GIT_REPOSITORY https://github.com/kohsh/embr.git` with `GIT_TAG v1.9.0`.
