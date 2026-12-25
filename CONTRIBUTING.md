# Contributing

Bug reports and pull requests are welcome. For anything large, please open an
issue first, so the work isn't wasted.

## Working on a change

1. [Development](docs/topics/development.md) lists the prerequisites, presets
   and recipes. `python3 embr.py --check` says what your machine lacks.
2. Keep to the rules in [AGENTS.md](AGENTS.md). They apply to people as well:
   layering, naming, module versions, `@since` tags, and no product code in
   Embr.
3. Add a test. A bug fix needs one that fails without it.
4. Run the gate before you push:

   ```sh
   python3 embr.py --run format
   python3 embr.py --run gate
   ```

5. One logical change per commit, with a
   [conventional](https://www.conventionalcommits.org/) subject such as
   `fix(link): ...`.

## Third-party code

Don't copy it in. Fetch it with CMake, pinned to a commit, and add it to
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and to `FETCHED` in
`python/embr/sbom.py`. Its licence has to be a permissive one.

By contributing you agree that your work is under the [MIT licence](LICENSE).
