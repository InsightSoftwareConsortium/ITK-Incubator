# ITK-Incubator

A shared fork of the
[Insight Toolkit (ITK)](https://github.com/InsightSoftwareConsortium/ITK)
for long-horizon work: prototypes, large refactorings, and ideas that are not
ready for an ITK pull request.

This `welcome` branch holds only this page. The ITK source tree is on `main`
and the other branches.

## Why it exists

- **Keep ITK's pull request list short.** Pull requests in ITK are for
  near-term changes that can be reviewed and merged quickly.
- **Show work in progress.** Sharing partial work early helps contributors
  find each other and avoid duplicate effort.
- **Give large changes time.** Some changes are too big to bring in all at
  once, and their branches may last for years.

## What to expect

- Prototypes do not have to pass CI or preserve backward compatibility.
- Most ideas here, perhaps 70%, will fail or fit only a distant ITK release.
- Nothing here is an ITK release or supported for production use. For that,
  use [ITK](https://github.com/InsightSoftwareConsortium/ITK).

## What belongs here

| Kind of work                                | Where it goes |
|---------------------------------------------|---------------|
| Bug fix or small, finished improvement      | ITK           |
| Prototype that raises open design questions | ITK-Incubator |
| Multi-part effort staged over many months   | ITK-Incubator |

Two examples of work that fits the incubator:

- A [reduction algorithm framework
  prototype](https://github.com/InsightSoftwareConsortium/ITK/pull/6765),
  which raises threading design questions.
- Conversion of ITK's tests to GoogleTest, split by module group.

## Getting started

Because `welcome` has no source code, name `main` when you clone:

```bash
git clone --branch main \
    https://github.com/InsightSoftwareConsortium/ITK-Incubator.git
cd ITK-Incubator
git switch -c my-prototype
```

The `main` branch mirrors ITK's `main`, so do not merge prototypes into it.
Keep each prototype on its own branch and push that branch here:

```bash
git push -u origin my-prototype
```

To contribute to an existing prototype, open a pull request against that
prototype's branch. Check both the base repository and the base branch before
you submit, because GitHub may preselect upstream ITK or `welcome`.

## Moving work to ITK

When an idea matures, rebase it on ITK's current `main` and open it as a
ready-to-review pull request in
[ITK](https://github.com/InsightSoftwareConsortium/ITK/pulls), or as a series
of smaller ones. It then follows ITK's
[contributing
guidelines](https://github.com/InsightSoftwareConsortium/ITK/blob/main/CONTRIBUTING.md),
including CI and backward compatibility.
