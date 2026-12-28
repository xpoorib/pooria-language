# GitHub Linguist submission pack for POORIA

**Status: prepared, not submitted and not accepted.** This document
collects everything needed to open the upstream pull request against
[`github-linguist/linguist`](https://github.com/github-linguist/linguist)
when the usage evidence (below) exists. Nothing in this repository
claims Linguist acceptance.

## Why a new extension is needed

GitHub classifies files primarily by extension via
`lib/linguist/languages.yml`. Verified against upstream `main`
(fetched 2026-12-28):

- `.por` is already claimed by **Portugol** (the only entry listing
  `".por"`; Portugol: `type: programming`, `tm_scope: source.portugol`).
  A POORIA file named `*.por` is therefore classified — and syntax
  highlighted — as Portugol on GitHub.
- `.pooria` does not occur anywhere in `languages.yml` and is not
  claimed by any language. It is free to propose.

A heuristic-disambiguation approach on `.por` was rejected:
Linguist's own guidance is to avoid false positives for shared
extensions, and a dedicated extension is unambiguous. The compiler
therefore accepts **both** extensions (`.por` fully backward
compatible; `.pooria` canonical for new code), so existing POORIA
code keeps working while new code can carry `.pooria`.

## Proposed `languages.yml` entry (exact)

Insert in upstream `lib/linguist/languages.yml` (alphabetical area
near "PostCSS"/"PowerShell"; maintainers accept any sane position).
Field order follows existing entries (e.g. `AGS Script`). Omit
`language_id` — it is generated upstream by `script/update-ids`:

```yaml
POORIA:
  type: programming
  color: "#1E90FF"
  aliases:
  - pooria
  extensions:
  - ".pooria"
  tm_scope: source.poria
```

- `color`: `#1E90FF` (dodger blue) — the light blue of the official
  POORIA logo (`docs/assets/pooria-logo.png`).
- `tm_scope: source.poria` — matches the `scopeName` already used by
  this repository's TextMate grammar
  (`vscode/syntaxes/pooria.tmLanguage.json`), so no grammar rename is
  needed.
- No `ace_mode`: Ace has no POORIA mode; omit rather than guess.
- No `group`: POORIA is its own language, not a dialect of another
  entry.

## Grammar files and intended locations

Linguist does not copy grammar files in; it adds a **git submodule**
under `vendor/grammars/` via `script/add-grammar <grammar-repo-url>`
(Docker required). Prepared plan:

1. Create a small grammar repository, e.g.
   `xpoorib/pooria-textmate-grammar`, containing
   `pooria.tmLanguage.json` copied from
   `vscode/syntaxes/pooria.tmLanguage.json` in this repository, plus
   an MIT `LICENSE` (Linguist only accepts grammars under a short
   allow-list of permissive licenses; MIT is one of them).
2. In the Linguist fork run:
   `script/add-grammar https://github.com/xpoorib/pooria-textmate-grammar`
   This validates the grammar and adds the submodule + a
   `grammars.yml` entry of the form:
   ```yaml
   vendor/grammars/<submodule-dir>:
   - source.poria
   ```
   (exact submodule dir name is chosen by the script/upstream
   convention at submission time).
3. The grammar is kept in sync from this repository: any change to
   `vscode/syntaxes/pooria.tmLanguage.json` should be mirrored to the
   grammar repo (or the grammar repo can itself become canonical and
   this repo's copy mirrors it — owner decision at publication time).

## Sample files to submit upstream

Copy these three files (real, small, self-contained programs) into
upstream `samples/POORIA/`:

| upstream path | source in this repo | demonstrates |
|---|---|---|
| `samples/POORIA/fizzbuzz.pooria` | `samples/POORIA/fizzbuzz.pooria` here (= `examples/fizzbuzz.por`) | loops, conditionals, `print` |
| `samples/POORIA/fibonacci.pooria` | here (= `bench/fib.por`) | function declarations, recursion |
| `samples/POORIA/wordcount.pooria` | here (= `examples/wordcount.por`) | `use` imports, Strings/Collections/Maps, functions returning `Map[Text, Int]` |

`samples/POORIA/stats.por` additionally demonstrates the legacy
`.por` format locally; it is **not** copied upstream (Linguist
classifies `.por` as Portugol). All samples compile and run with
`./por run` (enforced by
`tests/examples.sh` in this repo's CI). They are intentionally not
"Hello world" tutorials, per upstream's samples guidance, and each is
far below diff-view size limits.

**Sample license statement for the upstream PR:** the samples are
written for this project and are released under the MIT License
(same license as `vscode/LICENSE` in this repository). *Pre-submission
task for the owner:* this repository currently has no root `LICENSE`
file — add one (MIT recommended) before opening the upstream PR so
the statement is unambiguous repo-wide.

## Exact steps to open the upstream PR

1. Fork `github-linguist/linguist`; clone the fork locally.
2. Add the `POORIA` entry above to `lib/linguist/languages.yml`
   (without `language_id`).
3. Publish the grammar repo (above), then run
   `script/add-grammar https://github.com/xpoorib/pooria-textmate-grammar`.
4. Copy the three samples into `samples/POORIA/`.
5. Run `script/update-ids` to generate the `language_id`.
6. Test locally: `bundle exec rake test`, plus a detection sanity
   check (e.g. `bundle exec linguist samples/POORIA` lists POORIA,
   and a `.por` Portugol sample still lists Portugol).
7. Open the PR **using the upstream template, fully filled in**:
   link GitHub code-search results evidencing in-the-wild `.pooria`
   usage (next section), state the samples' MIT license, and link
   this file / the grammar repo.
8. After merge, note upstream's propagation caveat: GitHub.com picks
   up merged Linguist changes on its own schedule (see upstream
   CONTRIBUTING → "My Linguist PR has been merged but GitHub doesn't
   reflect my changes").

## Usage evidence still required (the gating item)

Upstream `CONTRIBUTING.md` → "Language extension and filename usage
requirements" (verified 2026-12-28): a new extension needs **wide-spread
usage on public GitHub**, assessed via GitHub Search over the last
year, excluding forks:

- **≥ 2000 files** for the extension (extensions expected more than
  once per repo), with distribution across unique `user/repo`
  combinations (the primary author's own repos are filtered out with
  `-user:<name>` when they dominate); or
- **≥ 200 files** for extensions expected once per repo.

**Honest current status: not met for `.pooria`.** Today `.pooria`
files exist only in this repository (3 samples + test fixtures).
POORIA's existing public code (65+ tracked `.por` files here, plus the
sibling framework/db/ecosystem repositories) uses `.por`, which
cannot evidence `.pooria` usage and which Linguist classifies as
Portugol. Premature upstream PRs for very new languages are closed
upstream, so the submission should wait until:

1. POORIA's own public repositories migrate examples (and eventually
   the bulk of sources) to `.pooria` — fully supported by the
   compiler as of this change, with `.por` kept working;
2. external users' public repositories contain `.pooria` files; and
3. a GitHub code search for `extension:pooria` (last year, forks
   excluded) shows the threshold with a sane `user/repo` spread.

Until then, this pack is the complete, ready-to-submit preparation:
extension reserved by implementation, compiler + editor support in
place, samples tested, grammar scoped, and the upstream steps above.

## Evidence collected for this pack

- Upstream `languages.yml` (main, fetched 2026-12-28): Portugol is
  the sole `.por` claimant; no `pooria` string or `.pooria` extension
  anywhere in the file.
- Upstream `CONTRIBUTING.md` "Adding a language" + usage
  requirements (quoted thresholds above); grammar submodule flow via
  `script/add-grammar`; `script/update-ids` for `language_id`;
  `bundle exec rake test` as the upstream test command.
- This repo: `./por run` on `.pooria` files, extensionless-import
  fallback to `.pooria`, `por fmt` directory walk including
  `.pooria`, and `make test` (incl. the extended examples gate) green
  — see the PR that introduced this file for exact outputs.
