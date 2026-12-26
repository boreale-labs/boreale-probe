# Contributing

Thanks for helping. The probe is a small homebrew that reads what a console lets
a program do; it is read only unless a trial says it acts.

## Build and test

```sh
git submodule update --init          # library/boreale-link and library/boreale-kit
make test                            # the host tests, with ASan/UBSan, -Werror
make                                 # out/boreale-probe.nro          (devkitPro)
make PLATFORM=switch2                # out/boreale-probe-switch2.nro  (ounce-devkit)
```

## Rules

- A trial only reads, or says `acts`, stays unticked until it is confirmed and
  undoes what it did.
- The log and the report hold no serial number, account name, PIN, network name
  or address.
- A file the probe writes carries an integer `schema`: a reader treats a newer one
  as absent and never writes over it.

## Pull requests

- Branch from `main` (`feat/…`, `fix/…`, `docs/…`), commits and PR title in
  [Conventional Commits](https://www.conventionalcommits.org/) with a scope
  (`fix(report): …`): CI checks the title.
- Fill in the PR template. Squash merge.

## Releases

release-please keeps the release pull request and `CHANGELOG.md`.
