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

- A repository tag (`v1.9.0`) is a set of module versions known to work
  together; its [changelog](https://github.com/kohsh/embr/blob/main/CHANGELOG.md)
  section lists every module's version and what changed.
- The repository's version takes the biggest bump of any module in it: a
  major change to any module makes a major release.
- For any module still below 1.0.0, a minor bump may break: pin an exact tag.

## Consumers

A product pins a tag in `FetchContent_Declare`, and may state minimums for
the modules it uses, checked when it configures:

```cmake
embr_require(codec 1.0)
```

## Module selection

`EMBR_MODULES` lists the modules a product uses, by the names in their
`module.cmake`:

```cmake
set(EMBR_MODULES drv_st7789 drv_encoder)
```

- Embr reads every `REQUIRES` first, adds what the listed modules need, and only
  enters those folders. The configure step prints the result.
- `hal` and `os` bring the backend that `EMBR_HAL_BACKEND` and `EMBR_OS_BACKEND`
  name.
- Of the HAL, only the peripherals in use are compiled: each driver's
  `module.cmake` names its own (`embr_module_uses(drv_st7789 gpio spi)`). A
  product that calls the HAL itself lists `hal_gpio`, `hal_pwm`, `hal_quad_timer`,
  `hal_spi`, `hal_uart` or `hal_usb_pcd`, or `hal` for all of it.
- `boot_*` and `link_*` modules need no `EMBR_WITH_BOOT` or `EMBR_WITH_LINK`:
  the list decides.
- `embr::drv` links the drivers that are in the build.
- Embr's own tests, fuzzers and reference boards need every module, so a list
  turns them off.
- An unknown name, or one that the backend doesn't have, fails the configure.

`python3 embr.py --run module-builds` builds every module and every HAL peripheral alone, on the host or
with `--board <board>`. The gate and CI run it, so a missing `REQUIRES` fails there
and not in a product.

## Since-tags

Every public function, macro, typedef, enum, variable, struct and class
carries `@since <module> <version>` in its comment: the version of its
module that first had it. Members of a `@name` group share the group's tag;
a typedef of a struct or enum shares the type's.

```c
/** @brief Bound digital GPIO pin interface. @since hal 1.0.0 */
typedef struct embrHalGpio { ... } embrHalGpio_t;
```

New symbols take the module's next version. `check_since.py --fix` tags
every untagged symbol with its module's current version.

## Checks

The checks are in `python/embr/versioning/`. They read the public headers
(each module's `include/`) through Doxygen's XML.

| Check | Run | Fails when |
| :-- | :-- | :-- |
| Configure | every configure | a `REQUIRES` doesn't hold, or a module outside Embr Boot requires a `boot_*` one |
| Since-tags (`check_since.py`) | `embr.py --run since`, in the gate | a public symbol has no `@since`, names another module or a newer version; or a module uses another module's symbol without requiring it, or requires an older version than the symbol's `@since` |
| API diff (`api_diff.py`) | `embr.py --run versioning`, in the gate and CI | since the last release tag, a symbol was removed or changed without a major bump (minor before 1.0), or added without a minor one; a new symbol's `@since` isn't the new version; or the repository's version moved less than its biggest module |
| Module builds (`module_builds.py`) | `embr.py --run module-builds`, in the gate and CI | a module doesn't build with only what it requires |
| Minimum builds (`min_builds.py`) | `embr.py --run versioning`, in the gate and CI | a module doesn't build with a dependency taken from the oldest release that has it at the declared minimum |

The API diff counts members added at the end of a struct or an enum, and
methods added to a class, as additions. The minimum builds configure with
`EMBR_SKIP_REQUIRES`, since other modules in that mixed tree may need newer
versions; nothing else should set it.
