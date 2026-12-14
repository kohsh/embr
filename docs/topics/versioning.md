# Versioning

Embr is one repository of many modules, and each module is versioned on its
own, because a driver depends on the exact calls it uses, not on "Embr".

## Module versions

Every module declares its version, and the oldest version of each module it
needs, in a `module.cmake` beside its sources:

```cmake
embr_module(boot_core
  VERSION 1.0.0
  REQUIRES
    boot_contract 1.0
    boot_protocol 1.0
    boot_image 1.0
)
```

- **Major:** a removed or changed call, a changed struct layout, or a changed
  meaning. **Minor:** something added. **Patch:** a fix only.
- A requirement `<module> <major>.<minor>` holds when that module has the same
  major version and at least that minor. A different major fails.
- Ops tables and config structs that cross module lines start with a size or
  version field, so adding a member at the end stays a minor change.

`embr_check_modules()` (in `cmake/EmbrModule.cmake`) runs at the end of the
configure step. It fails, naming the module, the requirement and what it
found, when a requirement doesn't hold, and when anything outside Embr Boot
requires a `boot_*` module. It also generates `<embr/version/<module>.h>`
for each module (`EMBR_<MODULE>_VERSION_MAJOR`, `_MINOR`, `_PATCH`,
`_STRING`), so code can check versions at compile time.

## Releases

- A repository tag (`v1.0.0`) is a set of module versions known to work
  together; its [changelog](https://github.com/kohsh/embr/blob/main/CHANGELOG.md)
  section lists every module's version and what changed.
- The repository's version takes the biggest bump of any module in it: a
  major change to any module makes a major release.
- Until 1.0.0, a minor bump may break: pin an exact tag.

## Consumers

A product pins a tag in `FetchContent_Declare`, and may state minimums for
the modules it uses, checked when it configures:

```cmake
embr_require(codec 1.0)
```

## Still to come

`@since <module> <version>` on every public call, and CI checks that a
module's uses of other modules' calls are no newer than its `REQUIRES`, that
a change to public headers bumps the version enough, and that each module
builds against its oldest supported dependencies.
